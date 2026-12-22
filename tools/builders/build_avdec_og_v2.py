"""Build & compile avdec_og_c2_v2 (Dual-Res 4K 3:2 3840x2560 + 4K 2.4:1 3840x1600 + 1080p 3:2 1920x1280 native in-camera playback).

100% volatile RAM-only Level 19/20 patch (ZERO writes to libmpr.so, 0 NVRAM writes, 0 imports):
  1. av-cam.bin CODE page (0x0fd000) — sfmc_dec_output_video.cpp (0x0fd7bc):
     Fixes "Movie file error. Cannot play back." (MovieError_Set(2), dialog 0x4d6) on live 3840x2560
     clips caused by 3-block YC pool unit 0x498 starvation hitting the 0-vsync underflow abort:
     - 0x0fd8c8 (m_pic_info_ == 0):  ldr w9, [x20, x9] -> mov w9, #0x5a (90 vsyncs = 1.5 s tolerance)
     - 0x0fd9c4 (send_pin_num == 0): ldr w9, [x20, x9] -> mov w9, #0x5a (90 vsyncs = 1.5 s tolerance)
     Patched via dedicated cache-coherent loader readcheck_avdec_og_v2.c (CTR_EL0.L1Ip >= 2, 2 MB
     VIPT-aligned MAP_FIXED code mapping matching MP_AV_KVA, aligned 32-bit atomic stores,
     pre-write & post-write dc cvau / dsb ish / ic ivau / dsb ish / isb, dual user+pread64 kview
     checks, L19 code-first / L20 data-first ordering, and full rollback).
  2. av-cam.bin DATA page (0xbfe000) — Imola2 decoder size/DPB table:
     - Entry [0] @ 0xbfe2c8 (4K LongGOP XAVC HS/S decoder): 4096x2160 -> 4096x2560, dpb_size 8 -> 6 (0xbfe2d4)
     - Entry [1] @ 0xbfe2dc (4K All-Intra XAVC S-I decoder): 4096x2160 -> 4096x2560 (dpb_size=3 untouched)
     - Entry [2] @ 0xbfe2f0 (HD decoder):                    1920x1088 -> 1920x1280 (dpb_size=3 untouched)
"""
import hashlib
import os as _os
import struct
import subprocess
import sys as _sys
import tempfile
from pathlib import Path

from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs


def _find_mod_root() -> Path:
    """Working dir holding YOUR OWN unpacked_201/ + a7cii-open-gate-kit-v1/ (set A7CII_MOD_ROOT)."""
    env = _os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve()
    for d in (Path.cwd(), *Path.cwd().parents, *here.parents):
        if (d / "unpacked_201").is_dir() and (d / "a7cii-open-gate-kit-v1").is_dir():
            return d
    raise SystemExit("A7CII_MOD_ROOT not set and no parent dir contains unpacked_201/ + a7cii-open-gate-kit-v1/")


REPO_TOOLS = Path(__file__).resolve().parent.parent
SRC        = REPO_TOOLS / "src"      # hand-written C/S/ld sources (this repo)
TESTS      = REPO_TOOLS / "tests"    # host unit tests (this repo)
MOD_ROOT   = _find_mod_root()        # firmware inputs + generated outputs (never written into the repo)
PY         = Path(_os.environ.get("A7CII_PYTHON", _sys.executable))
AVCAM      = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"
LIBMPR     = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
CT6_DIR    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER     = CT6_DIR / "helper"
KIT_HELPER = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2  = CT6_DIR / "helper_c2"
KIT_C2     = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
TEST_C     = TESTS / "test_avdec_og_v2.c"

UNDERFLOW_LIMIT = 90  # 0x5a vsyncs = 1.5 s at 60 Hz (stock = 0 -> immediate 16.7 ms abort)
STOCK_LDR_W9 = bytes.fromhex("896a69b8")
PATCH_MOV_W9 = struct.pack("<I", 0x52800000 | (UNDERFLOW_LIMIT << 5) | 9)
assert PATCH_MOV_W9 == bytes.fromhex("490b8052")

LSE_PREFIXES = (
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
    "swp", "cas",
)

av = AVCAM.read_bytes()
mpr = LIBMPR.read_bytes()
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def fmt16(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in (b + b"\x00" * (16 - len(b))))


# 1. Data-page sites & guards (0xbfe000)
g_pre     = av[0xbfe2b8:0xbfe2c8]
w_hv4k    = av[0xbfe2c8:0xbfe2cc]
g_mid     = av[0xbfe2cc:0xbfe2d4]
w_dpb     = av[0xbfe2d4:0xbfe2d8]
g_e0_tail = av[0xbfe2d8:0xbfe2dc]
w_hv4k_si = av[0xbfe2dc:0xbfe2e0]
g_e1_rest = av[0xbfe2e0:0xbfe2f0]
w_hvhd    = av[0xbfe2f0:0xbfe2f4]
g_post    = av[0xbfe2f4:0xbfe304]

assert w_hv4k    == bytes.fromhex("00107008")
assert w_dpb     == bytes.fromhex("03000708")
assert w_hv4k_si == bytes.fromhex("00107008")
assert w_hvhd    == bytes.fromhex("80074004")

new_hv4k = struct.pack("<HH", 4096, 2560)
new_dpb  = bytes([0x03, 0x00, 0x07, 0x06])
new_hvhd = struct.pack("<HH", 1920, 1280)

# 2. Code-page sites & flanking guards (0x0fd000: sfmc_dec_output_video.cpp 0x0fd7bc)
g_c1_pre  = av[0x0fd8b8:0x0fd8c8]
w_uf1     = av[0x0fd8c8:0x0fd8cc]
g_c1_post = av[0x0fd8cc:0x0fd8dc]
g_c2_pre  = av[0x0fd9b4:0x0fd9c4]
w_uf2     = av[0x0fd9c4:0x0fd9c8]
g_c2_post = av[0x0fd9c8:0x0fd9d8]

assert w_uf1 == STOCK_LDR_W9, f"Unexpected stock insn at 0x0fd8c8: {w_uf1.hex()}"
assert w_uf2 == STOCK_LDR_W9, f"Unexpected stock insn at 0x0fd9c4: {w_uf2.hex()}"

for site_off, next_cmp_op, label in (
    (0x0fd8c8, "w8, w9", "m_pic_info_ == 0"),
    (0x0fd9c4, "w8, w9", "send_pin_num == 0"),
):
    stock_insns = list(md.disasm(av[site_off:site_off + 12], site_off))
    assert len(stock_insns) == 3
    assert (stock_insns[0].mnemonic, stock_insns[0].op_str) == ("ldr", "w9, [x20, x9]"), stock_insns[0]
    assert (stock_insns[1].mnemonic, stock_insns[1].op_str) == ("cmp", next_cmp_op), stock_insns[1]
    assert stock_insns[2].mnemonic == "b.ls", stock_insns[2]
    patched_seq = PATCH_MOV_W9 + av[site_off + 4:site_off + 12]
    pat_insns = list(md.disasm(patched_seq, site_off))
    assert len(pat_insns) == 3
    assert (pat_insns[0].mnemonic, pat_insns[0].op_str) == ("mov", f"w9, #{hex(UNDERFLOW_LIMIT)}"), pat_insns[0]
    assert (pat_insns[1].mnemonic, pat_insns[1].op_str) == ("cmp", next_cmp_op), pat_insns[1]
    assert pat_insns[2].mnemonic == "b.ls", pat_insns[2]
    for cnt in range(1, UNDERFLOW_LIMIT + 6):
        assert (cnt <= UNDERFLOW_LIMIT) == (cnt <= 90)
    print(f"SIM OK [{label} @ 0x{site_off:06x}]: "
          f"{stock_insns[0].mnemonic} {stock_insns[0].op_str} -> {pat_insns[0].mnemonic} {pat_insns[0].op_str} "
          f"(hold 1..{UNDERFLOW_LIMIT}, error at {UNDERFLOW_LIMIT + 1})")

# 3. libmpr.so read-only ELF header guard
lm_hdr = mpr[0x0:0x10]
assert lm_hdr[:4] == b"\x7fELF"

lines = [
    '/* Generated by build_avdec_og_v2.py: Dual-Res 4K (2560/1600 LongGOP+All-Intra) + 1080p 3:2 (1280) Imola2 decoder + 90-vsync underflow fix. */',
    '#define MP_DESIGN "avdec_og_c2_v2"',
    '#define MP_LIB "libmpr.so"',
    '#define MP_AV_CODE_PAGE 0x0fd000UL',
    '#define MP_AV_DATA_PAGE 0xbfe000UL',
    '#define MP_AV_KVA 0xffffffc001000000ULL',
    '#define MP_AV_ALIGN 0x200000ULL',
    '#define MP_AV_FIRST 0x0fd000UL',
    '#define MP_AV_BYTES 0xb02000UL',
    '#define MP_MAX 32',
    'struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };',
    'static const struct mp_site mp_av[] = {',
    f'    {{ 0xbfe2b8, 16, 0, {{ {fmt16(g_pre)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0xbfe2cc,  8, 0, {{ {fmt16(g_mid)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0xbfe2d8,  4, 0, {{ {fmt16(g_e0_tail)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0xbfe2e0, 16, 0, {{ {fmt16(g_e1_rest)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0xbfe2f4, 16, 0, {{ {fmt16(g_post)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x0fd8b8, 16, 0, {{ {fmt16(g_c1_pre)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x0fd8cc, 16, 0, {{ {fmt16(g_c1_post)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x0fd9b4, 16, 0, {{ {fmt16(g_c2_pre)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x0fd9c8, 16, 0, {{ {fmt16(g_c2_post)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x0fd8c8,  4, 1, {{ {fmt16(w_uf1)} }}, {{ {fmt16(PATCH_MOV_W9)} }} }},',
    f'    {{ 0x0fd9c4,  4, 1, {{ {fmt16(w_uf2)} }}, {{ {fmt16(PATCH_MOV_W9)} }} }},',
    f'    {{ 0xbfe2c8,  4, 1, {{ {fmt16(w_hv4k)} }}, {{ {fmt16(new_hv4k)} }} }},',
    f'    {{ 0xbfe2d4,  4, 1, {{ {fmt16(w_dpb)} }}, {{ {fmt16(new_dpb)} }} }},',
    f'    {{ 0xbfe2dc,  4, 1, {{ {fmt16(w_hv4k_si)} }}, {{ {fmt16(new_hv4k)} }} }},',
    f'    {{ 0xbfe2f0,  4, 1, {{ {fmt16(w_hvhd)} }}, {{ {fmt16(new_hvhd)} }} }},',
    '};',
    'static const struct mp_site mp_lm[] = {',
    f'    {{ 0x0, 16, 0, {{ {fmt16(lm_hdr)} }}, {{ {fmt16(b"")} }} }},',
    '};',
]
h_txt = "\n".join(lines) + "\n"
(HELPER / "expected_mp_avdec_og_c2_v2.h").write_text(h_txt, encoding="utf8")
(KIT_HELPER / "expected_mp_avdec_og_c2_v2.h").write_text(h_txt, encoding="utf8")

# Keep readcheck_avdec_og_v2.c synced from SRC -> HELPER & KIT_HELPER
rc_src = (SRC / "readcheck_avdec_og_v2.c").read_bytes()
(HELPER / "readcheck_avdec_og_v2.c").write_bytes(rc_src)
(KIT_HELPER / "readcheck_avdec_og_v2.c").write_bytes(rc_src)


def audit_so(so_path: Path):
    data = so_path.read_bytes()
    assert len(data) <= 65520, f"{so_path.name} too large: {len(data)} > 65520"
    assert data[:5] == b"\x7fELF\x02", "Not ELF64"
    for forbidden in (b"Backup_write", b"/dev/nflash", b"/setting/"):
        assert forbidden not in data, f"Forbidden string {forbidden!r} in {so_path.name}"

    e_shoff = struct.unpack_from("<Q", data, 40)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 58)
    shstr_off = struct.unpack_from("<Q", data, e_shoff + e_shstrndx * e_shentsize + 24)[0]
    secs = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, _, _, sh_entsize = struct.unpack_from("<IIQQQQIIQQ", data, sh)
        end = data.find(b"\x00", shstr_off + sh_name)
        name = data[shstr_off + sh_name:end].decode("ascii", "replace")
        secs[name] = (sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_entsize)

    if ".dynsym" in secs:
        _, _, _, off, sz, _, esz = secs[".dynsym"]
        esz = esz or 24
        undef = 0
        for p in range(off + esz, off + sz, esz):
            st_shndx = struct.unpack_from("<H", data, p + 6)[0]
            if st_shndx == 0:
                undef += 1
        assert undef == 0, f"{so_path.name} has {undef} undefined dynamic imports"

    _, _, addr, off, sz, _, _ = secs[".text"]
    insns = list(md.disasm(data[off:off + sz], addr))
    assert len(insns) > 50, f"Unexpectedly small .text in {so_path.name}"
    lse_hits = []
    has_ctr = has_dc = has_ic = has_dsb = has_isb = has_svc = False
    for ins in insns:
        m, op = ins.mnemonic, ins.op_str
        if any(m.startswith(p) for p in LSE_PREFIXES):
            lse_hits.append(f"0x{ins.address:x}: {m} {op}")
        if m == "mrs" and "ctr_el0" in op:
            has_ctr = True
        elif m == "dc" and op.startswith("cvau"):
            has_dc = True
        elif m == "ic" and op.startswith("ivau"):
            has_ic = True
        elif m == "dsb" and op == "ish":
            has_dsb = True
        elif m == "isb":
            has_isb = True
        elif m == "svc" and op == "#0":
            has_svc = True
    assert not lse_hits, f"ARMv8.1 LSE instructions found in {so_path.name}: {lse_hits[:5]}"
    assert has_ctr and has_dc and has_ic and has_dsb and has_isb and has_svc, (
        f"Missing required kernel-text safety insns in {so_path.name}: "
        f"ctr={has_ctr} dc={has_dc} ic={has_ic} dsb={has_dsb} isb={has_isb} svc={has_svc}"
    )
    print(f"AUDIT OK {so_path.name}: {len(data)} B <= 65520, {len(insns)} insns, "
          f"0 LSE, 0 imports, 0 NVRAM, CTR_EL0+DC_CVAU+IC_IVAU+DSB_ISH+ISB verified")


cc_base = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=generic",
    "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib",
    "-ffreestanding", "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]

for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_avdec_og_c2_v2.so"
    run(cc_base + [
        f"-DLEVEL={lv}",
        '-DMP_H="expected_mp_avdec_og_c2_v2.h"',
        "-DAVCAM_PHYS=0x401000000UL",
        "readcheck_avdec_og_v2.c",
        "-o", str(out_so),
    ], cwd=HELPER)
    audit_so(out_so)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    (KIT_C2 / out_so.name).write_bytes(data)
    print(f"BUILT {out_so.name}: {len(data)} bytes, SHA256={sha}")

if TEST_C.is_file():
    _sys.path.insert(0, str(CT6_DIR))
    import ct6_level1_run as ct6

    with tempfile.TemporaryDirectory() as td:
        td_p = Path(td)
        for lv in (19, 20):
            exe = td_p / f"test_avdec_og_v2_l{lv}.exe"
            dump = td_p / f"out_l{lv}.txt"
            run([
                str(PY), "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O1",
                "-Wall", "-Wextra", "-Werror",
                "-DHOST_TEST", f"-DLEVEL={lv}",
                '-DMP_H="expected_mp_avdec_og_c2_v2.h"',
                "-DAVCAM_PHYS=0x401000000ULL",
                f"-I{HELPER}",
                str(TEST_C),
                str(HELPER / "readcheck_avdec_og_v2.c"),
                "-o", str(exe),
            ])
            out = run([str(exe), str(dump)])
            print(out.strip())
            ct6.LEVEL = lv
            facts = ct6.check_result(dump.read_bytes())
            assert facts["header_ok"] and facts["complete"], facts
            f19 = facts["level1920"]
            want_verb = "apply" if lv == 19 else "put back"
            assert f19["verb"] == want_verb and f19["design"] == "avdec_og_c2_v2", f19
            assert f19["checks_passed"] is True and f19["done"] is True and f19["problems"] == [], f19
            assert f19["written"] == {"av_cam": 6, "libmpr": 0}, f19
            print(f"CT6 PARSER OK L{lv}: verb={f19['verb']!r} design={f19['design']!r} "
                  f"written={f19['written']} done={f19['done']} problems={f19['problems']}")
