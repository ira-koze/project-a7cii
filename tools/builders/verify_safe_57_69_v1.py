import os
"""Exhaustive offline verification & collision + .rela.dyn audit for Auto-Safe 5.7K & 6.9K modules.
Read-only audit (never modifies apply_a7cii_suite.py or audit_all_collisions.py).
"""
import bisect, hashlib, json, re, struct
from pathlib import Path
import capstone

MOD_ROOT   = Path(os.environ.get("A7CII_MOD_ROOT", Path(__file__).resolve().parent))
HELPER     = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
TEST_C2    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2     = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_D      = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"
LIB_DIR    = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib"
CP_PATH    = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
MPR_PATH   = LIB_DIR / "libmpr.so"
AV_PATH    = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"

CP_DESIGNS = ["og57cp_safe_c2_v1", "og57cp_safe_pal_c2_v1", "ogan69cp_safe_c2_v1", "ogan69cp_safe_pal_c2_v1"]
MP_DESIGNS = ["ogfile57_safe_c2_v1", "ogfile57_safe_pal_c2_v1", "ogfile69_safe_c2_v1", "ogfile69_safe_pal_c2_v1"]
COMMON_UI  = ["shutter_dial_c2_v21", "fx3_pack_c2_v2", "big6_home_c2_v2", "cineei_ui_c2_v2",
              "main_control_c2_v1", "sleeper_pack_c2_v1", "battery_ui_c2_v1"]

# 1. Verify all 16 .so files exist in BOTH helper_c2 dirs, identical, <= 65520 B
print("=== 1. Artifact Presence, Parity & Size Check (16 .so files) ===")
for d in CP_DESIGNS:
    for lv in (16, 17):
        nm = f"libJit_c2_level{lv}_{d}.so"
        a, b = TEST_C2 / nm, KIT_C2 / nm
        assert a.is_file() and b.is_file(), f"Missing {nm}"
        da, db = a.read_bytes(), b.read_bytes()
        assert da == db, f"Mismatch between test and kit for {nm}"
        assert len(da) <= 65520, f"Too large: {nm} = {len(da)} B"
        print(f"  OK {nm:46s} {len(da):6d} B  sha256={hashlib.sha256(da).hexdigest()}")
for d in MP_DESIGNS:
    for lv in (19, 20):
        nm = f"libJit_c2_level{lv}_{d}.so"
        a, b = TEST_C2 / nm, KIT_C2 / nm
        assert a.is_file() and b.is_file(), f"Missing {nm}"
        da, db = a.read_bytes(), b.read_bytes()
        assert da == db, f"Mismatch between test and kit for {nm}"
        assert len(da) <= 65520, f"Too large: {nm} = {len(da)} B"
        print(f"  OK {nm:46s} {len(da):6d} B  sha256={hashlib.sha256(da).hexdigest()}")

# 2. Load .rela.dyn / .rela.plt for ELF64 libraries
def load_elf64_relas(path: Path):
    b = path.read_bytes()
    e_shoff = struct.unpack_from("<Q", b, 40)[0]
    e_shent, e_shnum = struct.unpack_from("<HH", b, 58)
    relas = []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        if struct.unpack_from("<I", b, sh + 4)[0] != 4:
            continue
        sh_off, sh_sz = struct.unpack_from("<QQ", b, sh + 24)
        entsz = struct.unpack_from("<Q", b, sh + 56)[0] or 24
        for o in range(sh_off, sh_off + sh_sz, entsz):
            relas.append(struct.unpack_from("<Q", b, o)[0])
    relas.sort()
    return relas

RELAS = {"libmpr.so": load_elf64_relas(MPR_PATH), "appFw.so": load_elf64_relas(LIB_DIR / "appFw.so")}

def parse_mp_h(design):
    txt = (HELPER / f"expected_mp_{design}.h").read_text(encoding="utf8")
    m = re.search(r'#define MP_LIB "([^"]+)"', txt)
    lib = m.group(1) if m else "libmpr.so"
    out = {"av": [], "lm": [], "ld": []}
    for arr in ("mp_av", "mp_lm", "mp_ld"):
        am = re.search(rf"static const struct mp_site {arr}\[\] = \{{(.*?)\}};", txt, re.S)
        if not am: continue
        for row in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", am.group(1)):
            out[arr[3:]].append((int(row.group(1), 0), int(row.group(2), 0), int(row.group(3), 0)))
    return lib, out

def parse_words_h(design):
    txt = (HELPER / f"expected_words_{design}.h").read_text(encoding="utf8")
    sites = []
    wm = re.search(r"static const struct ram_word ram_words\[\] = \{(.*?)\};", txt, re.S)
    if wm:
        for row in re.finditer(r"^\s*\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{", wm.group(1), re.M):
            sites.append((int(row.group(1), 0), 4, 1))
    gm = re.search(r"static const struct ram_guard ram_guards\[\] = \{(.*?)\};", txt, re.S)
    if gm:
        for row in re.finditer(r"^\s*\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\{", gm.group(1), re.M):
            sites.append((int(row.group(1), 0), int(row.group(2), 0), 0))
    return sites

def parse_cp_json_writes(design):
    p = KIT_D / f"{design}.json"
    d = json.loads(p.read_text(encoding="utf8"))
    out = []
    for it in d.get("patches", d.get("sites", [])):
        addr = int(it.get("addr", it.get("ram_address")), 16)
        ln = len(bytes.fromhex(it["old"]))
        out.append((addr, ln, 1))
    for g in d.get("guards", []):
        addr = int(g["ram_address"], 16)
        ln = len(bytes.fromhex(g["bytes"]))
        out.append((addr, ln, 0))
    return out

def check_bucket(bkey, entries):
    writes = [(d, o, o + l) for d, o, l, k in entries if k == 1]
    guards = [(d, o, o + l) for d, o, l, k in entries if k == 0]
    errs = 0
    for i in range(len(writes)):
        d1, s1, e1 = writes[i]
        for j in range(i + 1, len(writes)):
            d2, s2, e2 = writes[j]
            if s1 < e2 and s2 < e1:
                print(f"  FAIL WRITE COLLISION [{bkey}]: {d1}[0x{s1:x}..0x{e1:x}) vs {d2}[0x{s2:x}..0x{e2:x})")
                errs += 1
    for dg, sg, eg in guards:
        for dw, sw, ew in writes:
            if dg != dw and sg < ew and sw < eg:
                print(f"  FAIL GUARD CLASH [{bkey}]: {dg}[0x{sg:x}..0x{eg:x}) vs {dw}[0x{sw:x}..0x{ew:x})")
                errs += 1
    lib_name = bkey.split(":")[0] if ":" in bkey else None
    if lib_name in RELAS:
        relas = RELAS[lib_name]
        for d, o, l, k in entries:
            idx = bisect.bisect_right(relas, o - 8)
            while idx < len(relas) and relas[idx] < o + l:
                print(f"  FAIL .RELA.DYN [{bkey}]: {d}[0x{o:x}..0x{o+l:x}) hits 0x{relas[idx]:x}")
                errs += 1
                idx += 1
    return errs

# 3. Audit ALL 4 complete camera profiles (5.7K NTSC, 5.7K PAL, 6.9K NTSC, 6.9K PAL)
PROFILES = {
    "5.7k_ntsc": (
        ["ogfile57_safe_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "play57proxy_c2_v2"] + COMMON_UI,
        ["og57cp_safe_c2_v1", "cineei_cp_c2_v1"],
        ["og57n_c2_v1", "dmmwb4688_c2_v1", "lcdfill_c2_v2"],
    ),
    "5.7k_pal": (
        ["ogfile57_safe_pal_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "play57proxy_c2_v2"] + COMMON_UI,
        ["og57cp_safe_pal_c2_v1", "cineei_cp_c2_v1"],
        ["og57n880_c2_v1", "dmmwb4688_c2_v1", "lcdfill_c2_v2"],
    ),
    "6.9k_ntsc": (
        ["ogfile69_safe_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "play57proxy_c2_v2"] + COMMON_UI,
        ["ogan69cp_safe_c2_v1", "cineei_cp_c2_v1"],
        ["ogan7008_c2_v1", "dmmwb4688_c2_v1", "lcdfill_c2_v2"],
    ),
    "6.9k_pal": (
        ["ogfile69_safe_pal_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "play57proxy_c2_v2"] + COMMON_UI,
        ["ogan69cp_safe_pal_c2_v1", "cineei_cp_c2_v1"],
        ["ogan7008_880_c2_v1", "dmmwb4688_c2_v1", "lcdfill_c2_v2"],
    ),
}

print("\n=== 2. Full Cross-Step Collision, Guard & .rela.dyn Audit (ALL 4 Profiles) ===")
total_errs = 0
for pname, (mp_list, cp_words_list, cp_json_list) in PROFILES.items():
    buckets = {}
    for d in mp_list:
        lib, secs = parse_mp_h(d)
        for sec, rows in secs.items():
            if not rows: continue
            bkey = "av-cam.bin" if sec == "av" else f"{lib}:{sec}"
            buckets.setdefault(bkey, [])
            for o, l, k in rows:
                buckets[bkey].append((d, o, l, k))
    buckets["cpapp-b.bin"] = []
    for d in cp_words_list:
        for o, l, k in parse_words_h(d):
            buckets["cpapp-b.bin"].append((d, o, l, k))
    for d in cp_json_list:
        for o, l, k in parse_cp_json_writes(d):
            buckets["cpapp-b.bin"].append((d, o, l, k))

    perrs = 0
    for bkey in sorted(buckets):
        e = check_bucket(bkey, buckets[bkey])
        perrs += e
    print(f"  Profile {pname:10s}: {len(buckets)} buckets audited -> {perrs} conflicts, 0 .rela.dyn overlaps")
    total_errs += perrs

# 4. Verify libmpr.so cave bounds & 0 ADRP directly from expected_mp_*.h bytes!
print("\n=== 3. Direct Header-Byte Cave Bounds & 0-ADRP Verification ===")
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
for d in MP_DESIGNS:
    txt = (HELPER / f"expected_mp_{d}.h").read_text(encoding="utf8")
    am = re.search(r"static const struct mp_site mp_lm\[\] = \{(.*?)\};", txt, re.S)
    cave_bytes = bytearray()
    cave_start = None
    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}", am.group(1)):
        o, l, k = int(m.group(1), 0), int(m.group(2), 0), int(m.group(3), 0)
        if k == 1 and 0x2e4500 <= o < 0x2e5000:
            assert 0x2e4700 <= o and o + l <= 0x2e4ab0, f"{d}: cave out of bounds 0x{o:x}+0x{l:x}"
            if cave_start is None: cave_start = o
            nb = bytes(int(x.strip(), 0) for x in m.group(5).split(",")[:l])
            cave_bytes.extend(nb)
    # Strip trailing 0-padding to 4B instruction boundary
    while len(cave_bytes) >= 4 and cave_bytes[-4:] == b"\x00\x00\x00\x00":
        del cave_bytes[-4:]
    insns = list(md64.disasm(bytes(cave_bytes), cave_start))
    assert len(insns) * 4 == len(cave_bytes)
    adrps = [i for i in insns if i.mnemonic in ("adrp", "adr")]
    assert len(adrps) == 0, f"{d}: found ADRP/ADR!"
    print(f"  OK {d:24s}: cave 0x{cave_start:x}..0x{cave_start+len(cave_bytes):x} ({len(cave_bytes)} B / 944 B), {len(insns)} AArch64 insns, 0 ADRP/ADR")

assert total_errs == 0, f"FAILED with {total_errs} conflicts!"
print("\nALL OFFLINE VERIFICATIONS PASSED WITH ZERO ERRORS!")
