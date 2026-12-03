// Shared by all pages: small helpers for the API and the header line.

const $ = (id) => document.getElementById(id);

// GET (no body) or POST JSON. Throws an Error with .status on HTTP errors.
// timeoutMs: give up after this long. Without it, a request to a device that
// lost power or WiFi can hang for minutes.
async function api(path, body, timeoutMs) {
  const opts = body ? { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) } : {};
  if (timeoutMs) opts.signal = AbortSignal.timeout(timeoutMs);
  const r = await fetch(path, opts);
  const j = await r.json().catch(e => { if (e instanceof SyntaxError) return {}; throw e; });  // not JSON, or cut off
  if (!r.ok) { const e = new Error(j.error || r.statusText); e.status = r.status; throw e; }
  return j;
}

function fmtUptime(s) {
  const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  return (d ? d + "d " : "") + h + "h " + m + "m";
}

// Status LED conditions, highest priority first: [name, colour, label].
// The colours match the LED (fancore/health.h), toned for the screen.
const CONDITIONS = [
  ["sensor_fault", "#ef4444", "Temperature sensor fault"],
  ["fan_failure", "#d946ef", "Fan failure: no tach signal while running"],
  ["no_wifi", "#3b82f6", "No WiFi"],
  ["no_time", "#eab308", "No time sync"],
  ["test_mode", "#06b6d4", "Test mode: manual control"],
  ["ok", "#22c55e", "All OK"],
];
const dot = color => `<i class="dot" style="background:${color}"></i>`;

// ---------- charts (SVG) ----------
const NS = "http://www.w3.org/2000/svg";
function el(tag, attrs, parent) {
  const e = document.createElementNS(NS, tag);
  for (const k in attrs) e.setAttribute(k, attrs[k]);
  if (parent) parent.appendChild(e);
  return e;
}

// A round grid step that splits `span` into about `target` parts.
function niceStep(span, target) {
  const raw = span / target, pow = Math.pow(10, Math.floor(Math.log10(raw)));
  for (const m of [1, 2, 2.5, 5, 10]) if (raw <= m * pow) return m * pow;
  return 10 * pow;
}

// "Sat 2026-11-28 09:49 · home (-55 dBm) · up 1h 2m" from a /api/status reply.
function metaText(s) {
  return [s.time || "time not synced", s.ssid ? s.ssid + " (" + s.rssi + " dBm)" : null, "up " + fmtUptime(s.uptime)]
    .filter(Boolean).join(" · ");
}
