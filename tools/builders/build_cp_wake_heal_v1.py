#!/usr/bin/env python3
"""Generate and verify the Wave 21 Wake-Heal static CP restore pool.

The runtime block is deliberately self-contained.  This builder turns the already
deployed Level 5/13/16 definitions into that block's compact WH_* ABI.  It also
checks the generated LZSS stream with an independent decoder before any source is
compiled.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()


import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path


WAVE_DIR = _paths.work_dir("build_cp_wake_heal_v1")
MOD_ROOT = _paths.MOD_ROOT
UX_HDR = _paths.find_file("ux_toast_bus.h")
NATV_HDR = _paths.find_file("natv_card_bus.h")
SDY_HDR = _paths.find_file("scope_dmm_yield.h")
HELPER = (
    _paths.UPSTREAM_DIR
    / "windows"
    / "tools"
    / "camera_tests"
    / "CT6_memory_read_check"
    / "helper"
)
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
KIT_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_CT6 = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check"
KIT_CT6 = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"

APPFW_DLSYM = 0x165E810
APPFW_DLSYM_GOT = 0x5BC1C10
APPFW_REC_STAT_FN = 0x285C1E0

SPAN_CAVE = 1
SPAN_LCD = 2
MAX_RAW = 16384
MAX_SPAN = 2048

PY = Path(sys.executable)
LOADER = _paths.find_file("frame_guides_loader.c")
WH_LEAF_VA = 0x05A053E0
RW_DELTA = 0x10000
PB_DESIGN = {"NTSC": "cp_wake_heal_c2_v1", "PAL": "cp_wake_heal_pal_c2_v1"}
FORBIDDEN_NVRAM_U32 = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_RE = re.compile(r"\b(?:[bhsdqv]\d+|fpcr|fpsr)\b")


def find_helper_file(name: str) -> Path:
    for d in (
        HELPER,
        MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper",
        MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper",
    ):
        p = d / name
        if p.is_file():
            return p
    raise FileNotFoundError(f"Missing helper header {name}")


@dataclass(frozen=True)
class Region:
    name: str
    magic: int
    is_pal: int
    pool_name: str
    modules: tuple[str, ...]


REGIONS = (
    Region(
        "NTSC",
        0x4C414857,  # 'WHAL'
        0,
        "og_menu_pool_ntsc.h",
        (
            "og_multi_cp_w15_c2_v1",
            "lcdfill_c2_v2",
            "evffill_c2_v1",
            "focusmap_og_c2_v1",
            "ff60p_2f_8lane_c2_v1",
            "cineei_cp_c2_v1",
            "xpan_cp_c2_v1",
        ),
    ),
    Region(
        "PAL",
        0x50414857,  # 'WHAP'
        1,
        "og_menu_pool_pal.h",
        (
            "og_multi_cp_pal_w15_c2_v1",
            "lcdfill_c2_v2",
            "evffill_c2_v1",
            "focusmap_og_c2_v1",
            "ff60p_base_c2_v1",
            "cineei_cp_c2_v1",
            "xpan_cp_c2_v1",
        ),
    ),
)


def parse_bytes(body: str) -> bytes:
    vals = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", body)]
    if len(vals) != 4:
        raise ValueError(f"expected four bytes, got {vals!r}")
    if any(v < 0 or v > 255 for v in vals):
        raise ValueError(f"byte outside 0..255: {vals!r}")
    return bytes(vals)


def parse_ram_words(path: Path) -> list[tuple[int, bytes, bytes]]:
    text = path.read_text(encoding="utf8")
    m = re.search(
        r"static\s+const\s+struct\s+ram_word\s+ram_words\[\]\s*=\s*\{(.*?)\n\};\s*",
        text,
        re.S,
    )
    if not m:
        raise ValueError(f"ram_words[] not found in {path}")
    rows = []
    row_re = re.compile(
        r"\{\s*0x([0-9a-fA-F]+)\s*,\s*\{\s*([^}]*)\}\s*,\s*\{\s*([^}]*)\}\s*\}"
    )
    for row in row_re.finditer(m.group(1)):
        addr = int(row.group(1), 16)
        if addr & 3:
            raise ValueError(f"unaligned ram_word {addr:#x} in {path}")
        rows.append((addr, parse_bytes(row.group(2)), parse_bytes(row.group(3))))
    if not rows:
        raise ValueError(f"empty ram_words[] in {path}")
    return rows


def parse_dmm_records() -> list[tuple[int, int, int, bytes]]:
    path = find_helper_file("expected_dmm_dmmwb4688_c2_v1.h")
    text = path.read_text(encoding="utf8")
    site_text = re.search(
        r"static\s+const\s+struct\s+dmm_site\s+dmm_sites\[\]\s*=\s*\{(.*?)\n\};\s*",
        text,
        re.S,
    )
    if not site_text:
        raise ValueError(f"dmm_sites[] not found in {path}")
    sites: dict[int, tuple[bytes, bytes]] = {}
    for row in re.finditer(
        r"\{\s*0x([0-9a-fA-F]+)\s*,\s*\{\s*([^}]*)\}\s*,\s*\{\s*([^}]*)\}\s*\}",
        site_text.group(1),
    ):
        addr = int(row.group(1), 16)
        old = parse_bytes(row.group(2))
        new = parse_bytes(row.group(3))
        sites[addr] = (old, new)
    m = re.search(r"static\s+const\s+struct\s+dmm_rec\s+dmm_recs\[\]\s*=\s*\{(.*?)\n\};\s*", text, re.S)
    if not m:
        raise ValueError(f"dmm_recs[] not found in {path}")
    recs = []
    for row in re.finditer(
        r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*\{\s*([^}]*)\}\s*\}",
        m.group(1),
    ):
        rec_addr = int(row.group(1), 16)
        site_off = int(row.group(2), 0)
        body = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", row.group(3))]
        if len(body) != 20 or any(v < 0 or v > 255 for v in body):
            raise ValueError(f"bad 20-byte dmm record at {rec_addr:#x}")
        if site_off + 4 > 20:
            raise ValueError(f"bad dmm site offset {site_off}")
        site_addr = rec_addr + site_off
        if site_addr not in sites:
            raise ValueError(f"no dmm_sites entry for {site_addr:#x}")
        old, changed = sites[site_addr]
        if bytes(body)[site_off : site_off + 4] != old:
            raise ValueError(f"DMM stock mismatch at {site_addr:#x}")
        new_val = struct.unpack("<I", changed)[0]
        recs.append((rec_addr, site_off, new_val, bytes(body)))
    if len(recs) != 4:
        raise ValueError(f"expected 4 DMM records, got {len(recs)}")
    return recs


def extract_initializer(text: str, name: str) -> str:
    m = re.search(rf"{re.escape(name)}\[[^]]*\]\s*=\s*\{{(.*?)\n?\}};", text, re.S)
    if not m:
        raise ValueError(f"{name}[] not found")
    return m.group(1)


def transform_og_pool(path: Path, region: Region) -> list[str]:
    text = path.read_text(encoding="utf8")
    mode_m = re.search(r"^#define\s+OG_MODE_ID\s+(0x[0-9a-fA-F]+)u?\s*$", text, re.M)
    if not mode_m:
        raise ValueError(f"OG_MODE_ID missing from {path}")

    def arr(name: str) -> str:
        return extract_initializer(text, name)

    lines = [
        f"/* Generated by build_cp_wake_heal_v1.py from {path.name}. Do not edit. */",
        "#ifdef HOST_TEST",
        "typedef unsigned long long u64;",
        "typedef long long i64;",
        "typedef unsigned int u32;",
        "typedef unsigned short u16;",
        "typedef unsigned char u8;",
        "struct wh_dmm_rec { u32 rec_addr; u32 site_off; u32 new_val; u8 stock[20]; };",
        "struct wh_small_site { u32 addr; u8 len; u8 pad[3]; u8 stock[4]; u8 og[4]; };",
        "#define WH_TYPES_FROM_POOL 1",
        "#endif",
        f"#define WH_MAGIC {region.magic:#010x}u",
        f"#define WH_IS_PAL {region.is_pal}u",
        f"#define APPFW_DLSYM {APPFW_DLSYM:#x}UL",
        f"#define APPFW_DLSYM_GOT {APPFW_DLSYM_GOT:#x}UL",
        f"#define APPFW_REC_STAT_FN {APPFW_REC_STAT_FN:#x}UL",
        f"#define WH_DRV_MODE_ID {int(mode_m.group(1), 16):#x}u",
        "#define LIBSC_ALLOC 0x0000eda0UL",
        "#define LIBSC_FREE 0x0000efa4UL",
        "#define LIBSC_CCACHE 0x00013b9cUL",
        "#define LIBSC_DMMCP 0x00013c80UL",
        "#define LIBSC_XFER 0x00013d90UL",
        "#define LIBSC_MIN_RX 0x00014000UL",
        "static const u32 G_SC_ALLOC[8] = {" + arr("G_SC_ALLOC").strip() + "};",
        "static const u32 G_SC_FREE[8] = {" + arr("G_SC_FREE").strip() + "};",
        "static const u32 G_SC_CCACHE[8] = {" + arr("G_SC_CCACHE").strip() + "};",
        "static const u32 G_SC_DMMCP[8] = {" + (arr("G_SC_DMMCP").strip() if "G_SC_DMMCP" in text else ", ".join(f"0x{w:08x}u" for w in struct.unpack_from("<8I", _paths.LIBSENCORE.read_bytes(), 0x13c80))) + "};",
        "static const u32 G_SC_XFER[8] = {" + arr("G_SC_XFER").strip() + "};",
        "#define WH_NSMALL 11u",
        "static const struct wh_small_site WH_SMALL[WH_NSMALL] = {" + arr("OG_SMALL").rstrip() + "\n};",
        "static const u16 WH_DRV_OFFS[31] = {" + arr("OG_DRV_OFFS").strip() + "};",
        "static const u8 WH_DRV_STOCK[31] = {" + arr("OG_DRV_STOCK").strip() + "};",
        "static const u8 WH_DRV_OG[31] = {" + arr("OG_DRV_OG").strip() + "};",
        "static const u8 WH_SPLIT0_TBL[] = {" + arr("OG_SPLIT0_TBL").rstrip() + "\n};",
        "static const u8 WH_SPLIT1_TBL[] = {" + arr("OG_SPLIT1_TBL").rstrip() + "\n};",
    ]
    return lines


def appfw_prologues() -> tuple[list[int], list[int]]:
    """Read the exact deployed appFw prologue words used by runtime guards."""
    builders = _paths.REPO_ROOT / "tools" / "builders"
    os.environ["A7CII_MOD_ROOT"] = str(MOD_ROOT)
    sys.path.insert(0, str(builders))
    import build_ff60p_menu_v1 as ff  # type: ignore

    appfw = ff.Elf64(ff.APPFW_P)
    dlsym = list(appfw.words(APPFW_DLSYM, 4))
    recstat = list(appfw.words(APPFW_REC_STAT_FN, 2))
    if dlsym != [0xF0022B10, 0xF9460A11, 0x91304210, 0xD61F0220]:
        raise ValueError(f"unexpected APPFW_DLSYM prologue: {dlsym}")
    if recstat != [0x9002AFA0, 0xD288EC01]:
        raise ValueError(f"unexpected APPFW_REC_STAT_FN prologue: {recstat}")
    return dlsym, recstat


def fmt_u32(words: list[int]) -> str:
    return ", ".join(f"{w:#010x}u" for w in words)


def build_raw_spans(modules: tuple[str, ...]) -> tuple[bytes, dict[str, int]]:
    all_words: dict[int, tuple[bytes, bytes, str]] = {}
    module_counts: dict[str, int] = {}
    for design in modules:
        rows = parse_ram_words(find_helper_file(f"expected_words_{design}.h"))
        module_counts[design] = len(rows)
        for addr, stock, changed in rows:
            if addr in all_words:
                old = all_words[addr]
                if old[:2] != (stock, changed):
                    raise ValueError(
                        f"CP word conflict at {addr:#x}: {old[2]} vs {design}"
                    )
                continue
            all_words[addr] = (stock, changed, design)

    ordered = sorted((addr, *vals) for addr, vals in all_words.items())
    raw = bytearray()
    i = 0
    while i < len(ordered):
        addr, stock, changed, design = ordered[i]
        is_cave = stock == b"\0\0\0\0"
        is_lcd = design == "lcdfill_c2_v2"
        j = i + 1
        while j < len(ordered):
            naddr, nstock, nchanged, ndesign = ordered[j]
            if naddr != addr + (j - i) * 4:
                break
            if (nstock == b"\0\0\0\0") != is_cave:
                break
            if (ndesign == "lcdfill_c2_v2") != is_lcd:
                break
            if (j - i + 1) * 4 > MAX_SPAN:
                break
            j += 1

        run = ordered[i:j]
        new_bytes = b"".join(x[2] for x in run)
        old_bytes = b"" if is_cave else b"".join(x[1] for x in run)
        flags = (SPAN_CAVE if is_cave else 0) | (SPAN_LCD if is_lcd else 0)
        raw += struct.pack("<IHH", addr, len(new_bytes), flags)
        raw += new_bytes + old_bytes
        i = j
    if len(raw) > MAX_RAW:
        raise ValueError(f"L16 raw stream {len(raw)} exceeds {MAX_RAW} bytes")
    return bytes(raw), module_counts


def crc32(data: bytes) -> int:
    crc = 0xFFFFFFFF
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if crc & 1 else 0)
    return (~crc) & 0xFFFFFFFF


def lzss_encode(data: bytes) -> bytes:
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            best_len, best_dist = 0, 0
            for dist in range(1, min(i, 4096) + 1):
                ml = 0
                while ml < 18 and i + ml < n and data[i - dist + ml] == data[i + ml]:
                    ml += 1
                if ml > best_len:
                    best_len, best_dist = ml, dist
                    if ml == 18:
                        break
            if best_len >= 3:
                flags |= 1 << bit
                # The runtime decoder uses a 12-bit distance and a 4-bit
                # (length - 3) in the high nibble.
                code = ((best_len - 3) << 12) | (best_dist - 1)
                out += struct.pack("<H", code)
                i += best_len
            else:
                out.append(data[i])
                i += 1
        out[flag_pos] = flags
    return bytes(out)


def lzss_decode(src: bytes, expect_len: int) -> bytes:
    out = bytearray()
    sp = 0
    while len(out) < expect_len:
        if sp >= len(src):
            raise ValueError("truncated LZSS flags")
        flags = src[sp]
        sp += 1
        for bit in range(8):
            if len(out) >= expect_len:
                break
            if not (flags & (1 << bit)):
                if sp >= len(src):
                    raise ValueError("truncated LZSS literal")
                out.append(src[sp])
                sp += 1
            else:
                if sp + 2 > len(src):
                    raise ValueError("truncated LZSS pair")
                code = struct.unpack_from("<H", src, sp)[0]
                sp += 2
                dist = (code & 0x0FFF) + 1
                length = (code >> 12) + 3
                if dist > len(out) or len(out) + length > expect_len:
                    raise ValueError("invalid LZSS match")
                for _ in range(length):
                    out.append(out[-dist])
    if sp != len(src):
        raise ValueError(f"LZSS trailing bytes: {len(src) - sp}")
    return bytes(out)


def validate_raw(raw: bytes) -> tuple[int, int]:
    pos = 0
    spans = 0
    covered = set()
    while pos < len(raw):
        if pos + 8 > len(raw):
            raise ValueError("truncated span header")
        addr, length, flags = struct.unpack_from("<IHH", raw, pos)
        pos += 8
        if not 0 < length <= MAX_SPAN:
            raise ValueError(f"bad span length {length}")
        cave = bool(flags & SPAN_CAVE)
        need = length if cave else 2 * length
        if pos + need > len(raw):
            raise ValueError("truncated span payload")
        for off in range(0, length, 4):
            word = addr + off
            if word in covered:
                raise ValueError(f"overlapping span word {word:#x}")
            covered.add(word)
        pos += need
        spans += 1
    if pos != len(raw):
        raise ValueError("raw span length mismatch")
    return spans, len(covered)


def build_region(region: Region) -> None:
    dlsym, recstat = appfw_prologues()
    og_pool = _paths.find_file(region.pool_name, extra_dirs=(_paths.work_dir("build_og_menu_v1"), HELPER, MOD_ROOT))
    lines = transform_og_pool(og_pool, region)
    lines += [
        "static const u32 G_DLSYM[4] = {" + fmt_u32(dlsym) + "};",
        "static const u32 G_RECSTAT[2] = {" + fmt_u32(recstat) + "};",
        "#define WH_DMM_RECS_COUNT 4u",
        "static const struct wh_dmm_rec WH_DMM_RECS[WH_DMM_RECS_COUNT] = {",
    ]
    for rec_addr, site_off, new_val, stock in parse_dmm_records():
        lines.append(
            f"    {{ {rec_addr:#x}u, {site_off}u, {new_val:#x}u, "
            + "{ " + ", ".join(f"{b:#04x}" for b in stock) + " } },"
        )
    lines.append("};")

    raw, module_counts = build_raw_spans(region.modules)
    if lzss_decode(lzss_encode(raw), len(raw)) != raw:
        raise AssertionError("LZSS round-trip failed")
    compressed = lzss_encode(raw)
    spans, words = validate_raw(raw)
    lines += [
        f"/* {len(raw)} raw bytes, {spans} spans, {words} CP words, CRC32 {crc32(raw):#010x}. */",
        f"#define WH_L16_RAW_LEN {len(raw)}u",
        f"#define WH_L16_LZSS_LEN {len(compressed)}u",
        f"#define WH_L16_RAW_CRC {crc32(raw):#010x}u",
        f"static const u8 WH_L16_LZSS[{len(compressed)}] = {{",
    ]
    for i in range(0, len(compressed), 16):
        lines.append("    " + ", ".join(f"{b:#04x}" for b in compressed[i : i + 16]) + ",")
    lines += ["};", ""]
    out = WAVE_DIR / f"cp_wake_heal_pool_{region.name.lower()}.h"
    out.write_text("\n".join(lines), encoding="ascii", newline="\n")
    print(
        f"{region.name}: {out.name}: raw={len(raw)} lzss={len(compressed)} "
        f"spans={spans} words={words} crc={crc32(raw):08x}"
    )
    for design, count in module_counts.items():
        print(f"  {design}: {count} words")


def run(cmd: list[str], cwd: Path | None = None) -> str:
    proc = subprocess.run(
        [str(x) for x in cmd], cwd=cwd, capture_output=True, text=True,
        encoding="utf-8", errors="replace",
    )
    if proc.returncode:
        print("COMMAND:", " ".join(str(x) for x in cmd), file=sys.stderr)
        print(proc.stdout, file=sys.stderr)
        print(proc.stderr, file=sys.stderr)
        raise SystemExit(proc.returncode)
    return proc.stdout


def audit_zero_nvram(blob: bytes, label: str) -> None:
    for word in FORBIDDEN_NVRAM_U32:
        if struct.pack("<I", word) in blob:
            raise ValueError(f"forbidden NVRAM address {word:#010x} in {label}")
    if b"LICENSE_TYPE_" in blob:
        raise ValueError(f"forbidden license token in {label}")


def elf_symbols(blob: bytes) -> tuple[dict[str, int], list[tuple[str, int, int]], list[str]]:
    e_shoff, = struct.unpack_from("<Q", blob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", blob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", blob, e_shoff + e_shstr * e_shent + 24)
    syms: dict[str, int] = {}
    funcs: list[tuple[str, int, int]] = []
    names: list[str] = []
    for i in range(e_shnum):
        sh = struct.unpack_from("<IIQQQQIIQQ", blob, e_shoff + i * e_shent)
        end = blob.index(b"\0", shstr_off + sh[0])
        sname = blob[shstr_off + sh[0] : end].decode("ascii", "ignore")
        names.append(sname)
        if sh[1] == 2:
            str_sh = struct.unpack_from("<IIQQQQIIQQ", blob, e_shoff + sh[6] * e_shent)
            for k in range(sh[5] // 24):
                st_name, st_info, _, _, st_value, st_size = struct.unpack_from(
                    "<IBBHQQ", blob, sh[4] + 24 * k
                )
                nend = blob.index(b"\0", str_sh[4] + st_name)
                name = blob[str_sh[4] + st_name : nend].decode("ascii", "ignore")
                if name:
                    syms[name] = st_value
                if name and (st_info & 0xF) == 2 and st_size:
                    funcs.append((name, st_value, st_size))
    return syms, funcs, names


def compile_wake_block(region: Region) -> tuple[bytes, dict[str, int]]:
    import capstone

    with tempfile.TemporaryDirectory(prefix=f"wh_{region.name.lower()}_") as tmp:
        td = Path(tmp)
        for name in (
            "cp_wake_heal_block.c", "cp_wake_heal_pool.h",
            "cp_wake_heal_pool_ntsc.h", "cp_wake_heal_pool_pal.h",
        ):
            shutil.copyfile((WAVE_DIR / name) if (WAVE_DIR / name).is_file() else _paths.find_file(name), td / name)
        shutil.copyfile(UX_HDR, td / "ux_toast_bus.h")
        shutil.copyfile(NATV_HDR, td / "natv_card_bus.h")
        shutil.copyfile(SDY_HDR, td / "scope_dmm_yield.h")
        ld = td / "link.ld"
        ld.write_text(
            "ENTRY(wake_heal_tick)\nSECTIONS {\n  . = 0;\n  .text : {\n"
            "    KEEP(*(.rodata.0hdr))\n    KEEP(*(.text.1tick))\n"
            "    *(.text*) *(.rodata*)\n  }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii", newline="\n",
        )
        obj, elf, raw_path = td / "block.o", td / "block.elf", td / "block.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
            "-Xclang", "-target-feature", "-Xclang", "-neon",
            "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
            "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
            "-mno-outline-atomics", "-Oz", "-mcmodel=tiny", "-ffreestanding",
            "-fno-builtin", "-fno-stack-protector", "-fPIE", "-fno-plt",
            "-ffixed-x18", "-fno-asynchronous-unwind-tables", "-fno-jump-tables",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        if region.is_pal:
            cflags.append("-DWH_REGION_PAL")
        run([PY, "-B", "-m", "ziglang", "cc"] + cflags + ["-c", td / "cp_wake_heal_block.c", "-o", obj])
        run([
            PY, "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-nostdlib", "-static", "-Wl,--build-id=none", f"-Wl,-T,{ld}", obj, "-o", elf,
        ])
        run([PY, "-B", "-m", "ziglang", "objcopy", "-O", "binary", elf, raw_path])
        eb = elf.read_bytes()
        syms, funcs, section_names = elf_symbols(eb)
        for forbidden in (".data", ".bss", ".got", ".got.plt"):
            if forbidden in section_names:
                raise ValueError(f"forbidden section {forbidden} in PIC block")
        if any(n.startswith(".rela") for n in section_names):
            raise ValueError("forbidden relocation section in PIC block")
        if syms.get("H") != 0:
            raise ValueError(f"H must be at offset 0, got {syms.get('H')}")
        if syms.get("wake_heal_tick") != 0x40:
            raise ValueError(f"wake_heal_tick must be at 0x40, got {syms.get('wake_heal_tick')}")
        raw = bytearray(raw_path.read_bytes())
        while len(raw) % 8:
            raw.append(0)

        md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
        total_insns = 0
        for name, va, size in funcs:
            insns = list(md.disasm(bytes(raw[va : va + size]), va))
            if sum(ins.size for ins in insns) != size:
                raise ValueError(f"disassembly gap in {name}")
            total_insns += len(insns)
            for ins in insns:
                mn = ins.mnemonic.lower()
                if mn == "adrp":
                    raise ValueError(f"forbidden ADRP in {name} at {ins.address:#x}")
                if any(mn.startswith(prefix) for prefix in FORBIDDEN_LSE_PREFIXES):
                    raise ValueError(f"forbidden ARMv8.1 LSE {mn} in {name} at {ins.address:#x}")
                if FP_SIMD_RE.search(ins.op_str):
                    raise ValueError(f"forbidden FP/SIMD {mn} {ins.op_str} in {name} at {ins.address:#x}")
            if name == "wake_heal_tick" and not any(
                ins.mnemonic == "ldr" and "#0x10" in ins.op_str
                for ins in insns[:12]
            ):
                raise ValueError(
                    "wake_heal_tick does not load the runtime H.data field; "
                    "the header must remain volatile so the compiler cannot fold it to zero"
                )
        audit_zero_nvram(bytes(raw), f"{region.name} Wake-Heal block")
        print(
            f"{region.name}: block={len(raw)} B, funcs={len(funcs)}, insns={total_insns}, "
            "H=0, wake_heal_tick=0x40, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM"
        )
        (WAVE_DIR / f"cp_wake_heal_block_{region.name.lower()}.bin").write_bytes(raw)
        shutil.copyfile(elf, WAVE_DIR / f"cp_wake_heal_block_{region.name.lower()}.elf")
        return bytes(raw), {"tick": syms["wake_heal_tick"]}


def build_pb_sites() -> tuple[list[tuple[int, int, bytes, bytes]], list[tuple[int, int, bytes, bytes, int]], list[tuple[int, int, int, str]]]:
    builders = _paths.REPO_ROOT / "tools" / "builders"
    os.environ["A7CII_MOD_ROOT"] = str(MOD_ROOT)
    sys.path.insert(0, str(builders))
    import build_ff60p_menu_v1 as ff  # type: ignore

    appfw = ff.Elf64(ff.APPFW_P)
    if not appfw.in_relro(WH_LEAF_VA, 0xC0):
        raise ValueError("Wake-Heal donor leaf is not in PT_GNU_RELRO")
    ptr_va = WH_LEAF_VA + 0xA8
    ptr_val = struct.unpack("<Q", appfw.at(ptr_va, 8))[0]
    if ptr_val != 0x1BDE748 or appfw.relative.get(ptr_va) != ptr_val:
        raise ValueError(f"unexpected donor +0xa8 stock target {ptr_val:#x}")
    pb_s0 = [(0, 0, appfw.buf[:16], b"")]
    guards = []
    for off, length in ((0x10, 8), (0x60, 16)):
        va = WH_LEAF_VA + off
        stock = appfw.at(va, length)
        if appfw.relocated & set(range(va, va + length)):
            raise ValueError(f"relocated guard bytes at {va:#x}")
        guards.append((va, 0, stock, b"", va - RW_DELTA))
    pb_ptrs = [(ptr_va, ptr_va - RW_DELTA, ptr_val, "tick")]
    return pb_s0, guards, pb_ptrs


def fmt16(data: bytes) -> str:
    return ", ".join(f"{b:#04x}" for b in data.ljust(16, b"\0"))


def build_pb_header(
    design: str, block_blob: bytes,
    pb_s0: list[tuple[int, int, bytes, bytes]],
    pb_ds: list[tuple[int, int, bytes, bytes, int]],
    pb_ptrs: list[tuple[int, int, int, str]],
) -> Path:
    lines = [
        f"/* Generated by build_cp_wake_heal_v1.py: {design}. */",
        f'#define PB_DESIGN "{design}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_RW_DELTA 0x{RW_DELTA:x}",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptrs)}",
        "#define PB_N_TREE 0",
        f"#define PB_BLOCK_BYTES {len(block_blob)}",
        "static const struct pb_site pb_s0[PB_N_S0] = {",
    ]
    for off, kind, old, new in pb_s0:
        lines.append(f"    {{ 0x{off:07x}, {len(old):2d}, {kind}, {{ {fmt16(old)} }}, {{ {fmt16(new)} }} }},")
    lines += ["};", "static const struct pb_site pb_ds[PB_N_DS] = {"]
    for va, kind, old, new, _ in pb_ds:
        lines.append(f"    {{ 0x{va:07x}, {len(old):2d}, {kind}, {{ {fmt16(old)} }}, {{ {fmt16(new)} }} }},")
    lines += [
        "};",
        "static const volatile u32 pb_ds_foff[PB_N_DS] = { "
        + ", ".join(f"0x{foff:07x}" for *_, foff in pb_ds) + " };",
        "static const struct pb_ptr pb_ptr[PB_N_PTR] = {",
    ]
    for va, foff, old_target, role in pb_ptrs:
        lines.append(f"    {{ 0x{va:07x}, 0x{foff:07x}, 0x{old_target:07x}, 0x0040 }}, /* {role} */")
    lines += [
        "};",
        "static const volatile struct pb_treev pb_trees[PB_N_TREE] = { };",
        "static const u8 pb_block[PB_BLOCK_BYTES] = {",
    ]
    for i in range(0, len(block_blob), 16):
        lines.append("    " + ", ".join(f"{b:#04x}" for b in block_blob[i : i + 16]) + ",")
    lines += ["};", ""]
    path = WAVE_DIR / f"expected_pb_{design}.h"
    text = "\n".join(lines)
    path.write_text(text, encoding="ascii", newline="\n")
    return path


def elf_soname(data: bytes) -> str:
    phoff, = struct.unpack_from("<Q", data, 0x20)
    phent, phnum = struct.unpack_from("<HH", data, 0x36)
    loads: list[tuple[int, int, int]] = []
    dynamic: tuple[int, int] | None = None
    for i in range(phnum):
        p_type, _, p_off, p_va, _, p_filesz, _, _ = struct.unpack_from(
            "<IIQQQQQQ", data, phoff + i * phent
        )
        if p_type == 1:
            loads.append((p_va, p_va + p_filesz, p_off))
        elif p_type == 2:
            dynamic = (p_off, p_filesz)
    if dynamic is None:
        raise ValueError("missing PT_DYNAMIC")
    tags: dict[int, int] = {}
    needed = 0
    for off in range(dynamic[0], dynamic[0] + dynamic[1], 16):
        tag, value = struct.unpack_from("<qQ", data, off)
        if tag == 0:
            break
        if tag == 1:
            needed += 1
        else:
            tags.setdefault(tag, value)
    if needed != 0:
        raise ValueError(f"forbidden DT_NEEDED entries: {needed}")
    strtab_va = tags[5] + tags[14]
    for start, end, file_off in loads:
        if start <= strtab_va < end:
            pos = file_off + strtab_va - start
            return data[pos : data.index(0, pos)].decode("ascii")
    raise ValueError("DT_SONAME string is outside PT_LOAD")


def build_modules(region: Region) -> dict[int, tuple[str, int]]:
    import capstone

    design = PB_DESIGN[region.name]
    block_blob, _ = compile_wake_block(region)
    pb_s0, pb_ds, pb_ptrs = build_pb_sites()
    pb_h = build_pb_header(design, block_blob, pb_s0, pb_ds, pb_ptrs)
    cc_so = [
        PY, "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon",
        "-Xclang", "-target-feature", "-Xclang", "-neon",
        "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
        "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib", "-ffreestanding",
        "-fno-builtin", "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
        "-Wl,-soname,libJit.so", "-g0", "-s",
    ]
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    pins: dict[int, tuple[str, int]] = {}
    td_l38 = Path(tempfile.mkdtemp(prefix="wh_l38_"))
    try:
        rc_txt = LOADER.read_text(encoding="utf-8")
        natv_hook = (
            '#if LEVEL == 38\n'
            '#include "natv_card_bus.h"\n'
            'static void l38_clear_natv_wh(void) {\n'
            '    u64 fn_va = 0;\n'
            '    if (!pb_rd(pb_lo + NATV_UXER_LEAF_VA + 0xA8ULL, &fn_va, 8)) return;\n'
            '    if (fn_va < 0x10000ULL || (fn_va >= pb_lo && fn_va < pb_lo + 0x09900000ULL)) return;\n'
            '    u64 blk = fn_va & ~0xFFFULL;\n'
            '    u32 h32[8];\n'
            '    if (!pb_rd(blk, h32, 32) || h32[0] != NATV_UXER_MAGIC || h32[1] != 1u) return;\n'
            '    u64 hbase = (u64)h32[2] | ((u64)h32[3] << 32);\n'
            '    u64 dp    = (u64)h32[4] | ((u64)h32[5] << 32);\n'
            '    if (hbase != pb_lo || blk + (u64)h32[6] != fn_va) return;\n'
            '    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return;\n'
            '    u32 nmag = 0u, nver = 0u;\n'
            '    if (!pb_rd(dp + NATV_BUS_DATA_OFF, &nmag, 4) || !pb_rd(dp + NATV_BUS_DATA_OFF + 4ULL, &nver, 4)) return;\n'
            '    if (nmag != NATV_MAGIC || nver != NATV_VERSION) return;\n'
            '    volatile struct natv_bus *nb = (volatile struct natv_bus *)(dp + (u64)NATV_BUS_DATA_OFF);\n'
            '    (void)natv_clear_pill(nb, 8u);\n'
            '}\n'
            '#endif\n'
            'static void pb_level(void)'
        )
        assert "static void pb_level(void)" in rc_txt
        assert "    pb_run();\n    sys_close((int)pb_pm);" in rc_txt
        rc_l38_txt = rc_txt.replace("static void pb_level(void)", natv_hook, 1).replace(
            "    pb_run();\n    sys_close((int)pb_pm);",
            "    pb_run();\n#if LEVEL == 38\n    l38_clear_natv_wh();\n#endif\n    sys_close((int)pb_pm);",
            1,
        )
        rc_l38 = td_l38 / "readcheck_l38.c"
        rc_l38.write_text(rc_l38_txt, encoding="utf-8", newline="\n")
    except Exception:
        shutil.rmtree(td_l38, ignore_errors=True)
        raise
    try:
        for level in (36, 37, 38):
            out_so = WAVE_DIR / f"libJit_c2_level{level}_{design}.so"
            extra = ["-DPB_DATA_WORDS=104"] if level == 36 else (["-I", str(_paths.SRC_DIR)] if level == 38 else [])
            src_c = rc_l38 if level == 38 else LOADER
            run(cc_so + [f"-DLEVEL={level}", *extra, f'-DPB_H="{pb_h.as_posix()}"', src_c, "-o", out_so])
            data = out_so.read_bytes()
            audit_zero_nvram(data, out_so.name)
            if len(data) > 65520:
                raise ValueError(f"{out_so.name} exceeds 65,520 B ({len(data)} B)")
            builders = _paths.REPO_ROOT / "tools" / "builders"
            os.environ["A7CII_MOD_ROOT"] = str(MOD_ROOT)
            sys.path.insert(0, str(builders))
            import build_ff60p_menu_v1 as ff  # type: ignore

            so_elf = ff.Elf64(out_so)
            soname = elf_soname(data)
            if soname != "libJit.so":
                raise ValueError(f"wrong DT_SONAME on {out_so.name}: {soname!r}")
            pwrite_cnt = 0
            for _, flags, off, va, _, fsz, _, _ in so_elf.loads:
                if not (flags & 1):
                    continue
                prev_x8_imm = None
                for ins in md.disasm(data[off : off + (fsz & ~3)], va):
                    mn = ins.mnemonic.lower()
                    if any(mn.startswith(prefix) for prefix in FORBIDDEN_LSE_PREFIXES):
                        raise ValueError(f"LSE {mn} in {out_so.name} at {ins.address:#x}")
                    if FP_SIMD_RE.search(ins.op_str):
                        raise ValueError(f"FP/SIMD {mn} {ins.op_str} in {out_so.name} at {ins.address:#x}")
                    if mn == "mov" and ins.op_str.startswith("x8, #"):
                        try:
                            prev_x8_imm = int(ins.op_str.split("#")[1], 0)
                        except Exception:
                            prev_x8_imm = None
                    elif mn == "svc" and prev_x8_imm == 68:
                        pwrite_cnt += 1
                    elif mn in ("b", "bl", "ret", "br", "blr"):
                        prev_x8_imm = None
            if level == 36 and pwrite_cnt != 0:
                raise ValueError(f"L36 {out_so.name} must have 0 pwrite64 syscalls, found {pwrite_cnt}")
            digest = hashlib.sha256(data).hexdigest()
            pins[level] = (digest, len(data))
            print(f"{region.name}: L{level} {out_so.name}: {len(data)} B pwrite64={pwrite_cnt} SHA256={digest}")
        doc = {
            "design": design,
            "version": 1,
            "build": "a7c2_201",
            "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
            "title": "Wave 32.2 RAM-only CP Wake-Heal (DMYL Yield + Early-Resume Retry + DMM I-Cache Fix)",
            "kind": "pb_block",
            "artifact": "appFw.so, RAM only (0 NAND, 0 NVRAM)",
            "region": region.name,
            "magic": f"0x{region.magic:08x}",
            "leaf_va": f"0x{WH_LEAF_VA:x}",
            "tick_off": "0x40",
            "block_bytes": len(block_blob),
            "cp_modules": list(region.modules),
            "pins": {str(k): {"sha256": v[0], "bytes": v[1]} for k, v in pins.items()},
        }
        doc_text = json.dumps(doc, indent=2) + "\n"
        (WAVE_DIR / f"{design}.json").write_text(doc_text, encoding="utf8", newline="\n")

        # Read-only cross-module collision audit against deployed appFw headers (excluding self)
        ours_write = {b for va, _, _, _ in pb_ptrs for b in range(va, va + 8)}
        ours_guard = {b for va, _, ob, _, _ in pb_ds for b in range(va, va + len(ob))}
        scanned = 0
        for pdir in (TEST_CT6 / "helper", TEST_CT6 / "helper_pp", KIT_CT6 / "helper", KIT_CT6 / "helper_pp"):
            if not pdir.is_dir():
                continue
            for hp in sorted(pdir.rglob("expected_*.h")):
                if "cp_wake_heal" in hp.name:
                    continue
                txt = hp.read_text(encoding="utf-8", errors="replace")
                if '"appFw.so"' not in txt:
                    continue
                scanned += 1
                for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                    am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                    if not am:
                        continue
                    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                        va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                        for b in range(va, va + ln):
                            if b in ours_write or (kd != 0 and b in ours_guard):
                                raise ValueError(f"COLLISION with {hp.name} {arr} 0x{va:x}+{ln}")
                pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
                if pm:
                    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                        va = int(m.group(1), 16)
                        for b in range(va, va + 8):
                            if b in ours_write or b in ours_guard:
                                raise ValueError(f"COLLISION with {hp.name} pb_ptr 0x{va:x}")
        print(f"{region.name}: collision audit PASS (0 collisions across {scanned} peer appFw headers)")
    finally:
        shutil.rmtree(td_l38, ignore_errors=True)
    return pins


def run_host_tests(region: Region) -> None:
    exe = _paths.host_exe(WAVE_DIR / f"test_cp_wake_heal_{region.name.lower()}.exe")
    cmd = [
        PY, "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra",
        "-Werror", "-Wno-unused-function", f"-I{WAVE_DIR}", f"-I{_paths.SRC_DIR}", f"-I{WAVE_DIR.parent}",
    ]
    if region.is_pal:
        cmd.append("-DWH_REGION_PAL")
    cmd += [_paths.find_file("test_cp_wake_heal_v1.c"), "-o", exe]
    run(cmd, WAVE_DIR)
    out = run([exe], WAVE_DIR)
    print(out.strip())
    if "FAIL=0" not in out:
        raise ValueError(f"{region.name} host suite failed")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--region", choices=("NTSC", "PAL", "both"), default="both")
    ap.add_argument("--pools-only", action="store_true")
    args = ap.parse_args()
    selected = REGIONS if args.region == "both" else tuple(r for r in REGIONS if r.name == args.region)
    for region in selected:
        build_region(region)
    wrapper = (
        "/* Generated by build_cp_wake_heal_v1.py. Do not edit. */\n"
        "#ifdef WH_REGION_PAL\n"
        '#include "cp_wake_heal_pool_pal.h"\n'
        "#else\n"
        '#include "cp_wake_heal_pool_ntsc.h"\n'
        "#endif\n"
    )
    (WAVE_DIR / "cp_wake_heal_pool.h").write_text(wrapper, encoding="ascii", newline="\n")
    if args.pools_only:
        return 0

    all_pins: dict[str, dict[int, tuple[str, int]]] = {}
    for region in selected:
        run_host_tests(region)
        all_pins[PB_DESIGN[region.name]] = build_modules(region)
    print("Wake-Heal pins:")
    for design, pins in all_pins.items():
        for level, (digest, size) in pins.items():
            print(f"  ({level}, {design}): {digest!r},  # {size} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
