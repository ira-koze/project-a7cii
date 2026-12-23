"""Build, host-test, Capstone-verify, and cross-compile Wave 15.1 Fixed 0x0820 Driver Modules
(STRICTLY inside wave15_staging/w151_ff60p_fix/):
  1. Mode B (Gate 3): pal50_ff241_lab_c2_v1  (Level 16/17: PAL 50p 95%-FF 2.4:1, 7008x2784, dual-core L/R, 12-bit, 19.45 ms)
  2. Mode C (Gate 2): ff60p_lab_c2_v1        (Level 16/17: MODE_SEL=0x08 + 0x0820, 3504px, 11-bit Mconv, 16:9 / 3:2 OG / 2.4:1)
  3. Baseline (Gate 1): ff60p_base_c2_v1     (Level 16/17: 0x0820 -> 100% stock 0x0b20 col 8, 2334x1314, 12-bit, 9.48 ms)

Wave 15.1 Forensic Root-Cause Fixes:
  - Compiles Thumb-2 with -mno-unaligned-access (eliminates Hardware Data Abort in Strongly-Ordered 0x00109000..0x00127fff!)
  - Strictly 4B-aligned {u32 count, (u32 idx, u32 val)...} deltas (eliminates ldr.w ip,[r1,#2] @ 0x0012080a!)
  - Padded 48B (8B-aligned) w15_profile_desc + 64B-aligned W15_ADDR_STATE @ 0x00117140 + volatile word writes (0 non-8B LDRD/STRD!)
  - Hooks Camera::DFECore::DfeCoreCtrl (0x00873fb0 & 0x00874094) + mirrors rec30[0x118] = imx[0x667] (fixes all 11 DFE callers!)
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import json
import struct
import subprocess
from pathlib import Path
import capstone
from camcore_synth import get_words, synth_dual_core_3504, synth_dual_core_height, synth_single_core_video, synth_zaf_3516

MOD_ROOT = _paths.MOD_ROOT
STAGING  = _paths.work_dir("build_modes_b_c_base")
PY       = _paths.PY
CPAPP    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
SENCORE  = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
HELPER   = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"

BASE            = 0x00108000
DRV_RX_BASE     = 0x00c2f5c0
DRV_RX_LIMIT    = 0x00c2fc40  # 1664 B strictly free in stock, menus-only, multi-pal, Mode A, & og_multi_cp_w15!

W15_ADDR_REG         = 0x00117000
W15_ADDR_CFG         = 0x00117040
W15_ADDR_STATE       = 0x00117140
W15_ADDR_DFE_ENTRY30 = W15_ADDR_STATE + 0x48
W15_ADDR_REC30       = 0x0011a800 + 30 * 0x170
W15_ADDR_SPI_BASE    = 0x00117200
W15_ADDR_ZPD_OPB     = 0x00117400
W15_ADDR_BUNDLES     = 0x00117500
W15_ADDR_DELTAS      = 0x00120800
W15_ADDR_DELTAS_LIM  = 0x00123000

cp  = CPAPP.read_bytes()
mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)


def rd(va: int, n: int) -> bytes:
    return cp[va - BASE : va - BASE + n]


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def enc_t32(hw1, hw2): return struct.pack("<HH", hw1, hw2)
def enc_t16(hw):       return struct.pack("<H", hw)


def enc_movw_t3(rd_reg, imm16):
    imm4 = (imm16 >> 12) & 0xf
    i    = (imm16 >> 11) & 1
    imm3 = (imm16 >> 8)  & 7
    imm8 = imm16 & 0xff
    return enc_t32(0xf240 | (i << 10) | imm4, (imm3 << 12) | (rd_reg << 8) | imm8)


def enc_movt_t1(rd_reg, imm16):
    imm4 = (imm16 >> 12) & 0xf
    i    = (imm16 >> 11) & 1
    imm3 = (imm16 >> 8)  & 7
    imm8 = imm16 & 0xff
    return enc_t32(0xf2c0 | (i << 10) | imm4, (imm3 << 12) | (rd_reg << 8) | imm8)


def enc_b_w_t4(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S     = (diff >> 24) & 1
    I1    = (diff >> 23) & 1
    I2    = (diff >> 22) & 1
    imm10 = (diff >> 12) & 0x3ff
    imm11 = (diff >> 1)  & 0x7ff
    J1    = (~I1 ^ S) & 1
    J2    = (~I2 ^ S) & 1
    return enc_t32(0xf000 | (S << 10) | imm10, 0x9000 | (J1 << 13) | (J2 << 11) | imm11)


def enc_bl_t1(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S     = (diff >> 24) & 1
    I1    = (diff >> 23) & 1
    I2    = (diff >> 22) & 1
    imm10 = (diff >> 12) & 0x3ff
    imm11 = (diff >> 1)  & 0x7ff
    J1    = (~I1 ^ S) & 1
    J2    = (~I2 ^ S) & 1
    return enc_t32(0xf000 | (S << 10) | imm10, 0xd000 | (J1 << 13) | (J2 << 11) | imm11)


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))


def parse_elf32_syms(elf_bytes: bytes, names):
    e_shoff = struct.unpack_from("<I", elf_bytes, 0x20)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x2e)
    shstr_off = struct.unpack_from("<I", elf_bytes, e_shoff + e_shstr * e_shent + 16)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", elf_bytes, sh)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden non-empty ELF32 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<I", elf_bytes, e_shoff + sh_link * e_shent + 16)[0]
            for off in range(sh_off, sh_off + sh_sz, 16):
                st_name, st_val, _, _, _, _ = struct.unpack_from("<IIIBBH", elf_bytes, off)
                end = elf_bytes.index(b"\x00", str_off + st_name)
                snm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    return syms


cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096", f"-I{STAGING}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{HELPER}"
]
# CRITICAL WAVE 15.1 FIX: -mno-unaligned-access prevents Clang from fusing halfword/byte loads
# into unaligned 32-bit ldr.w on Strongly-Ordered RAM 0x00109000..0x00127fff!
cc_thumb = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
    "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
    "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
    "-Wall", "-Wextra", "-Werror", f"-I{STAGING}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}"
]


# =========================================================================
# 1. Host unit test FIRST (-O2 -Wall -Wextra -Werror)
# =========================================================================
exe_t = _paths.host_exe(STAGING / "_tmp_test_0820.exe")
run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
     f"-I{STAGING}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", str(_paths.find_file("test_0820_drv.c")), str(_paths.find_file("ff60p_0820_drv.c")), "-o", str(exe_t)])
print(run([str(exe_t), str(CPAPP)]).strip())
exe_t.unlink(missing_ok=True)
(STAGING / "_tmp_test_0820.pdb").unlink(missing_ok=True)


# =========================================================================
# 2. Cross-compile shared Thumb-2 0x0820 driver into RX cave 0x00c2f5c0..0x00c2fc40!
# =========================================================================
tramp_syms = [
    "tramp_find_idx", "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
    "tramp_build_rec", "tramp_otp_hv", "tramp_gpio_find", "tramp_write_spi",
    "tramp_is_col_chg", "tramp_cc_route", "tramp_cc_head", "tramp_cc_zaf", "tramp_sel_4k60",
    "tramp_dfe_get", "tramp_dfe_ptr",
]
ld_drv = STAGING / "_tmp_drv0820.ld"
ld_drv.write_text(f"""ENTRY(tramp_find_idx)
sym_find_idx_entry    = 0x0098df73;
sym_find_idx_cont     = 0x0098df77;
sym_find_idx_notfound = 0x0098df8f;
sym_vt18_cont         = 0x0098cd8b;
sym_vt1c_cont         = 0x0098cda5;
sym_vt20_cont         = 0x0098cdc5;
sym_vt24_cont         = 0x0098cdeb;
sym_build_rec_cont    = 0x0039c46d;
sym_otp_hv_cont       = 0x0098d2bb;
sym_write_spi_cont    = 0x0098c80f;
sym_cc_route_dual     = 0x00273b53;
sym_cc_route_single   = 0x00273b63;
sym_cc_route_cont     = 0x00273a41;
sym_cc_head_cont      = 0x002731ff;
sym_cc_zaf_cont       = 0x002736bf;
sym_sel_4k60_cont     = 0x00b29ab5;
sym_dfe_get_cont      = 0x00873fb5;
sym_dfe_ptr_cont      = 0x00874099;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramp_find_idx))
        KEEP(*(.text.tramp_vt18))
        KEEP(*(.text.tramp_vt1c))
        KEEP(*(.text.tramp_vt20))
        KEEP(*(.text.tramp_vt24))
        KEEP(*(.text.tramp_build_rec))
        KEEP(*(.text.tramp_otp_hv))
        KEEP(*(.text.tramp_gpio_find))
        KEEP(*(.text.tramp_write_spi))
        KEEP(*(.text.tramp_is_col_chg))
        KEEP(*(.text.tramp_cc_route))
        KEEP(*(.text.tramp_cc_head))
        KEEP(*(.text.tramp_cc_zaf))
        KEEP(*(.text.tramp_sel_4k60))
        KEEP(*(.text.tramp_dfe_get))
        KEEP(*(.text.tramp_dfe_ptr))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

drv_c_o = STAGING / "_tmp_drv_c.o"
drv_s_o = STAGING / "_tmp_drv_s.o"
drv_elf = STAGING / "_tmp_drv.elf"
drv_bin = STAGING / "_tmp_drv.bin"
run(cc_thumb + ["-c", str(_paths.find_file("ff60p_0820_drv.c")), "-o", str(drv_c_o)])
run(cc_thumb + ["-c", str(_paths.find_file("ff60p_0820_tramps.S")), "-o", str(drv_s_o)])
run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
     f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)])
run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)])

syms = parse_elf32_syms(drv_elf.read_bytes(), set(tramp_syms))
assert len(syms) == len(tramp_syms), f"Missing symbols: {set(tramp_syms) - set(syms)}"
drv_code = drv_bin.read_bytes()
drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
print(f"\n[THUMB 0x0820 DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B / {DRV_RX_LIMIT-DRV_RX_BASE} B)")
assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, f"0x0820 driver overflowed RX cave: 0x{DRV_RX_BASE+len(drv_padded):x} > 0x{DRV_RX_LIMIT:x} ({len(drv_padded)} B)!"
assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
assert sum(i.size for i in insns) == len(drv_code), "Capstone decode gap in 0x0820 driver!"

# HARD STRONGLY-ORDERED ALIGNMENT AUDIT ON COMPILED DRIVER:
# Ban ANY non-stack LDRD/STRD to Strongly-Ordered RAM & ANY truly unaligned LDR/STR!
# (Note: Clang may emit base=0x00117041 with imm=#3/#0xf/#0x13 -> 0x00117044/50/54 which IS 4B-aligned;
#  we flag those only as info and enforce exact dynamic alignment in sim_arm_strict.py!)
flagged_hard = []
flagged_info = []
for ins in insns:
    if ins.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in ins.op_str:
        flagged_hard.append(f"0x{ins.address:08x}: {ins.mnemonic} {ins.op_str}")
    elif ins.mnemonic in ("ldr", "ldr.w", "str", "str.w") and "#" in ins.op_str and "[sp" not in ins.op_str and "[pc" not in ins.op_str and "lsl" not in ins.op_str:
        imm = int(ins.op_str.split("#")[1].split("]")[0].split(",")[0], 0)
        if imm & 3:
            if imm in (3, 0xf, 0x13):
                flagged_info.append(f"0x{ins.address:08x}: {ins.mnemonic} {ins.op_str} (0x117041-based -> 4B aligned)")
            else:
                flagged_hard.append(f"0x{ins.address:08x}: NON4B {ins.mnemonic} {ins.op_str}")
print(f"[CAPSTONE ALIGN AUDIT] {len(insns)} insns, {len(flagged_hard)} hard-flagged, {len(flagged_info)} base+1 info:")
for f in flagged_hard:
    print("  !! HARD:", f)
assert len(flagged_hard) == 0, f"Forbidden alignment-sensitive insns in 0x0820 driver: {flagged_hard}"

for p in (ld_drv, drv_c_o, drv_s_o, drv_elf, drv_bin):
    p.unlink(missing_ok=True)


# =========================================================================
# 3. Table / SPI / 8B-Aligned Delta helpers
# =========================================================================
def get_spi_col(col: int) -> bytearray:
    return bytearray(rd(0x010fdcb0 + r * 0x18 + 4 + col, 1)[0] for r in range(129))


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    b = (bytes(crop) + bytes(meta) + bytes(zalign) +
         bytes(tbl_b) + bytes(stride) + bytes(ntsc_hv) + bytes(pal_hv) +
         bytes(win0) + bytes(win1) + bytes(zaf_out) + bytes(ro) + b"\x00\x00")
    assert len(b) == 0x108 == 264
    return b


def make_delta_stream(src_words: list, dst_words: list) -> bytes:
    """Wave 15.1 strictly 4B-aligned delta stream: u32 count + count * { u32 idx, u32 val }."""
    assert len(src_words) == len(dst_words)
    diffs = [(i, w) for i, (s, w) in enumerate(zip(src_words, dst_words)) if s != w]
    out = bytearray(struct.pack("<I", len(diffs)))
    for idx, val in diffs:
        out += struct.pack("<II", idx, val)
    assert (len(out) & 3) == 0
    return bytes(out)


def diff_span(va0: int, new_bytes: bytes):
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod  = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = bytes(orig[off:off+4]), bytes(mod[off:off+4])
        if ow != nw:
            out.append((a0 + off, ow, nw))
    return out


def append_zero_blob(words, va0: int, blob: bytes):
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off:off+4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def build_0820_so(design: str, label: str, kind: int, is_dual_core: int, alias_idx: int,
                  profiles: list, base_delta_l_bytes: bytes = b"", extra_meta=None):
    assert 1 <= len(profiles) <= 3
    words = []

    # 1. Write shared Thumb-2 0x0820 driver RX cave (0x00c2f5c0..0x00c2fc40) FIRST!
    append_zero_blob(words, DRV_RX_BASE, drv_padded)

    # 2. Write extended 32-entry ZpdOpb table @ 0x00117400 (31 stock entries + [31] = {0x0820, opb_idx})
    zpd_buf = bytearray(rd(0x00dee6b4, 31 * 8)) + struct.pack("<IHH", 0x0820, profiles[0]["zpd_opb_idx"], 0)
    assert len(zpd_buf) == 256
    append_zero_blob(words, W15_ADDR_ZPD_OPB, bytes(zpd_buf))

    # 3. Lay out SPI columns, row bundles, and 4B/8B-aligned CamCore/ZAF delta streams in RW BOOT RAM
    delta_cursor = W15_ADDR_DELTAS
    base_delta_l_va = 0
    if base_delta_l_bytes:
        base_delta_l_va = delta_cursor
        append_zero_blob(words, delta_cursor, base_delta_l_bytes)
        delta_cursor = (delta_cursor + len(base_delta_l_bytes) + 7) & ~7

    prof_descs = []
    for pi, pr in enumerate(profiles):
        spi_va = W15_ADDR_SPI_BASE + pi * 144
        assert len(pr["spi_col"]) == 129
        append_zero_blob(words, spi_va, bytes(pr["spi_col"]))

        rb_va = W15_ADDR_BUNDLES + pi * 264
        append_zero_blob(words, rb_va, pr["row_bundle"])

        def place_delta(key: str) -> int:
            nonlocal delta_cursor
            db = pr.get(key, b"")
            if not db:
                return 0
            va = delta_cursor
            append_zero_blob(words, va, db)
            delta_cursor = (delta_cursor + len(db) + 7) & ~7
            assert delta_cursor <= W15_ADDR_DELTAS_LIM, f"Delta RAM overflow: 0x{delta_cursor:x}"
            return va

        dl = place_delta("cc_delta_l")
        dr = place_delta("cc_delta_r")
        zn = place_delta("zaf_delta_norm")
        za = place_delta("zaf_delta_alt")
        # 48-byte (8B-aligned!) struct w15_profile_desc
        prof_descs.append(struct.pack(
            "<10IHHI",
            spi_va, rb_va,
            pr["cc_base_l"], dl,
            pr.get("cc_base_r", 0), dr,
            pr["zaf_base_norm"], zn,
            pr["zaf_base_alt"], za,
            pr["zpd_opb_idx"], 0, 0,
        ))
    while len(prof_descs) < 3:
        prof_descs.append(b"\x00" * 48)

    tbl_descs = b"".join(struct.pack("<HBB", off, dp_idx, stride) for off, dp_idx, stride in [
        (0x0080,  5, 20), (0x0300,  7, 28), (0x0680,  8, 14),
        (0x0840,  9, 28), (0x0bc0, 10, 12), (0x0d40, 11, 24),
        (0x1040, 12, 24), (0x1340, 13, 38), (0x1800, 14, 38),
        (0x1cc0, 15, 16), (0x1ec0, 17, 20),
    ])
    cfg_blob = struct.pack("<BBBBI", kind, is_dual_core, alias_idx, len(profiles), base_delta_l_va) + b"".join(prof_descs) + tbl_descs
    assert len(cfg_blob) == 196
    append_zero_blob(words, W15_ADDR_CFG, cfg_blob)

    # 3b. Pre-populate static 24-byte DfeCoreCtrl DfeEntry for 0x0820 @ W15_ADDR_DFE_ENTRY30 (0x00117188, 8B-aligned!)
    dfe_blob = struct.pack(
        "<6I",
        W15_ADDR_REC30, W15_ADDR_REC30 + 0x24, W15_ADDR_REC30 + 0xf0, W15_ADDR_REC30 + 0x15c,
        0x00ecb40a, 0x01000000,
    )
    append_zero_blob(words, W15_ADDR_DFE_ENTRY30, dfe_blob)

    # 4. Install ALL 18 in-place branch / table-pointer hooks LAST (putback restores hooks BEFORE zeroing caves!)
    # 4a. ZpdOpb_1 (0x003dd868..0x003dd892) & ZpdOpb_2 (0x00a3bc52..0x00a3bc78)
    z1_orig = bytearray(rd(0x003dd868, 0x2c))
    z1_new  = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, W15_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0a:0x0e] = enc_movt_t1(0, W15_ADDR_ZPD_OPB >> 16)
    assert z1_orig[0x20:0x22] == bytes.fromhex("1f2a") and z1_orig[0x26:0x28] == bytes.fromhex("1e29")
    z1_new[0x20:0x22] = bytes.fromhex("202a")
    z1_new[0x26:0x28] = bytes.fromhex("1f29")
    words.extend(diff_span(0x003dd868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00a3bc52, 0x26))
    z2_new  = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, W15_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0a] = enc_movt_t1(1, W15_ADDR_ZPD_OPB >> 16)
    assert z2_orig[0x1c:0x1e] == bytes.fromhex("1f2b") and z2_orig[0x22:0x24] == bytes.fromhex("1e2a")
    z2_new[0x1c:0x1e] = bytes.fromhex("202b")
    z2_new[0x22:0x24] = bytes.fromhex("1f2a")
    words.extend(diff_span(0x00a3bc52, bytes(z2_new)))

    # 4b. 16 Thumb-2 trampoline hooks (14 original + 2 DfeCoreCtrl @ 0x00873fb0 & 0x00874094!)
    hook_specs = [
        (0x0098df72, bytes.fromhex("42685ab1"),         enc_b_w_t4(0x0098df72, syms["tramp_find_idx"])),
        (0x0098cd86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098cd86, syms["tramp_vt18"])),
        (0x0098cd9e, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098cd9e, syms["tramp_vt1c"]) + enc_t16(0xbf00)),
        (0x0098cdbe, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098cdbe, syms["tramp_vt20"]) + enc_t16(0xbf00)),
        (0x0098cde4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098cde4, syms["tramp_vt24"]) + enc_t16(0xbf00)),
        (0x0039c468, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0039c468, syms["tramp_build_rec"])),
        (0x0098d2b6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098d2b6, syms["tramp_otp_hv"])),
        (0x0098d7d4, bytes.fromhex("00f0cdfb"),         enc_bl_t1(0x0098d7d4,  syms["tramp_gpio_find"])),
        (0x0098c806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098c806, syms["tramp_write_spi"]) + enc_t16(0xbf00) * 2),
        (0x0098ca4c, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098ca4c, syms["tramp_is_col_chg"]) + enc_t16(0xbf00)),
        (0x00273a3c, bytes.fromhex("45f22001"),         enc_b_w_t4(0x00273a3c, syms["tramp_cc_route"])),
        (0x002731f8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731f8, syms["tramp_cc_head"]) + enc_t16(0xbf00)),
        (0x002736b8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736b8, syms["tramp_cc_zaf"]) + enc_t16(0xbf00)),
        (0x00b29ab0, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x00b29ab0, syms["tramp_sel_4k60"])),
        (0x00873fb0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873fb0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
    ]
    word_map = {}
    word_order = []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate base word @ 0x{va:08x}"
        word_map[va] = (ob, nb)
        word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old, f"Stock mismatch @ 0x{va:08x}: {rd(va, len(exp_old)).hex()} != {exp_old.hex()}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                prev_ob, prev_nb = word_map[wva]
                merged = bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(prev_ob, prev_nb, wnb))
                word_map[wva] = (prev_ob, merged)
            else:
                word_map[wva] = (wob, wnb)
                word_order.append(wva)

    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    # 5. Disjoint guards (0x00117000 W15_FF60P_REG is NOT guarded so live runtime switching works!)
    guards = [
        (0x0098df80, rd(0x0098df80, 16)),
        (0x0098cd8c, rd(0x0098cd8c, 16)),
        (0x0039c470, rd(0x0039c470, 16)),
        (0x0098c810, rd(0x0098c810, 16)),
        (0x0098ca58, rd(0x0098ca58, 16)),
        (0x00273a44, rd(0x00273a44, 16)),
        (0x00273200, rd(0x00273200, 16)),
        (0x002736c0, rd(0x002736c0, 16)),
        (0x00b29ab8, rd(0x00b29ab8, 16)),
        (0x00873fb8, rd(0x00873fb8, 16)),
        (0x0087409c, rd(0x0087409c, 16)),
        (0x00de99d4, rd(0x00de99d4, 16)),
        (0x00dee6b4, rd(0x00dee6b4, 16)),
        (0x00116ff0, b"\x00" * 16),
        (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps write 0x{va:08x}!"

    lines = [
        f"/* Generated by build_modes_b_c_base.py (Wave 15.1 Fix): {design} ({label}). */",
        f'#define WORDS_DESIGN "{design}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in final_words:
        lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    lines.append("};")
    lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    lines.append("static const struct ram_guard ram_guards[] = {")
    for ga, gb in guards:
        lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    (STAGING / f"expected_words_{design}.h").write_text("\n".join(lines) + "\n", encoding="utf8")

    des = {
        "design": design, "build": "a7c2_201", "title": label, "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only (0 NVRAM, 0 appFw.so, 0 live ImagerDrvParam mutation)",
        "generated_by": "w151_ff60p_fix/build_modes_b_c_base.py",
        "w15_ff60p_register": f"0x{W15_ADDR_REG:08x}",
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x00117000..0x{delta_cursor:08x}",
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "bytes": gb.hex()} for ga, gb in guards],
    }
    if extra_meta:
        des.update(extra_meta)
    (STAGING / f"{design}.json").write_text(json.dumps(des, indent=1) + "\n", encoding="utf8")

    hdr_path = (STAGING / f"expected_words_{design}.h").as_posix()
    out = {}
    for lv in (16, 17):
        so = STAGING / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path}"',
                     str(HELPER / "readcheck.c"), str(SENCORE), "-o", str(so)])
        data = so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{so.name} exceeded 65520 B: {len(data)} B!"
        print(f"  BUILT {so.name}: {len(data):5d} B ({len(final_words)} words, {len(guards)} guards) SHA256={sha}")
        out[lv] = (sha, len(data))
    return out


# =========================================================================
# 4. Build Mode B (Gate 3): pal50_ff241_lab_c2_v1
# =========================================================================
print("\n=== Building Mode B (pal50_ff241_lab_c2_v1 — Wave 15.1 Fix) ===")
spi_b = get_spi_col(6)
spi_b[7]  = 0x14
spi_b[8]  = 0x1d
spi_b[10] = 0x27

crop_b = get_row(0x00de9a4c, 20, 9)
struct.pack_into("<H", crop_b, 6, 942)
struct.pack_into("<H", crop_b, 18, 20)

meta_b   = get_row(0x00dea8d4, 28, 9)
zalign_b = get_row(0x00ee0abe, 14, 9)
struct.pack_into("<H", zalign_b, 8, 942)
struct.pack_into("<H", zalign_b, 12, 979)

tbl_b_b  = get_row(0x00de9ca4, 28, 9)
stride_b = get_row(0x00de9fec, 12, 9)
ntsc_b   = get_row(0x00dea154, 24, 9)
pal_b = struct.pack("<IIBBBBIIBBBB", 488, 2950, 1, 59, 8, 0, 488, 2950, 1, 59, 8, 0)

win0_b = get_row(0x00ee01d6, 38, 9)
struct.pack_into("<H", win0_b, 26, 2784)  # +26 = h_act (NOT +28 v_margin_bottom!)
win1_b = get_row(0x00ee064a, 38, 9)
struct.pack_into("<H", win1_b, 26, 57)    # +26 = zaf_h (NOT +28 v_margin_bottom!)
zafout_b = get_row(0x00dea6f4, 16, 9)
ro_b = get_row(0x00ee0c62, 20, 9)
struct.pack_into("<H", ro_b, 8, 0x0027)
struct.pack_into("<H", ro_b, 12, 1600)
struct.pack_into("<H", ro_b, 16, 1435)

rb_b = pack_row_bundle(crop_b, meta_b, zalign_b, tbl_b_b, stride_b, ntsc_b, pal_b, win0_b, win1_b, zafout_b, ro_b)

cc_b_l = synth_dual_core_height(cp, 0x00d57c18, new_h=2784, new_zaf_h=57, new_crop_y=942, new_lrc_h=1722, v_top_delta=0)
cc_b_r = synth_dual_core_height(cp, 0x00d587d0, new_h=2784, new_zaf_h=57, new_crop_y=942, new_lrc_h=1722, v_top_delta=0)
zaf_b_n = synth_zaf_3516(cp, 0x00d6bd60, new_h=57, new_ystart=20, alt_mode=False, force_video_flags=True)
zaf_b_a = synth_zaf_3516(cp, 0x00d6bfd0, new_h=57, new_ystart=20, alt_mode=True,  force_video_flags=True)

dl_b_l = make_delta_stream(get_words(cp, 0x00d57c18, 750), cc_b_l)
dl_b_r = make_delta_stream(get_words(cp, 0x00d587d0, 750), cc_b_r)
dl_b_zn = make_delta_stream(get_words(cp, 0x00d6bd60, 156), zaf_b_n)
dl_b_za = make_delta_stream(get_words(cp, 0x00d6bfd0, 156), zaf_b_a)
print(f"  Mode B deltas (8B-aligned): L={len(dl_b_l)}B, R={len(dl_b_r)}B, ZAFn={len(dl_b_zn)}B, ZAFa={len(dl_b_za)}B")

pins = {}
pins["pal50_ff241_lab_c2_v1"] = build_0820_so(
    "pal50_ff241_lab_c2_v1",
    "Wave 15.1 Mode B (OPT-IN LAB R&D): PAL 50p 95%-FF 2.4:1 (7008x2784 -> 3840x1600, 12-bit, 19.45 ms, DfeCoreCtrl + Strongly-Ordered Alignment Fixed)",
    kind=1, is_dual_core=1, alias_idx=9,
    profiles=[{
        "spi_col": spi_b, "row_bundle": rb_b,
        "cc_base_l": 0x00d57c18, "cc_delta_l": dl_b_l,
        "cc_base_r": 0x00d587d0, "cc_delta_r": dl_b_r,
        "zaf_base_norm": 0x00d6bd60, "zaf_delta_norm": dl_b_zn,
        "zaf_base_alt":  0x00d6bfd0, "zaf_delta_alt":  dl_b_za,
        "zpd_opb_idx": 3,
    }],
    extra_meta={"mode": "ModeB_PAL50_FF241_W151", "t_ro_ms": 19.457, "fps_exact": 50.0}
)


# =========================================================================
# 5. Build Mode C (Gate 2): ff60p_lab_c2_v1
# =========================================================================
print("\n=== Building Mode C (ff60p_lab_c2_v1 — Wave 15.1 Fix) ===")
def make_mode_c_spi(win_mode: int, y_start: int, y_size: int, zaf_2r: int) -> bytearray:
    s = get_spi_col(2)
    assert s[28] == 0x01 and s[108] == 0x00 and s[118] == 0x08
    # Wave 15.4 Gate 2 Fix: Keep SPI r28=0x01 (stock col 2 MODE_SEL=0x08 right-H-OB -> exact 3544-px line = 2x1772!).
    # Only apply Video dark-current/ADC bias (r108=0x03) & CDS timing (r118=0x00) plus V-ROI registers!
    s[108] = 0x03  # SPI 0x0652 = 0x03 (Video dark-current/ADC bias)
    s[118] = 0x00  # SPI 0x07d9 = 0x00 (Video CDS/OB timing)
    s[2]   = win_mode
    s[7]   = y_start
    s[8]   = y_size
    s[10]  = zaf_2r
    return s


def make_mode_c_bundle(h_act: int, zaf_h: int, crop_y: int, y_start_48r: int, zaf_2r: int, s3: int, vroi_on: bool) -> bytes:
    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, 0, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, y_start_48r)

    meta = get_row(0x00dea8d4, 28, 5)
    # Wave 15.4: Match Video mode meta flags (h6=2, h8=2 from 0x0821/0x0b20 instead of LV h6=3, h8=3!)
    struct.pack_into("<II", meta, 4, 0x00020192, 0x00010002)
    zalign = get_row(0x00ee0abe, 14, 5)
    struct.pack_into("<H", zalign, 8, 2 * crop_y + 1)
    struct.pack_into("<H", zalign, 12, 19 + 48 * y_start_48r)

    tbl_b = get_row(0x00de9ca4, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)

    # Wave 15.4: Exact w_pipe/2 = 3520/2 = 1760 (0x06e0), matching 0x0b20 (2368/2 = 1184)!
    stride = struct.pack("<III", 0, 2, 1760)
    ntsc_hv = get_row(0x00dea154, 24, 5)
    pal_hv  = get_row(0x00dea424, 24, 5)

    win0 = get_row(0x00ee01d6, 38, 5)
    struct.pack_into("<H", win0, 26, h_act)  # Wave 15.5: +26 = h_act (was +28 v_margin_bottom -> 4304 rows!)
    win1 = get_row(0x00ee064a, 38, 12 if vroi_on else 5)
    struct.pack_into("<H", win1, 26, zaf_h)  # Wave 15.5: +26 = zaf_h (was +28 v_margin_bottom!)
    zafout = get_row(0x00dea6f4, 16, 5)

    ro = get_row(0x00ee0c62, 20, 5)
    struct.pack_into("<H", ro, 8,  zaf_2r)
    struct.pack_into("<H", ro, 10, 8)
    struct.pack_into("<H", ro, 12, 2500)
    struct.pack_into("<H", ro, 16, s3)
    return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zafout, ro)


cc_b20_stock = get_words(cp, 0x00d5aaf8, 750)
# Wave 16 Gate 2B Hardware SRAM + 11-bit Fixes:
#   1. is_11bit=True (+0x24c=4, +0x3ac=0, +0x3b0=(q-1,q)) matching BOTH stock MODE_SEL=0x08 heads (0x5002 & 0x5004)!
#   2. 4-stripe NR/Demosaic (880 px/stripe <= 1184 px SRAM cap, matching 0x0821L/0x0880L!)
#   3. Single-core LRC output <= 2198 px hard ceiling (2160x1214 16:9 / 2160x1440 3:2 OG / 2160x900 2.4:1 — identical to proven Gate 1!)
#   4. alias_idx=12 (same proven Video alias as Gate 1!)
cc_c_16x9 = synth_single_core_video(cp, 3504, 1968, 2160, 1214, 8, 6, 6, 14, 10, 4, 81, crop_y=184, h_ob_left80=False, is_11bit=True, decim_2x=False)
cc_c_3x2  = synth_single_core_video(cp, 3504, 2336, 2160, 1440, 8, 6, 6, 14, 10, 4, 97, crop_y=0,   h_ob_left80=False, is_11bit=True, decim_2x=False)
cc_c_241  = synth_single_core_video(cp, 3504, 1488, 2160,  900, 8, 6, 6, 14, 10, 4, 61, crop_y=424, h_ob_left80=False, is_11bit=True, decim_2x=False)

dl_c_base = make_delta_stream(cc_b20_stock, cc_c_16x9)
dl_c_3x2  = make_delta_stream(cc_c_16x9, cc_c_3x2)
dl_c_241  = make_delta_stream(cc_c_16x9, cc_c_241)

zaf_c_32_n = synth_zaf_3516(cp, 0x00d6cc00, new_h=97, new_ystart=0, alt_mode=False, force_video_flags=True)
zaf_c_32_a = synth_zaf_3516(cp, 0x00d6ce70, new_h=97, new_ystart=0, alt_mode=True,  force_video_flags=True)
zaf_c_24_n = synth_zaf_3516(cp, 0x00d6d0e0, new_h=61, new_ystart=18, alt_mode=False, force_video_flags=True)
zaf_c_24_a = synth_zaf_3516(cp, 0x00d6d350, new_h=61, new_ystart=18, alt_mode=True,  force_video_flags=True)

dl_cz32_n = make_delta_stream(get_words(cp, 0x00d6cc00, 156), zaf_c_32_n)
dl_cz32_a = make_delta_stream(get_words(cp, 0x00d6ce70, 156), zaf_c_32_a)
dl_cz24_n = make_delta_stream(get_words(cp, 0x00d6d0e0, 156), zaf_c_24_n)
dl_cz24_a = make_delta_stream(get_words(cp, 0x00d6d350, 156), zaf_c_24_a)
print(f"  Mode C deltas (8B-aligned): base(16:9)={len(dl_c_base)}B, 3:2={len(dl_c_3x2)}B, 2.4:1={len(dl_c_241)}B, "
      f"ZAF32={len(dl_cz32_n)}+{len(dl_cz32_a)}B, ZAF241={len(dl_cz24_n)}+{len(dl_cz24_a)}B")

pins["ff60p_lab_c2_v1"] = build_0820_so(
    "ff60p_lab_c2_v1",
    "Wave 16 Gate 2B (OPT-IN LAB R&D): Uncropped FF 3.5K->4K 60p/50p MODE_SEL=0x08 (+0x24c=4 11-bit, 4-stripe 880px NR, LRC<=2160, 16:9 / 3:2 OG / 2.4:1)",
    kind=2, is_dual_core=0, alias_idx=12,
    base_delta_l_bytes=dl_c_base,
    profiles=[
        {
            "spi_col": make_mode_c_spi(0x04, 0x08, 0x29, 0x33),
            "row_bundle": make_mode_c_bundle(1968, 81, 184, 8, 0x33, 1011, vroi_on=True),
            "cc_base_l": 0x00d5aaf8, "cc_delta_l": b"",
            "zaf_base_norm": 0x00d6c240, "zaf_delta_norm": b"",
            "zaf_base_alt":  0x00d6c4b0, "zaf_delta_alt":  b"",
            "zpd_opb_idx": 4,
        },
        {
            "spi_col": make_mode_c_spi(0x00, 0x00, 0x00, 0x3b),
            "row_bundle": make_mode_c_bundle(2336, 97, 0, 0, 0x3b, 1195, vroi_on=False),
            "cc_base_l": 0x00d5aaf8, "cc_delta_l": dl_c_3x2,
            "zaf_base_norm": 0x00d6cc00, "zaf_delta_norm": dl_cz32_n,
            "zaf_base_alt":  0x00d6ce70, "zaf_delta_alt":  dl_cz32_a,
            "zpd_opb_idx": 2,
        },
        {
            "spi_col": make_mode_c_spi(0x04, 0x12, 0x1f, 0x29),
            "row_bundle": make_mode_c_bundle(1488, 61, 424, 18, 0x29, 771, vroi_on=True),
            "cc_base_l": 0x00d5aaf8, "cc_delta_l": dl_c_241,
            "zaf_base_norm": 0x00d6d0e0, "zaf_delta_norm": dl_cz24_n,
            "zaf_base_alt":  0x00d6d350, "zaf_delta_alt":  dl_cz24_a,
            "zpd_opb_idx": 6,
        },
    ],
    extra_meta={
        "mode": "ModeC_FF60P_W16_Gate2B",
        "runtime_register": {"0/0x46460001": "16:9 3504x1968->2160x1214 (10.00 ms)", "0x46460002": "3:2 OG 3504x2336->2160x1440 (11.82 ms)",
                             "0x46460003": "2.4:1 3504x1488->2160x900 (7.62 ms)", "0x46460000": "Off (stock S35 0x0821)"},
    }
)


# =========================================================================
# 5b. Build Gate 2A Isolation Probe: ff60p_2a_c2_v1 (MODE_SEL=0x08 + stock 0x5002 2:1 H-decim, 1754x1968 -> 1744x982)
# =========================================================================
print("\n=== Building Gate 2A Isolation Probe (ff60p_2a_c2_v1 — Wave 16 11-bit 2:1 H-decim) ===")
rb_2a_crop   = bytearray(20)
struct.pack_into("<IHHHH", rb_2a_crop, 0, 4, 0, 184, 0, 0)
struct.pack_into("<HH", rb_2a_crop, 16, 0xFFFF, 8)
rb_2a_meta   = get_row(0x00dea8d4, 28, 5)
struct.pack_into("<II", rb_2a_meta, 4, 0x00020192, 0x00010002)
rb_2a_zalign = get_row(0x00ee0abe, 14, 5)
struct.pack_into("<H", rb_2a_zalign, 8, 2 * 184 + 1)
struct.pack_into("<H", rb_2a_zalign, 12, 19 + 48 * 8)
rb_2a_tblb   = get_row(0x00de9ca4, 28, 5)
struct.pack_into("<I", rb_2a_tblb, 0, 0)
rb_2a_stride = struct.pack("<III", 0, 2, 880)  # Exact w_pipe/2 = 1760/2 = 880!
rb_2a_ntsc   = get_row(0x00dea154, 24, 5)
rb_2a_pal    = get_row(0x00dea424, 24, 5)
rb_2a_win0   = get_row(0x00ee01d6, 38, 5)
struct.pack_into("<H", rb_2a_win0, 26, 1968)
rb_2a_win1   = get_row(0x00ee064a, 38, 12)
struct.pack_into("<H", rb_2a_win1, 26, 81)
rb_2a_zafout = get_row(0x00dea6f4, 16, 5)
rb_2a_ro     = get_row(0x00ee0c62, 20, 5)
struct.pack_into("<H", rb_2a_ro, 8,  0x33)
struct.pack_into("<H", rb_2a_ro, 10, 8)
struct.pack_into("<H", rb_2a_ro, 12, 2500)
struct.pack_into("<H", rb_2a_ro, 16, 1011)
rb_2a = pack_row_bundle(rb_2a_crop, rb_2a_meta, rb_2a_zalign, rb_2a_tblb, rb_2a_stride,
                        rb_2a_ntsc, rb_2a_pal, rb_2a_win0, rb_2a_win1, rb_2a_zafout, rb_2a_ro)

cc_2a = synth_single_core_video(cp, 1754, 1968, 1744, 982, 8, 6, 2, 14, 10, 4, 81, crop_y=184, h_ob_left80=False, is_11bit=True, decim_2x=True)
dl_2a = make_delta_stream(cc_b20_stock, cc_2a)
print(f"  Gate 2A delta (8B-aligned): {len(dl_2a)} B (1754x1968 2:1 decim -> LRC 1744x982, 2-stripe 880px, +0x24c=4)")
pins["ff60p_2a_c2_v1"] = build_0820_so(
    "ff60p_2a_c2_v1",
    "Wave 16 Gate 2A (OPT-IN LAB R&D): MODE_SEL=0x08 11-bit Isolation Probe (stock 0x5002 2:1 H-decim, 1754x1968->1744x982, 2-stripe 880px, +0x24c=4)",
    kind=3, is_dual_core=0, alias_idx=12,
    base_delta_l_bytes=dl_2a,
    profiles=[{
        "spi_col": make_mode_c_spi(0x04, 0x08, 0x29, 0x33),
        "row_bundle": rb_2a,
        "cc_base_l": 0x00d5aaf8, "cc_delta_l": b"",
        "zaf_base_norm": 0x00d6c240, "zaf_delta_norm": b"",
        "zaf_base_alt":  0x00d6c4b0, "zaf_delta_alt":  b"",
        "zpd_opb_idx": 4,
    }],
    extra_meta={"mode": "Gate2A_MODE08_11bit_Decim2x", "t_ro_ms": 10.00}
)


# =========================================================================
# 5c. Build Gate 2C True Dual-Core 3504x1968: ff60p_dual_c2_v1
#     Splits 3504x1968 (MODE_SEL=0x08, +0x24c=4 11-bit) across Dual-Core L/R
#     (in=2136/2216, NR 4-stripe 504/520 px, 736 px overlap) -> stock 4336x2438
#     LRC stitch (2198 L + 2182 R) -> TRUE native 4K 3840x2160 60p detail!
# =========================================================================
print("\n=== Building Gate 2C Dual-Core 3504x1968 (ff60p_dual_c2_v1 — Wave 16.1 True Dual-Core) ===")
rb_2c_crop   = bytearray(20)
struct.pack_into("<IHHHH", rb_2c_crop, 0, 4, 0, 184, 0, 0)
struct.pack_into("<HH", rb_2c_crop, 16, 0xFFFF, 8)
rb_2c_meta   = get_row(0x00dea8d4, 28, 23)     # Stock 0x0821 Dual-Core 4K 60p Video meta!
rb_2c_zalign = get_row(0x00ee0abe, 14, 5)
struct.pack_into("<H", rb_2c_zalign, 8, 2 * 184 + 1)
struct.pack_into("<H", rb_2c_zalign, 12, 19 + 48 * 8)
rb_2c_tblb   = get_row(0x00de9ca4, 28, 23)     # Stock 0x0821 Dual-Core tbl_b!
rb_2c_stride = get_row(0x00de9fec, 12, 23)     # Stock 0x0821 Dual-Core stride (0, 2, 2560)!
rb_2c_ntsc   = get_row(0x00dea154, 24, 5)
rb_2c_pal    = get_row(0x00dea424, 24, 5)
rb_2c_win0   = get_row(0x00ee01d6, 38, 5)
struct.pack_into("<H", rb_2c_win0, 26, 1968)
rb_2c_win1   = get_row(0x00ee064a, 38, 12)
struct.pack_into("<H", rb_2c_win1, 26, 81)
rb_2c_zafout = get_row(0x00dea6f4, 16, 5)
rb_2c_ro     = get_row(0x00ee0c62, 20, 5)
struct.pack_into("<H", rb_2c_ro, 8,  0x33)
struct.pack_into("<H", rb_2c_ro, 10, 8)
struct.pack_into("<H", rb_2c_ro, 12, 2500)
struct.pack_into("<H", rb_2c_ro, 16, 1011)
rb_2c = pack_row_bundle(rb_2c_crop, rb_2c_meta, rb_2c_zalign, rb_2c_tblb, rb_2c_stride,
                        rb_2c_ntsc, rb_2c_pal, rb_2c_win0, rb_2c_win1, rb_2c_zafout, rb_2c_ro)

cc_2c_l = synth_dual_core_3504(cp, is_right=False, h_act=1968, zaf_h=81, crop_y=184, is_11bit=True)
cc_2c_r = synth_dual_core_3504(cp, is_right=True,  h_act=1968, zaf_h=81, crop_y=184, is_11bit=True)
dl_2c_l = make_delta_stream(get_words(cp, 0x00d57c18, 750), cc_2c_l)
dl_2c_r = make_delta_stream(get_words(cp, 0x00d587d0, 750), cc_2c_r)
print(f"  Gate 2C Dual-Core deltas (8B-aligned): L={len(dl_2c_l)}B, R={len(dl_2c_r)}B (LRC=4336x2438, NR=504/520px, +0x24c=4)")

pins["ff60p_dual_c2_v1"] = build_0820_so(
    "ff60p_dual_c2_v1",
    "Wave 16.1 Gate 2C (OPT-IN LAB R&D): True Dual-Core Uncropped FF 3504x1968->4336x2438->4K 60p (MODE_SEL=0x08 +0x24c=4, L/R 2198+2182 LRC, alias=23)",
    kind=4, is_dual_core=1, alias_idx=23,
    profiles=[{
        "spi_col": make_mode_c_spi(0x04, 0x08, 0x29, 0x33),
        "row_bundle": rb_2c,
        "cc_base_l": 0x00d57c18, "cc_delta_l": dl_2c_l,
        "cc_base_r": 0x00d587d0, "cc_delta_r": dl_2c_r,
        "zaf_base_norm": 0x00d6c240, "zaf_delta_norm": b"",
        "zaf_base_alt":  0x00d6c4b0, "zaf_delta_alt":  b"",
        "zpd_opb_idx": 4,
    }],
    extra_meta={"mode": "Gate2C_DualCore_3504x1968_4K60p", "t_ro_ms": 10.00, "is_dual_core": True}
)


# =========================================================================
# 6. Build Control Baseline (Gate 1): ff60p_base_c2_v1
# =========================================================================
print("\n=== Building Control Baseline (ff60p_base_c2_v1 — Wave 15.1 Fix) ===")
rb_base = pack_row_bundle(
    get_row(0x00de9a4c, 20, 12), get_row(0x00dea8d4, 28, 12), get_row(0x00ee0abe, 14, 12),
    get_row(0x00de9ca4, 28, 12), get_row(0x00de9fec, 12, 12), get_row(0x00dea154, 24, 12),
    get_row(0x00dea424, 24, 12), get_row(0x00ee01d6, 38, 12), get_row(0x00ee064a, 38, 12),
    get_row(0x00dea6f4, 16, 12), get_row(0x00ee0c62, 20, 12),
)
pins["ff60p_base_c2_v1"] = build_0820_so(
    "ff60p_base_c2_v1",
    "Wave 15.1 Control Baseline: 0x0820 -> 100% Stock 12-bit 0x0b20 (2334x1314, 9.48 ms, DfeCoreCtrl + Strongly-Ordered Alignment Fixed)",
    kind=3, is_dual_core=0, alias_idx=12,
    profiles=[{
        "spi_col": get_spi_col(8),
        "row_bundle": rb_base,
        "cc_base_l": 0x00d5aaf8, "cc_delta_l": b"",
        "zaf_base_norm": 0x00d6c240, "zaf_delta_norm": b"",
        "zaf_base_alt":  0x00d6c4b0, "zaf_delta_alt":  b"",
        "zpd_opb_idx": 4,
    }],
    extra_meta={"mode": "ControlBaseline_0x0b20_W151", "t_ro_ms": 9.48, "zero_camcore_edits": True}
)

print(f"\n=== WAVE 16.1 0x0820 DRIVER BUILD COMPLETE ({len(pins)} designs / {len(pins)*2} .so files) ===")
for k, v in pins.items():
    for lv, (sha, sz) in v.items():
        print(f"  ({lv:2d}, {k:24s}): {sz:5d} B  {sha}")
