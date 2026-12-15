#!/usr/bin/env python3
import importlib.util
import pathlib
import socket
import threading
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("selenium_page_fetch", ROOT / "scripts" / "selenium_page_fetch.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class SeleniumProxyTests(unittest.TestCase):
    def test_public_and_non_public_ip_ranges(self):
        for address in ("8.8.8.8", "1.1.1.1", "2606:4700:4700::1111"):
            self.assertTrue(MODULE._public_ip(address), address)
        for address in (
            "0.0.0.0", "10.0.0.1", "100.64.0.1", "127.0.0.1", "169.254.169.254",
            "172.16.0.1", "192.0.0.9", "192.0.2.1", "192.168.1.1", "198.18.0.1",
            "198.51.100.2", "203.0.113.1", "224.0.0.1", "240.0.0.1", "::1",
            "fc00::1", "fe80::1", "2001:db8::1", "2001::1", "2002::1",
            "::ffff:127.0.0.1", "::ffff:192.168.1.1", "fe80::1%lo0",
        ):
            self.assertFalse(MODULE._public_ip(address), address)

    def test_authority_parser_rejects_credentials_and_bad_ports(self):
        self.assertEqual(MODULE._authority("example.com:443"), ("example.com", 443))
        self.assertEqual(MODULE._authority("[2606:4700:4700::1111]:443"), ("2606:4700:4700::1111", 443))
        for authority in ("user:pass@example.com:443", "example.com:99999", "localhost/path", ""):
            with self.assertRaises(MODULE.BlockedTarget, msg=authority):
                MODULE._authority(authority)

    def test_dns_results_with_private_addresses_are_rejected(self):
        with self.assertRaises(MODULE.BlockedTarget):
            MODULE._resolve_public("localhost", 443)

    def test_mixed_public_and_private_dns_answers_are_rejected(self):
        answers = [
            (socket.AF_INET, socket.SOCK_STREAM, socket.IPPROTO_TCP, "", ("8.8.8.8", 443)),
            (socket.AF_INET, socket.SOCK_STREAM, socket.IPPROTO_TCP, "", ("127.0.0.1", 443)),
        ]
        with mock.patch.object(MODULE.socket, "getaddrinfo", return_value=answers):
            with self.assertRaises(MODULE.BlockedTarget):
                MODULE._resolve_public("mixed.example", 443)

    def test_url_policy_rejects_private_hosts_credentials_and_other_ports(self):
        for url in ("http://127.0.0.1/", "https://user:pass@example.com/", "http://example.com:8080/", "https://example.com:99999/"):
            with self.assertRaises(MODULE.BlockedTarget, msg=url):
                MODULE._validate_url(url)

    def test_proxy_blocks_loopback_connect_before_opening_upstream(self):
        proxy = MODULE._GuardedProxy()
        thread = threading.Thread(target=proxy.serve_forever, daemon=True)
        thread.start()
        try:
            with socket.create_connection(proxy.server_address, timeout=2) as client:
                client.sendall(b"CONNECT 127.0.0.1:443 HTTP/1.1\r\nHost: 127.0.0.1:443\r\n\r\n")
                response = client.recv(4096)
            self.assertIn(b"403 Non-Public Target Blocked", response)
        finally:
            proxy.shutdown()
            proxy.server_close()
            thread.join(timeout=2)

    def test_proxy_blocks_http_loopback_before_opening_upstream(self):
        proxy = MODULE._GuardedProxy()
        thread = threading.Thread(target=proxy.serve_forever, daemon=True)
        thread.start()
        try:
            with socket.create_connection(proxy.server_address, timeout=2) as client:
                client.sendall(b"GET http://127.0.0.1/ HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n")
                response = client.recv(4096)
            self.assertIn(b"403 Non-Public Target Blocked", response)
        finally:
            proxy.shutdown()
            proxy.server_close()
            thread.join(timeout=2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
