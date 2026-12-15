import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { renderMarkdown } from '../utils/markdown.js';
import { renderTaskCard, renderTaskDetails, elapsed } from './task_card.js';
import { sourcesOf } from '../state/selectors.js';
import { toast } from './toasts.js';
import { logoBadge, providerName } from './provider_badge.js';
import { tryJson } from '../utils/format.js';

const TIMER_KEYS = ['messages', 'convTasks', 'tasks', 'providers', 'currentId', 'open', 'scrollTick', 'waits'];
export function mountMessages(scroller, store, actions) {
  const list = h('div', { class: 'messages', 'data-testid': 'messages' });
  const down = h('button', { type: 'button', class: 'scroll-down', 'aria-label': 'النزول إلى آخر المحادثة', title: 'آخر المحادثة', 'data-testid': 'scroll-down', hidden: true,
    onclick: () => scroller.scrollTo({ top: scroller.scrollHeight, behavior: 'smooth' }) }, icon(ICONS.down));
  scroller.append(list, down);
  let lastConv = null, lastTick = 0, previous = null;
  const isNearBottom = () => scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight < 200;
  const updateDownButton = () => { down.hidden = isNearBottom(); };
  const updateElapsed = (s) => {
    const now = Number(s.clockNow) || Date.now();
    list.querySelectorAll('[data-testid="activity-elapsed"][data-start]').forEach((el) => {
      if (el.dataset.running === 'true') el.textContent = elapsed(el.dataset.start, now) || '00:00';
    });
  };
  scroller.addEventListener('scroll', updateDownButton, { passive: true });

  function messageNode(s, m, actions, isLastAssistant) {
    if (m.role === 'user') {
      const isLong = String(m.content || '').length > 230;
      const text = h('div', { class: 'user-message-text' + (isLong ? ' clamped' : ''), dir: 'auto' }, m.content);
      const expand = isLong ? h('button', { type: 'button', class: 'expand-message', 'data-testid': 'user-expand', 'aria-expanded': 'false',
        onclick: (e) => { const open = text.classList.toggle('expanded'); text.classList.toggle('clamped', !open); e.currentTarget.textContent = open ? 'إظهار أقل' : 'توسيع'; e.currentTarget.setAttribute('aria-expanded', String(open)); } }, 'توسيع') : null;
      return h('article', { class: 'msg user', 'data-testid': 'msg-user' }, h('div', { class: 'bubble', dir: 'auto' }, text, expand));
    }
    const meta = tryJson(m.meta, {}) || {}, task = m.task_id && s.tasks[m.task_id], runs = task?.runs || [];
    const refs = [];
    if (meta.model_ref) refs.push(meta.model_ref);
    else if (meta.synthesizer) refs.push(meta.synthesizer);
    else if (runs.length) {
      const relevant = m.author === 'Coding report' ? runs.filter((r) => String(r.stage || '').includes('code')) : runs;
      (relevant.length ? relevant : runs).forEach((r) => { if (r.model_ref) refs.push(r.model_ref); });
    }
    const seenProviders = new Set();
    const logos = refs.filter((ref) => { const name = providerName(ref); if (!name || seenProviders.has(name)) return false; seenProviders.add(name); return true; }).slice(0, 3)
      .map((ref) => logoBadge(s, providerName(ref), 'sm'));
    const details = task && ['completed', 'failed', 'cancelled', 'interrupted'].includes(task.task?.status) ? renderTaskDetails(s, m.task_id, actions) : null;
    const copy = isLastAssistant ? h('div', { class: 'response-actions' }, h('button', { type: 'button', class: 'response-action', 'aria-label': 'نسخ الرد', title: 'نسخ الرد', 'data-testid': 'copy-last-response',
      onclick: async () => { try { await navigator.clipboard.writeText(m.content); toast('تم النسخ', 'ok', 1500); } catch { toast('تعذّر النسخ', 'bad'); } } }, icon(ICONS.copy), h('span', {}, 'نسخ'))) : null;
    return h('article', { class: 'msg assistant', 'data-testid': 'msg-assistant', 'data-task-id': m.task_id || '' }, h('div', { class: 'msg-head' }, h('span', { class: 'author', 'data-testid': 'author' }, h('span', { class: 'author-logos', 'data-testid': 'author-logos' }, logos), m.author || 'المساعد')),
      h('div', { class: 'md', dir: 'auto', html: renderMarkdown(m.content, sourcesOf(s, m.task_id)) }), details, copy);
  }
  return (s) => {
    if (previous && previous.clockNow !== s.clockNow && TIMER_KEYS.every((key) => key === 'open' ? previous.ui.open === s.ui.open : previous[key] === s[key])) {
      updateElapsed(s); updateDownButton(); previous = s; return;
    }
    const nearBottom = isNearBottom();
    const changedConv = lastConv !== s.currentId || lastTick !== s.scrollTick; lastConv = s.currentId; lastTick = s.scrollTick;
    clear(list);
    const entries = [];
    const lastAssistantIndex = s.messages.reduce((last, message, index) => message.role === 'user' ? last : index, -1);
    s.messages.forEach((m, index) => entries.push({ t: m.created_at, o: m.role === 'user' ? 0 : 2, node: () => messageNode(s, m, actions, index === lastAssistantIndex) }));
    s.convTasks.forEach((t) => entries.push({ t: t.created_at + 1, o: 1, node: () => renderTaskCard(s, t, actions) }));
    entries.sort((a, b) => a.t - b.t || a.o - b.o);
    entries.forEach((e) => { const n = e.node(); if (n) list.append(n); });
    if (changedConv || nearBottom) scroller.scrollTo({ top: scroller.scrollHeight, behavior: changedConv ? 'auto' : 'smooth' });
    updateElapsed(s); updateDownButton(); previous = s;
  };
}
