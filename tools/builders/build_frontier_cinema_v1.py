"""Build, live-verify, host-test, cross-compile, and exhaustively audit frontier_cinema_c2_v1
for Sony ILCE-7CM2 (a7C II Ver. 2.01) — Wave 6 Frontier Cinema & Workflow Pack.

STRICT EXCLUSION POLICY:
  - ZERO paid commercial licenses / DRM (LICENSE_TYPE_* strictly off-limits & excluded).
  - ZERO dead stubs, ZERO duplicate menu entries, ZERO unsafe assertions (Power Save r7 No Limit excluded!).
  - ZERO edits to existing Wave 1-5 modules or apply_a7cii_suite.py.
  - Exclusive RX cave: appFw.so 0x1657b30..0x1657dd0 (672 B FREE, strictly after cinema_pro_pack 0x1657b20
    and strictly before .rela.plt 0x1657de0). 12 B used, 0 B .data/.bss/.rodata, 0 ADRP, 0 .rela overlaps.

100%-PROVEN LIVE WAVE 6 BREAKTHROUGHS (verified against unpacked Ver. 2.01 appFw.so & cpapp-b.bin):
  1. Focus Magnifier During Bright Monitoring:
     - PRM_FEATURE_MANAGER_exclusive_focus_mag_during_bright_monitoring (getter 0x179859c, tbl 0x370fbe0,
       PP[16] @ 0x370fc20: 1 -> 0). Live consumer 0x1af9c1c launches Focus Magnifier directly (0x1af8fdc).
  2. Recall Custom Hold During S1/S2 Shutter (FX2 / a9 III Flagship Workflow):
     - PRM_FEATURE_MANAGER_custom_mr_during_s1s2 (getter 0x17982e4, tbl 0x370e998, PP[16] @ 0x370e9d8: 1 -> 0).
       22 live appFw.so callers + live 0x90040193 IPC (0x3410a98 -> 0x34d1508 -> 0x353a260, cpapp 0x4249bc).
  3. Audio Level Display (On/Off) Menu Toggle:
     - Unique leaf MID 0x159 (0x5a857d0, icon 0x02002f72) already wired under stock MENU > Shooting >
       Audio Recording (0x51e6718 below stock 0x158 Shoe Audio Set.). Read live by all 7 shooting OSD
       ViewModels (0x1e59c8c..0x1f93ff4) + 0x310f1b4 / 0x320dcb0 via st_acc 0x28684f4.
     - 12 B zero-clobber (wzr-only) inhibit clearer at 0x1657b30 hooked at 0x2868518 (ret of 0x2868508,
       BSS span 0x18 B) clears leaf +0x14, row1 Off +0x15, row0 On +0x16.
  4. Power Save Start Time: 20 Sec (MID 0x42d r5 @ 0x59f7732: 0 -> 1):
     - Live timer proof: en=5 -> 0x35a1e60 jtbl[5] -> 0x35a1fb0 (mov w2, #0x14 = 20s -> 0x35a1ea0).
     - Strictly excludes r7 'No Limit' (en=7 -> 0x35a1f14 bl 0x35aa4b4 fatal abort!).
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
import os
import sys
from pathlib import Path
import capstone

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
APPFW = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2_TEST = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_C2_KIT = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_PP_KIT = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
HELPER_PP_TEST = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
DSQ_JSON = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs" / "dsqmenu_c2_v1.json"

DESIGN = "frontier_cinema_c2_v1"
CAVE_BASE = 0x1657B30
CAVE_LIMIT = 0x1657DD0  # 672 B exclusive RX cave, strictly < .rela.plt (0x1657de0)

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


RET = struct.pack("<I", 0xD65F03C0)

# 1. Parse ELF .rela.dyn & .rela.plt for strict zero-overlap verification
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3A)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]

relas_sorted = []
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
            r_off, _, _ = struct.unpack_from("<QQq", appfw, off)
            relas_sorted.append(r_off)
relas_sorted.sort()
assert rela_plt_va is not None and CAVE_LIMIT < rela_plt_va, \
    f"Cave limit 0x{CAVE_LIMIT:x} must stay strictly before .rela.plt 0x{rela_plt_va or 0:x}!"


def has_rela_overlap(va: int, ln: int) -> bool:
    idx = bisect.bisect_right(relas_sorted, va - 8)
    return idx < len(relas_sorted) and relas_sorted[idx] < va + ln


# 2. Verify live Ver. 2.01 disassembly invariants before generating a single byte!
# 2A. FeatureManager: exclusive_focus_mag_during_bright_monitoring (0x179859c -> 0x370fbe0[16] = 0x370fc20)
assert fw_lm(0x370FC20, 4) == struct.pack("<I", 1), "Stock 0x370fc20 != 1"
# 2B. FeatureManager: custom_mr_during_s1s2 (0x17982e4 -> 0x370e998[16] = 0x370e9d8)
assert fw_lm(0x370E9D8, 4) == struct.pack("<I", 1), "Stock 0x370e9d8 != 1"
# 2C. Power Save 20 Sec live handler at 0x35a1fb0: mov w2, #0x14; b #0x35a1ea0
ps20_insns = list(md.disasm(fw_lm(0x35A1FB0, 8), 0x35A1FB0))
assert len(ps20_insns) == 2 and ps20_insns[0].mnemonic == "mov" and "#0x14" in ps20_insns[0].op_str, \
    f"Unexpected 0x35a1fb0: {[(i.mnemonic, i.op_str) for i in ps20_insns]}"
assert ps20_insns[1].mnemonic == "b" and "0x35a1ea0" in ps20_insns[1].op_str
# 2D. Audio Level Display (MID 0x159) inhibit accessor 0x2868508..0x2868518
assert fw_lm(0x2868518, 4) == RET, "0x2868518 must be stock ARM64 ret"
assert CAVE_BASE >= 0x1657B30 and CAVE_BASE + 12 <= CAVE_LIMIT < rela_plt_va, "Cave bounds check failed"

# Generate 12-byte zero-clobber stub for 0x2868508 (clears +0x14 leaf, +0x15 Off, +0x16 On inside 0x18 B BSS span)
stub_159 = enc_strh_z(0x14) + enc_strb_z(0x16) + RET
assert len(stub_159) == 12
ins_stub = list(md.disasm(stub_159, CAVE_BASE))
assert [i.mnemonic for i in ins_stub] == ["strh", "strb", "ret"]
assert all(i.mnemonic != "adrp" for i in ins_stub)
print("Generated 0x159 stub @ 0x%x (%d B):" % (CAVE_BASE, len(stub_159)),
      "; ".join(f"{i.mnemonic} {i.op_str}" for i in ins_stub))

hook_159 = enc_b(0x2868518, CAVE_BASE)

# 3. Assemble guards & writes (MP_LM_ORDERED: cave write strictly precedes branch hook!)
lm_guards = [
    (0x0, fw_lm(0x0, 16)),           # appFw.so ELF header
    (0x179859C, fw_lm(0x179859C, 16)),  # exclusive_focus_mag_during_bright_monitoring getter
    (0x17982E4, fw_lm(0x17982E4, 16)),  # custom_mr_during_s1s2 getter
    (0x2868508, fw_lm(0x2868508, 16)),  # 0x159 inhibit st_acc prologue (right before ret @ 0x2868518)
    (0x35A1FB0, fw_lm(0x35A1FB0, 8)),   # Power Save 20 Sec live handler (mov w2, #0x14; b 0x35a1ea0)
]

lm_writes = [
    # Cave write FIRST (strictly precedes 0x2868518 branch hook!)
    (CAVE_BASE, fw_lm(CAVE_BASE, len(stub_159)), stub_159),
    # Hook ret of 0x2868508 -> 0x1657b30
    (0x2868518, RET, hook_159),
    # FeatureManager PP[16] unlocks (1 -> 0)
    (0x370FC20, struct.pack("<I", 1), struct.pack("<I", 0)),  # Focus Magnifier During Bright Monitoring
    (0x370E9D8, struct.pack("<I", 1), struct.pack("<I", 0)),  # Recall Custom Hold During S1/S2 Shutter
]

ld_guards = [
    (0x5A857D0, fw_ld(0x5A857D0, 16)),  # MID 0x159 Audio Level Display leaf header (pure u32 SIDs)
    (0x5A28728, fw_ld(0x5A28728, 16)),  # MID 0x42d Power Save Start Time leaf header (pure u32 SIDs)
]

ld_write_vas = [
    0x5A8580E,  # MID 0x159 Audio Level Display leaf +0x3e (c9: 0 -> 1)
    0x59E57A2,  # MID 0x159 r0 'On' +0x32 (c9: 0 -> 1)
    0x59E585A,  # MID 0x159 r1 'Off' +0x32 (c9: 0 -> 1)
    0x59F7732,  # MID 0x42d r5 '20 Sec' +0x32 (c9: 0 -> 1)
]
ld_writes = []
for va in sorted(ld_write_vas):
    assert fw_ld(va, 2) == b"\x00\x00", f"Expected stock 0x0000 at 0x{va:x}, got {fw_ld(va, 2).hex()}"
    ld_writes.append((va, b"\x00\x00", b"\x01\x00"))


# 4. Self-overlap & .rela.dyn/.rela.plt checks
def check_rela_and_self(sec_name, guards, writes):
    for gva, gb in guards:
        assert not has_rela_overlap(gva, len(gb)), f".rela overlap on {sec_name} guard 0x{gva:x}"
        for wva, wb, _ in writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), f"Self guard/write overlap 0x{gva:x} vs 0x{wva:x}"
    for i, (va, ob, nb) in enumerate(writes):
        assert 1 <= len(ob) <= 16 and len(ob) == len(nb) and ob != nb
        assert not has_rela_overlap(va, len(ob)), f".rela overlap on {sec_name} write 0x{va:x}+{len(ob)}"
        for j in range(i + 1, len(writes)):
            va2, ob2, _ = writes[j]
            assert not (va < va2 + len(ob2) and va2 < va + len(ob)), f"Self write overlap 0x{va:x} vs 0x{va2:x}"
    print(f"  [.rela + self {sec_name}] {len(guards)} guards + {len(writes)} writes -> 0 overlaps")


check_rela_and_self("MP_LM", lm_guards, lm_writes)
check_rela_and_self("MP_LD", ld_guards, ld_writes)

# 5. Exhaustive Cross-Module Collision Audit across ALL appFw.so & pb headers (Waves 1-6!)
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


mine_secs = {
    "mp_lm": [(va, len(gb), 0) for va, gb in lm_guards] + [(va, len(ob), 1) for va, ob, _ in lm_writes],
    "mp_ld": [(va, len(gb), 0) for va, gb in ld_guards] + [(va, len(ob), 1) for va, ob, _ in ld_writes],
}

conflicts = 0
audited = 0
seen_h = set()
for d in (HELPER, KIT_HELPER):
    if not d.is_dir():
        continue
    for hp in sorted(d.glob("expected_mp_*.h")):
        if hp.name == f"expected_mp_{DESIGN}.h" or hp.name in seen_h:
            continue
        seen_h.add(hp.name)
        peer = parse_mp_h(hp)
        if peer is None:
            continue
        audited += 1
        for sec in ("mp_lm", "mp_ld"):
            for s1, l1, k1 in mine_secs[sec]:
                for s2, l2, k2 in peer[sec]:
                    if k1 == 0 and k2 == 0:
                        continue
                    if s1 < s2 + l2 and s2 < s1 + l1:
                        print(f"  CONFLICT vs {hp.name} [{sec}]: mine 0x{s1:x}+{l1} k={k1} vs peer 0x{s2:x}+{l2} k={k2}")
                        conflicts += 1

seen_pb = set()
for d in (HELPER_PP_KIT, HELPER_PP_TEST):
    if not d.is_dir():
        continue
    for hp in sorted(d.glob("expected_pb_*.h")):
        if hp.name in seen_pb:
            continue
        seen_pb.add(hp.name)
        peer = parse_pb_h(hp)
        audited += 1
        for sec in ("mp_lm", "mp_ld"):
            for s1, l1, k1 in mine_secs[sec]:
                for s2, l2, k2 in peer[sec]:
                    if k1 == 0 and k2 == 0:
                        continue
                    if s1 < s2 + l2 and s2 < s1 + l1:
                        print(f"  CONFLICT vs {hp.name} [{sec}]: mine 0x{s1:x}+{l1} k={k1} vs peer 0x{s2:x}+{l2} k={k2}")
                        conflicts += 1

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
                    print(f"  CONFLICT vs dsqmenu_c2_v1.json: 0x{s1:x} vs 0x{va:x}")
                    conflicts += 1

assert conflicts == 0, f"FATAL: {conflicts} cross-module conflicts!"
print(f"Cross-module audit PASSED: 0 collisions across ALL {audited} appFw.so + pb peer headers!")

# 6. Emit expected_mp_frontier_cinema_c2_v1.h to BOTH helper directories
mp_max = 32
lines = [
    f"/* Generated by build_frontier_cinema_v1.py — Wave 6 Frontier Cinema Pack for Sony a7C II Ver. 2.01. Cave 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(stub_159):x} ({len(stub_159)} B / 672 B), 0 B .data/.bss, 0 ADRP, 0 paid licenses. */",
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
for va, ob, nb in lm_writes:
    lines.append(f"    {{ {hex(va)}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
lines.append("};")
lines.append("static const struct mp_site mp_ld[] = {")
for va, gb in ld_guards:
    lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
for va, ob, nb in ld_writes:
    lines.append(f"    {{ {hex(va)}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
lines.append("};")
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va, _, _ in ld_writes]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
hdr_text = "\n".join(lines) + "\n"

out_h_test = HELPER / f"expected_mp_{DESIGN}.h"
out_h_kit = KIT_HELPER / f"expected_mp_{DESIGN}.h"
out_h_test.write_text(hdr_text, encoding="utf8")
out_h_kit.write_text(hdr_text, encoding="utf8")
print(f"Wrote {out_h_test.name} to BOTH helper/ dirs (mp_lm={len(lm_guards)+len(lm_writes)}, mp_ld={len(ld_guards)+len(ld_writes)})")

# 7. Compile & Run Host C Unit Tests (-O2 -Wall -Wextra -Werror)
test_exe = _paths.host_exe((_paths.work_dir("build_frontier_cinema_v1") / "test_frontier_cinema_v1.exe"))
run([
    str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
    f"-I{HELPER}", str(_paths.find_file("test_frontier_cinema_v1.c")), "-o", str(test_exe),
])
print(run([str(test_exe)]).strip())
test_exe.unlink(missing_ok=True)

# 8. Cross-compile Freestanding AArch64 Level 19 & 20 .so and dual-deploy identically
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
    assert d1 == d2, f"Dual-deploy mismatch for {fname}"
    assert len(d1) <= 65520, f"Oversize .so: {len(d1)} B"
    sha = hashlib.sha256(d1).hexdigest()
    print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {len(d1)} B')

print("frontier_cinema_c2_v1 BUILD, HOST TESTS, COLLISION AUDIT & DUAL-DEPLOY PASSED!")
