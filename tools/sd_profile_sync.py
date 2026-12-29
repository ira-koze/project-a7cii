#!/usr/bin/env python3
"""100% Volatile SD Session Profile Sync & USB Plug-In Auto-Restore Watch Helper.

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — Project a7C II (Wave 32).
Zero external dependencies (pure Python 3.10+ stdlib).

Safety & Clean-Room Guarantees:
  - 100% VOLATILE RAM-ONLY: Writes ZERO bytes to camera NAND flash and ZERO bytes to NVRAM!
  - Profiles live ONLY as plain JSON on the user's SD card (`/PRIVATE/CINEMALAB/PROFILE.JSON`)
    and/or local host profile store (`~/.a7cii-cinema-lab/profile.json` or custom path).
  - Strict schema & SHA-256 integrity validation + allowlisted `apply_a7cii_suite.py` flag
    construction (`shell=False` always, zero shell/command injection, zero path traversal).
  - Anti-loop USB Auto-Restore Watcher: per-session connection lock + disconnect debounce +
    cooldown timer + offline preflight check so a plugged-in camera NEVER infinite-loops.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile
import threading
import time
from typing import Any, Callable, Mapping, Sequence

SCHEMA_VERSION = 1
TARGET_MODEL = "ILCE-7CM2"
TARGET_FIRMWARE = "2.01"

SONY_VID = 0x054C
A7CII_MSC_PID = 0x0E8A
SONY_SERVICE_PIDS = (0x0336,)
SONY_STUCK_SERVICE_PID = 0x096F

SD_PROFILE_REL = Path("PRIVATE") / "CINEMALAB" / "PROFILE.JSON"
PROFILE_NAME_RE = re.compile(r"^[A-Za-z0-9 _.-]{1,64}$")

ALLOWED_MODES = frozenset({
    "multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3", "menus-only", "shutter-only",
})
PAL_ONLY_MODES = frozenset({"6.1k", "6.5k", "5.7k-4x3"})
OPEN_GATE_MODES = frozenset({"multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3"})

ALLOWED_FF60_ENGINES: dict[str, str | None] = {
    "gate2g": "--lab-ff60p-2f",
    "gate1": "--lab-ff60p-baseline",
    "stock_s35": "--no-ff60p",
    "highfps_scope": "--highfps-scope",
    "pal50_ff": "--lab-pal50-ff",
    "scope120p": "--lab-scope120p",
    "og1080_hfr": "--lab-og1080-hfr",
    "og1080_120p": "--lab-og1080-120p",
    "gate3_pal50": "--lab-gate3-pal50",
    "og30p_4k": "--lab-og30p-4k",
    "scope30p_12b": "--lab-scope30p-12b",
    "allfps": "--lab-allfps",
    "og6k30p_scope": "--lab-6k30p-scope",
    "sq240p": "--lab-sq240p",
    "og58k_50p": "--lab-58k-50p",
    "lab_raw_video": "--lab-raw-video",
}

ALLOWED_MODULE_DISABLE_FLAGS: dict[str, str] = {
    "shutter": "--no-shutter",
    "cineei": "--no-cineei",
    "fx3": "--no-fx3",
    "big6": "--no-big6",
    "big6_pro": "--no-big6-pro",
    "main_ctrl": "--no-main-ctrl",
    "dsq": "--no-dsq",
    "focusmap_og": "--no-focusmap-og",
    "markers_og": "--no-markers-og",
    "sleepers": "--no-sleepers",
    "battery": "--no-battery",
    "cinema_pro": "--no-cinema-pro",
    "frontier": "--no-frontier",
    "scopes": "--no-scopes",
    "frame_guides": "--no-frame-guides",
    "mlut_ram": "--no-mlut-ram",
    "focus_rack": "--no-focus-rack",
    "cinema_lab": "--no-cinema-lab",
    "film_recipes": "--no-film-recipes",
    "film_rolls": "--no-film-rolls",
    "xpan": "--no-xpan",
    "stills_fx": "--no-stills-fx",
    "pixel_shift": "--no-pixel-shift",
    "sd_speed_unlock": "--no-sd-unlock",
    "digital_slate": "--no-digital-slate",
    "lcd_d65_cal": "--no-lcd-cal",
    "precap_timeshift": "--no-precap-timeshift",
    "evf_auto_debounce": "--no-evf-debounce",
    "proxy_autogate": "--no-proxy-autogate",
    "cinema_textures": "--no-cinema-textures",
    "astro_macro_lab": "--no-astro-macro",
    "film_fx_live": "--no-film-fx-live",
    "motion_lab": "--no-motion-lab",
    "raw_stack": "--no-raw-stack",
    "ghost_overlay": "--no-ghost-overlay",
    "pro_audio_lab": "--no-pro-audio",
    "cinema_vitals": "--no-cinema-vitals",
    "cine_fiz": "--no-cine-fiz",
    "session_snap": "--no-session-snap",
    "hw_ctrl": "--no-hw-ctrl",
    "swipe_clean_ui": "--no-swipe-clean-ui",
    "shutter_sound": "--no-shutter-sound",
    "vertical_ntsc": "--no-vertical-ntsc",
    "ddx_badpixel": "--no-ddx",
    "auto_recog": "--no-auto-recog",
    "focus_hold": "--no-focus-hold",
    "ultra_hdr": "--no-ultra-hdr",
    "ibis_assist": "--no-ibis-assist",
    "menu_icons_ux": "--no-menu-icons",
    "rec_mag": "--no-rec-mag",
    "play2560": "--no-play2560",
    "play57proxy": "--no-play57proxy",
    "play_cinema": "--no-play-cinema",
}

OPEN_GATE_ONLY_MODULES = frozenset({"play2560", "play57proxy", "play_cinema"})

STUDIO_HUB_PRESETS: dict[str, dict[str, Any]] = {
    "flagship": {
        "mode": "multi",
        "pal": False,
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
        "unlock_lang": False,
        "force_english": False,
        "disabled_modules": [],
    },
    "gate1_baseline": {
        "mode": "multi",
        "pal": False,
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
        "unlock_lang": False,
        "force_english": False,
        "disabled_modules": [],
    },
    "menus_only": {
        "mode": "menus-only",
        "pal": False,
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
        "unlock_lang": False,
        "force_english": False,
        "disabled_modules": [],
    },
}

WAVE33_44_OPTIN_FLAGS: tuple[tuple[str, str], ...] = (
    ("unfilter_lens", "--unfilter-lens"),
    ("arcade", "--arcade"),
    ("bt_a2dp", "--bt-a2dp"),
    ("bt_earbud_mic", "--bt-earbud-mic"),
    ("field_triggers", "--field-triggers"),
    ("vintage_lens", "--vintage-lens"),
    ("wifi_gallery", "--wifi-gallery"),
    ("apple_live_photo", "--apple-live-photo"),
    ("face_af_burst", "--face-af-burst"),
    ("melanin_lab", "--melanin-lab"),
    ("af_pro", "--af-pro"),
    ("usb_mic", "--usb-mic"),
    ("qr_labs", "--qr-labs"),
    ("srt_monitor", "--srt-monitor"),
    ("anamorphic_ibis", "--anamorphic-ibis"),
    ("tc_jamsync", "--tc-jamsync"),
    ("freed_vp", "--freed-vp"),
    ("midi_fiz", "--midi-fiz"),
    ("instax_print", "--instax-print"),
)

ALLOWED_CONFIG_KEYS = frozenset({
    "mode", "pal", "ff60_engine", "wake_heal", "pro_bitrate", "hevc25", "hevc30",
    "si", "si_hevc", "legacy_4k", "precap", "af_spot", "tune_grain",
    "imola_master", "bt_mic", "unlock_lang", "force_english", "disabled_modules",
    *(k for k, _ in WAVE33_44_OPTIN_FLAGS),
})

ALLOWED_CLAB_PREF_KEYS = frozenset({
    "open_gate_mode", "desqueeze_ratio", "scope_mode", "frame_guide",
    "mlut_slot", "film_roll", "raw_nr_mode", "auto_restore_on_usb", "cooldown_sec",
})


class ProfileError(ValueError):
    """Raised when a session profile fails schema, path, or integrity validation."""


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _canonical_json(obj: Any) -> str:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True)


def compute_profile_integrity(payload: Mapping[str, Any]) -> str:
    body = {k: v for k, v in payload.items() if k != "integrity_sha256"}
    return hashlib.sha256(_canonical_json(body).encode("utf-8")).hexdigest()


def validate_suite_config(raw: Mapping[str, Any]) -> dict[str, Any]:
    """Validate and normalize Studio Hub / apply_a7cii_suite.py configuration (strict allowlist)."""
    if not isinstance(raw, Mapping):
        raise ProfileError("suite_config must be a JSON object.")
    extra = sorted(str(k) for k in raw.keys() if k not in ALLOWED_CONFIG_KEYS)
    if extra:
        raise ProfileError(f"Unexpected suite_config key(s): {', '.join(extra)}")

    mode = raw.get("mode", "multi")
    if not isinstance(mode, str) or mode not in ALLOWED_MODES:
        raise ProfileError(f"Invalid mode {mode!r}; allowed: {sorted(ALLOWED_MODES)}")

    ff60 = raw.get("ff60_engine", "gate2g" if mode == "multi" else "stock_s35")
    if not isinstance(ff60, str) or ff60 not in ALLOWED_FF60_ENGINES:
        raise ProfileError(f"Invalid ff60_engine {ff60!r}")

    bool_fields = (
        "pal", "wake_heal", "pro_bitrate", "hevc25", "hevc30", "si", "si_hevc",
        "legacy_4k", "precap", "af_spot", "tune_grain", "imola_master", "bt_mic",
        "unlock_lang", "force_english",
        *(k for k, _ in WAVE33_44_OPTIN_FLAGS),
    )
    out: dict[str, Any] = {"mode": mode, "ff60_engine": ff60}
    for bf in bool_fields:
        default_v = (bf == "wake_heal")
        val = raw.get(bf, default_v)
        if not isinstance(val, bool):
            raise ProfileError(f"Field {bf!r} must be boolean.")
        out[bf] = val

    raw_dis = raw.get("disabled_modules", [])
    if not isinstance(raw_dis, list) or not all(isinstance(x, str) for x in raw_dis):
        raise ProfileError("Field 'disabled_modules' must be a list of strings.")
    unknown_mods = sorted(m for m in raw_dis if m not in ALLOWED_MODULE_DISABLE_FLAGS)
    if unknown_mods:
        raise ProfileError(f"Unknown disabled_modules entry(s): {', '.join(unknown_mods)}")
    out["disabled_modules"] = sorted(set(raw_dis))

    if out["mode"] in PAL_ONLY_MODES:
        out["pal"] = True
    if out["pro_bitrate"] and out["mode"] not in ("4k", "menus-only"):
        raise ProfileError("pro_bitrate is only valid with mode '4k' or 'menus-only'.")
    if out["hevc25"] and out["hevc30"]:
        raise ProfileError("hevc25 and hevc30 cannot both be enabled.")
    if out["hevc25"] and not out["pal"]:
        raise ProfileError("hevc25 requires pal=True.")
    if out["hevc30"] and out["pal"]:
        raise ProfileError("hevc30 requires pal=False (NTSC).")
    if out["imola_master"] and out["tune_grain"]:
        raise ProfileError("imola_master and tune_grain are mutually exclusive.")
    if out["unlock_lang"] and out["force_english"]:
        raise ProfileError("unlock_lang and force_english are mutually exclusive.")
    if out.get("anamorphic_ibis") and out.get("af_spot"):
        raise ProfileError("anamorphic_ibis cannot be combined with af_spot (shared CP RX cave 0x00C2FF40).")
    if out.get("anamorphic_ibis") and out.get("ff60_engine") == "highfps_scope":
        raise ProfileError("anamorphic_ibis cannot be combined with highfps_scope (shared CP RX cave 0x00C2FF40).")
    return out


def validate_clab_prefs(raw: Mapping[str, Any] | None) -> dict[str, Any]:
    if raw is None:
        return {"auto_restore_on_usb": True, "cooldown_sec": 60}
    if not isinstance(raw, Mapping):
        raise ProfileError("cinema_lab_preferences must be a JSON object.")
    extra = sorted(str(k) for k in raw.keys() if k not in ALLOWED_CLAB_PREF_KEYS)
    if extra:
        raise ProfileError(f"Unexpected cinema_lab_preferences key(s): {', '.join(extra)}")
    out: dict[str, Any] = {}
    for k, v in raw.items():
        if k == "auto_restore_on_usb":
            if not isinstance(v, bool):
                raise ProfileError("auto_restore_on_usb must be boolean.")
            out[k] = v
        elif k == "cooldown_sec":
            if not isinstance(v, int) or isinstance(v, bool) or v < 5 or v > 3600:
                raise ProfileError("cooldown_sec must be integer in 5..3600.")
            out[k] = v
        elif k == "mlut_slot":
            if not isinstance(v, int) or isinstance(v, bool) or v < 0 or v > 16:
                raise ProfileError("mlut_slot must be integer in 0..16.")
            out[k] = v
        else:
            if not isinstance(v, str) or len(v) > 48 or not v.isascii():
                raise ProfileError(f"Preference {k!r} must be short ASCII string.")
            out[k] = v
    out.setdefault("auto_restore_on_usb", True)
    out.setdefault("cooldown_sec", 60)
    return out


def build_apply_argv(suite_config: Mapping[str, Any], action: str = "go") -> list[str]:
    """Construct strict allowlisted argv for tools/apply_a7cii_suite.py (never shell=True)."""
    if action not in ("dry-run", "selftest", "go"):
        raise ProfileError(f"Invalid action {action!r}")
    cfg = validate_suite_config(suite_config)
    argv: list[str] = ["--mode", cfg["mode"]]
    if cfg["pal"]:
        argv.append("--pal")
    if cfg["hevc25"]:
        argv.append("--hevc25")
    if cfg["hevc30"]:
        argv.append("--hevc30")
    if cfg["pro_bitrate"]:
        argv.append("--pro-bitrate")
    if cfg["si"]:
        argv.append("--si")
    if cfg["si_hevc"]:
        argv.append("--si-hevc")
    if cfg["legacy_4k"]:
        argv.append("--legacy-4k")
    if cfg["precap"]:
        argv.append("--precap")

    ff_flag = ALLOWED_FF60_ENGINES[cfg["ff60_engine"]]
    if ff_flag:
        if cfg["mode"] == "multi" or cfg["ff60_engine"] != "stock_s35":
            argv.append(ff_flag)

    if cfg["mode"] != "shutter-only":
        is_og = cfg["mode"] in OPEN_GATE_MODES
        for mod_key in cfg["disabled_modules"]:
            if mod_key in OPEN_GATE_ONLY_MODULES and not is_og:
                continue
            argv.append(ALLOWED_MODULE_DISABLE_FLAGS[mod_key])
        if cfg["imola_master"]:
            argv.append("--imola-master")
        elif cfg["tune_grain"]:
            argv.append("--tune-grain")
        if cfg["bt_mic"]:
            argv.append("--bt-mic")
        for opt_key, opt_flag in WAVE33_44_OPTIN_FLAGS:
            if cfg.get(opt_key):
                argv.append(opt_flag)
        if cfg["af_spot"]:
            argv.append("--af-spot")
        if cfg.get("force_english"):
            argv.append("--force-english")
        elif cfg.get("unlock_lang"):
            argv.append("--unlock-lang")
        if not cfg["wake_heal"]:
            argv.append("--no-wake-heal")

    if action == "selftest":
        argv.append("--selftest")
    elif action == "go":
        argv.append("--go")
    return argv


def build_profile(
    profile_name: str = "default",
    preset: str = "flagship",
    suite_overrides: Mapping[str, Any] | None = None,
    cinema_lab_preferences: Mapping[str, Any] | None = None,
    updated_utc: str | None = None,
) -> dict[str, Any]:
    """Build a canonical, checksummed, 100% volatile RAM-only session profile dict."""
    if not isinstance(profile_name, str) or not PROFILE_NAME_RE.match(profile_name):
        raise ProfileError(f"Invalid profile_name {profile_name!r}")
    if preset != "custom" and preset not in STUDIO_HUB_PRESETS:
        raise ProfileError(f"Unknown preset {preset!r}; allowed: {sorted(STUDIO_HUB_PRESETS)} + ['custom']")

    base_cfg = dict(STUDIO_HUB_PRESETS.get(preset, STUDIO_HUB_PRESETS["flagship"]))
    if suite_overrides:
        base_cfg.update(suite_overrides)
    norm_cfg = validate_suite_config(base_cfg)
    norm_prefs = validate_clab_prefs(cinema_lab_preferences)

    profile: dict[str, Any] = {
        "schema_version": SCHEMA_VERSION,
        "target_model": TARGET_MODEL,
        "target_firmware": TARGET_FIRMWARE,
        "volatile_ram_only": True,
        "nand_writes": 0,
        "nvram_writes": 0,
        "profile_name": profile_name,
        "studio_hub_preset": preset,
        "updated_utc": updated_utc or utc_now_iso(),
        "suite_config": norm_cfg,
        "cinema_lab_preferences": norm_prefs,
        "cli_args_preview": build_apply_argv(norm_cfg, action="go"),
    }
    profile["integrity_sha256"] = compute_profile_integrity(profile)
    return profile


def validate_profile_dict(raw: Mapping[str, Any]) -> dict[str, Any]:
    """Strictly validate a loaded PROFILE.JSON dictionary including SHA-256 integrity."""
    if not isinstance(raw, Mapping):
        raise ProfileError("Profile JSON must be an object.")
    if raw.get("schema_version") != SCHEMA_VERSION:
        raise ProfileError(f"Unsupported schema_version: {raw.get('schema_version')!r}")
    if raw.get("target_model") != TARGET_MODEL or raw.get("target_firmware") != TARGET_FIRMWARE:
        raise ProfileError("Profile target_model/target_firmware does not match ILCE-7CM2 Ver. 2.01.")
    if raw.get("volatile_ram_only") is not True or raw.get("nand_writes") != 0 or raw.get("nvram_writes") != 0:
        raise ProfileError("Profile violates volatile RAM-only (0 NAND / 0 NVRAM) invariant.")

    stored_sha = raw.get("integrity_sha256")
    if not isinstance(stored_sha, str) or len(stored_sha) != 64:
        raise ProfileError("Missing or malformed integrity_sha256.")
    expected_sha = compute_profile_integrity(raw)
    if stored_sha.lower() != expected_sha.lower():
        raise ProfileError("Profile integrity_sha256 mismatch (file corrupted or modified).")

    name = raw.get("profile_name", "")
    if not isinstance(name, str) or not PROFILE_NAME_RE.match(name):
        raise ProfileError(f"Invalid profile_name: {name!r}")
    preset = raw.get("studio_hub_preset", "custom")
    if preset != "custom" and preset not in STUDIO_HUB_PRESETS:
        raise ProfileError(f"Unknown studio_hub_preset: {preset!r}")

    norm_cfg = validate_suite_config(raw.get("suite_config", {}))
    norm_prefs = validate_clab_prefs(raw.get("cinema_lab_preferences"))
    expected_argv = build_apply_argv(norm_cfg, action="go")
    if raw.get("cli_args_preview") != expected_argv:
        raise ProfileError("cli_args_preview does not match validated suite_config.")

    out = dict(raw)
    out["suite_config"] = norm_cfg
    out["cinema_lab_preferences"] = norm_prefs
    return out


# ---------------------------------------------------------------------------
# Safe SD Card & Host Profile Store I/O (Path-Traversal & Symlink Safe)
# ---------------------------------------------------------------------------

_DARWIN_SYSTEM_LINKS = frozenset({"/var", "/tmp", "/etc"})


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


def _reject_unsafe_raw_path(raw: str | Path, label: str = "path") -> Path:
    """Reject UNC/device paths, control chars, traversal segments, and ancestor symlinks BEFORE .resolve()."""
    raw_str = str(raw)
    if not raw_str.strip():
        raise ProfileError(f"Empty {label}.")
    if any(ord(ch) < 0x20 for ch in raw_str):
        raise ProfileError(f"Unsafe {label} (control characters rejected).")
    if raw_str.startswith(("\\\\", "//", "\\/", "/\\")):
        raise ProfileError(f"Unsafe {label} (UNC or device path rejected).")
    p = Path(raw_str)
    if ".." in p.parts:
        raise ProfileError(f"Unsafe {label} (path traversal rejected).")
    # Check raw path and existing ancestors BEFORE .resolve() to defeat symlink/junction escape
    cur = p
    while True:
        skip_sys = sys.platform == "darwin" and str(cur) in _DARWIN_SYSTEM_LINKS
        if not skip_sys and _is_symlink_or_junction(cur):
            raise ProfileError(f"Refusing symlink or junction in {label}: {cur.name or label}")
        parent = cur.parent
        if parent == cur:
            break
        cur = parent
    return p


def resolve_sd_profile_path(sd_root: str | Path) -> Path:
    """Resolve `<sd_root>/PRIVATE/CINEMALAB/PROFILE.JSON`, blocking UNC, traversal & symlink/junction escape."""
    raw_root = _reject_unsafe_raw_path(sd_root, "SD root")
    if not raw_root.is_dir():
        raise ProfileError(f"SD root directory does not exist: {raw_root.name or 'sd_root'}")

    # Check intermediate dirs AND target symlink BEFORE calling .resolve()!
    raw_priv = raw_root / "PRIVATE"
    raw_clab = raw_priv / "CINEMALAB"
    raw_target = raw_root / SD_PROFILE_REL
    for cand in (raw_priv, raw_clab):
        if _is_symlink_or_junction(cand):
            raise ProfileError(f"Refusing symlink directory inside SD root: {cand.name}")
    if _is_symlink_or_junction(raw_target):
        raise ProfileError("Refusing symlink PROFILE.JSON on SD card.")

    root = raw_root.resolve(strict=True)
    target = raw_target.resolve(strict=False)
    if not target.is_relative_to(root):
        raise ProfileError("Resolved SD profile path escapes SD root (symlink blocked).")
    return target


def _atomic_write_json(path: Path, data: Mapping[str, Any]) -> None:
    raw_p = _reject_unsafe_raw_path(path, "profile path")
    raw_p.parent.mkdir(parents=True, exist_ok=True)
    if _is_symlink_or_junction(raw_p.parent) or _is_symlink_or_junction(raw_p):
        raise ProfileError(f"Refusing symlink profile target: {raw_p.name}")
    text = json.dumps(data, indent=2, sort_keys=True, ensure_ascii=True) + "\n"
    fd, tmp_name = tempfile.mkstemp(dir=str(raw_p.parent), prefix=".profile_", suffix=".tmp")
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
            fh.flush()
            try:
                os.fsync(fh.fileno())
            except OSError:
                pass
        if _is_symlink_or_junction(raw_p):
            raise ProfileError(f"Refusing symlink profile target: {raw_p.name}")
        os.replace(tmp_name, raw_p)
    except Exception:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise


def save_profile_file(path: Path, profile: Mapping[str, Any]) -> dict[str, Any]:
    validated = validate_profile_dict(profile)
    _atomic_write_json(path, validated)
    return validated


def load_profile_file(path: Path) -> dict[str, Any]:
    raw_p = _reject_unsafe_raw_path(path, "profile path")
    if not raw_p.is_file():
        raise ProfileError(f"Profile file not found: {raw_p.name}")
    with raw_p.open("rb") as fh:
        raw_bytes = fh.read(65537)
    if len(raw_bytes) > 65536:
        raise ProfileError("Profile JSON exceeds 64 KiB safety limit.")
    try:
        parsed = json.loads(raw_bytes.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise ProfileError(f"Malformed JSON in {raw_p.name}: {exc}") from exc
    return validate_profile_dict(parsed)


def sync_profiles(sd_root: Path, host_store: Path) -> dict[str, Any]:
    """Bidirectional newest-timestamp sync between SD `/PRIVATE/CINEMALAB/PROFILE.JSON` and host store.

    Never overwrites a valid profile with a corrupted file!
    """
    sd_path = resolve_sd_profile_path(sd_root)
    sd_prof = None
    host_prof = None
    sd_err = None
    host_err = None

    if sd_path.is_file():
        try:
            sd_prof = load_profile_file(sd_path)
        except ProfileError as exc:
            sd_err = str(exc)
    if host_store.is_file():
        try:
            host_prof = load_profile_file(host_store)
        except ProfileError as exc:
            host_err = str(exc)

    if sd_prof is None and host_prof is None:
        raise ProfileError(
            f"No valid profile found on SD ({sd_err or 'missing'}) or host ({host_err or 'missing'})."
        )
    if sd_prof is not None and host_prof is None:
        save_profile_file(host_store, sd_prof)
        return {"direction": "sd_to_host", "profile": sd_prof, "sd_path": str(sd_path), "host_path": str(host_store)}
    if host_prof is not None and sd_prof is None:
        save_profile_file(sd_path, host_prof)
        return {"direction": "host_to_sd", "profile": host_prof, "sd_path": str(sd_path), "host_path": str(host_store)}

    assert sd_prof is not None and host_prof is not None
    if sd_prof["integrity_sha256"] == host_prof["integrity_sha256"]:
        return {"direction": "in_sync", "profile": host_prof, "sd_path": str(sd_path), "host_path": str(host_store)}
    if str(sd_prof.get("updated_utc", "")) >= str(host_prof.get("updated_utc", "")):
        save_profile_file(host_store, sd_prof)
        return {"direction": "sd_to_host", "profile": sd_prof, "sd_path": str(sd_path), "host_path": str(host_store)}
    save_profile_file(sd_path, host_prof)
    return {"direction": "host_to_sd", "profile": host_prof, "sd_path": str(sd_path), "host_path": str(host_store)}


# ---------------------------------------------------------------------------
# Cross-Platform Sony USB Detector (054C:0E8A MSC / 054C:096F Stuck Service)
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class UsbCameraDevice:
    vid: int
    pid: int
    mode: str  # "msc_ready" | "service_mode" | "stuck_service" | "other_sony"
    label: str
    device_key: str = ""  # Opaque session key (never raw serial!)

    @property
    def is_a7cii_msc(self) -> bool:
        return self.vid == SONY_VID and self.pid == A7CII_MSC_PID

    @property
    def is_stuck_service(self) -> bool:
        return self.vid == SONY_VID and self.pid == SONY_STUCK_SERVICE_PID


def _classify_sony_pid(pid: int) -> tuple[str, str]:
    if pid == A7CII_MSC_PID:
        return "msc_ready", "Sony ILCE-7CM2 (Mass Storage 054C:0E8A)"
    if pid in SONY_SERVICE_PIDS:
        return "service_mode", f"Sony Service Mode (054C:{pid:04X})"
    if pid == SONY_STUCK_SERVICE_PID:
        return "stuck_service", "Sony Stuck Service Mode (054C:096F — power cycle required)"
    return "other_sony", f"Sony USB Device (054C:{pid:04X})"


def parse_linux_sysfs_usb(sysfs_root: Path = Path("/sys/bus/usb/devices")) -> list[UsbCameraDevice]:
    found: list[UsbCameraDevice] = []
    if not sysfs_root.is_dir():
        return found
    for dev_dir in sorted(sysfs_root.iterdir()):
        vid_p = dev_dir / "idVendor"
        pid_p = dev_dir / "idProduct"
        if not (vid_p.is_file() and pid_p.is_file()):
            continue
        try:
            vid = int(vid_p.read_text(encoding="ascii").strip(), 16)
            pid = int(pid_p.read_text(encoding="ascii").strip(), 16)
        except (OSError, ValueError):
            continue
        if vid != SONY_VID:
            continue
        mode, label = _classify_sony_pid(pid)
        key = hashlib.sha256(f"linux:{dev_dir.name}:{vid:04x}:{pid:04x}".encode("ascii")).hexdigest()[:12]
        found.append(UsbCameraDevice(vid=vid, pid=pid, mode=mode, label=label, device_key=key))
    return found


def parse_windows_pnp_json(raw_json: str) -> list[UsbCameraDevice]:
    found: list[UsbCameraDevice] = []
    if not raw_json.strip():
        return found
    try:
        items = json.loads(raw_json)
    except json.JSONDecodeError:
        return found
    if isinstance(items, dict):
        items = [items]
    if not isinstance(items, list):
        return found
    seen_keys: set[str] = set()
    for it in items:
        if not isinstance(it, Mapping):
            continue
        iid = str(it.get("InstanceId", ""))
        m = re.search(r"VID_([0-9A-Fa-f]{4})&PID_([0-9A-Fa-f]{4})", iid)
        if not m:
            continue
        vid, pid = int(m.group(1), 16), int(m.group(2), 16)
        if vid != SONY_VID:
            continue
        mode, label = _classify_sony_pid(pid)
        # Hash instance ID (redacting any hardware serial!)
        key = hashlib.sha256(f"win:{vid:04x}:{pid:04x}:{len(iid)}".encode("ascii")).hexdigest()[:12]
        if (pid, key) in seen_keys:
            continue
        seen_keys.add((pid, key))
        found.append(UsbCameraDevice(vid=vid, pid=pid, mode=mode, label=label, device_key=key))
    return found


def parse_macos_ioreg_text(text: str) -> list[UsbCameraDevice]:
    found: list[UsbCameraDevice] = []
    vid_cur: int | None = None
    for line in text.splitlines():
        mv = re.search(r'"idVendor"\s*=\s*(\d+)', line)
        if mv:
            vid_cur = int(mv.group(1))
            continue
        mp = re.search(r'"idProduct"\s*=\s*(\d+)', line)
        if mp and vid_cur == SONY_VID:
            pid = int(mp.group(1))
            mode, label = _classify_sony_pid(pid)
            key = hashlib.sha256(f"mac:{vid_cur:04x}:{pid:04x}".encode("ascii")).hexdigest()[:12]
            found.append(UsbCameraDevice(vid=vid_cur, pid=pid, mode=mode, label=label, device_key=key))
            vid_cur = None
    return found


def _detect_windows_setupapi_sony_devices() -> list[UsbCameraDevice]:
    """Zero-subprocess native Win32 SetupAPI USB enumeration for Auto-Restore Watch."""
    import ctypes
    from ctypes import wintypes

    setupapi = ctypes.WinDLL("setupapi", use_last_error=True)
    DIGCF_PRESENT = 0x00000002
    DIGCF_ALLCLASSES = 0x00000004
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
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
    setupapi.SetupDiDestroyDeviceInfoList.restype = wintypes.BOOL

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
                    rows.append({"InstanceId": inst, "Status": "OK"})
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(hdev)
    return parse_windows_pnp_json(json.dumps(rows))


def detect_sony_usb_devices() -> list[UsbCameraDevice]:
    """Read-only cross-platform Sony USB detector (zero serials returned)."""
    if sys.platform.startswith("linux"):
        return parse_linux_sysfs_usb()
    if sys.platform == "darwin":
        try:
            r = subprocess.run(
                ["ioreg", "-p", "IOUSB", "-l", "-w0"],
                capture_output=True, text=True, timeout=3.0, check=False,
            )
            return parse_macos_ioreg_text(r.stdout)
        except OSError:
            return []
    if sys.platform == "win32":
        if os.name == "nt":
            try:
                return _detect_windows_setupapi_sony_devices()
            except Exception:
                pass
        ps_cmd = (
            "Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue "
            "| Where-Object { $_.InstanceId -like '*VID_054C*' } "
            "| Select-Object InstanceId, Status | ConvertTo-Json -Compress"
        )
        try:
            win_kw: dict[str, Any] = {}
            if os.name == "nt":
                cnw = getattr(subprocess, "CREATE_NO_WINDOW", 0)
                if cnw:
                    win_kw["creationflags"] = cnw
                si_cls = getattr(subprocess, "STARTUPINFO", None)
                if si_cls is not None:
                    si = si_cls()
                    si.dwFlags |= getattr(subprocess, "STARTF_USESHOWWINDOW", 0)
                    si.wShowWindow = getattr(subprocess, "SW_HIDE", 0)
                    win_kw["startupinfo"] = si
            r = subprocess.run(
                ["powershell", "-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden", "-Command", ps_cmd],
                capture_output=True, text=True, timeout=4.0, check=False, **win_kw,
            )
            return parse_windows_pnp_json(r.stdout)
        except OSError:
            return []
    return []


# ---------------------------------------------------------------------------
# USB Plug-In Auto-Restore Watch Loop (Per-Session Anti-Loop Debounce/Cooldown)
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class AutoRestoreEvent:
    timestamp_utc: str
    action: str  # "restored" | "dry_run" | "preflight_failed" | "apply_failed" | "skipped" | "disconnected"
    profile_name: str = ""
    reason: str = ""
    exit_code: int | None = None
    cli_args: tuple[str, ...] = ()
    elapsed_sec: float = 0.0

    def to_dict(self) -> dict[str, Any]:
        return {
            "timestamp_utc": self.timestamp_utc,
            "action": self.action,
            "profile_name": self.profile_name,
            "reason": self.reason,
            "exit_code": self.exit_code,
            "cli_args": list(self.cli_args),
            "elapsed_sec": round(self.elapsed_sec, 3),
        }


UsbProbeFn = Callable[[], Sequence[UsbCameraDevice]]
SuiteExecFn = Callable[[list[str]], tuple[int, str]]
ProfileLoaderFn = Callable[[], dict[str, Any]]
BusyCheckFn = Callable[[], bool]


def make_default_suite_executor(suite_script: Path, timeout_sec: float = 120.0) -> SuiteExecFn:
    """Default safe executor invoking tools/apply_a7cii_suite.py strictly with shell=False."""
    def _exec(argv: list[str]) -> tuple[int, str]:
        if not suite_script.is_file():
            return 127, "apply_a7cii_suite.py not found."
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        env["PYTHONUNBUFFERED"] = "1"
        cmd = [sys.executable, "-B", str(suite_script), *argv]
        try:
            win_kw: dict[str, Any] = {}
            if os.name == "nt":
                cnw = getattr(subprocess, "CREATE_NO_WINDOW", 0)
                if cnw:
                    win_kw["creationflags"] = cnw
            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=timeout_sec,
                shell=False,
                env=env,
                **win_kw,
            )
            return proc.returncode, (proc.stdout + "\n" + proc.stderr).strip()
        except subprocess.TimeoutExpired:
            return 124, f"Timed out after {timeout_sec:.0f}s."
        except OSError as exc:
            return 126, f"OS error invoking launcher: {exc}"
    return _exec


class AutoRestoreWatcher:
    """State-machine USB plug-in watcher with strict anti-loop debounce & cooldown lock.

    Guarantees:
      1. NEVER runs `apply_a7cii_suite.py` twice during the same physical USB connection!
      2. Requires `settle_sec` continuous presence of `054C:0E8A` before running.
      3. Runs offline preflight (`--selftest`) BEFORE live USB `--go`; aborts fail-closed on failure.
      4. Requires BOTH physical disconnect (`disconnect_debounce_sec`) AND elapsed `cooldown_sec`
         before arming again for a subsequent battery swap.
      5. Skips cleanly if `054C:096F` stuck service PID is present or another job holds the busy lock.
    """

    def __init__(
        self,
        profile_loader: ProfileLoaderFn,
        suite_executor: SuiteExecFn,
        usb_probe: UsbProbeFn = detect_sony_usb_devices,
        busy_check: BusyCheckFn | None = None,
        clock: Callable[[], float] = time.monotonic,
        settle_sec: float = 1.5,
        disconnect_debounce_sec: float = 2.0,
        cooldown_sec: float = 60.0,
        dry_run: bool = False,
        enabled: bool = True,
        session_acquire: Callable[[], bool] | None = None,
        session_release: Callable[[], None] | None = None,
    ) -> None:
        self._profile_loader = profile_loader
        self._suite_executor = suite_executor
        self._usb_probe = usb_probe
        self._busy_check = busy_check
        self._session_acquire = session_acquire
        self._session_release = session_release
        self._clock = clock
        self.settle_sec = max(0.0, float(settle_sec))
        self.disconnect_debounce_sec = max(0.0, float(disconnect_debounce_sec))
        self.cooldown_sec = max(0.0, float(cooldown_sec))
        self.dry_run = bool(dry_run)
        self.enabled = bool(enabled)

        self._lock = threading.Lock()
        self._state = "disconnected"  # "disconnected" | "settling" | "restoring" | "restored_session" | "dry_run_session" | "failed_session" | "stuck_service_session" | "skipped_session" | "busy_wait"
        self._restoring = False
        self._seen_since: float | None = None
        self._absent_since: float | None = None
        self._last_restore_at: float | None = None
        self._restores_ok = 0
        self._restores_failed = 0
        self._events: list[AutoRestoreEvent] = []

    def _record(self, ev: AutoRestoreEvent) -> AutoRestoreEvent:
        self._events.append(ev)
        if len(self._events) > 64:
            self._events = self._events[-64:]
        return ev

    def status_snapshot(self) -> dict[str, Any]:
        with self._lock:
            now = self._clock()
            cd_rem = 0.0
            if self._last_restore_at is not None:
                cd_rem = max(0.0, self.cooldown_sec - (now - self._last_restore_at))
            return {
                "enabled": self.enabled,
                "state": self._state,
                "dry_run": self.dry_run,
                "cooldown_sec": self.cooldown_sec,
                "cooldown_remaining_sec": round(cd_rem, 2),
                "restores_ok": self._restores_ok,
                "restores_failed": self._restores_failed,
                "volatile_ram_only": True,
                "nand_writes": 0,
                "nvram_writes": 0,
                "recent_events": [e.to_dict() for e in self._events[-10:]],
            }

    def poll_once(self) -> AutoRestoreEvent | None:
        """Advance watcher state machine by one poll tick. Releases self._lock during USB executor calls!"""
        acquired_session = False
        with self._lock:
            if not self.enabled or self._restoring:
                return None
            now = self._clock()
            devices = list(self._usb_probe())
            has_stuck = any(d.is_stuck_service for d in devices)
            has_msc = any(d.is_a7cii_msc for d in devices)

            latched_states = (
                "restored_session",
                "dry_run_session",
                "failed_session",
                "stuck_service_session",
                "skipped_session",
            )
            msc_latched_states = (
                "restored_session",
                "dry_run_session",
                "failed_session",
                "skipped_session",
            )

            if has_stuck and not has_msc:
                self._seen_since = None
                self._absent_since = None
                if self._state != "stuck_service_session":
                    self._state = "stuck_service_session"
                    return self._record(AutoRestoreEvent(
                        timestamp_utc=utc_now_iso(),
                        action="skipped",
                        reason="stuck_service_pid_096f",
                    ))
                return None

            if not has_msc:
                self._seen_since = None
                if self._state == "disconnected":
                    self._absent_since = None
                    return None
                if self._absent_since is None:
                    self._absent_since = now
                    return None
                if (now - self._absent_since) >= self.disconnect_debounce_sec:
                    prev = self._state
                    self._state = "disconnected"
                    self._absent_since = None
                    if prev in latched_states:
                        return self._record(AutoRestoreEvent(
                            timestamp_utc=utc_now_iso(),
                            action="disconnected",
                            reason="usb_unplugged_rearmed",
                        ))
                return None

            # Camera 054C:0E8A is connected!
            self._absent_since = None
            if self._state in msc_latched_states:
                # Hard anti-loop guard: NEVER re-trigger during the same physical USB plug session!
                return None

            if self._seen_since is None:
                self._seen_since = now
                self._state = "settling"
                if self.settle_sec > 0.0:
                    return None

            if (now - self._seen_since) < self.settle_sec:
                return None

            # Respect active Studio Hub / Bridge job mutual exclusion
            if self._busy_check is not None and self._busy_check():
                self._state = "busy_wait"
                return self._record(AutoRestoreEvent(
                    timestamp_utc=utc_now_iso(),
                    action="skipped",
                    reason="host_job_busy",
                ))

            # Respect cooldown window across rapid unplug/replug cycles
            if self._last_restore_at is not None and (now - self._last_restore_at) < self.cooldown_sec:
                self._state = "skipped_session"
                return self._record(AutoRestoreEvent(
                    timestamp_utc=utc_now_iso(),
                    action="skipped",
                    reason="cooldown_active",
                ))

            if self._session_acquire is not None:
                if not self._session_acquire():
                    self._state = "busy_wait"
                    return self._record(AutoRestoreEvent(
                        timestamp_utc=utc_now_iso(),
                        action="skipped",
                        reason="host_job_busy",
                    ))
                acquired_session = True

            self._restoring = True
            self._state = "restoring"
            dry_run = self.dry_run

        # Release self._lock during profile load & up to 120s USB executor runs so status_snapshot() never stalls!
        ev: AutoRestoreEvent
        next_state = "failed_session"
        restore_ok = False
        restore_failed = False
        update_last_at = True
        try:
            try:
                profile = validate_profile_dict(self._profile_loader())
            except Exception as exc:
                restore_failed = True
                next_state = "failed_session"
                ev = AutoRestoreEvent(
                    timestamp_utc=utc_now_iso(),
                    action="preflight_failed",
                    reason=f"invalid_profile: {exc}",
                )
            else:
                pname = str(profile.get("profile_name", "default"))
                if not profile.get("cinema_lab_preferences", {}).get("auto_restore_on_usb", True):
                    update_last_at = False
                    next_state = "skipped_session"
                    ev = AutoRestoreEvent(
                        timestamp_utc=utc_now_iso(),
                        action="skipped",
                        profile_name=pname,
                        reason="profile_auto_restore_disabled",
                    )
                else:
                    t0 = self._clock()
                    preflight_argv = build_apply_argv(profile["suite_config"], action="selftest")
                    pf_rc, _pf_out = self._suite_executor(preflight_argv)
                    if pf_rc != 0:
                        restore_failed = True
                        next_state = "failed_session"
                        ev = AutoRestoreEvent(
                            timestamp_utc=utc_now_iso(),
                            action="preflight_failed",
                            profile_name=pname,
                            reason="offline_selftest_failed",
                            exit_code=pf_rc,
                            cli_args=tuple(preflight_argv),
                            elapsed_sec=max(0.0, self._clock() - t0),
                        )
                    else:
                        apply_action = "dry-run" if dry_run else "go"
                        apply_argv = build_apply_argv(profile["suite_config"], action=apply_action)
                        ap_rc, _ap_out = self._suite_executor(apply_argv)
                        elapsed = max(0.0, self._clock() - t0)
                        if ap_rc == 0:
                            if dry_run:
                                next_state = "dry_run_session"
                                ev = AutoRestoreEvent(
                                    timestamp_utc=utc_now_iso(),
                                    action="dry_run",
                                    profile_name=pname,
                                    reason="dry_run_ok",
                                    exit_code=0,
                                    cli_args=tuple(apply_argv),
                                    elapsed_sec=elapsed,
                                )
                            else:
                                restore_ok = True
                                next_state = "restored_session"
                                ev = AutoRestoreEvent(
                                    timestamp_utc=utc_now_iso(),
                                    action="restored",
                                    profile_name=pname,
                                    reason="ram_session_restored",
                                    exit_code=0,
                                    cli_args=tuple(apply_argv),
                                    elapsed_sec=elapsed,
                                )
                        else:
                            restore_failed = True
                            next_state = "failed_session"
                            ev = AutoRestoreEvent(
                                timestamp_utc=utc_now_iso(),
                                action="apply_failed",
                                profile_name=pname,
                                reason="launcher_nonzero_exit",
                                exit_code=ap_rc,
                                cli_args=tuple(apply_argv),
                                elapsed_sec=elapsed,
                            )
        except Exception:
            restore_failed = True
            next_state = "failed_session"
            raise
        finally:
            if acquired_session and self._session_release is not None:
                try:
                    self._session_release()
                except Exception:
                    pass
            with self._lock:
                self._restoring = False
                self._state = next_state
                if update_last_at:
                    self._last_restore_at = self._clock()
                if restore_ok:
                    self._restores_ok += 1
                elif restore_failed:
                    self._restores_failed += 1

        with self._lock:
            return self._record(ev)


def default_host_profile_path() -> Path:
    return Path.home() / ".a7cii-cinema-lab" / "profile.json"


def _default_suite_script() -> Path:
    here = Path(__file__).resolve().parent
    for cand in (here / "apply_a7cii_suite.py", here.parent / "tools" / "apply_a7cii_suite.py"):
        if cand.is_file():
            return cand
    return here / "apply_a7cii_suite.py"


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="100% Volatile SD Session Profile Sync & USB Auto-Restore Helper (ILCE-7CM2 Ver. 2.01)"
    )
    ap.add_argument("--save", action="store_true", help="Save a validated profile to host store and/or SD card")
    ap.add_argument("--load", action="store_true", help="Load, verify SHA-256, and print profile JSON")
    ap.add_argument("--sync", action="store_true", help="Bidirectionally sync SD PROFILE.JSON and host store")
    ap.add_argument("--watch-auto-restore", action="store_true", help="Watch for 054C:0E8A USB plug-in and auto-restore")
    ap.add_argument("--list-presets", action="store_true", help="Print built-in Studio Hub presets")
    ap.add_argument("--preset", default="flagship", choices=sorted(STUDIO_HUB_PRESETS) + ["custom"])
    ap.add_argument("--name", default="default", help="Profile name (ASCII)")
    ap.add_argument("--pal", action="store_true", help="Save profile with PAL 25p/50p enabled")
    ap.add_argument("--imola-master", action="store_true", help="Enable opt-in Imola2 Cinema Master")
    ap.add_argument("--bt-mic", action="store_true", help="Enable opt-in Camera-Side BT Wireless Mic")
    ap.add_argument("--no-wake-heal", action="store_true", help="Disable Suspend-to-RAM CP Wake-Heal")
    ap.add_argument("--sd-root", type=Path, default=None, help="Mounted camera SD card root directory")
    ap.add_argument("--host-store", type=Path, default=default_host_profile_path(), help="Host profile JSON path")
    ap.add_argument("--suite-script", type=Path, default=_default_suite_script(), help="Path to apply_a7cii_suite.py")
    ap.add_argument("--poll-interval", type=float, default=1.0, help="USB poll interval seconds")
    ap.add_argument("--cooldown", type=float, default=60.0, help="Anti-loop cooldown seconds after restore")
    ap.add_argument("--dry-run", action="store_true", help="Run preflight + dry-run instead of live --go")
    ap.add_argument("--max-cycles", type=int, default=0, help="Stop watch loop after N polls (0 = infinite)")
    args = ap.parse_args(argv)

    if args.list_presets:
        print(json.dumps(STUDIO_HUB_PRESETS, indent=2, sort_keys=True))
        return 0

    if args.save:
        overrides: dict[str, Any] = {}
        if args.pal:
            overrides["pal"] = True
            if args.preset == "flagship":
                overrides["ff60_engine"] = "gate1"
        if args.imola_master:
            overrides["imola_master"] = True
        if args.bt_mic:
            overrides["bt_mic"] = True
        if args.no_wake_heal:
            overrides["wake_heal"] = False
        prof = build_profile(
            profile_name=args.name,
            preset=args.preset,
            suite_overrides=overrides,
            cinema_lab_preferences={"auto_restore_on_usb": True, "cooldown_sec": int(max(5, min(3600, args.cooldown)))},
        )
        save_profile_file(args.host_store, prof)
        targets = [str(args.host_store)]
        if args.sd_root is not None:
            sd_p = resolve_sd_profile_path(args.sd_root)
            save_profile_file(sd_p, prof)
            targets.append(str(sd_p))
        print(json.dumps({"saved": targets, "integrity_sha256": prof["integrity_sha256"], "cli_args": prof["cli_args_preview"]}, indent=2))
        return 0

    if args.sync:
        if args.sd_root is None:
            ap.error("--sync requires --sd-root")
        res = sync_profiles(args.sd_root, args.host_store)
        print(json.dumps(res, indent=2))
        return 0

    if args.load:
        src = resolve_sd_profile_path(args.sd_root) if args.sd_root is not None else args.host_store
        prof = load_profile_file(src)
        print(json.dumps(prof, indent=2))
        return 0

    if args.watch_auto_restore:
        def _load_best() -> dict[str, Any]:
            if args.sd_root is not None:
                try:
                    return sync_profiles(args.sd_root, args.host_store)["profile"]
                except ProfileError:
                    pass
            return load_profile_file(args.host_store)

        watcher = AutoRestoreWatcher(
            profile_loader=_load_best,
            suite_executor=make_default_suite_executor(args.suite_script),
            cooldown_sec=args.cooldown,
            dry_run=args.dry_run,
        )
        cycles = 0
        try:
            while True:
                ev = watcher.poll_once()
                if ev is not None:
                    print(json.dumps(ev.to_dict()), flush=True)
                cycles += 1
                if args.max_cycles > 0 and cycles >= args.max_cycles:
                    break
                time.sleep(max(0.05, args.poll_interval))
        except KeyboardInterrupt:
            pass
        return 0

    ap.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
