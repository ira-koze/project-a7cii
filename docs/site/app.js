/* Project a7C II — Editorial Monograph Interactive Runtime
 * Clean-room vanilla ES6+ · Zero external dependencies · Reduced-motion safe
 */

(function () {
  "use strict";

  const root = document.documentElement;
  root.classList.add("js-ready");

  const prefersReduced =
    window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* ------------------------------------------------------------------
   * 1. Appearance Toggle (Obsidian Dark default, optional Light mode)
   * ------------------------------------------------------------------ */
  const themeBtn = document.getElementById("theme-toggle");
  const themeLabel = document.getElementById("theme-toggle-label");

  function applyTheme(mode) {
    const next = mode === "light" ? "light" : "dark";
    root.setAttribute("data-theme", next);
    if (themeLabel) {
      themeLabel.textContent = next === "dark" ? "Light" : "Obsidian";
    }
    try {
      localStorage.setItem("a7cii-monograph-theme", next);
    } catch (_) {
      /* Storage unavailable */
    }
  }

  try {
    const saved = localStorage.getItem("a7cii-monograph-theme");
    if (saved === "light" || saved === "dark") {
      applyTheme(saved);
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
   * 2. Hairline Reading Progress Bar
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

  /* ------------------------------------------------------------------
   * 3. Scroll-Triggered Reveal Animations
   * ------------------------------------------------------------------ */
  const revealNodes = Array.prototype.slice.call(document.querySelectorAll(".reveal"));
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
      { rootMargin: "0px 0px -8% 0px", threshold: 0.02 }
    );
    revealNodes.forEach(function (el) {
      revealIO.observe(el);
    });
  }

  /* ------------------------------------------------------------------
   * 4. Sticky Chapter Rail + Dynamic Plate Crossfade
   * ------------------------------------------------------------------ */
  const railItems = Array.prototype.slice.call(document.querySelectorAll("#rail-nav-list .rail-nav__item"));
  const plateSlides = Array.prototype.slice.call(document.querySelectorAll(".rail-plate__slide"));
  const railFill = document.getElementById("rail-progress-fill");
  const sectionIds = railItems.map(function (item) {
    return item.getAttribute("data-section");
  });

  function setActiveChapter(id) {
    const activeIdx = Math.max(0, sectionIds.indexOf(id));
    railItems.forEach(function (item, idx) {
      const isCurrent = idx === activeIdx;
      const isPast = idx < activeIdx;
      item.classList.toggle("is-active", isCurrent);
      item.classList.toggle("is-past", isPast);
      const link = item.querySelector("a");
      if (link) {
        if (isCurrent) {
          link.setAttribute("aria-current", "location");
        } else {
          link.removeAttribute("aria-current");
        }
      }
    });

    plateSlides.forEach(function (slide) {
      slide.classList.toggle("is-active", slide.getAttribute("data-plate") === id);
    });

    if (railFill && sectionIds.length > 1) {
      const pct = (activeIdx / (sectionIds.length - 1)) * 100;
      railFill.style.height = pct.toFixed(1) + "%";
    }
  }

  if (typeof IntersectionObserver !== "undefined" && sectionIds.length > 0) {
    const chapterEls = sectionIds
      .map(function (id) {
        return document.getElementById(id);
      })
      .filter(Boolean);

    const railIO = new IntersectionObserver(
      function (entries) {
        const visible = entries
          .filter(function (e) {
            return e.isIntersecting;
          })
          .sort(function (a, b) {
            return a.boundingClientRect.top - b.boundingClientRect.top;
          });
        if (visible.length > 0) {
          setActiveChapter(visible[0].target.id);
        }
      },
      { rootMargin: "-30% 0px -55% 0px", threshold: 0 }
    );
    chapterEls.forEach(function (el) {
      railIO.observe(el);
    });
  }

  /* ------------------------------------------------------------------
   * 5. Interactive 3-CPU Architecture Node Inspector
   * ------------------------------------------------------------------ */
  const CPU_DATA = {
    ap: {
      isa: "AArch64 · ARMv8.0-A",
      base: "appFw.so · libmpr.so · libObj.so",
      title: "AP — Cortex-A53 Linux Application Processor",
      summary:
        "Hosts the Sony menu UI, media muxer, display compositor, and all 16 anonymous RWX mmap Level 37 PIC modules. Every module stays under the 65,520 B libJit cap with zero ARMv8.1 LSE atomics and zero ADRP instructions in PIC caves.",
      bullets: [
        "<strong>Cinema Lab Hub &amp; UX:</strong> Dedicated top-level menu tab (14→16 leaves in Wave 23A), Shutter Angle v22, Big6 Home v2, Main Control v2, and lock-free UXMB v1 toast bus.",
        "<strong>Real-Time NEON Graphics:</strong> 11-Mode Cinema Scopes OSD v3, 23-Grid Composition Atlas, 12 Dual-Aspect Frame Guides, and Wave 23 live halation/grain PoC composited under Sony HUD with 0 px overlap.",
        "<strong>Coherent Bridge &amp; Safety:</strong> D-cache coherent per-clip aspect bridge (0x459f10), fail-closed Zero-NVRAM Pixel Shift guard (10/10 maps + 20/20 RB-trees), and optional Wave 21 CP Wake-Heal pool."
      ]
    },
    cp: {
      isa: "ARMv7-R · Thumb-2",
      base: "cpapp-b.bin · Base 0x00108000",
      title: "CP — Cortex-R5 BIONZ XR Real-Time Coprocessor",
      summary:
        "Controls IMX710 SPI timing, 8-lane SLVS-EC ingest, dual-core CamLrc scaling (4336×2438), CamNrv 3DNR, MBL ISP stripes, PDAF/CDAF focus engines, and Sony's native TRINITY Pixel Shift & TimeshiftQueueController state machines.",
      bullets: [
        "<strong>Volatile BOOT RAM Registers:</strong> Shared cache-coherent control lines at 0x00115780 (Open Gate), 0x001157c0/d0 (De-Squeeze / Playback Aspect), 0x00115800 (XPAN), and 0x00117000 (Gate 2G FF 60p).",
        "<strong>Concrete ARMv7-R Silicon Oracle:</strong> Every sensor/scaler change executes unmodified Ver. 2.01 cpapp-b.bin routines against Silicon Invariants A–P and all 7 live mode transitions before touching hardware.",
        "<strong>Color, AF &amp; Reclaimed Subsystems:</strong> 14 Photo==Movie Film Roll color tables, Focus Map 45/45 fix (0x00a45344), True Cine EI LCG/HCG split, decoupled YKNR/CCNR grain path, and live TRINITY PID 0x40ee."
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
        "<strong>Native Playback &amp; --tune grain:</strong> avdec_og_c2_v2 adds 90-vsync grace for 4K/1080p 3:2 playback; Wave 23 uncovered Imola2's native HevcSaoMode=0 &amp; DbfAlpha/Beta=-6 grain-preserving controls."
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
        "<strong>Honest Physical Floors:</strong> 1080p 3:2 3×3 (1,722 rows) finishes in 8.515 ms (117.4 fps max) — Strong Go for 50p/59.94p/100p PAL, and a proven hard silicon ceiling at 119.88p NTSC (8.342 ms)."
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
   * 6. Filterable Capabilities Showcase
   * ------------------------------------------------------------------ */
  const capCatBtns = Array.prototype.slice.call(document.querySelectorAll("[data-cap-cat]"));
  const capStatusBtns = Array.prototype.slice.call(document.querySelectorAll("[data-cap-status]"));
  const capCards = Array.prototype.slice.call(document.querySelectorAll("#cap-grid .cap-card"));
  const capCount = document.getElementById("cap-count");

  let currentCapCat = "all";
  let currentCapStatus = "all";

  function filterCapabilities() {
    let visible = 0;
    capCards.forEach(function (card) {
      const cat = card.getAttribute("data-cat");
      const st = card.getAttribute("data-status");
      const show =
        (currentCapCat === "all" || cat === currentCapCat) &&
        (currentCapStatus === "all" || st === currentCapStatus);
      card.hidden = !show;
      if (show) visible += 1;
    });
    if (capCount) {
      capCount.textContent = "Showing " + visible + " of " + capCards.length + " items";
    }
  }

  capCatBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      currentCapCat = btn.getAttribute("data-cap-cat");
      capCatBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      filterCapabilities();
    });
  });

  capStatusBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      currentCapStatus = btn.getAttribute("data-cap-status");
      capStatusBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      filterCapabilities();
    });
  });

  /* ------------------------------------------------------------------
   * 7. Studio Hub & CLI Interactive Command Configurator
   * ------------------------------------------------------------------ */
  const state = {
    os: "powershell",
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
  const optPixelShift = document.getElementById("opt-pixel-shift");
  const optScopes = document.getElementById("opt-scopes");
  const optMlut = document.getElementById("opt-mlut");
  const optFilm = document.getElementById("opt-film");
  const optDsq = document.getElementById("opt-dsq");
  const optStills = document.getElementById("opt-stills");
  const wakeHealNote = document.getElementById("wake-heal-note");

  const cmdMeta = document.getElementById("cmd-meta");
  const cmdOutput = document.getElementById("cmd-output");
  const cmdCopyBtn = document.getElementById("cmd-copy-btn");
  const cmdCopyStatus = document.getElementById("cmd-copy-status");

  function applyPresetDefaults(preset) {
    state.preset = preset;
    if (preset === "flagship") {
      if (optFf60p) optFf60p.checked = true;
      if (optWakeHeal) optWakeHeal.checked = true;
      if (optPixelShift) optPixelShift.checked = true;
      if (optScopes) optScopes.checked = true;
      if (optMlut) optMlut.checked = true;
      if (optFilm) optFilm.checked = true;
      if (optDsq) optDsq.checked = true;
      if (optStills) optStills.checked = true;
    } else if (preset === "multi") {
      if (optFf60p) optFf60p.checked = false;
      if (optWakeHeal) optWakeHeal.checked = state.region === "pal";
      if (optPixelShift) optPixelShift.checked = true;
      if (optScopes) optScopes.checked = true;
      if (optMlut) optMlut.checked = true;
      if (optFilm) optFilm.checked = true;
      if (optDsq) optDsq.checked = true;
      if (optStills) optStills.checked = true;
    } else if (preset === "menus") {
      if (optFf60p) optFf60p.checked = false;
      if (optWakeHeal) optWakeHeal.checked = false;
      if (optPixelShift) optPixelShift.checked = true;
      if (optScopes) optScopes.checked = true;
      if (optMlut) optMlut.checked = true;
      if (optFilm) optFilm.checked = true;
      if (optDsq) optDsq.checked = true;
      if (optStills) optStills.checked = true;
    } else if (preset === "4k") {
      if (optFf60p) optFf60p.checked = false;
      if (optWakeHeal) optWakeHeal.checked = false;
      if (optPixelShift) optPixelShift.checked = true;
      if (optScopes) optScopes.checked = true;
      if (optMlut) optMlut.checked = true;
      if (optFilm) optFilm.checked = true;
      if (optDsq) optDsq.checked = true;
      if (optStills) optStills.checked = true;
    }
    renderCommand();
  }

  function renderCommand() {
    if (!cmdOutput || !cmdMeta) return;

    const pyPrefix = state.os === "powershell" ? "& $PY -B" : "python3 -B";
    const sep = state.os === "powershell" ? "\\" : "/";

    if (state.os === "hub") {
      const hubCmd =
        "# Launch Project a7C II — Cinema Lab Studio Hub (zero extra pip installs)\n" +
        "python3 -B apps/studio_hub/launcher.py\n" +
        "# Opens local web UI with Live USB detection, Wake-Heal toggle & drag-and-drop .cube pusher";
      cmdMeta.textContent = "Studio Hub Desktop · Localhost Web UI · 0 NAND Writes";
      cmdOutput.textContent = hubCmd;
      return;
    }

    if (state.action === "telemetry") {
      cmdMeta.textContent = "Read-Only Level 36 Telemetry · 0 RAM Writes · 1 USB Session";
      cmdOutput.textContent = pyPrefix + " tools" + sep + "apply_a7cii_suite.py --telemetry all --go";
      return;
    }

    if (state.action === "mlut") {
      cmdMeta.textContent = "Volatile RAM 33³ .cube MLUT Push · 0 /usr/data/lut Flash Writes";
      cmdOutput.textContent =
        pyPrefix + " tools" + sep + "push_mlut_cube.py --cube luts" + sep + "a7cii_FalseColor_SLOG3.cube --slot 1 --go";
      return;
    }

    const modeMap = {
      flagship: "multi",
      multi: "multi",
      menus: "menus-only",
      "4k": "4k"
    };
    const cliMode = modeMap[state.preset] || "multi";
    const flags = ["--mode", cliMode];
    let estSteps = cliMode === "multi" ? 40 : cliMode === "4k" ? 31 : 25;

    if (state.region === "pal") {
      flags.push("--pal");
    }

    const wantFf60p = optFf60p && optFf60p.checked;
    const wantWake = optWakeHeal && optWakeHeal.checked;

    if (wantFf60p && (cliMode === "multi" || cliMode === "menus-only")) {
      flags.push("--lab-ff60p-2f");
      estSteps += 1;
    } else if (!wantFf60p && cliMode === "multi") {
      flags.push("--no-ff60p");
      estSteps -= 2;
    }

    if (cliMode === "4k" || cliMode === "menus-only") {
      flags.push("--pro-bitrate");
      estSteps += 1;
    }

    if (optPixelShift && !optPixelShift.checked) {
      flags.push("--no-pixel-shift");
      estSteps -= 1;
    }
    if (optScopes && !optScopes.checked) {
      flags.push("--no-scopes");
      estSteps -= 1;
    }
    if (optMlut && !optMlut.checked) {
      flags.push("--no-mlut-ram");
      estSteps -= 1;
    }
    if (optFilm && !optFilm.checked) {
      flags.push("--no-film-rolls", "--no-film-recipes");
      estSteps -= 2;
    }
    if (optDsq && !optDsq.checked) {
      flags.push("--no-dsq");
      estSteps -= 2;
    }
    if (optStills && !optStills.checked) {
      flags.push("--no-xpan", "--no-stills-fx");
      estSteps -= 3;
    }

    const wakeActive =
      wantWake &&
      cliMode === "multi" &&
      ((state.region === "ntsc" && wantFf60p) || (state.region === "pal" && !wantFf60p)) &&
      optDsq && optDsq.checked && optStills && optStills.checked;

    if (wakeHealNote) {
      if (wakeActive) {
        wakeHealNote.textContent =
          "Active: Wave 21 CP Wake-Heal pool auto-included for this exact 7-module regional profile (survives Suspend-to-RAM with 0 NAND writes).";
      } else if (wantWake) {
        wakeHealNote.textContent =
          "Tip: CP Wake-Heal activates automatically on full NTSC Flagship (--mode multi --lab-ff60p-2f) or PAL Multi (--mode multi --pal) with De-Squeeze & XPAN enabled.";
      } else {
        wakeHealNote.textContent =
          "Standard cold-boot mode selected: pulling the battery resets all volatile RAM modules to factory stock.";
      }
    }

    flags.push(state.action === "apply" ? "--go" : "--selftest");

    const clampedSteps = Math.max(12, estSteps);
    const regionLabel = state.region === "pal" ? "PAL 25p/50p" : "NTSC 24p/60p";
    const wakeTag = wakeActive ? "Wake-Heal ON" : "Standard Volatile";
    cmdMeta.textContent =
      regionLabel + " · Mode " + cliMode + " · ~" + clampedSteps + " Steps · " + wakeTag + " · 0 Conflicts";

    const baseCmd = pyPrefix + " tools" + sep + "apply_a7cii_suite.py " + flags.join(" ");
    if (state.os === "powershell") {
      cmdOutput.textContent = "$env:PYTHONDONTWRITEBYTECODE='1'\n" + baseCmd;
    } else {
      cmdOutput.textContent = baseCmd;
    }
  }

  osBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      state.os = btn.getAttribute("data-os");
      osBtns.forEach(function (b) {
        b.setAttribute("aria-selected", b === btn ? "true" : "false");
      });
      renderCommand();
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
      state.region = btn.getAttribute("data-region");
      regionBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      renderCommand();
    });
  });

  actionBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      state.action = btn.getAttribute("data-action");
      actionBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      renderCommand();
    });
  });

  [optWakeHeal, optFf60p, optPixelShift, optScopes, optMlut, optFilm, optDsq, optStills].forEach(
    function (el) {
      if (el) el.addEventListener("change", renderCommand);
    }
  );

  if (cmdCopyBtn) {
    cmdCopyBtn.addEventListener("click", function () {
      const text = cmdOutput ? cmdOutput.textContent : "";
      if (!text) return;
      function done() {
        cmdCopyBtn.textContent = "Copied ✓";
        if (cmdCopyStatus) cmdCopyStatus.textContent = "Command copied to clipboard.";
        window.setTimeout(function () {
          cmdCopyBtn.textContent = "Copy Command";
        }, 1800);
      }
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(done).catch(done);
      } else {
        done();
      }
    });
  }

  renderCommand();

  /* ------------------------------------------------------------------
   * 8. Silicon Envelope Table Filter
   * ------------------------------------------------------------------ */
  const envBtns = Array.prototype.slice.call(document.querySelectorAll("[data-env-filter]"));
  const envRows = Array.prototype.slice.call(document.querySelectorAll("#envelope-table tbody tr"));

  envBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const target = btn.getAttribute("data-env-filter");
      envBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      envRows.forEach(function (row) {
        row.hidden = target !== "all" && row.getAttribute("data-env") !== target;
      });
    });
  });

  /* ------------------------------------------------------------------
   * 9. Wave 1-23 Field Notes Phase Filter
   * ------------------------------------------------------------------ */
  const phaseBtns = Array.prototype.slice.call(document.querySelectorAll("[data-phase]"));
  const waveCards = Array.prototype.slice.call(document.querySelectorAll("#wave-list .wave-card"));

  phaseBtns.forEach(function (btn) {
    btn.addEventListener("click", function () {
      const phase = btn.getAttribute("data-phase");
      phaseBtns.forEach(function (b) {
        b.setAttribute("aria-pressed", b === btn ? "true" : "false");
      });
      waveCards.forEach(function (card) {
        card.hidden = phase !== "all" && card.getAttribute("data-phase") !== phase;
      });
    });
  });

  /* ------------------------------------------------------------------
   * 10. Checkable Install & Safety Progress Checklist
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
})();
