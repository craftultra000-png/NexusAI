#!/usr/bin/env python3
"""End-to-end tests: real engine process + mock providers. Usage: python3 tests/system/run_system_tests.py [name-filter]"""
import base64, hashlib, http.client, json, os, shutil, signal, socket, sqlite3, struct, subprocess, sys, tempfile, threading, time, traceback

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ENGINE = os.environ.get("AIP_ENGINE", os.path.join(ROOT, "build", "aip-engine"))
PORT, MOCK_PORT = 18765, 18081
RESULTS = []

class Engine:
    def __init__(self, tmp):
        self.tmp = tmp; self.proc = None; self.token = None
        self.root = os.path.join(tmp, "root"); self.data = os.path.join(tmp, "data")
    def prepare(self):
        os.makedirs(os.path.join(self.root, "config", "policies"), exist_ok=True)
        for d in ("migrations", "web"):
            if not os.path.exists(os.path.join(self.root, d)): os.symlink(os.path.join(ROOT, d), os.path.join(self.root, d))
        json.dump({"port": PORT, "log_stderr": 0, "soft_round_limit": 3, "approval_timeout_s": 60}, open(os.path.join(self.root, "config", "app.json"), "w"))
        mk = lambda n, d, extra=None: dict({"name": n, "type": d, "key_env": "MOCK_KEY" if n == "mock-gemini" else "MOCK_KEY_OPENAI", "max_concurrency": 4, "timeout_s": 30, "retries": 1}, **(extra or {}))
        prov = {"providers": [
            dict(mk("mock-gemini", "gemini"), base_url=f"http://127.0.0.1:{MOCK_PORT}/v1beta", label="Mock Gemini", logo="google", tier="free", note="free tier note",
                 models=[{"model": "alpha", "price": {"in": 0.30, "out": 2.50}}, "beta", "gamma", "flaky", "broken", "slow", "slow2", "limited", "synthfail"]),
            dict(mk("mock-openai", "openai"), base_url=f"http://127.0.0.1:{MOCK_PORT}/openai", label="Mock OpenAI", logo="no-such-logo", tier="paid", tpm=3000, rpm=100, models=["delta"])]}
        json.dump(prov, open(os.path.join(self.root, "config", "providers.json"), "w"))
        pol = json.load(open(os.path.join(ROOT, "config", "policies", "tools-policy.example.json")))
        json.dump(pol, open(os.path.join(self.root, "config", "policies", "tools-policy.json"), "w"))
        json.dump({"adapters": [], "max_results": 4, "fetch_pages": 0}, open(os.path.join(self.root, "config", "policies", "research-policy.json"), "w"))
    def start(self):
        env = dict(os.environ, AIP_DATA_DIR=self.data, AIP_RUSTXNG_URL=f"http://127.0.0.1:{MOCK_PORT}", MOCK_KEY="mock-key-gemini-0123456789")
        env.pop("MOCK_KEY_OPENAI", None)
        self.proc = subprocess.Popen([ENGINE, "--root", self.root, "--port", str(PORT)], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        for _ in range(100):
            try:
                c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=1); c.request("GET", "/"); c.getresponse().read(); break
            except Exception: time.sleep(0.1)
        else: raise RuntimeError("engine did not start")
        self.token = open(os.path.join(self.data, "secrets", "session.token")).read().strip()
    def stop(self, sig=signal.SIGINT):
        if self.proc and self.proc.poll() is None:
            self.proc.send_signal(sig)
            try: self.proc.wait(10)
            except subprocess.TimeoutExpired: self.proc.kill()
    def kill(self): self.proc.kill(); self.proc.wait()
    def req(self, method, path, body=None, auth=True, headers=None, host=None, raw=False):
        c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=30); h = {"Host": host or f"127.0.0.1:{PORT}"}
        if auth: h["Cookie"] = f"aip_session={self.token}"
        h.update(headers or {}); data = None
        if body is not None: data = json.dumps(body).encode(); h["Content-Type"] = "application/json"
        c.request(method, path, body=data, headers=h); r = c.getresponse(); txt = r.read()
        if raw: return r.status, txt, r
        try: return r.status, json.loads(txt)
        except Exception: return r.status, txt.decode("utf-8", "replace")
    def get(self, p, **k): return self.req("GET", p, **k)
    def post(self, p, b=None, **k): return self.req("POST", p, b if b is not None else {}, **k)

def wait_port(port, timeout=15):
    t0 = time.time()
    while time.time() - t0 < timeout:
        try: socket.create_connection(("127.0.0.1", port), timeout=0.5).close(); return
        except OSError: time.sleep(0.1)
    raise RuntimeError(f"port {port} did not open")

def wait_task(e, tid, want, timeout=60):
    want = want if isinstance(want, (list, tuple, set)) else [want]; t0 = time.time(); last = None
    while time.time() - t0 < timeout:
        s, d = e.get(f"/api/tasks/{tid}"); last = d["task"]["status"]
        if last in want: return d
        time.sleep(0.2)
    raise AssertionError(f"task {tid} stuck in {last}, wanted {want}")
def ev_types(e, tid): return [x["type"] for x in e.get(f"/api/tasks/{tid}/events")[1]["events"]]
def models(*names, prov="mock-gemini"): return [{"provider": prov, "model": n} for n in names]
def send(e, text, names, **opts):
    body = {"content": text, "models": models(*names)}
    if opts: body["options"] = opts
    s, d = e.post("/api/messages", body); assert s == 200, (s, d); return d
def check(c, msg="assertion failed"):
    if not c: raise AssertionError(msg)

# ---------------- tests ----------------
def t_security(e):
    check(e.get("/api/health", auth=False)[0] == 401, "API must require a session")
    check(e.get("/api/health", host="evil.example.com")[0] == 403, "bad Host must be rejected")
    check(e.post("/api/messages", {"content": "x", "models": models("alpha")}, headers={"Origin": "http://evil.example.com"})[0] == 403, "cross-origin POST")
    s, txt, r = e.req("GET", f"/?token={e.token}", auth=False, raw=True)
    check(s == 302 and "aip_session=" in (r.getheader("Set-Cookie") or "") and "HttpOnly" in r.getheader("Set-Cookie"), "token link sets an HttpOnly cookie")
    check(e.req("GET", "/?token=wrong", auth=False, raw=True)[0] == 200, "wrong token must not set a cookie")
    check(e.get("/..%2f..%2fetc/passwd", auth=False)[0] in (400, 404), "path traversal")
    check(e.get("/../../etc/passwd", auth=False)[0] in (400, 404), "path traversal 2")
    s, txt, r = e.req("GET", "/", auth=False, raw=True)
    check(s == 200 and "default-src 'self'" in r.getheader("Content-Security-Policy"), "CSP header on static pages")
    check(e.get("/api/session")[1]["authenticated"] is True)

def t_provider_keys(e):
    s, d = e.get("/api/providers"); names = {p["name"]: p for p in d["providers"]}
    check(names["mock-gemini"]["key_present"] and names["mock-gemini"]["key_source"] == "env"); check(not names["mock-openai"]["key_present"])
    check(e.req("PUT", "/api/providers/mock-openai/key", {"key": "has space in it"})[0] == 400, "invalid key rejected")
    secret = "sk-test-1234567890abcdefXYZ"
    s, d = e.req("PUT", "/api/providers/mock-openai/key", {"key": secret}); check(s == 200 and d["key_present"] and secret not in json.dumps(d))
    check(secret not in json.dumps(e.get("/api/providers")[1]), "key must never be returned")
    p = os.path.join(e.data, "secrets", "mock-openai.key"); check(oct(os.stat(p).st_mode & 0o777) == "0o600", "key file mode 600")
    for f in os.listdir(os.path.join(e.root, "logs")):
        check(secret not in open(os.path.join(e.root, "logs", f), errors="ignore").read(), "secret leaked into logs")
    s, d = e.post("/api/providers/mock-gemini/discover"); check(s == 200 and [m["model"] for m in d["models"]] == ["alpha"], d)
    s, d = e.post("/api/models/test", {"provider": "mock-gemini", "model": "alpha"}); check(d["ok"] and d["reply"].startswith("Mock reply"), d)
    check(e.post("/api/models", {"provider": "mock-gemini", "model": "new-model", "display": "New"})[0] == 200)
    check(any(m["model"] == "new-model" for m in e.get("/api/providers")[1]["providers"][0]["models"]))
    e.post("/api/models/update", {"provider": "mock-gemini", "model": "new-model", "enabled": False})
    check(e.post("/api/messages", {"content": "x", "models": models("new-model")})[0] == 400, "disabled model rejected")
    e.post("/api/models/delete", {"provider": "mock-gemini", "model": "new-model"})

def t_logos_and_pricing(e):
    pv = {p["name"]: p for p in e.get("/api/providers")[1]["providers"]}
    check(pv["mock-gemini"]["logo"] == "google" and pv["mock-gemini"]["tier"] == "free" and pv["mock-gemini"]["label"] == "Mock Gemini" and pv["mock-gemini"]["note"] == "free tier note", pv["mock-gemini"])
    check(pv["mock-openai"]["tier"] == "paid"); al = [m for m in pv["mock-gemini"]["models"] if m["model"] == "alpha"][0]
    check(al["price_in"] == 0.3 and al["price_out"] == 2.5, al); check("price_in" not in [m for m in pv["mock-gemini"]["models"] if m["model"] == "beta"][0], "unpriced model has no price")
    s, body, r = e.req("GET", "/assets/logos/google.png", auth=False, raw=True); check(s == 200 and r.getheader("Content-Type") == "image/png" and body[:8] == b"\x89PNG\r\n\x1a\n", "logo is served as a PNG")
    d = send(e, "pricing check", ["alpha"]); det = wait_task(e, d["task_id"], "completed"); u = det["usage"]
    expect = u["prompt_tokens"] / 1e6 * 0.30 + u["completion_tokens"] / 1e6 * 2.50
    check(abs(u["cost_usd"] - expect) < 1e-9 and u["cost_usd"] > 0 and u["unpriced_runs"] == 0, u)
    d = send(e, "mixed pricing", ["beta"]); det = wait_task(e, d["task_id"], "completed"); check(det["usage"]["cost_usd"] == 0 and det["usage"]["unpriced_runs"] == 1, det["usage"])

def t_single_chat(e):
    d = send(e, "hello world", ["alpha"]); det = wait_task(e, d["task_id"], "completed")
    s, c = e.get(f"/api/conversations/{d['conversation_id']}"); roles = [m["role"] for m in c["messages"]]
    check(roles == ["user", "assistant"], roles); check(c["messages"][1]["content"].startswith("Mock reply from alpha"))
    check(det["runs"][0]["prompt_tokens"] > 0 and det["usage"]["completion_tokens"] > 0, "token usage recorded")
    rd = [x for x in e.get(f"/api/tasks/{d['task_id']}/events")[1]["events"] if x["type"] == "research_decision"][0]["data"]
    check(rd["needed"] is False and rd["reason"], "research decision recorded with a reason")
    s, d2 = e.post(f"/api/conversations/{d['conversation_id']}/messages", {"content": "second turn", "models": models("alpha")})
    wait_task(e, d2["task_id"], "completed"); check(len(e.get(f"/api/conversations/{d['conversation_id']}")[1]["messages"]) == 4)
    exported = e.get(f"/api/conversations/{d['conversation_id']}/export")[1]
    check(exported["schema_version"] == "1.0" and len(exported["messages"]) == 4, exported.keys())
    check(len(exported["tasks"]) == 2 and exported["tasks"][0]["runs"] and exported["tasks"][0]["events"], "export includes detailed task records and events")
    check(exported["diagnostics"]["runtime_health"]["status"] == "ok" and len(exported["diagnostics"]["known_findings"]) >= 3, exported["diagnostics"])
    selenium = next(x for x in exported["diagnostics"]["known_findings"] if x["component"] == "Selenium browser and page fallback")
    check(selenium["direct_tool_registered"] and not selenium["fallback_enabled"] and "browser_open" in selenium["direct_tool"], selenium)
    check(e.req("PATCH", f"/api/conversations/{d['conversation_id']}", {"title": "Renamed"})[0] == 200)
    check(any(c["title"] == "Renamed" for c in e.get("/api/conversations")[1]["conversations"]))

def t_openai_adapter(e):
    s, d = e.post("/api/messages", {"content": "hi via openai", "models": models("delta", prov="mock-openai")}); check(s == 200, d)
    det = wait_task(e, d["task_id"], "completed"); check(det["runs"][0]["provider"] == "mock-openai")
    msgs = e.get(f"/api/conversations/{d['conversation_id']}")[1]["messages"]; check("Mock reply from delta" in msgs[-1]["content"])

def t_fallback_and_retry(e):
    d = send(e, "fallback please", ["broken"]); det = wait_task(e, d["task_id"], "completed")
    check("fallback_switch" in ev_types(e, d["task_id"]), "fallback event"); check(det["task"]["status"] == "completed")
    d = send(e, "no fallback", ["broken"], fallback=False); det = wait_task(e, d["task_id"], "failed")
    check("internal failure" in det["task"]["error"], det["task"]["error"])
    exported = e.get(f"/api/conversations/{d['conversation_id']}/export")[1]
    check(exported["tasks"][0]["task"]["status"] == "failed" and exported["tasks"][0]["runs"][0]["error"], "export preserves model and task errors")
    before = json.loads(urlopen_stats())["flaky"] if "flaky" in json.loads(urlopen_stats()) else 0
    d = send(e, "flaky one", ["flaky"], fallback=False); wait_task(e, d["task_id"], "completed", 30)
    check(json.loads(urlopen_stats())["flaky"] - before >= 2, "503 must be retried")

def t_searxng_diagnostics(e):
    example = json.load(open(os.path.join(ROOT, "config", "policies", "research-policy.example.json")))
    sx = next(a for a in example["adapters"] if a["type"] == "searxng")
    check(sx["enabled"] is False, "the shipped example disables SearXNG by default")
    for prompt, expected in (("SEARXNG-JSON-DISABLED", "search.formats including json"), ("SEARXNG-NON-JSON", "returned non-JSON")):
        d = send(e, prompt, ["alpha"], research="on"); wait_task(e, d["task_id"], "completed", 40)
        events = e.get(f"/api/tasks/{d['task_id']}/events")[1]["events"]
        research = next(x["data"] for x in events if x["type"] == "research")
        check(expected in research.get("note", ""), research)
def urlopen_stats():
    c = http.client.HTTPConnection("127.0.0.1", MOCK_PORT); c.request("GET", "/_stats"); return c.getresponse().read().decode()

def t_collaboration(e):
    d = send(e, "Analyse the gold price outlook for today", ["alpha", "beta", "gamma"], research="on")
    det = wait_task(e, d["task_id"], "completed", 90); types = ev_types(e, d["task_id"])
    for t in ("research_decision", "research", "stage", "round", "position_revision", "report_ready", "task_status"): check(t in types, f"event {t} missing: {types}")
    check(det["task"]["plan"]["research"]["needed"] is True); check(len(det["sources"]) >= 3, "sources stored")
    urls = [x["url"] for x in det["sources"]]; check(not any("scribd" in u for u in urls), "blocked low-quality domain must be dropped"); check(not any("banana" in u for u in urls), "irrelevant result must be dropped")
    check(det["task"]["plan"]["research"]["adapter"] == "rustxng" and det["task"]["plan"]["research"]["queries"], det["task"]["plan"]["research"])
    check("Search engine" in det["task"]["report"] and "does not verify" in det["task"]["report"], "ledger names the search engine and warns that claims are not verified")
    check(any(r["stage"] == "preflight" for r in det["runs"]), "preflight call is recorded")
    check(len(det["revisions"]) == 3 and [r for r in det["revisions"] if r["model_ref"].endswith("beta")][0]["changed"] == 1, det["revisions"])
    check(len(det["rounds"]) >= 1 and all(r["status"] == "completed" for r in det["rounds"]))
    ind = [r for r in det["runs"] if r["stage"] == "independent"]; check(len(ind) == 3 and all("[S1]" in r["response"] for r in ind), "every model saw the shared sources")
    rep = det["task"]["report"]; check("Final report" in rep and "Platform ledger" in rep and "beta ignored the volatility risk" in rep, rep[:300])
    msgs = e.get(f"/api/conversations/{d['conversation_id']}")[1]["messages"]; check(msgs[-1]["author"] == "Collaborative report")
    check("Estimated cost" in rep and det["usage"]["unpriced_runs"] > 0, "ledger shows the estimated cost and flags unpriced calls")
    cmp_ = det["comparison"]; check(cmp_["majority_before"] == "up" and cmp_["changed_count"] == 1, cmp_)
    s, r = e.post(f"/api/tasks/{d['task_id']}/outcome", {"label": "Up"}); check(r["verdict"] == "improved" and r["correct_before"] == 2 and r["correct_after"] == 3, r)
    full = e.get(f"/api/tasks/{d['task_id']}")[1]
    check(full["usage"]["runs"] >= 3 + 3 + 3 + 1, full["usage"])

def t_hard_rounds_and_preflight(e):
    d = send(e, "debate with a hard cap", ["alpha", "beta"], research="off", max_rounds=1, soft_round_limit=3)
    det = wait_task(e, d["task_id"], "completed", 60); check(len(det["rounds"]) == 1, det["rounds"]); check("round_cap_reached" in ev_types(e, d["task_id"]), "hard cap event")
    check(e.post("/api/messages", {"content": "x", "models": models("alpha", "beta"), "options": {"max_rounds": 99}})[0] == 400, "invalid max_rounds")
    d = send(e, "UNCLEAR-TASK garbled", ["alpha", "beta"], research="off"); det = wait_task(e, d["task_id"], "completed", 30)
    check(not [r for r in det["runs"] if r["stage"] == "independent"], "an unclear request must not start the analysis"); check(det["task"]["plan"]["preflight"]["clear"] is False)
    msgs = e.get(f"/api/conversations/{d['conversation_id']}")[1]["messages"]; check(msgs[-1]["author"] == "Before starting" and "What exactly" in msgs[-1]["content"], msgs[-1])
    d = send(e, "UNCLEAR-TASK garbled", ["alpha", "beta"], research="off", preflight=False); det = wait_task(e, d["task_id"], "completed", 60)
    check(len([r for r in det["runs"] if r["stage"] == "independent"]) == 2 and not [r for r in det["runs"] if r["stage"] == "preflight"], "preflight can be turned off")

def t_rate_limits_and_synth_fallback(e):
    d = send(e, "limited model", ["limited"], fallback=False); t0 = time.time(); det = wait_task(e, d["task_id"], "completed", 30)
    check(time.time() - t0 >= 2.0, "the Retry-After hint (2s) must be honoured"); check("provider_wait" in ev_types(e, d["task_id"]), "UI is told about the wait")
    d = send(e, "synth fallback", ["synthfail", "alpha"], research="off", synthesizer="mock-gemini/synthfail"); det = wait_task(e, d["task_id"], "completed", 60)
    check("synthesizer_fallback" in ev_types(e, d["task_id"]), "fallback event"); check("Final report" in det["task"]["report"] and "No available model" not in det["task"]["report"], det["task"]["report"][:200])
    syn = [r for r in det["runs"] if r["stage"] == "synthesis"]; check(any(r["status"] == "failed" for r in syn) and any(r["status"] == "completed" for r in syn), syn)
    d = send(e, "small token budget", ["delta", "alpha"], research="off", synthesizer="mock-openai/delta") if False else None
    s_, d = e.post("/api/messages", {"content": "small token budget provider", "models": [{"provider": "mock-openai", "model": "delta"}, {"provider": "mock-gemini", "model": "alpha"}], "options": {"research": "off", "synthesizer": "mock-openai/delta"}}); check(s_ == 200, d)
    det = wait_task(e, d["task_id"], "completed", 60); mp = json.loads(http.client.HTTPConnection("127.0.0.1", MOCK_PORT) and urlopen_path("/_maxprompt"))
    check(mp["delta"] < 7200, f"requests to a provider with tpm=3000 must stay under its limit (max prompt chars {mp['delta']})")
def urlopen_path(path):
    c = http.client.HTTPConnection("127.0.0.1", MOCK_PORT); c.request("GET", path); return c.getresponse().read().decode()

def t_rotate_token(e):
    old = e.token; s, d, r = e.req("POST", "/api/session/rotate", {}, raw=True); check(s == 200, s)
    ck = r.getheader("Set-Cookie") or ""; check("aip_session=" in ck and "HttpOnly" in ck and old not in ck, ck)
    e.token = ck.split("aip_session=")[1].split(";")[0]; check(e.token != old and e.token == open(os.path.join(e.data, "secrets", "session.token")).read().strip())
    check(e.req("GET", "/api/session", auth=False, headers={"Cookie": f"aip_session={old}"})[0] == 401, "the old token must stop working"); check(e.get("/api/session")[0] == 200, "the new token works")

def t_soft_limit(e):
    d = send(e, "debate this", ["alpha", "beta"], research="off", soft_round_limit=1)
    wait_task(e, d["task_id"], "waiting_for_user", 40); check("round_limit_reached" in ev_types(e, d["task_id"]))
    check(e.post(f"/api/tasks/{d['task_id']}/continue", {"action": "bogus"})[0] == 400)
    check(e.post(f"/api/tasks/{d['task_id']}/continue", {"action": "continue"})[0] == 200)
    det = wait_task(e, d["task_id"], "completed", 60); check(len(det["rounds"]) == 2, det["rounds"])
    d = send(e, "debate and stop", ["alpha", "beta"], research="off", soft_round_limit=1)
    wait_task(e, d["task_id"], "waiting_for_user", 40); e.post(f"/api/tasks/{d['task_id']}/continue", {"action": "finish"})
    det = wait_task(e, d["task_id"], "completed", 60); check(len(det["rounds"]) == 1 and len(det["revisions"]) == 2, "finish ends the discussion but still produces revisions and the report")

def t_tools_and_approvals(e):
    ws = os.path.join(e.data, "workspace"); f = os.path.join(ws, "hello.txt")
    if os.path.exists(f): os.remove(f)
    d = send(e, "please write the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(e.get("/api/approvals")[1]["approvals"] == [], "creating a new file must not request approval")
    check(open(f).read() == "hi from mock", "file creation applied without approval")
    check(det["tool_calls"][0]["status"] == "completed" and det["tool_calls"][0]["op_class"] == "write_new")
    check(e.get("/api/approvals")[1]["approvals"] == [], "new file creation is allowed without approval")
    source = os.path.join(ws, "move-source.txt"); target = os.path.join(ws, "move-target.txt")
    open(source, "w").write("move me")
    moved = send(e, "please move the file move-source.txt", ["alpha"], tools=True); moved_detail = wait_task(e, moved["task_id"], "completed", 20)
    check(not os.path.exists(source) and open(target).read() == "move me", "move to a new path is applied")
    check(moved_detail["tool_calls"][0]["op_class"] == "move" and e.get("/api/approvals")[1]["approvals"] == [], "move to a new path does not request approval")
    open(source, "w").write("replacement source"); open(target, "w").write("preserve destination")
    replacing = send(e, "please move the file move-source.txt", ["alpha"], tools=True); wait_task(e, replacing["task_id"], "waiting_for_approval", 20)
    pending = e.get("/api/approvals")[1]["approvals"]; check(len(pending) == 1 and "replaces existing file" in pending[0]["summary"]["effect"], pending)
    e.post(f"/api/approvals/{pending[0]['id']}", {"decision": "deny"}); wait_task(e, replacing["task_id"], "completed")
    check(open(source).read() == "replacement source" and open(target).read() == "preserve destination", "denied replacement move leaves both files unchanged")
    call_id = det["tool_calls"][0]["id"]
    s, call = e.get(f"/api/tool_calls/{call_id}")
    check(s == 200 and call["tool_call"]["id"] == call_id and call["tool_call"]["tool"] == "write_file", call)
    check(call["tool_call"]["status"] == "completed" and "params" in call["tool_call"] and "started_at" in call["tool_call"], call)
    check(call["truncated"] is False and call["limit_bytes"] == 16 * 1024, call)
    db = sqlite3.connect(os.path.join(e.data, "database", "app.sqlite"))
    short_json = json.dumps({"authorization": "Bearer abcdef0123456789xyz", "message": "safe"})
    db.execute("UPDATE tool_calls SET result=? WHERE id=?", (short_json, call_id)); db.commit()
    s, short = e.get(f"/api/tool_calls/{call_id}")
    check(s == 200 and short["tool_call"]["result"]["message"] == "safe", short)
    check(short["tool_call"]["result"]["authorization"] == "Bearer [REDACTED]" and "abcdef0123" not in json.dumps(short), short)
    large_json = json.dumps({"secret": "sk-12345678901234567890", "payload": "é" * 9000}, ensure_ascii=False)
    db.execute("UPDATE tool_calls SET result=?, params=? WHERE id=?", (large_json, json.dumps({"authorization": "Bearer abcdef0123456789xyz"}), call_id)); db.commit(); db.close()
    s, full = e.get(f"/api/tool_calls/{call_id}")
    result = full["tool_call"]["result"]
    check(s == 200 and full["truncated"] is True and isinstance(result, str), full)
    check(len(result.encode("utf-8")) <= full["limit_bytes"] and "sk-12345678901234567890" not in result, "result must be UTF-8 byte-capped and redacted")
    exported = e.get(f"/api/conversations/{d['conversation_id']}/export")[1]
    exported_call = next(x for task in exported["tasks"] for x in task["tool_calls"] if x["id"] == call_id)
    check(exported_call["result_truncated"] is True and len(exported_call["result"].encode("utf-8")) <= 16 * 1024, exported_call)
    check("sk-12345678901234567890" not in json.dumps(exported_call) and exported_call["params"]["authorization"] == "Bearer [REDACTED]", exported_call)
    check(exported["diagnostics"]["tool_result_limit_bytes"] == 16 * 1024, exported["diagnostics"])
    db = sqlite3.connect(os.path.join(e.data, "database", "app.sqlite"))
    large_event = json.dumps({"payload": "é" * 18000}, ensure_ascii=False)
    db.execute("UPDATE task_events SET payload=? WHERE seq=(SELECT seq FROM task_events WHERE task_id=? LIMIT 1)", (large_event, d["task_id"]))
    db.commit(); db.close()
    exported = e.get(f"/api/conversations/{d['conversation_id']}/export")[1]
    exported_event = next(x for task in exported["tasks"] for x in task["events"] if x["task_id"] == d["task_id"])
    check(exported_event["payload_truncated"] is True and isinstance(exported_event["payload"], str), exported_event)
    check(len(exported_event["payload"].encode("utf-8")) <= 32 * 1024, "event payload must stay within its UTF-8 byte limit")
    legacy = e.get(f"/api/tasks/{d['task_id']}")[1]["tool_calls"][0]["result"]
    check(len(legacy) == 600, "task detail tool-call results remain limited to 600 characters")
    check(e.get("/api/tool_calls/tcall_missing")[0] == 404, "missing tool call returns 404")
    check(e.get("/api/tool_calls/not!valid")[0] == 400, "invalid tool-call ID is rejected")
    d = send(e, "please overwrite the file hello.txt", ["alpha"], tools=True); wait_task(e, d["task_id"], "waiting_for_approval", 20)
    s, a = e.get("/api/approvals"); check(len(a["approvals"]) == 1 and "Overwrite" in a["approvals"][0]["summary"]["effect"] and a["approvals"][0]["summary"]["requester"].endswith("alpha"), a)
    check(e.post(f"/api/approvals/{a['approvals'][0]['id']}", {"decision": "deny"})[0] == 200)
    det = wait_task(e, d["task_id"], "completed"); check(open(f).read() == "hi from mock", "denied overwrite must not change the file"); check(det["tool_calls"][0]["status"] == "denied")
    check(e.post(f"/api/approvals/{a['approvals'][0]['id']}", {"decision": "approve"})[0] == 409, "double decision")
    d = send(e, "please overwrite the file hello.txt", ["alpha"], tools=True); wait_task(e, d["task_id"], "waiting_for_approval", 20)
    aid = e.get("/api/approvals")[1]["approvals"][0]["id"]; e.post(f"/api/approvals/{aid}", {"decision": "approve"}); wait_task(e, d["task_id"], "completed")
    check(open(f).read() == "v2", "approved overwrite applied")
    d = send(e, "please delete the file hello.txt", ["alpha"], tools=True); wait_task(e, d["task_id"], "waiting_for_approval", 20)
    aid = e.get("/api/approvals")[1]["approvals"][0]["id"]; e.post(f"/api/approvals/{aid}", {"decision": "approve"}); wait_task(e, d["task_id"], "completed")
    check(not os.path.exists(f), "approved delete applied")
    check(e.req("PUT", "/api/settings", {"key": "approval.edit", "value": "allow"})[0] == 200)
    d = send(e, "please write the file hello.txt", ["alpha"], tools=True); wait_task(e, d["task_id"], "completed", 20)
    d = send(e, "please overwrite the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(open(f).read() == "v2" and det["tool_calls"][0]["status"] == "completed", "edit=allow applies without a prompt")
    check(e.get("/api/approvals")[1]["approvals"] == [], "edit=allow does not create an approval request")
    check(e.req("PUT", "/api/settings", {"key": "approval.edit", "value": "deny"})[0] == 200)
    d = send(e, "please overwrite the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(open(f).read() == "v2" and det["tool_calls"][0]["status"] == "denied", "edit=deny rejects the edit")
    check(e.req("PUT", "/api/settings", {"key": "approval.edit", "value": "ask"})[0] == 200)
    check(e.req("PUT", "/api/settings", {"key": "approval.delete", "value": "deny"})[0] == 200)
    d = send(e, "please delete the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(os.path.exists(f) and det["tool_calls"][0]["status"] == "denied", "delete=deny rejects deletion")
    check(e.req("PUT", "/api/settings", {"key": "approval.delete", "value": "ask"})[0] == 200)
    check(e.req("PUT", "/api/settings", {"key": "approval.edit", "value": "invalid"})[0] == 400, "only allow/ask/deny are valid approval levels")
    e.req("PUT", "/api/settings", {"key": "approval.edit", "value": "allow"})
    e.req("PUT", "/api/settings", {"key": "approval.delete", "value": "deny"})
    e.kill(); e.start()
    persisted = e.get("/api/settings")[1]["settings"]
    check(persisted["approval.edit"] == "allow" and persisted["approval.delete"] == "deny", "approval levels persist across engine restart")
    d = send(e, "please overwrite the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(open(f).read() == "v2" and det["tool_calls"][0]["status"] == "completed", "persisted edit=allow remains active after restart")
    d = send(e, "please delete the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(os.path.exists(f) and det["tool_calls"][0]["status"] == "denied", "persisted delete=deny remains active after restart")
    check(e.req("PUT", "/api/settings", {"key": "approval.delete", "value": "allow"})[0] == 200)
    d = send(e, "please delete the file hello.txt", ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed", 20)
    check(not os.path.exists(f) and det["tool_calls"][0]["status"] == "completed" and e.get("/api/approvals")[1]["approvals"] == [], "delete=allow deletes without asking")
    for phrase in ("please read outside the workspace", "please read secrets"):
        d = send(e, phrase, ["alpha"], tools=True); det = wait_task(e, d["task_id"], "completed")
        check(det["tool_calls"][0]["status"] == "rejected" and ("outside the workspace" in det["tool_calls"][0]["error"] or "traversal" in det["tool_calls"][0]["error"]), det["tool_calls"])

def t_stop_task(e):
    d = send(e, "slow request", ["slow"], fallback=False); wait_task(e, d["task_id"], "running", 10); time.sleep(0.5)
    check(e.req("POST", f"/api/tasks/{d['task_id']}/stop", body=None)[0] == 200, "legacy empty-body stop remains compatible")
    wait_task(e, d["task_id"], "cancelled", 10)
    check(e.post(f"/api/tasks/{d['task_id']}/stop")[0] == 409, "stopping a finished task")
    d = send(e, "stop all models", ["slow", "slow2"], research="off", preflight=False, fallback=False)
    wait_runs(e, d["task_id"], lambda rs: len([r for r in rs if r["stage"] == "independent" and r["status"] == "running"]) == 2)
    s, out = e.post(f"/api/tasks/{d['task_id']}/stop", {"scope": "all"})
    check(s == 200 and out["status"] == "cancelling" and set(out["stopped"]) == {"mock-gemini/slow", "mock-gemini/slow2"} and not out["remaining"], out)
    wait_task(e, d["task_id"], "cancelled", 10)

def wait_runs(e, tid, predicate, timeout=15):
    end = time.time() + timeout
    while time.time() < end:
        data = e.get(f"/api/tasks/{tid}")[1]
        if predicate(data["runs"]): return data
        time.sleep(0.1)
    raise AssertionError(f"runs for task {tid} did not reach the expected state")

def t_stop_model(e):
    d = send(e, "slow and fast model stop", ["slow", "alpha"], research="off", preflight=False, fallback=False)
    tid = d["task_id"]
    wait_runs(e, tid, lambda rs: any(r["model_ref"] == "mock-gemini/slow" and r["status"] == "running" for r in rs)
              and any(r["model_ref"] == "mock-gemini/alpha" and r["status"] == "completed" for r in rs))
    check(e.post(f"/api/tasks/{tid}/stop", {"scope": "model", "model_ref": "mock-gemini/not-in-task"})[0] == 400, "a model outside the task is rejected")
    s, out = e.post(f"/api/tasks/{tid}/stop", {"scope": "model", "model_ref": "mock-gemini/slow"})
    check(s == 200 and out["stopped"] == ["mock-gemini/slow"] and out["remaining"] == ["mock-gemini/alpha"] and out["status"] == "running", out)
    det = wait_task(e, tid, "completed", 60)
    check("Models stopped by user request" in det["task"]["report"], "report records the explicit user stop")
    check(det["task"]["plan"]["stopped_models"] == ["mock-gemini/slow"], det["task"]["plan"])
    check(det["comparison"]["model_count"] == 1, "stopped models are excluded from evaluation")
    slow_runs = [r for r in det["runs"] if r["model_ref"] == "mock-gemini/slow"]
    check(len(slow_runs) == 1 and slow_runs[0]["status"] == "cancelled" and slow_runs[0]["error"] == "stopped_by_user", slow_runs)
    check(e.post(f"/api/tasks/{tid}/stop", {"scope": "model", "model_ref": "mock-gemini/slow"})[0] == 409, "finished tasks cannot stop a model")

def t_stop_model_resume(e):
    d = send(e, "stop one then resume", ["slow", "slow2"], research="off", preflight=False, fallback=False)
    tid = d["task_id"]
    wait_runs(e, tid, lambda rs: len([r for r in rs if r["stage"] == "independent" and r["status"] == "running"]) == 2)
    s, out = e.post(f"/api/tasks/{tid}/stop", {"scope": "model", "model_ref": "mock-gemini/slow"})
    check(s == 200 and out["remaining"] == ["mock-gemini/slow2"], out)
    e.kill(); e.start()
    det = e.get(f"/api/tasks/{tid}")[1]; check(det["task"]["status"] == "interrupted", det["task"]["status"])
    check(e.post(f"/api/tasks/{tid}/resume")[0] == 200, "interrupted task can resume")
    det = wait_task(e, tid, "completed", 90)
    slow_runs = [r for r in det["runs"] if r["model_ref"] == "mock-gemini/slow"]
    check(len(slow_runs) == 1, f"stopped model was retried after resume: {slow_runs}")
    check(det["task"]["plan"]["stopped_models"] == ["mock-gemini/slow"])

class WS:
    def __init__(self, e, origin=None):
        self.s = socket.create_connection(("127.0.0.1", PORT), timeout=5); key = base64.b64encode(os.urandom(16)).decode()
        hdr = (f"GET /ws HTTP/1.1\r\nHost: 127.0.0.1:{PORT}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n"
               f"Origin: {origin or f'http://127.0.0.1:{PORT}'}\r\nCookie: aip_session={e.token}\r\n\r\n")
        self.s.sendall(hdr.encode()); self.buf = b""
        while b"\r\n\r\n" not in self.buf: self.buf += self.s.recv(4096)
        head, self.buf = self.buf.split(b"\r\n\r\n", 1); self.head = head.decode(); self.key = key
    def ok(self):
        acc = base64.b64encode(hashlib.sha1((self.key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
        return " 101 " in self.head and acc in self.head
    def frame(self, timeout=10):
        self.s.settimeout(timeout)
        def need(n):
            while len(self.buf) < n: self.buf += self.s.recv(65536)
            r, self.buf = self.buf[:n], self.buf[n:]; return r
        h = need(2); ln = h[1] & 0x7F
        if ln == 126: ln = struct.unpack(">H", need(2))[0]
        elif ln == 127: ln = struct.unpack(">Q", need(8))[0]
        return h[0] & 0x0F, need(ln)
    def send(self, text):
        p = text.encode(); m = os.urandom(4); body = bytes(b ^ m[i % 4] for i, b in enumerate(p))
        self.s.sendall(bytes([0x81, 0x80 | len(p)]) + m + body)

def t_websocket(e):
    w = WS(e, origin="http://evil.example.com"); check(" 403 " in w.head, "bad origin must be rejected: " + w.head)
    w = WS(e); check(w.ok(), w.head); op, pl = w.frame(); check(json.loads(pl)["type"] == "hello")
    w.send('{"type":"ping"}'); op, pl = w.frame(); check(json.loads(pl)["type"] == "pong")
    d = send(e, "ws live test", ["alpha"]); seen = set(); t0 = time.time()
    while time.time() - t0 < 15 and "report_ready" not in seen:
        op, pl = w.frame(); m = json.loads(pl)
        if m.get("task_id") == d["task_id"]: seen.add(m["type"]); check(m["v"] == 1 and "seq" in m)
    check({"task_status", "model_run", "report_ready"} <= seen, seen)
    s, ev = e.get(f"/api/events?after=0"); check(len(ev["events"]) > 5 and ev["last_seq"] >= ev["events"][-1]["seq"], "event log replay")

def t_misc_api(e):
    tools = e.get("/api/tools")[1]["tools"]
    check(tools[0]["name"] == "list_directory"); browser = next(t for t in tools if t["name"] == "browser_open")
    check(browser["read_only"] and "Chromium/Selenium" in browser["description"])
    check(e.get("/api/nope")[0] == 404); check(e.req("DELETE", "/api/health")[0] == 405)
    check(e.req("PUT", "/api/settings", {"key": "ui.theme", "value": "dark"})[0] == 200 and e.get("/api/settings")[1]["settings"]["ui.theme"] == "dark")
    check(e.req("PUT", "/api/settings", {"key": "search.engine", "value": "ddg"})[0] == 200)
    check(e.get("/api/settings")[1]["settings"]["search.engine"] == "ddg", "search engine selection persists in settings")
    check(open(os.path.join(e.data, "search-engine")).read().strip() == "ddg", "search engine selection is mirrored for run.sh")
    check(e.req("PUT", "/api/settings", {"key": "search.engine", "value": "invalid"})[0] == 400, "invalid search engine is rejected")
    check(e.req("PUT", "/api/settings", {"key": "search.engine", "value": "rustxng"})[0] == 200)
    check(e.req("PUT", "/api/settings", {"key": "Bad Key", "value": "x"})[0] == 400)
    check(e.post("/api/messages", {"content": "", "models": models("alpha")})[0] == 400); check(e.post("/api/messages", {"content": "x", "models": []})[0] == 400)
    check(e.post("/api/messages", {"content": "x", "models": models("alpha", "beta", "gamma", "slow", "flaky", "broken", "alpha", "beta", "gamma")})[0] == 400, "too many models")
    check(e.post("/api/messages", {"content": "x", "models": [{"provider": "mock-openai", "model": "nope"}]})[0] == 400)
    s, d = e.get("/api/health"); check(d["status"] == "ok" and d["metrics"]["tokens_in"] > 0 and d["metrics"]["tasks_completed"] >= 1)
    d = send(e, "delete me", ["alpha"]); wait_task(e, d["task_id"], "completed")
    check(e.req("DELETE", f"/api/conversations/{d['conversation_id']}")[0] == 200 and e.get(f"/api/conversations/{d['conversation_id']}")[0] == 404)

def t_recovery(e):
    d = send(e, "recover me", ["alpha", "slow"], research="off"); time.sleep(1.2); e.kill(); e.start()
    det = e.get(f"/api/tasks/{d['task_id']}")[1]; check(det["task"]["status"] == "interrupted", det["task"]["status"]); check("task_status" in ev_types(e, d["task_id"]))
    before = json.loads(urlopen_stats()).get("alpha", 0)
    check(e.post(f"/api/tasks/{d['task_id']}/resume")[0] == 200); det = wait_task(e, d["task_id"], "completed", 120)
    reused = [x for x in e.get(f"/api/tasks/{d['task_id']}/events")[1]["events"] if x["type"] == "model_run" and x["data"].get("reused")]
    check(len(reused) >= 1, "completed runs must be reused after a restart (checkpoint)"); check("Final report" in det["task"]["report"])
    check(e.post(f"/api/tasks/{d['task_id']}/resume")[0] == 409, "completed tasks cannot be resumed")

def t_shutdown(e):
    d = send(e, "slow request", ["slow"], fallback=False); wait_task(e, d["task_id"], "running", 10)
    s, r = e.post("/api/shutdown"); check(s == 409 and r["error"]["code"] == "tasks_running", r)
    s, r = e.post("/api/shutdown", {"force": True}); check(s == 200 and r["interrupted_tasks"] == 1, r)
    e.proc.wait(15); check(e.proc.returncode == 0, f"clean exit expected, got {e.proc.returncode}")
    e.start(); det = e.get(f"/api/tasks/{d['task_id']}")[1]; check(det["task"]["status"] == "interrupted", det["task"]["status"])

TESTS = [t_security, t_provider_keys, t_logos_and_pricing, t_single_chat, t_openai_adapter, t_fallback_and_retry, t_searxng_diagnostics, t_collaboration, t_hard_rounds_and_preflight, t_rate_limits_and_synth_fallback, t_soft_limit, t_tools_and_approvals, t_stop_task, t_stop_model, t_stop_model_resume, t_websocket, t_misc_api, t_recovery, t_rotate_token, t_shutdown]

def main():
    flt = sys.argv[1] if len(sys.argv) > 1 else ""
    tmp = tempfile.mkdtemp(prefix="aip-test-"); mock = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests", "system", "mock_provider.py"), str(MOCK_PORT)])
    wait_port(MOCK_PORT); e = Engine(tmp); e.prepare(); e.start(); ok = True
    try:
        for t in TESTS:
            if flt and flt not in t.__name__: continue
            t0 = time.time()
            try: t(e); print(f"PASS {t.__name__} ({time.time() - t0:.1f}s)")
            except Exception as ex:
                ok = False; print(f"FAIL {t.__name__}: {ex}"); traceback.print_exc(limit=3)
    finally:
        e.stop(); mock.terminate()
        if not ok: print("logs kept in", tmp)
        else: shutil.rmtree(tmp, ignore_errors=True)
    print("ALL PASSED" if ok else "FAILURES"); sys.exit(0 if ok else 1)
if __name__ == "__main__":
    main()
