#!/usr/bin/env python3
"""
build_stills_fx_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check, Dual-Deploy &
                        Selftest Track 5 Wave 10: 33 MP In-Camera Double Exposure + 35mm
                        Stills Film Grain & De-Squeezed Anamorphic Stills JPEG Engine
                        (`stills_fx_c2_v1`, Levels 36/37/38 — 100% RAM-Only, 0 NVRAM)
                        for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Menu Placement : MENU > Shooting > Shutter/Silent > Stills Film FX
                 (dead en9=0 donor leaf 0x5a657a8, didx=0x144, native screen 0x02e1
                 ENTER-to-commit, +0x24 -> 0x00d4 Live View Custom Key picker, sid=0x05ea, grp=323).
Custom Key     : Shooting > Shutter/Silent > Stills Film FX (T0/G6 slot #8 @ 0x3e45c1c,
                 cnt 0x3e45398 8->9, Stills-only col-9 mask, dead en9=0 event donor
                 0x5a535b0 ev=0x0216009e/0x0216009f -> grp 323 in 0x7603030).
7 Modes        : 0 Off            (native row 1034 @ 0x5a1f808)
                 1 35mm Fine      (native row 1035 @ 0x5a1f8c0)
                 2 35mm Classic   (Angle donor 1525 @ 0x599d850)
                 3 35mm 800T+Hal  (Angle donor 1526 @ 0x599d908)
                 4 Double Exp     (Angle donor 1527 @ 0x599d9c0)
                 5 Anamorph 1.33x (Angle donor 1528 @ 0x599da78)
                 6 Anamorph 1.6x  (Angle donor 1529 @ 0x599db30)
Stills Hook    : appFw.so + 0x34d40f0 (`bl #0x357c9f0` inside `0x34d40c8`, the single
                 `mpr::RecordStill` choke point in `appFw.so` covering 100% of Stills
                 capture paths; gated strictly Stills-only `sysmode==2 && rec_status==0`)
                 -> magic/page-guarded 56 B RX cave trampoline at 0x1656300..0x1656337
                 -> `sfx_hook_record_still` inside anonymous mmap PIC block.
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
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

STAGE_DIR  = _paths.work_dir("build_stills_fx_v1")
BUILD_ROOT = STAGE_DIR
COMMON_DIR = _paths.SRC_DIR
OUT_DIR    = BUILD_ROOT / "out"
OUT_PP     = OUT_DIR / "helper_pp"
OUT_DES    = OUT_DIR / "designs"
OUT_C2     = OUT_DIR / "helper_c2"


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


MOD_ROOT   = _paths.MOD_ROOT
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBMPR_P   = DEV / "nflasha15_unpacked" / "lib" / "libmpr.so"
CPAPP_P    = DEV / "nflasha8_unpacked" / "cpapp-b.bin"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"

DESIGNS      = KIT_TOOLS / "modding" / "designs"
TEST_DESIGNS = TEST_TOOLS / "modding" / "designs"
HELPER       = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP    = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP       = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
HELPER_C2    = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

DESIGN       = "stills_fx_c2_v1"
MAGIC        = 0x58465453  # 'STFX'
RW_DELTA     = 0x10000
LEAF_BYTES   = 0xC0
ROW_BYTES    = 0xB8
DATA_WORDS   = 24

# Exclusive pre-allocated resources (Board #189 & #215):
#   - Dead (en9=0) donor leaf in [0x5a44000..0x5a7ffff] (!= 0x5a654a8): 0x5a657a8
#   - Dead (en9=0) Custom Key event donor in [0x5a44000..0x5a7ffff] (!= 0x5a654a8, != 0x5a657a8): 0x5a535b0
#   - Angle donor rows in 1525..1530 (0x599d850..0x599dbe8): 1525..1529 (1530 spare)
#   - appFw.so RX cave slice in 0x1656300..0x16564ff (512 B): 0x1656300..0x1656337 (56 B)
LEAF_VA      = 0x5A657A8
LEAF_MID     = 0x0144     # didx in 0x51c1858 & CK_TABLE
LEAF_GRP     = 323        # mid/grp in 0x7602f70 & 0x7603030
LEAF_SID     = 0x05EA
DONOR_GRP    = 417
DONOR_SID    = 0x0638
DONOR2_GRP   = 307
DONOR3_GRP   = 76

# Dead (en9=0) Custom Key event pair (Pixel Shift Multi Shoot. @ 0x5a535b0; 37 Live View screen tables)
EV_DONOR_LEAF = 0x5A535B0
EV_TREE_OLD   = 303       # First-hit RB-tree node value in 0x7603030 (also en9=0 dead Pixel Shift @ 0x5a3c338)
EV_ON         = 0x0216009E
EV_OFF        = 0x0216009F
EV_ARR_VA     = 0x3DE03D8

# Empty Stills Custom Key slot[8] in T0 Shooting / G6 Shutter/Silent (same menu group as Stills Film FX!)
CK_TABLE_VA   = 0x3E3A0B8
CK_GRP_VA     = 0x3E45390
CK_CNT_VA     = 0x3E45398
CK_SLOT8_VA   = 0x3E45C1C
CK_COL9_VA    = 0x3E45C9E  # CK_SLOT8_VA + 0x82
CK_KEY_MASK   = bytes([1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0])  # Stills-only Custom Keys (C1/C2/C3/Center/AEL/AF-ON/FocusHold)

CAVE_VA      = 0x1656300
HOOK_CALL_VA = 0x34D40F0  # Single mpr::RecordStill choke point inside 0x34d40c8
STOCK_CALLEE = 0x357C9F0  # Sole caller of libmpr.so RecordStill PLT (0x165e280) in appFw.so

ALIASES = [1034, 1035, 1525, 1526, 1527, 1528, 1529, 997, 998, 999, 1000, 1001, 298]
ROW_VAS = {
    1034: 0x5A1F808,  # Native row 0 -> Off
    1035: 0x5A1F8C0,  # Native row 1 -> 35mm Fine
    1525: 0x599D850,  # Angle donor  -> 35mm Classic
    1526: 0x599D908,  # Angle donor  -> 35mm 800T+Hal
    1527: 0x599D9C0,  # Angle donor  -> Double Exp
    1528: 0x599DA78,  # Angle donor  -> Anamorph 1.33x
    1529: 0x599DB30,  # Angle donor  -> Anamorph 1.6x
    997:  0x5A68BA8,  # Wave 17 dead grp=307 donor -> Live Composite (Unlimited 33 MP MAX-LUMA)
    998:  0x5A68C60,  # Wave 17 dead grp=307 donor -> Gallery Frame (Lossless-Interior Museum Mat)
    999:  0x5A68D18,  # Wave 24 dead grp=307 donor -> Stock Grain + (Per-Stock Grain 0..9 cycle!)
    1000: 0x5A68DD0,  # Wave 24 dead grp=307 donor -> Clean Copy (Side-by-Side /DCIM/101CLEAN/ toggle!)
    1001: 0x5A68E88,  # Wave 33.2 dead grp=307 donor -> Optical Mist (Off/Black1/8/Black1/4/White HDF)
    298:  0x5A1F978,  # Wave 33.2 dead grp=76 donor  -> Color Chrome (Off/Weak/Strong)
}
MODE_NAMES = [
    "Off",
    "35mm Fine",
    "35mm Classic",
    "35mm 800T+Hal",
    "Double Exp",
    "Anamorph 1.33x",
    "Anamorph 1.6x",
    "Live Composite",
    "Gallery Frame",
    "Stock Grain +",
    "Clean Copy",
    "Optical Mist",
    "Color Chrome",
]

# Verified Ver. 2.01 offsets
APPFW_DLSYM        = 0x165E810
APPFW_DLSYM_GOT    = 0x5BC1C10
APPFW_SYSTEM_MODE  = 0x285F040
APPFW_SYSMODE_OFF  = 0x7E5D428
APPFW_REC_STAT_FN  = 0x285C1E0
APPFW_REC_STAT_OFF = 0x7E54C38
APPFW_CL_VAL_FN    = 0x286964C
APPFW_CL_VAL_OFF   = 0x7E70598
PEER_FILM_LEAF_VA  = 0x05A22440
PEER_FILM_MAGIC    = 0x4D4C4946  # 'FILM'

LIBOBJ_INST        = 0x0174F78
LIBOBJ_MKTEXT      = 0x012459C
LIBOBJ_IMPL        = 0x02EC9B8

LIBMPR_GET_UNIT    = 0x02B21E8
LIBMPR_DMM_DISP    = 0x02B1D78
LIBMPR_STREAM_GOT  = 0x02FDA00

# Forbidden ARMv8.1 LSE mnemonics (Cortex-A53 is ARMv8.0-A LL/SC only!)
LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)


class Elf64:
    def __init__(self, path: Path):
        self.path = path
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
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                # Exclude dead .rela.dyn file bytes themselves; track target r_offsets!
                self.relocated.update(range(ro, ro + 8))
                if ri == 0x403:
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

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libmpr = Elf64(LIBMPR_P)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def build_pool_header(pool_h: Path):
    g_dlsym       = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst        = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext      = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode     = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_status  = struct.unpack("<5I", appfw.at(APPFW_REC_STAT_FN, 20))
    g_cl_val      = struct.unpack("<5I", appfw.at(APPFW_CL_VAL_FN, 20))
    g_mpr_getunit = struct.unpack("<8I", libmpr.at(LIBMPR_GET_UNIT, 32))
    g_mpr_disp    = struct.unpack("<8I", libmpr.at(LIBMPR_DMM_DISP, 32))

    assert g_dlsym[3] == 0xD61F0220       # br x17 (PLT stub)
    assert g_dlsym[1] == (0xF9400211 | ((APPFW_DLSYM_GOT & 0xFFF) // 8) << 10)  # ldr x17, [x16, #0xc10]
    assert g_sysmode[4] == 0xD65F03C0     # ret
    assert g_rec_status[4] == 0xD65F03C0  # ret
    assert libmpr.relative[LIBMPR_STREAM_GOT] == 0x3D8298

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C,
         appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Stills Film FX"),
    ]
    for a, mname in zip(ALIASES, MODE_NAMES):
        rva = ROW_VAS[a]
        labels.append((
            rva + 0x08, rva + 0x10,
            appfw.u32(rva + 0x08), appfw.u32(rva + 0x10),
            mname,
        ))

    for idx, (va_a, va_b, ea, eb, txt) in enumerate(labels):
        assert len(txt) < 16 and txt.isascii(), txt
        assert (ea >> 24) == 2, hex(ea)
        if idx == 0:
            assert (eb >> 24) == 2, hex(eb)
        else:
            assert eb == 0xFFFFFFFF or (eb >> 24) == 2, hex(eb)

    lines = [
        f"/* Auto-generated by build_stills_fx_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define SFX_MAGIC               0x{MAGIC:08x}u",
        f"#define SFX_NLABELS             {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_MPR_RECORD_STILL  0x{STOCK_CALLEE:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STAT_OFF:x}UL",
        f"#define APPFW_CL_VAL_FN         0x{APPFW_CL_VAL_FN:x}UL",
        f"#define APPFW_CL_VAL_OFF        0x{APPFW_CL_VAL_OFF:x}UL",
        f"#define PEER_FILM_LEAF_VA       0x{PEER_FILM_LEAF_VA:x}UL",
        f"#define PEER_FILM_MAGIC         0x{PEER_FILM_MAGIC:08x}u",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBMPR_GET_UNIT         0x{LIBMPR_GET_UNIT:x}UL",
        f"#define LIBMPR_DMM_DISP         0x{LIBMPR_DMM_DISP:x}UL",
        f"#define LIBMPR_STREAM_GOT       0x{LIBMPR_STREAM_GOT:x}UL",
        f"static const u32 SFX_ALIASES[{len(ALIASES)}]   = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_CL_VAL[5]        = {{ {fmt_u32(g_cl_val)} }};",
        f"static const u32 G_MPR_GETUNIT[8]   = {{ {fmt_u32(g_mpr_getunit)} }};",
        f"static const u32 G_MPR_DISP[8]      = {{ {fmt_u32(g_mpr_disp)} }};",
        "static const struct sfx_label_slot SFX_LABELS[SFX_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_trampoline_bytes() -> tuple[bytes, bytes]:
    """Assemble and Capstone-verify the 56 B RX cave trampoline at 0x1656300..0x1656337
    and the 4 B `bl #0x1656300` callsite patch at 0x34aceb0."""
    avail_ptr_va = LEAF_VA + 0xA8  # 0x5a65850
    target_page  = avail_ptr_va & ~0xFFF
    page_off     = avail_ptr_va & 0xFFF
    assert (page_off & 7) == 0

    # 1. adrp x16, #0x5a65000 @ 0x1656300
    pg_delta = (target_page - (CAVE_VA & ~0xFFF)) >> 12
    immlo = pg_delta & 3
    immhi = (pg_delta >> 2) & 0x7FFFF
    w_adrp = 0x90000010 | (immlo << 29) | (immhi << 5)

    # 2. ldr x16, [x16, #0x850]
    w_ldr_avail = 0xF9400210 | ((page_off // 8) << 10)

    # 3. sub x16, x16, #0x40 (sfx_avail is always pinned at pb_block + 0x40)
    w_sub = 0xD1010210

    # 4. tst x16, #0xfff (ands xzr, x16, #0xfff: N=1, immr=0, imms=11 -> 0xF2402E1F)
    w_tst = 0xF2402E1F

    # 5. b.ne #0x1656328 (from 0x1656310 -> +24 bytes = +6 insns)
    w_bne = 0x54000001 | (6 << 5)

    # 6. ldr w17, [x16]
    w_ldr_mag = 0xB9400211

    # 7. movz w15, #0x5453 ('ST')
    w_movz = 0x5280000F | ((MAGIC & 0xFFFF) << 5)

    # 8. movk w15, #0x5846, lsl #16 ('FX')
    w_movk = 0x72A0000F | (((MAGIC >> 16) & 0xFFFF) << 5)

    # 9. cmp w17, w15 (subs wzr, w17, w15)
    w_cmp = 0x6B0F023F

    # 10. b.eq #0x165632c (from 0x1656324 -> +8 bytes = +2 insns)
    w_beq = 0x54000000 | (2 << 5)

    # 11. b #0x357c9f0 (from 0x1656328 -> stock mpr::RecordStill bridge)
    b_delta = (STOCK_CALLEE - 0x1656328) // 4
    assert -(1 << 25) <= b_delta < (1 << 25)
    w_bfall = 0x14000000 | (b_delta & 0x03FFFFFF)

    # 12. ldr w17, [x16, #0x34] (H.e_hook at +0x34, imm12 = 0x34 // 4 = 13)
    w_ldr_ehook = 0xB9400211 | ((0x34 // 4) << 10)

    # 13. add x16, x16, w17, uxtw (#0)
    w_add_ehook = 0x8B314210

    # 14. br x16
    w_br = 0xD61F0200

    cave_bytes = struct.pack(
        "<14I",
        w_adrp, w_ldr_avail, w_sub, w_tst, w_bne,
        w_ldr_mag, w_movz, w_movk, w_cmp, w_beq,
        w_bfall, w_ldr_ehook, w_add_ehook, w_br,
    )
    assert len(cave_bytes) == 56

    # Callsite patch at 0x34d40f0: bl #0x1656300
    bl_delta = (CAVE_VA - HOOK_CALL_VA) // 4
    assert -(1 << 25) <= bl_delta < (1 << 25)
    call_patch = struct.pack("<I", 0x94000000 | (bl_delta & 0x03FFFFFF))

    # Round-trip Capstone verification of every instruction & branch target!
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(cave_bytes, CAVE_VA))
    assert len(insns) == 14
    dis_txt = [(i.address, i.mnemonic, i.op_str) for i in insns]
    assert dis_txt[0]  == (0x1656300, "adrp", "x16, #0x5a65000"), dis_txt[0]
    assert dis_txt[1]  == (0x1656304, "ldr",  "x16, [x16, #0x850]"), dis_txt[1]
    assert dis_txt[2]  == (0x1656308, "sub",  "x16, x16, #0x40"), dis_txt[2]
    assert dis_txt[3]  == (0x165630C, "tst",  "x16, #0xfff"), dis_txt[3]
    assert dis_txt[4]  == (0x1656310, "b.ne", "#0x1656328"), dis_txt[4]
    assert dis_txt[5]  == (0x1656314, "ldr",  "w17, [x16]"), dis_txt[5]
    assert dis_txt[8]  == (0x1656320, "cmp",  "w17, w15"), dis_txt[8]
    assert dis_txt[9]  == (0x1656324, "b.eq", "#0x165632c"), dis_txt[9]
    assert dis_txt[10] == (0x1656328, "b",    "#0x357c9f0"), dis_txt[10]
    assert dis_txt[11] == (0x165632C, "ldr",  "w17, [x16, #0x34]"), dis_txt[11]
    assert dis_txt[12] == (0x1656330, "add",  "x16, x16, w17, uxtw"), dis_txt[12]
    assert dis_txt[13] == (0x1656334, "br",   "x16"), dis_txt[13]

    c_ins = list(md.disasm(call_patch, HOOK_CALL_VA))
    assert len(c_ins) == 1 and (c_ins[0].mnemonic, c_ins[0].op_str) == ("bl", "#0x1656300")
    stock_ins = list(md.disasm(appfw.at(HOOK_CALL_VA, 4), HOOK_CALL_VA))
    assert len(stock_ins) == 1 and (stock_ins[0].mnemonic, stock_ins[0].op_str) == ("bl", "#0x357c9f0")

    return cave_bytes, call_patch


def build_sites(labels):
    assert 0x5A44000 <= LEAF_VA <= 0x5A7FFFF - LEAF_BYTES and LEAF_VA != 0x5A654A8
    assert 0x5A44000 <= EV_DONOR_LEAF <= 0x5A7FFFF - LEAF_BYTES and EV_DONOR_LEAF not in (0x5A654A8, LEAF_VA)

    # 1. Verify group_array & option_index in Ver. 2.01 appFw.so
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in ALIASES:
            grp[a] = g
    expected_grp = {1034: LEAF_GRP, 1035: LEAF_GRP, 997: DONOR2_GRP, 998: DONOR2_GRP, 999: DONOR2_GRP, 1000: DONOR2_GRP, 1001: DONOR2_GRP, 298: DONOR3_GRP}
    for da in (1525, 1526, 1527, 1528, 1529):
        expected_grp[da] = DONOR_GRP
    assert grp == expected_grp, grp

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a]

    # 2. Verify dead donor leaf 0x5a657a8 in PT_GNU_RELRO
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1  # Native Main Menu ENTER-to-commit!
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.u16(LEAF_VA + 0x3E) == 0           # Dead (en9=0) in stock!
    assert appfw.u32(LEAF_VA + 0x54) == 2 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert struct.unpack("<Q", appfw.at(LEAF_VA + 0xA0, 8))[0] == 0 and (LEAF_VA + 0xA0) not in appfw.relocated

    # 2b. Verify dead (en9=0) Custom Key event donor 0x5a535b0 & empty Stills CK T0/G6 slot[8] 0x3e45c1c
    assert appfw.u16(EV_DONOR_LEAF + 0x3E) == 0
    assert appfw.u32(EV_DONOR_LEAF + 0x18) == EV_ON and appfw.u32(EV_DONOR_LEAF + 0x1C) == EV_OFF
    assert struct.unpack_from("<IIII", appfw.buf, EV_ARR_VA) == (EV_ON, EV_TREE_OLD, EV_OFF, EV_TREE_OLD)
    assert struct.unpack_from("<I", appfw.buf, CK_TABLE_VA)[0] == 6
    assert struct.unpack_from("<I", appfw.buf, CK_CNT_VA)[0] == 8
    assert appfw.buf[CK_SLOT8_VA : CK_SLOT8_VA + 0x110] == b"\x00" * 0x110

    # 3. Verify all 7 option rows in PT_GNU_RELRO
    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    for a in ALIASES:
        r = rows[a]
        assert appfw.in_relro(ROW_VAS[a], ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        assert struct.unpack_from("<II", r, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF)

    row_plan = [
        (1034, 0x32, struct.pack("<H", 1)),
        (1035, 0x32, struct.pack("<H", 1)),
    ]
    for ord_idx, da in enumerate((1525, 1526, 1527, 1528, 1529, 997, 998, 999, 1000, 1001, 298), start=2):
        row_plan.append((da, 0x32, struct.pack("<H", 1)))
        row_plan.append((da, 0x60, struct.pack("<II", ord_idx, LEAF_SID)))

    row_sites = []
    for a, off, new_b in row_plan:
        va = ROW_VAS[a] + off
        old_b = bytes(rows[a][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b)))), f"Reloc overlap @ 0x{va:x}"
        rows[a][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # 4. Label slots (kind=2): leaf title/help + 7 rows text/help (16 slots)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # 5. Leaf sites (+0x18 -> EV_ON/EV_OFF, +0x24 -> 0x00d4, +0x3e -> 1, +0x54 -> 7 LAST!)
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", EV_ON, EV_OFF),      LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4),          LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),                   LEAF_VA + 0x3E - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", len(ALIASES)),        LEAF_VA + 0x54 - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # 6. Data guards (disjoint from all sites, labels, and relocations!)
    guards_d = [(ROW_VAS[a], 0, appfw.at(ROW_VAS[a], 8), b"", ROW_VAS[a] - RW_DELTA) for a in ALIASES]
    guards_d.extend([
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),  # Guard 0x02e1!
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ])
    guards_d.sort(key=lambda x: x[0])

    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # 7. seg0 (r-xp/.rodata): guards + Stills CK T0/G6 slot[8] (cnt AFTER slot) + 56 B cave + 0x34d40f0 call LAST!
    cave_bytes, call_patch = build_trampoline_bytes()
    assert CAVE_VA >= 0x1656300 and CAVE_VA + len(cave_bytes) <= 0x1656500
    pb_s0 = [
        (0x0000000,          0, appfw.buf[:16],                               b""),
        (HOOK_CALL_VA - 16,  0, appfw.buf[HOOK_CALL_VA - 16 : HOOK_CALL_VA],  b""),
        (CK_TABLE_VA,        0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],     b""),
        (CK_GRP_VA,          0, appfw.buf[CK_GRP_VA : CK_GRP_VA + 8],         b""),
        (CK_SLOT8_VA,        1, b"\x00\x00\x00\x00",                          struct.pack("<I", LEAF_MID)),
        (CK_COL9_VA,         1, b"\x00" * 14,                                 CK_KEY_MASK),
        (CK_CNT_VA,          1, struct.pack("<I", 8),                         struct.pack("<I", 9)),
        (CAVE_VA + 0x00,     1, appfw.buf[CAVE_VA + 0x00 : CAVE_VA + 0x10],   cave_bytes[0x00:0x10]),
        (CAVE_VA + 0x10,     1, appfw.buf[CAVE_VA + 0x10 : CAVE_VA + 0x20],   cave_bytes[0x10:0x20]),
        (CAVE_VA + 0x20,     1, appfw.buf[CAVE_VA + 0x20 : CAVE_VA + 0x30],   cave_bytes[0x20:0x30]),
        (CAVE_VA + 0x30,     1, appfw.buf[CAVE_VA + 0x30 : CAVE_VA + 0x38],   cave_bytes[0x30:0x38]),
        (HOOK_CALL_VA,       1, appfw.buf[HOOK_CALL_VA : HOOK_CALL_VA + 4],   call_patch),
    ]
    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_s0 reloc overlap @ 0x{a:x}"
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 8. R_AARCH64_RELATIVE pointer slots in PT_GNU_RELRO (18 pointers)
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for da in (1525, 1526, 1527, 1528, 1529, 997, 998, 999, 1000, 1001, 298):
        ptr_specs.append((ROW_VAS[da] + 0x58, "cond"))
    for a in ALIASES:
        ptr_specs.append((ROW_VAS[a] + 0x98, "avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    # Strict non-overlap & 0 .rela.dyn overlap across pb_ds + ptrs
    spans = [(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs]
    spans.sort()
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, _, ob, _, _ in pb_ds:
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_ds reloc overlap @ 0x{a:x}"

    # 9. RB-tree option->grp (0x7602f70) + Custom Key event->grp (0x7603030) rebindings
    pb_trees = [(0x7602F70, da, DONOR_GRP, LEAF_GRP) for da in (1525, 1526, 1527, 1528, 1529)]
    pb_trees.extend([
        (0x7602F70, 997,    DONOR2_GRP,  LEAF_GRP),
        (0x7602F70, 998,    DONOR2_GRP,  LEAF_GRP),
        (0x7602F70, 999,    DONOR2_GRP,  LEAF_GRP),
        (0x7602F70, 1000,   DONOR2_GRP,  LEAF_GRP),
        (0x7602F70, 1001,   DONOR2_GRP,  LEAF_GRP),
        (0x7602F70, 298,    DONOR3_GRP,  LEAF_GRP),
        (0x7603030, EV_ON,  EV_TREE_OLD, LEAF_GRP),
        (0x7603030, EV_OFF, EV_TREE_OLD, LEAF_GRP),
    ])
    block_rows = [bytes(rows[a]) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows


def audit_isa_and_nvram(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} vs {len(code)})!"

    adrp_hits = []
    lse_hits = []
    reg_val = {}

    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            adrp_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
        if any(mn == p or mn.startswith((p + "a", p + "l", p + "b", p + "h")) for p in LSE_PREFIXES):
            if mn.startswith(LSE_PREFIXES):
                lse_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))

        # Track movz/movk register materializations to forbid 0x02cfXXXX NVRAM BKIDs
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                if mn == "movk":
                    cur = reg_val.get(reg, 0) & ~(0xFFFF << sh)
                    val = cur | ((imm & 0xFFFF) << sh)
                else:
                    val = (imm & 0xFFFF) << sh
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000, f"{label}: forbidden NVRAM BKID 0x{val:08x} @ {hex(ins.address)}"

    assert not adrp_hits, f"{label}: forbidden ADRP in PIC block: {adrp_hits[:8]}"
    assert not lse_hits, f"{label}: forbidden ARMv8.1 LSE atomic instructions on Cortex-A53: {lse_hits[:8]}"
    assert b"Backup" not in code and b"backup" not in code and b"LICENSE_TYPE" not in code


def compile_pic_block(pool_h: Path, block_rows):
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        for fn in ("stills_fx_core.h", "stills_fx_core.c", "stills_fx_hot.c", "stills_fx_block.c"):
            (td / fn).write_bytes(_paths.find_file(fn).read_bytes())
        (td / "fsys_sd_common.h").write_bytes((_paths.find_file("fsys_sd_common.h")).read_bytes())
        (td / "ux_toast_bus.h").write_bytes((_paths.find_file("ux_toast_bus.h")).read_bytes())
        (td / "stills_fx_pool.h").write_bytes(pool_h.read_bytes())
        (td / "link.ld").write_text(
            "ENTRY(sfx_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : {\n"
            "    KEEP(*(.text.hdr))\n"
            "    . = 0x40;\n"
            "    KEEP(*(.text.entry.0))\n"
            "    *(.text*)\n"
            "    . = ALIGN(16);\n"
            "    __rodata_start = .;\n"
            "    *(.rodata*)\n"
            "  }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n"
            "}\n",
            encoding="ascii",
        )
        common_flags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics",
            "-mcmodel=tiny", "-fno-ident",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
            "-fno-strict-aliasing",
            "-fPIE", "-fvisibility=hidden", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-fno-jump-tables",
            "-ffunction-sections", "-fdata-sections",
            "-Wall", "-Wextra", "-Werror",
        ]
        cold_flags = common_flags + ["-Oz", "-fmerge-all-constants", "-fno-vectorize", "-fno-slp-vectorize", "-fno-unroll-loops"]
        hot_flags  = common_flags + ["-Os", "-fno-unroll-loops"]
        obj_blk = td / "blk.o"
        obj_hot = td / "hot.o"
        elf     = td / "blk.elf"
        raw_bin = td / "blk.bin"

        run([str(PY), "-B", "-m", "ziglang", "cc"] + cold_flags + ["-c", str(td / "stills_fx_block.c"), "-o", str(obj_blk)])
        run([str(PY), "-B", "-m", "ziglang", "cc"] + hot_flags  + ["-c", str(td / "stills_fx_hot.c"),   "-o", str(obj_hot)])

        # Wave 33.2 Section 1B Hard Gate: 0 R_AARCH64_ABS64 (257) / R_AARCH64_RELATIVE (1027) in object files!
        for obj_p in (obj_blk, obj_hot):
            ob = obj_p.read_bytes()
            o_shoff, = struct.unpack_from("<Q", ob, 0x28)
            o_shent, o_shnum, o_shstr = struct.unpack_from("<HHH", ob, 0x3A)
            o_shstr_off, = struct.unpack_from("<Q", ob, o_shoff + o_shstr * o_shent + 24)
            bad_rel = []
            for i in range(o_shnum):
                sh = o_shoff + i * o_shent
                sh_name, sh_type = struct.unpack_from("<II", ob, sh)
                sh_off, sh_sz = struct.unpack_from("<QQ", ob, sh + 24)
                if sh_type == 4:  # SHT_RELA
                    snm = ob[o_shstr_off + sh_name : ob.index(b"\x00", o_shstr_off + sh_name)].decode("ascii", "ignore")
                    if snm.startswith((".rela.debug", ".rela.eh_frame")):
                        continue
                    for ro in range(sh_off, sh_off + sh_sz, 24):
                        r_off, r_info, _ = struct.unpack_from("<QQq", ob, ro)
                        r_type = r_info & 0xFFFFFFFF
                        if r_type in (257, 1027):
                            bad_rel.append((obj_p.name, snm, hex(r_off), r_type))
            assert not bad_rel, f"Forbidden ABS64/RELATIVE relocs in PIC object: {bad_rel[:8]}"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
             "-Wl,-u,sfx_avail", "-Wl,-u,sfx_cond", "-Wl,-u,sfx_get", "-Wl,-u,sfx_set",
             "-Wl,-u,sfx_commit", "-Wl,-u,sfx_hook_record_still", "-Wl,-u,sfx_worker_entry",
             str(obj_blk), str(obj_hot), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)

        want_syms = {
            "sfx_avail", "sfx_cond", "sfx_get", "sfx_set", "sfx_commit",
            "sfx_hook_record_still", "sfx_worker_entry", "__rodata_start",
        }
        profile_syms = {
            "sfx_idct_8x8", "sfx_fdct_quant_8x8_zz", "sfx_decode_block_impl",
            "sfx_encode_block_zz", "sfx_dct_grain_strip", "sfx_dexp_blend_mcu",
            "sfx_process_jpeg", "sfx_mt_worker_loop",
        }
        syms = {}
        sym_sizes = {}
        prof = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".plt", ".data", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B!"
            if sh_type == 2:  # SHT_SYMTAB
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want_syms:
                        syms[snm] = st_val
                        sym_sizes[snm] = st_size
                    if snm in profile_syms and st_size > 0:
                        prof[snm] = (st_val, st_size)

        for req in want_syms:
            assert req in syms, f"Missing symbol {req} in PIC block: {syms}"
        assert syms["sfx_avail"] == 0x40, f"sfx_avail must be at 0x40, got {hex(syms['sfx_avail'])}"

        code = raw_bin.read_bytes()
        rodata_start = syms["__rodata_start"]
        assert 0x40 < rodata_start <= len(code)

        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0, gsz = syms["sfx_get"], sym_sizes["sfx_get"]
        get_ins = list(md.disasm(code[g0 : g0 + gsz], g0))
        bad_get = [f"{i.mnemonic} {i.op_str}" for i in get_ins if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"sfx_get() must be 100% lock-free & syscall-free, saw {bad_get}"

        print("  Wave 19 AArch64 Cortex-A53 Hot Function Codegen Profile (-O2 hot TU + 16-bit NEON):")
        for fn in sorted(prof):
            fv, fsz = prof[fn]
            fins = list(md.disasm(code[fv : fv + fsz], fv))
            spills = sum(1 for ins in fins if ins.mnemonic in ("str", "stp", "ldr", "ldp") and "[sp" in ins.op_str)
            print(f"    {fn:26s}: {fsz:5d} B ({len(fins):4d} insns, sp_mem={spills:3d})")

        # Full Capstone PIC / Cortex-A53 ARMv8.0 / 0-NVRAM audit!
        audit_isa_and_nvram(code[0x40:rodata_start], 0x40, "PIC block .text", forbid_adrp=True)
        for off in range(rodata_start, len(code) - 3, 4):
            w, = struct.unpack_from("<I", code, off)
            assert (w & 0xFFFF0000) != 0x02CF0000, f"Forbidden NVRAM BKID in .rodata @ 0x{off:x}: 0x{w:08x}"

        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 ARMv8.1 LSE, 0 NVRAM, lock-free sfx_get ({gsz} B), "
              f"0 .data/.bss/.got/.rela (code=0x40..0x{rodata_start:x}, total_bin={len(code)} B)!")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r

        assert struct.unpack_from("<II", img, 0) == (MAGIC, 1)
        assert struct.unpack_from("<2Q", img, 8) == (0, 0)
        struct.pack_into(
            "<9I", img, 0x18,
            syms["sfx_avail"], syms["sfx_get"], syms["sfx_set"], syms["sfx_commit"],
            rows_off, len(block_rows), syms["sfx_cond"], syms["sfx_hook_record_still"],
            syms["sfx_worker_entry"],
        )
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name} exceeded 65,520 B limit: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183

    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    assert dyn_off > 0

    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    init_arr_sz = 0
    dynstr_off = 0
    dynsym_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text":
            text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".init_array":
            init_arr_sz = sh_sz
        elif nm == ".dynstr":
            dynstr_off = sh_off
        elif nm == ".dynsym":
            dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)

    assert init_arr_sz == 8, f"{so_path.name}: expected .init_array == 8 B, got {init_arr_sz}"

    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname_idx = val
    assert soname_idx is not None and dynstr_off > 0
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"

    undefs = []
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if nm:
                    undefs.append(nm)
    assert not undefs, f"{so_path.name}: unexpected undef dynsyms {undefs}"

    assert text_sec is not None
    va0, off0, sz = text_sec
    audit_isa_and_nvram(raw[off0 : off0 + sz], va0, f"{so_path.name} .text", forbid_adrp=False)

    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0 : off0 + sz], va0))
        pwrite_hits = []
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        pwrite_hits.append((hex(ins.address), ins.op_str, insns[j].mnemonic, insns[j].op_str))
                        break
        assert not pwrite_hits, f"Level 36 MUST have 0 pwrite64 (0x44): {pwrite_hits}"


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees):
    ours_write = {}
    ours_guard = {}
    for va, k, ob, _ in pb_s0:
        tgt = ours_write if k else ours_guard
        for b in range(va, va + len(ob)):
            tgt[b] = f"pb_s0@0x{va:x}(k={k})"
    for va, k, ob, _, _ in pb_ds:
        tgt = ours_write if k else ours_guard
        for b in range(va, va + len(ob)):
            tgt[b] = f"pb_ds@0x{va:x}(k={k})"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr@0x{va:x}"
    ours_trees = {(c, key) for c, key, _, _ in pb_trees}

    # Superseded pre-v20 shutter_dial cave drafts & standalone lcdcycle diagnostic that
    # predated the Wave 6/10 0x1656060..0x1656aff cave partition (still checked on all non-cave VAs!)
    retired_cave_drafts = {
        "expected_mp_lcdcycle_c2_v1.h",
        "expected_mp_shutter_dial_c2_v10.h",
        "expected_mp_shutter_dial_c2_v13.h",
        "expected_mp_shutter_dial_c2_v18.h",
        "expected_mp_shutter_dial_c2_v19.h",
        "expected_mp_shutter_restore_v1.h",
        "expected_mp_shutter_state_v1.h",
        "expected_mp_shutter_state_v2.h",
        "expected_mp_shutter_state_v14.h",
    }

    scanned = 0
    collisions = []
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP):
        if not pdir.is_dir():
            continue
        for hp in sorted(pdir.glob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h":
                continue
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            skip_cave = hp.name in retired_cave_drafts
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am:
                    continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    if skip_cave and 0x1656300 <= va < 0x1656500:
                        continue
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((f"{pdir.name}/{hp.name}", f"{arr}(k={kd}) 0x{va:x}+{ln}", ours_write[b]))
                            break
                        if kd != 0 and b in ours_guard:
                            collisions.append((f"{pdir.name}/{hp.name}", f"{arr}(k={kd}) 0x{va:x}+{ln}", ours_guard[b]))
                            break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*\}", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((f"{pdir.name}/{hp.name}", f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
            tm = re.search(r"\bpb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if tm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,", tm.group(1)):
                    c, key = int(m.group(1), 16), int(m.group(2), 0)
                    if (c, key) in ours_trees:
                        collisions.append((f"{pdir.name}/{hp.name}", f"tree (0x{c:x}, {key})", "pb_trees"))

    assert not collisions, f"COLLISIONS DETECTED: {collisions}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 write/guard/ptr/tree collisions across {scanned} peer appFw.so headers!")


def run_c2_selftests(pins: dict[int, tuple[str, int]]):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()

    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def audit_qemu_invariants():
    """Source-level guards for the 2 QEMU-caught regressions (#195)."""
    src = (_paths.find_file("stills_fx_block.c")).read_text(encoding="utf-8")
    lm0 = src.index("static u32 label_make(void) {")
    lm1 = src.index("#else", lm0)
    body = src[lm0:lm1]
    assert "rows_off" not in body and "&H" not in body and "blk_base" not in body, \
        "label_make() must ONLY patch appFw.so RELRO SFX_LABELS slots (never pb_block)!"
    c0 = src.index("u32 __attribute__((used)) sfx_commit(u32 alias) {")
    c1 = src.index("ensure_labels();", c0)
    assert "read_sysmode_direct() != 2u" in src[c0:c1], \
        "sfx_commit() must refuse non-Stills sysmode BEFORE touching d->mode!"
    p0 = src.index("char sfx_probe_sd_drive(")
    p1 = src.index("#ifndef HOST_TEST", p0)
    pbody = src[p0:p1]
    assert "/dev/mmcaa" in pbody and "/dev/mmca" in pbody and "/dev/mmcba" in pbody and "/dev/mssdadp0" in pbody and "/dev/mssdadp1" in pbody, \
        "sfx_probe_sd_drive() must probe Ver. 2.01 #339 removable SD table (/dev/mmcaa..mssdadp1)!"
    assert "nflash" not in pbody.lower(), "sfx_probe_sd_drive() must NEVER probe /dev/nflash* NAND!"
    f0 = src.index("static int sfx_write_clean_file_raw(")
    f1 = src.index("#else", f0)
    fbody = src[f0:f1]
    assert ("fsys_resolve_sd_drive_v45(" in fbody or "fsys_resolve_sd_drive_v45_ff(" in fbody) and "if (!drv) return 0;" in fbody, \
        "sfx_write_clean_file_raw() must strictly gate on fsys_resolve_sd_drive_v45 and fail closed on drv==0!"
    assert "APPFW_DLSYM_GOT" in src, "sfx_get_dlsym() must guard unloaded APPFW_DLSYM_GOT!"
    print("  QEMU invariants PASSED: 0 pb_block writes, Stills-only guard, strict 0-NAND /dev/mmcaa..mssdadp1 + DLSYM_GOT guards")


def main():
    audit_qemu_invariants()
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "stills_fx_pool.h"
        labels = build_pool_header(pool_h)

        # 1. Host pure-C unit tests (-O2 -Wall -Wextra -Werror): BOTH standalone & firmware pool!
        exe_host = _paths.host_exe(td / "test_stills_fx_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR), str(_paths.find_file("test_stills_fx_v1.c")),
             str(_paths.find_file("stills_fx_core.c")), str(_paths.find_file("stills_fx_hot.c")),
             "-o", str(exe_host)])
        print(run([str(exe_host), str(LIBMPR_P)], cwd=td).strip())

        # 1b. Real WSL2 QEMU AArch64 unit tests!
        if not _paths.skip_qemu():
            sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
            import layer1_qemu_harness as L1
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            aarch64_exe = td / "test_stills_fx_aarch64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                 "-static", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR),
                 str(_paths.find_file("test_stills_fx_v1.c")),
                 str(_paths.find_file("stills_fx_core.c")), str(_paths.find_file("stills_fx_hot.c")),
                 "-lm", "-o", str(aarch64_exe)])
            print("  WSL2 QEMU AArch64:", run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(aarch64_exe)], cwd=td).strip())
        else:
            print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

        # 2. Build menu/hook sites & compile freestanding Cortex-A53 PIC block
        pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_sites(labels)
        block, code_bytes, rows_off, syms = compile_pic_block(pool_h, block_rows)
        blk_sha = hashlib.sha256(block).hexdigest()
        print(f"PIC block built: {len(block)} B total ({code_bytes} B code+rodata + {len(block)-rows_off} B rows), SHA256={blk_sha[:16]}...")

    off_of = {
        "rows":   rows_off,
        "cond":   syms["sfx_cond"],
        "get":    syms["sfx_get"],
        "set":    syms["sfx_set"],
        "commit": syms["sfx_commit"],
        "avail":  syms["sfx_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]

    # 3. Cross-module collision audit across ALL helper & helper_pp headers
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    # 4. Generate expected_pb_stills_fx_c2_v1.h inside OUT_DIR
    assert max(len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)) <= 80, (len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees))
    app_sha = hashlib.sha256(appfw.buf).hexdigest()
    out = [
        f"/* Generated by build_stills_fx_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 80",
        f"static const struct pb_site pb_s0[{len(pb_s0)}] = {{",
    ]
    for va, k, ob, nb in pb_s0:
        out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    out.append("};")
    out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
    for va, k, ob, nb, _ in pb_ds:
        out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    out.append("};")
    foffs = ", ".join(f"0x{e[4]:x}" for e in pb_ds)
    out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {foffs} }};")
    out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, bo in pb_ptr:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{bo:x} }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(pb_trees)}] = {{")
    for c, key, ov, nv in pb_trees:
        out.append(f"    {{ 0x{c:x}, {key}, {ov}, {nv} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        out.append("    " + hx(block[i : i + 16]) + ",")
    out.append("};")

    hdr_text = "\n".join(out) + "\n"
    OUT_PP.mkdir(parents=True, exist_ok=True)
    OUT_DES.mkdir(parents=True, exist_ok=True)
    OUT_C2.mkdir(parents=True, exist_ok=True)
    (OUT_PP / f"expected_pb_{DESIGN}.h").write_text(hdr_text, encoding="ascii", newline="\n")

    # 5. Generate & dual-deploy modding/designs/stills_fx_c2_v1.json (test + kit byte-identical)
    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": (
            "ILCE-7CM2 (A7C II): 33 MP In-Camera Double Exposure + 35mm Stills Film Grain "
            "(Fine / Classic 400 / Pushed 800T + Warm Red Halation) & Anamorphic 1.33x / 1.6x "
            "Stills De-Squeeze JPEG Engine (100% RAM-Only, 0 NVRAM)"
        ),
        "generated_by": "build_stills_fx_v1.py",
        "library": "appFw.so",
        "levels": [36, 37, 38],
        "nvram_writes": 0,
        "artifact_sha256": {
            "appFw.so": app_sha,
            "libObj.so": hashlib.sha256(libobj.buf).hexdigest(),
            "libmpr.so": hashlib.sha256(libmpr.buf).hexdigest(),
            "cpapp-b.bin": hashlib.sha256(CPAPP_P.read_bytes()).hexdigest(),
        },
        "menu": {
            "path": "MENU > Shooting > Shutter/Silent > Stills Film FX",
            "leaf_va": hex(LEAF_VA),
            "mid": hex(LEAF_MID),
            "screen_id": "0x02e1",
            "didx_patched": "0x00d4",
            "group": LEAF_GRP,
            "sid": hex(LEAF_SID),
            "modes": [
                {"index": i, "name": nm, "alias": a, "row_va": hex(ROW_VAS[a])}
                for i, (a, nm) in enumerate(zip(ALIASES, MODE_NAMES))
            ],
        },
        "custom_key": {
            "path": "MENU > Setup > Operation Customize > Custom Key/Dial Set. (Stills) > Shooting > Shutter/Silent > Stills Film FX",
            "table_va": hex(CK_TABLE_VA),
            "group_va": hex(CK_GRP_VA),
            "count_va": hex(CK_CNT_VA),
            "slot_va": hex(CK_SLOT8_VA),
            "col9_va": hex(CK_COL9_VA),
            "stills_key_mask_hex": CK_KEY_MASK.hex(),
            "event_donor_leaf_va": hex(EV_DONOR_LEAF),
            "ev_on": hex(EV_ON),
            "ev_off": hex(EV_OFF),
            "ev_tree_container_va": "0x7603030",
            "ev_tree_old_mid": EV_TREE_OLD,
            "ev_tree_new_mid": LEAF_GRP,
            "shooting_layer_screen": "0x00d4",
        },
        "hook": {
            "callsite_va": hex(HOOK_CALL_VA),
            "stock_callee_va": hex(STOCK_CALLEE),
            "rx_cave_va": hex(CAVE_VA),
            "rx_cave_bytes": 56,
            "dmm_mapper": "2-tier libmpr get_mem_unit (0x2b21e8) pre-mapped stream pool + /dev/mem O_SYNC fallback",
            "targets": [
                "JpgInfo.mainJpg (+0x90, 0x676, BIONZ XR headerless-SOI FFDB)",
                "JpgInfo.screenNail (+0xb0, 0x675, 0xa4 prefix + headerless-SOI FFDB)",
                "JpgInfo.thumJpg (+0xa0, 0x674, standard FFD8 SOI)",
            ],
            "double_exposure_max_ram_bytes": 48 * 1024 * 1024,
            "stage_max_ram_bytes": 48 * 1024 * 1024,
        },
        "telemetry_dw24": [
            "staged", "gets", "commits", "last", "label", "label_id",
            "mode", "shots_processed", "double_exp_armed", "last_err",
            "ms_elapsed", "last_wh", "last_in_bytes", "last_out_bytes",
            "dexp_buf_bytes", "mmap_active", "pass_thru_cnt", "busy_skips",
            "scn_processed", "thm_processed", "mode_switches", "dmm_map_ok",
            "dmm_map_fail", "shot_seq",
        ],
        "block": {
            "magic": hex(MAGIC),
            "bytes": len(block),
            "code_bytes": code_bytes,
            "rows_off": rows_off,
            "sha256": blk_sha,
            "entries": {k: hex(v) for k, v in sorted(syms.items())},
        },
        "pb_s0_sites": [{"va": hex(va), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb in pb_s0],
        "pb_ds_sites": [{"va": hex(va), "foff": hex(fo), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb, fo in pb_ds],
        "pb_ptrs": [{"va": hex(va), "foff": hex(fo), "old_target": hex(ot), "block_off": hex(bo)} for va, fo, ot, bo in pb_ptr],
        "pb_trees": [{"container": hex(c), "key": key, "old": ov, "new": nv} for c, key, ov, nv in pb_trees],
    }
    des_bytes = (json.dumps(des_doc, indent=2) + "\n").encode("utf-8")
    (OUT_DES / f"{DESIGN}.json").write_bytes(des_bytes)

    # 6. Cross-compile Levels 36, 37, 38 .so from lean stills_fx_loader.c (STAGED IN OUT_C2 ONLY!)
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics", "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants", "-fno-ident",
        "-fno-stack-protector", "-fno-builtin", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
        "-fno-jump-tables", "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,--gc-sections", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    # Internal compact site-table header for Level 37 only (keeps expected_pb_*.h 100% standard
    # and pb_block 100% uncompressed verbatim inside libJit_c2_level37_stills_fx_c2_v1.so!)
    assert all(fo == va - RW_DELTA for va, _, _, _, fo in pb_ds), "pb_ds foff != va - RW_DELTA"
    def pack_sites(items):
        buf = bytearray()
        for va, k, ob, nb in items:
            assert 1 <= len(ob) <= 16
            buf += struct.pack("<IBB", va, len(ob), k) + ob
            if k == 1:
                assert len(nb) == len(ob)
                buf += nb
        return bytes(buf)
    s0_pk = pack_sites(pb_s0)
    ds_pk = pack_sites([(va, k, ob, nb) for va, k, ob, nb, _ in pb_ds])
    pk_lines = [
        f"/* Internal packed-site L37 header for {DESIGN} (pb_block stays 100% uncompressed!). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_RW_DELTA 0x{RW_DELTA:x}ULL",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 80",
        f"static const u8 pb_s0_pk[{len(s0_pk)}] = {{",
    ]
    for i in range(0, len(s0_pk), 16):
        pk_lines.append("    " + hx(s0_pk[i : i + 16]) + ",")
    pk_lines.append("};")
    pk_lines.append(f"static const u8 pb_ds_pk[{len(ds_pk)}] = {{")
    for i in range(0, len(ds_pk), 16):
        pk_lines.append("    " + hx(ds_pk[i : i + 16]) + ",")
    pk_lines.append("};")
    assert all(foff == va - RW_DELTA and bo <= 0xFFFF for va, foff, _, bo in pb_ptr)
    assert all(0 <= ov <= 0xFFFF and 0 <= nv <= 0xFFFF for _, _, ov, nv in pb_trees)
    pk_lines.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, bo in pb_ptr:
        pk_lines.append(f"    {{ 0x{va:x}, 0x{old_t:x}, 0x{bo:x} }},")
    pk_lines.append("};")
    pk_lines.append(f"static const volatile struct pb_treev pb_trees[{len(pb_trees)}] = {{")
    for c, key, ov, nv in pb_trees:
        pk_lines.append(f"    {{ 0x{c:x}, {key}, {ov}, {nv} }},")
    pk_lines.append("};")
    pk_lines.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    pk_lines.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        pk_lines.append("    " + hx(block[i : i + 16]) + ",")
    pk_lines.append("};")
    pk_h = BUILD_ROOT / f"expected_pb_{DESIGN}_pk.h"
    pk_h.write_text("\n".join(pk_lines) + "\n", encoding="ascii", newline="\n")

    loader_c = _paths.find_file("stills_fx_loader.c")
    pb_h_arg = f'-DPB_H="{(OUT_PP / f"expected_pb_{DESIGN}.h").resolve().as_posix()}"'
    pb_pk_arg = f'-DPB_PK_H="{pk_h.resolve().as_posix()}"'

    pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else ([pb_pk_arg] if lv == 37 else [])
        run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        headroom = 65520 - len(data)
        if lv == 37:
            assert block in data, f"{out_so.name}: embedded pb_block bytes mismatch!"
            assert headroom >= 0, f"L37 exceeded 65,520 B limit: {len(data)} B!"
        print(f"BUILT STAGED {out_so.name}: {len(data)} B (<= 65520 B, headroom={headroom} B), SHA256={sha}")
        pins[lv] = (sha, len(data))

    # 7. Run c2_level_run --selftest (36/36 checks per level = 108/108 PASS!)
    run_c2_selftests(pins)

    print(f"\n=== SUMMARY PINS ({DESIGN}) ===")
    for lv, (sha, sz) in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
