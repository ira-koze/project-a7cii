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
import json
import os
import posixpath
import re
import struct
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


@dataclass(frozen=True)
class BinaryFingerprintProbe:
    """One read-only diagnostic GET_FILE2 binary fingerprint (used ONLY when collect_all=True).

    Protocol note (verified from Ver. 2.01 libJiritsu.so adj_cmd_get_file2 @ 0xa1b8):
      - GET_FILE2 (0x1001/0x4011, payload 00 ff 00) always reads the whole file via
        CFileAccess::stat + DmmMgr::CheckUnitType(size+4) + CFileAccess::read (no offset/length).
      - None of the Ver. 2.01 ELF binaries carry PT_NOTE / .note.gnu.build-id sections, and no
        on-camera manifest/checksum file exists across nflasha7/8/15/3.
      - cpapp-b.bin embeds three fixed-length ASCII compile/build stamps at 0x466910, 0x500d6c,
        and 0xee113c (59 B total). Masking only those 59 B yields a code/table SHA-256 that
        proves whether an earlier Ver. 2.01 build differs ONLY in compile stamps or in code/tables.
    """

    name: str
    wire_path: bytes
    expected_len: int
    expected_sha256: str
    expected_head4k_sha256: str
    expected_tail4k_sha256: str
    partition: str
    unpacked_rel: str
    expected_elf_shoff: int | None = None
    stamp_windows: tuple[tuple[int, int], ...] = ()
    expected_masked_sha256: str | None = None


# Exact Ver. 2.01 (32014_05.2025101101) target binary fingerprints, ordered ascending by size so
# fast DMM 0x304 (<=5 MB) and medium DMM 0x3c8/0x288 (<=15/50 MB) reads always finish first and
# the 95.3 MB appFw.so (DMM 0x307 <=100 MB) runs last. Zero Sony binary payloads are bundled.
BINARY_FINGERPRINT_PROBES: tuple[BinaryFingerprintProbe, ...] = (
    BinaryFingerprintProbe(
        name="im.elf",
        wire_path=b"../../usr/bin/im.elf",
        expected_len=40920,
        expected_sha256="5171f576d8b76cfbf15581389183b390c445bd6ff9dd97fd6668c5f64e77dc91",
        expected_head4k_sha256="b86773d656c7b709",
        expected_tail4k_sha256="ab7b3b93df2b8bbc",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/bin/im.elf",
        expected_elf_shoff=0x9898,
    ),
    BinaryFingerprintProbe(
        name="libsencore.so",
        wire_path=b"../../usr/lib/libsencore.so",
        expected_len=385520,
        expected_sha256="3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7",
        expected_head4k_sha256="9602c290f75be97f",
        expected_tail4k_sha256="4fe6a459adb07c62",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/lib/libsencore.so",
        expected_elf_shoff=0x5DB30,
    ),
    BinaryFingerprintProbe(
        name="libObj.so",
        wire_path=b"../../usr/lib/libObj.so",
        expected_len=2997608,
        expected_sha256="c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc",
        expected_head4k_sha256="d427dcf2d298fc4d",
        expected_tail4k_sha256="37bb884dc9b7058b",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/lib/libObj.so",
        expected_elf_shoff=0x2DB6A8,
    ),
    BinaryFingerprintProbe(
        name="libmpr.so",
        wire_path=b"../../usr/lib/libmpr.so",
        expected_len=3528576,
        expected_sha256="4fb6d886c1ac620399d09c9c2ffc074315968cf0ada764062913c4e0783fc7f9",
        expected_head4k_sha256="13b0e17de1d4d0f3",
        expected_tail4k_sha256="d92701bdb5fb2a8f",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/lib/libmpr.so",
        expected_elf_shoff=0x35D140,
    ),
    BinaryFingerprintProbe(
        name="av-cam.bin",
        wire_path=b"../../system/av-cam.bin",
        expected_len=13797088,
        expected_sha256="90343f5f2edc0393ad8809d907cfe648dfd3a82ce0ef39cf06167929d8955096",
        expected_head4k_sha256="2917f0864c6d630c",
        expected_tail4k_sha256="38c327429339bb09",
        partition="nflasha3:/system",
        unpacked_rel="0700_part_image/dev/nflasha3_unpacked/av-cam.bin",
    ),
    BinaryFingerprintProbe(
        name="cpapp-b.bin",
        wire_path=b"../../cp/cpapp-b.bin",
        expected_len=18090880,
        expected_sha256="f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428",
        expected_head4k_sha256="452c9e4e05fc1942",
        expected_tail4k_sha256="ad7facb2586fc6e9",
        partition="nflasha8:/cp",
        unpacked_rel="0700_part_image/dev/nflasha8_unpacked/cpapp-b.bin",
        stamp_windows=((0x466910, 20), (0x500D6C, 19), (0xEE113C, 20)),
        expected_masked_sha256="aeaa7e8c6859df1954dd69b2ddb733cbb2b514b2493dc8794c1cde9a88f6e48e",
    ),
    BinaryFingerprintProbe(
        name="appFw.so",
        wire_path=b"../../usr/lib/appFw.so",
        expected_len=99960744,
        expected_sha256="2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b",
        expected_head4k_sha256="74e5dfe25a91ae39",
        expected_tail4k_sha256="281e5065c2e42674",
        partition="nflasha15:/usr",
        unpacked_rel="0700_part_image/dev/nflasha15_unpacked/lib/appFw.so",
        expected_elf_shoff=0x5F540E8,
    ),
)

BINARY_FINGERPRINT_WIRE_PATHS: tuple[bytes, ...] = tuple(p.wire_path for p in BINARY_FINGERPRINT_PROBES)

_COMPILE_STAMP_RE = re.compile(
    rb"(?:Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ 0-3]\d 202\d(?:[ \x00]\d\d:\d\d:\d\d)?|32014_\d{2}\.\d{10}"
)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _parse_elf_shoff(data: bytes) -> int | None:
    """Return ELF64/ELF32 e_shoff from the ELF header, or None for non-ELF binaries."""
    if len(data) < 64 or data[:4] != b"\x7fELF":
        return None
    ei_class, ei_data = data[4], data[5]
    end = "<" if ei_data == 1 else ">" if ei_data == 2 else ""
    if not end:
        return None
    if ei_class == 2:
        return int(struct.unpack_from(end + "Q", data, 40)[0])
    if ei_class == 1:
        return int(struct.unpack_from(end + "I", data, 32)[0])
    return None


def _sanitize_ascii_stamp(raw: bytes) -> str:
    """Sanitize a firmware compile-date/build-ID slice to printable ASCII (zero PII)."""
    chars = []
    for b in raw:
        if b == 0:
            chars.append(" ")
        elif 0x20 <= b <= 0x7E:
            chars.append(chr(b))
        else:
            chars.append(".")
    return " ".join("".join(chars).split())


def _fingerprint_binary(bp: BinaryFingerprintProbe, raw: bytes) -> dict[str, Any]:
    """Compute full, head4k/tail4k, ELF e_shoff, and optional timestamp-masked SHA-256."""
    got_sha = _sha256(raw)
    head4k = _sha256(raw[:4096])[:16]
    tail4k = _sha256(raw[-4096:])[:16]
    elf_shoff = _parse_elf_shoff(raw)
    full_match = len(raw) == bp.expected_len and got_sha == bp.expected_sha256

    masked_sha: str | None = None
    masked_match: bool | None = None
    stamps: list[str] = []
    if bp.stamp_windows:
        if len(raw) == bp.expected_len:
            buf = bytearray(raw)
            for off, ln in bp.stamp_windows:
                if off + ln <= len(buf):
                    stamps.append(_sanitize_ascii_stamp(raw[off : off + ln]))
                    buf[off : off + ln] = b"\x00" * ln
            masked_sha = _sha256(bytes(buf))
            if bp.expected_masked_sha256 is not None:
                masked_match = masked_sha == bp.expected_masked_sha256
        else:
            stamps = [
                _sanitize_ascii_stamp(m.group(0))
                for m in list(_COMPILE_STAMP_RE.finditer(raw))[:6]
            ]
            if bp.expected_masked_sha256 is not None:
                masked_match = False

    return {
        "name": bp.name,
        "partition": bp.partition,
        "bytes": len(raw),
        "expected_bytes": bp.expected_len,
        "sha256": got_sha,
        "head4k_sha256": head4k,
        "tail4k_sha256": tail4k,
        "elf_shoff": elf_shoff,
        "masked_sha256": masked_sha,
        "masked_match": masked_match,
        "stamps": stamps,
        "status": "match" if full_match else "mismatch",
        "ok": full_match,
    }


def _format_binary_fingerprint_line(rec: dict[str, Any]) -> str:
    st_map = {"match": "MATCH   ", "mismatch": "MISMATCH", "unavail": "UNAVAIL "}
    st_s = st_map.get(rec.get("status", "unavail"), "UNAVAIL ")
    if rec.get("status") == "unavail":
        return (
            f"  [{st_s}] {rec['name']:22s} ({rec['partition']:16s}) "
            f"{rec['bytes']:10d} B detail={rec.get('detail', 'unavailable')}"
        )
    parts = [
        f"sha256={rec['sha256'][:16]}...",
        f"head4k={rec['head4k_sha256']}",
        f"tail4k={rec['tail4k_sha256']}",
    ]
    if rec.get("elf_shoff") is not None:
        parts.append(f"e_shoff=0x{int(rec['elf_shoff']):x}")
    if rec.get("masked_match") is True:
        parts.append(f"masked=MATCH({rec['masked_sha256'][:16]})")
    elif rec.get("masked_match") is False:
        m_s = rec["masked_sha256"][:16] if rec.get("masked_sha256") else "len_diff"
        parts.append(f"masked=DIFF({m_s})")
    if rec.get("stamps"):
        parts.append(f"stamps={rec['stamps']!r}")
    return f"  [{st_s}] {rec['name']:22s} ({rec['partition']:16s}) {rec['bytes']:10d} B " + " ".join(parts)


def _is_guard_refusal(exc: BaseException) -> bool:
    return type(exc).__name__ == "GuardRefusal"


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


PUTBACK_REVERSE_LEVELS: tuple[int, ...] = (6, 14, 17, 20, 25, 38)
KEEPALIVE_PROBE_NAME = "version.txt"


def _resolve_root_session(session: Any) -> Any:
    cur = session
    visited: set[int] = set()
    while cur is not None and id(cur) not in visited:
        visited.add(id(cur))
        parent = getattr(cur, "parent", None)
        if parent is None:
            break
        cur = parent
    return cur


def invalidate_session_identity_cache(session: Any) -> None:
    """Clear any cached 5-partition session identity state on `session` and its root session."""
    for obj in (session, _resolve_root_session(session)):
        if obj is not None and hasattr(obj, "_a7cii_identity_cache"):
            try:
                delattr(obj, "_a7cii_identity_cache")
            except Exception:
                try:
                    setattr(obj, "_a7cii_identity_cache", None)
                except Exception:
                    pass


def _is_putback_or_recovery_context(session: Any, root_session: Any, tag: str) -> bool:
    if tag != "pre_stage":
        return True
    for obj in (session, root_session):
        if obj is None:
            continue
        if getattr(obj, "_a7cii_force_full_identity", 0) > 0:
            return True
        stage_s = str(getattr(obj, "stage", "") or "").lower()
        if any(tok in stage_s for tok in ("putback", "rollback", "recovery", "clear_result", "remove_only")):
            return True
        step_s = str(getattr(obj, "step", "") or "").lower()
        if step_s.startswith(("verify_r", "clear_result", "putback", "remove", "recovery")):
            return True
        res = getattr(obj, "results", None)
        if isinstance(res, dict):
            which_s = str(res.get("which", "") or "").lower()
            if "putback" in which_s or "rollback" in which_s or "recovery" in which_s:
                return True
    return False


def _probes_cache_key(probes: Sequence[IdentityProbe]) -> tuple[tuple[str, bytes, int, str], ...]:
    return tuple((p.name, p.wire_path, p.expected_len, p.expected_sha256) for p in probes)


def verify_camera_identity(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    stop_exc: type[Exception],
    *,
    probes: Sequence[IdentityProbe] | None = None,
    tag: str = "pre_stage",
    collect_all: bool = False,
    binary_probes: Sequence[BinaryFingerprintProbe] | None = None,
    allow_session_cache: bool = False,
) -> dict[str, Any]:
    """Read-only exact ILCE-7CM2 Ver. 2.01 build check across all firmware partitions.

    Raises `stop_exc` on ANY missing, unreadable, short/corrupt, or mismatched file
    BEFORE any SET_FILE2 staging or FILE_DELETE2 cleanup can execute.

    When `collect_all=True` (used by `--probe-identity --go`), collects all 5 core partition
    probes AND read-only `BINARY_FINGERPRINT_PROBES` (when `probes is IDENTITY_PROBES` and
    `tag != "probe_sim"`, or when `binary_probes` is explicitly provided), printing live
    zero-write, zero-PII diagnostics before failing closed on any mismatch.
    """
    configured_probes = IDENTITY_PROBES if probes is None else probes
    if not configured_probes:
        raise stop_exc("IDENTITY REFUSED (empty identity probe table): nothing was staged, written, or deleted.")

    root_session = _resolve_root_session(session)
    probes_key = _probes_cache_key(configured_probes)
    cache_requested = bool(allow_session_cache) or (
        root_session is not None and type(root_session).__name__ == "JiritsuSession"
    )
    use_keepalive = False
    cached_state: dict[str, Any] | None = None
    keepalive_probe: IdentityProbe | None = None
    if (
        cache_requested
        and not collect_all
        and binary_probes is None
        and root_session is not None
        and camera is not None
        and not _is_putback_or_recovery_context(session, root_session, tag)
    ):
        cand_cache = getattr(root_session, "_a7cii_identity_cache", None)
        if (
            isinstance(cand_cache, dict)
            and cand_cache.get("verified") is True
            and cand_cache.get("camera_ref") is camera
            and cand_cache.get("probes_key") == probes_key
        ):
            for p in configured_probes:
                if p.name == KEEPALIVE_PROBE_NAME:
                    keepalive_probe = p
                    break
            if keepalive_probe is not None:
                use_keepalive = True
                cached_state = cand_cache

    active_probes: Sequence[IdentityProbe] = (keepalive_probe,) if (use_keepalive and keepalive_probe is not None) else configured_probes

    records: list[dict[str, Any]] = []
    failures: list[str] = []
    seen_build = ""
    seen_chassis = ""

    try:
        for probe in active_probes:
            try:
                there, data = read_fn(camera, probe.wire_path)
            except stop_exc as exc:
                if not collect_all or _is_guard_refusal(exc):
                    raise
                msg = (
                    f"IDENTITY REFUSED ({tag}: unreadable {probe.name} [{probe.partition}] — "
                    f"{type(exc).__name__}: {exc}): nothing was staged, written, or deleted."
                )
                failures.append(msg)
                records.append({"name": probe.name, "partition": probe.partition, "bytes": 0, "sha256": "", "ok": False, "detail": str(exc)})
                continue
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
                known_note = ""
                if probe.name == "version.txt" and preview == "32014_05.2025092301":
                    known_note = (
                        " [Known earlier Ver. 2.01 build 32014_05.2025092301: libmpr.so "
                        "(3,524,480 B, e_shoff=0x35c140, -4,096 B) and appFw.so differ from public "
                        "32014_05.2025101101 and this build is intentionally blocked for safety — see Issue #15.]"
                    )
                msg = (
                    f"IDENTITY REFUSED ({tag}: {probe.name} [{probe.partition}] mismatch — "
                    f"got {len(raw)} B sha256={got_sha[:16]}..., expected {probe.expected_len} B "
                    f"sha256={probe.expected_sha256[:16]}...{extra}; target is {EXPECTED_MODEL} "
                    f"Ver. {EXPECTED_FIRMWARE} build {EXPECTED_BUILD_ID}): "
                    f"nothing was staged, written, or deleted.{known_note}"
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
    except BaseException:
        invalidate_session_identity_cache(session)
        raise

    active_binary_probes: Sequence[BinaryFingerprintProbe] = ()
    if collect_all:
        if binary_probes is not None:
            active_binary_probes = binary_probes
        elif configured_probes is IDENTITY_PROBES and tag != "probe_sim":
            active_binary_probes = BINARY_FINGERPRINT_PROBES

    if collect_all and (failures or active_binary_probes):
        if session is not None and hasattr(session, "say"):
            session.say(f"Identity probe diagnostic summary ({tag}, 0 writes, 0 PII):")
            for rec in records:
                st_s = "MATCH   " if rec["ok"] else "MISMATCH"
                txt_s = f" text={rec['text']!r}" if rec.get("text") is not None else ""
                sha_s = rec["sha256"][:16] + "..." if rec["sha256"] else rec.get("detail", "none")
                session.say(f"  [{st_s}] {rec['name']:22s} ({rec['partition']:14s}) {rec['bytes']:6d} B sha256={sha_s}{txt_s}")

    binary_records: list[dict[str, Any]] = []
    if active_binary_probes:
        if session is not None and hasattr(session, "say"):
            session.say(f"Binary fingerprint summary ({tag}, read-only GET_FILE2, 0 writes, 0 PII):")
        for bp in active_binary_probes:
            try:
                there, data = read_fn(camera, bp.wire_path)
            except stop_exc as exc:
                if _is_guard_refusal(exc):
                    raise
                err_s = str(exc)
                rec = {
                    "name": bp.name,
                    "partition": bp.partition,
                    "bytes": 0,
                    "expected_bytes": bp.expected_len,
                    "sha256": "",
                    "status": "unavail",
                    "ok": False,
                    "detail": err_s,
                }
                binary_records.append(rec)
                if session is not None and hasattr(session, "say"):
                    session.say(_format_binary_fingerprint_line(rec))
                # A real Ver. 2.01 camera may legitimately decline 100 MB GET_FILE2 (0x10000015 / no transfer buffer).
                if "0x10000015" not in err_s.lower() and "no transfer buffer" not in err_s.lower():
                    failures.append(
                        f"IDENTITY REFUSED ({tag}: binary {bp.name} [{bp.partition}] unreadable — {err_s}): "
                        "nothing was staged, written, or deleted."
                    )
                continue
            except Exception as exc:
                rec = {
                    "name": bp.name,
                    "partition": bp.partition,
                    "bytes": 0,
                    "expected_bytes": bp.expected_len,
                    "sha256": "",
                    "status": "unavail",
                    "ok": False,
                    "detail": f"error: {type(exc).__name__}: {exc}",
                }
                binary_records.append(rec)
                if session is not None and hasattr(session, "say"):
                    session.say(_format_binary_fingerprint_line(rec))
                failures.append(
                    f"IDENTITY REFUSED ({tag}: binary {bp.name} [{bp.partition}] transport error — "
                    f"{type(exc).__name__}: {exc}): nothing was staged, written, or deleted."
                )
                # Stop further reads after a raw transport/timeout exception to avoid USB desync.
                break

            if not there or not isinstance(data, (bytes, bytearray)) or len(data) == 0:
                rec = {
                    "name": bp.name,
                    "partition": bp.partition,
                    "bytes": 0,
                    "expected_bytes": bp.expected_len,
                    "sha256": "",
                    "status": "unavail",
                    "ok": False,
                    "detail": "missing",
                }
                binary_records.append(rec)
                if session is not None and hasattr(session, "say"):
                    session.say(_format_binary_fingerprint_line(rec))
                failures.append(
                    f"IDENTITY REFUSED ({tag}: binary {bp.name} [{bp.partition}] missing or empty on camera): "
                    "nothing was staged, written, or deleted."
                )
                continue

            rec = _fingerprint_binary(bp, bytes(data))
            binary_records.append(rec)
            if session is not None and hasattr(session, "say"):
                session.say(_format_binary_fingerprint_line(rec))
            if not rec["ok"]:
                masked_note = ""
                if rec.get("masked_match") is True:
                    masked_note = " (timestamp-masked code/tables MATCH)"
                elif rec.get("masked_match") is False:
                    masked_note = " (timestamp-masked code/tables DIFFER)"
                failures.append(
                    f"IDENTITY REFUSED ({tag}: binary {bp.name} [{bp.partition}] mismatch — "
                    f"got {rec['bytes']} B sha256={rec['sha256'][:16]}..., expected {bp.expected_len} B "
                    f"sha256={bp.expected_sha256[:16]}...{masked_note}): "
                    "nothing was staged, written, or deleted."
                )

    if session is not None and hasattr(session, "results") and isinstance(session.results, dict):
        if collect_all:
            session.results["identity_probe_records"] = records
        if binary_records:
            session.results["binary_fingerprints"] = binary_records

    if failures:
        invalidate_session_identity_cache(session)
        raise stop_exc(failures[0])

    bytes_read = sum(int(r.get("bytes", 0)) for r in records)
    if use_keepalive and cached_state is not None:
        cached_state["keepalive_hits"] = int(cached_state.get("keepalive_hits", 0)) + 1
        prev_full = cached_state.get("full_summary") or {}
        seen_chassis = seen_chassis or str(prev_full.get("chassis") or EXPECTED_CHASSIS)
    elif (
        not collect_all
        and binary_probes is None
        and root_session is not None
        and camera is not None
        and not _is_putback_or_recovery_context(session, root_session, tag)
        and len(records) == len(configured_probes)
    ):
        try:
            setattr(
                root_session,
                "_a7cii_identity_cache",
                {
                    "verified": True,
                    "camera_ref": camera,
                    "probes_key": probes_key,
                    "full_bytes": bytes_read,
                    "keepalive_hits": 0,
                    "full_summary": {
                        "build_id": seen_build or EXPECTED_BUILD_ID,
                        "chassis": seen_chassis or EXPECTED_CHASSIS,
                    },
                },
            )
        except Exception:
            pass

    summary = {
        "verified": True,
        "tag": tag,
        "model": EXPECTED_MODEL,
        "firmware": EXPECTED_FIRMWARE,
        "build_id": seen_build or EXPECTED_BUILD_ID,
        "chassis": seen_chassis or EXPECTED_CHASSIS,
        "probes": records,
        "session_cached": use_keepalive,
        "bytes_read": bytes_read,
    }
    if use_keepalive:
        summary["keepalive_probe"] = KEEPALIVE_PROBE_NAME
    if binary_records:
        summary["binary_fingerprints"] = binary_records
    if session is not None:
        if hasattr(session, "results") and isinstance(session.results, dict):
            session.results["identity_gate"] = summary
        if hasattr(session, "say"):
            if use_keepalive:
                session.say(
                    f"Identity keepalive PASS ({tag}): {EXPECTED_MODEL} Ver. {EXPECTED_FIRMWARE} "
                    f"build={summary['build_id']} ({KEEPALIVE_PROBE_NAME} {bytes_read} B verified on open session, 0 writes)"
                )
            else:
                session.say(
                    f"Identity gate PASS ({tag}): {EXPECTED_MODEL} Ver. {EXPECTED_FIRMWARE} "
                    f"build={summary['build_id']} chassis={summary['chassis']} "
                    f"({len(records)}/{len(records)} partition fingerprints matched, 0 writes)"
                )
    return summary


def _probe_file_presence(
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    wire_path: bytes,
    stop_exc: type[Exception],
    *,
    tag: str,
) -> tuple[bool, str | None]:
    path_s = wire_path.decode("ascii", "replace")
    try:
        present, data = read_fn(camera, wire_path)
    except stop_exc:
        raise
    except Exception as exc:
        raise stop_exc(
            f"RECOVERY STATE UNREADABLE ({tag}: failed to check {path_s} — "
            f"{type(exc).__name__}: {exc})"
        ) from exc

    if not present:
        if isinstance(data, (bytes, bytearray)) and len(data) > 0:
            raise stop_exc(
                f"RECOVERY STATE PROTOCOL ANOMALY ({tag}: {path_s} "
                f"reported absent with {len(data)} bytes)"
            )
        return False, None
    if not isinstance(data, (bytes, bytearray)):
        raise stop_exc(
            f"RECOVERY STATE PROTOCOL ANOMALY ({tag}: {path_s} "
            f"reported present with non-bytes payload)"
        )
    return True, _sha256(bytes(data))


def capture_recovery_state(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    lib_path: bytes,
    stop_exc: type[Exception],
    *,
    probes: Sequence[IdentityProbe] | None = None,
    result_path: bytes | None = None,
    tag: str = "recovery_state",
) -> dict[str, Any]:
    """Capture exact identity fingerprint + helper (and optional result file) presence immediately before/after a recovery reading."""
    ident = verify_camera_identity(session, camera, read_fn, stop_exc, probes=probes, tag=tag)
    lib_present, lib_sha = _probe_file_presence(camera, read_fn, lib_path, stop_exc, tag=tag)
    res_present: bool | None = None
    res_sha: str | None = None
    if result_path is not None:
        res_present, res_sha = _probe_file_presence(camera, read_fn, result_path, stop_exc, tag=f"{tag}_result")
    return {
        "tag": tag,
        "model": ident["model"],
        "firmware": ident["firmware"],
        "build_id": ident["build_id"],
        "chassis": ident["chassis"],
        "probe_digests": {p["name"]: p["sha256"] for p in ident["probes"]},
        "helper_present": bool(lib_present),
        "helper_sha256": lib_sha,
        "result_present": res_present,
        "result_sha256": res_sha,
    }


def _states_match(a: dict[str, Any], b: dict[str, Any]) -> bool:
    keys = (
        "model",
        "firmware",
        "build_id",
        "chassis",
        "probe_digests",
        "helper_present",
        "helper_sha256",
        "result_present",
        "result_sha256",
    )
    return all(a.get(k) == b.get(k) for k in keys)


def _validate_runtime_fingerprint(fp: Any, expected_step_count: int) -> tuple[bool, str, dict[str, Any]]:
    if not isinstance(fp, dict):
        return False, "missing or non-dict runtime fingerprint", {}
    checked = fp.get("checked_keys")
    if not isinstance(checked, (list, tuple)) or len(checked) != expected_step_count:
        got_n = len(checked) if isinstance(checked, (list, tuple)) else "invalid"
        return (
            False,
            f"runtime fingerprint checked_keys count {got_n} != expected {expected_step_count}",
            {},
        )
    if any(not isinstance(k, str) or not k for k in checked) or len(set(checked)) != len(checked):
        return False, "runtime fingerprint checked_keys contains empty or duplicate entries", {}
    lib_bases = fp.get("lib_bases")
    if not isinstance(lib_bases, dict) or len(lib_bases) == 0:
        return False, "runtime fingerprint missing non-empty lib_bases", {}
    norm_bases: dict[str, tuple[int, int]] = {}
    for k, v in lib_bases.items():
        if not isinstance(k, str) or not k or not isinstance(v, (list, tuple)) or len(v) != 2:
            return False, f"runtime fingerprint malformed lib_bases entry for {k!r}", {}
        lo, hi = v[0], v[1]
        if isinstance(lo, bool) or isinstance(hi, bool) or not isinstance(lo, int) or not isinstance(hi, int):
            return False, f"runtime fingerprint non-int lib_bases bounds for {k!r}", {}
        if lo < 0x10000 or hi <= lo or (lo & 0xFFF) != 0 or (hi & 0xFFF) != 0 or hi >= (1 << 48):
            return False, f"runtime fingerprint invalid lib_bases bounds for {k!r}: 0x{lo:x}-0x{hi:x}", {}
        norm_bases[k] = (lo, hi)
    av_phys = fp.get("av_cam_phys")
    if av_phys is not None and (isinstance(av_phys, bool) or not isinstance(av_phys, int) or av_phys <= 0):
        return False, f"runtime fingerprint invalid av_cam_phys: {av_phys!r}", {}
    ops_ptr = fp.get("libobj_ops_ptr")
    if ops_ptr is not None and (
        isinstance(ops_ptr, bool) or not isinstance(ops_ptr, int) or ops_ptr < 0x10000 or (ops_ptr & 7) != 0 or ops_ptr >= (1 << 48)
    ):
        return False, f"runtime fingerprint invalid libobj_ops_ptr: {ops_ptr!r}", {}
    return True, "ok", {
        "checked_keys": tuple(checked),
        "lib_bases": norm_bases,
        "av_cam_phys": av_phys,
        "libobj_ops_ptr": ops_ptr,
    }


def verify_two_pass_recovery(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    lib_path: bytes,
    stock_readback_fn: Callable[[int], Any],
    stop_exc: type[Exception],
    *,
    applied_session_matched: bool,
    all_putback_steps_ok: bool,
    probes: Sequence[IdentityProbe] | None = None,
    expected_step_count: int | None = None,
    uncovered_steps: Sequence[str] = (),
    result_path: bytes | None = None,
    require_runtime_fingerprint: bool = False,
) -> dict[str, Any]:
    """Reserve 'restored' strictly for fresh two-pass stock readback covering every applied step,
    confirmed helper absence, stable identity & runtime address-space continuity before/after each
    reading, optional RESULT_PATH hygiene, and exact session match.

    `stock_readback_fn(pass_index)` (pass_index in {1, 2}) must execute fresh read-only stock
    verification for every applied step and return `(ok: bool, detail: str)` or
    `(ok: bool, detail: str, runtime_fingerprint: dict)` without leaving `/tmp/jiritsu/libJit.so` behind.
    """
    uncovered_list = [str(s) for s in uncovered_steps]
    invalid_expected = (
        expected_step_count is None
        or isinstance(expected_step_count, bool)
        or not isinstance(expected_step_count, int)
        or expected_step_count < 1
    )
    covers_all = (len(uncovered_list) == 0) and (not invalid_expected)
    result: dict[str, Any] = {
        "status": "unverified",
        "verified": False,
        "applied_session_matched": bool(applied_session_matched),
        "all_putback_steps_ok": bool(all_putback_steps_ok),
        "fresh_readback_covers_all_steps": covers_all,
        "uncovered_steps": uncovered_list,
        "helper_absent": False,
        "stranded_helper_detected": None,
        "result_absent": None if result_path is None else False,
        "identity_stable": False,
        "runtime_continuity_verified": False,
        "stock_readback_ok": False,
        "readings": [],
        "reason": "",
    }
    audited_final_absence = False

    def _run_final_helper_audit() -> None:
        nonlocal audited_final_absence
        if audited_final_absence:
            return
        audited_final_absence = True
        try:
            present, lib_sha = _probe_file_presence(
                camera, read_fn, lib_path, stop_exc, tag="recovery_final_helper_audit"
            )
            if present:
                result["helper_absent"] = False
                result["stranded_helper_detected"] = True
                result["stranded_helper_sha256"] = lib_sha
                warn = "WARNING: /tmp/jiritsu/libJit.so STILL PRESENT on camera after recovery check"
                if warn not in result["reason"] and "still present" not in result["reason"].lower():
                    result["reason"] = f"{result['reason']}; {warn}" if result["reason"] else warn
            else:
                result["helper_absent"] = True
                result["stranded_helper_detected"] = False
        except Exception as audit_exc:
            result["helper_absent"] = False
            result["stranded_helper_detected"] = None
            warn = f"final helper-absence audit failed: {audit_exc}"
            result["reason"] = f"{result['reason']}; {warn}" if result["reason"] else warn

    try:
        if not all_putback_steps_ok:
            result["reason"] = "one or more reverse put-back steps did not complete cleanly"
            return result

        if not applied_session_matched:
            result["reason"] = "no matching original applied-session manifest (last_applied_suite.json)"
            return result

        if uncovered_list or invalid_expected:
            result["fresh_readback_covers_all_steps"] = False
            if uncovered_list:
                total_n = expected_step_count if not invalid_expected else len(uncovered_list)
                result["reason"] = (
                    f"fresh stock readback does not cover {len(uncovered_list)}/{total_n} "
                    f"applied step(s): {', '.join(uncovered_list)}"
                )
            else:
                result["reason"] = (
                    "fresh stock readback cannot verify recovery: expected_step_count must be an integer >= 1"
                )
            return result

        assert expected_step_count is not None
        snapshots: list[dict[str, Any]] = []
        pass_fingerprints: list[dict[str, Any]] = []
        try:
            for pass_idx in (1, 2):
                pre = capture_recovery_state(
                    session, camera, read_fn, lib_path, stop_exc,
                    probes=probes, result_path=result_path, tag=f"recovery_r{pass_idx}_pre",
                )
                if pre["helper_present"]:
                    result["stranded_helper_detected"] = True
                    result["reason"] = f"helper /tmp/jiritsu/libJit.so still present before recovery reading {pass_idx}"
                    return result
                if result_path is not None and pre["result_present"]:
                    result["reason"] = (
                        f"stale readback result {result_path.decode('ascii', 'replace')} still present "
                        f"before recovery reading {pass_idx}"
                    )
                    return result
                if snapshots and not _states_match(snapshots[-1], pre):
                    result["reason"] = f"camera state drifted between recovery reading {pass_idx - 1} and reading {pass_idx}"
                    return result

                rb_out = stock_readback_fn(pass_idx)
                fp_raw: Any = None
                if isinstance(rb_out, tuple) and len(rb_out) == 3:
                    ok_rb, detail_rb, fp_raw = rb_out
                elif isinstance(rb_out, tuple) and len(rb_out) == 2:
                    ok_rb, detail_rb = rb_out
                else:
                    raise stop_exc(f"recovery reading {pass_idx} returned malformed tuple: {rb_out!r}")

                post = capture_recovery_state(
                    session, camera, read_fn, lib_path, stop_exc,
                    probes=probes, result_path=result_path, tag=f"recovery_r{pass_idx}_post",
                )
                if post["helper_present"]:
                    result["stranded_helper_detected"] = True
                    result["reason"] = f"helper /tmp/jiritsu/libJit.so present after recovery reading {pass_idx}"
                    return result
                if result_path is not None and post["result_present"]:
                    result["reason"] = (
                        f"readback result {result_path.decode('ascii', 'replace')} still present "
                        f"after recovery reading {pass_idx}"
                    )
                    return result
                if not _states_match(pre, post):
                    result["reason"] = f"camera identity or helper state changed during recovery reading {pass_idx}"
                    return result

                reading_rec: dict[str, Any] = {
                    "pass": pass_idx,
                    "stock_readback_ok": bool(ok_rb),
                    "detail": str(detail_rb),
                    "pre_post_equal": True,
                    "helper_absent": True,
                }
                if result_path is not None:
                    reading_rec["result_absent"] = True

                if ok_rb:
                    if fp_raw is not None or require_runtime_fingerprint:
                        fp_ok, fp_msg, norm_fp = _validate_runtime_fingerprint(fp_raw, expected_step_count)
                        if not fp_ok:
                            result["readings"].append(reading_rec)
                            result["reason"] = f"fresh stock readback {pass_idx} invalid runtime fingerprint: {fp_msg}"
                            return result
                        reading_rec["runtime_fingerprint"] = {
                            "checked_keys": list(norm_fp["checked_keys"]),
                            "lib_bases": {k: [f"0x{v[0]:x}", f"0x{v[1]:x}"] for k, v in norm_fp["lib_bases"].items()},
                            "av_cam_phys": f"0x{norm_fp['av_cam_phys']:x}" if norm_fp["av_cam_phys"] is not None else None,
                            "libobj_ops_ptr": f"0x{norm_fp['libobj_ops_ptr']:x}" if norm_fp["libobj_ops_ptr"] is not None else None,
                        }
                        if pass_fingerprints and pass_fingerprints[-1] != norm_fp:
                            result["readings"].append(reading_rec)
                            result["reason"] = (
                                "runtime address-space fingerprint drifted between recovery reading 1 and reading 2 "
                                "(possible silent reboot, replay, or process restart)"
                            )
                            return result
                        pass_fingerprints.append(norm_fp)

                result["readings"].append(reading_rec)
                snapshots.append(post)
                if not ok_rb:
                    result["reason"] = f"fresh stock readback {pass_idx} did not confirm stock: {detail_rb}"
                    return result
        except Exception as exc:
            result["reason"] = f"recovery verification halted: {exc}"
            return result

        audited_final_absence = True
        result["helper_absent"] = True
        result["stranded_helper_detected"] = False
        if result_path is not None:
            result["result_absent"] = True
        result["identity_stable"] = True
        result["runtime_continuity_verified"] = (len(pass_fingerprints) == 2)
        result["stock_readback_ok"] = True
        result["verified"] = True
        result["status"] = "restored"
        result["reason"] = (
            "verified fresh two-pass stock readback, stable ILCE-7CM2 2.01 identity before/after "
            "both readings, confirmed /tmp/jiritsu/libJit.so absence, and exact session match"
        )
        return result
    finally:
        if not result["verified"]:
            _run_final_helper_audit()
        if session is not None and hasattr(session, "results") and isinstance(session.results, dict):
            session.results["recovery_verification"] = result


DEFAULT_READBACK_EXPECTATIONS_PATH = Path(__file__).resolve().parent / "readback_expectations.json"
READBACK_DIGEST_DOMAIN = "a7cii-rb-v1"

_RAW_DONE_TRAILER_RE = re.compile(rb"(?<=\n)== done, bytes written before this line: (0|[1-9]\d*)\n\Z")
_RAW_PROBLEM_LINE_RE = re.compile(rb"^.*!! .*$", re.M)
_RAW_LEVEL1_SECTION_HEADER_RE = re.compile(rb"^== (?:file|dir) /(?:proc|sys)/[A-Za-z0-9._/+-]+$")
_RAW_LEVEL1_FILE_HEADER_RE = re.compile(rb"^== file /(?:proc|sys)/[A-Za-z0-9._/+-]+$")
_RAW_LEVEL1_DIR_HEADER_RE = re.compile(rb"^== dir /(?:proc|sys)/[A-Za-z0-9._/+-]+$")
_RAW_LEVEL1_END_BYTES_RE = re.compile(rb"^== end (0|[1-9]\d*) bytes$")
_RAW_LEVEL1_PCIE_FILE_HEADER_RE = re.compile(rb"^== file /proc/driver/pcie/[A-Za-z0-9._-]+$")
_RAW_LEVEL1_BENIGN_PCIE_EISDIR_RE = re.compile(rb"^!! read failed -21$")
_RAW_PRE_FORBIDDEN_RE = re.compile(
    rb"(?:^== level\b|^== done,|^  (?:seg0|data|ptr|relptr|tree|av|lm|ld) |"
    rb"block (?:in place|made) at|mapped block at|block mapped:|"
    rb"\b(?:DIFFERS|TARGET|UNREAD|UNREADABLE|MISMATCH|READBACK FAIL|VERIFY FAIL|UNDO INCOMPLETE|NOT READY)\b|"
    rb"\b(?:DONE|NOT DONE|NOTHING TO DO):|verdict:|WRITE FAIL)",
    re.M,
)
_RAW_HEX64_RE = re.compile(r"^[0-9a-f]{64}$")
_RAW_HEX_LOWER_RE = re.compile(r"^[0-9a-f]+$")
_RAW_HEX_OFFSET_STR_RE = re.compile(r"^0[xX][0-9a-fA-F]{1,16}$")
_RAW_ANY_LEVEL_HEAD_RE = re.compile(rb"^== level (0|[1-9]\d*)(?::| verdict:| )", re.M)
_RAW_L18_HEAD_RE = re.compile(rb"^== level 18: the encoder-side sites of (\S+), read-only$", re.M)
_RAW_L18_VERDICT_EXACT_RE = re.compile(
    rb"^== level 18 verdict: READY: every guard is as in the file and every site holds the stock bytes$"
)
_RAW_L18_AV_HEAD_RE = re.compile(rb"^av-cam\.bin at physical (0x[0-9a-f]{1,16}), (0|[1-9]\d*) entries$")
_RAW_L18_ROW_RE = re.compile(
    rb"^  (av|lm|ld) (0|[1-9]\d*) (site|guard) (0x[0-9a-f]{1,16}) (0|[1-9]\d*) (SAME|STOCK) ([0-9a-f]+)$"
)
_RAW_L18_SUM_RE = re.compile(
    rb"^(av-cam\.bin|[A-Za-z0-9._+-]+\.so(?: data segment)?): guards (0|[1-9]\d*) of (0|[1-9]\d*) "
    rb"as in the file; sites: (0|[1-9]\d*) stock, 0 target, 0 other$"
)
_RAW_L36_HEAD_RE = re.compile(
    rb"^== level 36: check \(read-only\) (?:the sites of )?(\S+) in (.+)$",
    re.M,
)
_RAW_L36_VERDICT_EXACT_RE = re.compile(
    rb"^== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes$"
)
_RAW_L36_MAP_RE = re.compile(
    rb"^([A-Za-z0-9._+-]+\.so) mapped at (0x[0-9a-f]{1,16})-(0x[0-9a-f]{1,16}) r-xp$"
)
_RAW_L36_ROW_RE = re.compile(
    rb"^  (seg0|data) (site|guard) (0x[0-9a-f]{1,16}) (0|[1-9]\d*) (SAME|STOCK) ([0-9a-f]+)$"
)
_RAW_L36_LABEL_RE = re.compile(
    rb"^  (seg0|data) label (0x[0-9a-f]{1,16}) (0|[1-9]\d*) FILE ([0-9a-f]+)$"
)
_RAW_L36_PTR_RE = re.compile(
    rb"^  ptr (0x[0-9a-f]{1,16}) (0x[0-9a-f]{1,16}) STOCK$"
)
_RAW_L36_RELPTR_RE = re.compile(
    rb"^  relptr (0x[0-9a-f]{1,16}) (0x[0-9a-f]{1,16}) STOCK$"
)
_RAW_L36_TREE_RE = re.compile(
    rb"^  tree (0x[0-9a-f]{1,16}) key (0|[1-9]\d*) node (0x[0-9a-f]{1,16}) value (0|-?[1-9]\d*) STOCK$"
)
_RAW_L36_SITES_SUMMARY_RE = re.compile(
    rb"^sites: (0|[1-9]\d*) stock, 0 target(?:; label slots: 0 runtime text, (0|[1-9]\d*) the file's)?$"
)
_RAW_L36_STILLS_FX_SUMMARY_RE = re.compile(
    rb"^sites stock=(0|[1-9]\d*) target=0 runtime=0 bad=0$"
)
_L36_NO_BLOCK_OPTIONAL_DESIGNS: frozenset[str] = frozenset({
    "cinema_textures_c2_v1",
    "lcd_d65_cal_c2_v1",
    "stills_fx_c2_v1",
})
_RAW_L36_LIBOBJ_GUARD_RE = re.compile(
    rb"^  libObj guard (is_dirty|preswap|gperm|gfxeng|drain_wgt) (0x[0-9a-f]{1,16}) (0|[1-9]\d*) SAME ([0-9a-f]+)$"
)
_RAW_L36_LIBOBJ_GUARDS_RE = re.compile(rb"^  libObj guards SAME, ops_ptr=(0x[0-9a-f]{1,16})$")
_RAW_L36_LIBOBJ_DIRTY_RE = re.compile(rb"^  libObj ops\[\+0x20\] is_dirty (0x[0-9a-f]{1,16}) (0x[0-9a-f]{1,16}) STOCK$")
_RAW_L36_LIBOBJ_PRESWAP_RE = re.compile(rb"^  libObj ops\[\+0xc8\] preswap {1,2}(0x[0-9a-f]{1,16}) (0x[0-9a-f]{1,16}) STOCK$")

LIBOBJ_GUARD_NAMES: tuple[str, ...] = ("is_dirty", "preswap", "gperm", "gfxeng", "drain_wgt")
EXPECTED_AVCAM_PHYS: int = 0x401000000
_MIN_LIBRARY_RX_SPAN: dict[str, int] = {
    "appFw.so": 0x04000000,
    "libObj.so": 0x00200000,
    "libmpr.so": 0x00200000,
    "libsencore.so": 0x00010000,
}


def _parse_strict_int(val: Any, *, min_val: int | None = None, max_val: int | None = None, label: str = "int") -> int:
    if isinstance(val, bool) or not isinstance(val, int):
        raise ValueError(f"invalid {label}: {val!r}")
    if min_val is not None and val < min_val:
        raise ValueError(f"{label} out of range ({val} < {min_val})")
    if max_val is not None and val > max_val:
        raise ValueError(f"{label} out of range ({val} > {max_val})")
    return val


def _is_exact_int(val: Any, expected: int) -> bool:
    return (not isinstance(val, bool)) and isinstance(val, int) and val == expected


def _parse_hex_offset(val: Any) -> int:
    if isinstance(val, int) and not isinstance(val, bool):
        if val < 0:
            raise ValueError(f"negative offset: {val}")
        return val
    if isinstance(val, str):
        s = val.strip()
        if not _RAW_HEX_OFFSET_STR_RE.fullmatch(s):
            raise ValueError(f"malformed hex offset: {val!r}")
        return int(s, 16)
    raise ValueError(f"invalid offset value: {val!r}")


def _resolve_unique_alias(entry: dict[str, Any], keys: Sequence[str], parser: Callable[[Any], Any], label: str) -> Any:
    seen: list[Any] = []
    for k in keys:
        if k in entry:
            seen.append(parser(entry[k]))
    if not seen:
        raise ValueError(f"missing {label} (expected one of {list(keys)})")
    first = seen[0]
    for other in seen[1:]:
        if other != first:
            raise ValueError(f"conflicting {label} alias keys in {list(keys)}")
    return first


def _parse_sha256_pin(val: Any, label: str) -> str:
    if not isinstance(val, str):
        raise ValueError(f"missing or invalid {label} reference digest")
    s = val.strip().lower()
    if not _RAW_HEX64_RE.match(s):
        raise ValueError(f"missing or malformed {label} reference digest")
    return s


def compute_l36_row_digest(design: str, sec: str, kind: str, off: int, ln: int, hex_bytes: str) -> str:
    """Compute canonical domain-separated SHA-256 digest for one L36 guard/site/label row (zero raw bytes)."""
    if not isinstance(design, str) or not design:
        raise ValueError("empty design name")
    if sec not in ("seg0", "data"):
        raise ValueError(f"invalid L36 section: {sec!r}")
    if kind not in ("guard", "site", "label"):
        raise ValueError(f"invalid L36 row kind: {kind!r}")
    off_i = _parse_strict_int(off, min_val=0, label="offset")
    ln_i = _parse_strict_int(ln, min_val=1, max_val=16, label="length")
    if not isinstance(hex_bytes, str):
        raise ValueError("hex_bytes must be a string")
    hx = hex_bytes.strip().lower()
    if len(hx) != 2 * ln_i or not _RAW_HEX_LOWER_RE.match(hx):
        raise ValueError(f"invalid hex payload for L36 {design} {sec} {kind} 0x{off_i:x}:{ln_i}")
    payload = f"{READBACK_DIGEST_DOMAIN}|L36|{design}|{sec}|{kind}|0x{off_i:x}|{ln_i}|{hx}"
    return _sha256(payload.encode("ascii"))


def compute_l18_row_digest(design: str, tag: str, idx: int, kind: str, off: int, ln: int, hex_bytes: str) -> str:
    """Compute canonical domain-separated SHA-256 digest for one L18 guard/site row (zero raw bytes)."""
    if not isinstance(design, str) or not design:
        raise ValueError("empty design name")
    if tag not in ("av", "lm", "ld"):
        raise ValueError(f"invalid L18 tag: {tag!r}")
    if kind not in ("guard", "site"):
        raise ValueError(f"invalid L18 row kind: {kind!r}")
    idx_i = _parse_strict_int(idx, min_val=0, label="index")
    off_i = _parse_strict_int(off, min_val=0, label="offset")
    ln_i = _parse_strict_int(ln, min_val=1, max_val=16, label="length")
    if not isinstance(hex_bytes, str):
        raise ValueError("hex_bytes must be a string")
    hx = hex_bytes.strip().lower()
    if len(hx) != 2 * ln_i or not _RAW_HEX_LOWER_RE.match(hx):
        raise ValueError(f"invalid hex payload for L18 {design} {tag}[{idx_i}] {kind} 0x{off_i:x}:{ln_i}")
    payload = f"{READBACK_DIGEST_DOMAIN}|L18|{design}|{tag}|{idx_i}|{kind}|0x{off_i:x}|{ln_i}|{hx}"
    return _sha256(payload.encode("ascii"))


def compute_l36_ptr_digest(design: str, va: int, rel_target: int, *, kind: str = "ptr") -> str:
    """Compute canonical domain-separated SHA-256 digest for an L36 ptr/relptr stock relative target (0 for NULL)."""
    if not isinstance(design, str) or not design:
        raise ValueError("empty design name")
    if kind not in ("ptr", "relptr"):
        raise ValueError(f"invalid L36 pointer kind: {kind!r}")
    va_i = _parse_strict_int(va, min_val=0, label="va")
    rel_i = _parse_strict_int(rel_target, min_val=0, label="rel_target")
    payload = f"{READBACK_DIGEST_DOMAIN}|L36|{design}|{kind}|0x{va_i:x}|0x{rel_i:x}"
    return _sha256(payload.encode("ascii"))


def compute_l36_libobj_hook_digest(design: str, hook_name: str, rel_target: int) -> str:
    """Compute canonical domain-separated SHA-256 digest for one L36 libObj hook stock relative target."""
    if not isinstance(design, str) or not design:
        raise ValueError("empty design name")
    if hook_name not in ("is_dirty", "preswap"):
        raise ValueError(f"invalid libObj hook name: {hook_name!r}")
    rel_i = _parse_strict_int(rel_target, min_val=0, label="rel_target")
    payload = f"{READBACK_DIGEST_DOMAIN}|L36|{design}|libobj|{hook_name}|0x{rel_i:x}"
    return _sha256(payload.encode("ascii"))


def compute_l36_libobj_guard_digest(design: str, guard_name: str, off: int, ln: int, hex_bytes: str) -> str:
    """Compute canonical domain-separated SHA-256 digest for one L36 libObj guard row (zero raw bytes)."""
    if not isinstance(design, str) or not design:
        raise ValueError("empty design name")
    if guard_name not in LIBOBJ_GUARD_NAMES:
        raise ValueError(f"invalid libObj guard name: {guard_name!r}")
    off_i = _parse_strict_int(off, min_val=0, label="offset")
    ln_i = _parse_strict_int(ln, min_val=1, max_val=64, label="length")
    if not isinstance(hex_bytes, str):
        raise ValueError("hex_bytes must be a string")
    hx = hex_bytes.strip().lower()
    if len(hx) != 2 * ln_i or not _RAW_HEX_LOWER_RE.match(hx):
        raise ValueError(f"invalid hex payload for L36 {design} libobj_guard {guard_name} 0x{off_i:x}:{ln_i}")
    payload = f"{READBACK_DIGEST_DOMAIN}|L36|{design}|libobj_guard|{guard_name}|0x{off_i:x}|{ln_i}|{hx}"
    return _sha256(payload.encode("ascii"))


def _parse_byte_row_pin_dict(row: dict[str, Any], ln: int, label: str) -> dict[str, str]:
    pin: dict[str, str] = {}
    has_sha = "sha256" in row
    has_row_sha = "row_sha256" in row
    if has_sha and has_row_sha:
        d1 = _parse_sha256_pin(row["sha256"], f"{label} sha256")
        d2 = _parse_sha256_pin(row["row_sha256"], f"{label} row_sha256")
        if d1 != d2:
            raise ValueError(f"conflicting sha256 and row_sha256 aliases for {label}")
        pin["sha256"] = d1
    elif has_sha:
        pin["sha256"] = _parse_sha256_pin(row["sha256"], label)
    elif has_row_sha:
        pin["sha256"] = _parse_sha256_pin(row["row_sha256"], label)
    if "value_sha256" in row:
        pin["value_sha256"] = _parse_sha256_pin(row["value_sha256"], f"{label} value_sha256")
    if "expected_hex" in row:
        raw_hx = row["expected_hex"]
        if not isinstance(raw_hx, str):
            raise ValueError(f"invalid {label} expected_hex")
        hx = raw_hx.strip().lower()
        if len(hx) != 2 * ln or not _RAW_HEX_LOWER_RE.match(hx):
            raise ValueError(f"malformed {label} expected_hex (expected {2 * ln} hex chars)")
        pin["expected_hex"] = hx
    if not pin:
        raise ValueError(f"missing reference digest for {label}")
    return pin


def _parse_l36_byte_spec_rows(rows: Any, kind: str) -> tuple[list[tuple[str, int, int]], dict[tuple[str, int, int], dict[str, str]]]:
    if not isinstance(rows, list):
        raise ValueError(f"expected list for L36 {kind}")
    idents: list[tuple[str, int, int]] = []
    pins: dict[tuple[str, int, int], dict[str, str]] = {}
    for entry in rows:
        if isinstance(entry, (list, tuple)):
            if len(entry) != 4:
                raise ValueError(f"missing or malformed reference digest in L36 {kind} entry")
            sec_raw, off_raw, ln_raw, dig_raw = entry
            sec = str(sec_raw)
            if sec not in ("seg0", "data"):
                raise ValueError(f"invalid L36 {kind} section: {sec!r}")
            off = _parse_hex_offset(off_raw)
            ln = _parse_strict_int(ln_raw, min_val=1, max_val=16, label=f"L36 {kind} length")
            pin = {"sha256": _parse_sha256_pin(dig_raw, f"L36 {kind} {sec}@0x{off:x}:{ln}")}
        elif isinstance(entry, dict):
            def _chk_sec(v: Any) -> str:
                if not isinstance(v, str) or v not in ("seg0", "data"):
                    raise ValueError(f"invalid L36 {kind} section: {v!r}")
                return v
            sec = _resolve_unique_alias(entry, ("sec", "section"), _chk_sec, f"L36 {kind} section")
            off = _resolve_unique_alias(entry, ("off", "offset", "addr"), _parse_hex_offset, f"L36 {kind} offset")
            ln = _resolve_unique_alias(
                entry,
                ("len", "length"),
                lambda v: _parse_strict_int(v, min_val=1, max_val=16, label=f"L36 {kind} length"),
                f"L36 {kind} length",
            )
            pin = _parse_byte_row_pin_dict(entry, ln, f"L36 {kind} {sec}@0x{off:x}:{ln}")
        else:
            raise ValueError(f"malformed L36 {kind} entry: {entry!r}")
        ident = (sec, off, ln)
        idents.append(ident)
        pins[ident] = pin
    return idents, pins


def _parse_l18_byte_spec_rows(rows: Any, kind: str) -> tuple[list[tuple[str, int, int, int]], dict[tuple[str, int, int, int], dict[str, str]]]:
    if not isinstance(rows, list):
        raise ValueError(f"expected list for L18 {kind}")
    idents: list[tuple[str, int, int, int]] = []
    pins: dict[tuple[str, int, int, int], dict[str, str]] = {}
    for entry in rows:
        if isinstance(entry, (list, tuple)):
            if len(entry) != 5:
                raise ValueError(f"missing or malformed reference digest in L18 {kind} entry")
            tag_raw, idx_raw, off_raw, ln_raw, dig_raw = entry
            tag = str(tag_raw)
            if tag not in ("av", "lm", "ld"):
                raise ValueError(f"invalid L18 {kind} tag: {tag!r}")
            idx = _parse_strict_int(idx_raw, min_val=0, label=f"L18 {kind} index")
            off = _parse_hex_offset(off_raw)
            ln = _parse_strict_int(ln_raw, min_val=1, max_val=16, label=f"L18 {kind} length")
            pin = {"sha256": _parse_sha256_pin(dig_raw, f"L18 {kind} {tag}[{idx}]@0x{off:x}:{ln}")}
        elif isinstance(entry, dict):
            def _chk_tag(v: Any) -> str:
                if not isinstance(v, str) or v not in ("av", "lm", "ld"):
                    raise ValueError(f"invalid L18 {kind} tag: {v!r}")
                return v
            tag = _resolve_unique_alias(entry, ("tag",), _chk_tag, f"L18 {kind} tag")
            idx = _resolve_unique_alias(
                entry,
                ("idx", "index"),
                lambda v: _parse_strict_int(v, min_val=0, label=f"L18 {kind} index"),
                f"L18 {kind} index",
            )
            off = _resolve_unique_alias(entry, ("off", "offset", "addr"), _parse_hex_offset, f"L18 {kind} offset")
            ln = _resolve_unique_alias(
                entry,
                ("len", "length"),
                lambda v: _parse_strict_int(v, min_val=1, max_val=16, label=f"L18 {kind} length"),
                f"L18 {kind} length",
            )
            pin = _parse_byte_row_pin_dict(entry, ln, f"L18 {kind} {tag}[{idx}]@0x{off:x}:{ln}")
        else:
            raise ValueError(f"malformed L18 {kind} entry: {entry!r}")
        ident = (tag, idx, off, ln)
        idents.append(ident)
        pins[ident] = pin
    return idents, pins


def _parse_rel_ptr_pin_dict(row: dict[str, Any], label: str) -> dict[str, Any]:
    pin: dict[str, Any] = {}
    has_sha = "sha256" in row
    has_row_sha = "row_sha256" in row
    if has_sha and has_row_sha:
        d1 = _parse_sha256_pin(row["sha256"], f"{label} sha256")
        d2 = _parse_sha256_pin(row["row_sha256"], f"{label} row_sha256")
        if d1 != d2:
            raise ValueError(f"conflicting sha256 and row_sha256 aliases for {label}")
        pin["sha256"] = d1
    elif has_sha:
        pin["sha256"] = _parse_sha256_pin(row["sha256"], label)
    elif has_row_sha:
        pin["sha256"] = _parse_sha256_pin(row["row_sha256"], label)
    if "value_sha256" in row:
        pin["value_sha256"] = _parse_sha256_pin(row["value_sha256"], f"{label} value_sha256")
    rel_vals: list[int] = []
    for rel_k in ("expected_rel", "old_target", "expected_offset"):
        if rel_k in row:
            rel_vals.append(_parse_hex_offset(row[rel_k]))
    if rel_vals:
        if len(set(rel_vals)) != 1:
            raise ValueError(f"conflicting expected_rel aliases for {label}")
        pin["expected_rel"] = rel_vals[0]
    if not pin:
        raise ValueError(f"missing reference digest for {label}")
    return pin


def _parse_l36_ptr_spec_rows(rows: Any, kind: str) -> tuple[list[int], dict[int, dict[str, Any]]]:
    if not isinstance(rows, list):
        raise ValueError(f"expected list for L36 {kind}")
    vas: list[int] = []
    pins: dict[int, dict[str, Any]] = {}
    for entry in rows:
        if isinstance(entry, (list, tuple)):
            if len(entry) != 2:
                raise ValueError(f"missing or malformed reference digest in L36 {kind} entry")
            va = _parse_hex_offset(entry[0])
            pin: dict[str, Any] = {"sha256": _parse_sha256_pin(entry[1], f"L36 {kind} 0x{va:x}")}
        elif isinstance(entry, dict):
            va = _resolve_unique_alias(entry, ("va", "off", "offset", "addr"), _parse_hex_offset, f"L36 {kind} va")
            pin = _parse_rel_ptr_pin_dict(entry, f"L36 {kind} 0x{va:x}")
        else:
            raise ValueError(f"missing reference digest for L36 {kind} entry: {entry!r}")
        vas.append(va)
        pins[va] = pin
    return vas, pins


def _parse_libobj_hook_pins(hooks_spec: Any, design: str) -> dict[str, dict[str, Any]]:
    if not isinstance(hooks_spec, dict):
        raise ValueError(f"L36 {design} missing libobj_hooks reference digests")
    out: dict[str, dict[str, Any]] = {}
    for hook_name in ("is_dirty", "preswap"):
        if hook_name not in hooks_spec:
            raise ValueError(f"L36 {design} missing libobj_hooks.{hook_name} reference digest")
        val = hooks_spec[hook_name]
        if isinstance(val, str):
            out[hook_name] = {"sha256": _parse_sha256_pin(val, f"L36 libObj {hook_name}")}
        elif isinstance(val, dict):
            out[hook_name] = _parse_rel_ptr_pin_dict(val, f"L36 libObj {hook_name}")
        else:
            raise ValueError(f"L36 {design} invalid libobj_hooks.{hook_name} reference digest")
    extra = set(hooks_spec.keys()) - {"is_dirty", "preswap"}
    if extra:
        raise ValueError(f"L36 {design} unexpected libobj_hooks keys: {sorted(extra)}")
    return out


def _parse_libobj_guard_pins(guards_spec: Any, design: str) -> dict[tuple[str, int, int], dict[str, str]]:
    if not isinstance(guards_spec, list) or len(guards_spec) != len(LIBOBJ_GUARD_NAMES):
        raise ValueError(f"L36 {design} missing or incomplete libobj_guards reference digests (expected {len(LIBOBJ_GUARD_NAMES)})")
    out: dict[tuple[str, int, int], dict[str, str]] = {}
    seen_names: set[str] = set()
    for entry in guards_spec:
        if isinstance(entry, (list, tuple)):
            if len(entry) != 4:
                raise ValueError(f"L36 {design} malformed libobj_guards entry")
            name_raw, off_raw, ln_raw, dig_raw = entry
            if not isinstance(name_raw, str) or name_raw not in LIBOBJ_GUARD_NAMES:
                raise ValueError(f"L36 {design} invalid libobj_guards name: {name_raw!r}")
            off = _parse_hex_offset(off_raw)
            ln = _parse_strict_int(ln_raw, min_val=1, max_val=64, label=f"L36 libObj guard {name_raw} len")
            pin = {"sha256": _parse_sha256_pin(dig_raw, f"L36 libObj guard {name_raw}")}
        elif isinstance(entry, dict):
            name_raw = entry.get("name")
            if not isinstance(name_raw, str) or name_raw not in LIBOBJ_GUARD_NAMES:
                raise ValueError(f"L36 {design} invalid libobj_guards name: {name_raw!r}")
            off = _resolve_unique_alias(
                entry,
                ("off", "offset", "addr"),
                _parse_hex_offset,
                f"L36 libObj guard {name_raw} offset",
            )
            ln = _resolve_unique_alias(
                entry,
                ("len", "length"),
                lambda v: _parse_strict_int(v, min_val=1, max_val=64, label=f"L36 libObj guard {name_raw} len"),
                f"L36 libObj guard {name_raw} len",
            )
            pin = _parse_byte_row_pin_dict(entry, ln, f"L36 libObj guard {name_raw}")
        else:
            raise ValueError(f"L36 {design} malformed libobj_guards entry: {entry!r}")
        if name_raw in seen_names:
            raise ValueError(f"L36 {design} duplicate libobj_guards entry: {name_raw!r}")
        seen_names.add(name_raw)
        out[(name_raw, off, ln)] = pin
    if seen_names != set(LIBOBJ_GUARD_NAMES):
        raise ValueError(f"L36 {design} missing libobj_guards: {sorted(set(LIBOBJ_GUARD_NAMES) - seen_names)}")
    return out


def _verify_byte_row_pin(pin: dict[str, str], hex_s: str, domain_digest: str) -> bool:
    if not pin:
        return False
    if "sha256" in pin and domain_digest != pin["sha256"]:
        return False
    if "value_sha256" in pin and _sha256(bytes.fromhex(hex_s)) != pin["value_sha256"]:
        return False
    if "expected_hex" in pin and hex_s != pin["expected_hex"]:
        return False
    return True


def _verify_rel_ptr_pin(pin: dict[str, Any], rel_target: int, domain_digest: str) -> bool:
    if not pin:
        return False
    if isinstance(rel_target, bool) or not isinstance(rel_target, int) or not (0 <= rel_target < (1 << 64)):
        return False
    if "sha256" in pin and domain_digest != pin["sha256"]:
        return False
    if "value_sha256" in pin and _sha256(struct.pack("<Q", rel_target)) != pin["value_sha256"]:
        return False
    if "expected_rel" in pin and rel_target != pin["expected_rel"]:
        return False
    return True


def _fmt_l36_ident(ident: tuple[str, int, int]) -> str:
    sec, off, ln = ident
    return f"{sec}@0x{off:x}:{ln}"


def _fmt_l18_ident(ident: tuple[str, int, int, int]) -> str:
    tag, idx, off, ln = ident
    return f"{tag}[{idx}]@0x{off:x}:{ln}"


def _check_ascii_hygiene(buf: bytes, *, allow_tab: bool) -> tuple[bool, str]:
    for b in buf:
        if b == 0x0A:
            continue
        if allow_tab and b == 0x09:
            continue
        if b < 0x20 or b >= 0x7F:
            return False, f"disallowed byte 0x{b:02x}"
    return True, ""


def _validate_rx_mapping(lib_name: str, m_lo: int, m_hi: int, min_end_off: int = 0) -> tuple[bool, str]:
    if m_lo < 0x10000 or m_hi <= m_lo or m_hi >= (1 << 48):
        return False, f"out-of-range r-xp mapping for {lib_name}: 0x{m_lo:x}-0x{m_hi:x}"
    if (m_lo & 0xFFF) != 0 or (m_hi & 0xFFF) != 0:
        return False, f"unaligned r-xp mapping for {lib_name}: 0x{m_lo:x}-0x{m_hi:x}"
    span = m_hi - m_lo
    min_span = max(_MIN_LIBRARY_RX_SPAN.get(lib_name, 0x1000), min_end_off)
    if span < min_span:
        return False, f"implausibly small r-xp mapping for {lib_name}: span=0x{span:x} < min 0x{min_span:x}"
    return True, ""


def _audit_pre_section_problems(pre_bytes: bytes, level: int) -> tuple[bool, int, str]:
    """Strictly validate pre-section raw output:
      - ASCII hygiene (no NUL/CR/non-ASCII/control chars other than LF/TAB)
      - Exact leading 'readcheck 1 level <lv>\neuid 0\n'
      - Reject smuggled level headers / verdict / block / DIFFERS / write tokens
      - Scope benign '!! read failed -21' STRICTLY to '== file /proc/driver/pcie/<entry>' blocks!
    """
    ok_hyg, hyg_msg = _check_ascii_hygiene(pre_bytes, allow_tab=True)
    if not ok_hyg:
        return False, 0, hyg_msg
    expected_prefix = f"readcheck 1 level {level}\neuid 0\n".encode("ascii")
    if not pre_bytes.startswith(expected_prefix):
        return False, 0, "pre-section header/euid mismatch"
    rest = pre_bytes[len(expected_prefix):]
    if not rest:
        return True, 0, ""
    if _RAW_PRE_FORBIDDEN_RE.search(rest):
        m = _RAW_PRE_FORBIDDEN_RE.search(rest)
        return False, 0, f"forbidden token in pre-section: {m.group(0).decode('ascii', 'replace') if m else ''}"

    lines = rest.split(b"\n")
    if lines and lines[-1] == b"":
        lines = lines[:-1]
    if not lines or not _RAW_LEVEL1_SECTION_HEADER_RE.match(lines[0]):
        first = lines[0].decode("ascii", "replace")[:80] if lines else ""
        return False, 0, f"unexpected pre-section line outside level1() dump: {first!r}"

    open_file_block: str | None = None  # None | "file" | "pcie_file"
    in_dir_block = False
    benign_pcie_eisdir = 0
    for line in lines:
        if _RAW_LEVEL1_PCIE_FILE_HEADER_RE.fullmatch(line):
            if open_file_block is not None:
                return False, benign_pcie_eisdir, "unclosed == file block before next == file header"
            open_file_block = "pcie_file"
            in_dir_block = False
            continue
        if _RAW_LEVEL1_FILE_HEADER_RE.fullmatch(line):
            if open_file_block is not None:
                return False, benign_pcie_eisdir, "unclosed == file block before next == file header"
            open_file_block = "file"
            in_dir_block = False
            continue
        if _RAW_LEVEL1_DIR_HEADER_RE.fullmatch(line):
            if open_file_block is not None:
                return False, benign_pcie_eisdir, "unclosed == file block before == dir header"
            open_file_block = None
            in_dir_block = True
            continue
        if _RAW_LEVEL1_END_BYTES_RE.fullmatch(line):
            if open_file_block is None:
                return False, benign_pcie_eisdir, "unexpected == end bytes line outside == file block"
            open_file_block = None
            continue
        if line.startswith(b"== "):
            return False, benign_pcie_eisdir, f"unexpected == header in pre-section: {line.decode('ascii', 'replace')[:80]!r}"
        if open_file_block is None and not in_dir_block:
            return False, benign_pcie_eisdir, f"unexpected line outside open /proc|/sys block: {line.decode('ascii', 'replace')[:80]!r}"
        if b"!! " in line or line.startswith(b"!!"):
            if open_file_block == "pcie_file" and _RAW_LEVEL1_BENIGN_PCIE_EISDIR_RE.fullmatch(line):
                benign_pcie_eisdir += 1
            else:
                return False, benign_pcie_eisdir, line.decode("ascii", "replace")[:96]
    if open_file_block is not None:
        return False, benign_pcie_eisdir, "unclosed == file block missing == end <N> bytes trailer"
    return True, benign_pcie_eisdir, ""


def load_readback_expectations(path: Path | None = None) -> dict[tuple[int, str], dict[str, Any]]:
    """Load clean-room L18/L36 structural readback expectations keyed by (level, design)."""
    src_path = Path(path) if path is not None else DEFAULT_READBACK_EXPECTATIONS_PATH
    data = json.loads(src_path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError(f"readback expectations root must be a JSON object: {src_path}")
    entries = data["entries"] if ("entries" in data and isinstance(data["entries"], dict)) else data
    out: dict[tuple[int, str], dict[str, Any]] = {}
    for key, spec in entries.items():
        if not isinstance(key, str) or ":" not in key or not isinstance(spec, dict):
            raise ValueError(f"malformed readback expectation key/entry: {key!r}")
        lv_s, des = key.split(":", 1)
        lv = int(lv_s)
        if lv not in (18, 36):
            raise ValueError(f"unsupported readback expectation level {lv} for {des!r}")
        if spec.get("level") != lv or spec.get("design") != des:
            raise ValueError(f"mismatched level/design in readback expectation entry {key!r}")
        out[(lv, des)] = spec
    return out


def verify_raw_readback_guards_and_sites(
    level: int,
    design: str,
    raw_bytes: bytes | None,
    parsed_facts: dict[str, Any],
    expected_spec: dict[str, Any] | None,
    *,
    runtime_out: dict[str, Any] | None = None,
) -> tuple[bool, str]:
    """Independently verify raw readcheck_result.txt guard, site, label, pointer, relptr, libObj & tree identities and digests (strict fail-closed).

    Enforces a strict full-line grammar allowlist across the entire readback section, anchored trailer,
    ASCII hygiene, 4 KiB page-aligned library RX spans, cryptographic clean-room SHA-256 verification
    for every observed byte/pointer/relptr/libObj guard & hook, and exact parsed-fact consistency.
    When `runtime_out` is a dict, populates verified runtime address-space fingerprints on success.
    """
    if level not in (18, 36):
        return False, f"unsupported readback verification level L{level} for {design}"
    if not isinstance(design, str) or not design:
        return False, f"L{level} missing design name for readback verification"
    if expected_spec is None or not isinstance(expected_spec, dict):
        return False, f"L{level} {design} missing expected readback guard/site specification"
    if expected_spec.get("level") != level or expected_spec.get("design") != design:
        return (
            False,
            f"L{level} {design} expected spec mismatch "
            f"(got level={expected_spec.get('level')!r} design={expected_spec.get('design')!r})",
        )
    exp_lib = expected_spec.get("library")
    if not isinstance(exp_lib, str) or not exp_lib.strip():
        return False, f"L{level} {design} expected spec missing target library"
    exp_lib = exp_lib.strip()

    if not isinstance(raw_bytes, (bytes, bytearray)) or len(raw_bytes) == 0:
        return False, f"L{level} {design} missing raw readcheck_result.txt bytes"
    if not isinstance(parsed_facts, dict):
        return False, f"L{level} {design} missing parsed result facts"
    if parsed_facts.get("complete") is not True:
        return False, f"L{level} {design} parsed result not marked complete"
    if parsed_facts.get("header_ok") is not True:
        return False, f"L{level} {design} parsed result header_ok is not True"
    parsed_euid = parsed_facts.get("euid")
    if isinstance(parsed_euid, bool) or parsed_euid != 0:
        return False, f"L{level} {design} parsed euid={parsed_euid!r} != 0"

    raw = bytes(raw_bytes)
    parsed_sha = parsed_facts.get("sha256")
    if not isinstance(parsed_sha, str) or not _RAW_HEX64_RE.match(parsed_sha.lower()):
        return False, f"L{level} {design} missing or malformed parsed result sha256"
    if parsed_sha.lower() != _sha256(raw):
        return False, f"L{level} {design} raw readcheck_result.txt sha256 does not match parsed facts"

    head_re = re.compile(rb"\Areadcheck 1 level %d\neuid 0\n" % level)
    if not head_re.match(raw):
        return False, f"L{level} {design} raw readcheck_result.txt header or euid != 0 mismatch"

    done_m = _RAW_DONE_TRAILER_RE.search(raw)
    if not done_m or int(done_m.group(1)) != done_m.start(1):
        return False, f"L{level} {design} raw readcheck_result.txt missing or invalid completion trailer"

    for lv_m in _RAW_ANY_LEVEL_HEAD_RE.finditer(raw):
        seen_lv = int(lv_m.group(1))
        if seen_lv != level:
            return False, f"L{level} {design} raw output contains smuggled level {seen_lv} section header"

    if level == 36:
        heads = list(_RAW_L36_HEAD_RE.finditer(raw))
        if len(heads) != 1:
            return False, f"L36 {design} expected exactly 1 level 36 check header with library, found {len(heads)}"
        raw_des = heads[0].group(1).decode("ascii", "replace")
        raw_lib = heads[0].group(2).decode("ascii", "replace")
        if raw_des != design:
            return False, f"L36 {design} raw section design {raw_des!r} != expected {design!r}"
        if raw_lib != exp_lib:
            return False, f"L36 {design} raw section library {raw_lib!r} != expected {exp_lib!r}"

        pre = raw[: heads[0].start()]
        pre_ok, benign_pcie_eisdir, bad_pre_line = _audit_pre_section_problems(pre, level=36)
        if not pre_ok:
            return False, f"L36 {design} raw pre-section validation failed: {bad_pre_line!r}"
        parsed_problems = parsed_facts.get("problems")
        if not _is_exact_int(parsed_problems, benign_pcie_eisdir):
            return (
                False,
                f"L36 {design} parsed problems={parsed_problems!r} != expected {benign_pcie_eisdir}",
            )

        part = raw[heads[0].start() : done_m.start(0)]
        ok_hyg, hyg_msg = _check_ascii_hygiene(part, allow_tab=False)
        if not ok_hyg:
            return False, f"L36 {design} raw section failed ASCII hygiene: {hyg_msg}"
        if not part.endswith(b"\n"):
            return False, f"L36 {design} raw section missing trailing newline before trailer"
        part_lines = part[:-1].split(b"\n")
        if len(part_lines) < 3:
            return False, f"L36 {design} raw section truncated"

        exp_libs = [s.strip() for s in exp_lib.split(" + ") if s.strip()]
        if not exp_libs or len(exp_libs) != len(set(exp_libs)):
            return False, f"L36 {design} expected spec missing or duplicate target library list"
        has_libobj = "libObj.so" in exp_libs
        required_map_libs = list(exp_libs) + (["libsencore.so"] if has_libobj else [])

        # Parse & validate expected spec upfront (strict required keys: labels, relptrs, pointers, trees)
        try:
            if "labels" not in expected_spec:
                raise ValueError("missing required 'labels' key in L36 spec")
            if "relptrs" not in expected_spec:
                raise ValueError("missing required 'relptrs' key in L36 spec")
            if "pointers" not in expected_spec or not isinstance(expected_spec["pointers"], list):
                raise ValueError("missing expected pointers list")
            if "trees" not in expected_spec or not isinstance(expected_spec["trees"], list):
                raise ValueError("missing expected trees list")
            exp_guards, exp_guard_pins = _parse_l36_byte_spec_rows(expected_spec["guards"], "guard")
            exp_sites, exp_site_pins = _parse_l36_byte_spec_rows(expected_spec["sites"], "site")
            exp_labels, exp_label_pins = _parse_l36_byte_spec_rows(expected_spec["labels"], "label")
            exp_ptrs, exp_ptr_pins = _parse_l36_ptr_spec_rows(expected_spec["pointers"], "ptr")
            exp_relptrs, exp_relptr_pins = _parse_l36_ptr_spec_rows(expected_spec["relptrs"], "relptr")
            exp_trees = [
                (
                    _parse_hex_offset(cont),
                    _parse_strict_int(key, min_val=0, label="tree key"),
                    _parse_strict_int(old_val, label="tree old value"),
                )
                for cont, key, old_val in expected_spec["trees"]
            ]
            exp_ptr_count = _parse_strict_int(expected_spec.get("pointer_count", len(exp_ptrs)), min_val=0, label="pointer_count")
            exp_tree_count = _parse_strict_int(expected_spec.get("tree_count", len(exp_trees)), min_val=0, label="tree_count")
            exp_libobj_pins = _parse_libobj_hook_pins(expected_spec.get("libobj_hooks"), design) if has_libobj else {}
            exp_libobj_guard_pins = _parse_libobj_guard_pins(expected_spec.get("libobj_guards"), design) if has_libobj else {}
        except Exception as exc:
            return False, f"L36 {design} malformed expected spec: {exc}"

        if not has_libobj and (expected_spec.get("libobj_hooks") or expected_spec.get("libobj_guards")):
            return False, f"L36 {design} unexpected libobj_hooks/libobj_guards spec for non-libObj design"
        if len(exp_guards) == 0 or len(exp_guards) != len(set(exp_guards)):
            return False, f"L36 {design} invalid expected guard spec (empty or duplicate)"
        if len(exp_sites) != len(set(exp_sites)) or len(exp_labels) != len(set(exp_labels)):
            return False, f"L36 {design} invalid expected site/label spec (duplicate entries)"
        if len(exp_ptrs) != exp_ptr_count or len(exp_ptrs) != len(set(exp_ptrs)):
            return False, f"L36 {design} invalid expected pointer spec (count or duplicate mismatch)"
        if len(exp_relptrs) != len(set(exp_relptrs)):
            return False, f"L36 {design} invalid expected relptr spec (duplicate entries)"
        exp_tree_keys = [(c, k) for c, k, _v in exp_trees]
        if len(exp_trees) != exp_tree_count or len(exp_tree_keys) != len(set(exp_tree_keys)):
            return False, f"L36 {design} invalid expected tree spec (count or duplicate mismatch)"

        # Strict full-line allowlist pass over EVERY line in L36 part
        if not _RAW_L36_HEAD_RE.fullmatch(part_lines[0]):
            return False, f"L36 {design} malformed first line: {part_lines[0].decode('ascii', 'replace')!r}"
        if not _RAW_L36_VERDICT_EXACT_RE.fullmatch(part_lines[-1]):
            return False, f"L36 {design} raw verdict line is not exact READY: {part_lines[-1].decode('ascii', 'replace')!r}"

        lib_bases: dict[str, tuple[int, int]] = {}
        first_map_lib: str | None = None
        seen_guards: set[tuple[str, int, int]] = set()
        seen_sites: set[tuple[str, int, int]] = set()
        seen_labels: set[tuple[str, int, int]] = set()
        raw_ptr_obs: list[tuple[int, int]] = []
        raw_relptr_obs: list[tuple[int, int]] = []
        seen_tree_keys: set[tuple[int, int]] = set()
        seen_trees: set[tuple[int, int, int]] = set()
        seen_trees_with_nodes: set[tuple[int, int, int, int]] = set()
        seen_libobj_guards: set[tuple[str, int, int]] = set()
        lo_guards_ok = 0
        lo_ops_ptr: int | None = None
        lo_dirty_obs: list[tuple[int, int]] = []
        lo_preswap_obs: list[tuple[int, int]] = []
        no_block_lines = 0
        sites_summary_lines = 0

        n_seg0_labels = sum(1 for sec, _off, _ln in exp_labels if sec == "seg0")
        n_data_labels = sum(1 for sec, _off, _ln in exp_labels if sec == "data")
        base_stock_total = (
            len(exp_sites) + len(exp_ptrs) + len(exp_relptrs) + len(exp_trees) + (2 if has_libobj else 0)
        )
        # CMP2-H1: Accept ONLY the two exact deterministic (stock, label_slots_or_None) tuples:
        #   1) Custom loaders: (base_stock, n_seg0_labels + n_data_labels if > 0 else None)
        #   2) Upstream readcheck.c:3710 (counts data labels in n_stock, only seg0 labels in n_file):
        #      (base_stock + n_data_labels, n_seg0_labels if n_seg0_labels > 0 else None)
        allowed_sites_summaries: set[tuple[int, int | None]] = {
            (base_stock_total, (n_seg0_labels + n_data_labels) if (n_seg0_labels + n_data_labels) > 0 else None),
            (base_stock_total + n_data_labels, n_seg0_labels if n_seg0_labels > 0 else None),
        }

        for idx_ln, line in enumerate(part_lines[1:-1], start=1):
            if not line:
                return False, f"L36 {design} unexpected empty line at raw section line {idx_ln}"

            m_map = _RAW_L36_MAP_RE.fullmatch(line)
            if m_map:
                lib_nm = m_map.group(1).decode("ascii")
                if lib_nm not in required_map_libs:
                    return False, f"L36 {design} unexpected foreign mapping line for {lib_nm!r}"
                if lib_nm in lib_bases:
                    return False, f"L36 {design} duplicate r-xp mapping line for {lib_nm!r}"
                if first_map_lib is None:
                    first_map_lib = lib_nm
                m_lo = int(m_map.group(2), 16)
                m_hi = int(m_map.group(3), 16)
                lib_bases[lib_nm] = (m_lo, m_hi)
                continue

            m_row = _RAW_L36_ROW_RE.fullmatch(line)
            if m_row:
                sec = m_row.group(1).decode("ascii")
                kind_b = m_row.group(2)
                off = int(m_row.group(3), 16)
                ln = int(m_row.group(4))
                state_b = m_row.group(5)
                hex_b = m_row.group(6)
                if ln < 1 or ln > 16 or len(hex_b) != 2 * ln:
                    return False, f"L36 {design} missing or truncated hex payload on {sec} {kind_b.decode()} 0x{off:x}"
                hex_s = hex_b.decode("ascii")
                ident = (sec, off, ln)
                if kind_b == b"guard":
                    if state_b != b"SAME":
                        return False, f"L36 {design} guard {_fmt_l36_ident(ident)} state={state_b.decode()} != SAME"
                    if ident in seen_guards:
                        return False, f"L36 {design} duplicate guard row {_fmt_l36_ident(ident)}"
                    pin = exp_guard_pins.get(ident)
                    if pin is not None:
                        got_dig = compute_l36_row_digest(design, sec, "guard", off, ln, hex_s)
                        if not _verify_byte_row_pin(pin, hex_s, got_dig):
                            return (
                                False,
                                f"L36 {design} guard {_fmt_l36_ident(ident)} observed value digest mismatch despite SAME label",
                            )
                    seen_guards.add(ident)
                else:
                    if state_b != b"STOCK":
                        return False, f"L36 {design} site {_fmt_l36_ident(ident)} state={state_b.decode()} != STOCK"
                    if ident in seen_sites:
                        return False, f"L36 {design} duplicate site row {_fmt_l36_ident(ident)}"
                    pin = exp_site_pins.get(ident)
                    if pin is not None:
                        got_dig = compute_l36_row_digest(design, sec, "site", off, ln, hex_s)
                        if not _verify_byte_row_pin(pin, hex_s, got_dig):
                            return (
                                False,
                                f"L36 {design} site {_fmt_l36_ident(ident)} observed value digest mismatch despite STOCK label",
                            )
                    seen_sites.add(ident)
                continue

            m_lbl = _RAW_L36_LABEL_RE.fullmatch(line)
            if m_lbl:
                sec = m_lbl.group(1).decode("ascii")
                off = int(m_lbl.group(2), 16)
                ln = int(m_lbl.group(3))
                hex_b = m_lbl.group(4)
                if ln < 1 or ln > 16 or len(hex_b) != 2 * ln:
                    return False, f"L36 {design} missing or truncated hex payload on {sec} label 0x{off:x}"
                ident = (sec, off, ln)
                if ident in seen_labels:
                    return False, f"L36 {design} duplicate label row {_fmt_l36_ident(ident)}"
                hex_s = hex_b.decode("ascii")
                pin = exp_label_pins.get(ident)
                if pin is not None:
                    got_dig = compute_l36_row_digest(design, sec, "label", off, ln, hex_s)
                    if not _verify_byte_row_pin(pin, hex_s, got_dig):
                        return (
                            False,
                            f"L36 {design} label {_fmt_l36_ident(ident)} observed value digest mismatch despite FILE label",
                        )
                seen_labels.add(ident)
                continue

            m_ptr = _RAW_L36_PTR_RE.fullmatch(line)
            if m_ptr:
                raw_ptr_obs.append((int(m_ptr.group(1), 16), int(m_ptr.group(2), 16)))
                continue

            m_rptr = _RAW_L36_RELPTR_RE.fullmatch(line)
            if m_rptr:
                raw_relptr_obs.append((int(m_rptr.group(1), 16), int(m_rptr.group(2), 16)))
                continue

            m_tree = _RAW_L36_TREE_RE.fullmatch(line)
            if m_tree:
                cont_i = int(m_tree.group(1), 16)
                key_i = int(m_tree.group(2))
                node_i = int(m_tree.group(3), 16)
                val_i = int(m_tree.group(4))
                if node_i < 0x10000 or node_i >= (1 << 48) or (node_i & 7) != 0:
                    return False, f"L36 {design} invalid tree node address 0x{node_i:x} on 0x{cont_i:x} key={key_i}"
                if (cont_i, key_i) in seen_tree_keys:
                    return False, f"L36 {design} duplicate tree row 0x{cont_i:x} key={key_i}"
                seen_tree_keys.add((cont_i, key_i))
                seen_trees.add((cont_i, key_i, val_i))
                seen_trees_with_nodes.add((cont_i, key_i, node_i, val_i))
                continue

            if line == b"no block in place":
                no_block_lines += 1
                if no_block_lines > 1:
                    return False, f"L36 {design} duplicate 'no block in place' line"
                continue

            m_sum = _RAW_L36_SITES_SUMMARY_RE.fullmatch(line)
            if m_sum:
                sites_summary_lines += 1
                if sites_summary_lines > 1:
                    return False, f"L36 {design} duplicate sites summary line"
                sum_stock = int(m_sum.group(1))
                sum_file_opt = int(m_sum.group(2)) if m_sum.group(2) is not None else None
                if (sum_stock, sum_file_opt) not in allowed_sites_summaries:
                    return (
                        False,
                        f"L36 {design} contradictory sites summary: (stock={sum_stock}, labels={sum_file_opt}) "
                        f"not in allowed {sorted(allowed_sites_summaries)}",
                    )
                continue

            if design == "stills_fx_c2_v1":
                m_sfx = _RAW_L36_STILLS_FX_SUMMARY_RE.fullmatch(line)
                if m_sfx:
                    sites_summary_lines += 1
                    if sites_summary_lines > 1:
                        return False, f"L36 {design} duplicate sites summary line"
                    sfx_stock = int(m_sfx.group(1))
                    if sfx_stock not in (base_stock_total, base_stock_total + n_data_labels):
                        return (
                            False,
                            f"L36 {design} contradictory stills_fx sites summary: stock={sfx_stock} "
                            f"not in {(base_stock_total, base_stock_total + n_data_labels)}",
                        )
                    continue

            if has_libobj:
                m_lg = _RAW_L36_LIBOBJ_GUARD_RE.fullmatch(line)
                if m_lg:
                    gname = m_lg.group(1).decode("ascii")
                    goff = int(m_lg.group(2), 16)
                    glen = int(m_lg.group(3))
                    ghex_b = m_lg.group(4)
                    if glen < 1 or glen > 64 or len(ghex_b) != 2 * glen:
                        return False, f"L36 {design} truncated hex on libObj guard {gname}"
                    gident = (gname, goff, glen)
                    if gident in seen_libobj_guards:
                        return False, f"L36 {design} duplicate libObj guard row {gname}"
                    gpin = exp_libobj_guard_pins.get(gident)
                    if gpin is None:
                        return False, f"L36 {design} unexpected libObj guard identity {gname}@0x{goff:x}:{glen}"
                    ghex_s = ghex_b.decode("ascii")
                    gdig = compute_l36_libobj_guard_digest(design, gname, goff, glen, ghex_s)
                    if not _verify_byte_row_pin(gpin, ghex_s, gdig):
                        return (
                            False,
                            f"L36 {design} libObj guard {gname} observed bytes digest mismatch despite SAME label",
                        )
                    seen_libobj_guards.add(gident)
                    continue

                m_gsum = _RAW_L36_LIBOBJ_GUARDS_RE.fullmatch(line)
                if m_gsum:
                    lo_guards_ok += 1
                    lo_ops_ptr = int(m_gsum.group(1), 16)
                    continue

                m_d = _RAW_L36_LIBOBJ_DIRTY_RE.fullmatch(line)
                if m_d:
                    lo_dirty_obs.append((int(m_d.group(1), 16), int(m_d.group(2), 16)))
                    continue

                m_p = _RAW_L36_LIBOBJ_PRESWAP_RE.fullmatch(line)
                if m_p:
                    lo_preswap_obs.append((int(m_p.group(1), 16), int(m_p.group(2), 16)))
                    continue

            if re.search(rb"\b(?:UNREAD|UNREADABLE|DIFFERS|TARGET|OTHER|RUNTIME|NOT FOUND|UNMAPPED|unreadable)\b", line):
                return False, f"L36 {design} raw section contains mismatch/unread line: {line.decode('ascii', 'replace')!r}"
            return False, f"L36 {design} disallowed or malformed raw line: {line.decode('ascii', 'replace')!r}"

        if sites_summary_lines != 1:
            return False, f"L36 {design} missing required sites summary line (found {sites_summary_lines})"
        if design in _L36_NO_BLOCK_OPTIONAL_DESIGNS:
            if no_block_lines not in (0, 1):
                return False, f"L36 {design} invalid 'no block in place' line count ({no_block_lines})"
        elif no_block_lines != 1:
            return False, f"L36 {design} missing required 'no block in place' confirmation"

        # Validate every required r-xp library mapping (primary first, page-aligned, canonical bounds, realistic RX span, pairwise disjoint)
        if first_map_lib != exp_libs[0]:
            return False, f"L36 {design} first r-xp mapping line was {first_map_lib!r}, expected primary {exp_libs[0]!r}"
        max_seg0_end = max(
            (off + ln for sec, off, ln in (*exp_guards, *exp_sites, *exp_labels) if sec == "seg0"),
            default=0,
        )
        for lib_nm in required_map_libs:
            if lib_nm not in lib_bases:
                return False, f"L36 {design} raw output missing r-xp mapping line for {lib_nm}"
            m_lo, m_hi = lib_bases[lib_nm]
            min_end = max_seg0_end if lib_nm == exp_libs[0] else (0x174000 if lib_nm == "libObj.so" else 0)
            ok_map, map_msg = _validate_rx_mapping(lib_nm, m_lo, m_hi, min_end_off=min_end)
            if not ok_map:
                return False, f"L36 {design} {map_msg}"
        lib_items = list(lib_bases.items())
        for idx_a in range(len(lib_items)):
            nm_a, (lo_a, hi_a) = lib_items[idx_a]
            for idx_b in range(idx_a + 1, len(lib_items)):
                nm_b, (lo_b, hi_b) = lib_items[idx_b]
                if not (hi_a <= lo_b or hi_b <= lo_a):
                    return (
                        False,
                        f"L36 {design} overlapping RX mappings: {nm_a} 0x{lo_a:x}-0x{hi_a:x} overlaps {nm_b} 0x{lo_b:x}-0x{hi_b:x}",
                    )
        primary_lo, primary_hi = lib_bases[exp_libs[0]]

        if has_libobj:
            libobj_lo, libobj_hi = lib_bases["libObj.so"]
            if seen_libobj_guards != set(exp_libobj_guard_pins.keys()):
                missing_lg = sorted(set(exp_libobj_guard_pins.keys()) - seen_libobj_guards)
                return False, f"L36 {design} missing libObj guard byte rows: {[x[0] for x in missing_lg]}"
            if lo_guards_ok != 1 or lo_ops_ptr is None:
                return False, f"L36 {design} expected exactly 1 '  libObj guards SAME, ops_ptr=...' line, found {lo_guards_ok}"
            if lo_ops_ptr < 0x10000 or lo_ops_ptr >= (1 << 48) or (lo_ops_ptr & 7) != 0:
                return False, f"L36 {design} invalid libObj ops_ptr=0x{lo_ops_ptr:x}"
            if len(lo_dirty_obs) != 1:
                return False, f"L36 {design} expected exactly 1 '  libObj ops[+0x20] is_dirty ... STOCK' line, found {len(lo_dirty_obs)}"
            if len(lo_preswap_obs) != 1:
                return False, f"L36 {design} expected exactly 1 '  libObj ops[+0xc8] preswap ... STOCK' line, found {len(lo_preswap_obs)}"
            for hook_name, expected_off, (slot_addr, fn_val) in (
                ("is_dirty", 0x20, lo_dirty_obs[0]),
                ("preswap", 0xC8, lo_preswap_obs[0]),
            ):
                if slot_addr != lo_ops_ptr + expected_off:
                    return (
                        False,
                        f"L36 {design} libObj {hook_name} slot 0x{slot_addr:x} != ops_ptr+0x{expected_off:x}",
                    )
                if not (libobj_lo < fn_val < libobj_hi):
                    return (
                        False,
                        f"L36 {design} libObj {hook_name} target 0x{fn_val:x} outside libObj.so r-xp range 0x{libobj_lo:x}-0x{libobj_hi:x}",
                    )
                rel_fn = fn_val - libobj_lo
                got_dig = compute_l36_libobj_hook_digest(design, hook_name, rel_fn)
                if not _verify_rel_ptr_pin(exp_libobj_pins[hook_name], rel_fn, got_dig):
                    return (
                        False,
                        f"L36 {design} libObj {hook_name} observed stock target digest mismatch",
                    )

        # Verify ptr and relptr digests against verified primary_lo
        seen_ptrs: set[int] = set()
        for va, val in raw_ptr_obs:
            if va in seen_ptrs:
                return False, f"L36 {design} duplicate pointer row 0x{va:x}"
            if val == 0:
                rel_target = 0
            elif primary_lo < val < (1 << 48):
                rel_target = val - primary_lo
            else:
                return False, f"L36 {design} pointer 0x{va:x} value 0x{val:x} invalid relative to base 0x{primary_lo:x}"
            ptr_pin = exp_ptr_pins.get(va)
            if ptr_pin is not None:
                got_dig = compute_l36_ptr_digest(design, va, rel_target, kind="ptr")
                if not _verify_rel_ptr_pin(ptr_pin, rel_target, got_dig):
                    return (
                        False,
                        f"L36 {design} pointer 0x{va:x} observed value digest mismatch despite STOCK label",
                    )
            seen_ptrs.add(va)

        seen_relptrs: set[int] = set()
        for va, val in raw_relptr_obs:
            if va in seen_relptrs:
                return False, f"L36 {design} duplicate relptr row 0x{va:x}"
            if val == 0:
                rel_target = 0
            elif primary_lo < val < (1 << 48):
                rel_target = val - primary_lo
            else:
                return False, f"L36 {design} relptr 0x{va:x} value 0x{val:x} invalid relative to base 0x{primary_lo:x}"
            rp_pin = exp_relptr_pins.get(va)
            if rp_pin is not None:
                got_dig = compute_l36_ptr_digest(design, va, rel_target, kind="relptr")
                if not _verify_rel_ptr_pin(rp_pin, rel_target, got_dig):
                    return (
                        False,
                        f"L36 {design} relptr 0x{va:x} observed value digest mismatch despite STOCK label",
                    )
            seen_relptrs.add(va)

        # Cross-check parsed level3638 facts strictly (including write-side fields!)
        f36 = parsed_facts.get("level3638")
        if not isinstance(f36, dict):
            return False, f"L36 {design} missing parsed level3638 facts"
        if f36.get("verb") != "check (read-only)":
            return False, f"L36 {design} parsed verb {f36.get('verb')!r} != 'check (read-only)'"
        if f36.get("design") != design:
            return False, f"L36 {design} parsed design {f36.get('design')!r} != {design!r}"
        if f36.get("library") != exp_lib:
            return False, f"L36 {design} parsed library {f36.get('library')!r} != {exp_lib!r}"
        f36_map = f36.get("mapping")
        if (
            not isinstance(f36_map, dict)
            or f36_map.get("permissions") != "r-xp"
            or not f36_map.get("start")
            or not f36_map.get("end")
        ):
            return False, f"L36 {design} parsed mapping missing or non-r-xp: {f36_map!r}"
        try:
            if _parse_hex_offset(f36_map.get("start")) != primary_lo or _parse_hex_offset(f36_map.get("end")) != primary_hi:
                return False, f"L36 {design} parsed mapping {f36_map!r} does not match raw {exp_libs[0]} mapping"
        except Exception as exc:
            return False, f"L36 {design} malformed parsed mapping range: {exc}"
        if f36.get("verdict") != "READY":
            return False, f"L36 {design} parsed verdict {f36.get('verdict')!r} != 'READY'"
        for bad_k in (
            "problems", "not_stock", "block", "done", "undone", "undo_incomplete",
            "written", "refused", "nothing_to_do", "put_back_by_the_undo",
            "block_made", "checks_passed",
        ):
            if f36.get(bad_k):
                return False, f"L36 {design} parsed facts report disallowed field {bad_k}={f36.get(bad_k)!r}"

        exp_guards_set = set(exp_guards)
        missing_g = [g for g in exp_guards if g not in seen_guards]
        extra_g = sorted(seen_guards - exp_guards_set)
        if missing_g or extra_g or len(seen_guards) != len(exp_guards):
            return (
                False,
                f"L36 {design} guard identity/count mismatch "
                f"(seen={len(seen_guards)} expected={len(exp_guards)} "
                f"missing={[_fmt_l36_ident(g) for g in missing_g[:4]]} "
                f"extra={[_fmt_l36_ident(g) for g in extra_g[:4]]})",
            )
        parsed_guards = f36.get("guards")
        if (
            not isinstance(parsed_guards, dict)
            or not _is_exact_int(parsed_guards.get("same"), len(exp_guards))
            or not _is_exact_int(parsed_guards.get("differs"), 0)
        ):
            return (
                False,
                f"L36 {design} parsed guard counts {parsed_guards!r} != expected same={len(exp_guards)}, differs=0",
            )

        exp_sites_set = set(exp_sites)
        missing_s = [s for s in exp_sites if s not in seen_sites]
        extra_s = sorted(seen_sites - exp_sites_set)
        if missing_s or extra_s or len(seen_sites) != len(exp_sites):
            return (
                False,
                f"L36 {design} site identity/count mismatch "
                f"(seen={len(seen_sites)} expected={len(exp_sites)} "
                f"missing={[_fmt_l36_ident(s) for s in missing_s[:4]]} "
                f"extra={[_fmt_l36_ident(s) for s in extra_s[:4]]})",
            )
        parsed_sites = f36.get("sites")
        if (
            not isinstance(parsed_sites, dict)
            or not _is_exact_int(parsed_sites.get("stock"), len(exp_sites))
            or not _is_exact_int(parsed_sites.get("target"), 0)
            or not _is_exact_int(parsed_sites.get("other"), 0)
        ):
            return (
                False,
                f"L36 {design} parsed site counts {parsed_sites!r} != expected stock={len(exp_sites)}",
            )

        exp_labels_set = set(exp_labels)
        if seen_labels != exp_labels_set or len(seen_labels) != len(exp_labels):
            return (
                False,
                f"L36 {design} label identity/count mismatch (seen={len(seen_labels)} expected={len(exp_labels)})",
            )
        parsed_labels = f36.get("labels")
        if (
            not isinstance(parsed_labels, dict)
            or not _is_exact_int(parsed_labels.get("file"), len(exp_labels))
            or not _is_exact_int(parsed_labels.get("runtime"), 0)
            or not _is_exact_int(parsed_labels.get("other"), 0)
        ):
            return False, f"L36 {design} parsed label counts {parsed_labels!r} != expected file={len(exp_labels)}"

        exp_ptrs_set = set(exp_ptrs)
        if seen_ptrs != exp_ptrs_set or len(seen_ptrs) != len(exp_ptrs):
            missing_p = [f"0x{va:x}" for va in exp_ptrs if va not in seen_ptrs]
            extra_p = [f"0x{va:x}" for va in sorted(seen_ptrs - exp_ptrs_set)]
            return (
                False,
                f"L36 {design} pointer identity/count mismatch "
                f"(seen={len(seen_ptrs)} expected={len(exp_ptrs)} missing={missing_p[:4]} extra={extra_p[:4]})",
            )
        parsed_ptrs = f36.get("pointers")
        if (
            not isinstance(parsed_ptrs, dict)
            or not _is_exact_int(parsed_ptrs.get("stock"), len(exp_ptrs))
            or not _is_exact_int(parsed_ptrs.get("target"), 0)
            or not _is_exact_int(parsed_ptrs.get("other"), 0)
        ):
            return False, f"L36 {design} parsed pointer counts {parsed_ptrs!r} != expected stock={len(exp_ptrs)}"

        exp_relptrs_set = set(exp_relptrs)
        if seen_relptrs != exp_relptrs_set or len(seen_relptrs) != len(exp_relptrs):
            missing_rp = [f"0x{va:x}" for va in exp_relptrs if va not in seen_relptrs]
            extra_rp = [f"0x{va:x}" for va in sorted(seen_relptrs - exp_relptrs_set)]
            return (
                False,
                f"L36 {design} relptr identity/count mismatch "
                f"(seen={len(seen_relptrs)} expected={len(exp_relptrs)} missing={missing_rp[:4]} extra={extra_rp[:4]})",
            )

        exp_trees_set = set(exp_trees)
        if seen_trees != exp_trees_set or len(seen_trees) != len(exp_trees):
            return (
                False,
                f"L36 {design} tree identity/value mismatch (seen={len(seen_trees)} expected={len(exp_trees)})",
            )
        parsed_trees = f36.get("trees")
        if not isinstance(parsed_trees, list) or len(parsed_trees) != len(exp_trees):
            return False, f"L36 {design} parsed trees count does not match expected {len(exp_trees)}"
        try:
            parsed_tree_quads: set[tuple[int, int, int, int]] = set()
            for t in parsed_trees:
                if not isinstance(t, dict) or t.get("state") != "STOCK":
                    raise ValueError("non-STOCK or malformed parsed tree entry")
                if "node" not in t or t["node"] is None:
                    raise ValueError("missing parsed tree node address")
                p_node = _parse_hex_offset(t["node"])
                if p_node < 0x10000 or p_node >= (1 << 48) or (p_node & 7) != 0:
                    raise ValueError(f"invalid parsed tree node 0x{p_node:x}")
                parsed_tree_quads.add((
                    _parse_hex_offset(t["container"]),
                    _parse_strict_int(t["key"], min_val=0, label="parsed tree key"),
                    p_node,
                    _parse_strict_int(t["value"], label="parsed tree value"),
                ))
        except Exception as exc:
            return False, f"L36 {design} malformed parsed tree entry: {exc}"
        if parsed_tree_quads != seen_trees_with_nodes:
            return False, f"L36 {design} parsed trees do not match raw STOCK tree identities/nodes/values"

        if isinstance(runtime_out, dict):
            runtime_out.clear()
            runtime_out.update({
                "checked_key": f"36:{design}",
                "lib_bases": dict(lib_bases),
                "av_cam_phys": None,
                "libobj_ops_ptr": lo_ops_ptr,
            })

        return (
            True,
            f"L36 {design} verdict=READY (guards={len(exp_guards)}/{len(exp_guards)}, "
            f"sites={len(exp_sites)}/{len(exp_sites)}, labels={len(exp_labels)}, "
            f"ptrs={len(exp_ptrs)}, relptrs={len(exp_relptrs)}, trees={len(exp_trees)})",
        )

    # Level 18 exact verification
    heads = list(_RAW_L18_HEAD_RE.finditer(raw))
    if len(heads) != 1:
        return False, f"L18 {design} expected exactly 1 level 18 header, found {len(heads)}"
    raw_des = heads[0].group(1).decode("ascii", "replace")
    if raw_des != design:
        return False, f"L18 {design} raw section design {raw_des!r} != expected {design!r}"

    pre = raw[: heads[0].start()]
    pre_ok, benign_pcie_eisdir, bad_pre_line = _audit_pre_section_problems(pre, level=18)
    if not pre_ok:
        return False, f"L18 {design} raw pre-section validation failed: {bad_pre_line!r}"
    parsed_problems = parsed_facts.get("problems")
    if not _is_exact_int(parsed_problems, benign_pcie_eisdir):
        return (
            False,
            f"L18 {design} parsed problems={parsed_problems!r} != expected {benign_pcie_eisdir}",
        )

    part = raw[heads[0].start() : done_m.start(0)]
    ok_hyg, hyg_msg = _check_ascii_hygiene(part, allow_tab=False)
    if not ok_hyg:
        return False, f"L18 {design} raw section failed ASCII hygiene: {hyg_msg}"
    if not part.endswith(b"\n"):
        return False, f"L18 {design} raw section missing trailing newline before trailer"
    part_lines = part[:-1].split(b"\n")
    if len(part_lines) < 3:
        return False, f"L18 {design} raw section truncated"

    try:
        exp_guards_18, exp_guard_pins_18 = _parse_l18_byte_spec_rows(expected_spec["guards"], "guard")
        exp_sites_18, exp_site_pins_18 = _parse_l18_byte_spec_rows(expected_spec["sites"], "site")
        sec_counts = expected_spec["section_counts"]
        if not isinstance(sec_counts, dict):
            raise ValueError("section_counts must be a dict")
        parsed_sec_counts: dict[str, tuple[int, int] | None] = {}
        for sec_name in ("av_cam", "libmpr", "data_segment"):
            sc = sec_counts.get(sec_name)
            if sc is None:
                parsed_sec_counts[sec_name] = None
            elif isinstance(sc, dict):
                parsed_sec_counts[sec_name] = (
                    _parse_strict_int(sc["guards"], min_val=0, label=f"section_counts.{sec_name}.guards"),
                    _parse_strict_int(sc["sites"], min_val=0, label=f"section_counts.{sec_name}.sites"),
                )
            else:
                raise ValueError(f"section_counts.{sec_name} must be dict or null")
        if parsed_sec_counts["libmpr"] is None:
            raise ValueError("missing libmpr section_counts in expected spec")
    except Exception as exc:
        return False, f"L18 {design} malformed expected spec: {exc}"

    if len(exp_guards_18) == 0 or len(exp_guards_18) != len(set(exp_guards_18)):
        return False, f"L18 {design} invalid expected guard spec (empty or duplicate)"
    if len(exp_sites_18) != len(set(exp_sites_18)):
        return False, f"L18 {design} invalid expected site spec (duplicate entries)"

    av_pair = parsed_sec_counts["av_cam"]
    lm_pair = parsed_sec_counts["libmpr"]
    ld_pair = parsed_sec_counts["data_segment"]
    assert lm_pair is not None
    exp_av_total = (av_pair[0] + av_pair[1]) if av_pair is not None else 0
    exp_lm_total = lm_pair[0] + lm_pair[1]
    exp_ld_total = (ld_pair[0] + ld_pair[1]) if ld_pair is not None else 0

    raw_l18_map_re = re.compile(
        rb"^" + re.escape(exp_lib.encode("ascii")) + rb" mapped at (0x[0-9a-f]{1,16})-(0x[0-9a-f]{1,16}) r-xp, (0|[1-9]\d*) entries$"
    )
    raw_l18_data_re = re.compile(
        rb"^" + re.escape(exp_lib.encode("ascii")) + rb" data segment, at the load base plus the virtual address, (0|[1-9]\d*) entries$"
    )

    if not _RAW_L18_HEAD_RE.fullmatch(part_lines[0]):
        return False, f"L18 {design} malformed first line: {part_lines[0].decode('ascii', 'replace')!r}"
    if not _RAW_L18_VERDICT_EXACT_RE.fullmatch(part_lines[-1]):
        return False, f"L18 {design} raw verdict line is not exact READY: {part_lines[-1].decode('ascii', 'replace')!r}"

    av_head_seen = 0
    av_cam_phys: int | None = None
    lm_map_seen = 0
    l18_lo = 0
    l18_hi = 0
    ld_head_seen = 0
    seen_guards_18: set[tuple[str, int, int, int]] = set()
    seen_sites_18: set[tuple[str, int, int, int]] = set()
    raw_tag_counts: dict[str, dict[str, int]] = {
        "av": {"guards": 0, "sites": 0},
        "lm": {"guards": 0, "sites": 0},
        "ld": {"guards": 0, "sites": 0},
    }
    seen_sums: set[str] = set()

    for idx_ln, line in enumerate(part_lines[1:-1], start=1):
        if not line:
            return False, f"L18 {design} unexpected empty line at raw section line {idx_ln}"

        m_av = _RAW_L18_AV_HEAD_RE.fullmatch(line)
        if m_av:
            av_head_seen += 1
            if av_head_seen > 1:
                return False, f"L18 {design} duplicate av-cam.bin header line"
            av_cam_phys = int(m_av.group(1), 16)
            av_n = int(m_av.group(2))
            if av_cam_phys != EXPECTED_AVCAM_PHYS:
                return False, f"L18 {design} unexpected av-cam.bin physical address 0x{av_cam_phys:x} != 0x{EXPECTED_AVCAM_PHYS:x}"
            if av_n != exp_av_total:
                return False, f"L18 {design} av-cam.bin entry count {av_n} != expected {exp_av_total}"
            continue

        m_map = raw_l18_map_re.fullmatch(line)
        if m_map:
            lm_map_seen += 1
            if lm_map_seen > 1:
                return False, f"L18 {design} duplicate r-xp mapping line for {exp_lib}"
            l18_lo = int(m_map.group(1), 16)
            l18_hi = int(m_map.group(2), 16)
            lm_n = int(m_map.group(3))
            if lm_n != exp_lm_total:
                return False, f"L18 {design} {exp_lib} mapping entry count {lm_n} != expected {exp_lm_total}"
            continue

        m_ld = raw_l18_data_re.fullmatch(line)
        if m_ld:
            if ld_pair is None:
                return False, f"L18 {design} unexpected data segment header when spec has no data_segment"
            ld_head_seen += 1
            if ld_head_seen > 1:
                return False, f"L18 {design} duplicate data segment header line"
            ld_n = int(m_ld.group(1))
            if ld_n != exp_ld_total:
                return False, f"L18 {design} data segment entry count {ld_n} != expected {exp_ld_total}"
            continue

        m_row = _RAW_L18_ROW_RE.fullmatch(line)
        if m_row:
            tag = m_row.group(1).decode("ascii")
            idx = int(m_row.group(2))
            kind_b = m_row.group(3)
            off = int(m_row.group(4), 16)
            ln = int(m_row.group(5))
            state_b = m_row.group(6)
            hex_b = m_row.group(7)
            if ln < 1 or ln > 16 or len(hex_b) != 2 * ln:
                return False, f"L18 {design} missing or truncated hex payload on {tag} {idx} {kind_b.decode()} 0x{off:x}"
            hex_s = hex_b.decode("ascii")
            ident = (tag, idx, off, ln)
            if kind_b == b"guard":
                if state_b != b"SAME":
                    return False, f"L18 {design} guard {_fmt_l18_ident(ident)} state={state_b.decode()} != SAME"
                if ident in seen_guards_18:
                    return False, f"L18 {design} duplicate guard row {_fmt_l18_ident(ident)}"
                pin = exp_guard_pins_18.get(ident)
                if pin is not None:
                    got_dig = compute_l18_row_digest(design, tag, idx, "guard", off, ln, hex_s)
                    if not _verify_byte_row_pin(pin, hex_s, got_dig):
                        return (
                            False,
                            f"L18 {design} guard {_fmt_l18_ident(ident)} observed value digest mismatch despite SAME label",
                        )
                seen_guards_18.add(ident)
                raw_tag_counts[tag]["guards"] += 1
            else:
                if state_b != b"STOCK":
                    return False, f"L18 {design} site {_fmt_l18_ident(ident)} state={state_b.decode()} != STOCK"
                if ident in seen_sites_18:
                    return False, f"L18 {design} duplicate site row {_fmt_l18_ident(ident)}"
                pin = exp_site_pins_18.get(ident)
                if pin is not None:
                    got_dig = compute_l18_row_digest(design, tag, idx, "site", off, ln, hex_s)
                    if not _verify_byte_row_pin(pin, hex_s, got_dig):
                        return (
                            False,
                            f"L18 {design} site {_fmt_l18_ident(ident)} observed value digest mismatch despite STOCK label",
                        )
                seen_sites_18.add(ident)
                raw_tag_counts[tag]["sites"] += 1
            continue

        m_sum = _RAW_L18_SUM_RE.fullmatch(line)
        if m_sum:
            who = m_sum.group(1).decode("ascii")
            g_ok = int(m_sum.group(2))
            g_tot = int(m_sum.group(3))
            s_stk = int(m_sum.group(4))
            if who in seen_sums:
                return False, f"L18 {design} duplicate summary line for {who!r}"
            if who == "av-cam.bin":
                exp_pair = av_pair if av_pair is not None else (0, 0)
            elif who == exp_lib:
                exp_pair = lm_pair
            elif who == f"{exp_lib} data segment":
                if ld_pair is None:
                    return False, f"L18 {design} unexpected data segment summary line"
                exp_pair = ld_pair
            else:
                return False, f"L18 {design} unexpected summary target {who!r}"
            if g_ok != exp_pair[0] or g_tot != exp_pair[0] or s_stk != exp_pair[1]:
                return (
                    False,
                    f"L18 {design} contradictory {who} summary: guards={g_ok}/{g_tot} sites={s_stk} "
                    f"!= expected guards={exp_pair[0]} sites={exp_pair[1]}",
                )
            seen_sums.add(who)
            continue

        if re.search(rb"\b(?:UNREAD|UNREADABLE|DIFFERS|TARGET|OTHER|RUNTIME|NOT FOUND|UNMAPPED|unreadable)\b", line):
            return False, f"L18 {design} raw section contains mismatch/unread line: {line.decode('ascii', 'replace')!r}"
        return False, f"L18 {design} disallowed or malformed raw line: {line.decode('ascii', 'replace')!r}"

    if av_pair is not None and av_head_seen != 1:
        return False, f"L18 {design} missing required 'av-cam.bin at physical 0x{EXPECTED_AVCAM_PHYS:x}, {exp_av_total} entries' line"
    if lm_map_seen != 1:
        return False, f"L18 {design} raw output missing matching r-xp mapping line for {exp_lib} ({exp_lm_total} entries)"
    if ld_pair is not None and ld_head_seen != 1:
        return False, f"L18 {design} missing required '{exp_lib} data segment, ... {exp_ld_total} entries' line"
    expected_sums_18: set[str] = {exp_lib}
    if av_pair is not None:
        expected_sums_18.add("av-cam.bin")
    if ld_pair is not None:
        expected_sums_18.add(f"{exp_lib} data segment")
    if seen_sums != expected_sums_18:
        missing_s18 = sorted(expected_sums_18 - seen_sums)
        return False, f"L18 {design} missing required summary line(s): {missing_s18}"

    max_lm_end = max(
        (off + ln for tag, _idx, off, ln in (*exp_guards_18, *exp_sites_18) if tag == "lm"),
        default=0,
    )
    ok_map18, map18_msg = _validate_rx_mapping(exp_lib, l18_lo, l18_hi, min_end_off=max_lm_end)
    if not ok_map18:
        return False, f"L18 {design} {map18_msg}"

    f18 = parsed_facts.get("level18")
    if not isinstance(f18, dict):
        return False, f"L18 {design} missing parsed level18 facts"
    if f18.get("design") != design:
        return False, f"L18 {design} parsed design {f18.get('design')!r} != {design!r}"
    if f18.get("verdict") != "READY":
        return False, f"L18 {design} parsed verdict {f18.get('verdict')!r} != 'READY'"
    for bad_k in ("problems", "not_stock", "done", "undone", "undo_incomplete", "written", "refused", "nothing_to_do"):
        if f18.get(bad_k):
            return False, f"L18 {design} parsed facts report disallowed field {bad_k}={f18.get(bad_k)!r}"
    f18_map = f18.get("libmpr_mapping")
    if (
        not isinstance(f18_map, dict)
        or f18_map.get("permissions") != "r-xp"
        or not f18_map.get("start")
        or not f18_map.get("end")
    ):
        return False, f"L18 {design} parsed libmpr_mapping missing or non-r-xp: {f18_map!r}"
    try:
        if _parse_hex_offset(f18_map.get("start")) != l18_lo or _parse_hex_offset(f18_map.get("end")) != l18_hi:
            return False, f"L18 {design} parsed libmpr_mapping {f18_map!r} does not match raw {exp_lib} mapping"
    except Exception as exc:
        return False, f"L18 {design} malformed parsed libmpr_mapping range: {exc}"

    exp_guards_18_set = set(exp_guards_18)
    missing_g18 = [g for g in exp_guards_18 if g not in seen_guards_18]
    extra_g18 = sorted(seen_guards_18 - exp_guards_18_set)
    if missing_g18 or extra_g18 or len(seen_guards_18) != len(exp_guards_18):
        return (
            False,
            f"L18 {design} guard identity/count mismatch "
            f"(seen={len(seen_guards_18)} expected={len(exp_guards_18)} "
            f"missing={[_fmt_l18_ident(g) for g in missing_g18[:4]]} "
            f"extra={[_fmt_l18_ident(g) for g in extra_g18[:4]]})",
        )

    exp_sites_18_set = set(exp_sites_18)
    missing_s18 = [s for s in exp_sites_18 if s not in seen_sites_18]
    extra_s18 = sorted(seen_sites_18 - exp_sites_18_set)
    if missing_s18 or extra_s18 or len(seen_sites_18) != len(exp_sites_18):
        return (
            False,
            f"L18 {design} site identity/count mismatch "
            f"(seen={len(seen_sites_18)} expected={len(exp_sites_18)} "
            f"missing={[_fmt_l18_ident(s) for s in missing_s18[:4]]} "
            f"extra={[_fmt_l18_ident(s) for s in extra_s18[:4]]})",
        )

    for sec_name, tag in (("av_cam", "av"), ("libmpr", "lm"), ("data_segment", "ld")):
        exp_pair = parsed_sec_counts[sec_name]
        got_sec = f18.get(sec_name)
        if exp_pair is None:
            if got_sec is not None or raw_tag_counts[tag]["guards"] != 0 or raw_tag_counts[tag]["sites"] != 0:
                return False, f"L18 {design} unexpected {sec_name} section data"
            continue
        if not isinstance(got_sec, dict):
            return False, f"L18 {design} missing or malformed {sec_name} section counts"
        exp_g, exp_s = exp_pair
        if raw_tag_counts[tag]["guards"] != exp_g or raw_tag_counts[tag]["sites"] != exp_s:
            return (
                False,
                f"L18 {design} {sec_name} raw counts {raw_tag_counts[tag]} != expected guards={exp_g}, sites={exp_s}",
            )
        if (
            not _is_exact_int(got_sec.get("same"), exp_g)
            or not _is_exact_int(got_sec.get("differs"), 0)
            or not _is_exact_int(got_sec.get("stock"), exp_s)
            or not _is_exact_int(got_sec.get("target"), 0)
            or not _is_exact_int(got_sec.get("other"), 0)
        ):
            return (
                False,
                f"L18 {design} parsed {sec_name} counts {got_sec!r} != expected same={exp_g}, stock={exp_s}",
            )

    if isinstance(runtime_out, dict):
        runtime_out.clear()
        runtime_out.update({
            "checked_key": f"18:{design}",
            "lib_bases": {exp_lib: (l18_lo, l18_hi)},
            "av_cam_phys": av_cam_phys,
            "libobj_ops_ptr": None,
        })

    return (
        True,
        f"L18 {design} verdict=READY (guards={len(exp_guards_18)}/{len(exp_guards_18)}, "
        f"sites={len(exp_sites_18)}/{len(exp_sites_18)})",
    )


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
    binary_probes: Sequence[BinaryFingerprintProbe] = BINARY_FINGERPRINT_PROBES,
    service_required: bool = False,
) -> None:
    """Idempotently hook exact ILCE-7CM2 Ver. 2.01 pre-staging & pre-cleanup checks into CT6/CT1.

    Hooks:
      1. R.PATHS: allowlists read-only GET_FILE2 on all IDENTITY_PROBES and BINARY_FINGERPRINT_PROBES
         wire paths (SET_FILE2 / FILE_DELETE2 remain strictly locked to LIB_PATH / checked RESULT_PATH
         in Guard.send).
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
    for wp in (*(p.wire_path for p in probes), *(bp.wire_path for bp in binary_probes)):
        if wp not in merged:
            merged.append(wp)
    R.PATHS = tuple(merged)

    # 2. Wrap R.known_answer so EVERY service entry (apply, putback, telemetry, clear, remove) verifies exact build.
    #    Step 1 of every session and ALL Put-Back / clear / remove checks run full 5-partition SHA-256 verification;
    #    Steps 2..N within the same open forward-apply multi-step session use the 19-byte version.txt keepalive check.
    if not getattr(R, "_a7cii_identity_gate_installed", False):
        def _gated_known_answer(session, camera):
            root_sess = _resolve_root_session(session)
            r_level = getattr(R, "LEVEL", None)
            root_res = getattr(root_sess, "results", None)
            is_multi_forward = (
                r_level not in PUTBACK_REVERSE_LEVELS
                and not _is_putback_or_recovery_context(session, root_sess, "pre_stage")
                and (
                    getattr(session, "parent", None) is not None
                    or type(root_sess).__name__ == "JiritsuSession"
                    or (isinstance(root_res, dict) and "one_session" in root_res)
                )
            )
            return verify_camera_identity(
                session,
                camera,
                R.read,
                c.StopTest,
                probes=probes,
                tag="pre_stage",
                allow_session_cache=is_multi_forward,
            )

        R._orig_known_answer = R.known_answer
        R.known_answer = _gated_known_answer

        for _fn_name in ("body_clear_result", "body_remove_only"):
            _orig_fn = getattr(R, _fn_name, None)
            if callable(_orig_fn):
                def _wrap_full_identity(_f):
                    def _wrapped(session, *args, **kwargs):
                        root_sess = _resolve_root_session(session)
                        target_obj = root_sess if root_sess is not None else session
                        prev_depth = int(getattr(target_obj, "_a7cii_force_full_identity", 0))
                        if target_obj is not None:
                            try:
                                setattr(target_obj, "_a7cii_force_full_identity", prev_depth + 1)
                            except Exception:
                                pass
                        try:
                            return _f(session, *args, **kwargs)
                        finally:
                            if target_obj is not None:
                                try:
                                    setattr(target_obj, "_a7cii_force_full_identity", prev_depth)
                                except Exception:
                                    pass
                    return _wrapped
                setattr(R, f"_orig_{_fn_name}", _orig_fn)
                setattr(R, _fn_name, _wrap_full_identity(_orig_fn))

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
        except Exception as exc:
            if service_required:
                raise RuntimeError(
                    "IDENTITY REFUSED: ct1_stage2_service unavailable; cannot install MSC/Service USB PID gate."
                ) from exc
            service = None
    if service is not None and not getattr(service, "_a7cii_msc_pid_gate_installed", False):
        service.SENSER_PIDS = EXPECTED_SERVICE_PIDS
        orig_connect = getattr(service, "connect", None)
        if callable(orig_connect):
            def _gated_connect(session):
                # Inspect USB VID:PID BEFORE phase_a (START_SENSER) is ever sent; fail closed on 0 or >=2 cameras!
                msc, senser = service.libusb_devices()
                if len(msc) + len(senser) != 1:
                    raise c.StopTest(
                        f"IDENTITY REFUSED (ambiguous Sony USB device count: {len(msc)} MSC + {len(senser)} Service; "
                        f"expected exactly 1 {EXPECTED_MODEL} device before service-mode switch): "
                        "disconnect other Sony USB cameras and retry; nothing was staged or written."
                    )
                if len(msc) == 1:
                    verify_msc_device_id(
                        getattr(msc[0], "idVendor", None),
                        getattr(msc[0], "idProduct", None),
                        stop_exc=c.StopTest,
                    )
                else:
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
        elif service_required:
            raise RuntimeError(
                "IDENTITY REFUSED: ct1_stage2_service.connect unavailable; cannot install MSC/Service USB PID gate."
            )


# ==============================================================================
# Clean-Room Read-Only Build Diff Diagnostic (--probe-build-diff, Issue #15)
# Compares live camera RAM libmpr.so & appFw.so against the user's own locally
# unpacked canonical 2025101101 binaries. Emits ZERO PII and ZERO Sony bytes.
# ==============================================================================

LIBMPR_STAMP_WINDOW: tuple[int, int] = (0x002E43B4, 0x002E441C)   # 104 B .rodata mpr version stamp
LIBMPR_RX_CAVE_RANGE: tuple[int, int] = (0x002E4700, 0x002E4FF0)  # inter-segment RX cave in libmpr.so
LIBMPR_RUNTIME_BSS_TAIL: tuple[int, int] = (0x00459F00, 0x00459F38)  # runtime .bss tail registers

VERDICT_FULL_SUITE_CANDIDATE = "FULL_SUITE_CANDIDATE"
VERDICT_MENUS_ONLY_AP_CANDIDATE = "MENUS_ONLY_AP_CANDIDATE"
VERDICT_INCOMPATIBLE = "INCOMPATIBLE_DEDICATED_BUILD_REQUIRED"

_BUILD_DIFF_MP_ROW_RE = re.compile(
    r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,"
)
_BUILD_DIFF_PB_SITE_RE = re.compile(
    r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{"
)
_BUILD_DIFF_PB_PTR_RE = re.compile(
    r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,"
)


def parse_elf64_layout(raw: bytes) -> dict[str, Any]:
    """Parse an ELF64 little-endian binary's PT_LOAD segments and section table (fail-closed)."""
    n = len(raw)
    if n < 64 or raw[:4] != b"\x7fELF" or raw[4] != 2 or raw[5] != 1:
        raise ValueError("not a valid ELF64 little-endian binary")
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHHHH", raw, 54)
    if e_phentsize < 56 or e_phoff + e_phnum * e_phentsize > n:
        raise ValueError("truncated or invalid ELF64 program header table")
    if e_shentsize < 64 or e_shnum == 0 or e_shoff + e_shnum * e_shentsize > n:
        raise ValueError("truncated or invalid ELF64 section header table")
    if e_shstrndx >= e_shnum:
        raise ValueError("invalid ELF64 e_shstrndx")

    pt_load: list[dict[str, int]] = []
    for i in range(e_phnum):
        p_type, p_flags, p_offset, p_vaddr, _pa, p_filesz, p_memsz, _al = struct.unpack_from(
            "<IIQQQQQQ", raw, e_phoff + i * e_phentsize
        )
        if p_type == 1:  # PT_LOAD
            if p_offset + p_filesz > n:
                raise ValueError(f"PT_LOAD[{i}] exceeds file size")
            pt_load.append({
                "flags": int(p_flags),
                "offset": int(p_offset),
                "vaddr": int(p_vaddr),
                "filesz": int(p_filesz),
                "memsz": int(p_memsz),
            })

    str_sh_off = e_shoff + e_shstrndx * e_shentsize
    shstr_off, shstr_sz = struct.unpack_from("<QQ", raw, str_sh_off + 24)
    if shstr_off + shstr_sz > n:
        raise ValueError("ELF64 .shstrtab exceeds file size")
    shstr = raw[shstr_off : shstr_off + shstr_sz]

    sections: list[dict[str, Any]] = []
    by_name: dict[str, dict[str, Any]] = {}
    for i in range(e_shnum):
        base = e_shoff + i * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size = struct.unpack_from("<IIQQQQ", raw, base)
        if sh_name >= len(shstr):
            raise ValueError(f"ELF64 section[{i}] name offset out of range")
        nul = shstr.find(b"\x00", sh_name)
        name = shstr[sh_name : (nul if nul >= 0 else len(shstr))].decode("ascii", "replace")
        if sh_type != 8 and sh_size > 0 and sh_offset + sh_size > n:
            raise ValueError(f"ELF64 section {name!r} exceeds file size")
        rec = {
            "index": i,
            "name": name,
            "type": int(sh_type),
            "flags": int(sh_flags),
            "addr": int(sh_addr),
            "offset": int(sh_offset),
            "size": int(sh_size),
        }
        sections.append(rec)
        if name and name not in by_name:
            by_name[name] = rec

    return {
        "size": n,
        "e_shoff": int(e_shoff),
        "pt_load": pt_load,
        "sections": sections,
        "by_name": by_name,
    }


def _elf_va_to_file_offset(layout: dict[str, Any], va: int, ln: int) -> int | None:
    """Translate ELF virtual address range [va, va + ln) to file offset via PT_LOAD."""
    if va < 0 or ln < 0:
        return None
    end_va = va + ln
    for seg in layout["pt_load"]:
        lo = seg["vaddr"]
        hi = lo + seg["filesz"]
        if lo <= va and end_va <= hi:
            return seg["offset"] + (va - lo)
    return None


def _diff_same_size_bytes(
    ref_raw: bytes,
    ref_off: int,
    cam_raw: bytes,
    cam_off: int,
    length: int,
    base_va: int,
    *,
    mask_va_window: tuple[int, int] | None = None,
) -> dict[str, Any]:
    """Fast 4 KiB chunked byte diff returning ONLY counts, hunk count, and VA span (zero raw bytes)."""
    diff_bytes = 0
    diff_hunks = 0
    min_va: int | None = None
    max_va: int | None = None
    diff_bytes_excl_mask: int | None = 0 if mask_va_window is not None else None
    in_hunk = False
    chunk = 4096

    m_lo, m_hi = mask_va_window if mask_va_window is not None else (0, 0)
    pos = 0
    while pos < length:
        step = chunk if (length - pos) >= chunk else (length - pos)
        r_sl = ref_raw[ref_off + pos : ref_off + pos + step]
        c_sl = cam_raw[cam_off + pos : cam_off + pos + step]
        if r_sl == c_sl:
            in_hunk = False
            pos += step
            continue
        for j in range(step):
            if r_sl[j] != c_sl[j]:
                va = base_va + pos + j
                diff_bytes += 1
                if not in_hunk:
                    diff_hunks += 1
                    in_hunk = True
                if min_va is None:
                    min_va = va
                max_va = va
                if diff_bytes_excl_mask is not None and not (m_lo <= va < m_hi):
                    diff_bytes_excl_mask += 1
            else:
                in_hunk = False
        pos += step

    return {
        "diff_bytes": diff_bytes,
        "diff_hunks": diff_hunks,
        "min_va": f"0x{min_va:08x}" if min_va is not None else None,
        "max_va": f"0x{max_va:08x}" if max_va is not None else None,
        "diff_bytes_excl_stamp": diff_bytes_excl_mask,
    }


def diff_elf_binary(
    name: str,
    ref_raw: bytes,
    cam_raw: bytes,
    *,
    stamp_va_window: tuple[int, int] | None = None,
) -> dict[str, Any]:
    """Compare camera ELF64 binary against canonical 2025101101 reference (zero raw bytes emitted)."""
    ref_layout = parse_elf64_layout(ref_raw)
    cam_layout = parse_elf64_layout(cam_raw)
    ref_sha = _sha256(ref_raw)
    cam_sha = _sha256(cam_raw)

    sec_reports: list[dict[str, Any]] = []
    seen_names: set[str] = set()
    all_layout_match = True

    for rsec in ref_layout["sections"]:
        sname = rsec["name"]
        if not sname:
            continue
        seen_names.add(sname)
        csec = cam_layout["by_name"].get(sname)
        if csec is None:
            all_layout_match = False
            sec_reports.append({
                "name": sname,
                "status": "missing_in_camera",
                "layout_match": False,
                "ref_addr": f"0x{rsec['addr']:08x}",
                "ref_off": f"0x{rsec['offset']:08x}",
                "ref_size": rsec["size"],
                "cam_addr": None,
                "cam_off": None,
                "cam_size": None,
                "addr_delta": None,
                "off_delta": None,
                "size_delta": None,
                "diff_bytes": None,
                "diff_hunks": None,
                "min_va": None,
                "max_va": None,
                "diff_bytes_excl_stamp": None,
            })
            continue

        addr_d = csec["addr"] - rsec["addr"]
        off_d = csec["offset"] - rsec["offset"]
        size_d = csec["size"] - rsec["size"]
        layout_ok = (addr_d == 0 and off_d == 0 and size_d == 0)
        if not layout_ok:
            all_layout_match = False

        rec: dict[str, Any] = {
            "name": sname,
            "type": rsec["type"],
            "layout_match": layout_ok,
            "ref_addr": f"0x{rsec['addr']:08x}",
            "ref_off": f"0x{rsec['offset']:08x}",
            "ref_size": rsec["size"],
            "cam_addr": f"0x{csec['addr']:08x}",
            "cam_off": f"0x{csec['offset']:08x}",
            "cam_size": csec["size"],
            "addr_delta": addr_d,
            "off_delta": off_d,
            "size_delta": size_d,
            "diff_bytes": None,
            "diff_hunks": None,
            "min_va": None,
            "max_va": None,
            "diff_bytes_excl_stamp": None,
        }
        if rsec["type"] == 8:  # SHT_NOBITS (.bss)
            rec["status"] = "nobits_match" if layout_ok else "nobits_shifted"
        elif size_d == 0:
            mask_win = stamp_va_window if (stamp_va_window is not None and sname == ".rodata") else None
            dinfo = _diff_same_size_bytes(
                ref_raw,
                rsec["offset"],
                cam_raw,
                csec["offset"],
                rsec["size"],
                rsec["addr"],
                mask_va_window=mask_win,
            )
            rec.update(dinfo)
            if dinfo["diff_bytes"] == 0 and layout_ok:
                rec["status"] = "identical"
            elif dinfo["diff_bytes"] == 0:
                rec["status"] = "content_identical_shifted"
            elif mask_win is not None and dinfo["diff_bytes_excl_stamp"] == 0 and layout_ok:
                rec["status"] = "stamp_only_diff"
            else:
                rec["status"] = "differs"
        else:
            rec["status"] = "size_changed"
        sec_reports.append(rec)

    for csec in cam_layout["sections"]:
        sname = csec["name"]
        if sname and sname not in seen_names:
            all_layout_match = False
            sec_reports.append({
                "name": sname,
                "status": "extra_in_camera",
                "layout_match": False,
                "ref_addr": None,
                "ref_off": None,
                "ref_size": None,
                "cam_addr": f"0x{csec['addr']:08x}",
                "cam_off": f"0x{csec['offset']:08x}",
                "cam_size": csec["size"],
                "addr_delta": None,
                "off_delta": None,
                "size_delta": None,
                "diff_bytes": None,
                "diff_hunks": None,
                "min_va": None,
                "max_va": None,
                "diff_bytes_excl_stamp": None,
            })

    return {
        "name": name,
        "identical": (ref_sha == cam_sha and len(ref_raw) == len(cam_raw)),
        "ref_bytes": len(ref_raw),
        "cam_bytes": len(cam_raw),
        "size_delta": len(cam_raw) - len(ref_raw),
        "ref_sha256": ref_sha,
        "cam_sha256": cam_sha,
        "ref_e_shoff": f"0x{ref_layout['e_shoff']:x}",
        "cam_e_shoff": f"0x{cam_layout['e_shoff']:x}",
        "shoff_delta": cam_layout["e_shoff"] - ref_layout["e_shoff"],
        "all_sections_layout_match": all_layout_match,
        "sections": sec_reports,
        "_ref_layout": ref_layout,
        "_cam_layout": cam_layout,
    }


def _find_local_kit_helper_dirs() -> list[Path]:
    """Locate optional local helper/helper_pp directories containing expected_mp_*.h / expected_pb_*.h."""
    roots: list[Path] = []
    env_m = os.environ.get("A7CII_MOD_ROOT", "").strip()
    repo_root = Path(__file__).resolve().parent.parent
    cands = [Path(env_m)] if env_m else []
    cands.extend([repo_root.parent, repo_root])
    rel = Path("windows/tools/camera_tests/CT6_memory_read_check")
    for base in cands:
        for kit_name in ("a7cii-open-gate-kit-v1", "a7cii-open-gate-test"):
            ct6_dir = base / kit_name / rel
            for sub in ("helper", "helper_pp"):
                d = ct6_dir / sub
                if d.is_dir() and d not in roots:
                    roots.append(d)
    return roots


def collect_mod_site_ranges(
    expectations_path: Path | None = None,
    *,
    helper_dirs: Sequence[Path] | None = None,
) -> dict[str, list[tuple[int, int, str, str]]]:
    """Collect clean-room (va, len, design, kind) mod-site ranges for appFw.so and libmpr.so.

    Always loads 100% of appFw.so L36/L18 guard/site/label/pointer ranges from
    tools/readback_expectations.json plus libmpr.so RX cave 0x2e4700..0x2e4ff0, and
    enriches with local expected_mp_*.h / expected_pb_*.h ranges when present.
    """
    appfw_seen: set[tuple[int, int, str, str]] = set()
    libmpr_seen: set[tuple[int, int, str, str]] = set()

    exps = load_readback_expectations(expectations_path)
    for (lv, des), spec in sorted(exps.items()):
        if lv == 36 and "appFw.so" in str(spec.get("library", "")):
            for kind in ("guards", "sites", "labels"):
                for entry in spec.get(kind, []):
                    _sec, off_s, ln = entry[0], entry[1], entry[2]
                    va = _parse_hex_offset(off_s)
                    appfw_seen.add((va, int(ln), des, f"L36:{kind}"))
            for p_entry in spec.get("pointers", []):
                va_s = p_entry[0] if isinstance(p_entry, (list, tuple)) else p_entry
                va = _parse_hex_offset(va_s)
                appfw_seen.add((va, 8, des, "L36:ptr"))
            for rp_entry in spec.get("relptrs", []):
                va_s = rp_entry[0] if isinstance(rp_entry, (list, tuple)) else rp_entry
                va = _parse_hex_offset(va_s)
                appfw_seen.add((va, 8, des, "L36:relptr"))
        elif lv == 18:
            lib_s = str(spec.get("library", ""))
            target_set = libmpr_seen if "libmpr.so" in lib_s else (appfw_seen if "appFw.so" in lib_s else None)
            if target_set is not None:
                for kind in ("guards", "sites"):
                    for entry in spec.get(kind, []):
                        tag, _idx, off_s, ln = entry[0], entry[1], entry[2], entry[3]
                        va = _parse_hex_offset(off_s)
                        if tag in ("lm", "ld"):
                            target_set.add((va, int(ln), des, f"L18:{tag}:{kind}"))

    # Always include libmpr.so RX cave range
    libmpr_seen.add((
        LIBMPR_RX_CAVE_RANGE[0],
        LIBMPR_RX_CAVE_RANGE[1] - LIBMPR_RX_CAVE_RANGE[0],
        "libmpr_rx_cave",
        "rx_cave",
    ))

    # Optional enrichment from local kit headers (expected_mp_*.h for libmpr.so + expected_pb_*.h)
    dirs = list(helper_dirs) if helper_dirs is not None else _find_local_kit_helper_dirs()
    seen_hdr_names: set[str] = set()
    for hdir in dirs:
        if not hdir.is_dir():
            continue
        for hp in sorted(hdir.glob("expected_mp_*.h")):
            if hp.name in seen_hdr_names:
                continue
            seen_hdr_names.add(hp.name)
            txt = hp.read_text(encoding="utf-8", errors="ignore")
            m_lib = re.search(r'#define\s+MP_LIB\s+"([^"]+)"', txt)
            target_lib = m_lib.group(1) if m_lib else "libmpr.so"
            des = hp.stem.replace("expected_mp_", "")
            if target_lib == "libmpr.so":
                for off_s, ln_s, kind_s in _BUILD_DIFF_MP_ROW_RE.findall(txt):
                    va = int(off_s, 0)
                    ln = int(ln_s)
                    if 0 <= va < 0x370000 and 1 <= ln <= 64:
                        kname = "guard" if int(kind_s) == 0 else "site"
                        libmpr_seen.add((va, ln, des, f"MP:{kname}"))
            elif target_lib == "appFw.so":
                for off_s, ln_s, kind_s in _BUILD_DIFF_MP_ROW_RE.findall(txt):
                    va = int(off_s, 0)
                    ln = int(ln_s)
                    if 0 <= va < 0x06000000 and 1 <= ln <= 64:
                        kname = "guard" if int(kind_s) == 0 else "site"
                        appfw_seen.add((va, ln, des, f"MP:{kname}"))
        for hp in sorted(hdir.glob("expected_pb_*.h")):
            if hp.name in seen_hdr_names:
                continue
            seen_hdr_names.add(hp.name)
            txt = hp.read_text(encoding="utf-8", errors="ignore")
            des = hp.stem.replace("expected_pb_", "")
            for arr_pat in (r"pb_s0\[[^\]]*\]\s*=\s*\{(.*?)\};", r"pb_ds\[[^\]]*\]\s*=\s*\{(.*?)\};"):
                m_a = re.search(arr_pat, txt, re.S)
                if m_a:
                    for off_s, ln_s, kind_s in _BUILD_DIFF_PB_SITE_RE.findall(m_a.group(1)):
                        va = int(off_s, 0)
                        ln = int(ln_s)
                        if 0 <= va < 0x06000000 and 1 <= ln <= 64:
                            kmap = {0: "guard", 1: "site", 2: "label"}
                            appfw_seen.add((va, ln, des, f"PB:{kmap.get(int(kind_s), 'site')}"))
            m_p = re.search(r"pb_ptr\[[^\]]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if m_p:
                for va_s, _fo_s in _BUILD_DIFF_PB_PTR_RE.findall(m_p.group(1)):
                    va = int(va_s, 16)
                    if 0 <= va < 0x06000000:
                        appfw_seen.add((va, 8, des, "PB:ptr"))

    return {
        "appFw.so": sorted(appfw_seen),
        "libmpr.so": sorted(libmpr_seen),
    }


def check_binary_mod_sites(
    ref_raw: bytes,
    cam_raw: bytes,
    ref_layout: dict[str, Any],
    cam_layout: dict[str, Any],
    site_ranges: Sequence[tuple[int, int, str, str]],
) -> dict[str, Any]:
    """Check whether every (va, len, design, kind) mod-site byte matches at the exact VA (zero raw bytes emitted)."""
    matched = 0
    total = 0
    failures: list[dict[str, Any]] = []

    for va, ln, design, kind in site_ranges:
        ref_fo = _elf_va_to_file_offset(ref_layout, va, ln)
        if ref_fo is None:
            continue
        total += 1
        cam_fo = _elf_va_to_file_offset(cam_layout, va, ln)
        if cam_fo is None:
            failures.append({
                "design": design,
                "kind": kind,
                "va": f"0x{va:08x}",
                "len": ln,
                "reason": "unmapped_in_camera",
            })
            continue
        if ref_raw[ref_fo : ref_fo + ln] == cam_raw[cam_fo : cam_fo + ln]:
            matched += 1
        else:
            failures.append({
                "design": design,
                "kind": kind,
                "va": f"0x{va:08x}",
                "len": ln,
                "reason": "bytes_differ",
            })

    return {
        "matched": matched,
        "total": total,
        "all_matched": (total > 0 and matched == total),
        "failures": failures,
    }


def evaluate_build_diff(
    ref_libmpr: bytes,
    cam_libmpr: bytes,
    ref_appfw: bytes,
    cam_appfw: bytes,
    *,
    mod_sites: dict[str, list[tuple[int, int, str, str]]] | None = None,
    expectations_path: Path | None = None,
    helper_dirs: Sequence[Path] | None = None,
    camera_build_id: str | None = None,
) -> dict[str, Any]:
    """Run full clean-room ELF section + mod-site diff and classify safety verdict (zero raw bytes)."""
    lm_diff = diff_elf_binary("libmpr.so", ref_libmpr, cam_libmpr, stamp_va_window=LIBMPR_STAMP_WINDOW)
    af_diff = diff_elf_binary("appFw.so", ref_appfw, cam_appfw)

    sites = mod_sites if mod_sites is not None else collect_mod_site_ranges(
        expectations_path=expectations_path,
        helper_dirs=helper_dirs,
    )
    lm_sites = check_binary_mod_sites(
        ref_libmpr, cam_libmpr, lm_diff["_ref_layout"], lm_diff["_cam_layout"], sites.get("libmpr.so", ())
    )
    af_sites = check_binary_mod_sites(
        ref_appfw, cam_appfw, af_diff["_ref_layout"], af_diff["_cam_layout"], sites.get("appFw.so", ())
    )

    # Check libmpr.so runtime .bss tail safety (0x00459f00..0x00459f38 must sit in unused .bss tail page!)
    cam_bss = lm_diff["_cam_layout"]["by_name"].get(".bss")
    ref_bss = lm_diff["_ref_layout"]["by_name"].get(".bss")
    bss_tail_lo, bss_tail_hi = LIBMPR_RUNTIME_BSS_TAIL
    if cam_bss is not None:
        cam_bss_end = cam_bss["addr"] + cam_bss["size"]
        cam_bss_page_end = (cam_bss_end + 0xFFF) & ~0xFFF
        libmpr_bss_tail_safe = (
            cam_bss["addr"] <= bss_tail_lo
            and cam_bss_end <= bss_tail_lo
            and bss_tail_hi <= cam_bss_page_end
        )
        bss_info = {
            "ref_bss_end": f"0x{(ref_bss['addr'] + ref_bss['size']):08x}" if ref_bss else None,
            "cam_bss_end": f"0x{cam_bss_end:08x}",
            "cam_bss_page_end": f"0x{cam_bss_page_end:08x}",
            "tail_range": f"0x{bss_tail_lo:08x}..0x{bss_tail_hi:08x}",
            "safe": libmpr_bss_tail_safe,
        }
    else:
        libmpr_bss_tail_safe = False
        bss_info = {"ref_bss_end": None, "cam_bss_end": None, "cam_bss_page_end": None, "tail_range": f"0x{bss_tail_lo:08x}..0x{bss_tail_hi:08x}", "safe": False}

    # Check libmpr.so .text & .rodata layout (must not shift in VA/offset/size)
    lm_by_name = {s["name"]: s for s in lm_diff["sections"]}
    lm_text_ok = bool(lm_by_name.get(".text", {}).get("layout_match"))
    lm_rodata_ok = bool(lm_by_name.get(".rodata", {}).get("layout_match"))

    # Strip internal layouts before returning JSON-safe report
    lm_diff.pop("_ref_layout", None)
    lm_diff.pop("_cam_layout", None)
    af_diff.pop("_ref_layout", None)
    af_diff.pop("_cam_layout", None)

    appfw_safe = (
        af_diff["size_delta"] == 0
        and af_diff["shoff_delta"] == 0
        and af_diff["all_sections_layout_match"]
        and af_sites["all_matched"]
    )
    libmpr_safe = (
        lm_text_ok
        and lm_rodata_ok
        and lm_sites["all_matched"]
        and libmpr_bss_tail_safe
    )

    if appfw_safe and libmpr_safe:
        verdict = VERDICT_FULL_SUITE_CANDIDATE
    elif appfw_safe and not libmpr_safe:
        verdict = VERDICT_MENUS_ONLY_AP_CANDIDATE
    else:
        verdict = VERDICT_INCOMPATIBLE

    return {
        "camera_build_id": camera_build_id,
        "reference_build_id": EXPECTED_BUILD_ID,
        "verdict": verdict,
        "appfw_safe": appfw_safe,
        "libmpr_safe": libmpr_safe,
        "libmpr_bss_tail": bss_info,
        "libmpr": {"elf_diff": lm_diff, "mod_sites": lm_sites},
        "appFw": {"elf_diff": af_diff, "mod_sites": af_sites},
    }


def format_build_diff_report(report: dict[str, Any]) -> str:
    """Format a strictly zero-PII, zero-Sony-byte diagnostic summary for terminal / Issue #15 reporting."""
    lines: list[str] = []
    lines.append("=" * 78)
    lines.append(
        f"READ-ONLY BUILD DIFF DIAGNOSTIC (0 camera writes, 0 disk writes, 0 PII, 0 Sony bytes)"
    )
    lines.append(
        f"  Camera build: {report.get('camera_build_id') or 'unknown'}  |  "
        f"Reference build: {report.get('reference_build_id', EXPECTED_BUILD_ID)}"
    )
    lines.append("=" * 78)

    for key in ("libmpr", "appFw"):
        entry = report[key]
        ed = entry["elf_diff"]
        ms = entry["mod_sites"]
        lines.append(
            f"\n[{ed['name']}] identical={ed['identical']} "
            f"bytes={ed['cam_bytes']:,} (ref={ed['ref_bytes']:,}, delta={ed['size_delta']:+d} B) "
            f"e_shoff={ed['cam_e_shoff']} (ref={ed['ref_e_shoff']}, delta={ed['shoff_delta']:+#x})"
        )
        lines.append(
            f"  sha256: cam={ed['cam_sha256'][:16]}... ref={ed['ref_sha256'][:16]}... "
            f"all_sections_layout_match={ed['all_sections_layout_match']}"
        )
        changed_secs = [s for s in ed["sections"] if s["status"] not in ("identical", "nobits_match")]
        if not changed_secs:
            lines.append(f"  sections: ALL {len(ed['sections'])} ELF sections 100% identical (0 differing bytes).")
        else:
            lines.append(f"  changed/shifted ELF sections ({len(changed_secs)}/{len(ed['sections'])}):")
            for s in changed_secs:
                parts = [
                    f"    {s['name']:18s} [{s['status']}]",
                    f"addr={s['cam_addr']}(d={s['addr_delta']})",
                    f"off={s['cam_off']}(d={s['off_delta']})",
                    f"sz={s['cam_size']}(d={s['size_delta']})",
                ]
                if s["diff_bytes"] is not None:
                    parts.append(f"diff_bytes={s['diff_bytes']} hunks={s['diff_hunks']}")
                    if s["min_va"] is not None:
                        parts.append(f"va_span={s['min_va']}..{s['max_va']}")
                if s["diff_bytes_excl_stamp"] is not None:
                    parts.append(f"excl_stamp_diff_bytes={s['diff_bytes_excl_stamp']}")
                lines.append(" ".join(parts))

        if key == "libmpr":
            bi = report["libmpr_bss_tail"]
            lines.append(
                f"  runtime .bss tail ({bi['tail_range']}): safe={bi['safe']} "
                f"(cam_bss_end={bi['cam_bss_end']}, page_end={bi['cam_bss_page_end']}, ref_end={bi['ref_bss_end']})"
            )

        lines.append(f"  mod sites: {ms['matched']}/{ms['total']} matched (all_matched={ms['all_matched']})")
        for fail in ms["failures"][:25]:
            lines.append(
                f"    FAIL {fail['design']} [{fail['kind']}] va={fail['va']} len={fail['len']} reason={fail['reason']}"
            )
        if len(ms["failures"]) > 25:
            lines.append(f"    ... (+{len(ms['failures']) - 25} more site mismatches)")

    lines.append("")
    lines.append("-" * 78)
    lines.append(
        f"VERDICT: {report['verdict']}  "
        f"(appFw_safe={report['appfw_safe']}, libmpr_safe={report['libmpr_safe']})"
    )
    lines.append("-" * 78)
    return "\n".join(lines)


def load_verified_reference_binaries(unpacked_dir: str | Path | None = None) -> tuple[bytes, bytes]:
    """Load and SHA-256-verify canonical 2025101101 libmpr.so & appFw.so from local unpacked firmware."""
    root: Path | None = None
    if unpacked_dir is not None and str(unpacked_dir).strip():
        cand = Path(unpacked_dir)
        if not cand.is_dir():
            raise ValueError(f"--unpacked-dir is not an existing directory: {cand}")
        if (cand / "firmware.tar_unpacked").is_dir():
            root = cand / "firmware.tar_unpacked"
        elif (cand / "0700_part_image").is_dir():
            root = cand
        else:
            root = cand
    else:
        root = _find_unpacked_root()
    if root is None:
        raise ValueError(
            "Local unpacked canonical Ver. 2.01 (2025101101) firmware directory not found. "
            "Pass --unpacked-dir <path-to-unpacked_201> or run setup_workspace.py first."
        )

    probe_by_name = {bp.name: bp for bp in BINARY_FINGERPRINT_PROBES}
    loaded: dict[str, bytes] = {}
    for bname in ("libmpr.so", "appFw.so"):
        bp = probe_by_name[bname]
        fp = root / bp.unpacked_rel
        if not fp.is_file():
            direct = root / bname
            if direct.is_file():
                fp = direct
            else:
                raise ValueError(
                    f"Canonical reference {bname} not found under {root} "
                    f"(expected {bp.unpacked_rel} or {bname})"
                )
        raw = fp.read_bytes()
        got_sha = _sha256(raw)
        if len(raw) != bp.expected_len or got_sha != bp.expected_sha256:
            raise ValueError(
                f"Local reference {bname} failed canonical {EXPECTED_BUILD_ID} SHA-256 verification: "
                f"got {len(raw)} B sha256={got_sha[:16]}..., expected {bp.expected_len} B sha256={bp.expected_sha256[:16]}..."
            )
        loaded[bname] = raw
    return loaded["libmpr.so"], loaded["appFw.so"]


def probe_build_diff(
    session: Any,
    camera: Any,
    read_fn: Callable[[Any, bytes], tuple[bool, bytes]],
    stop_exc: type[BaseException],
    *,
    unpacked_dir: str | Path | None = None,
    ref_binaries: tuple[bytes, bytes] | None = None,
    expectations_path: Path | None = None,
    helper_dirs: Sequence[Path] | None = None,
    precheck_probes: Sequence[IdentityProbe] | None = None,
    tag: str = "build_diff",
) -> dict[str, Any]:
    """Read-only camera RAM diff of libmpr.so & appFw.so against canonical 2025101101 (0 writes)."""
    if ref_binaries is not None:
        ref_libmpr, ref_appfw = ref_binaries
    else:
        try:
            ref_libmpr, ref_appfw = load_verified_reference_binaries(unpacked_dir=unpacked_dir)
        except Exception as exc:
            raise stop_exc(f"BUILD DIFF ABORTED (reference verification failed): {exc}") from exc

    # Pre-check DeviceInfo.xml (../../usr/share/pmbp/DeviceInfo.xml) and chassis (../../root/chassis)
    # BEFORE transferring ~100 MB appFw.so (still tolerates non-canonical build IDs in version.txt such as 2025092301!).
    active_precheck = (
        tuple(precheck_probes)
        if precheck_probes is not None
        else (IDENTITY_PROBES[0], IDENTITY_PROBES[2])
    )
    verify_camera_identity(
        session,
        camera,
        read_fn,
        stop_exc,
        probes=active_precheck,
        tag=f"{tag}_precheck",
    )

    # Read version.txt strictly read-only for labeling (tolerates non-canonical builds such as 2025092301)
    cam_build_id: str | None = None
    try:
        ok_v, v_bytes = read_fn(camera, b"../../version.txt")
        if ok_v and isinstance(v_bytes, (bytes, bytearray)) and v_bytes:
            cam_build_id = _sanitize_ascii_stamp(bytes(v_bytes[:64]))
    except Exception:
        cam_build_id = None

    cam_bins: dict[str, bytes] = {}
    for bname, wire_path in (("libmpr.so", b"../../usr/lib/libmpr.so"), ("appFw.so", b"../../usr/lib/appFw.so")):
        if session is not None and hasattr(session, "say"):
            session.say(f"[{tag}] Reading {bname} via read-only GET_FILE2 into RAM (0 writes)...")
        there, data = read_fn(camera, wire_path)
        if not there or not isinstance(data, (bytes, bytearray)) or len(data) == 0:
            raise stop_exc(
                f"BUILD DIFF ABORTED ({tag}: failed to read {bname} via read-only GET_FILE2): "
                "nothing was staged, written, or deleted."
            )
        cam_bins[bname] = bytes(data)

    report = evaluate_build_diff(
        ref_libmpr,
        cam_bins["libmpr.so"],
        ref_appfw,
        cam_bins["appFw.so"],
        expectations_path=expectations_path,
        helper_dirs=helper_dirs,
        camera_build_id=cam_build_id,
    )
    txt = format_build_diff_report(report)
    if session is not None and hasattr(session, "say"):
        for ln in txt.splitlines():
            session.say(ln)
    else:
        print(txt)
    return report
