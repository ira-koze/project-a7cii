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
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path
from typing import Mapping, Sequence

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


LIVE_RAM_OK_NOTE = "[OK] Live 3D-MLUT pushed directly into active RAM session — NO cold boot or battery pull needed!"
_HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
_SESSION_FOLDER_RE = re.compile(r"^Session folder:\s*(.+?)\s*$", re.MULTILINE)


class _TeeStdout:
    """Tee stdout chunks into a buffer while still streaming live to the original stdout."""

    def __init__(self, wrapped):
        self._wrapped = wrapped
        self._chunks: list[str] = []

    def write(self, data: str) -> int:
        if data:
            self._chunks.append(data)
        return self._wrapped.write(data)

    def flush(self) -> None:
        self._wrapped.flush()

    def isatty(self) -> bool:
        return bool(getattr(self._wrapped, "isatty", lambda: False)())

    @property
    def encoding(self):
        return getattr(self._wrapped, "encoding", "utf-8")

    def getvalue(self) -> str:
        return "".join(self._chunks)


def _candidate_camera_private_roots(
    ct6_dir: Path,
    ct1_common_mod=None,
    *,
    mod_root: Path | None = None,
) -> list[Path]:
    """Return deduplicated candidate `camera_private` roots across active & sibling kits."""
    raw_cands: list[Path] = []
    if ct1_common_mod is not None:
        priv = getattr(ct1_common_mod, "PRIVATE_ROOT", None)
        if priv:
            raw_cands.append(Path(priv))

    resolved_ct6 = Path(ct6_dir).resolve()
    # Layout: <kit>/windows/tools/camera_tests/CT6_memory_read_check -> parents[2] == <kit>/windows
    if len(resolved_ct6.parents) >= 3:
        raw_cands.append(resolved_ct6.parents[2] / "camera_private")
    # Also tolerate custom/flattened layouts where camera_private sits one level closer
    if len(resolved_ct6.parents) >= 2:
        raw_cands.append(resolved_ct6.parents[1] / "camera_private")

    if mod_root is None:
        up_env = os.environ.get("A7CII_UPSTREAM_DIR", "").strip()
        if up_env:
            raw_cands.append(Path(up_env) / "windows" / "camera_private")

        for kit_ct6 in (KIT_CT6, TEST_CT6):
            if len(kit_ct6.parents) >= 3:
                raw_cands.append(kit_ct6.parents[2] / "camera_private")

    # Sibling kit folders sharing the same parent mod root (e.g. a7cii-open-gate-kit-v1 & a7cii-open-gate-test)
    kit_parents: list[Path] = [mod_root if mod_root is not None else MOD_ROOT]
    if len(resolved_ct6.parents) >= 5:
        kit_parents.append(resolved_ct6.parents[4])
    for parent in kit_parents:
        try:
            if parent.is_dir():
                for child in sorted(parent.iterdir()):
                    cand = child / "windows" / "camera_private"
                    if cand.is_dir():
                        raw_cands.append(cand)
        except OSError:
            pass

    out: list[Path] = []
    seen: set[str] = set()
    for p in raw_cands:
        try:
            rp = p.resolve()
        except OSError:
            rp = p
        key = str(rp).lower() if os.name == "nt" else str(rp)
        if key not in seen:
            seen.add(key)
            out.append(rp)
    return out


def _extract_session_folder_from_output(stdout_text: str) -> Path | None:
    """Parse the exact `Session folder: <path>` emitted by ct1_common.Session.finish()."""
    matches = _SESSION_FOLDER_RE.findall(stdout_text or "")
    for raw in reversed(matches):
        cleaned = raw.strip().strip('"').strip("'")
        if cleaned:
            return Path(cleaned)
    return None


def _find_created_ct6_session(
    stdout_text: str,
    roots: Sequence[Path],
    before_by_root: Mapping[Path, set[Path]],
) -> Path | None:
    """Locate the newly created CT6 session folder via stdout first, then across all sibling roots."""
    parsed = _extract_session_folder_from_output(stdout_text)
    if parsed is not None and parsed.is_dir():
        return parsed

    new_dirs: list[Path] = []
    seen: set[str] = set()
    for root in roots:
        if not root.is_dir():
            continue
        before = before_by_root.get(root, set())
        for cand in root.glob("CT6_*"):
            if not cand.is_dir() or cand in before:
                continue
            key = str(cand.resolve()).lower() if os.name == "nt" else str(cand.resolve())
            if key not in seen:
                seen.add(key)
                new_dirs.append(cand)
    if not new_dirs:
        return None
    new_dirs.sort(key=lambda p: (p.stat().st_mtime, p.name))
    return new_dirs[-1]


def _extract_result_sha_from_manifest(man: Mapping) -> str | None:
    """Extract the most recent saved camera RAM result SHA-256 from any CT6 manifest."""
    if not isinstance(man, Mapping):
        return None
    results = man.get("results") or {}
    if isinstance(results, Mapping):
        for key in ("ct6", "super_ct6"):
            blk = results.get(key)
            if isinstance(blk, Mapping):
                res = blk.get("result")
                if isinstance(res, Mapping):
                    sha = res.get("sha256")
                    if isinstance(sha, str) and _HEX64_RE.fullmatch(sha):
                        return sha.lower()
        one_sess = results.get("one_session")
        if isinstance(one_sess, Mapping):
            steps = one_sess.get("steps")
            if isinstance(steps, list):
                for st in reversed(steps):
                    if not isinstance(st, Mapping):
                        continue
                    ct6 = st.get("ct6")
                    if isinstance(ct6, Mapping):
                        res = ct6.get("result")
                        if isinstance(res, Mapping):
                            sha = res.get("sha256")
                            if isinstance(sha, str) and _HEX64_RE.fullmatch(sha):
                                return sha.lower()
    files = man.get("files") or {}
    if isinstance(files, Mapping):
        rc_info = files.get("readcheck_result.txt")
        if isinstance(rc_info, Mapping):
            sha = rc_info.get("sha256")
            if isinstance(sha, str) and _HEX64_RE.fullmatch(sha):
                return sha.lower()
    return None


def _find_latest_saved_result_sha(roots: Sequence[Path]) -> str | None:
    """Find the most recent saved result SHA-256 across all sibling camera_private roots."""
    sessions: list[Path] = []
    seen: set[str] = set()
    for root in roots:
        if not root.is_dir():
            continue
        for cand in root.glob("CT6_*"):
            if not cand.is_dir():
                continue
            key = str(cand.resolve()).lower() if os.name == "nt" else str(cand.resolve())
            if key not in seen:
                seen.add(key)
                sessions.append(cand)
    sessions.sort(key=lambda p: (p.name, p.stat().st_mtime), reverse=True)
    for folder in sessions:
        mpath = folder / "manifest.json"
        if not mpath.is_file():
            continue
        try:
            man = json.loads(mpath.read_text(encoding="utf-8"))
        except Exception:
            continue
        sha = _extract_result_sha_from_manifest(man)
        if sha:
            return sha
    return None


def _parse_mlut_uploader_result(result_text: str) -> tuple[bool, str, dict[str, str]]:
    """Parse `readcheck_result.txt` / `result_*.bin` written by mlut_usb_uploader.c."""
    lines = [ln.strip() for ln in (result_text or "").splitlines() if ln.strip()]
    err_lines = [ln for ln in lines if ln.startswith("!!")]
    if err_lines:
        return False, f"camera MLUT uploader reported error: {err_lines[0]}", {}

    done_line = next((ln for ln in reversed(lines) if ln.startswith("DONE: MLUT ")), None)
    if not done_line:
        return False, "camera result file did not contain a 'DONE: MLUT ...' confirmation line.", {}

    parsed: dict[str, str] = {}
    body = done_line[len("DONE: MLUT "):]
    # Note: `name=...` may contain spaces, so split known trailing key=value tokens from the right/regex.
    m_mode = re.search(r"\bmode=(\S+)", body)
    m_slot = re.search(r"\bslot=(\d+)", body)
    m_go = re.search(r"\bgo=(\d+)", body)
    m_act = re.search(r"\bactivated=(\d+)", body)
    m_ok = re.search(r"\bok=(\d+)", body)
    m_name = re.search(r"\bname=(.+?)\s+go=", body)
    if m_mode:
        parsed["mode"] = m_mode.group(1)
    if m_slot:
        parsed["slot"] = m_slot.group(1)
    if m_name:
        parsed["name"] = m_name.group(1).strip()
    if m_go:
        parsed["go"] = m_go.group(1)
    if m_act:
        parsed["activated"] = m_act.group(1)
    if m_ok:
        parsed["ok"] = m_ok.group(1)

    if parsed.get("ok") != "1":
        return False, f"camera MLUT uploader did not confirm ok=1 ({done_line}).", parsed
    if parsed.get("go") == "1" and parsed.get("activated") != "1":
        return False, f"camera MLUT uploader did not confirm live activation ({done_line}).", parsed
    return True, done_line, parsed


def _verify_mlut_session_result(session_dir: Path) -> tuple[bool, str, dict[str, str]]:
    """Verify manifest.json + captured readcheck_result.txt / result_*.bin in the created CT6 session folder."""
    mpath = session_dir / "manifest.json"
    if not mpath.is_file():
        return False, f"missing manifest.json in {session_dir.name}.", {}
    try:
        m = json.loads(mpath.read_text(encoding="utf-8"))
    except Exception as exc:
        return False, f"malformed manifest.json in {session_dir.name}: {exc}", {}

    ct6 = (m.get("results") or {}).get("ct6") or {}
    if m.get("status") != "completed":
        err = m.get("error") or m.get("status")
        return False, f"MLUT USB push session {session_dir.name} did not complete (status={m.get('status')!r}, detail={err!r}).", {}
    if ct6.get("library_on_camera_after") is not False:
        return False, (
            f"helper /tmp/jiritsu/libJit.so removal not confirmed in {session_dir.name} "
            f"(library_on_camera_after={ct6.get('library_on_camera_after')!r})."
        ), {}
    if ct6.get("result_found") is not True:
        return False, f"MLUT USB push session {session_dir.name} did not capture a camera result file.", {}

    # Inspect captured result payload (readcheck_result.txt and/or result_*.bin)
    result_candidates: list[Path] = []
    rc_txt = session_dir / "readcheck_result.txt"
    if rc_txt.is_file():
        result_candidates.append(rc_txt)
    result_candidates.extend(sorted(session_dir.glob("result_*.bin")))
    if not result_candidates:
        return False, f"MLUT USB push session {session_dir.name} is missing readcheck_result.txt / result_*.bin.", {}

    last_err = ""
    for cand in result_candidates:
        raw_bytes = cand.read_bytes()
        text = raw_bytes.decode("utf-8", errors="replace")
        ok, detail, parsed = _parse_mlut_uploader_result(text)
        if ok:
            parsed["result_file"] = cand.name
            return True, detail, parsed
        last_err = f"{cand.name}: {detail}"
    return False, f"MLUT USB push verification failed in {session_dir.name} ({last_err}).", {}


def push_over_usb(
    so_bytes: bytes,
    sha: str,
    firmware_shown: str,
    remove_lib: str | None,
    clear_result: str | None = None,
) -> int:
    """Push stamped single-shot libJit.so to ILCE-7CM2 over USB via ct6_level1_run (0 edits to kit files!)."""
    if firmware_shown != "2.01":
        raise SystemExit("Live USB push requires --firmware-shown 2.01 for Sony ILCE-7CM2. Nothing was sent.")
    if remove_lib and not _HEX64_RE.fullmatch(remove_lib):
        raise SystemExit("--remove-library must be 64 hex chars. Nothing was sent.")
    if clear_result and not _HEX64_RE.fullmatch(clear_result):
        raise SystemExit("--clear-result must be 64 hex chars. Nothing was sent.")

    ct6_dir, M, R, c_mod = _load_ct6_runner()
    if remove_lib:
        M.EXTRA_LIBS[remove_lib.lower()] = "user-specified --remove-library"
    M.install()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, M.c, service_required=True)

    roots = _candidate_camera_private_roots(ct6_dir, ct1_common_mod=c_mod)
    before_by_root = {
        r: (set(r.glob("CT6_*")) if r.is_dir() else set())
        for r in roots
    }
    auto_clear_sha = clear_result.lower() if clear_result else _find_latest_saved_result_sha(roots)

    tee = _TeeStdout(sys.stdout)
    with tempfile.TemporaryDirectory(prefix="mlut_usb_") as td:
        tmp_so = Path(td) / "libJit_mlut_usb_push.so"
        tmp_so.write_bytes(so_bytes)
        # ct6_level1_run.py resolves `(HERE / "helper" / path)`; passing absolute resolved path always resolves to tmp_so!
        abs_path = str(tmp_so.resolve())
        design_key = "mlut_usb_push_v1"
        R.DESIGN_LIBS[design_key] = {1: (abs_path, sha)}
        R.KNOWN_LIBS[sha] = "mlut_usb_uploader single-shot .so"

        saved_argv = list(sys.argv)
        saved_stdout = sys.stdout
        try:
            argv_run = [
                "c2_level_run.py",
                "--go",
                "--level", "1",
                "--design", design_key,
                "--firmware-shown", firmware_shown,
                "--library-sha256", sha,
            ]
            if auto_clear_sha:
                argv_run.extend(["--clear-result", auto_clear_sha])
            sys.argv = argv_run
            sys.stdout = tee
            R.main()
        finally:
            sys.stdout = saved_stdout
            sys.argv = saved_argv
            R.DESIGN_LIBS.pop(design_key, None)

    newest = _find_created_ct6_session(tee.getvalue(), roots, before_by_root)
    if newest is None:
        print("ERROR: push_mlut_cube.py did not create a new CT6 session folder.")
        return 1

    ok, detail, parsed = _verify_mlut_session_result(newest)
    if not ok:
        print(f"ERROR: {detail}")
        return 1

    print(f"Verified camera result ({newest.name}/{parsed.get('result_file', 'readcheck_result.txt')}): {detail}")
    print(LIVE_RAM_OK_NOTE)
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

        # Test 5: Offline regression ? sibling-kit CT6 session detection, result parsing, and live-RAM note (0 USB!)
        sib_root = td / "mock_mod_root"
        kit1_priv = sib_root / "a7cii-open-gate-kit-v1" / "windows" / "camera_private"
        kit0_priv = sib_root / "a7cii-open-gate-test" / "windows" / "camera_private"
        kit1_priv.mkdir(parents=True)
        kit0_priv.mkdir(parents=True)
        fake_ct6 = sib_root / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        fake_ct6.mkdir(parents=True)

        roots = _candidate_camera_private_roots(fake_ct6, mod_root=sib_root)
        assert kit0_priv.resolve() in roots and kit1_priv.resolve() in roots, f"Missing sibling roots: {roots}"

        # Seed a prior telemetry one_session manifest (multi-step) + a stopped session to verify auto --clear-result SHA discovery
        prior_sha = "a" * 64
        tele_dir = kit1_priv / "CT6_20261231T153746Z_telemetry_all_ntsc_58steps"
        tele_dir.mkdir()
        (tele_dir / "manifest.json").write_text(json.dumps({
            "status": "completed",
            "results": {"one_session": {"steps": [{"ct6": {"result": {"sha256": prior_sha}}}]}},
        }), encoding="utf-8")
        stopped_dir = kit1_priv / "CT6_20261231T154314Z_level1_run_mlut_usb_push_v1"
        stopped_dir.mkdir()
        (stopped_dir / "manifest.json").write_text(json.dumps({
            "status": "stopped",
            "error": "StopTest: a result file is already on the RAM disk",
            "results": {"ct6": {"library_sent": False}},
        }), encoding="utf-8")
        assert _find_latest_saved_result_sha(roots) == prior_sha

        before_map = {r: (set(r.glob("CT6_*")) if r.is_dir() else set()) for r in roots}
        # Simulate c2_level_run creating a CT6 session in the SIBLING kit root (kit1) while ct6_dir is kit0!
        sess_dir = kit1_priv / "CT6_20261231T154349Z_level1_run_mlut_usb_push_v1"
        sess_dir.mkdir()
        (sess_dir / "manifest.json").write_text(json.dumps({
            "status": "completed",
            "results": {"ct6": {"library_on_camera_after": False, "result_found": True, "result": {"sha256": "b" * 64}}},
        }), encoding="utf-8")
        (sess_dir / "readcheck_result.txt").write_text(
            "mlut_usb_uploader 1 (Wave 15 Track 3, 100% volatile RAM)\n"
            "DONE: MLUT mode=pooled slot=1 name=Reggie_s Portra go=1 activated=1 valid_mask=0x1 ok=1\n",
            encoding="utf-8",
        )

        # 5a. Stdout `Session folder:` parsing finds sibling kit folder immediately
        fake_stdout = (
            "Library sent: yes. On the camera now: no (confirmed).\n"
            "When this test sequence is over, cold boot the camera (battery out for 10 seconds)...\n"
            f"Session folder: {sess_dir}\n"
            "Stage level1_run_mlut_usb_push_v1: completed\n"
        )
        found_a = _find_created_ct6_session(fake_stdout, roots, before_map)
        assert found_a == sess_dir
        # 5b. Fallback root scan ALSO finds sibling kit folder even without stdout line
        found_b = _find_created_ct6_session("", roots, before_map)
        assert found_b is not None and found_b.resolve() == sess_dir.resolve()
        # 5c. Verification passes on readcheck_result.txt AND on result_*.bin, rejects !! errors
        ok_res, detail_res, parsed_res = _verify_mlut_session_result(sess_dir)
        assert ok_res and parsed_res.get("slot") == "1" and parsed_res.get("ok") == "1", (ok_res, detail_res, parsed_res)

        bin_sess = kit1_priv / "CT6_20261231T154350Z_level1_run_mlut_usb_push_v1"
        bin_sess.mkdir()
        (bin_sess / "manifest.json").write_text(json.dumps({
            "status": "completed",
            "results": {"ct6": {"library_on_camera_after": False, "result_found": True}},
        }), encoding="utf-8")
        (bin_sess / "result_slot01.bin").write_bytes(
            b"mlut_usb_uploader 1\nDONE: MLUT mode=standalone slot=1 name=Portra go=1 activated=1 ipc_err=0 vfx_err=0 ok=1\n"
        )
        ok_bin, _, parsed_bin = _verify_mlut_session_result(bin_sess)
        assert ok_bin and parsed_bin.get("result_file") == "result_slot01.bin"

        bad_sess = kit1_priv / "CT6_20261231T154351Z_level1_run_mlut_usb_push_v1"
        bad_sess.mkdir()
        (bad_sess / "manifest.json").write_text(json.dumps({
            "status": "completed",
            "results": {"ct6": {"library_on_camera_after": False, "result_found": True}},
        }), encoding="utf-8")
        (bad_sess / "readcheck_result.txt").write_text("!! lut_copy_to_dmm failed\n", encoding="utf-8")
        ok_bad, err_bad, _ = _verify_mlut_session_result(bad_sess)
        assert not ok_bad and "lut_copy_to_dmm" in err_bad
        # 5d. End-to-end offline push_over_usb mock (sibling kit root, live stdout tee, auto --clear-result, live-RAM note)
        e2e_root = td / "mock_e2e_root"
        e2e_kit0_ct6 = e2e_root / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        e2e_kit0_priv = e2e_root / "a7cii-open-gate-test" / "windows" / "camera_private"
        e2e_kit1_priv = e2e_root / "a7cii-open-gate-kit-v1" / "windows" / "camera_private"
        e2e_kit0_ct6.mkdir(parents=True)
        e2e_kit0_priv.mkdir(parents=True)
        e2e_kit1_priv.mkdir(parents=True)
        # Seed a prior saved result in kit1 so auto --clear-result discovers it
        e2e_prev_sha = "c" * 64
        e2e_prev = e2e_kit1_priv / "CT6_20261231T150000Z_level1_run_mlut_usb_push_v1"
        e2e_prev.mkdir()
        (e2e_prev / "manifest.json").write_text(json.dumps({
            "status": "completed",
            "results": {"ct6": {"result": {"sha256": e2e_prev_sha}}},
        }), encoding="utf-8")

        captured_run_argv: list[str] = []
        e2e_created = e2e_kit1_priv / "CT6_20261231T154355Z_level1_run_mlut_usb_push_v1"

        class _FakeC:
            PRIVATE_ROOT = e2e_kit1_priv

        class _FakeM:
            EXTRA_LIBS = {}
            c = _FakeC()

            @staticmethod
            def install():
                pass

        class _FakeR:
            DESIGN_LIBS = {}
            KNOWN_LIBS = {}

            @staticmethod
            def main():
                captured_run_argv[:] = list(sys.argv)
                e2e_created.mkdir(parents=True, exist_ok=True)
                (e2e_created / "manifest.json").write_text(json.dumps({
                    "status": "completed",
                    "results": {"ct6": {"library_on_camera_after": False, "result_found": True, "result": {"sha256": "d" * 64}}},
                }), encoding="utf-8")
                (e2e_created / "readcheck_result.txt").write_text(
                    "mlut_usb_uploader 1 (Wave 15 Track 3, 100% volatile RAM)\n"
                    "DONE: MLUT mode=pooled slot=1 name=Reggie_s Portra go=1 activated=1 valid_mask=0x1 ok=1\n",
                    encoding="utf-8",
                )
                print("Library sent: yes. On the camera now: no (confirmed).")
                print("When this test sequence is over, cold boot the camera (battery out for 10 seconds)...")
                print(f"Session folder: {e2e_created}")
                print("Stage level1_run_mlut_usb_push_v1: completed")

        import io as _io
        import camera_identity_gate as _cig_mod
        saved_loader = globals()["_load_ct6_runner"]
        saved_gate = _cig_mod.install_identity_gate
        saved_mod_root = globals()["MOD_ROOT"]
        saved_kit_ct6 = globals()["KIT_CT6"]
        saved_test_ct6 = globals()["TEST_CT6"]
        cap_out = _io.StringIO()
        saved_out = sys.stdout
        try:
            globals()["_load_ct6_runner"] = lambda: (e2e_kit0_ct6, _FakeM, _FakeR, _FakeC)
            globals()["MOD_ROOT"] = e2e_root
            globals()["KIT_CT6"] = e2e_root / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
            globals()["TEST_CT6"] = e2e_kit0_ct6
            _cig_mod.install_identity_gate = lambda *a, **kw: None
            sys.stdout = cap_out
            rc_e2e = push_over_usb(so33, sha33, "2.01", None)
        finally:
            sys.stdout = saved_out
            globals()["_load_ct6_runner"] = saved_loader
            globals()["MOD_ROOT"] = saved_mod_root
            globals()["KIT_CT6"] = saved_kit_ct6
            globals()["TEST_CT6"] = saved_test_ct6
            _cig_mod.install_identity_gate = saved_gate

        e2e_text = cap_out.getvalue()
        assert rc_e2e == 0, f"Offline e2e push_over_usb failed (rc={rc_e2e}):\n{e2e_text}"
        assert LIVE_RAM_OK_NOTE in e2e_text, f"Missing live-RAM reassurance note in:\n{e2e_text}"
        assert "--clear-result" in captured_run_argv and e2e_prev_sha in captured_run_argv, f"Auto --clear-result missing: {captured_run_argv}"
        print("  [PASS] sibling-kit CT6 session detection, result_*.bin/readcheck_result.txt verification, auto --clear-result SHA, and live-RAM note")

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
    ap.add_argument("--clear-result", type=str, default=None, help="Optional 64-hex SHA-256 of a saved /tmp_wbshd/readcheck_result.txt to clear before pushing (auto-detected if omitted)")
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
        return push_over_usb(so_bytes, sha, args.firmware_shown, args.remove_library, clear_result=args.clear_result)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
