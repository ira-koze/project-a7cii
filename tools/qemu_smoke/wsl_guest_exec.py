#!/usr/bin/env python3
"""WSL2-side fast ext4 chroot stager & `unshare -Ur -m` launcher for `guest_smoke_runner_aarch64`.

Caches immutable firmware assets in `/tmp/a7c2_smoke_cache` inside WSL2 native ext4 so each smoke
run stages via instant `os.link()` hard-links (< 5 ms) + sparse 20 GiB `/dev/mem` (`os.pwrite`
`av-cam.bin` at `0x401000000`), runs `unshare -Ur -m` + `chroot` + `qemu-aarch64-static`, and
cleans up its ephemeral run directory unconditionally.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True

AVCAM_PHYS = 0x401000000
DEVMEM_SIZE = 0x500000000  # 20 GiB sparse


def sync_cached_file(src: Path, cache_dir: Path, dst_name: str, executable: bool = False) -> Path:
    st = src.stat()
    tag = f"{st.st_size}_{int(st.st_mtime_ns)}"
    dst = cache_dir / dst_name
    meta = cache_dir / f".{dst_name}.tag"
    if not dst.is_file() or not meta.is_file() or meta.read_text(encoding="utf8").strip() != tag:
        tmp = cache_dir / f".{dst_name}.tmp.{os.getpid()}"
        shutil.copyfile(src, tmp)
        os.chmod(tmp, 0o755 if executable else 0o644)
        tmp.replace(dst)
        meta.write_text(tag + "\n", encoding="utf8")
    return dst


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: wsl_guest_exec.py <job.json>", file=sys.stderr)
        return 2

    t0 = time.monotonic()
    job = json.loads(Path(sys.argv[1]).read_text(encoding="utf8"))
    cache_dir = Path("/tmp/a7c2_smoke_cache")
    cache_dir.mkdir(parents=True, exist_ok=True)

    c_qemu    = sync_cached_file(Path(job["qemu_bin"]), cache_dir, "qemu-aarch64-static", executable=True)
    c_runner  = sync_cached_file(Path(job["runner_bin"]), cache_dir, "guest_smoke_runner_aarch64", executable=True)
    c_cp_ram  = sync_cached_file(Path(job["cp_ram_bin"]), cache_dir, Path(job["cp_ram_bin"]).name)
    c_avcam   = sync_cached_file(Path(job["avcam_bin"]), cache_dir, "av-cam.bin")
    c_appfw   = sync_cached_file(Path(job["appfw_so"]), cache_dir, "appFw.so")
    c_libobj  = sync_cached_file(Path(job["libobj_so"]), cache_dir, "libObj.so")
    c_libmpr  = sync_cached_file(Path(job["libmpr_so"]), cache_dir, "libmpr.so")
    c_sencore = sync_cached_file(Path(job["sencore_so"]), cache_dir, "libsencore.so")

    run_dir = Path(tempfile.mkdtemp(prefix="a7c2_smoke_run_", dir="/tmp"))
    try:
        for sub in ("proc", "dev", "usr/lib", "tmp_wbshd", "sys/module/liro/parameters", "proc_ stub", "jit"):
            if " " not in sub:
                (run_dir / sub).mkdir(parents=True, exist_ok=True)

        os.link(c_qemu, run_dir / "qemu-aarch64-static")
        os.link(c_runner, run_dir / "guest_smoke_runner_aarch64")
        os.link(c_cp_ram, run_dir / "cp_ram.bin")
        os.link(c_appfw, run_dir / "usr/lib/appFw.so")
        os.link(c_libobj, run_dir / "usr/lib/libObj.so")
        os.link(c_libmpr, run_dir / "usr/lib/libmpr.so")
        os.link(c_sencore, run_dir / "usr/lib/libsencore.so")

        # Create 20 GiB sparse /dev/mem and populate av-cam.bin at 0x401000000
        devmem_path = run_dir / "dev/mem"
        fd = os.open(str(devmem_path), os.O_CREAT | os.O_TRUNC | os.O_RDWR, 0o666)
        try:
            os.ftruncate(fd, DEVMEM_SIZE)
            av_bytes = c_avcam.read_bytes()
            off = 0
            while off < len(av_bytes):
                w = os.pwrite(fd, av_bytes[off : off + 1048576], AVCAM_PHYS + off)
                if w <= 0:
                    raise RuntimeError("os.pwrite(/dev/mem) returned <= 0")
                off += w
        finally:
            os.close(fd)

        # Stage all step .so files and generate /smoke_plan.txt
        plan_lines = [f"REAPPLY {1 if job.get('test_reapply', True) else 0}"]
        run_walker = bool(job.get("run_menu_walker", True))
        if run_walker or job.get("dump_appfw_out"):
            plan_lines.append("DUMP_APPFW /appfw_post.bin")

        for idx, st in enumerate(job["plan_steps"]):
            so_src = Path(st["so_path"])
            guest_rel = f"jit/{idx:03d}_{so_src.name}"
            shutil.copyfile(so_src, run_dir / guest_rel)
            plan_lines.append(f"{st['kind']} {st['level']} {st['design']} /{guest_rel}")

        (run_dir / "smoke_plan.txt").write_text("\n".join(plan_lines) + "\n", encoding="utf8")

        # Run inside unprivileged user + mount namespace with real kernel /proc bind-mounted!
        shell_cmd = (
            f'mount --rbind /proc "{run_dir}/proc" && '
            f'exec chroot "{run_dir}" /qemu-aarch64-static /guest_smoke_runner_aarch64 /smoke_plan.txt /smoke_report.json'
        )
        t_exec0 = time.monotonic()
        proc = subprocess.run(
            ["unshare", "-Ur", "-m", "bash", "-c", shell_cmd],
            capture_output=True,
            text=True,
            encoding="utf8",
            errors="replace",
        )
        exec_ms = (time.monotonic() - t_exec0) * 1000.0

        rep_file = run_dir / "smoke_report.json"
        if not rep_file.is_file():
            sys.stderr.write(f"Guest produced no smoke_report.json (rc={proc.returncode}):\n{proc.stderr}\n{proc.stdout}\n")
            return proc.returncode or 1

        raw_rep = rep_file.read_text(encoding="utf8", errors="replace")
        try:
            report = json.loads(raw_rep)
        except json.JSONDecodeError as exc:
            sys.stderr.write(
                f"Malformed smoke_report.json (rc={proc.returncode}, err={exc}):\n"
                f"GUEST STDERR:\n{proc.stderr}\nPARTIAL JSON:\n{raw_rep[-2000:]}\n"
            )
            return proc.returncode or 1
        report["wsl_exec_ms"] = round(exec_ms, 2)
        report["guest_returncode"] = proc.returncode
        if proc.stderr.strip():
            report["guest_stderr"] = proc.stderr.strip()

        if run_walker and (run_dir / "appfw_post.bin").is_file():
            t_w0 = time.monotonic()
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import appfw_menu_walker

            uxc_cache = cache_dir / "uxc"
            uxc_cache.mkdir(parents=True, exist_ok=True)
            uxc_src_dir = Path(job["uxc_dir"])
            for ufn in ("image_00_32_IPSX.uxc", "image_01_32_IPSX.uxc", "image_02_32_IPSX.uxc"):
                if (uxc_src_dir / ufn).is_file():
                    sync_cached_file(uxc_src_dir / ufn, uxc_cache, ufn)

            appfw_base_va = int(report.get("appfw_base", "0x7f424e9000"), 16)
            walker_res = appfw_menu_walker.audit_post_apply_appfw(
                patched_dump_path=run_dir / "appfw_post.bin",
                trees_dump_path=run_dir / "appfw_post.bin.trees.bin",
                unpacked_201=Path(job["unpacked_201"]),
                stock_appfw_path=c_appfw,
                uxc_dir=uxc_cache,
                appfw_base=appfw_base_va,
                pb_callbacks=report.get("pb_callbacks", []),
            )
            walker_res["walker_ms"] = round((time.monotonic() - t_w0) * 1000.0, 2)
            report["menu_walker"] = walker_res
            if not walker_res.get("ok"):
                report["all_ok"] = False

        if job.get("dump_appfw_out") and (run_dir / "appfw_post.bin").is_file():
            dst_dump = Path(job["dump_appfw_out"])
            shutil.copyfile(run_dir / "appfw_post.bin", dst_dump)
            if (run_dir / "appfw_post.bin.trees.bin").is_file():
                shutil.copyfile(run_dir / "appfw_post.bin.trees.bin", Path(str(dst_dump) + ".trees.bin"))

        report["wsl_total_ms"] = round((time.monotonic() - t0) * 1000.0, 2)
        Path(job["report_out"]).write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
        return 0 if (proc.returncode == 0 and report.get("all_ok")) else 1
    finally:
        shutil.rmtree(run_dir, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
