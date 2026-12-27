#!/usr/bin/env python3
"""Mandatory read-only ILCE-7CM2 Ver. 2.01 identity gate and two-pass recovery verifier.

Enforces two safety boundaries before ANY service-flash staging (/tmp/jiritsu/libJit.so),
RAM application, or post-interruption cleanup (FILE_DELETE2 on libJit.so or result file):

  1. Pre-switch MSC USB gate:
       Requires exact Sony ILCE-7CM2 Mass Storage VID:PID (0x054C:0x0E8A) before issuing
       START_SENSER, rejecting other Sony cameras (e.g. A7 IV 0x0DF3, a7CR 0x0E8B,
       a6700 0x0E7B, FX3 0x0D9A) before entering service mode.

  2. Pre-staging & pre-cleanup Service Mode identity gate (100% read-only GET_FILE2):
       Because /usr/share/pmbp/DeviceInfo.xml is byte-identical across models (e.g. A7 IV
       6.02 and a7C II 2.01), known_answer() alone cannot distinguish camera models or
       installed firmware builds. Before ANY SET_FILE2 staging or FILE_DELETE2 cleanup
       (body_run, body_clear_result, body_remove_only), this gate reads and verifies five
       read-only files across all three Ver. 2.01 firmware partitions (zero PII, zero writes):
         - ../../usr/share/pmbp/DeviceInfo.xml          (nflasha15:/usr, 517 B)
         - ../../version.txt                            (nflasha7:/,     19 B, "32014_05.2025101101")
         - ../../root/chassis                           (nflasha7:/,     18 B, "CXD90057+CXD90058")
         - ../../usr/share/app/LayoutMaster_Menu.uxc    (nflasha15:/usr, 3636 B)
         - ../../cp/DmmCfg.bin                          (nflasha8:/cp,   43508 B)
       Any missing, unreadable, truncated, or mismatched file stops immediately with
       zero SET_FILE2 and zero FILE_DELETE2 packets sent.

  3. Two-pass recovery verification (for verified stock Put-Back):
       Captures and compares full camera identity + helper absence (/tmp/jiritsu/libJit.so)
       immediately BEFORE and AFTER each of TWO independent recovery readings, alongside
       fresh stock readback verification, so any mid-session change in model, firmware build,
       or helper state forces "unverified" rather than "restored".

Clean-room policy: stores ONLY expected byte lengths, SHA-256 digests, and short ASCII
platform stamps — zero Sony binary payloads are bundled.
"""

from __future__ import annotations

import hashlib
import os
import posixpath
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable, Iterable, Sequence

EXPECTED_MODEL = "ILCE-7CM2"
EXPECTED_FIRMWARE = "2.01"
EXPECTED_BUILD_ID = "32014_05.2025101101"
EXPECTED_CHASSIS = "CXD90057+CXD90058"

EXPECTED_MSC_VID = 0x054C
EXPECTED_MSC_PID = 0x0E8A
EXPECTED_SERVICE_VID = 0x054C
EXPECTED_SERVICE_PIDS = (0x0336,)

# Verified recovery status wire tokens parsed by Studio Hub
RECOVERY_TOKEN_RESTORED = "RECOVERY_VERIFIED: RESTORED"
RECOVERY_TOKEN_UNVERIFIED = "RECOVERY_STATUS: UNVERIFIED"


@dataclass(frozen=True)
class IdentityProbe:
    """One read-only GET_FILE2 check verifying exact ILCE-7CM2 Ver. 2.01 partition content."""

    name: str
    wire_path: bytes
    expected_len: int
    expected_sha256: str
    partition: str
    unpacked_rel: str
    expected_ascii: str | None = None


# Exact Ver. 2.01 ILCE-7CM2 fingerprints across nflasha7 (/), nflasha15 (/usr), and nflasha8 (/cp).
# Identical across every regional body (UC2/E38/J1/KR2/CN1/etc.); regional differences live only in BK4.
IDENTITY_PROBES: tuple[IdentityProbe, ...] = (
    IdentityProbe(
        name="DeviceInfo.xml",
        wire_path=b"../../usr/share/pmbp/DeviceInfo.xml",
        expected_len=517,
        expected_sha256="e44713178fad970870ead845c93abdfcf150c418de11b306da91f2d09d67c1b7",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/share/pmbp/DeviceInfo.xml",
    ),
    IdentityProbe(
        name="version.txt",
        wire_path=b"../../version.txt",
        expected_len=19,
        expected_sha256="78f5c0e07e722e356a744b12f439fb492daa286409f49d471a5ebf7fdbb196c7",
        partition="nflasha7:/",
        unpacked_rel="0700_part_image/dev/nflasha7_unpacked/version.txt",
        expected_ascii=EXPECTED_BUILD_ID,
    ),
    IdentityProbe(
        name="chassis",
        wire_path=b"../../root/chassis",
        expected_len=18,
        expected_sha256="7880368a5b3a8efe7e19337e225fc1248dca9e8f1f96eb111823eb66588417e1",
        partition="nflasha7:/",
        unpacked_rel="0700_part_image/dev/nflasha7_unpacked/root/chassis",
        expected_ascii=EXPECTED_CHASSIS,
    ),
    IdentityProbe(
        name="LayoutMaster_Menu.uxc",
        wire_path=b"../../usr/share/app/LayoutMaster_Menu.uxc",
        expected_len=3636,
        expected_sha256="281ea2348ba605ceb4807c013382b0c408155b31316fdad36e8e229b8a35ed44",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/share/app/LayoutMaster_Menu.uxc",
    ),
    IdentityProbe(
        name="DmmCfg.bin",
        wire_path=b"../../cp/DmmCfg.bin",
        expected_len=43508,
        expected_sha256="d3466cee62fd86d927236a2c6c37dd633f76cdc181b4ad07a9863696aab76660",
        partition="nflasha8:/cp",
        unpacked_rel="0700_part_image/dev/nflasha8_unpacked/DmmCfg.bin",
    ),
)

IDENTITY_WIRE_PATHS: tuple[bytes, ...] = tuple(p.wire_path for p in IDENTITY_PROBES)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def verify_msc_device_id(vid: int | None, pid: int | None, stop_exc: type[Exception] = RuntimeError) -> None:
    """Strictly require Sony ILCE-7CM2 Mass Storage USB VID:PID (054C:0E8A) before START_SENSER."""
    if vid is None or pid is None:
        raise stop_exc(
            "IDENTITY REFUSED (unreadable USB VID:PID in Mass Storage mode; expected 054C:0E8A for "
            f"{EXPECTED_MODEL}): stopped before service-mode switch; nothing was staged or written."
        )
    if int(vid) != EXPECTED_MSC_VID or int(pid) != EXPECTED_MSC_PID:
        raise stop_exc(
            f"IDENTITY REFUSED (USB Mass Storage device is {int(vid):04x}:{int(pid):04x}, expected "
            f"{EXPECTED_MSC_VID:04x}:{EXPECTED_MSC_PID:04x} for {EXPECTED_MODEL} Ver. {EXPECTED_FIRMWARE}): "
            "stopped before service-mode switch; nothing was staged or written."
        )


def verify_service_device_id(vid: int | None, pid: int | None, stop_exc: type[Exception] = RuntimeError) -> None:
    """Strictly require Sony ILCE-7CM2 Service Mode USB VID:PID (054C:0336)."""
    if vid is None or pid is None:
        raise stop_exc(
            "IDENTITY REFUSED (unreadable USB VID:PID in Service Mode; expected 054C:0336 for "
            f"{EXPECTED_MODEL}): stopped before staging, apply, or cleanup."
        )
    if int(vid) != EXPECTED_SERVICE_VID or int(pid) not in EXPECTED_SERVICE_PIDS:
        raise stop_exc(
            f"IDENTITY REFUSED (USB Service device is {int(vid):04x}:{int(pid):04x}, expected "
            f"054C:0336 for {EXPECTED_MODEL}): stopped before staging, apply, or cleanup."
        )


def verify_camera_identity(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    stop_exc: type[Exception],
    *,
    probes: Sequence[IdentityProbe] = IDENTITY_PROBES,
    tag: str = "pre_stage",
    collect_all: bool = False,
) -> dict[str, Any]:
    """Read-only exact ILCE-7CM2 Ver. 2.01 build check across all firmware partitions.

    Raises `stop_exc` on ANY missing, unreadable, short/corrupt, or mismatched file
    BEFORE any SET_FILE2 staging or FILE_DELETE2 cleanup can execute.
    """
    if not probes:
        raise stop_exc("IDENTITY REFUSED (empty identity probe table): nothing was staged, written, or deleted.")

    records: list[dict[str, Any]] = []
    failures: list[str] = []
    seen_build = ""
    seen_chassis = ""

    for probe in probes:
        try:
            there, data = read_fn(camera, probe.wire_path)
        except stop_exc:
            raise
        except Exception as exc:
            msg = (
                f"IDENTITY REFUSED ({tag}: unreadable {probe.name} [{probe.partition}] — "
                f"{type(exc).__name__}: {exc}): nothing was staged, written, or deleted."
            )
            if not collect_all:
                raise stop_exc(msg) from exc
            failures.append(msg)
            records.append({"name": probe.name, "partition": probe.partition, "bytes": 0, "sha256": "", "ok": False, "detail": f"error: {type(exc).__name__}"})
            continue

        if not there or not isinstance(data, (bytes, bytearray)) or len(data) == 0:
            msg = (
                f"IDENTITY REFUSED ({tag}: {probe.name} [{probe.partition}] missing or unreadable on camera; "
                f"expected {EXPECTED_MODEL} Ver. {EXPECTED_FIRMWARE} build {EXPECTED_BUILD_ID}): "
                "nothing was staged, written, or deleted."
            )
            if not collect_all:
                raise stop_exc(msg)
            failures.append(msg)
            records.append({"name": probe.name, "partition": probe.partition, "bytes": 0, "sha256": "", "ok": False, "detail": "missing"})
            continue

        raw = bytes(data)
        got_sha = _sha256(raw)
        preview = raw[:48].decode("ascii", "replace").strip() if probe.expected_ascii is not None else None
        if len(raw) != probe.expected_len or got_sha != probe.expected_sha256:
            extra = f", got text={preview!r} vs expected={probe.expected_ascii!r}" if preview is not None else ""
            msg = (
                f"IDENTITY REFUSED ({tag}: {probe.name} [{probe.partition}] mismatch — "
                f"got {len(raw)} B sha256={got_sha[:16]}..., expected {probe.expected_len} B "
                f"sha256={probe.expected_sha256[:16]}...{extra}; target is {EXPECTED_MODEL} "
                f"Ver. {EXPECTED_FIRMWARE} build {EXPECTED_BUILD_ID}): "
                "nothing was staged, written, or deleted."
            )
            if not collect_all:
                raise stop_exc(msg)
            failures.append(msg)
            records.append({
                "name": probe.name, "partition": probe.partition, "bytes": len(raw),
                "sha256": got_sha, "ok": False, "text": preview,
            })
            continue

        if probe.expected_ascii is not None:
            txt = raw.decode("ascii", "replace").strip()
            if txt != probe.expected_ascii:
                msg = (
                    f"IDENTITY REFUSED ({tag}: {probe.name} text {txt!r} != {probe.expected_ascii!r}): "
                    "nothing was staged, written, or deleted."
                )
                if not collect_all:
                    raise stop_exc(msg)
                failures.append(msg)
                records.append({
                    "name": probe.name, "partition": probe.partition, "bytes": len(raw),
                    "sha256": got_sha, "ok": False, "text": txt,
                })
                continue
            if probe.name == "version.txt":
                seen_build = txt
            elif probe.name == "chassis":
                seen_chassis = txt

        records.append({
            "name": probe.name,
            "partition": probe.partition,
            "bytes": len(raw),
            "sha256": got_sha,
            "ok": True,
            "text": preview,
        })

    if failures:
        if session is not None and hasattr(session, "say"):
            session.say(f"Identity probe diagnostic summary ({tag}, 0 writes, 0 PII):")
            for rec in records:
                st_s = "MATCH   " if rec["ok"] else "MISMATCH"
                txt_s = f" text={rec['text']!r}" if rec.get("text") is not None else ""
                sha_s = rec["sha256"][:16] + "..." if rec["sha256"] else rec.get("detail", "none")
                session.say(f"  [{st_s}] {rec['name']:22s} ({rec['partition']:14s}) {rec['bytes']:6d} B sha256={sha_s}{txt_s}")
        raise stop_exc(failures[0])

    summary = {
        "verified": True,
        "tag": tag,
        "model": EXPECTED_MODEL,
        "firmware": EXPECTED_FIRMWARE,
        "build_id": seen_build or EXPECTED_BUILD_ID,
        "chassis": seen_chassis or EXPECTED_CHASSIS,
        "probes": records,
    }
    if session is not None:
        if hasattr(session, "results") and isinstance(session.results, dict):
            session.results["identity_gate"] = summary
        if hasattr(session, "say"):
            session.say(
                f"Identity gate PASS ({tag}): {EXPECTED_MODEL} Ver. {EXPECTED_FIRMWARE} "
                f"build={summary['build_id']} chassis={summary['chassis']} "
                f"({len(records)}/{len(records)} partition fingerprints matched, 0 writes)"
            )
    return summary


def capture_recovery_state(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    lib_path: bytes,
    stop_exc: type[Exception],
    *,
    probes: Sequence[IdentityProbe] = IDENTITY_PROBES,
    tag: str = "recovery_state",
) -> dict[str, Any]:
    """Capture exact identity fingerprint + helper presence immediately before/after a recovery reading."""
    ident = verify_camera_identity(session, camera, read_fn, stop_exc, probes=probes, tag=tag)
    try:
        lib_present, lib_data = read_fn(camera, lib_path)
    except stop_exc:
        raise
    except Exception as exc:
        raise stop_exc(
            f"RECOVERY STATE UNREADABLE ({tag}: failed to check {lib_path.decode('ascii', 'replace')} — "
            f"{type(exc).__name__}: {exc})"
        ) from exc

    lib_sha = _sha256(bytes(lib_data)) if (lib_present and lib_data) else None
    return {
        "tag": tag,
        "model": ident["model"],
        "firmware": ident["firmware"],
        "build_id": ident["build_id"],
        "chassis": ident["chassis"],
        "probe_digests": {p["name"]: p["sha256"] for p in ident["probes"]},
        "helper_present": bool(lib_present),
        "helper_sha256": lib_sha,
    }


def _states_match(a: dict[str, Any], b: dict[str, Any]) -> bool:
    keys = ("model", "firmware", "build_id", "chassis", "probe_digests", "helper_present", "helper_sha256")
    return all(a.get(k) == b.get(k) for k in keys)


def verify_two_pass_recovery(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    lib_path: bytes,
    stock_readback_fn: Callable[[int], tuple[bool, str]],
    stop_exc: type[Exception],
    *,
    applied_session_matched: bool,
    all_putback_steps_ok: bool,
    probes: Sequence[IdentityProbe] = IDENTITY_PROBES,
) -> dict[str, Any]:
    """Reserve 'restored' strictly for fresh two-pass stock readback, confirmed helper absence,
    stable identity before/after each reading, and exact match to the applied session.

    `stock_readback_fn(pass_index)` (pass_index in {1, 2}) must execute a fresh read-only stock
    verification and return `(ok: bool, detail: str)` without leaving `/tmp/jiritsu/libJit.so` behind.
    """
    result: dict[str, Any] = {
        "status": "unverified",
        "verified": False,
        "applied_session_matched": bool(applied_session_matched),
        "all_putback_steps_ok": bool(all_putback_steps_ok),
        "helper_absent": False,
        "identity_stable": False,
        "stock_readback_ok": False,
        "readings": [],
        "reason": "",
    }

    if not all_putback_steps_ok:
        result["reason"] = "one or more reverse put-back steps did not complete cleanly"
        return result

    if not applied_session_matched:
        result["reason"] = "no matching original applied-session manifest (last_applied_suite.json)"
        return result

    snapshots: list[dict[str, Any]] = []
    try:
        for pass_idx in (1, 2):
            pre = capture_recovery_state(
                session, camera, read_fn, lib_path, stop_exc,
                probes=probes, tag=f"recovery_r{pass_idx}_pre",
            )
            if pre["helper_present"]:
                result["reason"] = f"helper /tmp/jiritsu/libJit.so still present before recovery reading {pass_idx}"
                return result
            if snapshots and not _states_match(snapshots[-1], pre):
                result["reason"] = f"camera state drifted between recovery reading {pass_idx - 1} and reading {pass_idx}"
                return result

            ok_rb, detail_rb = stock_readback_fn(pass_idx)

            post = capture_recovery_state(
                session, camera, read_fn, lib_path, stop_exc,
                probes=probes, tag=f"recovery_r{pass_idx}_post",
            )
            if post["helper_present"]:
                result["reason"] = f"helper /tmp/jiritsu/libJit.so present after recovery reading {pass_idx}"
                return result
            if not _states_match(pre, post):
                result["reason"] = f"camera identity or helper state changed during recovery reading {pass_idx}"
                return result

            result["readings"].append({
                "pass": pass_idx,
                "stock_readback_ok": bool(ok_rb),
                "detail": str(detail_rb),
                "pre_post_equal": True,
                "helper_absent": True,
            })
            snapshots.append(post)
            if not ok_rb:
                result["reason"] = f"fresh stock readback {pass_idx} did not confirm stock: {detail_rb}"
                return result
    except Exception as exc:
        result["reason"] = f"recovery verification halted: {exc}"
        return result

    result["helper_absent"] = True
    result["identity_stable"] = True
    result["stock_readback_ok"] = True
    result["verified"] = True
    result["status"] = "restored"
    result["reason"] = (
        "verified fresh two-pass stock readback, stable ILCE-7CM2 2.01 identity before/after "
        "both readings, confirmed /tmp/jiritsu/libJit.so absence, and exact session match"
    )
    if session is not None and hasattr(session, "results") and isinstance(session.results, dict):
        session.results["recovery_verification"] = result
    return result


def _find_unpacked_root() -> Path | None:
    """Locate local unpacked_201 firmware directory (for offline --selftest simulation only)."""
    env_u = os.environ.get("A7CII_UNPACKED_DIR", "").strip()
    cands: list[Path] = []
    if env_u:
        cands.append(Path(env_u))
    env_m = os.environ.get("A7CII_MOD_ROOT", "").strip()
    if env_m:
        cands.append(Path(env_m) / "unpacked_201")
    repo_root = Path(__file__).resolve().parent.parent
    cands.extend([
        repo_root / "unpacked_201",
        repo_root.parent / "unpacked_201",
    ])
    for cand in cands:
        if (cand / "firmware.tar_unpacked").is_dir():
            return cand / "firmware.tar_unpacked"
        if (cand / "0700_part_image").is_dir():
            return cand
    return None


def _wire_to_sim_fs_key(wire_path: bytes) -> str:
    """Convert wire SET_FILE_PATH bytes to CT6 SimDriver's normalized POSIX key."""
    s = wire_path.decode("ascii")
    return s if s.startswith("/tmp/jiritsu") else posixpath.normpath("/tmp/jiritsu/" + s)


def load_local_sim_identity_files(probes: Sequence[IdentityProbe] = IDENTITY_PROBES) -> dict[str, bytes]:
    """Load real Ver. 2.01 identity files from local unpacked_201 for offline --selftest simulation."""
    root = _find_unpacked_root()
    out: dict[str, bytes] = {}
    for p in probes:
        key = _wire_to_sim_fs_key(p.wire_path)
        if root is not None:
            fp = root / p.unpacked_rel
            if fp.is_file():
                data = fp.read_bytes()
                if len(data) == p.expected_len and _sha256(data) == p.expected_sha256:
                    out[key] = data
                    continue
        if p.name == "version.txt":
            out[key] = EXPECTED_BUILD_ID.encode("ascii")
        elif p.name == "chassis":
            out[key] = (EXPECTED_CHASSIS + "\n").encode("ascii")
    return out


def install_identity_gate(
    R: Any,
    c: Any,
    service: Any | None = None,
    *,
    probes: Sequence[IdentityProbe] = IDENTITY_PROBES,
) -> None:
    """Idempotently hook exact ILCE-7CM2 Ver. 2.01 pre-staging & pre-cleanup checks into CT6/CT1.

    Hooks:
      1. R.PATHS: allowlists read-only GET_FILE2 on all IDENTITY_PROBES wire paths (SET_FILE2 /
         FILE_DELETE2 remain strictly locked to LIB_PATH / checked RESULT_PATH in Guard.send).
      2. R.known_answer(session, camera): verifies ALL 5 partition fingerprints BEFORE
         body_run staging/leftover-removal, body_clear_result deletion, or body_remove_only deletion.
      3. R.make_sim(lib, files, fault): seeds the simulated camera with local unpacked Ver. 2.01
         identity files so --selftest exercises the real SHA-256 identity gate end-to-end.
      4. service.connect(session) (if supplied/importable): enforces exact MSC PID 054C:0E8A
         before START_SENSER and service PID 054C:0336 before authentication.
    """
    # 1. Extend read-only SET_FILE_PATH allowlist on R (never modifies SET_FILE2/FILE_DELETE2 rules)
    cur_paths = tuple(getattr(R, "PATHS", ()))
    merged = list(cur_paths)
    for wp in (p.wire_path for p in probes):
        if wp not in merged:
            merged.append(wp)
    R.PATHS = tuple(merged)

    # 2. Wrap R.known_answer so EVERY service entry (apply, putback, telemetry, clear, remove) verifies exact build
    if not getattr(R, "_a7cii_identity_gate_installed", False):
        def _gated_known_answer(session, camera):
            return verify_camera_identity(session, camera, R.read, c.StopTest, probes=probes, tag="pre_stage")

        R._orig_known_answer = R.known_answer
        R.known_answer = _gated_known_answer

        # 3. Wrap R.make_sim so offline --selftest passes the real 5-probe gate using local unpacked_201
        orig_make_sim = getattr(R, "make_sim", None)
        if callable(orig_make_sim):
            def _gated_make_sim(lib, files=None, fault=None):
                sim_files: dict[str, bytes] = load_local_sim_identity_files(probes=probes)
                if files:
                    for k, v in files.items():
                        key = _wire_to_sim_fs_key(k) if isinstance(k, (bytes, bytearray)) else str(k)
                        if v is None:
                            sim_files.pop(key, None)
                        else:
                            sim_files[key] = bytes(v)
                sim = orig_make_sim(lib, files=sim_files, fault=fault)
                # Respect explicit None deletions even for DeviceInfo.xml seeded by orig_make_sim
                if files:
                    for k, v in files.items():
                        if v is None:
                            key = _wire_to_sim_fs_key(k) if isinstance(k, (bytes, bytearray)) else str(k)
                            sim.fs.pop(key, None)
                return sim

            R._orig_make_sim = orig_make_sim
            R.make_sim = _gated_make_sim

        R._a7cii_identity_gate_installed = True

    # 4. Wrap service.libusb_devices / service.connect for exact MSC PID 054C:0E8A & Service PID 054C:0336
    if service is None:
        try:
            import ct1_stage2_service as service  # type: ignore
        except Exception:
            service = None
    if service is not None and not getattr(service, "_a7cii_msc_pid_gate_installed", False):
        service.SENSER_PIDS = EXPECTED_SERVICE_PIDS
        orig_connect = getattr(service, "connect", None)
        if callable(orig_connect):
            def _gated_connect(session):
                # Inspect USB VID:PID BEFORE phase_a (START_SENSER) is ever sent!
                msc, senser = service.libusb_devices()
                if len(msc) == 1 and len(senser) == 0:
                    verify_msc_device_id(
                        getattr(msc[0], "idVendor", None),
                        getattr(msc[0], "idProduct", None),
                        stop_exc=c.StopTest,
                    )
                elif len(senser) == 1 and len(msc) == 0:
                    verify_service_device_id(
                        getattr(senser[0], "idVendor", None),
                        getattr(senser[0], "idProduct", None),
                        stop_exc=c.StopTest,
                    )
                driver = orig_connect(session)
                vid, pid = driver.getId()
                verify_service_device_id(vid, pid, stop_exc=c.StopTest)
                return driver

            service._orig_connect = orig_connect
            service.connect = _gated_connect
        service._a7cii_msc_pid_gate_installed = True
