/* Project a7C II — Wireless Director's Remote Client (v31.0)
 * Pure ES2020 zero-CDN browser script.
 * Security: stores token strictly in sessionStorage (never URL query strings or localStorage),
 * sends Authorization: Bearer + X-Bridge-Token headers on every /api/* request & fetch-SSE stream.
 */
"use strict";

(() => {
  const SESSION_KEY = "a7cii_bridge_token";
  const MAX_CUBE_BYTES = 2 * 1024 * 1024;

  const state = {
    token: "",
    lanMode: false,
    activeTab: "apply",
    presets: [],
    selectedPresetId: "flagship",
    luts: [],
    selectedLutId: "kodak_2383_d65",
    uploadedCube: null,
    selectedSlot: 1,
    activeJobId: null,
    sseAbort: null,
    vfObjectUrl: null,
    vfBlob: null,
    pollTimer: null,
    pollIntervalMs: 0,
    grabInFlight: false,
    usbConnected: false,
  };

  const $ = (id) => document.getElementById(id);

  function readMeta(name) {
    const el = document.querySelector(`meta[name="${name}"]`);
    return el ? (el.getAttribute("content") || "").trim() : "";
  }

  function extractToken(raw) {
    const text = (raw || "").trim();
    if (!text) return "";
    if (text.startsWith("a7cii-bridge://")) {
      try {
        const parsed = new URL(text);
        return (parsed.searchParams.get("token") || "").trim();
      } catch (_err) {
        const m = /[?&]token=([^&\s]+)/.exec(text);
        return m ? decodeURIComponent(m[1]).trim() : "";
      }
    }
    return text;
  }

  function authHeaders(extra) {
    const headers = Object.assign({}, extra || {});
    if (state.token) {
      headers["Authorization"] = `Bearer ${state.token}`;
      headers["X-Bridge-Token"] = state.token;
    }
    return headers;
  }

  function showPairingGate(message) {
    const gate = $("pairing-gate");
    const err = $("gate-error");
    if (gate) gate.classList.remove("hidden");
    if (err) {
      if (message) {
        err.textContent = message;
        err.classList.remove("hidden");
      } else {
        err.textContent = "";
        err.classList.add("hidden");
      }
    }
    const inp = $("pairing-token-input");
    if (inp) inp.focus();
  }

  function hidePairingGate() {
    const gate = $("pairing-gate");
    const err = $("gate-error");
    if (gate) gate.classList.add("hidden");
    if (err) {
      err.textContent = "";
      err.classList.add("hidden");
    }
  }

  async function apiJson(path, options) {
    const opts = Object.assign({ method: "GET" }, options || {});
    const headers = authHeaders(opts.headers);
    if (opts.body && typeof opts.body !== "string") {
      headers["Content-Type"] = "application/json";
      opts.body = JSON.stringify(opts.body);
    }
    opts.headers = headers;
    const resp = await fetch(path, opts);
    let data = {};
    try {
      data = await resp.json();
    } catch (_err) {
      data = {};
    }
    if (resp.status === 401) {
      sessionStorage.removeItem(SESSION_KEY);
      state.token = "";
      showPairingGate("Session token invalid or expired. Enter Pairing Token.");
      throw new Error(data.error || "Unauthorized");
    }
    if (resp.status === 429) {
      const retry = resp.headers.get("Retry-After") || "60";
      throw new Error(`Too many attempts. Retry in ${retry}s.`);
    }
    if (!resp.ok) {
      const details = Array.isArray(data.details) && data.details.length ? ` ${data.details.join(" ")}` : "";
      throw new Error((data.error || `Request failed (${resp.status})`) + details);
    }
    return data;
  }

  // ── Tabs ─────────────────────────────────────────────────────────────────

  function switchTab(tabId) {
    state.activeTab = tabId;
    document.querySelectorAll(".tab-btn").forEach((btn) => {
      const active = btn.dataset.tab === tabId;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-selected", active ? "true" : "false");
    });
    document.querySelectorAll(".tab-panel").forEach((panel) => {
      const active = panel.id === `panel-${tabId}`;
      panel.classList.toggle("active", active);
      panel.hidden = !active;
    });
    if (tabId === "live") {
      loadLatestFrame();
    } else {
      setPollInterval(0);
    }
    if (tabId === "slate") {
      loadVitals();
    }
  }

  // ── Status & Auto-Restore Watch ──────────────────────────────────────────

  async function refreshStatus() {
    const pill = $("usb-pill");
    const text = $("usb-pill-text");
    try {
      const st = await apiJson("/api/status");
      const cams = Array.isArray(st.cameras) ? st.cameras : [];
      state.usbConnected = cams.length > 0;
      if (cams.length > 0) {
        const first = cams[0];
        const tag = first.state === "service_mode" ? "Service" : "Ver. 2.01";
        pill.dataset.led = "emerald";
        text.textContent = `${st.target_model || "ILCE-7CM2"} · ${tag}`;
      } else {
        pill.dataset.led = "amber";
        text.textContent = `${st.target_model || "ILCE-7CM2"} · Standby`;
      }
      if (st.active_job_id && st.active_job_id !== state.activeJobId) {
        attachJobStream(st.active_job_id);
      }
      await refreshWatchStatus();
    } catch (_err) {
      if (pill && text) {
        pill.dataset.led = "crimson";
        text.textContent = "Bridge Offline";
      }
    }
  }

  async function refreshWatchStatus() {
    try {
      const w = await apiJson("/api/remote/watch");
      renderWatchState(w);
    } catch (_err) {
      // Ignore transient poll errors
    }
  }

  function renderWatchState(w) {
    const toggle = $("toggle-watch");
    const chip = $("watch-state-pill");
    if (!toggle || !chip) return;
    if (!w.available) {
      toggle.checked = false;
      toggle.disabled = true;
      chip.dataset.state = "idle";
      chip.textContent = "Unavailable";
      return;
    }
    toggle.disabled = false;
    toggle.checked = Boolean(w.enabled);
    if (w.enabled) {
      chip.dataset.state = "active";
      chip.textContent = w.state ? String(w.state).toUpperCase() : "ARMED";
    } else {
      chip.dataset.state = "idle";
      chip.textContent = "Standby";
    }
  }

  async function toggleAutoRestoreWatch(enabled) {
    try {
      const res = await apiJson("/api/remote/watch", {
        method: "POST",
        body: { enabled: Boolean(enabled) },
      });
      renderWatchState(res);
    } catch (err) {
      appendLog(`WARN  Auto-Restore toggle failed: ${err.message}`);
      await refreshWatchStatus();
    }
  }

  // ── Apply Tab: Presets & Plan ────────────────────────────────────────────

  async function loadPresets() {
    const data = await apiJson("/api/remote/presets");
    state.presets = Array.isArray(data.presets) ? data.presets : [];
    renderPresets();
    updateApplySummary();
  }

  function getSelectedPreset() {
    return state.presets.find((p) => p.id === state.selectedPresetId) || state.presets[0] || null;
  }

  function buildCurrentPlan(action) {
    const preset = getSelectedPreset();
    const base = preset ? Object.assign({}, preset.plan) : { mode: "multi", lab_ff60p_2f: true };
    const wakeToggle = $("toggle-wake-heal");
    const palToggle = $("toggle-pal");
    base.wake_heal = wakeToggle ? Boolean(wakeToggle.checked) : true;
    base.pal = palToggle ? Boolean(palToggle.checked) : false;
    if (base.pal && base.lab_ff60p_2f) {
      // PAL Flagship uses Gate 1 baseline for Wake-Heal parity
      delete base.lab_ff60p_2f;
    }
    base.action = action;
    return base;
  }

  function renderPresets() {
    const host = $("preset-list");
    if (!host) return;
    host.textContent = "";
    for (const preset of state.presets) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "preset-card";
      btn.setAttribute("role", "radio");
      btn.setAttribute("aria-checked", preset.id === state.selectedPresetId ? "true" : "false");
      btn.dataset.presetId = preset.id;

      const top = document.createElement("div");
      top.className = "preset-card-top";
      const name = document.createElement("span");
      name.className = "preset-name";
      name.textContent = preset.label;
      const badge = document.createElement("span");
      badge.className = "preset-badge";
      badge.textContent = preset.badge;
      top.append(name, badge);

      const desc = document.createElement("span");
      desc.className = "preset-desc";
      desc.textContent = preset.summary;

      btn.append(top, desc);
      btn.addEventListener("click", () => {
        state.selectedPresetId = preset.id;
        const wakeEl = $("toggle-wake-heal");
        const palEl = $("toggle-pal");
        if (wakeEl && typeof preset.plan.wake_heal === "boolean") {
          wakeEl.checked = preset.plan.wake_heal;
        }
        if (palEl && preset.plan.lab_6k30p_scope) {
          palEl.checked = false;
        }
        renderPresets();
        updateApplySummary();
      });
      host.appendChild(btn);
    }
  }

  async function updateApplySummary() {
    const el = $("apply-summary");
    if (!el) return;
    try {
      const preview = await apiJson("/api/plan", {
        method: "POST",
        body: buildCurrentPlan("selftest"),
      });
      const wh = preview.wake_heal_active ? "Wake-Heal on" : "Wake-Heal off";
      el.textContent = `${preview.family} · ${preview.total_steps} steps · ${wh}`;
    } catch (err) {
      el.textContent = err.message;
    }
  }

  // ── Live Authenticated Fetch-SSE Log Stream ──────────────────────────────

  function setJobUi(label, step, total, ledState, running) {
    const lbl = $("job-label");
    const cnt = $("job-counter");
    const dot = $("job-dot");
    const prog = $("job-progress");
    const cancelBtn = $("btn-job-cancel");
    if (lbl) lbl.textContent = label;
    if (cnt) cnt.textContent = `${step} / ${total}`;
    if (dot) dot.dataset.led = ledState;
    if (prog) {
      const pct = total > 0 ? Math.max(0, Math.min(100, Math.round((step / total) * 100))) : 0;
      prog.value = pct;
    }
    if (cancelBtn) cancelBtn.classList.toggle("hidden", !running);
  }

  function resetLog(headerText) {
    const logEl = $("job-log");
    if (logEl) logEl.textContent = headerText ? `${headerText}\n` : "";
  }

  function appendLog(line) {
    const logEl = $("job-log");
    if (!logEl) return;
    logEl.textContent += `${line}\n`;
    logEl.scrollTop = logEl.scrollHeight;
  }

  function openLogDrawer() {
    const drawer = $("sse-drawer");
    if (drawer) drawer.open = true;
  }

  async function attachJobStream(jobId, onComplete) {
    if (state.sseAbort) {
      state.sseAbort.abort();
      state.sseAbort = null;
    }
    state.activeJobId = jobId;
    const ctrl = new AbortController();
    state.sseAbort = ctrl;
    openLogDrawer();
    setJobUi("Running job...", 0, 1, "amber", true);

    try {
      const resp = await fetch(`/api/jobs/${jobId}/events`, {
        method: "GET",
        headers: authHeaders({ Accept: "text/event-stream" }),
        signal: ctrl.signal,
      });
      if (resp.status === 401) {
        showPairingGate("Session token invalid. Unlock again.");
        return;
      }
      if (!resp.ok || !resp.body) {
        throw new Error(`Stream error (${resp.status})`);
      }

      const reader = resp.body.getReader();
      const decoder = new TextDecoder("utf-8");
      let buffer = "";
      let currentEvent = "message";

      while (true) {
        const { value, done } = await reader.read();
        if (done) break;
        buffer += decoder.decode(value, { stream: true });
        let idx;
        while ((idx = buffer.indexOf("\n\n")) !== -1) {
          const block = buffer.slice(0, idx);
          buffer = buffer.slice(idx + 2);
          let evName = "message";
          let dataStr = "";
          for (const rawLine of block.split("\n")) {
            if (rawLine.startsWith("event:")) {
              evName = rawLine.slice(6).trim();
            } else if (rawLine.startsWith("data:")) {
              dataStr += rawLine.slice(5).trim();
            }
          }
          if (!dataStr) continue;
          currentEvent = evName;
          let payload = {};
          try {
            payload = JSON.parse(dataStr);
          } catch (_err) {
            continue;
          }
          if (currentEvent === "log" && payload.line) {
            appendLog(payload.line);
          } else if (currentEvent === "progress") {
            const running = payload.status === "running";
            const led =
              payload.status === "succeeded"
                ? "emerald"
                : payload.status === "failed"
                  ? "crimson"
                  : "amber";
            setJobUi(payload.label || "Running...", payload.step || 0, payload.total_steps || 1, led, running);
          } else if (currentEvent === "done") {
            const ok = payload.status === "succeeded";
            const led = ok ? "emerald" : payload.status === "cancelled" ? "amber" : "crimson";
            const msg = ok ? "Completed cleanly" : payload.error || `Finished (${payload.status})`;
            setJobUi(msg, 1, 1, led, false);
            state.activeJobId = null;
            if (typeof onComplete === "function") onComplete(payload);
          }
        }
      }
    } catch (err) {
      if (err && err.name === "AbortError") return;
      appendLog(`WARN  Log stream interrupted: ${err.message}`);
      setJobUi("Stream closed", 0, 1, "amber", false);
      state.activeJobId = null;
    }
  }

  async function launchSuiteAction(action) {
    resetLog(`> Launching ${action}...`);
    openLogDrawer();
    try {
      const job = await apiJson("/api/jobs", {
        method: "POST",
        body: buildCurrentPlan(action),
      });
      await attachJobStream(job.job_id);
    } catch (err) {
      appendLog(`FAIL  ${err.message}`);
      setJobUi(err.message, 0, 1, "crimson", false);
    }
  }

  async function launchTelemetry() {
    resetLog("> Reading camera telemetry (read-only)...");
    openLogDrawer();
    const palEl = $("toggle-pal");
    try {
      const job = await apiJson("/api/remote/telemetry", {
        method: "POST",
        body: { pal: Boolean(palEl && palEl.checked), live: Boolean(state.usbConnected) },
      });
      await attachJobStream(job.job_id);
    } catch (err) {
      appendLog(`FAIL  ${err.message}`);
      setJobUi(err.message, 0, 1, "crimson", false);
    }
  }

  async function cancelActiveJob() {
    if (!state.activeJobId) return;
    try {
      await apiJson(`/api/jobs/${state.activeJobId}/cancel`, { method: "POST", body: {} });
      appendLog("INFO  Cancel requested.");
    } catch (err) {
      appendLog(`WARN  Cancel error: ${err.message}`);
    }
  }

  // ── Live Viewfinder Tab ──────────────────────────────────────────────────

  async function loadLatestFrame() {
    try {
      const [imgResp, meta] = await Promise.all([
        fetch("/api/remote/screen-grab/latest", { headers: authHeaders() }),
        apiJson("/api/remote/screen-grab/meta"),
      ]);
      if (imgResp.status === 401) {
        showPairingGate("Session token invalid. Unlock again.");
        return;
      }
      if (!imgResp.ok) return;
      const blob = await imgResp.blob();
      if (state.vfObjectUrl) URL.revokeObjectURL(state.vfObjectUrl);
      state.vfBlob = blob;
      state.vfObjectUrl = URL.createObjectURL(blob);
      const img = $("vf-img");
      if (img) img.src = state.vfObjectUrl;
      const metaEl = $("vf-meta");
      if (metaEl) {
        const w = meta.width || 640;
        const h = meta.height || 480;
        metaEl.textContent = `${w}×${h} · ${meta.source || "preview"}`;
      }
    } catch (_err) {
      // Quiet retry on next manual tap / poll tick
    }
  }

  async function grabFrame() {
    if (state.grabInFlight) return;
    state.grabInFlight = true;
    const liveEl = $("toggle-grab-live");
    const btn = $("btn-grab-frame");
    if (btn) btn.disabled = true;
    try {
      const job = await apiJson("/api/remote/screen-grab", {
        method: "POST",
        body: { live: Boolean(liveEl && liveEl.checked) },
      });
      // Poll briefly for job completion then refresh PNG blob
      for (let i = 0; i < 60; i += 1) {
        const snap = await apiJson(`/api/jobs/${job.job_id}`);
        if (snap.status !== "running") break;
        await new Promise((r) => setTimeout(r, 150));
      }
      await loadLatestFrame();
    } catch (err) {
      const metaEl = $("vf-meta");
      if (metaEl) metaEl.textContent = err.message;
    } finally {
      state.grabInFlight = false;
      if (btn) btn.disabled = false;
    }
  }

  function setAnamorphicAspect(ratio) {
    const box = $("vf-frame-box");
    if (box) box.dataset.aspect = ratio;
    document.querySelectorAll("#aspect-group .seg-btn").forEach((btn) => {
      const active = btn.dataset.aspect === ratio;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-checked", active ? "true" : "false");
    });
  }

  function setPollInterval(ms) {
    state.pollIntervalMs = ms;
    if (state.pollTimer) {
      clearInterval(state.pollTimer);
      state.pollTimer = null;
    }
    document.querySelectorAll("#poll-group .seg-btn").forEach((btn) => {
      const active = Number(btn.dataset.poll) === ms;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-checked", active ? "true" : "false");
    });
    if (ms > 0) {
      state.pollTimer = setInterval(() => {
        if (state.activeTab === "live" && !document.hidden) {
          grabFrame();
        }
      }, ms);
    }
  }

  function saveCurrentPng() {
    if (!state.vfBlob) return;
    const url = URL.createObjectURL(state.vfBlob);
    const a = document.createElement("a");
    const stamp = new Date().toISOString().replace(/[:.]/g, "-").slice(0, 19);
    a.href = url;
    a.download = `a7cii_viewfinder_${stamp}.png`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  // ── LUTs Tab ─────────────────────────────────────────────────────────────

  async function loadLuts() {
    const data = await apiJson("/api/remote/luts");
    state.luts = Array.isArray(data.luts) ? data.luts : [];
    renderLuts();
    renderSlots();
    updatePushButton();
  }

  function renderLuts() {
    const grid = $("lut-grid");
    if (!grid) return;
    grid.textContent = "";
    for (const lut of state.luts) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "lut-card";
      btn.setAttribute("role", "radio");
      const checked = !state.uploadedCube && state.selectedLutId === lut.id;
      btn.setAttribute("aria-checked", checked ? "true" : "false");

      const head = document.createElement("div");
      head.className = "lut-card-head";
      const sw = document.createElement("span");
      sw.className = "lut-swatch";
      sw.dataset.tone = lut.tone || "amber";
      const nm = document.createElement("span");
      nm.className = "lut-name";
      nm.textContent = lut.label;
      head.append(sw, nm);

      const cat = document.createElement("span");
      cat.className = "lut-cat";
      cat.textContent = lut.category;

      btn.append(head, cat);
      btn.addEventListener("click", () => {
        state.uploadedCube = null;
        state.selectedLutId = lut.id;
        const st = $("cube-file-status");
        if (st) st.textContent = "17³ or 33³ · max 2 MB";
        renderLuts();
        updatePushButton();
      });
      grid.appendChild(btn);
    }
  }

  function renderSlots() {
    const grid = $("slot-grid");
    if (!grid) return;
    grid.textContent = "";
    for (let slot = 1; slot <= 16; slot += 1) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "slot-btn tabular";
      btn.setAttribute("role", "radio");
      btn.setAttribute("aria-checked", slot === state.selectedSlot ? "true" : "false");
      btn.textContent = String(slot).padStart(2, "0");
      btn.addEventListener("click", () => {
        state.selectedSlot = slot;
        renderSlots();
        updatePushButton();
      });
      grid.appendChild(btn);
    }
  }

  function updatePushButton() {
    const padded = String(state.selectedSlot).padStart(2, "0");
    const slotLabel = $("slot-selected-label");
    if (slotLabel) slotLabel.textContent = `Slot ${padded}`;
    const btn = $("btn-push-lut");
    if (!btn) return;
    const srcName = state.uploadedCube
      ? state.uploadedCube.filename
      : (state.luts.find((l) => l.id === state.selectedLutId)?.label || "LUT");
    btn.textContent = `Push ${srcName} → Slot ${padded}`;
  }

  function setLutFeedback(text, kind) {
    const el = $("lut-feedback");
    if (!el) return;
    if (!text) {
      el.classList.add("hidden");
      return;
    }
    el.textContent = text;
    el.dataset.kind = kind || "info";
    el.classList.remove("hidden");
  }

  async function handleCubeFileSelect(file) {
    if (!file) return;
    if (file.size > MAX_CUBE_BYTES) {
      setLutFeedback("File exceeds strict 2 MB upload limit.", "error");
      return;
    }
    const text = await file.text();
    state.uploadedCube = { filename: file.name, cube_text: text, size: file.size };
    const st = $("cube-file-status");
    if (st) st.textContent = `${file.name} (${Math.round(file.size / 1024)} KB)`;
    setLutFeedback("", "info");
    renderLuts();
    updatePushButton();
  }

  async function pushSelectedLut() {
    const usbEl = $("toggle-lut-usb");
    const body = {
      slot: state.selectedSlot,
      go: true,
      disp_lut: true,
      usb_send: Boolean(usbEl && usbEl.checked),
    };
    if (state.uploadedCube) {
      body.cube_text = state.uploadedCube.cube_text;
      body.filename = state.uploadedCube.filename;
    } else {
      body.lut_id = state.selectedLutId;
    }
    setLutFeedback("Pushing 3D LUT to volatile camera RAM...", "info");
    try {
      const job = await apiJson("/api/remote/lut-push", { method: "POST", body });
      resetLog(`> MLUT push to Slot ${String(state.selectedSlot).padStart(2, "0")}...`);
      await attachJobStream(job.job_id, (done) => {
        if (done.status === "succeeded") {
          setLutFeedback(`Loaded into RAM Slot ${String(state.selectedSlot).padStart(2, "0")} (0 flash writes).`, "ok");
        } else {
          setLutFeedback(done.error || "LUT push failed.", "error");
        }
      });
    } catch (err) {
      setLutFeedback(err.message, "error");
    }
  }

  // ── Slate, Vitals & Safe Put-Back Tab ────────────────────────────────────

  async function loadSlate() {
    try {
      const s = await apiJson("/api/remote/slate");
      if ($("slate-roll")) $("slate-roll").value = s.roll || "A001";
      if ($("slate-scene")) $("slate-scene").value = s.scene || "01";
      if ($("slate-take")) $("slate-take").value = s.take || "01";
      if ($("slate-lens")) $("slate-lens").value = s.lens || "35mm T1.5";
    } catch (_err) {
      // Retain defaults
    }
  }

  async function saveSlate(ev) {
    if (ev) ev.preventDefault();
    const statusEl = $("slate-status");
    try {
      const res = await apiJson("/api/remote/slate", {
        method: "POST",
        body: {
          roll: ($("slate-roll")?.value || "").trim(),
          scene: ($("slate-scene")?.value || "").trim(),
          take: ($("slate-take")?.value || "").trim(),
          lens: ($("slate-lens")?.value || "").trim(),
        },
      });
      if (statusEl) {
        statusEl.textContent = res.sd_synced ? "Saved + SD synced" : "Saved";
      }
    } catch (err) {
      if (statusEl) statusEl.textContent = err.message;
    }
  }

  function incrementTake() {
    const inp = $("slate-take");
    if (!inp) return;
    const raw = (inp.value || "0").trim();
    const num = parseInt(raw, 10);
    if (Number.isFinite(num)) {
      inp.value = String(num + 1).padStart(Math.max(2, raw.length), "0");
    } else {
      inp.value = "01";
    }
  }

  async function loadVitals() {
    try {
      const v = await apiJson("/api/remote/vitals");
      const badge = $("vitals-badge");
      const note = $("vitals-note");
      if (!v.available || !v.summary) {
        if (badge) {
          badge.dataset.state = "idle";
          badge.textContent = "Standby";
        }
        if ($("vital-temp")) $("vital-temp").textContent = "--.-°C";
        if ($("vital-temp-sub")) $("vital-temp-sub").textContent = "Peak --.-°C";
        if ($("vital-batt")) $("vital-batt").textContent = "-.-- V";
        if ($("vital-batt-sub")) $("vital-batt-sub").textContent = "--%";
        if ($("vital-sd")) $("vital-sd").textContent = "-- min";
        if ($("vital-sd-sub")) $("vital-sd-sub").textContent = "-- GB free";
        if ($("vital-shield")) {
          $("vital-shield").textContent = "Standby";
          $("vital-shield").dataset.alert = "false";
        }
        if ($("vital-shield-sub")) $("vital-shield-sub").textContent = "48.0°C · 0 triggers";
        if (note && v.note) note.textContent = v.note;
        return;
      }

      const s = v.summary;
      if (badge) {
        badge.dataset.state = s.shield_active ? "warn" : "active";
        badge.textContent = s.shield_active ? "Shield Active" : "Logged";
      }
      const curTemp = typeof s.current_temp_c === "number" ? s.current_temp_c : s.avg_temp_c;
      if ($("vital-temp")) {
        $("vital-temp").textContent = typeof curTemp === "number" ? `${curTemp.toFixed(1)}°C` : "--.-°C";
        $("vital-temp").dataset.alert = typeof curTemp === "number" && curTemp >= 48.0 ? "true" : "false";
      }
      if ($("vital-temp-sub")) {
        const pk = typeof s.peak_temp_c === "number" ? `${s.peak_temp_c.toFixed(1)}°C` : "--.-°C";
        $("vital-temp-sub").textContent = `Peak ${pk}`;
      }
      if ($("vital-batt")) {
        $("vital-batt").textContent = typeof s.batt_v === "number" ? `${s.batt_v.toFixed(2)} V` : "-.-- V";
      }
      if ($("vital-batt-sub")) {
        $("vital-batt-sub").textContent = typeof s.batt_pct === "number" ? `${s.batt_pct}%` : "--%";
      }
      if ($("vital-sd")) {
        $("vital-sd").textContent = typeof s.est_rec_min === "number" ? `${s.est_rec_min} min` : "-- min";
      }
      if ($("vital-sd-sub")) {
        $("vital-sd-sub").textContent = typeof s.sd_free_gb === "number" ? `${s.sd_free_gb.toFixed(1)} GB free` : "-- GB free";
      }
      if ($("vital-shield")) {
        $("vital-shield").textContent = s.shield_active ? "Engaged" : "Clear";
        $("vital-shield").dataset.alert = s.shield_active ? "true" : "false";
      }
      if ($("vital-shield-sub")) {
        const eng = typeof s.shield_engage_c === "number" ? `${s.shield_engage_c.toFixed(1)}°C` : "48.0°C";
        const trig = typeof s.shield_triggers === "number" ? s.shield_triggers : 0;
        $("vital-shield-sub").textContent = `${eng} · ${trig} trigger${trig === 1 ? "" : "s"}`;
      }
      if (note) {
        const n = typeof s.samples === "number" ? s.samples : (Array.isArray(v.history) ? v.history.length : 0);
        note.textContent = `${v.camera} · Ver. ${v.firmware} · ${n} samples · 0 PII`;
      }
    } catch (_err) {
      // Ignore transient errors
    }
  }

  async function launchPutback(live) {
    const preset = getSelectedPreset();
    const mode = preset && preset.plan && preset.plan.mode ? preset.plan.mode : "multi";
    const palEl = $("toggle-pal");
    switchTab("apply");
    resetLog(live ? "> Running Safe Put-Back (restore stock RAM)..." : "> Verifying Safe Put-Back plan...");
    openLogDrawer();
    try {
      const job = await apiJson("/api/remote/putback", {
        method: "POST",
        body: { mode, pal: Boolean(palEl && palEl.checked), live: Boolean(live) },
      });
      await attachJobStream(job.job_id);
    } catch (err) {
      appendLog(`FAIL  ${err.message}`);
      setJobUi(err.message, 0, 1, "crimson", false);
    }
  }

  // ── Bootstrap & Event Wiring ─────────────────────────────────────────────

  async function bootstrapRemote() {
    await refreshStatus();
    await Promise.all([loadPresets(), loadLuts(), loadSlate(), loadVitals()]);
  }

  async function handleUnlockSubmit(ev) {
    ev.preventDefault();
    const inp = $("pairing-token-input");
    const token = extractToken(inp ? inp.value : "");
    if (!token) {
      showPairingGate("Enter the Bearer token printed by bridge_server.py.");
      return;
    }
    const btn = $("btn-unlock");
    if (btn) btn.disabled = true;
    state.token = token;
    try {
      await apiJson("/api/status");
      sessionStorage.setItem(SESSION_KEY, token);
      if (inp) inp.value = "";
      hidePairingGate();
      await bootstrapRemote();
    } catch (err) {
      state.token = "";
      sessionStorage.removeItem(SESSION_KEY);
      showPairingGate(err.message || "Invalid Pairing Token.");
    } finally {
      if (btn) btn.disabled = false;
    }
  }

  function wireEvents() {
    document.querySelectorAll(".tab-btn").forEach((btn) => {
      btn.addEventListener("click", () => switchTab(btn.dataset.tab));
    });

    $("pairing-form")?.addEventListener("submit", handleUnlockSubmit);
    $("usb-pill")?.addEventListener("click", () => refreshStatus());
    $("btn-lock")?.addEventListener("click", () => {
      sessionStorage.removeItem(SESSION_KEY);
      state.token = "";
      setPollInterval(0);
      showPairingGate("");
    });

    $("toggle-wake-heal")?.addEventListener("change", () => updateApplySummary());
    $("toggle-pal")?.addEventListener("change", () => updateApplySummary());
    $("toggle-watch")?.addEventListener("change", (ev) => toggleAutoRestoreWatch(ev.target.checked));

    $("btn-offline-check")?.addEventListener("click", () => launchSuiteAction("selftest"));
    $("btn-apply-live")?.addEventListener("click", () => launchSuiteAction("go"));
    $("btn-telemetry")?.addEventListener("click", () => launchTelemetry());
    $("btn-job-cancel")?.addEventListener("click", () => cancelActiveJob());

    $("btn-grab-frame")?.addEventListener("click", () => grabFrame());
    $("btn-save-png")?.addEventListener("click", () => saveCurrentPng());
    document.querySelectorAll("#aspect-group .seg-btn").forEach((btn) => {
      btn.addEventListener("click", () => setAnamorphicAspect(btn.dataset.aspect || "1.0"));
    });
    document.querySelectorAll("#poll-group .seg-btn").forEach((btn) => {
      btn.addEventListener("click", () => setPollInterval(Number(btn.dataset.poll) || 0));
    });

    $("cube-file-input")?.addEventListener("change", (ev) => {
      const f = ev.target.files && ev.target.files[0];
      if (f) handleCubeFileSelect(f);
    });
    $("btn-push-lut")?.addEventListener("click", () => pushSelectedLut());

    $("slate-form")?.addEventListener("submit", saveSlate);
    $("btn-take-inc")?.addEventListener("click", () => incrementTake());
    $("btn-refresh-vitals")?.addEventListener("click", () => loadVitals());
    $("btn-putback-check")?.addEventListener("click", () => launchPutback(false));
    $("btn-putback-live")?.addEventListener("click", () => launchPutback(true));
  }

  function init() {
    wireEvents();
    const metaToken = readMeta("bridge-session-token");
    state.lanMode = readMeta("bridge-lan-mode") === "true";

    if (state.lanMode) {
      $("btn-lock")?.classList.remove("hidden");
    }

    if (!state.lanMode && metaToken) {
      state.token = metaToken;
      sessionStorage.setItem(SESSION_KEY, metaToken);
      hidePairingGate();
      bootstrapRemote();
      return;
    }

    const stored = (sessionStorage.getItem(SESSION_KEY) || "").trim();
    if (stored) {
      state.token = stored;
      hidePairingGate();
      bootstrapRemote();
      return;
    }

    showPairingGate("");
  }

  document.addEventListener("DOMContentLoaded", init);
})();
