import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { relTime } from '../utils/format.js';

export function mountSidebar(root, store, actions) {
  const overlay = h('div', { class: 'overlay', onclick: () => actions.toggle('sidebar', false) });
  const list = h('div', { class: 'conv-list', 'data-testid': 'conv-list' });
  const settings = h('button', { class: 'menu-item sidebar-settings', 'data-testid': 'sidebar-settings', onclick: () => { actions.toggle('sidebar', false); actions.openSettings(); } },
    icon(ICONS.gear), h('span', {}, h('b', {}, 'الإعدادات'), h('small', {}, 'المظهر وسلوك المحادثة')));
  const panel = h('aside', { class: 'drawer right', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'sidebar-title', 'data-testid': 'sidebar' },
    h('header', { class: 'drawer-head' }, h('h3', { id: 'sidebar-title' }, 'سجل المحادثات'), h('button', { class: 'icon-btn', 'aria-label': 'إغلاق', onclick: () => actions.toggle('sidebar', false) }, icon(ICONS.close))),
    h('button', { class: 'primary wide', 'data-testid': 'btn-new-chat', onclick: () => { actions.newChat(); actions.toggle('sidebar', false); } }, icon(ICONS.plus), ' محادثة جديدة'), list,
    h('footer', { class: 'sidebar-footer' }, settings));
  root.append(overlay, panel);
  return (s) => {
    root.classList.toggle('open', s.ui.sidebar); if (!s.ui.sidebar) return;
    clear(list);
    const pins = new Set(s.pinnedConversations || []);
    const conversations = [...s.conversations].sort((a, b) => Number(pins.has(b.id)) - Number(pins.has(a.id)));
    if (!conversations.length) list.append(h('p', { class: 'muted pad' }, 'لا توجد محادثات بعد.'));
    conversations.forEach((c) => {
      const isPinned = pins.has(c.id);
      list.append(h('div', { class: 'conv' + (c.id === s.currentId ? ' on' : '') + (isPinned ? ' pinned' : ''), 'data-testid': 'conv-item', 'data-conversation-id': c.id },
        h('button', { class: 'conv-main', onclick: () => { actions.openConversation(c.id); actions.toggle('sidebar', false); } },
          h('span', { class: 'conv-title-line', dir: 'auto' }, isPinned ? icon(ICONS.pin, 'conv-pin') : null, h('span', { class: 'conv-title' }, c.title)),
          h('small', {}, relTime(c.updated_at), c.active_tasks ? ' · ● قيد العمل' : '')),
        h('button', { class: 'icon-btn sm', 'aria-label': 'إعادة تسمية', onclick: () => actions.renameConversation(c.id, c.title) }, icon(ICONS.edit)),
        h('button', { class: 'icon-btn sm danger', 'aria-label': 'حذف', onclick: () => actions.deleteConversation(c.id) }, icon(ICONS.trash))));
    });
  };
}
