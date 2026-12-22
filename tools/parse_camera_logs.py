#!/usr/bin/env python3
"""Read-only Sony a7C II (ILCE-7CM2) camera crash/hardware log & E: clip analyzer.

Parses the newest (or given) `CT6_*_rec_crash_diag*/readcheck_result.txt` dump from
`run_rec_crash_diag.py --go` (extracting clean ASCII records from Sony's binary
`AVCAM_ULOG` / `AVBBC_ULOG`, plus `klog`, `ULOG_PRT`, `ULOG_RBUFS`, `/log`, and
`CP_KPRINT`) and summarizes the newest clips on `E:\\PRIVATE\\M4ROOT\\CLIP` (read-only).
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
KIT_PRIV = ROOT / "a7cii-open-gate-kit-v1" / "windows" / "camera_private"
CLIP_DIR = Path(r"E:\PRIVATE\M4ROOT\CLIP")


def find_newest_diag() -> Path | None:
    if not KIT_PRIV.is_dir():
        return None
    cands = sorted(
        (p / "readcheck_result.txt" for p in KIT_PRIV.iterdir()
         if p.is_dir() and "rec_crash_diag" in p.name and (p / "readcheck_result.txt").is_file()),
        reverse=True,
    )
    return cands[0] if cands else None


def parse_dump(dump_path: Path, max_lines: int = 25) -> None:
    raw = dump_path.read_bytes()
    txt = raw.decode("utf-8", errors="replace")
    lines = txt.splitlines()
    print(f"=== DUMP: {dump_path.parent.name} ({len(raw):,} B, {len(lines):,} lines) ===")

    # 1. Live appFw / libmpr header
    for l in lines[:20]:
        if l.strip():
            print(" ", l)

    # 2. /log files & /proc/osal/ulogio summary
    s_u = next((i for i, l in enumerate(lines) if "== file /proc/osal/ulogio" in l), None)
    if s_u is not None:
        print("\n--- /proc/osal/ulogio ---")
        for l in lines[s_u + 1 : s_u + 35]:
            if l.startswith("== file_end"):
                break
            if any(k in l for k in ("Recover", "Error", "Buffer", "Debug", "alog")):
                print(" ", l)

    # 3. klog anomalies (skip normal boot PCIe BAR/cache messages)
    s_k = next((i for i, l in enumerate(lines) if "== klog raw" in l), None)
    e_k = next((i for i, l in enumerate(lines) if "== klog end" in l), None)
    if s_k is not None and e_k is not None:
        ksub = lines[s_k + 1 : e_k]
        kerr = [
            l for l in ksub
            if re.search(r"(panic|oops|bug:|hung|abort|fatal|watchdog|segfault|unhandled|exception|cp.*err|imager|camcore|dfe)", l, re.I)
            and not re.search(r"(BAR \d: failed|parent cpu|parent soc|cannot open cp filter|tbl_valid)", l, re.I)
        ]
        print(f"\n--- klog ({len(ksub)} lines, {len(kerr)} critical hits) ---")
        for l in kerr[-max_lines:]:
            print(" ", l[:150])

    # 4. ULOG_PRT
    s_p = next((i for i, l in enumerate(lines) if "== ULOG_PRT raw" in l), None)
    e_p = next((i for i, l in enumerate(lines) if "== ULOG_PRT end" in l), None)
    if s_p is not None and e_p is not None:
        psub = [l.strip() for l in lines[s_p + 1 : e_p] if l.strip()]
        print(f"\n--- ULOG_PRT ({len(psub)} non-empty lines, tail {min(12, len(psub))}) ---")
        for l in psub[-12:]:
            print(" ", l[:150])

    # 5. Binary-framed AVCAM_ULOG & AVBBC_ULOG ASCII extraction
    for tag in ("AVCAM_ULOG", "AVBBC_ULOG"):
        a = raw.find(f"== {tag} raw ".encode())
        b = raw.find(f"== {tag} end".encode(), a) if a >= 0 else -1
        if a < 0 or b < 0:
            continue
        chunk = raw[a:b]
        msgs = [
            m.decode("ascii", "ignore").strip()
            for m in re.findall(rb"\[[A-Za-z0-9_ -]{4,14}\][^\x00-\x08\x0b-\x1f\x7f-\xff]{3,160}", chunk)
        ]
        real_errs = [
            s for s in msgs
            if re.search(r"(err\s*=\s*-?[1-9]|FAIL|FATAL|ABORT|ASSERT|DROP|OVERFLOW|UNDERFLOW|TIMEOUT|EXCEP|ERROR)", s, re.I)
            and "COVERAGE" not in s and "TRANS(" not in s
        ]
        print(f"\n--- {tag} ({len(chunk):,} B, {len(msgs)} msgs, {len(real_errs)} real errors) ---")
        for s in real_errs[-max_lines:]:
            print("  !", s[:150])
        enc_tail = [s for s in msgs if re.search(r"(ENC_OPEN|ENC_CLOSE|REC_START|REC_STOP|DEC_OPEN|DEC_CLOSE|err\s*=)", s, re.I)]
        print(f"  Recent codec/rec lifecycle ({min(12, len(enc_tail))} of {len(enc_tail)}):")
        for s in enc_tail[-12:]:
            print("   ", s[:150])


def inspect_clips(n_recent: int = 10) -> None:
    if not CLIP_DIR.is_dir():
        print("\n=== E: SD CARD: not mounted (read-only check skipped) ===")
        return
    clips = sorted(CLIP_DIR.glob("C*.MP4"))[-n_recent:]
    print(f"\n=== E: NEWEST {len(clips)} CLIPS (READ-ONLY) ===")
    for c in clips:
        st = c.stat()
        xml = c.parent / (c.stem + "M01.XML")
        info = ""
        if xml.is_file():
            xt = xml.read_text(encoding="utf-8", errors="ignore")
            m_dur = re.search(r'Duration value="(\d+)"', xt)
            m_fps = re.search(r'captureFps="([^"]+)"', xt)
            m_cod = re.search(r'videoCodec="([^"]+)"', xt)
            m_gam = re.search(r'CaptureGammaEquation" value="([^"]+)"', xt)
            info = (
                f" frames={m_dur.group(1) if m_dur else '?'}"
                f" fps={m_fps.group(1) if m_fps else '?'}"
                f" codec={m_cod.group(1) if m_cod else '?'}"
                f" gamma={m_gam.group(1) if m_gam else '?'}"
            )
        print(f"  {c.name}: {st.st_size / 1e6:7.2f} MB{info}")
    if clips:
        latest = clips[-1]
        for fp in ("ffprobe", r"C:\ffmpeg\bin\ffprobe.exe"):
            try:
                r = subprocess.run(
                    [fp, "-v", "error", "-show_streams", "-show_format", str(latest)],
                    capture_output=True, text=True, timeout=15,
                )
                if r.returncode == 0:
                    print(f"  ffprobe {latest.name}:")
                    for ln in r.stdout.splitlines():
                        if any(k in ln for k in ("codec_name=", "width=", "height=", "pix_fmt=", "avg_frame_rate=", "nb_frames=", "duration=", "bit_rate=", "codec_tag_string=")):
                            print("   ", ln)
                    break
            except Exception:
                pass


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("dump", nargs="?", help="Optional path to readcheck_result.txt (default: newest rec_crash_diag)")
    ap.add_argument("--clips", type=int, default=10, help="Number of newest E: clips to inspect (default: 10)")
    args = ap.parse_args()
    dp = Path(args.dump) if args.dump else find_newest_diag()
    if dp is None or not dp.is_file():
        print("No CT6_*_rec_crash_diag* dump found. Run run_rec_crash_diag.py --go first.", file=sys.stderr)
    else:
        parse_dump(dp)
    inspect_clips(args.clips)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
