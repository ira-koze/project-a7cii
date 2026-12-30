#!/usr/bin/env python3
"""
SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
SPDX-License-Identifier: GPL-3.0-only

pilot_ap_flasher.py — Aerospace Zero-Brick AP-Only Flash & Rollback Engine
Target: Sony ILCE-7CM2 (a7C II), Official Firmware Ver. 2.01 ONLY.

STRICTLY AP-ONLY:
  - 0 CP NAND writes (cpapp-b.bin / nflasha8 completely excluded)
  - 0 kernel writes (nflasha3 / vmlinux untouched)
  - 0 bootloader writes (NOR / boot partitions untouched)

Modes:
  --preflight-only : 100% READ-ONLY (0 bytes written to camera NAND!).
                     Passes --writer <pilot_ap_flash_a7c2.so> and --strategy,
                     verifies exact model/fw (ILCE-7CM2 Ver. 2.01), runs a
                     100-read USB MSC link stability probe (0 retries), checks
                     battery >= 60% (fail-closed), checks nflasha15 (/usr) free
                     space (>= 120 MiB required for atomic-swap, >= 2 MiB for
                     stock 58.50 MiB Ver. 2.01 2stage-barrier), verifies
                     appFw.so size + SHA-256 + 4 stock windows + WBI2 magic,
                     AND saves + SHA-256-verifies full host-PC backups of stock
                     appFw.so (`appFw.stock.so`), 512 B WBI2 header
                     (`pilot_wbi_hdr.stock.bak`), and `backup_manifest.json`
                     BEFORE unlocking any write.
  --install        : Requires a verified host backup manifest + passing
                     preflight + explicit --yes. Passes --writer and --strategy
                     to perform atomic write-verify-swap (`atomic-swap`) or
                     non-truncating 2-stage fsync barrier (`2stage-barrier`).
  --rollback       : 1-click verified stock rollback from host-PC backup
                     (requires --yes): restores verified stock appFw.so,
                     purges /usr/lib/pilot.so + on-camera WBI backup, restores
                     the 512 B stock WBI2 header on /dev/nflasha5, and confirms
                     bit-exact stock SHA-256 (2ea02f7e...).
"""
from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "patch"))
import prepare_ap  # noqa: E402, F401

EXPECTED_MODEL = "ILCE-7CM2"
EXPECTED_FIRMWARE = "2.01"
STOCK_APPFW_SIZE = 99_960_744
STOCK_APPFW_SHA256 = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
PATCHED_APPFW_SHA256 = "2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b"
MIN_BATTERY_PCT = 60
MIN_ATOMIC_FREE_BYTES = 120 * 1024 * 1024  # 120 MiB guarantees ENOSPC impossible for 95.33 MiB copy
MIN_2STAGE_FREE_BYTES = 2 * 1024 * 1024    # 2 MiB headroom for 64 KiB pilot.so + 512 B WBI backup
USB_PROBE_READS = 100
WBI2_MAGIC = b"WBI2"
WBI_VALID_SIZES = (512, 4096, 65536)
MAX_STAGE_DSO_BYTES = 65_520
PILOT_USB_TIMEOUT_MS = 90_000
PILOT_CLI_SUBPROCESS_TIMEOUT_S = 240


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def fsync_file_path(path: Path) -> None:
    with path.open("rb+") as f:
        f.flush()
        os.fsync(f.fileno())


def _import_camera_identity_gate():
    """Import mandatory tools/camera_identity_gate.py (5-partition SHA-256 + USB PID gate)."""
    cands: list[Path] = [ROOT.parent / "tools"]
    env_repo = os.environ.get("PROJECT_A7CII_REPO", "").strip()
    if env_repo:
        cands.insert(0, Path(env_repo).expanduser() / "tools")
    cands.append(ROOT.parent / "sony-a7cii-feature-research" / "tools")
    for d in cands:
        if (d / "camera_identity_gate.py").is_file():
            if str(d) not in sys.path:
                sys.path.insert(0, str(d))
            import camera_identity_gate as cig  # type: ignore
            return cig
    raise RuntimeError(
        "IDENTITY REFUSED: camera_identity_gate.py unavailable; cannot verify ILCE-7CM2 Ver. 2.01 5-partition SHA-256 & USB PID."
    )


def _find_ct6_dir() -> Path:
    """Locate upstream CT6_memory_read_check directory for read-only 5-partition GET_FILE2 gate."""
    cands: list[Path] = []
    for env_key in ("A7CII_UPSTREAM_DIR",):
        val = os.environ.get(env_key, "").strip()
        if val:
            cands.append(Path(val).expanduser() / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check")
    env_mod = os.environ.get("A7CII_MOD_ROOT", "").strip()
    bases: list[Path] = []
    if env_mod:
        bases.append(Path(env_mod).expanduser())
    bases.extend([ROOT.parent, ROOT.parent.parent])
    for base in bases:
        for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1"):
            cands.append(base / name / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check")
    for cand in cands:
        if (cand / "ct6_level1_run.py").is_file() and (cand / "c2_level_run.py").is_file():
            return cand.resolve()
    raise RuntimeError(
        "IDENTITY REFUSED: upstream CT6 transport (a7cii-open-gate-test) unavailable; "
        "cannot run mandatory 5-partition SHA-256 + USB PID identity gate before NAND access."
    )


def _resolve_safe_backup_child(backup_dir: Path, raw_name: object, label: str) -> Path:
    """Enforce basename-only, non-symlink, and strict containment inside backup_dir."""
    if not isinstance(raw_name, str) or not raw_name or raw_name in (".", ".."):
        raise RuntimeError(f"Unsafe {label} filename in backup_manifest.json: {raw_name!r}")
    if "/" in raw_name or "\\" in raw_name or "\x00" in raw_name or Path(raw_name).name != raw_name:
        raise RuntimeError(f"Unsafe {label} filename (must be basename only): {raw_name!r}")
    if backup_dir.is_symlink():
        raise RuntimeError(f"Refusing symlinked backup directory: {backup_dir}")
    base_resolved = backup_dir.resolve()
    candidate = backup_dir / raw_name
    if candidate.is_symlink():
        raise RuntimeError(f"Refusing symlinked {label} file: {raw_name!r}")
    resolved = candidate.resolve()
    if not resolved.is_relative_to(base_resolved):
        raise RuntimeError(f"{label} path escapes backup_dir: {raw_name!r}")
    return resolved


def validate_aarch64_elf64_file(path: Path, label: str, max_bytes: int = MAX_STAGE_DSO_BYTES) -> bytes:
    if not path.is_file():
        raise RuntimeError(f"{label} not found: {path}")
    raw = path.read_bytes()
    if len(raw) < 64 or len(raw) > max_bytes:
        raise RuntimeError(f"Invalid {label} size ({len(raw)} B; expected 64..{max_bytes} B): {path}")
    if raw[:6] != b"\x7fELF\x02\x01":
        raise RuntimeError(f"Invalid {label} ELF64-LE header: {path}")
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    if e_type != 3 or e_machine != 183:
        raise RuntimeError(f"Invalid {label} ELF type/machine ({e_type}/{e_machine}; expected ET_DYN/AArch64): {path}")
    return raw


def load_and_audit_ap_map(map_path: Path) -> dict:
    cfg = json.loads(map_path.read_text(encoding="utf-8"))
    if "cp" in cfg:
        raise ValueError("POLICY VIOLATION: patch map contains forbidden 'cp' section")
    if cfg.get("cp_patching_allowed") is not False:
        raise ValueError("POLICY VIOLATION: patch map must set cp_patching_allowed=false")
    if cfg.get("schema") != "pilot.patch-map.v1":
        raise ValueError("Unsupported patch map schema")
    if cfg.get("runtime", {}).get("model_id") != "a7c2":
        raise ValueError("Patch map runtime.model_id must be 'a7c2'")
    return cfg


def parse_cli_payload(stdout: str, subcmd: str) -> dict:
    text = stdout.strip()
    if not text:
        raise RuntimeError(f"pilot-cli `flash {subcmd}` returned empty output (fail-closed)")
    try:
        obj = json.loads(text)
        if isinstance(obj, dict):
            if obj.get("ok") is False or obj.get("result") == "FAIL":
                raise RuntimeError(f"pilot-cli `flash {subcmd}` reported failure: {obj.get('error') or obj.get('reason') or obj}")
            return obj
    except json.JSONDecodeError:
        pass

    # Fallback: parse structured KEY=VALUE output (e.g. pilot_ap_flash.c format)
    kv: dict[str, object] = {}
    for line in text.splitlines():
        line = line.strip()
        if "=" not in line:
            continue
        k, v = line.split("=", 1)
        k = k.strip()
        v = v.strip()
        if v.lower() == "true":
            kv[k] = True
        elif v.lower() == "false":
            kv[k] = False
        elif v.startswith(("0x", "0X")):
            try:
                kv[k] = int(v, 16)
            except ValueError:
                kv[k] = v
        else:
            try:
                kv[k] = int(v, 10)
            except ValueError:
                kv[k] = v
    if not kv or kv.get("RESULT") == "FAIL":
        raise RuntimeError(f"pilot-cli `flash {subcmd}` failed or returned unparseable output: {text[:240]!r}")
    return kv


class CameraTransport:
    """Abstract camera transport (MockCameraTransport for offline tests; PilotCliTransport for USB)."""

    nand_writes: int = 0

    def verify_identity_gate(self) -> dict:
        """Enforce camera_identity_gate.py 5-partition SHA-256 + USB 054C:0E8A/0336 PID gate (0 writes)."""
        raise NotImplementedError

    def verify_rollback_appfw_sha256(self, expected_size: int, allowed_shas: set[str]) -> dict:
        """Verify on-camera appFw.so size & SHA-256 during --rollback preflight (0 writes)."""
        raise NotImplementedError

    def query_identity(self) -> dict:
        raise NotImplementedError

    def usb_stability_probe_read(self, index: int) -> tuple[bytes, int]:
        """Return (probe_bytes, retries_used) for read #index of 100."""
        raise NotImplementedError

    def run_usb_stability_probe(self, count: int = USB_PROBE_READS) -> dict:
        baseline: bytes | None = None
        for i in range(count):
            data, retries = self.usb_stability_probe_read(i)
            if retries != 0:
                raise RuntimeError(
                    f"USB MSC link stability probe FAILED at read {i + 1}/{count}: "
                    f"retries={retries} (0 retries required — replace USB-C cable/port!)"
                )
            if not data:
                raise RuntimeError(f"USB MSC link stability probe FAILED at read {i + 1}/{count}: empty read")
            if baseline is None:
                baseline = data
            elif data != baseline:
                raise RuntimeError(
                    f"USB MSC link stability probe FAILED at read {i + 1}/{count}: inconsistent data!"
                )
        return {"reads": count, "retries": 0, "status": "PASS"}

    def read_battery_pct(self) -> int:
        raise NotImplementedError

    def read_usr_free_bytes(self) -> int:
        raise NotImplementedError

    def read_appfw_bytes(self) -> bytes:
        raise NotImplementedError

    def read_wbi_header(self) -> bytes:
        raise NotImplementedError

    def verify_on_device_stock_snapshot(
        self, expected_size: int, expected_stock_sha: str, cfg: dict
    ) -> dict | None:
        """Optional fast on-device cryptographic verification for save_backup=False re-preflight."""
        return None

    def execute_atomic_install(
        self,
        pilot_bytes: bytes,
        patched_appfw: bytes,
        expected_pilot_sha: str,
        expected_appfw_sha: str,
        strategy: str,
    ) -> dict:
        raise NotImplementedError

    def execute_atomic_rollback(
        self,
        stock_appfw: bytes,
        stock_wbi: bytes,
        expected_stock_sha: str,
        strategy: str,
    ) -> dict:
        raise NotImplementedError


class MockCameraTransport(CameraTransport):
    """Deterministic offline camera transport backed by a local fixture directory.
    NEVER touches USB or real camera hardware. Tracks exact NAND write counts so
    tests mathematically prove 0 bytes written during --preflight-only or any abort!"""

    def __init__(
        self,
        camera_dir: Path,
        *,
        sim_usb_retry_at: int = -1,
        sim_corrupt_readback: bool = False,
        sim_mid_write_power_loss: bool = False,
        allow_synthetic_fixture: bool = False,
    ) -> None:
        self.camera_dir = camera_dir
        self.meta_path = camera_dir / "camera_meta.json"
        self.appfw_path = camera_dir / "appFw.so"
        self.pilot_path = camera_dir / "pilot.so"
        self.wbi_path = camera_dir / "nflasha5"
        self.sim_usb_retry_at = sim_usb_retry_at
        self.sim_corrupt_readback = sim_corrupt_readback
        self.sim_mid_write_power_loss = sim_mid_write_power_loss
        self.allow_synthetic_fixture = allow_synthetic_fixture
        self.nand_writes = 0

    def _meta(self) -> dict:
        return json.loads(self.meta_path.read_text(encoding="utf-8"))

    def verify_identity_gate(self) -> dict:
        cig = _import_camera_identity_gate()
        m = self._meta()
        has_usb_meta = ("usb_vid" in m) or ("usb_pid" in m)
        if has_usb_meta or not self.allow_synthetic_fixture:
            vid = m.get("usb_vid")
            pid = m.get("usb_pid")
            mode = str(m.get("usb_mode", "service")).lower()
            if mode == "msc":
                cig.verify_msc_device_id(vid, pid, stop_exc=RuntimeError)
            else:
                cig.verify_service_device_id(vid, pid, stop_exc=RuntimeError)
        else:
            cig.verify_service_device_id(cig.EXPECTED_SERVICE_VID, cig.EXPECTED_SERVICE_PIDS[0], stop_exc=RuntimeError)

        id_dir = self.camera_dir / "identity"
        if id_dir.is_dir() or not self.allow_synthetic_fixture:
            wire_to_name = {p.wire_path: p.name for p in cig.IDENTITY_PROBES}
            def _read_mock(_cam, wire_path: bytes) -> tuple[bool, bytes]:
                nm = wire_to_name.get(wire_path)
                if not nm:
                    return False, b""
                fp = id_dir / nm
                if fp.is_symlink() or not fp.is_file():
                    return False, b""
                return True, fp.read_bytes()
            return cig.verify_camera_identity(None, self, _read_mock, RuntimeError, tag="pilot_ap_mock")
        return {
            "verified": True,
            "tag": "pilot_ap_mock_synthetic",
            "model": m.get("model"),
            "firmware": m.get("firmware"),
        }

    def verify_rollback_appfw_sha256(self, expected_size: int, allowed_shas: set[str]) -> dict:
        raw = self.read_appfw_bytes()
        if len(raw) != expected_size:
            raise RuntimeError(
                f"Rollback preflight FAILED: on-camera appFw.so size {len(raw):,} B != expected {expected_size:,} B (0 NAND bytes written)"
            )
        got_sha = sha256_bytes(raw).lower()
        if got_sha not in allowed_shas:
            raise RuntimeError(
                f"Rollback preflight FAILED: on-camera appFw.so SHA-256 {got_sha} is neither expected stock nor expected patched Ver. 2.01 (0 NAND bytes written)"
            )
        return {"appfw_size_bytes": len(raw), "appfw_sha256": got_sha, "verified": True}

    def query_identity(self) -> dict:
        m = self._meta()
        return {"model": m["model"], "firmware": m["firmware"]}

    def usb_stability_probe_read(self, index: int) -> tuple[bytes, int]:
        if self.sim_usb_retry_at == index:
            return b"", 1
        with self.appfw_path.open("rb") as f:
            hdr = f.read(64)
        return hdr, 0

    def read_battery_pct(self) -> int:
        m = self._meta()
        if "battery_pct" not in m or m["battery_pct"] is None:
            raise RuntimeError("Battery telemetry missing from camera (fail-closed; 0 NAND bytes written)")
        return int(m["battery_pct"])

    def read_usr_free_bytes(self) -> int:
        return int(self._meta()["usr_free_bytes"])

    def read_appfw_bytes(self) -> bytes:
        return self.appfw_path.read_bytes()

    def read_wbi_header(self) -> bytes:
        return self.wbi_path.read_bytes()

    def execute_atomic_install(
        self,
        pilot_bytes: bytes,
        patched_appfw: bytes,
        expected_pilot_sha: str,
        expected_appfw_sha: str,
        strategy: str,
    ) -> dict:
        # Stage .new files without ever touching original appFw.so or pilot.so!
        pilot_new = self.camera_dir / "pilot.so.new"
        appfw_new = self.camera_dir / "appFw.so.pilot.new"
        wbi_bak = self.camera_dir / "pilot_wbi_hdr.bak"

        # 1. Back up WBI2 header before any swap
        wbi_cur = self.wbi_path.read_bytes()
        if wbi_cur[:4] == WBI2_MAGIC and not wbi_bak.exists():
            wbi_bak.write_bytes(wbi_cur)
            fsync_file_path(wbi_bak)

        # 2. Stage pilot.so.new + fsync + SHA-256 readback
        pilot_new.write_bytes(pilot_bytes)
        fsync_file_path(pilot_new)
        if sha256_file(pilot_new) != expected_pilot_sha:
            pilot_new.unlink(missing_ok=True)
            raise RuntimeError("Staged pilot.so.new SHA-256 verification failed")

        # 3. Stage appFw.so.pilot.new (simulate mid-write power loss if requested)
        if self.sim_mid_write_power_loss:
            appfw_new.write_bytes(patched_appfw[: max(1, len(patched_appfw) // 2)])
            appfw_new.unlink(missing_ok=True)
            pilot_new.unlink(missing_ok=True)
            raise RuntimeError("Simulated mid-write power loss during appFw.so.pilot.new staging")

        appfw_new.write_bytes(patched_appfw)
        fsync_file_path(appfw_new)
        rb_bytes = bytearray(appfw_new.read_bytes())
        if self.sim_corrupt_readback:
            rb_bytes[-1] ^= 0x01
        if sha256_bytes(bytes(rb_bytes)) != expected_appfw_sha:
            appfw_new.unlink(missing_ok=True)
            pilot_new.unlink(missing_ok=True)
            raise RuntimeError("Corrupt readback SHA-256 on appFw.so.pilot.new; atomic rename blocked")

        # 4. Atomic rename both + count NAND commit
        os.replace(pilot_new, self.pilot_path)
        os.replace(appfw_new, self.appfw_path)
        self.nand_writes += 2

        # 5. Final NAND SHA-256 verify BEFORE zeroing WBI2
        final_appfw_sha = sha256_file(self.appfw_path)
        final_pilot_sha = sha256_file(self.pilot_path)
        if final_appfw_sha != expected_appfw_sha or final_pilot_sha != expected_pilot_sha:
            raise RuntimeError("Final NAND SHA-256 verification failed; WBI2 untouched")

        # 6. Zero WBI2 header on nflasha5
        self.wbi_path.write_bytes(b"\x00" * len(wbi_cur))
        fsync_file_path(self.wbi_path)
        self.nand_writes += 1

        return {
            "strategy": strategy,
            "final_appfw_sha256": final_appfw_sha,
            "final_pilot_sha256": final_pilot_sha,
            "wbi_cleared": True,
            "cp_nand_writes": 0,
            "kernel_writes": 0,
            "bootloader_writes": 0,
        }

    def execute_atomic_rollback(
        self,
        stock_appfw: bytes,
        stock_wbi: bytes,
        expected_stock_sha: str,
        strategy: str,
    ) -> dict:
        appfw_new = self.camera_dir / "appFw.so.pilot.new"
        appfw_new.write_bytes(stock_appfw)
        fsync_file_path(appfw_new)
        if sha256_file(appfw_new) != expected_stock_sha:
            appfw_new.unlink(missing_ok=True)
            raise RuntimeError("Staged rollback appFw.so.pilot.new SHA-256 mismatch")

        os.replace(appfw_new, self.appfw_path)
        self.nand_writes += 1
        final_sha = sha256_file(self.appfw_path)
        if final_sha != expected_stock_sha:
            raise RuntimeError("Final rollback appFw.so SHA-256 verification failed")

        # Purge pilot.so while WBI2 is clear, then restore stock WBI2 header
        self.pilot_path.unlink(missing_ok=True)
        (self.camera_dir / "pilot_wbi_hdr.bak").unlink(missing_ok=True)
        self.wbi_path.write_bytes(stock_wbi)
        fsync_file_path(self.wbi_path)
        self.nand_writes += 1

        return {
            "strategy": strategy,
            "restored_appfw_sha256": final_sha,
            "wbi_restored_magic": self.wbi_path.read_bytes()[:4].decode("ascii", errors="replace"),
            "pilot_purged": not self.pilot_path.exists(),
            "cp_nand_writes": 0,
            "rollback_steps": ["restore", "purge", "restore-wbi"],
        }


class PilotCliTransport(CameraTransport):
    """Real-hardware USB transport backed by --pilot-cli.
    Enforces the EXACT SAME aerospace preflight, 100-read 0-retry USB stability
    probe, fail-closed >= 60% battery gate, --writer <pilot_ap_flash_a7c2.so>,
    --strategy forwarding, verified host backup pull, and complete 3-step
    rollback (restore -> purge -> restore-wbi) as MockCameraTransport."""

    def __init__(
        self,
        *,
        pilot_cli: Path,
        map_path: Path,
        writer_path: Path,
        pilot_dso_path: Path,
        backup_dir: Path,
        strategy: str,
        transport_root: Path | None = None,
    ) -> None:
        if not pilot_cli.is_file():
            raise RuntimeError(f"--pilot-cli not found: {pilot_cli}")
        validate_aarch64_elf64_file(writer_path, "aerospace writer DSO (--writer)")
        self.pilot_cli = pilot_cli
        self.map_path = map_path
        self.writer_path = writer_path
        self.pilot_dso_path = pilot_dso_path
        self.backup_dir = backup_dir
        self.strategy = strategy
        if transport_root is not None:
            self.transport_root: Path | None = transport_root
        else:
            cand = pilot_cli.resolve().parent.parent / "patch"
            self.transport_root = cand if cand.is_dir() else None
        self.nand_writes = 0
        self._preflight_info: dict | None = None
        self._pulled_backup: tuple[bytes, bytes] | None = None
        self._identity_gate_summary: dict | None = None

    @staticmethod
    def _require_strict_int(mapping: dict, key: str, label: str, *, allow_hex_str: bool = False) -> int:
        if not isinstance(mapping, dict) or key not in mapping:
            raise RuntimeError(f"FAIL-CLOSED: missing required telemetry field {key!r} ({label})")
        val = mapping[key]
        if val is None or isinstance(val, bool):
            raise RuntimeError(f"FAIL-CLOSED: invalid {key!r}={val!r} ({label}; bool/null forbidden)")
        if isinstance(val, int):
            return val
        if allow_hex_str and isinstance(val, str):
            try:
                return int(val.strip(), 0)
            except ValueError as exc:
                raise RuntimeError(f"FAIL-CLOSED: non-integer {key!r}={val!r} ({label})") from exc
        raise RuntimeError(f"FAIL-CLOSED: non-integer {key!r}={val!r} ({label})")

    def verify_identity_gate(self) -> dict:
        """Enforce fresh uncached 5-partition SHA-256 + USB 054C:0E8A/0336 PID gate via camera_identity_gate.py."""
        cig = _import_camera_identity_gate()
        ct6_dir = _find_ct6_dir()
        if str(ct6_dir) not in sys.path:
            sys.path.insert(0, str(ct6_dir))
        import c2_level_run as P  # type: ignore
        import ct1_stage2_service as service  # type: ignore
        P.install()
        P.c.use_pmca()
        cig.install_identity_gate(P.R, P.c, service, service_required=True)
        msc, senser = service.libusb_devices()
        if len(msc) + len(senser) != 1:
            raise RuntimeError(
                f"IDENTITY REFUSED (ambiguous Sony USB device count: {len(msc)} MSC + {len(senser)} Service; "
                f"expected exactly 1 {EXPECTED_MODEL} device 054C:0E8A or 054C:0336): 0 NAND bytes written."
            )
        if len(msc) == 1:
            cig.verify_msc_device_id(
                getattr(msc[0], "idVendor", None),
                getattr(msc[0], "idProduct", None),
                stop_exc=RuntimeError,
            )
        else:
            cig.verify_service_device_id(
                getattr(senser[0], "idVendor", None),
                getattr(senser[0], "idProduct", None),
                stop_exc=RuntimeError,
            )
        summary_box: list[dict] = []
        sess_completed = False
        with P.c.Session("pilot_ap_identity_gate", write=False, test="CT6") as sess:
            inner = service.connect(sess)
            prev_to = getattr(inner, "default_timeout", None)
            if prev_to is not None:
                try:
                    inner.default_timeout = max(int(prev_to), PILOT_USB_TIMEOUT_MS)
                except Exception:
                    pass
            try:
                vid, pid = inner.getId()
                cig.verify_service_device_id(vid, pid, stop_exc=RuntimeError)
                P.R.service_session(
                    sess,
                    inner,
                    lambda cam: summary_box.append(
                        cig.verify_camera_identity(sess, cam, P.R.read, RuntimeError, tag="pilot_ap_flasher")
                    ),
                    b"\x00" * 16,
                )
                sess_completed = True
            finally:
                if prev_to is not None:
                    try:
                        inner.default_timeout = prev_to
                    except Exception:
                        pass
        if not sess_completed or not summary_box or summary_box[0].get("verified") is not True:
            raise RuntimeError("IDENTITY REFUSED: 5-partition SHA-256 identity gate did not complete; 0 NAND bytes written.")
        self._identity_gate_summary = summary_box[0]
        return self._identity_gate_summary

    def verify_rollback_appfw_sha256(self, expected_size: int, allowed_shas: set[str]) -> dict:
        info = self._ensure_preflight_info(refresh=True)
        dev_size = self._require_strict_int(info, "appfw_size_bytes", "rollback preflight")
        if dev_size != expected_size:
            raise RuntimeError(
                f"Rollback preflight FAILED: on-camera appFw.so size {dev_size:,} B != expected {expected_size:,} B (0 NAND bytes written)"
            )
        dev_sha = str(info.get("appfw_sha256", info.get("sha256", ""))).strip().lower()
        if len(dev_sha) != 64 or dev_sha not in allowed_shas:
            raise RuntimeError(
                f"Rollback preflight FAILED: on-camera appFw.so SHA-256 {dev_sha!r} is neither expected stock nor expected patched Ver. 2.01 (0 NAND bytes written)"
            )
        return {"appfw_size_bytes": dev_size, "appfw_sha256": dev_sha, "verified": True}

    def _base_flash_args(self, *, include_pilot: bool = False) -> list[str]:
        args = [
            "--map", str(self.map_path),
            "--writer", str(self.writer_path),
            "--strategy", self.strategy,
            "--state-dir", str(self.backup_dir),
        ]
        if include_pilot:
            args += ["--pilot", str(self.pilot_dso_path)]
        if self.transport_root is not None:
            args += ["--transport-root", str(self.transport_root)]
        return args

    def _run_cli_json(self, subcmd: str, extra: list[str], *, include_pilot: bool = False) -> dict:
        cmd = [
            sys.executable, "-B", str(self.pilot_cli),
            "flash", subcmd,
            *self._base_flash_args(include_pilot=include_pilot),
            *extra,
        ]
        env = os.environ.copy()
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        env["PILOT_USB_TIMEOUT_MS"] = str(PILOT_USB_TIMEOUT_MS)
        env["A7CII_USB_TIMEOUT_MS"] = str(PILOT_USB_TIMEOUT_MS)
        try:
            r = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                env=env,
                timeout=PILOT_CLI_SUBPROCESS_TIMEOUT_S,
            )
        except subprocess.TimeoutExpired as exc:
            raise RuntimeError(
                f"pilot-cli `flash {subcmd}` timed out after {PILOT_CLI_SUBPROCESS_TIMEOUT_S}s (fail-closed)"
            ) from exc
        if r.returncode != 0:
            detail = (r.stderr or r.stdout or "").strip()
            raise RuntimeError(
                f"pilot-cli `flash {subcmd}` failed (rc={r.returncode}): {detail or 'no output'}"
            )
        return parse_cli_payload(r.stdout, subcmd)

    def _ensure_preflight_info(self, *, refresh: bool = False) -> dict:
        if self._preflight_info is None or refresh:
            info = self._run_cli_json("preflight", ["--json"])
            nw = self._require_strict_int(info, "nand_writes", "flash preflight")
            if nw != 0:
                raise RuntimeError(
                    f"SAFETY VIOLATION: `flash preflight` reported nand_writes={nw} (must be 0)!"
                )
            self._preflight_info = info
        return self._preflight_info

    def query_identity(self) -> dict:
        info = self._ensure_preflight_info()
        return {"model": info.get("model"), "firmware": info.get("firmware")}

    def run_usb_stability_probe(self, count: int = USB_PROBE_READS) -> dict:
        rep = self._run_cli_json("probe", ["--reads", str(count), "--max-retries", "0", "--json"])
        if self._require_strict_int(rep, "nand_writes", "flash probe") != 0:
            raise RuntimeError("SAFETY VIOLATION: USB probe reported non-zero NAND writes!")
        reads = self._require_strict_int(rep, "reads", "flash probe")
        retries = self._require_strict_int(rep, "retries", "flash probe")
        mismatches = self._require_strict_int(rep, "mismatches", "flash probe")
        status = str(rep.get("status", ""))
        if reads != count or retries != 0 or mismatches != 0 or status != "PASS":
            raise RuntimeError(
                f"USB MSC link stability probe FAILED: reads={reads}/{count}, retries={retries}, "
                f"mismatches={mismatches}, status={status!r} (0 retries & 0 mismatches required!)"
            )
        return {"reads": reads, "retries": 0, "status": "PASS"}

    def read_battery_pct(self) -> int:
        info = self._ensure_preflight_info()
        raw = info.get("battery_pct")
        if raw is None or isinstance(raw, bool):
            raise RuntimeError("Battery telemetry missing from `flash preflight` (fail-closed; 0 NAND bytes written)")
        pct = int(raw)
        if pct < 0 or pct > 100:
            raise RuntimeError(
                f"Battery telemetry invalid/unknown ({pct}) from `flash preflight` (fail-closed; 0 NAND bytes written)"
            )
        return pct

    def read_usr_free_bytes(self) -> int:
        info = self._ensure_preflight_info()
        raw = info.get("usr_free_bytes", info.get("usr_free"))
        if raw is None or isinstance(raw, bool):
            raise RuntimeError("nflasha15 free-space telemetry missing from `flash preflight` (fail-closed)")
        val = int(raw, 0) if isinstance(raw, str) else int(raw)
        if val < 0:
            raise RuntimeError(f"Invalid nflasha15 free-space telemetry: {val}")
        return val

    def _ensure_backup_pull(self) -> tuple[bytes, bytes]:
        if self._pulled_backup is not None:
            return self._pulled_backup
        self.backup_dir.mkdir(parents=True, exist_ok=True)
        appfw_tmp = self.backup_dir / ".appFw.stock.pull.tmp"
        wbi_tmp = self.backup_dir / ".pilot_wbi_hdr.pull.tmp"
        appfw_tmp.unlink(missing_ok=True)
        wbi_tmp.unlink(missing_ok=True)
        try:
            rep = self._run_cli_json(
                "backup-pull",
                [
                    "--appfw-out", str(appfw_tmp),
                    "--wbi-out", str(wbi_tmp),
                    "--wbi-bytes", "512",
                    "--json",
                ],
            )
            if self._require_strict_int(rep, "nand_writes", "flash backup-pull") != 0:
                raise RuntimeError("SAFETY VIOLATION: `flash backup-pull` reported non-zero NAND writes!")
            if not appfw_tmp.is_file() or not wbi_tmp.is_file():
                raise RuntimeError("`flash backup-pull` failed to emit stock appFw.so and 512 B WBI2 files")
            appfw_bytes = appfw_tmp.read_bytes()
            wbi_bytes = wbi_tmp.read_bytes()
            self._pulled_backup = (appfw_bytes, wbi_bytes)
            return self._pulled_backup
        finally:
            appfw_tmp.unlink(missing_ok=True)
            wbi_tmp.unlink(missing_ok=True)

    def read_wbi_header(self) -> bytes:
        return self._ensure_backup_pull()[1]

    def read_appfw_bytes(self) -> bytes:
        return self._ensure_backup_pull()[0]

    def verify_on_device_stock_snapshot(
        self, expected_size: int, expected_stock_sha: str, cfg: dict
    ) -> dict | None:
        info = self._ensure_preflight_info(refresh=True)
        wbi_status = str(info.get("wbi_status", ""))
        if wbi_status != "wbi2":
            raise RuntimeError(f"nflasha5 WBI2 status check FAILED: got {wbi_status!r} (expected 'wbi2')")
        state = str(info.get("state", ""))
        if state != "baseline":
            raise RuntimeError(f"On-device appFw.so state is {state!r}, expected stock 'baseline'")
        # Fail-closed: never default missing/bool appfw_size_bytes to expected_size
        dev_size = self._require_strict_int(info, "appfw_size_bytes", "on-device stock snapshot")
        if dev_size != expected_size:
            raise RuntimeError(f"On-device appFw.so size mismatch: {dev_size} != {expected_size}")
        dev_sha = str(info.get("appfw_sha256", info.get("sha256", ""))).strip().lower()
        if len(dev_sha) != 64 or dev_sha != expected_stock_sha.lower():
            raise RuntimeError(
                f"On-device appFw.so SHA-256 mismatch: got {dev_sha!r}, expected stock {expected_stock_sha}"
            )
        # Fail-closed: require actual per-window stock telemetry from device (never fabricate "state": "stock")
        raw_windows = info.get("windows")
        if not isinstance(raw_windows, list) or len(raw_windows) != len(cfg["patches"]):
            raise RuntimeError(
                "On-device preflight missing required per-window stock telemetry (`windows` list covering every patch window)"
            )
        by_id: dict[str, dict] = {}
        for w in raw_windows:
            if not isinstance(w, dict):
                raise RuntimeError(f"Malformed on-device window telemetry entry: {w!r}")
            wid = w.get("id")
            if not isinstance(wid, str) or not wid or wid in by_id:
                raise RuntimeError(f"Missing or duplicate on-device window id: {wid!r}")
            by_id[wid] = w
        win_reports: list[dict] = []
        for p in cfg["patches"]:
            wid = p["id"]
            exp_off = int(p["file_offset"], 0) if isinstance(p["file_offset"], str) else int(p["file_offset"])
            exp_len = int(p["length"])
            obs = by_id.get(wid)
            if obs is None:
                raise RuntimeError(f"On-device preflight missing stock verification for window {wid!r}")
            obs_off = self._require_strict_int(obs, "file_offset", f"window {wid}", allow_hex_str=True)
            obs_len = self._require_strict_int(obs, "length", f"window {wid}")
            obs_state = obs.get("state")
            if obs_off != exp_off or obs_len != exp_len or obs_state != "stock":
                raise RuntimeError(
                    f"On-device window {wid!r} failed stock verification: "
                    f"got offset={hex(obs_off)} len={obs_len} state={obs_state!r}, "
                    f"expected offset={hex(exp_off)} len={exp_len} state='stock'"
                )
            win_reports.append({
                "id": wid,
                "file_offset": hex(obs_off),
                "length": obs_len,
                "state": "stock",
            })
        return {
            "appfw_size_bytes": dev_size,
            "appfw_sha256": dev_sha,
            "windows_state": "stock",
            "windows": win_reports,
        }

    def execute_atomic_install(
        self,
        pilot_bytes: bytes,
        patched_appfw: bytes,
        expected_pilot_sha: str,
        expected_appfw_sha: str,
        strategy: str,
    ) -> dict:
        # H-2: Fresh uncached identity gate re-verification immediately before any NAND write!
        self.verify_identity_gate()
        rep = self._run_cli_json(
            "install",
            [
                "--expected-appfw-sha256", expected_appfw_sha,
                "--expected-pilot-sha256", expected_pilot_sha,
                "--yes",
                "--json",
            ],
            include_pilot=True,
        )
        self.nand_writes += 3
        final_appfw_sha = str(rep.get("final_appfw_sha256", "")).lower()
        final_pilot_sha = str(rep.get("final_pilot_sha256", "")).lower()
        if final_appfw_sha != expected_appfw_sha.lower():
            raise RuntimeError(
                f"Install verification FAILED: final_appfw_sha256={final_appfw_sha!r} != {expected_appfw_sha}"
            )
        if final_pilot_sha != expected_pilot_sha.lower():
            raise RuntimeError(
                f"Install verification FAILED: final_pilot_sha256={final_pilot_sha!r} != {expected_pilot_sha}"
            )
        if rep.get("wbi_cleared") is not True:
            raise RuntimeError("Install verification FAILED: WBI2 header was not confirmed cleared")
        if self._require_strict_int(rep, "cp_nand_writes", "install") != 0:
            raise RuntimeError("POLICY VIOLATION: install reported non-zero cp_nand_writes!")
        if (
            self._require_strict_int(rep, "kernel_writes", "install") != 0
            or self._require_strict_int(rep, "bootloader_writes", "install") != 0
        ):
            raise RuntimeError("POLICY VIOLATION: install reported non-zero kernel/bootloader writes!")
        return {
            "strategy": strategy,
            "writer": str(self.writer_path),
            "final_appfw_sha256": final_appfw_sha,
            "final_pilot_sha256": final_pilot_sha,
            "wbi_cleared": True,
            "cp_nand_writes": 0,
            "kernel_writes": 0,
            "bootloader_writes": 0,
        }

    def execute_atomic_rollback(
        self,
        stock_appfw: bytes,
        stock_wbi: bytes,
        expected_stock_sha: str,
        strategy: str,
    ) -> dict:
        wbi_bak_path = _resolve_safe_backup_child(self.backup_dir, "pilot_wbi_hdr.stock.bak", "WBI2 backup")
        if not wbi_bak_path.is_file():
            raise RuntimeError(f"Missing verified host WBI2 backup for restore-wbi: {wbi_bak_path}")

        # H-2: Fresh uncached identity gate re-verification immediately before rollback NAND writes!
        self.verify_identity_gate()

        # Step 1: Restore bit-exact stock appFw.so (and ensure WBI2 is cleared before purge)
        restore_rep = self._run_cli_json(
            "restore",
            [
                "--expected-appfw-sha256", expected_stock_sha,
                "--yes",
                "--json",
            ],
        )
        self.nand_writes += 1
        restored_sha = str(restore_rep.get("restored_appfw_sha256", "")).lower()
        if restored_sha != expected_stock_sha.lower():
            raise RuntimeError(
                f"Rollback Step 1 (restore) SHA-256 mismatch: got {restored_sha!r}, expected {expected_stock_sha}"
            )
        if self._require_strict_int(restore_rep, "cp_nand_writes", "rollback restore") != 0:
            raise RuntimeError("POLICY VIOLATION: rollback restore reported non-zero cp_nand_writes!")

        # Step 2: Purge /usr/lib/pilot.so + on-camera WBI backup while WBI2 is zeroed
        purge_rep = self._run_cli_json("purge", ["--yes", "--json"])
        self.nand_writes += 1
        if purge_rep.get("pilot_purged") is not True:
            raise RuntimeError(f"Rollback Step 2 (purge) did not confirm pilot_purged=true: {purge_rep}")
        if self._require_strict_int(purge_rep, "cp_nand_writes", "rollback purge") != 0:
            raise RuntimeError("POLICY VIOLATION: rollback purge reported non-zero cp_nand_writes!")

        # Step 3: Restore verified 512 B host WBI2 header onto /dev/nflasha5
        wbi_rep = self._run_cli_json(
            "restore-wbi",
            [
                "--wbi-backup", str(wbi_bak_path),
                "--yes",
                "--json",
            ],
        )
        self.nand_writes += 1
        wbi_magic = str(wbi_rep.get("wbi_restored_magic", ""))
        if wbi_magic != "WBI2":
            raise RuntimeError(f"Rollback Step 3 (restore-wbi) failed magic check: got {wbi_magic!r}")
        if self._require_strict_int(wbi_rep, "cp_nand_writes", "rollback restore-wbi") != 0:
            raise RuntimeError("POLICY VIOLATION: rollback restore-wbi reported non-zero cp_nand_writes!")

        return {
            "strategy": strategy,
            "writer": str(self.writer_path),
            "restored_appfw_sha256": restored_sha,
            "wbi_restored_magic": wbi_magic,
            "pilot_purged": True,
            "cp_nand_writes": 0,
            "rollback_steps": ["restore", "purge", "restore-wbi"],
        }


def run_usb_stability_probe(transport: CameraTransport) -> dict:
    return transport.run_usb_stability_probe(USB_PROBE_READS)


def verify_patch_windows_stock(appfw: bytes, cfg: dict, allow_already_patched: bool = False) -> tuple[str, list[dict]]:
    win_reports = []
    all_stock = True
    all_patched = True
    for p in cfg["patches"]:
        off = int(p["file_offset"], 0) if isinstance(p["file_offset"], str) else int(p["file_offset"])
        length = int(p["length"])
        orig = bytes.fromhex(p["original_bytes"])
        targ = bytes.fromhex(p["target_bytes"])
        cur = appfw[off : off + length]
        if cur == orig:
            state = "stock"
            all_patched = False
        elif cur == targ:
            state = "patched"
            all_stock = False
        else:
            state = "unexpected"
            all_stock = False
            all_patched = False
        win_reports.append({"id": p["id"], "file_offset": hex(off), "length": length, "state": state})
    if all_stock:
        return "stock", win_reports
    if all_patched and allow_already_patched:
        return "patched", win_reports
    raise RuntimeError(f"appFw.so 4 patch windows failed verification: {win_reports}")


def save_and_verify_host_backup(
    backup_dir: Path,
    appfw_bytes: bytes,
    wbi_bytes: bytes,
    expected_stock_sha: str,
) -> dict:
    backup_dir.mkdir(parents=True, exist_ok=True)
    appfw_bak = backup_dir / "appFw.stock.so"
    wbi_bak = backup_dir / "pilot_wbi_hdr.stock.bak"
    manifest_path = backup_dir / "backup_manifest.json"

    appfw_bak.write_bytes(appfw_bytes)
    fsync_file_path(appfw_bak)
    disk_appfw_sha = sha256_file(appfw_bak)
    if disk_appfw_sha != expected_stock_sha or appfw_bak.stat().st_size != len(appfw_bytes):
        raise RuntimeError(
            f"Host backup verification FAILED on {appfw_bak}: disk SHA-256 {disk_appfw_sha} != {expected_stock_sha}"
        )

    wbi_bak.write_bytes(wbi_bytes)
    fsync_file_path(wbi_bak)
    disk_wbi = wbi_bak.read_bytes()
    disk_wbi_sha = sha256_bytes(disk_wbi)
    if len(disk_wbi) not in WBI_VALID_SIZES or disk_wbi[:4] != WBI2_MAGIC:
        raise RuntimeError(
            f"Host WBI2 backup verification FAILED: size={len(disk_wbi)}, magic={disk_wbi[:4].hex()} != WBI2"
        )

    manifest = {
        "schema": "project-a7cii-pilot-ap.host-backup.v1",
        "created_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "model": EXPECTED_MODEL,
        "firmware": EXPECTED_FIRMWARE,
        "backup_verified": True,
        "cp_nand_writes": 0,
        "appfw_backup": {
            "file": appfw_bak.name,
            "size_bytes": len(appfw_bytes),
            "sha256": disk_appfw_sha,
        },
        "wbi2_backup": {
            "file": wbi_bak.name,
            "size_bytes": len(disk_wbi),
            "magic": "WBI2",
            "sha256": disk_wbi_sha,
        },
    }
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
    fsync_file_path(manifest_path)
    return manifest


def verify_existing_host_backup(backup_dir: Path, expected_stock_size: int, expected_stock_sha: str) -> tuple[bytes, bytes, dict]:
    manifest_path = _resolve_safe_backup_child(backup_dir, "backup_manifest.json", "backup manifest")
    if not manifest_path.is_file():
        raise RuntimeError(
            f"Write phase LOCKED: missing verified host backup manifest ({manifest_path}). "
            "Run --preflight-only --backup-dir <dir> first!"
        )
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if not isinstance(manifest, dict) or manifest.get("backup_verified") is not True:
        raise RuntimeError("Write phase LOCKED: backup_manifest.json is not verified")

    appfw_entry = manifest.get("appfw_backup")
    wbi_entry = manifest.get("wbi2_backup")
    if not isinstance(appfw_entry, dict) or not isinstance(wbi_entry, dict):
        raise RuntimeError("Write phase LOCKED: malformed backup_manifest.json entries")
    appfw_bak = _resolve_safe_backup_child(backup_dir, appfw_entry.get("file"), "appfw_backup")
    wbi_bak = _resolve_safe_backup_child(backup_dir, wbi_entry.get("file"), "wbi2_backup")
    if not appfw_bak.is_file() or not wbi_bak.is_file():
        raise RuntimeError("Write phase LOCKED: backup files missing from backup_dir")

    stock_appfw = appfw_bak.read_bytes()
    actual_appfw_sha = sha256_bytes(stock_appfw)
    if len(stock_appfw) != expected_stock_size or actual_appfw_sha != expected_stock_sha:
        raise RuntimeError(
            f"Host backup appFw.so corrupted on disk! got={actual_appfw_sha}, expected={expected_stock_sha}"
        )
    if actual_appfw_sha != manifest["appfw_backup"]["sha256"]:
        raise RuntimeError("Host backup appFw.so disagrees with backup_manifest.json")

    stock_wbi = wbi_bak.read_bytes()
    actual_wbi_sha = sha256_bytes(stock_wbi)
    if len(stock_wbi) not in WBI_VALID_SIZES or stock_wbi[:4] != WBI2_MAGIC or actual_wbi_sha != manifest["wbi2_backup"]["sha256"]:
        raise RuntimeError("Host backup WBI2 header corrupted, invalid size, or magic invalid")

    return stock_appfw, stock_wbi, manifest


def run_preflight_gate(
    transport: CameraTransport,
    cfg: dict,
    *,
    strategy: str,
    expected_size: int,
    expected_stock_sha: str,
    backup_dir: Path | None,
    save_backup: bool,
) -> dict:
    identity_gate = transport.verify_identity_gate()
    ident = transport.query_identity()
    if ident.get("model") != EXPECTED_MODEL or ident.get("firmware") != EXPECTED_FIRMWARE:
        raise RuntimeError(
            f"Model/firmware mismatch: camera reports {ident.get('model')} Ver. {ident.get('firmware')}; "
            f"ONLY {EXPECTED_MODEL} Ver. {EXPECTED_FIRMWARE} is allowed!"
        )

    usb_probe = run_usb_stability_probe(transport)

    battery_pct = transport.read_battery_pct()
    if battery_pct < MIN_BATTERY_PCT:
        raise RuntimeError(
            f"Battery too low: {battery_pct}% < {MIN_BATTERY_PCT}% required! "
            "Charge NP-FZ100 battery to >= 60% before flashing. (0 NAND bytes written.)"
        )

    usr_free = transport.read_usr_free_bytes()
    min_free = MIN_ATOMIC_FREE_BYTES if strategy == "atomic-swap" else MIN_2STAGE_FREE_BYTES
    if usr_free < min_free:
        raise RuntimeError(
            f"ENOSPC preflight abort: nflasha15 (/usr) has {usr_free / (1024 * 1024):.2f} MiB free < "
            f"{min_free / (1024 * 1024):.2f} MiB required for strategy='{strategy}'. "
            "(Note: Stock Sony ILCE-7CM2 Ver. 2.01 nflasha15 has 58.50 MiB free vs 95.33 MiB appFw.so; "
            "use --strategy 2stage-barrier on stock 58.50 MiB partitions.) 0 NAND bytes written."
        )

    backup_manifest = None
    on_dev = None if save_backup else transport.verify_on_device_stock_snapshot(expected_size, expected_stock_sha, cfg)
    if on_dev is not None:
        appfw_len = on_dev["appfw_size_bytes"]
        appfw_sha = on_dev["appfw_sha256"]
        win_state = on_dev["windows_state"]
        win_reports = on_dev["windows"]
    else:
        wbi_hdr = transport.read_wbi_header()
        if len(wbi_hdr) not in WBI_VALID_SIZES or wbi_hdr[:4] != WBI2_MAGIC:
            raise RuntimeError(
                f"nflasha5 WBI2 magic/size check FAILED: size={len(wbi_hdr)}, magic={wbi_hdr[:4].hex()!r} (expected 'WBI2'). 0 NAND bytes written."
            )

        appfw_bytes = transport.read_appfw_bytes()
        if len(appfw_bytes) != expected_size:
            raise RuntimeError(
                f"appFw.so size mismatch: got {len(appfw_bytes):,} B, expected {expected_size:,} B. 0 NAND bytes written."
            )
        appfw_len = len(appfw_bytes)
        appfw_sha = sha256_bytes(appfw_bytes)
        if appfw_sha != expected_stock_sha:
            raise RuntimeError(
                f"appFw.so SHA-256 mismatch: got {appfw_sha}, expected stock {expected_stock_sha}. 0 NAND bytes written."
            )

        win_state, win_reports = verify_patch_windows_stock(appfw_bytes, cfg, allow_already_patched=False)

        if save_backup:
            if backup_dir is None:
                raise RuntimeError("--backup-dir is required to save verified stock backup")
            backup_manifest = save_and_verify_host_backup(backup_dir, appfw_bytes, wbi_hdr, expected_stock_sha)

    return {
        "preflight_ok": True,
        "nand_writes": 0,
        "cp_nand_writes": 0,
        "model": ident["model"],
        "firmware": ident["firmware"],
        "identity_gate_verified": bool(identity_gate.get("verified")),
        "usb_probe": usb_probe,
        "battery_pct": battery_pct,
        "usr_free_bytes": usr_free,
        "strategy": strategy,
        "appfw_size_bytes": appfw_len,
        "appfw_sha256": appfw_sha,
        "windows_state": win_state,
        "windows": win_reports,
        "wbi2_magic": "WBI2",
        "backup_saved_and_verified": backup_manifest is not None,
    }


def apply_patch_windows_in_memory(stock_appfw: bytes, cfg: dict) -> bytes:
    buf = bytearray(stock_appfw)
    for p in cfg["patches"]:
        off = int(p["file_offset"], 0) if isinstance(p["file_offset"], str) else int(p["file_offset"])
        length = int(p["length"])
        orig = bytes.fromhex(p["original_bytes"])
        targ = bytes.fromhex(p["target_bytes"])
        if bytes(buf[off : off + length]) != orig:
            raise RuntimeError(f"Window {p['id']} stock bytes mismatch during patch generation")
        buf[off : off + length] = targ
    return bytes(buf)


def resolve_writer_path(explicit_writer: Path | None, pilot_dso: Path) -> Path:
    if explicit_writer is not None:
        return explicit_writer
    sibling = pilot_dso.parent / "pilot_ap_flash_a7c2.so"
    if sibling.is_file():
        return sibling
    return ROOT / "dist" / "a7c2-pilot-ap-pkg" / "pilot_ap_flash_a7c2.so"


def resolve_rehearse_path(explicit_rehearse: Path | None, pilot_dso: Path) -> Path:
    if explicit_rehearse is not None:
        return explicit_rehearse
    sibling = pilot_dso.parent / "pilot_rehearse_a7c2.so"
    if sibling.is_file():
        return sibling
    return ROOT / "dist" / "a7c2-pilot-ap-pkg" / "pilot_rehearse_a7c2.so"


def verify_staged_sd_tree_offline(sd_root: Path) -> dict:
    """Cryptographically verify a staged /pilot/ SD tree (modules.json + bridge ELF64 + step SHA-256s)."""
    pilot_dir = sd_root / "pilot"
    mod_json_path = pilot_dir / "modules.json"
    if not mod_json_path.is_file():
        raise RuntimeError(f"SD rehearsal FAILED: missing {mod_json_path}")
    mj = json.loads(mod_json_path.read_text(encoding="utf-8"))
    if mj.get("schema") != "pilot.modules.v2" or mj.get("model") != "a7c2" or mj.get("firmware") != EXPECTED_FIRMWARE:
        raise RuntimeError(f"SD rehearsal FAILED: invalid modules.json metadata: {mj!r}")
    if mj.get("require_sha256") is not True:
        raise RuntimeError("SD rehearsal FAILED: modules.json must enforce require_sha256=true")
    mods = mj.get("modules")
    if not isinstance(mods, list) or not mods:
        raise RuntimeError("SD rehearsal FAILED: modules.json has empty modules list")

    verified_modules: list[str] = []
    verified_steps = 0
    for entry in mods:
        if not isinstance(entry, dict) or entry.get("model") != "a7c2":
            raise RuntimeError(f"SD rehearsal FAILED: foreign or malformed module entry: {entry!r}")
        mname = str(entry.get("name", ""))
        if not mname or "/" in mname or "\\" in mname or ".." in mname:
            raise RuntimeError(f"SD rehearsal FAILED: unsafe module filename: {mname!r}")
        mpath = pilot_dir / "modules" / mname
        raw_mod = validate_aarch64_elf64_file(mpath, f"SD module {mname}", max_bytes=256 * 1024)
        exp_sha = str(entry.get("sha256", "")).strip().lower()
        if len(exp_sha) != 64 or sha256_bytes(raw_mod) != exp_sha:
            raise RuntimeError(f"SD rehearsal FAILED: SHA-256 mismatch on {mpath}")
        if b"pilot_module_model_a7c2\x00" not in raw_mod:
            raise RuntimeError(f"SD rehearsal FAILED: {mname} missing pilot_module_model_a7c2 export tag")
        verified_modules.append(mname)

        stem = mname[:-3] if mname.endswith(".so") else mname
        prof_path = pilot_dir / "modules" / stem / "profile.txt"
        if prof_path.is_file():
            for raw_line in prof_path.read_text(encoding="utf-8").splitlines():
                line = raw_line.strip()
                if not line or line.startswith("#") or not line.startswith("step="):
                    continue
                parts = line[len("step="):].strip().split()
                if len(parts) < 2:
                    raise RuntimeError(f"SD rehearsal FAILED: malformed step line in profile.txt: {line!r}")
                sname, ssha = parts[0], parts[1].lower()
                if "/" in sname or "\\" in sname or ".." in sname:
                    raise RuntimeError(f"SD rehearsal FAILED: unsafe step filename: {sname!r}")
                spath = pilot_dir / "modules" / stem / sname
                sbytes = validate_aarch64_elf64_file(spath, f"SD bridge step {sname}")
                if len(ssha) != 64 or sha256_bytes(sbytes) != ssha:
                    raise RuntimeError(f"SD rehearsal FAILED: step SHA-256 mismatch on {sname}")
                verified_steps += 1

    return {
        "sd_verified": True,
        "modules_verified": verified_modules,
        "steps_verified": verified_steps,
        "disable_marker": (pilot_dir / "disable").exists(),
    }


# ==============================================================================
# Native Read-Only CT6 USB Service Mode Preflight Transport (Wave 45.1, 0 NAND)
# ==============================================================================

CT6_RO_PREFLIGHT_MAX_BYTES = 16_384

CT6_RO_PREFLIGHT_C_SRC = r"""/*
 * ct6_ro_preflight_a7c2.c — 100% Read-Only CT6 RAM Preflight Probe for Pilot-AP
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01), AArch64 Cortex-A53
 *
 * Strictly 0 NAND writes, 0 /usr remounts, 0 pwrite64, 0 O_RDWR on /dev/nflash*:
 *   1. statfs("/usr") -> ext2 magic (0xef53) & free bytes on nflasha15.
 *   2. openat("/dev/nflasha5", O_RDONLY) + pread64(512 B @ 0) -> WBI2 header hex.
 *   3. Kernel upm.ko synchronous OSAL query (sub=0x19 InfoLITHIUM %, sub=0x04 mV)
 *      via mapped appFw.so PLTs (with PRM 0x07E6B790 & sysfs read-only fallback).
 *   4. Emits /tmp/Sony_Test_Result in volatile tmpfs RAM.
 */
typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long      u64;
typedef long               i64;

#define AT_FDCWD_          (-100)
#define O_RDONLY_          0
#define O_WRONLY_          1
#define O_CREAT_           0100
#define O_TRUNC_           01000

#define NR_statfs          43
#define NR_openat          56
#define NR_close           57
#define NR_read            63
#define NR_write           64
#define NR_pread64         67

#define RESULT_PATH        "/tmp/Sony_Test_Result"

/* Verified Ver. 2.01 appFw.so OSAL PLTs & battery voltage PRM */
#define APPFW_OSAL_VALLOC  0x01660060UL
#define APPFW_OSAL_SET_SRC 0x0165D600UL
#define APPFW_OSAL_SND_SYN 0x0165FC40UL
#define APPFW_OSAL_FREE    0x01660350UL
#define APPFW_BATT_MV_OFF  0x07E6B790UL
#define UPM_QID            0x8092026Fu
#define UPM_SRC_ID         0x00DC0000u
#define UPM_MSG_SIZE       0x150u

typedef int  (*osal_valloc_t)(u32 qid, void **out_msg, u32 sz, u32 flag);
typedef void (*osal_set_src_t)(void *msg, u32 src_id);
typedef int  (*osal_snd_sync_t)(u32 qid, void *msg);
typedef int  (*osal_free_t)(u32 qid, void *msg);

static inline i64 sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
    return x0;
}

__attribute__((noinline)) static i64 s_open_ro(const char *p) { return sc(NR_openat, AT_FDCWD_, (i64)p, O_RDONLY_, 0); }
__attribute__((noinline)) static i64 s_close(i64 fd)          { return sc(NR_close, fd, 0, 0, 0); }
__attribute__((noinline)) static i64 s_read(i64 fd, void *b, u64 n) { return sc(NR_read, fd, (i64)b, (i64)n, 0); }

static u64 rd_u64_le(const u8 *p) {
    u64 v = 0;
    for (u32 i = 0; i < 8u; i++) v |= ((u64)p[i]) << (8u * i);
    return v;
}

static u32 batt_mv_to_pct(u32 mv) {
    if (mv >= 8200u) return 100u;
    if (mv <= 6600u) return 0u;
    return ((mv - 6600u) * 100u) / 1600u;
}

static int parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4) | d;
    }
    *pp = p;
    *out = v;
    return n;
}

static int ends_with(const char *s, u64 n, const char *suf) {
    u64 w = 0;
    while (suf[w]) w++;
    if (n < w) return 0;
    for (u64 k = 0; k < w; k++) if (s[n - w + k] != suf[k]) return 0;
    return 1;
}

static u64 find_appfw_base(void) {
    i64 fd = s_open_ro("/proc/self/maps");
    if (fd < 0) return 0;
    char rbuf[512], line[256];
    u64 ln = 0, base = 0;
    int over = 0;
    for (;;) {
        i64 r = s_read(fd, rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (i64 i = 0; i < r && !base; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over) {
                const char *p = line, *e = line + ln;
                u64 a = 0, b = 0, f = 0;
                if (parse_hex(&p, &a) && p < e && *p++ == '-' && parse_hex(&p, &b) &&
                    p + 6 <= e && p[0] == ' ' && p[3] == 'x' && p[5] == ' ') {
                    p += 6;
                    if (parse_hex(&p, &f) && f == 0 && ends_with(line, ln, "/appFw.so")) {
                        base = a;
                    }
                }
            }
            ln = 0; over = 0;
        }
        if (base) break;
    }
    s_close(fd);
    return base;
}

static int upm_query_ro(u64 base, u8 sub, u8 arg, u8 out16[16]) {
    if (base < 0x10000UL) return 0;
    const volatile u32 *eh = (const volatile u32 *)base;
    if (eh[0] != 0x464C457Fu) return 0;
    void *msg = 0;
    if (((osal_valloc_t)(base + APPFW_OSAL_VALLOC))(UPM_QID, &msg, UPM_MSG_SIZE, 1u) != 0 || !msg) return 0;
    u8 *b = (u8 *)msg;
    for (u32 i = 0; i < 0x40u; i++) b[i] = 0u;
    ((osal_set_src_t)(base + APPFW_OSAL_SET_SRC))(msg, UPM_SRC_ID);
    b[0x00u] = 1u;
    b[0x01u] = 1u;
    b[0x26u] = sub;
    b[0x28u] = arg;
    int rc = ((osal_snd_sync_t)(base + APPFW_OSAL_SND_SYN))(UPM_QID, msg);
    int ok = (rc == 0 && b[0x00u] == 8u && b[0x01u] == 1u) ? 1 : 0;
    if (ok) {
        for (u32 i = 0; i < 16u; i++) out16[i] = b[0x1Cu + i];
    }
    (void)((osal_free_t)(base + APPFW_OSAL_FREE))(UPM_QID, msg);
    return ok;
}

static int read_sysfs_pct(const char *p, int *out_pct) {
    i64 fd = s_open_ro(p);
    if (fd < 0) return 0;
    char buf[24];
    i64 n = s_read(fd, buf, sizeof(buf) - 1u);
    s_close(fd);
    if (n <= 0) return 0;
    int v = 0, saw = 0;
    for (i64 i = 0; i < n; i++) {
        char c = buf[i];
        if (c >= '0' && c <= '9') { saw = 1; v = v * 10 + (int)(c - '0'); if (v > 100) return 0; }
        else if (saw) break;
    }
    if (!saw) return 0;
    *out_pct = v;
    return 1;
}

static u64 ap_str(char *dst, u64 cap, u64 pos, const char *s) {
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = 0;
    return pos;
}

static u64 ap_i64(char *dst, u64 cap, u64 pos, i64 v) {
    char tmp[24];
    u64 u;
    if (v < 0) { if (pos + 1u < cap) dst[pos++] = '-'; u = (u64)(-(v + 1)) + 1UL; }
    else { u = (u64)v; }
    u32 n = 0;
    do { tmp[n++] = (char)('0' + (u % 10UL)); u /= 10UL; } while (u > 0 && n < 22u);
    while (n > 0 && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = 0;
    return pos;
}

static u64 ap_hex_bytes(char *dst, u64 cap, u64 pos, const u8 *b, u64 n) {
    static const char H[] = "0123456789abcdef";
    for (u64 i = 0; i < n && pos + 2u < cap; i++) {
        dst[pos++] = H[b[i] >> 4];
        dst[pos++] = H[b[i] & 0xFu];
    }
    dst[pos] = 0;
    return pos;
}

__attribute__((constructor))
static void ct6_ro_preflight_ctor(void) {
    u8 sfs[120];
    for (u32 i = 0; i < sizeof(sfs); i++) sfs[i] = 0;
    i64 sfs_rc = sc(NR_statfs, (i64)"/usr", (i64)sfs, 0, 0);
    u64 usr_magic = (sfs_rc == 0) ? rd_u64_le(sfs) : 0UL;
    u64 bsz = (sfs_rc == 0) ? rd_u64_le(sfs + 8) : 0UL;
    u64 bfr = (sfs_rc == 0) ? rd_u64_le(sfs + 24) : 0UL;
    u64 usr_free = (sfs_rc == 0 && bsz > 0 && bfr <= (~0UL) / bsz) ? (bsz * bfr) : 0UL;

    u8 wbi[512];
    for (u32 i = 0; i < sizeof(wbi); i++) wbi[i] = 0;
    int wbi_ok = 0;
    i64 wfd = s_open_ro("/dev/nflasha5");
    if (wfd >= 0) {
        i64 pr = sc(NR_pread64, wfd, (i64)wbi, 512, 0);
        if (pr == 512) wbi_ok = 1;
        s_close(wfd);
    }

    int batt_pct = -1;
    u64 base = find_appfw_base();
    if (base >= 0x10000UL) {
        u8 r[16];
        for (u8 slot = 0; slot <= 1u && batt_pct < 0; slot++) {
            if (upm_query_ro(base, 0x19u, slot, r) && r[0] >= 1u && r[0] <= 100u) {
                batt_pct = (int)r[0];
            }
        }
        if (batt_pct < 0) {
            u32 mv = 0;
            for (u8 slot = 0; slot <= 1u && mv == 0u; slot++) {
                if (upm_query_ro(base, 0x04u, slot, r)) {
                    u32 raw = (u32)r[0] | ((u32)r[1] << 8u);
                    if (raw >= 5000u && raw <= 9000u) mv = raw;
                    else if (raw >= 500u && raw <= 900u) mv = raw * 10u;
                }
            }
            if (mv == 0u) {
                u32 pmv = *(const volatile u32 *)(base + APPFW_BATT_MV_OFF);
                if (pmv >= 5000u && pmv <= 9000u) mv = pmv;
            }
            if (mv >= 5000u) batt_pct = (int)batt_mv_to_pct(mv);
        }
    }
    if (batt_pct < 0) {
        (void)(read_sysfs_pct("/sys/class/power_supply/battery/capacity", &batt_pct) ||
               read_sysfs_pct("/sys/class/power_supply/BAT0/capacity", &batt_pct));
    }

    static char out[1600];
    u64 p = 0;
    p = ap_str(out, sizeof(out), p, "A7C2PILOTFLASH\nRESULT=OK\nmode=ct6-preflight-ro\nnand_writes=0\ncp_nand_writes=0\n");
    p = ap_str(out, sizeof(out), p, "usr_statfs_rc="); p = ap_i64(out, sizeof(out), p, sfs_rc);
    p = ap_str(out, sizeof(out), p, "\nusr_magic_dec="); p = ap_i64(out, sizeof(out), p, (i64)usr_magic);
    p = ap_str(out, sizeof(out), p, "\nusr_free_bytes="); p = ap_i64(out, sizeof(out), p, (i64)usr_free);
    p = ap_str(out, sizeof(out), p, "\nbattery_pct="); p = ap_i64(out, sizeof(out), p, (i64)batt_pct);
    p = ap_str(out, sizeof(out), p, "\nwbi_read_ok="); p = ap_i64(out, sizeof(out), p, (i64)wbi_ok);
    p = ap_str(out, sizeof(out), p, "\nwbi_hex=");
    if (wbi_ok) p = ap_hex_bytes(out, sizeof(out), p, wbi, 512u);
    p = ap_str(out, sizeof(out), p, "\n");

    i64 ofd = sc(NR_openat, AT_FDCWD_, (i64)RESULT_PATH, O_WRONLY_ | O_CREAT_ | O_TRUNC_, 0600);
    if (ofd >= 0) {
        (void)sc(NR_write, ofd, (i64)out, (i64)p, 0);
        s_close(ofd);
    }
}
"""


def build_ct6_ro_preflight_so(out_dir: Path | None = None) -> tuple[Path, bytes, str]:
    """Compile and Capstone-audit the 100% read-only CT6 preflight RAM DSO (0 NAND writes)."""
    stage = out_dir or (ROOT / "build" / "ct6_ro_preflight")
    stage.mkdir(parents=True, exist_ok=True)
    src_p = stage / "ct6_ro_preflight_a7c2.c"
    so_p = stage / "ct6_ro_preflight_a7c2.so"
    src_p.write_text(CT6_RO_PREFLIGHT_C_SRC.lstrip("\n"), encoding="utf-8", newline="\n")

    py_exe = sys.executable
    try:
        import ziglang  # noqa: F401
    except ImportError:
        cand_py = ROOT.parent / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
        if cand_py.is_file():
            py_exe = str(cand_py)

    cmd = [
        py_exe, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
        "-mno-outline-atomics", "-mgeneral-regs-only", "-std=gnu11", "-Oz",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,--build-id=none",
        "-g0", "-s", "-Wl,-z,max-page-size=4096",
        str(src_p), "-o", str(so_p),
    ]
    env = os.environ.copy()
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        raise RuntimeError(f"CT6 RO preflight probe compile failed:\n{r.stderr or r.stdout}")

    raw = validate_aarch64_elf64_file(so_p, "CT6 read-only preflight probe", max_bytes=CT6_RO_PREFLIGHT_MAX_BYTES)
    # Audit ELF .text for 0 pwrite64 (NR=68/0x44), 0 mount (NR=40/0x28), 0 unlinkat (NR=35/0x23)
    try:
        import capstone as _cs  # type: ignore
        e_shoff, = struct.unpack_from("<Q", raw, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
        shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            nm_o, _tp, _fl, va, off, sz = struct.unpack_from("<IIQQQQ", raw, sh)
            nm = raw[shstr_off + nm_o : raw.index(b"\x00", shstr_off + nm_o)].decode("ascii", "ignore")
            if nm == ".text":
                md = _cs.Cs(_cs.CS_ARCH_ARM64, _cs.CS_MODE_ARM)
                insns = list(md.disasm(raw[off : off + sz], va))
                for idx, ins in enumerate(insns):
                    if ins.mnemonic == "svc":
                        win = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
                        for bad_nr in ("#0x44", "#68", "#0x28", "#40", "#0x23", "#35"):
                            if bad_nr in win:
                                raise RuntimeError(f"SAFETY VIOLATION in ct6_ro_preflight .text ({bad_nr}): {win}")
    except ImportError:
        pass
    return so_p, raw, sha256_bytes(raw)


class Ct6ReadOnlyPreflightTransport(CameraTransport):
    """Native 100% Read-Only CT6 USB Service Mode transport for `--preflight-only`.

    Executes in ONE single CT6 Service Mode session with 0 NAND writes:
      1. 5-partition SHA-256 + USB 054C:0E8A/0336 identity gate (`camera_identity_gate.py`).
      2. 100 uncached read-only GET_FILE2 link-stability reads (`../../version.txt`, 0 retries).
      3. Transient 0-write RAM preflight probe (`statfs /usr`, `/dev/nflasha5` O_RDONLY 512 B WBI2,
         and live `upm.ko` InfoLITHIUM battery %) + immediate helper & tmpfs result removal.
      4. Full 99,960,744 B read-only GET_FILE2 pull of `../../usr/lib/appFw.so` for cryptographic
         4-window verification and verified host backup (`appFw.stock.so` + `pilot_wbi_hdr.stock.bak`).

    Architecturally locked against `--install` and `--rollback` (`nand_writes` is always 0).
    """

    def __init__(self, *, probe_stage_dir: Path | None = None, _sim_driver=None) -> None:
        self.nand_writes = 0
        self._probe_stage_dir = probe_stage_dir
        self._sim_driver = _sim_driver
        self._snap: dict | None = None

    def _ensure_snapshot(self) -> dict:
        if self._snap is not None:
            return self._snap

        _so_p, probe_bytes, probe_sha = build_ct6_ro_preflight_so(self._probe_stage_dir)
        cig = _import_camera_identity_gate()
        ct6_dir = _find_ct6_dir()
        if str(ct6_dir) not in sys.path:
            sys.path.insert(0, str(ct6_dir))
        import c2_level_run as P  # type: ignore
        import ct1_stage2_service as service  # type: ignore

        P.install()
        P.c.use_pmca()
        cig.install_identity_gate(P.R, P.c, service, service_required=(self._sim_driver is None))
        if self._sim_driver is None:
            msc, senser = service.libusb_devices()
            if len(msc) + len(senser) != 1:
                raise RuntimeError(
                    f"PREFLIGHT REFUSED (ambiguous Sony USB device count: {len(msc)} MSC + {len(senser)} Service; "
                    f"expected exactly 1 {EXPECTED_MODEL} device 054C:0E8A or 0336): 0 NAND bytes written."
                )
            if len(msc) == 1:
                cig.verify_msc_device_id(getattr(msc[0], "idVendor", None), getattr(msc[0], "idProduct", None), stop_exc=RuntimeError)
            else:
                cig.verify_service_device_id(getattr(senser[0], "idVendor", None), getattr(senser[0], "idProduct", None), stop_exc=RuntimeError)

        sony_res_wire = b"../../tmp/Sony_Test_Result"
        ver_wire = b"../../version.txt"
        appfw_wire = b"../../usr/lib/appFw.so"
        snap_box: list[dict] = []
        sess_cls = getattr(P.c, "JiritsuSession", P.c.Session)

        with sess_cls("pilot_ap_ct6_preflight_ro_0nand", write=(self._sim_driver is None), test="CT6") as sess:
            inner = self._sim_driver if self._sim_driver is not None else service.connect(sess)
            prev_to = getattr(inner, "default_timeout", None)
            if prev_to is not None:
                try:
                    inner.default_timeout = max(int(prev_to), PILOT_USB_TIMEOUT_MS)
                except Exception:
                    pass
            try:
                if self._sim_driver is None and hasattr(inner, "getId"):
                    vid, pid = inner.getId()
                    cig.verify_service_device_id(vid, pid, stop_exc=RuntimeError)

                def _body(cam) -> None:
                    guard = P.R.GUARDS[-1]
                    allowed_paths = set(P.R.PATHS) | {sony_res_wire, ver_wire, appfw_wire}
                    orig_rules = dict(guard.rules)
                    orig_rules[(P.c.PFUNC_ADJUST, 0x1001, P.R.SET_FILE_PATH)] = (
                        "SET_FILE_PATH",
                        lambda p: len(p) > 1 and p[:1] == b"\x00" and p[1:] in allowed_paths,
                    )
                    orig_rules[(P.c.PFUNC_ADJUST, 0x1001, P.R.SET_FILE2)] = (
                        "SET_FILE2",
                        lambda p: p[:3] == b"\x00\xff\x00" and p[3:] == probe_bytes and P.c.sha256(p[3:]) == probe_sha,
                    )
                    guard.rules = orig_rules
                    guard._big = len(probe_bytes) + 7
                    orig_send = P.c.ServiceGuard.send
                    allow_sony_del = [False]

                    def _preflight_send(pFunc: int, data: bytes, oData=None):
                        name = P.c.classify_service_packet(pFunc, data, guard.rules)
                        if name == "FILE_DELETE2" and guard._path_set == sony_res_wire and allow_sony_del[0]:
                            allow_sony_del[0] = False
                            return orig_send(guard, pFunc, data, oData)
                        return guard._prev_send(pFunc, data, oData)

                    guard._prev_send = guard.send
                    guard.send = _preflight_send
                    guard._device.sendSenserPacket = _preflight_send

                    id_rep = cig.verify_camera_identity(sess, cam, P.R.read, RuntimeError, tag="pilot_ap_ct6_preflight_ro")
                    if P.R.read(cam, P.R.LIB_PATH)[0]:
                        raise RuntimeError(f"{P.R.LIB_PATH.decode()} already present on camera; refusing preflight (0 writes).")
                    if P.R.read(cam, P.R.BUSY_PATH)[0]:
                        raise RuntimeError("/tmp/jbusy is present on camera; refusing preflight (0 writes).")

                    # 100 uncached read-only GET_FILE2 link-stability reads
                    probe_reads: list[tuple[bytes, int]] = []
                    for _ in range(USB_PROBE_READS):
                        ok_v, raw_v = P.R.read(cam, ver_wire)
                        probe_reads.append((raw_v if ok_v else b"", 0 if (ok_v and raw_v) else 1))

                    if P.R.read(cam, sony_res_wire)[0]:
                        allow_sony_del[0] = True
                        P.R.select(cam, sony_res_wire)
                        P.R.command(cam, P.R.FILE_DELETE2, b"\x00\xff")

                    out_meta: dict = {"library": "ct6_ro_preflight_a7c2.so", "sha256": probe_sha, "library_sent": True}
                    P.R.select(cam, P.R.LIB_PATH)
                    st, _ = P.R.command(cam, P.R.SET_FILE2, b"\x00\xff\x00" + probe_bytes)
                    P.R.remove(sess, cam, out_meta)
                    if st != P.R.ST_OK or out_meta.get("library_on_camera_after") is not False:
                        raise RuntimeError(
                            f"CT6 RO preflight probe load/remove failed (st={P.R.text(st)}, "
                            f"still_present={out_meta.get('library_on_camera_after')}; 0 NAND writes)"
                        )
                    ok_res, raw_res = P.R.read(cam, sony_res_wire)
                    if not ok_res or not raw_res:
                        raise RuntimeError("CT6 RO preflight probe returned no /tmp/Sony_Test_Result (0 NAND writes)")
                    allow_sony_del[0] = True
                    P.R.select(cam, sony_res_wire)
                    P.R.command(cam, P.R.FILE_DELETE2, b"\x00\xff")

                    parsed = parse_cli_payload(raw_res.decode("utf-8", errors="replace"), "ct6-preflight-ro")
                    if int(parsed.get("nand_writes", -1)) != 0 or int(parsed.get("cp_nand_writes", -1)) != 0:
                        raise RuntimeError(f"SAFETY VIOLATION in ct6-preflight-ro payload: {parsed!r}")
                    if int(parsed.get("usr_statfs_rc", -1)) != 0 or int(parsed.get("usr_magic_dec", 0)) != 0xEF53:
                        raise RuntimeError(
                            f"nflasha15 (/usr) statfs/ext2 magic check FAILED in CT6 preflight: {parsed!r} (0 NAND writes)"
                        )
                    if int(parsed.get("wbi_read_ok", 0)) != 1:
                        raise RuntimeError("Failed to read 512 B /dev/nflasha5 WBI2 header in CT6 preflight (0 NAND writes)")
                    wbi_hex = str(parsed.get("wbi_hex", "")).strip()
                    if len(wbi_hex) != 1024:
                        raise RuntimeError(f"Unexpected WBI2 hex length {len(wbi_hex)} != 1024 (0 NAND writes)")
                    wbi_bytes = bytes.fromhex(wbi_hex)

                    ok_afw, appfw_bytes = P.R.read(cam, appfw_wire)
                    if not ok_afw or not appfw_bytes:
                        raise RuntimeError("Read-only GET_FILE2 of ../../usr/lib/appFw.so failed (0 NAND writes)")

                    snap_box.append({
                        "identity_gate": id_rep,
                        "model": str(id_rep.get("model") or EXPECTED_MODEL),
                        "firmware": str(id_rep.get("firmware") or EXPECTED_FIRMWARE),
                        "probe_reads": probe_reads,
                        "battery_pct": int(parsed.get("battery_pct", -1)),
                        "usr_free_bytes": int(parsed.get("usr_free_bytes", -1)),
                        "wbi_bytes": wbi_bytes,
                        "appfw_bytes": appfw_bytes,
                    })

                P.R.service_session(sess, inner, _body, probe_bytes)
            finally:
                if prev_to is not None:
                    try:
                        inner.default_timeout = prev_to
                    except Exception:
                        pass

        if not snap_box:
            raise RuntimeError("CT6 read-only preflight session did not complete (0 NAND bytes written).")
        self._snap = snap_box[0]
        return self._snap

    def verify_identity_gate(self) -> dict:
        return dict(self._ensure_snapshot()["identity_gate"])

    def query_identity(self) -> dict:
        s = self._ensure_snapshot()
        return {"model": s["model"], "firmware": s["firmware"]}

    def usb_stability_probe_read(self, index: int) -> tuple[bytes, int]:
        reads = self._ensure_snapshot()["probe_reads"]
        if index < 0 or index >= len(reads):
            return b"", 1
        return reads[index]

    def read_battery_pct(self) -> int:
        pct = int(self._ensure_snapshot()["battery_pct"])
        if pct < 0 or pct > 100:
            raise RuntimeError(f"Battery telemetry invalid/unknown ({pct}) in CT6 preflight (fail-closed; 0 NAND writes)")
        return pct

    def read_usr_free_bytes(self) -> int:
        free_b = int(self._ensure_snapshot()["usr_free_bytes"])
        if free_b < 0:
            raise RuntimeError(f"Invalid /usr free-space telemetry ({free_b}) in CT6 preflight (0 NAND writes)")
        return free_b

    def read_wbi_header(self) -> bytes:
        return bytes(self._ensure_snapshot()["wbi_bytes"])

    def read_appfw_bytes(self) -> bytes:
        return bytes(self._ensure_snapshot()["appfw_bytes"])

    def verify_rollback_appfw_sha256(self, expected_size: int, allowed_shas: set[str]) -> dict:
        raise RuntimeError("SAFETY LOCK: Ct6ReadOnlyPreflightTransport is strictly read-only (--rollback requires --pilot-cli)")

    def execute_atomic_install(self, *args, **kwargs) -> dict:
        raise RuntimeError("SAFETY LOCK: Ct6ReadOnlyPreflightTransport is strictly read-only (--install requires --pilot-cli; 0 NAND writes)")

    def execute_atomic_rollback(self, *args, **kwargs) -> dict:
        raise RuntimeError("SAFETY LOCK: Ct6ReadOnlyPreflightTransport is strictly read-only (--rollback requires --pilot-cli; 0 NAND writes)")


def run_live_ct6_ram_rehearsal(rehearse_dso: Path, *, _sim_driver=None) -> dict:
    """Execute 0-NAND pilot_rehearse_a7c2.so in camera RAM over CT6 USB Service Mode."""
    rehearse_bytes = validate_aarch64_elf64_file(rehearse_dso, "RAM rehearsal DSO (--rehearse-dso)")
    rehearse_sha = sha256_bytes(rehearse_bytes)
    cig = _import_camera_identity_gate()
    ct6_dir = _find_ct6_dir()
    if str(ct6_dir) not in sys.path:
        sys.path.insert(0, str(ct6_dir))
    import c2_level_run as P  # type: ignore
    import ct1_stage2_service as service  # type: ignore

    P.install()
    P.c.use_pmca()
    cig.install_identity_gate(P.R, P.c, service, service_required=(_sim_driver is None))
    if _sim_driver is None:
        msc, senser = service.libusb_devices()
        if len(msc) + len(senser) != 1:
            raise RuntimeError(
                f"REHEARSE REFUSED (ambiguous Sony USB device count: {len(msc)} MSC + {len(senser)} Service): 0 NAND bytes written."
            )
        if len(msc) == 1:
            cig.verify_msc_device_id(getattr(msc[0], "idVendor", None), getattr(msc[0], "idProduct", None), stop_exc=RuntimeError)
        else:
            cig.verify_service_device_id(getattr(senser[0], "idVendor", None), getattr(senser[0], "idProduct", None), stop_exc=RuntimeError)

    sony_res_wire = b"../../tmp/Sony_Test_Result"
    out_box: list[dict] = []
    stop_box: list[str] = []
    sess_cls = getattr(P.c, "JiritsuSession", P.c.Session)
    with sess_cls("pilot_ap_rehearse_ram_0nand", write=(_sim_driver is None), test="CT6") as sess:
        inner = _sim_driver if _sim_driver is not None else service.connect(sess)
        prev_to = getattr(inner, "default_timeout", None)
        if prev_to is not None:
            try:
                inner.default_timeout = max(int(prev_to), PILOT_USB_TIMEOUT_MS)
            except Exception:
                pass
        try:
            if _sim_driver is None and hasattr(inner, "getId"):
                vid, pid = inner.getId()
                cig.verify_service_device_id(vid, pid, stop_exc=RuntimeError)

            def _body(cam) -> None:
                # Allow reading & cleaning /tmp/Sony_Test_Result in addition to standard CT6 paths.
                guard = P.R.GUARDS[-1]
                allowed_paths = set(P.R.PATHS) | {sony_res_wire}
                orig_rules = dict(guard.rules)
                orig_rules[(P.c.PFUNC_ADJUST, 0x1001, P.R.SET_FILE_PATH)] = (
                    "SET_FILE_PATH",
                    lambda p: len(p) > 1 and p[:1] == b"\x00" and p[1:] in allowed_paths,
                )
                orig_rules[(P.c.PFUNC_ADJUST, 0x1001, P.R.SET_FILE2)] = (
                    "SET_FILE2",
                    lambda p: p[:3] == b"\x00\xff\x00" and p[3:] == rehearse_bytes and P.c.sha256(p[3:]) == rehearse_sha,
                )
                guard.rules = orig_rules
                guard._big = len(rehearse_bytes) + 7
                orig_send = P.c.ServiceGuard.send
                allow_sony_del = [False]

                def _rehearse_send(pFunc: int, data: bytes, oData=None):
                    name = P.c.classify_service_packet(pFunc, data, guard.rules)
                    if name == "FILE_DELETE2" and guard._path_set == sony_res_wire and allow_sony_del[0]:
                        allow_sony_del[0] = False
                        return orig_send(guard, pFunc, data, oData)
                    return guard._prev_send(pFunc, data, oData)

                guard._prev_send = guard.send
                guard.send = _rehearse_send
                guard._device.sendSenserPacket = _rehearse_send

                id_rep = cig.verify_camera_identity(sess, cam, P.R.read, RuntimeError, tag="pilot_ap_rehearse_ram")
                if P.R.read(cam, P.R.LIB_PATH)[0]:
                    raise RuntimeError(
                        f"{P.R.LIB_PATH.decode()} is already present on camera; refusing rehearsal (0 writes)."
                    )
                if P.R.read(cam, P.R.BUSY_PATH)[0]:
                    raise RuntimeError("/tmp/jbusy is present on camera; refusing rehearsal (0 writes).")
                if P.R.read(cam, sony_res_wire)[0]:
                    allow_sony_del[0] = True
                    P.R.select(cam, sony_res_wire)
                    P.R.command(cam, P.R.FILE_DELETE2, b"\x00\xff")

                out_meta: dict = {"library": rehearse_dso.name, "sha256": rehearse_sha, "library_sent": True}
                P.R.select(cam, P.R.LIB_PATH)
                st, _ = P.R.command(cam, P.R.SET_FILE2, b"\x00\xff\x00" + rehearse_bytes)
                P.R.remove(sess, cam, out_meta)
                if st != P.R.ST_OK or out_meta.get("library_on_camera_after") is not False:
                    raise RuntimeError(
                        f"RAM rehearsal helper load/remove failed (st={P.R.text(st)}, "
                        f"still_present={out_meta.get('library_on_camera_after')}; 0 NAND writes)"
                    )
                ok_res, raw_res = P.R.read(cam, sony_res_wire)
                if not ok_res or not raw_res:
                    raise RuntimeError("RAM rehearsal helper returned no /tmp/Sony_Test_Result (0 NAND writes)")
                allow_sony_del[0] = True
                P.R.select(cam, sony_res_wire)
                P.R.command(cam, P.R.FILE_DELETE2, b"\x00\xff")
                parsed = parse_cli_payload(raw_res.decode("utf-8", errors="replace"), "rehearse-ram")
                if int(parsed.get("nand_writes", -1)) != 0 or int(parsed.get("cp_nand_writes", -1)) != 0:
                    raise RuntimeError(f"SAFETY VIOLATION in rehearse-ram payload: {parsed!r}")
                out_box.append({
                    "rehearse_ok": True,
                    "mode": "rehearse-ram",
                    "nand_writes": 0,
                    "cp_nand_writes": 0,
                    "rehearse_dso_sha256": rehearse_sha,
                    "identity_gate_verified": bool(id_rep.get("verified")),
                    "telemetry": parsed,
                })

            P.R.service_session(sess, inner, _body, rehearse_bytes)
        except P.c.StopTest as exc:
            stop_box.append(str(exc))
            raise
        finally:
            if prev_to is not None:
                try:
                    inner.default_timeout = prev_to
                except Exception:
                    pass
    if stop_box or not out_box:
        raise RuntimeError(f"RAM rehearsal did not complete: {stop_box[0] if stop_box else 'no telemetry returned'}")
    return out_box[0]

def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Aerospace Zero-Brick AP-Only Pilot Flasher & Stock Rollback CLI (0 CP NAND writes)."
    )
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--preflight-only", action="store_true", help="100% read-only preflight + verified host backup (0 NAND writes)")
    mode.add_argument("--rehearse-ram", action="store_true", help="Zero-NAND RAM rehearsal: verifies SD /pilot/ tree, .boot_guard & live TRASH/C2 safe-mode key (0 NAND writes)")
    mode.add_argument("--install", action="store_true", help="One-time AP-only install (requires verified host backup + --yes)")
    mode.add_argument("--rollback", action="store_true", help="1-click verified stock rollback from host backup (requires --yes)")

    ap.add_argument("--map", type=Path, default=ROOT / "targets" / "a7c2" / "patch.ap-only.json", help="Strict AP-only patch map")
    ap.add_argument("--writer", type=Path, default=None, help="Built aerospace pilot_ap_flash_a7c2.so writer DSO")
    ap.add_argument("--rehearse-dso", type=Path, default=None, help="Built 0-NAND pilot_rehearse_a7c2.so rehearsal DSO")
    ap.add_argument("--pilot-dso", type=Path, default=ROOT / "dist" / "a7c2-pilot-ap-pkg" / "pilot_a7c2.so", help="Built pilot_a7c2.so")
    ap.add_argument("--sd-dir", type=Path, default=None, help="Optional staged SD card root directory to verify during --rehearse-ram")
    ap.add_argument("--backup-dir", type=Path, default=None, help="Host PC backup directory for stock appFw.so & WBI2 header (required for preflight/install/rollback)")
    ap.add_argument(
        "--strategy",
        choices=("atomic-swap", "2stage-barrier"),
        default="atomic-swap",
        help="atomic-swap requires >= 120 MiB free on nflasha15; 2stage-barrier works on stock 58.50 MiB Ver. 2.01 nflasha15",
    )
    ap.add_argument("--mock-camera-dir", type=Path, default=None, help="Offline mock camera directory (0 USB access)")
    ap.add_argument("--pilot-cli", type=Path, default=None, help="Path to aerospace-compatible Pilot USB CLI (tools/pilot.py)")
    ap.add_argument(
        "--transport",
        choices=("auto", "pilot-cli", "ct6"),
        default="auto",
        help="USB transport: auto (default: CT6 read-only for preflight/rehearse, pilot-cli for NAND writes), pilot-cli, or ct6 (strictly 0-NAND read-only)",
    )
    ap.add_argument("--transport-root", type=Path, default=None, help="Optional upstream Pilot patch/ transport root")
    ap.add_argument("--yes", action="store_true", help="Explicit confirmation required for --install or --rollback")
    ap.add_argument("--json", action="store_true", help="Print machine-readable JSON summary")

    # Fault-injection options strictly for offline --mock-camera-dir testing
    ap.add_argument("--sim-usb-retry-at", type=int, default=-1, help=argparse.SUPPRESS)
    ap.add_argument("--sim-corrupt-readback", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--sim-mid-write-power-loss", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--allow-synthetic-fixture", action="store_true", help=argparse.SUPPRESS)

    args = ap.parse_args(argv)
    cfg = load_and_audit_ap_map(args.map)

    if not args.rehearse_ram and args.backup_dir is None:
        print("FAIL: --backup-dir is required for --preflight-only, --install, and --rollback.", file=sys.stderr)
        return 2

    if args.mock_camera_dir is not None and args.transport != "auto":
        print(
            f"FAIL: --mock-camera-dir cannot be combined with explicit --transport {args.transport}.",
            file=sys.stderr,
        )
        return 2

    if args.transport == "pilot-cli" and args.pilot_cli is None:
        print("FAIL: --transport pilot-cli requires --pilot-cli <path/to/pilot.py>.", file=sys.stderr)
        return 2

    if args.transport == "ct6" and args.pilot_cli is not None:
        print("FAIL: --transport ct6 cannot be combined with --pilot-cli.", file=sys.stderr)
        return 2

    use_ct6_ro = (
        args.mock_camera_dir is None
        and args.pilot_cli is None
        and args.transport in ("auto", "ct6")
    )
    if (args.install or args.rollback) and (args.transport == "ct6" or use_ct6_ro):
        print(
            "FAIL: CT6 transport is strictly 100% read-only (0 NAND writes). For --install or --rollback on real "
            "Sony ILCE-7CM2 Ver. 2.01 hardware, pass --pilot-cli <path/to/pilot.py> "
            "--writer <path/to/pilot_ap_flash_a7c2.so> (or --mock-camera-dir <dir> for offline simulation).",
            file=sys.stderr,
        )
        return 2

    if args.allow_synthetic_fixture and (args.pilot_cli is not None or args.mock_camera_dir is None):
        print(
            "FAIL: --allow-synthetic-fixture is strictly restricted to offline --mock-camera-dir simulation "
            "and cannot be combined with --pilot-cli.",
            file=sys.stderr,
        )
        return 2

    if (args.install or args.rollback) and not args.yes:
        print("FAIL: --yes is required before unlocking any NAND write phase.", file=sys.stderr)
        return 2

    expected_size = int(cfg["target"]["binary_size"])
    expected_stock_sha = str(cfg["target"]["binary_sha256"])
    expected_patched_sha = str(cfg["target"]["patched_binary_sha256"])
    if not args.allow_synthetic_fixture:
        if expected_size != STOCK_APPFW_SIZE or expected_stock_sha != STOCK_APPFW_SHA256:
            print("FAIL: Refusing non-canonical Ver. 2.01 patch map without --allow-synthetic-fixture", file=sys.stderr)
            return 1

    transport: CameraTransport | None = None
    try:
        if args.rehearse_ram and args.mock_camera_dir is None and args.pilot_cli is None:
            sd_check = verify_staged_sd_tree_offline(args.sd_dir) if args.sd_dir is not None else None
            rehearse_dso = resolve_rehearse_path(args.rehearse_dso, args.pilot_dso)
            report = run_live_ct6_ram_rehearsal(rehearse_dso)
            if sd_check is not None:
                report["host_sd_verification"] = sd_check
            if args.json:
                print(json.dumps(report, indent=2))
            else:
                print("PASS: pilot_ap_flasher [REHEARSE-RAM (0 NAND WRITES)]")
            return 0

        if args.mock_camera_dir is not None:
            transport = MockCameraTransport(
                args.mock_camera_dir,
                sim_usb_retry_at=args.sim_usb_retry_at,
                sim_corrupt_readback=args.sim_corrupt_readback,
                sim_mid_write_power_loss=args.sim_mid_write_power_loss,
                allow_synthetic_fixture=bool(args.allow_synthetic_fixture),
            )
        elif use_ct6_ro and args.preflight_only:
            if args.allow_synthetic_fixture:
                print("FAIL: --allow-synthetic-fixture is forbidden on live CT6 hardware transport.", file=sys.stderr)
                return 2
            transport = Ct6ReadOnlyPreflightTransport()
        else:
            assert args.pilot_cli is not None
            assert args.backup_dir is not None or args.rehearse_ram
            writer_path = resolve_writer_path(args.writer, args.pilot_dso)
            transport = PilotCliTransport(
                pilot_cli=args.pilot_cli,
                map_path=args.map,
                writer_path=writer_path,
                pilot_dso_path=args.pilot_dso,
                backup_dir=args.backup_dir or (ROOT / "build" / "rehearse_state"),
                strategy=args.strategy,
                transport_root=args.transport_root,
            )

        if args.rehearse_ram:
            rehearse_dso = resolve_rehearse_path(args.rehearse_dso, args.pilot_dso)
            rehearse_bytes = validate_aarch64_elf64_file(rehearse_dso, "RAM rehearsal DSO (--rehearse-dso)")
            identity_gate = transport.verify_identity_gate()
            ident = transport.query_identity()
            if ident.get("model") != EXPECTED_MODEL or ident.get("firmware") != EXPECTED_FIRMWARE:
                raise RuntimeError(
                    f"Rehearsal aborted: model/firmware mismatch ({ident.get('model')} Ver. {ident.get('firmware')})"
                )
            usb_probe = run_usb_stability_probe(transport)
            battery_pct = transport.read_battery_pct()
            if battery_pct < MIN_BATTERY_PCT:
                raise RuntimeError(
                    f"Battery too low for rehearsal: {battery_pct}% < {MIN_BATTERY_PCT}% (0 NAND bytes written)"
                )
            sd_target = args.sd_dir
            if sd_target is None and args.mock_camera_dir is not None and (args.mock_camera_dir / "sd_card").is_dir():
                sd_target = args.mock_camera_dir / "sd_card"
            if sd_target is None:
                raise RuntimeError("Offline/CLI --rehearse-ram requires --sd-dir <staged_sd_root> (0 NAND writes)")
            sd_rep = verify_staged_sd_tree_offline(sd_target)
            assert transport.nand_writes == 0, "BUG: --rehearse-ram must perform 0 NAND writes!"
            report = {
                "rehearse_ok": True,
                "mode": "rehearse-ram",
                "nand_writes": 0,
                "cp_nand_writes": 0,
                "rehearse_dso_sha256": sha256_bytes(rehearse_bytes),
                "identity_gate_verified": bool(identity_gate.get("verified")),
                "usb_probe": usb_probe,
                "battery_pct": battery_pct,
                "sd_verification": sd_rep,
            }
        elif args.preflight_only:
            report = run_preflight_gate(
                transport,
                cfg,
                strategy=args.strategy,
                expected_size=expected_size,
                expected_stock_sha=expected_stock_sha,
                backup_dir=args.backup_dir,
                save_backup=True,
            )
            assert transport.nand_writes == 0, "BUG: preflight_only must perform 0 NAND writes!"
        elif args.install:
            # 1. Verify host backup exists & matches stock SHA-256 BEFORE unlocking any write!
            stock_appfw, _stock_wbi, _bm = verify_existing_host_backup(
                args.backup_dir, expected_size, expected_stock_sha
            )
            # 2. Re-run full read-only preflight gate (identity, 100-read USB probe, battery >= 60%, ENOSPC, stock state)
            pre = run_preflight_gate(
                transport,
                cfg,
                strategy=args.strategy,
                expected_size=expected_size,
                expected_stock_sha=expected_stock_sha,
                backup_dir=args.backup_dir,
                save_backup=False,
            )
            # 3. Verify pilot_a7c2.so ELF64 AArch64 + compute target patched appFw.so SHA-256
            pilot_bytes = validate_aarch64_elf64_file(args.pilot_dso, "pilot DSO (--pilot-dso)")
            pilot_sha = sha256_bytes(pilot_bytes)
            patched_appfw = apply_patch_windows_in_memory(stock_appfw, cfg)
            if sha256_bytes(patched_appfw) != expected_patched_sha:
                raise RuntimeError("Computed patched appFw.so SHA-256 disagrees with pinned map!")
            res = transport.execute_atomic_install(
                pilot_bytes, patched_appfw, pilot_sha, expected_patched_sha, args.strategy
            )
            report = {"install_ok": True, "preflight": pre, "result": res}
        else:
            # --rollback: 1-click verified stock restore (appFw.so + purge pilot.so + restore 512 B WBI2)
            stock_appfw, stock_wbi, _bm = verify_existing_host_backup(
                args.backup_dir, expected_size, expected_stock_sha
            )
            identity_gate = transport.verify_identity_gate()
            ident = transport.query_identity()
            if ident.get("model") != EXPECTED_MODEL or ident.get("firmware") != EXPECTED_FIRMWARE:
                raise RuntimeError("Rollback aborted: model/firmware mismatch")
            usb_probe = run_usb_stability_probe(transport)
            battery_pct = transport.read_battery_pct()
            if battery_pct < MIN_BATTERY_PCT:
                raise RuntimeError(f"Rollback aborted: battery {battery_pct}% < {MIN_BATTERY_PCT}%")
            on_dev_appfw = transport.verify_rollback_appfw_sha256(
                expected_size, {expected_stock_sha.lower(), expected_patched_sha.lower()}
            )
            res = transport.execute_atomic_rollback(
                stock_appfw, stock_wbi, expected_stock_sha, args.strategy
            )
            report = {
                "rollback_ok": True,
                "identity_gate_verified": bool(identity_gate.get("verified")),
                "on_device_appfw_preflight": on_dev_appfw,
                "usb_probe": usb_probe,
                "battery_pct": battery_pct,
                "result": res,
            }

        if args.json:
            print(json.dumps(report, indent=2))
        else:
            mode_lbl = (
                "REHEARSE-RAM (0 NAND WRITES)"
                if args.rehearse_ram
                else ("PREFLIGHT-ONLY (0 NAND WRITES)" if args.preflight_only else ("INSTALL" if args.install else "ROLLBACK"))
            )
            print(f"PASS: pilot_ap_flasher [{mode_lbl}]")
        return 0
    except Exception as exc:
        nw = transport.nand_writes if transport is not None else 0
        if args.json:
            print(json.dumps({"ok": False, "error": str(exc), "nand_writes": nw}, indent=2))
        else:
            print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
