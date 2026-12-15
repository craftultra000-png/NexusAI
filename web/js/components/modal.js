import { h, clear } from '../utils/dom.js';

export function mountConfirm(root, store, actions) {
  return (s) => {
    clear(root); const c = s.ui.confirm; root.classList.toggle('open', !!c); if (!c) return;
    root.append(h('div', { class: 'overlay', onclick: () => actions.closeConfirm() }),
      h('section', { class: 'dialog', role: 'alertdialog', 'aria-modal': 'true', 'aria-labelledby': 'confirm-title', 'aria-describedby': 'confirm-description', 'data-testid': 'confirm' }, h('h3', { id: 'confirm-title' }, c.title), h('p', { id: 'confirm-description' }, c.body),
        h('div', { class: 'row-btns' }, h('button', { class: c.danger ? 'danger-fill' : 'primary', 'data-testid': 'confirm-yes', onclick: () => { actions.closeConfirm(); c.onConfirm(); } }, c.confirmLabel || 'تأكيد'),
          h('button', { class: 'ghost', 'data-testid': 'confirm-no', onclick: () => actions.closeConfirm() }, 'إلغاء'))));
  };
}
