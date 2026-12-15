import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';

export function mountMenu(root, store, actions) {
  const overlay = h('div', { class: 'overlay', 'aria-hidden': 'true', onclick: () => actions.toggle('menu', false) });
  const body = h('div', { class: 'drawer-body action-menu-body' });
  const panel = h('aside', { class: 'drawer action-menu', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'menu-title', 'data-testid': 'menu' },
    h('header', { class: 'drawer-head action-menu-head' }, h('h3', { id: 'menu-title' }, 'إجراءات المحادثة والجلسة'), h('button', { class: 'icon-btn', 'aria-label': 'إغلاق', onclick: () => actions.toggle('menu', false) }, icon(ICONS.close))), body);
  root.append(overlay, panel);
  const section = (title) => h('div', { class: 'menu-section-label' }, title);
  const item = (ic, title, fn, testid, extra = null, danger = false, pressed = null) => h('button', { type: 'button', class: 'menu-item menu-compact-item' + (danger ? ' menu-danger' : ''), 'data-testid': testid, 'aria-pressed': pressed === null ? undefined : String(pressed), onclick: fn },
    icon(ic), h('span', { class: 'menu-label' }, title), extra || null);
  return (s) => {
    root.classList.toggle('open', s.ui.menu);
    if (!s.ui.menu) return;
    clear(body);
    const n = s.approvals.length;
    const conversation = s.conversations.find((c) => c.id === s.currentId);
    const pinned = !!(conversation && (s.pinnedConversations || []).includes(conversation.id));
    if (conversation) {
      body.append(section('المحادثة'),
        item(ICONS.pin, pinned ? 'إلغاء تثبيت المحادثة' : 'تثبيت المحادثة', () => { actions.toggle('menu', false); actions.togglePinConversation(conversation.id); }, 'menu-pin', null, false, pinned),
        item(ICONS.copy, 'تصدير المحادثة JSON', () => { actions.toggle('menu', false); actions.exportConversation(conversation.id); }, 'menu-export'),
        item(ICONS.edit, 'إعادة تسمية', () => { actions.toggle('menu', false); actions.renameConversation(conversation.id, conversation.title); }, 'menu-rename'),
        item(ICONS.trash, 'حذف المحادثة', () => { actions.toggle('menu', false); actions.deleteConversation(conversation.id); }, 'menu-delete', null, true),
        h('div', { class: 'menu-separator', role: 'separator' }));
    }
    body.append(section('الجلسة'),
      item(ICONS.shield, 'طلبات الموافقة', () => { actions.toggle('menu', false); actions.showApprovals(); }, 'menu-approvals', n ? h('span', { class: 'badge static' }, String(n)) : null),
      item(ICONS.refresh, 'تغيير رمز الجلسة', () => { actions.toggle('menu', false); actions.rotateToken(); }, 'menu-rotate'),
      item(ICONS.power, 'إنهاء الجلسة', () => { actions.toggle('menu', false); actions.askShutdown(); }, 'menu-shutdown', null, true));
  };
}
