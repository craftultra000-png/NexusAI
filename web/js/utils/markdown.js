import { esc } from './format.js';
// Safe Markdown subset: everything is escaped first; only tags generated here are emitted. Model output is untrusted.
const safeUrl = (u) => /^https?:\/\/[^\s"'<>]+$/i.test(u);
function inline(src, sources) {
  const stash = [];
  let t = esc(src).replace(/`([^`\n]+)`/g, (_, c) => { stash.push(`<code>${c}</code>`); return `\u0000${stash.length - 1}\u0000`; });
  t = t.replace(/\*\*([^*\n]+)\*\*/g, '<strong>$1</strong>');
  t = t.replace(/(^|[^*\w])\*([^*\n]+)\*(?!\w)/g, '$1<em>$2</em>');
  t = t.replace(/\[([^\]\n]+)\]\((https?:\/\/[^\s)]+)\)/g, (m, txt, url) => {
    const raw = url.replace(/&amp;/g, '&');
    return safeUrl(raw) ? `<a href="${url}" target="_blank" rel="noopener noreferrer">${txt}</a>` : m;
  });
  t = t.replace(/\[S(\d+)\]/g, (m, n) => {
    const s = sources && sources[Number(n) - 1];
    if (s && safeUrl(s.url || '')) return `<a class="cite" href="${esc(s.url)}" target="_blank" rel="noopener noreferrer" title="${esc(s.title || '')}">[S${n}]</a>`;
    return `<span class="cite">[S${n}]</span>`;
  });
  return t.replace(/\u0000(\d+)\u0000/g, (_, i) => stash[Number(i)]);
}
const isTableSep = (l) => /^\s*\|?\s*:?-{2,}:?\s*(\|\s*:?-{2,}:?\s*)*\|?\s*$/.test(l || '');
const cells = (l) => l.trim().replace(/^\|/, '').replace(/\|$/, '').split('|').map((c) => c.trim());
export function renderMarkdown(src, sources = []) {
  const lines = String(src ?? '').replace(/\r\n/g, '\n').split('\n');
  const out = []; let i = 0;
  while (i < lines.length) {
    const l = lines[i];
    if (/^\s*```/.test(l)) {
      const lang = l.replace(/^\s*```/, '').trim(); const buf = []; i++;
      while (i < lines.length && !/^\s*```/.test(lines[i])) buf.push(lines[i++]);
      i++; out.push(`<pre class="code" dir="ltr"><code${lang ? ` data-lang="${esc(lang)}"` : ''}>${esc(buf.join('\n'))}</code></pre>`); continue;
    }
    if (!l.trim()) { i++; continue; }
    let m;
    if ((m = l.match(/^(#{1,4})\s+(.*)$/))) { const n = Math.min(m[1].length + 1, 5); out.push(`<h${n}>${inline(m[2], sources)}</h${n}>`); i++; continue; }
    if (/^\s*([-*_])\1{2,}\s*$/.test(l)) { out.push('<hr>'); i++; continue; }
    if (/^\s*>/.test(l)) { const buf = []; while (i < lines.length && /^\s*>/.test(lines[i])) buf.push(lines[i++].replace(/^\s*>\s?/, '')); out.push(`<blockquote>${buf.map((x) => inline(x, sources)).join('<br>')}</blockquote>`); continue; }
    if (l.includes('|') && isTableSep(lines[i + 1])) {
      const head = cells(l); i += 2; const rows = [];
      while (i < lines.length && lines[i].includes('|') && lines[i].trim()) rows.push(cells(lines[i++]));
      out.push(`<div class="table-wrap"><table><thead><tr>${head.map((c) => `<th>${inline(c, sources)}</th>`).join('')}</tr></thead><tbody>${rows.map((r) => `<tr>${r.map((c) => `<td>${inline(c, sources)}</td>`).join('')}</tr>`).join('')}</tbody></table></div>`); continue;
    }
    if (/^\s*([-*•])\s+/.test(l)) { const buf = []; while (i < lines.length && /^\s*([-*•])\s+/.test(lines[i])) buf.push(lines[i++].replace(/^\s*([-*•])\s+/, '')); out.push(`<ul>${buf.map((x) => `<li>${inline(x, sources)}</li>`).join('')}</ul>`); continue; }
    if (/^\s*\d+[.)]\s+/.test(l)) { const buf = []; while (i < lines.length && /^\s*\d+[.)]\s+/.test(lines[i])) buf.push(lines[i++].replace(/^\s*\d+[.)]\s+/, '')); out.push(`<ol>${buf.map((x) => `<li>${inline(x, sources)}</li>`).join('')}</ol>`); continue; }
    const buf = [];
    while (i < lines.length && lines[i].trim() && !/^\s*(```|#{1,4}\s|>|([-*•]|\d+[.)])\s)/.test(lines[i]) && !(lines[i].includes('|') && isTableSep(lines[i + 1]))) buf.push(lines[i++]);
    if (!buf.length) { buf.push(lines[i++]); }
    out.push(`<p>${buf.map((x) => inline(x, sources)).join('<br>')}</p>`);
  }
  return out.join('\n');
}
