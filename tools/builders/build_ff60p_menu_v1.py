#!/usr/bin/env python3
r"""
build_ff60p_menu_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check & Stage
                         Wave 16: Live In-Camera Uncropped FF 4K 60p Switcher
                         (`ff60p_menu_c2_v1`, Levels 36/37/38 — 100% RAM-Only, 0 NVRAM, 0 RX cave)
                         for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Menu Placement:
  - Unified Hub : MENU > Tab 0 (My Menu) > Cinema Lab > FF 4K 60p
                  AND Cinema Lab Popup (cid=0x008, Custom Key / Fn / Main 1 & 2)
  - Native Slot : Dead en9=0 donor leaf 0x05aa80b0 (didx=0x441, grp=1076, sid=0x0801,
                  scr0=0x02e1 ENTER-to-commit, scr1=0x00d4 quick picker, st/mv=0101,
                  4 strictly dead-owner rows 4738..4741 @ 0x059e2038..0x059e2317 from dead grp=1424
                  didx=0x59e — leaves live didx=0x443 0x59e41c8 & 0x059c0bd0..0x059c0eb0 100% stock!).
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

STAGE_DIR  = _paths.work_dir("build_ff60p_menu_v1")
LOCAL_TOOLS = Path(__file__).resolve().parent.parent
LOCAL_SRC   = LOCAL_TOOLS / "src"
LOCAL_TESTS = LOCAL_TOOLS / "tests"
MOD_ROOT   = _paths.MOD_ROOT
UX_DIR     = _paths.SRC_DIR
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSC_P    = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
AVCAM_P    = DEV / "nflasha3_unpacked" / "av-cam.bin"


def _find_src(name: str) -> Path:
    return _paths.find_file(name, extra_dirs=(LOCAL_SRC, LOCAL_TESTS))


AV_WIN_BASE = 0x0038F000
AV_WIN_LEN  = 0x00042000
# HEVC 60p/50p 200M->280M profiles whose +0x9e byte is already upgraded to 0x9c by og_multi_file_w15_c2_v1
PRO_BR_HEVC_SKIP_LV = {0x3C581C, 0x3C591C}

KIT_TOOLS  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN     = "ff60p_menu_c2_v1"
MAGIC      = 0x50303646  # 'F60P'
RW_DELTA   = 0x10000
LEAF_BYTES = 0xC0
ROW_BYTES  = 0xB8
DATA_WORDS = 16

LEAF_VA       = 0x05AA80B0
LEAF_MID      = 0x0441
LEAF_GRP      = 1076      # 0x3df8d40[1089] = (grp=1076, didx=1089=0x441)!
STOCK_ROWS_VA = 0x059C0BD0  # Stock rows_ptr shared with LIVE didx=0x443 (0x59E41C8) — MUST STAY 100% UNTOUCHED!
OLD_ROW_GRP   = 1424      # Wave 29: 100%-dead orphan donor leaf 0x5AB4B08 (didx=0x59e, en9=0, 0 tabs, 0 containers)
LEAF_SID      = 0x0801

ALIASES     = [4738, 4739, 4740, 4741]
ROW_BASE_VA = 0x059E2038
ROW_VAS     = {a: ROW_BASE_VA + (a - 4738) * ROW_BYTES for a in ALIASES}
LABELS_TXT  = [
    "Off",
    "FF 60p 16:9",
    "FF 60p 3:2 OG",
    "FF 60p 2.4:1",
]

APPFW_DLSYM            = 0x165E810
APPFW_DLSYM_GOT        = 0x5BC1C10
APPFW_SYSTEM_MODE              = 0x285F040
APPFW_REC_STAT_FN              = 0x285C1E0
APPFW_SHOOT_MODE_FN            = 0x287A4D0
APPFW_UVC_MODE_FN              = 0x288BADC
APPFW_UVC_MODE_OFF             = 0x7EDDBB8
APPFW_MODEL_LOCK_OWNER         = 0x88385F0
APPFW_MODEL_GET_TID_FN         = 0x2E063C0
APPFW_RELEASE_MODEL_MUTEX_FN   = 0x2E06A24
APPFW_RESTRAINT_MODEL_MUTEX_FN = 0x2E07630
APPFW_GET_IMG_REQ_ID_FN        = 0x352D794
APPFW_IMG_SET_STILL_EE_FN      = 0x3546040
APPFW_IMG_SET_MOVIE_EE_FN      = 0x35461E8
APPFW_MPR_EXIT_REC_FN          = 0x357CF94
APPFW_MPR_ENTER_REC_FN         = 0x357CDE0
APPFW_MOV_FMT_FN       = 0x286608C
APPFW_MOV_FMT_BAK_FN   = 0x28660A0
APPFW_FPS_FMT5_FN      = 0x28660DC
APPFW_APSC_FN          = 0x285F180
APPFW_APSC_OFF         = 0x7E5D550
APPFW_APSC_BAK_OFF     = 0x7E5D558
APPFW_PROXY_FN         = 0x2860DC8
APPFW_PROXY_OFF        = 0x7E65C38
APPFW_PROXY_BAK_OFF    = 0x7E65C40
APPFW_PROP_NOTIFY1     = 0x2506FF0
APPFW_PROP_OBSMAP      = 0x5BA9ED0
APPFW_PROP_READY1      = 0x7E4E608
APPFW_PROP_READY2      = 0x7E4E5E8
APPFW_PROP_BUCKETS     = 0x7E4E688
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0

LIBOBJ_INST            = 0x0174F78
LIBOBJ_MKTEXT          = 0x012459C
LIBOBJ_IMPL            = 0x02EC9B8

LIBSC_ALLOC            = 0x0000EDA0
LIBSC_FREE             = 0x0000EFA4
LIBSC_CCACHE           = 0x00013B9C
LIBSC_XFER             = 0x00013D90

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

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.at(va, 8))[0]

    def words(self, va: int, n: int) -> tuple:
        return struct.unpack(f"<{n}I", self.at(va, 4 * n))

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libsc  = Elf64(LIBSC_P)
avcam  = AVCAM_P.read_bytes()


def build_avcam_3mode_table():
    """Build delta-encoded 3-mode av-cam.bin table for all 36 4K 50p/60p profiles + 4 HEVC Proxy + unused 0x38f744 size slot.
       Mode 0 = Stock 2160 (Off / FF 60p 16:9)
       Mode 1 = 3:2 OG 2560 + Wave 21.2 2CORE_ESRAM_SPEED (desc+0x38=2, uc=6/7, core=2, p56=1280)
                + PredMode=3 + 16x non-280M HEVC L6.0 (0xB4) + 18x AVC/SI L6.0 (0x3c)
                + 4x HEVC Proxy compat[4]=6 + 0x38f744=(3840,2560,23)
       Mode 2 = 2.40:1 1600 + stock levels + 0x38f744=(3840,1600,23)
       Strictly verifies 0-byte overlap with og_menu_pool_{ntsc,pal}.h AND og_multi_file_w15_{ntsc,pal}!"""
    prof_by_key = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(avcam):
            break
        k = struct.unpack_from("<I", avcam, poff + 0x20)[0]
        w, _ = struct.unpack_from("<HH", avcam, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    other_keys = set()
    target_descs = []
    for idx in range(700):
        base = 0x39188C + idx * 0x90
        if base + 0x90 > len(avcam):
            break
        w, h = struct.unpack_from("<HH", avcam, base + 0x7E)
        f0, f4, f8 = struct.unpack_from("<III", avcam, base)
        key = struct.unpack_from("<I", avcam, base + 0x28)[0]
        if key == 0:
            continue
        if w == 3840 and h == 2160 and f0 in (0x04, 0x0E, 0x18) and f4 == 0 and f8 in (0, 1):
            target_descs.append((base, f0, f8, key))
        else:
            other_keys.add(key)
    assert len(target_descs) == 36, f"Expected 36 4K 50p/60p descriptors, got {len(target_descs)}"

    # List of (abs_off, m0_bytes, m1_bytes, m2_bytes)
    runs = []
    # Unused size-table row 0x38f740: stock (5760, 3240, 10) -> (3840, 2560, 23) / (3840, 1600, 23)
    s0 = struct.pack("<III", 5760, 3240, 10)
    assert avcam[0x38F744:0x38F750] == s0, "Unexpected stock bytes at 0x38f744!"
    runs.append((0x38F744, s0, struct.pack("<III", 3840, 2560, 23), struct.pack("<III", 3840, 1600, 23)))

    seen_profs = set()
    for base, f0, f8, key in target_descs:
        assert key not in other_keys, f"Key {key} shared with non-50/60p descriptor!"
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        h2160_u16, h2560_u16, h1600_u16 = struct.pack("<H", 2160), struct.pack("<H", 2560), struct.pack("<H", 1600)
        h2160_u32, h2560_u32, h1600_u32 = struct.pack("<I", 2160), struct.pack("<I", 2560), struct.pack("<I", 1600)
        runs.append((base + 0x80, h2160_u16, h2560_u16, h1600_u16))
        runs.append((poff + 0x06, h2160_u16, h2560_u16, h1600_u16))
        runs.append((poff + 0x38, h2160_u32, h2560_u32, h1600_u32))

        # Wave 21.2 CRITICAL IMOLA2 2CORE_ESRAM_SPEED FIX (proven from av-cam.bin 0x21ac4c + DmmCfg.bin + C4208.MP4):
        # Single-core CORE0 ceiling @ 594 MHz is w*h <= 8,847,360 AND w*h*fps <= 530,841,600 px/s.
        # 3840x2560 @ 59.94p = 9,830,400 px & 589.23 MP/s (+11.0% over CORE0!) -> encoder stall/hang on REC!
        # Switching Mode 1 (3:2 OG 2560) to 2CORE_ESRAM_SPEED (desc+0x38=2, uc=6, core=2, prof+0x56=1280=H/2)
        # matches our field-tested 5.7K/6.9K 2CORE profiles & stock 2CORE 4K120p descriptors verbatim!
        u38_s, uc_s = struct.unpack_from("<II", avcam, base + 0x38)
        core_s, esr_s = struct.unpack_from("<HH", avcam, base + 0x78)
        p56_s = struct.unpack_from("<H", avcam, poff + 0x56)[0]
        if f0 in (0x04, 0x0E):
            assert (u38_s, uc_s, core_s, esr_s, p56_s) == (0, 1, 0, 1, 0), (
                f"Unexpected Long-GOP 2CORE fields @ 0x{base:x}: {(u38_s, uc_s, core_s, esr_s, p56_s)}"
            )
            runs.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6), struct.pack("<II", 0, 1)))
            runs.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2), struct.pack("<H", 0)))
            runs.append((poff + 0x56, struct.pack("<H", 0), struct.pack("<H", 1280), struct.pack("<H", 0)))
        elif f0 == 0x18:
            assert p56_s == 1072, f"Unexpected S-I p56={p56_s} @ 0x{poff:x}"
            runs.append((poff + 0x56, struct.pack("<H", 1072), struct.pack("<H", 1280), struct.pack("<H", 800)))
            if core_s == 0:
                # Single-core S-I 50p/60p (idx=160/161: +38=0, uc=3, core=0) -> match stock 2CORE S-I (idx=108/109: +38=2, uc=7, core=2)
                assert (u38_s, uc_s, core_s, esr_s) == (0, 3, 0, 0), (
                    f"Unexpected S-I 1CORE fields @ 0x{base:x}: {(u38_s, uc_s, core_s, esr_s)}"
                )
                runs.append((base + 0x38, struct.pack("<II", 0, 3), struct.pack("<II", 2, 7), struct.pack("<II", 0, 3)))
                runs.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2), struct.pack("<H", 0)))
            else:
                assert (u38_s, uc_s, core_s, esr_s) == (2, 7, 2, 0), (
                    f"Unexpected S-I 2CORE fields @ 0x{base:x}: {(u38_s, uc_s, core_s, esr_s)}"
                )
        if f0 == 0x0E:
            runs.append((poff + 0x8C, h2160_u16, h2560_u16, h1600_u16))
            # Wave 20.3 CRITICAL IMOLA2 VCD FIX (proven from 212757Z klog PC=av-cam+0x267b2c & vcd_firmware_imola2.bin):
            # Stock 50p/60p HEVC uses PredMode=4 (6 LD frame buffers -> 3840x2560 4:2:2 10b requires LD=0x03848000 = 59.02 MB,
            # overflowing 0x474 FrmBuf LD 0x03070000 = 50.79 MB by +8.22 MB -> dyn_pool_mng error 0x2000 -> iml_ch=0xFF -> NULL deref on REC!).
            # Downgrading Mode 1 (3:2 OG 2560) to PredMode=3 (4 LD buffers, identical to 24p/25p/30p/5.7K/8K HEVC & 50p/60p AVC)
            # drops LD to 0x0258a000 in 2CORE (39.36 MB <= 50.79 MB, 11.43 MB headroom!) and keeps CreateCh.PredMode == EncConfig.M == 3
            # (cmd_check_depend_param.cxx 0x19697c PASS, N=60/48 >= 3 PASS, (N-1)%M == 2 exact match to stock 24p HEVC!).
            assert avcam[base + 0x85] == 4, f"Unexpected HEVC CreateCh PredMode {avcam[base + 0x85]} @ 0x{base:x}"
            assert avcam[poff + 0x91] == 4, f"Unexpected HEVC poff+0x91 {avcam[poff + 0x91]} @ 0x{poff:x}"
            assert avcam[poff + 0x97] == 4, f"Unexpected HEVC EncConfig.M {avcam[poff + 0x97]} @ 0x{poff:x}"
            n_val, idr_val = struct.unpack_from("<HH", avcam, poff + 0x98)
            assert n_val in (48, 60) and idr_val == n_val and (n_val % 3) == 0, f"Unexpected HEVC GOP N={n_val} IDR={idr_val} @ 0x{poff:x}"
            # CRITICAL Imola2 HEVC PredMode=3/M=3 parity fix (verified across all 222 stock HEVC profiles):
            # 107/107 stock PredMode=4 (M=4) profiles set PF+0xc8=0x80 (dyadic hierarchical B-frame pyramid,
            # requiring M=4) and PF+0xcc=0x01; 115/115 stock PredMode=3 (M=3) profiles set PF+0xc8=0x00 and
            # PF+0xcc=0x00. Clear both in Mode 1 (3:2 OG) so Imola2 never receives M=3 with pyramid flag 0x80!
            assert avcam[poff + 0xC8] == 0x80, f"Unexpected HEVC GopStrFlags 0x{avcam[poff + 0xC8]:02x} @ 0x{poff:x}"
            assert avcam[poff + 0xCC] == 0x01, f"Unexpected HEVC poff+0xcc 0x{avcam[poff + 0xCC]:02x} @ 0x{poff:x}"
            # Wave 42 CRITICAL IMOLA2 VCD MultiBuf FIX (User Reports #39 & #50: 3:2 OG XAVC HS 4K Movie-REC freeze!):
            # Proven from vcd_firmware_imola2.bin (0x800663f4 + 0x800671d8) + DmmCfg.bin (0x0477 = 0x00d90000 = 13.56 MiB):
            # PredMode=3 (n_mb=n_mv=11) at 3840x2560 HEVC requires MultiBuf = 0x00e98000 (10b, +1.02 MiB OVERFLOW!) /
            # 0x01038000 (8b, +2.66 MiB OVERFLOW!) -> dyn_pool_mng err 0x3000 -> iml_ch=0xFF -> Movie-REC freeze!
            # Downgrading to PredMode=1 / poff+0x91=1 / M=1 (matching stock Sony 4K 60p PredMode=1 HEVC 0x3cf01c..0x3cf51c
            # bit-for-bit; n_mb=n_mv=7) drops MultiBuf to 0x00950000 (10b, +4.25 MiB headroom!) / 0x00a58000 (8b, +3.22 MiB)!
            runs.append((base + 0x85, b"\x04", b"\x01", b"\x04"))
            runs.append((poff + 0x91, b"\x04", b"\x01", b"\x04"))
            runs.append((poff + 0x97, b"\x04", b"\x01", b"\x04"))
            runs.append((poff + 0xC8, b"\x80", b"\x00", b"\x80"))
            runs.append((poff + 0xCC, b"\x01", b"\x00", b"\x01"))
            # Wave 21.2 HEVC Level 6.0 (0xB4): 3840x2560 (9.83M px, 589.23 MP/s) exceeds HEVC L5.2 (MaxLumaPS=8.91M, MaxLumaSR=534.77M).
            # Stock av-cam.bin 8K profiles use 0xB4 (Level 6.0: MaxLumaPS=35.65M, MaxLumaSR=1,069.5M).
            # The 2 Pro-BR profiles (0x3c581c & 0x3c591c) are conditionally upgraded to 0xB4 at runtime in ff60p_menu_block.c (0-byte static overlap!).
            if poff not in PRO_BR_HEVC_SKIP_LV:
                lv = avcam[poff + 0x9E]
                assert lv == 0x99, f"Unexpected HEVC level 0x{lv:x} @ 0x{poff:x}"
                runs.append((poff + 0x9E, b"\x99", b"\xb4", b"\x99"))
        else:
            runs.append((poff + 0x90, h2160_u16, h2560_u16, h1600_u16))
            # Wave 21.1 CRITICAL AVC/S-I LEVEL 6.0 FIX (proven from CT6_20261222T155024Z movie_fmt=6 XAVC S 4K):
            # 3840x2560 @ 59.94p = 2,304,000 MB/s (38,400 MBs/frame) exceeds H.264 Level 5.2 (0x34: MaxMBPS 2,073,600,
            # MaxFS 36,864) by +11.1%. Sony's own stock 4K 120p AVC (0x3b291c) uses Level 6.0 (0x3c: MaxMBPS 4,177,920,
            # MaxFS 139,264). Upgrade all 18 AVC/S-I 50p/60p profiles to 0x3c in Mode 1 (3:2 OG), keeping 0x34 in M0/M2!
            avc_lv = avcam[poff + 0xA7]
            assert avc_lv == 0x34, f"Unexpected AVC/S-I level 0x{avc_lv:x} @ 0x{poff:x}"
            runs.append((poff + 0xA7, b"\x34", b"\x3c", b"\x34"))

    # Wave 21.2 HEVC Proxy 50p/60p 2CORE_ESRAM_SPEED compat (idx 651, 653, 661, 663):
    # AVC Proxy (idx 354/356/364/366) already lists uc=6 at compat[0], whereas HEVC Proxy lists (1,0,3,2,10,10,10,256).
    # Patch compat[4] (+0x50) 10 -> 6 in Mode 1 so simultaneous HEVC Proxy + 2CORE 3:2 OG 60p never rejects!
    for pidx in (651, 653, 661, 663):
        pbase = 0x39188C + pidx * 0x90
        pf0, pf4, pf8 = struct.unpack_from("<III", avcam, pbase)
        puc = struct.unpack_from("<I", avcam, pbase + 0x3C)[0]
        pcomp = struct.unpack_from("<8I", avcam, pbase + 0x40)
        assert pf0 == 0x13 and pf4 == 0 and pf8 in (0, 1) and puc == 5 and pcomp == (1, 0, 3, 2, 10, 10, 10, 256), (
            f"Unexpected HEVC Proxy idx={pidx} @ 0x{pbase:x}: f=({pf0},{pf4},{pf8}) uc={puc} compat={pcomp}"
        )
        runs.append((pbase + 0x50, struct.pack("<I", 10), struct.pack("<I", 6), struct.pack("<I", 10)))

    # Build-time IMOLA2 VCD dyn_pool_mng, CORE0 ceiling, stripe-split & level invariant proof on ALL 36 50p/60p profiles x 3 modes!
    def _vcd_ld_bytes(w: int, h: int, chroma: int, pred: int, use_core: int) -> int:
        # Exact bit-for-bit port of vcd_firmware_imola2.bin 0x6674c + 0x66640 + 0x669d8 (0x66a10) + 0x671a4:
        # LD is IMOLA2's 1:2 compressed local-decode frame pool (0x474 limit = 0x03070000 = 50,790,400 B).
        # Dual-core (use_core == 2) adds +0x2000 alignment/stripe overhead.
        if pred == 0:
            return 0  # All-Intra (XAVC S-I) uses 0 LD reference frames
        fp = 3 if pred == 4 else 2
        mb_w = (w + 15) // 16
        mb_h = (h + 15) // 16
        mb_area = ((mb_w + 3) & ~3) * mb_h * 256
        y_ld = ((mb_area >> 1) + 0x1ff) & ~0x1ff
        c_ld = y_ld if chroma == 1 else (((mb_area >> 2) + 0x1ff) & ~0x1ff)
        return 2 * fp * (y_ld + c_ld) + 0x8000 + (0x2000 if use_core == 2 else 0)

    def _vcd_multibuf_bytes(w: int, h: int, is_hevc: int, is_intra: int, pred: int, is_8bit: int) -> int:
        # Exact bit-for-bit port of vcd_firmware_imola2.bin 0x800663f4 + 0x800671d8 (DMM 0x0477 cap = 0x00d90000 = 13.56 MiB):
        mb_w, mb_h = (w + 15) >> 4, (h + 15) >> 4
        nt = ((mb_w + 3) >> 2) * ((mb_h + 3) >> 2)
        if is_intra:
            n_mb, fp = 2, 1
        elif pred == 1:
            n_mb, fp = 7, 2
        else:
            n_mb, fp = 11, 2
        s3 = (nt << 9) if is_hevc else (nt << 8)
        s1 = (nt << 7) if is_8bit else (nt << 6)
        return ((s3 * n_mb + s1 * n_mb + (mb_h << 8) * fp) + 0x7fff) & ~0x7fff

    assert _vcd_ld_bytes(3840, 2560, 1, 4, 0) == 0x03848000 > 0x03070000, "Regression proof failed: PredMode=4 3840x2560 4:2:2 MUST be 0x03848000!"
    assert _vcd_ld_bytes(3840, 2560, 1, 1, 2) == 0x0258A000 <= 0x03070000, "Fix proof failed: 2CORE PredMode=1 3840x2560 4:2:2 MUST be 0x0258a000!"
    assert _vcd_multibuf_bytes(3840, 2560, 1, 0, 3, 0) == 0x00E98000 > 0x00D90000, "Regression proof failed: HEVC PredMode=3 10b MultiBuf MUST overflow 0x00d90000!"
    assert _vcd_multibuf_bytes(3840, 2560, 1, 0, 1, 0) == 0x00950000 <= 0x00D90000, "Fix proof failed: HEVC PredMode=1 10b MultiBuf MUST be 0x00950000!"
    assert _vcd_multibuf_bytes(3840, 2560, 1, 0, 1, 1) == 0x00A58000 <= 0x00D90000, "Fix proof failed: HEVC PredMode=1 8b MultiBuf MUST be 0x00a58000!"
    for base, f0, f8, key in target_descs:
        poff = prof_by_key[key]
        chr_f = avcam[base + 0x82]
        stock_core = struct.unpack_from("<H", avcam, base + 0x78)[0]
        fps_m = 60 if f8 == 0 else 50
        for mi, h_m in ((0, 2160), (1, 2560), (2, 1600)):
            core_m = 2 if mi == 1 else stock_core
            pred_m = (1 if (f0 == 0x0E and mi == 1) else avcam[base + 0x85])
            m_cfg  = (1 if (f0 == 0x0E and mi == 1) else avcam[poff + 0x97])
            # Single-core CORE0 silicon ceiling check (av-cam.bin:0x21ac4c): <= 8,847,360 px & <= 530,841,600 px/s!
            if core_m == 0:
                assert 3840 * h_m <= 8_847_360 and 3840 * h_m * fps_m <= 530_841_600, (
                    f"CORE0 overflow @ 0x{base:x} mode {mi}: {3840*h_m} px, {3840*h_m*fps_m} px/s"
                )
            else:
                # Dual-core stripe check (vcd_firmware_imola2.bin:0x196c00): 32-px aligned for HEVC (16-px for stock AVC S-I 1072) & abs(v_size_part - H/2) <= 16
                p56_m = 1280 if mi == 1 else (800 if (f0 == 0x18 and mi == 2) else struct.unpack_from("<H", avcam, poff + 0x56)[0])
                align_mask = 0x1F if (f0 == 0x0E or mi == 1) else 0x0F
                assert (p56_m & align_mask) == 0 and abs(p56_m - (h_m // 2)) <= 16, (
                    f"2CORE stripe mismatch @ 0x{poff:x} mode {mi}: p56={p56_m}, H/2={h_m//2}"
                )
            if f0 == 0x0E:
                assert m_cfg <= pred_m, f"VCD 0x19697c violation: EncConfig.M={m_cfg} > CreateCh.PredMode={pred_m} @ 0x{base:x}"
                hevc_lv_m = 0xB4 if mi == 1 else avcam[poff + 0x9E]
                # ITU-T H.265 Table A.9: L5.1 (0x99=153): 8.91M px / 534.77M px/s; L5.2 (0x9c=156): 8.91M / 1.07G; L6.0 (0xB4=180): 35.65M / 4.28G
                max_ps = 35_651_584 if hevc_lv_m >= 0xB4 else 8_912_896
                max_sr = 4_278_190_080 if hevc_lv_m >= 0xB4 else (1_069_547_520 if hevc_lv_m >= 0x9C else 534_773_760)
                assert 3840 * h_m <= max_ps and (3840 * h_m * fps_m) <= max_sr, (
                    f"HEVC level 0x{hevc_lv_m:x} overflow @ 0x{poff:x} mode {mi}"
                )
            else:
                avc_lv_m = 0x3C if mi == 1 else avcam[poff + 0xA7]
                mbs_frame = (3840 // 16) * (h_m // 16)
                mbs_sec = mbs_frame * fps_m
                max_fs = 139264 if avc_lv_m >= 0x3C else 36864
                max_mbps = 4177920 if avc_lv_m >= 0x3C else 2073600
                assert mbs_frame <= max_fs and mbs_sec <= max_mbps, (
                    f"AVC level 0x{avc_lv_m:x} overflow @ 0x{poff:x} mode {mi}: {mbs_frame} MBs, {mbs_sec} MB/s"
                )
            ld_est = _vcd_ld_bytes(3840, h_m, chr_f, pred_m, core_m)
            assert ld_est <= 0x03070000, f"VCD LD overflow: row 0x{base:x} mode {mi} H={h_m} pred={pred_m} core={core_m} LD=0x{ld_est:x} > 0x03070000!"
            mb_est = _vcd_multibuf_bytes(3840, h_m, 1 if f0 == 0x0E else 0, 1 if f0 == 0x18 else 0, pred_m, 1)
            if mi == 1:
                assert mb_est <= 0x00D90000, f"VCD MultiBuf overflow: row 0x{base:x} mode {mi} H={h_m} pred={pred_m} MB=0x{mb_est:x} > 0x00d90000!"

    runs.sort(key=lambda x: x[0])
    ours_bytes = set()
    for off, m0, m1, m2 in runs:
        assert len(m0) == len(m1) == len(m2) and 1 <= len(m0) <= 16
        assert AV_WIN_BASE <= off and off + len(m0) <= AV_WIN_BASE + AV_WIN_LEN
        assert avcam[off : off + len(m0)] == m0, f"Stock mismatch @ 0x{off:x}"
        for b in range(off, off + len(m0)):
            assert b not in ours_bytes, f"Duplicate av-cam byte @ 0x{b:x}"
            ours_bytes.add(b)

    # Disjointness audit vs og_menu_pool_{ntsc,pal}.h AND expected_mp_og_multi_file_w15_{ntsc,pal}!
    for fn in ("og_menu_pool_ntsc.h", "og_menu_pool_pal.h"):
        p = _paths.find_file(fn)
        if p.exists():
            txt = p.read_text(encoding="utf-8")
            m = re.search(r"static const u8 OG_AV_TBL\[\d+\]\s*=\s*\{(.*?)\};", txt, re.S)
            raw = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", m.group(1)))
            pos = cur = 0
            og_b = set()
            while pos + 3 <= len(raw):
                delta = raw[pos] | (raw[pos + 1] << 8)
                ln = raw[pos + 2]
                pos += 3
                if ln == 0:
                    break
                cur += delta
                for x in range(AV_WIN_BASE + cur, AV_WIN_BASE + cur + ln):
                    og_b.add(x)
                pos += 6 * ln
            assert not (ours_bytes & og_b), f"av-cam overlap with {fn}: {[hex(x) for x in sorted(ours_bytes & og_b)[:8]]}"
    for fn in ("expected_mp_og_multi_file_w15_c2_v1.h", "expected_mp_og_multi_file_pal_w15_c2_v1.h"):
        for p in (_paths.work_dir("build_mode_a_and_og_w15") / fn, HELPER / fn):
            if p.exists():
                txt = p.read_text(encoding="utf-8")
                m = re.search(r"static const struct mp_site mp_av\[\]\s*=\s*\{(.*?)\};", txt, re.S)
                mp_b = set()
                for mm in re.finditer(r"\{\s*(0x[0-9a-fA-F]+),\s*(\d+),\s*(\d+),", m.group(1)):
                    o, l = int(mm.group(1), 16), int(mm.group(2))
                    for x in range(o, o + l):
                        mp_b.add(x)
                assert not (ours_bytes & mp_b), f"av-cam overlap with {p}: {[hex(x) for x in sorted(ours_bytes & mp_b)[:8]]}"

    # Delta-encode into compact FF60_AV_TBL
    tbl = bytearray()
    prev_rel = 0
    for off, m0, m1, m2 in runs:
        rel = off - AV_WIN_BASE
        delta = rel - prev_rel
        assert 0 <= delta <= 0xFFFF, f"Delta overflow: {delta} @ 0x{off:x}"
        tbl += struct.pack("<HB", delta, len(m0))
        tbl += m0 + m1 + m2
        prev_rel = rel
    tbl += b"\x00\x00\x00"

    guards = [
        (0x38F760, avcam[0x38F760:0x38F770]),
        (0x39180C, avcam[0x39180C:0x39181C]),
        (0x3C691C, avcam[0x3C691C:0x3C692C]),
    ]
    for goff, gb in guards:
        assert not (ours_bytes & set(range(goff, goff + len(gb))))
    print(f"  av-cam 3-mode table BUILT & DISJOINT: {len(runs)} runs, {len(ours_bytes)} unique bytes, {len(tbl)} B packed (0 overlap vs og_menu & og_multi_file_w15!)")
    return guards, bytes(tbl)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str: return ", ".join(f"0x{w:08x}u" for w in ws)


def build_pool_header(path: Path):
    av_guards, av_tbl = build_avcam_3mode_table()
    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "FF 4K 60p"),
    ]
    for a, nm in zip(ALIASES, LABELS_TXT):
        rva = ROW_VAS[a]
        # Row +0x08 = display text id, +0x10 = short/help text id (check non-0xffffffff)
        ea = appfw.u32(rva + 0x08)
        eb = appfw.u32(rva + 0x10)
        vb = (rva + 0x10) if eb != 0xFFFFFFFF else 0
        labels.append((rva + 0x08, vb, ea, eb if vb else 0, nm))

    lines = [
        "/* Auto-generated by build_ff60p_menu_v1.py - Ver. 2.01 prologues, label slots & 3-mode av-cam.bin table. */",
        f"#define FF60_LEAF_SID          0x{LEAF_SID:x}u",
        f"#define FF60_NLABELS           {len(labels)}u",
        f"#define FF60_AV_NGUARDS        {len(av_guards)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE              0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_REC_STAT_FN              0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_SHOOT_MODE_FN            0x{APPFW_SHOOT_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_FN              0x{APPFW_UVC_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_OFF             0x{APPFW_UVC_MODE_OFF:x}UL",
        f"#define APPFW_MODEL_LOCK_OWNER         0x{APPFW_MODEL_LOCK_OWNER:x}UL",
        f"#define APPFW_MODEL_GET_TID_FN         0x{APPFW_MODEL_GET_TID_FN:x}UL",
        f"#define APPFW_RELEASE_MODEL_MUTEX_FN   0x{APPFW_RELEASE_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_RESTRAINT_MODEL_MUTEX_FN 0x{APPFW_RESTRAINT_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_GET_IMG_REQ_ID_FN        0x{APPFW_GET_IMG_REQ_ID_FN:x}UL",
        f"#define APPFW_IMG_SET_STILL_EE_FN      0x{APPFW_IMG_SET_STILL_EE_FN:x}UL",
        f"#define APPFW_IMG_SET_MOVIE_EE_FN      0x{APPFW_IMG_SET_MOVIE_EE_FN:x}UL",
        f"#define APPFW_MPR_EXIT_REC_FN          0x{APPFW_MPR_EXIT_REC_FN:x}UL",
        f"#define APPFW_MPR_ENTER_REC_FN         0x{APPFW_MPR_ENTER_REC_FN:x}UL",
        f"#define APPFW_MOV_FMT_FN       0x{APPFW_MOV_FMT_FN:x}UL",
        f"#define APPFW_MOV_FMT_BAK_FN   0x{APPFW_MOV_FMT_BAK_FN:x}UL",
        f"#define APPFW_FPS_FMT5_FN      0x{APPFW_FPS_FMT5_FN:x}UL",
        f"#define APPFW_APSC_FN          0x{APPFW_APSC_FN:x}UL",
        f"#define APPFW_APSC_OFF         0x{APPFW_APSC_OFF:x}UL",
        f"#define APPFW_APSC_BAK_OFF     0x{APPFW_APSC_BAK_OFF:x}UL",
        f"#define APPFW_PROXY_FN         0x{APPFW_PROXY_FN:x}UL",
        f"#define APPFW_PROXY_OFF        0x{APPFW_PROXY_OFF:x}UL",
        f"#define APPFW_PROXY_BAK_OFF    0x{APPFW_PROXY_BAK_OFF:x}UL",
        f"#define APPFW_PROP_NOTIFY1     0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_OBSMAP      0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1      0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2      0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS     0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC            0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE             0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE           0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER             0x{LIBSC_XFER:x}UL",
        f"static const u32 FF60_ALIASES[4]    = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[2]       = {{ {fmt_u32(appfw.words(APPFW_SYSTEM_MODE, 2))} }};",
        f"static const u32 G_RECSTAT[2]       = {{ {fmt_u32(appfw.words(APPFW_REC_STAT_FN, 2))} }};",
        f"static const u32 G_SHOOTMODE[2]     = {{ {fmt_u32(appfw.words(APPFW_SHOOT_MODE_FN, 2))} }};",
        f"static const u32 G_UVC_MODE[5]      = {{ {fmt_u32(appfw.words(APPFW_UVC_MODE_FN, 5))} }};",
        f"static const u32 G_GET_TID[2]       = {{ {fmt_u32(appfw.words(APPFW_MODEL_GET_TID_FN, 2))} }};",
        f"static const u32 G_REL_MMUTEX[2]    = {{ {fmt_u32(appfw.words(APPFW_RELEASE_MODEL_MUTEX_FN, 2))} }};",
        f"static const u32 G_RES_MMUTEX[2]    = {{ {fmt_u32(appfw.words(APPFW_RESTRAINT_MODEL_MUTEX_FN, 2))} }};",
        f"static const u32 G_GET_REQ_ID[2]    = {{ {fmt_u32(appfw.words(APPFW_GET_IMG_REQ_ID_FN, 2))} }};",
        f"static const u32 G_SET_STILL_EE[2]  = {{ {fmt_u32(appfw.words(APPFW_IMG_SET_STILL_EE_FN, 2))} }};",
        f"static const u32 G_SET_MOVIE_EE[2]  = {{ {fmt_u32(appfw.words(APPFW_IMG_SET_MOVIE_EE_FN, 2))} }};",
        f"static const u32 G_MPR_EXIT_REC[2]  = {{ {fmt_u32(appfw.words(APPFW_MPR_EXIT_REC_FN, 2))} }};",
        f"static const u32 G_MPR_ENTER_REC[2] = {{ {fmt_u32(appfw.words(APPFW_MPR_ENTER_REC_FN, 2))} }};",
        f"static const u32 G_MOV_FMT[5]       = {{ {fmt_u32(appfw.words(APPFW_MOV_FMT_FN, 5))} }};",
        f"static const u32 G_MOV_FMT_BAK[5]   = {{ {fmt_u32(appfw.words(APPFW_MOV_FMT_BAK_FN, 5))} }};",
        f"static const u32 G_FPS_FMT5[5]      = {{ {fmt_u32(appfw.words(APPFW_FPS_FMT5_FN, 5))} }};",
        f"static const u32 G_APSC[5]          = {{ {fmt_u32(appfw.words(APPFW_APSC_FN, 5))} }};",
        f"static const u32 G_PROXY[5]         = {{ {fmt_u32(appfw.words(APPFW_PROXY_FN, 5))} }};",
        f"static const u32 G_PROP1[4]         = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4]  = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]      = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]       = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]     = {{ {fmt_u32(libsc.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_XFER[4]       = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
        f"static const struct ff60_label_slot FF60_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 16, f"Label too long: {txt}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    lines.append(f"static const struct ff60_av_guard FF60_AV_GUARDS[{len(av_guards)}] = {{")
    for goff, gb in av_guards:
        lines.append(f"    {{ 0x{goff:x}u, {len(gb)}u, {{0,0,0}}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    lines.append(f"static const u8 FF60_AV_TBL[{len(av_tbl)}] = {{")
    for i in range(0, len(av_tbl), 16):
        lines.append("    " + hx(av_tbl[i : i + 16]) + ",")
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    # 1. Verify master didx -> leaf & grp -> didx uniqueness
    m_off = 0x51C1858 + next(
        i for i in range((0x51C7168 - 0x51C1858) // 16)
        if struct.unpack_from("<Q", appfw.at(0x51C1858 + i * 16, 8))[0] == LEAF_MID
    ) * 16
    assert appfw.u64(m_off) == LEAF_MID and appfw.relative[m_off + 8] == LEAF_VA
    grp_pair = struct.unpack_from("<II", appfw.at(0x3DF8D40 + LEAF_MID * 8, 8))
    assert grp_pair == (LEAF_GRP, LEAF_MID), f"0x3df8d40[{LEAF_MID}]={grp_pair}"

    # 2. Verify leaf 0x05aa80b0 stock layout
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"  # ALREADY Stills=1, Movie=1!
    assert appfw.u16(LEAF_VA + 0x3E) == 0              # Dead donor en9 == 0!
    assert appfw.u32(LEAF_VA + 0x54) == 5              # Stock 5 options -> patch to 4!
    assert appfw.relative[LEAF_VA + 0x58] == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert struct.unpack("<Q", appfw.at(LEAF_VA + 0xA0, 8))[0] == 0 and (LEAF_VA + 0xA0) not in appfw.relocated

    # 2b. Wave 29 Build-Time Anti-Leak Proof: verify group_array, option_index, and 100%-dead ownership
    #     across ALL 1,425 leaves (0x51C1858) & ALL 112 containers (0x51DF1C8)!
    grp_map = {}
    for k in range(5424):
        a_k, g_k = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a_k in ALIASES:
            grp_map[a_k] = g_k
    assert grp_map == {a: OLD_ROW_GRP for a in ALIASES}, f"Unexpected grp_map={grp_map}"
    for k in range(5424):
        a_k, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a_k in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a_k]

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
        assert owners, f"Row alias {a} ({hex(rva)}) has no leaf owner!"
        for ldidx, lva, len9 in owners:
            assert len9 == 0, f"LIVE-LEAF ROW LEAK: alias {a} ({hex(rva)}) owned by LIVE leaf {hex(ldidx)} ({hex(lva)}, en9={len9})!"
            for cid, c_en9 in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0, f"LIVE-CONTAINER LEAK: alias {a} owner {hex(lva)} in live container {hex(cid)}!"
        assert not (0x059C0BD0 <= rva < 0x059C0EB0), f"Forbidden shared didx=0x443 row VA {hex(rva)}!"
    print("  Wave 29 Anti-Leak Build Proof PASSED: all 4 rows 4738..4741 are 100% dead-owner (leaf_en9==0, cont_en9==0); 0x59C0BD0..0x59C0EB0 untouched!")

    # 3. Verify & patch 4 dead-owner rows 4738..4741 (en9 0->1, normalize idx60=0..3 & sid64=LEAF_SID 0x0801!)
    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    row_plan = []
    for idx, a in enumerate(ALIASES):
        r = rows[a]
        assert appfw.in_relro(ROW_VAS[a], ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert r[0x1C] == 1 and r[0x1D] == 1, f"row {a} must have st/mv=(1,1), got ({r[0x1C]},{r[0x1D]})"
        assert struct.unpack_from("<II", r, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF), f"row {a} not iconless!"
        cur_en9 = struct.unpack_from("<H", r, 0x32)[0]
        assert cur_en9 == 0, f"row {a} unexpected en9={cur_en9}"
        row_plan.append((a, 0x32, struct.pack("<H", 1)))
        row_plan.append((a, 0x60, struct.pack("<II", idx, LEAF_SID)))

    row_sites = []
    for a, off, new_b in row_plan:
        va = ROW_VAS[a] + off
        old_b = bytes(rows[a][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b))))
        rows[a][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # 4. Label slots (kind=2)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            if va == 0:
                continue
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # 5. Leaf sites: nopts 5->4 (+0x54), scr1 0x04b7->0x00d4 (+0x24), en9 0->1 (+0x3e LAST!)
    leaf_sites = [
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4), LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", 4),          LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),          LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # 5b. Wave 19 F-09: Unlink FF 4K 60p donor leaf (didx=0x441 -> 0x5aa80b0) from its 3 live
    #     Setup > USB parent containers (0x30b, 0x43d, 0x444) where it is the LAST child (child[3], n=4 -> 3)!
    usb_containers = [
        (0x05A53F70, 0x30B, "Setup > USB container 0x30b"),
        (0x05A6D9D8, 0x43D, "Setup > USB container 0x43d"),
        (0x05A462A8, 0x444, "Setup > USB Power Supply 0x444"),
    ]
    usb_guards = []
    usb_sites = []
    for cva, cid, desc in usb_containers:
        assert appfw.in_relro(cva, 0xB8), f"{desc}: not in RELRO"
        assert appfw.u32(cva + 0x60) == 4, f"{desc}: expected n_children=4, got {appfw.u32(cva + 0x60)}"
        assert appfw.u32(cva + 0xA0) == LEAF_MID, f"{desc}: expected child[3].didx=0x441, got {hex(appfw.u32(cva + 0xA0))}"
        assert appfw.relative[cva + 0xA8] == LEAF_VA, f"{desc}: expected child[3].ptr=0x5aa80b0"
        assert not (appfw.relocated & set(range(cva + 0x60, cva + 0x64)))
        assert not (appfw.relocated & set(range(cva, cva + 16)))
        usb_guards.append((cva, 0, appfw.at(cva, 16), b"", cva - RW_DELTA))
        usb_sites.append((cva + 0x60, 1, struct.pack("<I", 4), struct.pack("<I", 3), cva + 0x60 - RW_DELTA))

    # 6. Data guards
    guards_d = [(ROW_VAS[a], 0, appfw.at(ROW_VAS[a], 8), b"", ROW_VAS[a] - RW_DELTA) for a in ALIASES]
    guards_d.extend(usb_guards)
    guards_d.extend([
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ])
    guards_d.sort(key=lambda x: x[0])

    pb_ds = guards_d + row_sites + label_sites + usb_sites + leaf_sites

    # 7. seg0 guard only (0 bytes written to r-xp / .rodata!)
    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

    # 8. R_AARCH64_RELATIVE pointer slots (6 leaf ptrs + 4 row cond ptrs + 4 row avail ptrs = 14 ptrs)
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for a in ALIASES:
        ptr_specs.append((ROW_VAS[a] + 0x58, "cond"))
        ptr_specs.append((ROW_VAS[a] + 0x98, "avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = [(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs]
    spans.sort()
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"

    # 9. RB-tree 0x7602f70 option->grp rebind (1424 -> 1076 so ENTER commit resolves to didx=0x441!)
    pb_trees = [(0x7602F70, a, OLD_ROW_GRP, LEAF_GRP) for a in ALIASES]
    block_rows = [bytes(rows[a]) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows


def audit_isa_and_nvram(code: bytes, base_va: int, label: str, forbid_adrp: bool, forbid_fp_simd: bool = True):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words!"
    fp_re = re.compile(r"\b[vqdshb]([0-9]|[12][0-9]|3[01])\b")
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}")
        if forbid_fp_simd and fp_re.search(ins.op_str):
            raise AssertionError(f"{label}: forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}")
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


def compile_pic_block(pool_h: Path, block_rows: list):
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_p = td / "blk.ld"
        ld_p.write_text("""
SECTIONS {
    . = 0x0;
    .text : {
        KEEP(*(.text.0hdr))
        . = 0x40;
        KEEP(*(.text.1avail))
        . = ALIGN(0x40);
        KEEP(*(.text.2get))
        . = ALIGN(0x40);
        KEEP(*(.text.3set))
        . = ALIGN(0x40);
        KEEP(*(.text.4commit))
        . = ALIGN(0x40);
        KEEP(*(.text.5cond))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
""", encoding="ascii")
        obj_p = td / "blk.o"
        elf_p = td / "blk.elf"
        bin_p = td / "blk.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
             "-Xclang", "-target-feature", "-Xclang", "-neon",
             "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
             "-mgeneral-regs-only", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-tree-vectorize", "-fPIC", "-mcmodel=tiny",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(LOCAL_SRC), "-I", str(_paths.SRC_DIR), "-I", str(UX_DIR),
             "-c", str(_find_src("ff60p_menu_block.c")), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {"ff60_avail", "ff60_get", "ff60_set", "ff60_commit", "ff60_cond", "__rodata_start"}
        syms, sym_sizes = {}, {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", eb, sh)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm in (".data", ".bss", ".got", ".got.plt", ".rela.dyn", ".rela.plt"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want:
                        syms[snm] = st_val
                        sym_sizes[snm] = st_size
        assert want <= set(syms) and syms["ff60_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0, gsz = syms["ff60_get"], sym_sizes["ff60_get"]
        bad_get = [f"{i.mnemonic} {i.op_str}" for i in md.disasm(code[g0:g0+gsz], g0) if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"ff60_get must be lock-free: {bad_get}"
        audit_isa_and_nvram(code[0x40:ro_s], 0x40, "ff60p_menu PIC .text", forbid_adrp=True)
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 NVRAM, lock-free ff60_get ({gsz} B), code=0x40..0x{ro_s:x}, total={len(code)} B")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r
        struct.pack_into(
            "<7I", img, 0x18,
            syms["ff60_avail"], syms["ff60_get"], syms["ff60_set"], syms["ff60_commit"],
            rows_off, len(block_rows), syms["ff60_cond"],
        )
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    assert (b"Backup_" + b"write") not in raw and (b"LICENSE_" + b"TYPE_") not in raw, f"Forbidden NVRAM/LICENSE token in {so_path.name}!"
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        ph = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if ph[0] == 2:
            dyn_off, dyn_sz = ph[2], ph[5]
    assert dyn_off > 0
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    dynstr_off = 0
    dynsym_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text":
            text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".dynstr":
            dynstr_off = sh_off
        elif nm == ".dynsym":
            dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
    soname_idx = None
    needed = []
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 1:
            needed.append(val)
        elif tag == 14:
            soname_idx = val
    assert len(needed) == 0, f"{so_path.name}: forbidden DT_NEEDED {needed}"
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
    assert len(undefs) == 0, f"{so_path.name}: unexpected undef dynsyms {undefs}"
    va0, off0, sz = text_sec
    audit_isa_and_nvram(raw[off0:off0+sz], va0, f"{so_path.name} .text", forbid_adrp=False, forbid_fp_simd=True)
    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0:off0+sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Level 36 pwrite64 @ 0x{ins.address:x}")


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in pb_s0:
        (ours_write if k else ours_guard).update({b: f"s0@0x{va:x}" for b in range(va, va + len(ob))})
    for va, k, ob, _, _ in pb_ds:
        (ours_write if k else ours_guard).update({b: f"ds@0x{va:x}" for b in range(va, va + len(ob))})
    for va, _, _, _ in pb_ptr:
        ours_write.update({b: f"ptr@0x{va:x}" for b in range(va, va + 8)})
    ours_trees = {(c, key) for c, key, _, _ in pb_trees}
    collisions = []
    scanned = 0
    seen_hp = set()
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP):
        if not pdir.is_dir(): continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h": continue
            rp = str(hp.resolve())
            if rp in seen_hp: continue
            seen_hp.add(rp)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt: continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am: continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b])); break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b])); break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b)))); break
            tm = re.search(r"\bpb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if tm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,", tm.group(1)):
                    c, key = int(m.group(1), 16), int(m.group(2), 0)
                    if (c, key) in ours_trees:
                        collisions.append((hp.name, f"tree (0x{c:x}, {key})", "pb_trees"))
    assert not collisions, f"COLLISIONS: {collisions}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 write/guard/ptr/tree collisions across {scanned} appFw.so headers!")


def main():
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "ff60p_menu_pool.h"
        labels = build_pool_header(pool_h)

        # 1. Host pure-C unit tests (-O2 -Wall -Wextra -Werror) using REAL generated pool + REAL av-cam.bin window!
        av_win_p = td / "avcam_win.bin"
        av_win_p.write_bytes(avcam[AV_WIN_BASE : AV_WIN_BASE + AV_WIN_LEN])
        exe_host = _paths.host_exe(td / "test_ff60p_menu_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), "-I", str(STAGE_DIR), "-I", str(LOCAL_SRC), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(UX_DIR), str(_find_src("test_ff60p_menu_v1.c")), "-o", str(exe_host)])
        print(run([str(exe_host), str(av_win_p)], cwd=td).strip())

        # 1b. WSL2 QEMU AArch64 unit test (real ARM64 execution of ff60p_menu_block.c logic!)
        a64_test = STAGE_DIR / "_tmp_test_ff60p_menu_a64"
        a64_win  = STAGE_DIR / "_tmp_avcam_win.bin"
        a64_win.write_bytes(avcam[AV_WIN_BASE : AV_WIN_BASE + AV_WIN_LEN])
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(td), "-I", str(STAGE_DIR), "-I", str(LOCAL_SRC), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(UX_DIR),
                 str(_find_src("test_ff60p_menu_v1.c")), "-o", str(a64_test)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                rel_stage = STAGE_DIR.relative_to(MOD_ROOT).as_posix()
                wsl_bin  = f"{wsl_root}/{rel_stage}/{a64_test.name}"
                wsl_win  = f"{wsl_root}/{rel_stage}/{a64_win.name}"
                print("WSL2 QEMU AArch64:", run(["wsl", "--", wsl_qemu, wsl_bin, wsl_win]).strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
        finally:
            a64_test.unlink(missing_ok=True)
            a64_win.unlink(missing_ok=True)

        # 2. Build sites & compile freestanding Cortex-A53 PIC block
        pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_sites(labels)
        block, code_bytes, rows_off, syms = compile_pic_block(pool_h, block_rows)
        blk_sha = hashlib.sha256(block).hexdigest()

    off_of = {
        "rows": rows_off, "cond": syms["ff60_cond"], "get": syms["ff60_get"],
        "set": syms["ff60_set"], "commit": syms["ff60_commit"], "avail": syms["ff60_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    app_sha = hashlib.sha256(appfw.buf).hexdigest()
    out = [
        f"/* Generated by build_ff60p_menu_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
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
    out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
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

    hdr_path = STAGE_DIR / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 32: Live In-Camera Uncropped FF 4K 60p Switcher (Stills-Only Guard, DMM Yield, Plain Off Label, UXMB v1, 0 NVRAM, 0 RX cave)",
        "generated_by": "tools/builders/build_ff60p_menu_v1.py", "library": "appFw.so", "levels": [36, 37, 38],
        "nvram_writes": 0, "rx_cave_bytes": 0,
        "wave29_anti_leak": {
            "donor_row_group": OLD_ROW_GRP,
            "donor_row_leaf_va": "0x5ab4b08",
            "donor_row_leaf_didx": "0x59e",
            "didx_0x443_untouched": True,
            "stock_shared_rows_untouched": "0x059c0bd0..0x059c0eb0",
        },
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "rows": [{"index": i, "label": nm, "alias": a, "row_va": hex(ROW_VAS[a])} for i, (a, nm) in enumerate(zip(ALIASES, LABELS_TXT))],
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "rows_off": rows_off, "sha256": blk_sha},
    }
    (STAGE_DIR / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-Xclang", "-target-feature", "-Xclang", "-neon",
        "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
        "-mno-outline-atomics", "-mgeneral-regs-only",
        "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    readcheck_c = (KIT_HELPER / "readcheck.c") if (KIT_HELPER / "readcheck.c").is_file() else (HELPER / "readcheck.c")
    pb_h_arg = f'-DPB_H="{hdr_path.as_posix()}"'
    pins = {}
    with tempfile.TemporaryDirectory() as td_l38_s:
        td_l38 = Path(td_l38_s)
        rc_txt = readcheck_c.read_text(encoding="utf-8")
        natv_hook = (
            '#if LEVEL == 38\n'
            '#include "natv_card_bus.h"\n'
            'static void l38_clear_natv_ff60(void) {\n'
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
            '    (void)natv_clear_pill(nb, 2u);\n'
            '}\n'
            '#endif\n'
            'static void pb_level(void)'
        )
        assert "static void pb_level(void)" in rc_txt
        assert "    pb_run();\n    sys_close((int)pb_pm);" in rc_txt
        rc_l38_txt = rc_txt.replace("static void pb_level(void)", natv_hook, 1).replace(
            "    pb_run();\n    sys_close((int)pb_pm);",
            "    pb_run();\n#if LEVEL == 38\n    l38_clear_natv_ff60();\n#endif\n    sys_close((int)pb_pm);",
            1,
        )
        rc_l38 = td_l38 / "readcheck_l38.c"
        rc_l38.write_text(rc_l38_txt, encoding="utf-8", newline="\n")
        for lv in (36, 37, 38):
            out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
            extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else (["-I", str(_paths.SRC_DIR)] if lv == 38 else [])
            src_c = rc_l38 if lv == 38 else readcheck_c
            run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(src_c), "-o", str(out_so)])
            audit_built_so(out_so, lv)
            data = out_so.read_bytes()
            sha = hashlib.sha256(data).hexdigest()
            print(f"BUILT STAGED {out_so.name}: {len(data)} B (<= 65520 B), SHA256={sha}")
            pins[lv] = (sha, len(data))

    # c2_level_run --selftest on all 3 levels (108/108 PASS!)
    _test_c2_dir = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check"
    _kit_c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    c2_dir = _test_c2_dir if (_test_c2_dir / "c2_level_run.py").is_file() else _kit_c2_dir
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


if __name__ == "__main__":
    main()
