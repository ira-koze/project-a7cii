"""Execute the ACTUAL assembled AArch64 machine code of Mission 1 under WSL2 qemu-aarch64-static:
  1. Cave B (`0x09ecd8..0x09f3a0`): runs real Linux AArch64 syscalls inside `mp4_probe_boxaware_fd`
     on a real synthetic 5760x2400 HEVC MP4 (>400 KB udta inside moov + 64-bit largesize mdat +
     audio-first trak) AND 6912x2880 AVC1 MP4, plus `derive_proxy_ci` (S03/S01/S02/S04 + lowercase
     `/clip/`), plus `str_assign_cstr` (SSO & heap std::string)!
  2. `av-cam.bin` inline 16-instruction patch (`0x23c688..0x23c6c7`): executes the exact 64 bytes
     inside a simulated Ver. 2.01 `imola_dec_state::get_aspect_ratio` trampoline for all 7 Cinema
     heights {1280, 1600, 2400, 2560, 2880, 3840, 4608} -> 2 and invalid heights -> 6!
"""
import struct
import subprocess
from pathlib import Path

MOD_ROOT = Path(__import__("os").environ.get("A7CII_MOD_ROOT", str(Path(__file__).resolve().parents[2])))
PF_DIR   = MOD_ROOT / "wave19_cinema_pro" / "playback_fix"
PY       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
WSL_QEMU = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/qemu-bench/wsl-tools/qemu-aarch64-static"
WSL_PF   = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/wave19_cinema_pro/playback_fix"

def parse_elf(b: bytes):
    e_shoff = struct.unpack_from("<Q", b, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", b, 0x3a)
    shstr_off = struct.unpack_from("<Q", b, e_shoff + e_shstr * e_shent + 24)[0]
    secs = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, _, _, sh_addr, sh_off, sh_sz, sh_link = struct.unpack_from("<IIQQQQI", b, sh)
        nm = b[shstr_off + nm_off : b.index(0, shstr_off + nm_off)].decode()
        secs[nm] = (sh_addr, sh_off, sh_sz, sh_link)
    syms = {}
    _, sh_off, sh_sz, sh_link = secs[".symtab"]
    str_off = struct.unpack_from("<Q", b, e_shoff + sh_link * e_shent + 24)[0]
    for o in range(sh_off, sh_off + sh_sz, 24):
        st_n, _, _, _, v, _ = struct.unpack_from("<IBBHQQ", b, o)
        nm = b[str_off + st_n : b.index(0, str_off + st_n)].decode()
        if nm and not nm.startswith("$"):
            syms[nm] = v
    return secs, syms

def main():
    cave_b_elf = (PF_DIR / "play_cinema_compat_cave.elf").read_bytes()
    secs, syms = parse_elf(cave_b_elf)
    va_b, off_b, sz_b, _ = secs[".text.cave_b"]
    code_b = cave_b_elf[off_b : off_b + sz_b]

    av_elf = (PF_DIR / "avcam_aspect_inline.elf").read_bytes()
    av_secs, _ = parse_elf(av_elf)
    va_av, off_av, sz_av, _ = av_secs[".text"]
    code_av = av_elf[off_av : off_av + sz_av]

    off_probe  = syms["mp4_probe_boxaware_fd"] - va_b
    off_derive = syms["derive_proxy_ci"] - va_b
    off_assign = syms["str_assign_cstr"] - va_b

    b_hex  = ", ".join(f"0x{x:02x}" for x in code_b)
    av_hex = ", ".join(f"0x{x:02x}" for x in code_av)

    c_src = f"""#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static const uint8_t CAVE_B[]  = {{ {b_hex} }};
static const uint8_t AVCAM_IN[] = {{ {av_hex} }};

static void wr_be32(uint8_t *p, uint32_t v) {{
    p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
}}
static void wr_be16(uint8_t *p, uint16_t v) {{
    p[0]=v>>8; p[1]=v;
}}
static void wr_be64(uint8_t *p, uint64_t v) {{
    wr_be32(p, (uint32_t)(v >> 32)); wr_be32(p + 4, (uint32_t)v);
}}

static void write_mp4(const char *path, uint32_t udta_pad, uint32_t fourcc, uint16_t w, uint16_t h) {{
    uint32_t stsd=60, stbl=68, minf=76, mdia=84, trk=92, udta=8+udta_pad;
    uint32_t moov=8+udta+trk+trk, ftyp=24, mdat=16+4096;
    uint64_t tot=(uint64_t)ftyp+mdat+moov;
    uint8_t *buf=(uint8_t *)calloc(1, tot);
    uint64_t p=0;
    wr_be32(buf+p, ftyp); wr_be32(buf+p+4, 0x66747970u); p+=ftyp;
    wr_be32(buf+p, 1u);   wr_be32(buf+p+4, 0x6d646174u); wr_be64(buf+p+8, mdat); p+=mdat;
    wr_be32(buf+p, moov); wr_be32(buf+p+4, 0x6d6f6f76u); p+=8;
    wr_be32(buf+p, udta); wr_be32(buf+p+4, 0x75647461u); p+=udta;
    /* audio track first */
    wr_be32(buf+p, trk); wr_be32(buf+p+4, 0x7472616bu); p+=8;
    wr_be32(buf+p, mdia); wr_be32(buf+p+4, 0x6d646961u); p+=8;
    wr_be32(buf+p, minf); wr_be32(buf+p+4, 0x6d696e66u); p+=8;
    wr_be32(buf+p, stbl); wr_be32(buf+p+4, 0x7374626cu); p+=8;
    wr_be32(buf+p, stsd); wr_be32(buf+p+4, 0x73747364u); p+=8;
    wr_be32(buf+p+4, 1u); wr_be32(buf+p+8, 44u); wr_be32(buf+p+12, 0x6d703461u); p+=stsd-8;
    /* video track */
    wr_be32(buf+p, trk); wr_be32(buf+p+4, 0x7472616bu); p+=8;
    wr_be32(buf+p, mdia); wr_be32(buf+p+4, 0x6d646961u); p+=8;
    wr_be32(buf+p, minf); wr_be32(buf+p+4, 0x6d696e66u); p+=8;
    wr_be32(buf+p, stbl); wr_be32(buf+p+4, 0x7374626cu); p+=8;
    wr_be32(buf+p, stsd); wr_be32(buf+p+4, 0x73747364u); p+=8;
    wr_be32(buf+p+4, 1u); wr_be32(buf+p+8, 44u); wr_be32(buf+p+12, fourcc);
    wr_be16(buf+p+40, w); wr_be16(buf+p+42, h);
    FILE *f=fopen(path, "wb"); fwrite(buf, 1, tot, f); fclose(f); free(buf);
}}

/* Harness calling avcam_aspect_patch with w21 = h at exact relative offsets:
 *   0x00: mov w21, w0; b +0x38 (into 0x23c688)
 *   0x08 (0x23c650): mov w0, #2; ret
 *   0x40 (0x23c688): 16 instructions of AVCAM_IN (64 B -> 0x40..0x7f)
 *   0x84 (0x23c6cc): mov w0, #6; ret */
static uint32_t run_avcam_patch(uint8_t *page, uint32_t h) {{
    typedef uint32_t (*fn_t)(uint32_t);
    return ((fn_t)(page + 0x100))(h);
}}

int main(void) {{
    int pass = 0, fail = 0;
    uint8_t *rx = (uint8_t *)mmap(NULL, 8192, PROT_READ | PROT_WRITE | PROT_EXEC,
                                  MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memcpy(rx, CAVE_B, sizeof(CAVE_B));
    __builtin___clear_cache((char *)rx, (char *)(rx + sizeof(CAVE_B)));

    typedef uint32_t (*probe_fn)(const char *);
    typedef uint32_t (*derive_fn)(const char *, size_t, char *, uint32_t);
    typedef void     (*assign_fn)(void *, const char *);
    probe_fn  fn_probe  = (probe_fn)(rx + {off_probe}u);
    derive_fn fn_derive = (derive_fn)(rx + {off_derive}u);
    assign_fn fn_assign = (assign_fn)(rx + {off_assign}u);

    /* 1. Real AArch64 syscall test of mp4_probe_boxaware_fd on >400KB-moov 5.7K & 6.9K MP4s */
    const char *p57 = "/tmp/w19_test_57k_240.mp4";
    const char *p69 = "/tmp/w19_test_69k_240.mp4";
    write_mp4(p57, 420 * 1024, 0x68766331u, 5760, 2400);
    write_mp4(p69, 520 * 1024, 0x61766331u, 6912, 2880);
    uint32_t r57 = fn_probe(p57);
    uint32_t r69 = fn_probe(p69);
    unlink(p57); unlink(p69);

    if ((r57 & 0x3fff) == 5760 && ((r57 >> 14) & 0x3fff) == 2400 && (r57 >> 28) == 2) pass++; else {{ fail++; fprintf(stderr, "r57=0x%x\\n", r57); }}
    if ((r69 & 0x3fff) == 6912 && ((r69 >> 14) & 0x3fff) == 2880 && (r69 >> 28) == 1) pass++; else {{ fail++; fprintf(stderr, "r69=0x%x\\n", r69); }}

    /* 2. Real AArch64 test of derive_proxy_ci (all 4 suffixes + lowercase /clip/) */
    char out[272];
    const char *m1 = "/av/private/m4root/clip/c0099.mp4";
    const char *exp[4] = {{
        "/av/private/m4root/SUB/c0099S03.MP4",
        "/av/private/m4root/SUB/c0099S01.MP4",
        "/av/private/m4root/SUB/c0099S02.MP4",
        "/av/private/m4root/SUB/c0099S04.MP4"
    }};
    for (uint32_t i = 0; i < 4; i++) {{
        memset(out, 0, sizeof(out));
        uint32_t ok = fn_derive(m1, strlen(m1), out, i);
        if (ok == 1 && strcmp(out, exp[i]) == 0) pass++; else {{ fail++; fprintf(stderr, "derive %u: ok=%u got='%s'\\n", i, ok, out); }}
    }}

    /* 3. Real AArch64 test of str_assign_cstr on heap libstdc++ std::string layout */
    struct {{ char *ptr; uint64_t len; uint64_t cap; uint64_t pad; }} s;
    char heap[128];
    s.ptr = heap; s.len = 0; s.cap = 127;
    fn_assign(&s, "/av/PRIVATE/M4ROOT/SUB/C0042S02.MP4");
    if (s.len == 35 && strcmp(heap, "/av/PRIVATE/M4ROOT/SUB/C0042S02.MP4") == 0) pass++; else fail++;

    /* 4. Real AArch64 execution of av-cam.bin 16-insn inline patch (0x23c688..0x23c6c7) */
    uint8_t *avp = rx + 4096;
    /* Place stock 0x23c650 @ avp+0x50, patch 0x23c688 @ avp+0x88, stock 0x23c6cc @ avp+0xcc */
    uint32_t *p50 = (uint32_t *)(avp + 0x50);
    p50[0] = 0x52800040u; /* mov w0, #2 */
    p50[1] = 0xd65f03c0u; /* ret */
    memcpy(avp + 0x88, AVCAM_IN, sizeof(AVCAM_IN));
    uint32_t *pcc = (uint32_t *)(avp + 0xcc);
    pcc[0] = 0x528000c0u; /* mov w0, #6 */
    pcc[1] = 0xd65f03c0u; /* ret */
    /* Trampoline @ avp+0x100: stp x21, x30, [sp, #-16]!; mov w21, w0; bl avp+0x88; ldp x21, x30, [sp], #16; ret */
    uint32_t *tr = (uint32_t *)(avp + 0x100);
    tr[0] = 0xa9bf7bf5u; /* stp x21, x30, [sp, #-16]! */
    tr[1] = 0x2a0003f5u; /* mov w21, w0 */
    tr[2] = 0x97ffffe0u; /* bl -0x80 (0x108 - 0x80 = 0x88) */
    tr[3] = 0xa8c17bf5u; /* ldp x21, x30, [sp], #16 */
    tr[4] = 0xd65f03c0u; /* ret */
    __builtin___clear_cache((char *)avp, (char *)(avp + 0x120));

    const uint32_t good_h[] = {{ 1280, 1600, 2400, 2560, 2880, 3840, 4608 }};
    for (size_t i = 0; i < 7; i++) {{
        uint32_t r = run_avcam_patch(avp, good_h[i]);
        if (r == 2) pass++; else {{ fail++; fprintf(stderr, "avcam h=%u -> %u\\n", good_h[i], r); }}
    }}
    const uint32_t bad_h[] = {{ 777, 1281, 1500, 2000, 3000, 4000, 5000 }};
    for (size_t i = 0; i < 7; i++) {{
        uint32_t r = run_avcam_patch(avp, bad_h[i]);
        if (r == 6) pass++; else {{ fail++; fprintf(stderr, "avcam bad h=%u -> %u\\n", bad_h[i], r); }}
    }}

    printf("Mission 1 REAL AArch64 ASM QEMU execution: %d passed, %d failed\\n", pass, fail);
    return fail ? 1 : 0;
}}
"""
    c_path = PF_DIR / "test_cave_asm_qemu.c"
    b_path = PF_DIR / "test_cave_asm_qemu_aarch64"
    c_path.write_text(c_src, encoding="ascii")
    subprocess.run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
        "-O2", "-static", "-Wall", "-Wextra", "-Werror", str(c_path), "-o", str(b_path),
    ], check=True)
    r = subprocess.run(["wsl", "--", WSL_QEMU, f"{WSL_PF}/{b_path.name}"], capture_output=True, text=True, check=True)
    print(r.stdout.strip())

if __name__ == "__main__":
    main()
