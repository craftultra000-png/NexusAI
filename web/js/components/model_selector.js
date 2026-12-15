import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { displayName } from '../state/selectors.js';
import { logoBadge } from './provider_badge.js';

const toggle = (label, hint, on, onPick, testid) => h('button', { type: 'button', class: 'switch-row', role: 'switch', 'aria-checked': on ? 'true' : 'false', 'data-testid': testid, onclick: () => onPick(!on) },
  h('span', { class: 'switch-text' }, h('b', {}, label), hint ? h('small', {}, hint) : null), h('span', { class: 'switch' + (on ? ' on' : '') }, h('i')));

function selectedChip(s, actions, ref) {
  const provider = ref.slice(0, ref.indexOf('/'));
  const name = displayName(s, ref);
  return h('button', { type: 'button', class: 'chip selected-model-chip model-choice-chip is-selected', 'data-testid': 'picked-model-chip', 'aria-label': `إزالة ${name}`, onclick: () => actions.toggleModel(ref) },
    logoBadge(s, provider, 'sm'), h('span', { class: 'selected-name', dir: 'auto' }, name), h('span', { class: 'chip-x', 'aria-hidden': 'true' }, '×'));
}

function optionChip(s, actions, provider, model) {
  const ref = `${provider.name}/${model.model}`;
  const picked = s.selected.includes(ref);
  return h('button', { type: 'button', class: 'model-choice-chip available-model-chip' + (picked ? ' on' : ''), role: 'checkbox', 'aria-checked': picked ? 'true' : 'false', 'data-testid': 'model-option-chip', 'data-ref': ref, title: model.model, onclick: () => actions.toggleModel(ref) },
    logoBadge(s, provider.name, 'sm'), h('span', { class: 'model-choice-name', dir: 'auto' }, model.display || displayName(s, ref)),
    h('span', { class: 'model-choice-mark', 'aria-hidden': 'true' }, picked ? icon(ICONS.check) : icon(ICONS.plus)));
}

export function mountModelSheet(root, store, actions) {
  const overlay = h('div', { class: 'overlay', onclick: () => actions.toggle('sheet', false) });
  const body = h('div', { class: 'sheet-body' });
  const sheet = h('section', { class: 'sheet', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'model-sheet-title', 'data-testid': 'model-sheet' }, h('div', { class: 'grab', 'aria-hidden': 'true' }), body);
  root.append(overlay, sheet);
  let last = {};
  return (s) => {
    const open = s.ui.sheet;
    root.classList.toggle('open', open);
    if (!open) { last = {}; return; }
    const opened = s.ui.modelAdvancedProviders || [];
    if (last.sel === s.selected && last.opts === s.opts && last.prov === s.providers && last.opened === opened && last.open) return;
    last = { sel: s.selected, opts: s.opts, prov: s.providers, opened, open: true };
    clear(body);
    const n = s.selected.length;
    const close = h('button', { class: 'icon-btn', 'aria-label': 'إغلاق', onclick: () => actions.toggle('sheet', false) }, icon(ICONS.close));
    body.append(h('header', { class: 'sheet-head' },
      h('div', { class: 'sheet-title' }, h('h3', { id: 'model-sheet-title' }, 'اختيار النماذج'), h('p', { class: 'muted' }, n === 0 ? 'اختر نموذجاً للدردشة، أو افتح الوضع المتقدم بجانب المزوّد لاستعراض نماذجه.' : n === 1 ? 'دردشة مع نموذج واحد.' : `مهمة جماعية بين ${n} نماذج: تحليل مستقل ← نقاش ← مواقف نهائية ← تقرير.`)),
      h('div', { class: 'sheet-meta' }, h('span', { class: 'selected-count', 'data-testid': 'selected-count' }, n ? `${n} مختار` : 'لم تختر بعد'), close)));
    if (n) body.append(h('section', { class: 'picked-models', 'data-testid': 'picked-models' },
      h('div', { class: 'picked-models-head' }, h('b', {}, 'النماذج المختارة'), h('button', { class: 'link-btn', type: 'button', 'data-testid': 'clear-models', onclick: () => s.selected.forEach((r) => actions.toggleModel(r)) }, 'مسح الكل')),
      h('div', { class: 'picked-model-list' }, s.selected.map((r) => selectedChip(s, actions, r)))));
    const providers = (s.providers || []).filter((p) => p.models.some((m) => m.enabled));
    if (!providers.length) {
      body.append(h('div', { class: 'empty-state' }, h('p', { class: 'muted pad' }, 'لا توجد نماذج متاحة بعد. أضف مفتاحاً أو اكتشف النماذج من الإعدادات.'),
        h('button', { class: 'primary', 'data-testid': 'open-settings', onclick: () => { actions.toggle('sheet', false); actions.openSettings(); } }, icon(ICONS.key), ' إدارة المزوّدين والنماذج')));
    } else {
      body.append(h('p', { class: 'provider-picker-hint', 'data-testid': 'provider-picker-hint' }, 'افتح «الوضع المتقدم» بجانب أي مزوّد لعرض نماذجه كشرائح.'));
      providers.forEach((p) => {
        const models = p.models.filter((m) => m.enabled);
        const expanded = opened.includes(p.name);
        const trigger = h('button', { type: 'button', class: 'provider-advanced-trigger' + (expanded ? ' on' : ''), 'data-testid': 'provider-advanced-toggle', 'data-provider': p.name, 'aria-expanded': String(expanded), onclick: () => actions.toggleProviderAdvanced(p.name) },
          h('span', {}, 'الوضع المتقدم'), h('small', {}, String(models.length)), icon(ICONS.chevron));
        body.append(h('section', { class: 'group model-group', 'data-testid': 'provider-group', 'data-provider': p.name, role: 'group', 'aria-label': p.label || p.name },
          h('div', { class: 'group-head provider-group-head' }, logoBadge(s, p.name, 'md'), h('strong', {}, p.label || p.name), trigger),
          expanded ? h('div', { class: 'model-chip-grid', 'data-testid': 'provider-model-list' }, models.map((m) => optionChip(s, actions, p, m))) : null));
      });
    }
    const o = s.opts;
    const modeSelect = h('select', { class: 'select', 'data-testid': 'select-mode', onchange: (e) => actions.setOpt({ mode: e.target.value, tools: e.target.value === 'coding' ? true : o.tools }) },
      h('option', { value: 'auto', selected: o.mode === 'auto' }, 'تلقائي'), h('option', { value: 'coding', selected: o.mode === 'coding' }, 'برمجة'));
    const researchSelect = h('select', { class: 'select', 'data-testid': 'select-research', onchange: (e) => actions.setOpt({ research: e.target.value }) },
      h('option', { value: 'auto', selected: o.research === 'auto' }, 'حسب الحاجة'), h('option', { value: 'on', selected: o.research === 'on' }, 'دائماً'), h('option', { value: 'off', selected: o.research === 'off' }, 'إيقاف'));
    const adv = h('section', { class: 'adv' }, h('h4', {}, 'إعدادات المهمة'), h('p', { class: 'muted small' }, 'تُحفظ هذه الاختيارات كافتراضيات للمحادثات القادمة.'),
      h('label', { class: 'field-label select-field' }, h('span', {}, 'نوع المهمة'), modeSelect),
      h('label', { class: 'field-label select-field' }, h('span', {}, 'البحث على الإنترنت'), researchSelect),
      (n === 1 || o.mode === 'coding') ? toggle('السماح بالأدوات', 'القراءة والبحث متاحان؛ كل كتابة أو تنفيذ يتطلب موافقتك.', o.tools, (v) => actions.setOpt({ tools: v }), 'toggle-tools') : null,
      n === 1 ? toggle('التحويل التلقائي', 'إذا فشل النموذج ينتقل لنموذج آخر متاح', o.fallback, (v) => actions.setOpt({ fallback: v }), 'toggle-fallback') : null,
      n >= 2 && o.mode !== 'coding' ? h('div', { class: 'collab-options' }, h('label', { class: 'field-label' }, 'نموذج التقرير النهائي'),
        h('select', { class: 'select', 'data-testid': 'select-synth', onchange: (e) => { const v = e.target.value; setTimeout(() => actions.setOpt({ synth: v }), 0); } },
          h('option', { value: '' }, 'تلقائي (أول نموذج)'), s.selected.map((r) => h('option', { value: r, selected: o.synth === r }, displayName(s, r)))),
        toggle('فحص وضوح الطلب قبل البدء', 'يمنع صرف الرموز على طلب غامض؛ يسألك النموذج سؤالاً قبل بدء النقاش.', o.preflight, (v) => actions.setOpt({ preflight: v }), 'toggle-preflight'),
        h('label', { class: 'field-label' }, 'توقّف ناعم بعد عدد جولات النقاش'),
        h('input', { class: 'num', type: 'number', min: '1', max: '50', value: String(o.soft), 'data-testid': 'input-soft', onchange: (e) => { const v = Math.max(1, Math.min(50, Number(e.target.value) || 3)); setTimeout(() => actions.setOpt({ soft: v }), 0); } }),
        h('label', { class: 'field-label' }, 'حد صارم للجولات (0 = بلا حد)'),
        h('input', { class: 'num', type: 'number', min: '0', max: '50', value: String(o.hard || 0), 'data-testid': 'input-hard', onchange: (e) => { const v = Math.max(0, Math.min(50, Number(e.target.value) || 0)); setTimeout(() => actions.setOpt({ hard: v }), 0); } }),
        h('p', { class: 'note' }, 'كل جولة ترسل تحليلات النماذج الأخرى إلى جميع النماذج المشاركة، لذلك يزيد استهلاك التوكن.')) : null);
    body.append(adv, h('footer', { class: 'sheet-footer' }, h('button', { class: 'primary wide', 'data-testid': 'sheet-done', onclick: () => actions.toggle('sheet', false) }, n ? `تم (${n})` : 'إغلاق')));
  };
}
