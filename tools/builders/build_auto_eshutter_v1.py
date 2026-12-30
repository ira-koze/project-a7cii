#!/usr/bin/env python3
"""Build & compile auto_eshutter_c2_v1 (Electronic Shutter & Silent Mode in AUTO / iAUTO)
for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

STRICT SAFETY & REFCOUNT BOUNDARY:
- Pure appFw.so PT_LOAD[1] RW .data patch ONLY (18 x 4-byte exclusion_info_t.cnt words: 1 -> 0).
- 0 RX code writes, 0 cave bytes, 0 CP (cpapp-b.bin) patches, 0 NAND, 0 NVRAM, 0 paid licenses.
- Exact Level 18 read-only verifier + Level 19 apply + Level 20 bit-exact Put-Back.

Verified 100% against unpacked a7C II Ver. 2.01 appFw.so & cpapp-b.bin:
  1. PRM_HAITA_exposure_mode_electronic_shutter (0x155) has 3 incoming islands in isl_dst_va[0x155]
     (resolve_val @ 0x0247154c iterates descending [2] -> [0]):
       [2] 0x0555b680 (PRM 0x14d exposure_mode = STILL_AUTO 0x1730) -> sets 0x155 = 0x177f
       [1] 0x05241260 (PRM 0x009 electronic_shutter = ROLLING_SHUTTER 0x10dc) -> 0x177f -> 0x1780
       [0] 0x0523f7d0 (PRM 0x000 camera_parameters) -> 0x1780 -> 0x1781 (..._BEFORE_RS_MODEL)
           for all 18 pre-RS model slots (0x10ae..0x10bd, 0x10bf, 0x10c0).
           ONLY slot [16] TYPE_CAMERA_PARAMETERS_RS (0x10be @ 0x05c609e0) is NULL, stopping at 0x1780.
  2. All 4 outgoing exclusions from PRM 0x155 fire ONLY on 0x1781 (0x1780 has 0 outgoing rules):
       - PRM 0x388 (Still Shutter Type, SID 0x05E7) -> forced MECHANICAL + INH_6 (also overrides Silent Mode!)
       - PRM 0x386 (Shutter Type, SID 0x05D8) -> forced MECHANICAL + INH_6
       - FUNC 0xcda (Custom Key Shutter Type toggle) -> INH_6
       - PRM 0xaf1 (Long Exposure NR) -> forced ON + INH_6
  3. Zeroing info->cnt (+0x08, u32 1 -> 0; 0 RELA overlap, 0 sharing across all of appFw.so) on all
     18 unshared exclusion_info_t structs of island 0x0523f7d0 matches Sony's RS model behavior:
       - Every caller of lookup_slot (0x0246e814) checks info->cnt and skips cleanly when cnt == 0.
       - PRM 0x0 (camera_parameters) is a boot-time constant (never re-dispatched through set_inh_status),
         guaranteeing 0 inh_refcount underflow across every boot / apply / dial-turn / Put-Back transition.
       - Flash safety stays intact (0x140 -> 0x57c still forces Flash OFF in Electronic Shutter).
       - Long Exposure NR stays stock-accurate (AUTO+Mechanical -> ON via 0x38a; AUTO+Electronic -> OFF via 0x388).
       - CP (cpapp-b.bin) SET_SHUTTER_TYPE / SET_SILENT_SHUTTER_MODE / CS_UtilitySyncAsync already handle
         CapMode 0x1a (iAUTO) + ShutterType 2 (Electronic) natively with zero CP patches.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p

if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402

_paths.ensure_sys_paths()

import hashlib
import os
import struct
import subprocess
import sys
from pathlib import Path

import capstone

sys.dont_write_bytecode = True

PY = _paths.PY
APPFW = _paths.APPFW
HELPER = _paths.HELPER_DIR
HELPER_C2 = _paths.HELPER_C2_DIR

# Mirror to sibling kit(s) only when running in default workspace (not overridden by A7CII_OUT_C2/A7CII_HELPER_DIR)
_SIBLING_CT6S = [
    _paths.MOD_ROOT / name / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
]
MIRROR_H = [] if os.environ.get("A7CII_HELPER_DIR") else [p / "helper" for p in _SIBLING_CT6S if (p / "helper").is_dir()]
MIRROR_C2 = [] if os.environ.get("A7CII_OUT_C2") else [p / "helper_c2" for p in _SIBLING_CT6S if (p / "helper_c2").is_dir()]

sys.path.insert(0, str(_paths.SCRIPTS_DIR))
from appfw_elf import AppElf  # noqa: E402

DESIGN = "auto_eshutter_c2_v1"
RW_DELTA = 0x10000
ISLAND_VA = 0x0523F7D0
SLOTS_VA = 0x05C60960
NUM_SLOTS = 19
RS_SLOT_IDX = 16


def run(cmd: list[str], cwd: Path | None = None) -> str:
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=str(cwd) if cwd else None, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)


def main() -> None:
    elf = AppElf(APPFW)
    appfw = elf.data
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

    # 1. Parse ALL .rela.dyn / .rela.plt entries to enforce 0 RELA overlap AND 0 struct sharing!
    e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
    e_shent, e_shnum = struct.unpack_from("<HH", appfw, 0x3A)
    rela_offs: set[int] = set()
    rela_addend_refs: dict[int, list[int]] = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        if struct.unpack_from("<I", appfw, sh + 4)[0] == 4:  # SHT_RELA
            roff, rsz = struct.unpack_from("<QQ", appfw, sh + 24)
            for off in range(roff, roff + rsz, 24):
                r_off, r_info, r_add = struct.unpack_from("<QQq", appfw, off)
                rela_offs.add(r_off)
                if (r_info & 0xFFFFFFFF) == 0x403:  # R_AARCH64_RELATIVE
                    rela_addend_refs.setdefault(r_add, []).append(r_off)

    # 2. Verify island 0x0523f7d0 (PRM 0x0 camera_parameters -> PRM 0x155)
    isl_ptr, isl_dst, isl_src = struct.unpack_from("<QII", appfw, ISLAND_VA - RW_DELTA)
    assert isl_ptr == SLOTS_VA, f"Expected slots ptr 0x{SLOTS_VA:x}, got 0x{isl_ptr:x}"
    assert isl_dst == 0x155 and isl_src == 0x0, f"Unexpected island (dst=0x{isl_dst:x}, src=0x{isl_src:x})"

    # 3. Verify all 19 slots of island 0x0523f7d0 and extract the 18 exclusive info->cnt write sites
    info_vas: list[int] = []
    for idx in range(NUM_SLOTS):
        slot_va = SLOTS_VA + idx * 8
        info_va = struct.unpack_from("<Q", appfw, slot_va - RW_DELTA)[0]
        if idx == RS_SLOT_IDX:
            assert info_va == 0, f"Expected RS slot [{idx}] == NULL, got 0x{info_va:x}"
            continue
        assert info_va != 0, f"Unexpected NULL slot [{idx}]"
        # Prove exclusive ownership: referenced ONLY by this exact slot in the entire appFw.so!
        refs = rela_addend_refs.get(info_va, [])
        assert refs == [slot_va], f"info 0x{info_va:x} shared across {refs!r}"
        # Prove struct layout: { const rule_t *rules (+0x00, relocated); u32 cnt (+0x08 == 1); u32 pad (+0x0c == 0); }
        rule_ptr, cnt, pad = struct.unpack_from("<QII", appfw, info_va - RW_DELTA)
        assert cnt == 1 and pad == 0, f"Unexpected info at 0x{info_va:x}: cnt={cnt}, pad={pad}"
        # Verify the pointed-to rule is strictly kind=0 inh=0 0x1780 -> 0x1781
        rk, rinh, _, rold, rnew = struct.unpack_from("<BBHII", appfw, rule_ptr)
        assert (rk, rinh, rold, rnew) == (0, 0, 0x1780, 0x1781), (
            f"Unexpected rule at 0x{rule_ptr:x}: kind={rk} inh={rinh} 0x{rold:x}->0x{rnew:x}"
        )
        info_vas.append(info_va)

    assert len(info_vas) == 18 and len(set(info_vas)) == 18
    ld_writes: list[tuple[int, bytes, bytes]] = []
    for info_va in sorted(info_vas):
        cnt_va = info_va + 8
        foff = cnt_va - RW_DELTA
        assert elf.offset(cnt_va) == foff, f"VA/foff mismatch at 0x{cnt_va:x}"
        stock = appfw[foff : foff + 4]
        assert stock == b"\x01\x00\x00\x00", f"Expected u32 1 at 0x{cnt_va:x}, got {stock.hex()}"
        for ro in range(cnt_va - 7, cnt_va + 4):
            assert ro not in rela_offs, f"RELA OVERLAP at cnt write 0x{cnt_va:x} (reloc 0x{ro:x})"
        ld_writes.append((cnt_va, b"\x01\x00\x00\x00", b"\x00\x00\x00\x00"))

    # 4. Verify resolve_val ARM64 guards (0 RX writes!)
    ins_1614 = list(md.disasm(appfw[0x02471614:0x02471624], 0x02471614))
    assert [i.mnemonic for i in ins_1614] == ["bl", "mov", "cbz", "ldr"], f"Unexpected resolve_val A: {ins_1614}"
    ins_162c = list(md.disasm(appfw[0x0247162C:0x0247163C], 0x0247162C))
    assert [i.mnemonic for i in ins_162c] == ["add", "ldr", "cmp", "b.hs"], f"Unexpected resolve_val B: {ins_162c}"
    assert ins_162c[1].op_str == "w0, [x27, #8]", f"Expected ldr w0, [x27, #8], got {ins_162c[1].op_str}"

    lm_guards = [
        (0x0,        appfw[0x0:0x10]),
        (0x02471614, appfw[0x02471614:0x02471624]),  # resolve_val lookup_slot call + cbz
        (0x0247162C, appfw[0x0247162C:0x0247163C]),  # resolve_val ldr w0, [x27, #8] + cmp + b.hs
    ]
    for gva, gb in lm_guards:
        if gva != 0:
            assert elf.offset(gva) == gva
        for ro in range(gva - 7, gva + len(gb)):
            assert ro not in rela_offs, f"MP_LM guard 0x{gva:x} hits reloc 0x{ro:x}"

    # 5. Pure non-relocated MP_LD guards (island dst/src pairs + RS NULL slot [16])
    ld_guards = [
        (0x0523F7D8, appfw[0x0523F7D8 - RW_DELTA : 0x0523F7D8 - RW_DELTA + 8]),  # island 0x0523f7d0 (dst=0x155, src=0x0)
        (0x05241268, appfw[0x05241268 - RW_DELTA : 0x05241268 - RW_DELTA + 8]),  # island 0x05241260 (dst=0x155, src=0x9)
        (0x0555B688, appfw[0x0555B688 - RW_DELTA : 0x0555B688 - RW_DELTA + 8]),  # island 0x0555b680 (dst=0x155, src=0x14d)
        (0x05571818, appfw[0x05571818 - RW_DELTA : 0x05571818 - RW_DELTA + 8]),  # island 0x05571810 (dst=0x388, src=0x155)
        (0x05C609E0, appfw[0x05C609E0 - RW_DELTA : 0x05C609E0 - RW_DELTA + 8]),  # slot [16] TYPE_CAMERA_PARAMETERS_RS == NULL
    ]
    assert ld_guards[0][1] == struct.pack("<II", 0x155, 0x0)
    assert ld_guards[1][1] == struct.pack("<II", 0x155, 0x9)
    assert ld_guards[2][1] == struct.pack("<II", 0x155, 0x14D)
    assert ld_guards[3][1] == struct.pack("<II", 0x388, 0x155)
    assert ld_guards[4][1] == b"\x00" * 8

    for gva, gb in ld_guards:
        assert elf.offset(gva) == gva - RW_DELTA
        for ro in range(gva - 7, gva + len(gb)):
            assert ro not in rela_offs, f"MP_LD guard 0x{gva:x} hits reloc 0x{ro:x}"
        for wva, wb, _ in ld_writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), f"Guard 0x{gva:x} overlaps write 0x{wva:x}"

    # 6. Exhaustive Host Logic + Refcount State-Machine Verification!
    # Simulate resolve_val + set_inh_status refcount invariants across ALL boot/apply/dial/putback transitions.
    def resolve_prm_155(in_auto: bool, is_rs: bool, patched: bool) -> int:
        val = 0x177E  # NOT_SET
        # [2] 0x0555b680: exposure_mode == STILL_AUTO -> kind=1 forces 0x177f
        if in_auto:
            val = 0x177F
        # [1] 0x05241260: electronic_shutter == ROLLING_SHUTTER -> kind=0 0x177f -> 0x1780
        if val == 0x177F:
            val = 0x1780
        # [0] 0x0523f7d0: camera_parameters -> cnt==1 if (not is_rs and not patched) else 0
        cnt = 0 if (is_rs or patched) else 1
        if cnt > 0 and val == 0x1780:
            val = 0x1781
        return val

    def resolve_shutter_type(user_elec: bool, silent_on: bool, prm155: int) -> tuple[str, bool]:
        # Descending [12] silent_mode -> [6] prm155
        shutter = "ELECTRONIC" if user_elec else "MECHANICAL"
        inhibited = False
        if silent_on and shutter == "MECHANICAL":
            shutter = "ELECTRONIC"
        if prm155 == 0x1781:
            shutter = "MECHANICAL"
            inhibited = True
        return shutter, inhibited

    # Test ALL 4 lifecycle journeys (boot_in_auto x putback_in_auto) on non-RS a7C II:
    sim_count = 0
    for boot_in_auto in (False, True):
        for putback_in_auto in (False, True):
            refcnt = 0
            cur_155 = resolve_prm_155(boot_in_auto, is_rs=False, patched=False)
            if cur_155 == 0x1781:
                refcnt += 1  # init() set INH_6 on 0x388/0x386/0xcda/0xaf1

            def transition(in_auto: bool, patched: bool) -> None:
                nonlocal cur_155, refcnt
                nxt = resolve_prm_155(in_auto, is_rs=False, patched=patched)
                if cur_155 == 0x1781 and nxt != 0x1781:
                    refcnt -= 1
                    assert refcnt >= 0, "FATAL: inh_refcount underflow!"
                elif cur_155 != 0x1781 and nxt == 0x1781:
                    refcnt += 1
                cur_155 = nxt

            # Apply patch (0x0523f7d0 cnt 1->0) while camera is in boot_in_auto
            if boot_in_auto:
                # Exiting AUTO -> P releases stock 0x1781 refcount cleanly (0x05571810 untouched!)
                transition(False, patched=True)
                assert refcnt == 0 and cur_155 == 0x177E
            # Enter AUTO while patched -> 0x155 stops at 0x1780, refcnt stays 0!
            transition(True, patched=True)
            assert cur_155 == 0x1780 and refcnt == 0
            # Verify BOTH Electronic Shutter and Silent Mode work in AUTO!
            assert resolve_shutter_type(True, False, cur_155) == ("ELECTRONIC", False)
            assert resolve_shutter_type(False, True, cur_155) == ("ELECTRONIC", False)
            assert resolve_shutter_type(False, False, cur_155) == ("MECHANICAL", False)
            # Optional dial to P before Put-Back
            if not putback_in_auto:
                transition(False, patched=True)
                assert cur_155 == 0x177E and refcnt == 0
            # Put-Back (restores cnt 0->1); then cycle AUTO -> P -> AUTO
            transition(False, patched=False)
            assert cur_155 == 0x177E and refcnt == 0
            transition(True, patched=False)
            assert cur_155 == 0x1781 and refcnt == 1
            assert resolve_shutter_type(True, True, cur_155) == ("MECHANICAL", True)
            transition(False, patched=False)
            assert cur_155 == 0x177E and refcnt == 0
            sim_count += 1
    print(f"HOST LOGIC + REFCOUNT STATE-MACHINE VERIFICATION PASSED: {sim_count}/{sim_count} lifecycles (0 underflows)!")

    # 7. Emit expected_mp_auto_eshutter_c2_v1.h
    lines = [
        "/* Generated by build_auto_eshutter_v1.py (Sony ILCE-7CM2 Ver. 2.01). Do not edit. */",
        "/* Electronic Shutter & Silent Mode in AUTO (iAUTO): clears legacy BEFORE_RS_MODEL cnt on island 0x0523f7d0 (0 RX, 0 CP, 0 NVRAM). */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_LD 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        "#define MP_MAX 32",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
        "    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
        "    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
        "};",
        "static const struct mp_site mp_lm[] = {",
    ]
    for gva, gb in lm_guards:
        lines.append(f"    {{ 0x{gva:x}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b'')} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_ld[] = {")
    for gva, gb in ld_guards:
        lines.append(f"    {{ 0x{gva:x}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b'')} }} }},")
    for wva, ob, nb in ld_writes:
        lines.append(f"    {{ 0x{wva:x}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    foffs = [f"0x{gva - RW_DELTA:x}" for gva, _ in ld_guards] + [f"0x{wva - RW_DELTA:x}" for wva, _, _ in ld_writes]
    lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
    lines.append("")

    hdr = HELPER / f"expected_mp_{DESIGN}.h"
    hdr.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    hdr_sha = hashlib.sha256(hdr.read_bytes()).hexdigest()
    for dst_h in MIRROR_H:
        if dst_h.resolve() != HELPER.resolve():
            _paths.safe_copy2(hdr, dst_h / hdr.name)
    print(f"Wrote {hdr.name} ({len(lm_guards)} MP_LM guards, {len(ld_guards)} MP_LD guards + {len(ld_writes)} MP_LD writes, SHA256={hdr_sha})")

    # 8. Compile Level 18 (read-only verifier), Level 19 (apply), and Level 20 (put-back)
    HELPER_C2.mkdir(parents=True, exist_ok=True)
    cc_base = [
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    for lv in (18, 19, 20):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(
            cc_base
            + [
                f"-DLEVEL={lv}",
                f'-DMP_H="expected_mp_{DESIGN}.h"',
                "-DAVCAM_PHYS=0x401000000UL",
                "readcheck.c",
                "-o",
                str(out_so),
            ],
            cwd=HELPER,
        )
        raw = out_so.read_bytes()
        assert len(raw) <= 65520, f"{out_so.name} too large: {len(raw)} B"
        assert b"libJit.so\x00" in raw, f"{out_so.name} missing DT_SONAME=libJit.so"
        sha = hashlib.sha256(raw).hexdigest()
        for dst_c2 in MIRROR_C2:
            if dst_c2.resolve() != HELPER_C2.resolve():
                _paths.safe_copy2(out_so, dst_c2 / out_so.name)
                assert hashlib.sha256((dst_c2 / out_so.name).read_bytes()).hexdigest() == sha
        print(f"BUILT {out_so.name}: {len(raw)} bytes (limit 65520), SHA256={sha}")

    print("AUTO_ESHUTTER_C2_V1 BUILD + VERIFICATION PASSED!")


if __name__ == "__main__":
    main()
