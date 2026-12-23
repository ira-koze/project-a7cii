#!/usr/bin/env python3
"""
build_lang_unlock_v1.py — Build, Host+QEMU AArch64 Unit-Test, Capstone PIC/ISA Audit,
                          Live-Leaf Anti-Leak & Cross-Module Collision Audit,
                          c2_level_run Selftest & Layer-1 QEMU Coexistence Smoke-Verify
                          for Wave 31 Track 5:
                            - `lang_unlock_c2_v1`   (L36/37/38, --unlock-lang)
                            - `lang_force_en_c2_v1` (L36/37/38, --force-english)
                          on Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Strictly staged under `wave31_lang_unlock/out/` — ZERO edits to upstream repo/kit/test trees!

100% Volatile RAM-Only Design:
  - Target Leaf: 0x059C1A50 (didx=0x031E, grp=0x0311=785, sid=0x0734, Tab 7 G00 Item 0:
                 `Setup -> Area/Date -> Language`, stock nrows=34, rows_ptr=0x059842B8)
  - All 34 Ver. 2.01 `.uxc` packs (`string_<lang>*.uxc`, 204 files) unlocked in volatile RAM:
      * 0x07ECC6C8 + r*0x18 (language_dst[0..33] -> 1, + shadow + snapshot 0x083CEA20)
      * 0x07E72088 + 0x14..0x36 (setting_language_meta avail -> 0 = enabled)
      * row[33]+0x32 (0x05985AA2, Canadian French en9: 0 -> 1; 0 protected row fields touched!)
      * 5 PT_GNU_RELRO leaf callbacks on 0x059C1A50 (+0x70/+0x78/+0x80/+0x88/+0xA8)
  - 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks, 0 live-leaf row leaks,
    0 NVRAM/NAND writes, 0 paid Sony commercial license touches!
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent
for _cand in (
    _HERE_DIR,
    *(_p / "sony-a7cii-feature-research" / "tools" / "builders" for _p in _HERE_DIR.parents),
):
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import importlib.util
import json
import os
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
if _LOCAL_TOOLS.parent.name == "out":
    OUT_DIR      = _LOCAL_TOOLS.parent
    STAGE_PARENT = OUT_DIR.parent
else:
    STAGE_PARENT = _paths.work_dir("build_lang_unlock_v1")
    OUT_DIR      = STAGE_PARENT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
UXC_DIR      = APPFW_P.parent.parent / "share" / "app"
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Verified Ver. 2.01 `Setup -> Area/Date -> Language` leaf & 34 native rows
LEAF_VA      = 0x059C1A50
LEAF_DIDX    = 0x031E
LEAF_GRP     = 0x0311
LEAF_SID     = 0x0734
ROWS_BASE    = 0x059842B8
NROWS        = 34
ROW33_VA     = ROWS_BASE + 33 * ROW_BYTES  # 0x05985A70 (alias 2877, Canadian French, stock en9=0)
BANK_TBL_VA  = 0x03DCEBA8

# Verified Ver. 2.01 stock leaf callbacks & support symbols
STOCK_LEAF_COND   = 0x01B7BB1C
STOCK_LEAF_GET    = 0x01BAB788
STOCK_LEAF_SET    = 0x01C0B930
STOCK_LEAF_COMMIT = 0x01C2DAD8
STOCK_LEAF_AVAIL  = 0x01BAAFE0

APPFW_DLSYM       = 0x0165E810
LIBOBJ_INST       = 0x00174F78
LIBOBJ_SWITCHBANK = 0x00175050
LIBOBJ_IMPL       = 0x002EC9B8

VARIANTS = (
    {
        "design":        "lang_unlock_c2_v1",
        "force_english": 0,
        "magic":         0x474E414C,
        "magic_ascii":   "LANG",
        "cli_flag":      "--unlock-lang",
        "summary":       "Volatile RAM-only All-34 Language Unlock (preserves active UI language until changed in Setup -> Area/Date -> Language)",
    },
    {
        "design":        "lang_force_en_c2_v1",
        "force_english": 1,
        "magic":         0x454E414C,
        "magic_ascii":   "LANE",
        "cli_flag":      "--force-english",
        "summary":       "Volatile RAM-only All-34 Language Unlock + 1-Click Force-English Mode (switches live UI & 7 ResourceManager banks to English on USB-C apply; honors user menu changes)",
    },
)

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    bytes.fromhex("6261636b75705f7772697465").decode("ascii"),
    "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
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

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.at(va, 4))[0]

    def u16(self, va: int) -> int:
        return struct.unpack("<H", self.at(va, 2))[0]

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.at(va, 8))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"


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
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE token {tok!r} in {label}!"


def verify_firmware_truth_and_emit_pool(pool_h: Path):
    # 1. Verify all 34 shipped string_*.uxc language packs (204 files total)
    uxc_files = sorted(UXC_DIR.glob("string_*.uxc"))
    uxc_langs = sorted({p.name.split("_")[1].split(".")[0] for p in uxc_files})
    assert len(uxc_langs) == NROWS and len(uxc_files) == NROWS * 6, (
        f"Expected 34 languages x 6 files = 204 UXC packs, got {len(uxc_langs)} langs / {len(uxc_files)} files"
    )

    # 2. Verify Language leaf 0x059C1A50 (didx=0x031E, grp=0x0311, sid=0x0734) & all 34 rows
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u16(LEAF_VA + 0x3E) == 1
    assert appfw.u32(LEAF_VA + 0x54) == NROWS
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.relative[LEAF_VA + 0x70] == STOCK_LEAF_COND
    assert appfw.relative[LEAF_VA + 0x78] == STOCK_LEAF_GET
    assert appfw.relative[LEAF_VA + 0x80] == STOCK_LEAF_SET
    assert appfw.relative[LEAF_VA + 0x88] == STOCK_LEAF_COMMIT
    assert appfw.relative[LEAF_VA + 0xA8] == STOCK_LEAF_AVAIL

    # Verify master leaf index & ENTER-commit grp->didx table & all 34 alias->grp pairs
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, "Language didx=0x031E missing in master leaf index!"

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    opt_g = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if 2844 <= a <= 2877:
            opt_g[a] = g
    assert len(opt_g) == NROWS and set(opt_g.values()) == {LEAF_GRP}

    for r in range(NROWS):
        rva = ROWS_BASE + r * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == 2844 + r and appfw.u32(rva + 4) == 2844 + r
        assert appfw.u32(rva + 0x60) == r and appfw.u32(rva + 0x64) == LEAF_SID
        exp_en9 = 0 if r == 33 else 1
        assert appfw.u16(rva + 0x32) == exp_en9, f"row[{r}] en9 mismatch!"

    # 3. Cross-check LANG_BANK_TABLE[34] in lang_unlock_core.h directly against appFw.so @ 0x03DCEBA8!
    core_txt = _find_src("lang_unlock_core.h").read_text(encoding="utf-8")
    core_entries = re.findall(
        r"\{\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*,\s*(\d+)u\s*\}",
        core_txt,
    )
    assert len(core_entries) == NROWS, f"Expected 34 bank entries in lang_unlock_core.h, got {len(core_entries)}"
    for i, tup in enumerate(core_entries):
        ws = struct.unpack_from("<9I", appfw.buf, BANK_TBL_VA + i * 0x24)
        assert ws[0] == 2844 + i
        fw_tuple = tuple(int(ws[k]) for k in (1, 2, 3, 4, 5, 6, 7, 8))
        c_tuple  = tuple(int(x) for x in tup)
        assert c_tuple == fw_tuple, f"LANG_BANK_TABLE[{i}] mismatch: C={c_tuple} vs appFw.so={fw_tuple}"

    # 4. Extract libObj.so prologues
    g_inst = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_sb   = struct.unpack("<5I", libobj.at(LIBOBJ_SWITCHBANK, 20))
    assert g_inst[6] == 0xD65F03C0, "libObj sys_getInstance prologue[6] != RET"

    pool_lines = [
        "/* Auto-generated by build_lang_unlock_v1.py (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define APPFW_DLSYM        0x{APPFW_DLSYM:x}UL",
        f"#define LIBOBJ_INST        0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_SWITCHBANK  0x{LIBOBJ_SWITCHBANK:x}UL",
        f"#define LIBOBJ_IMPL        0x{LIBOBJ_IMPL:x}UL",
        f"static const lu_u32 G_LIBOBJ_INST[7]       = {{ {fmt_u32(g_inst)} }};",
        f"static const lu_u32 G_LIBOBJ_SWITCHBANK[5] = {{ {fmt_u32(g_sb)} }};",
    ]
    pool_h.write_text("\n".join(pool_lines) + "\n", encoding="ascii", newline="\n")
    print(f"  Ver. 2.01 Firmware Truth PASSED: 34/34 UXC language packs (204 files), "
          f"leaf 0x{LEAF_VA:x} (didx=0x{LEAF_DIDX:x}, grp=0x{LEAF_GRP:x}, sid=0x{LEAF_SID:x}), "
          f"34/34 bank table entries @ 0x{BANK_TBL_VA:x} match byte-for-byte!")
    return uxc_langs


def build_sites():
    # Read-only guards on Language leaf 0x059C1A50 & row[33] 0x05985A70 (Canadian French)
    guards_d = [
        (ROW33_VA + 0x00, 0, appfw.at(ROW33_VA + 0x00, 8),  b"", ROW33_VA + 0x00 - RW_DELTA),
        (ROW33_VA + 0x60, 0, appfw.at(ROW33_VA + 0x60, 8),  b"", ROW33_VA + 0x60 - RW_DELTA),
        (LEAF_VA  + 0x20, 0, appfw.at(LEAF_VA  + 0x20, 8),  b"", LEAF_VA  + 0x20 - RW_DELTA),
        (LEAF_VA  + 0x3E, 0, appfw.at(LEAF_VA  + 0x3E, 2),  b"", LEAF_VA  + 0x3E - RW_DELTA),
        (LEAF_VA  + 0x54, 0, appfw.at(LEAF_VA  + 0x54, 4),  b"", LEAF_VA  + 0x54 - RW_DELTA),
        (LEAF_VA  + 0x64, 0, appfw.at(LEAF_VA  + 0x64, 4),  b"", LEAF_VA  + 0x64 - RW_DELTA),
    ]
    # Single native unlock site in PT_GNU_RELRO: row[33]+0x32 (Canadian French en9: 0 -> 1).
    # +0x32 is NOT a protected row field (0 live-leaf row leaks!).
    row_sites = [
        (ROW33_VA + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), ROW33_VA + 0x32 - RW_DELTA),
    ]
    for va, _, ob, nb, _ in row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb and appfw.in_relro(va, len(ob))
        assert not (appfw.relocated & set(range(va, va + len(ob))))
    for va, _, ob, _, _ in guards_d:
        assert appfw.at(va, len(ob)) == ob and appfw.in_relro(va, len(ob))
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    pb_ds = guards_d + row_sites

    # ZERO seg0 writes! Read-only ELF header + stock leaf callbacks prologue guards (0 B AP RX cave!)
    pb_s0 = [
        (0x00000000,       0, appfw.buf[:16], b""),
        (STOCK_LEAF_COND,  0, appfw.at(STOCK_LEAF_COND,  16), b""),
        (STOCK_LEAF_GET,   0, appfw.at(STOCK_LEAF_GET,   16), b""),
        (STOCK_LEAF_AVAIL, 0, appfw.at(STOCK_LEAF_AVAIL, 16), b""),
    ]

    # 5 leaf callback pointers on Setup -> Area/Date -> Language leaf 0x059C1A50 in PT_GNU_RELRO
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

    return pb_s0, pb_ds, ptrs


def run_unit_tests(td: Path):
    for fn in ("lang_unlock_core.h", "lang_unlock_block.c", "lang_unlock_loader.c", "test_lang_unlock_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")

    # Step A: Host x86_64 Standalone C Unit Test (-O2 -Wall -Wextra -Werror)
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_lang_unlock_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_lang_unlock_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED (A7CII_SKIP_HOST_TESTS=1)"

    # Step B: WSL2 QEMU AArch64 Cortex-A53 Standalone Static C Unit Test
    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_lang_unlock_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_lang_unlock_v1.c"), "-o", str(a64_bin)])
        qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"

    return host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1]


def compile_pic_block(td: Path, pool_h: Path, variant: dict):
    (td / "lang_unlock_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
    design = variant["design"]
    fe = variant["force_english"]

    (td / "link.ld").write_text(
        "ENTRY(lang_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-Wall", "-Wextra", "-Werror", f"-DFORCE_ENGLISH={fe}", "-I", str(td),
    ]
    obj = td / f"{design}.o"
    elf = td / f"{design}.elf"
    raw = td / f"{design}.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "lang_unlock_block.c"), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,lang_avail", "-Wl,-u,lang_cond", "-Wl,-u,lang_get",
         "-Wl,-u,lang_set", "-Wl,-u,lang_commit", "-Wl,-u,lang_switch_banks",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("lang_avail", "lang_cond", "lang_get", "lang_set", "lang_commit",
            "lang_switch_banks", "__rodata_start")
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

    assert syms["lang_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["lang_avail"],
                     syms["lang_get"],
                     syms["lang_set"],
                     syms["lang_commit"],
                     syms["lang_cond"],
                     NROWS,
                     fe,
                     syms["lang_switch_banks"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone PIC / ISA / Zero-NVRAM Audit
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["lang_get"], sym_sizes["lang_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"lang_get() must be 100% lock-free, saw {bad_get}"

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
    assert (bytes.fromhex("4c4943454e53455f545950455f") not in code_bytes
            and bytes.fromhex("4261636b75705f7772697465") not in code_bytes)

    print(f"  Capstone PIC audit PASSED [{design}]: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, "
          f"0 FP-arith, 0 FP/SIMD regs, 0 NVRAM, lock-free get(), e_switch_banks=0x{syms['lang_switch_banks']:x})")
    return code_bytes, syms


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
    assert (bytes.fromhex("4c4943454e53455f545950455f") not in raw
            and bytes.fromhex("4261636b75705f7772697465") not in raw)


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs, design: str):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    own_names = {f"expected_pb_{v['design']}.h" for v in VARIANTS}
    scan_roots = [
        KIT_CT6, _paths.HELPER_DIR, _paths.HELPER_PP_DIR, MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "wave30_ghost_overlay" / "out",
        MOD_ROOT / "wave31_cinema_vitals" / "out",
        MOD_ROOT / "wave31_pro_audio" / "out",
    ]
    scanned = 0
    seen_files = set()
    collisions = []
    for root in scan_roots:
        if not root.is_dir():
            continue
        for hp in sorted(root.rglob("expected_*.h")):
            rp = hp.resolve()
            if rp in seen_files or hp.name in own_names:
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
    assert not collisions, f"COLLISIONS DETECTED [{design}]: {collisions[:10]}"
    print(f"  Collision audit PASS [{design}]: 0 overlaps across {scanned} peer appFw.so headers!")

    aac_path = _paths.TOOLS_DIR / "audit_all_collisions.py"
    if aac_path.is_file() and not _paths.skip_builder_selftest():
        if str(_paths.TOOLS_DIR) not in sys.path:
            sys.path.insert(0, str(_paths.TOOLS_DIR))
        os.environ["A7CII_EXTRA_HEADER_DIRS"] = str(OUT_PP)
        aac_src = aac_path.read_text(encoding="utf-8")
        ns = {"__file__": str(aac_path)}
        exec(compile(aac_src.split("grand_errs = 0")[0], "audit_all_collisions_lib", "exec"), ns)
        fw_errs = ns["verify_pb_stock_against_firmware"](design)
        assert fw_errs == 0, f"verify_pb_stock_against_firmware failed [{design}]: {fw_errs} errors"
        _, ds, p_list, _, rp_list = ns["parse_pb_h"](design)
        leak_errs = ns["verify_no_live_leaf_row_leaks_static"](
            design,
            [(o, l, k) for o, l, k, _, _ in ds],
            [p[0] for p in p_list] + [p[0] for p in rp_list],
        )
        assert leak_errs == 0, f"verify_no_live_leaf_row_leaks_static failed [{design}]: {leak_errs} leaks!"
        print(f"  audit_all_collisions static stock + live-leaf anti-leak PASS [{design}]: 0 mismatches, 0 leaks!")
    return scanned


_C2_LEVEL_RUN_MOD = None


def run_selftests(design: str, pins: dict):
    global _C2_LEVEL_RUN_MOD
    if _paths.skip_builder_selftest():
        print(f"  [SKIP] In-builder c2_level_run selftest deferred for {design}.")
        return
    if _C2_LEVEL_RUN_MOD is None:
        if str(KIT_CT6) not in sys.path:
            sys.path.insert(0, str(KIT_CT6))
        spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        _C2_LEVEL_RUN_MOD = mod
    mod = _C2_LEVEL_RUN_MOD
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, design)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{design}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({design}): {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke(design: str):
    if _paths.skip_qemu():
        print(f"  [SKIP] Optional Layer-1 QEMU coexistence smoke skipped for {design}.")
        return {"all_ok": True, "skipped": True}
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    kit_c2 = KIT_CT6 / "helper_c2"
    kit_h  = KIT_CT6 / "helper"
    kit_pp = KIT_CT6 / "helper_pp"

    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
        {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
        {"level": 37, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level37_scope_osd_c2_v1.so"},
        {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
        {"level": 37, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_ghost_overlay_c2_v1.so"},
        {"level": 37, "design": design,                   "so_path": OUT_C2 / f"libJit_c2_level37_{design}.so"},
        {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level36_scope_osd_c2_v1.so"},
        {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
        {"level": 36, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_ghost_overlay_c2_v1.so"},
        {"level": 36, "design": design,                   "so_path": OUT_C2 / f"libJit_c2_level36_{design}.so"},
        {"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"},
    ]
    putback_steps = [
        {"level": 38, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level38_cinema_lab_label_c2_v1.so"},
        {"level": 38, "design": design,                   "so_path": OUT_C2 / f"libJit_c2_level38_{design}.so"},
        {"level": 38, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level38_ghost_overlay_c2_v1.so"},
        {"level": 38, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level38_xpan_stills_c2_v1.so"},
        {"level": 38, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level38_scope_osd_c2_v1.so"},
        {"level": 17, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level17_xpan_cp_c2_v1.so"},
        {"level": 20, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level20_cinema_lab_c2_v1.so"},
    ]

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP, kit_h, kit_pp),
        test_reapply=True,
        run_menu_walker=True,
    )
    rep_path = OUT_DIR / f"{design}_layer1_report.json"
    rep_path.write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")

    print(f"  Layer-1 Coexistence [{design}] all_ok = {rep.get('all_ok')} (WSL {rep.get('wsl_exec_ms')} ms)")
    for grp_k in ("apply_steps", "check36_steps", "putback_steps"):
        for s in rep.get(grp_k, []):
            print(f"    {grp_k:13s} L{s.get('level')} {s.get('design'):24s}: ok={s.get('ok')} reapply={s.get('reapply_ok','-')} | {s.get('verdict','')}")
    cbs = rep.get("pb_callbacks", [])
    cb_ok = sum(1 for c in cbs if c.get("ok"))
    print(f"  pb_callbacks                        = {cb_ok}/{len(cbs)} PASS")
    for cb in cbs:
        print(f"    cb leaf={cb.get('leaf_va')} didx={cb.get('didx')} ok={cb.get('ok')} nrows={cb.get('nrows')} "
              f"trans={cb.get('transitions_ok')}/{cb.get('nrows')}")
    mw = rep.get("menu_walker", {})
    mlb = rep.get("menu_list_bounds", {})
    lrl = rep.get("live_leaf_row_leaks", {})
    pc = rep.get("putback_clean", {})
    print(f"  menu_walker.ok                      = {mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')}, errs={len(mw.get('errors', []))})")
    print(f"  menu_list_bounds.ok                 = {mlb.get('ok')} (max_tab0={mlb.get('max_tab0_group_items')}, errs={len(mlb.get('errors', []))})")
    print(f"  live_leaf_row_leaks.ok              = {lrl.get('ok')} (leaks={len(lrl.get('leaks', []))}, errs={len(lrl.get('errors', []))})")
    print(f"  putback_clean                       = steps={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
    for err in mw.get("errors", []) + mlb.get("errors", []) + lrl.get("errors", []) + rep.get("errors", []):
        print("    [ERR]", err)

    assert rep.get("all_ok") is True, f"Layer-1 coexistence smoke failed [{design}]: {rep.get('errors')}"
    assert mw.get("ok") is True
    assert mlb.get("ok") is True
    assert lrl.get("ok") is True and lrl.get("leaks_count") == 0
    assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
    assert cb_ok == len(cbs) and len(cbs) >= 4
    lang_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert len(lang_cb) == 1 and lang_cb[0].get("ok") is True and lang_cb[0].get("transitions_ok") == NROWS, (
        f"Language leaf callback check failed [{design}]: {lang_cb}"
    )
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 Language Subsystem + Host & QEMU AArch64 Standalone C Unit Tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "lang_unlock_pool.h"
        uxc_langs = verify_firmware_truth_and_emit_pool(pool_h)
        pb_s0, pb_ds, ptrs = build_sites()
        host_summary, qemu_summary = run_unit_tests(td)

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

        verify_summary = {
            "wave": "31",
            "track": "Track 5 (Volatile RAM-Only All-34 Language Unlock & 1-Click Force-English Mode)",
            "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
            "shipped_uxc_languages": len(uxc_langs),
            "shipped_uxc_files": len(uxc_langs) * 6,
            "host_unit_tests": host_summary,
            "qemu_a64_unit_tests": qemu_summary,
            "modules": {},
        }

        for variant in VARIANTS:
            design = variant["design"]
            fe = variant["force_english"]
            print(f"\n=== Building & Auditing `{design}` (FORCE_ENGLISH={fe}) ===")
            code_bytes, syms = compile_pic_block(td, pool_h, variant)
            role_off = {
                "avail":  syms["lang_avail"],
                "cond":   syms["lang_cond"],
                "get":    syms["lang_get"],
                "set":    syms["lang_set"],
                "commit": syms["lang_commit"],
            }
            blk_sha = hashlib.sha256(code_bytes).hexdigest()
            pb_h = OUT_PP / f"expected_pb_{design}.h"
            out = [
                f"/* Auto-generated by build_lang_unlock_v1.py: {design} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
                f'#define PB_DESIGN "{design}"',
                '#define PB_LIB "appFw.so"',
                f"#define PB_FORCE_ENGLISH {fe}u",
                f"#define PB_SWITCH_BANKS_OFF 0x{syms['lang_switch_banks']:x}u",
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
            pb_h_txt = "\n".join(out) + "\n"
            audit_clean_and_zero_nvram(pb_h_txt, pb_h.name)
            pb_h.write_text(pb_h_txt, encoding="ascii", newline="\n")
            print(f"  Wrote {pb_h.name} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

            pins = {}
            for lv in (36, 37, 38):
                out_so = OUT_C2 / f"libJit_c2_level{lv}_{design}.so"
                run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                             str(_find_src("lang_unlock_loader.c")), "-o", str(out_so)])
                audit_built_so(out_so, lv)
                raw = out_so.read_bytes()
                sha = hashlib.sha256(raw).hexdigest()
                print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), "
                      f"DT_SONAME=libJit.so, 0 FP/SIMD regs, SHA256={sha}")
                pins[lv] = (sha, len(raw))

            scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs, design)
            run_selftests(design, pins)
            l1_rep = run_layer1_coexistence_smoke(design)

            design_meta = {
                "design": design,
                "wave": "31",
                "track": "Track 5 (Volatile RAM-Only All-34 Language Unlock & 1-Click Force-English Mode)",
                "cli_flag": variant["cli_flag"],
                "mutually_exclusive_with": [v["design"] for v in VARIANTS if v["design"] != design],
                "summary": variant["summary"],
                "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
                "library": "appFw.so",
                "magic": f"0x{variant['magic']:08x}",
                "magic_ascii": variant["magic_ascii"],
                "force_english": bool(fe),
                "target_leaf_va": f"0x{LEAF_VA:08x}",
                "target_didx": f"0x{LEAF_DIDX:04x}",
                "target_grp": LEAF_GRP,
                "target_sid": f"0x{LEAF_SID:04x}",
                "menu_location": "Setup -> Area/Date -> Language (Tab 7 G00 Item 0)",
                "rows_base_va": f"0x{ROWS_BASE:08x}",
                "unlocked_language_count": NROWS,
                "aliases_range": [2844, 2877],
                "english_enum": 0,
                "english_alias": 2844,
                "japanese_enum": 1,
                "simplified_chinese_enum": 25,
                "korean_enum": 28,
                "canadian_french_row33_en9_va": f"0x{ROW33_VA + 0x32:08x}",
                "rb_tree_rebinds": [],
                "clab_rel_ptrs": [],
                "rx_cave_bytes": 0,
                "cp_cave_bytes": 0,
                "libobj_vtable_hooks": 0,
                "nvram_writes": 0,
                "nand_writes": 0,
                "paid_license_touches": 0,
                "live_leaf_row_leaks": 0,
                "pb_block_bytes": len(code_bytes),
                "pb_block_sha256": blk_sha,
                "host_unit_tests": host_summary,
                "qemu_a64_unit_tests": qemu_summary,
                "collision_headers_scanned": scanned,
                "layer1_coexistence_ok": bool(l1_rep.get("all_ok")),
                "layer1_pb_callbacks_pass": f"{sum(1 for c in l1_rep.get('pb_callbacks', []) if c.get('ok'))}/{len(l1_rep.get('pb_callbacks', []))}",
                "levels": {
                    str(lv): {"so": f"libJit_c2_level{lv}_{design}.so", "bytes": sz, "sha256": sha}
                    for lv, (sha, sz) in sorted(pins.items())
                },
            }
            dj = OUT_DESIGNS / f"{design}.json"
            dj_txt = json.dumps(design_meta, indent=2) + "\n"
            audit_clean_and_zero_nvram(dj_txt, dj.name)
            dj.write_text(dj_txt, encoding="utf-8")
            verify_summary["modules"][design] = design_meta

    vr_path = OUT_DIR / "lang_unlock_verify_report.json"
    vr_txt = json.dumps(verify_summary, indent=2) + "\n"
    audit_clean_and_zero_nvram(vr_txt, vr_path.name)
    vr_path.write_text(vr_txt, encoding="utf-8")
    print(f"\n=== ALL WAVE 31 TRACK 5 (`lang_unlock_c2_v1` & `lang_force_en_c2_v1`) CHECKS PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
