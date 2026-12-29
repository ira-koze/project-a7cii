#!/usr/bin/env python3
"""
clean_media_organizer.py — Wave 33.2 Zero-Corruption Sony SD Card Clean `Photos/` & `Videos/`
                           Organizer & Export Bridge (ILCE-7CM2 / Sony Alpha Ecosystem).

Pure Python 3.10+ standard library (zero external dependencies).

Solves one of the most universal Sony Alpha community complaints:
  "I really hate Sony's folder system (`PRIVATE/M4ROOT/CLIP` vs `DCIM/100MSDCF`).
   Why can't they have one folder that says Photos and another that says Videos?"

Ironclad Safety Contract:
  - STRICTLY READ-ONLY ON SOURCE SD CARD: Never renames, deletes, moves, or mutates any file
    or Sony database (`AVINDEX`, `MEDIAPRO.XML`, `DATABASE.BIN`, `PRIVATE/M4ROOT/THMBNL`) on
    the source card so in-camera playback and FAT32/exFAT cluster chains stay 100% intact!
  - Atomic copy (`.tmp` -> `fsync` -> `os.replace`) with streaming SHA-256 verification on
    every copied file (optional `--no-verify` only if explicitly requested; verified by default!).
  - Smart duplicate skip: if destination file already exists with identical size & SHA-256,
    skips cleanly (idempotent incremental offload!). If same filename exists with DIFFERENT
    content (e.g., card counter rollover `DSC00001.JPG`), appends deterministic `_{sha8}`
    suffix — NEVER overwrites or loses a photo!
  - Full Cinema Lab & Sony DCF discovery:
      * `DCIM/100MSDCF` (+ any `DCIM/[1-9][0-9][0-9]*` DCF dirs):
          - `.JPG` / `.JPEG` / `.HIF` / `.HEIF`  -> `Photos/JPEG/`
          - `.ARW` / `.DNG` (standalone)         -> `Photos/RAW/`
      * `DCIM/101CLEAN/`                         -> `Photos/Clean_Originals/`
      * `DCIM/103RAWN/`                          -> `Photos/RAW/`
      * `DCIM/105UHDR/`                          -> `Photos/UltraHDR/`
      * `DCIM/104CDNG/<seq>/`                    -> `CinemaDNG/<seq>/` (preserves sequence folders!)
      * `PRIVATE/M4ROOT/CLIP/`                   -> `Videos/` (auto-pairs `.MP4`/`.MOV` + Sony `.XML`
                                                    Gyroflow/timecode sidecars like `C0001.MP4` +
                                                    `C0001M01.XML` in the exact same folder/date!)
      * `PRIVATE/M4ROOT/SUB/` (and `*_S03.MP4`)  -> `Videos/Proxies/` (keeps main `Videos/` clutter-free!)
      * `PRIVATE/CINEMALAB/` (slate/thermal logs)-> `Slate_Logs/` (`.CSV`, `.JSON`, `.ALE`, `.EDL`, `.LOG`, `.TXT`)
  - Optional `--group-by-date` (`YYYY-MM-DD` extracted purely in stdlib from JPEG EXIF DateTimeOriginal,
    Sony NonRealTimeMeta `.XML` CreationDate, or filesystem mtime fallback).
  - Supports `--mode copy` (default, SHA-256 verified), `--mode hardlink`, `--mode symlink`,
    `--dry-run`, and structured `--json` summary for Studio Hub Post Bridge!
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import sys
import tempfile
from typing import Any, Mapping, Sequence
import xml.etree.ElementTree as ET

ORGANIZER_VERSION = "v33.2"

JPEG_EXTS = frozenset({".jpg", ".jpeg", ".hif", ".heif"})
RAW_EXTS = frozenset({".arw"})
DNG_EXTS = frozenset({".dng"})
VIDEO_EXTS = frozenset({".mp4", ".mov", ".mxf", ".mts"})
SIDECAR_EXTS = frozenset({".xml", ".srt", ".smi"})
LOG_EXTS = frozenset({".csv", ".json", ".ale", ".edl", ".log", ".txt", ".xml"})

DCF_DIR_RE = re.compile(r"^[1-9][0-9]{2}[A-Za-z0-9_]{5}$")
PROXY_STEM_RE = re.compile(r".*_S0[0-9]$", re.IGNORECASE)
SONY_XML_STEM_RE = re.compile(r"^(.+?)M0[0-9]$", re.IGNORECASE)
EXIF_DATE_RE = re.compile(rb"^(\d{4}):(\d{2}):(\d{2})")
ISO_DATE_RE = re.compile(r"^(\d{4})-(\d{2})-(\d{2})")

SONY_SYSTEM_FILES = frozenset({
    "mediapro.xml",
    "status.bin",
    "sonycard.ind",
    "avf_info",
    "database.bin",
})

CHUNK_BYTES = 1024 * 1024  # 1 MiB streaming SHA-256 & copy buffer
MAX_XML_BYTES = 2 * 1024 * 1024  # 2 MiB upper bound on Sony XML sidecars
_XML_DTD_RE = re.compile(rb"<!(?:DOCTYPE|ENTITY)\b", re.IGNORECASE)


def _is_symlink_or_junction(path: Path) -> bool:
    try:
        if path.is_symlink():
            return True
        is_junc = getattr(os.path, "isjunction", None)
        if callable(is_junc) and is_junc(path):
            return True
        st = path.lstat()
        attrs = getattr(st, "st_file_attributes", 0)
        if attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
            return True
    except OSError:
        pass
    return False


def _has_symlink_between(path: Path, root: Path) -> bool:
    if _is_symlink_or_junction(root):
        return True
    try:
        rel = path.relative_to(root)
    except ValueError:
        return True
    cur = root
    for part in rel.parts:
        cur = cur / part
        if _is_symlink_or_junction(cur):
            return True
    return False


@dataclass(frozen=True)
class MediaItem:
    source_path: Path
    rel_source: str
    category: str           # Photos/JPEG | Photos/RAW | Photos/UltraHDR | Photos/Clean_Originals | Videos | Videos/Proxies | CinemaDNG | Slate_Logs
    dest_rel_dir: Path      # Relative folder under destination root (before optional date grouping)
    dest_name: str
    size_bytes: int
    capture_date: str       # YYYY-MM-DD
    paired_with: str | None = None


@dataclass
class OrganizeResult:
    source_root: str
    dest_root: str
    mode: str
    group_by_date: bool
    dry_run: bool
    verify_sha256: bool
    scanned_files: int = 0
    copied_files: int = 0
    linked_files: int = 0
    skipped_duplicates: int = 0
    renamed_collisions: int = 0
    bytes_transferred: int = 0
    paired_xml_sidecars: int = 0
    ignored_system_files: int = 0
    category_counts: dict[str, int] = field(default_factory=dict)
    errors: list[str] = field(default_factory=list)
    actions: list[dict[str, Any]] = field(default_factory=list)

    def to_dict(self, include_actions: bool = True) -> dict[str, Any]:
        d: dict[str, Any] = {
            "ok": len(self.errors) == 0,
            "organizer_version": ORGANIZER_VERSION,
            "source_root": self.source_root,
            "dest_root": self.dest_root,
            "mode": self.mode,
            "group_by_date": self.group_by_date,
            "dry_run": self.dry_run,
            "verify_sha256": self.verify_sha256,
            "scanned_files": self.scanned_files,
            "copied_files": self.copied_files,
            "linked_files": self.linked_files,
            "skipped_duplicates": self.skipped_duplicates,
            "renamed_collisions": self.renamed_collisions,
            "bytes_transferred": self.bytes_transferred,
            "paired_xml_sidecars": self.paired_xml_sidecars,
            "ignored_system_files": self.ignored_system_files,
            "category_counts": dict(sorted(self.category_counts.items())),
            "errors": list(self.errors),
        }
        if include_actions:
            d["actions"] = list(self.actions)
        return d


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(CHUNK_BYTES)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def _extract_jpeg_exif_date(path: Path) -> str | None:
    """Pure-stdlib EXIF DateTimeOriginal / DateTime extractor from JPEG APP1 header (read-only)."""
    try:
        with path.open("rb") as f:
            head = f.read(65536)
    except OSError:
        return None
    if len(head) < 12 or head[:2] != b"\xff\xd8":
        return None
    pos = 2
    while pos + 4 <= len(head):
        if head[pos] != 0xFF:
            break
        while pos < len(head) and head[pos] == 0xFF:
            pos += 1
        if pos >= len(head):
            break
        marker = head[pos]
        pos += 1
        if marker in (0xD8, 0xD9, 0xDA):  # SOI / EOI / SOS
            break
        if pos + 2 > len(head):
            break
        seg_len = struct.unpack_from(">H", head, pos)[0]
        if seg_len < 2 or pos + seg_len > len(head):
            break
        if marker == 0xE1 and head[pos + 2 : pos + 8] == b"Exif\x00\x00":
            tiff = head[pos + 8 : pos + seg_len]
            date_s = _parse_tiff_date(tiff)
            if date_s:
                return date_s
        pos += seg_len
    return None


def _parse_tiff_date(tiff: bytes) -> str | None:
    if len(tiff) < 14:
        return None
    if tiff[:2] == b"II":
        endian = "<"
    elif tiff[:2] == b"MM":
        endian = ">"
    else:
        return None
    if struct.unpack_from(endian + "H", tiff, 2)[0] != 42:
        return None
    ifd0 = struct.unpack_from(endian + "I", tiff, 4)[0]

    def _scan_ifd(off: int) -> tuple[str | None, int | None]:
        if off + 2 > len(tiff):
            return None, None
        n_ent = struct.unpack_from(endian + "H", tiff, off)[0]
        found_date: str | None = None
        exif_sub: int | None = None
        for i in range(n_ent):
            eoff = off + 2 + i * 12
            if eoff + 12 > len(tiff):
                break
            tag, typ, cnt, val_or_off = struct.unpack_from(endian + "HHII", tiff, eoff)
            if tag == 0x8769 and cnt == 1:
                exif_sub = val_or_off
            elif tag in (0x9003, 0x9004, 0x0132) and typ == 2 and cnt >= 10:
                if val_or_off + 10 <= len(tiff):
                    raw = tiff[val_or_off : val_or_off + 10]
                    m = EXIF_DATE_RE.match(raw)
                    if m:
                        candidate = f"{m.group(1).decode()}-{m.group(2).decode()}-{m.group(3).decode()}"
                        if tag == 0x9003:  # DateTimeOriginal highest priority
                            return candidate, exif_sub
                        if found_date is None:
                            found_date = candidate
        return found_date, exif_sub

    d0, exif_off = _scan_ifd(ifd0)
    if exif_off is not None:
        d_sub, _ = _scan_ifd(exif_off)
        if d_sub:
            return d_sub
    return d0


def _extract_sony_xml_date(path: Path) -> str | None:
    """Extract CreationDate `YYYY-MM-DD` from Sony NonRealTimeMeta `.XML` sidecar (bounded & DTD-safe)."""
    if _is_symlink_or_junction(path):
        return None
    try:
        with path.open("rb") as fh:
            raw = fh.read(MAX_XML_BYTES + 1)
        if len(raw) > MAX_XML_BYTES or _XML_DTD_RE.search(raw):
            return None
        root = ET.fromstring(raw)
    except Exception:
        return None
    for elem in root.iter():
        tag = elem.tag.split("}")[-1] if "}" in elem.tag else elem.tag
        if tag == "CreationDate":
            val = elem.attrib.get("value", "") or (elem.text or "")
            m = ISO_DATE_RE.match(val.strip())
            if m:
                return f"{m.group(1)}-{m.group(2)}-{m.group(3)}"
    return None


def _file_capture_date(path: Path, companion_xml: Path | None = None) -> str:
    ext = path.suffix.lower()
    if companion_xml is not None and companion_xml.is_file():
        xd = _extract_sony_xml_date(companion_xml)
        if xd:
            return xd
    if ext in (".jpg", ".jpeg"):
        ed = _extract_jpeg_exif_date(path)
        if ed:
            return ed
    elif ext == ".xml":
        xd = _extract_sony_xml_date(path)
        if xd:
            return xd
    try:
        mtime = path.stat().st_mtime
        return datetime.fromtimestamp(mtime).strftime("%Y-%m-%d")
    except OSError:
        return "1970-01-01"


def _find_subdir_ci(parent: Path, want_upper: str, root: Path | None = None) -> Path | None:
    if _is_symlink_or_junction(parent) or not parent.is_dir():
        return None
    direct = parent / want_upper
    if direct.is_dir() and not _is_symlink_or_junction(direct):
        if root is None or direct.resolve().is_relative_to(root):
            return direct
    for child in sorted(parent.iterdir(), key=lambda p: p.name.upper()):
        if not _is_symlink_or_junction(child) and child.is_dir() and child.name.upper() == want_upper:
            if root is None or child.resolve().is_relative_to(root):
                return child
    return None


def _is_hidden_or_system(path: Path) -> bool:
    name = path.name
    if name.startswith(".") or name.startswith("._"):
        return True
    if name.lower() in SONY_SYSTEM_FILES:
        return True
    return False


def scan_sony_sd_card(source_root: Path) -> tuple[list[MediaItem], int]:
    """Read-only scan of a Sony SD card returning sorted `MediaItem` plan + ignored system file count."""
    raw_root = Path(source_root)
    if _is_symlink_or_junction(raw_root):
        raise ValueError("Refusing symlink or junction source SD root.")
    root = raw_root.resolve()
    if not root.exists() or not root.is_dir():
        raise FileNotFoundError(f"Source SD root does not exist: {raw_root.name}")

    items: list[MediaItem] = []
    ignored = 0

    def _safe_file(p: Path) -> bool:
        if _has_symlink_between(p, root) or not p.is_file():
            return False
        try:
            return p.resolve(strict=True).is_relative_to(root)
        except OSError:
            return False

    def _rel(p: Path) -> str:
        return p.relative_to(root).as_posix()

    # 1. DCIM/* folders (Sony 100MSDCF, 101CLEAN, 103RAWN, 104CDNG, 105UHDR, or any standard DCF folder)
    dcim = _find_subdir_ci(root, "DCIM", root=root)
    if dcim is not None:
        for sub in sorted(dcim.iterdir(), key=lambda p: p.name.upper()):
            if _is_symlink_or_junction(sub) or not sub.is_dir() or sub.name.startswith("."):
                continue
            if not sub.resolve().is_relative_to(root):
                continue
            sub_u = sub.name.upper()

            # CinemaDNG sequence folders: DCIM/104CDNG/C0001/*.DNG (and companion audio/metadata)
            if sub_u == "104CDNG":
                for dirpath, dirnames, filenames in os.walk(sub, followlinks=False):
                    dpath = Path(dirpath)
                    if _has_symlink_between(dpath, root):
                        dirnames[:] = []
                        continue
                    dirnames[:] = sorted(d for d in dirnames if not _is_symlink_or_junction(dpath / d))
                    for fname in sorted(filenames):
                        f = dpath / fname
                        if not _safe_file(f):
                            continue
                        if _is_hidden_or_system(f):
                            ignored += 1
                            continue
                        rel_under_cdng = f.relative_to(sub).parent
                        dest_dir = Path("CinemaDNG") / rel_under_cdng if str(rel_under_cdng) != "." else Path("CinemaDNG")
                        items.append(MediaItem(
                            source_path=f,
                            rel_source=_rel(f),
                            category="CinemaDNG",
                            dest_rel_dir=dest_dir,
                            dest_name=f.name,
                            size_bytes=f.stat().st_size,
                            capture_date=_file_capture_date(f),
                        ))
                continue

            for f in sorted(sub.iterdir(), key=lambda p: p.name.upper()):
                if not _safe_file(f):
                    continue
                if _is_hidden_or_system(f):
                    ignored += 1
                    continue
                ext = f.suffix.lower()
                if sub_u == "101CLEAN" and ext in JPEG_EXTS:
                    cat = "Photos/Clean_Originals"
                elif sub_u == "105UHDR" and ext in JPEG_EXTS:
                    cat = "Photos/UltraHDR"
                elif sub_u == "103RAWN" and ext in (RAW_EXTS | DNG_EXTS):
                    cat = "Photos/RAW"
                elif ext in JPEG_EXTS:
                    cat = "Photos/JPEG"
                elif ext in (RAW_EXTS | DNG_EXTS):
                    cat = "Photos/RAW"
                elif ext in VIDEO_EXTS:
                    cat = "Videos"
                else:
                    ignored += 1
                    continue

                items.append(MediaItem(
                    source_path=f,
                    rel_source=_rel(f),
                    category=cat,
                    dest_rel_dir=Path(cat),
                    dest_name=f.name,
                    size_bytes=f.stat().st_size,
                    capture_date=_file_capture_date(f),
                ))

    # 2. PRIVATE/M4ROOT/CLIP (main videos + Gyroflow/Sony XML sidecars) & PRIVATE/M4ROOT/SUB (proxies)
    priv = _find_subdir_ci(root, "PRIVATE", root=root)
    if priv is not None:
        m4root = _find_subdir_ci(priv, "M4ROOT", root=root)
        if m4root is not None:
            clip_dir = _find_subdir_ci(m4root, "CLIP", root=root)
            if clip_dir is not None:
                clip_files = [p for p in sorted(clip_dir.iterdir(), key=lambda p: p.name.upper()) if _safe_file(p)]
                video_by_stem: dict[str, Path] = {}
                xml_by_base: dict[str, Path] = {}
                for f in clip_files:
                    if _is_hidden_or_system(f):
                        ignored += 1
                        continue
                    ext = f.suffix.lower()
                    if ext in VIDEO_EXTS and not PROXY_STEM_RE.match(f.stem):
                        video_by_stem[f.stem.upper()] = f
                    elif ext == ".xml":
                        m = SONY_XML_STEM_RE.match(f.stem)
                        base = (m.group(1) if m else f.stem).upper()
                        xml_by_base[base] = f

                for f in clip_files:
                    if _is_hidden_or_system(f):
                        continue
                    ext = f.suffix.lower()
                    if ext in VIDEO_EXTS:
                        is_proxy = bool(PROXY_STEM_RE.match(f.stem))
                        cat = "Videos/Proxies" if is_proxy else "Videos"
                        comp_xml = None if is_proxy else xml_by_base.get(f.stem.upper())
                        items.append(MediaItem(
                            source_path=f,
                            rel_source=_rel(f),
                            category=cat,
                            dest_rel_dir=Path(cat),
                            dest_name=f.name,
                            size_bytes=f.stat().st_size,
                            capture_date=_file_capture_date(f, companion_xml=comp_xml),
                        ))
                    elif ext in SIDECAR_EXTS:
                        m = SONY_XML_STEM_RE.match(f.stem)
                        base = (m.group(1) if m else f.stem).upper()
                        parent_vid = video_by_stem.get(base)
                        is_proxy_sidecar = bool(PROXY_STEM_RE.match(base))
                        cat = "Videos/Proxies" if is_proxy_sidecar else "Videos"
                        items.append(MediaItem(
                            source_path=f,
                            rel_source=_rel(f),
                            category=cat,
                            dest_rel_dir=Path(cat),
                            dest_name=f.name,
                            size_bytes=f.stat().st_size,
                            capture_date=_file_capture_date(f, companion_xml=f if ext == ".xml" else None),
                            paired_with=parent_vid.name if parent_vid is not None else None,
                        ))
                    else:
                        ignored += 1

            sub_dir = _find_subdir_ci(m4root, "SUB", root=root)
            if sub_dir is not None:
                for f in sorted(sub_dir.iterdir(), key=lambda p: p.name.upper()):
                    if not _safe_file(f):
                        continue
                    if _is_hidden_or_system(f):
                        ignored += 1
                        continue
                    ext = f.suffix.lower()
                    if ext in VIDEO_EXTS or ext in SIDECAR_EXTS:
                        items.append(MediaItem(
                            source_path=f,
                            rel_source=_rel(f),
                            category="Videos/Proxies",
                            dest_rel_dir=Path("Videos") / "Proxies",
                            dest_name=f.name,
                            size_bytes=f.stat().st_size,
                            capture_date=_file_capture_date(f),
                        ))
                    else:
                        ignored += 1

        # 3. PRIVATE/CINEMALAB logs & digital slate telemetry -> Slate_Logs/
        clab = _find_subdir_ci(priv, "CINEMALAB", root=root)
        if clab is not None:
            for f in sorted(clab.iterdir(), key=lambda p: p.name.upper()):
                if not _safe_file(f):
                    continue
                if _is_hidden_or_system(f):
                    ignored += 1
                    continue
                if f.suffix.lower() in LOG_EXTS:
                    items.append(MediaItem(
                        source_path=f,
                        rel_source=_rel(f),
                        category="Slate_Logs",
                        dest_rel_dir=Path("Slate_Logs"),
                        dest_name=f.name,
                        size_bytes=f.stat().st_size,
                        capture_date=_file_capture_date(f),
                    ))
                else:
                    ignored += 1

    return items, ignored


def _resolve_dest_path(
    dest_root: Path,
    item: MediaItem,
    group_by_date: bool,
) -> Path:
    if group_by_date:
        # Keep top-level category (Photos/JPEG/2026-12-24/..., Videos/2026-12-24/..., CinemaDNG/2026-12-24/C0001/...)
        parts = item.dest_rel_dir.parts
        if item.category == "CinemaDNG" and len(parts) >= 2:
            rel_dir = Path(parts[0]) / item.capture_date / Path(*parts[1:])
        else:
            rel_dir = item.dest_rel_dir / item.capture_date
    else:
        rel_dir = item.dest_rel_dir
    return dest_root / rel_dir / item.dest_name


def _copy_atomic_verified(src: Path, dst: Path, verify_sha256: bool) -> tuple[str, int]:
    """Stream-copy `src` -> atomic temp file -> fsync -> replace `dst`, returning (src_sha256, bytes)."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    h_src = hashlib.sha256()
    nbytes = 0
    fd, tmp_name = tempfile.mkstemp(prefix=f".{dst.name}.", suffix=".tmp", dir=str(dst.parent))
    tmp_path = Path(tmp_name)
    try:
        with src.open("rb") as fin, os.fdopen(fd, "wb") as fout:
            while True:
                buf = fin.read(CHUNK_BYTES)
                if not buf:
                    break
                fout.write(buf)
                h_src.update(buf)
                nbytes += len(buf)
            fout.flush()
            os.fsync(fout.fileno())
        src_sha = h_src.hexdigest()
        if verify_sha256:
            dst_sha = _sha256_file(tmp_path)
            if dst_sha != src_sha:
                raise IOError(f"SHA-256 verification failed for {dst.name}: src={src_sha[:16]} dst={dst_sha[:16]}")
        # Preserve original source mtime/atime on destination copy (never modifies source!)
        st = src.stat()
        os.utime(tmp_path, (st.st_atime, st.st_mtime))
        os.replace(tmp_path, dst)
        return src_sha, nbytes
    except BaseException:
        try:
            tmp_path.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def organize_sony_sd_card(
    source_root: Path,
    dest_root: Path,
    *,
    mode: str = "copy",
    group_by_date: bool = False,
    dry_run: bool = False,
    verify_sha256: bool = True,
    include_proxies: bool = True,
    include_logs: bool = True,
) -> OrganizeResult:
    """Organize a Sony SD card into clean `Photos/` & `Videos/` folders without ever touching source!"""
    if mode not in ("copy", "hardlink", "symlink"):
        raise ValueError(f"Unsupported mode {mode!r}; choose copy, hardlink, or symlink")

    if _is_symlink_or_junction(Path(source_root)):
        raise ValueError("Refusing symlink or junction source SD root.")
    if _is_symlink_or_junction(Path(dest_root)):
        raise ValueError("Refusing symlink or junction destination root.")
    src = source_root.resolve()
    dst = dest_root.resolve()
    # Guard against exporting inside the read-only source SD card!
    if dst == src or src in dst.parents:
        raise ValueError(
            f"Destination {dst} must NOT be inside source SD card {src} (source card stays strictly read-only!)"
        )

    def _ensure_safe_dest_parent(dest_file: Path) -> None:
        if _has_symlink_between(dest_file.parent, dst):
            raise ValueError(f"Refusing symlink or junction in destination path: {dest_file.name}")
        if _is_symlink_or_junction(dest_file):
            raise ValueError(f"Refusing symlink destination file: {dest_file.name}")
        rel_parts = dest_file.parent.relative_to(dst).parts
        cur = dst
        if not cur.exists():
            cur.mkdir(parents=True, exist_ok=True)
        if _is_symlink_or_junction(cur):
            raise ValueError("Refusing symlink destination root.")
        for part in rel_parts:
            cur = cur / part
            if _is_symlink_or_junction(cur):
                raise ValueError(f"Refusing symlink destination directory: {part}")
            if not cur.exists():
                cur.mkdir()
            if _is_symlink_or_junction(cur) or not cur.is_dir():
                raise ValueError(f"Refusing non-directory or symlink destination: {part}")
        if not dest_file.parent.resolve(strict=True).is_relative_to(dst):
            raise ValueError("Destination path escapes destination root.")

    items, ignored = scan_sony_sd_card(src)
    res = OrganizeResult(
        source_root=str(src),
        dest_root=str(dst),
        mode=mode,
        group_by_date=group_by_date,
        dry_run=dry_run,
        verify_sha256=verify_sha256,
        ignored_system_files=ignored,
    )

    for item in items:
        if not include_proxies and item.category == "Videos/Proxies":
            continue
        if not include_logs and item.category == "Slate_Logs":
            continue

        res.scanned_files += 1
        res.category_counts[item.category] = res.category_counts.get(item.category, 0) + 1
        if item.paired_with is not None:
            res.paired_xml_sidecars += 1

        target = _resolve_dest_path(dst, item, group_by_date)
        action_status = ""
        final_target = target
        src_sha: str | None = None

        try:
            # Handle existing destination: skip exact duplicate, or safely suffix non-identical collision!
            if target.exists() or target.is_symlink():
                same_file = False
                try:
                    if target.is_file() and target.stat().st_size == item.size_bytes:
                        src_sha = _sha256_file(item.source_path)
                        dst_sha = _sha256_file(target)
                        same_file = (src_sha == dst_sha)
                except OSError:
                    same_file = False

                if same_file:
                    res.skipped_duplicates += 1
                    res.actions.append({
                        "status": "skipped_duplicate",
                        "category": item.category,
                        "source": item.rel_source,
                        "dest": target.relative_to(dst).as_posix(),
                        "bytes": item.size_bytes,
                        "sha256": src_sha,
                    })
                    continue

                if src_sha is None:
                    src_sha = _sha256_file(item.source_path)
                final_target = target.with_name(f"{target.stem}_{src_sha[:8]}{target.suffix}")
                res.renamed_collisions += 1
                if final_target.exists() and final_target.stat().st_size == item.size_bytes:
                    if _sha256_file(final_target) == src_sha:
                        res.skipped_duplicates += 1
                        res.actions.append({
                            "status": "skipped_duplicate",
                            "category": item.category,
                            "source": item.rel_source,
                            "dest": final_target.relative_to(dst).as_posix(),
                            "bytes": item.size_bytes,
                            "sha256": src_sha,
                        })
                        continue

            if dry_run:
                if _has_symlink_between(final_target.parent, dst) or _is_symlink_or_junction(final_target):
                    raise ValueError(f"Refusing symlink destination path: {final_target.name}")
                action_status = f"would_{mode}"
            elif mode == "copy":
                _ensure_safe_dest_parent(final_target)
                src_sha, nbytes = _copy_atomic_verified(item.source_path, final_target, verify_sha256=verify_sha256)
                res.copied_files += 1
                res.bytes_transferred += nbytes
                action_status = "copied"
            elif mode == "hardlink":
                _ensure_safe_dest_parent(final_target)
                os.link(item.source_path, final_target)
                res.linked_files += 1
                action_status = "hardlinked"
            elif mode == "symlink":
                _ensure_safe_dest_parent(final_target)
                os.symlink(item.source_path, final_target)
                res.linked_files += 1
                action_status = "symlinked"

            act: dict[str, Any] = {
                "status": action_status,
                "category": item.category,
                "source": item.rel_source,
                "dest": final_target.relative_to(dst).as_posix(),
                "bytes": item.size_bytes,
                "date": item.capture_date,
            }
            if src_sha is not None:
                act["sha256"] = src_sha
            if item.paired_with is not None:
                act["paired_with"] = item.paired_with
            res.actions.append(act)
        except Exception as exc:
            res.errors.append(f"{item.rel_source}: {exc}")

    return res


def _build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="clean_media_organizer.py",
        description=(
            "Read-only Sony SD card -> clean Photos/ & Videos/ organizer "
            "(SHA-256 verified, Gyroflow XML auto-pairing, zero source mutation)."
        ),
    )
    p.add_argument("--source", required=True, type=Path, help="Sony SD card root (opened strictly read-only)")
    p.add_argument("--dest", required=True, type=Path, help="Clean destination root (must be outside source card)")
    p.add_argument("--mode", choices=("copy", "hardlink", "symlink"), default="copy")
    p.add_argument("--group-by-date", action="store_true", help="Group media into YYYY-MM-DD subfolders")
    p.add_argument("--dry-run", action="store_true", help="Plan and report without writing any files")
    p.add_argument("--no-verify", action="store_true", help="Skip post-copy SHA-256 readback verification")
    p.add_argument("--skip-proxies", action="store_true", help="Exclude PRIVATE/M4ROOT/SUB proxy clips")
    p.add_argument("--skip-logs", action="store_true", help="Exclude PRIVATE/CINEMALAB slate/thermal logs")
    p.add_argument("--json", action="store_true", help="Emit structured JSON summary")
    p.add_argument("--compact", action="store_true", help="Omit per-file actions array from JSON output")
    return p


def main(argv: Sequence[str] | None = None) -> int:
    args = _build_arg_parser().parse_args(argv)
    res = organize_sony_sd_card(
        args.source,
        args.dest,
        mode=args.mode,
        group_by_date=args.group_by_date,
        dry_run=args.dry_run,
        verify_sha256=not args.no_verify,
        include_proxies=not args.skip_proxies,
        include_logs=not args.skip_logs,
    )
    if args.json:
        print(json.dumps(res.to_dict(include_actions=not args.compact), indent=2))
    else:
        print(
            f"Clean Media Organizer ({ORGANIZER_VERSION}): scanned={res.scanned_files} "
            f"copied={res.copied_files} linked={res.linked_files} skipped_dup={res.skipped_duplicates} "
            f"renamed={res.renamed_collisions} paired_xml={res.paired_xml_sidecars} "
            f"bytes={res.bytes_transferred} dry_run={res.dry_run}"
        )
        for cat, cnt in sorted(res.category_counts.items()):
            print(f"  {cat:24s}: {cnt}")
        if res.errors:
            for e in res.errors:
                print(f"  ERROR: {e}", file=sys.stderr)
    return 0 if not res.errors else 1


if __name__ == "__main__":
    raise SystemExit(main())
