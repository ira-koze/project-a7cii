#!/usr/bin/env python3
"""Project a7C II — Camera Crash & Telemetry Forensics "Doctor" Engine.

Pure Python 3.10+ standard-library diagnostic engine (CLI + importable module
for Cinema Lab Studio Hub). Zero third-party dependencies, 100% read-only.

Ingests any combination of:
  - Level 36/37/38 readcheck outputs (`*_readcheck_result.txt`, `readcheck_result.txt`, `CT6_*` folders)
  - Sony `AVCAM_ULOG` / `AVBBC_ULOG` / `klog` crash dumps (`rec_crash_diag`)
  - `dump_wave10_telemetry.py` console logs
  - Studio Hub session logs & `SLATE.JSON` sidecars

Automatically diagnoses 14+ real failure signatures discovered across Waves 1-28,
emits structured JSON + human-readable Markdown with 1-click remediations, and
scrubs camera serial numbers, personal paths, and session tokens by default so
users can share diagnostics safely on GitHub Issues with zero PII.
"""
from __future__ import annotations

import argparse
import datetime
import json
import os
from pathlib import Path
import re
import stat
import sys
from typing import Any, Iterable, Sequence

ANALYZER_VERSION = "32.0"
TARGET_CAMERA = "ILCE-7CM2"
TARGET_FIRMWARE = "2.01"
EXPECTED_KERNEL_BUILD = "Sat Oct 11 04:09:59 JST 2025"

# ---------------------------------------------------------------------------
# Canonical Error & Domain Lookup Tables (Verified Against Ver. 2.01 C Sources)
# ---------------------------------------------------------------------------
WH_ERR_NAMES: dict[int, str] = {
    0: "WH_ERR_OK",
    1: "WH_ERR_NO_SENCORE",
    2: "WH_ERR_DMM_ALLOC",
    3: "WH_ERR_DEVMEM",
    4: "WH_ERR_DMA_RD",
    5: "WH_ERR_DMA_WR",
    6: "WH_ERR_UIPC_NODE",
    7: "WH_ERR_UIPC_FN",
    8: "WH_ERR_COLD_CAVE",
    9: "WH_ERR_DMM_GUARD",
    10: "WH_ERR_DRV_CHAIN",
    11: "WH_ERR_DRV_GUARD",
    12: "WH_ERR_SPLIT_GUARD",
    13: "WH_ERR_SMALL_GUARD",
    14: "WH_ERR_LZSS_CRC",
    15: "WH_ERR_L16_GUARD",
    16: "WH_ERR_ICACHE_FLUSH",
    17: "WH_ERR_VERIFY",
    18: "WH_ERR_SCRATCH_MMAP",
    19: "WH_ERR_REC_ACTIVE",
}

OG_ERR_NAMES: dict[int, str] = {
    0: "OG_ERR_OK",
    1: "OG_ERR_NOTSTILL",
    2: "OG_ERR_BADARG",
    3: "OG_ERR_DLSYM",
    4: "OG_ERR_ALLOC",
    5: "OG_ERR_DEVMEM",
    6: "OG_ERR_LIBMPR",
    7: "OG_ERR_DESYNC",
    8: "OG_ERR_SPLIT0",
    9: "OG_ERR_SPLIT1",
    10: "OG_ERR_SMALL",
    11: "OG_ERR_DRVCHAIN",
    12: "OG_ERR_DRVDATA",
    13: "OG_ERR_AVGUARD",
    14: "OG_ERR_AVDATA",
    15: "OG_ERR_LCDGUARD",
    16: "OG_ERR_LCDDATA",
    17: "OG_ERR_WRITE",
    18: "OG_ERR_ROLLBACK",
    19: "OG_ERR_CP_RELOADED",
}

XPAN_ERR_NAMES: dict[int, str] = {
    0: "XPAN_ERR_OK",
    1: "XPAN_ERR_BADMODE",
    2: "XPAN_ERR_BADARG",
    3: "XPAN_ERR_DLSYM",
    4: "XPAN_ERR_ALLOC",
    5: "XPAN_ERR_DEVMEM",
    6: "XPAN_ERR_HOOKGUARD",
    7: "XPAN_ERR_CAVEGUARD",
    8: "XPAN_ERR_REGGUARD",
    9: "XPAN_ERR_PREVGUARD",
    10: "XPAN_ERR_WRITE",
    11: "XPAN_ERR_ROLLBACK",
    12: "XPAN_ERR_CP_RELOADED",
}

FILM_ERR_NAMES: dict[int, str] = {
    0: "FILM_ERR_OK",
    1: "FILM_ERR_BADMODE",
    2: "FILM_ERR_BADARG",
    3: "FILM_ERR_DLSYM",
    4: "FILM_ERR_ALLOC",
    5: "FILM_ERR_DEVMEM",
    6: "FILM_ERR_RECORDING",
    7: "FILM_ERR_GATE_PRE",
    8: "FILM_ERR_PREFLIGHT",
    9: "FILM_ERR_DMA_READ",
    10: "FILM_ERR_WRITE",
    11: "FILM_ERR_ROLLBACK",
}

FILM_ROLL_NAMES: dict[int, str] = {
    0: "Stock Sony",
    1: "Fuji/Ricoh 6",
    2: "Kodak/Cine 6",
}

# Exact 14 Ver. 2.01 cpapp ISP regions (matches film_rolls_block.c & dump_wave10_telemetry.py)
FILM_REGIONS: tuple[tuple[int, int, str], ...] = (
    (0x00E07A10, 3456, "GamTblData FL/VV2/IN Photo"),
    (0x00E08790, 3456, "GamTblData SH Photo + FL/VV2/IN/SH Movie"),
    (0x01108D98, 56, "GamDir[5..6] FL2/FL3 Photo"),
    (0x01108EB0, 56, "GamDir[15..16] FL2/FL3 Movie"),
    (0x01794DB3, 2, "CC1 Photo idx FL2/FL3"),
    (0x01794DC8, 2, "CC1 Movie idx FL2/FL3"),
    (0x01795000, 512, "CC1 banks 8..15 (FL/IN/SH/VV2)"),
    (0x01795380, 256, "CC1 banks 22..25 (FL2/FL3)"),
    (0x01796249, 2, "BLK13 Photo idx FL2/FL3"),
    (0x0179625E, 2, "BLK13 Movie idx FL2/FL3"),
    (0x01797A90, 3072, "BLK13 banks 8..11 (FL/IN)"),
    (0x01798690, 3072, "BLK13 banks 12..15 (SH/VV2)"),
    (0x0179A490, 3072, "BLK13 banks 22..25 (FL2/FL3)"),
    (0x0179B100, 3456, "FL2/FL3 GamTblData cave (BLK13 banks 26..30)"),
)

SCOPE_MODE_NAMES: dict[int, str] = {
    0: "Off",
    1: "Waveform",
    2: "Vectorscope",
    3: "Histogram",
    4: "False Color",
    5: "IRE Spectrum",
    6: "RGB Parade",
    7: "Traffic Light",
    8: "WF + Traffic",
    9: "EL Zone S-Log3",
    10: "Astro Night Red",
    11: "Auto-ETTR Live",
    12: "Auto-ETTR Snap",
}

SCOPE_SRC_NAMES: dict[int, str] = {
    0: "NONE",
    1: "VPH",
    2: "PRC_ADAM",
    3: "PRC_LC",
}

SCOPE_OFFBMP_FAIL_NAMES: dict[int, str] = {
    0: "OK",
    1: "GRM_gpermFinish_fail",
    2: "fbrm_null",
    3: "fimpl_null",
    4: "slot_null",
    5: "bmp_null",
    6: "desc_or_virt_null",
    7: "bad_bmp_magic",
    8: "bad_bmp_dims",
    9: "unsupported_bmp_fmt",
}

FFX_ERR_NAMES: dict[int, str] = {
    0: "FFX_ERR_OK",
    1: "FFX_ERR_BADARG",
    2: "FFX_ERR_SCRATCH",
    3: "FFX_ERR_WORKER",
    4: "FFX_ERR_DMM_FAIL",
}

FFX_PRESET_NAMES: dict[int, str] = {
    0: "Off",
    1: "Halation 250D (Soft)",
    2: "Halation 800T (Red)",
    3: "35mm Grain (250D)",
    4: "35mm Grain (500T)",
    5: "Cinema Full (250D)",
    6: "Cinema Night (800T)",
}

ASTRO_ERR_NAMES: dict[int, str] = {
    0: "ASTRO_ERR_OK",
    1: "ASTRO_ERR_NOT_STILLS",
    2: "ASTRO_ERR_REC_ACTIVE",
    3: "ASTRO_ERR_NOT_BULB",
    4: "ASTRO_ERR_USER_ABORT",
    5: "ASTRO_ERR_SHUTDOWN",
    6: "ASTRO_ERR_NO_MARKS",
    7: "ASTRO_ERR_NO_LENS",
    8: "ASTRO_ERR_LENS_SWAP",
    9: "ASTRO_ERR_IPC_FAIL",
    10: "ASTRO_ERR_TIMEOUT",
    11: "ASTRO_ERR_SAME_MARKS",
}

ASTRO_MODE_NAMES: dict[int, str] = {
    0: "Idle",
    1: "Bulb Intervalometer",
    2: "DoF A->B Focus Stacker",
    3: "Star HFR/FWHM Meter",
}

SEVERITY_RANK: dict[str, int] = {
    "critical": 0,
    "warning": 1,
    "info": 2,
    "ok": 3,
}

# ---------------------------------------------------------------------------
# PII & Sensitive-Data Redactor (Zero Serials, Paths, UUIDs, or Tokens)
# ---------------------------------------------------------------------------
_REDACT_RULES: tuple[tuple[str, re.Pattern[str], Any], ...] = (
    # Sony USB PnP / Device Instance IDs & SetupAPI paths carrying camera serial suffix
    # Handles single '\', JSON-escaped '\\' / '\\\\', '/', and WinUSB '#' separators (incl. &MI_xx)
    (
        "usb_serial",
        re.compile(
            r"(USB(?:\\+|/|#)VID_[0-9A-Fa-f]{4}(?:&|\\u0026)PID_[0-9A-Fa-f]{4}(?:(?:&|\\u0026)MI_[0-9A-Fa-f]{2})?(?:\\+|/|#))([A-Za-z0-9_&-]{6,})",
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SERIAL>",
    ),
    # Explicit serial key/value pairs in JSON, escaped JSON, logs, IORegistry, or inquiry lines
    (
        "serial_kv",
        re.compile(
            r'(\\?["\']?(?:serial(?:_?number|_?no|_?id)?|iSerial(?:Number)?|kUSBSerialNumberString|USB Serial Number|camera_serial|body_serial|device_serial)\\?["\']?\s*[:=]\s*\\?["\']?)([A-Za-z0-9_-]{6,32})(\\?["\']?)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_SERIAL>\3",
    ),
    # Sony zero-padded USB iSerial strings (e.g. 000000AABBCCDDEE)
    (
        "sony_usb_serial",
        re.compile(r"\b000000[0-9A-Fa-f]{10,16}\b"),
        "<REDACTED_SERIAL>",
    ),
    # Wireless Bridge pairing URI tokens (a7cii-bridge://host:port?token=<tok>) — run before generic auth_token
    (
        "bridge_pairing_uri",
        re.compile(
            r"(a7cii-bridge://[^\s\"'<>]*?[?&]token=)([A-Za-z0-9._~+/=-]{8,})",
            re.IGNORECASE,
        ),
        r"\1<REDACTED_TOKEN>",
    ),
    # Session / auth tokens (Studio Hub X-Hub-Token, Bridge X-Bridge-Token, Bearer Token, JSON-quoted tokens)
    (
        "auth_token",
        re.compile(
            r'((?:\\?["\']?(?:X-Hub-Token|X-Bridge-Token|Authorization|Bearer\s+Token|hub[_-]?token|bridge[_-]?token|session[_-]?token|token)\\?["\']?)\s*[:=]\s*\\?["\']?(?:Bearer\s+)?)([A-Za-z0-9._~+/=-]{12,})(\\?["\']?)',
            re.IGNORECASE,
        ),
        r"\1<REDACTED_TOKEN>\3",
    ),
    # WSL Windows user paths (/mnt/<drive>/<user-root>/<name>/... including JSON-escaped '\/')
    (
        "wsl_user_path",
        re.compile(r"\\?/mnt\\?/[a-zA-Z]\\?/Users\\?/[^/\\\s\"'<>|]+"),
        "<USER_HOME>",
    ),
    # Windows drive user-home paths (<drive>:\Users\<name>\..., JSON-escaped '\\', or forward slashes)
    (
        "win_user_path",
        re.compile(r"[A-Za-z]:(?:\\+|/)Users(?:\\+|/)[^\\/\s\"'<>|]+", re.IGNORECASE),
        "<USER_HOME>",
    ),
    # macOS / Linux home paths (POSIX user-home prefix or /home/<name>, including JSON-escaped '\/')
    (
        "posix_user_path",
        re.compile(r"(?<![A-Za-z0-9_])\\?/(?:Users|home)\\?/[^/\\\s\"'<>|]+"),
        "<USER_HOME>",
    ),
    # UUIDs (conversation IDs / machine GUIDs)
    (
        "uuid",
        re.compile(r"\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\b"),
        "<REDACTED_UUID>",
    ),
    # Email addresses
    (
        "email",
        re.compile(r"\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b"),
        "<REDACTED_EMAIL>",
    ),
)

_IPV4_RE = re.compile(r"\b(\d{1,3}(?:\.\d{1,3}){3})\b")


def _redact_ipv4(match: re.Match[str]) -> str:
    ip = match.group(1)
    if ip in ("127.0.0.1", "0.0.0.0"):
        return ip
    parts = ip.split(".")
    if all(0 <= int(p) <= 255 for p in parts):
        return "<REDACTED_IP>"
    return ip


def redact_text(text: str) -> tuple[str, dict[str, int]]:
    """Scrub camera serials, local user paths, UUIDs, tokens, emails, and non-loopback IPs."""
    counts: dict[str, int] = {}
    out = text
    for name, pattern, repl in _REDACT_RULES:
        out, n = pattern.subn(repl, out)
        if n:
            counts[name] = counts.get(name, 0) + n
    # Non-loopback IPv4 addresses (skip version-like patterns inside firmware strings if any)
    ip_hits = 0

    def _sub_ip(m: re.Match[str]) -> str:
        nonlocal ip_hits
        res = _redact_ipv4(m)
        if res != m.group(1):
            ip_hits += 1
        return res

    out = _IPV4_RE.sub(_sub_ip, out)
    if ip_hits:
        counts["ipv4"] = counts.get("ipv4", 0) + ip_hits
    return out, counts


def redact_structure(obj: Any) -> tuple[Any, dict[str, int]]:
    """Recursively redact every string inside a JSON-compatible Python structure."""
    totals: dict[str, int] = {}

    def _walk(val: Any) -> Any:
        if isinstance(val, str):
            scrubbed, c = redact_text(val)
            for k, v in c.items():
                totals[k] = totals.get(k, 0) + v
            return scrubbed
        if isinstance(val, list):
            return [_walk(x) for x in val]
        if isinstance(val, tuple):
            return [_walk(x) for x in val]
        if isinstance(val, dict):
            return {str(k): _walk(v) for k, v in val.items()}
        return val

    return _walk(obj), totals


def sanitize_source_label(source_name: str) -> str:
    """Reduce any filesystem path to a safe, clean basename/relative label."""
    scrubbed, _ = redact_text(source_name.replace("\\", "/"))
    parts = [p for p in scrubbed.split("/") if p]
    if not parts:
        return "input.log"
    if len(parts) >= 2 and parts[-2].startswith("CT6_"):
        return f"{parts[-2]}/{parts[-1]}"
    return parts[-1]


# ---------------------------------------------------------------------------
# Decoders & Structured Parsers
# ---------------------------------------------------------------------------
_HEX_WORD_RE = re.compile(r"0x[0-9a-fA-F]+")
_KV_INT_RE = re.compile(r"([a-zA-Z0-9_]+)\s*=\s*(0x[0-9a-fA-F]+|-?\d+)")


def decode_film_preflight_diag(dw15: int) -> dict[str, Any] | None:
    """Decode `film_rolls_c2_v1` dw[15] (0xE0000000 preflight bitfield on err == 8)."""
    if (dw15 & 0xF0000000) != 0xE0000000:
        return None
    reg = (dw15 >> 24) & 0xF
    diff_off = (dw15 >> 12) & 0xFFF
    flags = (dw15 >> 8) & 0xF
    got_byte = dw15 & 0xFF
    cand = (flags >> 2) & 0x3
    pp_zero = (flags >> 1) & 0x1
    exp_nonzero = flags & 0x1
    cand_name = FILM_ROLL_NAMES.get(cand, f"roll={cand}")
    if reg < len(FILM_REGIONS):
        base, rlen, rdesc = FILM_REGIONS[reg]
        cp_va = base + diff_off
        return {
            "raw_word": f"0x{dw15:08x}",
            "region_index": reg,
            "region_name": rdesc,
            "region_base": f"0x{base:08x}",
            "region_len": rlen,
            "diff_offset": f"+0x{diff_off:03x}",
            "cp_va": f"0x{cp_va:08x}",
            "pass0_cand": cand,
            "pass0_cand_name": cand_name,
            "pp_zero": pp_zero,
            "exp_nonzero": exp_nonzero,
            "got_byte": f"0x{got_byte:02x}",
        }
    return {
        "raw_word": f"0x{dw15:08x}",
        "region_index": reg,
        "region_name": "OUT_OF_RANGE",
        "region_base": None,
        "region_len": None,
        "diff_offset": f"+0x{diff_off:03x}",
        "cp_va": None,
        "pass0_cand": cand,
        "pass0_cand_name": cand_name,
        "pp_zero": pp_zero,
        "exp_nonzero": exp_nonzero,
        "got_byte": f"0x{got_byte:02x}",
    }


def parse_dw_words(text: str) -> dict[int, int]:
    """Parse `dw[i]=...`, `dw[a..b]: ...`, and `data words: ...` from Level 36/telemetry text."""
    dw: dict[int, int] = {}
    for line in text.splitlines():
        s = line.strip()
        m_single = re.match(r"^dw\[(\d+)\]\s*=\s*(0x[0-9a-fA-F]+|\d+)", s)
        if m_single:
            dw[int(m_single.group(1))] = int(m_single.group(2), 0)
            continue
        m_range = re.match(r"^dw\[(\d+)\.\.(\d+)\]\s*:\s*(.*)$", s)
        if m_range:
            start = int(m_range.group(1))
            for off, tok in enumerate(_HEX_WORD_RE.findall(m_range.group(3))):
                dw[start + off] = int(tok, 16)
            continue
        if s.startswith("data words:"):
            rest = s[len("data words:") :].strip()
            named = _KV_INT_RE.findall(rest)
            if named:
                for k, v in named:
                    if k == "err":
                        dw[6] = int(v, 0)
                    elif k == "rec_raw":
                        dw[15] = int(v, 0)
            else:
                for idx, tok in enumerate(_HEX_WORD_RE.findall(rest)):
                    dw[idx] = int(tok, 16)
    return dw


def extract_avcam_ulog_messages(raw: bytes) -> list[str]:
    """Extract clean ASCII messages from binary-framed Sony AVCAM_ULOG / AVBBC_ULOG sections."""
    msgs: list[str] = []
    for tag in (b"AVCAM_ULOG", b"AVBBC_ULOG"):
        a = raw.find(b"== " + tag + b" raw")
        if a >= 0:
            b = raw.find(b"== " + tag + b" end", a)
            chunk = raw[a:b] if b > a else raw[a:]
        else:
            chunk = raw
        for m in re.findall(rb"\[[A-Za-z0-9_ -]{4,14}\][^\x00-\x08\x0b-\x1f\x7f-\xff]{3,200}", chunk):
            s = m.decode("ascii", "ignore").strip()
            if s:
                msgs.append(s)
        if a < 0:
            break  # already scanned full raw text once
    return msgs


def _detect_design_from_content(source_label: str, text: str) -> str | None:
    """Infer module design name from Level 36/37 header or filename."""
    m = re.search(r"==\s+level\s+(?:36|37|38|18|19|20|16|17|15|14|13|12|5)\s*:\s*.*?\b([a-z0-9_]+_c2_v\d+)\b", text)
    if m:
        return m.group(1)
    m2 = re.search(r"\b([a-z0-9_]+_c2_v\d+)(?:_readcheck_result\.txt)?\b", source_label)
    if m2:
        return m2.group(1)
    if "scope telemetry:" in text or "scope prc:" in text:
        return "scope_osd_c2_v1"
    if "film_fx_live:" in text:
        return "film_fx_live_c2_v1"
    if "astro state:" in text:
        return "astro_macro_lab_c2_v1"
    if "slate state:" in text:
        return "digital_slate_c2_v1"
    return None


def _split_telemetry_sections(source_label: str, text: str) -> list[tuple[str | None, str, str]]:
    """Split combined `dump_wave10_telemetry.py` output into per-module blocks, or return single item."""
    header_re = re.compile(r"^---\s+\[\d+/\d+\]\s+([a-z0-9_]+_c2_v\d+).*?---$", re.MULTILINE)
    matches = list(header_re.finditer(text))
    if not matches:
        return [(_detect_design_from_content(source_label, text), source_label, text)]
    sections: list[tuple[str | None, str, str]] = []
    preamble = text[: matches[0].start()].strip()
    if preamble:
        sections.append((None, f"{source_label}#preamble", preamble))
    for i, m in enumerate(matches):
        design = m.group(1)
        start = m.start()
        end = matches[i + 1].start() if i + 1 < len(matches) else len(text)
        sections.append((design, f"{source_label}#{design}", text[start:end]))
    return sections


def _parse_kv_line(text: str, prefix: str) -> dict[str, str]:
    """Extract space-separated key=value tokens from lines containing `prefix`."""
    out: dict[str, str] = {}
    for line in text.splitlines():
        idx = line.find(prefix)
        if idx < 0:
            continue
        tail = line[idx + len(prefix) :]
        for tok in tail.split():
            if "=" in tok:
                k, v = tok.split("=", 1)
                out[k.strip()] = v.strip().rstrip(",;")
    return out


def _safe_int(val: Any, default: int | None = None) -> int | None:
    if val is None:
        return default
    if isinstance(val, int):
        return val
    try:
        return int(str(val).strip(), 0)
    except ValueError:
        return default


# ---------------------------------------------------------------------------
# Core Forensics Engine
# ---------------------------------------------------------------------------
class ForensicsDoctor:
    """Stateful analyzer that aggregates evidence across multiple files/dumps."""

    def __init__(self) -> None:
        self.findings: list[dict[str, Any]] = []
        self._seen_keys: set[tuple[str, str]] = set()
        self.sources: list[dict[str, Any]] = []
        self.modules: dict[str, dict[str, Any]] = {}
        self.metrics: dict[str, Any] = {}
        self._firmware_versions: set[str] = set()
        self._has_crash_reboot_evidence = False
        self._proxy_on_evidence: list[str] = []
        self._high_fps_or_2core_context = False
        self._cineei_active_signals: list[str] = []
        self._cineei_mod_applied = False
        self._cineei_mod_stock_or_absent = False
        self._dmm_contention_signals: list[dict[str, Any]] = []

    def _add_finding(
        self,
        check_id: str,
        severity: str,
        title: str,
        summary: str,
        remediation: str,
        evidence: dict[str, Any] | None = None,
        source: str | None = None,
        module: str | None = None,
        dedup_tag: str = "",
    ) -> None:
        key = (check_id, dedup_tag or title)
        if key in self._seen_keys:
            return
        self._seen_keys.add(key)
        self.findings.append(
            {
                "id": check_id,
                "severity": severity,
                "title": title,
                "summary": summary,
                "remediation": remediation,
                "module": module,
                "source": source,
                "evidence": evidence or {},
            }
        )

    def ingest_bytes(self, source_name: str, raw: bytes) -> None:
        label = sanitize_source_label(source_name)
        text = raw.decode("utf-8", errors="replace")
        self.sources.append({"name": label, "bytes": len(raw)})

        # JSON inputs (manifest.json, *_SLATE.JSON, Studio Hub status/plan exports)
        stripped = text.lstrip()
        if label.lower().endswith(".json") or (stripped.startswith("{") and stripped.rstrip().endswith("}")):
            try:
                doc = json.loads(text)
                if isinstance(doc, dict):
                    self._inspect_json(label, doc)
                    return
            except json.JSONDecodeError:
                pass

        # Binary-framed AVCAM_ULOG / AVBBC_ULOG scan
        ulog_msgs = extract_avcam_ulog_messages(raw)
        if ulog_msgs:
            self._inspect_ulog_messages(label, ulog_msgs)

        # Kernel / crash / firmware / global session checks on full text
        self._inspect_global_log_text(label, text)

        # Split combined telemetry logs or single-module readcheck results
        for design, sec_label, sec_text in _split_telemetry_sections(label, text):
            self._inspect_module_section(design, sec_label, sec_text)

    def _inspect_json(self, label: str, doc: dict[str, Any]) -> None:
        # 1. CT6 manifest.json
        results = doc.get("results") if isinstance(doc.get("results"), dict) else {}
        fw = doc.get("firmware") or results.get("firmware_shown_on_camera") or doc.get("firmware_shown_on_camera")
        if isinstance(fw, str) and fw.strip():
            self._record_firmware(fw.strip(), label)

        # 2. Digital TC Slate JSON sidecar (schema == "a7cii.slate.v1")
        if doc.get("schema") == "a7cii.slate.v1":
            clip = str(doc.get("clip") or "unknown")
            cmos_c = _safe_int(doc.get("cmos_c"))
            board_c = _safe_int(doc.get("board_c"))
            tc = str(doc.get("tc") or "")
            self.metrics["slate_sidecar"] = {
                "clip": clip,
                "roll": doc.get("roll"),
                "scene": doc.get("scene"),
                "take": doc.get("take"),
                "tc": tc,
                "cmos_c": cmos_c,
                "board_c": board_c,
                "log_shooting": doc.get("log_shooting"),
            }
            tc_ok = bool(re.fullmatch(r"\d{2}:\d{2}:\d{2}[:;]\d{2}", tc))
            if not tc_ok:
                self._add_finding(
                    "DIGITAL_SLATE_SIDECAR",
                    "warning",
                    "Digital Slate JSON sidecar has malformed SMPTE timecode",
                    f"Sidecar for clip '{clip}' reported tc={tc!r}, which is not valid HH:MM:SS:FF.",
                    "Verify SMPTE TC mode in camera Setup -> TC/UB Settings and re-trigger Digital Slate Clap.",
                    evidence={"clip": clip, "tc": tc},
                    source=label,
                    module="digital_slate_c2_v1",
                )
            else:
                self._add_finding(
                    "DIGITAL_SLATE_SIDECAR",
                    "ok",
                    "Digital Slate JSON sidecar schema valid",
                    f"Verified a7cii.slate.v1 sidecar for clip '{clip}' (R{doc.get('roll', '?')} S{doc.get('scene', '?')} T{doc.get('take', '?')}, TC {tc}).",
                    "No action required.",
                    evidence={"clip": clip, "tc": tc, "cmos_c": cmos_c},
                    source=label,
                    module="digital_slate_c2_v1",
                )
            if cmos_c is not None and 45 <= cmos_c < 120:
                self._add_finding(
                    "ASTRO_THERMAL_COOLING",
                    "warning",
                    f"Elevated CMOS sensor temperature ({cmos_c} C >= 45 C)",
                    f"Digital Slate sidecar recorded CMOS temperature {cmos_c} C (>= 45 C dark-current threshold; board {board_c} C).",
                    "Allow additional cooling time between long Bulb exposures or flip LCD out to improve body airflow.",
                    evidence={"cmos_c": cmos_c, "board_c": board_c},
                    source=label,
                    module="astro_macro_lab_c2_v1",
                )

    def _record_firmware(self, fw_str: str, source: str) -> None:
        norm = re.sub(r"^[Vv]er\.?\s*", "", fw_str.strip())
        if not norm:
            return
        self._firmware_versions.add(norm)
        if norm != TARGET_FIRMWARE:
            self._add_finding(
                "FIRMWARE_VERSION_MISMATCH",
                "critical",
                f"Unsupported camera firmware Ver. {norm} (Ver. {TARGET_FIRMWARE} required)",
                f"Detected firmware Ver. {norm}. Project a7C II volatile RAM addresses and guards are verified strictly for Sony ILCE-7CM2 Ver. {TARGET_FIRMWARE}.",
                f"STOP — do not force-apply on Ver. {norm}. Update camera firmware to Sony Ver. {TARGET_FIRMWARE} before running the suite.",
                evidence={"detected_firmware": norm, "required_firmware": TARGET_FIRMWARE},
                source=source,
                module="firmware_guard",
                dedup_tag=norm,
            )

    def _inspect_ulog_messages(self, label: str, msgs: list[str]) -> None:
        saw_proxy = False
        saw_enc_open = False
        saw_120p_or_2core = False
        proxy_lines: list[str] = []
        alloc_fail_lines: list[str] = []

        for m in msgs:
            if any(tok in m for tok in ("XAVC_PROXY_AVC", "XAVC_PROXY_HEVC", "ENC_PROXY", "tbl_index:284", "tbl_index:285")):
                saw_proxy = True
                if len(proxy_lines) < 6:
                    proxy_lines.append(m[:140])
            if "VIDEO_ENC_OPEN" in m or "ImolaCreateCh" in m:
                saw_enc_open = True
            if re.search(r"(119_88|120p|100p|2CORE|uc=6|0x46f|3840x1600)", m, re.IGNORECASE):
                saw_120p_or_2core = True
            if re.search(r"(alloc_create_ch_mem.*fail|CreateCh.*err\s*=\s*-?[1-9]|FrmBuf.*0x0\b|IMOLA.*ERR|FATAL|ASSERT)", m, re.IGNORECASE):
                if len(alloc_fail_lines) < 6:
                    alloc_fail_lines.append(m[:140])

        if saw_proxy:
            self._proxy_on_evidence.extend(proxy_lines or ["AVCAM_ULOG ENC_PROXY active"])
        if saw_120p_or_2core:
            self._high_fps_or_2core_context = True

        if saw_proxy and saw_enc_open:
            sev = "critical" if (saw_120p_or_2core or alloc_fail_lines or self._has_crash_reboot_evidence) else "warning"
            self._add_finding(
                "PROXY_ON_ENC_OPEN_CRASH",
                sev,
                "Proxy Recording = ON detected during VIDEO_ENC_OPEN (menu-exit crash hazard)",
                (
                    "AVCAM_ULOG confirms ENC_PROXY / XAVC_PROXY_AVC opened alongside VIDEO_ENC_OPEN immediately "
                    "on Movie Live View entry. Proxy Recording ON conflicts with 120p/100p & 2-Core ESRAM modes "
                    "(av-cam.bin has 0 Proxy descriptors for 120p/100p and can submit NULL FrmBuf to Imola2 DSP)."
                ),
                "Set MENU -> Shooting -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = Off! (Only enable Proxy ON for >4K 24p/25p playback.)",
                evidence={
                    "avcam_ulog_proxy_samples": proxy_lines[:4],
                    "alloc_fail_samples": alloc_fail_lines[:4],
                    "high_fps_or_2core_context": saw_120p_or_2core,
                },
                source=label,
                module="av-cam.bin",
            )
        elif alloc_fail_lines:
            self._add_finding(
                "AVCAM_CREATE_CH_ERROR",
                "critical",
                "AVCAM_ULOG encoder channel allocation / DSP error detected",
                "AVCAM_ULOG logged an Imola2 encoder channel creation or buffer allocation error.",
                "Turn Proxy Recording = Off, cold-boot via 10-15s battery pull, and re-apply the suite cleanly from STILLS mode.",
                evidence={"samples": alloc_fail_lines[:4]},
                source=label,
                module="av-cam.bin",
            )

    def _inspect_global_log_text(self, label: str, text: str) -> None:
        # 1. Firmware version mentions in logs/headers
        for pat in (
            re.compile(r"firmware_shown_on_camera[\"']?\s*[:=]\s*[\"']?(\d+\.\d{2})\b"),
            re.compile(r"(?:Firmware|FW)\s+Ver\.?\s*(\d+\.\d{2})\b", re.IGNORECASE),
            re.compile(r"--firmware-shown\s+(\d+\.\d{2})\b"),
        ):
            for m in pat.finditer(text):
                self._record_firmware(m.group(1), label)

        # Kernel /proc/version check if present
        m_kv = re.search(r"Linux version 4\.9\.337-scel\+.*?#1 SMP PREEMPT ([^\r\n]+)", text)
        if m_kv:
            build_ts = m_kv.group(1).strip()
            self.metrics["kernel_build"] = build_ts
            if EXPECTED_KERNEL_BUILD not in build_ts:
                self._add_finding(
                    "FIRMWARE_VERSION_MISMATCH",
                    "critical",
                    "Unexpected Sony CE Linux kernel build timestamp (possible non-Ver. 2.01 firmware)",
                    f"/proc/version reported '{build_ts}', which differs from verified ILCE-7CM2 Ver. 2.01 ('{EXPECTED_KERNEL_BUILD}').",
                    "Confirm camera body is ILCE-7CM2 running Firmware Ver. 2.01 before applying any volatile RAM patches.",
                    evidence={"observed_kernel_build": build_ts, "expected_kernel_build": EXPECTED_KERNEL_BUILD},
                    source=label,
                    module="firmware_guard",
                    dedup_tag="kernel_build",
                )

        # Guard mismatch check (common symptom of wrong firmware or stale live RAM)
        if re.search(r"(?:seg0|data)\s+guard\s+0x[0-9a-fA-F]+.*?\bOTHER\b", text):
            self._add_finding(
                "FIRMWARE_GUARD_MISMATCH",
                "critical",
                "Binary guard mismatch detected (wrong firmware version or dirty RAM state)",
                "A readcheck seg0/data guard returned OTHER instead of SAME. Loaders fail-closed and write 0 bytes when guards do not match Ver. 2.01.",
                "Verify camera is ILCE-7CM2 Ver. 2.01, pull battery for 10-15 seconds to clear RAM, boot into STILLS, and retry.",
                evidence={"guard_other_detected": True},
                source=label,
                module="firmware_guard",
            )

        # 2. Hard reboot / watchdog crash markers in klog or crash report
        crash_hits: list[str] = []
        for pat_name, pat in (
            ("warmboot", re.compile(r"\bWARMBOOT\b")),
            ("unclean_nbit", re.compile(r"magic wrong nbit:\s*\d+", re.IGNORECASE)),
            ("dirty_fs", re.compile(r"Volume was not properly unmounted", re.IGNORECASE)),
            ("emergency_mode", re.compile(r"FW:\s*EMERGENCY MODE ON", re.IGNORECASE)),
            ("kernel_panic", re.compile(r"\b(Kernel panic|Unable to handle kernel|Internal error: Oops|watchdog.*reset)\b", re.IGNORECASE)),
        ):
            if pat.search(text):
                crash_hits.append(pat_name)
        if crash_hits:
            self._has_crash_reboot_evidence = True
            self.metrics["crash_reboot_markers"] = sorted(set(crash_hits))

        # 3. Proxy-ON & High-FPS / 2CORE signals outside binary AVCAM_ULOG (e.g., Studio Hub / CLI / crash summaries)
        if re.search(r"(XAVC_PROXY_AVC|ENC_PROXY|PROXY REC ON|proxy_pill_on\s*=\s*1)", text):
            self._proxy_on_evidence.append(f"text_match:{label}")
        if re.search(r"(scope120p|og1080_hfr|2CORE_ESRAM_SPEED|120p|100p|FF60 3:2|FF60 2\.4)", text, re.IGNORECASE):
            self._high_fps_or_2core_context = True

        # 4. Cine EI Tier-1C stock-boot NVRAM hazard signals
        m_log = re.search(r"\blog_shoot(?:ing)?\s*=\s*(\d+)", text, re.IGNORECASE)
        if m_log:
            lv = int(m_log.group(1))
            if lv in (2, 3):
                self._cineei_active_signals.append(f"log_shoot={lv} ({'Cine EI' if lv == 2 else 'Cine EI Quick'})")
        if re.search(r"(BaseSens\s*=\s*(?:0xff|255)|EI_Active\s*=\s*(?:0x19|51200)|0x02cf101d.*stock|Cine EI.*stock[- ]?boot|Cine EI.*NVRAM)", text, re.IGNORECASE):
            self._cineei_active_signals.append("cine_ei_nvram_marker")

        # 5. Direct toast/log indicators for OG / XPAN CP reload
        if re.search(r"(OG_ERR_CP_RELOADED|CP RELOADED - RE-APPLY SUITE)", text):
            self._add_finding(
                "OG_CP_RELOADED",
                "warning",
                "Open Gate detected CP cold-reload after sleep/power-switch (OG_ERR_CP_RELOADED = 19)",
                "Coprocessor (CP) reloaded stock firmware after Suspend-to-RAM wake; og_menu safely self-healed to Off (16:9).",
                "Enable Suspend-to-RAM CP Wake-Heal (default ON in Flagship) or re-apply the suite over USB from STILLS mode.",
                evidence={"err_code": 19, "err_name": "OG_ERR_CP_RELOADED"},
                source=label,
                module="og_menu_c2_v1",
            )
        if "XPAN_ERR_CP_RELOADED" in text:
            self._add_finding(
                "XPAN_CP_RELOADED",
                "warning",
                "Pano Crop detected CP cold-reload after sleep/power-switch (XPAN_ERR_CP_RELOADED = 12)",
                "Coprocessor (CP) reloaded stock firmware after Suspend-to-RAM wake; xpan_stills safely self-healed to Off.",
                "Enable Suspend-to-RAM CP Wake-Heal (default ON in Flagship) or re-apply the suite over USB from STILLS mode.",
                evidence={"err_code": 12, "err_name": "XPAN_ERR_CP_RELOADED"},
                source=label,
                module="xpan_stills_c2_v1",
            )

        # 6. SD Benchmark toast / log lines ("SD 142MB/S (1136M) * 5.7K 300M OK")
        m_sd = re.search(r"\bSD\s+(\d+)\s*MB/S\s*\((\d+)\s*M\)(?:\s*\*\s*([A-Z0-9. ]+))?", text, re.IGNORECASE)
        if m_sd:
            mb_s = int(m_sd.group(1))
            mbps = int(m_sd.group(2))
            self._evaluate_sd_benchmark(label, mb_s, mbps, json_ok=None, json_fail=None, bench_fail=0, io_errno=0)

        # 7. Astro thermal >= 45C or lens swap in plain logs
        m_cmos = re.search(r"\b(?:CMOS|cmos_temp_c|imager_temp_c)\s*[=:]?\s*(\d{2,3})\s*C?\b", text)
        if m_cmos:
            temp_c = int(m_cmos.group(1))
            if 45 <= temp_c < 120:
                self._add_finding(
                    "ASTRO_THERMAL_COOLING",
                    "warning",
                    f"Sensor temperature {temp_c} C >= 45 C (Astro dark-current cooling threshold)",
                    f"Observed CMOS temperature {temp_c} C. Astro & Macro Lab automatically doubles Bulb cooling gaps at >= 45 C to suppress dark-current noise.",
                    "Open the flip LCD for airflow, increase cooling gaps between long Bulb frames, or pause until sensor drops below 45 C.",
                    evidence={"cmos_temp_c": temp_c, "threshold_c": 45, "gap_doubled": "GAP*2" in text or "thermal_extended" in text},
                    source=label,
                    module="astro_macro_lab_c2_v1",
                )
        if "ASTRO_ERR_LENS_SWAP" in text:
            self._add_finding(
                "ASTRO_LENS_SWAP_GUARD",
                "warning",
                "Astro/Macro focus stack aborted by lens-swap safety guard (ASTRO_ERR_LENS_SWAP = 8)",
                "Lens ID changed or disconnected mid-stack; astro_macro_lab safely aborted and restored Silent E-Shutter & original AF mode.",
                "Re-seat the E-mount lens, verify stable contacts, re-mark Near A / Far B points, and restart the focus stack.",
                evidence={"err_code": 8, "err_name": "ASTRO_ERR_LENS_SWAP"},
                source=label,
                module="astro_macro_lab_c2_v1",
            )

        # 8. Explicit DMYL yield / DMM contention mentions in logs
        m_dmyl = re.search(
            r"DMYL.*?yield_releases\s*=\s*(\d+).*?persistent_hits\s*=\s*(\d+)", text, re.IGNORECASE
        )
        if m_dmyl:
            self.metrics["dmyl"] = {
                "yield_releases": int(m_dmyl.group(1)),
                "persistent_hits": int(m_dmyl.group(2)),
            }
        m_ysk = re.search(r"\bdmm_yield_skips\s*=\s*(\d+)", text)
        if m_ysk and int(m_ysk.group(1)) > 0:
            self._dmm_contention_signals.append(
                {"module": "scope_dmm_yield", "source": label, "dmm_yield_skips": int(m_ysk.group(1))}
            )

    def _inspect_module_section(self, design: str | None, label: str, text: str) -> None:
        dw = parse_dw_words(text)
        m_verd = re.search(r"==\s+level\s+36\s+verdict:\s*([A-Z ]+?)(?::|\r?\n|$)", text)
        verdict = m_verd.group(1).strip() if m_verd else None

        if design:
            entry = self.modules.setdefault(design, {})
            if verdict:
                entry["verdict"] = verdict
            if dw:
                entry["dw_count"] = len(dw)

        if design in ("cineei_cp_c2_v1", "cineei_ui_c2_v4"):
            if verdict == "APPLIED":
                self._cineei_mod_applied = True
            elif verdict in ("READY", "NOT READY"):
                self._cineei_mod_stock_or_absent = True

        # Signature #13: Fail-closed loader preflight site/guard mismatch ("holds neither set of bytes; nothing is written", "!! ... guard ...")
        self._analyze_preflight_refusals(design, label, text)

        # Dispatch module-specific analyzers
        if design in ("cp_wake_heal_c2_v1", "cp_wake_heal_pal_c2_v1") or (
            "icache_fn_rb" in text or "l16_spans_wrote" in text
        ):
            self._analyze_wake_heal(design or "cp_wake_heal_c2_v1", label, text, dw)

        if design == "film_rolls_c2_v1" or "FILM_ERR_PREFLIGHT" in text:
            self._analyze_film_rolls(label, text, dw)

        if design in ("og_menu_c2_v1", "og_menu_pal_c2_v1"):
            self._analyze_og_menu(design, label, dw)

        if design == "xpan_stills_c2_v1":
            self._analyze_xpan_stills(label, dw)

        if design == "scope_osd_c2_v1" or "scope telemetry:" in text or "scope prc:" in text:
            self._analyze_scope_osd(label, text, dw)

        if design == "film_fx_live_c2_v1" or "film_fx_live:" in text:
            self._analyze_film_fx_live(label, text, dw)

        if design == "astro_macro_lab_c2_v1" or "astro state:" in text:
            self._analyze_astro_macro(label, text, dw)

        if design == "digital_slate_c2_v1" or "slate state:" in text:
            self._analyze_digital_slate(label, text, dw)

    def _analyze_preflight_refusals(self, design: str | None, label: str, text: str) -> None:
        """Signature #13: Detect fail-closed loader preflight site/guard mismatches across all CT6 levels."""
        site_or_guard_re = re.compile(
            r"^!!\s+([a-z0-9_]+\s+(?:site|guard))\s+(0x[0-9a-fA-F]+)\s*:\s*([^\r\n]+)",
            re.IGNORECASE,
        )
        pb_refused_re = re.compile(
            r"^!!\s+refused:\s*bad\s+kind=(\d+)\s+at=(0x[0-9a-fA-F]+)\s*;\s*nothing is written",
            re.IGNORECASE,
        )
        generic_re = re.compile(
            r"^!!\s+([^\r\n]*(?:holds neither (?:set of|the stock nor the new) bytes;\s*nothing is written|\bguard\b[^\r\n]*))",
            re.IGNORECASE,
        )

        mod_name = design or _detect_design_from_content(label, text) or "unknown_module"
        recorded_matches: list[dict[str, Any]] = []

        for raw_line in text.splitlines():
            line = raw_line.strip()
            if not line.startswith("!!"):
                continue

            target_region: str | None = None
            site_offset: str | None = None
            reason: str | None = None

            m_sg = site_or_guard_re.match(line)
            if m_sg:
                target_region = m_sg.group(1).strip().lower()
                site_offset = m_sg.group(2).strip().lower()
                reason = m_sg.group(3).strip()
            else:
                m_pb = pb_refused_re.match(line)
                if m_pb:
                    target_region = f"pb_site(kind={m_pb.group(1)})"
                    site_offset = m_pb.group(2).strip().lower()
                    reason = f"refused: bad kind={m_pb.group(1)}; nothing is written"
                else:
                    m_gen = generic_re.match(line)
                    if m_gen:
                        reason = m_gen.group(1).strip()
                        m_hex = _HEX_WORD_RE.search(reason)
                        site_offset = m_hex.group(0).lower() if m_hex else None
                        target_region = "guard" if "guard" in reason.lower() else "site"

            if reason is None:
                continue

            nothing_written = "nothing is written" in line.lower()
            off_int = _safe_int(site_offset)
            is_av_page0 = bool(
                target_region
                and target_region.startswith("av")
                and off_int is not None
                and 0 <= off_int < 0x1000
            )

            entry = self.modules.setdefault(mod_name, {})
            entry["preflight_failed"] = True
            if site_offset:
                entry["failed_site"] = site_offset

            if is_av_page0:
                remediation = (
                    "Zero bytes were written (fail-closed safety guard protected the camera). "
                    f"av-cam.bin Page 0 ({site_offset}) is overwritten at boot by liro.ko's live runtime "
                    "Function Table (0x01ec..0x0883). Update to the Wave 28+ relocated build "
                    "(code cave 0x089020 / BTAB mailbox 0x46bf00), cold-boot via 10-15s battery pull, "
                    "and re-apply cleanly from STILLS mode."
                )
            else:
                remediation = (
                    "Zero bytes were written (fail-closed safety guard protected the camera). "
                    "Verify the camera is ILCE-7CM2 Firmware Ver. 2.01, check that no conflicting patch "
                    "or runtime state modified the target site, pull battery 10-15s for a clean cold boot "
                    "into STILLS mode, and retry."
                )

            loc_desc = f"{target_region} {site_offset}" if site_offset else (target_region or "site")
            evidence = {
                "module": mod_name,
                "target_region": target_region,
                "site_offset": site_offset,
                "reason": reason,
                "nothing_written": nothing_written,
                "avcam_page0_liro_conflict": is_av_page0,
                "raw_line": line[:200],
            }
            recorded_matches.append(evidence)
            self._add_finding(
                "PREFLIGHT_SITE_MISMATCH",
                "critical",
                f"Preflight site/guard mismatch in {mod_name} at {loc_desc} (nothing written)",
                f"Loader for '{mod_name}' aborted fail-closed at {loc_desc}: {reason}",
                remediation,
                evidence=evidence,
                source=label,
                module=mod_name,
                dedup_tag=f"{mod_name}:{site_offset or target_region}:{label}",
            )

        if recorded_matches:
            existing = self.metrics.setdefault("preflight_mismatches", [])
            existing.extend(recorded_matches)

    def _analyze_wake_heal(self, design: str, label: str, text: str, dw: dict[int, int]) -> None:
        is_pal = "pal" in design.lower()
        # Extract either from dw[] words (L36 raw dump) or explicit key=val lines
        kv = dict(_KV_INT_RE.findall(text))

        def get_field(idx: int, name: str) -> int | None:
            if idx in dw:
                return dw[idx]
            if name in kv:
                return _safe_int(kv[name])
            return None

        ticks = get_field(0, "ticks")
        wake_triggers = get_field(1, "wake_triggers")
        heal_ok_cnt = get_field(5, "heal_ok_cnt")
        heal_fail_cnt = get_field(6, "heal_fail_cnt")
        last_err = get_field(7, "last_err")
        heal_pending = get_field(8, "heal_pending")
        icache_receipt = get_field(10, "icache_receipt")
        last_heal_ms = get_field(18, "last_heal_ms")
        l16_spans_wrote = get_field(26, "l16_spans_wrote")
        icache_step = get_field(40, "icache_step")
        icache_fn_rb = get_field(44, "icache_fn_rb")
        icache_stub_rb = get_field(47, "icache_stub_rb")
        dmm_used = get_field(80, "dmm_used")
        dmm_final_rb = get_field(94, "dmm_final_rb")
        dmm_success = get_field(96, "dmm_success")

        if all(v is None for v in (ticks, wake_triggers, heal_ok_cnt, heal_fail_cnt, last_heal_ms, l16_spans_wrote, icache_fn_rb, dmm_success)):
            return

        summary_data = {
            "family": "PAL" if is_pal else "NTSC",
            "ticks": ticks,
            "wake_triggers": wake_triggers,
            "heal_ok_cnt": heal_ok_cnt,
            "heal_fail_cnt": heal_fail_cnt,
            "last_err": last_err,
            "last_err_name": WH_ERR_NAMES.get(last_err, f"WH_ERR_UNKNOWN({last_err})") if last_err is not None else None,
            "heal_pending": heal_pending,
            "last_heal_ms": last_heal_ms,
            "l16_spans_wrote": l16_spans_wrote,
            "icache_step": icache_step,
            "icache_receipt": icache_receipt,
            "icache_stub_rb": icache_stub_rb,
            "icache_fn_rb": f"0x{icache_fn_rb:08x}" if icache_fn_rb is not None else None,
            "dmm_used": dmm_used,
            "dmm_success": dmm_success,
            "dmm_final_rb": f"0x{dmm_final_rb:08x}" if dmm_final_rb is not None else None,
        }
        self.metrics["wake_heal"] = summary_data

        issues: list[str] = []
        severity = "ok"

        if heal_fail_cnt is not None and heal_fail_cnt > 0:
            err_name = WH_ERR_NAMES.get(last_err or 0, f"WH_ERR({last_err})")
            issues.append(f"heal_fail_cnt={heal_fail_cnt} (last_err={last_err}: {err_name})")
            severity = "critical"

        if last_err is not None and last_err != 0:
            err_name = WH_ERR_NAMES.get(last_err, f"WH_ERR({last_err})")
            if f"last_err={last_err}" not in " ".join(issues):
                issues.append(f"last_err={last_err} ({err_name})")
            severity = "critical"

        healed = (heal_ok_cnt or 0) > 0 or (wake_triggers or 0) > 0 or (l16_spans_wrote or 0) > 0

        if healed:
            if icache_fn_rb is not None and icache_fn_rb != 0x00BEF5C3:
                issues.append(f"icache_fn_rb=0x{icache_fn_rb:08x} != 0x00bef5c3 (stock UIPC callback not restored!)")
                severity = "critical"
            if dmm_success is not None and dmm_success != 1:
                issues.append(f"dmm_success={dmm_success} != 1 (CP-side SenSlave WR DMM copy did not succeed)")
                severity = "critical"
            if not is_pal and l16_spans_wrote is not None and l16_spans_wrote != 92:
                issues.append(f"l16_spans_wrote={l16_spans_wrote} != 92 (expected 92 NTSC L16 spans)")
                severity = "critical" if l16_spans_wrote == 0 else ("warning" if severity != "critical" else severity)
            if last_heal_ms is not None and last_heal_ms > 2500:
                issues.append(f"slow wake-heal duration: {last_heal_ms} ms (> 2500 ms)")
                if severity == "ok":
                    severity = "warning"

        if issues:
            remed = (
                "Cold-boot via 10-15s battery pull and re-apply the latest Wave 23A+ Flagship suite "
                "(with CP-side SenSlave WR DMM v2 Wake-Heal). Avoid waking while Movie recording is active."
            )
            if last_err == 16:
                remed = (
                    "WH_ERR_ICACHE_FLUSH (16) indicates an older pre-DMM-v2 Wake-Heal binary or blocked UIPC callback. "
                    "Upgrade to the current Wave 23A+ Wake-Heal binary (CP-side SenSlave WR DMM copy)."
                )
            self._add_finding(
                "WAKE_HEAL_FAILURE",
                severity,
                "Wake-Heal health check FAILED",
                "Suspend-to-RAM CP Wake-Heal reported anomalies: " + "; ".join(issues) + ".",
                remed,
                evidence=summary_data,
                source=label,
                module=design,
            )
        elif heal_pending == 1:
            self._add_finding(
                "WAKE_HEAL_PENDING",
                "info",
                "Wake-Heal armed & waiting for STILLS mode",
                "CP woke cleanly while the camera was not in STILLS mode (heal_pending=1); Wake-Heal safely deferred writes.",
                "Turn the mode dial to STILLS (standby) for ~1 second so Wake-Heal can automatically restore CP patches.",
                evidence=summary_data,
                source=label,
                module=design,
            )
        elif healed:
            self._add_finding(
                "WAKE_HEAL_HEALTHY",
                "ok",
                f"Wake-Heal silicon-healthy ({last_heal_ms} ms, {l16_spans_wrote} spans, DMM v2 OK)",
                (
                    f"Suspend-to-RAM CP Wake-Heal succeeded cleanly: heal_ok={heal_ok_cnt}, fail=0, "
                    f"last_heal_ms={last_heal_ms} ms, l16_spans_wrote={l16_spans_wrote}, "
                    f"dmm_success={dmm_success}, icache_fn_rb=0x{(icache_fn_rb or 0):08x}."
                ),
                "No action required — Wake-Heal is functioning nominally.",
                evidence=summary_data,
                source=label,
                module=design,
            )

    def _analyze_film_rolls(self, label: str, text: str, dw: dict[int, int]) -> None:
        err = dw.get(6)
        dw15 = dw.get(15)
        if err is None:
            m = re.search(r"FILM_ERR_PREFLIGHT.*?0x([eE][0-9a-fA-F]{7})", text)
            if m:
                err = 8
                dw15 = int(m.group(1), 16)
        if err is None or err == 0:
            return

        err_name = FILM_ERR_NAMES.get(err, f"FILM_ERR_UNKNOWN({err})")
        if err == 8:
            pf = decode_film_preflight_diag(dw15) if dw15 is not None else None
            if pf:
                desc = (
                    f"Film Rolls preflight refused safely (err=8, {err_name}) at region #{pf['region_index']} "
                    f"'{pf['region_name']}' ({pf['region_base']} {pf['diff_offset']} -> CP {pf['cp_va']}); "
                    f"pass0_cand={pf['pass0_cand']} ({pf['pass0_cand_name']}), got_byte={pf['got_byte']}, "
                    f"pp_zero={pf['pp_zero']}, exp_nonzero={pf['exp_nonzero']}."
                )
            else:
                desc = f"Film Rolls preflight refused safely (err=8, {err_name}); dw[15]=0x{(dw15 or 0):08x}."
            self._add_finding(
                "FILM_ROLLS_PREFLIGHT_FAIL",
                "warning",
                "Film Rolls preflight mismatch (FILM_ERR_PREFLIGHT = 8)",
                desc,
                (
                    "Zero CP bytes were modified (fail-closed safety guard). Switch Film Roll back to Stock Sony, "
                    "or pull battery 10-15s and re-apply cleanly from STILLS mode if CP ISP tables were modified by another tool."
                ),
                evidence={"err": err, "err_name": err_name, "preflight": pf},
                source=label,
                module="film_rolls_c2_v1",
            )
        elif err == 6:
            self._add_finding(
                "FILM_ROLLS_REC_BLOCKED",
                "info",
                "Film Rolls switch blocked during recording (FILM_ERR_RECORDING = 6)",
                "Film Rolls safely refused to mutate CP ISP LUT banks while Movie recording was active.",
                "Stop recording first, then select your Film Roll.",
                evidence={"err": err, "err_name": err_name},
                source=label,
                module="film_rolls_c2_v1",
            )
        else:
            self._add_finding(
                "FILM_ROLLS_ERROR",
                "warning",
                f"Film Rolls reported error {err} ({err_name})",
                f"film_rolls_c2_v1 dw[6]={err} ({err_name}).",
                "Ensure camera is out of Playback/Recording and retry; if DMA/alloc persists, check DMM contention.",
                evidence={"err": err, "err_name": err_name},
                source=label,
                module="film_rolls_c2_v1",
            )

    def _analyze_og_menu(self, design: str, label: str, dw: dict[int, int]) -> None:
        err = dw.get(6)
        dmm_fail = dw.get(13, 0)
        dmm_retry = dw.get(12, 0)
        if dmm_fail > 0 or dmm_retry >= 5:
            self._dmm_contention_signals.append(
                {"module": design, "source": label, "dmm_retry": dmm_retry, "dmm_fail": dmm_fail}
            )
        if err == 19:
            self._add_finding(
                "OG_CP_RELOADED",
                "warning",
                "Open Gate detected CP cold-reload after wake (OG_ERR_CP_RELOADED = 19)",
                f"{design} dw[6]=19 (OG_ERR_CP_RELOADED): CP lost volatile RAM patches after sleep/power-off and self-healed to Off (16:9).",
                "Enable Suspend-to-RAM CP Wake-Heal (default ON in Flagship) or re-apply the suite over USB from STILLS mode.",
                evidence={"err_code": 19, "err_name": OG_ERR_NAMES[19]},
                source=label,
                module=design,
            )
        elif err is not None and err != 0:
            err_name = OG_ERR_NAMES.get(err, f"OG_ERR_UNKNOWN({err})")
            sev = "info" if err == 1 else "warning"
            remed = (
                "Turn the mode dial to STILLS before switching Open Gate modes."
                if err == 1
                else "Check that no conflicting CP module is loaded; cold-boot via 10-15s battery pull and re-apply cleanly."
            )
            self._add_finding(
                "OG_MENU_ERROR",
                sev,
                f"Open Gate switcher reported {err_name} (err={err})",
                f"{design} dw[6]={err} ({err_name}).",
                remed,
                evidence={"err_code": err, "err_name": err_name},
                source=label,
                module=design,
            )

    def _analyze_xpan_stills(self, label: str, dw: dict[int, int]) -> None:
        err = dw.get(6)
        dmm_fail = dw.get(13, 0)
        dmm_retry = dw.get(12, 0)
        if dmm_fail > 0 or dmm_retry >= 5:
            self._dmm_contention_signals.append(
                {"module": "xpan_stills_c2_v1", "source": label, "dmm_retry": dmm_retry, "dmm_fail": dmm_fail}
            )
        if err == 12:
            self._add_finding(
                "XPAN_CP_RELOADED",
                "warning",
                "Pano Crop detected CP cold-reload after wake (XPAN_ERR_CP_RELOADED = 12)",
                "xpan_stills_c2_v1 dw[6]=12 (XPAN_ERR_CP_RELOADED): CP lost volatile RAM patches after sleep and self-healed to Off.",
                "Enable Suspend-to-RAM CP Wake-Heal or re-apply the suite over USB from STILLS mode.",
                evidence={"err_code": 12, "err_name": XPAN_ERR_NAMES[12]},
                source=label,
                module="xpan_stills_c2_v1",
            )

    def _analyze_scope_osd(self, label: str, text: str, dw: dict[int, int]) -> None:
        t_kv = _parse_kv_line(text, "scope telemetry:")
        w_kv = _parse_kv_line(text, "scope worker:")
        d_kv = _parse_kv_line(text, "scope diag:")
        p_kv = _parse_kv_line(text, "scope prc:")
        all_kv = dict(_KV_INT_RE.findall(text))

        mode = _safe_int(t_kv.get("mode"), dw.get(6, dw.get(3)))
        worker = _safe_int(t_kv.get("worker"), dw.get(8))
        cap = _safe_int(w_kv.get("cap"), dw.get(20))
        blit = _safe_int(w_kv.get("blit"), dw.get(21))
        dma_err = _safe_int(w_kv.get("dma_err"), dw.get(22))
        dmm_ok = _safe_int(w_kv.get("dmm_ok"), dw.get(36))
        dmm_fail = _safe_int(w_kv.get("dmm_fail"), dw.get(37))
        ob_fail = _safe_int(d_kv.get("ob_fail"), dw.get(44))
        src_kind = _safe_int(p_kv.get("src"), dw.get(53))
        cfail = _safe_int(p_kv.get("cfail"), dw.get(61))
        wipes = _safe_int(p_kv.get("wipes"), dw.get(62))
        tier_a_active = _safe_int(all_kv.get("tier_a_active"))
        tier_a_embed_blocks = _safe_int(all_kv.get("tier_a_embed_blocks"))
        dmm_fast = _safe_int(all_kv.get("dmm_fast_used"))
        dmm_fb = _safe_int(all_kv.get("dmm_fallback_used"))
        dup_skips = _safe_int(all_kv.get("dup_prc_skips"))

        if all(v is None for v in (mode, cap, src_kind, tier_a_active, dmm_fast, dmm_fb, dmm_fail)):
            return

        scope_info = {
            "mode": mode,
            "mode_name": SCOPE_MODE_NAMES.get(mode, f"mode={mode}") if mode is not None else None,
            "worker_state": worker,
            "src_kind": src_kind,
            "src_name": SCOPE_SRC_NAMES.get(src_kind, f"src={src_kind}") if src_kind is not None else None,
            "frames_captured": cap,
            "frames_blitted": blit,
            "dma_errors": dma_err,
            "dmm_ok": dmm_ok,
            "dmm_fail": dmm_fail,
            "dmm_fast_used": dmm_fast,
            "dmm_fallback_used": dmm_fb,
            "dup_prc_skips": dup_skips,
            "tier_a_active": tier_a_active,
            "tier_a_embed_blocks": tier_a_embed_blocks,
            "offbmp_fail_reason": ob_fail,
            "consec_fail": cfail,
            "stale_wipes": wipes,
        }
        self.metrics["scope_osd"] = scope_info

        if (dmm_fail or 0) > 0 or (dmm_fb or 0) > 0:
            self._dmm_contention_signals.append(
                {
                    "module": "scope_osd_c2_v1",
                    "source": label,
                    "dmm_fail": dmm_fail or 0,
                    "dmm_fallback_used": dmm_fb or 0,
                    "dmm_fast_used": dmm_fast or 0,
                }
            )

        if ob_fail is not None and ob_fail != 0:
            reason = SCOPE_OFFBMP_FAIL_NAMES.get(ob_fail, f"code={ob_fail}")
            self._add_finding(
                "SCOPE_OSD_OFFBMP_FAIL",
                "warning",
                f"Cinema Scopes OffBitmap blit failure ({reason})",
                f"scope_osd reported offbmp_fail_reason={ob_fail} ({reason}); live scopes could not draw onto the display buffer.",
                "Exit Menus/Playback to LiveView and ensure DISP is not set to Monitor Off; if persistent, verify Ver. 2.01 libObj.so.",
                evidence=scope_info,
                source=label,
                module="scope_osd_c2_v1",
            )

        if (tier_a_embed_blocks or 0) > 0:
            self._add_finding(
                "SCOPE_TIER_A_EMBED_LUT_BLOCK",
                "warning",
                "Zero-DMA Tier-A 60 fps Hardware Scopes blocked by Embed LUT File = ON",
                (
                    f"scope_osd blocked Tier-A hardware IPSX MLUT scopes {tier_a_embed_blocks} time(s) because "
                    "Embed LUT File = On (protecting recorded clips from baking False Color/EL Zone into the file) "
                    "and fell back to Tier-B software DMA scopes."
                ),
                "Set MENU -> Shooting -> Image Quality/Rec -> Log Shooting Setting -> Embed LUT File = Off to unlock 0-DMA 60 fps Tier-A hardware scopes.",
                evidence=scope_info,
                source=label,
                module="scope_osd_c2_v1",
            )

        if mode is not None and mode > 0:
            if src_kind == 0 and (tier_a_active or 0) == 0 and (cap or 0) == 0:
                self._add_finding(
                    "SCOPE_OSD_NO_PRC_SOURCE",
                    "warning",
                    f"Cinema Scopes ({SCOPE_MODE_NAMES.get(mode, mode)}) has no active PRC/VPH video source",
                    "Scope mode is active but src_kind=0 (NONE) and frames_captured=0 (no live YUV buffer available).",
                    "Switch to active Stills or Movie LiveView (exit Menus/Playback) and ensure camera is not in sleep/standby.",
                    evidence=scope_info,
                    source=label,
                    module="scope_osd_c2_v1",
                )
            elif (dma_err or 0) > 0 or (cfail or 0) >= 3:
                self._add_finding(
                    "SCOPE_OSD_DMA_INSTABILITY",
                    "warning",
                    "Cinema Scopes reported DMA errors or stale-frame wipes",
                    f"scope_osd logged dma_errors={dma_err}, consec_fail={cfail}, stale_wipes={wipes} (src={SCOPE_SRC_NAMES.get(src_kind or 0, src_kind)}).",
                    "Check for DMM unit 0x192 contention with peer modules or wake-heal; turn Scopes Off -> On or cold-boot if persistent.",
                    evidence=scope_info,
                    source=label,
                    module="scope_osd_c2_v1",
                )
            elif (tier_a_active or 0) == 1:
                self._add_finding(
                    "SCOPE_OSD_HEALTHY",
                    "ok",
                    f"Cinema Scopes running on Tier-A 60 fps Hardware MLUT ({SCOPE_MODE_NAMES.get(mode, mode)})",
                    "Zero-DMA Tier-A BIONZ XR IPSX hardware scope pipeline active with static legend only.",
                    "No action required.",
                    evidence=scope_info,
                    source=label,
                    module="scope_osd_c2_v1",
                )
            elif (cap or 0) > 0 and (dmm_fb or 0) == 0 and (dmm_fail or 0) == 0:
                self._add_finding(
                    "SCOPE_OSD_HEALTHY",
                    "ok",
                    f"Cinema Scopes healthy on Tier-B fast path ({SCOPE_SRC_NAMES.get(src_kind or 0, '?')}, cap={cap})",
                    (
                        f"Mode={SCOPE_MODE_NAMES.get(mode, mode)}, src={SCOPE_SRC_NAMES.get(src_kind or 0, '?')}, "
                        f"captured={cap}, blitted={blit}, dup_skips={dup_skips}, dmm_fast={dmm_fast}, dmm_fail=0."
                    ),
                    "No action required.",
                    evidence=scope_info,
                    source=label,
                    module="scope_osd_c2_v1",
                )

    def _analyze_film_fx_live(self, label: str, text: str, dw: dict[int, int]) -> None:
        kv = _parse_kv_line(text, "film_fx_live:")
        all_kv = dict(_KV_INT_RE.findall(text))
        err = dw.get(6, _safe_int(all_kv.get("ffx_err")))
        worker = dw.get(8, _safe_int(all_kv.get("worker")))
        preset = _safe_int(kv.get("preset"), dw.get(9))
        cap = _safe_int(kv.get("cap"), dw.get(13))
        blit = _safe_int(kv.get("blit"), dw.get(14))
        dup = _safe_int(kv.get("dup"), dw.get(15))
        scope_yields = _safe_int(kv.get("yield"), dw.get(16))
        dmm60k = _safe_int(kv.get("dmm60k"), dw.get(18))
        dmm4k = _safe_int(kv.get("dmm4k"), dw.get(19))
        dmm_fail = _safe_int(all_kv.get("dmm_fail"), 0)

        if all(v is None for v in (err, preset, cap, dmm60k, dmm4k)):
            return

        info = {
            "err": err,
            "err_name": FFX_ERR_NAMES.get(err, f"FFX_ERR({err})") if err is not None else None,
            "worker_state": worker,
            "preset": preset,
            "preset_name": FFX_PRESET_NAMES.get(preset, f"preset={preset}") if preset is not None else None,
            "frames_captured": cap,
            "frames_blitted": blit,
            "dup_skips": dup,
            "scope_yields": scope_yields,
            "dmm_fast_60k": dmm60k,
            "dmm_fallback_4k": dmm4k,
            "dmm_fail": dmm_fail,
        }
        self.metrics["film_fx_live"] = info

        if (dmm4k or 0) > 0 or (dmm_fail or 0) > 0 or err == 4:
            self._dmm_contention_signals.append(
                {
                    "module": "film_fx_live_c2_v1",
                    "source": label,
                    "dmm_fallback_used": dmm4k or 0,
                    "dmm_fast_used": dmm60k or 0,
                    "dmm_fail": dmm_fail or (1 if err == 4 else 0),
                }
            )

        if err is not None and err != 0:
            err_name = FFX_ERR_NAMES.get(err, f"FFX_ERR({err})")
            remed_map = {
                2: "Lazy 1.5 MB anonymous scratch mmap failed (low AP memory). Turn off unused heavy overlays or reboot camera cleanly.",
                3: "Background NEON worker thread failed to spawn. Toggle Live Film FX Off -> On or cold-boot via battery pull.",
                4: "Ephemeral DMM allocation failed (unit 0x192 contention). Disable full-field Scopes OSD or re-try in LiveView standby.",
            }
            self._add_finding(
                "FILM_FX_LIVE_ERROR",
                "warning" if err != 2 else "critical",
                f"Live Film FX error: {err_name} (err={err})",
                f"film_fx_live_c2_v1 reported {err_name} while preset={FFX_PRESET_NAMES.get(preset or 0, preset)}.",
                remed_map.get(err, "Toggle Live Film FX Off -> On or re-apply suite cleanly."),
                evidence=info,
                source=label,
                module="film_fx_live_c2_v1",
            )
        elif (preset or 0) > 0 and (scope_yields or 0) > 0 and (blit or 0) == 0:
            self._add_finding(
                "FILM_FX_MUTUAL_EXCLUSION",
                "info",
                "Live Film FX yielded to Full-Field Cinema Scopes (mutual exclusion active)",
                (
                    f"Live Film FX preset '{FFX_PRESET_NAMES.get(preset or 0, preset)}' recorded "
                    f"scope_yields={scope_yields} with 0 blits because a full-field Cinema Scope (False Color / EL Zone / IRE / Astro Red) is active."
                ),
                "Set Cinema Scopes to Off (or a compact corner scope like Waveform/Vectorscope) to view Live Halation & 35mm Grain.",
                evidence=info,
                source=label,
                module="film_fx_live_c2_v1",
            )
        elif (preset or 0) > 0 and (cap or 0) > 0 and (dmm4k or 0) == 0:
            self._add_finding(
                "FILM_FX_LIVE_HEALTHY",
                "ok",
                f"Live Film FX healthy ({FFX_PRESET_NAMES.get(preset or 0, preset)}, 60KB fast DMM)",
                f"Captured {cap} frames, blitted {blit}, dup_skips={dup}, scope_yields={scope_yields}, dmm_fast={dmm60k}, dmm_fb=0.",
                "No action required.",
                evidence=info,
                source=label,
                module="film_fx_live_c2_v1",
            )

    def _analyze_astro_macro(self, label: str, text: str, dw: dict[int, int]) -> None:
        kv = _parse_kv_line(text, "astro state:")
        err = dw.get(6)
        mode = _safe_int(kv.get("mode"), dw.get(10))
        bulb_ok = _safe_int(kv.get("bulb_ok"), dw.get(13))
        bulb_abort = dw.get(14)
        stack_ok = _safe_int(kv.get("stack_ok"), dw.get(15))
        stack_abort = dw.get(16)
        hfr_cnt = _safe_int(kv.get("hfr_cnt"), dw.get(17))
        hud = _safe_int(kv.get("hud"), dw.get(18))

        if all(v is None for v in (err, mode, bulb_ok, stack_ok, hfr_cnt)):
            return

        info = {
            "err": err,
            "err_name": ASTRO_ERR_NAMES.get(err, f"ASTRO_ERR({err})") if err is not None else None,
            "active_mode": mode,
            "mode_name": ASTRO_MODE_NAMES.get(mode, f"mode={mode}") if mode is not None else None,
            "bulb_done": bulb_ok,
            "bulb_aborts": bulb_abort,
            "stack_done": stack_ok,
            "stack_aborts": stack_abort,
            "hfr_samples": hfr_cnt,
            "hud_renders": hud,
        }
        self.metrics["astro_macro_lab"] = info

        if err == 8:
            self._add_finding(
                "ASTRO_LENS_SWAP_GUARD",
                "warning",
                "Astro/Macro focus stack aborted by lens-swap safety guard (ASTRO_ERR_LENS_SWAP = 8)",
                "Lens ID changed or contact dropped during automated A->B focus stack; shutter/AF modes were safely restored.",
                "Re-seat the lens cleanly, verify electronic contacts, set Near A & Far B marks again, and restart the stack.",
                evidence=info,
                source=label,
                module="astro_macro_lab_c2_v1",
            )
        elif err == 3:
            self._add_finding(
                "ASTRO_NOT_BULB",
                "info",
                "Bulb Intervalometer requires Manual mode + BULB shutter (ASTRO_ERR_NOT_BULB = 3)",
                "Bulb intervalometer refused safely because the shutter dial was not set to BULB.",
                "Switch mode dial to M (Stills), rotate shutter speed past 30\" until BULB appears, then start Bulb Intervalometer.",
                evidence=info,
                source=label,
                module="astro_macro_lab_c2_v1",
            )
        elif err is not None and err != 0:
            err_name = ASTRO_ERR_NAMES.get(err, f"ASTRO_ERR({err})")
            self._add_finding(
                "ASTRO_MACRO_ERROR",
                "warning" if err in (7, 9, 10) else "info",
                f"Astro & Macro Lab reported {err_name} (err={err})",
                f"astro_macro_lab_c2_v1 dw[6]={err} ({err_name}), bulb_aborts={bulb_abort}, stack_aborts={stack_abort}.",
                "Ensure Stills mode, mounted electronic lens (for Focus Stack), and standby (not recording) before retrying.",
                evidence=info,
                source=label,
                module="astro_macro_lab_c2_v1",
            )

    def _analyze_digital_slate(self, label: str, text: str, dw: dict[int, int]) -> None:
        kv = _parse_kv_line(text, "slate state:")
        all_kv = dict(_KV_INT_RE.findall(text))
        err = dw.get(6)
        json_ok = _safe_int(kv.get("json_ok"), dw.get(18))
        json_fail = _safe_int(kv.get("json_fail"), dw.get(19))
        io_errno = dw.get(28, _safe_int(all_kv.get("last_io_errno"), 0))
        bench_fail = dw.get(32, _safe_int(all_kv.get("bench_fail"), 0))
        bench_mb_s = dw.get(33, _safe_int(all_kv.get("bench_mb_s")))
        bench_mbps = dw.get(34, _safe_int(all_kv.get("bench_mbps")))

        self.metrics["digital_slate"] = {
            "err": err,
            "json_ok": json_ok,
            "json_fail": json_fail,
            "last_io_errno": io_errno,
            "bench_fail": bench_fail,
            "bench_mb_s": bench_mb_s,
            "bench_mbps": bench_mbps,
        }

        if (json_fail or 0) > 0:
            self._add_finding(
                "DIGITAL_SLATE_JSON_IO_FAIL",
                "warning",
                f"Digital Slate JSON sidecar write failed ({json_fail} failure(s), errno={io_errno})",
                f"digital_slate_c2_v1 failed to write /mnt/sd/PRIVATE/CINEMALAB/*_SLATE.JSON (json_ok={json_ok}, json_fail={json_fail}, errno={io_errno}).",
                "Check that the SD card is inserted, unlocked (write-protect switch OFF), and has free space; never pull card during REC stop.",
                evidence=self.metrics["digital_slate"],
                source=label,
                module="digital_slate_c2_v1",
            )

        if bench_mb_s is not None and bench_mb_s > 0:
            self._evaluate_sd_benchmark(
                label,
                bench_mb_s,
                bench_mbps if (bench_mbps is not None and bench_mbps > 0) else bench_mb_s * 8,
                json_ok=json_ok,
                json_fail=json_fail,
                bench_fail=bench_fail or 0,
                io_errno=io_errno or 0,
            )
        elif (bench_fail or 0) > 0:
            self._add_finding(
                "DIGITAL_SLATE_SD_BENCH_FAIL",
                "warning",
                f"SD Card write benchmark failed ({bench_fail} failure(s), errno={io_errno})",
                "Digital Slate 8 MB sequential SD write benchmark could not complete cleanly.",
                "Verify SD card lock tab is OFF, card is formatted in-camera, and >= 16 MB free space is available.",
                evidence=self.metrics["digital_slate"],
                source=label,
                module="digital_slate_c2_v1",
            )

    def _evaluate_sd_benchmark(
        self,
        label: str,
        mb_s: int,
        mbps: int,
        json_ok: int | None,
        json_fail: int | None,
        bench_fail: int,
        io_errno: int,
    ) -> None:
        if mb_s >= 90:
            tier = "V90-class (>= 90 MB/s)"
            sev = "ok"
            summary = f"SD sequential write {mb_s} MB/s ({mbps} Mbps) — {tier}: clears ALL modes incl. 5.7K/6.9K 300M & XAVC S-I 600M."
            remed = "No action required — SD card sustains every Cinema Lab bitrate."
        elif mb_s >= 60:
            tier = "V60-class (60-89 MB/s)"
            sev = "ok"
            summary = f"SD sequential write {mb_s} MB/s ({mbps} Mbps) — {tier}: clears 5.7K/6.9K 300M & 4K Pro 280M (V90 required only for XAVC S-I 600M)."
            remed = "Use V90 media only if shooting All-Intra XAVC S-I 4K 60p (600 Mbps)."
        elif mb_s >= 30:
            tier = "V30-class (30-59 MB/s)"
            sev = "warning"
            summary = f"SD sequential write {mb_s} MB/s ({mbps} Mbps) — {tier}: OK for 4K 100M/200M & 190M Open Gate, but BELOW headroom for 5.7K/6.9K 300M!"
            remed = "Upgrade to a UHS-II V60 or V90 SD card for 5.7K/6.9K 300 Mbps Open Gate & 4K Pro 280 Mbps recording."
        else:
            tier = "Sub-V30 SLOW CARD (< 30 MB/s)"
            sev = "critical"
            summary = f"SD sequential write {mb_s} MB/s ({mbps} Mbps) — {tier}: insufficient for 200M/280M/300M Cinema Lab recording!"
            remed = "Replace SD card with a genuine UHS-II V60/V90 card (e.g., Sony TOUGH / ProGrade V90) before recording high-bitrate video."

        self.metrics["sd_benchmark"] = {
            "mb_s": mb_s,
            "mbps": mbps,
            "tier": tier,
            "json_ok": json_ok,
            "json_fail": json_fail,
            "bench_fail": bench_fail,
            "last_io_errno": io_errno,
        }
        self._add_finding(
            "DIGITAL_SLATE_SD_BENCH",
            sev,
            f"SD Write Benchmark: {mb_s} MB/s ({mbps} Mbps) — {tier}",
            summary,
            remed,
            evidence=self.metrics["sd_benchmark"],
            source=label,
            module="digital_slate_c2_v1",
            dedup_tag=f"{mb_s}_{mbps}",
        )

    def finalize(self) -> dict[str, Any]:
        # Cross-file correlations:
        # 1. Proxy-ON + 120p/2CORE or hard reboot (escalate existing warning or emit new finding)
        existing_proxy = next((f for f in self.findings if f["id"] == "PROXY_ON_ENC_OPEN_CRASH"), None)
        if existing_proxy is not None:
            if self._high_fps_or_2core_context or self._has_crash_reboot_evidence:
                existing_proxy["severity"] = "critical"
                existing_proxy["evidence"]["hard_reboot_detected"] = self._has_crash_reboot_evidence
                existing_proxy["evidence"]["high_fps_or_2core_context"] = (
                    bool(existing_proxy["evidence"].get("high_fps_or_2core_context"))
                    or self._high_fps_or_2core_context
                )
        elif self._proxy_on_evidence:
            sev = "critical" if (self._high_fps_or_2core_context or self._has_crash_reboot_evidence) else "warning"
            self._add_finding(
                "PROXY_ON_ENC_OPEN_CRASH",
                sev,
                "Proxy Recording = ON detected (conflict with 120p/100p & 2-Core modes)",
                "Logs indicate Proxy Recording was enabled alongside Movie Live View / high-FPS 2-Core modes.",
                "Set MENU -> Shooting -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = Off!",
                evidence={
                    "signals": self._proxy_on_evidence[:4],
                    "high_fps_or_2core_context": self._high_fps_or_2core_context,
                    "hard_reboot_detected": self._has_crash_reboot_evidence,
                },
                module="av-cam.bin",
            )

        # 2. DMM Unit 0x192 / DMYL contention aggregation
        if self._dmm_contention_signals:
            total_fail = sum(int(s.get("dmm_fail", 0)) for s in self._dmm_contention_signals)
            total_fb = sum(int(s.get("dmm_fallback_used", 0)) for s in self._dmm_contention_signals)
            sev = "critical" if total_fail > 0 else "warning"
            self._add_finding(
                "DMYL_DMM_CONTENTION",
                sev,
                f"DMM Unit 0x192 contention / fallback detected (dmm_fail={total_fail}, dmm_fallback={total_fb})",
                (
                    "One or more CP-DMA modules encountered DMM pool 0x01d0 / unit 0x192 contention or fell back "
                    "from 61,440 B fast bulk buffers to 4,096 B chunks (reducing scope/FX frame rate)."
                ),
                (
                    "Ensure Wave 26 DMYL yield-aware scope_osd v4.1 + peer modules are deployed, avoid heavy concurrent "
                    "CP switches while Live Scopes or Live Film FX are active, or cold-boot if a prior session leaked DMM."
                ),
                evidence={"modules": self._dmm_contention_signals, "total_dmm_fail": total_fail, "total_dmm_fallback": total_fb},
                module="scope_dmm_yield",
            )

        # 3. Cine EI Tier-1C Stock-Boot NVRAM Hazard correlation
        if self._cineei_active_signals:
            stock_risk = self._cineei_mod_stock_or_absent or (not self._cineei_mod_applied)
            sev = "critical" if (stock_risk and (self._has_crash_reboot_evidence or self._cineei_mod_stock_or_absent)) else "warning"
            self._add_finding(
                "CINEEI_TIER1C_NVRAM_HAZARD",
                sev,
                "Cine EI Tier-1C stock-boot NVRAM hazard detected",
                (
                    "Cine EI / Cine EI Quick settings (BKID 0x02cf101d..102b) persist in Sony BK4 NVRAM across battery pulls. "
                    "Booting stock firmware without reloading cineei_cp/cineei_ui leaves BaseSens=0xFF (disabling Dual Native ISO HCG) "
                    "and breaks EI rendering."
                ),
                "Switch Log Shooting back to Off or Flexible ISO before shooting on stock firmware, OR reload the RAM suite over USB.",
                evidence={
                    "signals": sorted(set(self._cineei_active_signals)),
                    "cineei_mod_applied": self._cineei_mod_applied,
                    "cineei_mod_stock": self._cineei_mod_stock_or_absent,
                },
                module="cineei_ui_c2_v4",
            )

        # 4. Hard reboot / watchdog summary
        if self._has_crash_reboot_evidence:
            self._add_finding(
                "HARD_REBOOT_WDT_DETECTED",
                "critical",
                "Unclean camera reboot / Watchdog reset detected in kernel logs",
                (
                    "klog shows an abrupt reset (WARMBOOT / unclean nbit / dirty flash mount / WDT timeout) "
                    "which cleared all volatile RAM patches back to 100% stock."
                ),
                (
                    "Inspect correlated CRITICAL findings above (especially Proxy Recording = ON on 120p/2CORE). "
                    "Zero NAND damage occurred; pull battery 10-15s, boot in STILLS, and re-apply a verified profile."
                ),
                evidence={"markers": self.metrics.get("crash_reboot_markers", [])},
                module="kernel_klog",
            )

        # 5. Verified Ver. 2.01 confirmation if seen and no mismatch
        if self._firmware_versions and self._firmware_versions == {TARGET_FIRMWARE}:
            self._add_finding(
                "FIRMWARE_VERSION_OK",
                "ok",
                f"Target firmware confirmed: Sony {TARGET_CAMERA} Ver. {TARGET_FIRMWARE}",
                f"All inspected headers and manifests match verified firmware Ver. {TARGET_FIRMWARE}.",
                "No action required.",
                evidence={"firmware": TARGET_FIRMWARE},
                module="firmware_guard",
            )

        # Sort findings: critical -> warning -> info -> ok
        self.findings.sort(key=lambda f: (SEVERITY_RANK.get(f["severity"], 9), f["id"]))

        counts = {"critical": 0, "warning": 0, "info": 0, "ok": 0}
        for f in self.findings:
            sev = f["severity"]
            if sev in counts:
                counts[sev] += 1

        if counts["critical"] > 0:
            health = "critical"
        elif counts["warning"] > 0:
            health = "warning"
        elif counts["ok"] > 0:
            health = "healthy"
        else:
            health = "unknown"

        return {
            "schema": "a7cii.forensics.v1",
            "analyzer_version": ANALYZER_VERSION,
            "target_camera": TARGET_CAMERA,
            "target_firmware": TARGET_FIRMWARE,
            "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "overall_health": health,
            "counts": counts,
            "sources": self.sources,
            "modules": self.modules,
            "metrics": self.metrics,
            "findings": self.findings,
        }


# ---------------------------------------------------------------------------
# Public API (Importable by Studio Hub & CLI)
# ---------------------------------------------------------------------------
_DISCOVERABLE_EXTS = {".txt", ".log", ".json", ".jsonl", ".md"}
MAX_READ_BYTES = 16 * 1024 * 1024


def _is_symlink_or_junction(path: Path) -> bool:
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


def _read_file_bounded(path: Path, max_bytes: int = MAX_READ_BYTES) -> bytes:
    with path.open("rb") as fh:
        return fh.read(max_bytes)


def collect_input_files(paths: Sequence[str | Path]) -> list[Path]:
    """Expand files and CT6_* directories into an ordered list of inspectable dump files (no symlinks/escapes)."""
    files: list[Path] = []
    seen: set[Path] = set()
    for raw_p in paths:
        p = Path(raw_p)
        if _is_symlink_or_junction(p):
            continue
        if p.is_file():
            try:
                rp = p.resolve(strict=True)
            except OSError:
                continue
            if rp not in seen:
                seen.add(rp)
                files.append(rp)
        elif p.is_dir():
            try:
                root_resolved = p.resolve(strict=True)
            except OSError:
                continue
            for dirpath, dirnames, filenames in os.walk(p, followlinks=False):
                dpath = Path(dirpath)
                if _is_symlink_or_junction(dpath):
                    dirnames[:] = []
                    continue
                dirnames[:] = sorted(d for d in dirnames if not _is_symlink_or_junction(dpath / d))
                for fname in sorted(filenames):
                    child = dpath / fname
                    if _is_symlink_or_junction(child) or not child.is_file():
                        continue
                    if child.suffix.lower() in _DISCOVERABLE_EXTS or "readcheck" in child.name.lower() or "ulog" in child.name.lower():
                        try:
                            rp = child.resolve(strict=True)
                        except OSError:
                            continue
                        if not rp.is_relative_to(root_resolved):
                            continue
                        if rp not in seen:
                            seen.add(rp)
                            files.append(rp)
    return files


def analyze_inputs(
    items: Iterable[tuple[str, str | bytes]],
    *,
    redact: bool = True,
) -> dict[str, Any]:
    """Analyze in-memory `(source_name, content)` pairs and return a structured diagnosis dict."""
    doc = ForensicsDoctor()
    for name, payload in items:
        raw = payload.encode("utf-8", errors="replace") if isinstance(payload, str) else bytes(payload)
        doc.ingest_bytes(name, raw)
    report = doc.finalize()
    if redact:
        report, redactions = redact_structure(report)
        report["redaction"] = {"enabled": True, "scrubbed_items": redactions, "total_scrubbed": sum(redactions.values())}
    else:
        report["redaction"] = {"enabled": False, "scrubbed_items": {}, "total_scrubbed": 0}
    return report


def analyze_text(text: str, source_name: str = "session.log", *, redact: bool = True) -> dict[str, Any]:
    """Convenience entrypoint for Studio Hub session logs or pasted readcheck output."""
    return analyze_inputs([(source_name, text)], redact=redact)


def analyze_paths(paths: Sequence[str | Path], *, redact: bool = True) -> dict[str, Any]:
    """Analyze one or more files and/or CT6_* directories."""
    files = collect_input_files(paths)
    items: list[tuple[str, bytes]] = []
    for f in files:
        # Bounded streaming read (max 16 MiB) — never loads multi-GB files into RAM
        data = _read_file_bounded(f, MAX_READ_BYTES)
        items.append((str(f), data))
    return analyze_inputs(items, redact=redact)


def build_safe_issue_bundle(
    paths_or_items: Sequence[str | Path] | Iterable[tuple[str, str | bytes]],
    *,
    include_excerpts: bool = True,
    max_excerpt_chars: int = 2000,
) -> dict[str, Any]:
    """Build a 100% PII-redacted diagnostics bundle safe to attach to GitHub Issues."""
    items: list[tuple[str, bytes]] = []
    if isinstance(paths_or_items, (list, tuple)) and paths_or_items and isinstance(paths_or_items[0], (str, Path)):
        for f in collect_input_files(paths_or_items):  # type: ignore[arg-type]
            items.append((str(f), _read_file_bounded(f, MAX_READ_BYTES)))
    else:
        for name, payload in paths_or_items:  # type: ignore[misc]
            raw = payload.encode("utf-8", errors="replace") if isinstance(payload, str) else bytes(payload)
            items.append((name, raw))

    report = analyze_inputs(items, redact=True)
    excerpts: list[dict[str, str]] = []
    total_excerpt_scrubs = 0
    if include_excerpts:
        for name, raw in items:
            txt = raw.decode("utf-8", errors="replace")
            # Keep only printable ASCII/UTF-8 lines for issue readability
            clean_lines = [ln for ln in txt.splitlines() if ln.strip() and not ("\x00" in ln)][:80]
            snippet = "\n".join(clean_lines)[:max_excerpt_chars]
            scrubbed, c = redact_text(snippet)
            total_excerpt_scrubs += sum(c.values())
            excerpts.append({"source": sanitize_source_label(name), "excerpt": scrubbed})

    report["safe_issue_bundle"] = True
    report["redacted_excerpts"] = excerpts
    report["redaction"]["excerpt_scrubbed_total"] = total_excerpt_scrubs
    return report


def format_human_report(report: dict[str, Any]) -> str:
    """Render a crisp, actionable terminal/text diagnosis report."""
    lines: list[str] = []
    health = str(report.get("overall_health", "unknown")).upper()
    counts = report.get("counts", {})
    lines.append("=" * 76)
    lines.append(
        f"PROJECT A7C II FORENSICS DOCTOR v{report.get('analyzer_version', ANALYZER_VERSION)}  "
        f"[OVERALL: {health}]"
    )
    lines.append(
        f"Sources: {len(report.get('sources', []))} | "
        f"Critical: {counts.get('critical', 0)} | Warning: {counts.get('warning', 0)} | "
        f"Info: {counts.get('info', 0)} | Healthy: {counts.get('ok', 0)}"
    )
    red = report.get("redaction", {})
    if red.get("enabled"):
        lines.append(f"Privacy Redactor: ON ({red.get('total_scrubbed', 0)} sensitive item(s) scrubbed)")
    lines.append("=" * 76)

    findings = report.get("findings", [])
    if not findings:
        lines.append("No diagnostic signatures matched the supplied inputs.")
        return "\n".join(lines)

    for f in findings:
        sev = str(f.get("severity", "info")).upper()
        mod = f" [{f['module']}]" if f.get("module") else ""
        lines.append(f"\n[{sev}] {f['id']}{mod}: {f['title']}")
        lines.append(f"  Detail      : {f['summary']}")
        lines.append(f"  Remediation : {f['remediation']}")
        if f.get("source"):
            lines.append(f"  Source      : {f['source']}")
    return "\n".join(lines)


def format_markdown_issue_bundle(report: dict[str, Any]) -> str:
    """Render a clean, zero-PII GitHub Issue Markdown summary."""
    counts = report.get("counts", {})
    red = report.get("redaction", {})
    scrubbed_total = int(red.get("total_scrubbed", 0)) + int(red.get("excerpt_scrubbed_total", 0))
    lines = [
        f"## Project a7C II Forensics Doctor Report (`v{report.get('analyzer_version', ANALYZER_VERSION)}`)",
        "",
        f"- **Overall Health:** `{str(report.get('overall_health', 'unknown')).upper()}`",
        f"- **Target:** Sony `{report.get('target_camera', TARGET_CAMERA)}` Ver. `{report.get('target_firmware', TARGET_FIRMWARE)}`",
        f"- **Findings:** {counts.get('critical', 0)} critical · {counts.get('warning', 0)} warning · {counts.get('info', 0)} info · {counts.get('ok', 0)} healthy",
        f"- **PII Redaction:** Enabled (`{scrubbed_total}` sensitive token(s) scrubbed)",
        "",
        "### Diagnostic Findings",
        "",
    ]
    for f in report.get("findings", []):
        sev = str(f.get("severity", "info")).upper()
        mod = f" (`{f['module']}`)" if f.get("module") else ""
        lines.append(f"- **[{sev}] `{f['id']}`{mod}** — {f['title']}")
        lines.append(f"  - **Diagnosis:** {f['summary']}")
        lines.append(f"  - **Fix:** {f['remediation']}")
    return "\n".join(lines) + "\n"


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Project a7C II Camera Crash & Telemetry Forensics Doctor")
    ap.add_argument("inputs", nargs="+", help="One or more readcheck/ULOG/log files, CT6_* folders, or '-' for stdin")
    ap.add_argument("--json", action="store_true", dest="as_json", help="Print structured JSON diagnosis to stdout")
    ap.add_argument("--out-json", type=Path, default=None, help="Write structured redacted JSON report to file")
    ap.add_argument("--out-md", type=Path, default=None, help="Write GitHub-Issues-safe Markdown report to file")
    ap.add_argument("--redact-bundle", type=Path, default=None, help="Write full scrubbed GitHub Issues JSON bundle")
    ap.add_argument("--no-redact", action="store_true", help="Disable PII/path/serial redaction (local debugging only)")
    ap.add_argument("--fail-on-critical", action="store_true", help="Exit with code 2 if any CRITICAL finding is detected")
    args = ap.parse_args(argv)

    redact = not args.no_redact
    stdin_items: list[tuple[str, bytes]] | None = None
    if args.inputs == ["-"]:
        raw_stdin = sys.stdin.buffer.read()
        stdin_items = [("stdin.log", raw_stdin)]
        report = analyze_inputs(stdin_items, redact=redact)
    else:
        report = analyze_paths(args.inputs, redact=redact)

    if args.out_json:
        args.out_json.parent.mkdir(parents=True, exist_ok=True)
        args.out_json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if args.out_md:
        args.out_md.parent.mkdir(parents=True, exist_ok=True)
        args.out_md.write_text(format_markdown_issue_bundle(report), encoding="utf-8")
    if args.redact_bundle:
        bundle = build_safe_issue_bundle(stdin_items if stdin_items is not None else args.inputs)
        args.redact_bundle.parent.mkdir(parents=True, exist_ok=True)
        args.redact_bundle.write_text(json.dumps(bundle, indent=2) + "\n", encoding="utf-8")

    if args.as_json:
        print(json.dumps(report, indent=2))
    else:
        print(format_human_report(report))

    if args.fail_on_critical and report.get("counts", {}).get("critical", 0) > 0:
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
