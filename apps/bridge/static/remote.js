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
    activeJobAction: null,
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

  function readStoredToken() {
    try {
      return (sessionStorage.getItem(SESSION_KEY) || "").trim();
    } catch (_err) {
      return "";
    }
  }

  function writeStoredToken(token) {
    try {
      sessionStorage.setItem(SESSION_KEY, token);
    } catch (_err) {
      // Fall back gracefully to in-memory state.token
    }
  }

  function clearStoredToken() {
    try {
      sessionStorage.removeItem(SESSION_KEY);
    } catch (_err) {
      // Ignore restricted sessionStorage environments
    }
  }

  const PRINTABLE_ASCII_TOKEN_RE = /^[!-~]+$/;

  function isValidToken(token) {
    return typeof token === "string" && PRINTABLE_ASCII_TOKEN_RE.test(token);
  }

  function extractToken(raw) {
    const text = (raw || "").trim();
    if (!text) return "";
    let candidate = text;
    if (text.startsWith("a7cii-bridge://")) {
      try {
        const parsed = new URL(text);
        candidate = (parsed.searchParams.get("token") || "").trim();
      } catch (_err) {
        const m = /[?&]token=([^&\s]+)/.exec(text);
        if (!m) return "";
        try {
          candidate = decodeURIComponent(m[1]).trim();
        } catch (_decodeErr) {
          return "";
        }
      }
    }
    return isValidToken(candidate) ? candidate : "";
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
    $("remote-app").inert = true;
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
    if (inp) {
      inp.setAttribute("aria-invalid", String(Boolean(message)));
      inp.focus();
    }
  }

  function hidePairingGate() {
    const gate = $("pairing-gate");
    const err = $("gate-error");
    if (gate) gate.classList.add("hidden");
    $("remote-app").inert = false;
    if (err) {
      err.textContent = "";
      err.classList.add("hidden");
    }
  }

  function handleUnauthorized(msg) {
    state.token = "";
    clearStoredToken();
    setPollInterval(0);
    if (state.sseAbort) {
      state.sseAbort.abort();
      state.sseAbort = null;
    }
    state.activeJobId = null;
    state.activeJobAction = null;
    showPairingGate(
      msg || "This token is invalid or expired. Check the bridge terminal for the current token."
    );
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
      handleUnauthorized("This token is invalid or expired. Check the bridge terminal for the current token.");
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
    if (state.activeTab !== tabId) window.scrollTo(0, 0);
    state.activeTab = tabId;
    document.querySelectorAll(".tab-btn").forEach((btn) => {
      const active = btn.dataset.tab === tabId;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-selected", active ? "true" : "false");
      btn.tabIndex = active ? 0 : -1;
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
        const stuck = first.state === "stuck_service";
        const service = first.state === "service_mode";
        pill.dataset.led = stuck ? "crimson" : service ? "amber" : "emerald";
        text.textContent = stuck ? "Battery pull needed" : service ? "Service mode" : "USB connected";
      } else {
        pill.dataset.led = "amber";
        text.textContent = "No camera";
      }
      if (st.active_job_id && st.active_job_id !== state.activeJobId) {
        let activeAction = st.active_job_action || null;
        if (!activeAction) {
          try {
            const snap = await apiJson(`/api/jobs/${st.active_job_id}`);
            if (snap && snap.action) activeAction = snap.action;
          } catch (_snapErr) {
            // Fall through; SSE progress/done frames also carry action
          }
        }
        attachJobStream(st.active_job_id, null, activeAction);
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
      chip.textContent = "Off";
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

  const presetDescriptions = {
    flagship: "Full-frame 4K, Open Gate and cinema tools.",
    menus_only: "Keep 16:9 video. Add scopes and film looks.",
    allfps: "Record 3:2 at 24p, 30p, 60p or 120p.",
    scope_6k30p: "Shoot a wide 2.40:1 frame at 29.97p.",
    lang_english: "Use Cinema Flagship with English menus.",
  };

  function renderPresets() {
    const host = $("preset-list");
    if (!host) return;
    const focused = host.contains(document.activeElement);
    host.textContent = "";
    for (const preset of state.presets) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "preset-card";
      btn.setAttribute("role", "radio");
      btn.setAttribute("aria-checked", preset.id === state.selectedPresetId ? "true" : "false");
      btn.dataset.presetId = preset.id;
      btn.tabIndex = preset.id === state.selectedPresetId ? 0 : -1;

      const top = document.createElement("div");
      top.className = "preset-card-top";
      const name = document.createElement("span");
      name.className = "preset-name";
      name.textContent = preset.label;
      const mark = document.createElement("span");
      mark.className = "preset-mark";
      mark.setAttribute("aria-hidden", "true");
      top.append(name, mark);

      const desc = document.createElement("span");
      desc.className = "preset-desc";
      desc.textContent = presetDescriptions[preset.id] || preset.summary;
      btn.title = preset.badge || "";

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
      if (focused && btn.tabIndex === 0) btn.focus({ preventScroll: true });
    }
  }

  let summaryRequest = 0;

  async function updateApplySummary() {
    const el = $("apply-summary");
    if (!el) return;
    const current = ++summaryRequest;
    const error = $("apply-error");
    try {
      const preview = await apiJson("/api/plan", {
        method: "POST",
        body: buildCurrentPlan("selftest"),
      });
      if (current !== summaryRequest) return;
      if (preview.valid === false) {
        throw new Error(preview.errors?.join(" ") || "Check the preset and region.");
      }
      el.textContent = `${preview.family} · ${preview.total_steps} steps`;
      error.classList.add("hidden");
    } catch (err) {
      if (current !== summaryRequest) return;
      el.textContent = "Check settings";
      error.textContent = err.message;
      error.classList.remove("hidden");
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

  async function attachJobStream(jobId, onComplete, jobAction) {
    if (state.sseAbort) {
      state.sseAbort.abort();
      state.sseAbort = null;
    }
    state.activeJobId = jobId;
    state.activeJobAction = jobAction || null;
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
        handleUnauthorized("Session token invalid. Unlock again.");
        return;
      }
      if (!resp.ok || !resp.body) {
        throw new Error(`Stream error (${resp.status})`);
      }

      const reader = resp.body.getReader();
      const decoder = new TextDecoder("utf-8");
      let buffer = "";
      let currentEvent = "message";
      let sawDone = false;

      const processBlock = (block) => {
        let evName = "message";
        let dataStr = "";
        for (const rawLine of block.split("\n")) {
          if (rawLine.startsWith("event:")) {
            evName = rawLine.slice(6).trim();
          } else if (rawLine.startsWith("data:")) {
            dataStr += rawLine.slice(5).trim();
          }
        }
        if (!dataStr) return;
        currentEvent = evName;
        let payload = {};
        try {
          payload = JSON.parse(dataStr);
        } catch (_err) {
          if (currentEvent === "done") {
            sawDone = true;
            const prevAction = state.activeJobAction;
            const isPutback = prevAction === "putback";
            const parseLabel = isPutback ? "Recovery unverified" : "Stream ended unexpectedly";
            appendLog(`WARN  Malformed completion payload (${parseLabel}).`);
            setJobUi(parseLabel, 0, 1, "crimson", false);
            state.activeJobId = null;
            state.activeJobAction = null;
            if (typeof onComplete === "function") {
              onComplete({
                action: prevAction,
                status: "failed",
                error: parseLabel,
                recovery_status: isPutback ? "unverified" : null,
                recovery_label: isPutback ? "Recovery unverified" : null,
              });
            }
          }
          return;
        }
        if (currentEvent === "log" && payload.line) {
          appendLog(payload.line);
        } else if (currentEvent === "progress") {
          if (payload.action) state.activeJobAction = payload.action;
          const action = payload.action || state.activeJobAction;
          const isPutback = action === "putback" || payload.recovery_status != null;
          const running = payload.status === "running";
          let led;
          let label = payload.label || "Running...";
          if (isPutback && !running) {
            if (payload.status === "succeeded" && payload.recovery_status === "restored") {
              led = "emerald";
              label = "Restored";
            } else {
              led = payload.status === "cancelled" ? "amber" : "crimson";
              label = "Recovery unverified";
            }
          } else {
            led =
              payload.status === "succeeded"
                ? "emerald"
                : payload.status === "failed"
                  ? "crimson"
                  : "amber";
          }
          setJobUi(label, payload.step || 0, payload.total_steps || 1, led, running);
        } else if (currentEvent === "done") {
          sawDone = true;
          if (payload.action) state.activeJobAction = payload.action;
          const action = payload.action || state.activeJobAction;
          const isPutback = action === "putback" || payload.recovery_status != null;
          let led;
          let msg;
          if (isPutback) {
            if (payload.status === "succeeded" && payload.recovery_status === "restored") {
              led = "emerald";
              msg = "Restored";
            } else if (payload.status === "cancelled") {
              led = "amber";
              msg = "Recovery unverified";
            } else {
              led = "crimson";
              msg = "Recovery unverified";
            }
          } else {
            const ok = payload.status === "succeeded";
            led = ok ? "emerald" : payload.status === "cancelled" ? "amber" : "crimson";
            if (ok) {
              msg =
                action === "putback-selftest" || action === "selftest" || action === "telemetry-selftest"
                  ? "Simulation passed (0 USB writes)"
                  : "Completed cleanly";
            } else {
              msg = payload.error || `Finished (${payload.status})`;
            }
          }
          setJobUi(msg, 1, 1, led, false);
          state.activeJobId = null;
          state.activeJobAction = null;
          if (typeof onComplete === "function") onComplete(payload);
        }
      };

      while (true) {
        const { value, done } = await reader.read();
        if (done) {
          buffer += decoder.decode();
          break;
        }
        buffer += decoder.decode(value, { stream: true });
        let idx;
        while ((idx = buffer.indexOf("\n\n")) !== -1) {
          const block = buffer.slice(0, idx);
          buffer = buffer.slice(idx + 2);
          processBlock(block);
        }
      }
      if (buffer.trim()) {
        processBlock(buffer);
      }
      if (!sawDone) {
        const prevAction = state.activeJobAction;
        const isPutback = prevAction === "putback";
        const eofLabel = isPutback ? "Recovery unverified" : "Stream ended unexpectedly";
        appendLog(`WARN  Log stream ended before completion (${eofLabel}).`);
        setJobUi(eofLabel, 0, 1, isPutback ? "crimson" : "amber", false);
        state.activeJobId = null;
        state.activeJobAction = null;
        if (typeof onComplete === "function") {
          onComplete({
            action: prevAction,
            status: "failed",
            error: eofLabel,
            recovery_status: isPutback ? "unverified" : null,
            recovery_label: isPutback ? "Recovery unverified" : null,
          });
        }
      }
    } catch (err) {
      if (err && err.name === "AbortError") return;
      const prevAction = state.activeJobAction;
      const isPutback = prevAction === "putback";
      appendLog(`WARN  Log stream interrupted: ${err.message}`);
      const interruptedLabel = isPutback ? "Recovery unverified" : "Stream ended unexpectedly";
      setJobUi(interruptedLabel, 0, 1, isPutback ? "crimson" : "amber", false);
      state.activeJobId = null;
      state.activeJobAction = null;
      if (typeof onComplete === "function") {
        onComplete({
          action: prevAction,
          status: "failed",
          error: interruptedLabel,
          recovery_status: isPutback ? "unverified" : null,
          recovery_label: isPutback ? "Recovery unverified" : null,
        });
      }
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
      await attachJobStream(job.job_id, null, job.action || action);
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
      await attachJobStream(
        job.job_id,
        null,
        job.action || (state.usbConnected ? "telemetry" : "telemetry-selftest")
      );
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
        handleUnauthorized("Session token invalid. Unlock again.");
        return;
      }
      if (!imgResp.ok) return;
      const blob = await imgResp.blob();
      if (state.vfObjectUrl) URL.revokeObjectURL(state.vfObjectUrl);
      state.vfBlob = blob;
      state.vfObjectUrl = URL.createObjectURL(blob);
      const img = $("vf-img");
      if (img) img.src = state.vfObjectUrl;
      $("btn-save-png").disabled = false;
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
      btn.tabIndex = active ? 0 : -1;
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
      btn.tabIndex = active ? 0 : -1;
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
    const focused = grid.contains(document.activeElement);
    grid.textContent = "";
    for (const lut of state.luts) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "lut-card";
      btn.setAttribute("role", "radio");
      const checked = !state.uploadedCube && state.selectedLutId === lut.id;
      btn.setAttribute("aria-checked", checked ? "true" : "false");
      btn.tabIndex = checked || (state.uploadedCube && lut === state.luts[0]) ? 0 : -1;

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
      if (focused && checked) btn.focus({ preventScroll: true });
    }
  }

  function renderSlots() {
    const grid = $("slot-grid");
    if (!grid) return;
    const focused = grid.contains(document.activeElement);
    grid.textContent = "";
    for (let slot = 1; slot <= 16; slot += 1) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "slot-btn tabular";
      btn.setAttribute("role", "radio");
      btn.setAttribute("aria-checked", slot === state.selectedSlot ? "true" : "false");
      btn.tabIndex = slot === state.selectedSlot ? 0 : -1;
      btn.textContent = String(slot).padStart(2, "0");
      btn.addEventListener("click", () => {
        state.selectedSlot = slot;
        renderSlots();
        updatePushButton();
      });
      grid.appendChild(btn);
      if (focused && btn.tabIndex === 0) btn.focus({ preventScroll: true });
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
    btn.textContent = $("toggle-lut-usb").checked
      ? `Push ${srcName} to slot ${padded} over USB`
      : `Check ${srcName} offline`;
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
    const slot = String(body.slot).padStart(2, "0");
    const action = body.usb_send ? `Sending to camera slot ${slot}` : "Checking the LUT offline";
    setLutFeedback(action + "…", "info");
    try {
      const job = await apiJson("/api/remote/lut-push", { method: "POST", body });
      resetLog(`> ${action}…`);
      await attachJobStream(
        job.job_id,
        (done) => {
          if (done.status === "succeeded") {
            setLutFeedback(body.usb_send ? `Loaded into camera slot ${slot}.` : "LUT check passed. Nothing sent to the camera.", "ok");
          } else {
            setLutFeedback(done.error || (body.usb_send ? "LUT push failed." : "LUT check failed."), "error");
          }
        },
        job.action || (body.usb_send ? "lut-push" : "lut-dry-run")
      );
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
    const plan = buildCurrentPlan("selftest");
    delete plan.action;
    const mode = plan.mode || "multi";
    const pal = Boolean(plan.pal);
    switchTab("apply");
    resetLog(live ? "> Running Safe Put-Back (restore stock RAM)..." : "> Verifying Safe Put-Back plan...");
    openLogDrawer();
    try {
      const body = { mode, pal, live: Boolean(live), plan };
      if (preset && preset.id) {
        body.preset_id = preset.id;
      }
      const job = await apiJson("/api/remote/putback", {
        method: "POST",
        body,
      });
      await attachJobStream(job.job_id, null, job.action || (live ? "putback" : "putback-selftest"));
    } catch (err) {
      appendLog(`FAIL  ${err.message}`);
      setJobUi(live ? "Recovery unverified" : err.message, 0, 1, "crimson", false);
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
    const raw = (inp ? inp.value : "").trim();
    if (!raw) {
      showPairingGate("Enter the pairing token from the bridge terminal.");
      return;
    }
    const token = extractToken(raw);
    if (!isValidToken(token)) {
      showPairingGate("Invalid pairing token format. Copy the printable ASCII token from the bridge terminal.");
      return;
    }
    const btn = $("btn-unlock");
    if (btn) btn.disabled = true;
    state.token = token;
    try {
      await apiJson("/api/status");
      writeStoredToken(token);
      if (inp) inp.value = "";
      hidePairingGate();
      $("usb-pill").focus();
      await bootstrapRemote();
    } catch (err) {
      state.token = "";
      clearStoredToken();
      showPairingGate(err.message || "Invalid Pairing Token.");
    } finally {
      if (btn) btn.disabled = false;
    }
  }

  // Arrow keys move within a single group. Re-read it after a selection
  // because preset, LUT and slot controls are rendered again on change.
  function wireChoiceKeys(group, selector) {
    const choices = () => Array.from(group.querySelectorAll(selector));
    const sync = () => {
      const items = choices();
      const active = items.find((item) => item.matches('[aria-selected="true"], [aria-checked="true"]')) || items[0];
      items.forEach((item) => { item.tabIndex = item === active ? 0 : -1; });
      return active;
    };
    sync();
    group.addEventListener("keydown", (event) => {
      if (event.altKey || event.metaKey || event.ctrlKey) return;
      const items = choices();
      const index = items.indexOf(event.target);
      if (index < 0) return;
      let next;
      switch (event.key) {
        case "Home": next = 0; break;
        case "End": next = items.length - 1; break;
        case "ArrowRight":
        case "ArrowDown": next = (index + 1) % items.length; break;
        case "ArrowLeft":
        case "ArrowUp": next = (index + items.length - 1) % items.length; break;
        default: return;
      }
      event.preventDefault();
      items[next].click();
      sync()?.focus();
    });
  }

  function wireEvents() {
    document.querySelectorAll(".tab-btn").forEach((btn) => {
      btn.addEventListener("click", () => switchTab(btn.dataset.tab));
    });
    document.querySelectorAll('[role="radiogroup"]').forEach((group) => wireChoiceKeys(group, '[role="radio"]'));
    wireChoiceKeys(document.querySelector(".bottom-tabs"), ".tab-btn");

    $("pairing-form")?.addEventListener("submit", handleUnlockSubmit);
    $("usb-pill")?.addEventListener("click", () => refreshStatus());
    $("btn-lock")?.addEventListener("click", () => {
      clearStoredToken();
      state.token = "";
      setPollInterval(0);
      if (state.sseAbort) {
        state.sseAbort.abort();
        state.sseAbort = null;
      }
      state.activeJobId = null;
      state.activeJobAction = null;
      if (state.vfObjectUrl) {
        URL.revokeObjectURL(state.vfObjectUrl);
        state.vfObjectUrl = null;
      }
      state.vfBlob = null;
      const vfImg = $("vf-img");
      if (vfImg) vfImg.removeAttribute("src");
      const savePngBtn = $("btn-save-png");
      if (savePngBtn) savePngBtn.disabled = true;
      resetLog("");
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
    $("toggle-lut-usb").addEventListener("change", updatePushButton);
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
      writeStoredToken(metaToken);
      hidePairingGate();
      bootstrapRemote();
      return;
    }

    const stored = readStoredToken();
    if (isValidToken(stored)) {
      state.token = stored;
      hidePairingGate();
      bootstrapRemote();
      return;
    }
    if (stored) {
      clearStoredToken();
    }

    showPairingGate("");
  }

  document.addEventListener("DOMContentLoaded", init);
})();
