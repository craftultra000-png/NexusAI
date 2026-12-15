import { h, clear } from '../utils/dom.js';
import { displayName } from '../state/selectors.js';
import { logoBadge, providerName } from './provider_badge.js';

const ACTIVE = ['queued', 'running', 'waiting_for_approval', 'waiting_for_user'];
const STATUS_LABEL = {
  running: 'قيد التنفيذ', queued: 'بالانتظار', pending: 'بالانتظار', completed: 'اكتمل',
  failed: 'فشل', cancelled: 'أُلغيت', interrupted: 'توقّف', stopped: 'أُوقف', idle: 'لم يبدأ بعد',
  waiting_for_provider: 'ينتظر المزوّد', waiting_for_approval: 'بانتظار الموافقة',
};
const isTaskActive = (task) => !!task && (ACTIVE.includes(task.status) || task.active === true);
const modelsOf = (task) => (Array.isArray(task?.config?.models) ? task.config.models : []).map((m) => {
  if (typeof m === 'string') return m;
  return m.model_ref || `${m.provider || ''}/${m.model || ''}`;
}).filter((ref) => ref.includes('/'));
const stoppedOf = (task) => new Set((Array.isArray(task?.plan?.stopped_models) ? task.plan.stopped_models : []).map((m) => {
  if (typeof m === 'string') return m;
  return m.model_ref || `${m.provider || ''}/${m.model || ''}`;
}));
function latestRun(runs, ref) {
  return (runs || []).filter((run) => run.model_ref === ref).reduce((latest, run) => {
    if (!latest) return run;
    return (Number(run.started_at) || 0) >= (Number(latest.started_at) || 0) ? run : latest;
  }, null);
}
function duration(start, now) {
  const from = Number(start) || 0;
  if (!from) return '';
  const sec = Math.max(0, Math.floor((now - from) / 1000));
  return `${String(Math.floor(sec / 60)).padStart(2, '0')}:${String(sec % 60).padStart(2, '0')}`;
}
function rowState(s, task, runs, ref, stopped) {
  if (stopped.has(ref)) return 'stopped';
  const run = latestRun(runs, ref);
  if (run?.status === 'failed') return 'failed';
  if (task.status === 'queued') return 'queued';
  if (s.waits?.[task.id]?.model_ref === ref) return 'waiting_for_provider';
  if (isTaskActive(task)) return 'running';
  return run?.status || 'idle';
}

export function mountStopSheet(root, store, actions) {
  let renderedId = null, renderedDetail = null, renderedProviders = null, renderedDidAct = null, pendingFocusRef = null;
  let rowEls = new Map(), elapsedEls = new Map(), dialog = null, cancelBtn = null;

  const updateLiveRows = (s, detail) => {
    if (!dialog || !detail) return;
    const task = detail.task || {}, models = modelsOf(task), stopped = stoppedOf(task), runs = detail.runs || [];
    models.forEach((ref) => {
      const row = rowEls.get(ref); if (!row) return;
      const state = rowState(s, task, runs, ref, stopped);
      row.dataset.status = state;
      const status = row.querySelector('[data-testid="stop-model-status"]');
      if (status) status.textContent = STATUS_LABEL[state] || state || 'قيد التنفيذ';
      const run = latestRun(runs, ref), elapsed = elapsedEls.get(ref);
      if (elapsed) elapsed.textContent = ['running', 'waiting_for_provider', 'waiting_for_approval', 'queued'].includes(state)
        ? duration(run?.status === 'running' ? run.started_at : task.started_at, Number(s.clockNow) || Date.now()) : '';
      const button = row.querySelector(`.stop-model-action[data-model-ref="${CSS.escape(ref)}"]`);
      if (button) {
        button.disabled = stopped.has(ref) || state === 'failed' || state === 'completed' || s.ui.stopBusyRef === ref;
        button.hidden = !['running', 'waiting_for_provider', 'waiting_for_approval', 'queued'].includes(state);
        button.textContent = stopped.has(ref) ? 'أُوقف' : 'إيقاف';
        button.setAttribute('aria-label', stopped.has(ref) ? `تم إيقاف ${displayName(s, ref)}` : `إيقاف ${displayName(s, ref)}`);
      }
    });
    const remaining = models.filter((ref) => !stopped.has(ref)).length;
    const remain = dialog.querySelector('[data-testid="stop-model-count"]');
    if (remain) remain.textContent = `${remaining} من ${models.length} نماذج ما زالت متاحة للإيقاف`;
    const allBtn = dialog.querySelector('[data-testid="stop-all"]');
    if (allBtn) allBtn.disabled = remaining === 0 || s.ui.stopBusyTaskId === task.id;
  };

  const build = (s, id, detail) => {
    const task = detail.task || {}, models = modelsOf(task), runs = detail.runs || [], stopped = stoppedOf(task);
    const rows = h('ul', { class: 'stop-model-list', 'data-testid': 'stop-model-list', 'aria-label': 'النماذج في المهمة' });
    rowEls = new Map(); elapsedEls = new Map();
    models.forEach((ref) => {
      const name = displayName(s, ref), provider = providerName(ref), run = latestRun(runs, ref), state = rowState(s, task, runs, ref, stopped);
      const elapsed = h('small', { class: 'stop-model-elapsed', dir: 'ltr', 'data-testid': 'stop-model-elapsed' }, ['running', 'waiting_for_provider', 'waiting_for_approval', 'queued'].includes(state)
        ? duration(run?.status === 'running' ? run.started_at : task.started_at, Number(s.clockNow) || Date.now()) : '');
      const button = h('button', { type: 'button', class: 'stop-model-action', 'data-testid': `stop-model-${ref}`, 'data-model-ref': ref,
        'aria-label': stopped.has(ref) ? `تم إيقاف ${name}` : `إيقاف ${name}`, disabled: stopped.has(ref) || s.ui.stopBusyRef === ref,
        hidden: !['running', 'waiting_for_provider', 'waiting_for_approval', 'queued'].includes(state),
        onclick: () => actions.stopModel(id, ref) }, stopped.has(ref) ? 'أُوقف' : 'إيقاف');
      const row = h('li', { class: 'stop-model-row', 'data-testid': 'stop-model-row', 'data-model-ref': ref, 'data-status': state },
        logoBadge(s, provider, 'sm'),
        h('span', { class: 'stop-model-copy' }, h('b', { dir: 'auto' }, name),
          h('span', { class: 'stop-model-state' }, h('span', { class: 'stop-state-dot', 'aria-hidden': 'true' }),
            h('small', { 'data-testid': 'stop-model-status' }, STATUS_LABEL[state] || state || 'قيد التنفيذ'), elapsed)),
        button);
      rowEls.set(ref, row); elapsedEls.set(ref, elapsed); rows.append(row);
    });
    const close = h('button', { type: 'button', class: 'icon-btn sm', 'aria-label': 'إغلاق', 'data-testid': 'stop-close', onclick: () => actions.closeStopSheet() }, '×');
    const titleId = 'stop-sheet-title', descId = 'stop-sheet-description';
    const sheet = h('section', { class: 'sheet stop-sheet', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': titleId,
      'aria-describedby': descId, tabindex: '-1', 'data-testid': 'stop-dialog', onpointerdown: (e) => {
        if (e.target.closest('.stop-sheet-grab')) e.currentTarget.dataset.dragY = String(e.clientY);
      }, onpointerup: (e) => {
        if (e.currentTarget.dataset.dragY !== undefined) {
          const delta = e.clientY - Number(e.currentTarget.dataset.dragY); delete e.currentTarget.dataset.dragY;
          if (delta > 72) actions.closeStopSheet();
        }
      } },
      h('div', { class: 'stop-sheet-grab grab stop-sheet-grab', 'aria-hidden': 'true' }),
      h('header', { class: 'stop-sheet-head sheet-head' }, h('div', { class: 'stop-sheet-title' },
        h('h3', { id: titleId }, 'إيقاف المهمة'),
        h('p', { id: descId }, 'اختر نموذجاً لإيقافه مع إبقاء بقية المهمة تعمل، أو أوقف جميع النماذج.')),
      close),
      h('div', { class: 'stop-sheet-body sheet-body' },
        h('p', { class: 'stop-model-count', 'data-testid': 'stop-model-count' }, `${models.filter((ref) => !stopped.has(ref)).length} من ${models.length} نماذج ما زالت متاحة للإيقاف`), rows,
        h('div', { class: 'stop-sheet-footer' },
          h('button', { type: 'button', class: 'danger-fill stop-all-btn', 'data-testid': 'stop-all', disabled: models.length === stopped.size || s.ui.stopBusyTaskId === id,
            onclick: () => actions.stopAllTask(id) }, 'إيقاف الكل'),
          (cancelBtn = h('button', { type: 'button', class: 'ghost stop-cancel-btn', 'data-testid': 'stop-cancel', 'data-initial-focus': 'true',
            onclick: () => actions.closeStopSheet() }, s.ui.stopDidAct ? 'إغلاق' : 'تراجع')))));
    return { sheet, rows };
  };

  return (s) => {
    const id = s.ui.stopTaskId, detail = id && s.tasks[id];
    root.classList.toggle('open', !!(id && detail));
    if (!id || !detail || !isTaskActive(detail.task)) {
      if (id && detail && !isTaskActive(detail.task)) actions.closeStopSheet();
      if (renderedId !== null) { clear(root); renderedId = null; renderedDetail = null; dialog = null; pendingFocusRef = null; }
      return;
    }
    if (id !== renderedId || detail !== renderedDetail || s.providers !== renderedProviders || s.ui.stopDidAct !== renderedDidAct) {
      const focusedRef = root.contains(document.activeElement) ? document.activeElement?.dataset?.modelRef : pendingFocusRef;
      pendingFocusRef = focusedRef || null;
      clear(root);
      const overlay = h('div', { class: 'overlay stop-sheet-overlay', 'aria-hidden': 'true', onclick: (e) => { if (e.target === e.currentTarget) actions.closeStopSheet(); } });
      const made = build(s, id, detail); dialog = made.sheet; root.append(overlay, dialog);
      cancelBtn = dialog.querySelector('[data-testid="stop-cancel"]');
      renderedId = id; renderedDetail = detail; renderedProviders = s.providers; renderedDidAct = s.ui.stopDidAct;
      if (focusedRef) requestAnimationFrame(() => {
        const target = dialog?.querySelector(`[data-model-ref="${CSS.escape(focusedRef)}"]:not([disabled]):not([hidden])`)
          || dialog?.querySelector('.stop-model-action:not([disabled]):not([hidden])')
          || dialog?.querySelector('[data-testid="stop-cancel"]');
        if (target) { target.focus(); pendingFocusRef = null; }
      });
    }
    if (cancelBtn) cancelBtn.textContent = s.ui.stopDidAct ? 'إغلاق' : 'تراجع';
    updateLiveRows(s, detail);
  };
}
