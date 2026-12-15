import { h, icon } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';

export function mountTopbar(root, store, actions) {
  const badge = h('span', { class: 'badge', hidden: true, 'data-testid': 'approvals-badge' });
  const sidebarBtn = h('button', { class: 'round-btn', 'aria-label': 'سجل المحادثات', title: 'المحادثات', 'data-testid': 'btn-sidebar', onclick: () => actions.toggle('sidebar') }, icon(ICONS.menu));
  const context = h('span', { class: 'conversation-context', dir: 'auto', hidden: true, 'data-testid': 'conversation-title' });
  const pill = h('div', { class: 'title-pill', 'data-testid': 'title-pill' },
    h('span', { class: 'brand-line' }, h('span', { class: 'title-text' }, 'Nexus AI')), context);
  const actionsBtn = h('button', { class: 'round-btn kebab-trigger', 'aria-label': 'خيارات المحادثة والجلسة', title: 'خيارات المحادثة والجلسة', 'data-testid': 'btn-actions', onclick: () => actions.toggle('menu') }, icon(ICONS.more), badge);
  root.append(sidebarBtn, pill, actionsBtn); // RTL: history is rightmost; session and conversation actions are separate.
  return (s) => {
    const n = s.approvals.length;
    badge.hidden = n === 0;
    badge.textContent = String(n);
    const conversation = s.conversations.find((c) => c.id === s.currentId);
    context.textContent = conversation?.title || '';
    context.hidden = !context.textContent;
  };
}
