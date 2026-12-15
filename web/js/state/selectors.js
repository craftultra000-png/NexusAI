import { shortModel } from '../utils/format.js';
export function displayName(s, ref) {
  const i = ref.indexOf('/'); const prov = ref.slice(0, i), model = ref.slice(i + 1);
  const p = s.providers.find((x) => x.name === prov); const m = p && p.models.find((x) => x.model === model);
  return (m && m.display) || shortModel(ref);
}
export function keyPresent(s, ref) {
  const prov = ref.slice(0, ref.indexOf('/')); const p = s.providers.find((x) => x.name === prov); return !!(p && p.key_present);
}
export function sourcesOf(s, taskId) { const t = s.tasks[taskId]; return (t && t.sources) || []; }
