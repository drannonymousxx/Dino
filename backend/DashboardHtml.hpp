// DashboardHtml.hpp — Phase 7 self-contained dashboard HTML.
// The page fetches from /api/v1/packets and /health via XHR every 5 seconds.
// All user-supplied text (message_id, device_id) is HTML-escaped before
// insertion so no injected content can run as script.
//
// Embedded as a raw string literal — no file I/O, no external assets.

#ifndef RELAYX_BACKEND_DASHBOARD_HTML_HPP
#define RELAYX_BACKEND_DASHBOARD_HTML_HPP

namespace relayx {
namespace backend {

inline constexpr const char* DASHBOARD_HTML = R"html(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>RelayX — Emergency Mesh Monitor</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link href="https://fonts.googleapis.com/css2?family=Inter:wght@400;500;600;700&family=JetBrains+Mono:wght@400;500&display=swap" rel="stylesheet">
<style>
*,*::before,*::after{box-sizing:border-box;margin:0;padding:0}
:root{
  --bg:#0d1117;--surface:#161b22;--surface2:#21262d;--border:#30363d;
  --text:#e6edf3;--text2:#8b949e;--text3:#6e7681;
  --red:#ff4444;--orange:#f0883e;--blue:#58a6ff;--green:#3fb950;
  --purple:#bc8cff;--yellow:#e3b341;
  --crit-bg:rgba(255,68,68,.12);--high-bg:rgba(240,136,62,.12);
  --normal-bg:rgba(88,166,255,.12);--low-bg:rgba(110,118,129,.15);
  --radius:8px;--radius-sm:4px;
}
body{background:var(--bg);color:var(--text);font-family:'Inter',system-ui,sans-serif;
  font-size:14px;line-height:1.5;min-height:100vh}

/* ─── Header ─────────────────────────────────────────────────── */
.header{background:var(--surface);border-bottom:1px solid var(--border);
  padding:16px 24px;display:flex;align-items:center;gap:12px;
  position:sticky;top:0;z-index:10}
.header-icon{width:32px;height:32px;background:linear-gradient(135deg,#ff4444,#ff8800);
  border-radius:var(--radius-sm);display:flex;align-items:center;justify-content:center;
  font-size:18px;flex-shrink:0}
.header h1{font-size:16px;font-weight:700;letter-spacing:-.3px}
.header-sub{font-size:12px;color:var(--text2);margin-left:auto;display:flex;
  align-items:center;gap:16px}
.health-dot{width:8px;height:8px;border-radius:50%;background:var(--text3);
  transition:background .3s}
.health-dot.ok{background:var(--green);box-shadow:0 0 6px var(--green)}
.health-dot.err{background:var(--red);box-shadow:0 0 6px var(--red)}
.health-label{display:flex;align-items:center;gap:6px;font-size:12px;color:var(--text2)}

/* ─── Main Layout ─────────────────────────────────────────────── */
.main{max-width:1200px;margin:0 auto;padding:24px}

/* ─── Stats Bar ───────────────────────────────────────────────── */
.stats{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:12px;
  margin-bottom:24px}
.stat-card{background:var(--surface);border:1px solid var(--border);
  border-radius:var(--radius);padding:16px;transition:border-color .2s}
.stat-card:hover{border-color:var(--blue)}
.stat-label{font-size:11px;color:var(--text2);text-transform:uppercase;
  letter-spacing:.8px;margin-bottom:6px}
.stat-value{font-size:24px;font-weight:700;color:var(--text);
  font-family:'JetBrains Mono',monospace}
.stat-value.green{color:var(--green)}
.stat-value.red{color:var(--red)}

/* ─── Controls Bar ────────────────────────────────────────────── */
.controls{display:flex;align-items:center;gap:12px;margin-bottom:16px}
.controls-title{font-size:15px;font-weight:600;flex:1}
.refresh-btn{background:var(--surface2);border:1px solid var(--border);
  color:var(--text);border-radius:var(--radius-sm);padding:6px 14px;
  font-size:13px;cursor:pointer;transition:all .15s;font-family:inherit}
.refresh-btn:hover{border-color:var(--blue);color:var(--blue)}
.refresh-btn:active{transform:scale(.97)}
.auto-badge{font-size:11px;color:var(--text2);display:flex;align-items:center;gap:5px}
.pulse{width:6px;height:6px;border-radius:50%;background:var(--green);
  animation:pulse 2s infinite}
@keyframes pulse{0%,100%{opacity:1}50%{opacity:.4}}

/* ─── Table ───────────────────────────────────────────────────── */
.table-wrap{background:var(--surface);border:1px solid var(--border);
  border-radius:var(--radius);overflow:hidden}
table{width:100%;border-collapse:collapse}
thead th{background:var(--surface2);padding:10px 14px;text-align:left;
  font-size:11px;font-weight:600;color:var(--text2);
  text-transform:uppercase;letter-spacing:.6px;white-space:nowrap;
  border-bottom:1px solid var(--border)}
tbody tr{border-bottom:1px solid var(--border);transition:background .1s}
tbody tr:last-child{border-bottom:none}
tbody tr:hover{background:var(--surface2)}
tbody td{padding:10px 14px;vertical-align:middle;max-width:200px}
.mono{font-family:'JetBrains Mono',monospace;font-size:12px}
.truncate{overflow:hidden;text-overflow:ellipsis;white-space:nowrap;
  display:block;max-width:160px}

/* ─── Priority Badges ─────────────────────────────────────────── */
.badge{display:inline-block;padding:2px 8px;border-radius:20px;
  font-size:11px;font-weight:600;letter-spacing:.4px;text-transform:uppercase}
.badge-crit{background:var(--crit-bg);color:var(--red);border:1px solid rgba(255,68,68,.3)}
.badge-high{background:var(--high-bg);color:var(--orange);border:1px solid rgba(240,136,62,.3)}
.badge-normal{background:var(--normal-bg);color:var(--blue);border:1px solid rgba(88,166,255,.3)}
.badge-low{background:var(--low-bg);color:var(--text3);border:1px solid var(--border)}
.badge-delivered{background:rgba(63,185,80,.12);color:var(--green);border:1px solid rgba(63,185,80,.3)}

/* ─── Empty & Error States ────────────────────────────────────── */
.empty-state{text-align:center;padding:60px 24px;color:var(--text2)}
.empty-icon{font-size:40px;margin-bottom:12px;opacity:.5}
.empty-title{font-size:15px;font-weight:600;color:var(--text);margin-bottom:6px}
.empty-sub{font-size:13px;color:var(--text3)}
.error-banner{background:rgba(255,68,68,.1);border:1px solid rgba(255,68,68,.3);
  border-radius:var(--radius);padding:12px 16px;color:var(--red);
  margin-bottom:16px;font-size:13px;display:none}

/* ─── Footer ──────────────────────────────────────────────────── */
.footer{text-align:center;padding:24px;color:var(--text3);font-size:12px}

/* ─── Responsive ──────────────────────────────────────────────── */
@media(max-width:700px){
  .main{padding:16px}
  .stats{grid-template-columns:repeat(2,1fr)}
  .hide-mobile{display:none}
  tbody td{padding:8px 10px}
}
</style>
</head>
<body>
<header class="header">
  <div class="header-icon">📡</div>
  <div>
    <h1>RelayX Emergency Mesh Monitor</h1>
    <div style="font-size:11px;color:var(--text2)">Offline-first mesh packet dashboard — Phase 7</div>
  </div>
  <div class="header-sub">
    <div class="health-label">
      <div class="health-dot" id="health-dot"></div>
      <span id="health-label">Checking…</span>
    </div>
    <div id="last-refresh" style="font-size:11px;color:var(--text3)"></div>
  </div>
</header>

<main class="main">
  <div class="stats" id="stats">
    <div class="stat-card">
      <div class="stat-label">Total Packets</div>
      <div class="stat-value" id="stat-total">—</div>
    </div>
    <div class="stat-card">
      <div class="stat-label">Critical Priority</div>
      <div class="stat-value red" id="stat-crit">—</div>
    </div>
    <div class="stat-card">
      <div class="stat-label">Newest Received</div>
      <div class="stat-value" id="stat-newest" style="font-size:13px;padding-top:4px">—</div>
    </div>
    <div class="stat-card">
      <div class="stat-label">Backend Status</div>
      <div class="stat-value green" id="stat-health">—</div>
    </div>
  </div>

  <div id="error-banner" class="error-banner">⚠ Could not reach backend. Is <code>relayx_backend</code> running?</div>

  <div class="controls">
    <span class="controls-title">Packets</span>
    <span class="auto-badge"><span class="pulse"></span>Auto-refresh 5s</span>
    <button class="refresh-btn" onclick="load()">↻ Refresh</button>
  </div>

  <div class="table-wrap">
    <table>
      <thead>
        <tr>
          <th>Message ID</th>
          <th>Priority</th>
          <th>Type</th>
          <th>Origin Device</th>
          <th>Version</th>
          <th class="hide-mobile">TTL</th>
          <th class="hide-mobile">Hops</th>
          <th>Created</th>
          <th class="hide-mobile">Expires</th>
          <th>Backend Received</th>
          <th>Blob (bytes)</th>
        </tr>
      </thead>
      <tbody id="packet-tbody">
        <tr><td colspan="11">
          <div class="empty-state">
            <div class="empty-icon">📭</div>
            <div class="empty-title">Loading…</div>
          </div>
        </td></tr>
      </tbody>
    </table>
  </div>
</main>

<footer class="footer">
  RelayX v0.1 · Phase 7 Monitoring Dashboard · Data sourced from backend SQLite via <code>/api/v1/packets</code>
</footer>

<script>
// All data from the API is HTML-escaped before insertion.
function esc(s) {
  if (s == null) return '';
  return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;')
    .replace(/"/g,'&quot;').replace(/'/g,'&#39;');
}

function fmtTs(epoch) {
  if (!epoch || epoch === 0) return '—';
  const d = new Date(epoch * 1000);
  return d.toLocaleString(undefined, {dateStyle:'short', timeStyle:'medium'});
}

function fmtRelative(epoch) {
  if (!epoch) return '—';
  const diff = Math.floor(Date.now()/1000) - epoch;
  if (diff < 60) return diff + 's ago';
  if (diff < 3600) return Math.floor(diff/60) + 'm ago';
  if (diff < 86400) return Math.floor(diff/3600) + 'h ago';
  return Math.floor(diff/86400) + 'd ago';
}

function priorityBadge(p) {
  const map = {
    CRITICAL: 'badge-crit', HIGH: 'badge-high',
    NORMAL: 'badge-normal', LOW: 'badge-low'
  };
  const cls = map[p] || 'badge-low';
  return `<span class="badge ${cls}">${esc(p||'?')}</span>`;
}

async function checkHealth() {
  try {
    const r = await fetch('/health', {signal: AbortSignal.timeout(3000)});
    const ok = r.ok;
    document.getElementById('health-dot').className = 'health-dot ' + (ok?'ok':'err');
    document.getElementById('health-label').textContent = ok ? 'Backend Online' : 'Backend Error';
    document.getElementById('stat-health').textContent = ok ? 'Online' : 'Error';
    document.getElementById('stat-health').className = 'stat-value ' + (ok?'green':'red');
    return ok;
  } catch {
    document.getElementById('health-dot').className = 'health-dot err';
    document.getElementById('health-label').textContent = 'Unreachable';
    document.getElementById('stat-health').textContent = 'Down';
    document.getElementById('stat-health').className = 'stat-value red';
    return false;
  }
}

async function load() {
  const ok = await checkHealth();
  const errorBanner = document.getElementById('error-banner');
  if (!ok) { errorBanner.style.display='block'; return; }
  errorBanner.style.display='none';

  let packets;
  try {
    const r = await fetch('/api/v1/packets', {signal: AbortSignal.timeout(5000)});
    if (!r.ok) throw new Error('HTTP '+r.status);
    const data = await r.json();
    packets = data.packets || [];
  } catch(e) {
    document.getElementById('packet-tbody').innerHTML =
      `<tr><td colspan="11"><div class="empty-state"><div class="empty-icon">❌</div>
       <div class="empty-title">Failed to load packets</div>
       <div class="empty-sub">${esc(e.message)}</div></div></td></tr>`;
    return;
  }

  // Update stats
  document.getElementById('stat-total').textContent = packets.length;
  const crits = packets.filter(p => p.priority === 'CRITICAL').length;
  document.getElementById('stat-crit').textContent = crits;
  if (packets.length > 0) {
    const newest = packets.reduce((a,b) => (b.received_at > a.received_at ? b : a));
    document.getElementById('stat-newest').textContent = fmtRelative(newest.received_at);
  } else {
    document.getElementById('stat-newest').textContent = 'None yet';
  }

  // Update last-refresh timestamp
  document.getElementById('last-refresh').textContent =
    'Updated ' + new Date().toLocaleTimeString();

  if (packets.length === 0) {
    document.getElementById('packet-tbody').innerHTML =
      `<tr><td colspan="11"><div class="empty-state">
        <div class="empty-icon">📭</div>
        <div class="empty-title">No packets received yet</div>
        <div class="empty-sub">Run the simulator or submit a packet via the gateway to see data here.</div>
      </div></td></tr>`;
    return;
  }

  // Sort newest received first
  packets.sort((a,b) => (b.received_at||0) - (a.received_at||0));

  const rows = packets.map(p => `
    <tr>
      <td><span class="mono truncate" title="${esc(p.message_id)}">${esc(p.message_id)}</span></td>
      <td>${priorityBadge(p.priority)}</td>
      <td><span class="mono" style="font-size:11px;color:var(--text2)">${esc(p.packet_type||'?')}</span></td>
      <td><span class="mono truncate" title="${esc(p.origin_device_id)}" style="color:var(--blue)">${esc(p.origin_device_id||'—')}</span></td>
      <td><span class="mono" style="font-size:11px">V${esc(String(p.protocol_version||'?'))}</span></td>
      <td class="hide-mobile"><span class="mono">${esc(String(p.ttl ?? '—'))}</span></td>
      <td class="hide-mobile"><span class="mono">${esc(String(p.hop_count ?? '—'))}</span></td>
      <td style="white-space:nowrap;font-size:12px">${esc(fmtTs(p.created_at))}</td>
      <td class="hide-mobile" style="white-space:nowrap;font-size:12px">${esc(fmtTs(p.expires_at))}</td>
      <td style="white-space:nowrap;font-size:12px">${esc(fmtRelative(p.received_at))}</td>
      <td><span class="mono">${esc(String(p.blob_bytes||'—'))}</span></td>
    </tr>`).join('');
  document.getElementById('packet-tbody').innerHTML = rows;
}

load();
setInterval(load, 5000);
</script>
</body>
</html>
)html";

} // namespace backend
} // namespace relayx

#endif // RELAYX_BACKEND_DASHBOARD_HTML_HPP
