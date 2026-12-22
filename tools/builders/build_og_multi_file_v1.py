"""Build, host-test, Capstone-verify, and cross-compile Unified 6-Mode Data-Driven Encoder + Muxer + 4K Pro Bitrate (Level 19/20):
  - og_multi_file_c2_v1      (NTSC 23.98p: Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 + Unified 4K Pro Bitrate & stock 16M L4.1 Proxy)
  - og_multi_file_pal_c2_v1  (PAL  25p:    Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 + Unified 4K Pro Bitrate & stock 16M L4.1 Proxy)

ZERO runtime executable code patching in libmpr.so:
  - Hooks ALL 7 verified libmpr.so sites ONCE at load time (0 collisions with play2560_c2_v2 & play57proxy_c2_v2):
      0x11e3b4 TrackSqModePass   (passes sq_mode into unused [x1,#0x28])
      0x0d2cbc SetEncOpenParam   -> og_tramp_enc1
      0x0d2f9c SetEncOpenParam2  -> og_tramp_enc2
      0x21f2f8 MP4TrackMerge     -> og_tramp_track
      0x11e420 HEVC_elst_gate    -> og_tramp_elst
      0x220868 stsd_8k_width     -> og_tramp_stsd_w (dynamic 7680 / 5760 [Modes 2 & 4] / 6912 [Mode 3]!)
      0x22247c PROF_8k_width     -> og_tramp_prof_w (dynamic 7680 / 5760 [Modes 2 & 4] / 6912 [Mode 3]!)
  - Cave fits strictly inside 0x2e4700..0x2e4ab0 (944 B, strictly < play57proxy_c2_v2 @ 0x2e4ac0).
  - 0 B .data / .bss / .rodata / .got; every ADRP in the cave verified via Capstone to resolve to 0x459f00!
  - Initial av-cam.bin state = verified Mode 1 (4K 3:2 + 1080p 3:2 + 4K Pro Bitrate 200M/280M/150M [L5.2 0x9c on Main 10 200M]; 1080p 16M L4.1 Proxy 100% stock for guaranteed in-camera playback!).
"""
import hashlib, json, struct, subprocess
from pathlib import Path
import capstone

import os as _os, sys as _sys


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


REPO_TOOLS   = Path(__file__).resolve().parent.parent
SRC          = REPO_TOOLS / "src"      # hand-written C/S/ld sources (this repo)
TESTS        = REPO_TOOLS / "tests"    # host unit tests (this repo)
MOD_ROOT     = _find_mod_root()        # firmware inputs + generated outputs (never written into the repo)
PY           = Path(_os.environ.get("A7CII_PYTHON", _sys.executable))
LIBMPR      = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
AVCAM       = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"
DESIGNS     = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"
TEST_DES    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "modding" / "designs"
HELPER      = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2   = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2      = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

CAVE_BASE   = 0x2e4700
CAVE_LIMIT  = 0x2e4ab0
MODE_REG_VA = 0x459f00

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
run([str(PY), "-B", "-m", "ziglang", "cc", "-Wall", "-Wextra", "-Werror", "-O2", "-DHOST_TEST",
     str(TESTS / "test_og_multi_resolver_v1.c"),
     str(SRC / "og_multi_resolver_v1.c"),
     "-o", str(MOD_ROOT / "test_og_multi_resolver_v1.exe")])
print(run([str(MOD_ROOT / "test_og_multi_resolver_v1.exe")]).strip())
(MOD_ROOT / "test_og_multi_resolver_v1.exe").unlink(missing_ok=True)
(MOD_ROOT / "test_og_multi_resolver_v1.pdb").unlink(missing_ok=True)

def rd_key(poff: int) -> int:
    return struct.unpack_from("<I", av, poff + 0x20)[0]

def rd_f0(poff: int) -> int:
    return struct.unpack_from("<I", av, poff)[0]

def rc_bps(rc24: bytes) -> float:
    s0, v0 = struct.unpack_from("<2I", rc24, 0)
    return ((v0 + 1) << (s0 + 6)) / 1e6

# 2. Collect verified Mode 1 (4K 3:2 + 1080p 3:2 + Unified 4K Pro Bitrate 200M/280M/150M + 33M 10b HEVC Proxy) av-cam.bin writes!
def collect_av_4k_initial():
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

    avc4k_aux = 0
    for poff in sorted(touched_4k_profs):
        k = struct.unpack_from("<I", av, poff)[0]
        if k in (0x04, 0x18):
            assert av[poff + 0x90 : poff + 0x92] == struct.pack("<H", 2160)
            writes.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 2560)))
            avc4k_aux += 1
    assert avc4k_aux == 21

    cf_old = struct.pack("<III", 7680, 4320, 4)
    cf_new = struct.pack("<III", 1920, 1280, 26)
    assert av[0x38f734 : 0x38f740] == cf_old
    writes.append((0x38f734, cf_old, cf_new))

    prof_by_key = {}
    for poff in range(0x3a901c, 0x3d501c, 0x100):
        if poff + 0x100 > len(av): break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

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
        assert av[poff + 0x90 : poff + 0x92] == struct.pack("<H", 1080)
        writes.append((poff + 0x90, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        lv_old = av[poff + 0xa7 : poff + 0xa8]
        assert lv_old in (b"\x28", b"\x29")
        writes.append((poff + 0xa7, lv_old, b"\x33"))
        hd_count += 1
    assert hd_count == 12
    assert len(writes) == 203

    # Fold ALL 17 verified 4K Pro Bitrate upgrades (48 writes, verbatim Sony Imola2 RC tuples; 1080p 16M L4.1 Proxy kept 100% stock!)
    REF_HEVC_200M   = av[0x3c581c + 0xac : 0x3c581c + 0xc4]  # key 101514 (HEVC 60p 4:2:2 200M)
    REF_HEVC_280M   = av[0x3c691c + 0xac : 0x3c691c + 0xc4]  # key 101508 (HEVC 120p 4:2:2 280M)
    REF_AVC_200M    = av[0x3ae71c + 0xb0 : 0x3ae71c + 0xc8]  # key 102410 (AVC 24p 4:2:2 200M)
    REF_AVC_200M_F8 = av[0x3ae71c + 0xf8 : 0x3ae71c + 0xfc]
    REF_AVC_150M    = av[0x3a9e1c + 0xb0 : 0x3a9e1c + 0xc8]  # key 40 (AVC 60p 4:2:0 150M)
    assert rd_key(0x3c581c) == 101514 and 199.5 < rc_bps(REF_HEVC_200M) < 200.5
    assert rd_key(0x3c691c) == 101508 and 279.5 < rc_bps(REF_HEVC_280M) < 280.5
    assert rd_key(0x3ae71c) == 102410 and 199.5 < rc_bps(REF_AVC_200M) < 200.5 and REF_AVC_200M_F8 == struct.pack("<I", 0x11805)
    assert rd_key(0x3a9e1c) == 40     and 149.5 < rc_bps(REF_AVC_150M) < 150.5

    def add_pro_write(off: int, new_b: bytes, expect_old: bytes = None):
        old_b = av[off : off + len(new_b)]
        if expect_old is not None:
            assert old_b == expect_old, f"Stock mismatch @ 0x{off:x}: {old_b.hex()} != {expect_old.hex()}"
        assert old_b != new_b
        writes.append((off, old_b, new_b))

    # HEVC 4K 24p/25p/30p -> 200M:
    #   Main 10 4:2:0 (+0x9d == 0x02: 0x3c341c PAL 25p, 0x3c351c NTSC 24p) MUST use L5.2 High Tier (0x9c, max 240M >= 204M; L5.1 0x99 caps Main 10 at 160M!)
    #   Main 4:2:2 10 (+0x9d == 0x04: 0x3c331c, 0x3c481c, 0x3c491c) uses L5.1 High Tier (0x99, max 320M >= 204M)
    for poff, want_key, want_lv in [
        (0x3c331c, 101702, b"\x99"),
        (0x3c341c, 101901, b"\x9c"),
        (0x3c351c, 102000, b"\x9c"),
        (0x3c481c, 101608, b"\x99"),
        (0x3c491c, 101609, b"\x99"),
    ]:
        assert rd_f0(poff) == 0x0e and rd_key(poff) == want_key
        assert av[poff + 0x9d] == (0x02 if want_lv == b"\x9c" else 0x04)
        add_pro_write(poff + 0x9e, want_lv, b"\x96")
        add_pro_write(poff + 0xac, REF_HEVC_200M[:16])
        add_pro_write(poff + 0xbc, REF_HEVC_200M[16:24])

    # HEVC 4K 50p/60p -> 280M (L5.2 0x9c)
    for poff, want_key in [(0x3c581c, 101514), (0x3c591c, 101515), (0x3c5f1c, 101520), (0x3c601c, 101521)]:
        assert rd_f0(poff) == 0x0e and rd_key(poff) == want_key
        add_pro_write(poff + 0x9e, b"\x9c", b"\x99")
        add_pro_write(poff + 0xac, REF_HEVC_200M[:0] + REF_HEVC_280M[:16])
        add_pro_write(poff + 0xbc, REF_HEVC_280M[16:24])

    # AVC 4K 24p/25p/30p 4:2:2 10-bit -> 200M (+0xf8 = 0x11805, stays L5.1 0x33)
    for poff, want_key in [(0x3ab51c, 102500), (0x3ac31c, 102501), (0x3ac41c, 102600), (0x3b271c, 102606), (0x3b281c, 102607)]:
        assert rd_f0(poff) == 0x04 and rd_key(poff) == want_key and av[poff + 0xa7] == 0x33
        add_pro_write(poff + 0xb0, REF_AVC_200M[:16])
        add_pro_write(poff + 0xc0, REF_AVC_200M[16:24])
        add_pro_write(poff + 0xf8, REF_AVC_200M_F8, struct.pack("<I", 0x1805))

    # AVC 4K 24p/25p/30p 4:2:0 8-bit -> 150M (stays L5.1 0x33)
    for poff, want_key in [(0x3a9f1c, 2), (0x3aa01c, 3), (0x3aa11c, 4)]:
        assert rd_f0(poff) == 0x04 and rd_key(poff) == want_key and av[poff + 0xa7] == 0x33
        add_pro_write(poff + 0xb0, REF_AVC_150M[:16])
        add_pro_write(poff + 0xc0, REF_AVC_150M[16:24])

    # Verify all 15 1080p 10-bit HEVC Proxy 16M profiles (0x3cf61c..0x3d041c) stay 100% untouched stock L4.1 Main (0x7b)!
    for poff in range(0x3cf61c, 0x3d051c, 0x100):
        assert rd_f0(poff) == 0x15 and av[poff + 0x9e] == 0x7b

    assert len(writes) == 251
    writes.sort(key=lambda x: x[0])
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam write overlap: 0x{a:x}+{len(oa)} vs 0x{b:x}"

    guards = [
        (0x38f760, av[0x38f760 : 0x38f770]),
        (0x39180c, av[0x39180c : 0x39181c]),
        (0x395844, av[0x395844 : 0x395848]),
        (0x3958d4, av[0x3958d4 : 0x3958d8]),
        (0x3c691c, av[0x3c691c : 0x3c692c]),
        (0x3cf01c, av[0x3cf01c : 0x3cf02c]),
    ]
    all_av = [(fo, len(gb), 0, gb, b"") for fo, gb in guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in writes]
    all_av.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(all_av, all_av[1:]):
        assert a + la <= b, f"av-cam site overlap: 0x{a:x}+{la} vs 0x{b:x}"
    first_pg = all_av[0][0] & ~0xfff
    last_end = (all_av[-1][0] + all_av[-1][1] + 0xfff) & ~0xfff
    assert first_pg == 0x38f000 and last_end == 0x3d0000
    return all_av, first_pg, last_end - first_pg

ld_v1 = SRC / "og_multi_resolver_v1.ld"
ld_v1.write_text(f"""ENTRY(og_tramp_enc1)
libmpr_og_mode_reg = 0x{MODE_REG_VA:06x};
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
libmpr_ret_elst    = 0x11e424;
libmpr_stsd_accept = 0x2208bc;
libmpr_stsd_reject = 0x22082c;
libmpr_prof_accept = 0x222488;
libmpr_prof_reject = 0x222448;
SECTIONS {{
    . = 0x{CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.og_tramp_enc1))
        KEEP(*(.text.og_tramp_enc2))
        KEEP(*(.text.og_tramp_track))
        KEEP(*(.text.og_tramp_elst))
        KEEP(*(.text.og_tramp_stsd_w))
        KEEP(*(.text.og_tramp_prof_w))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

cc_cave = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-Oz", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-fno-jump-tables", "-fomit-frame-pointer", "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
]
cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

res_o = MOD_ROOT / "og_multi_resolver_v1.o"
run(cc_cave + ["-c", str(SRC / "og_multi_resolver_v1.c"), "-o", str(res_o)])

av_entries, av_first, av_bytes = collect_av_4k_initial()

def build_variant(design: str, family_id: int, label: str):
    tag = "ntsc" if family_id == 0 else "pal"
    tramp_o = MOD_ROOT / f"og_multi_tramp_v1_{tag}.o"
    elf_f   = MOD_ROOT / f"og_multi_cave_v1_{tag}.elf"
    bin_f   = MOD_ROOT / f"og_multi_cave_v1_{tag}.bin"

    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
         f"-DOG_BUILD_FAMILY={family_id}",
         "-c", str(SRC / "og_multi_trampolines_v1.S"), "-o", str(tramp_o)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_v1}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
         str(tramp_o), str(res_o), "-o", str(elf_f)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)])

    want_syms = {
        "og_tramp_enc1", "og_tramp_enc2", "og_tramp_track",
        "og_tramp_elst", "og_tramp_stsd_w", "og_tramp_prof_w",
        "og_apply_enc_open_param_multi", "og_resolve_track_packed_multi", "og_resolve_elst_multi"
    }
    syms = parse_elf64_syms_and_check_zero_data(elf_f.read_bytes(), want_syms)
    assert syms["og_tramp_enc1"] == CAVE_BASE
    c_start = min(syms["og_apply_enc_open_param_multi"], syms["og_resolve_track_packed_multi"], syms["og_resolve_elst_multi"])

    code = bin_f.read_bytes()
    cave = code + b"\x00" * ((-len(code)) & 15)
    assert CAVE_BASE + len(cave) <= CAVE_LIMIT, f"Cave 0x{CAVE_BASE+len(cave):x} exceeded 0x{CAVE_LIMIT:x} ({len(cave)} B)!"
    assert all(b == 0 for b in mpr[CAVE_BASE : CAVE_BASE + len(cave)])
    insns = list(md64.disasm(code, CAVE_BASE))
    assert len(insns) * 4 == len(code)

    # Strict Capstone audit: 0 ADRP/ADR inside C resolver; EVERY ADRP in trampolines resolves EXACTLY to 0x459f00!
    adrp_count = 0
    ccmp_insns = []
    for idx, ins in enumerate(insns):
        assert ins.mnemonic != "adr", f"Forbidden adr @ 0x{ins.address:x}"
        if ins.mnemonic == "adrp":
            assert ins.address < c_start, f"Unexpected adrp inside C resolver @ 0x{ins.address:x}"
            pg = int(ins.op_str.split("#")[1], 16)
            nxt = insns[idx + 1]
            assert nxt.mnemonic == "ldr" and "#0xf00]" in nxt.op_str, f"Bad adrp+ldr pair: {ins.op_str} ; {nxt.op_str}"
            assert pg + 0xf00 == MODE_REG_VA, f"ADRP target 0x{pg+0xf00:x} != 0x{MODE_REG_VA:x}"
            adrp_count += 1
        elif ins.mnemonic == "ccmp":
            assert ins.op_str.endswith(", #0, eq"), f"Bad ccmp nzcv/cond @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
            ccmp_insns.append(ins)
    assert adrp_count == 3, f"Expected 3 verified ADRP->0x459f00 pairs, got {adrp_count}"
    assert len(ccmp_insns) == 0, f"Expected 0 ccmp instructions in mode-independent width tramps, got {len(ccmp_insns)}"

    # Execute-verify decoded AArch64 instructions of og_tramp_stsd_w & og_tramp_prof_w across ALL (mode_reg, width) pairs!
    def sim_width_tramp(start_va: int, w_reg: str, accept_va: int, reject_va: int):
        by_va = {i.address: i for i in insns}
        test_modes = (
            0, 0x4f470000, 0x4f470001, 0x4f470002, 0x4f470003,
            0x4f470004, 0x4f470005, 0x4f470006, 0x4f46ffff, 0xdeadbeef
        )
        test_widths = (0, 1920, 2400, 2880, 3840, 4096, 5760, 6912, 7680, 8192)
        for mreg in test_modes:
            for width in test_widths:
                regs = {w_reg: width}
                z_flag = 0
                pc = start_va
                for _ in range(32):
                    ins = by_va[pc]
                    m, op = ins.mnemonic, ins.op_str
                    parts = [p.strip() for p in op.split(",")]
                    if m == "adrp":
                        regs[parts[0]] = int(parts[1].lstrip("#"), 0)
                        pc += 4
                    elif m == "ldr":
                        assert parts[2].rstrip("]") == "#0xf00" and regs[parts[1].lstrip("[")] + 0xf00 == MODE_REG_VA
                        regs[parts[0]] = mreg
                        pc += 4
                    elif m in ("mov", "movz"):
                        regs[parts[0]] = int(parts[1].lstrip("#"), 0) & 0xffffffff
                        pc += 4
                    elif m == "movk":
                        val = int(parts[1].lstrip("#"), 0)
                        sh = int(parts[2].split("#")[1], 0)
                        regs[parts[0]] = (regs[parts[0]] & ~(0xffff << sh)) | (val << sh)
                        pc += 4
                    elif m == "add":
                        rhs = int(parts[2].lstrip("#"), 0) if parts[2].startswith("#") else regs[parts[2]]
                        regs[parts[0]] = (regs[parts[1]] + rhs) & 0xffffffff
                        pc += 4
                    elif m == "sub":
                        rhs = int(parts[2].lstrip("#"), 0) if parts[2].startswith("#") else regs[parts[2]]
                        regs[parts[0]] = (regs[parts[1]] - rhs) & 0xffffffff
                        pc += 4
                    elif m == "cmp":
                        rhs = int(parts[1].lstrip("#"), 0) if parts[1].startswith("#") else regs[parts[1]]
                        z_flag = 1 if regs[parts[0]] == rhs else 0
                        pc += 4
                    elif m == "tst":
                        rhs = int(parts[1].lstrip("#"), 0) if parts[1].startswith("#") else regs[parts[1]]
                        z_flag = 1 if ((regs[parts[0]] & rhs) & 0xffffffff) == 0 else 0
                        pc += 4
                    elif m == "ccmp":
                        nzcv = int(parts[2].lstrip("#"), 0)
                        assert parts[3] == "eq"
                        rhs = int(parts[1].lstrip("#"), 0) if parts[1].startswith("#") else regs[parts[1]]
                        z_flag = (1 if regs[parts[0]] == rhs else 0) if z_flag else ((nzcv >> 2) & 1)
                        pc += 4
                    elif m == "b.eq":
                        pc = int(parts[0].lstrip("#"), 0) if z_flag else pc + 4
                    elif m == "b":
                        pc = int(parts[0].lstrip("#"), 0)
                    else:
                        raise AssertionError(f"Unexpected insn in width tramp: {m} {op}")
                    if pc in (accept_va, reject_va):
                        break
                want_accept = width in (7680, 6912, 5760)
                want_pc = accept_va if want_accept else reject_va
                assert pc == want_pc, f"Width tramp 0x{start_va:x} FAIL for mreg=0x{mreg:x} w={width}: got 0x{pc:x}, want 0x{want_pc:x}"

    sim_width_tramp(syms["og_tramp_stsd_w"], "w0", 0x2208bc, 0x22082c)
    sim_width_tramp(syms["og_tramp_prof_w"], "w1", 0x222488, 0x222448)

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
    print(f"\n=== {design} ({label}): cave 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave):x} ({len(cave)} B / {CAVE_LIMIT-CAVE_BASE} B, {len(insns)} insns, 3/3 ADRP->0x459f00, 200/200 mode-independent width-tramp sim PASS, x1-safe PASS, 0B .data/.bss) ===")

    hooks = [
        ("TrackSqModePass",  0x11e3b4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0d2cbc, bytes.fromhex("600b4079"), enc_b(0x0d2cbc, syms["og_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0d2f9c, bytes.fromhex("600b4079"), enc_b(0x0d2f9c, syms["og_tramp_enc2"])),
        ("MP4TrackMerge",    0x21f2f8, bytes.fromhex("07840079"), enc_b(0x21f2f8, syms["og_tramp_track"])),
        ("HEVC_elst_gate",   0x11e420, bytes.fromhex("2090801a"), enc_b(0x11e420, syms["og_tramp_elst"])),
        ("stsd_8k_width",    0x220868, bytes.fromhex("01c08352"), enc_b(0x220868, syms["og_tramp_stsd_w"])),
        ("PROF_8k_width",    0x22247c, bytes.fromhex("00c08352"), enc_b(0x22247c, syms["og_tramp_prof_w"])),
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
        (0x11e40c, 16, 0, mpr[0x11e40c:0x11e41c], b""),
        (0x11e41c,  4, 0, mpr[0x11e41c:0x11e420], b""),
        (0x11e424,  4, 0, mpr[0x11e424:0x11e428], b""),
        (0x21f2ec, 12, 0, mpr[0x21f2ec:0x21f2f8], b""),
        (0x220860,  8, 0, mpr[0x220860:0x220868], b""),
        (0x22086c,  8, 0, mpr[0x22086c:0x220874], b""),
        (0x222474,  8, 0, mpr[0x222474:0x22247c], b""),
        (0x222480,  8, 0, mpr[0x222480:0x222488], b""),
        (0x2cdb08,  8, 0, mpr[0x2cdb08:0x2cdb10], b""),
        (0x2cdb80,  8, 0, mpr[0x2cdb80:0x2cdb88], b""),
        (0x2cdbe0,  8, 0, mpr[0x2cdbe0:0x2cdbe8], b""),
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
        f"/* Generated by build_og_multi_file_v1.py: {design} ({label}). */",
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

    des_json = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": label,
        "mode_register": f"libmpr_base + 0x{MODE_REG_VA:x}",
        "cave": f"0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_initial_mode": "4K 3:2 + Unified 4K Pro Bitrate [L5.2 Main10 200M] + Stock 16M L4.1 Proxy (Mode 1)",
        "av_write_count": sum(1 for x in av_entries if x[2] == 1),
    }
    for ddir in (DESIGNS, TEST_DES):
        (ddir / f"{design}.json").write_text(json.dumps(des_json, indent=2) + "\n", encoding="utf8")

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
    s_ntsc = build_variant("og_multi_file_c2_v1", 0,
        "NTSC Unified 6-Mode Data-Driven Encoder+Muxer+ProBitrate (Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 @ 24p + 4K Pro Bitrate & Stock 16M Proxy)")
    s_pal  = build_variant("og_multi_file_pal_c2_v1", 1,
        "PAL Unified 6-Mode Data-Driven Encoder+Muxer+ProBitrate (Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 @ 25p + 4K Pro Bitrate & Stock 16M Proxy)")
    print("\n=== SUMMARY PINS (og_multi_file_v1) ===")
    for lv, (sha, sz) in s_ntsc.items(): print(f'    ({lv}, "og_multi_file_c2_v1"):     "{sha}",  # {sz} B')
    for lv, (sha, sz) in s_pal.items():  print(f'    ({lv}, "og_multi_file_pal_c2_v1"): "{sha}",  # {sz} B')
