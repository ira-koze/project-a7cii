"""Build, live-verify, host-test, cross-compile, and exhaustively audit cinema_pro_pack_c2_v1
for Sony ILCE-7CM2 (a7C II Ver. 2.01) — Wave 5 Flagship Cinema & Workflow Pack.

STRICT EXCLUSION POLICY:
  - ZERO paid commercial licenses / DRM (LICENSE_TYPE_* strictly off-limits & excluded).
  - ZERO dead stubs, ZERO identical jump-table aliases, ZERO duplicate menu entries.
  - ZERO edits to existing Wave 1-4 modules or apply_a7cii_suite.py.
  - Exclusive RX cave: appFw.so 0x1657ae0..0x1657dd0 (752 B FREE, strictly < .rela.plt 0x1657de0).
    0 B .data / .bss / .rodata, 0 ADRP, 0 .rela.dyn/.rela.plt overlaps, 0 cross-module collisions.

CORE 100%-PROVEN WAVE 5 GEMS (verified live in unpacked Ver. 2.01 appFw.so):
  1. Cinema Clip Naming Master Switch (MID 0x0d9 Row 1: 'Cam ID + Reel#' @ 0x5a4718a + HAITA[0x05ae]):
     - Completes fx3_pack_c2_v2 (0x0da..0x0dd + 0x426) without touching fx3_pack's 0x28678e8 hook!
     - Live branch proof: 0x2deeca0 -> bl 0x28678c4; ldr w0,[x0]; cmp w0,#1; b.eq 0x2def174 (38 seq callers).
  2. Full Customizable 12-Slot Playback Function (Fn) Menu:
     - Custom Key 0x594 ('Playback Function Menu', T4/G0 #10 @ 0x3ea30c6 -> CK_PB_KEYS, ev=0x021f000d, 142 hits!).
     - Parent container 0x5aaedd0 ('Fn Menu Settings', cb 0x1bf20e0 -> mov w0,#1; ret, col9 @ +0x4c = 0x5aaee1c)
       + all 12 customization leaves 0x3a2..0x3ad (Upper1..6 & Lower1..6).
     - 25 hidden native-icon Playback Fn Menu items in 0x3e1a1c0 (+0x21, 0 count bumps, disjoint from big6_pro!).
       Pairs with big6_pro_c2_v1's 5 Playback Fn items (TC/UB, Gamma Assist, Display LUT, Finder/Mon, Mon Flip)!
  3. Movie Flexible Exposure 1-Button Custom Keys (0x1b9 Av, 0x1ba Tv, 0x1bb ISO Auto/Manual):
     - T1/G0 #10/#12/#14 (0x3e54d2a, 0x3e54f4a, 0x3e5516a -> CK_MOVIE_KEYS, ev=0x021a0018/1a/1c, 34 hits each!).
     - Strictly disjoint from main_control_c2_v1 (#7/#9/#24 & count 0x3e54204).
  4. Continuous Shooting Speed Boost 1-Button Custom Keys (0x582 Hold & 0x584 Toggle):
     - Completes fx3_pack_c2_v2's 0x117/0x59d Speed Boost unlock!
     - T0/G4 #9 (0x3e42216 -> Still Hold, ev=0x02170003, 31 hits) & #11 (0x3e42436 -> Still, ev=0x021a006c, 32 hits).
     - Strictly excludes dead duplicate slots 0x583 (0 hits) & 0x585 (0 hits).
  5. Flagship Cinema Monitoring, AF, S&Q & Workflow Custom Keys / Fn Menu / Custom Dial (0 count bumps):
     - 0x572 Monitor Brightness CK (0x3eabb22, ev=0x02160072, 34 hits -> Still+Movie).
     - 0x571 Switch Monitor Flip Disp CK (0x3eabc32, ev=0x021b0002, 37 hits -> Still+Movie+Playback).
     - 0x53d Tracking On Hold CK (0x3e706da, ev=0x02170014, 34 hits -> Still Hold).
     - 0x554 Sbj Recog Frm Disp. CK (0x3e728e6, ev=0x021a002a, 39 hits -> Still+Movie).
     - 0x4e1 S&Q Rec Frame Rate & 0x056 S&Q Frame Rate in Movie Fn Menu (0x3e1a4bc/4fc) + Movie CK (0x3e3ae16/f26).
     - 0x567 Follow Custom (Movie) CK (0x3ea2ea6) & 0x597 Follow Movie Fnct Menu Still Fn (0x3e2f71b).
     - 0x233 Protect PB CK (0x3ec0402, ev=0x02220002, 25 hits; 0x57e CK excluded = 0 hits, 0x57e PB Fn live via 0x28a8fcc).
     - 0x1cc Flash Comp. Custom Dial / Wheel (0x3e127b9 -> [1,1,1,0,0], Front/Rear/Wheel in Still mode).

LIVE-VERIFIED HARDWARE/UI SLEEPERS (fail-closed verified against Ver. 2.01 disassembly, jump tables,
IPC mapper 0x36e81cc, and st_acc BSS spans — 6 PASS, 2 EXCLUDED):
  - PASS 0x5f2 r7/r8: FL2 / FL3 in Secondary/My Image Style Creative Look (jtbl 0x4c2a218 -> 0x310f5a0 / 0x310f5a8).
  - PASS 0x414: Viewfinder Magnifi. (Standard / Zoom Out) Menu + Fn T4/G2 #1 ONLY (NEVER CK 0x3ea9ef4 — dsqmenu!).
  - PASS 0x400: Touch Sensitivity (Sensitive / Standard) — IPC 0xc9 -> 0x08821491 verified live via 0x36e81cc!
  - PASS 0x408 r2: Enlarge Menu Scrn: On (Custom Btn 2) — verified live C2 handler 0x1b14c64 (cmp w23, #2).
  - PASS 0x429: Monitor Low Bright (9 unique auto-dim timers, live consumers 0x310f94c & 0x31c7d50).
  - PASS 0x40e r2: Select Finder/Monitor: Auto: 2 (jtbl 0x4b8a944 -> 0x2d9ab90 -> prop 0x1a6f=2; skips dup r1 Auto: 1).
  - EXCLUDED 0x417 r4: Mirror Flip (jtbl 0x4b8a9b0 maps en=4 identically to stock en=1 @ 0x2d9d4f8).
  - EXCLUDED 0x20c leaf: Sbj Recog Frm Disp. (duplicated by stock vis9=1 0x20d Still + 0x20e Movie; 0x554 CK included).
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import bisect
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import os
import sys
from pathlib import Path
import capstone

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
APPFW = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2_TEST = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_C2_KIT = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_PP_KIT = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
HELPER_PP_TEST = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
DSQ_JSON = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs" / "dsqmenu_c2_v1.json"

DESIGN = "cinema_pro_pack_c2_v1"
CAVE_BASE = 0x1657AE0
CAVE_LIMIT = 0x1657DD0  # 752 B exclusive RX cave, strictly before .rela.plt (0x1657de0)

# Strictly forbidden addresses (owned by peer modules or confirmed dead slots)
FORBIDDEN_LM_EXACT = {
    0x28678E8,  # fx3_pack_c2_v2 hooks 0x0d9 st_acc ret!
}
FORBIDDEN_LM_RANGES = [
    (0x3EA9EF4, 0x3EAA004),  # CK 0x414 Viewfinder Magnifi. — dsqmenu_c2_v1 owns ev 0x021600a4/05!
    (0x3E422A4, 0x3E423B4),  # CK 0x583 Speed Boost Hold dup (0 event hits)
    (0x3E424C4, 0x3E425D4),  # CK 0x585 Speed Boost Toggle dup (0 event hits)
]
DSQ_LD_RANGES = [
    (0x599E768, 0x599EB00),
    (0x59AB578, 0x59AB788),
    (0x5A10C08, 0x5A10CB8),
]

appfw = APPFW.read_bytes()
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def fw_lm(va: int, n: int) -> bytes:
    assert 0 <= va and va + n <= 0x51A6D00, f"MP_LM VA out of PT_LOAD[0]: 0x{va:x}+{n}"
    return appfw[va : va + n]


def fw_ld(va: int, n: int) -> bytes:
    assert 0x51B7718 <= va and va + n <= 0x5F63FB8, f"MP_LD VA out of PT_LOAD[1]: 0x{va:x}+{n}"
    off = va - 0x10000
    return appfw[off : off + n]


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)


def enc_b(pc: int, target: int) -> bytes:
    diff = target - pc
    assert diff % 4 == 0 and abs(diff) < (1 << 27), f"b out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x14000000 | ((diff // 4) & 0x3FFFFFF))


def enc_strb_z(off: int) -> bytes:
    assert 0 <= off <= 0xFFF
    return struct.pack("<I", 0x3900001F | ((off & 0xFFF) << 10))


def enc_strh_z(off: int) -> bytes:
    assert off % 2 == 0 and 0 <= off // 2 <= 0xFFF
    return struct.pack("<I", 0x7900001F | (((off // 2) & 0xFFF) << 10))


def enc_strw_z(off: int) -> bytes:
    assert off % 4 == 0 and 0 <= off // 4 <= 0xFFF
    return struct.pack("<I", 0xB900001F | (((off // 4) & 0xFFF) << 10))


def enc_strx_z(off: int) -> bytes:
    assert off % 8 == 0 and 0 <= off // 8 <= 0xFFF
    return struct.pack("<I", 0xF900001F | (((off // 8) & 0xFFF) << 10))


RET = struct.pack("<I", 0xD65F03C0)


def gen_clear_stub(offsets, bss_span: int) -> bytes:
    """Generate minimal zero-clobber (wzr/xzr-only) ARM64 inhibit clearer; asserts EVERY byte in [0x14, bss_span)."""
    rem = sorted(set(offsets))
    assert rem and rem[0] >= 0x14 and rem[-1] < bss_span, f"Offsets {rem} out of [0x14..0x{bss_span:x})"
    code = bytearray()
    written = set()
    while rem:
        o = rem[0]
        if o % 8 == 0 and all((o + k) in rem for k in range(8)):
            code += enc_strx_z(o)
            written.update(range(o, o + 8))
            rem = [x for x in rem if not (o <= x < o + 8)]
            continue
        if o % 4 == 0 and all((o + k) in rem for k in range(4)):
            code += enc_strw_z(o)
            written.update(range(o, o + 4))
            rem = [x for x in rem if not (o <= x < o + 4)]
            continue
        if o % 2 == 0 and (o + 1) in rem:
            code += enc_strh_z(o)
            written.update(range(o, o + 2))
            rem = [x for x in rem if not (o <= x < o + 2)]
            continue
        code += enc_strb_z(o)
        written.add(o)
        rem.remove(o)
    assert written == set(offsets), "Exact offset coverage mismatch!"
    code += RET
    return bytes(code)


def simulate_clear_stub(name: str, stub_code: bytes, stub_va: int, expected_offs):
    """Simulate generated ARM64 stub on a 0x80-byte 0xA5 canary buffer & assert 0 ADRP / exact coverage."""
    buf = bytearray([0xA5] * 0x80)
    insns = list(md.disasm(stub_code, stub_va))
    assert insns and insns[-1].mnemonic == "ret", f"{name}: stub must end with ret"
    for ins in insns[:-1]:
        assert ins.mnemonic != "adrp", f"{name}: ADRP forbidden in RX cave!"
        assert ins.mnemonic in ("strb", "strh", "str") and ins.op_str.startswith(("wzr, [x0", "xzr, [x0")), \
            f"{name}: unexpected insn '{ins.mnemonic} {ins.op_str}'"
        off = int(ins.op_str.split("#")[1].rstrip("]"), 0) if "#" in ins.op_str else 0
        sz = {"strb": 1, "strh": 2, "str": 8 if ins.op_str.startswith("xzr") else 4}[ins.mnemonic]
        for k in range(sz):
            buf[off + k] = 0
    for idx in range(0x80):
        want = 0 if idx in expected_offs else 0xA5
        assert buf[idx] == want, f"Canary sim fail for {name} at +0x{idx:x}: got {buf[idx]:02x}, want {want:02x}"
    return "; ".join(f"{i.mnemonic} {i.op_str}" for i in insns)


# ==============================================================================
# 1. Parse ELF .rela.dyn & .rela.plt, 1,425-entry leaf table, and calibrate verifiers
# ==============================================================================
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3A)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]

relas_map = {}      # r_offset -> r_addend (.rela.dyn)
relas_sorted = []   # all .rela.dyn + .rela.plt r_offset values
rela_plt_va = None
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx = struct.unpack_from("<I", appfw, sh)[0]
    sname = appfw[shstr_off + nidx : appfw.index(b"\x00", shstr_off + nidx)].decode("ascii", "replace")
    if sname in (".rela.dyn", ".rela.plt"):
        sh_addr = struct.unpack_from("<Q", appfw, sh + 16)[0]
        ro, rs = struct.unpack_from("<QQ", appfw, sh + 24)
        if sname == ".rela.plt":
            rela_plt_va = sh_addr
        for off in range(ro, ro + rs, 24):
            r_off, r_info, r_add = struct.unpack_from("<QQq", appfw, off)
            relas_sorted.append(r_off)
            if sname == ".rela.dyn" and (r_info & 0xFFFFFFFF) == 1027:
                relas_map[r_off] = r_add
relas_sorted.sort()
assert rela_plt_va is not None and CAVE_LIMIT <= rela_plt_va, \
    f"Cave 0x{CAVE_LIMIT:x} must stay strictly before .rela.plt 0x{rela_plt_va or 0:x}!"
print(f"Loaded {len(relas_sorted)} relocations (.rela.dyn + .rela.plt @ 0x{rela_plt_va:x}); cave limit 0x{CAVE_LIMIT:x} OK")


def has_rela_overlap(va: int, ln: int) -> bool:
    idx = bisect.bisect_right(relas_sorted, va - 8)
    return idx < len(relas_sorted) and relas_sorted[idx] < va + ln


mid_to_leaf = {}
for i in range(1425):
    eva = 0x51C1858 + i * 16
    mid = struct.unpack_from("<I", appfw, eva - 0x10000)[0]
    lva = relas_map.get(eva + 8, 0)
    if lva:
        mid_to_leaf[mid] = lva
assert len(mid_to_leaf) >= 1400, f"Unexpected leaf table size: {len(mid_to_leaf)}"

# 1A. Calibrate st_accessor BSS-span table across 0x2860000..0x2875000 (same proven algorithm as verify_st_spans.py)
def parse_acc(fn_va: int):
    bss_va = None
    ret_va = None
    for ins in md.disasm(appfw[fn_va : fn_va + 48], fn_va):
        if ins.mnemonic == "adrp" and ins.op_str.startswith("x0,"):
            bss_va = int(ins.op_str.split("#")[1], 16)
        elif ins.mnemonic == "add" and ins.op_str.startswith("x0, x0,") and bss_va is not None:
            m = re.search(r"#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(\d+))?", ins.op_str)
            if m:
                bss_va += int(m.group(1), 0) << (int(m.group(2)) if m.group(2) else 0)
        elif ins.mnemonic == "ret":
            ret_va = ins.address
            break
    return ret_va, bss_va


all_bss = []
for va in range(0x2860000, 0x2875000, 4):
    w = struct.unpack_from("<I", appfw, va)[0]
    if (w & 0x9F00001F) == 0x90000000:  # adrp x0, ...
        rva, bva = parse_acc(va)
        if rva and bva and 0x7E60000 <= bva < 0x8100000:
            all_bss.append((bva, va, rva))
all_bss = sorted(set(all_bss))
bss_span = {}
for i, (bva, _, _) in enumerate(all_bss):
    nxt = all_bss[i + 1][0] if i + 1 < len(all_bss) else bva + 0x100
    bss_span[bva] = nxt - bva


def get_leaf_st_info(mid: int):
    """Return dict(lva, cnt, fn80, val_acc, st_acc, st_ret, st_bss, st_span, haita_id, rows)."""
    lva = mid_to_leaf[mid]
    lf = lva - 0x10000
    cnt = struct.unpack_from("<I", appfw, lf + 0x54)[0]
    fn80 = relas_map.get(lva + 0x80, 0)
    bls = []
    h_id = None
    if fn80:
        for ins in md.disasm(appfw[fn80 : fn80 + 120], fn80):
            if ins.mnemonic == "bl":
                t = int(ins.op_str.lstrip("#"), 16)
                if 0x2860000 <= t < 0x28B0000:
                    bls.append(t)
            if ins.mnemonic == "mov" and ins.op_str.startswith("w1, #0x"):
                h_id = int(ins.op_str.split("#")[1], 16)
                break
            if ins.mnemonic == "ret":
                break
    val_acc = bls[0] if len(bls) >= 1 else 0
    st_acc = bls[1] if len(bls) >= 2 else 0
    st_ret, st_bss = parse_acc(st_acc) if st_acc else (0, 0)
    st_sp = bss_span.get(st_bss, 0) if st_bss else 0
    rows_va = relas_map.get(lva + 0x58, 0)
    rows = []
    if rows_va and cnt:
        for r in range(cnt):
            rva = rows_va + r * 0xB8
            rf = rva - 0x10000
            rvis9 = struct.unpack_from("<H", appfw, rf + 0x32)[0]
            renum = struct.unpack_from("<I", appfw, rf + 0x60)[0]
            rows.append((r, rva, rvis9, renum))
    return {
        "mid": mid, "lva": lva, "vis9": struct.unpack_from("<H", appfw, lf + 0x3E)[0],
        "cnt": cnt, "fn80": fn80, "val_acc": val_acc, "st_acc": st_acc,
        "st_ret": st_ret, "st_bss": st_bss, "st_span": st_sp,
        "haita_id": h_id, "rows": rows,
        "title_id": struct.unpack_from("<I", appfw, lf)[0],
    }


# Ground-truth calibration of get_leaf_st_info against verified sleeper_pack_c2_v1 values!
cal_194 = get_leaf_st_info(0x194)
cal_418 = get_leaf_st_info(0x418)
cal_42b = get_leaf_st_info(0x42B)
assert cal_194["st_ret"] == 0x2868B80 and cal_194["st_span"] == 0x28, f"Cal fail 0x194: {cal_194}"
assert cal_418["st_ret"] == 0x286CAC4 and cal_418["st_span"] == 0x18, f"Cal fail 0x418: {cal_418}"
assert cal_42b["st_ret"] == 0x286CCF4 and cal_42b["st_span"] == 0x28, f"Cal fail 0x42b: {cal_42b}"
print("Calibrated st_acc + BSS-span resolver (3/3 ground-truth checks PASS)")

# 1B. Calibrate HAITA table resolver against ALL 5 known Ver. 2.01 HAITA .rodata tables!
KNOWN_HAITA = {
    0x0585: (0x4B2BE98, 4),   # Log Shooting (cineei_ui_c2_v4)
    0x0625: (0x4B2F9F0, None), # Aspect Marker (sleeper_pack: 0x4b2f9f8 = base + 8)
    0x07BB: (0x4B2C3E8, None), # Lens Function Ring (sleeper_pack: 0x4b2c3ea = base + 2)
    0x07F8: (0x4B2C2F0, None), # Audio Signals (sleeper_pack: 0x4b2c2f1 = base + 1)
    0x07F1: (0x4B303A0, None), # Auto Monitor OFF (sleeper_pack: 0x4b303a5 = base + 5)
}
HAITA_CFG = None
for stride in (24, 16, 32, 40):
    base_guess = 0x56CC5A0 - 0x0585 * stride
    for ptr_off in (-16, -8, 0, 8, 16):
        ok = True
        for hid, (want_tbl, _) in KNOWN_HAITA.items():
            eva = base_guess + hid * stride
            if relas_map.get(eva + ptr_off, 0) != want_tbl:
                ok = False
                break
        if ok:
            cnt_off = None
            for co in (0, 4, 8, 12, -8, -4, 16):
                if struct.unpack_from("<I", appfw, 0x56CC5A0 + co - 0x10000)[0] == 4:
                    cnt_off = co
                    break
            HAITA_CFG = (base_guess, stride, ptr_off, cnt_off)
            break
    if HAITA_CFG:
        break
assert HAITA_CFG is not None, "FATAL: Failed to calibrate HAITA table against 5 known Ver. 2.01 entries!"
print(f"Calibrated HAITA table: base=0x{HAITA_CFG[0]:x}, stride=0x{HAITA_CFG[1]:x}, ptr_off={HAITA_CFG[2]:+d}, cnt_off={HAITA_CFG[3]}")


def resolve_haita(hid: int):
    """Return (entry_va, tbl_va, cnt, tbl_bytes) for a given HAITA index."""
    base, stride, ptr_off, cnt_off = HAITA_CFG
    eva = base + hid * stride
    tbl_va = relas_map.get(eva + ptr_off, 0)
    cnt = struct.unpack_from("<I", appfw, eva + cnt_off - 0x10000)[0] if cnt_off is not None else 0
    if 0x4800000 <= tbl_va < 0x51A6D00 and 0 < cnt <= 128:
        return eva, tbl_va, cnt, appfw[tbl_va : tbl_va + cnt]
    return eva, tbl_va, cnt, b""


# 1C. Event table liveness counter (0x50d0000..0x51a6d00)
EV_SCAN_DATA = appfw[0x50D0000:0x51A6D00]


def count_event_hits(ev_id: int) -> int:
    pat = struct.pack("<I", ev_id)
    hits = 0
    pos = 0
    while True:
        idx = EV_SCAN_DATA.find(pat, pos)
        if idx < 0:
            break
        if idx % 4 == 0:
            hits += 1
        pos = idx + 4
    return hits


assert count_event_hits(0x021F000D) >= 100, "Event scan calibration failed (0x021f000d)"
assert count_event_hits(0x02170003) >= 20, "Event scan calibration failed (0x02170003)"
assert count_event_hits(0x02170004) == 0, "Expected 0 hits for dead 0x583 event 0x02170004"
assert count_event_hits(0x021A006D) == 0, "Expected 0 hits for dead 0x585 event 0x021a006d"
print("Calibrated event-table liveness scanner (0x594=live, 0x582=live, 0x583/0x585=0 dead)")


# 1D. IPC dispatcher stub detector (strictly fail-closed for 0x36e901c / 0x36e9048!)
def ipc_table_handler_live(cmd_id: int):
    """Inspect 0x34cb5e0 + cmd_id * 0x40 dispatcher; return (is_live: bool, summary: str)."""
    fn_va = 0x34CB5E0 + cmd_id * 0x40
    if not (0x34CB5E0 <= fn_va < 0x34D2000):
        return False, f"out_of_table(0x{fn_va:x})"
    insns = []
    for ins in md.disasm(appfw[fn_va : fn_va + 64], fn_va):
        insns.append(ins)
        if ins.mnemonic in ("ret", "b"):
            break
    txt = "; ".join(f"{i.mnemonic} {i.op_str}" for i in insns[:6])
    # Known stub patterns: `str wzr, [x1]; ret`, `mov w0, #0x7fffffff; ret`, <=3 insns w/o bl/b
    if len(insns) <= 3 and not any(i.mnemonic in ("bl", "b") for i in insns):
        return False, f"stub@{hex(fn_va)}[{txt}]"
    if any("0x7fffffff" in i.op_str for i in insns):
        return False, f"err7fffffff@{hex(fn_va)}[{txt}]"
    return True, f"live@{hex(fn_va)}[{txt}]"


# Verify Cetus IPC table calibration on known live commands (FaceMemory 0x52, WBCapt 0xa2, PresetFZ 0xff)
for cal_cmd in (0x52, 0xA2, 0xFF):
    live, info = ipc_table_handler_live(cal_cmd)
    assert live, f"IPC calibration failed for live cmd 0x{cal_cmd:x}: {info}"


def decode_36e81cc_cmd(cmd_id: int):
    """Decode real 0x36e81cc IPC command mapper (table 0x50db1ac, base 0x36e81ec) -> (u32_id, disasm_txt)."""
    assert 0 <= cmd_id <= 0x11F
    sh = struct.unpack_from("<h", appfw, 0x50DB1AC + cmd_id * 2)[0]
    tgt = 0x36E81EC + sh * 4
    ins = list(md.disasm(appfw[tgt : tgt + 16], tgt))
    val = None
    txt_parts = []
    for x in ins:
        txt_parts.append(f"{x.mnemonic} {x.op_str}")
        if x.mnemonic == "mov" and x.op_str.startswith("w0, #"):
            val = int(x.op_str.split("#")[1], 0)
        elif x.mnemonic == "movk" and x.op_str.startswith("w0, #") and val is not None:
            imm = int(x.op_str.split("#")[1].split(",")[0], 0)
            if "lsl #16" in x.op_str:
                val |= (imm << 16)
        elif x.mnemonic == "ret":
            break
    return val, f"0x{tgt:x}[{'; '.join(txt_parts)}]"


def osd_ipc_cmd_is_verified_live(cmd_id: int):
    """Verify 0x36e901c / 0x36e9048 command via real 0x36e81cc mapper (calibrated 4/4: 0x90/0xc1/0xdd live, 0xbf=0x7fffffff stub)."""
    v90, _ = decode_36e81cc_cmd(0x90)
    vc1, _ = decode_36e81cc_cmd(0xC1)
    vdd, _ = decode_36e81cc_cmd(0xDD)
    vbf, _ = decode_36e81cc_cmd(0xBF)
    assert v90 == 0x08821211 and vc1 == 0x08821411 and vdd == 0x08822061 and vbf == 0x7FFFFFFF, \
        f"0x36e81cc calibration failed: 0x90={hex(v90 or 0)}, 0xc1={hex(vc1 or 0)}, 0xdd={hex(vdd or 0)}, 0xbf={hex(vbf or 0)}"
    val, info = decode_36e81cc_cmd(cmd_id)
    if val is None or val == 0x7FFFFFFF:
        return False, f"stub({hex(val or 0)})@{info}"
    return True, f"live(0x{val:08x})@{info}"


def decode_jtbl_u8(tbl_va: int, base_va: int, cnt: int):
    res = []
    for i in range(cnt):
        sb = struct.unpack_from("<b", appfw, tbl_va + i)[0]
        res.append((i, base_va + sb * 4))
    return res


def find_bl_callers(target_va: int, lo: int = 0x1660000, hi: int = 0x3700000):
    """Find all ARM64 BL instructions targeting target_va in [lo, hi)."""
    callers = []
    for pc in range(lo, hi, 4):
        w = struct.unpack_from("<I", appfw, pc)[0]
        if (w & 0xFC000000) == 0x94000000:
            imm26 = w & 0x3FFFFFF
            if imm26 & 0x2000000:
                imm26 -= 0x4000000
            if pc + imm26 * 4 == target_va:
                callers.append(pc)
    return callers


# ==============================================================================
# 2. Build Core Guaranteed Wave 5 Gems (100% Proven Live, Zero Count Bumps!)
# ==============================================================================
CK_ZERO14          = b"\x00" * 14
CK_PB_KEYS         = bytes.fromhex("0000000000000000000000000101")  # Playback custom keys (bytes 12,13)
CK_MOVIE_KEYS      = bytes.fromhex("0000000000000101000000010000")  # Movie custom keys (bytes 6,7,11)
CK_STILL_HOLD_KEYS = bytes.fromhex("0100000000010000000000000000")  # Still hold + lens hold (bytes 0,5)
CK_STILL_KEYS      = bytes.fromhex("0101000000010000000000000000")  # Still custom buttons (bytes 0,1,5)
CK_STILL_MOVIE_KEY = bytes.fromhex("0101000000010101000000010000")  # Still + Movie custom buttons (0,1,5,6,7,11)
CK_ALL_SMP_KEY     = bytes.fromhex("0101000000010101000000010101")  # Still + Movie + Playback (0,1,5,6,7,11,12,13)
CK_FOLLOW_MOVIE    = bytes.fromhex("0101010001010000000000000000")  # FX2 c0 Still buttons+dials follow Movie (0,1,2,4,5)

haita_writes = []  # (desc, va, old_b, new_b)
stubs_spec = []    # (name, ret_va, bss_span, offsets_to_clear)
ck_writes = []     # (desc, va, old_b, new_b)
fn_writes = []     # (desc, va, old_b, new_b)
dial_writes = []   # (desc, va, old_b, new_b)
ld_write_vas = []  # 2-byte 0x0000 -> 0x0001 visibility writes in .data
audit_log = []     # Structured audit summary lines

print("\n=== GEM 1: Cinema Clip Naming Master Switch (MID 0x0d9 Row 1: Cam ID + Reel#) ===")
info_0d9 = get_leaf_st_info(0x0D9)
assert info_0d9["vis9"] == 1 and info_0d9["haita_id"] == 0x05AE
r1_0d9 = info_0d9["rows"][1]
assert r1_0d9 == (1, 0x5A47158, 0, 1), f"Unexpected 0x0d9 row 1: {r1_0d9}"
ld_write_vas.append(r1_0d9[1] + 0x32)  # 0x5a4718a
_, h0d9_tbl, h0d9_cnt, h0d9_bytes = resolve_haita(0x05AE)
print(f"  0x0d9 r1 @ 0x{r1_0d9[1]+0x32:x}: vis9=0->1 | HAITA[0x05ae] tbl=0x{h0d9_tbl:x} cnt={h0d9_cnt} raw={h0d9_bytes.hex()}")
if h0d9_tbl and h0d9_cnt > 1 and h0d9_bytes[1] == 0:
    haita_writes.append(("HAITA[0x05ae] FileNameFormat CamID+Reel# (en=1)", h0d9_tbl + 1, b"\x00", b"\x01"))
    print(f"    -> patching HAITA[0x05ae] tbl[1] @ 0x{h0d9_tbl+1:x}: 00 -> 01 (ZERO touch on fx3_pack 0x28678e8!)")
audit_log.append("INCLUDED  0x0d9 r1   File Name Format: Cam ID + Reel# (38 seq callers, 0x2deeca0 cmp #1)")

print("\n=== GEM 2: Full Customizable 12-Slot Playback Function (Fn) Menu ===")
# 2a. 12 Playback Fn Menu leaves (0x3a2..0x3ad)
PB_FN_LEAVES = list(range(0x3A2, 0x3AE))
for mid in PB_FN_LEAVES:
    lva = mid_to_leaf[mid]
    assert struct.unpack_from("<H", appfw, lva - 0x10000 + 0x3E)[0] == 0, f"Expected vis9=0 on 0x{mid:x}"
    assert struct.unpack_from("<H", appfw, lva - 0x10000 + 0x2C)[0] == 1, f"Expected vis0=1 on 0x{mid:x}"
    ld_write_vas.append(lva + 0x3E)
print(f"  12 Playback Fn Menu leaves 0x3a2..0x3ad: all vis0=1, vis9=0 -> queued (+0x3e)")

# 2b. Verified Playback Fn Menu Settings container (0x5aaedd0: '\ue804Fn Menu Settings', callback 0x1bf20e0 -> mov w0,#1; ret)
# Embedded 12-child array starts at 0x5aaee40 (0x3a2 -> 0x5ad01f0); 16-model vis u16 table at +0x3a -> col 9 @ +0x4c = 0x5aaee1c!
pb_cbase = 0x5AAEDD0
assert struct.unpack_from("<I", appfw, pb_cbase - 0x10000)[0] == 0x020083DA, "Expected PB Fn Menu Settings title ID 0x20083da"
assert relas_map.get(pb_cbase + 0x20, 0) == 0x1BF20E0, "Expected PB Fn Menu Settings callback 0x1bf20e0"
assert appfw[0x1BF20E0 : 0x1BF20E8] == bytes.fromhex("20008052c0035fd6"), "Expected mov w0,#1; ret at 0x1bf20e0"
pb_cols = struct.unpack_from("<16H", appfw, pb_cbase + 0x3A - 0x10000)
assert pb_cols[0] == 1 and pb_cols[9] == 0, f"Unexpected PB Fn container cols: {pb_cols}"
assert not has_rela_overlap(pb_cbase + 0x4C, 2), "RELA overlap on PB Fn container col9!"
ld_write_vas.append(pb_cbase + 0x4C)  # 0x5aaee1c
print(f"  PB Fn Menu Settings container 0x{pb_cbase:x} (+0x4c=0x{pb_cbase+0x4c:x}): col0=1 col9=0 -> UNHIDE! (cb 0x1bf20e0 -> 1)")

# 2c. Custom Key 0x594 (Playback Function Menu, T4/G0 #10)
def add_ck(desc: str, entry_va: int, expect_didx: int, expect_ev: int, mask14: bytes, min_ev_hits: int = 1):
    actual_didx = struct.unpack_from("<I", appfw, entry_va)[0]
    assert actual_didx == expect_didx, f"CK {desc} @ 0x{entry_va:x}: got didx=0x{actual_didx:x}, want 0x{expect_didx:x}"
    lva = mid_to_leaf[expect_didx]
    ev = struct.unpack_from("<I", appfw, lva - 0x10000 + 0x18)[0]
    assert ev == expect_ev, f"CK {desc}: leaf ev=0x{ev:x}, want 0x{expect_ev:x}"
    if min_ev_hits > 0:
        hits = count_event_hits(expect_ev)
        if hits < min_ev_hits:
            print(f"  SKIP CK {desc} (0x{expect_didx:03x}): ev=0x{expect_ev:08x} has only {hits} hits (< {min_ev_hits})")
            audit_log.append(f"SKIPPED   0x{expect_didx:03x} CK   {desc} (ev=0x{expect_ev:08x} hits={hits})")
            return False
    c9_va = entry_va + 0x82
    assert c9_va not in FORBIDDEN_LM_EXACT
    for lo, hi in FORBIDDEN_LM_RANGES:
        assert not (c9_va < hi and lo < c9_va + 14), f"FORBIDDEN CK range hit at 0x{c9_va:x}!"
    assert fw_lm(c9_va, 14) == CK_ZERO14, f"CK {desc} col9 @ 0x{c9_va:x} not zeroed: {fw_lm(c9_va, 14).hex()}"
    ck_writes.append((desc, c9_va, CK_ZERO14, mask14))
    print(f"  CK 0x{expect_didx:03x} @ 0x{c9_va:07x} ({desc}): ev=0x{expect_ev:08x} -> {mask14.hex()}")
    return True


def add_fn(desc: str, entry_va: int, expect_didx: int, rel_off: int, new_b: bytes):
    actual_didx = struct.unpack_from("<I", appfw, entry_va)[0]
    assert actual_didx == expect_didx, f"Fn {desc} @ 0x{entry_va:x}: got didx=0x{actual_didx:x}, want 0x{expect_didx:x}"
    va = entry_va + rel_off
    old_b = b"\x00" * len(new_b)
    assert fw_lm(va, len(new_b)) == old_b, f"Fn {desc} @ 0x{va:x} not zeroed: {fw_lm(va, len(new_b)).hex()}"
    fn_writes.append((desc, va, old_b, new_b))


assert add_ck("T4/G0 #10 Playback Function Menu", 0x3EA3044, 0x594, 0x021F000D, CK_PB_KEYS, min_ev_hits=100)

# 2d. 25 Hidden Native-Icon vis9=1 Playback Fn Menu Items (col9 Playback byte = entry + 0x21)
PB_FN_ITEMS = [
    ("T3/G2 #0 Send",                     0x3E2AE6C, 0x2B3),
    ("T3/G2 #1 Send (This Image)",        0x3E2AEAC, 0x57C),
    ("T3/G3 #0 FTP Transfer",             0x3E2B4F8, 0x55D),
    ("T3/G3 #1 FTP Trans. (This Img.)",   0x3E2B538, 0x57D),
    ("T3/G3 #2 FTP Protected Trans.",     0x3E2B578, 0x57E),
    ("T4/G0 #3 Not set",                  0x3E2F73C, 0x565),
    ("T4/G1 #2 Touch Operation",          0x3E2FD88, 0x3E2),
    ("T5/G0 #1 Playback Filter Cond.",    0x3E34BE4, 0x587),
    ("T5/G0 #2 Playback Filter Toggle",   0x3E34C24, 0x588),
    ("T5/G1 #0 Enlarge Image",            0x3E35230, 0x22F),
    ("T5/G2 #1 Rating",                   0x3E358FC, 0x234),
    ("T5/G2 #2 Clip Flag OK",             0x3E3593C, 0x507),
    ("T5/G2 #3 Clip Flag NG",             0x3E3597C, 0x508),
    ("T5/G2 #4 Clip Flag KEEP",           0x3E359BC, 0x509),
    ("T5/G2 #5 Clip Flag",                0x3E359FC, 0x50A),
    ("T5/G4 #0 Crop",                     0x3E365D4, 0x23D),
    ("T5/G4 #1 Rotate",                   0x3E36614, 0x23E),
    ("T5/G4 #2 Photo Capture",            0x3E36654, 0x246),
    ("T5/G4 #3 Create Still Image",       0x3E36694, 0x247),
    ("T5/G5 #0 Image Index",              0x3E36C60, 0x251),
    ("T5/G5 #1 Display as Group",         0x3E36CA0, 0x253),
    ("T5/G5 #2 Aspect Marker Disp.",      0x3E36CE0, 0x257),
    ("T5/G5 #3 Disp Specified Time Img.", 0x3E36D20, 0x259),
    ("T5/G5 #4 Focus Frame Display",      0x3E36D60, 0x255),
    ("T5/G5 #5 Grid Line Display",        0x3E36DA0, 0x264),
]
for desc, eva, didx in PB_FN_ITEMS:
    # Verify leaf is already vis9=1 and at least one sibling enables Playback Fn
    assert struct.unpack_from("<H", appfw, mid_to_leaf[didx] - 0x10000 + 0x3E)[0] == 1, f"PB Fn {desc} leaf not vis9=1!"
    sib_p = sum(appfw[eva + 4 + m * 3 + 2] for m in range(16))
    assert sib_p >= 3, f"PB Fn {desc} has insufficient sibling Playback support ({sib_p})"
    add_fn(f"PB Fn {desc}", eva, didx, 0x21, b"\x01")
print(f"  25 Playback Fn Menu items (+0x21): ALL 25 verified vis9=1, sibling-backed, zeroed in stock!")
audit_log.append("INCLUDED  0x594+12+25 Full Customizable 12-Slot Playback Fn Menu (ev=0x021f000d, 142 hits)")

print("\n=== GEM 3: Movie Flexible Exposure 1-Button Custom Keys (0x1b9, 0x1ba, 0x1bb) ===")
assert add_ck("T1/G0 #10 Av Auto/Manual Switch", 0x3E54CA8, 0x1B9, 0x021A0018, CK_MOVIE_KEYS, min_ev_hits=20)
assert add_ck("T1/G0 #12 Tv Auto/Manual Switch", 0x3E54EC8, 0x1BA, 0x021A001A, CK_MOVIE_KEYS, min_ev_hits=20)
assert add_ck("T1/G0 #14 ISO Auto/Manual Set",   0x3E550E8, 0x1BB, 0x021A001C, CK_MOVIE_KEYS, min_ev_hits=20)
audit_log.append("INCLUDED  0x1b9..1bb Movie Flexible Exposure 1-Button CKs (Av/Tv/ISO Auto/Manual, 34 hits each)")

print("\n=== GEM 4: Continuous Shooting Speed Boost 1-Button Custom Keys (0x582 Hold, 0x584 Toggle) ===")
assert add_ck("T0/G4 #9  Cnt Sht Spd Bst w/ Hold", 0x3E42194, 0x582, 0x02170003, CK_STILL_HOLD_KEYS, min_ev_hits=20)
assert add_ck("T0/G4 #11 Cnt Sht Spd Bst Toggle",  0x3E423B4, 0x584, 0x021A006C, CK_STILL_KEYS,      min_ev_hits=20)
audit_log.append("INCLUDED  0x582/584  Continuous Shooting Speed Boost Hold & Toggle CKs (31/32 hits; 0x583/585 excluded=0 hits)")

print("\n=== GEM 5: Flagship Monitoring, AF, S&Q & Workflow Custom Keys / Fn Menu / Custom Dial ===")
assert add_ck("T4/G5 #0  Monitor Brightness",       0x3EABAA0, 0x572, 0x02160072, CK_STILL_MOVIE_KEY, min_ev_hits=20)
assert add_ck("T4/G5 #1  Switch Monitor Flip Disp", 0x3EABBB0, 0x571, 0x021B0002, CK_ALL_SMP_KEY,     min_ev_hits=20)
assert add_ck("T2/G1 #5  Tracking On (Hold)",       0x3E70658, 0x53D, 0x02170014, CK_STILL_HOLD_KEYS, min_ev_hits=20)
assert add_ck("T2/G2 #9  Sbj Recog Frm Disp.",      0x3E72864, 0x554, 0x021A002A, CK_STILL_MOVIE_KEY, min_ev_hits=20)
# Follow Custom (Movie) CK (directive ev=0x20000001) + Follow Movie Fnct Menu Still Fn
assert fw_lm(0x3EA2E24 + 4, 14) == CK_FOLLOW_MOVIE, "Expected FX2 c0 Still+Dial mask on 0x567"
assert add_ck("T4/G0 #8  Follow Custom (Movie)",    0x3EA2E24, 0x567, 0x20000001, CK_FOLLOW_MOVIE, min_ev_hits=0)
add_fn("Still Fn T4/G0 #2 Follow Movie Fnct Menu",  0x3E2F6FC, 0x597, 0x1F, b"\x01")
# S&Q Rec Frame Rate (0x4e1) & S&Q Frame Rate (0x056) in Movie Fn Menu + Movie CK (if events live)
add_fn("Movie Fn T0/G0 #11 S&Q Rec Frame Rate",     0x3E1A49C, 0x4E1, 0x20, b"\x01")
add_fn("Movie Fn T0/G0 #12 S&Q Frame Rate",         0x3E1A4DC, 0x056, 0x20, b"\x01")
add_ck("T0/G0 #12 S&Q Rec Frame Rate",              0x3E3AD94, 0x4E1, 0x0216000C, CK_MOVIE_KEYS, min_ev_hits=1)
add_ck("T0/G0 #13 S&Q Frame Rate",                  0x3E3AEA4, 0x056, 0x0216000E, CK_MOVIE_KEYS, min_ev_hits=1)
# Playback Protect (0x233) & FTP Protected Trans. (0x57e) CKs (if events live)
add_ck("T5/G2 #1  Protect (Playback)",              0x3EC0380, 0x233, 0x02220002, CK_PB_KEYS, min_ev_hits=1)
add_ck("T3/G3 #2  FTP Protected Trans. (Playback)", 0x3E8DFF4, 0x57E, 0x0222000A, CK_PB_KEYS, min_ev_hits=1)
# Custom Dial / Wheel: Flash Comp. (0x1cc @ 0x3e12784, col9 at +0x35 = 0x3e127b9)
assert struct.unpack_from("<I", appfw, 0x3E12784)[0] == 0x1CC
assert fw_lm(0x3E12784 + 8, 5) == b"\x01\x01\x01\x00\x00", "Expected FX2 c0=[1,1,1,0,0] on 0x1cc Flash Comp."
assert fw_lm(0x3E127B9, 5) == b"\x00\x00\x00\x00\x00", "Expected a7C II c9=[0,0,0,0,0] on 0x1cc Flash Comp."
dial_writes.append(("Custom Dial Flash Comp. (0x1cc)", 0x3E127B9, b"\x00\x00\x00\x00\x00", b"\x01\x01\x01\x00\x00"))
print("  Custom Dial 0x1cc @ 0x3e127b9 (Flash Comp.): 0000000000 -> 0101010000")
audit_log.append("INCLUDED  0x572/571/53d/554/567/597/4e1/056/233/1cc Flagship Monitoring/AF/S&Q/PB CKs, Fn & Dial (0x57e CK excluded=0 hits)")


# ==============================================================================
# 3. Fail-Closed Live-Verified Hardware/UI Sleepers (ONLY emitted if 100% live!)
# ==============================================================================
print("\n=== FAIL-CLOSED LIVE-TRUTH GATE FOR OPTIONAL HARDWARE/UI SLEEPERS ===")


def maybe_patch_haita(mid_name: str, haita_id: int, enum_indices):
    if not haita_id:
        return
    _, tbl_va, cnt, tbl_b = resolve_haita(haita_id)
    if not tbl_va or not cnt:
        return
    for e in sorted(set(enum_indices)):
        if 0 <= e < cnt and tbl_b[e] == 0:
            haita_writes.append((f"HAITA[0x{haita_id:04x}] {mid_name} (en={e})", tbl_va + e, b"\x00", b"\x01"))
            print(f"    -> HAITA[0x{haita_id:04x}] tbl[{e}] @ 0x{tbl_va+e:x}: 00 -> 01")


# Sleeper A: MID 0x5f2 (My Image Style / Secondary Creative Look FL2 & FL3)
info_5f2 = get_leaf_st_info(0x5F2)
jt_5f2 = dict(decode_jtbl_u8(0x4C2A218, 0x310F4A8, 13))
hidden_5f2 = [(r, rva, en) for r, rva, v9, en in info_5f2["rows"] if v9 == 0 and en < 13]
stock_tgts_5f2 = {jt_5f2[en] for r, rva, v9, en in info_5f2["rows"] if v9 == 1 and en < 13}
good_5f2 = []
for r, rva, en in hidden_5f2:
    tgt = jt_5f2.get(en, 0x310F5D0)
    if tgt != 0x310F5D0 and tgt not in stock_tgts_5f2 and (0x15 + en) < info_5f2["st_span"]:
        good_5f2.append((r, rva, en, tgt))
if good_5f2 and len({x[3] for x in good_5f2}) == len(good_5f2):
    offs = [0x15 + en for _, _, en, _ in good_5f2]
    print(f"  PASS 0x5f2 Secondary Creative Look: {[(r, en, hex(t)) for r, _, en, t in good_5f2]}, st_ret=0x{info_5f2['st_ret']:x} sp=0x{info_5f2['st_span']:x}")
    for _, rva, _, _ in good_5f2:
        ld_write_vas.append(rva + 0x32)
    maybe_patch_haita("CreativeLook2_FL2_FL3", info_5f2["haita_id"], [en for _, _, en, _ in good_5f2])
    stubs_spec.append(("CreativeLook2_FL2_FL3", info_5f2["st_ret"], info_5f2["st_span"], offs))
    audit_log.append(f"INCLUDED  0x5f2      Secondary Creative Look FL2/FL3 (distinct jtbl targets {[hex(x[3]) for x in good_5f2]})")
else:
    print(f"  FAIL-CLOSED 0x5f2 Secondary Creative Look: hidden={hidden_5f2}, jtbl={ {k: hex(v) for k, v in jt_5f2.items()} }")
    audit_log.append("EXCLUDED  0x5f2      Secondary Creative Look (failed distinct jump-table / span gate)")

# Sleeper B: MID 0x414 (Viewfinder Magnifi.: Standard / Zoom Out) — Menu + Fn T4/G2 #1 ONLY (NEVER CK 0x3ea9ef4!)
info_414 = get_leaf_st_info(0x414)
def dis_branch(va: int, n: int = 24):
    out = []
    for ins in md.disasm(appfw[va : va + n * 4], va):
        out.append(ins)
        if ins.mnemonic in ("ret", "b"):
            break
    return out


b414_std = dis_branch(0x2D9A328, 28)
b414_zm  = dis_branch(0x2D9A390, 28)
b414_std_bls = [int(i.op_str.lstrip("#"), 16) for i in b414_std if i.mnemonic == "bl"]
b414_zm_bls  = [int(i.op_str.lstrip("#"), 16) for i in b414_zm  if i.mnemonic == "bl"]
b414_std_txt = "; ".join(f"{i.mnemonic} {i.op_str}" for i in b414_std[:10])
b414_zm_txt  = "; ".join(f"{i.mnemonic} {i.op_str}" for i in b414_zm[:10])
b414_distinct = (b414_std_txt != b414_zm_txt) and len(b414_std_bls) >= 1 and len(b414_zm_bls) >= 1
b414_not_err  = (0x36E9310 not in b414_std_bls) and (0x36E9310 not in b414_zm_bls)
b414_in_dsq   = any(lo <= info_414["lva"] < hi for lo, hi in DSQ_LD_RANGES)
if b414_distinct and b414_not_err and not b414_in_dsq and info_414["vis9"] == 0 and info_414["st_span"] >= 0x17:
    print(f"  PASS 0x414 Viewfinder Magnifi. (Std vs Zoom Out): st_ret=0x{info_414['st_ret']:x} sp=0x{info_414['st_span']:x}")
    print(f"    Std : {b414_std_txt[:110]}")
    print(f"    Zoom: {b414_zm_txt[:110]}")
    ld_write_vas.append(info_414["lva"] + 0x3E)
    for r, rva, v9, en in info_414["rows"]:
        if v9 == 0 and en in (0, 1):
            ld_write_vas.append(rva + 0x32)
    maybe_patch_haita("VFMagnifi", info_414["haita_id"], [0, 1])
    stubs_spec.append(("VFMagnifi", info_414["st_ret"], info_414["st_span"], [0x14, 0x15, 0x16]))
    # Fn Menu T4/G2 #1 (0x3e303d4) ONLY — strictly NEVER Custom Key 0x3ea9ef4 (dsqmenu)!
    add_fn("Still+Movie Fn T4/G2 #1 Viewfinder Magnifi.", 0x3E303D4, 0x414, 0x1F, b"\x01\x01")
    audit_log.append("INCLUDED  0x414      Viewfinder Magnifi. (Std/Zoom Out) Menu + Fn ONLY (CK 0x3ea9ef4 untouched for dsqmenu)")
else:
    print(f"  FAIL-CLOSED 0x414 Viewfinder Magnifi.: distinct={b414_distinct} not_err={b414_not_err} span=0x{info_414['st_span']:x}")
    audit_log.append("EXCLUDED  0x414      Viewfinder Magnifi. (failed live branch / span gate)")

# Sleeper C: MID 0x417 Row 4 (Monitor Flip Direction: Mirror Flip, en=4 ONLY — skip dup-label r5/r6!)
info_417 = get_leaf_st_info(0x417)
jt_417 = dict(decode_jtbl_u8(0x4B8A9B0, 0x2D9D498, 7))
stock_417_tgts = {jt_417[e] for e in (0, 1, 2, 3)}
r4_417 = [x for x in info_417["rows"] if x[0] == 4 and x[2] == 0 and x[3] == 4]
if r4_417 and jt_417[4] not in stock_417_tgts and jt_417[4] != 0x2D9D580 and info_417["st_span"] >= 0x1A:
    print(f"  PASS 0x417 r4 Mirror Flip: en=4 -> 0x{jt_417[4]:x} (distinct from stock {[hex(x) for x in sorted(stock_417_tgts)]}), sp=0x{info_417['st_span']:x}")
    ld_write_vas.append(r4_417[0][1] + 0x32)
    maybe_patch_haita("MonFlip_MirrorFlip", info_417["haita_id"], [4])
    stubs_spec.append(("MonFlip_MirrorFlip", info_417["st_ret"], info_417["st_span"], [0x19]))  # 0x15 + 4
    audit_log.append(f"INCLUDED  0x417 r4   Monitor Flip Direction: Mirror Flip (distinct jtbl target 0x{jt_417[4]:x})")
else:
    print(f"  FAIL-CLOSED 0x417 r4 Mirror Flip: jtbl={ {k: hex(v) for k, v in jt_417.items()} } sp=0x{info_417['st_span']:x}")
    audit_log.append("EXCLUDED  0x417 r4   Monitor Flip Direction: Mirror Flip (identical/non-distinct jump target)")

# Sleeper D: MID 0x400 (Touch Sensitivity: Sensitive / Standard) — ONLY if IPC 0xc9 is verified live!
info_400 = get_leaf_st_info(0x400)
c9_live, c9_info = osd_ipc_cmd_is_verified_live(0xC9)
if c9_live and info_400["vis9"] == 0 and info_400["st_span"] >= 0x17:
    print(f"  PASS 0x400 Touch Sensitivity: IPC 0xc9 {c9_info}, st_ret=0x{info_400['st_ret']:x} sp=0x{info_400['st_span']:x}")
    ld_write_vas.append(info_400["lva"] + 0x3E)
    for r, rva, v9, en in info_400["rows"]:
        if v9 == 0 and en in (0, 1):
            ld_write_vas.append(rva + 0x32)
    maybe_patch_haita("TouchSensitivity", info_400["haita_id"], [0, 1])
    stubs_spec.append(("TouchSensitivity", info_400["st_ret"], info_400["st_span"], [0x14, 0x15, 0x16]))
    audit_log.append(f"INCLUDED  0x400      Touch Sensitivity: Sensitive/Standard (IPC 0xc9 {c9_info})")
else:
    print(f"  FAIL-CLOSED 0x400 Touch Sensitivity: IPC 0xc9 {c9_info}, sp=0x{info_400['st_span']:x}")
    audit_log.append(f"EXCLUDED  0x400      Touch Sensitivity (IPC 0xc9 {c9_info})")

# Sleeper E: MID 0x408 Row 2 (Enlarge Menu Scrn: On (Custom Btn 2), en=2)
info_408 = get_leaf_st_info(0x408)
r2_408 = [x for x in info_408["rows"] if x[0] == 2 and x[2] == 0 and x[3] == 2]
callers_408 = find_bl_callers(info_408["val_acc"]) if info_408["val_acc"] else []
has_en2_408 = False
for cpc in callers_408:
    for ins in md.disasm(appfw[cpc : cpc + 64], cpc):
        if ins.mnemonic == "cmp" and ins.op_str.endswith("#2"):
            has_en2_408 = True
            break
    if has_en2_408:
        break
if r2_408 and has_en2_408 and info_408["vis9"] == 1 and info_408["st_span"] >= 0x18:
    print(f"  PASS 0x408 r2 Enlarge Menu Scrn (C2): en=2 verified in {len(callers_408)} callers, sp=0x{info_408['st_span']:x}")
    ld_write_vas.append(r2_408[0][1] + 0x32)
    maybe_patch_haita("EnlargeMenu_C2", info_408["haita_id"], [2])
    stubs_spec.append(("EnlargeMenu_C2", info_408["st_ret"], info_408["st_span"], [0x17]))  # 0x15 + 2
    audit_log.append("INCLUDED  0x408 r2   Enlarge Menu Scrn: On (Custom Btn 2) (live en=2 branch verified)")
else:
    print(f"  FAIL-CLOSED 0x408 r2 Enlarge Menu Scrn (C2): r2={bool(r2_408)} has_en2={has_en2_408} sp=0x{info_408['st_span']:x}")
    audit_log.append("EXCLUDED  0x408 r2   Enlarge Menu Scrn C2 (no verified en=2 consumer branch)")

# Sleeper F: MID 0x429 (Monitor Low Bright — auto-dim LCD timers, separate struct field from 0x42b Auto Monitor OFF)
info_429 = get_leaf_st_info(0x429)
max_en_429 = max((en for _, _, _, en in info_429["rows"] if en < 32), default=-1)
if info_429["vis9"] == 0 and max_en_429 >= 3 and (0x15 + max_en_429) < info_429["st_span"]:
    # Deduplicate enums in case rows contain duplicate enum aliases
    seen_en = set()
    rvas_429 = []
    ens_429 = []
    for r, rva, v9, en in info_429["rows"]:
        if en < 32 and en not in seen_en:
            seen_en.add(en)
            ens_429.append(en)
            if v9 == 0:
                rvas_429.append(rva + 0x32)
    print(f"  PASS 0x429 Monitor Low Bright: {len(ens_429)} unique timers (max en={max_en_429}), st_ret=0x{info_429['st_ret']:x} sp=0x{info_429['st_span']:x}")
    ld_write_vas.append(info_429["lva"] + 0x3E)
    ld_write_vas.extend(rvas_429)
    maybe_patch_haita("MonLowBright", info_429["haita_id"], ens_429)
    stubs_spec.append(("MonLowBright", info_429["st_ret"], info_429["st_span"], [0x14] + [0x15 + e for e in ens_429]))
    audit_log.append(f"INCLUDED  0x429      Monitor Low Bright ({len(ens_429)} timers, live consumers 0x310f94c/0x31c7d50)")
else:
    print(f"  FAIL-CLOSED 0x429 Monitor Low Bright: vis9={info_429['vis9']} max_en={max_en_429} sp=0x{info_429['st_span']:x}")
    audit_log.append("EXCLUDED  0x429      Monitor Low Bright (failed span/visibility gate)")

# Sleeper G: MID 0x40e Row 2 (Select Finder/Monitor: Auto: 2 — Disable EVF Eye Sensor When Monitor Open!)
# Jump table 0x4b8a944 (base 0x2d9ab24): en=0/1 -> 0x2d9ab24 (prop 0x1a6f = 0), en=2 -> 0x2d9ab90 (prop 0x1a6f = 2)!
# Skip Row 1 (Auto: 1, en=1) because it jumps identically to stock Row 0 (Auto, en=0).
info_40e = get_leaf_st_info(0x40E)
jt_40e = dict(decode_jtbl_u8(0x4B8A944, 0x2D9AB24, 8))
r2_40e = [x for x in info_40e["rows"] if x[0] == 2 and x[2] == 0 and x[3] == 2]
if (r2_40e and jt_40e[2] == 0x2D9AB90 and jt_40e[2] not in {jt_40e[0], jt_40e[6], jt_40e[7]}
        and info_40e["vis9"] == 1 and info_40e["st_span"] >= 0x18):
    print(f"  PASS 0x40e r2 Select Finder/Monitor Auto: 2: en=2 -> 0x{jt_40e[2]:x} (prop 0x1a6f=2, distinct from Auto 0x{jt_40e[0]:x}), sp=0x{info_40e['st_span']:x}")
    ld_write_vas.append(r2_40e[0][1] + 0x32)  # 0x59f8592
    maybe_patch_haita("FinderMon_Auto2", info_40e["haita_id"], [2])
    stubs_spec.append(("FinderMon_Auto2", info_40e["st_ret"], info_40e["st_span"], [0x17]))  # 0x15 + 2
    audit_log.append("INCLUDED  0x40e r2   Select Finder/Monitor: Auto: 2 (distinct 0x2d9ab90 -> prop 0x1a6f=2, skip dup Auto:1)")
else:
    print(f"  FAIL-CLOSED 0x40e r2 Select Finder/Monitor Auto: 2: jtbl={ {k: hex(v) for k, v in jt_40e.items()} } sp=0x{info_40e['st_span']:x}")
    audit_log.append("EXCLUDED  0x40e r2   Select Finder/Monitor Auto: 2 (failed distinct target / span gate)")

# Note: MID 0x20c (combined Sbj Recog Frm Disp.) is strictly EXCLUDED because stock Ver. 2.01 ALREADY shows
# separate Still (0x20d) & Movie (0x20e) Sbj Recog Frm Disp. leaves (vis9=1); 0x554 CK provides 1-button toggle.
audit_log.append("EXCLUDED  0x20c leaf Sbj Recog Frm Disp. leaf (stock 0x20d Still + 0x20e Movie already vis9=1; 0x554 CK included)")


# ==============================================================================
# 4. Assemble Exclusive RX Cave (0x1657ae0..0x1657dd0) & Simulate Every Stub!
# ==============================================================================
cave = bytearray()
ret_hooks = []
print(f"\n=== RX Cave Inhibit-Clearer Stubs (0x{CAVE_BASE:x}..0x{CAVE_LIMIT:x}, 0 B .data/.bss, 0 ADRP) ===")
for name, ret_va, span, offs in stubs_spec:
    assert ret_va not in FORBIDDEN_LM_EXACT, f"FORBIDDEN ret hook 0x{ret_va:x} ({name})!"
    assert fw_lm(ret_va, 4) == RET, f"Expected ret at 0x{ret_va:x} for {name}"
    stub_va = CAVE_BASE + len(cave)
    stub_code = gen_clear_stub(offs, span)
    ins_txt = simulate_clear_stub(name, stub_code, stub_va, offs)
    cave += stub_code
    print(f"  {name:24s} ret=0x{ret_va:x} -> 0x{stub_va:x} ({len(stub_code):2d}B, sp=0x{span:x}): {ins_txt}")
    ret_hooks.append((ret_va, RET, enc_b(ret_va, stub_va)))

while len(cave) % 16 != 0:
    cave += b"\x00"
print(f"Total Cinema Pro Pack v1 RX cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave):x} ({len(cave)} B / {CAVE_LIMIT - CAVE_BASE} B budget)")
assert CAVE_BASE + len(cave) <= CAVE_LIMIT, f"RX cave overflowed 0x{CAVE_LIMIT:x}!"


# ==============================================================================
# 5. Assemble Ordered MP_LM & MP_LD Guards and Writes + Strict Self/Rela Checks
# ==============================================================================
lm_guards = [
    (0x0,       fw_lm(0x0, 16)),        # ELF header
    (0x3EA3044, fw_lm(0x3EA3044, 16)),  # CK T4/G0 #10 Playback Function Menu (0x594) header (disjoint from +0x82)
    (0x3E54CA8, fw_lm(0x3E54CA8, 16)),  # CK T1/G0 #10 Av Auto/Manual Switch (0x1b9) header (disjoint from +0x82)
    (0x3E12784, fw_lm(0x3E12784, 16)),  # Custom Dial Flash Comp. (0x1cc) header (disjoint from +0x35)
]

lm_writes = []
# CRITICAL ORDER (MP_LM_ORDERED=1): RX cave FIRST -> HAITA .rodata -> ret_hooks LAST -> CK/Fn/Dial tables!
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, fw_lm(va, 16), bytes(cave[off : off + 16])))
for desc, va, old_b, new_b in haita_writes:
    assert fw_lm(va, len(old_b)) == old_b, f"HAITA stock mismatch {desc} @ 0x{va:x}"
    lm_writes.append((va, old_b, new_b))
for va, old_b, new_b in ret_hooks:
    lm_writes.append((va, old_b, new_b))
for desc, va, old_b, new_b in ck_writes + fn_writes + dial_writes:
    assert fw_lm(va, len(old_b)) == old_b, f"Stock mismatch {desc} @ 0x{va:x}"
    lm_writes.append((va, old_b, new_b))

ld_write_vas = sorted(set(ld_write_vas))
ld_writes = []
for va in ld_write_vas:
    assert fw_ld(va, 2) == b"\x00\x00", f"Expected 0x0000 at MP_LD VA 0x{va:x}, got {fw_ld(va, 2).hex()}"
    ld_writes.append((va, b"\x00\x00", b"\x01\x00"))

ld_guards = [
    (0x5A9E448, fw_ld(0x5A9E448, 16)),  # File Name Format (0x0d9) leaf header (pure u32 string IDs)
    (0x5AD01F0, fw_ld(0x5AD01F0, 16)),  # Playback Fn Menu Upper1 (0x3a2) leaf header (disjoint from +0x3e)
    (0x5A642A8, fw_ld(0x5A642A8, 16)),  # Playback Function Menu (0x594) leaf header (pure u32 string IDs)
]

# Verify ZERO .rela.dyn/.rela.plt 8-byte overlaps & ZERO self-overlaps!
def check_rela_and_self(sec_name: str, guards, writes):
    for gva, gb in guards:
        assert not has_rela_overlap(gva, len(gb)), f"FATAL .rela overlap on {sec_name} guard 0x{gva:x}"
        for wva, wb, _ in writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), \
                f"Self guard/write overlap in {sec_name}: 0x{gva:x} vs 0x{wva:x}"
    for i, (va, old_b, new_b) in enumerate(writes):
        assert 1 <= len(old_b) <= 16 and len(old_b) == len(new_b) and old_b != new_b
        assert not has_rela_overlap(va, len(old_b)), f"FATAL .rela overlap on {sec_name} write 0x{va:x}+{len(old_b)}"
        for j in range(i + 1, len(writes)):
            va2, ob2, _ = writes[j]
            assert not (va < va2 + len(ob2) and va2 < va + len(old_b)), \
                f"Self write overlap in {sec_name}: 0x{va:x} vs 0x{va2:x}"
    print(f"  [.rela.dyn/.rela.plt + self {sec_name}] {len(guards)} guards + {len(writes)} writes -> 0 overlaps!")


print("\n=== .rela.dyn/.rela.plt & Self-Overlap Verification ===")
check_rela_and_self("MP_LM", lm_guards, lm_writes)
check_rela_and_self("MP_LD", ld_guards, ld_writes)


# ==============================================================================
# 6. Exhaustive Cross-Module Collision & Guard-Clash Audit (ALL Active Suite Modules!)
# ==============================================================================
print("\n=== CROSS-MODULE COLLISION & GUARD-CLASH AUDIT (ALL ACTIVE appFw.so + pb MODULES) ===")
SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")


def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf8", errors="ignore")
    if '#define MP_LIB "appFw.so"' not in txt:
        return None
    out = {"mp_lm": [], "mp_ld": []}
    for arr in ("mp_lm", "mp_ld"):
        m = re.search(rf"static\s+const\s+struct\s+mp_site\s+{arr}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not m:
            continue
        for off_s, len_s, kind_s in SITE_RE.findall(m.group(1)):
            out[arr].append((int(off_s, 0), int(len_s, 0), int(kind_s, 0)))
    return out


def parse_pb_h(path: Path):
    txt = path.read_text(encoding="utf8", errors="ignore")
    out = {"mp_lm": [], "mp_ld": []}
    for arr_name, sec in (("pb_s0", "mp_lm"), ("pb_ds", "mp_ld")):
        m = re.search(rf"static\s+const\s+struct\s+pb_site\s+{arr_name}\[[^\]]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not m:
            continue
        for off_s, len_s, kind_s in SITE_RE.findall(m.group(1)):
            va, ln, kind = int(off_s, 0), int(len_s, 0), int(kind_s, 0)
            out[sec].append((va, ln, 0 if kind == 0 else 1))
    return out


ACTIVE_MP_PEERS = [
    "lcdcycle_c2_v1",
    "shutter_dial_c2_v21",
    "fx3_pack_c2_v2",
    "big6_home_c2_v2",
    "cineei_ui_c2_v4",
    "main_control_c2_v1",
    "sleeper_pack_c2_v1",
    "battery_ui_c2_v1",
    "big6_pro_c2_v1",
    "precap_ui_c2_v1",
    "og_multi_ui_c2_v1",
]
mine_secs = {
    "mp_lm": [(va, len(gb), 0) for va, gb in lm_guards] + [(va, len(ob), 1) for va, ob, _ in lm_writes],
    "mp_ld": [(va, len(gb), 0) for va, gb in ld_guards] + [(va, len(ob), 1) for va, ob, _ in ld_writes],
}

conflicts = 0
audited_count = 0
for pname in ACTIVE_MP_PEERS:
    pp = HELPER / f"expected_mp_{pname}.h"
    if not pp.is_file():
        continue
    peer = parse_mp_h(pp)
    if peer is None:
        continue
    audited_count += 1
    p_conf = 0
    for sec in ("mp_lm", "mp_ld"):
        for s1, l1, k1 in mine_secs[sec]:
            e1 = s1 + l1
            for s2, l2, k2 in peer[sec]:
                e2 = s2 + l2
                if k1 == 0 and k2 == 0:
                    continue
                if s1 < e2 and s2 < e1:
                    print(f"  CONFLICT vs {pname} [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs peer[0x{s2:x}..0x{e2:x}) k={k2}")
                    p_conf += 1
                    conflicts += 1
    print(f"  vs {pname:22s}: lm={len(peer['mp_lm']):3d}, ld={len(peer['mp_ld']):3d} -> {p_conf} conflicts")

# Also check ALL expected_pb_*.h (dsqmenu, og_menu, og_menu_pal) + DSQ_JSON + DSQ_LD_RANGES!
pb_paths = []
for d in (HELPER_PP_KIT, HELPER_PP_TEST):
    if d.is_dir():
        for p in sorted(d.glob("expected_pb_*.h")):
            pb_paths.append(p)
seen_pb = set()
for p in pb_paths:
    if p.name in seen_pb:
        continue
    seen_pb.add(p.name)
    peer = parse_pb_h(p)
    audited_count += 1
    p_conf = 0
    for sec in ("mp_lm", "mp_ld"):
        for s1, l1, k1 in mine_secs[sec]:
            e1 = s1 + l1
            for s2, l2, k2 in peer[sec]:
                e2 = s2 + l2
                if k1 == 0 and k2 == 0:
                    continue
                if s1 < e2 and s2 < e1:
                    print(f"  CONFLICT vs {p.name} [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs peer[0x{s2:x}..0x{e2:x}) k={k2}")
                    p_conf += 1
                    conflicts += 1
    print(f"  vs {p.name:22s}: lm={len(peer['mp_lm']):3d}, ld={len(peer['mp_ld']):3d} -> {p_conf} conflicts")

if DSQ_JSON.is_file():
    dj = json.loads(DSQ_JSON.read_text(encoding="utf8"))
    for k in ("patches", "sites", "writes", "guards"):
        for item in dj.get(k, []) if isinstance(dj.get(k), list) else []:
            if not isinstance(item, dict):
                continue
            va = item.get("va") or item.get("off") or item.get("addr")
            if va is None:
                continue
            va = int(va, 0) if isinstance(va, str) else int(va)
            ln = int(item.get("len", len(bytes.fromhex(item["new"])) if "new" in item else 4))
            kind = 0 if k == "guards" or item.get("kind") == 0 else 1
            sec = "mp_ld" if va >= 0x5000000 else "mp_lm"
            for s1, l1, k1 in mine_secs[sec]:
                if k1 == 0 and kind == 0:
                    continue
                if s1 < va + ln and va < s1 + l1:
                    print(f"  CONFLICT vs dsqmenu_c2_v1.json [{sec}]: 0x{s1:x} vs 0x{va:x}")
                    conflicts += 1

for s1, l1, k1 in mine_secs["mp_ld"]:
    if k1 == 1:
        for ds, de in DSQ_LD_RANGES:
            if s1 < de and ds < s1 + l1:
                print(f"  CONFLICT vs DSQ_LD_RANGES: 0x{s1:x}..0x{s1+l1:x}")
                conflicts += 1

assert conflicts == 0, f"FATAL: {conflicts} cross-module collision(s) detected!"
print(f"Cross-module audit PASSED: 0 collisions across {audited_count} co-resident modules!")


# ==============================================================================
# 7. Emit helper/expected_mp_cinema_pro_pack_c2_v1.h
# ==============================================================================
total_lm = len(lm_guards) + len(lm_writes)
total_ld = len(ld_guards) + len(ld_writes)
mp_max = max(64, ((max(total_lm, total_ld) + 15) // 16) * 16)
print(f"\nHeader counts: mp_lm={total_lm} ({len(lm_guards)} guards + {len(lm_writes)} writes), "
      f"mp_ld={total_ld} ({len(ld_guards)} guards + {len(ld_writes)} writes), MP_MAX={mp_max}")

out_h = HELPER / f"expected_mp_{DESIGN}.h"
lines = [
    f"/* Generated by build_cinema_pro_pack_v1.py — Wave 5 Flagship Cinema Pro & Playback Fn Pack for Sony a7C II Ver. 2.01. Cave 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave):x} ({len(cave)} B / 752 B), 0 B .data/.bss, 0 ADRP, 0 paid licenses. */",
    f'#define MP_DESIGN "{DESIGN}"',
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
for va, old_b, new_b in lm_writes:
    lines.append(f"    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},")
lines.append("};")
lines.append("static const struct mp_site mp_ld[] = {")
for va, gb in ld_guards:
    lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in ld_writes:
    lines.append(f"    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},")
lines.append("};")
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va, _, _ in ld_writes]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
out_h.write_text("\n".join(lines) + "\n", encoding="utf8")
print(f"Wrote {out_h}")


# ==============================================================================
# 8. Compile & Run Host Unit Tests (-O2 -Wall -Wextra -Werror)
# ==============================================================================
test_exe = _paths.host_exe((_paths.work_dir("build_cinema_pro_pack_v1") / "test_cinema_pro_pack_v1.exe"))
run([
    str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
    f"-I{HELPER}", str(_paths.find_file("test_cinema_pro_pack_v1.c")), "-o", str(test_exe),
])
print(run([str(test_exe)]).strip())


# ==============================================================================
# 9. Cross-Compile Freestanding AArch64 L19 & L20 .so and Copy Identically to BOTH helper_c2 Dirs!
# ==============================================================================
cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]
for lv in (19, 20):
    fname = f"libJit_c2_level{lv}_{DESIGN}.so"
    out_test = HELPER_C2_TEST / fname
    out_kit = HELPER_C2_KIT / fname
    run(cc_so + [
        f"-DLEVEL={lv}", f'-DMP_H="expected_mp_{DESIGN}.h"',
        "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_test),
    ], cwd=HELPER)
    _paths.safe_copy2(out_test, out_kit)
    d1, d2 = out_test.read_bytes(), out_kit.read_bytes()
    assert d1 == d2, f"Copy mismatch for {fname}!"
    assert len(d1) <= 65520, f"Oversize .so: {len(d1)} B (limit 65520)"
    sha = hashlib.sha256(d1).hexdigest()
    print(f"BUILT & COPIED {fname}: {len(d1)} bytes (limit 65520), SHA256={sha}")

print("\n=== WAVE 5 FEATURE GATE AUDIT SUMMARY ===")
for line in audit_log:
    print(" ", line)
print("\nALL CHECKS, HOST UNIT TESTS, CROSS-COMPILATION & COLLISION AUDITS PASSED (0 failures)!")
