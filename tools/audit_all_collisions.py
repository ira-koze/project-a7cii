"""Exhaustive cross-step write, guard, .rela.dyn ASLR-relocation, and REAL-FIRMWARE stock-byte truth auditor across ALL a7C II Wave 15.1 suite profiles."""
import bisect
import os
import re
import struct
from pathlib import Path


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents, Path.cwd().resolve()):
        if (cand / "unpacked_201").is_dir() and (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD_ROOT = _resolve_mod_root()
TEST_CT6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_CT6 = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER = TEST_CT6 / "helper"
KIT_HELPER = KIT_CT6 / "helper"
HELPER_PP = KIT_CT6 / "helper_pp"
TEST_HELPER_PP = TEST_CT6 / "helper_pp"
EXTRA_HEADER_DIRS = [
    Path(p).resolve()
    for p in os.environ.get("A7CII_EXTRA_HEADER_DIRS", "").split(os.pathsep)
    if p.strip()
]
UNPACKED_ROOT = Path(os.environ["A7CII_UNPACKED_DIR"]).expanduser().resolve() if os.environ.get("A7CII_UNPACKED_DIR") else (MOD_ROOT / "unpacked_201")
PART_DEV = UNPACKED_ROOT / "firmware.tar_unpacked" / "0700_part_image" / "dev"
LIB_DIR = PART_DEV / "nflasha15_unpacked" / "lib"
AVCAM_PATH = PART_DEV / "nflasha3_unpacked" / "av-cam.bin"
CPAPP_PATH = PART_DEV / "nflasha8_unpacked" / "cpapp-b.bin"

RW_DELTA = 0x10000
BIN_CACHE = {}
ELF_LOAD_CACHE = {}
RELA_CACHE = {}
REL_ADD_CACHE = {}
LIVE_LEAF_ROWS_CACHE = None
# Creative Look (didx=0x1e1) rows 4..9 intentionally relabeled (kind=2 label slots ONLY) by film_rolls_c2_v1
FILM_ROLLS_ALLOWED_CL_ROWS = frozenset((0x1E1, r) for r in range(4, 10))


def load_bin(path: Path) -> bytes:
    if path not in BIN_CACHE:
        BIN_CACHE[path] = path.read_bytes()
    return BIN_CACHE[path]


def load_elf64_pt_loads(elf_path: Path):
    if elf_path not in ELF_LOAD_CACHE:
        b = load_bin(elf_path)
        e_phoff = struct.unpack_from("<Q", b, 32)[0]
        e_phentsize, e_phnum = struct.unpack_from("<HH", b, 54)
        segs = []
        for i in range(e_phnum):
            ph = e_phoff + i * e_phentsize
            p_type, p_flags, p_offset, p_vaddr, _, p_filesz, p_memsz = struct.unpack_from("<IIQQQQQ", b, ph)
            if p_type == 1:  # PT_LOAD
                segs.append((p_vaddr, p_vaddr + p_filesz, p_offset, p_vaddr + p_memsz, p_flags))
        ELF_LOAD_CACHE[elf_path] = segs
    return ELF_LOAD_CACHE[elf_path]


def elf_va_to_foff(elf_path: Path, va: int, length: int):
    for vs, ve, foff, _, _ in load_elf64_pt_loads(elf_path):
        if vs <= va and va + length <= ve:
            return foff + (va - vs)
    return None


def load_elf64_rela_info(elf_path: Path):
    """Return (sorted r_offset list, dict of R_AARCH64_RELATIVE r_offset -> r_addend)."""
    if elf_path in REL_ADD_CACHE:
        return RELA_CACHE[elf_path.name], REL_ADD_CACHE[elf_path]
    if not elf_path.is_file():
        return [], {}
    b = load_bin(elf_path)
    if b[:5] != b"\x7fELF\x02":
        return [], {}
    e_shoff = struct.unpack_from("<Q", b, 40)[0]
    e_shentsize, e_shnum = struct.unpack_from("<HH", b, 58)
    relas = []
    rel_add = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shentsize
        sh_type = struct.unpack_from("<I", b, sh + 4)[0]
        if sh_type != 4:  # SHT_RELA
            continue
        sh_offset, sh_size = struct.unpack_from("<QQ", b, sh + 24)
        sh_entsize = struct.unpack_from("<Q", b, sh + 56)[0] or 24
        for off in range(sh_offset, sh_offset + sh_size, sh_entsize):
            r_offset, r_info, r_addend = struct.unpack_from("<QQq", b, off)
            relas.append(r_offset)
            if (r_info & 0xFFFFFFFF) == 0x403:  # R_AARCH64_RELATIVE
                rel_add[r_offset] = r_addend
    relas.sort()
    RELA_CACHE[elf_path.name] = relas
    REL_ADD_CACHE[elf_path] = rel_add
    return relas, rel_add


def check_rela_overlaps(lib_name: str, sec_name: str, entries):
    """Fail if any guard or write overlaps an 8-byte ASLR-relocated .rela entry (r_offset..r_offset+8)."""
    if lib_name not in RELA_CACHE:
        load_elf64_rela_info(LIB_DIR / lib_name)
    relas = RELA_CACHE.get(lib_name, [])
    if not relas:
        return 0
    errs = 0
    for d, o, l, k in entries:
        idx = bisect.bisect_right(relas, o - 8)
        while idx < len(relas) and relas[idx] < o + l:
            r = relas[idx]
            role = "WRITE" if k == 1 else "GUARD"
            print(f"  .RELA.DYN ASLR OVERLAP [{lib_name}:{sec_name}]: {d} {role} [0x{o:x}..0x{o+l:x}) hits relocated ptr 0x{r:x}..0x{r+8:x}")
            errs += 1
            idx += 1
    return errs


COMMON_UI = [
    "markers_og_c2_v1",
    "tkhd_dsq_c2_v1",
    "shutter_dial_c2_v22",
    "fx3_pack_c2_v3",
    "big6_home_c2_v2",
    "cineei_ui_c2_v4",
    "main_control_c2_v2",
    "sleeper_pack_c2_v1",
    "flagship_sleepers_c2_v1",
    "battery_ui_c2_v1",
    "auto_eshutter_c2_v1",
    "big6_pro_c2_v1",
    "cinema_pro_pack_c2_v1",
    "frontier_cinema_c2_v1",
    "sd_speed_unlock_c2_v1",
    "evf_auto_debounce_cave_c2_v1",
    "proxy_autogate_c2_v1",
    "swipe_clean_ui_c2_v1",
    "cinema_lab_c2_v1",
]

# Wave 10-24: Universal EVF/LCD/HDMI De-Squeeze (evffill_c2_v1 + dsqmenu_c2_v2), Focus Map Open Gate Fix
# (focusmap_og_c2_v1), Wave 15-24 CINEMA LAB suite (mlut_ram, focus_rack, frame_guides, scope_osd,
# xpan_stills, film_rolls, stills_fx, pixel_shift, ff60p_menu, digital_slate, lcd_d65_cal,
# precap_timeshift, evf_auto_debounce, cinema_lab_label, film_recipes).
W10_CP_DSQ = ["evffill_c2_v1"]
W13_CP_FOCUSMAP = ["focusmap_og_c2_v1"]
W10_PB_DSQ = ["dsqmenu_c2_v2"]
W10_CP_STILLS = ["xpan_cp_c2_v1"]
W15_PB_TAIL = [
    "mlut_ram_c2_v1",
    "focus_rack_c2_v1",
    "frame_guides_c2_v1",
    "scope_osd_c2_v1",
    "xpan_stills_c2_v1",
    "film_rolls_c2_v1",
    "stills_fx_c2_v1",
    "pixel_shift_c2_v1",
    "ff60p_menu_c2_v1",
    "digital_slate_c2_v1",
    "lcd_d65_cal_c2_v1",
    "precap_timeshift_c2_v1",
    "evf_auto_debounce_c2_v1",
    "cinema_textures_c2_v1",
    "astro_macro_lab_c2_v1",
    "film_fx_live_c2_v1",
    "motion_lab_c2_v1",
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
    "rec_mag_c2_v1",
    "cinema_lab_label_c2_v1",
    "film_recipes_c2_v1",
]
OG_CP = ["lcdfill_c2_v2"] + W10_CP_DSQ + W13_CP_FOCUSMAP + W10_CP_STILLS


def og_profile(mp, cp, pb_extra=()):
    return (mp + COMMON_UI, cp + ["cineei_cp_c2_v1"] + OG_CP, W10_PB_DSQ + list(pb_extra) + W15_PB_TAIL)


PLAY = ["play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1"]

# Profiles: name -> (mp_list, cp_list, pb_list)
PROFILES = {
    "multi":                    og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_base_c2_v1"], ["og_menu_c2_v1"]),
    # Wave 21 Wake-Heal is included only in the two profiles whose CP module
    # sets exactly match its regional restore pool.
    "multi-pal":                og_profile(["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"], ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1"]),
    "multi-pal-tune-grain":     og_profile(["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_tune_grain_c2_v1"], ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"], ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1"]),
    "multi-lab-ff60p-2f":       og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"], ["og_menu_c2_v1", "cp_wake_heal_c2_v1"]),
    "multi-lab-ff60p-2f-w33-all-optin": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"], ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1"]),
    "multi-pal-w33-all-optin":  og_profile(["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"], ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"], ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "bt_mic_c2_v1", "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1"]),
    "multi-lab-ff60p-2f-imola-master-bt-mic": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"], ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1"]),
    "multi-pal-imola-master-bt-mic": og_profile(["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"], ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"], ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "bt_mic_c2_v1"]),
    "multi-lab-ff60p-2f-tune-grain": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_tune_grain_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"], ["og_menu_c2_v1", "cp_wake_heal_c2_v1"]),
    "multi-lab-ff60p-2f-af-spot": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "af_spot_custom_reticle_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "af_spot_custom_cp_c2_v1"], ["og_menu_c2_v1", "af_spot_custom_c2_v1"]),
    "multi-pal-af-spot":        og_profile(["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "af_spot_custom_reticle_c2_v1"], ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1", "af_spot_custom_cp_c2_v1"], ["og_menu_pal_c2_v1", "af_spot_custom_c2_v1"]),
    "multi-lab-ff60p-2e":       og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2e_v2_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-2e-v1":    og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2e_0821_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-2d":       og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2d_fixed_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-2d-4336":  og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2d_fixed_4336_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-2a":       og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2a_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p":          og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_lab_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-dual":     og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_dual_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-og32":     og_profile(["ff60p_og32_file_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_lab_c2_v1"], ["og_menu_c2_v1"]),
    "multi-lab-ff60p-baseline": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_base_c2_v1"], ["og_menu_c2_v1"]),
    "multi-pal-lab-pal50-ff":   og_profile(["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_pal_w15_c2_v1", "pal50_ff241_lab_c2_v1"], ["og_menu_pal_c2_v1"]),
    "highfps-scope-standalone": og_profile(["highfps_scope_file_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["highfps_scope_cp_c2_v1"]),
    "menus-only-highfps-scope": (
        ["highfps_scope_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1"] + COMMON_UI,
        ["highfps_scope_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-scope120p": (
        ["scope120p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1"] + COMMON_UI,
        ["scope120p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-allfps": (
        ["og_allfps_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og_allfps_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-allfps-af-spot": (
        ["og_allfps_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "af_spot_custom_reticle_c2_v1"] + COMMON_UI,
        ["og_allfps_cp_c2_v1", "af_spot_custom_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["af_spot_custom_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-sq240p": (
        ["sq240p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["sq240p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1", "sq240p_menu_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-6k30p-scope": (
        ["og6k30p_scope_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og6k30p_scope_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-6k30p-scope-af-spot": (
        ["og6k30p_scope_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "af_spot_custom_reticle_c2_v1"] + COMMON_UI,
        ["og6k30p_scope_cp_c2_v1", "af_spot_custom_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["af_spot_custom_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "multi-lab-ff60p-2f-lang-unlock": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"], ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "lang_unlock_c2_v1"]),
    "multi-lab-ff60p-2f-force-english": og_profile(["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"], ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"], ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "lang_force_en_c2_v1"]),
    "menus-only-lab-og1080-hfr": (
        ["og1080_hfr_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1"] + COMMON_UI,
        ["og1080_hfr_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-og1080-120p": (
        ["og1080_120p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og1080_120p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-pal-lab-gate3-pal50": (
        ["gate3_pal50_12b_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1"] + COMMON_UI,
        ["gate3_pal50_12b_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-og30p-4k": (
        ["og30p_4k_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og30p_4k_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-scope30p-12b": (
        ["scope30p_12b_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["scope30p_12b_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "4k":                 og_profile(["ogfile2560_safe_c2_v3"] + PLAY + ["hevc25_c2_v1"], ["outsz2560_safe_c2_v3"]),
    "4k-pro-bitrate":     og_profile(["ogfile2560_safe_c2_v3"] + PLAY + ["hevc25_c2_v1", "bitrate_4k_pro_c2_v1"], ["outsz2560_safe_c2_v3"]),
    "4k-pal":             og_profile(["ogfile2560_safe_pal_c2_v3"] + PLAY + ["hevc25_c2_v1"], ["outsz2560_safe_pal_c2_v3"]),
    "4k-pal-pro-bitrate": og_profile(["ogfile2560_safe_pal_c2_v3"] + PLAY + ["hevc25_c2_v1", "bitrate_4k_pro_c2_v1"], ["outsz2560_safe_pal_c2_v3"]),
    "5.7k":               og_profile(["ogfile57_safe_c2_v2"] + PLAY + ["hevc25_c2_v1"], ["og57cp_safe_c2_v2"]),
    "5.7k-pal":           og_profile(["ogfile57_safe_pal_c2_v2"] + PLAY + ["hevc25_c2_v1"], ["og57cp_safe_pal_c2_v2"]),
    "5.7k-si-hevc":       og_profile(["ogfile57_proxy_c2_v5"] + PLAY, []),
    "6.9k":               og_profile(["ogfile69_safe_c2_v2"] + PLAY + ["hevc25_c2_v1"], ["ogan69cp_safe_c2_v2"]),
    "6.9k-pal":           og_profile(["ogfile69_safe_pal_c2_v2"] + PLAY + ["hevc25_c2_v1"], ["ogan69cp_safe_pal_c2_v2"]),
    "6.1k":               og_profile(["ogfile6144x4096_proxy_c2_v1"] + PLAY + ["hevc25_c2_v1"], []),
    "6.5k":               og_profile(["ogfile6528x4288_proxy_c2_v1"] + PLAY, []),
    "5.7k-4x3":           og_profile(["ogfile5760x4224_proxy_c2_v1"] + PLAY + ["hevc25_c2_v1"], []),
    "menus-only": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-lab-ff60p-2f": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "ff60p_2f_8lane_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-lab-ff60p-2e": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "ff60p_2e_v2_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-lab-ff60p-2d": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "ff60p_2d_fixed_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-lab-ff60p-2d-4336": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "ff60p_2d_fixed_4336_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-lab-ff60p": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "ff60p_lab_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-lab-ff60p-baseline": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "ff60p_base_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-pro-bitrate": (
        ["hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_tune_grain_c2_v1"] + COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + W15_PB_TAIL,
    ),
    "menus-only-precap-no-sleepers": (
        ["hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "precap_ui_c2_v1"] + [m for m in COMMON_UI if m != "sleeper_pack_c2_v1"],
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "precap_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "precap_timeshift_c2_v1"],
    ),
    "menus-only-w33-all-optin": (
        ["hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["bt_mic_c2_v1", "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1"] + W15_PB_TAIL,
    ),
    "lab_raw_video": (
        COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "raw_video_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"] + ["raw_video_c2_v1"],
    ),
    "multi-lab-raw-video": (
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"] + COMMON_UI,
        ["og_multi_cp_w15_c2_v1", "raw_video_cp_c2_v1", "cineei_cp_c2_v1"] + OG_CP,
        W10_PB_DSQ + ["og_menu_c2_v1", "raw_video_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    # Waves 35-37 Unified Frontier Profiles (BT A2DP, 5.8K 50p PAL + 3.5K HD, BT Earbud Mic, Field Triggers, Vintage Lens, Wi-Fi Gallery, Apple Live Photo, Face-AF & Burst)
    "menus-only-lab-58k-50p-bt-a2dp": (
        ["og58k_50p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og58k_50p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "bt_a2dp_mon_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-58k-50p-af-spot-bt-a2dp": (
        ["og58k_50p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "af_spot_custom_reticle_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og58k_50p_cp_c2_v1", "af_spot_custom_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["af_spot_custom_c2_v1", "bt_a2dp_mon_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "multi-all-frontier-v37": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "pal-all-frontier-v37": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        [
            "og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "menus-only-lab-58k-50p-all-frontier-v37": (
        ["og58k_50p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og58k_50p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [
            "cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "lab-raw-video-all-frontier-v37": (
        ["avcam_bt_audio_c2_v1"] + COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "raw_video_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"] + [
            "raw_video_c2_v1", "bt_a2dp_mon_c2_v1", "bt_earbud_mic_c2_v1",
            "field_triggers_c2_v1", "vintage_lens_c2_v1", "wifi_gallery_c2_v1",
            "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
        ],
    ),
    # Wave 38/40 Unified Frontier Profiles (+ melanin_tone_c2_v1 0x028F & af_pro_tune_c2_v1 0x00A1)
    "multi-all-frontier-v38": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "pal-all-frontier-v38": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        [
            "og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "menus-only-lab-58k-50p-all-frontier-v38": (
        ["og58k_50p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og58k_50p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [
            "cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "lab-raw-video-all-frontier-v38": (
        ["avcam_bt_audio_c2_v1"] + COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "raw_video_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"] + [
            "raw_video_c2_v1", "bt_a2dp_mon_c2_v1", "bt_earbud_mic_c2_v1",
            "field_triggers_c2_v1", "vintage_lens_c2_v1", "wifi_gallery_c2_v1",
            "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
        ],
    ),
    # Wave 39/40 Unified Frontier Profiles (+ usb_audio_mic 0x0269, qr_labs 0x026A, srt_stream 0x040B, anamorphic_ibis 0x040D)
    "multi-all-frontier-v39": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "pal-all-frontier-v39": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        [
            "og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "menus-only-lab-58k-50p-all-frontier-v39": (
        ["og58k_50p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og58k_50p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [
            "cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "lab-raw-video-all-frontier-v39": (
        ["avcam_bt_audio_c2_v1"] + COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "raw_video_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"] + [
            "raw_video_c2_v1", "bt_a2dp_mon_c2_v1", "bt_earbud_mic_c2_v1",
            "field_triggers_c2_v1", "vintage_lens_c2_v1", "wifi_gallery_c2_v1",
            "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
        ],
    ),
    # Wave 43 Unified MAX Frontier Profiles (+ rec_mag 0x059F default-ON + tc_jamsync 0x026C, freed_vp 0x03F9, midi_fiz 0x0319)
    "multi-all-frontier-v43": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "pal-all-frontier-v43": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        [
            "og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "menus-only-lab-58k-50p-all-frontier-v43": (
        ["og58k_50p_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play57proxy_c2_v2", "play_cinema_compat_c2_v1", "hevc25_c2_v1", "bitrate_4k_pro_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"] + COMMON_UI,
        ["og58k_50p_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [
            "cp_wake_heal_lab_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "lab-raw-video-all-frontier-v43": (
        ["avcam_bt_audio_c2_v1"] + COMMON_UI,
        W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1", "raw_video_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"] + [
            "raw_video_c2_v1", "bt_a2dp_mon_c2_v1", "bt_earbud_mic_c2_v1",
            "field_triggers_c2_v1", "vintage_lens_c2_v1", "wifi_gallery_c2_v1",
            "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
        ],
    ),
    # Wave 46 Opt-In Rolling Shutter Suite Profiles (--lab-lowrs, --rs-gyro, stacked, & Flagship NTSC/PAL + --rs-gyro)
    "menus-only-lab-lowrs": (
        COMMON_UI,
        ["low_rs_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "rs_lab_menu_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "menus-only-lab-lowrs-rs-gyro": (
        COMMON_UI,
        ["low_rs_cp_c2_v1", "rs_gyro_rtmd_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "rs_lab_menu_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "multi-lab-ff60p-2f-rs-gyro": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "rs_lab_menu_c2_v1"],
    ),
    "multi-pal-rs-gyro": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "rs_lab_menu_c2_v1"],
    ),
    # Wave 47 Opt-In Direct External USB-C SSD Movie Recording (--usb-ssd) stacked with Flagship NTSC, PAL, and Low-RS + RS-Gyro
    "multi-lab-ff60p-2f-rs-gyro-usb-ssd": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1"],
    ),
    "multi-pal-usb-ssd": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "usb_ssd_rec_c2_v1"],
    ),
    "menus-only-lab-lowrs-rs-gyro-usb-ssd": (
        COMMON_UI,
        ["low_rs_cp_c2_v1", "rs_gyro_rtmd_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    # Wave 48/49 Opt-In Live 50/50 Split-Screen LUT Compare (--split-lut) stacked with Flagship NTSC, PAL, Low-RS+RS-Gyro+USB-SSD, and MAX Frontier
    "multi-lab-ff60p-2f-rs-gyro-usb-ssd-split-lut": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1"],
    ),
    "multi-pal-split-lut": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "split_lut_c2_v1"],
    ),
    "menus-only-lab-lowrs-rs-gyro-usb-ssd-split-lut": (
        COMMON_UI,
        ["low_rs_cp_c2_v1", "rs_gyro_rtmd_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "multi-all-frontier-v49": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    # Wave 50 Opt-In Video Pre-Record / Cache Rec (--cache-rec) & Digital Teleconverter (--step-crop) stacked with Flagship, PAL, Low-RS+RS-Gyro+USB-SSD+Split-LUT, AF-Spot, & MAX Frontier
    "multi-lab-ff60p-2f-rs-gyro-usb-ssd-split-lut-w50": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        ["og_menu_c2_v1", "cp_wake_heal_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1", "cache_rec_c2_v1", "step_crop_c2_v1"],
    ),
    "multi-rs-gyro-usb-ssd-split-lut-w50-af-spot": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "af_spot_custom_reticle_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_base_c2_v1", "rs_gyro_rtmd_cp_c2_v1", "af_spot_custom_cp_c2_v1"],
        ["og_menu_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1", "cache_rec_c2_v1", "step_crop_c2_v1", "af_spot_custom_c2_v1"],
    ),
    "multi-pal-w50": og_profile(
        ["og_multi_file_pal_w15_c2_v1"] + PLAY + ["hevc25_c2_v1"],
        ["og_multi_cp_pal_w15_c2_v1", "ff60p_base_c2_v1"],
        ["og_menu_pal_c2_v1", "cp_wake_heal_pal_c2_v1", "cache_rec_c2_v1", "step_crop_c2_v1"],
    ),
    "menus-only-lab-lowrs-rs-gyro-usb-ssd-split-lut-w50": (
        COMMON_UI,
        ["low_rs_cp_c2_v1", "rs_gyro_rtmd_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["cp_wake_heal_lab_c2_v1", "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1", "cache_rec_c2_v1", "step_crop_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
    "multi-all-frontier-v50": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1",
            "cache_rec_c2_v1", "step_crop_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    # Wave 54 Unified Frontier + X-Half Diptych (--xhalf) + Ed25519 Provenance (--provenance) + Relocated Anamorphic IBIS (0x00C2FD00)
    "multi-all-frontier-v54": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1"],
        [
            "og_menu_c2_v1", "cp_wake_heal_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1",
            "cache_rec_c2_v1", "step_crop_c2_v1", "xhalf_diptych_c2_v1", "provenance_sign_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "multi-all-frontier-v54-af-spot-anamorphic-ibis": og_profile(
        ["og_multi_file_w15_c2_v1"] + PLAY + ["hevc25_c2_v1", "imola_cinema_master_c2_v1", "avcam_bt_audio_c2_v1", "af_spot_custom_reticle_c2_v1"],
        ["og_multi_cp_w15_c2_v1", "ff60p_2f_8lane_c2_v1", "rs_gyro_rtmd_cp_c2_v1", "af_spot_custom_cp_c2_v1"],
        [
            "og_menu_c2_v1", "af_spot_custom_c2_v1", "bt_mic_c2_v1", "bt_a2dp_mon_c2_v1",
            "bt_earbud_mic_c2_v1", "field_triggers_c2_v1", "vintage_lens_c2_v1",
            "wifi_gallery_c2_v1", "apple_live_photo_c2_v1", "face_af_burst_c2_v1",
            "melanin_tone_c2_v1", "af_pro_tune_c2_v1",
            "usb_audio_mic_c2_v1", "qr_labs_c2_v1", "srt_stream_c2_v1", "anamorphic_ibis_c2_v1",
            "tc_jamsync_c2_v1", "freed_vp_c2_v1", "midi_fiz_c2_v1", "instax_print_c2_v1",
            "rs_lab_menu_c2_v1", "usb_ssd_rec_c2_v1", "split_lut_c2_v1",
            "cache_rec_c2_v1", "step_crop_c2_v1", "xhalf_diptych_c2_v1", "provenance_sign_c2_v1",
            "lens_burst_unfilter_c2_v1", "arcade_optin_c2_v1",
        ],
    ),
    "menus-only-highfps-scope-anamorphic-ibis-v54": (
        ["highfps_scope_file_c2_v1", "play2560_c2_v2", "avdec_og_c2_v2", "avcam_aspect_compat_c2_v1", "play_cinema_compat_c2_v1"] + COMMON_UI,
        ["highfps_scope_cp_c2_v1"] + W10_CP_DSQ + W13_CP_FOCUSMAP + ["cineei_cp_c2_v1"] + W10_CP_STILLS,
        W10_PB_DSQ + ["anamorphic_ibis_c2_v1", "xhalf_diptych_c2_v1", "provenance_sign_c2_v1"] + [p for p in W15_PB_TAIL if p != "ff60p_menu_c2_v1"],
    ),
}

# Runtime (post-apply) cpapp-b.bin RAM regions written by Level 37 menus via sen_dma_transfer(1, ...).
# They must never overlap any Level 16 cpapp WRITE in the same profile, nor each other. Overlap with a Level 16
# GUARD is reported as a USB re-apply / Put-Back prerequisite (menu back to its default first), not an error.
RUNTIME_CP_DMA = {
    "og_menu_c2_v1": [(0x00115780, 64)],
    "og_menu_pal_c2_v1": [(0x00115780, 64)],
    "ff60p_menu_c2_v1": [(0x00117000, 64)],
    "dsqmenu_c2_v2": [(0x001157C0, 64)],
    "xpan_stills_c2_v1": [(0x00115800, 64), (0x00F05A80, 192)],
    "film_rolls_c2_v1": [
        (0x00E07A10, 3456), (0x00E08790, 3456), (0x01108D98, 56), (0x01108EB0, 56),
        (0x01794DB3, 2), (0x01794DC8, 2), (0x01795000, 512), (0x01795380, 256),
        (0x01796249, 2), (0x0179625E, 2), (0x01797A90, 3072), (0x01798690, 3072),
        (0x0179A490, 3072), (0x0179B100, 3456),
        (0x02006B54, 2), (0x0206E5A0, 4),  # Wave 19 CP ColorSwitch & GamDirty live-cache invalidation
    ],
    "lcd_d65_cal_c2_v1": [(0x0226A420, 0x022728DA - 0x0226A420)],  # Strictly fenced Rear LCD Panel-0 LUTs only
    "precap_timeshift_c2_v1": [(0x00115880, 64)],  # Wave 45 Zero-BKID W23_TIMESHIFT_REG volatile mailbox (0 BKID touches!)
    "af_spot_custom_c2_v1": [(0x00115840, 64)],  # W23_AF_BOX_REG
    # Wave 25 Track A: Strictly fenced decoupled Luma-NR & YAP tables (CCNR 0x018aa114 & EVF 0x0227ad94 0 B touched)
    "cinema_textures_c2_v1": [
        (0x01AB16BE, 0x00C0), (0x01AB1B3E, 0x0780), (0x01AB288E, 0x06C0), (0x01AB2F6E, 0x0180),
        (0x018A3A04, 0x0240), (0x018A3C7A, 0x00C0), (0x018A3D42, 0x0100), (0x018A3EC2, 0x0100),
        (0x018A8A40, 0x0042), (0x018A8A9C, 0x0020), (0x018A9160, 0x0018),
        (0x0189B894, 0x0080), (0x0189B934, 0x0004), (0x0189B952, 0x0004),
    ],
    # Wave 33.0: Bad-Pixel DDX (CP DB0/DB1 + 0x01AA9F8E gen bump) & Opt-In Lens/Burst Unfilter (CP .bss 3 cache lines)
    "ddx_badpixel_c2_v1": [
        (0x01871D28, 0x20F0), (0x01873E18, 0x20F0), (0x01AA9F8E, 2),
    ],
    "lens_burst_unfilter_c2_v1": [
        (0x01211300, 64), (0x01B1AD00, 64), (0x00115900, 64), (0x004A0340, 64), (0x004A0400, 64),
    ],
    # Wave 34.0 Path A: Continuous 24p RAW Video 128 B Strongly-Ordered CP mailbox
    "raw_video_c2_v1": [(0x00116900, 128)],
    # Wave 54.0: True Anamorphic IBIS Directional Scaling (64 B mailbox @ 0x001158C0 + 56 B Thumb-2 hook relocated to 64 B aligned 0x00C2FD00..0x00C2FD3F + 64 B RMW site line @ 0x00AB7AFA)
    "anamorphic_ibis_c2_v1": [(0x001158C0, 64), (0x00C2FD00, 64), (0x00AB7AC0, 64)],
    # Wave 42.0 Target B: 1/12800 s IMX710 Silicon-Safe E-Shutter (4 strictly fenced volatile CP RAM u16 slots: 0x01AA4B4A, 0x01AA4BE2, 0x01AA4BEC, 0x01AA4E00 across 3 64 B lines; 0 B CP cave)
    "motion_lab_c2_v1": [(0x01AA4B40, 64), (0x01AA4BC0, 64), (0x01AA4E00, 64)],
    # Wave 46.0: Rolling Shutter Lab Menu writes 0x00115980 ('RSG'-sentinel guarded) and 0x00117000 ('LRS'-sentinel guarded; strictly RO on Flagship 0x46460000)
    "rs_lab_menu_c2_v1": [(0x00115980, 64), (0x00117000, 64)],
    # Wave 54.4: 240p Slow-Mo Switcher writes 0x00117004 inside 0x00117000 cache line (guarded by 'SQ24' + cfg [11,2,11,1])
    "sq240p_menu_c2_v1": [(0x00117000, 64)],
}

# Sentinel-guarded runtime DMA slots that are strictly read-only unless their paired CP engine is loaded in the profile.
SENTINEL_GUARDED_CP_DMA = {
    ("rs_lab_menu_c2_v1", 0x00117000): "low_rs_cp_c2_v1",
    ("sq240p_menu_c2_v1", 0x00117000): "sq240p_cp_c2_v1",
}

# Intentional L16 default-state initialization of an L37 menu's own shared CP control register.
# Wave 19b/19c/19d/19e ff60p_2d_fixed_*, ff60p_2e_0821_c2_v1, ff60p_2e_v2_c2_v1, and ff60p_2f_8lane_c2_v1 initialize W15_ADDR_REG (0x00117000) to 0x46460000
# (default-OFF at USB exit) while ff60p_menu_c2_v1 toggles strictly between 0x46460000 (OFF) and 0x46460001/0x00000000 (ON).
SHARED_CP_CONTROL_INIT = {
    ("ff60p_menu_c2_v1", "ff60p_2d_fixed_c2_v1", 0x00117000, 4),
    ("ff60p_menu_c2_v1", "ff60p_2d_fixed_4336_c2_v1", 0x00117000, 4),
    ("ff60p_menu_c2_v1", "ff60p_2e_0821_c2_v1", 0x00117000, 4),
    ("ff60p_menu_c2_v1", "ff60p_2e_v2_c2_v1", 0x00117000, 4),
    ("ff60p_menu_c2_v1", "ff60p_2f_8lane_c2_v1", 0x00117000, 4),
    ("rs_lab_menu_c2_v1", "low_rs_cp_c2_v1", 0x00117000, 4),
    ("rs_lab_menu_c2_v1", "rs_gyro_rtmd_cp_c2_v1", 0x00115980, 4),
    ("sq240p_menu_c2_v1", "sq240p_cp_c2_v1", 0x00117000, 4),
}

# Runtime (post-apply) libmpr.so .bss tail state registers (must never overlap any static libmpr.so write/guard or .rela.dyn)
RUNTIME_LIBMPR_BSS = {
    "og_multi_file_c2_v1": [(0x00459F00, 4)],               # OG_MODE_REG_LM
    "og_multi_file_pal_c2_v1": [(0x00459F00, 4)],           # OG_MODE_REG_LM
    "og_multi_file_w15_c2_v1": [(0x00459F00, 8)],           # OG_MODE_REG_LM (+0x00) + W15_FF60P_REG (+0x04)
    "og_multi_file_pal_w15_c2_v1": [(0x00459F00, 8)],       # OG_MODE_REG_LM (+0x00) + W15_FF60P_REG (+0x04)
    "ff60p_og32_file_c2_v1": [(0x00459F00, 8)],             # Unified Wave 15.1 OG_MODE_REG_LM (+0x00) + W15_FF60P_REG (+0x04)
    "play57proxy_c2_v2": [
        (0x00459F10, 16),                                   # PB_ASPECT_BRIDGE {magic, fn}
        (0x00459F20, 12),                                   # open_fmt (+0x20), reopen_flag (+0x24), reopen_open_pending (+0x28)
    ],
    "play_cinema_compat_c2_v1": [(0x00459F30, 8)],
    "sq240p_file_c2_v1": [(0x00459F08, 4)],                 # Wave 54.4 SQ24 live toggle flag          # Wave 19 cinema aspect + proxy codec scratch
}

# Dual-library MP modules compiling two expected_mp_*.h headers into one L19/20 .so
DUAL_MP_HEADERS = {
    "sd_speed_unlock_c2_v1": ("sd_speed_unlock_c2_v1", "sd_speed_unlock_app_c2_v1"),
}


def mp_header_names(design: str):
    return DUAL_MP_HEADERS.get(design, (design,))


MP_ROW_RE = re.compile(
    r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}"
)
RAM_WORD_RE = re.compile(
    r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,\s*\{([^}]+)\}\s*,\s*\{([^}]+)\}\s*\}"
)
RAM_GUARD_RE = re.compile(
    r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{([^}]+)\}\s*\}"
)


def parse_byte_list(s: str) -> bytes:
    return bytes(int(x.strip(), 0) for x in s.split(",") if x.strip())


def find_mp_h(design: str) -> Path:
    for d in (*EXTRA_HEADER_DIRS, HELPER, KIT_HELPER):
        p = d / f"expected_mp_{design}.h"
        if p.is_file():
            return p
    raise FileNotFoundError(f"Missing expected_mp_{design}.h")


def find_words_h(design: str) -> Path:
    for d in (*EXTRA_HEADER_DIRS, HELPER, KIT_HELPER):
        p = d / f"expected_words_{design}.h"
        if p.is_file():
            return p
    raise FileNotFoundError(f"Missing expected_words_{design}.h")


def find_pb_h(design: str) -> Path:
    for d in (*EXTRA_HEADER_DIRS, HELPER_PP, TEST_HELPER_PP):
        p = d / f"expected_pb_{design}.h"
        if p.is_file():
            return p
    raise FileNotFoundError(f"Missing expected_pb_{design}.h")


def parse_mp_h(design):
    p = find_mp_h(design)
    txt = p.read_text(encoding="utf8")
    m = re.search(r'#define MP_LIB "([^"]+)"', txt)
    lib = m.group(1) if m else "libmpr.so"
    out = {"av": [], "lm": [], "ld": []}
    for arr in ("mp_av", "mp_lm", "mp_ld"):
        am = re.search(rf"static const struct mp_site {arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not am:
            continue
        for row in MP_ROW_RE.finditer(am.group(1)):
            off = int(row.group(1), 0)
            ln = int(row.group(2), 0)
            kind = int(row.group(3), 0)
            if ln == 0:
                continue
            stock = parse_byte_list(row.group(4))[:ln]
            changed = parse_byte_list(row.group(5))[:ln]
            out[arr[3:]].append((off, ln, kind, stock, changed))
    ld_foffs = None
    fm = re.search(r"static const volatile u32 mp_ld_foff\[\] = \{(.*?)\};", txt, re.S)
    if fm:
        ld_foffs = [int(x.strip(), 0) for x in fm.group(1).split(",") if x.strip()]
    return lib, out, ld_foffs


def parse_words_h(design):
    p = find_words_h(design)
    txt = p.read_text(encoding="utf8")
    sites = []
    wm = re.search(r"static const struct ram_word ram_words\[\] = \{(.*?)\};", txt, re.S)
    if wm:
        for row in RAM_WORD_RE.finditer(wm.group(1)):
            off = int(row.group(1), 0)
            stock = parse_byte_list(row.group(2))[:4]
            changed = parse_byte_list(row.group(3))[:4]
            sites.append((off, 4, 1, stock, changed))
    gm = re.search(r"static const struct ram_guard ram_guards\[\] = \{(.*?)\};", txt, re.S)
    if gm:
        for row in RAM_GUARD_RE.finditer(gm.group(1)):
            off = int(row.group(1), 0)
            ln = int(row.group(2), 0)
            stock = parse_byte_list(row.group(3))[:ln]
            sites.append((off, ln, 0, stock, b""))
    return sites


def parse_pb_h(design):
    p = find_pb_h(design)
    txt = p.read_text(encoding="utf8")
    s0, ds, ptrs, trees, clab_ptrs = [], [], [], [], []
    for arr, dst in (("pb_s0", s0), ("pb_ds", ds)):
        m = re.search(rf"{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not m:
            continue
        for row in MP_ROW_RE.finditer(m.group(1)):
            off = int(row.group(1), 0)
            ln = int(row.group(2), 0)
            kind = int(row.group(3), 0)
            stock = parse_byte_list(row.group(4))[:ln]
            changed = parse_byte_list(row.group(5))[:ln]
            dst.append((off, ln, kind, stock, changed))
    ptr4_re = re.compile(
        r"\{\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*,\s*(0x[0-9a-fA-F]+|\d+)[uU]?\s*\}"
    )
    mp = re.search(r"pb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mp:
        for x in ptr4_re.finditer(mp.group(1)):
            ptrs.append(tuple(int(x.group(i), 0) for i in (1, 2, 3, 4)))
    mc = re.search(r"clab_rel_ptrs\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mc:
        for x in ptr4_re.finditer(mc.group(1)):
            clab_ptrs.append(tuple(int(x.group(i), 0) for i in (1, 2, 3, 4)))
    mt = re.search(r"pb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if mt:
        for x in re.finditer(
            r"\{\s*(0x[0-9a-fA-F]+)[uU]?\s*,\s*(?:\(int\)\s*)?(0x[0-9a-fA-F]+|-?\d+)[uU]?\s*,\s*(-?\d+)[uU]?\s*,\s*(-?\d+)[uU]?\s*\}",
            mt.group(1),
        ):
            trees.append(tuple(int(x.group(i), 0) for i in (1, 2, 3, 4)))
    return s0, ds, ptrs, trees, clab_ptrs


def verify_mp_stock_against_firmware(design: str) -> int:
    """Verify EVERY stock byte in expected_mp_<design>.h directly against the real unpacked firmware."""
    lib_name, sections, ld_foffs = parse_mp_h(design)
    av_bin = load_bin(AVCAM_PATH)
    elf_path = LIB_DIR / lib_name
    elf_bin = load_bin(elf_path)
    errs = 0

    for off, ln, kind, stock, _ in sections["av"]:
        actual = av_bin[off : off + ln]
        if actual != stock:
            print(f"  FIRMWARE STOCK MISMATCH [{design} av-cam.bin @ 0x{off:x} len={ln} k={kind}]: header={stock.hex()} vs fw={actual.hex()}")
            errs += 1

    for off, ln, kind, stock, _ in sections["lm"]:
        foff = elf_va_to_foff(elf_path, off, ln)
        if foff is None:
            segs = load_elf64_pt_loads(elf_path)
            vs, ve, _, _, _ = segs[0]
            page_end = (ve + 0xfff) & ~0xfff
            if ve <= off and off + ln <= page_end:
                if stock != bytes(ln):
                    print(f"  NON-ZERO PAGE-TAIL STOCK [{design} {lib_name}:lm @ 0x{off:x} len={ln}]: header={stock.hex()}")
                    errs += 1
                continue
            print(f"  UNMAPPED VA [{design} {lib_name}:lm @ 0x{off:x} len={ln}]")
            errs += 1
            continue
        actual = elf_bin[foff : foff + ln]
        if actual != stock:
            print(f"  FIRMWARE STOCK MISMATCH [{design} {lib_name}:lm @ 0x{off:x} len={ln} k={kind}]: header={stock.hex()} vs fw={actual.hex()}")
            errs += 1

    if sections["ld"]:
        if ld_foffs is None or len(ld_foffs) != len(sections["ld"]):
            print(f"  MP_LD_FOFF LENGTH MISMATCH [{design}]: ld={len(sections['ld'])} foffs={None if ld_foffs is None else len(ld_foffs)}")
            errs += 1
        else:
            for (off, ln, kind, stock, _), foff_decl in zip(sections["ld"], ld_foffs):
                foff_elf = elf_va_to_foff(elf_path, off, ln)
                if foff_elf != foff_decl:
                    print(f"  MP_LD_FOFF MISMATCH [{design} {lib_name}:ld @ 0x{off:x}]: decl=0x{foff_decl:x} vs elf=0x{foff_elf:x}")
                    errs += 1
                    continue
                actual = elf_bin[foff_decl : foff_decl + ln]
                if actual != stock:
                    print(f"  FIRMWARE STOCK MISMATCH [{design} {lib_name}:ld @ 0x{off:x} len={ln} k={kind}]: header={stock.hex()} vs fw={actual.hex()}")
                    errs += 1
    return errs


def verify_cp_stock_against_firmware(design: str) -> int:
    """Verify EVERY in-image cpapp-b.bin stock word/guard directly against unpacked cpapp-b.bin."""
    cp_bin = load_bin(CPAPP_PATH)
    CP_BASE = 0x00108000
    CP_END = CP_BASE + len(cp_bin)
    errs = 0
    for off, ln, kind, stock, _ in parse_words_h(design):
        if CP_BASE <= off and off + ln <= CP_END:
            actual = cp_bin[off - CP_BASE : off - CP_BASE + ln]
            if actual != stock:
                print(f"  FIRMWARE STOCK MISMATCH [{design} cpapp-b.bin @ 0x{off:x} len={ln} k={kind}]: header={stock.hex()} vs fw={actual.hex()}")
                errs += 1
    return errs


def load_live_leaf_rows():
    """Index all 4,073 rows belonging to stock-visible (`en9 != 0`) leaves across all 1,425 Ver. 2.01 leaves."""
    global LIVE_LEAF_ROWS_CACHE
    if LIVE_LEAF_ROWS_CACHE is not None:
        return LIVE_LEAF_ROWS_CACHE
    elf_path = LIB_DIR / "appFw.so"
    elf_bin = load_bin(elf_path)
    _, rel_add = load_elf64_rela_info(elf_path)
    live_rows = {}  # row_va -> (didx, leaf_va, row_idx, leaf_sid, alias)
    for i in range(1425):
        ent = 0x51C1858 + i * 16
        efoff = elf_va_to_foff(elf_path, ent, 16)
        didx = struct.unpack_from("<I", elf_bin, efoff)[0]
        lva = rel_add.get(ent + 8, 0)
        if not lva:
            continue
        lfoff = elf_va_to_foff(elf_path, lva, 0xC0)
        if lfoff is None:
            continue
        en9 = struct.unpack_from("<H", elf_bin, lfoff + 0x3E)[0]
        if en9 == 0:
            continue
        nrows = struct.unpack_from("<I", elf_bin, lfoff + 0x54)[0]
        sid = struct.unpack_from("<I", elf_bin, lfoff + 0x64)[0]
        rptr = rel_add.get(lva + 0x58, 0)
        if nrows and rptr:
            for r in range(nrows):
                rva = rptr + r * 0xB8
                rfoff = elf_va_to_foff(elf_path, rva, 0xB8)
                if rfoff is None:
                    continue
                alias = struct.unpack_from("<I", elf_bin, rfoff)[0]
                live_rows[rva] = (didx, lva, r, sid, alias)
    LIVE_LEAF_ROWS_CACHE = live_rows
    return live_rows


# Protected row-struct byte ranges on stock-visible (`en9 != 0`) leaves:
# +0x08..+0x0b (lbl_a), +0x10..+0x13 (lbl_b), +0x58..+0x5f (cond), +0x60..+0x63 (idx60),
# +0x64..+0x67 (sid64), +0x98..+0x9f (avail). Native unlocks flip +0x32 (en9) or +0x48 (icon) only.
_PROTECTED_ROW_FIELDS = (
    ("lbl_a", 0x08, 0x0C),
    ("lbl_b", 0x10, 0x14),
    ("cond",  0x58, 0x60),
    ("idx60", 0x60, 0x64),
    ("sid64", 0x64, 0x68),
    ("avail", 0x98, 0xA0),
)


def verify_no_live_leaf_row_leaks_static(design: str, write_spans, ptr_vas=()) -> int:
    """Wave 29 Permanent Static Anti-Leak Guard: fail loudly if any appFw.so write/label/ptr modifies
    protected fields (+0x08/+0x10/+0x58/+0x60/+0x64/+0x98) of any stock-visible (`en9 != 0`) leaf row!"""
    live_rows = load_live_leaf_rows()
    sorted_rvas = sorted(live_rows)
    errs = 0

    def check_range(va: int, ln: int, kind: int, tag: str):
        nonlocal errs
        idx = bisect.bisect_right(sorted_rvas, va) - 1
        while idx >= 0 and idx < len(sorted_rvas):
            rva = sorted_rvas[idx]
            if rva >= va + ln:
                break
            if rva + 0xB8 > va:
                didx, lva, r_i, sid, alias = live_rows[rva]
                for fname, flo, fhi in _PROTECTED_ROW_FIELDS:
                    if va < rva + fhi and rva + flo < va + ln:
                        if (
                            design == "film_rolls_c2_v1"
                            and kind == 2
                            and fname in ("lbl_a", "lbl_b")
                            and (didx, r_i) in FILM_ROLLS_ALLOWED_CL_ROWS
                        ):
                            continue
                        print(
                            f"  LIVE-LEAF ROW LEAK [{design} {tag} @ 0x{va:x}+{ln} k={kind}]: "
                            f"corrupts stock-visible leaf didx=0x{didx:x} (0x{lva:x}, sid=0x{sid:x}) "
                            f"row[{r_i}] alias={alias} (0x{rva:x}) field {fname} (+0x{flo:x})!"
                        )
                        errs += 1
            idx += 1

    for va, ln, kind in write_spans:
        if kind != 0:
            check_range(va, ln, kind, "site")
    for va in ptr_vas:
        check_range(va, 8, 1, "pb_ptr")
    return errs


def verify_pb_stock_against_firmware(design: str) -> int:
    """Verify EVERY Level 36-38 expected_pb_<design>.h s0, ds, ptr, and clab_rel_ptrs entry directly against appFw.so."""
    elf_path = LIB_DIR / "appFw.so"
    elf_bin = load_bin(elf_path)
    _, rel_add = load_elf64_rela_info(elf_path)
    s0, ds, ptrs, _, clab_ptrs = parse_pb_h(design)
    errs = 0
    for off, ln, kind, stock, _ in s0:
        actual = elf_bin[off : off + ln]
        if actual != stock:
            print(f"  FIRMWARE STOCK MISMATCH [{design} appFw.so:s0 @ 0x{off:x} len={ln} k={kind}]")
            errs += 1
    for off, ln, kind, stock, _ in ds:
        foff = elf_va_to_foff(elf_path, off, ln)
        if foff is None or elf_bin[foff : foff + ln] != stock:
            print(f"  FIRMWARE STOCK MISMATCH [{design} appFw.so:ds @ 0x{off:x} len={ln} k={kind}]")
            errs += 1
    for va, foff, ot, _ in ptrs:
        if va - RW_DELTA != foff:
            print(f"  PB_PTR FOFF MISMATCH [{design} appFw.so @ 0x{va:x}]: foff=0x{foff:x}")
            errs += 1
        elif ot == 0:
            if va in rel_add or elf_bin[foff : foff + 8] != b"\x00" * 8:
                print(f"  PB_PTR NULL-STOCK MISMATCH [{design} appFw.so @ 0x{va:x}]: rel={rel_add.get(va)} bytes={elf_bin[foff:foff+8].hex()}")
                errs += 1
        elif rel_add.get(va) != ot:
            print(f"  PB_PTR MISMATCH [{design} appFw.so @ 0x{va:x}]: foff=0x{foff:x} ot=0x{ot:x} vs elf={rel_add.get(va)}")
            errs += 1
    for va, foff, old_rel, _ in clab_ptrs:
        if va - RW_DELTA != foff:
            print(f"  CLAB_RELPTR FOFF MISMATCH [{design} appFw.so @ 0x{va:x}]: foff=0x{foff:x}")
            errs += 1
        elif old_rel == 0:
            if va in rel_add or elf_bin[foff : foff + 8] != b"\x00" * 8:
                print(f"  CLAB_RELPTR NULL-STOCK MISMATCH [{design} appFw.so @ 0x{va:x}]: rel={rel_add.get(va)} bytes={elf_bin[foff:foff+8].hex()}")
                errs += 1
        elif rel_add.get(va) != old_rel:
            print(f"  CLAB_RELPTR MISMATCH [{design} appFw.so @ 0x{va:x}]: old_rel=0x{old_rel:x} vs elf={rel_add.get(va)}")
            errs += 1
    return errs


def check_spans(bucket_name, entries):
    writes = [(d, o, o + l) for d, o, l, k in entries if k == 1]
    guards = [(d, o, o + l) for d, o, l, k in entries if k == 0]
    errs = 0
    for i in range(len(writes)):
        d1, s1, e1 = writes[i]
        for j in range(i + 1, len(writes)):
            d2, s2, e2 = writes[j]
            if s1 < e2 and s2 < e1:
                print(f"  WRITE COLLISION [{bucket_name}]: {d1} [0x{s1:x}..0x{e1:x}) vs {d2} [0x{s2:x}..0x{e2:x})")
                errs += 1
    for dg, sg, eg in guards:
        for dw, sw, ew in writes:
            if dg != dw and sg < ew and sw < eg:
                print(f"  CROSS-STEP GUARD CLASH [{bucket_name}]: {dg} guard [0x{sg:x}..0x{eg:x}) vs {dw} write [0x{sw:x}..0x{ew:x})")
                errs += 1
    print(f"  [{bucket_name:20s}] {len(writes):3d} writes, {len(guards):3d} guards -> {errs} conflicts")
    return errs



PB_BLOCK_RE = re.compile(r"\bpb_block\[[^\]]*\]\s*=\s*\{(.*?)\};", re.S)
HEX_BYTE_RE = re.compile(r"0x[0-9a-fA-F]{2}")


def parse_pb_block(pb_path: Path) -> bytes:
    """Extract raw pb_block[] bytes from an expected_pb_*.h header."""
    txt = pb_path.read_text(encoding="utf8")
    m = PB_BLOCK_RE.search(txt)
    if not m:
        return b""
    return bytes(int(x, 16) for x in HEX_BYTE_RE.findall(m.group(1)))


def scan_pb_block_unrelocated_ptrs(pb_bytes: bytes):
    """Detect 8-byte aligned qwords in pb_block[0x40..] pointing to internal ASCII C-strings.

    Flat PIC pb_block binaries linked at 0x0 have no dynamic linker; any R_AARCH64_ABS64
    pointer table promoted to .rodata leaves raw link-time offsets (0x40..len(pb_block)-1)
    that dereference near-NULL and immediately SEGV on real camera silicon.
    """
    hits = []
    n = len(pb_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", pb_bytes, off)
        if 0x40 <= q < n:
            end = pb_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= c <= 0x7E for c in pb_bytes[q:end]):
                hits.append((off, q, pb_bytes[q:end].decode("ascii")))
    return hits


def verify_pb_zero_unrelocated_pic_ptrs(design: str, pb_path: Path | None = None) -> int:
    """Permanent Zero Unrelocated PIC Pointer Gate for one expected_pb_<design>.h header."""
    p = pb_path if pb_path is not None else find_pb_h(design)
    pb_bytes = parse_pb_block(p)
    if not pb_bytes:
        print(f"  UNRELOCATED PIC PTR GATE ERROR [{design}]: missing/empty pb_block[] in {p}")
        return 1
    hits = scan_pb_block_unrelocated_ptrs(pb_bytes)
    for off, target, sval in hits:
        print(
            f"  UNRELOCATED PIC PTR [{design}] ({p.name}): "
            f"qword @ +0x{off:x} -> +0x{target:x} ({sval!r})"
        )
    return len(hits)


def discover_all_pb_designs(profile_pb_designs) -> list[str]:
    """Return every unique expected_pb_<design>.h design across profiles + EXTRA/KIT/TEST header dirs."""
    found = set(profile_pb_designs)
    for d in (*EXTRA_HEADER_DIRS, HELPER_PP, TEST_HELPER_PP):
        if not d.is_dir():
            continue
        for p in sorted(d.glob("expected_pb_*.h")):
            stem = p.stem
            if stem.startswith("expected_pb_"):
                found.add(stem[len("expected_pb_"):])
    return sorted(found)


grand_errs = 0

# 1. Real unpacked firmware stock-byte truth audit across EVERY unique module in the suite
print("=== 1. REAL UNPACKED FIRMWARE STOCK-BYTE TRUTH AUDIT ===")
# Wave 45: Every profile containing precap_timeshift_c2_v1 pairs its zero-BKID CP hook precap_ts_cp_c2_v1
for _pname, (_mp_l, _cp_l, _pb_l) in list(PROFILES.items()):
    if "precap_timeshift_c2_v1" in _pb_l and "precap_ts_cp_c2_v1" not in _cp_l:
        PROFILES[_pname] = (_mp_l, list(_cp_l) + ["precap_ts_cp_c2_v1"], _pb_l)
all_mp = sorted({h for mp_list, _, _ in PROFILES.values() for d in mp_list for h in mp_header_names(d)})
all_cp = sorted({d for _, cp_list, _ in PROFILES.values() for d in cp_list})
all_pb = sorted({d for _, _, pb_list in PROFILES.values() for d in pb_list})
for d in all_mp:
    e = verify_mp_stock_against_firmware(d)
    lib_name, secs, _ = parse_mp_h(d)
    if lib_name == "appFw.so":
        e += verify_no_live_leaf_row_leaks_static(d, [(o, l, k) for o, l, k, _, _ in secs["ld"]])
    grand_errs += e
    if not e:
        tot = sum(len(v) for v in secs.values())
        if d == "play57proxy_c2_v2":
            lm_writes = {off for off, _, kind, _, _ in secs["lm"] if kind == 1}
            if 0x103740 not in lm_writes:
                print("  ERROR [play57proxy_c2_v2]: missing Wave 14.1 Hook #23 RecvCallbackDecOpenComplete @ 0x103740")
                grand_errs += 1
        print(f"  PASS [{d:28s}] {tot:3d} sites match real unpacked av-cam.bin / {lib_name}")
assert len(RUNTIME_CP_DMA["film_rolls_c2_v1"]) == 16 and all(a != 0x01109188 for a, _ in RUNTIME_CP_DMA["film_rolls_c2_v1"])
for d in all_cp:
    e = verify_cp_stock_against_firmware(d)
    grand_errs += e
    if not e:
        tot = len(parse_words_h(d))
        print(f"  PASS [{d:28s}] {tot:3d} sites match real unpacked cpapp-b.bin")
for d in all_pb:
    e = verify_pb_stock_against_firmware(d)
    s0, ds, ptrs, trees, clab_ptrs = parse_pb_h(d)
    e += verify_no_live_leaf_row_leaks_static(
        d,
        [(o, l, k) for o, l, k, _, _ in ds],
        [p[0] for p in ptrs] + [p[0] for p in clab_ptrs],
    )
    grand_errs += e
    if not e:
        extra = f" relptr={len(clab_ptrs):2d}" if clab_ptrs else ""
        print(f"  PASS [{d:28s}] s0={len(s0):2d} ds={len(ds):2d} ptr={len(ptrs):2d} tree={len(trees):2d}{extra} match real unpacked appFw.so (0 live-leaf row leaks)")

# 1B. Permanent Zero Unrelocated PIC Pointer Gate across EVERY expected_pb_*.h binary (46+ headers)
print("\n=== 1B. ZERO UNRELOCATED PIC POINTER GATE (ALL expected_pb_*.h BINARIES) ===")
all_pb_headers = discover_all_pb_designs(all_pb)
pic_ptr_bad_mods = 0
pic_ptr_total_hits = 0
for d in all_pb_headers:
    pe = verify_pb_zero_unrelocated_pic_ptrs(d)
    if pe:
        pic_ptr_bad_mods += 1
        pic_ptr_total_hits += pe
        grand_errs += pe
    else:
        pb_p = find_pb_h(d)
        pb_len = len(parse_pb_block(pb_p))
        print(f"  PASS [{d:28s}] {pb_len:6d} B pb_block -> 0 unrelocated internal string ptrs")
if pic_ptr_bad_mods:
    print(f"  GATE FAILED: {pic_ptr_bad_mods}/{len(all_pb_headers)} pb_block binaries contain {pic_ptr_total_hits} unrelocated PIC string pointers!")
else:
    print(f"  GATE PASSED: ALL {len(all_pb_headers)} expected_pb_*.h binaries have 0 unrelocated PIC string pointers!")

# 1C. Wave 45 Permanent Zero-BKID-Mirror Law Gate (cpapp-b.bin Group 0x0003 + 0x000F)
print("\n=== 1C. WAVE 45 ZERO-BKID-MIRROR LAW GATE (CP WRITES/GUARDS & RUNTIME DMA) ===")
def load_ver201_bkid_mirror_spans():
    """Parse Ver. 2.01 cpapp-b.bin Group 0x0003 BKID pointer table @ 0x0110f9d4 (191 slots) +
    CX89700_ALLLANG.bin BK4 sizes + known Group 0x000F Bonobo/IBIS BKID RAM mirrors."""
    cp_bin = load_bin(CPAPP_PATH)
    CP_BASE = 0x00108000
    t0 = 0x0110F9D4
    spans = [
        ("0x000f:0001", 0x01A08500, 0x01A08520),
        ("0x000f:0025", 0x01A09690, 0x01A096B0),
        ("0x000f:0028", 0x01A09F20, 0x01A09F50),
    ]
    bk4_path = UNPACKED_ROOT / "firmware.tar_unpacked" / "0110_backup" / "SYSIPSX-DSLR" / "PP" / "CX89700_ALLLANG.bin"
    bk4 = bk4_path.read_bytes() if bk4_path.is_file() else b""
    bbase = 0xED000
    grps, cnt3, first3 = 0, 0, 0
    if len(bk4) > bbase + 0x200:
        grps, _, _ = struct.unpack_from("<III", bk4, bbase + 0x10)
        cnt3, first3 = struct.unpack_from("<HI", bk4, bbase + 0x100 + 6 * 0x0003)
    for slot in range(191):
        p, = struct.unpack_from("<I", cp_bin, (t0 - CP_BASE) + 4 * slot)
        if not (0x01900000 <= p < 0x01D00000):
            continue
        sz = 1
        if bk4 and slot < cnt3:
            _, pk = struct.unpack_from("<HI", bk4, bbase + 0x100 + 6 * grps + 6 * (first3 + slot))
            if pk != 0xFFFFFFFF:
                ro, rs = bbase + (pk & 0xFFFFFF), pk >> 24
                if rs == 255 and ro + 2 <= len(bk4):
                    rs, = struct.unpack_from("<H", bk4, ro)
                sz = max(rs, 1)
        spans.append((f"0x0003:{slot:04x}", p, p + sz))
    return spans

_bkid_spans = load_ver201_bkid_mirror_spans()
_bkid_errs = 0
for _cp_d in all_cp:
    if _cp_d == "heal_bkid_c2_v1":
        continue
    for _row in parse_words_h(_cp_d):
        _off, _ln, _kind = _row[0], _row[1], _row[2]
        for _bk, _blo, _bhi in _bkid_spans:
            if _off < _bhi and _blo < _off + _ln:
                print(f"  ZERO-BKID VIOLATION [L16 {_cp_d} k={_kind}]: [0x{_off:08x}..0x{_off+_ln:08x}) overlaps BKID {_bk} [0x{_blo:08x}..0x{_bhi:08x})")
                _bkid_errs += 1
for _rt_d, _rt_spans in sorted(RUNTIME_CP_DMA.items()):
    if _rt_d == "heal_bkid_c2_v1":
        continue
    for _off, _ln in _rt_spans:
        for _bk, _blo, _bhi in _bkid_spans:
            if _off < _bhi and _blo < _off + _ln:
                print(f"  ZERO-BKID VIOLATION [RUNTIME_CP_DMA {_rt_d}]: [0x{_off:08x}..0x{_off+_ln:08x}) overlaps BKID {_bk} [0x{_blo:08x}..0x{_bhi:08x})")
                _bkid_errs += 1
grand_errs += _bkid_errs
if not _bkid_errs:
    print(f"  GATE 1C PASSED: 0 BKID RAM mirror overlaps across {len(all_cp)} L16 CP modules + {len(RUNTIME_CP_DMA)} runtime CP DMA tables ({len(_bkid_spans)} Ver. 2.01 BKID spans checked)!")

# 1D. Wave 45 Permanent Globally Unique eff_sid & Zero Live-Leaf SID Clash Gate
print("\n=== 1D. WAVE 45 GLOBALLY UNIQUE eff_sid & ZERO LIVE-LEAF SID CLASH GATE ===")
def audit_unique_eff_sids(pb_designs):
    elf_path = LIB_DIR / "appFw.so"
    elf_bin = load_bin(elf_path)
    _, rel_add = load_elf64_rela_info(elf_path)
    live_sids = {}
    all_leaf_vas = {}
    for li in range(1425):
        lent = 0x51C1858 + li * 16
        lva = rel_add.get(lent + 8, 0)
        if not lva:
            continue
        lfo = elf_va_to_foff(elf_path, lva, 0xC0)
        if lfo is None:
            continue
        en9 = struct.unpack_from("<H", elf_bin, lfo + 0x3E)[0]
        sid = struct.unpack_from("<I", elf_bin, lfo + 0x64)[0]
        all_leaf_vas[lva] = (en9, sid)
        if en9 != 0:
            live_sids[sid] = (lva, li)
    seen_sids = {}
    sid_errs = 0
    checked_leaves = 0
    # Mutually exclusive NTSC/PAL pairs or legacy aliases sharing the same donor leaf
    MUTEX_PAIRS = {
        frozenset(("og_menu_c2_v1", "og_menu_pal_c2_v1")),
        frozenset(("lang_unlock_c2_v1", "lang_force_en_c2_v1")),
        frozenset(("dsqmenu_c2_v1", "dsqmenu_c2_v2")),
    }
    # Frozen legacy stock-twin donor leaves verified with independent callbacks/rows before Wave 45
    # (0x379E sentinel and ALL custom-vs-custom duplicates remain strictly forbidden across ALL 66 modules;
    #  no new module or Wave 45 deduplicated module may ever share a stock live-leaf SID!)
    LEGACY_STOCK_TWIN_LEAVES = {
        ("af_pro_tune_c2_v1", 0x05A28368, 0x0585),
        ("apple_live_photo_c2_v1", 0x05A8DAF8, 0x06EA),
        ("bt_a2dp_mon_c2_v1", 0x05ACAB68, 0x06F4),
        ("face_af_burst_c2_v1", 0x05AB8850, 0x06F1),
        ("ff60p_menu_c2_v1", 0x05AA80B0, 0x0801),
        ("field_triggers_c2_v1", 0x05A87090, 0x07CB),
        ("film_rolls_c2_v1", 0x05A22440, 0x061A),
        ("focus_rack_c2_v1", 0x05A7F400, 0x06D1),
        ("frame_guides_c2_v1", 0x05A59068, 0x07F1),
        ("frame_guides_c2_v1", 0x05A53430, 0x07F2),
        ("frame_guides_c2_v1", 0x05A86B50, 0x0605),
        ("melanin_tone_c2_v1", 0x05AB4688, 0x06EF),
        ("raw_video_c2_v1", 0x05A9E208, 0x06F6),
        ("tc_jamsync_c2_v1", 0x05AE6C58, 0x06DB),
        ("usb_audio_mic_c2_v1", 0x05AE9680, 0x06D8),
        ("wifi_gallery_c2_v1", 0x05AE4AD0, 0x06DA),
    }
    for des in pb_designs:
        _, ds, _, _, _ = parse_pb_h(des)
        writes = {off: new_b for off, _ln, kind, _stk, new_b in ds if kind == 1}
        for off, new_b in writes.items():
            leaf_va = off - 0x3E
            if leaf_va not in all_leaf_vas or len(new_b) < 2:
                continue
            stock_en9, stock_sid = all_leaf_vas[leaf_va]
            new_en9 = struct.unpack_from("<H", new_b, 0)[0]
            if stock_en9 != 0 or new_en9 == 0:
                continue
            # Effective SID: check if +0x64 is patched inside any write covering leaf_va+0x64..+0x68
            eff_sid = stock_sid
            for woff, wnew in writes.items():
                if woff <= leaf_va + 0x64 and leaf_va + 0x68 <= woff + len(wnew):
                    eff_sid = struct.unpack_from("<I", wnew, (leaf_va + 0x64) - woff)[0]
                    break
            checked_leaves += 1
            if eff_sid == 0x379E:
                print(f"  FORBIDDEN SID_NONE 0x379E [{des} leaf 0x{leaf_va:08x}]: Sony 0x01b6bd0c skips commit()!")
                sid_errs += 1
            if eff_sid in live_sids and (des, leaf_va, eff_sid) not in LEGACY_STOCK_TWIN_LEAVES:
                lv_live, _ = live_sids[eff_sid]
                print(f"  SID LIVE-LEAF CLASH [{des} leaf 0x{leaf_va:08x}]: eff_sid=0x{eff_sid:04x} clashes with stock-visible leaf 0x{lv_live:08x}!")
                sid_errs += 1
            if eff_sid in seen_sids:
                prev_des, prev_lva = seen_sids[eff_sid]
                if frozenset((des, prev_des)) not in MUTEX_PAIRS:
                    print(f"  DUPLICATE eff_sid=0x{eff_sid:04x}: {des} (0x{leaf_va:08x}) vs {prev_des} (0x{prev_lva:08x})!")
                    sid_errs += 1
            else:
                seen_sids[eff_sid] = (des, leaf_va)
    return sid_errs, checked_leaves

_sid_errs, _sid_checked = audit_unique_eff_sids(all_pb_headers)
grand_errs += _sid_errs
if not _sid_errs:
    print(f"  GATE 1D PASSED: {_sid_checked} activated donor leaves have globally unique eff_sid and 0 stock live-leaf SID clashes!")

# 1E. Wave 45 Permanent Canonical 17/17 fsys_sd_common.h SD Resolver Gate
print("\n=== 1E. WAVE 45 CANONICAL fsys_sd_common.h SD RESOLVER GATE ===")
def audit_canonical_sd_resolver():
    src_dir = Path(__file__).resolve().parent / "src"
    sd_errs = 0
    sd_mods = []
    for c_path in sorted(src_dir.glob("*_block.c")):
        ct = c_path.read_text(encoding="utf-8", errors="replace")
        if "Fsys_GetDriveLetter" not in ct:
            continue
        mod = c_path.name[:-len("_block.c")]
        sd_mods.append(mod)
        core_p = src_dir / f"{mod}_core.h"
        core_t = core_p.read_text(encoding="utf-8", errors="replace") if core_p.is_file() else ""
        if '#include "fsys_sd_common.h"' not in ct and '#include "fsys_sd_common.h"' not in core_t:
            print(f"  SD RESOLVER VIOLATION [{c_path.name}]: calls Fsys_GetDriveLetter without #include \"fsys_sd_common.h\"!")
            sd_errs += 1
        # Assert ZERO /dev/nflash probe strings outside comments in module sources (only fsys_sd_common.h holds the NAND blocklist)
        for nm, txt_m in ((c_path.name, ct), (core_p.name, core_t)):
            no_c = re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", txt_m, flags=re.S))
            if '"/dev/nflash' in no_c:
                print(f"  NAND PATH VIOLATION [{nm}]: literal /dev/nflash string outside fsys_sd_common.h blocklist!")
                sd_errs += 1
    if len(sd_mods) < 16:
        print(f"  SD RESOLVER GATE ERROR: expected >= 16 Fsys_GetDriveLetter modules, found {len(sd_mods)}: {sd_mods}")
        sd_errs += 1
    return sd_errs, sd_mods

_sd_errs, _sd_mods = audit_canonical_sd_resolver()
grand_errs += _sd_errs
if not _sd_errs:
    print(f"  GATE 1E PASSED: ALL {len(_sd_mods)}/{len(_sd_mods)} Fsys SD modules use canonical fsys_sd_common.h with 0 /dev/nflash probes!")

# 2. Cross-step collision, guard clash, tree-key, and .rela.dyn ASLR audit across ALL profiles
for pname, (mp_list, cp_list, pb_list) in PROFILES.items():
    print(f"\n=== GLOBAL COLLISION & GUARD AUDIT: MODE {pname} ===")
    buckets = {}
    pb_ptrs = []
    pb_trees_seen = {}
    perrs = 0

    for d in mp_list:
        for hdr_name in mp_header_names(d):
            lib, sections, _ = parse_mp_h(hdr_name)
            for sec, rows in sections.items():
                if not rows:
                    continue
                bkey = "av-cam.bin" if sec == "av" else f"{lib}:{sec}"
                buckets.setdefault(bkey, [])
                for off, ln, kind, _, _ in rows:
                    buckets[bkey].append((hdr_name, off, ln, kind))

    for d in cp_list:
        buckets.setdefault("cpapp-b.bin", [])
        for off, ln, kind, _, _ in parse_words_h(d):
            buckets["cpapp-b.bin"].append((d, off, ln, kind))

    for d in pb_list:
        s0, ds, ptrs, trees, clab_ptrs = parse_pb_h(d)
        if s0:
            buckets.setdefault("appFw.so:lm", [])
            for off, ln, kind, _, _ in s0:
                buckets["appFw.so:lm"].append((d, off, ln, 1 if kind != 0 else 0))
        if ds:
            buckets.setdefault("appFw.so:ld", [])
            for off, ln, kind, _, _ in ds:
                buckets["appFw.so:ld"].append((d, off, ln, 1 if kind != 0 else 0))
        for va, _, _, _ in ptrs:
            pb_ptrs.append((d, va, 8, 1))
        for va, _, _, _ in clab_ptrs:
            pb_ptrs.append((d, va, 8, 1))
        for t in trees:
            tk = (t[0], t[1])
            if tk in pb_trees_seen:
                print(f"  PB_TREE COLLISION: {d} vs {pb_trees_seen[tk]} on {tk}")
                perrs += 1
            pb_trees_seen[tk] = d

    # Check pb_ptr writes against each other and against all appFw.so:ld entries (excluding expected reloc itself!)
    if pb_ptrs:
        for i in range(len(pb_ptrs)):
            d1, o1, l1, _ = pb_ptrs[i]
            for j in range(i + 1, len(pb_ptrs)):
                d2, o2, l2, _ = pb_ptrs[j]
                if o1 < o2 + l2 and o2 < o1 + l1:
                    print(f"  PB_PTR COLLISION: {d1} 0x{o1:x} vs {d2} 0x{o2:x}")
                    perrs += 1
        for dp, op, lp, _ in pb_ptrs:
            for d2, o2, l2, k2 in buckets.get("appFw.so:ld", []):
                if op < o2 + l2 and o2 < op + lp:
                    print(f"  PB_PTR vs LD COLLISION: {dp} 0x{op:x} vs {d2} [0x{o2:x}..0x{o2+l2:x}) k={k2}")
                    perrs += 1

    for bkey in sorted(buckets):
        perrs += check_spans(bkey, buckets[bkey])
        if ":" in bkey:
            lib_name, sec_name = bkey.split(":", 1)
            rerrs = check_rela_overlaps(lib_name, sec_name, buckets[bkey])
            if rerrs:
                perrs += rerrs
            else:
                print(f"  [{bkey:20s}] .rela.dyn ASLR relocation check -> 0 overlaps")

    # Runtime Level 37 cpapp DMA regions vs Level 16 writes (errors) / guards (Put-Back prerequisites)
    cp_set = set(cp_list)
    rt = [
        (d, o, l)
        for d in pb_list
        for o, l in RUNTIME_CP_DMA.get(d, [])
        if SENTINEL_GUARDED_CP_DMA.get((d, o)) in (None, *cp_set)
    ]
    rt_errs, rt_pre = 0, 0
    for i in range(len(rt)):
        d1, o1, l1 = rt[i]
        for j in range(i + 1, len(rt)):
            d2, o2, l2 = rt[j]
            if d1 != d2 and o1 < o2 + l2 and o2 < o1 + l1:
                print(f"  RUNTIME DMA COLLISION: {d1} [0x{o1:x}..0x{o1+l1:x}) vs {d2} [0x{o2:x}..0x{o2+l2:x})")
                rt_errs += 1
        for d2, o2, l2, k2 in buckets.get("cpapp-b.bin", []):
            if o1 < o2 + l2 and o2 < o1 + l1:
                if k2 == 1 and (d1, d2, o2, l2) not in SHARED_CP_CONTROL_INIT:
                    print(f"  RUNTIME DMA vs L16 WRITE: {d1} [0x{o1:x}..0x{o1+l1:x}) vs {d2} [0x{o2:x}..0x{o2+l2:x})")
                    rt_errs += 1
                else:
                    rt_pre += 1
    print(f"  [runtime cpapp DMA   ] {len(rt):3d} regions -> {rt_errs} conflicts, {rt_pre} L16-guard Put-Back prerequisites (menu default before re-apply)")
    perrs += rt_errs

    # Runtime libmpr.so .bss tail slots (OG_MODE_REG_LM 0x459f00, PB_BRIDGE 0x459f10, reopen state 0x459f20..0x459f2c incl. reopen_open_pending @ 0x459f28)
    rt_lm = [(d, o, l) for d in mp_list for o, l in RUNTIME_LIBMPR_BSS.get(d, [])]
    lm_rt_errs = 0
    for i in range(len(rt_lm)):
        d1, o1, l1 = rt_lm[i]
        for j in range(i + 1, len(rt_lm)):
            d2, o2, l2 = rt_lm[j]
            if o1 < o2 + l2 and o2 < o1 + l1:
                print(f"  RUNTIME LIBMPR BSS COLLISION: {d1} [0x{o1:x}..0x{o1+l1:x}) vs {d2} [0x{o2:x}..0x{o2+l2:x})")
                lm_rt_errs += 1
        for sec_k in ("libmpr.so:lm", "libmpr.so:ld"):
            for d2, o2, l2, _ in buckets.get(sec_k, []):
                if o1 < o2 + l2 and o2 < o1 + l1:
                    print(f"  RUNTIME LIBMPR BSS vs {sec_k}: {d1} [0x{o1:x}..0x{o1+l1:x}) vs {d2} [0x{o2:x}..0x{o2+l2:x})")
                    lm_rt_errs += 1
    if rt_lm:
        lm_rt_errs += check_rela_overlaps("libmpr.so", "bss_tail", [(d, o, l, 1) for d, o, l in rt_lm])
        print(f"  [runtime libmpr .bss ] {len(rt_lm):3d} slots -> {lm_rt_errs} conflicts (0 .rela.dyn overlaps)")
    perrs += lm_rt_errs

    print(f"  [pb_ptr/tree ({len(pb_list)} L37)] {len(pb_ptrs):3d} ptrs, {len(pb_trees_seen):2d} tree keys -> {perrs} profile conflicts")
    grand_errs += perrs

if grand_errs:
    raise SystemExit(f"AUDIT FAILED with {grand_errs} total errors!")
print(f"\nALL {len(PROFILES)} MODE PROFILES ({len(all_mp)} MP + {len(all_cp)} CP + {len(all_pb)} L37 PB modules; {len(all_pb_headers)} expected_pb_*.h PIC-ptr clean) PASSED: 100% REAL-FIRMWARE STOCK MATCH, 0 UNRELOCATED PIC PTRS, 0 COLLISIONS, 0 GUARD CLASHES, AND 0 .RELA.DYN OVERLAPS!")
