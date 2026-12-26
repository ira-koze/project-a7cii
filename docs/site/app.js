/* Project a7C II — Interactive Site Runtime (v40.0)
 * Clean-room vanilla ES6+ · Zero external dependencies · Reduced-motion safe
 */

(function () {
  "use strict";

  const root = document.documentElement;
  root.classList.add("js-ready");

  const prefersReduced =
    window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  const isFinePointer =
    window.matchMedia && window.matchMedia("(hover: hover) and (pointer: fine)").matches;

  /* ------------------------------------------------------------------
   * 0. Shared Design-Engineering Craft Primitives (Gliding Pill + Sheen)
   * ------------------------------------------------------------------ */
  const glideControllers = [];

  function attachGlidingIndicator(container, itemSelector, isActiveFn, mode) {
    if (!container) return { sync: function () {} };
    const kind = mode === "underline" ? "underline" : "pill";
    const indicator = document.createElement("span");
    indicator.className = kind === "underline" ? "glide-underline" : "glide-pill";
    indicator.setAttribute("aria-hidden", "true");
    container.classList.add("has-glide");
    container.insertBefore(indicator, container.firstChild);

    let initialized = false;
    function sync() {
      const items = Array.prototype.slice.call(container.querySelectorAll(itemSelector));
      const active = items.find(isActiveFn);
      if (!active || active.offsetWidth <= 0) {
        indicator.style.opacity = "0";
        return;
      }
      const x = active.offsetLeft;
      const y = active.offsetTop;
      const w = active.offsetWidth;
      const h = active.offsetHeight;
      if (kind === "underline") {
        const inset = Math.min(10, Math.round(w * 0.12));
        indicator.style.width = Math.max(12, w - inset * 2) + "px";
        indicator.style.transform = "translate3d(" + (x + inset) + "px, 0, 0)";
      } else {
        indicator.style.width = w + "px";
        indicator.style.height = h + "px";
        indicator.style.transform = "translate3d(" + x + "px, " + y + "px, 0)";
      }
      indicator.style.opacity = "";
      if (!initialized) {
        initialized = true;
        if (!prefersReduced) {
          window.requestAnimationFrame(function () {
            window.requestAnimationFrame(function () {
              container.classList.add("glide-ready");
            });
          });
        } else {
          container.classList.add("glide-ready");
        }
      }
    }

    if (typeof ResizeObserver !== "undefined") {
      const ro = new ResizeObserver(function () {
        sync();
      });
      ro.observe(container);
    }

    const ctrl = { sync: sync };
    glideControllers.push(ctrl);
    window.requestAnimationFrame(sync);
    return ctrl;
  }

  window.addEventListener(
    "resize",
    function () {
      glideControllers.forEach(function (c) {
        c.sync();
      });
    },
    { passive: true }
  );

  /* Fine-pointer top-edge architectural specular sheen (isolated to active card) */
  if (isFinePointer && !prefersReduced) {
    const sheenSel = ".onboard-card, .cap-card, .gallery-card, .compare-card, .install-strip__step, .hub-preset-pill, .safety-strip";
    let sheenRaf = 0;
    let sheenCard = null;
    let sheenClientX = 0;
    document.addEventListener(
      "pointermove",
      function (e) {
        if (e.pointerType && e.pointerType !== "mouse" && e.pointerType !== "pen") return;
        const card = e.target && typeof e.target.closest === "function" ? e.target.closest(sheenSel) : null;
        if (!card) return;
        sheenCard = card;
        sheenClientX = e.clientX;
        if (!sheenRaf) {
          sheenRaf = window.requestAnimationFrame(function () {
            sheenRaf = 0;
            if (!sheenCard) return;
            const rect = sheenCard.getBoundingClientRect();
            const relX = Math.max(0, Math.min(rect.width, sheenClientX - rect.left));
            sheenCard.style.setProperty("--sheen-x", relX.toFixed(1) + "px");
          });
        }
      },
      { passive: true }
    );
  }

  /* ------------------------------------------------------------------
   * 1. Global Filmmaker | Engineer View Switcher
   * ------------------------------------------------------------------ */
  const viewSwitchGroup = document.getElementById("view-switch-group");
  const viewGlide = attachGlidingIndicator(
    viewSwitchGroup,
    "[data-view-mode]",
    function (el) {
      return el.getAttribute("aria-pressed") === "true";
    },
    "pill"
  );
  const viewBtns = Array.prototype.slice.call(document.querySelectorAll("[data-view-mode]"));
  const switchBackBtn = document.getElementById("switch-back-filmmaker");
  const allDrawers = Array.prototype.slice.call(document.querySelectorAll("details.hood:not(.faq-item):not(.howto-item), details.deep-dive"));

  function applyViewMode(mode, shouldToggleDrawers) {
    const next = mode === "engineer" ? "engineer" : "filmmaker";
    root.setAttribute("data-view", next);

    viewBtns.forEach(function (btn) {
      btn.setAttribute("aria-pressed", btn.getAttribute("data-view-mode") === next ? "true" : "false");
    });
    viewGlide.sync();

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
   * 3. Scroll-Activated Header Hairline, Reading Progress & Calm Reveals
   * ------------------------------------------------------------------ */
  const progressBar = document.getElementById("read-progress-bar");
  const siteTopbar = document.getElementById("site-topbar");
  if (progressBar || siteTopbar) {
    let ticking = false;
    function updateScrollChrome() {
      const y = window.scrollY || 0;
      if (siteTopbar) {
        siteTopbar.classList.toggle("is-scrolled", y > 12);
      }
      if (progressBar) {
        const doc = document.documentElement;
        const maxScroll = Math.max(1, doc.scrollHeight - window.innerHeight);
        const ratio = Math.min(1, Math.max(0, y / maxScroll));
        progressBar.style.transform = "scaleX(" + ratio.toFixed(4) + ")";
      }
      ticking = false;
    }
    window.addEventListener(
      "scroll",
      function () {
        if (!ticking) {
          ticking = true;
          window.requestAnimationFrame(updateScrollChrome);
        }
      },
      { passive: true }
    );
    updateScrollChrome();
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
   * 4A. Interactive 3-Path Onboarding Chooser
   * ------------------------------------------------------------------ */
  const ONBOARD_PATHS = {
    flagship: {
      title: "Full Cinema Lab Flagship — Everything Ready, Nothing Forced On",
      body: "Loads Movie-only 6-Mode Open Gate, Uncropped 4K 50p/60p, Smart Proxy Auto-Gate, 42 core Cinema Lab tools across 3 clean groups plus Wave 40's auto-hiding Cinema Lab: Frontier (G04) group for all 14 Frontier opt-ins — upgraded with /dev/mmcaa MBR SD detection across all 12 SD modules, Open-Gate full-frame 0..480 zero-lag Live Film FX, Movie Clean Double-Swipe, Pixel Shift M-mode & sub-row arming, real E-Shutter + Dial Switch SFX, instant menu Snap Focus, restored Cinema Scopes curve icon, and 911 ms Wake-Heal in one USB-C session (with best-effort --putback recovery and first-class macOS Apple Silicon support).",
      steps: "In Studio Hub: Quick Install → Cinema Flagship (Default) → Click Apply (~55 s · 0 NAND writes)",
      hubTab: "quick",
      hubPreset: "flagship"
    },
    film_stills: {
      title: "Fuji-Style Film & Stills — Tactile SOOC Stills, Stock 16:9 Video",
      body: "Loads 12 Photo==Movie Film Rolls, Beat-Fuji Optical Black/White Mist (HDF) & Color Chrome, Custom Crop (65:24 XPAN, 2.35:1, 4:5, 9:16, 5:4, 7:6) + Leica M11 Automatic Upright RAW XMP sidecars (/dev/mmcaa MBR SD fix), 33 MP Double Exposure, 35mm grain, Real E-Shutter Capture Sounds + Dial Switch SFX, Silicon-Proven Pre-Capture, and In-Camera RAW NR/HDR/Pixel Shift Merge — paired with Studio Hub's Clean Photos/Videos SD Organizer and 12-preset SOOC Recipe Studio (8 classic + 4 Real-Tone Melanin).",
      steps: "In Studio Hub: Quick Install → Film & Stills (Quick Mode) → Click Apply (~22 s · 0 NAND writes)",
      hubTab: "quick",
      hubPreset: "film_stills"
    },
    custom_pick: {
      title: "Custom Pick — Toggle Only the Exact Features You Want (Zero Terminal)",
      body: "Want just Uncropped Full-Frame 4K 50p/60p + automatic Proxy safety + Wake-Heal, or just Scopes + Shutter Angle? Open Studio Hub's Custom Modules view and toggle only what you care about in 2 clicks — every other camera menu stays untouched.",
      steps: "In Studio Hub: Custom Modules tab → Keep only your desired toggles checked → Click Apply (0 NAND writes)",
      hubTab: "modules",
      hubPreset: null
    }
  };

  const onboardBtns = Array.prototype.slice.call(document.querySelectorAll("[data-onboard-path]"));
  const onboardDetailTitle = document.getElementById("onboard-detail-title");
  const onboardDetailBody = document.getElementById("onboard-detail-body");
  const onboardDetailSteps = document.getElementById("onboard-detail-steps");
  const onboardPreviewBtn = document.getElementById("onboard-preview-btn");
  let activeOnboardPath = "flagship";

  function selectOnboardPath(key) {
    const spec = ONBOARD_PATHS[key] || ONBOARD_PATHS.flagship;
    activeOnboardPath = ONBOARD_PATHS[key] ? key : "flagship";
    onboardBtns.forEach(function (btn) {
      btn.setAttribute("aria-pressed", btn.getAttribute("data-onboard-path") === activeOnboardPath ? "true" : "false");
    });
    if (onboardDetailTitle) onboardDetailTitle.textContent = spec.title;
    if (onboardDetailBody) onboardDetailBody.textContent = spec.body;
    if (onboardDetailSteps) onboardDetailSteps.textContent = spec.steps;
  }

  onboardBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      selectOnboardPath(btn.getAttribute("data-onboard-path"));
    });
  });

  if (onboardPreviewBtn) {
    onboardPreviewBtn.addEventListener("click", function () {
      const spec = ONBOARD_PATHS[activeOnboardPath] || ONBOARD_PATHS.flagship;
      if (typeof selectHubPrevTab === "function") {
        selectHubPrevTab(spec.hubTab, false);
      }
      if (spec.hubPreset) {
        const targetPresetBtn = document.querySelector('[data-hub-prev-preset="' + spec.hubPreset + '"]');
        if (targetPresetBtn) targetPresetBtn.click();
      }
      const hubSec = document.getElementById("studio-hub");
      if (hubSec && typeof hubSec.scrollIntoView === "function") {
        hubSec.scrollIntoView({ behavior: prefersReduced ? "auto" : "smooth", block: "start" });
      }
    });
  }

  /* ------------------------------------------------------------------
   * 4B. At a Glance — Accessible Category Tabs (Gliding Underline + Keys)
   * ------------------------------------------------------------------ */
  const glanceTablist = document.getElementById("glance-tablist");
  const glanceGlide = attachGlidingIndicator(
    glanceTablist,
    "[data-glance]",
    function (el) {
      return el.getAttribute("aria-selected") === "true";
    },
    "underline"
  );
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
    glanceGlide.sync();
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
   * 5. Capabilities Category + Verification Filter + Instant Live Search
   * ------------------------------------------------------------------ */
  const capCatGroup = document.getElementById("cap-cat-group");
  const capVerGroup = document.getElementById("cap-ver-group");
  const capCatGlide = attachGlidingIndicator(
    capCatGroup,
    "[data-cap-cat]",
    function (el) {
      return el.getAttribute("aria-pressed") === "true";
    },
    "pill"
  );
  const capVerGlide = attachGlidingIndicator(
    capVerGroup,
    "[data-cap-ver]",
    function (el) {
      return el.getAttribute("aria-pressed") === "true";
    },
    "pill"
  );
  const capBtns = Array.prototype.slice.call(document.querySelectorAll("[data-cap-cat]"));
  const capVerBtns = Array.prototype.slice.call(document.querySelectorAll("[data-cap-ver]"));
  const capCards = Array.prototype.slice.call(document.querySelectorAll("#cap-grid .cap-card"));
  const capCount = document.getElementById("cap-count");
  const capSearch = document.getElementById("cap-search");
  const capSearchClear = document.getElementById("cap-search-clear");
  const capEmpty = document.getElementById("cap-empty");
  const capResetBtn = document.getElementById("cap-reset-btn");

  let activeCapCat = "all";
  let activeCapVer = "all";
  let activeCapQuery = "";

  const capIndex = capCards.map(function (card) {
    return {
      el: card,
      cat: card.getAttribute("data-cat") || "",
      ver: card.getAttribute("data-ver") || "",
      haystack: (card.textContent || "").toLowerCase()
    };
  });

  function syncCapUrlState() {
    try {
      if (!window.history || typeof window.history.replaceState !== "function") return;
      const params = new URLSearchParams(window.location.search);
      if (activeCapCat && activeCapCat !== "all") params.set("cat", activeCapCat);
      else params.delete("cat");
      if (activeCapVer && activeCapVer !== "all") params.set("ver", activeCapVer);
      else params.delete("ver");
      const trimmed = activeCapQuery.trim();
      if (trimmed) params.set("q", trimmed);
      else params.delete("q");
      const qs = params.toString();
      const nextUrl = window.location.pathname + (qs ? "?" + qs : "") + (window.location.hash || "");
      window.history.replaceState(null, "", nextUrl);
    } catch (_) {
      /* History API unavailable */
    }
  }

  function applyCapabilityFilter(shouldSyncUrl) {
    const q = activeCapQuery.trim().toLowerCase();
    const terms = q ? q.split(/\s+/).filter(Boolean) : [];
    let shown = 0;

    capBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-cap-cat") === activeCapCat ? "true" : "false");
    });
    capVerBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-cap-ver") === activeCapVer ? "true" : "false");
    });

    capIndex.forEach(function (item) {
      const catOk = activeCapCat === "all" || item.cat === activeCapCat;
      const verOk = activeCapVer === "all" || item.ver === activeCapVer;
      const queryOk =
        terms.length === 0 ||
        terms.every(function (t) {
          return item.haystack.indexOf(t) !== -1;
        });
      const match = catOk && verOk && queryOk;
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
    if (shouldSyncUrl) {
      syncCapUrlState();
    }
    capCatGlide.sync();
    capVerGlide.sync();
    revealVisibleNow();
  }

  capBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeCapCat = btn.getAttribute("data-cap-cat") || "all";
      applyCapabilityFilter(true);
    });
  });

  capVerBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeCapVer = btn.getAttribute("data-cap-ver") || "all";
      applyCapabilityFilter(true);
    });
  });

  if (capSearch) {
    capSearch.addEventListener("input", function () {
      activeCapQuery = capSearch.value || "";
      applyCapabilityFilter(true);
    });
  }

  if (capSearchClear) {
    capSearchClear.addEventListener("click", function () {
      activeCapQuery = "";
      if (capSearch) {
        capSearch.value = "";
        capSearch.focus();
      }
      applyCapabilityFilter(true);
    });
  }

  if (capResetBtn) {
    capResetBtn.addEventListener("click", function () {
      activeCapCat = "all";
      activeCapVer = "all";
      activeCapQuery = "";
      if (capSearch) capSearch.value = "";
      applyCapabilityFilter(true);
    });
  }

  const capAllBtn = document.querySelector('[data-cap-cat="all"]');
  if (capAllBtn) {
    capAllBtn.textContent = "All (" + capCards.length + ")";
  }
  const capVerAllBtn = document.querySelector('[data-cap-ver="all"]');
  if (capVerAllBtn) {
    capVerAllBtn.textContent = "All (" + capCards.length + ")";
  }
  (function initCapDeepLink() {
    try {
      const params = new URLSearchParams(window.location.search);
      const qVer = params.get("ver");
      if (qVer === "camera_tested" || qVer === "emulator_verified" || qVer === "lab_rd") {
        activeCapVer = qVer;
      }
      const qCat = params.get("cat");
      if (qCat === "video" || qCat === "ergonomics" || qCat === "monitoring" || qCat === "stills") {
        activeCapCat = qCat;
      }
      const qSearch = params.get("q");
      if (qSearch && qSearch.trim()) {
        activeCapQuery = qSearch.trim();
        if (capSearch) capSearch.value = activeCapQuery;
      }
    } catch (_) {
      /* Ignore */
    }
  })();
  applyCapabilityFilter(false);

  const jumpBtns = Array.prototype.slice.call(document.querySelectorAll("[data-jump-cat]"));
  const capSection = document.getElementById("capabilities");
  jumpBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeCapCat = btn.getAttribute("data-jump-cat") || "all";
      activeCapVer = "all";
      activeCapQuery = "";
      if (capSearch) capSearch.value = "";
      applyCapabilityFilter(true);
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
      title: "Clean Night Skyline vs. Live 800T Halation",
      caption: "Drag the divider or use arrow keys across the exact same 640×480 night skyline to inspect real-time red-orange 800T halation and 35mm grain beneath Sony's HUD.",
      leftLabel: "Clean Night Skyline",
      rightLabel: "Live 800T Halation",
      beforeSrc: "assets/renders/live_halation_clean_hud.png",
      beforeAlt: "Pixel-matched 640x480 clean night skyline render with Sony HUD and zero halation or grain",
      afterSrc: "assets/renders/live_halation_800t_hud.png",
      afterAlt: "Pixel-matched 640x480 night skyline render displaying real-time red-orange 800T highlight halation and 35mm grain beneath Sony HUD overlays"
    },
    ghost: {
      title: "Live Frame vs. Continuity Ghost + Spot IRE",
      caption: "Drag across the exact same 640×480 night skyline to inspect the shifted Cyan Sobel continuity edge-contour, 25% onion-skin ghost, and live Spot IRE / EV meter cleanly inside Sony's HUD.",
      leftLabel: "Live Frame Only",
      rightLabel: "Ghost Edge-Diff + Spot IRE",
      beforeSrc: "assets/renders/live_halation_clean_hud.png",
      beforeAlt: "Pixel-matched 640x480 clean live night skyline frame with Sony HUD",
      afterSrc: "assets/renders/compare_ghost_spot_ire.png",
      afterAlt: "Pixel-matched 640x480 night skyline displaying shifted Cyan Sobel continuity edge-contours, subtle 25% onion-skin ghost, center spot reticle, and Spot IRE / EV pill inside Sony's HUD"
    },
    scopes: {
      title: "Live Waveform + Focus Rack vs. 15-Stop EL Zone",
      caption: "Drag across the exact same 640×480 night skyline to compare the real pixel-computed luma waveform and A↔B focus rack against 60 fps 15-stop S-Log3 EL Zone false color with zero HUD bleed.",
      leftLabel: "Waveform + Focus",
      rightLabel: "15-Stop EL Zone",
      beforeSrc: "assets/renders/compare_skyline_waveform.png",
      beforeAlt: "Pixel-matched 640x480 night skyline with live pixel-computed luma waveform trace and A to B focus rack scale inside Sony's HUD",
      afterSrc: "assets/renders/compare_skyline_elzone.png",
      afterAlt: "Pixel-matched 640x480 night skyline mapped through the 15-stop S-Log3 EL Zone false color LUT with bottom stop legend and pure black Sony HUD bars"
    },
    hud: {
      title: "Pure Stock View vs. Cinema HUD + REC Tally",
      caption: "Drag across the exact same 640×480 night skyline to compare pure stock (0 px mods) against the ARRI 3 px crimson REC tally border, dual 16:9 and 9:16 guides, Pro DoF focus tape, and Open Gate banner.",
      leftLabel: "Pure Stock (0 px Mods)",
      rightLabel: "Cinema HUD + REC Tally",
      beforeSrc: "assets/renders/live_halation_clean_hud.png",
      beforeAlt: "Pixel-matched 640x480 pure stock night skyline viewfinder with zero extra HUD overlays",
      afterSrc: "assets/renders/compare_cinema_hud_tally.png",
      afterAlt: "Pixel-matched 640x480 night skyline with ARRI 3 px crimson REC tally border, dual 16:9 and 9:16 guides, Pro DoF focus tape, and Full-Frame 4K 60p Open Gate confirmation pill inside Sony's HUD"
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
  const comparePctPill = document.getElementById("compare-pct-pill");
  const comparePairGroup = document.getElementById("compare-pair-group");
  const comparePairGlide = attachGlidingIndicator(
    comparePairGroup,
    "[data-compare-pair]",
    function (el) {
      return el.getAttribute("aria-pressed") === "true";
    },
    "pill"
  );
  const comparePairBtns = Array.prototype.slice.call(document.querySelectorAll("[data-compare-pair]"));

  const comparePreloadCache = Object.create(null);
  let compareSwapToken = 0;

  function preloadCompareAsset(src) {
    if (!src) return Promise.resolve();
    let entry = comparePreloadCache[src];
    if (!entry) {
      const img = new Image();
      img.decoding = "async";
      const ready = new Promise(function (resolve) {
        img.addEventListener("load", function () {
          if (typeof img.decode === "function") {
            img.decode().then(resolve, resolve);
          } else {
            resolve();
          }
        });
        img.addEventListener("error", resolve);
      });
      img.src = src;
      entry = { img: img, ready: ready };
      comparePreloadCache[src] = entry;
    }
    if (entry.img.complete && entry.img.naturalWidth > 0) {
      return Promise.resolve();
    }
    return entry.ready;
  }

  Object.keys(COMPARE_PAIRS).forEach(function (key) {
    preloadCompareAsset(COMPARE_PAIRS[key].beforeSrc);
    preloadCompareAsset(COMPARE_PAIRS[key].afterSrc);
  });

  function setComparePercent(pct) {
    const clamped = Math.max(0, Math.min(100, Number(pct) || 0));
    const rounded = Math.round(clamped);
    const posStr = clamped.toFixed(2) + "%";
    if (compareStage) {
      compareStage.style.setProperty("--pos", posStr);
    }
    if (compareBeforeWrap) {
      compareBeforeWrap.style.clipPath = "inset(0 calc(100% - " + posStr + ") 0 0)";
    }
    if (compareDivider) {
      compareDivider.style.left = posStr;
    }
    if (comparePctPill) {
      comparePctPill.textContent = rounded + "% / " + (100 - rounded) + "%";
    }
    if (compareRange) {
      if (String(compareRange.value) !== String(rounded)) {
        compareRange.value = String(rounded);
      }
      compareRange.setAttribute("aria-valuetext", rounded + "% left, " + (100 - rounded) + "% right");
    }
  }

  function setComparePair(key, activeBtn) {
    const pair = COMPARE_PAIRS[key];
    if (!pair) return;

    comparePairBtns.forEach(function (b) {
      const isMatch = activeBtn ? b === activeBtn : b.getAttribute("data-compare-pair") === key;
      b.setAttribute("aria-pressed", isMatch ? "true" : "false");
    });
    comparePairGlide.sync();

    if (compareTitle) compareTitle.textContent = pair.title;
    if (compareCaption) compareCaption.textContent = pair.caption;
    if (compareLeftLabel) compareLeftLabel.textContent = pair.leftLabel;
    if (compareRightLabel) compareRightLabel.textContent = pair.rightLabel;

    const token = ++compareSwapToken;
    function commitImages() {
      if (token !== compareSwapToken) return;
      if (compareBeforeImg) {
        if (compareBeforeImg.getAttribute("src") !== pair.beforeSrc) {
          compareBeforeImg.src = pair.beforeSrc;
        }
        compareBeforeImg.alt = pair.beforeAlt;
      }
      if (compareAfterImg) {
        if (compareAfterImg.getAttribute("src") !== pair.afterSrc) {
          compareAfterImg.src = pair.afterSrc;
        }
        compareAfterImg.alt = pair.afterAlt;
      }
      setComparePercent(50);
    }

    const bEntry = comparePreloadCache[pair.beforeSrc];
    const aEntry = comparePreloadCache[pair.afterSrc];
    const bothCached =
      bEntry &&
      bEntry.img.complete &&
      bEntry.img.naturalWidth > 0 &&
      aEntry &&
      aEntry.img.complete &&
      aEntry.img.naturalWidth > 0;

    if (bothCached) {
      commitImages();
    } else {
      Promise.all([preloadCompareAsset(pair.beforeSrc), preloadCompareAsset(pair.afterSrc)]).then(commitImages);
    }
  }

  if (compareRange) {
    compareRange.addEventListener("input", function () {
      setComparePercent(compareRange.value);
    });
    compareRange.addEventListener("keydown", function (e) {
      if (e.shiftKey && (e.key === "ArrowLeft" || e.key === "ArrowRight")) {
        e.preventDefault();
        const cur = Number(compareRange.value) || 50;
        setComparePercent(cur + (e.key === "ArrowRight" ? 10 : -10));
      }
    });
    setComparePercent(compareRange.value || 50);
  }

  if (compareStage) {
    let dragging = false;
    let activePointerId = null;
    function updateFromPointer(clientX) {
      const rect = compareStage.getBoundingClientRect();
      if (rect.width <= 0) return;
      const pct = ((clientX - rect.left) / rect.width) * 100;
      setComparePercent(pct);
    }
    compareStage.addEventListener("dragstart", function (e) {
      e.preventDefault();
    });
    compareStage.addEventListener("pointerdown", function (e) {
      if (e.pointerType === "mouse" && e.button !== 0) return;
      if (dragging && activePointerId !== null && activePointerId !== e.pointerId) return;
      dragging = true;
      activePointerId = e.pointerId;
      compareStage.classList.add("is-dragging");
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
      if (!dragging || activePointerId !== e.pointerId) return;
      updateFromPointer(e.clientX);
    });
    function endDrag(e) {
      if (!dragging) return;
      if (e && activePointerId !== null && e.pointerId !== activePointerId) return;
      dragging = false;
      const pid = activePointerId;
      activePointerId = null;
      compareStage.classList.remove("is-dragging");
      if (pid !== null && typeof compareStage.releasePointerCapture === "function") {
        try {
          compareStage.releasePointerCapture(pid);
        } catch (_) {
          /* Ignore */
        }
      }
    }
    compareStage.addEventListener("pointerup", endDrag);
    compareStage.addEventListener("pointercancel", endDrag);
  }

  comparePairBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      setComparePair(btn.getAttribute("data-compare-pair"), btn);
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
  const lightboxIndex = document.getElementById("lightbox-index");
  const lightboxCaption = document.getElementById("lightbox-caption");
  const lightboxClose = document.getElementById("lightbox-close");
  const lightboxPrev = document.getElementById("lightbox-prev");
  const lightboxNext = document.getElementById("lightbox-next");
  const lightboxTriggers = Array.prototype.slice.call(document.querySelectorAll("[data-lightbox-src]"));
  let lastFocusedTrigger = null;
  let activeLightboxIdx = 0;
  let lightboxCloseTimer = null;

  function renderLightboxItem(idx) {
    if (!lightboxTriggers.length) return;
    activeLightboxIdx = (idx + lightboxTriggers.length) % lightboxTriggers.length;
    const trigger = lightboxTriggers[activeLightboxIdx];
    const src = trigger.getAttribute("data-lightbox-src");
    const title = trigger.getAttribute("data-lightbox-title") || "Camera Screen Preview";
    const caption = trigger.getAttribute("data-lightbox-caption") || "";

    if (lightboxImg && src) {
      lightboxImg.src = src;
      lightboxImg.alt = title;
    }
    if (lightboxTitle) lightboxTitle.textContent = title;
    if (lightboxCaption) lightboxCaption.textContent = caption;
    if (lightboxIndex) {
      lightboxIndex.textContent = (activeLightboxIdx + 1) + " / " + lightboxTriggers.length;
    }
  }

  function closeLightbox() {
    if (!lightbox || lightbox.hidden) return;
    if (lightboxCloseTimer) {
      window.clearTimeout(lightboxCloseTimer);
      lightboxCloseTimer = null;
    }
    lightbox.setAttribute("data-open", "false");
    document.body.style.overflow = "";
    const finish = function () {
      lightbox.hidden = true;
      lightboxCloseTimer = null;
      if (lastFocusedTrigger && typeof lastFocusedTrigger.focus === "function") {
        lastFocusedTrigger.focus();
      }
    };
    if (prefersReduced) {
      finish();
    } else {
      lightboxCloseTimer = window.setTimeout(finish, 180);
    }
  }

  lightboxTriggers.forEach(function (trigger, idx) {
    trigger.addEventListener("click", function () {
      if (!lightbox) return;
      if (lightboxCloseTimer) {
        window.clearTimeout(lightboxCloseTimer);
        lightboxCloseTimer = null;
      }
      lastFocusedTrigger = trigger;
      renderLightboxItem(idx);

      lightbox.hidden = false;
      document.body.style.overflow = "hidden";
      if (prefersReduced) {
        lightbox.setAttribute("data-open", "true");
      } else {
        lightbox.setAttribute("data-open", "false");
        window.requestAnimationFrame(function () {
          lightbox.setAttribute("data-open", "true");
        });
      }
      if (lightboxClose) lightboxClose.focus();
    });
  });

  if (lightboxPrev) {
    lightboxPrev.addEventListener("click", function () {
      renderLightboxItem(activeLightboxIdx - 1);
    });
  }
  if (lightboxNext) {
    lightboxNext.addEventListener("click", function () {
      renderLightboxItem(activeLightboxIdx + 1);
    });
  }
  if (lightboxClose) {
    lightboxClose.addEventListener("click", closeLightbox);
  }
  if (lightbox) {
    lightbox.addEventListener("click", function (e) {
      if (e.target === lightbox) closeLightbox();
    });
  }
  document.addEventListener("keydown", function (e) {
    if (!lightbox || lightbox.hidden) return;
    if (e.key === "Escape") {
      closeLightbox();
    } else if (e.key === "ArrowLeft") {
      e.preventDefault();
      renderLightboxItem(activeLightboxIdx - 1);
    } else if (e.key === "ArrowRight") {
      e.preventDefault();
      renderLightboxItem(activeLightboxIdx + 1);
    }
  });

  /* ------------------------------------------------------------------
   * 6B. Flagship #studio-hub 5-View Live App Preview + Real-Time 3D LUT Canvas
   * ------------------------------------------------------------------ */
  const hubPrevTablist = document.getElementById("hub-prev-tablist");
  const hubPrevGlide = attachGlidingIndicator(
    hubPrevTablist,
    "[data-hub-tab]",
    function (el) {
      return el.getAttribute("aria-selected") === "true";
    },
    "underline"
  );
  const hubPrevTabs = Array.prototype.slice.call(document.querySelectorAll("#hub-prev-tablist [data-hub-tab]"));
  const hubPrevPanels = {
    quick: document.getElementById("hub-panel-quick"),
    modules: document.getElementById("hub-panel-modules"),
    lutlab: document.getElementById("hub-panel-lutlab"),
    postbridge: document.getElementById("hub-panel-postbridge"),
    doctor: document.getElementById("hub-panel-doctor")
  };

  let lutLabInitialized = false;

  function selectHubPrevTab(key, shouldFocus) {
    hubPrevTabs.forEach(function (tab) {
      const active = tab.getAttribute("data-hub-tab") === key;
      tab.setAttribute("aria-selected", active ? "true" : "false");
      tab.tabIndex = active ? 0 : -1;
      if (active && shouldFocus) tab.focus();
    });
    Object.keys(hubPrevPanels).forEach(function (k) {
      const panel = hubPrevPanels[k];
      if (panel) panel.hidden = k !== key;
    });
    hubPrevGlide.sync();
    if (key === "lutlab" && !lutLabInitialized) {
      initHubLutPreview();
    }
  }

  hubPrevTabs.forEach(function (tab, idx) {
    tab.tabIndex = idx === 0 ? 0 : -1;
    tab.addEventListener("click", function () {
      selectHubPrevTab(tab.getAttribute("data-hub-tab"), false);
    });
    tab.addEventListener("keydown", function (e) {
      let nextIdx = -1;
      if (e.key === "ArrowRight") nextIdx = (idx + 1) % hubPrevTabs.length;
      else if (e.key === "ArrowLeft") nextIdx = (idx - 1 + hubPrevTabs.length) % hubPrevTabs.length;
      else if (e.key === "Home") nextIdx = 0;
      else if (e.key === "End") nextIdx = hubPrevTabs.length - 1;
      if (nextIdx >= 0) {
        e.preventDefault();
        selectHubPrevTab(hubPrevTabs[nextIdx].getAttribute("data-hub-tab"), true);
      }
    });
  });

  // Preview View 1: Quick Install interactive presets, Setup strip, Wake-Heal, Auto-Restore & Language Unlock
  const HUB_PREV_PRESETS = {
    flagship: {
      steps: 67,
      eta: "~58 s",
      wakeDefault: true,
      wakeAllowed: true,
      wakeOnDesc: "Survives sleep and power switches in volatile RAM.",
      label: "NTSC 24p/60p · 67 steps · ~58 s"
    },
    film_stills: {
      steps: 26,
      eta: "~24 s",
      wakeDefault: false,
      wakeAllowed: false,
      wakeOnDesc: "Fast 26-step stills & color session · 0 flash writes · SD Session Snapshot + 4 s USB Auto-Restore ready.",
      label: "Film & Stills · 26 steps · ~24 s"
    },
    menus_only: {
      steps: 47,
      eta: "~43 s",
      wakeDefault: false,
      wakeAllowed: false,
      wakeOnDesc: "Cold-boot reset active (switch to Cinema Flagship or All-FPS for Wake-Heal).",
      label: "Stock 16:9 · 47 steps · ~43 s"
    },
    lab_silicon: {
      steps: 54,
      eta: "~49 s",
      wakeDefault: true,
      wakeAllowed: true,
      wakeOnDesc: "Universal Lab Wake-Heal preserves All-FPS Open Gate across sleep.",
      label: "All-FPS Open Gate · 54 steps · ~49 s"
    }
  };
  let hubPrevPresetKey = "flagship";
  let hubPrevSimTimer = null;
  let hubSetupTimer = null;

  const hubSetupSimBtn = document.getElementById("hub-setup-sim-btn");
  const hubSetupPill = document.getElementById("hub-setup-pill");

  if (hubSetupSimBtn) {
    hubSetupSimBtn.addEventListener("click", function () {
      if (hubSetupTimer) {
        window.clearTimeout(hubSetupTimer);
        hubSetupTimer = null;
      }
      if (prefersReduced) {
        if (hubSetupPill) hubSetupPill.textContent = "Verified · 373 pinned modules";
        return;
      }
      hubSetupSimBtn.disabled = true;
      if (hubSetupPill) hubSetupPill.textContent = "Verifying SHA-256…";
      hubSetupTimer = window.setTimeout(function () {
        if (hubSetupPill) hubSetupPill.textContent = "Compiling offline…";
        hubSetupTimer = window.setTimeout(function () {
          hubSetupSimBtn.disabled = false;
          if (hubSetupPill) hubSetupPill.textContent = "Verified · 373 pinned modules";
          hubSetupTimer = null;
        }, 480);
      }, 380);
    });
  }

  const hubPrevPresetBtns = Array.prototype.slice.call(document.querySelectorAll("[data-hub-prev-preset]"));
  const hubQuickMeta = document.getElementById("hub-quick-meta");
  const hubQuickWakeToggle = document.getElementById("hub-quick-wake-toggle");
  const hubQuickWakeDesc = document.getElementById("hub-quick-wake-desc");
  const hubQuickWatchToggle = document.getElementById("hub-quick-watch-toggle");
  const hubQuickWatchDesc = document.getElementById("hub-quick-watch-desc");
  const hubQuickLangToggle = document.getElementById("hub-quick-lang-toggle");
  const hubQuickLangDesc = document.getElementById("hub-quick-lang-desc");
  const hubPrevSelftestBtn = document.getElementById("hub-prev-selftest");
  const hubPrevApplyBtn = document.getElementById("hub-prev-apply");
  const hubPrevActDot = document.getElementById("hub-prev-activity-dot");
  const hubPrevActMsg = document.getElementById("hub-prev-activity-msg");
  const hubPrevActCount = document.getElementById("hub-prev-activity-count");

  function renderHubPrevWatch() {
    const watchOn = Boolean(hubQuickWatchToggle && hubQuickWatchToggle.checked);
    if (hubQuickWatchDesc) {
      hubQuickWatchDesc.textContent = watchOn
        ? "Reloads active profile over USB-C after battery swaps (pairs with SD Session Snapshot)."
        : "Watch paused — click Apply manually after battery swaps.";
    }
  }

  if (hubQuickWatchToggle) {
    hubQuickWatchToggle.addEventListener("change", renderHubPrevWatch);
  }
  renderHubPrevWatch();

  function renderHubPrevQuick() {
    const spec = HUB_PREV_PRESETS[hubPrevPresetKey] || HUB_PREV_PRESETS.flagship;
    const wakeOn = Boolean(hubQuickWakeToggle && hubQuickWakeToggle.checked && spec.wakeAllowed);
    const langOn = Boolean(hubQuickLangToggle && hubQuickLangToggle.checked);
    const baseSteps = spec.wakeAllowed ? (wakeOn ? spec.steps : spec.steps - 1) : spec.steps;
    const steps = baseSteps + (langOn ? 1 : 0);
    if (hubQuickMeta) {
      hubQuickMeta.textContent =
        spec.label.replace(/\b\d+\s+steps/, steps + " steps") +
        (langOn ? " · Force English" : "");
    }
    if (hubQuickWakeDesc) {
      hubQuickWakeDesc.textContent = wakeOn
        ? spec.wakeOnDesc
        : spec.wakeAllowed
          ? "Cold-boot reset active: battery pull returns factory Ver. 2.01."
          : spec.wakeOnDesc;
    }
    if (hubQuickLangDesc) {
      hubQuickLangDesc.textContent = langOn
        ? "Active: --force-english unlocks all 34 languages & sets UI to English in RAM."
        : "Unlock all 34 built-in languages & switch camera menus to English.";
    }
    if (hubPrevActCount && !hubPrevSimTimer) {
      hubPrevActCount.textContent = "0 / " + steps;
    }
  }

  hubPrevPresetBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const key = btn.getAttribute("data-hub-prev-preset");
      const spec = HUB_PREV_PRESETS[key];
      if (!spec) return;
      hubPrevPresetKey = key;
      hubPrevPresetBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      if (hubQuickWakeToggle) {
        hubQuickWakeToggle.checked = spec.wakeDefault;
        hubQuickWakeToggle.disabled = !spec.wakeAllowed;
      }
      renderHubPrevQuick();
    });
  });

  if (hubQuickWakeToggle) {
    hubQuickWakeToggle.addEventListener("change", renderHubPrevQuick);
  }
  if (hubQuickLangToggle) {
    hubQuickLangToggle.addEventListener("change", renderHubPrevQuick);
  }

  function runHubPrevSim(kind) {
    const spec = HUB_PREV_PRESETS[hubPrevPresetKey] || HUB_PREV_PRESETS.flagship;
    const wakeOn = Boolean(hubQuickWakeToggle && hubQuickWakeToggle.checked && spec.wakeAllowed);
    const langOn = Boolean(hubQuickLangToggle && hubQuickLangToggle.checked);
    const total = (spec.wakeAllowed ? (wakeOn ? spec.steps : spec.steps - 1) : spec.steps) + (langOn ? 1 : 0);
    if (hubPrevSimTimer) {
      window.clearInterval(hubPrevSimTimer);
      hubPrevSimTimer = null;
    }
    const doneMsg =
      kind === "selftest"
        ? "Offline selftest passed · " + total + "/" + total + " checks · 0 USB traffic"
        : "Simulated USB session complete · " + total + " RAM steps · 0 NAND writes";

    if (prefersReduced) {
      if (hubPrevActDot) hubPrevActDot.className = "hub-activity-dot is-pass";
      if (hubPrevActMsg) hubPrevActMsg.textContent = doneMsg;
      if (hubPrevActCount) hubPrevActCount.textContent = total + " / " + total;
      return;
    }

    let step = 0;
    if (hubPrevActDot) hubPrevActDot.className = "hub-activity-dot is-running";
    if (hubPrevActMsg) {
      hubPrevActMsg.textContent =
        kind === "selftest" ? "Running offline integrity checks (0 USB)…" : "Loading volatile RAM modules over USB-C…";
    }
    hubPrevSimTimer = window.setInterval(function () {
      step = Math.min(total, step + Math.max(4, Math.ceil(total / 8)));
      if (hubPrevActCount) hubPrevActCount.textContent = step + " / " + total;
      if (step >= total) {
        window.clearInterval(hubPrevSimTimer);
        hubPrevSimTimer = null;
        if (hubPrevActDot) hubPrevActDot.className = "hub-activity-dot is-pass";
        if (hubPrevActMsg) hubPrevActMsg.textContent = doneMsg;
      }
    }, 110);
  }

  if (hubPrevSelftestBtn) {
    hubPrevSelftestBtn.addEventListener("click", function () {
      runHubPrevSim("selftest");
    });
  }
  if (hubPrevApplyBtn) {
    hubPrevApplyBtn.addEventListener("click", function () {
      runHubPrevSim("apply");
    });
  }
  renderHubPrevQuick();

  // Preview View 2: Custom Modules category filter & live step counter
  const hubModCatBtns = Array.prototype.slice.call(document.querySelectorAll("[data-hub-mod-cat]"));
  const hubModCards = Array.prototype.slice.call(document.querySelectorAll("#hub-prev-mod-grid [data-hub-mod-item]"));
  const hubModInputs = Array.prototype.slice.call(document.querySelectorAll("#hub-prev-mod-grid [data-hub-mod-step]"));
  const hubPrevStepCount = document.getElementById("hub-prev-step-count");

  function updateHubPrevSteps() {
    let steps = 59;
    hubModInputs.forEach(function (inp) {
      if (inp.checked) steps += Number(inp.getAttribute("data-hub-mod-step")) || 1;
    });
    if (hubPrevStepCount) {
      hubPrevStepCount.textContent = steps + " volatile RAM steps · 0 NAND";
    }
  }

  hubModCatBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const cat = btn.getAttribute("data-hub-mod-cat") || "all";
      hubModCatBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      hubModCards.forEach(function (card) {
        const itemCat = card.getAttribute("data-hub-mod-item");
        card.hidden = cat !== "all" && itemCat !== cat;
      });
    });
  });

  hubModInputs.forEach(function (inp) {
    inp.addEventListener("change", updateHubPrevSteps);
  });
  updateHubPrevSteps();

  // Preview View 3: Real-Time HTML5 Canvas 17^3 3D LUT + Director's Monitor (Waveform + De-Squeeze + Onion-Skin/Edge-Diff)
  const lutCanvas = document.getElementById("hub-lut-canvas");
  const lutScopeCanvas = document.getElementById("hub-lut-scope-canvas");
  const lutStage = document.getElementById("hub-lut-stage");
  const lutRange = document.getElementById("hub-lut-range");
  const lutDivider = document.getElementById("hub-lut-divider");
  const lutLeftBadge = document.getElementById("hub-lut-left-badge");
  const lutRightBadge = document.getElementById("hub-lut-right-badge");
  const lutActiveTag = document.getElementById("hub-lut-active-tag");
  const lutSpotPill = document.getElementById("hub-lut-spot-pill");
  const lutModePill = document.getElementById("hub-lut-mode-pill");
  const lutDescEl = document.getElementById("hub-lut-desc");
  const lutSlotSel = document.getElementById("hub-lut-slot");
  const lutPushBtn = document.getElementById("hub-lut-push-btn");
  const lutPushStatus = document.getElementById("hub-lut-push-status");
  const lutLookBtns = Array.prototype.slice.call(document.querySelectorAll("[data-hub-lut]"));
  const lutDesqueezeBtns = Array.prototype.slice.call(document.querySelectorAll("[data-hub-desqueeze]"));
  const lutGhostBtns = Array.prototype.slice.call(document.querySelectorAll("[data-hub-ghost]"));
  const hubForgeContrast = document.getElementById("hub-forge-contrast");
  const hubForgeContrastVal = document.getElementById("hub-forge-contrast-val");
  const hubForgeWarmth = document.getElementById("hub-forge-warmth");
  const hubForgeWarmthVal = document.getElementById("hub-forge-warmth-val");
  const hubForgeDensity = document.getElementById("hub-forge-density");
  const hubForgeDensityVal = document.getElementById("hub-forge-density-val");
  const hubForgeReset = document.getElementById("hub-forge-reset");

  const HUB_LUT_LOOKS = {
    kodak2383: {
      label: "Kodak 2383 Neutral",
      desc: "Balanced D60 subtractive CMY print curve with clean neutral shadow density and warm highlight roll-off."
    },
    slog3_709: {
      label: "S-Log3 → Rec.709 CST",
      desc: "Exact S-Gamut3.Cine / S-Log3 to ITU-R BT.709 colorimetric transform with smooth highlight knee."
    },
    filmic: {
      label: "Open Filmic Roll-Off",
      desc: "AgX/OpenDRT-inspired perceptual highlight desaturation keeping skin-tone hue locked into +5 EV."
    },
    cinestill800t: {
      label: "CineStill 800T",
      desc: "Tungsten 3200K night-shoulder print curve with deep steel-blue shadows and glowing warm speculars."
    },
    wratten25a: {
      label: "Wratten #25A Red B&W",
      desc: "Wave 32 optical tricolor red-filter monochrome print curve — dramatic dark skies, luminous skin tones, and strict R=G=B neutrality."
    }
  };

  let activeLutKey = "kodak2383";
  let activeLutWipe = 50;
  let activeDesqueeze = "1.0";
  let activeGhostMode = "off";
  const hubForgeState = {
    contrast: 1.0,
    warmth: 0,
    printDensity: 0
  };
  let lutSourceFloat = null;
  let lutSourceImg = null;
  const lutGradedCache = {};

  function forgeScurveCh(c, k, piv) {
    if (c <= 0) return 0;
    if (c >= 1) return 1;
    if (Math.abs(k - 1.0) <= 1e-6) return c;
    if (c <= piv) return piv * Math.pow(c / piv, k);
    return 1.0 - (1.0 - piv) * Math.pow((1.0 - c) / (1.0 - piv), k);
  }

  function applyHubForgeGrade(rgb) {
    const kCon = hubForgeState.contrast;
    const w = hubForgeState.warmth / 50.0;
    const pd = hubForgeState.printDensity / 100.0;
    if (Math.abs(kCon - 1.0) <= 1e-5 && Math.abs(w) <= 1e-5 && pd <= 1e-5) {
      return rgb;
    }
    const r1 = clamp01(rgb[0] * (1.0 + 0.14 * w));
    const g1 = clamp01(rgb[1] * (1.0 + 0.015 * w));
    const b1 = clamp01(rgb[2] * (1.0 - 0.15 * w));
    let r2 = forgeScurveCh(r1, kCon, 0.435);
    let g2 = forgeScurveCh(g1, kCon, 0.435);
    let b2 = forgeScurveCh(b1, kCon, 0.435);
    if (pd > 1e-5) {
      const chroma = Math.max(r2, g2, b2) - Math.min(r2, g2, b2);
      if (chroma > 1e-6) {
        const dSc = Math.max(0.55, 1.0 - 0.28 * pd * chroma);
        r2 *= dSc;
        g2 *= dSc;
        b2 *= dSc;
      }
      const kPr = 1.0 + 0.26 * pd;
      r2 = forgeScurveCh(r2, kPr, 0.44);
      g2 = forgeScurveCh(g2, kPr, 0.44);
      b2 = forgeScurveCh(b2, kPr, 0.44);
      const yp = 0.2126 * r2 + 0.7152 * g2 + 0.0722 * b2;
      const sh = Math.max(0, 1.0 - 2.4 * yp) * yp;
      const hi = Math.max(0, (yp - 0.50) * 2.0) * (1.0 - yp);
      r2 = clamp01(r2 - 0.045 * pd * sh + 0.038 * pd * hi);
      g2 = clamp01(g2 + 0.010 * pd * sh + 0.012 * pd * hi);
      b2 = clamp01(b2 + 0.058 * pd * sh - 0.045 * pd * hi);
    }
    return [r2, g2, b2];
  }

  function hubForgeCacheKey(lookKey) {
    return (
      lookKey +
      "|c=" +
      hubForgeState.contrast.toFixed(2) +
      "|w=" +
      Math.round(hubForgeState.warmth) +
      "|d=" +
      Math.round(hubForgeState.printDensity)
    );
  }

  function clamp01(v) {
    return v < 0 ? 0 : v > 1 ? 1 : v;
  }

  function slog3ToLin(x) {
    const c = x * 1023.0;
    if (c >= 171.2102946929) {
      return Math.max(0.0, Math.pow(10.0, (c - 420.0) / 261.5) * 0.19 - 0.01);
    }
    return Math.max(0.0, ((c - 95.0) * 0.01125) / (171.2102946929 - 95.0));
  }

  function linToSlog3(lin) {
    if (lin >= 0.01125) {
      return clamp01((420.0 + Math.log10((lin + 0.01) / 0.19) * 261.5) / 1023.0);
    }
    return clamp01(((lin * (171.2102946929 - 95.0)) / 0.01125 + 95.0) / 1023.0);
  }

  function bt709Oetf(v) {
    const c = clamp01(v);
    if (c < 0.018) return 4.5 * c;
    return clamp01(1.099 * Math.pow(c, 0.45) - 0.099);
  }

  function sg3cTo709(r, g, b) {
    const r7 = 1.6269474 * r - 0.5401385 * g - 0.0868089 * b;
    const g7 = -0.1785155 * r + 1.4179409 * g - 0.2394254 * b;
    const b7 = -0.0444361 * r - 0.1959200 * g + 1.2403561 * b;
    const mn = Math.min(r7, g7, b7);
    if (mn >= 0) return [r7, g7, b7];
    const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
    if (y <= 1e-6) return [0, 0, 0];
    const t = y / (y - mn);
    return [Math.max(0, y + (r7 - y) * t), Math.max(0, y + (g7 - y) * t), Math.max(0, y + (b7 - y) * t)];
  }

  function evalCinemaLutPoint(lookKey, sx, sy, sz) {
    const rl = slog3ToLin(sx);
    const gl = slog3ToLin(sy);
    const bl = slog3ToLin(sz);
    const rgb7 = sg3cTo709(rl, gl, bl);
    const r7 = rgb7[0];
    const g7 = rgb7[1];
    const b7 = rgb7[2];

    if (lookKey === "slog3_709") {
      const knee = 0.78;
      const span = 1.0 - knee;
      const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
      let ro = r7;
      let go = g7;
      let bo = b7;
      if (y > knee || Math.max(r7, g7, b7) > 1.0) {
        const u = Math.max(0, (y - knee) / span);
        const yTm = y > knee ? knee + span * Math.tanh(u) : y;
        const sc = y > 1e-6 ? yTm / y : 0;
        const rs = r7 * sc;
        const gs = g7 * sc;
        const bs = b7 * sc;
        let ds = y > knee ? clamp01(Math.tanh(u * 0.72)) : 0;
        const mOut = Math.max(rs, gs, bs);
        if (mOut > 1.0 && mOut > yTm + 1e-6) ds = Math.max(ds, clamp01((mOut - 1.0) / (mOut - yTm)));
        ro = rs * (1 - ds) + yTm * ds;
        go = gs * (1 - ds) + yTm * ds;
        bo = bs * (1 - ds) + yTm * ds;
      }
      return [bt709Oetf(ro), bt709Oetf(go), bt709Oetf(bo)];
    }

    if (lookKey === "wratten25a") {
      const lw = Math.max(0, 0.72 * r7 + 0.25 * g7 + 0.03 * b7);
      const wSh = 0.18 * Math.pow(Math.max(1e-5, lw) / 0.18, 1.24) * 1.10;
      const wTm = wSh / Math.pow(1.0 + Math.pow(wSh * 1.06, 1.48), 1.0 / 1.48);
      const yv = bt709Oetf(wTm);
      return [yv, yv, yv];
    }

    if (lookKey === "filmic") {
      const y = 0.212639 * r7 + 0.715169 * g7 + 0.072192 * b7;
      if (y <= 1e-6) return [0, 0, 0];
      const ySh = 0.18 * Math.pow(y / 0.18, 1.12) * 1.08;
      const yTm = ySh / Math.pow(1.0 + Math.pow(ySh * 1.05, 1.44), 1.0 / 1.44);
      const sc = yTm / y;
      const rs = r7 * sc;
      const gs = g7 * sc;
      const bs = b7 * sc;
      let ds = 0;
      if (y > 0.32) {
        const stops = Math.log2(y / 0.32);
        ds = 1.0 - 1.0 / (1.0 + 0.32 * stops * stops);
      }
      const mOut = Math.max(rs, gs, bs);
      if (mOut > 1.0 && mOut > yTm + 1e-6) ds = Math.max(ds, clamp01((mOut - 1.0) / (mOut - yTm)));
      const om = 1.0 - ds;
      const ro = rs * om + yTm * ds;
      const go = gs * om + yTm * ds;
      const bo = bs * om + yTm * ds;
      return [bt709Oetf(ro), bt709Oetf(go), bt709Oetf(bo)];
    }

    // Subtractive CMY Beer-Lambert print stocks (Kodak 2383 Neutral & CineStill 800T)
    const is800t = lookKey === "cinestill800t";
    const expScale = is800t ? 1.14 : 1.04;
    const er = Math.max(1e-5, expScale * (1.05 * r7 - 0.032 * g7 - 0.018 * b7));
    const eg = Math.max(1e-5, expScale * (-0.018 * r7 + 1.042 * g7 - 0.024 * b7));
    const eb = Math.max(1e-5, expScale * (-0.024 * r7 - 0.036 * g7 + 1.06 * b7));
    const dMin = is800t ? 0.036 : 0.028;
    const dMax = is800t ? 2.48 : 2.68;
    const gamma = is800t ? 0.60 : 0.63;
    const pivot = is800t ? -2.14 : -2.18;

    const c = dMin + (dMax - dMin) / (1.0 + Math.pow(2.0, gamma * (Math.log2(er / 0.18) - pivot)));
    const m = dMin + (dMax - dMin) / (1.0 + Math.pow(2.0, gamma * (Math.log2(eg / 0.18) - pivot)));
    const yD = dMin + (dMax - dMin) / (1.0 + Math.pow(2.0, gamma * (Math.log2(eb / 0.18) - pivot)));

    const tR = Math.pow(10.0, -(0.91 * c + 0.05 * m + 0.04 * yD));
    const tG = Math.pow(10.0, -(0.04 * c + 0.90 * m + 0.06 * yD));
    const tB = Math.pow(10.0, -(0.02 * c + 0.05 * m + 0.93 * yD));

    let or_ = bt709Oetf(tR * (is800t ? 0.98 : 1.03));
    let og = bt709Oetf(tG * (is800t ? 1.00 : 1.01));
    let ob = bt709Oetf(tB * (is800t ? 1.08 : 0.98));

    const yd = 0.2126 * or_ + 0.7152 * og + 0.0722 * ob;
    const sh = Math.max(0, 1.0 - 2.3 * yd) * yd;
    const hi = Math.max(0, (yd - 0.42) / 0.58) * (1.0 - yd);
    if (is800t) {
      or_ = clamp01(or_ - 0.12 * sh + 0.18 * hi);
      og = clamp01(og + 0.01 * sh + 0.04 * hi);
      ob = clamp01(ob + 0.19 * sh - 0.14 * hi);
    } else {
      or_ = clamp01(or_ - 0.025 * sh + 0.06 * hi);
      og = clamp01(og + 0.008 * sh + 0.02 * hi);
      ob = clamp01(ob + 0.035 * sh - 0.055 * hi);
    }
    return [or_, og, ob];
  }

  function buildLut17(lookKey) {
    const N = 17;
    const table = new Float32Array(N * N * N * 3);
    let idx = 0;
    for (let b = 0; b < N; b++) {
      const bz = b / (N - 1);
      for (let g = 0; g < N; g++) {
        const gy = g / (N - 1);
        for (let r = 0; r < N; r++) {
          const rx = r / (N - 1);
          const out = applyHubForgeGrade(evalCinemaLutPoint(lookKey, rx, gy, bz));
          table[idx++] = out[0];
          table[idx++] = out[1];
          table[idx++] = out[2];
        }
      }
    }
    return table;
  }

  function buildProceduralSlog3Frame(w, h) {
    const slogBuf = new Float32Array(w * h * 3);
    const img = new ImageData(w, h);
    const data = img.data;

    // 8 calibrated MacBeth reference patches (linear-ish sRGB converted to scene-referred)
    const SWATCHES = [
      [0.18, 0.09, 0.06],
      [0.48, 0.28, 0.20],
      [0.12, 0.20, 0.36],
      [0.10, 0.17, 0.06],
      [0.14, 0.42, 0.36],
      [0.64, 0.22, 0.04],
      [0.44, 0.06, 0.06],
      [0.72, 0.54, 0.04]
    ];

    function toSg3c(r7, g7, b7) {
      return [
        Math.max(0, 0.6456795 * r7 + 0.2591145 * g7 + 0.0952060 * b7),
        Math.max(0, 0.0875300 * r7 + 0.7596996 * g7 + 0.1527704 * b7),
        Math.max(0, 0.0369574 * r7 + 0.1292809 * g7 + 0.8337617 * b7)
      ];
    }

    for (let y = 0; y < h; y++) {
      const ny = y / h;
      for (let x = 0; x < w; x++) {
        const nx = x / w;
        let r = 0;
        let g = 0;
        let b = 0;

        // Dusk sky + golden-hour horizon + dark coastal water reflection
        if (ny < 0.62) {
          const t = ny / 0.62;
          r = 0.04 + 0.42 * Math.pow(t, 2.2);
          g = 0.07 + 0.24 * Math.pow(t, 1.9);
          b = 0.18 + 0.12 * (1 - t) + 0.06 * Math.pow(t, 2.5);
        } else {
          const t = (ny - 0.62) / 0.38;
          const wave = 0.92 + 0.08 * Math.sin(nx * 44 + t * 28);
          r = (0.16 * (1 - t) + 0.025) * wave;
          g = (0.12 * (1 - t) + 0.045) * wave;
          b = (0.15 * (1 - t) + 0.075) * wave;
        }

        // Distant mountain ridge silhouette
        const ridge = 0.56 - 0.055 * Math.sin(nx * 6.5 + 0.6) - 0.028 * Math.cos(nx * 14.2);
        if (ny >= ridge && ny < 0.63) {
          r *= 0.28;
          g *= 0.34;
          b *= 0.46;
        }

        // Warm tungsten +4.2 EV practical orb (tests highlight roll-off & halation response)
        const dxSun = (nx - 0.27) * (w / h);
        const dySun = ny - 0.31;
        const dSun = Math.sqrt(dxSun * dxSun + dySun * dySun);
        const sunCore = Math.exp(-(dSun * dSun) / 0.0022);
        const sunHalo = Math.exp(-(dSun * dSun) / 0.048);
        r += 3.8 * sunCore + 0.55 * sunHalo;
        g += 2.3 * sunCore + 0.26 * sunHalo;
        b += 0.95 * sunCore + 0.07 * sunHalo;

        // Cool cyan-teal architectural neon bounce on right
        const dxC = (nx - 0.78) * (w / h);
        const dyC = ny - 0.40;
        const dC = Math.sqrt(dxC * dxC + dyC * dyC);
        const cGlow = Math.exp(-(dC * dC) / 0.036);
        r += 0.04 * cGlow;
        g += 0.42 * cGlow;
        b += 0.78 * cGlow;

        // 3D-shaded calibrated skin-tone portrait sphere (center)
        const dxS = (nx - 0.52) * (w / h);
        const dyS = ny - 0.48;
        const r2 = dxS * dxS + dyS * dyS;
        const rad = 0.165;
        if (r2 < rad * rad) {
          const nz = Math.sqrt(rad * rad - r2) / rad;
          const sx = dxS / rad;
          const sy = dyS / rad;
          const key = Math.max(0, -0.62 * sx - 0.38 * sy + 0.68 * nz);
          const rim = Math.pow(1 - nz, 2.6) * Math.max(0, 0.78 * sx + 0.15 * sy + 0.35 * nz);
          const spec = Math.pow(Math.max(0, -0.35 * sx - 0.25 * sy + 0.90 * nz), 18);
          r = 0.04 + 0.56 * key + 0.06 * rim + 0.55 * spec;
          g = 0.03 + 0.34 * key + 0.26 * rim + 0.45 * spec;
          b = 0.025 + 0.24 * key + 0.48 * rim + 0.35 * spec;
        }

        // Bottom calibration strip: 8 color patches + 12-step exposure wedge
        if (ny > 0.80 && ny < 0.91 && nx > 0.04 && nx < 0.54) {
          const swIdx = Math.min(7, Math.floor(((nx - 0.04) / 0.50) * 8));
          r = SWATCHES[swIdx][0];
          g = SWATCHES[swIdx][1];
          b = SWATCHES[swIdx][2];
        } else if (ny > 0.80 && ny < 0.91 && nx > 0.56 && nx < 0.96) {
          const step = Math.min(11, Math.floor(((nx - 0.56) / 0.40) * 12));
          const gray = 0.015 * Math.pow(2.0, (step / 11) * 7.2);
          r = gray;
          g = gray;
          b = gray;
        }

        const sg = toSg3c(r, g, b);
        const sr = linToSlog3(sg[0]);
        const sgv = linToSlog3(sg[1]);
        const sb = linToSlog3(sg[2]);

        const p3 = (y * w + x) * 3;
        slogBuf[p3] = sr;
        slogBuf[p3 + 1] = sgv;
        slogBuf[p3 + 2] = sb;

        const p4 = (y * w + x) * 4;
        data[p4] = Math.round(sr * 255);
        data[p4 + 1] = Math.round(sgv * 255);
        data[p4 + 2] = Math.round(sb * 255);
        data[p4 + 3] = 255;
      }
    }
    return { slogBuf: slogBuf, img: img };
  }

  function renderGradedImage(lookKey, w, h) {
    const cacheKey = hubForgeCacheKey(lookKey);
    if (lutGradedCache[cacheKey]) return lutGradedCache[cacheKey];
    const lut = buildLut17(lookKey);
    const N = 17;
    const maxI = N - 1;
    const outImg = new ImageData(w, h);
    const out = outImg.data;
    const src = lutSourceFloat;

    for (let i = 0, p4 = 0; i < src.length; i += 3, p4 += 4) {
      const rf = src[i] * maxI;
      const gf = src[i + 1] * maxI;
      const bf = src[i + 2] * maxI;

      const r0 = rf | 0;
      const g0 = gf | 0;
      const b0 = bf | 0;
      const r1 = r0 < maxI ? r0 + 1 : maxI;
      const g1 = g0 < maxI ? g0 + 1 : maxI;
      const b1 = b0 < maxI ? b0 + 1 : maxI;

      const dr = rf - r0;
      const dg = gf - g0;
      const db = bf - b0;

      const i000 = ((b0 * N + g0) * N + r0) * 3;
      const i100 = ((b0 * N + g0) * N + r1) * 3;
      const i010 = ((b0 * N + g1) * N + r0) * 3;
      const i110 = ((b0 * N + g1) * N + r1) * 3;
      const i001 = ((b1 * N + g0) * N + r0) * 3;
      const i101 = ((b1 * N + g0) * N + r1) * 3;
      const i011 = ((b1 * N + g1) * N + r0) * 3;
      const i111 = ((b1 * N + g1) * N + r1) * 3;

      for (let c = 0; c < 3; c++) {
        const c00 = lut[i000 + c] * (1 - dr) + lut[i100 + c] * dr;
        const c10 = lut[i010 + c] * (1 - dr) + lut[i110 + c] * dr;
        const c01 = lut[i001 + c] * (1 - dr) + lut[i101 + c] * dr;
        const c11 = lut[i011 + c] * (1 - dr) + lut[i111 + c] * dr;
        const c0 = c00 * (1 - dg) + c10 * dg;
        const c1 = c01 * (1 - dg) + c11 * dg;
        out[p4 + c] = Math.round(clamp01(c0 * (1 - db) + c1 * db) * 255);
      }
      out[p4 + 3] = 255;
    }

    const keys = Object.keys(lutGradedCache);
    if (keys.length > 12) delete lutGradedCache[keys[0]];
    lutGradedCache[cacheKey] = outImg;
    return outImg;
  }

  function renderMiniWaveformScope(frameImg) {
    if (!lutScopeCanvas || !frameImg) return;
    const sctx = lutScopeCanvas.getContext("2d");
    if (!sctx) return;
    const sw = lutScopeCanvas.width;
    const sh = lutScopeCanvas.height;
    const fw = frameImg.width;
    const fh = frameImg.height;
    const px = frameImg.data;

    sctx.fillStyle = "#06070a";
    sctx.fillRect(0, 0, sw, sh);

    // Draw horizontal IRE reference lines (0, 41 Middle Grey, 70 Skin, 100 Clip)
    const graticules = [
      { ire: 100, color: "rgba(251, 113, 133, 0.30)" },
      { ire: 70, color: "rgba(255, 255, 255, 0.12)" },
      { ire: 41, color: "rgba(217, 138, 60, 0.34)" },
      { ire: 0, color: "rgba(255, 255, 255, 0.14)" }
    ];
    graticules.forEach(function (g) {
      const gy = Math.round(sh - 5 - (g.ire / 100) * (sh - 10)) + 0.5;
      sctx.strokeStyle = g.color;
      sctx.lineWidth = 1;
      sctx.beginPath();
      sctx.moveTo(0, gy);
      sctx.lineTo(sw, gy);
      sctx.stroke();
    });

    // Accumulate real per-column luma histogram from the composited monitor frame
    const outScope = sctx.getImageData(0, 0, sw, sh);
    const sd = outScope.data;
    const xStep = fw / sw;
    for (let sx = 0; sx < sw; sx++) {
      const fx = Math.min(fw - 1, Math.floor(sx * xStep));
      for (let fy = 0; fy < fh; fy += 2) {
        const p4 = (fy * fw + fx) * 4;
        const luma = (0.2126 * px[p4] + 0.7152 * px[p4 + 1] + 0.0722 * px[p4 + 2]) / 255.0;
        const sy = Math.max(0, Math.min(sh - 1, Math.round(sh - 5 - luma * (sh - 10))));
        const sp = (sy * sw + sx) * 4;
        sd[sp] = Math.min(255, sd[sp] + 10);
        sd[sp + 1] = Math.min(255, sd[sp + 1] + 38);
        sd[sp + 2] = Math.min(255, sd[sp + 2] + 24);
        sd[sp + 3] = 255;
      }
    }
    sctx.putImageData(outScope, 0, 0);

    // Subtle IRE labels on left margin
    sctx.fillStyle = "rgba(220, 226, 236, 0.65)";
    sctx.font = "600 9px ui-monospace, SFMono-Regular, Menlo, monospace";
    sctx.fillText("100", 5, 11);
    sctx.fillStyle = "rgba(240, 174, 110, 0.85)";
    sctx.fillText("41", 5, Math.round(sh - 5 - 0.41 * (sh - 10)) - 2);
    sctx.fillStyle = "rgba(220, 226, 236, 0.55)";
    sctx.fillText("0", 5, sh - 6);

    // Compute live center 16x16 Spot IRE & S-Log3 Stop delta (vs 41% middle grey)
    if (lutSpotPill) {
      const cx0 = Math.max(0, (fw >> 1) - 8);
      const cy0 = Math.max(0, (fh >> 1) - 8);
      let lumaSum = 0;
      let count = 0;
      for (let y = cy0; y < cy0 + 16 && y < fh; y++) {
        for (let x = cx0; x < cx0 + 16 && x < fw; x++) {
          const p4 = (y * fw + x) * 4;
          lumaSum += (0.2126 * px[p4] + 0.7152 * px[p4 + 1] + 0.0722 * px[p4 + 2]) / 255.0;
          count += 1;
        }
      }
      const ire = Math.round((lumaSum / Math.max(1, count)) * 100);
      const stops = Math.max(-4.0, Math.min(5.0, (ire - 41) / 11.5));
      const sign = stops > 0.05 ? "+" : "";
      lutSpotPill.textContent = "SPOT " + ire + " IRE · " + sign + stops.toFixed(1) + " ST";
    }
  }

  function updateMonitorLabels() {
    const spec = HUB_LUT_LOOKS[activeLutKey] || HUB_LUT_LOOKS.kodak2383;
    const dsqText = activeDesqueeze === "1.0" ? "1.0× Spherical" : activeDesqueeze + "× Anamorphic";
    const ghostLabel =
      activeGhostMode === "onion"
        ? "Onion-Skin 40%"
        : activeGhostMode === "edgediff"
          ? "Edge Diff |Live − Ref|"
          : "LUT Wipe";

    if (lutStage) {
      lutStage.setAttribute("data-desqueeze", activeDesqueeze);
    }
    if (lutLeftBadge) {
      lutLeftBadge.textContent = activeGhostMode === "off" ? "S-Log3 Source" : "Live Graded";
    }
    if (lutRightBadge) {
      lutRightBadge.textContent =
        activeGhostMode === "off" ? spec.label + " · " + activeDesqueeze + "×" : ghostLabel + " · " + activeDesqueeze + "×";
    }
    if (lutActiveTag) {
      lutActiveTag.textContent = spec.label + " · 17³ LUT";
    }
    if (lutModePill) {
      lutModePill.textContent = dsqText + " · " + ghostLabel;
    }
  }

  function compositeLutCanvas() {
    if (!lutCanvas || !lutSourceImg) return;
    const ctx = lutCanvas.getContext("2d");
    if (!ctx) return;
    const w = lutCanvas.width;
    const h = lutCanvas.height;
    const graded = renderGradedImage(activeLutKey, w, h);
    const splitX = Math.round((activeLutWipe / 100) * w);

    const comp = new ImageData(w, h);
    const cd = comp.data;
    const gd = graded.data;
    const sd = lutSourceImg.data;
    const shiftX = 9;
    const shiftY = -5;

    for (let y = 0; y < h; y++) {
      const ry = Math.max(0, Math.min(h - 1, y + shiftY));
      for (let x = 0; x < w; x++) {
        const p4 = (y * w + x) * 4;
        if (x < splitX) {
          if (activeGhostMode === "off") {
            cd[p4] = sd[p4];
            cd[p4 + 1] = sd[p4 + 1];
            cd[p4 + 2] = sd[p4 + 2];
          } else {
            cd[p4] = gd[p4];
            cd[p4 + 1] = gd[p4 + 1];
            cd[p4 + 2] = gd[p4 + 2];
          }
          cd[p4 + 3] = 255;
        } else if (activeGhostMode === "onion") {
          const rx = Math.max(0, Math.min(w - 1, x + shiftX));
          const rp4 = (ry * w + rx) * 4;
          cd[p4] = Math.round(gd[p4] * 0.6 + gd[rp4] * 0.4);
          cd[p4 + 1] = Math.round(gd[p4 + 1] * 0.6 + gd[rp4 + 1] * 0.4);
          cd[p4 + 2] = Math.round(gd[p4 + 2] * 0.6 + gd[rp4 + 2] * 0.4);
          cd[p4 + 3] = 255;
        } else if (activeGhostMode === "edgediff") {
          const rx = Math.max(0, Math.min(w - 1, x + shiftX));
          const rp4 = (ry * w + rx) * 4;
          const dr = Math.abs(gd[p4] - gd[rp4]);
          const dg = Math.abs(gd[p4 + 1] - gd[rp4 + 1]);
          const db = Math.abs(gd[p4 + 2] - gd[rp4 + 2]);
          const diff = Math.min(255, Math.round((dr + dg + db) * 1.15));
          cd[p4] = diff > 14 ? Math.min(255, Math.round(diff * 1.08)) : 0;
          cd[p4 + 1] = diff > 14 ? Math.min(255, Math.round(diff * 0.72)) : 0;
          cd[p4 + 2] = diff > 28 ? Math.min(255, Math.round(diff * 0.92)) : 0;
          cd[p4 + 3] = 255;
        } else {
          cd[p4] = gd[p4];
          cd[p4 + 1] = gd[p4 + 1];
          cd[p4 + 2] = gd[p4 + 2];
          cd[p4 + 3] = 255;
        }
      }
    }

    ctx.putImageData(comp, 0, 0);

    // Draw subtle center 16x16 Spot IRE reticle on canvas
    const cx = Math.floor(w / 2);
    const cy = Math.floor(h / 2);
    ctx.strokeStyle = "rgba(255, 255, 255, 0.78)";
    ctx.lineWidth = 1;
    ctx.strokeRect(cx - 8.5, cy - 8.5, 17, 17);

    updateMonitorLabels();
    renderMiniWaveformScope(comp);
  }

  function setHubLutWipe(pct) {
    activeLutWipe = Math.max(0, Math.min(100, Number(pct) || 0));
    if (lutDivider) lutDivider.style.left = activeLutWipe.toFixed(2) + "%";
    if (lutRange && String(lutRange.value) !== String(Math.round(activeLutWipe))) {
      lutRange.value = String(Math.round(activeLutWipe));
    }
    compositeLutCanvas();
  }

  function initHubLutPreview() {
    if (!lutCanvas || lutLabInitialized) return;
    lutLabInitialized = true;
    const built = buildProceduralSlog3Frame(lutCanvas.width, lutCanvas.height);
    lutSourceFloat = built.slogBuf;
    lutSourceImg = built.img;
    setHubLutWipe(lutRange ? lutRange.value : 50);
  }

  lutLookBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const key = btn.getAttribute("data-hub-lut");
      const spec = HUB_LUT_LOOKS[key];
      if (!spec) return;
      activeLutKey = key;
      lutLookBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      if (lutDescEl) lutDescEl.textContent = spec.desc;
      if (!lutLabInitialized) initHubLutPreview();
      else compositeLutCanvas();
    });
  });

  lutDesqueezeBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeDesqueeze = btn.getAttribute("data-hub-desqueeze") || "1.0";
      lutDesqueezeBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      if (!lutLabInitialized) initHubLutPreview();
      else updateMonitorLabels();
    });
  });

  lutGhostBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      activeGhostMode = btn.getAttribute("data-hub-ghost") || "off";
      lutGhostBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      if (!lutLabInitialized) initHubLutPreview();
      else compositeLutCanvas();
    });
  });

  if (lutRange) {
    lutRange.addEventListener("input", function () {
      if (!lutLabInitialized) initHubLutPreview();
      setHubLutWipe(lutRange.value);
    });
  }

  // Wave 31: Live Cinema Look Forge slider bindings (updates canvas + Luma Waveform + Spot IRE instantaneously)
  function syncHubForgeSliders() {
    if (hubForgeContrastVal) hubForgeContrastVal.textContent = hubForgeState.contrast.toFixed(2) + "×";
    if (hubForgeWarmthVal) {
      const wv = Math.round(hubForgeState.warmth);
      hubForgeWarmthVal.textContent = (wv > 0 ? "+" : "") + wv;
    }
    if (hubForgeDensityVal) hubForgeDensityVal.textContent = Math.round(hubForgeState.printDensity) + "%";
  }

  function onHubForgeInput() {
    if (hubForgeContrast) hubForgeState.contrast = Number(hubForgeContrast.value) || 1.0;
    if (hubForgeWarmth) hubForgeState.warmth = Number(hubForgeWarmth.value) || 0;
    if (hubForgeDensity) hubForgeState.printDensity = Number(hubForgeDensity.value) || 0;
    syncHubForgeSliders();
    if (!lutLabInitialized) initHubLutPreview();
    else compositeLutCanvas();
  }

  [hubForgeContrast, hubForgeWarmth, hubForgeDensity].forEach(function (inp) {
    if (inp) inp.addEventListener("input", onHubForgeInput);
  });

  if (hubForgeReset) {
    hubForgeReset.addEventListener("click", function () {
      hubForgeState.contrast = 1.0;
      hubForgeState.warmth = 0;
      hubForgeState.printDensity = 0;
      if (hubForgeContrast) hubForgeContrast.value = "1.00";
      if (hubForgeWarmth) hubForgeWarmth.value = "0";
      if (hubForgeDensity) hubForgeDensity.value = "0";
      syncHubForgeSliders();
      if (!lutLabInitialized) initHubLutPreview();
      else compositeLutCanvas();
    });
  }
  syncHubForgeSliders();

  if (lutStage) {
    let lutDragging = false;
    function updateLutFromPointer(clientX) {
      const rect = lutStage.getBoundingClientRect();
      if (rect.width <= 0) return;
      if (!lutLabInitialized) initHubLutPreview();
      setHubLutWipe(((clientX - rect.left) / rect.width) * 100);
    }
    lutStage.addEventListener("pointerdown", function (e) {
      if (e.target === lutRange) return;
      lutDragging = true;
      if (typeof lutStage.setPointerCapture === "function") {
        try {
          lutStage.setPointerCapture(e.pointerId);
        } catch (_) {
          /* Ignore */
        }
      }
      updateLutFromPointer(e.clientX);
    });
    lutStage.addEventListener("pointermove", function (e) {
      if (lutDragging) updateLutFromPointer(e.clientX);
    });
    lutStage.addEventListener("pointerup", function () {
      lutDragging = false;
    });
    lutStage.addEventListener("pointercancel", function () {
      lutDragging = false;
    });
  }

  if (lutPushBtn) {
    lutPushBtn.addEventListener("click", function () {
      const spec = HUB_LUT_LOOKS[activeLutKey] || HUB_LUT_LOOKS.kodak2383;
      const slot = lutSlotSel ? lutSlotSel.value : "01";
      if (lutPushStatus) {
        lutPushStatus.textContent =
          "Ready for Camera RAM Slot " + slot + " (" + spec.label + ") · 48,128 B hardware table · 0 NAND writes";
      }
    });
  }

  // Preview View 4: Post Bridge export format snippets
  const HUB_PB_SNIPPETS = {
    csv:
      'File Name,Reel Name,Scene,Take,Start TC,FPS,Resolution,PAR,Lens,Sensor Temp\n"C0014.MP4","A001","12","03","01:14:22:08","23.976","3840x2560","1.50x","FE 35mm F1.8","39 C"',
    ale:
      "Heading\nFIELD_DELIM\tTABS\nFPS\t23.976\nColumn\nName\tTape\tStart\tScene\tTake\tPixelAspect\nData\nC0014.MP4\tA001\t01:14:22:08\t12\t03\t1.50",
    edl:
      "TITLE: A7CII_SHOOT_SLATE_SYNC\nFCM: NON-DROP FRAME\n001  A001     V     C        01:14:22:08 01:14:22:09 01:00:00:00 01:00:00:01\n* FROM CLIP NAME: C0014.MP4 | SLATE CLAP SYNC (1 kHz)",
    fcpxml:
      '<?xml version="1.0" encoding="UTF-8"?>\n<fcpxml version="1.10">\n  <resources><format id="r1" width="5760" height="2400" frameDuration="1001/30000s" pixelAspectRatio="1.50"/></resources>\n  <library><event name="Project_a7CII_Reel_Event"><project name="Project_a7CII_Reel"><sequence format="r1"><spine>\n    <asset-clip ref="r2" name="C0014"><marker value="Scene 12 Take 03 | Lens: FE 35mm F1.8 | LUT: Kodak_2383_Neutral"/></asset-clip>\n  </spine></sequence></project></event></library>\n</fcpxml>',
    gyroflow:
      '{"clip":"C0014.MP4","mode":"4K 3:2 Open Gate","sensor":"IMX710","non_real_time_meta_gyro":true,"recommended_par":1.50,"status":"READY"}',
    cdng:
      "PASS  /DCIM/104CDNG/C0016/ (24 frames) · DNG 1.4.0.0 · 14-bit Linear RGGB · Sorted IFD\nPASS  TimeCodes incrementing 01:26:41:02 -> 01:26:42:01 · FrameRate 24000/1001 · Reel A001_C0016",
    vfx:
      "# Blender 4.x / Nuke .chan VFX Rig · IMX710 35.9x23.9mm 3:2 Open Gate · PAR 1.50x\n# Frame  tx  ty  tz  rx(pitch)  ry(yaw)  rz(roll)  vfov_deg\n1  0.0000  0.0000  0.0000  -1.4000  0.0000  0.3000  37.7568",
    organizer:
      "READ-ONLY SOURCE SD VERIFIED · 0 bytes written to SD card (AVINDEX / MEDIAPRO.XML intact)\n" +
      "  DCIM/100MSDCF/*.JPG      -> Photos/JPEG/        (SHA-256 verified)\n" +
      "  DCIM/100MSDCF/*.ARW      -> Photos/RAW/         (SHA-256 verified)\n" +
      "  DCIM/105UHDR/*.JPG       -> Photos/UltraHDR/    (ISO 21496-1 Gain Map)\n" +
      "  PRIVATE/M4ROOT/CLIP/*    -> Videos/             (.MP4 + M01.XML paired)\n" +
      "  PRIVATE/M4ROOT/SUB/*     -> Videos/Proxies/     (kept clutter-free)"
  };

  const hubPbBtns = Array.prototype.slice.call(document.querySelectorAll("[data-hub-pb-fmt]"));
  const hubPbPreview = document.getElementById("hub-pb-preview");
  const hubPbCdngBtn = document.getElementById("hub-pb-cdng-btn");
  const hubPbCdngStatus = document.getElementById("hub-pb-cdng-status");

  function setHubPbFmt(fmt) {
    const snippet = HUB_PB_SNIPPETS[fmt] || HUB_PB_SNIPPETS.csv;
    if (hubPbPreview) hubPbPreview.textContent = snippet;
    hubPbBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-hub-pb-fmt") === fmt ? "true" : "false");
    });
  }

  hubPbBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      setHubPbFmt(btn.getAttribute("data-hub-pb-fmt"));
    });
  });
  setHubPbFmt("csv");

  if (hubPbCdngBtn) {
    hubPbCdngBtn.addEventListener("click", function () {
      setHubPbFmt("cdng");
      if (hubPbCdngStatus) {
        hubPbCdngStatus.textContent =
          "Verified /DCIM/104CDNG/C0016/ (24 frames, 14-bit Linear RGGB, incrementing SMPTE TC) · DaVinci Resolve sequence + .EDL/.CSV ready · 0 SD writes.";
      }
      hubPbCdngBtn.textContent = "CinemaDNG 1.4 Verified ✓";
      window.setTimeout(function () {
        hubPbCdngBtn.textContent = "Package & Verify CinemaDNG 1.4";
      }, 2400);
    });
  }

  // Preview View 5: Doctor Sample Scan trigger
  const hubDocScanBtn = document.getElementById("hub-doc-scan-btn");
  if (hubDocScanBtn) {
    hubDocScanBtn.addEventListener("click", function () {
      hubDocScanBtn.textContent = "13 Signatures · 0 Faults ✓";
      window.setTimeout(function () {
        hubDocScanBtn.textContent = "Run Sample Scan";
      }, 2200);
    });
  }

  /* ------------------------------------------------------------------
   * 6C. OS-Aware Direct Download Strip Auto-Detection
   * ------------------------------------------------------------------ */
  function detectVisitorOs() {
    const plat =
      (navigator.userAgentData && navigator.userAgentData.platform) ||
      navigator.platform ||
      navigator.userAgent ||
      "";
    const s = String(plat).toLowerCase();
    if (s.indexOf("win") !== -1) return "windows";
    if (s.indexOf("mac") !== -1 || s.indexOf("darwin") !== -1) return "macos";
    if (s.indexOf("linux") !== -1 || s.indexOf("x11") !== -1) return "linux";
    return null;
  }

  const detectedOs = detectVisitorOs();
  const dlCards = Array.prototype.slice.call(document.querySelectorAll("#hub-downloads [data-dl-os]"));
  const hubOsDetected = document.getElementById("hub-os-detected");
  const OS_LABELS = {
    windows: "Detected: Windows x64",
    macos: "Detected: macOS Apple Silicon",
    linux: "Detected: Linux x64"
  };

  if (detectedOs) {
    dlCards.forEach(function (card) {
      const match = card.getAttribute("data-dl-os") === detectedOs;
      card.classList.toggle("is-recommended", match);
      const badge = card.querySelector("[data-dl-badge]");
      if (badge && match) badge.textContent = "Detected for your OS";
    });
    if (hubOsDetected && OS_LABELS[detectedOs]) {
      hubOsDetected.textContent = OS_LABELS[detectedOs];
    }
  }

  /* ------------------------------------------------------------------
   * 7. Studio Hub Interactive Configurator + Silicon Lab Modes & Live CLI
   * ------------------------------------------------------------------ */
  const hubState = {
    os: detectedOs === "windows" ? "powershell" : "bash",
    preset: "flagship",
    region: "ntsc",
    labMode: "none",
    action: "selftest"
  };

  const LAB_MODES = {
    none: {
      flag: null,
      label: "None / Flagship FF 60p",
      regionLock: null,
      note: "Flagship mode active — selecting Unified All-FPS Open Gate or any Silicon Lab Mode automatically switches to Menus-Only and aligns region & Universal Lab Wake-Heal notes."
    },
    allfps: {
      flag: "--lab-allfps",
      label: "Unified All-FPS Open Gate",
      regionLock: null,
      note: "Auto-configured --mode menus-only --lab-allfps · 24p/25p 12-bit + 30p 11-bit + 50p/60p 11-bit 4K 3:2 + 100p/120p 1080p 3:2 in one live session · Universal Lab Wake-Heal supported (0 NAND)."
    },
    og6k30p_scope: {
      flag: "--lab-6k30p-scope",
      label: "6K (5760×2400) 12-Bit 2.40:1 @ 30p",
      regionLock: "ntsc",
      note: "Auto-configured --mode menus-only --lab-6k30p-scope (NTSC 29.97p) · Unbinned 12-bit 6K CinemaScope (+12.23 ms margin, 414.30 MP/s) · Set Proxy = Off · Universal Lab Wake-Heal supported (0 NAND)."
    },
    og30p_4k: {
      flag: "--lab-og30p-4k",
      label: "4K 3:2 30p OG",
      regionLock: "ntsc",
      note: "Auto-configured --mode menus-only (NTSC) · 4K 3:2 29.97p Open Gate (+20.96 ms margin) · Universal Lab Wake-Heal supported (0 NAND)."
    },
    scope30p_12b: {
      flag: "--lab-scope30p-12b",
      label: "12-Bit 2.40:1 30p",
      regionLock: "ntsc",
      note: "Auto-configured --mode menus-only (NTSC) · Unbinned 12-bit 4K 2.40:1 at 29.97p (+12.23 ms margin) · Universal Lab Wake-Heal supported (0 NAND)."
    },
    sq240p: {
      flag: "--lab-sq240p",
      label: "239.76p 10× / 200p 8× V-ROI S&Q",
      regionLock: null,
      note: "Auto-configured --mode menus-only --lab-sq240p · NTSC 1280×544 @ 239.76p (10×) / PAL 1280×720 @ 200p (8×) at 0 overclock + S&Q 10-bit 4:2:2 · Set Proxy Recording = Off · Universal Lab Wake-Heal supported."
    },
    og1080_120p: {
      flag: "--lab-og1080-120p",
      label: "95.5%-FF 1080p 3:2 120p v2",
      regionLock: null,
      note: "Auto-configured --mode menus-only · Wave 32 Dual-Geometry 95.54%-FF NTSC / 100.00%-FF PAL 1080p 3:2 at 119.88p/100p (0 overclock) · Set Proxy Recording = Off · Universal Lab Wake-Heal supported."
    },
    og1080_hfr: {
      flag: "--lab-og1080-hfr",
      label: "1080p 3:2 HFR",
      regionLock: null,
      note: "Auto-configured --mode menus-only · 1080p 3:2 at 50p / 59.94p / 100p PAL · Set Proxy Recording = Off · Universal Lab Wake-Heal supported."
    },
    gate3_pal50: {
      flag: "--lab-gate3-pal50",
      label: "Gate 3 PAL 50p",
      regionLock: "pal",
      note: "Auto-configured --mode menus-only --pal · 12-bit unbinned PAL 50p 2.40:1 · Set Proxy Recording = Off · Universal Lab Wake-Heal supported."
    },
    raw_video: {
      flag: "--lab-raw-video",
      label: "24p Internal RAW (.MLV)",
      regionLock: null,
      note: "Opt-In Path A (--lab-raw-video) · Safe 1-frame Silicon Probe + 2.3K 3:2 Open Gate / 2.3K 16:9 / 3.5K NEON LJ92 lossless .MLV v2.0 strictly to removable SD (0 NAND) → convert to CinemaDNG 1.4 with tools/mlv_to_cinemadng.py."
    },
    og58k_50p: {
      flag: "--lab-58k-50p",
      label: "Wave 35 · 5760×2400 12-Bit PAL 50p / FF 3.5K HD",
      regionLock: "pal",
      note: "Auto-configured --mode menus-only --pal --lab-58k-50p · Exact IMX710 5760×2400 12-bit unbinned PAL 50p (T_ro = 18.942 ms < 20.0 ms, +1.058 ms / +156L, 0E/0W Oracle) + Full-Frame 3.5K oversampled 1080p 50/59.94p (10-bit 4:2:2) · Universal Lab Wake-Heal supported (0 NAND)."
    }
  };

  const osBtns = Array.prototype.slice.call(document.querySelectorAll("[data-os]"));
  const presetBtns = Array.prototype.slice.call(document.querySelectorAll("[data-preset]"));
  const regionBtns = Array.prototype.slice.call(document.querySelectorAll("[data-region]"));
  const labModeBtns = Array.prototype.slice.call(document.querySelectorAll("[data-lab-mode]"));
  const actionBtns = Array.prototype.slice.call(document.querySelectorAll("[data-action]"));

  const optWakeHeal = document.getElementById("opt-wake-heal");
  const optForceEnglish = document.getElementById("opt-force-english");
  const optUnlockLang = document.getElementById("opt-unlock-lang");
  const optHwCtrl = document.getElementById("opt-hw-ctrl");
  const optVerticalNtsc = document.getElementById("opt-vertical-ntsc");
  const optGhostOverlay = document.getElementById("opt-ghost-overlay");
  const optProAudio = document.getElementById("opt-pro-audio");
  const optCinemaVitals = document.getElementById("opt-cinema-vitals");
  const optCineFiz = document.getElementById("opt-cine-fiz");
  const optSessionSnap = document.getElementById("opt-session-snap");
  const optProxyAutogate = document.getElementById("opt-proxy-autogate");
  const optFf60p = document.getElementById("opt-ff60p");
  const optRawStack = document.getElementById("opt-raw-stack");
  const optScopes = document.getElementById("opt-scopes");
  const optW24Tools = document.getElementById("opt-w24-tools");
  const optW24Reclaim = document.getElementById("opt-w24-reclaim");
  const optMlut = document.getElementById("opt-mlut");
  const optDsq = document.getElementById("opt-dsq");
  const optStills = document.getElementById("opt-stills");
  const optW25 = document.getElementById("opt-w25");
  const optTuneGrain = document.getElementById("opt-tune-grain");
  const optBtMic = document.getElementById("opt-bt-mic");
  const optBtA2dp = document.getElementById("opt-bt-a2dp");
  const optBtEarbudMic = document.getElementById("opt-bt-earbud-mic");
  const optFieldTriggers = document.getElementById("opt-field-triggers");
  const optVintageLens = document.getElementById("opt-vintage-lens");
  const optWifiGallery = document.getElementById("opt-wifi-gallery");
  const optAppleLivePhoto = document.getElementById("opt-apple-live-photo");
  const optFaceAfBurst = document.getElementById("opt-face-af-burst");
  const optMelaninLab = document.getElementById("opt-melanin-lab");
  const optAfPro = document.getElementById("opt-af-pro");
  const optArcadeOptin = document.getElementById("opt-arcade-optin");
  const optUsbMic = document.getElementById("opt-usb-mic");
  const optQrLabs = document.getElementById("opt-qr-labs");
  const optSrtMonitor = document.getElementById("opt-srt-monitor");
  const optAnamorphicIbis = document.getElementById("opt-anamorphic-ibis");
  const wakeHealNote = document.getElementById("wake-heal-note");
  const labModeNote = document.getElementById("lab-mode-note");

  const hubSummaryTitle = document.getElementById("hub-summary-title");
  const hubSummaryMeta = document.getElementById("hub-summary-meta");
  const cmdMeta = document.getElementById("cmd-meta");
  const cmdOutput = document.getElementById("cmd-output");
  const cmdCopyBtn = document.getElementById("cmd-copy-btn");
  const cmdCopyStatus = document.getElementById("cmd-copy-status");
  const setupCopyBtn = document.getElementById("setup-copy-btn");
  const setupCmdBlock = document.getElementById("setup-cmd-block");
  const hubPyCopyBtn = document.getElementById("hub-py-copy-btn");
  const hubPyFallback = document.getElementById("hub-py-fallback");
  const hubPbCopyBtn = document.getElementById("hub-pb-copy-btn");
  const siteCopyToast = document.getElementById("site-copy-toast");

  const allToggles = [
    optWakeHeal,
    optForceEnglish,
    optUnlockLang,
    optHwCtrl,
    optVerticalNtsc,
    optGhostOverlay,
    optProAudio,
    optCinemaVitals,
    optCineFiz,
    optSessionSnap,
    optProxyAutogate,
    optFf60p,
    optRawStack,
    optScopes,
    optW24Tools,
    optW24Reclaim,
    optMlut,
    optDsq,
    optStills,
    optW25,
    optTuneGrain,
    optBtMic,
    optBtA2dp,
    optBtEarbudMic,
    optFieldTriggers,
    optVintageLens,
    optWifiGallery,
    optAppleLivePhoto,
    optFaceAfBurst,
    optMelaninLab,
    optAfPro,
    optArcadeOptin,
    optUsbMic,
    optQrLabs,
    optSrtMonitor,
    optAnamorphicIbis
  ];

  function syncConfiguratorButtons() {
    osBtns.forEach(function (b) {
      b.setAttribute("aria-selected", b.getAttribute("data-os") === hubState.os ? "true" : "false");
    });
    presetBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-preset") === hubState.preset ? "true" : "false");
    });
    regionBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-region") === hubState.region ? "true" : "false");
    });
    labModeBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-lab-mode") === hubState.labMode ? "true" : "false");
    });
    actionBtns.forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-action") === hubState.action ? "true" : "false");
    });
  }

  function applyPresetDefaults(preset) {
    hubState.preset = preset;
    if (preset !== "menus") {
      hubState.labMode = "none";
    }
    const optInDefaultsOff = [
      optTuneGrain, optBtMic, optBtA2dp, optBtEarbudMic, optFieldTriggers, optVintageLens,
      optWifiGallery, optAppleLivePhoto, optFaceAfBurst, optMelaninLab, optAfPro, optArcadeOptin,
      optUsbMic, optQrLabs, optSrtMonitor, optAnamorphicIbis
    ];
    if (preset === "flagship") {
      [optWakeHeal, optHwCtrl, optVerticalNtsc, optGhostOverlay, optProAudio, optCinemaVitals, optCineFiz, optSessionSnap, optProxyAutogate, optFf60p, optRawStack, optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25].forEach(function (el) {
        if (el) el.checked = true;
      });
      optInDefaultsOff.forEach(function (el) {
        if (el) el.checked = false;
      });
    } else if (preset === "multi") {
      if (optFf60p) optFf60p.checked = hubState.region === "pal";
      if (optWakeHeal) optWakeHeal.checked = hubState.region === "pal";
      [optHwCtrl, optVerticalNtsc, optGhostOverlay, optProAudio, optCinemaVitals, optCineFiz, optSessionSnap, optProxyAutogate, optRawStack, optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25].forEach(function (el) {
        if (el) el.checked = true;
      });
      optInDefaultsOff.forEach(function (el) {
        if (el) el.checked = false;
      });
    } else {
      if (optFf60p) optFf60p.checked = false;
      if (optWakeHeal) optWakeHeal.checked = false;
      [optHwCtrl, optVerticalNtsc, optGhostOverlay, optProAudio, optCinemaVitals, optCineFiz, optSessionSnap, optProxyAutogate, optRawStack, optScopes, optW24Tools, optW24Reclaim, optMlut, optDsq, optStills, optW25].forEach(function (el) {
        if (el) el.checked = true;
      });
      optInDefaultsOff.forEach(function (el) {
        if (el) el.checked = false;
      });
    }
    syncConfiguratorButtons();
    renderHubConfig();
  }

  function applyLabModeSelection(modeKey) {
    const spec = LAB_MODES[modeKey] || LAB_MODES.none;
    hubState.labMode = LAB_MODES[modeKey] ? modeKey : "none";
    if (hubState.labMode !== "none") {
      hubState.preset = "menus";
      if (spec.regionLock) hubState.region = spec.regionLock;
      if (optWakeHeal) optWakeHeal.checked = true;
      if (optFf60p) optFf60p.checked = false;
    } else if (hubState.preset === "menus") {
      hubState.preset = "flagship";
      if (optWakeHeal) optWakeHeal.checked = true;
      if (optFf60p) optFf60p.checked = true;
    }
    syncConfiguratorButtons();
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

    const labSpec = LAB_MODES[hubState.labMode] || LAB_MODES.none;
    const isLabActive = hubState.labMode !== "none";
    const cliMode = isLabActive ? "menus-only" : modeMap[hubState.preset] || "multi";
    const isPal = hubState.region === "pal";
    const wantFf60p = !isLabActive && Boolean(optFf60p && optFf60p.checked);
    const useNtsc2f = !isLabActive && !isPal && wantFf60p && (hubState.preset === "flagship" || cliMode === "menus-only");
    const wantWake = Boolean(optWakeHeal && optWakeHeal.checked);
    const wakePoolMatches =
      !isLabActive &&
      cliMode === "multi" &&
      wantFf60p &&
      (isPal || useNtsc2f) &&
      Boolean(optDsq && optDsq.checked) &&
      Boolean(optStills && optStills.checked);
    const labWakeEligible = isLabActive && Boolean(optStills && optStills.checked);
    const labWakeActive = labWakeEligible && wantWake;
    const wakeActive = (wantWake && wakePoolMatches) || labWakeActive;

    if (labModeNote) {
      labModeNote.textContent = labSpec.note;
    }

    if (wakeHealNote) {
      if (labWakeActive) {
        wakeHealNote.textContent =
          "Lab Wake-Heal Active: Wave 30 Universal Lab Wake-Heal keeps opt-in Silicon Lab modes alive across sleep and power switches with zero NAND writes (uncheck to emit --no-wake-heal).";
      } else if (isLabActive) {
        wakeHealNote.textContent =
          "Cold-boot reset (--no-wake-heal) selected for this Silicon Lab Mode — re-check to use Wave 30 Universal Lab Wake-Heal.";
      } else if (wakeActive) {
        wakeHealNote.textContent =
          "Active: hardware-proven 911 ms recovery restores modules automatically after sleep and power switches with zero flash writes.";
      } else if (wantWake) {
        wakeHealNote.textContent =
          "Requires Cinema Flagship (NTSC or PAL), PAL Proven Baseline, or a Wave 30 Silicon Lab Mode (Universal Lab Wake-Heal).";
      } else {
        wakeHealNote.textContent =
          "Cold-boot mode: power-off or battery pull returns volatile camera memory to factory stock.";
      }
    }

    const enabledCount = allToggles.filter(function (el) {
      return el && el.checked;
    }).length;
    const regionLabel = isPal ? "PAL (25p / 50p)" : "NTSC (24p / 60p)";
    const wakeTag = labWakeActive ? "Lab Wake-Heal ON" : wakeActive ? "Wake-Heal Proven ON" : "Cold-Boot Reset";
    const profileHeading = isLabActive ? "Silicon Lab · " + labSpec.label : presetLabels[hubState.preset] || "Custom Profile";

    if (hubSummaryTitle) {
      hubSummaryTitle.textContent =
        profileHeading + " · " + enabledCount + " group" + (enabledCount === 1 ? "" : "s") + " selected";
    }
    if (hubSummaryMeta) {
      hubSummaryMeta.textContent = regionLabel + " · " + wakeTag + " · Volatile RAM Only";
    }

    if (!cmdOutput || !cmdMeta) return;

    const flags = ["--mode", cliMode];
    if (isPal) flags.push("--pal");

    if (isLabActive && labSpec.flag) {
      flags.push(labSpec.flag);
    } else if (useNtsc2f) {
      flags.push("--lab-ff60p-2f");
    } else if (!wantFf60p && cliMode === "multi") {
      flags.push("--no-ff60p");
    }

    if (!isLabActive && (cliMode === "4k" || cliMode === "menus-only")) flags.push("--pro-bitrate");
    if ((wakePoolMatches || labWakeEligible) && !wantWake) flags.push("--no-wake-heal");
    if (optHwCtrl && !optHwCtrl.checked) flags.push("--no-hw-ctrl");
    if (optVerticalNtsc && !optVerticalNtsc.checked) flags.push("--no-vertical-ntsc");
    if (optGhostOverlay && !optGhostOverlay.checked) flags.push("--no-ghost-overlay");
    if (optProAudio && !optProAudio.checked) flags.push("--no-pro-audio");
    if (optCinemaVitals && !optCinemaVitals.checked) flags.push("--no-cinema-vitals");
    if (optCineFiz && !optCineFiz.checked) flags.push("--no-cine-fiz");
    if (optSessionSnap && !optSessionSnap.checked) flags.push("--no-session-snap");
    if (optProxyAutogate && !optProxyAutogate.checked) flags.push("--no-proxy-autogate");
    if (optRawStack && !optRawStack.checked) flags.push("--no-raw-stack");
    if (optScopes && !optScopes.checked) flags.push("--no-scopes", "--no-focus-rack");
    if (optW24Tools && !optW24Tools.checked) flags.push("--no-digital-slate", "--no-lcd-cal", "--no-sd-unlock");
    if (optW24Reclaim && !optW24Reclaim.checked) flags.push("--no-precap-timeshift", "--no-evf-debounce");
    if (optMlut && !optMlut.checked) flags.push("--no-mlut-ram", "--no-film-rolls", "--no-film-recipes");
    if (optDsq && !optDsq.checked) flags.push("--no-dsq", "--no-frame-guides");
    if (optStills && !optStills.checked) flags.push("--no-pixel-shift", "--no-xpan", "--no-stills-fx");
    if (optW25 && !optW25.checked) flags.push("--no-cinema-textures", "--no-astro-macro", "--no-film-fx-live", "--no-motion-lab");
    if (optTuneGrain && optTuneGrain.checked) flags.push("--imola-master");
    if (optBtMic && optBtMic.checked) flags.push("--bt-mic");
    if (optBtA2dp && optBtA2dp.checked) flags.push("--bt-a2dp");
    if (optBtEarbudMic && optBtEarbudMic.checked) flags.push("--bt-earbud-mic");
    if (optFieldTriggers && optFieldTriggers.checked) flags.push("--field-triggers");
    if (optVintageLens && optVintageLens.checked) flags.push("--vintage-lens");
    if (optWifiGallery && optWifiGallery.checked) flags.push("--wifi-gallery");
    if (optAppleLivePhoto && optAppleLivePhoto.checked) flags.push("--apple-live-photo");
    if (optFaceAfBurst && optFaceAfBurst.checked) flags.push("--face-af-burst");
    if (optMelaninLab && optMelaninLab.checked) flags.push("--melanin-lab");
    if (optAfPro && optAfPro.checked) flags.push("--af-pro");
    if (optArcadeOptin && optArcadeOptin.checked) flags.push("--arcade-optin");
    if (optUsbMic && optUsbMic.checked) flags.push("--usb-mic");
    if (optQrLabs && optQrLabs.checked) flags.push("--qr-labs");
    if (optSrtMonitor && optSrtMonitor.checked) flags.push("--srt-monitor");
    if (optAnamorphicIbis && optAnamorphicIbis.checked) flags.push("--anamorphic-ibis");
    if (optForceEnglish && optForceEnglish.checked) flags.push("--force-english");
    else if (optUnlockLang && optUnlockLang.checked) flags.push("--unlock-lang");

    if (hubState.os === "hub") {
      cmdMeta.textContent = "Studio Hub v40.0 · " + profileHeading + " · 0 Flash Writes";
      cmdOutput.textContent =
        "# Launch Project a7C II Studio Hub v40.0 (Windows / macOS Apple Silicon / Linux — 1-Click Setup, Diagnostics ZIP, MST 1-10 Canvas & Optical QR SVG)\n" +
        "python3 -B apps/studio_hub/launcher.py\n" +
        "# Selected profile equivalent: " +
        flags.join(" ");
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

    flags.push(hubState.action === "apply" ? "--go" : "--selftest");

    cmdMeta.textContent = regionLabel + " · Mode " + cliMode + (isLabActive ? " · " + labSpec.label : "") + " · " + wakeTag;
    const baseCmd = pyPrefix + " tools" + sep + "apply_a7cii_suite.py " + flags.join(" ");
    cmdOutput.textContent =
      hubState.os === "powershell" ? "$env:PYTHONDONTWRITEBYTECODE='1'\n" + baseCmd : baseCmd;
  }

  osBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      hubState.os = btn.getAttribute("data-os");
      syncConfiguratorButtons();
      renderHubConfig();
    });
  });

  presetBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      applyPresetDefaults(btn.getAttribute("data-preset"));
    });
  });

  regionBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      hubState.region = btn.getAttribute("data-region");
      if (hubState.region === "pal" && (hubState.labMode === "og30p_4k" || hubState.labMode === "scope30p_12b" || hubState.labMode === "og6k30p_scope")) {
        hubState.labMode = "gate3_pal50";
      } else if (hubState.region === "ntsc" && (hubState.labMode === "gate3_pal50" || hubState.labMode === "og58k_50p")) {
        hubState.labMode = "og30p_4k";
      }
      syncConfiguratorButtons();
      renderHubConfig();
    });
  });

  labModeBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      applyLabModeSelection(btn.getAttribute("data-lab-mode"));
    });
  });

  actionBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      hubState.action = btn.getAttribute("data-action");
      syncConfiguratorButtons();
      renderHubConfig();
    });
  });

  allToggles.forEach(function (el) {
    if (!el) return;
    el.addEventListener("change", function () {
      if (el === optFf60p && el.checked && hubState.labMode !== "none") {
        hubState.labMode = "none";
        hubState.preset = "flagship";
        syncConfiguratorButtons();
      }
      if (el === optForceEnglish && el.checked && optUnlockLang) {
        optUnlockLang.checked = false;
      } else if (el === optUnlockLang && el.checked && optForceEnglish) {
        optForceEnglish.checked = false;
      }
      renderHubConfig();
    });
  });

  let copyToastHideTimer = null;
  let copyToastFadeTimer = null;

  function showCopyToast(message) {
    if (!siteCopyToast) return;
    if (copyToastHideTimer) {
      window.clearTimeout(copyToastHideTimer);
      copyToastHideTimer = null;
    }
    if (copyToastFadeTimer) {
      window.clearTimeout(copyToastFadeTimer);
      copyToastFadeTimer = null;
    }
    siteCopyToast.textContent = message || "Copied to clipboard";
    siteCopyToast.hidden = false;
    if (prefersReduced) {
      siteCopyToast.classList.add("is-visible");
    } else {
      siteCopyToast.classList.remove("is-visible");
      window.requestAnimationFrame(function () {
        siteCopyToast.classList.add("is-visible");
      });
    }
    copyToastHideTimer = window.setTimeout(function () {
      siteCopyToast.classList.remove("is-visible");
      if (prefersReduced) {
        siteCopyToast.hidden = true;
      } else {
        copyToastFadeTimer = window.setTimeout(function () {
          siteCopyToast.hidden = true;
          copyToastFadeTimer = null;
        }, 200);
      }
      copyToastHideTimer = null;
    }, 2000);
  }

  function copyWithFeedback(btn, text, defaultLabel, toastMsg) {
    if (!text || !btn) return;
    function done() {
      btn.textContent = "Copied ✓";
      const notice = toastMsg || "Command copied to clipboard";
      if (cmdCopyStatus) cmdCopyStatus.textContent = notice + ".";
      showCopyToast(notice);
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
      copyWithFeedback(cmdCopyBtn, cmdOutput ? cmdOutput.textContent : "", "Copy Command", "CLI command copied");
    });
  }

  if (setupCopyBtn) {
    setupCopyBtn.addEventListener("click", function () {
      copyWithFeedback(setupCopyBtn, setupCmdBlock ? setupCmdBlock.textContent : "", "Copy Setup Steps", "3-step setup copied");
    });
  }

  if (hubPyCopyBtn) {
    hubPyCopyBtn.addEventListener("click", function () {
      copyWithFeedback(hubPyCopyBtn, hubPyFallback ? hubPyFallback.textContent : "", "Copy", "Studio Hub command copied");
    });
  }

  if (hubPbCopyBtn) {
    hubPbCopyBtn.addEventListener("click", function () {
      copyWithFeedback(hubPbCopyBtn, hubPbPreview ? hubPbPreview.textContent : "", "Copy Snippet", "Export snippet copied");
    });
  }

  const installCopyBtns = Array.prototype.slice.call(document.querySelectorAll("button[data-copy-cmd]"));
  installCopyBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const cmdText = btn.getAttribute("data-copy-cmd") || "";
      copyWithFeedback(btn, cmdText, "Copy", "Step command copied");
    });
  });

  syncConfiguratorButtons();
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
        "Hosts the Sony menu UI, media muxer, display compositor, and all Wave 1–40.0 anonymous RWX mmap Level 37 PIC modules (373 SHA-256 pinned .so modules, 46 GCC -Werror C suites + aarch64-macos Mach-O CI). Every module stays under the 65,520 B libJit cap with zero ARMv8.1 LSE atomics, zero unrelocated Section 1B PIC pointers, and zero ADRP instructions in PIC caves.",
      bullets: [
        "<strong>4-Group Cinema Lab + 14/14 Gold Radio-List Frontier Menus (G04):</strong> Overflow-proof 3 core groups (G01=16 / G02=18 / G03=8) plus Wave 40 Tab 0 G04 (0x051E0460, gid=67, Cinema Lab: Frontier) surfacing all 14 Frontier opt-ins on verified scr=(0x02E1, 0x04B7) dead-parent leaves — auto-hiding with 0 blank rows when uninstalled and 0/962 live-leaf leaks.",
        "<strong>Wave 40 Real-Silicon Fixes (/dev/mmcaa, Open-Gate Live FX, PROP_FLUSH Swipe &amp; Shutter SFX):</strong> 14-path /dev/mmcaa MBR SDHC/SDXC probe + guarded Ver. 2.01 PLT fallbacks across all 12 SD modules; Open-Gate 0..480 AdamSequencer primary + half-res NEON Live Film FX; Movie Clean Double-Swipe PROP_FLUSH (0x024CB494) clearing all 5 DISP &amp; 2 touch-icon PRMs; real e-shutter trigger (0x07E5BB38) + Row 6 Dial Switch SFX; restored Cinema Scopes icon (0x020023A3); and instant menu Snap Focus / Lock.",
        "<strong>Proven Wake-Heal, Pixel Shift M-Mode &amp; Best-Effort Put-Back:</strong> Coherent 911 ms Wake-Heal, Pixel Shift PASM M==4 + FlashStatus + interval sub-row arming (Row 993/994 +0x80), DOOM-grade Camera Arcade suite + unified Speaker SFX, first-class macOS Apple Silicon builds, and best-effort --putback with last_applied_suite.json mismatch warnings."
      ]
    },
    cp: {
      isa: "ARMv7-R · Thumb-2",
      base: "cpapp-b.bin · Base 0x00108000",
      title: "CP — Cortex-R5 BIONZ XR Real-Time Coprocessor",
      summary:
        "Controls IMX710 SPI timing, 8-lane SLVS-EC ingest, dual-core CamLrc scaling (4336×2438), CamNrv 3DNR, MBL ISP stripes, BIS/SPI IBIS gain loops, PDAF/CDAF focus engines, and Sony's native TRINITY Pixel Shift & TimeshiftQueueController state machines.",
      bullets: [
        "<strong>Volatile BOOT RAM Registers:</strong> Shared cache-coherent control lines at 0x00115780 (Open Gate), 0x001157c0/d0 (De-Squeeze / Playback Aspect), 0x00115800 (XPAN), 0x00115840/80 (Spot AF / Pre-Capture), 0x001158c0/900 (Wave 39 'ABIS' Anamorphic IBIS 52 B hook @ 0x00AB7AFA), and 0x00117000 (Gate 2G FF 60p).",
        "<strong>Concrete ARMv7-R Silicon Oracle:</strong> Every sensor/scaler change executes unmodified Ver. 2.01 cpapp-b.bin routines against Silicon Invariants A–P and live mode transitions before touching hardware.",
        "<strong>Color, IBIS, Reclaims &amp; Normal2Core:</strong> 14 Photo==Movie Film Roll color tables, Wave 39 1.33×–2.0× Anamorphic IBIS + 90° Vertiscope axis swap, Focus Map 45/45 fix, True Cine EI LCG/HCG split, TRINITY Pixel Shift, live TimeshiftQueueController Pre-Capture, 5-hook Spot XS/XL AF, and Normal2Core @ 0x004c79c1."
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
        "<strong>Honest Physical Floors &amp; Wave 27–37 Silicon Modes:</strong> 5760×2400 12-bit unbinned PAL 50p (T_ro = 18.942 ms &lt; 20.0 ms, +1.058 ms / +156L, 0E/0W Oracle) &amp; Full-Frame 3.5K oversampled 1080p 50/59.94p (--lab-58k-50p), True 239.76p 10× NTSC / 200p 8× PAL V-ROI S&amp;Q (--lab-sq240p, 0 overclock), Dual-Geometry 95.54%-FF NTSC / 100%-FF PAL 1080p 3:2 @ 120p/100p (--lab-og1080-120p), Unified All-FPS Open Gate (--lab-allfps), 6K 30p 12-bit CinemaScope (--lab-6k30p-scope), and 4K 3:2 @ 29.97p (+20.96 ms)."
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
        waveCount.textContent = shown + " of " + waveCards.length + " entries";
      }
      revealVisibleNow();
    });
  });

  /* ------------------------------------------------------------------
   * 11. Interruptible <details> Disclosure Fallback (Non-interpolate-size)
   * ------------------------------------------------------------------ */
  const hasNativeDetailsSizing =
    typeof CSS !== "undefined" &&
    typeof CSS.supports === "function" &&
    CSS.supports("interpolate-size", "allow-keywords");

  if (!prefersReduced && !hasNativeDetailsSizing && typeof Element !== "undefined" && Element.prototype.animate) {
    const smoothDetails = Array.prototype.slice.call(
      document.querySelectorAll("details.hood, details.deep-dive, details.hub-config-drawer")
    );
    smoothDetails.forEach(function (det) {
      const summary = det.querySelector(":scope > summary");
      if (!summary) return;
      let anim = null;
      let isClosing = false;
      let isExpanding = false;

      summary.addEventListener("click", function (e) {
        e.preventDefault();
        det.style.overflow = "hidden";
        if (isClosing || !det.open) {
          det.style.height = det.offsetHeight + "px";
          det.open = true;
          window.requestAnimationFrame(function () {
            isExpanding = true;
            isClosing = false;
            const startH = det.offsetHeight + "px";
            const endH = det.scrollHeight + "px";
            if (anim) anim.cancel();
            anim = det.animate(
              { height: [startH, endH] },
              { duration: 240, easing: "cubic-bezier(0.25, 1, 0.5, 1)" }
            );
            anim.onfinish = function () {
              det.style.height = "";
              det.style.overflow = "";
              anim = null;
              isExpanding = false;
            };
            anim.oncancel = function () {
              isExpanding = false;
            };
          });
        } else if (isExpanding || det.open) {
          isClosing = true;
          isExpanding = false;
          const startH = det.offsetHeight + "px";
          const endH = summary.offsetHeight + "px";
          if (anim) anim.cancel();
          anim = det.animate(
            { height: [startH, endH] },
            { duration: 200, easing: "cubic-bezier(0.23, 1, 0.32, 1)" }
          );
          anim.onfinish = function () {
            det.open = false;
            det.style.height = "";
            det.style.overflow = "";
            anim = null;
            isClosing = false;
          };
          anim.oncancel = function () {
            isClosing = false;
          };
        }
      });
    });
  }
})();
