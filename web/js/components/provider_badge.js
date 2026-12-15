import { h } from '../utils/dom.js';

export const providerName = (ref) => (ref.includes('/') ? ref.slice(0, ref.indexOf('/')) : ref);
export const findProvider = (s, name) => s.providers.find((p) => p.name === name) || null;

/* Provider logo on a light tile (several marks are black). Falls back to a monogram when no logo is configured or the file is missing. */
export function logoBadge(s, name, size = 'md') {
  const p = findProvider(s, name), label = (p && p.label) || name;
  const tile = h('span', { class: `plogo ${size}`, role: 'img', 'aria-label': label, title: label, 'data-provider': name });
  const mono = () => { tile.classList.add('mono'); tile.textContent = String(label).slice(0, 1).toUpperCase(); };
  if (p && p.logo && /^[a-z0-9_-]+$/.test(p.logo)) {
    const img = h('img', { src: `/assets/logos/${p.logo}.png`, alt: '', loading: 'lazy', decoding: 'async', width: '128', height: '128' });
    img.addEventListener('error', () => { img.remove(); mono(); });
    tile.append(img);
  } else mono();
  return tile;
}
const TIERS = { free: ['مجاني', 'ok'], trial: ['تجريبي', 'warn'], paid: ['مدفوع', 'paid'] };
export function tierTag(tier) { const t = TIERS[tier]; return t ? h('span', { class: 'tag ' + t[1], 'data-testid': 'tier-tag' }, t[0]) : null; }
/* list price in USD per 1M tokens (input / output). 0/0 means free. */
export function priceChip(m) {
  if (typeof m.price_in !== 'number') return null;
  const free = m.price_in === 0 && m.price_out === 0, f = (n) => (n >= 10 ? n.toFixed(0) : n.toFixed(2));
  return h('span', { class: 'price' + (free ? ' free' : ''), dir: 'ltr', title: 'سعر القائمة لكل مليون رمز (مدخل / مخرج)', 'data-testid': 'price-chip' }, free ? 'FREE' : `$${f(m.price_in)} / $${f(m.price_out)}`);
}
