#!/usr/bin/env python3
"""
build_bt_mic_v1.py — Clean-Room Builder for Wave 27 Camera-Side Bluetooth Wireless Mic
                     (`bt_mic_c2_v1`, Levels 36/37/38) for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Canonical Ver. 2.01 Resource Allocation (0 Collisions Across All Peer Headers):
  - Donor Leaf : 0x05AF5978 (didx=0x0011, grp=17, sid=0x0508, en9=0, fn88=0x01C2CED8)
  - Parent     : 0x05ACD2C8 (vis9 == 0 -> 100% dead parent container)
  - Native Rows: 5 exclusive rows 49..53 @ 0x05AC3310
  - RX Cave    : 0 B AP RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
  - Audio Link : Shared `BTAB` v1 volatile mailbox @ av-cam.bin + 0x46BF00 (phys 0x40146BF00)
  - HUD Peer   : Lock-free `BTMC` v1 telemetry @ H.data + 0x0200
  - Toast Bus  : `UXMB` v1 (UX_SRC_BTMIC = 23u, Cinema Lab Slot #24)
"""
from __future__ import annotations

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

sys.dont_write_bytecode = True

OUT_DIR      = _paths.work_dir("build_bt_mic_v1")
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_DESIGNS  = OUT_DIR / "designs"

MOD_ROOT     = _paths.MOD_ROOT
PY           = _paths.PY
DEV          = _paths.DEV_DIR
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
LIBSENCORE_P = _paths.LIBSENCORE
LIBBSA_P     = DEV / "nflasha15_unpacked" / "lib" / "libbsa.so"
BENCH_DIR    = MOD_ROOT / "qemu-bench"

HELPER       = _paths.HELPER_DIR
HELPER_PP    = _paths.HELPER_PP_DIR

DESIGN       = "bt_mic_c2_v1"
MAGIC        = 0x434D5442  # 'BTMC'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

LEAF_VA      = 0x05AF5978
LEAF_DIDX    = 0x0011
LEAF_GRP     = 17
LEAF_SID     = 0x0508
PARENT_VA    = 0x05ACD2C8
ROWS_BASE    = 0x05AC3310
ALIASES      = [49, 50, 51, 52, 53]
ROW_VAS      = {49 + i: ROWS_BASE + i * ROW_BYTES for i in range(5)}
LEAF_TITLE   = "BT Wireless Mic"
ROW_LABELS   = [
    "Off (Stock Mic)",
    "BT Mic On (Auto-Heal)",
    "BT Mic +6dB Boost",
    "BT Mic +12dB Boost",
    "Force Unpair & Heal",
]

APPFW_DLSYM       = 0x0165E810
LIBOBJ_INST       = 0x00174F78
LIBOBJ_MKTEXT     = 0x0012459C
LIBOBJ_IMPL       = 0x002EC9B8
SENCORE_DMM_ALLOC = 0x0000EDA0
SENCORE_DMM_FREE  = 0x0000EFA4

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    "backup_" + "write", "nvram_save", "bk_write", "bk_sync", "license_" + "type_",
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in ("633a5c75736572735c", "68726e74", "6368726f6e6f73", "6b6f7a65")
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_FP_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fsqrt", "fcmp", "fccmp", "fcvt", "scvtf", "ucvtf", "fneg", "fabs",
    "fmin", "fmax", "frint", "fcsel", "fmov",
)
FORBIDDEN_FP_REG_RE = re.compile(r"\b[vqdshb]\d{1,2}\b")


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
            elif p[0] == 0x6474E552: self.relro = p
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

    def dynsym_va(self, name: str) -> int:
        e_shoff, = struct.unpack_from("<Q", self.buf, 0x28)
        e_shent, e_shnum = struct.unpack_from("<HH", self.buf, 0x3A)
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if sh_type == 11:
                str_off, = struct.unpack_from("<Q", self.buf, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    if st_shndx == 0: continue
                    end = self.buf.index(b"\x00", str_off + st_name)
                    if self.buf[str_off + st_name : end].decode("ascii", "ignore") == name:
                        return st_val
        raise KeyError(name)


appfw      = Elf64(APPFW_P)
libobj     = Elf64(LIBOBJ_P)
libsencore = Elf64(LIBSENCORE_P)
libbsa     = Elf64(LIBBSA_P) if LIBBSA_P.is_file() else None
assert hashlib.sha256(appfw.buf).hexdigest()      == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest()     == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
assert hashlib.sha256(libsencore.buf).hexdigest() == "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"
if libbsa is not None:
    assert hashlib.sha256(libbsa.buf).hexdigest() == "4b59efa6874e09c783bd4bca5a325253287ffd3a020a1e18bc14632e6ae30187"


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


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE token {tok!r} in {label}!"


def verify_libbsa_exports():
    if libbsa is None:
        return
    want = (
        "BSA_MgtOpenInit", "BSA_MgtOpen", "BSA_MgtCloseInit", "BSA_MgtClose",
        "BSA_DgEnableInit", "BSA_DgEnable", "BSA_DgDisableInit", "BSA_DgDisable",
        "BSA_DgListenInit", "BSA_DgListen", "BSA_DgCloseInit", "BSA_DgClose",
        "BSA_DgShutdownInit", "BSA_DgShutdown", "BSA_SecRemoveDeviceInit", "BSA_SecRemoveDevice",
        "UIPC_Open", "UIPC_Read", "UIPC_SendBuf", "UIPC_Close", "UIPC_Ioctl",
        "GKI_getbuf", "GKI_freebuf",
    )
    for sym in want:
        va = libbsa.dynsym_va(sym)
        assert va > 0, f"Missing {sym} in Ver. 2.01 libbsa.so"
    print(f"  Verified all {len(want)}/23 Ver. 2.01 libbsa.so runtime exports!")


def build_pool_header(pool_h: Path):
    g_inst      = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext    = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    assert libsencore.dynsym_va("_Z9dmm_allocjPj") == SENCORE_DMM_ALLOC
    assert libsencore.dynsym_va("_Z8dmm_freej")    == SENCORE_DMM_FREE
    g_dmm_alloc = struct.unpack("<8I", libsencore.at(SENCORE_DMM_ALLOC, 32))
    g_dmm_free  = struct.unpack("<8I", libsencore.at(SENCORE_DMM_FREE, 32))

    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master

    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C1960, 0x05ACD3C0]
    assert appfw.u16(PARENT_VA + 0x4C) == 0

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x051C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x051C7168 + 16 * k + 8] == ROW_VAS[a]

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2

    lines = [
        f"/* Auto-generated by build_bt_mic_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define BTM_NLABELS             {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define SENCORE_DMM_ALLOC       0x{SENCORE_DMM_ALLOC:x}UL",
        f"#define SENCORE_DMM_FREE        0x{SENCORE_DMM_FREE:x}UL",
        f"static const u32 BTM_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_DMM_ALLOC[8]     = {{ {fmt_u32(g_dmm_alloc)} }};",
        f"static const u32 G_DMM_FREE[8]      = {{ {fmt_u32(g_dmm_free)} }};",
        f"static const struct btm_label_slot BTM_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 5 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x00"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x90) == 0
    assert appfw.relative[LEAF_VA + 0x88] == 0x01C2CED8
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4),  b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x00"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        ic0 = appfw.at(rva + 0x0C, 4)
        if ic0 != b"\xff" * 4:
            row_sites.append((rva + 0x0C, 1, ic0, b"\xff" * 4, rva + 0x0C - RW_DELTA))
        ic48 = appfw.at(rva + 0x48, 8)
        if ic48 != b"\xff" * 8:
            row_sites.append((rva + 0x48, 1, ic48, b"\xff" * 8, rva + 0x48 - RW_DELTA))
        row_sites.append((rva + 0x1C, 1, b"\x01\x00", b"\x01\x01", rva + 0x1C - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    leaf_sites = [
        (LEAF_VA + 0x28, 1, b"\x01\x00", b"\x01\x01",         LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00", struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites
    pb_s0 = [(0x00000000, 0, appfw.buf[:16], b"")]

    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   True),
        (LEAF_VA + 0x78, "get",    True),
        (LEAF_VA + 0x80, "set",    True),
        (LEAF_VA + 0x88, "commit", True),
        (LEAF_VA + 0xA8, "avail",  True),
    ]
    for a in ALIASES:
        rva = ROW_VAS[a]
        ptr_specs.append((rva + 0x58, "cond",  True))
        ptr_specs.append((rva + 0x98, "avail", True))

    ptrs = []
    for va, role, is_rel in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        assert is_rel and va in appfw.relative
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b

    return pb_s0, pb_ds, ptrs


def compile_and_test(td: Path, pool_h: Path):
    for fn in (
        "bt_audio_bridge_abi.h",
        "bt_mic_core.h",
        "bt_mic_core.c",
        "bt_bsa_abi.h",
        "ux_toast_bus.h",
        "bt_mic_block.c",
        "bt_mic_loader.c",
        "test_bt_mic_c2_v1.c",
    ):
        txt = _paths.find_file(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "bt_mic_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    host_summary = "skipped"
    qemu_summary = "skipped"
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_bt_mic_c2_v1")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_bt_mic_c2_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST]", host_out.strip().replace("\n", "\n  [HOST] "))
        assert "0 failed" in host_out
        host_summary = host_out.strip().splitlines()[-1]

        if not _paths.skip_qemu():
            sys.path.insert(0, str(BENCH_DIR))
            import layer1_qemu_harness as L1  # type: ignore
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            a64_bin = td / "test_bt_mic_c2_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                 "-static", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-I", str(td), str(td / "test_bt_mic_c2_v1.c"), "-o", str(a64_bin)])
            qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
            print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
            assert "0 failed" in qemu_out
            qemu_summary = qemu_out.strip().splitlines()[-1]

    (td / "link.ld").write_text(
        "ENTRY(bt_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-target", "aarch64-linux-gnu", "-mcpu=generic-fp_armv8-neon", "-mno-outline-atomics",
        "-Os", "-mcmodel=tiny", "-mgeneral-regs-only",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "btm.o"
    elf = td / "btm.elf"
    raw = td / "btm.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "bt_mic_block.c"), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,bt_avail", "-Wl,-u,bt_cond", "-Wl,-u,bt_get",
         "-Wl,-u,bt_set", "-Wl,-u,bt_commit", "-Wl,-u,bt_mic_worker_main",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("bt_avail", "bt_cond", "bt_get", "bt_set", "bt_commit",
            "bt_mic_worker_main", "__rodata_start")
    syms, sym_sizes = {}, {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
            assert sh_sz == 0
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["bt_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["bt_avail"],
                     syms["bt_get"],
                     syms["bt_set"],
                     syms["bt_commit"],
                     syms["bt_cond"],
                     len(ALIASES),
                     syms["bt_mic_worker_main"],
                     0)
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["bt_get"], sym_sizes["bt_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES)
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_PREFIXES)
        assert not FORBIDDEN_FP_REG_RE.search(ins.op_str)
    assert n_ins == len(text_slice) // 4

    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32

    print(f"  Capstone PIC audit PASSED: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, 0 FP, lock-free bt_get, 0 NVRAM)")
    return code_bytes, syms, host_summary, qemu_summary


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1
    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynstr = b""
    dynsym_sec = dynamic_sec = text_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".dynstr": dynstr = raw[sh_off : sh_off + sh_sz]
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz)
        elif nm == ".dynamic": dynamic_sec = (sh_off, sh_sz)
        elif nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
    assert dynamic_sec and text_sec
    soname = ""
    for off in range(dynamic_sec[0], dynamic_sec[0] + dynamic_sec[1], 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 14:
            soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
        assert tag != 1
    assert soname == "libJit.so"
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_name and st_shndx == 0:
                snm = dynstr[st_name : dynstr.index(b"\x00", st_name)].decode("ascii")
                raise AssertionError(f"Undefined dynsym {snm} in {so_path.name}")

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    t_addr, t_off, t_sz = text_sec
    insns = list(md.disasm(raw[t_off : t_off + t_sz], t_addr))
    for idx, ins in enumerate(insns):
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES)
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_PREFIXES)
        assert not FORBIDDEN_FP_REG_RE.search(ins.op_str)
        if level == 36 and ins.mnemonic == "svc":
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window
    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32
    assert (b"LICENSE_" + b"TYPE_") not in raw and (b"Backup_" + b"write") not in raw


def audit_collisions(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scan_roots = [HELPER, HELPER_PP, _paths.WORK_ROOT]
    scanned = 0
    seen_files = set()
    collisions = []
    for root in scan_roots:
        if not root.is_dir():
            continue
        for hp in sorted(root.rglob("expected_*.h")):
            rp = hp.resolve()
            if rp in seen_files or hp.name == f"expected_pb_{DESIGN}.h":
                continue
            seen_files.add(rp)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am: continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    rng = set(range(va, va + ln))
                    if rng & ours_write:
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_write))))
                    elif kd != 0 and (rng & ours_guard):
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_guard))))
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    rng = set(range(va, va + 8))
                    if rng & (ours_write | ours_guard):
                        collisions.append((hp.name, f"pb_ptr 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers!")
    return scanned


def run_selftests(pins):
    if _paths.skip_builder_selftest():
        return
    c2_dir = _paths.CT6_DIR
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
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def run_layer1_qemu_combined():
    if _paths.skip_qemu():
        return {}
    sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    apply_steps = [{"level": 37, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"}]
    putback_steps = [{"level": 38, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level38_{DESIGN}.so"}]
    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=[{"level": 36, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"}],
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    assert rep.get("all_ok") is True and rep.get("putback_clean", {}).get("appfw_text_restored") is True
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 donor leaf 0x05AF5978 (didx=0x0011, grp=17, sid=0x0508) & libbsa.so ===")
    verify_libbsa_exports()
    with tempfile.TemporaryDirectory(dir=OUT_DIR, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "bt_mic_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms, host_summary, qemu_summary = compile_and_test(td, pool_h)

    print("=== Step 2: Emit expected_pb_bt_mic_c2_v1.h & build L36/37/38 .so ===")
    role_off = {
        "avail":  syms["bt_avail"],
        "cond":   syms["bt_cond"],
        "get":    syms["bt_get"],
        "set":    syms["bt_set"],
        "commit": syms["bt_commit"],
    }
    blk_sha = hashlib.sha256(code_bytes).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    out = [
        f"/* Auto-generated by build_bt_mic_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(ptrs)}",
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
    out.append(f"static const volatile struct pb_ptr pb_ptr[{len(ptrs)}] = {{")
    for va, foff, ot, role in ptrs:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{ot:x}, 0x{role_off[role]:x} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(code_bytes)}UL")
    out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(code_bytes), 16):
        out.append("    " + hx(code_bytes[i : i + 16]) + ",")
    out.append("};")
    pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

    loader_p = _paths.find_file("bt_mic_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=generic-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-std=gnu11", "-Oz",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                     str(loader_p), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT {out_so.name}: {len(raw):,} B (headroom {SO_SIZE_CAP-len(raw):,} B), DT_SONAME=libJit.so, SHA256={sha}")
        pins[lv] = (sha, len(raw))

    scanned = audit_collisions(pb_s0, pb_ds, ptrs)
    run_selftests(pins)
    run_layer1_qemu_combined()

    design_meta = {
        "design": DESIGN,
        "wave": "27",
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "BTMC",
        "cinema_lab_slot": 24,
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "parent_container_va": f"0x{PARENT_VA:08x}",
        "parent_container_vis9": 0,
        "rows_base_va": f"0x{ROWS_BASE:08x}",
        "aliases": ALIASES,
        "leaf_title": LEAF_TITLE,
        "labels": ROW_LABELS,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "ux_toast_src_id": 23,
        "hud_telemetry_magic": "BTMC",
        "hud_telemetry_offset": "0x0200",
        "avcam_bridge_design": "avcam_bt_audio_c2_v1",
        "avcam_mailbox_off": "0x46bf00",
        "avcam_mailbox_phys": "0x40146bf00",
        "pb_block_bytes": len(code_bytes),
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_unit_tests": qemu_summary,
        "collision_headers_scanned": scanned,
        "levels": {
            str(lv): {"so": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    design_json = OUT_DESIGNS / f"{DESIGN}.json"
    design_json.write_text(json.dumps(design_meta, indent=2) + "\n", encoding="utf-8")
    audit_clean_and_zero_nvram(design_json.read_text(encoding="utf-8"), design_json.name)
    print(f"\n=== ALL WAVE 27 `bt_mic_c2_v1` CHECKS PASSED! Output in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
