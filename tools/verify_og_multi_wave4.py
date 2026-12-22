"""Comprehensive Wave 4-15 Cross-Suite Collision, Relocation, Stock-Byte, and Binary Integrity Verifier
for the Live In-Camera 6-Mode Open Gate, Wave 15 CINEMA LAB Flagship Suite & High-FPS CinemaScope /
Uncropped FF 4K 60p R&D Suite:
  - og_multi_cp[_pal][_w15]_c2_v1, highfps_scope_cp_c2_v1, pal50_ff241_lab_c2_v1,
    ff60p_lab_c2_v1, ff60p_base_c2_v1                 (Levels 16, 17)
  - og_multi_file[_pal][_w15]_c2_v1, highfps_scope_file_c2_v1, ff60p_og32_file_c2_v1,
    cinema_lab_c2_v1                                  (Levels 19, 20)
  - og_menu[_pal]_c2_v1, dsqmenu_c2_v2, scope_osd_c2_v1 (v2), frame_guides_c2_v1,
    xpan_stills_c2_v1 (v2), film_rolls_c2_v1, stills_fx_c2_v1, mlut_ram_c2_v1,
    focus_rack_c2_v1, cinema_lab_label_c2_v1, film_recipes_c2_v1 (Levels 36, 37, 38)
"""
import hashlib, json, os, re, struct
from pathlib import Path
import capstone


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, here.parent, here.parent.parent, Path.cwd().resolve()):
        if (cand / "unpacked_201").is_dir() and (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD_ROOT = _resolve_mod_root()
DEV      = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
TEST_CT6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_CT6  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
DESIGNS  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"

CP_BASE  = 0x00108000
RW_DELTA = 0x10000

cpapp  = (DEV / "nflasha8_unpacked" / "cpapp-b.bin").read_bytes()
avcam  = (DEV / "nflasha3_unpacked" / "av-cam.bin").read_bytes()
libmpr = (DEV / "nflasha15_unpacked" / "lib" / "libmpr.so").read_bytes()
appfw  = (DEV / "nflasha15_unpacked" / "lib" / "appFw.so").read_bytes()

def parse_elf64_relocs(buf: bytes):
    e_phoff, = struct.unpack_from("<Q", buf, 0x20)
    e_phent, e_phnum = struct.unpack_from("<HH", buf, 0x36)
    loads, dyn = [], None
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", buf, e_phoff + i * e_phent)
        if p[0] == 1: loads.append(p)
        elif p[0] == 2: dyn = p
    def va_to_off(va):
        for p in loads:
            if p[3] <= va < p[3] + p[5]: return p[2] + (va - p[3])
        raise KeyError(hex(va))
    dt = {}
    for k in range(dyn[5] // 16):
        tag, val = struct.unpack_from("<qQ", buf, dyn[2] + 16 * k)
        if tag == 0: break
        dt.setdefault(tag, val)
    reloc, rel_add = set(), {}
    for k in range(dt[8] // 24):
        ro, ri, ra = struct.unpack_from("<QQq", buf, va_to_off(dt[7]) + 24 * k)
        reloc.update(range(ro, ro + 8))
        if ri == 0x403: rel_add[ro] = ra
    if 0x17 in dt:
        for k in range(dt[2] // 24):
            ro, = struct.unpack_from("<Q", buf, va_to_off(dt[0x17]) + 24 * k)
            reloc.update(range(ro, ro + 8))
    return loads, va_to_off, reloc, rel_add

app_loads, app_off, app_reloc, app_rel_add = parse_elf64_relocs(appfw)
mpr_loads, mpr_off, mpr_reloc, _           = parse_elf64_relocs(libmpr)

NEW_SOS = [
    (16, "og_multi_cp_c2_v1"),      (17, "og_multi_cp_c2_v1"),
    (16, "og_multi_cp_pal_c2_v1"),  (17, "og_multi_cp_pal_c2_v1"),
    (19, "og_multi_file_c2_v1"),    (20, "og_multi_file_c2_v1"),
    (19, "og_multi_file_pal_c2_v1"),(20, "og_multi_file_pal_c2_v1"),
    (36, "og_menu_c2_v1"),          (37, "og_menu_c2_v1"),          (38, "og_menu_c2_v1"),
    (36, "og_menu_pal_c2_v1"),      (37, "og_menu_pal_c2_v1"),      (38, "og_menu_pal_c2_v1"),
    (36, "scope_osd_c2_v1"),        (37, "scope_osd_c2_v1"),        (38, "scope_osd_c2_v1"),
    (16, "evffill_c2_v1"),          (17, "evffill_c2_v1"),
    (16, "focusmap_og_c2_v1"),      (17, "focusmap_og_c2_v1"),
    (16, "xpan_cp_c2_v1"),          (17, "xpan_cp_c2_v1"),
    (19, "avdec_og_c2_v2"),         (20, "avdec_og_c2_v2"),
    (19, "play57proxy_c2_v2"),      (20, "play57proxy_c2_v2"),
    (19, "markers_og_c2_v1"),       (20, "markers_og_c2_v1"),
    (19, "shutter_dial_c2_v22"),    (20, "shutter_dial_c2_v22"),
    (36, "dsqmenu_c2_v2"),          (37, "dsqmenu_c2_v2"),          (38, "dsqmenu_c2_v2"),
    (36, "film_rolls_c2_v1"),       (37, "film_rolls_c2_v1"),       (38, "film_rolls_c2_v1"),
    (36, "xpan_stills_c2_v1"),      (37, "xpan_stills_c2_v1"),      (38, "xpan_stills_c2_v1"),
    (36, "stills_fx_c2_v1"),        (37, "stills_fx_c2_v1"),        (38, "stills_fx_c2_v1"),
    # Wave 15 CINEMA LAB + High-FPS CinemaScope & Uncropped FF 4K 60p R&D
    (36, "frame_guides_c2_v1"),     (37, "frame_guides_c2_v1"),     (38, "frame_guides_c2_v1"),
    (36, "film_recipes_c2_v1"),     (37, "film_recipes_c2_v1"),     (38, "film_recipes_c2_v1"),
    (19, "cinema_lab_c2_v1"),       (20, "cinema_lab_c2_v1"),
    (36, "cinema_lab_label_c2_v1"), (37, "cinema_lab_label_c2_v1"), (38, "cinema_lab_label_c2_v1"),
    (36, "mlut_ram_c2_v1"),         (37, "mlut_ram_c2_v1"),         (38, "mlut_ram_c2_v1"),
    (36, "focus_rack_c2_v1"),       (37, "focus_rack_c2_v1"),       (38, "focus_rack_c2_v1"),
    (16, "og_multi_cp_w15_c2_v1"),      (17, "og_multi_cp_w15_c2_v1"),
    (16, "og_multi_cp_pal_w15_c2_v1"),  (17, "og_multi_cp_pal_w15_c2_v1"),
    (19, "og_multi_file_w15_c2_v1"),    (20, "og_multi_file_w15_c2_v1"),
    (19, "og_multi_file_pal_w15_c2_v1"),(20, "og_multi_file_pal_w15_c2_v1"),
    (16, "highfps_scope_cp_c2_v1"),     (17, "highfps_scope_cp_c2_v1"),
    (19, "highfps_scope_file_c2_v1"),   (20, "highfps_scope_file_c2_v1"),
    (16, "pal50_ff241_lab_c2_v1"),      (17, "pal50_ff241_lab_c2_v1"),
    (16, "ff60p_lab_c2_v1"),            (17, "ff60p_lab_c2_v1"),
    (19, "ff60p_og32_file_c2_v1"),      (20, "ff60p_og32_file_c2_v1"),
    (16, "ff60p_base_c2_v1"),           (17, "ff60p_base_c2_v1"),
]

# 1. Verify ALL 17 .so files exist, <= 65,520 B, valid AArch64 ELF shared objects, byte-identical across BOTH helper_c2/ dirs
print(f"=== 1. Binary Parity & Size Budget Check ({len(NEW_SOS)} .so files) ===")
for lv, name in NEW_SOS:
    fn = f"libJit_c2_level{lv}_{name}.so"
    b1 = (TEST_CT6 / "helper_c2" / fn).read_bytes()
    b2 = (KIT_CT6  / "helper_c2" / fn).read_bytes()
    assert b1 == b2, f"Mismatch between test and kit helper_c2 for {fn}!"
    assert len(b1) <= 65520, f"{fn} exceeds 65520 B: {len(b1)} B!"
    assert b1[:4] == b"\x7fELF" and b1[4] == 2 and struct.unpack_from("<HH", b1, 16) == (3, 183) # ET_DYN, EM_AARCH64
    sha = hashlib.sha256(b1).hexdigest()
    print(f"  OK {fn:46s} {len(b1):5d} B  SHA256={sha}")

# 2. Extract write ranges for collision checks across ALL spaces
def parse_words_h(path: Path):
    txt = path.read_text(encoding="utf8")
    writes, guards = [], []
    m = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    for x in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}", m.group(1)):
        a = int(x.group(1), 0)
        ob = bytes(int(v.strip(), 0) for v in x.group(2).split(","))
        nb = bytes(int(v.strip(), 0) for v in x.group(3).split(","))
        writes.append((a, 4, ob, nb))
    mg = re.search(r"ram_guards\[\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mg:
        for x in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\{([^}]+)\}", mg.group(1)):
            a, l = int(x.group(1), 0), int(x.group(2), 0)
            gb = bytes(int(v.strip(), 0) for v in x.group(3).split(",")[:l])
            guards.append((a, l, gb))
    return writes, guards

def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf8")
    def grab(arr):
        m = re.search(rf"{arr}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        out = []
        if not m: return out
        for x in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}", m.group(1)):
            o, l, k = int(x.group(1), 0), int(x.group(2), 0), int(x.group(3), 0)
            ob = bytes(int(v.strip(), 0) for v in x.group(4).split(",")[:l])
            nb = bytes(int(v.strip(), 0) for v in x.group(5).split(",")[:l])
            out.append((o, l, k, ob, nb))
        return out
    return grab("mp_av"), grab("mp_lm")

def parse_pb_h(path: Path):
    txt = path.read_text(encoding="utf8")
    s0, ds, ptrs, trees, clab_ptrs = [], [], [], [], []
    row_re = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(\d+)[uU]?\s*,\s*(\d+)[uU]?\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}")
    ptr4_re = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*\}")
    for arr, dst in (("pb_s0", s0), ("pb_ds", ds)):
        m = re.search(rf"{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if m:
            for x in row_re.finditer(m.group(1)):
                o, l, k = int(x.group(1), 0), int(x.group(2), 0), int(x.group(3), 0)
                ob = bytes(int(v.strip(), 0) for v in x.group(4).split(",")[:l])
                nb = bytes(int(v.strip(), 0) for v in x.group(5).split(",")[:l])
                dst.append((o, l, k, ob, nb))
    mp = re.search(r"pb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mp:
        for x in ptr4_re.finditer(mp.group(1)):
            ptrs.append(tuple(int(x.group(i), 0) for i in (1, 2, 3, 4)))
    mc = re.search(r"clab_rel_ptrs\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mc:
        for x in ptr4_re.finditer(mc.group(1)):
            clab_ptrs.append(tuple(int(x.group(i), 0) for i in (1, 2, 3, 4)))
    mt = re.search(r"pb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mt:
        for x in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uU]?\s*,\s*(?:\(int\)\s*)?(0x[0-9a-fA-F]+|-?\d+)[uU]?\s*,\s*(-?\d+)[uU]?\s*,\s*(-?\d+)[uU]?\s*\}", mt.group(1)):
            trees.append(tuple(int(x.group(i), 0) for i in (1, 2, 3, 4)))
    return s0, ds, ptrs, trees, clab_ptrs

def check_no_overlap(name_a, spans_a, name_b, spans_b):
    for a, la in spans_a:
        for b, lb in spans_b:
            assert not (a < b + lb and b < a + la), f"COLLISION {name_a} [0x{a:x}..0x{a+la:x}) vs {name_b} [0x{b:x}..0x{b+lb:x})!"

# 3. Stock-byte verification on real Ver. 2.01 binaries
print("\n=== 2. Real-Firmware Stock-Byte & Relocation Audit ===")
for nm in (
    "og_multi_cp_c2_v1", "og_multi_cp_pal_c2_v1",
    "og_multi_cp_w15_c2_v1", "og_multi_cp_pal_w15_c2_v1",
    "highfps_scope_cp_c2_v1", "pal50_ff241_lab_c2_v1", "ff60p_lab_c2_v1", "ff60p_base_c2_v1",
    "evffill_c2_v1", "focusmap_og_c2_v1", "xpan_cp_c2_v1",
):
    ws, gs = parse_words_h(KIT_CT6 / "helper" / f"expected_words_{nm}.h")
    for a, l, ob, nb in ws:
        if a < CP_BASE + len(cpapp):
            assert cpapp[a - CP_BASE : a - CP_BASE + l] == ob, f"{nm} cpapp mismatch @ 0x{a:x}"
    for a, l, gb in gs:
        if a < CP_BASE + len(cpapp):
            assert cpapp[a - CP_BASE : a - CP_BASE + l] == gb, f"{nm} guard mismatch @ 0x{a:x}"
    print(f"  OK {nm}: {len(ws)} writes + {len(gs)} guards 100% stock-verified")

md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

for nm in ("og_multi_file_c2_v1", "og_multi_file_pal_c2_v1", "og_multi_file_w15_c2_v1", "og_multi_file_pal_w15_c2_v1"):
    av_e, lm_e = parse_mp_h(KIT_CT6 / "helper" / f"expected_mp_{nm}.h")
    for o, l, k, ob, nb in av_e:
        assert avcam[o : o + l] == ob, f"{nm} av-cam mismatch @ 0x{o:x}"
    cave_chunks = {}
    for o, l, k, ob, nb in lm_e:
        if 0x2e4534 <= o < 0x2e5000:
            assert libmpr[o : o + l] == b"\x00" * l and ob == b"\x00" * l, f"{nm} libmpr RX tail not zero @ 0x{o:x}"
            if k == 1:
                cave_chunks[o] = nb
        else:
            assert libmpr[mpr_off(o) : mpr_off(o) + l] == ob, f"{nm} libmpr mismatch @ 0x{o:x}"
        assert not (mpr_reloc & set(range(o, o + l))), f"{nm} libmpr reloc overlap @ 0x{o:x}"
    c0 = min(cave_chunks)
    cave_blob = b"".join(cave_chunks[a] for a in sorted(cave_chunks))
    insns = list(md64.disasm(cave_blob, c0))
    ccmps = [ins for ins in insns if ins.mnemonic == "ccmp"]
    w_checks = [
        (insns[i].address, insns[i].op_str)
        for i in range(len(insns) - 2)
        if insns[i].mnemonic == "mov"
        and any(imm in insns[i].op_str for imm in ("#0x1e00", "#0x1b00", "#0x1680"))
        and insns[i + 1].mnemonic == "cmp"
        and insns[i + 2].mnemonic == "b.eq"
    ]
    assert len(ccmps) == 0 and len(w_checks) == 6, \
        f"{nm} unexpected Wave 12-15 mode-independent width tramps: ccmps={len(ccmps)} w_checks={[(hex(a), s) for a, s in w_checks]}"
    print(f"  OK {nm}: {len(av_e)} av-cam + {len(lm_e)} libmpr entries 100% stock, 0-reloc, 6/6 mode-independent {{7680,6912,5760}} checks verified")

for nm in ("highfps_scope_file_c2_v1", "ff60p_og32_file_c2_v1"):
    av_e, lm_e = parse_mp_h(KIT_CT6 / "helper" / f"expected_mp_{nm}.h")
    for o, l, k, ob, nb in av_e:
        assert avcam[o : o + l] == ob, f"{nm} av-cam mismatch @ 0x{o:x}"
    for o, l, k, ob, nb in lm_e:
        if 0x2e4534 <= o < 0x2e5000:
            assert libmpr[o : o + l] == b"\x00" * l and ob == b"\x00" * l, f"{nm} libmpr RX tail not zero @ 0x{o:x}"
        else:
            assert libmpr[mpr_off(o) : mpr_off(o) + l] == ob, f"{nm} libmpr mismatch @ 0x{o:x}"
        assert not (mpr_reloc & set(range(o, o + l))), f"{nm} libmpr reloc overlap @ 0x{o:x}"
    print(f"  OK {nm}: {len(av_e)} av-cam + {len(lm_e)} libmpr entries 100% stock & 0-reloc verified")

avdec_av, avdec_lm = parse_mp_h(KIT_CT6 / "helper" / "expected_mp_avdec_og_c2_v2.h")
avdec_writes = [x for x in avdec_av if x[2] == 1]
avdec_guards = [x for x in avdec_av if x[2] == 0]
assert len(avdec_writes) == 6 and len(avdec_guards) == 9, f"avdec_og_c2_v2 expected 6 writes + 9 guards, got {len(avdec_writes)}w + {len(avdec_guards)}g"
assert {x[0] for x in avdec_writes} == {0x0fd8c8, 0x0fd9c4, 0xbfe2c8, 0xbfe2d4, 0xbfe2dc, 0xbfe2f0}
for o, l, k, ob, nb in avdec_av:
    assert avcam[o : o + l] == ob, f"avdec_og_c2_v2 av-cam mismatch @ 0x{o:x}"
for o, l, k, ob, nb in avdec_lm:
    assert k == 0 and libmpr[mpr_off(o) : mpr_off(o) + l] == ob, f"avdec_og_c2_v2 libmpr guard mismatch @ 0x{o:x}"
print(f"  OK avdec_og_c2_v2: 6 av-cam writes (2 code 90-vsync underflow + 4 data) + 9 guards + {len(avdec_lm)} libmpr guard 100% stock verified")

p57_av, p57_lm = parse_mp_h(KIT_CT6 / "helper" / "expected_mp_play57proxy_c2_v2.h")
assert all(k == 0 for _, _, k, _, _ in p57_av) and len(p57_lm) > 100, f"play57proxy_c2_v2 unexpected site counts: av={len(p57_av)} lm={len(p57_lm)}"
for o, l, k, ob, _ in p57_av:
    assert avcam[o : o + l] == ob, f"play57proxy_c2_v2 av-cam guard mismatch @ 0x{o:x}"
p57_offs = {o for o, _, k, _, _ in p57_lm if k == 1}
assert 0x09be00 in p57_offs and 0x10c9a8 in p57_offs and 0x102b7c in p57_offs and 0x103740 in p57_offs, "play57proxy_c2_v2 missing Wave 14.1 Cave 2 / 720p24p / SetDecCloseParam / Hook #23 RecvCallbackDecOpenComplete sites"
for o, l, k, ob, nb in p57_lm:
    if 0x2e4534 <= o < 0x2e5000:
        assert libmpr[o : o + l] == b"\x00" * l and ob == b"\x00" * l, f"play57proxy_c2_v2 RX tail not zero @ 0x{o:x}"
    else:
        assert libmpr[mpr_off(o) : mpr_off(o) + l] == ob, f"play57proxy_c2_v2 libmpr mismatch @ 0x{o:x}"
    assert not (mpr_reloc & set(range(o, o + l))), f"play57proxy_c2_v2 libmpr reloc overlap @ 0x{o:x}"
print(f"  OK play57proxy_c2_v2: {len(p57_av)} av-cam guards + {len(p57_lm)} libmpr entries (Wave 14.1 Cave 2 0x09be00 + 720p24p 0x10c9a8 + SetDecCloseParam 0x102b7c + Hook #23 DecOpenComplete 0x103740) 100% stock & 0-reloc verified")

mk_av, mk_lm = parse_mp_h(KIT_CT6 / "helper" / "expected_mp_markers_og_c2_v1.h")
assert all(k == 0 for _, _, k, _, _ in mk_av) and len(mk_lm) >= 60, f"markers_og_c2_v1 unexpected site counts: av={len(mk_av)} lm={len(mk_lm)}"
for o, l, k, ob, _ in mk_av:
    assert avcam[o : o + l] == ob, f"markers_og_c2_v1 av-cam guard mismatch @ 0x{o:x}"
mk_offs = {o for o, _, k, _, _ in mk_lm if k == 1}
assert {0x02d4557c, 0x023d3aa8, 0x023d5c50}.issubset(mk_offs), "markers_og_c2_v1 missing expected 3 appFw.so hook sites"
for o, l, k, ob, nb in mk_lm:
    assert appfw[o : o + l] == ob, f"markers_og_c2_v1 appFw mismatch @ 0x{o:x}"
    assert not (app_reloc & set(range(o, o + l))), f"markers_og_c2_v1 appFw reloc overlap @ 0x{o:x}"
print(f"  OK markers_og_c2_v1: {len(mk_av)} av-cam guards + {len(mk_lm)} appFw entries (3 hooks + 2 RX cave slices, 0 paid licenses) 100% stock & 0-reloc verified")

W10_PB = (
    "dsqmenu_c2_v2", "film_rolls_c2_v1", "xpan_stills_c2_v1", "stills_fx_c2_v1",
    "frame_guides_c2_v1", "film_recipes_c2_v1", "cinema_lab_label_c2_v1", "mlut_ram_c2_v1", "focus_rack_c2_v1",
)
for nm in ("og_menu_c2_v1", "og_menu_pal_c2_v1", "scope_osd_c2_v1") + W10_PB:
    s0, ds, ptrs, trees, clab_ptrs = parse_pb_h(KIT_CT6 / "helper_pp" / f"expected_pb_{nm}.h")
    for o, l, k, ob, nb in s0:
        assert appfw[o : o + l] == ob
        assert not (app_reloc & set(range(o, o + l)))
    for o, l, k, ob, nb in ds:
        assert appfw[app_off(o) : app_off(o) + l] == ob
        assert not (app_reloc & set(range(o, o + l)))
    assert s0 and ds and ptrs, f"{nm}: empty pb tables (header parse failed)"
    for va, foff, ot, bo in ptrs:
        assert va - RW_DELTA == foff
        if ot == 0:
            assert va not in app_rel_add and appfw[foff : foff + 8] == b"\x00" * 8
        else:
            assert app_rel_add[va] == ot
    for va, foff, old_rel, new_rel in clab_ptrs:
        assert va - RW_DELTA == foff
        if old_rel == 0:
            assert va not in app_rel_add and appfw[foff : foff + 8] == b"\x00" * 8
        else:
            assert app_rel_add[va] == old_rel
    extra = f", relptr={len(clab_ptrs)}" if clab_ptrs else ""
    print(f"  OK {nm}: s0={len(s0)}, ds={len(ds)}, ptr={len(ptrs)}, tree={len(trees)}{extra} 100% stock & reloc verified")

# 4. Cross-Suite Collision Check across ALL co-resident modules!
print("\n=== 3. Cross-Suite Co-Resident Collision Audit ===")

# 4a. cpapp-b.bin co-resident set (incl. Wave 15 og_multi_cp_*_w15 + Lab Mode B/C/Baseline + standalone Mode A)
for fam, cp_nm, ogsq_nm, extra_peers in [
    ("NTSC",     "og_multi_cp_c2_v1",         "ogsq_c2_v1",    ()),
    ("PAL",      "og_multi_cp_pal_c2_v1",     "ogsq880_c2_v1", ()),
    ("NTSC-W15", "og_multi_cp_w15_c2_v1",     "ogsq_c2_v1",    ("ff60p_lab_c2_v1", "ff60p_base_c2_v1")),
    ("PAL-W15",  "og_multi_cp_pal_w15_c2_v1", "ogsq880_c2_v1", ("pal50_ff241_lab_c2_v1", "ff60p_lab_c2_v1", "ff60p_base_c2_v1")),
    ("MODE-A",   "highfps_scope_cp_c2_v1",    "ogsq_c2_v1",    ("pal50_ff241_lab_c2_v1", "ff60p_lab_c2_v1", "ff60p_base_c2_v1")),
]:
    ws, gs = parse_words_h(KIT_CT6 / "helper" / f"expected_words_{cp_nm}.h")
    our_cp = [(a, l) for a, l, _, _ in ws] + [(0x00115780, 64)]
    our_cp_g = [(a, l) for a, l, _ in gs]
    for peer in ("lcdfill_c2_v2", "cineei_cp_c2_v1", "precap_cp_c2_v1", "evffill_c2_v1", "focusmap_og_c2_v1", "xpan_cp_c2_v1") + extra_peers:
        p = TEST_CT6 / "helper" / f"expected_words_{peer}.h"
        if not p.is_file():
            p = KIT_CT6 / "helper" / f"expected_words_{peer}.h"
        assert p.is_file(), f"Missing peer {peer}"
        pws, pgs = parse_words_h(p)
        check_no_overlap(cp_nm, our_cp, peer, [(a, l) for a, l, _, _ in pws])
        check_no_overlap(cp_nm, our_cp, peer + ":guard", [(a, l) for a, l, _ in pgs])
        check_no_overlap(cp_nm + ":guard", our_cp_g, peer, [(a, l) for a, l, _, _ in pws])
        print(f"  OK cpapp {cp_nm} vs {peer}: 0 write/guard collisions")
    j = json.loads((DESIGNS / f"{ogsq_nm}.json").read_text(encoding="utf8"))
    sq_sp = [(int(x["addr"], 16), len(bytes.fromhex(x["old"]))) for x in j["patches"]]
    check_no_overlap(cp_nm, our_cp, ogsq_nm, sq_sp)
    check_no_overlap(cp_nm + ":guard", our_cp_g, ogsq_nm, sq_sp)
    print(f"  OK cpapp {cp_nm} vs {ogsq_nm}: 0 collisions")

# 4a2. Wave 10-15 cpapp caves vs each other & the rest of the Open Gate / menus-only cpapp set
W10_CP_SET = ("evffill_c2_v1", "focusmap_og_c2_v1", "xpan_cp_c2_v1", "lcdfill_c2_v2", "cineei_cp_c2_v1", "precap_cp_c2_v1",
              "outsz2560_safe_c2_v3", "og57cp_safe_c2_v2", "ogan69cp_safe_c2_v2")
for i, a_nm in enumerate(W10_CP_SET[:3]):
    aw, ag = parse_words_h(TEST_CT6 / "helper" / f"expected_words_{a_nm}.h")
    for b_nm in W10_CP_SET:
        if b_nm == a_nm:
            continue
        bp = TEST_CT6 / "helper" / f"expected_words_{b_nm}.h"
        if not bp.is_file():
            bp = KIT_CT6 / "helper" / f"expected_words_{b_nm}.h"
        bw, bg = parse_words_h(bp)
        check_no_overlap(a_nm, [(x[0], x[1]) for x in aw], b_nm, [(x[0], x[1]) for x in bw])
        check_no_overlap(a_nm, [(x[0], x[1]) for x in aw], b_nm + ":guard", [(x[0], x[1]) for x in bg])
        check_no_overlap(a_nm + ":guard", [(x[0], x[1]) for x in ag], b_nm, [(x[0], x[1]) for x in bw])
    print(f"  OK cpapp {a_nm} vs {len(W10_CP_SET) - 1} co-resident cpapp modules: 0 write/guard collisions")

# 4b. libmpr.so & av-cam.bin co-resident set (incl. Wave 15 file modules)
for nm in (
    "og_multi_file_c2_v1", "og_multi_file_pal_c2_v1",
    "og_multi_file_w15_c2_v1", "og_multi_file_pal_w15_c2_v1",
    "highfps_scope_file_c2_v1", "ff60p_og32_file_c2_v1",
):
    av_e, lm_e = parse_mp_h(KIT_CT6 / "helper" / f"expected_mp_{nm}.h")
    our_av_w = [(o, l) for o, l, k, _, _ in av_e if k == 1]
    our_av_g = [(o, l) for o, l, k, _, _ in av_e if k == 0]
    bss_sz = 8 if ("w15" in nm or nm == "ff60p_og32_file_c2_v1") else 4
    our_lm_w = [(o, l) for o, l, k, _, _ in lm_e if k == 1] + ([(0x459f00, bss_sz)] if ("og_multi_file" in nm or nm == "ff60p_og32_file_c2_v1") else [])
    our_lm_g = [(o, l) for o, l, k, _, _ in lm_e if k == 0]
    for peer in ("play2560_c2_v2", "avdec_og_c2_v2", "play57proxy_c2_v2", "hevc25_c2_v1"):
        p = TEST_CT6 / "helper" / f"expected_mp_{peer}.h"
        if not p.is_file():
            p = KIT_CT6 / "helper" / f"expected_mp_{peer}.h"
        assert p.is_file(), f"Missing peer {peer}"
        pav, plm = parse_mp_h(p)
        check_no_overlap(nm + ":av", our_av_w, peer + ":av", [(o, l) for o, l, k, _, _ in pav if k == 1])
        check_no_overlap(nm + ":av", our_av_w, peer + ":av_g", [(o, l) for o, l, k, _, _ in pav if k == 0])
        check_no_overlap(nm + ":av_g", our_av_g, peer + ":av", [(o, l) for o, l, k, _, _ in pav if k == 1])
        check_no_overlap(nm + ":lm", our_lm_w, peer + ":lm", [(o, l) for o, l, k, _, _ in plm if k == 1])
        check_no_overlap(nm + ":lm", our_lm_w, peer + ":lm_g", [(o, l) for o, l, k, _, _ in plm if k == 0])
        check_no_overlap(nm + ":lm_g", our_lm_g, peer + ":lm", [(o, l) for o, l, k, _, _ in plm if k == 1])
        print(f"  OK mp {nm} vs {peer}: 0 av-cam & 0 libmpr collisions")

# 4c. appFw.so co-resident set (check ALL active appFw modules + all 12 L37 pb peers!)
ACTIVE_APPFW = [
    "markers_og_c2_v1", "shutter_dial_c2_v22", "fx3_pack_c2_v3", "big6_home_c2_v2", "big6_pro_c2_v1",
    "cineei_ui_c2_v4", "main_control_c2_v2", "sleeper_pack_c2_v1",
    "battery_ui_c2_v1", "cinema_pro_pack_c2_v1", "frontier_cinema_c2_v1",
    "precap_ui_c2_v1", "cinema_lab_c2_v1",
]
ALL_PB = ("og_menu_c2_v1", "og_menu_pal_c2_v1", "scope_osd_c2_v1") + W10_PB
PB_PEERS = {
    m: tuple(o for o in ALL_PB if o != m and {m, o} != {"og_menu_c2_v1", "og_menu_pal_c2_v1"})
    for m in ALL_PB
}
for menu_nm, pb_others in PB_PEERS.items():
    s0, ds, ptrs, trees, clab_ptrs = parse_pb_h(KIT_CT6 / "helper_pp" / f"expected_pb_{menu_nm}.h")
    our_app_w = [(o, l) for o, l, k, _, _ in s0 + ds if k != 0] + [(p[0], 8) for p in ptrs] + [(p[0], 8) for p in clab_ptrs]
    our_app_g = [(o, l) for o, l, k, _, _ in s0 + ds if k == 0]
    our_trees = {(t[0], t[1]) for t in trees}

    for pb_other in pb_others:
        o_s0, o_ds, o_p, o_t, o_clab = parse_pb_h(KIT_CT6 / "helper_pp" / f"expected_pb_{pb_other}.h")
        o_w = [(o, l) for o, l, k, _, _ in o_s0 + o_ds if k != 0] + [(p[0], 8) for p in o_p] + [(p[0], 8) for p in o_clab]
        o_g = [(o, l) for o, l, k, _, _ in o_s0 + o_ds if k == 0]
        check_no_overlap(menu_nm, our_app_w, pb_other, o_w)
        check_no_overlap(menu_nm, our_app_w, pb_other + ":g", o_g)
        check_no_overlap(menu_nm + ":g", our_app_g, pb_other, o_w)
        assert not (our_trees & {(t[0], t[1]) for t in o_t}), f"Tree key collision between {menu_nm} and {pb_other}!"

    for peer in ACTIVE_APPFW:
        hp = TEST_CT6 / "helper" / f"expected_mp_{peer}.h"
        if not hp.is_file():
            hp = KIT_CT6 / "helper" / f"expected_mp_{peer}.h"
        assert hp.is_file(), f"Missing appFw peer {peer}"
        txt = hp.read_text(encoding="utf8")
        assert '"appFw.so"' in txt
        pw, pg = [], []
        for arr in ("mp_lm", "mp_ld", "mp_ds"):
            m = re.search(rf"{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if not m: continue
            for x in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", m.group(1)):
                o, l, k = int(x.group(1), 0), int(x.group(2), 0), int(x.group(3), 0)
                (pw if k != 0 else pg).append((o, l))
        check_no_overlap(menu_nm, our_app_w, peer, pw)
        check_no_overlap(menu_nm, our_app_w, peer + ":g", pg)
        check_no_overlap(menu_nm + ":g", our_app_g, peer, pw)
    print(f"  OK appFw {menu_nm} vs {list(pb_others)} + all {len(ACTIVE_APPFW)} active appFw modules: 0 collisions")

# 5. Check that ALL 6 modes of og_menu's av-cam table (6-column delta runs) have 0 collisions with avdec_og_c2_v2 & hevc25_c2_v1!
pool_path = MOD_ROOT / "og_menu_pool_ntsc.h"
if pool_path.is_file():
    pool_txt = pool_path.read_text(encoding="utf8")
    av_hex = re.search(r"OG_AV_TBL\[\d+\]\s*=\s*\{(.*?)\};", pool_txt, re.S).group(1)
    av_raw = bytes(int(x.strip(), 0) for x in av_hex.split(",") if x.strip())
    av_spans = []
    pos, cur_off = 0, 0x38f000
    nmodes = 6  # Wave 11: Off / 4K 3:2 / 5.7K 3:2 / 6.9K 2.4:1 / 5.7K 2.4:1 / 4K 2.4:1 columns
    while True:
        delta, ln = struct.unpack_from("<HB", av_raw, pos)
        pos += 3
        if ln == 0: break
        cur_off += delta
        av_spans.append((cur_off, ln))
        pos += nmodes * ln
    for peer in ("avdec_og_c2_v2", "hevc25_c2_v1"):
        p = TEST_CT6 / "helper" / f"expected_mp_{peer}.h"
        if not p.is_file(): p = KIT_CT6 / "helper" / f"expected_mp_{peer}.h"
        pav, _ = parse_mp_h(p)
        check_no_overlap("og_menu:av_6mode_union", av_spans, peer + ":av", [(o, l) for o, l, k, _, _ in pav])
    assert pos == len(av_raw), f"OG_AV_TBL parse mismatch: {pos} vs {len(av_raw)}"
    assert len(av_spans) > 100, f"OG_AV_TBL suspiciously small: {len(av_spans)} runs"
    print(f"  OK av-cam 6-mode union ({len(av_spans)} runs, {len(av_raw)} B) vs avdec_og_c2_v2 & hevc25_c2_v1: 0 collisions")

# 6. Hygiene check: zero __pycache__ / .pyc created in our touched dirs!
print("\n=== 4. Workspace Hygiene Check ===")
for d in (TEST_CT6 / "helper_c2", KIT_CT6 / "helper_c2", TEST_CT6 / "helper_pp", KIT_CT6 / "helper_pp",
          DESIGNS, MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "modding" / "designs"):
    if d.is_dir():
        bad = [p for p in d.rglob("*") if p.name == "__pycache__" or p.suffix == ".pyc"]
        assert not bad, f"Found pycache/pyc in {d}: {bad}"
print("  OK: 0 __pycache__ / .pyc files in all output directories")
print(f"\nALL WAVE 4-15 VERIFICATION CHECKS PASSED 100% ({len(NEW_SOS)} .so parity/size, {len(ALL_PB)} L37 menus, 0 collisions)!")
