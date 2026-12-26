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
import os
import re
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
        )
    if design == "precap_timeshift_c2_v1" and 7 in dw:
        pm = dw.get(7, 0)
        notes.append(
            f"decoded precap_timeshift: mode={pm} ({PRECAP_MODE_NAMES.get(pm, '?')}), "
            f"ok={dw.get(8, 0)}, fail={dw.get(9, 0)}, snap_valid={dw.get(10, 0)}, "
            f"active_packed=0x{dw.get(12, 0):08x}, toasts={dw.get(14, 0)}"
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
    return notes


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


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--pal", action="store_true", help="Check og_menu_pal_c2_v1 instead of og_menu_c2_v1")
    ap.add_argument("--clear-result", default=None, help="Explicit 64-hex SHA-256 of stale result file on camera RAM disk")
    ap.add_argument("--selftest", action="store_true", help="Verify offline & simulated-camera checks (no USB)")
    ap.add_argument("--go", action="store_true", help="Read live Level 36 telemetry from camera in ONE USB session")
    args = ap.parse_args()

    here_dir = Path(__file__).resolve().parent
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

    res = osn.run_live(
        steps,
        libs,
        ad,
        P.FIRMWARE,
        first_clear=clear,
        record={"which": "dump_wave10_telemetry", "family": family, "model": P.MODEL},
    )
    rec = res.get("one_session") or {}
    folder = Path(res["folder"]) if res.get("folder") else None
    if folder is None or not folder.is_dir():
        cam_priv = KIT_CT6.parents[1] / "camera_private"
        sessions = sorted(cam_priv.glob("CT6_*"), key=lambda p: p.stat().st_mtime)
        folder = sessions[-1] if sessions else None

    if folder is not None and folder.is_dir():
        print_telemetry_summary(folder, steps, rec.get("steps"))
    else:
        print("WARNING: no telemetry session folder found.")

    if rec.get("done") != len(steps):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
