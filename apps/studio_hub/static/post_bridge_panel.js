/* Project a7C II — Studio Hub v32.0 Camera-to-Timeline Post-Production Bridge & CinemaDNG 1.4 (`post_bridge_panel.js`)
 *
 * Pure vanilla ES2020 (zero external libraries).
 * Connects cleanly to:
 *   - GET  /api/post-bridge/demo
 *   - POST /api/post-bridge/scan
 *   - POST /api/post-bridge/export
 *   - POST /api/post-bridge/cdng-validate
 *   - POST /api/post-bridge/cdng-package
 *   - POST /api/post/production-report
 *   - POST /api/post/vfx-export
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
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function getSessionToken() {
    const meta = document.querySelector('meta[name="hub-session-token"]');
    return meta ? (meta.getAttribute("content") || "") : "";
  }

  function injectStyles() {
    if (typeof document === "undefined" || document.getElementById("post-bridge-v30-css")) return;
    const style = document.createElement("style");
    style.id = "post-bridge-v30-css";
    style.textContent = `
      .pbridge-stack { display:flex; flex-direction:column; gap:20px; }
      .pbridge-shell { display:flex; flex-direction:column; gap:16px; }
      .pbridge-controls { display:grid; grid-template-columns:repeat(4, minmax(0, 1fr)); gap:10px; }
      @media (max-width: 820px) { .pbridge-controls { grid-template-columns:repeat(2, minmax(0, 1fr)); } }
      .pbridge-path-row { display:flex; gap:8px; flex-wrap:wrap; align-items:center; }
      .pbridge-path-row .text-input { flex:1 1 260px; }
      .pbridge-metrics { display:grid; grid-template-columns:repeat(4, minmax(0, 1fr)); gap:10px; }
      @media (max-width: 720px) { .pbridge-metrics { grid-template-columns:repeat(2, minmax(0, 1fr)); } }
      .pbridge-metric { padding:12px 14px; border-radius:10px; background:var(--inset,#0b0d12);
        border:1px solid var(--border,rgba(255,255,255,0.07)); display:flex; flex-direction:column; gap:2px; }
      .pbridge-metric-val { font-size:18px; font-weight:600; color:var(--ink,#eef0f4); font-variant-numeric:tabular-nums; }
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
      .pbridge-badge.keep { background:rgba(52,211,153,0.18); color:#34d399; }
      .pbridge-badge.ok { background:rgba(34,211,238,0.16); color:#22d3ee; }
      .pbridge-badge.ng { background:rgba(248,113,113,0.18); color:#f87171; }
      .pbridge-badge.unrated { background:rgba(148,163,184,0.12); color:#94a3b8; }
      .pbridge-row-skipped { opacity:0.42; }
      .pbridge-selects-bar { display:flex; align-items:center; justify-content:space-between; flex-wrap:wrap; gap:10px; }
      .pbridge-exports { display:flex; flex-wrap:wrap; align-items:center; gap:8px; padding-top:10px;
        border-top:1px solid var(--border,rgba(255,255,255,0.07)); }
      .pbridge-status { margin-left:auto; font-size:12px; color:var(--ink-muted,#98a0b0); }
      .cdng-grid-2 { display:grid; grid-template-columns:repeat(2, minmax(0, 1fr)); gap:10px; }
      @media (max-width: 720px) { .cdng-grid-2 { grid-template-columns:1fr; } }
      .cdng-msg-list { margin:0; padding-left:18px; font-size:12px; color:#fecaca; display:flex; flex-direction:column; gap:4px; }
      .cdng-msg-list.warn { color:#eab072; }
      .cdng-out-pills { display:flex; flex-wrap:wrap; gap:8px; }
      .cdng-out-pill { padding:4px 10px; border-radius:999px; background:var(--inset,#0b0d12);
        border:1px solid var(--border,rgba(255,255,255,0.09)); font-family:var(--font-mono,monospace); font-size:11.5px; color:var(--ink,#eef0f4); }
    `;
    document.head.appendChild(style);
  }

  function triggerDownload(filename, content, mime) {
    const blob = new Blob([content], { type: mime || "text/plain;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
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
      <div class="pbridge-stack">
        <div class="surface-card padded-card pbridge-shell" id="timeline-card">
          <div class="card-head">
            <div>
              <h3 class="card-title">Prepare a timeline</h3>
              <p class="card-sub">Match slate and clip metadata, then export to Resolve, Avid, Final Cut Pro or Gyroflow.</p>
            </div>
            <span class="mono-quiet">Read-only scan</span>
          </div>

          <div id="pb-dropzone" class="dropzone" role="group" aria-label="Drop Sony M01.XML and Digital Slate JSON files">
            <input type="file" id="pb-file-input" multiple accept=".xml,.XML,.json,.JSON,.csv,.CSV" hidden />
            <p class="dropzone-title"><svg aria-hidden="true" class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"><path d="M5 20h14a2 2 0 0 0 2-2v-4M3 14v4a2 2 0 0 0 2 2M12 15V3m-5 5 5-5 5 5"/></svg>Drop slate and clip metadata here</p>
            <p class="dropzone-sub">Use <code>*_SLATE.JSON</code>, Sony <code>*M01.XML</code> sidecars, and <code>CLIP_FLAGS.CSV</code>.</p>
            <div class="dropzone-actions">
              <button type="button" id="pb-browse-btn" class="btn-secondary btn-sm">Browse files</button>
              <button type="button" id="pb-demo-btn" class="btn-ghost btn-sm">Try demo files</button>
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

            <div class="pbridge-selects-bar">
              <label class="mini-check">
                <input type="checkbox" id="pb-selects-only" />
                <span>Selects Only (KEEP + OK · skip NG)</span>
              </label>
              <span class="mono-quiet" id="pb-flags-summary">Ratings: —</span>
            </div>

            <div class="pbridge-table-wrap" tabindex="0" role="region" aria-label="Timeline clip details">
              <table class="pbridge-table">
                <thead>
                  <tr>
                    <th>Clip</th><th>Rating</th><th>Reel / Sc / Tk</th><th>Start TC</th><th>Dur</th>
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
              <button type="button" class="btn-secondary btn-sm pb-exp-btn" data-fmt="fcpxml">Apple Final Cut .fcpxml</button>
              <button type="button" class="btn-ghost btn-sm pb-exp-btn" data-fmt="gyroflow_json">Gyroflow Report .json</button>
              <button type="button" class="btn-ghost btn-sm pb-exp-btn" data-fmt="gyroflow_txt">Summary .txt</button>
              <span class="pbridge-status" id="pb-status">Ready</span>
            </div>
          </div>
        </div>

        <!-- Wave 32 · 1-Click Production Camera Report & Blender / Nuke VFX Exporter -->
        <div class="surface-card padded-card pbridge-shell" id="w32-prod-vfx-card">
          <div class="card-head">
            <div>
              <h3 class="card-title">Camera report and VFX tracks</h3>
              <p class="card-sub" id="report-source">Demo clips selected. Scan files in Timeline to use your own footage.</p>
              <p class="card-sub">Save a shot list or export camera movement for Nuke, Houdini or Blender.</p>
            </div>
          </div>

          <div class="pbridge-metrics" id="w32-pv-metrics">
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="w32-pv-clips">—</span><span class="pbridge-metric-lbl">Report Clips</span></div>
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="w32-pv-gate">35.6×23.8 mm</span><span class="pbridge-metric-lbl">IMX710 Gate</span></div>
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="w32-pv-tracks">—</span><span class="pbridge-metric-lbl">VFX Tracks</span></div>
            <div class="pbridge-metric"><span class="pbridge-metric-val" id="w32-pv-temp">—</span><span class="pbridge-metric-lbl">Peak Temp / Shield</span></div>
          </div>

          <div class="pbridge-exports">
            <button type="button" class="btn-primary btn-sm w32-rep-btn" data-rep-fmt="html">Camera Report .html</button>
            <button type="button" class="btn-secondary btn-sm w32-rep-btn" data-rep-fmt="ale">Production .ale</button>
            <button type="button" class="btn-secondary btn-sm w32-rep-btn" data-rep-fmt="csv">Shot Log .csv</button>
            <button type="button" class="btn-secondary btn-sm w32-vfx-btn" data-vfx-fmt="chan">Nuke / Houdini .chan</button>
            <button type="button" class="btn-secondary btn-sm w32-vfx-btn" data-vfx-fmt="blender_py">Blender 4.x .py</button>
            <span class="pbridge-status" id="w32-pv-status"></span>
          </div>
        </div>

        <!-- Wave 30 · 1-Click 14-Bit CinemaDNG 1.4 Packager & Verifier -->
        <div class="surface-card padded-card pbridge-shell" id="cdng-studio-card">
          <div class="card-head">
            <div>
              <h3 class="card-title">CinemaDNG 1.4</h3>
              <p class="card-sub">Verify a sequence or convert an uncompressed 14-bit <code>.ARW</code> burst for Resolve.</p>
            </div>
            <div class="segmented" role="tablist" aria-label="CinemaDNG workflow mode">
              <button type="button" class="seg-btn active" id="cdng-tab-validate" data-cdng-tab="validate" role="tab" aria-selected="true">Verify Sequence</button>
              <button type="button" class="seg-btn" id="cdng-tab-package" data-cdng-tab="package" role="tab" aria-selected="false">Package .ARW Burst</button>
            </div>
          </div>

          <!-- Sub-Panel 1: Validate CinemaDNG 1.4 Sequence -->
          <div id="cdng-pane-validate" style="display:flex;flex-direction:column;gap:12px;">
            <div class="pbridge-path-row">
              <input type="text" id="cdng-val-dir" class="text-input" placeholder="CinemaDNG folder" aria-label="CinemaDNG sequence directory" />
              <label class="mini-check" style="white-space:nowrap;">
                <input type="checkbox" id="cdng-val-pixels" checked />
                <span>Verify 14-bit pixels</span>
              </label>
              <button type="button" id="cdng-val-btn" class="btn-primary btn-sm">Verify CinemaDNG 1.4</button>
            </div>

            <div id="cdng-val-results" class="hidden" style="display:flex;flex-direction:column;gap:12px;">
              <div class="pbridge-metrics">
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-vm-status">—</span><span class="pbridge-metric-lbl">Compliance (31 DNG Tags)</span></div>
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-vm-frames">0</span><span class="pbridge-metric-lbl">Frames &amp; Resolution</span></div>
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-vm-tc">—</span><span class="pbridge-metric-lbl">SMPTE TC Continuity</span></div>
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-vm-sidecar">—</span><span class="pbridge-metric-lbl">Sidecar &amp; Reel</span></div>
              </div>
              <ul id="cdng-val-errors" class="cdng-msg-list hidden"></ul>
              <ul id="cdng-val-warnings" class="cdng-msg-list warn hidden"></ul>
              <div class="pbridge-table-wrap" id="cdng-val-table-wrap" tabindex="0" role="region" aria-label="CinemaDNG file checks">
                <table class="pbridge-table">
                  <thead>
                    <tr><th>#</th><th>DNG File</th><th>IFD0 Tags</th><th>SMPTE Timecode</th><th>BCD Hex</th></tr>
                  </thead>
                  <tbody id="cdng-val-tbody"></tbody>
                </table>
              </div>
            </div>
          </div>

          <!-- Sub-Panel 2: Package 14-Bit .ARW Burst -> CinemaDNG 1.4 -->
          <div id="cdng-pane-package" class="hidden" style="display:flex;flex-direction:column;gap:12px;">
            <div class="cdng-grid-2">
              <label class="field-group" style="margin:0;">
                <span class="field-label">Source 14-Bit Uncompressed .ARW Directory</span>
                <input type="text" id="cdng-pkg-in" class="text-input" placeholder="e.g. E:\\DCIM\\100MSDCF or /Volumes/SD/BURST_01" />
              </label>
              <label class="field-group" style="margin:0;">
                <span class="field-label">Destination Output Directory</span>
                <input type="text" id="cdng-pkg-out" class="text-input" placeholder="e.g. D:\\Dailies\\CDNG_Out or /Volumes/SSD/CDNG_Out" />
              </label>
            </div>

            <div class="pbridge-controls">
              <label class="field-group" style="margin:0;">
                <span class="field-label">Clip ID</span>
                <input type="text" id="cdng-pkg-clip" class="text-input" maxlength="24" value="C0001" />
              </label>
              <label class="field-group" style="margin:0;">
                <span class="field-label">Reel Name (optional)</span>
                <input type="text" id="cdng-pkg-reel" class="text-input" maxlength="30" placeholder="A001_C0001" />
              </label>
              <label class="field-group" style="margin:0;">
                <span class="field-label">Frame Rate</span>
                <select id="cdng-pkg-fps" class="text-input">
                  <option value="23.976" selected>23.976 fps</option>
                  <option value="24">24 fps</option>
                  <option value="25">25 fps (PAL)</option>
                  <option value="29.97">29.97 fps</option>
                  <option value="30">30 fps</option>
                  <option value="50">50 fps (PAL)</option>
                  <option value="59.94">59.94 fps</option>
                  <option value="60">60 fps</option>
                </select>
              </label>
              <label class="field-group" style="margin:0;">
                <span class="field-label">Start SMPTE Timecode</span>
                <input type="text" id="cdng-pkg-tc" class="text-input" value="01:00:00:00" placeholder="01:00:00:00" />
              </label>
            </div>

            <div class="pbridge-path-row">
              <input type="text" id="cdng-pkg-slate" class="text-input" placeholder="Optional Digital Slate JSON path (e.g. C0001_SLATE.JSON — serials auto-redacted)" aria-label="Optional SLATE.JSON file path" />
              <label class="mini-check" style="white-space:nowrap;">
                <input type="checkbox" id="cdng-pkg-df" />
                <span>Drop-Frame TC</span>
              </label>
              <button type="button" id="cdng-pkg-btn" class="btn-primary btn-sm">Package CinemaDNG 1.4</button>
            </div>

            <div id="cdng-pkg-results" class="hidden" style="display:flex;flex-direction:column;gap:12px;">
              <div class="pbridge-metrics">
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-pm-clip">—</span><span class="pbridge-metric-lbl">Packaged Clip &amp; Reel</span></div>
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-pm-frames">0</span><span class="pbridge-metric-lbl">14-Bit DNG Frames</span></div>
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-pm-tc">—</span><span class="pbridge-metric-lbl">Timecode Span</span></div>
                <div class="pbridge-metric"><span class="pbridge-metric-val" id="cdng-pm-bytes">0 MB</span><span class="pbridge-metric-lbl">Total Size (0 PII)</span></div>
              </div>
              <div class="cdng-out-pills" id="cdng-pkg-outputs"></div>
              <div class="pbridge-exports">
                <button type="button" id="cdng-verify-packaged-btn" class="btn-secondary btn-sm">Verify Packaged Sequence</button>
                <span class="pbridge-status" id="cdng-pkg-status">Ready</span>
              </div>
            </div>
          </div>

          <div class="pbridge-exports">
            <span class="mono-quiet">14-bit RAW · Serial number redacted</span>
            <span class="pbridge-status" id="cdng-status">Ready</span>
          </div>
        </div>
      </div>
    `;

    const statusEl = mount.querySelector("#pb-status");
    const resultsWrap = mount.querySelector("#pb-results");
    const tbody = mount.querySelector("#pb-tbody");

    function isSelectsOnly() {
      return Boolean(mount.querySelector("#pb-selects-only")?.checked);
    }

    function buildRequestPayload(extra) {
      const payload = {
        anamorphic_par: Number(mount.querySelector("#pb-par").value) || 1.0,
        camera_id: (mount.querySelector("#pb-cam-id").value || "A").trim(),
        clap_offset_frames: Number(mount.querySelector("#pb-clap-off").value) || 0,
        title: (mount.querySelector("#pb-title").value || "A7CII_SHOOT").trim(),
        selects_only: isSelectsOnly(),
        ...(extra || {}),
      };
      if (state.sourceKind === "files") payload.files = state.files;
      else if (state.sourceKind === "sd_path") payload.sd_path = state.sdPath;
      return payload;
    }

    async function parseJsonSafe(res) {
      try {
        return await res.json();
      } catch {
        return { error: `HTTP ${res.status}` };
      }
    }

    async function postJson(url, body) {
      const headers = { "Content-Type": "application/json" };
      const tok = h.token || h.sessionToken || getSessionToken();
      if (tok) headers["X-Hub-Token"] = tok;
      const res = await fetch(url, { method: "POST", headers, body: JSON.stringify(body) });
      const data = await parseJsonSafe(res);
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

      const selOnly = isSelectsOnly();
      const rc = s.rating_counts || {};
      const keepN = Number(rc.KEEP || 0);
      const okN = Number(rc.OK || 0);
      const ngN = Number(rc.NG || 0);
      const totalFlagged = keepN + okN + ngN;
      const flagsSummary = mount.querySelector("#pb-flags-summary");
      if (flagsSummary) {
        flagsSummary.textContent = totalFlagged
          ? `KEEP ${keepN} · OK ${okN} · NG ${ngN}${selOnly ? ' · Exporting Selects only' : ''}`
          : "No CLIP_FLAGS.CSV ratings";
      }
      tbody.innerHTML = "";
      for (const c of data.clips || []) {
        const tr = document.createElement("tr");
        const rating = String(c.rating || "").toUpperCase();
        const rCls = rating === "KEEP" ? "keep" : (rating === "OK" ? "ok" : (rating === "NG" ? "ng" : "unrated"));
        const rLabel = rating || "—";
        if (selOnly && rating !== "KEEP" && rating !== "OK") {
          tr.classList.add("pbridge-row-skipped");
        }
        const gfCls = c.gyroflow_status === "READY" ? "ready" : (c.gyroflow_status === "MISSING_GYRO" ? "missing" : "check");
        const optics = [c.focal_mm ? `${c.focal_mm}mm` : "", c.aperture || "", c.iso ? `ISO ${c.iso}` : ""].filter(Boolean).join(" · ");
        tr.innerHTML = `
          <td><strong>${escapeHtml(c.clip_stem)}</strong></td>
          <td><span class="pbridge-badge ${rCls}">${escapeHtml(rLabel)}</span></td>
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
      mount.querySelector("#report-source").textContent = {
        demo: "Demo clips selected. Scan files in Timeline to use your own footage.",
        files: `Timeline source · ${state.files.length} selected sidecar files`,
        sd_path: "Timeline source · SD card folder",
      }[state.sourceKind];
      pvStatus.textContent = "";
      for (const id of ["clips", "tracks", "temp"]) {
        mount.querySelector("#w32-pv-" + id).textContent = "—";
      }
      try {
        if (state.sourceKind === "demo") {
          const res = await fetch("/api/post-bridge/demo", { cache: "no-store" });
          const data = await parseJsonSafe(res);
          if (!res.ok || !data.valid) throw new Error(data.error || "Demo scan failed");
          // Store demo clips' source info via re-scan override or keep demo mode
          renderScanResult(data);
          return;
        }
        const data = await postJson("/api/post-bridge/scan", buildRequestPayload({ selects_only: false }));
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
    mount.querySelector("#pb-selects-only").addEventListener("change", () => {
      if (state.lastScan) renderScanResult(state.lastScan);
    });

    for (const btn of mount.querySelectorAll(".pb-exp-btn")) {
      btn.addEventListener("click", async () => {
        const fmt = btn.dataset.fmt;
        if (state.sourceKind === "demo") {
          // For demo mode, request server demo export using synthetic files via GET demo -> re-export
          try {
            const selQ = isSelectsOnly() ? "&selects_only=true" : "";
            const demoRes = await fetch(`/api/post-bridge/demo?format=${encodeURIComponent(fmt)}${selQ}`, { cache: "no-store" });
            const d = await parseJsonSafe(demoRes);
            if (demoRes.ok && d.content && d.filename) {
              triggerDownload(d.filename, d.content, d.mime);
              statusEl.textContent = `Exported ${d.filename}${isSelectsOnly() ? ' (Selects only)' : ''}`;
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
          const data = await postJson("/api/post-bridge/export", buildRequestPayload({ format: fmt, selects_only: isSelectsOnly() }));
          triggerDownload(data.filename, data.content, data.mime);
          statusEl.textContent = `Exported ${data.filename}${isSelectsOnly() ? ' (Selects only)' : ''}`;
        } catch (err) {
          statusEl.textContent = String(err.message || err);
          if (typeof h.onError === "function") h.onError(String(err.message || err));
        }
      });
    }

    // ── Wave 30 · 1-Click CinemaDNG 1.4 Packager & Verifier Wiring ─────────
    const cdngStatusEl = mount.querySelector("#cdng-status");
    const paneVal = mount.querySelector("#cdng-pane-validate");
    const panePkg = mount.querySelector("#cdng-pane-package");
    const tabVal = mount.querySelector("#cdng-tab-validate");
    const tabPkg = mount.querySelector("#cdng-tab-package");
    let lastPackagedSeqDir = "";

    function switchCdngTab(which) {
      const isVal = which === "validate";
      paneVal.classList.toggle("hidden", !isVal);
      panePkg.classList.toggle("hidden", isVal);
      tabVal.classList.toggle("active", isVal);
      tabVal.setAttribute("aria-selected", String(isVal));
      tabPkg.classList.toggle("active", !isVal);
      tabPkg.setAttribute("aria-selected", String(!isVal));
    }

    tabVal.addEventListener("click", () => switchCdngTab("validate"));
    tabPkg.addEventListener("click", () => switchCdngTab("package"));

    async function postRawJson(url, body) {
      const headers = { "Content-Type": "application/json" };
      const tok = h.token || h.sessionToken || getSessionToken();
      if (tok) headers["X-Hub-Token"] = tok;
      const res = await fetch(url, { method: "POST", headers, body: JSON.stringify(body) });
      const data = await parseJsonSafe(res);
      return { ok: res.ok, status: res.status, data };
    }

    async function runCdngValidate(dirOverride) {
      const seqDir = (dirOverride != null ? dirOverride : mount.querySelector("#cdng-val-dir").value || "").trim();
      if (!seqDir) {
        cdngStatusEl.textContent = "Enter a CinemaDNG sequence directory first.";
        return;
      }
      cdngStatusEl.textContent = "Validating CinemaDNG 1.4 tags, SMPTE BCD TC & pixels…";
      const checkPixels = Boolean(mount.querySelector("#cdng-val-pixels").checked);
      try {
        const res = await postRawJson("/api/post-bridge/cdng-validate", {
          seq_dir: seqDir,
          check_pixels: checkPixels,
        });
        if (!res.ok) {
          throw new Error(res.data.error || `HTTP ${res.status}`);
        }
        const d = res.data;
        mount.querySelector("#cdng-val-results").classList.remove("hidden");
        const passed = Boolean(d.ok);
        mount.querySelector("#cdng-vm-status").innerHTML = passed
          ? `<span class="pbridge-badge ready">PASS · Valid</span>`
          : `<span class="pbridge-badge missing">FAIL (${(d.errors || []).length})</span>`;
        mount.querySelector("#cdng-vm-frames").textContent = `${d.frame_count || 0}f · ${d.resolution || "—"}`;
        mount.querySelector("#cdng-vm-tc").textContent = d.start_tc
          ? `${d.start_tc} → ${d.end_tc} (${d.tc_continuous ? "OK" : "Gap"})`
          : "—";
        const scText = d.sidecar_checked ? (d.sidecar_valid ? "Valid" : "Invalid") : "None";
        mount.querySelector("#cdng-vm-sidecar").textContent = `${scText} · ${d.reel_name || "—"}`;

        const errUl = mount.querySelector("#cdng-val-errors");
        if ((d.errors || []).length) {
          errUl.innerHTML = d.errors.slice(0, 15).map((e) => `<li>${escapeHtml(e)}</li>`).join("");
          errUl.classList.remove("hidden");
        } else {
          errUl.classList.add("hidden");
        }

        const warnUl = mount.querySelector("#cdng-val-warnings");
        if ((d.warnings || []).length) {
          warnUl.innerHTML = d.warnings.slice(0, 10).map((w) => `<li>${escapeHtml(w)}</li>`).join("");
          warnUl.classList.remove("hidden");
        } else {
          warnUl.classList.add("hidden");
        }

        const vBody = mount.querySelector("#cdng-val-tbody");
        vBody.innerHTML = "";
        for (const f of (d.frames || []).slice(0, 25)) {
          const tr = document.createElement("tr");
          tr.innerHTML = `
            <td class="mono-quiet">${escapeHtml(f.frame)}</td>
            <td><strong>${escapeHtml(f.file)}</strong></td>
            <td class="mono-quiet">${escapeHtml(f.tags_count)}</td>
            <td class="mono-quiet">${escapeHtml(f.timecode)}</td>
            <td class="mono-quiet">${escapeHtml(f.timecode_bcd_hex)}</td>
          `;
          vBody.appendChild(tr);
        }
        cdngStatusEl.textContent = passed
          ? `Verified ${d.frame_count} CinemaDNG 1.4 frame(s) (${d.resolution} @ ${d.fps_label || d.fps_num + "/" + d.fps_den} fps)`
          : `Validation reported ${(d.errors || []).length} issue(s).`;
      } catch (err) {
        cdngStatusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    }

    mount.querySelector("#cdng-val-btn").addEventListener("click", () => void runCdngValidate());

    mount.querySelector("#cdng-pkg-btn").addEventListener("click", async () => {
      const inputDir = (mount.querySelector("#cdng-pkg-in").value || "").trim();
      const outputDir = (mount.querySelector("#cdng-pkg-out").value || "").trim();
      if (!inputDir || !outputDir) {
        cdngStatusEl.textContent = "Provide both a source .ARW folder and a destination output directory.";
        return;
      }
      const clipId = (mount.querySelector("#cdng-pkg-clip").value || "C0001").trim() || "C0001";
      const reelName = (mount.querySelector("#cdng-pkg-reel").value || "").trim() || null;
      const fps = mount.querySelector("#cdng-pkg-fps").value || "23.976";
      const startTc = (mount.querySelector("#cdng-pkg-tc").value || "").trim() || null;
      const slatePath = (mount.querySelector("#cdng-pkg-slate").value || "").trim() || null;
      const dropFrame = Boolean(mount.querySelector("#cdng-pkg-df").checked);

      cdngStatusEl.textContent = "Packaging 14-bit .ARW burst into CinemaDNG 1.4 + EDL + Resolve CSV…";
      try {
        const res = await postRawJson("/api/post-bridge/cdng-package", {
          input_dir: inputDir,
          output_dir: outputDir,
          clip_id: clipId,
          reel_name: reelName,
          fps,
          start_tc: startTc,
          drop_frame: dropFrame,
          slate_path: slatePath,
        });
        if (!res.ok || !res.data.ok) {
          throw new Error(res.data.error || `HTTP ${res.status}`);
        }
        const d = res.data;
        mount.querySelector("#cdng-pkg-results").classList.remove("hidden");
        mount.querySelector("#cdng-pm-clip").textContent = `${d.clip_id} · ${d.reel_name}`;
        mount.querySelector("#cdng-pm-frames").textContent = `${d.frame_count}f · ${d.resolution}`;
        mount.querySelector("#cdng-pm-tc").textContent = `${d.start_tc} → ${d.end_tc}`;
        const mb = (Number(d.total_dng_bytes || 0) / (1024 * 1024)).toFixed(1);
        mount.querySelector("#cdng-pm-bytes").textContent = `${mb} MB`;

        const outs = d.outputs || {};
        mount.querySelector("#cdng-pkg-outputs").innerHTML = [
          outs.clip_dir_name ? `Folder: ${outs.clip_dir_name}/` : "",
          outs.sidecar_json || "",
          outs.edl || "",
          outs.resolve_manifest_csv || "",
        ]
          .filter(Boolean)
          .map((txt) => `<span class="cdng-out-pill">${escapeHtml(txt)}</span>`)
          .join("");

        const sep = outputDir.includes("\\") ? "\\" : "/";
        lastPackagedSeqDir = `${outputDir.replace(/[\\/]+$/, "")}${sep}${outs.clip_dir_name || d.clip_id}`;
        mount.querySelector("#cdng-pkg-status").textContent = `Packaged ${d.frame_count} frame(s) cleanly (0 PII).`;
        cdngStatusEl.textContent = `Packaged ${d.clip_id} (${d.frame_count} frames, ${mb} MB) → Resolve-ready CinemaDNG 1.4`;
      } catch (err) {
        cdngStatusEl.textContent = String(err.message || err);
        if (typeof h.onError === "function") h.onError(String(err.message || err));
      }
    });

    mount.querySelector("#cdng-verify-packaged-btn").addEventListener("click", () => {
      if (!lastPackagedSeqDir) return;
      mount.querySelector("#cdng-val-dir").value = lastPackagedSeqDir;
      switchCdngTab("validate");
      void runCdngValidate(lastPackagedSeqDir);
    });

    // ── Wave 32 · 1-Click Production Camera Report & VFX Exporter Wiring ──
    const pvStatus = mount.querySelector("#w32-pv-status");

    function buildW32SourcePayload(extra) {
      const base = buildRequestPayload(extra);
      if (!state.sourceKind || state.sourceKind === "demo") {
        base.demo = true;
      }
      return base;
    }

    function updateW32SummaryMetrics(sum, tracks) {
      if (sum) {
        mount.querySelector("#w32-pv-clips").textContent = String(sum.clip_count ?? "—");
        mount.querySelector("#w32-pv-tracks").textContent = String(sum.vfx_track_count ?? "—");
        const pt = sum.peak_temp_c != null ? `${Number(sum.peak_temp_c).toFixed(1)}°C` : "—";
        const sh = Number(sum.thermal_shield_events || 0);
        mount.querySelector("#w32-pv-temp").textContent = `${pt} · ${sh}×`;
      }
      if (tracks) {
        const first = Object.values(tracks)[0];
        if (first && first.sensor_width_mm && first.sensor_height_mm) {
          mount.querySelector("#w32-pv-gate").textContent =
            `${Number(first.sensor_width_mm).toFixed(1)}×${Number(first.sensor_height_mm).toFixed(1)} mm`;
        }
        mount.querySelector("#w32-pv-tracks").textContent = String(Object.keys(tracks).length);
      }
    }

    for (const btn of mount.querySelectorAll(".w32-rep-btn")) {
      btn.addEventListener("click", async () => {
        const fmt = btn.dataset.repFmt || "html";
        pvStatus.textContent = `Generating ${fmt.toUpperCase()} Production Report…`;
        try {
          const data = await postJson("/api/post/production-report", buildW32SourcePayload({ format: fmt }));
          updateW32SummaryMetrics(data.summary, null);
          triggerDownload(data.filename, data.content, data.mime);
          pvStatus.textContent = `Exported ${data.filename} (0 PII)`;
        } catch (err) {
          pvStatus.textContent = String(err.message || err);
          if (typeof h.onError === "function") h.onError(String(err.message || err));
        }
      });
    }

    for (const btn of mount.querySelectorAll(".w32-vfx-btn")) {
      btn.addEventListener("click", async () => {
        const fmt = btn.dataset.vfxFmt || "blender_py";
        pvStatus.textContent = `Exporting VFX ${fmt === "chan" ? "Nuke .chan" : "Blender 4.x .py"}…`;
        try {
          const data = await postJson("/api/post/vfx-export", buildW32SourcePayload({ format: fmt }));
          updateW32SummaryMetrics(null, data.tracks);
          triggerDownload(data.filename, data.content, data.mime);
          pvStatus.textContent = `Exported ${data.filename} (${data.track_count} track(s), IMX710)`;
        } catch (err) {
          pvStatus.textContent = String(err.message || err);
          if (typeof h.onError === "function") h.onError(String(err.message || err));
        }
      });
    }

    return { state, runScan, runCdngValidate };
  }

  root.initPostBridgePanel = initPostBridgePanel;
})(typeof window !== "undefined" ? window : globalThis);
