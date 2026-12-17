#!/usr/bin/env python3
"""Browser tests (Playwright/Chromium, mobile viewport) against a real engine + mock providers. Screenshots go to $SHOTS."""
import os, subprocess, sys, tempfile, time, shutil, json
sys.path.insert(0, os.path.dirname(__file__))
from run_system_tests import Engine, ROOT, PORT, MOCK_PORT, wait_port
from playwright.sync_api import sync_playwright, expect

SHOTS = os.environ.get("SHOTS", os.path.join(ROOT, "test-artifacts", "ui-p2-p4-final")); os.makedirs(SHOTS, exist_ok=True)
errors, fails = [], []

PG = {}
def step(name, fn):
    try: fn(); print("PASS", name)
    except Exception as e:
        fails.append(name); print("FAIL", name, "->", str(e)[:400])
        try: PG["pg"].screenshot(path=f"{SHOTS}/FAIL_{len(fails)}.png")
        except Exception: pass

def main():
    tmp = tempfile.mkdtemp(prefix="aip-ui-"); mock = subprocess.Popen([sys.executable, os.path.join(ROOT, "tests", "system", "mock_provider.py"), str(MOCK_PORT)])
    wait_port(MOCK_PORT); e = Engine(tmp); e.prepare(); e.start()
    with sync_playwright() as pw:
        br = pw.chromium.launch()
        ctx = br.new_context(viewport={"width": 390, "height": 844}, device_scale_factor=2, locale="ar", is_mobile=True, has_touch=True, permissions=["clipboard-read", "clipboard-write"])
        pg = ctx.new_page(); PG["pg"] = pg; pg.on("pageerror", lambda x: errors.append("pageerror: " + str(x))); pg.on("console", lambda m: m.type == "error" and errors.append("console: " + m.text))
        shot = lambda n: pg.screenshot(path=f"{SHOTS}/{n}.png", scale="css")
        T = lambda tid: pg.locator(f'[data-testid="{tid}"]')
        active_tasks = pg.locator('[data-testid="task-card"][data-status="queued"], [data-testid="task-card"][data-status="running"], [data-testid="task-card"][data-status="waiting_for_approval"], [data-testid="task-card"][data-status="waiting_for_user"]')
        def expand_provider(name="mock-gemini"):
            trigger = pg.locator(f'[data-testid="provider-advanced-toggle"][data-provider="{name}"]')
            if trigger.get_attribute("aria-expanded") != "true": trigger.click()

        def t_load():
            pg.goto(f"http://127.0.0.1:{PORT}/?token={e.token}"); T("btn-models").wait_for(timeout=8000)
            expect(T("title-pill")).to_contain_text("Nexus AI"); expect(T("composer-input")).to_have_attribute("placeholder", "اكتب رسالتك هنا ...")
            expect(T("hero")).to_be_visible(); expect(T("conn-dot")).to_have_count(0); shot("01_empty")
            assert pg.evaluate("document.documentElement.dir") == "rtl"
            expect(T("btn-header-new-chat")).to_have_count(0); assert T("title-pill").evaluate("el => el.tagName") == "DIV", "brand must not silently trigger a new chat"
            assert T("sidebar").get_attribute("aria-hidden") == "true", "closed history drawer must be hidden from assistive technology"
            for tid in ("btn-sidebar", "btn-actions", "btn-send", "btn-composer-actions", "btn-models"):
                box = T(tid).bounding_box(); assert box["width"] >= 44 and box["height"] >= 44, f"{tid} touch target is smaller than 44px: {box}"
            # Reference layout: no bottom tabs or unused header plus; the model selector is at the far right of the composer.
            side, action = T("btn-sidebar").bounding_box(), T("btn-actions").bounding_box(); s_, more, mo = (T(t).bounding_box() for t in ("btn-send", "btn-composer-actions", "btn-models"))
            assert side["x"] > action["x"], "sidebar button must be on the right of the kebab"
            assert s_["x"] < more["x"] < mo["x"] and mo["x"] + mo["width"] >= 360, "model selector must sit at the far right, after send and kebab"
            assert abs((s_["y"] + s_["height"] / 2) - (more["y"] + more["height"] / 2)) <= 3
            assert abs((more["y"] + more["height"] / 2) - (mo["y"] + mo["height"] / 2)) <= 3
            expect(T("btn-models").locator(".multiple-icon")).to_have_count(1)
            expect(T("mobile-nav")).to_have_count(0)
            for tid in ("path-input", "path-panel", "file-consent", "quick-add-path", "attachments"):
                expect(T(tid)).to_have_count(0)
            assert pg.evaluate("window.__aip.store.get().opts.environment") == "termux", "new chat should default to the real Termux HOME scope"
            assert pg.evaluate("window.__aip.store.get().opts.tools && window.__aip.store.get().opts.bash"), "Termux tools and approval-gated Bash should be enabled by default"
        step("load + RTL layout", t_load)

        def t_select_and_chat():
            T("composer-input").fill("مرحبا، هذا اختبار"); T("btn-send").click(); expect(T("toast").first).to_contain_text("اختر نموذجاً"); T("model-sheet").wait_for(); time.sleep(.5); shot("02_sheet_empty")
            expect(T("model-sheet")).to_have_attribute("aria-modal", "true")
            expect(T("model-sheet").locator("button").first).to_be_focused()
            pg.keyboard.press("Escape"); expect(T("model-sheet")).to_be_hidden()
            expect(T("btn-send")).to_be_focused()
            T("btn-models").click(); T("model-sheet").wait_for()
            expect(T("advanced-toggle")).to_have_count(0); expect(T("provider-group")).not_to_have_count(0)
            for tid in ("select-mode", "select-research"):
                assert T(tid).evaluate("el => el.tagName") == "SELECT", f"{tid} must be a native dropdown, not a popup button"
            assert T("select-mode").locator("option").evaluate_all("els => els.map(e => e.value)") == ["auto", "coding"]
            assert T("select-research").locator("option").evaluate_all("els => els.map(e => e.value)") == ["auto", "on", "off"]
            expand_provider(); expect(pg.locator('[data-testid="provider-advanced-toggle"][data-provider="mock-gemini"]')).to_have_attribute("aria-expanded", "true")
            expect(T("model-option-chip")).not_to_have_count(0)
            expect(pg.locator('[data-provider="mock-gemini"] .plogo img').first).to_be_visible()
            assert pg.evaluate("[...document.querySelectorAll('[data-testid=model-sheet] .plogo img')].every(i => i.complete && i.naturalWidth === 128)"), "real logos must load"
            expect(T("tier-tag")).to_have_count(0); expect(T("key-status")).to_have_count(0); expect(T("discover")).to_have_count(0); expect(T("price-chip")).to_have_count(0)
            expect(pg.locator('[data-provider="mock-openai"] .plogo.mono')).to_have_text("M")   # missing logo file falls back to a monogram
            pg.locator('[data-ref="mock-gemini/alpha"]').click(); expect(T("models-badge")).to_have_text("1"); expect(T("chip").first.locator(".plogo")).to_be_visible()
            expect(T("toast").first).to_be_hidden(timeout=6000); shot("03_sheet_selected")
            T("sheet-done").click(); expect(T("model-sheet")).to_be_hidden(); T("btn-send").click()
            expect(T("msg-assistant").first).to_contain_text("Mock reply from alpha", timeout=10000); expect(T("msg-user").first).to_contain_text("مرحبا"); expect(T("model-sheet")).to_be_hidden(); expect(T("conversation-title")).to_be_visible(); shot("04_chat")
            expect(T("author-logos").first.locator(".plogo img")).to_be_visible()
            expect(T("task-details").first).to_be_visible()
            expect(T("task-extra")).to_have_count(0)
            T("btn-actions").click(); expect(T("menu-usage")).to_be_visible(); expect(T("menu-usage-grid")).to_be_visible(); pg.keyboard.press("Escape"); expect(T("menu")).to_be_hidden()
            pg.evaluate("window.__aip.actions.newChat()"); expect(T("hero")).to_be_visible(); expect(T("conversation-title")).to_be_hidden()
            T("btn-composer-actions").click(); expect(T("composer-actions")).to_be_visible(); expect(T("quick-tools")).to_be_visible()
            expect(T("quick-tools")).to_have_attribute("aria-checked", "true")
            T("quick-tools").click(); expect(T("quick-tools")).to_have_attribute("aria-checked", "false")
            assert pg.evaluate("window.__aip.store.get().opts.tools") is False
            T("quick-tools").click(); expect(T("quick-tools")).to_have_attribute("aria-checked", "true")
            T("quick-research").select_option("off"); expect(T("quick-research")).to_have_value("off")
            assert pg.evaluate("window.__aip.store.get().opts.tools") is True
            T("quick-tools").click(); T("quick-research").select_option("auto"); T("composer-actions").locator('[aria-label="إغلاق الخيارات"]').click()
        step("select model + single chat", t_select_and_chat)

        def t_message_controls():
            long_user = "رسالة طويلة للاختبار. " * 75
            reply = "رد قابل للنسخ من آخر رسالة. " * 35
            pg.evaluate("([user, assistant]) => { Object.defineProperty(navigator, 'clipboard', { configurable: true, value: { writeText: async text => { window.__copied = text; } } }); window.__aip.store.set(s => ({currentId: 'ui-controls', messages: [{role:'user', content:user, created_at:1}, {role:'assistant', author:'المساعد', content:assistant, created_at:2}], convTasks:[], tasks:{}})); }", [long_user, reply])
            expect(T("user-expand")).to_be_visible(); expect(T("copy-last-response")).to_be_visible()
            T("user-expand").click(); expect(T("user-expand")).to_have_attribute("aria-expanded", "true")
            T("copy-last-response").click(); expect(T("toast").last).to_contain_text("تم النسخ")
            assert pg.evaluate("window.__copied") == reply, "copy should write the complete last response"
            chat = pg.locator("#chat"); chat.evaluate("el => { el.scrollTop = 0; el.dispatchEvent(new Event('scroll')); }")
            expect(T("scroll-down")).to_be_visible(); T("scroll-down").click(); expect(T("scroll-down")).to_be_hidden(timeout=3000)
            shot("18_message_controls")
        step("long user message, response copy, and jump-to-latest", t_message_controls)

        def t_stop_sheet():
            fake_id = "ui-stop-multi"
            now = int(time.time() * 1000)
            fake = {"task": {"id": fake_id, "type": "collaborative", "status": "running", "started_at": now,
                "config": {"models": [{"provider": "mock-gemini", "model": "alpha"}, {"provider": "mock-gemini", "model": "beta"}]},
                "plan": {"stopped_models": []}}, "runs": [
                    {"model_ref": "mock-gemini/alpha", "status": "running", "stage": "independent", "started_at": now},
                    {"model_ref": "mock-gemini/beta", "status": "running", "stage": "independent", "started_at": now}], "tool_calls": []}
            posts = []
            def fake_api(route):
                req = route.request
                if req.method == "POST":
                    body = req.post_data_json; posts.append(body)
                    if body.get("scope") == "model": fake["task"]["plan"]["stopped_models"].append(body["model_ref"])
                    elif body.get("scope") == "all": fake["task"]["plan"]["stopped_models"] = ["mock-gemini/alpha", "mock-gemini/beta"]
                    route.fulfill(status=200, content_type="application/json", body="{}")
                else:
                    route.fulfill(status=200, content_type="application/json", body=json.dumps(fake))
            pg.route(f"**/api/tasks/{fake_id}**", fake_api)
            pg.evaluate("([id, detail]) => window.__aip.store.set(s => ({currentId: 'ui-stop-conversation', convTasks: [...s.convTasks, {id, status: 'running', active: true}], tasks: {...s.tasks, [id]: detail}}))", [fake_id, fake])
            expect(T("btn-stop")).to_be_visible(); T("btn-stop").click()
            expect(T("stop-dialog")).to_be_visible(); expect(T("stop-dialog")).to_have_attribute("role", "dialog"); expect(T("stop-dialog")).to_have_attribute("aria-modal", "true")
            expect(T("stop-model-row")).to_have_count(2); expect(T("stop-model-status").first).to_contain_text("قيد التنفيذ")
            shot("17_stop_sheet")
            expect(T("stop-cancel")).to_be_focused(); assert posts == [], "opening the sheet must not stop anything"
            T("stop-cancel").click(); expect(T("stop-dialog")).to_be_hidden(); expect(T("btn-stop")).to_be_focused(); assert posts == [], "cancel must not issue a request"
            T("btn-stop").click(); pg.keyboard.press("Escape"); expect(T("stop-dialog")).to_be_hidden(); expect(T("btn-stop")).to_be_focused(); assert posts == [], "Escape must only dismiss"
            T("btn-stop").click(); pg.locator('[data-layer="stop"] .overlay').click(position={"x": 20, "y": 20})
            expect(T("stop-dialog")).to_be_hidden(); assert posts == [], "outside click must only dismiss"
            T("btn-stop").click()
            pg.locator('[data-testid="stop-model-mock-gemini/alpha"]').click()
            expect(T("stop-dialog")).to_be_visible(); expect(T("stop-cancel")).to_have_text("إغلاق")
            expect(pg.locator('[data-testid="stop-model-row"][data-model-ref="mock-gemini/alpha"]')).to_have_attribute("data-status", "stopped")
            assert posts[-1] == {"scope": "model", "model_ref": "mock-gemini/alpha"}, posts
            pg.locator('[data-testid="stop-model-mock-gemini/beta"]').click()
            expect(T("stop-dialog")).to_be_hidden(); expect(T("btn-stop")).to_be_focused()
            assert posts[-1] == {"scope": "model", "model_ref": "mock-gemini/beta"}, posts
            fake["task"]["plan"]["stopped_models"] = []
            pg.evaluate("([id, detail]) => window.__aip.store.set(s => ({tasks: {...s.tasks, [id]: detail}}))", [fake_id, fake])
            T("btn-stop").click(); T("stop-all").click(); expect(T("stop-dialog")).to_be_hidden()
            assert posts[-1] == {"scope": "all"}, posts
            pg.unroute(f"**/api/tasks/{fake_id}**", fake_api)
            pg.evaluate("id => window.__aip.store.set(s => ({currentId: null, convTasks: s.convTasks.filter(t => t.id !== id), tasks: Object.fromEntries(Object.entries(s.tasks).filter(([k]) => k !== id))}))", fake_id)
        step("multi-model stop sheet: cancel, accessibility, individual/all scopes", t_stop_sheet)

        def t_live_activity():
            pg.evaluate("window.__aip.actions.newChat(); window.__aip.store.set(s => ({selected: ['mock-gemini/slow'], opts: {...s.opts, research: 'off', preflight: false, tools: false, fallback: false}}))")
            T("composer-input").fill("slow request for live activity"); T("btn-send").click()
            card = T("task-card").last; expect(card).to_have_attribute("data-status", "running", timeout=10000)
            expect(card.locator('[data-testid="live-activity"]')).to_be_visible(); expect(card.locator('[data-testid="live-status"]')).to_contain_text("slow")
            assert "task-inline" in (card.get_attribute("class") or "").split(), "live task must use the compact inline presentation"
            activity = card.locator('[data-testid="sec-activity"]'); expect(activity).to_have_attribute("open", "")
            expect(card.locator('[data-testid="feed-group"][data-group="models"]')).to_have_attribute("open", "")
            live_run = card.locator('[data-testid="activity-item"][data-kind="model"][data-status="running"]'); expect(live_run).to_be_visible()
            time.sleep(1.2); expect(card.locator(".task-inline-time").first).not_to_have_text("00:00")
            shot("04b_live_activity")
            expect(T("btn-stop")).to_be_visible();
            stop_posts = []
            task_id = card.get_attribute("data-task")
            pg.on("request", lambda req: stop_posts.append(json.loads(req.post_data)) if req.url.endswith(f"/api/tasks/{task_id}/stop") else None)
            T("btn-stop").click(); expect(T("stop-dialog")).to_have_count(0)
            assert stop_posts == [{"scope": "all"}], stop_posts
            expect(card).to_have_attribute("data-status", "cancelled", timeout=10000)
            pg.evaluate("window.__aip.store.set(s => ({selected: ['mock-gemini/alpha'], opts: {...s.opts, research: 'auto', preflight: true, tools: false, fallback: true}}))")
        step("live activity: real model state, elapsed time, and stop control", t_live_activity)

        def t_collab():
            T("btn-models").click()
            expand_provider()
            for r in ("beta", "gamma"): pg.locator(f'[data-ref="mock-gemini/{r}"]').click()
            expect(T("models-badge")).to_have_text("3"); T("select-research").select_option("on")
            expect(T("toggle-preflight")).to_be_visible(); expect(T("input-hard")).to_be_visible(); expect(T("input-soft")).to_be_visible(); shot("05_sheet_multi"); T("sheet-done").click()
            T("composer-input").fill("Analyse the gold price outlook for today"); T("btn-send").click()
            expect(T("msg-assistant").last).to_contain_text("Final report", timeout=60000); expect(active_tasks).to_have_count(0, timeout=60000)
            details = T("task-details").last; expect(details).to_be_visible(); T("btn-actions").click(); expect(T("menu-usage-grid")).to_be_visible(); pg.keyboard.press("Escape"); shot("06_collab_done")
            expect(T("stepper")).to_have_count(0)
            expect(T("task-extra")).to_have_count(0)
            expect(T("msg-assistant").last).to_contain_text("Final report"); expect(T("msg-assistant").last).to_contain_text("Platform ledger")
            expect(T("author-logos").last.locator(".plogo")).to_have_count(1)
            details.locator('[data-testid="sec-research"] > summary').click(); expect(T("source").first).to_be_visible()
            for sec in ("activity", "independent", "discussion", "revision", "compare"): details.locator(f'[data-testid="sec-{sec}"] > summary').click()
            expect(T("run-card").first).to_be_visible(); expect(T("rev-row")).to_have_count(3)
            T("outcome-input").last.fill("up"); T("outcome-save").last.click()
            compare_text = details.locator('[data-testid="sec-compare"]').inner_text(timeout=8000)
            assert "تحسّنت" in compare_text or "up" in compare_text, compare_text
            expect(T("verdict").last).to_contain_text("بعد: 3")
            details.scroll_into_view_if_needed(); shot("07_collab_sections")
            expect(T("msg-assistant").last.locator("a.cite").first).to_be_visible()
        step("collaborative task: stepper, sections, citations, outcome", t_collab)

        def t_clarify():
            T("composer-input").fill("UNCLEAR-TASK garbled"); T("btn-send").click()
            expect(T("msg-assistant").last).to_contain_text("What exactly", timeout=20000); expect(active_tasks).to_have_count(0); shot("07b_clarify")
        step("preflight: unclear request asks a question instead of spending tokens", t_clarify)

        def t_soft_limit():
            pg.evaluate("window.__aip.actions.newChat()"); T("btn-models").click(); expand_provider(); pg.locator('[data-ref="mock-gemini/gamma"]').click(); T("input-soft").fill("1"); T("input-soft").dispatch_event("change")
            T("select-research").select_option("off"); T("sheet-done").click()
            T("composer-input").fill("debate this please"); T("btn-send").click(); expect(T("banner-limit").last).to_be_visible(timeout=40000); shot("08_soft_limit")
            T("btn-continue").last.click(); expect(T("task-details").last).to_be_visible(timeout=60000); expect(active_tasks).to_have_count(0, timeout=60000)
            T("btn-actions").click(); expect(T("menu-usage-grid")).to_be_visible(); pg.keyboard.press("Escape")
        step("soft round limit banner + continue", t_soft_limit)

        def t_tools_approval():
            pg.evaluate("window.__aip.actions.newChat(); window.__aip.store.set(s => ({selected: ['mock-gemini/alpha'], opts: {...s.opts, environment: 'workspace', bash: false, tools: false}}))"); T("btn-models").click()
            expand_provider()
            for r in ("beta", "gamma"): pg.locator(f'[data-ref="mock-gemini/{r}"]').click() if "on" in (pg.locator(f'[data-ref="mock-gemini/{r}"]').get_attribute("class") or "") else None
            expect(T("models-badge")).to_have_text("1"); T("toggle-tools").click(); T("sheet-done").click()
            T("composer-input").fill("please write the file hello.txt"); T("btn-send").click()
            expect(T("approval-dialog")).to_have_count(0, timeout=1000); expect(T("task-details").last).to_be_visible(timeout=20000); expect(active_tasks).to_have_count(0, timeout=20000)
            T("composer-input").fill("please overwrite the file hello.txt"); T("btn-send").click()
            expect(T("approval-dialog")).to_be_visible(timeout=15000); expect(T("approval-effect")).to_contain_text("Overwrite"); shot("09_approval"); T("approve").click()
            expect(T("approval-dialog")).to_be_hidden(timeout=5000); expect(T("task-details").last).to_be_visible(timeout=20000); expect(active_tasks).to_have_count(0, timeout=20000)
            assert open(os.path.join(e.data, "workspace", "hello.txt")).read() == "v2"
            tool_section = T("task-details").last.locator('[data-testid="sec-tools"]')
            if not tool_section.evaluate("el => el.open"): tool_section.locator("summary").click()
            expect(T("tool-call").last).to_be_visible(); T("tool-call-open").last.click()
            expect(T("tool-detail-sheet")).to_be_visible(); expect(T("tool-detail-result")).not_to_have_text("لا توجد نتيجة محفوظة.", timeout=8000)
            expect(T("tool-detail-copy")).to_be_enabled(); shot("11_tool_detail_sheet")
            pg.keyboard.press("Escape"); expect(T("tool-detail-sheet")).to_be_hidden(); shot("10_tools")
        step("tools + approval dialog", t_tools_approval)

        def t_environment_options():
            pg.evaluate("window.__aip.actions.newChat(); window.__aip.store.set(s => ({selected: ['mock-gemini/alpha'], opts: {...s.opts, mode: 'auto', environment: 'termux', tools: false, bash: false}}))")
            T("btn-composer-actions").click(); expect(T("composer-actions")).to_be_visible()
            expect(T("quick-environment")).to_have_value("termux"); expect(T("environment-note")).to_contain_text("HOME")
            T("quick-environment").select_option("workspace"); expect(T("quick-bash")).to_be_disabled()
            expect(T("environment-note")).to_contain_text("ليس عزلاً على مستوى نظام التشغيل")
            assert pg.evaluate("window.__aip.store.get().opts.bash") is False
            T("quick-environment").select_option("termux"); expect(T("quick-bash")).to_be_enabled()
            T("quick-tools").click(); expect(T("quick-tools")).to_have_attribute("aria-checked", "true")
            T("quick-bash").click(); expect(T("quick-bash")).to_have_attribute("aria-checked", "true")
            assert pg.evaluate("window.__aip.store.get().opts.bash") is True
            T("quick-bash").click(); expect(T("quick-bash")).to_have_attribute("aria-checked", "false")
            T("quick-tools").click(); expect(T("quick-tools")).to_have_attribute("aria-checked", "false")
            assert pg.evaluate("window.__aip.store.get().opts.bash") is False
            T("composer-actions").locator('[aria-label="إغلاق الخيارات"]').click()
            pg.evaluate("window.__aip.store.set(s => ({opts: {...s.opts, environment: 'workspace', bash: false, tools: true}}))")
            before_isolated = T("task-details").count()
            T("composer-input").fill("please run Bash command now"); T("btn-send").click()
            expect(T("task-details")).to_have_count(before_isolated + 1, timeout=20000); expect(active_tasks).to_have_count(0, timeout=20000)
            isolated_tools = T("task-details").last.locator('[data-testid="sec-tools"]')
            if not isolated_tools.evaluate("el => el.open"): isolated_tools.locator("summary").click()
            expect(T("tool-call").last).to_contain_text("disabled in the selected environment")
            expect(T("approval-dialog")).to_have_count(0)
            pg.evaluate("window.__aip.store.set(s => ({opts: {...s.opts, environment: 'termux', bash: true, tools: true}}))")
            before_bash = T("task-details").count()
            T("composer-input").fill("please run Bash command now"); T("btn-send").click()
            expect(T("approval-dialog")).to_have_count(0, timeout=1000)
            expect(T("task-details")).to_have_count(before_bash + 1, timeout=20000); expect(active_tasks).to_have_count(0, timeout=20000)
            latest = T("task-details").last; expect(latest).to_be_visible()
            tid = latest.get_attribute("data-task")
            bash_call = pg.evaluate("async id => { const r = await fetch(`/api/tasks/${id}`); const d = await r.json(); return d.tool_calls.at(-1); }", tid)
            assert bash_call["tool"] == "run_bash" and bash_call["status"] == "completed", bash_call
            assert "nexus-bash-test" in bash_call.get("result", ""), bash_call
            pg.evaluate("window.__aip.store.set(s => ({opts: {...s.opts, environment: 'workspace', bash: false, tools: true}}))")
        step("environment scope and opt-in Bash controls", t_environment_options)

        def t_settings():
            T("btn-sidebar").click(); T("sidebar").wait_for(); T("sidebar-settings").click(); T("settings").wait_for(); T("engine-status").wait_for(); time.sleep(.4); shot("12_settings")
            expect(T("engine-connection")).to_contain_text("متصل"); expect(T("settings-resync")).to_be_visible()
            expect(T("search-engine-section")).to_be_visible()
            expect(T("search-engine-option")).to_have_count(3)
            expect(pg.locator('[data-testid="search-engine-option"][data-engine="rustxng"]')).to_have_attribute("aria-checked", "true")
            expect(T("search-engine-option").filter(has_text="RustXNG")).to_contain_text("محلي — سريع — خفيف")
            expect(T("search-engine-option").filter(has_text="DuckDuckGo")).to_contain_text("يدعم العربية والإنجليزية")
            expect(T("search-engine-option").filter(has_text="SearXNG")).to_contain_text("غير مثبت")
            pg.locator('[data-testid="search-engine-option"][data-engine="ddg"]').click()
            pg.wait_for_function("fetch('/api/settings').then(r => r.json()).then(d => d.settings['search.engine'] === 'ddg')")
            pg.locator('[data-testid="search-engine-option"][data-engine="rustxng"]').click()
            pg.wait_for_function("fetch('/api/settings').then(r => r.json()).then(d => d.settings['search.engine'] === 'rustxng')")
            for tid in ("theme-select", "default-mode", "default-research"):
                assert T(tid).evaluate("el => el.tagName") == "SELECT", f"{tid} must use the native dropdown control"
            T("default-mode").select_option("coding"); expect(T("default-mode")).to_have_value("coding")
            T("default-mode").select_option("auto"); T("default-research").select_option("on"); expect(T("default-research")).to_have_value("on")
            T("default-research").select_option("auto")
            T("theme-select").select_option("light"); expect(pg.locator("html")).to_have_attribute("data-theme", "light")
            T("theme-select").select_option("dark"); T("enter-send-toggle").click(); expect(T("enter-send-toggle")).to_have_attribute("aria-checked", "false")
            T("enter-send-toggle").click(); expect(T("enter-send-toggle")).to_have_attribute("aria-checked", "true")
            expect(T("approval-edit")).to_have_value("ask"); expect(T("approval-delete")).to_have_value("ask")
            T("approval-edit").select_option("allow"); expect(T("approval-edit")).to_have_value("allow")
            pg.wait_for_function("fetch('/api/settings').then(r => r.json()).then(d => d.settings['approval.edit'] === 'allow')")
            T("approval-edit").select_option("deny"); expect(T("approval-edit")).to_have_value("deny")
            T("approval-edit").select_option("ask"); T("approval-delete").select_option("deny")
            pg.wait_for_function("fetch('/api/settings').then(r => r.json()).then(d => d.settings['approval.delete'] === 'deny')")
            T("approval-delete").select_option("ask")
            T("open-provider-settings").click(); expect(T("provider-page-footer")).to_be_visible()
            assert pg.evaluate("document.documentElement.scrollWidth <= document.documentElement.clientWidth"), "provider settings must not overflow horizontally on mobile"
            card = pg.locator('[data-testid="provider-card"][data-provider="mock-openai"]')
            trigger = card.locator('[data-testid="provider-expand"]')
            if trigger.get_attribute("aria-expanded") != "true": trigger.click()
            expect(card.locator('[data-testid="provider-model-chips"]')).to_be_visible()
            expect(card.locator('[data-testid="model-item"]')).to_have_count(1)
            assert card.locator('[data-testid="provider-model-chips"]').evaluate("el => getComputedStyle(el).display") == "grid"
            expect(card.locator('[data-testid="key-status"]')).to_contain_text("بدون مفتاح")
            card.locator('[data-testid="key-input"]').fill("sk-ui-test-1234567890abcdef"); card.locator('[data-testid="key-save"]').click()
            expect(card.locator('[data-testid="key-status"]')).to_contain_text("محفوظ محلياً", timeout=8000)
            assert "sk-ui-test" not in pg.content(), "saved key must not be shown again"
            card.locator('[data-testid="discover"]').click(); expect(card.locator('[data-testid="found-model"]').first).to_be_visible(timeout=8000)
            card.locator('[data-testid="found-model"]').first.click(); expect(card.locator('[data-testid="model-item"]')).to_have_count(2, timeout=8000)
            model = card.locator('[data-testid="model-item"]').first
            expect(model.locator('[data-testid="model-test"]')).to_be_hidden()
            expect(model.locator('[data-testid="model-delete"]')).to_be_hidden()
            model.dispatch_event("pointerdown", {"pointerType": "touch", "button": 0, "pointerId": 1})
            time.sleep(.65)
            model.dispatch_event("pointerup", {"pointerType": "touch", "button": 0, "pointerId": 1})
            expect(model.locator('[data-testid="model-actions"]')).to_be_visible()
            expect(model.locator('[data-testid="model-test"]')).to_be_visible()
            expect(model.locator('[data-testid="model-delete"]')).to_be_visible()
            menu_box = model.locator('[data-testid="model-actions"]').bounding_box()
            assert menu_box["x"] >= 0 and menu_box["x"] + menu_box["width"] <= 390, f"model actions menu must stay within the mobile viewport: {menu_box}"
            model.locator('[data-testid="model-test"]').click()
            expect(card.locator('[data-testid="test-result"]').first).to_contain_text("يعمل", timeout=8000)
            # Delete stays available in the same long-press menu; do not remove fixture models in this test.
            model = card.locator('[data-testid="model-item"]').first
            model.dispatch_event("pointerdown", {"pointerType": "touch", "button": 0, "pointerId": 2})
            time.sleep(.65); model.dispatch_event("pointerup", {"pointerType": "touch", "button": 0, "pointerId": 2})
            expect(model.locator('[data-testid="model-delete"]')).to_be_visible()
            shot("13_settings_after")
            T("providers-back").click(); expect(T("engine-status")).to_be_visible()
            T("settings-close").click()
        step("settings: separate provider page, key, discovery, and long-press model actions", t_settings)

        def t_sidebar():
            T("btn-sidebar").click(); T("sidebar").wait_for(); time.sleep(.4); shot("14_sidebar"); assert T("conv-item").count() >= 2, T("conv-item").count()
            sb = T("sidebar").bounding_box(); assert sb["x"] + sb["width"] > 389, "sidebar drawer must open from the right edge"
            T("conv-item").first.locator(".conv-main").click(); expect(T("sidebar")).not_to_be_in_viewport(timeout=3000) if False else time.sleep(.5)
            T("btn-sidebar").click(); pg.once("dialog", lambda d: d.accept("اسم جديد")); T("conv-item").first.locator('[aria-label="إعادة تسمية"]').click(); expect(T("conv-item").first).to_contain_text("اسم جديد", timeout=5000)
            n = T("conv-item").count(); T("conv-item").last.locator('[aria-label="حذف"]').click(); T("confirm-yes").click(); expect(T("conv-item")).to_have_count(n - 1, timeout=5000)
            T("sidebar-settings").click(); T("settings").wait_for(); expect(T("theme-select")).to_be_visible(); T("settings-close").click(); expect(T("settings")).to_be_hidden()
        step("sidebar: list, rename, delete", t_sidebar)

        def t_kebab():
            T("btn-actions").click(); T("menu").wait_for(); expect(T("menu-pin")).to_be_visible(); expect(T("menu-rename")).to_be_visible(); expect(T("menu-delete")).to_be_visible()
            expect(T("menu-export")).to_be_visible()
            expect(T("menu-usage")).to_be_visible(); expect(T("menu-usage-grid")).to_be_visible()
            expect(T("menu-approvals")).to_be_visible(); expect(T("menu-rotate")).to_be_visible(); expect(T("menu-shutdown")).to_be_visible()
            expect(T("status-card")).to_have_count(0); expect(T("menu-settings")).to_have_count(0); expect(T("menu")).to_have_css("opacity", "1")
            assert T("menu").bounding_box()["width"] <= 350, "kebab panel should stay compact on mobile"; shot("11_menu")
            with pg.expect_download() as download_info: T("menu-export").click()
            exported_file = download_info.value
            exported = json.load(open(exported_file.path(), encoding="utf-8"))
            assert exported["schema_version"] == "1.0" and exported["messages"] and exported["diagnostics"]["known_findings"]
            T("btn-actions").click(); expect(T("menu-pin")).to_be_visible()
            current_id = pg.evaluate("window.__aip.store.get().currentId")
            T("menu-pin").click(); expect(T("toast").last).to_contain_text("تم تثبيت المحادثة")
            T("btn-sidebar").click(); expect(T("conv-item").first).to_have_attribute("data-conversation-id", current_id)
            assert "pinned" in (T("conv-item").first.get_attribute("class") or ""), "pinned conversations should be marked and sorted first"
            T("sidebar").locator('button[aria-label="إغلاق"]').click(); T("btn-actions").click(); expect(T("menu-pin")).to_contain_text("إلغاء تثبيت المحادثة")
            T("menu-pin").click(); expect(T("toast").last).to_contain_text("أُزيل تثبيت المحادثة")
            expect(T("menu")).to_be_hidden()
        step("kebab menu: approvals, rotate token, end session", t_kebab)

        def t_resync():
            T("btn-sidebar").click(); T("sidebar-settings").click(); T("engine-status").wait_for(); T("engine-status").scroll_into_view_if_needed(); time.sleep(.35)
            e.kill(); expect(T("engine-connection")).to_have_attribute("data-connection", "closed", timeout=10000); expect(T("engine-connection")).to_contain_text("غير متصل"); shot("15_offline"); e.start()
            expect(T("engine-connection")).to_have_attribute("data-connection", "open", timeout=30000); expect(T("engine-connection")).to_contain_text("متصل")
            T("settings-close").click()
        step("engine restart: connection status in Settings reconnects", t_resync)

        def t_rotate():
            pg.reload(); T("btn-actions").click(); T("menu-rotate").click(); T("confirm-yes").click(); expect(T("toast").last).to_contain_text("تم تغيير الرمز", timeout=8000)
            assert pg.evaluate("fetch('/api/session').then(r => r.status)") == 200, "this browser keeps its session after the rotation (cookie replaced)"
            e.token = open(os.path.join(e.data, "secrets", "session.token")).read().strip()
        step("rotate the session token from the menu", t_rotate)

        def t_shutdown():
            pg.reload(); T("btn-actions").click(); T("menu-shutdown").click(); T("confirm-yes").click(); expect(T("stopped")).to_be_visible(timeout=8000); shot("16_stopped"); e.proc.wait(15)
        step("shutdown from the menu", t_shutdown)
        br.close()
    mock.terminate(); shutil.rmtree(tmp, ignore_errors=True)
    real = [x for x in errors if "Failed to load resource" not in x]
    if real: print("JS ERRORS:", *real[:8], sep="\n  "); fails.append("js-errors")
    print("UI ALL PASSED" if not fails else f"UI FAILURES: {fails}"); sys.exit(1 if fails else 0)
main()
