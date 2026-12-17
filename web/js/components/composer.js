import { h, icon, clear } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { displayName } from '../state/selectors.js';
import { logoBadge, providerName } from './provider_badge.js';
import { toast } from './toasts.js';
import { activityStatus, elapsed } from './task_card.js';

export function mountComposer(root, store, actions) {
  const chips = h('div', { class: 'chips', 'data-testid': 'selected-chips' });
  const input = h('textarea', { class: 'composer-input', rows: '1', dir: 'auto', placeholder: 'اكتب رسالتك هنا ...', enterkeyhint: 'send', 'aria-label': 'رسالتك', 'data-testid': 'composer-input' });
  const badge = h('span', { class: 'badge', hidden: true, 'data-testid': 'models-badge' });
  const modelLabel = h('span', { class: 'models-label', 'aria-hidden': 'true' }, 'النماذج');
  const modelsBtn = h('button', { type: 'button', class: 'models-btn', 'aria-label': 'اختيار النماذج', 'data-testid': 'btn-models', onclick: () => actions.toggle('sheet') }, icon(ICONS.integration, 'multiple-icon'), modelLabel, badge);
  const modelCapsule = h('div', { class: 'model-capsule', 'data-testid': 'model-capsule' }, modelsBtn, chips);
  const workingLabel = h('span', { class: 'working-strip-title' }, 'جارٍ التنفيذ');
  const workingStatus = h('span', { class: 'working-strip-preview', 'data-testid': 'working-strip-status' });
  const workingElapsed = h('time', { class: 'working-strip-time', dir: 'ltr', 'data-testid': 'working-strip-elapsed' });
  const workingToggle = h('button', { type: 'button', class: 'working-strip-toggle', 'aria-label': 'فتح تفاصيل التنفيذ', 'aria-expanded': 'false', 'data-testid': 'working-strip-toggle', onclick: () => {
    const s = store.get(), summary = activeComposerTask(s);
    if (!summary) return;
    const key = `${summary.id}:activity`, open = !!s.ui?.open?.[key];
    actions.setOpen(key, !open);
    workingToggle.setAttribute('aria-expanded', String(!open));
  } }, icon(ICONS.chevron, 'chev'));
  const workingBar = h('div', { class: 'working-strip', role: 'status', 'aria-live': 'polite', hidden: true, 'data-testid': 'working-strip' },
    h('span', { class: 'working-strip-dot', 'aria-hidden': 'true' }), workingLabel, workingToggle, workingStatus, workingElapsed);
  const sendBtn = h('button', { type: 'submit', class: 'send-btn', 'aria-label': 'إرسال', 'data-testid': 'btn-send', onclick: (e) => {
    const task = activeComposerTask(store.get());
    if (task) { e.preventDefault(); if (store.get().ui.stopBusyTaskId !== task.id) actions.openStopFlow(task.id); }
  } }, icon(ICONS.send));
  const quickStatus = h('span', { class: 'quick-state' });
  const quickTools = h('button', { class: 'quick-tools-row', type: 'button', role: 'switch', 'aria-checked': 'false', 'data-testid': 'quick-tools', onclick: () => { const enabled = !store.get().opts.tools; actions.setOpt({ tools: enabled, bash: enabled ? store.get().opts.bash : false }); } },
    h('span', { class: 'quick-tools-copy' }, h('b', {}, 'السماح للأدوات'), h('small', {}, 'القراءة والبحث متاحان؛ كل كتابة أو تنفيذ يتطلب موافقتك')), h('span', { class: 'switch' }, h('i')), quickStatus);
  const quickResearch = h('select', { class: 'select', 'data-testid': 'quick-research', onchange: (e) => actions.setOpt({ research: e.target.value }) },
    h('option', { value: 'auto' }, 'حسب الحاجة'), h('option', { value: 'on' }, 'دائماً'), h('option', { value: 'off' }, 'إيقاف'));
  const quickScope = h('select', { class: 'select quick-scope-select', 'data-testid': 'quick-environment', 'aria-label': 'بيئة التنفيذ', onchange: (e) => {
    const isolated = e.target.value === 'workspace';
    actions.setOpt({ environment: e.target.value, bash: isolated ? false : store.get().opts.bash });
    if (isolated) toast('وضع مساحة العمل يقيّد أدوات الملفات ويوقف Bash وأدوات العمليات؛ وهو ليس عزلاً على مستوى نظام التشغيل.', 'warn', 7000);
  } },
    h('option', { value: 'termux' }, 'Termux الفعلي · HOME'), h('option', { value: 'workspace' }, 'العزل · مساحة العمل'));
  const bashStatus = h('span', { class: 'quick-state' });
  const quickBash = h('button', { class: 'quick-tools-row quick-bash-row', type: 'button', role: 'switch', 'aria-checked': 'false', 'data-testid': 'quick-bash', onclick: () => {
    const s = store.get();
    if (s.opts.environment === 'workspace') { toast('Bash الكامل متاح فقط في بيئة Termux الفعلية، وليس في وضع مساحة العمل.', 'warn'); return; }
    const enabled = !s.opts.bash; actions.setOpt({ tools: enabled ? true : s.opts.tools, bash: enabled });
    if (enabled) toast('سيطلب المحرك موافقتك على كل أمر Bash قبل تشغيله.', 'ok');
  } },
    h('span', { class: 'quick-tools-copy' }, h('b', {}, 'Bash كامل'), h('small', {}, 'تشغيل أوامر shell؛ موافقة مطلوبة لكل أمر، ولا يعمل مع العزل')), h('span', { class: 'switch' }, h('i')), bashStatus);
  const isolationNote = h('p', { class: 'quick-security-note', 'data-testid': 'environment-note' });
  const quickPanel = h('section', { class: 'composer-actions-popover', hidden: true, role: 'dialog', 'aria-label': 'خيارات المحادثة', 'data-testid': 'composer-actions' },
    h('header', {}, h('b', {}, 'خيارات المحادثة'), h('button', { type: 'button', class: 'icon-btn sm', 'aria-label': 'إغلاق الخيارات', onclick: () => { quickPanel.hidden = true; quickBtn.setAttribute('aria-expanded', 'false'); } }, icon(ICONS.close))),
    h('label', { class: 'quick-research-row' }, h('span', {}, h('b', {}, 'بيئة التنفيذ'), h('small', {}, 'Termux يستخدم مجلد HOME الفعلي؛ مساحة العمل تقيّد أدوات الملفات')), quickScope),
    isolationNote,
    quickTools,
    quickBash,
    h('label', { class: 'quick-research-row' }, h('span', {}, h('b', {}, 'البحث على الإنترنت'), h('small', {}, 'نفس إعداد البحث الموجود في خيارات المهمة')), quickResearch),
    h('button', { type: 'button', class: 'quick-open-models', onclick: () => { quickPanel.hidden = true; quickBtn.setAttribute('aria-expanded', 'false'); actions.toggle('sheet', true); } }, icon(ICONS.grid), ' إعدادات النماذج والمهمة'));
  const quickBtn = h('button', { type: 'button', class: 'composer-more-btn', 'aria-label': 'خيارات المحادثة', 'data-testid': 'btn-composer-actions', 'aria-expanded': 'false', onclick: () => { quickPanel.hidden = !quickPanel.hidden; quickBtn.setAttribute('aria-expanded', String(!quickPanel.hidden)); } }, icon(ICONS.more));
  const controls = h('div', { class: 'composer-controls' }, sendBtn, quickBtn, modelCapsule);
  const form = h('form', { class: 'composer', autocomplete: 'off' }, input, controls);
  root.append(workingBar, form, quickPanel);
  document.addEventListener('click', (e) => {
    if (!quickPanel.hidden && !quickPanel.contains(e.target) && !quickBtn.contains(e.target)) { quickPanel.hidden = true; quickBtn.setAttribute('aria-expanded', 'false'); }
  });
  document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && !quickPanel.hidden) { quickPanel.hidden = true; quickBtn.setAttribute('aria-expanded', 'false'); } });

  const grow = () => { input.style.height = 'auto'; input.style.height = Math.min(input.scrollHeight, 150) + 'px'; };
  let sending = false;
  async function submit() {
    if (activeComposerTask(store.get())) return;
    const text = input.value.trim(); if (!text || sending) return;
    sending = true; sendBtn.disabled = true;
    try { const ok = await actions.send(text); if (ok) { input.value = ''; grow(); } }
    finally { sending = false; sendBtn.disabled = false; }
  }
  form.addEventListener('submit', (e) => { e.preventDefault(); if (!activeComposerTask(store.get())) submit(); });
  input.addEventListener('input', grow);
  input.addEventListener('keydown', (e) => { if (e.key === 'Enter' && !e.shiftKey && !e.isComposing && store.get().prefs.enterToSend) { e.preventDefault(); submit(); } });
  let previous = null;
  const updateWorkingBar = (s) => {
    const summary = activeComposerTask(s), detail = summary && s.tasks?.[summary.id], task = detail?.task || summary;
    workingBar.hidden = !summary;
    if (!summary) { workingToggle.setAttribute('aria-expanded', 'false'); return; }
    workingToggle.setAttribute('aria-expanded', String(!!s.ui?.open?.[`${summary.id}:activity`]));
    workingStatus.textContent = activityStatus(task, detail?.runs || [], detail?.tool_calls || [], s);
    const start = Number(task.started_at) || Number(task.created_at) || 0;
    workingElapsed.textContent = elapsed(start, Number(s.clockNow) || Date.now()) || '00:00';
  };
  return (s) => {
    const clockOnly = previous && previous.clockNow !== s.clockNow && ['selected', 'providers', 'convTasks', 'tasks', 'currentId', 'opts', 'waits'].every((key) => previous[key] === s[key]);
    if (clockOnly) { updateWorkingBar(s); previous = s; return; }
    badge.hidden = s.selected.length === 0; badge.textContent = String(s.selected.length);
    modelsBtn.setAttribute('aria-label', s.selected.length ? `تغيير النماذج المختارة: ${s.selected.length}` : 'اختيار النماذج');
    const working = s.convTasks.some((t) => t.active || t.status === 'queued' || t.status === 'running');
    const stopTask = activeComposerTask(s);
    sendBtn.type = stopTask ? 'button' : 'submit';
    sendBtn.className = `send-btn${stopTask ? ' stop-send-btn' : ''}`;
    sendBtn.setAttribute('aria-label', stopTask ? 'إيقاف المهمة' : 'إرسال');
    sendBtn.setAttribute('data-testid', stopTask ? 'btn-stop' : 'btn-send');
    sendBtn.disabled = stopTask ? s.ui.stopBusyTaskId === stopTask.id : sending;
    sendBtn.replaceChildren(icon(stopTask ? ICONS.stop : ICONS.send));
    const canUseTools = s.selected.length === 1 || s.opts.mode === 'coding';
    quickTools.hidden = !canUseTools;
    quickTools.setAttribute('aria-checked', String(!!s.opts.tools));
    quickTools.classList.toggle('on', !!s.opts.tools);
    quickTools.querySelector('.switch').classList.toggle('on', !!s.opts.tools);
    quickStatus.textContent = s.opts.tools ? 'مفعّلة' : 'متوقفة';
    quickScope.value = s.opts.environment || 'termux';
    const isolated = quickScope.value === 'workspace';
    quickBash.hidden = !canUseTools;
    quickBash.disabled = isolated;
    quickBash.setAttribute('aria-checked', String(!!s.opts.bash && !isolated));
    quickBash.classList.toggle('on', !!s.opts.bash && !isolated);
    quickBash.querySelector('.switch').classList.toggle('on', !!s.opts.bash && !isolated);
    bashStatus.textContent = isolated ? 'متوقف مع وضع العزل' : s.opts.bash ? 'مفعّل — موافقة لكل أمر' : s.opts.tools ? 'متوقف' : 'يتطلب تفعيل الأدوات';
    isolationNote.textContent = isolated
      ? 'تنبيه: أدوات الملفات محصورة بمساحة العمل، وأدوات العمليات وBash متوقفة. هذا نطاق للأدوات وليس عزلاً على مستوى نظام التشغيل.'
      : 'بيئة Termux الفعلية: مسارات أدوات الملفات تبدأ من HOME. أوامر Bash التي يطلبها النموذج تبقى بانتظار موافقتك.';
    quickResearch.value = s.opts.research;
    clear(chips);
    s.selected.forEach((ref) => chips.append(h('span', { class: 'chip selected-model-chip' + (working ? ' active' : ''), 'data-testid': 'chip' }, logoBadge(s, providerName(ref), 'sm'), h('span', { class: 'selected-name', dir: 'auto' }, displayName(s, ref)), h('button', { type: 'button', class: 'chip-x', 'aria-label': `إزالة ${displayName(s, ref)}`, onclick: () => actions.toggleModel(ref) }, '×'))));
    chips.hidden = s.selected.length === 0;
    updateWorkingBar(s);
    previous = s;
  };
}

const ACTIVE_TASKS = ['queued', 'running', 'waiting_for_approval', 'waiting_for_user'];
function activeComposerTask(s) {
  return [...(s.convTasks || [])].reverse().find((summary) => {
    const task = s.tasks?.[summary.id]?.task || summary;
    return ACTIVE_TASKS.includes(task.status) && Array.isArray(task.config?.models) && task.config.models.length > 0;
  }) || null;
}
