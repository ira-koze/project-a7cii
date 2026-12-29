#!/usr/bin/env python3
"""
push_mlut_cube.py — Wave 15 Track 3: Single-Shot USB 3D `.cube` -> BIONZ XR IPSX RAM MLUT Loader
Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)

Compiles any standard 17^3 or 33^3 Adobe `.cube` file into Sony's exact 48,128 B (0xbc00)
IPSX hardware binary (100.00% bit-exact with Ver. 2.01 appFw.so 0x30208d4), embeds it +
display name + slot + CRC32 into a single <= 65,520 B freestanding AArch64 `libJit.so`,
and optionally pushes it to the camera in ONE USB step via `ct6_level1_run`.

Examples:
  # Self-test (0 USB devices touched):
  python -B push_mlut_cube.py --selftest

  # Compile & stamp ready-to-push single-shot libJit.so (with instant --go activation):
  python -B push_mlut_cube.py --cube Helios2383.cube --slot 1 --name "Helios2383" --go --out mlut_s1.so

  # Dry-run compile + simulated camera verification:
  python -B push_mlut_cube.py --cube Helios2383.cube --slot 1 --name "Helios2383" --go --dry-run

  # Live USB single-shot push to ILCE-7CM2 Ver. 2.01 (100% volatile RAM, 0 NAND, 0 NVRAM):
  python -B push_mlut_cube.py --cube Helios2383.cube --slot 1 --name "Helios2383" --go --usb-send --firmware-shown 2.01
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ipsx_cube_compiler as icc  # noqa: E402


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    for cand in (HERE, HERE.parent, HERE.parent.parent, Path.cwd().resolve()):
        if (cand / "a7cii-open-gate-kit-v1").is_dir() or (cand / "a7cii-open-gate-test").is_dir():
            return cand
    return HERE


MOD_ROOT = _resolve_mod_root()
KIT_CT6  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
TEST_CT6 = MOD_ROOT / "a7cii-open-gate-test"   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"


def _resolve_default_template() -> Path:
    for cand in (
        HERE / "libJit_mlut_usb_template.so",
        MOD_ROOT / "libJit_mlut_usb_template.so",
        KIT_CT6 / "helper_c2" / "libJit_mlut_usb_template.so",
        TEST_CT6 / "helper_c2" / "libJit_mlut_usb_template.so",
    ):
        if cand.is_file():
            return cand
    return MOD_ROOT / "libJit_mlut_usb_template.so"


def _resolve_oracle_sh() -> Path:
    for cand in (
        HERE / "oracle" / "run_oracle.sh",
        MOD_ROOT / "wave15_staging" / "mlut_usb" / "oracle" / "run_oracle.sh",
    ):
        if cand.is_file():
            return cand
    return HERE / "oracle" / "run_oracle.sh"


DEFAULT_TEMPLATE = _resolve_default_template()
ORACLE_SH        = _resolve_oracle_sh()

MLUT_USB_MAGIC      = 0x554C4D57  # 'WMLU'
MLUT_ABI_VERSION    = 1
MLUT_PAYLOAD_BYTES  = 48256
MLUT_USB_FLAG_GO    = 1 << 0
MLUT_USB_FLAG_DISP  = 1 << 1
USB_MAX_SO_BYTES    = 65520

TEMPLATE_MARKER = (
    struct.pack("<IIIII3I", MLUT_USB_MAGIC, MLUT_ABI_VERSION, 0, 3, 0, 0x50544C4D, 0x31565355, 0x42554321)
    + b"MLUT_TEMPLATE_PLACEHOLDER_V1\x00"
)

FORBIDDEN_NVRAM_U32 = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)


def elf_soname(buf: bytes) -> str:
    e_phoff, = struct.unpack_from("<Q", buf, 0x20)
    e_phent, e_phnum = struct.unpack_from("<HH", buf, 0x36)
    loads, dyn = [], None
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", buf, e_phoff + i * e_phent)
        if p[0] == 1:
            loads.append(p)
        elif p[0] == 2:
            dyn = p
    if not dyn:
        return ""
    dt = {}
    for k in range(dyn[5] // 16):
        tag, val = struct.unpack_from("<qQ", buf, dyn[2] + 16 * k)
        if tag == 0:
            break
        dt.setdefault(tag, val)
    if 14 not in dt or 5 not in dt:
        return ""
    str_va = dt[5]
    str_off = None
    for p in loads:
        if p[3] <= str_va < p[3] + p[5]:
            str_off = p[2] + (str_va - p[3])
            break
    if str_off is None:
        return ""
    off = str_off + dt[14]
    end = buf.index(b"\x00", off)
    return buf[off:end].decode("ascii", "ignore")


def sanitize_name(raw: str) -> str:
    cleaned = "".join(ch if 0x20 <= ord(ch) <= 0x7E else "_" for ch in raw.strip())
    cleaned = cleaned[:63].strip()
    return cleaned or "CUSTOM_LUT"


def win_to_wsl_path(p: Path) -> str:
    s = str(p.resolve())
    if len(s) >= 2 and s[1] == ":":
        drive = s[0].lower()
        rest = s[2:].replace("\\", "/")
        return f"/mnt/{drive}{rest}"
    return s.replace("\\", "/")


def compile_cube_qemu(cube_path: Path) -> bytes:
    """Compile `.cube` using real Ver. 2.01 appFw.so 0x30208d4 under WSL2 qemu-aarch64."""
    if not ORACLE_SH.exists():
        raise FileNotFoundError(f"QEMU oracle script not found: {ORACLE_SH}")
    with tempfile.TemporaryDirectory() as td:
        out_bin = Path(td) / "oracle_out.bin"
        r = subprocess.run(
            ["wsl", "bash", win_to_wsl_path(ORACLE_SH), win_to_wsl_path(cube_path), win_to_wsl_path(out_bin)],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
        )
        if r.returncode != 0 or not out_bin.exists():
            raise RuntimeError(f"WSL2 QEMU oracle failed (rc={r.returncode}):\n{r.stdout}\n{r.stderr}")
        blob = out_bin.read_bytes()
        if len(blob) != icc.IPSX_BIN_SIZE:
            raise RuntimeError(f"Oracle output size mismatch: {len(blob)} != {icc.IPSX_BIN_SIZE}")
        return blob


def compile_cube(cube_path: Path, compiler: str = "auto", verify_qemu: bool = False) -> tuple[bytes, int, str | None, float]:
    t0 = time.perf_counter()
    py_blob, cube_n, title = icc.compile_cube_file(cube_path)
    if compiler == "qemu":
        blob = compile_cube_qemu(cube_path)
    else:
        blob = py_blob
        if verify_qemu:
            q_blob = compile_cube_qemu(cube_path)
            if q_blob != py_blob:
                diffs = sum(1 for a, b in zip(py_blob, q_blob) if a != b)
                raise AssertionError(f"Python vs Ver. 2.01 appFw QEMU mismatch: {diffs} differing bytes!")
    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    return blob, cube_n, title, elapsed_ms


def stamp_uploader_so(
    template_path: Path,
    ipsx_bin: bytes,
    slot_1based: int,
    display_name: str,
    go: bool,
    disp_lut: bool = True,
) -> tuple[bytes, int, str]:
    """Stamp compiled 48,128 B IPSX binary + metadata + IEEE CRC32 into libJit_mlut_usb_template.so."""
    if not (1 <= slot_1based <= 16):
        raise ValueError(f"--slot must be 1..16 (got {slot_1based})")
    if len(ipsx_bin) != icc.IPSX_BIN_SIZE:
        raise ValueError(f"IPSX binary must be {icc.IPSX_BIN_SIZE} B (got {len(ipsx_bin)} B)")
    if not template_path.exists():
        raise FileNotFoundError(f"Uploader template not found: {template_path}")

    raw = bytearray(template_path.read_bytes())
    if len(raw) > USB_MAX_SO_BYTES:
        raise ValueError(f"Template exceeds USB limit ({len(raw)} > {USB_MAX_SO_BYTES} B)")
    soname = elf_soname(bytes(raw))
    if soname != "libJit.so":
        raise ValueError(f"Template has wrong DT_SONAME: {soname!r}")

    off = raw.find(TEMPLATE_MARKER)
    if off < 0 or raw.find(TEMPLATE_MARKER, off + 1) != -1:
        raise RuntimeError("Could not locate unique WMLU template payload marker")
    if (off & 63) != 0 or off + MLUT_PAYLOAD_BYTES > len(raw):
        raise RuntimeError(f"Invalid template payload offset/bounds: 0x{off:x}")

    clean_name = sanitize_name(display_name)
    name64 = clean_name.encode("ascii").ljust(64, b"\x00")
    flags = (MLUT_USB_FLAG_GO if go else 0) | (MLUT_USB_FLAG_DISP if disp_lut else 0)
    crc = zlib.crc32(name64 + ipsx_bin) & 0xFFFFFFFF

    payload = (
        struct.pack("<IIIII3I", MLUT_USB_MAGIC, MLUT_ABI_VERSION, slot_1based - 1, flags, crc, 0, 0, 0)
        + name64
        + ipsx_bin
        + (b"\x00" * 32)
    )
    assert len(payload) == MLUT_PAYLOAD_BYTES
    raw[off : off + MLUT_PAYLOAD_BYTES] = payload

    out_bytes = bytes(raw)
    assert len(out_bytes) <= USB_MAX_SO_BYTES
    assert elf_soname(out_bytes) == "libJit.so"
    for w in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", w) not in out_bytes, f"Forbidden NVRAM addr 0x{w:08x}"
    assert b"/usr/data/lut" not in out_bytes, "Forbidden /usr/data/lut reference!"
    assert b"LICENSE_TYPE_" not in out_bytes, "Forbidden LICENSE_TYPE_ reference!"

    sha = hashlib.sha256(out_bytes).hexdigest()
    return out_bytes, crc, sha


def _load_ct6_runner():
    ct6_dir = KIT_CT6 if (KIT_CT6 / "c2_level_run.py").exists() else TEST_CT6
    if not (ct6_dir / "c2_level_run.py").exists():
        raise FileNotFoundError(f"c2_level_run.py not found under {KIT_CT6} or {TEST_CT6}")
    for p in (str(ct6_dir.parent / "CT1_usb_first_contact"), str(ct6_dir)):
        if p not in sys.path:
            sys.path.insert(0, p)
    import c2_level_run as M  # noqa: E402
    import ct6_level1_run as R  # noqa: E402
    import ct1_common as c  # noqa: E402
    return ct6_dir, M, R, c


def run_simulated_camera_check(so_bytes: bytes, sha: str) -> list[str]:
    """Run ct6_level1_run simulated camera protocol check on our stamped .so (0 USB devices touched!)."""
    _, M, R, c = _load_ct6_runner()
    M.install()
    saved_sha = R.LIB_SHA256
    saved_known = dict(R.KNOWN_LIBS)
    try:
        R.LIB_SHA256 = sha
        R.KNOWN_LIBS[sha] = "mlut_usb_uploader single-shot .so"
        checks = []

        # 1. Clean camera -> SET_FILE2 once -> loaded once -> GET_FILE2 result -> FILE_DELETE2 -> gone
        s, sim, stopped = R.simulate(so_bytes, R.body_run)
        names = R.sent(s)
        lp = R.LIB_PATH.decode()
        assert not stopped and not sim.unexpected, f"Sim failed: {stopped} / {sim.unexpected}"
        assert names.count("SET_FILE2") == 1 and names.count("FILE_DELETE2") == 1
        assert sim.loads == 1 and lp not in sim.fs
        checks.append("clean single-shot push: 1 SET_FILE2, 1 dlopen, result read, 1 FILE_DELETE2, clean after")

        # 2. Leftover self-library on service partition -> deleted first, then clean single-shot push
        s2, sim2, stopped2 = R.simulate(so_bytes, R.body_run, files={lp: so_bytes})
        names2 = R.sent(s2)
        assert not stopped2 and not sim2.unexpected and names2.count("FILE_DELETE2") == 2 and names2.count("SET_FILE2") == 1
        assert sim2.loads == 1 and lp not in sim2.fs
        checks.append("leftover cleanup: deleted prior libJit.so, then single-shot push succeeded")

        # 3. Unknown foreign file at /tmp/jiritsu/libJit.so -> refuses without writing!
        s3, sim3, stopped3 = R.simulate(so_bytes, R.body_run, files={lp: b"foreign-file"})
        assert stopped3 and "SET_FILE2" not in R.sent(s3) and "FILE_DELETE2" not in R.sent(s3)
        checks.append("foreign file guard: refused cleanly with 0 writes")
        return checks
    finally:
        R.LIB_SHA256 = saved_sha
        R.KNOWN_LIBS.clear()
        R.KNOWN_LIBS.update(saved_known)


def push_over_usb(so_bytes: bytes, sha: str, firmware_shown: str, remove_lib: str | None) -> int:
    """Push stamped single-shot libJit.so to ILCE-7CM2 over USB via ct6_level1_run (0 edits to kit files!)."""
    if firmware_shown != "2.01":
        raise SystemExit("Live USB push requires --firmware-shown 2.01 for Sony ILCE-7CM2. Nothing was sent.")
    if remove_lib and not re.fullmatch(r"[0-9a-fA-F]{64}", remove_lib):
        raise SystemExit("--remove-library must be 64 hex chars. Nothing was sent.")

    ct6_dir, M, R, _ = _load_ct6_runner()
    if remove_lib:
        M.EXTRA_LIBS[remove_lib.lower()] = "user-specified --remove-library"
    M.install()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, M.c, service_required=True)

    import json as _json
    cam_priv = Path(ct6_dir).parents[1] / "camera_private"
    before = set(cam_priv.glob("CT6_*")) if cam_priv.is_dir() else set()
    with tempfile.TemporaryDirectory(prefix="mlut_usb_") as td:
        tmp_so = Path(td) / "libJit_mlut_usb_push.so"
        tmp_so.write_bytes(so_bytes)
        # ct6_level1_run.py resolves `(HERE / "helper" / path)`; passing absolute resolved path always resolves to tmp_so!
        abs_path = str(tmp_so.resolve())
        design_key = "mlut_usb_push_v1"
        R.DESIGN_LIBS[design_key] = {1: (abs_path, sha)}
        R.KNOWN_LIBS[sha] = "mlut_usb_uploader single-shot .so"

        saved_argv = list(sys.argv)
        try:
            sys.argv = [
                "c2_level_run.py",
                "--go",
                "--level", "1",
                "--design", design_key,
                "--firmware-shown", firmware_shown,
                "--library-sha256", sha,
            ]
            R.main()
        finally:
            sys.argv = saved_argv
            R.DESIGN_LIBS.pop(design_key, None)

    after = sorted(set(cam_priv.glob("CT6_*")) - before) if cam_priv.is_dir() else []
    if not after:
        print("ERROR: push_mlut_cube.py did not create a new CT6 session folder.")
        return 1
    newest = after[-1]
    mpath = newest / "manifest.json"
    if not mpath.is_file():
        print(f"ERROR: missing manifest.json in {newest.name}.")
        return 1
    try:
        m = _json.loads(mpath.read_text(encoding="utf-8"))
    except Exception as exc:
        print(f"ERROR: malformed manifest.json in {newest.name}: {exc}")
        return 1
    ct6 = (m.get("results") or {}).get("ct6") or {}
    if m.get("status") != "completed":
        print(f"ERROR: MLUT USB push session {newest.name} did not complete (status={m.get('status')!r}).")
        return 1
    if ct6.get("library_on_camera_after") is not False:
        print(f"ERROR: helper /tmp/jiritsu/libJit.so removal not confirmed in {newest.name} (library_on_camera_after={ct6.get('library_on_camera_after')!r}).")
        return 1
    if ct6.get("result_found") is not True:
        print(f"ERROR: MLUT USB push session {newest.name} did not capture readcheck_result.txt.")
        return 1
    return 0


def make_synthetic_cube(n: int, title: str, warm: bool = False) -> str:
    lines = [f'TITLE "{title}"', f"LUT_3D_SIZE {n}"]
    denom = float(n - 1)
    for b in range(n):
        for g in range(n):
            for r in range(n):
                rf, gf, bf = r / denom, g / denom, b / denom
                if warm:
                    rf = min(1.0, rf * 1.06 + 0.01)
                    gf = min(1.0, gf * 0.99)
                    bf = max(0.0, bf * 0.91 - 0.005)
                lines.append(f"{rf:.6f} {gf:.6f} {bf:.6f}")
    return "\n".join(lines) + "\n"


def run_selftest(template_path: Path, verify_qemu: bool = False) -> int:
    print("=== push_mlut_cube.py --selftest (0 USB devices touched) ===")
    if not template_path.exists():
        raise SystemExit(f"Template missing: {template_path}. Run build_mlut_ram_v1.py first.")

    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        c17 = td / "selftest_17.cube"
        c33 = td / "selftest_33.cube"
        c17.write_text(make_synthetic_cube(17, "Selftest17_Warm", warm=True), encoding="ascii")
        c33.write_text(make_synthetic_cube(33, "Helios2383_Test", warm=True), encoding="ascii")

        # Test 1: 17^3 compile + upload-only stamp
        b17, n17, t17, ms17 = compile_cube(c17, compiler="python", verify_qemu=verify_qemu)
        assert n17 == 17 and len(b17) == icc.IPSX_BIN_SIZE and t17 == "Selftest17_Warm"
        assert struct.unpack_from("<31I", b17, icc.IPSX_SRAM_SIZE) == icc.IPSX_REG_WORDS
        so17, crc17, sha17 = stamp_uploader_so(template_path, b17, slot_1based=3, display_name=t17, go=False)
        print(f"  [PASS] 17^3 compile ({ms17:.1f} ms) + stamp slot=3 go=0: {len(so17):,} B, CRC32=0x{crc17:08x}, SHA={sha17[:16]}...")

        # Test 2: 33^3 compile + --go stamp + simulated camera transport
        b33, n33, t33, ms33 = compile_cube(c33, compiler="python", verify_qemu=verify_qemu)
        assert n33 == 33 and len(b33) == icc.IPSX_BIN_SIZE and t33 == "Helios2383_Test"
        assert struct.unpack_from("<31I", b33, icc.IPSX_SRAM_SIZE) == icc.IPSX_REG_WORDS
        so33, crc33, sha33 = stamp_uploader_so(template_path, b33, slot_1based=1, display_name="Helios2383", go=True)
        assert len(so33) <= USB_MAX_SO_BYTES and elf_soname(so33) == "libJit.so"
        print(f"  [PASS] 33^3 compile ({ms33:.1f} ms) + stamp slot=1 go=1: {len(so33):,} B, CRC32=0x{crc33:08x}, SHA={sha33[:16]}...")

        # Test 3: Verify stamped header fields decode back identically
        off = template_path.read_bytes().find(TEMPLATE_MARKER)
        mg, ver, sl, flg, crc_stored = struct.unpack_from("<5I", so33, off)
        nm_stored = so33[off + 0x20 : off + 0x60].split(b"\x00", 1)[0].decode("ascii")
        assert (mg, ver, sl, flg, crc_stored, nm_stored) == (MLUT_USB_MAGIC, 1, 0, 3, crc33, "Helios2383")
        assert so33[off + 0x60 : off + 0x60 + icc.IPSX_BIN_SIZE] == b33
        print("  [PASS] Stamped ELF payload header, name, CRC32, and 48,128 B IPSX binary verified")

        # Test 4: Simulated Sony USB camera transport via ct6_level1_run
        sim_checks = run_simulated_camera_check(so33, sha33)
        for ch in sim_checks:
            print(f"  [PASS] ct6 sim: {ch}")

    print("ALL push_mlut_cube.py SELFTEST CHECKS PASSED (0 USB devices touched)!")
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Compile a 17^3 or 33^3 .cube LUT into a single-shot <=65,520 B libJit.so for Sony ILCE-7CM2 RAM MLUT."
    )
    ap.add_argument("--cube", type=Path, help="Path to 17^3 or 33^3 .cube file")
    ap.add_argument("--slot", type=int, default=1, help="Target volatile RAM MLUT slot (1..16)")
    ap.add_argument("--name", type=str, default=None, help="Display name (max 63 ASCII chars; defaults to TITLE or filename)")
    ap.add_argument("--go", action="store_true", help="Live-activate immediately on camera via DMM + PID 0x4155 + SetVfxMlutParam")
    ap.add_argument("--no-disp-lut", action="store_true", help="Do not toggle Display LUT=On when --go activates")
    ap.add_argument("--compiler", choices=("auto", "python", "qemu"), default="auto", help="IPSX compiler backend")
    ap.add_argument("--verify-qemu", action="store_true", help="Cross-check pure-Python output bit-for-bit against WSL2 Ver. 2.01 QEMU oracle")
    ap.add_argument("--template", type=Path, default=DEFAULT_TEMPLATE, help="Path to libJit_mlut_usb_template.so")
    ap.add_argument("--out", type=Path, default=None, help="Write stamped single-shot libJit.so to this path (no USB transfer)")
    ap.add_argument("--dry-run", action="store_true", help="Compile, stamp, and run simulated camera check (no USB transfer)")
    ap.add_argument("--usb-send", action="store_true", help="Push stamped libJit.so to connected ILCE-7CM2 over USB")
    ap.add_argument("--firmware-shown", type=str, default="", help="Camera firmware version confirmation ('2.01') for --usb-send")
    ap.add_argument("--remove-library", type=str, default=None, help="SHA-256 of an unknown leftover /tmp/jiritsu/libJit.so to clear first")
    ap.add_argument("--selftest", action="store_true", help="Run built-in self-test suite (0 USB devices touched)")
    args = ap.parse_args(argv)

    if args.selftest:
        return run_selftest(args.template, verify_qemu=args.verify_qemu)

    if not args.cube:
        ap.error("--cube <path.cube> is required (unless --selftest is given)")
    if not args.cube.exists():
        raise SystemExit(f"Cube file not found: {args.cube}")
    if not (1 <= args.slot <= 16):
        raise SystemExit(f"--slot must be in 1..16 (got {args.slot})")

    blob, cube_n, title, ms = compile_cube(args.cube, compiler=args.compiler, verify_qemu=args.verify_qemu)
    disp_name = sanitize_name(args.name or title or args.cube.stem)
    so_bytes, crc, sha = stamp_uploader_so(
        args.template, blob, slot_1based=args.slot, display_name=disp_name,
        go=args.go, disp_lut=(not args.no_disp_lut),
    )

    print(f"Compiled {args.cube.name} ({cube_n}^3 -> 48,128 B IPSX in {ms:.1f} ms, compiler={args.compiler})")
    print(f"Stamped single-shot libJit.so: {len(so_bytes):,} B (<= 65,520 B), slot={args.slot}, "
          f"name={disp_name!r}, go={int(args.go)}, CRC32=0x{crc:08x}")
    print(f"SHA-256: {sha}")

    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_bytes(so_bytes)
        print(f"Wrote: {args.out}")

    if args.dry_run or (not args.usb_send and not args.out):
        sim_checks = run_simulated_camera_check(so_bytes, sha)
        for ch in sim_checks:
            print(f"  [SIM PASS] {ch}")
        if not args.usb_send:
            print("Dry-run complete (0 USB packets sent). Add --usb-send --firmware-shown 2.01 to push to camera.")
        return 0

    if args.usb_send:
        return push_over_usb(so_bytes, sha, args.firmware_shown, args.remove_library)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
