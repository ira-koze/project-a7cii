#!/usr/bin/env python3
"""
build_super_loader_v1.py — Build, Host+QEMU Unit-Test, and Capstone-Audit
                           Wave 45 Track 2 Multi-Step /tmp_wbshd RAM Super-Loader
                           (`super_loader_c2_v1`) for Sony ILCE-7CM2 (Firmware Ver. 2.01).

Produces:
  - libJit_c2_level37_super_loader_c2_v1.so (<= 32,768 B, DT_SONAME=libJit.so, 0 undefined syms)
  - super_loader_c2_v1.json (clean-room design metadata)

Clean-room invariant:
  - 100% pure freestanding C source (`tools/src/super_loader_c2.c`)
  - 0 firmware bytes read or emitted, 0 NVRAM touches, 0 ARMv8.1 LSE, 0 FP/SIMD registers
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p

if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402

_paths.ensure_sys_paths()

import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True

STAGE_DIR = _paths.work_dir("build_super_loader_v1")
OUT_DIR = STAGE_DIR / "out"
OUT_C2 = OUT_DIR / "helper_c2"
OUT_DESIGNS = OUT_DIR / "designs"

PY = _paths.PY
DESIGN = "super_loader_c2_v1"
LEVEL = 37
SO_NAME = f"libJit_c2_level{LEVEL}_{DESIGN}.so"
SO_SIZE_CAP = 32_768  # Strict 32 KiB cap per Wave 45 Track 2 specification

FORBIDDEN_LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset",
)
FORBIDDEN_FP_PREFIXES = (
    "fmov", "fadd", "fsub", "fmul", "fdiv", "fcvt", "fcmp",
    "scvtf", "ucvtf", "fcvtzs", "fcvtzu",
)
FP_SIMD_REG_RE = re.compile(r"\b([vqsdh]\d+|fpcr|fpsr)\b")
FORBIDDEN_NVRAM_U32 = {
    0x034D38BC,
    0x034D3A18,
    0x0165E000,
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def run_cmd(cmd: list[str], *, cwd: Path | None = None) -> subprocess.CompletedProcess[str]:
    r = subprocess.run(
        cmd,
        cwd=str(cwd) if cwd else None,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if r.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
    return r


HOST_HARNESS_C = r"""
#define SUPER_LOADER_HOST_TEST 1
#include "super_loader_c2.c"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "HOST_TEST_FAIL line %d: %s\n", __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void make_minimal_aarch64_elf(u8 *out, size_t *out_len, u8 tag_byte) {
    super_elf64_ehdr_t eh;
    super_elf64_phdr_t ph;
    super_memzero(out, 256);
    super_memzero(&eh, sizeof(eh));
    super_memzero(&ph, sizeof(ph));

    eh.e_ident[0] = 0x7Fu;
    eh.e_ident[1] = 'E';
    eh.e_ident[2] = 'L';
    eh.e_ident[3] = 'F';
    eh.e_ident[4] = SUPER_ELFCLASS64;
    eh.e_ident[5] = SUPER_ELFDATA2LSB;
    eh.e_ident[6] = 1u;
    eh.e_type = SUPER_ET_DYN;
    eh.e_machine = SUPER_EM_AARCH64;
    eh.e_version = 1u;
    eh.e_phoff = sizeof(eh);
    eh.e_ehsize = (u16)sizeof(eh);
    eh.e_phentsize = (u16)sizeof(ph);
    eh.e_phnum = 1u;

    ph.p_type = SUPER_PT_LOAD;
    ph.p_flags = SUPER_PF_R | SUPER_PF_X;
    ph.p_offset = 0;
    ph.p_vaddr = 0;
    ph.p_filesz = 160;
    ph.p_memsz = 160;
    ph.p_align = 4096;

    super_memcpy(out, &eh, sizeof(eh));
    super_memcpy(out + sizeof(eh), &ph, sizeof(ph));
    /* RET + distinct tag byte so each step has a unique SHA-256 & CRC32 */
    out[128] = 0xC0u;
    out[129] = 0x03u;
    out[130] = 0x5Fu;
    out[131] = 0xD6u;
    out[132] = tag_byte;
    *out_len = 160;
}

typedef struct {
    const char *result_path;
    u32 calls;
    int refuse_at_step; /* -1 for none, else 0-based index */
    int undo_incomplete_at_step;
} host_test_ctx_t;

static int mock_step_runner(const super_step_desc_t *desc, const u8 *elf_bytes, size_t elf_len, void *vctx) {
    host_test_ctx_t *ctx = (host_test_ctx_t *)vctx;
    u8 buf[512];
    super_writer_t w;
    size_t body_len;
    (void)elf_bytes;
    (void)elf_len;

    ctx->calls++;
    sw_init(&w, buf, sizeof(buf));
    sw_str(&w, "readcheck 1 level ");
    sw_u64(&w, desc->level);
    sw_str(&w, "\neuid 0\n== design\n");
    sw_str(&w, desc->design);
    sw_str(&w, " apply\n");
    if ((int)desc->step_index == ctx->undo_incomplete_at_step) {
        sw_str(&w, "!! simulated mid-apply failure\nUNDO INCOMPLETE: site 1\n");
    } else if ((int)desc->step_index == ctx->refuse_at_step) {
        sw_str(&w, "!! refused: guard mismatch\nNOT DONE: guard mismatch\n");
    } else {
        sw_str(&w, "DONE: simulated step applied\n");
    }
    sw_str(&w, "== done, bytes written before this line: ");
    body_len = w.len;
    sw_u64(&w, (u64)body_len);
    sw_str(&w, "\n");
    CHECK(!w.overflow);
    return super_write_file_all(ctx->result_path, buf, w.len, 1);
}

static size_t build_test_archive(u8 *archive, u32 n_steps, u32 soft_mask, u32 chunk_count) {
    super_batch_header_t hdr;
    size_t table_bytes = (size_t)n_steps * sizeof(super_step_desc_t);
    size_t cur_off = sizeof(hdr) + table_bytes;
    u32 i, crc;

    super_memzero(&hdr, sizeof(hdr));
    hdr.magic = A7CII_BATCH_MAGIC;
    hdr.version = A7CII_BATCH_VERSION;
    hdr.step_count = n_steps;
    hdr.flags = 0;
    hdr.chunk_count = chunk_count;

    for (i = 0; i < n_steps; i++) {
        u8 elf[256];
        size_t elf_len = 0;
        super_step_desc_t d;
        char name[40];
        super_writer_t nw;

        make_minimal_aarch64_elf(elf, &elf_len, (u8)(i + 1u));
        cur_off = (cur_off + 7UL) & ~7UL;
        super_memcpy(archive + cur_off, elf, elf_len);

        super_memzero(&d, sizeof(d));
        d.step_index = i;
        d.level = (i == 0) ? 13u : 37u;
        d.elf_offset = (u32)cur_off;
        d.elf_size = (u32)elf_len;
        d.elf_crc32 = super_crc32(elf, elf_len);
        d.step_flags = ((soft_mask >> i) & 1u) ? SUPER_STEP_FLAG_SOFT_OK : 0u;
        super_sha256(elf, elf_len, d.elf_sha256);

        super_memzero(name, sizeof(name));
        sw_init(&nw, (u8 *)name, sizeof(name) - 1UL);
        sw_str(&nw, "step_design_v");
        sw_u64(&nw, i + 1u);
        super_memcpy(d.design, name, sizeof(d.design));

        super_memcpy(archive + sizeof(hdr) + (size_t)i * sizeof(d), &d, sizeof(d));
        cur_off += elf_len;
    }

    hdr.total_bytes = (u32)cur_off;
    super_memcpy(archive, &hdr, sizeof(hdr));
    crc = super_crc32_update(0u, archive, 20UL);
    crc = super_crc32_update(crc, archive + sizeof(hdr), table_bytes);
    hdr.table_crc32 = crc;
    super_sha256(archive + sizeof(hdr), cur_off - sizeof(hdr), hdr.payload_sha256);
    super_memcpy(archive, &hdr, sizeof(hdr));
    return cur_off;
}

static int file_exists(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int main(int argc, char **argv) {
    char batch_p[512], pfx_p[512], res_p[512], rep_p[512], sony_p[512];
    u8 *arch;
    size_t alen;
    host_test_ctx_t hctx;
    super_runtime_cfg_t cfg;
    super_batch_summary_t sum;
    int rc;

    CHECK(argc >= 2);
    snprintf(batch_p, sizeof(batch_p), "%s/a7cii_batch.bin", argv[1]);
    snprintf(pfx_p,   sizeof(pfx_p),   "%s/a7cii_batch.",    argv[1]);
    snprintf(res_p,   sizeof(res_p),   "%s/readcheck_result.txt", argv[1]);
    snprintf(rep_p,   sizeof(rep_p),   "%s/a7cii_batch_report.txt", argv[1]);
    snprintf(sony_p,  sizeof(sony_p),  "%s/Sony_Test_Result", argv[1]);

    arch = (u8 *)calloc(1, 256 * 1024);
    CHECK(arch != NULL);

    cfg.batch_path = batch_p;
    cfg.batch_chunk_prefix = pfx_p;
    cfg.result_path = res_p;
    cfg.report_path = rep_p;
    cfg.sony_result_path = sony_p;
    cfg.host_step_runner = mock_step_runner;
    cfg.host_ctx = &hctx;

    /* Test 1: 4-step valid archive succeeds, executes all 4 steps, and unlinks a7cii_batch.bin */
    alen = build_test_archive(arch, 4u, 0u, 1u);
    CHECK(super_write_file_all(batch_p, arch, alen, 0) == 0);
    hctx.result_path = res_p;
    hctx.calls = 0;
    hctx.refuse_at_step = -1;
    hctx.undo_incomplete_at_step = -1;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_OK);
    CHECK(hctx.calls == 4u);
    CHECK(sum.steps_done == 4u && sum.stopped_at == 0u);
    CHECK(!file_exists(batch_p));
    CHECK(file_exists(res_p) && file_exists(rep_p) && file_exists(sony_p));

    /* Test 2: Stop-on-first-refusal at step 2 (0-based index 1) -> step 3 & 4 NEVER run, batch.bin unlinked */
    alen = build_test_archive(arch, 4u, 0u, 1u);
    CHECK(super_write_file_all(batch_p, arch, alen, 0) == 0);
    hctx.calls = 0;
    hctx.refuse_at_step = 1;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_ERR_STEP_REFUSED);
    CHECK(hctx.calls == 2u);
    CHECK(sum.steps_done == 1u && sum.stopped_at == 2u);
    CHECK(!file_exists(batch_p));

    /* Test 3: Corrupt step 3 byte -> pre-execution SHA/CRC check rejects BEFORE Step 1 runs (0 calls!), batch.bin unlinked */
    alen = build_test_archive(arch, 4u, 0u, 1u);
    arch[alen - 4] ^= 0x55u;
    CHECK(super_write_file_all(batch_p, arch, alen, 0) == 0);
    hctx.calls = 0;
    hctx.refuse_at_step = -1;
    rc = super_execute_batch(&cfg, &sum);
    CHECK(rc == SUPER_ERR_PAYLOAD_SHA || rc == SUPER_ERR_STEP_CRC || rc == SUPER_ERR_STEP_SHA);
    CHECK(hctx.calls == 0u);
    CHECK(!file_exists(batch_p));

    /* Test 4: Multi-chunk reassembly (chunk 0 + .01 + .02) executes all steps and unlinks every chunk */
    alen = build_test_archive(arch, 3u, 0u, 3u);
    {
        size_t c0 = 100, c1 = 120, c2 = alen - 220;
        char p01[512], p02[512];
        snprintf(p01, sizeof(p01), "%s/a7cii_batch.01", argv[1]);
        snprintf(p02, sizeof(p02), "%s/a7cii_batch.02", argv[1]);
        CHECK(super_write_file_all(batch_p, arch, c0, 0) == 0);
        CHECK(super_write_file_all(p01, arch + c0, c1, 0) == 0);
        CHECK(super_write_file_all(p02, arch + c0 + c1, c2, 0) == 0);
        hctx.calls = 0;
        rc = super_execute_batch(&cfg, &sum);
        CHECK(rc == SUPER_OK && hctx.calls == 3u && sum.steps_done == 3u);
        CHECK(!file_exists(batch_p) && !file_exists(p01) && !file_exists(p02));
    }

    /* Test 5: /proc !! lines before == level 16: PASS & compact cleanly; !! inside verdict FAILS */
    {
        static const char proc_ok[] =
            "readcheck 1 level 16\neuid 0\n"
            "== file /proc/self/stat\n!! read failed -21\n!! read failed -21\n"
            "== level 16: apply the words of og_multi_cp_w15_c2_v1\n"
            "checks passed\nDONE: every word holds the target bytes\n";
        static const char proc_bad[] =
            "readcheck 1 level 16\neuid 0\n"
            "== file /proc/self/stat\n!! read failed -21\n"
            "== level 16: apply the words of og_multi_cp_w15_c2_v1\n"
            "!! guard mismatch; nothing is written\nNOT DONE: guard mismatch\n";
        u8 ok_buf[512], bad_buf[512], comp_buf[512];
        super_writer_t w1, w2;
        char why[96];
        size_t b1, b2, clen;

        sw_init(&w1, ok_buf, sizeof(ok_buf));
        sw_str(&w1, proc_ok);
        sw_str(&w1, "== done, bytes written before this line: ");
        b1 = w1.len; sw_u64(&w1, (u64)b1); sw_str(&w1, "\n");
        CHECK(super_eval_step_result(ok_buf, w1.len, 16u, why, sizeof(why)) == SUPER_VERDICT_OK);
        clen = super_compact_step_result(ok_buf, w1.len, comp_buf, sizeof(comp_buf));
        CHECK(clen > 0 && clen < w1.len);
        CHECK(super_verify_ct6_trailer(comp_buf, clen) == 1);
        CHECK(!super_mem_contains(comp_buf, clen, "!! read failed -21"));
        CHECK(super_eval_step_result(comp_buf, clen, 16u, why, sizeof(why)) == SUPER_VERDICT_OK);

        sw_init(&w2, bad_buf, sizeof(bad_buf));
        sw_str(&w2, proc_bad);
        sw_str(&w2, "== done, bytes written before this line: ");
        b2 = w2.len; sw_u64(&w2, (u64)b2); sw_str(&w2, "\n");
        CHECK(super_eval_step_result(bad_buf, w2.len, 16u, why, sizeof(why)) == SUPER_VERDICT_REFUSED);
        CHECK(super_resolve_external_sym("strlen") != 0);
        CHECK(super_resolve_external_sym("forbidden_unknown_sym") == 0);
    }

    free(arch);
    printf("SUPER_LOADER_C_HOST_TESTS_PASS (5/5 groups)\n");
    return 0;
}
"""


def run_host_unit_tests(c_src: Path, td: Path) -> str:
    harness_c = td / "test_super_loader_host.c"
    harness_c.write_text(HOST_HARNESS_C, encoding="utf-8", newline="\n")
    exe_suffix = ".exe" if sys.platform == "win32" else ""
    host_bin = td / f"test_super_loader_host{exe_suffix}"
    cc_cmd = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-std=gnu11", "-O2",
        "-Wall", "-Wextra", "-Werror",
        "-I", str(c_src.parent),
        str(harness_c),
        "-o", str(host_bin),
    ]
    run_cmd(cc_cmd)
    sandbox = td / "host_sandbox"
    sandbox.mkdir(parents=True, exist_ok=True)
    res = run_cmd([str(host_bin), str(sandbox)])
    summary = res.stdout.strip().splitlines()[-1]
    assert "SUPER_LOADER_C_HOST_TESTS_PASS" in summary, f"Unexpected host test output: {res.stdout}"
    return summary


def audit_built_so(so_path: Path) -> dict[str, object]:
    import capstone as C

    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds {SO_SIZE_CAP:,} B cap: {len(raw):,} B"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1, "Not ELF64 little-endian"
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    assert e_type == 3 and e_machine == 183, f"Expected ET_DYN/EM_AARCH64, got {e_type}/{e_machine}"

    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)

    dynstr = b""
    dynsym_sec = dynamic_sec = text_sec = init_array_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _sh_type, _sh_flags, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".dynstr":
            dynstr = raw[sh_off : sh_off + sh_sz]
        elif nm == ".dynsym":
            dynsym_sec = (sh_off, sh_sz)
        elif nm == ".dynamic":
            dynamic_sec = (sh_off, sh_sz)
        elif nm == ".text":
            text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".init_array":
            init_array_sec = (sh_off, sh_sz)

    assert dynamic_sec is not None and text_sec is not None, "Missing .dynamic or .text section"
    assert init_array_sec is not None and init_array_sec[1] >= 8, "Missing .init_array constructor entry"

    allowed_needed = {"libsencore.so"}
    allowed_undef = {
        "_Z9dmm_allocjPj",
        "_Z8dmm_freej",
        "sen_dma_transfer",
        "_Z20sen_control_cache_cpimj",
    }
    soname = ""
    found_needed: set[str] = set()
    for off in range(dynamic_sec[0], dynamic_sec[0] + dynamic_sec[1], 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 14:
            soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
        elif tag == 1:
            need = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
            assert need in allowed_needed, f"Forbidden DT_NEEDED {need!r} in {so_path.name}"
            found_needed.add(need)
    assert soname == "libJit.so", f"Expected DT_SONAME='libJit.so', got {soname!r}"
    assert found_needed == allowed_needed, f"Expected DT_NEEDED={allowed_needed}, got {found_needed}"

    found_undef: set[str] = set()
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            st_name, _info, _other, st_shndx, _val, _sz = struct.unpack_from("<IBBHQQ", raw, off)
            if st_name and st_shndx == 0:
                snm = dynstr[st_name : dynstr.index(b"\x00", st_name)].decode("ascii", "ignore")
                if snm not in allowed_undef:
                    raise AssertionError(f"Unexpected undefined dynamic symbol {snm!r} in {so_path.name}")
                found_undef.add(snm)
    assert found_undef == allowed_undef, f"Expected undefined libsencore symbols {allowed_undef}, got {found_undef}"

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    t_addr, t_off, t_sz = text_sec
    insns = list(md.disasm(raw[t_off : t_off + t_sz], t_addr))
    assert len(insns) == t_sz // 4, f"Undecoded instructions in .text: {len(insns)} vs {t_sz // 4}"
    for ins in insns:
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"Forbidden LSE insn {ins.mnemonic}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_PREFIXES), f"Forbidden FP insn {ins.mnemonic}"
        assert not FP_SIMD_REG_RE.search(ins.op_str), f"Forbidden FP/SIMD reg in {ins.mnemonic} {ins.op_str}"

    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"Forbidden NVRAM constant 0x{w:08x} in {so_path.name}"

    return {
        "bytes": len(raw),
        "sha256": sha256_bytes(raw),
        "text_insns": len(insns),
        "soname": soname,
    }


def sync_built_so_to_kits(built_so: Path, design_json: Path) -> list[str]:
    synced: list[str] = []
    mod_root = _paths.MOD_ROOT
    for kit_name in ("a7cii-open-gate-kit-v1", "a7cii-open-gate-test"):
        kit_tools = mod_root / kit_name / "windows" / "tools"
        hc2 = kit_tools / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
        des = kit_tools / "modding" / "designs"
        if hc2.is_dir():
            shutil.copyfile(built_so, hc2 / built_so.name)
            synced.append(str(hc2 / built_so.name))
        if des.is_dir():
            shutil.copyfile(design_json, des / design_json.name)
    return synced


def build_super_loader(*, sync_kits: bool = True) -> dict[str, object]:
    for d in (OUT_DIR, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    c_src = _paths.SRC_DIR / "super_loader_c2.c"
    if not c_src.is_file():
        raise FileNotFoundError(f"Missing C source: {c_src}")

    print("=== Step 1: Run C11 Host Unit Tests (-Wall -Wextra -Werror) ===")
    with tempfile.TemporaryDirectory(dir=STAGE_DIR, prefix="_bld_") as td_s:
        td = Path(td_s)
        host_summary = run_host_unit_tests(c_src, td)
    print(f"  {host_summary}")

    print("=== Step 2: Build Freestanding AArch64 Super-Loader .so (-Wall -Wextra -Werror) ===")
    out_so = OUT_C2 / SO_NAME
    with tempfile.TemporaryDirectory(dir=STAGE_DIR, prefix="_sencore_") as stub_td_s:
        stub_td = Path(stub_td_s)
        # Clean-room 4-symbol libsencore.so stub (0 firmware bytes; bit-identical dynamic linking
        # to Sony Ver. 2.01 libsencore.so since libsencore.so exports unversioned symbols).
        stub_c = stub_td / "sencore_stub.c"
        stub_so = stub_td / "libsencore.so"
        stub_c.write_text(
            "void _Z9dmm_allocjPj(void) {}\n"
            "void _Z8dmm_freej(void) {}\n"
            "void sen_dma_transfer(void) {}\n"
            "void _Z20sen_control_cache_cpimj(void) {}\n",
            encoding="ascii",
            newline="\n",
        )
        run_cmd([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu",
            "-mcpu=baseline-fp_armv8-neon",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding", "-fno-builtin",
            "-Wl,-soname,libsencore.so",
            "-Wl,--build-id=none", "-g0", "-s",
            str(stub_c),
            "-o", str(stub_so),
        ])
        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu",
            "-mcpu=baseline-fp_armv8-neon",
            "-mno-outline-atomics",
            "-mgeneral-regs-only",
            "-std=gnu11",
            "-Oz",
            "-fno-vectorize",
            "-fno-slp-vectorize",
            "-fno-tree-vectorize",
            "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-Wl,-soname,libJit.so",
            "-Wl,--no-undefined",
            "-Wl,-z,now",
            "-Wl,-z,norelro",
            "-Wl,--build-id=none",
            "-g0", "-s",
            "-Wl,-z,max-page-size=4096",
            str(c_src),
            str(stub_so),
            "-o", str(out_so),
        ]
        run_cmd(cc_so)

    print("=== Step 3: Capstone & ELF64 Security Audit (<= 32 KiB, 0 LSE, 0 FP, 0 NVRAM) ===")
    audit = audit_built_so(out_so)
    print(
        f"  BUILT {out_so.name}: {audit['bytes']:,} B (<= {SO_SIZE_CAP:,} B), "
        f"DT_SONAME={audit['soname']}, insns={audit['text_insns']}, SHA256={audit['sha256']}"
    )

    meta = {
        "design": DESIGN,
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "wave": "45.0",
        "level": LEVEL,
        "batch_magic": "0x42324341",
        "batch_version": 1,
        "batch_staging_path": "/tmp_wbshd/a7cii_batch.bin",
        "batch_report_path": "/tmp_wbshd/a7cii_batch_report.txt",
        "result_path": "/tmp_wbshd/readcheck_result.txt",
        "sony_test_result_path": "/tmp/Sony_Test_Result",
        "nvram_writes": 0,
        "step_nand_writes": 0,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "size_cap_bytes": SO_SIZE_CAP,
        "host_unit_tests": host_summary,
        "libraries": {
            str(LEVEL): {
                "file": SO_NAME,
                "bytes": audit["bytes"],
                "sha256": audit["sha256"],
            }
        },
        "patches": [],
        "pointers": [],
        "trees": [],
    }
    design_json = OUT_DESIGNS / f"{DESIGN}.json"
    design_json.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8", newline="\n")

    if sync_kits:
        sync_built_so_to_kits(out_so, design_json)

    return {
        "design": DESIGN,
        "level": LEVEL,
        "so_path": str(out_so),
        "design_json_path": str(design_json),
        **audit,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Build & audit Wave 45 /tmp_wbshd RAM super-loader.")
    ap.add_argument("--no-sync-kits", action="store_true", help="Keep outputs strictly in STAGE_DIR without copying to helper_c2")
    args = ap.parse_args(argv)
    info = build_super_loader(sync_kits=not args.no_sync_kits)
    print(f"PASS  {SO_NAME} ({info['bytes']} B, sha256={info['sha256']})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
