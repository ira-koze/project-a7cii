"""Local HTTP+JSON + SSE USB Bridge for the Sony a7C II iOS/iPadOS Companion App.

Runs on macOS, Windows, or a pocket Raspberry Pi Zero 2 W plugged into the a7C II over USB-C.

Security controls:
  - Binds to 127.0.0.1 by default; requires explicit --lan to bind 0.0.0.0 (use only on a
    trusted local hotspot / private Wi-Fi).
  - Requires a cryptographically random per-session Bearer token (constant-time hmac.compare_digest)
    on every /api/* endpoint.
  - Strict allowlist of validated apply_a7cii_suite.py flags via loader_model.plan_from_dict()
    and loader_model.build_cli_args(). Always invokes subprocess with shell=False (zero shell
    or command injection surface).
  - 16 KiB JSON request body size limit and single-active-job mutual exclusion (409 Conflict).
  - Never returns stack traces, tokens, or host filesystem paths in API error responses.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import hmac
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import queue
import re
import secrets
import socket
import subprocess
import sys
import threading
import time
from typing import Any, Callable, Iterable, Sequence
from urllib.parse import urlparse

HERE = Path(__file__).resolve().parent
DESKTOP_DIR = HERE.parent / "desktop"
if str(DESKTOP_DIR) not in sys.path:
    sys.path.insert(0, str(DESKTOP_DIR))

import loader_model as M  # noqa: E402

BRIDGE_VERSION = "2.6.0"
DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8742
MAX_BODY_BYTES = 16 * 1024
MAX_LOG_LINES = 500
MAX_JOB_HISTORY = 64
MAX_SSE_SUBSCRIBERS = 16
AUTH_FAIL_WINDOW_SEC = 60.0
AUTH_FAIL_MAX_ATTEMPTS = 10
AUTH_LOCKOUT_SEC = 60.0
AUTH_TRACKED_IPS_MAX = 256
CANCEL_KILL_TIMEOUT_SEC = 3.0
JOB_ID_RE = re.compile(r"^[0-9a-f]{16}$")


class TooManySubscribersError(Exception):
    """Raised when a running job already has MAX_SSE_SUBSCRIBERS active SSE streams."""


class JobHandle:
    """Abstraction over a running subprocess or test runner so jobs can be cancelled cleanly."""

    def terminate(self) -> None:
        pass


@dataclass
class JobState:
    job_id: str
    mode: str
    family: str
    action: str
    cli_args: list[str]
    status: str = "running"  # "running" | "succeeded" | "failed" | "cancelled"
    step: int = 0
    total_steps: int = 1
    current_label: str = "Starting..."
    exit_code: int | None = None
    error: str | None = None
    created_at: float = field(default_factory=time.time)
    finished_at: float | None = None
    lines: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    _lock: threading.Lock = field(default_factory=threading.Lock, repr=False)
    _subscribers: list[queue.Queue[tuple[str, dict[str, Any]] | None]] = field(
        default_factory=list, repr=False
    )
    _handle: JobHandle | None = field(default=None, repr=False)
    _cancelled: bool = field(default=False, repr=False)
    max_subscribers: int = MAX_SSE_SUBSCRIBERS

    def snapshot(self) -> dict[str, Any]:
        with self._lock:
            return {
                "job_id": self.job_id,
                "mode": self.mode,
                "family": self.family,
                "action": self.action,
                "cli_args": list(self.cli_args),
                "status": self.status,
                "step": self.step,
                "total_steps": self.total_steps,
                "current_label": self.current_label,
                "exit_code": self.exit_code,
                "error": self.error,
                "lines": list(self.lines),
                "warnings": list(self.warnings),
            }

    def subscribe(self) -> tuple[list[tuple[str, dict[str, Any]]], queue.Queue[tuple[str, dict[str, Any]] | None] | None]:
        with self._lock:
            backlog: list[tuple[str, dict[str, Any]]] = [
                ("log", {"line": ln}) for ln in self.lines
            ]
            backlog.append(
                (
                    "progress",
                    {
                        "step": self.step,
                        "total_steps": self.total_steps,
                        "label": self.current_label,
                        "status": self.status,
                    },
                )
            )
            if self.status != "running":
                backlog.append(
                    (
                        "done",
                        {
                            "status": self.status,
                            "exit_code": self.exit_code,
                            "error": self.error,
                        },
                    )
                )
                return backlog, None
            if len(self._subscribers) >= self.max_subscribers:
                raise TooManySubscribersError(
                    f"Subscriber limit ({self.max_subscribers}) reached for job {self.job_id}."
                )
            q: queue.Queue[tuple[str, dict[str, Any]] | None] = queue.Queue(maxsize=256)
            self._subscribers.append(q)
            return backlog, q

    def unsubscribe(self, q: queue.Queue[tuple[str, dict[str, Any]] | None]) -> None:
        with self._lock:
            if q in self._subscribers:
                self._subscribers.remove(q)

    def emit_line(self, line: str) -> None:
        upd = M.parse_progress_line(line)
        with self._lock:
            self.lines.append(line)
            if len(self.lines) > MAX_LOG_LINES:
                self.lines = self.lines[-MAX_LOG_LINES:]
            events: list[tuple[str, dict[str, Any]]] = [("log", {"line": line})]
            if upd is not None:
                if upd.total_steps:
                    self.total_steps = upd.total_steps
                if upd.step is not None:
                    self.step = upd.step
                if upd.label:
                    self.current_label = upd.label
                events.append(
                    (
                        "progress",
                        {
                            "step": self.step,
                            "total_steps": self.total_steps,
                            "label": self.current_label,
                            "status": self.status,
                        },
                    )
                )
            self._fanout_locked(events)

    def finish(self, exit_code: int, error: str | None = None) -> None:
        with self._lock:
            self.exit_code = exit_code
            self.finished_at = time.time()
            if self._cancelled:
                self.status = "cancelled"
                self.current_label = "Cancelled by client."
                self.error = None
            elif exit_code == 0 and not error:
                self.status = "succeeded"
                self.step = self.total_steps
                self.current_label = "Completed cleanly."
                self.error = None
            else:
                self.status = "failed"
                self.error = error or f"Launcher exited with code {exit_code}."
                self.current_label = self.error
            self._fanout_locked(
                [
                    (
                        "progress",
                        {
                            "step": self.step,
                            "total_steps": self.total_steps,
                            "label": self.current_label,
                            "status": self.status,
                        },
                    ),
                    (
                        "done",
                        {
                            "status": self.status,
                            "exit_code": self.exit_code,
                            "error": self.error,
                        },
                    ),
                ]
            )
            for q in self._subscribers:
                try:
                    q.put_nowait(None)
                except queue.Full:
                    pass
            self._subscribers.clear()

    def request_cancel(self) -> bool:
        with self._lock:
            if self.status != "running":
                return False
            self._cancelled = True
            handle = self._handle
        if handle is not None:
            handle.terminate()
        return True

    def set_handle(self, handle: JobHandle | None) -> None:
        with self._lock:
            self._handle = handle
            should_kill = self._cancelled
        if should_kill and handle is not None:
            handle.terminate()

    def _fanout_locked(self, events: Sequence[tuple[str, dict[str, Any]]]) -> None:
        for q in list(self._subscribers):
            for ev in events:
                try:
                    q.put_nowait(ev)
                except queue.Full:
                    pass


class SubprocessJobHandle(JobHandle):
    def __init__(
        self,
        proc: subprocess.Popen[str],
        kill_timeout: float = CANCEL_KILL_TIMEOUT_SEC,
    ) -> None:
        self._proc = proc
        self._kill_timeout = kill_timeout
        self._lock = threading.Lock()
        self._terminating = False

    def terminate(self) -> None:
        with self._lock:
            if self._terminating:
                return
            self._terminating = True
        if self._proc.poll() is not None:
            return
        try:
            self._proc.terminate()
        except OSError:
            return
        try:
            self._proc.wait(timeout=self._kill_timeout)
        except subprocess.TimeoutExpired:
            if self._proc.poll() is None:
                try:
                    self._proc.kill()
                except OSError:
                    pass
        except OSError:
            pass


RunnerFn = Callable[[list[str], JobState], int]
UsbDetectorFn = Callable[[], tuple[list[M.DetectedCamera], str | None]]


def make_subprocess_runner(suite_script: Path) -> RunnerFn:
    """Default runner: launches tools/apply_a7cii_suite.py with shell=False and allowlisted argv."""

    def run(cli_args: list[str], job: JobState) -> int:
        if not suite_script.is_file():
            job.emit_line("FAIL  Suite launcher script is not present on this bridge host.")
            return 1
        cmd = [sys.executable, "-B", str(suite_script), *cli_args]
        env = dict(os.environ)
        env["PYTHONUNBUFFERED"] = "1"
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            cwd=str(suite_script.parent.parent),
            env=env,
            shell=False,
        )
        job.set_handle(SubprocessJobHandle(proc))
        try:
            assert proc.stdout is not None
            for raw in proc.stdout:
                job.emit_line(raw.rstrip("\r\n"))
            return proc.wait()
        finally:
            job.set_handle(None)

    return run


class BridgeRuntime:
    """Thread-safe controller holding session token, job registry, and USB detector."""

    def __init__(
        self,
        token: str | None = None,
        suite_script: Path | None = None,
        runner: RunnerFn | None = None,
        usb_detector: UsbDetectorFn | None = None,
        lan_enabled: bool = False,
        max_job_history: int = MAX_JOB_HISTORY,
        max_sse_subscribers: int = MAX_SSE_SUBSCRIBERS,
        auth_fail_max: int = AUTH_FAIL_MAX_ATTEMPTS,
        auth_window_sec: float = AUTH_FAIL_WINDOW_SEC,
        auth_lockout_sec: float = AUTH_LOCKOUT_SEC,
    ) -> None:
        self.token = token or secrets.token_urlsafe(32)
        self.suite_script = suite_script or M.resolve_suite_script(HERE)
        self.runner = runner or make_subprocess_runner(self.suite_script)
        self.usb_detector = usb_detector or M.detect_usb_cameras
        self.lan_enabled = lan_enabled
        self.max_job_history = max(1, int(max_job_history))
        self.max_sse_subscribers = max(1, int(max_sse_subscribers))
        self.auth_fail_max = max(1, int(auth_fail_max))
        self.auth_window_sec = float(auth_window_sec)
        self.auth_lockout_sec = float(auth_lockout_sec)

        self._lock = threading.Lock()
        self._jobs: dict[str, JobState] = {}
        self._active_job_id: str | None = None
        self._auth_failures: dict[str, list[float]] = {}
        self._auth_locked_until: dict[str, float] = {}

    def verify_bearer(self, auth_header: str | None) -> bool:
        if not auth_header or not auth_header.startswith("Bearer "):
            return False
        supplied = auth_header[len("Bearer "):].strip()
        if not supplied:
            return False
        return hmac.compare_digest(supplied, self.token)

    def is_auth_throttled(self, client_ip: str, now: float | None = None) -> float:
        """Per-IP failed-auth backoff for --lan mode; returns remaining lockout seconds (0 if allowed)."""
        if not self.lan_enabled:
            return 0.0
        t = time.monotonic() if now is None else now
        with self._lock:
            until = self._auth_locked_until.get(client_ip, 0.0)
            if t < until:
                return until - t
            if client_ip in self._auth_locked_until:
                self._auth_locked_until.pop(client_ip, None)
            return 0.0

    def record_auth_failure(self, client_ip: str, now: float | None = None) -> None:
        if not self.lan_enabled:
            return
        t = time.monotonic() if now is None else now
        cutoff = t - self.auth_window_sec
        with self._lock:
            if client_ip not in self._auth_failures and len(self._auth_failures) >= AUTH_TRACKED_IPS_MAX:
                oldest_ip = next(iter(self._auth_failures))
                self._auth_failures.pop(oldest_ip, None)
                self._auth_locked_until.pop(oldest_ip, None)
            attempts = [ts for ts in self._auth_failures.get(client_ip, []) if ts >= cutoff]
            attempts.append(t)
            if len(attempts) >= self.auth_fail_max:
                self._auth_locked_until[client_ip] = t + self.auth_lockout_sec
                self._auth_failures.pop(client_ip, None)
            else:
                self._auth_failures[client_ip] = attempts

    def clear_auth_failures(self, client_ip: str) -> None:
        if not self.lan_enabled:
            return
        with self._lock:
            self._auth_failures.pop(client_ip, None)
            self._auth_locked_until.pop(client_ip, None)

    def _prune_jobs_locked(self) -> None:
        finished_ids = [
            jid for jid, j in self._jobs.items()
            if jid != self._active_job_id and j.status != "running"
        ]
        overflow = len(finished_ids) - self.max_job_history
        if overflow > 0:
            for jid in finished_ids[:overflow]:
                self._jobs.pop(jid, None)

    def status_payload(self) -> dict[str, Any]:
        cams, usb_err = self.usb_detector()
        with self._lock:
            active_id = self._active_job_id
            active_job = self._jobs.get(active_id) if active_id else None
        return {
            "bridge_version": BRIDGE_VERSION,
            "platform": sys.platform,
            "lan_enabled": self.lan_enabled,
            "suite_available": self.suite_script.is_file(),
            "cameras": [c.to_dict() for c in cams],
            "usb_error": usb_err,
            "active_job_id": active_id if (active_job and active_job.status == "running") else None,
        }

    def plan_preview(self, payload: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        """Validate-only dry plan (no job, no subprocess). Additive `warnings` are non-fatal."""
        plan, action, errors = M.plan_from_dict(payload)
        if errors or plan is None or action is None:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Invalid plan.", "details": errors, "warnings": []}
        try:
            cli_args = M.build_cli_args(plan, action=action)
        except ValueError as exc:
            return HTTPStatus.BAD_REQUEST, {"valid": False, "error": "Invalid plan.", "details": [str(exc)], "warnings": []}
        return HTTPStatus.OK, {
            "valid": True,
            "mode": plan.mode,
            "family": plan.effective_family(),
            "action": action,
            "wake_heal_active": M.wake_heal_family(plan) is not None,
            "cli_args": cli_args,
            "total_steps": max(1, M.estimate_step_count(plan)),
            "warnings": M.plan_warnings(plan),
        }

    def start_job(self, payload: dict[str, Any]) -> tuple[int, dict[str, Any]]:
        plan, action, errors = M.plan_from_dict(payload)
        if errors or plan is None or action is None:
            return HTTPStatus.BAD_REQUEST, {"error": "Invalid job request.", "details": errors}

        try:
            cli_args = M.build_cli_args(plan, action=action)
        except ValueError as exc:
            return HTTPStatus.BAD_REQUEST, {"error": "Invalid job configuration.", "details": [str(exc)]}

        with self._lock:
            if self._active_job_id is not None:
                prev = self._jobs.get(self._active_job_id)
                if prev is not None and prev.status == "running":
                    return HTTPStatus.CONFLICT, {
                        "error": "Another job is already running on this bridge.",
                        "active_job_id": prev.job_id,
                    }

            job_id = secrets.token_hex(8)
            job = JobState(
                job_id=job_id,
                mode=plan.mode,
                family=plan.effective_family(),
                action=action,
                cli_args=cli_args,
                total_steps=max(1, M.estimate_step_count(plan)),
                warnings=M.plan_warnings(plan),
                max_subscribers=self.max_sse_subscribers,
            )
            self._jobs[job_id] = job
            self._active_job_id = job_id
            self._prune_jobs_locked()

        def worker() -> None:
            try:
                code = self.runner(list(cli_args), job)
                job.finish(int(code))
            except Exception as exc:
                job.emit_line(f"FAIL  Bridge worker error ({type(exc).__name__}).")
                job.finish(1, error=f"Worker error: {type(exc).__name__}")
            finally:
                with self._lock:
                    if self._active_job_id == job_id:
                        self._active_job_id = None
                    self._prune_jobs_locked()

        threading.Thread(target=worker, daemon=True).start()
        return HTTPStatus.ACCEPTED, job.snapshot()

    def get_job(self, job_id: str) -> JobState | None:
        if not JOB_ID_RE.fullmatch(job_id):
            return None
        with self._lock:
            return self._jobs.get(job_id)


def make_handler_class(runtime: BridgeRuntime) -> type[BaseHTTPRequestHandler]:
    class BridgeHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, format: str, *args: Any) -> None:
            # Suppress noisy stdout access logs & prevent accidental header leakage
            return

        def _consume_small_unread_body(self) -> bool:
            """Drain a small (<= MAX_BODY_BYTES) unread POST body before replying.
            Returns True if the body was completely consumed (or none present),
            False if the body is oversized or indeterminate and needs graceful half-close.
            """
            if self.command != "POST" or getattr(self, "_body_consumed", False):
                return True
            raw_len = self.headers.get("Content-Length")
            if raw_len is None:
                return False
            try:
                length = int(raw_len)
            except ValueError:
                return False
            if length == 0:
                self._body_consumed = True
                return True
            if 0 < length <= MAX_BODY_BYTES:
                try:
                    self.rfile.read(length)
                    self._body_consumed = True
                    return True
                except OSError:
                    return False
            return False

        def _send_json(
            self,
            status: int,
            body: dict[str, Any],
            extra_headers: dict[str, str] | None = None,
        ) -> None:
            fully_consumed = self._consume_small_unread_body()
            raw = (json.dumps(body, separators=(",", ":")) + "\n").encode("utf-8")
            self.send_response(int(status))
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "close")
            self.send_header("X-Content-Type-Options", "nosniff")
            if extra_headers:
                for hk, hv in extra_headers.items():
                    self.send_header(hk, hv)
            self.end_headers()
            self.close_connection = True
            self.wfile.write(raw)
            self.wfile.flush()
            if not fully_consumed:
                # RFC 7230 Section 6.6 graceful close: half-close write side and drain
                # a bounded unread POST body so Windows/POSIX TCP stacks do not emit RST
                # before the client finishes reading an early 401/413 error response.
                try:
                    self.connection.shutdown(socket.SHUT_WR)
                    self.connection.settimeout(0.05)
                    remaining = 256 * 1024
                    while remaining > 0:
                        chunk = self.connection.recv(min(8192, remaining))
                        if not chunk:
                            break
                        remaining -= len(chunk)
                except OSError:
                    pass

        def _require_auth(self) -> bool:
            client_ip = (self.client_address[0] if self.client_address else "") or "unknown"
            retry_after = runtime.is_auth_throttled(client_ip)
            if retry_after > 0.0:
                self._send_json(
                    HTTPStatus.TOO_MANY_REQUESTS,
                    {"error": "Too many failed authentication attempts. Retry later."},
                    extra_headers={"Retry-After": str(max(1, int(retry_after + 0.999)))},
                )
                return False
            if runtime.verify_bearer(self.headers.get("Authorization")):
                runtime.clear_auth_failures(client_ip)
                return True
            runtime.record_auth_failure(client_ip)
            self._send_json(
                HTTPStatus.UNAUTHORIZED,
                {"error": "Unauthorized. Provide a valid Authorization: Bearer token."},
            )
            return False

        def do_GET(self) -> None:
            path = urlparse(self.path).path
            if path == "/health":
                self._send_json(HTTPStatus.OK, {"ok": True, "bridge_version": BRIDGE_VERSION})
                return

            if not path.startswith("/api/"):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})
                return

            if not self._require_auth():
                return

            if path == "/api/status":
                self._send_json(HTTPStatus.OK, runtime.status_payload())
                return

            if path == "/api/modes":
                self._send_json(HTTPStatus.OK, M.catalog_as_dict())
                return

            m_poll = re.fullmatch(r"/api/jobs/([0-9a-f]{16})", path)
            if m_poll:
                job = runtime.get_job(m_poll.group(1))
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                self._send_json(HTTPStatus.OK, job.snapshot())
                return

            m_sse = re.fullmatch(r"/api/jobs/([0-9a-f]{16})/events", path)
            if m_sse:
                job = runtime.get_job(m_sse.group(1))
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                self._stream_sse(job)
                return

            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})

        def do_POST(self) -> None:
            self._body_consumed = False
            path = urlparse(self.path).path
            if not path.startswith("/api/"):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})
                return

            if not self._require_auth():
                return

            if path == "/api/jobs":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.start_job(body)
                self._send_json(status, resp)
                return

            if path == "/api/plan":
                body, err_status, err_msg = self._read_json_body()
                if body is None:
                    self._send_json(err_status, {"error": err_msg})
                    return
                status, resp = runtime.plan_preview(body)
                self._send_json(status, resp)
                return

            m_cancel = re.fullmatch(r"/api/jobs/([0-9a-f]{16})/cancel", path)
            if m_cancel:
                job = runtime.get_job(m_cancel.group(1))
                if job is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "Job not found."})
                    return
                cancelled = job.request_cancel()
                self._send_json(
                    HTTPStatus.OK,
                    {"job_id": job.job_id, "cancel_requested": cancelled, "status": job.status},
                )
                return

            self._send_json(HTTPStatus.NOT_FOUND, {"error": "Not found."})

        def _read_json_body(self) -> tuple[dict[str, Any] | None, int, str]:
            raw_len = self.headers.get("Content-Length")
            if raw_len is None:
                return None, HTTPStatus.LENGTH_REQUIRED, "Content-Length header is required."
            try:
                length = int(raw_len)
            except ValueError:
                return None, HTTPStatus.BAD_REQUEST, "Invalid Content-Length header."
            if length < 0:
                return None, HTTPStatus.BAD_REQUEST, "Invalid Content-Length header."
            if length > MAX_BODY_BYTES:
                return None, HTTPStatus.REQUEST_ENTITY_TOO_LARGE, f"Payload exceeds {MAX_BODY_BYTES} bytes."
            raw = self.rfile.read(length)
            self._body_consumed = True
            try:
                parsed = json.loads(raw.decode("utf-8"))
            except (UnicodeDecodeError, json.JSONDecodeError):
                return None, HTTPStatus.BAD_REQUEST, "Body must be valid UTF-8 JSON."
            if not isinstance(parsed, dict):
                return None, HTTPStatus.BAD_REQUEST, "JSON body must be an object."
            return parsed, HTTPStatus.OK, ""

        def _stream_sse(self, job: JobState) -> None:
            try:
                backlog, q = job.subscribe()
            except TooManySubscribersError:
                self._send_json(
                    HTTPStatus.TOO_MANY_REQUESTS,
                    {"error": "Too many concurrent SSE event subscribers for this job."},
                )
                return
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "text/event-stream; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "close")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            self.close_connection = True

            def write_event(event_name: str, data_obj: dict[str, Any]) -> bool:
                chunk = f"event: {event_name}\ndata: {json.dumps(data_obj, separators=(',', ':'))}\n\n"
                try:
                    self.wfile.write(chunk.encode("utf-8"))
                    self.wfile.flush()
                    return True
                except OSError:
                    return False

            try:
                for ev_name, data_obj in backlog:
                    if not write_event(ev_name, data_obj):
                        return
                if q is None:
                    return
                while True:
                    try:
                        item = q.get(timeout=15.0)
                    except queue.Empty:
                        try:
                            self.wfile.write(b": keepalive\n\n")
                            self.wfile.flush()
                        except OSError:
                            return
                        continue
                    if item is None:
                        return
                    ev_name, data_obj = item
                    if not write_event(ev_name, data_obj):
                        return
            finally:
                if q is not None:
                    job.unsubscribe(q)

    return BridgeHandler


def create_server(
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_PORT,
    runtime: BridgeRuntime | None = None,
) -> tuple[ThreadingHTTPServer, BridgeRuntime]:
    rt = runtime or BridgeRuntime(lan_enabled=(host != "127.0.0.1"))
    server = ThreadingHTTPServer((host, port), make_handler_class(rt))
    server.daemon_threads = True
    return server, rt


def detect_lan_ip() -> str:
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("192.0.2.1", 80))
            return str(s.getsockname()[0])
    except OSError:
        return "127.0.0.1"


def main(argv: Sequence[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Sony a7C II Local Wi-Fi USB Bridge for iOS/iPadOS Companion")
    ap.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"TCP listen port (default: {DEFAULT_PORT})")
    ap.add_argument(
        "--lan",
        action="store_true",
        help="Bind 0.0.0.0 instead of 127.0.0.1 so an iPhone/iPad on your local hotspot/LAN can connect",
    )
    args = ap.parse_args(argv)

    bind_host = "0.0.0.0" if args.lan else DEFAULT_HOST
    server, runtime = create_server(host=bind_host, port=args.port)
    actual_port = server.server_address[1]
    display_host = detect_lan_ip() if args.lan else "127.0.0.1"
    pairing_uri = f"a7cii-bridge://{display_host}:{actual_port}?token={runtime.token}"

    print("=" * 72)
    print(f"Sony a7C II USB Bridge v{BRIDGE_VERSION}")
    print(f"Listening on : http://{bind_host}:{actual_port}")
    if args.lan:
        print("Network mode : LAN / Hotspot (--lan). Use ONLY on a private hotspot or trusted Wi-Fi!")
    else:
        print("Network mode : Localhost only (127.0.0.1). Pass --lan for iPhone/iPad hotspot pairing.")
    print(f"Bearer Token : {runtime.token}")
    print(f"Pairing URI  : {pairing_uri}")
    print("=" * 72)
    print("Press Ctrl+C to stop.")

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down bridge...")
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
