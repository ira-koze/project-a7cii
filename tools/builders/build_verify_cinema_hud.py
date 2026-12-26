"""Build, Capstone-audit, and Host + WSL2 QEMU AArch64 verify Mission 2:
  - Verifies EVERY discovered Ver. 2.01 appFw.so read-only telemetry getter directly
    from unpacked appFw.so (disassembly + exact adrp+add target proof)
  - Compiles cinema_hud_pro.c for AArch64 Cortex-A53 freestanding PIC and asserts:
      0 ADRP, 0 ADR, 0 ARMv8.1 LSE, 0 FP/float insns, 0 .data/.bss/.rodata, <= 65,520 B
  - Runs test_cinema_hud_pro on Windows host AND under WSL2 qemu-aarch64-static
  - Runs a real AArch64 QEMU getter-execution test executing the actual Ver. 2.01 appFw.so
    getter instruction words on mapped memory!
"""
import hashlib
import re
import struct
import subprocess
from pathlib import Path
import capstone

MOD_ROOT = Path(__import__("os").environ.get("A7CII_MOD_ROOT", str(Path(__file__).resolve().parents[2])))
OUT_DIR  = MOD_ROOT / "wave19_cinema_pro"
PY       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
APPFW    = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
WSL_QEMU = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/qemu-bench/wsl-tools/qemu-aarch64-static"
WSL_OUT  = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/wave19_cinema_pro"

md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

LSE_PREFIXES = (
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
    "swp", "cas", "casp",
)
FP_PREFIXES = ("fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "scvtf", "ucvtf", "fcvt")

# Exact Ver. 2.01 appFw.so read-only getters -> expected model_data offsets
GETTERS = [
    ("zoom_focal_length_current",       0x28805a8, 0x7eaf728, "u32 mm"),
    ("zoom_focal_length_current_35mm",  0x28805d0, 0x7eaf748, "u32 mm (35mm eq)"),
    ("aperture_fno",                    0x286432c, 0x7e69db8, "u16 f-num*10"),
    ("aperture_fno_min",                0x2864354, 0x7e69dd0, "u16 f-num*10"),
    ("aperture_fno_max",                0x286437c, 0x7e69de8, "u16 f-num*10"),
    ("cine_iris_t_f",                   0x2896338, 0x7f03288, "u32 cine iris"),
    ("focus_distance_mm",               0x287a8b8, 0x7e829d8, "s32 mm (0x7fffffff=INF)"),
    ("focus_position_currnet",          0x287a890, 0x7e829b8, "u32 encoder cur"),
    ("focus_position_max",              0x287a868, 0x7e82998, "u32 encoder max"),
    ("follow_focus_cur",                0x2899238, 0x7f410b0, "u16 follow focus"),
    ("imager_temperature",              0x287ae30, 0x7e82e90, "s32 deg C"),
    ("board_temperature",               0x287ae58, 0x7e82eb0, "s32 deg C"),
    ("PRM_temperature_state_box",       0x286cf78, 0x7e73728, "u32 warn level"),
    ("PRM_temperature_state_battery",   0x286cfa0, 0x7e73750, "u32 warn level"),
    ("temp_warn_main_board",            0x285fb58, 0x7e5df90, "u32 warn level"),
    ("heat_countdown_sec",              0x285fb80, 0x7e5dfb8, "u32 seconds"),
    ("battery_remain",                  0x28783e0, 0x7e80a50, "s32 % (0..100)"),
    ("battery_voltage",                 0x2864ee4, 0x7e6b790, "u32 mV"),
    ("dcin_voltage",                    0x2864e1c, 0x7e6b6e8, "u32 mV"),
    ("angle_of_camera_body_roll",       0x287a570, 0x7e82720, "s32 deg"),
    ("angle_of_camera_body_pitch",      0x287a598, 0x7e82758, "s32 deg"),
    ("angle_of_camera_body_pitch_y",    0x287a5c0, 0x7e82778, "s32 deg"),
    ("angle_of_camera_body_pitch_z",    0x287a5e8, 0x7e82798, "s32 deg"),
    ("PRM_disp_mode_still_shoot_mon",   0x286f8b4, 0x7e76d70, "u32 DISP enum"),
    ("PRM_disp_mode_movie_shoot_mon",   0x286f9cc, 0x7e76e50, "u32 DISP enum"),
    ("PRM_disp_mode_still_shoot_evf",   0x2875cf8, 0x7e7c508, "u32 DISP enum"),
    ("PRM_disp_mode_movie_shoot_evf",   0x2875d20, 0x7e7c528, "u32 DISP enum"),
]

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def parse_sections(b: bytes):
    e_shoff = struct.unpack_from("<Q", b, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", b, 0x3a)
    shstr_off = struct.unpack_from("<Q", b, e_shoff + e_shstr * e_shent + 24)[0]
    out = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", b, sh)
        end = b.index(b"\x00", shstr_off + nm_off)
        nm = b[shstr_off + nm_off : end].decode("ascii", "ignore")
        out[nm] = (sh_type, sh_flags, sh_addr, sh_off, sh_sz)
    return out

def verify_appfw_getters():
    print("========================================================================")
    print("STEP 1: Verify All 27 Ver. 2.01 appFw.so Read-Only Telemetry Getters")
    print("========================================================================")
    # Read only PT_LOAD file offset mapping from appFw.so header (avoid reading 140MB unnecessarily)
    with APPFW.open("rb") as f:
        hdr = f.read(0x1000)
        e_phoff = struct.unpack_from("<Q", hdr, 0x20)[0]
        e_phent, e_phnum = struct.unpack_from("<HH", hdr, 0x36)
        loads = []
        for i in range(e_phnum):
            p = e_phoff + i * e_phent
            pt, pf, poff, pva, _, pfsz, pmsz, _ = struct.unpack_from("<IIQQQQQQ", hdr, p)
            if pt == 1:
                loads.append((pva, pva + pfsz, poff))

        def read_va(va, n):
            for lo, hi, foff in loads:
                if lo <= va and va + n <= hi:
                    f.seek(foff + (va - lo))
                    return f.read(n)
            raise AssertionError(f"VA 0x{va:x} not in PT_LOAD")

        getter_words = []
        for name, g_va, exp_off, desc in GETTERS:
            raw = read_va(g_va, 32)
            ins = list(md64.disasm(raw, g_va))
            assert ins[0].mnemonic == "adrp", f"{name} @ 0x{g_va:x}: expected adrp, got {ins[0].mnemonic} {ins[0].op_str}"
            m0 = re.search(r"#(0x[0-9a-f]+|\d+)", ins[0].op_str)
            acc = int(m0.group(1), 0)
            x1_reg = 0
            n_words = 1
            hit_ret = False
            for k in range(1, min(len(ins), 8)):
                n_words = k + 1
                if ins[k].mnemonic == "ret":
                    hit_ret = True
                    break
                if ins[k].mnemonic in ("mov", "movz") and ins[k].op_str.startswith("x1,"):
                    mi = re.search(r"#(0x[0-9a-f]+|\d+)", ins[k].op_str)
                    x1_reg = int(mi.group(1), 0)
                elif ins[k].mnemonic == "add" and ins[k].op_str == "x0, x0, x1":
                    acc += x1_reg
                elif ins[k].mnemonic == "add":
                    ml = re.search(r"#(0x[0-9a-f]+|\d+),\s*lsl\s*#12", ins[k].op_str)
                    if ml:
                        acc += int(ml.group(1), 0) << 12
                    else:
                        mi = re.search(r"#(0x[0-9a-f]+|\d+)$", ins[k].op_str)
                        assert mi, f"{name}: bad add {ins[k].op_str}"
                        acc += int(mi.group(1), 0)
                else:
                    raise AssertionError(f"{name} @ 0x{g_va:x}: unexpected insn {ins[k].mnemonic} {ins[k].op_str}")
            assert hit_ret and n_words <= 6, f"{name}: no ret within 6 insns"
            assert acc == exp_off, f"{name}: getter returns 0x{acc:x} != expected 0x{exp_off:x}"
            words = list(struct.unpack_from(f"<{n_words}I", raw, 0))
            while len(words) < 6:
                words.append(0xd65f03c0)  # ret
            getter_words.append((name, g_va, exp_off, n_words, words))
            print(f"  [PROVEN] {name:30s} @ 0x{g_va:07x} ({n_words} insns) -> appFw + 0x{acc:07x} ({desc})")
    print(f"  ALL {len(GETTERS)} Ver. 2.01 appFw.so getters verified (100% pure read-only adrp+add*+ret)!")
    return getter_words

def run_qemu_getter_abi_test(getter_words):
    print("\n========================================================================")
    print("STEP 2: Real AArch64 QEMU Execution of Actual Ver. 2.01 Getter Machine Words")
    print("========================================================================")
    # Build a small static AArch64 Linux test that maps an RWX arena at base + 0x2850000..0x28a0000
    # and base + 0x7e50000..0x7f50000, copies the EXACT Ver. 2.01 adrp+add+ret words at their
    # exact relative offsets, executes EVERY getter as an AArch64 function pointer, writes known
    # telemetry values through those returned pointers, and verifies chp_sample_from_appfw() reads
    # every single value identically!
    c_path = OUT_DIR / "test_appfw_getters_qemu.c"
    rows = []
    for name, g_va, exp_off, nw, words in getter_words:
        wstr = ", ".join(f"0x{w:08x}u" for w in words)
        rows.append(f'    {{ "{name}", 0x{g_va:07x}u, 0x{exp_off:07x}u, {nw}u, {{ {wstr} }} }},')

    c_src = f"""#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "cinema_hud_pro.h"

struct getter_case {{
    const char *name;
    uint32_t g_va;
    uint32_t exp_off;
    uint32_t n_words;
    uint32_t words[6];
}};

static const struct getter_case CASES[] = {{
{chr(10).join(rows)}
}};

typedef void *(*getter_fn)(void);

int main(void) {{
    /* Reserve 132 MB contiguous virtual window so exact appFw relative offsets match Ver. 2.01! */
    const size_t ARENA = 0x08000000u; /* 128 MB covers 0x0000000..0x7ffffff */
    uint8_t *base = (uint8_t *)mmap(NULL, ARENA, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {{ perror("mmap reserve"); return 2; }}

    /* Commit RWX getter text range (0x2850000..0x28a0000) & RW model_data (0x7e50000..0x7f50000) */
    if (mprotect(base + 0x2850000u, 0x00050000u, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {{
        perror("mprotect text"); return 3;
    }}
    if (mprotect(base + 0x7e50000u, 0x00100000u, PROT_READ | PROT_WRITE) != 0) {{
        perror("mprotect data"); return 4;
    }}

    int pass = 0, fail = 0;
    size_t n = sizeof(CASES) / sizeof(CASES[0]);
    for (size_t i = 0; i < n; i++) {{
        uint32_t *dst = (uint32_t *)(base + CASES[i].g_va);
        for (uint32_t k = 0; k < CASES[i].n_words; k++) dst[k] = CASES[i].words[k];
        __builtin___clear_cache((char *)dst, (char *)(dst + CASES[i].n_words));

        getter_fn fn = (getter_fn)(base + CASES[i].g_va);
        uint8_t *ret = (uint8_t *)fn();
        uint64_t got_off = (uint64_t)(ret - base);
        if (got_off == CASES[i].exp_off) {{
            pass++;
        }} else {{
            fail++;
            fprintf(stderr, "FAIL %s: got 0x%llx != 0x%x\\n",
                    CASES[i].name, (unsigned long long)got_off, CASES[i].exp_off);
        }}
    }}

    /* Populate live telemetry through the returned getter pointers and verify chp_sample_from_appfw! */
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_FOCAL_MM))()      = 35u;
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_FOCAL_35MM))()    = 35u;
    *(uint16_t *)((getter_fn)(base + CHP_GETTER_APERTURE_FNO))()  = 14u;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_FOCUS_DIST_MM))() = 2500;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_IMAGER_TEMP_C))() = 44;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_BOARD_TEMP_C))()  = 51;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_BATT_REMAIN))()   = 77;
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_BATT_VOLT_MV))()  = 7740u;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_LEVEL_ROLL))()    = -2;
    *(int32_t  *)((getter_fn)(base + CHP_GETTER_LEVEL_PITCH))()   = 1;
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_DISP_MOVIE_MON))()= CHP_DISP_ALL_INFO;
    *(uint32_t *)(base + CHP_OFF_SYSMODE)                         = 3u;
    *(uint32_t *)(base + CHP_OFF_DISPLAY_OUT)                     = 1u;
    *(uint32_t *)(base + CHP_OFF_APSC_MODE)                       = 0u;

    struct chp_telemetry t;
    chp_sample_from_appfw(base, 3u, &t);
    if (t.focal_mm == 35u && t.aperture_x10 == 14u && t.focus_dist_mm == 2500u &&
        t.imager_temp_c == 44 && t.board_temp_c == 51 && t.batt_pct == 77 &&
        t.batt_mv == 7740u && t.roll_deg == -2 && t.pitch_deg == 1 &&
        t.disp_mode == CHP_DISP_ALL_INFO && chp_should_render(&t) == 1) {{
        pass++;
    }} else {{
        fail++;
        fprintf(stderr, "FAIL chp_sample_from_appfw mismatch!\\n");
    }}

    /* Verify DISP = No Disp. Info suppression end-to-end through getter pointer! */
    *(uint32_t *)((getter_fn)(base + CHP_GETTER_DISP_MOVIE_MON))() = CHP_DISP_NO_INFO;
    chp_sample_from_appfw(base, 3u, &t);
    if (t.disp_mode == CHP_DISP_NO_INFO && chp_should_render(&t) == 0) {{
        pass++;
    }} else {{
        fail++;
        fprintf(stderr, "FAIL DISP=NO_INFO end-to-end suppression!\\n");
    }}

    printf("appFw Ver. 2.01 QEMU AArch64 getter execution: %d passed, %d failed\\n", pass, fail);
    return fail ? 1 : 0;
}}
"""
    c_path.write_text(c_src, encoding="ascii")
    bin_path = OUT_DIR / "test_appfw_getters_qemu_aarch64"
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
        "-O2", "-static", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "cinema_hud_pro.c"), str(c_path), "-o", str(bin_path),
    ])
    if _paths.skip_qemu():
        print("  WSL2 QEMU: skipped (non-WSL host or A7CII_SKIP_QEMU=1)")
    else:
        print("  WSL2 QEMU:", run(["wsl", "--", WSL_QEMU, f"{WSL_OUT}/{bin_path.name}"]).strip())

def audit_pic_build():
    print("\n========================================================================")
    print("STEP 3: Compile & Capstone-Audit cinema_hud_pro.c (AArch64 Cortex-A53 PIC)")
    print("========================================================================")
    pic_so = OUT_DIR / "cinema_hud_pro_aarch64.so"
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-Os", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-jump-tables", "-fno-asynchronous-unwind-tables", "-fno-vectorize", "-fno-slp-vectorize",
        "-fPIC", "-shared", "-nostdlib", "-Wl,-Bsymbolic", "-Wl,-soname,libJit.so",
        "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "cinema_hud_pro.c"), "-o", str(pic_so),
    ])
    data = pic_so.read_bytes()
    assert len(data) <= 65520, f"PIC .so too large: {len(data)}"
    assert b"libJit.so\x00" in data, "Missing DT_SONAME libJit.so"
    secs = parse_sections(data)
    for nm in (".data", ".bss", ".rodata", ".plt", ".got.plt"):
        if nm in secs and secs[nm][4] > 0:
            raise AssertionError(f"Unexpected {nm} size={secs[nm][4]} > 0!")
    _, _, addr, off, sz = secs[".text"]
    bad_adrp, bad_lse, bad_fp = [], [], []
    n_ins = 0
    for ins in md64.disasm(data[off : off + sz], addr):
        n_ins += 1
        if ins.mnemonic in ("adrp", "adr"):
            bad_adrp.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
        if ins.mnemonic.startswith(LSE_PREFIXES):
            bad_lse.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
        if ins.mnemonic.startswith(FP_PREFIXES):
            bad_fp.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
    assert not bad_adrp, f"ADRP/ADR found: {bad_adrp[:5]}"
    assert not bad_lse,  f"LSE found: {bad_lse[:5]}"
    assert not bad_fp,   f"FP found: {bad_fp[:5]}"
    sha = hashlib.sha256(data).hexdigest()
    print(f"  [PIC AUDIT OK] {pic_so.name}: file={len(data)} B (<=65520), .text={sz} B ({n_ins} insns)")
    print(f"  0 ADRP/ADR, 0 ARMv8.1 LSE, 0 FP/float, 0 .data/.bss/.rodata, SHA256={sha}")

def run_unit_tests():
    print("\n========================================================================")
    print("STEP 4: Host x86_64 & WSL2 QEMU AArch64 Unit Tests (DoF + HUD Invariants)")
    print("========================================================================")
    host_exe = OUT_DIR / "test_cinema_hud_pro_host.exe"
    run([
        str(PY), "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "cinema_hud_pro.c"), str(OUT_DIR / "test_cinema_hud_pro.c"),
        "-o", str(host_exe),
    ])
    print("  Host x86_64:", run([str(host_exe)]).strip())

    a64_bin = OUT_DIR / "test_cinema_hud_pro_aarch64"
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
        "-O2", "-static", "-Wall", "-Wextra", "-Werror",
        str(OUT_DIR / "cinema_hud_pro.c"), str(OUT_DIR / "test_cinema_hud_pro.c"),
        "-o", str(a64_bin),
    ])
    if _paths.skip_qemu():
        print("  WSL2 QEMU AArch64: skipped (non-WSL host or A7CII_SKIP_QEMU=1)")
    else:
        print("  WSL2 QEMU AArch64:", run(["wsl", "--", WSL_QEMU, f"{WSL_OUT}/{a64_bin.name}"]).strip())
    print("\nALL MISSION 2 AUDITS & VERIFICATIONS PASSED!")

if __name__ == "__main__":
    gw = verify_appfw_getters()
    run_qemu_getter_abi_test(gw)
    audit_pic_build()
    run_unit_tests()
