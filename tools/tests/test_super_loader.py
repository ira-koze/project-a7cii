#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii contributors
SPDX-License-Identifier: GPL-3.0-only

test_super_loader.py — Wave 45 Track 2 Comprehensive Verification Suite

Covers:
  1. C batch parser & executor (`tools/src/super_loader_c2.c` under `-Wall -Wextra -Werror`):
     valid multi-step execution, header/CRC32/SHA-256/ELF64 tamper rejection before Step 1,
     stop-on-first-refusal, UNDO INCOMPLETE hard stop, multi-chunk reassembly, and guaranteed
     `/tmp_wbshd/a7cii_batch.bin` unlink on every exit path (plus real AArch64 `DT_INIT_ARRAY`
     & persistent `pb_make_block` `mmap` survival under WSL2 QEMU when available).
  2. Built `libJit_c2_level37_super_loader_c2_v1.so` binary & Capstone audit (`<= 32 KiB`).
  3. USB transport timeout plumbing (`20,000 ms` step, `60,000 ms` batch/large `GET_FILE2`,
     `90,000 ms` Pilot-AP atomic flash).
  4. Wire-transmit `device._sequence` accounting + `drain_stale_answers()` recovery after a
     delayed `SET_FILE2` read timeout (zero `sequence N != expected N+1` cascade during `remove()`).
  5. `USB_TIMEOUT` vs `TARGET_PROCESS_CRASH` diagnostic classification.
  6. Session-scoped 5-partition identity cache (`version.txt` 19 B keepalive on forward Steps 2..N;
     100% full 5-partition SHA-256 verification on Step 1 and all Put-Back / recovery / clear checks).
  7. `tools/super_session.py` end-to-end simulated-camera execution, multi-chunk staging,
     stop-on-first-refusal, and `--legacy-step-by-step` fallback.
  8. Put-Back two-pass recovery & comparator regression verification.
"""
from __future__ import annotations

import hashlib
import importlib.util
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path
from typing import Any

sys.dont_write_bytecode = True

TESTS_DIR = Path(__file__).resolve().parent
TOOLS_DIR = TESTS_DIR.parent
BUILDERS_DIR = TOOLS_DIR / "builders"
for _p in (str(TOOLS_DIR), str(BUILDERS_DIR), str(TESTS_DIR)):
    if _p not in sys.path:
        sys.path.insert(0, _p)

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import build_super_loader_v1 as bsl  # noqa: E402
import camera_identity_gate as cig  # noqa: E402
import super_session as ss  # noqa: E402

_HAS_ZIGLANG = importlib.util.find_spec("ziglang") is not None
_HAS_CAPSTONE = importlib.util.find_spec("capstone") is not None
_HAS_ZIG_AND_CAPSTONE = _HAS_ZIGLANG and _HAS_CAPSTONE
_HAS_UPSTREAM_CT6 = (
    importlib.util.find_spec("ct6_level1_run") is not None
    and importlib.util.find_spec("c2_level_run") is not None
    and (
        importlib.util.find_spec("Cryptodome") is not None
        or importlib.util.find_spec("Crypto") is not None
    )
)


def _host_c_compiler_cmd() -> list[str] | None:
    if _HAS_ZIGLANG:
        return [str(_paths.PY), "-B", "-m", "ziglang", "cc"]
    for cand in ("gcc", "cc", "clang"):
        found = shutil.which(cand)
        if found:
            return [found]
    return None


def _ensure_ct6_and_pmca():
    import ct6_level1_run as R  # type: ignore

    R.c.use_pmca()
    return R.c, R


def _make_minimal_aarch64_elf(tag_byte: int) -> bytes:
    buf = bytearray(160)
    # ELF64 LE ET_DYN EM_AARCH64 with 1 RX PT_LOAD (e_ident = 16 bytes: 4 + 4 + 8)
    struct.pack_into(
        "<4sBBBB8sHHIQQQIHHHHHH",
        buf,
        0,
        b"\x7fELF",
        2,
        1,
        1,
        0,
        b"\x00" * 8,
        3,
        183,
        1,
        0,
        64,
        0,
        0,
        64,
        56,
        1,
        0,
        0,
        0,
    )
    struct.pack_into("<IIQQQQQQ", buf, 64, 1, 5, 0, 0, 0, 160, 160, 4096)
    struct.pack_into("<I", buf, 128, 0xD65F03C0)  # ret
    buf[132] = tag_byte & 0xFF
    return bytes(buf)


def _make_synthetic_identity_map() -> dict[bytes, bytes]:
    """Build synthetic bytes only for negative tests; real Ver. 2.01 probes come from local kit/unpacked."""
    out: dict[bytes, bytes] = {}
    for p in cig.IDENTITY_PROBES:
        if p.expected_ascii is not None:
            raw = (p.expected_ascii + "\n").encode("ascii")
            if len(raw) == p.expected_len and hashlib.sha256(raw).hexdigest() == p.expected_sha256:
                out[p.wire_path] = raw
    return out


class TestWave45Track2SuperLoaderAndUsbHardening(unittest.TestCase):
    def test_00_clean_room_archive_packing_tamper_chunks_and_report_parsing(self) -> None:
        """Pure-Python clean-room verification of AC2B v1 packing, multi-chunk splitting, tamper rejection & report parsing."""
        specs = [
            (13, "dmmwb4688_c2_v1", _make_minimal_aarch64_elf(1), ss.SUPER_STEP_FLAG_SOFT_OK),
            (5, "ogsq_c2_v1", _make_minimal_aarch64_elf(2), 0),
            (16, "outsz2560_c2_v1", _make_minimal_aarch64_elf(3), 0),
        ]
        arch, chunks = ss.pack_batch_archive(specs, max_chunk_bytes=256)
        self.assertGreater(len(chunks), 2)
        self.assertEqual(chunks[0][0], ss.BATCH_WIRE_PATH)
        self.assertEqual(chunks[1][0], b"../../tmp_wbshd/a7cii_batch.01")
        self.assertEqual(b"".join(part for _wp, part in chunks), arch)

        parsed = ss.unpack_and_verify_batch_archive(arch)
        self.assertEqual(parsed["step_count"], 3)
        self.assertEqual(parsed["chunk_count"], len(chunks))
        self.assertEqual([s["design"] for s in parsed["steps"]], ["dmmwb4688_c2_v1", "ogsq_c2_v1", "outsz2560_c2_v1"])

        for byte_idx in (0, 22, len(arch) - 4):
            mutated = bytearray(arch)
            mutated[byte_idx] ^= 0x5A
            with self.assertRaises(ValueError):
                ss.unpack_and_verify_batch_archive(bytes(mutated))

        wx_elf = bytearray(_make_minimal_aarch64_elf(9))
        struct.pack_into("<I", wx_elf, 68, 7)
        with self.assertRaises(ValueError):
            ss.validate_step_elf64(bytes(wx_elf), "wx_bad")

        sample_step = (
            b"readcheck 1 level 19\neuid 0\n== level 19 (apply)\n== design\nscope_osd_c2_v1 apply\n"
            b"DONE: applied\n== done, bytes written before this line: 108\n"
        )
        sha_s = "a" * 64
        rep_raw = (
            b"a7cii_super_batch_report v1\nbatch_status OK\nsteps_planned 1\nsteps_done 1\nstopped_at 0\n"
            + f"== batch_step 1/1 level 19 design scope_osd_c2_v1 sha256 {sha_s} status DONE bytes {len(sample_step)}\n".encode("ascii")
            + sample_step
            + b"== batch_step_end\n== batch_report_complete\n"
        )
        rep = ss.parse_batch_report(rep_raw)
        self.assertEqual(rep["batch_status"], "OK")
        self.assertEqual(rep["steps_done"], 1)
        self.assertEqual(rep["steps"][0]["design"], "scope_osd_c2_v1")
        self.assertEqual(rep["steps"][0]["raw_result"], sample_step)

    @unittest.skipUnless(_HAS_ZIG_AND_CAPSTONE, "ziglang + capstone required for AArch64 cross-build & disassembly audit")
    def test_01_built_super_loader_so_constraints_and_capstone_audit(self) -> None:
        with tempfile.TemporaryDirectory(prefix="a7cii_sl_test01_") as tmp_work:
            prev_work = os.environ.get("A7CII_WORK_DIR")
            if prev_work is None:
                os.environ["A7CII_WORK_DIR"] = tmp_work
            try:
                raw, sha = ss.load_super_loader_binary()
                self.assertLessEqual(len(raw), 32_768, "super_loader_c2_v1.so must be <= 32 KiB")
                self.assertEqual(sha, ss.SUPER_LOADER_SHA256)

                so_path = _paths.work_dir("build_super_loader_v1") / "out" / "helper_c2" / ss.SUPER_LOADER_FILENAME
                if not so_path.is_file():
                    info = bsl.build_super_loader(sync_kits=False)
                    so_path = Path(str(info["so_path"]))
                audit = bsl.audit_built_so(so_path)
                self.assertEqual(audit["soname"], "libJit.so")
                self.assertEqual(audit["sha256"], ss.SUPER_LOADER_SHA256)
                self.assertLessEqual(int(audit["bytes"]), 32_768)
            finally:
                if prev_work is None:
                    os.environ.pop("A7CII_WORK_DIR", None)
                else:
                    os.environ["A7CII_WORK_DIR"] = prev_work

    def test_02_c_batch_parser_verifier_stop_on_refusal_and_guaranteed_unlink(self) -> None:
        c_src = _paths.SRC_DIR / "super_loader_c2.c"
        self.assertTrue(c_src.is_file())

        extended_c = r"""
#define SUPER_LOADER_HOST_TEST 1
#include "super_loader_c2.c"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "EXT_C_TEST_FAIL line %d: %s\n", __LINE__, #cond); \
        return 1; \
    } \
} while (0)

typedef struct {
    const char *res_path;
    const char *sony_path;
    u32 executed_mask;
    u32 exec_count;
    int mode; /* 0=all_ok, 1=refuse_step2, 2=undo_inc_soft_step1, 3=sony_result_fallback */
} ext_ctx_t;

static int ext_runner(const super_step_desc_t *d, const u8 *elf, size_t elen, void *vctx) {
    ext_ctx_t *ctx = (ext_ctx_t *)vctx;
    u8 buf[512];
    super_writer_t w;
    size_t body;
    (void)elf;
    (void)elen;
    ctx->exec_count++;
    ctx->executed_mask |= (1u << d->step_index);

    if (ctx->mode == 3) {
        static const char ok_s[] = "OK Sony_Test_Result step pass\n";
        return super_write_file_all(ctx->sony_path, (const u8 *)ok_s, sizeof(ok_s) - 1UL, 0);
    }

    sw_init(&w, buf, sizeof(buf));
    sw_str(&w, "readcheck 1 level ");
    sw_u64(&w, d->level);
    sw_str(&w, "\neuid 0\n== design\n");
    sw_str(&w, d->design);
    sw_str(&w, " apply\n");
    if (ctx->mode == 1 && d->step_index == 1u) {
        sw_str(&w, "!! refused: site 0 mismatch\nNOT DONE: site 0 mismatch\n");
    } else if (ctx->mode == 2 && d->step_index == 0u) {
        sw_str(&w, "!! mid-write error\nUNDO INCOMPLETE: site 2\n");
    } else {
        sw_str(&w, "DONE: step applied cleanly\n");
    }
    sw_str(&w, "== done, bytes written before this line: ");
    body = w.len;
    sw_u64(&w, (u64)body);
    sw_str(&w, "\n");
    return super_write_file_all(ctx->res_path, buf, w.len, 1);
}

static int exists(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int main(int argc, char **argv) {
    char bp[512], pfx[512], resp[512], repp[512], sonyp[512];
    u8 *blob = NULL;
    long blen;
    ext_ctx_t ctx;
    super_runtime_cfg_t cfg;
    super_batch_summary_t sum;
    int rc;

    CHECK(argc >= 3);
    snprintf(bp,    sizeof(bp),    "%s/a7cii_batch.bin", argv[1]);
    snprintf(pfx,   sizeof(pfx),   "%s/a7cii_batch.", argv[1]);
    snprintf(resp,  sizeof(resp),  "%s/readcheck_result.txt", argv[1]);
    snprintf(repp,  sizeof(repp),  "%s/a7cii_batch_report.txt", argv[1]);
    snprintf(sonyp, sizeof(sonyp), "%s/Sony_Test_Result", argv[1]);

    blob = (u8 *)calloc(1, 512 * 1024);
    CHECK(blob != NULL);
    blen = super_read_file_into(argv[2], blob, 512 * 1024);
    CHECK(blen > 64);

    cfg.batch_path = bp;
    cfg.batch_chunk_prefix = pfx;
    cfg.result_path = resp;
    cfg.report_path = repp;
    cfg.sony_result_path = sonyp;
    cfg.host_step_runner = ext_runner;
    cfg.host_ctx = &ctx;

    /* 1. Python-packed archive verified and executed by C super-loader */
    CHECK(super_write_file_all(bp, blob, (size_t)blen, 0) == 0);
    ctx.res_path = resp; ctx.sony_path = sonyp; ctx.executed_mask = 0; ctx.exec_count = 0; ctx.mode = 0;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_OK && ctx.exec_count == 4u && ctx.executed_mask == 0xFu);
    CHECK(!exists(bp));

    /* 2. Bad magic rejected with 0 executions + batch.bin unlinked */
    blob[0] ^= 0xFFu;
    CHECK(super_write_file_all(bp, blob, (size_t)blen, 0) == 0);
    blob[0] ^= 0xFFu;
    ctx.exec_count = 0;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_ERR_MAGIC && ctx.exec_count == 0u && !exists(bp));

    /* 3. Stop-on-first-refusal at step 2 -> step 3 & 4 never run + batch.bin unlinked */
    CHECK(super_write_file_all(bp, blob, (size_t)blen, 0) == 0);
    ctx.executed_mask = 0; ctx.exec_count = 0; ctx.mode = 1;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_ERR_STEP_REFUSED && ctx.exec_count == 2u && ctx.executed_mask == 0x3u);
    CHECK(sum.stopped_at == 2u && sum.steps_done == 1u && !exists(bp));

    /* 4. UNDO INCOMPLETE on soft step 1 still halts immediately (never soft-ignored!) */
    CHECK(super_write_file_all(bp, blob, (size_t)blen, 0) == 0);
    ctx.executed_mask = 0; ctx.exec_count = 0; ctx.mode = 2;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_ERR_UNDO_INCOMPLETE && ctx.exec_count == 1u && sum.stopped_at == 1u && !exists(bp));

    /* 5. /tmp/Sony_Test_Result fallback path accepted cleanly */
    CHECK(super_write_file_all(bp, blob, (size_t)blen, 0) == 0);
    ctx.executed_mask = 0; ctx.exec_count = 0; ctx.mode = 3;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_OK && ctx.exec_count == 4u && sum.steps_done == 4u && !exists(bp));

    free(blob);
    printf("EXTENDED_C_PYTHON_INTEROP_PASS\n");
    return 0;
}
"""
        cc_cmd = _host_c_compiler_cmd()
        if cc_cmd is None:
            self.skipTest("No host C compiler (ziglang/gcc/cc/clang) available")
        with tempfile.TemporaryDirectory(prefix="a7cii_sl_ctest_") as td_s:
            td = Path(td_s)
            # Pack a 4-step archive in Python (step 0 marked soft_ok=1) and feed directly to C!
            specs = [
                (13, "dmmwb4688_c2_v1", _make_minimal_aarch64_elf(1), ss.SUPER_STEP_FLAG_SOFT_OK),
                (5, "ogsq_c2_v1", _make_minimal_aarch64_elf(2), 0),
                (16, "outsz2560_c2_v1", _make_minimal_aarch64_elf(3), 0),
                (37, "scope_osd_c2_v1", _make_minimal_aarch64_elf(4), 0),
            ]
            archive_bytes, _chunks = ss.pack_batch_archive(specs)
            arch_file = td / "packed_from_py.bin"
            arch_file.write_bytes(archive_bytes)

            harness_c = td / "ext_c_interop.c"
            harness_c.write_text(extended_c, encoding="utf-8", newline="\n")
            exe_p = td / ("ext_c_interop.exe" if sys.platform == "win32" else "ext_c_interop")
            bsl.run_cmd(cc_cmd + [
                "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                "-I", str(c_src.parent),
                str(harness_c), "-o", str(exe_p),
            ])
            sb = td / "sb"
            sb.mkdir()
            r = bsl.run_cmd([str(exe_p), str(sb), str(arch_file)])
            self.assertIn("EXTENDED_C_PYTHON_INTEROP_PASS", r.stdout)

            # Verify Python parse_batch_report parses C's a7cii_batch_report.txt bit-for-bit!
            rep_parsed = ss.parse_batch_report((sb / "a7cii_batch_report.txt").read_bytes())
            self.assertEqual(rep_parsed["batch_status"], "OK")
            self.assertEqual(rep_parsed["steps_planned"], 4)
            self.assertEqual(rep_parsed["steps_done"], 4)
            self.assertEqual(len(rep_parsed["steps"]), 4)

    def test_03_aarch64_qemu_native_dt_init_array_and_l37_mmap_persistence(self) -> None:
        """If WSL2 qemu-aarch64-static and ziglang are available, execute real AArch64 step .so constructors in RAM."""
        if _paths.skip_qemu() or not _HAS_ZIGLANG:
            return
        c_src = _paths.SRC_DIR / "super_loader_c2.c"
        with tempfile.TemporaryDirectory(prefix="a7cii_sl_qtest_") as td_s:
            td = Path(td_s)
            # Build two tiny freestanding AArch64 step .so modules:
            # Step 1 allocates a persistent anonymous RW page (like pb_make_block in L37), writes magic 0x4C333721
            # into it, and writes its hex address + DONE verdict to the result path via env/fixed path inside td!
            step_c_tmpl = r"""
typedef unsigned char u8;
typedef unsigned long u64;
#define AT_FDCWD (-100L)
#define NR_openat 56L
#define NR_close 57L
#define NR_write 64L
#define NR_mmap 222L
static long sc(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
__attribute__((constructor, used))
static void step_ctor(void) {
    static const char msg[] = "__MSG__";
    long p = sc(NR_mmap, 0, 4096L, 3L, 0x22L, -1L, 0);
    if (p > 0) {
        *(volatile unsigned int *)p = 0x4C333721u;
        long afd = sc(NR_openat, AT_FDCWD, (long)"__ADDR_PATH__", 1L | 0x40L | 0x200L, 0600L, 0, 0);
        if (afd >= 0) {
            (void)sc(NR_write, afd, (long)&p, 8L, 0, 0, 0);
            (void)sc(NR_close, afd, 0, 0, 0, 0, 0);
        }
    }
    long fd = sc(NR_openat, AT_FDCWD, (long)"__RES_PATH__", 1L | 0x40L | 0x80L, 0600L, 0, 0);
    if (fd >= 0) {
        (void)sc(NR_write, fd, (long)msg, (long)(sizeof(msg) - 1UL), 0, 0, 0);
        (void)sc(NR_close, fd, 0, 0, 0, 0, 0);
    }
}
"""
            try:
                wsl_td = subprocess.check_output(
                    ["wsl", "wslpath", "-a", td.as_posix()],
                    text=True,
                    timeout=10,
                ).strip()
            except Exception:
                return
            if not wsl_td.startswith("/"):
                return

            res_wsl = f"{wsl_td}/readcheck_result.txt"
            addr1_wsl = f"{wsl_td}/l37_block_addr.bin"
            step_sos: list[bytes] = []
            for idx, des in enumerate(("l37_block_step1", "l37_verify_step2"), 1):
                body = f"readcheck 1 level 37\neuid 0\n== design\n{des} apply\nDONE: native aarch64 step {idx}\n"
                lead = "== done, bytes written before this line: "
                full_msg = body + f"{lead}{len(body) + len(lead)}\n"
                escaped = full_msg.replace("\n", "\\n")
                sc_path = td / f"step_{idx}.c"
                so_path = td / f"step_{idx}.so"
                sc_text = (
                    step_c_tmpl.replace("__MSG__", escaped)
                    .replace("__RES_PATH__", res_wsl)
                    .replace("__ADDR_PATH__", addr1_wsl if idx == 1 else f"{wsl_td}/l37_block_addr2.bin")
                )
                sc_path.write_text(sc_text, encoding="utf-8", newline="\n")
                bsl.run_cmd([
                    str(_paths.PY), "-B", "-m", "ziglang", "cc",
                    "-target", "aarch64-linux-gnu", "-mcpu=baseline-fp_armv8-neon",
                    "-mno-outline-atomics", "-mgeneral-regs-only", "-std=gnu11", "-Oz",
                    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding", "-fno-builtin",
                    "-Wl,-soname,libJit.so", "-Wl,--no-undefined",
                    str(sc_path), "-o", str(so_path),
                ])
                step_sos.append(so_path.read_bytes())

            arch_b, _ = ss.pack_batch_archive([
                (37, "l37_block_step1", step_sos[0], 0),
                (37, "l37_verify_step2", step_sos[1], 0),
            ])
            (td / "a7cii_batch.bin").write_bytes(arch_b)

            runner_c = td / "qemu_runner.c"
            runner_c.write_text(
                r"""
#define SUPER_LOADER_HOST_TEST 1
#include "super_loader_c2.c"
int main(int argc, char **argv) {
    char bp[512], pfx[512], resp[512], repp[512], sonyp[512], addrp[512];
    super_runtime_cfg_t cfg;
    super_batch_summary_t sum;
    u64 blk_ptr = 0;
    if (argc < 2) return 2;
    snprintf(bp, sizeof(bp), "%s/a7cii_batch.bin", argv[1]);
    snprintf(pfx, sizeof(pfx), "%s/a7cii_batch.", argv[1]);
    snprintf(resp, sizeof(resp), "%s/readcheck_result.txt", argv[1]);
    snprintf(repp, sizeof(repp), "%s/a7cii_batch_report.txt", argv[1]);
    snprintf(sonyp, sizeof(sonyp), "%s/Sony_Test_Result", argv[1]);
    snprintf(addrp, sizeof(addrp), "%s/l37_block_addr.bin", argv[1]);
    cfg.batch_path = bp;
    cfg.batch_chunk_prefix = pfx;
    cfg.result_path = resp;
    cfg.report_path = repp;
    cfg.sony_result_path = sonyp;
    cfg.host_step_runner = NULL; /* Force REAL super_exec_jit_elf_buffer_native! */
    cfg.host_ctx = NULL;
    int rc = super_execute_batch(&cfg, &sum);
    if (rc != SUPER_OK || sum.steps_done != 2u) return 10;
    /* Verify Step 1's persistent pb_make_block-style mmap survived munmap of Step 1's ELF image! */
    if (super_read_file_into(addrp, (u8 *)&blk_ptr, sizeof(blk_ptr)) != 8L || blk_ptr == 0) return 11;
    if (*(volatile unsigned int *)(uintptr_t)blk_ptr != 0x4C333721u) return 12;
    (void)munmap((void *)(uintptr_t)blk_ptr, 4096UL); /* L38 Put-Back munmap compatibility! */
    printf("QEMU_AARCH64_NATIVE_LOADER_PASS\n");
    return 0;
}
""",
                encoding="utf-8",
                newline="\n",
            )
            runner_elf = td / "qemu_runner_aarch64"
            bsl.run_cmd([
                str(_paths.PY), "-B", "-m", "ziglang", "cc",
                "-target", "aarch64-linux-musl", "-static", "-std=gnu11", "-O2",
                "-Wall", "-Wextra", "-Werror",
                "-I", str(c_src.parent),
                str(runner_c), "-o", str(runner_elf),
            ])
            wsl_elf = f"{wsl_td}/qemu_runner_aarch64"
            qr = subprocess.run(
                ["wsl", "qemu-aarch64-static", wsl_elf, wsl_td],
                capture_output=True,
                text=True,
                timeout=30,
            )
            if qr.returncode != 0 and ("not found" in (qr.stderr or "").lower() or qr.returncode == 127):
                return
            self.assertEqual(qr.returncode, 0, f"QEMU AArch64 run failed: {qr.stdout} {qr.stderr}")
            self.assertIn("QEMU_AARCH64_NATIVE_LOADER_PASS", qr.stdout)
            self.assertFalse((td / "a7cii_batch.bin").exists())

    @unittest.skipUnless(_HAS_UPSTREAM_CT6, "upstream CT6 kit not present in clean-room CI")
    def test_04_usb_timeout_plumbing_20s_60s_90s(self) -> None:
        c, R = _ensure_ct6_and_pmca()
        from pmca.usb.driver.generic import GenericUsbDriver, GenericUsbException, resolve_usb_default_timeout_ms  # type: ignore

        self.assertEqual(c.DEFAULT_COMMAND_TIMEOUT_MS, 20_000)
        self.assertEqual(c.BATCH_SUPER_TIMEOUT_MS, 60_000)
        self.assertEqual(c.PILOT_AP_FLASH_TIMEOUT_MS, 90_000)
        self.assertEqual(resolve_usb_default_timeout_ms(), 20_000)

        js = c.JiritsuSession("timeout_check", write=False)
        self.assertEqual(js.timeout_ms, 20_000)
        self.assertEqual(js.timeout_for("step"), 20_000)
        self.assertEqual(js.timeout_for("batch"), 60_000)
        self.assertEqual(js.timeout_for("large_get_file2"), 60_000)
        self.assertEqual(js.timeout_for("pilot_ap_flash"), 90_000)

        seen_timeouts: list[tuple[str, int | None]] = []

        class RecordingInner:
            default_timeout = 20_000

            def getId(self):
                return (0x054C, 0x0336)

            def reset(self):
                pass

            def read(self, length, ep=0, timeout=None):
                seen_timeouts.append(("read", timeout))
                return struct.pack(c.SENSER_HEADER, 4, c.PFUNC_ADJUST, 0, 0, 0, 0, 0) if length == 12 else struct.pack("<I", 0)

            def write(self, data, ep=0, timeout=None):
                seen_timeouts.append(("write", timeout))

            def vendorRequestOut(self, req, val, idx, data=b""):
                pass

        gd = c.GuardedDriver(RecordingInner(), js, "senser")
        self.assertEqual(gd.timeout_ms, 20_000)
        gd.write(b"abc")
        gd.read(12)
        self.assertEqual(seen_timeouts[-2:], [("write", 20_000), ("read", 20_000)])

        with js.with_timeout(c.PILOT_AP_FLASH_TIMEOUT_MS):
            self.assertEqual(c.resolve_command_timeout_ms(js), 90_000)
        self.assertEqual(js.timeout_ms, 20_000)

        with gd.with_timeout(c.BATCH_SUPER_TIMEOUT_MS):
            gd.read(12)
        self.assertEqual(seen_timeouts[-1], ("read", 60_000))

        # Verify GenericUsbException backwards compatibility + error detail preservation
        bare = GenericUsbException()
        self.assertEqual(str(bare), "")

        class FakeUsbErr(Exception):
            errno = 110
            backend_error_code = -7

        rich = GenericUsbException("Operation timed out", usb_error=FakeUsbErr("timed out"))
        self.assertEqual(rich.errno, 110)
        self.assertEqual(rich.backend_error_code, -7)
        _ = (GenericUsbDriver, R)

    @unittest.skipUnless(_HAS_UPSTREAM_CT6, "upstream CT6 kit not present in clean-room CI")
    def test_05_sequence_increment_on_wire_and_drain_stale_answers_prevents_cascade(self) -> None:
        """Simulate a delayed SET_FILE2 ACK arriving after a read timeout: remove() must succeed with 0 sequence desync!"""
        _ensure_ct6_and_pmca()
        import c2_level_run as P  # type: ignore
        from pmca.usb.driver.generic import GenericUsbException  # type: ignore

        P.install()
        c = P.c
        R = P.R
        cig.install_identity_gate(R, c, service_required=False)

        import apply_a7cii_suite as _suite  # noqa: E402

        P.R.LEVEL = 37
        P.R.DESIGN = "scope_osd_c2_v1"
        name, _legacy_pin = P.R.DESIGN_LIBS["scope_osd_c2_v1"][37]
        P.R.LIB = P.R.HERE / "helper" / name
        P.R.LIB_SHA256 = _suite.CUSTOM_PINS[(37, "scope_osd_c2_v1")]
        lib = P.R.library()

        sim = R.make_sim(lib)
        orig_read = sim.read
        timed_out_once = [False]
        in_set_file2 = [False]
        orig_handle = sim._handle

        def _slow_set_file2_handle(pfunc: int, body: bytes):
            if sim._path == R.LIB_PATH.decode() and len(body) > 20 and body[4:7] == b"\x00\xff\x00":
                in_set_file2[0] = True
            return orig_handle(pfunc, body)

        def _delayed_ack_read(length: int, ep: int = 0, timeout: int | None = None):
            if in_set_file2[0] and not timed_out_once[0]:
                in_set_file2[0] = False
                timed_out_once[0] = True
                # Notice: sim._service ALREADY pushed the delayed seq=N SET_FILE2 response into sim.queue!
                # Now raise a libusb ETIMEDOUT read timeout BEFORE read_service_answer consumes it!
                raise GenericUsbException("Operation timed out", errno=110, backend_error_code=-7)
            return orig_read(length, ep, timeout)

        sim._handle = _slow_set_file2_handle
        sim.read = _delayed_ack_read

        sess = c.JiritsuSession("delayed_ack_recovery", write=False, timeout_ms=20_000)
        stopped_msg: str | None = None
        try:
            R.service_session(sess, sim, lambda cam: R.body_run(sess, cam, lib), lib)
        except c.StopTest as exc:
            stopped_msg = str(exc)

        self.assertTrue(timed_out_once[0])
        self.assertIsNotNone(stopped_msg)
        assert stopped_msg is not None
        # Must NOT fail with "service answer has sequence N, expected N+1"!
        self.assertNotIn("expected", stopped_msg)
        self.assertIn("USB_TIMEOUT", stopped_msg)

        ct6_out = sess.results["ct6"]
        self.assertEqual(ct6_out.get("write_error_kind"), "USB_TIMEOUT")
        self.assertEqual(ct6_out.get("stale_answers_drained"), 1)
        # CRITICAL: /tmp/jiritsu/libJit.so WAS cleanly deleted and confirmed gone after draining the delayed ACK!
        self.assertIs(ct6_out.get("library_on_camera_after"), False)
        self.assertNotIn(R.LIB_PATH.decode(), sim.fs)

    @unittest.skipUnless(_HAS_UPSTREAM_CT6, "upstream CT6 kit not present in clean-room CI")
    def test_06_timeout_vs_target_process_crash_diagnostic_classification(self) -> None:
        c, _R = _ensure_ct6_and_pmca()
        from pmca.usb.driver.generic import GenericUsbException  # type: ignore

        to_exc = GenericUsbException("Operation timed out", errno=110, backend_error_code=-7)
        d_timeout = c.classify_usb_transport_failure(to_exc, 20.04, 20_000, pnp_present=True)
        self.assertEqual(d_timeout["classification"], "USB_TIMEOUT")
        self.assertIn("USB PnP device remains enumerated", d_timeout["summary"])

        crash_exc = GenericUsbException("No such device (it may have been disconnected)", errno=19, backend_error_code=-4)
        d_crash = c.classify_usb_transport_failure(crash_exc, 0.38, 20_000, pnp_present=False)
        self.assertEqual(d_crash["classification"], "TARGET_PROCESS_CRASH")
        self.assertIn("dt=0.380s < 1.5s", d_crash["summary"])

        late_disc = GenericUsbException("Input/output error", errno=5, backend_error_code=-1)
        d_disc = c.classify_usb_transport_failure(late_disc, 4.2, 20_000, pnp_present=False)
        self.assertEqual(d_disc["classification"], "USB_DISCONNECT")

    @unittest.skipUnless(_HAS_UPSTREAM_CT6, "upstream CT6 kit not present in clean-room CI")
    def test_07_session_scoped_5partition_identity_cache_and_putback_full_verification(self) -> None:
        _ensure_ct6_and_pmca()
        import ct1_common as c  # type: ignore
        import one_session as osn  # type: ignore

        probe_files = cig.load_local_sim_identity_files()
        wire_to_bytes: dict[bytes, bytes] = {}
        for p in cig.IDENTITY_PROBES:
            fs_k = cig._wire_to_sim_fs_key(p.wire_path)
            wire_to_bytes[p.wire_path] = probe_files[fs_k]

        reads_log: list[bytes] = []

        def _counting_read(_cam: Any, wire_path: bytes) -> tuple[bool, bytes]:
            reads_log.append(wire_path)
            if wire_path not in wire_to_bytes:
                return False, b""
            return True, wire_to_bytes[wire_path]

        class DummyCam:
            pass

        cam = DummyCam()
        root_sess = c.JiritsuSession("suite_apply_69steps", write=False)

        # Step 1 MUST read all 5 partitions (47,698 B)
        ss1 = osn.StepSession(root_sess, "step_1")
        rep1 = cig.verify_camera_identity(ss1, cam, _counting_read, c.StopTest, allow_session_cache=True)
        self.assertEqual(len(reads_log), 5)
        self.assertFalse(rep1["session_cached"])
        self.assertEqual(rep1["bytes_read"], 47_698)

        # Steps 2..69 on the SAME open session + live camera object read ONLY 19-byte version.txt!
        reads_log.clear()
        total_cached_bytes = 0
        for step_idx in range(2, 70):
            ss_n = osn.StepSession(root_sess, f"step_{step_idx}")
            rep_n = cig.verify_camera_identity(ss_n, cam, _counting_read, c.StopTest, allow_session_cache=True)
            self.assertTrue(rep_n["session_cached"])
            self.assertEqual(rep_n["keepalive_probe"], "version.txt")
            self.assertEqual(rep_n["bytes_read"], 19)
            total_cached_bytes += int(rep_n["bytes_read"])

        self.assertEqual(len(reads_log), 68)
        self.assertTrue(all(wp == b"../../version.txt" for wp in reads_log))
        full_69_bytes = 69 * 47_698
        actual_69_bytes = 47_698 + total_cached_bytes
        reduction_pct = (1.0 - (actual_69_bytes / full_69_bytes)) * 100.0
        self.assertGreaterEqual(reduction_pct, 98.5)
        step_reduction_pct = (1.0 - (19.0 / 47_698.0)) * 100.0
        self.assertGreaterEqual(step_reduction_pct, 99.9)

        # Put-Back / recovery / clear_result / custom tags MUST NEVER use the fast cache (100% full 5-partition!)
        for pb_tag, pb_stage, pb_step in (
            ("recovery_r1_pre", "suite_apply_69steps", "step_2"),
            ("recovery_r1_post", "suite_apply_69steps", "step_2"),
            ("recovery_r2_pre", "suite_apply_69steps", "step_2"),
            ("pre_stage", "putback_69steps", "step_2"),
            ("pre_stage", "suite_apply_69steps", "verify_r1_L36_scope_osd_c2_v1"),
            ("pre_stage", "suite_apply_69steps", "clear_result_pre_pass1"),
        ):
            reads_log.clear()
            pb_root = root_sess if pb_stage == "suite_apply_69steps" else c.JiritsuSession(pb_stage, write=False)
            pb_ss = osn.StepSession(pb_root, pb_step)
            rep_pb = cig.verify_camera_identity(
                pb_ss, cam, _counting_read, c.StopTest, tag=pb_tag, allow_session_cache=True
            )
            self.assertEqual(len(reads_log), 5, f"Put-back/recovery context ({pb_tag}/{pb_stage}/{pb_step}) must read all 5 partitions!")
            self.assertFalse(rep_pb["session_cached"])
            self.assertEqual(rep_pb["bytes_read"], 47_698)

        # New camera object on same session MUST run full 5-partition verification!
        reads_log.clear()
        cam2 = DummyCam()
        rep_new_cam = cig.verify_camera_identity(
            osn.StepSession(root_sess, "step_new_cam"), cam2, _counting_read, c.StopTest, allow_session_cache=True
        )
        self.assertEqual(len(reads_log), 5)
        self.assertFalse(rep_new_cam["session_cached"])

        # Mid-session version.txt tamper on cached session MUST immediately invalidate cache and refuse fail-closed!
        orig_ver = wire_to_bytes[b"../../version.txt"]
        wire_to_bytes[b"../../version.txt"] = b"32014_05.2025092301"
        try:
            with self.assertRaises(c.StopTest) as ctx:
                cig.verify_camera_identity(
                    osn.StepSession(root_sess, "step_tampered"), cam2, _counting_read, c.StopTest, allow_session_cache=True
                )
            self.assertIn("IDENTITY REFUSED", str(ctx.exception))
            self.assertIsNone(getattr(root_sess, "_a7cii_identity_cache", None))
        finally:
            wire_to_bytes[b"../../version.txt"] = orig_ver

    @unittest.skipUnless(_HAS_UPSTREAM_CT6, "upstream CT6 kit not present in clean-room CI")
    def test_08_super_session_end_to_end_chunking_stop_on_refusal_and_legacy_fallback(self) -> None:
        import c2_level_run as P  # type: ignore
        import open_gate_apply_c2 as OG  # type: ignore

        P.install()
        c, R, osn = OG.one_session_modules()
        cig.install_identity_gate(R, c, service_required=False)

        plan_steps = list(OG.STATES["default"]["steps"])
        self.assertGreaterEqual(len(plan_steps), 5)

        # 1. End-to-end simulated dry-run pre-flight via run_super_session
        res = ss.run_super_session(
            plan_steps,
            P.FIRMWARE,
            "NTSC",
            OG=OG,
            P=P,
            legacy_step_by_step=False,
            dry_run=True,
            live=False,
        )
        rec = res["one_session"]
        self.assertEqual(rec["mode"], "super_loader_ram_batch")
        self.assertEqual(rec["nand_libjit_writes"], 1)
        self.assertEqual(rec["done"], len(plan_steps))

        # 2. Multi-chunk staging (force max_chunk_bytes=16384 so archive splits across multiple /tmp_wbshd chunks!)
        ad = osn.DesignAdapter(R, c, name="chunked_super_test")
        libs = osn.libraries(plan_steps, ad)
        sess_c, sim_c, stopped_c = ss.simulate_super_session(
            plan_steps,
            libs,
            ad,
            max_chunk_bytes=16_384,
        )
        self.assertIsNone(stopped_c)
        self.assertEqual(sim_c.loads, 1, "libJit.so must only be dlopen'd ONCE for the entire multi-step batch!")
        self.assertEqual(sim_c.batch_steps_executed, len(plan_steps))
        self.assertGreater(sess_c.results["one_session"]["batch_chunks"], 1)
        self.assertNotIn(ss.BATCH_FS_PATH, sim_c.fs)
        self.assertNotIn(ss.chunk_fs_path(1), sim_c.fs)
        self.assertNotIn(R.LIB_PATH.decode(), sim_c.fs)

        # 3. Stop-on-first-refusal at step 3 -> steps 4..N never execute, batch.bin unlinked
        refuse_design = ad.key(plan_steps[2])

        def _refuse_step3(lv: int, des: str, _elf: bytes) -> bytes:
            body_s = f"readcheck 1 level {lv}\neuid 0\n== design\n{des} apply\n"
            if des == refuse_design:
                body_s += "!! refused: stock guard mismatch\nNOT DONE: stock guard mismatch\n"
            else:
                body_s += "DONE: step applied\n"
            b = body_s.encode("utf-8")
            lead = b"== done, bytes written before this line: "
            return b + lead + f"{len(b) + len(lead)}\n".encode("ascii")

        sess_r, sim_r, stopped_r = ss.simulate_super_session(
            plan_steps,
            libs,
            ad,
            step_runner=_refuse_step3,
            judge=lambda _step, facts: (
                bool(facts.get("complete") and int(facts.get("problems", 0)) == 0),
                "done" if int(facts.get("problems", 0)) == 0 else "refused",
                False,
            ),
            max_chunk_bytes=16_384,
        )
        self.assertIsNotNone(stopped_r)
        assert stopped_r is not None
        self.assertIn(refuse_design, stopped_r)
        self.assertEqual(sim_r.batch_steps_executed, 3)
        self.assertEqual(sess_r.results["one_session"]["stopped_at"], 3)
        self.assertEqual(sess_r.results["one_session"]["done"], 2)
        self.assertNotIn(ss.BATCH_FS_PATH, sim_r.fs)
        self.assertNotIn(R.LIB_PATH.decode(), sim_r.fs)

        # 4. --legacy-step-by-step fallback delegates cleanly to one_session.py (and uses session identity cache!)
        sess_leg, sim_leg, stopped_leg = osn.simulate(plan_steps, libs, ad, judge=osn.flow_judge(ad, type("S", (), {"how": "canned"})()))
        self.assertIsNone(stopped_leg)
        self.assertEqual(sim_leg.loads, len(plan_steps))
        # Count GET_FILE2 calls in legacy multi-step session:
        # Step 1: 5 identity + 3 prechecks + 1 post-delete + 1 result = 10 GET_FILE2
        # Steps 2..N: ONLY 1 identity (version.txt keepalive!) + 4 prechecks (incl. post-clear result check)
        #             + 1 post-delete + 1 result = 7 GET_FILE2 (down from 11 without identity cache!)
        get_count = R.sent(sess_leg).count("GET_FILE2")
        expected_with_cache = 10 + (len(plan_steps) - 1) * 7
        expected_without_cache = 10 + (len(plan_steps) - 1) * 11
        self.assertEqual(get_count, expected_with_cache)
        self.assertLess(get_count, expected_without_cache)

        leg_res = ss.run_super_session(
            plan_steps,
            P.FIRMWARE,
            "NTSC",
            OG=OG,
            P=P,
            legacy_step_by_step=True,
            dry_run=True,
            live=False,
        )
        self.assertEqual(leg_res["mode"], "legacy_step_by_step_dry_run")

    def test_09_putback_safety_suite_zero_regressions(self) -> None:
        """Execute key Beat-Nelson Put-Back safety tests from test_camera_identity_gate to guarantee 0 regressions."""
        import test_camera_identity_gate as tcig  # type: ignore

        loader = unittest.TestLoader()
        suite = unittest.TestSuite()
        for tname in (
            "test_matching_identity_passes_all_five_probes",
            "test_putback_requires_fresh_stock_readback_for_every_applied_step",
            "test_putback_rejects_missing_or_mismatched_guards_across_l18_l36_two_pass",
            "test_two_pass_recovery_reserves_restored_for_stable_state_and_session_match",
            "test_beat_nelson_phase2_closure_all_9_items",
        ):
            suite.addTest(tcig.TestCameraIdentityGate(tname))
        buf_out = io.StringIO()
        result = unittest.TextTestRunner(stream=buf_out, verbosity=0).run(suite)
        self.assertTrue(
            result.wasSuccessful(),
            f"Put-back safety regression failure: {result.failures} {result.errors}\n{buf_out.getvalue()}",
        )
        _ = (loader, shutil, _make_synthetic_identity_map)


    @unittest.skipUnless(_HAS_UPSTREAM_CT6, "upstream CT6 kit not present in clean-room CI")
    def test_10_live_stoptest_swallowed_by_session_exits_nonzero(self) -> None:
        """Regression: when Session.__exit__ swallows StopTest during live super-session, MUST raise SystemExit(1)."""
        import c2_level_run as P  # type: ignore
        import one_session as osn  # type: ignore
        import open_gate_apply_c2 as OG  # type: ignore

        P.install()
        c, R, _ = ss._resolve_one_session_modules(OG, P)
        cig.install_identity_gate(R, c, service_required=False)

        plan_steps = list(OG.STATES["default"]["steps"])[:2]
        ad = osn.DesignAdapter(R, c, name="live_stop_reg")
        libs = osn.libraries(plan_steps, ad)

        orig_js = getattr(c, "JiritsuSession", None)
        orig_sess = c.Session
        base_cls = orig_js or orig_sess

        class _SwallowingSession(base_cls):
            def __init__(self, name, *a, **kw):
                kw["write"] = False
                super().__init__(name, *a, **kw)
        orig_pnp = c.print_pnp
        orig_sleep = ss.time.sleep
        try:
            c.JiritsuSession = _SwallowingSession
            c.Session = _SwallowingSession
            c.print_pnp = lambda *_a, **_kw: None
            ss.time.sleep = lambda *_a, **_kw: None

            def _failing_connect(_session):
                raise c.StopTest("step 1 (dmmwb4688_c2_v1): simulated live stop")

            buf = io.StringIO()
            with unittest.mock.patch("sys.stdout", buf):
                with self.assertRaises(SystemExit) as cm:
                    ss.run_super_session_plan(
                        plan_steps,
                        libs,
                        ad,
                        P.FIRMWARE,
                        dry_run=False,
                        live=True,
                        connect=_failing_connect,
                    )
            self.assertEqual(cm.exception.code, 1)
            self.assertIn("STOPPED", buf.getvalue())
            self.assertIn("Zero steps were applied", buf.getvalue())
        finally:
            if orig_js is not None:
                c.JiritsuSession = orig_js
            c.Session = orig_sess
            c.print_pnp = orig_pnp
            ss.time.sleep = orig_sleep

if __name__ == "__main__":
    unittest.main(verbosity=2)
