"""Pure-Python domain core for the Sony a7C II (ILCE-7CM2, Ver. 2.01) Cross-Platform Loader.

Zero UI framework imports, zero hardcoded private paths, zero Sony binaries.
Shared by:
  - apps/desktop/a7cii_loader_gui.py  (Windows & macOS desktop GUI)
  - apps/bridge/bridge_server.py      (Local Wi-Fi USB Bridge for iOS/iPadOS Companion)
"""
from __future__ import annotations

from dataclasses import dataclass, field
import hmac
import json
import os
from pathlib import Path
import plistlib
import re
import secrets
import stat
import subprocess
import sys
from typing import Any, Callable, Iterable, Mapping, Sequence

APP_VERSION = "47.1"
SONY_VID = 0x054C
A7CII_MSC_PID = 0x0E8A
SONY_SERVICE_PIDS = (0x0336,)
SONY_STUCK_SERVICE_PID = 0x096F

HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
DESIGN_NAME_RE = re.compile(r"^[A-Za-z0-9_.-]{1,64}$")
PUTBACK_APPLY_LEVELS = frozenset({5, 13, 16, 19, 37})
MAX_LAST_APPLIED_BYTES = 256 * 1024
MAX_LAST_APPLIED_STEPS = 256
RECOVERY_TOKEN_RESTORED = "RECOVERY_VERIFIED: RESTORED"
RECOVERY_TOKEN_UNVERIFIED = "RECOVERY_STATUS: UNVERIFIED"
RECOVERY_NONCE_RE = re.compile(r"^[0-9a-f]{16,64}$")
RECOVERY_RESTORED_LINE_RE = re.compile(
    r"^RECOVERY_VERIFIED: RESTORED \[nonce=([0-9a-f]{16,64})\]$"
)
PLAN_RE = re.compile(r"Plan \([^)]+\):\s*(\d+)\s+steps\b")
STEP_OF_RE = re.compile(r"Step\s+(\d+)\s+of\s+(\d+)\s*:\s*(.+)")
STEP_PLAN_RE = re.compile(r"^\s*Step\s+(\d+):\s+L(\d+)\s+(\S+)")
OFFLINE_PASS_RE = re.compile(r"^PASS\s+offline_checks:\s*(.+)")
SELFTEST_PASS_RE = re.compile(r"^ALL\s+(\d+)\s+STEPS PASSED ONE-SESSION SELFTEST")
APPLIED_PASS_RE = re.compile(r"^ALL\s+(\d+)\s+STEPS APPLIED CLEANLY")


@dataclass(frozen=True)
class ModeSpec:
    id: str
    title: str
    raster: str
    aspect: str
    pal_only: bool
    open_gate: bool
    recommended: bool
    summary: str
    playback_note: str


@dataclass(frozen=True)
class ModuleToggleSpec:
    key: str
    cli_flag: str
    label: str
    description: str
    open_gate_only: bool = False
    step_weight: int = 1


MODES: tuple[ModeSpec, ...] = (
    ModeSpec(
        id="multi",
        title="Cinema Lab v47.1 Flagship + 6-Mode Live Open Gate (Recommended)",
        raster="Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1",
        aspect="Live Menu",
        pal_only=False,
        open_gate=True,
        recommended=True,
        summary=(
            "Live MENU > Shooting > Image Quality/Rec > Open Gate 6-mode switcher with Gate 2G v2 100% FF 4K 50p/60p "
            "(--lab-ff60p-2f) or proven Gate 1 baseline, native 4K Pro Bitrate (200M L5.2 / 280M / 150M), 5.7K/6.9K "
            "300M & 190M, stock 16M 10-bit HEVC L4.1 Proxy, Scopes v4.1, 11-Stock Spectral 3D-MLUT v4, Live Film FX, "
            "Motion Lab, 14-Bit RAW Stack NR + CinemaDNG 1.4, Continuity Ghost & Spot IRE (G02 #15), Pro Audio Lab + LTC "
            "(G02 #16), Cinema Vitals + 48°C Thermal Shield (G02 #17), 4-Point Cine FIZ (G02 #18), Session Snapshot (G01 #14), "
            "Hardware Cinema Control (G01 #15), Live Focus Magnifier During Movie REC (G01 #17), Native Vertical Display + NTSC Popup Skip, 4-Group 66-Tool Cinema Lab (G01=17/G02=18/G03=13/G04=18, 0 live-menu leaks), opt-in Timecode Jam-Sync / FreeD D1 VP / USB-C MIDI FIZ, All-34 Language Unlock / Force-English, Imola2 Master & BT Mic, and Proven 911 ms Wake-Heal."
        ),
        playback_note="Native 4K 3:2 / 4K 2.4:1 / 1080p 3:2 playback (incl. XAVC S-I + 90-vsync 1.5s underflow grace) + automatic Proxy Playback Redirect v2 (Cave 2 cross-codec reopen + 720p 24p fix + zero-wedge No-Proxy recovery) & per-clip 2.4:1/3:2/16:9 aspect ratio for 5.7K & 6.9K.",
    ),
    ModeSpec(
        id="4k",
        title="4K 3:2 Auto-Safe",
        raster="3840x2560 + 1920x1280",
        aspect="3:2",
        pal_only=False,
        open_gate=True,
        recommended=False,
        summary="Dual-Res 4K + 1080p 3:2 at 24p/25p (XAVC HS/S/S-I). 30/50/60/120p, S&Q & Proxy auto-fall back to stock 16:9.",
        playback_note="Native in-camera playback with full LPCM audio (no proxy needed).",
    ),
    ModeSpec(
        id="5.7k",
        title="5.7K 3:2 Auto-Safe",
        raster="5760x3840 + 1920x1280",
        aspect="3:2",
        pal_only=False,
        open_gate=True,
        recommended=False,
        summary="5.7K 3:2 at ~300 Mbps + 1080p 3:2 at 24p/25p (HS/S/S-I). V60/V90 SD card recommended.",
        playback_note="Enable Proxy Recording = ON for instant in-camera Proxy Playback Redirect v2.",
    ),
    ModeSpec(
        id="6.9k",
        title="6.9K 2.4:1 Anamorphic Auto-Safe",
        raster="6912x2880",
        aspect="2.4:1",
        pal_only=False,
        open_gate=True,
        recommended=False,
        summary="Full 3:2 sensor squeezed 1.6x vertically for native 1.6x anamorphic square-pixel capture (~300 Mbps, V90).",
        playback_note="Enable Proxy Recording = ON for instant in-camera Proxy Playback Redirect v2.",
    ),
    ModeSpec(
        id="6.1k",
        title="6.1K 3:2 Beyond-5.7K (PAL 25p)",
        raster="6144x4096",
        aspect="3:2",
        pal_only=True,
        open_gate=True,
        recommended=False,
        summary="PAL XAVC S 4K 25p 140M 4:2:2 10-bit (~300 Mbps, V90). Supports optional --hevc25.",
        playback_note="Enable Proxy Recording = ON for in-camera proxy playback.",
    ),
    ModeSpec(
        id="6.5k",
        title="6.5K 3:2 Near-7K (PAL 25p)",
        raster="6528x4288",
        aspect="3:2",
        pal_only=True,
        open_gate=True,
        recommended=False,
        summary="PAL XAVC S 4K 25p 100M 4:2:0 8-bit (~300 Mbps, V90). 4:2:2 does not fit at 6.5K.",
        playback_note="Enable Proxy Recording = ON for in-camera proxy playback.",
    ),
    ModeSpec(
        id="5.7k-4x3",
        title="5.7K 4:3 Beyond-5.7K (PAL 25p)",
        raster="5760x4224",
        aspect="4:3",
        pal_only=True,
        open_gate=True,
        recommended=False,
        summary="PAL XAVC S 4K 25p 4:3 anamorphic-friendly raster (PAR 1.100, ~300 Mbps, V90).",
        playback_note="Enable Proxy Recording = ON for in-camera proxy playback.",
    ),
    ModeSpec(
        id="menus-only",
        title="Cinema Menus, Scopes & Sleepers Only (Stock 16:9)",
        raster="Stock 16:9",
        aspect="16:9",
        pal_only=False,
        open_gate=False,
        recommended=False,
        summary="Applies Shutter Angle v22, Dual-CPU Cine EI v4, FX3 Pack v3, Big6, Main Control v2, Universal EVF/LCD/HDMI De-Squeeze, Focus Map Open Gate Fix, Full Open Gate/CinemaScope Shooting Markers & Grid Lines, Sleepers, Battery % Fix, Cinema Pro Gems, Frontier Pack, Live Hardware Scopes OSD, Film Rolls, XPan & Stills Film FX without Open Gate.",
        playback_note="100% stock video recording & playback (optional --pro-bitrate & --hevc25/--hevc30 supported).",
    ),
    ModeSpec(
        id="shutter-only",
        title="Shutter Angle v22 Only",
        raster="Stock 16:9",
        aspect="16:9",
        pal_only=False,
        open_gate=False,
        recommended=False,
        summary="Minimal single-step session applying only post-cpapp closed-loop Shutter Angle v22.",
        playback_note="100% stock video recording & playback.",
    ),
)

MODES_BY_ID: dict[str, ModeSpec] = {m.id: m for m in MODES}

MODULE_TOGGLES: tuple[ModuleToggleSpec, ...] = (
    ModuleToggleSpec("shutter", "--no-shutter", "Shutter Angle v22", "Post-cpapp closed-loop Shutter Mode/Angle sync (0 ghost 1/24-1/48-1/96 mismatch, appfw_lock + projected *0x285f130 convergence, 0x06318000u S&M mask, Flex Tv Auto->Manual)."),
    ModuleToggleSpec("cineei", "--no-cineei", "Dual-CPU True Cine EI v4", "ISO 800 / 3200 Dual Native ISO + Cine EI Quick + full Focus Peaking at clean ISO 800 & zero +7EV banding.", step_weight=2),
    ModuleToggleSpec("fx3", "--no-fx3", "FX3 + Film Look Pack v3", "FL2/FL3 looks, Embed LUT (0 dupes), Cinema Clip Naming, Speed Boost."),
    ModuleToggleSpec("big6", "--no-big6", "Big6 Home Screen v2", "FX3/FX2 Swipe-Down Home Screen (auto-default volatile RAM + Shooting Screen container unlock)."),
    ModuleToggleSpec("big6_pro", "--no-big6-pro", "Big6 Pro UX", "Swipe Down Movie Fn, 1-button HOME Custom Key, Swipe-Up dismiss, Preset Focus/Zoom 1..5."),
    ModuleToggleSpec("main_ctrl", "--no-main-ctrl", "Main Control Cinema UX v2", "Main 1 (1,16) & Main 2 (2,17) Cinema Scopes + Stills (1,19) Open Gate + distinct 70x60 icons + Big6 Touch UX."),
    ModuleToggleSpec("dsq", "--no-dsq", "Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)", "evffill_c2_v1 (L16) + dsqmenu_c2_v2 (L37): live EVF + Rear LCD + HDMI de-squeeze with cached fast switching & coherent per-clip playback aspect in Stills & Movie (defaults Off = 0 stretch).", step_weight=2),
    ModuleToggleSpec("focusmap_og", "--no-focusmap-og", "Focus Map 45/45 Open Gate Fix", "focusmap_og_c2_v1 (L16, cpapp 0x00a45344 bls->b): full edge-to-edge 45/45 Open Gate Focus Map (0 OOB, bit-identical in 16:9)."),
    ModuleToggleSpec("markers_og", "--no-markers-og", "Full Open Gate & CinemaScope Markers + Grid Lines", "markers_og_c2_v1 (L19, appFw.so RX cave): full 3:2 Open Gate & 2.4:1 CinemaScope Sony Shooting Markers, Aspect Markers, Safety Zone, Guideframe, Center Marker, red REC border & free Grid Lines 1..4 (0 paid licenses, live DSQ)."),
    ModuleToggleSpec("sleepers", "--no-sleepers", "14 Non-Licensed Sleepers", "16:9 Aspect Marker, Face Memory, Audio Vol 0..5, Vertical HUD, Stills-only Shoot Timing Display, more."),
    ModuleToggleSpec("battery", "--no-battery", "3rd-Party Battery % Fix", "Restores real XX% readout & clears 0x450 nag (charging/thermal untouched)."),
    ModuleToggleSpec("cinema_pro", "--no-cinema-pro", "Cinema Pro Gems Pack", "11 non-licensed FX3/FX2/a1II cinema workflow unlocks (Fn/Custom Key/Dial & monitor UX)."),
    ModuleToggleSpec("frontier", "--no-frontier", "Frontier Cinema Pack", "Focus Mag during Bright Mon, S1/S2 Recall Custom Hold, Audio Level Display, 20s Power Save."),
    ModuleToggleSpec("scopes", "--no-scopes", "11-Mode NEON Cinema Scopes v4.1 + Auto-ETTR", "3-IPC persistent DMM (scope_dmm_yield) Waveform, Vectorscope, Parade, Histogram, False Color, IRE, EL Zone S-Log3, Astro Red & Auto-ETTR highlight metering (L37)."),
    ModuleToggleSpec("frame_guides", "--no-frame-guides", "Dual-Aspect Cinema Frame Guides, NEON Matte & 23-Grid Composition Atlas", "frame_guides_c2_v1 (L37): 12 Dual-Aspect guides + 6 HUD-preserving NEON matte levels + Leaf 3 Master 23-Grid Composition Atlas 0x166."),
    ModuleToggleSpec("mlut_ram", "--no-mlut-ram", "11-Stock Spectral 3D MLUTs v4 + 16-Slot Pool", "mlut_ram_c2_v1 v4 (L37): 11 instant spectral 20³ IPSX hardware 3D LUTs (Kodak 2383 D65/D55, Fuji 3513DI, ARRI Reveal, CineStill 800T, Tri-X 400 + 5 classic stocks) + 16-slot volatile mmap pool (0 NAND writes) + USB loader."),
    ModuleToggleSpec("focus_rack", "--no-focus-rack", "Focus Rack A↔B + Hyperfocal Lock + AF Limiter A–B", "focus_rack_c2_v1 (L37): Closed-loop E-mount A↔B pulls, Hyperfocal Servo Lock, universal AF Focus Range Limiter A–B, 1:1 punch-in & live distance HUD."),
    ModuleToggleSpec("cinema_lab", "--no-cinema-lab", "Dedicated 4-Group 'Cinema Lab' Hub (66 Tools)", "cinema_lab_c2_v1 (L19) + cinema_lab_label_c2_v1 (L37): overflow-safe 4-group Tab 0 Cinema Lab hub (G01=17 / G02=18 / G03=13 incl. 5 W46-50 Labs / G04=18, every group <= 18, zero menu truncation/SEGV).", step_weight=2),
    ModuleToggleSpec("film_recipes", "--no-film-recipes", "9 Atomic Fuji/Leica/Kodak Film Recipes", "film_recipes_c2_v1 (L37): 9 one-tap film recipes (atomic Film Roll + pure-RAM WB Shift + Stills FX + XPAN + exact restore on Off)."),
    ModuleToggleSpec("film_rolls", "--no-film-rolls", "Photochemical Film Rolls (12 Looks, >3× Faster Bulk)", "film_rolls_c2_v1 (L37): 12 calibrated Fuji/Kodak/Ricoh looks with >3× faster 61 KB bulk Film Rolls switching, live Cetus ISP refresh, 6-slot CL auto-restore & Photo==Movie parity."),
    ModuleToggleSpec("xpan", "--no-xpan", "XPAN 65:24 & 2.35:1 Stills + Telemetry HUD", "xpan_cp_c2_v1 (L16) + xpan_stills_c2_v1 (L37): panoramic stills crop + 60 fps Cinema Telemetry Pro HUD compositor (optics, DoF, thermal, toasts).", step_weight=2),
    ModuleToggleSpec("stills_fx", "--no-stills-fx", "Stills Film FX (Direct DCT Grain / NEON Halation / Double Exp)", "stills_fx_c2_v1 (L37): sub-second NEON Loeffler DCT 35mm grain (0..9 + /DCIM/101CLEAN/), highlight halation, burst retry & 33 MP Double Exposure."),
    ModuleToggleSpec("pixel_shift", "--no-pixel-shift", "Zero-NVRAM Pixel Shift Multi Shooting (4/16-Shot)", "pixel_shift_c2_v1 (L37, MID 0x130): 100% volatile RAM-only 4-shot & 16-shot Pixel Shift with 18 interval sub-rows & fail-closed NVRAM guard."),
    ModuleToggleSpec("sd_speed_unlock", "--no-sd-unlock", "SD UHS-I / V30 / V60 / V90 Speed Class Unlock", "sd_speed_unlock_c2_v1 (L19): removes artificial V60/V90 card-class nag blocks for capable UHS-I V30+ cards while keeping C4/V10/FAT32 blocked."),
    ModuleToggleSpec("digital_slate", "--no-digital-slate", "Digital TC Slate + SD Speed Bench & Shutter-Close Guard", "digital_slate_c2_v1 (L37, Slot #16): clapper slate with live TC, 1 kHz beep, Sensor Hours/Thermal/Pitch JSON, SD Write Benchmark & 1-tap Shutter-Close guard."),
    ModuleToggleSpec("lcd_d65_cal", "--no-lcd-cal", "Rear LCD D65 Studio & Warm Cinema Calibration", "lcd_d65_cal_c2_v1 (L37, Slot #17): hardware 23-slot Rear LCD Panel-0 D65 & Warm Cinema calibration LUTs (EVF stays 100% stock)."),
    ModuleToggleSpec("precap_timeshift", "--no-precap-timeshift", "Native CP Pre-Capture Timeshift (0.3s–1.0s)", "precap_ts_cp_c2_v1 (L16) + precap_timeshift_c2_v1 (L37, Slot #18): zero-BKID volatile CP hook + native 500-node RAM pre-capture ring buffer (0.3s–1.0s on S1/AF-ON, zero conflict with Sleepers).", step_weight=2),
    ModuleToggleSpec("evf_auto_debounce", "--no-evf-debounce", "EVF Auto:1 / Auto:2 Anti-Chest Debounce + LCD Lock", "evf_auto_debounce_cave_c2_v1 (L19) + evf_auto_debounce_c2_v1 (L37, Slot #19): 500 ms EVF proximity debounce eliminates hip-level chest blackouts + LCD-Only Lock.", step_weight=2),
    ModuleToggleSpec("proxy_autogate", "--no-proxy-autogate", "Smart Proxy Auto-Gate + ExcMgr Resume Crash Guard", "proxy_autogate_c2_v1 (L19, 324 B cave): auto-mutes Proxy upstream in appFw.so on 100p/120p/240p/FF 4K 60p/Lab 2CORE while keeping 24p/25p play57proxy ON, plus ExcMgr INT_MIN Suspend-to-RAM resume guard."),
    ModuleToggleSpec("swipe_clean_ui", "--no-swipe-clean-ui", "2-Stage Touch-Swipe Clean UI", "swipe_clean_ui_c2_v1 (L19, 1,220 B cave): horizontal touch-swipe cleanly hides/restores Shooting Info, Sony CP widgets & Custom HUD in LiveView (0 NVRAM)."),
    ModuleToggleSpec("cinema_textures", "--no-cinema-textures", "ARRI-Style Optical Cinema Textures (6 Profiles)", "cinema_textures_c2_v1 (L37, Slot #21): decoupled Luma-NR & YAP micro-contrast profiles (G733 500T, P180 Pro-Mist, D210, S16) keeping Chroma NR & EVF 100% stock."),
    ModuleToggleSpec("astro_macro_lab", "--no-astro-macro", "Astro & Macro Lab (Bulb / Focus Stacker / Star HFR)", "astro_macro_lab_c2_v1 (L37, Slot #22): native >30s thermal-guarded Bulb Intervalometer, Optical-DoF A↔B Focus Stacker & 650 nm Star HFR Focus Meter."),
    ModuleToggleSpec("film_fx_live", "--no-film-fx-live", "Live Film FX (NEON Halation & 35mm Grain)", "Real-time Cortex-A53 NEON wide-radius red-orange halation & 35mm band-pass grain preview on EVF/LCD (film_fx_live_c2_v1, 7 presets, 0 B cave, HUD-preserving, yields to False Color/EL Zone)."),
    ModuleToggleSpec("motion_lab", "--no-motion-lab", "Motion & Time Lab (Smooth Reflection / Holy-Grail / HyperTL)", "motion_lab_c2_v1 (L37, Slot #25): Zero-ND Smooth Reflection NEON multi-frame water/cloud stacker, Holy-Grail exposure-ramping timelapse & Focus-Ramp HyperTL (0 B cave, 0 B CP, menu-safe capture guard)."),
    ModuleToggleSpec("raw_stack", "--no-raw-stack", "14-Bit Computational RAW Stack NR + CinemaDNG 1.4 (4/8/16f)", "raw_stack_c2_v1 (L37, G02 #14): ARM64 NEON 4/8/16-shot & handheld 8-shot aligned 14-bit Bayer RAW NR (+6/+9/+12 dB SNR) + 14-bit CinemaDNG 1.4 Seq (/DCIM/104CDNG/, 31 tags + SMPTE TC, 0 B cave, 0 NAND)."),
    ModuleToggleSpec("ghost_overlay", "--no-ghost-overlay", "Continuity Ghost / Onion-Skin + Live Spot IRE Meter", "ghost_overlay_c2_v1 (L37, G02 #15): ARM64 NEON Reference Frame Grab, Onion Skin 30%/50%, Split Wipe 50/50, Edge-Diff alignment & center 16x16 Spot IRE / S-Log3 Stop meter (0 B cave, 0 NAND)."),
    ModuleToggleSpec("pro_audio_lab", "--no-pro-audio", "Pro Audio Lab (VU + Phase + Scope + 1 kHz + SMPTE LTC)", "pro_audio_lab_c2_v1 (L37, G02 #16): stereo VU meters, L/R phase correlation, audio scope, 1 kHz -20 dB tone & SMPTE ST 12-1 80-bit LTC WAV generator (0 B cave, 0 NAND)."),
    ModuleToggleSpec("cinema_vitals", "--no-cinema-vitals", "Cinema Vitals HUD + 48 °C Thermal Shield + Black Box", "cinema_vitals_c2_v1 (L37, G02 #17): live sensor temp/battery/SD pill, 2-axis cine level, automatic 48 °C Thermal Shield & /PRIVATE/CINEMALAB/THERMAL_LOG.CSV black-box logger (0 B cave, 0 NAND)."),
    ModuleToggleSpec("cine_fiz", "--no-cine-fiz", "4-Point Programmable Cinema FIZ Focus Cue Sequencer", "cine_fiz_cue_c2_v1 (L37, G02 #18): 4-point programmable A→B→C→D E-mount focus cue sequencer with S-curve easing, 0.5–10 s durations, dwell timers & HUD progress bar (0 B cave, 0 NAND)."),
    ModuleToggleSpec("session_snap", "--no-session-snap", "SD-Card Session Snapshot (Quick Save / Restore)", "session_snap_c2_v1 (L37, G01 #14): 1-tap SD-card snapshot/restore of active Cinema Lab settings to /PRIVATE/CINEMALAB/SESSION_STATE.BIN (0 NAND, 0 NVRAM)."),
    ModuleToggleSpec("hw_ctrl", "--no-hw-ctrl", "Hardware Cinema Control (Tally LED, Hybrid Shutter, 120 Hz EVF)", "hw_cinema_ctrl_c2_v1 (L37, G01 #15): front physical REC tally LED, bokeh-safe hybrid shutter, thermal LCD auto-dim & 120 Hz EVF lock (0 B cave, 0 NAND)."),
    ModuleToggleSpec("shutter_sound", "--no-shutter-sound", "Custom Electronic Shutter Sounds (5 Presets + SD WAV)", "shutter_sound_c2_v1 (L37, G02 #18): 5 clean-room integer-DSP shutter presets + SD WAV loader + 1-click Preview (0 B cave, 0 NAND, 0 NVRAM)."),
    ModuleToggleSpec("vertical_ntsc", "--no-vertical-ntsc", "Native Vertical Display (0 NVRAM) & NTSC/PAL Popup Skip", "vertical_ntsc_c2_v1 (L37): native Setup Tab 7 Vertical Display in volatile RAM + suppresses Running on NTSC/PAL wake popup (0 B cave, 0 NVRAM)."),
    ModuleToggleSpec("ddx_badpixel", "--no-ddx", "Bad-Pixel DDX Defective-Pixel Remapper", "ddx_badpixel_c2_v1 (L37, G03 #1): live CP DB0/DB1 defective-pixel projection tracking Open Gate & FF 4K 60p crops (0 B cave, 0 NVRAM)."),
    ModuleToggleSpec("auto_recog", "--no-auto-recog", "Auto Subject AI Auto-Recognition Switcher", "auto_recog_c2_v1 (L37, G03 #2): live Human/Animal/Bird/Vehicle subject-recognition switcher (0 B cave, 0 NVRAM)."),
    ModuleToggleSpec("focus_hold", "--no-focus-hold", "Focus-Hold Pro (AF-Lock Latch & Smart Trigger)", "focus_hold_c2_v1 (L37, G03 #3): programmable Lens Focus-Hold latch & AF-Lock smart trigger (0 B cave, 0 NVRAM)."),
    ModuleToggleSpec("ultra_hdr", "--no-ultra-hdr", "ISO 21496-1 Ultra HDR Gain Map & Playback Badge", "ultra_hdr_c2_v1 (L37, G03 #4): ISO 21496-1 Ultra HDR JPEG gain-map encoder & Playback UHDR badge (<=3 open FDs, 0 B cave, 0 NVRAM)."),
    ModuleToggleSpec("ibis_assist", "--no-ibis-assist", "IBIS Stability Box (<=1/15s) & Zoom Focal Pill", "ibis_assist_c2_v1 (L37, G03 #5): 3-axis Hall stability reticle & zoom focal-length pill (read-only CP DMA, 0 B cave, 0 NVRAM)."),
    ModuleToggleSpec("menu_icons_ux", "--no-menu-icons", "48-Icon Cinema Lab Catalog + Roll ID + Dual-DISP + 2xISO", "menu_icons_ux_c2_v1 (L37, G03 #6): 48 native 70x60 Sony UXC icons (incl. all 5 G03 Pro Lab additions), Playback Roll ID badge, Dual-DISP Hist+Level & double-tap Auto-ISO (384 B cave, 0 NVRAM)."),
    ModuleToggleSpec("rec_mag", "--no-rec-mag", "Live Focus Magnifier During Movie REC (G01 #17)", "rec_mag_c2_v1 (L36/L37/L38, 200 B AP cave 0x01654800): lifts AP HAITA gate (avail_697 @ 0x01BB60A0) strictly during normal Movie REC (CP 0x09->0x65, hard S&Q refusal, Imager/Encoder locked untouched, clean MOVIE STOP exit)."),
    ModuleToggleSpec("play2560", "--no-play2560", "All-OG 4K/5.7K/6.9K + 1080p Native Playback + Underflow Fix", "play2560_c2_v2 + avdec_og_c2_v2 (90-vsync 1.5s underflow grace) + avcam_aspect_compat_c2_v1 for native 4K 3:2 / 2.40:1 / 1080p 3:2 playback.", open_gate_only=True, step_weight=3),
    ModuleToggleSpec("play57proxy", "--no-play57proxy", ">4K Proxy Redirect, Cross-Codec Reopen & Aspect Bridge v2", "play57proxy_c2_v2 + play_cinema_compat_c2_v1: Cave 2 cross-codec reopen + >256 KB moov + per-clip 2.40:1/3:2/16:9 playback aspect bridge.", open_gate_only=True, step_weight=2),
    ModuleToggleSpec("play_cinema", "--no-play-cinema", "Cinema Playback Compat Pack (24.000p & Pro-BR)", "Preserves 2.40:1 aspect & Pro-Bitrate playback compatibility in libmpr + av-cam (included with OG playback).", open_gate_only=True, step_weight=0),
)

MODULES_BY_KEY: dict[str, ModuleToggleSpec] = {m.key: m for m in MODULE_TOGGLES}

ALLOWED_ACTIONS = frozenset({"dry-run", "selftest", "go", "putback", "putback-selftest"})
PRO_BITRATE_MODES = frozenset({"4k", "menus-only"})
HIGH_RES_MODES = frozenset({"multi", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3"})


@dataclass(frozen=True)
class SuitePlan:
    """Validated v46.0 configuration matching tools/apply_a7cii_suite.py CLI options."""

    mode: str = "multi"
    pal: bool = False
    hevc25: bool = False
    hevc30: bool = False
    pro_bitrate: bool = False
    si: bool = False
    si_hevc: bool = False
    legacy_4k: bool = False
    precap: bool = False
    wake_heal: bool = True
    imola_master: bool = False
    tune_grain: bool = False
    bt_mic: bool = False
    bt_a2dp: bool = False
    bt_earbud_mic: bool = False
    field_triggers: bool = False
    vintage_lens: bool = False
    wifi_gallery: bool = False
    apple_live_photo: bool = False
    face_af_burst: bool = False
    melanin_lab: bool = False
    af_pro: bool = False
    usb_mic: bool = False
    qr_labs: bool = False
    srt_monitor: bool = False
    anamorphic_ibis: bool = False
    tc_jamsync: bool = False
    freed_vp: bool = False
    midi_fiz: bool = False
    instax_print: bool = False
    af_spot: bool = False
    no_ff60p: bool = False
    highfps_scope: bool = False
    lab_pal50_ff: bool = False
    lab_ff60p: bool = False
    lab_ff60p_2f: bool = False
    lab_ff60p_og32: bool = False
    lab_ff60p_baseline: bool = False
    lab_allfps: bool = False
    lab_og1080_hfr: bool = False
    lab_og1080_120p: bool = False
    lab_gate3_pal50: bool = False
    lab_scope120p: bool = False
    lab_og30p_4k: bool = False
    lab_scope30p_12b: bool = False
    lab_6k30p_scope: bool = False
    lab_sq240p: bool = False
    lab_58k_50p: bool = False
    unlock_lang: bool = False
    force_english: bool = False
    unfilter_lens: bool = False
    arcade: bool = False
    disabled_modules: frozenset[str] = field(default_factory=frozenset)
    clear_result: str | None = None
    remove_library: str | None = None

    def effective_family(self) -> str:
        spec = MODES_BY_ID.get(self.mode)
        if self.pal or (spec is not None and spec.pal_only):
            return "PAL"
        return "NTSC"


def wake_heal_family(plan: SuitePlan) -> str | None:
    """Return 'NTSC', 'PAL', or 'LAB' if RAM-only CP Wake-Heal activates for `plan`, else None."""
    if not plan.wake_heal or "xpan" in plan.disabled_modules:
        return None
    family = plan.effective_family()
    if plan.mode == "menus-only":
        lab_wh = (
            plan.lab_allfps
            or plan.lab_og1080_hfr
            or plan.lab_og1080_120p
            or plan.lab_scope120p
            or plan.lab_sq240p
            or (plan.lab_58k_50p and family == "PAL")
            or (plan.lab_og30p_4k and family == "NTSC")
            or (plan.lab_scope30p_12b and family == "NTSC")
            or (plan.lab_6k30p_scope and family == "NTSC")
            or (plan.lab_gate3_pal50 and family == "PAL")
        )
        return "LAB" if lab_wh else None
    if (
        plan.mode != "multi"
        or plan.no_ff60p
        or "dsq" in plan.disabled_modules
        or "focusmap_og" in plan.disabled_modules
        or "cineei" in plan.disabled_modules
    ):
        return None
    other_gate = any(
        (
            plan.lab_ff60p,
            plan.lab_ff60p_og32,
            plan.lab_pal50_ff,
            plan.lab_ff60p_baseline,
            plan.highfps_scope,
            plan.lab_allfps,
            plan.lab_scope120p,
            plan.lab_og1080_hfr,
            plan.lab_og1080_120p,
            plan.lab_gate3_pal50,
            plan.lab_og30p_4k,
            plan.lab_scope30p_12b,
            plan.lab_6k30p_scope,
            plan.lab_sq240p,
            plan.lab_58k_50p,
        )
    )
    if family == "NTSC" and plan.lab_ff60p_2f and not other_gate:
        return "NTSC"
    if family == "PAL" and not plan.lab_ff60p_2f and not other_gate:
        return "PAL"
    return None


def validate_plan(plan: SuitePlan) -> list[str]:
    """Pure validator. Never raises; returns a list of plain error strings."""
    errors: list[str] = []

    if plan.mode not in MODES_BY_ID:
        errors.append(f"Unknown mode '{plan.mode}'. Allowed: {', '.join(MODES_BY_ID)}.")
        return errors

    family = plan.effective_family()

    unknown_modules = sorted(k for k in plan.disabled_modules if k not in MODULES_BY_KEY)
    if unknown_modules:
        errors.append(f"Unknown module toggle(s): {', '.join(unknown_modules)}.")

    if plan.si and plan.si_hevc:
        errors.append("Choose either --si or --si-hevc, not both.")

    if (plan.si or plan.si_hevc) and plan.mode != "5.7k":
        errors.append("--si and --si-hevc are only valid with mode '5.7k'.")

    if plan.legacy_4k and plan.mode != "4k":
        errors.append("--legacy-4k is only valid with mode '4k'.")

    if plan.pro_bitrate and plan.mode not in PRO_BITRATE_MODES:
        errors.append(
            "--pro-bitrate (bitrate_4k_pro_c2_v1) is strictly valid ONLY with mode '4k' or 'menus-only' "
            "(--mode multi already includes 4K Pro Bitrate 200M L5.2 / 280M / 150M + stock 16M HEVC Proxy natively; "
            ">4K modes use their own 300M profiles)."
        )

    if plan.hevc25 and plan.hevc30:
        errors.append("Choose either --hevc25 (PAL 25p) or --hevc30 (NTSC 30p), not both.")

    if plan.hevc25:
        if plan.mode == "shutter-only":
            errors.append("--hevc25 is ignored in 'shutter-only' mode; pick 'menus-only' or an Open Gate mode.")
        elif family != "PAL":
            errors.append("--hevc25 requires PAL (25p); for NTSC 30p HEVC use --hevc30.")
        elif plan.mode == "6.5k":
            errors.append("--hevc25 does not apply to '6.5k' (6528x4288 records 4:2:0 8-bit 100M).")
        elif plan.si or plan.si_hevc:
            errors.append("--hevc25 cannot be combined with --si or --si-hevc.")

    if plan.hevc30:
        if plan.mode == "shutter-only":
            errors.append("--hevc30 is ignored in 'shutter-only' mode; pick 'menus-only' or an Open Gate mode.")
        elif family != "NTSC":
            errors.append("--hevc30 requires NTSC (30p/29.97p); for PAL 25p HEVC use --hevc25.")
        elif plan.si or plan.si_hevc:
            errors.append("--hevc30 cannot be combined with --si or --si-hevc.")

    if plan.precap:
        if plan.mode == "shutter-only":
            errors.append("--precap is not valid with mode 'shutter-only'.")
        elif "sleepers" not in plan.disabled_modules:
            errors.append(
                "--precap requires --no-sleepers (precap_ui_c2_v1 and sleeper_pack_c2_v1 share "
                "appFw.so:ld 0x5a595f4 parent container 'Selection/Memo Shot')."
            )

    if plan.imola_master and plan.mode == "shutter-only":
        errors.append("--imola-master is not valid with mode 'shutter-only'.")

    if plan.tune_grain and plan.mode == "shutter-only":
        errors.append("--tune-grain is not valid with mode 'shutter-only'.")

    if plan.imola_master and plan.tune_grain:
        errors.append("--imola-master and legacy --tune-grain are mutually exclusive (prefer --imola-master).")

    if plan.bt_mic and plan.mode == "shutter-only":
        errors.append("--bt-mic is not valid with mode 'shutter-only'.")
    if plan.bt_a2dp and plan.mode == "shutter-only":
        errors.append("--bt-a2dp is not valid with mode 'shutter-only'.")
    if plan.bt_earbud_mic and plan.mode == "shutter-only":
        errors.append("--bt-earbud-mic is not valid with mode 'shutter-only'.")
    if plan.field_triggers and plan.mode == "shutter-only":
        errors.append("--field-triggers is not valid with mode 'shutter-only'.")
    if plan.vintage_lens and plan.mode == "shutter-only":
        errors.append("--vintage-lens is not valid with mode 'shutter-only'.")
    if plan.wifi_gallery and plan.mode == "shutter-only":
        errors.append("--wifi-gallery is not valid with mode 'shutter-only'.")
    if plan.apple_live_photo and plan.mode == "shutter-only":
        errors.append("--apple-live-photo is not valid with mode 'shutter-only'.")
    if plan.face_af_burst and plan.mode == "shutter-only":
        errors.append("--face-af-burst is not valid with mode 'shutter-only'.")
    if plan.melanin_lab and plan.mode == "shutter-only":
        errors.append("--melanin-lab is not valid with mode 'shutter-only'.")
    if plan.af_pro and plan.mode == "shutter-only":
        errors.append("--af-pro is not valid with mode 'shutter-only'.")
    if plan.usb_mic and plan.mode == "shutter-only":
        errors.append("--usb-mic is not valid with mode 'shutter-only'.")
    if plan.qr_labs and plan.mode == "shutter-only":
        errors.append("--qr-labs is not valid with mode 'shutter-only'.")
    if plan.srt_monitor and plan.mode == "shutter-only":
        errors.append("--srt-monitor is not valid with mode 'shutter-only'.")
    if plan.anamorphic_ibis and plan.mode == "shutter-only":
        errors.append("--anamorphic-ibis is not valid with mode 'shutter-only'.")
    if plan.tc_jamsync and plan.mode == "shutter-only":
        errors.append("--tc-jamsync is not valid with mode 'shutter-only'.")
    if plan.freed_vp and plan.mode == "shutter-only":
        errors.append("--freed-vp is not valid with mode 'shutter-only'.")
    if plan.midi_fiz and plan.mode == "shutter-only":
        errors.append("--midi-fiz is not valid with mode 'shutter-only'.")
    if plan.instax_print and plan.mode == "shutter-only":
        errors.append("--instax-print is not valid with mode 'shutter-only'.")
    if plan.unlock_lang and plan.force_english:
        errors.append("Choose either --unlock-lang (unlock all 34 languages) or --force-english (unlock all 34 languages + set English immediately), not both.")
    if (plan.unlock_lang or plan.force_english) and plan.mode == "shutter-only":
        errors.append("--unlock-lang and --force-english are not valid with mode 'shutter-only'.")
    if plan.unfilter_lens and plan.mode == "shutter-only":
        errors.append("--unfilter-lens is not valid with mode 'shutter-only'.")
    if plan.arcade and plan.mode == "shutter-only":
        errors.append("--arcade is not valid with mode 'shutter-only'.")

    if plan.anamorphic_ibis:
        for lab_flag, lab_active in (
            ("--lab-allfps", plan.lab_allfps),
            ("--lab-58k-50p", plan.lab_58k_50p),
            ("--lab-og1080-hfr", plan.lab_og1080_hfr),
        ):
            if lab_active:
                errors.append(
                    f"--anamorphic-ibis cannot be combined with {lab_flag} "
                    "(both touch CP RX cave 0x00C2FD00..0x00C2FD3F)."
                )

    if plan.af_spot:
        if plan.mode == "shutter-only":
            errors.append("--af-spot is not valid with mode 'shutter-only'.")
        else:
            wh_fam = wake_heal_family(plan)
            if wh_fam is not None:
                errors.append(
                    f"--af-spot is incompatible with {wh_fam} Wake-Heal's 7-module CP pool; "
                    "pass --no-wake-heal (wake_heal=False) to run --af-spot cleanly."
                )

    if plan.highfps_scope and plan.mode != "menus-only":
        errors.append("--highfps-scope (Mode A S35 4K 2.4:1 @ 50p/60p) requires mode 'menus-only'.")
    if plan.lab_allfps and plan.mode != "menus-only":
        errors.append("--lab-allfps (Wave 30 Unified All-FPS 3:2 Open Gate 24p/30p/60p/120p) requires mode 'menus-only'.")
    if plan.lab_scope120p and plan.mode != "menus-only":
        errors.append("--lab-scope120p (Non-Licensed 100% FF 2.40:1 @ 120p/100p) requires mode 'menus-only'.")
    if plan.lab_og1080_hfr and plan.mode != "menus-only":
        errors.append("--lab-og1080-hfr (1080p 3:2 Open Gate @ 50/59.94/100p PAL) requires mode 'menus-only'.")
    if plan.lab_og1080_120p and plan.mode != "menus-only":
        errors.append("--lab-og1080-120p (Wave 28 Winner A4 91.4%-FF 1080p 3:2 @ 119.88p/100p) requires mode 'menus-only'.")
    if plan.lab_gate3_pal50:
        if plan.mode != "menus-only":
            errors.append("--lab-gate3-pal50 (Gate 3 Mode B PAL 50p 12-bit 2.40:1) requires mode 'menus-only' with --pal.")
        if family != "PAL":
            errors.append("--lab-gate3-pal50 requires PAL (--pal).")
    if plan.lab_og30p_4k:
        if plan.mode != "menus-only":
            errors.append("--lab-og30p-4k (4K 3:2 Open Gate @ 29.97p, +20.96 ms, 0 V-ROI) requires mode 'menus-only'.")
        if family != "NTSC":
            errors.append("--lab-og30p-4k targets NTSC 29.97p; do not pass --pal.")
    if plan.lab_scope30p_12b:
        if plan.mode != "menus-only":
            errors.append("--lab-scope30p-12b (12-bit 4K 2.40:1 CinemaScope @ 29.97p, +12.23 ms) requires mode 'menus-only'.")
        if family != "NTSC":
            errors.append("--lab-scope30p-12b targets NTSC 29.97p; do not pass --pal.")
    if plan.lab_6k30p_scope:
        if plan.mode != "menus-only":
            errors.append("--lab-6k30p-scope (Wave 31 12-bit 6K 5760x2400 2.40:1 CinemaScope @ 29.97p, +12.23 ms) requires mode 'menus-only'.")
        if family != "NTSC":
            errors.append("--lab-6k30p-scope targets NTSC 29.97p; do not pass --pal.")
    if plan.lab_sq240p and plan.mode != "menus-only":
        errors.append("--lab-sq240p (Wave 32 239.76p 10x / 200p 8x V-ROI S&Q Slow-Mo, 0 overclock) requires mode 'menus-only'.")
    if plan.lab_58k_50p:
        if plan.mode != "menus-only":
            errors.append("--lab-58k-50p (Wave 35 5760x2400 12-bit unbinned PAL 50p + FF 3.5K oversampled 1080p 50/59.94p) requires mode 'menus-only' with --pal.")
        if family != "PAL":
            errors.append("--lab-58k-50p requires PAL (--pal).")

    use_ff60p = plan.lab_ff60p or plan.lab_ff60p_og32
    active_labs = (
        int(plan.highfps_scope)
        + int(plan.lab_allfps)
        + int(plan.lab_scope120p)
        + int(plan.lab_og1080_hfr)
        + int(plan.lab_og1080_120p)
        + int(plan.lab_gate3_pal50)
        + int(plan.lab_og30p_4k)
        + int(plan.lab_scope30p_12b)
        + int(plan.lab_6k30p_scope)
        + int(plan.lab_sq240p)
        + int(plan.lab_58k_50p)
        + int(plan.lab_pal50_ff)
        + int(use_ff60p)
        + int(plan.lab_ff60p_2f)
        + int(plan.lab_ff60p_baseline)
    )
    if active_labs > 1:
        errors.append(
            "Opt-in Lab R&D flags (--highfps-scope, --lab-allfps, --lab-scope120p, --lab-og1080-hfr, --lab-og1080-120p, "
            "--lab-gate3-pal50, --lab-og30p-4k, --lab-scope30p-12b, --lab-6k30p-scope, --lab-sq240p, --lab-58k-50p, --lab-pal50-ff, --lab-ff60p/--lab-ff60p-og32, "
            "--lab-ff60p-2f, --lab-ff60p-baseline) share cpapp RX cave 0x00c2f400..0x00c2fc3f and are mutually exclusive."
        )
    if plan.no_ff60p and (use_ff60p or plan.lab_ff60p_2f or plan.lab_ff60p_baseline or plan.lab_pal50_ff):
        errors.append("--no-ff60p cannot be combined with FF 4K 60p / PAL 50p lab flags.")
    if plan.lab_pal50_ff:
        if plan.mode != "multi":
            errors.append("--lab-pal50-ff requires mode 'multi' with --pal.")
        elif family != "PAL":
            errors.append("--lab-pal50-ff requires PAL (--pal).")
    if plan.lab_ff60p_og32 and plan.mode != "multi":
        errors.append("--lab-ff60p-og32 requires mode 'multi'.")
    if (plan.lab_ff60p or plan.lab_ff60p_2f or plan.lab_ff60p_baseline) and plan.mode not in ("multi", "menus-only"):
        errors.append("--lab-ff60p, --lab-ff60p-2f, and --lab-ff60p-baseline require mode 'multi' or 'menus-only'.")

    if plan.mode != "shutter-only":
        if "big6" in plan.disabled_modules and "big6_pro" not in plan.disabled_modules:
            errors.append(
                "--no-big6 requires --no-big6-pro (big6_pro_c2_v1 depends on big6_home_c2_v2)."
            )
        if "fx3" in plan.disabled_modules and "main_ctrl" not in plan.disabled_modules:
            errors.append(
                "--no-fx3 requires --no-main-ctrl (main_control_c2_v2 Embed LUT depends on fx3_pack_c2_v3)."
            )

    if plan.clear_result is not None and plan.clear_result != "":
        if not HEX64_RE.fullmatch(plan.clear_result):
            errors.append("--clear-result must be an exact 64-character hexadecimal SHA-256 digest.")
    if plan.remove_library is not None and plan.remove_library != "":
        if not HEX64_RE.fullmatch(plan.remove_library):
            errors.append("--remove-library must be an exact 64-character hexadecimal SHA-256 digest.")

    return errors


def estimate_step_count(plan: SuitePlan) -> int:
    """Pure v46.0 step count estimate matching tools/apply_a7cii_suite.py planning logic."""
    if plan.mode not in MODES_BY_ID:
        return 0
    if plan.mode == "shutter-only":
        return 1

    d = plan.disabled_modules
    spec = MODES_BY_ID[plan.mode]
    no_play_cinema = "play_cinema" in d
    use_ff60p = plan.lab_ff60p or plan.lab_ff60p_og32
    standalone_lab = (
        plan.highfps_scope
        or plan.lab_allfps
        or plan.lab_scope120p
        or plan.lab_og1080_hfr
        or plan.lab_og1080_120p
        or plan.lab_gate3_pal50
        or plan.lab_og30p_4k
        or plan.lab_scope30p_12b
        or plan.lab_6k30p_scope
        or plan.lab_sq240p
        or plan.lab_58k_50p
    )
    explicit_ff60 = use_ff60p or plan.lab_ff60p_2f or plan.lab_ff60p_baseline or plan.lab_pal50_ff
    count = 0

    if spec.open_gate:
        # DMM + Sensor + cpapp Output + Encoder/MP4 + Rear LCD 3:2
        count += 5
        if plan.mode == "multi":
            # Live in-camera Open Gate switcher menu (L37 og_menu[_pal]_c2_v1)
            count += 1
        if "play2560" not in d:
            count += 2 if no_play_cinema else 3
        if "play57proxy" not in d:
            count += 1 if no_play_cinema else 2
        if plan.mode == "5.7k" and plan.si_hevc:
            count += 1
        if explicit_ff60 or (plan.mode == "multi" and not plan.no_ff60p):
            count += 1  # CP FF 4K 60p / PAL 50p hook
        if not plan.no_ff60p and (plan.mode == "multi" or explicit_ff60):
            count += 1  # ff60p_menu_c2_v1
    else:
        if standalone_lab:
            count += 3 if (plan.lab_allfps or plan.lab_6k30p_scope or plan.lab_58k_50p) else 2  # dmmwb4688 + *_cp + *_file
            if "play2560" not in d:
                count += 2 if no_play_cinema else 4
            if (plan.lab_6k30p_scope or plan.lab_58k_50p) and "play57proxy" not in d:
                count += 1  # play57proxy_c2_v2 for >4K 5760x2400 proxy playback redirect
        else:
            if explicit_ff60 or not plan.no_ff60p:
                count += 1  # CP FF 4K 60p hook (default Gate 1 unless --no-ff60p)
            if not plan.no_ff60p:
                count += 1  # ff60p_menu_c2_v1

    if plan.hevc25 or plan.hevc30:
        count += 1
    if plan.pro_bitrate:
        count += 1

    for mod in MODULE_TOGGLES:
        if mod.open_gate_only:
            continue
        if mod.key == "precap_timeshift" and plan.precap:
            continue
        if mod.key not in d:
            count += mod.step_weight

    if plan.precap:
        count += 2
    if wake_heal_family(plan) is not None:
        count += 1
    if plan.af_spot:
        count += 3
    if plan.imola_master:
        count += 1
    elif plan.tune_grain:
        count += 1
    if plan.bt_mic or plan.bt_earbud_mic or plan.bt_a2dp or plan.usb_mic or plan.tc_jamsync:
        count += 1  # shared avcam_bt_audio_c2_v1 (BTAB audio capture ring) deduplicated once
    if plan.bt_mic:
        count += 1
    if plan.bt_a2dp:
        count += 1
    if plan.bt_earbud_mic:
        count += 1
    if plan.field_triggers:
        count += 1
    if plan.vintage_lens:
        count += 1
    if plan.wifi_gallery:
        count += 1
    if plan.apple_live_photo:
        count += 1
    if plan.face_af_burst:
        count += 1
    if plan.melanin_lab:
        count += 1
    if plan.af_pro:
        count += 1
    if plan.usb_mic:
        count += 1
    if plan.qr_labs:
        count += 1
    if plan.srt_monitor:
        count += 1
    if plan.anamorphic_ibis:
        count += 1
    if plan.tc_jamsync:
        count += 1
    if plan.freed_vp:
        count += 1
    if plan.midi_fiz:
        count += 1
    if plan.instax_print:
        count += 1
    if plan.unlock_lang or plan.force_english:
        count += 1
    if plan.unfilter_lens:
        count += 1
    if plan.arcade:
        count += 1

    return count


def plan_warnings(plan: SuitePlan) -> list[str]:
    """Pure, non-fatal advisories (never block a run). Mirrors apply_a7cii_suite.py WARNING lines."""
    warnings: list[str] = []
    if plan.mode not in MODES_BY_ID or plan.mode == "shutter-only":
        return warnings
    if "fx3" in plan.disabled_modules and "film_rolls" not in plan.disabled_modules:
        warnings.append(
            "WARNING: --no-fx3 without --no-film-rolls: film rolls' FL2/FL3 slots are unreachable from "
            "the Creative Look menu (FL2/FL3 rows are unlocked by fx3_pack_c2_v3); the other 4 slots still work."
        )
    if "play57proxy" in plan.disabled_modules and plan.mode in HIGH_RES_MODES:
        warnings.append(
            f"WARNING: --no-play57proxy with --mode {plan.mode} disables instant >4K proxy playback redirect."
        )
    proxy_auto = "proxy_autogate" not in plan.disabled_modules
    p_lead = (
        "INFO: Smart Proxy Auto-Gate active (auto-mutes Proxy on incompatible high-FPS / 2CORE modes) — "
        if proxy_auto
        else "WARNING: Set Movie -> Proxy Recording = Off before recording — "
    )
    if plan.lab_scope120p:
        warnings.append(f"{p_lead}XAVC S HD 120p/100p CinemaScope (2CORE_ESRAM_SPEED).")
    if plan.lab_og1080_hfr:
        warnings.append(f"{p_lead}1080p 3:2 Open Gate HFR (50p/59.94p/100p PAL).")
    if plan.lab_og1080_120p:
        warnings.append(f"{p_lead}Wave 32 1080p 3:2 @ 119.88p/100p.")
    if plan.lab_gate3_pal50:
        warnings.append(f"{p_lead}Gate 3 Mode B PAL 50p 12-bit 2.40:1 CinemaScope.")
    if plan.highfps_scope or plan.lab_pal50_ff:
        warnings.append(f"{p_lead}high-FPS CinemaScope Lab modes.")
    if plan.lab_allfps:
        warnings.append(f"{p_lead}Wave 30 Unified All-FPS 3:2 Open Gate (24p/25p + 29.97p + 50p/59.94p 4K 3:2 + 100p/119.88p 1080p 3:2).")
    if plan.lab_scope30p_12b:
        warnings.append(f"{p_lead}--lab-scope30p-12b Gate 3 30-block V-ROI (bench verification mode).")
    if plan.lab_6k30p_scope:
        warnings.append(f"{p_lead}Wave 31 6K (5760x2400) 12-Bit 2.40:1 CinemaScope @ 29.97p (V60/V90 SD recommended).")
    if plan.lab_sq240p:
        warnings.append(f"{p_lead}Wave 32 239.76p 10x / 200p 8x V-ROI S&Q Slow-Mo (0 overclock).")
    if plan.lab_58k_50p:
        warnings.append(f"{p_lead}Wave 35 5760x2400 12-bit unbinned PAL 50p (18.942 ms) + FF 3.5K Oversampled 1080p 50/59.94p (10-bit 4:2:2).")
    if plan.bt_a2dp:
        warnings.append(
            "INFO: --bt-a2dp enables Wireless Bluetooth A2DP Headphone Monitoring (48 kHz stereo SBC via libbsa.so + shared BTAB tap, 0 NAND/NVRAM)."
        )
    if plan.bt_earbud_mic:
        warnings.append(
            "INFO: --bt-earbud-mic enables Direct Bluetooth Earbuds HFP/mSBC 16 kHz -> 48 kHz Wireless Mic + BTAB ring (0 NAND/NVRAM)."
        )
    if plan.field_triggers:
        warnings.append("INFO: --field-triggers enables Optical Motion & Acoustic Clap/Snap Field Triggers (0 NAND/NVRAM).")
    if plan.vintage_lens:
        warnings.append("INFO: --vintage-lens enables Vintage Manual Lens Profiles (SD LENSES.CFG + IBIS focal + Focus Assist, 0 NAND/NVRAM).")
    if plan.wifi_gallery:
        warnings.append("INFO: --wifi-gallery enables In-Camera Wi-Fi Instant Photo Gallery & Web Server (read-only SD, 0 NAND/NVRAM).")
    if plan.apple_live_photo:
        warnings.append("INFO: --apple-live-photo enables Live Photos (3 s MJPEG QuickTime .MOV + UUID JPEG on SD, 0 NAND/NVRAM).")
    if plan.face_af_burst:
        warnings.append("INFO: --face-af-burst enables Face-Only Video AF Hold + Smart Burst Buffer Throttle & Gauge (0 NAND/NVRAM).")
    if plan.melanin_lab:
        warnings.append("INFO: --melanin-lab enables Real-Tone Melanin Cinema Lab: MST 1-10 False Color + 4 Spectral MLUTs + Spot Meter (0 NAND/NVRAM).")
    if plan.af_pro:
        warnings.append("INFO: --af-pro enables AF Pro & Melanin-Safe Face AE Tuning + Dual-Read Lock Telemetry (0 NAND/NVRAM).")
    if plan.usb_mic:
        warnings.append("INFO: --usb-mic enables Direct USB-C UAC2 Microphone Input into 48 kHz BTAB ring (0 NAND/NVRAM).")
    if plan.qr_labs:
        warnings.append("INFO: --qr-labs enables Optical QR Labs Config, Sub-Frame Timecode Sync & Crew QR Renderer (0 NAND/NVRAM).")
    if plan.srt_monitor:
        warnings.append("INFO: --srt-monitor enables Wi-Fi Director Monitor (AES-128 SRT + PIN-locked HTTP MJPEG, 0 NAND/NVRAM).")
    if plan.anamorphic_ibis:
        warnings.append("INFO: --anamorphic-ibis enables True Anamorphic IBIS Axis Scaling (1.33x-2.0x + 90-deg Vertiscope auto-swap, 0 NAND/NVRAM).")
    if plan.tc_jamsync:
        warnings.append("INFO: --tc-jamsync enables Dual-Mode Studio Timecode Jam-Sync (2s 3.5 mm SMPTE 12M LTC jam-and-unplug -> native tmcd track + LAN UDP :9042 TCJ1 beacon + TOD RTC, 0 NAND/NVRAM).")
    if plan.freed_vp:
        warnings.append("INFO: --freed-vp enables Native FreeD D1 60 Hz Virtual Production UDP stream (RFC1918 LAN; 2-axis 1-deg integer IMU + E-mount/vintage lens telemetry) + REC-stop SMPTE RIS camdkit JSON sidecars (0 NAND/NVRAM).")
    if plan.midi_fiz:
        warnings.append("INFO: --midi-fiz enables Zero-Motor USB-C MIDI / HID Cinema FIZ (on-demand signed Ver. 2.01 snd-usbmidi-lib.ko + usbhid.ko -> motorless E-mount Focus Pull, Iris, ISO, Shutter, A-B stops & REC, 0 NAND/NVRAM).")
    if plan.instax_print:
        warnings.append("INFO: --instax-print enables Direct Bluetooth Instax Link Instant Printing (Mini / Square / Wide) via native Ver. 2.01 libbsa.so BLE GATT Client + pure-integer .JPG/.ARW encoder + 0-film Dry-Run (0 NAND/NVRAM).")
    if plan.force_english:
        warnings.append(
            "INFO: --force-english unlocks all 34 built-in Ver. 2.01 UI languages & switches active UI to English strictly in volatile RAM (0 NAND/NVRAM)."
        )
    elif plan.unlock_lang:
        warnings.append(
            "INFO: --unlock-lang unlocks all 34 built-in Ver. 2.01 UI languages in Setup -> Language strictly in volatile RAM (0 NAND/NVRAM)."
        )
    return warnings


def build_cli_args(
    plan: SuitePlan,
    action: str = "selftest",
    *,
    use_putback_last: bool = False,
    recovery_nonce: str | None = None,
) -> list[str]:
    """Build strictly allowlisted argv flags for tools/apply_a7cii_suite.py.

    Raises ValueError if plan, action, or recovery_nonce fails validation.
    """
    if action not in ALLOWED_ACTIONS:
        raise ValueError(f"Invalid action '{action}'. Allowed: {', '.join(sorted(ALLOWED_ACTIONS))}.")
    if use_putback_last and action not in ("putback", "putback-selftest"):
        raise ValueError("use_putback_last is only valid with action 'putback' or 'putback-selftest'.")
    if recovery_nonce is not None:
        if action != "putback":
            raise ValueError("recovery_nonce is only valid with live action 'putback'.")
        if not isinstance(recovery_nonce, str) or not RECOVERY_NONCE_RE.fullmatch(recovery_nonce):
            raise ValueError("recovery_nonce must be 16..64 lowercase hexadecimal characters.")

    errors = validate_plan(plan)
    if errors:
        raise ValueError("; ".join(errors))

    if use_putback_last:
        argv_last: list[str] = ["--putback-last", "--go" if action == "putback" else "--selftest"]
        if recovery_nonce is not None:
            argv_last.extend(["--recovery-nonce", recovery_nonce])
        return argv_last

    argv: list[str] = ["--mode", plan.mode]
    spec = MODES_BY_ID[plan.mode]
    standalone_lab = (
        plan.highfps_scope
        or plan.lab_allfps
        or plan.lab_scope120p
        or plan.lab_og1080_hfr
        or plan.lab_og1080_120p
        or plan.lab_gate3_pal50
        or plan.lab_og30p_4k
        or plan.lab_scope30p_12b
        or plan.lab_6k30p_scope
        or plan.lab_sq240p
        or plan.lab_58k_50p
    )

    if plan.pal and not spec.pal_only:
        argv.append("--pal")
    if plan.hevc25:
        argv.append("--hevc25")
    if plan.hevc30:
        argv.append("--hevc30")
    if plan.pro_bitrate:
        argv.append("--pro-bitrate")
    if plan.si:
        argv.append("--si")
    if plan.si_hevc:
        argv.append("--si-hevc")
    if plan.legacy_4k:
        argv.append("--legacy-4k")
    if plan.precap:
        argv.append("--precap")
    if plan.no_ff60p and plan.mode != "shutter-only":
        argv.append("--no-ff60p")
    if plan.highfps_scope:
        argv.append("--highfps-scope")
    if plan.lab_allfps:
        argv.append("--lab-allfps")
    if plan.lab_scope120p:
        argv.append("--lab-scope120p")
    if plan.lab_og1080_hfr:
        argv.append("--lab-og1080-hfr")
    if plan.lab_og1080_120p:
        argv.append("--lab-og1080-120p")
    if plan.lab_gate3_pal50:
        argv.append("--lab-gate3-pal50")
    if plan.lab_og30p_4k:
        argv.append("--lab-og30p-4k")
    if plan.lab_scope30p_12b:
        argv.append("--lab-scope30p-12b")
    if plan.lab_6k30p_scope:
        argv.append("--lab-6k30p-scope")
    if plan.lab_sq240p:
        argv.append("--lab-sq240p")
    if plan.lab_58k_50p:
        argv.append("--lab-58k-50p")
    if plan.lab_pal50_ff:
        argv.append("--lab-pal50-ff")
    if plan.lab_ff60p:
        argv.append("--lab-ff60p")
    if plan.lab_ff60p_2f:
        argv.append("--lab-ff60p-2f")
    if plan.lab_ff60p_og32:
        argv.append("--lab-ff60p-og32")
    if plan.lab_ff60p_baseline:
        argv.append("--lab-ff60p-baseline")

    if plan.mode != "shutter-only":
        for mod in MODULE_TOGGLES:
            if mod.open_gate_only and not spec.open_gate:
                if not (
                    (standalone_lab and mod.key in ("play2560", "play_cinema"))
                    or ((plan.lab_6k30p_scope or plan.lab_58k_50p) and mod.key == "play57proxy")
                ):
                    continue
            if mod.key in plan.disabled_modules:
                argv.append(mod.cli_flag)
        if plan.imola_master:
            argv.append("--imola-master")
        elif plan.tune_grain:
            argv.append("--tune-grain")
        if plan.bt_mic:
            argv.append("--bt-mic")
        if plan.bt_a2dp:
            argv.append("--bt-a2dp")
        if plan.bt_earbud_mic:
            argv.append("--bt-earbud-mic")
        if plan.field_triggers:
            argv.append("--field-triggers")
        if plan.vintage_lens:
            argv.append("--vintage-lens")
        if plan.wifi_gallery:
            argv.append("--wifi-gallery")
        if plan.apple_live_photo:
            argv.append("--apple-live-photo")
        if plan.face_af_burst:
            argv.append("--face-af-burst")
        if plan.melanin_lab:
            argv.append("--melanin-lab")
        if plan.af_pro:
            argv.append("--af-pro")
        if plan.usb_mic:
            argv.append("--usb-mic")
        if plan.qr_labs:
            argv.append("--qr-labs")
        if plan.srt_monitor:
            argv.append("--srt-monitor")
        if plan.anamorphic_ibis:
            argv.append("--anamorphic-ibis")
        if plan.tc_jamsync:
            argv.append("--tc-jamsync")
        if plan.freed_vp:
            argv.append("--freed-vp")
        if plan.midi_fiz:
            argv.append("--midi-fiz")
        if plan.instax_print:
            argv.append("--instax-print")
        if plan.af_spot:
            argv.append("--af-spot")
        if plan.force_english:
            argv.append("--force-english")
        elif plan.unlock_lang:
            argv.append("--unlock-lang")
        if plan.unfilter_lens:
            argv.append("--unfilter-lens")
        if plan.arcade:
            argv.append("--arcade")
        if not plan.wake_heal:
            argv.append("--no-wake-heal")

    if plan.clear_result:
        argv.extend(["--clear-result", plan.clear_result.lower()])
    if plan.remove_library:
        argv.extend(["--remove-library", plan.remove_library.lower()])

    if action == "selftest":
        argv.append("--selftest")
    elif action == "go":
        argv.append("--go")
    elif action == "putback":
        argv.extend(["--putback", "--go"])
        if recovery_nonce is not None:
            argv.extend(["--recovery-nonce", recovery_nonce])
    elif action == "putback-selftest":
        argv.extend(["--putback", "--selftest"])

    return argv


def build_putback_cli_args(
    plan: SuitePlan,
    *,
    live: bool = False,
    use_putback_last: bool = False,
    recovery_nonce: str | None = None,
) -> list[str]:
    """Build allowlisted Safe Put-Back CLI args (--putback-last --go or --putback --selftest/--go)."""
    if live:
        if recovery_nonce is None:
            raise ValueError("Live put-back requires a per-run recovery_nonce.")
        return build_cli_args(
            plan,
            action="putback",
            use_putback_last=use_putback_last,
            recovery_nonce=recovery_nonce,
        )
    if recovery_nonce is not None:
        raise ValueError("recovery_nonce must not be supplied for offline put-back selftest.")
    return build_cli_args(
        plan,
        action="putback-selftest",
        use_putback_last=use_putback_last,
    )


def plan_from_dict(payload: Mapping[str, Any]) -> tuple[SuitePlan | None, str | None, list[str]]:
    """Parse and strictly type-check an untrusted JSON request dict (used by Bridge & GUI).

    Rejects unexpected keys and wrong types so untrusted input cannot smuggle flags.
    """
    allowed_keys = {
        "mode",
        "pal",
        "hevc25",
        "hevc30",
        "pro_bitrate",
        "si",
        "si_hevc",
        "legacy_4k",
        "precap",
        "wake_heal",
        "imola_master",
        "tune_grain",
        "bt_mic",
        "bt_a2dp",
        "bt_earbud_mic",
        "field_triggers",
        "vintage_lens",
        "wifi_gallery",
        "apple_live_photo",
        "face_af_burst",
        "melanin_lab",
        "af_pro",
        "usb_mic",
        "qr_labs",
        "srt_monitor",
        "anamorphic_ibis",
        "tc_jamsync",
        "freed_vp",
        "midi_fiz",
        "instax_print",
        "af_spot",
        "no_ff60p",
        "highfps_scope",
        "lab_pal50_ff",
        "lab_ff60p",
        "lab_ff60p_2f",
        "lab_ff60p_og32",
        "lab_ff60p_baseline",
        "lab_allfps",
        "lab_og1080_hfr",
        "lab_og1080_120p",
        "lab_gate3_pal50",
        "lab_scope120p",
        "lab_og30p_4k",
        "lab_scope30p_12b",
        "lab_6k30p_scope",
        "lab_sq240p",
        "lab_58k_50p",
        "unlock_lang",
        "force_english",
        "unfilter_lens",
        "arcade",
        "disabled_modules",
        "clear_result",
        "remove_library",
        "action",
    }
    if not isinstance(payload, Mapping):
        return None, None, ["Request payload must be a JSON object."]

    extra_keys = sorted(str(k) for k in payload.keys() if k not in allowed_keys)
    if extra_keys:
        return None, None, [f"Unexpected field(s): {', '.join(extra_keys)}."]

    mode = payload.get("mode", "multi")
    if not isinstance(mode, str):
        return None, None, ["Field 'mode' must be a string."]

    action = payload.get("action", "selftest")
    if not isinstance(action, str) or action not in ALLOWED_ACTIONS:
        return None, None, [f"Field 'action' must be one of: {', '.join(sorted(ALLOWED_ACTIONS))}."]

    bool_defaults: dict[str, bool] = {
        "pal": False,
        "hevc25": False,
        "hevc30": False,
        "pro_bitrate": False,
        "si": False,
        "si_hevc": False,
        "legacy_4k": False,
        "precap": False,
        "wake_heal": True,
        "imola_master": False,
        "tune_grain": False,
        "bt_mic": False,
        "bt_a2dp": False,
        "bt_earbud_mic": False,
        "field_triggers": False,
        "vintage_lens": False,
        "wifi_gallery": False,
        "apple_live_photo": False,
        "face_af_burst": False,
        "melanin_lab": False,
        "af_pro": False,
        "usb_mic": False,
        "qr_labs": False,
        "srt_monitor": False,
        "anamorphic_ibis": False,
        "tc_jamsync": False,
        "freed_vp": False,
        "midi_fiz": False,
        "instax_print": False,
        "af_spot": False,
        "no_ff60p": False,
        "highfps_scope": False,
        "lab_pal50_ff": False,
        "lab_ff60p": False,
        "lab_ff60p_2f": False,
        "lab_ff60p_og32": False,
        "lab_ff60p_baseline": False,
        "lab_allfps": False,
        "lab_og1080_hfr": False,
        "lab_og1080_120p": False,
        "lab_gate3_pal50": False,
        "lab_scope120p": False,
        "lab_og30p_4k": False,
        "lab_scope30p_12b": False,
        "lab_6k30p_scope": False,
        "lab_sq240p": False,
        "lab_58k_50p": False,
        "unlock_lang": False,
        "force_english": False,
        "unfilter_lens": False,
        "arcade": False,
    }
    bool_vals: dict[str, bool] = {}
    for bf, default_val in bool_defaults.items():
        val = payload.get(bf, default_val)
        if not isinstance(val, bool):
            return None, None, [f"Field '{bf}' must be a boolean."]
        bool_vals[bf] = val

    raw_disabled = payload.get("disabled_modules", [])
    if not isinstance(raw_disabled, list) or not all(isinstance(item, str) for item in raw_disabled):
        return None, None, ["Field 'disabled_modules' must be a list of strings."]

    clear_result = payload.get("clear_result", None)
    if clear_result is not None:
        if not isinstance(clear_result, str):
            return None, None, ["Field 'clear_result' must be a 64-character hex string or null."]
        clear_result = clear_result.strip() or None

    remove_library = payload.get("remove_library", None)
    if remove_library is not None:
        if not isinstance(remove_library, str):
            return None, None, ["Field 'remove_library' must be a 64-character hex string or null."]
        remove_library = remove_library.strip() or None

    plan = SuitePlan(
        mode=mode,
        pal=bool_vals["pal"],
        hevc25=bool_vals["hevc25"],
        hevc30=bool_vals["hevc30"],
        pro_bitrate=bool_vals["pro_bitrate"],
        si=bool_vals["si"],
        si_hevc=bool_vals["si_hevc"],
        legacy_4k=bool_vals["legacy_4k"],
        precap=bool_vals["precap"],
        wake_heal=bool_vals["wake_heal"],
        imola_master=bool_vals["imola_master"],
        tune_grain=bool_vals["tune_grain"],
        bt_mic=bool_vals["bt_mic"],
        bt_a2dp=bool_vals["bt_a2dp"],
        bt_earbud_mic=bool_vals["bt_earbud_mic"],
        field_triggers=bool_vals["field_triggers"],
        vintage_lens=bool_vals["vintage_lens"],
        wifi_gallery=bool_vals["wifi_gallery"],
        apple_live_photo=bool_vals["apple_live_photo"],
        face_af_burst=bool_vals["face_af_burst"],
        melanin_lab=bool_vals["melanin_lab"],
        af_pro=bool_vals["af_pro"],
        usb_mic=bool_vals["usb_mic"],
        qr_labs=bool_vals["qr_labs"],
        srt_monitor=bool_vals["srt_monitor"],
        anamorphic_ibis=bool_vals["anamorphic_ibis"],
        tc_jamsync=bool_vals["tc_jamsync"],
        freed_vp=bool_vals["freed_vp"],
        midi_fiz=bool_vals["midi_fiz"],
        instax_print=bool_vals["instax_print"],
        af_spot=bool_vals["af_spot"],
        no_ff60p=bool_vals["no_ff60p"],
        highfps_scope=bool_vals["highfps_scope"],
        lab_pal50_ff=bool_vals["lab_pal50_ff"],
        lab_ff60p=bool_vals["lab_ff60p"],
        lab_ff60p_2f=bool_vals["lab_ff60p_2f"],
        lab_ff60p_og32=bool_vals["lab_ff60p_og32"],
        lab_ff60p_baseline=bool_vals["lab_ff60p_baseline"],
        lab_allfps=bool_vals["lab_allfps"],
        lab_og1080_hfr=bool_vals["lab_og1080_hfr"],
        lab_og1080_120p=bool_vals["lab_og1080_120p"],
        lab_gate3_pal50=bool_vals["lab_gate3_pal50"],
        lab_scope120p=bool_vals["lab_scope120p"],
        lab_og30p_4k=bool_vals["lab_og30p_4k"],
        lab_scope30p_12b=bool_vals["lab_scope30p_12b"],
        lab_6k30p_scope=bool_vals["lab_6k30p_scope"],
        lab_sq240p=bool_vals["lab_sq240p"],
        lab_58k_50p=bool_vals["lab_58k_50p"],
        unlock_lang=bool_vals["unlock_lang"],
        force_english=bool_vals["force_english"],
        unfilter_lens=bool_vals["unfilter_lens"],
        arcade=bool_vals["arcade"],
        disabled_modules=frozenset(raw_disabled),
        clear_result=clear_result,
        remove_library=remove_library,
    )
    errors = validate_plan(plan)
    if errors:
        return None, None, errors
    return plan, action, []


# ---------------------------------------------------------------------------
# Progress line parser (pure)
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class ProgressUpdate:
    step: int | None = None
    total_steps: int | None = None
    label: str | None = None
    phase: str | None = None  # "plan" | "offline" | "live" | "done" | "error"


def parse_progress_line(line: str) -> ProgressUpdate | None:
    """Extract structured progress from apply_a7cii_suite.py / one_session.py stdout."""
    stripped = line.strip()
    if not stripped:
        return None

    m = PLAN_RE.search(stripped)
    if m:
        return ProgressUpdate(step=0, total_steps=int(m.group(1)), label=stripped, phase="plan")

    m = STEP_OF_RE.search(stripped)
    if m:
        return ProgressUpdate(
            step=int(m.group(1)),
            total_steps=int(m.group(2)),
            label=m.group(3).strip(),
            phase="live",
        )

    m = OFFLINE_PASS_RE.match(stripped)
    if m:
        return ProgressUpdate(label=f"Verified offline: {m.group(1).strip()}", phase="offline")

    m = APPLIED_PASS_RE.match(stripped)
    if m:
        n = int(m.group(1))
        return ProgressUpdate(step=n, total_steps=n, label=stripped, phase="done")

    m = SELFTEST_PASS_RE.match(stripped)
    if m:
        n = int(m.group(1))
        return ProgressUpdate(step=n, total_steps=n, label=stripped, phase="done")

    if stripped.startswith("STOPPED") or stripped.startswith("STOP:") or stripped.startswith("FAIL "):
        return ProgressUpdate(label=stripped, phase="error")

    return None


# ---------------------------------------------------------------------------
# Cross-platform Sony USB camera detection (pure parsers + thin OS shell)
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class DetectedCamera:
    vid: int
    pid: int
    state: str  # "mass_storage" | "service_mode" | "stuck_service" | "other_sony"
    label: str
    driver: str
    disks: tuple[str, ...] = ()
    masked_id: str = ""

    @property
    def vid_pid(self) -> str:
        return f"{self.vid:04X}:{self.pid:04X}"

    def to_dict(self) -> dict[str, Any]:
        return {
            "vid": f"0x{self.vid:04X}",
            "pid": f"0x{self.pid:04X}",
            "vid_pid": self.vid_pid,
            "state": self.state,
            "label": self.label,
            "driver": self.driver,
            "disks": list(self.disks),
            "masked_id": self.masked_id,
        }


def _mask_serial_segment(seg: str) -> str:
    s = seg.strip()
    if not s:
        return "***"
    if len(s) > 4:
        return "***" + s[-2:]
    return "***"


def mask_device_id(raw_id: str) -> str:
    """Keep VID/PID prefix while ALWAYS redacting short or non-backslash serial segments."""
    if not raw_id:
        return ""
    text = raw_id.strip()
    if not text:
        return ""
    if "#" in text:
        # Windows SetupAPI device interface paths: \\?\usb#vid_054c&pid_0e8a#<serial>#{guid}
        segs = text.split("#")
        if len(segs) >= 3:
            segs[2] = _mask_serial_segment(segs[2])
            return "#".join(segs)
        segs[-1] = _mask_serial_segment(segs[-1])
        return "#".join(segs)
    if "\\" in text:
        parts = text.split("\\")
        if len(parts) >= 3:
            parts[-1] = _mask_serial_segment(parts[-1])
            return "\\".join(parts)
        parts[-1] = _mask_serial_segment(parts[-1])
        return "\\".join(parts)
    if "/" in text:
        parts = text.split("/")
        parts[-1] = _mask_serial_segment(parts[-1])
        return "/".join(parts)
    return _mask_serial_segment(text)


def classify_sony_pid(pid: int, name: str | None = None) -> tuple[str, str]:
    if pid == A7CII_MSC_PID:
        return "mass_storage", "Sony a7C II — Mass Storage (054C:0E8A)"
    if pid in SONY_SERVICE_PIDS:
        return "service_mode", f"Sony Camera — Service Mode (054C:{pid:04X})"
    if pid == SONY_STUCK_SERVICE_PID:
        return (
            "stuck_service",
            "Sony Camera — Stuck Service Mode (054C:096F; pull battery 10–15s to reset)",
        )
    suffix = f" ({name})" if name else ""
    return "other_sony", f"Sony USB Device 054C:{pid:04X}{suffix}"


def parse_windows_pnp_json(raw_json: str) -> list[DetectedCamera]:
    """Parse JSON from Win32_PnPEntity query into masked DetectedCamera entries."""
    text = raw_json.strip()
    if not text:
        return []
    parsed = json.loads(text)
    rows = [parsed] if isinstance(parsed, dict) else list(parsed)
    found: list[DetectedCamera] = []
    seen_keys: set[tuple[int, str]] = set()
    for row in rows:
        pnp_id = str(row.get("PNPDeviceID") or "")
        m = re.search(r"VID_054C&PID_([0-9A-Fa-f]{4})", pnp_id, re.IGNORECASE)
        if not m:
            continue
        pid = int(m.group(1), 16)
        service = str(row.get("Service") or "unassigned")
        key = (pid, service.lower())
        if key in seen_keys:
            continue
        seen_keys.add(key)
        state, label = classify_sony_pid(pid, row.get("Name"))
        found.append(
            DetectedCamera(
                vid=SONY_VID,
                pid=pid,
                state=state,
                label=label,
                driver=service,
                masked_id=mask_device_id(pnp_id),
            )
        )
    return found


def _walk_ioreg(node: Mapping[str, Any]) -> Iterable[Mapping[str, Any]]:
    yield node
    for child in node.get("IORegistryEntryChildren", []) or ():
        if isinstance(child, Mapping):
            yield from _walk_ioreg(child)


def parse_macos_ioreg_plist(raw_xml: bytes) -> list[DetectedCamera]:
    """Parse `ioreg -a -r -c IOUSBHostDevice -l` plist output into DetectedCamera entries."""
    if not raw_xml.strip():
        return []
    tops = plistlib.loads(raw_xml)
    if not isinstance(tops, list):
        return []
    found: list[DetectedCamera] = []
    for top in tops:
        if not isinstance(top, Mapping):
            continue
        for node in _walk_ioreg(top):
            if node.get("IOObjectClass") != "IOUSBHostDevice" or node.get("idVendor") != SONY_VID:
                continue
            pid = int(node.get("idProduct", 0))
            interfaces = [
                c for c in (node.get("IORegistryEntryChildren") or ())
                if isinstance(c, Mapping) and c.get("IOObjectClass") == "IOUSBHostInterface"
            ]
            drivers = [
                str(d.get("IOObjectClass"))
                for iface in interfaces
                for d in (iface.get("IORegistryEntryChildren") or ())
                if isinstance(d, Mapping) and d.get("IOObjectClass")
            ]
            disks = sorted({
                str(n["BSD Name"])
                for n in _walk_ioreg(node)
                if n.get("IOObjectClass") == "IOMedia" and n.get("Whole") and n.get("BSD Name")
            })
            state, label = classify_sony_pid(pid, node.get("USB Product Name"))
            found.append(
                DetectedCamera(
                    vid=SONY_VID,
                    pid=pid,
                    state=state,
                    label=label,
                    driver=",".join(dict.fromkeys(drivers)) or "none",
                    disks=tuple(disks),
                    masked_id=f"USB 054C:{pid:04X}",
                )
            )
    return found


def win_no_window_subprocess_kwargs(platform_name: str | None = None) -> dict[str, Any]:
    """Suppress flashing console windows when windowed Windows .exe spawns background tools."""
    plat = platform_name if platform_name is not None else sys.platform
    if plat != "win32" or os.name != "nt":
        return {}
    kwargs: dict[str, Any] = {}
    create_no_window = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    if create_no_window:
        kwargs["creationflags"] = create_no_window
    si_cls = getattr(subprocess, "STARTUPINFO", None)
    if si_cls is not None:
        si = si_cls()
        si.dwFlags |= getattr(subprocess, "STARTF_USESHOWWINDOW", 0)
        si.wShowWindow = getattr(subprocess, "SW_HIDE", 0)
        kwargs["startupinfo"] = si
    return kwargs


def _detect_windows_setupapi() -> list[DetectedCamera]:
    """Zero-subprocess native Win32 SetupAPI USB enumeration (0 console/PowerShell spawns)."""
    import ctypes
    from ctypes import wintypes

    setupapi = ctypes.WinDLL("setupapi", use_last_error=True)
    DIGCF_PRESENT = 0x00000002
    DIGCF_ALLCLASSES = 0x00000004
    SPDRP_DEVICEDESC = 0x00000000
    SPDRP_SERVICE = 0x00000004
    SPDRP_FRIENDLYNAME = 0x0000000C
    INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

    class _SP_DEVINFO_DATA(ctypes.Structure):
        _fields_ = [
            ("cbSize", wintypes.DWORD),
            ("ClassGuid", ctypes.c_byte * 16),
            ("DevInst", wintypes.DWORD),
            ("Reserved", ctypes.c_void_p),
        ]

    setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR, wintypes.HWND, wintypes.DWORD]
    setupapi.SetupDiGetClassDevsW.restype = ctypes.c_void_p
    setupapi.SetupDiEnumDeviceInfo.argtypes = [ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(_SP_DEVINFO_DATA)]
    setupapi.SetupDiEnumDeviceInfo.restype = wintypes.BOOL
    setupapi.SetupDiGetDeviceInstanceIdW.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(_SP_DEVINFO_DATA),
        wintypes.LPWSTR,
        wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD),
    ]
    setupapi.SetupDiGetDeviceInstanceIdW.restype = wintypes.BOOL
    setupapi.SetupDiGetDeviceRegistryPropertyW.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(_SP_DEVINFO_DATA),
        wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD),
        ctypes.c_void_p,
        wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD),
    ]
    setupapi.SetupDiGetDeviceRegistryPropertyW.restype = wintypes.BOOL
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
    setupapi.SetupDiDestroyDeviceInfoList.restype = wintypes.BOOL

    def _get_prop(hdev: Any, devinfo: _SP_DEVINFO_DATA, prop: int) -> str:
        buf = ctypes.create_unicode_buffer(512)
        req = wintypes.DWORD(0)
        if setupapi.SetupDiGetDeviceRegistryPropertyW(
            hdev, ctypes.byref(devinfo), prop, None, buf, ctypes.sizeof(buf), ctypes.byref(req)
        ):
            return buf.value
        return ""

    hdev = setupapi.SetupDiGetClassDevsW(None, "USB", None, DIGCF_PRESENT | DIGCF_ALLCLASSES)
    if not hdev or hdev == INVALID_HANDLE_VALUE:
        raise OSError(f"SetupDiGetClassDevsW failed (err={ctypes.get_last_error()})")

    rows: list[dict[str, str]] = []
    try:
        idx = 0
        devinfo = _SP_DEVINFO_DATA()
        devinfo.cbSize = ctypes.sizeof(_SP_DEVINFO_DATA)
        id_buf = ctypes.create_unicode_buffer(512)
        while setupapi.SetupDiEnumDeviceInfo(hdev, idx, ctypes.byref(devinfo)):
            idx += 1
            req = wintypes.DWORD(0)
            if setupapi.SetupDiGetDeviceInstanceIdW(hdev, ctypes.byref(devinfo), id_buf, len(id_buf), ctypes.byref(req)):
                inst = id_buf.value
                if "VID_054C" in inst.upper():
                    name = _get_prop(hdev, devinfo, SPDRP_FRIENDLYNAME) or _get_prop(hdev, devinfo, SPDRP_DEVICEDESC)
                    svc = _get_prop(hdev, devinfo, SPDRP_SERVICE)
                    rows.append({"PNPDeviceID": inst, "Name": name, "Service": svc})
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(hdev)
    return parse_windows_pnp_json(json.dumps(rows))


def detect_usb_cameras(
    platform_name: str | None = None,
    runner: Callable[..., subprocess.CompletedProcess[Any]] | None = None,
) -> tuple[list[DetectedCamera], str | None]:
    """Read-only cross-platform USB camera detector. Never opens or writes to USB."""
    plat = platform_name or sys.platform
    run = runner or subprocess.run

    try:
        if plat == "win32":
            if runner is None and os.name == "nt":
                try:
                    return _detect_windows_setupapi(), None
                except Exception:
                    pass
            cmd = [
                "powershell",
                "-NoProfile",
                "-NonInteractive",
                "-WindowStyle",
                "Hidden",
                "-Command",
                (
                    "Get-CimInstance Win32_PnPEntity | "
                    "Where-Object { $_.PNPDeviceID -match 'VID_054C' } | "
                    "Select-Object PNPDeviceID, Name, Service | ConvertTo-Json -Compress"
                ),
            ]
            extra = win_no_window_subprocess_kwargs(plat) if runner is None else {}
            res = run(cmd, capture_output=True, text=True, timeout=15, **extra)
            return parse_windows_pnp_json(res.stdout or ""), None

        if plat == "darwin":
            res = run(["ioreg", "-a", "-r", "-c", "IOUSBHostDevice", "-l"], capture_output=True, timeout=15)
            return parse_macos_ioreg_plist(res.stdout or b""), None

        if plat.startswith("linux"):
            return _detect_linux_sysfs(), None
    except Exception as exc:
        fallback = _detect_pyusb_fallback()
        if fallback is not None:
            return fallback, None
        return [], f"USB detection unavailable: {type(exc).__name__}"

    fallback = _detect_pyusb_fallback()
    return (fallback or []), None


def _detect_linux_sysfs(sysfs_usb: Path = Path("/sys/bus/usb/devices")) -> list[DetectedCamera]:
    if not sysfs_usb.is_dir():
        return []
    found: list[DetectedCamera] = []
    for entry in sorted(sysfs_usb.iterdir()):
        if ":" in entry.name:
            continue
        try:
            vid = int((entry / "idVendor").read_text(encoding="utf-8").strip(), 16)
            if vid != SONY_VID:
                continue
            pid = int((entry / "idProduct").read_text(encoding="utf-8").strip(), 16)
        except (OSError, ValueError):
            continue
        product = None
        try:
            product = (entry / "product").read_text(encoding="utf-8").strip()
        except OSError:
            pass
        drivers: list[str] = []
        for iface in sorted(sysfs_usb.iterdir()):
            if iface.name.startswith(entry.name + ":") and (iface / "driver").exists():
                drivers.append((iface / "driver").resolve().name)
        state, label = classify_sony_pid(pid, product)
        found.append(
            DetectedCamera(
                vid=SONY_VID,
                pid=pid,
                state=state,
                label=label,
                driver=",".join(dict.fromkeys(drivers)) or "none",
                masked_id=f"USB 054C:{pid:04X} at {entry.name}",
            )
        )
    return found


def _detect_pyusb_fallback() -> list[DetectedCamera] | None:
    try:
        import usb.core  # type: ignore[import-not-found]
    except Exception:
        return None
    try:
        devs = list(usb.core.find(find_all=True, idVendor=SONY_VID) or ())
    except Exception:
        return None
    found: list[DetectedCamera] = []
    for dev in devs:
        pid = int(getattr(dev, "idProduct", 0))
        state, label = classify_sony_pid(pid)
        found.append(
            DetectedCamera(
                vid=SONY_VID,
                pid=pid,
                state=state,
                label=label,
                driver="libusb",
                masked_id=f"USB 054C:{pid:04X}",
            )
        )
    return found


def _is_symlink_or_junction(path: Path) -> bool:
    """Return True if path is a POSIX symlink or Windows NTFS junction/reparse point."""
    try:
        if path.is_symlink():
            return True
        is_junc = getattr(os.path, "isjunction", None)
        if callable(is_junc) and is_junc(path):
            return True
        st = path.lstat()
        attrs = getattr(st, "st_file_attributes", 0)
        if attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
            return True
    except OSError:
        pass
    return False


def _has_symlink_between(path: Path, root: Path) -> bool:
    """Return True if root, path, or any component between them is a symlink/junction."""
    if _is_symlink_or_junction(root):
        return True
    try:
        rel = path.relative_to(root)
    except ValueError:
        return True
    cur = root
    for part in rel.parts:
        cur = cur / part
        if _is_symlink_or_junction(cur):
            return True
    return False


def script_supports_flag(script_path: Path | None, flag: str) -> bool:
    """Check whether a regular, non-symlink suite script declares `flag` without executing it."""
    if script_path is None or _is_symlink_or_junction(script_path) or not script_path.is_file():
        return False
    try:
        text = script_path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return False
    return f'"{flag}"' in text or f"'{flag}'" in text


def _reject_json_constant(token: str) -> Any:
    raise ValueError(f"Non-standard JSON constant not permitted: {token}")


def resolve_last_applied_suite_path(
    suite_script: Path | None,
    explicit: Path | None = None,
    env: Mapping[str, str] | None = None,
) -> Path | None:
    """Locate session-local windows/camera_private/last_applied_suite.json, rejecting symlinks/junctions."""
    if explicit is not None:
        p = Path(explicit)
        if _is_symlink_or_junction(p) or _is_symlink_or_junction(p.parent):
            return None
        if p.parent.name == "camera_private" and _is_symlink_or_junction(p.parent.parent):
            return None
        return p if p.is_file() else None

    env_map = os.environ if env is None else env
    candidates: list[Path] = []
    raw_up = (env_map.get("A7CII_UPSTREAM_DIR") or "").strip()
    if raw_up:
        candidates.append(Path(raw_up).expanduser())
    if suite_script is not None:
        repo_root = suite_script.parent.parent
        candidates.extend([
            repo_root / "a7cii-open-gate-test",
            repo_root / "tools" / "a7cii-open-gate-test",
            repo_root.parent / "a7cii-open-gate-kit-v1",
            repo_root.parent / "a7cii-open-gate-test",
        ])
    raw_mod = (env_map.get("A7CII_MOD_ROOT") or "").strip()
    if raw_mod:
        mod_root = Path(raw_mod).expanduser()
        candidates.extend([
            mod_root / "a7cii-open-gate-kit-v1",
            mod_root / "a7cii-open-gate-test",
        ])

    seen: set[Path] = set()
    for base in candidates:
        if _is_symlink_or_junction(base):
            continue
        if base.parent.name == "tools" and _is_symlink_or_junction(base.parent):
            continue
        try:
            resolved_base = base.resolve(strict=True)
        except OSError:
            continue
        if resolved_base in seen:
            continue
        seen.add(resolved_base)
        cand = base / "windows" / "camera_private" / "last_applied_suite.json"
        if _has_symlink_between(cand, base) or not cand.is_file():
            continue
        try:
            if not cand.resolve(strict=True).is_relative_to(resolved_base):
                continue
        except OSError:
            continue
        return cand
    return None


def validate_last_applied_suite_data(data: Any) -> dict[str, Any] | None:
    """Validate last_applied_suite.json schema: non-empty list of valid [level, design(, sha256)] with no duplicates."""
    if not isinstance(data, dict):
        return None
    if "mode" in data:
        mode = data.get("mode")
        if not isinstance(mode, str) or not mode.strip():
            return None
    if "family" in data:
        family = data.get("family")
        if family not in ("NTSC", "PAL"):
            return None
    steps = data.get("steps")
    if not isinstance(steps, list) or not (1 <= len(steps) <= MAX_LAST_APPLIED_STEPS):
        return None
    seen_pairs: set[tuple[int, str]] = set()
    seen_designs: set[str] = set()
    for item in steps:
        if not isinstance(item, (list, tuple)) or len(item) not in (2, 3):
            return None
        lv = item[0]
        design = item[1]
        if isinstance(lv, bool) or not isinstance(lv, int) or lv not in PUTBACK_APPLY_LEVELS:
            return None
        if not isinstance(design, str) or not DESIGN_NAME_RE.fullmatch(design):
            return None
        if len(item) == 3:
            sha = item[2]
            if not isinstance(sha, str) or not HEX64_RE.fullmatch(sha):
                return None
        pair = (lv, design)
        if pair in seen_pairs or design in seen_designs:
            return None
        seen_pairs.add(pair)
        seen_designs.add(design)
    return data


def load_last_applied_suite(path: Path | None, root: Path | None = None) -> dict[str, Any] | None:
    """Safely load & schema-validate last_applied_suite.json (rejects symlinks/junctions & oversized files)."""
    if path is None:
        return None
    p = Path(path)
    if root is not None:
        if _has_symlink_between(p, Path(root)):
            return None
    else:
        if _is_symlink_or_junction(p) or _is_symlink_or_junction(p.parent):
            return None
        if p.parent.name == "camera_private" and _is_symlink_or_junction(p.parent.parent):
            return None
    if not p.is_file():
        return None
    try:
        with p.open("rb") as fh:
            raw = fh.read(MAX_LAST_APPLIED_BYTES + 1)
    except OSError:
        return None
    if len(raw) > MAX_LAST_APPLIED_BYTES:
        return None
    try:
        data = json.loads(raw.decode("utf-8"), parse_constant=_reject_json_constant)
    except (UnicodeDecodeError, json.JSONDecodeError, ValueError):
        return None
    return validate_last_applied_suite_data(data)


def generate_recovery_nonce() -> str:
    """Generate a 128-bit cryptographic hex nonce binding a live put-back invocation to its proof."""
    return secrets.token_hex(16)


def is_recovery_restored_line(line: str, expected_nonce: str | None) -> bool:
    """Return True ONLY on exact line-anchored `RECOVERY_VERIFIED: RESTORED [nonce=<expected_nonce>]`."""
    if not expected_nonce or not RECOVERY_NONCE_RE.fullmatch(expected_nonce):
        return False
    m = RECOVERY_RESTORED_LINE_RE.fullmatch(line.rstrip("\r\n"))
    if not m:
        return False
    return hmac.compare_digest(m.group(1), expected_nonce)


def is_recovery_unverified_line(line: str) -> bool:
    """Return True if ANY case-insensitive `RECOVERY_STATUS: UNVERIFIED` substring appears in `line`."""
    return "recovery_status: unverified" in line.lower()


@dataclass
class PutbackProofTracker:
    """Sticky per-run put-back proof tracker immune to log truncation or ring-buffer eviction."""

    expected_nonce: str | None
    saw_restored: bool = False
    saw_unverified: bool = False

    def observe_line(self, line: str) -> None:
        if is_recovery_unverified_line(line):
            self.saw_unverified = True
        if self.expected_nonce and is_recovery_restored_line(line, self.expected_nonce):
            self.saw_restored = True

    def is_verified(self, *, exit_code: int = 0, cancelled: bool = False) -> bool:
        return bool(
            not cancelled
            and exit_code == 0
            and self.expected_nonce
            and RECOVERY_NONCE_RE.fullmatch(self.expected_nonce)
            and self.saw_restored
            and not self.saw_unverified
        )


def verify_putback_output_lines(
    lines: Sequence[str],
    expected_nonce: str | None,
    *,
    exit_code: int = 0,
    cancelled: bool = False,
) -> bool:
    """Verify sticky nonce-bound put-back proof over output lines (fail-closed)."""
    tracker = PutbackProofTracker(expected_nonce=expected_nonce)
    for ln in lines:
        tracker.observe_line(ln)
    return tracker.is_verified(exit_code=exit_code, cancelled=cancelled)


@dataclass(frozen=True)
class RunOutcome:
    action: str
    status: str  # "restored" | "unverified" | "selftest_passed" | "applied" | "dry_run_passed" | "cancelled" | "failed"
    label: str
    log_message: str
    log_tag: str  # "pass" | "err"
    set_progress_full: bool
    recovery_status: str | None = None  # None | "restored" | "unverified"
    recovery_label: str | None = None   # None | "Restored" | "Recovery unverified"


def classify_run_outcome(
    action: str | None,
    exit_code: int,
    *,
    cancelled: bool = False,
    putback_verified: bool = False,
    saw_selftest_pass: bool = False,
    saw_applied_pass: bool = False,
) -> RunOutcome:
    """Pure fail-closed run completion classifier for Desktop Loader (distinguishes selftest, go, putback, cancel)."""
    eff_action = action or "unknown"

    if eff_action == "putback":
        if cancelled:
            return RunOutcome(
                action=eff_action,
                status="cancelled",
                label="Cancelled — Recovery unverified. Pull camera battery for 10–15s to restore stock.",
                log_message="Live Safe Put-Back cancelled — Recovery unverified. Pull battery 10–15s to restore stock.",
                log_tag="err",
                set_progress_full=False,
                recovery_status="unverified",
                recovery_label="Recovery unverified",
            )
        if exit_code == 0 and putback_verified:
            return RunOutcome(
                action=eff_action,
                status="restored",
                label="Restored (verified stock readback, helper absent, session matched).",
                log_message="Live Safe Put-Back verified: Restored (exit 0).",
                log_tag="pass",
                set_progress_full=True,
                recovery_status="restored",
                recovery_label="Restored",
            )
        return RunOutcome(
            action=eff_action,
            status="unverified",
            label="Recovery unverified — pull camera battery for 10–15s to restore stock.",
            log_message=(
                f"Recovery unverified (exit {exit_code}) — did not confirm nonce-bound two-pass stock readback. "
                "Pull camera battery for 10–15s to restore stock."
            ),
            log_tag="err",
            set_progress_full=False,
            recovery_status="unverified",
            recovery_label="Recovery unverified",
        )

    if eff_action == "putback-selftest":
        if cancelled:
            return RunOutcome(
                action=eff_action,
                status="cancelled",
                label="Put-Back simulation cancelled (0 USB touched).",
                log_message="Put-Back simulation cancelled by user (0 USB touched).",
                log_tag="err",
                set_progress_full=False,
            )
        if exit_code == 0 and saw_selftest_pass:
            return RunOutcome(
                action=eff_action,
                status="selftest_passed",
                label="Put-Back simulation passed (0 USB touched — camera NOT modified).",
                log_message="Put-Back offline simulation passed (exit 0; 0 USB touched).",
                log_tag="pass",
                set_progress_full=True,
            )
        if exit_code == 0:
            return RunOutcome(
                action=eff_action,
                status="unverified",
                label="Put-Back simulation exited 0 without pass confirmation — check console log.",
                log_message="Put-Back simulation exited 0 without expected completion summary.",
                log_tag="err",
                set_progress_full=False,
            )
        return RunOutcome(
            action=eff_action,
            status="failed",
            label=f"Put-Back simulation failed (exit code {exit_code}). See console log.",
            log_message=f"Put-Back simulation exited with code {exit_code}.",
            log_tag="err",
            set_progress_full=False,
        )

    if eff_action == "selftest":
        if cancelled:
            return RunOutcome(
                action=eff_action,
                status="cancelled",
                label="Offline selftest cancelled (0 USB touched).",
                log_message="Offline selftest cancelled by user (0 USB touched).",
                log_tag="err",
                set_progress_full=False,
            )
        if exit_code == 0 and saw_selftest_pass:
            return RunOutcome(
                action=eff_action,
                status="selftest_passed",
                label="Offline selftest passed (0 USB touched — camera NOT modified).",
                log_message="Offline selftest passed cleanly (exit 0; 0 USB touched).",
                log_tag="pass",
                set_progress_full=True,
            )
        if exit_code == 0:
            return RunOutcome(
                action=eff_action,
                status="unverified",
                label="Offline selftest exited 0 without pass confirmation — check console log.",
                log_message="Offline selftest exited 0 without expected completion summary.",
                log_tag="err",
                set_progress_full=False,
            )
        return RunOutcome(
            action=eff_action,
            status="failed",
            label=f"Offline selftest failed (exit code {exit_code}). See console log.",
            log_message=f"Offline selftest exited with code {exit_code}.",
            log_tag="err",
            set_progress_full=False,
        )

    if eff_action == "go":
        if cancelled:
            return RunOutcome(
                action=eff_action,
                status="cancelled",
                label="Live USB apply cancelled — pull battery 10–15s if camera RAM state is partial.",
                log_message=(
                    "Live USB apply cancelled by user — camera RAM state may be partial; "
                    "pull battery 10–15s to restore stock."
                ),
                log_tag="err",
                set_progress_full=False,
            )
        if exit_code == 0 and saw_applied_pass:
            return RunOutcome(
                action=eff_action,
                status="applied",
                label="Live USB apply completed cleanly (all steps applied in RAM).",
                log_message="Live USB apply completed cleanly (exit 0).",
                log_tag="pass",
                set_progress_full=True,
            )
        if exit_code == 0:
            return RunOutcome(
                action=eff_action,
                status="unverified",
                label="Live USB apply exited 0 without completion confirmation — pull battery 10–15s if unsure.",
                log_message=(
                    "Live USB apply exited 0 without expected ALL-STEPS-APPLIED confirmation — "
                    "check log or pull battery 10–15s."
                ),
                log_tag="err",
                set_progress_full=False,
            )
        return RunOutcome(
            action=eff_action,
            status="failed",
            label=f"Live USB apply stopped (exit code {exit_code}) — pull battery 10–15s if RAM is partial.",
            log_message=f"Live USB apply exited with code {exit_code}.",
            log_tag="err",
            set_progress_full=False,
        )

    if cancelled:
        return RunOutcome(
            action=eff_action,
            status="cancelled",
            label="Cancelled by user.",
            log_message="Process cancelled by user.",
            log_tag="err",
            set_progress_full=False,
        )
    if exit_code == 0:
        return RunOutcome(
            action=eff_action,
            status="dry_run_passed",
            label="Dry-run verification completed (0 USB touched).",
            log_message="Dry-run completed cleanly (exit 0; 0 USB touched).",
            log_tag="pass",
            set_progress_full=True,
        )
    return RunOutcome(
        action=eff_action,
        status="failed",
        label=f"Stopped with exit code {exit_code}. See console log.",
        log_message=f"Process exited with code {exit_code}.",
        log_tag="err",
        set_progress_full=False,
    )


def _suite_candidates_under(root: Path) -> tuple[Path, Path]:
    return (
        root / "tools" / "apply_a7cii_suite.py",
        root / "sony-a7cii-feature-research" / "tools" / "apply_a7cii_suite.py",
    )


def resolve_suite_script(
    start_dir: Path | None = None,
    env: Mapping[str, str] | None = None,
    cwd: Path | None = None,
    frozen_exe: Path | None = None,
) -> Path:
    """Locate ONLY the guarded tools/apply_a7cii_suite.py across strictly anchored roots.

    Search order:
      1. A7CII_MOD_ROOT environment variable (<root>/tools/... or <root>/sony-a7cii-feature-research/tools/...)
      2. Anchored PyInstaller frozen executable layout (<exe_dir>, <repo>/apps/<app>/dist/<exe>, or .app bundle)
      3. Anchored source checkout layout (<start_dir> or <repo> when <start_dir> is <repo>/apps/<app>)

    Security: NEVER walks untrusted Path.cwd() or arbitrary ancestor directories (`cwd` is accepted
    only for signature compatibility and is intentionally ignored to prevent CWD/parent hijacking).
    """
    _ = cwd
    env_map = os.environ if env is None else env
    roots_to_search: list[Path] = []

    raw_mod_root = (env_map.get("A7CII_MOD_ROOT") or "").strip()
    if raw_mod_root:
        mod_p = Path(raw_mod_root).expanduser()
        if not _is_symlink_or_junction(mod_p):
            try:
                roots_to_search.append(mod_p.resolve(strict=True))
            except OSError:
                pass

    exe_path = frozen_exe
    if exe_path is None and getattr(sys, "frozen", False):
        exe_path = Path(sys.executable)
    if exe_path is not None:
        try:
            exe_dir = exe_path.resolve().parent
        except OSError:
            exe_dir = exe_path.parent
        roots_to_search.append(exe_dir)
        # Anchored PyInstaller dist layout: <repo>/apps/<desktop|bridge>/dist/<exe>
        if exe_dir.name == "dist" and len(exe_dir.parents) >= 3 and exe_dir.parents[1].name == "apps":
            roots_to_search.append(exe_dir.parents[2])
        # Anchored macOS .app bundle: <bundle>.app/Contents/MacOS/<exe>
        if exe_dir.name == "MacOS" and exe_dir.parent.name == "Contents":
            roots_to_search.append(exe_dir.parent / "Resources")
            app_dir = exe_dir.parent.parent
            if app_dir.name.endswith(".app"):
                dist_dir = app_dir.parent
                roots_to_search.append(dist_dir)
                if dist_dir.name == "dist" and len(dist_dir.parents) >= 3 and dist_dir.parents[1].name == "apps":
                    roots_to_search.append(dist_dir.parents[2])

    base = (start_dir or Path(__file__).resolve().parent).resolve()
    roots_to_search.append(base)
    if base.parent.name == "apps" and len(base.parents) >= 2:
        roots_to_search.append(base.parents[1])

    seen: set[Path] = set()
    for root in roots_to_search:
        if root in seen:
            continue
        seen.add(root)
        for candidate in _suite_candidates_under(root):
            if _has_symlink_between(candidate, root):
                continue
            if candidate.is_file():
                try:
                    resolved = candidate.resolve(strict=True)
                    if resolved.is_relative_to(root.resolve(strict=True)):
                        return resolved
                except OSError:
                    continue

    fallback_root = base.parents[1] if (base.parent.name == "apps" and len(base.parents) >= 2) else base
    return fallback_root / "tools" / "apply_a7cii_suite.py"


def platform_driver_notice(platform_name: str | None = None) -> tuple[str, str]:
    """Return (heading, actionable guidance) tailored to Windows, macOS, or Linux."""
    plat = platform_name or sys.platform
    if plat == "darwin":
        return (
            "macOS Native USB — Zero Zadig Needed",
            "1. Install libusb once: `brew install libusb` (or `pip install libusb-package`).\n"
            "2. Close Photos / Image Capture before applying.\n"
            "3. Live Apply runs `diskutil unmountDisk` on the camera SD card and detaches\n"
            "   Apple's mass-storage driver (run with `sudo` or macOS admin prompt).",
        )
    if plat == "win32":
        return (
            "Windows Native USB — Zadig (libusb-win32 / libusb0)",
            "1. One-time setup: install `libusb-win32` (libusb0) via Zadig for:\n"
            "   • Sony Mass Storage (`054C:0E8A`)\n"
            "   • Sony Service Mode (`054C:0336`) after the first switch.\n"
            "2. While libusb0 is bound, Explorer shows no drive letter — this is normal.",
        )
    return (
        "Linux Native USB — libusb-1.0",
        "1. Ensure `libusb-1.0` is installed and close file managers viewing the SD card.\n"
        "2. Run with `sudo` (or udev rules for VID `054C`) so the loader can `umount`\n"
        "   and detach `usb-storage` cleanly before switching to `054C:0336`.",
    )


def catalog_as_dict() -> dict[str, Any]:
    """Serializable catalog of modes & toggles for Bridge API / iOS Companion."""
    return {
        "app_version": APP_VERSION,
        "target_model": "ILCE-7CM2",
        "target_firmware": "2.01",
        "wake_heal_default": True,
        "modes": [
            {
                "id": m.id,
                "title": m.title,
                "raster": m.raster,
                "aspect": m.aspect,
                "pal_only": m.pal_only,
                "open_gate": m.open_gate,
                "recommended": m.recommended,
                "summary": m.summary,
                "playback_note": m.playback_note,
            }
            for m in MODES
        ],
        "modules": [
            {
                "key": mod.key,
                "cli_flag": mod.cli_flag,
                "label": mod.label,
                "description": mod.description,
                "open_gate_only": mod.open_gate_only,
                "step_weight": mod.step_weight,
            }
            for mod in MODULE_TOGGLES
        ],
    }
