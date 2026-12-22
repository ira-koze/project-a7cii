/* Project a7C II — Cinema Lab Studio Hub Client
 * Pure vanilla ES2020 · zero external dependencies · synced live with server.py REST & SSE APIs
 */
(function () {
  "use strict";

  const SESSION_TOKEN =
    (document.querySelector('meta[name="hub-session-token"]') || {}).content || "";

  const state = {
    catalog: null,
    safety: null,
    status: null,
    activeTab: "suite",
    activePreset: "flagship",
    activeCategory: "all",
    cliShell: "powershell",
    config: {
      mode: "multi",
      pal: false,
      ff60_engine: "gate2g",
      wake_heal: true,
      pro_bitrate: false,
      hevc25: false,
      hevc30: false,
      si: false,
      si_hevc: false,
      legacy_4k: false,
      precap: false,
      disabled_modules: [],
    },
    lastPlan: null,
    activeJobId: null,
    activeSource: null,
    mlut: {
      cubeText: null,
      filename: null,
      inspection: null,
      slot: 1,
    },
    pendingConfirm: null,
  };

  const $ = (id) => document.getElementById(id);

  let toastTimer = null;
  function showToast(msg) {
    const el = $("toast");
    el.textContent = msg;
    el.classList.remove("hidden");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => el.classList.add("hidden"), 2600);
  }

  async function apiGet(url) {
    const res = await fetch(url, { cache: "no-store" });
    const data = await res.json();
    if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
    return data;
  }

  async function apiPost(url, body, auth = false) {
    const headers = { "Content-Type": "application/json" };
    if (auth) headers["X-Hub-Token"] = SESSION_TOKEN;
    const res = await fetch(url, {
      method: "POST",
      headers,
      body: JSON.stringify(body),
    });
    const data = await res.json();
    return { ok: res.ok, status: res.status, data };
  }

  function effectiveFamily() {
    const modeSpec = (state.catalog?.modes || []).find((m) => m.id === state.config.mode);
    return state.config.pal || modeSpec?.pal_only ? "PAL" : "NTSC";
  }

  function cloneConfigForApi(action = "go") {
    return {
      mode: state.config.mode,
      pal: Boolean(state.config.pal),
      ff60_engine: state.config.ff60_engine,
      wake_heal: Boolean(state.config.wake_heal),
      pro_bitrate: Boolean(state.config.pro_bitrate),
      hevc25: Boolean(state.config.hevc25),
      hevc30: Boolean(state.config.hevc30),
      si: Boolean(state.config.si),
      si_hevc: Boolean(state.config.si_hevc),
      legacy_4k: Boolean(state.config.legacy_4k),
      precap: Boolean(state.config.precap),
      disabled_modules: [...state.config.disabled_modules],
      action,
    };
  }

  /* ── CONFLICT RESOLUTION & PRESETS ──────────────────────────────────── */

  function applyPreset(presetId) {
    const preset = (state.catalog?.presets || []).find((p) => p.id === presetId);
    if (!preset) return;
    state.activePreset = presetId;
    if (presetId !== "custom" && preset.config) {
      const c = preset.config;
      const keepPal = state.config.pal;
      state.config = {
        mode: c.mode || "multi",
        pal: keepPal,
        ff60_engine: c.ff60_engine || "gate2g",
        wake_heal: Boolean(c.wake_heal),
        pro_bitrate: Boolean(c.pro_bitrate),
        hevc25: Boolean(c.hevc25),
        hevc30: Boolean(c.hevc30),
        si: Boolean(c.si),
        si_hevc: Boolean(c.si_hevc),
        legacy_4k: Boolean(c.legacy_4k),
        precap: Boolean(c.precap),
        disabled_modules: [...(c.disabled_modules || [])],
      };
      // PAL Flagship aligns Wake-Heal pool cleanly to Gate 1 unless user customizes
      if (presetId === "flagship" && keepPal && state.config.wake_heal) {
        state.config.ff60_engine = "gate1";
      }
      if (presetId === "gate1_baseline" && keepPal) {
        state.config.ff60_engine = "gate1";
      }
    }
    syncAll();
  }

  function autoResolveRegionChange(isPal) {
    state.config.pal = isPal;
    // Flip HEVC flag cleanly between NTSC 30p and PAL 25p
    if (isPal && state.config.hevc30) {
      state.config.hevc30 = false;
      state.config.hevc25 = state.config.mode !== "6.5k";
    } else if (!isPal && state.config.hevc25) {
      state.config.hevc25 = false;
      state.config.hevc30 = true;
    }
    // Exit PAL-only modes when switching back to NTSC
    const modeSpec = (state.catalog?.modes || []).find((m) => m.id === state.config.mode);
    if (!isPal && modeSpec?.pal_only) {
      state.config.mode = "multi";
    }
    if (!isPal && state.config.ff60_engine === "pal50_ff") {
      state.config.ff60_engine = "gate2g";
    }
    // Keep Wake-Heal aligned with regional CP pool if enabled
    if (state.config.wake_heal && state.config.mode === "multi") {
      state.config.ff60_engine = isPal ? "gate1" : "gate2g";
    }
  }

  function alignWakeHealPrerequisites() {
    const fam = effectiveFamily();
    state.config.mode = "multi";
    state.config.pro_bitrate = false;
    state.config.ff60_engine = fam === "PAL" ? "gate1" : "gate2g";
    const required = new Set(["xpan", "dsq", "focusmap_og", "cineei"]);
    state.config.disabled_modules = state.config.disabled_modules.filter((k) => !required.has(k));
    state.config.wake_heal = true;
    state.activePreset = "custom";
    showToast(`Aligned ${fam} prerequisites for No-Battery-Pull Wake-Heal.`);
    syncAll();
  }

  function toggleModule(key) {
    const disabled = new Set(state.config.disabled_modules);
    const currentlyEnabled = !disabled.has(key);

    if (currentlyEnabled) {
      disabled.add(key);
      // Automatic cascade resolution matching apply_a7cii_suite.py guards
      if (key === "big6" && !disabled.has("big6_pro")) {
        disabled.add("big6_pro");
        showToast("Auto-disabled Big6 Pro UX (depends on Big6 Home v2).");
      }
      if (key === "fx3" && !disabled.has("main_ctrl")) {
        disabled.add("main_ctrl");
        showToast("Auto-disabled Main Control v2 (depends on FX3 Pack v3).");
      }
      if (state.config.wake_heal && ["xpan", "dsq", "focusmap_og", "cineei"].includes(key)) {
        state.config.wake_heal = false;
        showToast("Disabled Wake-Heal (requires XPAN, De-Squeeze, Focus Map & Cine EI).");
      }
    } else {
      disabled.delete(key);
      if (key === "big6_pro" && disabled.has("big6")) {
        disabled.delete("big6");
        showToast("Auto-enabled Big6 Home v2 (required by Big6 Pro UX).");
      }
      if (key === "main_ctrl" && disabled.has("fx3")) {
        disabled.delete("fx3");
        showToast("Auto-enabled FX3 Pack v3 (required by Main Control v2).");
      }
      if (key === "sleepers" && state.config.precap) {
        state.config.precap = false;
        showToast("Auto-disabled Pre-Capture (conflicts with 14 Sleepers).");
      }
    }

    state.config.disabled_modules = [...disabled];
    state.activePreset = "custom";
    syncAll();
  }

  function selectMode(modeId) {
    state.config.mode = modeId;
    state.activePreset = "custom";
    const spec = (state.catalog?.modes || []).find((m) => m.id === modeId);
    if (spec?.pal_only) {
      state.config.pal = true;
      state.config.hevc30 = false;
      if (modeId === "6.5k") state.config.hevc25 = false;
    }
    if (modeId !== "4k" && modeId !== "menus-only") {
      state.config.pro_bitrate = false;
    }
    if (modeId === "shutter-only") {
      state.config.hevc25 = false;
      state.config.hevc30 = false;
      state.config.precap = false;
      state.config.wake_heal = false;
    }
    const eng = (state.catalog?.ff60_engines || []).find((e) => e.id === state.config.ff60_engine);
    if (eng && !eng.requires_mode.includes(modeId)) {
      state.config.ff60_engine = modeId === "multi" ? (effectiveFamily() === "PAL" ? "gate1" : "gate2g") : "stock_s35";
    }
    if (modeId !== "multi" && state.config.wake_heal) {
      state.config.wake_heal = false;
      showToast("Wake-Heal turned off (requires 6-Mode Live Open Gate).");
    }
    syncAll();
  }

  function selectFf60Engine(engineId) {
    state.config.ff60_engine = engineId;
    state.activePreset = "custom";
    const fam = effectiveFamily();
    if (state.config.wake_heal) {
      const ok = (fam === "NTSC" && engineId === "gate2g") || (fam === "PAL" && engineId === "gate1");
      if (!ok) {
        state.config.wake_heal = false;
        showToast("Wake-Heal turned off (selected FF 60p engine has no matching Wake-Heal pool).");
      }
    }
    syncAll();
  }

  /* ── RENDERING ──────────────────────────────────────────────────────── */

  function renderPresets() {
    const grid = $("preset-grid");
    grid.innerHTML = "";
    for (const p of state.catalog.presets) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "preset-card" + (state.activePreset === p.id ? " active" : "");
      btn.dataset.preset = p.id;
      btn.innerHTML = `
        <div class="preset-top">
          <span class="preset-name">${escapeHtml(p.label)}</span>
          <span class="preset-badge">${escapeHtml(p.badge)}</span>
        </div>
        <span class="preset-tagline">${escapeHtml(p.tagline)}</span>
      `;
      btn.addEventListener("click", () => applyPreset(p.id));
      grid.appendChild(btn);
    }
    const active = state.catalog.presets.find((p) => p.id === state.activePreset);
    $("active-preset-pill").textContent = active ? active.label : "Custom Build";
  }

  function renderRegion() {
    const fam = effectiveFamily();
    $("region-ntsc").classList.toggle("active", fam === "NTSC");
    $("region-ntsc").setAttribute("aria-pressed", String(fam === "NTSC"));
    $("region-pal").classList.toggle("active", fam === "PAL");
    $("region-pal").setAttribute("aria-pressed", String(fam === "PAL"));
  }

  function renderWakeHeal() {
    const card = $("wake-heal-card");
    const toggle = $("wake-heal-toggle");
    const fam = effectiveFamily();
    const requiredMissing = [];
    if (state.config.mode !== "multi") requiredMissing.push("Mode = 6-Mode Live OG");
    for (const [k, nm] of [["xpan", "XPAN"], ["dsq", "De-Squeeze"], ["focusmap_og", "Focus Map"], ["cineei", "Cine EI"]]) {
      if (state.config.disabled_modules.includes(k)) requiredMissing.push(nm);
    }
    if (fam === "NTSC" && state.config.ff60_engine !== "gate2g") requiredMissing.push("Gate 2G v2");
    if (fam === "PAL" && state.config.ff60_engine !== "gate1") requiredMissing.push("Gate 1 Baseline");

    toggle.checked = Boolean(state.config.wake_heal);
    card.dataset.active = String(Boolean(state.config.wake_heal && requiredMissing.length === 0));
    $("wake-state-label").textContent = state.config.wake_heal ? "ENABLED" : "COLD-BOOT";
    $("wake-pool-badge").textContent = fam === "NTSC" ? "NTSC Gate 2G Pool" : "PAL Gate 1 Pool";

    const bar = $("wake-prereq-bar");
    if (requiredMissing.length > 0) {
      bar.classList.remove("hidden");
      $("wake-prereq-text").textContent = `Wake-Heal needs: ${requiredMissing.join(" · ")}`;
    } else {
      bar.classList.add("hidden");
    }
  }

  function renderPipeline() {
    const fam = effectiveFamily();
    const modePills = $("mode-pills");
    modePills.innerHTML = "";
    for (const m of state.catalog.modes) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "mode-pill" + (state.config.mode === m.id ? " active" : "");
      btn.innerHTML = `<span>${escapeHtml(m.short_title)}</span><span class="pill-aspect">${escapeHtml(m.aspect)}</span>`;
      btn.addEventListener("click", () => selectMode(m.id));
      modePills.appendChild(btn);
    }
    const curMode = state.catalog.modes.find((m) => m.id === state.config.mode);
    $("mode-raster-badge").textContent = curMode ? curMode.raster : "";
    $("mode-playback-note").textContent = curMode ? curMode.playback_note : "";

    const ffGrid = $("ff60-grid");
    ffGrid.innerHTML = "";
    for (const eng of state.catalog.ff60_engines) {
      const allowed =
        state.config.mode !== "shutter-only" &&
        eng.requires_mode.includes(state.config.mode) &&
        (!eng.pal_only || fam === "PAL");
      const btn = document.createElement("button");
      btn.type = "button";
      btn.disabled = !allowed;
      btn.className = "engine-card" + (state.config.ff60_engine === eng.id ? " active" : "");
      btn.innerHTML = `
        <span class="engine-title">${escapeHtml(eng.label)}</span>
        <span class="engine-badge">${escapeHtml(eng.badge)} · ${escapeHtml(eng.target_cpu)}</span>
      `;
      btn.title = eng.summary;
      btn.addEventListener("click", () => selectFf60Engine(eng.id));
      ffGrid.appendChild(btn);
    }

    // Codec toggles
    const proCb = $("opt-pro-bitrate");
    const proAllowed = state.config.mode === "4k" || state.config.mode === "menus-only";
    proCb.disabled = !proAllowed;
    proCb.checked = state.config.mode === "multi" ? true : Boolean(state.config.pro_bitrate);
    $("opt-pro-bitrate-note").textContent =
      state.config.mode === "multi"
        ? "Built natively into 6-Mode Live Open Gate (200M/280M)"
        : proAllowed
        ? "Unlocks 200M 24/25/30p & 280M 50/60p 10-bit"
        : "Available on 4K 3:2 or Menus-Only modes";

    const hevcCb = $("opt-hevc");
    const hevcDisabled = state.config.mode === "shutter-only" || (fam === "PAL" && state.config.mode === "6.5k");
    hevcCb.disabled = hevcDisabled;
    hevcCb.checked = fam === "PAL" ? Boolean(state.config.hevc25) : Boolean(state.config.hevc30);
    $("opt-hevc-title").textContent =
      fam === "PAL" ? "PAL 25p 10-Bit 4:2:2 HEVC (--hevc25)" : "NTSC 30p 10-Bit 4:2:2 HEVC (--hevc30)";
    $("opt-hevc-note").textContent =
      fam === "PAL"
        ? "Records XAVC S 4K 25p 140M as 10-bit 4:2:2 HEVC"
        : "Records XAVC S 4K 30p as 10-bit 4:2:2 HEVC";

    const preCb = $("opt-precap");
    preCb.disabled = state.config.mode === "shutter-only";
    preCb.checked = Boolean(state.config.precap);
  }

  function renderModules() {
    const disabled = new Set(state.config.disabled_modules);
    const curMode = state.catalog.modes.find((m) => m.id === state.config.mode);
    const isShutterOnly = state.config.mode === "shutter-only";

    const catTabs = $("category-tabs");
    catTabs.innerHTML = "";
    const allCount = state.catalog.modules.length;
    const allEnabled = state.catalog.modules.filter((m) => !disabled.has(m.key)).length;
    const tabs = [{ id: "all", label: "All Modules", enabled: allEnabled, total: allCount }];
    for (const cat of state.catalog.categories) {
      const items = state.catalog.modules.filter((m) => m.category === cat.id);
      const en = items.filter((m) => !disabled.has(m.key)).length;
      tabs.push({ id: cat.id, label: cat.label, enabled: en, total: items.length });
    }
    for (const t of tabs) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "cat-tab" + (state.activeCategory === t.id ? " active" : "");
      btn.innerHTML = `<span>${escapeHtml(t.label)}</span><span class="cat-count">${t.enabled}/${t.total}</span>`;
      btn.addEventListener("click", () => {
        state.activeCategory = t.id;
        renderModules();
      });
      catTabs.appendChild(btn);
    }

    const grid = $("module-grid");
    grid.innerHTML = "";
    const shown =
      state.activeCategory === "all"
        ? state.catalog.modules
        : state.catalog.modules.filter((m) => m.category === state.activeCategory);

    for (const mod of shown) {
      const na = isShutterOnly
        ? mod.key !== "shutter"
        : mod.open_gate_only && !curMode?.open_gate && !["highfps_scope", "scope120p"].includes(state.config.ff60_engine);
      const enabled = !disabled.has(mod.key) && !na;

      const card = document.createElement("div");
      card.className = "mod-card" + (enabled ? " enabled" : " disabled-card") + (na ? " na-card" : "");
      card.innerHTML = `
        <div class="mod-info">
          <div class="mod-title-row">
            <span class="mod-title">${escapeHtml(mod.label)}</span>
          </div>
          <p class="mod-desc">${escapeHtml(mod.description)}</p>
          <div class="mod-meta">
            <span class="hw-chip">${escapeHtml(mod.hw_tag)}</span>
            <span>${escapeHtml(mod.ram_impact)}</span>
            ${mod.depends_on.length ? `<span>req: ${escapeHtml(mod.depends_on.join(", "))}</span>` : ""}
          </div>
        </div>
        <button type="button" class="mod-switch" role="switch" aria-checked="${enabled}" aria-label="Toggle ${escapeHtml(mod.label)}"></button>
      `;
      card.querySelector(".mod-switch").addEventListener("click", () => toggleModule(mod.key));
      grid.appendChild(card);
    }
  }

  async function refreshPlanFromServer() {
    const res = await apiPost("/api/plan", cloneConfigForApi("go"));
    const alertBox = $("plan-alert-box");

    if (!res.ok) {
      state.lastPlan = null;
      $("plan-step-count").textContent = "—";
      $("btn-apply").disabled = true;
      $("btn-selftest").disabled = true;
      alertBox.className = "alert-box err";
      alertBox.textContent = (res.data.errors || [res.data.error]).join(" ");
      alertBox.classList.remove("hidden");
      return;
    }

    const plan = res.data;
    state.lastPlan = plan;
    $("plan-step-count").textContent = String(plan.total_steps);
    $("plan-family-label").textContent = plan.family === "PAL" ? "PAL 25p/50p" : "NTSC 24p/60p";
    $("plan-wake-label").textContent = plan.wake_heal.active ? "ON (No Battery Pull)" : "OFF (Cold-Boot Reset)";
    $("plan-wake-label").className = plan.wake_heal.active ? "text-cyan" : "text-muted";
    $("plan-eta-label").textContent = `~${plan.estimated_seconds}s · 0 B NAND`;
    $("btn-apply-sub").textContent = `${plan.total_steps} volatile RAM steps · 0 NAND writes`;
    $("step-accordion-count").textContent = `${plan.total_steps} steps`;
    if (!state.activeJobId) {
      $("progress-counter").textContent = `0 / ${plan.total_steps}`;
    }

    $("btn-apply").disabled = Boolean(state.activeJobId);
    $("btn-selftest").disabled = Boolean(state.activeJobId);

    const chips = $("plan-cpu-chips");
    chips.innerHTML = "";
    for (const [cpu, cnt] of Object.entries(plan.cpu_breakdown || {})) {
      const span = document.createElement("span");
      span.className = "cpu-chip";
      span.textContent = `${cpu} ×${cnt}`;
      chips.appendChild(span);
    }

    if (plan.warnings && plan.warnings.length > 0) {
      alertBox.className = "alert-box warn";
      alertBox.textContent = plan.warnings.join(" ");
      alertBox.classList.remove("hidden");
    } else {
      alertBox.classList.add("hidden");
    }

    const list = $("step-list");
    list.innerHTML = "";
    for (const st of plan.steps) {
      const li = document.createElement("li");
      li.className = "step-row";
      li.title = st.summary;
      li.innerHTML = `
        <span class="step-idx">${String(st.index).padStart(2, "0")}</span>
        <span class="step-lv">${escapeHtml(st.level_tag)}</span>
        <span class="step-design">${escapeHtml(st.design)}</span>
        <span class="step-cpu">${escapeHtml(st.target_cpu)}</span>
      `;
      list.appendChild(li);
    }

    renderCliBox();
  }

  function renderCliBox() {
    if (!state.lastPlan?.command) return;
    const cmd = state.lastPlan.command;
    $("cli-command-code").textContent = state.cliShell === "posix" ? cmd.posix : cmd.powershell;
  }

  function syncAll() {
    renderPresets();
    renderRegion();
    renderWakeHeal();
    renderPipeline();
    renderModules();
    void refreshPlanFromServer();
  }

  /* ── CAMERA CONNECTION POLLING ──────────────────────────────────────── */

  async function pollStatus() {
    try {
      const st = await apiGet("/api/status");
      state.status = st;
      const conn = st.connection || {};
      const pill = $("conn-pill");
      pill.dataset.led = conn.led || "amber";
      $("conn-pill-text").textContent = conn.pill || "Offline Simulation · 0 USB";
      pill.title = conn.detail || "Click to rescan USB devices";
    } catch {
      $("conn-pill").dataset.led = "crimson";
      $("conn-pill-text").textContent = "Local Server Disconnected";
    }
  }

  /* ── LIVE JOB EXECUTION & SSE STREAMING ─────────────────────────────── */

  function appendLog(line) {
    const term = $("terminal-log");
    const div = document.createElement("div");
    div.className = "log-line";
    const s = line.trim();
    if (s.startsWith("PASS") || s.startsWith("ALL ")) div.classList.add("pass");
    else if (s.startsWith("FAIL") || s.startsWith("STOP")) div.classList.add("fail");
    else if (s.startsWith("WARN") || s.startsWith("CHECKLIST")) div.classList.add("warn");
    else if (s.startsWith("Step ") || s.startsWith("Plan ") || s.startsWith("INFO")) div.classList.add("step");
    div.textContent = line;
    term.appendChild(div);
    term.scrollTop = term.scrollHeight;
  }

  function setJobBusy(busy, chipText = "STANDBY", chipClass = "neutral") {
    $("btn-apply").disabled = busy;
    $("btn-selftest").disabled = busy;
    $("btn-putback").disabled = busy;
    $("btn-telemetry").disabled = busy;
    $("btn-screengrab").disabled = busy;
    $("btn-cancel-job").classList.toggle("hidden", !busy);
    const chip = $("job-status-chip");
    chip.textContent = chipText;
    chip.className = `micro-pill ${chipClass}`;
  }

  function updateProgress(step, total, label) {
    const tot = Math.max(1, Number(total) || 1);
    const cur = Math.min(tot, Math.max(0, Number(step) || 0));
    const pct = Math.round((cur / tot) * 100);
    $("progress-fill").style.width = `${pct}%`;
    $("progress-bar-wrap").setAttribute("aria-valuenow", String(pct));
    $("progress-counter").textContent = `${cur} / ${tot}`;
    if (label) $("progress-label").textContent = label;
  }

  function renderTelemetryTable(rows) {
    const wrap = $("telemetry-table-wrap");
    if (!rows || rows.length === 0) return;
    const trs = rows
      .map(
        (r) => `
      <tr>
        <td>${escapeHtml(r.design)}</td>
        <td><span class="micro-pill ${r.verdict.includes("APPLIED") || r.verdict.includes("VERIFIED") ? "emerald" : "amber"}">${escapeHtml(r.verdict)}</span></td>
      </tr>`
      )
      .join("");
    wrap.innerHTML = `
      <table class="tele-table">
        <thead><tr><th>Level 36 Module</th><th>Read-Only Verdict</th></tr></thead>
        <tbody>${trs}</tbody>
      </table>
    `;
  }

  async function refreshScreenGrabImage() {
    const ts = Date.now();
    $("screen-grab-img").src = `/api/screen-grab/latest?t=${ts}`;
    try {
      const meta = await apiGet("/api/screen-grab/meta");
      $("grab-meta-source").textContent = `${meta.width}×${meta.height} · ${meta.source}`;
      $("grab-meta-note").textContent = meta.note || "";
    } catch {
      /* ignore */
    }
  }

  function attachJobStream(job) {
    state.activeJobId = job.job_id;
    setJobBusy(true, "RUNNING", "cyan");
    updateProgress(job.step, job.total_steps, job.title);
    appendLog(`── ${job.title} ──`);

    if (state.activeSource) {
      state.activeSource.close();
      state.activeSource = null;
    }

    const es = new EventSource(`/api/jobs/${job.job_id}/stream`);
    state.activeSource = es;

    es.addEventListener("log", (ev) => {
      try {
        const d = JSON.parse(ev.data);
        appendLog(d.line);
      } catch {
        /* ignore */
      }
    });

    es.addEventListener("progress", (ev) => {
      try {
        const d = JSON.parse(ev.data);
        updateProgress(d.step, d.total_steps, d.label);
      } catch {
        /* ignore */
      }
    });

    es.addEventListener("done", (ev) => {
      es.close();
      state.activeSource = null;
      state.activeJobId = null;
      try {
        const d = JSON.parse(ev.data);
        if (d.status === "succeeded") {
          setJobBusy(false, "PASSED", "emerald");
          showToast("Operation completed cleanly.");
        } else if (d.status === "cancelled") {
          setJobBusy(false, "CANCELLED", "amber");
        } else {
          setJobBusy(false, "FAILED", "crimson");
          showToast(d.error || "Operation reported an error.");
        }
        if (d.telemetry_rows && d.telemetry_rows.length) {
          renderTelemetryTable(d.telemetry_rows);
        }
        if (d.artifact_url) {
          void refreshScreenGrabImage();
          switchTab("monitor");
        }
      } catch {
        setJobBusy(false, "DONE", "neutral");
      }
    });

    es.onerror = () => {
      if (es.readyState === EventSource.CLOSED && state.activeJobId) {
        state.activeJobId = null;
        setJobBusy(false, "DISCONNECTED", "amber");
      }
    };
  }

  async function launchJob(kind) {
    if (state.activeJobId) {
      showToast("An operation is already running.");
      return;
    }
    const res = await apiPost(
      "/api/jobs",
      { kind, config: cloneConfigForApi(kind === "apply" ? "go" : "selftest") },
      true
    );
    if (!res.ok) {
      appendLog(`FAIL  ${res.data.error || "Request rejected."}`);
      showToast(res.data.error || "Could not start job.");
      return;
    }
    attachJobStream(res.data);
  }

  /* ── MLUT .CUBE PUSHER ──────────────────────────────────────────────── */

  function renderMlutSlots() {
    const grid = $("mlut-slots");
    grid.innerHTML = "";
    for (let i = 1; i <= 16; i++) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "slot-btn" + (state.mlut.slot === i ? " active" : "");
      btn.textContent = String(i).padStart(2, "0");
      btn.addEventListener("click", () => {
        state.mlut.slot = i;
        renderMlutSlots();
      });
      grid.appendChild(btn);
    }
  }

  async function loadCubeText(text, filename) {
    const res = await apiPost("/api/mlut/inspect", { cube_text: text, filename });
    if (!res.ok || !res.data.valid) {
      showToast(res.data.error || "Invalid .cube file.");
      appendLog(`FAIL  .cube inspect: ${res.data.error || "Invalid file"}`);
      return;
    }
    state.mlut.cubeText = text;
    state.mlut.filename = filename;
    state.mlut.inspection = res.data;

    $("mlut-preview").classList.remove("hidden");
    $("mlut-meta-title").textContent = res.data.title;
    $("mlut-meta-sub").textContent = `${res.data.filename} · ${res.data.entries.toLocaleString()} triplets · ${res.data.ipsx_bytes.toLocaleString()} B IPSX`;
    $("mlut-grid-pill").textContent = res.data.grid_label;
    $("mlut-name-input").value = res.data.suggested_name;

    const strip = $("mlut-swatches");
    strip.innerHTML = "";
    for (const hex of res.data.swatches || []) {
      const sw = document.createElement("span");
      sw.style.background = hex;
      sw.title = hex;
      strip.appendChild(sw);
    }

    $("mlut-dryrun-btn").disabled = false;
    $("mlut-push-btn").disabled = false;
    showToast(`Loaded ${res.data.title} (${res.data.grid_size}³).`);
  }

  async function pushMlut(liveUsb) {
    if (!state.mlut.cubeText) return;
    const payload = {
      cube_text: state.mlut.cubeText,
      filename: state.mlut.filename || "custom.cube",
      slot: state.mlut.slot,
      name: $("mlut-name-input").value.trim(),
      go: $("mlut-go-check").checked,
      disp_lut: $("mlut-disp-check").checked,
      usb_send: liveUsb,
    };
    const res = await apiPost("/api/mlut/push", payload, true);
    if (!res.ok) {
      showToast(res.data.error || "MLUT push rejected.");
      appendLog(`FAIL  ${res.data.error || "MLUT push failed."}`);
      return;
    }
    attachJobStream(res.data);
  }

  /* ── MODALS & TABS ──────────────────────────────────────────────────── */

  function switchTab(tabId) {
    state.activeTab = tabId;
    for (const id of ["suite", "mlut", "monitor"]) {
      const active = id === tabId;
      $(`tab-btn-${id}`).classList.toggle("active", active);
      $(`tab-btn-${id}`).setAttribute("aria-selected", String(active));
      const panel = $(`tab-${id}`);
      panel.classList.toggle("active", active);
      panel.hidden = !active;
    }
  }

  function openConfirmModal(title, summary, cliText, onConfirm, onSimulate) {
    $("confirm-title").textContent = title;
    $("confirm-summary").textContent = summary;
    $("confirm-cli").textContent = cliText;
    state.pendingConfirm = { onConfirm, onSimulate };
    $("confirm-modal").classList.remove("hidden");
  }

  function closeConfirmModal() {
    $("confirm-modal").classList.add("hidden");
    state.pendingConfirm = null;
  }

  function openSafetyModal() {
    if (state.safety) {
      if (state.safety.disclaimer && $("safety-disclaimer-text")) {
        $("safety-disclaimer-text").textContent = state.safety.disclaimer.text;
      }
      const grid = $("safety-guarantees");
      grid.innerHTML = state.safety.guarantees
        .map(
          (g) => `
        <div class="guarantee-card">
          <span class="micro-pill emerald">${escapeHtml(g.badge)}</span>
          <h4>${escapeHtml(g.title)}</h4>
          <p>${escapeHtml(g.detail)}</p>
        </div>`
        )
        .join("");
      const drv = state.safety.driver_guide;
      $("driver-title").textContent = drv.title;
      $("driver-steps").innerHTML = drv.steps.map((s) => `<li>${escapeHtml(s)}</li>`).join("");
    }
    $("safety-modal").classList.remove("hidden");
  }

  function escapeHtml(str) {
    return String(str)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
  }

  /* ── EVENT WIRING ───────────────────────────────────────────────────── */

  function wireEvents() {
    for (const btn of document.querySelectorAll(".tab-btn")) {
      btn.addEventListener("click", () => switchTab(btn.dataset.tab));
    }

    $("conn-pill").addEventListener("click", () => {
      void pollStatus();
      showToast("Rescanned USB bus.");
    });

    $("region-ntsc").addEventListener("click", () => {
      autoResolveRegionChange(false);
      syncAll();
    });
    $("region-pal").addEventListener("click", () => {
      autoResolveRegionChange(true);
      syncAll();
    });

    $("wake-heal-toggle").addEventListener("change", (ev) => {
      const want = ev.target.checked;
      if (want) {
        alignWakeHealPrerequisites();
      } else {
        state.config.wake_heal = false;
        state.activePreset = "custom";
        showToast("Wake-Heal disabled — cold-boot battery-pull mode active.");
        syncAll();
      }
    });
    $("wake-align-btn").addEventListener("click", alignWakeHealPrerequisites);

    $("opt-pro-bitrate").addEventListener("change", (ev) => {
      state.config.pro_bitrate = ev.target.checked;
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-hevc").addEventListener("change", (ev) => {
      const fam = effectiveFamily();
      if (fam === "PAL") {
        state.config.hevc25 = ev.target.checked;
        state.config.hevc30 = false;
      } else {
        state.config.hevc30 = ev.target.checked;
        state.config.hevc25 = false;
      }
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-precap").addEventListener("change", (ev) => {
      state.config.precap = ev.target.checked;
      if (ev.target.checked && !state.config.disabled_modules.includes("sleepers")) {
        state.config.disabled_modules.push("sleepers");
        showToast("Auto-disabled 14 Sleepers (required by Pre-Capture).");
      }
      state.activePreset = "custom";
      syncAll();
    });

    $("mods-enable-all").addEventListener("click", () => {
      state.config.disabled_modules = [];
      state.config.precap = false;
      state.activePreset = "custom";
      syncAll();
    });
    $("mods-minimal").addEventListener("click", () => {
      const keep = new Set(["shutter", "cineei", "scopes", "mlut_ram", "play2560", "play57proxy", "play_cinema"]);
      state.config.disabled_modules = state.catalog.modules
        .map((m) => m.key)
        .filter((k) => !keep.has(k));
      state.config.wake_heal = false;
      state.activePreset = "custom";
      syncAll();
    });

    // Action deck
    $("btn-selftest").addEventListener("click", () => void launchJob("selftest"));
    $("btn-apply").addEventListener("click", () => {
      const cli = state.lastPlan?.command?.powershell || "";
      const steps = state.lastPlan?.total_steps || 0;
      openConfirmModal(
        "Apply Suite Over USB (1 Session)",
        `Applies ${steps} volatile RAM modules to your Sony a7C II (Ver. 2.01). Zero bytes touch NAND or NVRAM.`,
        cli,
        () => void launchJob("apply"),
        () => void launchJob("selftest")
      );
    });
    $("btn-putback").addEventListener("click", () => {
      openConfirmModal(
        "Safe Put-Back (Restore Stock RAM)",
        "Verifies reverse Put-Back levels (L38→L20→L17→L14→L6) or guides instant 10–15s battery-pull restoration.",
        `python -B tools/apply_a7cii_suite.py --mode ${state.config.mode} --putback`,
        () => void launchJob("putback"),
        () => void launchJob("putback_selftest")
      );
    });
    $("btn-telemetry").addEventListener("click", () => {
      switchTab("monitor");
      const ready = Boolean(state.status?.connection?.ready_for_usb);
      if (ready) {
        void launchJob("telemetry");
      } else {
        void launchJob("telemetry_selftest");
      }
    });
    $("btn-screengrab").addEventListener("click", () => {
      switchTab("monitor");
      const ready = Boolean(state.status?.connection?.ready_for_usb);
      if (ready) {
        void launchJob("screen_grab");
      } else {
        void launchJob("screen_grab_selftest");
      }
    });

    // Monitor tab buttons
    $("grab-selftest-btn").addEventListener("click", () => void launchJob("screen_grab_selftest"));
    $("grab-live-btn").addEventListener("click", () => void launchJob("screen_grab"));
    $("tele-selftest-btn").addEventListener("click", () => void launchJob("telemetry_selftest"));
    $("tele-live-btn").addEventListener("click", () => void launchJob("telemetry"));

    // Console & CLI
    $("btn-cancel-job").addEventListener("click", async () => {
      if (!state.activeJobId) return;
      await apiPost(`/api/jobs/${state.activeJobId}/cancel`, {}, true);
      showToast("Cancellation requested.");
    });
    $("btn-clear-log").addEventListener("click", () => {
      $("terminal-log").innerHTML = "";
    });
    $("btn-copy-log").addEventListener("click", async () => {
      const txt = $("terminal-log").innerText;
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied console log.");
    });
    for (const tab of document.querySelectorAll(".cli-tab")) {
      tab.addEventListener("click", () => {
        state.cliShell = tab.dataset.shell;
        for (const t of document.querySelectorAll(".cli-tab")) {
          t.classList.toggle("active", t.dataset.shell === state.cliShell);
        }
        renderCliBox();
      });
    }
    $("btn-copy-cli").addEventListener("click", async () => {
      const txt = $("cli-command-code").textContent || "";
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied CLI command.");
    });

    // MLUT dropzone
    const dz = $("mlut-dropzone");
    const fileIn = $("mlut-file-input");
    const handleFile = (file) => {
      if (!file) return;
      const reader = new FileReader();
      reader.onload = () => void loadCubeText(String(reader.result || ""), file.name);
      reader.readAsText(file);
    };
    $("mlut-browse-btn").addEventListener("click", (e) => {
      e.stopPropagation();
      fileIn.click();
    });
    dz.addEventListener("click", () => fileIn.click());
    dz.addEventListener("keydown", (e) => {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        fileIn.click();
      }
    });
    fileIn.addEventListener("change", () => handleFile(fileIn.files?.[0]));
    dz.addEventListener("dragover", (e) => {
      e.preventDefault();
      dz.classList.add("drag-over");
    });
    dz.addEventListener("dragleave", () => dz.classList.remove("drag-over"));
    dz.addEventListener("drop", (e) => {
      e.preventDefault();
      dz.classList.remove("drag-over");
      handleFile(e.dataTransfer?.files?.[0]);
    });
    $("mlut-demo-btn").addEventListener("click", async (e) => {
      e.stopPropagation();
      const data = await apiGet("/api/mlut/demo-cube");
      await loadCubeText(data.cube_text, "Cinema2383_Demo.cube");
    });
    $("mlut-dryrun-btn").addEventListener("click", () => void pushMlut(false));
    $("mlut-push-btn").addEventListener("click", () => {
      const nm = $("mlut-name-input").value.trim() || "CUSTOM_LUT";
      openConfirmModal(
        `Push 3D MLUT to Volatile Slot ${String(state.mlut.slot).padStart(2, "0")}`,
        `Compiles and pushes '${nm}' directly to volatile camera RAM slot ${state.mlut.slot} (0 /usr/data/lut NAND writes).`,
        `python -B tools/push_mlut_cube.py --cube ${state.mlut.filename || "custom.cube"} --slot ${state.mlut.slot} --name "${nm}" --go --usb-send --firmware-shown 2.01`,
        () => void pushMlut(true),
        () => void pushMlut(false)
      );
    });

    // Modals
    $("confirm-close").addEventListener("click", closeConfirmModal);
    $("confirm-cancel").addEventListener("click", closeConfirmModal);
    $("confirm-go").addEventListener("click", () => {
      const fn = state.pendingConfirm?.onConfirm;
      closeConfirmModal();
      fn?.();
    });
    $("confirm-simulate").addEventListener("click", () => {
      const fn = state.pendingConfirm?.onSimulate;
      closeConfirmModal();
      fn?.();
    });
    $("safety-badge").addEventListener("click", openSafetyModal);
    $("footer-safety-btn")?.addEventListener("click", openSafetyModal);
    $("safety-close").addEventListener("click", () => $("safety-modal").classList.add("hidden"));
    $("safety-ok").addEventListener("click", () => $("safety-modal").classList.add("hidden"));
    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape") {
        closeConfirmModal();
        $("safety-modal").classList.add("hidden");
      }
    });
  }

  /* ── BOOT ───────────────────────────────────────────────────────────── */

  async function init() {
    wireEvents();
    renderMlutSlots();
    try {
      const [catalog, safety] = await Promise.all([apiGet("/api/presets"), apiGet("/api/safety")]);
      state.catalog = catalog;
      state.safety = safety;
      applyPreset("flagship");
    } catch (err) {
      appendLog(`FAIL  Failed to initialize Studio Hub API: ${err.message}`);
    }
    await pollStatus();
    setInterval(pollStatus, 3500);
  }

  document.addEventListener("DOMContentLoaded", init);
})();
