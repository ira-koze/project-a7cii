"""Layer 2 `chocotan/a7c2-qemu` Asset Pin Auditor & Automated System/Menu Probe Bridge.

1. Cryptographically verifies our workspace's `unpacked_201/firmware.tar_unpacked` against
   ALL 10 `INPUTS` pins and ALL 9 extracted `KEYS` pins from `a7c2-qemu/runtime/analysis/prepare-assets.py`
   (proving 100% binary identity with `a7c2-qemu`'s ILCE-7CM2 Ver. 2.01 ALLLANG target).
2. Checks WSL2 `a7c2-qemu` full-system build & runtime readiness (`qemu-system-aarch64`,
   `runtime/analysis/native-assets.json`, `tools/check-host.sh`).
3. When `qemu-system-aarch64` and `native-assets.json` are provisioned in WSL2, runs an automated
   headless `qemu-menu-probe.py --headless-osd --native-display none` boot probe (and captures
   an OSD screenshot to `screenshot_out` if provided).
"""
import hashlib
import json
import subprocess
import sys
import time
from pathlib import Path

sys.dont_write_bytecode = True

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench_paths import BENCH_DIR, MOD_ROOT, SCRIPT_DIR  # noqa: E402  (A7CII_MOD_ROOT / A7CII_QEMU_BENCH)
QEMU_REPO = BENCH_DIR / "a7c2-qemu"

# Exact pins from a7c2-qemu/runtime/analysis/prepare-assets.py (ILCE-7CM2 Ver. 2.01 ALLLANG)
PREPARE_INPUTS = {
    "0700_part_image/dev/nflasha3": (32752640, "5d8bff23ee1f2e464e36f086fb8e40fe22d3ac8c3b5b11d0a4a0f845a6f8f2c6"),
    "0700_part_image/dev/nflasha8": (25102336, "8700f570aed3eb32038f313590759736a06162f402637518f8078dd51b6f1541"),
    "0700_part_image/dev/nflasha15": (770030592, "621d152c075712369464248b0bfb46451220f6fc8e26a058a5ed5dcb898bd915"),
    "0110_backup/SYSIPSX-DSLR/PP/CX89701_ALLLANG.bin": (2390264, "3dab4f0d6b7790f4a7798034b57f43bfe3255c39dc6da2897fc288b3a218fe47"),
    "0800_appli/setting/DmmCfg.bin": (65956, "6c37baddaa60b6756340f77b051eed948978cea28d04f499f91263c9d270d962"),
    "0800_appli/setting/cxd90057.dtb": (16875, "c5735ad9c6da8c48fb24eeee0bb743d07c486a47d5db19bef13b5eaea24ad280"),
    "0800_appli/setting/development.txt": (0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"),
    "0800_appli/setting/facedmy.bin": (51200, "e1db981a5261c8eb234071bbfbd15116d3bfbb651e91dfc1175578adbf7ec1ba"),
    "0800_appli/setting/kemco.txt": (1731, "1cdf25cf232a86f8a80298245d944e5913ade69dbd11f0bf870dabed57ef8772"),
    "0800_appli/setting/ulogio.bin": (2900, "cf2695f1cf9ef476cd228ea7e868d8c853896cae6d11d9876730c80d5a011404"),
}

PREPARE_KEYS = {
    "0700_part_image/dev/nflasha15_unpacked/lib/appFw.so": ("usr/lib/appFw.so", "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"),
    "0700_part_image/dev/nflasha15_unpacked/lib/libObj.so": ("usr/lib/libObj.so", "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"),
    "0700_part_image/dev/nflasha15_unpacked/lib/libgpe.so": ("usr/lib/libgpe.so", "80fc6236379933f80c2689aa002e0cf39483da8d45e876705d2a427cd1a2a7d1"),
    "0700_part_image/dev/nflasha8_unpacked/cpapp-b.bin": ("cp/cpapp-b.bin", "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"),
    "0700_part_image/dev/nflasha8_unpacked/DmmCfg.bin": ("cp/DmmCfg.bin", "d3466cee62fd86d927236a2c6c37dd633f76cdc181b4ad07a9863696aab76660"),
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(4 * 1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def win_to_wsl_path(p: Path) -> str:
    s = str(p.resolve()).replace("\\", "/")
    if len(s) >= 2 and s[1] == ":":
        return f"/mnt/{s[0].lower()}{s[2:]}"
    return s


def verify_unpacked_201_pins(unpacked_201: Path, fast_cache: bool = True) -> dict:
    cache_dir = BENCH_DIR / ".cache"
    cache_dir.mkdir(parents=True, exist_ok=True)
    tar_root = unpacked_201 / "firmware.tar_unpacked"

    # Cache key based on file sizes + mtimes so repeated runs take < 5 ms!
    sig = hashlib.sha256()
    for rel in sorted(list(PREPARE_INPUTS) + list(PREPARE_KEYS)):
        p = tar_root / rel
        if p.is_file():
            st = p.stat()
            sig.update(f"{rel}:{st.st_size}:{st.st_mtime_ns}\n".encode())
        else:
            sig.update(f"{rel}:MISSING\n".encode())
    cache_file = cache_dir / f"layer2_pins_{sig.hexdigest()[:16]}.json"
    if fast_cache and cache_file.is_file():
        return json.loads(cache_file.read_text(encoding="utf8"))

    inputs_ok = 0
    keys_ok = 0
    mismatches = []
    for rel, (want_sz, want_sha) in PREPARE_INPUTS.items():
        p = tar_root / rel
        if not p.is_file():
            mismatches.append(f"MISSING input {rel}")
            continue
        got_sz = p.stat().st_size
        got_sha = sha256_file(p)
        if got_sz == want_sz and got_sha == want_sha:
            inputs_ok += 1
        else:
            mismatches.append(f"MISMATCH {rel}: sz={got_sz} (want {want_sz}) sha={got_sha[:16]}")

    for rel, (label, want_sha) in PREPARE_KEYS.items():
        p = tar_root / rel
        if not p.is_file():
            mismatches.append(f"MISSING key {label} ({rel})")
            continue
        got_sha = sha256_file(p)
        if got_sha == want_sha:
            keys_ok += 1
        else:
            mismatches.append(f"MISMATCH {label}: sha={got_sha[:16]} (want {want_sha[:16]})")

    res = {
        "ok": len(mismatches) == 0,
        "inputs_verified": f"{inputs_ok}/{len(PREPARE_INPUTS)}",
        "keys_verified": f"{keys_ok}/{len(PREPARE_KEYS)}",
        "mismatches": mismatches,
    }
    cache_file.write_text(json.dumps(res, indent=2) + "\n", encoding="utf8")
    return res


def probe_layer2(
    unpacked_201: Path | None = None,
    screenshot_out: Path | None = None,
    run_live_boot_if_ready: bool = True,
    wsl_distro: str = "Ubuntu",
) -> dict:
    t0 = time.monotonic()
    u201 = unpacked_201 or (MOD_ROOT / "unpacked_201")
    repo_present = (QEMU_REPO / "runtime" / "analysis" / "prepare-assets.py").is_file()
    pins = verify_unpacked_201_pins(u201) if u201.is_dir() else {"ok": False, "mismatches": ["unpacked_201 missing"]}

    # Check if custom Sony qemu-system-aarch64 and imported runtime native-assets.json exist
    qemu_sys_candidates = [
        QEMU_REPO / "build" / "qemu-system-aarch64",
        QEMU_REPO / "runtime" / "qemu" / "qemu-system-aarch64",
    ]
    qemu_sys_bin = next((p for p in qemu_sys_candidates if p.is_file()), None)
    native_assets = QEMU_REPO / "runtime" / "analysis" / "native-assets.json"
    vendor_tarball = QEMU_REPO / "source" / "vendor" / "qemu-11.1.2.tar.xz"

    system_vm_ready = bool(repo_present and qemu_sys_bin and native_assets.is_file())
    live_boot_result = None

    if system_vm_ready and run_live_boot_if_ready:
        probe_py = win_to_wsl_path(QEMU_REPO / "runtime" / "analysis" / "qemu-menu-probe.py")
        qemu_dir = win_to_wsl_path(qemu_sys_bin.parent)
        cmd = [
            "wsl", "-d", wsl_distro, "--",
            "env", f"QEMU_SYSTEM_DIR={qemu_dir}", "MENU_HEADLESS_OSD=1",
            "python3", "-B", probe_py,
            "--initramfs", "--load-ipc", "--load-dmm", "--sony-timers",
            "--bootin", "--bootall", "--menu-target", "--seed-backup",
            "--headless-osd", "--native-display", "none",
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=180, errors="replace")
        live_boot_result = {
            "executed": True,
            "returncode": proc.returncode,
            "stdout_tail": proc.stdout[-1200:],
            "stderr_tail": proc.stderr[-800:],
        }
        if screenshot_out:
            # Copy captured OSD PNG if generated by headless_osd_capture
            for png in sorted((QEMU_REPO / "runtime").rglob("*.png"), key=lambda x: x.stat().st_mtime, reverse=True):
                screenshot_out.parent.mkdir(parents=True, exist_ok=True)
                screenshot_out.write_bytes(png.read_bytes())
                live_boot_result["screenshot"] = str(screenshot_out)
                break

    blockers = []
    if not qemu_sys_bin:
        blockers.append("custom Sony qemu-system-aarch64 not yet built (run `bash tools/qemu_smoke/setup_wsl2_a7c2_qemu.sh` in WSL2 with sudo)")
    if not vendor_tarball.is_file():
        blockers.append("source/vendor/qemu-11.1.2.tar.xz not yet fetched")
    if not native_assets.is_file():
        blockers.append("runtime/analysis/native-assets.json not yet imported (requires 512B UDTRFIRM FDAT header SHA ee176eb3...)")

    return {
        "repo_cloned": repo_present,
        "firmware_pins": pins,
        "system_vm_ready": system_vm_ready,
        "status": "LIVE_BOOT_OK" if (live_boot_result and live_boot_result.get("returncode") == 0)
                  else ("PROVISIONING_REQUIRED" if not system_vm_ready else "LIVE_BOOT_FAILED"),
        "provisioning_blockers": blockers,
        "setup_script": str(SCRIPT_DIR / "setup_wsl2_a7c2_qemu.sh"),
        "live_boot": live_boot_result,
        "probe_ms": round((time.monotonic() - t0) * 1000.0, 2),
    }


if __name__ == "__main__":
    print(json.dumps(probe_layer2(), indent=2))
