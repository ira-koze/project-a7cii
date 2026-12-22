"""Pure-Python domain core for the Sony a7C II (ILCE-7CM2, Ver. 2.01) Cross-Platform Loader.

Zero UI framework imports, zero hardcoded private paths, zero Sony binaries.
Shared by:
  - apps/desktop/a7cii_loader_gui.py  (Windows & macOS desktop GUI)
  - apps/bridge/bridge_server.py      (Local Wi-Fi USB Bridge for iOS/iPadOS Companion)
"""
from __future__ import annotations

from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import plistlib
import re
import subprocess
import sys
from typing import Any, Callable, Iterable, Mapping, Sequence

SONY_VID = 0x054C
A7CII_MSC_PID = 0x0E8A
SONY_SERVICE_PIDS = (0x0336, 0x02A9)

HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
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
        title="Wave 15 CINEMA LAB Flagship + 6-Mode Open Gate & High-FPS 2.4:1 (Recommended)",
        raster="Off 16:9 / 4K 3:2 / 4K 2.4:1 (24/25/50/60p) / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1",
        aspect="Live Menu",
        pal_only=False,
        open_gate=True,
        recommended=True,
        summary=(
            "Live MENU > Shooting > Image Quality/Rec > Open Gate 6-mode switcher + Mode A S35 4K 2.4:1 @ 50p/60p "
            "built-in (og_multi_*_w15 frees 0x00c2f5c0..0x00c2fc3f for Opt-In Lab R&D). Natively includes 4K Pro "
            "Bitrate (200M L5.2 / 280M / 150M), 5.7K/6.9K 300M & 190M, and stock 16M 10-bit HEVC L4.1 Proxy."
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
    ModuleToggleSpec("cineei", "--no-cineei", "Dual-CPU True Cine EI v4", "ISO 800 / 3200 Dual Native ISO + Cine EI Quick + fixed step-down Peaking coring Tramp3 (0 +7EV banding).", step_weight=2),
    ModuleToggleSpec("fx3", "--no-fx3", "FX3 + Film Look Pack v3", "FL2/FL3 looks, Embed LUT (0 dupes), Cinema Clip Naming, Speed Boost."),
    ModuleToggleSpec("big6", "--no-big6", "Big6 Home Screen v2", "FX3/FX2 Swipe-Down Home Screen (auto-default volatile RAM + Shooting Screen container unlock)."),
    ModuleToggleSpec("big6_pro", "--no-big6-pro", "Big6 Pro UX", "Swipe Down Movie Fn, 1-button HOME Custom Key, Swipe-Up dismiss, Preset Focus/Zoom 1..5."),
    ModuleToggleSpec("main_ctrl", "--no-main-ctrl", "Main Control Cinema UX v2", "Main 1 (1,16) & Main 2 (2,17) Cinema Scopes + Stills (1,19) Open Gate + distinct 70x60 icons + Big6 Touch UX."),
    ModuleToggleSpec("dsq", "--no-dsq", "Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)", "evffill_c2_v1 (L16) + dsqmenu_c2_v2 (L37): live EVF + Rear LCD + HDMI de-squeeze & coherent per-clip playback aspect in Stills & Movie (defaults Off = 0 stretch).", step_weight=2),
    ModuleToggleSpec("focusmap_og", "--no-focusmap-og", "Focus Map 45/45 Open Gate Fix", "focusmap_og_c2_v1 (L16, cpapp 0x00a45344 bls->b): full edge-to-edge 45/45 Open Gate Focus Map (0 OOB, bit-identical in 16:9)."),
    ModuleToggleSpec("markers_og", "--no-markers-og", "Full Open Gate & CinemaScope Markers + Grid Lines", "markers_og_c2_v1 (L19, appFw.so RX cave): full 3:2 Open Gate & 2.4:1 CinemaScope Sony Shooting Markers, Aspect Markers, Safety Zone, Guideframe, Center Marker, red REC border & free Grid Lines 1..4 (0 paid licenses, live DSQ)."),
    ModuleToggleSpec("sleepers", "--no-sleepers", "14 Non-Licensed Sleepers", "16:9 Aspect Marker, Face Memory, Audio Vol 0..5, Vertical HUD, Stills-only Shoot Timing Display, more."),
    ModuleToggleSpec("battery", "--no-battery", "3rd-Party Battery % Fix", "Restores real XX% readout & clears 0x450 nag (charging/thermal untouched)."),
    ModuleToggleSpec("cinema_pro", "--no-cinema-pro", "Cinema Pro Gems Pack", "11 non-licensed FX3/FX2/a1II cinema workflow unlocks (Fn/Custom Key/Dial & monitor UX)."),
    ModuleToggleSpec("frontier", "--no-frontier", "Frontier Cinema Pack", "Focus Mag during Bright Mon, S1/S2 Recall Custom Hold, Audio Level Display, 20s Power Save."),
    ModuleToggleSpec("scopes", "--no-scopes", "9-Mode Zero-Ghosting NEON Cinema Scopes OSD v2", "Waveform / Vectorscope / Histogram / False Color / IRE Spectrum + BT.709 RGB Parade, RED/ARRI Traffic Light, WF+Traffic + 352x20 IRE Legend Bar (L37)."),
    ModuleToggleSpec("frame_guides", "--no-frame-guides", "Dual-Aspect Cinema Frame Guides, NEON Matte & 23-Grid Composition Atlas", "frame_guides_c2_v1 v3 (L37): 12 Dual-Aspect guides + 6 HUD-preserving NEON matte levels + Leaf 3 Master 23-Grid Composition Atlas 0x166 (Golden Section, Spiral R/L, Fibonacci Matrix, Dynamic Symmetry, Golden/Harmonious Tri, Compound S-Curve, Pyramid, Circular, L/V, Radial, Focal Mass, Cross, Vanishing Point, Framing Depth, Leading Lines)."),
    ModuleToggleSpec("mlut_ram", "--no-mlut-ram", "Live S-Log3 33^3 .cube RAM MLUT Selector", "mlut_ram_c2_v1 (L37): 16-slot volatile mmap pool (0 /usr/data/lut NAND writes) + read-only SD import + Custom Key 1-press cycle + single-shot USB loader."),
    ModuleToggleSpec("focus_rack", "--no-focus-rack", "1:1 Standby Punch-In + Closed-Loop A<->B Focus Rack", "focus_rack_c2_v1 (L37): Hermite S-curve focus rack, Deferred Menu-Exit auto-fire, '2DUH' LiveView armed HUD pill, AF-C guard, ring-touch & lens-swap guards."),
    ModuleToggleSpec("cinema_lab", "--no-cinema-lab", "Dedicated 'Cinema Lab' Top-Level Hub (13 Children)", "cinema_lab_c2_v1 (L19) + cinema_lab_label_c2_v1 (L37): Tab 0 G01, Cont 0x008 (scr7001_1004), Fn #0, CK #0, clean Main 1/2 tile grouping all 13 cinema & film mods incl. 0x166 23-Grid Composition Atlas.", step_weight=2),
    ModuleToggleSpec("film_recipes", "--no-film-recipes", "9 Fuji/Leica/Kodak Film Recipes", "film_recipes_c2_v1 (L37): 9 one-tap film recipes (atomic Film Roll + pure-RAM WB Shift + Stills FX + XPAN + exact restore on Off)."),
    ModuleToggleSpec("film_rolls", "--no-film-rolls", "Film Rolls (Live PID 0x402f ISP Refresh + Toasts)", "film_rolls_c2_v1 (L37): synchronous Cetus PID 0x402f ISP refresh + '2BMT' OSD toasts + 14 live-silicon cpapp regions + 1.00x Photo==Movie parity (FL2/FL3 slots need FX3 Pack v3)."),
    ModuleToggleSpec("xpan", "--no-xpan", "XPan / Pano Crop (65:24 & 2.35:1) + Wave 15.2 60 fps OSD Compositor v2", "xpan_cp_c2_v1 (L16) + xpan_stills_c2_v1 v2 (L37): 23-grid solo Composition Atlas toasts (6-bit fg_key), FILM '2BMT' mailbox, FCRK '2DUH' HUD pill, atomic pending_alias coalescing + 60 fps Cinema OSD Toast Engine.", step_weight=2),
    ModuleToggleSpec("stills_fx", "--no-stills-fx", "Stills Film FX (Direct DCT Grain / NEON Halation / Double Exp)", "stills_fx_c2_v1 (L37): Direct DCT-domain seamless coprime 35mm grain (~0.7-0.85s) + hybrid highlight-only NEON halation (~1.0-1.35s), 2x smaller JPEGs, 1c==4c bit-exact, 33 MP Double Exposure."),
    ModuleToggleSpec("play2560", "--no-play2560", "All-OG 4K/5.7K/6.9K + 1080p Native Playback + Underflow Fix", "Valid L5.2/L6.0 level_idc, 6-way chk_h6 + avdec_og_c2_v2 90-vsync 1.5s underflow grace (VIPT) + native Imola2 playback for 4K 3:2, 4K 2.4:1, XAVC S-I & 1080p 3:2.", open_gate_only=True, step_weight=2),
    ModuleToggleSpec("play57proxy", "--no-play57proxy", ">4K Proxy Redirect, Cross-Codec Reopen & Aspect Bridge v2", "Cave 2 cross-codec open_fmt/reopen_flag state machine + 720p 24p proxy fix + zero-wedge No-Proxy recovery + per-clip 2.4:1/3:2/16:9 playback aspect bridge.", open_gate_only=True, step_weight=1),
)

MODULES_BY_KEY: dict[str, ModuleToggleSpec] = {m.key: m for m in MODULE_TOGGLES}

ALLOWED_ACTIONS = frozenset({"dry-run", "selftest", "go"})
PRO_BITRATE_MODES = frozenset({"4k", "menus-only"})


@dataclass(frozen=True)
class SuitePlan:
    """Validated configuration matching tools/apply_a7cii_suite.py CLI options."""

    mode: str = "multi"
    pal: bool = False
    hevc25: bool = False
    hevc30: bool = False
    pro_bitrate: bool = False
    si: bool = False
    si_hevc: bool = False
    legacy_4k: bool = False
    precap: bool = False
    highfps_scope: bool = False
    lab_pal50_ff: bool = False
    lab_ff60p: bool = False
    lab_ff60p_og32: bool = False
    lab_ff60p_baseline: bool = False
    disabled_modules: frozenset[str] = field(default_factory=frozenset)
    clear_result: str | None = None

    def effective_family(self) -> str:
        spec = MODES_BY_ID.get(self.mode)
        if self.pal or (spec is not None and spec.pal_only):
            return "PAL"
        return "NTSC"


def validate_plan(plan: SuitePlan) -> list[str]:
    """Pure validator. Never raises; returns a list of human-readable error strings."""
    errors: list[str] = []

    if plan.mode not in MODES_BY_ID:
        errors.append(f"Unknown mode '{plan.mode}'. Allowed: {', '.join(MODES_BY_ID)}.")
        return errors

    spec = MODES_BY_ID[plan.mode]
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

    if plan.highfps_scope and plan.mode != "menus-only":
        errors.append("--highfps-scope (Mode A S35 4K 2.4:1 @ 50p/60p) requires mode 'menus-only'.")

    use_ff60p = plan.lab_ff60p or plan.lab_ff60p_og32
    if int(plan.lab_pal50_ff) + int(use_ff60p) + int(plan.lab_ff60p_baseline) > 1:
        errors.append(
            "Opt-in Lab R&D flags --lab-pal50-ff, --lab-ff60p/--lab-ff60p-og32, and --lab-ff60p-baseline "
            "share cpapp RX cave 0x00c2f5c0..0x00c2fbf4 and are mutually exclusive."
        )
    if plan.lab_pal50_ff:
        if plan.mode != "multi":
            errors.append("--lab-pal50-ff requires mode 'multi' with --pal.")
        elif family != "PAL":
            errors.append("--lab-pal50-ff requires PAL (--pal).")
    if plan.lab_ff60p_og32 and plan.mode != "multi":
        errors.append("--lab-ff60p-og32 requires mode 'multi'.")
    if (plan.lab_ff60p or plan.lab_ff60p_baseline) and plan.mode not in ("multi", "menus-only"):
        errors.append("--lab-ff60p and --lab-ff60p-baseline require mode 'multi' or 'menus-only'.")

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

    return errors


def estimate_step_count(plan: SuitePlan) -> int:
    """Pure step count estimate matching tools/apply_a7cii_suite.py planning logic."""
    if plan.mode not in MODES_BY_ID:
        return 0
    if plan.mode == "shutter-only":
        return 1

    count = 0
    spec = MODES_BY_ID[plan.mode]
    if spec.open_gate:
        # DMM + Sensor + cpapp Output + Encoder/MP4 + Rear LCD 3:2
        count += 5
        if plan.mode == "multi":
            # Live in-camera Open Gate switcher menu (L37 og_menu[_pal]_c2_v1; unified ff60p_og32_file preserves og_menu)
            count += 1
        if "play2560" not in plan.disabled_modules:
            count += MODULES_BY_KEY["play2560"].step_weight
        if "play57proxy" not in plan.disabled_modules:
            count += MODULES_BY_KEY["play57proxy"].step_weight
        if plan.mode == "5.7k" and plan.si_hevc:
            count += 1

    if plan.hevc25 or plan.hevc30:
        count += 1
    if plan.pro_bitrate:
        count += 1

    if plan.highfps_scope:
        count += 2
        if "play2560" not in plan.disabled_modules:
            count += MODULES_BY_KEY["play2560"].step_weight

    if plan.lab_pal50_ff or plan.lab_ff60p or plan.lab_ff60p_og32 or plan.lab_ff60p_baseline:
        count += 1

    for mod in MODULE_TOGGLES:
        if mod.open_gate_only:
            continue
        if mod.key not in plan.disabled_modules:
            count += mod.step_weight

    if plan.precap:
        count += 2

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
    return warnings


def build_cli_args(plan: SuitePlan, action: str = "selftest") -> list[str]:
    """Build strictly allowlisted argv flags for tools/apply_a7cii_suite.py.

    Raises ValueError if plan or action fails validation.
    """
    if action not in ALLOWED_ACTIONS:
        raise ValueError(f"Invalid action '{action}'. Allowed: {', '.join(sorted(ALLOWED_ACTIONS))}.")

    errors = validate_plan(plan)
    if errors:
        raise ValueError("; ".join(errors))

    argv: list[str] = ["--mode", plan.mode]
    spec = MODES_BY_ID[plan.mode]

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
    if plan.highfps_scope:
        argv.append("--highfps-scope")
    if plan.lab_pal50_ff:
        argv.append("--lab-pal50-ff")
    if plan.lab_ff60p:
        argv.append("--lab-ff60p")
    if plan.lab_ff60p_og32:
        argv.append("--lab-ff60p-og32")
    if plan.lab_ff60p_baseline:
        argv.append("--lab-ff60p-baseline")

    if plan.mode != "shutter-only":
        for mod in MODULE_TOGGLES:
            if mod.open_gate_only and not spec.open_gate:
                if not (plan.highfps_scope and mod.key == "play2560"):
                    continue
            if mod.key in plan.disabled_modules:
                argv.append(mod.cli_flag)

    if plan.clear_result:
        argv.extend(["--clear-result", plan.clear_result.lower()])

    if action == "selftest":
        argv.append("--selftest")
    elif action == "go":
        argv.append("--go")

    return argv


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
        "highfps_scope",
        "lab_pal50_ff",
        "lab_ff60p",
        "lab_ff60p_og32",
        "lab_ff60p_baseline",
        "disabled_modules",
        "clear_result",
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

    bool_fields = (
        "pal", "hevc25", "hevc30", "pro_bitrate", "si", "si_hevc", "legacy_4k", "precap",
        "highfps_scope", "lab_pal50_ff", "lab_ff60p", "lab_ff60p_og32", "lab_ff60p_baseline",
    )
    bool_vals: dict[str, bool] = {}
    for bf in bool_fields:
        val = payload.get(bf, False)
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
        highfps_scope=bool_vals["highfps_scope"],
        lab_pal50_ff=bool_vals["lab_pal50_ff"],
        lab_ff60p=bool_vals["lab_ff60p"],
        lab_ff60p_og32=bool_vals["lab_ff60p_og32"],
        lab_ff60p_baseline=bool_vals["lab_ff60p_baseline"],
        disabled_modules=frozenset(raw_disabled),
        clear_result=clear_result,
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
    state: str  # "mass_storage" | "service_mode" | "other_sony"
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


def mask_device_id(raw_id: str) -> str:
    """Keep VID/PID prefix, redact trailing serial number segments."""
    if not raw_id:
        return ""
    parts = raw_id.split("\\")
    if len(parts) >= 3 and len(parts[-1]) > 4:
        parts[-1] = "***" + parts[-1][-2:]
    return "\\".join(parts)


def classify_sony_pid(pid: int, name: str | None = None) -> tuple[str, str]:
    if pid == A7CII_MSC_PID:
        return "mass_storage", "Sony a7C II — Mass Storage (054C:0E8A)"
    if pid in SONY_SERVICE_PIDS:
        return "service_mode", f"Sony Camera — Service Mode (054C:{pid:04X})"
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


def detect_usb_cameras(
    platform_name: str | None = None,
    runner: Callable[..., subprocess.CompletedProcess[Any]] | None = None,
) -> tuple[list[DetectedCamera], str | None]:
    """Read-only cross-platform USB camera detector. Never opens or writes to USB."""
    plat = platform_name or sys.platform
    run = runner or subprocess.run

    try:
        if plat == "win32":
            cmd = [
                "powershell",
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                (
                    "Get-CimInstance Win32_PnPEntity | "
                    "Where-Object { $_.PNPDeviceID -match 'VID_054C' } | "
                    "Select-Object PNPDeviceID, Name, Service | ConvertTo-Json -Compress"
                ),
            ]
            res = run(cmd, capture_output=True, text=True, timeout=15)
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
    """Locate tools/apply_a7cii_suite.py across source checkouts and PyInstaller bundles.

    Search order:
      1. A7CII_MOD_ROOT environment variable (<root>/tools/... or <root>/sony-a7cii-feature-research/tools/...)
      2. Frozen PyInstaller executable directory (sys.executable when sys.frozen) + parents
      3. start_dir (default: this module's directory) + parents
      4. Current working directory (Path.cwd()) + parents
    """
    env_map = os.environ if env is None else env
    roots_to_search: list[Path] = []

    raw_mod_root = (env_map.get("A7CII_MOD_ROOT") or "").strip()
    if raw_mod_root:
        roots_to_search.append(Path(raw_mod_root).expanduser().resolve())

    exe_path = frozen_exe
    if exe_path is None and getattr(sys, "frozen", False):
        exe_path = Path(sys.executable).resolve()
    if exe_path is not None:
        exe_dir = exe_path.resolve().parent
        roots_to_search.extend([exe_dir, *exe_dir.parents])

    base = (start_dir or Path(__file__).resolve().parent).resolve()
    roots_to_search.extend([base, *base.parents])

    cur_dir = (cwd or Path.cwd()).resolve()
    roots_to_search.extend([cur_dir, *cur_dir.parents])

    seen: set[Path] = set()
    for root in roots_to_search:
        if root in seen:
            continue
        seen.add(root)
        for candidate in _suite_candidates_under(root):
            if candidate.is_file():
                return candidate

    fallback_root = base.parents[1] if len(base.parents) >= 2 else base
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
        "target_model": "ILCE-7CM2",
        "target_firmware": "2.01",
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
