import { h } from '../utils/dom.js';
let root = null;
export function mountToasts(el) { root = el; }
export function toast(message, kind = 'info', ms = 4500) {
  if (!root) return;
  const t = h('div', { class: 'toast ' + kind, role: 'status', 'data-testid': 'toast' }, message);
  root.append(t); setTimeout(() => t.remove(), ms);
}
