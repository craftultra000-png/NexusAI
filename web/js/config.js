export const CONFIG = { protocol: 1, taskRefreshMs: 350, wsPingMs: 25000, wsMaxBackoffMs: 15000 };
export const STORAGE = { selection: 'aip.selection.v1', options: 'aip.options.v1', conversation: 'aip.conversation.v1', preferences: 'aip.preferences.v1', pinnedConversations: 'aip.pinned-conversations.v1', accessDefaults: 'aip.access-defaults.v2' };
export function readLocal(key, fallback) { try { const v = localStorage.getItem(key); return v ? JSON.parse(v) : fallback; } catch { return fallback; } }
export function writeLocal(key, value) { try { localStorage.setItem(key, JSON.stringify(value)); } catch { /* storage can be unavailable; it is only a convenience */ } }
