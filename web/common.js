// Shared by all pages: small helpers for the API and the header line.

const $ = (id) => document.getElementById(id);

// GET (no body) or POST JSON. Throws an Error with .status on HTTP errors.
async function api(path, body) {
  const r = await fetch(path, body ? { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) } : {});
  const j = await r.json().catch(() => ({}));
  if (!r.ok) { const e = new Error(j.error || r.statusText); e.status = r.status; throw e; }
  return j;
}

function fmtUptime(s) {
  const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  return (d ? d + "d " : "") + h + "h " + m + "m";
}

// "Sat 2026-11-28 09:49 · home (-55 dBm) · up 1h 2m" from a /api/status reply.
function metaText(s) {
  return [s.time || "time not synced", s.ssid ? s.ssid + " (" + s.rssi + " dBm)" : null, "up " + fmtUptime(s.uptime)]
    .filter(Boolean).join(" · ");
}
