#!/usr/bin/env python3
"""Desktop launcher for Project a7C II — Cinema Lab Studio Hub.

Starts the loopback-only stdlib HTTP/SSE server and opens the obsidian Studio Hub UI:
  - Uses native PyWebView desktop window when `webview` is installed (unless `--browser` is set).
  - Seamlessly falls back to the system default browser with zero extra dependencies
    (using `/usr/bin/open` on macOS to avoid AppleScript TCC / Python 3.14 `webbrowser` stalls).
  - Supports `--no-open` / `--port` for terminal, CI, or headless workflows.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import threading
import time
import webbrowser

sys.dont_write_bytecode = True

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import hub_model as M  # noqa: E402
import server as S  # noqa: E402


def _bootstrap_macos_env() -> None:
    """Ensure Finder-launched macOS .app bundles see Homebrew tools & libusb."""
    if sys.platform != "darwin":
        return
    extra_bins = [d for d in ("/opt/homebrew/bin", "/usr/local/bin") if os.path.isdir(d)]
    if extra_bins:
        cur = os.environ.get("PATH", "")
        parts = [p for p in cur.split(":") if p]
        for b in reversed(extra_bins):
            if b not in parts:
                parts.insert(0, b)
        os.environ["PATH"] = ":".join(parts)
    extra_libs = [d for d in ("/opt/homebrew/lib", "/usr/local/lib") if os.path.isdir(d)]
    if extra_libs:
        cur_lib = os.environ.get("DYLD_FALLBACK_LIBRARY_PATH", "")
        parts = [p for p in cur_lib.split(":") if p]
        for libd in extra_libs:
            if libd not in parts:
                parts.append(libd)
        os.environ["DYLD_FALLBACK_LIBRARY_PATH"] = ":".join(parts)


def _pick_port(host: str, preferred: int) -> int:
    """Return `preferred` if bindable without SO_REUSEADDR aliasing, otherwise 0."""
    if preferred <= 0:
        return 0
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        try:
            sock.bind((host, preferred))
            return preferred
        except OSError:
            return 0


def _bind_server(host: str, preferred: int):
    """Bind loopback HTTP server, falling back cleanly to an ephemeral port on EADDRINUSE."""
    chosen = _pick_port(host, preferred)
    try:
        return S.create_server(host, chosen)
    except OSError:
        if chosen != 0:
            return S.create_server(host, 0)
        raise


def _wait_for_server(host: str, port: int, timeout: float = 3.0) -> bool:
    """Poll loopback TCP until the local HTTP server is actively accepting connections."""
    deadline = time.monotonic() + max(0.2, timeout)
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.25):
                return True
        except OSError:
            time.sleep(0.05)
    return False


def _open_in_browser(url: str) -> bool:
    """Open URL in the user's browser reliably across macOS, Windows, and Linux."""
    if sys.platform == "darwin":
        # Prefer LaunchServices `/usr/bin/open` over Python stdlib `webbrowser`
        # (MacOSXOSAScript uses `osascript`, which can fail silently under macOS TCC / .app bundles).
        open_bin = "/usr/bin/open" if os.path.isfile("/usr/bin/open") else shutil.which("open")
        if open_bin:
            try:
                proc = subprocess.Popen(
                    [open_bin, url],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                )
                # Catch immediate launch failures without blocking GUI startup.
                time.sleep(0.08)
                rc = proc.poll()
                if rc is None or rc == 0:
                    return True
            except OSError:
                pass
    try:
        return bool(webbrowser.open(url, new=1))
    except Exception:
        return False


def launch_app(
    port: int = S.DEFAULT_PORT,
    prefer_browser: bool = False,
    no_open: bool = False,
) -> int:
    _bootstrap_macos_env()
    host = S.DEFAULT_HOST
    httpd, _ = _bind_server(host, port)
    actual_port = httpd.server_address[1]
    url = f"http://{host}:{actual_port}/"

    server_thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    server_thread.start()
    _wait_for_server(host, actual_port, timeout=3.0)

    print(f"{M.APP_NAME} v{M.APP_VERSION}")
    print(f"  Target: Sony {M.TARGET_MODEL} (Ver. {M.TARGET_FIRMWARE}) · 0 NAND · 100% Volatile RAM")
    print(f"  URL:    {url}")
    if sys.platform == "darwin":
        print("  Tip:    If the browser does not open automatically, paste the URL above or run with --browser.")
    print("  Press Ctrl+C to quit.", flush=True)

    env_browser = os.environ.get("STUDIO_HUB_BROWSER", "").strip().lower() in ("1", "true", "yes")
    use_browser = prefer_browser or env_browser

    if not no_open and not use_browser:
        try:
            import webview  # type: ignore[import-not-found]
        except Exception:
            webview = None
        if webview is not None:
            try:
                webview.create_window(
                    M.APP_NAME,
                    url,
                    width=1380,
                    height=880,
                    min_size=(980, 680),
                    background_color="#07090e",
                )
                webview.start()
                httpd.shutdown()
                httpd.server_close()
                return 0
            except Exception as exc:
                # Fall back cleanly to system browser if native webview backend is unavailable
                # (e.g., macOS Python 3.14 without PyObjC Cocoa/WebKit wheels or headless shell).
                print(f"  Notice: Native window unavailable ({type(exc).__name__}); opening in default browser...", flush=True)

    if not no_open:
        def _delayed_open() -> None:
            if not _open_in_browser(url):
                print(f"  Notice: Could not auto-open browser. Open {url} manually.", flush=True)
        threading.Thread(target=_delayed_open, daemon=True).start()

    try:
        while server_thread.is_alive():
            time.sleep(0.4)
    except KeyboardInterrupt:
        print("\nShutting down Studio Hub...")
    finally:
        httpd.shutdown()
        httpd.server_close()
    return 0


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=f"Launch {M.APP_NAME}.")
    ap.add_argument(
        "--port",
        type=int,
        default=int(os.environ.get("STUDIO_HUB_PORT", str(S.DEFAULT_PORT))),
        help=f"Loopback port to bind (default: {S.DEFAULT_PORT}; 0 picks an ephemeral port).",
    )
    ap.add_argument(
        "--browser",
        action="store_true",
        help="Open directly in the default system browser instead of optional PyWebView window.",
    )
    ap.add_argument(
        "--no-open",
        "--no-browser",
        dest="no_open",
        action="store_true",
        help="Start the local server without opening a browser or desktop window.",
    )
    return ap


def _ensure_stdio() -> None:
    """Prevent NoneType write crashes when packaged with PyInstaller --windowed on Windows/macOS."""
    if sys.stdout is None:
        sys.stdout = open(os.devnull, "w", encoding="utf-8")
    if sys.stderr is None:
        sys.stderr = open(os.devnull, "w", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    _ensure_stdio()
    args = build_parser().parse_args(argv)
    return launch_app(port=args.port, prefer_browser=args.browser, no_open=args.no_open)


if __name__ == "__main__":
    raise SystemExit(main())
