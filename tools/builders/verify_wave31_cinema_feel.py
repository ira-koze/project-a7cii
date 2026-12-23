#!/usr/bin/env python3
"""
verify_wave31_cinema_feel.py — Complete Independent Host + QEMU AArch64 + Visual PNG
                               + Selftest + WSL2 Layer-1 Coexistence Verifier for
                               Wave 31 Cinema Feel & Digital Slate:
                                 1. xpan_stills_c2_v1   (L36/37/38)
                                 2. frame_guides_c2_v1  (L36/37/38)
                                 3. digital_slate_c2_v1 (L36/37/38)

Strictly read-only on reference firmware / kit / upstream paths; writes ONLY under OUT_DIR.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

sys.dont_write_bytecode = True

_HERE = Path(__file__).resolve().parent
OUT_DIR = _HERE.parents[1]
LOCAL_SRC = OUT_DIR / "tools" / "src"
LOCAL_TST = OUT_DIR / "tools" / "tests"
OUT_C2 = OUT_DIR / "helper_c2"
OUT_PP = OUT_DIR / "helper_pp"
RENDERS_D = OUT_DIR / "renders"

_CANDS = [_HERE]
if os.environ.get("A7CII_MOD_ROOT"):
    _CANDS.append(Path(os.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
_CANDS.append(OUT_DIR.parents[1] / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _CANDS:
    if _p.is_dir() and str(_p) not in sys.path:
        sys.path.insert(0, str(_p))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import capstone as C  # noqa: E402

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
BENCH_DIR = MOD_ROOT / "qemu-bench"
KIT_CT6 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_C2 = KIT_CT6 / "helper_c2"
DEV_DIR = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP_P = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
APPFW_P = DEV_DIR / "nflasha15_unpacked" / "lib" / "appFw.so"

OUT_W, OUT_H = 640, 480

FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b(?:[bhsdqv](?:[0-9]|[12][0-9]|3[01])|fpcr|fpsr)\b")
FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)


def run(cmd, cwd=None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={r.returncode}): {' '.join(str(x) for x in cmd)}\n"
            f"STDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
    return r.stdout


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_rgb_png(path: Path, w: int, h: int, rgb: bytes) -> None:
    assert len(rgb) == w * h * 3
    rows = bytearray()
    stride = w * 3
    for y in range(h):
        rows.append(0)
        rows.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", zlib.compress(bytes(rows), 6))
        + _png_chunk(b"IEND", b"")
    )
    path.write_bytes(png)


def make_cinema_backdrop(w: int, h: int) -> bytes:
    out = bytearray(w * h * 3)
    for y in range(h):
        in_live = (48 <= y < 432)
        for x in range(w):
            if not in_live:
                r, g, b = 12, 14, 18
            else:
                gy = (y - 48) / 384.0
                gx = x / float(w)
                r = int(28 + 34 * (1.0 - gy) + 18 * gx)
                g = int(34 + 36 * (1.0 - gy) + 12 * (1.0 - gx))
                b = int(46 + 44 * (1.0 - gy))
                # Subtle studio cinema horizon & subject light pool
                dx = (x - w * 0.5) / 140.0
                dy = (y - 230.0) / 105.0
                d2 = dx * dx + dy * dy
                if d2 < 1.0:
                    boost = int(34 * (1.0 - d2))
                    r = min(255, r + boost)
                    g = min(255, g + int(boost * 0.85))
                    b = min(255, b + int(boost * 0.65))
            i = (y * w + x) * 3
            out[i], out[i + 1], out[i + 2] = r, g, b
    return bytes(out)


def composite_rgba4444_over_bg(rgba4444: bytes, bg_rgb: bytes) -> bytes:
    assert len(rgba4444) == OUT_W * OUT_H * 2
    out = bytearray(OUT_W * OUT_H * 3)
    for y in range(OUT_H):
        for x in range(OUT_W):
            oi = (y * OUT_W + x) * 3
            br, bg, bb = bg_rgb[oi], bg_rgb[oi + 1], bg_rgb[oi + 2]
            px, = struct.unpack_from("<H", rgba4444, (y * OUT_W + x) * 2)
            a4 = px & 0xF
            if a4 == 0:
                r, g, b = br, bg, bb
            elif a4 == 15:
                r = ((px >> 12) & 0xF) * 17
                g = ((px >>  8) & 0xF) * 17
                b = ((px >>  4) & 0xF) * 17
            else:
                sr = ((px >> 12) & 0xF) * 17
                sg = ((px >>  8) & 0xF) * 17
                sb = ((px >>  4) & 0xF) * 17
                r = (sr * a4 + br * (15 - a4) + 7) // 15
                g = (sg * a4 + bg * (15 - a4) + 7) // 15
                b = (sb * a4 + bb * (15 - a4) + 7) // 15
            out[oi], out[oi + 1], out[oi + 2] = r, g, b
    return bytes(out)


RENDER_XPAN_C = r"""
#define HOST_TEST 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xpan_stills_block.c"

/* Exact HOST_TEST stubs matching xpan_stills_block.c extern declarations */
struct data g_host_data;
u32  host_sysmode(void) { return 3u; }
u32  host_active_screen_id(void) { return 0u; }
void host_request_redraw(void) {}
int  host_cp_dma(u32 d, u64 a, u8 *b, u32 l) { (void)d;(void)a;(void)b;(void)l; return 0; }
int  host_cp_cache_inv(u64 a, u32 l) { (void)a;(void)l; return 0; }
int  host_dmm_alloc(void) { return 0; }
void host_dmm_free(void) {}
void host_sleep_retry(void) {}
int  host_devmem_open(void) { return 0; }
int  host_label_make(void) { return 1; }
int  host_get_offbitmap(struct host_offbmp *o) { (void)o; return 0; }
void host_gperm_finish(void) {}
void host_force_full_dirty(void *g) { (void)g; }
u32  host_stock_draw_fb(void *g, int r) { (void)g;(void)r; return 1u; }
u64  host_monotonic_ms(void) { return 1000ULL; }
u32  host_creative_look(u32 *inh) { if (inh) *inh = 1u; return 0xFFu; }
int  host_peer_state(u32 id, u32 *a, u32 *b, u32 *c, u32 *d, u32 *e, u32 *f) {
    (void)id;(void)a;(void)b;(void)c;(void)d;(void)e;(void)f; return 0;
}
int  host_fg_probe(u32 *a, u32 *b, u32 *c, u32 *d, u32 *e, fg_render_fn_t *fn) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)fn; return 0;
}
u32  host_scope_fc_active(u32 sm) { (void)sm; return 0u; }
int  host_scope_state(u32 *m, u32 *c) { (void)m;(void)c; return 0; }
u32  host_ff60p_mode(void) { return 0u; }
u32  host_mlut_mode(void) { return 0u; }
u32  host_pixel_shift_mode(void) { return 0u; }
u32  host_wake_heal_pending(void) { return 0u; }
int  host_w15_toast_mailbox(u32 i, u32 *a, u32 *b, u32 *c, char t[36]) { (void)i;(void)a;(void)b;(void)c;(void)t; return 0; }
int  host_fcrk_hud_pill(u32 *a, u32 *b, u32 *c, char t[36]) { (void)a;(void)b;(void)c;(void)t; return 0; }
int  host_sfx_ghost(const u8 **y, u32 *s) { (void)y;(void)s; return 0; }
void host_cinema_telem(u32 sm, u32 pk, struct xpan_cinema_telem *o) { (void)sm;(void)pk; memset(o, 0, sizeof(*o)); }
u32  host_proxy_rec_on(void) { return 0u; }
u32  host_movie_120p_active(void) { return 0u; }
u32  host_rec_active(void) { return 1u; }
int  host_peer_hyp(struct w24_hyp_peer *o) { (void)o; return 0; }
int  host_peer_ettr(struct w24_ettr_peer *o) { (void)o; return 0; }
slate_render_fn_t  host_peer_slate(void)  { return 0; }
astro_render_fn_t  host_peer_astro(void)  { return 0; }
ffx_render_fn_t    host_peer_ffx(void)    { return 0; }
ghost_render_fn_t  host_peer_ghost(void)  { return 0; }
audio_render_fn_t  host_peer_audio(void)  { return 0; }
vitals_render_fn_t host_peer_vitals(void) { return 0; }
fiz_render_fn_t    host_peer_fiz(void)    { return 0; }

static void draw_sony_hud_bars(u16 *fb, u32 w) {
    for (u32 y = 14u; y < 26u; y++) {
        for (u32 x = 24u; x < 120u; x++) fb[y * w + x] = 0xFFFFu;
        for (u32 x = 520u; x < 616u; x++) fb[y * w + x] = 0xFFFFu;
    }
    for (u32 y = 446u; y < 460u; y++) {
        for (u32 x = 40u; x < 160u; x++) fb[y * w + x] = 0xFFFFu;
        for (u32 x = 250u; x < 390u; x++) fb[y * w + x] = 0xFFFFu;
        for (u32 x = 480u; x < 600u; x++) fb[y * w + x] = 0xFFFFu;
    }
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    enum { W = 640, H = 480 };
    u16 *fb = (u16 *)calloc(W * H, sizeof(u16));
    if (!fb) return 3;
    draw_sony_hud_bars(fb, W);
    /* Call the REAL xpan_paint_rec_tally_frame() directly from xpan_stills_block.c! */
    xpan_paint_rec_tally_frame(fb, W, H, W, 1u);
    char p[512];
    snprintf(p, sizeof(p), "%s/xpan_rec_tally_640x480.rgba4444", argv[1]);
    FILE *fp = fopen(p, "wb");
    if (!fp) return 4;
    (void)fwrite(fb, sizeof(u16), W * H, fp);
    fclose(fp);
    free(fb);
    printf("ARM64_XPAN_RENDER_OK\n");
    return 0;
}
"""

RENDER_FG_C = r"""
#define HOST_TEST 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_guides_block.c"

struct fg_data g_fg_host_data;
fg_u32 host_fg_sysmode(void) { return 3u; }
void   host_fg_request_redraw(void) {}
fg_u32 host_fg_label_make(void) { g_fg_host_data.label_id = 0x01000001u; return 1u; }

static void draw_sony_hud_bars(unsigned short *fb, unsigned int w) {
    for (unsigned int y = 14u; y < 26u; y++) {
        for (unsigned int x = 24u; x < 120u; x++) fb[y * w + x] = 0xFFFFu;
        for (unsigned int x = 520u; x < 616u; x++) fb[y * w + x] = 0xFFFFu;
    }
    for (unsigned int y = 446u; y < 460u; y++) {
        for (unsigned int x = 40u; x < 160u; x++) fb[y * w + x] = 0xFFFFu;
        for (unsigned int x = 250u; x < 390u; x++) fb[y * w + x] = 0xFFFFu;
        for (unsigned int x = 480u; x < 600u; x++) fb[y * w + x] = 0xFFFFu;
    }
}

static void write_raw(const char *dir, const char *name, const unsigned short *fb, unsigned int w, unsigned int h) {
    char p[512];
    snprintf(p, sizeof(p), "%s/%s", dir, name);
    FILE *fp = fopen(p, "wb");
    if (!fp) exit(1);
    if (fwrite(fb, sizeof(unsigned short), (size_t)w * (size_t)h, fp) != (size_t)w * (size_t)h) exit(1);
    fclose(fp);
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    const char *dir = argv[1];
    enum { W = 640, H = 480 };
    unsigned short *fb = (unsigned short *)calloc(W * H, sizeof(unsigned short));
    if (!fb) return 3;

    /* Overlay Dual 16:9 + 9:16 onto real ARM64 REC Tally Frame dump (proves zero tally overwrite!) */
    char tp[512];
    snprintf(tp, sizeof(tp), "%s/xpan_rec_tally_640x480.rgba4444", dir);
    FILE *tfp = fopen(tp, "rb");
    if (!tfp) return 4;
    if (fread(fb, sizeof(unsigned short), W * H, tfp) != W * H) return 5;
    fclose(tfp);

    memset(&g_fg_host_data, 0, sizeof(g_fg_host_data));
    fg_commit(3213u); /* Dual 16:9 + 9:16 */
    fg_matte_commit(3236u); /* 50% Matte */
    fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u);
    write_raw(dir, "fg_dual_16_9_9_16_640x480.rgba4444", fb, W, H);

    /* Triple-Delivery 3:2 + 2.39 + 9:16 (50% matte) + Sony HUD */
    memset(&g_fg_host_data, 0, sizeof(g_fg_host_data));
    fg_commit(3214u); /* 3:2 + 2.39 + 9:16 */
    fg_matte_commit(3236u); /* 50% Matte */
    memset(fb, 0, W * H * sizeof(unsigned short));
    draw_sony_hud_bars(fb, W);
    fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u);
    write_raw(dir, "fg_triple_3_2_239_9_16_640x480.rgba4444", fb, W, H);

    free(fb);
    printf("ARM64_FG_RENDER_OK\n");
    return 0;
}
"""


def get_xpan_pool_txt() -> str:
    src = (_HERE / "build_xpan_stills_v1.py").read_text(encoding="utf-8")
    marker = "pool_txt, xpan_labels, hud_labels = make_pool_header_text()"
    idx = src.index(marker) + len(marker)
    ns = {"__file__": str(_HERE / "build_xpan_stills_v1.py"), "__name__": "_xpan_pool_extract"}
    exec(compile(src[:idx], str(_HERE / "build_xpan_stills_v1.py"), "exec"), ns)
    return ns["pool_txt"]


def audit_all_9_so_and_selftest() -> dict:
    # Load c2_level_run dynamically
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    designs = ("xpan_stills_c2_v1", "frame_guides_c2_v1", "digital_slate_c2_v1")
    results = {}

    for des in designs:
        results[des] = {}
        for lv in (36, 37, 38):
            so_p = OUT_C2 / f"libJit_c2_level{lv}_{des}.so"
            raw = so_p.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            assert len(raw) <= 65520, f"{so_p.name} > 65,520 B: {len(raw)}"
            assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1

            e_shoff, = struct.unpack_from("<Q", raw, 0x28)
            e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
            shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
            dynstr = b""
            dyn = dynsym = text_sec = None
            for i in range(e_shnum):
                sh = e_shoff + i * e_shent
                nm_o, _, _, addr, off, sz = struct.unpack_from("<IIQQQQ", raw, sh)
                nm = raw[shstr_off + nm_o : raw.index(b"\x00", shstr_off + nm_o)].decode("ascii", "ignore")
                if nm == ".dynstr": dynstr = raw[off : off + sz]
                elif nm == ".dynamic": dyn = (off, sz)
                elif nm == ".dynsym": dynsym = (off, sz)
                elif nm == ".text": text_sec = (addr, off, sz)
            assert dyn and text_sec
            soname = ""
            for off in range(dyn[0], dyn[0] + dyn[1], 16):
                tag, val = struct.unpack_from("<qQ", raw, off)
                if tag == 14:
                    soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
                assert tag != 1, f"DT_NEEDED found in {so_p.name}"
            assert soname == "libJit.so", f"Wrong DT_SONAME={soname!r}"
            if dynsym:
                for off in range(dynsym[0], dynsym[0] + dynsym[1], 24):
                    st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
                    if st_name and st_shndx == 0:
                        raise AssertionError(f"Undef dynsym in {so_p.name}")

            insns = list(md.disasm(raw[text_sec[1] : text_sec[1] + text_sec[2]], text_sec[0]))
            for idx, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not FP_SIMD_REG_RE.search(ins.op_str.lower()), f"FP/SIMD in {so_p.name}: {mn} {ins.op_str}"
                assert not mn.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE in {so_p.name}: {mn}"
                if lv == 36 and mn == "svc":
                    win = " ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
                    assert "#0x44" not in win and "#68" not in win, f"pwrite64 in L36 {so_p.name}"
            for off in range(0, len(raw) - 3, 4):
                w, = struct.unpack_from("<I", raw, off)
                assert w not in FORBIDDEN_NVRAM_U32, f"Forbidden NVRAM addr 0x{w:08x} in {so_p.name}"

            # c2_level_run --selftest
            mod.PINS[(lv, des)] = sha
            mod.install()
            mod.R.LIB_SHA256 = sha
            done = mod.R.selftest(raw)
            assert len(done) == 36, f"Selftest failed for {so_p.name}: {len(done)}/36"

            results[des][str(lv)] = {
                "so": so_p.name,
                "bytes": len(raw),
                "sha256": sha,
                "dt_soname": soname,
                "loader_insns": len(insns),
                "fp_simd": 0,
                "lse": 0,
                "l36_pwrite64": 0,
                "nvram_addrs": 0,
                "selftest": "36/36",
            }
            print(f"  [AUDIT+SELFTEST PASS] {so_p.name}: {len(raw):,} B, 0 FP/SIMD, 0 LSE, 36/36, SHA={sha}")
    return results


def run_host_and_qemu_unit_tests_and_renders(L1, qemu_bin: Path) -> tuple[dict, dict]:
    RENDERS_D.mkdir(parents=True, exist_ok=True)
    # Import builders ONLY to generate exact Ver. 2.01 pool headers into temp dir (read-only on firmware)
    sys.path.insert(0, str(_HERE))
    import build_digital_slate_v1 as b_sl  # type: ignore
    import build_frame_guides_v1 as b_fg   # type: ignore
    xpan_pool_txt = get_xpan_pool_txt()

    unit_report = {}
    render_report = {}

    with tempfile.TemporaryDirectory(prefix="w31cf_") as td_s:
        td = Path(td_s)
        dump_d = td / "raw_renders"
        dump_d.mkdir()

        # Copy all local sources/tests into td
        for fn in (
            "ux_toast_bus.h", "wave24_frontier_peer.h",
            "digital_slate_core.h", "digital_slate_block.c",
            "frame_guides_core.h", "frame_guides_block.c",
            "xpan_stills_block.c",
        ):
            (td / fn).write_text((LOCAL_SRC / fn).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")
        for fn in ("test_digital_slate_v1.c", "test_frame_guides_v1.c", "test_xpan_stills_v1.c"):
            (td / fn).write_text((LOCAL_TST / fn).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")

        # Generate exact pool headers from Ver. 2.01 firmware
        b_sl.build_pool_header(td / "digital_slate_pool.h")
        fg_pool_txt, _ = b_fg.build_pool_header_text()
        (td / "frame_guides_pool.h").write_text(fg_pool_txt, encoding="ascii", newline="\n")
        (td / "xpan_stills_pool.h").write_text(xpan_pool_txt, encoding="ascii", newline="\n")

        # ------------------------------------------------------------------
        # 1. digital_slate_c2_v1: Host x86_64 + WSL2 QEMU ARM64 + Render Dump
        # ------------------------------------------------------------------
        sl_host = td / "test_digital_slate_host.exe"
        sl_a64 = td / "test_digital_slate_a64"
        sl_json_h = td / "sl_json_host"
        sl_json_q = td / "sl_json_qemu"
        sl_json_h.mkdir()
        sl_json_q.mkdir()
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_digital_slate_v1.c"), "-o", str(sl_host)])
        out_h = run([str(sl_host), str(sl_json_h)]).strip()
        assert "ALL " in out_h and "HOST ASSERTIONS PASSED" in out_h
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl",
             "-mcpu=cortex_a53", "-static", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_digital_slate_v1.c"), "-o", str(sl_a64)])
        out_q = run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(sl_a64),
            L1.win_to_wsl_path(sl_json_q), "--dump-renders", L1.win_to_wsl_path(dump_d),
        ]).strip()
        assert "ALL " in out_q and "HOST ASSERTIONS PASSED" in out_q
        assert len(list(sl_json_q.glob("*_SLATE.JSON"))) >= 2
        unit_report["digital_slate_c2_v1"] = {"host_x86_64": out_h, "qemu_aarch64": out_q}
        print(f"  [UNIT PASS] digital_slate host: {out_h} | qemu_a64: {out_q}")

        # ------------------------------------------------------------------
        # 2. frame_guides_c2_v1: Host x86_64 + WSL2 QEMU ARM64
        # ------------------------------------------------------------------
        fg_host = td / "test_frame_guides_host.exe"
        fg_a64 = td / "test_frame_guides_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-DHOST_TEST", "-I", str(td), str(td / "test_frame_guides_v1.c"), "-o", str(fg_host)])
        out_h = run([str(fg_host)]).strip()
        assert "ALL " in out_h and "HOST ASSERTIONS PASSED" in out_h
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl",
             "-mcpu=cortex_a53", "-static", "-O2", "-Wall", "-Wextra", "-Werror",
             "-DHOST_TEST", "-I", str(td), str(td / "test_frame_guides_v1.c"), "-o", str(fg_a64)])
        out_q = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(fg_a64)]).strip()
        assert "ALL " in out_q and "HOST ASSERTIONS PASSED" in out_q
        unit_report["frame_guides_c2_v1"] = {"host_x86_64": out_h, "qemu_aarch64": out_q}
        print(f"  [UNIT PASS] frame_guides  host: {out_h} | qemu_a64: {out_q}")

        # ------------------------------------------------------------------
        # 3. xpan_stills_c2_v1: Host x86_64 + WSL2 QEMU ARM64
        # ------------------------------------------------------------------
        xp_host = td / "test_xpan_stills_host.exe"
        xp_a64 = td / "test_xpan_stills_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", "-DHOST_TEST", "-I", str(td),
             str(td / "test_xpan_stills_v1.c"), str(td / "frame_guides_block.c"), "-o", str(xp_host)])
        out_h = run([str(xp_host), str(CPAPP_P), str(APPFW_P)]).strip()
        assert "ALL " in out_h and "HOST ASSERTIONS PASSED" in out_h
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl",
             "-mcpu=cortex_a53", "-static", "-O2", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", "-DHOST_TEST", "-I", str(td),
             str(td / "test_xpan_stills_v1.c"), str(td / "frame_guides_block.c"), "-o", str(xp_a64)])
        out_q = run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(xp_a64),
            L1.win_to_wsl_path(CPAPP_P), L1.win_to_wsl_path(APPFW_P),
        ]).strip()
        assert "ALL " in out_q and "HOST ASSERTIONS PASSED" in out_q
        unit_report["xpan_stills_c2_v1"] = {"host_x86_64": out_h, "qemu_aarch64": out_q}
        print(f"  [UNIT PASS] xpan_stills   host: {out_h} | qemu_a64: {out_q}")

        # ------------------------------------------------------------------
        # 4. Real ARM64 Visual Render Drivers (xpan_stills_block.c + frame_guides_block.c!)
        # ------------------------------------------------------------------
        xdrv_c = td / "render_xpan.c"
        xdrv_a64 = td / "render_xpan_a64"
        xdrv_c.write_text(RENDER_XPAN_C, encoding="utf-8", newline="\n")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl",
             "-mcpu=cortex_a53", "-static", "-O2", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", "-I", str(td), str(xdrv_c), "-o", str(xdrv_a64)])
        out_rx = run(["wsl", "-d", "Ubuntu", "--",
                      L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(xdrv_a64),
                      L1.win_to_wsl_path(dump_d)]).strip()
        assert "ARM64_XPAN_RENDER_OK" in out_rx

        fdrv_c = td / "render_fg.c"
        fdrv_a64 = td / "render_fg_a64"
        fdrv_c.write_text(RENDER_FG_C, encoding="utf-8", newline="\n")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl",
             "-mcpu=cortex_a53", "-static", "-O2", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", "-I", str(td), str(fdrv_c), "-o", str(fdrv_a64)])
        out_rf = run(["wsl", "-d", "Ubuntu", "--",
                      L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(fdrv_a64),
                      L1.win_to_wsl_path(dump_d)]).strip()
        assert "ARM64_FG_RENDER_OK" in out_rf

        # Composite & mathematically verify all 5 ARM64 renders!
        bg = make_cinema_backdrop(OUT_W, OUT_H)
        specs = [
            ("xpan_rec_tally", "xpan_rec_tally_640x480.rgba4444", "xpan_rec_tally_frame.png"),
            ("frame_guides_dual", "fg_dual_16_9_9_16_640x480.rgba4444", "frame_guides_dual_16_9_9_16.png"),
            ("frame_guides_triple", "fg_triple_3_2_239_9_16_640x480.rgba4444", "frame_guides_triple_3_2_239_9_16.png"),
            ("digital_slate_flash", "slate_flash_640x480.rgba4444", "digital_slate_clap_flash.png"),
            ("digital_slate_hold", "slate_hold_640x480.rgba4444", "digital_slate_2s_hold.png"),
        ]
        for key, raw_fn, png_fn in specs:
            raw_b = (dump_d / raw_fn).read_bytes()
            assert len(raw_b) == OUT_W * OUT_H * 2
            top_tally = bot_tally = tally_px = dual_hair = dual_safe = slate_top_ov = slate_bot_ov = nz = 0
            for y in range(OUT_H):
                for x in range(OUT_W):
                    px, = struct.unpack_from("<H", raw_b, (y * OUT_W + x) * 2)
                    if px == 0:
                        continue
                    nz += 1
                    if px == 0xF22F:
                        tally_px += 1
                        if y < 48: top_tally += 1
                        if y >= 432: bot_tally += 1
                    if px == 0x9FF5: dual_hair += 1
                    if px == 0xFFF4: dual_safe += 1
                    if key.startswith("digital_slate"):
                        if y < 48: slate_top_ov += 1
                        if y >= 432: slate_bot_ov += 1
            if key == "xpan_rec_tally":
                assert top_tally == 0 and bot_tally == 0 and tally_px > 5000
            elif key == "frame_guides_dual":
                assert top_tally == 0 and bot_tally == 0 and tally_px > 5000
                assert dual_hair > 200 and dual_safe > 500
            elif key == "frame_guides_triple":
                assert dual_hair > 1500 and dual_safe > 500
            elif key.startswith("digital_slate"):
                assert slate_top_ov == 0 and slate_bot_ov == 0 and nz > 180000
            write_rgb_png(RENDERS_D / png_fn, OUT_W, OUT_H, composite_rgba4444_over_bg(raw_b, bg))
            render_report[key] = {
                "png": f"renders/{png_fn}",
                "nonzero_px": nz,
                "tally_crimson_px": tally_px,
                "tally_bar_overlap_px": top_tally + bot_tally,
                "dual_hair_0x9ff5_px": dual_hair,
                "dual_safe_0xfff4_px": dual_safe,
                "slate_bar_overlap_px": slate_top_ov + slate_bot_ov,
            }
            print(f"  [RENDER PASS] {png_fn}: nz={nz}, tally={tally_px}, dual_hair={dual_hair}, dual_safe={dual_safe}, bar_ov={top_tally+bot_tally+slate_top_ov+slate_bot_ov}")

    return unit_report, render_report


def run_layer1_coexistence(L1) -> dict:
    # Strictly redirect Layer-1 & CP cache dirs inside OUT_DIR/_l1_cache so $SRC stays 100% read-only!
    import cp_state_builder  # type: ignore
    l1_cache = OUT_DIR / "_l1_cache"
    l1_cache.mkdir(parents=True, exist_ok=True)
    L1.CACHE_DIR = l1_cache
    cp_state_builder.CACHE_DIR = l1_cache

    audio_c2  = MOD_ROOT / "wave31_pro_audio" / "out" / "helper_c2"
    vitals_c2 = MOD_ROOT / "wave31_cinema_vitals" / "out" / "helper_c2"
    fiz_c2    = MOD_ROOT / "wave31_cine_fiz" / "out" / "helper_c2"

    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",        "so_path": str(KIT_C2 / "libJit_c2_level19_cinema_lab_c2_v1.so")},
        {"level": 16, "design": "xpan_cp_c2_v1",           "so_path": str(KIT_C2 / "libJit_c2_level16_xpan_cp_c2_v1.so")},
        {"level": 37, "design": "scope_osd_c2_v1",         "so_path": str(KIT_C2 / "libJit_c2_level37_scope_osd_c2_v1.so")},
        {"level": 37, "design": "frame_guides_c2_v1",      "so_path": str(OUT_C2 / "libJit_c2_level37_frame_guides_c2_v1.so")},
        {"level": 37, "design": "xpan_stills_c2_v1",       "so_path": str(OUT_C2 / "libJit_c2_level37_xpan_stills_c2_v1.so")},
        {"level": 37, "design": "digital_slate_c2_v1",     "so_path": str(OUT_C2 / "libJit_c2_level37_digital_slate_c2_v1.so")},
        {"level": 37, "design": "pro_audio_lab_c2_v1",     "so_path": str(audio_c2 / "libJit_c2_level37_pro_audio_lab_c2_v1.so")},
        {"level": 37, "design": "cinema_vitals_c2_v1",     "so_path": str(vitals_c2 / "libJit_c2_level37_cinema_vitals_c2_v1.so")},
        {"level": 37, "design": "cine_fiz_cue_c2_v1",      "so_path": str(fiz_c2 / "libJit_c2_level37_cine_fiz_cue_c2_v1.so")},
        {"level": 37, "design": "cinema_lab_label_c2_v1",  "so_path": str(KIT_C2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so")},
    ]
    check36_steps = [
        {"level": 36, "design": "scope_osd_c2_v1",         "so_path": str(KIT_C2 / "libJit_c2_level36_scope_osd_c2_v1.so")},
        {"level": 36, "design": "frame_guides_c2_v1",      "so_path": str(OUT_C2 / "libJit_c2_level36_frame_guides_c2_v1.so")},
        {"level": 36, "design": "xpan_stills_c2_v1",       "so_path": str(OUT_C2 / "libJit_c2_level36_xpan_stills_c2_v1.so")},
        {"level": 36, "design": "digital_slate_c2_v1",     "so_path": str(OUT_C2 / "libJit_c2_level36_digital_slate_c2_v1.so")},
        {"level": 36, "design": "pro_audio_lab_c2_v1",     "so_path": str(audio_c2 / "libJit_c2_level36_pro_audio_lab_c2_v1.so")},
        {"level": 36, "design": "cinema_vitals_c2_v1",     "so_path": str(vitals_c2 / "libJit_c2_level36_cinema_vitals_c2_v1.so")},
        {"level": 36, "design": "cine_fiz_cue_c2_v1",      "so_path": str(fiz_c2 / "libJit_c2_level36_cine_fiz_cue_c2_v1.so")},
        {"level": 36, "design": "cinema_lab_label_c2_v1",  "so_path": str(KIT_C2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so")},
    ]
    putback_steps = [
        {"level": 38, "design": "cinema_lab_label_c2_v1",  "so_path": str(KIT_C2 / "libJit_c2_level38_cinema_lab_label_c2_v1.so")},
        {"level": 38, "design": "cine_fiz_cue_c2_v1",      "so_path": str(fiz_c2 / "libJit_c2_level38_cine_fiz_cue_c2_v1.so")},
        {"level": 38, "design": "cinema_vitals_c2_v1",     "so_path": str(vitals_c2 / "libJit_c2_level38_cinema_vitals_c2_v1.so")},
        {"level": 38, "design": "pro_audio_lab_c2_v1",     "so_path": str(audio_c2 / "libJit_c2_level38_pro_audio_lab_c2_v1.so")},
        {"level": 38, "design": "digital_slate_c2_v1",     "so_path": str(OUT_C2 / "libJit_c2_level38_digital_slate_c2_v1.so")},
        {"level": 38, "design": "xpan_stills_c2_v1",       "so_path": str(OUT_C2 / "libJit_c2_level38_xpan_stills_c2_v1.so")},
        {"level": 38, "design": "frame_guides_c2_v1",      "so_path": str(OUT_C2 / "libJit_c2_level38_frame_guides_c2_v1.so")},
        {"level": 38, "design": "scope_osd_c2_v1",         "so_path": str(KIT_C2 / "libJit_c2_level38_scope_osd_c2_v1.so")},
        {"level": 17, "design": "xpan_cp_c2_v1",           "so_path": str(KIT_C2 / "libJit_c2_level17_xpan_cp_c2_v1.so")},
        {"level": 20, "design": "cinema_lab_c2_v1",        "so_path": str(KIT_C2 / "libJit_c2_level20_cinema_lab_c2_v1.so")},
    ]

    for st in (*apply_steps, *check36_steps, *putback_steps):
        assert Path(st["so_path"]).is_file(), f"Missing companion .so: {st['so_path']}"

    report = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        unpacked_201=_paths.UNPACKED_DIR,
        test_reapply=True,
        run_menu_walker=True,
    )
    rep_p = OUT_DIR / "wave31_cinema_feel_layer1_report.json"
    rep_p.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"  [LAYER-1 COEXISTENCE] all_ok={report.get('all_ok')} "
          f"putback_clean={report.get('putback_clean')} "
          f"leaks={report.get('live_leaf_row_leaks', {}).get('leaks_count')} "
          f"bounds_ok={report.get('menu_list_bounds', {}).get('ok')} "
          f"pb_callbacks={len(report.get('pb_callbacks', []))}")
    assert report.get("all_ok") is True, f"Layer-1 coexistence failed: {json.dumps(report, indent=2)[:2000]}"
    pc = report.get("putback_clean")
    assert isinstance(pc, dict) and pc.get("steps") == pc.get("steps_ok") and pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0, (
        f"Layer-1 putback_clean check failed: {pc}"
    )
    assert report.get("live_leaf_row_leaks", {}).get("leaks_count") == 0, "Live-leaf row leaks detected!"
    assert report.get("menu_list_bounds", {}).get("ok") is True, "Menu list bounds failed!"
    return report


def main():
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    qemu_bin, _ = L1.ensure_guest_binaries(PY)

    print("=== Phase 1: Full ELF + Capstone ISA + c2_level_run --selftest (9 .so binaries) ===")
    so_audit = audit_all_9_so_and_selftest()

    print("=== Phase 2: Host x86_64 + WSL2 QEMU AArch64 Unit Tests & Visual PNG Renders ===")
    unit_rep, render_rep = run_host_and_qemu_unit_tests_and_renders(L1, qemu_bin)

    print("=== Phase 3: WSL2 Layer-1 QEMU Full Coexistence Suite (10-Module Wave 31 Stack) ===")
    l1_rep = run_layer1_coexistence(L1)

    summary = {
        "wave": "31",
        "suite": "Wave 31 Cinema Feel & Digital Slate (xpan_stills + frame_guides + digital_slate)",
        "all_ok": True,
        "binaries": so_audit,
        "unit_tests": unit_rep,
        "renders": render_rep,
        "layer1_coexistence": {
            "all_ok": l1_rep.get("all_ok"),
            "putback_clean": l1_rep.get("putback_clean"),
            "apply_steps_passed": sum(1 for x in l1_rep.get("apply_steps", []) if x.get("ok")),
            "apply_steps_total": len(l1_rep.get("apply_steps", [])),
            "check36_passed": sum(1 for x in l1_rep.get("check36_steps", []) if x.get("ok")),
            "check36_total": len(l1_rep.get("check36_steps", [])),
            "putback_passed": sum(1 for x in l1_rep.get("putback_steps", []) if x.get("ok")),
            "putback_total": len(l1_rep.get("putback_steps", [])),
            "pb_callbacks_tested": len(l1_rep.get("pb_callbacks", [])),
            "live_leaf_row_leaks": l1_rep.get("live_leaf_row_leaks", {}).get("leaks_count"),
            "live_leaves_checked": l1_rep.get("live_leaf_row_leaks", {}).get("live_leaves_checked"),
            "live_rows_checked": l1_rep.get("live_leaf_row_leaks", {}).get("live_rows_checked"),
            "menu_list_bounds_ok": l1_rep.get("menu_list_bounds", {}).get("ok"),
            "max_tab0_group_items": l1_rep.get("menu_list_bounds", {}).get("max_tab0_group_items"),
            "cont_008_children": l1_rep.get("menu_list_bounds", {}).get("cont_008_children"),
            "host_wall_ms": l1_rep.get("host_wall_ms"),
        },
    }
    sum_p = OUT_DIR / "wave31_cinema_feel_verify_report.json"
    sum_p.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"\nALL VERIFICATION GATES PASSED! Wrote {sum_p}")


if __name__ == "__main__":
    main()
