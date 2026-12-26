"""Build, host-test, and compile Wave 3 Dual-Res Auto-Safe Open Gate Encoder + Muxer (ogfile2560_safe_c2_v3 & PAL).

Wave 3 Forensic Video-Lines Fixes over v2:
  1. [HIGH] Adds missing case_id == 0u (XAVC S 4K 8-bit 4:2:0) in MP4TrackMerge!
  2. [CRITICAL] Adds sq_mode == 0u guard across SetEncOpenParam, SetEncOpenParam2, and MP4TrackMerge
     (via 0x11e3b4 `ldrh w2,[x21,#0x138]` -> `ldr w2,[x21,#0x134]` passing exact sq_mode 0/1/2 into
     unused [x1,#0x28] for BOTH sync 0x11e480 & async 0x116b7c callers!) so S&Q & Time-Lapse stay 100% stock!
  3. [HIGH] Fixes all 12 1080p 1920x1280 AVC profiles in av-cam.bin:
       - prof +0xa7 (AVC level_idc): 0x28/0x29 (Level 4.0/4.1, MaxFS=8192 < 9600!) -> 0x33 (Level 5.1, matching play2560_c2_v2!)
       - prof +0x90 (AVC aux height): 1080 -> 1280
     AND fixes all 21 4K 3840x2560 AVC profiles:
       - prof +0x90 (AVC aux height): 2160 -> 2560
     (Preserves upstream 4K 3840x2560 level_idc 0x33/0x96 so native in-camera playback via play2560_c2_v2 + avdec_og_c2_v2 stays 100% intact!)
  4. Pure register-immediate C resolver -> 0 .rodata, 0 ADRP/ADR, 0 B .data/.bss, strictly inside 0x2e4700..0x2e4ab0!
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import os, sys
import hashlib, json, struct, subprocess
from pathlib import Path
import capstone

MOD_ROOT    = _paths.MOD_ROOT
PY          = _paths.PY
LIBMPR      = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
AVCAM       = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"
DESIGNS     = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"
HELPER      = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER  = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2   = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2      = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

CAVE_BASE  = 0x2e4700
CAVE_LIMIT = 0x2e4ab0

mpr  = LIBMPR.read_bytes()
av   = AVCAM.read_bytes()
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def enc_b(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03ffffff))

def fmt16(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in (b + b"\x00" * (16 - len(b))))

def parse_elf64_syms_and_check_zero_data(elf_bytes: bytes, names):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", elf_bytes, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden non-empty section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
                end = elf_bytes.index(b"\x00", str_off + st_name)
                snm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val
    return syms

# 1. Host unit-test FIRST (-O2 -Wall -Wextra -Werror)!
if not _paths.skip_host_tests():
    _test_exe = _paths.host_exe(_paths.work_dir("build_ogfile2560_safe_v3") / "test_og_height_resolver_v3.exe")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}",
         str(_paths.find_file("test_og_height_resolver_v3.c")),
         str(_paths.find_file("og_height_resolver_v3.c")),
         "-o", str(_test_exe)])
    print(run([str(_test_exe)]).strip())
else:
    print("  [SKIP] Host test_og_height_resolver_v3 skipped (A7CII_SKIP_HOST_TESTS=1)")

# 2. Collect ALL 4K + 1080p av-cam.bin writes (including AVC prof+0x90 aux height & 1080p prof+0xa7 Level 5.1!)
def collect_av_sites():
    d_hs = json.loads((DESIGNS / "ogfile2560_hs_s_c2_v2.json").read_text(encoding="utf8"))
    d_si = json.loads((DESIGNS / "ogfilesi2560_c2_v1.json").read_text(encoding="utf8"))

    writes = []
    touched_4k_profs = set()
    for src in (d_hs, d_si):
        for p in src["patches"]:
            if p.get("binary") == "av-cam.bin":
                fo = int(p["file_off"], 16)
                old_b = bytes.fromhex(p["old"])
                new_b = bytes.fromhex(p["new"])
                assert av[fo : fo + len(old_b)] == old_b
                writes.append((fo, old_b, new_b))
                if 0x3a901c <= fo < 0x3d501c:
                    touched_4k_profs.add(((fo - 0x3a901c) // 0x100) * 0x100 + 0x3a901c)

    # Fix all 21 4K AVC profiles: prof +0x90 (2160 -> 2560)
    avc4k_aux = 0
    for poff in sorted(touched_4k_profs):
        k = struct.unpack_from("<I", av, poff)[0]
        if k in (0x04, 0x18):
            assert av[poff + 0x90 : poff + 0x92] == struct.pack("<H", 2160)
            writes.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 2560)))
            avc4k_aux += 1
    assert avc4k_aux == 21, f"Expected 21 4K AVC aux writes, got {avc4k_aux}"

    # Clip-format row 2 (unused 7680x4320 -> 1920x1280, code 26)
    cf_old = struct.pack("<III", 7680, 4320, 4)
    cf_new = struct.pack("<III", 1920, 1280, 26)
    assert av[0x38f734 : 0x38f740] == cf_old
    writes.append((0x38f734, cf_old, cf_new))

    # Map av-cam.bin profiles by key (+0x20)
    prof_by_key = {}
    for poff in range(0x3a901c, 0x3d501c, 0x100):
        if poff + 0x100 > len(av): break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    # Exact 12 main 1080p descriptors (f0 in {0x04, 0x18}, f4==0, f8 in {3=25p, 5=23.98p})
    D0 = 0x39188c
    hd_count = 0
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av): break
        w, h = struct.unpack_from("<HH", av, base + 0x7e)
        if w != 1920 or h != 1080: continue
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        if f0 not in (0x04, 0x18) or f4 != 0 or f8 not in (3, 5): continue
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        poff = prof_by_key[key]
        assert av[base + 0x80 : base + 0x82] == struct.pack("<H", 1080)
        writes.append((base + 0x80, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        assert av[poff + 0x06 : poff + 0x08] == struct.pack("<H", 1080)
        writes.append((poff + 0x06, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        assert av[poff + 0x38 : poff + 0x3c] == struct.pack("<I", 1080)
        writes.append((poff + 0x38, struct.pack("<I", 1080), struct.pack("<I", 1280)))
        if f0 == 0x18:
            assert av[poff + 0x56 : poff + 0x58] == struct.pack("<H", 544)
            writes.append((poff + 0x56, struct.pack("<H", 544), struct.pack("<H", 640)))
        # Wave 3 fixes: prof +0x90 (1080 -> 1280) AND prof +0xa7 (AVC Level 4.0/4.1 -> Level 5.1 0x33!)
        assert av[poff + 0x90 : poff + 0x92] == struct.pack("<H", 1080)
        writes.append((poff + 0x90, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        lv_old = av[poff + 0xa7 : poff + 0xa8]
        assert lv_old in (b"\x28", b"\x29"), f"Unexpected 1080p AVC level @ 0x{poff+0xa7:x}: {lv_old.hex()}"
        writes.append((poff + 0xa7, lv_old, b"\x33"))
        hd_count += 1
    assert hd_count == 12, f"Expected 12 HD descriptors, got {hd_count}"

    writes.sort(key=lambda x: x[0])
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam overlap: 0x{a:x}+{len(oa)} vs 0x{b:x}"

    guards = [
        (0x38f760, av[0x38f760 : 0x38f770]),
        (0x39180c, av[0x39180c : 0x39181c]),
        (0x395844, av[0x395844 : 0x395848]),
        (0x3958d4, av[0x3958d4 : 0x3958d8]),
    ]
    all_av = [(fo, len(gb), 0, gb, b"") for fo, gb in guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in writes]
    all_av.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(all_av, all_av[1:]):
        assert a + la <= b, f"av-cam guard/write overlap at 0x{a:x} vs 0x{b:x}"

    first_pg = all_av[0][0] & ~0xfff
    last_end = (all_av[-1][0] + all_av[-1][1] + 0xfff) & ~0xfff
    print(f"Verified av-cam.bin: {len(writes)} writes (117+21 4K + 41+24 1080p) + {len(guards)} guards, span 0x{first_pg:x}+0x{last_end-first_pg:x}")
    return all_av, first_pg, last_end - first_pg

cc_cave = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-Os", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-fno-jump-tables", "-fomit-frame-pointer", "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
]
cc_so = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

ld_v3 = _paths.find_file("og_height_resolver_v3.ld")
ld_v3.write_text(f"""ENTRY(og_tramp_enc1)
libmpr_ret_enc1  = 0x0d2ccc;
libmpr_ret_enc2  = 0x0d2fac;
libmpr_ret_track = 0x21f2fc;
SECTIONS {{
    . = 0x{CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.og_tramp_enc1))
        KEEP(*(.text.og_tramp_enc2))
        KEEP(*(.text.og_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

res_o = (_paths.work_dir("build_ogfile2560_safe_v3") / "og_height_resolver_v3.o")
run(cc_cave + ["-c", str(_paths.find_file("og_height_resolver_v3.c")), "-o", str(res_o)])

av_entries, av_first, av_bytes = collect_av_sites()

def build_variant(design: str, family_id: int, label: str):
    tag = "ntsc" if family_id == 0 else "pal"
    tramp_o = (_paths.work_dir("build_ogfile2560_safe_v3") / f"og_libmpr_tramp_v3_{tag}.o")
    elf_f   = (_paths.work_dir("build_ogfile2560_safe_v3") / f"og_libmpr_v3_{tag}.elf")
    bin_f   = (_paths.work_dir("build_ogfile2560_safe_v3") / f"og_libmpr_v3_{tag}.bin")
    run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
         f"-DOG_BUILD_FAMILY={family_id}",
         "-c", str(_paths.find_file("og_libmpr_trampolines_v3.S")), "-o", str(tramp_o)])
    run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_v3}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
         str(tramp_o), str(res_o), "-o", str(elf_f)])
    run([str(PY), "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)])

    syms = parse_elf64_syms_and_check_zero_data(elf_f.read_bytes(), {"og_tramp_enc1", "og_tramp_enc2", "og_tramp_track"})
    assert syms["og_tramp_enc1"] == CAVE_BASE
    code = bin_f.read_bytes()
    cave = code + b"\x00" * ((-len(code)) & 15)
    assert CAVE_BASE + len(cave) <= CAVE_LIMIT, f"Cave 0x{CAVE_BASE+len(cave):x} exceeded 0x{CAVE_LIMIT:x}!"
    assert all(b == 0 for b in mpr[CAVE_BASE : CAVE_BASE + len(cave)])
    insns = list(md64.disasm(code, CAVE_BASE))
    assert len(insns) * 4 == len(code)
    for ins in insns:
        assert ins.mnemonic not in ("adrp", "adr"), f"Forbidden {ins.mnemonic} @ 0x{ins.address:x}"
    # Hard regression gate: verify og_tramp_track NEVER clobbers base pointer x1 before all [x1, #off] loads complete!
    x1_clobbered = False
    x1_loads = []
    for ins in insns:
        if ins.address < syms["og_tramp_track"]: continue
        if ins.mnemonic == "bl": break
        if "[x1," in ins.op_str or "[x1]" in ins.op_str:
            assert not x1_clobbered, f"FATAL x1 clobber before load @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
            x1_loads.append((ins.op_str.split(",")[0].strip(), ins.op_str.split("[")[1].rstrip("]")))
        if ins.mnemonic in ("ldr", "ldrh", "ldrb", "mov") and ins.op_str.split(",")[0].strip() in ("w1", "x1"):
            x1_clobbered = True
    assert x1_loads == [("w0", "x1, #0xc"), ("w2", "x1, #0x14"), ("w3", "x1, #0x28"), ("w1", "x1, #0x18")], f"Unexpected og_tramp_track loads: {x1_loads}"
    print(f"\n=== {design} ({label}): cave 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave):x} ({len(cave)} B / {CAVE_LIMIT-CAVE_BASE} B, {len(insns)} insns, 0 ADRP, x1-safe PASS, 0B .data/.bss) ===")

    # 0x11e3b4: ldrh w2, [x21, #0x138] -> ldr w2, [x21, #0x134] (sq_mode into unused [x1,#0x28]!)
    sq_pass_old = bytes.fromhex("a2724279")
    sq_pass_new = bytes.fromhex("a23641b9")
    hooks = [
        ("TrackSqModePass",  0x11e3b4, sq_pass_old, sq_pass_new),
        ("SetEncOpenParam",  0x0d2cbc, bytes.fromhex("600b4079"), enc_b(0x0d2cbc, syms["og_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0d2f9c, bytes.fromhex("600b4079"), enc_b(0x0d2f9c, syms["og_tramp_enc2"])),
        ("MP4TrackMerge",    0x21f2f8, bytes.fromhex("07840079"), enc_b(0x21f2f8, syms["og_tramp_track"])),
    ]
    for nm, va, old_b, new_b in hooks:
        assert mpr[va:va+4] == old_b, f"Stock mismatch at {nm} 0x{va:x}"
        ins = next(md64.disasm(new_b, va))
        print(f"  Site {nm:18s} 0x{va:06x}: {ins.mnemonic} {ins.op_str}")

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0d2cb0, 12, 0, mpr[0x0d2cb0:0x0d2cbc], b""),
        (0x0d2f90, 12, 0, mpr[0x0d2f90:0x0d2f9c], b""),
        (0x11e3a4, 16, 0, mpr[0x11e3a4:0x11e3b4], b""),
        (0x11e3b8, 16, 0, mpr[0x11e3b8:0x11e3c8], b""),
        (0x21f2ec, 12, 0, mpr[0x21f2ec:0x21f2f8], b""),
        (0x2cdb08,  8, 0, mpr[0x2cdb08:0x2cdb10], b""),
        (0x2cdb80,  8, 0, mpr[0x2cdb80:0x2cdb88], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, old_b, new_b in hooks:
        lm_entries.append((va, 4, 1, old_b, new_b))

    for i in range(len(lm_entries)):
        a, la, ka, _, _ = lm_entries[i]
        for j in range(i + 1, len(lm_entries)):
            b, lb, kb, _, _ = lm_entries[j]
            if ka == 0 and kb == 0: continue
            assert not (a < b + lb and b < a + la), f"lm overlap: 0x{a:x}+{la} vs 0x{b:x}+{lb}"

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    lines = [
        f"/* Generated by build_ogfile2560_safe_v3.py: {design} ({label}). */",
        f'#define MP_DESIGN "{design}"',
        '#define MP_LIB "libmpr.so"',
        "#define MP_LM_ORDERED 1",
        f"#define MP_AV_FIRST 0x{av_first:x}UL",
        f"#define MP_AV_BYTES 0x{av_bytes:x}UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for fo, ln, k, sb, cb in av_entries:
        lines.append(f"    {{ 0x{fo:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_lm[] = {")
    for va, ln, k, sb, cb in lm_entries:
        lines.append(f"    {{ 0x{va:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    lines.append("};")
    h_txt = "\n".join(lines) + "\n"
    (HELPER / f"expected_mp_{design}.h").write_text(h_txt, encoding="utf8")
    (KIT_HELPER / f"expected_mp_{design}.h").write_text(h_txt, encoding="utf8")

    shas = {}
    for lv in (19, 20):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DMP_H="expected_mp_{design}.h"',
                     "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B: {len(data)} B!"
        (KIT_C2 / out_so.name).write_bytes(data)
        print(f"BUILT {out_so.name}: {len(data)} B (av={len(av_entries)}, lm={len(lm_entries)}), SHA256={sha}")
        shas[lv] = (sha, len(data))
    return shas

if __name__ == "__main__":
    s_ntsc = build_variant("ogfile2560_safe_c2_v3", 0, "NTSC Dual-Res Open Gate (4K 3840x2560 + 1080p 1920x1280 @ 24p; S&Q/TL/Proxy/30/60/120p Stock 16:9)")
    s_pal  = build_variant("ogfile2560_safe_pal_c2_v3", 1, "PAL Dual-Res Open Gate (4K 3840x2560 + 1080p 1920x1280 @ 25p; S&Q/TL/Proxy/50/100p Stock 16:9)")
    print("\n=== SUMMARY PINS (ogfile2560_safe_v3) ===")
    for lv, (sha, sz) in s_ntsc.items(): print(f'    ({lv}, "ogfile2560_safe_c2_v3"):     "{sha}",  # {sz} B')
    for lv, (sha, sz) in s_pal.items():  print(f'    ({lv}, "ogfile2560_safe_pal_c2_v3"): "{sha}",  # {sz} B')
