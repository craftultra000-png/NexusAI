import { CONFIG, STORAGE, readLocal, writeLocal } from './config.js';
import { get, post, put, del, patch, setUnauthorizedHandler, ApiError } from './api/http_client.js';
import { createWsClient } from './api/websocket_client.js';
import { createStore } from './state/store.js';
import { $, h, clear } from './utils/dom.js';
import { mountTopbar } from './components/topbar.js';
import { mountComposer } from './components/composer.js';
import { mountModelSheet } from './components/model_selector.js';
import { mountSidebar } from './components/sidebar.js';
import { mountMenu } from './components/menu.js';
import { mountMessages } from './components/message_list.js';
import { mountApprovals } from './components/approval_modal.js';
import { mountConfirm } from './components/modal.js';
import { mountStopSheet } from './components/stop_sheet.js';
import { mountToolDetailSheet } from './components/tool_detail_sheet.js';
import { mountSettings } from './components/settings.js';
import { mountToasts, toast } from './components/toasts.js';
import { keyPresent } from './state/selectors.js';

const DEFAULT_OPTS = { mode: 'auto', research: 'auto', tools: true, bash: true, environment: 'termux', fallback: true, soft: 3, hard: 0, preflight: true, synth: '' };
const DEFAULT_PREFS = { theme: 'dark', enterToSend: true, rememberModels: true };
const initialPrefs = { ...DEFAULT_PREFS, ...readLocal(STORAGE.preferences, {}) };
const initialOpts = { ...DEFAULT_OPTS, ...readLocal(STORAGE.options, {}) };
if (readLocal(STORAGE.accessDefaults, 0) < 2) {
  Object.assign(initialOpts, { tools: true, bash: true, environment: 'termux' });
  writeLocal(STORAGE.options, initialOpts); writeLocal(STORAGE.accessDefaults, 2);
}
document.documentElement.dataset.theme = initialPrefs.theme;
const store = createStore({
  session: { checked: false, ok: false }, scrollTick: 0, clockNow: Date.now(), waits: {}, conn: 'connecting', conversations: [], currentId: null, messages: [], convTasks: [], tasks: {}, providers: [], searchEngine: 'rustxng', approvalPolicy: { edit: 'ask', delete: 'ask' },
  selected: initialPrefs.rememberModels ? readLocal(STORAGE.selection, []) : [], pinnedConversations: readLocal(STORAGE.pinnedConversations, []), prefs: initialPrefs, opts: initialOpts, approvals: [], workspace: '', health: null,
  ui: { sidebar: false, menu: false, sheet: false, stopTaskId: null, stopDidAct: false, stopBusyTaskId: null, stopBusyRef: null, toolDetail: null, modelAdvancedProviders: [], settings: false, settingsFocus: null, approvals: false, confirm: null, open: {}, stopped: false },
});
const S = () => store.get();
const setUi = (patchUi) => store.set((s) => ({ ui: { ...s.ui, ...patchUi } }));
const fail = (e) => { toast(e instanceof ApiError ? e.message : 'تعذّر الاتصال بالمحرك', 'bad'); return false; };
const timers = {}; let hintedRounds = false;
let stopHistoryEntry = false, toolHistoryEntry = false;
const debounce = (key, ms, fn) => { clearTimeout(timers[key]); timers[key] = setTimeout(fn, ms); };
const ACTIVE_TASKS = ['queued', 'running', 'waiting_for_approval', 'waiting_for_user'];

/* ---------------- data loading ---------------- */
async function refreshProviders() {
  const d = await get('/api/providers');
  store.set((s) => {
    const valid = new Set(); d.providers.forEach((p) => p.models.forEach((m) => { if (m.enabled) valid.add(`${p.name}/${m.model}`); }));
    const selected = s.selected.filter((r) => valid.has(r)); if (selected.length !== s.selected.length) writeLocal(STORAGE.selection, selected);
    return { providers: d.providers, selected };
  });
}
async function refreshConversations() { const d = await get('/api/conversations'); store.set({ conversations: d.conversations }); }
async function refreshApprovals() {
  const d = await get('/api/approvals?status=pending'); store.set({ approvals: d.approvals });
  if (d.approvals.length) setUi({ approvals: true });
}
async function refreshHealth() { try { store.set({ health: await get('/api/health') }); } catch { /* shown in settings */ } }
let searchEngineEpoch = 0;
async function refreshApprovalPolicy() {
  const epoch = searchEngineEpoch;
  const d = await get('/api/settings'), saved = d.settings || {};
  const valid = (v) => ['allow', 'ask', 'deny'].includes(v) ? v : 'ask';
  const searchEngine = ['rustxng', 'ddg', 'searxng', 'auto'].includes(saved['search.engine']) ? saved['search.engine'] : 'rustxng';
  store.set({ searchEngine: epoch === searchEngineEpoch ? searchEngine : store.get().searchEngine, approvalPolicy: { edit: valid(saved['approval.edit']), delete: valid(saved['approval.delete']) } });
}
async function loadTask(id) {
  try { const d = await get(`/api/tasks/${id}`); store.set((s) => ({ tasks: { ...s.tasks, [id]: d }, convTasks: s.convTasks.map((t) => (t.id === id ? { ...t, status: d.task.status, stage: d.task.stage, error: d.task.error } : t)) })); } catch { /* task may have been deleted */ }
}
async function loadConversation(id, { quiet = false } = {}) {
  try {
    const d = await get(`/api/conversations/${id}`);
    store.set({ currentId: id, messages: d.messages, convTasks: d.tasks }); writeLocal(STORAGE.conversation, id);
    const ids = d.tasks.slice(-8).map((t) => t.id).concat(d.tasks.filter((t) => t.active).map((t) => t.id));
    await Promise.all([...new Set(ids)].map(loadTask));
  } catch (e) { if (!quiet) fail(e); if (e instanceof ApiError && e.status === 404) newChat(); }
}
async function resync() {
  try { await Promise.all([refreshProviders(), refreshConversations(), refreshApprovals(), refreshHealth()]); if (S().currentId) await loadConversation(S().currentId, { quiet: true }); } catch (e) { fail(e); }
}

/* ---------------- actions ---------------- */
function newChat() { store.set({ currentId: null, messages: [], convTasks: [], tasks: {} }); writeLocal(STORAGE.conversation, null); }
const modelsOf = (sel) => sel.map((r) => { const i = r.indexOf('/'); return { provider: r.slice(0, i), model: r.slice(i + 1) }; });
const actions = {
  toggle(name, v) { const cur = S().ui[name]; const next = v === undefined ? !cur : v; setUi({ sidebar: false, menu: false, sheet: false, [name]: next }); },
  toggleProviderAdvanced(provider) {
    const opened = new Set(S().ui.modelAdvancedProviders || []);
    if (opened.has(provider)) opened.delete(provider); else opened.add(provider);
    setUi({ modelAdvancedProviders: [...opened] });
  },
  setOpen(key, v) { const current = S().ui.open[key]; if (current !== undefined && !!current === !!v) return; setUi({ open: { ...S().ui.open, [key]: !!v } }); },
  togglePinConversation(id) {
    const pins = new Set(S().pinnedConversations || []), wasPinned = pins.has(id);
    if (wasPinned) pins.delete(id); else pins.add(id);
    const pinnedConversations = [...pins];
    store.set({ pinnedConversations }); writeLocal(STORAGE.pinnedConversations, pinnedConversations);
    toast(wasPinned ? 'أُزيل تثبيت المحادثة' : 'تم تثبيت المحادثة', 'ok');
  },
  newChat,
  openConversation: (id) => loadConversation(id),
  toggleModel(ref) {
    const s = S(); let sel = s.selected.includes(ref) ? s.selected.filter((r) => r !== ref) : [...s.selected, ref];
    if (sel.length > 8) { toast('الحد الأقصى 8 نماذج في المهمة الواحدة', 'warn'); return; }
    const synth = sel.includes(s.opts.synth) ? s.opts.synth : '';
    store.set({ selected: sel, opts: { ...s.opts, synth } }); writeLocal(STORAGE.selection, s.prefs.rememberModels ? sel : []);
  },
  setOpt(patchOpts) { const opts = { ...S().opts, ...patchOpts }; store.set({ opts }); writeLocal(STORAGE.options, opts); },
  setPreference(name, value) {
    const prefs = { ...S().prefs, [name]: value }; store.set({ prefs }); writeLocal(STORAGE.preferences, prefs);
    if (name === 'theme') {
      document.documentElement.dataset.theme = value;
      const meta = document.querySelector('meta[name="theme-color"]'); if (meta) meta.content = value === 'light' ? '#f7f7f8' : '#111315';
      const scheme = document.querySelector('meta[name="color-scheme"]'); if (scheme) scheme.content = value === 'light' ? 'light' : 'dark';
    }
    if (name === 'rememberModels') writeLocal(STORAGE.selection, value ? S().selected : []);
  },
  async setApprovalLevel(kind, value) {
    if (!['edit', 'delete'].includes(kind) || !['allow', 'ask', 'deny'].includes(value)) return;
    const key = kind === 'edit' ? 'approval.edit' : 'approval.delete';
    try { await put('/api/settings', { key, value }); store.set((s) => ({ approvalPolicy: { ...s.approvalPolicy, [kind]: value } })); }
    catch (e) { fail(e); }
  },
  async setSearchEngine(value) {
    if (!['rustxng', 'ddg', 'searxng', 'auto'].includes(value)) return false;
    const previous = store.get().searchEngine;
    searchEngineEpoch += 1;
    store.set({ searchEngine: value });
    try { await put('/api/settings', { key: 'search.engine', value }); toast('تم حفظ محرك البحث', 'ok'); return true; }
    catch (e) { store.set({ searchEngine: previous }); fail(e); return false; }
  },
  async exportConversation(id) {
    try {
      const data = await get(`/api/conversations/${encodeURIComponent(id)}/export`);
      const title = String(data.conversation?.title || 'conversation').replace(/[\\/:*?"<>|\u0000-\u001f]/g, '_').slice(0, 60) || 'conversation';
      const blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json;charset=utf-8' });
      const url = URL.createObjectURL(blob), a = document.createElement('a');
      a.href = url; a.download = `NexusAI_${title}_${id}.json`; document.body.append(a); a.click(); a.remove(); URL.revokeObjectURL(url);
      toast('تم تصدير المحادثة بصيغة JSON', 'ok');
    } catch (e) { fail(e); }
  },
  async send(text) {
    const s = S();
    if (!s.selected.length) { toast('اختر نموذجاً واحداً على الأقل', 'warn'); actions.toggle('sheet', true); return false; }
    const missing = s.selected.find((r) => !keyPresent(s, r));
    if (missing) { toast('لا يوجد مفتاح API للمزوّد المختار', 'warn'); actions.openSettings(missing.slice(0, missing.indexOf('/'))); return false; }
    const o = s.opts;
    const body = { content: text, models: modelsOf(s.selected), mode: o.mode, options: { research: o.research, tools: o.tools, bash: !!o.bash, environment: o.environment || 'termux', fallback: o.fallback, soft_round_limit: o.soft, preflight: o.preflight } };
    if (o.hard > 0) body.options.max_rounds = o.hard;
    if (s.selected.length >= 2 && !o.hard && !hintedRounds && /جول|round/i.test(text)) { hintedRounds = true; toast('لتحديد عدد الجولات بشكل ملزم استخدم «الحد الصارم للجولات» في اختيار النماذج؛ كتابته داخل الطلب لا يلزم المحرك.', 'warn', 8000); }
    if (o.synth && s.selected.includes(o.synth)) body.options.synthesizer = o.synth;
    try {
      const r = s.currentId ? await post(`/api/conversations/${s.currentId}/messages`, body) : await post('/api/messages', body);
      store.set((st) => ({ currentId: r.conversation_id, ui: { ...st.ui, sheet: false } }));
      await loadConversation(r.conversation_id); store.set((st) => ({ scrollTick: st.scrollTick + 1 })); refreshConversations(); return true;
    } catch (e) { return fail(e); }
  },
  async stopTask(id) { return actions.stopAllTask(id); },
  async openStopFlow(id) {
    const detail = S().tasks[id], models = detail?.task?.config?.models;
    if (!Array.isArray(models) || !models.length) return;
    if (models.length === 1) { await actions.stopAllTask(id); return; }
    if (!stopHistoryEntry) {
      history.pushState({ ...(history.state || {}), aipStopSheet: true }, '', location.href);
      stopHistoryEntry = true;
    }
    setUi({ stopTaskId: id, stopDidAct: false });
  },
  closeStopSheet() {
    if (!S().ui.stopTaskId) return;
    setUi({ stopTaskId: null, stopDidAct: false, stopBusyRef: null, stopBusyTaskId: null });
    if (stopHistoryEntry) {
      stopHistoryEntry = false;
      if (history.state?.aipStopSheet) history.back();
    }
  },
  openToolDetails(taskId, call) {
    if (!toolHistoryEntry) { history.pushState({ ...(history.state || {}), aipToolDetail: true }, '', location.href); toolHistoryEntry = true; }
    const detail = { taskId, call: { ...call }, loading: !!call.id, result: null, loadError: false };
    setUi({ toolDetail: detail });
    if (call.id) get(`/api/tool_calls/${encodeURIComponent(call.id)}`).then((result) => {
      if (S().ui.toolDetail?.call?.id === call.id) setUi({ toolDetail: { ...S().ui.toolDetail, result, loading: false } });
    }).catch(() => {
      if (S().ui.toolDetail?.call?.id === call.id) setUi({ toolDetail: { ...S().ui.toolDetail, loading: false, loadError: true } });
    });
  },
  closeToolDetails() {
    if (!S().ui.toolDetail) return;
    setUi({ toolDetail: null });
    if (toolHistoryEntry) { toolHistoryEntry = false; if (history.state?.aipToolDetail) history.back(); }
  },
  async stopAllTask(id) {
    if (S().ui.stopBusyTaskId === id) return false;
    setUi({ stopBusyTaskId: id });
    try {
      await post(`/api/tasks/${id}/stop`, { scope: 'all' });
      await loadTask(id);
      if (S().ui.stopTaskId === id) actions.closeStopSheet();
      return true;
    } catch (e) { fail(e); return false; }
    finally { if (S().ui.stopBusyTaskId === id) setUi({ stopBusyTaskId: null, stopBusyRef: null }); }
  },
  async stopModel(id, modelRef) {
    if (S().ui.stopBusyTaskId === id) return false;
    setUi({ stopBusyTaskId: id, stopBusyRef: modelRef });
    try {
      await post(`/api/tasks/${id}/stop`, { scope: 'model', model_ref: modelRef });
      setUi({ stopDidAct: true });
      await loadTask(id);
      const task = S().tasks[id]?.task, configured = task?.config?.models || [];
      const stopped = new Set((task?.plan?.stopped_models || []).map((m) => typeof m === 'string' ? m : m.model_ref || `${m.provider || ''}/${m.model || ''}`));
      const refs = configured.map((m) => typeof m === 'string' ? m : m.model_ref || `${m.provider || ''}/${m.model || ''}`);
      if (!ACTIVE_TASKS.includes(task?.status) || refs.filter((ref) => !stopped.has(ref)).length === 0) actions.closeStopSheet();
      return true;
    } catch (e) { fail(e); return false; }
    finally { if (S().ui.stopBusyTaskId === id) setUi({ stopBusyTaskId: null, stopBusyRef: null }); }
  },
  async resumeTask(id) { try { await post(`/api/tasks/${id}/resume`); loadTask(id); } catch (e) { fail(e); } },
  async decideTask(id, action) { try { await post(`/api/tasks/${id}/continue`, { action }); } catch (e) { fail(e); } },
  async recordOutcome(id, label) { try { await post(`/api/tasks/${id}/outcome`, { label }); await loadTask(id); toast('تم تسجيل النتيجة', 'ok'); } catch (e) { fail(e); } },
  showApprovals() { setUi({ approvals: true, menu: false }); if (!S().approvals.length) refreshApprovals().catch(fail); },
  hideApprovals() { setUi({ approvals: false }); },
  async decideApproval(id, approve) {
    try { await post(`/api/approvals/${id}`, { decision: approve ? 'approve' : 'deny' }); } catch (e) { if (!(e instanceof ApiError && e.status === 409)) fail(e); }
    store.set((s) => { const approvals = s.approvals.filter((a) => a.id !== id); return { approvals, ui: { ...s.ui, approvals: approvals.length > 0 && s.ui.approvals } }; });
  },
  async renameConversation(id, title) { const t = window.prompt('اسم المحادثة', title); if (!t || !t.trim()) return; try { await patch(`/api/conversations/${id}`, { title: t.trim() }); refreshConversations(); } catch (e) { fail(e); } },
  deleteConversation(id) {
    setUi({ confirm: { title: 'حذف المحادثة', body: 'سيتم حذف المحادثة ومهامها وسجلاتها نهائياً.', confirmLabel: 'حذف', danger: true, onConfirm: async () => {
      try { await del(`/api/conversations/${id}`); if (S().currentId === id) newChat(); refreshConversations(); } catch (e) { fail(e); } } } });
  },
  closeConfirm() { setUi({ confirm: null }); },
  openSettings(focus) { setUi({ settings: true, sidebar: false, menu: false, sheet: false, settingsFocus: focus || null }); refreshProviders().catch(fail); refreshHealth(); refreshApprovalPolicy().catch(fail); },
  closeSettings() { setUi({ settings: false, settingsFocus: null }); },
  async saveKey(name, key) { try { await put(`/api/providers/${name}/key`, { key }); await refreshProviders(); toast('تم حفظ المفتاح', 'ok'); return true; } catch (e) { return fail(e); } },
  async deleteKey(name) { try { await del(`/api/providers/${name}/key`); await refreshProviders(); } catch (e) { fail(e); } },
  async discoverModels(name) { try { return (await post(`/api/providers/${name}/discover`)).models; } catch (e) { fail(e); return []; } },
  async addModel(provider, model, display) { try { await post('/api/models', { provider, model, display }); await refreshProviders(); } catch (e) { fail(e); } },
  async updateModel(provider, model, enabled) { try { await post('/api/models/update', { provider, model, enabled }); await refreshProviders(); } catch (e) { fail(e); } },
  async deleteModel(provider, model) { try { await post('/api/models/delete', { provider, model }); await refreshProviders(); } catch (e) { fail(e); } },
  async testModel(provider, model) { try { return await post('/api/models/test', { provider, model }); } catch (e) { return { ok: false, error: e.message, latency_ms: 0 }; } },
  resync,
  rotateToken() {
    setUi({ confirm: { title: 'تغيير رمز الجلسة', body: 'يُبطل الرابط الحالي (الذي ظهر في Termux) ويُنشئ رمزاً جديداً. استخدمه إذا شاركت الرابط أو لقطة شاشة تظهره. هذا المتصفح يبقى متصلاً تلقائياً.', confirmLabel: 'تغيير الرمز', danger: true, onConfirm: async () => {
      try { await post('/api/session/rotate'); toast('تم تغيير الرمز. الرابط القديم لم يعد صالحاً؛ سيظهر الرابط الجديد عند إعادة تشغيل المحرك.', 'ok', 7000); } catch (e) { fail(e); } } } });
  },
  askShutdown() {
    const run = async (force) => {
      try { await post('/api/shutdown', { force }); setUi({ stopped: true, confirm: null }); ws.stop(); }
      catch (e) {
        if (e instanceof ApiError && e.code === 'tasks_running') setUi({ confirm: { title: 'توجد مهام قيد التنفيذ', body: 'ستُوقَف هذه المهام وتُوسَم "متوقفة". النتائج الجزئية محفوظة ويمكنك استئنافها لاحقاً عند تشغيل المحرك من جديد. هل تريد الإنهاء؟', confirmLabel: 'أنهِ الجلسة', danger: true, onConfirm: () => run(true) } });
        else fail(e);
      }
    };
    setUi({ confirm: { title: 'إنهاء الجلسة', body: 'سيتوقف المحرك في Termux. لتشغيله مرة أخرى استخدم scripts/run.sh.', confirmLabel: 'إنهاء', danger: true, onConfirm: () => run(false) } });
  },
};

/* ---------------- live events ---------------- */
const TERMINAL = ['completed', 'failed', 'cancelled', 'interrupted'];
function onEvent(ev) {
  const s = S(); const d = ev.data || {};
  if (ev.type === 'approval_required') {
    if (!s.approvals.some((a) => a.id === d.approval_id)) store.set({ approvals: [...s.approvals, { id: d.approval_id, task_id: ev.task_id, summary: d.summary, status: 'pending' }] });
    setUi({ approvals: true });
  } else if (ev.type === 'approval_decided') {
    store.set((st) => { const approvals = st.approvals.filter((a) => a.id !== d.approval_id); return { approvals, ui: { ...st.ui, approvals: approvals.length > 0 && st.ui.approvals } }; });
  }
  if (ev.type === 'provider_wait' && ev.task_id) store.set((st) => ({ waits: { ...st.waits, [ev.task_id]: { model_ref: d.model_ref, kind: d.kind, until: Date.now() + (d.wait_ms || 0) } } }));
  else if ((ev.type === 'model_run' || ev.type === 'task_status') && ev.task_id && s.waits[ev.task_id]) store.set((st) => { const w = { ...st.waits }; delete w[ev.task_id]; return { waits: w }; });
  if (ev.task_id && (s.convTasks.some((t) => t.id === ev.task_id) || s.tasks[ev.task_id])) {
    if (ev.type === 'model_dropped') loadTask(ev.task_id);
    else debounce('task:' + ev.task_id, CONFIG.taskRefreshMs, () => loadTask(ev.task_id));
    if (ev.type === 'report_ready' || (ev.type === 'task_status' && TERMINAL.includes(d.status))) debounce('conv', 500, () => S().currentId && loadConversation(S().currentId, { quiet: true }));
  }
  if (ev.type === 'task_status') debounce('convlist', 800, () => { refreshConversations().catch(() => {}); refreshHealth(); });
}
let hadOpen = false;
const ws = createWsClient({
  onEvent, onState: (c) => store.set({ conn: c }),
  onOpen: () => { if (hadOpen) resync(); hadOpen = true; },
});

/* ---------------- shell + rendering ---------------- */
function buildShell() {
  const app = $('#app'); clear(app);
  const top = h('header', { class: 'topbar' }), chat = h('main', { class: 'chat', id: 'chat' }), hero = h('div', { class: 'hero', 'data-testid': 'hero' },
    h('div', { class: 'hero-mark', 'aria-hidden': 'true' }, '✦'), h('h1', { class: 'hero-title' }, 'أهلاً، شو حابب نشتغل عليه؟'),
    h('p', { class: 'hero-hint' }, 'اكتب سؤالك، أو اختر أكثر من نموذج ليحلّلوا المهمة معاً.'));
  chat.append(hero);
  const foot = h('footer', { class: 'composer-wrap' });
  const roots = {}; ['sidebar', 'menu', 'sheet', 'approvals', 'confirm', 'settings', 'stop', 'tool'].forEach((n) => { roots[n] = h('div', { class: 'layer layer-' + n, 'data-layer': n }); });
  let activeLayer = null, returnFocus = null;
  const topLayer = () => {
    const candidates = [...document.querySelectorAll('.layer.open')].flatMap((root) => {
      const panel = root.querySelector('[role="dialog"], [role="alertdialog"]');
      if (!panel) return [];
      const style = getComputedStyle(panel);
      return style.display === 'none' || style.visibility === 'hidden' ? [] : [{ root, panel, key: root.dataset.layer }];
    });
    return candidates.at(-1) || null;
  };
  const focusables = (panel) => [...panel.querySelectorAll('button:not([disabled]), input:not([disabled]), select:not([disabled]), textarea:not([disabled]), a[href], [tabindex]:not([tabindex="-1"])')]
    .filter((el) => !el.hidden && getComputedStyle(el).visibility !== 'hidden');
  function syncLayerFocus() {
    const next = topLayer();
    Object.values(roots).forEach((root) => {
      const top = root === next?.root;
      root.setAttribute('aria-hidden', String(!top)); root.inert = !top;
      root.querySelectorAll('[role="dialog"], [role="alertdialog"]').forEach((panel) => panel.setAttribute('aria-hidden', String(!top)));
    });
    if (next?.key !== activeLayer?.key) {
      if (!activeLayer && next) returnFocus = document.activeElement;
      if (next) {
        next.panel.setAttribute('tabindex', '-1');
        requestAnimationFrame(() => { if (activeLayer?.key === next.key) (next.panel.querySelector('[data-initial-focus="true"]') || focusables(next.panel)[0] || next.panel).focus(); });
      } else if (activeLayer && returnFocus?.isConnected) {
        const target = returnFocus; requestAnimationFrame(() => target.focus()); returnFocus = null;
      }
      activeLayer = next;
    }
  }
  document.addEventListener('keydown', (e) => {
    const layer = topLayer(); if (!layer) return;
    if (e.key === 'Escape') {
      e.preventDefault(); e.stopImmediatePropagation();
      if (layer.key === 'sidebar' || layer.key === 'menu' || layer.key === 'sheet') actions.toggle(layer.key, false);
      else if (layer.key === 'stop') actions.closeStopSheet();
      else if (layer.key === 'tool') actions.closeToolDetails();
      else if (layer.key === 'approvals') actions.hideApprovals();
      else if (layer.key === 'confirm') actions.closeConfirm();
      else if (layer.key === 'settings') actions.closeSettings();
      return;
    }
    if (e.key !== 'Tab' || !layer.panel.hasAttribute('aria-modal')) return;
    const els = focusables(layer.panel);
    if (!els.length) { e.preventDefault(); layer.panel.focus(); return; }
    const first = els[0], last = els[els.length - 1];
    if (e.shiftKey && (document.activeElement === first || !layer.panel.contains(document.activeElement))) { e.preventDefault(); last.focus(); }
    else if (!e.shiftKey && (document.activeElement === last || !layer.panel.contains(document.activeElement))) { e.preventDefault(); first.focus(); }
  }, true);
  document.addEventListener('aip:layers-changed', syncLayerFocus);
  const toasts = h('div', { class: 'toasts', 'aria-live': 'polite' }); mountToasts(toasts);
  const stopped = h('div', { class: 'stopped', 'data-testid': 'stopped' }, h('div', {}, h('h2', {}, 'تم إيقاف المحرك'), h('p', {}, 'لبدء جلسة جديدة شغّل scripts/run.sh من Termux ثم افتح الرابط الجديد.')));
  app.append(top, chat, foot, ...Object.values(roots), toasts, stopped);
  const r = {
    topbar: mountTopbar(top, store, actions), composer: mountComposer(foot, store, actions), sheet: mountModelSheet(roots.sheet, store, actions), stop: mountStopSheet(roots.stop, store, actions), tool: mountToolDetailSheet(roots.tool, store, actions), sidebar: mountSidebar(roots.sidebar, store, actions),
    menu: mountMenu(roots.menu, store, actions), messages: mountMessages(chat, store, actions), approvals: mountApprovals(roots.approvals, store, actions), confirm: mountConfirm(roots.confirm, store, actions), settings: mountSettings(roots.settings, store, actions),
  };
  let prev = {};
  let clockTimer = null;
  const syncClock = (s) => {
    const hasActive = s.convTasks.some((t) => ['queued', 'running', 'waiting_for_approval', 'waiting_for_user'].includes(t.status));
    if (hasActive && !clockTimer) clockTimer = setInterval(() => {
      const live = S().convTasks.some((t) => ['queued', 'running', 'waiting_for_approval', 'waiting_for_user'].includes(t.status));
      if (!live) { clearInterval(clockTimer); clockTimer = null; return; }
      store.set({ clockNow: Date.now() });
    }, 1000);
    else if (!hasActive && clockTimer) { clearInterval(clockTimer); clockTimer = null; }
  };
  const changed = (s, ...keys) => keys.some((k) => (k.includes('.') ? s.ui[k.split('.')[1]] !== (prev.ui || {})[k.split('.')[1]] : s[k] !== prev[k]));
  const render = (s) => {
    if (changed(s, 'conn', 'approvals', 'currentId', 'conversations')) r.topbar(s);
    if (changed(s, 'selected', 'providers', 'convTasks', 'tasks', 'currentId', 'opts', 'waits', 'ui.stopBusyTaskId', 'clockNow')) r.composer(s);
    if (changed(s, 'ui.sheet', 'ui.modelAdvancedProviders', 'selected', 'opts', 'providers')) r.sheet(s);
    if (changed(s, 'ui.stopTaskId', 'ui.stopDidAct', 'ui.stopBusyRef', 'ui.stopBusyTaskId', 'tasks', 'providers', 'clockNow')) r.stop(s);
    if (changed(s, 'ui.toolDetail')) r.tool(s);
    if (changed(s, 'ui.sidebar', 'conversations', 'currentId', 'pinnedConversations')) r.sidebar(s);
    if (changed(s, 'ui.menu', 'approvals', 'health', 'conn', 'workspace', 'currentId', 'conversations', 'pinnedConversations')) r.menu(s);
    if (changed(s, 'messages', 'convTasks', 'tasks', 'providers', 'currentId', 'ui.open', 'scrollTick', 'waits', 'clockNow')) r.messages(s);
    if (changed(s, 'approvals', 'ui.approvals', 'providers')) r.approvals(s);
    if (changed(s, 'ui.confirm')) r.confirm(s);
    if (changed(s, 'ui.settings', 'providers', 'prefs', 'opts', 'health', 'conn', 'workspace', 'approvalPolicy')) r.settings(s);
    hero.hidden = s.messages.length > 0 || s.convTasks.length > 0;
    document.body.classList.toggle('layer-open', s.ui.sidebar || s.ui.menu || s.ui.sheet || s.ui.settings || !!s.ui.stopTaskId || !!s.ui.toolDetail);
    stopped.classList.toggle('on', !!s.ui.stopped);
    syncLayerFocus();
    syncClock(s);
    prev = s;
  };
  store.subscribe(render); render(S());
}
window.addEventListener('popstate', () => {
  if (stopHistoryEntry) {
    stopHistoryEntry = false;
    if (S().ui.stopTaskId) setUi({ stopTaskId: null, stopDidAct: false, stopBusyRef: null, stopBusyTaskId: null });
  }
  if (toolHistoryEntry) {
    toolHistoryEntry = false;
    if (S().ui.toolDetail) setUi({ toolDetail: null });
  }
});
function showConnectScreen() {
  const app = $('#app'); clear(app);
  app.append(h('div', { class: 'connect', 'data-testid': 'connect-screen' }, h('h1', {}, 'Nexus AI'), h('p', {}, 'لم تبدأ الجلسة بعد. افتح الرابط الذي ظهر في Termux عند تشغيل المحرك (يحتوي على ?token=...).'),
    h('button', { class: 'primary', onclick: () => location.reload() }, 'إعادة المحاولة')));
}
async function boot() {
  setUnauthorizedHandler(() => { if (S().session.ok) { store.set({ session: { checked: true, ok: false } }); showConnectScreen(); } });
  try { await get('/api/session'); } catch (e) { if (e instanceof ApiError && e.status === 401) { showConnectScreen(); return; } showConnectScreen(); return; }
  store.set({ session: { checked: true, ok: true } }); buildShell();
  try { const w = await get('/api/workspace'); store.set({ workspace: w.path }); } catch { /* optional */ }
  await Promise.all([refreshProviders(), refreshConversations(), refreshApprovals(), refreshHealth(), refreshApprovalPolicy()]).catch(fail);
  const last = readLocal(STORAGE.conversation, null);
  if (last && S().conversations.some((c) => c.id === last)) await loadConversation(last, { quiet: true });
  ws.start();
}
boot();
window.__aip = { store, actions };   // handy for debugging from the console
