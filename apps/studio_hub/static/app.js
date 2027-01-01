/* Project a7C II — Cinema Lab Studio Hub v47.1 Client
 * Pure vanilla ES2020 · zero external dependencies · 100% compatible with server.py REST & SSE APIs
 */
(function () {
  "use strict";

  const SESSION_TOKEN =
    (document.querySelector('meta[name="hub-session-token"]') || {}).content || "";

  const TOP_TAB_VIEWS = ["install", "custom", "luts", "post-bridge", "diagnostics"];
  const ALL_VIEWS = [...TOP_TAB_VIEWS, "safety", "pilot"];

  const LAB_WAKE_HEAL_ENGINES = new Set([
    "allfps",
    "og6k30p_scope",
    "sq240p",
    "og58k_50p",
    "lowrs",
    "og30p_4k",
    "scope30p_12b",
    "og1080_120p",
    "og1080_hfr",
    "gate3_pal50",
  ]);

  const motionPreference = window.matchMedia("(prefers-reduced-motion: reduce)");
  const isFinePointer =
    window.matchMedia && window.matchMedia("(hover: hover) and (pointer: fine)").matches;

  const FILM_STILLS_KEEP_MODULES = new Set([
    "film_rolls",
    "film_recipes",
    "xpan",
    "stills_fx",
    "film_fx_live",
    "cinema_textures",
    "mlut_ram",
    "frame_guides",
    "lcd_d65_cal",
    "pixel_shift",
    "precap_timeshift",
    "astro_macro_lab",
    "motion_lab",
    "raw_stack",
    "cinema_lab",
    "fx3",
    "sleepers",
    "battery",
    "evf_auto_debounce",
    "proxy_autogate",
    "session_snap",
    "hw_ctrl",
    "vertical_ntsc",
  ]);

  const FILM_ROLL_BANKS = {
    stock_sony: [
      { slot: "VV2", name: "Sony VV2", stops: ["#1e2838", "#3a6b8a", "#c98b4e", "#e8d5b8"] },
      { slot: "FL", name: "Sony FL", stops: ["#171b22", "#35535e", "#a46a49", "#d6c8b6"] },
      { slot: "FL2", name: "Native FL2", stops: ["#262934", "#5c7a7c", "#c89f82", "#eae1d4"] },
      { slot: "FL3", name: "Native FL3", stops: ["#19212a", "#2e6d68", "#c96e43", "#ebd7b4"] },
      { slot: "IN", name: "Sony IN", stops: ["#292b30", "#616b6e", "#a88f79", "#d8cfc2"] },
      { slot: "SH", name: "Sony SH", stops: ["#383e48", "#7d929b", "#d4b49a", "#f2ece2"] },
    ],
    fuji_ricoh: [
      { slot: "VV2", name: "Classic Chrome", stops: ["#1c2128", "#486168", "#a87e5c", "#d8d1c5"] },
      { slot: "FL", name: "Classic Neg", stops: ["#192226", "#2f5f60", "#b86b4b", "#e3ccb2"] },
      { slot: "FL2", name: "Reala Ace", stops: ["#1c222a", "#436d78", "#c28c68", "#e8dfd2"] },
      { slot: "FL3", name: "Nostalgic Neg", stops: ["#221d1a", "#665544", "#cc8a4e", "#ecd5ac"] },
      { slot: "IN", name: "Velvia 50", stops: ["#162426", "#1e7a62", "#d45c38", "#f0cf8a"] },
      { slot: "SH", name: "Ricoh Positive", stops: ["#141a24", "#2a547a", "#b87444", "#e4d8c4"] },
    ],
    kodak_cine: [
      { slot: "VV2", name: "Portra 400", stops: ["#232226", "#5c6f74", "#cf9974", "#eedfd0"] },
      { slot: "FL", name: "Gold 200", stops: ["#241f1b", "#686246", "#d69448", "#f2ddb2"] },
      { slot: "FL2", name: "Kodachrome 64", stops: ["#18191e", "#3c5860", "#be543a", "#e4cfb4"] },
      { slot: "FL3", name: "CineStill 800T", stops: ["#121c29", "#245470", "#cf6b42", "#f2c68a"] },
      { slot: "IN", name: "Ektar 100", stops: ["#18202c", "#266886", "#d8593c", "#f0d4a4"] },
      { slot: "SH", name: "Aerocolor 2460", stops: ["#1e242a", "#48727c", "#cf8c54", "#efe0c2"] },
    ],
  };

  const FS_ASPECT_MAP = {
    "3:2": { label: "3:2 Native", ratio: 3 / 2 },
    "65:24": { label: "65:24 XPAN", ratio: 65 / 24 },
    "2.35:1": { label: "2.35:1 Scope", ratio: 2.35 },
    "21:9": { label: "21:9 Cinema", ratio: 21 / 9 },
    "5:4": { label: "5:4 Large Format", ratio: 5 / 4 },
    "7:6": { label: "7:6 Medium Format", ratio: 7 / 6 },
  };

  const MODULE_PAGE_SIZE = 8;
  const CURATED_PRESETS = [
    {
      id: "flagship",
      label: "Cinema Flagship",
      desc: "Full-frame 4K video and Open Gate",
    },
    {
      id: "film_stills",
      label: "Film & Stills",
      desc: "Film looks and panoramas",
    },
    {
      id: "custom",
      label: "Custom Pick",
      desc: "Choose your own tools",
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
    moduleLimit: MODULE_PAGE_SIZE,
    cliShell: /win/i.test(navigator.platform || navigator.userAgent || "") ? "powershell" : "posix",
    customizeOpen: false,
    techDetails: false,
    activeQuickPick: null,
    pickingCustom: false,
    activityExpanded: false,
    autoRestore: false,
    soocRecipes: [],
    selectedSoocId: "classic_cuban_neg",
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
      bt_a2dp: false,
      bt_earbud_mic: false,
      field_triggers: false,
      vintage_lens: false,
      wifi_gallery: false,
      apple_live_photo: false,
      face_af_burst: false,
      melanin_lab: false,
      af_pro: false,
      usb_mic: false,
      qr_labs: false,
      srt_monitor: false,
      anamorphic_ibis: false,
      tc_jamsync: false,
      freed_vp: false,
      midi_fiz: false,
      instax_print: false,
      rs_gyro: false,
      usb_ssd: false,
      split_lut: false,
      cache_rec: false,
      step_crop: false,
      xhalf: false,
      provenance: false,
      unlock_lang: false,
      force_english: false,
      unfilter_lens: false,
      arcade: false,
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
    filmStills: {
      bank: "stock_sony",
      selectedSlot: "FL2",
      aspect: "3:2",
    },
    qrSync: {
      mode: "timecode",
      lastSvg: "",
      lastPayload: "",
      tickTimer: null,
      enlarged: false,
    },
    pendingConfirm: null,
  };

  const $ = (id) => document.getElementById(id);

  /* ── SHARED TACTILE CRAFT ENGINE (GLIDING PILLS + DRAWERS + SHEEN) ──── */

  const glideControllers = [];
  function attachGlidingIndicator(container, itemSelector, isActiveFn, mode = "pill") {
    if (!container) return { sync() {} };
    const cls = mode === "underline" ? "glide-underline" : "glide-pill";
    let indicator = container.querySelector(`:scope > .${cls}`);
    if (!indicator) {
      indicator = document.createElement("span");
      indicator.className = cls;
      indicator.setAttribute("aria-hidden", "true");
      container.classList.add("has-glide");
      container.insertBefore(indicator, container.firstChild);
    }

    let initialized = container.classList.contains("glide-ready");
    function sync() {
      const items = Array.from(container.querySelectorAll(itemSelector));
      const active = items.find(isActiveFn);
      if (!active || active.offsetWidth <= 0) {
        indicator.style.opacity = "0";
        return;
      }
      const x = active.offsetLeft;
      const y = active.offsetTop;
      const w = active.offsetWidth;
      const h = active.offsetHeight;
      if (mode === "underline") {
        const inset = Math.min(8, Math.round(w * 0.1));
        indicator.style.width = `${Math.max(12, w - inset * 2)}px`;
        indicator.style.transform = `translate3d(${x + inset}px, 0, 0)`;
      } else {
        indicator.style.width = `${w}px`;
        indicator.style.height = `${h}px`;
        indicator.style.transform = `translate3d(${x}px, ${y}px, 0)`;
      }
      indicator.style.opacity = "";
      if (!initialized) {
        initialized = true;
        if (motionPreference.matches) {
          container.classList.add("glide-ready");
        } else {
          requestAnimationFrame(() => {
            requestAnimationFrame(() => container.classList.add("glide-ready"));
          });
        }
      }
    }

    if (typeof ResizeObserver !== "undefined" && !container.dataset.glideObserved) {
      container.dataset.glideObserved = "1";
      const ro = new ResizeObserver(() => sync());
      ro.observe(container);
    }

    const ctrl = { sync };
    glideControllers.push(ctrl);
    requestAnimationFrame(sync);
    return ctrl;
  }

  let topNavPillGlide = { sync() {} };
  let regionGlide = { sync() {} };
  let shellGlide = { sync() {} };
  let catGlide = { sync() {} };
  let fsBankGlide = { sync() {} };
  let fsAspectGlide = { sync() {} };

  const drawerAnims = new WeakMap();
  function setSmoothDrawerVisible(el, show) {
    if (!el) return;
    const prev = drawerAnims.get(el);
    if (prev?.opening === show || (!prev && el.hidden === !show)) return;
    // Reversing a selection mid-transition starts at the current size.
    const start = el.getBoundingClientRect().height;
    const opacity = el.hidden ? 0 : Number(getComputedStyle(el).opacity);
    if (prev) {
      prev.cancel();
      drawerAnims.delete(el);
    }
    el.hidden = false;
    el.style.overflow = "";
    const end = show ? el.getBoundingClientRect().height : 0;
    if (motionPreference.matches || !el.animate || start === end) {
      el.hidden = !show;
      return;
    }
    el.style.overflow = "hidden";
    const anim = el.animate(
      [{ height: start + "px", opacity }, { height: end + "px", opacity: show ? 1 : 0 }],
      { duration: show ? 430 : 260, easing: "cubic-bezier(.22, .82, .23, 1)" }
    );
    anim.opening = show;
    drawerAnims.set(el, anim);
    anim.onfinish = () => {
      if (drawerAnims.get(el) !== anim) return;
      el.hidden = !show;
      el.style.overflow = "";
      drawerAnims.delete(el);
    };
  }

  let toastTimer = null;
  let toastHideTimer = null;
  function showToast(msg) {
    const el = $("toast");
    if (!el) return;
    clearTimeout(toastTimer);
    clearTimeout(toastHideTimer);
    el.textContent = msg;
    el.classList.remove("hidden");
    if (motionPreference.matches) {
      el.setAttribute("data-open", "true");
    } else {
      el.setAttribute("data-open", "false");
      requestAnimationFrame(() => el.setAttribute("data-open", "true"));
    }
    toastTimer = setTimeout(() => {
      el.setAttribute("data-open", "false");
      if (motionPreference.matches) {
        el.classList.add("hidden");
      } else {
        toastHideTimer = setTimeout(() => el.classList.add("hidden"), 200);
      }
    }, 2800);
  }

  const SAFE_HEX_RE = /^#[0-9a-fA-F]{6}$/;

  function escapeHtml(str) {
    return String(str ?? "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function downloadBlob(content, filename, mime) {
    const blob = content instanceof Blob ? content : new Blob([content], { type: mime || "application/octet-stream" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  async function apiGet(url) {
    const res = await fetch(url, { cache: "no-store" });
    let data;
    try {
      data = await res.json();
    } catch {
      data = { error: `HTTP ${res.status}` };
    }
    if (!res.ok) throw new Error(data?.error || `HTTP ${res.status}`);
    return data;
  }

  async function apiPost(url, body, auth = true) {
    const headers = { "Content-Type": "application/json" };
    if (auth) headers["X-Hub-Token"] = SESSION_TOKEN;
    const res = await fetch(url, {
      method: "POST",
      headers,
      body: JSON.stringify(body),
    });
    let data;
    try {
      data = await res.json();
    } catch {
      data = { error: `HTTP ${res.status}` };
    }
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
      bt_a2dp: Boolean(state.config.bt_a2dp),
      bt_earbud_mic: Boolean(state.config.bt_earbud_mic),
      field_triggers: Boolean(state.config.field_triggers),
      vintage_lens: Boolean(state.config.vintage_lens),
      wifi_gallery: Boolean(state.config.wifi_gallery),
      apple_live_photo: Boolean(state.config.apple_live_photo),
      face_af_burst: Boolean(state.config.face_af_burst),
      melanin_lab: Boolean(state.config.melanin_lab),
      af_pro: Boolean(state.config.af_pro),
      usb_mic: Boolean(state.config.usb_mic),
      qr_labs: Boolean(state.config.qr_labs),
      srt_monitor: Boolean(state.config.srt_monitor),
      anamorphic_ibis: Boolean(state.config.anamorphic_ibis),
      tc_jamsync: Boolean(state.config.tc_jamsync),
      freed_vp: Boolean(state.config.freed_vp),
      midi_fiz: Boolean(state.config.midi_fiz),
      instax_print: Boolean(state.config.instax_print),
      rs_gyro: Boolean(state.config.rs_gyro),
      usb_ssd: Boolean(state.config.usb_ssd),
      split_lut: Boolean(state.config.split_lut),
      cache_rec: Boolean(state.config.cache_rec),
      step_crop: Boolean(state.config.step_crop),
      xhalf: Boolean(state.config.xhalf),
      provenance: Boolean(state.config.provenance),
      unlock_lang: Boolean(state.config.unlock_lang),
      force_english: Boolean(state.config.force_english),
      unfilter_lens: Boolean(state.config.unfilter_lens),
      arcade: Boolean(state.config.arcade),
      disabled_modules: [...state.config.disabled_modules],
      action,
    };
  }

  /* ── VIEW NAVIGATION ────────────────────────────────────────────────── */

  function switchView(viewId, shouldFocusTab = false, record = true) {
    if (!ALL_VIEWS.includes(viewId)) return;
    const changingView = viewId !== state.activeView;
    if (record && changingView) {
      // Arrowing through tabs should not add an entry for each key press.
      const url = "#" + viewId;
      if (shouldFocusTab) history.replaceState(null, "", url);
      else history.pushState(null, "", url);
    }
    state.activeView = viewId;
    $("safety-pill").setAttribute("aria-pressed", String(viewId === "safety"));
    $("nav-pilot").setAttribute("aria-pressed", String(viewId === "pilot"));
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
        nav.tabIndex = active || (!TOP_TAB_VIEWS.includes(viewId) && id === "install") ? 0 : -1;
        if (active && shouldFocusTab) nav.focus({ preventScroll: true });
      }
    }
    if (changingView) {
      window.scrollTo(0, 0);
      if (!shouldFocusTab && !document.activeElement?.closest(".top-tabs")) {
        const heading = document.querySelector("#view-" + viewId + " .view-title");
        if (heading) {
          heading.tabIndex = -1;
          heading.focus({ preventScroll: true });
        }
      }
    }
    topNavPillGlide.sync();
    requestAnimationFrame(() => {
      regionGlide.sync();
      shellGlide.sync();
      catGlide.sync();
      fsBankGlide.sync();
      fsAspectGlide.sync();
    });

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
    if (menu?.contains(document.activeElement)) btn?.focus({ preventScroll: true });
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
    if (willOpen) menu.querySelector("button:enabled")?.focus();
  }

  function setActivityExpanded(expanded) {
    state.activityExpanded = Boolean(expanded);
    const drawer = $("activity-drawer");
    const toggle = $("activity-toggle");
    const body = $("activity-body");
    if (drawer) drawer.dataset.expanded = String(state.activityExpanded);
    if (toggle) toggle.setAttribute("aria-expanded", String(state.activityExpanded));
    setSmoothDrawerVisible(body, state.activityExpanded);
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
    if (badge) {
      badge.dataset.active = String(watching);
      badge.setAttribute("aria-label", "Auto-Restore settings, " + (watching ? "on" : "off"));
    }

    if (pill) {
      if (!watching) {
        pill.textContent = "Off";
        pill.className = "status-tag neutral";
      } else if (w.state === "restored_session") {
        pill.textContent = "Watching · Restored";
        pill.className = "status-tag passed";
      } else if (w.state === "dry_run_session") {
        pill.textContent = "Watching · Dry run";
        pill.className = "status-tag neutral";
      } else if (w.state === "failed_session") {
        pill.textContent = "Watching · Apply failed";
        pill.className = "status-tag warn";
      } else if (w.state === "stuck_service_session") {
        pill.textContent = "Watching · Battery pull needed";
        pill.className = "status-tag warn";
      } else if (w.state === "skipped_session") {
        pill.textContent = "Watching · Skipped";
        pill.className = "status-tag neutral";
      } else if (w.state === "busy_wait") {
        pill.textContent = "Watching · Busy Wait";
        pill.className = "status-tag warn";
      } else {
        pill.textContent = "Watching · Armed";
        pill.className = "status-tag running";
      }
    }

    if (meta) {
      meta.hidden = !watching && !state.techDetails;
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
      if (state.techDetails) {
        meta.textContent = `${lastTs} · ${restores} restore${restores === 1 ? "" : "s"} · Saved: ${profLabel}`;
      } else {
        meta.textContent = watching
          ? `Watching · ${restores} automatic restore${restores === 1 ? "" : "s"} this session`
          : "";
      }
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
    if (badge) {
      badge.dataset.active = String(want);
      badge.setAttribute("aria-label", "Auto-Restore settings, " + (want ? "on" : "off"));
    }

    if (!persist) return;

    try {
      localStorage.setItem("a7cii-hub-auto-restore", want ? "1" : "0");
    } catch {
      /* Storage unavailable */
    }

    const endpoint = want ? "/api/profile/watch/start" : "/api/profile/watch/stop";
    const body = want
      ? {
          preset:
            state.activePreset === "lab_silicon" || state.activePreset === "film_stills"
              ? "custom"
              : state.activePreset,
          config: cloneConfigForApi("go"),
          cooldown_sec: 60,
        }
      : {};
    try {
      const res = await apiPost(endpoint, body, true);
      if (res.ok) {
        renderWatchStatus(res.data);
        showToast(state.autoRestore ? "Auto-Restore is on." : "Auto-Restore is off.");
      } else {
        showToast(res.data.error || "Could not update Auto-Restore.");
        await refreshWatchStatus();
      }
    } catch {
      showToast("Could not confirm Auto-Restore. Check the connection.");
      await refreshWatchStatus();
    }
  }

  /* ── PRESETS & CONFLICT RESOLUTION ──────────────────────────────────── */

  function applyPreset(presetId) {
    const keepPal = Boolean(state.config.pal);
    const keepImola = Boolean(state.config.imola_master);
    state.activePreset = presetId;
    state.pickingCustom = presetId === "custom";

    if (presetId === "film_stills") {
      const allKeys = (state.catalog?.modules || []).map((m) => m.key);
      const disabled = allKeys.filter((k) => !FILM_STILLS_KEEP_MODULES.has(k));
      state.config = {
        mode: "menus-only",
        pal: keepPal,
        ff60_engine: "stock_s35",
        wake_heal: false,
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
        bt_a2dp: false,
        bt_earbud_mic: false,
        field_triggers: false,
        vintage_lens: false,
        wifi_gallery: false,
        apple_live_photo: false,
        face_af_burst: false,
        melanin_lab: false,
        af_pro: false,
        usb_mic: false,
        qr_labs: false,
        srt_monitor: false,
        anamorphic_ibis: false,
        tc_jamsync: false,
        freed_vp: false,
        midi_fiz: false,
        instax_print: false,
        rs_gyro: false,
        usb_ssd: false,
        split_lut: false,
        cache_rec: false,
        step_crop: false,
        xhalf: false,
        provenance: false,
        unlock_lang: Boolean(state.config.unlock_lang),
        force_english: Boolean(state.config.force_english),
        unfilter_lens: false,
        arcade: false,
        disabled_modules: disabled,
      };
      syncAll();
      return;
    }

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
        bt_a2dp: false,
        bt_earbud_mic: false,
        field_triggers: false,
        vintage_lens: false,
        wifi_gallery: false,
        apple_live_photo: false,
        face_af_burst: false,
        melanin_lab: false,
        af_pro: false,
        usb_mic: false,
        qr_labs: false,
        srt_monitor: false,
        anamorphic_ibis: false,
        tc_jamsync: false,
        freed_vp: false,
        midi_fiz: false,
        instax_print: false,
        rs_gyro: false,
        usb_ssd: false,
        split_lut: false,
        cache_rec: false,
        step_crop: false,
        xhalf: false,
        provenance: false,
        unlock_lang: Boolean(state.config.unlock_lang),
        force_english: Boolean(state.config.force_english),
        unfilter_lens: false,
        arcade: false,
        disabled_modules: [],
      };
      syncAll();
      return;
    }

    if (presetId === "custom") {
      syncAll();
      return;
    }
    state.activeQuickPick = null;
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
        bt_a2dp: Boolean(c.bt_a2dp),
        bt_earbud_mic: Boolean(c.bt_earbud_mic),
        field_triggers: Boolean(c.field_triggers),
        vintage_lens: Boolean(c.vintage_lens),
        wifi_gallery: Boolean(c.wifi_gallery),
        apple_live_photo: Boolean(c.apple_live_photo),
        face_af_burst: Boolean(c.face_af_burst),
        melanin_lab: Boolean(c.melanin_lab),
        af_pro: Boolean(c.af_pro),
        usb_mic: Boolean(c.usb_mic),
        qr_labs: Boolean(c.qr_labs),
        srt_monitor: Boolean(c.srt_monitor),
        anamorphic_ibis: Boolean(c.anamorphic_ibis),
        tc_jamsync: Boolean(c.tc_jamsync),
        freed_vp: Boolean(c.freed_vp),
        midi_fiz: Boolean(c.midi_fiz),
        instax_print: Boolean(c.instax_print),
        rs_gyro: Boolean(c.rs_gyro),
        usb_ssd: Boolean(c.usb_ssd),
        split_lut: Boolean(c.split_lut),
        cache_rec: Boolean(c.cache_rec),
        step_crop: Boolean(c.step_crop),
        xhalf: Boolean(c.xhalf),
        provenance: Boolean(c.provenance),
        unlock_lang: Boolean(state.config.unlock_lang),
        force_english: Boolean(state.config.force_english),
        unfilter_lens: Boolean(c.unfilter_lens),
        arcade: Boolean(c.arcade),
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
      state.config.bt_a2dp = false;
      state.config.bt_earbud_mic = false;
      state.config.field_triggers = false;
      state.config.vintage_lens = false;
      state.config.wifi_gallery = false;
      state.config.apple_live_photo = false;
      state.config.face_af_burst = false;
      state.config.melanin_lab = false;
      state.config.af_pro = false;
      state.config.usb_mic = false;
      state.config.qr_labs = false;
      state.config.srt_monitor = false;
      state.config.anamorphic_ibis = false;
      state.config.tc_jamsync = false;
      state.config.freed_vp = false;
      state.config.midi_fiz = false;
      state.config.instax_print = false;
      state.config.rs_gyro = false;
      state.config.usb_ssd = false;
      state.config.split_lut = false;
      state.config.cache_rec = false;
      state.config.step_crop = false;
      state.config.xhalf = false;
      state.config.provenance = false;
      state.config.unlock_lang = false;
      state.config.force_english = false;
      state.config.unfilter_lens = false;
      state.config.arcade = false;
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
      ["allfps", "og6k30p_scope", "sq240p", "og58k_50p", "lowrs", "og30p_4k", "scope30p_12b", "og1080_120p", "og1080_hfr", "gate3_pal50", "scope120p"].includes(engineId) &&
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

  function setTechDetails(enabled) {
    state.techDetails = Boolean(enabled);
    if (!state.techDetails && state.customizeOpen) $("customize-toggle").click();
    const shell = $("hub-shell");
    if (shell) shell.dataset.techDetails = String(state.techDetails);
    for (const tid of ["tech-details-toggle", "custom-tech-toggle"]) {
      const btn = $(tid);
      if (btn) {
        btn.setAttribute("aria-pressed", String(state.techDetails));
        btn.classList.toggle("active", state.techDetails);
      }
    }
    try {
      localStorage.setItem("a7cii-hub-tech-details", state.techDetails ? "1" : "0");
    } catch {
      /* ignore */
    }
    renderPresets();
    renderModules();
    renderContextualPreflightHints();
    renderWatchStatus(state.watchStatus);
    if (state.lastPlan) {
      updateInstallSubtitle(state.lastPlan);
      renderPreflightHints(state.lastPlan.preflight_hints, $("preflight-hints"), true);
    }
    renderGuide();
    requestAnimationFrame(() => shellGlide.sync());
  }

  function applyQuickPick(qp) {
    if (!qp || !qp.config) return;
    const keepPal = Boolean(state.config.pal);
    const c = qp.config;
    state.activePreset = "custom";
    state.activeQuickPick = qp.id;
    let engine = c.ff60_engine || "gate2g";
    if (keepPal && c.mode === "multi" && c.wake_heal) {
      engine = "gate1";
    }
    state.config = {
      mode: c.mode || "menus-only",
      pal: keepPal,
      ff60_engine: engine,
      wake_heal: Boolean(c.wake_heal),
      pro_bitrate: Boolean(c.pro_bitrate),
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
      bt_a2dp: false,
      bt_earbud_mic: false,
      field_triggers: false,
      vintage_lens: false,
      wifi_gallery: false,
      apple_live_photo: false,
      face_af_burst: false,
      melanin_lab: false,
      af_pro: false,
      usb_mic: false,
      qr_labs: false,
      srt_monitor: false,
      anamorphic_ibis: false,
      tc_jamsync: false,
      freed_vp: false,
      midi_fiz: false,
      instax_print: false,
      rs_gyro: false,
      usb_ssd: false,
      split_lut: false,
      cache_rec: false,
      step_crop: false,
      xhalf: false,
      provenance: false,
      unlock_lang: Boolean(state.config.unlock_lang),
      force_english: Boolean(state.config.force_english),
      unfilter_lens: false,
      arcade: false,
      disabled_modules: [...(c.disabled_modules || [])],
    };
    syncAll(qp.id);
  }

  function renderCustomQuickPicks() {
    const bar = $("custom-pick-bar");
    const grid = $("custom-pick-grid");
    if (!bar || !grid) return;
    if (!state.pickingCustom || state.activePreset !== "custom") {
      setSmoothDrawerVisible(bar, false);
      return;
    }
    const summaries = {
      ff60p_minimal: ["Full-frame 4K", "Keep the standard 16:9 frame at 50p or 60p."],
      ff60p_wake_heal: ["Full-frame 4K with wake recovery", "Restore the video tools when your camera wakes."],
      allfps_og: ["Open Gate at multiple frame rates", "Keep the taller 3:2 frame when switching frame rates."],
      menus_tools_only: ["Tools for standard video", "Keep the stock crop and add shutter angle, exposure scopes and film looks."],
    };
    $("quick-pick-hint").textContent = state.activeQuickPick
      ? "Combination selected. Review the settings below or fine-tune individual tools."
      : "Your current settings stay in place until you choose a combination.";
    const picks = state.catalog?.custom_quick_picks || [];
    const focused = grid.contains(document.activeElement) ? document.activeElement.dataset.quickPick : null;
    grid.innerHTML = "";
    for (const qp of picks) {
      const btn = document.createElement("button");
      btn.type = "button";
      const isCur = state.activeQuickPick === qp.id;
      btn.className = "quick-pick-card" + (isCur ? " active" : "");
      btn.dataset.quickPick = qp.id;
      btn.setAttribute("aria-pressed", String(isCur));
      const [title, description] = !state.techDetails && summaries[qp.id] || [qp.label, qp.summary];
      btn.innerHTML = `
        <span class="quick-pick-head">
          <span class="quick-pick-title">${escapeHtml(title)}</span>
          <span class="preset-tag tech-only-inline">${escapeHtml(qp.badge)}</span>
        </span>
        <span class="quick-pick-desc">${escapeHtml(description)}</span>
      `;
      btn.addEventListener("click", () => applyQuickPick(qp));
      grid.appendChild(btn);
      if (qp.id === focused) btn.focus({ preventScroll: true });
    }
    setSmoothDrawerVisible(bar, true);
  }

  // Keep the illustrations mounted across settings changes. Each scene
  // runs once on selection or deliberate hover and rests on its key frame.
  function playScene(card) {
    if (motionPreference.matches || document.hidden || state.activeView !== "install") return;
    if (card.classList.contains("playing")) return;
    card.classList.add("playing");
  }

  function makePresetCard(preset) {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "preset-card";
    button.setAttribute("role", "radio");
    button.dataset.preset = preset.id;
    button.append($("art-" + preset.id).content.cloneNode(true));
    button.insertAdjacentHTML("beforeend", `
      <span class="preset-caption">
        <span class="preset-name">${escapeHtml(preset.label)}</span>
        <span class="preset-desc">${escapeHtml(preset.desc)}</span>
      </span>
      <span class="preset-radio" aria-hidden="true"><svg aria-hidden="true" class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"><path d="M5 12l4 4L19 6"/></svg></span>
    `);
    let hoverTimer;
    button.addEventListener("pointerenter", (event) => {
      if (event.pointerType === "mouse") hoverTimer = setTimeout(() => playScene(button), 140);
    });
    button.addEventListener("pointerleave", () => clearTimeout(hoverTimer));
    button.addEventListener("animationend", event => {
      if (["matte-bottom", "lift-print", "switch-on"].includes(event.animationName)) button.classList.remove("playing");
    });
    button.addEventListener("click", () => {
      if (state.activePreset !== preset.id) return applyPreset(preset.id);
      if (preset.id === "custom" && !state.pickingCustom) {
        state.pickingCustom = true;
        renderCustomQuickPicks();
      }
      playScene(button);
    });
    return button;
  }

  function renderPresets() {
    const grid = $("preset-grid");
    if (!grid.children.length) {
      grid.append(...CURATED_PRESETS.map(makePresetCard));
      // Stagger the first demonstration, then leave the cards still.
      if (!motionPreference.matches) {
        const [cinema, film, custom] = grid.children;
        for (const [card, delay] of [[film, 780], [custom, 1710]]) {
          setTimeout(() => {
            if (cinema.classList.contains("active") && !grid.matches(":hover, :focus-within")) playScene(card);
          }, delay);
        }
      }
    }
    for (const card of grid.children) {
      const active = card.dataset.preset === state.activePreset ||
        (card.dataset.preset === "custom" && ["lab_silicon", "menus_only"].includes(state.activePreset));
      if (active && !card.classList.contains("active")) playScene(card);
      card.classList.toggle("active", active);
      card.setAttribute("aria-checked", String(active));
      card.tabIndex = active ? 0 : -1;
    }
    if (grid.contains(document.activeElement)) grid.querySelector(".active")?.focus({ preventScroll: true });
    $("custom-indicator").classList.toggle("hidden", state.activePreset !== "custom");
    const gains = $("camera-gains-strip");
    if (gains) {
      gains.classList.toggle("hidden", state.activePreset !== "flagship");
    }
    renderCustomQuickPicks();
    renderFilmStillsWorkbench();
  }

  // Illustrate the selected four-color palette on a local 3:2 sample.
  // This preview is independent of the camera's color pipeline.
  const filmSample = new Image();
  filmSample.addEventListener("load", drawFilmPreview);

  function paintLook(canvas, look) {
    const ctx = canvas.getContext("2d", { willReadFrequently: true });
    if (!ctx) return;
    const scale = Math.max(canvas.width / filmSample.naturalWidth, canvas.height / filmSample.naturalHeight);
    const width = filmSample.naturalWidth * scale;
    const height = filmSample.naturalHeight * scale;
    ctx.drawImage(filmSample, (canvas.width - width) / 2, (canvas.height - height) / 2, width, height);
    const frame = ctx.getImageData(0, 0, canvas.width, canvas.height);
    const pixels = frame.data;
    const colors = look.stops.map(hex => [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16)));
    for (let i = 0; i < pixels.length; i += 4) {
      const tone = (pixels[i] * .213 + pixels[i + 1] * .715 + pixels[i + 2] * .072) / 85;
      const lo = Math.min(2, Math.floor(tone));
      const t = tone - lo;
      for (let c = 0; c < 3; ++c) {
        const tint = colors[lo][c] * (1 - t) + colors[lo + 1][c] * t;
        pixels[i + c] = pixels[i + c] * .48 + tint * .52;
      }
    }
    ctx.putImageData(frame, 0, 0);
  }

  function drawFilmPreview() {
    if (!filmSample.src) {
      filmSample.src = "/ridge.webp";
      return;
    }
    if (!filmSample.complete || !filmSample.naturalWidth) return;
    const { bank, selectedSlot } = state.filmStills;
    const looks = FILM_ROLL_BANKS[bank];
    const look = looks?.find(item => item.slot === selectedSlot);
    if (!look) return;
    const canvas = $("fs-preview");
    if (canvas.dataset.look !== look.name) {
      if (canvas.dataset.look && !motionPreference.matches) {
        const previous = canvas.cloneNode();
        previous.removeAttribute("id");
        previous.className = "fs-previous";
        previous.getContext("2d").drawImage(canvas, 0, 0);
        canvas.parentElement.querySelector(".fs-previous")?.remove();
        canvas.after(previous);
        previous.animate([{opacity: 1}, {opacity: 0}], {duration: 400, easing: "ease-out"})
          .finished.then(() => previous.remove());
      }
      paintLook(canvas, look);
      canvas.dataset.look = look.name;
      $("fs-look-current").textContent = look.name;
    }
    const thumbs = $("fs-look-grid").querySelectorAll("canvas");
    thumbs.forEach((thumb, i) => {
      if (thumb.dataset.look !== looks[i].name) {
        paintLook(thumb, looks[i]);
        thumb.dataset.look = looks[i].name;
      }
    });
  }

  function renderFilmStillsWorkbench() {
    const wb = $("film-stills-workbench");
    if (!wb) return;
    const active = state.activePreset === "film_stills";
    if (!active) return setSmoothDrawerVisible(wb, false);

    const bankKey = state.filmStills.bank;
    const bank = FILM_ROLL_BANKS[bankKey] || FILM_ROLL_BANKS.stock_sony;

    for (const b of document.querySelectorAll("#fs-bank-group [data-fs-bank]")) {
      const isCur = b.dataset.fsBank === bankKey;
      b.classList.toggle("active", isCur);
      b.setAttribute("aria-pressed", String(isCur));
    }

    const grid = $("fs-look-grid");
    if (grid.dataset.bank !== bankKey) {
      grid.dataset.bank = bankKey;
      grid.replaceChildren();
      for (const item of bank) {
        const card = document.createElement("button");
        card.type = "button";
        card.dataset.slot = item.slot;
        card.className = "fs-look-card";
        card.title = item.slot + " · " + item.name;
        card.innerHTML = `<canvas width="256" height="160" class="fs-look-canvas" aria-hidden="true"></canvas>
          <span class="fs-look-slot">${escapeHtml(item.slot)}</span>
          <span class="fs-look-name">${escapeHtml(item.name)}</span>`;
        card.addEventListener("click", () => {
          state.filmStills.selectedSlot = item.slot;
          renderFilmStillsWorkbench();
        });
        grid.append(card);
      }
    }
    for (const card of grid.children) {
      const selected = state.filmStills.selectedSlot === card.dataset.slot;
      card.classList.toggle("active", selected);
      card.setAttribute("aria-pressed", String(selected));
    }

    const aspectKey = state.filmStills.aspect;
    const aspectSpec = FS_ASPECT_MAP[aspectKey] || FS_ASPECT_MAP["3:2"];
    for (const b of document.querySelectorAll("#fs-aspect-group [data-fs-aspect]")) {
      const isCur = b.dataset.fsAspect === aspectKey;
      b.classList.toggle("active", isCur);
      b.setAttribute("aria-pressed", String(isCur));
    }
    $("fs-aspect-label").textContent = aspectSpec.label;
    const frame = $("fs-aspect-frame");
    const relative = aspectSpec.ratio / (3 / 2);
    frame.style.width = `${Math.min(relative, 1) * 100}%`;
    frame.style.height = `${Math.min(1 / relative, 1) * 100}%`;
    drawFilmPreview();

    const disabled = new Set(state.config.disabled_modules);
    $("fs-rolls-toggle").checked = !disabled.has("film_rolls") || !disabled.has("film_recipes");
    $("fs-halation-toggle").checked = !disabled.has("film_fx_live") || !disabled.has("stills_fx");
    $("fs-raw-toggle").checked = !disabled.has("pixel_shift") || !disabled.has("raw_stack");
    setSmoothDrawerVisible(wb, true);
    requestAnimationFrame(() => {
      fsBankGlide.sync();
      fsAspectGlide.sync();
    });
  }

  function renderRegionAndQuickSwitches() {
    const fam = effectiveFamily();
    const isPal = fam === "PAL";
    $("region-ntsc").classList.toggle("active", !isPal);
    $("region-ntsc").setAttribute("aria-pressed", String(!isPal));
    $("region-pal").classList.toggle("active", isPal);
    $("region-pal").setAttribute("aria-pressed", String(isPal));
    regionGlide.sync();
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
      $("wake-prereq-text").textContent = state.techDetails
        ? `Requires ${missing.join(", ")}.` : "This preset needs different video settings to restore on wake.";
    } else {
      bar.classList.add("hidden");
    }
  }

  function renderPipeline() {
    if (!state.catalog) return;
    const fam = effectiveFamily();
    const modePills = $("mode-pills");
    const focusMode = modePills.contains(document.activeElement);
    modePills.innerHTML = "";
    for (const m of state.catalog.modes) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "mode-pill" + (state.config.mode === m.id ? " active" : "");
      btn.textContent = m.short_title;
      btn.title = `${m.title} (${m.raster})`;
      btn.addEventListener("click", () => selectMode(m.id));
      btn.setAttribute("aria-pressed", String(state.config.mode === m.id));
      modePills.appendChild(btn);
      if (focusMode && state.config.mode === m.id) btn.focus({ preventScroll: true });
    }
    const curMode = state.catalog.modes.find((m) => m.id === state.config.mode);
    $("mode-raster-badge").textContent = curMode ? curMode.aspect : "";
    $("mode-playback-note").textContent = curMode ? curMode.playback_note : "";

    const ffGrid = $("ff60-grid");
    const focusEngine = ffGrid.contains(document.activeElement);
    $("engine-summary").textContent = "None selected";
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
      btn.setAttribute("aria-pressed", String(state.config.ff60_engine === eng.id));
      ffGrid.appendChild(btn);
      if (state.config.ff60_engine === eng.id) {
        $("engine-summary").textContent = allowed ? eng.label : "Unavailable for this mode";
        if (focusEngine) btn.focus({ preventScroll: true });
      }
    }

    const proCb = $("opt-pro-bitrate");
    const proAllowed = state.config.mode === "4k" || state.config.mode === "menus-only";
    proCb.disabled = !proAllowed;
    proCb.checked = state.config.mode === "multi" ? true : Boolean(state.config.pro_bitrate);
    $("opt-pro-bitrate-note").textContent =
      state.config.mode === "multi"
        ? "Included with 6-Mode Live Open Gate"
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

    $("opt-bt-a2dp").disabled = state.config.mode === "shutter-only";
    $("opt-bt-a2dp").checked = Boolean(state.config.bt_a2dp);

    $("opt-bt-earbud-mic").disabled = state.config.mode === "shutter-only";
    $("opt-bt-earbud-mic").checked = Boolean(state.config.bt_earbud_mic);

    $("opt-field-triggers").disabled = state.config.mode === "shutter-only";
    $("opt-field-triggers").checked = Boolean(state.config.field_triggers);

    $("opt-vintage-lens").disabled = state.config.mode === "shutter-only";
    $("opt-vintage-lens").checked = Boolean(state.config.vintage_lens);

    $("opt-wifi-gallery").disabled = state.config.mode === "shutter-only";
    $("opt-wifi-gallery").checked = Boolean(state.config.wifi_gallery);

    $("opt-apple-live-photo").disabled = state.config.mode === "shutter-only";
    $("opt-apple-live-photo").checked = Boolean(state.config.apple_live_photo);

    $("opt-face-af-burst").disabled = state.config.mode === "shutter-only";
    $("opt-face-af-burst").checked = Boolean(state.config.face_af_burst);

    $("opt-melanin-lab").disabled = state.config.mode === "shutter-only";
    $("opt-melanin-lab").checked = Boolean(state.config.melanin_lab);

    $("opt-af-pro").disabled = state.config.mode === "shutter-only";
    $("opt-af-pro").checked = Boolean(state.config.af_pro);

    $("opt-usb-mic").disabled = state.config.mode === "shutter-only";
    $("opt-usb-mic").checked = Boolean(state.config.usb_mic);

    $("opt-qr-labs").disabled = state.config.mode === "shutter-only";
    $("opt-qr-labs").checked = Boolean(state.config.qr_labs);

    $("opt-srt-monitor").disabled = state.config.mode === "shutter-only";
    $("opt-srt-monitor").checked = Boolean(state.config.srt_monitor);

    $("opt-anamorphic-ibis").disabled = state.config.mode === "shutter-only";
    $("opt-anamorphic-ibis").checked = Boolean(state.config.anamorphic_ibis);

    $("opt-tc-jamsync").disabled = state.config.mode === "shutter-only";
    $("opt-tc-jamsync").checked = Boolean(state.config.tc_jamsync);

    $("opt-freed-vp").disabled = state.config.mode === "shutter-only";
    $("opt-freed-vp").checked = Boolean(state.config.freed_vp);

    $("opt-midi-fiz").disabled = state.config.mode === "shutter-only";
    $("opt-midi-fiz").checked = Boolean(state.config.midi_fiz);
    $("opt-instax-print").disabled = state.config.mode === "shutter-only";
    $("opt-instax-print").checked = Boolean(state.config.instax_print);
    $("opt-rs-gyro").disabled = state.config.mode === "shutter-only";
    $("opt-rs-gyro").checked = Boolean(state.config.rs_gyro);
    $("opt-usb-ssd").disabled = state.config.mode === "shutter-only";
    $("opt-usb-ssd").checked = Boolean(state.config.usb_ssd);
    $("opt-split-lut").disabled = state.config.mode === "shutter-only";
    $("opt-split-lut").checked = Boolean(state.config.split_lut);
    $("opt-cache-rec").disabled = state.config.mode === "shutter-only";
    $("opt-cache-rec").checked = Boolean(state.config.cache_rec);
    $("opt-step-crop").disabled = state.config.mode === "shutter-only";
    $("opt-step-crop").checked = Boolean(state.config.step_crop);
    $("opt-xhalf").disabled = state.config.mode === "shutter-only";
    $("opt-xhalf").checked = Boolean(state.config.xhalf);
    $("opt-provenance").disabled = state.config.mode === "shutter-only";
    $("opt-provenance").checked = Boolean(state.config.provenance);

    $("opt-force-english").disabled = state.config.mode === "shutter-only";
    $("opt-force-english").checked = Boolean(state.config.force_english);

    $("opt-unlock-lang").disabled = state.config.mode === "shutter-only";
    $("opt-unlock-lang").checked = Boolean(state.config.unlock_lang);

    $("opt-tune-grain").disabled = state.config.mode === "shutter-only";
    $("opt-tune-grain").checked = Boolean(state.config.tune_grain);

    $("opt-unfilter-lens").disabled = state.config.mode === "shutter-only";
    $("opt-unfilter-lens").checked = Boolean(state.config.unfilter_lens);

    $("opt-arcade").disabled = state.config.mode === "shutter-only";
    $("opt-arcade").checked = Boolean(state.config.arcade);
    const checked = $("optional-tools").querySelectorAll('input[type="checkbox"]:checked');
    $("options-summary").textContent = checked.length + " selected";
    filterOptions();
  }

  function filterOptions() {
    const query = $("option-search").value.trim().toLowerCase();
    const rows = $("optional-tools").querySelectorAll(".check-row");
    let matches = 0;
    for (const row of rows) {
      row.hidden = !row.textContent.toLowerCase().includes(query);
      if (!row.hidden) matches++;
    }
    $("option-empty").hidden = matches > 0;
  }

  function renderModules() {
    if (!state.catalog) return;
    const disabled = new Set(state.config.disabled_modules);
    const curMode = state.catalog.modes.find((m) => m.id === state.config.mode);
    const isShutterOnly = state.config.mode === "shutter-only";
    const unavailable = (mod) => isShutterOnly
      ? mod.key !== "shutter"
      : mod.open_gate_only &&
        !curMode?.open_gate &&
        !(
          (["allfps", "og6k30p_scope", "sq240p", "og58k_50p", "highfps_scope", "scope120p", "og1080_120p", "og1080_hfr", "gate3_pal50", "og30p_4k", "scope30p_12b"].includes(
            state.config.ff60_engine
          ) && (mod.key === "play2560" || mod.key === "play_cinema")) ||
          ((state.config.ff60_engine === "og6k30p_scope" || state.config.ff60_engine === "og58k_50p") && mod.key === "play57proxy")
        );
    const isEnabled = (mod) => !disabled.has(mod.key) && !unavailable(mod);
    const totalCount = state.catalog.modules.length;
    const enabledCount = state.catalog.modules.filter(isEnabled).length;

    $("customize-count").textContent = `${enabledCount} enabled`;

    const catTabs = $("category-tabs");
    const focusCategory = catTabs.contains(document.activeElement);
    const existingCatGlide = catTabs.querySelector(":scope > .glide-pill");
    catTabs.innerHTML = "";
    if (existingCatGlide) catTabs.appendChild(existingCatGlide);
    const tabs = [{ id: "all", label: "All", enabled: enabledCount, total: totalCount }];
    for (const cat of state.catalog.categories) {
      const items = state.catalog.modules.filter((m) => m.category === cat.id);
      const en = items.filter(isEnabled).length;
      tabs.push({ id: cat.id, label: cat.label, enabled: en, total: items.length });
    }
    for (const t of tabs) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "cat-tab" + (state.activeCategory === t.id ? " active" : "");
      btn.setAttribute("aria-pressed", String(state.activeCategory === t.id));
      btn.innerHTML = `<span>${escapeHtml(t.label)}</span><span class="cat-count">${t.enabled}/${t.total}</span>`;
      btn.addEventListener("click", () => {
        state.activeCategory = t.id;
        state.moduleLimit = MODULE_PAGE_SIZE;
        renderModules();
      });
      catTabs.appendChild(btn);
      if (focusCategory && state.activeCategory === t.id) btn.focus({ preventScroll: true });
    }
    catGlide.sync();

    const q = state.moduleQuery.trim().toLowerCase();
    const grid = $("module-grid");
    const focusKey = grid.contains(document.activeElement) ? document.activeElement.dataset.key : null;
    grid.innerHTML = "";
    const byCat =
      state.activeCategory === "all"
        ? state.catalog.modules
        : state.catalog.modules.filter((m) => m.category === state.activeCategory);
    const shown = q
      ? byCat.filter((m) =>
          `${m.label} ${m.short_label || ""} ${m.description} ${m.plain_summary || ""} ${m.key} ${m.hw_tag || ""}`.toLowerCase().includes(q)
        )
      : byCat;

    const visible = shown.slice(0, state.moduleLimit);
    const remaining = shown.length - visible.length;
    $("clear-filters").hidden = !q && state.activeCategory === "all";
    $("more-modules").hidden = remaining <= 0;
    $("more-modules").textContent = `Show ${Math.min(remaining, MODULE_PAGE_SIZE)} more`;
    $("module-count").textContent = shown.length
      ? `Showing ${visible.length} of ${shown.length} ${shown.length === 1 ? "module" : "modules"}`
      : "No matches. Try another name or clear the filters.";

    for (const mod of visible) {
      const na = unavailable(mod);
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
      if (mod.key === "hw_ctrl") {
        badges.push(`<span class="mod-badge clean">G01 #15 · Tally + 120 Hz EVF</span>`);
      }
      if (mod.key === "vertical_ntsc") {
        badges.push(`<span class="mod-badge clean">Tab 7 · 0 NVRAM</span>`);
      }
      if (mod.key === "ddx_badpixel") {
        badges.push(`<span class="mod-badge clean">G03 #1 · Bad-Pixel DDX</span>`);
      }
      if (mod.key === "auto_recog") {
        badges.push(`<span class="mod-badge clean">G03 #2 · Subject AI</span>`);
      }
      if (mod.key === "focus_hold") {
        badges.push(`<span class="mod-badge clean">G03 #3 · AF-Lock Latch</span>`);
      }
      if (mod.key === "ultra_hdr") {
        badges.push(`<span class="mod-badge clean">G03 #4 · ISO 21496-1</span>`);
      }
      if (mod.key === "ibis_assist") {
        badges.push(`<span class="mod-badge clean">G03 #5 · IBIS + Zoom Pill</span>`);
      }
      if (mod.key === "menu_icons_ux") {
        badges.push(`<span class="mod-badge clean">G03 #6 · 48 Icons + UX</span>`);
      }
      if (mod.key === "proxy_autogate") {
        badges.push(`<span class="mod-badge clean">Auto-Gate · ExcMgr Guard</span>`);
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

      const visibleBadges = state.techDetails
        ? [
            ...badges,
            mod.hw_tag ? `<span class="mod-badge">${escapeHtml(mod.hw_tag)}</span>` : "",
            mod.ram_impact ? `<span class="mod-badge">${escapeHtml(mod.ram_impact)}</span>` : "",
          ].filter(Boolean)
        : badges.filter((b) => b.includes("mod-badge dep") || b.includes(">Open Gate<"));
      const descText = state.techDetails ? mod.description : (mod.plain_summary || mod.description);

      const row = document.createElement("div");
      row.className = "mod-row" + (enabled ? "" : " disabled-card") + (na ? " na-card" : "");
      row.innerHTML = `
        <div class="mod-info">
          <div class="mod-title-line">
            <span class="mod-title">${escapeHtml(mod.short_label || mod.label)}</span>
            ${na ? '<span class="mod-badge">Unavailable in this mode</span>' : visibleBadges.join("")}
          </div>
          <p class="mod-desc">${escapeHtml(descText)}</p>
        </div>
        <button type="button" class="mod-switch" role="switch" aria-checked="${enabled}" aria-label="Toggle ${escapeHtml(mod.label)}"></button>
      `;
      const control = row.querySelector(".mod-switch");
      control.dataset.key = mod.key;
      control.disabled = Boolean(na);
      control.addEventListener("click", () => toggleModule(mod.key));
      grid.appendChild(row);
      if (focusKey === mod.key) control.focus({ preventScroll: true });
    }
  }

  function renderPreflightHints(hints, containerEl, compactCalm = false) {
    containerEl.innerHTML = "";
    const all = hints || [];
    if (compactCalm) {
      // Keep warnings outside the collapsible camera notes.
      renderPreflightHints(all.filter(h => h.severity === "warning"), $("plan-warnings"));
    }
    const list = compactCalm ? all.filter(h => h.severity !== "warning") : all;

    // The camera step already covers USB setup.
    if (compactCalm && !state.techDetails) {
      const auto = list.some((h) => h.id === "proxy_autogate_active");
      for (const h of list) {
        if (["usb_setup", "proxy_autogate_active", "wake_heal_active"].includes(h.id)) continue;
        const div = document.createElement("div");
        div.className = "hint-item";
        if (h.id === "ff60p_32_reminder") {
          div.textContent = "Enable full-frame 4K 60p in Cinema Lab after applying." +
            (auto ? "" : " Set Movie → Proxy Recording = Off for 3:2.");
        } else {
          div.textContent = h.title;
        }
        containerEl.appendChild(div);
      }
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

  // Only an offline check of the current plan counts. Never persist a pass
  // across reloads or infer a USB connection from an earlier session.
  const guide = {
    verified: false, applied: false, failure: "", statusUnavailable: false,
    planError: false, startPending: false, checkingFile: false, checkedFile: "",
    choosingFile: false, manualPath: false,
  };

  function workspaceReady() {
    const ws = state.status?.workspace;
    return Boolean(ws && (typeof ws.needs_setup === "boolean" ? !ws.needs_setup : ws.ready));
  }

  function showVerification(passed) {
    guide.verified = passed;
    guide.applied = false;
    renderGuide();
  }

  function missingTools(ready) {
    const tools = state.status?.tools;
    return (ready ? tools?.suite_available : tools?.setup_available) === false;
  }

  function guideMessage(ready, verified, connected) {
    if (!state.catalog || guide.statusUnavailable) return [
      "Can’t reach Studio Hub", "Check that the local app is running, then retry.",
    ];
    if (!state.status) return ["Checking your workspace…", "Keep the camera unplugged for setup."];
    if (state.activeJobKind === "workspace_setup_run") return ["Preparing your workspace…", "Keep Studio Hub open. You can leave your camera unplugged."];
    if (state.activeJobKind === "selftest") return ["Checking your preset…", "This simulation runs on your computer. Leave USB unplugged."];
    if (state.activeJobKind === "apply") return ["Applying your session…", "Keep the camera powered on and the USB cable connected."];
    if (guide.planError) return ["Check your selection", "Resolve the conflict below, then check your preset again."];
    if (guide.failure) return ["Check the session log", guide.failure];
    if (missingTools(ready)) return [
      ready ? "Session tools missing" : "Setup tools missing",
      "Open Studio Hub from your Project a7C II folder. You can still explore the demo without a camera.",
    ];
    if (guide.choosingFile) return ["Choose BODYDATA.DAT", "Select the update in the file window, or cancel to return here."];
    if (guide.checkingFile) return ["Checking your update…", "This check runs on your computer. Keep USB unplugged."];
    if (!ready) return guide.checkedFile
      ? ["Build your workspace", "This one-time setup uses your verified file. It may download build tools."]
      : ["Set up this computer", "Choose BODYDATA.DAT from Sony’s 2.01 update. Studio Hub will check the file locally."];
    if (!verified) return ["Check your preset offline", "Run a simulation on this computer with USB unplugged. Your camera won’t change."];
    if (guide.applied) return ["Session applied", "Safely disconnect USB, open Cinema Lab in the camera menu and make a short test recording."];
    if (connected) return ["Review before applying", "Check the firmware and charge the battery to at least 40%. You’ll confirm before anything is applied."];
    if (state.lastConnMode === "stuck_service") return ["Reconnect the camera", "Unplug USB and wait three seconds before reconnecting."];
    return ["Connect your camera", "Close other camera apps and check that the battery is at least 40% charged."];
  }

  function renderGuide() {
    const ready = workspaceReady();
    const verified = ready && guide.verified;
    const connected = Boolean(state.status?.connection?.ready_for_usb) && !guide.statusUnavailable;
    const busy = Boolean(state.activeJobId || guide.startPending || guide.checkingFile || guide.choosingFile);
    const offline = guide.statusUnavailable || !state.catalog;
    const missing = !offline && missingTools(ready);
    const unavailable = busy || offline || missing || !state.lastPlan;
    const step = !ready ? 0 : (state.activeJobKind === "apply" || verified) ? 2 : 1;
    const done = verified && guide.applied;
    const building = state.activeJobKind === "workspace_setup_run";
    const runningSession = state.activeJobKind === "selftest" || state.activeJobKind === "apply";
    const showSetup = building || (!ready && Boolean(state.status) && !offline && !missing && !guide.planError);
    const canReview = verified && connected && !done && !missing && !guide.planError;
    const [title, copy] = guideMessage(ready, verified, connected);
    // A periodic USB status refresh must not repeat the live announcement.
    if ($("guide-title").textContent !== title) {
      $("guide-title").textContent = title;
      if (!motionPreference.matches) {
        $("guide-title").parentElement.animate(
          [{ opacity: 0.85, transform: "translateY(5px)" }, { opacity: 1, transform: "translateY(0)" }],
          { duration: 310, easing: "cubic-bezier(.19,1,.22,1)" }
        );
      }
    }
    if ($("guide-copy").textContent !== copy) $("guide-copy").textContent = copy;
    ["step-setup", "step-verify", "step-connect"].forEach((id, index) => {
      const item = $(id);
      const complete = index < step || done;
      item.classList.toggle("complete", complete);
      if (index === step && !done) item.setAttribute("aria-current", "step");
      else item.removeAttribute("aria-current");
      const label = complete ? "✓" : String(index + 1);
      if (item.firstElementChild.textContent !== label) item.firstElementChild.textContent = label;
    });
    $("workspace-setup-card").classList.toggle("hidden", !showSetup);
    $("workspace-setup").querySelector(".setup-file-label").hidden = building;
    $("ws-bodydata-path").readOnly = building || guide.startPending || guide.choosingFile;
    $("ws-path-row").hidden = building || !guide.manualPath;
    const toggle = $("ws-toggle-path");
    toggle.disabled = building || guide.startPending || guide.choosingFile;
    toggle.setAttribute("aria-expanded", String(guide.manualPath));
    const action = guide.manualPath ? "Use file chooser" : guide.checkedFile ? "Change file" : "Paste a file path";
    if (toggle.textContent !== action) toggle.textContent = action;
    $("btn-ws-browse").hidden = !showSetup || building || guide.manualPath || Boolean(guide.checkedFile);
    $("btn-ws-browse").disabled = busy || offline;
    $("btn-ws-browse").setAttribute("aria-busy", String(guide.choosingFile || guide.checkingFile));
    $("btn-ws-check-file").hidden = !showSetup || building || !guide.manualPath || Boolean(guide.checkedFile);
    $("btn-ws-run-build").hidden = !showSetup || !guide.checkedFile || building;
    $("guide-demo").hidden = !missing;
    for (const id of ["btn-ws-run-build", "btn-ws-check-file", "btn-ws-verify-sha", "btn-ws-check", "btn-ws-install-deps"]) {
      $(id).disabled = busy || offline;
    }
    $("btn-guide-retry").hidden = building || runningSession || (!offline && !guide.planError && !missing);
    $("btn-guide-retry").disabled = busy;
    $("btn-guide-retry").textContent = offline ? "Retry connection" : missing ? "Check tools again" : "Check selection again";
    $("verify-graphic").hidden = building || runningSession || !ready || verified || offline || missing || Boolean(guide.failure) || guide.planError;
    $("guide-log").hidden = !guide.failure;
    $("camera-guide").hidden = !verified || connected || done || offline || missing || busy;
    $("btn-rescan").hidden = $("camera-guide").hidden;
    $("btn-rescan").disabled = busy;
    $("verification-result").hidden = !verified;
    $("plan-duration").parentElement.hidden = !verified || done;
    $("btn-selftest").hidden = offline || missing || (guide.planError && state.activeJobKind !== "selftest") || (!ready && !state.techDetails);
    $("btn-selftest").disabled = unavailable;
    $("btn-selftest").classList.toggle("btn-primary", ready && !verified);
    $("btn-selftest").classList.toggle("btn-secondary", !ready || verified);
    $("btn-selftest").textContent = state.activeJobKind === "selftest" ? "Checking…" : verified ? "Verify again" : "Verify Offline";
    for (const id of ["btn-apply", "btn-custom-apply"]) {
      $(id).hidden = !canReview;
      $(id).disabled = !canReview || unavailable;
    }
    $("module-next").textContent = verified
      ? "Offline check passed for these settings."
      : ready ? "Check this selection offline before connecting." : "Prepare the workspace in Quick Install to check this selection.";
    $("review-install").classList.toggle("btn-primary", !canReview);
    $("review-install").classList.toggle("btn-secondary", canReview);
    $("activity-drawer").hidden = !state.lastJobId && !state.techDetails && !$("activity-log").childElementCount;
    const extras = [
      ["quick-imola-toggle", "4K detail"], ["quick-force-en-toggle", "English menus"],
      ["quick-autorestore-toggle", "Auto-Restore"],
    ].filter(([id]) => $(id).checked).map(([, label]) => label);
    $("extra-summary").textContent = extras.length ? extras.join(" · ") + " on" : "4K detail, menu language and Auto-Restore";
  }

  let planSequence = 0;
  async function refreshPlanFromServer() {
    // A late response from an earlier choice must not replace the current preview.
    const request = ++planSequence;
    state.lastPlan = null;
    guide.planError = false;
    guide.failure = "";
    showVerification(false);
    $("plan-duration").textContent = "—";
    $("plan-warnings").replaceChildren();
    $("preflight-hints").replaceChildren();
    for (const id of ["btn-apply", "btn-custom-apply", "btn-selftest", "btn-copy-cli", "btn-copy-quick-cli", "btn-copy-exact-cmd"]) {
      $(id).disabled = true;
    }
    $("cli-command-code").textContent = "";
    $("quick-cli-preview").textContent = "";
    let res;
    try {
      res = await apiPost("/api/plan", cloneConfigForApi("go"), true);
    } catch {
      res = { ok: false, data: { error: "Could not check this selection. Check the local connection and try again." } };
    }
    if (request !== planSequence) return;
    const errBox = $("preflight-errors");
    const hintsWrap = $("preflight-hints");
    const customError = $("custom-plan-error");
    if (!res.ok) {
      $("step-list").replaceChildren();
      $("step-accordion-count").textContent = "";
      guide.planError = true;
      renderGuide();
      errBox.textContent = res.data.errors?.join(" ") || res.data.error || "Review your selection.";
      errBox.classList.remove("hidden");
      customError.textContent = errBox.textContent;
      customError.classList.remove("hidden");
      hintsWrap.innerHTML = "";
      return;
    }

    const plan = res.data;
    state.lastPlan = plan;
    for (const id of ["btn-copy-cli", "btn-copy-quick-cli", "btn-copy-exact-cmd"]) {
      $(id).disabled = !plan.command;
    }
    errBox.classList.add("hidden");
    customError.classList.add("hidden");

    updateInstallSubtitle(plan);

    $("step-accordion-count").textContent = `${plan.total_steps} steps`;
    if (!state.activeJobId) {
      $("progress-counter").textContent = `0 / ${plan.total_steps}`;
      $("install-job-counter").textContent = `0 / ${plan.total_steps}`;
    }

    renderGuide();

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

  function updateInstallSubtitle(plan) {
    if (!plan) return;
    $("plan-duration").textContent = `~${plan.estimated_seconds}s to apply`;
    const regionText = plan.family === "PAL" ? "PAL 25p/50p" : "NTSC 24p/60p";
    const wakeText = plan.wake_heal.active ? "Wake-Heal on" : "Cold-boot reset";
    $("install-subtitle").textContent = state.techDetails
      ? `${regionText} · ${plan.total_steps} volatile RAM steps · ~${plan.estimated_seconds}s · ${wakeText}`
      : "Set up temporary tools for your Sony a7C II. Start with USB unplugged.";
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

  const copyFlashTimers = new WeakMap();
  function flashCopiedButton(btn, fallbackLabel = "Copy") {
    if (!btn) return;
    if (!btn.dataset.origLabel) {
      btn.dataset.origLabel = (btn.textContent || fallbackLabel).trim() || fallbackLabel;
    }
    const prev = copyFlashTimers.get(btn);
    if (prev) clearTimeout(prev);
    btn.textContent = "Copied";
    btn.classList.add("is-copied");
    const timer = setTimeout(() => {
      btn.textContent = btn.dataset.origLabel || fallbackLabel;
      btn.classList.remove("is-copied");
      copyFlashTimers.delete(btn);
    }, 1800);
    copyFlashTimers.set(btn, timer);
  }

  async function copyTextWithFeedback(text, btn, toastMsg) {
    if (!text) return;
    let ok = false;
    try {
      if (navigator.clipboard && typeof navigator.clipboard.writeText === "function") {
        await navigator.clipboard.writeText(text);
        ok = true;
      }
    } catch {
      ok = false;
    }
    if (!ok) {
      const ta = document.createElement("textarea");
      try {
        ta.value = text;
        ta.setAttribute("readonly", "");
        ta.style.position = "fixed";
        ta.style.opacity = "0";
        document.body.appendChild(ta);
        ta.select();
        ok = document.execCommand("copy");
      } catch {
        ok = false;
      } finally {
        ta.remove();
        btn?.focus({ preventScroll: true });
      }
    }
    if (!ok) {
      showToast("Clipboard unavailable. Select the text and copy it manually.");
      return;
    }
    if (btn) flashCopiedButton(btn);
    if (toastMsg) showToast(toastMsg);
  }

  const TWO_CORE_OR_120P_ENGINES = new Set([
    "gate2g",
    "allfps",
    "scope120p",
    "og1080_120p",
    "og1080_hfr",
    "sq240p",
    "og6k30p_scope",
    "og58k_50p",
    "pal50_ff",
    "gate3_pal50",
  ]);

  function buildContextualPreflightHints() {
    const hints = [];
    const cfg = state.config;
    const disabled = new Set(cfg.disabled_modules || []);
    const isShutterOnly = cfg.mode === "shutter-only";

    if (!isShutterOnly && !disabled.has("pixel_shift")) {
      hints.push({
        badge: "Pixel Shift",
        tone: "info",
        text: state.techDetails
          ? "Pixel Shift requires Stills P/A/S/M · E-Shutter/Silent · RAW · Single · Flash Off"
          : "Stills P/A/S/M, silent shutter, RAW, single shot, flash off.",
      });
    }
    if (!isShutterOnly && TWO_CORE_OR_120P_ENGINES.has(cfg.ff60_engine)) {
      const autoGateOn = !disabled.has("proxy_autogate");
      hints.push({
        badge: state.techDetails ? "120p / 2-Core" : "Movie",
        tone: autoGateOn ? "info" : "warn",
        text: autoGateOn
          ? "Set Proxy Recording = Off. Auto-Gate is active."
          : "Set Proxy Recording = Off",
      });
    }
    if (!isShutterOnly && cfg.bt_earbud_mic) {
      hints.push({
        badge: "BT Earbuds Mic",
        tone: "warn",
        text: "Run Row 1 Probe BCM4339 SCO (5s) first",
      });
    }
    if (!isShutterOnly && cfg.melanin_lab) {
      hints.push({
        badge: "Melanin Lab",
        tone: "info",
        text: "Set Embed LUT = Off before engaging MST 1–10 False Color",
      });
    }
    if (!isShutterOnly && cfg.wifi_gallery) {
      hints.push({
        badge: "Wi-Fi Gallery",
        tone: "info",
        text: "Read-only SD HTTP gallery over camera Wi-Fi (0 NAND)",
      });
    }
    if (!isShutterOnly && cfg.usb_mic) {
      hints.push({
        badge: "USB-C Mic",
        tone: "info",
        text: "Run Row 1 Probe UAC2 first; shares BTAB 48 kHz audio ring",
      });
    }
    if (!isShutterOnly && cfg.srt_monitor) {
      hints.push({
        badge: "SRT Monitor",
        tone: "info",
        text: "Connect camera Wi-Fi; AES-128 SRT :9000 + PIN-locked MJPEG :8089",
      });
    }
    if (!isShutterOnly && cfg.anamorphic_ibis) {
      hints.push({
        badge: "Anamorphic IBIS",
        tone: "info",
        text: "Select squeeze ratio in Standby (REC-guarded CP axis scale)",
      });
    }
    if (!isShutterOnly && cfg.tc_jamsync) {
      hints.push({
        badge: "TC Jam-Sync",
        tone: "info",
        text: "2 s 3.5 mm LTC jam-and-unplug (native tmcd) or LAN UDP :9042 via tools/tc_beacon_sender.py",
      });
    }
    if (!isShutterOnly && cfg.freed_vp) {
      hints.push({
        badge: "FreeD VP",
        tone: "info",
        text: "RFC1918 LAN UDP @ 60 Hz (2-axis 1-deg IMU + lens telemetry) + REC-stop camdkit JSON",
      });
    }
    if (!isShutterOnly && cfg.midi_fiz) {
      hints.push({
        badge: "USB-C MIDI FIZ",
        tone: "info",
        text: "Run Probe USB-C MIDI first; customize CCs via /PRIVATE/CINEMALAB/MIDI.CFG",
      });
    }
    if (!isShutterOnly && cfg.instax_print) {
      hints.push({
        badge: "Instax BLE Print",
        tone: "info",
        text: "Power on Instax Mini / Square / Wide Link -> Scan & Pair -> Print Latest or Dry-Run (0 Film)",
      });
    }
    if (!isShutterOnly && (cfg.ff60_engine === "lowrs" || cfg.rs_gyro)) {
      hints.push({
        badge: "Rolling Shutter Lab",
        tone: "info",
        text: "Toggle live in MENU -> Shooting -> Image Stabilization -> Rolling Shutter Lab (starts Default-OFF)",
      });
    }
    if (!isShutterOnly && cfg.usb_ssd) {
      hints.push({
        badge: "USB-C SSD Rec",
        tone: "info",
        text: "Connect exFAT USB-C SSD -> MENU -> Setup -> Setup Option -> USB-C SSD Rec (Host/VBUS Probe -> Mount & Bench -> Movie Rec -> Safe Eject)",
      });
    }
    if (!isShutterOnly && cfg.split_lut) {
      hints.push({
        badge: "Split LUT Compare",
        tone: "info",
        text: "Toggle live 50/50 split-screen LUT compare in MENU -> Shooting -> Split LUT Compare (Tab 2 G06)",
      });
    }
    if (!isShutterOnly && cfg.cache_rec) {
      hints.push({
        badge: "Video Pre-Record",
        tone: "info",
        text: "Enable 3s/5s/10s rolling pre-record in MENU -> Shooting -> Media -> Cache Rec (Pre-Rec); saves .MOV to DCIM/103PREC/",
      });
    }
    if (!isShutterOnly && cfg.step_crop) {
      hints.push({
        badge: "Digital Teleconverter",
        tone: "info",
        text: "Choose 1.4x (16.8MP) or 2.0x (8.3MP) in MENU -> Shooting -> Image Quality/Rec -> Step Crop Shooting; exports to DCIM/104CROP/",
      });
    }
    if (!isShutterOnly && cfg.xhalf) {
      hints.push({
        badge: "X-Half Diptych",
        tone: "info",
        text: "Start a 12/24/36-exposure roll in Cinema Lab -> Pro Lab -> X-Half Diptych; pairs side-by-side JPEGs on SD (0 NAND/NVRAM)",
      });
    }
    if (!isShutterOnly && cfg.provenance) {
      hints.push({
        badge: "Ed25519 Provenance",
        tone: "info",
        text: "Generates .prov.json SHA-256 + Ed25519 sidecars on SD; verify captures in Post Bridge -> Authenticity",
      });
    }
    return hints;
  }

  function renderContextualPreflightHints() {
    const strip = $("context-preflight-strip");
    const list = $("context-preflight-list");
    if (!strip || !list) return;
    const hints = buildContextualPreflightHints();
    $("context-warnings").replaceChildren();
    list.innerHTML = "";
    if (hints.length === 0) {
      strip.classList.add("hidden");
      return;
    }
    for (const h of hints) {
      const item = document.createElement("div");
      item.className = "context-hint-item" + (h.tone === "warn" ? " is-warn" : "");
      const badge = document.createElement("span");
      badge.className = "context-hint-badge";
      badge.textContent = h.badge;
      const msg = document.createElement("span");
      msg.className = "context-hint-text";
      msg.textContent = h.text;
      item.appendChild(badge);
      item.appendChild(msg);
      (h.tone === "warn" ? $("context-warnings") : list).appendChild(item);
    }
    strip.classList.toggle("hidden", !list.childElementCount);
  }

  function syncAll(quickPick = null) {
    state.activeQuickPick = quickPick;
    renderPresets();
    renderRegionAndQuickSwitches();
    renderWakeHeal();
    renderPipeline();
    renderModules();
    renderContextualPreflightHints();
    void refreshPlanFromServer();
  }

  /* ── CAMERA USB STATUS POLLING ──────────────────────────────────────── */

  let statusSequence = 0;
  async function pollStatus() {
    const request = ++statusSequence;
    try {
      const st = await apiGet("/api/status");
      if (request !== statusSequence) return;
      const wasReady = workspaceReady();
      guide.statusUnavailable = false;
      state.status = st;
      if (wasReady !== workspaceReady() && state.activeJobKind !== "workspace_setup_run") {
        guide.verified = false;
        guide.applied = false;
        guide.checkedFile = "";
      }
      state.macosUsbNeedsAdmin = Boolean(st.macos_usb_needs_admin);
      state.macosHasTty = Boolean(st.macos_has_tty);
      state.macosUsbElevationMode = st.macos_usb_elevation_mode || "auto";
      const conn = st.connection || {};
      const pill = $("conn-pill");
      pill.dataset.led = conn.led || "amber";
      const labelMap = {
        mass_storage: "Camera Connected",
        service_mode: "Service Mode",
        stuck_service: "Replug USB",
        offline_sim: "Offline",
      };
      $("conn-pill-text").textContent = labelMap[conn.mode] || conn.pill || "Offline";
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
        const expected = Number(ws.helpers_expected || 422);
        if (!needsSetup && state.activeJobKind !== "workspace_setup_run") {
          wsCard.classList.add("hidden");
          if (wsReadyPill) {
            wsReadyPill.classList.remove("hidden");
            $("workspace-ready-text").textContent = state.techDetails
              ? `Workspace ready · ${built} of ${expected} built`
              : "Workspace ready";
          }
        } else {
          wsCard.classList.remove("hidden");
          if (wsReadyPill) wsReadyPill.classList.add("hidden");
          $("ws-status-badge").textContent = `${built} / ${expected} built`;
          $("ws-chk-upstream").textContent = `${ws.upstream_present && ws.runtime_patches_ok ? "✓" : "○"} Upstream USB transport (a7cii-open-gate-test)`;
          $("ws-chk-fw").textContent = `${ws.firmware_unpacked ? "✓" : "○"} Official Sony Ver. 2.01 firmware unpacked locally`;
          const minFlagship = Number(ws.helpers_min_flagship || 253);
          $("ws-chk-helpers").textContent = `${built >= minFlagship ? "✓" : "○"} Compiled local helper_c2/*.so modules (${built} / ${expected})`;
          $("ws-cli-snippet").textContent = `${ws.cli_install_deps}\n${ws.cli_bootstrap}`;
          if (ws.expected_bodydata_sha256) {
            const h = String(ws.expected_bodydata_sha256);
            $("ws-sha-hint").textContent = `Expected SHA-256: ${h.slice(0, 8)}…${h.slice(-6)}`;
          }
        }
      }

      renderGuide();
      await refreshWatchStatus();
    } catch {
      if (request !== statusSequence) return;
      guide.statusUnavailable = true;
      $("conn-pill").dataset.led = "crimson";
      $("conn-pill-text").textContent = "Disconnected";
      renderGuide();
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
    renderGuide();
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

    $("ws-build-progress-wrap").classList.toggle("hidden", state.activeJobKind !== "workspace_setup_run");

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

  function attachJobStream(job, expandDrawer = false, checkedPlan = null) {
    guide.failure = "";
    state.activeJobId = job.job_id;
    state.activeJobKind = job.kind || null;
    state.lastJobId = job.job_id;
    $("doctor-analyze-job-btn").disabled = false;
    if (expandDrawer) {
      setActivityExpanded(true);
    }
    setJobStateUi("running", "Running");
    if (expandDrawer && state.activeView === "install" && !state.modalJobMode) {
      const reveal = () => {
        if (state.activeView === "install" && state.activityExpanded && !state.modalJobMode) {
          $("activity-drawer").scrollIntoView({ block: "nearest" });
        }
      };
      const opening = drawerAnims.get($("activity-body"));
      if (opening) opening.addEventListener("finish", reveal, { once: true });
      else reveal();
    }
    updateProgress(job.step, job.total_steps, job.title);
    appendLog(`── ${job.title} ──`);

    if (state.activeSource) {
      state.activeSource.close();
      state.activeSource = null;
    }

    let streamKind = job.kind || (job.action === "putback" ? "putback" : job.action === "putback_selftest" ? "putback_selftest" : null);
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
        const frameKind = d.kind || (d.action === "putback" ? "putback" : d.action === "putback_selftest" ? "putback_selftest" : null);
        if (frameKind) {
          streamKind = frameKind;
          state.activeJobKind = frameKind;
        }
        updateProgress(d.step, d.total_steps, d.label);
      } catch {
        /* ignore */
      }
    });

    es.addEventListener("done", (ev) => {
      const fallbackKind = streamKind || state.activeJobKind;
      es.close();
      state.activeSource = null;
      state.activeJobId = null;
      state.activeJobKind = null;
      try {
        const d = JSON.parse(ev.data);
        const finishedKind = d.kind || (d.action === "putback" ? "putback" : d.action === "putback_selftest" ? "putback_selftest" : fallbackKind);
        if (["workspace_setup_run", "selftest", "apply"].includes(finishedKind) && d.status !== "succeeded") {
          guide.failure = finishedKind === "apply"
            ? "The session didn’t finish. Stop and check recovery guidance before recording."
            : "The check or setup didn’t finish. Review the error before trying again.";
          guide.verified = false;
          guide.applied = false;
        }
        if (finishedKind === "putback") {
          if (d.status === "succeeded" && d.recovery_status === "restored") {
            setJobStateUi("passed", "Restored");
            showToast("Restored — verified fresh stock readback, helper absent, and session matched.");
          } else if (d.status === "cancelled") {
            setJobStateUi("failed", "Recovery unverified");
            showToast("Put-Back cancelled — Recovery unverified. Pull battery 10–15 s for stock reset.");
          } else {
            setJobStateUi("failed", "Recovery unverified");
            showToast(d.error || "Recovery unverified — pull battery 10–15 s to restore stock.");
          }
        } else if (finishedKind === "putback_selftest") {
          if (d.status === "succeeded") {
            setJobStateUi("passed", "Simulation passed");
            showToast("Put-Back simulation passed (0 USB touched — camera RAM was NOT modified or restored).");
          } else if (d.status === "cancelled") {
            setJobStateUi("neutral", "Cancelled");
          } else {
            setJobStateUi("failed", "Simulation failed");
            showToast(d.error || "Put-Back simulation reported an error.");
          }
        } else if (d.status === "succeeded") {
          setJobStateUi("passed", "Passed");
          if (finishedKind === "selftest" && checkedPlan === planSequence) showVerification(true);
          if (finishedKind === "apply") {
            if (checkedPlan === planSequence) {
              guide.applied = true;
              renderGuide();
              showToast("Operation completed.");
            } else {
              showToast("Previous session applied. Verify your updated selection before applying again.");
            }
          } else if (finishedKind !== "selftest") {
            showToast(finishedKind === "workspace_setup_run" ? "Workspace build finished." : "Operation completed.");
          }
          if (finishedKind === "workspace_setup_run" || finishedKind === "workspace_check") {
            void pollStatus();
          }
        } else if (d.status === "cancelled") {
          setJobStateUi("neutral", "Cancelled");
        } else {
          setJobStateUi("failed", "Failed");
          if (d.macos_usb_error_kind === "tcc_interface_denied") {
            showToast(d.error || "macOS TCC denied IOUSBHostInterface after osascript detach — launch Studio Hub from Terminal (sudo -k -H) or run the single sudo command in Terminal.");
          } else if (d.macos_usb_error_kind === "admin_cancelled") {
            showToast("macOS administrator authorization cancelled — zero USB changes were made.");
          } else if (d.needs_macos_admin || d.macos_usb_error_kind === "needs_driver_detach_admin") {
            showToast(d.error || "macOS held USB Mass Storage — enable 'Authorize macOS USB driver detach' and retry (server stays unprivileged).");
          } else {
            showToast(d.error || "Operation reported an error.");
          }
        }
        if (d.telemetry_rows && d.telemetry_rows.length) {
          renderTelemetryTable(d.telemetry_rows);
        }
        if (d.artifact_url) {
          void refreshScreenGrabImage();
        }
      } catch {
        if (fallbackKind === "putback") {
          setJobStateUi("failed", "Recovery unverified");
          showToast("Put-Back stream ended with unreadable status — Recovery unverified. Pull battery 10–15 s to restore stock.");
        } else {
          setJobStateUi("failed", "Status error");
          showToast("Operation finished with unreadable status. Check the log before retrying.");
        }
      }
    });

    es.onerror = () => {
      if (es.readyState === EventSource.CLOSED && state.activeJobId) {
        const lostKind = streamKind || state.activeJobKind;
        state.activeJobId = null;
        state.activeJobKind = null;
        if (lostKind === "putback") {
          guide.failure = "Put-Back connection lost — Recovery unverified. Pull battery 10–15 s to restore stock.";
          guide.verified = false;
          setJobStateUi("failed", "Recovery unverified");
          showToast("Put-Back connection lost — Recovery unverified. Pull battery 10–15 s to restore stock.");
        } else {
          guide.failure = "The connection was lost. Check the result before trying again.";
          guide.verified = false;
          setJobStateUi("neutral", "Disconnected");
        }
      }
    };
  }

  async function launchJob(kind, options = {}) {
    if (state.activeJobId || guide.startPending || guide.checkingFile || guide.choosingFile) {
      showToast("An operation is already running.");
      return false;
    }
    const checkedPlan = planSequence;
    guide.startPending = true;
    guide.failure = "";
    if (kind === "selftest") showVerification(false);
    else renderGuide();
    const isLiveUsbKind = kind === "apply" || kind === "telemetry" || kind === "putback" || kind === "screen_grab";
    const elevateMacosUsb = isLiveUsbKind
      ? (options.elevateMacosUsb !== undefined ? Boolean(options.elevateMacosUsb) : Boolean(state.macosUsbNeedsAdmin))
      : false;
    const macosElevationMode = isLiveUsbKind
      ? (options.macosElevationMode || $("confirm-macos-elev-mode")?.value || "auto")
      : "auto";
    const res = await apiPost(
      "/api/jobs",
      {
        kind,
        config: cloneConfigForApi(kind === "apply" ? "go" : kind === "putback" ? "putback" : "selftest"),
        elevate_macos_usb: elevateMacosUsb,
        macos_elevation_mode: macosElevationMode,
      },
      true
    ).catch(() => ({ ok: false, data: { error: "Couldn’t reach Studio Hub. Check the local connection." } }));
    guide.startPending = false;
    if (!res.ok) {
      appendLog(`FAIL  ${res.data.error || "Request rejected."}`);
      if (kind === "selftest" || kind === "apply") guide.failure = res.data.error || "Could not start the session.";
      renderGuide();
      showToast(res.data.error || "Could not start job.");
      return false;
    }
    attachJobStream(res.data, Boolean(options.expandDrawer), checkedPlan);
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
    const res = await apiPost("/api/mlut/inspect", { cube_text: text, filename }, true);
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
    for (const rawHex of res.data.swatches || []) {
      const hex = String(rawHex ?? "").trim();
      if (!SAFE_HEX_RE.test(hex)) continue;
      const sw = document.createElement("span");
      sw.style.background = hex;
      sw.title = hex;
      strip.appendChild(sw);
    }

    $("mlut-dryrun-btn").disabled = false;
    $("mlut-push-btn").disabled = false;
    $("drawer-mlut-tools").open = true;
    showToast(`Loaded ${res.data.title} (${res.data.grid_size}³).`);
  }

  async function pushMlut(liveUsb, options = {}) {
    if (!state.mlut.cubeText) return false;
    const elevateMacosUsb = liveUsb
      ? (options.elevateMacosUsb !== undefined ? Boolean(options.elevateMacosUsb) : Boolean(state.macosUsbNeedsAdmin))
      : false;
    const macosElevationMode = liveUsb
      ? (options.macosElevationMode || $("confirm-macos-elev-mode")?.value || "auto")
      : "auto";
    const payload = {
      cube_text: state.mlut.cubeText,
      filename: state.mlut.filename || "custom.cube",
      slot: state.mlut.slot,
      name: $("mlut-name-input").value.trim(),
      go: $("mlut-go-check").checked,
      disp_lut: $("mlut-disp-check").checked,
      usb_send: liveUsb,
      elevate_macos_usb: elevateMacosUsb,
      macos_elevation_mode: macosElevationMode,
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

  let modalCloseTimer = null;
  let modalTrigger = null;

  function showConfirmModal() {
    const modal = $("confirm-modal");
    modalTrigger = document.activeElement;
    modal.classList.remove("hidden");
    modal.inert = false;
    $("hub-shell").inert = true;
    modal.querySelector(".modal-card").scrollTop = 0;
    $("confirm-close").focus({ preventScroll: true });
    if (motionPreference.matches) {
      modal.setAttribute("data-open", "true");
    } else {
      modal.setAttribute("data-open", "false");
      requestAnimationFrame(() => {
        if (!modal.inert) modal.setAttribute("data-open", "true");
      });
    }
  }

  function openConfirmModal(opts) {
    clearTimeout(modalCloseTimer);
    state.modalJobMode = false;
    state.pendingConfirm = opts;

    $("confirm-eyebrow").textContent = opts.eyebrow || "Pre-Flight Check";
    $("confirm-title").textContent = opts.title;
    $("confirm-summary").textContent = opts.summary;
    $("confirm-cli").textContent = opts.cliText;
    $("confirm-go").textContent = opts.goLabel || "I Accept Risk — Proceed";

    const hints = opts.hints || state.lastPlan?.preflight_hints || [];
    renderPreflightHints(hints, $("modal-preflight-list"));

    const macWrap = $("confirm-macos-admin-wrap");
    const macBox = $("confirm-macos-admin");
    const macSub = $("confirm-macos-admin-sub");
    const macModeSel = $("confirm-macos-elev-mode");
    if (macWrap && macBox) {
      const showMac = Boolean(state.macosUsbNeedsAdmin && opts.isLiveUsb !== false);
      macWrap.classList.toggle("hidden", !showMac);
      macBox.checked = showMac;
      if (macSub) {
        macSub.textContent = state.macosHasTty
          ? "Prompts once in the launching Terminal (`sudo -k -H`) to preserve macOS TCC USB interface access. Studio Hub stays unprivileged."
          : "No Terminal TTY detected (osascript fallback). On recent macOS releases TCC may block IOUSBHostInterface after detach — for 100% reliability, launch from Terminal or copy the single `sudo -k -H` command below.";
      }
      if (macModeSel) {
        macModeSel.value = "auto";
      }
    }

    $("modal-confirm-body").classList.remove("hidden");
    $("modal-progress-body").classList.add("hidden");
    showConfirmModal();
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
    if (!$("confirm-modal").classList.contains("hidden")) $("confirm-close").focus();
  }

  function closeConfirmModal() {
    clearTimeout(modalCloseTimer);
    const modal = $("confirm-modal");
    modal.setAttribute("data-open", "false");
    modal.inert = true;
    $("hub-shell").inert = false;
    const canFocusTrigger =
      modalTrigger?.isConnected &&
      !modalTrigger.disabled &&
      modalTrigger.getClientRects().length > 0;
    if (canFocusTrigger) {
      modalTrigger.focus({ preventScroll: true });
    } else {
      const fallback =
        (state.activeView === "install" && $("guide-title")?.getClientRects().length ? $("guide-title") : null) ||
        document.querySelector(`#view-${state.activeView} .view-title`) ||
        $("guide-title");
      if (fallback) {
        if (!fallback.hasAttribute("tabindex")) fallback.tabIndex = -1;
        fallback.focus({ preventScroll: true });
      }
    }
    modalTrigger = null;
    state.modalJobMode = false;
    state.pendingConfirm = null;
    if (motionPreference.matches) {
      modal.classList.add("hidden");
    } else {
      modalCloseTimer = setTimeout(() => modal.classList.add("hidden"), 180);
    }
  }

  async function cancelActiveJob() {
    if (!state.activeJobId) return;
    const res = await apiPost(`/api/jobs/${state.activeJobId}/cancel`, {}, true).catch(() => ({ ok: false, data: {} }));
    if (!res.ok || res.data?.cancelled === false) {
      showToast(res.data?.error || "Active elevated USB job cannot be safely terminated; wait for it to finish.");
      return;
    }
    showToast("Cancellation requested.");
  }

  function openApplyModal() {
    const cmdObj = state.lastPlan?.command || {};
    const cli = state.macosUsbNeedsAdmin
      ? (cmdObj.posix_sudo_tty || cmdObj.posix_sudo || cmdObj.posix || "")
      : (state.cliShell === "posix" ? (cmdObj.posix || "") : (cmdObj.powershell || ""));
    const steps = state.lastPlan?.total_steps || 0;
    openConfirmModal({
      eyebrow: "USB Pre-Flight",
      title: "Apply to Camera (USB)",
      summary: `This session runs ${steps} steps in temporary memory. Leave power and USB connected until it finishes.`,
      cliText: cli,
      isLiveUsb: true,
      goLabel: "I Accept Risk — Apply Over USB",
      onConfirm: async () => {
        const elevateMacosUsb = Boolean($("confirm-macos-admin")?.checked);
        transitionModalToProgress("Applying to Camera");
        const ok = await launchJob("apply", { expandDrawer: true, elevateMacosUsb });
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

  // Keep each tool mounted so changing tasks preserves files, filters and results.
  function selectTool(group, id) {
    for (const button of group.querySelectorAll("button")) {
      const panel = $(button.getAttribute("aria-controls"));
      if (!panel) continue;
      const selected = panel.id === id;
      button.setAttribute("aria-pressed", String(selected));
      panel.hidden = !selected;
      if (panel.tagName === "DETAILS") panel.open = selected;
    }
  }

  function initTools(group) {
    const buttons = Array.from(group.querySelectorAll("button"));
    for (const button of buttons) {
      const id = button.getAttribute("aria-controls");
      button.hidden = !$(id);
      button.addEventListener("click", () => selectTool(group, id));
    }
    selectTool(group, buttons[0].getAttribute("aria-controls"));
  }

  function openDoctorTool(id) {
    selectTool(document.querySelector("#doctor-root .task-switch"), id);
    switchView("diagnostics");
  }

  function revealTarget(target) {
    if (!target) return;
    if (!target.matches("button, input, select, summary, a[href]")) target.tabIndex = -1;
    target.focus({ preventScroll: true });
    target.scrollIntoView({ block: "nearest", behavior: motionPreference.matches ? "instant" : "smooth" });
  }

  function showRestoreSettings() {
    switchView("install");
    $("extra-settings").open = true;
    revealTarget($("quick-autorestore-toggle"));
  }

  function showReference(id) {
    switchView("safety");
    const panel = $(id);
    panel.open = true;
    revealTarget(panel.querySelector("summary"));
  }

  function showGuide() {
    switchView("install");
    revealTarget($("guide-title"));
    document.querySelector(".review-card").scrollIntoView({ block: "nearest" });
  }

  // Finder entries navigate only. No entry starts a job or changes settings.
  function bindFinder() {
    const dialog = $("tool-finder");
    const field = $("finder-query");
    const results = $("finder-results");
    const entries = [
      ["Set up or verify a session", "install", "start firmware file bodydata.dat check offline usb", showGuide],
      ["Find a module", "custom", "features video shutter search modes", () => { switchView("custom"); revealTarget($("mod-search")); }],
      ["Compare a look", "luts", "lut film color demo still preview monitor"],
      ["Copy photos and videos", "post-bridge", "card sd footage media backup organize clips", "media-organizer-card"],
      ["Read a session log", "diagnostics", "doctor errors failed history output activity", "session-output"],
      ["Safety & recovery", "safety", "reset restore stock battery end session help"],
      ["About Pilot-AP", "pilot", "startup boot experimental persistent nand risks"],
      ["Camera missing over USB", "safety", "connect connection cable offline driver trouble", () => showReference("safe-usb")],
      ["Set video region", "install", "ntsc pal 25p 50p 60p", () => { switchView("install"); revealTarget($("quick-pal-toggle")); }],
      ["Find Auto-Restore settings", "install", "wake sleep reload battery swap", showRestoreSettings],
      ["End a temporary session", "safety", "remove reset battery stock", () => showReference("safe-reset")],
      ["Build a timeline", "post-bridge", "export resolve fcpxml edit", "timeline-card"],
      ["Export reports and VFX data", "post-bridge", "production report", "w32-prod-vfx-card"],
      ["Work with CinemaDNG", "post-bridge", "validate raw burst package", "cdng-studio-card"],
      ["Sync with QR codes", "post-bridge", "timecode clock", "drawer-qr-sync"],
      ["Analyze a log file", "diagnostics", "doctor error crash report paste", "doctor-card"],
      ["Check temperature and battery", "diagnostics", "thermal heat power csv", "thermal-chart-card"],
      ["Read camera telemetry", "diagnostics", "active modules", "telemetry-card"],
    ];
    const normalize = (s) => s.toLowerCase().replace(/[-_.]/g, " ");
    function renderResults() {
      const query = normalize(field.value).trim().split(/\s+/);
      const matches = entries.filter(([label, view, keywords]) => {
        const names = normalize(label + " " + view + " " + keywords);
        return query.every(term => names.includes(term));
      });
      results.replaceChildren();
      $("finder-count").textContent = matches.length + " destinations";
      if (!matches.length) {
        const empty = document.createElement("p");
        empty.textContent = "No matching tools. Try “camera”, “copy” or “Pilot”.";
        results.append(empty);
      }
      for (const [label, view, , target] of matches) {
        const nav = $(view === "safety" ? "safety-pill" : "nav-" + view);
        const button = document.createElement("button");
        button.type = "button";
        const caption = document.createElement("small");
        caption.textContent = document.querySelector("#view-" + view + " .view-title").textContent;
        button.append(nav.querySelector("svg").cloneNode(true), document.createTextNode(label), caption);
        button.addEventListener("click", () => {
          dialog.close();
          if (typeof target === "function") return target();
          if (target) {
            const group = document.querySelector("#view-" + view + " .task-switch");
            if (!$(target)) return showToast("This tool is unavailable. Try reopening Studio Hub.");
            selectTool(group, target);
          }
          switchView(view);
          revealTarget(document.querySelector("#view-" + view + " .view-title"));
          window.scrollTo(0, 0);
        });
        results.append(button);
      }
      results.scrollTop = 0;
    }
    function openFinder() {
      if ($("hub-shell").inert || dialog.open) return;
      field.value = "";
      renderResults();
      dialog.showModal();
      field.focus();
    }
    if (/Mac/i.test(navigator.platform)) $("find-shortcut").textContent = "⌘ K";
    for (const id of ["find-tool", "mobile-reference"]) $(id).addEventListener("click", openFinder);
    $("finder-close").addEventListener("click", () => dialog.close());
    dialog.addEventListener("click", e => { if (e.target === dialog) dialog.close(); });
    field.addEventListener("input", renderResults);
    dialog.addEventListener("keydown", e => {
      if (e.key === "Enter" && e.target === field) {
        e.preventDefault();
        results.querySelector("button")?.click();
      }
      if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
      e.preventDefault();
      const items = [field, ...results.querySelectorAll("button")];
      const delta = e.key === "ArrowDown" ? 1 : -1;
      const index = (items.indexOf(e.target) + delta + items.length) % items.length;
      items[index].focus();
    });
    document.addEventListener("keydown", e => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "k" && !e.altKey) {
        e.preventDefault();
        openFinder();
      }
    });
  }

  function routeFromLocation() {
    const hash = location.hash.slice(1);
    const view = hash === "pilot-ap" ? "pilot" : hash;
    if ($("tool-finder").open) $("tool-finder").close();
    if (!$("pilot-confirm-modal").classList.contains("hidden")) $("pilot-modal-close").click();
    if (!$("confirm-modal").classList.contains("hidden")) {
      if (state.modalJobMode) {
        history.replaceState(null, "", "#" + state.activeView);
        return;
      }
      closeConfirmModal();
    }
    switchView(ALL_VIEWS.includes(view) ? view : "install", false, false);
  }

  function wireEvents() {
    initTools(document.querySelector("#doctor-root .task-switch"));
    bindFinder();
    window.addEventListener("hashchange", routeFromLocation);
    const narrow = window.matchMedia("(max-width: 900px)");
    function syncNavOrientation() {
      $("top-tablist").setAttribute("aria-orientation", narrow.matches ? "horizontal" : "vertical");
    }
    syncNavOrientation();
    narrow.addEventListener("change", syncNavOrientation);
    const topTabs = Array.from(document.querySelectorAll("#top-tablist .top-tab"));
    topTabs.forEach((tab, idx) => {
      tab.tabIndex = idx === 0 ? 0 : -1;
      tab.setAttribute("aria-keyshortcuts", String(idx + 1));
      tab.title = `${tab.querySelector("span").textContent} (${idx + 1})`;
      tab.addEventListener("click", () => switchView(tab.dataset.view, false));
      tab.addEventListener("keydown", (e) => {
        let nextIdx = -1;
        if (e.key === "ArrowRight" || (!narrow.matches && e.key === "ArrowDown")) nextIdx = (idx + 1) % topTabs.length;
        else if (e.key === "ArrowLeft" || (!narrow.matches && e.key === "ArrowUp")) nextIdx = (idx - 1 + topTabs.length) % topTabs.length;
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
    $("review-install").addEventListener("click", showGuide);
    for (const id of ["nav-pilot", "footer-pilot-btn", "safety-pilot"]) {
      $(id).addEventListener("click", () => switchView("pilot"));
    }
    $("pilot-back").addEventListener("click", () => switchView("install"));
    $("guide-usb-help").addEventListener("click", () => showReference("safe-usb"));
    $("guide-log").addEventListener("click", () => openDoctorTool("session-output"));
    $("btn-guide-retry").addEventListener("click", async () => {
      if (!state.catalog) return location.reload();
      await pollStatus();
      if (!guide.statusUnavailable && !state.lastPlan) await refreshPlanFromServer();
    });
    $("btn-rescan").addEventListener("click", async () => {
      await pollStatus();
      if (!guide.statusUnavailable && !state.status?.connection?.ready_for_usb) showToast("No camera found. Check USB setup.");
    });
    for (const button of document.querySelectorAll("[data-crop]")) {
      button.addEventListener("click", () => {
        const crop = button.dataset.crop;
        $("demo-crop").dataset.shape = crop;
        $("crop-result").textContent = {
          open: "The full frame leaves room above and below your subject.",
          wide: "A widescreen edit trims the top and bottom.",
          tall: "A vertical edit keeps the center and trims both sides.",
        }[crop];
        for (const option of button.parentElement.children) option.setAttribute("aria-pressed", String(option === button));
      });
    }
    motionPreference.addEventListener("change", () => {
      for (const card of $("preset-grid").children) card.classList.remove("playing");
    });
    $("preset-grid").addEventListener("keydown", (event) => {
      const index = CURATED_PRESETS.findIndex((item) => item.id === event.target.dataset.preset);
      if (index < 0 || event.altKey || event.metaKey || event.ctrlKey) return;
      const length = CURATED_PRESETS.length;
      let next;
      switch (event.key) {
        case "Home": next = 0; break;
        case "End": next = length - 1; break;
        case "ArrowRight":
        case "ArrowDown": next = (index + 1) % length; break;
        case "ArrowLeft":
        case "ArrowUp": next = (index + length - 1) % length; break;
        default: return;
      }
      event.preventDefault();
      if (next !== index) applyPreset(CURATED_PRESETS[next].id);
      event.currentTarget.querySelector('[aria-checked="true"]')?.scrollIntoView({ block: "nearest" });
    });

    $("conn-pill").addEventListener("click", async () => {
      await pollStatus();
      if (guide.statusUnavailable) return showToast("Couldn’t reach the local app.");
      showToast(state.status?.connection?.ready_for_usb ? "Camera detected." : "No camera found. You can still work offline.");
    });

    for (const id of ["film-continue", "pick-continue"]) $(id).addEventListener("click", showGuide);
    $("auto-restore-badge").addEventListener("click", showRestoreSettings);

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
      void setAutoRestore(next, true);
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
      setSmoothDrawerVisible($("customize-drawer"), state.customizeOpen);
    });

    // Film & Stills Quick Workbench Events
    for (const b of document.querySelectorAll("#fs-bank-group [data-fs-bank]")) {
      b.addEventListener("click", () => {
        state.filmStills.bank = b.dataset.fsBank || "stock_sony";
        renderFilmStillsWorkbench();
      });
    }

    for (const b of document.querySelectorAll("#fs-aspect-group [data-fs-aspect]")) {
      b.addEventListener("click", () => {
        state.filmStills.aspect = b.dataset.fsAspect || "3:2";
        renderFilmStillsWorkbench();
      });
    }

    const bindFsModuleGroup = (id, keys) => {
      const cb = $(id);
      if (!cb) return;
      cb.addEventListener("change", () => {
        const disabled = new Set(state.config.disabled_modules);
        for (const k of keys) {
          if (cb.checked) disabled.delete(k);
          else disabled.add(k);
        }
        state.config.disabled_modules = [...disabled];
        syncAll();
      });
    };
    bindFsModuleGroup("fs-rolls-toggle", ["film_rolls", "film_recipes"]);
    bindFsModuleGroup("fs-halation-toggle", ["film_fx_live", "stills_fx"]);
    bindFsModuleGroup("fs-raw-toggle", ["pixel_shift", "raw_stack"]);

    const fsCubeDrop = $("fs-cube-drop");
    const fsCubeInput = $("fs-cube-input");
    const handleFsCubeFile = (file) => {
      if (!file) return;
      const reader = new FileReader();
      reader.onload = () => {
        switchView("luts");
        void loadCubeText(String(reader.result || ""), file.name);
      };
      reader.readAsText(file);
    };
    $("fs-browse-cube-btn").addEventListener("click", (e) => {
      e.stopPropagation();
      fsCubeInput.click();
    });
    $("fs-open-look-forge").addEventListener("click", (e) => {
      e.stopPropagation();
      switchView("luts");
      const deck = document.getElementById("lab-forge-deck");
      if (deck) {
        deck.open = true;
        revealTarget(deck.querySelector("summary"));
      }
    });
    fsCubeDrop.addEventListener("click", () => fsCubeInput.click());
    fsCubeInput.addEventListener("change", () => handleFsCubeFile(fsCubeInput.files?.[0]));
    fsCubeDrop.addEventListener("dragover", (e) => {
      e.preventDefault();
      fsCubeDrop.classList.add("drag-over");
    });
    fsCubeDrop.addEventListener("dragleave", () => fsCubeDrop.classList.remove("drag-over"));
    fsCubeDrop.addEventListener("drop", (e) => {
      e.preventDefault();
      fsCubeDrop.classList.remove("drag-over");
      handleFsCubeFile(e.dataTransfer?.files?.[0]);
    });

    $("btn-copy-quick-cli").addEventListener("click", async () => {
      const txt = $("quick-cli-preview").textContent || "";
      await copyTextWithFeedback(txt, $("btn-copy-quick-cli"), "Copied CLI command.");
    });
    $("btn-copy-exact-cmd").addEventListener("click", async () => {
      const cmdObj = state.lastPlan?.command;
      const txt =
        (cmdObj ? (state.cliShell === "posix" ? cmdObj.posix : cmdObj.powershell) : "") ||
        $("quick-cli-preview").textContent ||
        "";
      await copyTextWithFeedback(txt, $("btn-copy-exact-cmd"), "Copied exact command.");
    });

    // Overflow Menu & Activity Drawer
    $("more-actions-btn").addEventListener("click", (e) => {
      e.stopPropagation();
      toggleOverflowMenu();
    });
    $("more-actions-menu").addEventListener("keydown", (event) => {
      const items = [...event.currentTarget.querySelectorAll("button:enabled")];
      const at = items.indexOf(event.target);
      if (event.key === "Escape") {
        event.preventDefault();
        event.stopPropagation();
        closeOverflowMenu();
        return;
      }
      if (at < 0) return;
      let index;
      switch (event.key) {
        case "ArrowDown": index = (at + 1) % items.length; break;
        case "ArrowUp": index = (at + items.length - 1) % items.length; break;
        case "Home": index = 0; break;
        case "End": index = items.length - 1; break;
        default: return;
      }
      event.preventDefault();
      items[index].focus();
    });
    $("more-actions-menu").addEventListener("focusout", (event) => {
      if (event.relatedTarget && !event.currentTarget.parentElement.contains(event.relatedTarget)) {
        closeOverflowMenu();
      }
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
      openDoctorTool("telemetry-card");
      void launchJob("telemetry", { expandDrawer: true });
    });
    $("overflow-screen-grab").addEventListener("click", () => {
      closeOverflowMenu();
      switchView("luts");
      $("drawer-mlut-tools").open = true;
      void launchJob("screen_grab", { expandDrawer: false });
    });

    $("activity-toggle").addEventListener("click", () => {
      setActivityExpanded(!state.activityExpanded);
    });
    $("activity-copy-log").addEventListener("click", async () => {
      const txt = $("activity-log").innerText;
      await copyTextWithFeedback(txt, $("activity-copy-log"), "Copied activity log.");
    });

    // Custom Modules Controls
    $("option-search").addEventListener("input", filterOptions);
    $("mod-search").addEventListener("input", (ev) => {
      state.moduleQuery = ev.target.value || "";
      state.moduleLimit = MODULE_PAGE_SIZE;
      renderModules();
    });
    $("clear-filters").addEventListener("click", () => {
      state.moduleQuery = "";
      state.activeCategory = "all";
      state.moduleLimit = MODULE_PAGE_SIZE;
      $("mod-search").value = "";
      renderModules();
      $("mod-search").focus();
    });
    $("more-modules").addEventListener("click", () => {
      const previousCount = state.moduleLimit;
      state.moduleLimit += MODULE_PAGE_SIZE;
      renderModules();
      const next = $("module-grid").children[previousCount];
      if (next) {
        next.tabIndex = -1;
        next.focus({ preventScroll: true });
        next.scrollIntoView({ block: "nearest" });
      }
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
    $("opt-bt-a2dp").addEventListener("change", (ev) => {
      state.config.bt_a2dp = ev.target.checked;
      state.activePreset = "custom";
      syncAll();
    });
    for (const [elId, cfgKey] of [
      ["opt-bt-earbud-mic", "bt_earbud_mic"],
      ["opt-field-triggers", "field_triggers"],
      ["opt-vintage-lens", "vintage_lens"],
      ["opt-wifi-gallery", "wifi_gallery"],
      ["opt-apple-live-photo", "apple_live_photo"],
      ["opt-face-af-burst", "face_af_burst"],
      ["opt-melanin-lab", "melanin_lab"],
      ["opt-af-pro", "af_pro"],
      ["opt-usb-mic", "usb_mic"],
      ["opt-qr-labs", "qr_labs"],
      ["opt-srt-monitor", "srt_monitor"],
      ["opt-anamorphic-ibis", "anamorphic_ibis"],
      ["opt-tc-jamsync", "tc_jamsync"],
      ["opt-freed-vp", "freed_vp"],
      ["opt-midi-fiz", "midi_fiz"],
      ["opt-instax-print", "instax_print"],
      ["opt-rs-gyro", "rs_gyro"],
      ["opt-usb-ssd", "usb_ssd"],
      ["opt-split-lut", "split_lut"],
      ["opt-cache-rec", "cache_rec"],
      ["opt-step-crop", "step_crop"],
      ["opt-xhalf", "xhalf"],
      ["opt-provenance", "provenance"],
    ]) {
      $(elId).addEventListener("change", (ev) => {
        state.config[cfgKey] = ev.target.checked;
        state.activePreset = "custom";
        syncAll();
      });
    }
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
    $("opt-unfilter-lens").addEventListener("change", (ev) => {
      state.config.unfilter_lens = ev.target.checked;
      state.activePreset = "custom";
      syncAll();
    });
    $("opt-arcade").addEventListener("change", (ev) => {
      state.config.arcade = ev.target.checked;
      state.activePreset = "custom";
      syncAll();
    });

    const pathField = $("ws-bodydata-path");
    const filePath = () => pathField.value.trim().replace(/^(["'])(.*)\1$/, "$2");
    let fileRef = null;
    const fileSource = () => fileRef ? { file_ref: fileRef } : { path: filePath() };
    const platform = navigator.platform || "";
    $("demo-action").textContent = /Win/i.test(platform) ? "Copy as path" : /Mac/i.test(platform) ? "⌥ ⌘ C" : "Copy path";
    $("demo-path").textContent = /Win/i.test(platform) ? "…\\BODYDATA.DAT" : "…/BODYDATA.DAT";
    $("ws-path-tip").textContent = /Win/i.test(platform)
      ? "In File Explorer, right-click the file and choose Copy as path. Paste with Ctrl + V below."
      : /Mac/i.test(platform)
        ? "In Finder, select the file. Press Option + Command + C to copy its path, then Command + V below."
        : "In your file manager, copy the full path including BODYDATA.DAT. Paste it below.";
    $("ws-help-btn").addEventListener("click", () => {
      const help = $("ws-file-help");
      help.hidden = !help.hidden;
      $("ws-help-btn").setAttribute("aria-expanded", String(!help.hidden));
      if (!help.hidden) help.scrollIntoView({ block: "nearest" });
    });
    $("ws-try-monitor").addEventListener("click", () => switchView("luts"));
    $("guide-demo").addEventListener("click", () => switchView("luts"));
    $("ws-toggle-path").addEventListener("click", () => {
      if (guide.checkedFile && !guide.manualPath) return browseForUpdate();
      guide.manualPath = !guide.manualPath;
      pathField.value = "";
      pathField.dispatchEvent(new Event("input"));
      if (guide.manualPath) pathField.focus();
      else $("btn-ws-browse").focus();
    });
    let fileRequest = 0;

    function fileFeedback(status, badge, detail) {
      $("ws-file-feedback").classList.remove("hidden");
      $("ws-file-badge").className = "status-tag " + status;
      $("ws-file-badge").textContent = badge;
      $("ws-file-detail").textContent = detail;
      pathField.setAttribute("aria-invalid", String(status === "failed"));
    }
    pathField.addEventListener("input", () => {
      // A delayed response for another filename must never validate this one.
      fileRequest++;
      fileRef = null;
      guide.checkedFile = "";
      guide.checkingFile = false;
      guide.failure = "";
      $("ws-file-feedback").classList.add("hidden");
      $("ws-file-detail").textContent = "";
      pathField.removeAttribute("aria-invalid");
      renderGuide();
    });
    async function browseForUpdate() {
      if (guide.checkingFile || guide.choosingFile || guide.startPending || state.activeJobId) return;
      const priorRequest = fileRequest;
      guide.choosingFile = true;
      renderGuide();
      let picked = null;
      let serverError = "";
      try {
        const {ok, data} = await apiPost("/api/setup/choose-bodydata", {}, true);
        if (data?.cancelled || priorRequest !== fileRequest) {
          guide.choosingFile = false;
          renderGuide();
          return;
        }
        if (!ok || !data?.file_ref || !data?.filename) {
          serverError = typeof data?.error === "string" ? data.error.trim() : "";
          throw new Error(serverError || "Picker unavailable");
        }
        picked = data;
      } catch {
        guide.choosingFile = false;
        if (priorRequest !== fileRequest) {
          renderGuide();
          return;
        }
        guide.manualPath = true;
        guide.checkedFile = "";
        fileRef = null;
        pathField.value = "";
        fileFeedback(
          "failed",
          "Paste the path",
          serverError || "Choose “How to find the file” for instructions."
        );
        renderGuide();
        pathField.focus();
        return;
      }
      fileRef = picked.file_ref;
      pathField.value = picked.filename;
      guide.choosingFile = false;
      await runBodydataCheck();
    }

    async function runBodydataCheck() {
      if (guide.checkingFile || guide.choosingFile || guide.startPending || state.activeJobId) return;
      const path = filePath();
      if (!path) return browseForUpdate();
      const request = ++fileRequest;
      guide.checkingFile = true;
      guide.checkedFile = "";
      guide.failure = "";
      fileFeedback("running", "Checking…", "Comparing the file size and SHA-256 checksum on this computer.");
      renderGuide();
      try {
        const {ok, data} = await apiPost("/api/setup/check-bodydata", { ...fileSource(), verify_sha256: true }, true);
        if (request !== fileRequest || path !== filePath()) return;
        if (!ok || !data.valid) {
          const missing = /not found|does not exist/i.test(data.error || "");
          fileFeedback("failed", "Check the path", missing
            ? "File not found. Copy the path to BODYDATA.DAT itself, including the filename."
            : data.error || "Choose the original update file and check again.");
        } else if (!data.ready_to_build || data.sha256_match !== true || !data.size_match) {
          fileFeedback("failed", "File mismatch", "This file doesn’t match Sony’s a7C II 2.01 update. Check the version and download.");
        } else {
          guide.checkedFile = path;
          fileFeedback("passed", "File verified", fileRef ? path + " matches Sony’s update." : "The size and SHA-256 checksum match.");
          $("ws-file-help").hidden = true;
          $("ws-help-btn").setAttribute("aria-expanded", "false");
        }
      } catch {
        if (request === fileRequest) fileFeedback("failed", "Check interrupted", "Make sure Studio Hub is running, then try again.");
      } finally {
        if (request === fileRequest) {
          guide.checkingFile = false;
          renderGuide();
        }
      }
    }
    $("btn-ws-browse").addEventListener("click", browseForUpdate);

    pathField.addEventListener("keydown", e => {
      if (e.key === "Enter" && !e.isComposing && !guide.checkedFile) void runBodydataCheck();
    });
    $("btn-ws-check-file").addEventListener("click", runBodydataCheck);
    $("btn-ws-verify-sha").addEventListener("click", runBodydataCheck);
    $("btn-ws-run-build").addEventListener("click", async () => {
      if (state.activeJobId || guide.startPending || guide.checkingFile || guide.choosingFile) return;
      const path = filePath();
      if (!path || path !== guide.checkedFile) return runBodydataCheck();
      guide.startPending = true;
      guide.failure = "";
      renderGuide();
      try {
        const res = await apiPost("/api/setup/run", { ...fileSource(), profile: "all", jobs: 4 }, true);
        if (!res.ok) {
          fileFeedback("failed", "Setup didn’t start", res.data.error || "Check the file and try again.");
          return;
        }
        $("ws-build-progress-wrap").classList.remove("hidden");
        attachJobStream(res.data, false);
      } catch {
        fileFeedback("failed", "Connection lost", "Check the activity log before trying again.");
      } finally {
        guide.startPending = false;
        renderGuide();
      }
    });

    $("btn-ws-install-deps").addEventListener("click", () =>
      void launchJob("workspace_install_deps", { expandDrawer: true })
    );
    $("btn-ws-check").addEventListener("click", () =>
      void launchJob("workspace_check", { expandDrawer: true })
    );
    $("btn-ws-copy").addEventListener("click", async () => {
      const txt = $("ws-cli-snippet").textContent || "";
      await copyTextWithFeedback(txt, $("btn-ws-copy"), "Copied setup commands.");
    });

    $("mods-enable-all").addEventListener("click", () => {
      state.config.disabled_modules = [];
      state.config.precap = false;
      state.activePreset = "custom";
      syncAll();
    });
    $("mods-minimal").addEventListener("click", () => {
      const keep = new Set(["shutter", "cineei", "scopes", "mlut_ram", "proxy_autogate", "play2560", "play57proxy", "play_cinema"]);
      state.config.disabled_modules = state.catalog.modules.map((m) => m.key).filter((k) => !keep.has(k));
      state.config.wake_heal = false;
      state.activePreset = "custom";
      syncAll();
    });

    // Primary Actions
    $("btn-apply").addEventListener("click", openApplyModal);
    $("btn-custom-apply").addEventListener("click", openApplyModal);
    $("btn-selftest").addEventListener("click", () => void launchJob("selftest", { expandDrawer: state.techDetails }));

    $("btn-putback").addEventListener("click", async () => {
      closeOverflowMenu();
      let pbCmdObj = state.lastPlan?.putback_command || null;
      try {
        const cmdRes = await apiPost("/api/command", cloneConfigForApi("putback"), true);
        if (cmdRes.ok && cmdRes.data?.actions?.putback) {
          pbCmdObj = cmdRes.data.actions.putback;
        }
      } catch {
        /* fallback to cached plan putback_command */
      }
      const fallbackCli = `python -B tools/apply_a7cii_suite.py --mode ${state.config.mode}${state.config.pal ? " --pal" : ""} --putback --go`;
      const pbCli = pbCmdObj
        ? (state.macosUsbNeedsAdmin
            ? (pbCmdObj.posix_sudo_tty || pbCmdObj.posix_sudo || pbCmdObj.posix || fallbackCli)
            : (state.cliShell === "posix" ? (pbCmdObj.posix || fallbackCli) : (pbCmdObj.powershell || fallbackCli)))
        : fallbackCli;
      openConfirmModal({
        eyebrow: "Stock Recovery",
        title: "Put-Back to Stock",
        summary: "Review the steps to clear this session from temporary memory. Saved settings and card files can remain.",
        cliText: pbCli,
        hints: [
          {
            severity: "info",
            title: "Before clearing the session",
            detail: "Stop recording and wait for card activity to finish. If you used Cine EI, switch Log Shooting to Off or Flexible ISO.",
          },
        ],
        isLiveUsb: true,
        goLabel: "I Accept Risk — Run Put-Back",
        onConfirm: async () => {
          const elevateMacosUsb = Boolean($("confirm-macos-admin")?.checked);
          transitionModalToProgress("Restoring Stock RAM");
          const ok = await launchJob("putback", { expandDrawer: true, elevateMacosUsb });
          if (!ok) closeConfirmModal();
        },
        onSimulate: async () => {
          transitionModalToProgress("Simulating Reverse Put-Back (0 USB)");
          const ok = await launchJob("putback_selftest", { expandDrawer: true });
          if (!ok) closeConfirmModal();
        },
      });
    });

    $("install-job-cancel").addEventListener("click", () => void cancelActiveJob());
    $("install-job-openlog").addEventListener("click", () => openDoctorTool("session-output"));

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
      try {
        const data = await apiGet("/api/mlut/demo-cube");
        await loadCubeText(data.cube_text, "Cinema2383_Demo.cube");
      } catch (err) {
        showToast(err?.message || "Could not load demo .cube.");
      }
    });
    $("mlut-dryrun-btn").addEventListener("click", () => {
      clearTimeout(modalCloseTimer);
      transitionModalToProgress("Dry-Run 3D MLUT");
      showConfirmModal();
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
        isLiveUsb: true,
        goLabel: "I Accept Risk — Push to Camera",
        onConfirm: async () => {
          const elevateMacosUsb = Boolean($("confirm-macos-admin")?.checked);
          transitionModalToProgress(`Pushing '${nm}' to Slot ${String(state.mlut.slot).padStart(2, "0")}`);
          const ok = await pushMlut(true, { elevateMacosUsb });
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
      downloadBlob(JSON.stringify(res.data.bundle, null, 2), "a7cii_forensics_redacted.json", "application/json");
    });
    const downloadDiagnosticsZip = async (btnEl) => {
      if (btnEl) btnEl.disabled = true;
      try {
        const headers = SESSION_TOKEN ? { "X-Hub-Token": SESSION_TOKEN } : {};
        const res = await fetch("/api/doctor/export-zip", { cache: "no-store", headers });
        if (!res.ok) {
          throw new Error(`Export failed (HTTP ${res.status})`);
        }
        const blob = await res.blob();
        downloadBlob(blob, "a7cii-diagnostics.zip", "application/zip");
        showToast("Downloaded scrubbed a7cii-diagnostics.zip (0 PII).");
      } catch (err) {
        showToast(err?.message || "Diagnostics ZIP export failed.");
      } finally {
        if (btnEl) btnEl.disabled = false;
      }
    };
    $("doctor-export-zip-btn").addEventListener("click", () => void downloadDiagnosticsZip($("doctor-export-zip-btn")));
    $("doctor-results-zip-btn").addEventListener("click", () => void downloadDiagnosticsZip($("doctor-results-zip-btn")));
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
        shellGlide.sync();
        renderCliBox();
      });
    }
    $("btn-copy-cli").addEventListener("click", async () => {
      const txt = $("cli-command-code").textContent || "";
      await copyTextWithFeedback(txt, $("btn-copy-cli"), "Copied command.");
    });

    // Technical Details Toggle & Custom Pick Quick-Jumps
    $("tech-details-toggle").addEventListener("click", () => setTechDetails(!state.techDetails));
    $("custom-tech-toggle").addEventListener("click", () => setTechDetails(!state.techDetails));
    $("custom-pick-open-all").addEventListener("click", () => switchView("custom"));

    // Wave 34 Beat-Fuji SOOC Recipe Studio (LUT Lab / Director's Monitor)
    const renderSoocInspector = () => {
      const rec = state.soocRecipes.find((r) => r.recipe_id === state.selectedSoocId) || state.soocRecipes[0];
      if (!rec) return;
      state.selectedSoocId = rec.recipe_id;
      $("sooc-detail-title").textContent = rec.name;
      $("sooc-detail-cat").textContent = rec.category || "SOOC";
      $("sooc-detail-desc").textContent = rec.description || "";
      const chips = [
        `Roll #${rec.roll_index} · ${rec.creative_look_code}`,
        `WB ${rec.wb_kelvin}K`,
        `Mist: ${rec.optical_mist}`,
        `Chrome: ${rec.color_chrome}`,
        `Grain: ${rec.stock_grain_level}`,
      ];
      $("sooc-detail-chips").innerHTML = chips.map((c) => `<span class="sooc-chip">${escapeHtml(c)}</span>`).join("");
    };

    const renderSoocGrid = () => {
      const grid = $("sooc-recipe-grid");
      if (!grid) return;
      grid.innerHTML = "";
      for (const rec of state.soocRecipes) {
        const active = rec.recipe_id === state.selectedSoocId;
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = "sooc-card" + (active ? " active" : "");
        btn.setAttribute("role", "radio");
        btn.setAttribute("aria-checked", String(active));
        btn.dataset.recipeId = rec.recipe_id;
        const fallbackSw = ["#1d222a", "#3f6368", "#c88d5c", "#ece2d4"];
        const sw = Array.isArray(rec.swatches) && rec.swatches.length >= 4
          ? rec.swatches.slice(0, 4).map((hx, idx) => (SAFE_HEX_RE.test(String(hx ?? "").trim()) ? String(hx).trim() : fallbackSw[idx]))
          : fallbackSw;
        btn.innerHTML = `
          <div class="sooc-swatch-bar" aria-hidden="true">
            <span style="background:${escapeHtml(sw[0])}"></span>
            <span style="background:${escapeHtml(sw[1])}"></span>
            <span style="background:${escapeHtml(sw[2])}"></span>
            <span style="background:${escapeHtml(sw[3])}"></span>
          </div>
          <div class="sooc-card-head">
            <span class="sooc-card-name">${escapeHtml(rec.name)}</span>
            <span class="sooc-card-cat">${escapeHtml(rec.category || "")}</span>
          </div>
          <span class="sooc-card-meta">${escapeHtml(rec.creative_look_code)} · ${escapeHtml(String(rec.wb_kelvin))}K · Mist ${escapeHtml(rec.optical_mist)}</span>
        `;
        btn.addEventListener("click", () => {
          state.selectedSoocId = rec.recipe_id;
          renderSoocGrid();
          renderSoocInspector();
        });
        grid.appendChild(btn);
      }
      renderSoocInspector();
    };

    const loadSoocRecipes = async () => {
      try {
        const data = await apiGet("/api/lut-lab/sooc-recipes");
        if (data?.valid && Array.isArray(data.recipes)) {
          state.soocRecipes = data.recipes;
          if (!state.soocRecipes.some((r) => r.recipe_id === state.selectedSoocId) && state.soocRecipes[0]) {
            state.selectedSoocId = state.soocRecipes[0].recipe_id;
          }
          $("sooc-status-chip").textContent = `${data.recipe_count || data.recipes.length} Recipes · 0 NAND`;
          renderSoocGrid();
        }
      } catch {
        $("sooc-status-chip").textContent = "Unavailable";
      }
    };

    const compileSelectedSooc = async () => {
      const rid = state.selectedSoocId;
      if (!rid) {
        showToast("Select a Beat-Fuji SOOC recipe first.");
        return null;
      }
      const res = await apiPost("/api/lut-lab/sooc-recipes/compile", { recipe_id: rid, size: 33, emit_ipsx: true }, true);
      if (!res.ok || !res.data?.valid) {
        showToast(res.data?.error || "Could not compile SOOC recipe.");
        return null;
      }
      return res.data;
    };

    $("sooc-load-pusher-btn").addEventListener("click", async () => {
      const compiled = await compileSelectedSooc();
      if (!compiled) return;
      await loadCubeText(compiled.cube_text, compiled.filename);
      showToast(`Loaded ${compiled.name} into 3D MLUT Pusher (48 KB IPSX ready).`);
    });

    $("sooc-dl-cube-btn").addEventListener("click", async () => {
      const compiled = await compileSelectedSooc();
      if (!compiled) return;
      downloadBlob(compiled.cube_text, compiled.filename, "text/plain;charset=utf-8");
      showToast(`Downloaded ${compiled.filename} (33³ .cube).`);
    });

    $("sooc-dl-ipsx-btn").addEventListener("click", async () => {
      const compiled = await compileSelectedSooc();
      if (!compiled || !compiled.ipsx_b64) return;
      const binStr = atob(compiled.ipsx_b64);
      const arr = new Uint8Array(binStr.length);
      for (let i = 0; i < binStr.length; i++) arr[i] = binStr.charCodeAt(i);
      downloadBlob(arr, compiled.ipsx_filename || "SOOC_RECIPE.bin", "application/octet-stream");
      showToast(`Downloaded ${compiled.ipsx_filename} (${compiled.ipsx_bytes.toLocaleString()} B IPSX).`);
    });

    const pushSoocRecipe = async (liveUsb, options = {}) => {
      if (state.activeJobId || guide.startPending || guide.checkingFile || guide.choosingFile) {
        showToast("An operation is already running.");
        return false;
      }
      const rid = state.selectedSoocId;
      if (!rid) {
        showToast("Select a Beat-Fuji SOOC recipe first.");
        return false;
      }
      const slot = Number($("sooc-slot-select").value || 1);
      const elevateMacosUsb = liveUsb
        ? (options.elevateMacosUsb !== undefined ? Boolean(options.elevateMacosUsb) : Boolean(state.macosUsbNeedsAdmin))
        : false;
      const macosElevationMode = liveUsb
        ? (options.macosElevationMode || $("confirm-macos-elev-mode")?.value || "auto")
        : "auto";
      const res = await apiPost(
        "/api/lut-lab/sooc-recipes/push",
        {
          recipe_id: rid,
          slot,
          go: true,
          disp_lut: true,
          usb_send: liveUsb,
          elevate_macos_usb: elevateMacosUsb,
          macos_elevation_mode: macosElevationMode,
        },
        true
      );
      if (!res.ok) {
        showToast(res.data?.error || "Failed to push SOOC recipe.");
        appendLog(`FAIL  ${res.data?.error || "SOOC recipe push failed."}`);
        return false;
      }
      attachJobStream(res.data, false);
      showToast(liveUsb ? `Pushing SOOC recipe to RAM Slot ${slot}…` : `Dry-run check started for RAM Slot ${slot}.`);
      return true;
    };

    $("sooc-push-btn").addEventListener("click", () => {
      if (state.activeJobId || guide.startPending || guide.checkingFile || guide.choosingFile) {
        showToast("An operation is already running.");
        return;
      }
      const rid = state.selectedSoocId;
      if (!rid) {
        showToast("Select a Beat-Fuji SOOC recipe first.");
        return;
      }
      const rec = state.soocRecipes.find((r) => r.recipe_id === rid);
      const nm = rec?.name || rid;
      const slot = Number($("sooc-slot-select").value || 1);
      const slotLabel = String(slot).padStart(2, "0");
      const isLive = Boolean(state.status?.connection?.ready_for_usb);
      if (!isLive) {
        void pushSoocRecipe(false);
        return;
      }
      openConfirmModal({
        eyebrow: "Volatile SOOC Recipe LUT",
        title: `Push '${nm}' to Slot ${slotLabel}`,
        summary: `Compiles and loads '${nm}' into volatile camera RAM slot ${slot} with zero flash writes.`,
        cliText: `python -B tools/sooc_recipe_studio.py --recipe ${rid} --slot ${slot} --go --usb-send --firmware-shown 2.01`,
        hints: [
          {
            severity: "info",
            title: "Stills mode · USB Connection Mode = Mass Storage",
            detail: "Writes 0 bytes to /usr/data/lut — clears cleanly on battery pull.",
          },
        ],
        isLiveUsb: true,
        goLabel: "I Accept Risk — Push to Camera",
        onConfirm: async () => {
          const elevateMacosUsb = Boolean($("confirm-macos-admin")?.checked);
          const macosElevationMode = $("confirm-macos-elev-mode")?.value || "auto";
          transitionModalToProgress(`Pushing '${nm}' to Slot ${slotLabel}`);
          const ok = await pushSoocRecipe(true, { elevateMacosUsb, macosElevationMode });
          if (!ok) closeConfirmModal();
        },
        onSimulate: async () => {
          transitionModalToProgress(`Dry-Run '${nm}'`);
          const ok = await pushSoocRecipe(false);
          if (!ok) closeConfirmModal();
        },
      });
    });

    // Wave 34 Clean Photos/ & Videos/ SD Organizer (Post Bridge)
    const fmtBytes = (n) => {
      const v = Number(n || 0);
      if (v >= 1024 * 1024 * 1024) return `${(v / (1024 * 1024 * 1024)).toFixed(2)} GB`;
      if (v >= 1024 * 1024) return `${(v / (1024 * 1024)).toFixed(1)} MB`;
      if (v >= 1024) return `${(v / 1024).toFixed(1)} KB`;
      return `${v} B`;
    };

    const orgInputs = Array.from($("media-organizer-card").querySelectorAll("input"));
    const orgSource = $("org-source-path");
    const orgDest = $("org-dest-path");
    const orgHint = $("org-hint");
    const orgStatus = $("org-status-chip");
    let orgBusy = false;
    function prioritizeCopy(ready) {
      for (const [id, primary] of [["org-preview-btn", !ready], ["org-run-btn", ready]]) {
        $(id).classList.toggle("btn-primary", primary);
        $(id).classList.toggle("btn-secondary", !primary);
      }
    }
    for (const input of orgInputs) input.addEventListener("input", () => {
      input.removeAttribute("aria-invalid");
      $("org-results").classList.add("hidden");
      orgHint.textContent = orgSource.value.trim() ? "Preview before copying. The destination can wait." : "Enter the path to your memory card.";
      orgStatus.textContent = "Ready to preview";
      orgStatus.className = "status-tag neutral";
      prioritizeCopy(false);
    });
    const runMediaOrganizer = async (isPreview) => {
      if (orgBusy) return;
      const cleanPath = field => field.value.trim().replace(/^(["'])(.*)\1$/, "$2");
      const src = cleanPath(orgSource);
      const dst = cleanPath(orgDest);
      if (!src || (!isPreview && !dst)) {
        const field = src ? orgDest : orgSource;
        orgHint.textContent = src ? "Choose a separate destination on this computer." : "Enter the card folder containing DCIM or PRIVATE.";
        field.setAttribute("aria-invalid", "true");
        field.setAttribute("aria-describedby", "org-hint");
        field.focus();
        return;
      }
      orgBusy = true;
      const controls = [...orgInputs, $("org-preview-btn"), $("org-run-btn")];
      controls.forEach(control => control.disabled = true);
      orgStatus.textContent = isPreview ? "Scanning…" : "Copying…";
      orgStatus.className = "status-tag running";
      orgHint.textContent = isPreview ? "Reading the card. No files will be copied." : "Leave the card connected until copying finishes.";
      $("org-results").classList.add("hidden");

      const endpoint = isPreview
        ? "/api/post-bridge/media-organizer/preview"
        : "/api/post-bridge/media-organizer/organize";
      const payload = {
        source_path: src,
        dest_path: dst || null,
        group_by_date: Boolean($("org-group-date").checked),
        verify_sha256: Boolean($("org-verify-sha").checked),
        include_proxies: Boolean($("org-include-proxies").checked),
        include_logs: Boolean($("org-include-logs").checked),
      };
      let res;
      try {
        res = await apiPost(endpoint, payload, true);
      } catch {
        orgStatus.textContent = "Connection lost";
        orgStatus.className = "status-tag failed";
        orgHint.textContent = "Check the connection and destination before trying again.";
        return;
      } finally {
        orgBusy = false;
        controls.forEach(control => control.disabled = false);
      }
      if (!res.ok || !res.data?.valid) {
        orgStatus.textContent = "Check folders";
        orgStatus.className = "status-tag failed";
        orgHint.textContent = res.data?.error || "Couldn’t read these folders. Check both paths.";
        return;
      }
      const d = res.data;
      const hasFiles = d.scanned_files > 0;
      prioritizeCopy(d.dry_run && hasFiles);
      orgStatus.textContent = d.dry_run ? (hasFiles ? "Preview ready" : "No files found") : "Copy complete";
      orgStatus.className = "status-tag " + (d.dry_run && !hasFiles ? "neutral" : "passed");
      orgHint.textContent = !d.dry_run
        ? "Verify the copies before reusing your card."
        : !hasFiles ? "Choose the card folder that contains DCIM or PRIVATE."
        : dst ? "Review the file list below before copying." : "Review the list below, then enter a destination.";

      const bytesDisp = fmtBytes(d.dry_run ? d.bytes_planned : d.bytes_transferred || d.bytes_planned);
      $("org-summary-text").textContent = d.dry_run
        ? `${d.scanned_files} files planned from ${d.source_label} (${bytesDisp}) — 0 source writes`
        : `${d.copied_files} files copied to ${d.dest_label} (${bytesDisp}), ${d.skipped_duplicates} duplicates skipped`;
      $("org-meta-pill").textContent = `${d.paired_xml_sidecars} XML paired · ${d.ignored_system_files} Sony system files skipped`;

      const cats = Object.entries(d.category_counts || {});
      $("org-category-pills").innerHTML = cats.length
        ? cats.map(([k, v]) => `<span class="sooc-chip">${escapeHtml(k)}: ${escapeHtml(String(v))}</span>`).join("")
        : `<span class="sooc-chip">No Sony DCIM or M4ROOT media found</span>`;

      const list = $("org-actions-list");
      const actions = d.actions || [];
      if (!actions.length) {
        list.innerHTML = `<p class="empty-hint">No media files matched in ${escapeHtml(d.source_label)}.</p>`;
      } else {
        list.innerHTML = actions
          .slice(0, 60)
          .map(
            (a) => `
          <div class="org-action-row-item">
            <span class="org-cat-tag">${escapeHtml(a.category)}</span>
            <span class="org-path-flow">${escapeHtml(a.source)} → <strong>${escapeHtml(a.dest)}</strong></span>
            <span class="mono-quiet">${escapeHtml(fmtBytes(a.bytes))}</span>
          </div>`
          )
          .join("");
      }
      $("org-results").classList.remove("hidden");
      showToast(d.dry_run ? `Previewed ${d.scanned_files} media files.` : `Organized ${d.copied_files} files cleanly.`);
    };

    $("org-preview-btn").addEventListener("click", () => void runMediaOrganizer(true));
    $("org-run-btn").addEventListener("click", () => void runMediaOrganizer(false));
    void loadSoocRecipes();

    // Modal Controls
    for (const modal of [$("confirm-modal"), $("pilot-confirm-modal")]) modal.addEventListener("keydown", (event) => {
      if (event.key !== "Tab") return;
      const items = [...event.currentTarget.querySelectorAll("button:enabled, input:enabled, select:enabled, summary")]
        .filter((el) => el.getClientRects().length);
      if (!items.length) return;
      const first = items[0];
      const last = items[items.length - 1];
      if (event.shiftKey && event.target === first) {
        event.preventDefault();
        last.focus();
      } else if (!event.shiftKey && event.target === last) {
        event.preventDefault();
        first.focus();
      }
    });
    $("confirm-close").addEventListener("click", () => {
      const runningInModal = Boolean(state.modalJobMode && state.activeJobId);
      closeConfirmModal();
      if (runningInModal) showToast("Operation continues in the Activity log.");
    });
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
      openDoctorTool("session-output");
    });
    $("modal-prog-done").addEventListener("click", closeConfirmModal);


    // Interactive Optical QR Sync Generator (Post Bridge collapsed drawer)
    const renderQrModulesSafe = (modules, quietZone, label) => {
      const stage = $("qr-svg-stage");
      if (!stage) return;
      stage.textContent = "";
      if (!Array.isArray(modules) || !modules.length) return;
      const n = modules.length;
      const qz = Math.max(4, Number(quietZone) || 4);
      const total = n + 2 * qz;
      const ns = "http://www.w3.org/2000/svg";
      const svg = document.createElementNS(ns, "svg");
      svg.setAttribute("viewBox", `0 0 ${total} ${total}`);
      svg.setAttribute("width", "220");
      svg.setAttribute("height", "220");
      svg.setAttribute("shape-rendering", "crispEdges");
      svg.setAttribute("role", "img");
      svg.setAttribute("aria-label", String(label || "Optical QR Sync"));
      svg.classList.add("qr-svg-el");

      const bg = document.createElementNS(ns, "rect");
      bg.setAttribute("width", String(total));
      bg.setAttribute("height", String(total));
      bg.setAttribute("fill", "#ffffff");
      svg.appendChild(bg);

      const dParts = [];
      for (let r = 0; r < n; r++) {
        const row = modules[r];
        let c = 0;
        while (c < n) {
          if (row[c]) {
            let run = 1;
            while (c + run < n && row[c + run]) run++;
            dParts.push(`M${c + qz} ${r + qz}h${run}v1h-${run}z`);
            c += run;
          } else {
            c++;
          }
        }
      }
      const path = document.createElementNS(ns, "path");
      path.setAttribute("fill", "#000000");
      path.setAttribute("d", dParts.join(""));
      svg.appendChild(path);
      stage.appendChild(svg);
    };

    const stopQrAutoTick = () => {
      if (state.qrSync.tickTimer) {
        clearInterval(state.qrSync.tickTimer);
        state.qrSync.tickTimer = null;
      }
    };

    const buildQrRequestBody = () => {
      const ecc = $("qr-ecc-select").value || "M";
      if (state.qrSync.mode === "slate") {
        return {
          mode: "slate",
          roll: ($("qr-slate-roll").value || "A001").trim(),
          scene: ($("qr-slate-scene").value || "1A").trim(),
          take: ($("qr-slate-take").value || "01").trim(),
          ecc,
        };
      }
      if (state.qrSync.mode === "custom") {
        return {
          mode: "custom",
          tag: ($("qr-custom-tag").value || "CINE_24P").trim(),
          ecc,
        };
      }
      const nowMs = Date.now();
      $("qr-tc-readout").textContent = `!T${nowMs}`;
      return { mode: "timecode", unix_ms: nowMs, ecc };
    };

    const generateOpticalQr = async (silent = false) => {
      const chip = $("qr-sync-status-chip");
      const reqBody = buildQrRequestBody();
      const res = await apiPost("/api/qr/generate", reqBody, true);
      if (!res.ok || !res.data?.valid) {
        chip.textContent = "Invalid";
        chip.className = "status-tag failed";
        if (!silent) showToast(res.data?.error || "Could not generate QR code.");
        return;
      }
      const d = res.data;
      state.qrSync.lastSvg = d.svg || "";
      state.qrSync.lastPayload = d.payload || "";
      renderQrModulesSafe(d.modules, d.quiet_zone, `Optical QR ${d.payload}`);
      $("qr-payload-code").textContent = d.payload;
      $("qr-meta-readout").textContent = `V${d.version} · ${d.size}×${d.size} · ECC ${d.ecc} · Mask ${d.mask}`;
      $("qr-download-svg-btn").disabled = !state.qrSync.lastSvg;
      chip.textContent = `V${d.version} · ECC ${d.ecc}`;
      chip.className = "status-tag passed";
    };

    const setQrMode = (mode) => {
      state.qrSync.mode = mode;
      if (mode !== "timecode") {
        $("qr-tc-autotick").checked = false;
        stopQrAutoTick();
      }
      for (const b of document.querySelectorAll("#qr-mode-group [data-qr-mode]")) {
        const cur = b.dataset.qrMode === mode;
        b.classList.toggle("active", cur);
        b.setAttribute("aria-pressed", String(cur));
      }
      $("qr-pane-timecode").classList.toggle("hidden", mode !== "timecode");
      $("qr-pane-slate").classList.toggle("hidden", mode !== "slate");
      $("qr-pane-custom").classList.toggle("hidden", mode !== "custom");
      void generateOpticalQr(true);
    };

    for (const b of document.querySelectorAll("#qr-mode-group [data-qr-mode]")) {
      b.addEventListener("click", () => setQrMode(b.dataset.qrMode || "timecode"));
    }
    $("qr-tc-refresh-btn").addEventListener("click", () => void generateOpticalQr(false));
    $("qr-tc-autotick").addEventListener("change", (ev) => {
      stopQrAutoTick();
      if (ev.target.checked && state.qrSync.mode === "timecode") {
        void generateOpticalQr(true);
        state.qrSync.tickTimer = setInterval(() => {
          if (!$("drawer-qr-sync").open || state.activeView !== "post-bridge") {
            $("qr-tc-autotick").checked = false;
            stopQrAutoTick();
            return;
          }
          if (document.hidden) return;
          void generateOpticalQr(true);
        }, 1000);
      }
    });
    $("qr-slate-next-take").addEventListener("click", () => {
      const inp = $("qr-slate-take");
      const raw = (inp.value || "01").trim();
      const num = parseInt(raw, 10);
      const next = Number.isFinite(num) && num >= 0 ? String(num + 1).padStart(Math.max(2, raw.length), "0") : "01";
      inp.value = next.slice(0, 6);
      void generateOpticalQr(true);
    });
    for (const chip of document.querySelectorAll(".qr-tag-chip")) {
      chip.addEventListener("click", () => {
        $("qr-custom-tag").value = chip.dataset.qrTag || "CINE_24P";
        void generateOpticalQr(true);
      });
    }
    $("qr-ecc-select").addEventListener("change", () => void generateOpticalQr(true));
    $("qr-generate-btn").addEventListener("click", () => void generateOpticalQr(false));
    $("qr-copy-payload-btn").addEventListener("click", async () => {
      const txt = state.qrSync.lastPayload || $("qr-payload-code").textContent || "";
      if (!txt || txt === "—") return;
      await copyTextWithFeedback(txt, $("qr-copy-payload-btn"), "Copied QR sync payload.");
    });
    $("qr-download-svg-btn").addEventListener("click", () => {
      if (!state.qrSync.lastSvg) return;
      const safeName = (state.qrSync.lastPayload || "qr_sync").replace(/[^A-Za-z0-9_-]+/g, "_").replace(/^_+|_+$/g, "") || "qr_sync";
      downloadBlob(state.qrSync.lastSvg, `a7cii_${safeName}.svg`, "image/svg+xml;charset=utf-8");
      showToast("Downloaded optical QR SVG.");
    });
    $("qr-enlarge-btn").addEventListener("click", () => {
      state.qrSync.enlarged = !state.qrSync.enlarged;
      $("qr-stage-col").classList.toggle("is-enlarged", state.qrSync.enlarged);
      $("qr-enlarge-btn").textContent = state.qrSync.enlarged ? "Standard Size" : "Enlarge";
    });
    $("drawer-qr-sync").addEventListener("toggle", () => {
      if ($("drawer-qr-sync").open) {
        if (!state.qrSync.lastSvg) void generateOpticalQr(true);
      } else {
        $("qr-tc-autotick").checked = false;
        stopQrAutoTick();
      }
    });
    window.addEventListener("hub:viewchange", (ev) => {
      if (ev.detail?.viewId !== "post-bridge") {
        $("qr-tc-autotick").checked = false;
        stopQrAutoTick();
      }
    });
    document.addEventListener("visibilitychange", () => {
      if (!document.hidden && state.qrSync.tickTimer && $("drawer-qr-sync").open && state.activeView === "post-bridge") {
        void generateOpticalQr(true);
      }
    });


    // Wave 54 · Magic LUT -> Live EVF, Multi-Cam LAN Sync REC & Ed25519 Provenance Verifier
    const magicState = { imageB64: null, fileName: "", lastResult: null, busy: false };

    const readFileAsDataUrl = (file) =>
      new Promise((resolve, reject) => {
        const reader = new FileReader();
        reader.onload = () => resolve(String(reader.result || ""));
        reader.onerror = () => reject(new Error("Could not read file."));
        reader.readAsDataURL(file);
      });

    const encodeReferenceImageToB64 = async (file) => {
      const low = String(file.name || "").toLowerCase();
      const dataUrl = await readFileAsDataUrl(file);
      if (low.endsWith(".ppm") || low.endsWith(".bmp")) {
        return { b64: dataUrl, thumbUrl: low.endsWith(".bmp") ? dataUrl : null };
      }
      // Convert any browser-supported photo (JPG/WebP/PNG) to bounded PNG via offscreen canvas
      const img = await new Promise((resolve, reject) => {
        const el = new Image();
        el.onload = () => resolve(el);
        el.onerror = () => reject(new Error("Unsupported image format."));
        el.src = dataUrl;
      });
      const maxEdge = 640;
      const scale = Math.min(1, maxEdge / Math.max(img.naturalWidth || 1, img.naturalHeight || 1));
      const w = Math.max(1, Math.round((img.naturalWidth || 1) * scale));
      const h = Math.max(1, Math.round((img.naturalHeight || 1) * scale));
      const canvas = document.createElement("canvas");
      canvas.width = w;
      canvas.height = h;
      const ctx = canvas.getContext("2d");
      ctx.drawImage(img, 0, 0, w, h);
      const pngDataUrl = canvas.toDataURL("image/png");
      return { b64: pngDataUrl, thumbUrl: pngDataUrl };
    };

    const loadMagicPhotoFile = async (file) => {
      if (!file) return;
      try {
        const encoded = await encodeReferenceImageToB64(file);
        magicState.imageB64 = encoded.b64;
        magicState.fileName = file.name || "reference.png";
        $("magic-lut-file-label").textContent = `${magicState.fileName} ready`;
        const thumb = $("magic-lut-thumb");
        if (encoded.thumbUrl) {
          thumb.src = encoded.thumbUrl;
          thumb.classList.remove("hidden");
        } else {
          thumb.classList.add("hidden");
        }
        const stem = magicState.fileName.replace(/\.[^.]+$/, "").replace(/[^A-Za-z0-9_ -]+/g, "_").slice(0, 32) || "Magic_LUT";
        if (!$("magic-lut-name").value.trim() || $("magic-lut-name").value.trim() === "Magic_LUT") {
          $("magic-lut-name").value = stem;
        }
        $("magic-lut-push-btn").disabled = false;
        $("magic-lut-preview-btn").disabled = false;
        $("magic-lut-status-chip").textContent = "Photo loaded";
        $("magic-lut-status-chip").className = "status-tag neutral";
        $("magic-lut-hint").textContent = "Click Generate & Push to EVF to compile and load into volatile RAM.";
      } catch (err) {
        showToast(String(err.message || err));
      }
    };

    const renderMagicLutResult = (d) => {
      magicState.lastResult = d;
      $("magic-lut-results").classList.remove("hidden");
      $("magic-lut-res-title").textContent = `${d.lut_name || d.suggested_name || "Magic_LUT"} · Slot ${String(d.slot || 1).padStart(2, "0")}`;
      const shaShort = d.ipsx_sha256 ? `${String(d.ipsx_sha256).slice(0, 12)}…` : "—";
      $("magic-lut-res-meta").textContent = `${d.size || 33}³ .cube + ${Number(d.ipsx_bytes || 48128).toLocaleString()} B 20³ IPSX · SHA ${shaShort}`;
      $("magic-lut-res-pill").textContent = d.ipsx_verified ? "48,128 B IPSX Verified" : "33³ .cube Ready";
      const swWrap = $("magic-lut-swatches");
      const swatches = d.inspection?.swatches || (d.palette?.swatches || []);
      swWrap.innerHTML = (Array.isArray(swatches) ? swatches : [])
        .slice(0, 12)
        .map((hex) => `<span class="swatch-cell" style="background:${escapeHtml(String(hex))}" title="${escapeHtml(String(hex))}"></span>`)
        .join("");
      $("magic-lut-dl-cube-btn").disabled = !d.cube_text;
      $("magic-lut-dl-ipsx-btn").disabled = !d.ipsx_b64;
    };

    const runMagicLut = async (pushLive, usbSend, options = {}) => {
      if (magicState.busy) return false;
      if (!magicState.imageB64) {
        showToast("Drop a reference photo first.");
        return false;
      }
      if (pushLive && (state.activeJobId || guide.startPending || guide.checkingFile || guide.choosingFile)) {
        showToast("Another operation is currently running.");
        return false;
      }
      const slot = Number($("magic-lut-slot").value || 1);
      const lutName = ($("magic-lut-name").value || "Magic_LUT").trim() || "Magic_LUT";
      const inputSpace = $("magic-lut-space").value || "slog3_sgamut3cine";
      const strength = Number($("magic-lut-strength").value || 0.8);
      const elevateMacosUsb = pushLive && usbSend
        ? (options.elevateMacosUsb !== undefined ? Boolean(options.elevateMacosUsb) : Boolean(state.macosUsbNeedsAdmin))
        : false;
      const macosElevationMode = pushLive && usbSend
        ? (options.macosElevationMode || $("confirm-macos-elev-mode")?.value || "auto")
        : "auto";

      magicState.busy = true;
      $("magic-lut-push-btn").disabled = true;
      $("magic-lut-preview-btn").disabled = true;
      $("magic-lut-status-chip").textContent = pushLive ? "Compiling & Pushing…" : "Cloning Palette…";
      $("magic-lut-status-chip").className = "status-tag running";

      let res;
      try {
        res = await apiPost(
          "/api/luts/magic-push",
          {
            image_b64: magicState.imageB64,
            lut_name: lutName,
            slot,
            input_space: inputSpace,
            strength,
            skin_protect: 0.9,
            push_live: Boolean(pushLive),
            usb_send: Boolean(usbSend),
            go: true,
            disp_lut: true,
            elevate_macos_usb: elevateMacosUsb,
            macos_elevation_mode: macosElevationMode,
          },
          true
        );
      } finally {
        magicState.busy = false;
        $("magic-lut-push-btn").disabled = !magicState.imageB64;
        $("magic-lut-preview-btn").disabled = !magicState.imageB64;
      }

      if (!res.ok || !res.data?.valid) {
        $("magic-lut-status-chip").textContent = "Failed";
        $("magic-lut-status-chip").className = "status-tag failed";
        $("magic-lut-hint").textContent = res.data?.error || "Magic LUT generation failed.";
        showToast(res.data?.error || "Magic LUT generation failed.");
        return false;
      }
      renderMagicLutResult(res.data);
      if (pushLive && res.data.job_id) {
        attachJobStream(res.data, false);
        $("magic-lut-status-chip").textContent = usbSend ? `Pushing Slot ${String(slot).padStart(2, "0")}` : `Dry-Run Slot ${String(slot).padStart(2, "0")}`;
        $("magic-lut-status-chip").className = "status-tag passed";
        $("magic-lut-hint").textContent = usbSend
          ? `Live EVF push started for Slot ${String(slot).padStart(2, "0")} (0 NAND writes).`
          : `Dry-run MLUT push queued for Slot ${String(slot).padStart(2, "0")} (camera offline · 0 USB).`;
        showToast(usbSend ? `Pushing Magic LUT to EVF Slot ${slot}…` : `Magic LUT dry-run started for Slot ${slot}.`);
      } else {
        $("magic-lut-status-chip").textContent = "LUT Ready";
        $("magic-lut-status-chip").className = "status-tag passed";
        $("magic-lut-hint").textContent = `Compiled ${res.data.filename} + 48,128 B IPSX (0 NAND).`;
      }
      return true;
    };

    const magicDz = $("magic-lut-dropzone");
    const magicFin = $("magic-lut-file-input");
    $("magic-lut-browse-btn").addEventListener("click", (e) => { e.stopPropagation(); magicFin.click(); });
    magicDz.addEventListener("click", () => magicFin.click());
    magicFin.addEventListener("change", () => void loadMagicPhotoFile(magicFin.files?.[0]));
    magicDz.addEventListener("dragover", (e) => { e.preventDefault(); magicDz.classList.add("drag-over"); });
    magicDz.addEventListener("dragleave", () => magicDz.classList.remove("drag-over"));
    magicDz.addEventListener("drop", (e) => {
      e.preventDefault();
      magicDz.classList.remove("drag-over");
      void loadMagicPhotoFile(e.dataTransfer?.files?.[0]);
    });
    $("magic-lut-strength").addEventListener("input", () => {
      $("magic-lut-strength-val").textContent = `${Math.round(Number($("magic-lut-strength").value || 0.8) * 100)}%`;
    });
    $("magic-lut-preview-btn").addEventListener("click", () => void runMagicLut(false, false));
    $("magic-lut-push-btn").addEventListener("click", () => {
      const slot = Number($("magic-lut-slot").value || 1);
      const slotLabel = String(slot).padStart(2, "0");
      const nm = ($("magic-lut-name").value || "Magic_LUT").trim() || "Magic_LUT";
      const isLive = Boolean(state.status?.connection?.ready_for_usb);
      if (!isLive) {
        void runMagicLut(true, false);
        return;
      }
      openConfirmModal({
        eyebrow: "Volatile Magic LUT EVF Push",
        title: `Push '${nm}' to EVF Slot ${slotLabel}`,
        summary: `Clones the reference photo into a 48,128 B 20³ IPSX LUT and loads it into volatile camera RAM slot ${slot} (0 NAND writes).`,
        cliText: `python -B tools/push_mlut_cube.py --slot ${slot} --name=${nm} --go --usb-send --firmware-shown 2.01`,
        hints: [
          {
            severity: "info",
            title: "Stills mode · USB Connection Mode = Mass Storage",
            detail: "Writes 0 bytes to /usr/data/lut — clears cleanly on battery pull.",
          },
        ],
        isLiveUsb: true,
        goLabel: "I Accept Risk — Push to EVF",
        onConfirm: async () => {
          const elevateMacosUsb = Boolean($("confirm-macos-admin")?.checked);
          const macosElevationMode = $("confirm-macos-elev-mode")?.value || "auto";
          transitionModalToProgress(`Pushing '${nm}' to EVF Slot ${slotLabel}`);
          const ok = await runMagicLut(true, true, { elevateMacosUsb, macosElevationMode });
          if (!ok) closeConfirmModal();
        },
        onSimulate: async () => {
          transitionModalToProgress(`Dry-Run '${nm}'`);
          const ok = await runMagicLut(true, false);
          if (!ok) closeConfirmModal();
        },
      });
    });
    $("magic-lut-dl-cube-btn").addEventListener("click", () => {
      const d = magicState.lastResult;
      if (!d?.cube_text) return;
      downloadBlob(d.cube_text, d.filename || "Magic_LUT.cube", "text/plain;charset=utf-8");
      showToast(`Downloaded ${d.filename || "Magic_LUT.cube"}.`);
    });
    $("magic-lut-dl-ipsx-btn").addEventListener("click", () => {
      const d = magicState.lastResult;
      if (!d?.ipsx_b64) return;
      const binStr = atob(d.ipsx_b64);
      const arr = new Uint8Array(binStr.length);
      for (let i = 0; i < binStr.length; i++) arr[i] = binStr.charCodeAt(i);
      downloadBlob(arr, d.ipsx_filename || "Magic_LUT_ipsx.bin", "application/octet-stream");
      showToast(`Downloaded ${d.ipsx_filename || "Magic_LUT_ipsx.bin"} (${Number(d.ipsx_bytes || 48128).toLocaleString()} B).`);
    });

    // Multi-Cam LAN Sync REC Start/Stop controls
    let mcBusy = false;
    const sendMultiCamSyncRec = async (action) => {
      if (mcBusy) return;
      const target = ($("mc-target-ip").value || "").trim();
      const pin = ($("mc-pin").value || "").trim();
      const seq = parseInt($("mc-seq").value || "1", 10);
      const fps = $("mc-fps").value || "23.976";
      const chip = $("mc-status-chip");
      const readout = $("mc-readout");
      if (!target) {
        readout.textContent = "Enter at least one RFC1918 LAN IPv4 address.";
        return;
      }
      mcBusy = true;
      $("mc-start-btn").disabled = true;
      $("mc-stop-btn").disabled = true;
      chip.textContent = action === "start" ? "Starting REC…" : "Stopping REC…";
      chip.className = "status-tag running";
      let res;
      try {
        res = await apiPost("/api/multicam/sync-rec", { target, action, pin, seq, fps }, true);
      } finally {
        mcBusy = false;
        $("mc-start-btn").disabled = false;
        $("mc-stop-btn").disabled = false;
      }
      if (!res.ok || !res.data?.valid) {
        chip.textContent = "Blocked";
        chip.className = "status-tag failed";
        readout.textContent = res.data?.error || "Sync REC trigger rejected.";
        showToast(res.data?.error || "Sync REC trigger rejected.");
        return;
      }
      const d = res.data;
      chip.textContent = action === "start" ? "REC Triggered" : "STOP Triggered";
      chip.className = "status-tag passed";
      const tgts = Array.isArray(d.targets) ? d.targets.join(", ") : target;
      readout.textContent = `${String(action).toUpperCase()} sent · seq #${d.seq ?? seq} · TC ${d.tc || "—"} (${d.fps || fps}) · ${d.packets_sent ?? 1} pkt → ${tgts}`;
      $("mc-seq").value = String((Number.isFinite(seq) && seq >= 1 ? seq : 1) + 1);
      showToast(`Multi-Cam Sync REC ${action.toUpperCase()} sent.`);
    };
    $("mc-start-btn").addEventListener("click", () => void sendMultiCamSyncRec("start"));
    $("mc-stop-btn").addEventListener("click", () => void sendMultiCamSyncRec("stop"));

    // Local Ed25519 Capture Provenance Verifier
    const provState = { mediaB64: null, mediaName: "", sidecarText: null, sidecarName: "", busy: false };
    $("prov-media-browse").addEventListener("click", () => $("prov-media-file").click());
    $("prov-sidecar-browse").addEventListener("click", () => $("prov-sidecar-file").click());
    $("prov-media-file").addEventListener("change", async () => {
      const f = $("prov-media-file").files?.[0];
      if (!f) return;
      try {
        provState.mediaB64 = await readFileAsDataUrl(f);
        provState.mediaName = f.name;
        $("prov-media-label").textContent = `Uploaded: ${f.name} (${f.size.toLocaleString()} B)`;
        $("prov-media-path").value = "";
      } catch (err) {
        showToast(String(err.message || err));
      }
    });
    $("prov-sidecar-file").addEventListener("change", async () => {
      const f = $("prov-sidecar-file").files?.[0];
      if (!f) return;
      try {
        provState.sidecarText = await f.text();
        provState.sidecarName = f.name;
        $("prov-sidecar-label").textContent = `Uploaded: ${f.name} (${f.size.toLocaleString()} B)`;
        $("prov-sidecar-path").value = "";
      } catch (err) {
        showToast(String(err.message || err));
      }
    });
    $("prov-clear-btn").addEventListener("click", () => {
      provState.mediaB64 = null;
      provState.mediaName = "";
      provState.sidecarText = null;
      provState.sidecarName = "";
      $("prov-media-file").value = "";
      $("prov-sidecar-file").value = "";
      $("prov-media-path").value = "";
      $("prov-sidecar-path").value = "";
      $("prov-pubkey-hex").value = "";
      $("prov-media-label").textContent = "No uploaded file selected";
      $("prov-sidecar-label").textContent = "No uploaded sidecar selected";
      $("prov-result-box").classList.add("hidden");
      $("prov-verdict-chip").textContent = "Ed25519 · Local";
      $("prov-verdict-chip").className = "status-tag neutral";
      $("prov-hint").textContent = "100% offline cryptographic check · zero cloud uploads.";
    });
    $("prov-verify-btn").addEventListener("click", async () => {
      if (provState.busy) return;
      const mediaPath = ($("prov-media-path").value || "").trim().replace(/^(["'])(.*)\1$/, "$2");
      const sidecarPath = ($("prov-sidecar-path").value || "").trim().replace(/^(["'])(.*)\1$/, "$2");
      const pubkeyHex = ($("prov-pubkey-hex").value || "").trim();
      const payload = {};
      if (mediaPath) {
        payload.media_path = mediaPath;
        if (sidecarPath) payload.sidecar_path = sidecarPath;
      } else if (provState.mediaB64 && provState.sidecarText) {
        payload.media_b64 = provState.mediaB64;
        payload.media_name = provState.mediaName;
        payload.sidecar_text = provState.sidecarText;
        payload.sidecar_name = provState.sidecarName;
      } else {
        $("prov-hint").textContent = "Select both a media file and .prov.json sidecar (or enter a local media path).";
        return;
      }
      if (pubkeyHex) payload.pubkey_hex = pubkeyHex;

      provState.busy = true;
      $("prov-verify-btn").disabled = true;
      $("prov-verdict-chip").textContent = "Verifying…";
      $("prov-verdict-chip").className = "status-tag running";
      let res;
      try {
        res = await apiPost("/api/provenance/verify", payload, true);
      } finally {
        provState.busy = false;
        $("prov-verify-btn").disabled = false;
      }
      if (!res.ok || !res.data?.valid) {
        $("prov-verdict-chip").textContent = res.status === 503 ? "Unavailable" : "Error";
        $("prov-verdict-chip").className = "status-tag failed";
        $("prov-hint").textContent = res.data?.error || "Provenance check failed.";
        $("prov-result-box").classList.add("hidden");
        return;
      }
      const d = res.data;
      const ok = Boolean(d.verified);
      $("prov-verdict-chip").textContent = ok ? "VERIFIED AUTHENTIC" : (d.status || "TAMPERED");
      $("prov-verdict-chip").className = "status-tag " + (ok ? "passed" : "failed");
      $("prov-hint").textContent = ok ? "Cryptographic signature & SHA-256 digest match." : "Verification failed — file or signature mismatch.";
      const box = $("prov-result-box");
      box.classList.remove("hidden");
      const banner = $("prov-verdict-banner");
      banner.className = "prov-verdict-banner " + (ok ? "authentic" : "tampered");
      $("prov-verdict-title").textContent = ok ? "VERIFIED AUTHENTIC" : (d.status || "TAMPERED");
      $("prov-verdict-reason").textContent = d.reason || (ok ? "All cryptographic checks passed." : "Integrity or signature check failed.");
      const checks = [
        ["SHA-256", d.sha256_match],
        ["File Size", d.size_match],
        ["Ed25519 Sig", d.sig_valid],
        ["Public Key", d.pubkey_match],
      ];
      $("prov-checks-row").innerHTML = checks
        .map(([lbl, pass]) => `<span class="status-tag ${pass ? "passed" : "failed"}">${escapeHtml(lbl)}: ${pass ? "PASS" : "FAIL"}</span>`)
        .join("");
      const cl = d.claim || {};
      const parts = [
        cl.camera ? `Camera: ${cl.camera}` : "",
        cl.fw ? `FW: ${cl.fw}` : "",
        d.actual_size != null ? `Size: ${Number(d.actual_size).toLocaleString()} B` : "",
        d.actual_sha256 ? `SHA-256: ${String(d.actual_sha256).slice(0, 16)}…` : "",
        d.pubkey ? `PubKey: ${String(d.pubkey).slice(0, 16)}…` : "",
      ].filter(Boolean);
      $("prov-claim-meta").textContent = parts.join(" · ") || d.media_name || "";
    });

    // Global Keyboard Shortcuts: 1-5 switch main tabs; Esc closes open modal/drawers
    document.addEventListener("keydown", (e) => {
      if ($("tool-finder").open) return;
      if (!$("pilot-confirm-modal").classList.contains("hidden")) {
        if (e.key === "Escape") $("pilot-modal-close").click();
        return;
      }
      if (e.key === "Escape") {
        closeOverflowMenu();
        if (!$("confirm-modal").classList.contains("hidden")) {
          if (state.modalJobMode && state.activeJobId) return;
          closeConfirmModal();
          return;
        }
        if (state.qrSync.enlarged) {
          state.qrSync.enlarged = false;
          $("qr-stage-col").classList.remove("is-enlarged");
          $("qr-enlarge-btn").textContent = "Enlarge";
          return;
        }
        if (state.customizeOpen) {
          state.customizeOpen = false;
          $("customize-toggle").setAttribute("aria-expanded", "false");
          setSmoothDrawerVisible($("customize-drawer"), false);
          return;
        }
        if (state.activityExpanded) {
          setActivityExpanded(false);
          return;
        }
        const activePanel = document.getElementById(`view-${state.activeView}`);
        if (activePanel) {
          const openDrawers = activePanel.querySelectorAll("details.monitor-drawer[open], details.setup-disclosure[open], details.preset-info[open]");
          if (openDrawers.length > 0) {
            for (const d of openDrawers) d.open = false;
          }
        }
        return;
      }

      if (e.ctrlKey || e.metaKey || e.altKey) return;
      const tgt = e.target;
      if (
        tgt &&
        (tgt.tagName === "INPUT" ||
          tgt.tagName === "TEXTAREA" ||
          tgt.tagName === "SELECT" ||
          tgt.isContentEditable)
      ) {
        return;
      }
      if (!$("confirm-modal").classList.contains("hidden")) return;
      if (e.key >= "1" && e.key <= "5") {
        const idx = Number(e.key) - 1;
        if (TOP_TAB_VIEWS[idx]) {
          e.preventDefault();
          switchView(TOP_TAB_VIEWS[idx], false);
        }
      }
    });
  }

  /* ── CLEAN EXTENSION HOOKS FOR WAVE 31 PANELS ───────────────────────── */

  window.StudioHubHooks = {
    version: "47.1",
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

    // Attach gliding active tab / pill indicators across top nav & segmented controls
    topNavPillGlide = attachGlidingIndicator(
      $("top-tablist"),
      ".top-tab",
      (el) => el.getAttribute("aria-selected") === "true",
      "pill"
    );
    regionGlide = attachGlidingIndicator(
      $("region-seg-group"),
      ".seg-btn",
      (el) => el.classList.contains("active"),
      "pill"
    );
    for (const t of document.querySelectorAll(".cli-tab")) {
      t.classList.toggle("active", t.dataset.shell === state.cliShell);
    }
    shellGlide = attachGlidingIndicator(
      $("shell-seg-group"),
      ".seg-btn",
      (el) => el.classList.contains("active"),
      "pill"
    );
    catGlide = attachGlidingIndicator(
      $("category-tabs"),
      ".cat-tab",
      (el) => el.classList.contains("active"),
      "pill"
    );
    fsBankGlide = attachGlidingIndicator(
      $("fs-bank-group"),
      ".seg-btn",
      (el) => el.classList.contains("active"),
      "pill"
    );
    fsAspectGlide = attachGlidingIndicator(
      $("fs-aspect-group"),
      ".seg-btn",
      (el) => el.classList.contains("active"),
      "pill"
    );

    window.addEventListener(
      "resize",
      () => {
        for (const c of glideControllers) c.sync();
      },
      { passive: true }
    );

    // Fine-pointer top-edge architectural specular sheen on cards
    if (isFinePointer && !motionPreference.matches) {
      const sheenSel = ".surface-card, .preset-card, .fs-look-card";
      let sheenRaf = 0;
      let sheenCard = null;
      let sheenClientX = 0;
      document.addEventListener(
        "pointermove",
        (e) => {
          if (e.pointerType && e.pointerType !== "mouse" && e.pointerType !== "pen") return;
          const card = e.target && typeof e.target.closest === "function" ? e.target.closest(sheenSel) : null;
          if (!card) return;
          sheenCard = card;
          sheenClientX = e.clientX;
          if (!sheenRaf) {
            sheenRaf = requestAnimationFrame(() => {
              sheenRaf = 0;
              if (!sheenCard) return;
              const rect = sheenCard.getBoundingClientRect();
              const relX = Math.max(0, Math.min(rect.width, sheenClientX - rect.left));
              sheenCard.style.setProperty("--sheen-x", `${relX.toFixed(1)}px`);
            });
          }
        },
        { passive: true }
      );
    }


  /* ── OPTIONAL ADVANCED PILOT-AP VAULT (2-STEP DOUBLE CONFIRMATION) ──── */

  let pilotAckPhrase = "I ACCEPT NAND BRICK RISK";

  function renderPilotApState(data) {
    if (!data) return;
    if (data.ack_phrase) pilotAckPhrase = String(data.ack_phrase);
    const unlocked = Boolean(data.unlocked);
    const pill = $("pilot-ap-state-pill");
    const lockedPane = $("pilot-ap-locked-pane");
    const unlockedPane = $("pilot-ap-unlocked-pane");
    if (pill) {
      pill.textContent = unlocked ? "Unlocked this session" : "Locked";
      pill.className = "status-tag " + (unlocked ? "running" : "neutral");
    }
    if (lockedPane) lockedPane.classList.toggle("hidden", unlocked);
    if (unlockedPane) unlockedPane.classList.toggle("hidden", !unlocked);

    const rd = data.readiness || {};
    const rline = $("pilot-ap-readiness-line");
    if (rline) {
      rline.textContent = rd.available
        ? (rd.package_built
            ? "Local pilot-ap/ workspace detected · Offline AP package built (0 CP NAND writes)."
            : "Local pilot-ap/ workspace detected · Build offline AP package first (0 USB, 0 NAND).")
        : "Standalone mode: pilot-ap/ scripts not found next to Studio Hub. Clone project-a7cii or set A7CII_MOD_ROOT to run offline builders directly.";
    }
    const shaEl = $("pilot-ap-stock-sha");
    if (shaEl && rd.stock_appfw_sha256) {
      shaEl.textContent = `${rd.stock_appfw_sha256.slice(0, 12)}…${rd.stock_appfw_sha256.slice(-6)}`;
    }
    const buildBtn = $("pilot-ap-build-btn");
    const testsBtn = $("pilot-ap-tests-btn");
    const stageBtn = $("pilot-ap-stage-btn");
    if (buildBtn) buildBtn.disabled = !rd.build_script_available;
    if (testsBtn) testsBtn.disabled = !rd.tests_script_available;
    if (stageBtn) stageBtn.disabled = !rd.stage_script_available;

    const cliEl = $("pilot-ap-cli-block");
    if (cliEl && rd.commands) {
      cliEl.textContent = [
        "# 1. Offline AP-only package build (0 USB, 0 NAND)",
        rd.commands.build_offline,
        "",
        "# 2. Read-only camera preflight + verified stock backup (0 NAND writes)",
        rd.commands.preflight_readonly,
        "",
        "# 3. One-time AP-only NAND install (manual Terminal only; requires backup + --yes)",
        rd.commands.install_nand,
        "",
        "# 4. Verified 1-command stock rollback (restores stock appFw.so + WBI2)",
        rd.commands.rollback_stock,
      ].join("\n");
    }
  }

  async function refreshPilotApStatus() {
    try {
      const data = await apiGet("/api/pilot-ap/status");
      renderPilotApState(data);
    } catch {
      /* keep locked */
    }
  }

  let pilotCloseTimer;
  function openPilotConfirmModal() {
    clearTimeout(pilotCloseTimer);
    const modal = $("pilot-confirm-modal");
    if (!modal) return;
    $("pilot-modal-eyebrow").textContent = "Warning — Step 1 of 2";
    $("pilot-modal-title").textContent = "Pilot-AP Writes to Internal Camera NAND";
    $("pilot-step1-body").classList.remove("hidden");
    $("pilot-step2-body").classList.add("hidden");
    const chk = $("pilot-step2-check");
    if (chk) chk.checked = false;
    const go2 = $("pilot-step2-confirm");
    if (go2) go2.disabled = true;
    modal.classList.remove("hidden");
    modal.inert = false;
    $("hub-shell").inert = true;
    modal.querySelector(".modal-card").scrollTop = 0;
    $("pilot-modal-close").focus({ preventScroll: true });
    if (motionPreference.matches) {
      modal.setAttribute("data-open", "true");
    } else {
      modal.setAttribute("data-open", "false");
      requestAnimationFrame(() => { if (!modal.inert) modal.setAttribute("data-open", "true"); });
    }
  }

  function closePilotConfirmModal() {
    const modal = $("pilot-confirm-modal");
    if (!modal) return;
    $("hub-shell").inert = false;
    modal.inert = true;
    modal.setAttribute("data-open", "false");
    const trigger = $("pilot-ap-begin-unlock");
    (trigger.getClientRects().length ? trigger : $("pilot-ap-vault").querySelector("summary")).focus({ preventScroll: true });
    if (motionPreference.matches) modal.classList.add("hidden");
    else pilotCloseTimer = setTimeout(() => modal.classList.add("hidden"), 180);
  }

  async function runPilotApAction(action) {
    if (state.activeJobId) {
      showToast("Another operation is currently running.");
      return;
    }
    const profile = $("pilot-ap-profile-select")?.value || "flagship-ntsc";
    const res = await apiPost("/api/pilot-ap/action", { action, profile }, true);
    if (!res.ok) {
      showToast(res.data?.error || "Pilot-AP action rejected.");
      appendLog(`FAIL  Pilot-AP: ${res.data?.error || "Request rejected."}`);
      return;
    }
    attachJobStream(res.data, true);
  }

  function bindPilotApVault() {
    $("pilot-ap-begin-unlock")?.addEventListener("click", () => openPilotConfirmModal());
    $("pilot-modal-close")?.addEventListener("click", () => closePilotConfirmModal());
    $("pilot-step1-cancel")?.addEventListener("click", () => closePilotConfirmModal());
    $("pilot-step1-next")?.addEventListener("click", () => {
      $("pilot-modal-eyebrow").textContent = "Final Confirmation — Step 2 of 2";
      $("pilot-modal-title").textContent = "Unlock tools for this session?";
      $("pilot-step1-body").classList.add("hidden");
      $("pilot-step2-body").classList.remove("hidden");
      $("pilot-step2-check").focus();
    });
    $("pilot-step2-back")?.addEventListener("click", () => {
      $("pilot-modal-eyebrow").textContent = "Warning — Step 1 of 2";
      $("pilot-modal-title").textContent = "Pilot-AP Writes to Internal Camera NAND";
      $("pilot-step2-body").classList.add("hidden");
      $("pilot-step1-body").classList.remove("hidden");
      $("pilot-step2-check").checked = false;
      $("pilot-step2-confirm").disabled = true;
      $("pilot-step1-cancel").focus();
    });
    $("pilot-step2-check")?.addEventListener("change", (e) => {
      const btn = $("pilot-step2-confirm");
      if (btn) btn.disabled = !Boolean(e.target?.checked);
    });
    $("pilot-step2-confirm")?.addEventListener("click", async () => {
      const chk = $("pilot-step2-check");
      if (!chk || !chk.checked) return;
      const res = await apiPost(
        "/api/pilot-ap/unlock",
        { confirm_step_1: true, confirm_step_2: true, ack_phrase: pilotAckPhrase },
        true
      );
      if (!res.ok) {
        showToast(res.data?.error || "Could not unlock Pilot-AP.");
        return;
      }
      renderPilotApState(res.data);
      closePilotConfirmModal();
      showToast("Pilot-AP unlocked for this session only (offline tools + manual CLI).");
    });
    $("pilot-ap-lock-btn")?.addEventListener("click", async () => {
      const res = await apiPost("/api/pilot-ap/lock", {}, true);
      if (res.ok) {
        renderPilotApState(res.data);
        showToast("Pilot-AP locked.");
      }
    });
    $("pilot-ap-build-btn")?.addEventListener("click", () => void runPilotApAction("build_package"));
    $("pilot-ap-tests-btn")?.addEventListener("click", () => void runPilotApAction("run_tests"));
    $("pilot-ap-stage-btn")?.addEventListener("click", () => void runPilotApAction("stage_sd"));
  }
    bindPilotApVault();
    renderMlutSlots();

    try {
      const savedAuto = localStorage.getItem("a7cii-hub-auto-restore");
      setAutoRestore(savedAuto === "1", false);
      const savedTech = localStorage.getItem("a7cii-hub-tech-details");
      state.techDetails = savedTech === "1";
      const shell = $("hub-shell");
      if (shell) shell.dataset.techDetails = String(state.techDetails);
      for (const tid of ["tech-details-toggle", "custom-tech-toggle"]) {
        const btn = $(tid);
        if (btn) {
          btn.setAttribute("aria-pressed", String(state.techDetails));
          btn.classList.toggle("active", state.techDetails);
        }
      }
    } catch {
      setAutoRestore(false, false);
    }

    try {
      const [catalog, safety] = await Promise.all([apiGet("/api/presets"), apiGet("/api/safety")]);
      state.catalog = catalog;
      state.safety = safety;
      renderSafetyView();
      void refreshPilotApStatus();
      applyPreset("flagship");
    } catch (err) {
      appendLog(`FAIL  Failed to initialize Studio Hub API: ${err.message}`);
      renderGuide();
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

    initTools(document.querySelector("#view-post-bridge .task-switch"));

    if (location.hash) routeFromLocation();
    try {
      await refreshWatchStatus();
    } catch {
      /* keep local preference */
    }

    setInterval(() => {
      if (!document.hidden) void pollStatus();
    }, 3500);
    document.addEventListener("visibilitychange", () => {
      if (!document.hidden) void pollStatus();
    });
  }

  document.addEventListener("DOMContentLoaded", init);
})();
