"""Comprehensive Verification Suite for Wave 19 CP Timing Oracle & Clean-Room Gate 2D-Proven Configs.

Verifies:
  1. Calibration pass on 4 known-working configs (Stock 0x0821, Stock 0x0880, Stock 0x0b20, HW-proven Gate 1)
  2. Exact failure forensics on Gate 2A (untested, CLV-only decim hang) and Gate 2C (halted on hardware)
  3. Zero-violation PASS (0 CRITICAL, 0 ERROR, 0 WARN, 0 SO AlignmentFaults, 0.0000px L/R seam residual)
     on ALL 4 Wave 19 clean-room GO configs (NTSC & PAL)
  4. Byte-level collision audit against EVERY co-resident CP header (expected_sites_*, expected_dmm_*, expected_words_*)
  5. Volatile RAM-only & stock-bytes integrity audit (0 NVRAM/NAND/appFw writes)
"""
from __future__ import annotations

import contextlib
import hashlib
import importlib.util
import io
import json
import re
import struct
import sys
from pathlib import Path

import capstone as C

OUT_DIR = Path(__file__).resolve().parent
OUT_SO  = OUT_DIR / "out_so"
if str(OUT_DIR) not in sys.path:
    sys.path.insert(0, str(OUT_DIR))

import cp_oracle as co

MOD_ROOT = co.MOD_ROOT
W151_DIR = MOD_ROOT / "wave15_staging" / "w151_ff60p_fix"
KIT_CT6  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_NVRAM_U32 = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)


def parse_cp_header_addrs(hdr_path: Path) -> set[int]:
    """Extracts every CP RAM byte address touched by an expected_{sites,dmm,words}_*.h file."""
    txt = hdr_path.read_text(encoding="utf8", errors="ignore")
    addrs: set[int] = set()
    # Match { 0x00c2f5c0, { ... }, { ... } } (4-byte ram_word or dmm_site)
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}", txt):
        va = int(m.group(1), 16)
        n = len(re.findall(r"0x[0-9a-fA-F]+", m.group(2)))
        if co.CP_BASE <= va < co.RAM_END:
            for i in range(n):
                addrs.add(va + i)
    return addrs


def collect_existing_cp_headers() -> dict[str, Path]:
    roots = [
        MOD_ROOT / "a7cii-open-gate-kit-v1",
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "wave15_staging",
    ]
    found: dict[str, Path] = {}
    for r in roots:
        if not r.is_dir():
            continue
        for pat in ("expected_sites_*.h", "expected_dmm_*.h", "expected_words_*.h"):
            for p in r.rglob(pat):
                # Keep canonical unique filenames (prefer kit-v1 first, then test, then staging)
                found.setdefault(p.name, p)
    return found


def check_collisions(design_json: Path, existing_hdrs: dict[str, Path]):
    j = json.loads(design_json.read_text(encoding="utf8"))
    cp_bytes = co.CP_BIN_PATH.read_bytes()

    # 1. Volatile RAM-only + stock-word + guard integrity check
    my_bytes: set[int] = set()
    for s in j["sites"]:
        va = int(s["ram_address"], 16)
        old_b = bytes.fromhex(s["old"])
        new_b = bytes.fromhex(s["new"])
        assert len(old_b) == 4 and len(new_b) == 4
        assert co.CP_BASE <= va and va + 4 <= co.RAM_END, f"Non-CP-RAM address 0x{va:08x}!"
        if va + 4 <= co.CP_BASE + len(cp_bytes):
            stock_b = cp_bytes[va - co.CP_BASE : va - co.CP_BASE + 4]
            assert stock_b == old_b, f"Stock mismatch @ 0x{va:08x}: file={stock_b.hex()} json={old_b.hex()}"
        for i in range(4):
            my_bytes.add(va + i)

    for g in j["guards"]:
        ga = int(g["ram_address"], 16)
        gb = bytes.fromhex(g["bytes"])
        assert len(gb) == g["len"]
        if ga + len(gb) <= co.CP_BASE + len(cp_bytes):
            assert cp_bytes[ga - co.CP_BASE : ga - co.CP_BASE + len(gb)] == gb, f"Guard mismatch @ 0x{ga:08x}"
        for i in range(len(gb)):
            assert (ga + i) not in my_bytes, f"Guard overlaps site at 0x{ga+i:08x}"

    # 2. Collision check against ALL existing CP headers:
    #   - Active Wave 15+ co-resident CP headers (og_multi_cp_w15, highfps_scope_cp, evffill, xpan_cp, dmmwb4688, all expected_sites_*): MUST have 0 byte overlap!
    #   - Mutually-exclusive 0x0820 siblings (ff60p_*, pal50_ff241_*): intentionally share the 0x0820 slot (only one loaded at a time)
    #   - Superseded Wave 14 pre-relocation headers (og57cp_safe_*, ogan69cp_safe_*, outsz2560_safe_c2_v3, og_multi_cp_c2_v1): replaced by og_multi_cp_w15 which moved LZSS to 0x00116000 specifically to vacate 0x00c2f5c0..0x00c2fc40
    LEGACY_W14_SUPERSEDED = {
        "expected_words_og57cp_safe_c2_v1.h", "expected_words_og57cp_safe_c2_v2.h",
        "expected_words_og57cp_safe_pal_c2_v2.h", "expected_words_og_multi_cp_c2_v1.h",
        "expected_words_og_multi_cp_pal_c2_v1.h", "expected_words_ogan69cp_safe_c2_v1.h",
        "expected_words_ogan69cp_safe_c2_v2.h", "expected_words_ogan69cp_safe_pal_c2_v2.h",
        "expected_words_outsz2560_safe_c2_v3.h", "expected_words_outsz2560_safe_pal_c2_v3.h",
    }
    coresident_conflicts = []
    sibling_0820 = []
    legacy_w14 = []
    checked_coresident = 0
    for hname, hpath in sorted(existing_hdrs.items()):
        h_addrs = parse_cp_header_addrs(hpath)
        overlap = my_bytes & h_addrs
        is_0820_sibling = any(k in hname for k in ("ff60p_", "pal50_ff241_"))
        if is_0820_sibling:
            sibling_0820.append((hname, len(overlap)))
        elif hname in LEGACY_W14_SUPERSEDED:
            legacy_w14.append((hname, len(overlap)))
        else:
            checked_coresident += 1
            if overlap:
                lo, hi = min(overlap), max(overlap)
                coresident_conflicts.append((hname, len(overlap), f"0x{lo:08x}..0x{hi:08x}"))

    return len(my_bytes), checked_coresident, coresident_conflicts, sibling_0820, legacy_w14


def main():
    oracle = co.CPConstraintOracle()
    all_ok = True

    print("================================================================================")
    print("PART 1: ORACLE CALIBRATION (4 KNOWN-WORKING) & FAILURE FORENSICS (GATE 2A / 2C)")
    print("================================================================================")
    baseline_cases = [
        ("Stock S35 4K 60p (0x0821)", 0x0821, None, None, 59.94, True),
        ("Stock FF 7K->4K 30p (0x0880)", 0x0880, None, None, 29.97, True),
        ("Stock FF FHD 60p (0x0b20)", 0x0B20, None, None, 59.94, True),
        ("Gate 1: ff60p_base_c2_v1 (HW-PROVEN)", 0x0820, W151_DIR / "ff60p_base_c2_v1.json", 0x46460001, 59.94, True),
        ("Gate 2A: ff60p_2a_c2_v1 (UNTESTED - PREDICTED HANG)", 0x0820, W151_DIR / "ff60p_2a_c2_v1.json", 0x46460001, 59.94, False),
        ("Gate 2C: ff60p_dual_c2_v1 (HW HALT ON STILLS->MOVIE)", 0x0820, W151_DIR / "ff60p_dual_c2_v1.json", 0x46460001, 59.94, False),
    ]
    for cname, mid, jp, reg, fps, exp_pass in baseline_cases:
        rep = oracle.evaluate(cname, mid, patch_json_path=jp, w15_reg_val=reg, expected_target_fps=fps)
        ok_match = (rep.passed == exp_pass)
        tag = "OK" if ok_match else "UNEXPECTED"
        print(f"  [{tag:10s}] {cname:54s} -> {'PASS' if rep.passed else 'FAIL'} "
              f"(C={rep.critical_count}, E={rep.error_count}, W={rep.warn_count}, SO={rep.so_accesses})")
        if not ok_match:
            all_ok = False
            print(co.format_report(rep))

    print("\n================================================================================")
    print("PART 2: WAVE 19 CLEAN-ROOM GO CONFIGURATIONS (FULL 6-STAGE CONCRETE ORACLE)")
    print("================================================================================")
    go_cases = [
        ("Gate 2D-Proven (NTSC 60p, 0x46460001): ff60p_2d_proven_c2_v1", OUT_DIR / "ff60p_2d_proven_c2_v1.json", 0x46460001, False, 59.94),
        ("Gate 2D-Proven (PAL 50p,  0x46460001): ff60p_2d_proven_c2_v1", OUT_DIR / "ff60p_2d_proven_c2_v1.json", 0x46460001, True,  50.00),
        ("FF 3:2 Open Gate 11b (60p, 0x46460002): ff_og32_11b_2d_c2_v1", OUT_DIR / "ff_og32_11b_2d_c2_v1.json", 0x46460002, False, 59.94),
        ("FF 3:2 Open Gate 11b (50p, 0x46460002): ff_og32_11b_2d_c2_v1", OUT_DIR / "ff_og32_11b_2d_c2_v1.json", 0x46460002, True,  50.00),
        ("FF 2.40:1 Scope 11b (60p,  0x46460003): ff_scope241_11b_2d_c2_v1", OUT_DIR / "ff_scope241_11b_2d_c2_v1.json", 0x46460003, False, 59.94),
        ("FF 2.40:1 Scope 11b (50p,  0x46460003): ff_scope241_11b_2d_c2_v1", OUT_DIR / "ff_scope241_11b_2d_c2_v1.json", 0x46460003, True,  50.00),
        ("Gate 2D-4336 Option (60p,  0x46460001): ff60p_2d_4336_c2_v1", OUT_DIR / "ff60p_2d_4336_c2_v1.json", 0x46460001, False, 59.94),
    ]
    for cname, jp, reg_val, is_pal, fps in go_cases:
        rep = oracle.evaluate(cname, 0x0820, patch_json_path=jp, w15_reg_val=reg_val, is_pal=is_pal, expected_target_fps=fps)
        print(co.format_report(rep))
        print()
        if not rep.passed or rep.warn_count > 0:
            all_ok = False

    print("================================================================================")
    print("PART 3: CO-RESIDENT CP HEADER COLLISION & VOLATILE RAM-ONLY INTEGRITY AUDIT")
    print("================================================================================")
    existing = collect_existing_cp_headers()
    print(f"  Discovered {len(existing)} existing CP headers across kit-v1 / test / wave15_staging")
    for fn in ("ff60p_2d_proven_c2_v1.json", "ff_og32_11b_2d_c2_v1.json",
               "ff_scope241_11b_2d_c2_v1.json", "ff60p_2d_4336_c2_v1.json"):
        jp = OUT_DIR / fn
        nbytes, nco, conflicts, sibs, leg = check_collisions(jp, existing)
        status = "CLEAN (0 CONFLICTS)" if not conflicts else f"CONFLICT ({len(conflicts)})"
        print(f"  [{status}] {fn:30s}: {nbytes:5d} volatile RAM bytes verified vs {nco} active Wave 15+ co-resident CP headers "
              f"({len(sibs)} 0x0820 siblings, {len(leg)} superseded W14 pre-reloc excluded)")
        if conflicts:
            all_ok = False
            for h, cnt, rng in conflicts:
                print(f"    !! COLLISION with {h}: {cnt} bytes ({rng})")

    print("\n================================================================================")
    print("PART 4: L16/L17 .SO ELF/CAPSTONE AUDIT, c2_level_run --selftest & 27-PROFILE CHECK")
    print("================================================================================")
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    c2_spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    c2_mod = importlib.util.module_from_spec(c2_spec)
    c2_spec.loader.exec_module(c2_mod)

    aud_spec = importlib.util.spec_from_file_location("audit_all_collisions", str(MOD_ROOT / "audit_all_collisions.py"))
    aud_mod = importlib.util.module_from_spec(aud_spec)
    with contextlib.redirect_stdout(io.StringIO()):
        aud_spec.loader.exec_module(aud_mod)

    LEGACY_W14_CP_DESIGNS = {
        "outsz2560_safe_c2_v3", "outsz2560_safe_pal_c2_v3",
        "og57cp_safe_c2_v1", "og57cp_safe_c2_v2", "og57cp_safe_pal_c2_v2",
        "ogan69cp_safe_c2_v1", "ogan69cp_safe_c2_v2", "ogan69cp_safe_pal_c2_v2",
        "og_multi_cp_c2_v1", "og_multi_cp_pal_c2_v1",
    }
    for design in ("ff60p_2d_proven_c2_v1", "ff60p_2d_4336_c2_v1"):
        pins = {}
        for lv in (16, 17):
            so_path = OUT_SO / f"libJit_c2_level{lv}_{design}.so"
            raw = so_path.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            assert len(raw) <= 65520, f"{so_path.name}: {len(raw)} B > 65520 B!"
            assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
            e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
            e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
            dyn_off = dyn_sz = 0
            for i in range(e_phnum):
                p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
                if p[0] == 2:
                    dyn_off, dyn_sz = p[2], p[5]
            shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
            text_sec = None; dynstr_off = 0; dynsym_sec = None
            for i in range(e_shnum):
                sh = e_shoff + i * e_shent
                sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
                nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
                if nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
                elif nm == ".dynstr": dynstr_off = sh_off
                elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
            soname_idx = None
            for off in range(dyn_off, dyn_off + dyn_sz, 16):
                tag, val = struct.unpack_from("<qQ", raw, off)
                if tag == 0: break
                if tag == 14: soname_idx = val
            assert soname_idx is not None
            soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
            assert soname == "libJit.so", f"DT_SONAME={soname!r}"
            undefs = set()
            off0, sz, esz = dynsym_sec
            for off in range(off0 + esz, off0 + sz, esz):
                st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
                if st_shndx == 0:
                    nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                    if nm: undefs.add(nm)
            assert undefs == {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer"}, f"Unexpected imports: {undefs}"
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
            va0, toff, tsz = text_sec
            insns = list(md.disasm(raw[toff : toff + tsz], va0))
            assert len(insns) * 4 == tsz
            lse = [i for i in insns if i.mnemonic.lower().startswith(LSE_PREFIXES)]
            assert not lse, f"LSE insns in {so_path.name}!"
            for w in FORBIDDEN_NVRAM_U32:
                assert struct.pack("<I", w) not in raw
            assert b"LICENSE_TYPE_" not in raw and b"Backup" not in raw
            pins[lv] = (sha, len(raw))
            c2_mod.PINS[(lv, design)] = sha
        c2_mod.install()
        for lv, (sha, sz) in sorted(pins.items()):
            so_bytes = (OUT_SO / f"libJit_c2_level{lv}_{design}.so").read_bytes()
            c2_mod.R.LIB_SHA256 = sha
            done = c2_mod.R.selftest(so_bytes)
            assert len(done) == 36, f"L{lv} selftest count {len(done)} != 36"
            print(f"  [PASS] libJit_c2_level{lv}_{design}.so: {sz:5d} B (<=65520), DT_SONAME=libJit.so, 0 LSE, 0 NVRAM, selftest={len(done)}/36, SHA256={sha}")

        # 27-Profile CP Collision Audit (excluding 0x0820 siblings & explicitly forbidden legacy W14 pre-reloc profiles per apply_a7cii_suite.py:384-388)
        my_bytes = parse_cp_header_addrs(OUT_DIR / f"expected_words_{design}.h")
        w15_checked = 0
        w14_skipped = 0
        prof_conflicts = []
        for pname, (_, cp_list, _) in aud_mod.PROFILES.items():
            if any(cp_des in LEGACY_W14_CP_DESIGNS for cp_des in cp_list):
                w14_skipped += 1
                continue
            w15_checked += 1
            for cp_des in cp_list:
                if any(k in cp_des for k in ("ff60p_", "pal50_ff241_")):
                    continue
                h_cand = existing.get(f"expected_words_{cp_des}.h") or existing.get(f"expected_sites_{cp_des}.h") or existing.get(f"expected_dmm_{cp_des}.h")
                if h_cand is None:
                    continue
                ov = my_bytes & parse_cp_header_addrs(h_cand)
                if ov:
                    prof_conflicts.append((pname, cp_des, len(ov)))
        if prof_conflicts:
            all_ok = False
            print(f"  [FAIL] 27-profile check for {design}: {prof_conflicts}")
        else:
            print(f"  [PASS] 27-profile matrix ({len(aud_mod.PROFILES)} total): {w15_checked} active Wave 15+ profiles -> 0 CONFLICTS ({w14_skipped} forbidden legacy W14 pre-reloc excluded)")

    print("\n================================================================================")
    print(f"OVERALL SUITE RESULT: {'ALL CHECKS PASSED' if all_ok else 'FAILED'}")
    print("================================================================================")
    sys.exit(0 if all_ok else 1)


if __name__ == "__main__":
    main()
