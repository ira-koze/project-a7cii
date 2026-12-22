"""Layer 1 Host Bridge: Drives WSL2 `qemu-aarch64-static` + `guest_smoke_runner_aarch64` + Menu Walker.

Automatically ensures:
  1. `wsl-tools/qemu-aarch64-static` is bootstrapped in WSL2 Ubuntu (via `bootstrap_wsl_qemu.py`).
  2. `wsl-tools/guest_smoke_runner_aarch64` is compiled up-to-date from `guest_smoke_runner.c` via `ziglang cc`.
  3. Deterministic Ver. 2.01 CP RAM stock snapshot is built/cached (via `cp_state_builder.py`).
  4. All requested APPLY steps, companion Level 36 CHECK steps, live AArch64 `pb_block` callbacks,
     `appFw.so` RX cave hooks, `appFw.so` menu-tree/RB-tree/icon walker, and reverse-order PUTBACK
     steps execute end-to-end inside WSL2 Ubuntu `unshare -Ur -m` + `qemu-aarch64-static`.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench_paths import BENCH_DIR, MOD_ROOT, SCRIPT_DIR  # noqa: E402  (A7CII_MOD_ROOT / A7CII_QEMU_BENCH)
WSL_TOOLS = BENCH_DIR / "wsl-tools"
CACHE_DIR = BENCH_DIR / ".cache"

import cp_state_builder  # noqa: E402


def win_to_wsl_path(p: Path) -> str:
    s = str(p.resolve()).replace("\\", "/")
    if len(s) >= 2 and s[1] == ":":
        drive = s[0].lower()
        return f"/mnt/{drive}{s[2:]}"
    return s


def ensure_guest_binaries(python_exe: Path | None = None) -> tuple[Path, Path]:
    py = python_exe or Path(sys.executable)
    qemu_bin = WSL_TOOLS / "qemu-aarch64-static"
    if not qemu_bin.is_file():
        wsl_script = win_to_wsl_path(SCRIPT_DIR / "bootstrap_wsl_qemu.py")
        WSL_TOOLS.mkdir(parents=True, exist_ok=True)
        r = subprocess.run(["wsl", "-d", "Ubuntu", "--", "python3", "-B", wsl_script, win_to_wsl_path(WSL_TOOLS)],
                           capture_output=True, text=True)
        if r.returncode != 0 or not qemu_bin.is_file():
            raise RuntimeError(f"Failed to bootstrap qemu-aarch64-static in WSL2:\n{r.stderr}\n{r.stdout}")

    src_c = SCRIPT_DIR / "guest_smoke_runner.c"
    runner_bin = WSL_TOOLS / "guest_smoke_runner_aarch64"
    WSL_TOOLS.mkdir(parents=True, exist_ok=True)
    if not runner_bin.is_file() or runner_bin.stat().st_mtime < src_c.stat().st_mtime:
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        cmd = [
            str(py), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-static", "-O2",
            "-Wall", "-Wextra", "-Werror",
            str(src_c), "-o", str(runner_bin),
        ]
        r = subprocess.run(cmd, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"Failed to compile guest_smoke_runner.c:\n{r.stderr}\n{r.stdout}")
    return qemu_bin, runner_bin


def run_layer1_smoke(
    apply_steps: list[dict],
    check36_steps: list[dict] | None = None,
    putback_steps: list[dict] | None = None,
    unpacked_201: Path | None = None,
    extra_header_dirs=(),
    test_reapply: bool = True,
    run_menu_walker: bool = True,
    wsl_distro: str = "Ubuntu",
) -> dict:
    t0 = time.monotonic()
    u201 = unpacked_201 or (MOD_ROOT / "unpacked_201")
    qemu_bin, runner_bin = ensure_guest_binaries()
    cp_ram_bin, cp_meta = cp_state_builder.build_cp_ram_image(u201, extra_header_dirs=extra_header_dirs)

    dev_dir = u201 / "firmware.tar_unpacked" / "0700_part_image" / "dev"
    lib_dir = dev_dir / "nflasha15_unpacked" / "lib"
    uxc_dir = dev_dir / "nflasha15_unpacked" / "share" / "app"
    avcam_bin = dev_dir / "nflasha3_unpacked" / "av-cam.bin"

    plan_steps = []
    for st in apply_steps:
        plan_steps.append({
            "kind": "APPLY",
            "level": int(st["level"]),
            "design": st["design"],
            "so_path": win_to_wsl_path(Path(st["so_path"])),
        })
    for st in (check36_steps or []):
        plan_steps.append({
            "kind": "CHECK36",
            "level": int(st["level"]),
            "design": st["design"],
            "so_path": win_to_wsl_path(Path(st["so_path"])),
        })
    for st in (putback_steps or []):
        plan_steps.append({
            "kind": "PUTBACK",
            "level": int(st["level"]),
            "design": st["design"],
            "so_path": win_to_wsl_path(Path(st["so_path"])),
        })

    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=CACHE_DIR, prefix="job_") as td:
        td_path = Path(td)
        job_file = td_path / "job.json"
        rep_file = td_path / "report.json"
        job_payload = {
            "qemu_bin": win_to_wsl_path(qemu_bin),
            "runner_bin": win_to_wsl_path(runner_bin),
            "cp_ram_bin": win_to_wsl_path(cp_ram_bin),
            "avcam_bin": win_to_wsl_path(avcam_bin),
            "appfw_so": win_to_wsl_path(lib_dir / "appFw.so"),
            "libobj_so": win_to_wsl_path(lib_dir / "libObj.so"),
            "libmpr_so": win_to_wsl_path(lib_dir / "libmpr.so"),
            "sencore_so": win_to_wsl_path(lib_dir / "libsencore.so"),
            "uxc_dir": win_to_wsl_path(uxc_dir),
            "unpacked_201": win_to_wsl_path(u201),
            "report_out": win_to_wsl_path(rep_file),
            "test_reapply": test_reapply,
            "run_menu_walker": run_menu_walker,
            "plan_steps": plan_steps,
        }
        job_file.write_text(json.dumps(job_payload, indent=2) + "\n", encoding="utf8")

        wsl_exec = win_to_wsl_path(SCRIPT_DIR / "wsl_guest_exec.py")
        wsl_job = win_to_wsl_path(job_file)
        proc = subprocess.run(
            ["wsl", "-d", wsl_distro, "--", "python3", "-B", wsl_exec, wsl_job],
            capture_output=True,
            text=True,
            encoding="utf8",
            errors="replace",
        )
        if not rep_file.is_file():
            raise RuntimeError(
                f"Layer 1 WSL2 execution failed without report (rc={proc.returncode}):\n"
                f"STDERR:\n{proc.stderr}\nSTDOUT:\n{proc.stdout}"
            )
        report = json.loads(rep_file.read_text(encoding="utf8"))
        report["cp_state"] = cp_meta
        report["host_wall_ms"] = round((time.monotonic() - t0) * 1000.0, 2)
        if proc.returncode != 0 and report.get("all_ok"):
            report["all_ok"] = False
        return report
