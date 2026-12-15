import { h, icon } from '../utils/dom.js';
import { ICONS } from '../utils/icons.js';
import { renderMarkdown } from '../utils/markdown.js';
import { STAGE_LABEL, STATUS_LABEL, OP_LABEL, stripFooter, fmtNum, shortModel } from '../utils/format.js';
import { displayName } from '../state/selectors.js';
import { logoBadge, providerName } from './provider_badge.js';

const ACTIVE = ['queued', 'running', 'waiting_for_approval', 'waiting_for_user'];
const TERMINAL = ['completed', 'failed', 'cancelled', 'interrupted'];
const TYPE_LABEL = { chat: 'دردشة', collaborative: 'مهمة جماعية', coding_split: 'برمجة جماعية' };
const TOOL_LABEL = { list_directory: 'عرض مجلد', read_file: 'قراءة ملف', search_files: 'البحث داخل الملفات', write_file: 'كتابة ملف', replace_in_file: 'تعديل ملف', move_file: 'نقل ملف', delete_file: 'حذف ملف', run_process: 'تشغيل أمر', run_test: 'تشغيل اختبار', build_project: 'بناء المشروع', process_data: 'معالجة بيانات', web_search: 'بحث على الإنترنت', fetch_url: 'فتح صفحة ويب', send_file: 'إرسال ملف' };
const EVENT_STATUS = { running: 'قيد التنفيذ', completed: 'اكتمل', failed: 'فشل', cancelled: 'أُلغيت', interrupted: 'توقفت', denied: 'رُفض', rejected: 'مرفوض', waiting_for_approval: 'بانتظار الموافقة', pending: 'بالانتظار' };
const md = (text, sources) => h('div', { class: 'md', dir: 'auto', html: renderMarkdown(text, sources) });
const pill = (text, cls) => h('span', { class: 'pill ' + (cls || '') }, text);

export function elapsed(start, end) {
  const from = Number(start) || 0, to = Number(end) || 0;
  if (!from || !to) return '';
  const sec = Math.max(0, Math.floor((to - from) / 1000)), hh = Math.floor(sec / 3600), mm = Math.floor((sec % 3600) / 60), ss = sec % 60;
  return hh ? `${String(hh).padStart(2, '0')}:${String(mm).padStart(2, '0')}:${String(ss).padStart(2, '0')}` : `${String(mm).padStart(2, '0')}:${String(ss).padStart(2, '0')}`;
}
export function activityStatus(task, runs, calls, s) {
  const waiting = s.waits && s.waits[task.id];
  if (waiting) return `بانتظار المزوّد: ${displayName(s, waiting.model_ref)}`;
  if (task.status === 'queued') return 'المهمة ضمن قائمة الانتظار';
  if (task.status === 'waiting_for_approval') return 'بانتظار موافقتك قبل متابعة الأداة';
  if (task.status === 'waiting_for_user') return 'بانتظار قرارك لاستكمال النقاش';
  if (task.status === 'failed') return 'تعذّر إكمال التنفيذ';
  if (task.status === 'cancelled') return 'أُلغيت المهمة';
  if (task.status === 'interrupted') return 'توقّف التنفيذ ويمكن استئنافه';
  const call = [...calls].reverse().find((x) => x.status === 'running');
  if (call) return `ينفّذ الآن: ${TOOL_LABEL[call.tool] || call.tool}`;
  const run = [...runs].reverse().find((x) => x.status === 'running');
  if (run) return `${displayName(s, run.model_ref)} · ${STAGE_LABEL[run.stage] || run.stage}`;
  if (task.stage === 'research') return 'يجري البحث وتجهيز المصادر';
  return `${STAGE_LABEL[task.stage] || 'يجري تجهيز المهمة'} · قيد التنفيذ`;
}
function toolGroup(tool) {
  if (['list_directory', 'read_file', 'search_files'].includes(tool)) return 'read';
  if (['write_file', 'replace_in_file', 'move_file', 'delete_file'].includes(tool)) return 'write';
  if (['run_process', 'run_test', 'build_project', 'run_bash'].includes(tool)) return 'commands';
  if (['web_search', 'fetch_url'].includes(tool)) return 'web';
  return 'tools';
}
function activityRows(s, runs, calls, now) {
  const rows = [];
  runs.forEach((run) => rows.push({ kind: 'model', group_key: 'models', status: run.status, at: Number(run.started_at) || 0, start: run.started_at, end: run.status === 'running' ? now : run.finished_at,
    title: displayName(s, run.model_ref), detail: `${STAGE_LABEL[run.stage] || run.stage}${run.round ? ` · الجولة ${run.round}` : ''}` }));
  calls.forEach((call) => rows.push({ kind: 'tool', group_key: toolGroup(call.tool), id: call.id, tool: call.tool, params: call.params, result: call.result, error: call.error,
    status: call.status, at: Number(call.started_at) || 0, start: call.started_at, end: call.status === 'running' ? now : call.finished_at,
    title: TOOL_LABEL[call.tool] || call.tool, detail: call.op_class ? OP_LABEL[call.op_class] || call.op_class : 'إجراء أداة' }));
  return rows.sort((a, b) => a.at - b.at);
}
function stageRunNames(stage) {
  return { independent: ['independent'], discussion: ['discussion'], revision: ['revision'], report: ['synthesis'], answer: ['chat'], planning: ['code_plan'], review: ['code_review'], implementation: ['*code:'] }[stage] || [];
}
function runMatches(run, names) { return names.some((n) => (n.startsWith('*') ? run.stage.startsWith(n.slice(1)) : run.stage === n)); }
function modelState(runs, ref, stage) {
  const names = stageRunNames(stage); if (!names.length) return 'idle';
  const mine = runs.filter((r) => r.model_ref === ref && runMatches(r, names));
  if (!mine.length) return 'idle';
  const last = mine[mine.length - 1];
  return last.status === 'running' ? 'running' : last.status === 'completed' ? 'done' : 'failed';
}
function section(s, actions, key, title, badge, body, defaultOpen = false, className = '') {
  const open = s.ui.open[key] === undefined ? defaultOpen : !!s.ui.open[key];
  return h('details', { class: `sec mini-sec ${className}`.trim(), open, 'data-testid': 'sec-' + key.split(':')[1], ontoggle: (e) => actions.setOpen(key, e.target.open) },
    h('summary', {}, h('span', { class: 'sec-title' }, title), badge ? pill(badge, 'soft') : null, icon(ICONS.chevron, 'chev')),
    h('div', { class: 'sec-body' }, body));
}
function sourceHost(raw) {
  try { return new URL(/^https?:\/\//i.test(raw || '') ? raw : `https://${raw}`).hostname.replace(/^www\./, ''); }
  catch { return ''; }
}
function runCard(s, run, sources, extra) {
  const meta = run.meta || {};
  return h('details', { class: 'run ' + run.status, 'data-testid': 'run-card' },
    h('summary', {}, logoBadge(s, providerName(run.model_ref), 'sm'), h('b', {}, displayName(s, run.model_ref)), extra || null,
      meta.label ? pill(meta.label, 'label') : null, typeof meta.confidence === 'number' ? pill(`ثقة ${Math.round(meta.confidence * 100)}%`, 'soft') : null,
      run.status === 'failed' ? pill('فشل', 'bad') : null, meta.has_citations === false ? pill('بلا مصادر', 'warn') : null),
    run.status === 'failed' ? h('p', { class: 'err' }, run.error || 'فشل الطلب') : md(stripFooter(run.response), sources));
}

function researchSection(s, actions, id, planR, sources) {
  if (!planR || (!planR.needed && !sources.length)) return null;
  const sourceList = sources.length ? h('ol', { class: 'sources compact-sources' }, sources.map((src) => {
    const host = sourceHost(src.url), valid = /^https?:\/\//i.test(src.url || '');
    const link = valid ? h('a', { href: src.url, target: '_blank', rel: 'noopener noreferrer' }, src.title || host || src.url) : h('span', {}, src.title || src.url || 'مصدر');
    return h('li', { 'data-testid': 'source' }, h('span', { class: 'source-mark', 'aria-hidden': 'true' }, (host || '؟').charAt(0).toUpperCase()), link, host ? h('small', { dir: 'ltr' }, host) : null);
  })) : h('p', { class: 'muted small' }, planR.needed ? 'لم تُسجّل روابط للمصادر بعد.' : 'لم يُستخدم البحث على الإنترنت.');
  const body = h('div', {},
    planR.adapter ? h('p', { class: 'detail-note', 'data-testid': 'search-adapter' }, `المحرّك: ${planR.adapter}`) : null,
    planR.queries && planR.queries.length ? h('p', { class: 'detail-note search-queries', dir: 'auto' }, planR.queries.join(' · ')) : null,
    sourceList);
  return section(s, actions, `${id}:research`, 'المصادر', sources.length ? `${sources.length} موقع` : planR.needed ? 'بحث' : 'لم يُستخدم', body);
}
function toolsSection(s, actions, id, calls) {
  if (!calls.length) return null;
  const body = h('ul', { class: 'calls compact-calls' }, calls.map((call) => h('li', { class: 'call ' + call.status, 'data-testid': 'tool-call' },
    h('button', { type: 'button', class: 'tool-call-open', 'data-testid': 'tool-call-open', onclick: () => actions.openToolDetails(id, call) },
      h('span', { class: 'tool-name' }, TOOL_LABEL[call.tool] || call.tool),
      pill(EVENT_STATUS[call.status] || call.status, call.status === 'failed' || call.status === 'denied' || call.status === 'rejected' ? 'bad' : call.status === 'completed' ? 'ok' : 'soft'),
      call.requester ? h('small', { dir: 'ltr' }, shortModel(call.requester)) : null,
      icon(ICONS.chevron, 'tool-chevron')),
    call.error ? h('p', { class: 'err' }, call.error) : null)));
  return section(s, actions, `${id}:tools`, 'الأدوات', String(calls.length), body);
}
const GROUP_LABEL = { models: 'مراجعة النماذج', read: 'قراءة الملفات', write: 'تحديث الملفات', commands: 'الأوامر', web: 'البحث والويب', tools: 'أدوات أخرى' };
function groupSummary(group, rows) {
  const n = rows.length;
  if (group === 'read') return `تمت قراءة ${n} ${n === 1 ? 'ملف' : 'ملفات'}`;
  if (group === 'write') return `تم تحديث ${n} ${n === 1 ? 'ملف' : 'ملفات'}`;
  if (group === 'commands') return `تم تشغيل ${n} ${n === 1 ? 'أمر' : 'أوامر'}`;
  if (group === 'web') return `تم البحث ${n} ${n === 1 ? 'مرة' : 'مرات'}`;
  if (group === 'models') return `${n} ${n === 1 ? 'خطوة' : 'خطوات'} للنماذج`;
  return `تم تنفيذ ${n} ${n === 1 ? 'إجراء' : 'إجراءات'}`;
}
function activityIcon(group) {
  return icon(group === 'commands' ? ICONS.terminal : group === 'web' ? ICONS.globe : group === 'models' ? ICONS.edit : group === 'tools' ? ICONS.clock : ICONS.edit, 'feed-icon');
}
function activityRow(actions, taskId, x) {
  const label = EVENT_STATUS[x.status] || x.status || 'بالانتظار';
  const elapsedText = x.start ? elapsed(x.start, x.end) || '00:00' : '';
  const content = h('span', { class: 'feed-row-content' }, activityIcon(x.group_key),
    h('span', { class: 'feed-row-title', dir: 'auto' }, x.title),
    x.detail ? h('small', { class: 'feed-row-detail' }, x.detail) : null,
    h('span', { class: `feed-row-status ${x.status || ''}` }, label),
    elapsedText ? h('small', { class: 'feed-row-elapsed', dir: 'ltr', 'data-testid': 'activity-elapsed', 'data-start': x.start, 'data-running': String(x.status === 'running') }, elapsedText) : null);
  const button = x.kind === 'tool' && x.id
    ? h('button', { type: 'button', class: `feed-action ${['commands'].includes(x.group_key) ? 'command-action' : ''}`, 'aria-label': `تفاصيل ${x.title}`, onclick: () => actions.openToolDetails(taskId, x) }, content)
    : content;
  return h('li', { class: `activity-item ${x.kind} ${x.status || ''} ${x.group_key}`, 'data-testid': 'activity-item', 'data-kind': x.kind, 'data-status': x.status || '', 'data-group': x.group_key, 'data-call-id': x.id || '' }, button);
}
function activitySection(s, actions, id, rows, defaultOpen = false) {
  if (!rows.length) return null;
  const groups = [];
  rows.forEach((row) => {
    const previous = groups[groups.length - 1];
    if (previous && previous.key === row.group_key) previous.rows.push(row);
    else groups.push({ key: row.group_key, rows: [row] });
  });
  const body = h('ol', { class: 'feed-groups' }, groups.map((group, index) => {
    const key = `${id}:feed:${group.key}:${index}`, open = s.ui.open[key] === undefined
      ? group.rows.some((row) => ['running', 'waiting_for_approval', 'waiting_for_user', 'pending'].includes(row.status))
      : !!s.ui.open[key];
    return h('li', { class: `feed-group-wrap ${group.key}` }, h('details', { class: 'feed-group', open, 'data-testid': 'feed-group', 'data-group': group.key,
      ontoggle: (e) => actions.setOpen(key, e.target.open) },
    h('summary', {}, activityIcon(group.key), h('span', { class: 'feed-group-title' }, groupSummary(group.key, group.rows)),
      h('span', { class: 'feed-group-kind' }, GROUP_LABEL[group.key] || 'النشاط'), icon(ICONS.chevron, 'chev')),
    h('ol', { class: 'activity-list' }, group.rows.map((row) => activityRow(actions, id, row)))));
  }));
  return section(s, actions, `${id}:activity`, 'النشاط', `${rows.length} خطوة`, body, defaultOpen, 'feed-activity');
}
function usageSection(s, actions, id, usage) {
  if (!usage || !usage.runs) return null;
  const tokens = `${fmtNum(usage.prompt_tokens)} إدخال · ${fmtNum(usage.completion_tokens)} إخراج`;
  return section(s, actions, `${id}:usage`, 'استهلاك', tokens, h('div', { class: 'usage-detail-grid', 'data-testid': 'usage' },
    h('span', {}, h('small', {}, 'طلبات'), h('b', {}, fmtNum(usage.runs))),
    h('span', {}, h('small', {}, 'توكن إدخال'), h('b', {}, fmtNum(usage.prompt_tokens))),
    h('span', {}, h('small', {}, 'توكن إخراج'), h('b', {}, fmtNum(usage.completion_tokens))),
    usage.cost_usd > 0 || usage.unpriced_runs === 0 ? h('span', {}, h('small', {}, 'تكلفة تقديرية'), h('b', { dir: 'ltr' }, `≈ $${Number(usage.cost_usd || 0).toFixed(4)}`)) : null,
    usage.unpriced_runs ? h('p', { class: 'detail-note' }, `${usage.unpriced_runs} طلب بلا تسعير`) : null));
}
function deepDetails(s, actions, id, d, sources, runs, rows) {
  const task = d.task || {}, items = [];
  const act = activitySection(s, actions, id, rows, false); if (act) items.push(act);
  const ind = runs.filter((r) => r.stage === 'independent');
  if (ind.length) items.push(section(s, actions, `${id}:independent`, 'التحليلات المستقلة', `${ind.filter((r) => r.status === 'completed').length}/${ind.length}`, h('div', {}, ind.map((r) => runCard(s, r, sources)))));
  const rounds = d.rounds || [];
  if (rounds.length) {
    const roundCards = rounds.map((rd) => {
      const sm = rd.summary || {};
      const rr = runs.filter((r) => r.stage === 'discussion' && r.round === rd.round_no);
      const status = rd.status === 'completed'
        ? pill(`${sm.converged || 0}/${sm.of || rr.length} متفقة`, sm.converged && sm.converged >= (sm.of || 0) ? 'ok' : 'soft')
        : pill('جارية', 'soft');
      const header = h('div', { class: 'round-head' }, h('b', {}, `الجولة ${rd.round_no}`), status,
        sm.stagnant ? pill('النقاش يكرر نفسه', 'warn') : null);
      return h('div', { class: 'round', 'data-testid': 'round' }, header, ...rr.map((r) => runCard(s, r, sources)));
    });
    items.push(section(s, actions, `${id}:discussion`, 'النقاش', `${rounds.length} جولة`, h('div', {}, roundCards)));
  }
  const rev = d.revisions || [];
  if (rev.length) {
    const columns = ['النموذج', 'قبل', 'بعد', 'تغيّر؟', 'الثقة'];
    const tableRows = rev.map((r) => h('tr', { 'data-testid': 'rev-row' },
      h('td', {}, displayName(s, r.model_ref)), h('td', {}, r.initial_label || '—'), h('td', {}, r.revised_label || '—'),
      h('td', {}, r.changed ? 'نعم' : 'لا'), h('td', {}, r.confidence >= 0 ? `${Math.round(r.confidence * 100)}%` : '—')));
    const table = h('div', { class: 'table-wrap' }, h('table', {},
      h('thead', {}, h('tr', {}, columns.map((t) => h('th', {}, t)))), h('tbody', {}, tableRows)));
    const notes = rev.map((r) => h('div', { class: 'rev-note' }, h('b', {}, displayName(s, r.model_ref)),
      r.reason ? h('p', {}, r.reason) : null,
      (r.remaining_objections || []).length ? h('ul', { class: 'obj' }, r.remaining_objections.map((o) => h('li', {}, o))) : null));
    const revisionBody = h('div', {}, table, ...notes);
    items.push(section(s, actions, `${id}:revision`, 'المواقف النهائية', `${rev.filter((r) => r.changed).length} تغيّر`, revisionBody));
  }
  const cmp = d.comparison;
  if (cmp && cmp.model_count > 0) {
    const verdictLabel = cmp.has_outcome ? ({ improved: 'تحسّنت', worse: 'ساءت', unchanged: 'لم تتغير' }[cmp.verdict]) : 'سجّل النتيجة';
    const summary = h('p', {}, 'أغلبية قبل النقاش: ', h('b', {}, cmp.majority_before || '—'), ' · بعده: ',
      h('b', {}, cmp.majority_after || '—'), ` · غيّر موقفه ${cmp.changed_count} من ${cmp.model_count}`);
    const outcome = cmp.has_outcome
      ? h('p', { 'data-testid': 'verdict' }, `النتيجة الفعلية: ${cmp.outcome} — الإجابات الصحيحة قبل: ${cmp.correct_before}، بعد: ${cmp.correct_after}`)
      : null;
    const form = h('form', { class: 'inline-form', onsubmit: (e) => {
      e.preventDefault(); const v = e.target.elements.label.value.trim(); if (v) actions.recordOutcome(id, v);
    } }, h('input', { name: 'label', class: 'input', placeholder: 'النتيجة الفعلية (مثل: up أو down)', dir: 'auto', 'data-testid': 'outcome-input' }),
    h('button', { class: 'ghost', type: 'submit', 'data-testid': 'outcome-save' }, 'سجّل'));
    items.push(section(s, actions, `${id}:compare`, 'قبل النقاش وبعده', verdictLabel,
      h('div', { 'data-testid': 'comparison' }, summary, outcome, form)));
  }
  const plan = task.plan && task.plan.subtasks;
  if (plan && plan.length) {
    const planItems = plan.map((p) => h('li', {}, h('b', {}, p.id), ' — ', p.title, ' ', h('small', {}, `(${p.assignee})`)));
    items.push(section(s, actions, `${id}:plan`, 'خطة البرمجة', `${plan.length} مهمة`, h('ul', { class: 'compact-plan' }, planItems)));
  }
  return items;
}

export function renderTaskDetails(s, taskId, actions, options = {}) {
  const d = s.tasks && s.tasks[taskId];
  if (!d) return null;
  const task = d.task || {}, active = ACTIVE.includes(task.status), sources = d.sources || [], runs = d.runs || [], calls = d.tool_calls || [];
  const rows = activityRows(s, runs, calls, Number(s.clockNow) || Date.now());
  const content = [];
  const research = researchSection(s, actions, taskId, task.plan && task.plan.research, sources); if (research) content.push(research);
  const tools = toolsSection(s, actions, taskId, calls); if (tools) content.push(tools);
  if (options.live) {
    const activity = activitySection(s, actions, taskId, rows, true); if (activity) content.push(activity);
  } else {
    const deep = deepDetails(s, actions, taskId, d, sources, runs, rows);
    if (deep.length) {
      const key = `${taskId}:deep`, open = s.ui.open[key] === undefined ? false : !!s.ui.open[key];
      content.push(h('details', { class: 'sec mini-sec task-extra', open, 'data-testid': 'task-extra', ontoggle: (e) => actions.setOpen(key, e.target.open) },
        h('summary', {}, h('span', { class: 'sec-title' }, 'سجل المهمة'), pill(`${deep.length} أقسام`, 'soft'), icon(ICONS.chevron, 'chev')),
        h('div', { class: 'sec-body task-extra-body' }, deep)));
    }
  }
  if (!active && !options.live) { const usage = usageSection(s, actions, taskId, d.usage); if (usage) content.push(usage); }
  if (!content.length) return null;
  return h('div', { class: 'message-task-details' + (options.live ? ' live-task-details' : ''), 'data-testid': options.live ? 'live-details' : 'task-details', 'data-task': taskId }, content);
}

export function renderTaskCard(s, summary, actions) {
  const d = s.tasks && s.tasks[summary.id], task = d ? d.task : summary, status = task.status;
  if (status === 'completed') return null;
  const active = ACTIVE.includes(status), runs = d ? d.runs || [] : [], calls = d ? d.tool_calls || [] : [];
  const started = Number(task.started_at) || Number(task.created_at) || 0, now = Number(s.clockNow) || Date.now();
  const node = h('article', { class: `task-inline st-${status}`, 'data-testid': 'task-card', 'data-status': status, 'data-task': summary.id, 'aria-label': `${TYPE_LABEL[task.type] || task.type}: ${STATUS_LABEL[status] || status}` });
  node.append(h('div', { class: 'task-inline-main', 'data-testid': 'live-activity' },
    h('span', { class: `live-dot ${active ? 'on' : status}`, 'aria-hidden': 'true' }),
    h('span', { class: 'task-inline-copy', role: 'status', 'aria-live': 'polite', 'data-testid': 'live-status' }, activityStatus(task, runs, calls, s)),
    active ? h('small', { class: 'task-inline-time', dir: 'ltr', 'data-testid': 'activity-elapsed', 'data-start': started, 'data-running': 'true' }, elapsed(started, now) || '00:00') : null));
  if (status === 'waiting_for_user') node.append(h('div', { class: 'task-inline-prompt banner info', 'data-testid': 'banner-limit' },
    h('span', {}, `وصل النقاش إلى الجولة ${(d && d.rounds && d.rounds.length ? d.rounds[d.rounds.length - 1].round_no : '')} وما زالت النماذج مختلفة.`),
    h('div', { class: 'row-btns' }, h('button', { class: 'primary', 'data-testid': 'btn-continue', onclick: () => actions.decideTask(summary.id, 'continue') }, 'تابع'), h('button', { class: 'ghost', 'data-testid': 'btn-finish', onclick: () => actions.decideTask(summary.id, 'finish') }, 'أنهِ'))));
  if (status === 'waiting_for_approval') node.append(h('div', { class: 'task-inline-prompt banner warn' }, h('span', {}, 'المهمة بانتظار موافقتك على أداة.'), h('button', { class: 'ghost', onclick: () => actions.showApprovals() }, 'راجع الطلب')));
  if ((status === 'failed' || status === 'interrupted') && task.error) node.append(h('div', { class: 'task-inline-prompt banner bad', 'data-testid': 'banner-error' }, h('span', {}, task.error),
    status === 'interrupted' || status === 'failed' ? h('button', { class: 'ghost', 'data-testid': 'btn-resume', onclick: () => actions.resumeTask(summary.id) }, 'استئناف') : null));
  if (status === 'cancelled') node.append(h('small', { class: 'task-inline-terminal' }, 'تم إيقاف المهمة.'));
  if (d && active) { const details = renderTaskDetails(s, summary.id, actions, { live: true }); if (details) node.append(details); }
  return node;
}
