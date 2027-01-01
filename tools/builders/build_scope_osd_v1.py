#!/usr/bin/env python3
"""
build_scope_osd_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check & Dual-Deploy
                        Wave 6 Live On-Screen Scope OSD (`scope_osd_c2_v1`, Levels 36/37/38)
                        for Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Menu Placement : MENU > Setup > Display Option > Cinema Scopes (donor leaf didx=0x422, 0x5a196d0,
                 directly beneath De-Squeeze Display didx=0x421!)
Custom Key     : MENU > Setup > Operation Customize > Custom Key/Dial Set. > Exposure/Color > Zebra Display
                 (slot[2] 0x3e5f6f0, count 0x3e5f4cc 2->3, key mask = Zebra Display / Gamma Disp. Assist Typ.)
5 Modes -> 6   : Off (3166), Waveform (3167), Vectorscope (1544), Histogram (1543), False Color (1542), IRE Spectrum (1537)
Live Video Tap : Hybrid 3-Tier Read-Only DMA:
                 Tier 1: VPH Ch0/Ch1 (0x02269860/0x022698f8, uncompressed when dcd==0)
                 Tier 2: AdamSequencer PRC 4-slot ring (0x01211c90, prefers L0 640x360/640x426 -> fallback L1 320x180/320x213, dcd=0 UYVY)
                 Tier 3: LC PRC descriptor (0x0169d868, prefers L0 640x360/640x426 -> fallback L1 320x180/320x213, dcd=0 UYVY)
UI Swap Hooks  : libObj ops[+0x20] (is_dirty, stock 0x159c28) & ops[+0xc8] (PrepareSwap, stock 0x159d80)
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import argparse
import hashlib
import importlib.util
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

STAGE_DIR    = _paths.work_dir("build_scope_osd_v1")
BUILD_ROOT   = STAGE_DIR
LOCAL_TOOLS  = Path(__file__).resolve().parent.parent
LOCAL_SRC    = LOCAL_TOOLS / "src"
LOCAL_TESTS  = LOCAL_TOOLS / "tests"
COMMON_DIR   = _paths.SRC_DIR
OUT_DIR      = BUILD_ROOT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_DESIGNS  = OUT_DIR / "designs"


def _find_src(name: str) -> Path:
    return _paths.find_file(name, extra_dirs=(LOCAL_SRC, LOCAL_TESTS))


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


MOD_ROOT     = _paths.MOD_ROOT
PY           = _paths.PY
DEV          = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P      = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P     = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSENCORE_P = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"

# Read-only peer header directories for cross-module collision audit ONLY (NEVER written!)
HELPER       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP       = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN       = "scope_osd_c2_v1"
MAGIC        = 0x504F4353  # 'SCOP'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0

# Verified 100%-dead Ver. 2.01 donor leaf & rows (ZERO live-leaf leaks, ZERO collisions across all peer modules!)
# Wave 29 Anti-Leak Fix: Replaced leaky File Format grp=34 rows (130..133 @ 0x59D72E0..0x59D7508, live didx=0x22 en9=1)
# with 100%-dead orphan donor leaf 0x5AB4B08 (didx=0x59e, en9=0, 0 tabs, 0 containers, grp=1424) rows 4734..4737!
LEAF_VA      = 0x5A196D0
LEAF_DIDX    = 0x422       # 1058 (Setup > Display Option, directly below De-Squeeze Display 0x421!)
LEAF_GRP     = 1045
LEAF_SID     = 0x07E9
DONOR_GRP    = 417
DONOR_SID    = 0x0638
DONOR2_GRP   = 1424
ALIASES      = [3166, 3167, 1544, 1543, 1542, 1537, 1523, 1524, 1530, 4734, 4735, 4736, 4737]
ROW_VAS      = {
    3166: 0x59EA008,  # Native row 0 -> Off
    3167: 0x59EA0C0,  # Native row 1 -> Waveform
    1544: 0x599E5F8,  # Free Angle donor (dead didx=0x1aa, en9=0) -> Vectorscope
    1543: 0x599E540,  # Free Angle donor (dead didx=0x1aa, en9=0) -> Histogram
    1542: 0x599E488,  # Free Angle donor (dead didx=0x1aa, en9=0) -> False Color (Cinema Exposure Key + IRE Legend Bar)
    1537: 0x599E0F0,  # Free Angle donor (dead didx=0x1aa, en9=0) -> IRE Spectrum (Full-Field 11-Band IRE Map + IRE Legend Bar)
    1523: 0x599D6E0,  # Wave 15 free Angle donor (dead didx=0x1aa, en9=0) -> RGB Parade (+ docked Traffic Light)
    1524: 0x599D798,  # Wave 15 free Angle donor (dead didx=0x1aa, en9=0) -> Traffic Light (RED/ARRI corner meter)
    1530: 0x599DBE8,  # Wave 15 free Angle donor (dead didx=0x1aa, en9=0) -> WF + Traffic (Waveform + docked Traffic Light)
    4734: 0x59E1D58,  # Wave 29 100%-dead grp=1424 (didx=0x59e, en9=0) -> EL Zone S-Log3 (15-Stop S-Log3 EL Zone, Movie + Stills!)
    4735: 0x59E1E10,  # Wave 29 100%-dead grp=1424 (didx=0x59e, en9=0) -> Astro Night Red (650 nm Scotopic Display, Movie + Stills!)
    4736: 0x59E1EC8,  # Wave 29 100%-dead grp=1424 (didx=0x59e, en9=0) -> ETTR Live (Zero-DMA HW Hist + PRC L1 Fallback)
    4737: 0x59E1F80,  # Wave 29 100%-dead grp=1424 (didx=0x59e, en9=0) -> Auto-ETTR Snap (1-Click Volatile EV/Shut/ISO Snap)
}

# Verified 100%-dead Custom Key event pair (from en9=0 Flash Timing Setting 0x5a654a8, grp=462)
EV_DONOR_LEAF = 0x5A654A8
EV_DONOR_MID  = 462
EV_ON         = 0x021600DB
EV_OFF        = 0x021600DC
EV_ARR_VA     = 0x3DE05D8

# Verified empty Custom Key slot[2] in T1 Exposure/Color / G6 Zebra Display (right next to Zebra Display!)
CK_TABLE_VA   = 0x3E3A0B8
CK_GRP_VA     = 0x3E5F4C4   # mgrp=21, title=0x0200608b, cnt=2
CK_CNT_VA     = 0x3E5F4CC
CK_LIKE_VA    = 0x3E5F4D0   # slot[0]: Zebra Display (didx=0x531)
CK_SLOT2_VA   = 0x3E5F6F0   # slot[2]: 0x110 zeroed bytes!
CK_COL9_VA    = 0x3E5F772   # CK_SLOT2_VA + 4 + 9 * 14
CK_KEY_MASK   = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])  # Stills + Movie keys (identical to Zebra & dsqmenu)

# Verified Ver. 2.01 appFw.so, libObj.so & libsencore.so function/global VAs
APPFW_DLSYM          = 0x165E810
APPFW_SYSTEM_MODE    = 0x285F040
APPFW_SYSMODE_OFF    = 0x7E5D428
APPFW_SCRMGR_PTR     = 0x75B1BB0
APPFW_SCRMGR_GETID   = 0x1E4BA34
APPFW_SCRMGR_TOPID   = 0x1E4BD4C
APPFW_REC_STATUS_FN     = 0x285C1E0
APPFW_REC_STATUS_OFF    = 0x7E54C38
APPFW_DISPLAY_OUTPUT    = 0x287FFB8
APPFW_DISP_OUT_OFF      = 0x7EAF260
APPFW_DRAW_STATE_B_FN   = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT  = 0x5B884E0
APPFW_DRAW_STATE_B_OFF  = 0x5C1EFE0
APPFW_LOG_SHOOT_FN      = 0x286725C
APPFW_LOG_SHOOT_OFF     = 0x7E6E478
APPFW_EMBED_LUT_FN      = 0x28672AC
APPFW_EMBED_LUT_OFF     = 0x7E6E4C0
APPFW_DISP_LUT_FN       = 0x286CB40
APPFW_DISP_LUT_OFF      = 0x7E73340
APPFW_GEN_MODE_FN       = 0x2879804
APPFW_GEN_MODE_OFF      = 0x7E81AF0

# Wave 24 Auto-ETTR Ver. 2.01 disassembly-verified zero-DMA readers & volatile IPCs (0 NVRAM!)
APPFW_HWHIST_FN         = 0x287D17C
APPFW_HWHIST_OFF        = 0x7E8A3C0
APPFW_PP_FN             = 0x286969C  # PRM_setting_picture_profile (sid=0x066d, 0=Off, 1..11=PP1..11, 12..15=PPLUT1..4)
APPFW_PP_OFF            = 0x7E705F0
APPFW_EXP_MODE_FN       = 0x287A4D0
APPFW_EXP_MODE_OFF      = 0x7E825F0
APPFW_EXP_COMP_FN       = 0x286900C
APPFW_EXP_COMP_OFF      = 0x7E6FFB8
APPFW_ISO_FN            = 0x2877E68
APPFW_ISO_OFF           = 0x7E800E0
APPFW_PID_4048          = 0x34CCB88
APPFW_PID_401C          = 0x34CD208
APPFW_PID_4029          = 0x34CD088

LIBOBJ_INST          = 0x174F78
LIBOBJ_MKTEXT        = 0x12459C
LIBOBJ_IMPL          = 0x2EC9B8
LIBOBJ_FBRM_PTR      = 0x2EBDE0
LIBOBJ_OPS_PTR       = 0x2EC900
LIBOBJ_GPERM         = 0x1074C8
LIBOBJ_IS_DIRTY      = 0x159C28
LIBOBJ_PRESWAP       = 0x159D80
LIBOBJ_GFXENG_INST   = 0x173A50
LIBOBJ_GFXENG_PTR    = 0x2EC998
LIBOBJ_DRAIN_WGT     = 0x173D6C

# Exact Ver. 2.01 libsencore.so dynsym offsets (verified dynamically from ELF below!)
SENCORE_DMM_ALLOC    = 0x0000EDA0
SENCORE_DMM_FREE     = 0x0000EFA4
SENCORE_DMA_XFER     = 0x00013D90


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
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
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

    def dynsym_va(self, name: str) -> int:
        e_shoff, = struct.unpack_from("<Q", self.buf, 0x28)
        e_shent, e_shnum = struct.unpack_from("<HH", self.buf, 0x3A)
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if sh_type == 11:  # SHT_DYNSYM
                str_off, = struct.unpack_from("<Q", self.buf, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    if st_shndx == 0:
                        continue
                    end = self.buf.index(b"\x00", str_off + st_name)
                    if self.buf[str_off + st_name : end].decode("ascii", "ignore") == name:
                        return st_val
        raise KeyError(name)


appfw      = Elf64(APPFW_P)
libobj     = Elf64(LIBOBJ_P)
libsencore = Elf64(LIBSENCORE_P)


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
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def build_pool_header(pool_h: Path):
    g_inst       = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext     = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_gperm      = struct.unpack("<8I", libobj.at(LIBOBJ_GPERM, 32))
    g_is_dirty   = struct.unpack("<6I", libobj.at(LIBOBJ_IS_DIRTY, 24))
    g_preswap    = struct.unpack("<6I", libobj.at(LIBOBJ_PRESWAP, 24))
    g_gfxeng_inst  = struct.unpack("<4I", libobj.at(LIBOBJ_GFXENG_INST, 16))
    g_drain_wgt    = struct.unpack("<8I", libobj.at(LIBOBJ_DRAIN_WGT, 32))
    g_scrmgr       = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top   = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_rec_status   = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_disp_out     = struct.unpack("<5I", appfw.at(APPFW_DISPLAY_OUTPUT, 20))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_log_shoot    = struct.unpack("<5I", appfw.at(APPFW_LOG_SHOOT_FN, 20))
    g_embed_lut    = struct.unpack("<5I", appfw.at(APPFW_EMBED_LUT_FN, 20))
    g_disp_lut     = struct.unpack("<5I", appfw.at(APPFW_DISP_LUT_FN, 20))
    g_gen_mode     = struct.unpack("<5I", appfw.at(APPFW_GEN_MODE_FN, 20))
    g_hwhist       = struct.unpack("<5I", appfw.at(APPFW_HWHIST_FN, 20))
    g_pp           = struct.unpack("<5I", appfw.at(APPFW_PP_FN, 20))
    g_exp_mode     = struct.unpack("<5I", appfw.at(APPFW_EXP_MODE_FN, 20))
    g_exp_comp     = struct.unpack("<5I", appfw.at(APPFW_EXP_COMP_FN, 20))
    g_iso          = struct.unpack("<5I", appfw.at(APPFW_ISO_FN, 20))
    g_pid_4048     = struct.unpack("<8I", appfw.at(APPFW_PID_4048, 32))
    g_pid_401c     = struct.unpack("<8I", appfw.at(APPFW_PID_401C, 32))
    g_pid_4029     = struct.unpack("<8I", appfw.at(APPFW_PID_4029, 32))

    # Verify exact Ver. 2.01 libObj GraphicsEngine singleton & libsencore.so dynsym offsets!
    assert libobj.dynsym_va("_ZN2ux6gfxeng14GraphicsEngine15sys_getInstanceEv") == LIBOBJ_GFXENG_INST
    assert libobj.relative[0x27DD10] == LIBOBJ_GFXENG_PTR
    assert g_gfxeng_inst[3] == 0xD65F03C0  # ret
    assert libsencore.dynsym_va("_Z9dmm_allocjPj") == SENCORE_DMM_ALLOC
    assert libsencore.dynsym_va("_Z8dmm_freej") == SENCORE_DMM_FREE
    assert libsencore.dynsym_va("sen_dma_transfer") == SENCORE_DMA_XFER
    g_dmm_alloc = struct.unpack("<8I", libsencore.at(SENCORE_DMM_ALLOC, 32))
    g_dmm_free  = struct.unpack("<8I", libsencore.at(SENCORE_DMM_FREE, 32))
    g_dma_xfer  = struct.unpack("<8I", libsencore.at(SENCORE_DMA_XFER, 32))

    # Verify GOT 0x5b54f38 -> APPFW_SCRMGR_PTR, GOT 0x5b884e0 -> APPFW_DRAW_STATE_B_OFF, and prologues
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF
    assert g_rec_status[4] == 0xD65F03C0    # ret
    assert g_disp_out[4] == 0xD65F03C0      # ret
    assert g_draw_state_b[6] == 0xD65F03C0  # ret
    assert g_log_shoot[4] == 0xD65F03C0     # ret
    assert g_embed_lut[4] == 0xD65F03C0     # ret
    assert g_disp_lut[4] == 0xD65F03C0      # ret
    assert g_gen_mode[4] == 0xD65F03C0      # ret
    assert g_hwhist[4] == 0xD65F03C0        # ret
    assert g_pp[4] == 0xD65F03C0            # ret
    assert g_exp_mode[4] == 0xD65F03C0      # ret
    assert g_exp_comp[4] == 0xD65F03C0      # ret
    assert g_iso[4] == 0xD65F03C0           # ret

    labels = [
        (LEAF_VA + 0x00,      LEAF_VA + 0x0C,      appfw.u32(LEAF_VA + 0x00),      appfw.u32(LEAF_VA + 0x0C),      "Cinema Scopes"),
        (ROW_VAS[3166] + 0x08, ROW_VAS[3166] + 0x10, appfw.u32(ROW_VAS[3166] + 0x08), appfw.u32(ROW_VAS[3166] + 0x10), "Off"),
        (ROW_VAS[3167] + 0x08, ROW_VAS[3167] + 0x10, appfw.u32(ROW_VAS[3167] + 0x08), appfw.u32(ROW_VAS[3167] + 0x10), "Waveform"),
        (ROW_VAS[1544] + 0x08, ROW_VAS[1544] + 0x10, appfw.u32(ROW_VAS[1544] + 0x08), appfw.u32(ROW_VAS[1544] + 0x10), "Vectorscope"),
        (ROW_VAS[1543] + 0x08, ROW_VAS[1543] + 0x10, appfw.u32(ROW_VAS[1543] + 0x08), appfw.u32(ROW_VAS[1543] + 0x10), "Histogram"),
        (ROW_VAS[1542] + 0x08, ROW_VAS[1542] + 0x10, appfw.u32(ROW_VAS[1542] + 0x08), appfw.u32(ROW_VAS[1542] + 0x10), "False Color"),
        (ROW_VAS[1537] + 0x08, ROW_VAS[1537] + 0x10, appfw.u32(ROW_VAS[1537] + 0x08), appfw.u32(ROW_VAS[1537] + 0x10), "IRE Spectrum"),
        (ROW_VAS[1523] + 0x08, ROW_VAS[1523] + 0x10, appfw.u32(ROW_VAS[1523] + 0x08), appfw.u32(ROW_VAS[1523] + 0x10), "RGB Parade"),
        (ROW_VAS[1524] + 0x08, ROW_VAS[1524] + 0x10, appfw.u32(ROW_VAS[1524] + 0x08), appfw.u32(ROW_VAS[1524] + 0x10), "Traffic Light"),
        (ROW_VAS[1530] + 0x08, ROW_VAS[1530] + 0x10, appfw.u32(ROW_VAS[1530] + 0x08), appfw.u32(ROW_VAS[1530] + 0x10), "WF + Traffic"),
        (ROW_VAS[4734] + 0x08, ROW_VAS[4734] + 0x10, appfw.u32(ROW_VAS[4734] + 0x08), appfw.u32(ROW_VAS[4734] + 0x10), "EL Zone S-Log3"),
        (ROW_VAS[4735] + 0x08, ROW_VAS[4735] + 0x10, appfw.u32(ROW_VAS[4735] + 0x08), appfw.u32(ROW_VAS[4735] + 0x10), "Astro Night Red"),
        (ROW_VAS[4736] + 0x08, ROW_VAS[4736] + 0x10, appfw.u32(ROW_VAS[4736] + 0x08), appfw.u32(ROW_VAS[4736] + 0x10), "ETTR Live"),
        (ROW_VAS[4737] + 0x08, ROW_VAS[4737] + 0x10, appfw.u32(ROW_VAS[4737] + 0x08), appfw.u32(ROW_VAS[4737] + 0x10), "Auto-ETTR Snap"),
    ]
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 16 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2

    lines = [
        f"/* Auto-generated by build_scope_osd_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define SCOPE_MAGIC          0x{MAGIC:08x}u",
        f"#define APPFW_DLSYM          0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE    0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF    0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR     0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID   0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID   0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_REC_STATUS_FN    0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF   0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_DISPLAY_OUTPUT   0x{APPFW_DISPLAY_OUTPUT:x}UL",
        f"#define APPFW_DISP_OUT_OFF     0x{APPFW_DISP_OUT_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_LOG_SHOOT_FN     0x{APPFW_LOG_SHOOT_FN:x}UL",
        f"#define APPFW_LOG_SHOOT_OFF    0x{APPFW_LOG_SHOOT_OFF:x}UL",
        f"#define APPFW_EMBED_LUT_FN     0x{APPFW_EMBED_LUT_FN:x}UL",
        f"#define APPFW_EMBED_LUT_OFF    0x{APPFW_EMBED_LUT_OFF:x}UL",
        f"#define APPFW_DISP_LUT_FN      0x{APPFW_DISP_LUT_FN:x}UL",
        f"#define APPFW_DISP_LUT_OFF     0x{APPFW_DISP_LUT_OFF:x}UL",
        f"#define APPFW_GEN_MODE_FN      0x{APPFW_GEN_MODE_FN:x}UL",
        f"#define APPFW_GEN_MODE_OFF     0x{APPFW_GEN_MODE_OFF:x}UL",
        f"#define APPFW_HWHIST_FN        0x{APPFW_HWHIST_FN:x}UL",
        f"#define APPFW_HWHIST_OFF       0x{APPFW_HWHIST_OFF:x}UL",
        f"#define APPFW_PP_FN            0x{APPFW_PP_FN:x}UL",
        f"#define APPFW_PP_OFF           0x{APPFW_PP_OFF:x}UL",
        f"#define APPFW_EXP_MODE_FN      0x{APPFW_EXP_MODE_FN:x}UL",
        f"#define APPFW_EXP_MODE_OFF     0x{APPFW_EXP_MODE_OFF:x}UL",
        f"#define APPFW_EXP_COMP_FN      0x{APPFW_EXP_COMP_FN:x}UL",
        f"#define APPFW_EXP_COMP_OFF     0x{APPFW_EXP_COMP_OFF:x}UL",
        f"#define APPFW_ISO_FN           0x{APPFW_ISO_FN:x}UL",
        f"#define APPFW_ISO_OFF          0x{APPFW_ISO_OFF:x}UL",
        f"#define APPFW_PID_4048         0x{APPFW_PID_4048:x}UL",
        f"#define APPFW_PID_401C         0x{APPFW_PID_401C:x}UL",
        f"#define APPFW_PID_4029         0x{APPFW_PID_4029:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_FBRM_PTR        0x{LIBOBJ_FBRM_PTR:x}UL",
        f"#define LIBOBJ_OPS_PTR         0x{LIBOBJ_OPS_PTR:x}UL",
        f"#define LIBOBJ_GPERM_FINISH    0x{LIBOBJ_GPERM:x}UL",
        f"#define LIBOBJ_IS_DIRTY        0x{LIBOBJ_IS_DIRTY:x}UL",
        f"#define LIBOBJ_PRESWAP         0x{LIBOBJ_PRESWAP:x}UL",
        f"#define LIBOBJ_GFXENG_INST     0x{LIBOBJ_GFXENG_INST:x}UL",
        f"#define LIBOBJ_GFXENG_PTR      0x{LIBOBJ_GFXENG_PTR:x}UL",
        f"#define LIBOBJ_DRAIN_WGT       0x{LIBOBJ_DRAIN_WGT:x}UL",
        f"#define SENCORE_DMM_ALLOC      0x{SENCORE_DMM_ALLOC:x}UL",
        f"#define SENCORE_DMM_FREE       0x{SENCORE_DMM_FREE:x}UL",
        f"#define SENCORE_DMA_XFER       0x{SENCORE_DMA_XFER:x}UL",
        f"#define SCOPE_NMODES           {len(ALIASES)}u",
        f"#define SCOPE_NLABELS          {len(labels)}u",
        f"static const u32 SCOPE_ALIASES[{len(ALIASES)}]   = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_GPERM[8]         = {{ {fmt_u32(g_gperm)} }};",
        f"static const u32 G_GFXENG_INST[4]   = {{ {fmt_u32(g_gfxeng_inst)} }};",
        f"static const u32 G_DRAIN_WGT[8]     = {{ {fmt_u32(g_drain_wgt)} }};",
        f"static const u32 G_SCRMGR[8]        = {{ {fmt_u32(g_scrmgr)} }};",
        f"static const u32 G_SCRMGR_TOP[8]    = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_DISP_OUT[5]      = {{ {fmt_u32(g_disp_out)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const u32 G_LOG_SHOOT[5]     = {{ {fmt_u32(g_log_shoot)} }};",
        f"static const u32 G_EMBED_LUT[5]     = {{ {fmt_u32(g_embed_lut)} }};",
        f"static const u32 G_DISP_LUT[5]      = {{ {fmt_u32(g_disp_lut)} }};",
        f"static const u32 G_GEN_MODE[5]      = {{ {fmt_u32(g_gen_mode)} }};",
        f"static const u32 G_HWHIST[5]        = {{ {fmt_u32(g_hwhist)} }};",
        f"static const u32 G_PP[5]            = {{ {fmt_u32(g_pp)} }};",
        f"static const u32 G_EXP_MODE[5]      = {{ {fmt_u32(g_exp_mode)} }};",
        f"static const u32 G_EXP_COMP[5]      = {{ {fmt_u32(g_exp_comp)} }};",
        f"static const u32 G_ISO[5]           = {{ {fmt_u32(g_iso)} }};",
        f"static const u32 G_PID_4048[8]      = {{ {fmt_u32(g_pid_4048)} }};",
        f"static const u32 G_PID_401C[8]      = {{ {fmt_u32(g_pid_401c)} }};",
        f"static const u32 G_PID_4029[8]      = {{ {fmt_u32(g_pid_4029)} }};",
        f"static const u32 G_DMM_ALLOC[8]     = {{ {fmt_u32(g_dmm_alloc)} }};",
        f"static const u32 G_DMM_FREE[8]      = {{ {fmt_u32(g_dmm_free)} }};",
        f"static const u32 G_DMA_XFER[8]      = {{ {fmt_u32(g_dma_xfer)} }};",
        "static const struct scope_label_slot SCOPE_LABELS[SCOPE_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels, g_is_dirty, g_preswap, g_gperm, g_gfxeng_inst, g_drain_wgt


def build_menu_sites(labels):
    # 1. Verify group_array & option_index
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in ALIASES:
            grp[a] = g
    assert grp == {
        3166: LEAF_GRP, 3167: LEAF_GRP,
        1544: DONOR_GRP, 1543: DONOR_GRP, 1542: DONOR_GRP, 1537: DONOR_GRP,
        1523: DONOR_GRP, 1524: DONOR_GRP, 1530: DONOR_GRP,
        4734: DONOR2_GRP, 4735: DONOR2_GRP, 4736: DONOR2_GRP, 4737: DONOR2_GRP,
    }, grp

    # 1b. Wave 29 Build-Time Anti-Leak Proof: walk ALL 1,425 leaves (0x51C1858) & ALL 112 containers (0x51DF1C8)
    #     and assert EVERY owner leaf of EVERY row in ROW_VAS has leaf_en9 == 0 AND every parent container has en9 == 0!
    leaf_cont_en9 = {}
    for ci in range(112):
        cent = 0x51DF1C8 + ci * 16
        cva = appfw.relative.get(cent + 8, 0)
        if not cva:
            continue
        c_en9 = appfw.u16(cva + 0x4C)
        nk = appfw.u32(cva + 0x60)
        for ck in range(nk):
            lptr = appfw.relative.get(cva + 0x70 + ck * 16 + 8, 0)
            if lptr:
                leaf_cont_en9.setdefault(lptr, []).append((appfw.u32(cent), c_en9))
    row_owners = {}
    for li in range(1425):
        lent = 0x51C1858 + li * 16
        ldidx = appfw.u32(lent)
        lva = appfw.relative.get(lent + 8, 0)
        if not lva:
            continue
        len9 = appfw.u16(lva + 0x3E)
        lnrows = appfw.u32(lva + 0x54)
        lrptr = appfw.relative.get(lva + 0x58, 0)
        if lnrows and lrptr:
            for ri in range(lnrows):
                row_owners.setdefault(lrptr + ri * ROW_BYTES, []).append((ldidx, lva, len9))
    for a in ALIASES:
        rva = ROW_VAS[a]
        owners = row_owners.get(rva, [])
        assert owners, f"Row alias {a} ({hex(rva)}) has no leaf owner in 0x51C1858!"
        for ldidx, lva, len9 in owners:
            assert len9 == 0, f"LIVE-LEAF ROW LEAK: alias {a} ({hex(rva)}) owned by LIVE leaf didx={hex(ldidx)} ({hex(lva)}, en9={len9})!"
            for cid, c_en9 in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0, f"LIVE-CONTAINER LEAK: alias {a} owner {hex(lva)} in live container {hex(cid)} (en9={c_en9})!"
        assert not (0x59D72E0 <= rva < 0x59D75C0), f"Forbidden File Format row VA {hex(rva)}!"
    print("  Wave 29 Anti-Leak Build Proof PASSED: all 13 rows are 100% dead-owner (leaf_en9==0, cont_en9==0) across all 1,425 leaves!")

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a]

    # 2. Verify leaf 0x5a196d0 in PT_GNU_RELRO
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 2 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.u16(LEAF_VA + 0x3E) == 0  # col-9 hidden in stock!
    assert struct.unpack("<Q", appfw.at(LEAF_VA + 0xA0, 8))[0] == 0 and (LEAF_VA + 0xA0) not in appfw.relocated

    # 3. Verify dead donor event leaf 0x5a654a8 (col-9 == 0) & event_array entries
    assert appfw.u16(EV_DONOR_LEAF + 0x3E) == 0
    assert appfw.u32(EV_DONOR_LEAF + 0x18) == EV_ON and appfw.u32(EV_DONOR_LEAF + 0x1C) == EV_OFF
    assert struct.unpack_from("<IIII", appfw.buf, EV_ARR_VA) == (EV_ON, EV_DONOR_MID, EV_OFF, EV_DONOR_MID)

    # 4. Verify Custom Key group 0x3e5f4c4 (T1 Exposure/Color / G6 Zebra Display) & zeroed slot[2] 0x3e5f6f0
    assert struct.unpack_from("<I", appfw.buf, CK_TABLE_VA)[0] == 6
    assert struct.unpack_from("<III", appfw.buf, CK_GRP_VA) == (21, 0x0200608B, 2)
    assert struct.unpack_from("<I", appfw.buf, CK_LIKE_VA)[0] == 0x531
    assert appfw.buf[CK_LIKE_VA + 4 + 9 * 14 : CK_LIKE_VA + 4 + 10 * 14] == CK_KEY_MASK
    assert appfw.buf[CK_SLOT2_VA : CK_SLOT2_VA + 0x110] == b"\x00" * 0x110

    # 5. Verify all 13 rows in PT_GNU_RELRO
    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    for a in ALIASES:
        r = rows[a]
        assert appfw.in_relro(ROW_VAS[a], ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert r[0x1C] == 1 and r[0x1D] == 1, f"row {a} must have st/mv=(1,1), got ({r[0x1C]},{r[0x1D]})"
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        assert struct.unpack_from("<II", r, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF)  # already clean text-only!

    # Row site patches (applied to appFw RELRO AND mirrored in the 13 contiguous rows inside pb_block!)
    row_plan = [
        (3166, 0x32, struct.pack("<H", 1)),
        (3167, 0x32, struct.pack("<H", 1)),
        (1544, 0x32, struct.pack("<H", 1)),
        (1544, 0x60, struct.pack("<II", 2, LEAF_SID)),
        (1543, 0x32, struct.pack("<H", 1)),
        (1543, 0x60, struct.pack("<II", 3, LEAF_SID)),
        (1542, 0x32, struct.pack("<H", 1)),
        (1542, 0x60, struct.pack("<II", 4, LEAF_SID)),
        (1537, 0x32, struct.pack("<H", 1)),
        (1537, 0x60, struct.pack("<II", 5, LEAF_SID)),
        (1523, 0x32, struct.pack("<H", 1)),
        (1523, 0x60, struct.pack("<II", 6, LEAF_SID)),
        (1524, 0x32, struct.pack("<H", 1)),
        (1524, 0x60, struct.pack("<II", 7, LEAF_SID)),
        (1530, 0x32, struct.pack("<H", 1)),
        (1530, 0x60, struct.pack("<II", 8, LEAF_SID)),
        (4734, 0x32, struct.pack("<H", 1)),
        (4734, 0x60, struct.pack("<II", 9, LEAF_SID)),
        (4735, 0x32, struct.pack("<H", 1)),
        (4735, 0x60, struct.pack("<II", 10, LEAF_SID)),
        (4736, 0x32, struct.pack("<H", 1)),
        (4736, 0x60, struct.pack("<II", 11, LEAF_SID)),
        (4737, 0x32, struct.pack("<H", 1)),
        (4737, 0x60, struct.pack("<II", 12, LEAF_SID)),
    ]
    row_sites = []
    for a, off, new_b in row_plan:
        va = ROW_VAS[a] + off
        old_b = bytes(rows[a][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b)))), f"Reloc overlap @ 0x{va:x}"
        rows[a][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # Label slots (kind=2): leaf title/help + 5 rows text/help (12 slots)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf sites (count +0x54 WRITTEN LAST; restored FIRST on Level 38!)
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", EV_ON, EV_OFF), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4),     LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),              LEAF_VA + 0x3E - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", len(ALIASES)),   LEAF_VA + 0x54 - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # Data guards (disjoint from all sites, labels, and relocations!)
    guards_d = [
        (ROW_VAS[3166],   0, appfw.at(ROW_VAS[3166], 8),  b"", ROW_VAS[3166]   - RW_DELTA),
        (ROW_VAS[3167],   0, appfw.at(ROW_VAS[3167], 8),  b"", ROW_VAS[3167]   - RW_DELTA),
        (ROW_VAS[1544],   0, appfw.at(ROW_VAS[1544], 8),  b"", ROW_VAS[1544]   - RW_DELTA),
        (ROW_VAS[1543],   0, appfw.at(ROW_VAS[1543], 8),  b"", ROW_VAS[1543]   - RW_DELTA),
        (ROW_VAS[1542],   0, appfw.at(ROW_VAS[1542], 8),  b"", ROW_VAS[1542]   - RW_DELTA),
        (ROW_VAS[1537],   0, appfw.at(ROW_VAS[1537], 8),  b"", ROW_VAS[1537]   - RW_DELTA),
        (ROW_VAS[1523],   0, appfw.at(ROW_VAS[1523], 8),  b"", ROW_VAS[1523]   - RW_DELTA),
        (ROW_VAS[1524],   0, appfw.at(ROW_VAS[1524], 8),  b"", ROW_VAS[1524]   - RW_DELTA),
        (ROW_VAS[1530],   0, appfw.at(ROW_VAS[1530], 8),  b"", ROW_VAS[1530]   - RW_DELTA),
        (ROW_VAS[4734],   0, appfw.at(ROW_VAS[4734], 8),  b"", ROW_VAS[4734]   - RW_DELTA),
        (ROW_VAS[4735],   0, appfw.at(ROW_VAS[4735], 8),  b"", ROW_VAS[4735]   - RW_DELTA),
        (ROW_VAS[4736],   0, appfw.at(ROW_VAS[4736], 8),  b"", ROW_VAS[4736]   - RW_DELTA),
        (ROW_VAS[4737],   0, appfw.at(ROW_VAS[4737], 8),  b"", ROW_VAS[4737]   - RW_DELTA),
        (LEAF_VA + 0x10,  0, appfw.at(LEAF_VA + 0x10, 8), b"", LEAF_VA + 0x10  - RW_DELTA),
        (LEAF_VA + 0x60,  0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    guards_d.sort(key=lambda x: x[0])

    # Order: guards -> row sites -> label slots -> leaf sites (count +0x54 LAST!)
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # seg0 (.rodata): ELF guard + Custom Key group Zebra Display slot[2] (count 0x3e5f4cc LAST!)
    pb_s0 = [
        (0x000000,    0, appfw.buf[:16],                               b""),
        (CK_TABLE_VA, 0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],     b""),
        (CK_GRP_VA,   0, appfw.buf[CK_GRP_VA : CK_GRP_VA + 8],         b""),  # mgrp + title (disjoint from count!)
        (CK_SLOT2_VA, 1, b"\x00\x00\x00\x00",                          struct.pack("<I", LEAF_DIDX)),
        (CK_COL9_VA,  1, b"\x00" * 14,                                 CK_KEY_MASK),
        (CK_CNT_VA,   1, struct.pack("<I", 2),                         struct.pack("<I", 3)),
    ]
    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob, f"pb_s0 stock mismatch @ 0x{a:x}"
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_s0 reloc overlap @ 0x{a:x}"
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 22 R_AARCH64_RELATIVE pointers in appFw.so PT_GNU_RELRO
    ptr_specs = [
        (LEAF_VA + 0x58,       "rows"),
        (LEAF_VA + 0x70,       "cond"),
        (LEAF_VA + 0x78,       "get"),
        (LEAF_VA + 0x80,       "set"),
        (LEAF_VA + 0x88,       "commit"),
        (LEAF_VA + 0xA8,       "avail"),
        (ROW_VAS[1544] + 0x58, "cond"),
        (ROW_VAS[1543] + 0x58, "cond"),
        (ROW_VAS[1542] + 0x58, "cond"),
        (ROW_VAS[1537] + 0x58, "cond"),
        (ROW_VAS[1523] + 0x58, "cond"),
        (ROW_VAS[1524] + 0x58, "cond"),
        (ROW_VAS[1530] + 0x58, "cond"),
        (ROW_VAS[4734] + 0x58, "cond"),
        (ROW_VAS[4735] + 0x58, "cond"),
        (ROW_VAS[4736] + 0x58, "cond"),
        (ROW_VAS[4737] + 0x58, "cond"),
        (ROW_VAS[3166] + 0x98, "avail"),
        (ROW_VAS[3167] + 0x98, "avail"),
        (ROW_VAS[1544] + 0x98, "avail"),
        (ROW_VAS[1543] + 0x98, "avail"),
        (ROW_VAS[1542] + 0x98, "avail"),
        (ROW_VAS[1537] + 0x98, "avail"),
        (ROW_VAS[1523] + 0x98, "avail"),
        (ROW_VAS[1524] + 0x98, "avail"),
        (ROW_VAS[1530] + 0x98, "avail"),
        (ROW_VAS[4734] + 0x98, "avail"),
        (ROW_VAS[4735] + 0x98, "avail"),
        (ROW_VAS[4736] + 0x98, "avail"),
        (ROW_VAS[4737] + 0x98, "avail"),
    ]
    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    # Strict non-overlap & zero-reloc check across ALL pb_ds + ptrs
    spans = [(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs]
    spans.sort()
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, _, ob, _, _ in pb_ds:
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_ds reloc overlap @ 0x{a:x}"

    # 13 RB-tree rebindings (7 Angle + 4 dead grp=1424 donor aliases -> grp 1045; 2 donor events -> grp 1045)
    pb_trees = [
        (0x7602F70, 1544,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 1543,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 1542,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 1537,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 1523,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 1524,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 1530,   DONOR_GRP,    LEAF_GRP),
        (0x7602F70, 4734,   DONOR2_GRP,   LEAF_GRP),
        (0x7602F70, 4735,   DONOR2_GRP,   LEAF_GRP),
        (0x7602F70, 4736,   DONOR2_GRP,   LEAF_GRP),
        (0x7602F70, 4737,   DONOR2_GRP,   LEAF_GRP),
        (0x7603030, EV_ON,  EV_DONOR_MID, LEAF_GRP),
        (0x7603030, EV_OFF, EV_DONOR_MID, LEAF_GRP),
    ]
    block_rows = [bytes(rows[a]) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows


def compile_pic_block(pool_h: Path, block_rows):
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "waveform_fc_core.h").write_bytes((_find_src("waveform_fc_core.h")).read_bytes())
        (td / "waveform_fc_core.c").write_bytes((_find_src("waveform_fc_core.c")).read_bytes())
        (td / "waveform_fc_core_v4.h").write_bytes((_find_src("waveform_fc_core_v4.h")).read_bytes())
        (td / "waveform_fc_core_v4.c").write_bytes((_find_src("waveform_fc_core_v4.c")).read_bytes())
        (td / "mlut_scope_peer_v3.h").write_bytes((_find_src("mlut_scope_peer_v3.h")).read_bytes())
        (td / "ettr_core.h").write_bytes((_find_src("ettr_core.h")).read_bytes())
        (td / "ux_toast_bus.h").write_bytes((_find_src("ux_toast_bus.h")).read_bytes())
        (td / "wave24_frontier_peer.h").write_bytes((_find_src("wave24_frontier_peer.h")).read_bytes())
        (td / "scope_dmm_yield.h").write_bytes((_find_src("scope_dmm_yield.h")).read_bytes())
        (td / "scope_osd_block.c").write_bytes((_find_src("scope_osd_block.c")).read_bytes())
        (td / "scope_osd_pool.h").write_bytes(pool_h.read_bytes())
        (td / "link.ld").write_text(
            "ENTRY(scope_get)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) . = ALIGN(16); __rodata_start = .; *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii"
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics", "-Oz", "-mcmodel=tiny",
            "-fno-tree-vectorize", "-fno-unroll-loops",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
            "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-ffunction-sections", "-fdata-sections",
            "-Wall", "-Wextra", "-Werror",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "scope_osd_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
             "-Wl,-u,scope_avail", "-Wl,-u,scope_get", "-Wl,-u,scope_set", "-Wl,-u,scope_commit",
             "-Wl,-u,scope_cond", "-Wl,-u,scope_hook_is_dirty", "-Wl,-u,scope_hook_preswap",
             "-Wl,-u,scope_worker_main",
             str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        # Strictly verify ELF64 has ZERO .data/.bss/.got/.rela and extract all 7 entry offsets + __rodata_start!
        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want_syms = {
            "scope_avail", "scope_get", "scope_set", "scope_commit",
            "scope_cond", "scope_hook_is_dirty", "scope_hook_preswap",
            "scope_worker_main", "worker_cp_read_ro", "worker_vph_read_chunk_ro",
            "__rodata_start",
        }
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

        for req in ("scope_avail", "scope_get", "scope_set", "scope_commit",
                    "scope_cond", "scope_hook_is_dirty", "scope_hook_preswap",
                    "scope_worker_main", "__rodata_start"):
            assert req in syms, f"Missing symbol {req}: {syms}"
        assert syms["scope_avail"] == 0x50, (
            f"Wave 19 Defect 1 regression: scope_avail MUST be pinned at offset 0x50 (page 0 after 80B scope_hdr), "
            f"got 0x{syms['scope_avail']:x}"
        )

        code = raw_bin.read_bytes()
        rodata_start = syms["__rodata_start"]
        assert 80 < rodata_start <= len(code), f"Bad __rodata_start={rodata_start}"

        # Capstone PIC audit:
        #   1. ZERO adrp instructions across the entire executable code range [80..__rodata_start)!
        #   2. worker_cp_read_ro & worker_vph_read_chunk_ro pass w0 = 0 (NEVER 1) to indirect xfer blr!
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
        lse_prefixes = (
            "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
            "ldsmax", "ldsmin", "ldumax", "ldumin", "stadd", "stclr", "steor", "stset",
        )
        fp_mnems = (
            "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
            "fcmp", "fcmpe", "fccmp", "fccmpe", "fcsel", "fcvt", "fcvtzs", "fcvtzu",
            "scvtf", "ucvtf", "fabs", "fneg", "fsqrt", "frint", "fmin", "fmax",
        )
        adrp_hits = []
        lse_hits = []
        fp_hits = []
        for i in md.disasm(code[80:rodata_start], 80):
            if i.mnemonic == "adrp":
                adrp_hits.append((hex(i.address), f"{i.mnemonic} {i.op_str}"))
            if i.mnemonic.startswith(lse_prefixes):
                lse_hits.append((hex(i.address), f"{i.mnemonic} {i.op_str}"))
            if i.mnemonic.startswith(fp_mnems):
                fp_hits.append((hex(i.address), f"{i.mnemonic} {i.op_str}"))
        assert len(adrp_hits) == 0, f"PIC block MUST have 0 ADRP instructions, found {len(adrp_hits)}: {adrp_hits[:8]}"
        assert len(lse_hits) == 0, f"PIC block MUST have 0 ARMv8.1 LSE instructions (Cortex-A53!), found {len(lse_hits)}: {lse_hits[:8]}"
        assert len(fp_hits) == 0, f"PIC block MUST have 0 scalar FP instructions, found {len(fp_hits)}: {fp_hits[:8]}"

        for fn_name in ("worker_cp_read_ro", "worker_vph_read_chunk_ro"):
            assert fn_name in syms and sym_sizes.get(fn_name, 0) > 0, f"Missing noinline DMA helper {fn_name} in ELF symtab!"
            a0 = syms[fn_name]
            insns = list(md.disasm(code[a0 : a0 + sym_sizes[fn_name]], a0))
            blrs = [i for i in insns if i.mnemonic == "blr"]
            assert len(blrs) == 1, f"{fn_name}: expected 1 indirect xfer blr, got {len(blrs)}"
            idx = insns.index(blrs[0])
            win = insns[max(0, idx - 8) : idx]
            w0_sets = [f"{i.mnemonic} {i.op_str}" for i in win if "w0," in i.op_str or "x0," in i.op_str]
            assert any("wzr" in s or "#0" in s for s in w0_sets) and not any("#1" in s for s in w0_sets), (
                f"{fn_name}: xfer direction MUST be 0 (read-only), saw {w0_sets}"
            )
        print(f"  Capstone PIC & ISA audit PASSED: 0 ADRP & 0 ARMv8.1 LSE in [0x50..0x{rodata_start:x}), 0 .data/.bss/.got/.rela, worker DMA direction=0 (100% READ-ONLY)!")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r

        assert struct.unpack_from("<II", img, 0) == (MAGIC, 2)
        assert struct.unpack_from("<4Q", img, 8) == (0, 0, 0, 0)
        struct.pack_into(
            "<10I", img, 40,
            syms["scope_avail"], syms["scope_get"], syms["scope_set"], syms["scope_commit"],
            syms["scope_cond"], syms["scope_hook_is_dirty"], syms["scope_hook_preswap"],
            rows_off, len(block_rows), syms["scope_worker_main"],
        )
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name} exceeded 65,520 B limit: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183  # EM_AARCH64
    for bad_w in (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x036830A8, 0x0250BB00):
        assert struct.pack("<I", bad_w) not in raw, f"FORBIDDEN NVRAM addr 0x{bad_w:08x} in {so_path.name}!"
    assert (b"Backup_" + b"write") not in raw and (b"LICENSE_" + b"TYPE_") not in raw, f"FORBIDDEN NVRAM/LICENSE token in {so_path.name}!"

    # Parse dynamic segment & section headers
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
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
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

    # Verify DT_SONAME == "libJit.so" and 0 DT_NEEDED
    soname_idx = None
    needed = []
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 1:  # DT_NEEDED
            needed.append(val)
        elif tag == 14:  # DT_SONAME
            soname_idx = val
    assert len(needed) == 0, f"{so_path.name}: forbidden DT_NEEDED entries: {needed}"
    assert soname_idx is not None and dynstr_off > 0
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"

    # Verify 0 undefined dynamic symbols
    undefs = []
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if nm:
                    undefs.append(nm)
    assert len(undefs) == 0, f"{so_path.name}: unexpected undef dynsyms {undefs}"

    # Audit .text for 0 ARMv8.1 LSE & 0 disallowed FP/SIMD instructions across all levels, plus 0 pwrite64 (68) in Level 36!
    if text_sec:
        va0, off0, sz = text_sec
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
        insns = list(md.disasm(raw[off0 : off0 + sz], va0))
        lse_prefixes = (
            "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
            "ldsmax", "ldsmin", "ldumax", "ldumin", "stadd", "stclr", "steor", "stset",
        )
        so_lse = [(hex(i.address), i.mnemonic) for i in insns if i.mnemonic.startswith(lse_prefixes)]
        assert len(so_lse) == 0, f"{so_path.name}: forbidden ARMv8.1 LSE instructions: {so_lse}"
        fp_re = re.compile(r"\b[vqdshb]([0-9]|[12][0-9]|3[01])\b")
        so_fp = [(hex(i.address), f"{i.mnemonic} {i.op_str}") for i in insns if fp_re.search(i.op_str)]
        assert len(so_fp) == 0, f"{so_path.name}: forbidden FP/SIMD instructions in loader .text: {so_fp[:8]}"
        if level == 36:
            pwrite_hits = []
            for idx, ins in enumerate(insns):
                if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                    for j in range(idx + 1, min(len(insns), idx + 12)):
                        if insns[j].mnemonic in ("svc", "bl"):
                            pwrite_hits.append((hex(ins.address), ins.op_str, insns[j].mnemonic, insns[j].op_str))
                            break
            assert len(pwrite_hits) == 0, f"Level 36 MUST be 100% read-only (found NR_pwrite64=0x44): {pwrite_hits}"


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

    scanned = 0
    collisions = []
    peer_files = []
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP):
        if pdir.is_dir():
            peer_files.extend(sorted(pdir.glob("expected_*.h")))
    w19_root = MOD_ROOT / "wave19_fixes"
    if w19_root.is_dir():
        peer_files.extend(sorted(w19_root.rglob("expected_*.h")))
    seen_hp = set()
    for hp in peer_files:
        if hp.name == f"expected_pb_{DESIGN}.h":
            continue
        rp = str(hp.resolve())
        if rp in seen_hp:
            continue
        seen_hp.add(rp)
        pdir = hp.parent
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
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*\}", pm.group(1)):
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

    assert len(collisions) == 0, f"COLLISIONS DETECTED: {collisions}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 write/guard/ptr/tree collisions across {scanned} peer appFw.so headers!")


def _pack_sites_bytes(sites):
    """Pack pb_s0 / pb_ds sites into compact byte stream (<u32 va, u8 ((kind<<5)|len), stock, [changed])."""
    blob = bytearray()
    for entry in sites:
        va, k, ob, nb = entry[0], entry[1], entry[2], entry[3]
        assert 1 <= len(ob) <= 16 and 0 <= k <= 2
        blob += struct.pack("<IB", va, (k << 5) | len(ob))
        blob += ob
        if k == 1:
            assert len(nb) == len(ob)
            blob += nb
    return bytes(blob)


def emit_packed_header(
    dst_path: Path, pb_s0, pb_ds, pb_ptr, pb_trees, block: bytes, blk_sha: str,
    syms: dict, g_is_dirty, g_preswap, g_gperm, g_gfxeng_inst, g_drain_wgt,
):
    for va, _, _, _, foff in pb_ds:
        assert foff == va - RW_DELTA, f"pb_ds foff mismatch @ 0x{va:x}: 0x{foff:x}"
    for va, foff, _, new_off in pb_ptr:
        assert foff == va - RW_DELTA, f"pb_ptr foff mismatch @ 0x{va:x}: 0x{foff:x}"
        assert new_off <= 0xFFFF, f"pb_ptr new_off > 65535: 0x{new_off:x}"
    for _, _, old_v, new_v in pb_trees:
        assert 0 <= old_v <= 0xFFFF and 0 <= new_v <= 0xFFFF

    s0_pk = _pack_sites_bytes(pb_s0)
    ds_pk = _pack_sites_bytes(pb_ds)
    out = [
        f"/* Generated by build_scope_osd_v1.py (packed L37 tables): {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_RW_DELTA 0x{RW_DELTA:x}ULL",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 96",
        f"#define PB_OFF_IS_DIRTY 0x{syms['scope_hook_is_dirty']:x}u",
        f"#define PB_OFF_PRESWAP  0x{syms['scope_hook_preswap']:x}u",
        f"static const u32 PB_G_IS_DIRTY[6]    = {{ {fmt_u32(g_is_dirty)} }};",
        f"static const u32 PB_G_PRESWAP[6]     = {{ {fmt_u32(g_preswap)} }};",
        f"static const u32 PB_G_GPERM[8]       = {{ {fmt_u32(g_gperm)} }};",
        f"static const u32 PB_G_GFXENG_INST[4] = {{ {fmt_u32(g_gfxeng_inst)} }};",
        f"static const u32 PB_G_DRAIN_WGT[8]   = {{ {fmt_u32(g_drain_wgt)} }};",
        f"static const u8 pb_s0_pk[{len(s0_pk)}] = {{",
    ]
    for k in range(0, len(s0_pk), 16):
        out.append("    " + ", ".join(f"0x{x:02x}" for x in s0_pk[k : k + 16]) + ",")
    out.append("};")
    out.append(f"static const u8 pb_ds_pk[{len(ds_pk)}] = {{")
    for k in range(0, len(ds_pk), 16):
        out.append("    " + ", ".join(f"0x{x:02x}" for x in ds_pk[k : k + 16]) + ",")
    out.append("};")
    out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, _, old_t, new_off in pb_ptr:
        out.append(f"    {{ 0x{va:x}u, 0x{old_t:x}u, 0x{new_off:x}u }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(pb_trees)}] = {{")
    for c, key, old_v, new_v in pb_trees:
        out.append(f"    {{ 0x{c:x}u, {key}, {old_v}u, {new_v}u }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for k in range(0, len(block), 16):
        out.append("    " + ", ".join(f"0x{x:02x}" for x in block[k : k + 16]) + ",")
    out.append("};")
    dst_path.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")


def deploy_to_sibling_kits(pins: dict):
    kits = [
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "a7cii-open-gate-kit-v1",
    ]
    h_src = OUT_PP / f"expected_pb_{DESIGN}.h"
    j_src = OUT_DESIGNS / f"{DESIGN}.json"
    h_sha = hashlib.sha256(h_src.read_bytes()).hexdigest()
    j_sha = hashlib.sha256(j_src.read_bytes()).hexdigest()

    for kit in kits:
        assert kit.is_dir(), f"Missing sibling kit dir: {kit}"
        c2_dst = kit / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
        pp_dst = kit / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
        d1_dst = kit / "windows" / "tools" / "modding" / "designs"
        d2_dst = kit / "modding" / "designs"
        for d in (c2_dst, pp_dst, d1_dst, d2_dst):
            d.mkdir(parents=True, exist_ok=True)
        for lv, (exp_sha, _) in sorted(pins.items()):
            src = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
            dst = c2_dst / src.name
            shutil.copy2(src, dst)
            assert hashlib.sha256(dst.read_bytes()).hexdigest() == exp_sha
        shutil.copy2(h_src, pp_dst / h_src.name)
        assert hashlib.sha256((pp_dst / h_src.name).read_bytes()).hexdigest() == h_sha
        for dd in (d1_dst, d2_dst):
            shutil.copy2(j_src, dd / j_src.name)
            assert hashlib.sha256((dd / j_src.name).read_bytes()).hexdigest() == j_sha
        print(f"  DEPLOYED & SHA256-VERIFIED -> {kit.name}")


def main():
    ap = argparse.ArgumentParser(description=f"Build, test, audit, and dual-deploy {DESIGN}")
    ap.add_argument("--deploy", dest="deploy", action="store_true", default=True,
                    help="Deploy rebuilt artifacts identically to both sibling kits (default: True)")
    ap.add_argument("--no-deploy", dest="deploy", action="store_false",
                    help="Stage only; do not copy to sibling kits")
    args = ap.parse_args()
    OUT_PP.mkdir(parents=True, exist_ok=True)
    OUT_C2.mkdir(parents=True, exist_ok=True)
    OUT_DESIGNS.mkdir(parents=True, exist_ok=True)

    pool_h = STAGE_DIR / "scope_osd_pool.h"
    labels, g_is_dirty, g_preswap, g_gperm, g_gfxeng_inst, g_drain_wgt = build_pool_header(pool_h)

    # Refresh standalone waveform_fc_core_arm64.o artifact in staging (-mcpu=cortex_a53, 0 .data/.bss)
    run([
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics", "-Oz", "-fno-tree-vectorize",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fPIC", "-mgeneral-regs-only",
        "-Wall", "-Wextra", "-Werror",
        "-c", str(_paths.find_file("waveform_fc_core.c")),
        "-o", str(STAGE_DIR / "waveform_fc_core_arm64.o"),
    ])

    # 1. Host unit tests (-O2 -Wall -Wextra -Werror): BOTH test_waveform_fc_core AND test_scope_osd_v1!
    with tempfile.TemporaryDirectory() as td:
        exe_core = _paths.host_exe(Path(td) / "test_waveform_fc_core.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(STAGE_DIR), "-I", str(LOCAL_SRC), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), str(_find_src("waveform_fc_core.c")), str(_find_src("test_waveform_fc_core.c")),
             "-o", str(exe_core)])
        print(run([str(exe_core)], cwd=td).strip())

        exe = _paths.host_exe(Path(td) / "test_scope_osd_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
             "-I", str(STAGE_DIR), "-I", str(LOCAL_SRC), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR), str(_find_src("test_scope_osd_v1.c")), "-o", str(exe)])
        print(run([str(exe)]).strip())

        # 1b. WSL2 QEMU AArch64 static unit test (real Cortex-A53 ARMv8.0 LL/SC execution!)
        if not _paths.skip_qemu():
            qb_dir = str(MOD_ROOT / "qemu-bench")
            if qb_dir not in sys.path:
                sys.path.insert(0, qb_dir)
            import layer1_qemu_harness as L1
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            aarch64_bin = Path(td) / "test_scope_osd_v1_aarch64"
            run([
                str(PY), "-B", "-m", "ziglang", "cc",
                "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                "-static", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
                "-I", str(STAGE_DIR), "-I", str(LOCAL_SRC), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR),
                str(_find_src("test_scope_osd_v1.c")), "-o", str(aarch64_bin),
            ])
            q_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(aarch64_bin)])
            print("  WSL2 QEMU AArch64:", q_out.strip())

            # 1c. WSL2 GCC host build (-O2 -Wall -Wextra -Werror) for independent compiler verification!
            gcc_core = Path(td) / "test_waveform_fc_core_gcc"
            run([
                "wsl", "-d", "Ubuntu", "--", "gcc", "-O2", "-Wall", "-Wextra", "-Werror",
                "-I", L1.win_to_wsl_path(STAGE_DIR),
                "-I", L1.win_to_wsl_path(LOCAL_SRC),
                "-I", L1.win_to_wsl_path(_paths.SRC_DIR),
                "-I", L1.win_to_wsl_path(_paths.WORK_ROOT),
                L1.win_to_wsl_path(_find_src("waveform_fc_core.c")),
                L1.win_to_wsl_path(_find_src("test_waveform_fc_core.c")),
                "-o", L1.win_to_wsl_path(gcc_core),
            ])
            print("  WSL2 GCC (core):", run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(gcc_core)]).strip())

            gcc_bin = Path(td) / "test_scope_osd_v1_gcc"
            run([
                "wsl", "-d", "Ubuntu", "--", "gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
                "-I", L1.win_to_wsl_path(STAGE_DIR),
                "-I", L1.win_to_wsl_path(LOCAL_SRC),
                "-I", L1.win_to_wsl_path(_paths.SRC_DIR),
                "-I", L1.win_to_wsl_path(_paths.WORK_ROOT),
                "-I", L1.win_to_wsl_path(COMMON_DIR),
                L1.win_to_wsl_path(_find_src("test_scope_osd_v1.c")),
                "-o", L1.win_to_wsl_path(gcc_bin),
            ])
            print("  WSL2 GCC (block):", run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(gcc_bin)]).strip())
        else:
            print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # 2. Verify all Ver. 2.01 menu/CK sites & compile freestanding PIC AArch64 block
    pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_menu_sites(labels)
    block, code_bytes, rows_off, syms = compile_pic_block(pool_h, block_rows)
    blk_sha = hashlib.sha256(block).hexdigest()
    print(f"PIC block built: {len(block)} B total ({code_bytes} B code+tables + {len(block)-rows_off} B rows), SHA256={blk_sha[:16]}...")

    off_of = {
        "rows": rows_off, "cond": syms["scope_cond"], "get": syms["scope_get"],
        "set": syms["scope_set"], "commit": syms["scope_commit"], "avail": syms["scope_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]

    # 3. Cross-module collision audit
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    # 4. Emit expected_pb_scope_osd_c2_v1.h strictly into staging out/helper_pp/
    assert max(len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)) <= 96
    out = [
        f"/* Generated by build_scope_osd_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 96",
        f"#define PB_OFF_IS_DIRTY 0x{syms['scope_hook_is_dirty']:x}u",
        f"#define PB_OFF_PRESWAP  0x{syms['scope_hook_preswap']:x}u",
        f"static const u32 PB_G_IS_DIRTY[6]    = {{ {fmt_u32(g_is_dirty)} }};",
        f"static const u32 PB_G_PRESWAP[6]     = {{ {fmt_u32(g_preswap)} }};",
        f"static const u32 PB_G_GPERM[8]       = {{ {fmt_u32(g_gperm)} }};",
        f"static const u32 PB_G_GFXENG_INST[4] = {{ {fmt_u32(g_gfxeng_inst)} }};",
        f"static const u32 PB_G_DRAIN_WGT[8]   = {{ {fmt_u32(g_drain_wgt)} }};",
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
    out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, new_off in pb_ptr:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{new_off:x} }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(pb_trees)}] = {{")
    for c, key, old_v, new_v in pb_trees:
        out.append(f"    {{ 0x{c:x}, {key}, {old_v}, {new_v} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for k in range(0, len(block), 16):
        out.append("    " + ", ".join(f"0x{x:02x}" for x in block[k : k + 16]) + ",")
    out.append("};")
    h_txt = "\n".join(out) + "\n"
    (OUT_PP / f"expected_pb_{DESIGN}.h").write_text(h_txt, encoding="utf-8", newline="\n")
    pk_h = STAGE_DIR / f"expected_pb_{DESIGN}_pk.h"
    emit_packed_header(
        pk_h, pb_s0, pb_ds, pb_ptr, pb_trees, block, blk_sha,
        syms, g_is_dirty, g_preswap, g_gperm, g_gfxeng_inst, g_drain_wgt,
    )

    # 5. Emit design JSON strictly into staging out/designs/
    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "libraries": ["appFw.so", "libObj.so", "libsencore.so"],
        "generated_by": "tools/builders/build_scope_osd_v1.py",
        "wave29_anti_leak": {
            "donor_group": DONOR_GRP,
            "donor2_group": DONOR2_GRP,
            "donor2_leaf_va": "0x5ab4b08",
            "donor2_leaf_didx": "0x59e",
            "donor2_aliases": [4734, 4735, 4736, 4737],
            "file_format_untouched": True,
        },
        "donor_leaf": {
            "didx": hex(LEAF_DIDX),
            "va": hex(LEAF_VA),
            "group": LEAF_GRP,
            "setting_id": hex(LEAF_SID),
            "menu_path": "MENU > Setup > Display Option > Cinema Scopes (below De-Squeeze Display)",
        },
        "custom_key": {
            "group_va": hex(CK_GRP_VA),
            "group_path": "Exposure/Color > Zebra Display",
            "slot_index": 2,
            "slot_va": hex(CK_SLOT2_VA),
            "col9_va": hex(CK_COL9_VA),
            "count_va": hex(CK_CNT_VA),
            "events": [hex(EV_ON), hex(EV_OFF)],
            "donor_event_leaf": hex(EV_DONOR_LEAF),
            "key_screen": "0xd4",
        },
        "aliases": ALIASES,
        "rows": {str(a): hex(ROW_VAS[a]) for a in ALIASES},
        "choices": [
            "Off", "Waveform", "Vectorscope", "Histogram", "False Color",
            "IRE Spectrum", "RGB Parade", "Traffic Light", "WF + Traffic",
            "EL Zone S-Log3", "Astro Night Red", "ETTR Live", "Auto-ETTR Snap",
        ],
        "libobj_hooks": {
            "ops_ptr_va": hex(LIBOBJ_OPS_PTR),
            "is_dirty": {"ops_off": "0x20", "stock_va": hex(LIBOBJ_IS_DIRTY), "block_off": hex(syms["scope_hook_is_dirty"])},
            "preswap":  {"ops_off": "0xc8", "stock_va": hex(LIBOBJ_PRESWAP),  "block_off": hex(syms["scope_hook_preswap"])},
            "gperm_finish_va": hex(LIBOBJ_GPERM),
            "gfxeng_inst_va": hex(LIBOBJ_GFXENG_INST),
            "gfxeng_ptr_va": hex(LIBOBJ_GFXENG_PTR),
            "drain_wgt_va": hex(LIBOBJ_DRAIN_WGT),
        },
        "sencore_direct": {
            "_Z9dmm_allocjPj": hex(SENCORE_DMM_ALLOC),
            "_Z8dmm_freej": hex(SENCORE_DMM_FREE),
            "sen_dma_transfer": hex(SENCORE_DMA_XFER),
        },
        "rec_status_guard": {
            "getter_va": hex(APPFW_REC_STATUS_FN),
            "global_va": hex(APPFW_REC_STATUS_OFF),
            "paused_states": [1, 3, 4],
        },
        "display_output_guard": {
            "getter_va": hex(APPFW_DISPLAY_OUTPUT),
            "global_va": hex(APPFW_DISP_OUT_OFF),
            "values": {"0": "EVF (4:3)", "1": "LCD (3:2)", "2": "NONE/HDMI (16:9)"},
        },
        "og_viewport_regs": {
            "og_mode_reg_cp": "0x00115780",
            "dsq_reg_cp": "0x001157c0",
            "line_a_fallback_cp": "0x001f8f4c",
            "ire_legend_px": "352x20 (y=414..433 in 3:2/16:9, y=394..413 in 2.4:1 black bar)",
        },
        "draw_state_b_wakeup": {
            "setter_va": hex(APPFW_DRAW_STATE_B_FN),
            "got_va": hex(APPFW_DRAW_STATE_B_GOT),
            "global_va": hex(APPFW_DRAW_STATE_B_OFF),
            "cas_lower_from": [1, 2, 3],
            "cas_target": 0,
        },
        "wave23b_v4": {
            "tier_a_hw_ipsx_mlut": True,
            "tier_a_peer_off": "0x0600",
            "tier_a_log_shoot_off": hex(APPFW_LOG_SHOOT_OFF),
            "tier_a_embed_lut_off": hex(APPFW_EMBED_LUT_OFF),
            "tier_b_dmm_fast_bytes": 61440,
            "tier_b_dmm_fallback_bytes": 4096,
            "tier_b_adam_completion_dedup": True,
            "tier_b_direct_rgba4444_neon": True,
        },
        "wave54_slog3_clip_skin": {
            "submode_host_row": "EL Zone S-Log3 (alias 4734, re-click toggles ON/OFF)",
            "clip_threshold_full_y": 236,
            "clip_threshold_video_y": 221,
            "blink_period_frames": 4,
            "middle_grey_ire_band": "41% +-2% (emerald micro-ticks)",
            "skin_tone_ire_band": "52..61% (warm amber micro-ticks)",
            "top_right_badge": "SLOG3 CLIP XX% (HUD safe-zone top-right)",
            "packed_l37_site_tables": True,
        },
        "wave26_v4_1": {
            "persistent_dmm_61440": True,
            "steady_cp_ipcs_per_frame": 3,
            "ipc_reduction_vs_v3": "11.7x",
            "scope_dmm_yield_header": "common/scope_dmm_yield.h",
            "scope_dmm_yield_off": "0x17f080",
            "scope_dmm_yield_magic": "0x444d594c",
            "scope_dmm_yield_version": 1,
            "scope_dmm_yield_size": 64,
            "peer_discovery_leaf_va": hex(LEAF_VA),
            "peer_discovery_avail_off": "0x50",
            "ephemeral_4096_fallback": True,
        },
        "liveview_sids": {
            "mask_0_24": "0x019ffe3f",
            "extra_sids": [225, 226],
        },
        "hybrid_video_sources": {
            "tier1_vph": {"base": "0x02269840", "ch0_off": "0x20", "ch1_off": "0xb8", "requires_dcd": 0},
            "tier2_prc_adam": {"base": "0x01211c90", "ring_off": "0x20", "slot_bytes": "0x68", "widx_off": "0x1c0", "prefer_level": 0, "fallback_level": 1},
            "tier3_prc_lc": {"base": "0x0169d868", "span_bytes": "0x70", "prefer_level": 0, "fallback_level": 1},
            "diag_globals": {"prc_cnt": "0x01a69c10", "prc_mode": "0x01a6aeac", "adam_gate": "0x01761a34"},
            "stale_fail_wipe_limit": 3,
            "false_color_alpha": "0xd0",
            "false_color_canvas": "dynamic up to 640x240 -> full-bleed 640x480 3:2 OG / 640x300 2.4:1 CS / 640x404 16:9 Off (+ EVF/HDMI/DSQ)",
        },
        "block": {
            "magic": hex(MAGIC),
            "bytes": len(block),
            "code_bytes": code_bytes,
            "rows_off": rows_off,
            "sha256": blk_sha,
            "entries": {k: hex(v) for k, v in syms.items()},
        },
        "pb_s0_sites": [{"va": hex(va), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb in pb_s0],
        "pb_ds_sites": [{"va": hex(va), "foff": hex(fo), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb, fo in pb_ds],
        "pb_ptrs": [{"va": hex(va), "foff": hex(fo), "old_target": hex(ot), "block_off": hex(bo)} for va, fo, ot, bo in pb_ptr],
        "pb_trees": [{"container": hex(c), "key": key, "old": ov, "new": nv} for c, key, ov, nv in pb_trees],
    }
    (OUT_DESIGNS / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    # 6. Cross-compile Levels 36, 37, 38 .so strictly into staging out/helper_c2/, Capstone-audit, verify <= 65,520 B!
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-Xclang", "-target-feature", "-Xclang", "-neon",
        "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
        "-mno-outline-atomics", "-mgeneral-regs-only",
        "-std=gnu11", "-Oz", "-fno-tree-vectorize",
        "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants",
        "-fno-ident", "-fno-jump-tables",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none",
        "-Wl,--gc-sections", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
        "-I", str(LOCAL_SRC), "-I", str(COMMON_DIR),
    ]

    pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        hdr_def = (
            f'-DPB_PK_H="{pk_h.as_posix()}"'
            if lv == 37
            else f'-DPB_H="{(OUT_PP / f"expected_pb_{DESIGN}.h").as_posix()}"'
        )
        run(cc_so + [
            f"-DLEVEL={lv}",
            hdr_def,
            str(_find_src("scope_osd_loader.c")),
            "-o", str(out_so),
        ])
        audit_built_so(out_so, lv)
        data = out_so.read_bytes()
        headroom = 65520 - len(data)
        if lv == 37:
            assert headroom >= 1500, f"Level 37 headroom {headroom} B < 1500 B target!"
            assert block in data, "Level 37 .so MUST embed pb_block verbatim uncompressed!"
        sha = hashlib.sha256(data).hexdigest()
        print(f"STAGED {out_so.name}: {len(data)} B (free {headroom} B, <= 65520 B, DT_SONAME=libJit.so), SHA256={sha}")
        pins[lv] = (sha, len(data))

    ct6_dir = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    sys.path.insert(0, str(ct6_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(ct6_dir / "c2_level_run.py"))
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

    # 7. Layer-1 QEMU full Apply -> L36 Verify -> Menu Walker -> L38 Put-Back -> Re-Apply smoke test!
    if not _paths.skip_qemu():
        qb_dir = str(MOD_ROOT / "qemu-bench")
        if qb_dir not in sys.path:
            sys.path.insert(0, qb_dir)
        import layer1_qemu_harness as L1
        rep = L1.run_layer1_smoke(
            apply_steps=[{"level": 37, "design": DESIGN, "so_path": str(OUT_C2 / f"libJit_c2_level37_{DESIGN}.so")}],
            check36_steps=[{"level": 36, "design": DESIGN, "so_path": str(OUT_C2 / f"libJit_c2_level36_{DESIGN}.so")}],
            putback_steps=[{"level": 38, "design": DESIGN, "so_path": str(OUT_C2 / f"libJit_c2_level38_{DESIGN}.so")}],
            test_reapply=True,
            run_menu_walker=True,
        )
        assert rep.get("all_ok"), f"Layer-1 QEMU smoke FAILED: {json.dumps(rep, indent=2)}"
        assert rep.get("menu_walker", {}).get("ok"), f"Layer-1 Menu Walker FAILED: {rep.get('menu_walker')}"
        print(f"  Layer-1 QEMU ({DESIGN}): L37 Apply -> L36 Verify -> Menu Walker -> L38 Put-Back -> Re-Apply: PASS! ({rep.get('host_wall_ms')} ms)")
    else:
        print("  [SKIP] Optional Layer-1 QEMU smoke skipped.")

    # 8. Dual-kit deploy (identical byte-for-byte SHA-256 across both sibling kits!)
    if args.deploy:
        deploy_to_sibling_kits(pins)

    print(f"\n=== SUMMARY PINS ({DESIGN}) ===")
    for lv, (sha, sz) in pins.items():
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B (free {65520 - sz} B)')


if __name__ == "__main__":
    main()
