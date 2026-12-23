/* Project a7C II — Cinema Lab Studio Hub v31.0 Client (Calm 5-View Interface)
 * Pure vanilla ES2020 · zero external dependencies · 100% compatible with server.py REST & SSE APIs
 */
(function () {
  "use strict";

  const SESSION_TOKEN =
    (document.querySelector('meta[name="hub-session-token"]') || {}).content || "";

  const TOP_TAB_VIEWS = ["install", "custom", "luts", "post-bridge", "diagnostics"];
  const ALL_VIEWS = [...TOP_TAB_VIEWS, "safety"];

  const LAB_WAKE_HEAL_ENGINES = new Set([
    "allfps",
    "og6k30p_scope",
    "og30p_4k",
    "scope30p_12b",
    "og1080_120p",
    "og1080_hfr",
    "gate3_pal50",
  ]);

  const CURATED_PRESETS = [
    {
      id: "flagship",
      label: "Cinema Flagship",
      recommended: true,
      desc: "6-Mode Open Gate, FF 4K 60p, Pro Audio + LTC, Vitals & CinemaDNG.",
      pill: "41 modules",
    },
    {
      id: "menus_only",
      label: "Menus & Film Tools",
      recommended: false,
      desc: "Stock 16:9 with Shutter Angle, Cine EI, Scopes, Pro Audio & Vitals.",
      pill: "36 modules",
    },
    {
      id: "lab_silicon",
      label: "All-FPS Open Gate",
      recommended: false,
      desc: "Unified 24p/30p/60p/120p 3:2 Open Gate + Lab Wake-Heal.",
      pill: "49 steps",
    },
  ];

  const WAKE_HEAL_CORE_KEYS = new Set(["xpan", "dsq", "focusmap_og", "cineei"]);

  const state = {
    catalog: null,
    safety: null,
    status: null,
    lastConnMode: null,
    activeView: "install",
    activePreset: "flagship",
    activeCategory: "all",
    moduleQuery: "",
    cliShell: "powershell",
    customizeOpen: false,
    activityExpanded: false,
    autoRestore: false,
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
      af_spot: false,
      tune_grain: false,
      imola_master: false,
      bt_mic: false,
      unlock_lang: false,
      force_english: false,
      disabled_modules: [],
    },
    lastPlan: null,
    activeJobId: null,
    activeJobKind: null,
    lastJobId: null,
    activeSource: null,
    modalJobMode: false,
    doctorPayload: null,
    watchStatus: null,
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
    if (!el) return;
    el.textContent = msg;
    el.classList.remove("hidden");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => el.classList.add("hidden"), 2800);
  }

  function escapeHtml(str) {
    return String(str)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;");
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
      af_spot: Boolean(state.config.af_spot),
      tune_grain: Boolean(state.config.tune_grain),
      imola_master: Boolean(state.config.imola_master),
      bt_mic: Boolean(state.config.bt_mic),
      unlock_lang: Boolean(state.config.unlock_lang),
      force_english: Boolean(state.config.force_english),
      disabled_modules: [...state.config.disabled_modules],
      action,
    };
  }

  /* ── VIEW NAVIGATION ────────────────────────────────────────────────── */

  function switchView(viewId, shouldFocusTab = false) {
    if (!ALL_VIEWS.includes(viewId)) return;
    state.activeView = viewId;
    closeOverflowMenu();

    for (const id of ALL_VIEWS) {
      const active = id === viewId;
      const panel = document.getElementById(`view-${id}`);
      if (panel) {
        panel.classList.toggle("active", active);
        panel.hidden = !active;
      }
    }

    for (const id of TOP_TAB_VIEWS) {
      const active = id === viewId;
      const nav = document.getElementById(`nav-${id}`);
      if (nav) {
        nav.classList.toggle("active", active);
        nav.setAttribute("aria-selected", String(active));
        nav.tabIndex = active ? 0 : -1;
        if (active && shouldFocusTab) nav.focus();
      }
    }

    try {
      window.dispatchEvent(new CustomEvent("hub:viewchange", { detail: { viewId } }));
    } catch {
      /* ignore */
    }
  }

  /* ── OVERFLOW MENU & ACTIVITY DRAWER ────────────────────────────────── */

  function closeOverflowMenu() {
    const menu = $("more-actions-menu");
    const btn = $("more-actions-btn");
    if (menu) menu.hidden = true;
    if (btn) btn.setAttribute("aria-expanded", "false");
  }

  function toggleOverflowMenu() {
    const menu = $("more-actions-menu");
    const btn = $("more-actions-btn");
    if (!menu || !btn) return;
    const willOpen = menu.hidden;
    menu.hidden = !willOpen;
    btn.setAttribute("aria-expanded", String(willOpen));
  }

  function setActivityExpanded(expanded) {
    state.activityExpanded = Boolean(expanded);
    const drawer = $("activity-drawer");
    const toggle = $("activity-toggle");
    const body = $("activity-body");
    if (drawer) drawer.dataset.expanded = String(state.activityExpanded);
    if (toggle) toggle.setAttribute("aria-expanded", String(state.activityExpanded));
    if (body) body.hidden = !state.activityExpanded;
  }

  function renderWatchStatus(w) {
    if (!w) return;
    state.watchStatus = w;
    const watching = Boolean(w.watching);
    state.autoRestore = watching;

    const cb = $("quick-autorestore-toggle");
    const badge = $("auto-restore-badge");
    const pill = $("watch-status-pill");
    const meta = $("watch-meta-line");

    if (cb) cb.checked = watching;
    if (badge) badge.dataset.active = String(watching);

    if (pill) {
      if (!watching) {
        pill.textContent = "Standby";
        pill.className = "status-tag neutral";
      } else if (w.state === "restored_session") {
        pill.textContent = "Watching · Restored";
        pill.className = "status-tag passed";
      } else if (w.state === "busy_wait") {
        pill.textContent = "Watching · Busy Wait";
        pill.className = "status-tag warn";
      } else {
        pill.textContent = "Watching · Armed";
        pill.className = "status-tag running";
      }
    }

    if (meta) {
      const restores = Number(w.restores_count || 0);
      const prof = w.saved_profile_summary || {};
      const profLabel = prof.present
        ? `${prof.preset || prof.mode || "profile"} (${prof.family || "NTSC"})`
        : "no saved profile yet";
      const lastTs = w.last_restore_utc
        ? `Last restore: ${w.last_restore_utc}`
        : w.last_event?.action
        ? `Last event: ${w.last_event.action} (${w.last_event.reason || "ok"})`
        : watching
        ? "Waiting for 054C:0E8A USB plug-in"
        : "Daemon idle · Anti-loop debounce + 054C:096F guard";
      meta.textContent = `${lastTs} · ${restores} restore${restores === 1 ? "" : "s"} · Saved: ${profLabel}`;
    }
  }

  async function refreshWatchStatus() {
    try {
      const w = await apiGet("/api/profile/watch/status");
      renderWatchStatus(w);
    } catch {
      /* ignore transient poll failures */
    }
  }

  async function setAutoRestore(enabled, persist = true) {
    const want = Boolean(enabled);
    state.autoRestore = want;
    const cb = $("quick-autorestore-toggle");
    const badge = $("auto-restore-badge");
    if (cb) cb.checked = want;
    if (badge) badge.dataset.active = String(want);

    if (!persist) return;

    try {
      localStorage.setItem("a7cii-hub-auto-restore", want ? "1" : "0");
    } catch {
      /* Storage unavailable */
    }

    const endpoint = want ? "/api/profile/watch/start" : "/api/profile/watch/stop";
    const body = want
      ? {
          preset: state.activePreset === "lab_silicon" ? "custom" : state.activePreset,
          config: cloneConfigForApi("go"),
          cooldown_sec: 60,
        }
      : {};
    try {
      const res = await apiPost(endpoint, body, true);
      if (res.ok) {
        renderWatchStatus(res.data);
      } else {
        showToast(res.data.error || "Could not update Auto-Restore watch daemon.");
        await refreshWatchStatus();
      }
    } catch {
      showToast("Watch daemon request failed.");
    }
  }

  /* ── PRESETS & CONFLICT RESOLUTION ──────────────────────────────────── */

  function applyPreset(presetId) {
    const keepPal = Boolean(state.config.pal);
    const keepImola = Boolean(state.config.imola_master);
    state.activePreset = presetId;

    if (presetId === "lab_silicon") {
      state.config = {
        mode: "menus-only",
        pal: keepPal,
        ff60_engine: "allfps",
        wake_heal: true,
        pro_bitrate: false,
        hevc25: false,
        hevc30: false,
        si: false,
        si_hevc: false,
        legacy_4k: false,
        precap: false,
        af_spot: false,
        tune_grain: false,
        imola_master: keepImola,
        bt_mic: false,
        unlock_lang: Boolean(state.config.unlock_lang),
        force_english: Boolean(state.config.force_english),
        disabled_modules: [],
      };
      syncAll();
      return;
    }

    const preset = (state.catalog?.presets || []).find((p) => p.id === presetId);
    if (!preset) return;
    if (presetId !== "custom" && preset.config) {
      const c = preset.config;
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
        af_spot: Boolean(c.af_spot),
        tune_grain: Boolean(c.tune_grain),
        imola_master: keepImola || Boolean(c.imola_master),
        bt_mic: Boolean(c.bt_mic),
        unlock_lang: Boolean(state.config.unlock_lang),
        force_english: Boolean(state.config.force_english),
        disabled_modules: [...(c.disabled_modules || [])],
      };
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
    state.config.pal = Boolean(isPal);
    if (isPal && state.config.hevc30) {
      state.config.hevc30 = false;
      state.config.hevc25 = state.config.mode !== "6.5k";
    } else if (!isPal && state.config.hevc25) {
      state.config.hevc25 = false;
      state.config.hevc30 = true;
    }
    const modeSpec = (state.catalog?.modes || []).find((m) => m.id === state.config.mode);
    if (!isPal && modeSpec?.pal_only) {
      state.config.mode = "multi";
    }
    if (!isPal && (state.config.ff60_engine === "pal50_ff" || state.config.ff60_engine === "gate3_pal50")) {
      state.config.ff60_engine =
        state.activePreset === "lab_silicon"
          ? "allfps"
          : state.config.mode === "multi"
          ? "gate2g"
          : "stock_s35";
    }
    if (isPal && (state.config.ff60_engine === "og30p_4k" || state.config.ff60_engine === "scope30p_12b")) {
      state.config.ff60_engine =
        state.activePreset === "lab_silicon"
          ? "allfps"
          : state.config.mode === "multi"
          ? "gate1"
          : "stock_s35";
    }
    if (state.config.wake_heal && state.config.mode === "multi") {
      state.config.ff60_engine = isPal ? "gate1" : "gate2g";
    }
  }

  function alignWakeHealPrerequisites() {
    const fam = effectiveFamily();
    if (state.config.mode === "menus-only" && LAB_WAKE_HEAL_ENGINES.has(state.config.ff60_engine)) {
      state.config.af_spot = false;
      state.config.wake_heal = true;
      showToast(`Enabled Universal Lab Wake-Heal (${fam}).`);
      syncAll();
      return;
    }
    state.config.mode = "multi";
    state.config.pro_bitrate = false;
    state.config.af_spot = false;
    state.config.ff60_engine = fam === "PAL" ? "gate1" : "gate2g";
    state.config.disabled_modules = state.config.disabled_modules.filter((k) => !WAKE_HEAL_CORE_KEYS.has(k));
    state.config.wake_heal = true;
    if (state.activePreset !== "flagship") state.activePreset = "custom";
    showToast(`Aligned ${fam} settings for Wake-Heal.`);
    syncAll();
  }

  function toggleModule(key) {
    const disabled = new Set(state.config.disabled_modules);
    const currentlyEnabled = !disabled.has(key);

    if (currentlyEnabled) {
      disabled.add(key);
      if (key === "big6" && !disabled.has("big6_pro")) {
        disabled.add("big6_pro");
        showToast("Disabled Big6 Pro UX (requires Big6 Home).");
      }
      if (key === "fx3" && !disabled.has("main_ctrl")) {
        disabled.add("main_ctrl");
        showToast("Disabled Main Control (requires FX3 Pack).");
      }
      if (
        state.config.wake_heal &&
        state.config.mode === "multi" &&
        WAKE_HEAL_CORE_KEYS.has(key)
      ) {
        state.config.wake_heal = false;
        showToast("Wake-Heal turned off (requires XPAN, De-Squeeze, Focus Map & Cine EI).");
      }
    } else {
      disabled.delete(key);
      if (key === "big6_pro" && disabled.has("big6")) {
        disabled.delete("big6");
        showToast("Enabled Big6 Home (required by Big6 Pro UX).");
      }
      if (key === "main_ctrl" && disabled.has("fx3")) {
        disabled.delete("fx3");
        showToast("Enabled FX3 Pack (required by Main Control).");
      }
      if (key === "sleepers" && state.config.precap) {
        state.config.precap = false;
        showToast("Disabled Legacy Pre-Capture (conflicts with Sleepers).");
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
      state.config.af_spot = false;
      state.config.tune_grain = false;
      state.config.imola_master = false;
      state.config.bt_mic = false;
      state.config.unlock_lang = false;
      state.config.force_english = false;
      state.config.wake_heal = false;
    }
    const eng = (state.catalog?.ff60_engines || []).find((e) => e.id === state.config.ff60_engine);
    if (eng && !eng.requires_mode.includes(modeId)) {
      state.config.ff60_engine =
        modeId === "multi" ? (effectiveFamily() === "PAL" ? "gate1" : "gate2g") : "stock_s35";
    }
    const labWhOk = modeId === "menus-only" && LAB_WAKE_HEAL_ENGINES.has(state.config.ff60_engine);
    if (modeId !== "multi" && !labWhOk && state.config.wake_heal) {
      state.config.wake_heal = false;
      showToast("Wake-Heal turned off (requires 6-Mode Live Open Gate or a Wave 30 Lab Silicon engine).");
    }
    syncAll();
  }

  function selectFf60Engine(engineId) {
    state.config.ff60_engine = engineId;
    state.activePreset =
      ["allfps", "og6k30p_scope", "og30p_4k", "scope30p_12b", "og1080_120p", "og1080_hfr", "gate3_pal50", "scope120p"].includes(engineId) &&
      state.config.mode === "menus-only"
        ? "lab_silicon"
        : "custom";
    const fam = effectiveFamily();
    if (state.config.wake_heal) {
      const ok =
        (state.config.mode === "multi" && ((fam === "NTSC" && engineId === "gate2g") || (fam === "PAL" && engineId === "gate1"))) ||
        (state.config.mode === "menus-only" && LAB_WAKE_HEAL_ENGINES.has(engineId) && !state.config.af_spot);
      if (!ok) {
        state.config.wake_heal = false;
        showToast("Wake-Heal turned off for this silicon engine.");
      }
    }
    syncAll();
  }

  /* ── RENDERING ──────────────────────────────────────────────────────── */

  function renderPresets() {
    const grid = $("preset-grid");
    grid.innerHTML = "";
    const totalMods = (state.catalog?.modules || []).length || 41;

    for (const p of CURATED_PRESETS) {
      const active = state.activePreset === p.id;
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "preset-card" + (active ? " active" : "");
      btn.setAttribute("role", "radio");
      btn.setAttribute("aria-checked", String(active));
      btn.dataset.preset = p.id;
      const rec = p.recommended ? `<span class="preset-tag">Recommended</span>` : "";
      const pillText = p.id === "flagship" ? `${totalMods} modules` : p.pill;
      btn.innerHTML = `
        <div class="preset-top">
          <div class="preset-head-line">
            <span class="preset-name">${escapeHtml(p.label)}</span>
            ${rec}
          </div>
          <span class="preset-desc">${escapeHtml(p.desc)}</span>
        </div>
        <span class="preset-pill">${escapeHtml(pillText)}</span>
      `;
      btn.addEventListener("click", () => applyPreset(p.id));
      grid.appendChild(btn);
    }

    $("custom-indicator").classList.toggle("hidden", state.activePreset !== "custom");
  }

  function renderRegionAndQuickSwitches() {
    const fam = effectiveFamily();
    const isPal = fam === "PAL";
    $("region-ntsc").classList.toggle("active", !isPal);
    $("region-ntsc").setAttribute("aria-pressed", String(!isPal));
    $("region-pal").classList.toggle("active", isPal);
    $("region-pal").setAttribute("aria-pressed", String(isPal));
    $("region-pill-quiet").textContent = isPal ? "PAL 25p/50p" : "NTSC 24p/60p";

    $("quick-pal-toggle").checked = isPal;
    $("quick-imola-toggle").checked = Boolean(state.config.imola_master);
    $("quick-imola-toggle").disabled = state.config.mode === "shutter-only";
    $("quick-force-en-toggle").checked = Boolean(state.config.force_english);
    $("quick-force-en-toggle").disabled = state.config.mode === "shutter-only";
    $("quick-autorestore-toggle").checked = Boolean(state.autoRestore);
    $("auto-restore-badge").dataset.active = String(Boolean(state.autoRestore));
  }

  function renderWakeHeal() {
    const fam = effectiveFamily();
    const missing = [];
    const isLabEngine = state.config.mode === "menus-only" && LAB_WAKE_HEAL_ENGINES.has(state.config.ff60_engine);

    if (isLabEngine) {
      if (state.config.af_spot) missing.push("Spot AF off");
    } else {
      if (state.config.mode !== "multi") missing.push("6-Mode Live OG or Lab Silicon Mode");
      for (const [k, nm] of [
        ["xpan", "XPAN"],
        ["dsq", "De-Squeeze"],
        ["focusmap_og", "Focus Map"],
        ["cineei", "Cine EI"],
      ]) {
        if (state.config.disabled_modules.includes(k)) missing.push(nm);
      }
      if (state.config.af_spot) missing.push("Spot AF off");
      if (fam === "NTSC" && state.config.ff60_engine !== "gate2g") missing.push("Gate 2G v2");
      if (fam === "PAL" && state.config.ff60_engine !== "gate1") missing.push("Gate 1 Baseline");
    }

    $("wake-heal-toggle").checked = Boolean(state.config.wake_heal);
    const bar = $("wake-prereq-bar");
    if (missing.length > 0) {
      bar.classList.remove("hidden");
      $("wake-prereq-text").textContent = `Requires ${missing.join(", ")}.`;
    } else {
      bar.classList.add("hidden");
    }
  }

  function renderPipeline() {
    if (!state.catalog) return;
    const fam = effectiveFamily();
    const modePills = $("mode-pills");
    modePills.innerHTML = "";
    for (const m of state.catalog.modes) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "mode-pill" + (state.config.mode === m.id ? " active" : "");
      btn.textContent = m.short_title;
      btn.title = `${m.title} (${m.raster})`;
      btn.addEventListener("click", () => selectMode(m.id));
      modePills.appendChild(btn);
    }
    const curMode = state.catalog.modes.find((m) => m.id === state.config.mode);
    $("mode-raster-badge").textContent = curMode ? curMode.aspect : "";
    $("mode-playback-note").textContent = curMode ? curMode.playback_note : "";

    const ffGrid = $("ff60-grid");
    ffGrid.innerHTML = "";
    for (const eng of state.catalog.ff60_engines) {
      const allowed =
        state.config.mode !== "shutter-only" &&
        eng.requires_mode.includes(state.config.mode) &&
        (!eng.pal_only || fam === "PAL") &&
        (!(eng.id === "og30p_4k" || eng.id === "scope30p_12b" || eng.id === "og6k30p_scope") || fam === "NTSC");
      const btn = document.createElement("button");
      btn.type = "button";
      btn.disabled = !allowed;
      btn.className = "engine-card" + (state.config.ff60_engine === eng.id ? " active" : "");
      btn.innerHTML = `
        <span class="engine-title">${escapeHtml(eng.label)}</span>
        <span class="engine-sub">${escapeHtml(eng.badge)}</span>
      `;
      btn.title = eng.summary;
      btn.addEventListener("click", () => selectFf60Engine(eng.id));
      ffGrid.appendChild(btn);
    }

    const proCb = $("opt-pro-bitrate");
    const proAllowed = state.config.mode === "4k" || state.config.mode === "menus-only";
    proCb.disabled = !proAllowed;
    proCb.checked = state.config.mode === "multi" ? true : Boolean(state.config.pro_bitrate);
    $("opt-pro-bitrate-note").textContent =
      state.config.mode === "multi"
        ? "Included natively in 6-Mode Live Open Gate"
        : proAllowed
        ? "Unlocks 200M / 280M 10-bit 4K bitrates"
        : "Available in 4K 3:2 or Menus Only";

    const hevcCb = $("opt-hevc");
    const hevcDisabled = state.config.mode === "shutter-only" || (fam === "PAL" && state.config.mode === "6.5k");
    hevcCb.disabled = hevcDisabled;
    hevcCb.checked = fam === "PAL" ? Boolean(state.config.hevc25) : Boolean(state.config.hevc30);
    $("opt-hevc-title").textContent = fam === "PAL" ? "PAL 25p 10-Bit HEVC" : "NTSC 30p 10-Bit HEVC";
    $("opt-hevc-note").textContent =
      fam === "PAL"
        ? "Records XAVC S 4K 25p 140M as 10-bit 4:2:2 HEVC"
        : "Records XAVC S 4K 30p as 10-bit 4:2:2 HEVC";

    $("opt-precap").disabled = state.config.mode === "shutter-only";
    $("opt-precap").checked = Boolean(state.config.precap);

    $("opt-af-spot").disabled = state.config.mode === "shutter-only";
    $("opt-af-spot").checked = Boolean(state.config.af_spot);

    $("opt-imola-master").disabled = state.config.mode === "shutter-only";
    $("opt-imola-master").checked = Boolean(state.config.imola_master);

    $("opt-bt-mic").disabled = state.config.mode === "shutter-only";
    $("opt-bt-mic").checked = Boolean(state.config.bt_mic);

    $("opt-force-english").disabled = state.config.mode === "shutter-only";
    $("opt-force-english").checked = Boolean(state.config.force_english);

    $("opt-unlock-lang").disabled = state.config.mode === "shutter-only";
    $("opt-unlock-lang").checked = Boolean(state.config.unlock_lang);

    $("opt-tune-grain").disabled = state.config.mode === "shutter-only";
    $("opt-tune-grain").checked = Boolean(state.config.tune_grain);
  }

  function renderModules() {
    if (!state.catalog) return;
    const disabled = new Set(state.config.disabled_modules);
    const curMode = state.catalog.modes.find((m) => m.id === state.config.mode);
    const isShutterOnly = state.config.mode === "shutter-only";
    const totalCount = state.catalog.modules.length;
    const enabledCount = state.catalog.modules.filter((m) => !disabled.has(m.key)).length;

    $("customize-count").textContent =
      enabledCount === totalCount ? String(totalCount) : `${enabledCount}/${totalCount}`;

    const catTabs = $("category-tabs");
    catTabs.innerHTML = "";
    const tabs = [{ id: "all", label: "All", enabled: enabledCount, total: totalCount }];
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

    const q = state.moduleQuery.trim().toLowerCase();
    const grid = $("module-grid");
    grid.innerHTML = "";
    const byCat =
      state.activeCategory === "all"
        ? state.catalog.modules
        : state.catalog.modules.filter((m) => m.category === state.activeCategory);
    const shown = q
      ? byCat.filter((m) =>
          `${m.label} ${m.short_label || ""} ${m.description} ${m.hw_tag || ""}`.toLowerCase().includes(q)
        )
      : byCat;

    if (shown.length === 0) {
      grid.innerHTML = `<p class="empty-hint">No modules matched "${escapeHtml(state.moduleQuery.trim())}".</p>`;
      return;
    }

    for (const mod of shown) {
      const na = isShutterOnly
        ? mod.key !== "shutter"
        : mod.open_gate_only &&
          !curMode?.open_gate &&
          !(
            (["allfps", "og6k30p_scope", "highfps_scope", "scope120p", "og1080_120p", "og1080_hfr", "gate3_pal50", "og30p_4k", "scope30p_12b"].includes(
              state.config.ff60_engine
            ) && (mod.key === "play2560" || mod.key === "play_cinema")) ||
            (state.config.ff60_engine === "og6k30p_scope" && mod.key === "play57proxy")
          );
      const enabled = !disabled.has(mod.key) && !na;

      const badges = [];
      if (mod.key === "ghost_overlay") {
        badges.push(`<span class="mod-badge clean">G02 #15 · Spot IRE</span>`);
      }
      if (mod.key === "pro_audio_lab") {
        badges.push(`<span class="mod-badge clean">G02 #16 · SMPTE LTC</span>`);
      }
      if (mod.key === "cinema_vitals") {
        badges.push(`<span class="mod-badge clean">G02 #17 · 48 °C Shield</span>`);
      }
      if (mod.key === "cine_fiz") {
        badges.push(`<span class="mod-badge clean">G02 #18 · 4-Pt FIZ</span>`);
      }
      if (mod.key === "session_snap") {
        badges.push(`<span class="mod-badge clean">G01 #14 · SD Snapshot</span>`);
      }
      if (mod.key === "raw_stack") {
        badges.push(`<span class="mod-badge dng">14-bit CinemaDNG Seq</span>`);
      }
      if (mod.key === "scopes") {
        badges.push(`<span class="mod-badge clean">0 Menu Leaks</span>`);
      }
      if (mod.depends_on && mod.depends_on.length > 0) {
        badges.push(`<span class="mod-badge dep">Requires ${escapeHtml(mod.depends_on.join(", "))}</span>`);
      }
      if (WAKE_HEAL_CORE_KEYS.has(mod.key) && state.config.wake_heal) {
        badges.push(`<span class="mod-badge dep">Wake-Heal Core</span>`);
      }
      if (mod.open_gate_only) {
        badges.push(`<span class="mod-badge">Open Gate</span>`);
      }

      const row = document.createElement("div");
      row.className = "mod-row" + (enabled ? "" : " disabled-card") + (na ? " na-card" : "");
      row.innerHTML = `
        <div class="mod-info">
          <div class="mod-title-line">
            <span class="mod-title">${escapeHtml(mod.short_label || mod.label)}</span>
            ${badges.join("")}
          </div>
          <p class="mod-desc">${escapeHtml(mod.description)}</p>
        </div>
        <button type="button" class="mod-switch" role="switch" aria-checked="${enabled}" aria-label="Toggle ${escapeHtml(mod.label)}"></button>
      `;
      row.querySelector(".mod-switch").addEventListener("click", () => toggleModule(mod.key));
      grid.appendChild(row);
    }
  }

  function renderPreflightHints(hints, containerEl, compactCalm = false) {
    containerEl.innerHTML = "";
    const list = hints || [];
    const warnings = list.filter((h) => h.severity === "warning");

    if (compactCalm && warnings.length === 0 && list.length > 0) {
      const parts = list.slice(0, 2).map((h) => h.title);
      const div = document.createElement("div");
      div.className = "hint-item";
      const extra = list.find((h) => h.id === "ff60p_32_reminder")
        ? " · Set Movie → Proxy Recording = Off for FF 4K 60p 3:2."
        : "";
      div.innerHTML = `<span class="hint-dot" aria-hidden="true"></span><div><strong>Pre-flight:</strong> ${escapeHtml(parts.join(" · "))}${escapeHtml(extra)}</div>`;
      containerEl.appendChild(div);
      return;
    }

    for (const h of list) {
      const isWarn = h.severity === "warning";
      const div = document.createElement("div");
      div.className = "hint-item" + (isWarn ? " is-warning" : "");
      div.innerHTML = isWarn
        ? `<span class="hint-dot" aria-hidden="true"></span><div><strong>${escapeHtml(h.title)}</strong><span class="hint-detail">${escapeHtml(h.detail)}</span></div>`
        : `<span class="hint-dot" aria-hidden="true"></span><div><strong>${escapeHtml(h.title)}</strong> — ${escapeHtml(h.detail)}</div>`;
      containerEl.appendChild(div);
    }
  }

  async function refreshPlanFromServer() {
    const res = await apiPost("/api/plan", cloneConfigForApi("go"));
    const errBox = $("preflight-errors");
    const hintsWrap = $("preflight-hints");

    if (!res.ok) {
      state.lastPlan = null;
      $("install-subtitle").textContent = "Resolve configuration conflict below";
      $("btn-apply").disabled = true;
      $("btn-selftest").disabled = true;
      $("btn-custom-apply").disabled = true;
      errBox.textContent = (res.data.errors || [res.data.error]).join(" ");
      errBox.classList.remove("hidden");
      hintsWrap.innerHTML = "";
      return;
    }

    const plan = res.data;
    state.lastPlan = plan;
    errBox.classList.add("hidden");

    const regionText = plan.family === "PAL" ? "PAL 25p/50p" : "NTSC 24p/60p";
    const wakeText = plan.wake_heal.active ? "Wake-Heal on" : "Cold-boot reset";
    $("install-subtitle").textContent = `${regionText} · ${plan.total_steps} volatile RAM steps · ~${plan.estimated_seconds}s · ${wakeText}`;

    $("step-accordion-count").textContent = `${plan.total_steps} steps`;
    if (!state.activeJobId) {
      $("progress-counter").textContent = `0 / ${plan.total_steps}`;
      $("install-job-counter").textContent = `0 / ${plan.total_steps}`;
    }

    const busy = Boolean(state.activeJobId);
    $("btn-apply").disabled = busy;
    $("btn-selftest").disabled = busy;
    $("btn-custom-apply").disabled = busy;

    renderPreflightHints(plan.preflight_hints || [], hintsWrap, true);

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
    const text = state.cliShell === "posix" ? cmd.posix : cmd.powershell;
    $("cli-command-code").textContent = text;
    $("quick-cli-preview").textContent = text;
  }

  function renderSafetyView() {
    if (!state.safety) return;
    if (state.safety.disclaimer?.text) {
      $("safety-disclaimer-text").textContent = state.safety.disclaimer.text;
    }

    $("safety-guarantees").innerHTML = (state.safety.guarantees || [])
      .map(
        (g) => `
        <div class="guarantee-item">
          <div>
            <h4 class="guarantee-title">${escapeHtml(g.title)}</h4>
            <p class="guarantee-detail">${escapeHtml(g.detail)}</p>
          </div>
          <span class="guarantee-tag">${escapeHtml(g.badge)}</span>
        </div>`
      )
      .join("");

    const drv = state.safety.driver_guide;
    if (drv) {
      $("driver-title").textContent = drv.title;
      $("driver-steps").innerHTML = (drv.steps || []).map((s) => `<li>${escapeHtml(s)}</li>`).join("");
    }

    $("safety-credits").innerHTML = (state.safety.credits || [])
      .map(
        (c) => `
        <div class="credit-item">
          <span class="credit-name">${escapeHtml(c.name)}</span>
          <span class="credit-role">${escapeHtml(c.role)}</span>
        </div>`
      )
      .join("");
  }

  function syncAll() {
    renderPresets();
    renderRegionAndQuickSwitches();
    renderWakeHeal();
    renderPipeline();
    renderModules();
    void refreshPlanFromServer();
  }

  /* ── CAMERA USB STATUS POLLING ──────────────────────────────────────── */

  async function pollStatus() {
    try {
      const st = await apiGet("/api/status");
      state.status = st;
      const conn = st.connection || {};
      const pill = $("conn-pill");
      pill.dataset.led = conn.led || "amber";
      const labelMap = {
        mass_storage: "Camera Connected",
        service_mode: "Service Mode",
        stuck_service: "Replug USB",
        offline_sim: "Offline Sim",
      };
      $("conn-pill-text").textContent = labelMap[conn.mode] || conn.pill || "Offline Sim";
      pill.title = conn.detail || "Click to rescan USB devices";

      // Notify when camera connects while Auto-Restore toggle is ON
      if (
        state.autoRestore &&
        state.lastConnMode === "offline_sim" &&
        conn.mode === "mass_storage" &&
        !state.activeJobId
      ) {
        showToast("Camera plugged in — ready to apply your saved profile.");
      }
      state.lastConnMode = conn.mode || null;

      const wsCard = $("workspace-setup-card");
      const wsReadyPill = $("workspace-ready-pill");
      const ws = st.workspace;
      if (wsCard && ws) {
        const needsSetup = typeof ws.needs_setup === "boolean" ? ws.needs_setup : !ws.ready;
        const built = Number(ws.helpers_built || 0);
        const expected = Number(ws.helpers_expected || 282);
        if (!needsSetup) {
          wsCard.classList.add("hidden");
          if (wsReadyPill) {
            wsReadyPill.classList.remove("hidden");
            $("workspace-ready-text").textContent =
              built >= expected
                ? `Workspace Ready (${expected} verified modules)`
                : `Workspace Ready (${built} verified modules)`;
          }
        } else {
          wsCard.classList.remove("hidden");
          if (wsReadyPill) wsReadyPill.classList.add("hidden");
          $("ws-status-badge").textContent = `${built} / ${expected} built`;
          $("ws-chk-upstream").textContent = `${ws.upstream_present && ws.runtime_patches_ok ? "✓" : "○"} Upstream USB transport (a7cii-open-gate-test)`;
          $("ws-chk-fw").textContent = `${ws.firmware_unpacked ? "✓" : "○"} Official Sony Ver. 2.01 firmware unpacked locally`;
          $("ws-chk-helpers").textContent = `${built >= 169 ? "✓" : "○"} Compiled local helper_c2/*.so modules (${built} / ${expected})`;
          $("ws-cli-snippet").textContent = `${ws.cli_install_deps}\n${ws.cli_bootstrap}`;
          if (ws.expected_bodydata_sha256) {
            const h = String(ws.expected_bodydata_sha256);
            $("ws-sha-hint").textContent = `Expected SHA-256: ${h.slice(0, 8)}…${h.slice(-6)}`;
          }
        }
      }

      await refreshWatchStatus();
    } catch {
      $("conn-pill").dataset.led = "crimson";
      $("conn-pill-text").textContent = "Disconnected";
    }
  }

  /* ── LIVE JOB EXECUTION & SSE STREAMING ─────────────────────────────── */

  function classifyLogLine(line) {
    const s = line.trim();
    if (s.startsWith("PASS") || s.startsWith("ALL ")) return "log-line pass";
    if (s.startsWith("FAIL") || s.startsWith("STOP")) return "log-line fail";
    if (s.startsWith("WARN") || s.startsWith("CHECKLIST")) return "log-line warn";
    if (s.startsWith("Step ") || s.startsWith("Plan ") || s.startsWith("INFO")) return "log-line step";
    return "log-line";
  }

  function appendLog(line) {
    const cls = classifyLogLine(line);
    for (const box of [$("terminal-log"), $("activity-log")]) {
      if (!box) continue;
      const div = document.createElement("div");
      div.className = cls;
      div.textContent = line;
      box.appendChild(div);
      box.scrollTop = box.scrollHeight;
    }

    if (state.modalJobMode) {
      const tail = $("modal-prog-tail");
      const mdiv = document.createElement("div");
      mdiv.className = cls;
      mdiv.textContent = line;
      tail.appendChild(mdiv);
      while (tail.children.length > 6) tail.removeChild(tail.firstChild);
      tail.scrollTop = tail.scrollHeight;
    }
  }

  function setJobStateUi(statusKind, labelText) {
    const busy = statusKind === "running";
    $("btn-apply").disabled = busy || !state.lastPlan;
    $("btn-selftest").disabled = busy || !state.lastPlan;
    $("btn-custom-apply").disabled = busy || !state.lastPlan;
    $("btn-putback").disabled = busy;
    $("btn-cancel-job").classList.toggle("hidden", !busy);
    $("install-job-cancel").classList.toggle("hidden", !busy);

    const drawer = $("activity-drawer");
    if (drawer) drawer.dataset.state = statusKind;

    const chip = $("job-status-chip");
    chip.textContent = labelText;
    chip.className = `status-tag ${statusKind}`;

    const navDot = $("nav-diag-dot");
    if (busy) {
      navDot.classList.remove("hidden", "done");
    } else if (statusKind === "passed") {
      navDot.classList.remove("hidden");
      navDot.classList.add("done");
    }

    for (const f of [$("progress-fill"), $("install-job-fill"), $("modal-prog-fill"), $("ws-build-fill")]) {
      if (!f) continue;
      f.classList.toggle("done", statusKind === "passed");
      f.classList.toggle("fail", statusKind === "failed");
    }

    if ($("btn-ws-run-build")) {
      $("btn-ws-run-build").disabled = busy;
    }

    if (state.modalJobMode) {
      const ms = $("modal-prog-status");
      ms.textContent = labelText;
      ms.className = `status-tag ${statusKind}`;
      $("modal-prog-cancel").classList.toggle("hidden", !busy);
      $("modal-prog-done").classList.toggle("hidden", busy);
    }
  }

  function updateProgress(step, total, label) {
    const tot = Math.max(1, Number(total) || 1);
    const cur = Math.min(tot, Math.max(0, Number(step) || 0));
    const pct = Math.round((cur / tot) * 100);
    const counter = `${cur} / ${tot}`;

    $("progress-fill").style.width = `${pct}%`;
    $("progress-bar-wrap").setAttribute("aria-valuenow", String(pct));
    $("progress-counter").textContent = counter;
    if (label) $("progress-label").textContent = label;

    $("install-job-fill").style.width = `${pct}%`;
    $("install-job-counter").textContent = counter;
    if (label) $("install-job-label").textContent = label;

    if (state.activeJobKind === "workspace_setup_run") {
      $("ws-build-progress-wrap").classList.remove("hidden");
      $("ws-build-fill").style.width = `${pct}%`;
      $("ws-build-counter").textContent = counter;
      if (label) $("ws-build-label").textContent = label;
    }

    if (state.modalJobMode) {
      $("modal-prog-fill").style.width = `${pct}%`;
      $("modal-prog-counter").textContent = counter;
      if (label) $("modal-prog-label").textContent = label;
    }
  }

  function renderTelemetryTable(rows) {
    const wrap = $("telemetry-table-wrap");
    if (!rows || rows.length === 0) return;
    const trs = rows
      .map((r) => {
        const ok = r.verdict.includes("APPLIED") || r.verdict.includes("VERIFIED");
        return `
          <tr>
            <td>${escapeHtml(r.design)}</td>
            <td><span class="status-tag ${ok ? "passed" : "running"}">${escapeHtml(r.verdict)}</span></td>
          </tr>`;
      })
      .join("");
    wrap.innerHTML = `
      <table class="tele-table">
        <thead><tr><th>Module</th><th>Status</th></tr></thead>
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

  function attachJobStream(job, expandDrawer = false) {
    state.activeJobId = job.job_id;
    state.activeJobKind = job.kind || null;
    state.lastJobId = job.job_id;
    $("doctor-analyze-job-btn").disabled = false;
    if (expandDrawer) {
      setActivityExpanded(true);
    }
    setJobStateUi("running", "Running");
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
        appendLog(JSON.parse(ev.data).line);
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
      const finishedKind = state.activeJobKind;
      es.close();
      state.activeSource = null;
      state.activeJobId = null;
      state.activeJobKind = null;
      try {
        const d = JSON.parse(ev.data);
        if (d.status === "succeeded") {
          setJobStateUi("passed", "Passed");
          showToast(
            finishedKind === "workspace_setup_run"
              ? "Local workspace built cleanly!"
              : "Completed cleanly (0 NAND writes)."
          );
          if (finishedKind === "workspace_setup_run" || finishedKind === "workspace_check") {
            void pollStatus();
          }
        } else if (d.status === "cancelled") {
          setJobStateUi("neutral", "Cancelled");
        } else {
          setJobStateUi("failed", "Failed");
          showToast(d.error || "Operation reported an error.");
        }
        if (d.telemetry_rows && d.telemetry_rows.length) {
          renderTelemetryTable(d.telemetry_rows);
        }
        if (d.artifact_url) {
          void refreshScreenGrabImage();
        }
      } catch {
        setJobStateUi("neutral", "Done");
      }
    });

    es.onerror = () => {
      if (es.readyState === EventSource.CLOSED && state.activeJobId) {
        state.activeJobId = null;
        setJobStateUi("neutral", "Disconnected");
      }
    };
  }

  async function launchJob(kind, options = {}) {
    if (state.activeJobId) {
      showToast("An operation is already running.");
      return false;
    }
    const res = await apiPost(
      "/api/jobs",
      { kind, config: cloneConfigForApi(kind === "apply" ? "go" : "selftest") },
      true
    );
    if (!res.ok) {
      appendLog(`FAIL  ${res.data.error || "Request rejected."}`);
      showToast(res.data.error || "Could not start job.");
      return false;
    }
    attachJobStream(res.data, Boolean(options.expandDrawer));
    return true;
  }

  /* ── MLUT .CUBE PUSHER ──────────────────────────────────────────────── */

  function renderMlutSlots() {
    const grid = $("mlut-slots");
    grid.innerHTML = "";
    for (let i = 1; i <= 16; i++) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "slot-btn" + (state.mlut.slot === i ? " active" : "");
      btn.setAttribute("role", "radio");
      btn.setAttribute("aria-checked", String(state.mlut.slot === i));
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
    $("mlut-meta-sub").textContent = `${res.data.filename} · ${res.data.entries.toLocaleString()} triplets · ${res.data.ipsx_bytes.toLocaleString()} B`;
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
    if (!state.mlut.cubeText) return false;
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
      return false;
    }
    attachJobStream(res.data, false);
    return true;
  }

  /* ── PRE-FLIGHT + LIVE PROGRESS MODAL ───────────────────────────────── */

  function openConfirmModal(opts) {
    state.modalJobMode = false;
    state.pendingConfirm = opts;

    $("confirm-eyebrow").textContent = opts.eyebrow || "Pre-Flight Check";
    $("confirm-title").textContent = opts.title;
    $("confirm-summary").textContent = opts.summary;
    $("confirm-cli").textContent = opts.cliText;
    $("confirm-go").textContent = opts.goLabel || "I Accept Risk — Proceed";

    const hints = opts.hints || state.lastPlan?.preflight_hints || [];
    renderPreflightHints(hints, $("modal-preflight-list"));

    $("modal-confirm-body").classList.remove("hidden");
    $("modal-progress-body").classList.add("hidden");
    $("confirm-modal").classList.remove("hidden");
  }

  function transitionModalToProgress(title) {
    state.modalJobMode = true;
    $("confirm-eyebrow").textContent = "Session Progress";
    $("confirm-title").textContent = title;
    $("modal-prog-tail").innerHTML = "";
    $("modal-prog-fill").style.width = "0%";
    $("modal-prog-fill").classList.remove("done", "fail");
    $("modal-prog-label").textContent = "Starting session…";
    $("modal-confirm-body").classList.add("hidden");
    $("modal-progress-body").classList.remove("hidden");
  }

  function closeConfirmModal() {
    $("confirm-modal").classList.add("hidden");
    state.modalJobMode = false;
    state.pendingConfirm = null;
  }

  async function cancelActiveJob() {
    if (!state.activeJobId) return;
    await apiPost(`/api/jobs/${state.activeJobId}/cancel`, {}, true);
    showToast("Cancellation requested.");
  }

  function openApplyModal() {
    const cli = state.lastPlan?.command?.powershell || "";
    const steps = state.lastPlan?.total_steps || 0;
    openConfirmModal({
      eyebrow: "USB Pre-Flight",
      title: "Apply to Camera (USB)",
      summary: `Loads ${steps} volatile RAM modules in one USB session. Zero bytes touch NAND or NVRAM.`,
      cliText: cli,
      goLabel: "I Accept Risk — Apply Over USB",
      onConfirm: async () => {
        transitionModalToProgress("Applying to Camera");
        const ok = await launchJob("apply", { expandDrawer: true });
        if (!ok) closeConfirmModal();
      },
      onSimulate: async () => {
        transitionModalToProgress("Verifying Offline (Selftest)");
        const ok = await launchJob("selftest", { expandDrawer: true });
        if (!ok) closeConfirmModal();
      },
    });
  }

  /* ── EVENT WIRING ───────────────────────────────────────────────────── */

  function wireEvents() {
    const topTabs = Array.from(document.querySelectorAll("#top-tablist .top-tab"));
    topTabs.forEach((tab, idx) => {
      tab.tabIndex = idx === 0 ? 0 : -1;
      tab.addEventListener("click", () => switchView(tab.dataset.view, false));
      tab.addEventListener("keydown", (e) => {
        let nextIdx = -1;
        if (e.key === "ArrowRight") nextIdx = (idx + 1) % topTabs.length;
        else if (e.key === "ArrowLeft") nextIdx = (idx - 1 + topTabs.length) % topTabs.length;
        else if (e.key === "Home") nextIdx = 0;
        else if (e.key === "End") nextIdx = topTabs.length - 1;
        if (nextIdx >= 0) {
          e.preventDefault();
          switchView(topTabs[nextIdx].dataset.view, true);
        }
      });
    });

    $("safety-pill").addEventListener("click", () => switchView("safety"));
    $("footer-safety-btn").addEventListener("click", () => switchView("safety"));
    $("safety-back-btn").addEventListener("click", () => switchView("install"));
    $("jump-custom-modules").addEventListener("click", () => switchView("custom"));

    $("conn-pill").addEventListener("click", () => {
      void pollStatus();
      showToast("Rescanned USB bus.");
    });

    $("auto-restore-badge").addEventListener("click", () => {
      const next = !state.autoRestore;
      void setAutoRestore(next, true).then(() => {
        showToast(next ? "Zero-Click Auto-Restore watch armed." : "Auto-Restore watch stopped.");
      });
    });

    // Quick Switches (Landing)
    $("wake-heal-toggle").addEventListener("change", (ev) => {
      if (ev.target.checked) {
        alignWakeHealPrerequisites();
      } else {
        state.config.wake_heal = false;
        state.activePreset = "custom";
        showToast("Wake-Heal disabled — cold-boot reset active.");
        syncAll();
      }
    });
    $("wake-align-btn").addEventListener("click", alignWakeHealPrerequisites);

    $("quick-pal-toggle").addEventListener("change", (ev) => {
      autoResolveRegionChange(ev.target.checked);
      syncAll();
    });

    $("quick-imola-toggle").addEventListener("change", (ev) => {
      state.config.imola_master = ev.target.checked;
      if (ev.target.checked && state.config.tune_grain) {
        state.config.tune_grain = false;
      }
      syncAll();
    });

    $("quick-force-en-toggle").addEventListener("change", (ev) => {
      state.config.force_english = ev.target.checked;
      if (ev.target.checked && state.config.unlock_lang) {
        state.config.unlock_lang = false;
      }
      syncAll();
    });

    $("quick-autorestore-toggle").addEventListener("change", (ev) => {
      const next = Boolean(ev.target.checked);
      void setAutoRestore(next, true).then(() => {
        showToast(next ? "Zero-Click Auto-Restore watch armed." : "Auto-Restore watch stopped.");
      });
    });

    $("region-ntsc").addEventListener("click", () => {
      autoResolveRegionChange(false);
      syncAll();
    });
    $("region-pal").addEventListener("click", () => {
      autoResolveRegionChange(true);
      syncAll();
    });

    $("reset-preset-btn").addEventListener("click", () => applyPreset("flagship"));

    $("customize-toggle").addEventListener("click", () => {
      state.customizeOpen = !state.customizeOpen;
      $("customize-toggle").setAttribute("aria-expanded", String(state.customizeOpen));
      $("customize-drawer").hidden = !state.customizeOpen;
    });

    $("btn-copy-quick-cli").addEventListener("click", async () => {
      const txt = $("quick-cli-preview").textContent || "";
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied CLI command.");
    });

    // Overflow Menu & Activity Drawer
    $("more-actions-btn").addEventListener("click", (e) => {
      e.stopPropagation();
      toggleOverflowMenu();
    });
    document.addEventListener("click", (e) => {
      const menu = $("more-actions-menu");
      const btn = $("more-actions-btn");
      if (!menu.hidden && !menu.contains(e.target) && !btn.contains(e.target)) {
        closeOverflowMenu();
      }
    });
    $("overflow-telemetry").addEventListener("click", () => {
      closeOverflowMenu();
      switchView("diagnostics");
      void launchJob("telemetry", { expandDrawer: true });
    });
    $("overflow-screen-grab").addEventListener("click", () => {
      closeOverflowMenu();
      switchView("luts");
      void launchJob("screen_grab", { expandDrawer: false });
    });

    $("activity-toggle").addEventListener("click", () => {
      setActivityExpanded(!state.activityExpanded);
    });
    $("activity-copy-log").addEventListener("click", async () => {
      const txt = $("activity-log").innerText;
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied activity log.");
    });

    // Custom Modules Controls
    $("mod-search").addEventListener("input", (ev) => {
      state.moduleQuery = ev.target.value || "";
      renderModules();
    });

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
        showToast("Auto-disabled Sleepers (required by Legacy Pre-Capture).");
      }
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-af-spot").addEventListener("change", (ev) => {
      state.config.af_spot = ev.target.checked;
      if (ev.target.checked && state.config.wake_heal) {
        state.config.wake_heal = false;
        showToast("Wake-Heal turned off (--af-spot uses --no-wake-heal).");
      }
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-imola-master").addEventListener("change", (ev) => {
      state.config.imola_master = ev.target.checked;
      if (ev.target.checked && state.config.tune_grain) {
        state.config.tune_grain = false;
        showToast("Switched from legacy --tune-grain to --imola-master.");
      }
      syncAll();
    });
    $("opt-bt-mic").addEventListener("change", (ev) => {
      state.config.bt_mic = ev.target.checked;
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-force-english").addEventListener("change", (ev) => {
      state.config.force_english = ev.target.checked;
      if (ev.target.checked && state.config.unlock_lang) {
        state.config.unlock_lang = false;
        showToast("Switched to --force-english (unlocks all 34 languages + sets English immediately).");
      }
      syncAll();
    });
    $("opt-unlock-lang").addEventListener("change", (ev) => {
      state.config.unlock_lang = ev.target.checked;
      if (ev.target.checked && state.config.force_english) {
        state.config.force_english = false;
        showToast("Switched to --unlock-lang (unlocks all 34 languages in Setup -> Language).");
      }
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-tune-grain").addEventListener("change", (ev) => {
      state.config.tune_grain = ev.target.checked;
      if (ev.target.checked && state.config.imola_master) {
        state.config.imola_master = false;
        showToast("Disabled --imola-master to use legacy --tune-grain.");
      }
      state.activePreset = "custom";
      syncAll();
    });

    const runBodydataCheck = async (verifySha256) => {
      const rawPath = ($("ws-bodydata-path").value || "").trim();
      if (!rawPath) {
        showToast("Enter the local path to Sony Ver. 2.01 BODYDATA.DAT first.");
        return;
      }
      const fb = $("ws-file-feedback");
      const badge = $("ws-file-badge");
      const detail = $("ws-file-detail");
      fb.classList.remove("hidden");
      badge.className = "status-tag running";
      badge.textContent = verifySha256 ? "Hashing SHA-256…" : "Checking…";
      detail.textContent = verifySha256 ? "Streaming 4 MiB chunks…" : "Validating file path and size…";

      const res = await apiPost("/api/setup/check-bodydata", { path: rawPath, verify_sha256: Boolean(verifySha256) }, true);
      if (!res.ok || !res.data.valid) {
        badge.className = "status-tag failed";
        badge.textContent = "Invalid";
        detail.textContent = res.data.error || "File validation failed.";
        return;
      }
      const d = res.data;
      if (d.ready_to_build) {
        badge.className = "status-tag passed";
        badge.textContent = d.sha256_match ? "SHA-256 Verified" : "Size Verified";
      } else {
        badge.className = "status-tag warn";
        badge.textContent = d.sha256_checked ? "SHA-256 Mismatch" : "Size Mismatch";
      }
      detail.textContent = d.message || `${d.filename} (${Number(d.size_bytes || 0).toLocaleString()} B)`;
    };

    $("btn-ws-check-file").addEventListener("click", () => void runBodydataCheck(false));
    $("btn-ws-verify-sha").addEventListener("click", () => void runBodydataCheck(true));
    $("btn-ws-run-build").addEventListener("click", async () => {
      if (state.activeJobId) {
        showToast("An operation is already running.");
        return;
      }
      const rawPath = ($("ws-bodydata-path").value || "").trim();
      if (!rawPath) {
        showToast("Enter the local path to Sony Ver. 2.01 BODYDATA.DAT first.");
        return;
      }
      const res = await apiPost("/api/setup/run", { path: rawPath, profile: "all", jobs: 4 }, true);
      if (!res.ok) {
        $("ws-file-feedback").classList.remove("hidden");
        $("ws-file-badge").className = "status-tag failed";
        $("ws-file-badge").textContent = "Rejected";
        $("ws-file-detail").textContent = res.data.error || "Could not start workspace build.";
        showToast(res.data.error || "Workspace build rejected.");
        return;
      }
      $("ws-build-progress-wrap").classList.remove("hidden");
      attachJobStream(res.data, true);
    });

    $("btn-ws-install-deps").addEventListener("click", () =>
      void launchJob("workspace_install_deps", { expandDrawer: true })
    );
    $("btn-ws-check").addEventListener("click", () =>
      void launchJob("workspace_check", { expandDrawer: true })
    );
    $("btn-ws-copy").addEventListener("click", async () => {
      const txt = $("ws-cli-snippet").textContent || "";
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied workspace setup commands.");
    });

    $("mods-enable-all").addEventListener("click", () => {
      state.config.disabled_modules = [];
      state.config.precap = false;
      state.activePreset = "custom";
      syncAll();
    });
    $("mods-minimal").addEventListener("click", () => {
      const keep = new Set(["shutter", "cineei", "scopes", "mlut_ram", "play2560", "play57proxy", "play_cinema"]);
      state.config.disabled_modules = state.catalog.modules.map((m) => m.key).filter((k) => !keep.has(k));
      state.config.wake_heal = false;
      state.activePreset = "custom";
      syncAll();
    });

    // Primary Actions
    $("btn-apply").addEventListener("click", openApplyModal);
    $("btn-custom-apply").addEventListener("click", openApplyModal);
    $("btn-selftest").addEventListener("click", () => void launchJob("selftest", { expandDrawer: true }));

    $("btn-putback").addEventListener("click", () => {
      closeOverflowMenu();
      openConfirmModal({
        eyebrow: "Stock Recovery",
        title: "Put-Back to Stock",
        summary: "Verifies reverse Put-Back levels or guides an instant 10-second battery-pull reset to factory Ver. 2.01.",
        cliText: `python -B tools/apply_a7cii_suite.py --mode ${state.config.mode} --putback`,
        hints: [
          {
            severity: "info",
            title: "Fastest reset: pull battery for 10 seconds",
            detail: "If Cine EI was enabled, switch Log Shooting to Off or Flexible ISO first.",
          },
        ],
        goLabel: "I Accept Risk — Run Put-Back",
        onConfirm: async () => {
          transitionModalToProgress("Restoring Stock RAM");
          const ok = await launchJob("putback", { expandDrawer: true });
          if (!ok) closeConfirmModal();
        },
        onSimulate: async () => {
          transitionModalToProgress("Verifying Reverse Put-Back");
          const ok = await launchJob("putback_selftest", { expandDrawer: true });
          if (!ok) closeConfirmModal();
        },
      });
    });

    $("install-job-cancel").addEventListener("click", () => void cancelActiveJob());
    $("install-job-openlog").addEventListener("click", () => switchView("diagnostics"));

    // Post Bridge default CLI copy
    $("post-bridge-copy-cli").addEventListener("click", async () => {
      const txt = $("post-bridge-cli-code").textContent || "";
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied Post Bridge CLI command.");
    });

    // LUT Lab & Screen View Actions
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
    $("mlut-dryrun-btn").addEventListener("click", () => {
      transitionModalToProgress("Dry-Run 3D MLUT");
      $("confirm-modal").classList.remove("hidden");
      void pushMlut(false).then((ok) => {
        if (!ok) closeConfirmModal();
      });
    });
    $("mlut-push-btn").addEventListener("click", () => {
      const nm = $("mlut-name-input").value.trim() || "CUSTOM_LUT";
      openConfirmModal({
        eyebrow: "Volatile 3D MLUT",
        title: `Push LUT to Slot ${String(state.mlut.slot).padStart(2, "0")}`,
        summary: `Compiles and loads '${nm}' into volatile camera RAM slot ${state.mlut.slot} with zero flash writes.`,
        cliText: `python -B tools/push_mlut_cube.py --cube ${state.mlut.filename || "custom.cube"} --slot ${state.mlut.slot} --name "${nm}" --go --usb-send --firmware-shown 2.01`,
        hints: [
          {
            severity: "info",
            title: "Stills mode · USB Connection Mode = Mass Storage",
            detail: "Writes 0 bytes to /usr/data/lut — clears cleanly on battery pull.",
          },
        ],
        goLabel: "I Accept Risk — Push to Camera",
        onConfirm: async () => {
          transitionModalToProgress(`Pushing '${nm}' to Slot ${String(state.mlut.slot).padStart(2, "0")}`);
          const ok = await pushMlut(true);
          if (!ok) closeConfirmModal();
        },
        onSimulate: async () => {
          transitionModalToProgress(`Dry-Run '${nm}'`);
          const ok = await pushMlut(false);
          if (!ok) closeConfirmModal();
        },
      });
    });

    $("grab-selftest-btn").addEventListener("click", () => void launchJob("screen_grab_selftest"));
    $("grab-live-btn").addEventListener("click", () => void launchJob("screen_grab"));

    // Forensics Doctor Actions
    const runDoctorAnalyze = async (payload) => {
      state.doctorPayload = payload;
      const chip = $("doctor-status-chip");
      chip.textContent = "Analyzing...";
      chip.className = "status-tag running";
      const res = await apiPost("/api/doctor/analyze", payload, true);
      if (!res.ok) {
        chip.textContent = "Error";
        chip.className = "status-tag failed";
        showToast(res.data.error || "Forensics diagnosis failed.");
        return;
      }
      const rep = res.data;
      const healthMap = {
        critical: ["Critical", "failed"],
        warning: ["Warning", "warn"],
        healthy: ["Healthy", "passed"],
        ok: ["Healthy", "passed"],
      };
      const [hLabel, hCls] = healthMap[rep.overall_health] || ["Reviewed", "neutral"];
      chip.textContent = hLabel;
      chip.className = `status-tag ${hCls}`;

      const c = rep.counts || {};
      $("doctor-counts-text").textContent = `${c.critical || 0} critical · ${c.warning || 0} warning · ${c.info || 0} info · ${c.ok || 0} ok`;
      const scrubbed = rep.redaction?.total_scrubbed || 0;
      $("doctor-redact-pill").textContent = `Redacted ${scrubbed} PII item(s)`;

      const list = $("doctor-findings-list");
      list.innerHTML = "";
      for (const f of rep.findings || []) {
        const card = document.createElement("div");
        card.className = `doctor-finding sev-${String(f.severity || "info")}`;
        const hdr = document.createElement("div");
        hdr.className = "doctor-finding-head";
        const ttl = document.createElement("strong");
        ttl.textContent = String(f.title || f.id || "Finding");
        const tag = document.createElement("span");
        tag.className = "mono-quiet";
        tag.textContent = String(f.source || f.module || "");
        hdr.appendChild(ttl);
        hdr.appendChild(tag);
        card.appendChild(hdr);

        const sum = document.createElement("p");
        sum.className = "doctor-finding-summary";
        sum.textContent = String(f.summary || "");
        card.appendChild(sum);

        if (f.remediation) {
          const fix = document.createElement("p");
          fix.className = "doctor-remediation";
          fix.textContent = `Fix: ${String(f.remediation)}`;
          card.appendChild(fix);
        }
        list.appendChild(card);
      }
      $("doctor-results").classList.remove("hidden");
    };

    const docDz = $("doctor-dropzone");
    const docIn = $("doctor-file-input");
    const readDoctorFiles = async (fileList) => {
      const arr = Array.from(fileList || []).slice(0, 32);
      if (!arr.length) return;
      let totalBytes = 0;
      const files = [];
      for (const f of arr) {
        totalBytes += f.size;
        if (totalBytes > 2 * 1024 * 1024) {
          showToast("Selected logs exceed 2 MiB Forensics Doctor limit.");
          return;
        }
        files.push({ name: f.name, content: await f.text() });
      }
      await runDoctorAnalyze({ files });
    };
    $("doctor-browse-btn").addEventListener("click", (e) => {
      e.stopPropagation();
      docIn.click();
    });
    docDz.addEventListener("click", () => docIn.click());
    docDz.addEventListener("keydown", (e) => {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        docIn.click();
      }
    });
    docIn.addEventListener("change", () => void readDoctorFiles(docIn.files));
    docDz.addEventListener("dragover", (e) => {
      e.preventDefault();
      docDz.classList.add("drag-over");
    });
    docDz.addEventListener("dragleave", () => docDz.classList.remove("drag-over"));
    docDz.addEventListener("drop", (e) => {
      e.preventDefault();
      docDz.classList.remove("drag-over");
      void readDoctorFiles(e.dataTransfer?.files);
    });
    $("doctor-paste-toggle").addEventListener("click", (e) => {
      e.stopPropagation();
      $("doctor-paste-wrap").classList.toggle("hidden");
    });
    $("doctor-run-paste-btn").addEventListener("click", () => {
      const txt = $("doctor-paste-input").value || "";
      if (!txt.trim()) {
        showToast("Paste diagnostic log text first.");
        return;
      }
      void runDoctorAnalyze({ pasted_text: txt });
    });
    $("doctor-analyze-job-btn").addEventListener("click", () => {
      if (!state.lastJobId) return;
      void runDoctorAnalyze({ job_id: state.lastJobId });
    });
    $("doctor-copy-md-btn").addEventListener("click", async () => {
      if (!state.doctorPayload) return;
      const res = await apiPost("/api/doctor/export-bundle", state.doctorPayload, true);
      if (!res.ok) {
        showToast(res.data.error || "Export failed.");
        return;
      }
      await navigator.clipboard?.writeText(res.data.markdown || "").catch(() => {});
      const n = (res.data.redaction?.total_scrubbed || 0) + (res.data.redaction?.excerpt_scrubbed_total || 0);
      showToast(`Copied redacted report (${n} PII items scrubbed).`);
    });
    $("doctor-download-json-btn").addEventListener("click", async () => {
      if (!state.doctorPayload) return;
      const res = await apiPost("/api/doctor/export-bundle", state.doctorPayload, true);
      if (!res.ok) {
        showToast(res.data.error || "Export failed.");
        return;
      }
      const blob = new Blob([JSON.stringify(res.data.bundle, null, 2)], { type: "application/json" });
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = "a7cii_forensics_redacted.json";
      a.click();
      URL.revokeObjectURL(url);
    });
    $("doctor-clear-btn").addEventListener("click", () => {
      state.doctorPayload = null;
      $("doctor-results").classList.add("hidden");
      $("doctor-findings-list").innerHTML = "";
      $("doctor-status-chip").textContent = "Ready";
      $("doctor-status-chip").className = "status-tag neutral";
    });

    // Wave 31 Doctor Thermal Black-Box SVG Chart
    const renderThermalSvgChart = (payload) => {
      const svg = $("thermal-svg-chart");
      if (!svg || !payload || !payload.valid) return;
      const sum = payload.summary || {};
      const axes = payload.axes || {};
      const pts = Array.isArray(payload.series) ? payload.series : [];

      $("thermal-kpi-peak").textContent = sum.peak_temp_c != null ? `${Number(sum.peak_temp_c).toFixed(1)} °C` : "—";
      $("thermal-kpi-avg").textContent = sum.avg_temp_c != null ? `${Number(sum.avg_temp_c).toFixed(1)} °C` : "—";
      $("thermal-kpi-shield").textContent = String(sum.shield_triggers ?? 0);
      $("thermal-kpi-batt").textContent = sum.battery_drop_mv != null ? `-${sum.battery_drop_mv} mV` : "—";
      $("thermal-kpi-dur").textContent = sum.duration_min != null ? `${Number(sum.duration_min).toFixed(1)} min` : "—";
      $("thermal-source-meta").textContent = `${payload.source || "THERMAL_LOG.CSV"} · ${sum.sample_count || pts.length} samples · 0 PII`;

      const chip = $("thermal-status-chip");
      if ((sum.shield_triggers || 0) > 0) {
        chip.textContent = `Shield ×${sum.shield_triggers}`;
        chip.className = "status-tag warn";
      } else {
        chip.textContent = "Nominal";
        chip.className = "status-tag passed";
      }

      const W = 720, H = 230;
      const padL = 52, padR = 58, padT = 18, padB = 30;
      const plotW = W - padL - padR;
      const plotH = H - padT - padB;
      const xOf = (xn) => (padL + xn * plotW).toFixed(1);
      const yOf = (yn) => (padT + (1.0 - yn) * plotH).toFixed(1);

      const parts = [
        `<defs>`,
        `<linearGradient id="therm-area-grad" x1="0" y1="0" x2="0" y2="1">`,
        `<stop offset="0%" stop-color="#f59e0b" stop-opacity="0.28"/>`,
        `<stop offset="100%" stop-color="#f59e0b" stop-opacity="0.01"/>`,
        `</linearGradient>`,
        `</defs>`,
        `<rect x="0" y="0" width="${W}" height="${H}" fill="#090b10"/>`,
      ];

      // Horizontal gridlines & dual-axis labels (Left °C, Right mV)
      const tMinC = Number(axes.temp_min_c ?? 30);
      const tMaxC = Number(axes.temp_max_c ?? 55);
      const bMinV = Number(axes.batt_min_mv ?? 7200);
      const bMaxV = Number(axes.batt_max_mv ?? 8400);
      for (let i = 0; i <= 4; i++) {
        const frac = i / 4.0;
        const gy = (padT + (1.0 - frac) * plotH).toFixed(1);
        const tc = (tMinC + frac * (tMaxC - tMinC)).toFixed(0);
        const mv = Math.round(bMinV + frac * (bMaxV - bMinV));
        parts.push(`<line x1="${padL}" y1="${gy}" x2="${W - padR}" y2="${gy}" stroke="rgba(255,255,255,0.08)" stroke-width="1"/>`);
        parts.push(`<text x="${padL - 8}" y="${Number(gy) + 3}" text-anchor="end" fill="#eab072" font-size="10" font-family="ui-monospace, monospace">${tc}°C</text>`);
        parts.push(`<text x="${W - padR + 8}" y="${Number(gy) + 3}" text-anchor="start" fill="#38bdf8" font-size="10" font-family="ui-monospace, monospace">${mv}mV</text>`);
      }

      // Shaded vertical bands where Thermal Shield was engaged
      let shStart = null;
      for (let i = 0; i < pts.length; i++) {
        const active = Number(pts[i].shield_active || 0) >= 1;
        if (active && shStart === null) shStart = pts[i].x_norm;
        if ((!active || i === pts.length - 1) && shStart !== null) {
          const shEnd = active ? pts[i].x_norm : pts[Math.max(0, i - 1)].x_norm;
          const rx = Number(xOf(shStart));
          const rw = Math.max(4, Number(xOf(shEnd)) - rx);
          parts.push(`<rect x="${rx.toFixed(1)}" y="${padT}" width="${rw.toFixed(1)}" height="${plotH}" fill="rgba(248,113,113,0.16)"/>`);
          shStart = null;
        }
      }

      // 48 °C Thermal Shield threshold line
      const shNorm = Number(axes.shield_threshold_norm ?? 0.72);
      if (shNorm >= 0 && shNorm <= 1) {
        const sy = yOf(shNorm);
        parts.push(`<line x1="${padL}" y1="${sy}" x2="${W - padR}" y2="${sy}" stroke="rgba(248,113,113,0.72)" stroke-width="1.2" stroke-dasharray="5 4"/>`);
        parts.push(`<text x="${padL + 6}" y="${Number(sy) - 4}" fill="#fca5a5" font-size="10" font-family="ui-monospace, monospace">48 °C Shield Threshold</text>`);
      }

      // Bottom time axis labels
      const durMin = Number(sum.duration_min ?? 0);
      for (let i = 0; i <= 4; i++) {
        const frac = i / 4.0;
        const tx = xOf(frac);
        const mins = (durMin * frac).toFixed(1);
        parts.push(`<text x="${tx}" y="${H - 10}" text-anchor="middle" fill="#8a93a6" font-size="10" font-family="ui-monospace, monospace">${mins}m</text>`);
      }

      if (pts.length >= 2) {
        const tempCoords = pts.map((p) => `${xOf(p.x_norm)},${yOf(p.temp_norm)}`);
        const battCoords = pts.map((p) => `${xOf(p.x_norm)},${yOf(p.batt_norm)}`);
        const areaPath = `M ${padL},${padT + plotH} L ${tempCoords.join(" L ")} L ${W - padR},${padT + plotH} Z`;
        parts.push(`<path d="${areaPath}" fill="url(#therm-area-grad)"/>`);
        parts.push(`<polyline fill="none" stroke="#38bdf8" stroke-width="1.8" stroke-linejoin="round" points="${battCoords.join(" ")}"/>`);
        parts.push(`<polyline fill="none" stroke="#f59e0b" stroke-width="2.2" stroke-linejoin="round" points="${tempCoords.join(" ")}"/>`);
      }

      svg.innerHTML = parts.join("");
    };

    const loadThermalDemo = async () => {
      const chip = $("thermal-status-chip");
      chip.textContent = "Loading…";
      chip.className = "status-tag running";
      try {
        const data = await apiGet("/api/doctor/thermal-demo");
        renderThermalSvgChart(data);
      } catch (err) {
        chip.textContent = "Error";
        chip.className = "status-tag failed";
        showToast(err.message || "Failed to load demo thermal telemetry.");
      }
    };

    const loadThermalPost = async (body) => {
      const chip = $("thermal-status-chip");
      chip.textContent = "Parsing…";
      chip.className = "status-tag running";
      const res = await apiPost("/api/doctor/thermal-chart", body, true);
      if (!res.ok || !res.data?.valid) {
        chip.textContent = "Error";
        chip.className = "status-tag failed";
        showToast(res.data?.error || "Failed to parse THERMAL_LOG.CSV.");
        return;
      }
      renderThermalSvgChart(res.data);
      showToast(`Rendered ${res.data.summary?.sample_count || 0} thermal samples.`);
    };

    $("thermal-demo-btn").addEventListener("click", () => void loadThermalDemo());
    $("thermal-load-path-btn").addEventListener("click", () => {
      const p = ($("thermal-path-input").value || "").trim();
      if (!p) {
        showToast("Enter an SD root or THERMAL_LOG.CSV path first.");
        return;
      }
      void loadThermalPost({ sd_path: p });
    });
    const thermalFileIn = $("thermal-file-input");
    $("thermal-upload-btn").addEventListener("click", () => thermalFileIn.click());
    thermalFileIn.addEventListener("change", async () => {
      const f = thermalFileIn.files?.[0];
      if (!f) return;
      const txt = await f.text();
      void loadThermalPost({ csv_text: txt, filename: f.name });
    });

    // Doctor Console & Telemetry Actions
    $("tele-selftest-btn").addEventListener("click", () => void launchJob("telemetry_selftest"));
    $("tele-live-btn").addEventListener("click", () => void launchJob("telemetry"));
    $("btn-cancel-job").addEventListener("click", () => void cancelActiveJob());
    $("btn-clear-log").addEventListener("click", () => {
      $("terminal-log").innerHTML = "";
      $("activity-log").innerHTML = "";
    });
    $("btn-copy-log").addEventListener("click", async () => {
      const txt = $("terminal-log").innerText;
      await navigator.clipboard?.writeText(txt).catch(() => {});
      showToast("Copied session output.");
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
      showToast("Copied command.");
    });

    // Modal Controls
    $("confirm-close").addEventListener("click", closeConfirmModal);
    $("confirm-cancel").addEventListener("click", closeConfirmModal);
    $("confirm-go").addEventListener("click", () => {
      state.pendingConfirm?.onConfirm?.();
    });
    $("confirm-simulate").addEventListener("click", () => {
      state.pendingConfirm?.onSimulate?.();
    });
    $("modal-prog-cancel").addEventListener("click", () => void cancelActiveJob());
    $("modal-prog-log").addEventListener("click", () => {
      closeConfirmModal();
      switchView("diagnostics");
    });
    $("modal-prog-done").addEventListener("click", closeConfirmModal);

    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape") {
        closeOverflowMenu();
        if (!$("confirm-modal").classList.contains("hidden")) {
          closeConfirmModal();
        }
      }
    });
  }

  /* ── CLEAN EXTENSION HOOKS FOR WAVE 31 PANELS ───────────────────────── */

  window.StudioHubHooks = {
    version: "31.0",
    sessionToken: SESSION_TOKEN,
    roots: {
      lutLab: "lut-lab-root",
      lutLabMount: "lut-lab-mount",
      postBridge: "post-bridge-root",
      doctor: "doctor-root",
    },
    loadCubeIntoPusher: (cubeText, filename) => void loadCubeText(cubeText, filename),
    showToast,
    switchView,
    launchJob,
  };

  /* ── BOOT ───────────────────────────────────────────────────────────── */

  async function init() {
    wireEvents();
    renderMlutSlots();

    try {
      const savedAuto = localStorage.getItem("a7cii-hub-auto-restore");
      setAutoRestore(savedAuto === "1", false);
    } catch {
      setAutoRestore(false, false);
    }

    try {
      const [catalog, safety] = await Promise.all([apiGet("/api/presets"), apiGet("/api/safety")]);
      state.catalog = catalog;
      state.safety = safety;
      renderSafetyView();
      applyPreset("flagship");
    } catch (err) {
      appendLog(`FAIL  Failed to initialize Studio Hub API: ${err.message}`);
    }

    await pollStatus();

    const lutHooks = {
      mount: $("lut-lab-mount"),
      rootEl: $("lut-lab-root"),
      mountEl: $("lut-lab-mount"),
      sessionToken: SESSION_TOKEN,
      onCubeGenerated: (cubeText, filename) => void loadCubeText(cubeText, filename),
      onJobStarted: (job) => attachJobStream(job, false),
      onError: (msg) => showToast(msg),
      liveUsb: false,
      showToast,
    };
    if (typeof window.initSpectralLutLab === "function") {
      void window.initSpectralLutLab(lutHooks);
    }
    if (typeof window.initPostBridgePanel === "function") {
      $("post-bridge-default").classList.add("hidden");
      void window.initPostBridgePanel({
        mount: $("post-bridge-mount"),
        rootEl: $("post-bridge-root"),
        token: SESSION_TOKEN,
        sessionToken: SESSION_TOKEN,
        onError: (msg) => showToast(msg),
        showToast,
      });
    }

    try {
      await refreshWatchStatus();
    } catch {
      /* keep local preference */
    }

    setInterval(pollStatus, 3500);
  }

  document.addEventListener("DOMContentLoaded", init);
})();
