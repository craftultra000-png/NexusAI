export class ApiError extends Error { constructor(status, code, message) { super(message); this.status = status; this.code = code; } }
let onUnauthorized = () => {};
export function setUnauthorizedHandler(f) { onUnauthorized = f; }
export async function api(method, path, body) {
  const res = await fetch(path, { method, credentials: 'same-origin', headers: body !== undefined ? { 'Content-Type': 'application/json' } : {}, body: body !== undefined ? JSON.stringify(body) : undefined });
  let data = null; try { data = await res.json(); } catch { /* non-JSON body */ }
  if (res.status === 401) onUnauthorized();
  if (!res.ok) { const e = data && data.error ? data.error : {}; throw new ApiError(res.status, e.code || 'error', e.message || `HTTP ${res.status}`); }
  return data;
}
export const get = (p) => api('GET', p);
export const post = (p, b = {}) => api('POST', p, b);
export const put = (p, b = {}) => api('PUT', p, b);
export const del = (p) => api('DELETE', p);
export const patch = (p, b = {}) => api('PATCH', p, b);
