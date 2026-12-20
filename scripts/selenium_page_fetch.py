#!/usr/bin/env python3
"""Render a public web page with Selenium behind a DNS-pinning egress proxy."""
from __future__ import annotations

import ipaddress
import json
import os
import re
import selectors
import shutil
import socket
import socketserver
import subprocess
import sys
import threading
import time
from urllib.parse import urlsplit

MAX_HEADER = 64 * 1024
MAX_REQUESTS = 96
MAX_TRANSFER = 24 * 1024 * 1024
CONNECT_TIMEOUT = 6
IDLE_TIMEOUT = 12
RESULT_MARKER = "AIP_SELENIUM_RESULT:"
X11_WAIT_SECONDS = 180
CHALLENGE_MARKERS = (
    "captcha", "recaptcha", "hcaptcha", "turnstile", "challenge-platform",
    "verify you are human", "are you human", "aws-waf", "x-amzn-waf",
    "cloudflare", "security check", "checking your browser",
)


class BlockedTarget(ValueError):
    pass


def _public_ip(value: str) -> bool:
    if "%" in value:
        return False
    try:
        addr = ipaddress.ip_address(value)
    except ValueError:
        return False
    if isinstance(addr, ipaddress.IPv6Address) and addr.ipv4_mapped:
        addr = addr.ipv4_mapped
    if not addr.is_global or addr.is_multicast or addr.is_unspecified or addr.is_loopback or addr.is_link_local:
        return False
    # Keep this list aligned with net_guard.c, including special-use space that
    # Python may classify differently between Python releases.
    special_v4 = (
        ipaddress.ip_network("0.0.0.0/8"), ipaddress.ip_network("10.0.0.0/8"),
        ipaddress.ip_network("100.64.0.0/10"), ipaddress.ip_network("127.0.0.0/8"),
        ipaddress.ip_network("169.254.0.0/16"), ipaddress.ip_network("172.16.0.0/12"),
        ipaddress.ip_network("192.0.0.0/24"), ipaddress.ip_network("192.0.2.0/24"),
        ipaddress.ip_network("192.88.99.0/24"), ipaddress.ip_network("192.168.0.0/16"),
        ipaddress.ip_network("198.18.0.0/15"), ipaddress.ip_network("198.51.100.0/24"),
        ipaddress.ip_network("203.0.113.0/24"), ipaddress.ip_network("224.0.0.0/4"),
        ipaddress.ip_network("240.0.0.0/4"),
    )
    special_v6 = (
        ipaddress.ip_network("fc00::/7"), ipaddress.ip_network("fe80::/10"),
        ipaddress.ip_network("2001:db8::/32"), ipaddress.ip_network("2001::/23"),
        ipaddress.ip_network("2002::/16"), ipaddress.ip_network("3fff::/20"),
    )
    ranges = special_v4 if addr.version == 4 else special_v6
    return not any(addr in network for network in ranges)


def _resolve_public(host: str, port: int):
    host = host.rstrip(".")
    if not host or "\x00" in host or "%" in host:
        raise BlockedTarget("invalid host")
    try:
        literal = ipaddress.ip_address(host)
    except ValueError:
        literal = None
    if literal is not None:
        if not _public_ip(str(literal)):
            raise BlockedTarget("non-public address blocked")
        family = socket.AF_INET6 if literal.version == 6 else socket.AF_INET
        sockaddr = (str(literal), port, 0, 0) if family == socket.AF_INET6 else (str(literal), port)
        return [(family, socket.SOCK_STREAM, socket.IPPROTO_TCP, "", sockaddr)]
    try:
        records = socket.getaddrinfo(host, port, type=socket.SOCK_STREAM)
    except OSError as exc:
        raise BlockedTarget("host resolution failed") from exc
    if not records:
        raise BlockedTarget("host has no address")
    # Reject a mixed public/private DNS answer rather than selecting only its
    # public member. Connect to the exact checked sockaddr to prevent rebinding.
    for family, _socktype, _proto, _canon, sockaddr in records:
        if family not in (socket.AF_INET, socket.AF_INET6) or not _public_ip(sockaddr[0]):
            raise BlockedTarget("host resolves to a non-public address")
    unique = []
    seen = set()
    for record in records:
        key = (record[0], record[4])
        if key not in seen:
            seen.add(key)
            unique.append(record)
    return unique


def _authority(value: str):
    if not value or "@" in value or any(ch.isspace() for ch in value):
        raise BlockedTarget("invalid authority")
    parsed = urlsplit("//" + value)
    try:
        host, port = parsed.hostname, parsed.port
    except ValueError as exc:
        raise BlockedTarget("invalid port") from exc
    if not host or parsed.path or parsed.query or parsed.fragment:
        raise BlockedTarget("invalid authority")
    return host, port


def _connect_checked(host: str, port: int):
    addresses = _resolve_public(host, port)
    last_error = None
    for family, socktype, proto, _canon, sockaddr in addresses:
        upstream = socket.socket(family, socktype, proto)
        upstream.settimeout(CONNECT_TIMEOUT)
        try:
            upstream.connect(sockaddr)
            upstream.settimeout(None)
            return upstream
        except OSError as exc:
            last_error = exc
            upstream.close()
    raise OSError("public host connection failed") from last_error


class _Budget:
    def __init__(self):
        self.lock = threading.Lock()
        self.requests = 0
        self.transferred = 0

    def new_request(self) -> bool:
        with self.lock:
            self.requests += 1
            return self.requests <= MAX_REQUESTS

    def add_bytes(self, count: int) -> bool:
        with self.lock:
            self.transferred += count
            return self.transferred <= MAX_TRANSFER


class _ProxyHandler(socketserver.StreamRequestHandler):
    def _reply(self, status: int, reason: str):
        try:
            self.connection.sendall(
                f"HTTP/1.1 {status} {reason}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n".encode("ascii")
            )
        except OSError:
            pass

    def _read_headers(self):
        headers = []
        total = 0
        while True:
            line = self.rfile.readline(MAX_HEADER + 1)
            total += len(line)
            if not line or total > MAX_HEADER or not line.endswith(b"\r\n"):
                raise ValueError("malformed or oversized headers")
            if line == b"\r\n":
                break
            if b":" not in line:
                raise ValueError("malformed header")
            headers.append(line)
        return headers

    def _relay(self, upstream):
        peers = (self.connection, upstream)
        selector = selectors.DefaultSelector()
        for peer in peers:
            selector.register(peer, selectors.EVENT_READ)
        last_io = time.monotonic()
        try:
            while time.monotonic() - last_io < IDLE_TIMEOUT:
                events = selector.select(timeout=1)
                if not events:
                    continue
                for key, _mask in events:
                    data = key.fileobj.recv(16384)
                    if not data:
                        return
                    last_io = time.monotonic()
                    if not self.server.budget.add_bytes(len(data)):
                        return
                    other = upstream if key.fileobj is self.connection else self.connection
                    other.sendall(data)
        except (OSError, ValueError):
            return
        finally:
            selector.close()

    def handle(self):
        self.connection.settimeout(CONNECT_TIMEOUT)
        upstream = None
        if not self.server.budget.new_request():
            self._reply(429, "Request Budget Exceeded")
            return
        try:
            request_line = self.rfile.readline(MAX_HEADER + 1)
            if len(request_line) > MAX_HEADER or not request_line.endswith(b"\r\n"):
                self._reply(400, "Bad Request")
                return
            try:
                method_b, target_b, version_b = request_line.rstrip(b"\r\n").split(b" ", 2)
                method, target, version = method_b.decode("ascii"), target_b.decode("ascii"), version_b.decode("ascii")
            except (ValueError, UnicodeDecodeError):
                self._reply(400, "Bad Request")
                return
            headers = self._read_headers()
            if method.upper() == "CONNECT":
                host, port = _authority(target)
                if port != 443:
                    self._reply(403, "Port Blocked")
                    return
                upstream = _connect_checked(host, port)
                self.connection.sendall(b"HTTP/1.1 200 Connection Established\r\nProxy-Agent: NexusAI\r\n\r\n")
                self.connection.settimeout(None)
                self._relay(upstream)
                return
            if method.upper() not in ("GET", "HEAD"):
                self._reply(403, "Method Blocked")
                return
            parsed = urlsplit(target)
            if parsed.scheme.lower() != "http" or not parsed.hostname or parsed.username is not None or parsed.password is not None:
                self._reply(403, "URL Blocked")
                return
            try:
                port = parsed.port or 80
            except ValueError:
                self._reply(400, "Bad Request")
                return
            if port != 80:
                self._reply(403, "Port Blocked")
                return
            for header in headers:
                name = header.split(b":", 1)[0].strip().lower()
                value = header.split(b":", 1)[1].strip().lower()
                if name == b"transfer-encoding" or (name == b"content-length" and value not in (b"0", b"")):
                    self._reply(403, "Request Body Blocked")
                    return
            upstream = _connect_checked(parsed.hostname, port)
            path = parsed.path or "/"
            if parsed.query:
                path += "?" + parsed.query
            clean = [(method + " " + path + " " + version + "\r\n").encode("ascii")]
            for header in headers:
                name = header.split(b":", 1)[0].strip().lower()
                if name in (b"proxy-connection", b"proxy-authorization", b"connection"):
                    continue
                clean.append(header)
            clean.append(b"Connection: close\r\n\r\n")
            upstream.sendall(b"".join(clean))
            self.connection.settimeout(None)
            self._relay(upstream)
        except BlockedTarget:
            self._reply(403, "Non-Public Target Blocked")
        except (OSError, ValueError):
            self._reply(502, "Proxy Request Failed")
        finally:
            if upstream is not None:
                try:
                    upstream.close()
                except OSError:
                    pass


class _GuardedProxy(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    block_on_close = False

    def __init__(self):
        self.budget = _Budget()
        super().__init__(("127.0.0.1", 0), _ProxyHandler)


def _find_executable(env_name: str, names):
    selected = os.environ.get(env_name, "").strip()
    if selected:
        return selected if os.path.isfile(selected) and os.access(selected, os.X_OK) else None
    for name in names:
        found = shutil.which(name)
        if found:
            return found
    return None


def _major_version(path: str):
    try:
        result = subprocess.run([path, "--version"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=3, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return None
    match = re.search(r"\b(\d+)\.\d+", result.stdout)
    return match.group(1) if result.returncode == 0 and match else None


def _validate_url(url: str):
    try:
        parsed = urlsplit(url)
        port = parsed.port
    except ValueError as exc:
        raise BlockedTarget("malformed URL or port") from exc
    if parsed.scheme.lower() not in ("http", "https") or not parsed.hostname:
        raise BlockedTarget("only public http/https URLs are accepted")
    if parsed.username is not None or parsed.password is not None:
        raise BlockedTarget("URL credentials are not allowed")
    port = port or (443 if parsed.scheme.lower() == "https" else 80)
    if (parsed.scheme.lower(), port) not in (("http", 80), ("https", 443)):
        raise BlockedTarget("only ports 80 and 443 are accepted")
    _resolve_public(parsed.hostname, port)


def _emit(ok: bool, html: str = "", detail: str = ""):
    result = {"ok": ok, "html": html, "detail": detail[:500]}
    print(RESULT_MARKER + json.dumps(result, ensure_ascii=False, separators=(",", ":")), flush=True)


def _page_body_text(driver) -> str:
    try:
        return driver.find_element("tag name", "body").text or ""
    except Exception:
        return ""


def _challenge_page(driver, source: str) -> bool:
    """Return true for an empty page or a recognizable anti-bot challenge."""
    body = _page_body_text(driver)
    visible = body.lower()
    markup = (source or "").lower()
    if not body.strip():
        return True
    return any(marker in visible or marker in markup for marker in CHALLENGE_MARKERS)


def _x11_enabled() -> bool:
    """Termux:X11 supplies DISPLAY; explicit opt-out keeps headless usable."""
    value = os.environ.get("AIP_TERMUX_X11", "auto").strip().lower()
    if value in ("0", "false", "no", "off"):
        return False
    return bool(os.environ.get("DISPLAY", "").strip())


def _x11_wait_seconds() -> int:
    try:
        value = int(os.environ.get("AIP_BROWSER_CHALLENGE_TIMEOUT", str(X11_WAIT_SECONDS)))
    except ValueError:
        value = X11_WAIT_SECONDS
    return max(15, min(value, 600))


def _browser_options(Options, browser: str, proxy_port: int, headless: bool):
    options = Options()
    options.binary_location = browser
    options.page_load_strategy = "eager"
    args = []
    if headless:
        args.extend(("--headless=new", "--disable-gpu"))
    else:
        args.extend(("--start-maximized", "--disable-gpu"))
    args.extend((
        "--disable-dev-shm-usage", "--no-first-run", "--no-default-browser-check",
        "--disable-background-networking", "--disable-component-update", "--disable-sync",
        "--disable-extensions", "--disable-notifications", "--disable-quic",
        "--dns-prefetch-disable", "--force-webrtc-ip-handling-policy=disable_non_proxied_udp",
        f"--proxy-server=http://127.0.0.1:{proxy_port}", "--proxy-bypass-list=<-loopback>",
    ))
    if os.environ.get("AIP_CHROMIUM_NO_SANDBOX") == "1":
        args.append("--no-sandbox")
    for arg in args:
        options.add_argument(arg)
    options.add_experimental_option("prefs", {
        "profile.default_content_setting_values": {"images": 2, "notifications": 2, "popups": 2},
        "download.prompt_for_download": True,
        "download.directory_upgrade": False,
    })
    return options


def _promote_to_x11(driver, browser: str, driver_bin: str, proxy, current_url: str, timeout_s: int):
    """Replace headless Chromium with a visible X11 session and wait for a human challenge."""
    if not _x11_enabled():
        raise RuntimeError("anti-bot challenge detected; start Termux:X11 and set DISPLAY, then retry")
    cookies = []
    try:
        cookies = driver.get_cookies()
    except Exception:
        pass
    try:
        driver.quit()
    except Exception:
        pass
    try:
        from selenium import webdriver
        from selenium.webdriver.chrome.options import Options
        from selenium.webdriver.chrome.service import Service
        visible = webdriver.Chrome(
            service=Service(executable_path=driver_bin, log_output=subprocess.DEVNULL),
            options=_browser_options(Options, browser, proxy.server_address[1], headless=False),
        )
        visible.set_page_load_timeout(max(10, min(timeout_s, 30)))
        visible.set_script_timeout(8)
        visible.get(current_url)
        for cookie in cookies:
            try:
                visible.add_cookie(cookie)
            except Exception:
                pass
        if cookies:
            visible.refresh()
        deadline = time.monotonic() + _x11_wait_seconds()
        while time.monotonic() < deadline:
            body = _page_body_text(visible)
            body_lower = body.lower()
            if body.strip() and not any(marker in body_lower for marker in CHALLENGE_MARKERS):
                return visible
            time.sleep(1)
        visible.quit()
        raise RuntimeError("Termux:X11 challenge window timed out; complete verification and retry")
    except Exception:
        raise


def _run(url: str, timeout_s: int, max_bytes: int):
    driver = None
    proxy = None
    proxy_thread = None
    try:
        _validate_url(url)
        browser = _find_executable("AIP_CHROMIUM_BINARY", ("chromium-browser", "chromium", "chrome"))
        driver_bin = _find_executable("AIP_CHROMEDRIVER_BINARY", ("chromedriver",))
        if not browser or not driver_bin:
            raise RuntimeError("Chromium and ChromeDriver executables are required")
        browser_major = _major_version(browser)
        driver_major = _major_version(driver_bin)
        if not browser_major or not driver_major or browser_major != driver_major:
            raise RuntimeError("Chromium and ChromeDriver major versions must match")
        try:
            from selenium import webdriver
            from selenium.webdriver.chrome.options import Options
            from selenium.webdriver.chrome.service import Service
        except Exception as exc:
            raise RuntimeError("Python Selenium is not installed") from exc

        proxy = _GuardedProxy()
        proxy_thread = threading.Thread(target=proxy.serve_forever, name="aip-guarded-proxy", daemon=True)
        proxy_thread.start()
        options = Options()
        options.binary_location = browser
        options.page_load_strategy = "eager"
        for arg in (
            "--headless=new", "--disable-gpu", "--disable-dev-shm-usage",
            "--no-first-run", "--no-default-browser-check", "--disable-background-networking",
            "--disable-component-update", "--disable-sync", "--disable-extensions",
            "--disable-notifications", "--disable-quic", "--dns-prefetch-disable",
            "--force-webrtc-ip-handling-policy=disable_non_proxied_udp",
            f"--proxy-server=http://127.0.0.1:{proxy.server_address[1]}",
            "--proxy-bypass-list=<-loopback>",
        ):
            options.add_argument(arg)
        if os.environ.get("AIP_CHROMIUM_NO_SANDBOX") == "1":
            options.add_argument("--no-sandbox")
        options.add_experimental_option("prefs", {
            "profile.default_content_setting_values": {"images": 2, "notifications": 2, "popups": 2},
            "download.prompt_for_download": True,
            "download.directory_upgrade": False,
        })
        service = Service(executable_path=driver_bin, log_output=subprocess.DEVNULL)
        driver = webdriver.Chrome(service=service, options=options)
        driver.set_page_load_timeout(max(4, min(timeout_s - 5, 12)))
        driver.set_script_timeout(4)
        try:
            driver.execute_cdp_cmd("Page.setDownloadBehavior", {"behavior": "deny"})
        except Exception:
            pass
        driver.get(url)
        # Allow a short, bounded window for client-side rendering after DOMContentLoaded.
        time.sleep(0.8)
        source = driver.page_source or ""
        encoded = source.encode("utf-8", "replace")
        if len(encoded) > max_bytes:
            source = encoded[:max_bytes].decode("utf-8", "ignore")
        _emit(True, source, "")
    except BlockedTarget as exc:
        _emit(False, detail=str(exc))
    except Exception as exc:
        _emit(False, detail=f"{type(exc).__name__}: {exc}")
    finally:
        if driver is not None:
            try:
                driver.quit()
            except Exception:
                pass
        if proxy is not None:
            try:
                proxy.shutdown()
                proxy.server_close()
            except Exception:
                pass


def _start_interactive(timeout_s: int):
    browser = _find_executable("AIP_CHROMIUM_BINARY", ("chromium-browser", "chromium", "chrome"))
    driver_bin = _find_executable("AIP_CHROMEDRIVER_BINARY", ("chromedriver",))
    if not browser or not driver_bin:
        raise RuntimeError("Chromium and ChromeDriver executables are required")
    browser_major = _major_version(browser)
    driver_major = _major_version(driver_bin)
    if not browser_major or not driver_major or browser_major != driver_major:
        raise RuntimeError("Chromium and ChromeDriver major versions must match")
    try:
        from selenium import webdriver
        from selenium.webdriver.chrome.options import Options
        from selenium.webdriver.chrome.service import Service
    except Exception as exc:
        raise RuntimeError("Python Selenium is not installed") from exc
    proxy = _GuardedProxy()
    threading.Thread(target=proxy.serve_forever, name="aip-guarded-proxy", daemon=True).start()
    options = _browser_options(Options, browser, proxy.server_address[1], headless=True)
    driver = webdriver.Chrome(service=Service(executable_path=driver_bin, log_output=subprocess.DEVNULL), options=options)
    driver.set_page_load_timeout(max(4, min(timeout_s - 5, 12)))
    driver.set_script_timeout(4)
    try:
        driver.execute_cdp_cmd("Page.setDownloadBehavior", {"behavior": "deny"})
    except Exception:
        pass
    return driver, proxy, browser, driver_bin


def _interactive(timeout_s: int, max_bytes: int):
    driver = proxy = browser = driver_bin = None
    try:
        driver, proxy, browser, driver_bin = _start_interactive(timeout_s)
        for line in sys.stdin:
            try:
                command = json.loads(line)
                action = command.get("action", "read")
                if action == "open":
                    url = command.get("url", "")
                    _validate_url(url)
                    driver.get(url)
                    time.sleep(0.8)
                elif action == "read":
                    # Be forgiving when a model sends read+url in one call.
                    # A read without url intentionally reads the current session page.
                    url = command.get("url", "")
                    if url:
                        _validate_url(url)
                        driver.get(url)
                        time.sleep(0.8)
                elif action in ("click", "fill", "select", "submit"):
                    from selenium.webdriver.common.by import By
                    selector = command.get("selector", "")
                    if not isinstance(selector, str) or not selector or len(selector) > 500:
                        raise ValueError("a bounded CSS selector is required")
                    element = driver.find_element(By.CSS_SELECTOR, selector)
                    if action in ("click", "submit"):
                        element.click()
                    elif action == "fill":
                        element.clear()
                        element.send_keys(str(command.get("value", ""))[:4000])
                    else:
                        from selenium.webdriver.support.ui import Select
                        Select(element).select_by_visible_text(str(command.get("value", ""))[:500])
                    time.sleep(0.8)
                elif action == "screenshot":
                    encoded = driver.get_screenshot_as_base64()
                    _emit(True, json.dumps({"url": driver.current_url, "screenshot_base64": encoded}, ensure_ascii=False), "")
                    continue
                elif action == "close":
                    _emit(True, "", "closed")
                    break
                else:
                    raise ValueError("unsupported browser action")
                source = driver.page_source or ""
                if _challenge_page(driver, source):
                    driver = _promote_to_x11(driver, browser, driver_bin, proxy, driver.current_url, timeout_s)
                    source = driver.page_source or ""
                raw = source.encode("utf-8", "replace")
                if len(raw) > max_bytes:
                    source = raw[:max_bytes].decode("utf-8", "ignore")
                _emit(True, source, "")
            except BlockedTarget as exc:
                _emit(False, detail=str(exc))
            except Exception as exc:
                _emit(False, detail=f"{type(exc).__name__}: {exc}")
    except Exception as exc:
        _emit(False, detail=f"{type(exc).__name__}: {exc}")
    finally:
        if driver is not None:
            try:
                driver.quit()
            except Exception:
                pass
        if proxy is not None:
            try:
                proxy.shutdown()
                proxy.server_close()
            except Exception:
                pass


def main(argv):
    if len(argv) == 2 and argv[1] == "--interactive":
        _interactive(30, 2 * 1024 * 1024)
        return 0
    if len(argv) != 4:
        _emit(False, detail="usage: selenium_page_fetch.py URL TIMEOUT_SECONDS MAX_BYTES")
        return 2
    try:
        timeout_s = max(8, min(int(argv[2]), 35))
        max_bytes = max(4096, min(int(argv[3]), 2 * 1024 * 1024))
    except ValueError:
        _emit(False, detail="invalid timeout or output limit")
        return 2
    _run(argv[1], timeout_s, max_bytes)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
