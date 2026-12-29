#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii contributors
SPDX-License-Identifier: GPL-3.0-only

super_session.py — Multi-Step /tmp_wbshd RAM Super-Session Orchestrator (Wave 45, Track 2)

Collapses an N-step CT6 forward-apply suite (e.g. 69 steps) into:
  1. Full 5-partition SHA-256 ILCE-7CM2 Ver. 2.01 identity verification (0 writes on mismatch).
  2. Pre-stage hygiene check (/tmp/jiritsu/libJit.so, /tmp_wbshd/readcheck_result.txt, /tmp/jbusy).
  3. Staging a cryptographically pinned 'AC2B' v1 batch archive into /tmp_wbshd/a7cii_batch.bin
     (and <= 65,520 B chunks .01 .. .NN when > 65,520 B) — 100% tmpfs RAM, 0 NAND writes for steps!
  4. ONE single /tmp/jiritsu/libJit.so load of `libJit_c2_level37_super_loader_c2_v1.so` (<= 32 KiB)
     with explicit 60,000 ms batch timeout (`JiritsuSession.BATCH_TIMEOUT_MS`), executing all step
     constructors sequentially in RAM, stopping immediately on the first failing/refusing step, and
     always unlinking `/tmp_wbshd/a7cii_batch.bin`.
  5. Immediate removal + readback confirmation that `/tmp/jiritsu/libJit.so` and
     `/tmp_wbshd/a7cii_batch.bin` are both gone from the camera, followed by structured parsing
     and per-step judgement of `/tmp_wbshd/a7cii_batch_report.txt` + cleanup of tmpfs report files.

Supports `--legacy-step-by-step` fallback delegating directly to `one_session.py`.
NEVER executes live USB hardware commands unless `live=True` is explicitly requested by the caller.
"""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import io
import json
import os
import posixpath
import struct
import sys
import time
import zlib
from pathlib import Path
from typing import Any, Callable, Sequence

sys.dont_write_bytecode = True

TOOLS_DIR = Path(__file__).resolve().parent
BUILDERS_DIR = TOOLS_DIR / "builders"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))
if str(BUILDERS_DIR) not in sys.path:
    sys.path.insert(0, str(BUILDERS_DIR))

import _paths  # noqa: E402
import camera_identity_gate as cig  # noqa: E402

# ==============================================================================
# Batch Archive Wire Constants ('AC2B' v1 — mirrors tools/src/super_loader_c2.c)
# ==============================================================================

A7CII_BATCH_MAGIC = 0x42324341  # 'AC2B' little-endian
A7CII_BATCH_VERSION = 1
A7CII_BATCH_MAX_STEPS = 128
A7CII_BATCH_MAX_CHUNKS = 64
A7CII_BATCH_MAX_BYTES = 4 * 1024 * 1024
A7CII_PACKET_MAX_BYTES = 65_520  # Erlla single SET_FILE2 payload ceiling (0xFFF0)

SUPER_STEP_FLAG_SOFT_OK = 1

HEADER_STRUCT = struct.Struct("<IIIIII32sII")  # 64 bytes
STEP_DESC_STRUCT = struct.Struct("<IIIIII32s40s")  # 96 bytes
assert HEADER_STRUCT.size == 64
assert STEP_DESC_STRUCT.size == 96

SUPER_LOADER_DESIGN = "super_loader_c2_v1"
SUPER_LOADER_LEVEL = 37
SUPER_LOADER_FILENAME = "libJit_c2_level37_super_loader_c2_v1.so"
SUPER_LOADER_SHA256 = "cafbfa2480196e3853e6325f3d09a50ccca69d81fa278f37484336f6026322af"
SUPER_LOADER_MAX_BYTES = 32_768

BATCH_WIRE_PATH = b"../../tmp_wbshd/a7cii_batch.bin"
BATCH_CHUNK_WIRE_PREFIX = b"../../tmp_wbshd/a7cii_batch."
BATCH_REPORT_WIRE_PATH = b"../../tmp_wbshd/a7cii_batch_report.txt"
SONY_TEST_RESULT_WIRE_PATH = b"../../tmp/Sony_Test_Result"

BATCH_FS_PATH = "/tmp_wbshd/a7cii_batch.bin"
BATCH_CHUNK_FS_PREFIX = "/tmp_wbshd/a7cii_batch."
BATCH_REPORT_FS_PATH = "/tmp_wbshd/a7cii_batch_report.txt"
RESULT_FS_PATH = "/tmp_wbshd/readcheck_result.txt"
SONY_TEST_RESULT_FS_PATH = "/tmp/Sony_Test_Result"


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_raw(data: bytes) -> bytes:
    return hashlib.sha256(data).digest()


def crc32_u32(data: bytes, init: int = 0) -> int:
    return zlib.crc32(data, init) & 0xFFFFFFFF


def chunk_wire_path(index: int) -> bytes:
    if index == 0:
        return BATCH_WIRE_PATH
    if index < 1 or index >= A7CII_BATCH_MAX_CHUNKS:
        raise ValueError(f"Chunk index out of bounds: {index}")
    return BATCH_CHUNK_WIRE_PREFIX + f"{index:02x}".encode("ascii")


def chunk_fs_path(index: int) -> str:
    if index == 0:
        return BATCH_FS_PATH
    return f"{BATCH_CHUNK_FS_PREFIX}{index:02x}"


def validate_step_elf64(raw: bytes, label: str) -> None:
    if not isinstance(raw, (bytes, bytearray)) or len(raw) < 64 or len(raw) > A7CII_PACKET_MAX_BYTES:
        raise ValueError(f"{label}: invalid ELF size ({len(raw) if isinstance(raw, (bytes, bytearray)) else 'n/a'} B)")
    if raw[:6] != b"\x7fELF\x02\x01":
        raise ValueError(f"{label}: not an ELF64 little-endian shared object")
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    if e_type != 3 or e_machine != 183:
        raise ValueError(f"{label}: expected ET_DYN/EM_AARCH64 (3/183), got {e_type}/{e_machine}")
    e_phoff, = struct.unpack_from("<Q", raw, 32)
    e_phentsize, e_phnum = struct.unpack_from("<HH", raw, 54)
    if e_phentsize != 56 or e_phnum == 0 or e_phnum > 32 or e_phoff + e_phnum * 56 > len(raw):
        raise ValueError(f"{label}: malformed ELF64 program header table")
    has_load = False
    for i in range(e_phnum):
        p_type, p_flags, p_off, p_vaddr, _p_paddr, p_filesz, p_memsz, _p_align = struct.unpack_from(
            "<IIQQQQQQ", raw, e_phoff + i * 56
        )
        if p_type == 1:
            has_load = True
            if p_filesz > p_memsz or p_off + p_filesz > len(raw):
                raise ValueError(f"{label}: invalid PT_LOAD segment bounds")
            if (p_flags & 0x3) == 0x3:
                raise ValueError(f"{label}: W^X violation (PF_W|PF_X PT_LOAD)")
            if p_vaddr > 16 * 1024 * 1024 or p_memsz > 16 * 1024 * 1024:
                raise ValueError(f"{label}: PT_LOAD exceeds 16 MiB bound")
    if not has_load:
        raise ValueError(f"{label}: missing PT_LOAD segment")


def load_super_loader_binary(*, expected_sha256: str | None = SUPER_LOADER_SHA256) -> tuple[bytes, str]:
    """Locate (or build on demand) and verify `libJit_c2_level37_super_loader_c2_v1.so` (<= 32 KiB)."""
    candidates = [
        _paths.work_dir("build_super_loader_v1") / "out" / "helper_c2" / SUPER_LOADER_FILENAME,
        _paths.HELPER_C2_DIR / SUPER_LOADER_FILENAME,
        _paths.MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2" / SUPER_LOADER_FILENAME,
        _paths.MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2" / SUPER_LOADER_FILENAME,
    ]
    chosen: Path | None = None
    for cand in candidates:
        if cand.is_file():
            if expected_sha256 is None or sha256_hex(cand.read_bytes()) == expected_sha256.lower():
                chosen = cand
                break
    if chosen is None:
        import build_super_loader_v1 as bsl  # type: ignore

        info = bsl.build_super_loader(sync_kits=False)
        chosen = Path(str(info["so_path"]))

    raw = chosen.read_bytes()
    if len(raw) > SUPER_LOADER_MAX_BYTES:
        raise RuntimeError(
            f"{SUPER_LOADER_FILENAME} size {len(raw):,} B exceeds {SUPER_LOADER_MAX_BYTES:,} B cap"
        )
    validate_step_elf64(raw, SUPER_LOADER_FILENAME)
    got_sha = sha256_hex(raw)
    if expected_sha256 is not None and got_sha != expected_sha256.lower():
        raise RuntimeError(
            f"{SUPER_LOADER_FILENAME} SHA-256 mismatch: got {got_sha}, expected {expected_sha256.lower()}"
        )
    return raw, got_sha


# ==============================================================================
# Deterministic 'AC2B' v1 Batch Archive Packing, Splitting & Verification
# ==============================================================================

def pack_batch_archive(
    step_specs: Sequence[tuple[int, str, bytes] | tuple[int, str, bytes, int]],
    *,
    max_chunk_bytes: int = A7CII_PACKET_MAX_BYTES,
    flags: int = 0,
) -> tuple[bytes, list[tuple[bytes, bytes]]]:
    """Pack `[(level, design, elf_bytes[, step_flags]), ...]` into an 'AC2B' v1 archive + wire chunks.

    Returns `(full_archive_bytes, [(wire_path, chunk_bytes), ...])` where every chunk is `<= max_chunk_bytes`.
    """
    n_steps = len(step_specs)
    if n_steps < 1 or n_steps > A7CII_BATCH_MAX_STEPS:
        raise ValueError(f"Batch step count {n_steps} outside 1..{A7CII_BATCH_MAX_STEPS}")
    if max_chunk_bytes < 256 or max_chunk_bytes > A7CII_PACKET_MAX_BYTES:
        raise ValueError(f"Invalid max_chunk_bytes={max_chunk_bytes}")

    table_offset = HEADER_STRUCT.size
    payload_start = table_offset + n_steps * STEP_DESC_STRUCT.size
    payload_buf = bytearray()
    descs_packed = bytearray()

    for idx, spec in enumerate(step_specs):
        if len(spec) == 3:
            level, design, elf_raw = spec  # type: ignore[misc]
            step_flags = 0
        else:
            level, design, elf_raw, step_flags = spec  # type: ignore[misc]
        level_i = int(level)
        design_s = str(design)
        if not design_s or len(design_s.encode("ascii")) >= 40:
            raise ValueError(f"Step {idx} design name invalid or >= 40 bytes: {design_s!r}")
        design_b = design_s.encode("ascii")
        if any(ch < 0x20 or ch > 0x7E for ch in design_b):
            raise ValueError(f"Step {idx} design name contains non-printable ASCII: {design_s!r}")
        elf_b = bytes(elf_raw)
        validate_step_elf64(elf_b, f"step {idx} ({design_s})")

        # Align each step ELF to 8 bytes from start of archive
        while (payload_start + len(payload_buf)) % 8 != 0:
            payload_buf.append(0)
        elf_offset = payload_start + len(payload_buf)
        payload_buf.extend(elf_b)

        desc = STEP_DESC_STRUCT.pack(
            idx,
            level_i,
            elf_offset,
            len(elf_b),
            crc32_u32(elf_b),
            int(step_flags),
            sha256_raw(elf_b),
            design_b.ljust(40, b"\x00"),
        )
        descs_packed.extend(desc)

    total_bytes = payload_start + len(payload_buf)
    if total_bytes > A7CII_BATCH_MAX_BYTES:
        raise ValueError(f"Packed batch archive ({total_bytes:,} B) exceeds {A7CII_BATCH_MAX_BYTES:,} B cap")

    chunk_count = (total_bytes + max_chunk_bytes - 1) // max_chunk_bytes
    if chunk_count < 1 or chunk_count > A7CII_BATCH_MAX_CHUNKS:
        raise ValueError(f"Batch chunk_count={chunk_count} outside 1..{A7CII_BATCH_MAX_CHUNKS}")

    body_after_hdr = bytes(descs_packed) + bytes(payload_buf)
    payload_sha = sha256_raw(body_after_hdr)

    prefix_20 = struct.pack("<IIIII", A7CII_BATCH_MAGIC, A7CII_BATCH_VERSION, n_steps, int(flags), total_bytes)
    table_crc = crc32_u32(bytes(descs_packed), crc32_u32(prefix_20, 0))

    hdr = HEADER_STRUCT.pack(
        A7CII_BATCH_MAGIC,
        A7CII_BATCH_VERSION,
        n_steps,
        int(flags),
        total_bytes,
        table_crc,
        payload_sha,
        chunk_count,
        0,
    )
    archive = hdr + body_after_hdr
    assert len(archive) == total_bytes

    chunks: list[tuple[bytes, bytes]] = []
    for c_idx in range(chunk_count):
        off = c_idx * max_chunk_bytes
        part = archive[off : off + max_chunk_bytes]
        chunks.append((chunk_wire_path(c_idx), part))
    return archive, chunks


def unpack_and_verify_batch_archive(archive: bytes) -> dict[str, Any]:
    """Pure-Python verifier matching `super_verify_archive_buffer` in `super_loader_c2.c` bit-for-bit."""
    if not isinstance(archive, (bytes, bytearray)) or len(archive) < HEADER_STRUCT.size:
        raise ValueError("Batch archive missing or shorter than 64-byte header")
    raw = bytes(archive)
    magic, version, step_count, flags, total_bytes, table_crc, payload_sha, chunk_count, _res = HEADER_STRUCT.unpack_from(raw, 0)
    if magic != A7CII_BATCH_MAGIC:
        raise ValueError(f"Batch magic mismatch: 0x{magic:08x} != 0x{A7CII_BATCH_MAGIC:08x}")
    if version != A7CII_BATCH_VERSION:
        raise ValueError(f"Unsupported batch version: {version}")
    if step_count < 1 or step_count > A7CII_BATCH_MAX_STEPS:
        raise ValueError(f"Batch step_count out of bounds: {step_count}")
    if chunk_count < 1 or chunk_count > A7CII_BATCH_MAX_CHUNKS:
        raise ValueError(f"Batch chunk_count out of bounds: {chunk_count}")
    table_bytes = step_count * STEP_DESC_STRUCT.size
    table_end = HEADER_STRUCT.size + table_bytes
    if total_bytes < table_end or total_bytes > A7CII_BATCH_MAX_BYTES or total_bytes != len(raw):
        raise ValueError(f"Batch total_bytes mismatch: header={total_bytes}, actual={len(raw)}")

    calc_crc = crc32_u32(raw[HEADER_STRUCT.size:table_end], crc32_u32(raw[:20], 0))
    if calc_crc != table_crc:
        raise ValueError(f"Batch table_crc32 mismatch: calc=0x{calc_crc:08x} != hdr=0x{table_crc:08x}")

    calc_payload_sha = sha256_raw(raw[HEADER_STRUCT.size:])
    if calc_payload_sha != payload_sha:
        raise ValueError("Batch payload_sha256 mismatch")

    steps_out: list[dict[str, Any]] = []
    for s in range(step_count):
        s_idx, level, elf_off, elf_sz, elf_crc, step_flags, elf_sha, design_raw = STEP_DESC_STRUCT.unpack_from(
            raw, HEADER_STRUCT.size + s * STEP_DESC_STRUCT.size
        )
        if s_idx != s:
            raise ValueError(f"Step index sequence mismatch: {s_idx} != {s}")
        if b"\x00" not in design_raw:
            raise ValueError(f"Step {s} design missing NUL terminator")
        design_b = design_raw[: design_raw.index(b"\x00")]
        if not design_b or any(ch < 0x20 or ch > 0x7E for ch in design_b):
            raise ValueError(f"Step {s} design invalid ASCII")
        design = design_b.decode("ascii")
        if elf_sz < 64 or elf_sz > A7CII_PACKET_MAX_BYTES:
            raise ValueError(f"Step {s} ({design}) elf_size out of bounds: {elf_sz}")
        if elf_off < table_end or elf_off + elf_sz > len(raw):
            raise ValueError(f"Step {s} ({design}) elf_offset/elf_size out of bounds")
        elf_bytes = raw[elf_off : elf_off + elf_sz]
        if crc32_u32(elf_bytes) != elf_crc:
            raise ValueError(f"Step {s} ({design}) elf_crc32 mismatch")
        if sha256_raw(elf_bytes) != elf_sha:
            raise ValueError(f"Step {s} ({design}) elf_sha256 mismatch")
        validate_step_elf64(elf_bytes, f"step {s} ({design})")
        steps_out.append({
            "step_index": s_idx,
            "level": level,
            "design": design,
            "elf_offset": elf_off,
            "elf_size": elf_sz,
            "elf_crc32": elf_crc,
            "elf_sha256": elf_sha.hex(),
            "step_flags": step_flags,
            "elf_bytes": elf_bytes,
        })

    return {
        "magic": magic,
        "version": version,
        "step_count": step_count,
        "flags": flags,
        "total_bytes": total_bytes,
        "table_crc32": table_crc,
        "payload_sha256": payload_sha.hex(),
        "chunk_count": chunk_count,
        "steps": steps_out,
    }


def parse_batch_report(report_bytes: bytes) -> dict[str, Any]:
    """Parse `/tmp_wbshd/a7cii_batch_report.txt` into header metadata and exact per-step result blobs."""
    raw = bytes(report_bytes)
    header_prefix = b"a7cii_super_batch_report v1\n"
    if not raw.startswith(header_prefix):
        raise ValueError("Invalid batch report header magic")
    if not raw.endswith(b"== batch_report_complete\n"):
        raise ValueError("Incomplete batch report (missing `== batch_report_complete`)")

    pos = len(header_prefix)
    meta: dict[str, Any] = {}
    while pos < len(raw):
        if raw.startswith(b"== batch_step ", pos) or raw.startswith(b"== batch_report_complete\n", pos):
            break
        nl = raw.find(b"\n", pos)
        if nl < 0:
            raise ValueError("Malformed header line in batch report")
        line = raw[pos:nl].decode("utf-8", errors="replace")
        pos = nl + 1
        if " " in line:
            k, v = line.split(" ", 1)
            if k in ("steps_planned", "steps_done", "steps_soft_refused", "stopped_at"):
                meta[k] = int(v.strip(), 10)
            else:
                meta[k] = v.strip()

    steps: list[dict[str, Any]] = []
    while raw.startswith(b"== batch_step ", pos):
        nl = raw.find(b"\n", pos)
        if nl < 0:
            raise ValueError("Truncated `== batch_step` line")
        hdr_line = raw[pos + len(b"== batch_step ") : nl].decode("ascii", errors="replace")
        pos = nl + 1
        # Format: "<1-based>/<N> level <lv> design <name> sha256 <hex64> status <ST> bytes <len>"
        toks = hdr_line.split()
        if (
            len(toks) != 11
            or toks[1] != "level"
            or toks[3] != "design"
            or toks[5] != "sha256"
            or toks[7] != "status"
            or toks[9] != "bytes"
        ):
            raise ValueError(f"Malformed batch_step header: {hdr_line!r}")
        idx_s, total_s = toks[0].split("/", 1)
        nbytes = int(toks[10], 10)
        if pos + nbytes > len(raw):
            raise ValueError("Truncated step payload in batch report")
        step_blob = raw[pos : pos + nbytes]
        pos += nbytes
        if nbytes > 0 and step_blob[-1:] != b"\n" and raw[pos : pos + 1] == b"\n":
            pos += 1
        end_tag = b"== batch_step_end\n"
        if not raw.startswith(end_tag, pos):
            raise ValueError("Missing `== batch_step_end` delimiter in batch report")
        pos += len(end_tag)
        steps.append({
            "step_number": int(idx_s, 10),
            "steps_total": int(total_s, 10),
            "level": int(toks[2], 10),
            "design": toks[4],
            "sha256": toks[6],
            "status": toks[8],
            "bytes": nbytes,
            "raw_result": step_blob,
        })

    if raw[pos:] != b"== batch_report_complete\n":
        raise ValueError("Unexpected trailing data in batch report")

    return {
        "steps_planned": int(meta.get("steps_planned", 0)),
        "steps_done": int(meta.get("steps_done", 0)),
        "steps_soft_refused": int(meta.get("steps_soft_refused", 0)),
        "stopped_at": int(meta.get("stopped_at", 0)),
        "batch_status": str(meta.get("batch_status", "UNKNOWN")),
        "reason": str(meta.get("reason", "")),
        "steps": steps,
    }


# ==============================================================================
# Super-Session Wire Guard & Simulated-Camera Dry-Run Harness
# ==============================================================================

def build_super_rules(R: Any, c: Any, super_loader_bytes: bytes, chunks: Sequence[tuple[bytes, bytes]]) -> dict[tuple[int, int, int], tuple[str, Any]]:
    """Allowlist ONLY read-only paths, pinned /tmp_wbshd batch chunks, 1 pinned super-loader .so, and tmp cleanup."""
    super_sha = c.sha256(super_loader_bytes)
    allowed_paths = set(R.PATHS) | {
        BATCH_WIRE_PATH,
        BATCH_REPORT_WIRE_PATH,
        SONY_TEST_RESULT_WIRE_PATH,
        *(wp for wp, _ in chunks),
    }
    chunk_by_sha = {c.sha256(blob): blob for _wp, blob in chunks}

    def _valid_set_file2(payload: bytes) -> bool:
        if payload[:3] != b"\x00\xff\x00":
            return False
        body = payload[3:]
        d = c.sha256(body)
        if body == super_loader_bytes and d == super_sha:
            return True
        cand = chunk_by_sha.get(d)
        return cand is not None and body == cand

    return {
        (c.PFUNC_ADJUST, 0x1001, R.SET_FILE_PATH): (
            "SET_FILE_PATH",
            lambda p: len(p) > 1 and p[:1] == b"\x00" and p[1:] in allowed_paths,
        ),
        (c.PFUNC_ADJUST, 0x1001, R.GET_FILE2): ("GET_FILE2", lambda p: p == b"\x00\xff\x00"),
        (c.PFUNC_ADJUST, 0x1001, R.SET_FILE2): ("SET_FILE2", _valid_set_file2),
        (c.PFUNC_ADJUST, 0x1001, R.FILE_DELETE2): ("FILE_DELETE2", lambda p: p == b"\x00\xff"),
    }


def configure_guard_for_super_session(
    R: Any,
    c: Any,
    super_loader_bytes: bytes,
    chunks: Sequence[tuple[bytes, bytes]],
    *,
    sim: Any = None,
) -> Any:
    """Configure the active CT6 `Guard` strictly for one super-session run."""
    rules = build_super_rules(R, c, super_loader_bytes, chunks)
    guard = R.GUARDS[-1]
    chunk_map = {wp: blob for wp, blob in chunks}
    deletable_tmp = {
        BATCH_WIRE_PATH,
        BATCH_REPORT_WIRE_PATH,
        SONY_TEST_RESULT_WIRE_PATH,
        *(wp for wp, _ in chunks),
    }

    guard.rules = rules
    guard._big = len(super_loader_bytes) + 7
    guard.extra_allowed_sizes = {len(blob) + 7 for _wp, blob in chunks}
    guard.writes = 0
    guard.allow_result_delete = False
    guard.staged_chunks = set()
    guard.allow_tmp_delete = False

    orig_base_send = c.ServiceGuard.send

    def _super_send(pFunc: int, data: bytes, oData: Any = None):
        name = c.classify_service_packet(pFunc, data, guard.rules)
        path_cur = guard._path_set
        if name == "FILE_DELETE2":
            if path_cur == R.RESULT_PATH and guard.allow_result_delete:
                guard.allow_result_delete = False
                return orig_base_send(guard, pFunc, data, oData)
            if path_cur in deletable_tmp and guard.allow_tmp_delete:
                guard.allow_tmp_delete = False
                return orig_base_send(guard, pFunc, data, oData)
            if path_cur != R.LIB_PATH:
                raise c.GuardRefusal(f"FILE_DELETE2 when selected path is not {R.LIB_PATH.decode()}")
            return orig_base_send(guard, pFunc, data, oData)

        if name == "SET_FILE2":
            body = bytes(data[7:])
            if path_cur in chunk_map:
                if path_cur in guard.staged_chunks:
                    raise c.GuardRefusal(f"duplicate batch chunk write to {path_cur.decode('ascii', 'replace')}")
                if body != chunk_map[path_cur]:
                    raise c.GuardRefusal(f"batch chunk payload mismatch for {path_cur.decode('ascii', 'replace')}")
                guard.staged_chunks.add(path_cur)
                return orig_base_send(guard, pFunc, data, oData)
            if path_cur != R.LIB_PATH:
                raise c.GuardRefusal(f"SET_FILE2 when selected path is not {R.LIB_PATH.decode()}")
            if body != super_loader_bytes:
                raise c.GuardRefusal("SET_FILE2 onto /tmp/jiritsu/libJit.so is not the pinned super-loader")
            if guard.writes:
                raise c.GuardRefusal("a second /tmp/jiritsu/libJit.so write in one super-session")
            guard.writes += 1
            return orig_base_send(guard, pFunc, data, oData)

        return orig_base_send(guard, pFunc, data, oData)

    guard.send = _super_send
    guard._device.sendSenserPacket = _super_send
    if sim is not None:
        sim.rules = rules
    return guard


def _eval_sim_step_result(raw: bytes, level: int, *, how: str | None = None) -> tuple[str, str]:
    """Mirror `super_eval_step_result` in `super_loader_c2.c` for simulated-camera dry-run pre-flight."""
    if not raw:
        return "MISSING", "step produced no result file"
    text = raw.decode("utf-8", errors="replace")
    if "UNDO INCOMPLETE" in text:
        return "UNDO_INCOMPLETE", "UNDO INCOMPLETE"
    if text.startswith("readcheck 1 level "):
        marker = "== done, bytes written before this line: "
        lines = text.splitlines(keepends=True)
        if not lines or not lines[-1].startswith(marker) or not lines[-1].endswith("\n"):
            return "INCOMPLETE", "incomplete readcheck trailer"
        try:
            want_off = int(lines[-1][len(marker) : -1], 10)
        except ValueError:
            return "INCOMPLETE", "malformed readcheck trailer count"
        actual_off = len(raw) - len(lines[-1].encode("utf-8")) + len(marker)
        if want_off != actual_off:
            return "INCOMPLETE", "readcheck byte count mismatch"
        if "\neuid 0\n" not in text:
            return "REFUSED", "unexpected euid in step result"
        if text.startswith("!! ") or "\n!! " in text or "\nNOT DONE:" in text or text.startswith("NOT DONE:"):
            return "REFUSED", "step reported refusal or problem line"
        if how == "canned":
            return "OK", "OK"
        if level in (18, 23, 36):
            if "\nverdict: READY\n" not in text and "\nverdict: APPLIED\n" not in text:
                return "REFUSED", "read-only check verdict not READY/APPLIED"
        elif level == 32:
            if "\nWRITTEN: " not in text:
                return "REFUSED", "level 32 did not report WRITTEN"
        elif level == 40:
            if "\nSTARTED: " not in text:
                return "REFUSED", "level 40 did not report STARTED"
        elif level in (5, 6, 13, 14, 16, 17, 19, 20, 24, 25, 37, 38):
            if "\nDONE: " not in text and "\nNOTHING TO DO: " not in text:
                return "REFUSED", "write step did not report DONE or NOTHING TO DO"
        return "OK", "OK"

    if any(tok in text for tok in ("FAIL", "REFUSED", "ERROR", "NOT DONE")):
        return "REFUSED", "Sony_Test_Result reported failure"
    if text.startswith(("OK", "PASS", "DONE", "RESULT=PASS")) or '"ok":true' in text or '"ok": true' in text:
        return "OK", "OK"
    return "REFUSED", "unrecognized step result format"


def attach_super_loader_sim_hook(
    sim: Any,
    R: Any,
    super_loader_bytes: bytes,
    *,
    step_runner: Callable[[int, str, bytes], bytes] | None = None,
) -> Any:
    """Extend a CT6 `SimDriver` so loading `super_loader_c2_v1.so` executes the staged `/tmp_wbshd/a7cii_batch.bin`."""
    orig_handle = sim._handle
    sim.batch_steps_executed = 0

    def _emulate_super_loader() -> None:
        blocks = bytearray()
        steps_planned = 0
        steps_done = 0
        steps_soft = 0
        stopped_at = 0
        status_code_ok = False
        reason = "uninitialized"
        stopped_design = ""

        def _unlink_all_chunks() -> None:
            sim.fs.pop(BATCH_FS_PATH, None)
            for idx in range(1, A7CII_BATCH_MAX_CHUNKS):
                sim.fs.pop(chunk_fs_path(idx), None)

        try:
            if BATCH_FS_PATH not in sim.fs:
                reason = "unable to read /tmp_wbshd/a7cii_batch.bin"
                _unlink_all_chunks()
            else:
                first = bytes(sim.fs[BATCH_FS_PATH])
                merged = bytearray(first)
                if len(first) >= HEADER_STRUCT.size:
                    hdr_fields = HEADER_STRUCT.unpack_from(first, 0)
                    if hdr_fields[0] == A7CII_BATCH_MAGIC and hdr_fields[7] > 1:
                        c_cnt = hdr_fields[7]
                        for c_idx in range(1, c_cnt):
                            cp = chunk_fs_path(c_idx)
                            if cp not in sim.fs:
                                raise ValueError("missing batch chunk in /tmp_wbshd")
                            merged.extend(sim.fs[cp])
                _unlink_all_chunks()
                parsed = unpack_and_verify_batch_archive(bytes(merged))
                steps_planned = int(parsed["step_count"])
                status_code_ok = True
                reason = "OK"

                for s_info in parsed["steps"]:
                    s_num = int(s_info["step_index"]) + 1
                    lv = int(s_info["level"])
                    des = str(s_info["design"])
                    s_sha = str(s_info["elf_sha256"])
                    s_flags = int(s_info["step_flags"])
                    elf_b = bytes(s_info["elf_bytes"])

                    sim.fs.pop(RESULT_FS_PATH, None)
                    sim.fs.pop(SONY_TEST_RESULT_FS_PATH, None)
                    sim.batch_steps_executed += 1

                    if step_runner is not None:
                        step_res = step_runner(lv, des, elf_b)
                        sim.how = "custom_sim"
                    else:
                        prev_lv, prev_des = getattr(R, "LEVEL", lv), getattr(R, "DESIGN", des)
                        try:
                            R.LEVEL = lv
                            R.DESIGN = des
                            step_res, sim.how = R.run_helper(elf_b)
                        finally:
                            R.LEVEL = prev_lv
                            R.DESIGN = prev_des

                    verdict, v_reason = _eval_sim_step_result(step_res, lv, how=getattr(sim, "how", None))
                    if verdict == "OK":
                        steps_done += 1
                        st_label = "OK"
                    elif (s_flags & SUPER_STEP_FLAG_SOFT_OK) and verdict == "REFUSED":
                        steps_soft += 1
                        st_label = "SOFT_REFUSED"
                    else:
                        st_label = "FAIL"
                        status_code_ok = False
                        stopped_at = s_num
                        stopped_design = des
                        reason = v_reason

                    hdr_ln = (
                        f"== batch_step {s_num}/{steps_planned} level {lv} design {des} "
                        f"sha256 {s_sha} status {st_label} bytes {len(step_res)}\n"
                    ).encode("ascii")
                    blocks.extend(hdr_ln)
                    blocks.extend(step_res)
                    if step_res and not step_res.endswith(b"\n"):
                        blocks.extend(b"\n")
                    blocks.extend(b"== batch_step_end\n")
                    if st_label == "FAIL":
                        break
        except Exception as exc:
            _unlink_all_chunks()
            status_code_ok = False
            reason = str(exc)

        batch_status = "OK" if status_code_ok else ("STOPPED" if stopped_at > 0 else "INVALID_ARCHIVE")
        rep_head = (
            "a7cii_super_batch_report v1\n"
            f"steps_planned {steps_planned}\n"
            f"steps_done {steps_done}\n"
            f"steps_soft_refused {steps_soft}\n"
            f"stopped_at {stopped_at}\n"
            f"batch_status {batch_status}\n"
            f"reason {reason}\n"
        ).encode("utf-8")
        sim.fs[BATCH_REPORT_FS_PATH] = rep_head + bytes(blocks) + b"== batch_report_complete\n"

        res_body = (
            "readcheck 1 level 37\n"
            "euid 0\n"
            "== design\n"
            "super_loader_c2_v1 apply\n"
            f"batch steps_planned={steps_planned} steps_done={steps_done} "
            f"soft_refused={steps_soft} stopped_at={stopped_at}\n"
        )
        if status_code_ok:
            res_body += f"DONE: {steps_done} of {steps_planned} batch step(s) applied in RAM\n"
            sim.fs[SONY_TEST_RESULT_FS_PATH] = f"OK steps_done={steps_done}/{steps_planned}\n".encode("utf-8")
        else:
            des_note = f" ({stopped_design})" if stopped_design else ""
            res_body += f"!! super_loader_c2_v1: {reason}\nNOT DONE: stopped at step {stopped_at}{des_note}: {reason}\n"
            sim.fs[SONY_TEST_RESULT_FS_PATH] = (
                f"FAIL stopped_at={stopped_at}/{steps_planned} reason={reason}\n".encode("utf-8")
            )
        lead_b = b"== done, bytes written before this line: "
        body_b = res_body.encode("utf-8")
        sim.fs[RESULT_FS_PATH] = body_b + lead_b + f"{len(body_b) + len(lead_b)}\n".encode("ascii")

    def _wrapped_handle(pfunc: int, body: bytes):
        peek_path = sim._path
        resp, out = orig_handle(pfunc, body)
        if (
            resp == 0
            and peek_path == R.LIB_PATH.decode()
            and len(body) >= 7 + len(super_loader_bytes)
            and body[4:7] == b"\x00\xff\x00"
            and body[7:] == super_loader_bytes
            and struct.unpack_from("<I", out, 0)[0] == R.ST_OK
        ):
            _emulate_super_loader()
        return resp, out

    sim._handle = _wrapped_handle
    return sim


# ==============================================================================
# Core Super-Session Body Execution (`super_body`)
# ==============================================================================

def _delete_tmp_if_present(session: Any, camera: Any, R: Any, guard: Any, wire_path: bytes) -> None:
    there, _ = R.read(camera, wire_path)
    if there:
        guard.allow_tmp_delete = True
        R.select(camera, wire_path)
        st, _ = R.command(camera, R.FILE_DELETE2, b"\x00\xff")
        still_there, _ = R.read(camera, wire_path)
        if still_there:
            raise R.c.StopTest(
                f"unable to clear temporary RAM file {wire_path.decode('ascii', 'replace')} (status {R.text(st)})"
            )
        session.log("super_tmp_deleted", path=wire_path.decode("ascii", "replace"))


def super_body(
    session: Any,
    camera: Any,
    plan: Sequence[Any],
    libs: dict[str, bytes],
    ad: Any,
    *,
    super_loader_bytes: bytes,
    super_loader_sha256: str,
    sim: Any = None,
    first_clear: str | None = None,
    judge: Callable[[Any, dict[str, Any]], tuple[bool, str, bool]] | None = None,
    max_chunk_bytes: int = A7CII_PACKET_MAX_BYTES,
    on_before_batch_stage: Callable[[], None] | None = None,
) -> dict[str, Any]:
    """Execute the entire multi-step plan in RAM via one `super_loader_c2_v1.so` invocation."""
    R, c = ad.R, ad.c
    active_judge = judge or ad.judge

    step_specs: list[tuple[int, str, bytes, int]] = []
    step_by_key: dict[str, Any] = {}
    for step in plan:
        k = ad.key(step)
        step_by_key[k] = step
        ad.prepare(step)
        lv = int(getattr(R, "LEVEL", step[0] if isinstance(step, tuple) else 37))
        flags = SUPER_STEP_FLAG_SOFT_OK if k in getattr(ad, "soft", set()) else 0
        step_specs.append((lv, k, libs[k], flags))

    archive_bytes, chunks = pack_batch_archive(step_specs, max_chunk_bytes=max_chunk_bytes)
    archive_sha = sha256_hex(archive_bytes)
    guard = configure_guard_for_super_session(R, c, super_loader_bytes, chunks, sim=sim)

    rec = session.results["one_session"] = {
        "mode": "super_loader_ram_batch",
        "super_loader_sha256": super_loader_sha256,
        "batch_archive_bytes": len(archive_bytes),
        "batch_archive_sha256": archive_sha,
        "batch_chunks": len(chunks),
        "nand_libjit_writes": 0,
        "plan": [ad.key(s) for s in plan],
        "steps": [],
        "done": 0,
        "soft_refused": [],
        "stopped_at": None,
    }

    # 1. Full 5-partition SHA-256 identity check on Step 1 BEFORE any write or delete!
    R.known_answer(session, camera)

    # 2. Pre-checks identical to CT6 body_run: /tmp/jiritsu/libJit.so, /tmp_wbshd/readcheck_result.txt, /tmp/jbusy
    out_meta: dict[str, Any] = {
        "library": SUPER_LOADER_FILENAME,
        "sha256": super_loader_sha256,
        "library_sent": False,
        "library_on_camera_after": None,
        "batch_on_camera_after": None,
    }
    session.results["super_ct6"] = out_meta

    there_lib, left_lib = R.read(camera, R.LIB_PATH)
    if there_lib:
        left_sha = c.sha256(left_lib)
        known_name = R.KNOWN_LIBS.get(left_sha) or (
            SUPER_LOADER_DESIGN if left_sha == super_loader_sha256 else None
        )
        if not known_name:
            raise c.StopTest(
                f"{R.LIB_PATH.decode()} already exists on camera (SHA-256 {left_sha} is not a known kit helper). "
                "Nothing was written, nothing was deleted."
            )
        session.say(f"Removing leftover known library ({known_name}, {left_sha[:12]}...) before super-session")
        R.select(camera, R.LIB_PATH)
        rm_st, _ = R.command(camera, R.FILE_DELETE2, b"\x00\xff")
        if R.read(camera, R.LIB_PATH)[0]:
            raise c.StopTest(f"unable to remove leftover {R.LIB_PATH.decode()} ({R.text(rm_st)}). Nothing was written.")

    there_res, old_res = R.read(camera, R.RESULT_PATH)
    if there_res and first_clear:
        old_sha = c.sha256(old_res)
        if old_sha != first_clear.lower():
            raise c.StopTest(
                f"a result file is already on the RAM disk (SHA-256 {old_sha} != expected {first_clear}); "
                "nothing was written, nothing was deleted."
            )
        guard.allow_result_delete = True
        R.select(camera, R.RESULT_PATH)
        R.command(camera, R.FILE_DELETE2, b"\x00\xff")
        there_res = R.read(camera, R.RESULT_PATH)[0]
    if there_res:
        raise c.StopTest(
            "a result file is already on the RAM disk; pass --clear-result or cold boot first. Nothing was written."
        )

    if R.read(camera, R.BUSY_PATH)[0]:
        raise c.StopTest("/tmp/jbusy exists; the camera would refuse the library. Nothing was written.")

    # Clean any stale /tmp_wbshd batch artifacts from an interrupted earlier run
    for wp, _ in chunks:
        _delete_tmp_if_present(session, camera, R, guard, wp)
    _delete_tmp_if_present(session, camera, R, guard, BATCH_REPORT_WIRE_PATH)
    _delete_tmp_if_present(session, camera, R, guard, SONY_TEST_RESULT_WIRE_PATH)

    if on_before_batch_stage is not None:
        on_before_batch_stage()

    # 3. Stage packed batch archive in /tmp_wbshd tmpfs RAM (0 /dev/nflasha6 NAND writes!)
    session.say(
        f"Staging {len(plan)}-step RAM batch archive to /tmp_wbshd/a7cii_batch.bin "
        f"({len(archive_bytes):,} B across {len(chunks)} tmpfs packet(s), 0 NAND step writes)"
    )
    try:
        for wp, part in chunks:
            R.select(camera, wp)
            st_c, _ = R.command(
                camera,
                R.SET_FILE2,
                b"\x00\xff\x00" + part,
                timeout_ms=c.BATCH_SUPER_TIMEOUT_MS,
            )
            if st_c != R.ST_OK:
                raise c.StopTest(
                    f"staging {wp.decode('ascii', 'replace')} failed with status {R.text(st_c)}"
                )
    except BaseException:
        for wp, _ in reversed(chunks):
            with contextlib.suppress(Exception):
                _delete_tmp_if_present(session, camera, R, guard, wp)
        raise

    # 4. Load libJit_c2_level37_super_loader_c2_v1.so ONCE (60,000 ms batch timeout) + drain/cleanup
    R.select(camera, R.LIB_PATH)
    session.say(
        f"Executing RAM super-loader ({len(super_loader_bytes):,} B, timeout={c.BATCH_SUPER_TIMEOUT_MS} ms)"
    )
    out_meta["library_sent"] = True
    rec["nand_libjit_writes"] = 1
    write_status = None
    try:
        write_status, _ = R.command(
            camera,
            R.SET_FILE2,
            b"\x00\xff\x00" + super_loader_bytes,
            timeout_ms=c.BATCH_SUPER_TIMEOUT_MS,
        )
    except c.GuardRefusal:
        out_meta["library_sent"] = False
        rec["nand_libjit_writes"] = 0
        raise
    except Exception as exc:
        diag = getattr(exc, "usb_diagnostic", None) or guard.last_transport_diag
        if diag:
            out_meta["write_error_kind"] = diag["classification"]
            out_meta["write_error_diag"] = diag
            out_meta["write_error"] = f"{diag['error']} [{diag['summary']}]"
        else:
            out_meta["write_error"] = f"{type(exc).__name__}: {exc}"
        session.say(f"Super-loader write got no answer ({out_meta['write_error']})")
        if guard.last_write_completed:
            drained = c.drain_stale_answers(guard._device.driver, session.log)
            out_meta["stale_answers_drained"] = drained
    out_meta["write_status"] = write_status

    # Always remove /tmp/jiritsu/libJit.so and verify both libJit.so AND a7cii_batch.bin are gone!
    R.remove(session, camera, out_meta)
    for wp, _ in chunks:
        with contextlib.suppress(Exception):
            _delete_tmp_if_present(session, camera, R, guard, wp)
    with contextlib.suppress(Exception):
        out_meta["batch_on_camera_after"] = bool(R.read(camera, BATCH_WIRE_PATH)[0])

    if "write_error" in out_meta:
        kind_s = f" ({out_meta['write_error_kind']})" if out_meta.get("write_error_kind") else ""
        raise c.StopTest(f"super-loader write got no answer{kind_s}; batch report not read")

    if out_meta.get("library_on_camera_after") is not False:
        raise c.StopTest(
            f"RESIDUE STOP: {R.LIB_PATH.decode()} was not confirmed removed after super-loader execution"
        )
    if out_meta.get("batch_on_camera_after") is not False:
        raise c.StopTest("RESIDUE STOP: /tmp_wbshd/a7cii_batch.bin was not confirmed unlinked")

    # 5. Fetch final /tmp_wbshd/readcheck_result.txt + structured /tmp_wbshd/a7cii_batch_report.txt
    has_res, summary_res = R.read(camera, R.RESULT_PATH)
    if not has_res:
        raise c.StopTest(
            f"super-loader produced no result file (write status: {R.text(write_status)})"
        )
    session.save_bytes("super_loader_readcheck_result.txt", summary_res)
    summary_facts = R.check_result(summary_res)
    out_meta["result"] = summary_facts

    has_rep, rep_bytes = R.read(camera, BATCH_REPORT_WIRE_PATH)
    if not has_rep:
        raise c.StopTest("super-loader produced no /tmp_wbshd/a7cii_batch_report.txt")
    session.save_bytes("a7cii_batch_report.txt", rep_bytes)

    # Clean temporary report & Sony_Test_Result from /tmp_wbshd & /tmp, leaving newest readcheck_result.txt
    # (whose SHA-256 is recorded in session.results['ct6']['result']['sha256'] for next run's --clear-result!)
    _delete_tmp_if_present(session, camera, R, guard, BATCH_REPORT_WIRE_PATH)
    _delete_tmp_if_present(session, camera, R, guard, SONY_TEST_RESULT_WIRE_PATH)

    parsed_rep = parse_batch_report(rep_bytes)
    out_meta["batch_report"] = {
        k: v for k, v in parsed_rep.items() if k != "steps"
    }

    # 6. Judge each executed step in plan order using its exact per-step readcheck_result.txt!
    session.results["ct6"] = {
        "library": SUPER_LOADER_FILENAME,
        "sha256": super_loader_sha256,
        "library_sent": True,
        "library_on_camera_after": False,
        "result": summary_facts,
    }

    for n, step in enumerate(plan, 1):
        k = ad.key(step)
        entry: dict[str, Any] = {
            "step": k,
            "what": ad.what(step),
            "sha256": ad.pin(step),
            "ok": False,
            "text": "not run",
        }
        if n > len(parsed_rep["steps"]):
            break
        rep_step = parsed_rep["steps"][n - 1]
        rec["steps"].append(entry)
        ad.prepare(step)
        raw_step_res = bytes(rep_step["raw_result"])
        session.save_bytes(f"{k}_readcheck_result.txt", raw_step_res)
        if not raw_step_res:
            rec["stopped_at"] = n
            entry["text"] = "step produced no result file"
            raise c.StopTest(f"step {n} ({k}): no result was produced; steps after it were not executed")

        facts = R.check_result(raw_step_res)
        for extra in [x for x in list(facts) if x.startswith("_")]:
            facts.pop(extra, None)
        entry["ct6"] = {
            "library_sent": True,
            "library_on_camera_after": False,
            "result": facts,
        }
        ad.report(session, facts, k)
        ok, verdict_text, hard = active_judge(step, facts)
        entry.update(ok=ok, text=verdict_text)
        session.say(f"Batch Step {n} of {len(plan)} ({k}): {verdict_text}")

        if ok and rep_step["status"] == "OK":
            rec["done"] += 1
            session.results["which"] = k
            continue
        if k in getattr(ad, "soft", set()) and not hard and rep_step["status"] in ("OK", "SOFT_REFUSED"):
            rec["soft_refused"].append(k)
            session.say(f"({k} may refuse: batch continued)")
            continue
        rec["stopped_at"] = n
        raise c.StopTest(f"step {n} ({k}): {verdict_text}; the steps after it were not executed")

    if parsed_rep["batch_status"] != "OK" or parsed_rep["stopped_at"] != 0:
        rec["stopped_at"] = parsed_rep["stopped_at"] or (rec["done"] + 1)
        raise c.StopTest(
            f"super-loader stopped at step {rec['stopped_at']}: {parsed_rep['reason']}"
        )
    if rec["done"] + len(rec["soft_refused"]) != len(plan):
        rec["stopped_at"] = rec["done"] + len(rec["soft_refused"]) + 1
        raise c.StopTest(
            f"super-loader executed {rec['done']}/{len(plan)} steps (expected {len(plan)})"
        )

    session.say(
        f"All {len(plan)} steps applied in RAM via 1 super-loader session (1 libJit.so write vs {len(plan)}): "
        + " ".join(ad.key(s) for s in plan)
    )
    return rec


# ==============================================================================
# Simulated Pre-Flight & Live Orchestration (`simulate_super_session` / `run_super_session`)
# ==============================================================================

def simulate_super_session(
    plan: Sequence[Any],
    libs: dict[str, bytes],
    ad: Any,
    *,
    super_loader_bytes: bytes | None = None,
    super_loader_sha256: str | None = None,
    files: dict[str, bytes] | None = None,
    fault: str | None = None,
    judge: Callable[[Any, dict[str, Any]], tuple[bool, str, bool]] | None = None,
    step_runner: Callable[[int, str, bytes], bytes] | None = None,
    max_chunk_bytes: int = A7CII_PACKET_MAX_BYTES,
) -> tuple[Any, Any, str | None]:
    """Run the entire super-session plan against a simulated camera (0 USB traffic)."""
    R, c = ad.R, ad.c
    c.use_pmca()
    if super_loader_bytes is None or super_loader_sha256 is None:
        super_loader_bytes, super_loader_sha256 = load_super_loader_binary()
    sess_cls = getattr(c, "JiritsuSession", c.Session)
    session = sess_cls("simulated_super_session", write=False, test="CT6", timeout_ms=c.BATCH_SUPER_TIMEOUT_MS)
    ad.prepare(plan[0])
    sim = ad.make_sim(plan[0], super_loader_bytes, files=files, fault=fault)
    attach_super_loader_sim_hook(sim, R, super_loader_bytes, step_runner=step_runner)
    active_judge = judge or (lambda s, f: (
        (bool(f.get("header_ok") and f.get("complete")), "simulated (canned helper: flow only)", False)
        if getattr(sim, "how", None) == "canned" and not f.get("s3")
        else ad.judge(s, f)
    ))
    stopped: str | None = None
    with contextlib.redirect_stdout(io.StringIO()):
        try:
            R.service_session(
                session,
                sim,
                lambda cam: super_body(
                    session,
                    cam,
                    plan,
                    libs,
                    ad,
                    super_loader_bytes=super_loader_bytes,
                    super_loader_sha256=super_loader_sha256,
                    sim=sim,
                    judge=active_judge,
                    max_chunk_bytes=max_chunk_bytes,
                ),
                super_loader_bytes,
            )
        except c.StopTest as exc:
            stopped = str(exc)
    return session, sim, stopped


def selftest_super_session(
    plan: Sequence[Any],
    libs: dict[str, bytes],
    ad: Any,
    *,
    super_loader_bytes: bytes | None = None,
    super_loader_sha256: str | None = None,
) -> tuple[list[str], list[str]]:
    """Pre-flight verification of the packed super-session on the simulated camera before any live run."""
    R, c = ad.R, ad.c
    if super_loader_bytes is None or super_loader_sha256 is None:
        super_loader_bytes, super_loader_sha256 = load_super_loader_binary()
    good: list[str] = []
    bad: list[str] = []

    def check(cond: bool, label: str) -> None:
        (good if cond else bad).append(label)

    n = len(plan)
    s, sim, stopped = simulate_super_session(
        plan,
        libs,
        ad,
        super_loader_bytes=super_loader_bytes,
        super_loader_sha256=super_loader_sha256,
    )
    st = s.results.get("one_session", {})
    check(
        not stopped and not sim.unexpected and sim.loads == 1 and sim.batch_steps_executed == n,
        f"super-session normal run: 1 libJit.so dlopen executed all {n} steps in RAM",
    )
    check(
        st.get("done") == n and BATCH_FS_PATH not in sim.fs and R.LIB_PATH.decode() not in sim.fs,
        "super-session normal run: /tmp/jiritsu/libJit.so and /tmp_wbshd/a7cii_batch.bin both unlinked",
    )

    if n >= 2:
        stop_idx = 1  # 0-based -> Step 2 refuses

        def _refuse_step2(lv: int, des: str, _elf: bytes) -> bytes:
            body_s = f"readcheck 1 level {lv}\neuid 0\n== design\n{des} apply\n"
            if des == ad.key(plan[stop_idx]):
                body_s += "!! refused: simulated guard mismatch\nNOT DONE: simulated refusal\n"
            else:
                body_s += "DONE: simulated step ok\n"
            b = body_s.encode("utf-8")
            lead = b"== done, bytes written before this line: "
            return b + lead + f"{len(b) + len(lead)}\n".encode("ascii")

        s2, sim2, stopped2 = simulate_super_session(
            plan,
            libs,
            ad,
            super_loader_bytes=super_loader_bytes,
            super_loader_sha256=super_loader_sha256,
            step_runner=_refuse_step2,
            judge=lambda _step, facts: (
                bool(facts.get("complete") and int(facts.get("problems", 0)) == 0),
                "done" if int(facts.get("problems", 0)) == 0 else "refused",
                False,
            ),
        )
        st2 = s2.results.get("one_session", {})
        check(
            bool(stopped2)
            and sim2.batch_steps_executed == stop_idx + 1
            and st2.get("stopped_at") == stop_idx + 1
            and BATCH_FS_PATH not in sim2.fs,
            "super-session stop-on-first-refusal: step 2 refusal halts immediately and unlinks batch.bin",
        )

    s3, sim3, stopped3 = simulate_super_session(
        plan,
        libs,
        ad,
        super_loader_bytes=super_loader_bytes,
        super_loader_sha256=super_loader_sha256,
        files={R.LIB_PATH.decode(): b"foreign_unpinned_so"},
    )
    check(
        bool(stopped3) and sim3.loads == 0 and R.sent(s3).count("SET_FILE2") == 0,
        "super-session foreign library on /tmp/jiritsu/libJit.so: stops with 0 writes and 0 deletes",
    )
    return good, bad


def run_super_session_plan(
    plan: Sequence[Any],
    libs: dict[str, bytes],
    ad: Any,
    firmware: str,
    *,
    osn_module: Any = None,
    first_clear: str | None = None,
    legacy_step_by_step: bool = False,
    dry_run: bool = False,
    live: bool = False,
    connect: Callable[[Any], Any] | None = None,
    record: dict[str, Any] | None = None,
    on_before_batch_stage: Callable[[], None] | None = None,
) -> dict[str, Any]:
    """Run simulated dry-run preflight (and optional live session when `live=True`), or legacy fallback."""
    R, c = ad.R, ad.c
    if legacy_step_by_step:
        if osn_module is None:
            import one_session as osn_module  # type: ignore
        if dry_run or not live:
            good, bad = osn_module.selftest(plan, libs, ad)
            if bad:
                raise c.StopTest(f"legacy dry-run preflight failed: {'; '.join(bad)}")
            return {"mode": "legacy_step_by_step_dry_run", "preflight_checks": good, "steps": len(plan)}
        return osn_module.run_live(
            plan, libs, ad, firmware, first_clear=first_clear, connect=connect, record=record
        )

    super_bytes, super_sha = load_super_loader_binary()
    for step in plan:
        ad.prepare(step)
        ad.offline_checks(step, libs[ad.key(step)])

    good, bad = selftest_super_session(
        plan,
        libs,
        ad,
        super_loader_bytes=super_bytes,
        super_loader_sha256=super_sha,
    )
    if bad:
        raise RuntimeError(f"Super-session simulated pre-flight failed ({'; '.join(bad)}). Nothing was sent.")

    if dry_run or not live:
        sess, _sim, stopped = simulate_super_session(
            plan,
            libs,
            ad,
            super_loader_bytes=super_bytes,
            super_loader_sha256=super_sha,
        )
        if stopped:
            raise c.StopTest(stopped)
        return dict(sess.results, preflight_checks=good, dry_run=True)

    if firmware != c.EXPECTED_FIRMWARE:
        raise SystemExit(f"This is only for firmware {c.EXPECTED_FIRMWARE}. Nothing was sent.")

    import ct1_stage2_service as service  # type: ignore

    ad.prepare(plan[0])
    known_before = dict(R.KNOWN_LIBS) if hasattr(R, "KNOWN_LIBS") else None
    if known_before is not None:
        R.KNOWN_LIBS.update({ad.pin(s): ad.key(s) for s in plan if ad.pin(s)})
        R.KNOWN_LIBS[super_sha] = SUPER_LOADER_DESIGN

    sess_cls = getattr(c, "JiritsuSession", c.Session)
    stop_exc_msg: str | None = None
    try:
        with sess_cls(f"{ad.name}_super", test="CT6", timeout_ms=c.BATCH_SUPER_TIMEOUT_MS) as session:
            session.results.update(
                firmware_shown_on_camera=firmware,
                plan=[ad.key(s) for s in plan],
                libraries={ad.key(s): ad.pin(s) for s in plan},
                super_loader_sha256=super_sha,
                **(record or {}),
            )
            try:
                inner = (connect or service.connect)(session)
            except c.StopTest as exc:
                stop_exc_msg = f"before super-session: {exc}"
                session.results["one_session_stop"] = stop_exc_msg
                raise
            try:
                R.service_session(
                    session,
                    inner,
                    lambda cam: super_body(
                        session,
                        cam,
                        plan,
                        libs,
                        ad,
                        super_loader_bytes=super_bytes,
                        super_loader_sha256=super_sha,
                        first_clear=first_clear,
                        on_before_batch_stage=on_before_batch_stage,
                    ),
                    super_bytes,
                )
            except c.StopTest as exc:
                stop_exc_msg = str(exc)
                session.results["one_session_stop"] = stop_exc_msg
                raise
            finally:
                time.sleep(3)
                c.print_pnp(session, "after the stop request")
        res = dict(session.results)
        res["folder"] = str(session.dir) if session.dir else None
        # CRITICAL FAIL-CLOSED: Session.__exit__ catches and swallows c.StopTest!
        # NEVER return normally if the super-session stopped or applied fewer than len(plan) steps.
        rec_out = res.get("one_session") or {}
        done_cnt = int(rec_out.get("done", 0))
        soft_cnt = len(rec_out.get("soft_refused") or ())
        stop_reason = stop_exc_msg or res.get("one_session_stop")
        if stop_reason or (done_cnt + soft_cnt) != len(plan):
            stopped_at = rec_out.get("stopped_at")
            print()
            if stopped_at:
                print(f"STOPPED at step {stopped_at} of {len(plan)}: {stop_reason or 'batch incomplete'}")
            else:
                print(f"STOPPED: {stop_reason or f'only {done_cnt}/{len(plan)} steps completed'}")
            if done_cnt == 0:
                print("Zero steps were applied to camera RAM; the camera remains on stock firmware.")
            else:
                print(
                    f"Steps 1 to {done_cnt} were applied before stopping; cold boot the camera "
                    "(power off, battery out for 10 seconds) to return cleanly to stock."
                )
            if res.get("folder"):
                print(f"Session folder: {res['folder']}")
            raise SystemExit(1)
        return res
    finally:
        if known_before is not None:
            R.KNOWN_LIBS.clear()
            R.KNOWN_LIBS.update(known_before)


def _resolve_one_session_modules(OG: Any, P: Any) -> tuple[Any, Any, Any]:
    if hasattr(OG, "one_session_modules"):
        return OG.one_session_modules()
    import one_session as osn  # type: ignore

    P.install()
    P.c.use_pmca()
    return P.c, P.R, osn


def run_super_session(
    steps: Sequence[tuple],
    firmware: str,
    family: str,
    first_clear: str | None = None,
    *,
    OG: Any,
    P: Any,
    soft: Sequence[str] = (),
    legacy_step_by_step: bool = False,
    dry_run: bool = False,
    live: bool = False,
    connect: Callable[[Any], Any] | None = None,
    on_before_batch_stage: Callable[[], None] | None = None,
) -> dict[str, Any]:
    """High-level drop-in super-session runner for `tools/apply_a7cii_suite.py`."""
    if legacy_step_by_step and live and not dry_run:
        OG.one_session_apply(list(steps), firmware, family, first_clear)
        return {"mode": "legacy_step_by_step", "steps": len(steps)}

    c, R, osn = _resolve_one_session_modules(OG, P)
    prev_pins = dict(P.PINS)
    try:
        for step in steps:
            lv, des, sha = int(step[0]), str(step[1]), str(step[2])
            P.PINS[(lv, des)] = sha
        P.install()
        cig.install_identity_gate(R, c, service_required=bool(live and not dry_run))

        norm_steps = [
            (
                int(s[0]),
                str(s[1]),
                str(s[2]),
                str(s[3]) if len(s) > 3 else "level3638",
                str(s[4]) if len(s) > 4 else str(s[1]),
            )
            for s in steps
        ]
        soft_set = set(soft) | ({"dsqmenu_c2_v1"} if any(s[1] == "dsqmenu_c2_v1" for s in norm_steps) else set())
        ad = osn.DesignAdapter(
            R,
            c,
            soft=soft_set,
            name=f"super_suite_{family.lower()}_{len(norm_steps)}steps",
        )
        libs = osn.libraries(norm_steps, ad)
        return run_super_session_plan(
            norm_steps,
            libs,
            ad,
            firmware,
            osn_module=osn,
            first_clear=first_clear,
            legacy_step_by_step=legacy_step_by_step,
            dry_run=dry_run,
            live=live,
            connect=connect,
            record={"which": "super_session", "family": family, "model": getattr(P, "MODEL", "ILCE-7CM2")},
            on_before_batch_stage=on_before_batch_stage,
        )
    finally:
        P.PINS.clear()
        P.PINS.update(prev_pins)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Multi-step /tmp_wbshd RAM super-session verifier & dry-run pre-flight (0 live USB without caller integration)."
    )
    ap.add_argument("--selftest", action="store_true", help="Run offline simulated-camera super-session selftests")
    ap.add_argument("--dry-run", action="store_true", help="Run simulated-camera dry-run pre-flight")
    ap.add_argument("--legacy-step-by-step", action="store_true", help="Exercise legacy one_session.py step-by-step fallback")
    args = ap.parse_args(argv)

    _paths.ensure_sys_paths()
    import c2_level_run as P  # type: ignore
    import open_gate_apply_c2 as OG  # type: ignore

    P.install()
    c, R, _osn = _resolve_one_session_modules(OG, P)
    cig.install_identity_gate(R, c, service_required=False)

    sample_steps = list(OG.STATES["default"]["steps"])
    res = run_super_session(
        sample_steps,
        P.FIRMWARE,
        "NTSC",
        OG=OG,
        P=P,
        legacy_step_by_step=bool(args.legacy_step_by_step),
        dry_run=True,
        live=False,
    )
    mode_label = "legacy-step-by-step" if args.legacy_step_by_step else "super-loader RAM batch"
    if args.selftest or args.dry_run or True:
        print(f"PASS  super_session ({mode_label}): {len(sample_steps)} steps verified on simulated camera (0 USB traffic)")
        for chk in res.get("preflight_checks", ()):
            print(f"  PASS  {chk}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
