"""Sony a7C II (ILCE-7CM2, Ver. 2.01) — Cross-Platform Desktop Cinema Suite Loader.

Runs natively on Windows and macOS using Python's built-in tkinter/ttk (zero extra
UI pip dependencies). Wraps tools/apply_a7cii_suite.py using strict validated flags
from loader_model.py, with live non-blocking USB detection, progress tracking, and
streaming console output.

Usage:
    python -B apps/desktop/a7cii_loader_gui.py
"""
from __future__ import annotations

import os
from pathlib import Path
import queue
import subprocess
import sys
import threading
from typing import Any

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import loader_model as M  # noqa: E402

# Cinema-grade dark palette (high WCAG AA contrast)
PALETTE = {
    "bg": "#0E1116",
    "surface": "#161B22",
    "surface_alt": "#1D2430",
    "border": "#2B3442",
    "text": "#E6EDF3",
    "muted": "#9AA4B2",
    "accent": "#F59E0B",
    "accent_dark": "#B45309",
    "green": "#22C55E",
    "sky": "#38BDF8",
    "red": "#EF4444",
    "console_bg": "#090C10",
}


class A7CIILoaderApp:
    """Dark-themed cross-platform tkinter GUI for the a7C II RAM-only suite."""

    def __init__(self, root: Any, suite_script: Path | None = None) -> None:
        import tkinter as tk
        from tkinter import messagebox, ttk

        self.tk = tk
        self.ttk = ttk
        self.messagebox = messagebox
        self.root = root
        self.suite_script = suite_script or M.resolve_suite_script(HERE)

        self.root.title(f"Sony a7C II (Ver. 2.01) — Open Gate & Cinema Suite Loader v{M.APP_VERSION}")
        self.root.geometry("1160x820")
        self.root.minsize(1000, 700)
        self.root.configure(bg=PALETTE["bg"])

        self._event_queue: queue.Queue[tuple[str, Any]] = queue.Queue()
        self._proc_lock = threading.Lock()
        self._proc: subprocess.Popen[str] | None = None
        self._worker: threading.Thread | None = None
        self._usb_polling = False
        self._running = False
        self._active_action: str | None = None
        self._cancelled = False
        self._recovery_nonce: str | None = None
        self._putback_tracker: M.PutbackProofTracker | None = None
        self._saw_selftest_pass = False
        self._saw_applied_pass = False
        self._last_applied_suite_path: Path | None = None
        self._last_run_outcome: M.RunOutcome | None = None
        self._subprocess_timeout_sec: float = 600.0

        # Reactive UI variables
        self.mode_var = tk.StringVar(value="multi")
        self.family_var = tk.StringVar(value="NTSC")
        self.wake_heal_var = tk.BooleanVar(value=True)
        self.lab_ff60p_2f_var = tk.BooleanVar(value=True)
        self.imola_master_var = tk.BooleanVar(value=False)
        self.tune_grain_var = tk.BooleanVar(value=False)
        self.bt_mic_var = tk.BooleanVar(value=False)
        self.bt_a2dp_var = tk.BooleanVar(value=False)
        self.bt_earbud_mic_var = tk.BooleanVar(value=False)
        self.field_triggers_var = tk.BooleanVar(value=False)
        self.vintage_lens_var = tk.BooleanVar(value=False)
        self.wifi_gallery_var = tk.BooleanVar(value=False)
        self.apple_live_photo_var = tk.BooleanVar(value=False)
        self.face_af_burst_var = tk.BooleanVar(value=False)
        self.melanin_lab_var = tk.BooleanVar(value=False)
        self.af_pro_var = tk.BooleanVar(value=False)
        self.usb_mic_var = tk.BooleanVar(value=False)
        self.qr_labs_var = tk.BooleanVar(value=False)
        self.srt_monitor_var = tk.BooleanVar(value=False)
        self.anamorphic_ibis_var = tk.BooleanVar(value=False)
        self.tc_jamsync_var = tk.BooleanVar(value=False)
        self.freed_vp_var = tk.BooleanVar(value=False)
        self.midi_fiz_var = tk.BooleanVar(value=False)
        self.instax_print_var = tk.BooleanVar(value=False)
        self.af_spot_var = tk.BooleanVar(value=False)
        self.lab_allfps_var = tk.BooleanVar(value=False)
        self.lab_og30p_4k_var = tk.BooleanVar(value=False)
        self.lab_scope30p_12b_var = tk.BooleanVar(value=False)
        self.lab_6k30p_scope_var = tk.BooleanVar(value=False)
        self.lab_sq240p_var = tk.BooleanVar(value=False)
        self.lab_58k_50p_var = tk.BooleanVar(value=False)
        self.unlock_lang_var = tk.BooleanVar(value=False)
        self.force_english_var = tk.BooleanVar(value=False)
        self.unfilter_lens_var = tk.BooleanVar(value=False)
        self.arcade_var = tk.BooleanVar(value=False)
        self.lab_og1080_hfr_var = tk.BooleanVar(value=False)
        self.lab_og1080_120p_var = tk.BooleanVar(value=False)
        self.lab_gate3_pal50_var = tk.BooleanVar(value=False)
        self.lab_scope120p_var = tk.BooleanVar(value=False)
        self.hevc25_var = tk.BooleanVar(value=False)
        self.hevc30_var = tk.BooleanVar(value=False)
        self.pro_bitrate_var = tk.BooleanVar(value=False)
        self.si_var = tk.BooleanVar(value=False)
        self.si_hevc_var = tk.BooleanVar(value=False)
        self.legacy_4k_var = tk.BooleanVar(value=False)
        self.precap_var = tk.BooleanVar(value=False)
        self.clear_result_var = tk.StringVar(value="")
        self.module_vars: dict[str, Any] = {
            mod.key: tk.BooleanVar(value=True) for mod in M.MODULE_TOGGLES
        }

        self.usb_status_var = tk.StringVar(value="Scanning USB bus...")
        self.usb_detail_var = tk.StringVar(
            value="Cold boot camera -> Mode dial on STILLS -> Setup > USB > Mass Storage"
        )
        self.mode_desc_var = tk.StringVar(value="")
        self.cmd_preview_var = tk.StringVar(value="")
        self.progress_label_var = tk.StringVar(value="Idle — ready for offline selftest or live USB apply.")
        self.progress_value_var = tk.DoubleVar(value=0.0)

        self._configure_styles()
        self._build_layout()
        self._refresh_plan_preview()
        self._schedule_queue_drain()
        self._trigger_usb_scan()

    def _configure_styles(self) -> None:
        style = self.ttk.Style(self.root)
        for theme in ("clam", "alt", "default"):
            if theme in style.theme_names():
                style.theme_use(theme)
                break

        style.configure("TFrame", background=PALETTE["bg"])
        style.configure("Card.TFrame", background=PALETTE["surface"], relief="flat")
        style.configure(
            "TLabel",
            background=PALETTE["bg"],
            foreground=PALETTE["text"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 10),
        )
        style.configure(
            "Card.TLabel",
            background=PALETTE["surface"],
            foreground=PALETTE["text"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 10),
        )
        style.configure(
            "Muted.TLabel",
            background=PALETTE["surface"],
            foreground=PALETTE["muted"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        )
        style.configure(
            "Heading.TLabel",
            background=PALETTE["surface"],
            foreground=PALETTE["accent"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 10, "bold"),
        )
        style.configure(
            "Card.TRadiobutton",
            background=PALETTE["surface"],
            foreground=PALETTE["text"],
            indicatorcolor=PALETTE["surface_alt"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        )
        style.map(
            "Card.TRadiobutton",
            background=[("active", PALETTE["surface_alt"])],
            indicatorcolor=[("selected", PALETTE["accent"])],
        )
        style.configure(
            "Card.TCheckbutton",
            background=PALETTE["surface"],
            foreground=PALETTE["text"],
            indicatorcolor=PALETTE["surface_alt"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        )
        style.map(
            "Card.TCheckbutton",
            background=[("active", PALETTE["surface_alt"])],
            indicatorcolor=[("selected", PALETTE["accent"])],
        )
        style.configure(
            "Accent.TButton",
            background=PALETTE["accent"],
            foreground="#0B0F14",
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 10, "bold"),
            padding=(14, 8),
            borderwidth=0,
        )
        style.map(
            "Accent.TButton",
            background=[("active", "#FBBF24"), ("disabled", PALETTE["border"])],
            foreground=[("disabled", PALETTE["muted"])],
        )
        style.configure(
            "Secondary.TButton",
            background=PALETTE["surface_alt"],
            foreground=PALETTE["text"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 10),
            padding=(12, 8),
            borderwidth=1,
        )
        style.map("Secondary.TButton", background=[("active", PALETTE["border"])])
        style.configure(
            "Danger.TButton",
            background=PALETTE["red"],
            foreground="#FFFFFF",
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 10, "bold"),
            padding=(12, 8),
            borderwidth=0,
        )
        style.configure(
            "Cinema.Horizontal.TProgressbar",
            troughcolor=PALETTE["surface_alt"],
            background=PALETTE["accent"],
            bordercolor=PALETTE["border"],
            lightcolor=PALETTE["accent"],
            darkcolor=PALETTE["accent_dark"],
            thickness=12,
        )

    def _make_card(self, parent: Any, title: str) -> Any:
        tk = self.tk
        ttk = self.ttk
        outer = tk.Frame(
            parent,
            bg=PALETTE["surface"],
            highlightbackground=PALETTE["border"],
            highlightthickness=1,
            padx=12,
            pady=10,
        )
        ttk.Label(outer, text=title, style="Heading.TLabel").pack(anchor="w", pady=(0, 6))
        return outer

    def _build_layout(self) -> None:
        tk = self.tk
        ttk = self.ttk

        # Top Header Bar
        header = tk.Frame(
            self.root,
            bg=PALETTE["surface"],
            highlightbackground=PALETTE["border"],
            highlightthickness=1,
            padx=16,
            pady=12,
        )
        header.pack(fill="x", padx=12, pady=(12, 8))

        title_col = tk.Frame(header, bg=PALETTE["surface"])
        title_col.pack(side="left", fill="x", expand=True)
        tk.Label(
            title_col,
            text=f"SONY a7C II (ILCE-7CM2 · Ver. 2.01) — RAM-ONLY SUITE LOADER v{M.APP_VERSION}",
            bg=PALETTE["surface"],
            fg=PALETTE["text"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 13, "bold"),
        ).pack(anchor="w")
        tk.Label(
            title_col,
            textvariable=self.usb_detail_var,
            bg=PALETTE["surface"],
            fg=PALETTE["muted"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        ).pack(anchor="w", pady=(2, 0))

        usb_col = tk.Frame(header, bg=PALETTE["surface"])
        usb_col.pack(side="right")
        self.usb_badge = tk.Label(
            usb_col,
            textvariable=self.usb_status_var,
            bg=PALETTE["surface_alt"],
            fg=PALETTE["muted"],
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9, "bold"),
            padx=10,
            pady=5,
        )
        self.usb_badge.pack(side="left", padx=(0, 8))
        ttk.Button(
            usb_col,
            text="Refresh USB",
            style="Secondary.TButton",
            command=self._trigger_usb_scan,
        ).pack(side="left")

        # Main 2-column split
        body = tk.Frame(self.root, bg=PALETTE["bg"])
        body.pack(fill="both", expand=True, padx=12, pady=(0, 12))
        body.columnconfigure(0, weight=5)
        body.columnconfigure(1, weight=6)
        body.rowconfigure(0, weight=1)

        left = tk.Frame(body, bg=PALETTE["bg"])
        left.grid(row=0, column=0, sticky="nsew", padx=(0, 8))
        right = tk.Frame(body, bg=PALETTE["bg"])
        right.grid(row=0, column=1, sticky="nsew", padx=(4, 0))

        # --- LEFT COLUMN: Mode, TV Standard / Codecs, Feature Modules ---
        mode_card = self._make_card(left, "1. CAPTURE MODE")
        mode_card.pack(fill="x", pady=(0, 8))
        for spec in M.MODES:
            label = f"{spec.title}  [{spec.raster}]"
            rb = ttk.Radiobutton(
                mode_card,
                text=label,
                value=spec.id,
                variable=self.mode_var,
                style="Card.TRadiobutton",
                command=self._on_mode_change,
            )
            rb.pack(anchor="w", pady=1)

        tk.Label(
            mode_card,
            textvariable=self.mode_desc_var,
            bg=PALETTE["surface"],
            fg=PALETTE["muted"],
            wraplength=440,
            justify="left",
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        ).pack(anchor="w", pady=(6, 0))

        # TV Standard, Wake-Heal & Lab/Codec options
        tv_card = self._make_card(left, "2. TV STANDARD, WAKE-HEAL & LAB/CODEC OPTIONS")
        tv_card.pack(fill="x", pady=(0, 8))

        tv_row = tk.Frame(tv_card, bg=PALETTE["surface"])
        tv_row.pack(fill="x", pady=(0, 6))
        self.ntsc_rb = ttk.Radiobutton(
            tv_row,
            text="NTSC (24p/60p)",
            value="NTSC",
            variable=self.family_var,
            style="Card.TRadiobutton",
            command=self._on_family_change,
        )
        self.ntsc_rb.pack(side="left", padx=(0, 14))
        self.pal_rb = ttk.Radiobutton(
            tv_row,
            text="PAL (25p/50p)",
            value="PAL",
            variable=self.family_var,
            style="Card.TRadiobutton",
            command=self._on_family_change,
        )
        self.pal_rb.pack(side="left")

        self.wake_heal_cb = ttk.Checkbutton(
            tv_card,
            text="RAM-only CP Wake-Heal (Proven 911 ms; uncheck for --no-wake-heal)",
            variable=self.wake_heal_var,
            style="Card.TCheckbutton",
            command=self._on_wake_heal_toggle,
        )
        self.wake_heal_cb.pack(anchor="w", pady=1)

        self.lab_ff60p_2f_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-ff60p-2f  (Gate 2G v2 100% FF 4K 50p/60p, multi/menus-only)",
            variable=self.lab_ff60p_2f_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_ff60p_2f"),
        )
        self.lab_ff60p_2f_cb.pack(anchor="w", pady=1)

        self.imola_master_cb = ttk.Checkbutton(
            tv_card,
            text="--imola-master  (Imola2 Cinema Master: flat 16x16 SM_NONE + SAO=0 + DBF=-6; Wake-Heal safe)",
            variable=self.imola_master_var,
            style="Card.TCheckbutton",
            command=self._on_imola_master_toggle,
        )
        self.imola_master_cb.pack(anchor="w", pady=1)

        self.tune_grain_cb = ttk.Checkbutton(
            tv_card,
            text="--tune-grain  (Legacy Wave 25 SAO=0/DBF=-6; prefer --imola-master)",
            variable=self.tune_grain_var,
            style="Card.TCheckbutton",
            command=self._on_tune_grain_toggle,
        )
        self.tune_grain_cb.pack(anchor="w", pady=1)

        self.bt_mic_cb = ttk.Checkbutton(
            tv_card,
            text="--bt-mic  (Camera-Side BT Wireless Mic: BSA SPP + LPCM Bridge, Slot #24; Wake-Heal safe)",
            variable=self.bt_mic_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.bt_mic_cb.pack(anchor="w", pady=1)

        self.bt_a2dp_cb = ttk.Checkbutton(
            tv_card,
            text="--bt-a2dp  (Wireless Bluetooth A2DP Headphone Monitor: 48 kHz stereo SBC + BTAB; Wake-Heal safe)",
            variable=self.bt_a2dp_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.bt_a2dp_cb.pack(anchor="w", pady=1)

        self.bt_earbud_mic_cb = ttk.Checkbutton(
            tv_card,
            text="--bt-earbud-mic  (Direct BT Earbuds Mic: HFP/mSBC 16->48 kHz + BTAB; Wake-Heal safe)",
            variable=self.bt_earbud_mic_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.bt_earbud_mic_cb.pack(anchor="w", pady=1)

        self.field_triggers_cb = ttk.Checkbutton(
            tv_card,
            text="--field-triggers  (Optical Motion & Acoustic Clap/Snap Field Triggers; Wake-Heal safe)",
            variable=self.field_triggers_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.field_triggers_cb.pack(anchor="w", pady=1)

        self.vintage_lens_cb = ttk.Checkbutton(
            tv_card,
            text="--vintage-lens  (Vintage Manual Lens Profiles: SD LENSES.CFG + IBIS + Focus Assist)",
            variable=self.vintage_lens_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.vintage_lens_cb.pack(anchor="w", pady=1)

        self.wifi_gallery_cb = ttk.Checkbutton(
            tv_card,
            text="--wifi-gallery  (In-Camera Wi-Fi Instant Photo Gallery & Web Server; Read-Only SD)",
            variable=self.wifi_gallery_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.wifi_gallery_cb.pack(anchor="w", pady=1)

        self.apple_live_photo_cb = ttk.Checkbutton(
            tv_card,
            text="--apple-live-photo  (Native Apple Live Photos: 3 s MJPEG .MOV + Paired UUID JPEG)",
            variable=self.apple_live_photo_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.apple_live_photo_cb.pack(anchor="w", pady=1)

        self.face_af_burst_cb = ttk.Checkbutton(
            tv_card,
            text="--face-af-burst  (Face-Only Video AF Hold + Smart Burst Buffer Throttle & Gauge)",
            variable=self.face_af_burst_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.face_af_burst_cb.pack(anchor="w", pady=1)

        self.melanin_lab_cb = ttk.Checkbutton(
            tv_card,
            text="--melanin-lab  (Real-Tone Melanin Cinema Lab: MST 1-10 False Color + 4 Spectral MLUTs)",
            variable=self.melanin_lab_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.melanin_lab_cb.pack(anchor="w", pady=1)

        self.af_pro_cb = ttk.Checkbutton(
            tv_card,
            text="--af-pro  (AF Pro & Melanin-Safe Face AE Tuning + Dual-Read Lock Telemetry)",
            variable=self.af_pro_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.af_pro_cb.pack(anchor="w", pady=1)

        self.usb_mic_cb = ttk.Checkbutton(
            tv_card,
            text="--usb-mic  (Direct USB-C UAC2 Microphone Input -> 48 kHz BTAB + Dual-Mono Safety)",
            variable=self.usb_mic_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.usb_mic_cb.pack(anchor="w", pady=1)

        self.qr_labs_cb = ttk.Checkbutton(
            tv_card,
            text="--qr-labs  (Optical QR Labs Config, Sub-Frame Timecode Sync & On-Screen Crew QR)",
            variable=self.qr_labs_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.qr_labs_cb.pack(anchor="w", pady=1)

        self.srt_monitor_cb = ttk.Checkbutton(
            tv_card,
            text="--srt-monitor  (Wi-Fi Director Monitor: AES-128 SRT :9000 + PIN HTTP MJPEG :8089)",
            variable=self.srt_monitor_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.srt_monitor_cb.pack(anchor="w", pady=1)

        self.anamorphic_ibis_cb = ttk.Checkbutton(
            tv_card,
            text="--anamorphic-ibis  (True Anamorphic IBIS Axis Scaling 1.33x-2.0x + 90-deg Vertiscope)",
            variable=self.anamorphic_ibis_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.anamorphic_ibis_cb.pack(anchor="w", pady=1)

        self.tc_jamsync_cb = ttk.Checkbutton(
            tv_card,
            text="--tc-jamsync  (Dual-Mode Studio Timecode Jam-Sync: 3.5 mm SMPTE LTC + LAN UDP :9042 + TOD RTC)",
            variable=self.tc_jamsync_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.tc_jamsync_cb.pack(anchor="w", pady=1)

        self.freed_vp_cb = ttk.Checkbutton(
            tv_card,
            text="--freed-vp  (Native FreeD D1 60 Hz Virtual Production UDP + REC-Stop SMPTE RIS camdkit JSON)",
            variable=self.freed_vp_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.freed_vp_cb.pack(anchor="w", pady=1)

        self.midi_fiz_cb = ttk.Checkbutton(
            tv_card,
            text="--midi-fiz  (Zero-Motor USB-C MIDI / HID Cinema FIZ: E-Mount Focus, Iris, ISO, Shutter, A-B & REC)",
            variable=self.midi_fiz_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.midi_fiz_cb.pack(anchor="w", pady=1)

        self.instax_print_cb = ttk.Checkbutton(
            tv_card,
            text="--instax-print  (Direct Bluetooth Instax Link Printer: Mini / Square / Wide via BLE GATT, 0 NAND)",
            variable=self.instax_print_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.instax_print_cb.pack(anchor="w", pady=1)

        self.af_spot_cb = ttk.Checkbutton(
            tv_card,
            text="--af-spot  (Custom Spot AF XS/XL/Bars; auto-sets --no-wake-heal)",
            variable=self.af_spot_var,
            style="Card.TCheckbutton",
            command=self._on_af_spot_toggle,
        )
        self.af_spot_cb.pack(anchor="w", pady=1)

        self.lab_og30p_4k_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-og30p-4k  (menus-only NTSC: FF 4K 3:2 Open Gate @ 29.97p, +20.96 ms, 0 V-ROI)",
            variable=self.lab_og30p_4k_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_og30p_4k"),
        )
        self.lab_og30p_4k_cb.pack(anchor="w", pady=1)

        self.lab_scope30p_12b_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-scope30p-12b  (menus-only NTSC: 12-bit 4K 2.40:1 Scope @ 29.97p, +12.23 ms)",
            variable=self.lab_scope30p_12b_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_scope30p_12b"),
        )
        self.lab_scope30p_12b_cb.pack(anchor="w", pady=1)

        self.lab_og1080_hfr_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-og1080-hfr  (menus-only: 1080p 3:2 OG 50/60/100p; Proxy=Off)",
            variable=self.lab_og1080_hfr_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_og1080_hfr"),
        )
        self.lab_og1080_hfr_cb.pack(anchor="w", pady=1)

        self.lab_allfps_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-allfps  (menus-only: Unified All-FPS 3:2 OG 24/30/60/120p + Lab Wake-Heal; Proxy=Off)",
            variable=self.lab_allfps_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_allfps"),
        )
        self.lab_allfps_cb.pack(anchor="w", pady=1)

        self.lab_6k30p_scope_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-6k30p-scope  (menus-only NTSC: 12-bit 6K 5760x2400 2.40:1 @ 29.97p + Lab WH; Proxy=Off)",
            variable=self.lab_6k30p_scope_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_6k30p_scope"),
        )
        self.lab_6k30p_scope_cb.pack(anchor="w", pady=1)

        self.lab_sq240p_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-sq240p  (menus-only: 239.76p 10x / 200p 8x V-ROI S&Q 10-bit 4:2:2 + Lab WH; Proxy=Off)",
            variable=self.lab_sq240p_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_sq240p"),
        )
        self.lab_sq240p_cb.pack(anchor="w", pady=1)

        self.lab_58k_50p_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-58k-50p  (menus-only: 5760x2400 12-bit PAL 50p + FF 3.5K 1080p 50/59.94p + Lab WH)",
            variable=self.lab_58k_50p_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_58k_50p"),
        )
        self.lab_58k_50p_cb.pack(anchor="w", pady=1)

        self.force_english_cb = ttk.Checkbutton(
            tv_card,
            text="--force-english  (JP/KR/CN -> English + All-34 Language Unlock in RAM; 0 NVRAM)",
            variable=self.force_english_var,
            style="Card.TCheckbutton",
            command=self._on_force_english_toggle,
        )
        self.force_english_cb.pack(anchor="w", pady=1)

        self.unlock_lang_cb = ttk.Checkbutton(
            tv_card,
            text="--unlock-lang  (All-34 Language Menu Unlock for JP/KR/CN bodies in RAM; 0 NVRAM)",
            variable=self.unlock_lang_var,
            style="Card.TCheckbutton",
            command=self._on_unlock_lang_toggle,
        )
        self.unlock_lang_cb.pack(anchor="w", pady=1)

        self.unfilter_lens_cb = ttk.Checkbutton(
            tv_card,
            text="--unfilter-lens  (Opt-In: 3rd-Party Lens Unfilter & 12-Bit E-Shutter Burst Lab; G03 #7)",
            variable=self.unfilter_lens_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.unfilter_lens_cb.pack(anchor="w", pady=1)

        self.arcade_cb = ttk.Checkbutton(
            tv_card,
            text="--arcade  (Opt-In: Camera Arcade Suite, 0 extra mmap when Off; G03 #8)",
            variable=self.arcade_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.arcade_cb.pack(anchor="w", pady=1)

        self.lab_og1080_120p_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-og1080-120p  (menus-only: Winner A4 91.4%-FF 1080p 3:2 @ 119.88p/100p; Proxy=Off)",
            variable=self.lab_og1080_120p_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_og1080_120p"),
        )
        self.lab_og1080_120p_cb.pack(anchor="w", pady=1)

        self.lab_gate3_pal50_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-gate3-pal50  (menus-only PAL: 12-bit 50p 2.40:1; Proxy=Off)",
            variable=self.lab_gate3_pal50_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_gate3_pal50"),
        )
        self.lab_gate3_pal50_cb.pack(anchor="w", pady=1)

        self.lab_scope120p_cb = ttk.Checkbutton(
            tv_card,
            text="--lab-scope120p  (menus-only: FF 2.40:1 @ 120p/100p; Proxy=Off)",
            variable=self.lab_scope120p_var,
            style="Card.TCheckbutton",
            command=lambda: self._on_lab_flag_toggle("lab_scope120p"),
        )
        self.lab_scope120p_cb.pack(anchor="w", pady=1)

        self.hevc25_cb = ttk.Checkbutton(
            tv_card,
            text="--hevc25  (PAL 25p: record XAVC S 4K 140M as 10-bit 4:2:2 HEVC)",
            variable=self.hevc25_var,
            style="Card.TCheckbutton",
            command=self._on_hevc25_toggle,
        )
        self.hevc25_cb.pack(anchor="w", pady=1)

        self.hevc30_cb = ttk.Checkbutton(
            tv_card,
            text="--hevc30  (NTSC 30p/29.97p: record XAVC S 4K 140M/200M as 10-bit 4:2:2 HEVC)",
            variable=self.hevc30_var,
            style="Card.TCheckbutton",
            command=self._on_hevc30_toggle,
        )
        self.hevc30_cb.pack(anchor="w", pady=1)

        self.pro_bitrate_cb = ttk.Checkbutton(
            tv_card,
            text="--pro-bitrate  (4K & menus-only ONLY: 200M/280M 4K; multi includes 4K Pro Bitrate natively)",
            variable=self.pro_bitrate_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.pro_bitrate_cb.pack(anchor="w", pady=1)

        self.si_hevc_cb = ttk.Checkbutton(
            tv_card,
            text="--si-hevc  (5.7K: All-Intra HEVC 10-bit 4:2:2 @ 300 Mbps)",
            variable=self.si_hevc_var,
            style="Card.TCheckbutton",
            command=self._on_si_hevc_toggle,
        )
        self.si_hevc_cb.pack(anchor="w", pady=1)

        self.legacy_4k_cb = ttk.Checkbutton(
            tv_card,
            text="--legacy-4k  (Unconditional 4K tables instead of Auto-Safe v3)",
            variable=self.legacy_4k_var,
            style="Card.TCheckbutton",
            command=self._refresh_plan_preview,
        )
        self.legacy_4k_cb.pack(anchor="w", pady=1)

        self.precap_cb = ttk.Checkbutton(
            tv_card,
            text="--precap  (Experimental Pre-Capture R&D; auto-sets --no-sleepers)",
            variable=self.precap_var,
            style="Card.TCheckbutton",
            command=self._on_precap_toggle,
        )
        self.precap_cb.pack(anchor="w", pady=1)

        clear_row = tk.Frame(tv_card, bg=PALETTE["surface"])
        clear_row.pack(fill="x", pady=(6, 0))
        ttk.Label(clear_row, text="Clear stale result SHA-256 (optional):", style="Muted.TLabel").pack(
            anchor="w"
        )
        self.clear_entry = tk.Entry(
            clear_row,
            textvariable=self.clear_result_var,
            bg=PALETTE["console_bg"],
            fg=PALETTE["text"],
            insertbackground=PALETTE["accent"],
            relief="flat",
            highlightbackground=PALETTE["border"],
            highlightthickness=1,
            font=("Consolas" if sys.platform == "win32" else "Menlo", 9),
        )
        self.clear_entry.pack(fill="x", pady=(2, 0))
        self.clear_result_var.trace_add("write", lambda *_: self._refresh_plan_preview())

        # Feature Modules (scrollable 2-column grid for all 53 v45.2 toggles)
        mod_card = self._make_card(left, f"3. CINEMA & UTILITY MODULES ({len(M.MODULE_TOGGLES)})")
        mod_card.pack(fill="both", expand=True)
        mod_canvas = tk.Canvas(mod_card, bg=PALETTE["surface"], highlightthickness=0, height=200)
        mod_scroll = ttk.Scrollbar(mod_card, orient="vertical", command=mod_canvas.yview)
        mod_grid = tk.Frame(mod_canvas, bg=PALETTE["surface"])
        mod_grid.columnconfigure(0, weight=1)
        mod_grid.columnconfigure(1, weight=1)
        mod_grid.bind(
            "<Configure>",
            lambda _e: mod_canvas.configure(scrollregion=mod_canvas.bbox("all")),
        )
        mod_canvas.create_window((0, 0), window=mod_grid, anchor="nw")
        mod_canvas.configure(yscrollcommand=mod_scroll.set)
        mod_scroll.pack(side="right", fill="y")
        mod_canvas.pack(side="left", fill="both", expand=True)
        self.module_checks: dict[str, Any] = {}
        for idx, mod in enumerate(M.MODULE_TOGGLES):
            cb = ttk.Checkbutton(
                mod_grid,
                text=mod.label,
                variable=self.module_vars[mod.key],
                style="Card.TCheckbutton",
                command=lambda k=mod.key: self._on_module_toggle(k),
            )
            cb.grid(row=idx // 2, column=idx % 2, sticky="w", padx=(0, 8), pady=2)
            self.module_checks[mod.key] = cb

        # --- RIGHT COLUMN: Platform Notice, Safety Card, Actions, Progress & Log ---
        plat_title, plat_body = M.platform_driver_notice()
        plat_card = self._make_card(right, f"PLATFORM USB SETUP — {plat_title.upper()}")
        plat_card.pack(fill="x", pady=(0, 8))
        tk.Label(
            plat_card,
            text=plat_body,
            bg=PALETTE["surface"],
            fg=PALETTE["muted"],
            justify="left",
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        ).pack(anchor="w")

        safety_card = self._make_card(right, "VOLATILE RAM SAFETY & RECOVERY")
        safety_card.pack(fill="x", pady=(0, 8))
        tk.Label(
            safety_card,
            text=(
                "• 100% volatile RAM-only — zero NAND flash writes, zero brick risk.\n"
                "• Battery-Pull Reset: Power OFF -> unplug USB -> remove NP-FZ100 battery for\n"
                "  10–15 seconds to return executable camera memory to 100% stock.\n"
                "• Cine EI Warning: Log Shooting persists in NVRAM; reload RAM suite or set\n"
                "  Log Shooting = Off/Flexible ISO before shooting on stock firmware."
            ),
            bg=PALETTE["surface"],
            fg=PALETTE["text"],
            justify="left",
            font=("Segoe UI" if sys.platform == "win32" else "SF Pro Text", 9),
        ).pack(anchor="w")

        # Action & Preview Card
        action_card = self._make_card(right, "EXECUTION & LIVE PROGRESS")
        action_card.pack(fill="both", expand=True)

        tk.Label(
            action_card,
            textvariable=self.cmd_preview_var,
            bg=PALETTE["console_bg"],
            fg=PALETTE["sky"],
            justify="left",
            wraplength=540,
            padx=8,
            pady=6,
            font=("Consolas" if sys.platform == "win32" else "Menlo", 9),
        ).pack(fill="x", pady=(0, 8))

        btn_row = tk.Frame(action_card, bg=PALETTE["surface"])
        btn_row.pack(fill="x", pady=(0, 8))
        self.selftest_btn = ttk.Button(
            btn_row,
            text="Simulate (Offline Selftest)",
            style="Secondary.TButton",
            command=lambda: self._start_run("selftest"),
        )
        self.selftest_btn.pack(side="left", padx=(0, 8))

        self.apply_btn = ttk.Button(
            btn_row,
            text="Apply to Camera (Live USB)",
            style="Accent.TButton",
            command=lambda: self._start_run("go"),
        )
        self.apply_btn.pack(side="left", padx=(0, 8))

        self.cancel_btn = ttk.Button(
            btn_row,
            text="Stop",
            style="Danger.TButton",
            command=self._cancel_run,
            state="disabled",
        )
        self.cancel_btn.pack(side="right")

        putback_row = tk.Frame(action_card, bg=PALETTE["surface"])
        putback_row.pack(fill="x", pady=(0, 8))
        self.putback_selftest_btn = ttk.Button(
            putback_row,
            text="Verify Put-Back (Offline)",
            style="Secondary.TButton",
            command=lambda: self._start_run("putback-selftest"),
        )
        self.putback_selftest_btn.pack(side="left", padx=(0, 8))

        self.putback_btn = ttk.Button(
            putback_row,
            text="Safe Put-Back (Restore Stock)",
            style="Danger.TButton",
            command=lambda: self._start_run("putback"),
        )
        self.putback_btn.pack(side="left")

        ttk.Label(action_card, textvariable=self.progress_label_var, style="Card.TLabel").pack(
            anchor="w", pady=(0, 4)
        )
        self.progress_bar = ttk.Progressbar(
            action_card,
            variable=self.progress_value_var,
            maximum=100.0,
            style="Cinema.Horizontal.TProgressbar",
        )
        self.progress_bar.pack(fill="x", pady=(0, 8))

        # Console Log
        log_frame = tk.Frame(
            action_card,
            bg=PALETTE["console_bg"],
            highlightbackground=PALETTE["border"],
            highlightthickness=1,
        )
        log_frame.pack(fill="both", expand=True)
        self.console = tk.Text(
            log_frame,
            bg=PALETTE["console_bg"],
            fg=PALETTE["text"],
            insertbackground=PALETTE["accent"],
            relief="flat",
            wrap="word",
            state="disabled",
            font=("Consolas" if sys.platform == "win32" else "Menlo", 9),
            padx=8,
            pady=6,
        )
        scroll = ttk.Scrollbar(log_frame, orient="vertical", command=self.console.yview)
        self.console.configure(yscrollcommand=scroll.set)
        scroll.pack(side="right", fill="y")
        self.console.pack(side="left", fill="both", expand=True)

        self.console.tag_configure("pass", foreground=PALETTE["green"])
        self.console.tag_configure("err", foreground=PALETTE["red"])
        self.console.tag_configure("info", foreground=PALETTE["sky"])
        self.console.tag_configure("step", foreground=PALETTE["accent"])

    def current_plan(self) -> M.SuitePlan:
        disabled = frozenset(
            key for key, var in self.module_vars.items() if not var.get()
        )
        raw_clear = self.clear_result_var.get().strip()
        return M.SuitePlan(
            mode=self.mode_var.get(),
            pal=(self.family_var.get() == "PAL"),
            hevc25=bool(self.hevc25_var.get()),
            hevc30=bool(self.hevc30_var.get()),
            pro_bitrate=bool(self.pro_bitrate_var.get()),
            si=bool(self.si_var.get()),
            si_hevc=bool(self.si_hevc_var.get()),
            legacy_4k=bool(self.legacy_4k_var.get()),
            precap=bool(self.precap_var.get()),
            wake_heal=bool(self.wake_heal_var.get()),
            imola_master=bool(self.imola_master_var.get()),
            tune_grain=bool(self.tune_grain_var.get()),
            bt_mic=bool(self.bt_mic_var.get()),
            bt_a2dp=bool(self.bt_a2dp_var.get()),
            bt_earbud_mic=bool(self.bt_earbud_mic_var.get()),
            field_triggers=bool(self.field_triggers_var.get()),
            vintage_lens=bool(self.vintage_lens_var.get()),
            wifi_gallery=bool(self.wifi_gallery_var.get()),
            apple_live_photo=bool(self.apple_live_photo_var.get()),
            face_af_burst=bool(self.face_af_burst_var.get()),
            melanin_lab=bool(self.melanin_lab_var.get()),
            af_pro=bool(self.af_pro_var.get()),
            usb_mic=bool(self.usb_mic_var.get()),
            qr_labs=bool(self.qr_labs_var.get()),
            srt_monitor=bool(self.srt_monitor_var.get()),
            anamorphic_ibis=bool(self.anamorphic_ibis_var.get()),
            tc_jamsync=bool(self.tc_jamsync_var.get()),
            freed_vp=bool(self.freed_vp_var.get()),
            midi_fiz=bool(self.midi_fiz_var.get()),
            instax_print=bool(self.instax_print_var.get()),
            af_spot=bool(self.af_spot_var.get()),
            lab_ff60p_2f=bool(self.lab_ff60p_2f_var.get()),
            lab_allfps=bool(self.lab_allfps_var.get()),
            lab_og30p_4k=bool(self.lab_og30p_4k_var.get()),
            lab_scope30p_12b=bool(self.lab_scope30p_12b_var.get()),
            lab_6k30p_scope=bool(self.lab_6k30p_scope_var.get()),
            lab_sq240p=bool(self.lab_sq240p_var.get()),
            lab_58k_50p=bool(self.lab_58k_50p_var.get()),
            unlock_lang=bool(self.unlock_lang_var.get()),
            force_english=bool(self.force_english_var.get()),
            unfilter_lens=bool(self.unfilter_lens_var.get()),
            arcade=bool(self.arcade_var.get()),
            lab_og1080_hfr=bool(self.lab_og1080_hfr_var.get()),
            lab_og1080_120p=bool(self.lab_og1080_120p_var.get()),
            lab_gate3_pal50=bool(self.lab_gate3_pal50_var.get()),
            lab_scope120p=bool(self.lab_scope120p_var.get()),
            disabled_modules=disabled,
            clear_result=raw_clear or None,
        )

    def _on_family_change(self) -> None:
        is_pal = self.family_var.get() == "PAL"
        if not is_pal:
            if self.lab_gate3_pal50_var.get():
                self.lab_gate3_pal50_var.set(False)
            if self.lab_58k_50p_var.get():
                self.lab_58k_50p_var.set(False)
        if is_pal:
            if self.lab_og30p_4k_var.get():
                self.lab_og30p_4k_var.set(False)
            if self.lab_scope30p_12b_var.get():
                self.lab_scope30p_12b_var.set(False)
            if self.lab_6k30p_scope_var.get():
                self.lab_6k30p_scope_var.set(False)
            if self.mode_var.get() == "multi" and self.wake_heal_var.get():
                self.lab_ff60p_2f_var.set(False)
        self._refresh_plan_preview()

    def _on_imola_master_toggle(self) -> None:
        if self.imola_master_var.get():
            self.tune_grain_var.set(False)
        self._refresh_plan_preview()

    def _on_tune_grain_toggle(self) -> None:
        if self.tune_grain_var.get():
            self.imola_master_var.set(False)
        self._refresh_plan_preview()

    def _on_wake_heal_toggle(self) -> None:
        if self.wake_heal_var.get() and self.af_spot_var.get():
            self.af_spot_var.set(False)
        self._refresh_plan_preview()

    def _on_af_spot_toggle(self) -> None:
        if self.af_spot_var.get():
            self.wake_heal_var.set(False)
        self._refresh_plan_preview()

    def _on_force_english_toggle(self) -> None:
        if self.force_english_var.get():
            self.unlock_lang_var.set(False)
        self._refresh_plan_preview()

    def _on_unlock_lang_toggle(self) -> None:
        if self.unlock_lang_var.get():
            self.force_english_var.set(False)
        self._refresh_plan_preview()

    def _on_lab_flag_toggle(self, active: str) -> None:
        lab_vars = {
            "lab_ff60p_2f": self.lab_ff60p_2f_var,
            "lab_allfps": self.lab_allfps_var,
            "lab_6k30p_scope": self.lab_6k30p_scope_var,
            "lab_sq240p": self.lab_sq240p_var,
            "lab_58k_50p": self.lab_58k_50p_var,
            "lab_og30p_4k": self.lab_og30p_4k_var,
            "lab_scope30p_12b": self.lab_scope30p_12b_var,
            "lab_og1080_hfr": self.lab_og1080_hfr_var,
            "lab_og1080_120p": self.lab_og1080_120p_var,
            "lab_gate3_pal50": self.lab_gate3_pal50_var,
            "lab_scope120p": self.lab_scope120p_var,
        }
        if lab_vars[active].get():
            for name, var in lab_vars.items():
                if name != active:
                    var.set(False)
            if active in ("lab_allfps", "lab_6k30p_scope", "lab_sq240p", "lab_58k_50p", "lab_og30p_4k", "lab_scope30p_12b", "lab_og1080_hfr", "lab_og1080_120p", "lab_gate3_pal50", "lab_scope120p"):
                self.mode_var.set("menus-only")
                if active in ("lab_gate3_pal50", "lab_58k_50p"):
                    self.family_var.set("PAL")
                elif active in ("lab_og30p_4k", "lab_scope30p_12b", "lab_6k30p_scope"):
                    self.family_var.set("NTSC")
        self._refresh_plan_preview()

    def _on_hevc25_toggle(self) -> None:
        if self.hevc25_var.get():
            self.hevc30_var.set(False)
            self.si_var.set(False)
            self.si_hevc_var.set(False)
        self._refresh_plan_preview()

    def _on_hevc30_toggle(self) -> None:
        if self.hevc30_var.get():
            self.hevc25_var.set(False)
            self.si_var.set(False)
            self.si_hevc_var.set(False)
        self._refresh_plan_preview()

    def _on_si_hevc_toggle(self) -> None:
        if self.si_hevc_var.get():
            self.hevc25_var.set(False)
            self.hevc30_var.set(False)
        self._refresh_plan_preview()

    def _on_precap_toggle(self) -> None:
        if self.precap_var.get():
            self.module_vars["sleepers"].set(False)
        self._refresh_plan_preview()

    def _on_module_toggle(self, key: str) -> None:
        enabled = bool(self.module_vars[key].get())
        if key == "big6" and not enabled:
            self.module_vars["big6_pro"].set(False)
        elif key == "big6_pro" and enabled:
            self.module_vars["big6"].set(True)
        elif key == "fx3" and not enabled:
            self.module_vars["main_ctrl"].set(False)
        elif key == "main_ctrl" and enabled:
            self.module_vars["fx3"].set(True)
        elif key == "sleepers" and enabled:
            self.precap_var.set(False)
        self._refresh_plan_preview()

    def _on_mode_change(self) -> None:
        spec = M.MODES_BY_ID[self.mode_var.get()]
        if spec.pal_only:
            self.family_var.set("PAL")
            self.hevc30_var.set(False)
        if spec.id != "5.7k":
            self.si_var.set(False)
            self.si_hevc_var.set(False)
        if spec.id != "4k":
            self.legacy_4k_var.set(False)
        if spec.id not in M.PRO_BITRATE_MODES:
            self.pro_bitrate_var.set(False)
        if spec.id in ("6.5k", "shutter-only"):
            self.hevc25_var.set(False)
        if spec.id == "shutter-only":
            self.hevc30_var.set(False)
            self.precap_var.set(False)
            self.imola_master_var.set(False)
            self.tune_grain_var.set(False)
            self.bt_mic_var.set(False)
            self.bt_a2dp_var.set(False)
            self.bt_earbud_mic_var.set(False)
            self.field_triggers_var.set(False)
            self.vintage_lens_var.set(False)
            self.wifi_gallery_var.set(False)
            self.apple_live_photo_var.set(False)
            self.face_af_burst_var.set(False)
            self.melanin_lab_var.set(False)
            self.af_pro_var.set(False)
            self.usb_mic_var.set(False)
            self.qr_labs_var.set(False)
            self.srt_monitor_var.set(False)
            self.anamorphic_ibis_var.set(False)
            self.tc_jamsync_var.set(False)
            self.freed_vp_var.set(False)
            self.midi_fiz_var.set(False)
            self.instax_print_var.set(False)
            self.af_spot_var.set(False)
            self.unlock_lang_var.set(False)
            self.force_english_var.set(False)
            self.unfilter_lens_var.set(False)
            self.arcade_var.set(False)
        if spec.id not in ("multi", "menus-only"):
            self.lab_ff60p_2f_var.set(False)
        if spec.id != "menus-only":
            self.lab_allfps_var.set(False)
            self.lab_6k30p_scope_var.set(False)
            self.lab_sq240p_var.set(False)
            self.lab_58k_50p_var.set(False)
            self.lab_og30p_4k_var.set(False)
            self.lab_scope30p_12b_var.set(False)
            self.lab_og1080_hfr_var.set(False)
            self.lab_og1080_120p_var.set(False)
            self.lab_gate3_pal50_var.set(False)
            self.lab_scope120p_var.set(False)
        self._refresh_plan_preview()

    def _refresh_plan_preview(self) -> None:
        spec = M.MODES_BY_ID[self.mode_var.get()]
        self.mode_desc_var.set(f"{spec.summary}\nPlayback: {spec.playback_note}")

        self.ntsc_rb.configure(state="disabled" if spec.pal_only else "normal")
        self.si_hevc_cb.configure(state="normal" if spec.id == "5.7k" else "disabled")
        self.legacy_4k_cb.configure(state="normal" if spec.id == "4k" else "disabled")
        pro_allowed = spec.id in M.PRO_BITRATE_MODES
        self.pro_bitrate_cb.configure(state="normal" if pro_allowed else "disabled")
        if not pro_allowed and self.pro_bitrate_var.get():
            self.pro_bitrate_var.set(False)

        is_pal = self.family_var.get() == "PAL" or spec.pal_only
        self.wake_heal_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.imola_master_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.tune_grain_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.bt_mic_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.bt_a2dp_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.bt_earbud_mic_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.field_triggers_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.vintage_lens_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.wifi_gallery_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.apple_live_photo_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.face_af_burst_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.melanin_lab_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.af_pro_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.usb_mic_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.qr_labs_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.srt_monitor_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.anamorphic_ibis_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.tc_jamsync_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.freed_vp_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.midi_fiz_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.instax_print_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.af_spot_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.lab_ff60p_2f_cb.configure(state="normal" if spec.id in ("multi", "menus-only") else "disabled")
        self.lab_allfps_cb.configure(state="normal" if spec.id == "menus-only" else "disabled")
        self.lab_6k30p_scope_cb.configure(state="normal" if (spec.id == "menus-only" and not is_pal) else "disabled")
        self.lab_sq240p_cb.configure(state="normal" if spec.id == "menus-only" else "disabled")
        self.lab_58k_50p_cb.configure(state="normal" if (spec.id == "menus-only" and is_pal) else "disabled")
        self.force_english_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.unlock_lang_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.unfilter_lens_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.arcade_cb.configure(state="disabled" if spec.id == "shutter-only" else "normal")
        self.lab_og30p_4k_cb.configure(state="normal" if (spec.id == "menus-only" and not is_pal) else "disabled")
        self.lab_scope30p_12b_cb.configure(state="normal" if (spec.id == "menus-only" and not is_pal) else "disabled")
        self.lab_og1080_hfr_cb.configure(state="normal" if spec.id == "menus-only" else "disabled")
        self.lab_og1080_120p_cb.configure(state="normal" if spec.id == "menus-only" else "disabled")
        self.lab_gate3_pal50_cb.configure(state="normal" if (spec.id == "menus-only" and is_pal) else "disabled")
        self.lab_scope120p_cb.configure(state="normal" if spec.id == "menus-only" else "disabled")
        hevc25_allowed = is_pal and spec.id not in ("6.5k", "shutter-only")
        self.hevc25_cb.configure(state="normal" if hevc25_allowed else "disabled")
        if not hevc25_allowed and self.hevc25_var.get():
            self.hevc25_var.set(False)

        hevc30_allowed = (not is_pal) and spec.id != "shutter-only"
        self.hevc30_cb.configure(state="normal" if hevc30_allowed else "disabled")
        if not hevc30_allowed and self.hevc30_var.get():
            self.hevc30_var.set(False)

        precap_allowed = spec.id != "shutter-only"
        self.precap_cb.configure(state="normal" if precap_allowed else "disabled")
        if not precap_allowed and self.precap_var.get():
            self.precap_var.set(False)

        standalone_lab = any((
            self.lab_allfps_var.get(),
            self.lab_6k30p_scope_var.get(),
            self.lab_sq240p_var.get(),
            self.lab_58k_50p_var.get(),
            self.lab_og30p_4k_var.get(),
            self.lab_scope30p_12b_var.get(),
            self.lab_og1080_hfr_var.get(),
            self.lab_og1080_120p_var.get(),
            self.lab_gate3_pal50_var.get(),
            self.lab_scope120p_var.get(),
        ))
        for mod in M.MODULE_TOGGLES:
            cb = self.module_checks[mod.key]
            allow_og_in_lab = (standalone_lab and mod.key in ("play2560", "play_cinema")) or ((self.lab_6k30p_scope_var.get() or self.lab_58k_50p_var.get()) and mod.key == "play57proxy")
            disabled_ui = spec.id == "shutter-only" or (mod.open_gate_only and not spec.open_gate and not allow_og_in_lab)
            cb.configure(state="disabled" if disabled_ui else "normal")

        plan = self.current_plan()
        errors = M.validate_plan(plan)
        if errors:
            self.cmd_preview_var.set("Validation error: " + " | ".join(errors))
            return

        argv = M.build_cli_args(plan, action="go")
        est = M.estimate_step_count(plan)
        warn_txt = "".join(f"\n{w}" for w in M.plan_warnings(plan))
        self.cmd_preview_var.set(
            f"Plan: {est} steps ({plan.effective_family()})  |  "
            f"python -B tools/apply_a7cii_suite.py {' '.join(argv)}{warn_txt}"
        )

    def _append_log(self, text: str, tag: str | None = None) -> None:
        self.console.configure(state="normal")
        if tag:
            self.console.insert("end", text + "\n", tag)
        else:
            self.console.insert("end", text + "\n")
        self.console.see("end")
        self.console.configure(state="disabled")

    def _trigger_usb_scan(self) -> None:
        if self._usb_polling:
            return
        self._usb_polling = True

        def worker() -> None:
            cams, err = M.detect_usb_cameras()
            self._event_queue.put(("usb", (cams, err)))

        threading.Thread(target=worker, daemon=True).start()

    def _update_usb_badge(self, cams: list[M.DetectedCamera], err: str | None) -> None:
        self._usb_polling = False
        if err:
            self.usb_status_var.set("USB Scan Unavailable")
            self.usb_badge.configure(bg=PALETTE["surface_alt"], fg=PALETTE["muted"])
            self.usb_detail_var.set(err)
            return

        stuck = [c for c in cams if c.state == "stuck_service"]
        service = [c for c in cams if c.state == "service_mode"]
        msc = [c for c in cams if c.state == "mass_storage"]
        if stuck:
            cam = stuck[0]
            self.usb_status_var.set(f"● {cam.vid_pid} Stuck Service (Battery Pull)")
            self.usb_badge.configure(bg="#3F1215", fg=PALETTE["red"])
            self.usb_detail_var.set(
                "Detected 054C:096F (stuck service mode) — power OFF, unplug USB, and pull battery for 10–15s."
            )
        elif service:
            cam = service[0]
            self.usb_status_var.set(f"● {cam.vid_pid} Service Mode")
            self.usb_badge.configure(bg="#0C2D48", fg=PALETTE["sky"])
            self.usb_detail_var.set(f"Detected {cam.label} (driver: {cam.driver}) — ready for Jiritsu session.")
        elif msc:
            cam = msc[0]
            self.usb_status_var.set(f"● {cam.vid_pid} Mass Storage")
            self.usb_badge.configure(bg="#0F2E1D", fg=PALETTE["green"])
            disk_txt = f", disks: {', '.join(cam.disks)}" if cam.disks else ""
            self.usb_detail_var.set(f"Detected {cam.label} (driver: {cam.driver}{disk_txt}) — ready to apply.")
        elif cams:
            cam = cams[0]
            self.usb_status_var.set(f"● {cam.vid_pid} Other Sony USB")
            self.usb_badge.configure(bg="#3A280A", fg=PALETTE["accent"])
            self.usb_detail_var.set(f"Detected {cam.label} — switch camera USB Connection Mode to Mass Storage.")
        else:
            self.usb_status_var.set("○ No Camera Detected")
            self.usb_badge.configure(bg=PALETTE["surface_alt"], fg=PALETTE["muted"])
            self.usb_detail_var.set(
                "Cold boot camera -> Mode dial on STILLS -> Setup > USB > Mass Storage -> plug USB-C"
            )

    def _set_action_buttons_state(self, state: str) -> None:
        for attr in ("selftest_btn", "apply_btn", "putback_selftest_btn", "putback_btn"):
            btn = getattr(self, attr, None)
            if btn is not None:
                btn.configure(state=state)

    def _start_run(self, action: str) -> None:
        if self._running:
            return
        if action not in M.ALLOWED_ACTIONS:
            self.messagebox.showerror("Invalid Action", f"Unsupported action: {action}")
            return
        plan = self.current_plan()
        errors = M.validate_plan(plan)
        if errors:
            self.messagebox.showerror("Invalid Configuration", "\n".join(errors))
            return

        if M._is_symlink_or_junction(self.suite_script) or not self.suite_script.is_file():
            self.messagebox.showerror(
                "Launcher Script Not Found",
                f"Expected regular tools/apply_a7cii_suite.py at:\n{self.suite_script}",
            )
            return

        recovery_nonce: str | None = None
        use_putback_last = False
        est_total = max(1, M.estimate_step_count(plan))

        if action in ("putback", "putback-selftest"):
            saved_path = M.resolve_last_applied_suite_path(
                self.suite_script,
                getattr(self, "_last_applied_suite_path", None),
            )
            saved_session = M.load_last_applied_suite(saved_path)
            use_putback_last = saved_session is not None
            required_flag = "--putback-last" if use_putback_last else "--putback"
            if not M.script_supports_flag(self.suite_script, required_flag):
                self._append_log(
                    f"{M.RECOVERY_TOKEN_UNVERIFIED} (suite runner lacks {required_flag}; no USB recovery executed)",
                    "err",
                )
                self.progress_label_var.set(
                    "Recovery unverified — pull camera battery for 10–15s to restore stock."
                )
                self.messagebox.showerror(
                    "Recovery Unverified",
                    f"Suite launcher does not support {required_flag}. No USB recovery ran.\n"
                    "Power camera OFF and pull battery for 10–15s to restore 100% stock.",
                )
                return
            if use_putback_last and saved_session is not None:
                est_total = max(1, len(saved_session["steps"]))
            if action == "putback":
                recovery_nonce = M.generate_recovery_nonce()
                argv = M.build_cli_args(
                    plan,
                    action="putback",
                    use_putback_last=use_putback_last,
                    recovery_nonce=recovery_nonce,
                )
                ok = self.messagebox.askyesno(
                    "Confirm Live Safe Put-Back",
                    f"Run live volatile RAM Safe Put-Back ({est_total} steps, "
                    f"{'last applied session' if use_putback_last else f'{plan.mode}, {plan.effective_family()}'}) "
                    "over USB?\n\n"
                    "Result is marked 'Restored' ONLY if two-pass stock readback confirms "
                    "every site and helper absence.\n"
                    "Pulling the battery for 10–15s also restores 100% stock. Continue?",
                )
                if not ok:
                    return
            else:
                argv = M.build_cli_args(
                    plan,
                    action="putback-selftest",
                    use_putback_last=use_putback_last,
                )
        else:
            argv = M.build_cli_args(plan, action=action)
            if action == "go":
                est = M.estimate_step_count(plan)
                ok = self.messagebox.askyesno(
                    "Confirm Live USB Apply",
                    f"Apply {est} volatile RAM-only steps ({plan.mode}, {plan.effective_family()}) "
                    "over USB?\n\n"
                    "Checklist:\n"
                    "• Camera cold-booted (battery out 10–15s if previously loaded)\n"
                    "• Mode dial set to STILLS\n"
                    "• USB Connection Mode = Mass Storage\n\n"
                    "Zero NAND flash is written. Continue?",
                )
                if not ok:
                    return

        self._running = True
        self._active_action = action
        self._cancelled = False
        self._recovery_nonce = recovery_nonce
        self._putback_tracker = (
            M.PutbackProofTracker(expected_nonce=recovery_nonce) if action == "putback" else None
        )
        self._saw_selftest_pass = False
        self._saw_applied_pass = False
        self._set_action_buttons_state("disabled")
        self.cancel_btn.configure(state="normal")
        self.progress_value_var.set(0.0)
        action_labels = {
            "selftest": "offline selftest",
            "go": "live USB apply",
            "putback": "live Safe Put-Back",
            "putback-selftest": "offline put-back simulation",
            "dry-run": "dry-run verification",
        }
        self.progress_label_var.set(
            f"Running {action_labels.get(action, action)} (0 / {est_total})..."
        )
        display_argv = [
            "<per-run>" if (i > 0 and argv[i - 1] == "--recovery-nonce") else tok
            for i, tok in enumerate(argv)
        ]
        self._append_log("=" * 72, "info")
        self._append_log(f"Launch: python -B {self.suite_script.name} {' '.join(display_argv)}", "info")

        cmd = [sys.executable, "-B", str(self.suite_script), *argv]
        env = dict(os.environ)
        env["PYTHONUNBUFFERED"] = "1"
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        if recovery_nonce:
            env["A7CII_RECOVERY_NONCE"] = recovery_nonce
        timeout_sec = max(1.0, float(getattr(self, "_subprocess_timeout_sec", 600.0)))

        def worker() -> None:
            timed_out = threading.Event()
            timer: threading.Timer | None = None
            lock = getattr(self, "_proc_lock", None)
            try:
                if lock is not None:
                    with lock:
                        if self._cancelled:
                            self._event_queue.put(("done", (130, est_total)))
                            return
                        proc = subprocess.Popen(
                            cmd,
                            stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT,
                            text=True,
                            encoding="utf-8",
                            errors="replace",
                            cwd=str(self.suite_script.parent.parent),
                            env=env,
                            shell=False,
                            **M.win_no_window_subprocess_kwargs(),
                        )
                        self._proc = proc
                else:
                    if self._cancelled:
                        self._event_queue.put(("done", (130, est_total)))
                        return
                    proc = subprocess.Popen(
                        cmd,
                        stdout=subprocess.PIPE,
                        stderr=subprocess.STDOUT,
                        text=True,
                        encoding="utf-8",
                        errors="replace",
                        cwd=str(self.suite_script.parent.parent),
                        env=env,
                        shell=False,
                        **M.win_no_window_subprocess_kwargs(),
                    )
                    self._proc = proc

                def _on_timeout() -> None:
                    timed_out.set()
                    self._terminate_with_kill_fallback(proc, 3.0)

                timer = threading.Timer(timeout_sec, _on_timeout)
                timer.daemon = True
                timer.start()

                assert proc.stdout is not None
                for raw_line in proc.stdout:
                    self._event_queue.put(("line", raw_line.rstrip("\r\n")))
                code = proc.wait()
                if timed_out.is_set():
                    self._event_queue.put(
                        ("line", f"FAIL  Subprocess timed out after {timeout_sec:.1f}s and was terminated.")
                    )
                    if action == "putback":
                        self._event_queue.put(
                            ("line", f"{M.RECOVERY_TOKEN_UNVERIFIED} (live put-back timed out)")
                        )
                    code = 124
                self._event_queue.put(("done", (code, est_total)))
            except Exception as exc:
                self._event_queue.put(("line", f"FAIL  Launcher error: {type(exc).__name__}: {exc}"))
                self._event_queue.put(("done", (1, est_total)))
            finally:
                if timer is not None:
                    timer.cancel()
                if lock is not None:
                    with lock:
                        self._proc = None
                else:
                    self._proc = None

        self._worker = threading.Thread(target=worker, daemon=True)
        self._worker.start()

    @staticmethod
    def _terminate_with_kill_fallback(proc: Any, timeout_sec: float = 3.0) -> None:
        if proc is None or proc.poll() is not None:
            return
        try:
            proc.terminate()
        except OSError:
            return
        try:
            proc.wait(timeout=timeout_sec)
        except subprocess.TimeoutExpired:
            if proc.poll() is None:
                try:
                    proc.kill()
                except OSError:
                    pass
        except OSError:
            pass

    def _cancel_run(self) -> None:
        if not self._running:
            return
        lock = getattr(self, "_proc_lock", None)
        if lock is not None:
            with lock:
                self._cancelled = True
                proc = self._proc
        else:
            self._cancelled = True
            proc = self._proc
        if proc is not None and proc.poll() is None:
            self._append_log("Stopping subprocess at user request...", "err")
            threading.Thread(
                target=self._terminate_with_kill_fallback,
                args=(proc, 3.0),
                daemon=True,
            ).start()

    def _schedule_queue_drain(self) -> None:
        try:
            while True:
                kind, payload = self._event_queue.get_nowait()
                if kind == "usb":
                    cams, err = payload
                    self._update_usb_badge(cams, err)
                elif kind == "line":
                    self._handle_output_line(str(payload))
                elif kind == "done":
                    code, _est = payload
                    self._handle_run_complete(int(code))
        except queue.Empty:
            pass
        self.root.after(100, self._schedule_queue_drain)

    def _handle_output_line(self, line: str) -> None:
        tracker = getattr(self, "_putback_tracker", None)
        if tracker is not None:
            tracker.observe_line(line)
        stripped = line.strip()
        if M.SELFTEST_PASS_RE.match(stripped):
            self._saw_selftest_pass = True
        if M.APPLIED_PASS_RE.match(stripped):
            self._saw_applied_pass = True

        upd = M.parse_progress_line(line)
        tag = None
        if M.is_recovery_unverified_line(line) or line.startswith("FAIL ") or line.startswith("STOP"):
            tag = "err"
        elif (
            (self._recovery_nonce and M.is_recovery_restored_line(line, self._recovery_nonce))
            or line.startswith("PASS ")
            or line.startswith("ALL ")
        ):
            tag = "pass"
        elif stripped.startswith("Step "):
            tag = "step"
        self._append_log(line, tag)

        if upd is not None:
            if upd.step is not None and upd.total_steps:
                pct = min(100.0, max(0.0, (upd.step / upd.total_steps) * 100.0))
                self.progress_value_var.set(pct)
                self.progress_label_var.set(
                    f"Step {upd.step} / {upd.total_steps} — {upd.label or ''}"
                )
            elif upd.label:
                self.progress_label_var.set(upd.label)

    def _handle_run_complete(self, exit_code: int) -> None:
        action = getattr(self, "_active_action", None)
        cancelled = bool(getattr(self, "_cancelled", False))
        tracker = getattr(self, "_putback_tracker", None)
        putback_verified = bool(
            tracker is not None and tracker.is_verified(exit_code=exit_code, cancelled=cancelled)
        )
        outcome = M.classify_run_outcome(
            action,
            exit_code,
            cancelled=cancelled,
            putback_verified=putback_verified,
            saw_selftest_pass=bool(getattr(self, "_saw_selftest_pass", False)),
            saw_applied_pass=bool(getattr(self, "_saw_applied_pass", False)),
        )
        self._last_run_outcome = outcome
        self._running = False
        self._active_action = None
        self._cancelled = False
        self._recovery_nonce = None
        self._putback_tracker = None
        self._saw_selftest_pass = False
        self._saw_applied_pass = False

        self._set_action_buttons_state("normal")
        if getattr(self, "cancel_btn", None) is not None:
            self.cancel_btn.configure(state="disabled")
        if outcome.set_progress_full:
            self.progress_value_var.set(100.0)
        self.progress_label_var.set(outcome.label)
        self._append_log(outcome.log_message, outcome.log_tag)
        self._trigger_usb_scan()


def main() -> int:
    import tkinter as tk

    root = tk.Tk()
    A7CIILoaderApp(root)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
