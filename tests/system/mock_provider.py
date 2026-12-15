#!/usr/bin/env python3
"""Mock of Gemini / OpenAI-compatible / SearXNG endpoints used by the system tests (no network, no keys)."""
import json, re, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

STATS, LOCK, FLAKY, MAXP = {}, threading.Lock(), {}, {}
LABELS = {"alpha": "up", "beta": "down", "gamma": "up", "delta": "up"}

def bump(model):
    with LOCK:
        STATS[model] = STATS.get(model, 0) + 1

def reply(model, system, msgs):
    u = msgs[-1][1]; first_user = next((t for r, t in msgs if r == "user"), "")
    if "clear enough for several AI analysts" in system:
        if "UNCLEAR-TASK" in u:
            return json.dumps({"clear": False, "question": "What exactly do you want the models to do?", "reason": "garbled request"})
        return json.dumps({"clear": True, "question": "", "reason": "ok"})
    if model == "synthfail" and "neutral synthesizer" in u:
        raise RuntimeError("synthesizer boom")
    if model in ("slow", "slow2"):
        time.sleep(4)
    if "You write web search queries" in system:
        if "SEARXNG-JSON-DISABLED" in u: return '{"queries":["searxng-json-disabled"]}'
        if "SEARXNG-NON-JSON" in u: return '{"queries":["searxng-non-json"]}'
        return '{"queries":["gold price today","XAU USD outlook"]}'
    if "neutral synthesizer" in u:
        return "# Final report\n\nMock synthesis. Agreement is partial; see the ledger below. [S1]"
    if "Give your FINAL position" in u:
        lbl = "up"; changed = model == "beta"
        return json.dumps({"final_position": f"{model} final: {lbl}", "changed": changed, "what_changed": ["adopted the majority view"] if changed else [],
                           "reason": "convinced by evidence [S1]" if changed else "kept my position", "evidence": ["S1"],
                           "remaining_objections": [] if changed else ["beta ignored the volatility risk"], "label": lbl, "confidence": 0.7})
    m = re.search(r"DISCUSSION ROUND (\d+)", u)
    if m:
        rnd = int(m.group(1)); conv = rnd >= 2
        return (f"Critique by {model} in round {rnd}: I accept some points and reject others. [S1]\n```json\n"
                + json.dumps({"stance": "maintain", "remaining_disagreements": [] if conv else ["label differs"], "converged": conv}) + "\n```")
    if "Analyse the task independently" in u:
        lbl = LABELS.get(model, "up"); cite = " Evidence [S1]." if "[S1]" in u else ""
        return (f"Analysis by {model}.{cite}\n```json\n" + json.dumps({"conclusion": lbl, "label": lbl, "confidence": 0.6}) + "\n```")
    if "TOOLS" in system:
        if u.startswith("TOOL RESULT"):
            return "Done. Tool said: " + u[:120].replace("\n", " ")
        if "run Bash command" in first_user:
            return '```tool\n{"name":"run_bash","args":{"command":"printf nexus-bash-test"}}\n```'
        if "delete the file" in first_user:
            return '```tool\n{"name":"delete_file","args":{"path":"hello.txt"}}\n```'
        if "move the file" in first_user:
            return '```tool\n{"name":"move_file","args":{"from":"move-source.txt","to":"move-target.txt"}}\n```'
        if "overwrite the file" in first_user:
            return '```tool\n{"name":"write_file","args":{"path":"hello.txt","content":"v2","mode":"overwrite"}}\n```'
        if "write the file" in first_user:
            return '```tool\n{"name":"write_file","args":{"path":"hello.txt","content":"hi from mock"}}\n```'
        if "read outside" in first_user:
            return '```tool\n{"name":"read_file","args":{"path":"../../etc/passwd"}}\n```'
        if "read secrets" in first_user:
            return '```tool\n{"name":"read_file","args":{"path":"/etc/hostname"}}\n```'
    return f"Mock reply from {model}: " + first_user[:40].replace("\n", " ")

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def _send(self, code, obj):
        b = json.dumps(obj).encode(); self.send_response(code); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b))); self.end_headers()
        try: self.wfile.write(b)
        except (BrokenPipeError, ConnectionResetError): pass  # expected when a test cancels an in-flight request
    def do_GET(self):
        u = urlparse(self.path); q = parse_qs(u.query)
        if u.path == "/_stats":
            return self._send(200, STATS)
        if u.path == "/_maxprompt":
            return self._send(200, MAXP)
        if u.path == "/search":
            qq = q.get('q', [''])[0]
            if qq == "searxng-json-disabled": return self._send(403, {"error": "JSON format disabled"})
            if qq == "searxng-non-json":
                b = b"<html><body>HTML response; JSON format is disabled</body></html>"
                self.send_response(200); self.send_header("Content-Type", "text/html"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b); return
            res = [{"title": f"Result {i} for {qq}", "url": f"https://example.org/page{i}", "content": f"Snippet {i} about gold prices.", "engine": "mock"} for i in range(1, 4)]
            res.insert(1, {"title": "Gold price study notes", "url": "https://www.scribd.com/doc/123", "content": "gold price document", "engine": "mock"})
            res.insert(3, {"title": "Banana bread recipe", "url": "https://example.org/banana", "content": "flour sugar butter", "engine": "mock"})
            return self._send(200, {"results": res})
        if u.path.endswith("/models"):
            if "openai" in u.path:
                return self._send(200, {"data": [{"id": "delta"}, {"id": "whisper-x"}, {"id": "epsilon"}]})
            return self._send(200, {"models": [{"name": "models/alpha", "displayName": "Alpha", "supportedGenerationMethods": ["generateContent"]},
                                                {"name": "models/embed-1", "supportedGenerationMethods": ["embedContent"]}]})
        self._send(404, {"error": {"message": "not found"}})
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0)); body = json.loads(self.rfile.read(n) or b"{}")
        u = urlparse(self.path)
        if ":generateContent" in u.path:
            model = u.path.split("/models/")[1].split(":")[0]
            if not self.headers.get("x-goog-api-key"): return self._send(401, {"error": {"message": "missing key"}})
            system = " ".join(p["text"] for p in body.get("systemInstruction", {}).get("parts", []))
            msgs = [("assistant" if c["role"] == "model" else "user", c["parts"][0]["text"]) for c in body["contents"]]
            kind = "gemini"
        elif u.path.endswith("/chat/completions"):
            model = body["model"]
            if not (self.headers.get("Authorization") or "").startswith("Bearer "): return self._send(401, {"error": {"message": "missing key"}})
            system = " ".join(m["content"] for m in body["messages"] if m["role"] == "system")
            msgs = [(m["role"], m["content"]) for m in body["messages"] if m["role"] != "system"]
            kind = "openai"
        else:
            return self._send(404, {"error": {"message": "not found"}})
        bump(model)
        with LOCK: MAXP[model] = max(MAXP.get(model, 0), sum(len(t) for _, t in msgs))
        if model == "limited":
            with LOCK:
                FLAKY[model] = FLAKY.get(model, 0) + 1
                if FLAKY[model] == 1: return self._send(429, {"error": {"message": "Rate limit reached for model `limited` on tokens per minute (TPM): Limit 8000, Used 2628, Requested 7669. Please try again in 2s. Need more tokens?"}})
        if model == "broken": return self._send(500, {"error": {"message": "internal failure (mock)"}})
        if model == "flaky":
            with LOCK:
                FLAKY[model] = FLAKY.get(model, 0) + 1
                if FLAKY[model] == 1: return self._send(503, {"error": {"message": "overloaded (mock)"}})
        try: text = reply(model, system, msgs)
        except RuntimeError as ex: return self._send(500, {"error": {"message": str(ex)}})
        pt = sum(len(t) for _, t in msgs) // 4 + 1; ct = len(text) // 4 + 1
        if kind == "gemini":
            return self._send(200, {"candidates": [{"content": {"parts": [{"text": text}]}, "finishReason": "STOP"}], "usageMetadata": {"promptTokenCount": pt, "candidatesTokenCount": ct}})
        return self._send(200, {"choices": [{"message": {"role": "assistant", "content": text}}], "usage": {"prompt_tokens": pt, "completion_tokens": ct}})

if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 18081
    ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()
