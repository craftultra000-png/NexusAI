import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { fmtNum } from '../utils/format.js';

function conversationUsage(s) {
  return (s.convTasks || []).reduce((total, summary) => {
    const usage = s.tasks?.[summary.id]?.usage;
    if (!usage) return total;
    total.runs += Number(usage.runs) || 0;
    total.prompt_tokens += Number(usage.prompt_tokens) || 0;
    total.completion_tokens += Number(usage.completion_tokens) || 0;
    total.cost_usd += Number(usage.cost_usd) || 0;
    total.unpriced_runs += Number(usage.unpriced_runs) || 0;
    return total;
  }, { runs: 0, prompt_tokens: 0, completion_tokens: 0, cost_usd: 0, unpriced_runs: 0 });
}

function usagePanel(s) {
  const usage = conversationUsage(s), hasUsage = usage.runs > 0 || usage.prompt_tokens > 0 || usage.completion_tokens > 0;
  const summary = hasUsage
    ? `${fmtNum(usage.runs)} طلب · ${fmtNum(usage.prompt_tokens + usage.completion_tokens)} توكن`
    : 'لا يوجد استهلاك بعد';
  const cost = usage.cost_usd > 0 || usage.unpriced_runs === 0 ? `≈ $${usage.cost_usd.toFixed(4)}` : 'غير متاح لبعض الطلبات';
  return h('details', { class: 'menu-usage', open: hasUsage, 'data-testid': 'menu-usage' },
    h('summary', {}, icon(ICONS.chart), h('span', { class: 'menu-usage-heading' }, h('b', {}, 'الاستهلاك'), h('small', {}, summary)), icon(ICONS.chevron, 'chev')),
    h('div', { class: 'menu-usage-body' },
      h('div', { class: 'menu-usage-grid', 'data-testid': 'menu-usage-grid' },
        h('span', {}, h('small', {}, 'الطلبات'), h('b', {}, fmtNum(usage.runs))),
        h('span', {}, h('small', {}, 'توكن الإدخال'), h('b', {}, fmtNum(usage.prompt_tokens))),
        h('span', {}, h('small', {}, 'توكن الإخراج'), h('b', {}, fmtNum(usage.completion_tokens))),
        h('span', {}, h('small', {}, 'التكلفة التقديرية'), h('b', { dir: 'ltr' }, cost))),
      usage.unpriced_runs ? h('p', { class: 'menu-usage-note' }, `${fmtNum(usage.unpriced_runs)} طلب بلا تسعير`) : null));
}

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
    body.append(usagePanel(s), h('div', { class: 'menu-separator', role: 'separator' }));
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
