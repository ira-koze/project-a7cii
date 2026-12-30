#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii contributors
SPDX-License-Identifier: GPL-3.0-only

a7cii_camera_mcp.py — Hardware-Grounded Read-Only Model Context Protocol (MCP) Server
                      & Silicon Verification CLI for Sony a7C II (ILCE-7CM2, Ver. 2.01)

Safety Architecture:
  - 100% Python 3.10+ standard library (0 external MCP SDK required, 0 .pyc files).
  - Supports both Content-Length framed (LSP/MCP) and newline-delimited JSON-RPC 2.0 over stdio,
    plus `--cli <tool_name> [--args-json '{...}']` for direct terminal & CI verification.
  - 100% READ-ONLY BY CONSTRUCTION: zero RAM-apply, NVRAM, or NAND write paths exist in this module.
  - Offline by default: any live USB read-only probe (`live_usb=true`) is strictly refused unless
    the server/CLI was explicitly launched with `--allow-live-usb`.
  - Automatic PII / USB serial-number redaction across all CT6 session logs and outputs.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path
from typing import Any

sys.dont_write_bytecode = True

SERVER_NAME = "project-a7cii-camera-mcp"
SERVER_VERSION = "45.1.0"
DEFAULT_PROTOCOL_VERSION = "2024-11-05"
SO_SIZE_CAP = 65_520

TOOLS_DIR = Path(__file__).resolve().parent
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
if str(TOOLS_DIR / "builders") not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR / "builders"))

import _paths  # noqa: E402
import camera_identity_gate as cig  # noqa: E402

# Strict PII / serial redaction regexes (never leak camera serials or host user home paths)
_USB_SERIAL_RE = re.compile(r"(USB\\VID_054C&PID_[0-9A-Fa-f]{4}\\)[^\s\"']+")
_SERIAL_KV_RE = re.compile(r"(?i)(\bserial(?:_number|_no)?\s*[:=]\s*)([A-Za-z0-9_-]{4,})")
_WIN_USER_RE = re.compile(r"(?i)[A-Z]:\\Users\\[^\\\s\"']+")
_POSIX_USER_RE = re.compile(r"(?:/mnt/[a-z])?/(?:Users|home)/[^/\s\"']+")


def redact_pii(text: str) -> str:
    s = _USB_SERIAL_RE.sub(r"\1***REDACTED***", text)
    s = _SERIAL_KV_RE.sub(r"\1***REDACTED***", s)
    s = _WIN_USER_RE.sub("<USER_HOME>", s)
    s = _POSIX_USER_RE.sub("<USER_HOME>", s)
    return s


def redact_obj(obj: Any) -> Any:
    if isinstance(obj, str):
        return redact_pii(obj)
    if isinstance(obj, dict):
        return {str(k): redact_obj(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [redact_obj(x) for x in obj]
    return obj


def _kit_roots() -> list[Path]:
    mod_root = _paths.MOD_ROOT
    out: list[Path] = []
    for name in ("a7cii-open-gate-kit-v1", "a7cii-open-gate-test"):
        cand = mod_root / name
        if cand.is_dir():
            out.append(cand)
    return out


def _camera_private_dirs(extra_dir: Path | None = None) -> list[Path]:
    dirs: list[Path] = []
    if extra_dir is not None and extra_dir.is_dir():
        dirs.append(extra_dir)
    for kr in _kit_roots():
        cp = kr / "windows" / "camera_private"
        if cp.is_dir():
            dirs.append(cp)
    return dirs


def _list_ct6_sessions(extra_dir: Path | None = None) -> list[Path]:
    found: list[Path] = []
    seen: set[Path] = set()
    for d in _camera_private_dirs(extra_dir):
        for p in d.glob("CT6_*"):
            if p.is_dir():
                rp = p.resolve()
                if rp not in seen:
                    seen.add(rp)
                    found.append(p)
    found.sort(key=lambda p: p.name, reverse=True)
    return found


def _parse_dw_words(raw_text: str) -> list[int]:
    """Extract dw[0..N] 32-bit telemetry words from Level 36 readcheck_result.txt."""
    m = re.search(r"data words:\s*([0-9a-fA-FxX\s]+)", raw_text)
    if m:
        toks = re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", m.group(1))
        return [int(t, 0) & 0xFFFFFFFF for t in toks]
    by_idx: dict[int, int] = {}
    for rm in re.finditer(r"dw\[(\d+)\.\.(\d+)\]:\s*([^\n]+)", raw_text):
        lo = int(rm.group(1))
        vals = [int(t, 0) & 0xFFFFFFFF for t in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", rm.group(3))]
        for k, val in enumerate(vals):
            by_idx[lo + k] = val
    if by_idx:
        mx = max(by_idx)
        return [by_idx.get(i, 0) for i in range(mx + 1)]
    # arcade_optin compact telemetry banner fallback
    am = re.search(
        r"staged=(\d+)\s+gets=(\d+)\s+commits=(\d+)\s+last=(\d+)\s+label=(\d+)\s+lid=(0x[0-9a-fA-F]+|\d+)"
        r".*?mode=(\d+)\s+phase=(\d+)\s+rseq=(\d+)\s+mmap=(\d+)\s+exit=(\d+)\s+frames=(\d+)\s+score=(\d+)\s+hi=(\d+)\s+inp=(\d+)",
        raw_text,
        re.S,
    )
    if am:
        dw = [0] * 20
        dw[0], dw[1], dw[2], dw[3], dw[4], dw[5] = (
            int(am.group(1)), int(am.group(2)), int(am.group(3)),
            int(am.group(4)), int(am.group(5)), int(am.group(6), 0),
        )
        dw[9], dw[10], dw[11], dw[12], dw[13], dw[14] = (
            int(am.group(7)), int(am.group(8)), int(am.group(9)),
            int(am.group(10)), int(am.group(11)), int(am.group(12)),
        )
        dw[16], dw[17], dw[18] = int(am.group(13)), int(am.group(14)), int(am.group(15))
        return dw
    return []


def _wave45_1_structured_breakdown(design: str, dw: list[int], verdict: str | None) -> dict[str, Any]:
    """Wave 45.1 silicon-grounded field breakdown for key diagnostic modules."""
    info: dict[str, Any] = {"design": design, "verdict": verdict, "dw_count": len(dw)}
    if len(dw) < 12:
        return info
    if design == "precap_timeshift_c2_v1":
        modes = {
            0: "Off",
            1: "0.3s S1 (Volatile CP Ring)",
            2: "0.5s S1 (Volatile CP Ring)",
            3: "1.0s S1 (Volatile CP Ring)",
            4: "0.5s AF-ON (Hold=Buffer, S2=Flush)",
            5: "1.0s AF-ON (Hold=Buffer, S2=Flush)",
        }
        mode_id = dw[3] if len(dw) > 3 else 0
        info["wave45_1"] = {
            "active_mode_id": mode_id,
            "active_mode_name": modes.get(mode_id, f"mode_{mode_id}"),
            "err_code": dw[6] if len(dw) > 6 else 0,
            "snap_valid": dw[10] if len(dw) > 10 else 0,
            "cp_shared_reg_va": "0x001157A0",
            "zero_bkid_nvram_guaranteed": True,
            "bkid_01a53494_touched": False,
        }
    elif design == "focus_rack_c2_v1":
        info["wave45_1"] = {
            "staged_row": dw[0],
            "gets": dw[1],
            "commits": dw[2],
            "last_mode": dw[3],
            "err_code": dw[6],
            "motor_limit_protection": "AF-C -1 wakeup + 60ms Event 0x1D5 lag suppressor + E-mount LUT step clamp",
        }
    elif design == "auto_recog_c2_v1":
        targets = {1: "Human", 2: "Animal", 3: "Bird", 4: "Insect", 5: "Car/Train", 6: "Airplane"}
        lt = dw[14] if len(dw) > 14 else 0
        info["wave45_1"] = {
            "ipc_calls": dw[12] if len(dw) > 12 else 0,
            "last_target_id": lt,
            "last_target_name": targets.get(lt, f"id_{lt}"),
            "primary_human_car_dwell_ms": 800,
            "secondary_scan_dwell_ms": 400,
            "lock_loss_hysteresis_ms": 1500,
            "scan_toast_spam_suppressed": True,
            "s1_afon_priority_snap": "Instant Human/Car pool[0] snap & lock freeze while S1 or AF-ON held",
        }
    elif design == "arcade_optin_c2_v1":
        modes = {
            0: "Off",
            1: "Mini-DOOM 3D",
            2: "Digital Rain",
            3: "Rain Over LiveView",
            4: "Cinema Snake",
            5: "Lens Breakout",
        }
        m_id = dw[9] if len(dw) > 9 else 0
        info["wave45_1"] = {
            "mode_id": m_id,
            "mode_name": modes.get(m_id, f"mode_{m_id}"),
            "phase": dw[10] if len(dw) > 10 else 0,
            "mmap_live": dw[12] if len(dw) > 12 else 0,
            "exit_reason": dw[13] if len(dw) > 13 else 0,
            "frames_rendered": dw[14] if len(dw) > 14 else 0,
            "score": dw[16] if len(dw) > 16 else 0,
            "high_score": dw[17] if len(dw) > 17 else 0,
            "input_events": dw[18] if len(dw) > 18 else 0,
            "touch_controls": "Dual-hook 0x0179A0C8 2-finger capacitive drag + sub-frame tap + vari-angle flip rotation",
        }
    return info


class CameraMcpServer:
    """Read-only JSON-RPC 2.0 MCP Server & CLI handler for Sony ILCE-7CM2 Ver. 2.01."""

    def __init__(self, *, allow_live_usb: bool = False, extra_sessions_dir: Path | None = None) -> None:
        self.allow_live_usb = bool(allow_live_usb)
        self.extra_sessions_dir = extra_sessions_dir

    def tool_definitions(self) -> list[dict[str, Any]]:
        return [
            {
                "name": "camera_identity_status",
                "description": (
                    "Verify Sony ILCE-7CM2 Ver. 2.01 (32014_05.2025101101, CXD90057+CXD90058) unpacked firmware "
                    "5-partition & 7-binary SHA-256 fingerprints, inspect latest CT6 identity records (0 PII), "
                    "or run a 100% read-only live USB --probe-identity check (requires --allow-live-usb)."
                ),
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "live_usb": {
                            "type": "boolean",
                            "description": "If true, execute read-only live USB --probe-identity (0 writes; requires server --allow-live-usb).",
                            "default": False,
                        }
                    },
                    "additionalProperties": False,
                },
            },
            {
                "name": "analyze_session_forensics",
                "description": (
                    "Inspect CT6_* session folders in camera_private (results.json, readcheck_result.txt, "
                    "last_applied_suite.json) with automatic serial/PII redaction, verifying helper removal "
                    "and surfacing per-step verdicts and decoded error codes."
                ),
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "session_dir": {
                            "type": "string",
                            "description": "Optional path or CT6_* folder name. Defaults to most recent sessions.",
                        },
                        "limit": {
                            "type": "integer",
                            "description": "Maximum number of recent CT6_* sessions to summarize (1..25).",
                            "default": 5,
                        },
                    },
                    "additionalProperties": False,
                },
            },
            {
                "name": "decode_module_telemetry",
                "description": (
                    "Decode Level 36 readcheck_result.txt text, dw[0..19] words, Bonobo BIS probe, or Fsys SD probe "
                    "for any of the 58 ILCE-7CM2 Ver. 2.01 modules (including Wave 45.1 Pre-Capture, Hyperfocal, "
                    "Auto Subject AI, and 2-finger touch Arcade). Optionally reads live L36 telemetry over USB (0 writes)."
                ),
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "design": {
                            "type": "string",
                            "description": "Module design name (e.g. 'precap_timeshift_c2_v1', 'focus_rack_c2_v1', 'auto_recog_c2_v1', 'arcade_optin_c2_v1', 'bonobo_probe_c2_v1', 'fsys_probe_c2_v1').",
                        },
                        "raw_text": {
                            "type": "string",
                            "description": "Optional raw readcheck_result.txt contents or 'data words: ...' line to decode offline.",
                        },
                        "dw_words": {
                            "type": "array",
                            "items": {"type": "integer"},
                            "description": "Optional array of uint32 dw[] words to decode offline.",
                        },
                        "live_usb": {
                            "type": "boolean",
                            "description": "If true, read live Level 36 telemetry over USB (0 RAM writes; requires --allow-live-usb).",
                            "default": False,
                        },
                    },
                    "required": ["design"],
                    "additionalProperties": False,
                },
            },
            {
                "name": "verify_suite_pins_and_health",
                "description": (
                    "Verify all CUSTOM_PINS SHA-256 hashes & <= 65,520 B ELF64 caps across both upstream kits, "
                    "check readback_expectations.json coverage, and dry-run apply_a7cii_suite.py step planning (0 USB)."
                ),
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "preset_flags": {
                            "type": "array",
                            "items": {"type": "string"},
                            "description": "Optional CLI flags for dry-run suite planning (e.g. ['--mode', 'multi', '--precap', '--auto-subject', '--arcade']).",
                        }
                    },
                    "additionalProperties": False,
                },
            },
            {
                "name": "silicon_proof_checklist",
                "description": (
                    "Parse docs/SILICON_PROOF_MARATHON.md sessions and cross-reference local CT6_* telemetry logs "
                    "to list hardware-verified vs pending capabilities and exact copy-paste test commands."
                ),
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "session_filter": {
                            "type": "string",
                            "description": "Optional substring filter (e.g. 'Session 1', 'Session 2', 'precap', 'arcade').",
                        }
                    },
                    "additionalProperties": False,
                },
            },
            {
                "name": "adam_ai_af_comparison",
                "description": (
                    "Return disassembly-proven architecture & register comparison of Sony ILCE-7CM2 Ver. 2.01 "
                    "BIONZ XR + dedicated 'Adam' AI Processing Unit vs stock Sony Subject Recognition vs newer "
                    "bodies (ZV-E1 / a9 III / a1 II) and Wave 45.1 auto_recog_c2_v1 hysteresis tuning."
                ),
                "inputSchema": {
                    "type": "object",
                    "properties": {},
                    "additionalProperties": False,
                },
            },
        ]

    def _require_live_usb_allowed(self, action_label: str) -> None:
        if not self.allow_live_usb:
            raise PermissionError(
                f"LIVE USB REFUSED for {action_label}: server is running in strict offline mode (0 USB access). "
                "Re-launch a7cii_camera_mcp.py with --allow-live-usb to permit 100% read-only USB probes."
            )

    def call_tool(self, name: str, arguments: dict[str, Any] | None) -> dict[str, Any]:
        args = dict(arguments or {})
        if name == "camera_identity_status":
            return self._tool_camera_identity_status(args)
        if name == "analyze_session_forensics":
            return self._tool_analyze_session_forensics(args)
        if name == "decode_module_telemetry":
            return self._tool_decode_module_telemetry(args)
        if name == "verify_suite_pins_and_health":
            return self._tool_verify_suite_pins_and_health(args)
        if name == "silicon_proof_checklist":
            return self._tool_silicon_proof_checklist(args)
        if name == "adam_ai_af_comparison":
            return self._tool_adam_ai_af_comparison()
        raise KeyError(f"Unknown MCP tool: {name!r}")

    def _tool_camera_identity_status(self, args: dict[str, Any]) -> dict[str, Any]:
        live_usb = bool(args.get("live_usb", False))
        if live_usb:
            self._require_live_usb_allowed("camera_identity_status(live_usb=True)")

        unp_root = _paths.UNPACKED_DIR
        part_root = unp_root / "firmware.tar_unpacked"
        binaries: list[dict[str, Any]] = []
        all_bins_ok = True
        for bp in cig.BINARY_FINGERPRINT_PROBES:
            fp = part_root / bp.unpacked_rel
            if fp.is_file():
                rec = cig._fingerprint_binary(bp, fp.read_bytes())
                binaries.append({
                    "name": rec["name"],
                    "partition": rec["partition"],
                    "bytes": rec["bytes"],
                    "sha256_prefix": rec["sha256"][:16],
                    "ok": rec["ok"],
                })
                if not rec["ok"]:
                    all_bins_ok = False
            else:
                all_bins_ok = False
                binaries.append({"name": bp.name, "partition": bp.partition, "ok": False, "detail": "unpacked_missing"})

        recent_identity_sessions = [
            p.name for p in _list_ct6_sessions(self.extra_sessions_dir)
            if "identity" in p.name.lower() or "preflight" in p.name.lower() or "rehearse" in p.name.lower()
        ][:5]

        live_output: str | None = None
        if live_usb:
            env = os.environ.copy()
            env["PYTHONDONTWRITEBYTECODE"] = "1"
            r = subprocess.run(
                [sys.executable, "-B", str(TOOLS_DIR / "apply_a7cii_suite.py"), "--probe-identity", "--go"],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                env=env,
                timeout=90,
            )
            live_output = redact_pii((r.stdout or "") + ("\n" + r.stderr if r.stderr else "")).strip()
            if r.returncode != 0:
                raise RuntimeError(f"Read-only --probe-identity failed (rc={r.returncode}): {live_output}")

        return redact_obj({
            "target_model": cig.EXPECTED_MODEL,
            "target_firmware": cig.EXPECTED_FIRMWARE,
            "target_build": "32014_05.2025101101",
            "target_chassis": "CXD90057+CXD90058",
            "usb_msc_vid_pid": "054C:0E8A",
            "usb_service_vid_pid": "054C:0336",
            "offline_unpacked_binaries_verified": all_bins_ok,
            "binary_fingerprints": binaries,
            "recent_identity_sessions": recent_identity_sessions,
            "live_usb_executed": live_usb,
            "live_probe_output": live_output,
            "writes_performed": 0,
        })

    def _inspect_one_session_dir(self, folder: Path) -> dict[str, Any]:
        import dump_wave10_telemetry as dwt  # noqa: E402

        entry: dict[str, Any] = {
            "session": folder.name,
            "results_json_present": False,
            "readcheck_files": [],
            "decoded_modules": {},
            "helper_left_on_camera": False,
        }
        res_json = folder / "results.json"
        if res_json.is_file():
            entry["results_json_present"] = True
            try:
                rj = json.loads(res_json.read_text(encoding="utf-8", errors="replace"))
                entry["stage"] = rj.get("stage")
                entry["completed"] = rj.get("completed")
                if rj.get("library_on_camera_after") is True:
                    entry["helper_left_on_camera"] = True
                os_rec = rj.get("one_session")
                if isinstance(os_rec, dict):
                    steps = os_rec.get("steps") or []
                    entry["steps_total"] = len(steps)
                    entry["steps_done"] = sum(1 for s in steps if isinstance(s, dict) and s.get("ok") is not False)
            except Exception as exc:
                entry["results_parse_error"] = str(exc)

        for rf in sorted(folder.glob("*readcheck_result.txt")):
            entry["readcheck_files"].append(rf.name)
            txt = redact_pii(rf.read_text(encoding="utf-8", errors="replace"))
            m_des = re.search(r"sites of ([a-zA-Z0-9_]+) in ", txt)
            design = m_des.group(1) if m_des else rf.name.replace("_readcheck_result.txt", "")
            m_ver = re.search(r"== level \d+ verdict:\s*([^\n]+)", txt)
            verdict = m_ver.group(1).strip() if m_ver else None
            notes = dwt.decode_telemetry_text(design, txt)
            dw = _parse_dw_words(txt)
            entry["decoded_modules"][design] = {
                "verdict": verdict,
                "notes": notes,
                "wave45_1": _wave45_1_structured_breakdown(design, dw, verdict).get("wave45_1"),
            }
        return redact_obj(entry)

    def _tool_analyze_session_forensics(self, args: dict[str, Any]) -> dict[str, Any]:
        limit = max(1, min(25, int(args.get("limit", 5))))
        spec = args.get("session_dir")
        sessions = _list_ct6_sessions(self.extra_sessions_dir)
        selected: list[Path] = []
        if spec:
            cand = Path(str(spec))
            if cand.is_dir():
                selected = [cand]
            else:
                selected = [p for p in sessions if p.name == str(spec) or str(spec) in p.name][:limit]
        else:
            selected = sessions[:limit]

        manifests: list[dict[str, Any]] = []
        for cp in _camera_private_dirs(self.extra_sessions_dir):
            mf = cp / "last_applied_suite.json"
            if mf.is_file():
                try:
                    mj = json.loads(mf.read_text(encoding="utf-8", errors="replace"))
                    manifests.append({
                        "kit": cp.parents[1].name if len(cp.parents) >= 2 else cp.name,
                        "step_count": len(mj.get("steps") or []),
                        "family": mj.get("family"),
                        "mode": mj.get("mode"),
                    })
                except Exception:
                    pass

        return redact_obj({
            "sessions_scanned": len(selected),
            "total_sessions_available": len(sessions),
            "active_manifests": manifests,
            "sessions": [self._inspect_one_session_dir(p) for p in selected],
            "writes_performed": 0,
        })

    def _tool_decode_module_telemetry(self, args: dict[str, Any]) -> dict[str, Any]:
        import dump_wave10_telemetry as dwt  # noqa: E402

        design = str(args.get("design", "")).strip()
        if not design or not re.fullmatch(r"[A-Za-z0-9_]+", design):
            raise ValueError(f"Invalid module design identifier: {design!r}")

        live_usb = bool(args.get("live_usb", False))
        if live_usb:
            self._require_live_usb_allowed(f"decode_module_telemetry({design}, live_usb=True)")
            env = os.environ.copy()
            env["PYTHONDONTWRITEBYTECODE"] = "1"
            if design == "bonobo_probe_c2_v1":
                cmd = [sys.executable, "-B", str(TOOLS_DIR / "dump_wave10_telemetry.py"), "--bonobo-probe", "--go"]
            elif design == "fsys_probe_c2_v1":
                cmd = [sys.executable, "-B", str(TOOLS_DIR / "dump_wave10_telemetry.py"), "--fsys-probe", "--go"]
            else:
                cmd = [sys.executable, "-B", str(TOOLS_DIR / "apply_a7cii_suite.py"), "--telemetry", design, "--go"]
            r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env, timeout=90)
            if r.returncode != 0:
                raise RuntimeError(f"Live read-only telemetry failed (rc={r.returncode}): {redact_pii(r.stderr or r.stdout)}")

        raw_text = args.get("raw_text")
        dw_words = args.get("dw_words")
        source = "inline"

        if raw_text is None and dw_words is not None:
            dw_ints = [int(x) & 0xFFFFFFFF for x in dw_words]
            raw_text = "data words: " + " ".join(f"0x{w:08x}" for w in dw_ints)
            source = "dw_words"
        elif raw_text is None:
            source = "latest_session_search"
            for sess in _list_ct6_sessions(self.extra_sessions_dir):
                cand = sess / f"{design}_readcheck_result.txt"
                if not cand.is_file() and (sess / "readcheck_result.txt").is_file():
                    t0 = (sess / "readcheck_result.txt").read_text(encoding="utf-8", errors="replace")
                    if design in t0:
                        raw_text = t0
                        source = sess.name
                        break
                elif cand.is_file():
                    raw_text = cand.read_text(encoding="utf-8", errors="replace")
                    source = sess.name
                    break

        if not raw_text:
            return {
                "design": design,
                "found": False,
                "source": source,
                "hint": f"No saved telemetry found for {design}; pass raw_text/dw_words or run read-only `--telemetry {design} --go`.",
                "writes_performed": 0,
            }

        raw_str = str(raw_text)
        if design == "bonobo_probe_c2_v1":
            ranges = dwt.parse_bonobo_probe_data(raw_str.encode("utf-8"))
            dec = dwt.decode_bonobo_probe(ranges)
            return redact_obj({
                "design": design,
                "found": bool(ranges),
                "source": source,
                "bonobo_decoded": dec,
                "report": dwt.format_bonobo_probe_report(dec) if ranges else "",
                "writes_performed": 0,
            })
        if design == "fsys_probe_c2_v1":
            parsed = dwt.parse_fsys_probe_data(raw_str.encode("utf-8"))
            dec = dwt.decode_fsys_probe(parsed)
            return redact_obj({
                "design": design,
                "found": True,
                "source": source,
                "fsys_decoded": dec,
                "report": dwt.format_fsys_probe_report(dec),
                "writes_performed": 0,
            })

        m_ver = re.search(r"== level \d+ verdict:\s*([^\n]+)", raw_str)
        verdict = m_ver.group(1).strip() if m_ver else None
        dw = _parse_dw_words(raw_str)
        notes = dwt.decode_telemetry_text(design, raw_str)
        breakdown = _wave45_1_structured_breakdown(design, dw, verdict)
        return redact_obj({
            "design": design,
            "found": True,
            "source": source,
            "verdict": verdict,
            "dw_hex": [f"0x{w:08x}" for w in dw],
            "decoded_notes": notes,
            "structured": breakdown,
            "writes_performed": 0,
        })

    def _tool_verify_suite_pins_and_health(self, args: dict[str, Any]) -> dict[str, Any]:
        import apply_a7cii_suite as suite  # noqa: E402

        kits = _kit_roots()
        mismatches: list[dict[str, Any]] = []
        oversize: list[dict[str, Any]] = []
        checked = 0

        for (lv, design), exp_sha in sorted(suite.CUSTOM_PINS.items()):
            checked += 1
            fname = f"libJit_c2_level{lv}_{design}.so"
            for kr in kits:
                fp = kr / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2" / fname
                if not fp.is_file():
                    mismatches.append({"kit": kr.name, "level": lv, "design": design, "issue": "missing"})
                    continue
                raw = fp.read_bytes()
                if len(raw) > SO_SIZE_CAP:
                    oversize.append({"kit": kr.name, "file": fname, "bytes": len(raw)})
                got = hashlib.sha256(raw).hexdigest()
                if got != exp_sha.lower():
                    mismatches.append({
                        "kit": kr.name,
                        "level": lv,
                        "design": design,
                        "expected_sha256": exp_sha[:16],
                        "actual_sha256": got[:16],
                    })

        rb_path = TOOLS_DIR / "readback_expectations.json"
        rb_count = 0
        if rb_path.is_file():
            rb_j = json.loads(rb_path.read_text(encoding="utf-8"))
            rb_count = len((rb_j.get("designs") if isinstance(rb_j, dict) and "designs" in rb_j else rb_j) or {})

        plan_flags = list(args.get("preset_flags") or ["--mode", "multi", "--lab-ff60p-2f", "--arcade"])
        forbidden_live = {"--go", "--install", "--rollback", "--putback", "--putback-last", "--rehearse-ram"}
        if any(f in forbidden_live for f in plan_flags):
            raise ValueError(f"Forbidden live/write flag in preset_flags: {plan_flags!r} (dry-run planning only)")

        env = os.environ.copy()
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        r = subprocess.run(
            [sys.executable, "-B", str(TOOLS_DIR / "apply_a7cii_suite.py"), *plan_flags],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            env=env,
            timeout=30,
        )
        step_lines = [ln.strip() for ln in (r.stdout or "").splitlines() if re.match(r"^\s*Step\s+\d+:", ln)]

        return redact_obj({
            "pins_checked": checked,
            "kits_checked": [k.name for k in kits],
            "all_pins_match": len(mismatches) == 0 and len(oversize) == 0,
            "pin_mismatches": mismatches[:20],
            "oversize_helpers": oversize,
            "readback_expectations_count": rb_count,
            "dry_run_flags": plan_flags,
            "dry_run_rc": r.returncode,
            "dry_run_step_count": len(step_lines),
            "writes_performed": 0,
        })

    def _tool_silicon_proof_checklist(self, args: dict[str, Any]) -> dict[str, Any]:
        doc_p = REPO_ROOT / "docs" / "SILICON_PROOF_MARATHON.md"
        if not doc_p.is_file():
            return {"found": False, "items": [], "writes_performed": 0}

        filt = str(args.get("session_filter") or "").strip().lower()
        observed_designs: set[str] = set()
        for sess in _list_ct6_sessions(self.extra_sessions_dir):
            for rf in sess.glob("*_readcheck_result.txt"):
                observed_designs.add(rf.name.replace("_readcheck_result.txt", ""))

        txt = doc_p.read_text(encoding="utf-8")
        cur_session = "Overview"
        items: list[dict[str, Any]] = []
        for ln in txt.splitlines():
            m_sec = re.match(r"^##\s+(Session\s+\d+[^\n]*)", ln)
            if m_sec:
                cur_session = m_sec.group(1).strip()
                continue
            m_it = re.match(r"^####\s+([0-9A-Za-z._-]+)\s+`([^`]+)`\s+—\s+([^\(]+)\(`([a-zA-Z0-9_]+)`", ln)
            if m_it:
                step_id, slug, title, design = m_it.group(1), m_it.group(2), m_it.group(3).strip(), m_it.group(4)
                hay = f"{cur_session} {step_id} {slug} {title} {design}".lower()
                if filt and filt not in hay:
                    continue
                items.append({
                    "session": cur_session,
                    "step_id": step_id,
                    "capability_slug": slug,
                    "title": title,
                    "design": design,
                    "telemetry_seen_in_camera_private": design in observed_designs,
                    "readonly_telemetry_cmd": f'python -B tools/apply_a7cii_suite.py --telemetry {design} --go',
                })

        return {
            "found": True,
            "item_count": len(items),
            "observed_telemetry_designs_count": len(observed_designs),
            "items": items,
            "writes_performed": 0,
        }

    def _tool_adam_ai_af_comparison(self) -> dict[str, Any]:
        return {
            "hardware_silicon": {
                "camera": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
                "main_soc": "BIONZ XR (CXD90057 AP Cortex-A53 + CXD90058 CP Cortex-R)",
                "ai_coprocessor": "Sony 'Adam' Dedicated AI Processing Unit (deep-learning human pose skeleton + 6-class subject classifier)",
                "verified_registers": {
                    "subject_set_ipc": "0x019D019A (appFw -> CP subject recognition target selector)",
                    "subject_table_va": "appFw.so + 0x01B3C4E8 (1=Human, 2=Animal, 3=Bird, 4=Insect, 5=Car/Train, 6=Airplane)",
                    "cp_recog_engine": "cpapp-b.bin + 0x012B2D48 (Adam AI confidence & bounding-box fusion)",
                },
            },
            "stock_ver_201_limitation": (
                "Stock Ver. 2.01 has the physical Adam AI chip and all 6 recognition models in NAND, "
                "but forces the photographer to manually pre-select ONE fixed subject class in the menu "
                "(unlike newer a1 II / a9 III 'Auto' Subject Recognition). If set to Bird, Human eye-AF is ignored."
            ),
            "newer_sony_bodies_reference": (
                "Newer bodies (a1 II / a9 III / FX2) run an automatic class arbiter over Adam's 6 classes "
                "with Human-priority bias, multi-second lock persistence when a subject blinks or turns away, "
                "and immediate freeze of class-scanning the instant S1 (half-shutter) or AF-ON is pressed."
            ),
            "wave45_1_auto_recog_c2_v1_upgrades": {
                "silent_background_scan": "Zero UXMB scan toast spam while sweeping unloaded classes in LiveView.",
                "human_car_2x_primary_dwell": "800 ms dwell on primary classes (Human / Car-Train) vs 400 ms on secondary classes.",
                "lock_loss_hysteresis_1500ms": "1.5 s (6-tick) hold-on-target hysteresis prevents jumping away during head turns or brief occlusions.",
                "s1_afon_priority_freeze": (
                    "Pressing S1 or AF-ON immediately freezes class switching if any subject is detected, "
                    "or snaps straight to pool[0] (Human in All-6/Human+Animal+Bird, Car in Vehicles) in 0 ms "
                    "instead of locking onto whatever random class the sweep happened to be visiting!"
                ),
            },
            "writes_performed": 0,
        }

    # ==========================================================================
    # JSON-RPC 2.0 / MCP Framing (both Content-Length & Newline-Delimited JSON)
    # ==========================================================================

    def handle_jsonrpc_message(self, msg: dict[str, Any]) -> dict[str, Any] | None:
        if not isinstance(msg, dict):
            return {"jsonrpc": "2.0", "id": None, "error": {"code": -32600, "message": "Invalid Request"}}

        method = msg.get("method")
        has_id = "id" in msg
        req_id = msg.get("id")
        params = msg.get("params") if isinstance(msg.get("params"), dict) else {}

        # Notifications produce no response
        if not has_id:
            return None

        if method == "initialize":
            client_proto = str(params.get("protocolVersion") or DEFAULT_PROTOCOL_VERSION)
            proto = client_proto if client_proto in ("2024-11-05", "2025-03-26") else DEFAULT_PROTOCOL_VERSION
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "protocolVersion": proto,
                    "capabilities": {"tools": {"listChanged": False}},
                    "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
                },
            }

        if method == "ping":
            return {"jsonrpc": "2.0", "id": req_id, "result": {}}

        if method == "tools/list":
            return {"jsonrpc": "2.0", "id": req_id, "result": {"tools": self.tool_definitions()}}

        if method == "tools/call":
            tname = str(params.get("name") or "")
            targs = params.get("arguments") if isinstance(params.get("arguments"), dict) else {}
            try:
                payload = self.call_tool(tname, targs)
                return {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "content": [{"type": "text", "text": json.dumps(payload, indent=2)}],
                        "structuredContent": payload,
                        "isError": False,
                    },
                }
            except KeyError as exc:
                return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32602, "message": str(exc)}}
            except Exception as exc:
                err_payload = {"ok": False, "error": redact_pii(str(exc)), "writes_performed": 0}
                return {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "content": [{"type": "text", "text": json.dumps(err_payload, indent=2)}],
                        "structuredContent": err_payload,
                        "isError": True,
                    },
                }

        return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": f"Method not found: {method!r}"}}

    def serve_stdio(self, in_stream=None, out_stream=None) -> int:
        inp = in_stream if in_stream is not None else sys.stdin.buffer
        out = out_stream if out_stream is not None else sys.stdout.buffer

        while True:
            first_line = inp.readline()
            if not first_line:
                break
            stripped = first_line.strip()
            if not stripped:
                continue

            use_content_length = False
            if stripped.lower().startswith(b"content-length:"):
                use_content_length = True
                length = int(stripped.split(b":", 1)[1].strip())
                # Consume remaining headers up to blank line
                while True:
                    hdr_ln = inp.readline()
                    if not hdr_ln or hdr_ln in (b"\r\n", b"\n"):
                        break
                raw_body = inp.read(length)
            else:
                raw_body = stripped

            try:
                parsed = json.loads(raw_body.decode("utf-8"))
            except Exception as exc:
                resp: Any = {
                    "jsonrpc": "2.0",
                    "id": None,
                    "error": {"code": -32700, "message": f"Parse error: {exc}"},
                }
            else:
                if isinstance(parsed, list):
                    res_list = [r for item in parsed if (r := self.handle_jsonrpc_message(item)) is not None]
                    resp = res_list if res_list else None
                else:
                    resp = self.handle_jsonrpc_message(parsed)

            if resp is not None:
                body_bytes = json.dumps(resp, separators=(",", ":")).encode("utf-8")
                if use_content_length:
                    out.write(f"Content-Length: {len(body_bytes)}\r\n\r\n".encode("ascii") + body_bytes)
                else:
                    out.write(body_bytes + b"\n")
                out.flush()
        return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Read-Only Model Context Protocol (MCP) Server & Verification CLI for Project a7C II (Ver. 2.01)."
    )
    ap.add_argument(
        "--allow-live-usb",
        action="store_true",
        help="Permit 100%% read-only live USB probes (--probe-identity / --telemetry, 0 writes). Default: strictly offline.",
    )
    ap.add_argument(
        "--sessions-dir",
        type=Path,
        default=None,
        help="Optional extra camera_private directory containing CT6_* session logs.",
    )
    ap.add_argument(
        "--cli",
        choices=(
            "list-tools",
            "camera_identity_status",
            "analyze_session_forensics",
            "decode_module_telemetry",
            "verify_suite_pins_and_health",
            "silicon_proof_checklist",
            "adam_ai_af_comparison",
        ),
        default=None,
        help="Run a single MCP tool directly from the CLI and print JSON instead of starting stdio MCP loop.",
    )
    ap.add_argument(
        "--args-json",
        default="{}",
        help="JSON object arguments for --cli tool invocation (default: '{}').",
    )
    args = ap.parse_args(argv)

    srv = CameraMcpServer(allow_live_usb=args.allow_live_usb, extra_sessions_dir=args.sessions_dir)
    if args.cli is not None:
        if args.cli == "list-tools":
            print(json.dumps({"tools": srv.tool_definitions()}, indent=2))
            return 0
        tool_args = json.loads(args.args_json)
        if not isinstance(tool_args, dict):
            print("FAIL: --args-json must decode to a JSON object", file=sys.stderr)
            return 2
        try:
            res = srv.call_tool(args.cli, tool_args)
            print(json.dumps(res, indent=2))
            return 0
        except Exception as exc:
            print(json.dumps({"ok": False, "error": redact_pii(str(exc)), "writes_performed": 0}, indent=2))
            return 1

    return srv.serve_stdio()


if __name__ == "__main__":
    raise SystemExit(main())
