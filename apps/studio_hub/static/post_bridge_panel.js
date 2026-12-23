/* Project a7C II — Studio Hub Wave 28 Camera-to-Timeline Post-Production Bridge (`post_bridge_panel.js`)
 *
 * Pure vanilla ES2020 (zero external libraries).
 * Connects cleanly to:
 *   - GET  /api/post-bridge/demo
 *   - POST /api/post-bridge/scan
 *   - POST /api/post-bridge/export
 *
 * Mounts automatically into `hooks.mount` -> `#post-bridge-root` -> `#post-bridge-mount`.
 */
(function (root) {
  "use strict";

  function escapeHtml(str) {
    return String(str ?? "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  function getSessionToken() {
    const meta = document.querySelector('meta[name="hub-session-token"]');
    return meta ? (meta.getAttribute("content") || "") : "";
  }

  function injectStyles() {
    if (typeof document === "undefined" || document.getElementById("post-bridge-v28-css")) return;
    const style = document.createElement("style");
    style.id = "post-bridge-v28-css";
    style.textContent = `
      .pbridge-shell { display:flex; flex-direction:column; gap:16px; }
      .pbridge-controls { display:grid; grid-template-columns:repeat(4, minmax(0, 1fr)); gap:10px; }
      @media (max-width: 820px) { .pbridge-controls { grid-template-columns:repeat(2, minmax(0, 1fr)); } }
      .pbridge-path-row { display:flex; gap:8px; flex-wrap:wrap; align-items:center; }
      .pbridge-path-row .text-input { flex:1 1 260px; }
      .pbridge-metrics { display:grid; grid-template-columns:repeat(4, minmax(0, 1fr)); gap:10px; }
      @media (max-width: 720px) { .pbridge-metrics { grid-template-columns:repeat(2, minmax(0, 1fr)); } }
      .pbridge-metric { padding:12px 14px; border-radius:10px; background:var(--inset,#0b0d12);
        border:1px solid var(--border,rgba(255,255,255,0.07)); display:flex; flex-direction:column; gap:2px; }
      .pbridge-metric-val { font-size:19px; font-weight:600; color:var(--ink,#eef0f4); font-variant-numeric:tabular-nums; }
      .pbridge-metric-lbl { font-size:11.5px; color:var(--ink-muted,#98a0b0); }
      .pbridge-table-wrap { overflow-x:auto; border:1px solid var(--border,rgba(255,255,255,0.07)); border-radius:10px; }
      .pbridge-table { width:100%; border-collapse:collapse; font-size:12.5px; }
      .pbridge-table th, .pbridge-table td { padding:9px 11px; text-align:left; border-bottom:1px solid var(--border,rgba(255,255,255,0.06)); white-space:nowrap; }
      .pbridge-table th { color:var(--ink-subtle,#788194); font-weight:500; background:var(--inset,#0b0d12); }
      .pbridge-table tr:last-child td { border-bottom:0; }
      .pbridge-badge { display:inline-block; padding:2px 8px; border-radius:999px; font-size:11px; font-weight:600; }
      .pbridge-badge.ready { background:rgba(52,211,153,0.14); color:#34d399; }
      .pbridge-badge.check { background:rgba(217,138,60,0.16); color:#e6a460; }
      .pbridge-badge.missing { background:rgba(248,113,113,0.15); color:#f87171; }
      .pbridge-exports { display:flex; flex-wrap:wrap; align-items:center; gap:8px; padding-top:10px;
        border-top:1px solid var(--border,rgba(255,255,255,0.07)); }
      .pbridge-status { margin-left:auto; font-size:12px; color:var(--ink-muted,#98a0b0); }
    `;
    document.head.appendChild(style);
  }

  function triggerDownload(filename, content, mime) {
    const blob = new Blob([content], { type: mime || "text/plain;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    a.click();
    URL.revokeObjectURL(url);
  }

  async function initPostBridgePanel(hooks) {
    const h = hooks || {};
    const mount =
      h.mount ||
      document.getElementById("post-bridge-mount") ||
      document.getElementById("post-bridge-root");
    if (!mount) return null;

    injectStyles();

    const state = {
      sourceKind: null, // "files" | "sd_path" | "demo"
      files: [],
      sdPath: "",
      lastScan: null,
    };

    mount.innerHTML = `
      <div class="surface-card padded-card pbridge-shell">
        <div class="card-head">
          <div>
            <h3 class="card-title">Camera-to-Timeline Post-Production Bridge</h3>
            <p class="card-sub">Scan read-only SD card metadata (<code>_SLATE.JSON</code> + Sony <code>M01.XML</code>) → export DaVinci Resolve CSV, Avid ALE, CMX 3600 EDL &amp; Gyroflow Report</p>
          </div>
          <span class="mono-quiet">Read-Only · 0 SD Writes</span>
        </div>

        <div id="pb-dropzone" class="dropzone" tabindex="0" role="button" aria-label="Drop Sony M01.XML and Digital Slate JSON files">
          <input type="file" id="pb-file-input" multiple accept=".xml,.XML,.json,.JSON" hidden />
          <p class="dropzone-title">Drop <code>*_SLATE.JSON</code> &amp; Sony <code>*M01.XML</code> sidecars</p>
          <p class="dropzone-sub">Matches Digital Slate TC, optics, sensor temp &amp; beep sync with Sony NonRealTimeMeta XML</p>
          <div class="dropzone-actions">
            <button type="button" id="pb-browse-btn" class="btn-secondary btn-sm">Browse Sidecars</button>
            <button type="button" id="pb-demo-btn" class="btn-ghost btn-sm">Load Demo Open Gate Shoot</button>
          </div>
        </div>

        <div class="pbridge-path-row">
          <input type="text" id="pb-sd-path" class="text-input" placeholder="Or enter mounted SD card root (e.g. E:\\ or /Volumes/Untitled)" aria-label="Mounted SD card root path" />
          <button type="button" id="pb-scan-sd-btn" class="btn-secondary btn-sm">Scan SD Card</button>
        </div>

        <div class="pbridge-controls">
          <label class="field-group" style="margin:0;">
            <span class="field-label">Anamorphic De-Squeeze PAR</span>
            <select id="pb-par" class="text-input">
              <option value="1.0">1.00x (Spherical)</option>
              <option value="1.33">1.33x Anamorphic</option>
              <option value="1.5" selected>1.50x Anamorphic</option>
              <option value="1.6">1.60x Anamorphic</option>
              <option value="1.8">1.80x Anamorphic</option>
              <option value="2.0">2.00x Anamorphic</option>
            </select>
          </label>
          <label class="field-group" style="margin:0;">
            <span class="field-label">Camera ID</span>
            <input type="text" id="pb-cam-id" class="text-input" maxlength="4" value="A" />
          </label>
          <label class="field-group" style="margin:0;">
            <span class="field-label">Default Clap Offset (f)</span>
            <input type="number" id="pb-clap-off" class="text-input" min="0" max="600" value="0" />
          </label>
          <label class="field-group" style="margin:0;">
            <span class="field-label">Shoot / Reel Title</span>
            <input type="text" id="pb-title" class="text-input" maxlength="48" value="A7CII_SHOOT" />
          </label>
        </div>

        <div id="pb-results" class="hidden" style="display:flex;flex-direction:column;gap:14px;">
          <div class="pbridge-metrics">
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="pb-m-clips">0</span><span class="pbridge-metric-lbl">Matched Clips</span></div>
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="pb-m-og">0</span><span class="pbridge-metric-lbl">Open Gate / Scope</span></div>
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="pb-m-gyro">0</span><span class="pbridge-metric-lbl">Gyroflow Ready</span></div>
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="pb-m-temp">—</span><span class="pbridge-metric-lbl">Peak Sensor °C</span></div>
          </div>

          <div class="pbridge-table-wrap">
            <table class="pbridge-table">
              <thead>
                <tr>
                  <th>Clip</th><th>Reel / Sc / Tk</th><th>Start TC</th><th>Dur</th>
                  <th>Raster &amp; Mode</th><th>PAR</th><th>Optics / ISO</th><th>Gyroflow</th>
                </tr>
              </thead>
              <tbody id="pb-tbody"></tbody>
            </table>
          </div>

          <div class="pbridge-exports">
            <button type="button" class="btn-primary btn-sm pb-exp-btn" data-fmt="csv">DaVinci Resolve .csv</button>
            <button type="button" class="btn-secondary btn-sm pb-exp-btn" data-fmt="ale">Avid / Resolve .ale</button>
            <button type="button" class="btn-secondary btn-sm pb-exp-btn" data-fmt="edl">CMX 3600 .edl (Slate Sync)</button>
            <button type="button" class="btn-ghost btn-sm pb-exp-btn" data-fmt="gyroflow_json">Gyroflow Report .json</button>
            <button type="button" class="btn-ghost btn-sm pb-exp-btn" data-fmt="gyroflow_txt">Summary .txt</button>
            <span class="pbridge-status" id="pb-status">Ready</span>
          </div>
        </div>
      </div>
    `;

    const statusEl = mount.querySelector("#pb-status");
    const resultsWrap = mount.querySelector("#pb-results");
    const tbody = mount.querySelector("#pb-tbody");

    function buildRequestPayload(extra) {
      const payload = {
        anamorphic_par: Number(mount.querySelector("#pb-par").value) || 1.0,
        camera_id: (mount.querySelector("#pb-cam-id").value || "A").trim(),
        clap_offset_frames: Number(mount.querySelector("#pb-clap-off").value) || 0,
        title: (mount.querySelector("#pb-title").value || "A7CII_SHOOT").trim(),
        ...(extra || {}),
      };
      if (state.sourceKind === "files") payload.files = state.files;
      else if (state.sourceKind === "sd_path") payload.sd_path = state.sdPath;
      return payload;
    }

    async function postJson(url, body) {
      const headers = { "Content-Type": "application/json" };
      const tok = h.token || getSessionToken();
      if (tok) headers["X-Hub-Token"] = tok;
      const res = await fetch(url, { method: "POST", headers, body: JSON.stringify(body) });
      const data = await res.json();
      if (!res.ok || data.valid === false) throw new Error(data.error || `HTTP ${res.status}`);
      return data;
    }

    function renderScanResult(data) {
      state.lastScan = data;
      resultsWrap.classList.remove("hidden");
      const s = data.summary || {};
      mount.querySelector("#pb-m-clips").textContent = String(s.total_clips ?? 0);
      mount.querySelector("#pb-m-og").textContent = String(s.open_gate_clips ?? 0);
      mount.querySelector("#pb-m-gyro").textContent = `${s.ready ?? 0}/${s.total_clips ?? 0}`;
      mount.querySelector("#pb-m-temp").textContent = s.peak_sensor_temp_c != null ? `${s.peak_sensor_temp_c}°C` : "—";

      tbody.innerHTML = "";
      for (const c of data.clips || []) {
        const tr = document.createElement("tr");
        const gfCls = c.gyroflow_status === "READY" ? "ready" : (c.gyroflow_status === "MISSING_GYRO" ? "missing" : "check");
        const optics = [c.focal_mm ? `${c.focal_mm}mm` : "", c.aperture || "", c.iso ? `ISO ${c.iso}` : ""].filter(Boolean).join(" · ");
        tr.innerHTML = `
          <td><strong>${escapeHtml(c.clip_stem)}</strong></td>
          <td class="mono-quiet">${escapeHtml(c.reel)} · S${escapeHtml(c.scene || "--")} T${escapeHtml(c.take || "--")}</td>
          <td class="mono-quiet">${escapeHtml(c.start_tc)}</td>
          <td class="mono-quiet">${escapeHtml(c.duration_tc)}</td>
          <td>${escapeHtml(c.width)}×${escapeHtml(c.height)} · ${escapeHtml(c.aspect_mode)}</td>
          <td class="mono-quiet">${Number(c.anamorphic_par || 1).toFixed(2)}x</td>
          <td>${escapeHtml(optics || "—")}</td>
          <td><span class="pbridge-badge ${gfCls}" title="${escapeHtml(c.gyroflow_notes || "")}">${escapeHtml(c.gyroflow_status)}</span></td>
        `;
        tbody.appendChild(tr);
      }
      const wCount = (data.warnings || []).length;
      statusEl.textContent = wCount ? `Scanned ${s.total_clips ?? 0} clip(s) (${wCount} warning)` : `Ready · ${s.total_clips ?? 0} clip(s)`;
    }

    async function runScan() {
      if (!state.sourceKind) return;
      try {
        if (state.sourceKind === "demo") {
          const res = await fetch("/api/post-bridge/demo", { cache: "no-store" });
          const data = await res.json();
          if (!res.ok || !data.valid) throw new Error(data.error || "Demo scan failed");
          // Store demo clips' source info via re-scan override or keep demo mode
          renderScanResult(data);
          return;
        }
        const data = await postJson("/api/post-bridge/scan", buildRequestPayload());
        renderScanResult(data);
      } catch (err) {
        statusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    }

    async function readDroppedFiles(fileList) {
      const arr = Array.from(fileList || []).slice(0, 128);
      if (!arr.length) return;
      const files = [];
      for (const f of arr) {
        const content = await f.text();
        files.push({ name: f.name, content });
      }
      state.sourceKind = "files";
      state.files = files;
      await runScan();
    }

    const dz = mount.querySelector("#pb-dropzone");
    const fin = mount.querySelector("#pb-file-input");
    mount.querySelector("#pb-browse-btn").addEventListener("click", (e) => { e.stopPropagation(); fin.click(); });
    dz.addEventListener("click", () => fin.click());
    dz.addEventListener("keydown", (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); fin.click(); } });
    fin.addEventListener("change", () => void readDroppedFiles(fin.files));
    dz.addEventListener("dragover", (e) => { e.preventDefault(); dz.classList.add("drag-over"); });
    dz.addEventListener("dragleave", () => dz.classList.remove("drag-over"));
    dz.addEventListener("drop", (e) => { e.preventDefault(); dz.classList.remove("drag-over"); void readDroppedFiles(e.dataTransfer?.files); });

    mount.querySelector("#pb-demo-btn").addEventListener("click", async (e) => {
      e.stopPropagation();
      state.sourceKind = "demo";
      await runScan();
    });

    mount.querySelector("#pb-scan-sd-btn").addEventListener("click", async () => {
      const sd = (mount.querySelector("#pb-sd-path").value || "").trim();
      if (!sd) return;
      state.sourceKind = "sd_path";
      state.sdPath = sd;
      await runScan();
    });

    for (const id of ["#pb-par", "#pb-cam-id", "#pb-clap-off", "#pb-title"]) {
      mount.querySelector(id).addEventListener("change", () => {
        if (state.sourceKind && state.sourceKind !== "demo") void runScan();
      });
    }

    for (const btn of mount.querySelectorAll(".pb-exp-btn")) {
      btn.addEventListener("click", async () => {
        const fmt = btn.dataset.fmt;
        if (state.sourceKind === "demo") {
          // For demo mode, request server demo export using synthetic files via GET demo -> re-export
          try {
            const demoRes = await fetch(`/api/post-bridge/demo?format=${encodeURIComponent(fmt)}`, { cache: "no-store" });
            const d = await demoRes.json();
            if (demoRes.ok && d.content && d.filename) {
              triggerDownload(d.filename, d.content, d.mime);
              statusEl.textContent = `Exported ${d.filename}`;
              return;
            }
          } catch {
            /* fall through */
          }
        }
        if (!state.sourceKind || state.sourceKind === "demo") {
          statusEl.textContent = "Drop sidecars or scan an SD card first to export.";
          return;
        }
        try {
          const data = await postJson("/api/post-bridge/export", buildRequestPayload({ format: fmt }));
          triggerDownload(data.filename, data.content, data.mime);
          statusEl.textContent = `Exported ${data.filename}`;
        } catch (err) {
          statusEl.textContent = String(err.message || err);
          if (typeof h.onError === "function") h.onError(String(err.message || err));
        }
      });
    }

    return { state, runScan };
  }

  root.initPostBridgePanel = initPostBridgePanel;
})(typeof window !== "undefined" ? window : globalThis);
