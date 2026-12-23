/* Project a7C II — Progressive-Disclosure Interactive Runtime (v28.0)
 * Clean-room vanilla ES6+ · Zero external dependencies · Reduced-motion safe
 */

(function () {
  "use strict";

  const root = document.documentElement;
  root.classList.add("js-ready");

  const prefersReduced =
    window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* ------------------------------------------------------------------
   * 1. Global Filmmaker | Engineer View Switcher (Progressive Disclosure)
   * ------------------------------------------------------------------ */
  const viewBtns = Array.prototype.slice.call(document.querySelectorAll("[data-view-mode]"));
  const switchBackBtn = document.getElementById("switch-back-filmmaker");
  const allDrawers = Array.prototype.slice.call(document.querySelectorAll("details.hood, details.deep-dive"));

  function applyViewMode(mode, shouldToggleDrawers) {
    const next = mode === "engineer" ? "engineer" : "filmmaker";
    root.setAttribute("data-view", next);

    viewBtns.forEach(function (btn) {
      btn.setAttribute("aria-pressed", btn.getAttribute("data-view-mode") === next ? "true" : "false");
    });

    if (shouldToggleDrawers) {
      allDrawers.forEach(function (det) {
        det.open = next === "engineer";
      });
    }

    try {
      localStorage.setItem("a7cii-site-view", next);
    } catch (_) {
      /* Storage unavailable */
    }
  }

  (function initViewMode() {
    try {
      const params = new URLSearchParams(window.location.search);
      if (params.get("view") === "engineer") {
        applyViewMode("engineer", true);
        return;
      }
    } catch (_) {
      /* Ignore */
    }
    applyViewMode("filmmaker", false);
  })();

  viewBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      applyViewMode(btn.getAttribute("data-view-mode"), true);
    });
  });

  if (switchBackBtn) {
    switchBackBtn.addEventListener("click", function () {
      applyViewMode("filmmaker", true);
    });
  }

  /* ------------------------------------------------------------------
   * 2. Appearance Toggle (Obsidian Dark default, optional Paper Light)
   * ------------------------------------------------------------------ */
  const themeBtn = document.getElementById("theme-toggle");
  const themeLabel = document.getElementById("theme-toggle-label");
  const themeMeta = document.querySelector('meta[name="theme-color"]');

  function applyTheme(mode) {
    const next = mode === "light" ? "light" : "dark";
    root.setAttribute("data-theme", next);
    if (themeLabel) {
      themeLabel.textContent = next === "dark" ? "Light" : "Dark";
    }
    if (themeMeta) {
      themeMeta.setAttribute("content", next === "dark" ? "#0c0d10" : "#f3f2ee");
    }
    try {
      localStorage.setItem("a7cii-site-theme", next);
    } catch (_) {
      /* Storage unavailable */
    }
  }

  try {
    const savedTheme = localStorage.getItem("a7cii-site-theme");
    if (savedTheme === "light" || savedTheme === "dark") {
      applyTheme(savedTheme);
    }
  } catch (_) {
    /* Ignore */
  }

  if (themeBtn) {
    themeBtn.addEventListener("click", function () {
      const current = root.getAttribute("data-theme") === "light" ? "light" : "dark";
      applyTheme(current === "dark" ? "light" : "dark");
    });
  }

  /* ------------------------------------------------------------------
   * 3. Hairline Reading Progress Bar & Calm Reveal Animations
   * ------------------------------------------------------------------ */
  const progressBar = document.getElementById("read-progress-bar");
  if (progressBar && !prefersReduced) {
    let ticking = false;
    function updateProgress() {
      const doc = document.documentElement;
      const maxScroll = Math.max(1, doc.scrollHeight - window.innerHeight);
      const ratio = Math.min(1, Math.max(0, window.scrollY / maxScroll));
      progressBar.style.transform = "scaleX(" + ratio.toFixed(4) + ")";
      ticking = false;
    }
    window.addEventListener(
      "scroll",
      function () {
        if (!ticking) {
          ticking = true;
          window.requestAnimationFrame(updateProgress);
        }
      },
      { passive: true }
    );
    updateProgress();
  }

  const revealNodes = Array.prototype.slice.call(document.querySelectorAll(".reveal"));
  function revealVisibleNow() {
    const vh = window.innerHeight || 900;
    const hashId = window.location.hash ? window.location.hash.slice(1) : "";
    const hashTarget = hashId ? document.getElementById(hashId) : null;
    revealNodes.forEach(function (el) {
      if (el.classList.contains("is-visible")) return;
      const rect = el.getBoundingClientRect();
      if (rect.top < vh * 1.15 && rect.bottom > -200) {
        el.classList.add("is-visible");
      } else if (hashTarget && (el === hashTarget || el.contains(hashTarget))) {
        el.classList.add("is-visible");
      }
    });
  }

  if (prefersReduced || typeof IntersectionObserver === "undefined") {
    revealNodes.forEach(function (el) {
      el.classList.add("is-visible");
    });
  } else {
    const revealIO = new IntersectionObserver(
      function (entries) {
        entries.forEach(function (entry) {
          if (entry.isIntersecting) {
            entry.target.classList.add("is-visible");
            revealIO.unobserve(entry.target);
          }
        });
      },
      { rootMargin: "160px 0px 80px 0px", threshold: 0.01 }
    );
    revealNodes.forEach(function (el) {
      revealIO.observe(el);
    });
    revealVisibleNow();
    window.requestAnimationFrame(revealVisibleNow);
    window.addEventListener("load", revealVisibleNow);
    window.addEventListener("scroll", revealVisibleNow, { passive: true });
    window.addEventListener("hashchange", function () {
      revealVisibleNow();
      window.setTimeout(revealVisibleNow, 80);
    });
  }

  /* ------------------------------------------------------------------
   * 4. Hero Live Camera Monitor Preview Switcher
   * ------------------------------------------------------------------ */
  const HERO_PREVIEWS = {
    ff60p: {
      src: "assets/renders/ff60p_open_gate_toast.png",
      alt: "Rendered Sony a7C II camera screen displaying Full-Frame 4K 60p 3:2 Open Gate confirmation toast cleanly below the recording timer",
      tag: "640×480 OSD",
      caption: "Full-Frame 4K 60p and Open Gate confirmation banner positioned below the recording timer."
    },
    waveform: {
      src: "assets/renders/focus_rack_waveform.png",
      alt: "Rendered camera screen showing live A to B focus pull track in meters beside a compact live exposure waveform",
      tag: "FOCUS + SCOPE",
      caption: "A↔B focus distance scale in meters paired beside a compact exposure waveform."
    },
    elzone: {
      src: "assets/renders/el_zone_exposure.png",
      alt: "Rendered camera screen displaying 15-stop EL Zone color scale legend with focus pull track",
      tag: "60 FPS EL ZONE",
      caption: "15-stop EL Zone exposure map with bottom stop legend, hardware-accelerated at 60 fps."
    },
    wakeheal: {
      src: "assets/renders/wake_heal_restored.png",
      alt: "Rendered Sony a7C II camera screen displaying Proven Suspend-to-RAM Wake-Heal CP Restored OK confirmation banner",
      tag: "PROVEN · 911 MS",
      caption: "Silicon-proven Wake-Heal restores all 92 active coprocessor spans in 911 ms after sleep with zero flash writes."
    }
  };

  const heroTabs = Array.prototype.slice.call(document.querySelectorAll("[data-hero-preview]"));
  const heroImg = document.getElementById("hero-preview-img");
  const heroCaption = document.getElementById("hero-preview-caption");
  const heroTag = document.getElementById("hero-preview-tag");

  heroTabs.forEach(function (tab) {
    tab.addEventListener("click", function () {
      const key = tab.getAttribute("data-hero-preview");
      const item = HERO_PREVIEWS[key];
      if (!item) return;

      heroTabs.forEach(function (t) {
        t.setAttribute("aria-selected", t === tab ? "true" : "false");
      });

      if (heroImg) {
        heroImg.src = item.src;
        heroImg.alt = item.alt;
      }
      if (heroCaption) heroCaption.textContent = item.caption;
      if (heroTag) heroTag.textContent = item.tag;
    });
  });

  /* ------------------------------------------------------------------
   * 4B. At a Glance — Accessible Category Tabs (Keyboard + Jump Filter)
   * ------------------------------------------------------------------ */
  const glanceTabs = Array.prototype.slice.call(document.querySelectorAll("#glance-tablist [data-glance]"));
  const glancePanels = {
    video: document.getElementById("gpanel-video"),
    color: document.getElementById("gpanel-color"),
    monitoring: document.getElementById("gpanel-monitoring"),
    focus: document.getElementById("gpanel-focus"),
    ecosystem: document.getElementById("gpanel-ecosystem")
  };

  function selectGlanceTab(key, shouldFocus) {
    glanceTabs.forEach(function (tab) {
      const active = tab.getAttribute("data-glance") === key;
      tab.setAttribute("aria-selected", active ? "true" : "false");
      tab.tabIndex = active ? 0 : -1;
      if (active && shouldFocus) {
        tab.focus();
      }
      if (active && typeof tab.scrollIntoView === "function") {
        tab.scrollIntoView({ block: "nearest", inline: "nearest" });
      }
    });
    Object.keys(glancePanels).forEach(function (k) {
      const panel = glancePanels[k];
      if (panel) panel.hidden = k !== key;
    });
  }

  glanceTabs.forEach(function (tab, idx) {
    tab.tabIndex = idx === 0 ? 0 : -1;
    tab.addEventListener("click", function () {
      selectGlanceTab(tab.getAttribute("data-glance"), false);
    });
    tab.addEventListener("keydown", function (e) {
      let nextIdx = -1;
      if (e.key === "ArrowRight") nextIdx = (idx + 1) % glanceTabs.length;
      else if (e.key === "ArrowLeft") nextIdx = (idx - 1 + glanceTabs.length) % glanceTabs.length;
      else if (e.key === "Home") nextIdx = 0;
      else if (e.key === "End") nextIdx = glanceTabs.length - 1;
      if (nextIdx >= 0) {
        e.preventDefault();
        selectGlanceTab(glanceTabs[nextIdx].getAttribute("data-glance"), true);
      }
    });
  });

  /* ------------------------------------------------------------------
   * 5. Capabilities Category Tabs + Instant Live Keyword Search
   * ------------------------------------------------------------------ */
  const capBtns = Array.prototype.slice.call(document.querySelectorAll("[data-cap-cat]"));
  const capCards = Array.prototype.slice.call(document.querySelectorAll("#cap-grid .cap-card"));
  const capCount = document.getElementById("cap-count");
  const capSearch = document.getElementById("cap-search");
  const capSearchClear = document.getElementById("cap-search-clear");
  const capEmpty = document.getElementById("cap-empty");
  const capResetBtn = document.getElementById("cap-reset-btn");

  let activeCapCat = "all";
  let activeCapQuery = "";

  const capIndex = capCards.map(function (card) {
    return {
      el: card,
      cat: card.getAttribute("data-cat") || "",
      haystack: (card.textContent || "").toLowerCase()
    };
  });

  function applyCapabilityFilter() {
    const q = activeCapQuery.trim().toLowerCase();
    const terms = q ? q.split(/\s+/).filter(Boolean) : [];
    let shown = 0;

    capBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-cap-cat") === activeCapCat ? "true" : "false");
    });

    capIndex.forEach(function (item) {
      const catOk = activeCapCat === "all" || item.cat === activeCapCat;
      const queryOk =
        terms.length === 0 ||
        terms.every(function (t) {
          return item.haystack.indexOf(t) !== -1;
        });
      const match = catOk && queryOk;
      item.el.hidden = !match;
      if (match) shown += 1;
    });

    if (capCount) {
      capCount.textContent =
        q.length > 0
          ? shown + " of " + capCards.length + ' matching "' + activeCapQuery.trim() + '"'
          : shown + " of " + capCards.length + " capabilities";
    }
    if (capSearchClear) {
      capSearchClear.hidden = activeCapQuery.length === 0;
    }
    if (capEmpty) {
      capEmpty.hidden = shown > 0;
    }
    revealVisibleNow();
  }

  capBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeCapCat = btn.getAttribute("data-cap-cat") || "all";
      applyCapabilityFilter();
    });
  });

  if (capSearch) {
    capSearch.addEventListener("input", function () {
      activeCapQuery = capSearch.value || "";
      applyCapabilityFilter();
    });
  }

  if (capSearchClear) {
    capSearchClear.addEventListener("click", function () {
      activeCapQuery = "";
      if (capSearch) {
        capSearch.value = "";
        capSearch.focus();
      }
      applyCapabilityFilter();
    });
  }

  if (capResetBtn) {
    capResetBtn.addEventListener("click", function () {
      activeCapCat = "all";
      activeCapQuery = "";
      if (capSearch) capSearch.value = "";
      applyCapabilityFilter();
    });
  }

  const capAllBtn = document.querySelector('[data-cap-cat="all"]');
  if (capAllBtn) {
    capAllBtn.textContent = "All (" + capCards.length + ")";
  }
  applyCapabilityFilter();

  const jumpBtns = Array.prototype.slice.call(document.querySelectorAll("[data-jump-cat]"));
  const capSection = document.getElementById("capabilities");
  jumpBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeCapCat = btn.getAttribute("data-jump-cat") || "all";
      activeCapQuery = "";
      if (capSearch) capSearch.value = "";
      applyCapabilityFilter();
      if (capSection && typeof capSection.scrollIntoView === "function") {
        capSection.scrollIntoView({ behavior: prefersReduced ? "auto" : "smooth", block: "start" });
      }
    });
  });

  /* ------------------------------------------------------------------
   * 6. Interactive Before/After Wipe Comparison + Gallery & Lightbox
   * ------------------------------------------------------------------ */
  const COMPARE_PAIRS = {
    halation: {
      title: "Live 800T Halation vs. Full-Frame Film Grain",
      caption: "Drag the divider or use arrow keys to compare compiled AArch64 NEON full-frame 35mm grain against real-time red-orange 800T halation layered under camera HUD.",
      leftLabel: "35mm Grain",
      rightLabel: "Live 800T Halation",
      beforeSrc: "assets/renders/cinema_grain_full.png",
      beforeAlt: "Compiled full-frame 35mm film grain render",
      afterSrc: "assets/renders/live_halation_800t_hud.png",
      afterAlt: "Compiled camera screen render displaying real-time red-orange 800T highlight halation beneath viewfinder overlays"
    },
    scopes: {
      title: "Live Waveform + Focus Rack vs. 15-Stop EL Zone",
      caption: "Compare Tier B ARM64 NEON live waveform beside A↔B focus distance scaling against Tier A zero-latency 60 fps hardware EL Zone stops.",
      leftLabel: "Waveform + Focus",
      rightLabel: "15-Stop EL Zone",
      beforeSrc: "assets/renders/focus_rack_waveform.png",
      beforeAlt: "Rendered camera screen showing live A to B focus pull track beside compact exposure waveform",
      afterSrc: "assets/renders/el_zone_exposure.png",
      afterAlt: "Rendered camera screen displaying 15-stop EL Zone color scale legend"
    },
    hud: {
      title: "Pro Depth-of-Field Tape vs. AF Limiter + Auto-ETTR HUD",
      caption: "Compare the optional ARRI-style Depth-of-Field Focus Tape against universal AF Focus Range Limiter A–B paired with live Auto-ETTR headroom.",
      leftLabel: "Pro DoF Tape",
      rightLabel: "AF Limiter + ETTR",
      beforeSrc: "assets/renders/pro_dof_tape.png",
      beforeAlt: "Rendered camera screen showing Pro Depth-of-Field focus tape, lens data, temperature, and voltage",
      afterSrc: "assets/renders/cinema_hud_af_limiter_ettr.png",
      afterAlt: "Compiled camera screen render displaying Cinema HUD with AF Focus Limiter badge and live Auto-ETTR exposure headroom"
    },
    color: {
      title: "4-Way Film Texture Compare vs. Spectral 3D-MLUT Swatches",
      caption: "Compare the four-panel highlight halation and grain calibration chart against the hardware 20-cubed Spectral 3D-MLUT print-film ColorChecker matrix.",
      leftLabel: "4-Way Grain Compare",
      rightLabel: "Spectral MLUT Matrix",
      beforeSrc: "assets/renders/cinema_grain_grid.png",
      beforeAlt: "Four-panel comparison showing clean test chart, warm highlight halation, 35mm film grain, and full combined film look",
      afterSrc: "assets/renders/color_science_swatch_matrix.png",
      afterAlt: "ColorChecker calibration swatch comparison across spectral 3D monitor LUT print stocks"
    }
  };

  const compareStage = document.getElementById("compare-stage");
  const compareBeforeWrap = document.getElementById("compare-before-wrap");
  const compareBeforeImg = document.getElementById("compare-before-img");
  const compareAfterImg = document.getElementById("compare-after-img");
  const compareDivider = document.getElementById("compare-divider");
  const compareRange = document.getElementById("compare-range");
  const compareTitle = document.getElementById("compare-title");
  const compareCaption = document.getElementById("compare-caption");
  const compareLeftLabel = document.getElementById("compare-left-label");
  const compareRightLabel = document.getElementById("compare-right-label");
  const comparePairBtns = Array.prototype.slice.call(document.querySelectorAll("[data-compare-pair]"));

  function setComparePercent(pct) {
    const clamped = Math.max(0, Math.min(100, Number(pct) || 0));
    const rightInset = (100 - clamped).toFixed(2) + "%";
    if (compareBeforeWrap) {
      compareBeforeWrap.style.clipPath = "inset(0 " + rightInset + " 0 0)";
    }
    if (compareDivider) {
      compareDivider.style.left = clamped.toFixed(2) + "%";
    }
    if (compareRange && String(compareRange.value) !== String(Math.round(clamped))) {
      compareRange.value = String(Math.round(clamped));
    }
  }

  if (compareRange) {
    compareRange.addEventListener("input", function () {
      setComparePercent(compareRange.value);
    });
    setComparePercent(compareRange.value || 50);
  }

  if (compareStage) {
    let dragging = false;
    function updateFromPointer(clientX) {
      const rect = compareStage.getBoundingClientRect();
      if (rect.width <= 0) return;
      const pct = ((clientX - rect.left) / rect.width) * 100;
      setComparePercent(pct);
    }
    compareStage.addEventListener("pointerdown", function (e) {
      if (e.target === compareRange) return;
      dragging = true;
      if (typeof compareStage.setPointerCapture === "function") {
        try {
          compareStage.setPointerCapture(e.pointerId);
        } catch (_) {
          /* Ignore */
        }
      }
      updateFromPointer(e.clientX);
    });
    compareStage.addEventListener("pointermove", function (e) {
      if (!dragging) return;
      updateFromPointer(e.clientX);
    });
    compareStage.addEventListener("pointerup", function () {
      dragging = false;
    });
    compareStage.addEventListener("pointercancel", function () {
      dragging = false;
    });
  }

  comparePairBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const key = btn.getAttribute("data-compare-pair");
      const pair = COMPARE_PAIRS[key];
      if (!pair) return;
      comparePairBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      if (compareTitle) compareTitle.textContent = pair.title;
      if (compareCaption) compareCaption.textContent = pair.caption;
      if (compareLeftLabel) compareLeftLabel.textContent = pair.leftLabel;
      if (compareRightLabel) compareRightLabel.textContent = pair.rightLabel;
      if (compareBeforeImg) {
        compareBeforeImg.src = pair.beforeSrc;
        compareBeforeImg.alt = pair.beforeAlt;
      }
      if (compareAfterImg) {
        compareAfterImg.src = pair.afterSrc;
        compareAfterImg.alt = pair.afterAlt;
      }
      setComparePercent(50);
    });
  });

  const grainToggleBtns = Array.prototype.slice.call(document.querySelectorAll("[data-grain-view]"));
  const grainCardImg = document.getElementById("grain-card-img");
  const grainCardTrigger = document.getElementById("grain-card-trigger");

  grainToggleBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const mode = btn.getAttribute("data-grain-view");
      const isFull = mode === "full";
      const src = isFull ? "assets/renders/cinema_grain_full.png" : "assets/renders/cinema_grain_grid.png";

      grainToggleBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      if (grainCardImg) grainCardImg.src = src;
      if (grainCardTrigger) grainCardTrigger.setAttribute("data-lightbox-src", src);
    });
  });

  const lightbox = document.getElementById("lightbox");
  const lightboxImg = document.getElementById("lightbox-img");
  const lightboxTitle = document.getElementById("lightbox-title");
  const lightboxCaption = document.getElementById("lightbox-caption");
  const lightboxClose = document.getElementById("lightbox-close");
  const lightboxTriggers = Array.prototype.slice.call(document.querySelectorAll("[data-lightbox-src]"));
  let lastFocusedTrigger = null;

  function closeLightbox() {
    if (!lightbox || lightbox.hidden) return;
    lightbox.hidden = true;
    document.body.style.overflow = "";
    if (lastFocusedTrigger && typeof lastFocusedTrigger.focus === "function") {
      lastFocusedTrigger.focus();
    }
  }

  lightboxTriggers.forEach(function (trigger) {
    trigger.addEventListener("click", function () {
      if (!lightbox) return;
      lastFocusedTrigger = trigger;
      const src = trigger.getAttribute("data-lightbox-src");
      const title = trigger.getAttribute("data-lightbox-title") || "Camera Screen Preview";
      const caption = trigger.getAttribute("data-lightbox-caption") || "";

      if (lightboxImg && src) {
        lightboxImg.src = src;
        lightboxImg.alt = title;
      }
      if (lightboxTitle) lightboxTitle.textContent = title;
      if (lightboxCaption) lightboxCaption.textContent = caption;

      lightbox.hidden = false;
      document.body.style.overflow = "hidden";
      if (lightboxClose) lightboxClose.focus();
    });
  });

  if (lightboxClose) {
    lightboxClose.addEventListener("click", closeLightbox);
  }
  if (lightbox) {
    lightbox.addEventListener("click", function (e) {
      if (e.target === lightbox) closeLightbox();
    });
  }
  document.addEventListener("keydown", function (e) {
    if (e.key === "Escape") closeLightbox();
  });

  /* ------------------------------------------------------------------
   * 7. Studio Hub Interactive Configurator + Power-User CLI Drawer
   * ------------------------------------------------------------------ */
  const hubState = {
    os: "hub",
    preset: "flagship",
    region: "ntsc",
    action: "selftest"
  };

  const osBtns = Array.prototype.slice.call(document.querySelectorAll("[data-os]"));
  const presetBtns = Array.prototype.slice.call(document.querySelectorAll("[data-preset]"));
  const regionBtns = Array.prototype.slice.call(document.querySelectorAll("[data-region]"));
  const actionBtns = Array.prototype.slice.call(document.querySelectorAll("[data-action]"));

  const optWakeHeal = document.getElementById("opt-wake-heal");
  const optFf60p = document.getElementById("opt-ff60p");
  const optScopes = document.getElementById("opt-scopes");
  const optW24Tools = document.getElementById("opt-w24-tools");
  const optW24Reclaim = document.getElementById("opt-w24-reclaim");
  const optMlut = document.getElementById("opt-mlut");
  const optDsq = document.getElementById("opt-dsq");
  const optStills = document.getElementById("opt-stills");
  const optW25 = document.getElementById("opt-w25");
  const optTuneGrain = document.getElementById("opt-tune-grain");
  const optBtMic = document.getElementById("opt-bt-mic");
  const wakeHealNote = document.getElementById("wake-heal-note");

  const hubSummaryTitle = document.getElementById("hub-summary-title");
  const hubSummaryMeta = document.getElementById("hub-summary-meta");
  const cmdMeta = document.getElementById("cmd-meta");
  const cmdOutput = document.getElementById("cmd-output");
  const cmdCopyBtn = document.getElementById("cmd-copy-btn");
  const cmdCopyStatus = document.getElementById("cmd-copy-status");
  const setupCopyBtn = document.getElementById("setup-copy-btn");
  const setupCmdBlock = document.getElementById("setup-cmd-block");

  const allToggles = [optWakeHeal, optFf60p, optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25, optTuneGrain, optBtMic];

  function applyPresetDefaults(preset) {
    hubState.preset = preset;
    if (preset === "flagship") {
      [optWakeHeal, optFf60p, optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25].forEach(function (el) {
        if (el) el.checked = true;
      });
      if (optTuneGrain) optTuneGrain.checked = false;
      if (optBtMic) optBtMic.checked = false;
    } else if (preset === "multi") {
      if (optFf60p) optFf60p.checked = hubState.region === "pal";
      if (optWakeHeal) optWakeHeal.checked = hubState.region === "pal";
      [optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25].forEach(function (el) {
        if (el) el.checked = true;
      });
      if (optTuneGrain) optTuneGrain.checked = false;
      if (optBtMic) optBtMic.checked = false;
    } else {
      if (optFf60p) optFf60p.checked = false;
      if (optWakeHeal) optWakeHeal.checked = false;
      [optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25].forEach(function (el) {
        if (el) el.checked = true;
      });
      if (optTuneGrain) optTuneGrain.checked = false;
      if (optBtMic) optBtMic.checked = false;
    }
    renderHubConfig();
  }

  function renderHubConfig() {
    const modeMap = {
      flagship: "multi",
      multi: "multi",
      menus: "menus-only",
      "4k": "4k"
    };
    const presetLabels = {
      flagship: "Cinema Flagship",
      multi: "Proven Baseline",
      menus: "Menus Only",
      "4k": "4K Open Gate"
    };

    const cliMode = modeMap[hubState.preset] || "multi";
    const isPal = hubState.region === "pal";
    const wantFf60p = Boolean(optFf60p && optFf60p.checked);
    const useNtsc2f = !isPal && wantFf60p && (hubState.preset === "flagship" || cliMode === "menus-only");
    const wantWake = Boolean(optWakeHeal && optWakeHeal.checked);
    const wakePoolMatches =
      cliMode === "multi" &&
      wantFf60p &&
      (isPal || useNtsc2f) &&
      Boolean(optDsq && optDsq.checked) &&
      Boolean(optStills && optStills.checked);
    const wakeActive = wantWake && wakePoolMatches;

    if (wakeHealNote) {
      if (wakeActive) {
        wakeHealNote.textContent =
          "Active: hardware-proven recovery restores modules automatically after sleep and power switches with zero flash writes.";
      } else if (wantWake) {
        wakeHealNote.textContent =
          "Requires Cinema Flagship (NTSC or PAL) or PAL Proven Baseline with Full-Frame 4K 50p/60p, De-Squeeze, and XPAN enabled.";
      } else {
        wakeHealNote.textContent =
          "Cold-boot mode: power-off or battery pull returns volatile camera memory to factory stock.";
      }
    }

    const enabledCount = allToggles.filter(function (el) {
      return el && el.checked;
    }).length;
    const regionLabel = isPal ? "PAL (25p / 50p)" : "NTSC (24p / 60p)";
    const wakeTag = wakeActive ? "Wake-Heal Proven ON" : "Cold-Boot Reset";

    if (hubSummaryTitle) {
      hubSummaryTitle.textContent =
        (presetLabels[hubState.preset] || "Custom Profile") +
        " · " +
        enabledCount +
        " group" +
        (enabledCount === 1 ? "" : "s") +
        " selected";
    }
    if (hubSummaryMeta) {
      hubSummaryMeta.textContent = regionLabel + " · " + wakeTag + " · Volatile RAM Only";
    }

    if (!cmdOutput || !cmdMeta) return;

    if (hubState.os === "hub") {
      cmdMeta.textContent = "Studio Hub · Local Interface · 0 Flash Writes";
      cmdOutput.textContent =
        "# Launch Project a7C II Studio Hub v28.0\n" +
        "python3 -B apps/studio_hub/launcher.py\n" +
        "# Opens the calm 5-view manager with Wake-Heal, LUT Lab, Post Bridge & Doctor";
      return;
    }

    const pyPrefix = hubState.os === "powershell" ? "python -B" : "python3 -B";
    const sep = hubState.os === "powershell" ? "\\" : "/";

    if (hubState.action === "telemetry") {
      cmdMeta.textContent = "Read-Only Status Check · 0 Memory Writes · 1 USB Session";
      cmdOutput.textContent = pyPrefix + " tools" + sep + "apply_a7cii_suite.py --telemetry all --go";
      return;
    }

    if (hubState.action === "mlut") {
      cmdMeta.textContent = "Load Custom .cube LUT into Camera RAM · 0 Flash Writes";
      cmdOutput.textContent =
        pyPrefix + " tools" + sep + "push_mlut_cube.py --cube luts" + sep + "a7cii_FalseColor_SLOG3.cube --slot 1 --go";
      return;
    }

    const flags = ["--mode", cliMode];
    if (isPal) flags.push("--pal");

    if (useNtsc2f) {
      flags.push("--lab-ff60p-2f");
    } else if (!wantFf60p && cliMode === "multi") {
      flags.push("--no-ff60p");
    }

    if (cliMode === "4k" || cliMode === "menus-only") flags.push("--pro-bitrate");
    if (wakePoolMatches && !wantWake) flags.push("--no-wake-heal");
    if (optScopes && !optScopes.checked) flags.push("--no-scopes", "--no-focus-rack");
    if (optW24Tools && !optW24Tools.checked) flags.push("--no-digital-slate", "--no-lcd-cal", "--no-sd-unlock");
    if (optW24Reclaim && !optW24Reclaim.checked) flags.push("--no-precap-timeshift", "--no-evf-debounce");
    if (optMlut && !optMlut.checked) flags.push("--no-mlut-ram", "--no-film-rolls", "--no-film-recipes");
    if (optDsq && !optDsq.checked) flags.push("--no-dsq", "--no-frame-guides");
    if (optStills && !optStills.checked) flags.push("--no-pixel-shift", "--no-xpan", "--no-stills-fx", "--no-raw-stack");
    if (optW25 && !optW25.checked) flags.push("--no-cinema-textures", "--no-astro-macro", "--no-film-fx-live", "--no-motion-lab");
    if (optTuneGrain && optTuneGrain.checked) flags.push("--imola-master");
    if (optBtMic && optBtMic.checked) flags.push("--bt-mic");

    flags.push(hubState.action === "apply" ? "--go" : "--selftest");

    cmdMeta.textContent = regionLabel + " · Mode " + cliMode + " · " + wakeTag;
    const baseCmd = pyPrefix + " tools" + sep + "apply_a7cii_suite.py " + flags.join(" ");
    cmdOutput.textContent =
      hubState.os === "powershell" ? "$env:PYTHONDONTWRITEBYTECODE='1'\n" + baseCmd : baseCmd;
  }

  osBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      hubState.os = btn.getAttribute("data-os");
      osBtns.forEach(function (b) {
        b.setAttribute("aria-selected", b === btn ? "true" : "false");
      });
      renderHubConfig();
    });
  });

  presetBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      presetBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      applyPresetDefaults(btn.getAttribute("data-preset"));
    });
  });

  regionBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      hubState.region = btn.getAttribute("data-region");
      regionBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      renderHubConfig();
    });
  });

  actionBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      hubState.action = btn.getAttribute("data-action");
      actionBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      renderHubConfig();
    });
  });

  allToggles.forEach(function (el) {
    if (el) el.addEventListener("change", renderHubConfig);
  });

  function copyWithFeedback(btn, text, defaultLabel) {
    if (!text || !btn) return;
    function done() {
      btn.textContent = "Copied ✓";
      if (cmdCopyStatus) cmdCopyStatus.textContent = "Command copied to clipboard.";
      window.setTimeout(function () {
        btn.textContent = defaultLabel;
      }, 1800);
    }
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(text).then(done).catch(done);
    } else {
      done();
    }
  }

  if (cmdCopyBtn) {
    cmdCopyBtn.addEventListener("click", function () {
      copyWithFeedback(cmdCopyBtn, cmdOutput ? cmdOutput.textContent : "", "Copy Command");
    });
  }

  if (setupCopyBtn) {
    setupCopyBtn.addEventListener("click", function () {
      copyWithFeedback(setupCopyBtn, setupCmdBlock ? setupCmdBlock.textContent : "", "Copy Setup Steps");
    });
  }

  renderHubConfig();

  /* ------------------------------------------------------------------
   * 8. Checkable Setup Checklist
   * ------------------------------------------------------------------ */
  const checkInputs = Array.prototype.slice.call(document.querySelectorAll("#safety-checklist input[data-check]"));
  const checkFill = document.getElementById("checklist-fill");
  const checkStatus = document.getElementById("checklist-status");
  const checkReady = document.getElementById("checklist-ready");

  function updateChecklist() {
    const total = checkInputs.length;
    let count = 0;
    checkInputs.forEach(function (inp, idx) {
      const item = inp.closest(".checklist__item");
      const badge = item ? item.querySelector(".checklist__check") : null;
      if (inp.checked) {
        count += 1;
        if (item) item.classList.add("is-done");
        if (badge) badge.textContent = "✓";
      } else {
        if (item) item.classList.remove("is-done");
        if (badge) badge.textContent = String(idx + 1);
      }
    });
    if (checkFill && total > 0) {
      checkFill.style.width = ((count / total) * 100).toFixed(1) + "%";
    }
    if (checkStatus) {
      checkStatus.textContent = count + " of " + total + " steps checked";
    }
    if (checkReady) {
      checkReady.hidden = count !== total;
    }
  }

  checkInputs.forEach(function (inp) {
    inp.addEventListener("change", updateChecklist);
  });
  updateChecklist();

  /* ------------------------------------------------------------------
   * 9. Engineer Deep Dive — Interactive 3-CPU Processor Inspector
   * ------------------------------------------------------------------ */
  const CPU_DATA = {
    ap: {
      isa: "AArch64 · ARMv8.0-A",
      base: "appFw.so · libmpr.so · libObj.so",
      title: "AP — Cortex-A53 Linux Application Processor",
      summary:
        "Hosts the Sony menu UI, media muxer, display compositor, and all Wave 1–28 anonymous RWX mmap Level 37 PIC modules. Every module stays under the 65,520 B libJit cap with zero ARMv8.1 LSE atomics and zero ADRP instructions in PIC caves.",
      bullets: [
        "<strong>Cinema Lab 2-Group Hub &amp; Wave 28 UX:</strong> Overflow-safe 2-group Cinema Lab (G01 Video 13 + G02 Tools 14 = 27 tools, &lt;= 18 limit) grouping Shutter Angle v22, Big6 Home v2, 11-Stock Spectral 3D-MLUT v4, Motion &amp; Time Lab (menu-safe), Wave 28 14-Bit RAW NR Stacker (G02 #14), relocated Camera-Side BT Wireless Mic, Optical Cinema Textures, Live Film FX, Astro &amp; Macro Lab (menu-safe), AF Limiter A–B, Digital TC Slate + SD Benchmark, Rear LCD D65 Cal, EVF Auto:1/2 Debounce, Pre-Capture, and lock-free UXMB v1 toast bus.",
        "<strong>Zero-Lag 60fps Scopes v4.1 + Auto-ETTR:</strong> Persistent 3-IPC DMM (scope_dmm_yield) + Tier A 0.0 ms hardware IPSX MLUT False Color / EL Zone / IRE Spectrum / Astro Red + Tier B direct-to-RGBA4444 NEON Waveform/Parade + Zero-DMA Auto-ETTR.",
        "<strong>Silicon-Proven Wake-Heal &amp; Safety:</strong> Coherent CP-side SenSlave WR Wake-Heal (911 ms, 92/92 spans, dmm_success=1), Smart V30+ SD Unlock, and fail-closed Zero-NVRAM Pixel Shift guard."
      ]
    },
    cp: {
      isa: "ARMv7-R · Thumb-2",
      base: "cpapp-b.bin · Base 0x00108000",
      title: "CP — Cortex-R5 BIONZ XR Real-Time Coprocessor",
      summary:
        "Controls IMX710 SPI timing, 8-lane SLVS-EC ingest, dual-core CamLrc scaling (4336×2438), CamNrv 3DNR, MBL ISP stripes, PDAF/CDAF focus engines, and Sony's native TRINITY Pixel Shift & TimeshiftQueueController state machines.",
      bullets: [
        "<strong>Volatile BOOT RAM Registers:</strong> Shared cache-coherent control lines at 0x00115780 (Open Gate), 0x001157c0/d0 (De-Squeeze / Playback Aspect), 0x00115800 (XPAN), 0x00115840/80 (Spot AF / Pre-Capture), and 0x00117000 (Gate 2G FF 60p).",
        "<strong>Concrete ARMv7-R Silicon Oracle:</strong> Every sensor/scaler change executes unmodified Ver. 2.01 cpapp-b.bin routines against Silicon Invariants A–P and live mode transitions before touching hardware.",
        "<strong>Color, Reclaims &amp; Normal2Core:</strong> 14 Photo==Movie Film Roll color tables, Focus Map 45/45 fix, True Cine EI LCG/HCG split, TRINITY Pixel Shift, live TimeshiftQueueController Pre-Capture, 5-hook Spot XS/XL AF, and Normal2Core @ 0x004c79c1."
      ]
    },
    imola2: {
      isa: "MIPS32-LE + AArch64 Host",
      base: "av-cam.bin (0x401000000) · vcd_firmware_imola2.bin",
      title: "Imola2 — Video Codec DSP & Rate-Control Engine",
      summary:
        "Handles dual-core 10-bit 4:2:2 HEVC and H.264/AVC encoding up to a verified 994.33 MP/s ceiling, plus hardware MP4 decoding. All RAM edits respect VIPT cache coherence and strict stock-byte guards.",
      bullets: [
        "<strong>2CORE_ESRAM_SPEED &amp; Level 6.0:</strong> Wave 21.2 proved single-core CORE0 caps at 530.84 MP/s; upgrading Mode 1 (3840×2560 @ 59.94p) to dual-core ESRAM + HEVC L6.0 (0xB4) / AVC L6.0 (0x3C) keeps 11.43 MB LD headroom.",
        "<strong>Auto-Safe Format Isolation:</strong> Modifies only target 24p/25p descriptors for Open Gate while leaving 30p/50p/60p/120p, S&amp;Q, Time-Lapse, and Proxy descriptors stock 16:9.",
        "<strong>Native Playback &amp; --imola-master:</strong> avdec_og_c2_v2 adds 90-vsync grace for 4K/1080p 3:2 playback; opt-in imola_cinema_master_c2_v1 (--imola-master) sets flat 16×16 SM_NONE + HevcSaoMode=0 + DbfAlpha/Beta=-6 in av-cam.bin (0 CP touches, 100% Wake-Heal safe), alongside opt-in avcam_bt_audio_c2_v1 (--bt-mic) for CdLpcmPinSender Bluetooth audio bridging."
      ]
    },
    imx710: {
      isa: "33 MP BSI Exmor R CMOS",
      base: "7008×4672 Full-Frame · 72.0 MHz MCLK",
      title: "IMX710 — Full-Frame Optical Silicon & Timing Floors",
      summary:
        "Provides 14-bit stills readout (HMAX ≥ 1042), 12-bit full-height 7008×4672 Open Gate video (HMAX ≥ 488, 6.778 µs/row), and 11-bit high-speed 2×2 / 3×3 8-lane SLVS-EC modes (HMAX ≥ 356, 4.944 µs/row).",
      bullets: [
        "<strong>Dual Base ISO Architecture:</strong> Factory BK4 confirms LCG↔HCG Mconv switch at +2.0 EV (ISO 800 / ISO 3200 in S-Log3) with 0 dB PGA &amp; digital gain at both bases.",
        "<strong>Gate 2G v2 8-Lane Readout:</strong> MODE_SEL=0x08 (3504×2328) clears 59.94p in T_ro = 12.41 ms (+4.27 ms blanking margin), proven zero-drop across 2,250 frames (C4208.MP4).",
        "<strong>Honest Physical Floors &amp; Wave 27/28 Silicon Modes:</strong> FF 4K 3:2 Open Gate @ 29.97p (T_ro = 12.411 ms, +20.96 ms margin, 0 V-ROI), 12-bit unbinned 2.40:1 @ 29.97p (T_ro = 21.132 ms, +12.23 ms margin), and Wave 28 Winner A4 91.4%-FF 1080p 3:2 @ 119.88p/100p (--lab-og1080-120p, 3×3 V-ROI 2134×1422 → 1920×1280, T_ro = 7.855 ms, +0.487 ms margin at stock H=357.5, overturning the old full-height 8.515 ms NO-ROI ceiling)."
      ]
    }
  };

  const cpuTabs = Array.prototype.slice.call(document.querySelectorAll("[data-cpu-tab]"));
  const cpuNodes = Array.prototype.slice.call(document.querySelectorAll("[data-cpu-node]"));
  const cpuIsa = document.getElementById("cpu-isa");
  const cpuBase = document.getElementById("cpu-base");
  const cpuTitle = document.getElementById("cpu-title");
  const cpuSummary = document.getElementById("cpu-summary");
  const cpuBullets = document.getElementById("cpu-bullets");

  function selectCpu(key) {
    const data = CPU_DATA[key];
    if (!data) return;

    cpuTabs.forEach(function (tab) {
      tab.setAttribute("aria-selected", tab.getAttribute("data-cpu-tab") === key ? "true" : "false");
    });
    cpuNodes.forEach(function (node) {
      node.classList.toggle("is-selected", node.getAttribute("data-cpu-node") === key);
    });

    if (cpuIsa) cpuIsa.textContent = data.isa;
    if (cpuBase) cpuBase.textContent = data.base;
    if (cpuTitle) cpuTitle.textContent = data.title;
    if (cpuSummary) cpuSummary.textContent = data.summary;
    if (cpuBullets) {
      cpuBullets.innerHTML = data.bullets
        .map(function (item) {
          return "<li>" + item + "</li>";
        })
        .join("");
    }
  }

  cpuTabs.forEach(function (tab) {
    tab.addEventListener("click", function () {
      selectCpu(tab.getAttribute("data-cpu-tab"));
    });
  });

  cpuNodes.forEach(function (node) {
    node.addEventListener("click", function () {
      selectCpu(node.getAttribute("data-cpu-node"));
    });
    node.addEventListener("keydown", function (e) {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        selectCpu(node.getAttribute("data-cpu-node"));
      }
    });
  });

  /* ------------------------------------------------------------------
   * 10. Engineer Deep Dive — Envelope Table & Wave Phase Filters
   * ------------------------------------------------------------------ */
  const envBtns = Array.prototype.slice.call(document.querySelectorAll("button[data-env-filter]"));
  const envRows = Array.prototype.slice.call(document.querySelectorAll("#envelope-table tbody tr"));
  const envCount = document.getElementById("env-count");

  envBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const target = btn.getAttribute("data-env-filter");
      let shown = 0;
      envBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      envRows.forEach(function (row) {
        const match = target === "all" || row.getAttribute("data-env") === target;
        row.hidden = !match;
        if (match) shown += 1;
      });
      if (envCount) {
        envCount.textContent = shown + " of " + envRows.length + " modes";
      }
      revealVisibleNow();
    });
  });

  const phaseBtns = Array.prototype.slice.call(document.querySelectorAll("button[data-phase-filter]"));
  const waveCards = Array.prototype.slice.call(document.querySelectorAll("#wave-list .wave-card"));
  const waveCount = document.getElementById("wave-count");

  phaseBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const phase = btn.getAttribute("data-phase-filter");
      let shown = 0;
      phaseBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      waveCards.forEach(function (card) {
        const match = phase === "all" || card.getAttribute("data-phase") === phase;
        card.hidden = !match;
        if (match) shown += 1;
      });
      if (waveCount) {
        waveCount.textContent = shown + " of " + waveCards.length + " phases";
      }
      revealVisibleNow();
    });
  });
})();
