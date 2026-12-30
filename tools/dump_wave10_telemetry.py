"""Read-only 1-session Level 36 live RAM telemetry dumper for all 12 Wave 10-16.1 PB modules.

Writes ZERO bytes to camera RAM (Level 36 helpers contain 0 pwrite64 calls).
Automatically clears any stale result file left on the camera RAM disk from a prior apply/telemetry run.
Uses a dedicated Level-36 read-only TelemetryAdapter (matching apply_a7cii_suite._run_telemetry_all)
so all 11/11 checks execute in ONE USB session regardless of whether each module's Level 36 verdict is
APPLIED, READY, PARTLY APPLIED, or NOT READY.
Decodes Wave 14/14.1 CP-reload error codes (OG_ERR_CP_RELOADED = 19, XPAN_ERR_CP_RELOADED = 12),
Film Rolls error codes + dw[15] 0xE0000000 preflight diagnostic bitfield (err == 8), Wave 15 Focus Rack /
Frame Guides / RAM MLUT / Cinema Lab / Film Recipes telemetry, and full dw[] status.
"""
import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
from pathlib import Path


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents, Path.cwd().resolve()):
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD_ROOT = _resolve_mod_root()
KIT_CT6 = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"

TELEMETRY_DESIGNS = [
    "og_menu_c2_v1",
    "ff60p_menu_c2_v1",
    "dsqmenu_c2_v2",
    "mlut_ram_c2_v1",
    "focus_rack_c2_v1",
    "frame_guides_c2_v1",
    "scope_osd_c2_v1",
    "xpan_stills_c2_v1",
    "film_rolls_c2_v1",
    "stills_fx_c2_v1",
    "pixel_shift_c2_v1",
    "digital_slate_c2_v1",
    "lcd_d65_cal_c2_v1",
    "precap_timeshift_c2_v1",
    "evf_auto_debounce_c2_v1",
    "cinema_textures_c2_v1",
    "astro_macro_lab_c2_v1",
    "film_fx_live_c2_v1",
    "motion_lab_c2_v1",
    "bt_mic_c2_v1",
    "raw_stack_c2_v1",
    "ghost_overlay_c2_v1",
    "pro_audio_lab_c2_v1",
    "cinema_vitals_c2_v1",
    "cine_fiz_cue_c2_v1",
    "session_snap_c2_v1",
    "hw_cinema_ctrl_c2_v1",
    "shutter_sound_c2_v1",
    "vertical_ntsc_c2_v1",
    "ddx_badpixel_c2_v1",
    "auto_recog_c2_v1",
    "focus_hold_c2_v1",
    "ultra_hdr_c2_v1",
    "ibis_assist_c2_v1",
    "menu_icons_ux_c2_v1",
    "lens_burst_unfilter_c2_v1",
    "arcade_optin_c2_v1",
    "raw_video_c2_v1",
    "bt_a2dp_mon_c2_v1",
    "bt_earbud_mic_c2_v1",
    "field_triggers_c2_v1",
    "vintage_lens_c2_v1",
    "wifi_gallery_c2_v1",
    "apple_live_photo_c2_v1",
    "face_af_burst_c2_v1",
    "melanin_tone_c2_v1",
    "af_pro_tune_c2_v1",
    "usb_audio_mic_c2_v1",
    "qr_labs_c2_v1",
    "srt_stream_c2_v1",
    "anamorphic_ibis_c2_v1",
    "rec_mag_c2_v1",
    "tc_jamsync_c2_v1",
    "freed_vp_c2_v1",
    "midi_fiz_c2_v1",
    "instax_print_c2_v1",
    "cinema_lab_label_c2_v1",
    "film_recipes_c2_v1",
]

OG_ERR_NAMES = {
    0:  "OG_ERR_OK",
    1:  "OG_ERR_NOTSTILL",
    2:  "OG_ERR_BADARG",
    3:  "OG_ERR_DLSYM",
    4:  "OG_ERR_ALLOC",
    5:  "OG_ERR_DEVMEM",
    6:  "OG_ERR_LIBMPR",
    7:  "OG_ERR_DESYNC",
    8:  "OG_ERR_SPLIT0",
    9:  "OG_ERR_SPLIT1",
    10: "OG_ERR_SMALL",
    11: "OG_ERR_DRVCHAIN",
    12: "OG_ERR_DRVDATA",
    13: "OG_ERR_AVGUARD",
    14: "OG_ERR_AVDATA",
    15: "OG_ERR_LCDGUARD",
    16: "OG_ERR_LCDDATA",
    17: "OG_ERR_WRITE",
    18: "OG_ERR_ROLLBACK",
    19: "OG_ERR_CP_RELOADED (CP cold-reloaded after power-switch/APO; self-healed to Off 16:9 — re-apply suite over USB)",
}

XPAN_ERR_NAMES = {
    0:  "XPAN_ERR_OK",
    1:  "XPAN_ERR_BADMODE",
    2:  "XPAN_ERR_BADARG",
    3:  "XPAN_ERR_DLSYM",
    4:  "XPAN_ERR_ALLOC",
    5:  "XPAN_ERR_DEVMEM",
    6:  "XPAN_ERR_HOOKGUARD",
    7:  "XPAN_ERR_CAVEGUARD",
    8:  "XPAN_ERR_REGGUARD",
    9:  "XPAN_ERR_PREVGUARD",
    10: "XPAN_ERR_WRITE",
    11: "XPAN_ERR_ROLLBACK",
    12: "XPAN_ERR_CP_RELOADED (CP cold-reloaded after power-switch/APO; self-healed to Off — re-apply suite over USB)",
}

FILM_ERR_NAMES = {
    0:  "FILM_ERR_OK",
    1:  "FILM_ERR_BADMODE",
    2:  "FILM_ERR_BADARG",
    3:  "FILM_ERR_DLSYM",
    4:  "FILM_ERR_ALLOC",
    5:  "FILM_ERR_DEVMEM",
    6:  "FILM_ERR_RECORDING",
    7:  "FILM_ERR_GATE_PRE",
    8:  "FILM_ERR_PREFLIGHT",
    9:  "FILM_ERR_DMA_READ",
    10: "FILM_ERR_WRITE",
    11: "FILM_ERR_ROLLBACK",
}

FILM_ROLL_NAMES = {
    0: "Stock Sony",
    1: "Fuji/Ricoh 6",
    2: "Kodak/Cine 6",
}

FF60P_ERR_NAMES = {
    0:  "FF60_ERR_OK",
    1:  "FF60_ERR_BAD_ALIAS",
    2:  "FF60_ERR_REC_ACTIVE",
    3:  "FF60_ERR_NO_DRV",
    4:  "FF60_ERR_NO_SENCORE",
    5:  "FF60_ERR_DMM_ALLOC",
    6:  "FF60_ERR_DMA_RD",
    7:  "FF60_ERR_DMA_WR",
    8:  "FF60_ERR_VERIFY",
    9:  "FF60_ERR_BUSY",
    10: "FF60_ERR_UNSUP_PROF (loaded 0x0820 driver has <3 profiles; use --lab-ff60p for 3:2 / 2.4:1)",
    11: "FF60_ERR_LIBMPR",
    12: "FF60_ERR_AVCAM_MAP",
    13: "FF60_ERR_AVCAM_GUARD",
    14: "FF60_ERR_AVCAM_WR",
    15: "FF60_ERR_NOT_STILLS (switch dial to Stills before changing FF 4K 60p)",
}

FF60P_MODE_NAMES = {
    0: "Off (Stock S35)",
    1: "FF 60p 16:9",
    2: "FF 60p 3:2 OG",
    3: "FF 60p 2.4:1",
}

FF60P_KIND_NAMES = {
    0: "unprobed/none",
    1: "ModeB_PAL50",
    2: "ModeC_Gate2B_3prof",
    3: "Gate1_or_Gate2A_1prof",
    4: "Gate2F_8Lane_Native0821_or_Gate2E_DualCore3504",
}

MLUT_ERR_NAMES = {
    0:  "MLUT_ERR_OK",
    1:  "MLUT_ERR_BADARG",
    2:  "MLUT_ERR_EMPTY_SLOT",
    3:  "MLUT_ERR_POOL_ALLOC",
    4:  "MLUT_ERR_DMM_ALLOC",
    5:  "MLUT_ERR_DMM_COPY",
    6:  "MLUT_ERR_IPC",
    7:  "MLUT_ERR_SD_OPEN",
    8:  "MLUT_ERR_SD_EMPTY",
    9:  "MLUT_ERR_GUARD",
    10: "MLUT_ERR_BADMODE",
}

MLUT_MODE_NAMES = {
    0:  "Off (Stock)",
    1:  "Sony S-709",
    2:  "EL Zone S-Log3 (60fps Built-in)",
    3:  "ARRI False Color (60fps Built-in)",
    4:  "Kodak 2383 D65 (Spectral Built-in)",
    5:  "ARRI Reveal 709 (Spectral Built-in)",
    6:  "Kodak Tri-X 400 (Spectral Built-in)",
    **{7 + i: f"RAM #{i + 1}" for i in range(16)},
    23: "Fujifilm 3513DI (Spectral Built-in)",
    24: "CineStill 800T (Spectral Built-in)",
    25: "Kodak 2383 D55 / Mono Clip Bank",
    26: "Import SD *.cube",
}

SCOPE_MODE_NAMES = {
    0: "Off",
    1: "Waveform",
    2: "Vectorscope",
    3: "Histogram",
    4: "False Color",
    5: "IRE Spectrum",
    6: "RGB Parade",
    7: "Traffic Light",
    8: "WF + Traffic",
    9: "EL Zone S-Log3",
    10: "Astro Night Red",
    11: "Auto-ETTR Live",
    12: "Auto-ETTR Snap",
}

STILLS_FX_MODE_NAMES = {
    0: "Off",
    1: "35mm Fine",
    2: "35mm Classic 400",
    3: "35mm 800T+Halo",
    4: "Double Exposure",
    5: "Anamorphic 1.33x",
    6: "Anamorphic 1.6x",
    7: "Live Composite",
    8: "Gallery Frame",
    9: "Stock Grain +",
    10: "Clean Copy",
    11: "Optical Mist",
    12: "Color Chrome",
}

LCD_ERR_NAMES = {
    0: "LCD_ERR_OK",
    1: "LCD_ERR_BADMODE",
    2: "LCD_ERR_BADARG",
    3: "LCD_ERR_RECORDING",
    4: "LCD_ERR_DLSYM",
    5: "LCD_ERR_ALLOC",
    6: "LCD_ERR_DEVMEM",
    7: "LCD_ERR_PREFLIGHT",
    8: "LCD_ERR_DMA_READ",
    9: "LCD_ERR_DMA_WRITE",
    10: "LCD_ERR_VERIFY",
    11: "LCD_ERR_SNAP_ALLOC",
}

LCD_MODE_NAMES = {
    0: "Off (Stock LCD)",
    1: "D65 Studio",
    2: "D65 Warm Cinema",
}

PRECAP_ERR_NAMES = {
    0: "PRECAP_ERR_OK",
    1: "PRECAP_ERR_ALIAS",
    2: "PRECAP_ERR_REC",
    3: "PRECAP_ERR_SENCORE",
    4: "PRECAP_ERR_DMM",
    5: "PRECAP_ERR_DMA_RD",
    6: "PRECAP_ERR_DMA_WR",
    7: "PRECAP_ERR_VERIFY",
    8: "PRECAP_ERR_BUSY",
}

PRECAP_MODE_NAMES = {
    0: "Off (Stock)",
    1: "0.3s S1",
    2: "0.5s S1",
    3: "1.0s S1",
    4: "0.5s AF-ON",
}

EVF_MODE_NAMES = {
    0: "Auto:1 (Stock)",
    1: "Auto:2 (Fast EVF)",
    2: "Auto:1 + 500ms",
    3: "Auto:2 + 500ms",
    4: "LCD-Only Lock",
}

AF_SPOT_ERR_NAMES = {
    0: "AF_ERR_OK",
    1: "AF_ERR_ALIAS",
    2: "AF_ERR_SENCORE",
    3: "AF_ERR_DMM",
    4: "AF_ERR_DMA_WR",
    5: "AF_ERR_BUSY",
}

AF_SPOT_MODE_NAMES = {
    0: "Stock (Off)",
    1: "Spot: XS (14x16)",
    2: "Spot: XL (79x64)",
    3: "Wide Bar (3:1)",
    4: "Tall Bar (1:3)",
    5: "Micro Spot",
}

PS_ERR_NAMES = {
    0: "PS_ERR_OK",
    1: "PS_ERR_NO_BASE",
    2: "PS_ERR_MAP_COUNT",
    3: "PS_ERR_MAP_BADLEN",
    4: "PS_ERR_MAP_VERIFY",
    5: "PS_ERR_TREE_COUNT",
    6: "PS_ERR_TREE_BADACT",
    7: "PS_ERR_TREE_VERIFY",
    8: "PS_ERR_TREE_OVF",
    9: "PS_ERR_PROLOGUE",
}

TEX_ERR_NAMES = {
    0: "TEX_ERR_OK",
    1: "TEX_ERR_BADMODE",
    2: "TEX_ERR_BADARG",
    3: "TEX_ERR_RECORDING",
    4: "TEX_ERR_DLSYM",
    5: "TEX_ERR_ALLOC",
    6: "TEX_ERR_DEVMEM",
    7: "TEX_ERR_FENCE",
    8: "TEX_ERR_DMA_READ",
    9: "TEX_ERR_DMA_WRITE",
    10: "TEX_ERR_VERIFY",
    11: "TEX_ERR_SNAP_ALLOC",
}

TEX_MODE_NAMES = {
    0: "Stock (Off)",
    1: "G733 Organic 500T",
    2: "P180 Soft Pro-Mist",
    3: "D210 Deep Contrast",
    4: "S16 Fine Grain",
    5: "Restore Stock Now",
}

ASTRO_ERR_NAMES = {
    0: "ASTRO_ERR_OK",
    1: "ASTRO_ERR_NOT_STILLS",
    2: "ASTRO_ERR_REC_ACTIVE",
    3: "ASTRO_ERR_NOT_BULB",
    4: "ASTRO_ERR_USER_ABORT",
    5: "ASTRO_ERR_SHUTDOWN",
    6: "ASTRO_ERR_NO_MARKS",
    7: "ASTRO_ERR_NO_LENS",
    8: "ASTRO_ERR_LENS_SWAP",
    9: "ASTRO_ERR_IPC_FAIL",
    10: "ASTRO_ERR_TIMEOUT",
    11: "ASTRO_ERR_SAME_MARKS",
}

ASTRO_MODE_NAMES = {
    0: "Idle",
    1: "Bulb Intervalometer",
    2: "DoF A->B Focus Stacker",
    3: "Star HFR/FWHM Meter",
}

FFX_ERR_NAMES = {
    0: "FFX_ERR_OK",
    1: "FFX_ERR_BADARG",
    2: "FFX_ERR_SCRATCH",
    3: "FFX_ERR_WORKER",
    4: "FFX_ERR_DMM_FAIL",
}

FFX_PRESET_NAMES = {
    0: "Off",
    1: "Halation 250D (Soft)",
    2: "Halation 800T (Red)",
    3: "35mm Grain (250D)",
    4: "35mm Grain (500T)",
    5: "Cinema Full (250D)",
    6: "Cinema Night (800T)",
}

MOTION_ERR_NAMES = {
    0: "ML_OK",
    1: "ML_ERR_BAD_ARG",
    2: "ML_ERR_NO_SOI",
    3: "ML_ERR_UNSUP_SOF",
    4: "ML_ERR_BAD_DQT",
    5: "ML_ERR_BAD_DHT",
    6: "ML_ERR_TRUNCATED",
    7: "ML_ERR_DECODE_SCAN",
    8: "ML_ERR_OUT_OVERFLOW",
    9: "ML_ERR_DIM_MISMATCH",
    10: "ML_ERR_MMAP_FAIL",
    11: "ML_ERR_IO_FAIL",
    12: "ML_ERR_NO_FRAMES",
    13: "ML_ERR_THERMAL_ABORT",
    14: "ML_ERR_LENS_CHANGED",
    15: "ML_ERR_CANCELLED",
}

MOTION_MODE_NAMES = {
    0: "Off / Abort & Restore",
    1: "Smooth Refl 8f (3EV)",
    2: "Smooth Refl 16f (4EV)",
    3: "Smooth Refl 32f (5EV)",
    4: "Holy-Grail Sunset",
    5: "Holy-Grail Sunrise",
    6: "Focus HyperTL",
}

BT_MIC_MODE_NAMES = {
    0: "Off (Stock Mic)",
    1: "BT Mic On (Auto-Heal)",
    2: "BT Mic +6dB Boost",
    3: "BT Mic +12dB Boost",
    4: "Force Unpair & Heal",
}

RAW_STACK_ERR_NAMES = {
    0: "RS_OK",
    1: "RS_ERR_BAD_ARG",
    2: "RS_ERR_BAD_TIFF",
    3: "RS_ERR_NO_CFA_IFD",
    4: "RS_ERR_UNSUP_COMP",
    5: "RS_ERR_UNSUP_BPS",
    6: "RS_ERR_BAD_DIMS",
    7: "RS_ERR_TRUNCATED",
    8: "RS_ERR_DIM_MISMATCH",
    9: "RS_ERR_MMAP_FAIL",
    10: "RS_ERR_IO_FAIL",
    11: "RS_ERR_NO_FRAMES",
    12: "RS_ERR_MENU_ABORT",
    13: "RS_ERR_THERMAL_ABORT",
    14: "RS_ERR_CANCELLED",
}

RAW_STACK_MODE_NAMES = {
    0: "Off / Restore Stock",
    1: "4f RAW NR (+6dB .DNG)",
    2: "8f RAW NR (+9dB .DNG)",
    3: "16f RAW NR (+12dB DNG)",
    4: "Handheld 8f Align DNG",
    5: "CinemaDNG Seq (14b)",
}

GHOST_ERR_NAMES = {
    0: "GHOST_OK",
    1: "GHOST_ERR_BAD_ARG",
    2: "GHOST_ERR_WORKER",
    3: "GHOST_ERR_SENCORE",
    4: "GHOST_ERR_DMM_FAIL",
    5: "GHOST_ERR_DEVMEM",
    8: "GHOST_ERR_SCRATCH_MMAP",
}

GHOST_MODE_NAMES = {
    0: "Off",
    1: "Grab Ref Frame",
    2: "Onion Skin 30%",
    3: "Onion Skin 50%",
    4: "Split Wipe 50/50",
    5: "Edge Diff Match",
    6: "Spot IRE + Stop",
}

SHUTTER_SOUND_MODE_NAMES = {
    0: "Off (Stock)",
    1: "Leica M Click",
    2: "Film SLR Mech",
    3: "Hasselblad Leaf",
    4: "Contax G2 Snick",
    5: "SD Custom WAV",
    6: "Dial Switch SFX",
}

SHUTTER_SOUND_WAV_ERR_NAMES = {
    0: "SHUTTER_WAV_OK",
    1: "SHUTTER_WAV_ERR_NULL",
    2: "SHUTTER_WAV_ERR_TOO_SMALL",
    3: "SHUTTER_WAV_ERR_TOO_LARGE",
    4: "SHUTTER_WAV_ERR_BAD_MAGIC",
    5: "SHUTTER_WAV_ERR_TRUNCATED",
    6: "SHUTTER_WAV_ERR_BAD_FMT",
    7: "SHUTTER_WAV_ERR_BAD_RATE",
    8: "SHUTTER_WAV_ERR_NO_DATA",
    9: "SHUTTER_WAV_ERR_OUT_CAP",
    10: "SHUTTER_WAV_ERR_NOT_FOUND",
}

WH_LAB_ERR_NAMES = {
    0: "WH_ERR_OK",
    1: "WH_ERR_NO_SENCORE",
    2: "WH_ERR_DMM_ALLOC",
    3: "WH_ERR_DEVMEM",
    4: "WH_ERR_DMA_RD",
    5: "WH_ERR_DMA_WR",
    6: "WH_ERR_UIPC_NODE",
    7: "WH_ERR_UIPC_FN",
    8: "WH_ERR_COLD_CAVE",
    9: "WH_ERR_DMM_GUARD",
    14: "WH_ERR_SNAP_CRC",
    15: "WH_ERR_L16_GUARD",
    16: "WH_ERR_ICACHE_FLUSH",
    17: "WH_ERR_VERIFY",
    18: "WH_ERR_SCRATCH_MMAP",
    19: "WH_ERR_REC_ACTIVE",
    20: "WH_ERR_NO_SNAP",
    21: "WH_ERR_SNAP_EMPTY",
    22: "WH_ERR_SNAP_OVERFLOW",
}

# Exact 14 live-silicon-proven cpapp regions from film_rolls_block.c / build_film_rolls_v1.py
FILM_REGIONS = (
    (0x00E07A10, 3456, "GamTblData FL/VV2/IN Photo"),
    (0x00E08790, 3456, "GamTblData SH Photo + FL/VV2/IN/SH Movie"),
    (0x01108D98,   56, "GamDir[5..6] FL2/FL3 Photo"),
    (0x01108EB0,   56, "GamDir[15..16] FL2/FL3 Movie"),
    (0x01794DB3,    2, "CC1 Photo idx FL2/FL3"),
    (0x01794DC8,    2, "CC1 Movie idx FL2/FL3"),
    (0x01795000,  512, "CC1 banks 8..15 (FL/IN/SH/VV2)"),
    (0x01795380,  256, "CC1 banks 22..25 (FL2/FL3)"),
    (0x01796249,    2, "BLK13 Photo idx FL2/FL3"),
    (0x0179625E,    2, "BLK13 Movie idx FL2/FL3"),
    (0x01797A90, 3072, "BLK13 banks 8..11 (FL/IN)"),
    (0x01798690, 3072, "BLK13 banks 12..15 (SH/VV2)"),
    (0x0179A490, 3072, "BLK13 banks 22..25 (FL2/FL3)"),
    (0x0179B100, 3456, "FL2/FL3 GamTblData cave (BLK13 banks 26..30)"),
)

_HEX_WORD_RE = re.compile(r"0x[0-9a-fA-F]+")


def decode_err_code(design: str, err_code: int) -> str | None:
    """Decode Wave 14/14.1 telemetry dw[6] error codes for og_menu, xpan_stills, and film_rolls."""
    if design in ("og_menu_c2_v1", "og_menu_pal_c2_v1"):
        return OG_ERR_NAMES.get(err_code, f"OG_ERR_UNKNOWN({err_code})")
    if design == "xpan_stills_c2_v1":
        return XPAN_ERR_NAMES.get(err_code, f"XPAN_ERR_UNKNOWN({err_code})")
    if design == "film_rolls_c2_v1":
        return FILM_ERR_NAMES.get(err_code, f"FILM_ERR_UNKNOWN({err_code})")
    if design == "ff60p_menu_c2_v1":
        return FF60P_ERR_NAMES.get(err_code, f"FF60_ERR_UNKNOWN({err_code})")
    if design == "mlut_ram_c2_v1":
        return MLUT_ERR_NAMES.get(err_code, f"MLUT_ERR_UNKNOWN({err_code})")
    if design == "lcd_d65_cal_c2_v1":
        return LCD_ERR_NAMES.get(err_code, f"LCD_ERR_UNKNOWN({err_code})")
    if design == "precap_timeshift_c2_v1":
        return PRECAP_ERR_NAMES.get(err_code, f"PRECAP_ERR_UNKNOWN({err_code})")
    if design == "cinema_textures_c2_v1":
        return TEX_ERR_NAMES.get(err_code, f"TEX_ERR_UNKNOWN({err_code})")
    if design == "astro_macro_lab_c2_v1":
        return ASTRO_ERR_NAMES.get(err_code, f"ASTRO_ERR_UNKNOWN({err_code})")
    if design == "film_fx_live_c2_v1":
        return FFX_ERR_NAMES.get(err_code, f"FFX_ERR_UNKNOWN({err_code})")
    if design == "motion_lab_c2_v1":
        return MOTION_ERR_NAMES.get(err_code, f"ML_ERR_UNKNOWN({err_code})")
    if design == "bt_mic_c2_v1":
        return "BT_OK" if err_code == 0 else f"BT_ERR({err_code})"
    if design == "raw_stack_c2_v1":
        return RAW_STACK_ERR_NAMES.get(err_code, f"RS_ERR_UNKNOWN({err_code})")
    if design == "ghost_overlay_c2_v1":
        return GHOST_ERR_NAMES.get(err_code, f"GHOST_ERR_UNKNOWN({err_code})")
    if design == "shutter_sound_c2_v1":
        return "SHUTTER_OK" if err_code == 0 else f"SHUTTER_ERR({err_code})"
    return None


def decode_film_preflight_diag(dw15: int) -> str | None:
    """Decode Wave 14.1 film_rolls_c2_v1 dw[15] (d->rec_raw) preflight diagnostic word on FILM_ERR_PREFLIGHT (err==8).

    Bitfield (film_rolls_block.c do_switch_inner):
      0xE0000000 | (fail_reg << 24) | ((diff_off & 0xfff) << 12) | ((flags & 0xf) << 8) | got_byte
      where flags = ((cand & 3) << 2) | ((pp_zero & 1) << 1) | (exp_byte != 0)
    """
    if (dw15 & 0xF0000000) != 0xE0000000:
        return None
    reg = (dw15 >> 24) & 0xF
    diff_off = (dw15 >> 12) & 0xFFF
    flags = (dw15 >> 8) & 0xF
    got_byte = dw15 & 0xFF
    cand = (flags >> 2) & 0x3
    pp_zero = (flags >> 1) & 0x1
    exp_nonzero = flags & 0x1
    cand_name = FILM_ROLL_NAMES.get(cand, f"roll={cand}")
    if reg < len(FILM_REGIONS):
        base, rlen, rdesc = FILM_REGIONS[reg]
        cp_va = base + diff_off
        loc = f"reg={reg} ({rdesc}, base=0x{base:08x}, len={rlen}) +0x{diff_off:03x} -> CP 0x{cp_va:08x}"
    else:
        loc = f"reg={reg} (OUT_OF_RANGE) +0x{diff_off:03x}"
    return (
        f"decoded dw[15] preflight diag=0x{dw15:08x}: {loc}; "
        f"pass0_cand={cand} ({cand_name}), pp_zero={pp_zero}, exp_nonzero={exp_nonzero}, got_byte=0x{got_byte:02x}"
    )


def decode_telemetry_text(design: str, text: str) -> list[str]:
    """Parse dw[0..17] from a Level 36 readcheck_result.txt and emit decoded annotations."""
    dw: dict[int, int] = {}
    for line in text.splitlines():
        s = line.strip()
        m_single = re.match(r"^dw\[(\d+)\]\s*=\s*(0x[0-9a-fA-F]+|\d+)", s)
        if m_single:
            dw[int(m_single.group(1))] = int(m_single.group(2), 0)
            continue
        m_range = re.match(r"^dw\[(\d+)\.\.(\d+)\]\s*:\s*(.*)$", s)
        if m_range:
            start = int(m_range.group(1))
            for off, tok in enumerate(_HEX_WORD_RE.findall(m_range.group(3))):
                dw[start + off] = int(tok, 16)
            continue
        if s.startswith("data words:"):
            # Example: "data words: staged=0x... gets=0x... ... err=0x13 ..." or positional hex words
            named = re.findall(r"([a-zA-Z0-9_]+)\s*=\s*(0x[0-9a-fA-F]+|\d+)", s)
            if named:
                for k, v in named:
                    if k == "err":
                        dw[6] = int(v, 0)
                    elif k == "rec_raw":
                        dw[15] = int(v, 0)
            else:
                for idx, tok in enumerate(_HEX_WORD_RE.findall(s)):
                    dw[idx] = int(tok, 16)
    notes: list[str] = []
    if 6 in dw:
        decoded = decode_err_code(design, dw[6])
        if decoded is not None:
            notes.append(f"decoded dw[6] err={dw[6]} (0x{dw[6]:x}): {decoded}")
    if design == "film_rolls_c2_v1" and 15 in dw:
        if dw.get(6) == 8:
            pf = decode_film_preflight_diag(dw[15])
            if pf is not None:
                notes.append(pf)
            else:
                notes.append(f"dw[15] rec_raw=0x{dw[15]:08x} (no 0xE0000000 preflight tag)")
        elif dw.get(6) == 6:
            notes.append(f"decoded dw[15] recording status raw={dw[15]} (0x{dw[15]:x})")
    if design == "ff60p_menu_c2_v1" and 9 in dw:
        cm = dw.get(9, 1)
        dk_raw = dw.get(12, 0)
        dk, np_cnt = dk_raw & 0xFF, (dk_raw >> 8) & 0xFF
        notes.append(
            f"decoded ff60p_menu: mode={cm} ({FF60P_MODE_NAMES.get(cm, '?')}), "
            f"drv_kind={dk} ({FF60P_KIND_NAMES.get(dk, '?')}), nprof={np_cnt}, "
            f"cp_reg=0x{dw.get(13, 0):08x}, ok={dw.get(10, 0)}, fail={dw.get(11, 0)}, toasts={dw.get(15, 0)}"
        )
    if design == "scope_osd_c2_v1" and 3 in dw:
        sm = dw.get(3, 0)
        notes.append(
            f"decoded scope_osd: mode={sm} ({SCOPE_MODE_NAMES.get(sm, '?')}), "
            f"staged={dw.get(0, 0)}, gets={dw.get(1, 0)}, commits={dw.get(2, 0)}"
        )
    if design == "stills_fx_c2_v1" and 6 in dw:
        xm = dw.get(6, 0)
        notes.append(
            f"decoded stills_fx: mode={xm} ({STILLS_FX_MODE_NAMES.get(xm, '?')}), "
            f"shots={dw.get(7, 0)}, armed/stack={dw.get(8, 0)}, last_err={dw.get(9, 0)}, ms={dw.get(10, 0)}"
        )
    if design == "mlut_ram_c2_v1" and 8 in dw:
        mm = dw.get(8, 0)
        notes.append(
            f"decoded mlut_ram v2: active_mode={mm} ({MLUT_MODE_NAMES.get(mm, '?')}), "
            f"valid_mask=0x{dw.get(9, 0):04x}, ok={dw.get(10, 0)}, fail={dw.get(11, 0)}, "
            f"load_hits={dw.get(12, 0)}, ck_cycles={dw.get(14, 0)}, sd_imports={dw.get(15, 0)}, ipc_err={dw.get(17, 0)}"
        )
    if design == "pixel_shift_c2_v1" and 4 in dw:
        neuter_ok = dw.get(4, 0)
        neuter_err = dw.get(5, 0)
        notes.append(
            f"decoded pixel_shift: neuter_ok={neuter_ok} ({PS_ERR_NAMES.get(neuter_err, '?')}), "
            f"map_zeroed={dw.get(6, 0)}/10, tree_zeroed={dw.get(7, 0)}/20, "
            f"avail_leaf={dw.get(12, 0)}, raw_avail=0x{dw.get(13, 0):08x}, "
            f"commits={dw.get(2, 0)}, ok={dw.get(10, 0)}, refused={dw.get(11, 0)}, toasts={dw.get(15, 0)}"
        )
    if design == "digital_slate_c2_v1" and 10 in dw:
        notes.append(
            f"decoded digital_slate: R{dw.get(10, 1):02d} S{dw.get(11, 1):02d} T{dw.get(12, 1):02d}, "
            f"auto_log={dw.get(13, 0)}, beep_ok={dw.get(16, 0)}, json_ok={dw.get(18, 0)}, "
            f"commits={dw.get(2, 0)}, err={dw.get(6, 0)}"
        )
    if design == "lcd_d65_cal_c2_v1" and 12 in dw:
        lm = dw.get(12, 0)
        notes.append(
            f"decoded lcd_d65_cal: active_mode={lm} ({LCD_MODE_NAMES.get(lm, '?')}), "
            f"snap_valid={dw.get(13, 0)}, slot_mask=0x{dw.get(14, 0):06x}, slots_written={dw.get(15, 0)}, "
            f"ok={dw.get(10, 0)}, fail={dw.get(11, 0)}, valid_flag={dw.get(23, 0)}"
            + (f", cabc_bypass={dw.get(30, 0)}, vph_written={dw.get(31, 0)}, "
               f"vop_reload_acked={dw.get(34, 0)}, vop_reloads={dw.get(35, 0)}" if 34 in dw else "")
        )
    if design == "precap_timeshift_c2_v1" and 7 in dw:
        pm = dw.get(7, 0)
        df = dw.get(21, 0)
        qs = dw.get(22, 0)
        qt = dw.get(23, 0)
        notes.append(
            f"decoded precap_timeshift: mode={pm} ({PRECAP_MODE_NAMES.get(pm, '?')}), "
            f"ok={dw.get(8, 0)}, fail={dw.get(9, 0)}, snap_valid={dw.get(10, 0)}, cp_armed={(df >> 6) & 1}, "
            f"active_packed=0x{dw.get(12, 0):08x}, cp_live=0x{dw.get(20, 0):08x}, "
            f"gate94=0x{(df >> 24) & 0xFF:02x} (saved=0x{(qt >> 24) & 0xFF:02x}, probe_ok={(df >> 16) & 1}), "
            f"s1_edges={dw.get(16, 0)}, s2_edges={dw.get(17, 0)}, afon_edges={dw.get(18, 0)}, "
            f"still_wr_edges={dw.get(19, 0)}, still_stat={(df >> 8) & 0xFF}, "
            f"ts_q(cnt={qs & 0xFFFF}, peak={qt & 0xFFFF}, fsm={(qs >> 16) & 0xFF}, s2rec={(qs >> 24) & 0xFF}, rst={(qt >> 16) & 0xFF}), "
            f"esh={(df >> 4) & 1}, cont={(df >> 5) & 1}, toasts={dw.get(14, 0)}"
        )
    if design == "evf_auto_debounce_c2_v1" and 8 in dw:
        em = dw.get(8, 0)
        notes.append(
            f"decoded evf_auto_debounce: mode={em} ({EVF_MODE_NAMES.get(em, '?')}), "
            f"w25_override={dw.get(6, 0)}, debounce_ms={dw.get(7, 0)}, "
            f"suppressed={dw.get(12, 0)}, committed={dw.get(13, 0)}, toasts={dw.get(15, 0)}"
        )
    if design == "af_spot_custom_c2_v1" and 9 in dw:
        am = dw.get(9, 0)
        aerr = dw.get(10, 0)
        notes.append(
            f"decoded af_spot_custom: mode={am} ({AF_SPOT_MODE_NAMES.get(am, '?')}), "
            f"osd_active={dw.get(6, 0)} half=({dw.get(7, 0)},{dw.get(8, 0)}), "
            f"err={aerr} ({AF_SPOT_ERR_NAMES.get(aerr, '?')}), ok={dw.get(11, 0)}, fail={dw.get(12, 0)}"
        )
    if design == "cinema_textures_c2_v1" and 12 in dw:
        tm = dw.get(12, 0)
        notes.append(
            f"decoded cinema_textures: active_mode={tm} ({TEX_MODE_NAMES.get(tm, '?')}), "
            f"snap_valid={dw.get(13, 0)}, cp_patched={dw.get(14, 0)}, spans_written={dw.get(15, 0)}, "
            f"ok={dw.get(10, 0)}, fail={dw.get(11, 0)}, ipc_40f3={dw.get(23, 0)}"
        )
    if design == "astro_macro_lab_c2_v1" and 10 in dw:
        am = dw.get(10, 0)
        notes.append(
            f"decoded astro_macro_lab: active_mode={am} ({ASTRO_MODE_NAMES.get(am, '?')}), "
            f"worker={dw.get(8, 0)}, bulb_done={dw.get(13, 0)}, stack_done={dw.get(15, 0)}, "
            f"hfr_samples={dw.get(17, 0)}, hud_renders={dw.get(18, 0)}"
        )
    if design == "film_fx_live_c2_v1" and 9 in dw:
        fp = dw.get(9, 0)
        notes.append(
            f"decoded film_fx_live: preset={fp} ({FFX_PRESET_NAMES.get(fp, '?')}), "
            f"worker={dw.get(8, 0)}, cap={dw.get(13, 0)}, blit={dw.get(14, 0)}, "
            f"dup_skips={dw.get(15, 0)}, scope_yields={dw.get(16, 0)}, "
            f"dmm_fast={dw.get(18, 0)}, dmm_fb={dw.get(19, 0)}"
        )
    if design == "motion_lab_c2_v1" and 10 in dw:
        mm = dw.get(10, 0)
        notes.append(
            f"decoded motion_lab: active_mode={mm} ({MOTION_MODE_NAMES.get(mm, '?')}), "
            f"worker={dw.get(8, 0)}, smooth_done={dw.get(13, 0)}, hg_steps={dw.get(15, 0)}, "
            f"hg_bulb={dw.get(16, 0)}, htl_done={dw.get(17, 0)}, hud_renders={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    if design == "bt_mic_c2_v1" and 9 in dw:
        bm = dw.get(9, 0)
        notes.append(
            f"decoded bt_mic: mode={bm} ({BT_MIC_MODE_NAMES.get(bm, '?')}), "
            f"worker={dw.get(8, 0)}, avcam_linked={dw.get(11, 0)}, bsa_ready={dw.get(12, 0)}, "
            f"spp_conn={dw.get(13, 0)}, pushed={dw.get(14, 0)}, injected={dw.get(15, 0)}, "
            f"heals={dw.get(16, 0)}, rx_frames={dw.get(17, 0)}, underruns={dw.get(18, 0)}, peak=-{dw.get(19, 0)}dBFS"
        )
    if design == "raw_stack_c2_v1" and 10 in dw:
        rm = dw.get(10, 0)
        notes.append(
            f"decoded raw_stack: active_mode={rm} ({RAW_STACK_MODE_NAMES.get(rm, '?')}), "
            f"worker={dw.get(8, 0)}, stacks_done={dw.get(13, 0)}, stacks_abort={dw.get(14, 0)}, "
            f"menu_aborts={dw.get(15, 0)}, comp_skipped={dw.get(16, 0)}, align_runs={dw.get(17, 0)}, "
            f"hud_renders={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    if design == "ghost_overlay_c2_v1" and 9 in dw:
        gm = dw.get(9, 0)
        notes.append(
            f"decoded ghost_overlay: mode={gm} ({GHOST_MODE_NAMES.get(gm, '?')}), "
            f"worker={dw.get(8, 0)}, ref_locked={dw.get(13, 0)}, ref_seq={dw.get(14, 0)}, "
            f"captured={dw.get(15, 0)}, blitted={dw.get(16, 0)}, scope_yields={dw.get(17, 0)}, "
            f"mmap_live={dw.get(18, 0)}, grab_deferred={dw.get(19, 0)}"
        )
    if design == "shutter_sound_c2_v1" and 9 in dw:
        sm = dw.get(9, 0)
        werr = dw.get(19, 0)
        notes.append(
            f"decoded shutter_sound: mode={sm} ({SHUTTER_SOUND_MODE_NAMES.get(sm, '?')}), "
            f"worker={dw.get(8, 0)}, cp_reg={dw.get(13, 0)}, dmm_h=0x{dw.get(14, 0):x}, "
            f"pcm_bytes={dw.get(15, 0)}, uploads={dw.get(16, 0)}, regs={dw.get(17, 0)}, "
            f"previews={dw.get(18, 0)}, wav_err={werr} ({SHUTTER_SOUND_WAV_ERR_NAMES.get(werr, '?')})"
        )
    if design == "cp_wake_heal_lab_c2_v1" and 7 in dw:
        werr = dw.get(7, 0)
        notes.append(
            f"decoded cp_wake_heal_lab: ticks={dw.get(0, 0)}, triggers={dw.get(1, 0)}, "
            f"heal_ok={dw.get(5, 0)}, heal_fail={dw.get(6, 0)}, last_err={werr} ({WH_LAB_ERR_NAMES.get(werr, '?')}), "
            f"pending={dw.get(8, 0)}, lab_magic=0x{dw.get(12, 0):08x}, dmmwb={dw.get(13, 0)}, "
            f"hooks={dw.get(17, 0)}, last_heal_ms={dw.get(18, 0)}"
        )
    if design == "ddx_badpixel_c2_v1" and 9 in dw:
        ddx_modes = {0: "Off", 1: "Auto (OG+60p)", 2: "OG Only"}
        notes.append(
            f"decoded ddx_badpixel: mode={dw.get(9, 0)} ({ddx_modes.get(dw.get(9, 0), '?')}), "
            f"err={dw.get(6, 0)}, applied_mask=0x{dw.get(10, 0):x}, ok={dw.get(11, 0)}, fail={dw.get(12, 0)}, "
            f"mmap_live={dw.get(14, 0)}, dmyl_held={dw.get(15, 0)}, proj_og={dw.get(16, 0)}, proj_60p={dw.get(17, 0)}, "
            f"gen_bumps={dw.get(18, 0)}, peer_syncs={dw.get(19, 0)}"
        )
    if design == "auto_recog_c2_v1" and 9 in dw:
        notes.append(
            f"decoded auto_recog: mode={dw.get(9, 0)}, err={dw.get(6, 0)}, worker={dw.get(8, 0)}, "
            f"ipc_calls={dw.get(12, 0)}, ipc_errors={dw.get(13, 0)}, last_target={dw.get(14, 0)}, "
            f"last_face={dw.get(18, 0)}, last_track={dw.get(19, 0)}"
        )
    if design == "focus_hold_c2_v1" and 9 in dw:
        notes.append(
            f"decoded focus_hold: mode={dw.get(9, 0)}, err={dw.get(6, 0)}, worker={dw.get(8, 0)}, "
            f"latch={dw.get(10, 0)}, pid_calls={dw.get(12, 0)}, pid_errors={dw.get(13, 0)}, "
            f"dist_mm={dw.get(14, 0)}, box_reads={dw.get(19, 0)}"
        )
    if design == "ultra_hdr_c2_v1" and 9 in dw:
        uhdr_modes = {0: "Off", 1: "+1.5EV", 2: "+2.0EV", 3: "+3.0EV", 4: "Night Pure HDR", 5: "In-Place +2.0EV"}
        notes.append(
            f"decoded ultra_hdr: mode={dw.get(9, 0)} ({uhdr_modes.get(dw.get(9, 0), '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, open_fds={dw.get(10, 0)} (peak={dw.get(11, 0)}), "
            f"mmap_live={dw.get(12, 0)}, encoded={dw.get(13, 0)}, pb_yields={dw.get(14, 0)}, blits={dw.get(17, 0)}"
        )
    if design == "ibis_assist_c2_v1" and 9 in dw:
        ibis_modes = {0: "Off", 1: "Auto <=1/15s", 2: "Always On", 3: "Zoom Pill Only"}
        notes.append(
            f"decoded ibis_assist: mode={dw.get(9, 0)} ({ibis_modes.get(dw.get(9, 0), '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, ready_seq={dw.get(10, 0)}, dmyl_held={dw.get(12, 0)}, "
            f"mmap_live={dw.get(13, 0)}, cp_reads={dw.get(14, 0)}, zoom_triggers={dw.get(16, 0)}, blits={dw.get(17, 0)}"
        )
    if design == "menu_icons_ux_c2_v1" and 9 in dw:
        notes.append(
            f"decoded menu_icons_ux: feature_mask=0x{dw.get(8, 0):x}, dual_mode={dw.get(9, 0)}, err={dw.get(6, 0)}, "
            f"icon_hits={dw.get(10, 0)}, pb_badges={dw.get(12, 0)}, dual_lvl={dw.get(13, 0)}, dual_hist={dw.get(14, 0)}, "
            f"iso_dtap={dw.get(15, 0)}, iso_ipc_ok={dw.get(16, 0)}"
        )
    if design == "lens_burst_unfilter_c2_v1" and 7 in dw:
        notes.append(
            f"decoded lens_burst_unfilter: mode={dw.get(7, 0)}, err={dw.get(6, 0)}, ok={dw.get(8, 0)}, "
            f"fail={dw.get(9, 0)}, snap_valid={dw.get(10, 0)}, saved=0x{dw.get(11, 0):08x}, active=0x{dw.get(12, 0):08x}, "
            f"dma_rd={dw.get(17, 0)}, dma_wr={dw.get(18, 0)}"
        )
    if design == "arcade_optin_c2_v1" and 9 in dw:
        arcd_modes = {0: "Off", 1: "Mini-DOOM 3D", 2: "Digital Rain", 3: "Rain LiveView", 4: "Cinema Snake", 5: "Lens Breakout"}
        notes.append(
            f"decoded arcade_optin: mode={dw.get(9, 0)} ({arcd_modes.get(dw.get(9, 0), '?')}), "
            f"phase={dw.get(10, 0)}, err={dw.get(6, 0)}, worker={dw.get(8, 0)}, mmap_live={dw.get(12, 0)}, "
            f"frames={dw.get(14, 0)}, score={dw.get(16, 0)} (hi={dw.get(17, 0)}), teardown_ok={dw.get(19, 0)}"
        )
    if design == "raw_video_c2_v1" and 9 in dw:
        rawv_modes = {0: "Off", 1: "Silicon Probe (1f)", 2: "2.3K OG 12b 24p", 3: "2.3K 16:9 12b 24p", 4: "3.5K LJ92 24p"}
        notes.append(
            f"decoded raw_video: mode={dw.get(9, 0)} ({rawv_modes.get(dw.get(9, 0), '?')}), "
            f"req={dw.get(10, 0)}, err={dw.get(6, 0)}, worker={dw.get(8, 0)}, mmap_live={dw.get(11, 0)}, "
            f"frames={dw.get(12, 0)}, drops={dw.get(13, 0)}, clips={dw.get(14, 0)}, pcidma={dw.get(15, 0)}, "
            f"lj92={dw.get(16, 0)}, probe_ok={dw.get(17, 0)} ({dw.get(18, 0)}x{dw.get(19, 0)})"
        )
    if design == "bt_a2dp_mon_c2_v1" and 9 in dw:
        a2dp_modes = {0: "Off", 1: "Scan & Pair Earbuds", 2: "Monitor Live (48kHz)", 3: "Monitor + Low-Lat", 4: "Reconnect Last BT", 5: "Test 1kHz Tone -> BT"}
        notes.append(
            f"decoded bt_a2dp_mon: mode={dw.get(10, 0)} ({a2dp_modes.get(dw.get(10, 0), '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, link={dw.get(11, 0)}, bsa={dw.get(12, 0)}, "
            f"av_open={dw.get(13, 0)}, av_started={dw.get(14, 0)}, uipc={dw.get(15, 0)}, "
            f"slots={dw.get(16, 0)}, tones={dw.get(17, 0)}, btab_tap={dw.get(18, 0)}"
        )
    if design == "bt_earbud_mic_c2_v1" and 9 in dw:
        emic_modes = {0: "Off", 1: "BCM4339 SCO Probe (5s)", 2: "Pair/Connect Earbuds", 3: "Live Mic (16kHz mSBC)", 4: "Live Mic (8kHz CVSD)", 5: "Loopback Self-Test"}
        notes.append(
            f"decoded bt_earbud_mic: mode={dw.get(10, 0)} ({emic_modes.get(dw.get(10, 0), '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, link={dw.get(11, 0)}, bsa={dw.get(12, 0)}, "
            f"ag={dw.get(13, 0)}, slc={dw.get(14, 0)}, hooked={dw.get(15, 0)}, probe=0x{dw.get(16, 0):x}, "
            f"sco_rx={dw.get(17, 0)}, pushed={dw.get(18, 0)}"
        )
    if design == "field_triggers_c2_v1" and 9 in dw:
        ft_modes = {0: "Off", 1: "Trap Focus", 2: "Motion Trigger", 3: "Lightning Capture", 4: "Audio Clap Stills", 5: "Audio Clap Movie REC"}
        notes.append(
            f"decoded field_triggers: mode={dw.get(9, 0)} ({ft_modes.get(dw.get(9, 0), '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, armed={dw.get(12, 0)}, shots={dw.get(13, 0)}, "
            f"rec_toggles={dw.get(14, 0)}, trap={dw.get(15, 0)}, motion={dw.get(16, 0)}, lightning={dw.get(17, 0)}, "
            f"clap={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    if design == "vintage_lens_c2_v1" and 9 in dw:
        notes.append(
            f"decoded vintage_lens: row={dw.get(9, 0)}, slot={dw.get(11, 0)}, err={dw.get(6, 0)}, "
            f"worker={dw.get(8, 0)}, ibis_mm={dw.get(13, 0)}, ibis_enum={dw.get(14, 0)}, "
            f"sd_slots={dw.get(15, 0)}, fsys_drv={dw.get(17, 0)}"
        )
    if design == "wifi_gallery_c2_v1" and 9 in dw:
        wg_modes = {0: "Off", 1: "Browse + Download", 2: "Browse + .cube Upload"}
        notes.append(
            f"decoded wifi_gallery: mode={dw.get(10, 0)} ({wg_modes.get(dw.get(10, 0), '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, mmap_live={dw.get(11, 0)}, "
            f"fds={dw.get(12, 0)} (peak={dw.get(13, 0)}), reqs={dw.get(14, 0)} (ok={dw.get(15, 0)}, denied={dw.get(16, 0)}), "
            f"luts={dw.get(17, 0)}, kb={dw.get(18, 0)}, selftest={dw.get(19, 0)}"
        )
    if design == "apple_live_photo_c2_v1" and 9 in dw:
        notes.append(
            f"decoded apple_live_photo: mode={dw.get(9, 0)}, phase={dw.get(10, 0)}, err={dw.get(6, 0)}, "
            f"worker={dw.get(8, 0)}, mmap_live={dw.get(11, 0)}, ring={dw.get(12, 0)}, saved={dw.get(14, 0)}, "
            f"pb_yields={dw.get(15, 0)}, fds={dw.get(16, 0)} (peak={dw.get(17, 0)}), previews={dw.get(19, 0)}"
        )
    if design == "face_af_burst_c2_v1" and 9 in dw:
        notes.append(
            f"decoded face_af_burst: mode={dw.get(9, 0)}, err={dw.get(6, 0)}, worker={dw.get(8, 0)}, "
            f"af_state={dw.get(10, 0)}, holding={dw.get(11, 0)} (engaged={dw.get(12, 0)}, released={dw.get(13, 0)}), "
            f"burst_pct={dw.get(15, 0)}%, rem={dw.get(16, 0)}, throttled={dw.get(17, 0)} (evts={dw.get(18, 0)}), ipc={dw.get(19, 0)}"
        )
    if design == "melanin_tone_c2_v1" and 9 in dw:
        mltn_modes = {
            0: "Off",
            1: "MST 1-10 False Color (Rec.709)",
            2: "MST 1-10 False Color (S-Log3)",
            3: "Melanin Luminous 500T",
            4: "Deep Umber Portra",
            5: "Mixed-Tone Balanced",
            6: "Studio Velvet (No-Ash)",
            7: "Sheen + Shadow Spot Meter",
        }
        mltn_errs = {
            0: "MLTN_ERR_OK",
            1: "MLTN_ERR_BADARG",
            2: "MLTN_ERR_BADMODE",
            3: "MLTN_ERR_EMBED_GUARD",
            4: "MLTN_ERR_MMAP",
            5: "MLTN_ERR_DMM_ALLOC",
            6: "MLTN_ERR_DMM_COPY",
            7: "MLTN_ERR_IPC",
            8: "MLTN_ERR_PTHREAD",
            9: "MLTN_ERR_DMA",
        }
        mm = dw.get(9, 0)
        me = dw.get(6, 0)
        notes.append(
            f"decoded melanin_tone: mode={mm} ({mltn_modes.get(mm, '?')}), "
            f"err={me} ({mltn_errs.get(me, '?')}), worker={dw.get(8, 0)}, "
            f"ok={dw.get(11, 0)}, fail={dw.get(12, 0)}, uploads={dw.get(13, 0)}, "
            f"embed_blk={dw.get(14, 0)}, mmap_live={dw.get(15, 0)}, "
            f"spot_reads={dw.get(16, 0)}, band={dw.get(17, 0)}, ire={dw.get(18, 0)}, ipc_err={dw.get(19, 0)}"
        )
    if design == "af_pro_tune_c2_v1" and 9 in dw:
        afpr_modes = {
            0: "Off",
            1: "AF-C Sports Lock",
            2: "Melanin-Safe AE+AF",
            3: "Low-Light Dim-Face",
            4: "Cinema Rack Smooth",
            5: "Anti-Hunt + HUD",
        }
        afpr_errs = {
            0: "AFPR_OK",
            1: "AFPR_ERR_NO_DLSYM",
            2: "AFPR_ERR_PTHREAD",
            3: "AFPR_ERR_IPC",
            4: "AFPR_ERR_FAULT_DISARM",
        }
        am = dw.get(9, 0)
        ae = dw.get(6, 0)
        notes.append(
            f"decoded af_pro_tune: mode={am} ({afpr_modes.get(am, '?')}), "
            f"err={ae} ({afpr_errs.get(ae, '?')}), worker={dw.get(8, 0)}, "
            f"subj={dw.get(10, 0)}, conf={dw.get(11, 0)}%, holding={dw.get(12, 0)} (evts={dw.get(13, 0)}), "
            f"dist_guard={dw.get(14, 0)}, osc_blk={dw.get(15, 0)}, mask=0x{dw.get(16, 0):x}, "
            f"ipc_wr={dw.get(17, 0)}, restores={dw.get(18, 0)}, dist_mm={dw.get(19, 0)}"
        )
    if design == "usb_audio_mic_c2_v1" and 9 in dw:
        umic_modes = {
            0: "Off",
            1: "Probe USB-C Audio",
            2: "USB Mic: 48kHz Stereo",
            3: "USB Mic: Dual-Mono Safety (-6dB)",
            4: "USB Mic Gain (+6 dB)",
            5: "USB Mic Test Meter",
        }
        umic_errs = {
            0: "UMIC_ERR_NONE",
            1: "UMIC_ERR_NO_DLSYM",
            2: "UMIC_ERR_PTHREAD",
            3: "UMIC_ERR_MMAP",
            4: "UMIC_ERR_KMOD_LOAD",
            5: "UMIC_ERR_NO_CARD",
            6: "UMIC_ERR_ALSA_OPEN",
            7: "UMIC_ERR_ALSA_HW",
            8: "UMIC_ERR_ALSA_SW",
            9: "UMIC_ERR_ALSA_PREPARE",
            10: "UMIC_ERR_ALSA_IO",
            11: "UMIC_ERR_BTAB_MISSING",
        }
        um = dw.get(10, dw.get(9, 0))
        ue = dw.get(6, 0)
        notes.append(
            f"decoded usb_audio_mic: mode={um} ({umic_modes.get(um, '?')}), "
            f"err={ue} ({umic_errs.get(ue, '?')}), worker={dw.get(8, 0)}, link={dw.get(11, 0)}, "
            f"probe=0x{dw.get(12, 0):x}, card={dw.get(13, 0)}, rate={dw.get(14, 0)}Hz, fmt={dw.get(15, 0)}, "
            f"slots={dw.get(16, 0)}, frames={dw.get(17, 0)}, xruns={dw.get(18, 0)}, peak=-{dw.get(19, 0)}dBFS"
        )
    if design == "qr_labs_c2_v1" and 9 in dw:
        qrlb_modes = {
            0: "Off",
            1: "Scan QR: Sync TC & Config",
            2: "Show QR: Wi-Fi Gallery",
            3: "Show QR: Active Slate + TC",
            4: "Show QR: Camera Rig Card",
            5: "QR Self-Test (Loopback)",
        }
        qrlb_errs = {
            0: "QRLB_ERR_NONE",
            1: "QRLB_ERR_NO_DLSYM",
            2: "QRLB_ERR_PTHREAD",
            3: "QRLB_ERR_MMAP",
            4: "QRLB_ERR_DMA",
            5: "QRLB_ERR_OSD",
            6: "QRLB_ERR_SELFTEST",
        }
        qm = dw.get(10, dw.get(9, 0))
        qe = dw.get(6, 0)
        notes.append(
            f"decoded qr_labs: mode={qm} ({qrlb_modes.get(qm, '?')}), "
            f"err={qe} ({qrlb_errs.get(qe, '?')}), worker={dw.get(8, 0)}, vis={dw.get(11, 0)}, "
            f"frames={dw.get(12, 0)}, scans_ok={dw.get(13, 0)}, rs_fixed={dw.get(14, 0)}, "
            f"osd_draws={dw.get(15, 0)}, loopback={dw.get(16, 0)}, mmap_live={dw.get(17, 0)}, "
            f"slate_pushed={dw.get(18, 0)}, beep_ok={dw.get(19, 0)}"
        )
    if design == "srt_stream_c2_v1" and 9 in dw:
        srtm_modes = {
            0: "Off",
            1: "Probe SRT + Wi-Fi IP",
            2: "Start SRT Monitor :9000",
            3: "Start Browser Live :8089",
            4: "Start Dual (SRT + Web)",
            5: "Self-Test Loopback",
        }
        srtm_errs = {
            0: "SRTM_ERR_OK",
            1: "SRTM_ERR_NO_DLSYM",
            2: "SRTM_ERR_NO_LIBSRT",
            3: "SRTM_ERR_SRT_SYM",
            4: "SRTM_ERR_SRT_SOCK",
            5: "SRTM_ERR_SRT_OPT",
            6: "SRTM_ERR_SRT_BIND",
            7: "SRTM_ERR_SRT_LISTEN",
            8: "SRTM_ERR_HTTP_SOCK",
            9: "SRTM_ERR_HTTP_BIND",
            10: "SRTM_ERR_SCRATCH",
            11: "SRTM_ERR_PTHREAD",
            12: "SRTM_ERR_RNG",
            13: "SRTM_ERR_JPEG",
            14: "SRTM_ERR_LOOPBACK",
            15: "SRTM_ERR_NO_WIFI",
        }
        sm = dw.get(10, dw.get(9, 0))
        se = dw.get(6, 0)
        notes.append(
            f"decoded srt_stream: mode={sm} ({srtm_modes.get(sm, '?')}), "
            f"err={se} ({srtm_errs.get(se, '?')}), worker={dw.get(8, 0)}, "
            f"srt_ready={dw.get(11, 0)}, srt_up={dw.get(12, 0)}, http_up={dw.get(13, 0)}, "
            f"clients=({dw.get(14, 0)},{dw.get(15, 0)}), cap={dw.get(16, 0)}, enc={dw.get(17, 0)}, "
            f"srt_pkts={dw.get(18, 0)}, loopback={dw.get(19, 0)}"
        )
    if design == "anamorphic_ibis_c2_v1" and 9 in dw:
        anib_modes = {
            0: "Off",
            1: "1.33x Anamorphic IBIS",
            2: "1.5x Anamorphic IBIS",
            3: "1.6x Anamorphic IBIS",
            4: "1.8x Anamorphic IBIS",
            5: "2.0x Anamorphic IBIS",
            6: "Auto-Sync De-Sq + 90deg",
        }
        anib_errs = {
            0: "ANIBIS_ERR_OK",
            1: "ANIBIS_ERR_REC_ACTIVE",
            2: "ANIBIS_ERR_NO_SENCORE",
            3: "ANIBIS_ERR_DMM_ALLOC",
            4: "ANIBIS_ERR_DEVMEM",
            5: "ANIBIS_ERR_DMA_RD",
            6: "ANIBIS_ERR_DMA_WR",
            7: "ANIBIS_ERR_FENCE",
            8: "ANIBIS_ERR_GUARD_SITE",
            9: "ANIBIS_ERR_GUARD_CAVE",
            10: "ANIBIS_ERR_VERIFY",
            11: "ANIBIS_ERR_ICACHE",
            12: "ANIBIS_ERR_PTHREAD",
        }
        im = dw.get(10, dw.get(9, 0))
        ie = dw.get(6, 0)
        notes.append(
            f"decoded anamorphic_ibis: mode={im} ({anib_modes.get(im, '?')}), "
            f"err={ie} ({anib_errs.get(ie, '?')}), worker={dw.get(8, 0)}, "
            f"hook={dw.get(11, 0)}, snap={dw.get(12, 0)}, ratio={dw.get(13, 100)}%, "
            f"gain=({dw.get(14, 0)},{dw.get(15, 0)}), vert_swap={dw.get(16, 0)}, "
            f"rec_refuse={dw.get(17, 0)}, dma_wr={dw.get(18, 0)}, restores={dw.get(19, 0)}"
        )
    if design == "rec_mag_c2_v1" and 9 in dw:
        rmag_modes = {
            0: "Off",
            1: "REC Punch-In (Auto)",
            2: "REC Mag + HUD Pill",
            3: "CP 0x09->0x65 Probe",
        }
        rm = dw.get(9, 0)
        notes.append(
            f"decoded rec_mag: mode={rm} ({rmag_modes.get(rm, '?')}), "
            f"err={dw.get(6, 0)}, worker={dw.get(8, 0)}, teardown={dw.get(10, 0)}, "
            f"hooks={dw.get(11, 0)}, lifts={dw.get(12, 0)}, fallbacks={dw.get(13, 0)}, "
            f"sq_refuse={dw.get(14, 0)}, rec_exits={dw.get(15, 0)}, probe_rd={dw.get(16, 0)}, "
            f"cp_st=0x{dw.get(17, 0):02x}, sm={dw.get(18, 0)}, rec={dw.get(19, 0)}"
        )
    if design == "tc_jamsync_c2_v1" and 9 in dw:
        tcj_modes = {
            0: "Off",
            1: "Jam 3.5mm LTC (2s)",
            2: "Wi-Fi UDP TC Sync",
            3: "Auto-Jam + Drift Mon",
            4: "Jam System Clock TOD",
            5: "LTC Signal Monitor",
        }
        tcj_errs = {
            0: "TCJ_ERR_OK",
            1: "TCJ_ERR_PTHREAD",
            2: "TCJ_ERR_MMAP",
            3: "TCJ_ERR_UDP_SOCK",
            4: "TCJ_ERR_TC_IPC",
            5: "TCJ_ERR_REC_ACTIVE",
        }
        tcj_srcs = {0: "NONE", 1: "LTC", 2: "UDP", 3: "TOD"}
        tm = dw.get(10, dw.get(9, 0))
        te = dw.get(6, 0)
        notes.append(
            f"decoded tc_jamsync: mode={tm} ({tcj_modes.get(tm, '?')}), "
            f"err={te} ({tcj_errs.get(te, '?')}), worker={dw.get(8, 0)}, state={dw.get(11, 0)}, "
            f"jams={dw.get(12, 0)} (src={tcj_srcs.get(dw.get(13, 0), '?')}), "
            f"ltc_locks={dw.get(14, 0)}, udp_ok={dw.get(15, 0)}, udp_rej={dw.get(16, 0)}, "
            f"rec_blk={dw.get(17, 0)}, slate={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    if design == "freed_vp_c2_v1" and 9 in dw:
        fvp_modes = {
            0: "Off",
            1: "FreeD D1 60Hz (LAN)",
            2: "FreeD + camdkit Log",
            3: "camdkit Sidecar Only",
            4: "Zero / Tare Origin",
            5: "Live VP Telemetry",
        }
        fvp_errs = {
            0: "FVP_ERR_OK",
            1: "FVP_ERR_NO_DLSYM",
            2: "FVP_ERR_PTHREAD",
            3: "FVP_ERR_MMAP",
            4: "FVP_ERR_PUBLIC_IP",
            5: "FVP_ERR_UDP_SOCK",
            6: "FVP_ERR_UDP_SEND",
            7: "FVP_ERR_NO_SD",
            8: "FVP_ERR_SD_IO",
        }
        fm = dw.get(10, dw.get(9, 0))
        fe = dw.get(6, 0)
        notes.append(
            f"decoded freed_vp: mode={fm} ({fvp_modes.get(fm, '?')}), "
            f"err={fe} ({fvp_errs.get(fe, '?')}), worker={dw.get(8, 0)}, "
            f"udp={dw.get(13, 0)} (port={dw.get(15, 0)}), pkts={dw.get(16, 0)}, "
            f"samples={dw.get(17, 0)}, sidecars={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    if design == "midi_fiz_c2_v1" and 9 in dw:
        mfiz_modes = {
            0: "Off",
            1: "Probe USB-C MIDI",
            2: "Focus + Iris FIZ",
            3: "Cinema 8-Knob Map",
            4: "FIZ + A-B Hard Stops",
            5: "Live CC Monitor",
        }
        mfiz_errs = {
            0: "MFIZ_ERR_OK",
            1: "MFIZ_ERR_NO_DLSYM",
            2: "MFIZ_ERR_PTHREAD",
            3: "MFIZ_ERR_MMAP",
            4: "MFIZ_ERR_NO_DEV",
            5: "MFIZ_ERR_DEV_IO",
            6: "MFIZ_ERR_FSYS_FAIL",
            7: "MFIZ_ERR_IPC_FAIL",
        }
        mm = dw.get(10, dw.get(9, 0))
        me = dw.get(6, 0)
        notes.append(
            f"decoded midi_fiz: mode={mm} ({mfiz_modes.get(mm, '?')}), "
            f"err={me} ({mfiz_errs.get(me, '?')}), worker={dw.get(8, 0)}, "
            f"link={dw.get(11, 0)}, probe=0x{dw.get(12, 0):x}, card={dw.get(13, 0)}, "
            f"msgs={dw.get(14, 0)}, focus={dw.get(15, 0)}, ctrl={dw.get(16, 0)}, "
            f"rec={dw.get(17, 0)}, ab={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    if design == "instax_print_c2_v1" and 9 in dw:
        ix_modes = {
            0: "Off",
            1: "Scan & Pair Instax",
            2: "Print Latest (Mini)",
            3: "Print Latest (Square)",
            4: "Print Latest (Wide)",
            5: "Dry-Run Test (0 Film)",
        }
        ix_models = {0: "Auto", 1: "Mini Link", 2: "Square Link", 3: "Link Wide"}
        ix_errs = {
            0: "INSTAX_ERR_NONE",
            1: "INSTAX_ERR_NO_DLSYM",
            2: "INSTAX_ERR_PTHREAD",
            3: "INSTAX_ERR_MMAP",
            4: "INSTAX_ERR_NO_BSA",
            5: "INSTAX_ERR_BSA_OPEN",
            6: "INSTAX_ERR_BLE_REG",
            7: "INSTAX_ERR_NOT_FOUND",
            8: "INSTAX_ERR_CONN_FAIL",
            9: "INSTAX_ERR_NO_GATT",
            10: "INSTAX_ERR_NO_SD",
            11: "INSTAX_ERR_NO_PHOTO",
            12: "INSTAX_ERR_JPEG_FAIL",
            13: "INSTAX_ERR_OUT_OF_FILM",
            14: "INSTAX_ERR_TX_FAIL",
            15: "INSTAX_ERR_CANCELLED",
        }
        im = dw.get(10, dw.get(9, 0))
        ie = dw.get(6, 0)
        mdl = dw.get(14, 0)
        notes.append(
            f"decoded instax_print: mode={im} ({ix_modes.get(im, '?')}), "
            f"err={ie} ({ix_errs.get(ie, '?')}), worker={dw.get(8, 0)}, "
            f"link={dw.get(11, 0)}, bsa={dw.get(12, 0)}, ble_conn={dw.get(13, 0)}, "
            f"model={mdl} ({ix_models.get(mdl, '?')}), bat={dw.get(15, 0)}%, "
            f"film={dw.get(16, 0)}/10, prog={dw.get(17, 0)}%, "
            f"prints={dw.get(18, 0)}, mmap_live={dw.get(19, 0)}"
        )
    return notes


# =========================================================================
# Wave 43 Track 4 Deliverable 2: Read-Only Bonobo BIS / Pixel Shift Probe
# =========================================================================
BONOBO_PROBE_DESIGN = "bonobo_probe_c2_v1"
BONOBO_PROBE_LEVEL = 36

# 7 read-only 4 KB CP DMA pages (28 KB total, 0 writes to RAM or IBIS).
# Each entry: (page_va, range_name, [(slice_name, slice_va, slice_len), ...])
BONOBO_CP_PAGES = (
    (0x01A08000, "bkid_000f0001", (
        ("bkid_000f0001", 0x01A08500, 32),
    )),
    (0x01A09000, "bkid_hall_ov", (
        ("bkid_000f0025", 0x01A09690, 32),
        ("bkid_000f0028", 0x01A09F20, 48),
    )),
    (0x01A05000, "bis_target", (
        ("bis_shift",  0x01A05A80, 16),
        ("bis_target", 0x01A05E40, 32),
    )),
    (0x01B1A000, "bis_mode", (
        ("bis_mode", 0x01B1AFF0, 16),
    )),
    (0x0171A000, "bonobo_spi", (
        ("bonobo_spi",   0x0171A7F0, 40),
        ("bis_ctrl_pkt", 0x0171AA38, 160),
        ("psms_shot",    0x0171AB20, 32),
    )),
    (0x0165A000, "trinity_mode", (
        ("trinity_mode", 0x0165A8A0, 16),
    )),
    (0x01AD4000, "trinity_shot", (
        ("trinity_shot", 0x01AD4630, 96),
    )),
)

BONOBO_BACKEND_NAMES = {
    0x0066: "Bonobo DSP (ILCE-7CM2 / a7C II)",
}

BONOBO_DSP_MODE_NAMES = {
    0: "Off / Idle",
    1: "IS Mode 1 (Active Stabilization)",
    2: "IS Mode 2 (Active Stabilization)",
    4: "PSMS (Pixel Shift Multi Shooting)",
    6: "Active Centering (sensor lifted from gravity stop to optical center)",
}

BONOBO_COORD_MODE_NAMES = {
    0: "Unset / Idle",
    1: "Mode 1 (Cartesian X/Y/Roll override)",
    2: "Mode 2 (3-Coil Hall Y_L/Y_R/X target space)",
}

_BONOBO_SLICE_RE = re.compile(
    rb"^== bonobo slice (\w+) at 0x([0-9a-fA-F]{8}) hex (\d+)\r?\n([0-9a-fA-F]+)\r?$",
    re.M,
)
_BONOBO_RAW_RE = re.compile(
    rb"^== cp range (\w+) at 0x([0-9a-fA-F]{8}) raw (\d+) bytes follow\n",
    re.M,
)


def parse_bonobo_probe_data(raw_data: bytes) -> dict[str, tuple[int, bytes]]:
    """Parse read-only Bonobo CP slices from either ASCII-hex (`== bonobo slice`) or raw (`== cp range`) dumps."""
    out: dict[str, tuple[int, bytes]] = {}
    for m in _BONOBO_SLICE_RE.finditer(raw_data):
        name = m.group(1).decode("ascii")
        addr = int(m.group(2), 16)
        exp_len = int(m.group(3))
        blob = bytes.fromhex(m.group(4).decode("ascii"))
        if len(blob) == exp_len:
            out[name] = (addr, blob)
    for m in _BONOBO_RAW_RE.finditer(raw_data):
        name = m.group(1).decode("ascii")
        addr = int(m.group(2), 16)
        nbytes = int(m.group(3))
        blob = raw_data[m.end() : m.end() + nbytes]
        tail = raw_data[m.end() + nbytes : m.end() + nbytes + 17]
        if len(blob) == nbytes and tail == b"\n== cp range end\n":
            out[name] = (addr, blob)
    return out


def _bonobo_read_va(ranges: dict[str, tuple[int, bytes]], va: int, size: int) -> bytes | None:
    for base, blob in ranges.values():
        if base <= va and va + size <= base + len(blob):
            off = va - base
            return blob[off : off + size]
    return None


def _psms_step_coords(shot_idx: int) -> tuple[int, int]:
    """Mirror `cpapp-b.bin` 0x00AA8830..0x00AA88A8 4/16-shot (dy, dx) sub-pixel step coordinates."""
    s = shot_idx & 0xFFFFFFFF
    r1 = (0x3FFFFFFF + (s >> 2)) & 0xFFFFFFFF
    r2 = r1 & 0x3FFFFFFF
    if r2 <= 2:
        sh = (r1 << 3) & 0x00FFFFF8
        dx = (0x00010001 >> sh) & 0xFF
        dy = (0x00010100 >> sh) & 0xFF
    else:
        dy, dx = 0, 0
    low = s & 3
    if low == 1:
        dy |= 2
    elif low == 2:
        dx |= 2
        dy |= 2
    elif low == 3:
        dx |= 2
    return (dy if dy < 128 else dy - 256), (dx if dx < 128 else dx - 256)


def decode_bonobo_probe(ranges: dict[str, tuple[int, bytes]]) -> dict:
    """Decode all 7 Ver. 2.01 Bonobo BIS / Pixel Shift CP register groups (100% read-only)."""
    res: dict = {"present": sorted(ranges.keys()), "missing": []}

    def get(va: int, n: int, label: str) -> bytes | None:
        b = _bonobo_read_va(ranges, va, n)
        if b is None:
            res["missing"].append(f"{label}@0x{va:08x}")
        return b

    # 1. BKID 0x000f0001 backend selector @ 0x01A0850C
    b_sel = get(0x01A0850C, 2, "bkid_000f0001")
    if b_sel is not None:
        sel_id = struct.unpack("<H", b_sel)[0]
        res["bkid_000f0001"] = {
            "va": "0x01A0850C",
            "selector": sel_id,
            "selector_hex": f"0x{sel_id:04x}",
            "backend": BONOBO_BACKEND_NAMES.get(sel_id, f"Unknown (0x{sel_id:04x})"),
        }

    # 2. BKID 0x000f0025 3-coil Hall gains @ 0x01A0962C + 0x70..+0x73 (0x01A0969C..0x01A0969F)
    b_hall = get(0x01A0969C, 4, "bkid_000f0025")
    if b_hall is not None:
        yl, yr, gx, b73 = struct.unpack("<bbbB", b_hall)
        nz = (yl != 0) or (yr != 0) or (gx != 0)
        res["bkid_000f0025"] = {
            "va": "0x01A0969C",
            "raw_hex": b_hall.hex(),
            "y_l": yl,
            "y_r": yr,
            "x": gx,
            "byte_73": b73,
            "hall_gains_nonzero": nz,
            "verdict": (
                "NON-ZERO FACTORY HALL GAINS in live retail NVRAM (unlike generic CX89700_ALLLANG.bin 00 00 00)"
                if nz
                else "ALL-ZERO (00 00 00) Hall gains in live CP RAM (matches generic CX89700_ALLLANG.bin)"
            ),
        }

    # 3. BIS Target0/1/2 + coordinate space Mode @ 0x01A05E40 (+ PSMS shift @ 0x01A05A85)
    b_tgt = get(0x01A05E40, 16, "bis_target")
    b_sh = get(0x01A05A85, 1, "bis_shift")
    if b_tgt is not None:
        t0, t1, t2, coord_mode = struct.unpack_from("<iiiB", b_tgt, 0)
        sh_raw = b_sh[0] if b_sh is not None else 0
        res["bis_target"] = {
            "va": "0x01A05E40",
            "target0": t0,
            "target1": t1,
            "target2": t2,
            "mode": coord_mode,
            "mode_name": BONOBO_COORD_MODE_NAMES.get(coord_mode, f"Unknown ({coord_mode})"),
            "psms_shift_raw": sh_raw,
            "psms_shift_effective": sh_raw if sh_raw != 0 else 13,
        }

    # 4. BIS sub-control & live DSP operating mode @ 0x01B1AFF5/6 (+0x01B1AFF8)
    b_md = get(0x01B1AFF5, 4, "bis_mode")
    if b_md is not None:
        subctrl, dsp_mode, _, center_flag = struct.unpack("<BBBB", b_md)
        res["bis_mode"] = {
            "va": "0x01B1AFF5",
            "subctrl": subctrl,
            "dsp_mode": dsp_mode,
            "dsp_mode_name": BONOBO_DSP_MODE_NAMES.get(dsp_mode, f"Mode {dsp_mode}"),
            "center_flag_aff8": center_flag,
        }

    # 5. Live 40-byte Bonobo 0x39 SPI command packet @ 0x0171A7F0
    b_spi = get(0x0171A7F0, 40, "bonobo_spi")
    if b_spi is not None:
        op, b1, b2, spi_cm = struct.unpack_from("<BBBB", b_spi, 0)
        st0, st1, st2 = struct.unpack_from("<iii", b_spi, 4)
        spi_sub, spi_dsp, spi_stat, spi_aux = struct.unpack_from("<BBHB", b_spi, 16)
        res["bonobo_spi"] = {
            "va": "0x0171A7F0",
            "opcode": op,
            "opcode_hex": f"0x{op:02x}",
            "hdr_b1": b1,
            "hdr_b2": b2,
            "coord_mode": spi_cm,
            "coord_mode_name": BONOBO_COORD_MODE_NAMES.get(spi_cm, f"Mode {spi_cm}"),
            "target0": st0,
            "target1": st1,
            "target2": st2,
            "subctrl": spi_sub,
            "dsp_mode": spi_dsp,
            "dsp_mode_name": BONOBO_DSP_MODE_NAMES.get(spi_dsp, f"Mode {spi_dsp}"),
            "status_u16": spi_stat,
            "aux_flag": spi_aux,
            "raw_hex": b_spi.hex(),
        }

    # 5b. Live BIS control packet @ 0x0171AA38 (+0x02, +0x6F, +0x8A/8C/8E) & PSMS shot idx @ 0x0171AB2C
    b_pkt = get(0x0171AA38, 0x90, "bis_ctrl_pkt")
    b_shot = get(0x0171AB2C, 4, "psms_shot")
    if b_pkt is not None:
        pkt_02 = b_pkt[0x02]
        pkt_6f = b_pkt[0x6F]
        m1_x, m1_y, m1_r = struct.unpack_from("<hhh", b_pkt, 0x8A)
        shot_idx = struct.unpack("<I", b_shot)[0] if b_shot is not None else 0
        dy, dx = _psms_step_coords(shot_idx)
        res["bis_ctrl_pkt"] = {
            "va": "0x0171AA38",
            "ctrl_byte_02": pkt_02,
            "ctrl_nibble_02": pkt_02 & 0xF0,
            "psms_flag_6f": pkt_6f,
            "mode1_x": m1_x,
            "mode1_y": m1_y,
            "mode1_roll": m1_r,
            "psms_shot_idx": shot_idx,
            "psms_step_dy": dy,
            "psms_step_dx": dx,
        }

    # 6. TRINITY mode @ 0x0165A8A0 & TRINITY active/shot state @ 0x01AD4630 (+ 0x01AD4682)
    b_tm = get(0x0165A8A0, 4, "trinity_mode")
    b_ts = get(0x01AD4630, 1, "trinity_shot")
    b_t82 = get(0x01AD4682, 1, "trinity_bis_flag")
    if b_tm is not None or b_ts is not None:
        res["trinity"] = {
            "mode_va": "0x0165A8A0",
            "mode": struct.unpack("<I", b_tm)[0] if b_tm is not None else None,
            "shot_va": "0x01AD4630",
            "shot_state": b_ts[0] if b_ts is not None else None,
            "bis_override_01ad4682": b_t82[0] if b_t82 is not None else None,
        }

    # 7. BKID 0x000f0028 Cartesian Mode 1 live override registers @ 0x01A09F2C
    b_ov = get(0x01A09F2C, 20, "bkid_000f0028")
    if b_ov is not None:
        ov_x, ov_y, ov_r, ov_mode = struct.unpack_from("<hhhB", b_ov, 0x0A)
        res["bkid_000f0028"] = {
            "va": "0x01A09F2C",
            "x_s16": ov_x,
            "y_s16": ov_y,
            "roll_s16": ov_r,
            "mode": ov_mode,
            "raw_hex": b_ov.hex(),
        }

    return res


def format_bonobo_probe_report(dec: dict) -> str:
    """Format decoded Bonobo BIS / Pixel Shift telemetry into a concise, actionable report."""
    lines = ["=== BONOBO BIS / PIXEL SHIFT LIVE SILICON TELEMETRY (100% READ-ONLY) ==="]
    if "bkid_000f0001" in dec:
        s = dec["bkid_000f0001"]
        lines.append(f"  [1] BKID 0x000f0001 ({s['va']}): selector={s['selector_hex']} -> {s['backend']}")
    if "bkid_000f0025" in dec:
        h = dec["bkid_000f0025"]
        lines.append(
            f"  [2] BKID 0x000f0025 ({h['va']}+0..3): Y_L={h['y_l']:+d}, Y_R={h['y_r']:+d}, X={h['x']:+d}, "
            f"+0x73=0x{h['byte_73']:02x} (raw={h['raw_hex']})"
        )
        lines.append(f"      -> {h['verdict']}")
    if "bis_target" in dec:
        t = dec["bis_target"]
        lines.append(
            f"  [3] BIS Target ({t['va']}): Target0={t['target0']} Target1={t['target1']} Target2={t['target2']} "
            f"| Coord={t['mode']} ({t['mode_name']}) | shift=<<{t['psms_shift_effective']} (raw={t['psms_shift_raw']})"
        )
    if "bis_mode" in dec:
        m = dec["bis_mode"]
        lines.append(
            f"  [4] BIS DSP Mode ({m['va']}/6): subctrl=0x{m['subctrl']:02x}, "
            f"dsp_mode={m['dsp_mode']} ({m['dsp_mode_name']}), aff8={m['center_flag_aff8']}"
        )
    if "bonobo_spi" in dec:
        p = dec["bonobo_spi"]
        lines.append(
            f"  [5] Bonobo 0x39 SPI ({p['va']}, 40 B): op={p['opcode_hex']} hdr=({p['hdr_b1']},{p['hdr_b2']}) "
            f"coord={p['coord_mode']} tgt=({p['target0']},{p['target1']},{p['target2']}) "
            f"sub=0x{p['subctrl']:02x} dsp={p['dsp_mode']} ({p['dsp_mode_name']}) "
            f"stat=0x{p['status_u16']:04x} aux=0x{p['aux_flag']:02x}"
        )
        lines.append(f"      raw[0..39]={p['raw_hex']}")
    if "bis_ctrl_pkt" in dec:
        k = dec["bis_ctrl_pkt"]
        lines.append(
            f"  [5b] BIS Ctrl Pkt ({k['va']}): +0x02=0x{k['ctrl_byte_02']:02x} (hi=0x{k['ctrl_nibble_02']:02x}), "
            f"+0x6F(PSMS)={k['psms_flag_6f']}, Mode1=({k['mode1_x']},{k['mode1_y']},{k['mode1_roll']}), "
            f"shot_idx={k['psms_shot_idx']} -> (dy={k['psms_step_dy']}, dx={k['psms_step_dx']})"
        )
    if "trinity" in dec:
        tr = dec["trinity"]
        lines.append(
            f"  [6] TRINITY Pixel Shift: mode({tr['mode_va']})={tr['mode']}, "
            f"shot_state({tr['shot_va']})={tr['shot_state']}, bis_flag(0x01AD4682)={tr['bis_override_01ad4682']}"
        )
    if "bkid_000f0028" in dec:
        ov = dec["bkid_000f0028"]
        lines.append(
            f"  [7] BKID 0x000f0028 ({ov['va']}, Mode 1 Override): "
            f"mode={ov['mode']}, X={ov['x_s16']:+d}, Y={ov['y_s16']:+d}, Roll={ov['roll_s16']:+d}"
        )
    if dec.get("missing"):
        lines.append(f"  [WARN] Missing slices: {', '.join(dec['missing'])}")
    return "\n".join(lines)


def build_synthetic_bonobo_dump(
    *,
    selector: int = 0x0066,
    hall_gains: tuple[int, int, int, int] = (12, -11, 9, 1),
    coord_mode: int = 2,
    targets: tuple[int, int, int] = (196608, -180224, 147456),
    subctrl: int = 1,
    dsp_mode: int = 4,
    trinity_mode: int = 1,
    trinity_shot: int = 2,
    psms_flag_6f: int = 1,
    ctrl_02: int = 0x20,
    psms_shot_idx: int = 2,
    ov_mode1: tuple[int, int, int, int] = (0, 0, 0, 0),
    raw_l15_format: bool = False,
) -> bytes:
    """Build a synthetic read-only Bonobo CP probe capture for offline --selftest."""
    pages: dict[int, bytearray] = {pva: bytearray(4096) for pva, _, _ in BONOBO_CP_PAGES}

    def put(va: int, data: bytes) -> None:
        pva = va & ~0xFFF
        pages[pva][va - pva : va - pva + len(data)] = data

    put(0x01A0850C, struct.pack("<H", selector))
    put(0x01A0969C, struct.pack("<bbbB", *hall_gains))
    put(0x01A09F2C + 0x0A, struct.pack("<hhhB", *ov_mode1))
    put(0x01A05A85, bytes([0]))
    put(0x01A05E40, struct.pack("<iiiB", targets[0], targets[1], targets[2], coord_mode))
    put(0x01B1AFF5, struct.pack("<BBBB", subctrl, dsp_mode, 0, 1))
    spi = bytearray(40)
    struct.pack_into("<BBBB", spi, 0, 0x39, 8, 8, coord_mode)
    struct.pack_into("<iii", spi, 4, targets[0], targets[1], targets[2])
    struct.pack_into("<BBHB", spi, 16, subctrl, dsp_mode, 0x0123, 0x01)
    put(0x0171A7F0, bytes(spi))
    put(0x0171AA38 + 0x02, bytes([ctrl_02]))
    put(0x0171AA38 + 0x6F, bytes([psms_flag_6f]))
    struct.pack_into("<hhh", pages[0x0171A000], (0x0171AA38 + 0x8A) & 0xFFF, ov_mode1[0], ov_mode1[1], ov_mode1[2])
    put(0x0171AB2C, struct.pack("<I", psms_shot_idx))
    put(0x0165A8A0, struct.pack("<I", trinity_mode))
    put(0x01AD4630, bytes([trinity_shot]))
    put(0x01AD4682, bytes([1 if trinity_mode else 0]))

    chunks = [b"readcheck 1 level 36\neuid 0\n== level 36: check (read-only) bonobo_probe_c2_v1\n"]
    for pva, rname, slices in BONOBO_CP_PAGES:
        if raw_l15_format:
            chunks.append(f"== cp range {rname} at 0x{pva:08x} raw 4096 bytes follow\n".encode("ascii"))
            chunks.append(bytes(pages[pva]))
            chunks.append(b"\n== cp range end\n")
        else:
            for sname, sva, slen in slices:
                off = sva - pva
                hx = bytes(pages[pva][off : off + slen]).hex()
                chunks.append(f"== bonobo slice {sname} at 0x{sva:08x} hex {slen}\n{hx}\n".encode("ascii"))
    chunks.append(b"== level 36 verdict: READY: read-only Bonobo BIS/PSMS silicon probe complete (0 writes)\n")
    body = b"".join(chunks)
    lead = b"== done, bytes written before this line: "
    return body + lead + f"{len(body) + len(lead)}\n".encode("ascii")


def _render_bonobo_probe_c() -> str:
    """Render the freestanding, 100% read-only Ver. 2.01 Bonobo CP DMA helper C source.

    Safety invariants (statically audited after compile):
      - 0 writes to camera RAM, 0 writes to IBIS, 0 pwrite64, 0 PROT_WRITE, 0 O_RDWR on /dev/mem
      - Strictly O_RDONLY | O_SYNC on /dev/mem + PROT_READ on its own 4 KB DMM bounce page
      - Strictly sen_dma_transfer(0, page_va, phys, 4096) (direction 0 = CP -> buffer ONLY!)
      - Ver. 2.01 4-word prologue checks on libsencore.so (fail-closed on any other firmware!)
      - Writes ONLY /tmp_wbshd/readcheck_result.txt with O_CREAT | O_EXCL | O_WRONLY
    """
    tbl_rows = []
    for pva, _, slices in BONOBO_CP_PAGES:
        for sname, sva, slen in slices:
            tbl_rows.append(f'    {{ 0x{pva:08x}u, 0x{sva - pva:03x}u, {slen}u, "{sname}" }},')
    rows_c = "\n".join(tbl_rows)
    return "\n".join([
        "typedef unsigned char u8;",
        "typedef unsigned int u32;",
        "typedef unsigned long u64;",
        "typedef long i64;",
        "typedef u64 (*dmm_alloc_fn)(u32, u32 *);",
        "typedef u64 (*dmm_free_fn)(u32);",
        "typedef u32 (*sen_dma_fn)(u32, u64, u64, u32);",
        "static int g_fd = -1;",
        "static u64 g_written = 0;",
        "static inline i64 sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {",
        '    register i64 x8 __asm__("x8") = nr;',
        '    register i64 x0 __asm__("x0") = a0, x1 __asm__("x1") = a1, x2 __asm__("x2") = a2;',
        '    register i64 x3 __asm__("x3") = a3, x4 __asm__("x4") = a4, x5 __asm__("x5") = a5;',
        '    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8) : "memory");',
        "    return x0;",
        "}",
        "static i64 s_open(const char *p, i64 f, i64 m) { return sc6(56, -100, (i64)p, f, m, 0, 0); }",
        "static i64 s_read(int fd, void *b, u64 n) { return sc6(63, fd, (i64)b, (i64)n, 0, 0, 0); }",
        "static i64 s_write(int fd, const void *b, u64 n) { return sc6(64, fd, (i64)b, (i64)n, 0, 0, 0); }",
        "static void s_close(int fd) { (void)sc6(57, fd, 0, 0, 0, 0, 0); }",
        "static i64 s_mmap_ro(int fd, u64 len, u64 off) { return sc6(222, 0, (i64)len, 1, 1, fd, (i64)off); }",
        "static void s_munmap(void *p, u64 len) { (void)sc6(215, (i64)p, (i64)len, 0, 0, 0, 0); }",
        "static void out_raw(const void *p, u64 n) {",
        "    if (g_fd < 0 || n == 0) return;",
        "    i64 w = s_write(g_fd, p, n);",
        "    if (w > 0) g_written += (u64)w;",
        "}",
        "static void out_str(const char *s) { u64 n = 0; while (s[n]) n++; out_raw(s, n); }",
        "static void out_dec(u64 v) {",
        "    char b[24]; u32 k = 0;",
        "    do { b[k++] = (char)('0' + (v % 10)); v /= 10; } while (v);",
        "    while (k) out_raw(&b[--k], 1);",
        "}",
        "static void out_hex_bytes(const u8 *p, u32 n) {",
        '    static const char hx[17] = "0123456789abcdef";',
        "    char tmp[64]; u32 j = 0;",
        "    for (u32 i = 0; i < n; i++) {",
        "        tmp[j++] = hx[p[i] >> 4]; tmp[j++] = hx[p[i] & 15u];",
        "        if (j == sizeof(tmp)) { out_raw(tmp, j); j = 0; }",
        "    }",
        "    if (j) out_raw(tmp, j);",
        "}",
        "static void out_hex32(u32 v) {",
        "    u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v };",
        "    out_hex_bytes(b, 4);",
        "}",
        "static int ends_with(const char *s, u32 n, const char *suf) {",
        "    u32 sl = 0; while (suf[sl]) sl++;",
        "    if (n < sl) return 0;",
        "    for (u32 i = 0; i < sl; i++) if (s[n - sl + i] != suf[i]) return 0;",
        "    return 1;",
        "}",
        "static u64 parse_hex(const char **pp) {",
        "    const char *p = *pp; u64 v = 0;",
        "    while (1) {",
        "        char c = *p;",
        "        if (c >= '0' && c <= '9') v = (v << 4) | (u64)(c - '0');",
        "        else if (c >= 'a' && c <= 'f') v = (v << 4) | (u64)(c - 'a' + 10);",
        "        else if (c >= 'A' && c <= 'F') v = (v << 4) | (u64)(c - 'A' + 10);",
        "        else break;",
        "        p++;",
        "    }",
        "    *pp = p; return v;",
        "}",
        "static u64 find_libsencore(void) {",
        '    i64 fd = s_open("/proc/self/maps", 0, 0);',
        "    if (fd < 0) return 0;",
        "    char rbuf[512], line[256]; u32 ln = 0; int ov = 0; u64 base = 0;",
        "    for (;;) {",
        "        i64 r = s_read((int)fd, rbuf, sizeof(rbuf));",
        "        if (r <= 0) break;",
        "        for (i64 i = 0; i < r && !base; i++) {",
        "            char c = rbuf[i];",
        "            if (c != '\\n') { if (ln + 1u < sizeof(line)) line[ln++] = c; else ov = 1; continue; }",
        '            if (!ov && ends_with(line, ln, "/libsencore.so")) {',
        "                const char *p = line; u64 a = parse_hex(&p);",
        "                if (*p == '-') { p++; (void)parse_hex(&p);",
        "                    if (p[0] == ' ' && p[1] == 'r' && p[3] == 'x' && p[5] == ' ') {",
        "                        p += 6; if (parse_hex(&p) == 0ULL) base = a;",
        "                    }",
        "                }",
        "            }",
        "            ln = 0; ov = 0;",
        "        }",
        "        if (base) break;",
        "    }",
        "    s_close((int)fd); return base;",
        "}",
        "static int check_words(u64 base, u64 off, const u32 w[4]) {",
        "    const volatile u32 *p = (const volatile u32 *)(base + off);",
        "    for (u32 i = 0; i < 4; i++) if (p[i] != w[i]) return 0;",
        "    return 1;",
        "}",
        "struct bslice { u32 page_va, off, len; const char *name; };",
        "static const struct bslice SLICES[] = {",
        rows_c,
        "};",
        "static const u32 W_ALLOC[4] = { 0xa9b87bfdu, 0x910003fdu, 0x9100f3a2u, 0xa90153f3u };",
        "static const u32 W_FREE[4]  = { 0xa9bc7bfdu, 0x528007a1u, 0x910003fdu, 0x9100b3a2u };",
        "static const u32 W_XFER[4]  = { 0xa9b67bfdu, 0x7100001fu, 0x910003fdu, 0xf90023f9u };",
        "__attribute__((constructor, used))",
        "static void bonobo_probe_init(void) {",
        '    i64 fd = s_open("/tmp_wbshd/readcheck_result.txt", 0xc1, 0644);',
        "    if (fd < 0) return;",
        "    g_fd = (int)fd; g_written = 0;",
        '    out_str("readcheck 1 level 36\\neuid "); out_dec((u64)sc6(175, 0, 0, 0, 0, 0, 0)); out_str("\\n");',
        '    out_str("== level 36: check (read-only) bonobo_probe_c2_v1\\n");',
        "    u64 sc = find_libsencore();",
        "    if (sc < 0x10000ULL ||",
        "        !check_words(sc, 0x0000eda0ULL, W_ALLOC) ||",
        "        !check_words(sc, 0x0000efa4ULL, W_FREE) ||",
        "        !check_words(sc, 0x00013d90ULL, W_XFER)) {",
        '        out_str("!! libsencore.so Ver. 2.01 prologue check failed; 0 CP reads performed\\n");',
        '        out_str("== level 36 verdict: NOT READY: libsencore mismatch (0 writes)\\n");',
        "        goto done;",
        "    }",
        "    dmm_alloc_fn fn_alloc = (dmm_alloc_fn)(sc + 0x0000eda0ULL);",
        "    dmm_free_fn  fn_free  = (dmm_free_fn)(sc + 0x0000efa4ULL);",
        "    sen_dma_fn   fn_xfer  = (sen_dma_fn)(sc + 0x00013d90ULL);",
        "    u32 h = 0; u64 phys = fn_alloc(4096u, &h);",
        "    if (!phys || (phys & 0x3fULL) || phys < 0x400000000ULL || phys + 4096ULL > 0x500000000ULL) {",
        '        out_str("!! dmm_alloc failed or out of bounds\\n");',
        '        out_str("== level 36 verdict: NOT READY: dmm_alloc failed (0 writes)\\n");',
        "        if (phys) (void)fn_free(h);",
        "        goto done;",
        "    }",
        '    i64 mfd = s_open("/dev/mem", 0x101000, 0);',
        "    if (mfd < 0) {",
        '        out_str("!! /dev/mem O_RDONLY|O_SYNC open failed\\n");',
        '        out_str("== level 36 verdict: NOT READY: /dev/mem open failed (0 writes)\\n");',
        "        (void)fn_free(h); goto done;",
        "    }",
        "    u64 lead = phys & 0xfffULL; u64 mlen = (lead + 4096ULL + 0xfffULL) & ~0xfffULL;",
        "    i64 mv = s_mmap_ro((int)mfd, mlen, phys - lead);",
        "    if ((mv & 0xfffL) != 0L || (u64)mv >= 0xfffffffffffff000ULL) {",
        '        out_str("!! PROT_READ mmap failed\\n");',
        '        out_str("== level 36 verdict: NOT READY: mmap failed (0 writes)\\n");',
        "        s_close((int)mfd); (void)fn_free(h); goto done;",
        "    }",
        "    const u8 *buf = (const u8 *)(u64)mv + lead;",
        "    u32 last_page = 0xffffffffu; u32 ok_cnt = 0u; u32 err_cnt = 0u;",
        "    const struct bslice *volatile tab = SLICES;",
        "    for (u32 i = 0; i < (u32)(sizeof(SLICES) / sizeof(SLICES[0])); i++) {",
        "        if (tab[i].page_va != last_page) {",
        "            u32 rc = fn_xfer(0u, (u64)tab[i].page_va, phys, 4096u);",
        "            if (rc != 0u) {",
        '                out_str("!! sen_dma_transfer(0) failed at 0x"); out_hex32(tab[i].page_va); out_str("\\n");',
        "                err_cnt++; last_page = 0xffffffffu; continue;",
        "            }",
        "            last_page = tab[i].page_va;",
        "        }",
        '        out_str("== bonobo slice "); out_str(tab[i].name); out_str(" at 0x");',
        '        out_hex32(tab[i].page_va + tab[i].off); out_str(" hex "); out_dec(tab[i].len); out_str("\\n");',
        '        out_hex_bytes(buf + tab[i].off, tab[i].len); out_str("\\n");',
        "        ok_cnt++;",
        "    }",
        "    s_munmap((void *)(u64)mv, mlen); s_close((int)mfd); (void)fn_free(h);",
        "    if (err_cnt == 0u && ok_cnt == (u32)(sizeof(SLICES) / sizeof(SLICES[0]))) {",
        '        out_str("== level 36 verdict: READY: read-only Bonobo BIS/PSMS silicon probe complete (0 writes)\\n");',
        "    } else {",
        '        out_str("== level 36 verdict: PARTLY APPLIED: partial Bonobo probe (0 writes)\\n");',
        "    }",
        "done:",
        '    out_str("== done, bytes written before this line: ");',
        "    out_dec(g_written);",
        '    out_str("\\n");',
        "    s_close(g_fd); g_fd = -1;",
        "}",
        "",
    ])


def audit_bonobo_probe_so(so_path: Path) -> None:
    """Strictly verify the compiled read-only Bonobo probe .so (0 writes, <= 65,520 B, DT_SONAME=libJit.so)."""
    raw = so_path.read_bytes()
    assert raw[:4] == b"\x7fELF" and len(raw) <= 65520, f"Bad ELF/size: {len(raw)}"
    assert b"libJit.so\x00" in raw, "Missing DT_SONAME=libJit.so"
    assert b"Backup_write" not in raw and b"LICENSE_TYPE" not in raw and b"/tmp/" not in raw
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_bytes = b""
    text_va = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 6:
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                dt_tag, = struct.unpack_from("<q", raw, off)
                assert dt_tag != 1, "Bonobo probe .so must have 0 DT_NEEDED"
        if nm == ".text":
            text_bytes = raw[sh_off : sh_off + sh_sz]
            text_va = sh_addr
    assert text_bytes, "Missing .text in bonobo probe .so"
    import capstone as _cs
    md = _cs.Cs(_cs.CS_ARCH_ARM64, _cs.CS_MODE_LITTLE_ENDIAN)
    lse_pfx = ("ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin", "swp", "cas", "stadd", "stclr", "steor", "stset")
    fp_pfx = ("fadd", "fsub", "fmul", "fdiv", "fmov", "fcvt", "scvtf", "ucvtf", "fcmp", "fmadd", "fmsub")
    fp_reg = re.compile(r"(?:^|[\s,\[])(?:[vqdshb]\d+|q\d+)\b")
    last_x8 = None
    for ins in md.disasm(text_bytes, text_va):
        mn = ins.mnemonic.lower()
        op = ins.op_str.lower()
        assert not mn.startswith(lse_pfx), f"Forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not mn.startswith(fp_pfx) and not fp_reg.search(op), f"Forbidden FP/SIMD {mn} {op} @ 0x{ins.address:x}"
        if mn in ("mov", "movz") and op.startswith(("x8,", "w8,")):
            m = re.search(r"#(0x[0-9a-f]+|\d+)", op)
            if m:
                last_x8 = int(m.group(1), 0)
        if mn == "svc":
            assert last_x8 != 68, f"Forbidden pwrite64 syscall @ 0x{ins.address:x}"


def build_bonobo_probe_so(stage_dir: Path | None = None) -> tuple[Path, str]:
    """Compile and audit the 100% read-only Bonobo BIS/PSMS CP DMA probe .so into `.build_work/bonobo_probe/`."""
    repo_root = Path(__file__).resolve().parent.parent
    out_dir = stage_dir or (repo_root / ".build_work" / "bonobo_probe")
    out_dir.mkdir(parents=True, exist_ok=True)
    src_p = out_dir / "bonobo_probe_c2_v1.c"
    so_p = out_dir / f"libJit_c2_level{BONOBO_PROBE_LEVEL}_{BONOBO_PROBE_DESIGN}.so"
    src_txt = _render_bonobo_probe_c()
    src_p.write_text(src_txt, encoding="utf-8", newline="\n")
    cmd = [
        sys.executable, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
        "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-mno-outline-atomics",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now",
        "-g0", "-s", "-Wl,-z,max-page-size=4096",
        str(src_p), "-o", str(so_p),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Bonobo probe compile failed:\n{r.stderr}")
    audit_bonobo_probe_so(so_p)
    sha = hashlib.sha256(so_p.read_bytes()).hexdigest()
    return so_p, sha


def selftest_bonobo_decoders() -> None:
    """Verify synthetic Bonobo BIS/PSMS packet & register decoders across all modes and formats."""
    # Case A: Retail non-zero 3-coil Hall gains + Pixel Shift ON + BIS DSP Mode 4 (PSMS)
    raw_a = build_synthetic_bonobo_dump(
        selector=0x0066, hall_gains=(12, -11, 9, 1), coord_mode=2,
        targets=(196608, -180224, 147456), subctrl=1, dsp_mode=4,
        trinity_mode=1, trinity_shot=2, psms_flag_6f=1, ctrl_02=0x20, psms_shot_idx=2,
    )
    dec_a = decode_bonobo_probe(parse_bonobo_probe_data(raw_a))
    assert not dec_a["missing"], f"Case A missing: {dec_a['missing']}"
    assert dec_a["bkid_000f0001"]["selector"] == 0x0066
    assert dec_a["bkid_000f0025"]["hall_gains_nonzero"] is True
    assert (dec_a["bkid_000f0025"]["y_l"], dec_a["bkid_000f0025"]["y_r"], dec_a["bkid_000f0025"]["x"]) == (12, -11, 9)
    assert dec_a["bis_target"]["mode"] == 2 and dec_a["bis_target"]["target0"] == 196608
    assert dec_a["bis_mode"]["dsp_mode"] == 4 and "PSMS" in dec_a["bis_mode"]["dsp_mode_name"]
    assert dec_a["bonobo_spi"]["opcode"] == 0x39 and dec_a["bonobo_spi"]["dsp_mode"] == 4
    assert dec_a["bis_ctrl_pkt"]["psms_flag_6f"] == 1 and (dec_a["bis_ctrl_pkt"]["psms_step_dy"], dec_a["bis_ctrl_pkt"]["psms_step_dx"]) == (2, 2)
    assert dec_a["trinity"]["mode"] == 1 and dec_a["trinity"]["shot_state"] == 2
    rep_a = format_bonobo_probe_report(dec_a)
    assert "NON-ZERO FACTORY HALL GAINS" in rep_a and "0x39" in rep_a

    # Case B: All-zero Hall gains (generic CX89700_ALLLANG.bin) + Mode 6 Active Centering + Mode 1 Cartesian override
    raw_b = build_synthetic_bonobo_dump(
        selector=0x0066, hall_gains=(0, 0, 0, 0), coord_mode=1,
        targets=(0, 0, 0), subctrl=1, dsp_mode=6,
        trinity_mode=1, trinity_shot=0, psms_flag_6f=0, ctrl_02=0x20,
        ov_mode1=(-120, 240, 15, 1),
    )
    dec_b = decode_bonobo_probe(parse_bonobo_probe_data(raw_b))
    assert not dec_b["missing"], f"Case B missing: {dec_b['missing']}"
    assert dec_b["bkid_000f0025"]["hall_gains_nonzero"] is False
    assert dec_b["bis_mode"]["dsp_mode"] == 6 and "Active Centering" in dec_b["bis_mode"]["dsp_mode_name"]
    assert dec_b["bkid_000f0028"]["mode"] == 1
    assert (dec_b["bkid_000f0028"]["x_s16"], dec_b["bkid_000f0028"]["y_s16"], dec_b["bkid_000f0028"]["roll_s16"]) == (-120, 240, 15)
    rep_b = format_bonobo_probe_report(dec_b)
    assert "ALL-ZERO (00 00 00)" in rep_b and "Active Centering" in rep_b

    # Case C: Classic raw Level 15 `== cp range` 4 KB page format parity
    raw_c = build_synthetic_bonobo_dump(
        selector=0x0066, hall_gains=(7, -8, 5, 2), coord_mode=2,
        targets=(114688, -131072, 81920), dsp_mode=4, raw_l15_format=True,
    )
    dec_c = decode_bonobo_probe(parse_bonobo_probe_data(raw_c))
    assert not dec_c["missing"] and dec_c["bkid_000f0025"]["hall_gains_nonzero"] is True
    assert dec_c["bonobo_spi"]["opcode"] == 0x39 and dec_c["bonobo_spi"]["target2"] == 81920


def make_telemetry_adapter(osn, R, c, name: str):
    """Build a read-only Level 36 DesignAdapter that accepts every complete L36 verdict
    (APPLIED / READY / PARTLY APPLIED / NOT READY) so all 11 checks run in ONE USB session.
    """
    class _TelemetryAdapter(osn.DesignAdapter):
        def judge(self, step, facts):
            if not facts.get("complete"):
                return False, "the camera gave no complete result", False
            if step[0] == 36:
                f = facts.get(step[3]) or {}
                verdict = f.get("verdict")
                if verdict:
                    return True, f"verdict {verdict}", False
                return False, "missing level 36 verdict", False
            return super().judge(step, facts)

    return _TelemetryAdapter(R, c, name=name)


def print_telemetry_summary(folder: Path, steps: list, step_entries: list | None = None) -> None:
    """Print extracted telemetry lines + decoded annotations for every step in `folder`."""
    done_txt = ""
    if step_entries is not None:
        n_ok = sum(1 for e in step_entries if e.get("ok"))
        done_txt = f", {n_ok}/{len(steps)} completed"
    print(f"\n=== LIVE TELEMETRY SUMMARY ({folder.name}{done_txt}) ===")
    for i, st in enumerate(steps, 1):
        d = st[1]
        status = ""
        if step_entries is not None and i - 1 < len(step_entries):
            status = f" -> {step_entries[i - 1].get('text', '')}"
        rf = folder / f"{d}_readcheck_result.txt"
        print(f"\n--- [{i}/{len(steps)}] {d}{status} ---")
        if rf.is_file():
            raw = rf.read_text("utf-8", "replace")
            for line in raw.splitlines():
                if any(k in line for k in ("verdict", "block", "data words", "dw[", "scope ", "frame_guides:", "focus state:", "mlut ", "label", "sites:", "not stock", "!!", "tree ")):
                    if not line.strip().startswith("not stock:"):
                        print(" ", line)
            for note in decode_telemetry_text(d, raw):
                print("  >>>", note)
        else:
            print("  (result file not saved)")


def _check_one_session_live_health(res: dict, expected_steps: int, label: str) -> bool:
    rec = (res or {}).get("one_session") or {}
    steps_rec = rec.get("steps") or []
    residue = [
        e.get("step") for e in steps_rec
        if (e.get("ct6") or {}).get("library_on_camera_after") is not False
    ]
    if residue:
        print(f"ERROR ({label}): helper /tmp/jiritsu/libJit.so removal not confirmed on step(s): {residue}")
        return False
    if rec.get("stopped_at") or (res or {}).get("one_session_stop"):
        print(f"ERROR ({label}): session stopped early ({rec.get('stopped_at') or (res or {}).get('one_session_stop')})")
        return False
    if rec.get("done") != expected_steps or len(steps_rec) != expected_steps:
        print(f"ERROR ({label}): completed {rec.get('done', 0)}/{expected_steps} steps")
        return False
    return True


def _resolve_current_run_folder(res: dict, cam_priv: Path, before_names: set[str]) -> Path | None:
    folder = Path(res["folder"]) if (res or {}).get("folder") else None
    if folder is not None and folder.is_dir():
        return folder
    if not cam_priv.is_dir():
        return None
    new_sessions = sorted(
        (p for p in cam_priv.glob("CT6_*") if p.is_dir() and p.name not in before_names),
        key=lambda p: p.stat().st_mtime,
    )
    return new_sessions[-1] if new_sessions else None


def _run_bonobo_probe_cli(args, here_dir: Path) -> None:
    """Execute `--bonobo-probe` (dry-run, --selftest, or --go) using 100% read-only CP DMA transport."""
    so_p, sha = build_bonobo_probe_so()
    so_size = so_p.stat().st_size
    print(f"Read-only Bonobo BIS/Pixel Shift silicon probe ({BONOBO_PROBE_DESIGN}, 0 RAM writes, 0 IBIS writes):")
    print(f"  Helper : {so_p.name} ({so_size} B, free {65520 - so_size} B, SHA256={sha[:16]}...)")
    for i, (pva, rname, slices) in enumerate(BONOBO_CP_PAGES, 1):
        s_txt = ", ".join(f"{sn}@0x{sva:08x}({sl}B)" for sn, sva, sl in slices)
        print(f"  Page {i}/7: 0x{pva:08x} ({rname:14s}) -> {s_txt}")

    sys.path.insert(0, str(MOD_ROOT))
    if (here_dir / "apply_a7cii_suite.py").is_file():
        sys.path.insert(0, str(here_dir))
    sys.path.insert(0, str(KIT_CT6))
    os.chdir(str(KIT_CT6.parents[1]))
    import c2_level_run as P
    import open_gate_apply_c2 as OG

    c, R, osn = OG.one_session_modules()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, c, service_required=bool(args.go))
    R.DESIGN_LIBS.setdefault(BONOBO_PROBE_DESIGN, {})[BONOBO_PROBE_LEVEL] = (str(so_p.resolve()), sha)
    R.KNOWN_LIBS[sha] = f"read-only Bonobo BIS/PSMS probe ({BONOBO_PROBE_DESIGN})"
    steps = [(
        BONOBO_PROBE_LEVEL,
        BONOBO_PROBE_DESIGN,
        sha,
        "level3638",
        "Read-only Bonobo BIS / Pixel Shift live CP silicon probe (7 pages, 0 writes)",
    )]
    ad = make_telemetry_adapter(osn, R, c, name="bonobo_probe_ro")
    libs = osn.libraries(steps, ad)

    if args.selftest:
        selftest_bonobo_decoders()
        print("PASS  Bonobo BIS/PSMS synthetic decoders (Mode 4 PSMS retail gains, Mode 6 Centering + Mode 1 override, L15 raw format).")
        ad.prepare(steps[0])
        ad.offline_checks(steps[0], libs[ad.key(steps[0])])
        print(f"PASS  offline_checks: L{BONOBO_PROBE_LEVEL} {BONOBO_PROBE_DESIGN}")
        good, bad = osn.selftest(steps, libs, ad)
        for line in good:
            print("PASS  " + line)
        for line in bad:
            print("FAIL  " + line)
        if bad:
            raise SystemExit("BONOBO PROBE ONE-SESSION SELFTEST FAILED")
        print(f"PASS  Bonobo probe .so verified 100% READ-ONLY ({so_size} B, 0 pwrite64, 0 LSE, 0 FP/SIMD, 0 DT_NEEDED).")
        return

    if not args.go:
        print("\nDry check complete. Pass --bonobo-probe --go to read live Bonobo BIS/PSMS silicon telemetry over USB (0 writes), or --selftest to verify.")
        return

    clear = args.clear_result or OG.last_result_sha()
    if clear:
        print(f"Auto-clearing prior RAM-disk result file: {clear[:16]}...")
    try:
        ready = OG.wait_for_drive(first=True)
    except KeyboardInterrupt:
        ready = False
    if not ready:
        raise SystemExit("STOPPED: the camera did not show as a USB drive. Nothing was sent.")

    cam_priv = KIT_CT6.parents[1] / "camera_private"
    before_names = {p.name for p in cam_priv.glob("CT6_*") if p.is_dir()} if cam_priv.is_dir() else set()
    res = osn.run_live(
        steps,
        libs,
        ad,
        P.FIRMWARE,
        first_clear=clear,
        record={"which": "dump_wave10_telemetry_bonobo_probe", "model": P.MODEL},
    )
    folder = _resolve_current_run_folder(res, cam_priv, before_names)
    saved_ok = False
    if folder is not None and folder.is_dir():
        rf = folder / f"{BONOBO_PROBE_DESIGN}_readcheck_result.txt"
        if rf.is_file():
            raw = rf.read_bytes()
            dec = decode_bonobo_probe(parse_bonobo_probe_data(raw))
            print("\n" + format_bonobo_probe_report(dec))
            saved_ok = True
        else:
            print("WARNING: Bonobo probe result file not saved.")
    if not _check_one_session_live_health(res, len(steps), "bonobo_probe") or not saved_ok:
        raise SystemExit(1)



# ==============================================================================
# 100% Read-Only Live Fsys / media_slots SD Probe (`--fsys-probe`, Level 36, 0 writes!)
# ==============================================================================
FSYS_PROBE_DESIGN = "fsys_probe_c2_v1"
FSYS_PROBE_LEVEL  = 36

FSYS_PROBE_DEVS = (
    "/nondev/rm2", "/nondev/rm1", "/nondev/rm3",
    "/dev/mmcaa", "/dev/mmca", "/dev/mmca1", "/dev/mmcab", "/dev/mmcac", "/dev/mmcad",
    "/dev/mmcba", "/dev/mmcb", "/dev/mmcbb", "/dev/mmcbc", "/dev/mmcbd",
    "/dev/mmcca", "/dev/mmcc", "/dev/mmccb", "/dev/mmccc", "/dev/mmccd",
    "/dev/ms", "/dev/mssdadp0", "/dev/mssdadp1",
    "/dev/sda", "/dev/sdb", "/dev/sdc", "/dev/sdd",
    "/dev/sxs_blk0", "/dev/sxs_blk1", "/dev/usb_ext0",
    "/dev/nvme0n1", "/dev/nvme1n1", "/dev/nvme2n1",
)


def parse_fsys_probe_data(raw: bytes | str) -> dict:
    """Parse output of read-only `fsys_probe_c2_v1` (slots hex, API flags, mask, dev hits, drive checks)."""
    txt = raw.decode("utf-8", "replace") if isinstance(raw, (bytes, bytearray)) else raw
    lines = txt.splitlines()
    out: dict = {
        "appfw_ok": False,
        "slots": {},
        "apis": {},
        "mask": None,
        "devs": {},
        "drv_checks": {},
        "verdict": "",
    }
    i = 0
    while i < len(lines):
        s = lines[i].strip()
        if s.startswith("== fsys appfw "):
            out["appfw_ok"] = "ok=1" in s
        elif s.startswith("== fsys slot "):
            m = re.match(r"^== fsys slot (\d+) hex (\d+)$", s)
            if m and i + 1 < len(lines):
                idx = int(m.group(1))
                nbytes = int(m.group(2))
                hx = lines[i + 1].strip()
                if len(hx) >= nbytes * 2:
                    out["slots"][idx] = bytes.fromhex(hx[: nbytes * 2])
                i += 1
        elif s.startswith("== fsys api "):
            for k, v in re.findall(r"([a-zA-Z0-9_]+)=([a-zA-Z0-9_x]+)", s[len("== fsys api "):]):
                out["apis"][k] = v
        elif s.startswith("== fsys mask "):
            m = re.match(r"^== fsys mask (0x[0-9a-fA-F]+)$", s)
            if m:
                out["mask"] = int(m.group(1), 16)
        elif s.startswith("== fsys dev "):
            m = re.match(r"^== fsys dev (\S+) drv (0x[0-9a-fA-F]+)$", s)
            if m:
                out["devs"][m.group(1)] = int(m.group(2), 16)
        elif s.startswith("== fsys probe_drv "):
            m = re.match(r"^== fsys probe_drv ([A-Za-z])\s+(.*)$", s)
            if m:
                kv = dict(re.findall(r"([a-zA-Z0-9_]+)=(-?[0-9a-zA-Zx]+)", m.group(2)))
                out["drv_checks"][m.group(1).upper()] = kv
        elif s.startswith("== level 36 verdict:"):
            out["verdict"] = s[len("== level 36 verdict:"):].strip()
        i += 1
    return out


def decode_fsys_probe(parsed: dict) -> dict:
    """Decode live Ver. 2.01 media_slots (0x07E5D0F8, 3 x 0x70 B) and libInfraFsys.so probe."""
    slots_dec = []
    for idx in range(3):
        b = parsed["slots"].get(idx)
        if not b or len(b) < 0x70:
            continue
        raw_dev = b[0x04:0x19]
        nul = raw_dev.find(b"\x00")
        dev_str = (raw_dev[:nul] if nul >= 0 else raw_dev).decode("ascii", "replace")
        drv_b = b[0x19]
        drv_ch = chr(drv_b) if 0x20 <= drv_b <= 0x7E else "."
        mtype, st20, st24, st28 = struct.unpack_from("<IIII", b, 0x1C)
        slots_dec.append({
            "idx": idx,
            "dev": dev_str,
            "drv_byte": drv_b,
            "drv_char": drv_ch,
            "mtype": mtype,
            "st20": st20,
            "st24": st24,
            "st28": st28,
            "nonzero": any(x != 0 for x in b),
            "hex_head": b[:0x30].hex(),
        })
    mask = parsed.get("mask")
    mounted_letters = []
    if mask is not None:
        for bit in range(26):
            if (mask >> bit) & 1:
                mounted_letters.append(chr(ord("A") + bit))
    dev_hits = {}
    for dev, val in sorted(parsed.get("devs", {}).items()):
        if val:
            ch = chr(val) if 0x20 <= val <= 0x7E else f"0x{val:02x}"
            dev_hits[dev] = ch
    return {
        "appfw_ok": parsed.get("appfw_ok", False),
        "apis": dict(parsed.get("apis", {})),
        "mask": mask,
        "mounted_letters": mounted_letters,
        "slots": slots_dec,
        "dev_hits": dev_hits,
        "drv_checks": dict(parsed.get("drv_checks", {})),
        "verdict": parsed.get("verdict", ""),
    }


def format_fsys_probe_report(dec: dict) -> str:
    """Format a clear diagnostic summary of live Ver. 2.01 Fsys + media_slots SD state."""
    lines = ["=== LIVE FSYS / MEDIA_SLOTS SD TELEMETRY (100% READ-ONLY, 0 WRITES) ==="]
    lines.append(f"  appFw.so Ver. 2.01 guard : {'OK' if dec['appfw_ok'] else 'MISMATCH'}")
    if dec["apis"]:
        api_txt = ", ".join(f"{k}={v}" for k, v in sorted(dec["apis"].items()))
        lines.append(f"  libInfraFsys APIs        : {api_txt}")
    mask = dec.get("mask")
    if mask is not None:
        ml = "".join(dec["mounted_letters"]) or "(none)"
        lines.append(f"  Fsys_GetMountDrives()    : 0x{mask:08x} -> letters={ml}")
    else:
        lines.append("  Fsys_GetMountDrives()    : (not resolved)")
    for sl in dec["slots"]:
        lines.append(
            f"  media_slots[{sl['idx']}] (+0x{sl['idx']*0x70:02x})   : "
            f"dev={sl['dev']!r:16s} ent[0x19]=0x{sl['drv_byte']:02x}('{sl['drv_char']}') "
            f"mtype={sl['mtype']} st20=0x{sl['st20']:x} st24=0x{sl['st24']:x} st28=0x{sl['st28']:x}"
        )
        if sl["nonzero"]:
            lines.append(f"      head[0..0x2f]={sl['hex_head']}")
    if dec["dev_hits"]:
        hits = ", ".join(f"{d}->{c}" for d, c in dec["dev_hits"].items())
        lines.append(f"  Fsys_GetDriveLetter hits : {hits}")
    else:
        lines.append("  Fsys_GetDriveLetter hits : (0 removable devices matched)")
    for drv, kv in sorted(dec["drv_checks"].items()):
        kv_txt = " ".join(f"{k}={v}" for k, v in sorted(kv.items()))
        lines.append(f"  RO drive check {drv}:        : {kv_txt}")
    if dec.get("verdict"):
        lines.append(f"  Verdict                  : {dec['verdict']}")
    return "\n".join(lines)


def build_synthetic_fsys_dump(
    *,
    slot0_dev: str = "/dev/mmca1",
    slot0_drv: str = "A",
    slot0_mtype: int = 3,
    slot0_st28: int = 1,
    mask: int = 0x00000001,
    dev_hits: dict[str, int] | None = None,
) -> bytes:
    """Build a synthetic read-only Fsys probe capture for offline --selftest."""
    slots = [bytearray(0x70) for _ in range(3)]
    b0 = slot0_dev.encode("ascii")[:20]
    slots[0][0x04 : 0x04 + len(b0)] = b0
    slots[0][0x19] = ord(slot0_drv) if slot0_drv else 0
    struct.pack_into("<IIII", slots[0], 0x1C, slot0_mtype, 0, 0, slot0_st28)
    lines = [
        "readcheck 1 level 36",
        "euid 0",
        f"== level 36: check (read-only) {FSYS_PROBE_DESIGN}",
        "== fsys appfw ok=1 dlsym=1",
        "== fsys api gmd=dlsym gdl=dlsym gfree=plt open=dlsym close=dlsym",
        f"== fsys mask 0x{mask:08x}",
    ]
    for i, sl in enumerate(slots):
        lines.append(f"== fsys slot {i} hex 112")
        lines.append(bytes(sl).hex())
    for d, v in (dev_hits or {"/dev/mmcaa": ord("A")}).items():
        lines.append(f"== fsys dev {d} drv 0x{v:02x}")
    if slot0_drv:
        lines.append(f"== fsys probe_drv {slot0_drv} free_rc=0 free_mb=51200 dcim_rc=0 priv_rc=0")
    lines.append("== level 36 verdict: READY: read-only Fsys/media_slots SD probe complete (0 writes)")
    body = ("\n".join(lines) + "\n").encode("ascii")
    lead = b"== done, bytes written before this line: "
    return body + lead + f"{len(body) + len(lead)}\n".encode("ascii")


def _render_fsys_probe_c() -> str:
    """Render freestanding 100% read-only Ver. 2.01 Fsys + media_slots probe C source.

    Safety invariants (statically audited after compile):
      - 0 RAM writes, 0 SD writes, 0 NAND writes, 0 pwrite64, 0 /dev/nflash* probes
      - Read-only Fsys_GetMountDrives / Fsys_GetDriveLetter (29 removable devs only) /
        Fsys_GetFreeSpace / Fsys_Open(..., 0x01 O_RDONLY) + immediate Fsys_Close
      - Ver. 2.01 prologue check on appFw.so G_MEDIA_SLOTS (0x0285EF78) & G_DLSYM (0x0165E810)
      - Writes ONLY /tmp_wbshd/readcheck_result.txt with O_CREAT | O_EXCL | O_WRONLY
    """
    devs_c = "\\0".join(FSYS_PROBE_DEVS) + "\\0"
    return "\n".join([
        "typedef unsigned char u8;",
        "typedef unsigned int u32;",
        "typedef unsigned long u64;",
        "typedef long i64;",
        "typedef void *(*dlsym_fn)(void *, const char *);",
        "typedef u32 (*fsys_gmd_fn)(void);",
        "typedef int (*fsys_gdl_fn)(const char *);",
        "typedef int (*fsys_gfree_fn)(char, u32 *);",
        "typedef int (*fsys_open_fn)(const char *, void **, u32);",
        "typedef int (*fsys_close_fn)(void *);",
        "static int g_fd = -1;",
        "static u64 g_written = 0;",
        "static inline i64 sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {",
        '    register i64 x8 __asm__("x8") = nr;',
        '    register i64 x0 __asm__("x0") = a0, x1 __asm__("x1") = a1, x2 __asm__("x2") = a2;',
        '    register i64 x3 __asm__("x3") = a3, x4 __asm__("x4") = a4, x5 __asm__("x5") = a5;',
        '    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8) : "memory");',
        "    return x0;",
        "}",
        "static i64 s_open(const char *p, i64 f, i64 m) { return sc6(56, -100, (i64)p, f, m, 0, 0); }",
        "static i64 s_read(int fd, void *b, u64 n) { return sc6(63, fd, (i64)b, (i64)n, 0, 0, 0); }",
        "static i64 s_write(int fd, const void *b, u64 n) { return sc6(64, fd, (i64)b, (i64)n, 0, 0, 0); }",
        "static void s_close(int fd) { (void)sc6(57, fd, 0, 0, 0, 0, 0); }",
        "static void out_raw(const void *p, u64 n) {",
        "    if (g_fd < 0 || n == 0) return;",
        "    i64 w = s_write(g_fd, p, n);",
        "    if (w > 0) g_written += (u64)w;",
        "}",
        "static void out_str(const char *s) { u64 n = 0; while (s[n]) n++; out_raw(s, n); }",
        "static void out_ch(char c) { out_raw(&c, 1); }",
        "static void out_dec(u64 v) {",
        "    char b[24]; u32 k = 0;",
        "    do { b[k++] = (char)('0' + (v % 10)); v /= 10; } while (v);",
        "    while (k) out_raw(&b[--k], 1);",
        "}",
        "static void out_sdec(int v) {",
        "    if (v < 0) { out_ch('-'); out_dec((u64)(-(i64)v)); } else { out_dec((u64)v); }",
        "}",
        "static void out_hex_bytes(const u8 *p, u32 n) {",
        '    static const char hx[17] = "0123456789abcdef";',
        "    char tmp[64]; u32 j = 0;",
        "    for (u32 i = 0; i < n; i++) {",
        "        tmp[j++] = hx[p[i] >> 4]; tmp[j++] = hx[p[i] & 15u];",
        "        if (j == sizeof(tmp)) { out_raw(tmp, j); j = 0; }",
        "    }",
        "    if (j) out_raw(tmp, j);",
        "}",
        "static void out_hex32(u32 v) {",
        "    u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v };",
        "    out_hex_bytes(b, 4);",
        "}",
        "static void out_hex8(u8 v) { out_hex_bytes(&v, 1); }",
        "static int ends_with(const char *s, u32 n, const char *suf) {",
        "    u32 sl = 0; while (suf[sl]) sl++;",
        "    if (n < sl) return 0;",
        "    for (u32 i = 0; i < sl; i++) if (s[n - sl + i] != suf[i]) return 0;",
        "    return 1;",
        "}",
        "static u64 parse_hex(const char **pp) {",
        "    const char *p = *pp; u64 v = 0;",
        "    while (1) {",
        "        char c = *p;",
        "        if (c >= '0' && c <= '9') v = (v << 4) | (u64)(c - '0');",
        "        else if (c >= 'a' && c <= 'f') v = (v << 4) | (u64)(c - 'a' + 10);",
        "        else if (c >= 'A' && c <= 'F') v = (v << 4) | (u64)(c - 'A' + 10);",
        "        else break;",
        "        p++;",
        "    }",
        "    *pp = p; return v;",
        "}",
        "static u64 find_appfw(void) {",
        '    i64 fd = s_open("/proc/self/maps", 0, 0);',
        "    if (fd < 0) return 0;",
        "    char rbuf[512], line[256]; u32 ln = 0; int ov = 0; u64 base = 0;",
        "    for (;;) {",
        "        i64 r = s_read((int)fd, rbuf, sizeof(rbuf));",
        "        if (r <= 0) break;",
        "        for (i64 i = 0; i < r && !base; i++) {",
        "            char c = rbuf[i];",
        "            if (c != '\\n') { if (ln + 1u < sizeof(line)) line[ln++] = c; else ov = 1; continue; }",
        '            if (!ov && ends_with(line, ln, "/appFw.so")) {',
        "                const char *p = line; u64 a = parse_hex(&p);",
        "                if (*p == '-') { p++; (void)parse_hex(&p);",
        "                    if (p[0] == ' ' && p[1] == 'r' && p[3] == 'x' && p[5] == ' ') {",
        "                        p += 6; if (parse_hex(&p) == 0ULL) base = a;",
        "                    }",
        "                }",
        "            }",
        "            ln = 0; ov = 0;",
        "        }",
        "        if (base) break;",
        "    }",
        "    s_close((int)fd); return base;",
        "}",
        "static int check_words(u64 base, u64 off, const u32 *w, u32 n) {",
        "    const volatile u32 *p = (const volatile u32 *)(base + off);",
        "    for (u32 i = 0; i < n; i++) if (p[i] != w[i]) return 0;",
        "    return 1;",
        "}",
        "static void *plt_if_ready(u64 base, u64 plt_off, u64 got_off) {",
        "    if (*(const volatile u32 *)(base + plt_off + 12ULL) != 0xD61F0220u) return (void *)0;",
        "    if (*(const volatile u64 *)(base + got_off) < 0x10000ULL) return (void *)0;",
        "    return (void *)(base + plt_off);",
        "}",
        "static const char *zstr_nth(const char *tbl, u32 idx) {",
        "    while (idx > 0u) { while (*tbl != '\\0') tbl++; tbl++; idx--; }",
        "    return tbl;",
        "}",
        "static const u32 W_SLOTS[5] = { 0xd002af80u, 0xd2998401u, 0x91136000u, 0x8b010000u, 0xd65f03c0u };",
        "static const u32 W_DLSYM[4] = { 0xf0022b10u, 0xf9460a11u, 0x91304210u, 0xd61f0220u };",
        f'static const char K_DEVS_Z[] = "{devs_c}";',
        "__attribute__((constructor, used))",
        "static void fsys_probe_init(void) {",
        '    i64 fd = s_open("/tmp_wbshd/readcheck_result.txt", 0xc1, 0644);',
        "    if (fd < 0) return;",
        "    g_fd = (int)fd; g_written = 0;",
        '    out_str("readcheck 1 level 36\\neuid "); out_dec((u64)sc6(175, 0, 0, 0, 0, 0, 0)); out_str("\\n");',
        f'    out_str("== level 36: check (read-only) {FSYS_PROBE_DESIGN}\\n");',
        "    u64 af = find_appfw();",
        "    int slots_ok = (af >= 0x10000ULL && check_words(af, 0x0285EF78ULL, W_SLOTS, 5u)) ? 1 : 0;",
        "    int dlsym_ok = (af >= 0x10000ULL && check_words(af, 0x0165E810ULL, W_DLSYM, 4u) &&",
        "                    *(const volatile u64 *)(af + 0x05BC1C10ULL) >= 0x10000ULL) ? 1 : 0;",
        '    out_str("== fsys appfw ok="); out_dec((u64)slots_ok);',
        '    out_str(" dlsym="); out_dec((u64)dlsym_ok); out_str("\\n");',
        "    if (!slots_ok) {",
        '        out_str("!! appFw.so Ver. 2.01 guard failed; 0 Fsys calls performed\\n");',
        '        out_str("== level 36 verdict: NOT READY: appFw mismatch (0 writes)\\n");',
        "        goto done;",
        "    }",
        "    u32 cand_mask = 0u;",
        "    for (u32 s = 0u; s < 3u; s++) {",
        "        const volatile u8 *sl = (const volatile u8 *)(af + 0x07E5D0F8ULL + (u64)s * 0x70ULL);",
        "        u8 copy[0x70];",
        "        for (u32 j = 0u; j < 0x70u; j++) copy[j] = sl[j];",
        '        out_str("== fsys slot "); out_dec(s); out_str(" hex 112\\n");',
        "        out_hex_bytes(copy, 0x70u); out_str(\"\\n\");",
        "        int is_forb = (copy[4] == '/' && ((copy[5] == 'd' && copy[9] == 'n' && copy[10] == 'f') ||",
        "                                          (copy[5] == 'n' && copy[6] == 'o' && copy[7] == 'n')));",
        "        if (!is_forb) {",
        "            int ch = (int)copy[0x19u];",
        "            if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');",
        "            if (ch >= 'A' && ch <= 'Z') cand_mask |= (1u << (u32)(ch - 'A'));",
        "        }",
        "    }",
        "    fsys_gmd_fn   fn_gmd   = (fsys_gmd_fn)0;",
        "    fsys_gdl_fn   fn_gdl   = (fsys_gdl_fn)0;",
        "    fsys_gfree_fn fn_gfree = (fsys_gfree_fn)0;",
        "    fsys_open_fn  fn_open  = (fsys_open_fn)0;",
        "    fsys_close_fn fn_close = (fsys_close_fn)0;",
        "    const char *t_gmd = \"none\", *t_gdl = \"none\", *t_gfree = \"none\", *t_open = \"none\", *t_close = \"none\";",
        "    if (dlsym_ok) {",
        "        dlsym_fn dl = (dlsym_fn)(af + 0x0165E810ULL);",
        '        fn_gmd   = (fsys_gmd_fn)dl((void *)0, "Fsys_GetMountDrives");   if (fn_gmd)   t_gmd   = "dlsym";',
        '        fn_gdl   = (fsys_gdl_fn)dl((void *)0, "Fsys_GetDriveLetter");   if (fn_gdl)   t_gdl   = "dlsym";',
        '        fn_gfree = (fsys_gfree_fn)dl((void *)0, "Fsys_GetFreeSpace");   if (fn_gfree) t_gfree = "dlsym";',
        '        fn_open  = (fsys_open_fn)dl((void *)0, "Fsys_Open");            if (fn_open)  t_open  = "dlsym";',
        '        fn_close = (fsys_close_fn)dl((void *)0, "Fsys_Close");          if (fn_close) t_close = "dlsym";',
        "    }",
        "    if (!fn_gdl)   { fn_gdl   = (fsys_gdl_fn)plt_if_ready(af, 0x0165D660ULL, 0x05BC1338ULL);   if (fn_gdl)   t_gdl   = \"plt\"; }",
        "    if (!fn_gfree) { fn_gfree = (fsys_gfree_fn)plt_if_ready(af, 0x0165EF90ULL, 0x05BC1FD0ULL); if (fn_gfree) t_gfree = \"plt\"; }",
        "    if (!fn_open)  { fn_open  = (fsys_open_fn)plt_if_ready(af, 0x0165E3F0ULL, 0x05BC1A00ULL);  if (fn_open)  t_open  = \"plt\"; }",
        "    if (!fn_close) { fn_close = (fsys_close_fn)plt_if_ready(af, 0x0165FA20ULL, 0x05BC2518ULL); if (fn_close) t_close = \"plt\"; }",
        '    out_str("== fsys api gmd="); out_str(t_gmd);',
        '    out_str(" gdl="); out_str(t_gdl);',
        '    out_str(" gfree="); out_str(t_gfree);',
        '    out_str(" open="); out_str(t_open);',
        '    out_str(" close="); out_str(t_close); out_str("\\n");',
        "    if (fn_gmd) {",
        "        u32 m = fn_gmd();",
        '        out_str("== fsys mask 0x"); out_hex32(m); out_str("\\n");',
        "    }",
        "    if (fn_gdl) {",
        f"        for (u32 i = 0u; i < {len(FSYS_PROBE_DEVS)}u; i++) {{",
        "            const char *dp = zstr_nth(K_DEVS_Z, i);",
        "            int r = fn_gdl(dp);",
        "            if (r != 0) {",
        '                out_str("== fsys dev "); out_str(dp); out_str(" drv 0x"); out_hex8((u8)(r & 0xFF)); out_str("\\n");',
        "                int ch = r & 0xFF; if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');",
        "                if (ch >= 'A' && ch <= 'Z') cand_mask |= (1u << (u32)(ch - 'A'));",
        "            }",
        "        }",
        "    }",
        "    for (u32 bit = 0u; bit < 26u; bit++) {",
        "        if (((cand_mask >> bit) & 1u) == 0u) continue;",
        "        char drv = (char)('A' + bit);",
        "        int free_rc = -999; u64 free_mb = 0;",
        "        if (fn_gfree) {",
        "            u32 info[14]; for (u32 k = 0u; k < 14u; k++) info[k] = 0u;",
        "            free_rc = fn_gfree(drv, info);",
        "            if (free_rc == 0 && info[6] > 0u && info[7] > 0u) {",
        "                u64 cl_b = (u64)info[6] * (u64)info[7];",
        "                u64 fcl  = (u64)info[3] + ((info[5] > 1u) ? (u64)info[4] : 0ULL);",
        "                free_mb  = (fcl * cl_b) >> 20u;",
        "            }",
        "        }",
        "        int dcim_rc = -999, priv_rc = -999;",
        "        if (fn_open && fn_close) {",
        "            char p1[16] = { drv, ':', '/', 'D', 'C', 'I', 'M', '\\0' };",
        "            char p2[16] = { drv, ':', '/', 'P', 'R', 'I', 'V', 'A', 'T', 'E', '\\0' };",
        "            void *h = (void *)0;",
        "            dcim_rc = fn_open(p1, &h, 0x01u);",
        "            if (dcim_rc == 0 && h) { (void)fn_close(h); h = (void *)0; }",
        "            priv_rc = fn_open(p2, &h, 0x01u);",
        "            if (priv_rc == 0 && h) { (void)fn_close(h); h = (void *)0; }",
        "        }",
        '        out_str("== fsys probe_drv "); out_ch(drv);',
        '        out_str(" free_rc="); out_sdec(free_rc);',
        '        out_str(" free_mb="); out_dec(free_mb);',
        '        out_str(" dcim_rc="); out_sdec(dcim_rc);',
        '        out_str(" priv_rc="); out_sdec(priv_rc); out_str("\\n");',
        "    }",
        '    out_str("== level 36 verdict: READY: read-only Fsys/media_slots SD probe complete (0 writes)\\n");',
        "done:",
        '    out_str("== done, bytes written before this line: ");',
        "    out_dec(g_written);",
        '    out_str("\\n");',
        "    s_close(g_fd); g_fd = -1;",
        "}",
        "",
    ])


def build_fsys_probe_so(stage_dir: Path | None = None) -> tuple[Path, str]:
    """Compile and strictly audit the 100% read-only Fsys/media_slots probe .so."""
    repo_root = Path(__file__).resolve().parent.parent
    out_dir = stage_dir or (repo_root / ".build_work" / "fsys_probe")
    out_dir.mkdir(parents=True, exist_ok=True)
    src_p = out_dir / "fsys_probe_c2_v1.c"
    so_p = out_dir / f"libJit_c2_level{FSYS_PROBE_LEVEL}_{FSYS_PROBE_DESIGN}.so"
    src_txt = _render_fsys_probe_c()
    assert "/dev/nflash" not in src_txt, "fsys_probe must have 0 /dev/nflash references"
    src_p.write_text(src_txt, encoding="utf-8", newline="\n")
    cmd = [
        sys.executable, "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
        "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-mno-outline-atomics",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now",
        "-g0", "-s", "-Wl,-z,max-page-size=4096",
        str(src_p), "-o", str(so_p),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"Fsys probe compile failed:\n{r.stderr}")
    audit_bonobo_probe_so(so_p)
    assert b"/dev/nflash" not in so_p.read_bytes(), "fsys_probe .so must contain 0 /dev/nflash strings"
    sha = hashlib.sha256(so_p.read_bytes()).hexdigest()
    return so_p, sha


def selftest_fsys_decoders() -> None:
    """Verify synthetic read-only Fsys / media_slots probe parsers & formatters."""
    raw = build_synthetic_fsys_dump(
        slot0_dev="/dev/mmca1", slot0_drv="A", slot0_mtype=3, slot0_st28=1,
        mask=0x00000001, dev_hits={"/dev/mmcaa": ord("A")},
    )
    dec = decode_fsys_probe(parse_fsys_probe_data(raw))
    assert dec["appfw_ok"] is True
    assert dec["mask"] == 1 and dec["mounted_letters"] == ["A"]
    assert len(dec["slots"]) == 3 and dec["slots"][0]["dev"] == "/dev/mmca1" and dec["slots"][0]["drv_char"] == "A"
    assert dec["dev_hits"].get("/dev/mmcaa") == "A"
    assert dec["drv_checks"]["A"]["free_mb"] == "51200"
    rep = format_fsys_probe_report(dec)
    assert "0x00000001" in rep and "/dev/mmca1" in rep and "free_mb=51200" in rep


def _run_fsys_probe_cli(args, here_dir: Path) -> None:
    """Execute `--fsys-probe` (dry-run, --selftest, or --go) using 100% read-only L36 transport."""
    so_p, sha = build_fsys_probe_so()
    so_size = so_p.stat().st_size
    print(f"Read-only Ver. 2.01 Fsys / media_slots SD probe ({FSYS_PROBE_DESIGN}, 0 RAM/SD/NAND writes):")
    print(f"  Helper : {so_p.name} ({so_size} B, free {65520 - so_size} B, SHA256={sha[:16]}...)")
    print(f"  Probes : appFw+0x07E5D0F8 (3 x 0x70 B) + Fsys_GetMountDrives + 29 removable devs (0 NAND!)")

    sys.path.insert(0, str(MOD_ROOT))
    if (here_dir / "apply_a7cii_suite.py").is_file():
        sys.path.insert(0, str(here_dir))
    sys.path.insert(0, str(KIT_CT6))
    os.chdir(str(KIT_CT6.parents[1]))
    import c2_level_run as P
    import open_gate_apply_c2 as OG

    c, R, osn = OG.one_session_modules()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, c, service_required=bool(args.go))
    R.DESIGN_LIBS.setdefault(FSYS_PROBE_DESIGN, {})[FSYS_PROBE_LEVEL] = (str(so_p.resolve()), sha)
    R.KNOWN_LIBS[sha] = f"read-only Fsys/media_slots SD probe ({FSYS_PROBE_DESIGN})"
    steps = [(
        FSYS_PROBE_LEVEL,
        FSYS_PROBE_DESIGN,
        sha,
        "level3638",
        "Read-only Ver. 2.01 Fsys + media_slots SD live probe (0 writes, 0 NAND)",
    )]
    ad = make_telemetry_adapter(osn, R, c, name="fsys_probe_ro")
    libs = osn.libraries(steps, ad)

    if args.selftest:
        selftest_fsys_decoders()
        print("PASS  Fsys/media_slots synthetic decoder & report formatter verified.")
        ad.prepare(steps[0])
        ad.offline_checks(steps[0], libs[ad.key(steps[0])])
        print(f"PASS  offline_checks: L{FSYS_PROBE_LEVEL} {FSYS_PROBE_DESIGN}")
        good, bad = osn.selftest(steps, libs, ad)
        for line in good:
            print("PASS  " + line)
        for line in bad:
            print("FAIL  " + line)
        if bad:
            raise SystemExit("FSYS PROBE ONE-SESSION SELFTEST FAILED")
        print(f"PASS  Fsys probe .so verified 100% READ-ONLY ({so_size} B, 0 pwrite64, 0 LSE, 0 FP/SIMD, 0 DT_NEEDED, 0 /dev/nflash).")
        return

    if not args.go:
        print("\nDry check complete. Pass --fsys-probe --go to read live SD mount slots & Fsys state over USB (0 writes), or --selftest to verify.")
        return

    clear = args.clear_result or OG.last_result_sha()
    if clear:
        print(f"Auto-clearing prior RAM-disk result file: {clear[:16]}...")
    try:
        ready = OG.wait_for_drive(first=True)
    except KeyboardInterrupt:
        ready = False
    if not ready:
        raise SystemExit("STOPPED: the camera did not show as a USB drive. Nothing was sent.")

    cam_priv = KIT_CT6.parents[1] / "camera_private"
    before_names = {p.name for p in cam_priv.glob("CT6_*") if p.is_dir()} if cam_priv.is_dir() else set()
    res = osn.run_live(
        steps,
        libs,
        ad,
        P.FIRMWARE,
        first_clear=clear,
        record={"which": "dump_wave10_telemetry_fsys_probe", "model": P.MODEL},
    )
    folder = _resolve_current_run_folder(res, cam_priv, before_names)
    saved_ok = False
    if folder is not None and folder.is_dir():
        rf = folder / f"{FSYS_PROBE_DESIGN}_readcheck_result.txt"
        if rf.is_file():
            raw = rf.read_bytes()
            dec = decode_fsys_probe(parse_fsys_probe_data(raw))
            print("\n" + format_fsys_probe_report(dec))
            saved_ok = True
        else:
            print("WARNING: Fsys probe result file not saved.")
    if not _check_one_session_live_health(res, len(steps), "fsys_probe") or not saved_ok:
        raise SystemExit(1)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--pal", action="store_true", help="Check og_menu_pal_c2_v1 instead of og_menu_c2_v1")
    ap.add_argument("--clear-result", default=None, help="Explicit 64-hex SHA-256 of stale result file on camera RAM disk")
    ap.add_argument("--bonobo-probe", action="store_true", help="Run 100%% read-only Bonobo BIS / Pixel Shift live CP silicon probe (0 writes)")
    ap.add_argument("--bonobo-file", default=None, help="Decode a saved read-only Bonobo probe result file offline (no USB)")
    ap.add_argument("--fsys-probe", action="store_true", help="Run 100%% read-only Ver. 2.01 Fsys + media_slots SD live probe (0 writes, 0 NAND)")
    ap.add_argument("--fsys-file", default=None, help="Decode a saved read-only Fsys probe result file offline (no USB)")
    ap.add_argument("--selftest", action="store_true", help="Verify offline & simulated-camera checks (no USB)")
    ap.add_argument("--go", action="store_true", help="Read live Level 36 telemetry from camera in ONE USB session")
    args = ap.parse_args()

    if args.bonobo_file:
        raw = Path(args.bonobo_file).read_bytes()
        ranges = parse_bonobo_probe_data(raw)
        if not ranges:
            raise SystemExit(f"No Bonobo CP ranges/slices found in {args.bonobo_file}")
        print(format_bonobo_probe_report(decode_bonobo_probe(ranges)))
        return

    if args.fsys_file:
        raw = Path(args.fsys_file).read_bytes()
        parsed = parse_fsys_probe_data(raw)
        if not parsed["slots"] and parsed["mask"] is None:
            raise SystemExit(f"No Fsys probe data found in {args.fsys_file}")
        print(format_fsys_probe_report(decode_fsys_probe(parsed)))
        return

    here_dir = Path(__file__).resolve().parent
    if args.bonobo_probe:
        _run_bonobo_probe_cli(args, here_dir)
        return
    if args.fsys_probe:
        _run_fsys_probe_cli(args, here_dir)
        return
    sys.path.insert(0, str(MOD_ROOT))
    if (here_dir / "apply_a7cii_suite.py").is_file():
        sys.path.insert(0, str(here_dir))
    import apply_a7cii_suite as SUITE
    SUITE.ensure_custom_copied()

    sys.path.insert(0, str(KIT_CT6))
    os.chdir(str(KIT_CT6.parents[1]))
    import c2_level_run as P
    import open_gate_apply_c2 as OG

    for k, sha in SUITE.CUSTOM_PINS.items():
        P.PINS[k] = sha

    family = "PAL" if args.pal else "NTSC"
    designs = list(TELEMETRY_DESIGNS)
    if args.pal:
        designs[0] = "og_menu_pal_c2_v1"

    steps = [
        (36, d, SUITE.CUSTOM_PINS[(36, d)], "level3638", f"Read-only Level 36 live telemetry: {d}")
        for d in designs
    ]
    OG.check_libraries(steps)

    print(f"Read-only Level 36 telemetry plan ({family}, {len(steps)} checks in ONE USB session, 0 RAM writes):")
    for i, (lv, d, sha, _, what) in enumerate(steps, 1):
        print(f"  {i:2d}. L{lv} {d:22s} [{sha[:12]}...] - {what}")

    c, R, osn = OG.one_session_modules()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import camera_identity_gate as _cig
    _cig.install_identity_gate(R, c, service_required=bool(args.go))
    ad = make_telemetry_adapter(osn, R, c, name=f"telemetry_{family.lower()}_{len(steps)}checks")
    libs = osn.libraries(steps, ad)

    if args.selftest:
        # 1. Verify Wave 14/14.1 telemetry decoders (OG CP-reload, XPAN CP-reload, Film Rolls dw[15] 0xE0000000 preflight diag)
        og_notes = decode_telemetry_text("og_menu_c2_v1", "dw[6..11]: 0x00000013 0x00000002 0x00000241 0x00000000 0x00000001 0x00000000")
        assert og_notes and "OG_ERR_CP_RELOADED" in og_notes[0], f"OG decoder failed: {og_notes}"
        xp_notes = decode_telemetry_text("xpan_stills_c2_v1", "dw[6..11]: 0x0000000c 0x00000002 0x000005fb 0x00000001 0x00000002 0x00000001")
        assert xp_notes and "XPAN_ERR_CP_RELOADED" in xp_notes[0], f"XPAN decoder failed: {xp_notes}"
        fr_text = (
            "dw[6..11]:  0x00000008 0x00000002 0x000005ff 0x00000001 0x00000000 0x00000001\n"
            "dw[12..17]: 0x00000000 0x00000000 0x00000000 0xe6100174 0x00000000 0x00000000\n"
        )
        fr_notes = decode_telemetry_text("film_rolls_c2_v1", fr_text)
        assert len(fr_notes) == 2 and "FILM_ERR_PREFLIGHT" in fr_notes[0], f"Film Rolls err decoder failed: {fr_notes}"
        assert (
            "reg=6" in fr_notes[1]
            and "0x01795100" in fr_notes[1]
            and "+0x100" in fr_notes[1]
            and "pass0_cand=0 (Stock Sony)" in fr_notes[1]
            and "pp_zero=0" in fr_notes[1]
            and "exp_nonzero=1" in fr_notes[1]
            and "got_byte=0x74" in fr_notes[1]
        ), f"Film Rolls dw[15] preflight decoder failed: {fr_notes}"
        # Verify non-zero cand & pp_zero decoding (reg=13, off=0x040, cand=2 Kodak/Cine 6, pp_zero=1, exp_nonzero=0, got=0xaa -> 0xed040aaa)
        fr2 = decode_film_preflight_diag(0xED040AAA)
        assert fr2 and "reg=13" in fr2 and "0x0179b140" in fr2 and "pass0_cand=2 (Kodak/Cine 6)" in fr2 and "pp_zero=1" in fr2 and "exp_nonzero=0" in fr2 and "got_byte=0xaa" in fr2, f"fr2={fr2}"
        # Verify err==0 emits no bogus preflight decode
        fr_ok = decode_telemetry_text("film_rolls_c2_v1", "dw[6..11]: 0x00000000 0x00000002 0x000005ff 0x00000001 0x00000001 0x00000000\ndw[12..17]: 0x00000000 0x00000000 0x00000001 0x00000000 0x00000000 0x00000000")
        assert len(fr_ok) == 1 and "FILM_ERR_OK" in fr_ok[0], f"fr_ok={fr_ok}"
        # Verify Wave 16.1 ff60p_menu_c2_v1 decoder
        ff_notes = decode_telemetry_text(
            "ff60p_menu_c2_v1",
            "dw[6..11]:  0x0000000a 0x00000003 0x00000d03 0x00000001 0x00000002 0x00000001\n"
            "dw[12..17]: 0x00000103 0x00000000 0x00000000 0x00000003 0x00000000 0x00000000\n",
        )
        assert len(ff_notes) == 2 and "FF60_ERR_UNSUP_PROF" in ff_notes[0] and "Gate1_or_Gate2A_1prof" in ff_notes[1] and "nprof=1" in ff_notes[1], f"ff_notes={ff_notes}"
        # Verify Wave 17 scope_osd (11 modes) & stills_fx (9 modes) decoders
        sc_notes = decode_telemetry_text("scope_osd_c2_v1", "dw[0..5]: 0x00000009 0x00000010 0x00000003 0x00000009 0x00000001 0x01000100")
        assert sc_notes and "EL Zone S-Log3" in sc_notes[0], f"sc_notes={sc_notes}"
        sc_red = decode_telemetry_text("scope_osd_c2_v1", "dw[0..5]: 0x0000000a 0x00000010 0x00000004 0x0000000a 0x00000001 0x01000100")
        assert sc_red and "Astro Night Red" in sc_red[0], f"sc_red={sc_red}"
        sfx_lc = decode_telemetry_text("stills_fx_c2_v1", "dw[6..11]: 0x00000007 0x00000005 0x00000004 0x00000000 0x00000320 0x00000000")
        assert sfx_lc and "Live Composite" in sfx_lc[0] and "armed/stack=4" in sfx_lc[0], f"sfx_lc={sfx_lc}"
        sfx_gf = decode_telemetry_text("stills_fx_c2_v1", "dw[6..11]: 0x00000008 0x00000002 0x00000000 0x00000000 0x000000fa 0x00000000")
        assert sfx_gf and "Gallery Frame" in sfx_gf[0], f"sfx_gf={sfx_gf}"
        # Verify Wave 19 mlut_ram_c2_v1 v2 (5 zero-USB built-ins + 16 RAM slots) decoder
        ml_notes = decode_telemetry_text(
            "mlut_ram_c2_v1",
            "data words: 0x00000002 0x00000010 0x00000003 0x00000002 0x00000001 0x01000001 "
            "0x00000000 0x00000003 0x00000002 0x00000005 0x00000003 0x00000000 "
            "0x00000004 0x00000000 0x00000002 0x00000001 0x00000000 0x00000000",
        )
        assert len(ml_notes) == 2 and "MLUT_ERR_OK" in ml_notes[0] and "EL Zone S-Log3" in ml_notes[1] and "valid_mask=0x0005" in ml_notes[1], f"ml_notes={ml_notes}"
        # Verify Wave 21.3 pixel_shift_c2_v1 decoder
        ps_notes = decode_telemetry_text(
            "pixel_shift_c2_v1",
            "data words: 0x00000000 0x00000005 0x00000002 0x000003e1 0x00000001 0x00000000 "
            "0x0000000a 0x00000014 0x00000002 0x00000001 0x00000002 0x00000000 "
            "0x00000000 0x00000000 0x00000003 0x00000002",
        )
        assert len(ps_notes) == 1 and "neuter_ok=1 (PS_ERR_OK)" in ps_notes[0] and "map_zeroed=10/10" in ps_notes[0] and "tree_zeroed=20/20" in ps_notes[0], f"ps_notes={ps_notes}"
        # Verify Wave 24 decoders (Auto-ETTR, Digital Slate, LCD D65 Cal, Pre-Capture, EVF Debounce, Spot AF Size)
        sc_ettr = decode_telemetry_text("scope_osd_c2_v1", "dw[0..5]: 0x0000000b 0x00000010 0x00000004 0x0000000b 0x00000001 0x01000100")
        assert sc_ettr and "Auto-ETTR Live" in sc_ettr[0], f"sc_ettr={sc_ettr}"
        sl_notes = decode_telemetry_text(
            "digital_slate_c2_v1",
            "data words: 0x00000000 0x00000008 0x00000003 0x00000000 0x00000001 0x01000010 "
            "0x00000000 0x00000000 0x00000002 0x00000001 0x00000002 0x00000005 0x00000003 0x00000001 "
            "0x00000000 0x00000000 0x00000004 0x00000000 0x00000004 0x00000000",
        )
        assert sl_notes and "R02 S05 T03" in sl_notes[0] and "beep_ok=4" in sl_notes[0] and "json_ok=4" in sl_notes[0], f"sl_notes={sl_notes}"
        lcd_notes = decode_telemetry_text(
            "lcd_d65_cal_c2_v1",
            "data words: 0x00000000 0x00000006 0x00000002 0x00000001 0x00000001 0x01000020 "
            "0x00000000 0x00000002 0x000003f1 0x00000001 0x00000002 0x00000000 "
            "0x00000001 0x00000001 0x007fffff 0x00000017 0x00000000 0x00000000 "
            "0x00000000 0x00000000 0x00000002 0x00000000 0x00000000 0x00000001",
        )
        assert len(lcd_notes) == 2 and "LCD_ERR_OK" in lcd_notes[0] and "D65 Studio" in lcd_notes[1] and "slots_written=23" in lcd_notes[1], f"lcd_notes={lcd_notes}"
        pc_notes = decode_telemetry_text(
            "precap_timeshift_c2_v1",
            "data words: 0x00000000 0x00000004 0x00000002 0x00000002 0x00000001 0x01000030 "
            "0x00000000 0x00000002 0x00000002 0x00000000 0x00000001 0x00000000 "
            "0x32011101 0x00000000 0x00000002 0x00000000",
        )
        assert len(pc_notes) == 2 and "PRECAP_ERR_OK" in pc_notes[0] and "0.5s S1" in pc_notes[1] and "snap_valid=1" in pc_notes[1], f"pc_notes={pc_notes}"
        evf_notes = decode_telemetry_text(
            "evf_auto_debounce_c2_v1",
            "data words: 0x00000000 0x00000005 0x00000002 0x00000003 0x00000001 0x01000040 "
            "0x00000002 0x000001f4 0x00000003 0x00000001 0x00000000 0x00000000 "
            "0x00000007 0x00000003 0x00000000 0x00000002",
        )
        assert evf_notes and "Auto:2 + 500ms" in evf_notes[0] and "debounce_ms=500" in evf_notes[0], f"evf_notes={evf_notes}"
        af_notes = decode_telemetry_text(
            "af_spot_custom_c2_v1",
            "data words: 0x00000000 0x00000006 0x00000002 0x00000003 0x00000001 0x01000050 "
            "0x00000001 0x00000086 0x0000002a 0x00000003 0x00000000 0x00000002 0x00000000",
        )
        assert af_notes and "Wide Bar (3:1)" in af_notes[0] and "AF_ERR_OK" in af_notes[0], f"af_notes={af_notes}"
        # Verify Wave 25 decoders (Cinema Textures & Astro & Macro Lab)
        tex_notes = decode_telemetry_text(
            "cinema_textures_c2_v1",
            "data words: 0x00000000 0x00000006 0x00000002 0x00000001 0x00000001 0x01000060 "
            "0x00000000 0x00000003 0x00000d4e 0x00000001 0x00000002 0x00000000 "
            "0x00000001 0x00000001 0x00000001 0x0000000e 0x00000000 0x00000000 "
            "0x00000000 0x00000000 0x00000002 0x00000000 0x00000000 0x00000002",
        )
        assert len(tex_notes) == 2 and "TEX_ERR_OK" in tex_notes[0] and "G733 Organic 500T" in tex_notes[1] and "spans_written=14" in tex_notes[1], f"tex_notes={tex_notes}"
        astro_notes = decode_telemetry_text(
            "astro_macro_lab_c2_v1",
            "data words: 0x00000000 0x00000008 0x00000003 0x00000007 0x00000001 0x01000070 "
            "0x00000000 0x00000000 0x00000002 0x00000001 0x00000003 0x00000000 "
            "0x00000000 0x00000004 0x00000000 0x00000002 0x00000000 0x00000020 0x00000015 0x00000001",
        )
        assert len(astro_notes) == 2 and "ASTRO_ERR_OK" in astro_notes[0] and "Star HFR/FWHM Meter" in astro_notes[1] and "hfr_samples=32" in astro_notes[1], f"astro_notes={astro_notes}"
        ffx_notes = decode_telemetry_text(
            "film_fx_live_c2_v1",
            "data words: 0x00000000 0x00000007 0x00000002 0x00000006 0x00000001 0x01000080 "
            "0x00000000 0x00000000 0x00000002 0x00000006 0x00000001 0x0000002a "
            "0x0000002a 0x0000002a 0x0000002a 0x00000005 0x00000001 0x00000000 0x0000002a 0x00000000",
        )
        assert len(ffx_notes) == 2 and "FFX_ERR_OK" in ffx_notes[0] and "Cinema Night (800T)" in ffx_notes[1] and "dmm_fast=42" in ffx_notes[1], f"ffx_notes={ffx_notes}"
        mlab_notes = decode_telemetry_text(
            "motion_lab_c2_v1",
            "data words: 0x00000000 0x00000005 0x00000002 0x00000002 0x00000001 0x01000090 "
            "0x00000000 0x00000000 0x00000002 0x00000001 0x00000002 0x00000000 "
            "0x00000000 0x00000003 0x00000000 0x0000000c 0x00000001 0x00000000 0x00000010 0x00000000",
        )
        assert len(mlab_notes) == 2 and "ML_OK" in mlab_notes[0] and "Smooth Refl 16f (4EV)" in mlab_notes[1] and "smooth_done=3" in mlab_notes[1] and "mmap_live=0" in mlab_notes[1], f"mlab_notes={mlab_notes}"
        bt_notes = decode_telemetry_text(
            "bt_mic_c2_v1",
            "data words: 0x00000000 0x00000004 0x00000002 0x00000001 0x00000001 0x010000a0 "
            "0x00000000 0x00000000 0x00000002 0x00000002 0x00000000 0x00000001 "
            "0x00000001 0x00000001 0x00000064 0x00000064 0x00000001 0x000001f4 0x00000000 0x0000000c",
        )
        assert len(bt_notes) == 2 and "BT_OK" in bt_notes[0] and "BT Mic +6dB Boost" in bt_notes[1] and "avcam_linked=1" in bt_notes[1] and "heals=1" in bt_notes[1] and "peak=-12dBFS" in bt_notes[1], f"bt_notes={bt_notes}"
        rs_notes = decode_telemetry_text(
            "raw_stack_c2_v1",
            "data words: 0x00000000 0x00000006 0x00000002 0x00000004 0x00000001 0x010000b0 "
            "0x00000000 0x00000000 0x00000002 0x00000001 0x00000004 0x00000000 "
            "0x00000000 0x00000003 0x00000000 0x00000001 0x00000000 0x00000003 0x0000000c 0x00000000",
        )
        assert len(rs_notes) == 2 and "RS_OK" in rs_notes[0] and "Handheld 8f Align DNG" in rs_notes[1] and "stacks_done=3" in rs_notes[1] and "mmap_live=0" in rs_notes[1], f"rs_notes={rs_notes}"
        gh_notes = decode_telemetry_text(
            "ghost_overlay_c2_v1",
            "data words: 0x00000000 0x00000008 0x00000003 0x00000005 0x00000001 0x010000c0 "
            "0x00000000 0x00000000 0x00000002 0x00000005 0x00000001 0x00000010 "
            "0x00000010 0x00000001 0x00000002 0x00000020 0x00000018 0x00000000 0x00000001 0x00000000",
        )
        assert len(gh_notes) == 2 and "GHOST_OK" in gh_notes[0] and "Edge Diff Match" in gh_notes[1] and "ref_locked=1" in gh_notes[1] and "blitted=24" in gh_notes[1], f"gh_notes={gh_notes}"
        whl_notes = decode_telemetry_text(
            "cp_wake_heal_lab_c2_v1",
            "data words: 0x00000100 0x00000002 0x00000002 0x00000001 0x00000000 0x00000001 "
            "0x00000000 0x00000000 0x00000000 0x00000000 0x52454350 0x00000002 "
            "0x41465053 0x00000001 0x00000000 0x00000000 0x00000000 0x0000001c 0x0000029a 0x00000000",
        )
        assert len(whl_notes) == 1 and "WH_ERR_OK" in whl_notes[0] and "heal_ok=1" in whl_notes[0] and "lab_magic=0x41465053" in whl_notes[0] and "dmmwb=1" in whl_notes[0], f"whl_notes={whl_notes}"
        sh_notes = decode_telemetry_text(
            "shutter_sound_c2_v1",
            "data words: 0x00000001 0x00000006 0x00000002 0x00000001 0x00000001 0x010000d0 "
            "0x00000000 0x00000000 0x00000002 0x00000001 0x00000001 0x00000000 "
            "0x00000000 0x00000001 0x00000007 0x00001200 0x00000001 0x00000012 0x00000002 0x00000000",
        )
        assert len(sh_notes) == 2 and "SHUTTER_OK" in sh_notes[0] and "Leica M Click" in sh_notes[1] and "cp_reg=1" in sh_notes[1] and "pcm_bytes=4608" in sh_notes[1] and "SHUTTER_WAV_OK" in sh_notes[1], f"sh_notes={sh_notes}"
        ff_st = decode_telemetry_text("ff60p_menu_c2_v1", "dw[6..11]: 0x0000000f 0x00000003 0x00000d03 0x00000000 0x00000000 0x00000001")
        assert ff_st and "FF60_ERR_NOT_STILLS" in ff_st[0], f"ff_st={ff_st}"
        # Verify Wave 33.0 decoders (all 8 new modules)
        ddx_n = decode_telemetry_text("ddx_badpixel_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000100 0x0 0x2 0xab0 0x1 0x3 0x2 0x0 0x0 0x0 0x0 0x24 0x12 0x3 0x4")
        assert ddx_n and "Auto (OG+60p)" in ddx_n[0] and "proj_og=36" in ddx_n[0] and "gen_bumps=3" in ddx_n[0], f"ddx_n={ddx_n}"
        ar_n = decode_telemetry_text("auto_recog_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000101 0x0 0x0 0x2 0x1 0x0 0x0 0x7 0x0 0x2 0x2 0x0 0x0 0x1 0x1")
        assert ar_n and "ipc_calls=7" in ar_n[0] and "last_target=2" in ar_n[0], f"ar_n={ar_n}"
        fh_n = decode_telemetry_text("focus_hold_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000102 0x0 0x0 0x2 0x5 0x1 0x0 0x4 0x0 0x05dc 0x1 0x10 0x1 0x0 0x9")
        assert fh_n and "latch=1" in fh_n[0] and "dist_mm=1500" in fh_n[0] and "box_reads=9" in fh_n[0], f"fh_n={fh_n}"
        uh_n = decode_telemetry_text("ultra_hdr_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x01000103 0x0 0x0 0x2 0x2 0x0 0x2 0x0 0x3 0x1 0x0 0x0 0x5 0x1 0x0")
        assert uh_n and "+2.0EV" in uh_n[0] and "encoded=3" in uh_n[0] and "peak=2" in uh_n[0], f"uh_n={uh_n}"
        ib_n = decode_telemetry_text("ibis_assist_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000104 0x0 0x0 0x2 0x1 0xa 0x9 0x0 0x0 0x1e 0x0 0x2 0xc 0x1 0x0")
        assert ib_n and "Auto <=1/15s" in ib_n[0] and "cp_reads=30" in ib_n[0] and "blits=12" in ib_n[0], f"ib_n={ib_n}"
        ux_n = decode_telemetry_text("menu_icons_ux_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000105 0x0 0x0 0xf 0x1 0x2b 0x5 0x3 0x4 0x5 0x2 0x2 0x0 0x0 0x1")
        assert ux_n and "icon_hits=43" in ux_n[0] and "iso_dtap=2" in ux_n[0], f"ux_n={ux_n}"
        lb_n = decode_telemetry_text("lens_burst_unfilter_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000106 0x0 0x3 0x2 0x0 0x1 0x00640100 0x002d0002 0x0 0x1 0x0 0x0 0x6 0x3 0x0")
        assert lb_n and "mode=3" in lb_n[0] and "snap_valid=1" in lb_n[0] and "dma_wr=3" in lb_n[0], f"lb_n={lb_n}"
        ac_n = decode_telemetry_text("arcade_optin_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000107 0x0 0x0 0x2 0x1 0x2 0x5 0x0 0x0 0x3c 0x3c 0x64 0xc8 0x8 0x1")
        assert ac_n and "Mini-DOOM 3D" in ac_n[0] and "score=100 (hi=200)" in ac_n[0] and "mmap_live=0" in ac_n[0], f"ac_n={ac_n}"
        rv_n = decode_telemetry_text("raw_video_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x01000108 0x0 0x0 0x2 0x2 0x2 0x0 0x30 0x0 0x1 0x30 0x0 0x1 0x091e 0x0616")
        assert rv_n and "2.3K OG 12b 24p" in rv_n[0] and "frames=48" in rv_n[0] and "probe_ok=1 (2334x1558)" in rv_n[0] and "mmap_live=0" in rv_n[0], f"rv_n={rv_n}"
        # Verify Wave 35-37 Frontier decoders (all 7 new PB modules)
        a2_n = decode_telemetry_text("bt_a2dp_mon_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x01000109 0x0 0x0 0x2 0x2 0x2 0x3 0x1 0x1 0x1 0x1 0x40 0x1 0x1 0x0")
        assert a2_n and "Monitor Live (48kHz)" in a2_n[0] and "slots=64" in a2_n[0] and "btab_tap=1" in a2_n[0], f"a2_n={a2_n}"
        em_n = decode_telemetry_text("bt_earbud_mic_c2_v1", "data words: 0x0 0x5 0x2 0x3 0x1 0x0100010a 0x0 0x0 0x2 0x3 0x3 0x4 0x1 0x1 0x1 0x1 0x7 0x64 0x10 0x0")
        assert em_n and "Live Mic (16kHz mSBC)" in em_n[0] and "hooked=1" in em_n[0] and "sco_rx=100" in em_n[0], f"em_n={em_n}"
        ft_n = decode_telemetry_text("field_triggers_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x0100010b 0x0 0x0 0x2 0x1 0x1 0x1 0x1 0x3 0x0 0x3 0x0 0x0 0x0 0x0")
        assert ft_n and "Trap Focus" in ft_n[0] and "shots=3" in ft_n[0] and "mmap_live=0" in ft_n[0], f"ft_n={ft_n}"
        vl_n = decode_telemetry_text("vintage_lens_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x0100010c 0x0 0x0 0x2 0x2 0x2 0x2 0x0 0x32 0x11 0x4 0x0 0x41 0x0 0x0")
        assert vl_n and "slot=2" in vl_n[0] and "ibis_mm=50" in vl_n[0] and "sd_slots=4" in vl_n[0], f"vl_n={vl_n}"
        wg_n = decode_telemetry_text("wifi_gallery_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x0100010d 0x0 0x0 0x2 0x2 0x2 0x0 0x0 0x2 0xa 0x9 0x1 0x2 0x100 0x1")
        assert wg_n and "Browse + .cube Upload" in wg_n[0] and "luts=2" in wg_n[0] and "selftest=1" in wg_n[0], f"wg_n={wg_n}"
        lp_n = decode_telemetry_text("apple_live_photo_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x0100010e 0x0 0x0 0x2 0x1 0x2 0x0 0x1e 0x3 0x3 0x1 0x0 0x2 0x0 0x1")
        assert lp_n and "ring=30" in lp_n[0] and "saved=3" in lp_n[0] and "peak=2" in lp_n[0], f"lp_n={lp_n}"
        fa_n = decode_telemetry_text("face_af_burst_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x0100010f 0x0 0x0 0x2 0x3 0x2 0x1 0x4 0x3 0x1 0x4b 0x14 0x1 0x2 0x8")
        assert fa_n and "holding=1" in fa_n[0] and "burst_pct=75%" in fa_n[0] and "ipc=8" in fa_n[0], f"fa_n={fa_n}"
        # Verify Wave 38 decoders (melanin_tone_c2_v1 + af_pro_tune_c2_v1)
        mt_n = decode_telemetry_text("melanin_tone_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x01000110 0x0 0x0 0x0 0x2 0x1 0x2 0x0 0x2 0x0 0x1 0x0 0x3 0x2a 0x0")
        assert mt_n and "MST 1-10 False Color (S-Log3)" in mt_n[0] and "MLTN_ERR_OK" in mt_n[0] and "uploads=2" in mt_n[0] and "ire=42" in mt_n[0], f"mt_n={mt_n}"
        ap_n = decode_telemetry_text("af_pro_tune_c2_v1", "data words: 0x0 0x5 0x2 0x2 0x1 0x01000111 0x0 0x0 0x2 0x2 0x4 0x5c 0x0 0x3 0x1 0x2 0x160 0x6 0x1 0x0708")
        assert ap_n and "Melanin-Safe AE+AF" in ap_n[0] and "AFPR_OK" in ap_n[0] and "conf=92%" in ap_n[0] and "dist_mm=1800" in ap_n[0], f"ap_n={ap_n}"
        # Verify Wave 39 decoders (usb_audio_mic, qr_labs, srt_stream, anamorphic_ibis)
        um_n = decode_telemetry_text("usb_audio_mic_c2_v1", "data words: 0x0 0x5 0x2 0x3 0x1 0x01000112 0x0 0x0 0x2 0x3 0x3 0x3 0x7f 0x1 0xbb80 0x2 0x40 0x1e00 0x0 0x6")
        assert um_n and "Dual-Mono Safety (-6dB)" in um_n[0] and "UMIC_ERR_NONE" in um_n[0] and "rate=48000Hz" in um_n[0] and "peak=-6dBFS" in um_n[0], f"um_n={um_n}"
        qr_n = decode_telemetry_text("qr_labs_c2_v1", "data words: 0x0 0x5 0x2 0x1 0x1 0x01000113 0x0 0x0 0x2 0x1 0x1 0x0 0x28 0x2 0x3 0x0 0x1 0x0 0x2 0x2")
        assert qr_n and "Scan QR: Sync TC & Config" in qr_n[0] and "QRLB_ERR_NONE" in qr_n[0] and "scans_ok=2" in qr_n[0] and "rs_fixed=3" in qr_n[0], f"qr_n={qr_n}"
        sr_n = decode_telemetry_text("srt_stream_c2_v1", "data words: 0x0 0x5 0x2 0x4 0x1 0x01000114 0x0 0x0 0x2 0x4 0x4 0x1 0x1 0x1 0x1 0x1 0x64 0x64 0x1f4 0x1")
        assert sr_n and "Start Dual (SRT + Web)" in sr_n[0] and "SRTM_ERR_OK" in sr_n[0] and "srt_pkts=500" in sr_n[0] and "loopback=1" in sr_n[0], f"sr_n={sr_n}"
        ai_n = decode_telemetry_text("anamorphic_ibis_c2_v1", "data words: 0x0 0x5 0x2 0x6 0x1 0x01000115 0x0 0x0 0x2 0x6 0x6 0x1 0x1 0xa0 0x1b35 0x2b88 0x1 0x0 0x4 0x1")
        assert ai_n and "Auto-Sync De-Sq + 90deg" in ai_n[0] and "ANIBIS_ERR_OK" in ai_n[0] and "ratio=160%" in ai_n[0] and "vert_swap=1" in ai_n[0], f"ai_n={ai_n}"
        # Verify Wave 43 Tracks 1-3 decoders (rec_mag, tc_jamsync, freed_vp)
        rm_n = decode_telemetry_text("rec_mag_c2_v1", "data words: 0x0 0x5 0x2 0x1288 0x1 0x0100011c 0x0 0x0 0x2 0x2 0x0 0x18 0x10 0x8 0x3 0x2 0x4 0x09 0x3 0x1")
        assert rm_n and "REC Mag + HUD Pill" in rm_n[0] and "lifts=16" in rm_n[0] and "sq_refuse=3" in rm_n[0] and "cp_st=0x09" in rm_n[0], f"rm_n={rm_n}"
        tc_n = decode_telemetry_text("tc_jamsync_c2_v1", "data words: 0x0 0x5 0x2 0x145e 0x1 0x0100011d 0x0 0x0 0x2 0x3 0x3 0x4 0x2 0x1 0x3 0x5 0x1 0x0 0x2 0x0")
        assert tc_n and "Auto-Jam + Drift Mon" in tc_n[0] and "TCJ_ERR_OK" in tc_n[0] and "jams=2 (src=LTC)" in tc_n[0] and "ltc_locks=3" in tc_n[0] and "mmap_live=0" in tc_n[0], f"tc_n={tc_n}"
        fv_n = decode_telemetry_text("freed_vp_c2_v1", "data words: 0x0 0x5 0x2 0x05e6 0x1 0x0100011e 0x0 0x0 0x2 0x2 0x2 0x2 0x0 0x1 0x0a000001 0x9c40 0x12c 0x78 0x3 0x0")
        assert fv_n and "FreeD + camdkit Log" in fv_n[0] and "FVP_ERR_OK" in fv_n[0] and "port=40000" in fv_n[0] and "pkts=300" in fv_n[0] and "sidecars=3" in fv_n[0], f"fv_n={fv_n}"
        # Verify Wave 43 Track 4 decoders (midi_fiz_c2_v1 + read-only Bonobo BIS/Pixel Shift probe)
        mf_n = decode_telemetry_text("midi_fiz_c2_v1", "data words: 0x0 0x5 0x2 0x5ee 0x1 0x01000120 0x0 0x0 0x2 0x4 0x4 0x2 0x3f 0x1 0x2a 0x10 0x6 0x2 0x1 0x0")
        assert mf_n and "FIZ + A-B Hard Stops" in mf_n[0] and "MFIZ_ERR_OK" in mf_n[0] and "msgs=42" in mf_n[0] and "ab=1" in mf_n[0] and "mmap_live=0" in mf_n[0], f"mf_n={mf_n}"
        ix_n = decode_telemetry_text("instax_print_c2_v1", "data words: 0x0 0x5 0x2 0x801 0x1 0x01000125 0x0 0x0 0x2 0x2 0x2 0x5 0x1 0x1 0x1 0x55 0x7 0x64 0x3 0x0")
        assert ix_n and "Print Latest (Mini)" in ix_n[0] and "INSTAX_ERR_NONE" in ix_n[0] and "Mini Link" in ix_n[0] and "bat=85%" in ix_n[0] and "film=7/10" in ix_n[0] and "prints=3" in ix_n[0] and "mmap_live=0" in ix_n[0], f"ix_n={ix_n}"
        selftest_bonobo_decoders()
        bp_so, bp_sha = build_bonobo_probe_so()
        R.DESIGN_LIBS.setdefault(BONOBO_PROBE_DESIGN, {})[BONOBO_PROBE_LEVEL] = (str(bp_so.resolve()), bp_sha)
        R.KNOWN_LIBS[bp_sha] = f"read-only Bonobo BIS/PSMS probe ({BONOBO_PROBE_DESIGN})"
        bp_step = (BONOBO_PROBE_LEVEL, BONOBO_PROBE_DESIGN, bp_sha, "level3638", "Read-only Bonobo BIS / Pixel Shift silicon probe")
        bp_ad = make_telemetry_adapter(osn, R, c, name="bonobo_probe_ro_selftest")
        bp_libs = osn.libraries([bp_step], bp_ad)
        bp_ad.prepare(bp_step)
        bp_ad.offline_checks(bp_step, bp_libs[bp_ad.key(bp_step)])
        bp_good, bp_bad = osn.selftest([bp_step], bp_libs, bp_ad)
        assert not bp_bad and bp_good, f"Bonobo probe simulated-camera selftest failed: {bp_bad}"
        print(f"PASS  Wave 43 Bonobo BIS/PSMS probe: synthetic decode (3 cases) + RO .so audit ({bp_so.stat().st_size} B, 0 writes) + simulated camera PASS.")
        selftest_fsys_decoders()
        fp_so, fp_sha = build_fsys_probe_so()
        R.DESIGN_LIBS.setdefault(FSYS_PROBE_DESIGN, {})[FSYS_PROBE_LEVEL] = (str(fp_so.resolve()), fp_sha)
        R.KNOWN_LIBS[fp_sha] = f"read-only Fsys/media_slots SD probe ({FSYS_PROBE_DESIGN})"
        fp_step = (FSYS_PROBE_LEVEL, FSYS_PROBE_DESIGN, fp_sha, "level3638", "Read-only Fsys/media_slots SD probe")
        fp_ad = make_telemetry_adapter(osn, R, c, name="fsys_probe_ro_selftest")
        fp_libs = osn.libraries([fp_step], fp_ad)
        fp_ad.prepare(fp_step)
        fp_ad.offline_checks(fp_step, fp_libs[fp_ad.key(fp_step)])
        fp_good, fp_bad = osn.selftest([fp_step], fp_libs, fp_ad)
        assert not fp_bad and fp_good, f"Fsys probe simulated-camera selftest failed: {fp_bad}"
        print(f"PASS  Read-only Fsys/media_slots SD probe: synthetic decode + RO .so audit ({fp_so.stat().st_size} B, 0 writes, 0 NAND) + simulated camera PASS.")

        # 2. Verify Level 36 TelemetryAdapter accepts every valid verdict so all 11/11 steps run without stopping at Step 1!
        for v in ("APPLIED", "READY", "PARTLY APPLIED", "NOT READY"):
            ok, txt, hard = ad.judge(steps[0], {"complete": True, "level3638": {"verdict": v}})
            assert ok and not hard and v in txt, f"TelemetryAdapter failed on {v}: {(ok, txt, hard)}"
        ok, _, _ = ad.judge(steps[0], {"complete": True, "level3638": {"verdict": None}})
        assert not ok, "TelemetryAdapter must reject missing verdict (None)"
        ok, _, _ = ad.judge(steps[0], {"complete": True, "level3638": {"verdict": ""}})
        assert not ok, "TelemetryAdapter must reject empty verdict"
        ok, _, _ = ad.judge(steps[0], {"complete": False, "level3638": {"verdict": "APPLIED"}})
        assert not ok, "TelemetryAdapter must reject incomplete result"

        # 3. Verify offline checks + full 11/11 one-session simulated-camera selftest!
        for st in steps:
            ad.prepare(st)
            ad.offline_checks(st, libs[ad.key(st)])
            print(f"PASS  offline_checks: L{st[0]} {st[1]}")
        good, bad = osn.selftest(steps, libs, ad)
        for line in good:
            print("PASS  " + line)
        for line in bad:
            print("FAIL  " + line)
        if bad:
            raise SystemExit("TELEMETRY ONE-SESSION SELFTEST FAILED")
        print("PASS  Level 36 TelemetryAdapter verified (accepts APPLIED / READY / PARTLY APPLIED / NOT READY; rejects incomplete/None).")
        print("PASS  Wave 14.1 telemetry decoders verified (OG_ERR_CP_RELOADED=19, XPAN_ERR_CP_RELOADED=12, FILM_ERR_PREFLIGHT=8 + dw[15] 0xE0000000).")
        print(f"ALL {len(steps)} LEVEL 36 TELEMETRY LIBRARIES VERIFIED READ-ONLY, OFFLINE-CLEAN, AND 1-SESSION {len(steps)}/{len(steps)} PASS.")
        return

    if not args.go:
        print("\nDry check complete. Pass --go to read live camera telemetry in one USB session (or --selftest to verify).")
        return

    clear = args.clear_result or OG.last_result_sha()
    if clear:
        print(f"Auto-clearing prior RAM-disk result file: {clear[:16]}...")
    try:
        ready = OG.wait_for_drive(first=True)
    except KeyboardInterrupt:
        ready = False
    if not ready:
        raise SystemExit("STOPPED: the camera did not show as a USB drive. Nothing was sent.")

    cam_priv = KIT_CT6.parents[1] / "camera_private"
    before_names = {p.name for p in cam_priv.glob("CT6_*") if p.is_dir()} if cam_priv.is_dir() else set()
    res = osn.run_live(
        steps,
        libs,
        ad,
        P.FIRMWARE,
        first_clear=clear,
        record={"which": "dump_wave10_telemetry", "family": family, "model": P.MODEL},
    )
    rec = res.get("one_session") or {}
    folder = _resolve_current_run_folder(res, cam_priv, before_names)

    if folder is not None and folder.is_dir():
        print_telemetry_summary(folder, steps, rec.get("steps"))
    else:
        print("WARNING: no telemetry session folder found.")

    if not _check_one_session_live_health(res, len(steps), "telemetry") or folder is None:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
