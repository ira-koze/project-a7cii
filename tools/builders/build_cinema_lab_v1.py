#!/usr/bin/env python3
r"""
build_cinema_lab_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check & Stage
                         Wave 28 Fixed Two-Group Unified "CINEMA LAB" Master Menu Hub
                         (`cinema_lab_c2_v1` MP L19/20 + `cinema_lab_label_c2_v1` L36/37/38)
                         for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Wave 28 Real-Silicon SEGV Fix (0 B RX cave, 0 NVRAM, 0 .rela.dyn violations, 100% ASLR-safe):
  - Root cause proven on live ILCE-7CM2 hardware (`im.elf(AppFw)` SEGV at `libc strlen(0x255c)`):
    Sony's 3rd-column Menu Group List View (`x24`, `appFw.so 0x180dcac..0x180dd68`) uses hard-coded
    20-element fixed arrays (`title_ids[20]`, `icon_ids[20]`, `val_struct[20]`, `enabled[20]`,
    `flags[20]`). Growing Tab 0 G01 or Container cid=0x008 past 20 items overflows straight into
    `enabled[20]/flags[20]/selected_index/total_items`.
  - Fix:
      1. Split all 27 Cinema Lab leaves cleanly across TWO My Menu groups (`TAB0_NGROUPS_VA: 1 -> 3`,
         activated LAST by L37 `cinema_lab_label_c2_v1` and deactivated FIRST by L38):
           * Tab 0 G01 (`0x051dfbc0`, `gid=63`, "Cinema Lab: Video") — 13 items (<= 18 hard cap)
           * Tab 0 G02 (`0x051dfea0`, `gid=65`, "Cinema Lab: Tools") — 14 items (<= 18 hard cap;
             includes Wave 28 `raw_stack_c2_v1` `0x05ac0618` `didx=0x043e`; note `gid=64` is already
             owned by stock Tab 1 G00 "Main" @ 0x051e2410!)
      2. Cap Shooting-Layer Popup Container cid=0x008 (`0x05acd2c8`, stock `nk=18`) strictly at
         18 primary live-shooting children (<= 18 hard cap; never writes past stock `children[18]`).
      3. Preserves all Wave 15.1 fixes: zero "J-FINE" leak on Main 1/2, zero "Cinema Lab" duplicate
         in Tab 2 G00 Image Quality/Rec (`0x051e4f68 -> 0x0b81`, `0x051e4f78 -> NULL`), and
         `scr7001_1004` (`0x02cb`) generic popup screen.
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import bisect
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

STAGE_DIR  = _paths.work_dir("build_cinema_lab_v1")
MOD_ROOT   = _paths.MOD_ROOT
OUT_DIR    = STAGE_DIR / "out"
OUT_C2     = OUT_DIR / "helper_c2"
OUT_PP     = OUT_DIR / "helper_pp"
OUT_H      = OUT_DIR / "helper"
OUT_DES    = OUT_DIR / "designs"
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
UXC_DIR    = DEV / "nflasha15_unpacked" / "share" / "app"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

MP_DESIGN  = "cinema_lab_c2_v1"
PB_DESIGN  = "cinema_lab_label_c2_v1"
CLAB_MAGIC = 0x42414C43  # 'CLAB'
RW_DELTA   = 0x10000
MAX_GROUP_ITEMS_HARD = 18
MAX_CONT_CHILDREN_HARD = 18

# Wave 33.0 Clean Three-Group Partition of all 42 Verified Ver. 2.01 Cinema Lab Leaves (EVERY group <= 18!):
#   - Tab 0 G01 (0x051dfbc0, gid=63, "Cinema Lab: Video"):   16 video, monitoring, focus & HW control items (<= 18)
#   - Tab 0 G02 (0x051dfea0, gid=65, "Cinema Lab: Tools"):   18 film, stills, slate, calibration, audio, RAW NR & Shutter Sound items (<= 18)
#   - Tab 0 G03 (0x051e0180, gid=66, "Cinema Lab: Pro Lab"):  8 Wave 33 Pro, AI, Optics, HDR, IBIS, UX & Opt-In items (<= 18)
TAB0_G01_CHILDREN = [
    ("Open Gate",           0x09A, 0x05A43BC8),
    ("FF 4K 60p",           0x441, 0x05AA80B0),
    ("Shutter Mode",        0x1A8, 0x059F2DC8),
    ("De-Squeeze Display",  0x421, 0x05A10C08),
    ("Cinema Scopes",       0x422, 0x05A196D0),
    ("Cinema Frame Guides", 0x42C, 0x05A59068),
    ("Frame Guide Matte",   0x42E, 0x05A53430),
    ("Composition Grid",    0x166, 0x05A86B50),
    ("Monitor LUT",         0x263, 0x059ECA18),
    ("Focus Rack A-B",      0x25E, 0x05A7F400),
    ("Cinema HUD",          0x281, 0x05AB8790),
    ("EVF Debounce",        0x02B, 0x05AE9440),
    ("Spot AF Size",        0x43F, 0x05AC06D8),
    ("Session Snapshot",    0x170, 0x05A9EA48),
    ("Cinema HW Control",   0x174, 0x05A19C10),
    ("Cine FIZ Cue",        0x3B5, 0x05AA76F0),
    ("REC Focus Mag",       0x59F, 0x05AB4BC8),
    ("240p Slow-Mo",        0x154, 0x059E3C88),  # Opt-In (--lab-sq240p); stock en9=0 stays invisible when unloaded
]

TAB0_G02_CHILDREN = [
    ("Film Recipes",        0x42F, 0x05A534F0),
    ("Film Roll",           0x18C, 0x05A22440),
    ("Pano Crop (XPAN)",    0x0D4, 0x05A31D60),
    ("Stills FX",           0x144, 0x05A657A8),
    ("Live Film FX",        0x110, 0x05ADDAD8),
    ("Cinema Textures",     0x454, 0x059C1C90),
    ("Pixel Shift",         0x130, 0x05A3C338),
    ("Pre-Capture",         0x29A, 0x05AB8A90),
    ("Digital Slate",       0x0A7, 0x05AE6598),
    ("LCD D65 Cal",         0x138, 0x05AADD50),
    ("Astro & Macro Lab",   0x057, 0x05AE7018),
    ("Motion Lab",          0x44B, 0x05AF3EA8),
    ("BT Wireless Mic",     0x011, 0x05AF5978),
    ("RAW NR Stack",        0x43E, 0x05AC0618),
    ("Ghost & Spot IRE",    0x2A5, 0x05AB8C10),
    ("Pro Audio Lab",       0x3B4, 0x05AAEA10),
    ("Cinema Vitals",       0x3B7, 0x05AAE590),
    ("Shutter Sound",       0x16F, 0x05A9E988),
]

TAB0_G03_CHILDREN = [
    ("Bad-Pixel DDX",       0x2A3, 0x05AE6AD8),
    ("Auto Subject AI",     0x0A8, 0x05ADDDD8),
    ("Focus-Hold Pro",      0x268, 0x05AE95C0),
    ("Ultra HDR",           0x175, 0x05A12048),
    ("IBIS Assist",         0x2A6, 0x05AB8B50),
    ("Menu Icons & UX",     0x171, 0x05A98018),
    ("Lens & Burst Lab",    0x3B8, 0x05AA7030),  # Opt-In (--unfilter-lens); stock en9=0 stays invisible when unloaded
    ("Camera Arcade",       0x172, 0x05A980D8),  # Opt-In (--arcade); stock en9=0 stays invisible when unloaded
    ("Rolling Shutter Lab", 0x164, 0x05A76D70),  # Opt-In (--rs-gyro); stock en9=0 stays invisible when unloaded
    ("USB-C SSD Recording", 0x45E, 0x05A974D8),  # Opt-In (--usb-ssd); stock en9=0 stays invisible when unloaded
    ("Split LUT Compare",   0x133, 0x05A44108),  # Opt-In (--split-lut); stock en9=0 stays invisible when unloaded
    ("Video Pre-Record",    0x0C0, 0x05A8D7F8),  # Opt-In (--cache-rec); stock en9=0 stays invisible when unloaded
    ("Step Crop Teleconv.", 0x0B1, 0x059F91D0),  # Opt-In (--step-crop); stock en9=0 stays invisible when unloaded
    ("X-Half Diptych",      0x2A7, 0x05AD0A30),  # Opt-In (--xhalf); stock en9=0 stays invisible when unloaded
    ("Capture Provenance",  0x1B4, 0x05A276A8),  # Opt-In (--provenance); stock en9=0 stays invisible when unloaded
]

# Wave 40: Dedicated Cinema Lab Frontier Group (Tab 0 G04 @ 0x051E0460, gid=67, 14 opt-in Frontier leaves <= 18).
# Every Frontier leaf has stock en9 == 0, so Sony's group builder (appFw 0x01B5AF14: cbz w8) auto-hides
# the entire G04 group with ZERO blank rows when Frontier opt-ins are OFF, and shows installed items when ON!
TAB0_G04_CHILDREN = [
    ("BT A2DP Monitor",     0x294, 0x05ACAB68),
    ("BT Earbud Mic",       0x2A4, 0x05ACAF28),
    ("Field Auto-Triggers", 0x3FA, 0x05A87090),
    ("Vintage Lens Bank",   0x440, 0x05A87150),
    ("Wi-Fi Gallery",       0x26B, 0x05AE4AD0),
    ("Live Photo",          0x280, 0x05A8DAF8),
    ("Face-AF Burst",       0x291, 0x05AB8850),
    ("Melanin & Skin Lab",  0x28F, 0x05AB4688),
    ("AF-C Pro Tuning",     0x0A1, 0x05A28368),
    ("USB-C Audio & Mic",   0x269, 0x05AE9680),
    ("QR Slate & Share",    0x26A, 0x05AE0B18),
    ("SRT Live Stream",     0x40B, 0x05AE4950),
    ("Anamorphic IBIS",     0x40D, 0x05ADE0D8),
    ("RAW Video Lab",       0x296, 0x05A9E208),
    ("TC Jam-Sync",         0x26C, 0x05AE6C58),
    ("FreeD VP Track",      0x3F9, 0x05ADA248),
    ("USB-C MIDI FIZ",      0x319, 0x05A3C4B8),
    ("Instax BLE Print",    0x2A8, 0x05AD0970),
]

CINEMA_LAB_CHILDREN = TAB0_G01_CHILDREN + TAB0_G02_CHILDREN + TAB0_G03_CHILDREN + TAB0_G04_CHILDREN

# Shooting-Layer 1-Press Popup Container cid=0x008 (strictly capped at stock 18 children <= 18!):
# 18 primary live-shooting items (never writes past stock children[18]!).
CONT_CHILDREN = [
    ("Open Gate",           0x09A, 0x05A43BC8),
    ("FF 4K 60p",           0x441, 0x05AA80B0),
    ("Shutter Mode",        0x1A8, 0x059F2DC8),
    ("De-Squeeze Display",  0x421, 0x05A10C08),
    ("Cinema Scopes",       0x422, 0x05A196D0),
    ("Cinema Frame Guides", 0x42C, 0x05A59068),
    ("Frame Guide Matte",   0x42E, 0x05A53430),
    ("Composition Grid",    0x166, 0x05A86B50),
    ("Monitor LUT",         0x263, 0x059ECA18),
    ("Focus Rack A-B",      0x25E, 0x05A7F400),
    ("Cinema HUD",          0x281, 0x05AB8790),
    ("Film Recipes",        0x42F, 0x05A534F0),
    ("Film Roll",           0x18C, 0x05A22440),
    ("Pano Crop (XPAN)",    0x0D4, 0x05A31D60),
    ("Stills FX",           0x144, 0x05A657A8),
    ("Live Film FX",        0x110, 0x05ADDAD8),
    ("Cinema Textures",     0x454, 0x059C1C90),
    ("Digital Slate",       0x0A7, 0x05AE6598),
]

# Surface A: Top-level Menu Hub Tab 0 (My Menu) -> G01 "Cinema Lab: Video", G02 "Cinema Lab: Tools", G03 "Cinema Lab: Pro Lab"
TAB0_HDR_VA       = 0x051DF8C8
TAB0_STRIDE       = 0x2B30
TAB0_GRP_STRIDE   = 0x2E0
TAB0_NGROUPS_VA   = 0x051DF8D8  # 1 -> 5 (activated LAST by L37!)

TAB0_G01_VA       = 0x051DFBC0  # 0x051dfbc0..0x051dfea0 (all zero in stock!)
TAB0_G01_GID      = 63          # Verified unused in stock Ver. 2.01 (all tabs 0..7)
TAB0_G01_TITLE_VA = 0x051DFBC4
TAB0_G01_NITEM_VA = 0x051DFBC8
TAB0_G01_ITEMS_VA = 0x051DFBD0  # stride 24 B: { u64 didx; u64 leaf_va; u64 cont_va; }

TAB0_G02_VA       = 0x051DFEA0  # 0x051dfea0..0x051e0180 (all zero in stock!)
TAB0_G02_GID      = 65          # Verified unused in stock Ver. 2.01 (gid=64 is stock Tab 1 G00 "Main"!)
TAB0_G02_TITLE_VA = 0x051DFEA4
TAB0_G02_NITEM_VA = 0x051DFEA8
TAB0_G02_ITEMS_VA = 0x051DFEB0  # stride 24 B: { u64 didx; u64 leaf_va; u64 cont_va; }

TAB0_G03_VA       = 0x051E0180  # 0x051e0180..0x051e0460 (all zero in stock!)
TAB0_G03_GID      = 66          # Verified unused in stock Ver. 2.01 (all tabs 0..7)
TAB0_G03_TITLE_VA = 0x051E0184
TAB0_G03_NITEM_VA = 0x051E0188
TAB0_G03_ITEMS_VA = 0x051E0190  # stride 24 B: { u64 didx; u64 leaf_va; u64 cont_va; }

TAB0_G04_VA       = 0x051E0460  # 0x051e0460..0x051e0740 (all zero in stock!)
TAB0_G04_GID      = 67          # Verified unused in stock Ver. 2.01 (all tabs 0..7)
TAB0_G04_TITLE_VA = 0x051E0464
TAB0_G04_NITEM_VA = 0x051E0468
TAB0_G04_ITEMS_VA = 0x051E0470  # stride 24 B: { u64 didx; u64 leaf_va; u64 cont_va; }

TAB0_GROUPS = [
    ("G01", TAB0_G01_VA, TAB0_G01_GID, TAB0_G01_TITLE_VA, TAB0_G01_NITEM_VA, TAB0_G01_ITEMS_VA, TAB0_G01_CHILDREN),
    ("G02", TAB0_G02_VA, TAB0_G02_GID, TAB0_G02_TITLE_VA, TAB0_G02_NITEM_VA, TAB0_G02_ITEMS_VA, TAB0_G02_CHILDREN),
    ("G03", TAB0_G03_VA, TAB0_G03_GID, TAB0_G03_TITLE_VA, TAB0_G03_NITEM_VA, TAB0_G03_ITEMS_VA, TAB0_G03_CHILDREN),
    ("G04", TAB0_G04_VA, TAB0_G04_GID, TAB0_G04_TITLE_VA, TAB0_G04_NITEM_VA, TAB0_G04_ITEMS_VA, TAB0_G04_CHILDREN),
]

# Hard anti-overflow compile-time guards (Sony x24 3rd-column list view fixed cap = 20!)
for _gnm, _, _, _, _, _, _g in TAB0_GROUPS:
    assert len(_g) <= MAX_GROUP_ITEMS_HARD, (
        f"FATAL: Tab 0 {_gnm} has {len(_g)} items (> {MAX_GROUP_ITEMS_HARD} hard limit; Sony x24 overflows past 20!)"
    )
assert len(CONT_CHILDREN) <= MAX_CONT_CHILDREN_HARD, (
    f"FATAL: Container cid=0x008 has {len(CONT_CHILDREN)} children (> {MAX_CONT_CHILDREN_HARD} hard limit!)"
)

# Fix 2A: Tab 2 G00 ("Image Quality/Rec") Item #1 @ 0x051e4f68 (stock cid=0x008 ref -> hide cleanly!)
TAB2_G00_ITEM0_VA = 0x051E4F50  # stock Item #0 didx=0x007 (8 B guard)
TAB2_G00_ITEM1_VA = 0x051E4F68  # stock didx=0x008 -> 0x0b81 (skip sentinel at 0x1b6022c!)
TAB2_G00_ITEM1_CV = 0x051E4F78  # stock cont_va=appFw+0x05acd2c8 -> NULL (via L37 clab_rel_ptrs!)
SKIP_DIDX         = 0x0B81

# Surface B: Shooting-Layer 1-Press Popup Hub Container cid=0x008
CONT_VA           = 0x05ACD2C8
CONT_TITLE_VA     = 0x05ACD2C8  # stock 0x020089fa
CONT_HELP_VA      = 0x05ACD2CC  # stock 0x020089f9
CONT_ICON_ID      = 0x0200275A  # Verified 70x60 flg=0xc0000000 in image_01_32_IPSX.uxc
CONT_SCR_VA       = 0x05ACD2D4  # +0x0c..+0x13 (scr0, scr1): (0x02df, 0x02df) scr7223_1001 -> (0x02cb, 0x02cb) scr7001_1004!
SCR_STOCK_IQ      = 0x02DF      # scr7223_1001 (hardcoded File Format / Slot / JPEG Quality / 33M)
SCR_GENERIC_POPUP = 0x02CB      # scr7001_1004 (universal generic container child-list popup)
CONT_MODE_MV_VA   = 0x05ACD2DD  # +0x15 Movie flag: 0 -> 1 (Stills +0x14 is already 1!)
CONT_COND_VA      = 0x05ACD2E8  # +0x20 cond() ptr: 0x01bf20e0 -> pb_block + 0x40 (clab_cond)
CONT_INHIBIT_VA   = 0x05ACD2F8  # +0x30 inhibit() ptr: 0x01be2b50 -> 0 (NULL = unconditionally enabled!)
CONT_VIS9_VA      = 0x05ACD314  # +0x4c vis[col=9]: 0 -> 1 (activated LAST by L37!)
CONT_NK_VA        = 0x05ACD328  # +0x60 nk: stock 18 -> kept strictly at 18 (guarded!)
CONT_CHLD_VA      = 0x05ACD338  # +0x70 children[18], stride 16 B: { u64 didx; u64 leaf_va; }

# Fix 1: Main 1/2 "J-FINE" dynamic renderer suppression for mid=0x008 (0 B RX cave!)
MAIN_VAL_STR_GUARD_VA = 0x01B59904  # 16 B ending right on 0x01b59910 `cmp w1, #8`
MAIN_VAL_STR_BR_VA    = 0x01B59914  # `b.eq #0x1b59c80` (0x54001b60) -> `nop` (0xd503201f)
MAIN_TILE_GUARD_VA    = 0x03DCC800  # 16 B right before `{mid=0x008, tile_type=8}` @ 0x03dcc810
MAIN_TILE_MID_VA      = 0x03DCC810  # u32 0x00000008 guard
MAIN_TILE_TYPE_VA     = 0x03DCC814  # u32 8 (J-FINE widget) -> 1 (standard clean icon+title tile!)

# Wiring surfaces (0 count bumps, 0 collisions with main_control_c2_v2!)
FN_SLOT0_VA       = 0x03E1A1DC  # didx=0x008 already in place
FN_SLOT0_COL9_VA  = 0x03E1A1FB  # +0x1f [St, Mv]: [0, 0] -> [1, 1]
CK_SLOT0_VA       = 0x03E3A0D4  # didx=0x008 already in place
CK_SLOT0_COL9_VA  = 0x03E3A156  # +0x82 14 B -> CK_STILL_MOVIE_KEYS
CK_STILL_MOVIE    = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])
EV_ARR_008_VA     = 0x03DE02E8  # (0x02160000, 8, 0x02160001, 8) already wired across 42 screens!

# Main 2 (Movie (2,18)) + Main 1 (Stills (1,20)) Shortcut Tile: desc[23] @ 0x05a25590 (stock mid=0x008!)
DESC23_VA         = 0x05A25590
DESC23_W_VA       = 0x05A25598  # +0x08 width: 2 -> 1
DESC23_STILLS_VA  = 0x05A255E4  # +0x54 Stills: (0,0) -> (1,20)
DESC23_MOVIE_VA   = 0x05A2567C  # +0xec Movie:  (0,0) -> (2,18)

APPFW_DLSYM       = 0x165E810
APPFW_DLSYM_GOT   = 0x5BC1C10
LIBOBJ_INST       = 0x0174F78
LIBOBJ_MKTEXT     = 0x012459C
LIBOBJ_IMPL       = 0x02EC9B8

NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
}
LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b[vqdshb]\d{1,2}\b")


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
        self.relas_sorted = []
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relas_sorted.append(ro)
                self.relocated.update(range(ro, ro + 8))
                if (ri & 0xFFFFFFFF) == 0x403:
                    self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.va_to_off(dt[0x17])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relas_sorted.append(ro)
                self.relocated.update(range(ro, ro + 8))
        self.relas_sorted.sort()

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


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def verify_ver201_truth():
    """Verify every single child leaf, Tab 0 G01/G02 slots, unused gids (63 & 65), Container 0x008 cap, and fixes against real Ver. 2.01 files!"""
    # 0. Strict group/container item count & disjoint partition assertions
    g01_didxs = [d for _, d, _ in TAB0_G01_CHILDREN]
    g02_didxs = [d for _, d, _ in TAB0_G02_CHILDREN]
    g03_didxs = [d for _, d, _ in TAB0_G03_CHILDREN]
    g04_didxs = [d for _, d, _ in TAB0_G04_CHILDREN]
    cont_didxs = [d for _, d, _ in CONT_CHILDREN]
    assert len(TAB0_G01_CHILDREN) == 18 and len(TAB0_G01_CHILDREN) <= MAX_GROUP_ITEMS_HARD
    assert len(TAB0_G02_CHILDREN) == 18 and len(TAB0_G02_CHILDREN) <= MAX_GROUP_ITEMS_HARD
    assert len(TAB0_G03_CHILDREN) == 15 and len(TAB0_G03_CHILDREN) <= MAX_GROUP_ITEMS_HARD
    assert len(TAB0_G04_CHILDREN) == 18 and len(TAB0_G04_CHILDREN) <= MAX_GROUP_ITEMS_HARD
    assert len(CONT_CHILDREN) == 18 and len(CONT_CHILDREN) <= MAX_CONT_CHILDREN_HARD
    all_tab_didxs = g01_didxs + g02_didxs + g03_didxs + g04_didxs
    assert len(set(all_tab_didxs)) == len(all_tab_didxs), "Duplicate/overlapping didx across Tab 0 G01..G04"
    assert len(set(cont_didxs)) == len(cont_didxs), "Duplicate didx in Container cid=0x008"
    assert set(cont_didxs).issubset(set(all_tab_didxs)), "Container child missing from Tab 0 G01..G04"

    # 1. Verify native 70x60 icon 0x0200275a in image_01_32_IPSX.uxc
    blob = (UXC_DIR / "image_01_32_IPSX.uxc").read_bytes()
    pos = blob.find(struct.pack("<I", CONT_ICON_ID + 0x18000000), 0, 0x80000)
    assert pos >= 0, "Missing icon 0x0200275a"
    rid, flg, w, h, sz, _ = struct.unpack_from("<IIHHII", blob, pos)
    assert flg == 0xC0000000 and w == 70 and h == 60 and sz > 0
    print(f"  OK icon 0x{CONT_ICON_ID:08x}: image_01_32_IPSX.uxc {w}x{h} sz={sz}")

    # 2. Verify all 26 Cinema Lab children directly in appFw.so master didx table 0x51c1858!
    master_map = {}
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        master_map[didx] = (ptr, appfw.relative.get(off + 8))
    for nm, didx, lva in CINEMA_LAB_CHILDREN:
        assert didx in master_map, f"Missing didx 0x{didx:x} for {nm}"
        got_lva, got_rel = master_map[didx]
        assert got_lva == lva and got_rel == lva, f"Leaf mismatch for {nm}: expected 0x{lva:x}, got 0x{got_lva:x}"
        assert appfw.in_relro(lva, 0xC0)
    grp_to_didx = {}
    for k in range(1537):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        grp_to_didx[g_id] = d_id
    assert grp_to_didx.get(357) == 0x166, f"0x3df8d40[357] mismatch: {grp_to_didx.get(357)}"
    for g_id, d_want in (
        (166, 0x0A7), (311, 0x138), (656, 0x29A), (43, 0x02B), (1074, 0x43F), (1095, 0x454),
        (87, 0x057), (271, 0x110), (17, 0x011), (1086, 0x44B), (1073, 0x43E), (665, 0x2A5),
        (364, 0x16F), (365, 0x170), (369, 0x174), (935, 0x3B4), (938, 0x3B7), (936, 0x3B5),
        (663, 0x2A3), (167, 0x0A8), (607, 0x268), (370, 0x175), (666, 0x2A6), (366, 0x171),
        (939, 0x3B8), (367, 0x172),
        (651, 0x294), (664, 0x2A4), (1005, 0x3FA), (1075, 0x440), (610, 0x26B),
        (631, 0x280), (648, 0x291), (646, 0x28F), (160, 0x0A1), (608, 0x269),
        (609, 0x26A), (1022, 0x40B), (1024, 0x40D), (653, 0x296),
        (1425, 0x59F), (611, 0x26C), (1004, 0x3F9), (780, 0x319), (668, 0x2A8),
        (355, 0x164), (1105, 0x45E), (306, 0x133), (191, 0x0C0), (176, 0x0B1), (339, 0x154),
    ):
        assert grp_to_didx.get(g_id) == d_want, f"0x3df8d40[{g_id}] mismatch: {grp_to_didx.get(g_id)} vs 0x{d_want:x}"
    for nm, didx, lva in TAB0_G03_CHILDREN[6:]:
        assert appfw.u16(lva + 0x3E) == 0, f"Pro Lab opt-in child {nm} (0x{didx:04x}) must be stock dead (en9==0)!"
    for nm, didx, lva in TAB0_G04_CHILDREN:
        assert appfw.u16(lva + 0x3E) == 0, f"Frontier child {nm} (0x{didx:04x}) must be stock dead (en9==0)!"
        assert appfw.u32(lva + 0x20) == 0x02E1 and appfw.u32(lva + 0x24) == 0x04B7, f"Frontier child {nm} not Radio-List!"
    print(f"  OK all {len(CINEMA_LAB_CHILDREN)} Cinema Lab child leaves (G01={len(TAB0_G01_CHILDREN)}, G02={len(TAB0_G02_CHILDREN)}, G03={len(TAB0_G03_CHILDREN)}, G04={len(TAB0_G04_CHILDREN)}, Cont008={len(CONT_CHILDREN)}) verified in 0x51c1858!")

    # 3. Verify ALL stock gids across Tabs 0..7 AND confirm Tab 0 G01 & G02 are 100% zero + 0 .rela.dyn!
    stock_gids = {}
    for t in range(8):
        tva = TAB0_HDR_VA + t * TAB0_STRIDE
        ng = appfw.u32(tva + 0x10)
        assert 1 <= ng <= 15, f"Unexpected Tab {t} n_groups={ng}"
        for g in range(ng):
            gva = tva + 0x18 + g * TAB0_GRP_STRIDE
            gid = appfw.u32(gva)
            stock_gids[gid] = (t, g, gva)
    # Stock Tab 1 G00 ("Main" @ 0x051e2410) owns gid=64! Verify 63 & 65 are strictly unused!
    assert 64 in stock_gids and stock_gids[64][:2] == (1, 0), f"Expected gid=64 in Tab1 G00, got {stock_gids.get(64)}"
    assert TAB0_G01_GID not in stock_gids, f"TAB0_G01_GID={TAB0_G01_GID} collides with stock {stock_gids[TAB0_G01_GID]}!"
    assert TAB0_G02_GID not in stock_gids, f"TAB0_G02_GID={TAB0_G02_GID} collides with stock {stock_gids[TAB0_G02_GID]}!"
    assert TAB0_G03_GID not in stock_gids, f"TAB0_G03_GID={TAB0_G03_GID} collides with stock {stock_gids[TAB0_G03_GID]}!"
    assert TAB0_G04_GID not in stock_gids, f"TAB0_G04_GID={TAB0_G04_GID} collides with stock {stock_gids[TAB0_G04_GID]}!"
    assert len({TAB0_G01_GID, TAB0_G02_GID, TAB0_G03_GID, TAB0_G04_GID}) == 4
    assert appfw.u32(TAB0_NGROUPS_VA) == 1
    for gnm, gva, gid, _, _, _, _ in TAB0_GROUPS:
        assert appfw.in_relro(gva, TAB0_GRP_STRIDE)
        assert appfw.at(gva, TAB0_GRP_STRIDE) == b"\x00" * TAB0_GRP_STRIDE, f"Tab 0 {gnm} @ 0x{gva:x} not all-zero!"
        assert not (appfw.relocated & set(range(gva, gva + TAB0_GRP_STRIDE))), f"Tab 0 {gnm} hits .rela.dyn!"
    print(
        f"  OK Tab 0 G01 (0x{TAB0_G01_VA:08x}, gid={TAB0_G01_GID}), G02 (0x{TAB0_G02_VA:08x}, gid={TAB0_G02_GID}) & "
        f"G03 (0x{TAB0_G03_VA:08x}, gid={TAB0_G03_GID}) verified 100% zero + 0 .rela.dyn + 0 gid collision!"
    )

    # 4. Verify Fix 2A: Tab 2 G00 ("Image Quality/Rec") Item #1 @ 0x051e4f68 -> cont 0x05acd2c8!
    assert appfw.u64(TAB2_G00_ITEM0_VA) == 7
    assert appfw.u64(TAB2_G00_ITEM1_VA) == 8
    assert appfw.u64(TAB2_G00_ITEM1_VA + 8) == 0
    assert appfw.u64(TAB2_G00_ITEM1_CV) == CONT_VA and appfw.relative[TAB2_G00_ITEM1_CV] == CONT_VA
    print("  OK Tab 2 G00 Image Quality/Rec Item #1 (0x051e4f68 didx=8, 0x051e4f78 cont=0x05acd2c8) verified!")

    # 5. Verify Fix 1: Main 1/2 J-FINE renderer sites (0x01b59914 & 0x03dcc814)!
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    ins_cmp, ins_beq = list(md.disasm(appfw.buf[0x01B59910 : 0x01B59918], 0x01B59910))
    assert ins_cmp.mnemonic == "cmp" and ins_cmp.op_str == "w1, #8", f"Unexpected @ 0x1b59910: {ins_cmp.mnemonic} {ins_cmp.op_str}"
    assert ins_beq.mnemonic == "b.eq" and ins_beq.op_str == "#0x1b59c80", f"Unexpected @ 0x1b59914: {ins_beq.mnemonic} {ins_beq.op_str}"
    assert appfw.buf[MAIN_VAL_STR_BR_VA : MAIN_VAL_STR_BR_VA + 4] == struct.pack("<I", 0x54001B60)
    assert struct.unpack_from("<II", appfw.buf, MAIN_TILE_MID_VA) == (8, 8)
    print("  OK Main 1/2 J-FINE sites verified: 0x01b59914 (`b.eq #0x1b59c80` -> `nop`), 0x03dcc814 (`tile_type 8 -> 1`)!")

    # 6. Verify Container 0x008 (0x05acd2c8) + scr=(0x02df, 0x02df) -> (0x02cb, 0x02cb) + nk==18!
    assert appfw.in_relro(CONT_VA, 0x190)
    assert appfw.u32(CONT_TITLE_VA) == 0x020089FA
    assert appfw.u32(CONT_HELP_VA)  == 0x020089F9
    assert appfw.u32(CONT_VA + 0x08) == CONT_ICON_ID
    assert appfw.u32(CONT_SCR_VA) == SCR_STOCK_IQ and appfw.u32(CONT_SCR_VA + 4) == SCR_STOCK_IQ
    assert appfw.at(CONT_VA + 0x14, 2) == b"\x01\x00"  # Stills=1, Movie=0
    assert appfw.relative[CONT_COND_VA]    == 0x01BF20E0
    assert appfw.relative[CONT_INHIBIT_VA] == 0x01BE2B50
    assert appfw.u16(CONT_VIS9_VA) == 0
    assert appfw.u32(CONT_NK_VA) == 18
    assert struct.unpack_from("<4I", appfw.buf, EV_ARR_008_VA) == (0x02160000, 8, 0x02160001, 8)
    print("  OK Container cid=0x008 (0x05acd2c8) verified (scr 0x02df -> 0x02cb, nk strictly capped at stock 18)!")

    # 7. Verify Fn #0, CK #0, and Main 2/Main 1 desc[23] + ZERO conflict with main_control_c2_v2!
    assert struct.unpack_from("<I", appfw.buf, FN_SLOT0_VA)[0] == 8
    assert appfw.buf[FN_SLOT0_COL9_VA : FN_SLOT0_COL9_VA + 3] == b"\x00\x00\x00"
    assert struct.unpack_from("<I", appfw.buf, CK_SLOT0_VA)[0] == 8
    assert appfw.buf[CK_SLOT0_COL9_VA : CK_SLOT0_COL9_VA + 14] == b"\x00" * 14
    assert appfw.u32(DESC23_VA + 0) == 23 and appfw.u32(DESC23_VA + 4) == 8
    assert appfw.u32(DESC23_W_VA) == 2
    assert struct.unpack_from("<II", appfw.at(DESC23_STILLS_VA, 8)) == (0, 0)
    assert struct.unpack_from("<II", appfw.at(DESC23_MOVIE_VA, 8))  == (0, 0)
    used_stills = {(1, 19)}
    used_movie2 = {(2, 12), (2, 13), (2, 14), (2, 15), (2, 16), (2, 17)}
    for k in range(73):
        dva = appfw.u64(0x5C1ED98 + k * 8)
        w_t = appfw.u32(dva + 8)
        sp, ss = struct.unpack_from("<II", appfw.at(dva + 0x54, 8))
        mp, ms = struct.unpack_from("<II", appfw.at(dva + 0xEC, 8))
        if sp == 1:
            for dx in range(w_t):
                used_stills.add((1, ss + dx))
        if mp == 2:
            for dx in range(w_t):
                used_movie2.add((2, ms + dx))
    assert (1, 20) not in used_stills, f"Stills (1,20) occupied: {sorted(used_stills)}"
    assert (2, 18) not in used_movie2, f"Movie (2,18) occupied: {sorted(used_movie2)}"
    print("  OK Fn #0, CK #0, Main 1 Stills (1,20) & Main 2 Movie (2,18) verified 100% FREE!")


def audit_isa_and_nvram(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} vs {len(code)})!"
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}")
        if FP_SIMD_REG_RE.search(ins.op_str):
            raise AssertionError(f"{label}: forbidden FP/SIMD reg in `{mn} {ins.op_str}` @ 0x{ins.address:x}")
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                val = ((reg_val.get(reg, 0) & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)) if mn == "movk" else ((imm & 0xFFFF) << sh)
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000
                assert val not in NVRAM_BLACKLIST
    assert b"Backup" not in code and b"backup" not in code and b"LICENSE_TYPE" not in code


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name} exceeded 65,520 B: {len(raw)} B"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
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
    assert init_arr_sz == 8
    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname_idx = val
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                assert not nm, f"Undef dynsym {nm} in {so_path.name}"
    va0, off0, sz = text_sec
    audit_isa_and_nvram(raw[off0 : off0 + sz], va0, f"{so_path.name} .text", forbid_adrp=False)
    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0 : off0 + sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Level 36 MUST have 0 pwrite64 (0x44) @ 0x{ins.address:x}")


def check_no_rela_overlap(label, spans):
    for va, ln in spans:
        idx = bisect.bisect_right(appfw.relas_sorted, va - 8)
        while idx < len(appfw.relas_sorted) and appfw.relas_sorted[idx] < va + ln:
            raise AssertionError(f"FATAL .rela OVERLAP [{label}] 0x{va:x}+{ln} hits 0x{appfw.relas_sorted[idx]:x}")


def build_mp_part():
    """Part A: cinema_lab_c2_v1 (MP L19/20, 0 B RX cave, 0 .rela.dyn touches!)."""
    lm_guards = [
        (0x0000000,             appfw.buf[:16]),
        (MAIN_VAL_STR_GUARD_VA, appfw.buf[MAIN_VAL_STR_GUARD_VA : MAIN_VAL_STR_GUARD_VA + 16]),
        (MAIN_TILE_GUARD_VA,    appfw.buf[MAIN_TILE_GUARD_VA    : MAIN_TILE_GUARD_VA    + 16]),
        (MAIN_TILE_MID_VA,      appfw.buf[MAIN_TILE_MID_VA      : MAIN_TILE_MID_VA      + 4]),
        (0x3E1A1C0,             appfw.buf[0x3E1A1C0 : 0x3E1A1D0]),  # Fn Menu header
        (0x3E3A0B8,             appfw.buf[0x3E3A0B8 : 0x3E3A0C8]),  # Custom Key header
        (EV_ARR_008_VA,         appfw.buf[EV_ARR_008_VA : EV_ARR_008_VA + 16]),
    ]
    lm_writes = [
        # Fix 1A: Suppress mid==8 J-FINE dynamic text callback in 0x1b598b0 (`b.eq #0x1b59c80` -> `nop`)
        (MAIN_VAL_STR_BR_VA, struct.pack("<I", 0x54001B60), struct.pack("<I", 0xD503201F)),
        # Fix 1B: Main 1/2 tile_type table 0x03dcc814: mid=8 widget type 8 (J-FINE) -> 1 (standard clean icon+title tile!)
        (MAIN_TILE_TYPE_VA,  struct.pack("<I", 8),          struct.pack("<I", 1)),
        # Fn #0 & Custom Key #0 col9 flags
        (FN_SLOT0_COL9_VA,   b"\x00\x00",                   b"\x01\x01"),
        (CK_SLOT0_COL9_VA,   b"\x00" * 14,                  CK_STILL_MOVIE),
    ]
    for va, ob, nb in lm_writes:
        assert appfw.buf[va : va + len(ob)] == ob and ob != nb

    ld_guards = [
        (TAB0_HDR_VA,       appfw.at(TAB0_HDR_VA, 16)),       # Tab 0 header (stops at 0x051df8d7, strictly before n_groups @ 0x051df8d8!)
        (TAB2_G00_ITEM0_VA, appfw.at(TAB2_G00_ITEM0_VA, 8)),  # Tab 2 G00 Image Quality/Rec Item #0 didx=7 (stops before rela @ 0x051e4f58!)
        (DESC23_VA,         appfw.at(DESC23_VA, 8)),          # desc[23] idx=23, mid=8
        (DESC23_STILLS_VA,  struct.pack("<II", 0, 0)),        # Wave 45 Photo 2 fix: keep Stills (1,20) [99%] battery corner clear!
        (CONT_VA + 0x08,    appfw.at(CONT_VA + 0x08, 4)),     # icon=0x0200275a (4 B so scr0/scr1 @ +0x0c are writable!)
    ]
    ld_writes = [
        # Fix 2A: Tab 2 G00 ("Image Quality/Rec") Item #1 didx 0x008 -> 0x0b81 (skip sentinel in 0x1b60228!)
        (TAB2_G00_ITEM1_VA, struct.pack("<Q", 8),             struct.pack("<Q", SKIP_DIDX)),
        # Main 2 (Movie 2,18) 1x1 shortcut tile (Stills (1,20) kept (0,0) for [99%] battery corner clearance!)
        (DESC23_W_VA,       struct.pack("<I", 2),             struct.pack("<I", 1)),
        (DESC23_MOVIE_VA,   struct.pack("<II", 0, 0),         struct.pack("<II", 2, 18)),
    ]

    # Surface A: Tab 0 G01 (13 items, gid=63) & G02 (14 items, gid=65) static non-relocated fields (n_groups stays 1 until L37!)
    for gnm, gva, gid, _, nitem_va, items_va, children in TAB0_GROUPS:
        assert len(children) <= MAX_GROUP_ITEMS_HARD, f"Tab0 {gnm} exceeds {MAX_GROUP_ITEMS_HARD}"
        ld_writes.append((gva,      struct.pack("<I", 0), struct.pack("<I", gid)))
        ld_writes.append((nitem_va, struct.pack("<I", 0), struct.pack("<I", len(children))))
        for i, (_, didx, _) in enumerate(children):
            ld_writes.append((items_va + 24 * i, struct.pack("<Q", 0), struct.pack("<Q", didx)))

    # Surface B: Container 0x008 static non-relocated fields (vis9 stays 0 until L37!)
    # Fix 2B: scr0/scr1 (0x02df scr7223_1001 File Format/JPEG Quality/33M -> 0x02cb scr7001_1004 generic child-list popup!)
    ld_writes.append((CONT_SCR_VA,     struct.pack("<II", SCR_STOCK_IQ, SCR_STOCK_IQ),
                                       struct.pack("<II", SCR_GENERIC_POPUP, SCR_GENERIC_POPUP)))
    ld_writes.append((CONT_MODE_MV_VA, b"\x00", b"\x01"))
    if len(CONT_CHILDREN) == 18:
        # Stock nk is already 18 -> guard nk==18 read-only so we NEVER write past stock children[18]!
        ld_guards.append((CONT_NK_VA, struct.pack("<I", 18)))
    else:
        ld_writes.append((CONT_NK_VA, struct.pack("<I", 18), struct.pack("<I", len(CONT_CHILDREN))))
    for i, (_, didx, _) in enumerate(CONT_CHILDREN):
        assert i < 18, "Container cid=0x008 MUST NEVER write past stock children[18]!"
        va = CONT_CHLD_VA + 16 * i
        old_b = appfw.at(va, 8)
        exp_old = 9 + i
        assert struct.unpack("<Q", old_b)[0] == exp_old, f"CONT_CHLD[{i}] @ 0x{va:x}: got {struct.unpack('<Q', old_b)[0]}, expected {exp_old}"
        ld_writes.append((va, old_b, struct.pack("<Q", didx)))

    for va, ob, nb in ld_writes:
        assert appfw.at(va, len(ob)) == ob and ob != nb and appfw.in_relro(va, len(ob))
    for va, gb in ld_guards:
        assert appfw.at(va, len(gb)) == gb and appfw.in_relro(va, len(gb))

    check_no_rela_overlap("MP_LM", [(v, len(b)) for v, b in lm_guards] + [(v, len(o)) for v, o, _ in lm_writes])
    check_no_rela_overlap("MP_LD", [(v, len(b)) for v, b in ld_guards] + [(v, len(o)) for v, o, _ in ld_writes])

    # Check zero self-overlap
    for nm, gs, ws in [("MP_LM", lm_guards, lm_writes), ("MP_LD", ld_guards, ld_writes)]:
        spans = sorted([(v, len(b)) for v, b in gs] + [(v, len(o)) for v, o, _ in ws])
        for (a, la), (b, _) in zip(spans, spans[1:]):
            assert a + la <= b, f"Self-overlap in {nm}: 0x{a:x}+{la} vs 0x{b:x}"

    total_lm = len(lm_guards) + len(lm_writes)
    total_ld = len(ld_guards) + len(ld_writes)
    mp_max = max(64, ((max(total_lm, total_ld) + 15) // 16) * 16)

    mp_h = OUT_H / f"expected_mp_{MP_DESIGN}.h"
    lines = [
        f"/* Generated by build_cinema_lab_v1.py (Wave 54.0) for A7C II 2.01: {MP_DESIGN} four-group hub (G01={len(TAB0_G01_CHILDREN)} gid=63, G02={len(TAB0_G02_CHILDREN)} gid=65, G03={len(TAB0_G03_CHILDREN)} gid=66, G04={len(TAB0_G04_CHILDREN)} gid=67) + Cont008 capped at 18 (0 B RX cave, 0 .rela.dyn). */",
        f'#define MP_DESIGN "{MP_DESIGN}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_LD 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
        "    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
        "    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
        "};",
        "static const struct mp_site mp_lm[] = {",
    ]
    for va, gb in lm_guards:
        lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
    for va, ob, nb in lm_writes:
        lines.append(f'    {{ {hex(va)}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},')
    lines.append("};")
    lines.append("static const struct mp_site mp_ld[] = {")
    for va, gb in ld_guards:
        lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
    for va, ob, nb in ld_writes:
        lines.append(f'    {{ {hex(va)}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},')
    lines.append("};")
    foffs = [hex(v - RW_DELTA) for v, _ in ld_guards] + [hex(v - RW_DELTA) for v, _, _ in ld_writes]
    lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
    mp_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    print(f"Wrote staged MP header {mp_h} (lm={total_lm}, ld={total_ld}, MP_MAX={mp_max})")

    cc_mp = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics", "-mgeneral-regs-only", "-mno-implicit-float",
        "-std=gnu11", "-Oz", "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    mp_pins = {}
    for lv in (19, 20):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{MP_DESIGN}.so"
        run(cc_mp + [f"-DLEVEL={lv}", f'-DMP_H="{mp_h.as_posix()}"', "-DAVCAM_PHYS=0x401000000UL",
                     str(KIT_HELPER / "readcheck.c"), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        mp_pins[lv] = (sha, len(raw))

    return mp_pins, lm_guards, lm_writes, ld_guards, ld_writes


def build_pb_part():
    """Part B: cinema_lab_label_c2_v1 (L36/37/38, 47 ASLR pointers + inhibit=0 + Image Quality/Rec cont_va=0 + 4-slot PIC labelizer + atomic activate)."""
    g_dlsym  = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst   = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    assert g_dlsym[3] == 0xD61F0220

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        (td / "cinema_lab_block.c").write_bytes((_paths.find_file("cinema_lab_block.c")).read_bytes())
        (td / "cinema_lab_pool.h").write_text("\n".join([
            f"#define CLAB_MAGIC              0x{CLAB_MAGIC:08x}u",
            f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
            f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
            f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
            f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
            f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
            f"#define CLAB_TAB0_G01_TITLE_VA  0x{TAB0_G01_TITLE_VA:x}UL",
            f"#define CLAB_TAB0_G02_TITLE_VA  0x{TAB0_G02_TITLE_VA:x}UL",
            f"#define CLAB_TAB0_G03_TITLE_VA  0x{TAB0_G03_TITLE_VA:x}UL",
            f"#define CLAB_TAB0_G04_TITLE_VA  0x{TAB0_G04_TITLE_VA:x}UL",
            f"#define CLAB_CONT_TITLE_VA      0x{CONT_TITLE_VA:x}UL",
            f"#define CLAB_CONT_HELP_VA       0x{CONT_HELP_VA:x}UL",
            f"#define CLAB_CONT_TITLE_STOCK   0x020089fau",
            f"#define CLAB_CONT_HELP_STOCK    0x020089f9u",
            f"static const u32 G_DLSYM[4]   = {{ {fmt_u32(g_dlsym)} }};",
            f"static const u32 G_INST[7]    = {{ {fmt_u32(g_inst)} }};",
            f"static const u32 G_MKTEXT[8]  = {{ {fmt_u32(g_mktext)} }};",
        ]) + "\n", encoding="ascii", newline="\n")
        (td / "link.ld").write_text(
            "ENTRY(clab_cond)\nSECTIONS {\n  . = 0;\n"
            "  .text : {\n"
            "    KEEP(*(.text.0hdr))\n"
            "    . = 0x40;\n"
            "    KEEP(*(.text.1cond))\n"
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
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
            "-mno-outline-atomics", "-mgeneral-regs-only", "-mno-implicit-float", "-Os", "-mcmodel=tiny",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-ffunction-sections", "-fdata-sections",
            "-Wall", "-Wextra", "-Werror",
        ]
        obj = td / "clab.o"
        elf = td / "clab.elf"
        raw_bin = td / "clab.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "cinema_lab_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections", "-Wl,-u,clab_cond",
             str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        syms = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in ("clab_cond", "__rodata_start"):
                        syms[snm] = st_val
        assert syms["clab_cond"] == 0x40
        code = raw_bin.read_bytes()
        audit_isa_and_nvram(code[0x40 : syms["__rodata_start"]], 0x40, "clab PIC .text", forbid_adrp=True)
        print(f"  Capstone clab PIC audit PASSED: 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, {len(code)} B total!")

    # Build L36/37/38 site tables (strictly disjoint from MP part!)
    pb_s0 = [
        (0x0000000,     0, appfw.buf[:16], b""),
        (EV_ARR_008_VA, 0, appfw.buf[EV_ARR_008_VA : EV_ARR_008_VA + 16], b""),
    ]
    # Data sites: 5 label slots (kind=2) + 2 activation gates (kind=1: Tab 0 n_groups 1->4 & Cont vis9 0->1)
    pb_ds = [
        (TAB0_G01_TITLE_VA, 2, struct.pack("<I", 0),          struct.pack("<I", 0x020089FA), TAB0_G01_TITLE_VA - RW_DELTA),
        (TAB0_G02_TITLE_VA, 2, struct.pack("<I", 0),          struct.pack("<I", 0x020089FA), TAB0_G02_TITLE_VA - RW_DELTA),
        (TAB0_G03_TITLE_VA, 2, struct.pack("<I", 0),          struct.pack("<I", 0x020089FA), TAB0_G03_TITLE_VA - RW_DELTA),
        (TAB0_G04_TITLE_VA, 2, struct.pack("<I", 0),          struct.pack("<I", 0x020089FA), TAB0_G04_TITLE_VA - RW_DELTA),
        (CONT_TITLE_VA,     2, struct.pack("<I", 0x020089FA), struct.pack("<I", 0x020089FA), CONT_TITLE_VA - RW_DELTA),
        (CONT_HELP_VA,      2, struct.pack("<I", 0x020089F9), struct.pack("<I", 0x020089F9), CONT_HELP_VA - RW_DELTA),
        (TAB0_NGROUPS_VA,   1, struct.pack("<I", 1),          struct.pack("<I", 5),          TAB0_NGROUPS_VA - RW_DELTA),
        (CONT_VIS9_VA,      1, struct.pack("<H", 0),          struct.pack("<H", 1),          CONT_VIS9_VA - RW_DELTA),
    ]
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    # 47 ASLR-relocated appFw-relative pointers:
    #   - 13 Tab 0 G01 child leaf_va (gid=63, "Cinema Lab: Video")
    #   - 14 Tab 0 G02 child leaf_va (gid=65, "Cinema Lab: Tools", incl. Wave 28 raw_stack_c2_v1 0x05AC0618)
    #   - 18 Container 0x008 child leaf_va (strictly <= 18 stock slots!)
    #   - 1 Cont +0x30 inhibit() -> NULL
    #   - 1 Tab 2 G00 Image Quality/Rec Item #1 +0x10 cont_va (0x051e4f78) -> NULL (ZERO leak in Image Quality/Rec!)
    rel_ptrs = []
    for _, _, _, _, _, items_va, children in TAB0_GROUPS:
        for i, (_, _, lva) in enumerate(children):
            slot = items_va + 24 * i + 8
            assert appfw.u64(slot) == 0 and slot not in appfw.relocated
            rel_ptrs.append((slot, slot - RW_DELTA, 0, lva))
    for i, (_, _, lva) in enumerate(CONT_CHILDREN):
        assert i < 18, "Container cid=0x008 MUST NEVER write past stock children[18]!"
        slot = CONT_CHLD_VA + 16 * i + 8
        old_target = appfw.relative[slot]
        assert appfw.u64(slot) == old_target
        rel_ptrs.append((slot, slot - RW_DELTA, old_target, lva))
    rel_ptrs.append((CONT_INHIBIT_VA,   CONT_INHIBIT_VA   - RW_DELTA, appfw.relative[CONT_INHIBIT_VA],   0))
    rel_ptrs.append((TAB2_G00_ITEM1_CV, TAB2_G00_ITEM1_CV - RW_DELTA, appfw.relative[TAB2_G00_ITEM1_CV], 0))

    # 1 PIC code-block pointer: Container 0x008 +0x20 cond()
    pb_ptr = [(CONT_COND_VA, CONT_COND_VA - RW_DELTA, appfw.relative[CONT_COND_VA], 0x40)]

    blk_sha = hashlib.sha256(code).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{PB_DESIGN}.h"
    out = [
        f"/* Generated by build_cinema_lab_v1.py (Wave 51.0): {PB_DESIGN} (ILCE-7CM2 Ver. 2.01, {len(rel_ptrs)} ASLR pointers, Tab0 G01={len(TAB0_G01_CHILDREN)} + G02={len(TAB0_G02_CHILDREN)} + G03={len(TAB0_G03_CHILDREN)} + G04={len(TAB0_G04_CHILDREN)} + Cont008=18, 6-slot runtime labelizer). */",
        f'#define PB_DESIGN "{PB_DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define CLAB_N_RELPTR {len(rel_ptrs)}",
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
    out.append(f"static const volatile struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, ot, no in pb_ptr:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{ot:x}, 0x{no:x} }},")
    out.append("};")
    out.append(f"static const struct clab_rel_ptr clab_rel_ptrs[{len(rel_ptrs)}] = {{")
    for va, foff, old_r, new_r in rel_ptrs:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_r:x}, 0x{new_r:x} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(code)}UL")
    out.append(f"static const u8 pb_block[{len(code)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(code), 16):
        out.append("    " + hx(code[i : i + 16]) + ",")
    out.append("};")
    pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
    print(f"Wrote staged PB header {pb_h} (relptrs={len(rel_ptrs)}, pb_ptr={len(pb_ptr)}, ds={len(pb_ds)}, block={len(code)} B)")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
        "-mno-outline-atomics", "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pb_pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{PB_DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DCLAB_H="{pb_h.as_posix()}"',
                     str(_paths.find_file("cinema_lab_loader.c")), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pb_pins[lv] = (sha, len(raw))

    return pb_pins, pb_s0, pb_ds, pb_ptr, rel_ptrs


def audit_all_collisions(mp_lm_g, mp_lm_w, mp_ld_g, mp_ld_w, pb_s0, pb_ds, pb_ptr, rel_ptrs):
    """Verify ZERO write/guard overlaps between MP & PB parts AND against EVERY peer appFw.so header!"""
    mp_w = set()
    for va, ob, _ in mp_lm_w + mp_ld_w:
        mp_w.update(range(va, va + len(ob)))
    pb_w = set()
    for va, k, ob, _, _ in pb_ds:
        if k != 0:
            pb_w.update(range(va, va + len(ob)))
    for va, _, _, _ in pb_ptr + rel_ptrs:
        pb_w.update(range(va, va + 8))
    assert not (mp_w & pb_w), f"Self overlap between MP and PB parts: {[hex(x) for x in sorted(mp_w & pb_w)[:8]]}"

    ours_write = {b: "cinema_lab_write" for b in (mp_w | pb_w)}
    ours_guard = {}
    for va, gb in mp_lm_g + mp_ld_g:
        for b in range(va, va + len(gb)):
            ours_guard[b] = f"mp_guard@0x{va:x}"
    for va, k, ob, _ in pb_s0:
        if k == 0:
            for b in range(va, va + len(ob)):
                ours_guard[b] = f"pb_guard@0x{va:x}"

    scanned = 0
    seen_files = set()
    collisions = []
    scan_dirs = [HELPER, KIT_HELPER, HELPER_PP, KIT_PP, _paths.WORK_ROOT]
    for pat in ("wave24_*", "wave25_*", "wave26_*", "wave27_*", "wave28_*"):
        for d in sorted(MOD_ROOT.glob(pat)):
            if d.is_dir() and d.name != "wave28_clab_fix":
                scan_dirs.append(d)
    skip_names = {f"expected_mp_{MP_DESIGN}.h", f"expected_pb_{PB_DESIGN}.h"}
    for pdir in scan_dirs:
        if not pdir.is_dir():
            continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            rp = hp.resolve()
            if rp in seen_files or hp.name in skip_names:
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
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((f"{pdir.name}/{hp.name}", f"{arr}(k={kd}) 0x{va:x}+{ln}", ours_write[b]))
                            break
                        if kd != 0 and b in ours_guard:
                            collisions.append((f"{pdir.name}/{hp.name}", f"{arr}(k={kd}) 0x{va:x}+{ln}", ours_guard[b]))
                            break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((f"{pdir.name}/{hp.name}", f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
    assert not collisions, f"COLLISIONS DETECTED: {collisions}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 collisions across {scanned} peer appFw.so headers!")


def run_c2_selftests(all_pins):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for (lv, des), (sha, _) in all_pins.items():
        mod.PINS[(lv, des)] = sha
    mod.install()
    for (lv, des), (sha, _) in sorted(all_pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{des}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({des}): {len(done)}/36 PASS!")


def main():
    for d in (OUT_DIR, OUT_C2, OUT_PP, OUT_H, OUT_DES):
        d.mkdir(parents=True, exist_ok=True)
    print("=== 1. Verify Ver. 2.01 Cinema Lab four-group surfaces (G01=17, G02=18, G03=15, G04=18, Cont008=18) against real firmware ===")
    verify_ver201_truth()

    print("\n=== 2. Compile & run host C unit tests (test_cinema_lab_v1.c) ===")
    with tempfile.TemporaryDirectory() as td_s:
        exe = _paths.host_exe(Path(td_s) / "test_cinema_lab_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), str(_paths.find_file("test_cinema_lab_v1.c")), "-o", str(exe)])
        print(run([str(exe)]).strip())

    print("\n=== 3. Build Part A: cinema_lab_c2_v1 (MP L19/20, 0 B RX cave, 0 .rela.dyn) ===")
    mp_pins, lm_g, lm_w, ld_g, ld_w = build_mp_part()

    print("\n=== 4. Build Part B: cinema_lab_label_c2_v1 (L36/37/38, 88 ASLR pointers + 6-slot PIC labelizer) ===")
    pb_pins, pb_s0, pb_ds, pb_ptr, rel_ptrs = build_pb_part()

    print("\n=== 5. Full Cross-Module Collision Audit (MP + PB vs ALL peer appFw.so headers) ===")
    audit_all_collisions(lm_g, lm_w, ld_g, ld_w, pb_s0, pb_ds, pb_ptr, rel_ptrs)

    meta = {
        "mp_design": MP_DESIGN,
        "pb_design": PB_DESIGN,
        "wave": "54.0",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "nvram_writes": 0,
        "rx_cave_bytes": 0,
        "max_group_items_hard_cap": MAX_GROUP_ITEMS_HARD,
        "max_container_children_hard_cap": MAX_CONT_CHILDREN_HARD,
        "apply_order": [f"L19 {MP_DESIGN}", f"L37 {PB_DESIGN}"],
        "putback_order": [f"L38 {PB_DESIGN}", f"L20 {MP_DESIGN}"],
        "wave151_fixes": {
            "jfine_main12_tile_type": {"va": hex(MAIN_TILE_TYPE_VA), "stock": 8, "new": 1},
            "jfine_main12_val_str_nop": {"va": hex(MAIN_VAL_STR_BR_VA), "stock": "0x54001b60 (b.eq #0x1b59c80)", "new": "0xd503201f (nop)"},
            "image_quality_rec_hide_didx": {"va": hex(TAB2_G00_ITEM1_VA), "stock": hex(8), "new": hex(SKIP_DIDX)},
            "image_quality_rec_hide_cont_va": {"va": hex(TAB2_G00_ITEM1_CV), "stock": hex(CONT_VA), "new": "0x0 (NULL)"},
            "popup_screen_scr7001_1004": {"va": hex(CONT_SCR_VA), "stock": [hex(SCR_STOCK_IQ), hex(SCR_STOCK_IQ)], "new": [hex(SCR_GENERIC_POPUP), hex(SCR_GENERIC_POPUP)]},
        },
        "surfaces": {
            "tab0_n_groups": {"va": hex(TAB0_NGROUPS_VA), "stock": 1, "new": 5},
            "tab0_g01": {"va": hex(TAB0_G01_VA), "gid": TAB0_G01_GID, "title": "Cinema Lab: Video", "n_items": len(TAB0_G01_CHILDREN)},
            "tab0_g02": {"va": hex(TAB0_G02_VA), "gid": TAB0_G02_GID, "title": "Cinema Lab: Tools", "n_items": len(TAB0_G02_CHILDREN)},
            "tab0_g03": {"va": hex(TAB0_G03_VA), "gid": TAB0_G03_GID, "title": "Cinema Lab: Pro Lab", "n_items": len(TAB0_G03_CHILDREN)},
            "tab0_g04": {"va": hex(TAB0_G04_VA), "gid": TAB0_G04_GID, "title": "Cinema Lab: Frontier", "n_items": len(TAB0_G04_CHILDREN)},
            "container_008": {"va": hex(CONT_VA), "icon_id": hex(CONT_ICON_ID), "scr": [hex(SCR_GENERIC_POPUP), hex(SCR_GENERIC_POPUP)], "inhibit_va": hex(CONT_INHIBIT_VA), "vis9_va": hex(CONT_VIS9_VA), "nk": len(CONT_CHILDREN)},
            "fn_slot0": hex(FN_SLOT0_VA),
            "ck_slot0": hex(CK_SLOT0_VA),
            "main_desc23": {"va": hex(DESC23_VA), "stills": [0, 0], "movie": [2, 18]},
        },
        "tab0_g01_children": [{"name": nm, "didx": hex(d), "leaf_va": hex(v)} for nm, d, v in TAB0_G01_CHILDREN],
        "tab0_g02_children": [{"name": nm, "didx": hex(d), "leaf_va": hex(v)} for nm, d, v in TAB0_G02_CHILDREN],
        "tab0_g03_children": [{"name": nm, "didx": hex(d), "leaf_va": hex(v)} for nm, d, v in TAB0_G03_CHILDREN],
        "tab0_g04_children": [{"name": nm, "didx": hex(d), "leaf_va": hex(v)} for nm, d, v in TAB0_G04_CHILDREN],
        "container_008_children": [{"name": nm, "didx": hex(d), "leaf_va": hex(v)} for nm, d, v in CONT_CHILDREN],
        "children": [{"name": nm, "didx": hex(d), "leaf_va": hex(v)} for nm, d, v in CINEMA_LAB_CHILDREN],
    }
    (OUT_DES / f"{MP_DESIGN}.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")

    print("\n=== 6. Run c2_level_run --selftest across all 5 staged Cinema Lab .so files ===")
    all_pins = {}
    for lv, v in mp_pins.items():
        all_pins[(lv, MP_DESIGN)] = v
    for lv, v in pb_pins.items():
        all_pins[(lv, PB_DESIGN)] = v
    run_c2_selftests(all_pins)

    print("\n=== SUMMARY PINS (cinema_lab Wave 54.0) ===")
    for (lv, des), (sha, sz) in sorted(all_pins.items()):
        print(f'    ({lv}, "{des}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
