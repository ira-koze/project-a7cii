#!/usr/bin/env python3
"""Clean-Room Builder for Wave 30 Track 1:
Universal Lab Suspend-to-RAM CP Wake-Heal Engine (cp_wake_heal_lab_c2_v1, Levels 36/37/38).

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 pwrite64 in L36,
<= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED). NEVER touches cp_wake_heal[_pal]_c2_v1!
Stages ALL outputs strictly under --out-dir (default: wave30_allfps_silicon/out).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone

_THIS = Path(__file__).resolve()
_HERE = _THIS.parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()
import build_ff60p_menu_v1 as ff  # noqa: E402

PY       = _paths.PY
KIT_CT6  = _paths.CT6_DIR
KIT_HLP  = _paths.HELPER_DIR
TEST_CT6 = _paths.CT6_DIR
TEST_HLP = _paths.HELPER_DIR
UX_DIR   = _paths.SRC_DIR
LOADER   = _paths.find_file("frame_guides_loader.c")
_DEFAULT_OUT = _paths.work_dir("build_cp_wake_heal_lab_v1") / "out"

DESIGN = "cp_wake_heal_lab_c2_v1"
WH_MAGIC = 0x4C414857  # 'WHAL' (matches xpan_stills_c2_v1 probe_wake_heal ABI!)
WH_LEAF_VA = 0x05A053E0
RW_DELTA = 0x10000

APPFW_DLSYM       = 0x165E810
APPFW_DLSYM_GOT   = 0x5BC1C10
APPFW_REC_STAT_FN = 0x285C1E0

LIBSC_ALLOC  = 0x0000EDA0
LIBSC_FREE   = 0x0000EFA4
LIBSC_CCACHE = 0x00013B9C
LIBSC_DMMCP  = 0x00013C80
LIBSC_XFER   = 0x00013D90

FORBIDDEN_NVRAM_U32 = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_RE = re.compile(r"\b(?:[bhsdqv]\d+|fpcr|fpsr)\b")


def parse_bytes4(body: str) -> bytes:
    vals = [int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", body)]
    assert len(vals) == 4 and all(0 <= v <= 255 for v in vals)
    return bytes(vals)


def parse_ram_words(path: Path) -> list[tuple[int, bytes, bytes]]:
    txt = path.read_text(encoding="utf-8")
    m = re.search(r"static\s+const\s+struct\s+ram_word\s+ram_words\[\]\s*=\s*\{(.*?)\n\};", txt, re.S)
    assert m, f"ram_words[] not found in {path}"
    rows = []
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*\{([^}]*)\}\s*,\s*\{([^}]*)\}\s*\}", m.group(1)):
        va = int(mm.group(1), 16)
        assert (va & 3) == 0
        rows.append((va, parse_bytes4(mm.group(2)), parse_bytes4(mm.group(3))))
    return rows


def _helper_dirs(out_dir: Path | None = None) -> tuple[Path, ...]:
    dirs = []
    if out_dir is not None:
        dirs.append(out_dir / "helper")
    dirs.extend([
        KIT_HLP,
        TEST_HLP,
        _paths.HELPER_DIR,
        _paths.MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper",
        _paths.MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper",
    ])
    return tuple(dirs)


def parse_dmm_records() -> list[tuple[int, int, int, bytes]]:
    path = _paths.find_file("expected_dmm_dmmwb4688_c2_v1.h", extra_dirs=_helper_dirs())
    txt = path.read_text(encoding="utf-8")
    sm = re.search(r"static\s+const\s+struct\s+dmm_site\s+dmm_sites\[\]\s*=\s*\{(.*?)\n\};", txt, re.S)
    sites = {}
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*\{([^}]*)\}\s*,\s*\{([^}]*)\}\s*\}", sm.group(1)):
        sites[int(mm.group(1), 16)] = (parse_bytes4(mm.group(2)), parse_bytes4(mm.group(3)))
    rm = re.search(r"static\s+const\s+struct\s+dmm_rec\s+dmm_recs\[\]\s*=\s*\{(.*?)\n\};", txt, re.S)
    recs = []
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*\{([^}]*)\}\s*\}", rm.group(1)):
        ra, so = int(mm.group(1), 16), int(mm.group(2), 0)
        body = bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", mm.group(3)))
        assert len(body) == 20 and body[so : so + 4] == sites[ra + so][0]
        nv = struct.unpack("<I", sites[ra + so][1])[0]
        recs.append((ra, so, nv, body))
    assert len(recs) == 4
    return recs


def collect_union_hook_spans(out_dir: Path) -> tuple[list[tuple[int, bytes]], list[str]]:
    """Collect the exact union of all non-zero-stock hook words across all Lab CP modes + all 6 co-resident peers."""
    extra_dirs = _helper_dirs(out_dir)
    candidates = [
        ("og_allfps_cp_c2_v1",       _paths.find_file("expected_words_og_allfps_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("og6k30p_scope_cp_c2_v1",   _paths.find_file("expected_words_og6k30p_scope_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("og30p_4k_cp_c2_v1",        _paths.find_file("expected_words_og30p_4k_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("scope30p_12b_cp_c2_v1",    _paths.find_file("expected_words_scope30p_12b_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("og1080_120p_cp_c2_v1",     _paths.find_file("expected_words_og1080_120p_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("og1080_hfr_cp_c2_v1",      _paths.find_file("expected_words_og1080_hfr_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("gate3_pal50_12b_cp_c2_v1", _paths.find_file("expected_words_gate3_pal50_12b_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("scope120p_cp_c2_v1",       _paths.find_file("expected_words_scope120p_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("sq240p_cp_c2_v1",          _paths.find_file("expected_words_sq240p_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("pal50_ff241_lab_c2_v1",    _paths.find_file("expected_words_pal50_ff241_lab_c2_v1.h", extra_dirs=extra_dirs)),
        ("evffill_c2_v1",            _paths.find_file("expected_words_evffill_c2_v1.h", extra_dirs=extra_dirs)),
        ("lcdfill_c2_v2",            _paths.find_file("expected_words_lcdfill_c2_v2.h", extra_dirs=extra_dirs)),
        ("focusmap_og_c2_v1",        _paths.find_file("expected_words_focusmap_og_c2_v1.h", extra_dirs=extra_dirs)),
        ("xpan_cp_c2_v1",            _paths.find_file("expected_words_xpan_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("af_spot_custom_cp_c2_v1",  _paths.find_file("expected_words_af_spot_custom_cp_c2_v1.h", extra_dirs=extra_dirs)),
        ("cineei_cp_c2_v1",          _paths.find_file("expected_words_cineei_cp_c2_v1.h", extra_dirs=extra_dirs)),
    ]
    hook_words: dict[int, bytes] = {}
    covered = []
    for name, path in candidates:
        assert path.exists(), f"Missing CP words header for {name}: {path}"
        covered.append(name)
        for va, stock, _ in parse_ram_words(path):
            if stock == b"\x00\x00\x00\x00":
                continue
            if va in hook_words:
                assert hook_words[va] == stock, f"Stock mismatch @ 0x{va:08x} in {name}"
            else:
                hook_words[va] = stock

    ordered = sorted(hook_words.items())
    spans: list[tuple[int, bytes]] = []
    i = 0
    while i < len(ordered):
        addr = ordered[i][0]
        buf = bytearray(ordered[i][1])
        j = i + 1
        while j < len(ordered) and ordered[j][0] == addr + len(buf) and len(buf) + 4 <= 12:
            buf += ordered[j][1]
            j += 1
        spans.append((addr, bytes(buf)))
        i = j
    assert len(spans) <= 96, f"Too many union hook spans: {len(spans)}"
    return spans, covered


def generate_pool_header(out_dir: Path, dst_hdr: Path) -> tuple[list[tuple[int, bytes]], list[str]]:
    spans, covered = collect_union_hook_spans(out_dir)
    dmm_recs = parse_dmm_records()

    appfw = ff.Elf64(ff.APPFW_P)
    dlsym_w   = list(appfw.words(APPFW_DLSYM, 4))
    recstat_w = list(appfw.words(APPFW_REC_STAT_FN, 2))
    assert dlsym_w == [0xF0022B10, 0xF9460A11, 0x91304210, 0xD61F0220]
    assert recstat_w == [0x9002AFA0, 0xD288EC01]

    libsc_b = _paths.LIBSENCORE.read_bytes()
    sc_pro = {
        "G_SC_ALLOC":  struct.unpack_from("<8I", libsc_b, LIBSC_ALLOC),
        "G_SC_FREE":   struct.unpack_from("<8I", libsc_b, LIBSC_FREE),
        "G_SC_CCACHE": struct.unpack_from("<8I", libsc_b, LIBSC_CCACHE),
        "G_SC_DMMCP":  struct.unpack_from("<8I", libsc_b, LIBSC_DMMCP),
        "G_SC_XFER":   struct.unpack_from("<8I", libsc_b, LIBSC_XFER),
    }

    def fmt_u32(ws) -> str:
        return ", ".join(f"0x{w:08x}u" for w in ws)

    def fmt_b(bs: bytes, pad: int) -> str:
        return ", ".join(f"0x{b:02x}" for b in bs.ljust(pad, b"\x00"))

    lines = [
        "/* Generated by tools/builders/build_cp_wake_heal_lab_v1.py. Do not edit. */",
        "#ifdef HOST_TEST",
        "typedef unsigned long long u64;",
        "typedef long long i64;",
        "typedef unsigned int u32;",
        "typedef unsigned short u16;",
        "typedef unsigned char u8;",
        "struct wh_dmm_rec { u32 rec_addr; u32 site_off; u32 new_val; u8 stock[20]; };",
        "struct wh_hook_spec { u32 addr; u16 len; u16 pad; u8 stock[12]; };",
        "#define WH_TYPES_FROM_POOL 1",
        "#endif",
        f"#define WH_MAGIC 0x{WH_MAGIC:08x}u",
        f"#define APPFW_DLSYM 0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT 0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_REC_STAT_FN 0x{APPFW_REC_STAT_FN:x}UL",
        f"#define LIBSC_ALLOC 0x{LIBSC_ALLOC:08x}UL",
        f"#define LIBSC_FREE 0x{LIBSC_FREE:08x}UL",
        f"#define LIBSC_CCACHE 0x{LIBSC_CCACHE:08x}UL",
        f"#define LIBSC_DMMCP 0x{LIBSC_DMMCP:08x}UL",
        f"#define LIBSC_XFER 0x{LIBSC_XFER:08x}UL",
        f"static const u32 G_DLSYM[4] = {{ {fmt_u32(dlsym_w)} }};",
        f"static const u32 G_RECSTAT[2] = {{ {fmt_u32(recstat_w)} }};",
    ]
    for nm, ws in sc_pro.items():
        lines.append(f"static const u32 {nm}[8] = {{ {fmt_u32(ws)} }};")

    lines.append("static const struct wh_dmm_rec WH_DMM_RECS[4] = {")
    for ra, so, nv, st in dmm_recs:
        lines.append(f"    {{ 0x{ra:08x}u, {so}u, 0x{nv:08x}u, {{ {fmt_b(st, 20)} }} }},")
    lines.append("};")

    lines.append(f"#define WH_LAB_NHOOKS {len(spans)}u")
    lines.append("static const struct wh_hook_spec WH_LAB_HOOKS[WH_LAB_NHOOKS] = {")
    for addr, sb in spans:
        lines.append(f"    {{ 0x{addr:08x}u, {len(sb)}u, 0u, {{ {fmt_b(sb, 12)} }} }},")
    lines.append("};")
    dst_hdr.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return spans, covered


def audit_zero_nvram(blob: bytes, label: str) -> None:
    for bad in FORBIDDEN_NVRAM_U32:
        if struct.pack("<I", bad) in blob:
            raise ValueError(f"forbidden NVRAM symbol 0x{bad:x} in {label}")


def parse_elf64_info(elf_path: Path):
    data = elf_path.read_bytes()
    e_shoff, = struct.unpack_from("<Q", data, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", data, 0x3A)
    shstr_off = struct.unpack_from("<Q", data, e_shoff + e_shstr * e_shent + 24)[0]
    syms = {}
    funcs = []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, sh_flags = struct.unpack_from("<IIQ", data, sh)
        sh_addr, sh_off, sh_sz, sh_link = struct.unpack_from("<QQQI", data, sh + 16)
        nm = data[shstr_off + sh_name : data.index(0, shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type in (4, 9) and sh_sz > 0:
            raise ValueError(f"forbidden relocation section {nm} in PIC block")
        if nm in (".data", ".bss", ".got", ".got.plt") and sh_sz > 0:
            raise ValueError(f"forbidden non-empty section {nm}: {sh_sz} B")
        if sh_type == 2:
            str_off = struct.unpack_from("<Q", data, e_shoff + sh_link * e_shent + 24)[0]
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, st_info, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", data, off)
                snm = data[str_off + st_name : data.index(0, str_off + st_name)].decode("ascii", "ignore")
                if snm:
                    syms[snm] = st_val
                if (st_info & 0xF) == 2 and st_size > 0:
                    funcs.append((snm, st_val, st_size))
    return syms, funcs


def compile_wake_lab_block(out_dir: Path, src_dir: Path, pool_hdr: Path) -> bytes:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=out_dir, prefix="_whlab_blk_") as td_s:
        td = Path(td_s)
        ld_p  = td / "wh_lab.ld"
        obj_p = td / "wh_lab.o"
        elf_p = td / "wh_lab.elf"
        bin_p = td / "wh_lab.bin"

        ld_p.write_text("""ENTRY(wake_heal_tick)
SECTIONS {
    . = 0x0;
    .text : {
        KEEP(*(.rodata.0hdr))
        KEEP(*(.text.1tick))
        *(.text*)
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM.*) }
}
""", encoding="utf-8")

        cc_blk = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon",
            "-Xclang", "-target-feature", "-Xclang", "-neon",
            "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
            "-mgeneral-regs-only",
            "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
            "-Oz", "-mcmodel=tiny", "-ffreestanding", "-fno-builtin",
            "-fno-stack-protector", "-fPIE", "-fno-plt", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
            f"-I{pool_hdr.parent}", f"-I{UX_DIR}", f"-I{src_dir}",
        ]
        for cmd in (
            cc_blk + ["-c", str(src_dir / "cp_wake_heal_lab_block.c"), "-o", str(obj_p)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-nostdlib", "-static", "-Wl,--build-id=none", f"-Wl,-T,{ld_p}",
             str(obj_p), "-o", str(elf_p)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"Lab Wake-Heal block build failed:\n{r.stdout}\n{r.stderr}")

        syms, funcs = parse_elf64_info(elf_p)
        assert syms.get("H") == 0, f"H offset != 0: {syms.get('H')}"
        assert syms.get("wake_heal_tick") == 0x40, f"wake_heal_tick != 0x40: {syms.get('wake_heal_tick')}"

        raw = bytearray(bin_p.read_bytes())
        while len(raw) % 8:
            raw.append(0)

        md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
        total_insns = 0
        for name, va, sz in funcs:
            insns = list(md.disasm(bytes(raw[va : va + sz]), va))
            assert sum(i.size for i in insns) == sz, f"Disassembly gap in {name}"
            total_insns += len(insns)
            for ins in insns:
                mn = ins.mnemonic.lower()
                assert mn != "adrp", f"Forbidden ADRP in {name} @ 0x{ins.address:x}"
                assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"Forbidden LSE {mn} in {name}"
                assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {mn} {ins.op_str} in {name}"
            if name == "wake_heal_tick":
                assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in insns[:12]), (
                    "wake_heal_tick did not load runtime H.data!"
                )
        audit_zero_nvram(bytes(raw), "cp_wake_heal_lab_block")
        print(f"  [PIC BLOCK] {len(raw)} B, funcs={len(funcs)}, insns={total_insns}, H=0, tick=0x40, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM")
        return bytes(raw)


def build_pb_sites():
    appfw = ff.Elf64(ff.APPFW_P)
    assert appfw.in_relro(WH_LEAF_VA, 0xC0)
    ptr_va = WH_LEAF_VA + 0xA8
    ptr_val = struct.unpack("<Q", appfw.at(ptr_va, 8))[0]
    assert ptr_val == 0x1BDE748 and appfw.relative.get(ptr_va) == ptr_val
    pb_s0 = [(0, 0, appfw.buf[:16], b"")]
    guards = []
    for off, length in ((0x10, 8), (0x60, 16)):
        va = WH_LEAF_VA + off
        stock = appfw.at(va, length)
        assert not (appfw.relocated & set(range(va, va + length)))
        guards.append((va, 0, stock, b"", va - RW_DELTA))
    pb_ptrs = [(ptr_va, ptr_va - RW_DELTA, ptr_val, "tick")]
    return pb_s0, guards, pb_ptrs


def elf_info(data: bytes) -> dict:
    phoff, = struct.unpack_from("<Q", data, 0x20)
    phent, phnum = struct.unpack_from("<HH", data, 0x36)
    loads, dyn = [], None
    for i in range(phnum):
        p_type, p_flags, p_off, p_va, _, p_fsz, _, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phent)
        if p_type == 1:
            loads.append((p_flags, p_va, p_va + p_fsz, p_off, p_fsz))
        elif p_type == 2:
            dyn = (p_off, p_fsz)
    assert dyn is not None
    tags = {}
    needed = []
    for off in range(dyn[0], dyn[0] + dyn[1], 16):
        t, v = struct.unpack_from("<qQ", data, off)
        if t == 0: break
        if t == 1: needed.append(v)
        else: tags.setdefault(t, v)
    str_va = tags[5] + tags[14]
    soname = ""
    for _, lo, hi, foff, _ in loads:
        if lo <= str_va < hi:
            pos = foff + str_va - lo
            soname = data[pos : data.index(0, pos)].decode("ascii")
            break
    return {"soname": soname, "dt_needed": len(needed), "loads": loads}


def audit_appfw_collisions(pb_ds, pb_ptrs):
    ours_write = {b for va, _, _, _ in pb_ptrs for b in range(va, va + 8)}
    ours_guard = {b for va, _, ob, _, _ in pb_ds for b in range(va, va + len(ob))}
    scanned = 0
    for pdir in (KIT_CT6 / "helper", KIT_CT6 / "helper_pp", TEST_CT6 / "helper", TEST_CT6 / "helper_pp"):
        if not pdir.is_dir(): continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            if "cp_wake_heal" in hp.name:
                continue  # Strictly mutually exclusive with Flagship cp_wake_heal[_pal]_c2_v1
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am: continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        assert b not in ours_write and not (kd != 0 and b in ours_guard), (
                            f"COLLISION with {hp.name} {arr} 0x{va:x}+{ln}"
                        )
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        assert b not in ours_write and b not in ours_guard, f"COLLISION with {hp.name} pb_ptr 0x{va:x}"
    print(f"  [COLLISION] PASS (0 collisions across {scanned} peer appFw.so headers; mutually exclusive with Flagship cp_wake_heal)")
    return scanned


def fmt16(data: bytes) -> str:
    return ", ".join(f"0x{b:02x}" for b in data.ljust(16, b"\x00"))


def run_host_tests(out_dir: Path, src_dir: Path) -> None:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    exe = _paths.host_exe(out_dir / "test_cp_wake_heal_lab_host.exe")
    test_c = _paths.find_file("test_cp_wake_heal_lab_v1.c")
    inc_hlps = [f"-I{d}" for d in _helper_dirs(out_dir) if d.is_dir()]
    cmd = [
        str(PY), "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O2",
        "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
        f"-I{out_dir}", f"-I{src_dir}", *inc_hlps,
        str(test_c), "-o", str(exe),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(f"Lab Wake-Heal host test compile failed:\n{r.stdout}\n{r.stderr}")
    r2 = subprocess.run([str(exe)], capture_output=True, text=True, env=env)
    print(r2.stdout.strip())
    if r2.returncode != 0 or "fail=0" not in r2.stdout:
        raise RuntimeError(f"Lab Wake-Heal host tests failed (rc={r2.returncode}):\n{r2.stdout}\n{r2.stderr}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", type=Path, default=_DEFAULT_OUT)
    ap.add_argument("--skip-tests", action="store_true")
    args = ap.parse_args()
    out_dir = args.out_dir.resolve()
    src_dir = _paths.SRC_DIR
    (out_dir / "helper_c2").mkdir(parents=True, exist_ok=True)
    (out_dir / "helper_pp").mkdir(parents=True, exist_ok=True)
    (out_dir / "designs").mkdir(parents=True, exist_ok=True)

    print("=== Building cp_wake_heal_lab_c2_v1 (Levels 36/37/38, Universal Lab Suspend-to-RAM Wake-Heal) ===")
    pool_hdr = out_dir / "cp_wake_heal_lab_pool.h"
    spans, covered = generate_pool_header(out_dir, pool_hdr)
    print(f"  [POOL HDR] {pool_hdr.name}: {len(spans)} union hook spans covering {len(covered)} Lab/peer CP modules + 4 DMM records")

    block_blob = compile_wake_lab_block(out_dir, src_dir, pool_hdr)
    pb_s0, pb_ds, pb_ptrs = build_pb_sites()
    scanned = audit_appfw_collisions(pb_ds, pb_ptrs)

    lines = [
        f"/* Generated by tools/builders/build_cp_wake_heal_lab_v1.py: {DESIGN}. */",
        f'#define PB_DESIGN "{DESIGN}"',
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
        "static const volatile u32 pb_ds_foff[PB_N_DS] = { " + ", ".join(f"0x{foff:07x}" for *_, foff in pb_ds) + " };",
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
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in block_blob[i : i + 16]) + ",")
    lines += ["};", ""]
    pb_h = out_dir / "helper_pp" / f"expected_pb_{DESIGN}.h"
    pb_h.write_text("\n".join(lines), encoding="ascii", newline="\n")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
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
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    pins = {}
    for lv in (36, 37, 38):
        out_so = out_dir / "helper_c2" / f"libJit_c2_level{lv}_{DESIGN}.so"
        telem = ["-DPB_DATA_WORDS=104"] if lv == 36 else []
        cmd = cc_so + [f"-DLEVEL={lv}", *telem, f'-DPB_H="{pb_h.as_posix()}"', str(LOADER), "-o", str(out_so)]
        r = subprocess.run(cmd, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        audit_zero_nvram(raw_so, out_so.name)
        assert len(raw_so) <= 65520, f"{out_so.name} exceeds 65520 B ({len(raw_so)} B)"
        ei = elf_info(raw_so)
        assert ei["soname"] == "libJit.so" and ei["dt_needed"] == 0
        pwrite_cnt = 0
        for p_flags, lo, hi, foff, fsz in ei["loads"]:
            if not (p_flags & 1): continue
            prev_x8_imm = None
            for ins in md.disasm(raw_so[foff : foff + (fsz & ~3)], lo):
                mn = ins.mnemonic.lower()
                assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"LSE {mn} in {out_so.name}"
                assert not FP_SIMD_RE.search(ins.op_str), f"FP/SIMD {mn} {ins.op_str} in {out_so.name}"
                if mn == "mov" and ins.op_str.startswith("x8, #"):
                    try: prev_x8_imm = int(ins.op_str.split("#")[1], 0)
                    except Exception: prev_x8_imm = None
                elif mn == "svc" and prev_x8_imm == 68:
                    pwrite_cnt += 1
                elif mn in ("b", "bl", "ret", "br", "blr"):
                    prev_x8_imm = None
        if lv == 36:
            assert pwrite_cnt == 0, f"L36 must have 0 pwrite64 syscalls, found {pwrite_cnt}"
        sha = hashlib.sha256(raw_so).hexdigest()
        pins[str(lv)] = {"bytes": len(raw_so), "sha256": sha}
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) "
              f"SONAME={ei['soname']} DT_NEEDED={ei['dt_needed']} pwrite64={pwrite_cnt} SHA256={sha}")

    doc = {
        "design": DESIGN,
        "version": 1,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Wave 32.2 Universal Lab Suspend-to-RAM CP Wake-Heal (DMYL Yield + Early-Resume Retry + scope120p/sq240p/pal50_ff241 Union Hooks)",
        "kind": "pb_block",
        "artifact": "appFw.so, RAM only (0 NAND, 0 NVRAM)",
        "generated_by": "tools/builders/build_cp_wake_heal_lab_v1.py",
        "mutually_exclusive_with": ["cp_wake_heal_c2_v1", "cp_wake_heal_pal_c2_v1"],
        "magic": f"0x{WH_MAGIC:08x}",
        "lab_tag": "0x42414c57",
        "leaf_va": f"0x{WH_LEAF_VA:x}",
        "tick_off": "0x40",
        "block_bytes": len(block_blob),
        "union_hook_spans": len(spans),
        "supported_cp_modules": covered + ["dmmwb4688_c2_v1"],
        "peer_appfw_headers_audited": scanned,
        "pins": pins,
    }
    (out_dir / "designs" / f"{DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    if not args.skip_tests:
        run_host_tests(out_dir, src_dir)
    print(f"\nBuilt {DESIGN} successfully (L36/37/38 all <= 65,520 B, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 pwrite64@L36)!")


if __name__ == "__main__":
    main()
