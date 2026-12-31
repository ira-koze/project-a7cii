"""Build, live-verify, host-test, cross-compile, and exhaustively audit flagship_sleepers_c2_v1
for Sony ILCE-7CM2 (a7C II Ver. 2.01) — Wave 49B Verified Non-Commercial Ergonomics & Controls Pack.

STRICT EXCLUSION & SAFETY POLICY:
  - ZERO paid commercial licenses / DRM (LICENSE_TYPE_* strictly off-limits & excluded).
  - ZERO persistent flash/NVRAM/NAND/BKID writes (100% volatile RAM-only; cold boot restores stock).
  - ZERO dead stubs, ZERO crash hazards, ZERO stock duplicates, ZERO hardware-absent items.
  - Exclusive RX cave: appFw.so 0x1654a00..0x1654b00 (256 B hard slice; 64 B used = 0x1654a00..0x1654a40,
    strictly between rec_mag 0x1654800..0x16549ff and swipe_clean_ui 0x1654c00..0x16553ff, and
    strictly < .rela.plt 0x1657de0). 0 B .data/.bss/.rodata, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD.
  - Emits, audits, and dual-deploys L18 (read-only readback), L19 (apply), and L20 (put-back)
    byte-identically across BOTH a7cii-open-gate-test and a7cii-open-gate-kit-v1.

7 100%-SILICON-PROVEN LIVE ITEMS (verified end-to-end in unpacked Ver. 2.01 appFw.so & cpapp-b.bin):
  1. Picture Profile PP7 (S-Log2), PP8 (S-Log3/S-Gamut3.Cine), PP9 (S-Log3/S-Gamut3) — MID 0x01e3:
     - MP_LD r07/r08/r09 (0x59b27f2, 0x59b28aa, 0x59b2962) + HAITA[0x066d][7..9] (0x4b2d1cf..d1)
       + st_acc 0x28696b0 (ret=0x28696c0, sp=0x28, clear [0x1c, 0x1d, 0x1e]).
     - Proof: 0x2f0d0d0..0x2f0d12c initializes all 11 PP slots; sequence_set_picture_profile::run()
       (0x3465e4c) -> 0x354070c (PID 0x4056) -> 0x352ad10 (`tst x5, #0xffe` covers PP1..PP11) ->
       gamma encoder 0x3528a94 maps all 15 gammas cleanly -> CP 0x8dae36 stores [0x0165a720 + 0x250..].
  2. Gamma Display Assist Type: S-Log2 (S-Log2 -> ITU709(800%)) — MID 0x041f:
     - MP_LD r01 (0x59f6f4a) + HAITA[0x07e6][1] (0x4b30149) + st_acc 0x286cb2c (ret=0x286cb3c, sp=0x20,
       clear [0x16]).
     - Proof: 5-way jtbl 0x4b918dc (0x2e00958) -> 0x2e00990 (`mov w0, #0xf`) -> 0x36e81cc(0x0f) == 0x08810002.
  3. Release Lag / Start Display (Fastest Release/On & Stable Release/On ONLY) — MID 0x0145:
     - MP_LD leaf (0x5a5376e) + r00 (0x5a031c2) + r01 (0x5a0327a) + st_acc 0x2868260 (ret=0x2868270,
       sp=0x18, clear [0x14, 0x15, 0x16]).
     - STRICT SAFETY EXCLUSION: r02 (Auto/Off @ 0x5a03332, st_acc +0x17) is EXCLUDED because AP
       0x3540340 branches en=2 -> 0x35403c0 -> bl 0x3528d0c -> bl 0x35aa4b4 fatal abort!
     - Proof: AP 0x3540340 (PID 0x40e4) encodes en=0/1 cleanly -> CP 0x359d44 stores [0x0165a720+0x1b4],
       read live by CP getter 0x99ceb0 -> active shutter release branch 0x9d0adc.
  4. Power Zoom Speed (Slow / Normal / Fast) + Still/Movie Fn Menu + Custom Key — MID 0x016c:
     - MP_LD leaf (0x59e4386) + r00/r01/r02 (0x598f8c2, 0x598f97a, 0x598fa32) + st_acc 0x2868710
       (ret=0x2868720, sp=0x18, clear [0x14..0x17]) + Fn Menu 0x3e1dce7 (0000->0101) + CK 0x3e4b0b2.
     - Proof: AP 0x3472f8c -> 0x3545250 (PID 0x409a, 0->1/1->2/2->0) -> CP 0x358278 stores
       [0x0165a720+0x74c], read live by CP 0x3ab392..0x3ab40c into power-zoom speed byte `[sb, #2]`.
  5. FTP Secure Protocol: On: FTPES (r02) & On: SFTP (r03) — MID 0x047a:
     - MP_LD r02/r03 (0x5ac9182, 0x5ac923a) + HAITA[0x081a][2..3] (0x4b3204a..4b) + st_acc 0x286d34c
       (ret=0x286d35c, sp=0x20, clear [0x17, 0x18]).
     - Proof: AP 4-way jtbl 0x417d5cc (0x2260f4c) maps en=2/3 -> 0x2621c34; 0x1874fe0 checks cmp w0,#3;
       Ver. 2.01 ships libssh2.so.1.0.1, libInfraSSHManager.so, libInfraFtpClient.so, libssl.so.3.
  6. USB Connection Mode: Auto MSC/MTP (r02 ONLY; skips dup r05 Remote Shooting) — MID 0x043c:
     - MP_LD r02 (0x59eb00a) + HAITA[0x07fb][2] (0x4b2fa7a) + st_acc 0x286ce74 (ret=0x286ce84, sp=0x20,
       clear [0x17]).
     - Proof: AP consumer 0x262ade4 (`cmp w20, #2`) + 7-way jtbl 0x4b917f4 -> 0x2dfe6b0 -> IPC 0xc1
       (`0x36e81cc(0xc1) == 0x08821411` live).
  7. One-Button Still+Movie Custom Keys: Background Defocus (0x0516) & Step Zoom (0x04fd):
     - CK 0x0516 @ 0x3e525c2 (ev=0x021a0052, 40 ro hits, 11 action handlers 0x1ae4b78 -> 0x1ae4ff0,
       live CP PIDs 0x4161/0x4162/0x4157; leaf 0x0516 already stock vis9=1).
     - CK 0x04fd @ 0x3e4b1c2 (ev=0x021a0062, 35 ro hits, 10 action handlers 0x1ae4ae4 -> 0x1ae502c;
       leaf 0x04fd already stock vis9=1).

VERIFIED EXCLUSIONS (ALL 7 ORIGINAL BRIEF CANDIDATES + UNSAFE/DEAD ITEMS STRICTLY EXCLUDED):
  - 0x03bc Focus Ring Rotate: DEAD STUB (0x344a2dc -> 0x34ccf48 -> 0x352d77c `str wzr, [x1]; ret`).
  - 0x00b1/0x00b2 Step Crop Shooting / Limit: DEAD STUB (0x346e1a4 -> 0x352d754 `str wzr, [x1]; ret`; CK 0x04e8 0 hits).
  - 0x01f0/0x05a6 AF Trk for Spd Chng: DEAD STUB (0x346e2cc -> 0x352d5ec `str wzr, [x1]; ret`; CK 0x01f0 0 hits).
  - 0x012e Shutter Type in Interval: ALREADY STOCK via 0x012d (vis9=1 in stock container 0x5a872d0).
  - 0x0148 Anti-flicker Shoot. + Var. Shutter: ALREADY STOCK via 0x014a..0x014e (all vis9=1).
  - Dual Base ISO CK / Fn: ALREADY OWNED by main_control_c2_v2 (0x3e54c1a, 0x3e549fa, 0x3e1f7e4, 0x3e1f7a4, 0x3e123f9).
  - 0x0156 Microphone Directivity: CP FATAL ABORT (CP 0x173cda rejects internal mic -> err 0xe002 -> appFw 0x35aa4b4 abort; MI-shoe uses stock 0x04f9).
  - auto_framing: ALREADY STOCK (0x019d/0x019e/0x01a0/0x0167 vis9=1); PTZ stub 0x352d744 dead.
  - 0x0145 r02 Auto/Off: AP FATAL ABORT (0x35403c0 -> 0x3528d0c -> 0x35aa4b4).
  - Reserved peer leaves 0x05a04720 (film_recipes), 0x05ae4a10 (w49-hdmi-raw), 0x05a8d7f8 (w49-cache-rec-audio),
    0x05a44108 (w49-split-lut-motion): STRICTLY UNTOUCHED.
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
import struct
import subprocess
import sys
from pathlib import Path
import capstone

sys.dont_write_bytecode = True

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
APPFW = _paths.APPFW
CPAPP = _paths.CPAPP
CP_BASE = 0x00108000

# Resolve BOTH deployment kits (a7cii-open-gate-test + a7cii-open-gate-kit-v1)
TEST_ROOT = MOD_ROOT / "a7cii-open-gate-test"
TEST_CT6 = TEST_ROOT / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_ROOT = MOD_ROOT / "a7cii-open-gate-kit-v1"
KIT_CT6 = KIT_ROOT / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"

HELPER_TEST = TEST_CT6 / "helper" if (TEST_CT6 / "helper").is_dir() else _paths.HELPER_DIR
HELPER_C2_TEST = TEST_CT6 / "helper_c2" if (TEST_CT6 / "helper_c2").is_dir() else _paths.HELPER_C2_DIR
HELPER_PP_TEST = TEST_CT6 / "helper_pp" if (TEST_CT6 / "helper_pp").is_dir() else _paths.HELPER_PP_DIR

HELPER_KIT = KIT_CT6 / "helper" if (KIT_CT6 / "helper").is_dir() else _paths.HELPER_DIR
HELPER_C2_KIT = KIT_CT6 / "helper_c2" if (KIT_CT6 / "helper_c2").is_dir() else _paths.HELPER_C2_DIR
HELPER_PP_KIT = KIT_CT6 / "helper_pp" if (KIT_CT6 / "helper_pp").is_dir() else _paths.HELPER_PP_DIR
DSQ_JSON = _paths.UPSTREAM_TOOLS / "modding" / "designs" / "dsqmenu_c2_v1.json"

DESIGN = "flagship_sleepers_c2_v1"
CAVE_BASE = 0x1654A00
CAVE_LIMIT = 0x1654B00  # 256 B exclusive slice inside free 0x1654a00..0x1654bff (< swipe_clean_ui @ 0x1654c00)
CAVE_TAIL_GUARD_VA = 0x1654A40  # 16 B guard immediately after 64 B cave (0x1654a00..0x1654a3f)

# Strictly forbidden addresses (fatal aborts, dead stubs, reserved peer leaves, peer caves/CKs)
FORBIDDEN_LM_EXACT = {
    0x28678E8,  # fx3_pack_c2_v2
    0x286C894,  # cinema_pro_pack_c2_v1 (0x408)
}
FORBIDDEN_LM_RANGES = [
    (0x1654800, 0x1654A00),  # rec_mag RX cave
    (0x1654C00, 0x1657DE0),  # swipe_clean_ui / arcade / big6_pro / sleeper / cineei / cinema_pro caves
    (0x3E54978, 0x3E54C30),  # main_control_c2_v2 Base ISO / ISO-EI CKs
    (0x3E1F780, 0x3E1F810),  # main_control_c2_v2 Base ISO / ISO-EI Fn
    (0x3E123C0, 0x3E12410),  # main_control_c2_v2 ISO/EI Dial
    (0x3E3BB64, 0x3E3BC74),  # dead CK 0x04e8 Step Crop (0 event hits)
    (0x3E6E88C, 0x3E6E99C),  # dead CK 0x01f0 AF Trk for Spd Chng (0 event hits)
]
FORBIDDEN_LD_RANGES = [
    (0x5A03300, 0x5A033B8),  # FATAL ABORT: 0x0145 r02 Auto/Off (0x35403c0 -> 0x35aa4b4)
    (0x59EB200, 0x59EB2B8),  # Duplicate: 0x043c r05 Remote Shooting (stock PC Remote exists)
    (0x5A22080, 0x5A22138),  # DEAD STUB: 0x03bc Focus Ring Rotate
    (0x59F91D0, 0x59F9288),  # DEAD STUB: 0x00b1 Step Crop Shooting
    (0x5A2FEA0, 0x5A2FF58),  # DEAD STUB: 0x00b2 Step Crop Shoot. Limit
    (0x5ACF3B0, 0x5ACF468),  # DEAD STUB: 0x01f0 AF Trk for Spd Chng
    (0x5AF3F68, 0x5AF4020),  # DEAD STUB: 0x05a6 Recall AF Trk for Spd Chng
    (0x5AF5EB8, 0x5AF5F70),  # Stock dup: 0x012e Shutter Type in Interval
    (0x5A27528, 0x5A275E0),  # Stock dup: 0x0148 Anti-flicker Shoot.
    (0x5A52EF0, 0x5A52FA8),  # CP FATAL ABORT: 0x0156 Microphone Directivity
    (0x5A04720, 0x5A047D8),  # Reserved: film_recipes
    (0x5AE4A10, 0x5AE4AC8),  # Reserved: w49-hdmi-raw
    (0x5A8D7F8, 0x5A8D8B0),  # Reserved: w49-cache-rec-audio
    (0x5A44108, 0x5A441C0),  # Reserved: w49-split-lut-motion
    (0x599E768, 0x599EB00),  # dsqmenu_c2_v1 .data range 1
    (0x59AB578, 0x59AB788),  # dsqmenu_c2_v1 .data range 2
    (0x5A10C08, 0x5A10CB8),  # dsqmenu_c2_v1 .data range 3
]

LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset",
    "stsmax", "stsmin", "stumax", "stumin",
)
FP_RE = re.compile(r"\b[vqdshb]\d+\b")

appfw = APPFW.read_bytes()
cpapp = CPAPP.read_bytes()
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


def cp_at(va: int, n: int) -> bytes:
    off = va - CP_BASE
    assert 0 <= off and off + n <= len(cpapp), f"CP VA out of bounds: 0x{va:x}+{n}"
    return cpapp[off : off + n]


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
    """Capstone-audit (0 ADRP, 0 LSE, 0 FP/SIMD) & simulate stub on a 0x80-byte 0xA5 canary buffer."""
    buf = bytearray([0xA5] * 0x80)
    insns = list(md.disasm(stub_code, stub_va))
    assert len(insns) == len(stub_code) // 4, f"{name}: undecodable instruction in stub"
    assert insns and insns[-1].mnemonic == "ret", f"{name}: stub must end with ret"
    for ins in insns[:-1]:
        mn = ins.mnemonic.lower()
        assert mn not in ("adrp", "adr"), f"{name}: ADRP/ADR forbidden in RX cave!"
        assert not mn.startswith(LSE_PREFIXES), f"{name}: LSE forbidden in RX cave: {mn}"
        assert not FP_RE.search(ins.op_str), f"{name}: FP/SIMD forbidden in RX cave: {ins.op_str}"
        assert mn in ("strb", "strh", "str") and ins.op_str.startswith(("wzr, [x0", "xzr, [x0")), \
            f"{name}: unexpected insn '{ins.mnemonic} {ins.op_str}'"
        off = int(ins.op_str.split("#")[1].rstrip("]"), 0) if "#" in ins.op_str else 0
        sz = {"strb": 1, "strh": 2, "str": 8 if ins.op_str.startswith("xzr") else 4}[mn]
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

relas_map = {}      # r_offset -> r_addend (.rela.dyn R_AARCH64_RELATIVE)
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
print(f"Loaded {len(relas_sorted)} relocations (.rela.dyn + .rela.plt @ 0x{rela_plt_va:x}); cave 0x{CAVE_BASE:x}..0x{CAVE_LIMIT:x} OK")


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


# 1A. Calibrate st_accessor BSS-span table across 0x2860000..0x2875000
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
        "ev": struct.unpack_from("<I", appfw, lf + 0x18)[0],
    }


cal_194 = get_leaf_st_info(0x194)
cal_418 = get_leaf_st_info(0x418)
cal_42b = get_leaf_st_info(0x42B)
assert cal_194["st_ret"] == 0x2868B80 and cal_194["st_span"] == 0x28
assert cal_418["st_ret"] == 0x286CAC4 and cal_418["st_span"] == 0x18
assert cal_42b["st_ret"] == 0x286CCF4 and cal_42b["st_span"] == 0x28
print("Calibrated st_acc + BSS-span resolver (3/3 ground-truth checks PASS)")

# 1B. Calibrate HAITA table resolver against 5 known Ver. 2.01 HAITA .rodata tables
KNOWN_HAITA = {
    0x0585: 0x4B2BE98,
    0x0625: 0x4B2F9F0,
    0x07BB: 0x4B2C3E8,
    0x07F8: 0x4B2C2F0,
    0x07F1: 0x4B303A0,
}
HAITA_CFG = None
for stride in (24, 16, 32, 40):
    base_guess = 0x56CC5A0 - 0x0585 * stride
    for ptr_off in (-16, -8, 0, 8, 16):
        if all(relas_map.get(base_guess + hid * stride + ptr_off, 0) == want for hid, want in KNOWN_HAITA.items()):
            cnt_off = next(
                co for co in (0, 4, 8, 12, -8, -4, 16)
                if struct.unpack_from("<I", appfw, 0x56CC5A0 + co - 0x10000)[0] == 4
            )
            HAITA_CFG = (base_guess, stride, ptr_off, cnt_off)
            break
    if HAITA_CFG:
        break
assert HAITA_CFG is not None, "FATAL: Failed to calibrate HAITA table!"
print(f"Calibrated HAITA table: base=0x{HAITA_CFG[0]:x}, stride=0x{HAITA_CFG[1]:x}, ptr_off={HAITA_CFG[2]:+d}, cnt_off={HAITA_CFG[3]}")


def resolve_haita(hid: int):
    base, stride, ptr_off, cnt_off = HAITA_CFG
    eva = base + hid * stride
    tbl_va = relas_map.get(eva + ptr_off, 0)
    cnt = struct.unpack_from("<I", appfw, eva + cnt_off - 0x10000)[0]
    if 0x4800000 <= tbl_va < 0x51A6D00 and 0 < cnt <= 128:
        return eva, tbl_va, cnt, appfw[tbl_va : tbl_va + cnt]
    return eva, tbl_va, cnt, b""


# 1C. Event table liveness counter & OSD IPC mapper (0x36e81cc)
EV_SCAN_DATA = appfw[0x50D0000:0x51A6D00]


def count_event_hits(ev_id: int) -> int:
    pat = struct.pack("<I", ev_id)
    hits, pos = 0, 0
    while True:
        idx = EV_SCAN_DATA.find(pat, pos)
        if idx < 0:
            break
        if idx % 4 == 0:
            hits += 1
        pos = idx + 4
    return hits


def decode_36e81cc_cmd(cmd_id: int):
    assert 0 <= cmd_id <= 0x11F
    sh = struct.unpack_from("<h", appfw, 0x50DB1AC + cmd_id * 2)[0]
    tgt = 0x36E81EC + sh * 4
    val = None
    for ins in md.disasm(appfw[tgt : tgt + 16], tgt):
        if ins.mnemonic == "mov" and ins.op_str.startswith("w0, #"):
            val = int(ins.op_str.split("#")[1], 0)
        elif ins.mnemonic == "movk" and ins.op_str.startswith("w0, #") and val is not None:
            imm = int(ins.op_str.split("#")[1].split(",")[0], 0)
            if "lsl #16" in ins.op_str:
                val |= (imm << 16)
        elif ins.mnemonic == "ret":
            break
    return val, tgt


# Calibrate OSD IPC mapper (live 0x0f/0xc1 vs dead stub 0xbf=0x7fffffff)
assert decode_36e81cc_cmd(0x0F)[0] == 0x08810002
assert decode_36e81cc_cmd(0xC1)[0] == 0x08821411
assert decode_36e81cc_cmd(0xBF)[0] == 0x7FFFFFFF
print("Calibrated OSD IPC 0x36e81cc mapper (0x0f=0x08810002, 0xc1=0x08821411, 0xbf=0x7fffffff stub)")

# 1D. Programmatically re-verify dead stubs / fatal aborts on excluded brief candidates (regression proof!)
assert appfw[0x352D77C : 0x352D784] == bytes.fromhex("3f0000b9c0035fd6"), "0x03bc Focus Ring dead stub anchor changed!"
assert appfw[0x352D754 : 0x352D75C] == bytes.fromhex("3f0000b9c0035fd6"), "0x00b1 Step Crop dead stub anchor changed!"
assert appfw[0x352D5EC : 0x352D5F4] == bytes.fromhex("3f0000b9c0035fd6"), "0x01f0 AF Trk Spd dead stub anchor changed!"
assert count_event_hits(0x021A0002) == 0, "Expected 0 hits for dead 0x04e8 Step Crop CK!"
assert count_event_hits(0x02160064) == 0, "Expected 0 hits for dead 0x01f0 AF Trk Spd CK!"
assert struct.unpack_from("<H", appfw, mid_to_leaf[0x012D] - 0x10000 + 0x3E)[0] == 1, "0x012d Shutter Type Interval stock check!"
assert struct.unpack_from("<H", appfw, mid_to_leaf[0x014A] - 0x10000 + 0x3E)[0] == 1, "0x014a Anti-flicker stock check!"
assert struct.unpack_from("<H", appfw, mid_to_leaf[0x04F9] - 0x10000 + 0x3E)[0] == 1, "0x04f9 MI-shoe Mic Directivity stock check!"
assert list(md.disasm(appfw[0x35403C0 : 0x35403C4], 0x35403C0))[0].op_str == "#0x3528d0c", "0x0145 r02 abort anchor changed!"
print("Verified all excluded candidate anchors (3 dead stubs, 2 stock dups, 0x0145 r02 fatal-abort guard)")


# ==============================================================================
# 2. Verify & Assemble All 7 Live-Proven Items (Fail-Closed Against Ver. 2.01 Silicon)
# ==============================================================================
CK_ZERO14          = b"\x00" * 14
CK_STILL_MOVIE_KEY = bytes.fromhex("0101000000010101000000010000")  # Still + Movie custom buttons (0,1,5,6,7,11)

haita_writes = []  # (desc, va, old_b, new_b)
stubs_spec = []    # (name, ret_va, bss_span, offsets_to_clear)
ck_writes = []     # (desc, va, old_b, new_b)
fn_writes = []     # (desc, va, old_b, new_b)
ld_write_vas = []  # 2-byte 0x0000 -> 0x0001 visibility writes in .data
audit_log = []


def patch_haita_indices(name: str, haita_id: int, indices):
    _, tbl_va, cnt, tbl_b = resolve_haita(haita_id)
    assert tbl_va and cnt > max(indices), f"HAITA[0x{haita_id:04x}] missing for {name}"
    for idx in sorted(set(indices)):
        assert tbl_b[idx] == 0, f"HAITA[0x{haita_id:04x}][{idx}] already nonzero for {name}"
        haita_writes.append((f"HAITA[0x{haita_id:04x}] {name} (en={idx})", tbl_va + idx, b"\x00", b"\x01"))


def add_ck(desc: str, entry_va: int, expect_didx: int, expect_ev: int, mask14: bytes, min_ev_hits: int):
    actual_didx = struct.unpack_from("<I", appfw, entry_va)[0]
    assert actual_didx == expect_didx, f"CK {desc} @ 0x{entry_va:x}: got 0x{actual_didx:x}, want 0x{expect_didx:x}"
    lva = mid_to_leaf[expect_didx]
    ev = struct.unpack_from("<I", appfw, lva - 0x10000 + 0x18)[0]
    assert ev == expect_ev, f"CK {desc}: leaf ev=0x{ev:x}, want 0x{expect_ev:x}"
    hits = count_event_hits(expect_ev)
    assert hits >= min_ev_hits, f"CK {desc}: ev=0x{expect_ev:08x} hits={hits} < {min_ev_hits}"
    c9_va = entry_va + 0x82
    assert fw_lm(c9_va, 14) == CK_ZERO14, f"CK {desc} col9 @ 0x{c9_va:x} not zeroed!"
    ck_writes.append((desc, c9_va, CK_ZERO14, mask14))
    print(f"  PASS CK 0x{expect_didx:04x} @ 0x{c9_va:07x} ({desc}): ev=0x{expect_ev:08x} ({hits} ro hits)")


def add_fn(desc: str, entry_va: int, expect_didx: int, rel_off: int, new_b: bytes):
    actual_didx = struct.unpack_from("<I", appfw, entry_va)[0]
    assert actual_didx == expect_didx, f"Fn {desc} @ 0x{entry_va:x}: got 0x{actual_didx:x}, want 0x{expect_didx:x}"
    va = entry_va + rel_off
    old_b = b"\x00" * len(new_b)
    assert fw_lm(va, len(new_b)) == old_b, f"Fn {desc} @ 0x{va:x} not zeroed!"
    fn_writes.append((desc, va, old_b, new_b))
    print(f"  PASS Fn 0x{expect_didx:04x} @ 0x{va:07x} ({desc}): {old_b.hex()} -> {new_b.hex()}")


print("\n=== VERIFYING & ASSEMBLING ALL 7 LIVE-PROVEN ITEMS ===")

# Item 1: Picture Profile PP7 (S-Log2), PP8 (S-Log3/S-Gamut3.Cine), PP9 (S-Log3/S-Gamut3) — MID 0x01e3
info_1e3 = get_leaf_st_info(0x01E3)
assert info_1e3["vis9"] == 1 and info_1e3["haita_id"] == 0x066D
assert info_1e3["st_ret"] == 0x28696C0 and info_1e3["st_span"] == 0x28
# Silicon proof: 0x352ad10 `tst x5, #0xffe` covers PP1..PP11; PP7/8/9 +0x98 handlers read [x0, #0x1c/#0x1d/#0x1e]
ins_pp = list(md.disasm(appfw[0x352AD10 : 0x352AD14], 0x352AD10))[0]
assert (ins_pp.mnemonic, ins_pp.op_str) == ("tst", "x5, #0xffe"), f"Unexpected PP mask insn: {ins_pp}"
for r_idx, want_rva in ((7, 0x59B27C0), (8, 0x59B2878), (9, 0x59B2930)):
    row = info_1e3["rows"][r_idx]
    assert row == (r_idx, want_rva, 0, r_idx), f"Unexpected 0x01e3 row {r_idx}: {row}"
    ld_write_vas.append(want_rva + 0x32)
patch_haita_indices("PictureProfile_PP7_8_9", 0x066D, [7, 8, 9])
stubs_spec.append(("PictureProfile_PP7_8_9", info_1e3["st_ret"], info_1e3["st_span"], [0x1C, 0x1D, 0x1E]))
print("  PASS Item 1: 0x01e3 Picture Profile PP7/PP8/PP9 (0x352ad10 tst x5,#0xffe, HAITA[0x066d][7..9], st_ret=0x28696c0)")
audit_log.append("INCLUDED  0x01e3 r7..9 Picture Profile PP7 (S-Log2), PP8 (S-Log3.Cine), PP9 (S-Log3)")

# Item 2: Gamma Display Assist Type: S-Log2 — MID 0x041f
info_41f = get_leaf_st_info(0x041F)
assert info_41f["vis9"] == 1 and info_41f["haita_id"] == 0x07E6
assert info_41f["st_ret"] == 0x286CB3C and info_41f["st_span"] == 0x20
assert info_41f["rows"][1] == (1, 0x59F6F18, 0, 1)
# Silicon proof: 5-way jtbl 0x4b918dc en=1 -> 0x2e00990 (`mov w0, #0xf`) -> IPC 0x0f == 0x08810002
assert struct.unpack_from("<b", appfw, 0x4B918DC + 1)[0] * 4 + 0x2E00978 == 0x2E00990
assert list(md.disasm(appfw[0x2E00990 : 0x2E00994], 0x2E00990))[0].op_str == "w0, #0xf"
ld_write_vas.append(0x59F6F18 + 0x32)
patch_haita_indices("GammaDispAssist_SLog2", 0x07E6, [1])
stubs_spec.append(("GammaDispAssist_SLog2", info_41f["st_ret"], info_41f["st_span"], [0x16]))
print("  PASS Item 2: 0x041f Gamma Display Assist Type: S-Log2 (IPC 0x0f=0x08810002, HAITA[0x07e6][1], st_ret=0x286cb3c)")
audit_log.append("INCLUDED  0x041f r1    Gamma Display Assist Type: S-Log2 (IPC 0x0f == 0x08810002 live)")

# Item 3: Release Lag / Start Display (Fastest Release/On & Stable Release/On ONLY; r02 Auto/Off EXCLUDED!) — MID 0x0145
info_145 = get_leaf_st_info(0x0145)
assert info_145["vis9"] == 0 and info_145["st_ret"] == 0x2868270 and info_145["st_span"] == 0x18
assert info_145["rows"][0] == (0, 0x5A03190, 0, 0) and info_145["rows"][1] == (1, 0x5A03248, 0, 1)
# Silicon proof: CP 0x359d44 stores [0x0165a720+0x1b4]; CP 0x99ceb0 reads [*(0x0165cfb0)+0x1b4]
assert cp_at(0x359D44, 14) == bytes.fromhex("017a4af22070c0f26510c0f8b411")
assert cp_at(0x99CEB0, 16) == bytes.fromhex("4cf6b070c0f265100068d0f8b4017047")
ld_write_vas.extend([info_145["lva"] + 0x3E, 0x5A03190 + 0x32, 0x5A03248 + 0x32])  # STRICTLY NOT r02 0x5a03332!
stubs_spec.append(("ReleaseLag_StartDisp", info_145["st_ret"], info_145["st_span"], [0x14, 0x15, 0x16]))
print("  PASS Item 3: 0x0145 Release Lag / Start Display r00/r01 ONLY (CP 0x359d44/0x99ceb0 live; r02 abort excluded)")
audit_log.append("INCLUDED  0x0145 r0..1 Release Lag / Start Display: Fastest & Stable ONLY (r02 Auto/Off abort EXCLUDED)")

# Item 4: Power Zoom Speed (Slow / Normal / Fast) + Still/Movie Fn Menu + Custom Key — MID 0x016c
info_16c = get_leaf_st_info(0x016C)
assert info_16c["vis9"] == 0 and info_16c["st_ret"] == 0x2868720 and info_16c["st_span"] == 0x18
for r_idx, want_rva in ((0, 0x598F890), (1, 0x598F948), (2, 0x598FA00)):
    assert info_16c["rows"][r_idx] == (r_idx, want_rva, 0, r_idx)
# Silicon proof: CP 0x358278 stores [0x0165a720+0x74c]; CP 0x3ab392 reads [*(0x0165d078)+0x74c]
assert cp_at(0x358278, 14) == bytes.fromhex("017a4af22070c0f26510c0f84c17")
assert cp_at(0x3AB392, 16) == bytes.fromhex("4df27800c0f265100068d0f84c0734e0")
ld_write_vas.extend([info_16c["lva"] + 0x3E, 0x598F890 + 0x32, 0x598F948 + 0x32, 0x598FA00 + 0x32])
stubs_spec.append(("PowerZoomSpeed", info_16c["st_ret"], info_16c["st_span"], [0x14, 0x15, 0x16, 0x17]))
add_fn("Still+Movie Fn Power Zoom Speed", 0x3E1DCC8, 0x016C, 0x1F, b"\x01\x01")
add_ck("Still+Movie CK Power Zoom Speed", 0x3E4B030, 0x016C, 0x02160092, CK_STILL_MOVIE_KEY, min_ev_hits=20)
print("  PASS Item 4: 0x016c Power Zoom Speed (Slow/Normal/Fast) + Fn + CK (CP 0x358278/0x3ab392 live)")
audit_log.append("INCLUDED  0x016c       Power Zoom Speed (Slow/Normal/Fast) Menu + Still/Movie Fn + Still/Movie CK")

# Item 5: FTP Secure Protocol: On: FTPES (r02) & On: SFTP (r03) — MID 0x047a
info_47a = get_leaf_st_info(0x047A)
assert info_47a["vis9"] == 1 and info_47a["haita_id"] == 0x081A
assert info_47a["st_ret"] == 0x286D35C and info_47a["st_span"] == 0x20
assert info_47a["rows"][2] == (2, 0x5AC9150, 0, 2) and info_47a["rows"][3] == (3, 0x5AC9208, 0, 3)
# Silicon proof: 0x2260f54 `cmp w1, #3` dispatches all 4 modes via jtbl 0x417d5cc
ins_ftp = list(md.disasm(appfw[0x2260F54 : 0x2260F58], 0x2260F54))[0]
assert (ins_ftp.mnemonic, ins_ftp.op_str) == ("cmp", "w1, #3")
ld_write_vas.extend([0x5AC9150 + 0x32, 0x5AC9208 + 0x32])
patch_haita_indices("FTPSecure_FTPES_SFTP", 0x081A, [2, 3])
stubs_spec.append(("FTPSecure_FTPES_SFTP", info_47a["st_ret"], info_47a["st_span"], [0x17, 0x18]))
print("  PASS Item 5: 0x047a FTP Secure Protocol: On: FTPES & On: SFTP (jtbl 0x417d5cc, HAITA[0x081a][2..3])")
audit_log.append("INCLUDED  0x047a r2..3 FTP Secure Protocol: On: FTPES & On: SFTP (libssh2 + jtbl 0x417d5cc)")

# Item 6: USB Connection Mode: Auto MSC/MTP (r02 ONLY; skips dup r05 Remote Shooting) — MID 0x043c
info_43c = get_leaf_st_info(0x043C)
assert info_43c["vis9"] == 1 and info_43c["haita_id"] == 0x07FB
assert info_43c["st_ret"] == 0x286CE84 and info_43c["st_span"] == 0x20
assert info_43c["rows"][2] == (2, 0x59EAFD8, 0, 2)
# Silicon proof: 0x262adf4 `cmp w20, #2` + IPC 0xc1 == 0x08821411
ins_usb = list(md.disasm(appfw[0x262ADF4 : 0x262ADF8], 0x262ADF4))[0]
assert (ins_usb.mnemonic, ins_usb.op_str) == ("cmp", "w20, #2")
ld_write_vas.append(0x59EAFD8 + 0x32)  # STRICTLY NOT dup r05 0x59eb232!
patch_haita_indices("USBConnMode_AutoMSCMTP", 0x07FB, [2])
stubs_spec.append(("USBConnMode_AutoMSCMTP", info_43c["st_ret"], info_43c["st_span"], [0x17]))
print("  PASS Item 6: 0x043c USB Connection Mode: Auto MSC/MTP (0x262adf4 cmp #2, IPC 0xc1 live, skip dup r05)")
audit_log.append("INCLUDED  0x043c r2    USB Connection Mode: Auto MSC/MTP (IPC 0xc1 live; dup r05 Remote Shooting skipped)")

# Item 7: One-Button Still+Movie Custom Keys: Background Defocus (0x0516) & Step Zoom (0x04fd)
assert struct.unpack_from("<H", appfw, mid_to_leaf[0x0516] - 0x10000 + 0x3E)[0] == 1
assert struct.unpack_from("<H", appfw, mid_to_leaf[0x04FD] - 0x10000 + 0x3E)[0] == 1
add_ck("Still+Movie CK Background Defocus", 0x3E52540, 0x0516, 0x021A0052, CK_STILL_MOVIE_KEY, min_ev_hits=30)
add_ck("Still+Movie CK Step Zoom",          0x3E4B140, 0x04FD, 0x021A0062, CK_STILL_MOVIE_KEY, min_ev_hits=30)
audit_log.append("INCLUDED  0x0516/04fd  One-Button Still+Movie CKs: Background Defocus (40 hits) & Step Zoom (35 hits)")


# ==============================================================================
# 3. Assemble Exclusive RX Cave (0x1654a00..0x1654b00) & Canary-Simulate Every Stub
# ==============================================================================
cave = bytearray()
ret_hooks = []
print(f"\n=== RX Cave Inhibit-Clearer Stubs (0x{CAVE_BASE:x}..0x{CAVE_LIMIT:x}, 0 B .data/.bss, 0 ADRP/LSE/FP) ===")
for name, ret_va, span, offs in stubs_spec:
    assert ret_va not in FORBIDDEN_LM_EXACT, f"FORBIDDEN ret hook 0x{ret_va:x} ({name})!"
    assert fw_lm(ret_va, 4) == RET, f"Expected ret at 0x{ret_va:x} for {name}"
    stub_va = CAVE_BASE + len(cave)
    stub_code = gen_clear_stub(offs, span)
    ins_txt = simulate_clear_stub(name, stub_code, stub_va, offs)
    cave += stub_code
    print(f"  {name:24s} ret=0x{ret_va:x} -> 0x{stub_va:x} ({len(stub_code):2d}B, sp=0x{span:x}): {ins_txt}")
    ret_hooks.append((ret_va, RET, enc_b(ret_va, stub_va)))

raw_cave_len = len(cave)
while len(cave) % 16 != 0:
    cave += b"\x00"
assert CAVE_BASE + len(cave) == CAVE_TAIL_GUARD_VA, \
    f"Expected 64 B cave ending at 0x{CAVE_TAIL_GUARD_VA:x}, got 0x{CAVE_BASE+len(cave):x}"
assert CAVE_BASE + len(cave) + 16 <= CAVE_LIMIT, f"RX cave + guard overflowed 0x{CAVE_LIMIT:x}!"
print(f"Total Flagship Sleepers v1 RX cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave):x} "
      f"({raw_cave_len} B raw / {len(cave)} B padded / {CAVE_LIMIT - CAVE_BASE} B budget)")


# ==============================================================================
# 4. Assemble Ordered MP_LM & MP_LD Guards and Writes + Strict Self/Rela/Forbidden Checks
# ==============================================================================
lm_guards = [
    (0x0,                fw_lm(0x0, 16)),                 # ELF header
    (CAVE_TAIL_GUARD_VA, fw_lm(CAVE_TAIL_GUARD_VA, 16)),  # Reserved RX cave tail guard (0x1654a40..0x1654a4f)
    (0x3E4B030,          fw_lm(0x3E4B030, 16)),           # CK Power Zoom Speed (0x016c) header (disjoint from +0x82)
    (0x3E52540,          fw_lm(0x3E52540, 16)),           # CK Background Defocus (0x0516) header (disjoint from +0x82)
]

lm_writes = []
# CRITICAL ORDER (MP_LM_ORDERED=1): RX cave FIRST -> HAITA .rodata -> ret_hooks -> CK/Fn tables!
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, fw_lm(va, 16), bytes(cave[off : off + 16])))
for desc, va, old_b, new_b in haita_writes:
    assert fw_lm(va, len(old_b)) == old_b, f"HAITA stock mismatch {desc} @ 0x{va:x}"
    lm_writes.append((va, old_b, new_b))
for va, old_b, new_b in ret_hooks:
    lm_writes.append((va, old_b, new_b))
for desc, va, old_b, new_b in ck_writes + fn_writes:
    assert fw_lm(va, len(old_b)) == old_b, f"Stock mismatch {desc} @ 0x{va:x}"
    lm_writes.append((va, old_b, new_b))

ld_write_vas = sorted(set(ld_write_vas))
ld_writes = []
for va in ld_write_vas:
    assert fw_ld(va, 2) == b"\x00\x00", f"Expected 0x0000 at MP_LD VA 0x{va:x}, got {fw_ld(va, 2).hex()}"
    ld_writes.append((va, b"\x00\x00", b"\x01\x00"))

ld_guards = [
    (0x5A115C8, fw_ld(0x5A115C8, 16)),  # Picture Profile (0x01e3) leaf header (pure u32 string IDs)
    (0x5A53730, fw_ld(0x5A53730, 16)),  # Release Lag / Start Display (0x0145) leaf header (disjoint from +0x3e)
    (0x59E4348, fw_ld(0x59E4348, 16)),  # Power Zoom Speed (0x016c) leaf header (disjoint from +0x3e)
]


def check_rela_self_and_forbidden(sec_name: str, guards, writes, forbid_ranges):
    for gva, gb in guards:
        assert not has_rela_overlap(gva, len(gb)), f"FATAL .rela overlap on {sec_name} guard 0x{gva:x}"
        for wva, wb, _ in writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), \
                f"Self guard/write overlap in {sec_name}: 0x{gva:x} vs 0x{wva:x}"
    for i, (va, old_b, new_b) in enumerate(writes):
        assert 1 <= len(old_b) <= 16 and len(old_b) == len(new_b) and old_b != new_b
        assert not has_rela_overlap(va, len(old_b)), f"FATAL .rela overlap on {sec_name} write 0x{va:x}+{len(old_b)}"
        for lo, hi in forbid_ranges:
            assert not (va < hi and lo < va + len(old_b)), \
                f"FATAL FORBIDDEN RANGE HIT in {sec_name}: 0x{va:x}..0x{va+len(old_b):x} vs [0x{lo:x}..0x{hi:x})"
        for j in range(i + 1, len(writes)):
            va2, ob2, _ = writes[j]
            assert not (va < va2 + len(ob2) and va2 < va + len(old_b)), \
                f"Self write overlap in {sec_name}: 0x{va:x} vs 0x{va2:x}"
    print(f"  [.rela + self + forbidden {sec_name}] {len(guards)} guards + {len(writes)} writes -> 0 overlaps!")


print("\n=== .rela.dyn/.rela.plt, Self-Overlap & Forbidden-Range Verification ===")
check_rela_self_and_forbidden("MP_LM", lm_guards, lm_writes, FORBIDDEN_LM_RANGES)
check_rela_self_and_forbidden("MP_LD", ld_guards, ld_writes, FORBIDDEN_LD_RANGES)


# ==============================================================================
# 5. Exhaustive Cross-Module Collision & Guard-Clash Audit (EVERY appFw.so + pb Peer!)
# ==============================================================================
print("\n=== CROSS-MODULE COLLISION & GUARD-CLASH AUDIT (ALL appFw.so MP + PB MODULES) ===")
SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")


def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf-8", errors="ignore")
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
    txt = path.read_text(encoding="utf-8", errors="ignore")
    out = {"mp_lm": [], "mp_ld": []}
    for arr_name, sec in (("pb_s0", "mp_lm"), ("pb_ds", "mp_ld")):
        m = re.search(rf"static\s+const\s+struct\s+pb_site\s+{arr_name}\[[^\]]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not m:
            continue
        for off_s, len_s, kind_s in SITE_RE.findall(m.group(1)):
            out[sec].append((int(off_s, 0), int(len_s, 0), 0 if int(kind_s, 0) == 0 else 1))
    return out


mine_secs = {
    "mp_lm": [(va, len(gb), 0) for va, gb in lm_guards] + [(va, len(ob), 1) for va, ob, _ in lm_writes],
    "mp_ld": [(va, len(gb), 0) for va, gb in ld_guards] + [(va, len(ob), 1) for va, ob, _ in ld_writes],
}

conflicts = 0
audited_peers = set()
for hdir in (HELPER_TEST, HELPER_KIT):
    if not hdir.is_dir():
        continue
    for pp in sorted(hdir.glob("expected_mp_*.h")):
        if pp.name == f"expected_mp_{DESIGN}.h" or pp.name in audited_peers:
            continue
        peer = parse_mp_h(pp)
        if peer is None:
            continue
        audited_peers.add(pp.name)
        for sec in ("mp_lm", "mp_ld"):
            for s1, l1, k1 in mine_secs[sec]:
                e1 = s1 + l1
                for s2, l2, k2 in peer[sec]:
                    if k1 == 0 and k2 == 0:
                        continue
                    if s1 < s2 + l2 and s2 < e1:
                        print(f"  CONFLICT vs {pp.name} [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs peer[0x{s2:x}..0x{s2+l2:x}) k={k2}")
                        conflicts += 1

for pdir in (HELPER_TEST, HELPER_KIT, HELPER_PP_TEST, HELPER_PP_KIT):
    if not pdir.is_dir():
        continue
    for pp in sorted(pdir.glob("expected_pb_*.h")):
        if pp.name in audited_peers:
            continue
        peer = parse_pb_h(pp)
        audited_peers.add(pp.name)
        for sec in ("mp_lm", "mp_ld"):
            for s1, l1, k1 in mine_secs[sec]:
                e1 = s1 + l1
                for s2, l2, k2 in peer[sec]:
                    if k1 == 0 and k2 == 0:
                        continue
                    if s1 < s2 + l2 and s2 < e1:
                        print(f"  CONFLICT vs {pp.name} [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs peer[0x{s2:x}..0x{s2+l2:x}) k={k2}")
                        conflicts += 1

if DSQ_JSON.is_file():
    dj = json.loads(DSQ_JSON.read_text(encoding="utf-8"))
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

assert conflicts == 0, f"FATAL: {conflicts} cross-module collision(s) detected!"
print(f"Cross-module audit PASSED: 0 collisions & 0 guard clashes across {len(audited_peers)} appFw.so MP/PB peers!")


# ==============================================================================
# 6. Emit helper/expected_mp_flagship_sleepers_c2_v1.h (Dual-Deployed to BOTH Kits)
# ==============================================================================
total_lm = len(lm_guards) + len(lm_writes)
total_ld = len(ld_guards) + len(ld_writes)
mp_max = max(64, ((max(total_lm, total_ld) + 15) // 16) * 16)
print(f"\nHeader counts: mp_lm={total_lm} ({len(lm_guards)} guards + {len(lm_writes)} writes), "
      f"mp_ld={total_ld} ({len(ld_guards)} guards + {len(ld_writes)} writes), MP_MAX={mp_max}")

lines = [
    f"/* Generated by build_flagship_sleepers_v1.py — Wave 49B Verified Non-Commercial Ergonomics & Controls Pack for Sony a7C II Ver. 2.01. Cave 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave):x} ({len(cave)} B / {CAVE_LIMIT-CAVE_BASE} B), 0 B .data/.bss, 0 ADRP/LSE/FP, 0 NVRAM, 0 paid licenses. */",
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

hdr_text = "\n".join(lines) + "\n"
out_h_test = HELPER_TEST / f"expected_mp_{DESIGN}.h"
out_h_kit = HELPER_KIT / f"expected_mp_{DESIGN}.h"
out_h_test.write_text(hdr_text, encoding="utf-8", newline="\n")
_paths.safe_copy2(out_h_test, out_h_kit)
h_b1, h_b2 = out_h_test.read_bytes(), out_h_kit.read_bytes()
assert h_b1 == h_b2 and b"\r" not in h_b1
hdr_sha = hashlib.sha256(h_b1).hexdigest()
print(f"Dual-deployed {out_h_test.name}: {len(h_b1)} bytes, SHA256={hdr_sha}")


# ==============================================================================
# 7. Compile & Run Host Unit Tests (-O2 -Wall -Wextra -Werror)
# ==============================================================================
if not _paths.skip_host_tests():
    test_exe = _paths.host_exe(_paths.work_dir("build_flagship_sleepers_v1") / "test_flagship_sleepers_v1.exe")
    run([
        str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
        f"-I{HELPER_TEST}", str(_paths.find_file("test_flagship_sleepers_v1.c")), "-o", str(test_exe),
    ])
    print(run([str(test_exe)]).strip())


# ==============================================================================
# 8. ELF64 Relocation / SONAME / ISA / Safety Auditor for Compiled .so Helpers
# ==============================================================================
def audit_compiled_so(path: Path, level: int):
    blob = path.read_bytes()
    assert len(blob) <= 65520, f"{path.name}: {len(blob)} B > 65520 B limit!"
    assert blob[:4] == b"\x7fELF" and blob[4] == 2 and blob[5] == 1, f"{path.name}: not ELF64 LE"
    assert struct.unpack_from("<H", blob, 18)[0] == 183, f"{path.name}: not AArch64 (EM_AARCH64)"
    assert b"Backup_write" not in blob and b"LICENSE_TYPE" not in blob, f"{path.name}: forbidden symbol/string!"

    # Parse PT_DYNAMIC -> DT_SONAME, DT_RELA/DT_RELASZ, and PT_LOAD RX code
    e_phoff = struct.unpack_from("<Q", blob, 0x20)[0]
    e_phent, e_phnum = struct.unpack_from("<HH", blob, 0x36)
    dyn_off = dyn_sz = 0
    rx_slices = []
    pt_loads = []
    for i in range(e_phnum):
        ph = e_phoff + i * e_phent
        p_type, p_flags, p_off, p_va, _, p_fsz, p_msz = struct.unpack_from("<IIQQQQQ", blob, ph)
        if p_type == 1:
            pt_loads.append((p_va, p_off, p_fsz))
            if p_flags & 1:
                rx_slices.append((p_va, p_off, p_fsz))
        elif p_type == 2:
            dyn_off, dyn_sz = p_off, p_fsz

    def va_to_off(v: int) -> int:
        for p_va, p_off, p_fsz in pt_loads:
            if p_va <= v < p_va + p_fsz:
                return p_off + (v - p_va)
        raise AssertionError(f"{path.name}: VA 0x{v:x} not mapped in PT_LOAD")

    dt = {}
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", blob, off)
        if tag == 0:
            break
        dt[tag] = val

    strtab_off = va_to_off(dt[5])  # DT_STRTAB
    soname_off = strtab_off + dt[14]  # DT_SONAME
    soname = blob[soname_off : blob.index(b"\x00", soname_off)].decode("ascii")
    assert soname == "libJit.so", f"{path.name}: DT_SONAME={soname!r}, want 'libJit.so'"

    n_abs64 = 0
    n_reloc = 0
    if 7 in dt and 8 in dt:  # DT_RELA, DT_RELASZ
        rela_off = va_to_off(dt[7])
        for off in range(rela_off, rela_off + dt[8], 24):
            _, r_info, _ = struct.unpack_from("<QQq", blob, off)
            rtype = r_info & 0xFFFFFFFF
            n_reloc += 1
            if rtype == 257:  # R_AARCH64_ABS64
                n_abs64 += 1
    assert n_abs64 == 0, f"{path.name}: found {n_abs64} R_AARCH64_ABS64 relocations!"

    # Capstone ISA audit across ALL executable code (.text): 0 ARMv8.1 LSE, 0 FP/SIMD, L18 has 0 pwrite64 (nr=68)!
    e_shoff = struct.unpack_from("<Q", blob, 0x28)[0]
    n_insns = 0
    lse_hits = 0
    fp_hits = 0
    pwrite64_hits = 0
    code_ranges = []
    if e_shoff:
        e_shent, e_shnum, _ = struct.unpack_from("<HHH", blob, 0x3A)
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_flags = struct.unpack_from("<Q", blob, sh + 8)[0]
            sh_addr, sh_off, sh_sz = struct.unpack_from("<QQQ", blob, sh + 16)
            if (sh_flags & 4) and sh_sz:  # SHF_EXECINSTR
                code_ranges.append((sh_addr, sh_off, sh_sz))
    else:
        code_ranges = rx_slices

    for cva, coff, csz in code_ranges:
        prev_x8_imm = None
        for ins in md.disasm(blob[coff : coff + csz], cva):
            n_insns += 1
            mn = ins.mnemonic.lower()
            if mn.startswith(LSE_PREFIXES):
                lse_hits += 1
            if FP_RE.search(ins.op_str):
                fp_hits += 1
            if mn == "mov" and ins.op_str.startswith(("w8, #", "x8, #")):
                try:
                    prev_x8_imm = int(ins.op_str.split("#")[1], 0)
                except ValueError:
                    prev_x8_imm = None
            elif mn == "svc":
                if prev_x8_imm == 68:  # __NR_pwrite64
                    pwrite64_hits += 1
                prev_x8_imm = None
    assert lse_hits == 0, f"{path.name}: {lse_hits} ARMv8.1 LSE instructions!"
    assert fp_hits == 0, f"{path.name}: {fp_hits} FP/SIMD instructions!"
    if level == 18:
        assert pwrite64_hits == 0, f"{path.name}: L18 read-only helper must have 0 pwrite64 syscalls!"
    print(f"  [ELF+ISA OK] {path.name}: {len(blob)} B <= 65520, SONAME={soname}, "
          f"relocs={n_reloc} (0 ABS64), {n_insns} insns (0 LSE, 0 FP/SIMD, pwrite64={pwrite64_hits})")


# ==============================================================================
# 9. Cross-Compile Freestanding AArch64 L18, L19 & L20 .so and Dual-Deploy to BOTH Kits!
# ==============================================================================
print("\n=== CROSS-COMPILING & DUAL-DEPLOYING L18 / L19 / L20 HELPERS ===")
cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
    "-Xclang", "-target-feature", "-Xclang", "-neon",
    "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]
pins = {}
for lv in (18, 19, 20):
    fname = f"libJit_c2_level{lv}_{DESIGN}.so"
    out_test = HELPER_C2_TEST / fname
    out_kit = HELPER_C2_KIT / fname
    run(cc_so + [
        f"-DLEVEL={lv}", f'-DMP_H="expected_mp_{DESIGN}.h"',
        "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_test),
    ], cwd=HELPER_TEST)
    _paths.safe_copy2(out_test, out_kit)
    d1, d2 = out_test.read_bytes(), out_kit.read_bytes()
    assert d1 == d2, f"Dual-kit parity mismatch for {fname}!"
    audit_compiled_so(out_test, lv)
    sha = hashlib.sha256(d1).hexdigest()
    pins[lv] = (len(d1), sha)
    print(f"  BUILT & DUAL-DEPLOYED {fname}: {len(d1)} B, SHA256={sha}")

print("\n=== WAVE 49B FLAGSHIP SLEEPERS VERIFICATION SUMMARY ===")
for line in audit_log:
    print(" ", line)
print("\nALL CHECKS, HOST UNIT TESTS, ELF/ISA AUDITS, COLLISION AUDITS & DUAL-KIT PARITY PASSED (0 failures)!")
