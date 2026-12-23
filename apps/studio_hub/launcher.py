#!/usr/bin/env python3
"""Desktop launcher for Project a7C II — Cinema Lab Studio Hub.

Starts the loopback-only stdlib HTTP/SSE server and opens the obsidian Studio Hub UI:
  - Uses native PyWebView desktop window when `webview` is installed (unless `--browser` is set).
  - Seamlessly falls back to the system default browser with zero extra dependencies.
  - Supports `--no-open` / `--port` for terminal, CI, or headless workflows.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import socket
import sys
import threading
import time
import webbrowser

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import hub_model as M  # noqa: E402
import server as S  # noqa: E402


def _pick_port(host: str, preferred: int) -> int:
    """Return `preferred` if bindable, otherwise ask the OS for a free loopback port."""
    if preferred == 0:
        return 0
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            sock.bind((host, preferred))
            return preferred
        except OSError:
            return 0


def launch_app(
    port: int = S.DEFAULT_PORT,
    prefer_browser: bool = False,
    no_open: bool = False,
) -> int:
    host = S.DEFAULT_HOST
    chosen = _pick_port(host, port)
    httpd, _ = S.create_server(host, chosen)
    actual_port = httpd.server_address[1]
    url = f"http://{host}:{actual_port}/"

    server_thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    server_thread.start()

    print(f"{M.APP_NAME} v{M.APP_VERSION}")
    print(f"  Target: Sony {M.TARGET_MODEL} (Ver. {M.TARGET_FIRMWARE}) · 0 NAND · 100% Volatile RAM")
    print(f"  URL:    {url}")
    print("  Press Ctrl+C to quit.")

    if not no_open and not prefer_browser:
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
            except Exception:
                # Fall back cleanly to system browser if native webview backend is unavailable
                pass

    if not no_open:
        threading.Timer(0.35, lambda: webbrowser.open(url)).start()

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
    """Prevent NoneType write crashes when packaged with PyInstaller --windowed on Windows."""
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
