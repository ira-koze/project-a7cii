"""Build, host-test, verify, and cross-compile Live In-Camera 6-Mode Open Gate & Spherical CinemaScope Menu Switcher + Unified Pro Bitrate (Levels 36/37/38):
  - og_menu_c2_v1      (NTSC 23.98p, MODE_ID=0x8c0: Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1)
  - og_menu_pal_c2_v1  (PAL  25p,    MODE_ID=0x880: Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1)

Mounted on verified 100%-dead donor leaf didx=0x09a (leaf=0x5a43bc8, MENU > Shooting > Image Quality/Rec),
using 3 native rows (577, 578, 579) + 3 unused Angle donor rows (1538 @ 0x599e1a8, 1541 @ 0x599e3d0, 1545 @ 0x599e6b0;
strictly disjoint from dsqmenu's 1551..1546, 1540, 1539 and frontier_cinema's 1537!).
Unifies 5.7K/6.9K 300 Mbps & 190 Mbps + 4K Pro Bitrate (200M [HEVC L5.2 Main 10]/280M/150M) + 100% stock 16M L4.1 HEVC Proxy across all 6 modes.
ZERO collisions with any active suite module; ZERO .rela.dyn overlaps; 100% real-firmware stock-byte verified!
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib, importlib.util, json, os, re, struct, subprocess, sys, tempfile
from pathlib import Path
import capstone

STAGE_DIR  = _paths.work_dir("build_og_menu_v1")
BUILD_ROOT = STAGE_DIR
COMMON_DIR = _paths.SRC_DIR
OUT_DIR    = BUILD_ROOT / "out"
OUT_PP     = OUT_DIR / "helper_pp"
OUT_DES    = OUT_DIR / "designs"
OUT_C2     = OUT_DIR / "helper_c2"


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


MOD_ROOT     = _paths.MOD_ROOT
PY           = _paths.PY
DEV          = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P      = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P     = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSC_P      = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
CPAPP_P      = DEV / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM_P      = DEV / "nflasha3_unpacked" / "av-cam.bin"
DESIGNS      = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"
TEST_DESIGNS = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"
HELPER       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
HELPER_C2    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
APPFW_UVC_MODE_FN              = 0x288badc
APPFW_UVC_MODE_OFF             = 0x7eddbb8
APPFW_REC_STAT_FN              = 0x0285c1e0
APPFW_SHOOT_MODE_FN            = 0x0287a4d0
APPFW_MOV_FMT_FN               = 0x0286608c
APPFW_MOV_FMT_BAK_FN           = 0x028660a0
APPFW_FPS_FMT5_FN              = 0x028660dc
APPFW_APSC_FN                  = 0x0285f180
APPFW_APSC_OFF                 = 0x07e5d550
APPFW_APSC_BAK_OFF             = 0x07e5d558
APPFW_PROXY_FN                 = 0x02860dc8
APPFW_PROXY_OFF                = 0x07e65c38
APPFW_PROXY_BAK_OFF            = 0x07e65c40
APPFW_MODEL_LOCK_OWNER         = 0x088385f0
APPFW_MODEL_GET_TID_FN         = 0x02e063c0
APPFW_RELEASE_MODEL_MUTEX_FN   = 0x02e06a24
APPFW_RESTRAINT_MODEL_MUTEX_FN = 0x02e07630
APPFW_GET_IMG_REQ_ID_FN        = 0x0352d794
APPFW_IMG_SET_STILL_EE_FN      = 0x03546040
APPFW_IMG_SET_MOVIE_EE_FN      = 0x035461e8
APPFW_MPR_EXIT_REC_FN          = 0x0357cf94
APPFW_MPR_ENTER_REC_FN         = 0x0357cde0

CP_BASE   = 0x00108000
RW_DELTA  = 0x10000
ROW_BYTES = 0xb8
LEAF_BYTES = 0xc0
LEAF_VA   = 0x5a43bc8
LEAF_GRP  = 154
LEAF_SID  = 0x0584
DONOR_GRP = 417
DONOR_SID = 0x0638
ALIASES        = [577, 578, 579, 1545, 1541, 1538]  # indexed by mode 0..5 (3=6.9K 2.4:1, 4=5.7K 2.4:1, 5=4K 2.4:1)
MENU_ROW_ORDER = [577, 578, 1538, 579, 1541, 1545]  # visual menu list order: Off 16:9, 4K 3:2, 4K 2.4:1, 5.7K 3:2, 5.7K 2.4:1, 6.9K 2.4:1
ROW_VAS        = {577: 0x5a1c5b8, 578: 0x5a1c670, 579: 0x5a1c728, 1538: 0x599e1a8, 1541: 0x599e3d0, 1545: 0x599e6b0}

# Wave 6 UX:
# 1. Direct caution ID 0x3975 (hidx=0x0cca): replaces stock 0x4946 sentinel on leaf+0xb8 and all 4 rows+0xa8.
#    Fires ONLY on prop 0x014f (Shoot Mode) in {Movie, S&Q Motion, Time-lapse} (never Still; fallback in PB/USB),
#    fixing the misleading stock 0x0584 caution "Rec Frame Rate 24p"!
CAUTION_ORIG  = 0x00004946
CAUTION_NEW   = 0x00003975
# 2. Movie-Only Fn Menu (Tab 0 Grp 0 Image Quality/Rec, entry [21] is ALREADY didx=0x09a!):
#    Wave 35: Stills Fn (+0x00 = 0x3e1a73b) stays stock 0 (HIDDEN in Stills!); Movie Fn (+0x01 = 0x3e1a73c) = 1!
FN_ENTRY_VA   = 0x3e1a71c
FN_COL9_S_VA  = 0x3e1a73b   # FN_ENTRY_VA + 4 + 9*3 (Stills Fn stays 0; +1 = 0x3e1a73c Movie Fn!)
FN_COL9_M_VA  = 0x3e1a73c   # Movie Fn = 1 (0 collisions!)
# 3. Movie-Only Custom Key (Tab 0 Grp 0 Image Quality/Rec, slot [15] 100%-dead donor didx=0x055):
CK_TABLE_VA   = 0x3e3a0b8   # header u32 == 6
CK_GRP0_VA    = 0x3e3a0c8   # mgrp=0, title=0x0200606e (Image Quality/Rec), cnt=28
CK_SLOT15_VA  = 0x3e3b0c4   # CK_GRP0_VA + 0x0c + 15 * 0x110 (stock didx=0x055, all 268 trailing bytes zero)
CK_SLOT15_OLD = 0x55        # stock dead didx=0x055 (85) in CK slot 15
CK_COL9_VA    = 0x3e3b146   # CK_SLOT15_VA + 4 + 9 * 14 (14 key-type bytes)
CK_MOVIE_KT   = bytes([0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 0])  # Exact Ver. 2.01 Movie-only key types (matches CK[8..27])!
# 4. Donor press/release events from a7C II-dead mid=0x04a (74, leaf 0x5a288a8, col9=0):
#    CRUCIAL: (0x021600d9, 0x021600da) ARE registered across all 33 shooting-screen handler tables
#    (0x50df004 -> 0x524, 0x50df69c -> 0x525, ..., right next to stock Stills RAW File Type 0x021600d7)!
EV_DONOR_LEAF = 0x5a288a8
EV_DONOR_MID  = 74          # 0x04a
EV_ON         = 0x021600d9  # 34996441
EV_OFF        = 0x021600da  # 34996442
EV_ARR_VA     = 0x3de0358   # event_array entries: (0x021600d9, 74), (0x021600da, 74)
EV_SCR_PROBE  = 0x50df004   # first of 33 shooting-screen handler table entries (0x524 -> 0x021600d9)

# Exact 9 dsqmenu_c2_v1 Line B ratios (from build_dsqmenu_pp.py)
RATIOS = [(9, 16), (1, 2), (4, 9), (5, 12), (20, 51), (8, 9), (1, 1), (16, 15), (17, 15)]
DSQ_B_WORDS = []
for n, d in RATIOS:
    DSQ_B_WORDS.extend([0x0e00f04f | (n << 16), 0x2000bf08 | (d << 16)])

# Exact 5 movie LCD/dsqmenu lines (from build_dsqmenu_pp.py a7c2_201)
LCD_SPEC = [
    ("A",  0x1f8f4c, 1, (-3, -2, -1, 1)),
    ("B",  0x1f9154, 2, (-1, 2, 3)),
    ("T0", 0xec4350, 2, (-1, 2, 3, 4)),
    ("T1", 0xec43c8, 2, (-1, 2, 3, 4)),
    ("T2", 0xec4440, 2, (2, 3, 4, 5)),
]

class Elf64:
    def __init__(self, path: Path):
        self.buf = path.read_bytes()
        e_phoff, = struct.unpack_from("<Q", self.buf, 0x20)
        e_phent, e_phnum = struct.unpack_from("<HH", self.buf, 0x36)
        self.loads, self.relro, self.dyn = [], None, None
        for i in range(e_phnum):
            p = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if p[0] == 1: self.loads.append(p)
            elif p[0] == 2: self.dyn = p
            elif p[0] == 0x6474e552: self.relro = p
        dt = {}
        if self.dyn:
            for k in range(self.dyn[5] // 16):
                tag, val = struct.unpack_from("<qQ", self.buf, self.dyn[2] + 16 * k)
                if tag == 0: break
                dt.setdefault(tag, val)
        self.dt = dt
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if ri == 0x403: self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.va_to_off(dt[0x17])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))

    def va_to_off(self, va: int) -> int:
        for p in self.loads:
            if p[3] <= va < p[3] + p[5]: return p[2] + (va - p[3])
        raise KeyError(hex(va))

    def at(self, va: int, n: int) -> bytes:
        o = self.va_to_off(va)
        return self.buf[o : o + n]

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.at(va, 4))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]

    def dynsym_va(self, target: str) -> int:
        str_off = self.va_to_off(self.dt[5])
        sym_off = self.va_to_off(self.dt[6])
        str_sz  = self.dt[10]
        off = sym_off
        while off + 24 <= str_off:
            sn, _, _, _, sv, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
            if sn < str_sz:
                nm = self.buf[str_off + sn : self.buf.index(b"\x00", str_off + sn)].decode("ascii", "ignore")
                if nm == target:
                    return sv
            off += 24
        raise KeyError(target)

appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libsc  = Elf64(LIBSC_P)
cpapp  = CPAPP_P.read_bytes()
avcam  = AVCAM_P.read_bytes()

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))

# ------------------------------------------------------------------ 1. Extract verified 5-mode binary delta tables
def parse_mp_av_sites(design: str):
    hp = _paths.work_dir("build_mode_a_and_og_w15") / f"expected_mp_{design}.h"
    if not hp.is_file():
        hp = HELPER / f"expected_mp_{design}.h"
    if not hp.is_file():
        hp = KIT_HELPER / f"expected_mp_{design}.h"
    txt = hp.read_text(encoding="utf8")
    am = re.search(r"static const struct mp_site mp_av\[\] = \{(.*?)\};", txt, re.S)
    sites = []
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}", am.group(1)):
        o, l, k = int(m.group(1), 0), int(m.group(2), 0), int(m.group(3), 0)
        if k != 1:
            continue
        ob = bytes(int(x.strip(), 0) for x in m.group(4).split(",")[:l])
        nb = bytes(int(x.strip(), 0) for x in m.group(5).split(",")[:l])
        assert avcam[o : o + l] == ob
        sites.append((o, ob, nb))
    return sites

def sites_to_bmap(sites):
    d = {}
    for o, ob, nb in sites:
        for i in range(len(ob)):
            if ob[i] != nb[i]:
                d[o + i] = nb[i]
    return d

def build_av_table():
    sites_m1 = parse_mp_av_sites("og_multi_file_w15_c2_v1")
    sites_57 = parse_mp_av_sites("ogfile57_safe_c2_v2")
    sites_69 = parse_mp_av_sites("ogfile69_safe_c2_v2")
    assert sites_to_bmap(sites_m1) == sites_to_bmap(parse_mp_av_sites("og_multi_file_pal_w15_c2_v1"))
    assert sites_to_bmap(sites_57) == sites_to_bmap(parse_mp_av_sites("ogfile57_safe_pal_c2_v2"))
    assert sites_to_bmap(sites_69) == sites_to_bmap(parse_mp_av_sites("ogfile69_safe_pal_c2_v2"))

    # Mode 0 (Off 16:9 + Unified 4K Pro Bitrate 200M [L5.2 Main 10]/280M/150M; 1080p 16M L4.1 Proxy kept 100% stock!)
    REF_HEVC_200M   = avcam[0x3c581c + 0xac : 0x3c581c + 0xc4]
    REF_HEVC_280M   = avcam[0x3c691c + 0xac : 0x3c691c + 0xc4]
    REF_AVC_200M    = avcam[0x3ae71c + 0xb0 : 0x3ae71c + 0xc8]
    REF_AVC_200M_F8 = avcam[0x3ae71c + 0xf8 : 0x3ae71c + 0xfc]
    REF_AVC_150M    = avcam[0x3a9e1c + 0xb0 : 0x3a9e1c + 0xc8]
    sites_pro_safe = []
    def add_pro_site(off: int, new_b: bytes):
        old_b = avcam[off : off + len(new_b)]
        assert old_b != new_b
        sites_pro_safe.append((off, old_b, new_b))

    for poff, lv_b in [(0x3c331c, b"\x99"), (0x3c341c, b"\x9c"), (0x3c351c, b"\x9c"), (0x3c481c, b"\x99"), (0x3c491c, b"\x99")]:
        add_pro_site(poff + 0x9e, lv_b)
        add_pro_site(poff + 0xac, REF_HEVC_200M[:16])
        add_pro_site(poff + 0xbc, REF_HEVC_200M[16:24])
    for poff in (0x3c581c, 0x3c591c, 0x3c5f1c, 0x3c601c):
        add_pro_site(poff + 0x9e, b"\x9c")
        add_pro_site(poff + 0xac, REF_HEVC_280M[:16])
        add_pro_site(poff + 0xbc, REF_HEVC_280M[16:24])
    for poff in (0x3ab51c, 0x3ac31c, 0x3ac41c, 0x3b271c, 0x3b281c):
        add_pro_site(poff + 0xb0, REF_AVC_200M[:16])
        add_pro_site(poff + 0xc0, REF_AVC_200M[16:24])
        add_pro_site(poff + 0xf8, REF_AVC_200M_F8)
    for poff in (0x3a9f1c, 0x3aa01c, 0x3aa11c):
        add_pro_site(poff + 0xb0, REF_AVC_150M[:16])
        add_pro_site(poff + 0xc0, REF_AVC_150M[16:24])

    av0 = sites_to_bmap(sites_pro_safe)
    # Wave 20.3 Co-Residency Fix: Keep A0_UNIT row 3 (0x39181c, ONLY indexed by av-cam.bin:0x21ac58/0x21ad00 when w*h >= 8,847,361 > 4K 16:9!)
    # set to A0_VALID {0x486, 0x474, 0x477, 0x47a} in Mode 0 (Off 16:9) too — zero effect on <= 4K 16:9, prevents wiping 0x39181c when FF 60p=3:2 OG is active!
    a0_valid_b = struct.pack("<4I", 0x0486, 0x0474, 0x0477, 0x047a)
    for i, b in enumerate(a0_valid_b):
        if avcam[0x39181c + i] != b:
            av0[0x39181c + i] = b
    # Mode 1 (4K 3:2 2CORE+L6.0 + HEVC secondary compat + 1080p 3:2 + Unified 4K Pro Bitrate)
    av1 = sites_to_bmap(sites_m1)
    # Assert Wave 32 4K 3:2 2CORE + L6.0 + HEVC secondary compat parity directly from freshly built og_multi_file_w15!
    assert av1[0x391bec + 0x38] == 2 and av1[0x391bec + 0x3c] == 6 and av1[0x391bec + 0x78] == 2
    assert av1.get(0x3aa11c + 0x56, avcam[0x3aa11c + 0x56]) == 0x00 and av1[0x3aa11c + 0x57] == 0x05 and av1[0x3aa11c + 0xa7] == 0x3c
    assert av1[0x39fcec + 0x38] == 2 and av1[0x39fcec + 0x3c] == 6 and av1[0x39fcec + 0x78] == 2
    assert av1.get(0x3c331c + 0x56, avcam[0x3c331c + 0x56]) == 0x00 and av1[0x3c331c + 0x57] == 0x05 and av1[0x3c331c + 0x9e] == 0xb4
    assert av1[0x3b0d1c + 0xa7] == 0x3c
    for pidx in (657, 659, 667, 669):
        assert av1[0x39188c + pidx * 0x90 + 0x50] == 6

    # Wave 42 CRITICAL IMOLA2 VCD MultiBuf FIX (User Reports #39 & #50: 4K 3:2 XAVC HS 4K Movie-REC freeze!):
    # Proven from vcd_firmware_imola2.bin (0x800663f4 + 0x800671d8) + DmmCfg.bin (0x0477 = 0x00d90000 = 13.56 MiB):
    # At 3840x2560 (n_tiles=60*40=2,400), HEVC (s3=2400<<9=1,228,800 B) with PredMode=3 (n_mb=n_mv=11, fp=2) requires:
    #   10-bit MultiBuf = 0x00e98000 (14.58 MiB) > 0x00d90000 (13.56 MiB) -> OVERFLOW (+1.02 MiB) -> dyn_pool_mng err 0x3000!
    #    8-bit MultiBuf = 0x01038000 (16.22 MiB) > 0x00d90000 (13.56 MiB) -> OVERFLOW (+2.66 MiB) -> dyn_pool_mng err 0x3000!
    # Switching all 12 24p/25p 4K HEVC profiles in Mode 1 (4K 3:2) to PredMode=1 / EncConfig.M=1 (matching live-silicon-proven
    # Mode 2 5.7K 3:2: base+0x85=1, poff+0x97=1, poff+0xc8=0, poff+0xcc=0; n_mb=n_mv=7) drops MultiBuf to:
    #   10-bit = 0x00950000 (9.31 MiB <= 13.56 MiB, +4.25 MiB headroom!)
    #    8-bit = 0x00a58000 (10.34 MiB <= 13.56 MiB, +3.22 MiB headroom!)
    # while keeping A0_VALID = {0x486, 0x474, 0x477, 0x47a} so XAVC HS, XAVC S, AND XAVC S-I ALL fit simultaneously!
    m1_hevc_legacy_offs = []
    prof_by_key_og = {}
    for _poff in range(0x3a901c, 0x3d501c, 0x100):
        if _poff + 0x100 > len(avcam):
            break
        _k = struct.unpack_from("<I", avcam, _poff + 0x20)[0]
        _w, _ = struct.unpack_from("<HH", avcam, _poff + 0x04)
        if _k and _w in (1280, 1920, 3840, 4096):
            prof_by_key_og[_k] = _poff
    _m1_hevc_pairs = []
    for _idx in range(700):
        _base = 0x39188c + _idx * 0x90
        if _base + 0x90 > len(avcam):
            break
        _f0 = avcam[_base]
        _w, _h = struct.unpack_from("<HH", avcam, _base + 0x7e)
        _key = struct.unpack_from("<I", avcam, _base + 0x28)[0]
        if _f0 == 0x0e and _w == 3840 and _h == 2160 and _key in prof_by_key_og:
            _poff = prof_by_key_og[_key]
            if av1.get(_poff + 0x06) == 0x00 and av1.get(_poff + 0x07) == 0x0a:
                assert avcam[_base + 0x85] == 3, f"Unexpected 24/25p HEVC PredMode {avcam[_base+0x85]} @ 0x{_base:x}"
                assert avcam[_poff + 0x97] == 3, f"Unexpected 24/25p HEVC M {avcam[_poff+0x97]} @ 0x{_poff:x}"
                assert avcam[_poff + 0xc8] == 0 and avcam[_poff + 0xcc] == 0
                av1[_base + 0x85] = 1
                av1[_poff + 0x97] = 1
                m1_hevc_legacy_offs.extend([_base + 0x85, _poff + 0x97])
                _m1_hevc_pairs.append((_base, _poff))
    assert len(_m1_hevc_pairs) == 12, f"Expected 12 24p/25p 4K HEVC profiles in Mode 1, got {len(_m1_hevc_pairs)}"
    m1_hevc_legacy_offs.sort()

    # Build Mode 5 (4K 2.4:1 = 3840x1600 Spherical CinemaScope + stock 1080p + 4K Pro Bitrate + native Imola2 playback!)
    d_hs = json.loads((DESIGNS / "ogfile2560_hs_s_c2_v2.json").read_text(encoding="utf8"))
    d_si = json.loads((DESIGNS / "ogfilesi2560_c2_v1.json").read_text(encoding="utf8"))
    sites_4ka = []
    touched_4k_profs = set()
    for src in (d_hs, d_si):
        for p in src["patches"]:
            if p.get("binary") != "av-cam.bin":
                continue
            fo = int(p["file_off"], 16)
            ob = bytes.fromhex(p["old"])
            nb2560 = bytes.fromhex(p["new"])
            assert avcam[fo : fo + len(ob)] == ob
            if fo == 0x38f724 and len(ob) == 12:
                nb = struct.pack("<III", 3840, 1600, 0x17)
            elif len(ob) == 2 and ob == bytes.fromhex("3004") and nb2560 == bytes.fromhex("0005"):
                nb = struct.pack("<H", 800)  # XAVC S-I 2-core 16px MB slice height: 1600 / 2 = 800 (50 * 16)
            elif len(ob) == 2 and ob == bytes.fromhex("7008") and nb2560 == bytes.fromhex("000a"):
                nb = struct.pack("<H", 1600)
            elif len(ob) == 4 and ob == bytes.fromhex("70080000") and nb2560 == bytes.fromhex("000a0000"):
                nb = struct.pack("<I", 1600)
            else:
                assert fo == 0x39181c and len(ob) == 16
                nb = nb2560
            sites_4ka.append((fo, ob, nb))
            if 0x3a901c <= fo < 0x3d501c:
                touched_4k_profs.add(((fo - 0x3a901c) // 0x100) * 0x100 + 0x3a901c)
    avc4k_aux = 0
    for poff in sorted(touched_4k_profs):
        if struct.unpack_from("<I", avcam, poff)[0] in (0x04, 0x18):
            assert avcam[poff + 0x90 : poff + 0x92] == struct.pack("<H", 2160)
            sites_4ka.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 1600)))
            avc4k_aux += 1
    assert avc4k_aux == 21
    av5 = {**sites_to_bmap(sites_4ka), **av0}

    # Build Mode 4 (5.7K 2.4:1 = 5760x2400 Spherical CinemaScope) from verified ogfile69_safe_c2_v2 (320 sites)
    sites_57a = []
    for o, ob, nb69 in sites_69:
        if o == 0x38f724 and len(ob) == 12:
            nb = struct.pack("<III", 5760, 2400, 0x17)
        elif len(ob) == 10 and nb69 == bytes.fromhex("020001000000001b400b"):
            nb = bytes.fromhex("020001000000") + struct.pack("<HH", 5760, 2400)
        elif len(ob) == 4 and nb69 == bytes.fromhex("001b400b"):
            nb = struct.pack("<HH", 5760, 2400)
        elif len(ob) == 8 and nb69 == bytes.fromhex("001b0000400b0000"):
            nb = struct.pack("<II", 5760, 2400)
        elif len(ob) == 12 and nb69 == bytes.fromhex("802800000e0002010101a005"):
            # HEVC (f0=0x0e): stride=8640, 32px CTU tile height align_up(2400//2, 32) = 1216
            nb = struct.pack("<I", 8640) + bytes.fromhex("0e0002010101") + struct.pack("<H", 1216)
        elif len(ob) == 12 and nb69 == bytes.fromhex("802800000e0001010101a005"):
            # AVC (f0=0x04): stride=8640, 16px MB tile height 2400//2 = 1200 (75*16)
            nb = struct.pack("<I", 8640) + bytes.fromhex("0e0001010101") + struct.pack("<H", 1200)
        elif len(ob) == 12 and nb69 == bytes.fromhex("802800000e0001010100a005"):
            # S-I (f0=0x18): stride=8640, 16px MB tile height 2400//2 = 1200 (75*16)
            nb = struct.pack("<I", 8640) + bytes.fromhex("0e0001010100") + struct.pack("<H", 1200)
        else:
            nb = nb69
        sites_57a.append((o, ob, nb))

    av2 = sites_to_bmap(sites_57)
    av3 = sites_to_bmap(sites_69)
    av4 = sites_to_bmap(sites_57a)

    # Identify the 33 24p/25p >4K profile bases (0x100-aligned) modified by 5.7K/6.9K
    gt4k_profs = {((o - 0x3a901c) // 0x100) * 0x100 + 0x3a901c for o, _, _ in sites_69 if 0x3a901c <= o < 0x3d1000}
    assert len(gt4k_profs) == 33

    # Upgrade Sony's 50M / 60M (+ PAL 75M / 45M) 24p/25p Rec Settings to exact 190.00 Mbps in Modes 2, 3, 4!
    # VUI HRD: avg = (0x16a656 + 1) << (1 + 6) = 190,000,000 bps (190.00M, V30-safe 23.75 MB/s),
    # max = 204.00M (0x8, 0x30a2) & CPB = 204.00Mb (0x6, 0x30a31) verbatim from Sony Level 6.0 keys 100700 / 100501!
    RC_190M = struct.pack("<6I", 0x1, 0x16a656, 0x8, 0x30a2, 0x6, 0x30a31)
    assert ((0x16a656 + 1) << (1 + 6)) == 190_000_000
    PROFS_190M = [
        # XAVC HS 4K 24p/25p (f0=0x0e, rc_off=+0xac, already lv=0xb4 HEVC L6.0 in 5.7K/6.9K)
        (0x3cb61c, 0x0e, 101705, 0xac),  # NTSC 24p 50M 4:2:2 10bit
        (0x3ca61c, 0x0e, 102002, 0xac),  # NTSC 24p 50M 4:2:0 10bit
        (0x3ca51c, 0x0e, 101905, 0xac),  # PAL  25p 50M 4:2:0 10bit
        (0x3cd01c, 0x0e, 101611, 0xac),  # PAL  25p 75M 4:2:2 10bit (PAL lower 4:2:2 setting)
        (0x3c7d1c, 0x0e, 101607, 0xac),  # PAL  25p 45M 4:2:2 10bit
        (0x3c7e1c, 0x0e, 101703, 0xac),  # NTSC 24p 45M 4:2:2 10bit
        # XAVC S 4K 24p/25p (f0=0x04, rc_off=+0xb0, already lv=0x3c AVC L6.0 in 5.7K/6.9K)
        (0x3aa31c, 0x04,      6, 0xb0),  # PAL  25p 60M 4:2:0 8bit
        (0x3aa41c, 0x04,      7, 0xb0),  # NTSC 24p 60M 4:2:0 8bit
        (0x3ac61c, 0x04, 102503, 0xb0),  # PAL  25p 50M 4:2:2 10bit
        (0x3ac71c, 0x04, 102601, 0xb0),  # NTSC 24p 50M 4:2:2 10bit
        (0x3ad51c, 0x04, 102909, 0xb0),  # PAL  25p 50M 4:2:0 8bit
        (0x3ad61c, 0x04, 103004, 0xb0),  # NTSC 24p 50M 4:2:0 8bit
    ]
    for poff, want_f0, want_key, rc_off in PROFS_190M:
        assert poff in gt4k_profs
        assert struct.unpack_from("<I", avcam, poff)[0] == want_f0
        assert struct.unpack_from("<I", avcam, poff + 0x20)[0] == want_key
        for md in (av2, av3, av4):
            lv_b = md.get(poff + (0x9e if want_f0 == 0x0e else 0xa7))
            assert lv_b == (0xb4 if want_f0 == 0x0e else 0x3c)
            for i, b in enumerate(RC_190M):
                if avcam[poff + rc_off + i] != b:
                    md[poff + rc_off + i] = b
                else:
                    md.pop(poff + rc_off + i, None)

    # Propagate 24p/25p HEVC secondary-channel 2CORE compat (idx 657, 659, 667, 669) to 5.7K/6.9K 2CORE modes too!
    for pidx in (657, 659, 667, 669):
        po = 0x39188c + pidx * 0x90 + 0x50
        for md in (av2, av3, av4):
            md[po] = 6

    # Keep non-24/25p 4K Pro Bitrate (30p 200M/150M, 50/60p 280M) active in Modes 2, 3, 4 while Proxy stays 100% stock 16M!
    for o, b in av0.items():
        if o < 0x3a9c1c:
            continue  # 0x39181c A0_UNIT already holds A0_57K in Modes 2, 3, 4!
        poff = ((o - 0x3a901c) // 0x100) * 0x100 + 0x3a901c
        if poff not in gt4k_profs:
            for md in (av2, av3, av4):
                assert o not in md
                md[o] = b

    # Wave 32 Co-Residency Fix with ff60p_menu_c2_v1:
    # 0x3c58ba (0x3c581c+0x9e) and 0x3c59ba (0x3c591c+0x9e) are 50p/60p HEVC Pro-BR levels (constant 0x9c across all
    # 6 og_menu modes, set at boot by og_multi_file_w15). ff60p_menu dynamically toggles them 0x9c <-> 0xb4 (L6.0)
    # for FF 60p 3:2 OG! Exclude those 2 bytes from OG_AV_TBL so og_menu never clashes with active FF 60p 3:2 OG!
    FF60_PRO_LV_OFFS = {0x3c58ba, 0x3c59ba}
    offs = sorted((set(av0) | set(av1) | set(av2) | set(av3) | set(av4) | set(av5)) - FF60_PRO_LV_OFFS)
    runs = []
    for o in offs:
        if runs and o == runs[-1][0] + runs[-1][1] and runs[-1][1] < 250:
            runs[-1][1] += 1
        else:
            runs.append([o, 1])

    # Build-time Imola2 VCD MultiBuf assertion across ALL 6 modes (guarantees ZERO dyn_pool_mng err 0x3000!)
    _DMM_CAP = {0x46f: 0x004c0000, 0x474: 0x03070000, 0x477: 0x00d90000, 0x486: 0x06020000, 0x47a: 0x08449c00}
    for _mi, _md in enumerate((av0, av1, av2, av3, av4, av5)):
        _a0 = [struct.unpack_from("<I", bytes(_md.get(0x39181c + 4*j + k, avcam[0x39181c + 4*j + k]) for k in range(4)))[0] for j in range(4)]
        _mb_cap = _DMM_CAP[_a0[2]]
        for _base, _poff in _m1_hevc_pairs:
            _w = struct.unpack_from("<H", bytes(_md.get(_poff + 4 + k, avcam[_poff + 4 + k]) for k in range(2)))[0]
            _h = struct.unpack_from("<H", bytes(_md.get(_poff + 6 + k, avcam[_poff + 6 + k]) for k in range(2)))[0]
            _pm = _md.get(_base + 0x85, avcam[_base + 0x85])
            _m  = _md.get(_poff + 0x97, avcam[_poff + 0x97])
            if _w * _h >= 8847361:
                assert _pm == _m == 1, f"Mode {_mi} HEVC 0x{_poff:x} ({_w}x{_h}): PredMode={_pm} M={_m} must be 1!"
                _mb_w, _mb_h = (_w + 15) >> 4, (_h + 15) >> 4
                _nt = ((_mb_w + 3) >> 2) * ((_mb_h + 3) >> 2)
                _mb8 = (((_nt << 9) * 7 + (_nt << 7) * 7 + (_mb_h << 8) * 2) + 0x7fff) & ~0x7fff
                assert _mb8 <= _mb_cap, f"Mode {_mi} HEVC 0x{_poff:x}: MultiBuf 0x{_mb8:x} > cap 0x{_mb_cap:x}!"

    AV_WIN_BASE = 0x38f000
    AV_WIN_LEN  = 0x042000
    m1_hevc_legacy_rels = [o - AV_WIN_BASE for o in m1_hevc_legacy_offs]
    assert len(m1_hevc_legacy_rels) == 24 and all(0 <= r < AV_WIN_LEN for r in m1_hevc_legacy_rels)
    out = bytearray()
    prev = AV_WIN_BASE
    for o, l in runs:
        assert AV_WIN_BASE <= o and o + l <= AV_WIN_BASE + AV_WIN_LEN
        delta = o - prev
        assert 0 <= delta <= 0xffff, f"av delta overflow: 0x{delta:x}"
        out += struct.pack("<HB", delta, l)
        m0 = bytes(av0.get(o + i, avcam[o + i]) for i in range(l))
        m1 = bytes(av1.get(o + i, avcam[o + i]) for i in range(l))
        m2 = bytes(av2.get(o + i, avcam[o + i]) for i in range(l))
        m3 = bytes(av3.get(o + i, avcam[o + i]) for i in range(l))
        m4 = bytes(av4.get(o + i, avcam[o + i]) for i in range(l))
        m5 = bytes(av5.get(o + i, avcam[o + i]) for i in range(l))
        out += m0 + m1 + m2 + m3 + m4 + m5
        prev = o
    out += b"\x00\x00\x00"
    guards = [
        (0x38f760, avcam[0x38f760 : 0x38f770]),
        (0x39180c, avcam[0x39180c : 0x39181c]),
        (0x395844, avcam[0x395844 : 0x395848]),
        (0x3958d4, avcam[0x3958d4 : 0x3958d8]),
        (0x3c691c, avcam[0x3c691c : 0x3c692c]),
        (0x3cf01c, avcam[0x3cf01c : 0x3cf02c]),
    ]
    off_set = set(offs)
    for go, gb in guards:
        assert AV_WIN_BASE <= go and go + len(gb) <= AV_WIN_BASE + AV_WIN_LEN
        assert not (off_set & set(range(go, go + len(gb)))), f"av guard 0x{go:x} overlaps delta table!"
    return bytes(out), guards, len(runs), m1_hevc_legacy_rels

def build_cp_tables(is_pal: bool):
    names = (["ogsq880_c2_v1", "og57n880_c2_v1", "ogan7008_880_c2_v1"] if is_pal else
             ["ogsq_c2_v1", "og57n_c2_v1", "ogan7008_c2_v1"])
    maps = []
    for nm in names:
        j = json.loads((DESIGNS / f"{nm}.json").read_text(encoding="utf8"))
        m = {}
        for x in j["patches"]:
            a = int(x["addr"], 16)
            ob, nb = bytes.fromhex(x["old"]), bytes.fromhex(x["new"])
            assert cpapp[a - CP_BASE : a - CP_BASE + len(ob)] == ob
            for i in range(len(ob)):
                if ob[i] != nb[i]:
                    m[a + i] = nb[i]
        maps.append(m)

    def encode_split(base_addr: int):
        offs = sorted(a for a in (set(maps[0]) | set(maps[1]) | set(maps[2]))
                      if base_addr <= a < base_addr + 3000)
        runs = []
        for a in offs:
            rel = a - base_addr
            if runs and rel == runs[-1][0] + runs[-1][1] and runs[-1][1] < 250:
                runs[-1][1] += 1
            else:
                runs.append([rel, 1])
        out = bytearray()
        for rel, l in runs:
            out += struct.pack("<HB", rel, l)
            a0 = base_addr + rel
            m0 = bytes(cpapp[a0 - CP_BASE + i] for i in range(l))
            m1 = bytes(maps[0].get(a0 + i, cpapp[a0 - CP_BASE + i]) for i in range(l))
            m2 = bytes(maps[1].get(a0 + i, cpapp[a0 - CP_BASE + i]) for i in range(l))
            m3 = bytes(maps[2].get(a0 + i, cpapp[a0 - CP_BASE + i]) for i in range(l))
            # Mode 4 (5760x2400 Spherical 2.4:1): og57n Stage 1 (5760x3840) + centered 1:1 Stage 2 5760x2400!
            # Mode 5 (3840x1600 Spherical 2.4:1): ogsq  Stage 1 (3840x2560) + centered 1:1 Stage 2 3840x1600!
            m4 = m2
            m5 = m1
            out += m0 + m1 + m2 + m3 + m4 + m5
        out += b"\x00\x00\x00"
        return bytes(out), len(runs)

    sp0, n0 = encode_split(0x00d57c18)
    sp1, n1 = encode_split(0x00d587d0)

    # Small sites (11 sites, verified identical across 4K/5.7K/6.9K!)
    j4 = json.loads((DESIGNS / f"{names[0]}.json").read_text(encoding="utf8"))
    small = []
    for x in j4["patches"]:
        a = int(x["addr"], 16)
        if 0x00d57c18 <= a < 0x00d57c18 + 6000: continue
        ob, nb = bytes.fromhex(x["old"]), bytes.fromhex(x["new"])
        assert len(ob) <= 4 and cpapp[a - CP_BASE : a - CP_BASE + len(ob)] == ob
        for m in maps:
            for i in range(len(ob)):
                assert m.get(a + i, ob[i]) == nb[i], f"Small site 0x{a+i:x} differs across OG modes!"
        small.append((a, ob, nb))
    assert len(small) == 11

    # Exact 31 DrvParam bytes from expected_sites_ogsq[880]_c2_v1.h
    htxt = (KIT_HELPER / ("expected_sites_ogsq880_c2_v1.h" if is_pal else "expected_sites_ogsq_c2_v1.h")).read_text(encoding="utf8")
    drv_offs  = [int(x, 0) for x in re.search(r"rec_offs\[31\]\s*=\s*\{([^}]+)\}", htxt).group(1).split(",")]
    drv_stock = [int(x, 0) for x in re.search(r"rec_stock\[31\]\s*=\s*\{([^}]+)\}", htxt).group(1).split(",")]
    drv_og    = [int(x, 0) for x in re.search(r"rec_new\[31\]\s*=\s*\{([^}]+)\}", htxt).group(1).split(",")]
    assert len(drv_offs) == 31 and len(drv_stock) == 31 and len(drv_og) == 31
    # Extract og_multi_cp hook verification words (0x004d43b0..bb & 0x004d43cc..d7, 1 single 128B DMA read!)
    mc_h = (KIT_HELPER / ("expected_words_og_multi_cp_pal_c2_v1.h" if is_pal else "expected_words_og_multi_cp_c2_v1.h")).read_text(encoding="utf8")
    mc_map = {}
    for mm in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}", mc_h):
        addr = int(mm.group(1), 0)
        sb = bytes(int(x.strip(), 0) for x in mm.group(2).split(","))
        cb = bytes(int(x.strip(), 0) for x in mm.group(3).split(","))
        mc_map[addr] = (sb, cb)
    hook_addrs = [0x004d43b0, 0x004d43b4, 0x004d43b8, 0x004d43cc, 0x004d43d0, 0x004d43d4]
    hook_stock, hook_patch = [], []
    for ha in hook_addrs:
        sb, cb = mc_map[ha]
        assert cpapp[ha - CP_BASE : ha - CP_BASE + 4] == sb and sb != cb, f"og_multi_cp hook mismatch @ 0x{ha:x}"
        hook_stock.append(struct.unpack("<I", sb)[0])
        hook_patch.append(struct.unpack("<I", cb)[0])

    return sp0, sp1, small, drv_offs, drv_stock, drv_og, (n0, n1), hook_stock, hook_patch

def build_lcd_tables():
    gpool, descs = [], []
    for nm, first, nw, g_offs in LCD_SPEC:
        line = first & ~0x3f
        base = (first & 0x3f) // 4
        g_idx = len(gpool)
        for go in g_offs:
            waddr = first + 4 * go
            assert (waddr & ~0x3f) == line
            wval = struct.unpack_from("<I", cpapp, waddr - CP_BASE)[0]
            gpool.extend([go & 0xffffffff, wval])
        descs.append((nm, line, base, len(g_offs), nw, g_idx))
    return gpool, descs

av_tbl, av_guards, av_nruns, av_m1_legacy_rels = build_av_table()
lcd_gpool, lcd_descs = build_lcd_tables()

def write_pool_header(path: Path, is_pal: bool, sp0, sp1, small, drv_offs, drv_stock, drv_og, hook_stock, hook_patch):
    magic = 0x50474f4d if is_pal else 0x4e474f4d  # 'MOGP' / 'MOGN'
    mode_id = 0x880 if is_pal else 0x8c0

    g_inst     = struct.unpack("<7I", libobj.at(0x174f78, 28))
    g_mktext   = struct.unpack("<8I", libobj.at(0x12459c, 32))
    g_uvc_mode = struct.unpack("<5I", appfw.at(APPFW_UVC_MODE_FN, 20))
    assert g_uvc_mode == (0xb002ae20, 0x91136000, 0x91423400, 0x911bc000, 0xd65f03c0), [hex(w) for w in g_uvc_mode]

    # Wave 33 + Wave 42: Ver. 2.01 Movie-mode live-switch + Movie File Format / FPS / APS-C S35 / Proxy guards!
    g_recstat       = struct.unpack("<2I", appfw.at(APPFW_REC_STAT_FN, 8))
    g_shootmode     = struct.unpack("<2I", appfw.at(APPFW_SHOOT_MODE_FN, 8))
    g_mov_fmt       = struct.unpack("<5I", appfw.at(APPFW_MOV_FMT_FN, 20))
    g_mov_fmt_bak   = struct.unpack("<5I", appfw.at(APPFW_MOV_FMT_BAK_FN, 20))
    g_fps_fmt5      = struct.unpack("<5I", appfw.at(APPFW_FPS_FMT5_FN, 20))
    g_apsc          = struct.unpack("<5I", appfw.at(APPFW_APSC_FN, 20))
    g_proxy         = struct.unpack("<5I", appfw.at(APPFW_PROXY_FN, 20))
    g_get_tid       = struct.unpack("<2I", appfw.at(APPFW_MODEL_GET_TID_FN, 8))
    g_rel_mmutex    = struct.unpack("<2I", appfw.at(APPFW_RELEASE_MODEL_MUTEX_FN, 8))
    g_res_mmutex    = struct.unpack("<2I", appfw.at(APPFW_RESTRAINT_MODEL_MUTEX_FN, 8))
    g_get_req_id    = struct.unpack("<2I", appfw.at(APPFW_GET_IMG_REQ_ID_FN, 8))
    g_set_still_ee  = struct.unpack("<2I", appfw.at(APPFW_IMG_SET_STILL_EE_FN, 8))
    g_set_movie_ee  = struct.unpack("<2I", appfw.at(APPFW_IMG_SET_MOVIE_EE_FN, 8))
    g_mpr_exit_rec  = struct.unpack("<2I", appfw.at(APPFW_MPR_EXIT_REC_FN, 8))
    g_mpr_enter_rec = struct.unpack("<2I", appfw.at(APPFW_MPR_ENTER_REC_FN, 8))
    assert g_recstat       == (0x9002afa0, 0xd288ec01), [hex(w) for w in g_recstat]
    assert g_shootmode     == (0xd002aea0, 0x91136000), [hex(w) for w in g_shootmode]
    assert g_mov_fmt       == (0xd002af40, 0x91136000, 0x91407000, 0x911c0000, 0xd65f03c0), [hex(w) for w in g_mov_fmt]
    assert g_mov_fmt_bak   == (0xd002af40, 0x91136000, 0x91407000, 0x911c2000, 0xd65f03c0), [hex(w) for w in g_mov_fmt_bak]
    assert g_fps_fmt5      == (0xd002af40, 0x91136000, 0x91407000, 0x911d4000, 0xd65f03c0), [hex(w) for w in g_fps_fmt5]
    assert g_apsc          == (0xb002af80, 0xd29a0f01, 0x91136000, 0x8b010000, 0xd65f03c0), [hex(w) for w in g_apsc]
    assert g_proxy         == (0x9002af80, 0x91136000, 0x91405400, 0x911d8000, 0xd65f03c0), [hex(w) for w in g_proxy]
    assert g_get_tid       == (0xd0016ce0, 0xf9417800), [hex(w) for w in g_get_tid]
    assert g_rel_mmutex    == (0xa9ba7bfd, 0xd002d181), [hex(w) for w in g_rel_mmutex]
    assert g_res_mmutex    == (0xa9b87bfd, 0xb002d181), [hex(w) for w in g_res_mmutex]
    assert g_get_req_id    == (0xa9bd7bfd, 0xb002df40), [hex(w) for w in g_get_req_id]
    assert g_set_still_ee  == (0xa9bb7bfd, 0xd2800202), [hex(w) for w in g_set_still_ee]
    assert g_set_movie_ee  == (0xa9bb7bfd, 0x910003fd), [hex(w) for w in g_set_movie_ee]
    assert g_mpr_exit_rec  == (0xd11703ff, 0x52800d40), [hex(w) for w in g_mpr_exit_rec]
    assert g_mpr_enter_rec == (0xd11743ff, 0xa9ba7bfd), [hex(w) for w in g_mpr_enter_rec]

    # Dynamically verify Ver. 2.01 libsencore.so dynsym offsets & 8-word prologues for direct resolution
    sc_alloc_va  = libsc.dynsym_va("_Z9dmm_allocjPj")
    sc_free_va   = libsc.dynsym_va("_Z8dmm_freej")
    sc_ccache_va = libsc.dynsym_va("_Z20sen_control_cache_cpimj")
    sc_xfer_va   = libsc.dynsym_va("sen_dma_transfer")
    assert sc_alloc_va  == 0x0000eda0, hex(sc_alloc_va)
    assert sc_free_va   == 0x0000efa4, hex(sc_free_va)
    assert sc_ccache_va == 0x00013b9c, hex(sc_ccache_va)
    assert sc_xfer_va   == 0x00013d90, hex(sc_xfer_va)
    assert libsc.loads[0][3] == 0 and libsc.loads[0][5] >= 0x14000
    g_sc_alloc  = struct.unpack("<8I", libsc.at(sc_alloc_va,  32))
    g_sc_free   = struct.unpack("<8I", libsc.at(sc_free_va,   32))
    g_sc_ccache = struct.unpack("<8I", libsc.at(sc_ccache_va, 32))
    g_sc_xfer   = struct.unpack("<8I", libsc.at(sc_xfer_va,   32))

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0c, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0c), "Open Gate"),
        (ROW_VAS[577]  + 0x08, ROW_VAS[577]  + 0x10, appfw.u32(ROW_VAS[577]  + 0x08), appfw.u32(ROW_VAS[577]  + 0x10), "Off"),
        (ROW_VAS[578]  + 0x08, ROW_VAS[578]  + 0x10, appfw.u32(ROW_VAS[578]  + 0x08), appfw.u32(ROW_VAS[578]  + 0x10), "4K 3:2"),
        (ROW_VAS[1538] + 0x08, ROW_VAS[1538] + 0x10, appfw.u32(ROW_VAS[1538] + 0x08), appfw.u32(ROW_VAS[1538] + 0x10), "4K 2.4:1"),
        (ROW_VAS[579]  + 0x08, ROW_VAS[579]  + 0x10, appfw.u32(ROW_VAS[579]  + 0x08), appfw.u32(ROW_VAS[579]  + 0x10), "5.7K 3:2"),
        (ROW_VAS[1541] + 0x08, ROW_VAS[1541] + 0x10, appfw.u32(ROW_VAS[1541] + 0x08), appfw.u32(ROW_VAS[1541] + 0x10), "5.7K 2.4:1"),
        (ROW_VAS[1545] + 0x08, ROW_VAS[1545] + 0x10, appfw.u32(ROW_VAS[1545] + 0x08), appfw.u32(ROW_VAS[1545] + 0x10), "6.9K 2.4:1"),
    ]
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 12 and (ea >> 24) == 2 and (eb >> 24) == 2

    def fmt_bytes(b: bytes) -> str:
        rows = []
        for i in range(0, len(b), 16):
            rows.append("    " + ", ".join(f"0x{x:02x}" for x in b[i : i + 16]) + ",")
        return "\n".join(rows)

    def fmt_u32(ws) -> str:
        return ", ".join(f"0x{w:08x}u" for w in ws)

    lines = [
        f"/* Auto-generated by build_og_menu_v1.py ({'PAL 0x880' if is_pal else 'NTSC 0x8c0'}). Do not edit. */",
        f"#define OG_MAGIC          0x{magic:08x}u",
        f"#define OG_MODE_ID        0x{mode_id:x}u",
        f"#define OG_IS_PAL         {1 if is_pal else 0}u",
        "#define APPFW_DLSYM        0x165e810UL",
        "#define APPFW_SYSTEM_MODE  0x285f040UL",
        "#define APPFW_VDF_LAYOUT   0x34c5f18UL",
        f"#define APPFW_UVC_MODE_FN              0x{APPFW_UVC_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_OFF             0x{APPFW_UVC_MODE_OFF:x}UL",
        f"#define APPFW_REC_STAT_FN              0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_SHOOT_MODE_FN            0x{APPFW_SHOOT_MODE_FN:x}UL",
        f"#define APPFW_MOV_FMT_FN               0x{APPFW_MOV_FMT_FN:x}UL",
        f"#define APPFW_MOV_FMT_BAK_FN           0x{APPFW_MOV_FMT_BAK_FN:x}UL",
        f"#define APPFW_FPS_FMT5_FN              0x{APPFW_FPS_FMT5_FN:x}UL",
        f"#define APPFW_APSC_FN                  0x{APPFW_APSC_FN:x}UL",
        f"#define APPFW_APSC_OFF                 0x{APPFW_APSC_OFF:x}UL",
        f"#define APPFW_APSC_BAK_OFF             0x{APPFW_APSC_BAK_OFF:x}UL",
        f"#define APPFW_PROXY_FN                 0x{APPFW_PROXY_FN:x}UL",
        f"#define APPFW_PROXY_OFF                0x{APPFW_PROXY_OFF:x}UL",
        f"#define APPFW_PROXY_BAK_OFF            0x{APPFW_PROXY_BAK_OFF:x}UL",
        f"#define APPFW_MODEL_LOCK_OWNER         0x{APPFW_MODEL_LOCK_OWNER:x}UL",
        f"#define APPFW_MODEL_GET_TID_FN         0x{APPFW_MODEL_GET_TID_FN:x}UL",
        f"#define APPFW_RELEASE_MODEL_MUTEX_FN   0x{APPFW_RELEASE_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_RESTRAINT_MODEL_MUTEX_FN 0x{APPFW_RESTRAINT_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_GET_IMG_REQ_ID_FN        0x{APPFW_GET_IMG_REQ_ID_FN:x}UL",
        f"#define APPFW_IMG_SET_STILL_EE_FN      0x{APPFW_IMG_SET_STILL_EE_FN:x}UL",
        f"#define APPFW_IMG_SET_MOVIE_EE_FN      0x{APPFW_IMG_SET_MOVIE_EE_FN:x}UL",
        f"#define APPFW_MPR_EXIT_REC_FN          0x{APPFW_MPR_EXIT_REC_FN:x}UL",
        f"#define APPFW_MPR_ENTER_REC_FN         0x{APPFW_MPR_ENTER_REC_FN:x}UL",
        "#define LIBOBJ_INST       0x174f78UL",
        "#define LIBOBJ_MKTEXT     0x12459cUL",
        "#define LIBOBJ_IMPL       0x2ec9b8UL",
        f"#define LIBSC_ALLOC       0x{sc_alloc_va:08x}UL",
        f"#define LIBSC_FREE        0x{sc_free_va:08x}UL",
        f"#define LIBSC_CCACHE      0x{sc_ccache_va:08x}UL",
        f"#define LIBSC_XFER        0x{sc_xfer_va:08x}UL",
        "#define LIBSC_MIN_RX      0x00014000UL",
        f"#define OG_NLABELS        {len(labels)}u",
        f"#define OG_NSMALL         {len(small)}u",
        f"#define OG_DRV_BYTES      31u",
        f"#define OG_AV_NGUARDS     {len(av_guards)}u",
        f"#define OG_NDSQ_B         {len(RATIOS)}u",
        "#define OG_HOOK0_ADDR     0x004d43b0UL",
        "#define OG_HOOK1_REL      0x1cu",
        "#define OG_HOOK_SPAN      0x28u",
        f"static const u32 OG_HOOK_STOCK[6] = {{ {fmt_u32(hook_stock)} }};",
        f"static const u32 OG_HOOK_PATCH[6] = {{ {fmt_u32(hook_patch)} }};",
        f"static const u32 OG_ALIASES[6] = {{ {', '.join(str(a) for a in ALIASES)} }};",
        f"static const u32 G_INST[7] = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8] = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_UVC_MODE[5] = {{ {fmt_u32(g_uvc_mode)} }};",
        f"static const u32 G_RECSTAT[2] = {{ {fmt_u32(g_recstat)} }};",
        f"static const u32 G_SHOOTMODE[2] = {{ {fmt_u32(g_shootmode)} }};",
        f"static const u32 G_MOV_FMT[5] = {{ {fmt_u32(g_mov_fmt)} }};",
        f"static const u32 G_MOV_FMT_BAK[5] = {{ {fmt_u32(g_mov_fmt_bak)} }};",
        f"static const u32 G_FPS_FMT5[5] = {{ {fmt_u32(g_fps_fmt5)} }};",
        f"static const u32 G_APSC[5] = {{ {fmt_u32(g_apsc)} }};",
        f"static const u32 G_PROXY[5] = {{ {fmt_u32(g_proxy)} }};",
        f"#define OG_M1_LEGACY_HEVC_CNT {len(av_m1_legacy_rels)}u",
        f"static const u32 OG_M1_LEGACY_HEVC_RELS[{len(av_m1_legacy_rels)}] = {{ {', '.join(f'0x{r:x}u' for r in av_m1_legacy_rels)} }};",
        f"static const u32 G_GET_TID[2] = {{ {fmt_u32(g_get_tid)} }};",
        f"static const u32 G_REL_MMUTEX[2] = {{ {fmt_u32(g_rel_mmutex)} }};",
        f"static const u32 G_RES_MMUTEX[2] = {{ {fmt_u32(g_res_mmutex)} }};",
        f"static const u32 G_GET_REQ_ID[2] = {{ {fmt_u32(g_get_req_id)} }};",
        f"static const u32 G_SET_STILL_EE[2] = {{ {fmt_u32(g_set_still_ee)} }};",
        f"static const u32 G_SET_MOVIE_EE[2] = {{ {fmt_u32(g_set_movie_ee)} }};",
        f"static const u32 G_MPR_EXIT_REC[2] = {{ {fmt_u32(g_mpr_exit_rec)} }};",
        f"static const u32 G_MPR_ENTER_REC[2] = {{ {fmt_u32(g_mpr_enter_rec)} }};",
        f"static const u32 G_SC_ALLOC[8] = {{ {fmt_u32(g_sc_alloc)} }};",
        f"static const u32 G_SC_FREE[8] = {{ {fmt_u32(g_sc_free)} }};",
        f"static const u32 G_SC_CCACHE[8] = {{ {fmt_u32(g_sc_ccache)} }};",
        f"static const u32 G_SC_XFER[8] = {{ {fmt_u32(g_sc_xfer)} }};",
        "static const struct og_label_slot OG_LABELS[OG_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    lines.append("static const struct og_small_site OG_SMALL[OG_NSMALL] = {")
    for a, ob, nb in small:
        ob4 = ob.ljust(4, b"\x00")
        nb4 = nb.ljust(4, b"\x00")
        lines.append(f"    {{ 0x{a:08x}u, {len(ob)}u, {{0,0,0}}, {{ {hx(ob4)} }}, {{ {hx(nb4)} }} }},")
    lines.append("};")
    lines.append(f"static const u16 OG_DRV_OFFS[31] = {{ {', '.join(f'0x{o:x}u' for o in drv_offs)} }};")
    lines.append(f"static const u8  OG_DRV_STOCK[31] = {{ {', '.join(f'0x{b:02x}' for b in drv_stock)} }};")
    lines.append(f"static const u8  OG_DRV_OG[31] = {{ {', '.join(f'0x{b:02x}' for b in drv_og)} }};")
    lines.append("static const struct og_av_guard OG_AV_GUARDS[OG_AV_NGUARDS] = {")
    for go, gb in av_guards:
        lines.append(f"    {{ 0x{go:x}u, {len(gb)}u, {{0,0,0}}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    lines.append(f"static const u32 OG_DSQ_B[{len(DSQ_B_WORDS)}] = {{ {fmt_u32(DSQ_B_WORDS)} }};")
    lines.append(f"static const u32 OG_LCD_GPOOL[{len(lcd_gpool)}] = {{ {fmt_u32(lcd_gpool)} }};")
    lines.append("static const struct og_lcd_desc OG_LCD_DESC[5] = {")
    for nm, line, base, ng, nw, g_idx in lcd_descs:
        lines.append(f"    {{ 0x{line:x}u, {base}u, {ng}u, {nw}u, 0u, {g_idx}u }}, /* {nm} */")
    lines.append("};")
    lines.append(f"static const u8 OG_SPLIT0_TBL[{len(sp0)}] = {{\n{fmt_bytes(sp0)}\n}};")
    lines.append(f"static const u8 OG_SPLIT1_TBL[{len(sp1)}] = {{\n{fmt_bytes(sp1)}\n}};")
    lines.append(f"static const u8 OG_AV_TBL[{len(av_tbl)}] = {{\n{fmt_bytes(av_tbl)}\n}};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return magic, labels

# ------------------------------------------------------------------ 2. Verify appFw.so menu structures & build pb_* tables
def build_menu_sites(labels):
    # Verify group_array (0x3dd2960, 5424 entries)
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3dd2960 + 8 * k)
        if a in ALIASES:
            grp[a] = g
    assert grp == {577: LEAF_GRP, 578: LEAF_GRP, 579: LEAF_GRP, 1538: DONOR_GRP, 1541: DONOR_GRP, 1545: DONOR_GRP}, grp

    # Verify option_index (0x51c7168) points to ROW_VAS
    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51c7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51c7168 + 16 * k + 8] == ROW_VAS[a]

    # Verify leaf & rows in PT_GNU_RELRO
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 3 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1c) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x20) == 0x000000d4  # stock Main Menu screen 0x00d4 (live-commit popup) -> Wave 9: 0x02e1!
    assert appfw.u32(LEAF_VA + 0x24) == 0x000000d4  # shooting-layer selector screen (Main 1 / CK / Fn) preserved as 0x00d4!
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"  # stock: Stills hidden (0), Movie visible (1) -> patch +0x28 to 1!
    assert struct.unpack("<Q", appfw.at(LEAF_VA + 0xa0, 8))[0] == 0 and (LEAF_VA + 0xa0) not in appfw.relocated
    assert appfw.u32(LEAF_VA + 0xb8) == CAUTION_ORIG
    assert struct.unpack("<H", appfw.at(LEAF_VA + 0x3e, 2))[0] == 0

    # Verify Fn Menu entry [21] (0x3e1a71c) is already didx=0x09a and Stills/Movie/PB col 9 are all 0
    assert struct.unpack_from("<I", appfw.buf, FN_ENTRY_VA)[0] == LEAF_GRP
    assert appfw.buf[FN_COL9_S_VA : FN_COL9_S_VA + 3] == b"\x00\x00\x00"

    # Verify a7C II-dead event donor 0x04a (74): hidden on col9, registered in 33 shooting-screen tables, exact event_array entries
    assert struct.unpack_from("<H", appfw.at(EV_DONOR_LEAF + 0x3e, 2))[0] == 0
    assert appfw.u32(EV_DONOR_LEAF + 0x18) == EV_ON and appfw.u32(EV_DONOR_LEAF + 0x1c) == EV_OFF
    assert struct.unpack_from("<IIII", appfw.buf, EV_ARR_VA) == (EV_ON, EV_DONOR_MID, EV_OFF, EV_DONOR_MID)
    assert struct.unpack_from("<IIII", appfw.buf, EV_SCR_PROBE - 4) == (0x524, EV_ON, 0x524, EV_OFF)
    # Count shooting-screen registrations in 0x50d0000..0x51a6cff (must match stock Stills RAW File Type = 33!)
    _scr_cnt, _p, _pat = 0, 0x50d0000, struct.pack("<I", EV_ON)
    while True:
        _p = appfw.buf.find(_pat, _p, 0x51a6cff)
        if _p < 0: break
        _scr_cnt += 1
        _p += 4
    assert _scr_cnt == 33, f"Expected 33 shooting-screen hits for 0x{EV_ON:x}, got {_scr_cnt}"
    # Verify CK slot 15 (0x3e3b0c4, dead didx=0x055, 268 pure zero payload bytes)
    assert struct.unpack_from("<I", appfw.buf, CK_TABLE_VA)[0] == 6
    assert struct.unpack_from("<III", appfw.buf, CK_GRP0_VA) == (0, 0x0200606e, 28)
    assert struct.unpack_from("<I", appfw.buf, CK_SLOT15_VA)[0] == CK_SLOT15_OLD
    assert appfw.buf[CK_SLOT15_VA + 4 : CK_SLOT15_VA + 0x110] == b"\x00" * (0x110 - 4)

    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    for a in ALIASES:
        r = rows[a]
        assert appfw.in_relro(ROW_VAS[a], ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        assert struct.unpack_from("<I", r, 0xa8)[0] == CAUTION_ORIG

    assert bytes(rows[577][0x1c:0x1e]) == b"\x00\x01"
    assert bytes(rows[578][0x1c:0x1e]) == b"\x00\x01"
    assert bytes(rows[579][0x1c:0x1e]) == b"\x00\x01"
    assert bytes(rows[1538][0x1c:0x1e]) == b"\x01\x01"
    assert bytes(rows[1541][0x1c:0x1e]) == b"\x01\x01"
    assert bytes(rows[1545][0x1c:0x1e]) == b"\x01\x01"

    # Row site patches (in appFw RELRO AND mirrored into the 6 contiguous rows appended to pb_block!)
    # Wave 35 Movie-Only Visibility Fix:
    #   - Native rows 577/578/579 keep stock +0x1c/+0x1d == (0x00, 0x01) [Stills HIDDEN, Movie VISIBLE]!
    #   - Donor rows 1538/1541/1545 flip +0x1c: 0x01 -> 0x00 so ALL 6 rows are strictly Movie-only (0x00, 0x01)!
    row_plan = [
        (577,  0x32, struct.pack("<H", 1)),
        (577,  0x48, b"\xff" * 8),                  # clear stock 4K-angle Off icon -> clean text-only
        (577,  0xa8, struct.pack("<I", CAUTION_NEW)),  # direct caution 0x3975 (Shoot Mode Movie/S&Q/TL)
        (578,  0x32, struct.pack("<H", 1)),
        (578,  0x48, b"\xff" * 8),                  # clear stock 4K-angle On icon -> clean text-only
        (578,  0xa8, struct.pack("<I", CAUTION_NEW)),
        (579,  0x32, struct.pack("<H", 1)),
        (579,  0xa8, struct.pack("<I", CAUTION_NEW)),
        (1538, 0x1c, b"\x00"),                      # Wave 35: Movie-only (0x00 Stills hidden, 0x01 Movie visible)
        (1538, 0x32, struct.pack("<H", 1)),         # Mode 5 (4K 2.4:1 = 3840x1600)
        (1538, 0x60, struct.pack("<II", 5, LEAF_SID)),
        (1538, 0xa8, struct.pack("<I", CAUTION_NEW)),
        (1541, 0x1c, b"\x00"),                      # Wave 35: Movie-only (0x00 Stills hidden, 0x01 Movie visible)
        (1541, 0x32, struct.pack("<H", 1)),         # Mode 4 (5.7K 2.4:1 = 5760x2400)
        (1541, 0x60, struct.pack("<II", 4, LEAF_SID)),
        (1541, 0xa8, struct.pack("<I", CAUTION_NEW)),
        (1545, 0x1c, b"\x00"),                      # Wave 35: Movie-only (0x00 Stills hidden, 0x01 Movie visible)
        (1545, 0x32, struct.pack("<H", 1)),         # Mode 3 (6.9K 2.4:1 = 6912x2880)
        (1545, 0x60, struct.pack("<II", 3, LEAF_SID)),
        (1545, 0xa8, struct.pack("<I", CAUTION_NEW)),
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

    # Label slots (kind=2): leaf title/help + 4 rows text/help (10 slots)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf sites (count +0x54 LAST!)
    # Wave 7 Stills visibility fix: LEAF_VA + 0x28 (0x5a43bf0: 0x00 -> 0x01) enables Stills Menu, Stills Main 1 (1,19),
    # Stills Fn, Stills Custom Key, and My Menu (readers: 0x1b5a10c, 0x1b5ddfc, 0x1b5ebac, 0x1b62038, 0x1b63acc, 0x1b76630).
    # Wave 9 Main Menu screen fix: LEAF_VA + 0x20 (0x5a43be8: 0x00d4 -> 0x02e1 scr7001_1006_controller, matching dsqmenu,
    # scope_osd, and 57 stock Sony Stills leaves with scr=(0x02e1, 0x00d4) so Main Menu commits ONLY on ENTER!).
    # Wave 35: LEAF_VA + 0x28..+0x29 stays stock (0x00 Stills hidden, 0x01 Movie visible) — guarded read-only below!
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", EV_ON, EV_OFF), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x20, 1, appfw.at(LEAF_VA + 0x20, 4), struct.pack("<I", 0x000002e1),     LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x3e, 1, appfw.at(LEAF_VA + 0x3e, 2), struct.pack("<H", 1),              LEAF_VA + 0x3e - RW_DELTA),
        (LEAF_VA + 0xb8, 1, appfw.at(LEAF_VA + 0xb8, 4), struct.pack("<I", CAUTION_NEW),    LEAF_VA + 0xb8 - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", 6),              LEAF_VA + 0x54 - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # Data guards (disjoint from all sites, labels, and relocations!)
    guards_d = [
        (ROW_VAS[577],    0, appfw.at(ROW_VAS[577], 8),     b"", ROW_VAS[577]    - RW_DELTA),
        (ROW_VAS[578],    0, appfw.at(ROW_VAS[578], 8),     b"", ROW_VAS[578]    - RW_DELTA),
        (ROW_VAS[579],    0, appfw.at(ROW_VAS[579], 8),     b"", ROW_VAS[579]    - RW_DELTA),
        (ROW_VAS[1538],   0, appfw.at(ROW_VAS[1538], 8),    b"", ROW_VAS[1538]   - RW_DELTA),
        (ROW_VAS[1541],   0, appfw.at(ROW_VAS[1541], 8),    b"", ROW_VAS[1541]   - RW_DELTA),
        (ROW_VAS[1545],   0, appfw.at(ROW_VAS[1545], 8),    b"", ROW_VAS[1545]   - RW_DELTA),
        (LEAF_VA + 0x10,  0, appfw.at(LEAF_VA + 0x10, 8),   b"", LEAF_VA + 0x10  - RW_DELTA),
        (LEAF_VA + 0x24,  0, appfw.at(LEAF_VA + 0x24, 4),   b"", LEAF_VA + 0x24  - RW_DELTA),
        (LEAF_VA + 0x28,  0, appfw.at(LEAF_VA + 0x28, 2),   b"", LEAF_VA + 0x28  - RW_DELTA),
        (LEAF_VA + 0x60,  0, appfw.at(LEAF_VA + 0x60, 16),  b"", LEAF_VA + 0x60  - RW_DELTA),
    ]
    guards_d.sort(key=lambda x: x[0])

    # Order: guards -> row sites -> label slots -> leaf sites (count +0x54 LAST!)
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # seg0 (.rodata): ELF guard + Movie-Only Fn Menu (0x3e1a73c; Stills 0x3e1a73b guarded 0x00!)
    # + Movie-Only Custom Key (slot 15 in Image Quality/Rec, didx BEFORE col9!)
    pb_s0 = [
        (0x000000,     0, appfw.buf[:16],                               b""),
        (FN_ENTRY_VA,  0, appfw.buf[FN_ENTRY_VA : FN_ENTRY_VA + 4],     b""),
        (FN_COL9_S_VA, 0, b"\x00",                                      b""),
        (FN_COL9_M_VA, 1, b"\x00",                                      b"\x01"),
        (CK_TABLE_VA,  0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],     b""),
        (CK_GRP0_VA,   0, appfw.buf[CK_GRP0_VA : CK_GRP0_VA + 12],      b""),
        (CK_SLOT15_VA, 1, struct.pack("<I", CK_SLOT15_OLD),             struct.pack("<I", LEAF_GRP)),
        (CK_COL9_VA,   1, b"\x00" * 14,                                 CK_MOVIE_KT),
    ]
    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob, f"pb_s0 stock mismatch @ 0x{a:x}"
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_s0 reloc overlap @ 0x{a:x}"
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # Pointers (18 R_AARCH64_RELATIVE slots: leaf + ALL 6 rows' cond + avail!)
    ptr_specs = [
        (LEAF_VA + 0x58,       "rows"),
        (LEAF_VA + 0x70,       "cond"),
        (LEAF_VA + 0x78,       "get"),
        (LEAF_VA + 0x80,       "set"),
        (LEAF_VA + 0x88,       "commit"),
        (LEAF_VA + 0xa8,       "avail"),
        (ROW_VAS[577]  + 0x58, "cond"),
        (ROW_VAS[578]  + 0x58, "cond"),
        (ROW_VAS[579]  + 0x58, "cond"),
        (ROW_VAS[1538] + 0x58, "cond"),
        (ROW_VAS[1541] + 0x58, "cond"),
        (ROW_VAS[1545] + 0x58, "cond"),
        (ROW_VAS[577]  + 0x98, "avail"),
        (ROW_VAS[578]  + 0x98, "avail"),
        (ROW_VAS[579]  + 0x98, "avail"),
        (ROW_VAS[1538] + 0x98, "avail"),
        (ROW_VAS[1541] + 0x98, "avail"),
        (ROW_VAS[1545] + 0x98, "avail"),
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

    pb_trees = [
        (0x7602f70, 1538,   DONOR_GRP,    LEAF_GRP),
        (0x7602f70, 1541,   DONOR_GRP,    LEAF_GRP),
        (0x7602f70, 1545,   DONOR_GRP,    LEAF_GRP),
        (0x7603030, EV_ON,  EV_DONOR_MID, LEAF_GRP),
        (0x7603030, EV_OFF, EV_DONOR_MID, LEAF_GRP),
    ]
    block_rows = [bytes(rows[a]) for a in MENU_ROW_ORDER]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows

FORBIDDEN_NVRAM_U32 = (0x02cf195c, 0x0165eb40, 0x035aa8c0)
FORBIDDEN_NVRAM_TOKENS = ("02cf195c", "165eb40", "35aa8c0", "nvram_save", "bk_write", "bk_sync", "og_bkid_mode")

def audit_zero_nvram_text(path: Path):
    txt = path.read_text(encoding="utf8", errors="ignore").lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok not in txt, f"ZERO-NVRAM AUDIT FAILED: found forbidden token '{tok}' in {path.name}!"

def audit_zero_nvram_bytes(blob: bytes, label: str):
    for val in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", val) not in blob, f"ZERO-NVRAM AUDIT FAILED: LE 0x{val:08x} found in {label}!"
        assert struct.pack(">I", val) not in blob, f"ZERO-NVRAM AUDIT FAILED: BE 0x{val:08x} found in {label}!"
    low = blob.lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok.encode("ascii") not in low, f"ZERO-NVRAM AUDIT FAILED: ASCII '{tok}' found in {label}!"

def audit_zero_nvram_capstone(code: bytes, funcs):
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    md.detail = True
    total_insns = 0
    for fn_name, fn_off, fn_sz in funcs:
        low_nm = fn_name.lower()
        assert "nvram" not in low_nm and "bk_" not in low_nm, f"Forbidden NVRAM function symbol: {fn_name}"
        if fn_sz == 0:
            continue
        insns = list(md.disasm(code[fn_off : fn_off + fn_sz], fn_off))
        assert len(insns) * 4 == fn_sz, f"Capstone decode gap in {fn_name} @ 0x{fn_off:x} ({len(insns)*4} != {fn_sz})"
        total_insns += len(insns)
        # Track constant register materialization across mov/movz/movk/movn/orr/ldr-lit
        regs = {}
        for ins in insns:
            mn, ops = ins.mnemonic, ins.op_str
            assert mn != "adrp", f"PIC CAPSTONE FAIL: ADRP in {fn_name}+0x{ins.address-fn_off:x} ({mn} {ops})!"
            assert not mn.startswith(("swp", "cas", "ldadd", "ldclr", "ldeor", "ldset")), (
                f"CORTEX-A53 ARMv8.0 ISA FAIL: ARMv8.1 LSE atomic {mn} in {fn_name}+0x{ins.address-fn_off:x}!"
            )
            # Check raw 16-bit immediate fragments or exact constants
            m_mov = re.match(r"^([wx]\d+),\s*#(0x[0-9a-f]+|\d+)(?:,\s*lsl #(0x[0-9a-f]+|\d+))?$", ops)
            if mn in ("mov", "movz", "movn", "movk") and m_mov:
                rnum = m_mov.group(1)[1:]
                imm = int(m_mov.group(2), 0)
                sh = int(m_mov.group(3), 0) if m_mov.group(3) else 0
                if mn in ("mov", "movz"):
                    val = (imm << sh) & 0xffffffffffffffff
                elif mn == "movn":
                    val = (~(imm << sh)) & (0xffffffff if m_mov.group(1).startswith("w") else 0xffffffffffffffff)
                else:  # movk
                    prev = regs.get(rnum, 0)
                    val = (prev & ~(0xffff << sh)) | ((imm & 0xffff) << sh)
                regs[rnum] = val
                assert (val & 0xffffffff) not in FORBIDDEN_NVRAM_U32, (
                    f"ZERO-NVRAM CAPSTONE FAIL: {fn_name}+0x{ins.address-fn_off:x} materialized 0x{val:x} ({mn} {ops})!"
                )
            elif mn == "ldr" and "#" in ops:
                m_lit = re.match(r"^([wx]\d+),\s*#(0x[0-9a-f]+)$", ops)
                if m_lit:
                    rnum, tgt = m_lit.group(1)[1:], int(m_lit.group(2), 0)
                    if 0 <= tgt <= len(code) - 4:
                        val = struct.unpack_from("<I", code, tgt)[0]
                        regs[rnum] = val
                        assert val not in FORBIDDEN_NVRAM_U32, (
                            f"ZERO-NVRAM CAPSTONE FAIL: {fn_name} literal pool @ 0x{tgt:x} == 0x{val:08x}!"
                        )
            else:
                m_dst = re.match(r"^([wx]\d+),", ops)
                if m_dst and mn not in ("str", "stp", "stur", "strb", "strh", "cmp", "cmn", "tst", "cbz", "cbnz", "tbz", "tbnz"):
                    regs.pop(m_dst.group(1)[1:], None)
    assert total_insns > 100, f"Unexpectedly few disassembled instructions: {total_insns}"
    return total_insns

def compile_pic_block(pool_h: Path, magic: int, block_rows):
    audit_zero_nvram_text(_paths.find_file("og_menu_block.c"))
    audit_zero_nvram_text(pool_h)
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "og_menu_block.c").write_bytes((_paths.find_file("og_menu_block.c")).read_bytes())
        (td / "og_menu_pool.h").write_bytes(pool_h.read_bytes())
        (td / "ux_toast_bus.h").write_bytes((_paths.find_file("ux_toast_bus.h")).read_bytes())
        (td / "natv_card_bus.h").write_bytes((_paths.find_file("natv_card_bus.h")).read_bytes())
        (td / "scope_dmm_yield.h").write_bytes((_paths.find_file("scope_dmm_yield.h")).read_bytes())
        (td / "link.ld").write_text(
            "ENTRY(og_get)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) *(.text*) *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii"
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics",
            "-Oz", "-mcmodel=tiny", "-ffreestanding", "-fno-builtin",
            "-fno-stack-protector", "-fPIE", "-fno-plt", "-ffixed-x18", "-mgeneral-regs-only",
            "-fno-asynchronous-unwind-tables", "-ffunction-sections", "-Wall", "-Wextra", "-Werror"
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "og_menu_block.c"), "-o", str(obj)])
        # Zero R_AARCH64_ABS64 / R_AARCH64_ABS32 reloc audit on object file (prevents Section 1B ptrs!)
        ob = obj.read_bytes()
        o_shoff, = struct.unpack_from("<Q", ob, 0x28)
        o_shent, o_shnum, o_shstr = struct.unpack_from("<HHH", ob, 0x3A)
        o_shstr_off, = struct.unpack_from("<Q", ob, o_shoff + o_shstr * o_shent + 24)
        for i in range(o_shnum):
            sh = o_shoff + i * o_shent
            sh_name, sh_type, _, _, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", ob, sh)
            if sh_type == 4:
                snm = ob[o_shstr_off + sh_name : ob.index(b"\x00", o_shstr_off + sh_name)].decode("ascii", "ignore")
                for roff in range(sh_off, sh_off + sh_sz, 24):
                    r_off, r_info, _ = struct.unpack_from("<QQq", ob, roff)
                    rtype = r_info & 0xFFFFFFFF
                    assert rtype not in (257, 258, 1025, 1027), (
                        f"FORBIDDEN absolute reloc type {rtype} in {snm} @ 0x{r_off:x}!"
                    )
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none",
             str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        # Strictly verify ELF64 has ZERO .data/.bss/.got/.rela and extract symbol offsets + all functions!
        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3a)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        syms = {}
        funcs = []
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
                    st_name, st_info, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if (st_info & 0xf) == 2 and snm:
                        funcs.append((snm, st_val, st_size))
                    if snm in ("og_avail", "og_get", "og_set", "og_commit", "og_cond"):
                        syms[snm] = st_val
        assert len(syms) == 5, syms

        code = raw_bin.read_bytes()
        n_insns = audit_zero_nvram_capstone(code, funcs)
        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r
        assert struct.unpack_from("<II", img, 0) == (magic, 1)
        assert struct.unpack_from("<QQ", img, 8) == (0, 0)
        struct.pack_into("<7I", img, 24,
                         syms["og_avail"], syms["og_get"], syms["og_set"], syms["og_commit"],
                         rows_off, len(block_rows), syms["og_cond"])
        out_img = bytes(img)
        audit_zero_nvram_bytes(out_img, f"PIC block ({pool_h.name})")
        return out_img, len(code), rows_off, syms, len(funcs), n_insns

cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
    "-mno-outline-atomics", "-std=gnu11", "-Oz", "-fno-tree-vectorize",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-ffunction-sections", "-fdata-sections",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,--gc-sections", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

def audit_so_and_selftest(all_variants: list):
    c2_dir = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for design, shas in all_variants:
        for lv, (sha, _) in shas.items():
            mod.PINS[(lv, design)] = sha
    mod.install()
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    for design, shas in all_variants:
        for lv, (sha, _) in sorted(shas.items()):
            so_p = OUT_C2 / f"libJit_c2_level{lv}_{design}.so"
            raw = so_p.read_bytes()
            assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
            e_shoff, = struct.unpack_from("<Q", raw, 40)
            e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
            shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
            for i in range(e_shnum):
                sh = e_shoff + i * e_shent
                sh_name, _, _, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
                nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
                if nm == ".text":
                    insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
                    for ins in insns:
                        assert not ins.mnemonic.startswith(("swp", "cas", "ldadd", "ldclr", "ldeor", "ldset", "stadd", "stclr", "steor", "stset")), \
                            f"LSE in {so_p.name}: {ins.mnemonic}"
                    if lv == 36:
                        for idx, ins in enumerate(insns):
                            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                                for j in range(idx + 1, min(len(insns), idx + 12)):
                                    assert insns[j].mnemonic not in ("svc", "bl"), f"pwrite64 in L36 {so_p.name}!"
            mod.R.LIB_SHA256 = sha
            done = mod.R.selftest(raw)
            assert len(done) == 36, f"L{lv} selftest count {len(done)} != 36"
            print(f"  [PASS] c2_level_run --selftest L{lv} ({design}): 36/36 PASS!")

def build_variant(design: str, is_pal: bool):
    tag = "pal" if is_pal else "ntsc"
    sp0, sp1, small, drv_offs, drv_stock, drv_og, (n0, n1), hook_stock, hook_patch = build_cp_tables(is_pal)
    pool_h = STAGE_DIR / f"og_menu_pool_{tag}.h"
    magic, labels = write_pool_header(pool_h, is_pal, sp0, sp1, small, drv_offs, drv_stock, drv_og, hook_stock, hook_patch)
    print(f"\n=== {design} ({tag.upper()}): split0={len(sp0)}B ({n0} runs), split1={len(sp1)}B ({n1} runs), av={len(av_tbl)}B ({av_nruns} runs) ===")

    # 1. Host unit-test against REAL unpacked Ver. 2.01 cpapp-b.bin & av-cam.bin!
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "og_menu_pool.h").write_bytes(pool_h.read_bytes())
        (td / "ux_toast_bus.h").write_bytes((_paths.find_file("ux_toast_bus.h")).read_bytes())
        (td / "natv_card_bus.h").write_bytes((_paths.find_file("natv_card_bus.h")).read_bytes())
        (td / "scope_dmm_yield.h").write_bytes((_paths.find_file("scope_dmm_yield.h")).read_bytes())
        (td / "og_menu_block.c").write_bytes((_paths.find_file("og_menu_block.c")).read_bytes())
        (td / "test_og_menu_v1.c").write_bytes((_paths.find_file("test_og_menu_v1.c")).read_bytes())
        exe = _paths.host_exe(td / f"test_og_menu_{tag}.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
             "-I", str(td), str(td / "test_og_menu_v1.c"), "-o", str(exe)])
        print(run([str(exe), str(CPAPP_P), str(AVCAM_P)]).strip())

        # 1b. WSL2 QEMU AArch64 execution of test_og_menu_v1.c (real ARM64 validation!)
        a64_exe = STAGE_DIR / f"_tmp_test_og_menu_{tag}_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
                 "-I", str(td), str(td / "test_og_menu_v1.c"), "-o", str(a64_exe)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                rel_a64  = a64_exe.relative_to(MOD_ROOT).as_posix()
                rel_cp   = CPAPP_P.relative_to(MOD_ROOT).as_posix()
                rel_av   = AVCAM_P.relative_to(MOD_ROOT).as_posix()
                print("WSL2 QEMU AArch64:", run([
                    "wsl", "--", wsl_qemu,
                    f"{wsl_root}/{rel_a64}", f"{wsl_root}/{rel_cp}", f"{wsl_root}/{rel_av}"
                ]).strip())
        finally:
            a64_exe.unlink(missing_ok=True)

    # 2. Build menu sites + compile freestanding PIC AArch64 block
    pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_menu_sites(labels)
    block, code_bytes, rows_off, syms, n_funcs, n_insns = compile_pic_block(pool_h, magic, block_rows)
    blk_sha = hashlib.sha256(block).hexdigest()
    print(f"  PIC block: {len(block)} B total ({code_bytes} B code+tables + {len(block)-rows_off} B rows), "
          f"Capstone={n_funcs} funcs / {n_insns} insns (0 NVRAM refs!), SHA256={blk_sha[:16]}...")

    off_of = {
        "rows": rows_off, "cond": syms["og_cond"], "get": syms["og_get"],
        "set": syms["og_set"], "commit": syms["og_commit"], "avail": syms["og_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]

    # 3. Emit expected_pb_<design>.h to BOTH helper_pp/ dirs!
    assert max(len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)) <= 64
    out = [
        f"/* Generated by build_og_menu_v1.py: {design} (ILCE-7CM2 Ver. 2.01, {'PAL' if is_pal else 'NTSC'}). */",
        f'#define PB_DESIGN "{design}"',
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
    OUT_PP.mkdir(parents=True, exist_ok=True)
    OUT_DES.mkdir(parents=True, exist_ok=True)
    OUT_C2.mkdir(parents=True, exist_ok=True)
    staged_h = OUT_PP / f"expected_pb_{design}.h"
    staged_h.write_text(h_txt, encoding="utf8", newline="\n")

    # Emit design JSON to BOTH designs/ dirs
    des_doc = {
        "design": design, "build": "a7c2_201", "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "library": "appFw.so", "generated_by": "build_og_menu_v1.py",
        "mode_family": "PAL (0x880)" if is_pal else "NTSC (0x8c0)",
        "donor_leaf": {"didx": "0x09a", "va": hex(LEAF_VA), "group": LEAF_GRP, "setting_id": hex(LEAF_SID), "nvram_writes": 0, "volatile_ram_only": True},
        "aliases": ALIASES,
        "menu_row_order": MENU_ROW_ORDER,
        "rows": {str(a): hex(ROW_VAS[a]) for a in MENU_ROW_ORDER},
        "choices": ["Off", "4K 3:2", "4K 2.4:1", "5.7K 3:2", "5.7K 2.4:1", "6.9K 2.4:1"],
        "unified_bitrates": {
            "57k_69k_100m_140m_rec_setting_mbps": 300.0,
            "57k_69k_50m_60m_rec_setting_mbps": 190.0,
            "4k_pro_24_25_30p_10b_mbps": 200.0,
            "4k_pro_24_25p_420_10b_hevc_level": "0x9c (L5.2 High Tier)",
            "4k_pro_50_60p_10b_mbps": 280.0,
            "4k_pro_24_25_30p_8b_mbps": 150.0,
            "hevc_10b_proxy_mbps": 16.0,
            "hevc_10b_proxy_stock_l41": True,
            "play57proxy_c2_v2_compatible": True,
            "4k_24_1_native_imola2_playback": True,
        },
        "wave6_ux": {
            "caution_direct_cid": hex(CAUTION_NEW),
            "caution_stock_sentinel": hex(CAUTION_ORIG),
            "stills_visibility_fix": {
                "leaf_still_va": hex(LEAF_VA + 0x28),
                "row_still_vas": [hex(ROW_VAS[577] + 0x1c), hex(ROW_VAS[578] + 0x1c), hex(ROW_VAS[579] + 0x1c)],
                "row_1541_already_stills_movie": True,
                "row_1545_already_stills_movie": True,
            },
            "cp_coherency_fix": {
                "mode_reg_cp": "0x00115780",
                "mode_reg_cache_inv": True,
                "ccache_required": True,
                "libsencore_direct_prologue_guarded": True,
                "libsencore_offsets": {
                    "_Z9dmm_allocjPj": "0x0000eda0",
                    "_Z8dmm_freej": "0x0000efa4",
                    "_Z20sen_control_cache_cpimj": "0x00013b9c",
                    "sen_dma_transfer": "0x00013d90",
                },
            },
            "stills_fn_menu": {"entry_va": hex(FN_ENTRY_VA), "col9_still_va": hex(FN_COL9_S_VA), "movie_pb_enabled": False},
            "stills_custom_key": {
                "group": "Tab 0 Grp 0 (Image Quality/Rec)",
                "slot_index": 15,
                "slot_va": hex(CK_SLOT15_VA),
                "col9_va": hex(CK_COL9_VA),
                "slot_donor_didx": hex(CK_SLOT15_OLD),
                "event_donor_mid": hex(EV_DONOR_MID),
                "events": [hex(EV_ON), hex(EV_OFF)],
                "shooting_screen_handlers": 33,
                "key_screen": "0xd4",
                "stills_only": True,
            },
        },
        "wave9_fixes": {
            "lock_free_ram_only_og_get": True,
            "og_commit_cas_serialization": True,
            "dmm_alloc_retry_backoff": {"max_retries": 15, "step_ms": 20, "max_window_ms": 300},
            "main_menu_screen_va": hex(LEAF_VA + 0x20),
            "main_menu_screen_old": "0x00d4",
            "main_menu_screen_new": "0x02e1",
            "shooting_layer_screen_preserved": "0x00d4",
            "level36_pb_data_words": 18,
            "telemetry_words": [
                "staged", "gets", "commits", "last", "label", "label_id",
                "err", "last_sm", "last_alias", "last_target",
                "ok_cnt", "fail_cnt", "dmm_retry", "dmm_fail",
                "cp_raw", "lm_raw", "busy", "busy_skip",
            ],
        },
        "block": {"magic": hex(magic), "bytes": len(block), "code_bytes": code_bytes, "rows_off": rows_off, "sha256": blk_sha, "entries": syms},
        "pb_s0_sites": [{"va": hex(va), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb in pb_s0],
        "pb_ds_sites": [{"va": hex(va), "foff": hex(fo), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb, fo in pb_ds],
        "pb_ptrs": [{"va": hex(va), "foff": hex(fo), "old_target": hex(ot), "block_off": hex(bo)} for va, fo, ot, bo in pb_ptr],
        "pb_trees": [{"container": hex(c), "key": key, "old": ov, "new": nv} for c, key, ov, nv in pb_trees],
    }
    (OUT_DES / f"{design}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf8")

    # 4. Cross-compile Levels 36 (check + 18-word telemetry!), 37 (apply), 38 (put back) STAGED ONLY!
    shas = {}
    pb_h_arg = f'-DPB_H="{staged_h.resolve().as_posix()}"'
    with tempfile.TemporaryDirectory() as td_l38_s:
        td_l38 = Path(td_l38_s)
        rc_txt = (KIT_HELPER / "readcheck.c").read_text(encoding="utf-8")
        natv_hook = (
            '#if LEVEL == 38\n'
            '#include "natv_card_bus.h"\n'
            'static void l38_clear_natv_og(void) {\n'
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
            '    (void)natv_clear_pill(nb, 1u);\n'
            '}\n'
            '#endif\n'
            'static void pb_level(void)'
        )
        assert "static void pb_level(void)" in rc_txt
        assert "    pb_run();\n    sys_close((int)pb_pm);" in rc_txt
        rc_l38_txt = rc_txt.replace("static void pb_level(void)", natv_hook, 1).replace(
            "    pb_run();\n    sys_close((int)pb_pm);",
            "    pb_run();\n#if LEVEL == 38\n    l38_clear_natv_og();\n#endif\n    sys_close((int)pb_pm);",
            1,
        )
        rc_l38 = td_l38 / "readcheck_l38.c"
        rc_l38.write_text(rc_l38_txt, encoding="utf-8", newline="\n")
        for lv in (36, 37, 38):
            out_so = OUT_C2 / f"libJit_c2_level{lv}_{design}.so"
            extra = ["-DPB_DATA_WORDS=18"] if lv == 36 else (["-I", str(_paths.SRC_DIR)] if lv == 38 else [])
            src_c = str(rc_l38) if lv == 38 else "readcheck.c"
            run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra +
                         [src_c, "-o", str(out_so)], cwd=KIT_HELPER)
            data = out_so.read_bytes()
            audit_zero_nvram_bytes(data, out_so.name)
            sha = hashlib.sha256(data).hexdigest()
            assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B: {len(data)} B!"
            print(f"BUILT STAGED {out_so.name}: {len(data)} B (headroom={65520 - len(data)} B, block={len(block)} B, 0 NVRAM), SHA256={sha}")
            shas[lv] = (sha, len(data))
    return shas

if __name__ == "__main__":
    s_ntsc = build_variant("og_menu_c2_v1", False)
    s_pal  = build_variant("og_menu_pal_c2_v1", True)
    audit_so_and_selftest([("og_menu_c2_v1", s_ntsc), ("og_menu_pal_c2_v1", s_pal)])
    print("\n=== SUMMARY PINS (og_menu_v1) ===")
    for lv, (sha, sz) in s_ntsc.items(): print(f'    ({lv}, "og_menu_c2_v1"):     "{sha}",  # {sz} B')
    for lv, (sha, sz) in s_pal.items():  print(f'    ({lv}, "og_menu_pal_c2_v1"): "{sha}",  # {sz} B')
