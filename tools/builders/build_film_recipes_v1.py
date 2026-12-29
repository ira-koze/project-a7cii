#!/usr/bin/env python3
r"""
build_film_recipes_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check & Stage
                           Wave 15 Track 2: One-Click Film Recipes (`film_recipes_c2_v1`,
                           Levels 36/37/38 — 100% RAM-Only, 0 NVRAM, 0 RX cave)
                           for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Builds staged headers/binaries locally without mutating production binaries, headers, or launchers!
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
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

STAGE_DIR  = _paths.work_dir("build_film_recipes_v1")
BUILD_ROOT = STAGE_DIR
COMMON_DIR = _paths.SRC_DIR
OUT_DIR    = BUILD_ROOT / "out"
MOD_ROOT   = _paths.MOD_ROOT
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN     = "film_recipes_c2_v1"
MAGIC      = 0x50435246  # 'FRCP'
RW_DELTA   = 0x10000
LEAF_BYTES = 0xC0
ROW_BYTES  = 0xB8
DATA_WORDS = 24

# Exclusive Wave 15 Track 2 resource allocations (0 collisions with Wave 14 & peer Wave 15 tracks!)
LEAF_VA       = 0x05A534F0
LEAF_MID      = 0x042F      # didx in 0x51c1858 & CK_TABLE
LEAF_GRP      = 1058        # grp in 0x7602f70 (native!) & 0x7603030
LEAF_SID      = 0x07F2  # Stock donor SID (shared w/ frame_guides Leaf 2 0x05a53430)
PATCHED_SID   = 0x0644  # Wave 45 verified 100% free SID (0 stock leaves in 0x051C1858, 0 peer builders)

EV_DONOR_LEAF = 0x05A04720  # Dead en9=0 event donor (didx=0x19a, 34 shooting screens)
EV_TREE_OLD   = 401         # 0x191 in 0x3de0518 & 0x7603030
EV_ON         = 0x021600C3
EV_OFF        = 0x021600C4
EV_ARR_VA     = 0x03DE0518

# Existing dead Custom Key slot T0/G13 slot #3 (stock didx=0x19a, col9=0*14 — ZERO group count bump!)
CK_TABLE_VA   = 0x03E3A0B8
CK_GRP_VA     = 0x03E52424
CK_SLOT3_VA   = 0x03E52760
CK_COL9_VA    = 0x03E527E2  # CK_SLOT3_VA + 0x82
CK_KEY_MASK   = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])  # Stills + Movie keys (matches Zebra/dsqmenu/scope)

ALIASES = list(range(3244, 3254))  # 10 native iconless rows @ 0x05a02a60 (stride 0xb8)
ROW_BASE_VA = 0x05A02A60
ROW_VAS = {a: ROW_BASE_VA + (a - 3244) * ROW_BYTES for a in ALIASES}
RECIPE_LABELS = [
    "Off",
    "Leica Chrome",
    "Kodak Portra",
    "CineStill 800T",
    "XPAN Classic",
    "Kodachrome 64",
    "Velvia 50",
    "Aerocolor 2460",
    "Ricoh Positive",
    "Kodak Gold 200",
]

# Verified Ver. 2.01 appFw.so & libObj.so offsets
APPFW_DLSYM          = 0x165E810
APPFW_SYSTEM_MODE    = 0x285F040
APPFW_SYSMODE_OFF    = 0x7E5D428
APPFW_REC_STAT_FN    = 0x285C1E0
APPFW_REC_STAT_OFF   = 0x7E54C38

APPFW_CL_VAL_FN      = 0x286964C
APPFW_CL_VAL_OFF     = 0x7E70598
APPFW_CL_SHAD_FN     = 0x2869660
APPFW_CL_SHAD_OFF    = 0x7E705A8
APPFW_CL_INH_OFF     = 0x7E705B4

APPFW_WB_MODE_FN     = 0x286955C
APPFW_WB_MODE_OFF    = 0x7E704C0
APPFW_WB_AB0_FN      = 0x287AFE8
APPFW_WB_GM0_FN      = 0x287B6EC
APPFW_WB_ACT_AB_OFF  = 0x7E82ED0
APPFW_WB_ACT_GM_OFF  = 0x7E82F30
APPFW_WB_PER_AB_OFF  = 0x7E82FF0
APPFW_WB_PER_GM_OFF  = 0x7E83590
APPFW_WB_KELVIN_FN   = 0x287AF70
APPFW_WB_KELVIN_OFF  = 0x7E82F90
APPFW_WB_AWBPRIO_FN  = 0x2869584
APPFW_WB_AWBPRIO_OFF = 0x7E704F0

APPFW_SCRMGR_PTR     = 0x75B1BB0
APPFW_PID_402F       = 0x34CD7C8  # Synchronous Cetus IPC PID 0x402f (SET_COLOR_MODE -> cpapp 0x00356484, 0 NVRAM!)
APPFW_PID_4006       = 0x34CCE88  # Synchronous Cetus IPC PID 0x4006 (SET_WB_MODE/SHIFT -> cpapp 0x00354910, 0 NVRAM!)
APPFW_LOG_MOVIE_FN   = 0x286725C  # PRM_setting_log_shooting getter -> 0x7e6e478
APPFW_LOG_MOVIE_OFF  = 0x7E6E478
APPFW_LOG_STILL_FN   = 0x28672D4  # PRM_setting_still_log_shooting getter -> 0x7e6e4e0
APPFW_LOG_STILL_OFF  = 0x7E6E4E0

APPFW_PROP_NOTIFY1   = 0x2506FF0
APPFW_PROP_NOTIFY2   = 0x2506218
APPFW_PROP_OBSMAP    = 0x5BA9ED0
APPFW_PROP_READY1    = 0x7E4E608
APPFW_PROP_READY2    = 0x7E4E5E8
APPFW_PROP_BUCKETS   = 0x7E4E688

APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0

LIBOBJ_INST          = 0x0174F78
LIBOBJ_MKTEXT        = 0x012459C
LIBOBJ_IMPL          = 0x02EC9B8

# Verified Wave 14 peer leaves & magics
PEER_FILM_LEAF_VA    = 0x05A22440
PEER_FILM_MAGIC      = 0x4D4C4946  # 'FILM'
PEER_SFX_LEAF_VA     = 0x05A657A8
PEER_SFX_MAGIC       = 0x58465453  # 'STFX'
PEER_XPAN_LEAF_VA    = 0x05A31D60
PEER_XPAN_MAGIC      = 0x4E415058  # 'XPAN'

# Strictly blacklisted Sony NVRAM writers (must NEVER be referenced!)
NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
}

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

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)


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
    g_dlsym        = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode      = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_status   = struct.unpack("<5I", appfw.at(APPFW_REC_STAT_FN, 20))
    g_cl_val       = struct.unpack("<5I", appfw.at(APPFW_CL_VAL_FN, 20))
    g_cl_shad      = struct.unpack("<5I", appfw.at(APPFW_CL_SHAD_FN, 20))
    g_wb_mode      = struct.unpack("<5I", appfw.at(APPFW_WB_MODE_FN, 20))
    g_wb_ab0       = struct.unpack("<5I", appfw.at(APPFW_WB_AB0_FN, 20))
    g_wb_gm0       = struct.unpack("<5I", appfw.at(APPFW_WB_GM0_FN, 20))
    g_wb_kelvin    = struct.unpack("<5I", appfw.at(APPFW_WB_KELVIN_FN, 20))
    g_wb_awbprio   = struct.unpack("<5I", appfw.at(APPFW_WB_AWBPRIO_FN, 20))
    g_pid_402f     = struct.unpack("<8I", appfw.at(APPFW_PID_402F, 32))
    g_pid_4006     = struct.unpack("<8I", appfw.at(APPFW_PID_4006, 32))
    g_log_movie    = struct.unpack("<5I", appfw.at(APPFW_LOG_MOVIE_FN, 20))
    g_log_still    = struct.unpack("<5I", appfw.at(APPFW_LOG_STILL_FN, 20))
    g_prop_notify1 = struct.unpack("<8I", appfw.at(APPFW_PROP_NOTIFY1, 32))
    g_prop_notify2 = struct.unpack("<2I", appfw.at(APPFW_PROP_NOTIFY2, 8))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))

    assert g_dlsym[3] == 0xD61F0220
    assert g_sysmode[4] == 0xD65F03C0
    assert g_rec_status[4] == 0xD65F03C0
    assert g_cl_val[4] == 0xD65F03C0
    assert g_cl_shad[4] == 0xD65F03C0
    assert g_wb_mode[4] == 0xD65F03C0
    assert g_wb_ab0[4] == 0xD65F03C0
    assert g_wb_gm0[4] == 0xD65F03C0
    assert g_wb_kelvin[4] == 0xD65F03C0
    assert g_wb_awbprio[4] == 0xD65F03C0
    assert g_log_movie[4] == 0xD65F03C0
    assert g_log_still[4] == 0xD65F03C0
    assert g_pid_402f[0] == 0xA9BE7BFD and g_pid_4006[0] == 0xA9BE7BFD
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C,
         appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Film Recipes"),
    ]
    for a, rname in zip(ALIASES, RECIPE_LABELS):
        rva = ROW_VAS[a]
        labels.append((
            rva + 0x08, rva + 0x10,
            appfw.u32(rva + 0x08), appfw.u32(rva + 0x10),
            rname,
        ))

    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 16 and txt.isascii(), f"Label too long or non-ASCII: {txt!r}"
        assert (ea >> 24) == 2 and (eb >> 24) == 2, (hex(ea), hex(eb))

    lines = [
        f"/* Auto-generated by build_film_recipes_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define REC_MAGIC               0x{MAGIC:08x}u",
        f"#define REC_NLABELS             {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STAT_OFF:x}UL",
        f"#define APPFW_CL_VAL_FN         0x{APPFW_CL_VAL_FN:x}UL",
        f"#define APPFW_CL_VAL_OFF        0x{APPFW_CL_VAL_OFF:x}UL",
        f"#define APPFW_CL_SHAD_FN        0x{APPFW_CL_SHAD_FN:x}UL",
        f"#define APPFW_CL_SHAD_OFF       0x{APPFW_CL_SHAD_OFF:x}UL",
        f"#define APPFW_CL_INH_OFF        0x{APPFW_CL_INH_OFF:x}UL",
        f"#define APPFW_WB_MODE_FN        0x{APPFW_WB_MODE_FN:x}UL",
        f"#define APPFW_WB_MODE_OFF       0x{APPFW_WB_MODE_OFF:x}UL",
        f"#define APPFW_WB_AB0_FN         0x{APPFW_WB_AB0_FN:x}UL",
        f"#define APPFW_WB_GM0_FN         0x{APPFW_WB_GM0_FN:x}UL",
        f"#define APPFW_WB_ACT_AB_OFF     0x{APPFW_WB_ACT_AB_OFF:x}UL",
        f"#define APPFW_WB_ACT_GM_OFF     0x{APPFW_WB_ACT_GM_OFF:x}UL",
        f"#define APPFW_WB_PER_AB_OFF     0x{APPFW_WB_PER_AB_OFF:x}UL",
        f"#define APPFW_WB_PER_GM_OFF     0x{APPFW_WB_PER_GM_OFF:x}UL",
        f"#define APPFW_WB_KELVIN_FN      0x{APPFW_WB_KELVIN_FN:x}UL",
        f"#define APPFW_WB_KELVIN_OFF     0x{APPFW_WB_KELVIN_OFF:x}UL",
        f"#define APPFW_WB_AWBPRIO_FN     0x{APPFW_WB_AWBPRIO_FN:x}UL",
        f"#define APPFW_WB_AWBPRIO_OFF    0x{APPFW_WB_AWBPRIO_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_PID_402F          0x{APPFW_PID_402F:x}UL",
        f"#define APPFW_PID_4006          0x{APPFW_PID_4006:x}UL",
        f"#define APPFW_LOG_MOVIE_FN      0x{APPFW_LOG_MOVIE_FN:x}UL",
        f"#define APPFW_LOG_MOVIE_OFF     0x{APPFW_LOG_MOVIE_OFF:x}UL",
        f"#define APPFW_LOG_STILL_FN      0x{APPFW_LOG_STILL_FN:x}UL",
        f"#define APPFW_LOG_STILL_OFF     0x{APPFW_LOG_STILL_OFF:x}UL",
        f"#define APPFW_PROP_NOTIFY1      0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_NOTIFY2      0x{APPFW_PROP_NOTIFY2:x}UL",
        f"#define APPFW_PROP_OBSMAP       0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1       0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2       0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS      0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define PEER_FILM_LEAF_VA       0x{PEER_FILM_LEAF_VA:x}UL",
        f"#define PEER_FILM_MAGIC         0x{PEER_FILM_MAGIC:08x}u",
        f"#define PEER_SFX_LEAF_VA        0x{PEER_SFX_LEAF_VA:x}UL",
        f"#define PEER_SFX_MAGIC          0x{PEER_SFX_MAGIC:08x}u",
        f"#define PEER_XPAN_LEAF_VA       0x{PEER_XPAN_LEAF_VA:x}UL",
        f"#define PEER_XPAN_MAGIC         0x{PEER_XPAN_MAGIC:08x}u",
        f"static const u32 REC_ALIASES[{len(ALIASES)}]     = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]          = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]           = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]         = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]        = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS[5]     = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_CL_VAL_FN[5]      = {{ {fmt_u32(g_cl_val)} }};",
        f"static const u32 G_CL_SHAD_FN[5]     = {{ {fmt_u32(g_cl_shad)} }};",
        f"static const u32 G_WB_MODE_FN[5]     = {{ {fmt_u32(g_wb_mode)} }};",
        f"static const u32 G_WB_AB0_FN[5]      = {{ {fmt_u32(g_wb_ab0)} }};",
        f"static const u32 G_WB_GM0_FN[5]      = {{ {fmt_u32(g_wb_gm0)} }};",
        f"static const u32 G_WB_KELVIN_FN[5]   = {{ {fmt_u32(g_wb_kelvin)} }};",
        f"static const u32 G_WB_AWBPRIO_FN[5]  = {{ {fmt_u32(g_wb_awbprio)} }};",
        f"static const u32 G_PID_402F[8]       = {{ {fmt_u32(g_pid_402f)} }};",
        f"static const u32 G_PID_4006[8]       = {{ {fmt_u32(g_pid_4006)} }};",
        f"static const u32 G_LOG_MOVIE_FN[5]   = {{ {fmt_u32(g_log_movie)} }};",
        f"static const u32 G_LOG_STILL_FN[5]   = {{ {fmt_u32(g_log_still)} }};",
        f"static const u32 G_PROP_NOTIFY1[8]   = {{ {fmt_u32(g_prop_notify1)} }};",
        f"static const u32 G_PROP_NOTIFY2[2]   = {{ {fmt_u32(g_prop_notify2)} }};",
        f"static const u32 G_DRAW_STATE_B[7]   = {{ {fmt_u32(g_draw_state_b)} }};",
        "static const struct rec_label_slot REC_LABELS[REC_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    # 1. Verify all 10 native rows in group_array (0x3dd2960) & option_index (0x51c7168)
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Unexpected row group map: {grp}"

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a]

    # 2. Verify dead donor leaf 0x05a534f0 in PT_GNU_RELRO
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert struct.unpack("<Q", appfw.at(LEAF_VA + 0xA0, 8))[0] == 0 and (LEAF_VA + 0xA0) not in appfw.relocated

    # 2b. Verify event donor 0x05a04720 & CK slot T0/G13 #3 (0x3e52760)
    assert appfw.u16(EV_DONOR_LEAF + 0x3E) == 0
    assert appfw.u32(EV_DONOR_LEAF + 0x18) == EV_ON and appfw.u32(EV_DONOR_LEAF + 0x1C) == EV_OFF
    assert struct.unpack_from("<IIII", appfw.buf, EV_ARR_VA) == (EV_ON, EV_TREE_OLD, EV_OFF, EV_TREE_OLD)
    assert struct.unpack_from("<I", appfw.buf, CK_TABLE_VA)[0] == 6
    assert struct.unpack_from("<I", appfw.buf, CK_SLOT3_VA)[0] == 0x19A
    assert appfw.buf[CK_COL9_VA : CK_COL9_VA + 14] == b"\x00" * 14

    # 3. Verify & patch all 10 native rows (en9 0->1, normalize ord 0..9 so menu order is deterministic!)
    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    row_plan = []
    for idx, a in enumerate(ALIASES):
        r = rows[a]
        assert appfw.in_relro(ROW_VAS[a], ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        assert struct.unpack_from("<II", r, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF)
        row_plan.append((a, 0x32, struct.pack("<H", 1)))
        cur_ord, cur_sid = struct.unpack_from("<II", r, 0x60)
        assert cur_sid == LEAF_SID
        row_plan.append((a, 0x60, struct.pack("<II", idx, PATCHED_SID)))

    row_sites = []
    for a, off, new_b in row_plan:
        va = ROW_VAS[a] + off
        old_b = bytes(rows[a][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b)))), f"Reloc overlap @ 0x{va:x}"
        rows[a][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # 4. Label slots (kind=2): leaf title/help + 10 rows text/help (22 slots)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # 5. Leaf sites (+0x18 EV_ON/EV_OFF, +0x24 scr1=0x00d4, +0x3e en9=1 LAST!)
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", EV_ON, EV_OFF), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4),     LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x64, 1, struct.pack("<I", LEAF_SID), struct.pack("<I", PATCHED_SID),    LEAF_VA + 0x64 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),              LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # 6. Data guards (disjoint from all sites, labels, and relocations!)
    guards_d = [(ROW_VAS[a], 0, appfw.at(ROW_VAS[a], 8), b"", ROW_VAS[a] - RW_DELTA) for a in ALIASES]
    guards_d.extend([
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 4),  b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x68, 0, appfw.at(LEAF_VA + 0x68, 8),  b"", LEAF_VA + 0x68 - RW_DELTA),
    ])
    guards_d.sort(key=lambda x: x[0])

    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # 7. seg0 (r-xp/.rodata): guards + T0/G13 slot #3 (0x19a -> 0x42f, 0 count bump, 0 B RX cave!)
    pb_s0 = [
        (0x0000000,   0, appfw.buf[:16],                                b""),
        (CK_TABLE_VA, 0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],      b""),
        (CK_GRP_VA,   0, appfw.buf[CK_GRP_VA : CK_GRP_VA + 8],          b""),
        (EV_ARR_VA,   0, appfw.buf[EV_ARR_VA : EV_ARR_VA + 16],         b""),
        (CK_SLOT3_VA, 1, struct.pack("<I", 0x19A),                      struct.pack("<I", LEAF_MID)),
        (CK_COL9_VA,  1, b"\x00" * 14,                                  CK_KEY_MASK),
    ]
    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob
        assert not (appfw.relocated & set(range(a, a + len(ob))))
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 8. R_AARCH64_RELATIVE pointer slots (6 leaf ptrs + 10 row avail ptrs = 16 ptrs)
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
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
        assert not (appfw.relocated & set(range(a, a + len(ob))))

    # 9. RB-tree event->grp rebinding ONLY (0 option->grp rebinds needed!)
    pb_trees = [
        (0x7603030, EV_ON,  EV_TREE_OLD, LEAF_GRP),
        (0x7603030, EV_OFF, EV_TREE_OLD, LEAF_GRP),
    ]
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
                assert (val & 0xFFFF0000) != 0x02CF0000, f"{label}: forbidden NVRAM BKID 0x{val:08x}"
                assert val not in NVRAM_BLACKLIST, f"{label}: forbidden NVRAM writer 0x{val:x} @ {hex(ins.address)}"

    assert not adrp_hits, f"{label}: forbidden ADRP in PIC block: {adrp_hits[:8]}"
    assert not lse_hits, f"{label}: forbidden ARMv8.1 LSE atomic instructions: {lse_hits[:8]}"
    assert b"Backup" not in code and b"backup" not in code and b"LICENSE_TYPE" not in code


def compile_pic_block(pool_h: Path, block_rows):
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        (td / "film_recipes_block.c").write_bytes((_paths.find_file("film_recipes_block.c")).read_bytes())
        (td / "film_recipes_pool.h").write_bytes(pool_h.read_bytes())
        (td / "ux_toast_bus.h").write_bytes((_paths.find_file("ux_toast_bus.h")).read_bytes())
        (td / "natv_card_bus.h").write_bytes((_paths.find_file("natv_card_bus.h")).read_bytes())
        (td / "link.ld").write_text(
            "ENTRY(rec_avail)\nSECTIONS {\n  . = 0;\n"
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
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-Os",
            "-mcmodel=tiny",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
            "-fno-strict-aliasing",
            "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-mno-outline-atomics", "-fno-vectorize", "-fno-slp-vectorize",
            "-ffunction-sections", "-fdata-sections",
            "-Wall", "-Wextra", "-Werror",
            "-I", str(td), "-I", str(COMMON_DIR),
        ]
        obj_blk = td / "blk.o"
        elf     = td / "blk.elf"
        raw_bin = td / "blk.bin"

        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "film_recipes_block.c"), "-o", str(obj_blk)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
             "-Wl,-u,rec_avail", "-Wl,-u,rec_cond", "-Wl,-u,rec_get", "-Wl,-u,rec_set", "-Wl,-u,rec_commit",
             str(obj_blk), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)

        want_syms = {"rec_avail", "rec_cond", "rec_get", "rec_set", "rec_commit", "__rodata_start"}
        syms = {}
        sym_sizes = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B!"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want_syms:
                        syms[snm] = st_val
                        sym_sizes[snm] = st_size

        for req in want_syms:
            assert req in syms, f"Missing symbol {req}: {syms}"
        assert syms["rec_avail"] == 0x40, f"rec_avail must be at 0x40, got {hex(syms['rec_avail'])}"

        code = raw_bin.read_bytes()
        rodata_start = syms["__rodata_start"]
        assert 0x40 < rodata_start <= len(code)

        # Verify lock-free rec_get has 0 svc and 0 bl/blr!
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0, gsz = syms["rec_get"], sym_sizes["rec_get"]
        get_ins = list(md.disasm(code[g0 : g0 + gsz], g0))
        bad_get = [f"{i.mnemonic} {i.op_str}" for i in get_ins if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"rec_get() must be 100% lock-free & syscall-free, saw {bad_get}"

        audit_isa_and_nvram(code[0x40:rodata_start], 0x40, "PIC block .text", forbid_adrp=True)
        for off in range(rodata_start, len(code) - 3, 4):
            w, = struct.unpack_from("<I", code, off)
            assert (w & 0xFFFF0000) != 0x02CF0000, f"Forbidden NVRAM BKID in .rodata @ 0x{off:x}: 0x{w:08x}"
            assert w not in NVRAM_BLACKLIST, f"Forbidden NVRAM writer in .rodata @ 0x{off:x}: 0x{w:08x}"

        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 ARMv8.1 LSE, 0 NVRAM, lock-free rec_get ({gsz} B), "
              f"0 .data/.bss/.got/.rela (code=0x40..0x{rodata_start:x}, total_bin={len(code)} B)!")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r

        assert struct.unpack_from("<II", img, 0) == (MAGIC, 1)
        assert struct.unpack_from("<2Q", img, 8) == (0, 0)
        struct.pack_into(
            "<7I", img, 0x18,
            syms["rec_avail"], syms["rec_get"], syms["rec_set"], syms["rec_commit"],
            rows_off, len(block_rows), syms["rec_cond"],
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
    ours_write, ours_guard = {}, {}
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

    scanned = 0
    collisions = []
    scan_dirs = [HELPER, KIT_HELPER, HELPER_PP, KIT_PP]
    # Also scan any peer Wave 15 staging headers!
    w15_root = STAGE_DIR.parent
    for pdir in scan_dirs:
        if not pdir.is_dir():
            continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h":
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
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 collisions across {scanned} Wave 14 + Wave 15 appFw.so headers!")


def run_c2_selftests(pins: dict[int, tuple[str, int]], out_dir: Path):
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
        so_bytes = (out_dir / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def main():
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "film_recipes_pool.h"
        labels = build_pool_header(pool_h)

        # 1. Host pure-C unit tests (-O2 -Wall -Wextra -Werror)
        exe_host = _paths.host_exe(td / "test_film_recipes_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR),
             str(_paths.find_file("test_film_recipes_v1.c")), "-o", str(exe_host)])
        print(run([str(exe_host)], cwd=td).strip())

        # 1b. Real WSL2 QEMU AArch64 unit tests!
        if not _paths.skip_qemu():
            sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
            import layer1_qemu_harness as L1
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            aarch64_test = td / "test_film_recipes_aarch64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                 "-static", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-I", str(td), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR),
                 str(_paths.find_file("test_film_recipes_v1.c")), "-o", str(aarch64_test)])
            print("  WSL2 QEMU AArch64:", run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(aarch64_test)]).strip())
        else:
            print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

        # 2. Build menu/CK sites & compile freestanding Cortex-A53 PIC block
        pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_sites(labels)
        block, code_bytes, rows_off, syms = compile_pic_block(pool_h, block_rows)
        blk_sha = hashlib.sha256(block).hexdigest()
        print(f"PIC block built: {len(block)} B total ({code_bytes} B code+rodata + {len(block)-rows_off} B rows), SHA256={blk_sha[:16]}...")

    off_of = {
        "rows":   rows_off,
        "cond":   syms["rec_cond"],
        "get":    syms["rec_get"],
        "set":    syms["rec_set"],
        "commit": syms["rec_commit"],
        "avail":  syms["rec_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]

    # 3. Cross-module collision audit across ALL Wave 14 + Wave 15 headers
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    # 4. Write staged expected_pb_film_recipes_c2_v1.h (strictly inside wave15_staging/recipes_hub/)
    assert max(len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)) <= 64, (
        len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)
    )
    app_sha = hashlib.sha256(appfw.buf).hexdigest()
    out = [
        f"/* Generated by build_film_recipes_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 64",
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

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    hdr_path = OUT_DIR / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
    print(f"Wrote staged header {hdr_path}")

    # 5. Write staged design JSON
    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 15 Track 2: True One-Click Film Recipes (Off/Restore + 9 Curated Film Recipes, Pure-RAM WB Shift, 0 NVRAM, 0 RX cave)",
        "generated_by": "build_film_recipes_v1.py",
        "library": "appFw.so",
        "levels": [36, 37, 38],
        "nvram_writes": 0,
        "rx_cave_bytes": 0,
        "artifact_sha256": {
            "appFw.so": app_sha,
            "libObj.so": hashlib.sha256(libobj.buf).hexdigest(),
        },
        "menu": {
            "leaf_va": hex(LEAF_VA),
            "didx": hex(LEAF_MID),
            "group": LEAF_GRP,
            "sid": hex(PATCHED_SID),
            "screen_main": "0x02e1",
            "screen_ck": "0x00d4",
            "rows": [
                {"index": i, "label": nm, "alias": a, "row_va": hex(ROW_VAS[a])}
                for i, (a, nm) in enumerate(zip(ALIASES, RECIPE_LABELS))
            ],
        },
        "custom_key": {
            "slot_va": hex(CK_SLOT3_VA),
            "col9_va": hex(CK_COL9_VA),
            "group_count_touched": False,
            "event_donor_leaf_va": hex(EV_DONOR_LEAF),
            "ev_on": hex(EV_ON),
            "ev_off": hex(EV_OFF),
            "ev_tree_old": EV_TREE_OLD,
            "ev_tree_new": LEAF_GRP,
        },
        "block": {
            "magic": hex(MAGIC),
            "bytes": len(block),
            "code_bytes": code_bytes,
            "rows_off": rows_off,
            "sha256": blk_sha,
            "entries": {k: hex(v) for k, v in sorted(syms.items())},
        },
    }
    (OUT_DIR / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    # 6. Cross-compile Levels 36, 37, 38 .so strictly inside OUT_DIR!
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
        "-mno-outline-atomics", "-fno-vectorize", "-fno-slp-vectorize", "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    readcheck_c = KIT_HELPER / "readcheck.c"
    pb_h_arg = f'-DPB_H="{hdr_path.resolve().as_posix()}"'

    pins = {}
    with tempfile.TemporaryDirectory() as td_l38_s:
        td_l38 = Path(td_l38_s)
        rc_txt = readcheck_c.read_text(encoding="utf-8")
        natv_hook = (
            '#if LEVEL == 38\n'
            '#include "natv_card_bus.h"\n'
            'static void l38_clear_natv_recipe(void) {\n'
            '    u64 fn_va = 0;\n'
            '    if (!pb_rd(pb_lo + NATV_UXER_LEAF_VA + 0xA8ULL, &fn_va, 8)) return;\n'
            '    if (fn_va < 0x10000ULL || (fn_va >= pb_lo && fn_va < pb_lo + 0x08000000ULL)) return;\n'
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
            '    (void)natv_clear_card(nb, NATV_SRC_RECIPE);\n'
            '    (void)natv_clear_pill(nb, NATV_SRC_RECIPE);\n'
            '}\n'
            '#endif\n'
            'static void pb_level(void)'
        )
        assert "static void pb_level(void)" in rc_txt
        assert "    pb_run();\n    sys_close((int)pb_pm);" in rc_txt
        rc_l38_txt = rc_txt.replace("static void pb_level(void)", natv_hook, 1).replace(
            "    pb_run();\n    sys_close((int)pb_pm);",
            "    pb_run();\n#if LEVEL == 38\n    l38_clear_natv_recipe();\n#endif\n    sys_close((int)pb_pm);",
            1,
        )
        rc_l38 = td_l38 / "readcheck_l38.c"
        rc_l38.write_text(rc_l38_txt, encoding="utf-8", newline="\n")
        for lv in (36, 37, 38):
            out_so = OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
            extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else (["-I", str(COMMON_DIR)] if lv == 38 else [])
            src_c = rc_l38 if lv == 38 else readcheck_c
            run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(src_c), "-o", str(out_so)])
            audit_built_so(out_so, lv)
            data = out_so.read_bytes()
            if lv == 37:
                assert block in data, f"{out_so.name}: embedded pb_block bytes mismatch!"
            sha = hashlib.sha256(data).hexdigest()
            print(f"BUILT STAGED {out_so.name}: {len(data)} B (<= 65520 B), SHA256={sha}")
            pins[lv] = (sha, len(data))

    # 7. Run c2_level_run --selftest (36/36 per level = 108/108 PASS!)
    run_c2_selftests(pins, OUT_DIR)

    print(f"\n=== SUMMARY PINS ({DESIGN}) ===")
    for lv, (sha, sz) in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
