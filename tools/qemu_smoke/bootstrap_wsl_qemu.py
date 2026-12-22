#!/usr/bin/env python3
"""Unprivileged user-space bootstrap for qemu-aarch64-static in WSL2 Ubuntu."""
import gzip
import lzma
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

sys.dont_write_bytecode = True

# Target dir for the downloaded qemu-aarch64-static (WSL path). Never written into the repo:
#   argv[1]  >  $A7CII_QEMU_BENCH/wsl-tools  >  ~/.cache/a7cii-qemu-bench/wsl-tools
if len(sys.argv) > 1:
    TOOLS_DIR = Path(sys.argv[1])
elif os.environ.get("A7CII_QEMU_BENCH"):
    TOOLS_DIR = Path(os.environ["A7CII_QEMU_BENCH"]) / "wsl-tools"
else:
    TOOLS_DIR = Path.home() / ".cache" / "a7cii-qemu-bench" / "wsl-tools"
QEMU_BIN = TOOLS_DIR / "qemu-aarch64-static"


def find_deb_url() -> str:
    indexes = [
        ("http://security.ubuntu.com/ubuntu/", "dists/noble-security/universe/binary-amd64/Packages.xz"),
        ("http://archive.ubuntu.com/ubuntu/", "dists/noble-updates/universe/binary-amd64/Packages.xz"),
        ("http://archive.ubuntu.com/ubuntu/", "dists/noble/universe/binary-amd64/Packages.xz"),
        ("http://archive.ubuntu.com/ubuntu/", "dists/noble/universe/binary-amd64/Packages.gz"),
    ]
    for mirror, rel in indexes:
        url = mirror + rel
        try:
            raw = urllib.request.urlopen(url, timeout=30).read()
            text = (lzma.decompress(raw) if rel.endswith(".xz") else gzip.decompress(raw)).decode("utf-8", "ignore")
            for stanza in text.split("\n\n"):
                if "\nPackage: qemu-user-static\n" in ("\n" + stanza):
                    m = re.search(r"^Filename:\s*(\S+)", stanza, re.M)
                    if m:
                        return mirror + m.group(1)
        except Exception as exc:
            print(f"Index probe {url} failed: {exc}", file=sys.stderr)
    raise SystemExit("Could not locate qemu-user-static in Ubuntu Noble apt indexes")


def ensure_qemu_aarch64() -> Path:
    if QEMU_BIN.is_file() and os.access(QEMU_BIN, os.X_OK):
        r = subprocess.run([str(QEMU_BIN), "--version"], capture_output=True, text=True)
        if r.returncode == 0:
            print(r.stdout.splitlines()[0])
            return QEMU_BIN

    TOOLS_DIR.mkdir(parents=True, exist_ok=True)
    deb_url = find_deb_url()
    deb_name = deb_url.rsplit("/", 1)[-1]

    with tempfile.TemporaryDirectory(prefix="a7c2_qemu_") as td:
        td_path = Path(td)
        deb_path = td_path / deb_name
        print(f"Downloading {deb_url} ...")
        urllib.request.urlretrieve(deb_url, deb_path)
        ext_dir = td_path / "extract"
        ext_dir.mkdir()
        subprocess.run(["dpkg", "-x", str(deb_path), str(ext_dir)], check=True)
        extracted = ext_dir / "usr" / "bin" / "qemu-aarch64-static"
        if not extracted.is_file():
            raise SystemExit("Extracted package missing usr/bin/qemu-aarch64-static")
        shutil.copy2(extracted, QEMU_BIN)
        os.chmod(QEMU_BIN, 0o755)

    subprocess.run([str(QEMU_BIN), "--version"], check=True)
    return QEMU_BIN


if __name__ == "__main__":
    p = ensure_qemu_aarch64()
    print(f"READY: {p}")
