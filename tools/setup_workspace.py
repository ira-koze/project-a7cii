#!/usr/bin/env python3
"""Cross-Platform Zero-to-Hero Bootstrapper & Offline Builder for Project a7C II (ILCE-7CM2, Ver. 2.01).

Works on macOS, Windows, and Linux using Python 3.10+ standard library at entry time.
Never bundles Sony firmware, decryption keys, or compiled binaries — everything is built
cleanly offline on your own machine from clean-room sources + your official Sony Ver. 2.01
BODYDATA.DAT update file.

Typical fresh-clone flow:
  1. python3 -B tools/setup_workspace.py --install-deps
  2. python3 -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT --profile flagship
  3. python3 -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest

Diagnostics (never crashes with tracebacks):
  python3 -B tools/setup_workspace.py --check
"""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import importlib.util
import json
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

sys.dont_write_bytecode = True

# ---------------------------------------------------------------------------
# Constants & Pinned Upstream Provenance
# ---------------------------------------------------------------------------
REPO_ROOT = Path(__file__).resolve().parent.parent
TOOLS_DIR = REPO_ROOT / "tools"
BUILDERS_DIR = TOOLS_DIR / "builders"
SRC_DIR = TOOLS_DIR / "src"
PATCHES_DIR = TOOLS_DIR / "patches"

BODYDATA_SIZE = 1_139_929_560
BODYDATA_SHA256 = "eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31"

UPSTREAM_REPO_URL = "https://github.com/ArcaneLantern/a7cii-open-gate-test.git"
UPSTREAM_COMMIT = "b5268518fcbbc1e2f92074c4a2d6edd0cf47bfe0"

FWTOOL_REPO_URL = "https://github.com/DavidBuchanan314/fwtool.py.git"
FWTOOL_BRANCH = "a7iv"
FWTOOL_COMMIT = "3955d7890fc38daf942bb52827599bfe35de4a14"
PINNED_ZIGLANG_VERSION = "0.17.1"

MAX_SO_SIZE = 65520

REQUIRED_FIRMWARE_FILES = (
    "firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/lib/appFw.so",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/lib/libObj.so",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/lib/libsencore.so",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/lib/libmpr.so",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/lib/libbsa.so",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/codec/vcd_firmware_imola2.bin",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha8_unpacked/cpapp-b.bin",
    "firmware.tar_unpacked/0700_part_image/dev/nflasha3_unpacked/av-cam.bin",
)

# Authoritative 124-builder DAG covering all 173 unique CUSTOM_PINS designs (422/422 pins).
# Stage 0: prereqs producing shared intermediate artifacts (cp_split880_stub.bin, ogfile*_proxy_c2_v5)
# Stage 1: independent builders (parallelizable)
# Stage 2: consumers of Stage 0/1 expected_*.h headers (big6_pro, og_menu, ogfile57_69_safe, og_multi_cp, og_allfps)
# Stage 3: consumers of Stage 1+2 headers & pools (ff60p_menu, cp_wake_heal, cp_wake_heal_lab)
# Stage 4: consumers of Stage 2+3 union hook spans & Lab Wake-Heal (og58k_50p)
BUILDER_SPECS: list[tuple[int, str, list[str]]] = [
    # Stage 0
    (0, "build_cp_safe_v3.py", [
        "outsz2560_safe_c2_v3", "outsz2560_safe_pal_c2_v3",
        "og57cp_safe_c2_v2", "og57cp_safe_pal_c2_v2",
        "ogan69cp_safe_c2_v2", "ogan69cp_safe_pal_c2_v2",
    ]),
    (0, "build_ogfile57_69_proxy_v5.py", [
        "ogfile57_proxy_c2_v5", "ogfile69_proxy_c2_v5",
    ]),
    # Stage 1 — Independent modules
    (1, "build_shutter_dial_v22.py", ["shutter_dial_c2_v22"]),
    (1, "build_ogfile2560_safe_v3.py", ["ogfile2560_safe_c2_v3", "ogfile2560_safe_pal_c2_v3"]),
    (1, "build_play2560_v2.py", ["play2560_c2_v2"]),
    (1, "build_avdec_og_v2.py", ["avdec_og_c2_v2"]),
    (1, "build_play_cinema_compat.py", ["avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1"]),
    (1, "build_play57proxy_v2.py", ["play57proxy_c2_v2"]),
    (1, "build_beyond_proxy_v1.py", [
        "ogfile6144x4096_proxy_c2_v1",
        "ogfile6528x4288_proxy_c2_v1",
        "ogfile5760x4224_proxy_c2_v1",
    ]),
    (1, "build_fx3_pack_v3.py", ["fx3_pack_c2_v3"]),
    (1, "build_big6_home_v2.py", ["big6_home_c2_v2"]),
    (1, "build_cineei_v1.py", ["cineei_cp_c2_v1"]),
    (1, "build_cineei_v4.py", ["cineei_ui_c2_v4"]),
    (1, "build_main_control_v2.py", ["main_control_c2_v2"]),
    (1, "build_sleeper_pack_v1.py", ["sleeper_pack_c2_v1"]),
    (1, "build_battery_ui_v1.py", ["battery_ui_c2_v1"]),
    (1, "build_auto_eshutter_v1.py", ["auto_eshutter_c2_v1"]),
    (1, "build_cinema_pro_pack_v1.py", ["cinema_pro_pack_c2_v1"]),
    (1, "build_frontier_cinema_v1.py", ["frontier_cinema_c2_v1"]),
    (1, "build_bitrate_4k_pro_v1.py", ["bitrate_4k_pro_c2_v1"]),
    (1, "build_evf_dsq_v1.py", ["evffill_c2_v1", "dsqmenu_c2_v2"]),
    (1, "build_focusmap_og_v1.py", ["focusmap_og_c2_v1"]),
    (1, "build_markers_og_v1.py", ["markers_og_c2_v1"]),
    (1, "build_mode_a_and_og_w15.py", [
        "og_multi_cp_w15_c2_v1", "og_multi_cp_pal_w15_c2_v1",
        "og_multi_file_w15_c2_v1", "og_multi_file_pal_w15_c2_v1",
        "highfps_scope_cp_c2_v1", "highfps_scope_file_c2_v1",
        "ff60p_og32_file_c2_v1",
    ]),
    (1, "build_modes_b_c_base.py", [
        "pal50_ff241_lab_c2_v1", "ff60p_lab_c2_v1",
        "ff60p_2a_c2_v1", "ff60p_dual_c2_v1", "ff60p_base_c2_v1",
    ]),
    (1, "build_gate2f_8lane.py", ["ff60p_2f_8lane_c2_v1"]),
    (1, "build_gate2e_v2.py", ["ff60p_2e_v2_c2_v1"]),
    (1, "build_gate2e_0821.py", ["ff60p_2e_0821_c2_v1"]),
    (1, "build_gate2d_fixed.py", ["ff60p_2d_fixed_c2_v1", "ff60p_2d_fixed_4336_c2_v1"]),
    (1, "build_gate2d_proven.py", ["ff60p_2d_proven_c2_v1", "ff60p_2d_4336_c2_v1"]),
    (1, "build_og_multi_file_v1.py", ["og_multi_file_c2_v1", "og_multi_file_pal_c2_v1"]),
    (1, "build_precapture_v1.py", ["precap_cp_c2_v1", "precap_ui_c2_v1"]),
    (1, "build_scope120p_v1.py", ["scope120p_cp_c2_v1", "scope120p_file_c2_v1"]),
    (1, "build_og1080_hfr_v1.py", ["og1080_hfr_cp_c2_v1", "og1080_hfr_file_c2_v1"]),
    (1, "build_gate3_pal50_12b_v1.py", ["gate3_pal50_12b_cp_c2_v1", "gate3_pal50_12b_file_c2_v1"]),
    (1, "build_mlut_ram_v4.py", ["mlut_ram_c2_v1"]),
    (1, "build_focus_rack_v1.py", ["focus_rack_c2_v1"]),
    (1, "build_frame_guides_v1.py", ["frame_guides_c2_v1"]),
    (1, "build_scope_osd_v1.py", ["scope_osd_c2_v1"]),
    (1, "build_xpan_stills_v1.py", ["xpan_cp_c2_v1", "xpan_stills_c2_v1"]),
    (1, "build_film_rolls_v1.py", ["film_rolls_c2_v1"]),
    (1, "build_stills_fx_v1.py", ["stills_fx_c2_v1"]),
    (1, "build_pixel_shift_v1.py", ["pixel_shift_c2_v1"]),
    (1, "build_sd_speed_unlock_v1.py", ["sd_speed_unlock_c2_v1"]),
    (1, "build_digital_slate_v1.py", ["digital_slate_c2_v1"]),
    (1, "build_lcd_d65_cal_v1.py", ["lcd_d65_cal_c2_v1"]),
    (1, "build_precap_timeshift_v1.py", ["precap_ts_cp_c2_v1", "precap_timeshift_c2_v1"]),
    (1, "build_evf_auto_debounce_v1.py", ["evf_auto_debounce_cave_c2_v1", "evf_auto_debounce_c2_v1"]),
    (1, "build_af_spot_custom_v1.py", ["af_spot_custom_cp_c2_v1", "af_spot_custom_reticle_c2_v1", "af_spot_custom_c2_v1"]),
    (1, "build_cinema_textures_v1.py", ["cinema_textures_c2_v1"]),
    (1, "build_imola_tune_grain_v1.py", ["imola_tune_grain_c2_v1"]),
    (1, "build_astro_macro_v1.py", ["astro_macro_lab_c2_v1"]),
    (1, "build_film_fx_live_v1.py", ["film_fx_live_c2_v1"]),
    (1, "build_cinema_lab_v1.py", ["cinema_lab_c2_v1", "cinema_lab_label_c2_v1"]),
    (1, "build_film_recipes_v1.py", ["film_recipes_c2_v1"]),
    (1, "build_screen_grab_v1.py", ["screen_grab_c2_v1"]),
    # Wave 27 — Imola2 Cinema Master, 30p Silicon Lab, Motion Lab & BT Wireless Mic
    (1, "build_imola_cinema_master_v1.py", ["imola_cinema_master_c2_v1"]),
    (1, "build_og30p_4k_v1.py", ["og30p_4k_cp_c2_v1", "og30p_4k_file_c2_v1"]),
    (1, "build_scope30p_12b_v1.py", ["scope30p_12b_cp_c2_v1", "scope30p_12b_file_c2_v1"]),
    (1, "build_motion_lab_v1.py", ["motion_lab_c2_v1"]),
    (1, "build_avcam_bt_audio_v1.py", ["avcam_bt_audio_c2_v1"]),
    (1, "build_bt_mic_v1.py", ["bt_mic_c2_v1"]),
    # Wave 28 — 1080p 3:2 120p/100p Silicon Limit Breaker (A4) & 14-Bit RAW NR Stacker
    (1, "build_og1080_120p_v1.py", ["og1080_120p_cp_c2_v1", "og1080_120p_file_c2_v1"]),
    (1, "build_raw_stack_v1.py", ["raw_stack_c2_v1"]),
    # Wave 30 — Continuity Ghost / Onion-Skin & Spot IRE Meter
    (1, "build_ghost_overlay_v1.py", ["ghost_overlay_c2_v1"]),
    # Wave 31 — 6K 30p CinemaScope, Pro Audio Lab + LTC, Cinema Vitals + Shield, 4-Point Cine FIZ, All-34 Language Unlock & SD Session Snapshot
    (1, "build_og6k30p_scope_v1.py", ["og6k30p_scope_cp_c2_v1", "og6k30p_scope_file_c2_v1"]),
    (1, "build_pro_audio_lab_v1.py", ["pro_audio_lab_c2_v1"]),
    (1, "build_cinema_vitals_v1.py", ["cinema_vitals_c2_v1"]),
    (1, "build_cine_fiz_cue_v1.py", ["cine_fiz_cue_c2_v1"]),
    (1, "build_lang_unlock_v1.py", ["lang_unlock_c2_v1", "lang_force_en_c2_v1"]),
    (1, "build_session_snap_v1.py", ["session_snap_c2_v1"]),
    # Wave 32 — Hardware Cinema Control, Native Vertical Display + NTSC/PAL Wake-Resume Skip, True 240p/200p V-ROI S&Q & Wave 32.1 Smart Proxy Auto-Gate + ExcMgr Resume Guard
    (1, "build_hw_cinema_ctrl_v1.py", ["hw_cinema_ctrl_c2_v1"]),
    (1, "build_vertical_ntsc_v1.py", ["vertical_ntsc_c2_v1"]),
    (1, "build_sq240p_v1.py", ["sq240p_cp_c2_v1", "sq240p_file_c2_v1"]),
    (1, "build_sq240p_menu_v1.py", ["sq240p_menu_c2_v1"]),
    (1, "build_proxy_autogate_v1.py", ["proxy_autogate_c2_v1"]),
    # Wave 32.3 — Smart Progressive Touch-Swipe Clean UI & Custom Electronic Shutter Sounds
    (1, "build_swipe_clean_ui_v1.py", ["swipe_clean_ui_c2_v1"]),
    (1, "build_shutter_sound_v1.py", ["shutter_sound_c2_v1"]),
    # Wave 33.0 — Bad-Pixel DDX, Auto Subject AI, Focus-Hold Pro, Ultra HDR, IBIS Assist, Menu Icons & UX, Opt-In Lens & Burst Lab, Opt-In Camera Arcade
    (1, "build_ddx_badpixel_v1.py", ["ddx_badpixel_c2_v1"]),
    (1, "build_auto_recog_v1.py", ["auto_recog_c2_v1"]),
    (1, "build_focus_hold_v1.py", ["focus_hold_c2_v1"]),
    (1, "build_ultra_hdr_v1.py", ["ultra_hdr_c2_v1"]),
    (1, "build_ibis_assist_v1.py", ["ibis_assist_c2_v1"]),
    (1, "build_menu_icons_ux_v1.py", ["menu_icons_ux_c2_v1"]),
    (1, "build_lens_burst_unfilter_v1.py", ["lens_burst_unfilter_c2_v1"]),
    (1, "build_arcade_optin_v1.py", ["arcade_optin_c2_v1"]),
    # Wave 34.0 — Opt-In Path A Continuous 24p Internal Bayer RAW Video (CP + AP)
    (1, "build_raw_video_v1.py", ["raw_video_cp_c2_v1", "raw_video_c2_v1"]),
    # Wave 35.0 — Opt-In Wireless BT A2DP Headphone Monitoring & 5.8K (5760x2400) 12-Bit PAL 50p + FF 3.5K Oversampled 1080p 50/59.94p
    (1, "build_bt_a2dp_mon_v1.py", ["bt_a2dp_mon_c2_v1"]),
    # Waves 36-37 Frontier Pack — Opt-In BT Earbud Mic, Field Triggers, Vintage Lens, Wi-Fi Gallery, Apple Live Photo, Face-AF & Burst Throttle
    (1, "build_bt_earbud_mic_v1.py", ["bt_earbud_mic_c2_v1"]),
    (1, "build_field_triggers_v1.py", ["field_triggers_c2_v1"]),
    (1, "build_vintage_lens_v1.py", ["vintage_lens_c2_v1"]),
    (1, "build_wifi_gallery_v1.py", ["wifi_gallery_c2_v1"]),
    (1, "build_apple_live_photo_v1.py", ["apple_live_photo_c2_v1"]),
    (1, "build_face_af_burst_v1.py", ["face_af_burst_c2_v1"]),
    # Wave 38 — Opt-In Real-Tone Melanin Cinema Lab & AF Pro + Melanin-Safe Face AE Tuning
    (1, "build_melanin_tone_v1.py", ["melanin_tone_c2_v1"]),
    (1, "build_af_pro_tune_v1.py", ["af_pro_tune_c2_v1"]),
    # Wave 39 — Opt-In USB-C UAC2 Digital Wireless Mic, Optical QR Labs, Native SRT Monitor & True Anamorphic IBIS
    (1, "build_usb_audio_mic_v1.py", ["usb_audio_mic_c2_v1"]),
    (1, "build_qr_labs_v1.py", ["qr_labs_c2_v1"]),
    (1, "build_srt_stream_v1.py", ["srt_stream_c2_v1"]),
    (1, "build_anamorphic_ibis_v1.py", ["anamorphic_ibis_c2_v1"]),
    # Wave 43 — Default-ON Live REC Focus Magnifier + Opt-In Frontier TC Jam-Sync, FreeD VP & USB-C MIDI FIZ
    (1, "build_rec_mag_v1.py", ["rec_mag_c2_v1"]),
    (1, "build_tc_jamsync_v1.py", ["tc_jamsync_c2_v1"]),
    (1, "build_freed_vp_v1.py", ["freed_vp_c2_v1"]),
    (1, "build_midi_fiz_v1.py", ["midi_fiz_c2_v1"]),
    # Wave 44 — Opt-In Direct Bluetooth Instax Link Instant Printer (Mini / Square / Wide)
    (1, "build_instax_print_v1.py", ["instax_print_c2_v1"]),
    # Wave 45 — /tmp_wbshd RAM Super-Loader & Standalone Opt-In BKID Sanitizer (--heal-bkid)
    (1, "build_super_loader_v1.py", ["super_loader_c2_v1"]),
    (1, "build_heal_bkid_v1.py", ["heal_bkid_c2_v1"]),
    # Wave 46 — Opt-In Rolling Shutter Suite (Lab Low-RS 9.75 ms FF 4K / 6.50 ms FF HD, Open Gate RTMD + 8-Strip Gyro RS-Skew Warper, & Rolling Shutter Lab Menu)
    (1, "build_low_rs_cp_v1.py", ["low_rs_cp_c2_v1"]),
    (1, "build_rs_gyro_rtmd_v1.py", ["rs_gyro_rtmd_cp_c2_v1"]),
    (1, "build_rs_lab_menu_v1.py", ["rs_lab_menu_c2_v1"]),
    # Wave 47/48 — Opt-In Direct External USB-C SSD Movie Recording + Sony Beets 5V/900mA Host/VBUS + exFAT Benchmark + Safe Eject (--usb-ssd)
    (1, "build_usb_ssd_rec_v1.py", ["usb_ssd_rec_c2_v1"]),
    # Wave 48/49 — Anamorphic Video Auto-Desqueeze (tkhd_dsq_c2_v1), Flagship Sleepers Pack (flagship_sleepers_c2_v1), & Opt-In Live 50/50 Split-Screen LUT Compare (split_lut_c2_v1)
    (1, "build_tkhd_dsq_v1.py", ["tkhd_dsq_c2_v1"]),
    (1, "build_flagship_sleepers_v1.py", ["flagship_sleepers_c2_v1"]),
    (1, "build_split_lut_v1.py", ["split_lut_c2_v1"]),
    # Wave 50 — Opt-In Video Pre-Record / Cache Rec 3s/5s/10s (cache_rec_c2_v1) & RX1R III / Leica Q3 Digital Teleconverter 1.0x/1.4x/2.0x (step_crop_c2_v1)
    (1, "build_cache_rec_v1.py", ["cache_rec_c2_v1"]),
    (1, "build_step_crop_v1.py", ["step_crop_c2_v1"]),
    # Wave 54 — Opt-In Fujifilm X-Half 2-in-1 Diptych & Analog Film Roll (xhalf_diptych_c2_v1) + Ed25519 Capture Provenance Signing (provenance_sign_c2_v1)
    (1, "build_xhalf_diptych_v1.py", ["xhalf_diptych_c2_v1"]),
    (1, "build_provenance_sign_v1.py", ["provenance_sign_c2_v1"]),
    # Stage 2 — Consumers of Stage 0/1 headers
    (2, "build_big6_pro_v1.py", ["big6_pro_c2_v1"]),
    (2, "build_ogfile57_69_safe_v2.py", [
        "ogfile57_safe_c2_v2", "ogfile57_safe_pal_c2_v2",
        "ogfile69_safe_c2_v2", "ogfile69_safe_pal_c2_v2",
    ]),
    (2, "build_og_multi_cp_v1.py", ["og_multi_cp_c2_v1", "og_multi_cp_pal_c2_v1"]),
    (2, "build_og_menu_v1.py", ["og_menu_c2_v1", "og_menu_pal_c2_v1"]),
    (2, "build_og_allfps_v1.py", ["og_allfps_cp_c2_v1", "og_allfps_file_c2_v1"]),
    # Stage 3 — Consumers of Stage 1+2 headers & pools
    (3, "build_ff60p_menu_v1.py", ["ff60p_menu_c2_v1"]),
    (3, "build_cp_wake_heal_v1.py", ["cp_wake_heal_c2_v1", "cp_wake_heal_pal_c2_v1"]),
    (3, "build_cp_wake_heal_lab_v1.py", ["cp_wake_heal_lab_c2_v1"]),
    # Stage 4 — Consumers of Stage 2+3 union hook spans & Lab Wake-Heal
    (4, "build_og58k_50p_v1.py", ["og58k_50p_cp_c2_v1", "og58k_50p_file_c2_v1"]),
]

# Profile -> exact set of builders required (including transitive DAG dependencies)
MENUS_ONLY_BUILDERS = [
    "build_evf_dsq_v1.py",
    "build_tkhd_dsq_v1.py",
    "build_focusmap_og_v1.py",
    "build_modes_b_c_base.py",
    "build_markers_og_v1.py",
    "build_shutter_dial_v22.py",
    "build_fx3_pack_v3.py",
    "build_big6_home_v2.py",
    "build_cineei_v1.py",
    "build_cineei_v4.py",
    "build_main_control_v2.py",
    "build_sleeper_pack_v1.py",
    "build_flagship_sleepers_v1.py",
    "build_battery_ui_v1.py",
    "build_auto_eshutter_v1.py",
    "build_big6_pro_v1.py",
    "build_cinema_pro_pack_v1.py",
    "build_frontier_cinema_v1.py",
    "build_mlut_ram_v4.py",
    "build_focus_rack_v1.py",
    "build_frame_guides_v1.py",
    "build_scope_osd_v1.py",
    "build_xpan_stills_v1.py",
    "build_film_rolls_v1.py",
    "build_stills_fx_v1.py",
    "build_pixel_shift_v1.py",
    "build_sd_speed_unlock_v1.py",
    "build_digital_slate_v1.py",
    "build_lcd_d65_cal_v1.py",
    "build_precap_timeshift_v1.py",
    "build_evf_auto_debounce_v1.py",
    "build_cinema_textures_v1.py",
    "build_astro_macro_v1.py",
    "build_film_fx_live_v1.py",
    "build_cinema_lab_v1.py",
    "build_film_recipes_v1.py",
    "build_motion_lab_v1.py",
    "build_raw_stack_v1.py",
    "build_ghost_overlay_v1.py",
    "build_pro_audio_lab_v1.py",
    "build_cinema_vitals_v1.py",
    "build_cine_fiz_cue_v1.py",
    "build_session_snap_v1.py",
    "build_hw_cinema_ctrl_v1.py",
    "build_vertical_ntsc_v1.py",
    "build_proxy_autogate_v1.py",
    "build_swipe_clean_ui_v1.py",
    "build_shutter_sound_v1.py",
    "build_ddx_badpixel_v1.py",
    "build_auto_recog_v1.py",
    "build_focus_hold_v1.py",
    "build_ultra_hdr_v1.py",
    "build_ibis_assist_v1.py",
    "build_menu_icons_ux_v1.py",
    "build_rec_mag_v1.py",
    # Transitive prereqs for build_og_menu_v1.py & build_ff60p_menu_v1.py
    "build_cp_safe_v3.py",
    "build_ogfile57_69_proxy_v5.py",
    "build_ogfile2560_safe_v3.py",
    "build_og_multi_file_v1.py",
    "build_ogfile57_69_safe_v2.py",
    "build_og_multi_cp_v1.py",
    "build_mode_a_and_og_w15.py",
    "build_og_menu_v1.py",
    "build_ff60p_menu_v1.py",
]

FLAGSHIP_EXTRA_BUILDERS = [
    "build_play2560_v2.py",
    "build_avdec_og_v2.py",
    "build_play_cinema_compat.py",
    "build_play57proxy_v2.py",
    "build_gate2f_8lane.py",
    "build_cp_wake_heal_v1.py",
    "build_screen_grab_v1.py",
    "build_imola_cinema_master_v1.py",
    "build_avcam_bt_audio_v1.py",
    "build_bt_mic_v1.py",
]

PROFILES: dict[str, list[str]] = {
    "shutter-only": ["build_shutter_dial_v22.py"],
    "menus-only": MENUS_ONLY_BUILDERS,
    "flagship": sorted(set(MENUS_ONLY_BUILDERS + FLAGSHIP_EXTRA_BUILDERS)),
    "all": [b for _, b, _ in BUILDER_SPECS],
}

# ---------------------------------------------------------------------------
# Helpers: UI, Path Resolution, Dependency Checks
# ---------------------------------------------------------------------------
def _hr(char: str = "=", width: int = 78) -> str:
    return char * width


def _norm_exe_path(p: Path | str) -> Path:
    """Normalize an executable path WITHOUT dereferencing symlinks.

    Critical on macOS/Linux: .venv/bin/python is a symlink to Homebrew/system python3.
    Calling .resolve() dereferences that symlink and breaks pyvenv.cfg discovery!
    """
    return Path(os.path.abspath(os.path.expanduser(str(p))))


def _same_exe_path(a: Path | str, b: Path | str) -> bool:
    sa = str(_norm_exe_path(a))
    sb = str(_norm_exe_path(b))
    return sa.lower() == sb.lower() if os.name == "nt" else sa == sb


def _py_cmd_hint(py_exe: Path | None = None) -> str:
    if py_exe is not None:
        norm = _norm_exe_path(py_exe)
        repo_norm = _norm_exe_path(REPO_ROOT)
        try:
            rel = norm.relative_to(repo_norm)
            return str(rel)
        except ValueError:
            pass
    return "python" if os.name == "nt" else "python3"


def _load_custom_pins() -> dict[tuple[int, str], str]:
    suite_path = TOOLS_DIR / "apply_a7cii_suite.py"
    if not suite_path.is_file():
        suite_path = REPO_ROOT / "apply_a7cii_suite.py"
    if not suite_path.is_file():
        return {}
    spec = importlib.util.spec_from_file_location("_a7cii_suite_pins", str(suite_path))
    if spec is None or spec.loader is None:
        return {}
    mod = importlib.util.module_from_spec(spec)
    try:
        spec.loader.exec_module(mod)
    except Exception:
        return {}
    return dict(getattr(mod, "CUSTOM_PINS", {}))


def _resolve_upstream_dir(explicit: str | None = None) -> Path:
    if explicit:
        return Path(explicit).expanduser().resolve()
    env = os.environ.get("A7CII_UPSTREAM_DIR")
    if env:
        return Path(env).expanduser().resolve()
    for cand in (
        REPO_ROOT / "a7cii-open-gate-test",
        TOOLS_DIR / "a7cii-open-gate-test",
        REPO_ROOT.parent / "a7cii-open-gate-kit-v1",
        REPO_ROOT.parent / "a7cii-open-gate-test",
    ):
        if (cand / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "one_session.py").is_file():
            return cand.resolve()
    return (REPO_ROOT / "a7cii-open-gate-test").resolve()


def _resolve_unpacked_dir(explicit: str | None = None) -> Path:
    if explicit:
        return Path(explicit).expanduser().resolve()
    env = os.environ.get("A7CII_UNPACKED_DIR")
    if env:
        return Path(env).expanduser().resolve()
    for cand in (
        REPO_ROOT / "unpacked_201",
        REPO_ROOT.parent / "unpacked_201",
        REPO_ROOT / "unpacked",
    ):
        if (cand / REQUIRED_FIRMWARE_FILES[0]).is_file():
            return cand.resolve()
    return (REPO_ROOT / "unpacked_201").resolve()


def _venv_python(venv_dir: Path | None = None) -> Path:
    venv = venv_dir if venv_dir is not None else (REPO_ROOT / ".venv")
    if os.name == "nt":
        return _norm_exe_path(venv / "Scripts" / "python.exe")
    cand = venv / "bin" / "python"
    if cand.is_file():
        return _norm_exe_path(cand)
    cand3 = venv / "bin" / "python3"
    if cand3.is_file():
        return _norm_exe_path(cand3)
    return _norm_exe_path(cand)


def _candidate_pythons() -> list[Path]:
    raw: list[Path] = [_norm_exe_path(sys.executable)]
    active_venv = os.environ.get("VIRTUAL_ENV")
    if active_venv:
        raw.append(_venv_python(Path(active_venv)))
    raw.append(_venv_python(REPO_ROOT / ".venv"))
    raw.append(_venv_python(Path.cwd() / ".venv"))
    if os.name == "nt":
        raw.append(_norm_exe_path(REPO_ROOT.parent / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"))
    seen: list[Path] = []
    for cand in raw:
        if not cand.is_file():
            continue
        if any(_same_exe_path(cand, prev) for prev in seen):
            continue
        seen.append(cand)
    return seen


def _resolve_build_python(explicit: str | None = None) -> Path:
    if explicit:
        return _norm_exe_path(explicit)
    env = os.environ.get("A7CII_PYTHON")
    if env:
        return _norm_exe_path(env)
    best_py = _norm_exe_path(sys.executable)
    best_score: tuple[int, int, int, int] = (-1, -1, -1, -1)
    for cand in _candidate_pythons():
        mods = _check_py_mods(cand)
        all_ok = int(all(mods.values()))
        build_ok = int(bool(mods.get("ziglang") and mods.get("capstone")))
        count_ok = sum(1 for v in mods.values() if v)
        is_venv = int((cand.parent.parent / "pyvenv.cfg").is_file())
        score = (all_ok, build_ok, count_ok, is_venv)
        if score > best_score:
            best_score = score
            best_py = cand
    return best_py


def _check_py_mods(py_exe: Path) -> dict[str, bool]:
    mods = ["ziglang", "capstone", "usb", "Cryptodome", "yaml"]
    if sys.platform == "darwin":
        mods.append("libusb_package")
    if _same_exe_path(py_exe, sys.executable):
        return {m: importlib.util.find_spec(m) is not None for m in mods}
    probe = (
        "import importlib.util, json; "
        f"mods={mods!r}; "
        "print(json.dumps({m: importlib.util.find_spec(m) is not None for m in mods}))"
    )
    try:
        r = subprocess.run([str(py_exe), "-B", "-c", probe], capture_output=True, text=True, timeout=15)
        if r.returncode == 0 and r.stdout.strip():
            return json.loads(r.stdout.strip())
    except Exception:
        pass
    return {m: False for m in mods}


def _zig_version(py_exe: Path) -> str:
    try:
        r = subprocess.run([str(py_exe), "-B", "-m", "ziglang", "version"], capture_output=True, text=True, timeout=20)
        if r.returncode == 0:
            return r.stdout.strip()
    except Exception:
        pass
    return "unknown"


# ---------------------------------------------------------------------------
# Dependency Auto-Installer (--install-deps)
# ---------------------------------------------------------------------------
def install_dependencies(target_venv: bool = True) -> Path:
    pkgs = [f"ziglang=={PINNED_ZIGLANG_VERSION}", "capstone", "pyusb", "pycryptodomex", "pyyaml"]
    if sys.platform == "darwin":
        pkgs.append("libusb-package")

    py_exe = Path(sys.executable)
    in_venv = (sys.prefix != getattr(sys, "base_prefix", sys.prefix))
    if target_venv and not in_venv:
        venv_dir = REPO_ROOT / ".venv"
        py_exe = _venv_python()
        if not py_exe.is_file():
            print(f"[deps] Creating virtual environment at {venv_dir} ...")
            subprocess.run([sys.executable, "-m", "venv", str(venv_dir)], check=True)
    print(f"[deps] Installing {', '.join(pkgs)} into {py_exe} ...")
    subprocess.run([str(py_exe), "-m", "pip", "install", "--upgrade", "pip"], check=True)
    subprocess.run([str(py_exe), "-m", "pip", "install", *pkgs], check=True)
    print(f"[deps] Done. Build interpreter: {py_exe}")
    return py_exe


# ---------------------------------------------------------------------------
# Upstream Transport Repo Bootstrap + Pure-Python Clean-Room Patching
# ---------------------------------------------------------------------------
def _apply_ct6_regex_patch(ct6_path: Path) -> str:
    """Apply the clean-room 3-line Level 36/37/38 parser regex fix idempotently."""
    txt = ct6_path.read_text(encoding="utf-8")
    replacements = [
        (
            r'head = re.search(rb"^== level (?:36|37|38): (check \(read-only\)|apply|put back) the sites of (\S+) in (\S+)$", data, re.M)',
            r'head = re.search(rb"^== level (?:36|37|38): (check \(read-only\)|apply|put back) (?:the sites of )?(\S+)(?: in (.+))?$", data, re.M)',
        ),
        (
            '"library": head.group(3).decode() if head else None,',
            '"library": head.group(3).decode() if (head and head.group(3)) else None,',
        ),
        (
            r'labels = re.findall(rb"^  seg0 label (0x[0-9a-f]+) (\d+) (FILE|RUNTIME|OTHER) ([0-9a-f]*)$", part, re.M)',
            r'labels = re.findall(rb"^  (?:seg0|data) label (0x[0-9a-f]+) (\d+) (FILE|RUNTIME|OTHER) ([0-9a-f]*)$", part, re.M)',
        ),
        (
            r'"written": len(re.findall(rb"^(?:seg0 site|seg0 label|data site|ptr|tree node) 0x[0-9a-f]+: written and read back$", part, re.M)),',
            r'"written": len(re.findall(rb"^(?:seg0 site|seg0 label|data site|ptr|tree node|libObj ops\+\S+) 0x[0-9a-f]+: written and read back$", part, re.M)),',
        ),
    ]
    if all(new in txt for _, new in replacements):
        return "already-patched"
    new_txt = txt
    for old, new in replacements:
        if new in new_txt:
            continue
        if old not in new_txt:
            raise SystemExit(
                f"Cannot patch {ct6_path.name}: expected upstream line not found.\n"
                f"Make sure upstream a7cii-open-gate-test is at commit {UPSTREAM_COMMIT[:12]}."
            )
        new_txt = new_txt.replace(old, new, 1)
    ct6_path.write_text(new_txt, encoding="utf-8", newline="\n")
    return "patched"


def _apply_unified_diff_pure_python(target_path: Path, patch_path: Path, marker: str) -> str:
    """Apply a standard unified diff cleanly in pure Python (zero external `patch` binary required)."""
    orig_text = target_path.read_text(encoding="utf-8")
    if marker in orig_text:
        return "already-patched"
    patch_lines = patch_path.read_text(encoding="utf-8").splitlines()
    # Parse hunks
    hunks: list[tuple[int, int, int, int, list[str]]] = []
    i = 0
    while i < len(patch_lines):
        m = re.match(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", patch_lines[i])
        if m:
            old_start = int(m.group(1))
            old_cnt = int(m.group(2)) if m.group(2) is not None else 1
            new_start = int(m.group(3))
            new_cnt = int(m.group(4)) if m.group(4) is not None else 1
            i += 1
            body: list[str] = []
            while i < len(patch_lines) and not patch_lines[i].startswith(("@@ ", "diff --git ")):
                if patch_lines[i].startswith(("\\ No newline",)):
                    i += 1
                    continue
                body.append(patch_lines[i])
                i += 1
            hunks.append((old_start, old_cnt, new_start, new_cnt, body))
        else:
            i += 1
    if not hunks:
        raise SystemExit(f"Patch file {patch_path} contained no hunks.")

    eol = "\r\n" if "\r\n" in orig_text else "\n"
    src_lines = orig_text.splitlines()
    out_lines: list[str] = []
    cursor = 0  # 0-based index into src_lines
    for old_start, old_cnt, _ns, _nc, body in hunks:
        expected_old = [ln[1:] for ln in body if ln.startswith((" ", "-"))]
        replacement_new = [ln[1:] for ln in body if ln.startswith((" ", "+"))]
        # Locate hunk starting at old_start - 1 (allow small +/- 5 line fuzz if exact match)
        target_idx = old_start - 1
        found_idx = None
        for delta in (0, -1, 1, -2, 2, -3, 3, -5, 5):
            cand = target_idx + delta
            if cand >= cursor and cand + len(expected_old) <= len(src_lines):
                if src_lines[cand : cand + len(expected_old)] == expected_old:
                    found_idx = cand
                    break
        if found_idx is None:
            raise SystemExit(
                f"Failed to apply {patch_path.name} cleanly to {target_path.name} at line {old_start}.\n"
                f"Ensure upstream a7cii-open-gate-test is checked out at commit {UPSTREAM_COMMIT[:12]}."
            )
        out_lines.extend(src_lines[cursor:found_idx])
        out_lines.extend(replacement_new)
        cursor = found_idx + len(expected_old)
    out_lines.extend(src_lines[cursor:])
    trailing = eol if orig_text.endswith(("\n", "\r\n")) else ""
    target_path.write_text(eol.join(out_lines) + trailing, encoding="utf-8")
    return "patched"


def prepare_upstream(
    upstream_dst: Path,
    source_dir: Path | None = None,
    clone_upstream: bool = False,
) -> Path:
    """Ensure upstream ArcaneLantern/a7cii-open-gate-test is present, pinned, and clean-room patched."""
    ct6_one_session = upstream_dst / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "one_session.py"
    if not ct6_one_session.is_file():
        if source_dir is not None:
            src = source_dir.resolve()
            if not (src / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "one_session.py").is_file():
                raise SystemExit(
                    f"--upstream-dir {src} does not contain windows/tools/camera_tests/CT6_memory_read_check/one_session.py.\n"
                    f"It must be a checkout of {UPSTREAM_REPO_URL} at commit {UPSTREAM_COMMIT[:12]} (or newer)."
                )
            print(f"[upstream] Copying clean upstream runtime files from {src} -> {upstream_dst} ...")
            upstream_dst.mkdir(parents=True, exist_ok=True)
            # Copy ONLY clean upstream tracked files if git repo, else copy windows/tools (excluding camera_private & .venv)
            if (src / ".git").exists() and shutil.which("git"):
                tracked = subprocess.check_output(
                    ["git", "-C", str(src), "ls-files"], text=True
                ).splitlines()
                for rel in tracked:
                    if not rel.strip():
                        continue
                    sp = src / rel
                    if not sp.is_file():
                        continue
                    dp = upstream_dst / rel
                    dp.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(sp, dp)
                # Ensure upstream readcheck.c / ct6_level1_run.py / c2_level_run.py start from clean git HEAD
                for clean_rel in (
                    "windows/tools/camera_tests/CT6_memory_read_check/helper/readcheck.c",
                    "windows/tools/camera_tests/CT6_memory_read_check/ct6_level1_run.py",
                    "windows/tools/camera_tests/CT6_memory_read_check/c2_level_run.py",
                ):
                    blob = subprocess.check_output(
                        ["git", "-C", str(src), "show", f"HEAD:{clean_rel}"]
                    )
                    dp = upstream_dst / clean_rel
                    dp.parent.mkdir(parents=True, exist_ok=True)
                    dp.write_bytes(blob)
            else:
                def _ignore(_d: str, names: list[str]) -> set[str]:
                    return {n for n in names if n in (".git", ".venv", "camera_private", "__pycache__")}
                shutil.copytree(src, upstream_dst, ignore=_ignore, dirs_exist_ok=True)
        elif clone_upstream or not upstream_dst.exists():
            if not shutil.which("git"):
                raise SystemExit(
                    "Git is required to clone upstream ArcaneLantern/a7cii-open-gate-test.\n"
                    "Install git or clone manually and pass --upstream-dir <path>."
                )
            print(f"[upstream] Cloning {UPSTREAM_REPO_URL} -> {upstream_dst} ...")
            subprocess.run(["git", "-c", "core.longpaths=true", "clone", UPSTREAM_REPO_URL, str(upstream_dst)], check=True)
            print(f"[upstream] Checking out verified commit {UPSTREAM_COMMIT[:12]} ...")
            subprocess.run(["git", "-c", "core.longpaths=true", "-C", str(upstream_dst), "checkout", UPSTREAM_COMMIT], check=True)
        else:
            raise SystemExit(
                f"Upstream transport repo missing or incomplete at {upstream_dst}.\n"
                f"Re-run with --clone-upstream (or --upstream-dir <path/to/a7cii-open-gate-test>)."
            )

    ct6 = upstream_dst / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    helper = ct6 / "helper"

    # Patch 1: Batched L16/L17 DMA + reverse put-back on readcheck.c
    rc_patch = PATCHES_DIR / "upstream_readcheck_batch_l16.patch"
    if rc_patch.is_file():
        st1 = _apply_unified_diff_pure_python(helper / "readcheck.c", rc_patch, "L16_CHUNK")
        print(f"[upstream] helper/readcheck.c batched-L16 DMA patch: {st1}")
    else:
        print(f"[upstream] WARNING: {rc_patch} not found; leaving readcheck.c untouched.")

    # Patch 2: 3-line Level 36/37/38 regex fix on ct6_level1_run.py
    st2 = _apply_ct6_regex_patch(ct6 / "ct6_level1_run.py")
    print(f"[upstream] ct6_level1_run.py L36/37/38 parser patch: {st2}")

    # Copy clean-room readcheck_avdec_og_v2.c into helper/
    avdec_rc = SRC_DIR / "readcheck_avdec_og_v2.c"
    if avdec_rc.is_file():
        dst_avdec = helper / "readcheck_avdec_og_v2.c"
        if not dst_avdec.is_file() or dst_avdec.read_bytes() != avdec_rc.read_bytes():
            shutil.copy2(avdec_rc, dst_avdec)
            print("[upstream] Installed clean-room helper/readcheck_avdec_og_v2.c")

    return upstream_dst


# ---------------------------------------------------------------------------
# Sony Ver. 2.01 BODYDATA.DAT Verification & Unpacking via fwtool.py (a7iv)
# ---------------------------------------------------------------------------
def verify_unpacked_dir(unpacked_dir: Path) -> list[str]:
    missing = []
    for rel in REQUIRED_FIRMWARE_FILES:
        if not (unpacked_dir / rel).is_file():
            missing.append(rel)
    return missing


def unpack_bodydata(
    bodydata_path: Path,
    out_dir: Path,
    py_exe: Path,
    fwtool_dir: Path | None = None,
) -> Path:
    if not bodydata_path.is_file():
        raise SystemExit(f"BODYDATA.DAT not found: {bodydata_path}")

    sz = bodydata_path.stat().st_size
    if sz != BODYDATA_SIZE:
        raise SystemExit(
            f"BODYDATA.DAT size mismatch: got {sz:,} B, expected {BODYDATA_SIZE:,} B.\n"
            "Project a7C II strictly targets official Sony ILCE-7CM2 firmware Ver. 2.01."
        )

    print(f"[firmware] Verifying SHA-256 of {bodydata_path.name} ({sz:,} B) ...")
    h = hashlib.sha256()
    with bodydata_path.open("rb") as fh:
        while True:
            chunk = fh.read(4 * 1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    digest = h.hexdigest().lower()
    if digest != BODYDATA_SHA256:
        raise SystemExit(
            f"BODYDATA.DAT SHA-256 mismatch!\n"
            f"  Got:      {digest}\n"
            f"  Expected: {BODYDATA_SHA256} (official Sony ILCE-7CM2 Ver. 2.01)\n"
            "Refusing to unpack an unverified firmware image."
        )
    print(f"[firmware] Verified official Sony ILCE-7CM2 Ver. 2.01 SHA-256: {digest[:16]}...")

    if not verify_unpacked_dir(out_dir):
        print(f"[firmware] Already unpacked at {out_dir}")
        return out_dir

    # Locate or clone upstream fwtool.py (a7iv branch) and enforce pinned FWTOOL_COMMIT
    managed_fwtool_dir = (fwtool_dir is None)
    if fwtool_dir is None:
        fwtool_dir = REPO_ROOT / ".fwtool_a7iv"
    fw_script = fwtool_dir / "fwtool.py"
    if not fw_script.is_file():
        if not shutil.which("git"):
            raise SystemExit(
                "Git is required to fetch upstream fwtool.py (a7iv branch).\n"
                f"Clone {FWTOOL_REPO_URL} (branch {FWTOOL_BRANCH}) manually and pass --fwtool-dir <path>."
            )
        print(f"[firmware] Cloning {FWTOOL_REPO_URL} (branch {FWTOOL_BRANCH}) -> {fwtool_dir} ...")
        subprocess.run(
            ["git", "clone", "--branch", FWTOOL_BRANCH, "--single-branch", FWTOOL_REPO_URL, str(fwtool_dir)],
            check=True,
        )
        subprocess.run(["git", "-C", str(fwtool_dir), "checkout", FWTOOL_COMMIT], check=True)

    if (fwtool_dir / ".git").exists() or managed_fwtool_dir:
        if not shutil.which("git") or not (fwtool_dir / ".git").exists():
            raise SystemExit(
                f"Refusing to execute unverified fwtool.py in {fwtool_dir} (missing git metadata to verify commit {FWTOOL_COMMIT}).\n"
                f"Delete {fwtool_dir} to re-clone pinned commit {FWTOOL_COMMIT[:12]}, or pass a verified --fwtool-dir checkout."
            )
        head_proc = subprocess.run(
            ["git", "-C", str(fwtool_dir), "rev-parse", "HEAD"],
            capture_output=True,
            text=True,
            check=False,
        )
        actual_head = head_proc.stdout.strip().lower()
        if head_proc.returncode != 0 or actual_head != FWTOOL_COMMIT.lower():
            raise SystemExit(
                f"fwtool.py checkout commit mismatch in {fwtool_dir}!\n"
                f"  Got:      {actual_head or '(unknown)'}\n"
                f"  Expected: {FWTOOL_COMMIT}\n"
                f"Run: git -C \"{fwtool_dir}\" checkout {FWTOOL_COMMIT}  (or delete {fwtool_dir} to re-clone cleanly)."
            )

    mods = _check_py_mods(py_exe)
    if not mods.get("Cryptodome") or not mods.get("yaml"):
        raise SystemExit(
            f"fwtool.py requires pycryptodomex and pyyaml in {py_exe}.\n"
            f"Run: {py_exe} -m pip install pycryptodomex pyyaml\n"
            f"Or:  {_py_cmd_hint()} -B tools/setup_workspace.py --install-deps"
        )

    out_dir.mkdir(parents=True, exist_ok=True)
    print(f"[firmware] Unpacking Ver. 2.01 BODYDATA.DAT -> {out_dir} (this takes ~1-3 minutes, ~3.9 GB) ...")
    r = subprocess.run(
        [str(py_exe), "-B", str(fw_script), "unpack", "-f", str(bodydata_path), "-o", str(out_dir)],
        cwd=str(fwtool_dir),
    )
    if r.returncode != 0:
        raise SystemExit(f"fwtool.py unpack failed with exit code {r.returncode}.")

    missing = verify_unpacked_dir(out_dir)
    if missing:
        raise SystemExit(
            f"Firmware unpack finished at {out_dir} but expected files are missing:\n  "
            + "\n  ".join(missing)
        )
    print(f"[firmware] Verified all {len(REQUIRED_FIRMWARE_FILES)} required Ver. 2.01 firmware binaries!")
    return out_dir


# ---------------------------------------------------------------------------
# ELF Verification & Local Build Orchestration
# ---------------------------------------------------------------------------
def verify_so_elf(so_path: Path) -> dict[str, Any]:
    raw = so_path.read_bytes()
    size = len(raw)
    if size > MAX_SO_SIZE:
        raise AssertionError(f"{so_path.name}: size {size} B exceeds {MAX_SO_SIZE} B limit!")
    if raw[:4] != b"\x7fELF" or raw[4] != 2 or raw[5] != 1:
        raise AssertionError(f"{so_path.name}: not a valid 64-bit little-endian ELF!")
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    if e_type != 3 or e_machine != 183:
        raise AssertionError(f"{so_path.name}: expected ET_DYN(3)/EM_AARCH64(183), got ({e_type}, {e_machine})")
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)

    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
            break
    if dyn_off == 0:
        raise AssertionError(f"{so_path.name}: missing PT_DYNAMIC!")

    shstr_off = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)[0]
    dynstr_off = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, _, sh_off, _ = struct.unpack_from("<IIQQQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".dynstr":
            dynstr_off = sh_off
            break

    soname = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname = raw[dynstr_off + val : raw.index(b"\x00", dynstr_off + val)].decode("ascii", "ignore")
            break
    if soname != "libJit.so":
        raise AssertionError(f"{so_path.name}: DT_SONAME={soname!r} != 'libJit.so'!")
    if (b"LICENSE_" + b"TYPE_") in raw:
        raise AssertionError(f"{so_path.name}: forbidden commercial license token detected!")

    return {
        "size": size,
        "soname": soname,
        "sha256": hashlib.sha256(raw).hexdigest(),
    }


def _ensure_l16_design_jsons(expected_designs: set[str], helper_dir: Path, designs_dir: Path) -> None:
    """Ensure every built L16/L17 design has a modding/designs/<design>.json with 'sites' for ct6_level1_run selftest."""
    designs_dir.mkdir(parents=True, exist_ok=True)
    row_re = re.compile(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}")
    for design in sorted(expected_designs):
        hp = helper_dir / f"expected_words_{design}.h"
        if not hp.is_file():
            continue
        jp = designs_dir / f"{design}.json"
        if jp.is_file():
            try:
                if "sites" in json.loads(jp.read_text(encoding="utf-8")):
                    continue
            except Exception:
                pass
        txt = hp.read_text(encoding="utf-8", errors="ignore")
        m = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
        if not m:
            continue
        sites = []
        for addr_s, old_s, new_s in row_re.findall(m.group(1)):
            ob = bytes(int(x.strip(), 0) for x in old_s.split(",") if x.strip())
            nb = bytes(int(x.strip(), 0) for x in new_s.split(",") if x.strip())
            sites.append({"ram_address": addr_s.lower(), "old": ob.hex(), "new": nb.hex()})
        doc = {
            "design": design,
            "kind": "ram_words",
            "generated_by": "setup_workspace.py",
            "sites": sites,
        }
        jp.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8", newline="\n")


def _harvest_builder_outputs(
    work_subdir: Path,
    helper_dir: Path,
    helper_c2_dir: Path,
    designs_dir: Path,
) -> list[Path]:
    """Copy produced .so, expected_*.h, *.json, and og_menu_pool_*.h into upstream runtime dirs."""
    installed_so: list[Path] = []
    if not work_subdir.is_dir():
        return installed_so
    helper_dir.mkdir(parents=True, exist_ok=True)
    helper_c2_dir.mkdir(parents=True, exist_ok=True)
    designs_dir.mkdir(parents=True, exist_ok=True)

    for p in sorted(work_subdir.rglob("*")):
        if not p.is_file():
            continue
        nm = p.name
        if nm.startswith("libJit_c2_level") and nm.endswith(".so"):
            dst = helper_c2_dir / nm
            if not dst.is_file() or dst.read_bytes() != p.read_bytes():
                shutil.copy2(p, dst)
            installed_so.append(dst)
        elif nm == "libJit_mlut_usb_template.so":
            dst = helper_c2_dir / nm
            if not dst.is_file() or dst.read_bytes() != p.read_bytes():
                shutil.copy2(p, dst)
        elif (nm.startswith("expected_") or nm.startswith("og_menu_pool_")) and nm.endswith(".h"):
            dst = helper_dir / nm
            if not dst.is_file() or dst.read_bytes() != p.read_bytes():
                shutil.copy2(p, dst)
            if nm.startswith("expected_pb_"):
                pp_dir = helper_dir.parent / "helper_pp"
                pp_dir.mkdir(parents=True, exist_ok=True)
                dst_pp = pp_dir / nm
                if not dst_pp.is_file() or dst_pp.read_bytes() != p.read_bytes():
                    shutil.copy2(p, dst_pp)
        elif nm.endswith(".json") and ("_c2_v" in nm):
            dst = designs_dir / nm
            if not dst.is_file() or dst.read_bytes() != p.read_bytes():
                shutil.copy2(p, dst)
    return installed_so


def _run_one_builder(
    builder_name: str,
    py_exe: Path,
    env: dict[str, str],
    work_root: Path,
    helper_dir: Path,
    helper_c2_dir: Path,
    designs_dir: Path,
    verbose: bool = False,
) -> tuple[str, bool, float, str]:
    t0 = time.monotonic()
    bpath = BUILDERS_DIR / builder_name
    if not bpath.is_file():
        return builder_name, False, 0.0, f"Missing builder script: {bpath}"

    # Isolate per-builder Zig local cache so parallel --jobs > 1 builds never race on macOS/Windows
    b_env = dict(env)
    zig_local = work_root / "_zig_local_cache" / bpath.stem
    zig_local.mkdir(parents=True, exist_ok=True)
    b_env["ZIG_LOCAL_CACHE_DIR"] = str(zig_local)
    cmd = [str(py_exe), "-B", str(bpath)]
    r = subprocess.run(cmd, cwd=str(BUILDERS_DIR), env=b_env, capture_output=True, text=True)
    dt = time.monotonic() - t0
    if r.returncode != 0:
        msg = (r.stdout[-1500:] + "\n" + r.stderr[-1500:]).strip()
        return builder_name, False, dt, msg

    work_sub = work_root / bpath.stem
    _harvest_builder_outputs(work_sub, helper_dir, helper_c2_dir, designs_dir)
    if verbose and r.stdout.strip():
        tail = "\n".join(r.stdout.strip().splitlines()[-4:])
        return builder_name, True, dt, tail
    return builder_name, True, dt, ""


def build_profile(
    profile: str,
    upstream_dir: Path,
    unpacked_dir: Path,
    py_exe: Path,
    jobs: int = 1,
    skip_host_tests: bool = False,
    verbose: bool = False,
) -> dict[str, Any]:
    selected_set = set(PROFILES[profile])
    stage_buckets: dict[int, list[tuple[str, list[str]]]] = {0: [], 1: [], 2: [], 3: [], 4: []}
    expected_designs: set[str] = set()
    for stage, bname, designs in BUILDER_SPECS:
        if bname in selected_set:
            stage_buckets[stage].append((bname, designs))
            expected_designs.update(designs)

    ct6_dir = upstream_dir / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    helper_dir = ct6_dir / "helper"
    helper_c2_dir = ct6_dir / "helper_c2"
    designs_dir = upstream_dir / "windows" / "tools" / "modding" / "designs"
    work_root = REPO_ROOT / ".build_work"
    work_root.mkdir(parents=True, exist_ok=True)

    env = os.environ.copy()
    env.update({
        "PYTHONDONTWRITEBYTECODE": "1",
        "A7CII_MOD_ROOT": str(REPO_ROOT),
        "A7CII_UNPACKED_DIR": str(unpacked_dir),
        "A7CII_UPSTREAM_DIR": str(upstream_dir),
        "A7CII_HELPER_DIR": str(helper_dir),
        "A7CII_OUT_C2": str(helper_c2_dir),
        "A7CII_DESIGNS_DIR": str(designs_dir),
        "A7CII_WORK_DIR": str(work_root),
        "A7CII_PYTHON": str(py_exe),
        "A7CII_SKIP_QEMU": "1",
        "A7CII_SKIP_BUILDER_SELFTEST": "1",
        "A7CII_SKIP_HOST_TESTS": "1" if skip_host_tests else "0",
    })
    if not env.get("ZIG_GLOBAL_CACHE_DIR"):
        zig_global = work_root / "_zig_global_cache"
        zig_global.mkdir(parents=True, exist_ok=True)
        env["ZIG_GLOBAL_CACHE_DIR"] = str(zig_global)

    total_builders = sum(len(v) for v in stage_buckets.values())
    print(_hr("="))
    print(f"Building profile '{profile}': {total_builders} builders ({len(expected_designs)} designs)")
    print(f"  Host:     {platform.system()} {platform.machine()} · Python {platform.python_version()}")
    print(f"  Python:   {py_exe} (ziglang {_zig_version(py_exe)})")
    print(f"  Firmware: {unpacked_dir}")
    print(f"  Upstream: {upstream_dir}")
    print(_hr("="))

    # Pre-generate cp_stock880_lzss.h once before parallel stages so workers never race
    if (BUILDERS_DIR / "_paths.py").is_file():
        subprocess.run(
            [str(py_exe), "-B", "-c", "import sys; sys.path.insert(0, sys.argv[1]); import _paths; _paths.ensure_cp_stock880_lzss()", str(BUILDERS_DIR)],
            env=env,
            check=True,
        )

    done = 0
    failures: list[tuple[str, str]] = []
    t_all = time.monotonic()

    for stage in (0, 1, 2, 3, 4):
        items = stage_buckets[stage]
        if not items:
            continue
        stage_jobs = max(1, jobs) if stage == 1 else 1
        print(f"\n--- Stage {stage} ({len(items)} builders, jobs={stage_jobs}) ---")
        if stage_jobs == 1:
            for bname, _designs in items:
                done += 1
                name, ok, dt, msg = _run_one_builder(
                    bname, py_exe, env, work_root, helper_dir, helper_c2_dir, designs_dir, verbose
                )
                status = "PASS" if ok else "FAIL"
                print(f"  [{done:2d}/{total_builders:2d}] {status} {name:36s} ({dt:5.1f}s)")
                if not ok:
                    failures.append((name, msg))
                    print(f"    ERROR:\n{msg}")
                elif verbose and msg:
                    for ln in msg.splitlines():
                        print(f"    | {ln}")
        else:
            with ThreadPoolExecutor(max_workers=stage_jobs) as pool:
                futs = {
                    pool.submit(
                        _run_one_builder,
                        bname, py_exe, env, work_root, helper_dir, helper_c2_dir, designs_dir, verbose,
                    ): bname
                    for bname, _ in items
                }
                for fut in as_completed(futs):
                    done += 1
                    name, ok, dt, msg = fut.result()
                    status = "PASS" if ok else "FAIL"
                    print(f"  [{done:2d}/{total_builders:2d}] {status} {name:36s} ({dt:5.1f}s)")
                    if not ok:
                        failures.append((name, msg))
                        print(f"    ERROR:\n{msg}")
        if failures:
            break

    if failures:
        raise SystemExit(
            f"\nBUILD FAILED: {len(failures)} builder(s) failed ({', '.join(n for n, _ in failures)})."
        )

    _ensure_l16_design_jsons(expected_designs, helper_dir, designs_dir)

    # Audit every expected (level, design) .so & write local_pins.json
    custom_pins = _load_custom_pins()
    manifest_entries: dict[str, dict[str, Any]] = {}
    missing_so: list[str] = []
    exact_matches = 0
    local_diffs = 0

    for (lv, design), pinned_sha in sorted(custom_pins.items()):
        if design not in expected_designs:
            continue
        so_name = f"libJit_c2_level{lv}_{design}.so"
        so_path = helper_c2_dir / so_name
        if not so_path.is_file():
            missing_so.append(so_name)
            continue
        info = verify_so_elf(so_path)
        exact = (info["sha256"] == pinned_sha.lower())
        if exact:
            exact_matches += 1
        else:
            local_diffs += 1
        manifest_entries[f"{lv}:{design}"] = {
            "level": lv,
            "design": design,
            "file": so_name,
            "size": info["size"],
            "soname": info["soname"],
            "sha256": info["sha256"],
            "pinned_sha256": pinned_sha.lower(),
            "matches_upstream_pin": exact,
        }

    if missing_so:
        raise SystemExit(
            f"\nVERIFICATION FAILED: {len(missing_so)} expected .so file(s) were not produced:\n  "
            + "\n  ".join(missing_so)
        )

    # Merge with any previously built entries in local_pins.json
    local_pins_path = helper_c2_dir / "local_pins.json"
    existing_pins: dict[str, Any] = {}
    if local_pins_path.is_file():
        try:
            existing_pins = json.loads(local_pins_path.read_text(encoding="utf-8")).get("pins", {})
        except Exception:
            existing_pins = {}
    existing_pins.update(manifest_entries)

    manifest = {
        "schema_version": 1,
        "target_model": "ILCE-7CM2",
        "target_firmware": "2.01",
        "zig_version": _zig_version(py_exe),
        "platform": platform.platform(),
        "profile_last_built": profile,
        "built_at_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "pins": existing_pins,
    }
    local_pins_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    elapsed = time.monotonic() - t_all
    print("\n" + _hr("="))
    print(f"BUILD COMPLETE ({profile}) in {elapsed:.1f}s")
    print(f"  Verified .so helpers : {len(manifest_entries)} (all <= {MAX_SO_SIZE:,} B, DT_SONAME=libJit.so, valid AArch64 ELF)")
    print(f"  Bit-exact pin matches: {exact_matches}/{len(manifest_entries)}")
    if local_diffs:
        print(f"  Local-compiler builds: {local_diffs} (verified ELF/SONAME/size; recorded in local_pins.json)")
    print(f"  Manifest written     : {local_pins_path}")
    print(_hr("="))

    py_hint = _py_cmd_hint(py_exe)
    if profile == "shutter-only":
        next_cmd = f"{py_hint} -B tools/apply_a7cii_suite.py --mode shutter-only --selftest"
    elif profile == "menus-only":
        next_cmd = f"{py_hint} -B tools/apply_a7cii_suite.py --mode menus-only --selftest"
    else:
        next_cmd = f"{py_hint} -B tools/apply_a7cii_suite.py --mode multi --lab-ff60p-2f --selftest"
    print(f"\nNext step (offline simulated-camera selftest, zero USB traffic):\n  {next_cmd}\n")
    return manifest


# ---------------------------------------------------------------------------
# Workspace Doctor (--check)
# ---------------------------------------------------------------------------
def run_check(profile: str, upstream_dir: Path, unpacked_dir: Path, py_exe: Path) -> int:
    print(_hr("="))
    print(f"Project a7C II Workspace Diagnostics (--profile {profile})")
    print(_hr("="))
    py_hint = _py_cmd_hint()
    all_ok = True
    next_actions: list[str] = []

    # 1. Python version & packages
    py_ok = sys.version_info >= (3, 10)
    print(f"  [{'OK' if py_ok else 'FAIL'}] Python version : {platform.python_version()} on {platform.system()} {platform.machine()} (requires >= 3.10)")
    mods = _check_py_mods(py_exe)
    build_deps_ok = mods.get("ziglang", False) and mods.get("capstone", False)
    usb_deps_ok = mods.get("usb", False) and mods.get("Cryptodome", False)
    fw_deps_ok = mods.get("Cryptodome", False) and mods.get("yaml", False)
    mac_usb_ok = mods.get("libusb_package", True) if sys.platform == "darwin" else True
    zig_ver = _zig_version(py_exe) if mods.get('ziglang') else 'missing'
    print(f"  [{'OK' if build_deps_ok else 'MISS'}] Build deps     : ziglang={zig_ver} capstone={mods.get('capstone')} (in {py_exe})")
    print(f"  [{'OK' if (usb_deps_ok and mac_usb_ok) else 'MISS'}] USB/fw deps    : pyusb={mods.get('usb')} pycryptodomex={mods.get('Cryptodome')} pyyaml={mods.get('yaml')}"
          + (f" libusb_package={mods.get('libusb_package')}" if sys.platform == "darwin" else ""))
    if not (build_deps_ok and usb_deps_ok and fw_deps_ok and mac_usb_ok):
        all_ok = False
        next_actions.append(f"{py_hint} -B tools/setup_workspace.py --install-deps")

    # 2. Upstream transport repo
    ct6 = upstream_dir / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    has_upstream = (ct6 / "one_session.py").is_file() and (ct6 / "c2_level_run.py").is_file()
    rc_patched = (ct6 / "helper" / "readcheck.c").is_file() and "L16_CHUNK" in (ct6 / "helper" / "readcheck.c").read_text(encoding="utf-8", errors="ignore")
    avdec_present = (ct6 / "helper" / "readcheck_avdec_og_v2.c").is_file()
    print(f"  [{'OK' if has_upstream else 'MISS'}] Upstream repo  : {upstream_dir}")
    if has_upstream:
        print(f"  [{'OK' if (rc_patched and avdec_present) else 'WARN'}] Runtime patches: readcheck_batch_l16={rc_patched} avdec_helper={avdec_present}")
    else:
        all_ok = False

    # 3. Unpacked Ver. 2.01 firmware
    missing_fw = verify_unpacked_dir(unpacked_dir)
    fw_ok = len(missing_fw) == 0
    print(f"  [{'OK' if fw_ok else 'MISS'}] Ver. 2.01 FW   : {unpacked_dir} ({len(REQUIRED_FIRMWARE_FILES) - len(missing_fw)}/{len(REQUIRED_FIRMWARE_FILES)} binaries)")
    if not fw_ok:
        all_ok = False

    # 3b. Optional Linux/AArch64 QEMU test environment status (informational — never blocks offline builds)
    if os.name == "nt":
        has_wsl = shutil.which("wsl") is not None
        qbench = REPO_ROOT.parent / "qemu-bench"
        has_l1 = (qbench / "layer1_qemu_harness.py").is_file() and (qbench / "wsl-tools" / "qemu-aarch64-static").is_file()
        q_status = "OK" if (has_wsl and has_l1) else "INFO"
        q_msg = (
            "WSL2 + qemu-aarch64-static detected (full Layer-1 QEMU tests available)"
            if (has_wsl and has_l1)
            else "optional WSL2/QEMU bench not installed (builders run native host C tests + Capstone/ELF audits)"
        )
    elif sys.platform == "darwin":
        runtimes = [rt for rt in ("orbstack", "colima", "docker", "lima") if shutil.which(rt)]
        rt_note = f"optional Linux container runtime found: {', '.join(runtimes)}" if runtimes else "no Linux container runtime needed"
        q_status = "INFO"
        q_msg = f"macOS host — native host C tests + Capstone/ELF audits run locally; WSL2-only QEMU steps auto-skip ({rt_note})"
    else:
        has_q = shutil.which("qemu-aarch64-static") or shutil.which("qemu-aarch64")
        q_status = "OK" if has_q else "INFO"
        q_msg = f"Linux host — qemu-aarch64={'found (' + str(has_q) + ')' if has_q else 'not installed (optional; native host C tests + Capstone/ELF audits run locally)'}"
    print(f"  [{q_status}] QEMU/Linux env : {q_msg}")

    # 4. Compiled .so helpers for selected profile
    custom_pins = _load_custom_pins()
    selected_builders = set(PROFILES[profile])
    profile_designs = {d for _, b, ds in BUILDER_SPECS if b in selected_builders for d in ds}
    needed_pairs = [(lv, d) for (lv, d) in sorted(custom_pins) if d in profile_designs]
    helper_c2 = ct6 / "helper_c2"
    present = 0
    exact = 0
    missing_sos: list[str] = []
    for lv, d in needed_pairs:
        nm = f"libJit_c2_level{lv}_{d}.so"
        p = helper_c2 / nm
        if p.is_file():
            present += 1
            if hashlib.sha256(p.read_bytes()).hexdigest() == custom_pins[(lv, d)].lower():
                exact += 1
        else:
            missing_sos.append(nm)

    sos_ok = (len(missing_sos) == 0 and len(needed_pairs) > 0)
    print(f"  [{'OK' if sos_ok else 'MISS'}] Local .so pool : {present}/{len(needed_pairs)} built ({exact} bit-exact pin matches) for --profile {profile}")
    if not sos_ok:
        all_ok = False

    print(_hr("-"))
    if all_ok and rc_patched and avdec_present:
        print("STATUS: READY! Every prerequisite and compiled helper for this profile is in place.")
        run_py = _py_cmd_hint(py_exe)
        flag = "--mode shutter-only" if profile == "shutter-only" else ("--mode menus-only" if profile == "menus-only" else "--mode multi --lab-ff60p-2f")
        print(f"\nRun offline simulated-camera selftest next (zero USB traffic):\n  {run_py} -B tools/apply_a7cii_suite.py {flag} --selftest")
        if sys.platform == "darwin":
            print(f"\nLaunch Studio Hub Web UI on macOS:\n  {run_py} -B apps/studio_hub/launcher.py --browser")
            print("  (If using a downloaded .app bundle, clear Gatekeeper quarantine first: xattr -cr Project-a7CII-Studio-Hub.app)")
        return 0

    print("STATUS: SETUP REQUIRED (clean-room repo does not bundle Sony firmware or compiled .so blobs).")
    print("\nRecommended next command(s):")
    for cmd in next_actions:
        print(f"  {cmd}")
    if not fw_ok:
        print(f"  {py_hint} -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT --profile {profile}")
    else:
        print(f"  {py_hint} -B tools/setup_workspace.py --unpacked-dir \"{unpacked_dir}\" --profile {profile}")
    return 1


# ---------------------------------------------------------------------------
# CLI Entry Point
# ---------------------------------------------------------------------------
def build_arg_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument(
        "--profile",
        choices=tuple(PROFILES.keys()),
        default="flagship",
        help="Which module profile to check or build locally (default: flagship = 59-step NTSC 2F + PAL + Wake-Heal + Pro Audio + Vitals + Cine FIZ + Session Snapshot + HW Control + Vertical/NTSC + Imola Master + BT Mic).",
    )
    ap.add_argument(
        "--check",
        action="store_true",
        help="Diagnose missing Python deps, upstream transport repo, unpacked Ver. 2.01 firmware, and compiled .so helpers.",
    )
    ap.add_argument(
        "--install-deps",
        action="store_true",
        help="Install required Python packages (ziglang, capstone, pyusb, pycryptodomex, pyyaml) into .venv or active venv.",
    )
    ap.add_argument(
        "--bodydata",
        default=None,
        help="Path to your official Sony ILCE-7CM2 Ver. 2.01 BODYDATA.DAT (verifies SHA-256 and unpacks locally via fwtool.py).",
    )
    ap.add_argument(
        "--unpacked-dir",
        default=None,
        help="Path to an already-unpacked Ver. 2.01 firmware directory (alternative to --bodydata).",
    )
    ap.add_argument(
        "--fwtool-dir",
        default=None,
        help="Optional local checkout of DavidBuchanan314/fwtool.py (a7iv branch) for offline --bodydata unpacking.",
    )
    ap.add_argument(
        "--clone-upstream",
        action="store_true",
        help=f"Explicitly clone pinned upstream ArcaneLantern/a7cii-open-gate-test @ {UPSTREAM_COMMIT[:12]}.",
    )
    ap.add_argument(
        "--upstream-dir",
        default=None,
        help="Path to an existing local checkout of ArcaneLantern/a7cii-open-gate-test (copies clean runtime into workspace).",
    )
    ap.add_argument(
        "--upstream-only",
        action="store_true",
        help="Bootstrap and patch upstream transport repo only without compiling .so helpers.",
    )
    ap.add_argument(
        "--python",
        dest="build_python",
        default=None,
        help="Explicit Python interpreter containing ziglang & capstone.",
    )
    ap.add_argument(
        "--jobs",
        type=int,
        default=1,
        help="Parallel worker count for Stage 1 independent builders (default: 1).",
    )
    ap.add_argument(
        "--skip-host-tests",
        action="store_true",
        help="Skip compiling/running C host unit tests during local build (still runs full Capstone & ELF audits).",
    )
    ap.add_argument(
        "--verbose",
        action="store_true",
        help="Print summary output from each builder.",
    )
    return ap


def main(argv: list[str] | None = None) -> int:
    ap = build_arg_parser()
    args = ap.parse_args(argv)

    if sys.version_info < (3, 10):
        print(f"ERROR: Python 3.10+ is required (found {platform.python_version()}).", file=sys.stderr)
        return 2

    py_exe = _resolve_build_python(args.build_python)
    upstream_target = (REPO_ROOT / "a7cii-open-gate-test").resolve()
    upstream_dir = _resolve_upstream_dir(args.upstream_dir if args.check else None)
    unpacked_dir = _resolve_unpacked_dir(args.unpacked_dir)

    if args.install_deps:
        py_exe = install_dependencies()
        if not (args.bodydata or args.unpacked_dir or args.clone_upstream or args.upstream_dir or args.check):
            return 0

    if args.check:
        return run_check(args.profile, upstream_dir, unpacked_dir, py_exe)

    # Ensure upstream transport repo is bootstrapped into <repo>/a7cii-open-gate-test (or existing valid upstream)
    src_up = Path(args.upstream_dir).expanduser().resolve() if args.upstream_dir else None
    if src_up is not None and src_up == upstream_target:
        upstream_ready = prepare_upstream(upstream_target, source_dir=None, clone_upstream=False)
    elif (upstream_target / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "one_session.py").is_file():
        upstream_ready = prepare_upstream(upstream_target, source_dir=None, clone_upstream=False)
    else:
        upstream_ready = prepare_upstream(
            upstream_target,
            source_dir=src_up,
            clone_upstream=args.clone_upstream or (src_up is None),
        )

    if args.upstream_only:
        print(f"\nUpstream transport repo ready at: {upstream_ready}")
        return 0

    # Ensure unpacked Ver. 2.01 firmware is available
    if args.bodydata:
        fw_dir = Path(args.fwtool_dir).expanduser().resolve() if args.fwtool_dir else None
        unpacked_dir = unpack_bodydata(
            Path(args.bodydata).expanduser().resolve(),
            REPO_ROOT / "unpacked_201",
            py_exe,
            fwtool_dir=fw_dir,
        )
    else:
        missing_fw = verify_unpacked_dir(unpacked_dir)
        if missing_fw:
            py_hint = _py_cmd_hint()
            print(_hr("!"))
            print("MISSING UNPACKED SONY VER. 2.01 FIRMWARE")
            print(_hr("!"))
            print(f"Checked: {unpacked_dir}")
            print("Project a7C II does not bundle Sony firmware binaries (clean-room policy).")
            print("Download official Sony ILCE-7CM2 Ver. 2.01 BODYDATA.DAT from Sony Support and run:")
            print(f"  {py_hint} -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT --profile {args.profile}")
            print("Or if you already unpacked Ver. 2.01 elsewhere, pass:")
            print(f"  {py_hint} -B tools/setup_workspace.py --unpacked-dir /path/to/unpacked_201 --profile {args.profile}")
            return 1

    # Verify build dependencies before launching builders
    mods = _check_py_mods(py_exe)
    if not (mods.get("ziglang") and mods.get("capstone")):
        py_hint = _py_cmd_hint()
        print(_hr("!"))
        print("MISSING LOCAL BUILD DEPENDENCIES (ziglang / capstone)")
        print(_hr("!"))
        print(f"Interpreter checked: {py_exe}")
        print(f"  ziglang  : {'OK' if mods.get('ziglang') else 'MISSING'}")
        print(f"  capstone : {'OK' if mods.get('capstone') else 'MISSING'}")
        print("\nInstall them with ONE command:")
        print(f"  {py_hint} -B tools/setup_workspace.py --install-deps")
        print("Or manually:")
        print(f"  {py_exe} -m pip install ziglang capstone pyusb pycryptodomex pyyaml")
        return 1

    build_profile(
        profile=args.profile,
        upstream_dir=upstream_ready,
        unpacked_dir=unpacked_dir,
        py_exe=py_exe,
        jobs=args.jobs,
        skip_host_tests=args.skip_host_tests,
        verbose=args.verbose,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
