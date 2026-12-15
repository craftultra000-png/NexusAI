import { h, clear } from '../utils/dom.js';
import { OP_LABEL, OP_DANGER, fmtNum } from '../utils/format.js';
import { displayName } from '../state/selectors.js';

export function mountApprovals(root, store, actions) {
  return (s) => {
    clear(root); const list = s.approvals; const show = s.ui.approvals && list.length > 0; root.classList.toggle('open', show); if (!show) return;
    const a = list[0], sm = a.summary || {}, danger = OP_DANGER[sm.class] ?? 2;
    root.append(h('div', { class: 'overlay strong' }),
      h('section', { class: `dialog approval d${danger}`, role: 'alertdialog', 'aria-modal': 'true', 'aria-labelledby': 'approval-title', 'data-testid': 'approval-dialog' },
        h('header', {}, h('h3', { id: 'approval-title' }, 'نموذج يطلب تنفيذ عملية'), list.length > 1 ? h('span', { class: 'pill soft' }, `1 من ${list.length}`) : null),
        h('p', { class: 'effect', dir: 'auto', 'data-testid': 'approval-effect' }, sm.effect || ''),
        h('dl', {}, h('dt', {}, 'النوع'), h('dd', {}, OP_LABEL[sm.class] || sm.class || '—'), h('dt', {}, 'الأداة'), h('dd', { dir: 'ltr' }, sm.tool || '—'),
          sm.target ? [h('dt', {}, 'الهدف'), h('dd', { dir: 'ltr', class: 'wrap' }, sm.target)] : null,
          sm.destination ? [h('dt', {}, 'الوجهة'), h('dd', { dir: 'ltr' }, sm.destination)] : null,
          sm.bytes ? [h('dt', {}, 'الحجم'), h('dd', {}, `${fmtNum(sm.bytes)} بايت`)] : null,
          sm.requester ? [h('dt', {}, 'طلبه النموذج'), h('dd', {}, displayName(s, sm.requester))] : null),
        h('div', { class: 'row-btns' },
          h('button', { class: 'primary', 'data-testid': 'approve', onclick: () => actions.decideApproval(a.id, true) }, 'سماح'),
          h('button', { class: 'danger-fill', 'data-testid': 'deny', onclick: () => actions.decideApproval(a.id, false) }, 'رفض'),
          h('button', { class: 'ghost', onclick: () => actions.hideApprovals() }, 'لاحقاً')),
        h('p', { class: 'note' }, 'المهمة تنتظر قرارك. إن لم تقرر خلال المهلة يُرفض الطلب تلقائياً.')));
  };
}
