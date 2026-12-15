import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { toast } from './toasts.js';
import { elapsed } from './task_card.js';

const STATUS_LABEL = { running: 'قيد التنفيذ', completed: 'اكتملت', failed: 'فشلت', cancelled: 'أُلغيت', denied: 'رُفضت', rejected: 'مرفوضة', waiting_for_approval: 'بانتظار الموافقة', pending: 'بالانتظار' };
const safeJson = (value) => {
  if (typeof value !== 'string') return value ?? {};
  try { return JSON.parse(value); } catch { return value; }
};
const pretty = (value) => {
  const parsed = safeJson(value);
  return typeof parsed === 'string' ? parsed : JSON.stringify(parsed, null, 2);
};
const resultText = (detail) => {
  const value = detail.result?.tool_call?.result ?? detail.call?.result ?? detail.call?.error ?? '';
  return typeof value === 'string' ? value : JSON.stringify(value, null, 2);
};

export function mountToolDetailSheet(root, store, actions) {
  let rendered = null;
  const build = (detail) => {
    const call = { ...(detail.call || {}), ...(detail.result?.tool_call || {}) }, title = call.title || call.tool || 'تفاصيل الأداة';
    const status = STATUS_LABEL[call.status] || call.status || '—';
    const durationText = call.start && call.end ? elapsed(call.start, call.end) : call.started_at && call.finished_at ? elapsed(call.started_at, call.finished_at) : '';
    const close = h('button', { type: 'button', class: 'icon-btn sm', 'aria-label': 'إغلاق التفاصيل', 'data-testid': 'tool-detail-close', onclick: () => actions.closeToolDetails() }, icon(ICONS.close));
    const titleId = 'tool-detail-title', descId = 'tool-detail-description';
    const state = h('div', { class: `tool-detail-status ${call.status || ''}`, 'data-testid': 'tool-detail-status' }, status, durationText ? h('span', { dir: 'ltr' }, durationText) : null);
    const params = h('section', { class: 'tool-detail-section' }, h('h4', {}, 'المدخلات'),
      h('pre', { class: 'tool-detail-code', dir: 'ltr', tabindex: '0', 'data-testid': 'tool-detail-params' }, pretty(call.params)));
    const text = resultText(detail);
    const result = h('section', { class: 'tool-detail-section tool-detail-output-section' },
      h('div', { class: 'tool-detail-output-head' }, h('h4', {}, 'النتيجة'),
        h('button', { type: 'button', class: 'tool-detail-copy', 'data-testid': 'tool-detail-copy', 'aria-label': 'نسخ نتيجة الأداة', disabled: !text,
          onclick: async () => { try { await navigator.clipboard.writeText(text); toast('تم نسخ النتيجة', 'ok', 1500); } catch { toast('تعذّر النسخ', 'bad'); } } }, icon(ICONS.copy), h('span', {}, 'نسخ'))),
      detail.loading && !detail.result ? h('p', { class: 'tool-detail-loading', 'aria-live': 'polite' }, 'جارٍ تحميل النتيجة…') :
        h('pre', { class: 'tool-detail-code tool-detail-output', dir: 'ltr', tabindex: '0', 'data-testid': 'tool-detail-result' }, text || 'لا توجد نتيجة محفوظة.'),
      detail.loadError ? h('p', { class: 'tool-detail-note', role: 'status' }, 'تعذّر تحميل النتيجة الكاملة؛ المعروض هو الجزء المحفوظ في سجل المهمة.') : null,
      detail.result?.truncated ? h('p', { class: 'tool-detail-note' }, `عُرضت النتيجة حتى حد ${detail.result.limit_bytes || 16384} بايت.`) : null);
    const sheet = h('section', { class: 'sheet tool-detail-sheet', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': titleId, 'aria-describedby': descId, tabindex: '-1', 'data-testid': 'tool-detail-sheet',
      onpointerdown: (e) => { if (e.target.closest('.tool-detail-grab')) e.currentTarget.dataset.dragY = String(e.clientY); },
      onpointerup: (e) => { if (e.currentTarget.dataset.dragY !== undefined) { const delta = e.clientY - Number(e.currentTarget.dataset.dragY); delete e.currentTarget.dataset.dragY; if (delta > 72) actions.closeToolDetails(); } } },
      h('div', { class: 'tool-detail-grab grab', 'aria-hidden': 'true' }),
      h('header', { class: 'tool-detail-head' }, h('div', { class: 'tool-detail-heading' }, h('h3', { id: titleId, dir: 'auto' }, title), h('p', { id: descId }, 'تفاصيل التنفيذ والنتيجة المحفوظة')), state, close),
      h('div', { class: 'tool-detail-body' }, params, result));
    return { sheet, close };
  };
  return (s) => {
    const detail = s.ui.toolDetail;
    root.classList.toggle('open', !!detail);
    if (!detail) { if (rendered) { clear(root); rendered = null; } return; }
    if (rendered !== detail) {
      clear(root);
      const overlay = h('div', { class: 'overlay tool-detail-overlay', 'aria-hidden': 'true', onclick: (e) => { if (e.target === e.currentTarget) actions.closeToolDetails(); } });
      const made = build(detail); root.append(overlay, made.sheet); rendered = detail;
    }
  };
}
