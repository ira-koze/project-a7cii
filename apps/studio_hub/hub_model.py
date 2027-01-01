"""Pure-Python clean-room domain model for Project a7C II — Cinema Lab Studio Hub.

Zero external UI dependencies, zero Sony proprietary binaries, zero personal paths.
Provides:
  - Full modular catalog & presets matching apply_a7cii_suite.py (ILCE-7CM2 Ver. 2.01)
  - Proven "No Battery Pull" RAM-only CP Wake-Heal (default ON on eligible profiles; opt-out via --no-wake-heal) & conflict resolver
  - Exact step plan builder, CLI generator (PowerShell + POSIX), and progress parser
  - Cross-platform read-only Sony USB camera detection (with serial redaction)
  - Pure-Python Adobe .cube (17^3 / 33^3) parser & preview swatch generator
  - Pure-Python synthetic 640x480 PNG generator for offline screen-grab selftest preview
"""
from __future__ import annotations

from dataclasses import dataclass, field
import hashlib
import json
import math
import os
from pathlib import Path
import plistlib
import re
import shlex
import stat
import struct
import subprocess
import sys
import tempfile
import time
from typing import Any, Callable, Iterable, Mapping, Sequence
import zlib

APP_NAME = "Project a7C II — Cinema Lab Studio Hub"
APP_VERSION = "47.0"
TARGET_MODEL = "ILCE-7CM2"
TARGET_FIRMWARE = "2.01"

EXPECTED_BODYDATA_SIZE = 1_139_929_560
EXPECTED_BODYDATA_SHA256 = "eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31"
EXPECTED_HELPERS_TOTAL = 431  # Wave 54 unified pin set (431 SHA-256 verified .so helpers)
MIN_FLAGSHIP_HELPERS = 253
LAB_WAKE_HEAL_ENGINES = frozenset({
    "allfps",
    "og6k30p_scope",
    "scope120p",
    "sq240p",
    "og58k_50p",
    "lowrs",
    "og30p_4k",
    "scope30p_12b",
    "og1080_120p",
    "og1080_hfr",
    "gate3_pal50",
})

SONY_VID = 0x054C
A7CII_MSC_PID = 0x0E8A
SONY_SERVICE_PIDS = (0x0336,)
SONY_STUCK_SERVICE_PID = 0x096F

HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
MAX_LAST_APPLIED_BYTES = 256 * 1024
MAX_LAST_APPLIED_STEPS = 256
PUTBACK_APPLY_LEVELS = frozenset({5, 13, 16, 19, 37})
DESIGN_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_-]{0,127}$")
PLAN_RE = re.compile(r"Plan \([^)]+\):\s*(\d+)\s+steps\b")
STEP_OF_RE = re.compile(r"Step\s+(\d+)\s+of\s+(\d+)\s*:\s*(.+)")
STEP_PLAN_RE = re.compile(r"^\s*Step\s+(\d+):\s+L(\d+)\s+(\S+)")
OFFLINE_PASS_RE = re.compile(r"^PASS\s+offline_checks:\s*(.+)")
SELFTEST_PASS_RE = re.compile(r"^ALL\s+(\d+)\s+STEPS PASSED ONE-SESSION SELFTEST")
TELEMETRY_PASS_RE = re.compile(r"^ALL\s+(\d+)\s+LEVEL-36 TELEMETRY STEPS PASSED")
APPLIED_PASS_RE = re.compile(r"^ALL\s+(\d+)\s+STEPS APPLIED CLEANLY")
SETUP_PLAN_RE = re.compile(r"^Building profile '([^']+)':\s*(\d+)\s+builders\b")
SETUP_STEP_RE = re.compile(r"^\[\s*(\d+)\s*/\s*(\d+)\s*\]\s+(PASS|FAIL)\s+(\S+)")
SETUP_DONE_RE = re.compile(r"^BUILD COMPLETE\s*\(([^)]+)\)")


@dataclass(frozen=True)
class ModeSpec:
    id: str
    title: str
    short_title: str
    raster: str
    aspect: str
    pal_only: bool
    open_gate: bool
    recommended: bool
    summary: str
    playback_note: str


@dataclass(frozen=True)
class Ff60EngineSpec:
    id: str
    cli_flag: str | None
    label: str
    badge: str
    target_cpu: str
    summary: str
    requires_mode: tuple[str, ...] = ("multi", "menus-only")
    pal_only: bool = False
    ntsc_wake_heal_compatible: bool = False
    pal_wake_heal_compatible: bool = False


@dataclass(frozen=True)
class ModuleToggleSpec:
    key: str
    cli_flag: str
    category: str  # "sensor_video" | "ergonomics" | "monitoring_optics" | "color_stills"
    label: str
    short_label: str
    description: str
    hw_tag: str
    ram_impact: str
    open_gate_only: bool = False
    step_weight: int = 1
    depends_on: tuple[str, ...] = ()
    default_enabled: bool = True


@dataclass(frozen=True)
class PresetSpec:
    id: str
    label: str
    badge: str
    tagline: str
    config: dict[str, Any]


@dataclass(frozen=True)
class PlanStep:
    index: int
    level: int
    design: str
    target_cpu: str
    category: str
    summary: str

    def to_dict(self) -> dict[str, Any]:
        return {
            "index": self.index,
            "level": self.level,
            "level_tag": f"L{self.level}",
            "design": self.design,
            "target_cpu": self.target_cpu,
            "category": self.category,
            "summary": self.summary,
        }


CATEGORIES: tuple[dict[str, str], ...] = (
    {
        "id": "sensor_video",
        "label": "Sensor & Video",
        "subtitle": "Open Gate rasters, FF 4K 50p/60p, bitrates & playback",
    },
    {
        "id": "ergonomics",
        "label": "Cinema Ergonomics",
        "subtitle": "Shutter angle, Cine EI dual-ISO, Big6 HUD & sleepers",
    },
    {
        "id": "monitoring_optics",
        "label": "Monitoring & Optics",
        "subtitle": "13-mode NEON scopes v4.1, Continuity Ghost + Spot IRE, 20³ MLUTs & focus rack",
    },
    {
        "id": "color_stills",
        "label": "Color & Stills",
        "subtitle": "Fast film rolls, recipes, XPAN, Live & Stills 35mm FX & Pixel Shift",
    },
)

MODES: tuple[ModeSpec, ...] = (
    ModeSpec(
        id="multi",
        title="6-Mode Live Open Gate + Cinema Lab Flagship",
        short_title="6-Mode Live OG",
        raster="Off 16:9 · 4K 3:2/2.4:1 · 5.7K 3:2/2.4:1 · 6.9K 2.4:1",
        aspect="Live Menu",
        pal_only=False,
        open_gate=True,
        recommended=True,
        summary=(
            "Live in-camera 6-mode Open Gate switcher with stock 4K 50p/60p parity, "
            "native 4K Pro Bitrate (200M/280M/150M), 5.7K/6.9K 300M, and full Cinema Lab stack."
        ),
        playback_note=(
            "Native 4K 3:2, 4K 2.4:1 & 1080p 3:2 playback with 90-vsync grace + "
            "automatic cross-codec Proxy Playback Redirect v2 for 5.7K/6.9K."
        ),
    ),
    ModeSpec(
        id="4k",
        title="4K 3:2 Auto-Safe",
        short_title="4K 3:2",
        raster="3840x2560 + 1920x1280",
        aspect="3:2",
        pal_only=False,
        open_gate=True,
        recommended=False,
        summary="Dual-Res 4K + 1080p 3:2 at 24p/25p (XAVC HS/S/S-I). 30/50/60/120p auto-fallback to stock 16:9.",
        playback_note="Native in-camera playback with full LPCM audio.",
    ),
    ModeSpec(
        id="5.7k",
        title="5.7K 3:2 Auto-Safe",
        short_title="5.7K 3:2",
        raster="5760x3840 + 1920x1280",
        aspect="3:2",
        pal_only=False,
        open_gate=True,
        recommended=False,
        summary="5.7K 3:2 at ~300 Mbps + 1080p 3:2 at 24p/25p (V60/V90 SD recommended).",
        playback_note="Enable Proxy Recording ON for instant in-camera Proxy Playback Redirect v2.",
    ),
    ModeSpec(
        id="6.9k",
        title="6.9K 2.4:1 Anamorphic Auto-Safe",
        short_title="6.9K 2.4:1",
        raster="6912x2880",
        aspect="2.4:1",
        pal_only=False,
        open_gate=True,
        recommended=False,
        summary="Full 3:2 sensor squeezed 1.6x vertically for native 1.6x anamorphic square-pixel capture (~300 Mbps).",
        playback_note="Enable Proxy Recording ON for instant in-camera Proxy Playback Redirect v2.",
    ),
    ModeSpec(
        id="6.1k",
        title="6.1K 3:2 Beyond-5.7K (PAL 25p)",
        short_title="6.1K PAL",
        raster="6144x4096",
        aspect="3:2",
        pal_only=True,
        open_gate=True,
        recommended=False,
        summary="PAL XAVC S 4K 25p 10-bit 4:2:2 (~300 Mbps, V90 SD). Supports optional --hevc25.",
        playback_note="Enable Proxy Recording ON for in-camera proxy playback.",
    ),
    ModeSpec(
        id="6.5k",
        title="6.5K 3:2 Near-7K (PAL 25p)",
        short_title="6.5K PAL",
        raster="6528x4288",
        aspect="3:2",
        pal_only=True,
        open_gate=True,
        recommended=False,
        summary="PAL XAVC S 4K 25p 4:2:0 8-bit (~300 Mbps, V90 SD).",
        playback_note="Enable Proxy Recording ON for in-camera proxy playback.",
    ),
    ModeSpec(
        id="5.7k-4x3",
        title="5.7K 4:3 Anamorphic (PAL 25p)",
        short_title="5.7K 4:3 PAL",
        raster="5760x4224",
        aspect="4:3",
        pal_only=True,
        open_gate=True,
        recommended=False,
        summary="PAL XAVC S 4K 25p 4:3 anamorphic raster (PAR 1.100, ~300 Mbps, V90 SD).",
        playback_note="Enable Proxy Recording ON for in-camera proxy playback.",
    ),
    ModeSpec(
        id="menus-only",
        title="Menus, Scopes & Tools Only (Stock 16:9)",
        short_title="Menus & Tools",
        raster="Stock 16:9 Video",
        aspect="16:9",
        pal_only=False,
        open_gate=False,
        recommended=False,
        summary="Full Cinema Lab UX, Scopes, Cine EI, Shutter Angle, Film Rolls, MLUTs & Pixel Shift without Open Gate.",
        playback_note="100% stock video recording & playback (optional Pro Bitrate, HEVC, or High-FPS modes supported).",
    ),
    ModeSpec(
        id="shutter-only",
        title="Shutter Angle v22 Only",
        short_title="Shutter Only",
        raster="Stock 16:9 Video",
        aspect="16:9",
        pal_only=False,
        open_gate=False,
        recommended=False,
        summary="Minimal 1-step session applying only closed-loop Shutter Angle v22 (180° <-> 1/50).",
        playback_note="100% stock video recording & playback.",
    ),
)

MODES_BY_ID: dict[str, ModeSpec] = {m.id: m for m in MODES}

FF60_ENGINES: tuple[Ff60EngineSpec, ...] = (
    Ff60EngineSpec(
        id="gate2g",
        cli_flag="--lab-ff60p-2f",
        label="Gate 2G v2 · 100% Full-Frame 4K 50p/60p",
        badge="1.000x FF · 12.41ms",
        target_cpu="CP + Imola2",
        summary=(
            "Native-0x0821 8-lane Dual-Core 100.00% Full-Frame 4K 50p/60p "
            "(16:9 silicon-proven; v32.2 3:2 OG HEVC fix + FPS hint toast; 1-Core 1:1 2.40:1 Scope; default-OFF until toggled in Cinema Lab)."
        ),
        requires_mode=("multi", "menus-only"),
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=False,
    ),
    Ff60EngineSpec(
        id="gate1",
        cli_flag=None,
        label="Gate 1 · Proven 12-Bit Baseline FF 4K 60p",
        badge="Proven · 9.48ms",
        target_cpu="CP",
        summary=(
            "Silicon-proven 12-bit 0x0b20 uncropped FF 4K 60p control baseline "
            "(verbatim CamCore/ZAF, default on --mode multi without Gate 2G)."
        ),
        requires_mode=("multi", "menus-only"),
        ntsc_wake_heal_compatible=False,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="stock_s35",
        cli_flag="--no-ff60p",
        label="Stock S35 4K 50p/60p (Unmodified)",
        badge="Stock 1.5x",
        target_cpu="None",
        summary="Leaves Sony's stock APS-C/S35 4K 50p/60p pipeline completely untouched.",
        requires_mode=("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "menus-only", "shutter-only"),
    ),
    Ff60EngineSpec(
        id="highfps_scope",
        cli_flag="--highfps-scope",
        label="Mode A · S35 4K 2.40:1 @ 50p/60p",
        badge="Menus-Only",
        target_cpu="CP + DSP",
        summary="3840x1600 2.40:1 CinemaScope @ 50p/60p with zero sensor edits (requires Menus-Only).",
        requires_mode=("menus-only",),
    ),
    Ff60EngineSpec(
        id="pal50_ff",
        cli_flag="--lab-pal50-ff",
        label="Gate 3 · PAL 50p 95%-FF 2.40:1",
        badge="PAL Only · 12-bit",
        target_cpu="CP",
        summary="PAL 50.000 fps 12-bit dual-core 7008x2784 -> 3840x1600 (19.46 ms, requires PAL + Multi).",
        requires_mode=("multi",),
        pal_only=True,
    ),
    Ff60EngineSpec(
        id="scope120p",
        cli_flag="--lab-scope120p",
        label="Lab R&D · Non-Licensed FF 2.40:1 @ 120p/100p",
        badge="Lab R&D · 0 License · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary="Upgrades free XAVC S HD 120p/100p to 2x2-binned 2.40:1 CinemaScope (requires Menus-Only, 0 paid licenses, supports Lab Wake-Heal).",
        requires_mode=("menus-only",),
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="og1080_hfr",
        cli_flag="--lab-og1080-hfr",
        label="Lab R&D · 1080p 3:2 Open Gate @ 50p/60p/100p",
        badge="3:2 HFR · 8.52ms · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary="1920x1280 + 2160x1440 Active IBIS 3:2 Open Gate at 50p / 59.94p / 100p PAL (requires Menus-Only, supports Lab Wake-Heal).",
        requires_mode=("menus-only",),
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="og1080_120p",
        cli_flag="--lab-og1080-120p",
        label="Wave 32 · 1080p 3:2 Open Gate @ 119.88p/100p (v2)",
        badge="95.54% FF NTSC · 100% FF PAL · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary="Dual-Geometry 11-bit 1920x1280 3:2 Open Gate at 119.88p NTSC (95.54%-FF, 0 overclock) & 100p PAL (100.00%-FF) on free XAVC S HD (requires Menus-Only, supports Lab Wake-Heal).",
        requires_mode=("menus-only",),
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="gate3_pal50",
        cli_flag="--lab-gate3-pal50",
        label="Gate 3 Mode B · PAL 50p 12-Bit 2.40:1",
        badge="PAL 12-bit · 19.28ms · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary="92.1%-FF unbinned 12-bit 28-block 3840x1600 CinemaScope at PAL 50p (requires PAL + Menus-Only, supports Lab Wake-Heal).",
        requires_mode=("menus-only",),
        pal_only=True,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="og30p_4k",
        cli_flag="--lab-og30p-4k",
        label="Wave 27 · 4K 3:2 Open Gate @ 29.97p",
        badge="NTSC · +20.96ms · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary="100.00% FF 3840x2560 3:2 Open Gate at NTSC 29.97p (11-bit 8-lane MODE_SEL=0x08, 0 V-ROI, requires Menus-Only, supports Lab Wake-Heal).",
        requires_mode=("menus-only",),
        ntsc_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="scope30p_12b",
        cli_flag="--lab-scope30p-12b",
        label="Wave 27 · 12-Bit 4K 2.40:1 @ 29.97p",
        badge="NTSC 12-bit · +12.23ms · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary="100.00% FF unbinned 12-bit 7008x2880 -> 3840x1600 CinemaScope at NTSC 29.97p (stock H=500.5 V=4800, requires Menus-Only, supports Lab Wake-Heal).",
        requires_mode=("menus-only",),
        ntsc_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="allfps",
        cli_flag="--lab-allfps",
        label="Unified All-FPS Open Gate (24p/30p/60p/120p)",
        badge="Wave 30 · All-FPS 3:2 OG · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary=(
            "True 3:2 Open Gate across 24p/25p (4K 12-bit), 29.97p (4K 11-bit), 50p/59.94p (4K FF 8-lane), "
            "and 100p/119.88p (1080p 3:2 free XAVC S HD) in one live session — switch via Sony's frame rate menu, "
            "zero reboots (requires Menus-Only, mutually exclusive with other --lab-* CP modes, supports Lab Wake-Heal)."
        ),
        requires_mode=("menus-only",),
        pal_only=False,
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="og6k30p_scope",
        cli_flag="--lab-6k30p-scope",
        label="6K (5760×2400) 12-Bit 2.40:1 @ 30p",
        badge="Wave 31 · 12-Bit 6K · +12.23ms · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary=(
            "100.00% FF unbinned 12-bit 7008×2880 → 5760×2400 2.40:1 CinemaScope at NTSC 29.97p "
            "(414.30 MP/s, +12.234 ms timing margin, requires Menus-Only, supports Universal Lab Wake-Heal)."
        ),
        requires_mode=("menus-only",),
        pal_only=False,
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=False,
    ),
    Ff60EngineSpec(
        id="sq240p",
        cli_flag="--lab-sq240p",
        label="True 239.76p 10× / 200p 8× V-ROI S&Q Slow-Mo",
        badge="Wave 54.4 · Live Toggle · 0 Overclock · 10-Bit 4:2:2 · Lab Wake-Heal",
        target_cpu="CP + DSP + AP",
        summary=(
            "Live-toggleable 239.76p 10× NTSC (1280×544) & 200.00p 8× PAL (1280×720) V-ROI S&Q + Normal slow motion at 0 overclock. "
            "Starts Off (keeps stock 1920×1080 120p/100p intact) — flip Cinema Lab: Video -> 240p Slow-Mo live (Menus-Only, Proxy=Off, Wake-Heal)."
        ),
        requires_mode=("menus-only",),
        pal_only=False,
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="og58k_50p",
        cli_flag="--lab-58k-50p",
        label="5.8K (5760×2400) 12-Bit PAL 50p + 3.5K FF 1080p 50/60p",
        badge="Wave 35 · 5760×2400 12-Bit 50p · Lab Wake-Heal",
        target_cpu="CP + DSP",
        summary=(
            "5760×2400 12-bit unbinned PAL 50p (18.942 ms readout < 20.0 ms, 0E/0W) plus full-frame 3.5K oversampled "
            "1080p 50p/59.94p 10-bit 4:2:2 (requires PAL + Menus-Only, mutually exclusive with other --lab-* CP modes, supports Lab Wake-Heal)."
        ),
        requires_mode=("menus-only",),
        pal_only=True,
        ntsc_wake_heal_compatible=False,
        pal_wake_heal_compatible=True,
    ),
    Ff60EngineSpec(
        id="lowrs",
        cli_flag="--lab-lowrs",
        label="Low-Rolling-Shutter FF 4K (9.75 ms) & FF HD (6.50 ms)",
        badge="Wave 46 · 9.75 ms 4K · 6.50 ms HD · Lab Wake-Heal",
        target_cpu="CP",
        summary=(
            "Full-frame 4K 9.75 ms (23.98/25/29.97/50/59.94p) and full-frame HD 6.50 ms readout with zero "
            "av-cam/libmpr/DMM patches, toggled live in Image Stabilization → Rolling Shutter Lab "
            "(requires Menus-Only, works on NTSC & PAL, supports Lab Wake-Heal)."
        ),
        requires_mode=("menus-only",),
        pal_only=False,
        ntsc_wake_heal_compatible=True,
        pal_wake_heal_compatible=True,
    ),
)

FF60_ENGINES_BY_ID: dict[str, Ff60EngineSpec] = {e.id: e for e in FF60_ENGINES}

MODULE_TOGGLES: tuple[ModuleToggleSpec, ...] = (
    # --- Sensor & Video ---
    ModuleToggleSpec(
        key="play2560",
        cli_flag="--no-play2560",
        category="sensor_video",
        label="Universal Open Gate In-Camera Playback",
        short_label="OG Native Playback",
        description="Native 4K 3:2 / 2.40:1 / 1080p 3:2 playback, 90-vsync underflow grace & av-cam aspect compat.",
        hw_tag="DSP / L19",
        ram_impact="+3 steps · ~18 KB",
        open_gate_only=True,
        step_weight=3,
    ),
    ModuleToggleSpec(
        key="play57proxy",
        cli_flag="--no-play57proxy",
        category="sensor_video",
        label="5.7K / 6.9K Proxy Redirect & Cross-Codec Playback",
        short_label="5.7K/6.9K Playback",
        description="Instant proxy redirect, cross-codec reopen state machine, >256 KB moov & per-clip 2.40:1 aspect.",
        hw_tag="DSP / L19",
        ram_impact="+2 steps · ~14 KB",
        open_gate_only=True,
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="play_cinema",
        cli_flag="--no-play-cinema",
        category="sensor_video",
        label="Cinema Playback Compat Pack (24.000p & Pro-BR)",
        short_label="Cinema PB Compat",
        description="Preserves 2.40:1 aspect & Pro-Bitrate playback compatibility in libmpr + av-cam.",
        hw_tag="DSP / L19",
        ram_impact="Included w/ PB",
        open_gate_only=True,
        step_weight=0,
    ),
    ModuleToggleSpec(
        key="sd_speed_unlock",
        cli_flag="--no-sd-unlock",
        category="sensor_video",
        label="SD UHS-I / V30 / V60 / V90 Speed Class Unlock",
        short_label="SD Speed Unlock",
        description="Removes artificial V60/V90 card-class nag blocks for capable UHS-I V30+ cards while keeping C4/V10/FAT32 blocked.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~8 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="proxy_autogate",
        cli_flag="--no-proxy-autogate",
        category="sensor_video",
        label="Smart Proxy Auto-Gate + Wake-Resume Crash Guard",
        short_label="Proxy Auto-Gate + ExcMgr",
        description=(
            "Automatically mutes Proxy upstream in appFw.so on 100p/120p/240p/FF 4K 60p/Lab 2CORE modes while keeping "
            "24p/25p play57proxy ON (no manual Proxy=Off switch), plus dual ExcMgr INT_MIN Suspend-to-RAM resume crash guards (v32.2 Hook 3, 340 B cave)."
        ),
        hw_tag="AP / L19",
        ram_impact="+1 step · 340 B cave",
        step_weight=1,
    ),
    # --- Cinema Ergonomics ---
    ModuleToggleSpec(
        key="shutter",
        cli_flag="--no-shutter",
        category="ergonomics",
        label="Shutter Angle v22 (180° ↔ 1/50)",
        short_label="Shutter Angle v22",
        description="Zero-busy async Shutter Angle sync with deterministic 180° <-> 1/50 convergence & Flex Tv fix.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~12 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="cineei",
        cli_flag="--no-cineei",
        category="ergonomics",
        label="Dual-ISO 800 / 3200 True Cine EI v4",
        short_label="True Cine EI v4",
        description="Dual-CPU Base Sensitivity 800/3200 HCG/LCG lock, Cine EI Quick, full Focus Peaking at clean ISO 800 & zero +7EV banding.",
        hw_tag="AP + CP",
        ram_impact="+2 steps · ~16 KB",
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="fx3",
        cli_flag="--no-fx3",
        category="ergonomics",
        label="FX3 Workflow & Film Look Pack v3",
        short_label="FX3 Pack v3",
        description="FL2/FL3 Creative Looks, Embed LUT File, Cam ID + Reel# clip naming & Speed Boost.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~8 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="big6",
        cli_flag="--no-big6",
        category="ergonomics",
        label="Big6 Cinema Home Screen v2",
        short_label="Big6 Home v2",
        description="FX3/FX2 swipe-down Big6 cinema status screen with volatile RAM auto-default.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~10 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="big6_pro",
        cli_flag="--no-big6-pro",
        category="ergonomics",
        label="Big6 Pro UX + FX5 Amber/Gold Theme & Custom Keys",
        short_label="Big6 Pro + FX5",
        description="FX5 Amber/Gold cinema Big6 theme, 1-button HOME custom key, Swipe-Down Movie Fn, Swipe-Up dismiss & Preset Focus/Zoom 1..5.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~8 KB",
        step_weight=1,
        depends_on=("big6",),
    ),
    ModuleToggleSpec(
        key="main_ctrl",
        cli_flag="--no-main-ctrl",
        category="ergonomics",
        label="Main Control Cinema UX v2",
        short_label="Main Control v2",
        description="Cinema Scopes & Open Gate direct tiles on Main 1/2 screens with custom 70x60 icons.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~9 KB",
        step_weight=1,
        depends_on=("fx3",),
    ),
    ModuleToggleSpec(
        key="sleepers",
        cli_flag="--no-sleepers",
        category="ergonomics",
        label="14 Non-Licensed Cinema & AF Sleepers",
        short_label="14 Sleepers",
        description="16:9 Marker, Face Memory, Audio Vol 0-5, Vertical HUD, Power OFF w/ Monitor, Index 12/25 & more.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~6 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="flagship_sleepers",
        cli_flag="--no-flagship-sleepers",
        category="ergonomics",
        label="Flagship Sleepers (PP7/8/9, SFTP, Release Lag & Zoom)",
        short_label="Flagship Sleepers",
        description="7 verified Ver. 2.01 unlocks: PP7/8/9 S-Log2/3, Gamma Display Assist S-Log2, Release Lag Fastest/Stable, Power Zoom Speed + Fn/CK, FTPES/SFTP, USB Auto MSC/MTP, Background Defocus & Step Zoom CKs (0 NVRAM).",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~64 B cave",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="battery",
        cli_flag="--no-battery",
        category="ergonomics",
        label="3rd-Party Battery % Display Fix",
        short_label="Battery % Fix",
        description="Restores real percentage readout & clears caution nag while keeping charging/thermal 100% stock.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~4 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="auto_eshutter",
        cli_flag="--no-auto-eshutter",
        category="ergonomics",
        label="Electronic Shutter & Silent Mode in AUTO",
        short_label="AUTO E-Shutter",
        description="Unlocks Electronic Shutter, Silent Mode, and Shutter Type custom key in AUTO (iAUTO) mode with Flash & Long Exposure NR safeguards intact.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~4 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="cinema_pro",
        cli_flag="--no-cinema-pro",
        category="ergonomics",
        label="Cinema Pro Gems Pack",
        short_label="Cinema Pro Gems",
        description="11 non-licensed FX3/FX2/a1 II Fn, Custom Key, dial & monitor workflow unlocks.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~6 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="frontier",
        cli_flag="--no-frontier",
        category="ergonomics",
        label="Frontier Cinema Pack",
        short_label="Frontier Pack",
        description="Focus Mag during Bright Monitoring, S1/S2 Recall Custom Hold, Audio Level Display & 20s Power Save.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~6 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="cinema_lab",
        cli_flag="--no-cinema-lab",
        category="ergonomics",
        label="4-Group 'Cinema Lab' Top-Level Hub (68 Tools)",
        short_label="Cinema Lab Hub",
        description="Overflow-safe Tab 0 Cinema Lab hub split into 4 groups (every group <= 18): G01 Video (17 incl. REC Focus Mag), G02 Tools (18), G03 Pro Lab (15 incl. Rolling Shutter Lab, USB-C SSD, Split LUT, Video Pre-Record, Step Crop, X-Half Diptych & Ed25519 Provenance), and auto-hiding G04 Frontier (up to 18 opt-ins incl. Timecode Jam-Sync, FreeD VP & USB-C MIDI FIZ).",
        hw_tag="AP / L19+L37",
        ram_impact="+2 steps · ~29 KB",
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="digital_slate",
        cli_flag="--no-digital-slate",
        category="ergonomics",
        label="Digital TC Slate + SD Speed Bench & Shutter-Close Guard",
        short_label="TC Slate + SD Bench",
        description="Clapper slate with live TC, 1 kHz beep, Sensor Hours/Thermal/Pitch JSON, SD Write Benchmark & 1-tap Shutter-Close guard.",
        hw_tag="AP / L37",
        ram_impact="+1 step · ~28 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="evf_auto_debounce",
        cli_flag="--no-evf-debounce",
        category="ergonomics",
        label="EVF Auto:1 / Auto:2 Anti-Chest Debounce + LCD Lock",
        short_label="EVF Anti-Chest",
        description="500 ms EVF proximity debounce eliminates hip-level chest blackouts, plus LCD-Only Lock mode.",
        hw_tag="AP / L19+L37",
        ram_impact="+2 steps · ~24 KB",
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="session_snap",
        cli_flag="--no-session-snap",
        category="ergonomics",
        label="SD-Card Session Snapshot (Quick Save / Restore)",
        short_label="Session Snapshot",
        description=(
            "1-tap SD-card snapshot & restore of active Cinema Lab settings to /PRIVATE/CINEMALAB/SESSION_STATE.BIN "
            "(+ .JSON / SESSION_SLOT_A/B.BIN; session_snap_c2_v1, G01 #14, 0 B cave, 0 NAND, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~28 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="hw_ctrl",
        cli_flag="--no-hw-ctrl",
        category="ergonomics",
        label="Hardware Cinema Control (Front Tally LED + Bokeh Hybrid + 120 Hz EVF)",
        short_label="Cinema HW Control",
        description=(
            "Front physical REC Tally LED, Auto Bokeh-Safe Hybrid Shutter (>1/1000s e-shutter handover), "
            "Thermal LCD Auto-Dim & Force 120 Hz EVF (hw_cinema_ctrl_c2_v1, G01 #15, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~16 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="swipe_clean_ui",
        cli_flag="--no-swipe-clean-ui",
        category="ergonomics",
        label="2-Stage Touch-Swipe Clean UI",
        short_label="Swipe Clean UI",
        description=(
            "Wave 41 True 100% Zero-Icon Clean Glass Double-Swipe cleanly hides/restores ALL Shooting Info, "
            "stubborn Sony Movie/Stills bars & Custom HUD overlays even with 0 overlays while protecting Menus/Fn/Playback "
            "(swipe_clean_ui_c2_v1 + xpan_stills_c2_v1, 0 NVRAM)."
        ),
        hw_tag="AP / L19",
        ram_impact="+1 step · 1.2 KB cave",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="shutter_sound",
        cli_flag="--no-shutter-sound",
        category="ergonomics",
        label="Custom Electronic Shutter Sounds (5 Presets + SD WAV)",
        short_label="Shutter Sound",
        description=(
            "Silicon-proven in v41.0: 5 clean-room integer-DSP e-shutter presets (Leica M, Film SLR, Hasselblad, Contax G2, Soft Tick), "
            "read-only SD WAV loader (/PRIVATE/CINEMALAB/SHUTTER.WAV) & Row 6 Dial Switch SFX (shutter_sound_c2_v1, G02 #18, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="CP + L37",
        ram_impact="+1 step · ~26 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="vertical_ntsc",
        cli_flag="--no-vertical-ntsc",
        category="ergonomics",
        label="Native Vertical Display + Skip NTSC/PAL Popup (0 NVRAM)",
        short_label="Vertical UI + NTSC Skip",
        description=(
            "Native Sony Vertical Display toggle in Setup Tab 7 G06 (0 NVRAM) + automatic suppression of the "
            "NTSC/PAL wake-resume nag popup (vertical_ntsc_c2_v1, 0 B cave, ordered strictly after Sleepers/Big6 Pro)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~12 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    # --- Monitoring & Optics ---
    ModuleToggleSpec(
        key="scopes",
        cli_flag="--no-scopes",
        category="monitoring_optics",
        label="13-Mode NEON Cinema Scopes v4.1 + Auto-ETTR",
        short_label="Scopes v4.1 + ETTR",
        description="3-IPC persistent DMM (scope_dmm_yield) Waveform, Vectorscope, Parade, Histogram, False Color, IRE, EL Zone S-Log3, Astro Red & Auto-ETTR (v32.2 Movie-mode Display LUT + instant Tier B NEON fallback & 650 nm HUD tint).",
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~54 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="mlut_ram",
        cli_flag="--no-mlut-ram",
        category="monitoring_optics",
        label="20³ Spectral Hardware 3D MLUTs v4 (11 Stocks + 16 Pool)",
        short_label="HW 3D MLUTs v4",
        description="11 pure-integer spectral print-film & exposure IPSX LUTs (2383 D65/D55, Fuji 3513DI, ARRI Reveal, CineStill 800T, Tri-X, EL Zone, False Color) + 16-slot RAM pool (v32.2 volatile Movie Display LUT IPCs, 0 NAND/NVRAM).",
        hw_tag="IPSX / L37",
        ram_impact="+1 step · ~36 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="frame_guides",
        cli_flag="--no-frame-guides",
        category="monitoring_optics",
        label="12 Dual-Aspect Frame Guides + 23 Composition Grids",
        short_label="Guides & 23 Grids",
        description="Dual cinema aspect guides, 6 HUD-preserving NEON mattes & Master 23-Grid Composition Atlas.",
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~38 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="dsq",
        cli_flag="--no-dsq",
        category="monitoring_optics",
        label="Universal EVF / LCD / HDMI Anamorphic De-Squeeze",
        short_label="De-Squeeze 1.33-2x",
        description="Live EVF, Rear LCD, HDMI & Playback de-squeeze (1.33x..2.0x + V) with cached fast switching & per-clip aspect coherence.",
        hw_tag="CP + L37",
        ram_impact="+2 steps · ~24 KB",
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="tkhd_dsq",
        cli_flag="--no-tkhd-dsq",
        category="monitoring_optics",
        label="Anamorphic Video MP4 Auto-Desqueeze (tkhd)",
        short_label="MP4 Auto-Desqueeze",
        description="Writes exact anamorphic display aspect into recorded MP4 headers so clips open auto-desqueezed in Resolve, Premiere, Final Cut Pro & QuickTime (100% pass-through when De-Squeeze is Off).",
        hw_tag="DSP / L19",
        ram_impact="+1 step · 228 B cave",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="focus_rack",
        cli_flag="--no-focus-rack",
        category="monitoring_optics",
        label="Focus Rack A↔B + Hyperfocal Lock + AF Limiter A–B",
        short_label="Focus Rack + AF Limiter",
        description="Closed-loop E-mount A↔B pulls, Hyperfocal Servo Lock, universal AF Focus Range Limiter A–B, v32.2 Off (Standby) default, single-tap 1:1 punch-in exit & live distance HUD.",
        hw_tag="AP / L37",
        ram_impact="+1 step · ~32 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="lcd_d65_cal",
        cli_flag="--no-lcd-cal",
        category="monitoring_optics",
        label="Rear LCD D65 Studio & Warm Cinema Calibration",
        short_label="LCD D65 Cal",
        description="Hardware 23-slot Rear LCD Panel-0 D65 & Warm Cinema calibration LUTs (EVF stays 100% stock).",
        hw_tag="LCD / L37",
        ram_impact="+1 step · ~18 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="focusmap_og",
        cli_flag="--no-focusmap-og",
        category="monitoring_optics",
        label="Native Focus Map 45/45 Open Gate Fix",
        short_label="Focus Map 45/45",
        description="Full edge-to-edge 3:2 Open Gate Focus Map coverage (1-word cpapp fix, bit-identical in 16:9).",
        hw_tag="CP / L16",
        ram_impact="+1 step · ~4 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="markers_og",
        cli_flag="--no-markers-og",
        category="monitoring_optics",
        label="Open Gate & CinemaScope Shooting Markers",
        short_label="OG Markers",
        description="Native Sony Aspect Markers, Safety Zone, Guideframe, REC border & free Grid Lines 1..4 in 3:2/2.4:1.",
        hw_tag="AP / L19",
        ram_impact="+1 step · ~8 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="ghost_overlay",
        cli_flag="--no-ghost-overlay",
        category="monitoring_optics",
        label="Continuity Ghost / Onion-Skin & Spot IRE Meter",
        short_label="Continuity Ghost + IRE",
        description=(
            "In-camera ARM64 NEON Continuity Ghost (Onion Skin 30%/50%, Split-Wipe 50/50, Edge-Diff alignment) "
            "& Live Center Spot IRE / S-Log3 Stop Meter (ghost_overlay_c2_v1, G02 #15, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~34 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="pro_audio_lab",
        cli_flag="--no-pro-audio",
        category="monitoring_optics",
        label="Pro Audio Lab (VU + Phase + Scope + 1 kHz + SMPTE LTC)",
        short_label="Pro Audio + LTC",
        description=(
            "In-camera stereo VU meters with peak hold, L/R phase correlation, live audio scope, 1 kHz -20 dB tone, "
            "SMPTE ST 12-1 LTC WAV & Row 6 Dual-Mono -12 dB Safety Track + True-Peak Limiter (pro_audio_lab_c2_v1, G02 #16, 0 B cave)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~36 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="cinema_vitals",
        cli_flag="--no-cinema-vitals",
        category="monitoring_optics",
        label="Cinema Vitals HUD + 48 °C Thermal Shield + Black Box",
        short_label="Cinema Vitals + Shield",
        description=(
            "Live temp/battery/SD vitals pill, 2-axis cine level, automatic 48 °C Thermal Shield "
            "& /PRIVATE/CINEMALAB/THERMAL_LOG.CSV black-box logger (cinema_vitals_c2_v1, G02 #17, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~32 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="cine_fiz",
        cli_flag="--no-cine-fiz",
        category="monitoring_optics",
        label="4-Point Programmable Cinema FIZ Focus Cue Sequencer",
        short_label="4-Point Cine FIZ",
        description=(
            "4-point programmable A→B→C→D E-mount focus cue sequencer with S-curve easing, 0.5–10 s durations, "
            "dwell timers & HUD progress bar (cine_fiz_cue_c2_v1, G01 #16, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~32 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    # --- Color & Stills ---
    ModuleToggleSpec(
        key="film_rolls",
        cli_flag="--no-film-rolls",
        category="color_stills",
        label="Photochemical Film Rolls (12 Looks, >3× Faster Bulk)",
        short_label="12 Film Rolls",
        description="12 calibrated Fuji/Kodak/Ricoh looks with >3× faster 61 KB bulk Film Rolls switching, live Cetus ISP refresh, 6-slot CL auto-restore & Photo==Movie parity.",
        hw_tag="ISP / L37",
        ram_impact="+1 step · ~61 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="film_recipes",
        cli_flag="--no-film-recipes",
        category="color_stills",
        label="9 Atomic Film Recipes",
        short_label="9 Film Recipes",
        description="One-tap Fuji/Leica/Kodak recipes combining Film Roll + pure-RAM WB Shift + Stills FX + XPAN.",
        hw_tag="AP / L37",
        ram_impact="+1 step · ~26 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="xpan",
        cli_flag="--no-xpan",
        category="color_stills",
        label="XPAN 65:24 & 2.35:1 Stills + Telemetry HUD",
        short_label="XPAN + Pro HUD",
        description="True panoramic stills crop + 60 fps Cinema Telemetry HUD compositor (optics, DoF, thermal, toasts).",
        hw_tag="CP + L37",
        ram_impact="+2 steps · ~48 KB",
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="stills_fx",
        cli_flag="--no-stills-fx",
        category="color_stills",
        label="Anamorphic Stills JPEG Export + 33 MP Double Exposure + Film FX",
        short_label="Stills FX + Anamorphic",
        description="Instant 1.33x–2.0x anamorphic de-squeezed JPEG export, sub-second NEON Loeffler DCT 35mm grain (0..9 + /DCIM/101CLEAN/), highlight halation & 33 MP Double Exposure.",
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~58 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="pixel_shift",
        cli_flag="--no-pixel-shift",
        category="color_stills",
        label="Zero-NVRAM Pixel Shift Multi Shooting (4/16-Shot)",
        short_label="Pixel Shift 4/16",
        description="100% volatile RAM-only 4/16-shot 14-bit ARW sequencer with Sony MakerNote GroupID tags (zero-motion RAW NR burst; Wave 42 Bonobo DSP forensics proved factory 3-coil Hall gains are zeroed on a7C II).",
        hw_tag="AP / L37",
        ram_impact="+1 step · ~16 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="precap_timeshift",
        cli_flag="--no-precap-timeshift",
        category="color_stills",
        label="Native CP Pre-Capture Timeshift (0.3s–1.0s)",
        short_label="Pre-Capture Ring",
        description="Zero-BKID volatile CP hook + 500-node RAM pre-capture ring buffer (0.3s–1.0s on S1/AF-ON, zero BKID writes, zero conflict with Sleepers).",
        hw_tag="CP + L37",
        ram_impact="+2 steps · ~34 KB",
        step_weight=2,
    ),
    ModuleToggleSpec(
        key="cinema_textures",
        cli_flag="--no-cinema-textures",
        category="color_stills",
        label="ARRI-Style Optical Cinema Textures (6 Profiles)",
        short_label="Cinema Textures",
        description="Decoupled Luma-NR & YAP micro-contrast profiles (Stock (Off) default, G733 500T, P180 Pro-Mist, D210, S16) keeping Chroma NR & EVF 100% stock.",
        hw_tag="ISP / L37",
        ram_impact="+1 step · ~18 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="astro_macro_lab",
        cli_flag="--no-astro-macro",
        category="color_stills",
        label="Astro & Macro Lab (Bulb / Focus Stacker / Star HFR)",
        short_label="Astro & Macro Lab",
        description="Native >30s thermal-guarded Bulb Intervalometer, Optical-DoF A↔B Focus Stacker & 650 nm Star HFR Focus Meter.",
        hw_tag="AP / L37",
        ram_impact="+1 step · ~36 KB",
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="film_fx_live",
        cli_flag="--no-film-fx-live",
        category="color_stills",
        label="Live Film FX (NEON Halation & 35mm Grain)",
        short_label="Live Film FX",
        description=(
            "Real-time Cortex-A53 NEON wide-radius red-orange halation & 35mm band-pass grain preview on EVF/LCD "
            "(film_fx_live_c2_v1, 7 presets, 0 B cave, HUD-preserving, yields to False Color/EL Zone)."
        ),
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~28 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="motion_lab",
        cli_flag="--no-motion-lab",
        category="color_stills",
        label="Motion & Time Lab (1/12800 s E-Shutter + Smooth Refl + Holy-Grail)",
        short_label="Motion & Time Lab",
        description=(
            "Wave 49 canonical libInfraFsys.so SD fix + universal 14-bit/12-bit silicon-safe 1/12800 s E-Shutter (Row 3, Mechanical 1/4000 s protected), "
            "plus ARM64 NEON Smooth Reflection stacker, Holy-Grail exposure ramping & Focus HyperTL (0 B cave, menu-safe)."
        ),
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~31 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="raw_stack",
        cli_flag="--no-raw-stack",
        category="color_stills",
        label="14-Bit Live Digital ND4–ND64 + RAW NR v3 NEON + CinemaDNG 1.4",
        short_label="Live ND4–64 + RAW NR",
        description=(
            "Wave 48 14-bit computational Live Digital ND (ND4/ND8/ND16/ND32/ND64) + ARM64 NEON Bayer RAW stacker "
            "(+41.62 dB ghost suppression, HDR, Pixel Shift & CinemaDNG 1.4 /DCIM/104CDNG/, raw_stack_c2_v1, 0 B cave)."
        ),
        hw_tag="NEON / L37",
        ram_impact="+1 step · ~50 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    # --- Wave 33.0 Pro Lab (G03 #1..#6 Default-ON) ---
    ModuleToggleSpec(
        key="ddx_badpixel",
        cli_flag="--no-ddx",
        category="sensor_video",
        label="Bad-Pixel DDX Defective-Pixel Remapper (Open Gate & FF 60p)",
        short_label="Bad-Pixel DDX",
        description=(
            "Live volatile CP DB0/DB1 defective-pixel projection tracking Open Gate & FF 4K 60p crops "
            "(ddx_badpixel_c2_v1, G03 #1, 0x02A3, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="CP + L37",
        ram_impact="+1 step · ~28 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="auto_recog",
        cli_flag="--no-auto-recog",
        category="ergonomics",
        label="Auto Subject AI Auto-Recognition Switcher",
        short_label="Auto Subject AI",
        description=(
            "Automatic Human / Animal / Bird / Vehicle subject-recognition switcher driven by live tracking telemetry "
            "(auto_recog_c2_v1, G03 #2, 0x00A8, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~21 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="focus_hold",
        cli_flag="--no-focus-hold",
        category="monitoring_optics",
        label="Focus-Hold Pro (AF-Lock Latch & Smart Focus Trigger)",
        short_label="Focus-Hold Pro",
        description=(
            "Programmable Lens Focus-Hold button latch, live distance readout & AF-Lock workflows "
            "(focus_hold_c2_v1, G03 #3, 0x0268, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~21 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="ultra_hdr",
        cli_flag="--no-ultra-hdr",
        category="color_stills",
        label="ISO 21496-1 Ultra HDR Gain Map & Playback Badge",
        short_label="Ultra HDR",
        description=(
            "In-camera ISO 21496-1 Ultra HDR JPEG gain-map encoder (+1.5/+2.0/+3.0 EV, Night Pure HDR) with Playback UHDR badge "
            "(ultra_hdr_c2_v1, G03 #4, 0x0175, <=3 open FDs, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~45 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="ibis_assist",
        cli_flag="--no-ibis-assist",
        category="monitoring_optics",
        label="IBIS Stability Box (≤1/15 s) & Zoom Focal-Length Pill",
        short_label="IBIS Assist",
        description=(
            "Live 3-axis Hall sensor stability reticle at slow shutter speeds (<=1/15 s) + transient zoom focal-length pill "
            "(ibis_assist_c2_v1, G03 #5, 0x02A6, read-only CP DMA, 0 B cave, 0 NVRAM)."
        ),
        hw_tag="CP + L37",
        ram_impact="+1 step · ~24 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="menu_icons_ux",
        cli_flag="--no-menu-icons",
        category="ergonomics",
        label="6-Tile Cinema Command Deck (2× C2) + NATV Controls + 50 Icons",
        short_label="Command Deck & UX",
        description=(
            "Native 6-Tile LiveView Cinema Command Deck (2x C2/Trash on Main UI Thread cycling Scopes, Guides, De-Squeeze, all 9 Film Recipes LIVE, Digital Slate & Clean Glass), "
            "plus NATV interactive controls across 19+ modules, 50 native 70x60 Sony UXC icons (incl. all G03 Pro Lab additions), Playback Roll ID, Dual-DISP & 2xISO (menu_icons_ux_c2_v1, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · ~27 KB",
        open_gate_only=False,
        step_weight=1,
    ),
    ModuleToggleSpec(
        key="rec_mag",
        cli_flag="--no-rec-mag",
        category="ergonomics",
        label="Live Focus Magnifier During Movie REC (G01 #17)",
        short_label="REC Focus Mag",
        description=(
            "Wave 43 Live Focus Magnifier During Movie REC: lifts Sony's Movie-REC punch-in lockout strictly during "
            "normal Movie recording while keeping the sensor and video encoder untouched, hard-refuses S&Q mode, exits "
            "cleanly on Movie Stop, and displays a live REC pill plus read-only Probe row "
            "(rec_mag_c2_v1, G01 #17, 200 B cave 0x01654800, 0 NVRAM)."
        ),
        hw_tag="AP / L37",
        ram_impact="+1 step · 200 B cave",
        open_gate_only=False,
        step_weight=1,
    ),
)

MODULES_BY_KEY: dict[str, ModuleToggleSpec] = {m.key: m for m in MODULE_TOGGLES}

PRO_BITRATE_MODES = frozenset({"4k", "menus-only"})
PAL_ONLY_MODES = frozenset({"6.1k", "6.5k", "5.7k-4x3"})
HIGH_RES_MODES = frozenset({"multi", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3"})
ALLOWED_ACTIONS = frozenset({"selftest", "go", "dry-run", "telemetry", "putback"})

PRESETS: tuple[PresetSpec, ...] = (
    PresetSpec(
        id="flagship",
        label="Cinema Flagship",
        badge="Recommended",
        tagline="REC Focus Mag, 6-Mode Open Gate, FF 4K 60p, 6-Tile Command Deck, 1/12800 s E-Shutter & Scopes v4.1.",
        config={
            "mode": "multi",
            "ff60_engine": "gate2g",
            "wake_heal": True,
            "pro_bitrate": False,
            "hevc25": False,
            "hevc30": False,
            "si": False,
            "si_hevc": False,
            "legacy_4k": False,
            "precap": False,
            "af_spot": False,
            "tune_grain": False,
            "imola_master": False,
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
            "rs_gyro": False,
            "usb_ssd": False,
            "split_lut": False,
            "cache_rec": False,
            "step_crop": False,
            "xhalf": False,
            "provenance": False,
            "unlock_lang": False,
            "force_english": False,
            "unfilter_lens": False,
            "arcade": False,
            "disabled_modules": [],
        },
    ),
    PresetSpec(
        id="gate1_baseline",
        label="Proven Baseline",
        badge="12-Bit Stable",
        tagline="6-Mode Open Gate, proven 12-bit FF 4K 60p & complete Cinema Lab suite.",
        config={
            "mode": "multi",
            "ff60_engine": "gate1",
            "wake_heal": False,
            "pro_bitrate": False,
            "hevc25": False,
            "hevc30": False,
            "si": False,
            "si_hevc": False,
            "legacy_4k": False,
            "precap": False,
            "af_spot": False,
            "tune_grain": False,
            "imola_master": False,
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
            "rs_gyro": False,
            "usb_ssd": False,
            "split_lut": False,
            "cache_rec": False,
            "step_crop": False,
            "xhalf": False,
            "provenance": False,
            "unlock_lang": False,
            "force_english": False,
            "unfilter_lens": False,
            "arcade": False,
            "disabled_modules": [],
        },
    ),
    PresetSpec(
        id="menus_only",
        label="Menus Only",
        badge="Stock 16:9",
        tagline="Unmodified 16:9 video with scopes, Shutter Angle, Cine EI, Spectral LUTs & Motion Lab.",
        config={
            "mode": "menus-only",
            "ff60_engine": "stock_s35",
            "wake_heal": False,
            "pro_bitrate": True,
            "hevc25": False,
            "hevc30": False,
            "si": False,
            "si_hevc": False,
            "legacy_4k": False,
            "precap": False,
            "af_spot": False,
            "tune_grain": False,
            "imola_master": False,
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
            "rs_gyro": False,
            "usb_ssd": False,
            "split_lut": False,
            "cache_rec": False,
            "step_crop": False,
            "xhalf": False,
            "provenance": False,
            "unlock_lang": False,
            "force_english": False,
            "unfilter_lens": False,
            "arcade": False,
            "disabled_modules": [],
        },
    ),
    PresetSpec(
        id="custom",
        label="Custom Build",
        badge="Custom",
        tagline="Custom capture mode, high-FPS engine, and individual module selection.",
        config={},
    ),
)

PRESETS_BY_ID: dict[str, PresetSpec] = {p.id: p for p in PRESETS}

FILM_STILLS_KEEP_MODULES: frozenset[str] = frozenset({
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
    "flagship_sleepers",
    "battery",
    "auto_eshutter",
    "evf_auto_debounce",
    "proxy_autogate",
    "session_snap",
    "swipe_clean_ui",
    "hw_ctrl",
    "shutter_sound",
    "vertical_ntsc",
})

FILM_ROLL_BANKS: dict[str, tuple[dict[str, str], ...]] = {
    "stock_sony": (
        {"slot": "VV2", "name": "Sony VV2", "tone": "Clean vivid neutral"},
        {"slot": "FL", "name": "Sony FL", "tone": "Crisp contrast & matte shadows"},
        {"slot": "FL2", "name": "Native FL2", "tone": "Soft pastel nostalgic film"},
        {"slot": "FL3", "name": "Native FL3", "tone": "Rich saturated daylight film"},
        {"slot": "IN", "name": "Sony IN", "tone": "Muted matte instant print"},
        {"slot": "SH", "name": "Sony SH", "tone": "Airy high-key soft tone"},
    ),
    "fuji_ricoh": (
        {"slot": "VV2", "name": "Classic Chrome", "tone": "Muted blues, editorial documentary"},
        {"slot": "FL", "name": "Classic Neg", "tone": "Hard warm-cyan street negative"},
        {"slot": "FL2", "name": "Reala Ace", "tone": "True-to-life skin & gentle rolloff"},
        {"slot": "FL3", "name": "Nostalgic Neg", "tone": "Amber highlights, deep shadow body"},
        {"slot": "IN", "name": "Velvia 50", "tone": "High-chroma landscape slide"},
        {"slot": "SH", "name": "Ricoh Positive", "tone": "Punchy deep blues & crisp street"},
    ),
    "kodak_cine": (
        {"slot": "VV2", "name": "Portra 400", "tone": "Warm skin latitude & soft grain"},
        {"slot": "FL", "name": "Gold 200", "tone": "Golden nostalgia & warm midtones"},
        {"slot": "FL2", "name": "Kodachrome 64", "tone": "Archival reds & deep neutral blacks"},
        {"slot": "FL3", "name": "CineStill 800T", "tone": "3200K tungsten cool shadows & halation"},
        {"slot": "IN", "name": "Ektar 100", "tone": "Fine-grain vivid scarlet & cobalt"},
        {"slot": "SH", "name": "Aerocolor 2460", "tone": "Aerial daylight clarity & amber glow"},
    ),
}


def build_film_stills_config(pal: bool = False) -> SuiteConfig:
    """Return a validated, 0-NAND Film & Stills Quick Mode configuration."""
    disabled = frozenset(m.key for m in MODULE_TOGGLES if m.key not in FILM_STILLS_KEEP_MODULES)
    return SuiteConfig(
        mode="menus-only",
        pal=bool(pal),
        ff60_engine="stock_s35",
        wake_heal=False,
        pro_bitrate=False,
        disabled_modules=disabled,
    )


@dataclass(frozen=True)
class SuiteConfig:
    """Validated Studio Hub configuration synced 1:1 with apply_a7cii_suite.py flags."""

    mode: str = "multi"
    pal: bool = False
    ff60_engine: str = "gate2g"  # gate2g | gate1 | stock_s35 | highfps_scope | pal50_ff | scope120p | og1080_hfr | gate3_pal50
    wake_heal: bool = True
    pro_bitrate: bool = False
    hevc25: bool = False
    hevc30: bool = False
    si: bool = False
    si_hevc: bool = False
    legacy_4k: bool = False
    precap: bool = False
    af_spot: bool = False
    tune_grain: bool = False
    imola_master: bool = False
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
    rs_gyro: bool = False
    usb_ssd: bool = False
    split_lut: bool = False
    cache_rec: bool = False
    step_crop: bool = False
    xhalf: bool = False
    provenance: bool = False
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


def _wake_heal_pool_matches(cfg: SuiteConfig) -> bool:
    """Return True when apply_a7cii_suite.py would auto-bind Flagship Wake-Heal unless --no-wake-heal is passed."""
    if cfg.mode != "multi":
        return False
    for req_key in ("xpan", "dsq", "focusmap_og", "cineei"):
        if req_key in cfg.disabled_modules:
            return False
    family = cfg.effective_family()
    return (family == "NTSC" and cfg.ff60_engine == "gate2g") or (family == "PAL" and cfg.ff60_engine == "gate1")


def _lab_wake_heal_eligible(cfg: SuiteConfig) -> bool:
    """Return True when Universal Lab Wake-Heal (cp_wake_heal_lab_c2_v1) is supported."""
    if cfg.mode != "menus-only" or cfg.ff60_engine not in LAB_WAKE_HEAL_ENGINES:
        return False
    if "xpan" in cfg.disabled_modules or cfg.af_spot:
        return False
    family = cfg.effective_family()
    if cfg.ff60_engine in ("og30p_4k", "scope30p_12b", "og6k30p_scope") and family != "NTSC":
        return False
    if FF60_ENGINES_BY_ID[cfg.ff60_engine].pal_only and family != "PAL":
        return False
    return True


def wake_heal_eligibility(cfg: SuiteConfig) -> dict[str, Any]:
    """Return exact Suspend-to-RAM CP Wake-Heal eligibility (Flagship pool OR Wave 30 Lab Wake-Heal)."""
    family = cfg.effective_family()
    missing: list[str] = []

    if cfg.mode == "menus-only" and cfg.ff60_engine in LAB_WAKE_HEAL_ENGINES:
        eng = FF60_ENGINES_BY_ID[cfg.ff60_engine]
        if "xpan" in cfg.disabled_modules:
            missing.append("Requires 'XPAN + Pro HUD' enabled")
        if cfg.af_spot:
            missing.append("Incompatible with opt-in Custom Spot AF (--af-spot) on CP RX cave 0x00C2FD98")
        if cfg.ff60_engine in ("og30p_4k", "scope30p_12b", "og6k30p_scope") and family != "NTSC":
            missing.append(f"{eng.label} targets NTSC 29.97p")
        if eng.pal_only and family != "PAL":
            missing.append(f"{eng.label} requires PAL region")
        return {
            "eligible": len(missing) == 0,
            "pool_matches": False,
            "is_lab_wake_heal": True,
            "enabled": bool(cfg.wake_heal),
            "active": bool(cfg.wake_heal and len(missing) == 0),
            "family": family,
            "pool_design": "cp_wake_heal_lab_c2_v1",
            "pool_label": f"Universal Lab Wake-Heal ({eng.label})",
            "missing_prerequisites": missing,
        }

    if cfg.mode != "multi":
        missing.append("Requires Capture Mode = 6-Mode Live Open Gate (--mode multi) or a Wave 30 Lab Silicon Mode")
    for req_key, req_name in (
        ("xpan", "XPAN + Pro HUD"),
        ("dsq", "Anamorphic De-Squeeze"),
        ("focusmap_og", "Focus Map 45/45 Fix"),
        ("cineei", "True Cine EI v4"),
    ):
        if req_key in cfg.disabled_modules:
            missing.append(f"Requires '{req_name}' enabled")
    if cfg.af_spot:
        missing.append("Incompatible with opt-in Custom Spot AF (--af-spot) outside the 7-module Wake-Heal pool")

    if family == "NTSC":
        if cfg.ff60_engine != "gate2g":
            missing.append("NTSC Wake-Heal pool targets Gate 2G v2 (--lab-ff60p-2f)")
        pool_design = "cp_wake_heal_c2_v1"
        pool_label = "NTSC Multi + Gate 2G v2 (7 Pooled CP Modules)"
    else:
        if cfg.ff60_engine != "gate1":
            missing.append("PAL Wake-Heal pool targets Gate 1 Proven Baseline")
        pool_design = "cp_wake_heal_pal_c2_v1"
        pool_label = "PAL Multi + Gate 1 Baseline (7 Pooled CP Modules)"

    return {
        "eligible": len(missing) == 0,
        "pool_matches": _wake_heal_pool_matches(cfg),
        "is_lab_wake_heal": False,
        "enabled": bool(cfg.wake_heal),
        "active": bool(cfg.wake_heal and len(missing) == 0),
        "family": family,
        "pool_design": pool_design,
        "pool_label": pool_label,
        "missing_prerequisites": missing,
    }


def validate_config(cfg: SuiteConfig) -> list[str]:
    """Pure validator mirroring apply_a7cii_suite.py conflict rules. Never raises."""
    errors: list[str] = []

    if cfg.mode not in MODES_BY_ID:
        errors.append(f"Unknown mode '{cfg.mode}'.")
        return errors

    if cfg.ff60_engine not in FF60_ENGINES_BY_ID:
        errors.append(f"Unknown FF 60p / High-FPS engine '{cfg.ff60_engine}'.")
        return errors

    family = cfg.effective_family()
    unknown_mods = sorted(k for k in cfg.disabled_modules if k not in MODULES_BY_KEY)
    if unknown_mods:
        errors.append(f"Unknown module key(s): {', '.join(unknown_mods)}.")

    if cfg.si and cfg.si_hevc:
        errors.append("Choose either --si or --si-hevc, not both.")
    if (cfg.si or cfg.si_hevc) and cfg.mode != "5.7k":
        errors.append("--si and --si-hevc are only valid with mode '5.7k'.")
    if cfg.legacy_4k and cfg.mode != "4k":
        errors.append("--legacy-4k is only valid with mode '4k'.")

    if cfg.pro_bitrate and cfg.mode not in PRO_BITRATE_MODES:
        errors.append(
            "--pro-bitrate is strictly valid only with mode '4k' or 'menus-only' "
            "('--mode multi' already includes 4K Pro Bitrate 200M/280M/150M natively)."
        )

    if cfg.hevc25 and cfg.hevc30:
        errors.append("Choose either --hevc25 (PAL 25p) or --hevc30 (NTSC 30p), not both.")

    if cfg.hevc25:
        if cfg.mode == "shutter-only":
            errors.append("--hevc25 is not valid with mode 'shutter-only'.")
        elif family != "PAL":
            errors.append("--hevc25 requires PAL region (switch Region to PAL or use --hevc30 for NTSC).")
        elif cfg.mode == "6.5k":
            errors.append("--hevc25 is incompatible with 6.5K (6.5K records 4:2:0 8-bit 100M).")
        elif cfg.si or cfg.si_hevc:
            errors.append("--hevc25 cannot be combined with --si or --si-hevc.")

    if cfg.hevc30:
        if cfg.mode == "shutter-only":
            errors.append("--hevc30 is not valid with mode 'shutter-only'.")
        elif family != "NTSC":
            errors.append("--hevc30 requires NTSC region (switch Region to NTSC or use --hevc25 for PAL).")
        elif cfg.si or cfg.si_hevc:
            errors.append("--hevc30 cannot be combined with --si or --si-hevc.")

    if cfg.precap:
        if cfg.mode == "shutter-only":
            errors.append("--precap is not valid with mode 'shutter-only'.")
        elif "sleepers" not in cfg.disabled_modules:
            errors.append(
                "--precap requires disabling '14 Non-Licensed Sleepers' (--no-sleepers): "
                "both share parent container 0x5a595f4."
            )

    if cfg.af_spot and cfg.mode == "shutter-only":
        errors.append("--af-spot is not valid with mode 'shutter-only'.")
    if cfg.tune_grain and cfg.mode == "shutter-only":
        errors.append("--tune-grain is not valid with mode 'shutter-only'.")
    if cfg.imola_master and cfg.mode == "shutter-only":
        errors.append("--imola-master is not valid with mode 'shutter-only'.")
    if cfg.imola_master and cfg.tune_grain:
        errors.append("Choose either --imola-master (recommended Wave 27) or legacy --tune-grain, not both.")
    if cfg.bt_mic and cfg.mode == "shutter-only":
        errors.append("--bt-mic is not valid with mode 'shutter-only'.")
    if cfg.bt_a2dp and cfg.mode == "shutter-only":
        errors.append("--bt-a2dp is not valid with mode 'shutter-only'.")
    if cfg.bt_earbud_mic and cfg.mode == "shutter-only":
        errors.append("--bt-earbud-mic is not valid with mode 'shutter-only'.")
    if cfg.field_triggers and cfg.mode == "shutter-only":
        errors.append("--field-triggers is not valid with mode 'shutter-only'.")
    if cfg.vintage_lens and cfg.mode == "shutter-only":
        errors.append("--vintage-lens is not valid with mode 'shutter-only'.")
    if cfg.wifi_gallery and cfg.mode == "shutter-only":
        errors.append("--wifi-gallery is not valid with mode 'shutter-only'.")
    if cfg.apple_live_photo and cfg.mode == "shutter-only":
        errors.append("--apple-live-photo is not valid with mode 'shutter-only'.")
    if cfg.face_af_burst and cfg.mode == "shutter-only":
        errors.append("--face-af-burst is not valid with mode 'shutter-only'.")
    if cfg.melanin_lab and cfg.mode == "shutter-only":
        errors.append("--melanin-lab is not valid with mode 'shutter-only'.")
    if cfg.af_pro and cfg.mode == "shutter-only":
        errors.append("--af-pro is not valid with mode 'shutter-only'.")
    if cfg.usb_mic and cfg.mode == "shutter-only":
        errors.append("--usb-mic is not valid with mode 'shutter-only'.")
    if cfg.qr_labs and cfg.mode == "shutter-only":
        errors.append("--qr-labs is not valid with mode 'shutter-only'.")
    if cfg.srt_monitor and cfg.mode == "shutter-only":
        errors.append("--srt-monitor is not valid with mode 'shutter-only'.")
    if cfg.anamorphic_ibis:
        if cfg.mode == "shutter-only":
            errors.append("--anamorphic-ibis is not valid with mode 'shutter-only'.")
        if cfg.ff60_engine in ("allfps", "og58k_50p", "og1080_hfr", "lowrs"):
            errors.append(
                f"--anamorphic-ibis cannot be combined with '{cfg.ff60_engine}': "
                "both occupy CP executable cave 0x00C2FD00..0x00C2FD3F."
            )
    if cfg.tc_jamsync and cfg.mode == "shutter-only":
        errors.append("--tc-jamsync is not valid with mode 'shutter-only'.")
    if cfg.freed_vp and cfg.mode == "shutter-only":
        errors.append("--freed-vp is not valid with mode 'shutter-only'.")
    if cfg.midi_fiz and cfg.mode == "shutter-only":
        errors.append("--midi-fiz is not valid with mode 'shutter-only'.")
    if cfg.instax_print and cfg.mode == "shutter-only":
        errors.append("--instax-print is not valid with mode 'shutter-only'.")
    if cfg.rs_gyro and cfg.mode == "shutter-only":
        errors.append("--rs-gyro is not valid with mode 'shutter-only'.")
    if cfg.usb_ssd and cfg.mode == "shutter-only":
        errors.append("--usb-ssd is not valid with mode 'shutter-only'.")
    if cfg.split_lut and cfg.mode == "shutter-only":
        errors.append("--split-lut is not valid with mode 'shutter-only'.")
    if cfg.cache_rec and cfg.mode == "shutter-only":
        errors.append("--cache-rec is not valid with mode 'shutter-only'.")
    if cfg.step_crop and cfg.mode == "shutter-only":
        errors.append("--step-crop is not valid with mode 'shutter-only'.")
    if cfg.xhalf and cfg.mode == "shutter-only":
        errors.append("--xhalf is not valid with mode 'shutter-only'.")
    if cfg.provenance and cfg.mode == "shutter-only":
        errors.append("--provenance is not valid with mode 'shutter-only'.")
    if cfg.unlock_lang and cfg.force_english:
        errors.append(
            "Choose either --unlock-lang (unlock all 34 languages in Setup menu) or "
            "--force-english (unlock all 34 languages + switch active UI to English immediately), not both."
        )
    if (cfg.unlock_lang or cfg.force_english) and cfg.mode == "shutter-only":
        errors.append("--unlock-lang and --force-english are not valid with mode 'shutter-only'.")
    if cfg.unfilter_lens and cfg.mode == "shutter-only":
        errors.append("--unfilter-lens is not valid with mode 'shutter-only'.")
    if cfg.arcade and cfg.mode == "shutter-only":
        errors.append("--arcade is not valid with mode 'shutter-only'.")

    eng = FF60_ENGINES_BY_ID[cfg.ff60_engine]
    if cfg.mode != "shutter-only":
        if cfg.mode not in eng.requires_mode:
            errors.append(
                f"Engine '{eng.label}' requires mode in {{{', '.join(eng.requires_mode)}}} (current: '{cfg.mode}')."
            )
        if eng.pal_only and family != "PAL":
            errors.append(f"Engine '{eng.label}' requires PAL region (--pal).")
        if cfg.ff60_engine in ("og30p_4k", "scope30p_12b", "og6k30p_scope") and family != "NTSC":
            errors.append(f"Engine '{eng.label}' targets NTSC 29.97p (switch Region to NTSC).")

        if "big6" in cfg.disabled_modules and "big6_pro" not in cfg.disabled_modules:
            errors.append("Disabling Big6 Home v2 (--no-big6) also requires disabling Big6 Pro UX (--no-big6-pro).")
        if "fx3" in cfg.disabled_modules and "main_ctrl" not in cfg.disabled_modules:
            errors.append("Disabling FX3 Pack v3 (--no-fx3) also requires disabling Main Control v2 (--no-main-ctrl).")

    if cfg.wake_heal:
        elig = wake_heal_eligibility(cfg)
        if not elig["eligible"]:
            errors.append(
                "No-Battery-Pull Wake-Heal prerequisites not met: "
                + "; ".join(elig["missing_prerequisites"])
                + "."
            )

    if cfg.clear_result:
        if not HEX64_RE.fullmatch(cfg.clear_result):
            errors.append("--clear-result must be a 64-character hex SHA-256 digest.")
    if cfg.remove_library:
        if not HEX64_RE.fullmatch(cfg.remove_library):
            errors.append("--remove-library must be a 64-character hex SHA-256 digest.")

    return errors


def plan_warnings(cfg: SuiteConfig) -> list[str]:
    """Non-fatal advisories surfaced cleanly in the UI."""
    warnings: list[str] = []
    if cfg.mode not in MODES_BY_ID or cfg.mode == "shutter-only":
        return warnings
    if "fx3" in cfg.disabled_modules and "film_rolls" not in cfg.disabled_modules:
        warnings.append(
            "FX3 Pack v3 is disabled while Film Rolls is active: FL2/FL3 slots stay hidden, "
            "while the other 4 Creative Look slots remain active."
        )
    if "play57proxy" in cfg.disabled_modules and cfg.mode in HIGH_RES_MODES:
        warnings.append(
            f"Disabling 5.7K/6.9K Proxy Redirect in '{cfg.mode}' mode removes instant >4K in-camera playback redirect."
        )
    proxy_auto = "proxy_autogate" not in cfg.disabled_modules
    proxy_lead = (
        "Smart Proxy Auto-Gate active (auto-mutes Proxy upstream on incompatible high-FPS / 2CORE modes). "
        if proxy_auto
        else "Set Movie -> Proxy Recording = Off before recording — "
    )
    if cfg.ff60_engine == "scope120p":
        warnings.append(
            f"{proxy_lead}Lab R&D 120p/100p CinemaScope upgrades only stock free XAVC S HD 120p/100p "
            "(zero paid Sony license touches, 100% volatile RAM)."
        )
    if cfg.ff60_engine == "gate3_pal50":
        warnings.append(
            f"{proxy_lead}Gate 3 Mode B PAL 50p 12-bit 2.40:1 CinemaScope."
        )
    if cfg.ff60_engine == "og1080_hfr":
        warnings.append(
            f"{proxy_lead}1080p 3:2 Open Gate HFR (50p/59.94p/100p PAL)."
        )
    if cfg.ff60_engine == "og1080_120p":
        warnings.append(
            f"{proxy_lead}Wave 32 Dual-Geometry 1080p 3:2 Open Gate @ 119.88p NTSC "
            "(95.54%-FF, 0 overclock) / 100p PAL (100.00%-FF, free XAVC S HD 120p/100p, 0 commercial licenses)."
        )
    if cfg.ff60_engine == "sq240p":
        warnings.append(
            f"{proxy_lead}Wave 32 True 239.76p 10x NTSC (1280x544) / "
            "200.00p 8x PAL (1280x720) V-ROI S&Q + Normal slow motion (0 overclock, S&Q 10-bit 4:2:2, 0 commercial licenses)."
        )
    if cfg.ff60_engine == "og58k_50p":
        warnings.append(
            f"{proxy_lead}Wave 35 5760×2400 12-bit unbinned PAL 50p (18.942 ms) + Full-Frame 3.5K Oversampled 1080p 50/59.94p "
            "(10-bit 4:2:2, 0 commercial licenses)."
        )
    if cfg.af_spot:
        warnings.append(
            "Opt-in Custom Spot AF Box XS/XL & Cinema Bars adds 3 volatile modules (CP + Reticle + Cinema Lab Slot #20) "
            "and uses --no-wake-heal when combined with Flagship profiles."
        )
    if cfg.tune_grain:
        warnings.append(
            "Opt-in Imola2 --tune-grain disables HEVC SAO and softens deblocking (DbfAlpha/Beta=-6) in av-cam.bin "
            "(legacy alias — consider Wave 27 --imola-master for SM_NONE flat 16x16 quantization too)."
        )
    if cfg.imola_master:
        warnings.append(
            "Opt-in Wave 27 --imola-master enables SM_NONE flat 16x16 quantization (HEVC + AVC), HevcSaoMode=0, "
            "and DbfAlpha/Beta=-6 in av-cam.bin (0 B CP footprint, 100% Wake-Heal compatible)."
        )
    if cfg.bt_mic:
        warnings.append(
            "Opt-in Wave 27 --bt-mic installs the av-cam.bin 48 kHz LPCM Wireless Mic Bridge + Cinema Lab Slot #24 "
            "(fail-safe stock mic pass-through until enabled; 0 B CP footprint, 100% Wake-Heal compatible)."
        )
    if cfg.bt_a2dp:
        warnings.append(
            "Opt-in Wave 35 --bt-a2dp enables Wireless Bluetooth A2DP Headphone Monitoring (48 kHz stereo PCM -> SBC via libbsa.so + shared BTAB tap, "
            "0 NAND / 0 NVRAM, 100% Wake-Heal compatible)."
        )
    if cfg.bt_earbud_mic:
        warnings.append(
            "Opt-in Wave 36 --bt-earbud-mic enables Direct Bluetooth Earbuds HFP/mSBC 16 kHz -> 48 kHz Wireless Mic + BTAB capture ring "
            "(0 NAND / 0 NVRAM, 100% Wake-Heal compatible)."
        )
    if cfg.field_triggers:
        warnings.append(
            "Opt-in Wave 36 --field-triggers enables Optical Motion & Acoustic Clap/Snap Field Triggers (0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.vintage_lens:
        warnings.append(
            "Opt-in Wave 36 --vintage-lens enables Vintage Manual Lens Profiles (SD LENSES.CFG + Instant IBIS Focal + Focus Assist, 0 NAND / 0 NVRAM)."
        )
    if cfg.wifi_gallery:
        warnings.append(
            "Opt-in Wave 36 --wifi-gallery enables In-Camera Wi-Fi Instant Photo Gallery & Web Server (read-only SD, 0 NAND / 0 NVRAM)."
        )
    if cfg.apple_live_photo:
        warnings.append(
            "Opt-in Wave 37 --apple-live-photo enables Live Photos (3 s MJPEG QuickTime .MOV + Paired UUID JPEG on SD, 0 NAND / 0 NVRAM)."
        )
    if cfg.face_af_burst:
        warnings.append(
            "Opt-in Wave 37 --face-af-burst enables Face-Only Video AF Hold + Smart Burst Buffer Throttle & Live Gauge (0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.melanin_lab:
        warnings.append(
            "Opt-in Wave 38 --melanin-lab enables Real-Tone Melanin Cinema Lab: MST 1-10 False Color (Rec.709/S-Log3 HW IPSX MLUT), 4 Spectral MLUTs & Sheen/Shadow Spot Meter (0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.af_pro:
        warnings.append(
            "Opt-in Wave 38 --af-pro enables AF Pro & Melanin-Safe Face AE Tuning: 11 Ver. 2.01 volatile AF/AE presets + frame_info_holder dual-read lock telemetry (0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.usb_mic:
        warnings.append(
            "Opt-in Wave 39 --usb-mic enables Direct USB-C UAC2 Microphone Input (ALSA S24/S32/S16 -> 48 kHz BTAB ring, Dual-Mono -6 dB safety + soft limiter, 0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.qr_labs:
        warnings.append(
            "Opt-in Wave 39 --qr-labs enables Optical QR Labs Config, Sub-Frame Timecode Sync (!T/!S/!C) & On-Screen Crew QR Renderer (0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.srt_monitor:
        warnings.append(
            "Opt-in Wave 39 --srt-monitor enables Wi-Fi Director Monitor (AES-128 libsrt :9000 + PIN-locked HTTP MJPEG :8089 liveview, 0 B cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.anamorphic_ibis:
        warnings.append(
            "Opt-in Wave 39 --anamorphic-ibis enables True Anamorphic IBIS Axis Scaling (1.33x-2.0x + 90-deg Vertiscope auto-swap, REC-guarded 52 B CP cave, 0 NAND / 0 NVRAM)."
        )
    if cfg.tc_jamsync:
        warnings.append(
            "Opt-in Wave 43 --tc-jamsync enables Dual-Mode Studio Timecode Jam-Sync (2 s 3.5 mm SMPTE 12M LTC jam-and-unplug -> native tmcd track + LAN UDP :9042 TCJ1 beacon + TOD RTC jam, G04 #15, 0 NAND / 0 NVRAM)."
        )
    if cfg.freed_vp:
        warnings.append(
            "Opt-in Wave 43 --freed-vp enables Native FreeD D1 60 Hz Virtual Production UDP (RFC1918 LAN, honestly 2-axis 1-deg integer IMU + E-mount/Vintage lens telemetry) & REC-stop SMPTE RIS camdkit JSON sidecars (G04 #16, 0 NAND / 0 NVRAM)."
        )
    if cfg.midi_fiz:
        warnings.append(
            "Opt-in Wave 43 --midi-fiz enables Zero-Motor USB-C MIDI / HID Cinema FIZ via signed Ver. 2.01 snd-usbmidi-lib.ko + usbhid.ko (Focus Pull, Iris, ISO, Shutter, A-B stops, REC + MIDI.CFG + RO Probe, G04 #17, 0 NAND / 0 NVRAM)."
        )
    if cfg.instax_print:
        warnings.append(
            "Opt-in Wave 44 --instax-print enables Direct Bluetooth Instax Link Instant Printing (Mini / Square / Wide) via native Ver. 2.01 libbsa.so BLE GATT Client + pure-integer .JPG/.ARW encoder + 0-film Dry-Run (G04 #18, 0 NAND / 0 NVRAM)."
        )
    if cfg.ff60_engine == "lowrs":
        warnings.append(
            "Opt-in Wave 46 --lab-lowrs enables Low-Rolling-Shutter FF 4K 9.75 ms (23.98/25/29.97/50/59.94p) + FF HD 6.50 ms with zero av-cam/libmpr/DMM patches (starts Default-OFF; toggle live in Image Stabilization -> Rolling Shutter Lab; 39/39 hooks covered by Lab Wake-Heal)."
        )
    if cfg.rs_gyro:
        warnings.append(
            "Opt-in Wave 46 --rs-gyro enables Always-ON Open Gate 3:2 RTMD Vertical Geometry Fix + Minimal-Crop 1.04x/1.06x In-Camera 8-Strip Gyro RS-Skew Warper via Image Stabilization -> Rolling Shutter Lab (0 NAND / 0 NVRAM)."
        )
    if cfg.usb_ssd:
        warnings.append(
            "Opt-in Wave 47 --usb-ssd enables Direct External USB-C SSD Movie Recording + Live USB-C/PD Probe + exFAT Benchmark + Safe Eject via Setup -> Setup Option -> USB-C SSD Rec (movie-only M4ROOT routing; stills/SD untouched; 0 B RX cave; 0 NAND / 0 NVRAM)."
        )
    if cfg.xhalf:
        warnings.append(
            "Opt-in Wave 54 --xhalf enables X-Half 2-in-1 Diptych & Analog Film Roll (12/24/36-exposure film roll counter + side-by-side half-frame JPEG pairing on SD, G03 #14, 0 B CP cave, 0 NAND / 0 NVRAM, 100% Wake-Heal compatible)."
        )
    if cfg.provenance:
        warnings.append(
            "Opt-in Wave 54 --provenance enables Local Ed25519 Capture Provenance (.prov.json SHA-256 + Ed25519 authenticity sidecars on SD, G03 #15, 0 B CP cave, 0 NAND / 0 NVRAM, 100% Wake-Heal compatible)."
        )
    if cfg.force_english:
        warnings.append(
            "Opt-in Wave 31 --force-english (JP/KR/CN bodies) unlocks all 34 Ver. 2.01 UI languages AND immediately "
            "switches the active camera UI to English in volatile RAM (0 NAND, 0 NVRAM writes, 0 paid licenses; "
            "pull the battery for 10s anytime for stock)."
        )
    elif cfg.unlock_lang:
        warnings.append(
            "Opt-in Wave 31 --unlock-lang (JP/KR/CN bodies) unlocks all 34 built-in Ver. 2.01 UI languages inside "
            "Setup -> Area/Date -> Language strictly in volatile RAM (0 NAND, 0 NVRAM writes, 0 paid licenses)."
        )
    if cfg.ff60_engine in ("og30p_4k", "scope30p_12b"):
        warnings.append(
            f"{proxy_lead}Wave 27 29.97p Open Gate / 12-bit CinemaScope Lab modes."
        )
    if cfg.ff60_engine == "og6k30p_scope":
        warnings.append(
            f"{proxy_lead}Wave 31 6K (5760x2400) 12-Bit 2.40:1 CinemaScope @ 29.97p "
            "(V60/V90 SD recommended; +12.234 ms margin, 0 commercial licenses)."
        )
    if cfg.ff60_engine == "allfps":
        warnings.append(
            f"{proxy_lead}Wave 30 Unified All-FPS Open Gate "
            "(24p/25p + 29.97p + 50p/59.94p 4K 3:2 + 100p/119.88p 1080p 3:2 in one live session; 0 commercial licenses)."
        )
    if cfg.unfilter_lens:
        warnings.append(
            "Opt-In Wave 33.0 --unfilter-lens loads Lens & Burst Lab (G03 #7, 0x03B8): volatile 3rd-party lens unfilter & 12-bit E-shutter continuous burst tuning (0 NAND/NVRAM)."
        )
    if cfg.arcade:
        warnings.append(
            "Opt-In Wave 33.0 --arcade loads Camera Arcade Suite (G03 #8, 0x0172): 5 built-in retro mini-games strictly in volatile RAM (0 extra mmap when Off, full-frame wipe on exit)."
        )
    if cfg.mode == "multi" and cfg.ff60_engine == "gate2g":
        warnings.append(
            "Gate 2G v2 starts Default-OFF (safe stock S35) until toggled ON inside Camera Menu > Cinema Lab > FF 4K 60p."
        )
    return warnings


def build_preflight_hints(cfg: SuiteConfig) -> list[dict[str, str]]:
    """Return concise, context-aware pre-flight hints tailored to the active selection."""
    hints: list[dict[str, str]] = []
    if cfg.mode not in MODES_BY_ID:
        return hints

    proxy_auto = "proxy_autogate" not in cfg.disabled_modules and cfg.mode != "shutter-only"
    # Priority warnings first so critical camera settings are never missed
    if not proxy_auto:
        if cfg.ff60_engine == "scope120p":
            hints.append({
                "id": "proxy_off_120p",
                "severity": "warning",
                "title": "Set Movie → Proxy Recording = Off",
                "detail": (
                    "Required with --no-proxy-autogate before selecting XAVC S HD 120p/100p — leaving Proxy Recording enabled "
                    "opens a second encoder channel that conflicts on menu exit."
                ),
            })
        elif cfg.ff60_engine in (
            "allfps", "og6k30p_scope", "sq240p", "og58k_50p", "highfps_scope", "pal50_ff", "gate3_pal50",
            "og1080_hfr", "og1080_120p", "og30p_4k", "scope30p_12b",
        ):
            hints.append({
                "id": "proxy_off_highfps",
                "severity": "warning",
                "title": "Set Movie → Proxy Recording = Off",
                "detail": (
                    "Turn Proxy Recording Off in the camera Movie menu when Smart Proxy Auto-Gate is disabled."
                ),
            })
    else:
        hints.append({
            "id": "proxy_autogate_active",
            "severity": "info",
            "title": "Smart Proxy Auto-Gate active · ExcMgr Resume Guard",
            "detail": (
                "Automatically mutes Proxy upstream on 100p/120p/240p/FF 4K 60p/Lab 2CORE while keeping "
                "24p/25p play57proxy ON — no manual Proxy Recording = Off toggle needed."
            ),
        })

    # Always surface minimal camera USB connection requirements
    hints.append({
        "id": "usb_setup",
        "severity": "info",
        "title": "Stills mode · USB Connection Mode = Mass Storage",
        "detail": "Verify firmware Ver. 2.01 on camera before starting the 1-session USB transfer.",
    })

    # Contextual FF 4K 60p 3:2 reminder
    if cfg.ff60_engine == "gate2g" and cfg.mode in ("multi", "menus-only"):
        hints.append({
            "id": "ff60p_32_reminder",
            "severity": "info",
            "title": "FF 4K 60p starts Off in Cinema Lab",
            "detail": (
                "Enable under Cinema Lab → FF 4K 60p. Smart Proxy Auto-Gate automatically mutes Proxy in FF 4K 60p modes."
                if proxy_auto
                else "Enable under Cinema Lab → FF 4K 60p. Keep Movie → Proxy Recording = Off when shooting FF 4K 60p 3:2 Open Gate."
            ),
        })

    # Dedicated >4K Open Gate media & proxy playback guidance
    if cfg.mode in ("5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3"):
        hints.append({
            "id": "highres_media",
            "severity": "info",
            "title": "V60/V90 SD card recommended (~300 Mbps)",
            "detail": "Turn Proxy Recording On if you want instant in-camera proxy playback for >4K clips.",
        })

    # Wake-Heal active reminder
    elig = wake_heal_eligibility(cfg)
    if cfg.wake_heal and elig["eligible"]:
        if elig.get("is_lab_wake_heal"):
            hints.append({
                "id": "wake_heal_active",
                "severity": "info",
                "title": "Lab Wake-Heal active · 0 permanent writes",
                "detail": "Universal Lab CP snapshot restores automatically after sleep or power switch; pull the battery for 10s anytime to reset.",
            })
        else:
            hints.append({
                "id": "wake_heal_active",
                "severity": "info",
                "title": "Wake-Heal active · Proven (911 ms) · 0 permanent writes",
                "detail": "Modules restore automatically in Stills mode after sleep or power switch; pull the battery for 10s anytime to reset.",
            })

    return hints


def build_plan_steps(cfg: SuiteConfig) -> list[PlanStep]:
    """Build exact ordered step list mirroring apply_a7cii_suite.py's build_plan()."""
    if cfg.mode not in MODES_BY_ID:
        return []
    family = cfg.effective_family()
    pal = family == "PAL"
    no_play_cinema = "play_cinema" in cfg.disabled_modules
    raw: list[tuple[int, str, str, str, str]] = []

    def add(level: int, design: str, cpu: str, cat: str, summary: str) -> None:
        raw.append((level, design, cpu, cat, summary))

    if cfg.mode == "shutter-only":
        add(19, "shutter_dial_c2_v22", "AP", "ergonomics", "Shutter Angle v22 (180° <-> 1/50 async convergence)")
        return [PlanStep(1, lv, d, cpu, cat, desc) for lv, d, cpu, cat, desc in raw]

    if cfg.mode == "menus-only":
        if cfg.ff60_engine in ("allfps", "og6k30p_scope", "og58k_50p"):
            dmm_label = {
                "allfps": "DMM Full-Height 3:2 Raw Write Buffer Allocation (12-bit 24p/25p)",
                "og6k30p_scope": "DMM Full-Height 12-Bit Raw Write Buffer Allocation (6K 30p CinemaScope)",
                "og58k_50p": "DMM Full-Height 12-Bit Raw Write Buffer Allocation (5760x2400 PAL 50p)",
            }[cfg.ff60_engine]
            add(13, "dmmwb4688_c2_v1", "CP", "sensor_video", dmm_label)
        if "dsq" not in cfg.disabled_modules:
            add(16, "evffill_c2_v1", "CP", "monitoring_optics", "Universal EVF/LCD/HDMI Anamorphic Aspect Engine")
        if "focusmap_og" not in cfg.disabled_modules:
            add(16, "focusmap_og_c2_v1", "CP", "monitoring_optics", "Sony Native Focus Map 45/45 Open Gate Fix")
        if cfg.ff60_engine == "highfps_scope":
            add(16, "highfps_scope_cp_c2_v1", "CP", "sensor_video", "Mode A S35 4K 2.40:1 @ 50p/60p cpapp SyncRCCalc")
            add(19, "highfps_scope_file_c2_v1", "DSP", "sensor_video", "Mode A S35 4K 2.40:1 @ 50p/60p Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "scope120p":
            add(16, "scope120p_cp_c2_v1", "CP", "sensor_video", "Lab R&D Non-Licensed FF 2.40:1 @ 120p/100p cpapp")
            add(19, "scope120p_file_c2_v1", "DSP", "sensor_video", "Lab R&D Non-Licensed 2.40:1 @ 120p/100p Encoder")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "og1080_hfr":
            add(16, "og1080_hfr_cp_c2_v1", "CP", "sensor_video", "1080p 3:2 Open Gate @ 50p/59.94p/100p PAL cpapp")
            add(19, "og1080_hfr_file_c2_v1", "DSP", "sensor_video", "1080p 3:2 Open Gate 1920x1280 HFR Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "og1080_120p":
            add(16, "og1080_120p_cp_c2_v1", "CP", "sensor_video", "Wave 32 Dual-Geometry 1080p 3:2 Open Gate @ 119.88p (95.54% FF) / 100p (100% FF) cpapp")
            add(19, "og1080_120p_file_c2_v1", "DSP", "sensor_video", "Wave 32 1080p 3:2 1920x1280 @ 119.88p/100p Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "gate3_pal50":
            add(16, "gate3_pal50_12b_cp_c2_v1", "CP", "sensor_video", "Gate 3 Mode B PAL 50p 28-Blk 12-Bit 2.40:1 cpapp")
            add(19, "gate3_pal50_12b_file_c2_v1", "DSP", "sensor_video", "Gate 3 Mode B PAL 50p 3840x1600 Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "og30p_4k":
            add(16, "og30p_4k_cp_c2_v1", "CP", "sensor_video", "Wave 27 4K 3:2 Open Gate @ 29.97p cpapp (+20.96ms, 0 V-ROI)")
            add(19, "og30p_4k_file_c2_v1", "DSP", "sensor_video", "Wave 27 4K 3:2 Open Gate 3840x2560 @ 29.97p Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "scope30p_12b":
            add(16, "scope30p_12b_cp_c2_v1", "CP", "sensor_video", "Wave 27 12-Bit 4K 2.40:1 CinemaScope @ 29.97p cpapp (+12.23ms)")
            add(19, "scope30p_12b_file_c2_v1", "DSP", "sensor_video", "Wave 27 12-Bit 4K 2.40:1 3840x1600 @ 29.97p Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "allfps":
            add(16, "og_allfps_cp_c2_v1", "CP", "sensor_video", "Wave 30 Unified All-FPS Open Gate cpapp (24p/25p + 30p + 50p/60p + 100p/120p)")
            add(19, "og_allfps_file_c2_v1", "DSP", "sensor_video", "Wave 30 Unified All-FPS Open Gate Encoder + MP4 (3840x2560 & 1920x1280)")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "og6k30p_scope":
            add(16, "og6k30p_scope_cp_c2_v1", "CP", "sensor_video", "Wave 31 6K (5760x2400) 12-Bit 2.40:1 CinemaScope @ 29.97p cpapp (+12.23ms)")
            add(19, "og6k30p_scope_file_c2_v1", "DSP", "sensor_video", "Wave 31 6K 5760x2400 @ 29.97p Imola2 Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
            if "play57proxy" not in cfg.disabled_modules:
                add(19, "play57proxy_c2_v2", "DSP", "sensor_video", "5.7K/6K/6.9K Proxy Redirect & Cross-Codec Reopen Engine")
        elif cfg.ff60_engine == "sq240p":
            add(16, "sq240p_cp_c2_v1", "CP", "sensor_video", "Wave 32 True 239.76p 10x NTSC (1280x544) & 200p 8x PAL (1280x720) V-ROI S&Q cpapp (0 Overclock)")
            add(19, "sq240p_file_c2_v1", "DSP", "sensor_video", "Wave 32 True 239.76p / 200p S&Q + Normal 10-Bit 4:2:2 Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
        elif cfg.ff60_engine == "og58k_50p":
            add(16, "og58k_50p_cp_c2_v1", "CP", "sensor_video", "Wave 35 5760x2400 12-Bit Unbinned PAL 50p + FF 3.5K Oversampled 1080p 50/59.94p cpapp")
            add(19, "og58k_50p_file_c2_v1", "DSP", "sensor_video", "Wave 35 5760x2400 PAL 50p + FF 3.5K 1080p 50/59.94p 10-Bit 4:2:2 Encoder + MP4")
            if "play2560" not in cfg.disabled_modules:
                add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6K/6.9K + 1080p Playback Gates")
                add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync Underflow Grace & Native Playback")
                if not no_play_cinema:
                    add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (VIPT)")
                    add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
            if "play57proxy" not in cfg.disabled_modules:
                add(19, "play57proxy_c2_v2", "DSP", "sensor_video", "5.7K/6K/6.9K Proxy Redirect & Cross-Codec Reopen Engine")
        elif cfg.ff60_engine == "lowrs":
            add(16, "low_rs_cp_c2_v1", "CP", "sensor_video", "Wave 46 Lab Low-Rolling-Shutter FF 4K 9.75 ms & FF HD 6.50 ms cpapp (0 av-cam/libmpr/DMM)")
        elif cfg.ff60_engine == "gate2g":
            add(16, "ff60p_2f_8lane_c2_v1", "CP", "sensor_video", "Gate 2G v2 100% FF 4K 50p/60p (8-Lane Native 0x0821)")
        elif cfg.ff60_engine == "gate1":
            add(16, "ff60p_base_c2_v1", "CP", "sensor_video", "Gate 1 Proven 12-Bit Uncropped FF 4K 60p Baseline")
        if cfg.rs_gyro:
            add(16, "rs_gyro_rtmd_cp_c2_v1", "CP", "sensor_video", "Opt-In Wave 46/49 Open Gate 3:2 RTMD Vertical Fix + 1.04x/1.06x Gyro RS-Skew + HW Horizon Lock +-10/15°")

        if "markers_og" not in cfg.disabled_modules:
            add(19, "markers_og_c2_v1", "AP", "monitoring_optics", "Open Gate & CinemaScope Shooting Markers + Free Grids")
        if "dsq" not in cfg.disabled_modules:
            add(37, "dsqmenu_c2_v2", "AP", "monitoring_optics", "De-Squeeze Display v2 Menu + Playback Aspect Bridge")
        if "tkhd_dsq" not in cfg.disabled_modules:
            add(19, "tkhd_dsq_c2_v1", "DSP", "monitoring_optics", "Wave 48 Anamorphic Video MP4 Auto-Desqueeze (tkhd display aspect, pass-through when Off)")
        _append_core_ergonomics(raw, cfg)
        if cfg.hevc25:
            add(19, "hevc25_c2_v1", "AP", "sensor_video", "PAL 25p 10-Bit 4:2:2 HEVC Encoder Toggle")
        elif cfg.hevc30:
            add(19, "hevc25_c2_v1", "AP", "sensor_video", "NTSC 30p 10-Bit 4:2:2 HEVC Encoder Toggle")
        if cfg.pro_bitrate:
            add(19, "bitrate_4k_pro_c2_v1", "DSP", "sensor_video", "Pro 4K Cinema Bitrates (200M / 280M / 150M)")
        if cfg.precap:
            add(16, "precap_cp_c2_v1", "CP", "color_stills", "Experimental Pre-Capture cpapp RAM Flag")
            add(19, "precap_ui_c2_v1", "AP", "color_stills", "Experimental Pre-Capture Menu UI")
        _append_cinema_lab_tail(raw, cfg, family)
        return [PlanStep(i, lv, d, cpu, cat, desc) for i, (lv, d, cpu, cat, desc) in enumerate(raw, 1)]

    # Open Gate modes (multi, 4k, 5.7k, 6.9k, 6.1k, 6.5k, 5.7k-4x3)
    add(13, "dmmwb4688_c2_v1", "CP", "sensor_video", "DMM Full-Height 3:2 Raw Write Buffer Allocation")
    sensor_design = {
        "multi": "ogsq880_c2_v1" if pal else "ogsq_c2_v1",
        "4k": "ogsq880_c2_v1" if pal else "ogsq_c2_v1",
        "5.7k": "og57n880_c2_v1" if pal else "og57n_c2_v1",
        "6.9k": "ogan7008_880_c2_v1" if pal else "ogan7008_c2_v1",
        "6.1k": "og6144x4096n880_c2_v1",
        "6.5k": "og6528x4288n880_c2_v1",
        "5.7k-4x3": "og5760x4224n880_c2_v1",
    }[cfg.mode]
    add(5, sensor_design, "CP", "sensor_video", f"IMX710 Full-Height Open Gate Sensor Readout ({family})")

    cp_design = {
        "multi": "og_multi_cp_pal_w15_c2_v1" if pal else "og_multi_cp_w15_c2_v1",
        "4k": ("outsz2560_c2_v1" if cfg.legacy_4k else ("outsz2560_safe_pal_c2_v3" if pal else "outsz2560_safe_c2_v3")),
        "5.7k": ("og57cp_c2_v3" if cfg.si_hevc else ("og57cp_safe_pal_c2_v2" if pal else "og57cp_safe_c2_v2")),
        "6.9k": "ogan69cp_safe_pal_c2_v2" if pal else "ogan69cp_safe_c2_v2",
        "6.1k": "og6144x4096cp_c2_v1",
        "6.5k": "og6528x4288cp_c2_v1",
        "5.7k-4x3": "og5760x4224cp_c2_v1",
    }[cfg.mode]
    add(16, cp_design, "CP", "sensor_video", f"Open Gate cpapp Scaler & Raster Pipeline ({cfg.mode.upper()}, {family})")

    enc_design = {
        "multi": "og_multi_file_pal_w15_c2_v1" if pal else "og_multi_file_w15_c2_v1",
        "4k": ("ogfile2560_hs_s_c2_v2" if cfg.legacy_4k else ("ogfile2560_safe_pal_c2_v3" if pal else "ogfile2560_safe_c2_v3")),
        "5.7k": ("ogfile57_proxy_c2_v5" if cfg.si_hevc else ("ogfile57_safe_pal_c2_v2" if pal else "ogfile57_safe_c2_v2")),
        "6.9k": "ogfile69_safe_pal_c2_v2" if pal else "ogfile69_safe_c2_v2",
        "6.1k": "ogfile6144x4096_proxy_c2_v1" if "play57proxy" not in cfg.disabled_modules else "ogfile6144x4096_c2_v1",
        "6.5k": "ogfile6528x4288_proxy_c2_v1" if "play57proxy" not in cfg.disabled_modules else "ogfile6528x4288_c2_v1",
        "5.7k-4x3": "ogfile5760x4224_proxy_c2_v1" if "play57proxy" not in cfg.disabled_modules else "ogfile5760x4224_c2_v1",
    }[cfg.mode]
    add(19, enc_design, "DSP", "sensor_video", f"Imola2 Encoder & MP4 Header Patch ({cfg.mode.upper()}, {family})")
    add(16, "lcdfill_c2_v2", "CP", "monitoring_optics", "Rear LCD 3:2 Open Gate Fill with Native Focus Frames")

    if "dsq" not in cfg.disabled_modules:
        add(16, "evffill_c2_v1", "CP", "monitoring_optics", "Universal EVF/LCD/HDMI Anamorphic Aspect Engine")
    if "focusmap_og" not in cfg.disabled_modules:
        add(16, "focusmap_og_c2_v1", "CP", "monitoring_optics", "Sony Native Focus Map 45/45 Open Gate Fix")

    if cfg.ff60_engine == "pal50_ff":
        add(16, "pal50_ff241_lab_c2_v1", "CP", "sensor_video", "Gate 3 PAL 50p 95%-FF 2.40:1 (12-Bit Dual-Core)")
    elif cfg.ff60_engine == "gate2g":
        add(16, "ff60p_2f_8lane_c2_v1", "CP", "sensor_video", "Gate 2G v2 100% Full-Frame 4K 50p/60p (8-Lane Native 0x0821)")
    elif cfg.ff60_engine == "gate1":
        add(16, "ff60p_base_c2_v1", "CP", "sensor_video", "Gate 1 Proven 12-Bit Uncropped FF 4K 60p Baseline")
    if cfg.rs_gyro:
        add(16, "rs_gyro_rtmd_cp_c2_v1", "CP", "sensor_video", "Opt-In Wave 46/49 Open Gate 3:2 RTMD Vertical Fix + 1.04x/1.06x Gyro RS-Skew + HW Horizon Lock +-10/15°")

    if "markers_og" not in cfg.disabled_modules:
        add(19, "markers_og_c2_v1", "AP", "monitoring_optics", "Full Open Gate 3:2 & 2.40:1 Shooting Markers + Free Grids")

    if "play2560" not in cfg.disabled_modules:
        add(19, "play2560_c2_v2", "DSP", "sensor_video", "All-OG 4K/5.7K/6.9K + 1080p Native Playback Gates")
        add(19, "avdec_og_c2_v2", "DSP", "sensor_video", "av-cam 90-VSync 1.5s Underflow Grace (VIPT)")
        if not no_play_cinema:
            add(19, "avcam_aspect_compat_c2_v1", "DSP", "sensor_video", "av-cam Cinema Aspect Compat (1280..4608px)")
    if "play57proxy" not in cfg.disabled_modules:
        add(19, "play57proxy_c2_v2", "DSP", "sensor_video", "5.7K/6.9K Proxy Redirect & Cross-Codec Reopen Engine")
        if not no_play_cinema:
            add(19, "play_cinema_compat_c2_v1", "DSP", "sensor_video", "libmpr 24.000p / Pro-BR / >256KB Moov Playback Compat")

    if cfg.mode == "5.7k" and cfg.si_hevc:
        add(19, "ogfilesih57p1_c2_v1", "DSP", "sensor_video", "5.7K All-Intra HEVC 10-Bit 4:2:2 @ 300 Mbps")
    if cfg.hevc25:
        add(19, "hevc25_c2_v1", "AP", "sensor_video", "PAL 25p 10-Bit 4:2:2 HEVC Recording")
    elif cfg.hevc30:
        add(19, "hevc25_c2_v1", "AP", "sensor_video", "NTSC 30p 10-Bit 4:2:2 HEVC Recording")
    if cfg.pro_bitrate:
        add(19, "bitrate_4k_pro_c2_v1", "DSP", "sensor_video", "Pro 4K Cinema Bitrates (200M / 280M / 150M)")

    if "dsq" not in cfg.disabled_modules:
        add(37, "dsqmenu_c2_v2", "AP", "monitoring_optics", "De-Squeeze Display v2 Menu + Per-Clip Aspect Bridge")
    if "tkhd_dsq" not in cfg.disabled_modules:
        add(19, "tkhd_dsq_c2_v1", "DSP", "monitoring_optics", "Wave 48 Anamorphic Video MP4 Auto-Desqueeze (tkhd display aspect, pass-through when Off)")
    if cfg.mode == "multi":
        add(37, "og_menu_pal_c2_v1" if pal else "og_menu_c2_v1", "AP", "sensor_video", f"Wave 42 Live 6-Mode Open Gate Switcher ({family}, 4K 3:2 PredMode 1 REC Fix + Direct In-Movie Reload)")

    _append_core_ergonomics(raw, cfg)
    if cfg.precap:
        add(16, "precap_cp_c2_v1", "CP", "color_stills", "Experimental Pre-Capture cpapp RAM Flag")
        add(19, "precap_ui_c2_v1", "AP", "color_stills", "Experimental Pre-Capture Menu UI")
    _append_cinema_lab_tail(raw, cfg, family)

    return [PlanStep(i, lv, d, cpu, cat, desc) for i, (lv, d, cpu, cat, desc) in enumerate(raw, 1)]


def _append_core_ergonomics(raw: list[tuple[int, str, str, str, str]], cfg: SuiteConfig) -> None:
    d = cfg.disabled_modules
    if "shutter" not in d:
        raw.append((19, "shutter_dial_c2_v22", "AP", "ergonomics", "Shutter Angle v22 (180° <-> 1/50 zero-busy sync)"))
    if "fx3" not in d:
        raw.append((19, "fx3_pack_c2_v3", "AP", "ergonomics", "FX3 + Film Look Pack v3 (FL2/FL3, Embed LUT, Reel#)"))
    if "big6" not in d:
        raw.append((19, "big6_home_c2_v2", "AP", "ergonomics", "FX3/FX2 Big6 Cinema Home Screen v2"))
    if "cineei" not in d:
        raw.append((16, "cineei_cp_c2_v1", "CP", "ergonomics", "Dual-CPU Cine EI Base ISO 800/3200 HCG/LCG Gates"))
        raw.append((19, "cineei_ui_c2_v4", "AP", "ergonomics", "True Cine EI v4 UI + Peaking Coring Fix"))
    if "main_ctrl" not in d:
        raw.append((19, "main_control_c2_v2", "AP", "ergonomics", "Main Control Cinema UX v2 (Scopes + OG Tiles)"))
    if "sleepers" not in d:
        raw.append((19, "sleeper_pack_c2_v1", "AP", "ergonomics", "14 Non-Licensed Cinema & AF Sleepers Pack"))
    if "flagship_sleepers" not in d:
        raw.append((19, "flagship_sleepers_c2_v1", "AP", "ergonomics", "Wave 49 Flagship Sleepers Pack (PP7/8/9, SFTP, Release Lag, Power Zoom Speed, USB Auto & CKs)"))
    if "battery" not in d:
        raw.append((19, "battery_ui_c2_v1", "AP", "ergonomics", "3rd-Party Battery % Restore & Caution Suppress"))
    if "auto_eshutter" not in d:
        raw.append((19, "auto_eshutter_c2_v1", "AP", "ergonomics", "Electronic Shutter & Silent Mode in AUTO (iAUTO)"))
    if "big6_pro" not in d:
        raw.append((19, "big6_pro_c2_v1", "AP", "ergonomics", "Big6 Pro UX + Wave 48 FX5 Amber/Gold Theme (HOME CK, Movie Fn Swipe, Focus/Zoom Presets)"))
    if "cinema_pro" not in d:
        raw.append((19, "cinema_pro_pack_c2_v1", "AP", "ergonomics", "Cinema Pro Gems Pack (11 Non-Licensed Unlocks)"))
    if "frontier" not in d:
        raw.append((19, "frontier_cinema_c2_v1", "AP", "ergonomics", "Frontier Pack (Bright Mon Mag, Recall Hold, Audio Meter)"))


def _append_cinema_lab_tail(
    raw: list[tuple[int, str, str, str, str]], cfg: SuiteConfig, family: str
) -> None:
    d = cfg.disabled_modules
    if "mlut_ram" not in d:
        raw.append((37, "mlut_ram_c2_v1", "IPSX", "monitoring_optics", "20³ Hardware 3D MLUTs + 16-Slot Volatile mmap Pool"))
    if "focus_rack" not in d:
        raw.append((37, "focus_rack_c2_v1", "AP", "monitoring_optics", "1:1 Standby Punch-In + Closed-Loop A<->B Focus Rack"))
    if "frame_guides" not in d:
        raw.append((37, "frame_guides_c2_v1", "NEON", "monitoring_optics", "12 Dual-Aspect Frame Guides + 23 Composition Grids"))
    if "scopes" not in d:
        raw.append((37, "scope_osd_c2_v1", "NEON", "monitoring_optics", "11-Mode ARM64 NEON Cinema Scopes OSD v4.1 (3-IPC Persistent DMM scope_dmm_yield, EL Zone + Astro)"))
    elig = wake_heal_eligibility(cfg)
    if "xpan" not in d:
        raw.append((16, "xpan_cp_c2_v1", "CP", "color_stills", "XPAN 65:24 & 2.35:1 Pano Crop cpapp Stills Engine"))
        if cfg.wake_heal and elig["eligible"]:
            if elig.get("is_lab_wake_heal"):
                raw.append((
                    37,
                    "cp_wake_heal_lab_c2_v1",
                    "AP+CP",
                    "ergonomics",
                    "Wave 30 Universal Lab Suspend-to-RAM CP Wake-Heal (0 NAND writes)",
                ))
            elif family == "NTSC":
                raw.append((
                    37,
                    "cp_wake_heal_c2_v1",
                    "AP+CP",
                    "ergonomics",
                    "Proven No-Battery-Pull Suspend-to-RAM CP Wake-Heal (NTSC Gate 2G Pool, 911 ms)",
                ))
            else:
                raw.append((
                    37,
                    "cp_wake_heal_pal_c2_v1",
                    "AP+CP",
                    "ergonomics",
                    "Proven No-Battery-Pull Suspend-to-RAM CP Wake-Heal (PAL Gate 1 Pool)",
                ))
        raw.append((37, "xpan_stills_c2_v1", "AP", "color_stills", "XPAN Pano Menu + Cinema Telemetry Pro HUD Compositor"))
    if "film_rolls" not in d:
        raw.append((37, "film_rolls_c2_v1", "ISP", "color_stills", "12 Live Photochemical Film Rolls (>3x Faster 61 KB Bulk Switching, Photo==Movie Parity)"))
    if "stills_fx" not in d:
        raw.append((37, "stills_fx_c2_v1", "NEON", "color_stills", "Wave 48 Anamorphic Stills JPEG Export + 35mm Grain, NEON Halation & 33 MP Double Exposure"))
    if "pixel_shift" not in d:
        raw.append((37, "pixel_shift_c2_v1", "AP", "color_stills", "Zero-NVRAM Pixel Shift Multi Shooting (4/16-Shot, MID 0x130)"))
    if cfg.ff60_engine in ("gate2g", "gate1", "pal50_ff") and cfg.mode in ("multi", "menus-only"):
        raw.append((37, "ff60p_menu_c2_v1", "AP", "sensor_video", "Wave 42 Live FF 4K 60p Switcher (3:2 OG PredMode 1 REC Fix + Direct In-Movie Reload + NATV FPS Pills)"))
    if "sd_speed_unlock" not in d:
        raw.append((19, "sd_speed_unlock_c2_v1", "AP", "sensor_video", "SD UHS-I / V30 / V60 / V90 Speed Class Unlock (C4/V10/FAT32 blocked)"))
    if "digital_slate" not in d:
        raw.append((37, "digital_slate_c2_v1", "AP", "ergonomics", "Digital TC Slate + 1 kHz Sync Beep + On-Set JSON Sidecar (Slot #16)"))
    if "lcd_d65_cal" not in d:
        raw.append((37, "lcd_d65_cal_c2_v1", "LCD", "monitoring_optics", "Rear LCD D65 Studio & Warm Cinema Calibration (Slot #17)"))
    if "precap_timeshift" not in d and not cfg.precap:
        raw.append((16, "precap_ts_cp_c2_v1", "CP", "color_stills", "Wave 45 Zero-BKID Pre-Capture Timeshift CP Hook (0x00115880, 0 BKID touches)"))
        raw.append((37, "precap_timeshift_c2_v1", "AP", "color_stills", "Native CP Pre-Capture Timeshift 0.3s..1.0s RAM Ring (Slot #18)"))
    if "evf_auto_debounce" not in d:
        raw.append((19, "evf_auto_debounce_cave_c2_v1", "AP", "ergonomics", "EVF Auto:1/Auto:2 500ms Anti-Chest Debounce AP RX Cave"))
        raw.append((37, "evf_auto_debounce_c2_v1", "AP", "ergonomics", "EVF Anti-Chest Debounce + LCD-Only Lock Menu (Slot #19)"))
    if "proxy_autogate" not in d:
        raw.append((19, "proxy_autogate_c2_v1", "AP", "sensor_video", "Wave 32.3 Smart Proxy Auto-Gate (0x03554EF4) + ExcMgr INT_MIN Resume Crash Guard (0x02470F4C)"))
    if "swipe_clean_ui" not in d:
        raw.append((19, "swipe_clean_ui_c2_v1", "AP", "ergonomics", "2-Stage Horizontal Touch-Swipe Clean UI + CP Widget Hide (1,220 B cave, 0 NVRAM)"))
    if cfg.af_spot:
        raw.append((16, "af_spot_custom_cp_c2_v1", "CP", "monitoring_optics", "Opt-In Wave 51 Custom Spot AF zero-crash sp-relative CP Hooks"))
        raw.append((19, "af_spot_custom_reticle_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 51 Custom Spot AF Reticle AP RX Cave (NULL-safe 640x480 rescale)"))
        raw.append((37, "af_spot_custom_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 51 Custom Spot AF Menu — zero-NVRAM auto-Spot Focus Area switch & live reticle resize (Slot #20)"))
    if "cinema_textures" not in d:
        raw.append((37, "cinema_textures_c2_v1", "ISP", "color_stills", "ARRI-Style Optical Cinema Textures (Decoupled YKNR/CAMNRS/YAP, Slot #21)"))
    if "astro_macro_lab" not in d:
        raw.append((37, "astro_macro_lab_c2_v1", "AP", "color_stills", "Astro & Macro Lab (>30s Bulb + DoF Focus Stacker + 650nm Star HFR, Slot #22)"))
    if "film_fx_live" not in d:
        raw.append((37, "film_fx_live_c2_v1", "NEON", "color_stills", "Live Film FX (NEON Halation & 35mm Grain Preview, 7 Presets, 0 B Cave, Slot #23)"))
    if "motion_lab" not in d:
        raw.append((37, "motion_lab_c2_v1", "NEON", "color_stills", "Wave 49 Motion & Time Lab (libInfraFsys.so SD Fix + 1/12800 s E-Shutter + Smooth Refl + Holy-Grail)"))
    if "raw_stack" not in d:
        raw.append((37, "raw_stack_c2_v1", "NEON", "color_stills", "Wave 48 14-Bit Live Digital ND4–ND64 + RAW NR Stack v3 NEON + HDR/Pixel Shift + CinemaDNG 1.4"))
    if "ghost_overlay" not in d:
        raw.append((37, "ghost_overlay_c2_v1", "NEON", "monitoring_optics", "Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (G02 #15)"))
    if "pro_audio_lab" not in d:
        raw.append((37, "pro_audio_lab_c2_v1", "AP", "monitoring_optics", "Wave 49 Pro Audio Lab (Safety -12 dB Track & Peak Limiter + Stereo VU/Phase/Scope + LTC, G02 #16)"))
    if "cinema_vitals" not in d:
        raw.append((37, "cinema_vitals_c2_v1", "AP", "monitoring_optics", "Wave 31 Cinema Vitals HUD + 2-Axis Level + 48 °C Thermal Shield + Black Box CSV (G02 #17)"))
    if "cine_fiz" not in d:
        raw.append((37, "cine_fiz_cue_c2_v1", "AP", "monitoring_optics", "Wave 31 4-Point Programmable Cinema FIZ Focus Cue Sequencer (A->B->C->D, G02 #18)"))
    if "session_snap" not in d:
        raw.append((37, "session_snap_c2_v1", "AP", "ergonomics", "Wave 31 SD-Card Session Snapshot Quick Save / Restore (G01 #14, 0 NAND/NVRAM)"))
    if "hw_ctrl" not in d:
        raw.append((37, "hw_cinema_ctrl_c2_v1", "AP", "ergonomics", "Wave 32.3 Hardware Cinema Control: Front REC Tally LED + Auto Bokeh Hybrid + Thermal LCD Dim + 120 Hz EVF (G01 #15)"))
    if "shutter_sound" not in d:
        raw.append((37, "shutter_sound_c2_v1", "AP", "ergonomics", "Wave 32.3 Custom Electronic Shutter Sounds (5 Synth Presets + SD WAV + Preview, G02 #18)"))
    if "vertical_ntsc" not in d:
        raw.append((37, "vertical_ntsc_c2_v1", "AP", "ergonomics", "Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup"))
    if cfg.force_english:
        raw.append((37, "lang_force_en_c2_v1", "AP", "ergonomics", "Wave 31 All-34 Language Unlock + 1-Click Force-English (JP/KR/CN -> EN, Volatile RAM Only)"))
    elif cfg.unlock_lang:
        raw.append((37, "lang_unlock_c2_v1", "AP", "ergonomics", "Wave 31 All-34 Language Unlock for JP/KR/CN Bodies (Setup -> Language, Volatile RAM Only)"))
    if cfg.imola_master:
        raw.append((19, "imola_cinema_master_c2_v1", "DSP", "sensor_video", "Opt-In Wave 27 Imola2 --imola-master (SM_NONE Flat 16x16 + HevcSaoMode=0 + DBF -6/-6)"))
    elif cfg.tune_grain:
        raw.append((19, "imola_tune_grain_c2_v1", "DSP", "sensor_video", "Opt-In Imola2 --tune-grain (HevcSaoMode=0, DbfAlpha/Beta=-6, VIPT)"))
    if cfg.bt_mic or cfg.bt_earbud_mic or cfg.bt_a2dp or cfg.usb_mic or cfg.tc_jamsync:
        raw.append((19, "avcam_bt_audio_c2_v1", "DSP", "ergonomics", "Wave 49 Shared av-cam.bin 48 kHz LPCM Bridge + Dual-Mono -12 dB Safety Track & True-Peak Limiter"))
    if cfg.bt_mic:
        raw.append((37, "bt_mic_c2_v1", "AP", "ergonomics", "Opt-In Wave 27 Camera-Side BT Wireless Mic (libbsa + BTAB Mailbox, Slot #24)"))
    if "cinema_lab" not in d:
        raw.append((19, "cinema_lab_c2_v1", "AP", "ergonomics", "Wave 54 4-Group 'Cinema Lab' Hub Static Menu Tables (G01=17 Video + G02=18 Tools + G03=15 Pro Lab + G04=18 Frontier = 68)"))
    if "ddx_badpixel" not in d:
        raw.append((37, "ddx_badpixel_c2_v1", "CP+AP", "sensor_video", "Wave 33.0 Bad-Pixel DDX Defective-Pixel Remapper (G03 #1, 0x02A3, 0 B cave)"))
    if "auto_recog" not in d:
        raw.append((37, "auto_recog_c2_v1", "AP", "ergonomics", "Wave 33.0 Auto Subject AI Auto-Recognition Switcher (G03 #2, 0x00A8, 0 B cave)"))
    if "focus_hold" not in d:
        raw.append((37, "focus_hold_c2_v1", "AP", "monitoring_optics", "Wave 33.0 Focus-Hold Pro AF-Lock Latch & Smart Trigger (G03 #3, 0x0268, 0 B cave)"))
    if "ultra_hdr" not in d:
        raw.append((37, "ultra_hdr_c2_v1", "AP", "color_stills", "Wave 33.0 ISO 21496-1 Ultra HDR Gain Map & Playback UHDR Badge (G03 #4, 0x0175, 0 B cave)"))
    if "ibis_assist" not in d:
        raw.append((37, "ibis_assist_c2_v1", "CP+AP", "monitoring_optics", "Wave 33.0 IBIS Stability Box (<=1/15s) & Zoom Focal Pill (G03 #5, 0x02A6, 0 B cave)"))
    if "menu_icons_ux" not in d:
        raw.append((37, "menu_icons_ux_c2_v1", "AP", "ergonomics", "Wave 54 Native 6-Tile Cinema Command Deck (2x C2) + Unified NATV Engine + 50 Native 70x60 Sony UXC Icons (G03 #6, 384 B cave)"))
    if "rec_mag" not in d:
        raw.append((37, "rec_mag_c2_v1", "AP", "ergonomics", "Wave 43 Live Focus Magnifier During Movie REC (G01 #17, avail_697 200 B cave, S&Q hard-refused)"))
    if cfg.unfilter_lens:
        raw.append((37, "lens_burst_unfilter_c2_v1", "CP+AP", "monitoring_optics", "Opt-In Wave 33.0 3rd-Party Lens Unfilter & 12-Bit E-Shutter Burst Lab (G03 #7, 0x03B8)"))
    if cfg.arcade:
        raw.append((37, "arcade_optin_c2_v1", "AP", "ergonomics", "Opt-In Wave 33.0 Camera Arcade Suite (G03 #8, 0x0172, 0 mmap when Off)"))
    if cfg.bt_a2dp:
        raw.append((37, "bt_a2dp_mon_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 35 Wireless Bluetooth A2DP Headphone Monitoring (48 kHz Stereo SBC via libbsa.so)"))
    if cfg.bt_earbud_mic:
        raw.append((37, "bt_earbud_mic_c2_v1", "AP", "ergonomics", "Opt-In Wave 36 Direct Bluetooth Earbuds Mic (HFP/mSBC 16 kHz -> 48 kHz BTAB)"))
    if cfg.field_triggers:
        raw.append((37, "field_triggers_c2_v1", "AP", "color_stills", "Opt-In Wave 36 Optical Motion & Acoustic Clap/Snap Field Triggers"))
    if cfg.vintage_lens:
        raw.append((37, "vintage_lens_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 36 Vintage Manual Lens Profiles (SD LENSES.CFG + IBIS + Focus Assist)"))
    if cfg.wifi_gallery:
        raw.append((37, "wifi_gallery_c2_v1", "AP", "ergonomics", "Opt-In Wave 36 In-Camera Wi-Fi Instant Photo Gallery & Web Server (Read-Only SD)"))
    if cfg.apple_live_photo:
        raw.append((37, "apple_live_photo_c2_v1", "AP", "color_stills", "Opt-In Wave 37 Live Photos (3 s MJPEG QuickTime .MOV + UUID JPEG)"))
    if cfg.face_af_burst:
        raw.append((37, "face_af_burst_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 37 Face-Only Video AF Hold + Smart Burst Buffer Throttle & Gauge"))
    if cfg.melanin_lab:
        raw.append((37, "melanin_tone_c2_v1", "AP", "color_stills", "Opt-In Wave 38 Real-Tone Melanin Cinema Lab: MST 1-10 False Color + 4 Spectral MLUTs + Spot Meter"))
    if cfg.af_pro:
        raw.append((37, "af_pro_tune_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 38 AF Pro & Melanin-Safe Face AE Tuning + Dual-Read Lock Telemetry"))
    if cfg.usb_mic:
        raw.append((37, "usb_audio_mic_c2_v1", "AP", "ergonomics", "Opt-In Wave 39 Direct USB-C UAC2 Microphone Input (ALSA 24/32-bit -> 48 kHz BTAB)"))
    if cfg.qr_labs:
        raw.append((37, "qr_labs_c2_v1", "AP", "ergonomics", "Opt-In Wave 39 Optical QR Labs Config, Sub-Frame Timecode Sync & On-Screen Crew QR"))
    if cfg.srt_monitor:
        raw.append((37, "srt_stream_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 39 Wi-Fi Director Monitor (AES-128 SRT + PIN-Locked HTTP MJPEG Liveview)"))
    if cfg.anamorphic_ibis:
        raw.append((37, "anamorphic_ibis_c2_v1", "CP+AP", "monitoring_optics", "Opt-In Wave 41 True Anamorphic IBIS Axis Scaling (P0 SOLID .text CP Fix + 1.33x-2.0x + 90-deg Vertiscope + NATV Pill)"))
    if cfg.tc_jamsync:
        raw.append((37, "tc_jamsync_c2_v1", "AP", "monitoring_optics", "Opt-In Wave 43 Dual-Mode Studio Timecode Jam-Sync (3.5 mm LTC + LAN UDP :9042 + TOD RTC, G04 #15)"))
    if cfg.freed_vp:
        raw.append((37, "freed_vp_c2_v1", "AP", "sensor_video", "Opt-In Wave 43 Native FreeD D1 60 Hz Virtual Production & SMPTE RIS camdkit JSON (G04 #16)"))
    if cfg.midi_fiz:
        raw.append((37, "midi_fiz_c2_v1", "AP", "ergonomics", "Opt-In Wave 43 Zero-Motor USB-C MIDI / HID Cinema FIZ Deck (snd-usbmidi-lib + usbhid, G04 #17)"))
    if cfg.instax_print:
        raw.append((37, "instax_print_c2_v1", "AP", "color_stills", "Opt-In Wave 44 Direct Bluetooth Instax Link Instant Printer (Mini / Square / Wide, libbsa.so BLE GATT, G04 #18)"))
    if cfg.ff60_engine == "sq240p":
        raw.append((37, "sq240p_menu_c2_v1", "AP", "sensor_video", "Wave 54.4 Live 240p/200p Slow-Mo Switcher (Cinema Lab: Video #18 — Stock 120p <-> 239.76p/200p, Default-Off)"))
    if cfg.ff60_engine == "lowrs" or cfg.rs_gyro:
        raw.append((37, "rs_lab_menu_c2_v1", "AP", "sensor_video", "Opt-In Wave 46/49/51 Rolling Shutter Lab & HW Horizon Lock (+-10/15°) + zero-NVRAM auto-Active Movie SteadyShot & auto-restore (Cinema Lab G03 #9 & Tab 2 G10)"))
    if cfg.usb_ssd:
        raw.append((37, "usb_ssd_rec_c2_v1", "AP", "sensor_video", "Opt-In Wave 47/48/51 Direct USB-C SSD Movie Recording + Sony Beets 5V/900mA Host/VBUS + Bench + Eject (Cinema Lab G03 #10 & Tab 7 G13)"))
    if cfg.split_lut:
        raw.append((37, "split_lut_c2_v1", "NEON", "monitoring_optics", "Opt-In Wave 49/51 Live Touch-Drag Split-Screen LUT Compare — 10%..90% capacitive LCD wipe & frameless divider ticks (Cinema Lab G03 #11 & Tab 2 G06)"))
    if cfg.cache_rec:
        raw.append((37, "cache_rec_c2_v1", "NEON", "sensor_video", "Opt-In Wave 50/51 Video Pre-Record / Cache Rec 3s/5s/10s Rolling MJPEG + 48 kHz PCM + SMPTE TC .MOV + Cinema Line PRE indicator (Cinema Lab G03 #12 & Tab 2 G01)"))
    if cfg.step_crop:
        raw.append((37, "step_crop_c2_v1", "AP", "color_stills", "Opt-In Wave 50/51 Digital Teleconverter / Step Crop 1.0x/1.4x (16.8MP)/2.0x (8.3MP) — Leica/RX1R optical framelines & C2/Delete hold cycle (Cinema Lab G03 #13 & Tab 2 G00)"))
    if cfg.xhalf:
        raw.append((37, "xhalf_diptych_c2_v1", "AP", "color_stills", "Opt-In Wave 54 X-Half 2-in-1 Diptych & Analog Film Roll (12/24/36-Exp Roll + Half-Frame Side-by-Side JPEG, Cinema Lab G03 #14, 0 NAND/NVRAM)"))
    if cfg.provenance:
        raw.append((37, "provenance_sign_c2_v1", "AP", "ergonomics", "Opt-In Wave 54 Local Ed25519 Capture Provenance (.prov.json SHA-256 + Ed25519 Sidecar Signer, Cinema Lab G03 #15, 0 NAND/NVRAM)"))
    if "cinema_lab" not in d:
        raw.append((37, "cinema_lab_label_c2_v1", "AP", "ergonomics", "4-Group 'Cinema Lab' Hub ASLR Child Pointers & Runtime Labels (G01..G04, n_groups 1->5 LAST)"))
    if "film_recipes" not in d:
        raw.append((37, "film_recipes_c2_v1", "AP", "color_stills", "9 Atomic Fuji/Leica/Kodak Film Recipes"))


def build_cli_args(cfg: SuiteConfig, action: str = "go", include_wake_heal_flag: bool = True) -> list[str]:
    """Build strictly allowlisted argv flags for apply_a7cii_suite.py."""
    if action not in ALLOWED_ACTIONS:
        raise ValueError(f"Unsupported action '{action}'.")
    errors = validate_config(cfg)
    if errors:
        raise ValueError("; ".join(errors))

    argv: list[str] = ["--mode", cfg.mode]
    spec = MODES_BY_ID[cfg.mode]

    if cfg.pal and not spec.pal_only:
        argv.append("--pal")

    if cfg.mode != "shutter-only":
        eng = FF60_ENGINES_BY_ID[cfg.ff60_engine]
        if eng.cli_flag:
            argv.append(eng.cli_flag)

    if cfg.hevc25:
        argv.append("--hevc25")
    if cfg.hevc30:
        argv.append("--hevc30")
    if cfg.pro_bitrate:
        argv.append("--pro-bitrate")
    if cfg.si:
        argv.append("--si")
    if cfg.si_hevc:
        argv.append("--si-hevc")
    if cfg.legacy_4k:
        argv.append("--legacy-4k")
    if cfg.precap:
        argv.append("--precap")

    if cfg.mode != "shutter-only":
        for mod in MODULE_TOGGLES:
            if mod.open_gate_only and not spec.open_gate:
                if not (
                    (
                        cfg.ff60_engine in (
                            "allfps", "og6k30p_scope", "sq240p", "og58k_50p", "highfps_scope", "scope120p", "og1080_hfr",
                            "og1080_120p", "gate3_pal50", "og30p_4k", "scope30p_12b",
                        )
                        and mod.key in ("play2560", "play_cinema")
                    )
                    or (cfg.ff60_engine in ("og6k30p_scope", "og58k_50p") and mod.key == "play57proxy")
                ):
                    continue
            if mod.key in cfg.disabled_modules:
                argv.append(mod.cli_flag)
        if cfg.af_spot:
            argv.append("--af-spot")
        if cfg.imola_master:
            argv.append("--imola-master")
        elif cfg.tune_grain:
            argv.append("--tune-grain")
        if cfg.bt_mic:
            argv.append("--bt-mic")
        if cfg.bt_a2dp:
            argv.append("--bt-a2dp")
        if cfg.bt_earbud_mic:
            argv.append("--bt-earbud-mic")
        if cfg.field_triggers:
            argv.append("--field-triggers")
        if cfg.vintage_lens:
            argv.append("--vintage-lens")
        if cfg.wifi_gallery:
            argv.append("--wifi-gallery")
        if cfg.apple_live_photo:
            argv.append("--apple-live-photo")
        if cfg.face_af_burst:
            argv.append("--face-af-burst")
        if cfg.melanin_lab:
            argv.append("--melanin-lab")
        if cfg.af_pro:
            argv.append("--af-pro")
        if cfg.usb_mic:
            argv.append("--usb-mic")
        if cfg.qr_labs:
            argv.append("--qr-labs")
        if cfg.srt_monitor:
            argv.append("--srt-monitor")
        if cfg.anamorphic_ibis:
            argv.append("--anamorphic-ibis")
        if cfg.tc_jamsync:
            argv.append("--tc-jamsync")
        if cfg.freed_vp:
            argv.append("--freed-vp")
        if cfg.midi_fiz:
            argv.append("--midi-fiz")
        if cfg.instax_print:
            argv.append("--instax-print")
        if cfg.rs_gyro:
            argv.append("--rs-gyro")
        if cfg.usb_ssd:
            argv.append("--usb-ssd")
        if cfg.split_lut:
            argv.append("--split-lut")
        if cfg.cache_rec:
            argv.append("--cache-rec")
        if cfg.step_crop:
            argv.append("--step-crop")
        if cfg.xhalf:
            argv.append("--xhalf")
        if cfg.provenance:
            argv.append("--provenance")
        if cfg.force_english:
            argv.append("--force-english")
        elif cfg.unlock_lang:
            argv.append("--unlock-lang")
        if cfg.unfilter_lens:
            argv.append("--unfilter-lens")
        if cfg.arcade:
            argv.append("--arcade")

    # Wave 24/30 harmonized contract: BOTH Flagship pools AND the 6 Wave 30 Lab Silicon modes
    # auto-bind Wake-Heal / Universal Lab Wake-Heal by default (opt-out via --no-wake-heal).
    if include_wake_heal_flag:
        if (_wake_heal_pool_matches(cfg) or _lab_wake_heal_eligible(cfg)) and not cfg.wake_heal:
            argv.append("--no-wake-heal")

    if cfg.clear_result:
        argv.extend(["--clear-result", cfg.clear_result.lower()])
    if cfg.remove_library:
        argv.extend(["--remove-library", cfg.remove_library.lower()])

    if action == "selftest":
        argv.append("--selftest")
    elif action == "go":
        argv.append("--go")
    elif action == "telemetry":
        argv.extend(["--telemetry", "all", "--go"])
    elif action == "putback":
        argv.extend(["--putback", "--go"])

    return argv


def format_cli_commands(
    cfg: SuiteConfig,
    action: str = "go",
    *,
    use_putback_last: bool = False,
) -> dict[str, Any]:
    """Return copy-ready PowerShell and POSIX command lines synced with current UI state."""
    argv = build_cli_args(cfg, action=action, include_wake_heal_flag=True)
    if action == "telemetry":
        base_args = ["--telemetry", "all"]
        if cfg.effective_family() == "PAL":
            base_args.insert(0, "--pal")
        base_args.append("--go")
        argv = base_args
    elif action == "putback":
        if use_putback_last:
            argv = ["--putback-last", "--go"]
        else:
            # Preserve full configuration flags (--lab-ff60p-2f, Lab engines, Frontier opt-ins,
            # --no-wake-heal, and --no-* toggles) plus --go so live put-back matches the selected suite plan.
            argv = build_cli_args(cfg, action="putback", include_wake_heal_flag=True)
            if "--go" not in argv:
                argv.append("--go")

    ps_joined = " ".join(argv)
    sh_joined = " ".join(shlex.quote(tok) for tok in argv)
    wake_flag: str | None = None
    if (_wake_heal_pool_matches(cfg) or _lab_wake_heal_eligible(cfg)) and not cfg.wake_heal:
        wake_flag = "--no-wake-heal"
    posix_cmd = f"python3 -B tools/apply_a7cii_suite.py {sh_joined}"
    posix_sudo = f"sudo {posix_cmd}" if action in ("go", "telemetry", "putback") else None
    posix_sudo_tty = f"sudo -k -H {posix_cmd}" if action in ("go", "telemetry", "putback") else None
    return {
        "action": action,
        "argv": argv,
        "powershell": f"python -B tools/apply_a7cii_suite.py {ps_joined}",
        "posix": posix_cmd,
        "posix_sudo": posix_sudo,
        "posix_sudo_tty": posix_sudo_tty,
        "wake_heal_flag": wake_flag,
    }


def config_from_dict(payload: Mapping[str, Any]) -> tuple[SuiteConfig | None, str | None, list[str]]:
    """Strictly parse and type-check an untrusted JSON payload (rejects unknown keys)."""
    if not isinstance(payload, Mapping):
        return None, None, ["Request payload must be a JSON object."]

    allowed_keys = {
        "mode",
        "pal",
        "ff60_engine",
        "wake_heal",
        "pro_bitrate",
        "hevc25",
        "hevc30",
        "si",
        "si_hevc",
        "legacy_4k",
        "precap",
        "af_spot",
        "tune_grain",
        "imola_master",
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
        "rs_gyro",
        "usb_ssd",
        "split_lut",
        "cache_rec",
        "step_crop",
        "xhalf",
        "provenance",
        "unlock_lang",
        "force_english",
        "unfilter_lens",
        "arcade",
        "disabled_modules",
        "clear_result",
        "remove_library",
        "action",
    }
    extra = sorted(str(k) for k in payload.keys() if k not in allowed_keys)
    if extra:
        return None, None, [f"Unexpected field(s): {', '.join(extra)}."]

    mode = payload.get("mode", "multi")
    if not isinstance(mode, str):
        return None, None, ["Field 'mode' must be a string."]

    ff60_engine = payload.get("ff60_engine", "gate2g")
    if not isinstance(ff60_engine, str):
        return None, None, ["Field 'ff60_engine' must be a string."]

    action = payload.get("action", "go")
    if not isinstance(action, str) or action not in ALLOWED_ACTIONS:
        return None, None, [f"Field 'action' must be one of: {', '.join(sorted(ALLOWED_ACTIONS))}."]

    bool_defaults = {
        "pal": False,
        "wake_heal": False,
        "pro_bitrate": False,
        "hevc25": False,
        "hevc30": False,
        "si": False,
        "si_hevc": False,
        "legacy_4k": False,
        "precap": False,
        "af_spot": False,
        "tune_grain": False,
        "imola_master": False,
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
        "rs_gyro": False,
        "usb_ssd": False,
        "split_lut": False,
        "cache_rec": False,
        "step_crop": False,
        "xhalf": False,
        "provenance": False,
        "unlock_lang": False,
        "force_english": False,
        "unfilter_lens": False,
        "arcade": False,
    }
    bool_vals: dict[str, bool] = {}
    for key, default in bool_defaults.items():
        val = payload.get(key, default)
        if not isinstance(val, bool):
            return None, None, [f"Field '{key}' must be a boolean."]
        bool_vals[key] = val

    raw_disabled = payload.get("disabled_modules", [])
    if not isinstance(raw_disabled, list) or not all(isinstance(x, str) for x in raw_disabled):
        return None, None, ["Field 'disabled_modules' must be a list of strings."]

    clear_result = payload.get("clear_result", None)
    if clear_result is not None:
        if not isinstance(clear_result, str):
            return None, None, ["Field 'clear_result' must be a 64-char hex string or null."]
        clear_result = clear_result.strip() or None

    remove_library = payload.get("remove_library", None)
    if remove_library is not None:
        if not isinstance(remove_library, str):
            return None, None, ["Field 'remove_library' must be a 64-char hex string or null."]
        remove_library = remove_library.strip() or None

    cfg = SuiteConfig(
        mode=mode,
        pal=bool_vals["pal"],
        ff60_engine=ff60_engine,
        wake_heal=bool_vals["wake_heal"],
        pro_bitrate=bool_vals["pro_bitrate"],
        hevc25=bool_vals["hevc25"],
        hevc30=bool_vals["hevc30"],
        si=bool_vals["si"],
        si_hevc=bool_vals["si_hevc"],
        legacy_4k=bool_vals["legacy_4k"],
        precap=bool_vals["precap"],
        af_spot=bool_vals["af_spot"],
        tune_grain=bool_vals["tune_grain"],
        imola_master=bool_vals["imola_master"],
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
        rs_gyro=bool_vals["rs_gyro"],
        usb_ssd=bool_vals["usb_ssd"],
        split_lut=bool_vals["split_lut"],
        cache_rec=bool_vals["cache_rec"],
        step_crop=bool_vals["step_crop"],
        xhalf=bool_vals["xhalf"],
        provenance=bool_vals["provenance"],
        unlock_lang=bool_vals["unlock_lang"],
        force_english=bool_vals["force_english"],
        unfilter_lens=bool_vals["unfilter_lens"],
        arcade=bool_vals["arcade"],
        disabled_modules=frozenset(raw_disabled),
        clear_result=clear_result,
        remove_library=remove_library,
    )
    errors = validate_config(cfg)
    if errors:
        return None, None, errors
    return cfg, action, []


# ---------------------------------------------------------------------------
# Progress parser
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class ProgressUpdate:
    step: int | None = None
    total_steps: int | None = None
    label: str | None = None
    phase: str | None = None  # "plan" | "offline" | "live" | "done" | "error"


def parse_progress_line(line: str) -> ProgressUpdate | None:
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
    for rx in (APPLIED_PASS_RE, SELFTEST_PASS_RE, TELEMETRY_PASS_RE):
        m = rx.match(stripped)
        if m:
            n = int(m.group(1))
            return ProgressUpdate(step=n, total_steps=n, label=stripped, phase="done")
    m = SETUP_PLAN_RE.match(stripped)
    if m:
        return ProgressUpdate(step=0, total_steps=int(m.group(2)), label=stripped, phase="plan")
    m = SETUP_STEP_RE.match(stripped)
    if m:
        return ProgressUpdate(
            step=int(m.group(1)),
            total_steps=int(m.group(2)),
            label=f"[{m.group(1)}/{m.group(2)}] {m.group(3)} {m.group(4)}",
            phase="error" if m.group(3) == "FAIL" else "live",
        )
    m = SETUP_DONE_RE.match(stripped)
    if m:
        return ProgressUpdate(label=stripped, phase="done")
    if stripped.startswith(("STOPPED", "STOP:", "FAIL ", "BUILD FAILED")):
        return ProgressUpdate(label=stripped, phase="error")
    return None


# ---------------------------------------------------------------------------
# Read-only cross-platform Sony USB detector (serial-redacted)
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


def mask_device_id(raw_id: str) -> str:
    """Keep VID/PID prefix and completely redact trailing serial numbers."""
    if not raw_id:
        return ""
    m = re.search(r"VID_([0-9A-Fa-f]{4})&PID_([0-9A-Fa-f]{4})", raw_id, re.IGNORECASE)
    if m:
        return f"USB\\VID_{m.group(1).upper()}&PID_{m.group(2).upper()}\\REDACTED"
    return "USB\\REDACTED"


def classify_sony_pid(pid: int, name: str | None = None) -> tuple[str, str]:
    if pid == A7CII_MSC_PID:
        return "mass_storage", "Sony a7C II · Mass Storage (054C:0E8A)"
    if pid in SONY_SERVICE_PIDS:
        return "service_mode", f"Sony Camera · Service Mode (054C:{pid:04X})"
    if pid == SONY_STUCK_SERVICE_PID:
        return "stuck_service", "Sony Camera · Stuck Service Mode (054C:096F — replug USB)"
    suffix = f" ({name})" if name else ""
    return "other_sony", f"Sony USB Device 054C:{pid:04X}{suffix}"


def _parse_windows_pnp_rows(rows: Sequence[Mapping[str, Any]]) -> list[DetectedCamera]:
    found: list[DetectedCamera] = []
    seen: set[tuple[int, str]] = set()
    for row in rows:
        pnp_id = str(row.get("PNPDeviceID") or "")
        m = re.search(r"VID_054C&PID_([0-9A-Fa-f]{4})", pnp_id, re.IGNORECASE)
        if not m:
            continue
        pid = int(m.group(1), 16)
        service = str(row.get("Service") or "unassigned")
        key = (pid, service.lower())
        if key in seen:
            continue
        seen.add(key)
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


def parse_windows_pnp_json(raw_json: str) -> list[DetectedCamera]:
    text = raw_json.strip()
    if not text:
        return []
    parsed = json.loads(text)
    rows = [parsed] if isinstance(parsed, dict) else list(parsed)
    return _parse_windows_pnp_rows(rows)


def _walk_ioreg(node: Mapping[str, Any]) -> Iterable[Mapping[str, Any]]:
    yield node
    for child in node.get("IORegistryEntryChildren", []) or ():
        if isinstance(child, Mapping):
            yield from _walk_ioreg(child)


def parse_macos_ioreg_plist(raw_xml: bytes) -> list[DetectedCamera]:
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
                    masked_id=f"USB\\VID_054C&PID_{pid:04X}\\REDACTED",
                )
            )
    return found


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
                masked_id=f"USB\\VID_054C&PID_{pid:04X}\\REDACTED",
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
    return _parse_windows_pnp_rows(rows)


def detect_usb_cameras(
    platform_name: str | None = None,
    runner: Callable[..., subprocess.CompletedProcess[Any]] | None = None,
) -> tuple[list[DetectedCamera], str | None]:
    """Read-only cross-platform USB detector. Never opens or writes to USB."""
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
            res = run(cmd, capture_output=True, text=True, timeout=10, **extra)
            return parse_windows_pnp_json(res.stdout or ""), None
        if plat == "darwin":
            res = run(["ioreg", "-a", "-r", "-c", "IOUSBHostDevice", "-l"], capture_output=True, timeout=10)
            return parse_macos_ioreg_plist(res.stdout or b""), None
        if plat.startswith("linux"):
            return _detect_linux_sysfs(), None
    except Exception as exc:
        return [], f"USB probe unavailable ({type(exc).__name__})"
    return [], None


def summarize_connection(cameras: Sequence[DetectedCamera]) -> dict[str, Any]:
    """Compute top-bar camera connection pill status from detected USB devices."""
    for cam in cameras:
        if cam.state == "mass_storage":
            return {
                "mode": "mass_storage",
                "led": "emerald",
                "pill": "054C:0E8A · Mass Storage",
                "detail": f"Ready for 1-session USB apply ({cam.driver})",
                "ready_for_usb": True,
            }
    for cam in cameras:
        if cam.state == "service_mode":
            return {
                "mode": "service_mode",
                "led": "cyan",
                "pill": f"{cam.vid_pid} · Service Mode",
                "detail": "Camera is currently in Sony Service Mode",
                "ready_for_usb": True,
            }
    for cam in cameras:
        if cam.state == "stuck_service":
            return {
                "mode": "stuck_service",
                "led": "crimson",
                "pill": "054C:096F · Replug USB",
                "detail": "Unplug USB cable, wait 3s, reconnect in STILLS + Mass Storage",
                "ready_for_usb": False,
            }
    return {
        "mode": "offline_sim",
        "led": "amber",
        "pill": "Offline Simulation · 0 USB",
        "detail": "Connect ILCE-7CM2 in STILLS > Mass Storage, or run Offline Selftest",
        "ready_for_usb": False,
    }


# ---------------------------------------------------------------------------
# Pure-Python Adobe .cube inspector (17^3 / 33^3) + live swatch preview
# ---------------------------------------------------------------------------

def inspect_cube_text(text: str, filename: str = "custom.cube") -> dict[str, Any]:
    """Parse and validate a standard 17^3 or 33^3 Adobe .cube file for BIONZ XR IPSX."""
    n = -1
    title: str | None = None
    domain_min = [0.0, 0.0, 0.0]
    domain_max = [1.0, 1.0, 1.0]
    triplets: list[tuple[float, float, float]] = []

    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("TITLE"):
            rest = line[5:].strip()
            if len(rest) >= 2 and rest[0] == '"' and rest[-1] == '"':
                title = rest[1:-1]
            elif rest:
                title = rest
            continue
        if line.startswith("LUT_3D_SIZE"):
            parts = line.split()
            if len(parts) < 2:
                return {"valid": False, "error": "Malformed LUT_3D_SIZE header."}
            try:
                n = int(parts[1])
            except ValueError:
                return {"valid": False, "error": "Non-integer LUT_3D_SIZE value."}
            if n not in (17, 33):
                return {
                    "valid": False,
                    "error": f"Unsupported LUT_3D_SIZE {n}. Sony BIONZ XR IPSX requires 17³ or 33³.",
                }
            continue
        if line.startswith("DOMAIN_MIN"):
            parts = line.split()
            if len(parts) >= 4:
                try:
                    vals = [float(parts[1]), float(parts[2]), float(parts[3])]
                except ValueError:
                    return {"valid": False, "error": "Invalid numeric value in DOMAIN_MIN."}
                if not all(math.isfinite(v) for v in vals):
                    return {"valid": False, "error": "Non-finite value (NaN/Infinity) in DOMAIN_MIN."}
                domain_min = vals
            continue
        if line.startswith("DOMAIN_MAX"):
            parts = line.split()
            if len(parts) >= 4:
                try:
                    vals = [float(parts[1]), float(parts[2]), float(parts[3])]
                except ValueError:
                    return {"valid": False, "error": "Invalid numeric value in DOMAIN_MAX."}
                if not all(math.isfinite(v) for v in vals):
                    return {"valid": False, "error": "Non-finite value (NaN/Infinity) in DOMAIN_MAX."}
                domain_max = vals
            continue
        if line.startswith(("LUT_1D_SIZE", "LUT_3D_INPUT_RANGE")):
            continue
        parts = line.split()
        if len(parts) >= 3:
            try:
                rv, gv, bv = float(parts[0]), float(parts[1]), float(parts[2])
            except ValueError:
                continue
            if not (math.isfinite(rv) and math.isfinite(gv) and math.isfinite(bv)):
                return {"valid": False, "error": "Non-finite value (NaN/Infinity) in .cube table."}
            triplets.append((rv, gv, bv))

    if n not in (17, 33):
        return {"valid": False, "error": "Missing LUT_3D_SIZE (expected 17 or 33)."}
    expected = n * n * n
    if len(triplets) < expected:
        return {
            "valid": False,
            "error": f"Incomplete 3D cube table: found {len(triplets):,} entries, expected {expected:,}.",
        }

    # Build 9-stop neutral-ramp preview swatches along the diagonal (r=g=b)
    swatches: list[str] = []
    sample_indices = [round(i * (n - 1) / 8.0) for i in range(9)]
    for idx in sample_indices:
        flat = idx + idx * n + idx * n * n
        r, g, b = triplets[min(flat, expected - 1)]
        ri = max(0, min(255, int(round(r * 255.0))))
        gi = max(0, min(255, int(round(g * 255.0))))
        bi = max(0, min(255, int(round(b * 255.0))))
        swatches.append(f"#{ri:02x}{gi:02x}{bi:02x}")

    clean_stem = Path(filename).stem
    suggested = re.sub(r"[^A-Za-z0-9_ .-]+", "_", (title or clean_stem).strip())[:32].strip() or "CUSTOM_LUT"

    return {
        "valid": True,
        "filename": Path(filename).name,
        "title": title or clean_stem,
        "suggested_name": suggested,
        "grid_size": n,
        "grid_label": f"{n}³ → 20³ IPSX HW",
        "entries": len(triplets),
        "expected_entries": expected,
        "domain_min": domain_min,
        "domain_max": domain_max,
        "ipsx_bytes": 48128,
        "usb_limit_bytes": 65520,
        "swatches": swatches,
    }


def make_demo_cube_text(name: str = "Cinema2383_Demo", size: int = 17) -> str:
    """Generate a clean-room synthetic warm cinema print .cube for offline testing."""
    lines = [f'TITLE "{name}"', f"LUT_3D_SIZE {size}"]
    denom = float(size - 1)
    for b in range(size):
        for g in range(size):
            for r in range(size):
                rf = r / denom
                gf = g / denom
                bf = b / denom
                # Gentle S-curve + warm highlight rolloff + subtle cool shadows
                def scurve(x: float) -> float:
                    return max(0.0, min(1.0, x * x * (3.0 - 2.0 * x) * 0.35 + x * 0.65))
                ro = min(1.0, scurve(rf) * 1.04 + 0.008 * rf)
                go = min(1.0, scurve(gf) * 0.995)
                bo = max(0.0, min(1.0, scurve(bf) * 0.94 + 0.015 * (1.0 - bf)))
                lines.append(f"{ro:.6f} {go:.6f} {bo:.6f}")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Pure-Python 640x480 simulated camera screen PNG (for offline selftest)
# ---------------------------------------------------------------------------

def render_simulated_osd_png(width: int = 640, height: int = 480) -> bytes:
    """Render a crisp 640x480 clean-room simulated Cinema Lab monitor PNG using stdlib zlib."""
    buf = bytearray(width * height * 4)

    def set_px(x: int, y: int, r: int, g: int, b: int, a: int = 255) -> None:
        if 0 <= x < width and 0 <= y < height:
            o = (y * width + x) * 4
            buf[o] = r
            buf[o + 1] = g
            buf[o + 2] = b
            buf[o + 3] = a

    def fill_rect(x0: int, y0: int, w: int, h: int, r: int, g: int, b: int) -> None:
        x1 = min(width, x0 + w)
        y1 = min(height, y0 + h)
        for y in range(max(0, y0), y1):
            row = y * width * 4
            for x in range(max(0, x0), x1):
                o = row + x * 4
                buf[o] = r
                buf[o + 1] = g
                buf[o + 2] = b
                buf[o + 3] = 255

    # Obsidian letterboxed live view gradient + subtle SMPTE tone ramp
    for y in range(height):
        row = y * width * 4
        in_scope = 74 <= y < 406
        for x in range(width):
            o = row + x * 4
            if not in_scope:
                buf[o], buf[o + 1], buf[o + 2], buf[o + 3] = 8, 10, 16, 255
            else:
                fx = x / float(width)
                fy = (y - 74) / 332.0
                base = int(18 + 38 * (1.0 - abs(fx - 0.48)) * (1.0 - 0.45 * fy))
                buf[o] = min(255, base + int(22 * fx))
                buf[o + 1] = min(255, base + int(12 * (1.0 - fy)))
                buf[o + 2] = min(255, base + int(28 * (1.0 - fx)))
                buf[o + 3] = 255

    # 2.39:1 cinema frame guides (cyan hairlines)
    fill_rect(24, 74, width - 48, 1, 34, 211, 238)
    fill_rect(24, 405, width - 48, 1, 34, 211, 238)
    # Rule of thirds subtle grid
    for gx in (width // 3, (2 * width) // 3):
        fill_rect(gx, 74, 1, 332, 42, 54, 74)
    for gy in (74 + 110, 74 + 221):
        fill_rect(24, gy, width - 48, 1, 42, 54, 74)

    # Center crosshair
    cx, cy = width // 2, height // 2
    fill_rect(cx - 12, cy, 25, 1, 245, 158, 11)
    fill_rect(cx, cy - 12, 1, 25, 245, 158, 11)

    # Top status pills (amber / emerald / cyan)
    fill_rect(20, 18, 118, 22, 20, 27, 40)
    fill_rect(20, 18, 4, 22, 245, 158, 11)
    fill_rect(148, 18, 126, 22, 20, 27, 40)
    fill_rect(148, 18, 4, 22, 16, 185, 129)
    fill_rect(490, 18, 130, 22, 20, 27, 40)
    fill_rect(490, 18, 4, 22, 34, 211, 238)

    # Simulated Waveform mini-scope box (bottom-right)
    wx, wy, ww, wh = 436, 304, 184, 90
    fill_rect(wx, wy, ww, wh, 9, 13, 21)
    fill_rect(wx, wy, ww, 1, 60, 80, 108)
    fill_rect(wx, wy + wh - 1, ww, 1, 60, 80, 108)
    fill_rect(wx, wy, 1, wh, 60, 80, 108)
    fill_rect(wx + ww - 1, wy, 1, wh, 60, 80, 108)
    for i in range(4, ww - 4):
        wave_y = int(wy + wh * 0.52 + math.sin(i * 0.085) * 20 + math.cos(i * 0.031) * 11)
        for dy in range(-5, 6):
            set_px(wx + i, wave_y + dy, 34, 211, 238)
        set_px(wx + i, wave_y, 245, 158, 11)

    # Bottom IRE ramp legend bar
    ire_colors = (
        (96, 40, 168), (37, 99, 235), (34, 211, 238), (16, 185, 129),
        (163, 230, 53), (245, 158, 11), (249, 115, 22), (239, 68, 68),
    )
    bar_w = 28
    for idx, (r, g, b) in enumerate(ire_colors):
        fill_rect(24 + idx * (bar_w + 4), 432, bar_w, 16, r, g, b)

    def chunk(tag: bytes, payload: bytes) -> bytes:
        c = tag + payload
        return struct.pack(">I", len(payload)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    raw_rows = bytearray()
    stride = width * 4
    for y in range(height):
        raw_rows.append(0)
        raw_rows.extend(buf[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw_rows), 6))
        + chunk(b"IEND", b"")
    )


# ---------------------------------------------------------------------------
# Tool path resolution (generic, zero personal paths)
# ---------------------------------------------------------------------------

def resolve_tool_paths(start_dir: Path | None = None, env: Mapping[str, str] | None = None) -> dict[str, Path | None]:
    """Locate suite tools strictly from trusted anchors (A7CII_MOD_ROOT, checkout root, or exe_dir).

    Never walks arbitrary `Path.cwd()` or ancestor directories and never accepts bare root scripts.
    """
    env_map = os.environ if env is None else env
    roots: list[Path] = []
    mod_root = (env_map.get("A7CII_MOD_ROOT") or "").strip()
    if mod_root:
        roots.append(Path(mod_root).expanduser().resolve())
    if getattr(sys, "frozen", False):
        exe_dir = Path(sys.executable).resolve().parent
        roots.append(exe_dir)
        meipass = getattr(sys, "_MEIPASS", None)
        if meipass:
            roots.append(Path(meipass).resolve())
    if start_dir is not None:
        base = Path(start_dir).resolve()
        roots.append(base)
        if base.parent.name == "apps":
            roots.append(base.parent.parent)
    else:
        roots.append(Path(__file__).resolve().parent.parent.parent)

    def find_first(rel_candidates: Sequence[tuple[str, ...]]) -> Path | None:
        seen: set[Path] = set()
        for r in roots:
            if r in seen:
                continue
            seen.add(r)
            for parts in rel_candidates:
                cand = r.joinpath(*parts)
                if cand.is_file():
                    return cand
        return None

    return {
        "suite_script": find_first((
            ("tools", "apply_a7cii_suite.py"),
            ("sony-a7cii-feature-research", "tools", "apply_a7cii_suite.py"),
        )),
        "mlut_pusher": find_first((
            ("tools", "push_mlut_cube.py"),
            ("sony-a7cii-feature-research", "tools", "push_mlut_cube.py"),
        )),
        "screen_grabber": find_first((
            ("tools", "grab_camera_screen.py"),
            ("sony-a7cii-feature-research", "tools", "grab_camera_screen.py"),
        )),
        "setup_script": find_first((
            ("tools", "setup_workspace.py"),
            ("sony-a7cii-feature-research", "tools", "setup_workspace.py"),
        )),
        "pilot_build_script": find_first((
            ("pilot-ap", "tools", "build_ap_package.py"),
            ("sony-a7cii-feature-research", "pilot-ap", "tools", "build_ap_package.py"),
        )),
        "pilot_stage_script": find_first((
            ("pilot-ap", "tools", "stage_sd_cinemalab.py"),
            ("sony-a7cii-feature-research", "pilot-ap", "tools", "stage_sd_cinemalab.py"),
        )),
        "pilot_flasher_script": find_first((
            ("pilot-ap", "tools", "pilot_ap_flasher.py"),
            ("sony-a7cii-feature-research", "pilot-ap", "tools", "pilot_ap_flasher.py"),
        )),
        "pilot_tests_script": find_first((
            ("pilot-ap", "tests", "run_all_tests.py"),
            ("sony-a7cii-feature-research", "pilot-ap", "tests", "run_all_tests.py"),
        )),
    }


def _has_symlink_between(target: Path, root: Path) -> bool:
    """Return True if target or any intermediate directory up to (and including) root is a symlink/junction."""
    cur = target
    while True:
        if is_symlink_or_junction(cur):
            return True
        if cur == root or cur.parent == cur:
            break
        cur = cur.parent
    return is_symlink_or_junction(root)


def _reject_manifest_json_constant(val: str) -> Any:
    raise ValueError(f"Non-finite JSON constant not allowed in manifest: {val}")


def validate_last_applied_suite_data(data: Any) -> dict[str, Any] | None:
    """Strictly validate last_applied_suite.json schema: non-empty list of valid [level, design(, sha256)] with no duplicates."""
    if not isinstance(data, dict):
        return None
    mode = data.get("mode")
    if not isinstance(mode, str) or not mode.strip():
        return None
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
        if not isinstance(design, str) or ".." in design or not DESIGN_NAME_RE.fullmatch(design):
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


def load_last_applied_suite_manifest(path: Path | None, root: Path | None = None) -> dict[str, Any] | None:
    """Safely load and schema-validate last_applied_suite.json (bounded read, no NaN/Infinity, no symlinks/junctions)."""
    if path is None:
        return None
    p = Path(path)
    if root is not None:
        if _has_symlink_between(p, Path(root)):
            return None
    else:
        if is_symlink_or_junction(p) or is_symlink_or_junction(p.parent):
            return None
        if p.parent.name == "camera_private" and is_symlink_or_junction(p.parent.parent):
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
        data = json.loads(raw.decode("utf-8"), parse_constant=_reject_manifest_json_constant)
    except (UnicodeDecodeError, json.JSONDecodeError, ValueError):
        return None
    return validate_last_applied_suite_data(data)


def find_last_applied_suite_manifest(tools: Mapping[str, Path | None] | None = None) -> Path | None:
    """Locate session-local windows/camera_private/last_applied_suite.json, rejecting symlinks/junctions."""
    if tools is not None:
        suite_script = tools.get("suite_script")
        if suite_script is None or is_symlink_or_junction(suite_script):
            return None
    else:
        suite_script = None
    repo_root = (
        suite_script.parent.parent
        if suite_script and suite_script.parent.name == "tools"
        else (suite_script.parent if suite_script else Path(__file__).resolve().parent.parent.parent)
    )
    candidates = [
        Path(os.environ["A7CII_UPSTREAM_DIR"]).expanduser()
        if os.environ.get("A7CII_UPSTREAM_DIR") else None,
        repo_root / "a7cii-open-gate-test",
        repo_root / "tools" / "a7cii-open-gate-test",
        repo_root.parent / "a7cii-open-gate-kit-v1",
        repo_root.parent / "a7cii-open-gate-test",
    ]
    seen: set[Path] = set()
    for up in candidates:
        if up is None:
            continue
        if is_symlink_or_junction(up):
            continue
        if up.parent.name == "tools" and is_symlink_or_junction(up.parent):
            continue
        try:
            resolved_up = up.resolve(strict=True)
        except OSError:
            continue
        if resolved_up in seen:
            continue
        seen.add(resolved_up)
        cand = up / "windows" / "camera_private" / "last_applied_suite.json"
        if _has_symlink_between(cand, up) or not cand.is_file():
            continue
        try:
            if not cand.resolve(strict=True).is_relative_to(resolved_up):
                continue
        except OSError:
            continue
        return cand
    return None


PILOT_AP_STOCK_APPFW_SHA256 = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
PILOT_AP_PATCHED_APPFW_SHA256 = "2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b"
PILOT_AP_ACK_PHRASE = "I ACCEPT NAND BRICK RISK"
PILOT_AP_PROFILES: tuple[str, ...] = ("ap-only", "cinema-lab-core", "flagship-ntsc", "flagship-pal")


def inspect_pilot_ap_readiness(tools: Mapping[str, Path | None]) -> dict[str, Any]:
    """Path-free status summary for the optional advanced Pilot-AP NAND workspace."""
    build_p = tools.get("pilot_build_script")
    stage_p = tools.get("pilot_stage_script")
    flash_p = tools.get("pilot_flasher_script")
    tests_p = tools.get("pilot_tests_script")
    pilot_root = build_p.parent.parent if (isinstance(build_p, Path) and build_p.is_file()) else None
    pkg_dir = (pilot_root / "dist" / "a7c2-pilot-ap-pkg") if pilot_root else None
    pkg_built = bool(
        pkg_dir
        and (pkg_dir / "pilot_a7c2.so").is_file()
        and (pkg_dir / "pilot_ap_flash_a7c2.so").is_file()
        and (pkg_dir / "sd_card_root" / "pilot" / "modules" / "project_a7cii_bridge.so").is_file()
    )
    return {
        "available": bool(pilot_root is not None),
        "build_script_available": bool(isinstance(build_p, Path) and build_p.is_file()),
        "stage_script_available": bool(isinstance(stage_p, Path) and stage_p.is_file()),
        "flasher_script_available": bool(isinstance(flash_p, Path) and flash_p.is_file()),
        "tests_script_available": bool(isinstance(tests_p, Path) and tests_p.is_file()),
        "package_built": pkg_built,
        "target_model": TARGET_MODEL,
        "target_firmware": TARGET_FIRMWARE,
        "stock_appfw_sha256": PILOT_AP_STOCK_APPFW_SHA256,
        "patched_appfw_sha256": PILOT_AP_PATCHED_APPFW_SHA256,
        "cp_nand_writes": 0,
        "profiles": list(PILOT_AP_PROFILES),
        "commands": {
            "build_offline": "python -B pilot-ap/tools/build_ap_package.py",
            "run_tests": "python -B pilot-ap/tests/run_all_tests.py",
            "stage_sd": "python -B pilot-ap/tools/stage_sd_cinemalab.py --profile flagship-ntsc",
            "preflight_readonly": "python -B pilot-ap/tools/pilot_ap_flasher.py --preflight-only --strategy 2stage-barrier --backup-dir ./pilot-backup --pilot-cli <path/to/pilot.py>",
            "install_nand": "python -B pilot-ap/tools/pilot_ap_flasher.py --install --yes --strategy 2stage-barrier --backup-dir ./pilot-backup --pilot-cli <path/to/pilot.py>",
            "rollback_stock": "python -B pilot-ap/tools/pilot_ap_flasher.py --rollback --yes --strategy 2stage-barrier --backup-dir ./pilot-backup --pilot-cli <path/to/pilot.py>",
        },
    }


def inspect_workspace_readiness(
    tools: Mapping[str, Path | None],
    profile: str = "flagship",
) -> dict[str, Any]:
    """Return path-free workspace readiness flags for Studio Hub's first-run setup card."""
    suite_script = tools.get("suite_script")
    setup_script = tools.get("setup_script")
    repo_root = (
        suite_script.parent.parent
        if suite_script and suite_script.parent.name == "tools"
        else (suite_script.parent if suite_script else Path.cwd())
    )

    upstream_candidates = [
        Path(os.environ["A7CII_UPSTREAM_DIR"]).expanduser()
        if os.environ.get("A7CII_UPSTREAM_DIR") else None,
        repo_root / "a7cii-open-gate-test",
        repo_root / "tools" / "a7cii-open-gate-test",
        repo_root.parent / "a7cii-open-gate-kit-v1",
        repo_root.parent / "a7cii-open-gate-test",
    ]
    upstream_root = next(
        (
            p for p in upstream_candidates
            if p is not None
            and (p / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "one_session.py").is_file()
        ),
        None,
    )

    helper_c2 = (
        upstream_root / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
        if upstream_root else None
    )
    helper_dir = (
        upstream_root / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
        if upstream_root else None
    )

    patches_ok = bool(
        helper_dir
        and (helper_dir / "readcheck.c").is_file()
        and "L16_CHUNK" in (helper_dir / "readcheck.c").read_text(encoding="utf-8", errors="ignore")
        and (helper_dir / "readcheck_avdec_og_v2.c").is_file()
    )

    so_present = 0
    local_pins_ok = False
    if helper_c2 and helper_c2.is_dir():
        so_present = sum(1 for f in helper_c2.glob("libJit_c2_level*.so") if f.is_file())
        local_pins_ok = (helper_c2 / "local_pins.json").is_file()

    fw_candidates = [
        Path(os.environ["A7CII_UNPACKED_DIR"]).expanduser()
        if os.environ.get("A7CII_UNPACKED_DIR") else None,
        repo_root / "unpacked_201",
        repo_root.parent / "unpacked_201",
    ]
    fw_ok = any(
        p is not None
        and (p / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so").is_file()
        and (p / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin").is_file()
        for p in fw_candidates
    )

    venv_py = (
        repo_root
        / ".venv"
        / ("Scripts" if os.name == "nt" else "bin")
        / ("python.exe" if os.name == "nt" else "python3")
    )
    has_venv = venv_py.is_file()

    min_flagship_helpers = MIN_FLAGSHIP_HELPERS
    helpers_expected = EXPECTED_HELPERS_TOTAL
    ready = bool(upstream_root and patches_ok and so_present >= min_flagship_helpers)
    needs_setup = not ready
    py_cmd = "python" if os.name == "nt" else "python3"

    return {
        "ready": ready,
        "needs_setup": needs_setup,
        "setup_script_available": bool(setup_script and setup_script.is_file()),
        "upstream_present": upstream_root is not None,
        "runtime_patches_ok": patches_ok,
        "firmware_unpacked": fw_ok,
        "local_venv_present": has_venv,
        "helpers_built": so_present,
        "helpers_expected": helpers_expected,
        "helpers_min_flagship": min_flagship_helpers,
        "expected_bodydata_size": EXPECTED_BODYDATA_SIZE,
        "expected_bodydata_sha256": EXPECTED_BODYDATA_SHA256,
        "local_pins_present": local_pins_ok,
        "recommended_profile": profile,
        "cli_install_deps": f"{py_cmd} -B tools/setup_workspace.py --install-deps",
        "cli_bootstrap": f"{py_cmd} -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT --profile {profile} --jobs 4",
        "cli_check": f"{py_cmd} -B tools/setup_workspace.py --check --profile {profile}",
    }


_WINDOWS_RESERVED_DEVICE_NAMES: frozenset[str] = frozenset({
    "CON", "PRN", "AUX", "NUL",
    "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
    "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
})
_MACOS_SYSTEM_SYMLINKS: frozenset[Path] = frozenset({
    Path("/tmp"),
    Path("/var"),
    Path("/etc"),
})
def _os_isjunction(p: Path) -> bool:
    fn = getattr(os.path, "isjunction", None)
    if callable(fn) and fn(p):
        return True
    try:
        st = p.lstat()
    except OSError:
        return False
    attrs = getattr(st, "st_file_attributes", 0)
    if attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
        return True
    return False

_QUOTED_HOST_PATH_RE = re.compile(
    r"""(["'])(?:[A-Za-z]:[\\/][^"'\r\n]+|\\\\[^"'\r\n]+|//[^"'\r\n]+|/(?:[Uu]sers|home|mnt/[a-zA-Z]|private/(?:var|tmp|etc)|var/folders|Volumes)/[^"'\r\n]*)\1"""
)
_WIN_DRIVE_PATH_RE = re.compile(
    r"""[A-Za-z]:(?:\\+|/)(?:[^\\/:\r\n"'<>|,;=()]+(?:\\+|/))*[^\s"'<>|,;)]+"""
)
_WIN_USERS_PATH_RE = re.compile(
    r"""[A-Za-z]:(?:\\+|/)[Uu]sers(?:\\+|/)[^\\/:\r\n"'<>|,;=()]+"""
)
_POSIX_USERS_PATH_RE = re.compile(
    r"""(?<![A-Za-z0-9_])/(?:[Uu]sers|home)/(?:[^/:\r\n"'<>|,;=()]+/)*[^\s"'<>|,;)]+"""
)
_UNC_PATH_RE = re.compile(
    r"""(?<![A-Za-z0-9_:])(?:\\\\|//)[^\s"'<>|,;)]+"""
)
_POSIX_SYS_HOST_PATH_RE = re.compile(
    r"""(?<![A-Za-z0-9_])/(?:mnt/[a-zA-Z]|private/(?:var|tmp|etc)|var/folders|Volumes)/[^\s"'<>|,;)]+"""
)


def redact_error_paths(msg: str) -> str:
    """Strip host filesystem paths (including usernames with spaces & arbitrary drive roots) from error text."""
    out = str(msg or "")
    if not out:
        return ""
    host_roots: list[str] = []
    seen: set[str] = set()
    raw_roots = [os.environ.get("USERPROFILE"), os.environ.get("HOME")]
    try:
        raw_roots.append(str(Path.home()))
    except Exception:
        pass
    try:
        td = tempfile.gettempdir()
        if td and td.rstrip("\\/") not in ("/tmp", "/var/tmp"):
            raw_roots.append(td)
    except Exception:
        pass
    for raw in raw_roots:
        if not raw or len(raw.strip()) < 4:
            continue
        clean = raw.strip().rstrip("\\/")
        for cand in (clean, clean.replace("\\", "/"), clean.replace("\\", "\\\\")):
            if cand and len(cand) >= 4 and cand not in seen:
                seen.add(cand)
                host_roots.append(cand)
    host_roots.sort(key=len, reverse=True)
    for root in host_roots:
        out = re.sub(re.escape(root) + r"""(?:[\\/][^\s"'<>|,;)]*)?""", "<redacted-path>", out, flags=re.IGNORECASE)
    out = _QUOTED_HOST_PATH_RE.sub(r"\1<redacted-path>\1", out)
    out = _WIN_DRIVE_PATH_RE.sub("<redacted-path>", out)
    out = _WIN_USERS_PATH_RE.sub("<redacted-path>", out)
    out = _POSIX_USERS_PATH_RE.sub("<redacted-path>", out)
    out = _UNC_PATH_RE.sub("<redacted-path>", out)
    out = _POSIX_SYS_HOST_PATH_RE.sub("<redacted-path>", out)
    out = re.sub(r"""(?<![A-Za-z0-9_])/tmp/(?!jiritsu(?:/|\b))[^\s"'<>|,;)]+""", "<redacted-path>", out)
    return out

def reject_unsafe_local_path(raw: Any, *, field_name: str = "path") -> str:
    r"""Strictly validate a local path string BEFORE any filesystem syscall.

    Rejects UNC shares, Windows device prefixes (\\?\, \\.\), drive-relative paths (C:foo),
    Windows reserved DOS device names (CON, PRN, AUX, NUL, COM1-9, LPT1-9), control chars, and '..'.
    """
    if not isinstance(raw, str):
        raise ValueError(f"Field '{field_name}' must be a string.")
    cleaned = raw.strip()
    if len(cleaned) >= 2 and cleaned[0] == cleaned[-1] and cleaned[0] in ('"', "'"):
        cleaned = cleaned[1:-1].strip()
    if not cleaned or any(ord(ch) < 0x20 or ord(ch) == 0x7F for ch in cleaned):
        raise ValueError(f"Field '{field_name}' is empty or contains invalid control characters.")
    if cleaned.startswith(("\\\\", "//", "\\/", "/\\")):
        raise ValueError(f"UNC network shares and Windows device paths are forbidden in '{field_name}'.")
    if (
        len(cleaned) >= 2
        and cleaned[0].isascii()
        and cleaned[0].isalpha()
        and cleaned[1] == ":"
        and (len(cleaned) == 2 or cleaned[2] not in ("\\", "/"))
    ):
        raise ValueError(f"Drive-relative Windows paths are forbidden in '{field_name}'.")
    segments = re.split(r"[\\/]+", cleaned)
    if ".." in segments:
        raise ValueError(f"Path traversal ('..') is forbidden in '{field_name}'.")
    for idx, seg in enumerate(segments):
        if not seg:
            continue
        if idx == 0 and len(seg) == 2 and seg[0].isascii() and seg[0].isalpha() and seg[1] == ":":
            continue
        if ":" in seg:
            raise ValueError(f"Colon / alternate data stream syntax is forbidden in '{field_name}'.")
        base = seg.rstrip(" .").split(".", 1)[0].upper()
        if base in _WINDOWS_RESERVED_DEVICE_NAMES:
            raise ValueError(f"Windows reserved device name '{base}' is forbidden in '{field_name}'.")
    return cleaned


def is_symlink_or_junction(p: Path) -> bool:
    """Return True if `p` is a symbolic link or Windows NTFS directory junction."""
    try:
        if p.is_symlink():
            return True
    except OSError:
        return True
    try:
        if _os_isjunction(p):
            return True
    except OSError:
        return True
    return False


def _is_allowed_macos_system_alias(p: Path) -> bool:
    """Allow ONLY literal macOS /tmp, /var, /etc -> /private/{tmp,var,etc} aliases."""
    if sys.platform != "darwin":
        return False
    if p not in _MACOS_SYSTEM_SYMLINKS:
        return False
    try:
        return str(p.resolve(strict=True)) == f"/private{p.as_posix()}"
    except OSError:
        return False


def reject_symlink_or_junction_ancestors(
    target: Path,
    *,
    stop_at: Path | None = None,
    context_label: str = "path",
) -> None:
    """Walk ALL ancestors of `target`, rejecting any symlink or Windows NTFS junction."""
    cur = target if target.is_absolute() else Path(os.path.abspath(str(target)))
    stop_norm = (
        (stop_at if stop_at.is_absolute() else Path(os.path.abspath(str(stop_at))))
        if stop_at is not None
        else None
    )
    seen: set[Path] = set()
    while cur not in seen:
        seen.add(cur)
        if is_symlink_or_junction(cur) and not _is_allowed_macos_system_alias(cur):
            raise ValueError(f"Symlink or junction rejected in {context_label}: {cur.name or 'path'}")
        if stop_norm is not None and cur == stop_norm:
            break
        if cur.parent == cur:
            break
        cur = cur.parent


def resolve_safe_bodydata_path(raw_path: str) -> Path:
    """Strictly validate a local BODYDATA.DAT file path (rejects UNC/device, traversal, NULs, symlinks/junctions, non-files)."""
    cleaned = reject_unsafe_local_path(raw_path, field_name="path")
    p = Path(cleaned).expanduser()
    if is_symlink_or_junction(p):
        raise ValueError(f"Symlink or junction rejected for BODYDATA.DAT: {p.name or 'BODYDATA.DAT'}")
    reject_symlink_or_junction_ancestors(p, context_label="BODYDATA.DAT path")
    if not p.exists():
        raise FileNotFoundError(f"File not found: {p.name or 'BODYDATA.DAT'}")
    resolved = p.resolve(strict=True)
    st = resolved.stat()
    if not stat.S_ISREG(st.st_mode):
        raise ValueError(f"BODYDATA.DAT must be a regular file: {resolved.name}")
    return resolved


def validate_bodydata_file(
    raw_path: str,
    *,
    verify_sha256: bool = False,
    max_hash_bytes: int = 2 * 1024 * 1024 * 1024,
    timeout_sec: float = 45.0,
) -> tuple[Path, dict[str, Any]]:
    """Validate local BODYDATA.DAT size (1,139,929,560 B) and optionally stream SHA-256 without hanging.

    Never echoes full host paths in the returned JSON-safe metadata dictionary.
    """
    resolved = resolve_safe_bodydata_path(raw_path)
    size_bytes = resolved.stat().st_size
    size_match = size_bytes == EXPECTED_BODYDATA_SIZE

    sha256_hex: str | None = None
    sha256_checked = False
    sha256_match: bool | None = None

    if verify_sha256:
        if size_bytes > max_hash_bytes:
            raise ValueError(f"File exceeds {max_hash_bytes:,} byte safety cap for SHA-256 verification.")
        h = hashlib.sha256()
        deadline = time.monotonic() + max(1.0, float(timeout_sec))
        with resolved.open("rb") as fh:
            while True:
                if time.monotonic() > deadline:
                    raise TimeoutError("SHA-256 verification timed out before completing.")
                chunk = fh.read(4 * 1024 * 1024)
                if not chunk:
                    break
                h.update(chunk)
        sha256_hex = h.hexdigest().lower()
        sha256_checked = True
        sha256_match = sha256_hex == EXPECTED_BODYDATA_SHA256

    ready_to_build = bool(size_match and (sha256_match is not False))
    if size_match and sha256_match is True:
        msg = "Verified official Sony ILCE-7CM2 Ver. 2.01 BODYDATA.DAT (size & SHA-256 exact match)."
    elif size_match and not sha256_checked:
        msg = "Exact Ver. 2.01 file size matched (1,139,929,560 B). Ready to build offline (SHA-256 verified during unpack)."
    elif sha256_checked and sha256_match is False:
        msg = "SHA-256 mismatch — ensure you selected Sony ILCE-7CM2 (a7C II) Firmware Ver. 2.01 BODYDATA.DAT."
    else:
        msg = (
            f"Unexpected file size ({size_bytes:,} B; expected {EXPECTED_BODYDATA_SIZE:,} B for "
            f"Sony ILCE-7CM2 Ver. 2.01 BODYDATA.DAT)."
        )

    return resolved, {
        "valid": True,
        "exists": True,
        "filename": resolved.name,
        "size_bytes": size_bytes,
        "expected_size_bytes": EXPECTED_BODYDATA_SIZE,
        "size_match": size_match,
        "expected_sha256": EXPECTED_BODYDATA_SHA256,
        "sha256": sha256_hex,
        "sha256_checked": sha256_checked,
        "sha256_match": sha256_match,
        "ready_to_build": ready_to_build,
        "message": msg,
    }


def script_supports_flag(script_path: Path | None, flag: str) -> bool:
    if script_path is None or not script_path.is_file():
        return False
    try:
        text = script_path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return False
    return f'"{flag}"' in text or f"'{flag}'" in text


def platform_driver_notice(platform_name: str | None = None) -> dict[str, Any]:
    plat = platform_name or sys.platform
    if plat == "darwin":
        return {
            "platform": "macOS",
            "title": "macOS Native USB — Least-Privilege Admin Prompt (Zero Zadig)",
            "steps": [
                "Install libusb once: brew install libusb (or pip install libusb-package inside .venv).",
                "Close Photos and Image Capture before applying.",
                "Keep Studio Hub running as your regular user (never start the web server with sudo). Launch Studio Hub from Terminal so live USB actions use controlling-TTY `sudo -k -H` for that single command only — detaching Apple's mass-storage driver from 054C:0E8A while preserving Terminal's macOS TCC USB interface access.",
                "Note on macOS Sequoia/Tahoe TCC: osascript Admin dialogs can detach 054C:0E8A and then hit an IOUSBHostInterface TCC denial. If launched without a Terminal (.app), copy the single `sudo -k -H` command from Inspect command and run it in Terminal.",
            ],
        }
    if plat == "win32":
        return {
            "platform": "Windows",
            "title": "Windows Native USB — Zadig (libusb-win32 / libusb0)",
            "steps": [
                "One-time setup: bind libusb-win32 (libusb0) via Zadig for 054C:0E8A (Mass Storage) and 054C:0336 (Service Mode).",
                "Explorer hiding the camera drive letter while libusb0 is bound is expected.",
                "To restore stock Windows storage driver later, switch back to USBSTOR in Device Manager.",
            ],
        }
    return {
        "platform": "Linux",
        "title": "Linux Native USB — libusb-1.0",
        "steps": [
            "Ensure libusb-1.0 is installed and close file managers viewing the camera SD card.",
            "Run with udev rules for VID 054C (or sudo) so usb-storage detaches cleanly.",
        ],
    }


def safety_manifest(platform_name: str | None = None) -> dict[str, Any]:
    return {
        "target_model": TARGET_MODEL,
        "target_firmware": TARGET_FIRMWARE,
        "disclaimer": {
            "badge": "USE AT YOUR OWN RISK",
            "title": "Your Choice, Your Risk — Not Responsible",
            "text": (
                "Project a7C II is an independent, unofficial open-source research project not affiliated with Sony. "
                "Using any tool, script, or runtime modification is entirely your own choice and strictly at your own risk. "
                "The author and contributors are not responsible or liable for anything that happens to your camera, lens, "
                "SD card, footage, or warranty. Provided 'AS IS' without warranty of any kind."
            ),
        },
        "guarantees": [
            {
                "id": "zero_nand",
                "badge": "0 BYTES NAND",
                "title": "Temporary installation",
                "detail": "Quick Install loads tools into memory and leaves the installed firmware in place. Pilot-AP is separate.",
            },
            {
                "id": "zero_nvram",
                "badge": "0 BYTES NVRAM",
                "title": "Camera settings",
                "detail": "Quick Install does not write the tools to NVRAM. The camera can still save menu choices such as Log Shooting.",
            },
            {
                "id": "zero_paid_licenses",
                "badge": "OPEN RESEARCH",
                "title": "Commercial features",
                "detail": "Sony features that require a paid license stay outside this project.",
            },
            {
                "id": "instant_recovery",
                "badge": "10–15s RESET",
                "title": "Clearing a session",
                "detail": "After shutdown, removing the battery for 10–15 seconds clears the temporary tools. Saved menu settings, card files and any Pilot installation remain.",
            },
            {
                "id": "sd_session_snapshot",
                "badge": "SD SNAPSHOT",
                "title": "Optional session snapshot",
                "detail": "Session Snapshot stores your settings in /PRIVATE/CINEMALAB/SESSION_STATE.BIN on the card for use after a battery swap.",
            },
            {
                "id": "optional_wake_heal",
                "badge": "WAKE-HEAL (911 ms)",
                "title": "Restore on wake",
                "detail": "When enabled, Wake-Heal can restore tools after sleep or a power switch. Removing the battery clears the temporary code.",
            },
        ],
        "preflight_checklist": [
            "Verify camera firmware is Ver. 2.01 (Menu > Setup > Setup Option > Version).",
            "Turn mode dial to STILLS and set Setup > USB > USB Connection Mode = Mass Storage.",
            "Smart Proxy Auto-Gate (default ON) automatically mutes Proxy upstream on 100p/120p/240p/FF 4K 60p/2CORE modes while keeping 24p/25p play57proxy ON (manual Proxy=Off is only needed when passing --no-proxy-autogate).",
            "For Safe Put-Back or re-apply in the same boot: set Open Gate = 4K 3:2, De-Squeeze = Off, Film Roll = Stock, Recipes = Off, XPAN = Off, Guides = Off, Stills FX = Off.",
        ],
        "driver_guide": platform_driver_notice(platform_name),
        "credits": [
            {"name": "ArcaneLantern", "role": "Foundational a7C II Open Gate architecture, RAM-only loader & USB workflow"},
            {"name": "Léo Genot", "role": "Pioneering Sony 3:2 Open Gate video research & firmware analysis"},
            {"name": "QAQLeonard", "role": "Custom Film Rolls & Creative Look color-table discoveries"},
            {"name": "chocotan", "role": "Sony a7C II emulation research & Ver. 2.01 offline verification architecture"},
            {"name": "xyzhangxin", "role": "Modern BIONZ XR feature exploration across Sony mirrorless bodies"},
            {"name": "David Buchanan", "role": "BIONZ XR reverse engineering, recovery research & firmware unpacking"},
            {"name": "ma1co & Contributors", "role": "Foundational Sony-PMCA-RE tooling & USB Service Mode transport"},
            {"name": "solo-south / a7c2unlocked", "role": "Community exploration of Sony a7C II platform capabilities"},
            {"name": "soralis0912", "role": "Initial a7C II Ver. 2.01 baseline mapping & menu table research"},
        ],
    }


# Shown in the module browser. Technical mode keeps each original description.
_MODULE_SUMMARIES = {
    "play2560": "Play 3:2 and 2.40:1 clips on the camera.",
    "play57proxy": "Use smaller proxy clips to review 5.7K and 6.9K footage.",
    "play_cinema": "Keep the wide crop when playing high-bitrate clips.",
    "sd_speed_unlock": "Allow some V30 cards in faster modes. Test sustained write speed before recording.",
    "proxy_autogate": "Pause proxy recording in demanding modes such as full-frame 4K 60p.",
    "shutter": "Set motion blur by angle and keep it consistent as frame rates change.",
    "cineei": "Monitor exposure while keeping the sensor at base ISO 800 or 3200.",
    "fx3": "Add film looks, embedded LUTs and camera or reel names for clips.",
    "big6": "Swipe down for six common cinema settings.",
    "big6_pro": "Open Big6 with a custom key and recall focus or zoom positions.",
    "main_ctrl": "Put scopes and Open Gate controls on the camera’s main screens.",
    "sleepers": "Add controls for frame markers, face memory, audio volume and playback.",
    "battery": "Show the battery percentage without changing charging or temperature controls.",
    "auto_eshutter": "Use Electronic Shutter and Silent Mode in AUTO mode while keeping Flash and Long Exposure NR safeguards intact.",
    "cinema_pro": "Add shortcuts for the function menu, dials and monitor.",
    "frontier": "Use focus magnification in Bright Monitoring and add recall shortcuts.",
    "cinema_lab": "Group video settings, monitoring and optional tools in the camera menu.",
    "digital_slate": "Record a slate with timecode or test how fast your card writes.",
    "evf_auto_debounce": "Delay the viewfinder sensor by half a second to avoid accidental switching.",
    "session_snap": "Save and restore Cinema Lab settings on your SD card.",
    "hw_ctrl": "Control the recording light, viewfinder refresh rate and screen dimming.",
    "swipe_clean_ui": "Swipe twice to hide shooting overlays. Repeat to bring them back.",
    "shutter_sound": "Choose a shutter sound or load a WAV file from your card.",
    "vertical_ntsc": "Rotate the display for portrait shooting and skip the region reminder.",
    "scopes": "Check brightness and color with a waveform, vectorscope or false color.",
    "mlut_ram": "Preview up to 16 monitoring LUTs in temporary memory.",
    "frame_guides": "Compare crops and place subjects with frame lines, masks and grids.",
    "dsq": "Preview anamorphic footage at the correct proportions on screen and over HDMI.",
    "focus_rack": "Move focus between two marks or restrict autofocus to a distance range.",
    "lcd_d65_cal": "Adjust the rear screen’s white point independently of the viewfinder.",
    "focusmap_og": "See focus across the full height of a 3:2 frame.",
    "markers_og": "Show safety zones, grids and a recording border in open-gate modes.",
    "ghost_overlay": "Line up a take against a reference frame and measure brightness at the center.",
    "pro_audio_lab": "Check stereo levels and phase, generate a test tone or create timecode audio.",
    "cinema_vitals": "Monitor temperature, battery and card status. Save a thermal log to the card.",
    "cine_fiz": "Program up to four focus positions with separate timing for each move.",
    "film_rolls": "Choose from 12 film looks for photos and video.",
    "film_recipes": "Apply a film look, white balance and stills effects together.",
    "xpan": "Frame a wide panoramic photo and see lens and exposure information.",
    "stills_fx": "Add grain, a glow around highlights or a double exposure to stills.",
    "pixel_shift": "Capture 4 or 16 RAW frames for noise reduction. Sensor movement is unconfirmed.",
    "precap_timeshift": "Buffer up to one second of frames before pressing the shutter fully.",
    "cinema_textures": "Adjust fine detail and noise reduction while keeping color smoothing unchanged.",
    "astro_macro_lab": "Plan long exposures, stack focus or check star focus in the dark.",
    "film_fx_live": "Preview grain and highlight glow on the screen or in the viewfinder.",
    "motion_lab": "Explore fast electronic exposures, reflection stacking and time-lapse tools.",
    "raw_stack": "Combine RAW frames to reduce noise or save a CinemaDNG sequence.",
    "ddx_badpixel": "Keep defective-pixel correction aligned when the framing changes.",
    "auto_recog": "Switch recognition between people, animals, birds and vehicles.",
    "focus_hold": "Lock focus with a lens button and check the focus distance.",
    "ultra_hdr": "Save extra highlight detail in a JPEG for compatible HDR displays.",
    "ibis_assist": "Watch camera shake at slow shutter speeds and see the current focal length.",
    "menu_icons_ux": "Access common tools and film recipes directly from live view.",
    "rec_mag": "Magnify the preview to check focus while recording a movie. Unavailable in S&Q.",
}


_TECH_PAREN_RE = re.compile(
    r"\s*\((?:[^)]*(?:0x[0-9a-fA-F]+|_c2_v\d+|cave|G0[1-3]\s*#|NVRAM|MID\s+0x|Slot\s*#|IPC|DMA|FDs|Hook\s+\d)[^)]*)\)"
)
_TECH_PREFIX_RE = re.compile(r"^(?:Wave\s+\d+(?:\.\d+)?\s+|Opt-In\s+Wave\s+\d+(?:\.\d+)?\s+)", re.IGNORECASE)


def plain_summary_for_module(mod: ModuleToggleSpec) -> str:
    """Return a jargon-free plain-English summary for everyday shooters (strips hex VAs, caves & slot IDs)."""
    if mod.key in _MODULE_SUMMARIES:
        return _MODULE_SUMMARIES[mod.key]

    # Fall back to the catalog text for newly added modules.
    text = _TECH_PAREN_RE.sub("", mod.description)
    text = _TECH_PREFIX_RE.sub("", text)
    text = re.sub(r"\s{2,}", " ", text).strip()
    text = text.rstrip(" .;,") + "."
    return text


QUICK_EXPERIENCE_HIGHLIGHTS: tuple[dict[str, str], ...] = (
    {
        "id": "ff60p",
        "title": "Uncropped 4K 50p / 60p",
        "detail": "Use 100% of your full-frame sensor width at 50p/60p instead of Sony's 1.5x APS-C crop, with automatic Proxy protection.",
    },
    {
        "id": "open_gate",
        "title": "True 3:2 Open Gate Video",
        "detail": "Record the full sensor height in 4K, 5.7K, and 6.9K so one take reframes cleanly for both widescreen and vertical delivery.",
    },
    {
        "id": "film_stills",
        "title": "12 Film Rolls, Mist HDF & Ultra HDR",
        "detail": "Fuji, Kodak, and Ricoh color rolls, optical Black/White Mist softening, Color Chrome, XPAN 65:24 panoramas, and 35mm grain.",
    },
    {
        "id": "cinema_tools",
        "title": "Movie-REC Focus Mag, Command Deck, 1/12800 s E-Shutter & Wake-Heal",
        "detail": "Live Focus Magnifier during Movie REC, 2x C2 Cinema Command Deck (Scopes, Guides, De-Squeeze, 9 Film Recipes & Slate), 14-bit 1/12800 s E-Shutter, 180-degree Shutter Angle, Cine EI, and 911 ms Wake-Heal.",
    },
)


def _disabled_except(keep_keys: Iterable[str]) -> list[str]:
    keep = set(keep_keys)
    return [m.key for m in MODULE_TOGGLES if m.key not in keep]


CUSTOM_QUICK_PICKS: tuple[dict[str, Any], ...] = (
    {
        "id": "ff60p_minimal",
        "label": "No-Crop 4K 50p/60p (Minimal)",
        "badge": "Fastest · Stock 16:9",
        "summary": "Uncropped full-frame 4K 50p/60p + automatic Proxy safety on stock 16:9 video. Nothing else changes.",
        "config": {
            "mode": "menus-only",
            "ff60_engine": "gate2g",
            "wake_heal": False,
            "pro_bitrate": False,
            "disabled_modules": _disabled_except({"cinema_lab", "proxy_autogate", "vertical_ntsc", "battery"}),
        },
    },
    {
        "id": "ff60p_wake_heal",
        "label": "No-Crop 4K 50p/60p + Wake-Heal",
        "badge": "Survives Sleep",
        "summary": "Uncropped 4K 50p/60p + Open Gate core with 911 ms Wake-Heal so power switches keep your session alive.",
        "config": {
            "mode": "multi",
            "ff60_engine": "gate2g",
            "wake_heal": True,
            "pro_bitrate": False,
            "disabled_modules": _disabled_except({
                "cinema_lab", "proxy_autogate", "xpan", "dsq", "focusmap_og", "cineei",
                "play2560", "play57proxy", "play_cinema", "vertical_ntsc", "battery",
            }),
        },
    },
    {
        "id": "allfps_og",
        "label": "All-FPS 3:2 Open Gate",
        "badge": "24/30/60/120p",
        "summary": "Switch between 24p, 30p, 60p, and 120p in true 3:2 Open Gate from Sony's frame-rate menu with Wake-Heal.",
        "config": {
            "mode": "menus-only",
            "ff60_engine": "allfps",
            "wake_heal": True,
            "pro_bitrate": False,
            "disabled_modules": [],
        },
    },
    {
        "id": "menus_tools_only",
        "label": "Stock 16:9 + Pro Tools",
        "badge": "No Sensor Mods",
        "summary": "Keep Sony's stock 16:9 video untouched; add Shutter Angle, Cine EI, Scopes, Film Rolls & Pro Audio.",
        "config": {
            "mode": "menus-only",
            "ff60_engine": "stock_s35",
            "wake_heal": False,
            "pro_bitrate": True,
            "disabled_modules": [],
        },
    },
)


def catalog_payload() -> dict[str, Any]:
    return {
        "app_name": APP_NAME,
        "app_version": APP_VERSION,
        "target_model": TARGET_MODEL,
        "target_firmware": TARGET_FIRMWARE,
        "categories": list(CATEGORIES),
        "experience_highlights": [dict(h) for h in QUICK_EXPERIENCE_HIGHLIGHTS],
        "custom_quick_picks": [
            {
                "id": qp["id"],
                "label": qp["label"],
                "badge": qp["badge"],
                "summary": qp["summary"],
                "config": {
                    **qp["config"],
                    "disabled_modules": list(qp["config"]["disabled_modules"]),
                },
            }
            for qp in CUSTOM_QUICK_PICKS
        ],
        "presets": [
            {
                "id": p.id,
                "label": p.label,
                "badge": p.badge,
                "tagline": p.tagline,
                "config": dict(p.config),
            }
            for p in PRESETS
        ],
        "modes": [
            {
                "id": m.id,
                "title": m.title,
                "short_title": m.short_title,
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
        "ff60_engines": [
            {
                "id": e.id,
                "cli_flag": e.cli_flag,
                "label": e.label,
                "badge": e.badge,
                "target_cpu": e.target_cpu,
                "summary": e.summary,
                "requires_mode": list(e.requires_mode),
                "pal_only": e.pal_only,
                "ntsc_wake_heal_compatible": e.ntsc_wake_heal_compatible,
                "pal_wake_heal_compatible": e.pal_wake_heal_compatible,
            }
            for e in FF60_ENGINES
        ],
        "modules": [
            {
                "key": mod.key,
                "cli_flag": mod.cli_flag,
                "category": mod.category,
                "label": mod.label,
                "short_label": mod.short_label,
                "description": mod.description,
                "plain_summary": plain_summary_for_module(mod),
                "hw_tag": mod.hw_tag,
                "ram_impact": mod.ram_impact,
                "open_gate_only": mod.open_gate_only,
                "step_weight": mod.step_weight,
                "depends_on": list(mod.depends_on),
                "default_enabled": mod.default_enabled,
            }
            for mod in MODULE_TOGGLES
        ],
    }
