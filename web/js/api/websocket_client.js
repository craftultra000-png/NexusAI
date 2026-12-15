import { CONFIG } from '../config.js';
// Live event stream with automatic reconnect. After every (re)connect the app re-syncs from the REST API, so a dropped
// connection (screen off, Chrome suspended, wifi change) never loses state: the engine keeps working regardless.
export function createWsClient({ onEvent, onState, onOpen }) {
  let ws = null, attempt = 0, timer = null, ping = null, closedByUs = false;
  const url = () => `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/ws`;
  function connect() {
    onState('connecting'); ws = new WebSocket(url());
    ws.onopen = () => { attempt = 0; onState('open'); clearInterval(ping); ping = setInterval(() => { try { ws.send('{"type":"ping"}'); } catch { /* reconnect handles it */ } }, CONFIG.wsPingMs); onOpen && onOpen(); };
    ws.onmessage = (m) => { let d; try { d = JSON.parse(m.data); } catch { return; } if (d.type === 'hello' || d.type === 'pong') return; onEvent(d); };
    ws.onclose = () => { clearInterval(ping); onState('closed'); if (!closedByUs) { const wait = Math.min(CONFIG.wsMaxBackoffMs, 800 * 2 ** attempt++); timer = setTimeout(connect, wait); } };
    ws.onerror = () => { try { ws.close(); } catch { /* ignore */ } };
  }
  document.addEventListener('visibilitychange', () => { if (!document.hidden && (!ws || ws.readyState > 1)) { clearTimeout(timer); connect(); } });
  return { start: connect, stop() { closedByUs = true; clearTimeout(timer); ws && ws.close(); } };
}
