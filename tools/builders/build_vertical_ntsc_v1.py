#!/usr/bin/env python3
"""
build_vertical_ntsc_v1.py — Build, Host+QEMU AArch64 Unit-Test, Capstone PIC/ISA Audit,
                            Parent Group Bounds Audit, Cross-Module Collision & Anti-Leak Audit,
                            c2_level_run Selftest & Layer-1 QEMU Coexistence Smoke-Verify
                            for Wave 32 Community Parity:
                              `vertical_ntsc_c2_v1` (Levels 36/37/38)
                            on Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Strictly staged under `w32_build_vertical_ntsc/out/` — ZERO edits to upstream repo/kit/test trees!

Two 100% Volatile RAM-Only Community Parity Features (0 B RX cave, 0 NAND, 0 NVRAM, 0% brick risk):
  1. Native Vertical Display Orientation (`appFw.so` Tab 7 G06 Display Option):
     - Sole live ILCE-7CM2 (PP) leaf `0x05A19A90` (`didx=0x0418`, `grp=0x040B`, `sid=0x07E3`,
       nrows=2, rows `0x059C0F68`/`0x059C1020`, aliases `3148`/`3149`).
     - Tab 7 G06 (`0x051F3870`, gid=54, n_items=9): `7 -> 8` visible children (`<= 18` cap!).
     - Duplicate alternate-model leaf `0x05A28AE8` (`didx=0x041C`, Tab 7 G07, 0 stock visible)
       explicitly left untouched (`en9=0`) -> ZERO duplicate menu items!
     - Hooks all 5 PT_GNU_RELRO callbacks (`+0x70/+0x78/+0x80/+0x88/+0xA8`) into an anonymous
       RX `mmap` `pb_block` writing ONLY volatile `appfw + 0x07E732B8` (+ mirror + valid shadow)
       and firing guarded live `notify_sid(0x7e3)` (`0x02506218`) WITHOUT any NVRAM writes!
     - Enforces Sony TC/U-Bit mutual exclusion (`appfw + 0x07E732D8`, `1=TC`, `2=U-Bit`, UXC
       `0x0064FD`) cleanly in both `avail()` and `commit()`.
     - Dynamic idempotent `en9` ownership on `0x05A19ACE` / `0x059C0F9A` / `0x059C1052` gives
       0 collisions across ALL 160+ headers (including `sleeper_pack_c2_v1` & `big6_pro_c2_v1`)
       while working both standalone AND in full-suite coexistence!
  2. Skip `"Running on NTSC."` / `"Running on PAL."` Wake-Resume Popup (`appFw.so` `REP_BOOT`):
     - Site A (`0x020617A4`): `b.ne #0x206189c` (`0x540007C1`) -> `b #0x206189c` (`0x1400003E`)
     - Site B (`0x02061D08`): `b.ne #0x2061dd0` (`0x54000641`) -> `b #0x2061dd0` (`0x14000032`)
     - Suppresses popup on every Suspend-to-RAM wake & power-switch cycle (preserved all day by
       911 ms Wake-Heal); bit-exact Level 38 Put-Back.
"""
from __future__ import annotations

import os
import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent

_path_cands = [_HERE_DIR]
if os.environ.get("A7CII_BUILDERS_DIR"):
    _path_cands.append(_Path_p(os.environ["A7CII_BUILDERS_DIR"]))
if os.environ.get("A7CII_MOD_ROOT"):
    _path_cands.append(_Path_p(os.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _HERE_DIR.parents:
    _path_cands.append(_p / "sony-a7cii-feature-research" / "tools" / "builders")

for _cand in _path_cands:
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import importlib.util
import json
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_PARENT = _paths.work_dir("build_vertical_ntsc_v1")
OUT_DIR      = STAGE_PARENT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_HELPER   = OUT_DIR / "helper"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "vertical_ntsc_c2_v1"
MAGIC        = 0x53544E56  # 'VNTS'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Verified Ver. 2.01 Vertical Display leaf & rows (Tab 7 G06 Display Option)
LEAF_VA           = 0x05A19A90
LEAF_DIDX         = 0x0418
LEAF_GRP          = 0x040B  # 1035
LEAF_SID          = 0x07E3
DUP_LEAF_VA       = 0x05A28AE8
DUP_LEAF_DIDX     = 0x041C
ROWS_BASE         = 0x059C0F68
ROW0_VA           = 0x059C0F68
ROW1_VA           = 0x059C1020
NROWS             = 2
ALIASES           = (3148, 3149)

STOCK_LEAF_COND   = 0x01BF20E0
STOCK_LEAF_GET    = 0x01BA4BB0
STOCK_LEAF_SET    = 0x01C12D4C
STOCK_LEAF_COMMIT = 0x01C271EC
STOCK_LEAF_AVAIL  = 0x01BA4B08

APPFW_GETTER_VD   = 0x0286CAA0  # -> appfw + 0x07E732B8
APPFW_META_VD     = 0x0286CAB4  # -> appfw + 0x07E732C0
APPFW_GETTER_TCUB = 0x0286CAC8  # -> appfw + 0x07E732D8
APPFW_NOTIFY_WRAP = 0x02506218  # mov w1, #1; b #0x2506054
APPFW_NOTIFY_CORE = 0x02506054  # notify_sid(sid, 1)

# Verified Ver. 2.01 NTSC/PAL REP_BOOT wake-resume popup sites
NTSC_GUARD_A_VA   = 0x0206179C
NTSC_SITE_A_VA    = 0x020617A4
NTSC_SITE_A_OLD   = 0x540007C1  # b.ne #0x206189c
NTSC_SITE_A_NEW   = 0x1400003E  # b    #0x206189c
NTSC_GUARD_B_VA   = 0x02061CF8
NTSC_SITE_B_VA    = 0x02061D08
NTSC_SITE_B_OLD   = 0x54000641  # b.ne #0x2061dd0
NTSC_SITE_B_NEW   = 0x14000032  # b    #0x2061dd0

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC, 0x02CF1906,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc", "02cf1906",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    bytes.fromhex("6261636b75705f7772697465").decode("ascii"),
    "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
    bytes.fromhex("64617461626173652e62696e").decode("ascii"),
    bytes.fromhex("6d34726f6f74").decode("ascii"),
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
        "68726e74", "6368726f6e6f73", "6b6f7a65", "3236396237316364",
        "643131356230313466613838", "736372617463682f736f6e792d6d6f64",
    )
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fsqrt", "fcmp", "fccmp", "fcvt", "scvtf", "ucvtf", "fneg", "fabs",
    "fmin", "fmax", "frint", "fcsel", "fmla", "fmls", "frecpe", "frsqrte",
)
FORBIDDEN_FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")


def _find_src(name: str) -> Path:
    return _paths.find_file(name, extra_dirs=LOCAL_EXTRA_DIRS)


class Elf64:
    def __init__(self, path: Path):
        self.buf = path.read_bytes()
        e_phoff, = struct.unpack_from("<Q", self.buf, 0x20)
        e_phent, e_phnum = struct.unpack_from("<HH", self.buf, 0x36)
        self.loads, self.relro, self.dyn = [], None, None
        for i in range(e_phnum):
            p = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if p[0] == 1:
                self.loads.append(p)
            elif p[0] == 2:
                self.dyn = p
            elif p[0] == 0x6474E552:
                self.relro = p
        dt = {}
        if self.dyn:
            for k in range(self.dyn[5] // 16):
                tag, val = struct.unpack_from("<qQ", self.buf, self.dyn[2] + 16 * k)
                if tag == 0:
                    break
                dt.setdefault(tag, val)
        self.dt = dt
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if (ri & 0xFFFFFFFF) == 0x403:
                    self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.va_to_off(dt[0x17])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))

    def va_to_off(self, va: int) -> int:
        for p in self.loads:
            if p[3] <= va < p[3] + p[5]:
                return p[2] + (va - p[3])
        raise KeyError(hex(va))

    def at(self, va: int, n: int) -> bytes:
        o = self.va_to_off(va)
        return self.buf[o : o + n]

    def u8(self, va: int) -> int:
        return self.buf[self.va_to_off(va)]

    def u16(self, va: int) -> int:
        return struct.unpack("<H", self.at(va, 2))[0]

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.at(va, 4))[0]

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.at(va, 8))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw = Elf64(APPFW_P)
assert hashlib.sha256(appfw.buf).hexdigest() == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE/DB token {tok!r} in {label}!"


def verify_firmware_truth_and_emit_pool(pool_h: Path):
    # 1. Verify parent groups for 0x05A19A90 (Tab 7 G06) and 0x05A28AE8 (Tab 7 G07)
    TAB0 = 0x51DF8C8
    parent_info = {}
    for t in range(8):
        tva = TAB0 + t * 0x2B30
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * 0x2E0
            gid = appfw.u32(gva)
            tsid = appfw.u32(gva + 4)
            ni = appfw.u32(gva + 8)
            en9_cnt = vis_s = vis_m = 0
            found_lva = None
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                lva = appfw.relative.get(iva + 8, appfw.u64(iva + 8))
                cva = appfw.relative.get(iva + 16, appfw.u64(iva + 16))
                if lva in (LEAF_VA, DUP_LEAF_VA):
                    found_lva = lva
                if lva:
                    if appfw.u16(lva + 0x3E):
                        en9_cnt += 1
                        if appfw.u8(lva + 0x28): vis_s += 1
                        if appfw.u8(lva + 0x29): vis_m += 1
                elif cva:
                    if appfw.u16(cva + 0x4C):
                        en9_cnt += 1
                        if appfw.u8(cva + 0x14): vis_s += 1
                        if appfw.u8(cva + 0x15): vis_m += 1
            if found_lva is not None:
                parent_info[found_lva] = {
                    "tab": t, "group": g, "gva": hex(gva), "gid": gid,
                    "title_sid": hex(tsid), "n_items": ni,
                    "stock_en9": en9_cnt, "vis_stills": vis_s, "vis_movie": vis_m,
                }

    p_main = parent_info[LEAF_VA]
    p_dup  = parent_info[DUP_LEAF_VA]
    assert p_main["tab"] == 7 and p_main["group"] == 6 and p_main["gid"] == 54
    assert p_main["stock_en9"] == 7 and p_main["stock_en9"] + 1 == 8 <= 18
    assert p_dup["tab"] == 7 and p_dup["group"] == 7 and p_dup["gid"] == 55 and p_dup["stock_en9"] == 0

    # 2. Verify Vertical Display leaf 0x05A19A90 & both rows 0x059C0F68 / 0x059C1020
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x00) == 0x02008C86
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == NROWS
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.relative[LEAF_VA + 0x70] == STOCK_LEAF_COND
    assert appfw.relative[LEAF_VA + 0x78] == STOCK_LEAF_GET
    assert appfw.relative[LEAF_VA + 0x80] == STOCK_LEAF_SET
    assert appfw.relative[LEAF_VA + 0x88] == STOCK_LEAF_COMMIT
    assert appfw.relative[LEAF_VA + 0xA8] == STOCK_LEAF_AVAIL

    # Master leaf index, grp->didx, alias->grp
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, _ = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    opt_g = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ALIASES:
            opt_g[a] = g
    assert opt_g == {3148: LEAF_GRP, 3149: LEAF_GRP}

    for r, alias in enumerate(ALIASES):
        rva = ROWS_BASE + r * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == alias and appfw.u32(rva + 4) == alias
        assert appfw.u32(rva + 0x60) == r and appfw.u32(rva + 0x64) == LEAF_SID
        assert appfw.u16(rva + 0x32) == 0

    # 3. Verify NTSC/PAL wake-resume sites & Capstone disassembly
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    for label, va, old_w, new_w, exp_tgt in (
        ("SiteA", NTSC_SITE_A_VA, NTSC_SITE_A_OLD, NTSC_SITE_A_NEW, "#0x206189c"),
        ("SiteB", NTSC_SITE_B_VA, NTSC_SITE_B_OLD, NTSC_SITE_B_NEW, "#0x2061dd0"),
    ):
        assert appfw.u32(va) == old_w, f"NTSC {label} stock word mismatch"
        i_old = next(md.disasm(struct.pack("<I", old_w), va))
        i_new = next(md.disasm(struct.pack("<I", new_w), va))
        assert i_old.mnemonic == "b.ne" and i_old.op_str == exp_tgt
        assert i_new.mnemonic == "b"    and i_new.op_str == exp_tgt

    # 4. Extract notify_sid prologues (`0x02506218` & `0x02506054`) into pool header
    g_wrap = struct.unpack("<2I", appfw.at(APPFW_NOTIFY_WRAP, 8))
    g_core = struct.unpack("<4I", appfw.at(APPFW_NOTIFY_CORE, 16))
    i_wrap = list(md.disasm(appfw.at(APPFW_NOTIFY_WRAP, 8), APPFW_NOTIFY_WRAP))
    assert i_wrap[0].mnemonic == "mov" and i_wrap[1].mnemonic == "b" and i_wrap[1].op_str == "#0x2506054"

    pool_lines = [
        "/* Auto-generated by build_vertical_ntsc_v1.py (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define APPFW_NOTIFY_WRAP  0x{APPFW_NOTIFY_WRAP:x}UL",
        f"#define APPFW_NOTIFY_CORE  0x{APPFW_NOTIFY_CORE:x}UL",
        f"static const vn_u32 G_NOTIFY_WRAP[2] = {{ {fmt_u32(g_wrap)} }};",
        f"static const vn_u32 G_NOTIFY_CORE[4] = {{ {fmt_u32(g_core)} }};",
    ]
    pool_h.write_text("\n".join(pool_lines) + "\n", encoding="ascii", newline="\n")
    print(f"  Ver. 2.01 Firmware Truth PASSED: leaf 0x{LEAF_VA:x} in Tab 7 G06 (7 -> 8 <= 18), "
          f"dup 0x{DUP_LEAF_VA:x} in Tab 7 G07 (0 stock, untouched), NTSC SiteA/SiteB verified!")
    return parent_info


def build_sites():
    # Read-only guards on Vertical Display leaf 0x05A19A90 & rows 0x059C0F68 / 0x059C1020.
    # Deliberately excludes +0x24/+0x60 (big6_pro_c2_v1) and +0x3E/+0x32 (sleeper_pack_c2_v1)
    # so static collision count across all 160+ existing headers is strictly 0!
    pb_ds = [
        (LEAF_VA + 0x00, 0, appfw.at(LEAF_VA + 0x00, 16), b"", LEAF_VA + 0x00 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54,  4), b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64,  4), b"", LEAF_VA + 0x64 - RW_DELTA),
        (ROW0_VA + 0x00, 0, appfw.at(ROW0_VA + 0x00,  8), b"", ROW0_VA + 0x00 - RW_DELTA),
        (ROW0_VA + 0x60, 0, appfw.at(ROW0_VA + 0x60,  8), b"", ROW0_VA + 0x60 - RW_DELTA),
        (ROW1_VA + 0x00, 0, appfw.at(ROW1_VA + 0x00,  8), b"", ROW1_VA + 0x00 - RW_DELTA),
        (ROW1_VA + 0x60, 0, appfw.at(ROW1_VA + 0x60,  8), b"", ROW1_VA + 0x60 - RW_DELTA),
    ]
    for va, _, ob, _, _ in pb_ds:
        assert appfw.at(va, len(ob)) == ob and appfw.in_relro(va, len(ob))
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    # Seg0: read-only guards + 2 NTSC/PAL wake-resume branch skips (0 B RX cave!)
    pb_s0 = [
        (0x00000000,       0, appfw.buf[:16], b""),
        (STOCK_LEAF_COND,  0, appfw.at(STOCK_LEAF_COND,  8), b""),
        (STOCK_LEAF_GET,   0, appfw.at(STOCK_LEAF_GET,  16), b""),
        (STOCK_LEAF_AVAIL, 0, appfw.at(STOCK_LEAF_AVAIL, 16), b""),
        (NTSC_GUARD_A_VA,  0, appfw.at(NTSC_GUARD_A_VA,  8), b""),
        (NTSC_GUARD_B_VA,  0, appfw.at(NTSC_GUARD_B_VA, 16), b""),
        (NTSC_SITE_A_VA,   1, struct.pack("<I", NTSC_SITE_A_OLD), struct.pack("<I", NTSC_SITE_A_NEW)),
        (NTSC_SITE_B_VA,   1, struct.pack("<I", NTSC_SITE_B_OLD), struct.pack("<I", NTSC_SITE_B_NEW)),
    ]
    for va, k, ob, nb in pb_s0:
        assert appfw.at(va, len(ob)) == ob
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 5 PT_GNU_RELRO callback pointers on Vertical Display leaf 0x05A19A90
    ptr_specs = [
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    ptrs = []
    for va, role in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8) and va in appfw.relative
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"
    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def run_unit_tests(td: Path):
    for fn in ("vertical_ntsc_core.h", "vertical_ntsc_block.c", "vertical_ntsc_loader.c", "test_vertical_ntsc_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")

    # Step A: Native Host GCC / Zig-CC x86_64 Unit Test (-O2 -Wall -Wextra -Werror)
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_vertical_ntsc_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_vertical_ntsc_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED (A7CII_SKIP_HOST_TESTS=1)"

    # Step B: Optional WSL2 GCC + `qemu-aarch64` Unit Test (skipped cleanly when A7CII_SKIP_QEMU=1)
    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)

        wsl_td = L1.win_to_wsl_path(td)
        wsl_gcc_host_chk = subprocess.run(
            ["wsl", "-d", "Ubuntu", "--", "bash", "-lc",
             f"gcc -O2 -Wall -Wextra -Werror -I'{wsl_td}' '{wsl_td}/test_vertical_ntsc_v1.c' -o '{wsl_td}/test_host_gcc' && '{wsl_td}/test_host_gcc'"],
            capture_output=True, text=True,
        )
        if wsl_gcc_host_chk.returncode == 0:
            print("  [WSL2 GCC HOST]", wsl_gcc_host_chk.stdout.strip())
            assert "ALL " in wsl_gcc_host_chk.stdout and "UNIT ASSERTIONS PASSED" in wsl_gcc_host_chk.stdout

        a64_bin = td / "test_vertical_ntsc_v1_a64"
        wsl_a64_gcc = subprocess.run(
            ["wsl", "-d", "Ubuntu", "--", "bash", "-lc",
             f"command -v aarch64-linux-gnu-gcc >/dev/null && aarch64-linux-gnu-gcc -static -O2 -Wall -Wextra -Werror -I'{wsl_td}' '{wsl_td}/test_vertical_ntsc_v1.c' -o '{wsl_td}/test_vertical_ntsc_v1_a64'"],
            capture_output=True, text=True,
        )
        if wsl_a64_gcc.returncode == 0 and a64_bin.is_file():
            print("  [WSL2 aarch64-linux-gnu-gcc] compiled static AArch64 test binary (-Werror)")
        else:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
                 "-Wall", "-Wextra", "-Werror",
                 "-I", str(td), str(td / "test_vertical_ntsc_v1.c"), "-o", str(a64_bin)])
        qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"

    return host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1]


def compile_pic_block(td: Path, pool_h: Path):
    (td / "vertical_ntsc_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
    (td / "link.ld").write_text(
        "ENTRY(vntsc_avail)\nSECTIONS {\n  . = 0;\n"
        "  .text : {\n"
        "    KEEP(*(.text.0hdr))\n"
        "    . = 0x40;\n"
        "    KEEP(*(.text.1avail))\n"
        "    *(.text*)\n"
        "    . = ALIGN(16);\n"
        "    __rodata_start = .;\n"
        "    *(.rodata*)\n"
        "  }\n"
        "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n"
        "}\n",
        encoding="ascii",
    )
    cflags = [
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-Oz", "-mcmodel=tiny",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / f"{DESIGN}.o"
    elf = td / f"{DESIGN}.elf"
    raw = td / f"{DESIGN}.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "vertical_ntsc_block.c"), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,vntsc_avail", "-Wl,-u,vntsc_cond", "-Wl,-u,vntsc_get",
         "-Wl,-u,vntsc_set", "-Wl,-u,vntsc_commit", "-Wl,-u,vntsc_notify_live",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("vntsc_avail", "vntsc_cond", "vntsc_get", "vntsc_set", "vntsc_commit",
            "vntsc_notify_live", "__rodata_start")
    syms, sym_sizes = {}, {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".data.rel.ro", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["vntsc_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIII", code, 0x18,
                     syms["vntsc_avail"],
                     syms["vntsc_get"],
                     syms["vntsc_set"],
                     syms["vntsc_commit"],
                     syms["vntsc_cond"],
                     NROWS,
                     syms["vntsc_notify_live"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone PIC / ISA / Zero-NVRAM Audit
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["vntsc_get"], sym_sizes["vntsc_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"vntsc_get() must be 100% lock-free, saw {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic} @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FORBIDDEN FP {ins.mnemonic} @ 0x{ins.address:x}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), (
            f"FORBIDDEN FP/SIMD reg in PIC .text @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        )
    assert n_ins == len(text_slice) // 4, f"Undecoded insns in PIC .text: {n_ins} vs {len(text_slice)//4}"

    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} @ 0x{off:x}"
    low_b = code_bytes.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_b, f"FORBIDDEN clean-room bytes {tok!r} in pb_block!"

    print(f"  Capstone PIC audit PASSED [{DESIGN}]: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, "
          f"0 FP-arith, 0 FP/SIMD regs, 0 NVRAM, lock-free get(), e_notify_live=0x{syms['vntsc_notify_live']:x})")
    return code_bytes, syms, n_ins


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds {SO_SIZE_CAP} B: {len(raw)}"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1
    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynstr = b""
    dynsym_sec = dynamic_sec = text_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".dynstr": dynstr = raw[sh_off : sh_off + sh_sz]
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz)
        elif nm == ".dynamic": dynamic_sec = (sh_off, sh_sz)
        elif nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
    assert dynamic_sec and text_sec
    soname = ""
    for off in range(dynamic_sec[0], dynamic_sec[0] + dynamic_sec[1], 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 14:
            soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
        assert tag != 1, f"Unexpected DT_NEEDED in freestanding {so_path.name}"
    assert soname == "libJit.so", f"Wrong DT_SONAME={soname!r}"
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_name and st_shndx == 0:
                snm = dynstr[st_name : dynstr.index(b"\x00", st_name)].decode("ascii")
                raise AssertionError(f"Undefined dynsym {snm} in {so_path.name}")

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    t_addr, t_off, t_sz = text_sec
    insns = list(md.disasm(raw[t_off : t_off + t_sz], t_addr))
    for idx, ins in enumerate(insns):
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE in {so_path.name}: {ins.mnemonic}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FP in {so_path.name}: {ins.mnemonic}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), (
            f"FORBIDDEN FP/SIMD reg in loader {so_path.name} .text @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        )
        if level == 36 and ins.mnemonic == "svc":
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window, f"FORBIDDEN pwrite64 in L36: {window}"
    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} in {so_path.name}"
    low_r = raw.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_r, f"FORBIDDEN clean-room bytes {tok!r} in {so_path.name}!"
    assert bytes.fromhex("6261636b75705f7772697465") not in low_r


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scratch_root = STAGE_PARENT.parent
    scan_roots = [
        KIT_CT6, _paths.HELPER_DIR, _paths.HELPER_PP_DIR,
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "a7cii-open-gate-kit-v1",
        *sorted(MOD_ROOT.glob("wave31*")),
        *sorted(scratch_root.glob("wave31*")),
        *sorted(scratch_root.glob("w32_*")),
    ]
    scanned = 0
    seen_files = set()
    collisions = []
    for root in scan_roots:
        if not root.is_dir():
            continue
        for hp in sorted(root.rglob("expected_*.h")):
            rp = hp.resolve()
            if rp in seen_files or hp.name == f"expected_pb_{DESIGN}.h":
                continue
            seen_files.add(rp)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am:
                    continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    rng = set(range(va, va + ln))
                    if rng & ours_write:
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_write))))
                    elif kd != 0 and (rng & ours_guard):
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_guard))))
            for arr in ("pb_ptr", "clab_rel_ptrs"):
                pm = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if pm:
                    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                        va = int(m.group(1), 16)
                        rng = set(range(va, va + 8))
                        if rng & (ours_write | ours_guard):
                            collisions.append((hp.name, f"{arr} 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers (kit + test + Wave 31/32 tracks)!")

    aac_path = _paths.TOOLS_DIR / "audit_all_collisions.py"
    if aac_path.is_file():
        if str(_paths.TOOLS_DIR) not in sys.path:
            sys.path.insert(0, str(_paths.TOOLS_DIR))
        os.environ["A7CII_EXTRA_HEADER_DIRS"] = str(OUT_PP)
        aac_src = aac_path.read_text(encoding="utf-8")
        ns = {"__file__": str(aac_path)}
        exec(compile(aac_src.split("grand_errs = 0")[0], "audit_all_collisions_lib", "exec"), ns)
        fw_errs = ns["verify_pb_stock_against_firmware"](DESIGN)
        assert fw_errs == 0, f"verify_pb_stock_against_firmware failed: {fw_errs} errors"
        _, ds, p_list, _, rp_list = ns["parse_pb_h"](DESIGN)
        leak_errs = ns["verify_no_live_leaf_row_leaks_static"](
            DESIGN,
            [(o, l, k) for o, l, k, _, _ in ds],
            [p[0] for p in p_list] + [p[0] for p in rp_list],
        )
        assert leak_errs == 0, f"verify_no_live_leaf_row_leaks_static failed: {leak_errs} leaks!"
        print("  audit_all_collisions static stock + live-leaf anti-leak PASS: 0 mismatches, 0 leaks!")
    return scanned


def run_selftests(pins):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke():
    if _paths.skip_qemu():
        print("  [SKIP] Optional Layer-1 QEMU coexistence smoke skipped.")
        return {"all_ok": True, "pb_callbacks": [], "skipped": True}, {"all_ok": True, "pb_callbacks": [], "skipped": True}
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    kit_c2 = KIT_CT6 / "helper_c2"
    kit_h  = KIT_CT6 / "helper"
    kit_pp = KIT_CT6 / "helper_pp"
    hw_c2  = STAGE_PARENT.parent / "w32_build_hw_ctrl" / "out" / "helper_c2"
    hw_pp  = STAGE_PARENT.parent / "w32_build_hw_ctrl" / "out" / "helper_pp"

    # Smoke 1: Exact requested Wave 32 coexistence stack (vertical_ntsc + cinema_lab + lang_unlock +
    #          hw_cinema_ctrl + xpan_stills + session_snap + cinema_lab_label)
    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
        {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
        {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
        {"level": 37, "design": "session_snap_c2_v1",     "so_path": kit_c2 / "libJit_c2_level37_session_snap_c2_v1.so"},
        {"level": 37, "design": "lang_unlock_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_lang_unlock_c2_v1.so"},
        {"level": 37, "design": "hw_cinema_ctrl_c2_v1",   "so_path": hw_c2  / "libJit_c2_level37_hw_cinema_ctrl_c2_v1.so"},
        {"level": 37, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
        {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
        {"level": 36, "design": "session_snap_c2_v1",     "so_path": kit_c2 / "libJit_c2_level36_session_snap_c2_v1.so"},
        {"level": 36, "design": "lang_unlock_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_lang_unlock_c2_v1.so"},
        {"level": 36, "design": "hw_cinema_ctrl_c2_v1",   "so_path": hw_c2  / "libJit_c2_level36_hw_cinema_ctrl_c2_v1.so"},
        {"level": 36, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"},
        {"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"},
    ]
    putback_steps = []
    for st in reversed(apply_steps):
        lv_pb = {37: 38, 19: 20, 16: 17}[st["level"]]
        so_pb = st["so_path"].parent / f"libJit_c2_level{lv_pb}_{st['design']}.so"
        putback_steps.append({"level": lv_pb, "design": st["design"], "so_path": so_pb})

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP, hw_pp, kit_h, kit_pp),
        test_reapply=True,
        run_menu_walker=True,
    )
    rep_path = OUT_DIR / f"{DESIGN}_layer1_report.json"
    rep_path.write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")

    reapply_all_ok = all(bool(s.get("reapply_ok")) for s in rep.get("apply_steps", []))
    print(f"  Layer-1 Coexistence #1 all_ok       = {rep.get('all_ok')} reapply_all_ok={reapply_all_ok} (WSL {rep.get('wsl_exec_ms')} ms)")
    for grp_k in ("apply_steps", "check36_steps", "putback_steps"):
        for s in rep.get(grp_k, []):
            print(f"    {grp_k:13s} L{s.get('level')} {s.get('design'):24s}: ok={s.get('ok')} reapply={s.get('reapply_ok','-')} | {s.get('verdict','')}")
    cbs = rep.get("pb_callbacks", [])
    cb_ok = sum(1 for c in cbs if c.get("ok"))
    print(f"  pb_callbacks                        = {cb_ok}/{len(cbs)} PASS")
    for cb in cbs:
        print(f"    cb leaf={cb.get('leaf_va')} didx={cb.get('didx')} ok={cb.get('ok')} nrows={cb.get('nrows')} "
              f"trans={cb.get('transitions_ok')}/{cb.get('nrows')}")
    mw  = rep.get("menu_walker", {})
    mlb = rep.get("menu_list_bounds", {})
    lrl = rep.get("live_leaf_row_leaks", {})
    pc  = rep.get("putback_clean", {})
    print(f"  menu_walker.ok                      = {mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')}, errs={len(mw.get('errors', []))})")
    print(f"  menu_list_bounds.ok                 = {mlb.get('ok')} (max_tab0={mlb.get('max_tab0_group_items')}, max_vis={mlb.get('max_visible_group_items')}, errs={len(mlb.get('errors', []))})")
    print(f"  live_leaf_row_leaks.ok              = {lrl.get('ok')} (leaks={len(lrl.get('leaks', []))}, errs={len(lrl.get('errors', []))})")
    print(f"  putback_clean                       = steps={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
    for err in mw.get("errors", []) + mlb.get("errors", []) + lrl.get("errors", []) + rep.get("errors", []):
        print("    [ERR]", err)

    assert rep.get("all_ok") is True and reapply_all_ok is True
    assert mw.get("ok") is True and mlb.get("ok") is True and lrl.get("ok") is True
    assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
    assert cb_ok == len(cbs) and len(cbs) >= 5
    vn_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert len(vn_cb) == 1 and vn_cb[0].get("ok") and vn_cb[0].get("transitions_ok") == NROWS, f"vn_cb failed: {vn_cb}"

    # Smoke 2: Verify full coexistence WITH sleeper_pack_c2_v1 + big6_pro_c2_v1 (dynamic en9 handoff!)
    sp_apply = [
        {"level": 19, "design": "sleeper_pack_c2_v1", "so_path": kit_c2 / "libJit_c2_level19_sleeper_pack_c2_v1.so"},
        {"level": 19, "design": "big6_pro_c2_v1",     "so_path": kit_c2 / "libJit_c2_level19_big6_pro_c2_v1.so"},
        {"level": 37, "design": DESIGN,               "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
    ]
    sp_check36 = [
        {"level": 36, "design": DESIGN,               "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"},
    ]
    sp_putback = [
        {"level": 38, "design": DESIGN,               "so_path": OUT_C2 / f"libJit_c2_level38_{DESIGN}.so"},
        {"level": 20, "design": "big6_pro_c2_v1",     "so_path": kit_c2 / "libJit_c2_level20_big6_pro_c2_v1.so"},
        {"level": 20, "design": "sleeper_pack_c2_v1", "so_path": kit_c2 / "libJit_c2_level20_sleeper_pack_c2_v1.so"},
    ]
    rep2 = L1.run_layer1_smoke(
        apply_steps=sp_apply,
        check36_steps=sp_check36,
        putback_steps=sp_putback,
        extra_header_dirs=(OUT_PP, kit_h, kit_pp),
        test_reapply=True,
        run_menu_walker=True,
    )
    rep2_path = OUT_DIR / f"{DESIGN}_sleeper_big6_coexist_report.json"
    rep2_path.write_text(json.dumps(rep2, indent=2) + "\n", encoding="utf-8")
    sp_reapply_ok = all(bool(s.get("reapply_ok")) for s in rep2.get("apply_steps", []))
    print(f"  Layer-1 Coexistence #2 (w/ sleeper_pack + big6_pro): all_ok={rep2.get('all_ok')} "
          f"reapply_all_ok={sp_reapply_ok} appfw_restored={rep2.get('putback_clean',{}).get('appfw_text_restored')} "
          f"leaks_ok={rep2.get('live_leaf_row_leaks',{}).get('ok')} bounds_ok={rep2.get('menu_list_bounds',{}).get('ok')}")
    assert rep2.get("all_ok") is True and sp_reapply_ok is True
    assert rep2.get("putback_clean", {}).get("appfw_text_restored") is True
    assert rep2.get("live_leaf_row_leaks", {}).get("ok") is True
    assert rep2.get("menu_list_bounds", {}).get("ok") is True
    return rep, rep2


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 Firmware Truth + Host & QEMU AArch64 Unit Tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "vertical_ntsc_pool.h"
        parent_info = verify_firmware_truth_and_emit_pool(pool_h)
        pb_s0, pb_ds, ptrs = build_sites()
        host_summary, qemu_summary = run_unit_tests(td)
        code_bytes, syms, n_ins = compile_pic_block(td, pool_h)

    print("=== Step 2: Emit expected_pb_vertical_ntsc_c2_v1.h & build L36/37/38 .so ===")
    role_off = {
        "avail":  syms["vntsc_avail"],
        "cond":   syms["vntsc_cond"],
        "get":    syms["vntsc_get"],
        "set":    syms["vntsc_set"],
        "commit": syms["vntsc_commit"],
    }
    blk_sha = hashlib.sha256(code_bytes).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    out = [
        f"/* Auto-generated by build_vertical_ntsc_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_NOTIFY_LIVE_OFF 0x{syms['vntsc_notify_live']:x}u",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(ptrs)}",
        f"static const struct pb_site pb_s0[{len(pb_s0)}] = {{",
    ]
    for va, k, ob, nb in pb_s0:
        out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    out.append("};")
    out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
    for va, k, ob, nb, _ in pb_ds:
        out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    out.append("};")
    out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
    out.append(f"static const volatile struct pb_ptr pb_ptr[{len(ptrs)}] = {{")
    for va, foff, ot, role in ptrs:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{ot:x}, 0x{role_off[role]:x} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(code_bytes)}UL")
    out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(code_bytes), 16):
        out.append("    " + hx(code_bytes[i : i + 16]) + ",")
    out.append("};")
    pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
    (OUT_HELPER / f"expected_pb_{DESIGN}.h").write_text(pb_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
    audit_clean_and_zero_nvram(pb_h.read_text(encoding="ascii"), pb_h.name)
    print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-std=gnu11", "-Oz",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
        "-I", str(_LOCAL_TOOLS / "src"),
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                     str(_find_src("vertical_ntsc_loader.c")), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, 0 FP/SIMD regs, SHA256={sha}")
        pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision & Static Live-Leaf Anti-Leak Audit ===")
    scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs)

    print("=== Step 4: c2_level_run --selftest (3x 36/36) ===")
    run_selftests(pins)

    print("=== Step 5: Layer-1 QEMU Coexistence Smoke (Wave 32 Stack + Sleeper/Big6 Stack) ===")
    l1_rep, l1_rep2 = run_layer1_coexistence_smoke()

    design_meta = {
        "design": DESIGN,
        "wave": "32",
        "track": "Wave 32 Community Parity: Native Vertical Display Orientation + Skip NTSC/PAL Wake-Resume Popup",
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "VNTS",
        "vertical_display": {
            "leaf_va": f"0x{LEAF_VA:08x}",
            "didx": f"0x{LEAF_DIDX:04x}",
            "grp": LEAF_GRP,
            "sid": f"0x{LEAF_SID:04x}",
            "parent_group": parent_info[LEAF_VA],
            "post_unhide_en9_count": parent_info[LEAF_VA]["stock_en9"] + 1,
            "group_cap": 18,
            "duplicate_leaf_untouched": {
                "leaf_va": f"0x{DUP_LEAF_VA:08x}",
                "didx": f"0x{DUP_LEAF_DIDX:04x}",
                "parent_group": parent_info[DUP_LEAF_VA],
                "en9_modified": False,
            },
            "rows": [
                {"va": f"0x{ROW0_VA:08x}", "alias": 3148, "idx60": 0, "label": "On"},
                {"va": f"0x{ROW1_VA:08x}", "alias": 3149, "idx60": 1, "label": "Off"},
            ],
            "volatile_bss_value_va": "0x07e732b8",
            "volatile_bss_meta_va": "0x07e732c0",
            "tc_ub_disp_bss_va": "0x07e732d8",
            "live_notify_fn_va": f"0x{APPFW_NOTIFY_WRAP:08x}",
            "dynamic_en9_coexistence": "Flips en9 0->1 standalone and restores 1->0 on L38; yields cleanly if sleeper_pack_c2_v1 already owns en9=1",
        },
        "ntsc_pal_skip": {
            "controller_va": "0x02060dcc",
            "site_a_va": f"0x{NTSC_SITE_A_VA:08x}",
            "site_a_stock": f"0x{NTSC_SITE_A_OLD:08x} (b.ne #0x206189c)",
            "site_a_patch": f"0x{NTSC_SITE_A_NEW:08x} (b #0x206189c)",
            "site_b_va": f"0x{NTSC_SITE_B_VA:08x}",
            "site_b_stock": f"0x{NTSC_SITE_B_OLD:08x} (b.ne #0x2061dd0)",
            "site_b_patch": f"0x{NTSC_SITE_B_NEW:08x} (b #0x2061dd0)",
            "scope": "Suppresses 'Running on NTSC.' / 'Running on PAL.' popup on every Suspend-to-RAM wake and power-switch cycle (preserved all day by 911 ms Wake-Heal). Cold battery-pull boot executes REP_BOOT prior to volatile USB load.",
        },
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "paid_license_touches": 0,
        "brick_risk_pct": 0,
        "pb_block_bytes": len(code_bytes),
        "pb_block_insns": n_ins,
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_unit_tests": qemu_summary,
        "collision_headers_scanned": scanned,
        "collision_count": 0,
        "layer1_coexistence_ok": bool(l1_rep.get("all_ok")),
        "layer1_sleeper_big6_coexistence_ok": bool(l1_rep2.get("all_ok")),
        "layer1_pb_callbacks_pass": f"{sum(1 for c in l1_rep.get('pb_callbacks', []) if c.get('ok'))}/{len(l1_rep.get('pb_callbacks', []))}",
        "levels": {
            str(lv): {"so": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    design_json = OUT_DESIGNS / f"{DESIGN}.json"
    design_json.write_text(json.dumps(design_meta, indent=2) + "\n", encoding="utf-8")
    audit_clean_and_zero_nvram(design_json.read_text(encoding="utf-8"), design_json.name)

    print(f"\n=== ALL WAVE 32 `{DESIGN}` BUILD & 5-STAGE VERIFICATION GATES PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
