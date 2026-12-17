import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { logoBadge, tierTag, priceChip } from './provider_badge.js';

const toggle = (label, hint, on, onPick, testid) => h('button', { type: 'button', class: 'switch-row', role: 'switch', 'aria-checked': on ? 'true' : 'false', 'data-testid': testid, onclick: () => onPick(!on) },
  h('span', { class: 'switch-text' }, h('b', {}, label), hint ? h('small', {}, hint) : null), h('span', { class: 'switch' + (on ? ' on' : '') }, h('i')));

const SEARCH_ENGINES = [
  { id: 'rustxng', name: 'RustXNG', status: 'مضمّن', title: 'محلي — سريع — خفيف', detail: 'مناسب للبحث التقني والأخبار العالمية', language: 'اللغة الأفضل: الإنجليزية' },
  { id: 'ddg', name: 'DuckDuckGo', status: 'متاح', title: 'لا يحتاج تثبيتًا', detail: 'يدعم العربية والإنجليزية', language: 'قد تكون النتائج محدودة أو يظهر حظر مؤقت' },
  { id: 'searxng', name: 'SearXNG', status: 'غير مثبت', title: 'محرك متكامل — مناسب للبحث العربي ومتعدد اللغات', detail: 'يحتاج تنزيلًا وتثبيتًا', language: 'الحجم يظهر قبل التثبيت — يحتاج مساحة وذاكرة أكبر' },
];

export function mountSettings(root, store, actions) {
  const drafts = { key: {}, model: {}, display: {} };
  const local = { tests: {}, found: {}, busy: {}, expanded: {}, actionRef: null };
  let view = 'settings', lastState = null, longPressTimer = null;

  const title = h('h3', { id: 'settings-title' }, 'الإعدادات');
  const description = h('p', { class: 'muted small' }, 'خصّص طريقة المحادثة والتعاون بين النماذج.');
  const closeBtn = h('button', { class: 'icon-btn', 'aria-label': 'إغلاق', 'data-testid': 'settings-close', onclick: () => actions.closeSettings() }, icon(ICONS.close));
  const head = h('header', { class: 'modal-head settings-page-head' }, h('div', { class: 'settings-page-title' }, title, description), closeBtn);
  const body = h('div', { class: 'modal-body', 'data-testid': 'settings-page-body' });
  const providerFooter = h('footer', { class: 'provider-page-footer', hidden: true, 'data-testid': 'provider-page-footer' },
    h('button', { class: 'primary wide', type: 'button', 'data-testid': 'providers-back', onclick: () => { view = 'settings'; local.actionRef = null; rerender(); } }, 'رجوع إلى الإعدادات'));
  const dialog = h('section', { class: 'modal-full settings-modal', role: 'dialog', 'aria-modal': 'true', 'aria-labelledby': 'settings-title', 'data-testid': 'settings' }, head, body, providerFooter);
  root.append(dialog);

  let lastProv = null, lastPrefs = null, lastOpts = null, lastHealth = null, lastConn = null, lastWorkspace = null, lastApproval = null, lastSearchEngine = null, lastView = null, lastOpen = false;
  const clearPress = () => { if (longPressTimer) clearTimeout(longPressTimer); longPressTimer = null; };
  const rerender = () => { if (lastState) render(lastState); };
  const rowBusy = async (key, fn) => { local.busy[key] = true; rerender(); try { await fn(); } finally { local.busy[key] = false; rerender(); } };

  function revealModelActions(ref) {
    clearPress();
    local.actionRef = ref;
    rerender();
  }

  function renderGeneralSettings(s) {
    const prefs = s.prefs || { theme: 'dark', enterToSend: true, rememberModels: true };
    const opts = s.opts;
    const health = s.health || {};
    const metrics = health.metrics || {};
    const connection = s.conn === 'open' ? 'متصل' : s.conn === 'closed' ? 'غير متصل' : 'جارٍ الاتصال';
    const providerLink = h('button', { type: 'button', class: 'provider-settings-link', 'data-testid': 'open-provider-settings', onclick: () => { view = 'providers'; local.actionRef = null; rerender(); } },
      h('span', { class: 'provider-settings-link-icon' }, icon(ICONS.key)),
      h('span', { class: 'provider-settings-link-copy' }, h('b', {}, 'المزوّدون والمفاتيح والنماذج'), h('small', {}, 'إدارة مفاتيح API وتفعيل النماذج واختبارها.')),
      icon(ICONS.chevron, 'provider-settings-link-chevron'));
    const selectedEngine = s.searchEngine || 'rustxng';
    const searchCards = h('div', { class: 'search-engine-cards', 'data-testid': 'search-engine-cards' });
    SEARCH_ENGINES.forEach((engine) => {
      const selected = selectedEngine === engine.id;
      searchCards.append(h('button', { type: 'button', class: 'search-engine-card' + (selected ? ' selected' : ''), role: 'radio', 'aria-checked': String(selected), 'data-testid': 'search-engine-option', 'data-engine': engine.id, onclick: () => { store.set({ searchEngine: engine.id }); actions.setSearchEngine(engine.id); } },
        h('div', { class: 'search-engine-card-head' }, h('span', { class: 'search-engine-name' }, engine.name), h('span', { class: 'tag ' + (engine.id === 'searxng' ? 'warn' : 'ok') }, engine.status)),
        h('b', { class: 'search-engine-title' }, engine.title),
        h('span', { class: 'search-engine-detail' }, engine.detail),
        h('span', { class: 'search-engine-detail' }, engine.language),
        selected ? h('span', { class: 'search-engine-selected' }, 'المحدد حاليًا') : null));
    });

    body.append(
      h('section', { class: 'settings-section engine-status-section', 'data-testid': 'engine-status' },
        h('div', { class: 'settings-section-head' }, h('h4', {}, 'حالة المحرك'), h('p', { class: 'muted small' }, 'حالة الاتصال والمهام في جلسة Termux الحالية.')),
        h('div', { class: 'settings-grid' },
          h('div', { class: 'settings-field' }, h('span', {}, 'الاتصال'), h('b', { class: 'engine-connection', 'data-testid': 'engine-connection', 'data-connection': s.conn }, connection)),
          h('div', { class: 'settings-field' }, h('span', {}, 'المهام النشطة'), h('b', { 'data-testid': 'engine-active-tasks' }, String(health.active_tasks ?? '—'))),
          h('div', { class: 'settings-field' }, h('span', {}, 'إصدار المحرك'), h('b', { dir: 'ltr', 'data-testid': 'engine-version' }, health.version || '—')),
          h('div', { class: 'settings-field' }, h('span', {}, 'مساحة العمل'), h('b', { class: 'engine-workspace', 'data-testid': 'engine-workspace' }, s.workspace ? 'جاهزة' : 'غير محددة'))),
        h('button', { class: 'ghost settings-refresh', 'data-testid': 'settings-resync', onclick: () => actions.resync() }, icon(ICONS.refresh), ' تحديث الحالة'),
        h('details', { class: 'engine-page-metrics', 'data-testid': 'page-fetch-metrics' },
          h('summary', {}, 'قياسات جلب الصفحات'),
          h('div', { class: 'settings-grid' },
            h('div', { class: 'settings-field' }, h('span', {}, 'نجح الجلب'), h('b', { 'data-testid': 'metric-page-ok' }, String(metrics.page_fetch_ok ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'فشل الجلب'), h('b', { 'data-testid': 'metric-page-fail' }, String(metrics.page_fetch_fail ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'إصابات الذاكرة المؤقتة'), h('b', { 'data-testid': 'metric-page-cache-hit' }, String(metrics.page_cache_hit ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'صفحات التحدي'), h('b', { 'data-testid': 'metric-page-challenge' }, String(metrics.page_challenge ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'تحويلات'), h('b', { 'data-testid': 'metric-page-redirect' }, String(metrics.page_redirect ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'أخطاء HTTP'), h('b', { 'data-testid': 'metric-page-http-error' }, String(metrics.page_http_error ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'انتهاء مهلة'), h('b', { 'data-testid': 'metric-page-timeout' }, String(metrics.page_timeout ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'نص قصير'), h('b', { 'data-testid': 'metric-page-short' }, String(metrics.page_short ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'محاولات Selenium'), h('b', { 'data-testid': 'metric-page-browser-attempt' }, String(metrics.page_browser_attempt ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'نجاح Selenium'), h('b', { 'data-testid': 'metric-page-browser-ok' }, String(metrics.page_browser_ok ?? 0))),
            h('div', { class: 'settings-field' }, h('span', {}, 'فشل Selenium'), h('b', { 'data-testid': 'metric-page-browser-fail' }, String(metrics.page_browser_fail ?? 0)))))) ,
      h('section', { class: 'settings-section search-engine-section', 'data-testid': 'search-engine-section' },
        h('div', { class: 'settings-section-head' }, h('h4', {}, 'محرك البحث'), h('p', { class: 'muted small' }, 'اختر المحرك الذي يناسب لغتك واحتياجك. لا يبدّل NexusAI المحرك بصمت عند الفشل.')),
        searchCards,
        h('p', { class: 'note' }, 'يتولى NexusAI تشغيل المحرك المحلي المختار من جلسة Termux واحدة.')),
      h('section', { class: 'settings-section' },
        h('div', { class: 'settings-section-head' }, h('h4', {}, 'المظهر وطريقة الإرسال'), h('p', { class: 'muted small' }, 'تُحفظ هذه التفضيلات على هذا المتصفح.')),
        h('div', { class: 'settings-grid' },
          h('label', { class: 'settings-field' }, h('span', {}, 'المظهر'), h('select', { class: 'select', 'data-testid': 'theme-select', onchange: (e) => actions.setPreference('theme', e.target.value) },
            h('option', { value: 'dark', selected: prefs.theme !== 'light' }, 'داكن فحمي'), h('option', { value: 'light', selected: prefs.theme === 'light' }, 'فاتح'))),
          toggle('إرسال بـ Enter', 'أوقفه إذا كنت تفضّل سطراً جديداً عند الضغط على Enter.', prefs.enterToSend, (v) => actions.setPreference('enterToSend', v), 'enter-send-toggle'),
          toggle('تذكّر النماذج المختارة', 'يحفظ اختيارك في هذا المتصفح بين مرات التشغيل.', prefs.rememberModels, (v) => actions.setPreference('rememberModels', v), 'remember-models-toggle'))),
      h('section', { class: 'settings-section' },
        h('div', { class: 'settings-section-head' }, h('h4', {}, 'افتراضيات التعاون'), h('p', { class: 'muted small' }, 'تُطبّق على المهام الجديدة ويمكن تغييرها من نافذة اختيار النماذج.')),
        h('div', { class: 'settings-grid' },
          h('label', { class: 'settings-field' }, h('span', {}, 'نوع المهمة'), h('select', { class: 'select', 'data-testid': 'default-mode', onchange: (e) => actions.setOpt({ mode: e.target.value, tools: e.target.value === 'coding' ? true : opts.tools }) },
            h('option', { value: 'auto', selected: opts.mode === 'auto' }, 'تلقائي'), h('option', { value: 'coding', selected: opts.mode === 'coding' }, 'برمجة'))),
          h('label', { class: 'settings-field' }, h('span', {}, 'البحث على الإنترنت'), h('select', { class: 'select', 'data-testid': 'default-research', onchange: (e) => actions.setOpt({ research: e.target.value }) },
            h('option', { value: 'auto', selected: opts.research === 'auto' }, 'حسب الحاجة'), h('option', { value: 'on', selected: opts.research === 'on' }, 'دائماً'), h('option', { value: 'off', selected: opts.research === 'off' }, 'إيقاف'))),
          toggle('فحص وضوح الطلب', 'يسأل قبل بدء مهمة جماعية إذا كان الطلب غامضاً.', opts.preflight, (v) => actions.setOpt({ preflight: v }), 'default-preflight'),
          toggle('التحويل التلقائي عند الفشل', 'يجرّب نموذجاً آخر عند فشل النموذج المختار.', opts.fallback, (v) => actions.setOpt({ fallback: v }), 'default-fallback'),
          h('label', { class: 'settings-field' }, h('span', {}, 'التوقف الناعم بعد جولات'), h('input', { class: 'num', type: 'number', min: '1', max: '50', value: String(opts.soft), 'data-testid': 'default-soft-rounds', onchange: (e) => actions.setOpt({ soft: Math.max(1, Math.min(50, Number(e.target.value) || 3)) }) })),
          h('label', { class: 'settings-field' }, h('span', {}, 'الحد الصارم للجولات (0 = بلا حد)'), h('input', { class: 'num', type: 'number', min: '0', max: '50', value: String(opts.hard || 0), 'data-testid': 'default-hard-rounds', onchange: (e) => actions.setOpt({ hard: Math.max(0, Math.min(50, Number(e.target.value) || 0)) }) }))),
        h('p', { class: 'note' }, 'تفعيل أدوات الملفات داخل اختيار النماذج يتيح القراءة والكتابة ضمن البيئة المحددة.')),
      h('section', { class: 'settings-section approval-policy-section', 'data-testid': 'approval-policy' },
        h('div', { class: 'settings-section-head' }, h('h4', {}, 'الموافقات على الملفات'), h('p', { class: 'muted small' }, 'القراءة والإنشاء والنقل والبحث والتنفيذ والإرسال تعمل بلا موافقة. اختر سياسة التعديل والحذف فقط.')),
        h('div', { class: 'settings-grid' },
          h('label', { class: 'settings-field' }, h('span', {}, 'تعديل ملف موجود'), h('select', { class: 'select', 'data-testid': 'approval-edit', onchange: (e) => actions.setApprovalLevel('edit', e.target.value) },
            h('option', { value: 'allow', selected: (s.approvalPolicy?.edit || 'ask') === 'allow' }, 'السماح دائماً'), h('option', { value: 'ask', selected: (s.approvalPolicy?.edit || 'ask') === 'ask' }, 'طلب موافقة'), h('option', { value: 'deny', selected: (s.approvalPolicy?.edit || 'ask') === 'deny' }, 'عدم السماح'))),
          h('label', { class: 'settings-field' }, h('span', {}, 'حذف ملف'), h('select', { class: 'select', 'data-testid': 'approval-delete', onchange: (e) => actions.setApprovalLevel('delete', e.target.value) },
            h('option', { value: 'allow', selected: (s.approvalPolicy?.delete || 'ask') === 'allow' }, 'السماح دائماً'), h('option', { value: 'ask', selected: (s.approvalPolicy?.delete || 'ask') === 'ask' }, 'طلب موافقة'), h('option', { value: 'deny', selected: (s.approvalPolicy?.delete || 'ask') === 'deny' }, 'عدم السماح')))),
        h('p', { class: 'note approval-policy-warning' }, 'تُطبّق الخيارات على أدوات الملفات المنظمة. أوامر Bash الحرة لا يمكن تصنيف آثارها بدقة؛ مع تفعيل Bash قد يعدّل أو يحذف ملفات دون نافذة موافقة.')),
      h('section', { class: 'settings-section provider-settings-shortcut' },
        h('div', { class: 'settings-section-head' }, h('h4', {}, 'إدارة المزوّدين'), h('p', { class: 'muted small' }, 'تُحفظ مفاتيح API محلياً بصلاحيات مقيّدة ولا تُعرض مرة ثانية.')),
        providerLink));
  }

  function renderModelItem(s, p, m) {
    const ref = `${p.name}/${m.model}`;
    const testResult = local.tests[ref];
    const expandedActions = local.actionRef === ref;
    const stopOnControl = (e) => { e.stopPropagation(); };
    const testAction = h('button', { class: 'model-action-item', type: 'button', role: 'menuitem', 'data-testid': 'model-test', disabled: !!local.busy['t:' + ref], onclick: () => { local.actionRef = null; rowBusy('t:' + ref, async () => { local.tests[ref] = await actions.testModel(p.name, m.model); }); } }, icon(ICONS.play), 'اختبار النموذج');
    const deleteAction = h('button', { class: 'model-action-item danger', type: 'button', role: 'menuitem', 'data-testid': 'model-delete', onclick: () => { local.actionRef = null; actions.deleteModel(p.name, m.model); } }, icon(ICONS.trash), 'حذف النموذج');
    const actionMenu = h('div', { class: 'model-action-popover', role: 'menu', 'aria-label': `إجراءات ${m.display || m.model}`, 'data-testid': 'model-actions', hidden: !expandedActions }, testAction, deleteAction);
    const enabled = h('button', { class: 'switch' + (m.enabled ? ' on' : ''), type: 'button', role: 'switch', 'aria-checked': String(m.enabled), 'aria-label': m.enabled ? 'تعطيل النموذج' : 'تفعيل النموذج', onclick: (e) => { stopOnControl(e); actions.updateModel(p.name, m.model, !m.enabled); }, onpointerdown: stopOnControl, onpointerup: stopOnControl }, h('i'));
    const info = h('div', { class: 'provider-model-chip-info' },
      logoBadge(s, p.name, 'sm'),
      h('span', { class: 'model-name' }, h('b', {}, m.display || m.model), h('small', { dir: 'ltr' }, m.model)),
      priceChip(m));
    const chip = h('article', {
      class: 'provider-model-chip' + (expandedActions ? ' actions-open' : ''),
      'data-testid': 'model-item', 'data-model': m.model, 'data-provider': p.name,
      tabindex: '0', 'aria-label': `${m.display || m.model} — اضغط مطولاً لإظهار الإجراءات`,
      onpointerdown: (e) => { if ((e.button != null && e.button !== 0) || e.target.closest('button')) return; clearPress(); longPressTimer = setTimeout(() => { longPressTimer = null; revealModelActions(ref); }, 520); },
      onpointerup: clearPress, onpointercancel: clearPress, onpointerleave: clearPress,
      oncontextmenu: (e) => { if (e.target.closest('button')) return; e.preventDefault(); revealModelActions(ref); },
      onkeydown: (e) => { if (e.key === 'ContextMenu' || (e.shiftKey && e.key === 'F10')) { e.preventDefault(); revealModelActions(ref); } },
    }, info, h('div', { class: 'provider-model-chip-actions' }, enabled), actionMenu,
    testResult ? h('p', { class: 'test-res ' + (testResult.ok ? 'ok' : 'bad'), 'data-testid': 'test-result' }, testResult.ok ? `يعمل — ${testResult.latency_ms}ms` : `فشل: ${testResult.error}`) : null);
    return chip;
  }

  function renderProviderPage(s) {
    body.append(h('p', { class: 'provider-page-note' }, 'افتح بطاقة المزوّد لإدارة مفتاحه ونماذجه. اضغط مطولاً على كبسولة نموذج لإظهار الاختبار والحذف.'));
    const list = h('div', { class: 'provider-manage-list' });
    (s.providers || []).forEach((p, index) => {
      const expanded = local.expanded[p.name] ?? (index === 0);
      const keySource = { env: 'من متغير بيئة', file: 'محفوظ محلياً', none: 'غير موجود' }[p.key_source] || 'غير موجود';
      const card = h('section', { class: 'pcard provider-manage-card' + (expanded ? ' expanded' : ''), 'data-testid': 'provider-card', 'data-provider': p.name, id: 'prov-' + p.name });
      const trigger = h('button', { class: 'provider-advanced-trigger' + (expanded ? ' on' : ''), type: 'button', 'data-testid': 'provider-expand', 'aria-expanded': String(expanded), onclick: () => { local.expanded[p.name] = !expanded; local.actionRef = null; rerender(); } },
        h('span', {}, 'الوضع المتقدم'), h('small', {}, String(p.models.length)), icon(ICONS.chevron));
      const providerIdentity = h('div', { class: 'provider-manage-identity' }, logoBadge(s, p.name, 'lg'),
        h('div', { class: 'provider-manage-copy' }, h('b', {}, p.label || p.name), h('span', { class: 'tag ' + (p.key_present ? 'ok' : 'warn'), 'data-testid': 'key-status' }, p.key_present ? `المفتاح: ${keySource}` : 'بدون مفتاح')));
      card.append(h('header', { class: 'provider-manage-head' }, providerIdentity, trigger));
      if (expanded) {
        const content = h('div', { class: 'provider-manage-body' });
        if (p.base_url) content.append(h('small', { class: 'provider-base-url', dir: 'ltr' }, p.base_url));
        if (p.note) content.append(h('p', { class: 'muted small note-line' }, p.note));
        if (p.key_source !== 'env') content.append(h('form', { class: 'inline-form', onsubmit: (e) => { e.preventDefault(); const v = (drafts.key[p.name] || '').trim(); if (!v) return;
          rowBusy('key:' + p.name, async () => { if (await actions.saveKey(p.name, v)) drafts.key[p.name] = ''; }); } },
          h('input', { class: 'input', type: 'password', name: 'key', autocomplete: 'off', spellcheck: 'false', dir: 'ltr', placeholder: p.key_present ? 'استبدال المفتاح' : 'الصق مفتاح API هنا', value: drafts.key[p.name] || '', 'data-testid': 'key-input', oninput: (e) => { drafts.key[p.name] = e.target.value; } }),
          h('button', { class: 'primary', type: 'submit', 'data-testid': 'key-save', disabled: !!local.busy['key:' + p.name] }, 'حفظ'),
          p.key_source === 'file' ? h('button', { class: 'ghost danger', type: 'button', 'data-testid': 'key-delete', onclick: () => rowBusy('kd:' + p.name, () => actions.deleteKey(p.name)) }, 'حذف المفتاح') : null));
        else content.append(h('p', { class: 'muted small provider-env-note' }, 'هذا المفتاح معرّف بمتغير بيئة. لتغييره عدّل المتغير وأعد تشغيل المحرك.'));
        content.append(h('h4', { class: 'provider-models-heading' }, 'النماذج'));
        if (!p.models.length) content.append(h('p', { class: 'muted small' }, 'لا توجد نماذج. اكتشفها من المزوّد أو أضفها يدوياً.'));
        const modelChips = h('div', { class: 'provider-model-chips', 'data-testid': 'provider-model-chips' });
        p.models.forEach((m) => modelChips.append(renderModelItem(s, p, m)));
        content.append(modelChips);
        const found = (local.found[p.name] || []).filter((f) => !p.models.some((m) => m.model === f.model));
        content.append(h('div', { class: 'row-btns provider-discover-row' }, h('button', { class: 'ghost', 'data-testid': 'discover', disabled: !!local.busy['d:' + p.name] || !p.key_present, onclick: () => rowBusy('d:' + p.name, async () => { local.found[p.name] = (await actions.discoverModels(p.name)) || []; }) }, icon(ICONS.refresh), ' تحديث النماذج المتاحة')));
        if (local.found[p.name]) content.append(found.length ? h('div', { class: 'found' }, found.map((f) => h('button', { class: 'chip add', 'data-testid': 'found-model', onclick: () => actions.addModel(p.name, f.model, f.display) }, '+ ', f.display || f.model))) : h('p', { class: 'muted small' }, 'لا توجد نماذج جديدة لإضافتها.'));
        content.append(h('form', { class: 'inline-form provider-add-model-form', onsubmit: (e) => { e.preventDefault(); const v = (drafts.model[p.name] || '').trim(); if (v) { actions.addModel(p.name, v, (drafts.display[p.name] || '').trim() || v); drafts.model[p.name] = ''; drafts.display[p.name] = ''; } } },
          h('input', { class: 'input', dir: 'ltr', placeholder: 'معرّف النموذج', value: drafts.model[p.name] || '', 'data-testid': 'add-model-id', oninput: (e) => { drafts.model[p.name] = e.target.value; } }),
          h('input', { class: 'input', dir: 'auto', placeholder: 'الاسم الظاهر (اختياري)', value: drafts.display[p.name] || '', oninput: (e) => { drafts.display[p.name] = e.target.value; } }),
          h('button', { class: 'ghost', type: 'submit', 'data-testid': 'add-model' }, 'إضافة')));
        card.append(content);
      }
      list.append(card);
    });
    body.append(list);
    if (s.ui.settingsFocus) { const el = body.querySelector('#prov-' + s.ui.settingsFocus); if (el) setTimeout(() => el.scrollIntoView({ block: 'start' }), 0); }
  }

  function render(s) {
    clear(body);
    const providersView = view === 'providers';
    title.textContent = providersView ? 'المزوّدون والمفاتيح والنماذج' : 'الإعدادات';
    description.textContent = providersView ? 'أدر مفاتيح API والنماذج لكل مزوّد.' : 'خصّص طريقة المحادثة والتعاون بين النماذج.';
    providerFooter.hidden = !providersView;
    if (providersView) renderProviderPage(s); else renderGeneralSettings(s);
  }

  root.addEventListener('click', (e) => {
    if (!local.actionRef) return;
    const item = e.target.closest('[data-testid="model-item"]');
    const sameItem = item && `${item.dataset.provider}/${item.dataset.model}` === local.actionRef;
    if (!sameItem) { local.actionRef = null; setTimeout(rerender, 0); }
  });

  return (s) => {
    root.classList.toggle('open', s.ui.settings);
    if (!s.ui.settings) { lastOpen = false; view = 'settings'; local.actionRef = null; clearPress(); return; }
    lastState = s;
    if (lastOpen && lastProv === s.providers && lastPrefs === s.prefs && lastOpts === s.opts && lastHealth === s.health && lastConn === s.conn && lastWorkspace === s.workspace && lastApproval === s.approvalPolicy && lastSearchEngine === s.searchEngine && lastView === view) return;
    lastOpen = true; lastProv = s.providers; lastPrefs = s.prefs; lastOpts = s.opts; lastHealth = s.health; lastConn = s.conn; lastWorkspace = s.workspace; lastApproval = s.approvalPolicy; lastSearchEngine = s.searchEngine; lastView = view;
    render(s);
  };
}
