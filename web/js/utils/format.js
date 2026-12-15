export const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
export function relTime(ms) {
  if (!ms) return '';
  const d = Date.now() - ms, m = Math.floor(d / 60000);
  if (m < 1) return 'الآن';
  if (m < 60) return `قبل ${m} د`;
  const hrs = Math.floor(m / 60);
  if (hrs < 24) return `قبل ${hrs} س`;
  return new Date(ms).toLocaleDateString('ar', { month: 'short', day: 'numeric' });
}
export const fmtNum = (n) => new Intl.NumberFormat('en').format(Math.round(n || 0));
export const STATUS_LABEL = {
  queued: 'في الانتظار', running: 'قيد التنفيذ', waiting_for_approval: 'بانتظار موافقتك', waiting_for_user: 'بانتظار قرارك',
  completed: 'مكتملة', failed: 'فشلت', cancelled: 'أُلغيت', interrupted: 'متوقفة — يمكن الاستئناف',
};
export const STAGE_LABEL = {
  preflight: 'التحقق من وضوح الطلب', research: 'البحث', independent: 'التحليل المستقل', discussion: 'النقاش', revision: 'المواقف النهائية', report: 'التقرير',
  planning: 'التخطيط', implementation: 'التنفيذ', review: 'المراجعة المتقاطعة', answer: 'الإجابة', starting: 'البدء', resuming: 'الاستئناف', round_limit: 'بانتظار قرارك', done: 'انتهت',
};
export const TYPE_STAGES = {
  collaborative: ['research', 'independent', 'discussion', 'revision', 'report'],
  coding_split: ['planning', 'implementation', 'review', 'report'],
  chat: ['answer'],
};
export const OP_LABEL = { read: 'قراءة', write_new: 'إنشاء ملف', write_overwrite: 'تعديل/استبدال', delete: 'حذف', execute: 'تنفيذ أمر', external_read: 'قراءة من الإنترنت', external_send: 'إرسال إلى خدمة خارجية' };
export const OP_DANGER = { read: 0, write_new: 1, external_read: 1, write_overwrite: 2, execute: 2, delete: 3, external_send: 3 };
/* the engine asks models for a trailing ```json block (machine-readable footer); hide it from the human view */
export function stripFooter(text) {
  return String(text ?? '').replace(/\n?```json\s*\{[\s\S]*\}\s*```\s*$/, '').trim();
}
export function shortModel(ref) { const i = String(ref).indexOf('/'); return i >= 0 ? ref.slice(i + 1) : ref; }
export function tryJson(s, d = null) { try { return JSON.parse(s); } catch { return d; } }
