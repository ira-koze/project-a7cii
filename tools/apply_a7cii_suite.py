"""All-in-one RAM-only launcher for Sony a7C II (ILCE-7CM2, Ver. 2.01) — Wave 51 (`v51.0`) "NATIVE SONY VERTICAL INTEGRATION (CINEMA LAB G03 PRO LAB 13/18 + 48 ICONS, AF SPOT ZERO-CRASH AUTO-SPOT, RS LAB AUTO-ACTIVE SS, TOUCH-DRAG SPLIT LUT, LEICA STEP CROP, CINEMA LINE PRE-REC) + 422-PIN SUITE" Flagship Suite.

Applies in ONE single USB session (no unplugging between steps; default --mode multi, 72 steps; Flagship --mode multi --lab-ff60p-2f / --pal, 73 steps; Full Flagship + --imola-master --bt-mic, 76 steps; Unified All-FPS OG --mode menus-only --lab-allfps, 67 steps; 6K 30p CinemaScope --mode menus-only --lab-6k30p-scope, 68 steps; True 240p/200p S&Q --mode menus-only --lab-sq240p, 66 steps):
  1-5.  Wave 15.1 Unified 6-Mode Open Gate (--mode multi, default):
        - Live MENU > Shooting > Image Quality/Rec > Open Gate (Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1)
        - Preserves stock 4K 50p/60p (3840x2160) & 1080p HD recording parity across all 6 Open Gate modes
        - Frees cpapp RX cave 0x00c2f5c0..0x00c2fc3f so silicon-proven Gate 1 FF 4K 60p or Opt-In Gate 2D stack cleanly on top
        - Also supports --mode 4k, 5.7k, 6.9k, 6.1k, 6.5k, 5.7k-4x3, menus-only, shutter-only + Rear screen 3:2
        - Keeps stock NonRealTimeMeta XML intact so in-camera playback AND Gyroflow ILCE-7CM2 detection work 100%
  6-10. Complete All-OG + 5.7K/6.9K/2.40:1 In-Camera Playback Stack (Wave 19):
        - play2560_c2_v2 + avdec_og_c2_v2 + avcam_aspect_compat_c2_v1 (L19/20 VIPT av-cam.bin aspect compat for 1280/1600/2400/2560/2880/3840/4608)
        - play57proxy_c2_v2 + play_cinema_compat_c2_v1 (L19/20 libmpr.so PROF 24.000p/Pro-Bitrate/5.7K/6.9K + ConvVideoParamToQualityLevel + >256KB moov box-aware proxy & 2.40:1 aspect preservation)
  11.   Universal OLED EVF + Rear LCD + HDMI Anamorphic De-Squeeze & Coherent Aspect Engine (evffill_c2_v1 + dsqmenu_c2_v2)
  11b.  Sony Native Focus Map Full-Frame 45/45 Open Gate Fix (focusmap_og_c2_v1; --no-focusmap-og)
  11c.  Full Open Gate 3:2 & CinemaScope 2.4:1 Shooting Markers & Free Grid Lines 1..4 (markers_og_c2_v1; --no-markers-og)
  12.   Live In-Camera 6-Mode Open Gate Switcher (og_menu[_pal]_c2_v1)
  13-23. Wave 19 Shutter Angle v22 (F-01 zero-busy async fix), FX3 Pack v3, Big6 Home v2, Dual-CPU True Cine EI v4, Main Control Cinema UX v2,
         14 Non-Licensed Sleepers, 3rd-Party Battery % Fix, Big6 Pro UX, Cinema Pro Gems, Frontier Cinema Pack
  24.   Wave 19 Zero-Lag 60fps Hardware 3D-MLUT v2 (mlut_ram_c2_v1; --no-mlut-ram):
        - 5 zero-USB instant procedural 20x20x20 IPSX hardware 3D MLUTs (EL Zone S-Log3, ARRI False Color, Kodak 2383 D65, Clean Cine 709, Tri-X B&W)
        - + 16-slot volatile mmap pool (0 /usr/data/lut NAND writes) + read-only SD import + Custom Key 1-press cycle + single-shot USB loader (push_mlut_cube.py)
  25.   Wave 19 1:1 Standby Focus Magnifier Punch-In + Universal Closed-Loop A<->B Focus Rack (focus_rack_c2_v1; --no-focus-rack):
        - Apple/ARRI LiveView lv_armed HUD, Dekker SEQ_CST worker CAS, live punch_active sync, 0ms AF-C/AF-S pre-flight, |A-B|<8 guard, 0 Playback>Image Jump leak
  26.   Wave 15.2 Master 23-Grid Composition Atlas, Dual-Aspect Cinema Frame Guides & NEON Matte (frame_guides_c2_v1 v2; --no-frame-guides)
  27.   Wave 19 11-Mode Zero-Ghosting ARM64 NEON Cinema Scopes OSD v3 (scope_osd_c2_v1; --no-scopes):
        - Pinned e_avail=0x50 peer discovery + EVF 1024x768 margin_b=80 (0px HUD collision) + EL Zone S-Log3 & 650nm Astro Night Red
  28-29. Wave 19d XPAN 65:24 & 2.35:1 Pano Crop (DT_SONAME=libJit.so) + HUD Polish & Cinema Telemetry Pro Compositor (xpan_cp_c2_v1 + xpan_stills_c2_v1; --no-xpan):
        - Ver. 2.01 DISP=NO_INFO (sid=9/10/11 + PRM_disp), PAR-exact Anamorphic 1.33x/1.6x, seqlock Q16 ghost, Ver. 2.01 unit-scaled Optics/DoF (0.1mm focal, f*100 iris, rational cine_iris) + Thermal/Battery Pro strip, 0px Focus Rack/Toast collisions
  30.   Wave 19 Live Custom Film Rolls (film_rolls_c2_v1; --no-film-rolls): guarded CP live-cache invalidation + paired flg=0 PID 0x40f3 + deferred prop queue flush (live Movie & CL preview!)
  31.   Wave 19 Accelerated 9-Mode Stills Film FX (stills_fx_c2_v1; --no-stills-fx): -O2 hot TU + 16-bit NEON Loeffler IDCT/FDCT + 3-core affinity + reusable stage pool + seqlock 64x48 ghost (3,296 B L37 headroom)
  32.   Wave 19 Live FF 4K 60p Switcher (ff60p_menu_c2_v1; 0 Setup>USB leaks) + Silicon-Proven Gate 1 FF 4K 60p default (ff60p_base_c2_v1)
  33-34. Dedicated "Cinema Lab" Top-Level Hub (cinema_lab_c2_v1 L19 + cinema_lab_label_c2_v1 L37; --no-cinema-lab)
  35.   Wave 15 Fuji/Leica/Kodak Film Recipes (film_recipes_c2_v1; --no-film-recipes)
  [Opt-in --highfps-scope] Mode A S35 4K 2.4:1 (3840x1600) @ 50p/60p (highfps_scope_cp_c2_v1 + highfps_scope_file_c2_v1 + 1600p playback; --mode menus-only)
  [Opt-in --pro-bitrate] High-Bitrate 4K Cinema Encoder (bitrate_4k_pro_c2_v1; --mode 4k & menus-only ONLY)
  [Opt-in --hevc25 / --hevc30] 10-bit 4:2:2 HEVC on XAVC S 4K 25p (PAL) or 30p (NTSC)
  [Opt-in --precap --no-sleepers] Experimental Pre-Capture (TIMESHIFT) RAM Unlock (Stills + e-shutter R&D only)
  [Opt-in Lab R&D --lab-scope120p] Wave 22 Non-Licensed 100.00% FF 2x2-Binned 2.40:1 CinemaScope @ 119.88p/100p (scope120p_cp_c2_v1 + scope120p_file_c2_v1: upgrades ONLY stock FREE XAVC S HD 120p/100p -> 3504x1460 8L V-ROI -> 4336x1806 1:1 LRC -> 3840x1600 AVC L6.0, T_ro=7.94ms, 0 LICENSE_TYPE_4K120P; requires --mode menus-only)
  [Opt-in Lab R&D --lab-ff60p-2f] Wave 19e Native-0x0821 8-Lane Dual-Core Gate 2F FF 4K 60p (ff60p_2f_8lane_c2_v1: 8-lane MODE_SEL=0x08 r0111=0/r0652=3/r07d9=0 + live same-mode 0x0821->0x0821 WriteSpi+SLVS-EC toggle inside MainTick + Stock 0x0821 4336x2438 LRC, default-OFF until toggled ON in Cinema Lab)
  [Opt-in Lab R&D --lab-ff60p-2e] Wave 19d Native-0x0821 Dual-Core Gate 2E v2 FF 4K 60p (ff60p_2e_v2_c2_v1: 6-lane 0x5002 SPI; superseded by --lab-ff60p-2f)
  [DEPRECATED --lab-ff60p-2d / --lab-ff60p-2d-4336] Legacy Gate 2D-Fixed (superseded by --lab-ff60p-2e; halts on Dual-Core 0x0820 Cinema Lab exit)
  [Opt-in Lab R&D --lab-ff60p-baseline] Gate 1 Control Baseline (default on --mode multi: 0x0820 -> 100% stock 12-bit 0x0b20, 9.48ms/10.18ms)
  [Opt-in Lab R&D --lab-ff60p / --lab-ff60p-og32] Gate 2B Mode C Uncropped Full-Frame 3.5K->4K 60p/50p (16:9 / 3:2 OG)
  [Opt-in Lab R&D --pal --lab-pal50-ff] Gate 3 Mode B PAL 50p 95%-FF 2.4:1 (7008x2784 -> 3840x1600, 12-bit, 19.46 ms)

100% volatile RAM-only (0 NVRAM writes, 0 NAND writes, 0 paid Sony license bypasses). Battery pull (10-15s) returns camera to 100% stock.
USB re-apply / Put-Back prerequisite: in Stills mode set Open Gate = 4K 3:2, FF 4K 60p = Off, De-Squeeze = Off, Film Roll = Stock Sony,
Film Recipes = Off, Pano Crop = Off, Frame Guides = Off, and Stills Film FX = Off (or battery-pull 10-15s first).
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import sys
import tempfile
from pathlib import Path


def _repo_root() -> Path:
    here = Path(__file__).resolve().parent
    return here.parent if here.name == "tools" else here


def _resolve_mod_root() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).expanduser().resolve()
    here = Path(__file__).resolve().parent
    repo = _repo_root()
    for cand in (repo, here, repo.parent, here.parent, here.parent.parent, Path.cwd().resolve()):
        if (cand / "a7cii-open-gate-kit-v1").is_dir() or (cand / "a7cii-open-gate-test").is_dir():
            return cand
    return repo


def _ct6_dir(root: Path) -> Path:
    return root / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"


def _is_valid_upstream(root: Path) -> bool:
    ct6 = _ct6_dir(root)
    return (
        (ct6 / "one_session.py").is_file()
        and (ct6 / "c2_level_run.py").is_file()
        and (ct6 / "open_gate_apply_c2.py").is_file()
    )


def _resolve_upstream_root(mod_root: Path) -> Path:
    env_up = os.environ.get("A7CII_UPSTREAM_DIR")
    if env_up:
        return Path(env_up).expanduser().resolve()
    repo = _repo_root()
    candidates = [
        repo / "a7cii-open-gate-test",
        repo / "tools" / "a7cii-open-gate-test",
        mod_root / "a7cii-open-gate-kit-v1",
        mod_root / "a7cii-open-gate-test",
        repo.parent / "a7cii-open-gate-kit-v1",
        repo.parent / "a7cii-open-gate-test",
        Path.cwd().resolve() / "a7cii-open-gate-test",
    ]
    for cand in candidates:
        if _is_valid_upstream(cand):
            return cand.resolve()
    for cand in candidates:
        if cand.is_dir():
            return cand.resolve()
    return (repo / "a7cii-open-gate-test").resolve()


MOD_ROOT = _resolve_mod_root()
UPSTREAM_ROOT = _resolve_upstream_root(MOD_ROOT)
KIT_CT6 = _ct6_dir(UPSTREAM_ROOT)
KIT_C2 = KIT_CT6 / "helper_c2"
_LEGACY_TEST_C2 = _ct6_dir(MOD_ROOT / "a7cii-open-gate-test") / "helper_c2"
TEST_C2 = _LEGACY_TEST_C2 if _LEGACY_TEST_C2.is_dir() else KIT_C2

CUSTOM_PINS = {
    (16, "outsz2560_safe_c2_v3"):      "71fe34d10d204b1c1ae71c89b0b110d7b8f5b226dc1ce0607c03d161aa6cb92b",
    (17, "outsz2560_safe_c2_v3"):      "0a0a837bd85f3860dfecb65795624ad15a85cd6425f45bb3dac3d3e80d39726f",
    (16, "outsz2560_safe_pal_c2_v3"):  "a2de46819140cf5cbbfbd96ed60651ed4b631cd197b1534e9e8b5c3c0d687c8a",
    (17, "outsz2560_safe_pal_c2_v3"):  "311154b5c1c4c1a612cbbe7ebc4cd61f8cf9eb941b640a22419394190cd25b63",
    (19, "ogfile2560_safe_c2_v3"):     "c8a09ba4c1fce1da9364228823555aab1f9cceab2cd1693df3af89aecc49d4e7",
    (20, "ogfile2560_safe_c2_v3"):     "baddb98791363f65e13cf4b21fd843bcd2cb295e2ebc56b256611dbf14fc68a8",
    (19, "ogfile2560_safe_pal_c2_v3"): "a20ea3843a095b051d93d9e448efa34d57c52534d81434d94038139279fb3784",
    (20, "ogfile2560_safe_pal_c2_v3"): "47559bd62d56a910d8088a9d4a7bc51417941352fe2d8e050e452a8e0a82e612",
    # Wave 12 Track 3 (#233): 6-way chk_h6 {2160,2560,1600,3840,2400,2880} + L6.0 HEVC + Mp4Valid_4K aspect + per-clip 0x459f10 PB aspect bridge
    (19, "play2560_c2_v2"):            "e3a3995d9a130270f4f78016e32322f7da3e33584592de3abfeddd5453c24b9f",
    (20, "play2560_c2_v2"):            "f66b19a48417bf1b47400e77e0c55fcc10a3c1426107cc6a5b4100cefdd0fd65",
    # Wave 13 Track 3 (#249): av-cam.bin 0x0fd8c8/0x0fd9c4 90-vsync 1.5s underflow grace window via kernel-text-safe VIPT readcheck_avdec_og_v2.c
    (19, "avdec_og_c2_v2"):            "c9af9809a14db6b824a3451f92d6c1e72bdb3bd8b80f4fa9a414ff7703a1c74f",
    (20, "avdec_og_c2_v2"):            "00ac91fde7f822a19ffe1c80e8f8e41fb605bdebc46083167756a16d0e04b10d",
    # Wave 19 (#352): av-cam.bin imola_dec_state::get_aspect_ratio (L19/20 VIPT) + libmpr.so PROF/QualityLevel/>256KB moov proxy & 2.40:1 aspect compat
    (19, "avcam_aspect_compat_c2_v1"): "1c009f9ede734a3c134cd24e24f2f946f225846ff068d9585d53cbca1b3e7c2e",
    (20, "avcam_aspect_compat_c2_v1"): "42beef666d8923d81979a0c941cc3f072f7444ff7636e11b9700ca8f8c146c7a",
    (19, "play_cinema_compat_c2_v1"):  "e05985d323b75f82ac687121c89e4bb97e66ce12525e836f52ff8ad5b301f63e",
    (20, "play_cinema_compat_c2_v1"):  "7a4fcccb2f5d8615b608a32ca494d5e0dade80ef39450abeccc3bed9804d658b",
    # Wave 19b: Hardened Read-Only Screen Grabber L31 (VM_IO direct_vmio fallback + exact CT6 trailer + USB sysmode=4 PRC probe)
    (31, "screen_grab_c2_v1"):         "a8e3a9918270a0b6f4bc28c53e4f0260f0cab4d37e4aa41ba90900de848d5c1e",
    # Wave 14.1 (#278): Cave 2 0x09be00..0x09c090 cross-codec open_fmt/reopen_flag/reopen_open_pending (+0x459f28) + Hook #23 RecvCallbackDecOpenComplete (0x103740) + state-8 INTERNAL_PAUSE EOF reopen fix + 0x10c9a8 720p 24.00p sp=0x34->0x11 fix + zero-wedge No-Proxy recovery
    (19, "play57proxy_c2_v2"):         "5b869e7676550cdc01a218e5c966612c4778f453bd3ca33966effc278631c8b6",
    (20, "play57proxy_c2_v2"):         "7187eb7d09424d5152b9ef1d4574c9405b79ec6a14dd2d384b4ac091eeca17c3",
    (16, "og57cp_safe_c2_v2"):           "f3958b027071476e9588fc1c4a4fca956d2eff91688ff201f78e2439b8a62c8e",
    (17, "og57cp_safe_c2_v2"):           "c9bc68b34449782a85542a4cf82a47d20772e6060faf5891bb9be9c4e0f8c834",
    (16, "og57cp_safe_pal_c2_v2"):       "b700c7853d68ab66c7589da1669969c47f745325e001d10e780b7044c7ac709c",
    (17, "og57cp_safe_pal_c2_v2"):       "51a917f9943dc8dd3e54ad2c3001ebccef9be62357edf99b457b6839a710f92d",
    (16, "ogan69cp_safe_c2_v2"):         "8b9823055144fbd386772b9fdc8706e714e022c44a7a61111c871012fbcb296b",
    (17, "ogan69cp_safe_c2_v2"):         "c663e9b102f246dc5347efe306a4467c3b9466d93d45d4163bd534d2a777befc",
    (16, "ogan69cp_safe_pal_c2_v2"):     "b28caef628cb5e7cd9015513fa9c68ca5c739f37826065826f1dc4f992464318",
    (17, "ogan69cp_safe_pal_c2_v2"):     "be422001f809fa38d01e1f6b2f2da2b91d25203a385ce62aa201cb01c5241ceb",
    (19, "ogfile57_safe_c2_v2"):         "8faa1c62b8f2a9d116347aa7e823cf4a5c309deae9f36c910b9f137224e01440",
    (20, "ogfile57_safe_c2_v2"):         "2ffba8b891418eeb8986787f8f9d44d6763e75d0d01807d96cc7903ecc967ad1",
    (19, "ogfile57_safe_pal_c2_v2"):     "b1e70cf45cc4868adce0ace6d002fc024fb2b2c7e9b6237dc3eb1d9d9435025d",
    (20, "ogfile57_safe_pal_c2_v2"):     "86dd345f4bd2e6b8c28e725278d008a4e59c6aa3c2976348850e23ed41866aa5",
    (19, "ogfile69_safe_c2_v2"):         "3fe746f57efde63af845cc5b2529b7b187ec7ea71239409af7458f11c9c8dc5d",
    (20, "ogfile69_safe_c2_v2"):         "0ba99c8ccb375b0dd2d520c20e24834e90bdda4e670ac3bb8c23d008429e04b6",
    (19, "ogfile69_safe_pal_c2_v2"):     "76acd39524624d7bb8b03d66e01b7a48d6fa3e83423ee8cb5463932bb7571439",
    (20, "ogfile69_safe_pal_c2_v2"):     "30626e94d2d4c9339f24be260c1d7854266829183cdb5e1d6973df12158d6da2",
    (19, "ogfile57_proxy_c2_v5"):        "c4288dfbc8fd41ac6e55777a937825b0f8132dd2474f578193567f6157303a3c",
    (20, "ogfile57_proxy_c2_v5"):        "9ade51c4465bb523bcbd1ac8673d42f2628126833fbc91e5e5a2fb7307fa0ecd",
    (19, "ogfile69_proxy_c2_v5"):        "f4adcea18a4ebc0c8661611802de95863bfefa49e684e47e93485ffd2adcc5e0",
    (20, "ogfile69_proxy_c2_v5"):        "815fed762dbb003a3df16338e1fe8923199614759f90ec0a1d169c8c046c7549",
    (19, "ogfile6144x4096_proxy_c2_v1"): "258d1e09ae7d9bf8cdaa626b952551d641cd1e038fe98cade5560eddd958af2a",
    (20, "ogfile6144x4096_proxy_c2_v1"): "3074ee17d5aa7b5dca3281715720bb1002fbfe76046e7c99f719230c3360af39",
    (19, "ogfile6528x4288_proxy_c2_v1"): "1b990bb33e631f5cf4cf962efc3108ee87bb20a32635f947b91af355ce2fdc76",
    (20, "ogfile6528x4288_proxy_c2_v1"): "97c4538648984add5fc9cad5e936b41c5e9c7b3b304e8c7ef53e42effea13871",
    (19, "ogfile5760x4224_proxy_c2_v1"): "07c00b06f4d48f02197568531b61c669995444fa63d528a6e82e43db937407e3",
    (20, "ogfile5760x4224_proxy_c2_v1"): "46993b2ec428dc02c5c118df5a1f8cd36d3d6b221eb2e969e6b1e0d27b89494f",
    # Wave 19 (#344 F-01): Shutter Angle v22 — zero-busy async exit convergence (pending_exit_ang @ appFw+0x804a37c, 0 flush_busy drives, 24,525/24,525 chaos PASS)
    (19, "shutter_dial_c2_v22"):         "26dfcdd6f7bab24c8def0e3f1939c464664cd5515fca9dffb5cf44965db64aca",
    (20, "shutter_dial_c2_v22"):         "094ab8ecd11d86f8753fe0d153a95bf883e7904ae18a1bbc64108a61f912bd5a",
    (19, "fx3_pack_c2_v3"):              "15e7ba227ce412ecd9e86072115022d33188e071f1d508450d3e974797dd3a72",
    (20, "fx3_pack_c2_v3"):              "7cbdc781c2d343e1f27212479c5a5042000633d9cf5e2cd5b799e5422556371e",
    # Wave 25 Track D [P3-02]: Big6 Home v2 (strictly gates big6_clr_home_state on Movie/Stills sm == 2 || sm == 3)
    (19, "big6_home_c2_v2"):             "dac1fab28a8d5579eb6ea354953f2be65b5f4b7231f7581a8c57f001426d308f",
    (20, "big6_home_c2_v2"):             "7894f6fe7f4b51a0419a4f11a97cd76ac8871f52721b2bee0391d6be81bbe424",
    (16, "cineei_cp_c2_v1"):             "8b40802dbc8b35b7abc2123843260f5bd45ed4ee06936ba6f2e6ab5e876958f6",
    (17, "cineei_cp_c2_v1"):             "cfd6ef66970321342e4a7eab14cf8b1b02f7a061037521680637e7473519ee9d",
    # Wave 25 Track D [P3-01]: Cine EI v4 (preserves full Focus Peaking at clean Low Base ISO 800 / ei_idx <= 7u)
    (19, "cineei_ui_c2_v4"):             "cd86c83e720c39ef841d0e6ea1ae7e530681bdf002d7965ea97be19a70c89a55",
    (20, "cineei_ui_c2_v4"):             "f3f3ee420c548bfe65afe609ac3b5fd4dff16557d253e22b029e40f49f44c648",
    (19, "main_control_c2_v2"):          "610f432d189b557a9fc124f928b9be52473320b7adff7105ebb2f58f0c9e358b",
    (20, "main_control_c2_v2"):          "038b33f7d0a3158e0fed5f958a0344679baee2cbc9b6bd177aba433ef131042c",
    (19, "sleeper_pack_c2_v1"):          "500a35329a5ebf1383f766be5b4034eace76888bbdfb968b772de9b86e05e431",
    (20, "sleeper_pack_c2_v1"):          "b64dd45e7742755dfbce4ed24ac24f7ea1200c00fb19814fe0cfe360381cde50",
    (19, "battery_ui_c2_v1"):            "48294d631396f4dab09ca90656a3d9f79ee0af9d38390eb08bf0cca32b333f12",
    (20, "battery_ui_c2_v1"):            "75dc39f4a7588f609ea6232c6c3b0978c6dce8ef3eafd1ba35aec0ab6b864f42",
    # Wave 45.3 (Discussion #22): Electronic Shutter & Silent Mode in AUTO / iAUTO (0 RX, 0 CP, 0 NVRAM, L18+L19+L20)
    (18, "auto_eshutter_c2_v1"):         "2f9060f7fbe336b5fa050298eedfa187c9f4f4266f95d36263a61d18fcde83a0",
    (19, "auto_eshutter_c2_v1"):         "eeb078e1f26883b76aa3d7cdbd28eaa1e7fdc0d61015ddf2cf8c3bb3ed34a4ad",
    (20, "auto_eshutter_c2_v1"):         "ce1dde6bfc86370464e04508cd64bba4cdbe35eca4937833657cfb0af3dba9c8",
    # Wave 48: Big6 Pro UX + FX5 Amber/Gold Theme + 1-button HOME CK + Swipe-Up dismiss (L18+L19+L20)
    (18, "big6_pro_c2_v1"):              "421bbb903ee8e2e656b985c6ec73b245880820edf3ef2b60fc61c63cbbf23eca",
    (19, "big6_pro_c2_v1"):              "5c627b6c5cc6b50ade2504d810a37aaa3a519334045aa426c35ec6cb958ec559",
    (20, "big6_pro_c2_v1"):              "41d7c2bd50e055742574f0c4d2c6065bbde73fdd9153af2591f475d9cfdf5320",
    (19, "cinema_pro_pack_c2_v1"):       "2681bc251d1de7d406d7aeaec902fb6cad332a5ddc0d940f4550b529fc2a77e1",
    (20, "cinema_pro_pack_c2_v1"):       "d22c2c718d8e20c2216ed64416239b0af878aff80ba23f523850cfa2b96fd403",
    (19, "frontier_cinema_c2_v1"):       "4a379859649308bd0e0786d1714dd5e56b51c96f18fb96f482982a114b8a8ac4",
    (20, "frontier_cinema_c2_v1"):       "36f0651f0276da7393c2b0e7654739880f3a48cb9b635d0eb732f6fc56c1f51d",
    # Wave 29 Zero-Leak (#585): 13-Mode Cinema Scopes OSD (dead-owner 0x5AB4B08 rows, 0 File Format leaks, Auto-ETTR + EL Zone + Astro Red + EVF margin_b=80)
    (36, "scope_osd_c2_v1"):             "f89f956882ee644c2575aab445061024c752e6b062952e48b0cc3ead8dfeabfe",
    (37, "scope_osd_c2_v1"):             "923cceddd48e9def73c3b972809a40b6d10227c392a895e8a8376ebb7cf0763f",
    (38, "scope_osd_c2_v1"):             "62f2f5d43b6e8106ffdd3e102d6c684f79a1a555b0e3d7d9d8449ca59eb01133",
    # Wave 39 Cinema Craft (#315/#319): Master 23-Grid Composition Atlas + Precision Cinema Ticks + 4px Center Cross + REC Safe Guards (Leaf 3 0x166/0x05a86b50: 23 native exclusive rows 1188..1210, 0x02160094/95 CK)
    (36, "frame_guides_c2_v1"):          "11db73245df958bf50a8257bb113daf6d93d8f0c60da65580b9a32d6bb7ed807",
    (37, "frame_guides_c2_v1"):          "e2eeef1e19845c161cfe58c67d0620bd5e8d2bcaa5c00383146a77c99dede45b",
    (38, "frame_guides_c2_v1"):          "aab48b9d849f8e0afc2112191857325dbbde29f46a098ea93ed0d0e3c2e97ff7",
    (19, "bitrate_4k_pro_c2_v1"):        "5669937106df0325c4ed9c36f779a282950dd0f1deca4adf5d2b615c2433724b",
    (20, "bitrate_4k_pro_c2_v1"):        "24380801addf748ee27d35931e0e363b97304cd560fca6c36ba90bdbbb4c3a4e",
    # Wave 12 Track 3 (#233): 6-Mode Live Open Gate + mode-independent 5.7K/6.9K MP4 parser + 0 runtime .text Line B writes
    (16, "og_multi_cp_c2_v1"):           "a3b460b56c35c4ae60bbbc1fd1a57cb6747337a1a6722bc747b89d7a992e5d35",
    (17, "og_multi_cp_c2_v1"):           "f55ac2c7ee569e0ecdba8bb6bf66d004cb39266aa73e6e80dd5be2df0ed06a65",
    (16, "og_multi_cp_pal_c2_v1"):       "50966b06333213127413ba62ebf9e0c260f6f8c09350d9618b24a21d1841e7b9",
    (17, "og_multi_cp_pal_c2_v1"):       "11ba0db4a367e1252f4e23e4e53a65665662ba7e0dd918b62d93955cea0b6542",
    (19, "og_multi_file_c2_v1"):         "de149a1e2ef9eb697cc75a117b8840f0bd83d2b2be48785839f41b74fe4adf48",
    (20, "og_multi_file_c2_v1"):         "925493df4ed83c226e833134b750aa2f732f88206a389531fd0309935965650e",
    (19, "og_multi_file_pal_c2_v1"):     "a45ecdf9b9cc48e6ccdc9bf0e160f589eb222bcb9859aeb97b872fd659c14c57",
    (20, "og_multi_file_pal_c2_v1"):     "d9c7e6ca0facd847e2bad42c6db7fee756594c9ebbf712af80a9f6378a76280f",
    # Wave 42.0 (#393): Live 6-Mode Open Gate Switcher — 4K 3:2 HEVC PredMode=1 MultiBuf fix (+4.25 MiB in DMM 0x0477), XAVC S-I/APS-C guards, seamless Movie reload + NATV/L38 teardown
    (36, "og_menu_c2_v1"):               "6d5215768ad767e5974383f4855773bf5fd3cd6bf1a667e524380e2ac9e0dcd1",
    (37, "og_menu_c2_v1"):               "71352857348a92908750ac3acf9e36039f5ef91713ccd165188c763e4236d711",
    (38, "og_menu_c2_v1"):               "1fe2ee486950395eda5eba321a863221c7852910a749ced2765fd5b2d86ca377",
    (36, "og_menu_pal_c2_v1"):           "cade51a2d2ae65df6f09092ea0ef647c65b0ff317293410cbaaffeebb5fbe7f6",
    (37, "og_menu_pal_c2_v1"):           "b7556cf0b86d171a84569bfd7d900d5f0836bd7fbdf64acb9cddff23a39b4dc3",
    (38, "og_menu_pal_c2_v1"):           "019b71defe22bd57f3807cb82f189c0a67bb7c26acfb06b106b66a7010b0bc71",
    # Wave 25 Track D [P2-01]: Universal EVF/LCD/HDMI De-Squeeze v2 (Playback toggle, cached preflight halving swipe DMAs 6->3, 5x15ms retry, UXMB toast)
    (16, "evffill_c2_v1"):               "f8b23af33c222df06f9b7140121e0dc4bda540b316b8d749974a40a0417ed2ef",
    (17, "evffill_c2_v1"):               "294760551110b46241f18b0ddcca6dd438fb0733eb7252da2d573d41c6f9d7c8",
    (36, "dsqmenu_c2_v2"):               "aad84a92e94655b444cf2d31b4079d48423e33f9640307fca38149e9a07e167d",
    (37, "dsqmenu_c2_v2"):               "8331342e2ed82e7df20ab2ecb1b7eb36d66c4036eee0770349ba11de881c483d",
    (38, "dsqmenu_c2_v2"):               "b86ac736d0af14875511b42882ff2eddfcac615e9b8dbdca46dbe73798151a96",
    # Wave 13 Track 2 (#245): Standalone 1-word cpapp-b.bin Focus Map Open Gate Fix (0x00a45344: bls -> b #0xa45370, full 45/45 coverage, 0 OOB)
    (16, "focusmap_og_c2_v1"):           "bd71223a3cb720a6d846dac2e6b34d3b6b26606fab3a9190f6f9013dfecd58d8",
    (17, "focusmap_og_c2_v1"):           "6912cf7e8e17809a81919c64858858b1a6dbd73cf710bffa28ac60650972bfeb",
    # Wave 14 (#261): Full Open Gate 3:2 & CinemaScope 2.4:1 Sony Shooting Markers, Aspect Markers, Safety Zone, Guideframe, Center Marker, red REC border & free Grid Lines 1..4 ONLY (0 paid licenses, L19/20 appFw.so RX cave)
    (19, "markers_og_c2_v1"):            "b86802e81fbfad827cbfa872e1919c603d25bcb69094b7f832232604c0fadc24",
    (20, "markers_og_c2_v1"):            "ceec53ba26555d69c243d466978db060c0ff6a44c1034b3639adb4cb9915732c",
    # Wave 25 Track D [P2-04]: Live Custom Film Rolls (6-slot auto_saved_cl restore across real Ver. 2.01 CL IDs VV2/FL/IN/SH/FL2/FL3 + CP live-cache invalidation + PID 0x40f3)
    (36, "film_rolls_c2_v1"):            "080cb0eafae1fdbb406184af12a514c30eb9461f90e37dc0daf8622a21e53909",
    (37, "film_rolls_c2_v1"):            "9df2ccbbbaf5dec1a367d583aa4a5a70b3f12fe53e217f3bac2894cb2682ca9f",
    (38, "film_rolls_c2_v1"):            "9eee81d24394d321e1b3502f4a16d5eed22103c5dfa28928cff080d7ed30c04d",
    # Wave 39 Cinema Craft (#315/#319): XPAN CP (untouched!) + 9-Ratio Custom Crop + Leica M11 Upright XMP + Unified UTF-8 Middot Typography & L37 Shrink (65,048 B) + HUD Compositor (UXMB@+0x38 preserved)
    (16, "xpan_cp_c2_v1"):               "37cdd18c743b9ff37fcdb590728a04d8839c0c884ad648c6b8d23ec598032411",
    (17, "xpan_cp_c2_v1"):               "246ce347228a74ff942b52078e88a64bb1ecf883a21418bae9e6bb77436fc4c9",
    (36, "xpan_stills_c2_v1"):           "52ac227450f1f5dc07600a45c48c4cefdc13473cd27d98058e775ae76c3ca1d8",
    (37, "xpan_stills_c2_v1"):           "85fcf1c38bf23e62540b502259562a4e4edc708b8146d50e34a3d3f5a82bfc32",
    (38, "xpan_stills_c2_v1"):           "40fc50d5a7abd7054ce2977483be020967ff654492fff8659034546b8c277abf",
    # Wave 42.0 (#393): RAM-only CP Wake-Heal after Suspend-to-RAM + persistent GOLD NATV pill ("WAKE * FLIP STILLS") + auto-clear + L38 teardown.
    # Regional pools target NTSC multi + Gate 2F and PAL default multi + Gate 1 base respectively.
    (36, "cp_wake_heal_c2_v1"):           "3f156b8fbfceb29b33465cf3ea9e28410203377866f842f29aededfac4d03970",
    (37, "cp_wake_heal_c2_v1"):           "f4ed3140a929e65655a3dbb0c2a5b19f71a058e88c7d66f31476144474227d02",
    (38, "cp_wake_heal_c2_v1"):           "c170aff741baef9c7f695d2b8a9b5f8032d510f07b0fe0ebaf4d5c966b3f900b",
    (36, "cp_wake_heal_pal_c2_v1"):       "729a7a3656f44c39bcd25e05b9d99cf03147796a8515acf397d22b6a4da097f3",
    (37, "cp_wake_heal_pal_c2_v1"):       "140749370f92957da81d85d70386c294419ca4e4eddd06790fe6b44a2ee72f30",
    (38, "cp_wake_heal_pal_c2_v1"):       "9606ee53ab8ec6f4fbaffb350df231c3c8c2d72340622c0e06c6a20ea7ee2855",
    # Wave 48: 11-Row Accelerated Stills Film FX + Anamorphic 1.33x..2.0x Stills JPEG Auto-Desqueeze Export + Grain 0..9 + /DCIM/101CLEAN/
    (36, "stills_fx_c2_v1"):             "6fa84f23616787856d89afdbdc2b9bf29d6626936020ca6e7f581de6f8a25b2f",
    (37, "stills_fx_c2_v1"):             "695c68cd434071ef2cc2d89919431a140a723297ceb5b509112a08111f4b2965",
    (38, "stills_fx_c2_v1"):             "8bab286833f1b2d1ebb3243fc5f629ca7bf9e87d9163c675b9ba532939cbee8b",
    # Wave 51: 4-Group Unified Cinema Lab Hub (Tab0 G01 Video gid=63 17 items + G02 Tools gid=65 18 items + G03 Pro Lab gid=66 13/18 items mirroring all 5 W46-50 Labs + G04 "Cinema Lab: Frontier" gid=67 18 items auto-hidden when Frontier OFF = 66 items, Cont008 <= 18, ZERO x24 >20 overflow!)
    (36, "film_recipes_c2_v1"):          "f55fc8b91dbc1841d6fa4681ab17892b2a806b27ae7488dd11f388b1f050535a",
    (37, "film_recipes_c2_v1"):          "f2fbc08cde9b9b776ae9a74d70e4b6725933dc844038e412f339079ea07e6ab3",
    (38, "film_recipes_c2_v1"):          "90cbb1d493273623c4bd2ca422eda67e2a9d9b97a932b097eb3c844981f6d841",
    (19, "cinema_lab_c2_v1"):            "782b121ef30959df9b98e245d126890ba353f85e1e41db2f76b83cc91790f232",
    (20, "cinema_lab_c2_v1"):            "a3d5406ee9d6e58de8003efe0d794c1a1219b530781a93fb67cbe0bd39d53cfd",
    (36, "cinema_lab_label_c2_v1"):      "d7739335d51a957930fd286573323cb48fc590740381911b5a8333b8adf33532",
    (37, "cinema_lab_label_c2_v1"):      "bb495a120a49eed1046c3336baacb0af352558ca5b886f703e0b22b3590e55f6",
    (38, "cinema_lab_label_c2_v1"):      "06276161a9127900f05891ba1550196c5418bcfb5b94dd2d3785826ae603b54e",
    # Wave 42.0 (#393): Live FF 4K 60p Switcher — FF 60p 3:2 HEVC PredMode=1 MultiBuf fix, APS-C/XAVC S-I guards, seamless Movie reload + NATV/L38 teardown
    (36, "ff60p_menu_c2_v1"):            "1d9bc9dfb748110dfb5820b45d55b71b971dc6defdb5530348e2e0340d590d4f",
    (37, "ff60p_menu_c2_v1"):            "67d147110d4987de0a193b1c5fa7fe05b675449758308b7bc509ee5001700bfe",
    (38, "ff60p_menu_c2_v1"):            "4410b5caea71217a79b40a1e5acd649ec93c4e8862ce7de45772f729ca77f1a8",
    # Wave 38 Track 1 (#294): 100% Volatile Zero-NVRAM Native Sony Pixel Shift Multi Shooting + Ver. 2.01 CaptureManager.cpp:2082 Prerequisite Guard (P/A/S/M + Electronic/Silent Shutter + RAW/RAW+JPG/HEIF + Single Drive + Flash Off, actionable toasts)
    (36, "pixel_shift_c2_v1"):           "bb5d1d7ae5181d283b329a5041ba70212191a8e45d2f31d8e75659a52f32856c",
    (37, "pixel_shift_c2_v1"):           "c0b666fd9037a89851e06c463a658ba518791a6c724e6fd46517c7f9d5b9ec13",
    (38, "pixel_shift_c2_v1"):           "45ef45d09f69a62cf76e78a95ebf7c884fa571b80cc350c6e9f9a9ed66244905",
    # Wave 27 Color Science: Zero-Lag 60fps Hardware 3D-MLUT v4 — 11 spectral pure-integer built-ins (ARRI Reveal 709, Kodak 2383 D65/D55, Fuji 3513DI, CineStill 800T, Tri-X 400, Mono Clip, Tier-A MLSP) + 16-slot volatile mmap pool (27 native rows)
    (36, "mlut_ram_c2_v1"):              "d84bf07b4618430d18ac69f389e591bad4ae1f9c9f92136d1efcd5602e2e332a",
    (37, "mlut_ram_c2_v1"):              "20f59e961411349c3f0f28cc590961b09b0ffc1bbb054a8b761a1e2d34734b0d",
    (38, "mlut_ram_c2_v1"):              "1a6fc42cbcb5461ada7a496946f11d70268b75bb9d31838d72eb2f15e37cb8ea",
    # Wave 32.2 Focus Rack: Row 0 Off (Standby) + 1:1 Standby Punch-In ("1:1 ON · HALF-SHUTTER EXIT", 1-tap C-key exit) + Focus Rack + Hyperfocal Servo Lock + Universal AF Focus Range Limiter A-B (15 native rows 2509..2523)
    (36, "focus_rack_c2_v1"):            "b3d05620fcdcf63f84d3d2da3675247274baaadf582244130b77d84f99d071fd",
    (37, "focus_rack_c2_v1"):            "440b372d1e0a9a38a2b8c913c992ec3d6f874c34e06ed38bd6d29f565afa5b5c",
    (38, "focus_rack_c2_v1"):            "4ffb4fd265815f19ac3b077d3e68cf93d35a4ec3ddf840514e4268736bc2fef6",
    # Wave 15.1 Track D (#317): Strongly-Ordered RAM alignment fixed (-mno-unaligned-access) + DfeCoreCtrl (0x00873fb0/0x00874094) + 1080p HD 0x004c0e1a fix + stock 50p/60p 2160 parity + unified ff60p_og32_file
    (16, "og_multi_cp_w15_c2_v1"):       "608c897af717bed6983bcdb0e95e0902532daf923b8b6918058bcad584ff9970",
    (17, "og_multi_cp_w15_c2_v1"):       "1c4fe22aad43a9c6bbe294cb40a26c2296366b1bd78914c24a06ec4ce948fe69",
    (16, "og_multi_cp_pal_w15_c2_v1"):   "704fcc0e0d1d8bce23e3291af39fbee08549c14869d91d2fd15420abdf360197",
    (17, "og_multi_cp_pal_w15_c2_v1"):   "267188ad758667b36c6a970db5ebfacc5a47963a6c412a73f59a393e2b70d081",
    (19, "og_multi_file_w15_c2_v1"):     "0ec3d5d9b214d65fb785332158d7f2564da9eb6c707db6fb1418c851e1f17b5f",
    (20, "og_multi_file_w15_c2_v1"):     "ae0fa91d0b8f33bb08a08c75304120046cb1161af61dd5983780cee7bc0dbad6",
    (19, "og_multi_file_pal_w15_c2_v1"): "5c05c69d7d377b98592c95342dbc1cccf18ec02bcbc3652478ce34c228df01c1",
    (20, "og_multi_file_pal_w15_c2_v1"): "1515dce5bc85f621eef8088dc917ad8331a5d4b55ecb685f6cd1a5f4433ff3c0",
    (16, "highfps_scope_cp_c2_v1"):      "c8355cade69d699d3b2d9ccfd8520350b9c5990effea36f506065aa06a146516",
    (17, "highfps_scope_cp_c2_v1"):      "a29f60aaf3c41105030d189233829916170550acb41b4941a730f1abd6cd7ea6",
    (19, "highfps_scope_file_c2_v1"):    "77fead19286dbb3b81059f1e64f3c24d699095b80956e96d45771933d459b177",
    (20, "highfps_scope_file_c2_v1"):    "40c5a8b0f5c4e6cf57e18cc51f9acbad1b2337bc64d58702d37b73b0d969a4f8",
    (16, "pal50_ff241_lab_c2_v1"):       "dca46337488248edef7390b034852ed9f1b596c909a42b0929ac80abd370f964",
    (17, "pal50_ff241_lab_c2_v1"):       "0aa3729478148dc29b424ddb1133f02bf7f173ae32c933184e213b6ae8fa37f6",
    (16, "ff60p_lab_c2_v1"):             "69b703520908b9287b9788d0ba88ad914feb403b6a88da80386ffd9274bbf249",
    (17, "ff60p_lab_c2_v1"):             "6ac9b7a62b868320b13c482c960a65f82acc99d2e72286766c446195555e483e",
    (16, "ff60p_2a_c2_v1"):              "3589d58982cdbf239bd19ff7fad2f55f0e2fae847df71cdffe8ce07a404bff49",
    (17, "ff60p_2a_c2_v1"):              "ca52e9992d72bfb3e4b5c1396c319a99783963c3e10983a3b2527cd5a8050b49",
    (16, "ff60p_dual_c2_v1"):            "0a6c0c7b5f5bcc4b1fffc71d1fd52e1005a84cb59f41018bcfc173cab34cf716",
    (17, "ff60p_dual_c2_v1"):            "2d986e6fc96d6a7eb9391d91a2b72a2399d25849d5f6b6de73c0230737c1b39c",
    (19, "ff60p_og32_file_c2_v1"):       "cc19ace83c8195903d8e539512c0d6e8a474b6f630d6e12b77612f52b10d0ab9",
    (20, "ff60p_og32_file_c2_v1"):       "31a27cb8e900cd27ac435e99181176b531753f1107fc60a91a5759aa26e53570",
    (16, "ff60p_base_c2_v1"):            "afe5048e87ae5efb81d8453110de9bbabd3d1746b189bdcac4a80ee89798f049",
    (17, "ff60p_base_c2_v1"):            "4ee62538828593a235ae5cf9b23ee0faafb0ca5335154c900f37d9b9a5073fc7",
    # Wave 19 (#354, superseded by Wave 19b ff60p_2d_fixed_* — retained in KNOWN_LIBS for leftover cleanup)
    (16, "ff60p_2d_proven_c2_v1"):       "3a8ddc7f1fea811c4d09a7b67f53e96e2e0fcd08f6638780f8021b20a1505915",
    (17, "ff60p_2d_proven_c2_v1"):       "7a4262e0cb0d8f669374f15a92daa9d4f8cdc1f2f9762ebf625942b7cf92cd81",
    (16, "ff60p_2d_4336_c2_v1"):         "db1d0bcdf224fb6ff67540e7b77e4bc36b26f58dc31bfd233da3af3bec2f67b6",
    (17, "ff60p_2d_4336_c2_v1"):         "d74b7da035136874a5024c386ff62e9f0e96b013a002d604fb29a9b0516640f8",
    # Wave 19b (#373, superseded by Wave 19c Native-0x0821 Gate 2E ff60p_2e_0821_c2_v1): Legacy Gate 2D-Fixed Dual-Core 0x0820
    (16, "ff60p_2d_fixed_c2_v1"):        "a090ae150d789da3cf573bd36db9fa3f0ededd6a76e1e37f627317b2e745764c",
    (17, "ff60p_2d_fixed_c2_v1"):        "5687b5438c95ce8f928c5dd0c4c6d2e97885335ef8ea5128e7bc40e050e95b40",
    (16, "ff60p_2d_fixed_4336_c2_v1"):   "3c903986d70a8e04dc24a18b56fbcc9fc0e7cc3096a7278f43a85e377fb7225a",
    (17, "ff60p_2d_fixed_4336_c2_v1"):   "2eda4811657b09dc3bd05bc51c65defb8049525b6d146c88919ef9a91881c077",
    # Wave 19c (#378, superseded by Wave 19d ff60p_2e_v2_c2_v1 — retained in KNOWN_LIBS for leftover cleanup)
    (16, "ff60p_2e_0821_c2_v1"):         "a637d3ace525b7317fa07e521aaa7e4ff2614185304219b09c95a4f78abe59d7",
    (17, "ff60p_2e_0821_c2_v1"):         "641acd58d5fd8f0b4e84ee99686ad3ff099ae45d67d523668bbd4054af068577",
    # Wave 19d (#384): Native-0x0821 Dual-Core Gate 2E v2 FF 4K 60p (6-lane 0x5002 SPI; superseded by Wave 19e --lab-ff60p-2f)
    (16, "ff60p_2e_v2_c2_v1"):           "b4733b36a0a2dba1d6d126a87ef101ef00df785feada7f956825890cd9de36e8",
    (17, "ff60p_2e_v2_c2_v1"):           "349aa0ca0532b190d74c5b6108a410c88bd8f37dcaba187b309161a7e755012b",
    # Wave 19e (#393): Native-0x0821 8-Lane Dual-Core Gate 2F FF 4K 60p (8-lane MODE_SEL=0x08 r0111=0/r0652=3/r07d9=0 + live same-mode 0x0821->0x0821 SPI+SLVS-EC toggle in MainTick; default-OFF 0x00117000=0x46460000)
    (16, "ff60p_2f_8lane_c2_v1"):        "6f6cf6c1cd82d24e5c44792318311bac909d657e97404f23510f2a643ba1f1bd",
    (17, "ff60p_2f_8lane_c2_v1"):        "3c362f3ea6a52c1c2549d5dd0755a44602779004d6f220c838382f27ee348eef",
    (16, "precap_cp_c2_v1"):             "678f78fe7e15876709caa6d84a0af74e07020e57dd977f3ffeeaf4ca694c2140",
    (17, "precap_cp_c2_v1"):             "c57477704e2e32ad7afd9bbf5ede8e5bd18b3c094e3feb8a09a71fe1324f3991",
    (19, "precap_ui_c2_v1"):             "76a960b482ada19fad7752f9ae1ceaa5a2af760d9cdfb4b6951fe8778fdb1a87",
    (20, "precap_ui_c2_v1"):             "5ce06942fb35c44d323d68885e21cbd453324df0a72ba799badfbda98ff026a2",
    # Wave 22: Opt-In Lab R&D Non-Licensed 100.00% FF 2x2-Binned 2.40:1 CinemaScope @ 119.88p / 100.00p (Stock FREE XAVC S HD 120p/100p, 0 LICENSE_TYPE_4K120P)
    (16, "scope120p_cp_c2_v1"):          "4b9a5d113413f0999bf74a2f7b65314d0d443727146c56550209d47cb50cfcee",
    (17, "scope120p_cp_c2_v1"):          "66c442094fc9727a5db84ea8109c67663ad874a8fa80bb261971da77dca1b156",
    (19, "scope120p_file_c2_v1"):        "b54259a9153f5e676c87f28c7d6c0e31177738271fc0816d1c94d0c9133c2253",
    (20, "scope120p_file_c2_v1"):        "4cca9f55dfb289c3488f19d1a133f807ec9f5b6df06a6d339b615600da29e500",
    # Wave 39 Cinema Craft (#315/#319): Full-Bleed Edge-to-Edge Open-Gate Digital TC Slate + Live FPS + Hardware Sync Beep + Sensor Hours/Thermal/Pitch JSON + Row 6 SD Benchmark + Row 7 Shutter-Close Guard (Slot #16, 0x0A7)
    (36, "digital_slate_c2_v1"):         "8e1be27242690ee115e62fd5ea870c952933b550fa21395aff849887a1066881",
    (37, "digital_slate_c2_v1"):         "5c1fb7df091beb8a109b338f1cfcf90e42b5646bd758407d371d948538bfb421",
    (38, "digital_slate_c2_v1"):         "f1a4d83b338da2fe9aa71ba88eca1016c98a1bf4ca4292db9b491d5d0b06bcfc",
    # Wave 24 Parity: Rear LCD D65 Calibration (Slot #17, 0x138, 0 B cave, Rear LCD Panel-0 only) + SD UHS-I/V30/V60/V90 Speed Unlock (0x01655fa0)
    (36, "lcd_d65_cal_c2_v1"):           "1d31fe4c5d1a8c11d98326d64058af14e758394ecad8024d6c6efa8213c9e835",
    (37, "lcd_d65_cal_c2_v1"):           "e14e2e9436401536f652f9e3baf16ac177c54d31e1c0980c91fffa25e1ba6dbb",
    (38, "lcd_d65_cal_c2_v1"):           "c591ae1644fc49782e065bf8b9c192846f9499c221a5d95e62c657e19e324510",
    (19, "sd_speed_unlock_c2_v1"):       "404105c9776d334b4f7f929f9ff72a19b4ee9175155631cdd016b73f3e105ad6",
    (20, "sd_speed_unlock_c2_v1"):       "f80cd375acadb276319f5cfb0cd0f260a9d0a18d41c00b50bbd4ccb1629f2a39",
    # Wave 34.0 Reclaim: Pre-Capture Timeshift (Slot #18, 0x29A — Drive Mode check + lazy S1/AF-ON live buffering cue), EVF Auto:1/Auto:2 + 500ms Debounce (Slot #19, 0x02B), & Opt-In Custom Spot AF Size (Slot #20, 0x43F)
    (36, "precap_timeshift_c2_v1"):      "bddb294f056d1fce1ce2eec3e59249941d30c4b8084ededd98136c83e5bb0be5",
    (37, "precap_timeshift_c2_v1"):      "38a06d275853d4f15d61a6dcec62d377a4fcf0e9b0eaf9cfe11f8a26d555503e",
    (38, "precap_timeshift_c2_v1"):      "de1ea6bc1f2d7e16dd64ce0501d196723fae7930b7292a08a80edc1a38ae3a30",
    (18, "evf_auto_debounce_cave_c2_v1"): "0df14e07bfcf65f34bfd9dc1803fc4a988e93f17c360837372e02d5329edd0a1",
    (19, "evf_auto_debounce_cave_c2_v1"): "ca77323144ac080779c9a64673cc7871d8e7f8c403e453f32a119b86bb81c25f",
    (20, "evf_auto_debounce_cave_c2_v1"): "75d10441c107c5481429b3ec066a04a1a09070a2ea30ab8a30de8d7fa0fdbc55",
    (36, "evf_auto_debounce_c2_v1"):     "b1bac267d87876f2a82bb058a87961ffcc74bff4621144067a4d6f418c62fb35",
    (37, "evf_auto_debounce_c2_v1"):     "7821324b967cd615be1223a4f1fa79a8d654431ee8b54674334256f5785b9094",
    (38, "evf_auto_debounce_c2_v1"):     "2d625ea0c13082a43c47467ea863222c5310274d93d657390bf9e0ecb76b0bdf",
    # Wave 32.1: Smart Proxy Auto-Gate (0x03554EF4 convert2proxyParams) + ExcMgr::run_exclusion INT_MIN Resume Crash Guard (0x02470F4C, 324 B cave 0x01655A00)
    (18, "proxy_autogate_c2_v1"):        "724b575e9669ed3d502b5f65d6b5b9890b4551c2c541cd0cd97fd60d692ee8b5",
    (19, "proxy_autogate_c2_v1"):        "2e68488d4b797c7c13536c58f90393206565fb2532191b29a578d36180394be9",
    (20, "proxy_autogate_c2_v1"):        "f975679defdc9ba754ed7f1575639bfbb2132c274a7dd4ae279da9cef6e3363c",
    # Wave 51: Custom Spot AF zero-crash sp-relative CP fix + Sony 640x480 reticle rescale (NULL-safe) + zero-NVRAM auto-Spot Focus Area switch (PID 0x4022) & live reticle resize
    (16, "af_spot_custom_cp_c2_v1"):     "331603460e6dacc7600cdc6fe6ece84250ce9d6efe3b969eff4074762c3685bb",
    (17, "af_spot_custom_cp_c2_v1"):     "e507e426437f210b2271da1eb587ec00a758e6ed8dd47c2a41ad4fc2bc6a33d9",
    (18, "af_spot_custom_reticle_c2_v1"): "96a48f68ca27e9c38c1a638b01bba2c14ed5c33392ebfd61fab9d86cc10901cf",
    (19, "af_spot_custom_reticle_c2_v1"): "a4271f848350040478d3bd1e78c0f8ad0b4875a4da0c03c692d2edc428b1d742",
    (20, "af_spot_custom_reticle_c2_v1"): "bf2ff984e6749345fe9dd42a7b5822f9e2d90de25c54544de442a2cb569edefd",
    (36, "af_spot_custom_c2_v1"):        "a0f674e6efc6689386e4dd954bc531f4fcc4fb61a52769108b4f7e1b5ab906cc",
    (37, "af_spot_custom_c2_v1"):        "33af9fb15dd30e5988de33174008b151c5e46322d041f7a4a4e82fe9b9ca6fcf",
    (38, "af_spot_custom_c2_v1"):        "3bc01e58c08b80deb6994ff6207235de57008458774ef3a0884dbf80c1d18d48",
    # Wave 29 Fixed Opt-In Silicon Modes (#589): 1080p 3:2 OG @ 50/59.94/100p PAL (Q16.16/orig_dp[0x0c]/evffill) & Gate 3 Mode B PAL 50p 28-Blk 12-bit 2.40:1
    (16, "og1080_hfr_cp_c2_v1"):         "d16541e21424018cf8797bdc1c184b1582f077bb3cf00b5011410316e737feec",
    (17, "og1080_hfr_cp_c2_v1"):         "045d7f42b53072ce47be1b7dbaaedcff4bc9e8064e76b90609ffe4226f0607ad",
    (19, "og1080_hfr_file_c2_v1"):       "cc99c6c7a76e5b7eb02c10bf9e22ed4a0ba9bd7144601f75160249f7d927ca00",
    (20, "og1080_hfr_file_c2_v1"):       "322f7d6b263f60c59c6f936cc0c847e73ee065bc9954b4eb95113d3f1b70a6e6",
    (16, "gate3_pal50_12b_cp_c2_v1"):    "23f8677b98f22a1f4b438e60e7e5a8d5f89145b19f272273667ef6d29c7b3686",
    (17, "gate3_pal50_12b_cp_c2_v1"):    "fd61eafc49d448b461d7b5de0ae838a96040122e3cf1fad158ee0a9c6b8adfbc",
    (19, "gate3_pal50_12b_file_c2_v1"):  "11976284b8a075ec4a314c92aa04deca39ea3a0a22cb7003b7d61c648fce70e5",
    (20, "gate3_pal50_12b_file_c2_v1"):  "96063dcd5a3cec9e3986c38bf5736702a3bca57e364d88187681ca1124d6bccf",
    # Wave 25 Track A: ARRI-Style Optical Cinema Textures (Slot #21, 0x0454/0x059C1C90, decoupled YKNR/CAMNRS/LFNR/YAP) + Opt-In Imola2 --tune-grain (av-cam.bin VIPT)
    (36, "cinema_textures_c2_v1"):       "59df25e714c6fa998fe582a4a5e006d55ad2a9091ad3aa03542c05b09d72e840",
    (37, "cinema_textures_c2_v1"):       "ca65311ffd01a5729ade577ae6e16985dbfa99bca52f89864670891a3e36df17",
    (38, "cinema_textures_c2_v1"):       "bf84f4cb82d176115ffcad8efecca98cfa45f7eaa23a23c980fe4381e70492e2",
    (19, "imola_tune_grain_c2_v1"):      "78bdbd18ebbdda95da355553e16f571b41c528920de3e37dec82c3fece88af0c",
    (20, "imola_tune_grain_c2_v1"):      "cf1cf403b58a452afd5296df550c966caf17df36994bce3d0eac4c16c39296bb",
    # Wave 28 Menu-Safe Astro & Macro Lab (0x0057/0x05AE7018: defers capture until Menu exit; >30s CP HW Bulb Intervalometer + Optical-DoF A->B Focus Stacker + 650nm Star HFR/FWHM Meter)
    (36, "astro_macro_lab_c2_v1"):       "b0a4832f4ff4a388ffec68729023314bc24260f69b313c8f069bf8489ee6064a",
    (37, "astro_macro_lab_c2_v1"):       "6f43a4f9db9966b04eed92ade696d40c6c1b6b3e7772f4d500c66890f655efd8",
    (38, "astro_macro_lab_c2_v1"):       "cbbe5212f91770bd1676f88791aac90c2f93833fda994ca48931bc7fd1dda6fb",
    # Wave 38 Track 1 (#294): Live Film FX 60fps Zero-Division NEON Upgrade (Slot #23, 0x0110: primary 60fps LC PRC 0x0169d840 + 0 udiv/sdiv + 1,684 NEON ops, up to 2.64x faster Pro-Mist Glow & Halation blits, 0 B cave, DMYL yield)
    (36, "film_fx_live_c2_v1"):          "7ae94b7b78f3218970ac2920a25805102cf0b6c2ea917cec29461683e2cb3db0",
    (37, "film_fx_live_c2_v1"):          "963a72e8a8a43394aff97288e783dc1fdc8833cc6f15b41245beca63add91ad7",
    (38, "film_fx_live_c2_v1"):          "2312e1f38b84a27e178794242a01096a3f6c462d5bb2e8d0d08ab8180506cc4b",
    # Wave 27 Imola2 Mastering: Hardware flat 16x16 SM_NONE (av-cam 0x242794) + RC-table HevcSaoMode=0 & DbfAlpha/Beta=-6 (0 B cave, 0 B CP, Wake-Heal safe)
    (19, "imola_cinema_master_c2_v1"):   "0d97223336346877c6668ac6f19404e768760c77ebd72aee8f5797475e8f9f28",
    (20, "imola_cinema_master_c2_v1"):   "288a5c8b56ee0646583fe4a10c815a240b14c899b25bf70c097032de278d41cd",
    # Wave 29 Fixed 29.97p Silicon Lab (#589): 4K 3:2 OG @29.97p (rec_ff+6=0x101b PAR_Q12=4096 + orig_dp[0x0c] + evffill) & 12-bit 2.40:1 CinemaScope @29.97p
    (16, "og30p_4k_cp_c2_v1"):           "c581b97a6002f21b7aedf88945318ee6c283994977d733d36eb4fe9509b9fb27",
    (17, "og30p_4k_cp_c2_v1"):           "630fe79096253c7672873a195b149b2394cb9f343a2fe2ae2a67eed88dde809d",
    (19, "og30p_4k_file_c2_v1"):         "47dfebaa0ee9cc90a13340a8539466dcc51e8aeb3e4b84cfcd1033605c9d9199",
    (20, "og30p_4k_file_c2_v1"):         "a25924d63242633ab7bb86316dc9436cd416e1167dc84cced1a17531920d294a",
    (16, "scope30p_12b_cp_c2_v1"):       "41861973101166beeefe6fec618a30b748d184477f93219113d4fd189b924d7d",
    (17, "scope30p_12b_cp_c2_v1"):       "2217caab728c8ee1c8ba2149368abd7d5759fe0c1cfdcb3fa78291213ff21218",
    (19, "scope30p_12b_file_c2_v1"):     "df9f3680a6d216eebea17efa954ca377cba1288b753fd7ed62bf230b3e8bec65",
    (20, "scope30p_12b_file_c2_v1"):     "0a54f67835a5087adf47594b90029e9d3c4d163251b8634271e3b106af661729",
    # Wave 49: Motion Lab + Row 3 Ultra-Fast 1/12800 s E-Shutter + Canonical libInfraFsys.so SD Fix (0-NAND, 0 B CP cave, 0 NVRAM)
    (36, "motion_lab_c2_v1"):            "e07b1edb8e7e71c922e4d64a1788b5bb1348f987992d23f2e726b3590f270c67",
    (37, "motion_lab_c2_v1"):            "ac175d37cd83f286bda798848d2c36de1c8d8c99b4a1ee7e6419a33ad428ac3d",
    (38, "motion_lab_c2_v1"):            "568108a3423132585386b0e7e2414a4511e79a3da6f1e8c0a5667c5b818009b1",
    # Wave 49: av-cam.bin 48 kHz LPCM Bridge + Dual-Mono -12 dB Safety Track & True-Peak Brickwall Limiter (cave 0x089020, BTAB 0x46BF00, 0 Page-0, 0 B CP, Wake-Heal safe)
    (19, "avcam_bt_audio_c2_v1"):        "9e7593e3b0ef7bc5455257ff9889c5a40acb7b0c81238c23b4ac3bdfea248bfb",
    (20, "avcam_bt_audio_c2_v1"):        "263ac343d9cff0bfc3d2cd90714f53ef73c901b16177dd9d2556621abf281d9d",
    (36, "bt_mic_c2_v1"):                "99f6815b0d8ad22d192363f76df4af8cc30f8c197b24f188c6dbcd2d218e088b",
    (37, "bt_mic_c2_v1"):                "0697c8833aa8d40862a566e224a36acf55a3104be80ce91078260b8d0b5bdd3d",
    (38, "bt_mic_c2_v1"):                "7def7eb525261b40b41dc6b433def20efb98273756440d17c59124f0a11c1b89",
    # Wave 32 Dual-Geometry 1080p 3:2 OG @ 119.88p NTSC (95.54%-FF, 0-overclock) & 100p PAL (100.00%-FF, 0E/0W Oracle, 100% Lab Wake-Heal covered)
    (16, "og1080_120p_cp_c2_v1"):        "41331df9c74477812baf4fa7433c14ada2c9fc76fdc9339cb936ffccd9d2d378",
    (17, "og1080_120p_cp_c2_v1"):        "5a629e91c2488a3e421634738562e2d229d02c5c4f550a3edaa60eb06000acb1",
    (19, "og1080_120p_file_c2_v1"):      "9f3d019fadffbd05c446080aa99c86d3551606a082ddd8f1bfeea85637ad3fc6",
    (20, "og1080_120p_file_c2_v1"):      "2363b3b3248d9c4797bba57e8e25f176b7f3f51bb5e25bcb0efb6b7ef86139db",
    # Wave 48: RAW NR Stack v3 NEON + 14-Bit Computational Live Digital ND (ND4/ND8/ND16/ND32/ND64) + 3-Shot HDR + 4-Shot Pixel Shift + 0-NAND libInfraFsys.so (G02 Tools #14, 0x043E)
    (36, "raw_stack_c2_v1"):             "ac22fdf4d68601e323f8fbd131885a8ff0ff991f45db8606f997cd62a423a191",
    (37, "raw_stack_c2_v1"):             "219c458c33ae77a2d85720fecbf37dd4bdd8f5fc699d0a6eb999aea56cf08e0d",
    (38, "raw_stack_c2_v1"):             "0e039df6a5c17acda75cb1d1bf85a621b5d5b0ddfca029a29870527085c28535",
    # Wave 30 Track 1: Unified All-FPS 3:2 Open Gate (--lab-allfps, 24p/25p 12-bit + 29.97p/50p/59.94p 11-bit 4K + 100p/119.88p A4 HD) + Universal Lab Suspend-to-RAM CP Wake-Heal
    (16, "og_allfps_cp_c2_v1"):          "88f827a06fbf0f28d784c5de02e5a49a956be28308ee5b5ffabe353ab3a2cbcd",
    (17, "og_allfps_cp_c2_v1"):          "c1b78241b42bb8a2b52a38887c64aa1a35be753daed81556f3bc3866baed2c2a",
    (19, "og_allfps_file_c2_v1"):        "dd70b12221bc50cd7574cd97124d9237683124f632f117f80da03846380b5179",
    (20, "og_allfps_file_c2_v1"):        "04e5ba7f81d8ee8508889e69290ffea86d7c4935fba98d16ca25c9d7e34f033d",
    (36, "cp_wake_heal_lab_c2_v1"):      "2a0b57fbbb37f63844491603403e4731369b3fe45c528e8271f46de27479503c",
    (37, "cp_wake_heal_lab_c2_v1"):      "0828a54f12feb16a19d3621e992a2c01f8b84e8bd4419ef809879a4b9beaa936",
    (38, "cp_wake_heal_lab_c2_v1"):      "9f6d0593d8e790422479eae3ff2c05fd062e1298f56e92817a482e46f1fecedf",
    # Wave 30 Track 2: Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (G02 Tools #15, 0x02A5/0x05AB8C10, 7 dead iconless rows, ARM64 NEON, 0 B cave, 0 B CP)
    (36, "ghost_overlay_c2_v1"):         "4b7679a0291e6708f6c95f5a927c26ffb2b4cdafa16028efcf31db9df24d8210",
    (37, "ghost_overlay_c2_v1"):         "a254f3171b4fb559d79e3f8e5b0b548ababaa3dcc78063e2232ebb56163b2fa9",
    (38, "ghost_overlay_c2_v1"):         "f1c27ea2b733c3edef86c65869f44537c911395123e0fc73ef3fd4acf937496b",
    # Wave 31 (v31.0): 6K 30p CinemaScope (5760x2400 12-bit), Pro Audio Lab + LTC (G02 #16), Cinema Vitals + 48C Shield (G02 #17), 4-Point Cine FIZ (G02 #18), All-34 Language Unlock & Force-English (0x059C1A50), SD Session Snapshot (G01 #14)
    (16, "og6k30p_scope_cp_c2_v1"):       "0dbd9e78f3ad22bcd10494f6a12b032f07386d3ffdc342766a977e7924450b57",
    (17, "og6k30p_scope_cp_c2_v1"):       "6a4d4c4a833dda8632b345a475e7c6b743ac8a618442b17ee2040ef34295fa0b",
    (19, "og6k30p_scope_file_c2_v1"):     "371fee5d33ddbf0046945e64811cf7d324b9388dfd531a3cc17c132f934eb17e",
    (20, "og6k30p_scope_file_c2_v1"):     "227f1b3e93f7d0b3115857c80b2d6cb0e8f7e6f0ea887d4aeb2f4b883a6093ea",
    # Wave 49: Pro Audio Lab + Row 6 Dual-Mono -12 dB Safety Track & True-Peak Brickwall Limiter (G02 #16, 0x03B4)
    (36, "pro_audio_lab_c2_v1"):          "b0fa394c69694144a094dc3d5969c1a549eadd977467320e372b63b7ccf03661",
    (37, "pro_audio_lab_c2_v1"):          "ca70a56345a37c099dd12ae3c642eead954c2b42a2d3e48f4e3ced85169e2d7d",
    (38, "pro_audio_lab_c2_v1"):          "3fa4ff39235b9e0d652534024bb09458bdb2d04a56bb239f1298a98051bbe3c0",
    # Wave 39 Cinema Craft (#315/#319): True-Level Emerald Snap Horizon (Ver. 2.01 PRM 0x0F92/0x0F93) + Smart REC Dim/Tuck + Zero-Overlap HUD Grid
    (36, "cinema_vitals_c2_v1"):          "a3d82361779c99f12ced4c52c89019334dd68abd8a828f5fc327078d6a0dc736",
    (37, "cinema_vitals_c2_v1"):          "a6d28e85da10c7c2721d8ffa9141d927dd5241ac2165580c5f82db8f3a205e85",
    (38, "cinema_vitals_c2_v1"):          "44c9bac3a54b5cebda573988aea4ca704ba9c75ca74886cf9445f5af126f2a19",
    (36, "cine_fiz_cue_c2_v1"):           "56b9e1ecbac346b23f69a0d7bac1426841c13b2c75a6a8ae0f2790f02e269ad5",
    (37, "cine_fiz_cue_c2_v1"):           "4994bf5ccf97e983531232245a588e47c4bb0122e6559a229d97758bdabc21c1",
    (38, "cine_fiz_cue_c2_v1"):           "41886ca27e7ab5c43ed2eabb89e657c765bfe0365b1975bcb32871513633e463",
    (36, "lang_unlock_c2_v1"):            "4e4494050c871158e229c498ecaffe5904119fdc917f4c74b1714147ac5c39e8",
    (37, "lang_unlock_c2_v1"):            "7acf3ef052af1e1d208f84346892fa6cd5b7ca9420aeeef1ac3690f0b3f05630",
    (38, "lang_unlock_c2_v1"):            "cd6f53f0b3d27f5690b7c6c8f1e7111e3afec1a3f6e0e6448dfbb49d4d91de79",
    (36, "lang_force_en_c2_v1"):          "051e9b687f53d97057e4573b54b33f820833f73091bb8cd1c026f896edfe7763",
    (37, "lang_force_en_c2_v1"):          "b030e1f58dfa0ad6ff45f96d482775d5d092c2334919631a9f9f376965d37729",
    (38, "lang_force_en_c2_v1"):          "a067d6be51429403b31b60b288130924c91faad79ad72db6989ecb4429cee9c1",
    (36, "session_snap_c2_v1"):           "a9fae707e64081ce6c3ccef5c3d927ac19c2b7e0f0cdc5cc4b3dcbc86fef3144",
    (37, "session_snap_c2_v1"):           "d896f53dde0a7ba385c0e18bbac3fbf26e7f37ee5f2409589a0aa9a392541e3b",
    (38, "session_snap_c2_v1"):           "78ba10b090f162c57902a9cdbe01df6b784a9ae44ba7260e3b41c3bb88062a42",
    # Wave 32 (v32.0): Hardware Cinema Control (G01 #15, 0x05A19C10), Native Vertical Display + NTSC/PAL Wake-Resume Skip (Tab 7 G06, 0 NVRAM), True 239.76p 10x / 200p 8x V-ROI S&Q
    (36, "hw_cinema_ctrl_c2_v1"):         "726b49891294e19f0b22ca34bda6e54b3e411faa0e49e44ae47c01a3a67a9981",
    (37, "hw_cinema_ctrl_c2_v1"):         "819ad27c42d02a478d870fc130c9b9d0d428f6f935c3439f88247947bf158da6",
    (38, "hw_cinema_ctrl_c2_v1"):         "33eed948fd93b167ae64a78d3d3b02971c5fd957dab799612380049c4e1345b9",
    (36, "vertical_ntsc_c2_v1"):          "f48392656f79ba9466d3966b9432cdafc003b889c2143104fa90b68afb01fcb3",
    (37, "vertical_ntsc_c2_v1"):          "1c7c010a4dc5a8577339675d6fd74dffb14ab1a3d0d12994c846e2b6f108c071",
    (38, "vertical_ntsc_c2_v1"):          "60efda6b7463f00154c6074e1cf6b4c973863339d1a0fa28adef2e8ba561383d",
    (16, "sq240p_cp_c2_v1"):              "270279a2bf7aa3a76c9c573897f74596fa21011da8177f9dd37ea5f661ab78e6",
    (17, "sq240p_cp_c2_v1"):              "82676271189e43502ff7166f560f7d14da7d4452eaa2aa2a7b937223e58d220c",
    (19, "sq240p_file_c2_v1"):            "acaabbab601e985cccb6684b440376e3575adefac73184d49da64cb4e18171e8",
    (20, "sq240p_file_c2_v1"):            "46bb9bbd655eb4f6eb55a54394177d5e37ba4018791aeadbcda008efb7cfca47",
    # Wave 35 Track 1 (#255): True 2-Stage Touch-Swipe Clean UI (hides Sony Histogram + Top/Bottom bars + CP widgets, restores on Swipe Left/Menu/Playback) & Audible E-Shutter Custom Shutter Sounds (STILL_STAT + SYSMODE + adf_sys_request)
    (18, "swipe_clean_ui_c2_v1"):         "9ffbbbd5ff42c6aca28de7f08e6050a8d4a318f7ce30180eb1217603e94d7097",
    (19, "swipe_clean_ui_c2_v1"):         "165ae3c939867cf6cadf5b38813ddbf824c2e9db175ef71f5dab9da84621c760",
    (20, "swipe_clean_ui_c2_v1"):         "312ebf6201f035f11ffb18072155b00b441eb4227f7ebb1f9c72ebb4c7859eba",
    (36, "shutter_sound_c2_v1"):          "255d72547f18d6ca8e8af5e860f618f49a9def77d1ffa5b179e4e0eaf6582c56",
    (37, "shutter_sound_c2_v1"):          "7e4d4354ecf741f065492fc56366ac39a2570e30cafb87a8e09df5161b560434",
    (38, "shutter_sound_c2_v1"):          "6f3f36d30562371375884abadde599cf6bacb73cca39b0497bda7c94cb97e0de",
    # Wave 33.0 (v33.0): Bad-Pixel DDX (0x02A3), Auto Subject AI (0x00A8), Focus-Hold Pro (0x0268), Ultra HDR (0x0175), IBIS Assist (0x02A6), Menu Icons & UX (0x0171), Opt-In Lens & Burst Lab (0x03B8) & Camera Arcade (0x0172)
    (36, "ddx_badpixel_c2_v1"):             "e9b8f0e3b9c4e81bfe483e30eda91394cd75566a36d6847df91d2c91ed245aa2",
    (37, "ddx_badpixel_c2_v1"):             "a0ef8a29dc0520d6384955e26001111ffa455edbea8bb5f3cde7d615650f86f6",
    (38, "ddx_badpixel_c2_v1"):             "19c837c6f5b49f19f54d276f799eb2367afb48744dbbc6d252232246c9daac1f",
    (36, "auto_recog_c2_v1"):               "d6ab07715f1a7ff3f20f1d921c50c8230f28ec9268f21e7b21e516379098338b",
    (37, "auto_recog_c2_v1"):               "6955d7f133f63409c8121d63e14c93c9eae386706b05adbfe22e757f57f226c6",
    (38, "auto_recog_c2_v1"):               "d7fc6c77d72a4fcada1cc1fb14d389043cb032bf61357a6be1869117f6d8ad3b",
    # Wave 39 Cinema Craft (#315/#319): Focus-Hold Pro + Ricoh GR Instant Snap Focus (1.5m/2.5m/5.0m/Hyperfocal, Lens-FH 0x70F4)
    (36, "focus_hold_c2_v1"):               "2de602d412ad6ad862223f2dabc4a2d7f8d527a1028f6973d7029c292f8b9f29",
    (37, "focus_hold_c2_v1"):               "536791966367245f214df33ea682b097b757d0a3069bbf8787f575e5ab2578e3",
    (38, "focus_hold_c2_v1"):               "f0ac05b2cbdff4178febab0b34be7333a871d490a2a59f35d87bba5b1a4b3b8b",
    (36, "ultra_hdr_c2_v1"):                "a897891f10a13160a306706d760c73b67be3de4312d933d19267df1c45d27dfc",
    (37, "ultra_hdr_c2_v1"):                "0c9daba7585fa4e8c2ac3908754ea0cf0afe6b6fec816b21b4c6adde3a8f0070",
    (38, "ultra_hdr_c2_v1"):                "f04ff5c62b901fd0a79163e6a1a12ee410a6726ccdda2719248bb439711d067d",
    (36, "ibis_assist_c2_v1"):              "a147c97c8304b65da41a578e85018c18459248ce3a70e94012b76a8d32ccaccc",
    (37, "ibis_assist_c2_v1"):              "e4ded1a56cd2c4d5e0d629642b068727d77372e3e9cb0cd2df4e3764b8f6c2c4",
    (38, "ibis_assist_c2_v1"):              "3bf60b0484cefb7a8cb9f56c73ecd7afc1a09b0f589637e0fdb5ff18cba0444d",
    # Wave 51: Native 6-Tile Cinema Command Deck (2x C2/Trash on Main UI Thread, 0 udiv/sdiv, 384 B cave) + 48/48 Native 70x60 Sony UXC Icons (incl. 5 G03 Pro Labs) + Roll ID + Dual-DISP + 2x ISO
    (36, "menu_icons_ux_c2_v1"):            "f4c3bfdb51fc926a2dce0ceb5df00d38138d26202d49ac2db0ea744c0228dd04",
    (37, "menu_icons_ux_c2_v1"):            "b3e61cccc9e329e59c523c7b35639dd588a4947ba3eb42a3562eeeb8ff0b9099",
    (38, "menu_icons_ux_c2_v1"):            "a9ebe045ac540a2d067d4ad5d0932493495bff9ee89e848f4d071c0faaef2dc1",
    (36, "lens_burst_unfilter_c2_v1"):      "841c803573b1a0404d763da258e7774b0ee23b9b07f6424b9899522473a07b6e",
    (37, "lens_burst_unfilter_c2_v1"):      "077831bf0479aff9b9512dff54766a6416478798d711626e0ed337c38bafccdb",
    (38, "lens_burst_unfilter_c2_v1"):      "d52de480d9553c4d7cf020cad38c20d4ed84dcdf6604a656a78877efb733e727",
    # Wave 38 Track 4 (#294): Authentic 1993 DOOM E1M1 Engine (5 procedural textures, fog, animated z-buffered Imps/Zombiemen + fireballs, metallic STBAR + Doomguy face, Shotgun muzzle flash, sliding hazard blast doors, automap, gated SFX)
    (36, "arcade_optin_c2_v1"):             "b315898127396e53352b022de56913ffaefdb25e31ea21afa3818ef92b6b87f2",
    (37, "arcade_optin_c2_v1"):             "8f8c9af983c828f8ea00eab8527381424c0f06cac3f76e70fb1ef9b3a7aa04cc",
    (38, "arcade_optin_c2_v1"):             "9a44986f209fa1a6245710b859f942ac672cf86b29ceb11a64e16bfd119cbfb3",
    # Wave 40.0 Path A (Opt-In --lab-raw-video): Continuous 24p Internal Bayer RAW Video (CP 0x00C2F5C0..0x00C2F798 + mbox 0x00116900 + relocated Gold Radio-List donor 0x0296/0x05A9E208 + /dev/mmcaa Fsys .MLV v2.0)
    (16, "raw_video_cp_c2_v1"):             "e891684669fdc08266e8110122f832fe4e353acd0ac3d3c024b7f555ae1ec579",
    (17, "raw_video_cp_c2_v1"):             "1e6560e83c0aa1c5c74e1f7f81499227dd2160b2f36b399ac62c80a7737b2885",
    (36, "raw_video_c2_v1"):                "008d374c8cea1c3385d923379cfb8900b9bf504d84d20ac9b09b9d3359408c24",
    (37, "raw_video_c2_v1"):                "78f7e597961bde01dd3b1738d0dd4608fdce1ea205cc833bb1f451f684a7e328",
    (38, "raw_video_c2_v1"):                "bedd6606e8b0c07316127616461ce39b2ae0f6b43ef2a0cd4c03f912c292a2fc",
    # Wave 40.0 (Opt-In --bt-a2dp & --lab-58k-50p): Wireless BT A2DP Headphone Monitor (relocated Gold Radio-List 0x0294/0x05ACAB68) + 5.8K (5760x2400) 12-Bit Unbinned PAL 50p & FF 3.5K Oversampled 1080p 50/59.94p
    (36, "bt_a2dp_mon_c2_v1"):              "aa261e282a9a1a8e48cc08d0ce99ee61007031fbaae5ea298c3d6bccaae87ab9",
    (37, "bt_a2dp_mon_c2_v1"):              "20732f003a10bab7eae0529389026c4b43a1718d2c9176f3d061a0b080189a2c",
    (38, "bt_a2dp_mon_c2_v1"):              "96d00bffbb6dc26fccdbc596aa5f1e12b3afb059d5f15200d3268d28179c6867",
    (16, "og58k_50p_cp_c2_v1"):             "1aef2e022ca41050d9b8a607240ce98d3bc4e520c6c300e9c99ae11f44835767",
    (17, "og58k_50p_cp_c2_v1"):             "393d1657a05b86e3b7958d02c9255a0abdd0b7232b527a4e482ecce5f8f31f17",
    (19, "og58k_50p_file_c2_v1"):           "de64c19befa35f32a8f3f58e9192aae0f09d14b164319238ba32288a027d8b67",
    (20, "og58k_50p_file_c2_v1"):           "b3af680be0114fc432af16cac8a06a8854b11857843aaf1ed7a754b190d3e4a7",
    # Wave 40.0 Frontier Pack (Opt-In, Gold Radio-List leaves in Cinema Lab G04): BT Earbud Mic (0x02A4), Field Triggers (0x03FA), Vintage Lens (0x0440), Wi-Fi Gallery (0x026B), Apple Live Photo (0x0280), Face-AF & Burst Throttle (0x0291)
    (36, "bt_earbud_mic_c2_v1"):            "479dad639070aaed6edda9a69d0e9a2063b0fbad7d9656a0eaf75f8084e6e65a",
    (37, "bt_earbud_mic_c2_v1"):            "d47a78cd185c4ef72e56ac37f3bfc565874661bfa9b13aedcdb4fbe6ff576d20",
    (38, "bt_earbud_mic_c2_v1"):            "08c96508de8dbc2111262471f9ee3168ef3310ac5a7c7d90ff137774cc302f74",
    (36, "field_triggers_c2_v1"):           "13c7d0b38c773e3bca21b8de56b4df93878d958695684dc953653da3c2907c5b",
    (37, "field_triggers_c2_v1"):           "e9dfd980dfc941688ba4c4710286a664dbcd17faf12a85341a1936eb07fff60a",
    (38, "field_triggers_c2_v1"):           "aef8411b18c9827ecbd8745c90deb6b595cf9b3c623fa531721e17023ed2fd0e",
    (36, "vintage_lens_c2_v1"):             "44bcffaad8f72b682a1f032aa37ce1d4ae362431d9ec23f8662db52de1cd0f9e",
    (37, "vintage_lens_c2_v1"):             "e4c1c7ced78b7429bfb7bc333720ac28c2d6668eb4194df325fb0c9e2d6b93c8",
    (38, "vintage_lens_c2_v1"):             "97f4b4ddde86c0160f737f1b10cad25ff5fc9cf52849d2bbf574918a88c04d98",
    (36, "wifi_gallery_c2_v1"):             "69ae7f95bea10dabe92c96be850110bd1a4fb3495bb9918974350112c56a1bbb",
    (37, "wifi_gallery_c2_v1"):             "06cb92cab697db6c4c9aec51979053ca9e62cb034b2e12dc531d96d7e3deb417",
    (38, "wifi_gallery_c2_v1"):             "f7dd6e171073674c35cf89c4cb5375bab926f7c332a82d6cd54b3d33f51b9259",
    (36, "apple_live_photo_c2_v1"):         "943ff55454ced63ddfac5c35839da018ca63201e9fe0d483f120b5e4cc3a5cc2",
    (37, "apple_live_photo_c2_v1"):         "fcf25b85f409d0f4c21a9d87ccf2b1779c0c9a99405c2fbcb7686c31b0be77fd",
    (38, "apple_live_photo_c2_v1"):         "c469eb5f9215dadfdd18bccb82f40c05c94f1fe41478e1b2a4f627abae08c24c",
    (36, "face_af_burst_c2_v1"):            "8e62eff32668cf58b8f7903741faca3c6e6fa7ac393fe79fac6fd3e63c0d00e4",
    (37, "face_af_burst_c2_v1"):            "49be6a3a9cf6087c37ba1bff5f90412bbf8d8f043a089878ebdfea24acde0217",
    (38, "face_af_burst_c2_v1"):            "6e7a8f4870f4e0363bc35fc019f12c9e527c3a7aa3471c22560079df28410bf6",
    # Wave 40.0 (Opt-In): Real-Tone Melanin Cinema Lab (relocated Gold Radio-List 0x028F/0x05AB4688, UX_SRC_MLTN=47) & AF Pro + Melanin-Safe Face AE Tuning (0x00A1 + orphan 0x05F6, UX_SRC_AFPRO=48)
    (36, "melanin_tone_c2_v1"):             "d84bead4394d54221b1f80765732b39c866196bda91c0cc547b18dcbddf46ef7",
    (37, "melanin_tone_c2_v1"):             "26d56f17078172fd402a3e7bfa2df82cd44e592daecef680167c70edb491d6e3",
    (38, "melanin_tone_c2_v1"):             "0ebcee9de614611149f53e1a5e7c57b09e5930f469b497855b9ab339d6eca541",
    (36, "af_pro_tune_c2_v1"):              "b2c773d7afe2c11e48440319a6773bd5873a241b752e2cfdac98113fd2ff878b",
    (37, "af_pro_tune_c2_v1"):              "f9568ec6142a71b6f3ac674e0b560c1f434424959ec39d54e29d5a43b669a34b",
    (38, "af_pro_tune_c2_v1"):              "e750961effb88de24599839485bb9984b3a377499d6d32ee5ffc4c21c707564d",
    # Wave 40.0 (Opt-In): USB-C UAC2 Digital Wireless Mic (0x0269, UX_SRC=49), Optical QR Labs (0x026A, UX_SRC=50), Native SRT + PIN Browser Monitor (0x040B, UX_SRC=51), True Anamorphic IBIS Directional Scaling (relocated Gold Radio-List 0x040D/0x05ADE0D8, UX_SRC=52)
    (36, "usb_audio_mic_c2_v1"):            "f1cb7585d3b859a659a53f9abae211483291443338250e00408e9cbb4befdb28",
    (37, "usb_audio_mic_c2_v1"):            "c991e426f47c20178d99e2e9b930a62bc8a9d0b502ab0d34c26b083fc3e171ba",
    (38, "usb_audio_mic_c2_v1"):            "00e11134329eb26c1be1d32ecf01a54041ca0a586cdb10d636cdac9bdb8a2af5",
    (36, "qr_labs_c2_v1"):                  "602cd2def506dc5b2ecb0a3c3e20f472ce84d52d92bd9d6117de569436b6692f",
    (37, "qr_labs_c2_v1"):                  "f3ccd6d7a509f8bd036d22cf32ddd10d79de34c7fb57e24d0133ab1795e98113",
    (38, "qr_labs_c2_v1"):                  "53b3a2f9cf9ca85645fa51f245d37ead23e15b2d4797f1122a6f3781f3e15f27",
    (36, "srt_stream_c2_v1"):               "4679708400d79fb479fb3175dbe95efa27e120be873553798fdff39d4db79579",
    (37, "srt_stream_c2_v1"):               "873dfbd00aa03ae9d972fb34c68d5e6c0533e5513e49df18be9e898169ce1030",
    (38, "srt_stream_c2_v1"):               "bb892496194dd4e4516777a58137d12f5035e56b071ca3ee39e9983af0ef41f7",
    (36, "anamorphic_ibis_c2_v1"):          "18b53644e9cc0f6c2a260660ed80ab752ce93d38efb1a078ae413ddaba37ee35",
    (37, "anamorphic_ibis_c2_v1"):          "f98083dc26d32d13f3eae3e6bb76bc23843504d3ab38a08fac293b7967bdfbcf",
    (38, "anamorphic_ibis_c2_v1"):          "5a9d364e89e2965e746c0f52b98995d92e6a5d90ac754abd88a5edd067660041",
    # Wave 43.0: Default-ON Live REC Focus Magnifier (0x059F @ 0x05AB4BC8, G01 #17, 200 B AP cave 0x01654800, NATV_SRC=56) + Opt-In Frontier TC Jam-Sync (0x026C, G04 #15, NATV_SRC=57), FreeD D1 60Hz VP + camdkit (0x03F9, G04 #16, NATV_SRC=58), & USB-C MIDI FIZ Deck (0x0319, G04 #17, NATV_SRC=59)
    (36, "rec_mag_c2_v1"):                  "e10e47087141a666f4967892412ee9e108e39ec61584622f96ee3309fda9de66",
    (37, "rec_mag_c2_v1"):                  "a2d1f5fc76ae6fb1ad032a88ee2e202a329e4ad14ecb90d8addfff15e99205d3",
    (38, "rec_mag_c2_v1"):                  "fb4fff8ad9ced487bea61730034072e714f9eebb94c68f339270160fc4fd9752",
    (36, "tc_jamsync_c2_v1"):               "3d86276d02011bcec659b5eea649144fc12b1357d684e07cf6faf8e985dd0998",
    (37, "tc_jamsync_c2_v1"):               "27aa0e36bfbcd715a61224134868af393534bf1385a3cce91fcb1225f3abbe01",
    (38, "tc_jamsync_c2_v1"):               "007aa11ff2a1f77dfce84d95ff8e168fa49155dc2cccd3c4d915189007281d62",
    (36, "freed_vp_c2_v1"):                 "6660adc1ff2f85835ae153f2dc539045be27113d24c2be83b8ffb7a0494fd5e8",
    (37, "freed_vp_c2_v1"):                 "1819f306d8c319a05c3e5284a06bb5c89b7e61e4c82ca466252d065ed142b771",
    (38, "freed_vp_c2_v1"):                 "a38e0938ac79d13d9264d618990b8a49135a304c40f1982a01f7adac58f8dc93",
    (36, "midi_fiz_c2_v1"):                 "a8bd21b45a654d82a25eef54552275def3daae39b0392a2e897a636e8cca5a75",
    (37, "midi_fiz_c2_v1"):                 "72f6a00bcd22f0239915711aa6ea7de39b2bee14ef5db9e976debc7454d65bc4",
    (38, "midi_fiz_c2_v1"):                 "748d781e5354c64a137bc909ef490fb846b6a46c688b0d7b9dcf822e851de11d",
    # Wave 44.0: Opt-In Direct Bluetooth Instax Link Instant Printer (0x02A8 @ 0x05AD0970, G04 #18, libbsa.so BLE GATT Client + pure-integer JPEG, NATV_SRC=60)
    (36, "instax_print_c2_v1"):             "f86f3b328c7933fffc69eecb13f3f407bda2f1bd8ea7f37a94d9f57c0bd8f9f1",
    (37, "instax_print_c2_v1"):             "03e462969c2bca08d0ba22c76a2bf64c3515e1d2ad5cbfcdbd2e6f8ca28bffee",
    (38, "instax_print_c2_v1"):             "14a880866b00da9ed7b8a2907e823c02c4072b0e94ccd9e35f9cad8e6326e586",

    # Wave 45.0: Zero-BKID Pre-Capture CP Hook (precap_ts_cp_c2_v1), Standalone --heal-bkid Sanitizer (heal_bkid_c2_v1), & /tmp_wbshd RAM Super-Loader (super_loader_c2_v1)
    (16, "heal_bkid_c2_v1"): "fe76183271e3d4f4f3ebd6093d3c9057f469cc9c069fc9b3c4366f6a3c73b50d",
    (16, "precap_ts_cp_c2_v1"):              "c18d2ff2b92ca6e0001a60eeda0230f3051d3b40c94185f519790dc853635f27",
    (17, "heal_bkid_c2_v1"): "632212e25dbe4a12d972d2e7da2288cbb0114a6d448ef3b46d88ac4b00543ade",
    (17, "precap_ts_cp_c2_v1"):              "89c20dcaa2070b002619c7bc1aa0d3a466faa41d8eb91e2dbafa196440195a43",
    (37, "super_loader_c2_v1"): "cafbfa2480196e3853e6325f3d09a50ccca69d81fa278f37484336f6026322af",
    # Wave 46/49/51: Opt-In Rolling Shutter & HW Horizon Lock Suite — Lab Low-RS 9.75 ms FF 4K / 6.50 ms FF HD (--lab-lowrs), Open Gate RTMD Vertical Fix + 1.04x/1.06x Gyro RS-Skew + HW Gyro Horizon Lock +-10/15 deg (--rs-gyro), & 7-Row Rolling Shutter Lab Menu with zero-NVRAM auto-Active Movie SteadyShot & auto-restore (Cinema Lab G03 #9 & Tab 2 G10 didx=0x0164)
    (16, "low_rs_cp_c2_v1"):                "d6b3e7c77104801df3c17cf9f1b16e4fd9c47f0079815bbb8303ef2991b81ad7",
    (17, "low_rs_cp_c2_v1"):                "e6d39cd7d6febbb800fd13618fab16916c5e2d640a963688b97995a623d0e09d",
    (16, "rs_gyro_rtmd_cp_c2_v1"):          "33ee1e42d542988d4dd99c0441002d3cd0781f1880955b73031155da8510c216",
    (17, "rs_gyro_rtmd_cp_c2_v1"):          "b4cf1f149af6a094dc17b0bcac078b956aa0f17a2d42edb9665d7848f6e90bdc",
    (36, "rs_lab_menu_c2_v1"):              "b5e5a54e6a28e82fce5233e8c9e33a4342c66ababf8908dd9b53794717a23d99",
    (37, "rs_lab_menu_c2_v1"):              "a3b86a94a20530ac6384fd585b6d2dedc6d16b9a9b60eaa95e53c8cd961c339b",
    (38, "rs_lab_menu_c2_v1"):              "3335ff24d01af86706ac0ae2213fb1a58c033337ae7626438c192c8c36497dae",
    # Wave 47/48: Opt-In Direct External USB-C SSD Movie Recording + Sony Beets 5V/900mA Host/VBUS Activation + exFAT Benchmark + Safe Eject (--usb-ssd, Tab 7 G13 didx=0x045E, 0 B RX cave, 0 NAND/NVRAM)
    (36, "usb_ssd_rec_c2_v1"):              "e8a1b4328c7f461a78007e536c7aa426fbfb1046426a207b76a4af0b2ce7088c",
    (37, "usb_ssd_rec_c2_v1"):              "a845e19b5051ae944c9f35ef05941d0124f1627b6d5d851d430d730a8117845b",
    (38, "usb_ssd_rec_c2_v1"):              "67ccb6db2dec58eaec89533c473c0b6c8650be475d1c98d6ea4eb0536ee928d6",
    # Wave 48: Default-ON Anamorphic Video Auto-Desqueeze (tkhd display aspect in libmpr.so, 100% pass-through when De-Squeeze Off, L18/19/20, --no-tkhd-dsq)
    (18, "tkhd_dsq_c2_v1"):                 "ac7eac1ed6a9ebc6acd2ff3a411e22e623243ed13516d9121241a9c123c9bbc1",
    (19, "tkhd_dsq_c2_v1"):                 "0866a4570c3a5260a8e3d9cbc0180f728158ab64657807d730b2ea1a651de707",
    (20, "tkhd_dsq_c2_v1"):                 "bf2c98dc44f7f98e1be6a405b63de4f90303f4f9faf48d99f69bc3c70ed41161",
    # Wave 49: Default-ON Flagship Sleepers Pack — 7 Verified Native Unlocks (PP7/8/9, Gamma Disp Assist S-Log2, Release Lag, Power Zoom Speed+Fn/CK, FTPES/SFTP, USB Auto, Bg Defocus & Step Zoom CKs; L18/19/20, --no-flagship-sleepers)
    (18, "flagship_sleepers_c2_v1"):        "de517d59b340bed39263de5540b97704cdaeb1bc50e3a870187cde272ed7599b",
    (19, "flagship_sleepers_c2_v1"):        "440d1e823b5af9404dff3ab2e46e77c4152f0988ce9ce4344fb1c349afc6d768",
    (20, "flagship_sleepers_c2_v1"):        "bae6ebfddd02b406f774d3ae2bb98526f8aa49058e79b3540784b92b0129ce6e",
    # Wave 49/51: Opt-In Live Touch-Drag Split-Screen LUT / Film Look Compare (--split-lut, Cinema Lab G03 #11 & Tab 2 G06 didx=0x0133/0x05A44108, 10%..90% capacitive LCD wipe + frameless divider ticks, 0 B RX cave, 0 NAND/NVRAM)
    (36, "split_lut_c2_v1"):                "002399831c7f7e344106e3147d9fcef0ec9b3d6bcd5528e49f7579cd5de0996a",
    (37, "split_lut_c2_v1"):                "fa7dd891801219196276d15871be16426ff599ac16d848ed563d76e2257dbc55",
    (38, "split_lut_c2_v1"):                "4f89eb7c8409f515a7f48f74f73450b69e134e0cb1254be57b96ee6d1a1cc504",
    # Wave 50/51: Opt-In In-Camera Video Pre-Record / Cache Rec 3s/5s/10s Rolling MJPEG + 48 kHz PCM + SMPTE TC .MOV (--cache-rec, Cinema Lab G03 #12 & Tab 2 Media G01 didx=0x00C0/0x05A8D7F8, Cinema Line PRE 3S/5S/10S safe-zone indicator, 0 B RX cave, 0 NAND/NVRAM)
    (36, "cache_rec_c2_v1"):                "9d10f1231689de65159a6daaa51eee84636d6f27e1b3bb9fc27a3e407368ca8f",
    (37, "cache_rec_c2_v1"):                "06bc42a8b3c46d9bdb4b271569fe810c2b0885b2194e926160fa5bb7dc9dd281",
    (38, "cache_rec_c2_v1"):                "219edb7284363ac9d49eb05586ad0a036ca82c642fe1091bacdbdf8c321f4b85",
    # Wave 50/51: Opt-In RX1R III / Leica Q3 Lossless Digital Teleconverter 1.0x/1.4x (16.8MP)/2.0x (8.3MP) (--step-crop, Cinema Lab G03 #13 & Tab 2 G00 didx=0x00B1/0x059F91D0, clean Leica/RX1R optical framelines + C2/Delete hold 1.4x<->2.0x cycle, 0 B RX cave, 0 NAND/NVRAM)
    (36, "step_crop_c2_v1"):                "5bcefc676e567ec14002b38e3fed5e7af84b849117b48aea1c236f5c254bdfd6",
    (37, "step_crop_c2_v1"):                "afc62f3c9dc9f26836f0171ff85060b68cf90e40f75d8ae7f7aef764673fb0a4",
    (38, "step_crop_c2_v1"):                "247e0239bcdd0ff8a526026d3d1f70a8f71d1b0386a6e301a6502165611cbf2c",
}


HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
RECOVERY_NONCE_RE = re.compile(r"^[0-9a-f]{16,64}$")
PAL_ONLY_MODES = ("6.1k", "6.5k", "5.7k-4x3")
HIGH_RES_MODES = ("multi", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3")
PRO_BITRATE_MODES = ("4k", "menus-only")
OPEN_GATE_MODES = ("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3")
MODE_CHOICES = OPEN_GATE_MODES + ("shutter-only", "menus-only", "verify-subset")
TELEMETRY_DESIGNS = tuple(sorted(d for (lv, d) in CUSTOM_PINS if lv == 36))
TELEMETRY_CHOICES = ("all",) + TELEMETRY_DESIGNS


def build_telemetry_plan(family: str) -> list:
    """Return all 61 Wave 50 read-only Level 36 telemetry check steps for `family` (NTSC or PAL)."""
    og_design = "og_menu_pal_c2_v1" if family == "PAL" else "og_menu_c2_v1"
    order = (
        (og_design,                  f"Read-only L36 telemetry: 6-Mode Open Gate Switcher + UVC 16:9 Safe Guard ({family})"),
        ("ff60p_menu_c2_v1",         "Read-only L36 telemetry: Live FF 4K 60p Switcher (CP 0x00117000)"),
        ("dsqmenu_c2_v2",            "Read-only L36 telemetry: Universal EVF/LCD/HDMI De-Squeeze Display v2 (Playback toggle + DMYL yield)"),
        ("mlut_ram_c2_v1",           "Read-only L36 telemetry: Spectral Hardware 3D-MLUT v4 (11 built-ins + 16-slot pool, 27 rows)"),
        ("focus_rack_c2_v1",         "Read-only L36 telemetry: 1:1 Punch-In + Focus Rack + Hyperfocal Lock + AF Limiter A-B"),
        ("frame_guides_c2_v1",       "Read-only L36 telemetry: Dual-Aspect Frame Guides, NEON Matte & Composition Grid (0x166)"),
        ("scope_osd_c2_v1",          "Read-only L36 telemetry: 13-Mode ARM64 NEON Scopes v4.1 (3-IPC Persistent DMM + DMYL + Auto-ETTR)"),
        ("xpan_stills_c2_v1",        "Read-only L36 telemetry: Pano Crop + Proxy-OFF/HYP/ETTR/[AF LIM] + Slate/Astro/Live-FX/Ghost Compositor"),
        ("film_rolls_c2_v1",         "Read-only L36 telemetry: Live Custom Film Rolls (61KB Bulk DMA 3.44x + 6-slot CL restore + '2BMT')"),
        ("stills_fx_c2_v1",          "Read-only L36 telemetry: 11-Row Stills Film FX + Anamorphic JPEG Auto-Desqueeze Export + Grain 0..9 + /DCIM/101CLEAN/"),
        ("pixel_shift_c2_v1",        "Read-only L36 telemetry: 100% Volatile Zero-NVRAM Pixel Shift Multi Shooting (MID 0x130)"),
        ("digital_slate_c2_v1",      "Read-only L36 telemetry: Digital TC Slate + Hours/Thermal JSON + SD Bench + Shutter-Close Guard (0x0A7)"),
        ("lcd_d65_cal_c2_v1",        "Read-only L36 telemetry: Rear LCD D65 Calibration (Panel-0 23-slot LUTs, 0x138)"),
        ("precap_timeshift_c2_v1",   "Read-only L36 telemetry: Native CP Pre-Capture Timeshift (0.3s..1.0s S1/AF-ON, 0x29A)"),
        ("evf_auto_debounce_c2_v1",  "Read-only L36 telemetry: EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce (0x02B)"),
        ("cinema_textures_c2_v1",    "Read-only L36 telemetry: ARRI-Style Optical Cinema Textures (decoupled YKNR/CAMNRS/LFNR/YAP + DMYL, 0x0454)"),
        ("astro_macro_lab_c2_v1",    "Read-only L36 telemetry: Astro & Macro Lab (>30s Bulb + DoF Focus Stacker + 650nm Star HFR, 0x0057)"),
        ("film_fx_live_c2_v1",       "Read-only L36 telemetry: Live Film FX (ARM64 NEON Wide-Radius Halation + 35mm Grain Preview, 0x0110)"),
        ("motion_lab_c2_v1",         "Read-only L36 telemetry: Motion Lab (Smooth Reflection + Holy-Grail Timelapse + 1/12800s + libInfraFsys.so SD Fix, 0x044B)"),
        ("bt_mic_c2_v1",             "Read-only L36 telemetry: Wave 28 Relocated BT Wireless Mic (BSA SPP Auto-Heal + BTAB 0x46BF00, 0x0011)"),
        ("raw_stack_c2_v1",          "Read-only L36 telemetry: Wave 48 RAW NR Stack v3 NEON + 14-Bit Live Digital ND4-ND64 + HDR/Pixel Shift (/DCIM/104CDNG/, 0x043E)"),
        ("ghost_overlay_c2_v1",      "Read-only L36 telemetry: Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE (0x02A5)"),
        ("pro_audio_lab_c2_v1",      "Read-only L36 telemetry: Wave 49 Pro Audio Lab + Safety -12 dB Track & Peak Limiter + VU/Phase/LTC (G02 #16, 0x03B4)"),
        ("cinema_vitals_c2_v1",      "Read-only L36 telemetry: Wave 31 Cinema Vitals + 2-Axis Level + 48C Thermal Shield + Black-Box CSV (G02 #17, 0x03B7)"),
        ("cine_fiz_cue_c2_v1",       "Read-only L36 telemetry: Wave 31 4-Point Programmable Cine FIZ Cue Sequencer (G02 #18, 0x03B5)"),
        ("session_snap_c2_v1",       "Read-only L36 telemetry: Wave 31 SD-Card Session Snapshot (22-Peer State Restore, G01 #14, 0x0170)"),
        ("hw_cinema_ctrl_c2_v1",     "Read-only L36 telemetry: Wave 32.3 Hardware Cinema Control (Front Tally LED + Bokeh Hybrid Shutter + Thermal Dim + 120Hz EVF, G01 #15, 0x0174)"),
        ("shutter_sound_c2_v1",      "Read-only L36 telemetry: Wave 40.0 Custom Electronic Shutter Sounds + Row 6 Dial Switch SFX (/dev/mmcaa SD WAV, G02 #18, 0x016F)"),
        ("vertical_ntsc_c2_v1",      "Read-only L36 telemetry: Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup (0x0418)"),
        ("ddx_badpixel_c2_v1",       "Read-only L36 telemetry: Wave 33.0 Bad-Pixel DDX Defective-Pixel Remapper (G03 #1, 0x02A3)"),
        ("auto_recog_c2_v1",         "Read-only L36 telemetry: Wave 33.0 Auto Subject AI Auto-Recognition (G03 #2, 0x00A8)"),
        ("focus_hold_c2_v1",         "Read-only L36 telemetry: Wave 33.0 Focus-Hold Pro AF Lock & Smart Trigger (G03 #3, 0x0268)"),
        ("ultra_hdr_c2_v1",          "Read-only L36 telemetry: Wave 33.0 ISO 21496-1 Ultra HDR Gain Map & Playback Badge (G03 #4, 0x0175)"),
        ("ibis_assist_c2_v1",        "Read-only L36 telemetry: Wave 33.0 IBIS Stability Box & Zoom Focal Pill (G03 #5, 0x02A6)"),
        ("menu_icons_ux_c2_v1",      "Read-only L36 telemetry: Wave 33.0 Menu Icons (43 Curated) + Roll ID + Dual-DISP + Double-Tap ISO (G03 #6, 0x0171)"),
        ("lens_burst_unfilter_c2_v1","Read-only L36 telemetry: Opt-In Wave 33.0 3rd-Party Lens Unfilter & 12-Bit E-Shutter Burst Lab (G03 #7, 0x03B8)"),
        ("arcade_optin_c2_v1",       "Read-only L36 telemetry: Opt-In Wave 34.0 Camera Arcade Suite (G03 #8, 0x0172, hideCpWidget clarity)"),
        ("raw_video_c2_v1",          "Read-only L36 telemetry: Opt-In Wave 40.0 Path A Continuous 24p Internal Bayer RAW Video (0x0296, /dev/pcidma + NEON LJ92 + /dev/mmcaa MLV v2.0)"),
        ("bt_a2dp_mon_c2_v1",        "Read-only L36 telemetry: Opt-In Wave 40.0 Wireless BT A2DP Headphone Monitoring (0x0294, 48 kHz PCM -> SBC via libbsa.so)"),
        ("bt_earbud_mic_c2_v1",      "Read-only L36 telemetry: Opt-In Wave 40.0 Direct BT Earbuds Wireless Mic (0x02A4, bsa_server H4/eSCO + mSBC/CVSD -> BTAB)"),
        ("field_triggers_c2_v1",     "Read-only L36 telemetry: Opt-In Wave 40.0 Trap Focus / Motion / Lightning / Audio Clap Field Triggers (0x03FA)"),
        ("vintage_lens_c2_v1",       "Read-only L36 telemetry: Opt-In Wave 40.0 Vintage Manual Lens Sharpness Bar & 8-Slot Auto-IBIS Bank (0x0440)"),
        ("wifi_gallery_c2_v1",       "Read-only L36 telemetry: Opt-In Wave 40.0 PIN-Gated On-Camera Wi-Fi Browser Gallery & Volatile .cube Uploader (0x026B)"),
        ("apple_live_photo_c2_v1",   "Read-only L36 telemetry: Opt-In Wave 40.0 Full-Frame Apple Live Photo Paired JPEG + 1.5s .MOV (0x0280)"),
        ("face_af_burst_c2_v1",      "Read-only L36 telemetry: Opt-In Wave 40.0 Face-Only Video AF Hold & Smart Burst Buffer Throttle (0x0291)"),
        ("melanin_tone_c2_v1",       "Read-only L36 telemetry: Opt-In Wave 40.0 Real-Tone Melanin Cinema Lab — MST 1-10 False Color + 4 Spectral MLUTs + Spot Meter (0x028F)"),
        ("af_pro_tune_c2_v1",        "Read-only L36 telemetry: Opt-In Wave 38.0 AF Pro & Melanin-Safe Face AE Tuning + Dual-Read Lock Telemetry (0x00A1)"),
        ("usb_audio_mic_c2_v1",      "Read-only L36 telemetry: Opt-In Wave 39.0 USB-C UAC2 Digital Wireless Mic (snd-usb-audio.ko -> BTAB 0x40146BF00, 0x0269)"),
        ("qr_labs_c2_v1",            "Read-only L36 telemetry: Opt-In Wave 39.0 Optical QR Sync & On-Screen Crew QR Renderer (GF(256) RS + libObj OSD, 0x026A)"),
        ("srt_stream_c2_v1",         "Read-only L36 telemetry: Opt-In Wave 39.0 Native Hardware SRT (:9000 AES-128) + PIN-Gated Browser Monitor (:8089, 0x040B)"),
        ("anamorphic_ibis_c2_v1",    "Read-only L36 telemetry: Opt-In Wave 40.0 True Anamorphic IBIS Directional Scaling + 90deg Vertiscope Auto-Sync (0x040D)"),
        ("rec_mag_c2_v1",            "Read-only L36 telemetry: Wave 43.0 Live Focus Magnifier During Active Movie REC (G01 #17, 0x059F, 200 B AP cave 0x01654800)"),
        ("tc_jamsync_c2_v1",         "Read-only L36 telemetry: Opt-In Wave 43.0 Dual-Mode Studio Timecode Jam-Sync (3.5mm LTC + UDP :9042 + TOD, G04 #15, 0x026C)"),
        ("freed_vp_c2_v1",           "Read-only L36 telemetry: Opt-In Wave 43.0 Native FreeD D1 60Hz VP Tracker + SMPTE RIS camdkit Logger (G04 #16, 0x03F9)"),
        ("midi_fiz_c2_v1",           "Read-only L36 telemetry: Opt-In Wave 43.0 Zero-Motor USB-C MIDI/HID Cinema FIZ Deck (G04 #17, 0x0319)"),
        ("instax_print_c2_v1",       "Read-only L36 telemetry: Opt-In Wave 44.0 Direct Bluetooth Instax Link Instant Printer (G04 #18, 0x02A8, libbsa.so BLE GATT)"),
        ("split_lut_c2_v1",          "Read-only L36 telemetry: Opt-In Wave 49.0 Live 50/50 Split-Screen LUT / Film Look Compare (Tab 2 G06, 0x0133/0x05A44108, NATV_SRC=63)"),
        ("cache_rec_c2_v1",          "Read-only L36 telemetry: Opt-In Wave 50.0 In-Camera Video Pre-Record / Cache Rec 3s/5s/10s Rolling MJPEG + 48 kHz PCM + SMPTE TC .MOV (Tab 2 Media G01, 0x00C0/0x05A8D7F8, NATV_SRC=62)"),
        ("step_crop_c2_v1",          "Read-only L36 telemetry: Opt-In Wave 50.0 Digital Teleconverter / Step Crop Shooting 1.0x/1.4x (16.8MP)/2.0x (8.3MP) Lossless MCU JPEG (Tab 2 G00, 0x00B1/0x059F91D0, NATV_SRC=64)"),
        ("cinema_lab_label_c2_v1",   "Read-only L36 telemetry: Wave 44.0 4-Group Cinema Lab Hub (G01 Video 17 + G02 Tools 18 + G03 Pro Lab 13 + G04 Frontier 18 auto-hide, Cont008=18)"),
        ("film_recipes_c2_v1",       "Read-only L36 telemetry: Fuji/Leica/Kodak Film Recipes incl. CineStill 800T 3200K"),
    )
    return [(36, d, CUSTOM_PINS[(36, d)], "level3638", what) for d, what in order]


def extract_telemetry_lines(raw_text: str) -> list:
    """Extract concise verdict, block/dw[], and Wave 15 telemetry lines from a Level 36 result file."""
    prefixes = (
        "== level 36 verdict:",
        "block in place",
        "no block in place",
        "data words:",
        "dw[",
        "scope telemetry:",
        "scope worker:",
        "scope diag:",
        "scope prc:",
        "frame_guides:",
        "focus state:",
        "mlut ",
        "sites:",
    )
    out = []
    for raw in raw_text.splitlines():
        s = raw.strip()
        if any(s.startswith(p) for p in prefixes):
            out.append(s)
    return out


def _snapshot_ct6_dirs(private_dir: Path) -> set[str]:
    if not private_dir.is_dir():
        return set()
    return {p.name for p in private_dir.iterdir() if p.is_dir() and p.name.startswith("CT6_")}


def _newest_ct6_session_dir(private_dir: Path, *, after_names: set[str] | None = None) -> Path | None:
    if not private_dir.is_dir():
        return None
    cands = [
        p for p in private_dir.iterdir()
        if p.is_dir() and p.name.startswith("CT6_") and (after_names is None or p.name not in after_names)
    ]
    if not cands:
        return None
    return sorted(cands, reverse=True)[0]


def _newest_ct6_result_file(private_dir: Path, *, after_names: set[str] | None = None) -> Path | None:
    if not private_dir.is_dir():
        return None
    for folder in sorted(
        (
            p for p in private_dir.iterdir()
            if p.is_dir() and p.name.startswith("CT6_") and (after_names is None or p.name not in after_names)
        ),
        reverse=True,
    ):
        cand = folder / "readcheck_result.txt"
        if cand.is_file():
            return cand
    return None


def _verify_single_ct6_manifest(
    session_dir: Path | None,
    *,
    require_result: bool = True,
) -> tuple[bool, str]:
    if session_dir is None or not session_dir.is_dir():
        return False, "no new CT6 session directory was created by this run"
    mpath = session_dir / "manifest.json"
    if not mpath.is_file():
        return False, f"missing manifest.json in {session_dir.name}"
    try:
        m = json.loads(mpath.read_text(encoding="utf-8"))
    except Exception as exc:
        return False, f"malformed manifest.json in {session_dir.name}: {exc}"
    if m.get("status") != "completed":
        return False, f"session {session_dir.name} status={m.get('status')!r} != 'completed'"
    ct6 = (m.get("results") or {}).get("ct6") or {}
    if ct6.get("library_on_camera_after") is not False:
        return False, f"session {session_dir.name} did not confirm /tmp/jiritsu/libJit.so removal (library_on_camera_after={ct6.get('library_on_camera_after')!r})"
    if require_result:
        if ct6.get("result_found") is not True:
            return False, f"session {session_dir.name} did not capture readcheck_result.txt"
        res_f = ct6.get("result") or {}
        if res_f.get("complete") is not True:
            return False, f"session {session_dir.name} readcheck_result.txt incomplete"
    return True, f"session {session_dir.name} completed cleanly"


def _resolve_recovery_nonce(args) -> str | None:
    raw = getattr(args, "recovery_nonce", None)
    if raw is None or str(raw).strip() == "":
        raw = os.environ.get("A7CII_RECOVERY_NONCE", "").strip()
    if not raw:
        return None
    s = str(raw).strip()
    if not RECOVERY_NONCE_RE.fullmatch(s):
        raise SystemExit(
            "STOPPED: --recovery-nonce / A7CII_RECOVERY_NONCE must be 16-64 lowercase hex characters. Nothing was sent."
        )
    return s


LAB_WAKE_HEAL_FLAGS = (
    "lab_allfps",
    "lab_6k30p_scope",
    "lab_scope120p",
    "lab_sq240p",
    "lab_58k_50p",
    "lab_lowrs",
    "lab_og30p_4k",
    "lab_scope30p_12b",
    "lab_og1080_120p",
    "lab_og1080_hfr",
    "lab_gate3_pal50",
)


def _is_lab_wake_heal_eligible(args) -> bool:
    """Return True when `args` selects one of the union-covered Lab CP modes (incl. scope120p & sq240p)."""
    if getattr(args, "mode", None) != "menus-only":
        return False
    return any(bool(getattr(args, k, False)) for k in LAB_WAKE_HEAL_FLAGS)


def _wake_heal_family(args) -> str | None:
    """Return 'NTSC', 'PAL', or 'LAB' if Wake-Heal auto-activates for `args`, else None."""
    if getattr(args, "no_wake_heal", False):
        return None
    if args.no_xpan:
        return None
    if _is_lab_wake_heal_eligible(args):
        return "LAB"
    if (
        args.mode != "multi"
        or args.no_dsq
        or getattr(args, "no_focusmap_og", False)
        or args.no_cineei
        or getattr(args, "no_ff60p", False)
    ):
        return None
    family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
    lab_2f = bool(getattr(args, "lab_ff60p_2f", False))
    other_gate = any(
        bool(getattr(args, k, False))
        for k in (
            "lab_ff60p", "lab_ff60p_og32", "lab_pal50_ff", "lab_ff60p_2a", "lab_ff60p_dual",
            "lab_ff60p_2d", "lab_ff60p_2d_4336", "lab_ff60p_2e", "lab_ff60p_baseline",
            "highfps_scope", "lab_scope120p", "lab_allfps", "lab_6k30p_scope", "lab_sq240p", "lab_58k_50p", "lab_lowrs", "lab_og1080_hfr", "lab_og1080_120p",
            "lab_gate3_pal50", "lab_og30p_4k", "lab_scope30p_12b", "lab_raw_video",
        )
    )
    if family == "NTSC" and lab_2f and not other_gate:
        return "NTSC"
    if family == "PAL" and not lab_2f and not other_gate:
        return "PAL"
    return None


def validate_cli_args(args) -> None:
    if getattr(args, 'probe_identity', False) and getattr(args, 'probe_build_diff', False):
        raise SystemExit('STOPPED: --probe-identity and --probe-build-diff cannot be combined in one invocation.')
    family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
    if args.clear_result and not HEX64_RE.match(args.clear_result):
        raise SystemExit("--clear-result must be a 64-character hex SHA-256. Nothing was sent.")
    if args.remove_library and not HEX64_RE.match(args.remove_library):
        raise SystemExit("--remove-library must be a 64-character hex SHA-256. Nothing was sent.")
    _resolve_recovery_nonce(args)
    if args.si and args.si_hevc:
        raise SystemExit("Pass either --si or --si-hevc, not both. Nothing was sent.")
    if (args.si or args.si_hevc) and args.mode != "5.7k":
        raise SystemExit("--si and --si-hevc are only valid with --mode 5.7k. Nothing was sent.")
    if args.legacy_4k and args.mode != "4k":
        raise SystemExit("--legacy-4k is only valid with --mode 4k. Nothing was sent.")
    if args.pro_bitrate and args.mode not in PRO_BITRATE_MODES:
        raise SystemExit(
            "--pro-bitrate (bitrate_4k_pro_c2_v1) is strictly valid ONLY with --mode 4k or --mode menus-only. "
            "--mode multi already natively includes 4K Pro Bitrate (200M L5.2 / 280M / 150M) + 5.7K/6.9K 300M & 190M + "
            "stock 16M 10-bit HEVC L4.1 Proxy (do not pass --pro-bitrate); >4K modes use their own 300M profiles. Nothing was sent."
        )
    if args.hevc25 and args.hevc30:
        raise SystemExit("Pass either --hevc25 (PAL 25p) or --hevc30 (NTSC 30p), not both. Nothing was sent.")
    if args.mode == "verify-subset":
        for bad_flag in (
            "hevc25", "hevc30", "precap", "unlock_lang", "force_english",
            "tune_grain", "imola_master", "bt_mic", "bt_a2dp", "bt_earbud_mic",
            "field_triggers", "vintage_lens", "wifi_gallery", "apple_live_photo",
            "face_af_burst", "melanin_lab", "af_pro", "usb_mic", "qr_labs",
            "srt_monitor", "anamorphic_ibis", "tc_jamsync", "freed_vp", "midi_fiz",
            "instax_print", "rs_gyro", "usb_ssd", "split_lut", "cache_rec", "step_crop", "unfilter_lens", "arcade", "af_spot",
            "lab_pal50_ff", "lab_ff60p", "lab_ff60p_2a", "lab_ff60p_dual",
            "lab_ff60p_2d", "lab_ff60p_2d_4336", "lab_ff60p_2e", "lab_ff60p_2f",
            "lab_ff60p_og32", "lab_ff60p_baseline", "lab_lowrs", "lab_wake_heal",
        ):
            if getattr(args, bad_flag, False):
                raise SystemExit(
                    f"--{bad_flag.replace('_', '-')} is not valid with --mode verify-subset "
                    "(2-step L18+L36 verification subset). Nothing was sent."
                )
    if args.hevc25:
        if args.mode == "shutter-only":
            raise SystemExit("--hevc25 is not valid with --mode shutter-only. Nothing was sent.")
        if family != "PAL":
            raise SystemExit("--hevc25 requires PAL (pass --pal or use a PAL-only mode; for NTSC 30p HEVC use --hevc30). Nothing was sent.")
        if args.mode == "6.5k":
            raise SystemExit("--hevc25 is incompatible with --mode 6.5k (6.5K records 4:2:0 8-bit 100M). Nothing was sent.")
        if args.si or args.si_hevc:
            raise SystemExit("--hevc25 cannot be combined with --si or --si-hevc. Nothing was sent.")
    if args.hevc30:
        if args.mode == "shutter-only":
            raise SystemExit("--hevc30 is not valid with --mode shutter-only. Nothing was sent.")
        if family != "NTSC":
            raise SystemExit("--hevc30 requires NTSC (do not pass --pal or use PAL-only modes; for PAL 25p HEVC use --hevc25). Nothing was sent.")
        if args.si or args.si_hevc:
            raise SystemExit("--hevc30 cannot be combined with --si or --si-hevc. Nothing was sent.")
    if args.precap:
        if args.mode == "shutter-only":
            raise SystemExit("--precap is not valid with --mode shutter-only. Nothing was sent.")
        if not args.no_sleepers:
            raise SystemExit(
                "--precap requires --no-sleepers (precap_ui_c2_v1 and sleeper_pack_c2_v1 share "
                "appFw.so:ld 0x5a595f4 parent container 'Selection/Memo Shot'). Nothing was sent."
            )
    highfps_scope = bool(getattr(args, "highfps_scope", False))
    lab_scope120p = bool(getattr(args, "lab_scope120p", False))
    lab_allfps = bool(getattr(args, "lab_allfps", False))
    lab_6k30p_scope = bool(getattr(args, "lab_6k30p_scope", False))
    lab_sq240p = bool(getattr(args, "lab_sq240p", False))
    unlock_lang = bool(getattr(args, "unlock_lang", False))
    force_english = bool(getattr(args, "force_english", False))
    if unlock_lang and force_english:
        raise SystemExit("Pass either --unlock-lang or --force-english, not both (both share Setup -> Language leaf 0x059C1A50). Nothing was sent.")
    if (unlock_lang or force_english) and args.mode == "shutter-only":
        raise SystemExit("--unlock-lang and --force-english are not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "putback", False) and getattr(args, "telemetry", None):
        raise SystemExit("--putback cannot be combined with --telemetry. Nothing was sent.")
    lab_og1080_hfr = bool(getattr(args, "lab_og1080_hfr", False))
    lab_og1080_120p = bool(getattr(args, "lab_og1080_120p", False))
    lab_gate3_pal50 = bool(getattr(args, "lab_gate3_pal50", False))
    lab_og30p_4k = bool(getattr(args, "lab_og30p_4k", False))
    lab_scope30p_12b = bool(getattr(args, "lab_scope30p_12b", False))
    lab_58k_50p = bool(getattr(args, "lab_58k_50p", False))
    lab_raw_video = bool(getattr(args, "lab_raw_video", False))
    lab_lowrs = bool(getattr(args, "lab_lowrs", False))
    rs_gyro = bool(getattr(args, "rs_gyro", False))
    if highfps_scope and args.mode != "menus-only":
        raise SystemExit(
            "--highfps-scope (Mode A S35 4K 2.4:1 @ 50p/60p) requires --mode menus-only "
            "(highfps_scope_cp/file share SyncRCCalc 0xc2f400 and libmpr 0x2e4700 with Open Gate modes; "
            "standard --mode multi preserves stock 4K 50p/60p 2160 parity). Nothing was sent."
        )
    if lab_scope120p and args.mode != "menus-only":
        raise SystemExit(
            "--lab-scope120p (Wave 22 Non-Licensed 100% FF 2.40:1 CinemaScope @ 119.88p/100p) requires --mode menus-only "
            "(scope120p_cp/file share cpapp RX cave 0x00c2f400..0x00c2fbf0 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
        )
    if lab_allfps and args.mode != "menus-only":
        raise SystemExit(
            "--lab-allfps (Wave 30 Unified All-FPS 3:2 Open Gate: 24/25p + 29.97p + 50/59.94p + 100/119.88p) requires --mode menus-only "
            "(og_allfps_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
        )
    if lab_og1080_hfr and args.mode != "menus-only":
        raise SystemExit(
            "--lab-og1080-hfr (Wave 24 1080p 3:2 Open Gate @ 50/59.94/100p PAL) requires --mode menus-only "
            "(og1080_hfr_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
        )
    if lab_og1080_120p and args.mode != "menus-only":
        raise SystemExit(
            "--lab-og1080-120p (Wave 28 1080p 3:2 Open Gate @ 119.88p NTSC / 100p PAL, Winner A4) requires --mode menus-only "
            "(og1080_120p_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
        )
    if lab_gate3_pal50:
        if args.mode != "menus-only":
            raise SystemExit(
                "--lab-gate3-pal50 (Wave 24 Gate 3 Mode B PAL 50p 28-Blk 12-bit 2.40:1) requires --mode menus-only --pal "
                "(gate3_pal50_12b_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
            )
        if family != "PAL":
            raise SystemExit("--lab-gate3-pal50 requires --pal (PAL 50p 12-bit CinemaScope). Nothing was sent.")
    if lab_og30p_4k:
        if args.mode != "menus-only":
            raise SystemExit(
                "--lab-og30p-4k (Wave 27 4K 3:2 Open Gate @29.97p, +20.96ms, 0 V-ROI) requires --mode menus-only "
                "(og30p_4k_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
            )
        if family != "NTSC":
            raise SystemExit("--lab-og30p-4k targets NTSC 29.97p (fr=3); do not pass --pal. Nothing was sent.")
    if lab_scope30p_12b:
        if args.mode != "menus-only":
            raise SystemExit(
                "--lab-scope30p-12b (Wave 27 12-bit 4K 2.40:1 CinemaScope @29.97p, +12.23ms) requires --mode menus-only "
                "(scope30p_12b_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
            )
        if family != "NTSC":
            raise SystemExit("--lab-scope30p-12b targets NTSC 29.97p (fr=3); do not pass --pal. Nothing was sent.")
    if lab_6k30p_scope:
        if args.mode != "menus-only":
            raise SystemExit(
                "--lab-6k30p-scope (Wave 31 12-bit 6K 5760x2400 2.40:1 CinemaScope @ 29.97p, +12.23ms) requires --mode menus-only "
                "(og6k30p_scope_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
            )
        if family != "NTSC":
            raise SystemExit("--lab-6k30p-scope targets NTSC 29.97p (fr=3); do not pass --pal. Nothing was sent.")
    if lab_sq240p and args.mode != "menus-only":
        raise SystemExit(
            "--lab-sq240p (Wave 32 True 239.76p 10x NTSC 1280x544 & 200p 8x PAL 1280x720 V-ROI S&Q + Normal) requires --mode menus-only "
            "(sq240p_cp/file share cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
        )
    if lab_58k_50p:
        if args.mode != "menus-only":
            raise SystemExit(
                "--lab-58k-50p (Wave 35 5.8K 5760x2400 12-bit Unbinned PAL 50p + FF 3.5K Oversampled 1080p 50/59.94p) requires --mode menus-only --pal "
                "(og58k_50p_cp/file share cpapp RX cave 0x00c2f400..0x00c2fd64 and libmpr 0x2e4700 with Open Gate modes). Nothing was sent."
            )
        if family != "PAL":
            raise SystemExit("--lab-58k-50p requires --pal (PAL 50p 5.8K 12-bit CinemaScope). Nothing was sent.")
    if lab_raw_video and args.mode not in ("multi", "menus-only"):
        raise SystemExit(
            "--lab-raw-video (Wave 34 Path A Continuous 24p Internal Bayer RAW Video: raw_video_cp_c2_v1 + raw_video_c2_v1) "
            "requires --mode menus-only (recommended) or --mode multi "
            "(raw_video_cp_c2_v1 uses opt-in Lab CP tail 0x00C2F5C0..0x00C2F798; legacy 4k/5.7k/6.9k CP caves occupy 0x00c2f5c0). Nothing was sent."
        )
    if lab_lowrs and args.mode != "menus-only":
        raise SystemExit(
            "--lab-lowrs (Wave 46 Lab Low-Rolling-Shutter FF 4K 9.75 ms + FF HD 6.50 ms: low_rs_cp_c2_v1 + rs_lab_menu_c2_v1) "
            "requires --mode menus-only "
            "(low_rs_cp_c2_v1 uses cpapp RX cave 0x00C2F400..0x00C2FD04 and mailbox 0x00117000; ZERO av-cam/libmpr/DMM patches needed). Nothing was sent."
        )
    if int(highfps_scope) + int(lab_scope120p) + int(lab_allfps) + int(lab_6k30p_scope) + int(lab_sq240p) + int(lab_58k_50p) + int(lab_og1080_hfr) + int(lab_og1080_120p) + int(lab_gate3_pal50) + int(lab_og30p_4k) + int(lab_scope30p_12b) + int(lab_raw_video) + int(lab_lowrs) > 1:
        raise SystemExit(
            "--highfps-scope, --lab-scope120p, --lab-allfps, --lab-6k30p-scope, --lab-sq240p, --lab-58k-50p, --lab-og1080-hfr, --lab-og1080-120p, --lab-gate3-pal50, --lab-og30p-4k, --lab-scope30p-12b, --lab-raw-video, and --lab-lowrs share "
            "cpapp RX cave 0x00c2f400..0x00c2fd64 and are mutually exclusive. Nothing was sent."
        )
    lab_pal50   = bool(getattr(args, "lab_pal50_ff", False))
    lab_ff60p   = bool(getattr(args, "lab_ff60p", False))
    lab_2a      = bool(getattr(args, "lab_ff60p_2a", False))
    lab_dual    = bool(getattr(args, "lab_ff60p_dual", False))
    lab_2d      = bool(getattr(args, "lab_ff60p_2d", False))
    lab_2d_4336 = bool(getattr(args, "lab_ff60p_2d_4336", False))
    lab_2e      = bool(getattr(args, "lab_ff60p_2e", False))
    lab_2f      = bool(getattr(args, "lab_ff60p_2f", False))
    lab_og32    = bool(getattr(args, "lab_ff60p_og32", False))
    lab_base    = bool(getattr(args, "lab_ff60p_baseline", False))
    use_ff60p = lab_ff60p or lab_og32
    active_labs = (
        int(highfps_scope) + int(lab_scope120p) + int(lab_allfps) + int(lab_6k30p_scope) + int(lab_sq240p) + int(lab_58k_50p) + int(lab_og1080_hfr) + int(lab_og1080_120p) + int(lab_gate3_pal50) + int(lab_og30p_4k) + int(lab_scope30p_12b)
        + int(lab_raw_video) + int(lab_lowrs)
        + int(lab_pal50) + int(use_ff60p) + int(lab_2a) + int(lab_dual)
        + int(lab_2d) + int(lab_2d_4336) + int(lab_2e) + int(lab_2f) + int(lab_base)
    )
    if active_labs > 1:
        raise SystemExit(
            "Opt-in Lab R&D flags --highfps-scope, --lab-raw-video, --lab-lowrs, --lab-scope120p, --lab-allfps, --lab-6k30p-scope, --lab-sq240p, --lab-58k-50p, --lab-og1080-hfr, --lab-og1080-120p, --lab-gate3-pal50, --lab-og30p-4k, --lab-scope30p-12b, "
            "--lab-pal50-ff, --lab-ff60p/--lab-ff60p-og32, --lab-ff60p-2f, --lab-ff60p-2e, --lab-ff60p-2d, --lab-ff60p-2d-4336, "
            "--lab-ff60p-2a, --lab-ff60p-dual, and --lab-ff60p-baseline share cpapp RX cave 0x00c2f400..0x00c2fd64 "
            "and are mutually exclusive. Nothing was sent."
        )
    if getattr(args, "no_ff60p", False) and (
        lab_pal50 or lab_ff60p or lab_og32 or lab_2a or lab_dual
        or lab_2d or lab_2d_4336 or lab_2e or lab_2f or lab_base
    ):
        raise SystemExit(
            "--no-ff60p cannot be combined with --lab-pal50-ff or any --lab-ff60p-* engine flag "
            "(disabling ff60p_menu leaves the FF 60p/PAL 50p CP engine unreachable and disables Wake-Heal). Nothing was sent."
        )
    if getattr(args, "lab_wake_heal", False):
        if getattr(args, "no_wake_heal", False):
            raise SystemExit("--lab-wake-heal cannot be combined with --no-wake-heal. Nothing was sent.")
        if not _is_lab_wake_heal_eligible(args):
            raise SystemExit(
                "--lab-wake-heal (cp_wake_heal_lab_c2_v1) is strictly valid with --mode menus-only and one of "
                "--lab-scope120p, --lab-allfps, --lab-6k30p-scope, --lab-sq240p, --lab-58k-50p, --lab-lowrs, --lab-og30p-4k, --lab-scope30p-12b, --lab-og1080-120p, --lab-og1080-hfr, or --pal --lab-gate3-pal50 "
                "(Flagship --mode multi uses proven cp_wake_heal[_pal]_c2_v1 automatically). Nothing was sent."
            )
        if args.no_xpan:
            raise SystemExit("--lab-wake-heal requires XPAN/Pro HUD (xpan_stills_c2_v1) enabled to invoke wake_heal_tick. Nothing was sent.")
    if getattr(args, "tune_grain", False) and args.mode == "shutter-only":
        raise SystemExit("--tune-grain is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "imola_master", False) and args.mode == "shutter-only":
        raise SystemExit("--imola-master is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "imola_master", False) and getattr(args, "tune_grain", False):
        raise SystemExit(
            "--imola-master and legacy --tune-grain both patch Imola2 HEVC encoder sites in av-cam.bin "
            "and are mutually exclusive (prefer --imola-master, which is a strict superset). Nothing was sent."
        )
    if getattr(args, "bt_mic", False) and args.mode == "shutter-only":
        raise SystemExit("--bt-mic is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "bt_a2dp", False) and args.mode == "shutter-only":
        raise SystemExit("--bt-a2dp is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "bt_earbud_mic", False) and args.mode == "shutter-only":
        raise SystemExit("--bt-earbud-mic is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "field_triggers", False) and args.mode == "shutter-only":
        raise SystemExit("--field-triggers is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "vintage_lens", False) and args.mode == "shutter-only":
        raise SystemExit("--vintage-lens is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "wifi_gallery", False) and args.mode == "shutter-only":
        raise SystemExit("--wifi-gallery is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "apple_live_photo", False) and args.mode == "shutter-only":
        raise SystemExit("--apple-live-photo is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "face_af_burst", False) and args.mode == "shutter-only":
        raise SystemExit("--face-af-burst is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "melanin_lab", False) and args.mode == "shutter-only":
        raise SystemExit("--melanin-lab is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "af_pro", False) and args.mode == "shutter-only":
        raise SystemExit("--af-pro is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "usb_mic", False) and args.mode == "shutter-only":
        raise SystemExit("--usb-mic is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "qr_labs", False) and args.mode == "shutter-only":
        raise SystemExit("--qr-labs is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "srt_monitor", False) and args.mode == "shutter-only":
        raise SystemExit("--srt-monitor is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "anamorphic_ibis", False):
        if args.mode == "shutter-only":
            raise SystemExit("--anamorphic-ibis is not valid with --mode shutter-only. Nothing was sent.")
        if getattr(args, "af_spot", False):
            raise SystemExit(
                "--anamorphic-ibis cannot be combined with --af-spot "
                "(both share cpapp-b.bin RX cave 0x00C2FF40..0x00C2FF80). Nothing was sent."
            )
        if highfps_scope:
            raise SystemExit(
                "--anamorphic-ibis cannot be combined with --highfps-scope "
                "(both share cpapp-b.bin RX cave 0x00C2FF40..0x00C2FF74). Nothing was sent."
            )
    if getattr(args, "tc_jamsync", False) and args.mode == "shutter-only":
        raise SystemExit("--tc-jamsync is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "freed_vp", False) and args.mode == "shutter-only":
        raise SystemExit("--freed-vp is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "midi_fiz", False) and args.mode == "shutter-only":
        raise SystemExit("--midi-fiz is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "instax_print", False) and args.mode == "shutter-only":
        raise SystemExit("--instax-print is not valid with --mode shutter-only. Nothing was sent.")
    if rs_gyro and args.mode == "shutter-only":
        raise SystemExit("--rs-gyro is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "usb_ssd", False) and args.mode == "shutter-only":
        raise SystemExit("--usb-ssd is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "split_lut", False) and args.mode == "shutter-only":
        raise SystemExit("--split-lut is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "cache_rec", False) and args.mode == "shutter-only":
        raise SystemExit("--cache-rec is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "step_crop", False) and args.mode == "shutter-only":
        raise SystemExit("--step-crop is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "unfilter_lens", False) and args.mode == "shutter-only":
        raise SystemExit("--unfilter-lens is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "arcade", False) and args.mode == "shutter-only":
        raise SystemExit("--arcade is not valid with --mode shutter-only. Nothing was sent.")
    if getattr(args, "af_spot", False):
        if args.mode == "shutter-only":
            raise SystemExit("--af-spot is not valid with --mode shutter-only. Nothing was sent.")
        wh_fam = _wake_heal_family(args)
        if wh_fam is not None:
            raise SystemExit(
                f"--af-spot adds af_spot_custom_cp_c2_v1 to cpapp-b.bin, which is outside {wh_fam} Wake-Heal's "
                "silicon-proven 7-module LZSS pool. Pass --no-wake-heal to run --af-spot cleanly (leaving Wake-Heal untouched). Nothing was sent."
            )
    if lab_pal50:
        if args.mode != "multi":
            raise SystemExit(
                "--lab-pal50-ff (Mode B PAL 50p 95%-FF 2.4:1) requires --mode multi --pal "
                "(stacks on og_multi_cp_pal_w15 + og_multi_file_pal_w15). Nothing was sent."
            )
        if family != "PAL":
            raise SystemExit("--lab-pal50-ff requires --pal (PAL 50p). Nothing was sent.")
    if lab_og32 and args.mode != "multi":
        raise SystemExit(
            "--lab-ff60p-og32 (Mode C 3:2 Open Gate 3840x2560 @ 50p/60p) requires --mode multi "
            "(stacks ff60p_lab_c2_v1 + og_multi_cp_w15 + ff60p_og32_file_c2_v1). Nothing was sent."
        )
    if (lab_ff60p or lab_2a or lab_dual or lab_2d or lab_2d_4336 or lab_2e or lab_2f or lab_base) and args.mode not in ("multi", "menus-only"):
        raise SystemExit(
            "--lab-ff60p, --lab-ff60p-2f, --lab-ff60p-2e, --lab-ff60p-2d, --lab-ff60p-2d-4336, --lab-ff60p-2a, "
            "--lab-ff60p-dual, and --lab-ff60p-baseline require --mode multi or --mode menus-only "
            "(og_multi_cp_w15 frees 0x00c2f5c0..0x00c2fc3f; legacy 4k/5.7k/6.9k NTSC CP caves occupy 0x00c2f5c0). Nothing was sent."
        )
    if lab_2d:
        print(
            "WARNING [DEPRECATED — SILICON HALT ON DUAL-CORE 0x0820 EXIT]: --lab-ff60p-2d (ff60p_2d_fixed_c2_v1) hits 6 proven "
            "defects on real silicon (illegal +0x248=0x0C/+0x24c=0x04 with +0x270=1, synthetic 0x0820 missing from ZIT tables, "
            "0x0880 contamination, custom r0005=0x05 V-ROI, wrong ZPD_OPB=4, missing live SLVS-EC restart). "
            "Use --lab-ff60p-2e (Wave 19d Native-0x0821 Gate 2E v2: ff60p_2e_v2_c2_v1) instead!",
            file=sys.stderr,
        )
    if lab_2d_4336:
        print(
            "WARNING [DEPRECATED — SILICON HALT ON DUAL-CORE 0x0820 EXIT]: --lab-ff60p-2d-4336 (ff60p_2d_fixed_4336_c2_v1) shares "
            "the same Dual-Core 0x0820 ZIT/LRC(+0x248/+0x24c)/ZPD_OPB defects as --lab-ff60p-2d. "
            "Use --lab-ff60p-2e (Wave 19d Native-0x0821 Gate 2E v2 with 100% Stock 0x0821 4336x2438 LRC: ff60p_2e_v2_c2_v1) instead!",
            file=sys.stderr,
        )
    if lab_2a:
        print(
            "WARNING [DEPRECATED — CP ORACLE PREDICTED SILICON HANG]: --lab-ff60p-2a (ff60p_2a_c2_v1) relies on CLV-only "
            "IIF +0x378 2:1 H-decim which Movie mode ExlWrapper::writeIifCamSgcTable NEVER writes (5 CRITICAL oracle faults). "
            "DO NOT RUN ON LIVE SILICON — use --lab-ff60p-2e instead!",
            file=sys.stderr,
        )
    if lab_dual:
        print(
            "WARNING [DEPRECATED — CP ORACLE PROVEN SILICON HALT]: --lab-ff60p-dual (ff60p_dual_c2_v1) halts immediately on "
            "Stills->Movie due to 24 CP oracle faults (IIF_PRE +0x274/+0x278 7096px SLVS-EC deadlock, 18 head_R base_x, LRC seam). "
            "DO NOT RUN ON LIVE SILICON — use --lab-ff60p-2e instead!",
            file=sys.stderr,
        )
    if args.mode != "shutter-only":
        if args.no_big6 and not args.no_big6_pro:
            raise SystemExit("--no-big6 requires --no-big6-pro (Big6 Pro depends on big6_home_c2_v2). Nothing was sent.")
        if args.no_fx3 and not args.no_main_ctrl:
            raise SystemExit("--no-fx3 requires --no-main-ctrl (Main Control Embed LUT depends on fx3_pack_c2_v3). Nothing was sent.")
        if args.no_fx3 and not getattr(args, "no_film_rolls", False):
            print(
                "WARNING: --no-fx3 without --no-film-rolls: Film Roll slots FL2/FL3 stay selectable only via fx3_pack_c2_v3's "
                "Creative Look rows (they are hidden without it); the other 4 roll slots (VV2/FL/IN/SH) still work.",
                file=sys.stderr,
            )
    if args.no_play57proxy and args.mode in HIGH_RES_MODES:
        print(
            f"WARNING: --no-play57proxy with --mode {args.mode} disables instant >4K proxy playback redirect; "
            "playing >4096px clips directly in-camera without proxy redirect may fail.",
            file=sys.stderr,
        )


def lab_rd_banner(args) -> str | None:
    """Return a concise Lab R&D warning banner if any --lab-* opt-in flag is active."""
    if getattr(args, "lab_lowrs", False):
        return (
            "[OPT-IN LAB R&D — WAVE 46 LOW-ROLLING-SHUTTER FF 4K 9.75 ms & FF HD 6.50 ms (0E/0W ORACLE, 0 AV-CAM/LIBMPR/DMM)] "
            "low_rs_cp_c2_v1 (RX 0x00C2F400..0x00C2FD04, mbox 0x00117000 'LRS0'/'LRS1') + rs_lab_menu_c2_v1 (Tab 2 Image Stabilization -> Rolling Shutter Lab) active: "
            "Default-OFF (100% stock passthrough until enabled in Rolling Shutter Lab); 9.75 ms FF 4K (23.98/25/29.97/50/59.94p) + 6.50 ms FF HD. "
            "39/39 hooks covered by Universal Lab Wake-Heal (NTSC & PAL); FF60p menu excluded cleanly. 100% volatile RAM; battery pull restores 100% stock."
        )
    if getattr(args, "lab_58k_50p", False):
        return (
            "[OPT-IN LAB R&D — WAVE 35 5.8K (5760x2400) 12-BIT UNBINNED PAL 50p + FF 3.5K OVERSAMPLED 1080p 50/59.94p (0E/0W ORACLE)] "
            "dmmwb4688_c2_v1 + og58k_50p_cp_c2_v1 + og58k_50p_file_c2_v1 + play57proxy_c2_v2 active: Mode 1 12-bit unbinned 7008x2640 -> 5760x2400 "
            "@ 50.000p PAL (T_ro=18.942 ms <= 19.2 ms, +1.058 ms margin, Imola2 +30.5%) + Mode 2 FF 3.5K 3504x1972 -> stock 1920x1080 10-bit 4:2:2 "
            "@ 50p/59.94p (T_ro=12.41 ms). Universal Lab Wake-Heal active unless --no-wake-heal; FF60p menu excluded cleanly. 100% volatile RAM."
        )
    if getattr(args, "lab_raw_video", False):
        return (
            "[OPT-IN LAB R&D — WAVE 34 PATH A CONTINUOUS 24P INTERNAL BAYER RAW VIDEO (.MLV v2.0 -> CinemaDNG 1.4)] "
            "raw_video_cp_c2_v1 (CP 0x00C2F5C0..0x00C2F798 + mbox 0x00116900) + raw_video_c2_v1 (AP 0x0296, /dev/pcidma + NEON LJ92 + 0-NAND /dev/mmcaa Fsys SD) active: "
            "default-OFF (100% stock passthrough). Run Row 1 'Silicon Probe (1f)' first in Movie mode before continuous 2.3K/3.5K RAW capture; "
            "convert <drv>:/DCIM/107RAWV/RAWV*.MLV via tools/mlv_to_cinemadng.py. 100% volatile RAM; battery pull restores 100% stock."
        )
    if getattr(args, "lab_6k30p_scope", False):
        return (
            "[OPT-IN LAB R&D — WAVE 31 6K (5760x2400) 12-BIT 2.40:1 CINEMASCOPE @ 29.97p (+12.234 ms, 0E/0W ORACLE)] "
            "dmmwb4688_c2_v1 + og6k30p_scope_cp_c2_v1 + og6k30p_scope_file_c2_v1 + play57proxy_c2_v2 active: unbinned 12-bit "
            "7008x2880 -> 5760x2400 @ 29.97p (414.30 MP/s, 21 exclusive f8==2 profiles, Universal Lab Wake-Heal active unless --no-wake-heal; "
            "FF60p menu excluded cleanly for 0x00117000 isolation). Set Movie -> Proxy Recording = OFF; V60/V90 SD recommended. "
            "100% volatile RAM; battery pull restores 100% stock."
        )
    if getattr(args, "lab_allfps", False):
        return (
            "[OPT-IN LAB R&D — WAVE 30 UNIFIED ALL-FPS 3:2 OPEN GATE (24/25p + 29.97p + 50/59.94p + 100/119.88p, 0E/0W ORACLE)] "
            "dmmwb4688_c2_v1 + og_allfps_cp_c2_v1 + og_allfps_file_c2_v1 active: switch live via Sony Frame Rate menu "
            "across 23.98p/25p 12-bit 4K 3:2 (7008x4672 -> 3840x2560), 29.97p/50p/59.94p 11-bit 8-lane 4K 3:2 (3504x2328 -> 3840x2560), "
            "and 100p/119.88p A4 1080p 3:2 (2134x1422 -> 1920x1280, FREE XAVC S HD). Universal Lab Wake-Heal active unless --no-wake-heal. "
            "Set Movie -> Proxy Recording = OFF. 100% volatile RAM; battery pull restores 100% stock."
        )
    if getattr(args, "lab_sq240p", False):
        return (
            "[OPT-IN LAB R&D — WAVE 32 TRUE 239.76p 10x NTSC (1280x544) & 200p 8x PAL (1280x720) V-ROI S&Q + NORMAL (0 OVERCLOCK, 0E/0W ORACLE)] "
            "sq240p_cp_c2_v1 + sq240p_file_c2_v1 active: upgrades stock FREE XAVC S HD 120p/100p & S&Q 120/100fps (incl. 10-bit 4:2:2) "
            "at 0 pixel-clock overclock via 3x3 V-ROI. Universal Lab Wake-Heal active unless --no-wake-heal. "
            "Set Movie -> Proxy Recording = OFF. Standalone --mode menus-only session; battery pull restores 100% stock."
        )
    if getattr(args, "lab_og1080_120p", False):
        return (
            "[OPT-IN LAB R&D — WAVE 32 DUAL-GEOMETRY 1080p 3:2 OPEN GATE @ 119.88p NTSC (95.54%-FF) & 100p PAL (100.00%-FF, 0E/0W ORACLE)] "
            "og1080_120p_cp_c2_v1 (v2) + og1080_120p_file_c2_v1 active: 95.54%-FF NTSC 0-overclock + 100.00%-FF PAL -> 1920x1280 3:2 OG "
            "(1-core AVC L5.2, strictly FREE XAVC S HD 120p/100p, 100% Lab Wake-Heal covered). Standalone --mode menus-only session; battery pull restores 100% stock."
        )
    if getattr(args, "lab_og30p_4k", False):
        return (
            "[OPT-IN LAB R&D — WAVE 27 FULL-FRAME 4K 3:2 OPEN GATE @ 29.97p (+20.96 ms, ZERO V-ROI)] "
            "og30p_4k_cp_c2_v1 + og30p_4k_file_c2_v1 active: IMX710 11-bit 8-lane MODE_SEL=0x08 (3504x2328, r0005=0x00, "
            "T_ro=12.411 ms vs 33.367 ms budget -> +20.956 ms margin, 0E/0W Oracle) -> 3840x2560 @ 29.97p (21 exclusive f8==2 profiles; "
            "PAL 25p & NTSC 23.98p untouched). Standalone --mode menus-only session; battery pull restores 100% stock."
        )
    if getattr(args, "lab_scope30p_12b", False):
        return (
            "[OPT-IN LAB R&D — WAVE 27 FULL-FRAME 12-BIT UNBINNED 4K 2.40:1 CINEMASCOPE @ 29.97p (+12.23 ms, GATE 3 V-ROI)] "
            "scope30p_12b_cp_c2_v1 + scope30p_12b_file_c2_v1 active: IMX710 12-bit unbinned MODE_SEL=0x02 30-block V-ROI "
            "(7008x2880 at 100% stock H=500.500/V=4800, T_ro=21.132 ms -> +12.234 ms margin) -> 3840x1600 @ 29.97p (21 exclusive f8==2 profiles; "
            "bench V-ROI lab mode). Standalone --mode menus-only session; battery pull restores 100% stock."
        )
    if getattr(args, "lab_og1080_hfr", False):
        return (
            "[OPT-IN LAB R&D — WAVE 24 1080p 3:2 OPEN GATE HFR (50p / 59.94p / 100p PAL)] "
            "og1080_hfr_cp_c2_v1 + og1080_hfr_file_c2_v1 active: upgrades 51 HD 50/59.94/100p profiles to "
            "1920x1280 3:2 Open Gate (1-core esram=0xb40, AVC L5.1 / HEVC L5.0, stock elst; 119.88p NTSC untouched). "
            "Standalone --mode menus-only session; battery pull restores 100% stock."
        )
    if getattr(args, "lab_gate3_pal50", False):
        return (
            "[OPT-IN LAB R&D — WAVE 24 GATE 3 MODE B PAL 50p 28-BLK 12-BIT 2.40:1 CINEMASCOPE] "
            "gate3_pal50_12b_cp_c2_v1 + gate3_pal50_12b_file_c2_v1 active: 12-bit 28-Block full-frame readout "
            "3840x1600 @ 50p PAL (18 4K 50p PAL profiles; NTSC 59.94p & 25p untouched). "
            "Standalone --mode menus-only --pal session; battery pull restores 100% stock."
        )
    if getattr(args, "lab_scope120p", False):
        return (
            "[OPT-IN LAB R&D — WAVE 22 NON-LICENSED 100% FF 2.40:1 CINEMASCOPE @ 119.88p / 100p] "
            "scope120p_cp_c2_v1 + scope120p_file_c2_v1 active: upgrades ONLY stock FREE XAVC S HD 120p/100p (0 LICENSE_TYPE_4K120P) "
            "to Native Dual-Core 0x0b21 8-lane MODE_SEL=0x08 V-ROI (3504x1460 -> 4336x1806 1:1 LRC -> 3840x1600 AVC L6.0, T_ro=7.94 ms). "
            "FIRST-SILICON V-ROI R&D: select XAVC S HD -> 120p 100M (NTSC) or 100p 100M (PAL); S35 HD 60p & all other modes stay stock. "
            "100% volatile RAM-only; battery pull restores 100% stock."
        )
    if getattr(args, "lab_ff60p_baseline", False):
        return (
            "[OPT-IN LAB R&D — GATE 1 CONTROL BASELINE] ff60p_base_c2_v1 active: routes 0x0820 -> 100% stock 12-bit 0x0b20 "
            "(9.48 ms, verbatim CamCore/ZAF). Volatile RAM only; verify Gate 1 before Mode C/B."
        )
    if getattr(args, "lab_ff60p_og32", False):
        return (
            "[OPT-IN LAB R&D — GATE 2B MODE C 3:2 OG 60p/50p] ff60p_lab_c2_v1 + unified ff60p_og32_file_c2_v1 active "
            "(Uncropped FF 3504x2336 -> 3840x2560 HEVC L5.2 @ 50p/60p; preserves 24p/25p OG + og_menu; set 0x00117000=0x46460002). "
            "Volatile RAM only; battery pull restores 100% stock."
        )
    if getattr(args, "lab_ff60p_2f", False):
        return (
            "[OPT-IN LAB R&D — WAVE 19e NATIVE-0x0821 8-LANE GATE 2F DEFAULT-OFF] ff60p_2f_8lane_c2_v1 active: "
            "Patches Native 0x0821 (idx=23) with 8-lane MODE_SEL=0x08 SPI (r0111=0, r0652=3, r07d9=0 -> CetusSlvsecDriver 8L pad=0x40, "
            "ZERO 8L<->6L lane switching, T_ro=12.41ms) + live same-mode 0x0821->0x0821 SPI+SLVS-EC toggle in MainTick + Stock 0x0821 "
            "4336x2438 LRC + 5-stage 0x01210F4A cache bypass. DEFAULT-OFF (0x00117000=0x46460000 until toggled ON in Cinema Lab -> FF 4K 60p). "
            "Volatile RAM only; battery pull restores 100% stock."
        )
    if getattr(args, "lab_ff60p_2e", False):
        return (
            "[OPT-IN LAB R&D — WAVE 19d NATIVE-0x0821 GATE 2E v2 DEFAULT-OFF (5-RC ARTIFACT FIX)] ff60p_2e_v2_c2_v1 active: "
            "Patches Native 0x0821 (idx=23, 0 0x0820 redirects) + 100% Stock 0x5002 col 2 SPI (T_ro=12.41ms) + Stock 0x0821 4336x2438 LRC "
            "+ fixes 6L-vs-8L SLVS-EC race (strict last_spi_ff!=last_slvsec_ff gate), 5-stage 0x01210F4A cache bypass, G2E_R 32px truncation, "
            "ZAF widths, & IIF_CAM_A +0x350. DEFAULT-OFF (0x00117000=0x46460000 until toggled ON in Cinema Lab -> FF 4K 60p). "
            "Volatile RAM only; battery pull restores 100% stock."
        )
    if getattr(args, "lab_ff60p_2d", False):
        return (
            "[DEPRECATED — SILICON HALT ON DUAL-CORE 0x0820 EXIT!] ff60p_2d_fixed_c2_v1 (Gate 2D-Fixed) is superseded by "
            "Wave 19d Native-0x0821 Gate 2E v2. Use --lab-ff60p-2e (ff60p_2e_v2_c2_v1) instead!"
        )
    if getattr(args, "lab_ff60p_2d_4336", False):
        return (
            "[DEPRECATED — SILICON HALT ON DUAL-CORE 0x0820 EXIT!] ff60p_2d_fixed_4336_c2_v1 (Gate 2D-Fixed 4336) is superseded by "
            "Wave 19c Native-0x0821 Gate 2E (which already uses 100% Stock 0x0821 4336x2438 LRC). Use --lab-ff60p-2e instead!"
        )
    if getattr(args, "lab_ff60p_2a", False):
        return (
            "[DEPRECATED — CP ORACLE PREDICTED SILICON HANG!] ff60p_2a_c2_v1 (Gate 2A) has 5 CRITICAL oracle faults "
            "(CLV-only IIF +0x378 ignored in Movie mode). DO NOT RUN ON HARDWARE — use --lab-ff60p-2e instead!"
        )
    if getattr(args, "lab_ff60p_dual", False):
        return (
            "[DEPRECATED — CP ORACLE PROVEN SILICON HALT!] ff60p_dual_c2_v1 (Gate 2C) has 24 oracle faults "
            "(IIF_PRE 7096px SLVS-EC hang + 18 head_R base_x + seam tear). DO NOT RUN ON HARDWARE — use --lab-ff60p-2e instead!"
        )
    if getattr(args, "lab_ff60p", False):
        return (
            "[OPT-IN LAB R&D — GATE 2B MODE C FF 4K 60p/50p] ff60p_lab_c2_v1 active "
            "(Uncropped FF 3504px MODE_SEL=0x08, +0x24c=4, 4-stripe 880px NR, LRC<=2160; switch live in Cinema Lab -> FF 4K 60p). "
            "Volatile RAM only; battery pull restores 100% stock."
        )
    if getattr(args, "lab_pal50_ff", False):
        return (
            "[OPT-IN LAB R&D — GATE 3 MODE B PAL 50p 95%-FF 2.4:1] pal50_ff241_lab_c2_v1 active "
            "(12-bit dual-core 7008x2784 -> 3840x1600, 19.46 ms, 50.000 fps, NTSC auto-bypass). "
            "Volatile RAM only; battery pull restores 100% stock."
        )
    return None


def lab_preflight_checklist(args, family: str = "NTSC") -> str | None:
    """Return a high-visibility pre-flight safety checklist for opt-in Lab R&D runs."""
    proxy_auto = not getattr(args, "no_proxy_autogate", False)
    border = "=" if proxy_auto else "!"
    if getattr(args, "lab_lowrs", False):
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-lowrs (Wave 46 FF 4K 9.75 ms / FF HD 6.50 ms Low-RS, {family})",
            "-" * 78,
            "  1. Starts Default-OFF ('LRS0' stock passthrough). Enable live in MENU -> Shooting -> Image Stabilization -> Rolling Shutter Lab.",
            "  2. Uses ZERO av-cam.bin, libmpr.so, or DMM patches; standard Sony 4K (23.98/25/29.97/50/59.94p) & HD playback stay 100% native.",
            "  3. Universal Lab Wake-Heal keeps all 39/39 CP hooks alive across sleep/power-off in NTSC & PAL",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores 100% stock.",
            border * 78,
        ])
    if getattr(args, "lab_58k_50p", False):
        p_lines = (
            [
                "  1. [OK] Smart Proxy Auto-Gate ACTIVE (proxy_autogate_c2_v1 @ 0x03554EF4):",
                "     auto-mutes Proxy upstream on 50p/59.94p 2CORE modes while keeping native play57proxy_c2_v2 playback ready.",
            ]
            if proxy_auto
            else [
                "  1. [--no-proxy-autogate] Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
                "     before recording 5.8K 50p PAL (use a fast V60/V90 SD card).",
            ]
        )
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-58k-50p (5.8K 5760x2400 12-Bit PAL 50p + FF 3.5K 1080p 50/59.94p, {family})",
            "-" * 78,
            *p_lines,
            "  2. PAL 4K 50p records 5760x2400 12-bit unbinned (18 exclusive PAL 50p profiles); Full-Frame XAVC S / S-I HD 50p/59.94p records 3.5K oversampled 1080p 10-bit 4:2:2.",
            "  3. Universal Lab Wake-Heal + ExcMgr INT_MIN guard keep CP patches alive across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            border * 78,
        ])
    if getattr(args, "lab_raw_video", False):
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-raw-video (Wave 34 Path A 24p RAW Video, {family})",
            "-" * 78,
            "  1. Start in MOVIE mode with a fast UHS-II V90 SD card seated (writes ONLY <drv>:/DCIM/107RAWV/RAWV*.MLV; 0 NAND).",
            "  2. Run Row 1 'Silicon Probe (1f)' first to validate live CAM0 L0 OTF + aif_id=30 + idle DmmCfg 0x0047 (auto-disarms after 1 frame).",
            "  3. Convert captured .MLV v2.0 clips to DaVinci Resolve CinemaDNG 1.4 via tools/mlv_to_cinemadng.py.",
            "  4. 100% volatile RAM-only (0 NAND, 0 NVRAM); battery pull (10 s) always restores 100% stock.",
            border * 78,
        ])
    if getattr(args, "lab_6k30p_scope", False):
        p_lines = (
            [
                "  1. [OK] Smart Proxy Auto-Gate ACTIVE (proxy_autogate_c2_v1 @ 0x03554EF4):",
                "     auto-mutes Proxy upstream on 29.97p 6K 2CORE while keeping 24p/25p ON (V60/V90 SD recommended).",
            ]
            if proxy_auto
            else [
                "  1. [--no-proxy-autogate] Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
                "     (use a fast V60/V90 SD card; native 5760x2400 playback uses play57proxy_c2_v2).",
            ]
        )
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-6k30p-scope (12-Bit 6K 5760x2400 @ 29.97p, {family})",
            "-" * 78,
            *p_lines,
            "  2. Select XAVC HS/S/S-I 4K -> 30p (29.97p) in Movie mode; 24p/60p/HD & Stills stay stock.",
            "  3. Universal Lab Wake-Heal + ExcMgr INT_MIN guard keep CP patches alive across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            border * 78,
        ])
    if getattr(args, "lab_allfps", False):
        p_lines = (
            [
                "  1. [OK] Smart Proxy Auto-Gate ACTIVE (proxy_autogate_c2_v1 @ 0x03554EF4):",
                "     auto-mutes Proxy upstream on 30p/50p/60p/100p/120p while keeping 24p/25p play57proxy ON!",
            ]
            if proxy_auto
            else [
                "  1. [--no-proxy-autogate] Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
                "     before switching to 4K 50p/60p or XAVC S HD 100p/120p (2CORE_ESRAM_SPEED).",
            ]
        )
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-allfps (Unified All-FPS 3:2 Open Gate, {family})",
            "-" * 78,
            *p_lines,
            "  2. Switch frame rates normally in Sony's Movie menu (24/25p, 30p, 50/60p 4K 3:2",
            "     + 100/120p 1080p 3:2 on FREE XAVC S HD); S&Q, APS-C/S35 & Stills stay stock.",
            "  3. Universal Lab Wake-Heal + ExcMgr INT_MIN guard keep CP patches alive across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            border * 78,
        ])
    if getattr(args, "lab_sq240p", False):
        target_desc = "200.00p 8x PAL (1280x720)" if family == "PAL" else "239.76p 10x NTSC (1280x544)"
        p_lines = (
            [
                "  1. [OK] Smart Proxy Auto-Gate ACTIVE (proxy_autogate_c2_v1 @ 0x03554EF4):",
                "     auto-mutes Proxy upstream on 100p/120p/200p/240p (10-bit 4:2:2 S&Q supported; no menu switch needed).",
            ]
            if proxy_auto
            else [
                "  1. [--no-proxy-autogate] Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
                "     before selecting XAVC S HD 120p/100p or S&Q 120/100fps (10-bit 4:2:2 supported).",
            ]
        )
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-sq240p (True {target_desc}, 0 Overclock)",
            "-" * 78,
            *p_lines,
            "  2. Select XAVC S HD 120p (NTSC -> 239.76p 10x) or 100p (PAL -> 200p 8x), or S&Q 120/100fps;",
            "     all 4K, 24..60p, S&Q <=60fps, Time-Lapse, and Stills remain 100% stock.",
            "  3. Universal Lab Wake-Heal + ExcMgr INT_MIN guard keep CP patches alive across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            border * 78,
        ])
    if getattr(args, "lab_scope120p", False):
        fps_target = "100p (PAL)" if family == "PAL" else "120p (NTSC)"
        p_lines = (
            [
                "  1. [OK] Smart Proxy Auto-Gate ACTIVE (proxy_autogate_c2_v1 @ 0x03554EF4):",
                "     automatically mutes ENC_PROXY upstream on 100p/120p even if Movie -> Proxy Recording = ON!",
            ]
            if proxy_auto
            else [
                "  1. [--no-proxy-autogate] Set Movie -> Proxy Recording = OFF before switching to XAVC S HD 120p",
                "     (or 100p PAL). Sony fires VIDEO_ENC_OPEN on menu exit; leaving Proxy ON",
                "     triggers Imola2 2CORE_ESRAM_SPEED (0x46f) contention & immediate reboot.",
            ]
        )
        return "\n".join([
            border * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-scope120p (2.40:1 CinemaScope {fps_target})",
            "-" * 78,
            *p_lines,
            "  2. Note: --mode menus-only --lab-scope120p runs standalone (no Open Gate / FF 60p menus in this session)",
            "  3. Battery pull (10 s) always restores 100% stock",
            border * 78,
        ])
    return None


def _py_cmd_hint() -> str:
    return "python" if os.name == "nt" else "python3"


def _recommended_setup_profile(args) -> str:
    mode = getattr(args, "mode", "multi")
    if getattr(args, "telemetry", None):
        return "flagship"
    if mode == "shutter-only":
        return "shutter-only"
    if mode == "verify-subset":
        return "verify-subset"
    if (
        getattr(args, "tune_grain", False)
        or getattr(args, "imola_master", False)
        or getattr(args, "bt_mic", False)
        or getattr(args, "bt_a2dp", False)
        or getattr(args, "bt_earbud_mic", False)
        or getattr(args, "field_triggers", False)
        or getattr(args, "vintage_lens", False)
        or getattr(args, "wifi_gallery", False)
        or getattr(args, "apple_live_photo", False)
        or getattr(args, "face_af_burst", False)
        or getattr(args, "melanin_lab", False)
        or getattr(args, "af_pro", False)
        or getattr(args, "usb_mic", False)
        or getattr(args, "qr_labs", False)
        or getattr(args, "srt_monitor", False)
        or getattr(args, "anamorphic_ibis", False)
        or getattr(args, "tc_jamsync", False)
        or getattr(args, "freed_vp", False)
        or getattr(args, "midi_fiz", False)
        or getattr(args, "instax_print", False)
        or getattr(args, "rs_gyro", False)
        or getattr(args, "usb_ssd", False)
        or getattr(args, "split_lut", False)
        or getattr(args, "cache_rec", False)
        or getattr(args, "step_crop", False)
        or getattr(args, "af_spot", False)
        or getattr(args, "pro_bitrate", False)
        or getattr(args, "precap", False)
        or getattr(args, "highfps_scope", False)
        or getattr(args, "lab_scope120p", False)
        or getattr(args, "lab_allfps", False)
        or getattr(args, "lab_6k30p_scope", False)
        or getattr(args, "lab_sq240p", False)
        or getattr(args, "lab_58k_50p", False)
        or getattr(args, "lab_lowrs", False)
        or getattr(args, "unlock_lang", False)
        or getattr(args, "force_english", False)
        or getattr(args, "unfilter_lens", False)
        or getattr(args, "arcade", False)
        or getattr(args, "lab_og1080_hfr", False)
        or getattr(args, "lab_og1080_120p", False)
        or getattr(args, "lab_gate3_pal50", False)
        or getattr(args, "lab_og30p_4k", False)
        or getattr(args, "lab_scope30p_12b", False)
        or getattr(args, "lab_raw_video", False)
        or getattr(args, "lab_pal50_ff", False)
        or getattr(args, "lab_ff60p", False)
        or getattr(args, "lab_ff60p_og32", False)
        or getattr(args, "lab_ff60p_2e", False)
        or mode in ("4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3")
    ):
        return "all"
    if mode == "menus-only":
        return "menus-only"
    return "flagship"


def _print_preflight_panel(title: str, detail_lines: list[str], profile: str, selftest_cmd: str) -> None:
    py = _py_cmd_hint()
    bar = "=" * 78
    print(f"\n{bar}", file=sys.stderr)
    print(f"  PRE-FLIGHT CHECK: {title}", file=sys.stderr)
    print(bar, file=sys.stderr)
    for ln in detail_lines:
        print(f"  {ln}", file=sys.stderr)
    print("", file=sys.stderr)
    print("  WHY THIS HAPPENS (Clean-Room Policy):", file=sys.stderr)
    print("    GitHub intentionally does NOT bundle Sony firmware binaries or compiled", file=sys.stderr)
    print("    helper_c2/*.so files. Everything is compiled locally offline on your", file=sys.stderr)
    print("    machine from clean-room sources + your official Sony Ver. 2.01 BODYDATA.DAT.", file=sys.stderr)
    print("", file=sys.stderr)
    print("  HOW TO FIX IN 2 COMMANDS (macOS / Windows / Linux):", file=sys.stderr)
    print(f"    1) Install build & USB deps (first time only):", file=sys.stderr)
    print(f"       {py} -B tools/setup_workspace.py --install-deps", file=sys.stderr)
    print(f"    2) Bootstrap upstream a7cii-open-gate-test & build local helpers:", file=sys.stderr)
    print(f"       {py} -B tools/setup_workspace.py --bodydata /path/to/BODYDATA.DAT --profile {profile}", file=sys.stderr)
    print(f"       (Or diagnose your workspace anytime: {py} -B tools/setup_workspace.py --check)", file=sys.stderr)
    print("", file=sys.stderr)
    print("  THEN VERIFY OFFLINE BEFORE PLUGGING IN USB:", file=sys.stderr)
    print(f"       {selftest_cmd}", file=sys.stderr)
    print(f"{bar}\n", file=sys.stderr)


def _verify_local_elf_so(so_path: Path, expected_sha: str) -> bool:
    try:
        raw = so_path.read_bytes()
    except OSError:
        return False
    if len(raw) > 65520 or raw[:4] != b"\x7fELF" or raw[4] != 2 or raw[5] != 1:
        return False
    e_type, e_machine = struct.unpack_from("<HH", raw, 16)
    if e_type != 3 or e_machine != 183:
        return False
    if b"libJit.so\x00" not in raw or (b"LICENSE_" + b"TYPE_") in raw:
        return False
    return hashlib.sha256(raw).hexdigest().lower() == expected_sha.lower()


def _load_local_pins() -> dict[tuple[int, str], str]:
    manifest_path = KIT_C2 / "local_pins.json"
    if not manifest_path.is_file():
        return {}
    try:
        doc = json.loads(manifest_path.read_text(encoding="utf-8"))
    except Exception:
        return {}
    out: dict[tuple[int, str], str] = {}
    for _k, entry in (doc.get("pins") or {}).items():
        if not isinstance(entry, dict):
            continue
        lv = entry.get("level")
        des = entry.get("design")
        sha = entry.get("sha256")
        if isinstance(lv, int) and isinstance(des, str) and isinstance(sha, str) and HEX64_RE.match(sha):
            out[(lv, des)] = sha.lower()
    return out


def ensure_custom_copied(required_pairs: list[tuple[int, str]] | None = None, args=None) -> None:
    """Ensure required custom .so helpers exist in KIT_C2 (copying from TEST_C2 when dual-checkout)."""
    pairs = required_pairs if required_pairs is not None else list(CUSTOM_PINS.keys())
    missing: list[str] = []
    for (lv, design) in pairs:
        if (lv, design) not in CUSTOM_PINS:
            continue
        name = f"libJit_c2_level{lv}_{design}.so"
        src = TEST_C2 / name
        dst = KIT_C2 / name
        if src.is_file() and src.resolve() != dst.resolve():
            dst.parent.mkdir(parents=True, exist_ok=True)
            if not dst.is_file() or dst.read_bytes() != src.read_bytes():
                shutil.copy2(src, dst)
        if not dst.is_file():
            missing.append(name)
    if missing:
        profile = _recommended_setup_profile(args) if args is not None else "flagship"
        py = _py_cmd_hint()
        mode_flag = f"--mode {getattr(args, 'mode', 'multi')}"
        if getattr(args, "lab_ff60p_2f", False):
            mode_flag += " --lab-ff60p-2f"
        preview = [f"Missing {len(missing)} compiled helper(s) in {KIT_C2}:"]
        for m in missing[:8]:
            preview.append(f"  - {m}")
        if len(missing) > 8:
            preview.append(f"  ... and {len(missing) - 8} more.")
        _print_preflight_panel(
            "COMPILED HELPER BINARIES NOT YET BUILT LOCALLY",
            preview,
            profile=profile,
            selftest_cmd=f"{py} -B tools/apply_a7cii_suite.py {mode_flag} --selftest",
        )
        raise SystemExit(1)


def _apply_local_pin_overrides(
    steps: list[tuple],
    pins_dict: dict[tuple[int, str], str],
    strict_pins: bool,
    args,
) -> list[tuple]:
    """Reconcile step SHA-256 pins against audited helper_c2/local_pins.json unless --strict-pins is set."""
    local_pins = _load_local_pins()
    updated_steps: list[tuple] = []
    local_used: list[tuple[int, str, str]] = []
    local_rejected: list[tuple[int, str, str, str]] = []

    for st in steps:
        lv, design, sha, facts, what = st
        so_path = KIT_C2 / f"libJit_c2_level{lv}_{design}.so"
        actual_sha = hashlib.sha256(so_path.read_bytes()).hexdigest().lower() if so_path.is_file() else ""
        if actual_sha == sha.lower():
            updated_steps.append(st)
            continue
        loc_sha = local_pins.get((lv, design))
        if loc_sha and actual_sha == loc_sha and _verify_local_elf_so(so_path, loc_sha):
            if strict_pins:
                local_rejected.append((lv, design, sha, loc_sha))
                updated_steps.append(st)
            else:
                pins_dict[(lv, design)] = loc_sha
                updated_steps.append((lv, design, loc_sha, facts, what))
                local_used.append((lv, design, loc_sha))
            continue
        updated_steps.append(st)

    if local_rejected and strict_pins:
        py = _py_cmd_hint()
        print("\n" + "=" * 78, file=sys.stderr)
        print("  STRICT PIN CHECK FAILED (--strict-pins)", file=sys.stderr)
        print("=" * 78, file=sys.stderr)
        print(
            f"  {len(local_rejected)} locally built helper(s) match helper_c2/local_pins.json",
            file=sys.stderr,
        )
        print(
            "  and passed ELF/SONAME/size verification, but differ from upstream reference",
            file=sys.stderr,
        )
        print(
            "  ziglang SHA-256 hashes:",
            file=sys.stderr,
        )
        for lv, des, ref_s, loc_s in local_rejected[:8]:
            print(f"    L{lv} {des}: local={loc_s[:12]}.. ref={ref_s[:12]}..", file=sys.stderr)
        print("  Re-run without --strict-pins to use your verified local_pins.json builds:", file=sys.stderr)
        clean_args = [a for a in sys.argv[1:] if a != "--strict-pins"]
        print(f"    {py} -B tools/apply_a7cii_suite.py {' '.join(clean_args)}", file=sys.stderr)
        print("=" * 78 + "\n", file=sys.stderr)
        raise SystemExit(1)

    if local_used:
        names = ", ".join(f"L{lv} {d}" for lv, d, _ in local_used[:4])
        more = f" (+{len(local_used) - 4} more)" if len(local_used) > 4 else ""
        print(
            f"[local-pins] Verified {len(local_used)} local build(s) via helper_c2/local_pins.json "
            f"({names}{more}; pass --strict-pins to require upstream reference hashes)."
        )

    return updated_steps


def build_arg_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mode", choices=MODE_CHOICES, default="multi",
                    help="multi (DEFAULT: Wave 15.1 CINEMA LAB Flagship Suite + 6-mode Open Gate + Stock 4K 50p/60p parity), 4k, 5.7k, 6.9k, 6.1k (PAL), 6.5k (PAL), 5.7k-4x3 (PAL), shutter-only, or menus-only")
    ap.add_argument("--pal", action="store_true", help="PAL (25p/50p) instead of NTSC (24p/60p)")
    ap.add_argument("--hevc25", action="store_true", help="PAL 25p: record XAVC S 4K 25p 140M as 10-bit 4:2:2 HEVC (hevc25_c2_v1)")
    ap.add_argument("--hevc30", action="store_true", help="NTSC 30p (29.97p): record XAVC S 4K 30p 140M (or 200M w/ --pro-bitrate) as 10-bit 4:2:2 HEVC (hevc25_c2_v1)")
    ap.add_argument("--pro-bitrate", action="store_true", help="Opt-in (4k & menus-only ONLY): High-Bitrate 4K Cinema Encoder (200M/280M/150M) (bitrate_4k_pro_c2_v1); --mode multi already includes 4K Pro Bitrate natively")
    ap.add_argument("--si", action="store_true", help="5.7k: also enable 5.7K All-Intra XAVC S-I AVC 10-bit 4:2:2")
    ap.add_argument("--si-hevc", action="store_true", help="5.7k: record XAVC S-I 4K as 5.7K All-Intra HEVC 10-bit 4:2:2 @ 300 Mbps")
    ap.add_argument("--no-dsq", action="store_true", help="Skip Universal EVF/LCD/HDMI Anamorphic De-Squeeze (evffill_c2_v1 + dsqmenu_c2_v2; Open Gate modes & menus-only)")
    ap.add_argument("--no-tkhd-dsq", action="store_true", help="Skip Wave 48 Anamorphic Video Auto-Desqueeze (tkhd_dsq_c2_v1 L19 libmpr.so; 100%% pass-through when De-Squeeze Off)")
    ap.add_argument("--no-focusmap-og", action="store_true", help="Skip Sony Native Focus Map Full-Frame 45/45 Open Gate Fix (focusmap_og_c2_v1 L16)")
    ap.add_argument("--no-markers-og", action="store_true", help="Skip Full Open Gate 3:2 & CinemaScope 2.4:1 Sony Shooting Markers & free Grid Lines 1..4 (markers_og_c2_v1 L19)")
    ap.add_argument("--no-shutter", action="store_true", help="Skip Shutter Angle v22")
    ap.add_argument("--no-fx3", action="store_true", help="Skip Clean FX3 + Film Look Pack v3")
    ap.add_argument("--no-big6", action="store_true", help="Skip FX3/FX2 Big6 Home Screen v2")
    ap.add_argument("--no-cineei", action="store_true", help="Skip Dual-CPU True Cine EI / Cine EI Quick (ISO 800/3200 + Peaking coring)")
    ap.add_argument("--no-main-ctrl", action="store_true", help="Skip Main Control Cinema UX v2 + Big6 Touch/Fn/Custom Key pack")
    ap.add_argument("--no-sleepers", action="store_true", help="Skip 14 Verified Non-Licensed Cinema/AF Sleepers Pack")
    ap.add_argument("--no-flagship-sleepers", action="store_true", help="Skip Wave 49 Flagship Sleepers Pack (flagship_sleepers_c2_v1: PP7/8/9, Gamma Disp Assist S-Log2, Release Lag, Power Zoom Speed+Fn/CK, FTPES/SFTP, USB Auto, Bg Defocus & Step Zoom CKs)")
    ap.add_argument("--no-battery", action="store_true", help="Skip 3rd-party battery %% display restore + caution nag fix")
    ap.add_argument("--no-auto-eshutter", action="store_true", help="Skip Electronic Shutter & Silent Mode in AUTO (iAUTO) unlock")
    ap.add_argument("--no-big6-pro", action="store_true", help="Skip Big6 Pro UX + FX5 Amber/Gold Theme (1-button HOME Custom Key, Swipe Down Movie Fn, Preset Focus/Zoom 1..5)")
    ap.add_argument("--no-cinema-pro", action="store_true", help="Skip Cinema Pro Gems Pack (11 non-licensed FX3/FX2/a1II cinema unlocks)")
    ap.add_argument("--no-frontier", action="store_true", help="Skip Frontier Cinema Pack (Bright Mon Focus Mag, S1/S2 Recall Custom Hold, Audio Level Display, 20s Power Save)")
    ap.add_argument("--no-scopes", action="store_true", help="Skip Wave 15 9-Mode Cinema Scopes OSD v2 (Waveform/Vectorscope/Histogram/False Color/IRE/RGB Parade/Traffic Light/WF+Traffic)")
    ap.add_argument("--no-frame-guides", action="store_true", help="Skip Wave 15.1 Dual-Aspect Cinema Frame Guides, NEON Matte & Composition Grid 0x109 (frame_guides_c2_v1)")
    ap.add_argument("--no-mlut-ram", action="store_true", help="Skip Wave 15 Live S-Log3 33^3 .cube RAM MLUT Selector (mlut_ram_c2_v1)")
    ap.add_argument("--no-focus-rack", action="store_true", help="Skip Wave 15.1 1:1 Standby Punch-In + Closed-Loop A<->B Electronic Focus Rack + HUD pill (focus_rack_c2_v1)")
    ap.add_argument("--no-cinema-lab", action="store_true", help="Skip Wave 15.1 Dedicated 'Cinema Lab' Top-Level Hub — 13 children incl. Composition Grid 0x109 (cinema_lab_c2_v1 + cinema_lab_label_c2_v1)")
    ap.add_argument("--no-film-recipes", action="store_true", help="Skip Wave 15 Fuji/Leica/Kodak Film Recipes (film_recipes_c2_v1)")
    ap.add_argument("--no-play2560", action="store_true", help="Skip Dual-Res 4K (2560/1600)+1080p (1280) native in-camera playback + valid L5.2 level_idc + av-cam aspect compat")
    ap.add_argument("--no-play57proxy", action="store_true", help="Skip 5.7K/6.9K/6.1K/6.5K Instant In-Camera Proxy Playback Redirect + Wave 19 libmpr cinema playback compat")
    ap.add_argument("--no-play-cinema", action="store_true", help="Skip Wave 19 Cinema Playback Compat fixes only (avcam_aspect_compat_c2_v1 + play_cinema_compat_c2_v1)")
    ap.add_argument("--no-film-rolls", action="store_true", help="Skip Wave 15.1 Live Custom Film Rolls with PID 0x402f ISP refresh + '2BMT' toasts (film_rolls_c2_v1)")
    ap.add_argument("--no-xpan", action="store_true", help="Skip XPAN 65:24 & 2.35:1 Pano Crop Stills + Wave 15.1 60 fps OSD Toast/Grid/HUD Compositor v2")
    ap.add_argument("--no-stills-fx", action="store_true", help="Skip Stills Film FX, 33 MP Double Exposure & Anamorphic Stills JPEG Auto-Desqueeze Export (stills_fx_c2_v1)")
    ap.add_argument("--no-pixel-shift", action="store_true", help="Skip Wave 21.3 100%% Volatile Zero-NVRAM Pixel Shift Multi Shooting (pixel_shift_c2_v1, MID 0x130)")
    ap.add_argument("--no-digital-slate", action="store_true", help="Skip Wave 24 Digital TC Slate + Hardware Sync Beep + On-Set JSON Sidecar (digital_slate_c2_v1, Slot #16)")
    ap.add_argument("--no-lcd-cal", action="store_true", help="Skip Wave 24 Rear LCD D65 Studio & Warm Cinema Calibration (lcd_d65_cal_c2_v1, Slot #17)")
    ap.add_argument("--no-sd-unlock", action="store_true", help="Skip Wave 24 SD UHS-I / V30 / V60 / V90 Speed Class Unlock (sd_speed_unlock_c2_v1 L19)")
    ap.add_argument("--no-precap-timeshift", action="store_true", help="Skip Wave 24 Native CP Pre-Capture Timeshift 0.3s..1.0s (precap_timeshift_c2_v1, Slot #18)")
    ap.add_argument("--no-evf-debounce", action="store_true", help="Skip Wave 24 EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce + LCD-Only Lock (evf_auto_debounce_c2_v1, Slot #19)")
    ap.add_argument("--no-proxy-autogate", action="store_true", help="Skip Wave 32.1 Smart Proxy Auto-Gate (0x03554EF4: auto-mutes Proxy on 100/120/240p/FF60p/2CORE, keeps 24/25p ON) + ExcMgr INT_MIN Resume Crash Guard (0x02470F4C)")
    ap.add_argument("--no-swipe-clean-ui", action="store_true", help="Skip Wave 33.2 Smart Progressive Horizontal Touch-Swipe Clean UI (swipe_clean_ui_c2_v1, 0x01655500, 1,276 B cave, Stage-1/2 PRM 0x0930/0x0937/0x093E)")
    ap.add_argument("--no-cinema-textures", action="store_true", help="Skip Wave 25 ARRI-Style Optical Cinema Textures (cinema_textures_c2_v1, Slot #21, 0x0454)")
    ap.add_argument("--no-astro-macro", action="store_true", help="Skip Wave 25 Astro & Macro Lab: >30s Bulb + DoF Focus Stacker + 650nm Star HFR Meter (astro_macro_lab_c2_v1, Slot #22, 0x0057)")
    ap.add_argument("--no-film-fx-live", action="store_true", help="Skip Wave 26 Live Film FX: Real-Time ARM64 NEON Wide-Radius Halation + 35mm Band-Pass Grain Preview (film_fx_live_c2_v1, Slot #23, 0x0110)")
    ap.add_argument("--no-motion-lab", action="store_true", help="Skip Wave 28 Menu-Safe Motion Lab: Zero-ND Smooth Reflection NEON Stacker + Holy-Grail Exposure-Ramping Timelapse + Focus HyperTL (motion_lab_c2_v1, 0x044B)")
    ap.add_argument("--no-raw-stack", action="store_true", help="Skip Wave 48 In-Camera 14-Bit RAW NR Stack + Live Digital ND4-ND64 + CinemaDNG 1.4 (raw_stack_c2_v1, G02 Tools #14, 0x043E)")
    ap.add_argument("--no-ghost-overlay", action="store_true", help="Skip Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (ghost_overlay_c2_v1, G02 Tools #15, 0x02A5)")
    ap.add_argument("--no-pro-audio", action="store_true", help="Skip Wave 49 Pro Audio Lab + Dual-Mono -12 dB Safety Track & Limiter + VU/Phase/LTC (pro_audio_lab_c2_v1, G02 Tools #16, 0x03B4)")
    ap.add_argument("--no-cinema-vitals", action="store_true", help="Skip Wave 31 Cinema Vitals HUD + 2-Axis Level + 48C Thermal Shield + Black-Box CSV (cinema_vitals_c2_v1, G02 Tools #17, 0x03B7)")
    ap.add_argument("--no-cine-fiz", action="store_true", help="Skip Wave 31 4-Point Programmable Cine FIZ Focus Cue Sequencer (cine_fiz_cue_c2_v1, G02 Tools #18, 0x03B5)")
    ap.add_argument("--no-session-snap", action="store_true", help="Skip Wave 31 SD-Card Session Snapshot 22-Peer Save/Restore (session_snap_c2_v1, G01 Video #14, 0x0170)")
    ap.add_argument("--no-hw-ctrl", action="store_true", help="Skip Wave 32.3 Hardware Cinema Control: Front Physical REC Tally LED + Auto Bokeh-Safe Hybrid Shutter + Thermal LCD Auto-Dim + Force 120 Hz EVF (hw_cinema_ctrl_c2_v1, G01 Video #15, 0x0174)")
    ap.add_argument("--no-shutter-sound", action="store_true", help="Skip Wave 32.3 Custom Electronic Shutter Sounds: 5 integer-DSP presets + SD WAV + Preview (shutter_sound_c2_v1, G02 Tools #18, 0x016F)")
    ap.add_argument("--no-vertical-ntsc", action="store_true", help="Skip Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup (vertical_ntsc_c2_v1)")
    ap.add_argument("--no-ddx", action="store_true", help="Skip Wave 33.0 Bad-Pixel DDX Defective-Pixel Remapper (ddx_badpixel_c2_v1, G03 #1, 0x02A3)")
    ap.add_argument("--no-auto-recog", action="store_true", help="Skip Wave 33.0 Auto Subject AI Auto-Recognition (auto_recog_c2_v1, G03 #2, 0x00A8)")
    ap.add_argument("--no-focus-hold", action="store_true", help="Skip Wave 33.0 Focus-Hold Pro AF Lock & Smart Trigger (focus_hold_c2_v1, G03 #3, 0x0268)")
    ap.add_argument("--no-ultra-hdr", action="store_true", help="Skip Wave 33.0 ISO 21496-1 Ultra HDR Gain Map & Playback Badge (ultra_hdr_c2_v1, G03 #4, 0x0175)")
    ap.add_argument("--no-ibis-assist", action="store_true", help="Skip Wave 33.0 IBIS Stability Box & Zoom Focal Pill (ibis_assist_c2_v1, G03 #5, 0x02A6)")
    ap.add_argument("--no-menu-icons", action="store_true", help="Skip Wave 51 Menu Icons (48 Native 70x60 UXC) + Cinema Command Deck + Roll ID + Dual-DISP Hist/Level + Double-Tap ISO (menu_icons_ux_c2_v1, G03 #6, 0x0171)")
    ap.add_argument("--no-rec-mag", action="store_true", help="Skip Wave 43.0 Live Focus Magnifier During Active Movie Recording (rec_mag_c2_v1, G01 #17, 0x059F, 200 B AP cave 0x01654800)")
    ap.add_argument("--unfilter-lens", action="store_true", help="Opt-In Wave 33.0 3rd-Party Lens Unfilter & 12-Bit E-Shutter Burst Lab (lens_burst_unfilter_c2_v1, G03 #7, 0x03B8, Default OFF)")
    ap.add_argument("--arcade", "--arcade-optin", dest="arcade", action="store_true", help="Opt-In Wave 34.0 Camera Arcade Suite (arcade_optin_c2_v1, G03 #8, 0x0172, Default OFF, 0 mmap when Off)")
    ap.add_argument("--unlock-lang", action="store_true", help="Opt-in Wave 31 All-34 UI Language Unlock in Setup -> Language for JP/KR/CN bodies (lang_unlock_c2_v1, 0 NAND, 0 NVRAM; mutually exclusive with --force-english)")
    ap.add_argument("--force-english", action="store_true", help="Opt-in Wave 31 All-34 UI Language Unlock + 1-Click Force-English for JP/KR/CN bodies (lang_force_en_c2_v1, 0 NAND, 0 NVRAM; mutually exclusive with --unlock-lang)")
    ap.add_argument("--imola-master", action="store_true", help="Opt-in Wave 27 Imola2 Hardware Cinema Mastering (imola_cinema_master_c2_v1 L19: SM_NONE flat 16x16 @ 0x242794 + RC-table HevcSaoMode=0 & DbfAlpha/Beta=-6; 0 B cave, 0 B CP, Wake-Heal safe)")
    ap.add_argument("--tune-grain", action="store_true", help="[Legacy Wave 25 — prefer --imola-master] Opt-in Wave 25 imola_tune_grain_c2_v1 L19 (kept for backwards compatibility; use --imola-master for true SM_NONE + SAO=0 + DBF=-6)")
    ap.add_argument("--bt-mic", action="store_true", help="Opt-in Wave 28 Relocated Camera-Side Bluetooth Wireless Mic (avcam_bt_audio_c2_v1 L19 cave 0x089020/BTAB 0x46BF00 + bt_mic_c2_v1 L37, 0x0011; 0 Page-0, 0 B CP, Wake-Heal safe)")
    ap.add_argument("--bt-a2dp", "--bt-a2dp-mon", dest="bt_a2dp", action="store_true", help="Opt-in Wave 35 Wireless Bluetooth A2DP Headphone Monitoring (bt_a2dp_mon_c2_v1 L37 0x0294 + shared avcam_bt_audio_c2_v1 L19 BTAB 48 kHz live audio tap; 0 NAND, 0 NVRAM, Wake-Heal safe)")
    ap.add_argument("--bt-earbud-mic", action="store_true", help="Opt-in Wave 36 Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic (bt_earbud_mic_c2_v1 L37 0x02A4 + shared avcam_bt_audio_c2_v1 L19 BTAB 0x46BF00; bsa_server H4/eSCO + mSBC/CVSD; run Row 1 Probe first)")
    ap.add_argument("--field-triggers", "--auto-triggers", dest="field_triggers", action="store_true", help="Opt-in Wave 36 Field Triggers: Trap Focus, Motion, Lightning & Audio Clap Stills/Movie REC (field_triggers_c2_v1 L37 0x03FA, 0 NAND, 0 NVRAM)")
    ap.add_argument("--vintage-lens", action="store_true", help="Opt-in Wave 36 Vintage Manual Lens Focus-Peaking Sharpness Bar & 8-Slot Auto-IBIS Bank (vintage_lens_c2_v1 L37 0x0440, 0 NAND, 0 NVRAM)")
    ap.add_argument("--wifi-gallery", action="store_true", help="Opt-in Wave 36 PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & Volatile .cube Uploader (wifi_gallery_c2_v1 L37 0x026B, 0 NAND, 0 NVRAM)")
    ap.add_argument("--apple-live-photo", "--live-photo", dest="apple_live_photo", action="store_true", help="Opt-in Wave 37 Full-Frame Apple Live Photo: paired DCIM/100LIVE_ JPEG + 1.5s QuickTime .MOV with Apple Content Identifier UUID (apple_live_photo_c2_v1 L37 0x0280, 0 NAND, 0 NVRAM)")
    ap.add_argument("--face-af-burst", action="store_true", help="Opt-in Wave 37 Face-Only Video AF Hold & Smart Burst Buffer Cadence Throttle (face_af_burst_c2_v1 L37 0x0291, 0 NAND, 0 NVRAM)")
    ap.add_argument("--melanin-lab", "--melanin-tone", dest="melanin_lab", action="store_true", help="Opt-in Wave 38 Real-Tone Melanin Cinema Lab: MST 1-10 False Color (Rec.709/S-Log3 0ms HW IPSX MLUT), 4 spectral 33^3 Melanin MLUTs & Live Sheen/Shadow Spot Meter (melanin_tone_c2_v1 L37 0x028F, 0 NAND, 0 NVRAM)")
    ap.add_argument("--af-pro", "--af-pro-tune", dest="af_pro", action="store_true", help="Opt-in Wave 38 AF Pro & Melanin-Safe Face AE Tuning: Ver. 2.01 volatile AF/AE presets + frame_info_holder dual-read lock telemetry (af_pro_tune_c2_v1 L37 0x00A1, 0 NAND, 0 NVRAM)")
    ap.add_argument("--usb-mic", "--usb-audio-mic", dest="usb_mic", action="store_true", help="Opt-in Wave 39 USB-C UAC2 Digital Wireless Mic: 48 kHz digital audio + -6 dB dual-mono safety track via Ver. 2.01 snd-usb-audio.ko -> shared BTAB 0x46BF00 (usb_audio_mic_c2_v1 L37 0x0269 + avcam_bt_audio_c2_v1 L19, 0 NAND, 0 NVRAM)")
    ap.add_argument("--qr-labs", action="store_true", help="Opt-in Wave 39 Optical QR Sync & On-Screen Crew QR Renderer: pure-integer GF(256) RS optical scanner (!T/!S/!C) + 640x480 OSD QR cards (qr_labs_c2_v1 L37 0x026A, 0 NAND, 0 NVRAM)")
    ap.add_argument("--srt-monitor", "--srt-stream", dest="srt_monitor", action="store_true", help="Opt-in Wave 39 Zero-Cable Native Hardware SRT (:9000 AES-128 libsrt.so.1.4) + Constant-Time PIN-Gated Live Browser Monitor (:8089, srt_stream_c2_v1 L37 0x040B, 0 NAND, 0 NVRAM)")
    ap.add_argument("--anamorphic-ibis", action="store_true", help="Opt-in Wave 39 True Anamorphic IBIS Directional Scaling (1.33x-2.0x Yaw/Pitch 52 B volatile Thumb-2 CP hook @ 0x00C2FF40) + 90deg Vertiscope Auto-Sync (anamorphic_ibis_c2_v1 L37 0x040D, 0 NAND, 0 NVRAM)")
    ap.add_argument("--tc-jamsync", action="store_true", help="Opt-in Wave 43 Dual-Mode Studio Timecode Jam-Sync: 3.5mm SMPTE 12M LTC (2s jam & unplug) + LAN UDP :9042 TCJ1 + 1-Tap TOD RTC + Drift Monitor (tc_jamsync_c2_v1 L37 0x026C + shared BTAB, G04 #15, 0 NAND, 0 NVRAM)")
    ap.add_argument("--freed-vp", action="store_true", help="Opt-in Wave 43 Native FreeD D1 60Hz Virtual Production Camera Tracker (LAN UDP :40000) + SMPTE RIS camdkit Lens Sidecar Logger (freed_vp_c2_v1 L37 0x026D, G04 #16, 0 NAND, 0 NVRAM)")
    ap.add_argument("--midi-fiz", action="store_true", help="Opt-in Wave 43 Zero-Motor USB-C MIDI/HID Cinema FIZ Deck: velocity-damped Focus/Iris/ISO/Shutter/WB/REC + A-B Hard Stops via Ver. 2.01 USB-MIDI kmods (midi_fiz_c2_v1 L37 0x0319, G04 #17, 0 NAND, 0 NVRAM)")
    ap.add_argument("--instax-print", action="store_true", help="Opt-in Wave 44 Direct Bluetooth Instax Link Instant Printer (Mini / Square / Wide): native Ver. 2.01 libbsa.so BLE GATT Client + pure-integer .JPG/.ARW JPEG encoder + 0-film Dry-Run (instax_print_c2_v1 L37 0x02A8, G04 #18, 0 NAND, 0 NVRAM)")
    ap.add_argument("--rs-gyro", action="store_true", help="Opt-in Wave 46/49/51 Always-ON Open Gate 3:2 RTMD Vertical Fix + 1.04x/1.06x Gyro RS-Skew + HW Horizon Lock +-10/15 deg + zero-NVRAM auto-Active Movie SteadyShot & auto-restore (rs_gyro_rtmd_cp_c2_v1 L16 + rs_lab_menu_c2_v1 L37, Cinema Lab G03 #9 & Tab 2 G10; valid on --mode multi & --mode menus-only incl. --lab-lowrs, 0 NAND/NVRAM)")
    ap.add_argument("--usb-ssd", action="store_true", help="Opt-in Wave 47/48 Direct External USB-C SSD Movie Recording + Sony Beets 5V/900mA Host/VBUS Activation + exFAT Benchmark + Safe Eject (usb_ssd_rec_c2_v1 L37, Tab 7 Setup Option G13 Item [8] 0x045E; movie-only M4ROOT RW .got.plt routing, stills/SD isolated, stackable with Flagship/PAL/--lab-lowrs/--rs-gyro/Wake-Heal, 0 B RX cave, 0 NAND, 0 NVRAM)")
    ap.add_argument("--split-lut", action="store_true", help="Opt-in Wave 49/51 Live Touch-Drag Split-Screen LUT / Film Look Compare (split_lut_c2_v1 L37, Cinema Lab G03 #11 & Tab 2 G06 0x0133/0x05A44108; 10%%..90%% capacitive LCD wipe + frameless divider ticks + live 20^3 IPSX NEON wipe, 0 B RX cave, 0 NAND/NVRAM)")
    ap.add_argument("--cache-rec", action="store_true", help="Opt-in Wave 50/51 In-Camera Video Pre-Record / Cache Rec 3s/5s/10s Rolling MJPEG + 48 kHz Stereo PCM + SMPTE TC .MOV (cache_rec_c2_v1 L37, Cinema Lab G03 #12 & Tab 2 Media G01 0x00C0/0x05A8D7F8; Cinema Line PRE 3S/5S/10S safe-zone indicator + atomic DCIM/103PREC/PREC_####.MOV, 0 B RX cave, 0 NAND/NVRAM)")
    ap.add_argument("--step-crop", action="store_true", help="Opt-in Wave 50/51 RX1R III / Leica Q3 Lossless Digital Teleconverter 1.0x / 1.4x (16.8MP) / 2.0x (8.3MP) (step_crop_c2_v1 L37, Cinema Lab G03 #13 & Tab 2 G00 0x00B1/0x059F91D0; clean Leica/RX1R optical framelines + C2/Delete hold live 1.4x<->2.0x cycle + lossless MCU JPEG to DCIM/104CROP/, 0 B RX cave, 0 NAND/NVRAM)")
    ap.add_argument("--no-wake-heal", action="store_true", help="Skip RAM-only CP Wake-Heal (Flagship cp_wake_heal[_pal]_c2_v1 OR Wave 30 Universal Lab cp_wake_heal_lab_c2_v1; required when combining --af-spot)")
    ap.add_argument("--lab-wake-heal", action="store_true", help="Explicit alias enabling Wave 30 Universal Lab Wake-Heal (cp_wake_heal_lab_c2_v1; default-ON on compatible --mode menus-only Lab modes unless --no-wake-heal is passed)")
    ap.add_argument("--af-spot", action="store_true", help="Opt-in Wave 51 Custom Spot AF Box XS/XL & Cinema Bars — zero-crash sp-relative CP fix + Sony 640x480 reticle rescale + zero-NVRAM auto-Spot Focus Area switch & live reticle resize (af_spot_custom_{cp,reticle,menu}_c2_v1, Slot #20; pass --no-wake-heal on Flagship 2F/PAL or Lab modes)")
    ap.add_argument("--legacy-4k", action="store_true", help="Use legacy unconditional outsz2560/ogfile2560 instead of auto-safe multi-format 4K")
    ap.add_argument("--precap", action="store_true", help="Opt-in (requires --no-sleepers): include legacy experimental Pre-Capture (auto-skips precap_timeshift_c2_v1)")
    ap.add_argument("--highfps-scope", action="store_true", help="Opt-in (--mode menus-only): Mode A S35 4K 2.4:1 (3840x1600) @ 50p/60p (highfps_scope_cp + highfps_scope_file + 1600p playback)")
    ap.add_argument("--lab-scope120p", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 22 Non-Licensed 100%% FF 2x2-Binned 2.40:1 CinemaScope (3840x1600) @ 119.88p/100p via Stock FREE XAVC S HD 120p/100p (0 LICENSE_TYPE_4K120P; PRE-FLIGHT: set Movie -> Proxy Recording = OFF)")
    ap.add_argument("--lab-allfps", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 30 Unified All-FPS 3:2 Open Gate (24/25p 12-bit + 29.97p/50/59.94p 11-bit 4K 3:2 + 100/119.88p A4 1080p 3:2 FREE HD + dmmwb4688 + Lab Wake-Heal; PRE-FLIGHT: Proxy Recording = OFF)")
    ap.add_argument("--lab-6k30p-scope", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC): Wave 31 12-Bit Unbinned 6K (5760x2400) 2.40:1 CinemaScope @ 29.97p (+12.234 ms, dmmwb4688 + play57proxy_c2_v2 + Lab Wake-Heal; PRE-FLIGHT: Proxy Recording = OFF)")
    ap.add_argument("--lab-sq240p", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 32 True 239.76p 10x NTSC (1280x544) & 200p 8x PAL (1280x720) V-ROI S&Q + Normal Slow-Mo at 0 overclock + S&Q 10-bit 4:2:2 (sq240p_cp + sq240p_file + Lab Wake-Heal; PRE-FLIGHT: Proxy Recording = OFF)")
    ap.add_argument("--lab-58k-50p", action="store_true", help="Opt-in Lab R&D (--mode menus-only --pal): Wave 35 5.8K (5760x2400) 12-Bit Unbinned PAL 50p (T_ro=18.942 ms <= 19.2 ms, 0E/0W Oracle) + FF 3.5K Oversampled 1080p 50/59.94p (og58k_50p_cp + og58k_50p_file + dmmwb4688 + play57proxy + Lab Wake-Heal)")
    ap.add_argument("--lab-lowrs", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC & PAL): Wave 46 Low-Rolling-Shutter FF 4K 9.75 ms (23.98/25/29.97/50/59.94p) + FF HD 6.50 ms engine (low_rs_cp_c2_v1 + rs_lab_menu_c2_v1 + Lab Wake-Heal; ZERO av-cam/libmpr/DMM patches)")
    ap.add_argument("--lab-og1080-hfr", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 24 1080p 3:2 Open Gate (1920x1280) @ 50p / 59.94p / 100p PAL (og1080_hfr_cp + og1080_hfr_file)")
    ap.add_argument("--lab-og1080-120p", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 32 Dual-Geometry 1080p 3:2 Open Gate (1920x1280) @ 119.88p NTSC (95.54%%-FF 0-overclock) & 100p PAL (100.00%%-FF, 0E/0W Oracle, strictly FREE HD 120p/100p)")
    ap.add_argument("--lab-gate3-pal50", action="store_true", help="Opt-in Lab R&D (--mode menus-only --pal): Wave 24 Gate 3 Mode B PAL 50p 28-Blk 12-bit 2.40:1 CinemaScope (gate3_pal50_12b_cp + gate3_pal50_12b_file)")
    ap.add_argument("--lab-og30p-4k", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC): Wave 27 Full-Frame 4K 3:2 Open Gate (3840x2560) @ 29.97p (+20.96 ms, ZERO V-ROI, 0E/0W Oracle)")
    ap.add_argument("--lab-scope30p-12b", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC): Wave 27 Full-Frame 12-bit Unbinned 4K 2.40:1 CinemaScope (3840x1600) @ 29.97p (+12.23 ms, Gate 3 V-ROI bench lab mode)")
    ap.add_argument("--no-ff60p", action="store_true", help="Skip silicon-proven Gate 1 Uncropped FF 4K 60p (ff60p_base_c2_v1) + Cinema Lab live toggle (ff60p_menu_c2_v1)")
    ap.add_argument("--lab-raw-video", "--raw-video-lab", dest="lab_raw_video", action="store_true", help="Opt-in Lab R&D (--mode menus-only [recommended] or --mode multi; mutually exclusive with all other --lab-* CP flags): Wave 34 Path A Continuous 24p Internal Bayer RAW Video (raw_video_cp_c2_v1 + raw_video_c2_v1, /dev/pcidma + NEON LJ92 + 0-NAND Fsys .MLV v2.0 -> CinemaDNG 1.4, Default OFF)")
    ap.add_argument("--lab-pal50-ff", action="store_true", help="Opt-in Lab R&D (requires --mode multi --pal): Mode B PAL 50p 95%%-FF 2.4:1 (pal50_ff241_lab_c2_v1, 12-bit 19.46 ms)")
    ap.add_argument("--lab-ff60p-2f", action="store_true", help="Opt-in Lab R&D (--mode multi or menus-only): Wave 19e Native-0x0821 8-Lane Dual-Core Gate 2F FF 4K 60p (ff60p_2f_8lane_c2_v1: 8-lane MODE_SEL=0x08 r0111=0/r0652=3/r07d9=0 + live same-mode 0x0821->0x0821 SPI+SLVS-EC toggle in MainTick; default-OFF until toggled ON in Cinema Lab)")
    ap.add_argument("--lab-ff60p-2e", action="store_true", help="Opt-in Lab R&D (--mode multi or menus-only): Wave 19d Native-0x0821 Dual-Core Gate 2E v2 FF 4K 60p (ff60p_2e_v2_c2_v1: 6-lane 0x5002 SPI; superseded by --lab-ff60p-2f)")
    ap.add_argument("--lab-ff60p-2d", action="store_true", help="[DEPRECATED — SILICON HALT ON 0x0820 EXIT] Legacy Gate 2D-Fixed (ff60p_2d_fixed_c2_v1); use --lab-ff60p-2e instead")
    ap.add_argument("--lab-ff60p-2d-4336", action="store_true", help="[DEPRECATED — SILICON HALT ON 0x0820 EXIT] Legacy Gate 2D-Fixed 4336 (ff60p_2d_fixed_4336_c2_v1); use --lab-ff60p-2e instead")
    ap.add_argument("--lab-ff60p-2a", action="store_true", help="[DEPRECATED — CP ORACLE HANG] Legacy Gate 2A probe (ff60p_2a_c2_v1); DO NOT RUN ON SILICON — use --lab-ff60p-2e")
    ap.add_argument("--lab-ff60p", action="store_true", help="Opt-in Lab R&D (--mode multi or menus-only): Gate 2B Mode C Uncropped FF 3504px 60p/50p (+0x24c=4, 4-stripe NR, LRC<=2160)")
    ap.add_argument("--lab-ff60p-dual", action="store_true", help="[DEPRECATED — CP ORACLE HALT] Legacy Gate 2C probe (ff60p_dual_c2_v1); DO NOT RUN ON SILICON — use --lab-ff60p-2e")
    ap.add_argument("--lab-ff60p-og32", action="store_true", help="Opt-in Lab R&D (--mode multi): Mode C 3:2 Open Gate 3840x2560 @ 50p/60p + unified 24p/25p OG & og_menu (ff60p_lab_c2_v1 + ff60p_og32_file_c2_v1)")
    ap.add_argument("--lab-ff60p-baseline", action="store_true", help="Opt-in Lab R&D (--mode multi or menus-only): Gate 1 0x0b20 12-bit Control Baseline (ff60p_base_c2_v1)")
    ap.add_argument("--clear-result", default=None, help="64-hex SHA-256 of stale result file on camera RAM disk")
    ap.add_argument("--remove-library", default=None, help="64-hex SHA-256 of leftover /tmp/jiritsu/libJit.so to remove before step 1")
    ap.add_argument("--selftest", action="store_true", help="Run full one-session self-test on simulated camera (no USB)")
    ap.add_argument("--allow-local-builds", action="store_true",
                    help="Explicitly allow locally compiled, ELF/SONAME-verified helpers listed in helper_c2/local_pins.json (default unless --strict-pins is set)")
    ap.add_argument("--strict-pins", action="store_true",
                    help="Require exact upstream reference SHA-256 hashes (CUSTOM_PINS) even when helper_c2/local_pins.json is present")
    ap.add_argument("--telemetry", choices=TELEMETRY_CHOICES, default=None,
                    help="Level 36 READ-ONLY check/telemetry of one applied Level 37 menu, or 'all' to run all 61 Wave 51 L36 checks in ONE USB session (writes nothing to camera RAM). "
                         "Combine with --selftest (simulated), nothing (dry run) or --go (live USB)")
    ap.add_argument("--putback", action="store_true", help="Best-effort reverse-order RAM put-back (L38 -> L20 -> L17 -> L14 -> L6) restoring stock bytes in ONE USB session (continues past non-hard mailbox/DMM refusals; hard-stops on undo_incomplete)")
    ap.add_argument("--force-mismatch", action="store_true", help="Allow live --putback --go even when explicit flags/pins differ from saved camera_private/last_applied_suite.json (recovery remains UNVERIFIED)")
    ap.add_argument("--recovery-nonce", default=None, help="Optional 16-64 lowercase hex per-run nonce (or A7CII_RECOVERY_NONCE env) bound into RECOVERY_VERIFIED: RESTORED [nonce=<hex>]")
    ap.add_argument("--probe-identity", action="store_true",
                    help="100%% read-only pre-staging ILCE-7CM2 Ver. 2.01 identity gate check (0 staging, 0 writes, 0 deletes)")
    ap.add_argument("--probe-build-diff", action="store_true",
                    help="100%% read-only Issue #15 build-diff diagnostic comparing camera RAM libmpr.so & appFw.so against local unpacked 2025101101 (0 writes, 0 PII, 0 Sony bytes)")
    ap.add_argument("--unpacked-dir", default=None,
                    help="Optional path to locally unpacked canonical Ver. 2.01 (2025101101) firmware directory for --probe-build-diff")
    ap.add_argument("--putback-last", action="store_true", help="Reverse-order RAM put-back using the exact step list saved in camera_private/last_applied_suite.json from the last successful --go apply")
    ap.add_argument("--heal-bkid", action="store_true",
                    help="Standalone opt-in Wave 45 BKID RAM Mirror Sanitizer (heal_bkid_c2_v1 L16): restores pre-v45.0 dirty 0x01A53494..97 -> 00 00 00 00 and 0x01AC56D6..D7 -> 100,166 without NAND reflash")
    ap.add_argument("--legacy-step-by-step", action="store_true",
                    help="Disable /tmp_wbshd RAM super-loader batching and stage each forward step .so individually via one_session.py")
    ap.add_argument("--go", action="store_true", help="Send to live camera over USB (non-interactive)")
    return ap


def build_plan(args, OG) -> list:
    """Return the ordered one-session step tuples (level, design, sha, facts, what) for validated `args`.

    Single source of truth shared by run_wave10_smoke.py (QEMU) and the companion apps' step counts.
    """
    OUTSZ_SAFE_NTSC = (16, "outsz2560_safe_c2_v3", CUSTOM_PINS[(16, "outsz2560_safe_c2_v3")], "level1617",
                       "Dual-Res Auto-Safe cpapp v3 (NTSC): 4K 3840x2560 + 1080p 1920x1280 @ 24p; stock 16:9 @ 30/50/60/120p, S&Q/TL & Proxy + 0x880 30p restore")
    OUTSZ_SAFE_PAL  = (16, "outsz2560_safe_pal_c2_v3", CUSTOM_PINS[(16, "outsz2560_safe_pal_c2_v3")], "level1617",
                       "Dual-Res Auto-Safe cpapp v3 (PAL): 4K 3840x2560 + 1080p 1920x1280 @ 25p; stock 16:9 @ 50/100p, S&Q/TL & Proxy")
    OGFILE_SAFE_NTSC = (19, "ogfile2560_safe_c2_v3", CUSTOM_PINS[(19, "ogfile2560_safe_c2_v3")], "level1920",
                        "Dual-Res Auto-Safe encoder+MP4 v3 (NTSC): 4K 3840x2560 & 1080p 1920x1280 @ 24p (incl. XAVC S 8-bit, L5.1); stock 16:9 @ 30/50/60/120p, S&Q/TL & Proxy")
    OGFILE_SAFE_PAL  = (19, "ogfile2560_safe_pal_c2_v3", CUSTOM_PINS[(19, "ogfile2560_safe_pal_c2_v3")], "level1920",
                        "Dual-Res Auto-Safe encoder+MP4 v3 (PAL): 4K 3840x2560 & 1080p 1920x1280 @ 25p (incl. XAVC S 8-bit, L5.1); stock 16:9 @ 50/100p, S&Q/TL & Proxy")
    PLAY2560_STEP = (19, "play2560_c2_v2", CUSTOM_PINS[(19, "play2560_c2_v2")], "level1920",
                     "All-OG 4K/5.7K/6.9K + 1080p playback gates (Wave 12): 6-way chk_h6 {2160,2560,1600,3840,2400,2880}, L5.2/L6.0 HEVC, Mp4Valid_4K aspect")
    AVDEC_OG_STEP = (19, "avdec_og_c2_v2", CUSTOM_PINS[(19, "avdec_og_c2_v2")], "level1920",
                     "Dual-Res native in-camera playback + 90-vsync underflow grace (Wave 13, av-cam.bin 0x0fd8c8/0x0fd9c4 VIPT + 4096x2560 LongGOP/S-I + 1920x1280 HD)")
    AVCAM_ASPECT_COMPAT_STEP = (19, "avcam_aspect_compat_c2_v1", CUSTOM_PINS[(19, "avcam_aspect_compat_c2_v1")], "level1920",
                                "Wave 19 av-cam.bin imola_dec_state::get_aspect_ratio L19/20 VIPT compat (accepts 1280/1600/2400/2560/2880/3840/4608 cinema heights)")
    PLAY_CINEMA_COMPAT_STEP = (19, "play_cinema_compat_c2_v1", CUSTOM_PINS[(19, "play_cinema_compat_c2_v1")], "level1920",
                               "Wave 19 libmpr.so 5.7K/6.9K/2.40:1/24.000p/Pro-Bitrate playback compat (PROF + QualityLevel + >256KB moov box-aware proxy & 2.40:1 aspect)")
    OG57CP_SAFE_NTSC = (16, "og57cp_safe_c2_v2", CUSTOM_PINS[(16, "og57cp_safe_c2_v2")], "level1617",
                        "Auto-Safe 5.7K+1080p cpapp v2 (NTSC): 5760x3840 + 1920x1280 @ 24p; stock 16:9 @ 30/50/60/120p, S&Q/TL & Proxy + 0x880 30p restore")
    OG57CP_SAFE_PAL  = (16, "og57cp_safe_pal_c2_v2", CUSTOM_PINS[(16, "og57cp_safe_pal_c2_v2")], "level1617",
                        "Auto-Safe 5.7K+1080p cpapp v2 (PAL): 5760x3840 + 1920x1280 @ 25p; stock 16:9 @ 50/100p, S&Q/TL & Proxy")
    OG69CP_SAFE_NTSC = (16, "ogan69cp_safe_c2_v2", CUSTOM_PINS[(16, "ogan69cp_safe_c2_v2")], "level1617",
                        "Auto-Safe 6.9K cpapp v2 (NTSC): 6912x2880 @ 24p; stock 16:9 @ 30/50/60/120p, 1080p, S&Q/TL & Proxy + 0x880 30p restore")
    OG69CP_SAFE_PAL  = (16, "ogan69cp_safe_pal_c2_v2", CUSTOM_PINS[(16, "ogan69cp_safe_pal_c2_v2")], "level1617",
                        "Auto-Safe 6.9K cpapp v2 (PAL): 6912x2880 @ 25p; stock 16:9 @ 50/100p, 1080p, S&Q/TL & Proxy")
    OGFILE57_SAFE_NTSC = (19, "ogfile57_safe_c2_v2", CUSTOM_PINS[(19, "ogfile57_safe_c2_v2")], "level1920",
                          "Auto-Safe 5.7K+1080p encoder+MP4 v2 (NTSC): 5760x3840 (HS/S/S-I) + 1920x1280 (L5.1) @ 24p; stock 16:9 @ 30/50/60/120p, S&Q/TL & Proxy")
    OGFILE57_SAFE_PAL  = (19, "ogfile57_safe_pal_c2_v2", CUSTOM_PINS[(19, "ogfile57_safe_pal_c2_v2")], "level1920",
                          "Auto-Safe 5.7K+1080p encoder+MP4 v2 (PAL): 5760x3840 (HS/S/S-I) + 1920x1280 (L5.1) @ 25p; stock 16:9 @ 50/100p, S&Q/TL & Proxy")
    OGFILE69_SAFE_NTSC = (19, "ogfile69_safe_c2_v2", CUSTOM_PINS[(19, "ogfile69_safe_c2_v2")], "level1920",
                          "Auto-Safe 6.9K encoder+MP4 v2 (NTSC): 6912x2880 (HS/S/S-I) @ 24p; stock 16:9 @ 30/50/60/120p, 1080p, S&Q/TL & Proxy")
    OGFILE69_SAFE_PAL  = (19, "ogfile69_safe_pal_c2_v2", CUSTOM_PINS[(19, "ogfile69_safe_pal_c2_v2")], "level1920",
                          "Auto-Safe 6.9K encoder+MP4 v2 (PAL): 6912x2880 (HS/S/S-I) @ 25p; stock 16:9 @ 50/100p, 1080p, S&Q/TL & Proxy")
    OGFILE57_PROXY = (19, "ogfile57_proxy_c2_v5", CUSTOM_PINS[(19, "ogfile57_proxy_c2_v5")], "level1920",
                      "5.7K 3:2 (5760x3840) encoder+MP4 (legacy/SI-HEVC compat; proxy-safe PROF delegated to play57proxy_c2_v2)")
    OGFILE69_PROXY = (19, "ogfile69_proxy_c2_v5", CUSTOM_PINS[(19, "ogfile69_proxy_c2_v5")], "level1920",
                      "6.9K 2.4:1 (6912x2880) encoder+MP4 (proxy-safe PROF delegated to play57proxy_c2_v2)")
    OGFILE61_PROXY = (19, "ogfile6144x4096_proxy_c2_v1", CUSTOM_PINS[(19, "ogfile6144x4096_proxy_c2_v1")], "level1920",
                      "6.1K 3:2 (6144x4096, PAL 25p, 10-bit 4:2:2 @ 300 Mbps, proxy-safe PROF)")
    OGFILE65_PROXY = (19, "ogfile6528x4288_proxy_c2_v1", CUSTOM_PINS[(19, "ogfile6528x4288_proxy_c2_v1")], "level1920",
                      "6.5K 3:2 (6528x4288, PAL 25p, near-7K @ 300 Mbps, proxy-safe PROF)")
    OGFILE57_43_PROXY = (19, "ogfile5760x4224_proxy_c2_v1", CUSTOM_PINS[(19, "ogfile5760x4224_proxy_c2_v1")], "level1920",
                         "5.7K 4:3 (5760x4224, PAL 25p, 10-bit 4:2:2 @ 300 Mbps, proxy-safe PROF)")
    PLAY57PROXY_STEP = (19, "play57proxy_c2_v2", CUSTOM_PINS[(19, "play57proxy_c2_v2")], "level1920",
                        "5.7K/6.9K Proxy Redirect, Cross-Codec Reopen & Per-Clip Aspect Bridge v2 (Wave 14): Cave 2 open_fmt/reopen_flag + 720p 24p sp=0x34->0x11 + zero-wedge No-Proxy recovery + 0x459f10 bridge")
    HEVC30_STEP = (OG.HEVC25[0], OG.HEVC25[1], OG.HEVC25[2], OG.HEVC25[3],
                   "NTSC 30p (29.97p): XAVC S 4K 30p 4:2:2 10-bit records HEVC (140M stock / 200M w/ --pro-bitrate)")
    BITRATE_4K_PRO_STEP = (19, "bitrate_4k_pro_c2_v1", CUSTOM_PINS[(19, "bitrate_4k_pro_c2_v1")], "level1920",
                           "High-Bitrate 4K Cinema Encoder (200M 24/25/30p 10b, 280M 50/60p 10b, 150M 8b)")
    SHUTTER_STEP = (19, "shutter_dial_c2_v22", CUSTOM_PINS[(19, "shutter_dial_c2_v22")], "level1920",
                    "Shutter Angle v22 (Wave 19 F-01): 0 busy drives, pending_exit_ang @ appFw+0x804a37c deterministic 180->1/50 convergence, Flex Tv Auto->Manual")
    FX3_STEP = (19, "fx3_pack_c2_v3", CUSTOM_PINS[(19, "fx3_pack_c2_v3")], "level1920",
                "Clean FX3 + Film Look Pack v3: FL2/FL3, Embed LUT File (0 dupes), Cam ID+Reel#, Display File Name, Speed Boost")
    BIG6_STEP = (19, "big6_home_c2_v2", CUSTOM_PINS[(19, "big6_home_c2_v2")], "level1920",
                 "FX3/FX2 Big6 Home Screen v2 (Wave 11): scr7286_0001 + unlocked Shooting Screen container (0x5a66ba4) + volatile auto-default Swipe Down (0 NVRAM)")
    CINEEI_CP_STEP = (16, "cineei_cp_c2_v1", CUSTOM_PINS[(16, "cineei_cp_c2_v1")], "level1617",
                      "Dual-CPU Cine EI (cpapp-b.bin): BaseSens 1/2 forwarding + Dual Native ISO 800/3200 HCG/LCG gates")
    CINEEI_UI_STEP = (19, "cineei_ui_c2_v4", CUSTOM_PINS[(19, "cineei_ui_c2_v4")], "level1920",
                      "Dual-CPU Cine EI v4 (Wave 12): IPC 0x15f chokepoint (0 +7EV banding), Still-safe PID 0x4029, 20 direct-ADRP clamps, real HAITA, fixed Peaking step-down Tramp3")
    MAIN_CTRL_STEP = (19, "main_control_c2_v2", CUSTOM_PINS[(19, "main_control_c2_v2")], "level1920",
                      "Main Control Cinema UX v2 (Wave 34): Movie Main 1/2 + clean Stills Main 1 battery-corner clearance (max_slot=18) + distinct 70x60 icons + Big6/Fn/Custom Key")
    SLEEPER_STEP = (19, "sleeper_pack_c2_v1", CUSTOM_PINS[(19, "sleeper_pack_c2_v1")], "level1920",
                    "14 Non-Licensed Sleepers (Wave 11): dead MonOffDurRec removed, Shoot Timing Display Stills-only gated, 16:9 Marker, Preset Focus/Zoom, Face Mem, WB Size, Audio Vol 0-5, Vert HUD, Power OFF w/ Mon, Top Image, Index 12/25, Touch PB-Only")
    BATTERY_STEP = (19, "battery_ui_c2_v1", CUSTOM_PINS[(19, "battery_ui_c2_v1")], "level1920",
                    "3rd-Party Battery UI Fix: restore real % display + suppress 0x450 caution nag (keeps charging & thermal safety 100% stock)")
    AUTO_ESHUTTER_STEP = (19, "auto_eshutter_c2_v1", CUSTOM_PINS[(19, "auto_eshutter_c2_v1")], "level1920",
                          "Electronic Shutter & Silent Mode in AUTO (iAUTO): lifts legacy BEFORE_RS_MODEL exclusion rule (0 RX, 0 CP, 0 NVRAM)")
    BIG6_PRO_STEP = (19, "big6_pro_c2_v1", CUSTOM_PINS[(19, "big6_pro_c2_v1")], "level1920",
                     "Big6 Pro UX + Wave 48 FX5 Amber/Gold Theme + Cinema Custom Keys & Fn: Swipe Down Movie Fn + 1-button HOME CK + Swipe-Up dismiss, Preset Focus/Zoom 1..5, Audio Vol")
    FLAGSHIP_SLEEPERS_STEP = (19, "flagship_sleepers_c2_v1", CUSTOM_PINS[(19, "flagship_sleepers_c2_v1")], "level1920",
                              "Wave 49 Flagship Sleepers Pack (7 verified native Ver. 2.01 unlocks: PP7/8/9 S-Log2/3, Gamma Disp Assist S-Log2, Release Lag Fastest/Stable, Power Zoom Speed+Fn/CK, FTPES/SFTP, USB Auto MSC/MTP, Bg Defocus & Step Zoom CKs; 0 NAND/NVRAM)")
    CINEMA_PRO_STEP = (19, "cinema_pro_pack_c2_v1", CUSTOM_PINS[(19, "cinema_pro_pack_c2_v1")], "level1920",
                       "Cinema Pro Gems Pack: 11 non-licensed FX3/FX2/a1II cinema workflow unlocks (Fn/Custom Key/Dial & playback/monitor UX)")
    FRONTIER_STEP = (19, "frontier_cinema_c2_v1", CUSTOM_PINS[(19, "frontier_cinema_c2_v1")], "level1920",
                     "Frontier Cinema Pack: Focus Mag during Bright Mon, S1/S2 Recall Custom Hold, Audio Level Display (MID 0x159), Power Save 20 Sec")
    SCOPE_OSD_STEP = (37, "scope_osd_c2_v1", CUSTOM_PINS[(37, "scope_osd_c2_v1")], "level3638",
                      "11-Mode Zero-Ghosting ARM64 NEON Cinema Scopes OSD v3 (Wave 19): pinned e_avail=0x50 + EVF margin_b=80 (0px collision) + EL Zone & Astro Red")
    FRAME_GUIDES_STEP = (37, "frame_guides_c2_v1", CUSTOM_PINS[(37, "frame_guides_c2_v1")], "level3638",
                         "Dual-Aspect Frame Guides, NEON Matte & Master 23-Grid Composition Atlas 0x166 (Wave 15.2): 12 guides + 6 mattes + 23 pro composition grids")
    MLUT_RAM_STEP = (37, "mlut_ram_c2_v1", CUSTOM_PINS[(37, "mlut_ram_c2_v1")], "level3638",
                     "Spectral Hardware 3D-MLUT v4 (Wave 27): 11 pure-integer spectral built-ins (ARRI Reveal 709, Kodak 2383 D65/D55, Fuji 3513DI, CineStill 800T, Tri-X, Mono Clip, Tier-A MLSP) + 16-slot pool (27 native rows)")
    FOCUS_RACK_STEP = (37, "focus_rack_c2_v1", CUSTOM_PINS[(37, "focus_rack_c2_v1")], "level3638",
                       "Row 0 Off (Standby) + 1:1 Standby Punch-In ('1:1 ON · HALF-SHUTTER EXIT', 1-tap exit) + Closed-Loop A<->B Focus Rack + Hyperfocal Lock + AF Limiter (Wave 32.2)")
    CINEMA_LAB_MP_STEP = (19, "cinema_lab_c2_v1", CUSTOM_PINS[(19, "cinema_lab_c2_v1")], "level1920",
                          "Wave 51 4-Group 'Cinema Lab' Hub static tables (G01 Video 17 + G02 Tools 18 + G03 Pro Lab 13/18 mirroring 5 W46-50 Labs + G04 Frontier 18 = 66 tools, Cont008=18 <= 18, ZERO >20 SEGV)")
    CINEMA_LAB_LABEL_STEP = (37, "cinema_lab_label_c2_v1", CUSTOM_PINS[(37, "cinema_lab_label_c2_v1")], "level3638",
                             "Wave 51 4-Group 'Cinema Lab' Hub 86 ASLR pointers & 6-slot runtime labelizer (G03 Pro Lab 13/18; Tab0 n_groups 1->5 activates LAST, hides FIRST)")
    FILM_RECIPES_STEP = (37, "film_recipes_c2_v1", CUSTOM_PINS[(37, "film_recipes_c2_v1")], "level3638",
                         "9 Fuji/Leica/Kodak Film Recipes (Wave 15): atomic Roll-before-CL + pure-RAM WB Shift + Stills FX + XPAN + exact restore on Off")
    OG_MULTI_CP_NTSC = (16, "og_multi_cp_w15_c2_v1", CUSTOM_PINS[(16, "og_multi_cp_w15_c2_v1")], "level1617",
                        "Wave 15.1 Unified 6-Mode Open Gate cpapp (NTSC): 1080p HD 0x004c0e1a fix + stock 4K 60p parity + frees 0x00c2f5c0..0x00c2fc3f for Lab R&D")
    OG_MULTI_CP_PAL  = (16, "og_multi_cp_pal_w15_c2_v1", CUSTOM_PINS[(16, "og_multi_cp_pal_w15_c2_v1")], "level1617",
                        "Wave 15.1 Unified 6-Mode Open Gate cpapp (PAL): 1080p HD 0x004c0e1a fix + stock 4K 50p parity + frees 0x00c2f5c0..0x00c2fc3f for Lab R&D")
    OG_MULTI_FILE_NTSC = (19, "og_multi_file_w15_c2_v1", CUSTOM_PINS[(19, "og_multi_file_w15_c2_v1")], "level1920",
                          "Wave 15.1 Unified 6-Mode Open Gate encoder+MP4 (NTSC): 24p OG/CinemaScope + stock 4K 60p 2160 parity + 4K Pro Bitrate")
    OG_MULTI_FILE_PAL  = (19, "og_multi_file_pal_w15_c2_v1", CUSTOM_PINS[(19, "og_multi_file_pal_w15_c2_v1")], "level1920",
                          "Wave 15.1 Unified 6-Mode Open Gate encoder+MP4 (PAL): 25p OG/CinemaScope + stock 4K 50p 2160 parity + 4K Pro Bitrate")
    HIGHFPS_SCOPE_CP_STEP = (16, "highfps_scope_cp_c2_v1", CUSTOM_PINS[(16, "highfps_scope_cp_c2_v1")], "level1617",
                             "Opt-In Mode A (100%-SAFE GO) S35 4K 2.4:1 (3840x1600) @ 50p/60p cpapp SyncRCCalc (0 sensor edits, S&Q/TL safe)")
    HIGHFPS_SCOPE_FILE_STEP = (19, "highfps_scope_file_c2_v1", CUSTOM_PINS[(19, "highfps_scope_file_c2_v1")], "level1920",
                               "Opt-In Mode A (100%-SAFE GO) S35 4K 2.4:1 (3840x1600) @ 50p/60p encoder+MP4 (36 profiles, stock elst, Proxy/S&Q untouched)")
    SCOPE120P_CP_STEP = (16, "scope120p_cp_c2_v1", CUSTOM_PINS[(16, "scope120p_cp_c2_v1")], "level1617",
                         "OPT-IN LAB R&D Wave 22 Non-Licensed 100% FF 2x2-Binned 2.40:1 CinemaScope @ 119.88p/100p cpapp (Stock FREE XAVC S HD 120p/100p -> Dual-Core 0x0b21 8L V-ROI 3504x1460 -> 4336x1806 1:1 LRC, T_ro=7.94ms)")
    SCOPE120P_FILE_STEP = (19, "scope120p_file_c2_v1", CUSTOM_PINS[(19, "scope120p_file_c2_v1")], "level1920",
                           "OPT-IN LAB R&D Wave 22 Non-Licensed 2.40:1 CinemaScope 3840x1600 @ 119.88p/100p encoder+MP4 (4 Stock FREE HD 120p/100p profiles -> 2CORE_ESRAM_SPEED AVC L6.0, stock elst, 0 LICENSE_TYPE_4K120P)")
    OG_ALLFPS_CP_STEP = (16, "og_allfps_cp_c2_v1", CUSTOM_PINS[(16, "og_allfps_cp_c2_v1")], "level1617",
                         "OPT-IN LAB R&D Wave 30 Unified All-FPS 3:2 Open Gate cpapp (24/25p 12-bit 7008x4672 + 29.97p/50/59.94p 11-bit 3504x2328 + 100/119.88p A4 2134x1422, 0E/0W Oracle)")
    OG_ALLFPS_FILE_STEP = (19, "og_allfps_file_c2_v1", CUSTOM_PINS[(19, "og_allfps_file_c2_v1")], "level1920",
                           "OPT-IN LAB R&D Wave 30 Unified All-FPS 3:2 Open Gate encoder+MP4 (104 descriptors: 4K 3840x2560 @ 24/25/30/50/60p + FREE HD 1920x1280 @ 100/120p)")
    OG6K30P_SCOPE_CP_STEP = (16, "og6k30p_scope_cp_c2_v1", CUSTOM_PINS[(16, "og6k30p_scope_cp_c2_v1")], "level1617",
                             "OPT-IN LAB R&D Wave 31 6K (5760x2400) 12-Bit Unbinned 2.40:1 CinemaScope @ 29.97p cpapp (+12.234 ms, 414.30 MP/s, 0E/0W Oracle)")
    OG6K30P_SCOPE_FILE_STEP = (19, "og6k30p_scope_file_c2_v1", CUSTOM_PINS[(19, "og6k30p_scope_file_c2_v1")], "level1920",
                               "OPT-IN LAB R&D Wave 31 6K (5760x2400) 12-Bit 2.40:1 CinemaScope @ 29.97p encoder+MP4 (21 exclusive f8==2 profiles, fr==3 ONLY)")
    SQ240P_CP_STEP = (16, "sq240p_cp_c2_v1", CUSTOM_PINS[(16, "sq240p_cp_c2_v1")], "level1617",
                      "OPT-IN LAB R&D Wave 32 True 239.76p 10x NTSC (1280x544) & 200p 8x PAL (1280x720) V-ROI S&Q + Normal cpapp (0 overclock, 0E/0W Oracle)")
    SQ240P_FILE_STEP = (19, "sq240p_file_c2_v1", CUSTOM_PINS[(19, "sq240p_file_c2_v1")], "level1920",
                        "OPT-IN LAB R&D Wave 32 True 239.76p 10x NTSC & 200p 8x PAL encoder+MP4 (24 HD/S&Q profiles incl. S&Q 10-bit 4:2:2)")
    OG1080_HFR_CP_STEP = (16, "og1080_hfr_cp_c2_v1", CUSTOM_PINS[(16, "og1080_hfr_cp_c2_v1")], "level1617",
                          "OPT-IN LAB R&D Wave 24 1080p 3:2 Open Gate @ 50/59.94/100p PAL cpapp (1920x1280 3:2 OG HFR)")
    OG1080_HFR_FILE_STEP = (19, "og1080_hfr_file_c2_v1", CUSTOM_PINS[(19, "og1080_hfr_file_c2_v1")], "level1920",
                            "OPT-IN LAB R&D Wave 24 1080p 3:2 Open Gate 1920x1280 @ 50/59.94/100p PAL encoder+MP4 (51 HD profiles, 1-core esram=0xb40, AVC L5.1/HEVC L5.0)")
    OG1080_120P_CP_STEP = (16, "og1080_120p_cp_c2_v1", CUSTOM_PINS[(16, "og1080_120p_cp_c2_v1")], "level1617",
                           "OPT-IN LAB R&D Wave 32 Dual-Geometry 1080p 3:2 Open Gate @ 119.88p NTSC (95.54%-FF) / 100p PAL (100.00%-FF) cpapp (0 overclock, 0E/0W Oracle)")
    OG1080_120P_FILE_STEP = (19, "og1080_120p_file_c2_v1", CUSTOM_PINS[(19, "og1080_120p_file_c2_v1")], "level1920",
                             "OPT-IN LAB R&D Wave 28 1080p 3:2 Open Gate 1920x1280 @ 119.88p NTSC / 100p PAL encoder+MP4 (4 FREE HD 120p/100p profiles, 1-core AVC L5.2)")
    GATE3_PAL50_12B_CP_STEP = (16, "gate3_pal50_12b_cp_c2_v1", CUSTOM_PINS[(16, "gate3_pal50_12b_cp_c2_v1")], "level1617",
                               "OPT-IN LAB R&D Wave 24 Gate 3 Mode B PAL 50p 28-Blk 12-bit 2.40:1 CinemaScope cpapp (FF 12-bit 50p)")
    GATE3_PAL50_12B_FILE_STEP = (19, "gate3_pal50_12b_file_c2_v1", CUSTOM_PINS[(19, "gate3_pal50_12b_file_c2_v1")], "level1920",
                                 "OPT-IN LAB R&D Wave 24 Gate 3 Mode B PAL 50p 2.40:1 CinemaScope 3840x1600 encoder+MP4 (18 4K 50p PAL profiles)")
    OG30P_4K_CP_STEP = (16, "og30p_4k_cp_c2_v1", CUSTOM_PINS[(16, "og30p_4k_cp_c2_v1")], "level1617",
                        "OPT-IN LAB R&D Wave 27 Full-Frame 4K 3:2 Open Gate @29.97p cpapp (11-bit 8L MODE_SEL=0x08 3504x2328, +20.96ms, 0 V-ROI, 0E/0W Oracle)")
    OG30P_4K_FILE_STEP = (19, "og30p_4k_file_c2_v1", CUSTOM_PINS[(19, "og30p_4k_file_c2_v1")], "level1920",
                          "OPT-IN LAB R&D Wave 27 Full-Frame 4K 3:2 Open Gate 3840x2560 @29.97p encoder+MP4 (21 exclusive f8==2 profiles, fr==3 ONLY)")
    SCOPE30P_12B_CP_STEP = (16, "scope30p_12b_cp_c2_v1", CUSTOM_PINS[(16, "scope30p_12b_cp_c2_v1")], "level1617",
                            "OPT-IN LAB R&D Wave 27 Full-Frame 12-bit Unbinned 4K 2.40:1 CinemaScope @29.97p cpapp (MODE_SEL=0x02 30-blk V-ROI 7008x2880, +12.23ms)")
    SCOPE30P_12B_FILE_STEP = (19, "scope30p_12b_file_c2_v1", CUSTOM_PINS[(19, "scope30p_12b_file_c2_v1")], "level1920",
                              "OPT-IN LAB R&D Wave 27 Full-Frame 12-bit 4K 2.40:1 CinemaScope 3840x1600 @29.97p encoder+MP4 (21 exclusive f8==2 profiles, fr==3 ONLY)")
    LAB_PAL50_FF_STEP = (16, "pal50_ff241_lab_c2_v1", CUSTOM_PINS[(16, "pal50_ff241_lab_c2_v1")], "level1617",
                         "OPT-IN LAB R&D Mode B (PAL 50p 95%-FF 2.4:1): 7008x2784 -> 3840x1600, 12-bit dual-core, 19.46 ms, DfeCoreCtrl + Strongly-Ordered fixed")
    LAB_FF60P_STEP = (16, "ff60p_lab_c2_v1", CUSTOM_PINS[(16, "ff60p_lab_c2_v1")], "level1617",
                      "OPT-IN LAB R&D Gate 2B Mode C (Uncropped FF 3504px 60p/50p): MODE_SEL=0x08 + +0x24c=4 + 4-stripe 880px NR + LRC<=2160")
    LAB_FF60P_2A_STEP = (16, "ff60p_2a_c2_v1", CUSTOM_PINS[(16, "ff60p_2a_c2_v1")], "level1617",
                         "OPT-IN LAB R&D Gate 2A 11-bit Probe: MODE_SEL=0x08 + stock 0x5002 2:1 H-decim (1754x1968->1744x982, +0x24c=4)")
    LAB_FF60P_DUAL_STEP = (16, "ff60p_dual_c2_v1", CUSTOM_PINS[(16, "ff60p_dual_c2_v1")], "level1617",
                           "[DEPRECATED — CP ORACLE HALT] Legacy Gate 2C probe (use --lab-ff60p-2e instead)")
    LAB_FF60P_2D_STEP = (16, "ff60p_2d_fixed_c2_v1", CUSTOM_PINS[(16, "ff60p_2d_fixed_c2_v1")], "level1617",
                         "[DEPRECATED — SILICON HALT ON 0x0820 EXIT] Legacy Wave 19b Gate 2D-Fixed (use --lab-ff60p-2e instead)")
    LAB_FF60P_2D_4336_STEP = (16, "ff60p_2d_fixed_4336_c2_v1", CUSTOM_PINS[(16, "ff60p_2d_fixed_4336_c2_v1")], "level1617",
                              "[DEPRECATED — SILICON HALT ON 0x0820 EXIT] Legacy Wave 19b Gate 2D-Fixed 4336 (use --lab-ff60p-2e instead)")
    LAB_FF60P_2E_STEP = (16, "ff60p_2e_v2_c2_v1", CUSTOM_PINS[(16, "ff60p_2e_v2_c2_v1")], "level1617",
                         "OPT-IN LAB R&D Wave 19d Native-0x0821 Gate 2E v2 Default-OFF Dual-Core FF 4K 60p (6-lane 0x5002 SPI; superseded by --lab-ff60p-2f)")
    LAB_FF60P_2F_STEP = (16, "ff60p_2f_8lane_c2_v1", CUSTOM_PINS[(16, "ff60p_2f_8lane_c2_v1")], "level1617",
                         "OPT-IN LAB R&D Gate 2G Literal 100.00% Full-Frame (1.000x Zero Crop!) Native-0x0821 8-Lane Dual-Core FF 4K 50p/60p (3504x1972 16:9 / 3504x2328 3:2 OG / 2.40:1 Scope, dw=-576 64-px RDC6 aligned, Stock 0x0880 CamDev, default-OFF until Cinema Lab toggle)")
    LAB_FF60P_OG32_FILE_STEP = (19, "ff60p_og32_file_c2_v1", CUSTOM_PINS[(19, "ff60p_og32_file_c2_v1")], "level1920",
                                "OPT-IN LAB R&D Unified 24p/25p OG + Mode C 3:2 60p/50p (3840x2560 HEVC L5.2, preserves 24p OG + 5.7K/6.9K + og_menu)")
    LAB_FF60P_BASE_STEP = (16, "ff60p_base_c2_v1", CUSTOM_PINS[(16, "ff60p_base_c2_v1")], "level1617",
                           "Wave 16 Silicon-Proven Uncropped FF 4K 60p (12-bit, 9.13 ms, 0x0820 -> 0x0b20, live toggleable via Cinema Lab -> FF 4K 60p)")
    FF60P_MENU_STEP = (37, "ff60p_menu_c2_v1", CUSTOM_PINS[(37, "ff60p_menu_c2_v1")], "level3638",
                       "Wave 19 Live In-Camera FF 4K 60p Switcher (Cinema Lab child #2, 0x441, 0 Setup>USB leaks: Off S35 / FF 16:9 / 3:2 OG / 2.4:1, 0 NVRAM)")
    OG_MENU_NTSC = (37, "og_menu_c2_v1", CUSTOM_PINS[(37, "og_menu_c2_v1")], "level3638",
                    "Live 6-Mode Open Gate Switcher Menu (Wave 14, NTSC): WBI CP-reload detection (err=19) + av-cam/libmpr Mode 0 self-heal + reg desync auto-recovery, 0 NVRAM")
    OG_MENU_PAL  = (37, "og_menu_pal_c2_v1", CUSTOM_PINS[(37, "og_menu_pal_c2_v1")], "level3638",
                    "Live 6-Mode Open Gate Switcher Menu (Wave 14, PAL): WBI CP-reload detection (err=19) + av-cam/libmpr Mode 0 self-heal + reg desync auto-recovery, 0 NVRAM")
    EVFFILL_STEP = (16, "evffill_c2_v1", CUSTOM_PINS[(16, "evffill_c2_v1")], "level1617",
                    "Universal EVF/LCD/HDMI Anamorphic & Coherent Aspect Engine (Wave 12): D-cache RW PB_ASPECT_REG (0x001157d0) + OG_MODE_REG_CP (0x00115780), 0 I-cache stretch, AF kept")
    FOCUSMAP_OG_STEP = (16, "focusmap_og_c2_v1", CUSTOM_PINS[(16, "focusmap_og_c2_v1")], "level1617",
                        "Sony Native Focus Map 45/45 Open Gate Fix (Wave 13, cpapp 0x00a45344 bls->b): full 3:2 Open Gate edge-to-edge coverage (0 OOB, bit-identical in 16:9)")
    MARKERS_OG_STEP = (19, "markers_og_c2_v1", CUSTOM_PINS[(19, "markers_og_c2_v1")], "level1920",
                       "Full Open Gate 3:2 & CinemaScope 2.4:1 Sony Shooting Markers, Aspect Markers, Safety Zone, Guideframe, Center Marker, red REC border & free Grid Lines 1..4 (Wave 14, 0 paid licenses, live DSQ)")
    DSQ_V2_STEP = (37, "dsqmenu_c2_v2", CUSTOM_PINS[(37, "dsqmenu_c2_v2")], "level3638",
                   "De-Squeeze Display v2 + Per-Clip PB Aspect Bridge (Wave 12): Off/1.33x..2.0x+V, 0x459f10 bridge to play57proxy_c2_v2, lock-free dsq_get, CAS commit, 0 NVRAM")
    TKHD_DSQ_STEP = (19, "tkhd_dsq_c2_v1", CUSTOM_PINS[(19, "tkhd_dsq_c2_v1")], "level1920",
                     "Wave 48 Anamorphic Video Auto-Desqueeze (libmpr.so AddVideoTrack tkhd display aspect, 100% pass-through when De-Squeeze Off, auto-desqueezes .MP4s when ON, 0 NVRAM)")
    FILM_ROLLS_STEP = (37, "film_rolls_c2_v1", CUSTOM_PINS[(37, "film_rolls_c2_v1")], "level3638",
                       "Live Custom Film Rolls (Wave 19): guarded CP live-cache invalidation + paired flg=0 PID 0x40f3 + deferred prop flush (live Movie & CL preview!)")
    XPAN_CP_STEP = (16, "xpan_cp_c2_v1", CUSTOM_PINS[(16, "xpan_cp_c2_v1")], "level1617",
                    "XPAN/Pano Crop cpapp stills cave (Wave 19 DT_SONAME=libJit.so): Hook 1 + live Hook 2 pre-capture refresh + Row 5 2.35:1 slots, gated by 0x00115800=0")
    XPAN_STILLS_STEP = (37, "xpan_stills_c2_v1", CUSTOM_PINS[(37, "xpan_stills_c2_v1")], "level3638",
                        "Pano Crop + Wave 19d HUD Polish & Cinema Telemetry Pro (Ver. 2.01 0.1mm focal & f*100 aperture unit fix, DISP sid=9/10/11+PRM, PAR-exact Anamorphic, seqlock Q16 ghost)")
    WAKE_HEAL_NTSC_STEP = (37, "cp_wake_heal_c2_v1", CUSTOM_PINS[(37, "cp_wake_heal_c2_v1")], "level3638",
                           "Wave 21 v3 RAM-only CP Wake-Heal (NTSC multi + Gate 2G 100% FF): restores all 7 pooled CP modules + CP DMM I-cache flush after Suspend-to-RAM")
    WAKE_HEAL_PAL_STEP = (37, "cp_wake_heal_pal_c2_v1", CUSTOM_PINS[(37, "cp_wake_heal_pal_c2_v1")], "level3638",
                          "Wave 21 RAM-only CP Wake-Heal (PAL default multi + Gate 1): restores the seven pooled CP modules after Suspend-to-RAM")
    WAKE_HEAL_LAB_STEP = (37, "cp_wake_heal_lab_c2_v1", CUSTOM_PINS[(37, "cp_wake_heal_lab_c2_v1")], "level3638",
                          "Wave 30 Universal Lab Suspend-to-RAM CP Wake-Heal (dynamic 5-region + 48 union hooks + auto DMM snapshot + 0x36900000 DMM flush fallback, 0 NAND)")
    STILLS_FX_STEP = (37, "stills_fx_c2_v1", CUSTOM_PINS[(37, "stills_fx_c2_v1")], "level3638",
                      "Wave 48 Accelerated 11-Row Stills Film FX + Anamorphic JPEG Auto-Desqueeze Export (1.33x..2.0x + 33 MP Double Exposure + NEON Loeffler DCT + Grain 0..9)")
    PIXEL_SHIFT_STEP = (37, "pixel_shift_c2_v1", CUSTOM_PINS[(37, "pixel_shift_c2_v1")], "level3638",
                        "Wave 21.3 100% Volatile Zero-NVRAM Pixel Shift Multi Shooting (MID 0x130, 4/16 Shots + 18 Interval Sub-Rows, fail-closed Backup map+RB-tree guard)")
    SD_SPEED_UNLOCK_STEP = (19, "sd_speed_unlock_c2_v1", CUSTOM_PINS[(19, "sd_speed_unlock_c2_v1")], "level1920",
                            "Wave 24 SD UHS-I / V30 / V60 / V90 Speed Class Unlock (dual libmpr.so + appFw.so 0x01655fa0; C4/V10/FAT32 stays safely blocked)")
    DIGITAL_SLATE_STEP = (37, "digital_slate_c2_v1", CUSTOM_PINS[(37, "digital_slate_c2_v1")], "level3638",
                          "Wave 24 Digital TC Slate + Hardware Speaker Sync Beep + On-Set JSON Sidecar (Slot #16, 0x0A7, 0 B cave)")
    LCD_D65_CAL_STEP = (37, "lcd_d65_cal_c2_v1", CUSTOM_PINS[(37, "lcd_d65_cal_c2_v1")], "level3638",
                        "Wave 24 Rear LCD D65 Studio & Warm Cinema Calibration (Slot #17, 0x138, 0 B cave, Rear LCD Panel-0 23-slot LUTs only)")
    PRECAP_TS_CP_STEP = (16, "precap_ts_cp_c2_v1", CUSTOM_PINS[(16, "precap_ts_cp_c2_v1")], "level1617",
                         "Wave 45 Zero-BKID Pre-Capture Timeshift CP Hook ('TSFT'-gated 0x00115880 mailbox, 0x01a53494..97 untouched)")
    PRECAP_TIMESHIFT_STEP = (37, "precap_timeshift_c2_v1", CUSTOM_PINS[(37, "precap_timeshift_c2_v1")], "level3638",
                             "Wave 34.0 Native CP Pre-Capture Timeshift (Slot #18, 0x29A, 0 B cave, 0.3s..1.0s S1/AF-ON 500-node RAM ring + Drive Mode check + live S1/AF-ON buffering cue)")
    EVF_DEBOUNCE_MP_STEP = (19, "evf_auto_debounce_cave_c2_v1", CUSTOM_PINS[(19, "evf_auto_debounce_cave_c2_v1")], "level1920",
                            "Wave 24 EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce AP RX cave (0x01655e00, hooks 0x25fbaf4/0x268cd88/0x268cf14)")
    EVF_DEBOUNCE_PB_STEP = (37, "evf_auto_debounce_c2_v1", CUSTOM_PINS[(37, "evf_auto_debounce_c2_v1")], "level3638",
                            "Wave 24 EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce + LCD-Only Lock Menu (Slot #19, 0x02B)")
    PROXY_AUTOGATE_STEP = (19, "proxy_autogate_c2_v1", CUSTOM_PINS[(19, "proxy_autogate_c2_v1")], "level1920",
                           "Wave 32.3 Smart Proxy Auto-Gate (0x03554EF4: auto-mutes Proxy on 100/120/240p/FF60p/2CORE, keeps 24/25p play57proxy ON) + ExcMgr INT_MIN Resume Guard (0x02470F4C, 324 B cave 0x01655A00)")
    SWIPE_CLEAN_UI_STEP = (19, "swipe_clean_ui_c2_v1", CUSTOM_PINS[(19, "swipe_clean_ui_c2_v1")], "level1920",
                           "Wave 33.2 Smart Progressive Horizontal Touch-Swipe Clean UI (appFw 0x01655500, 1,276 B cave, Stage-1/2 PRM 0x0930/0x0937/0x093E + hideCpWidget, 0 NVRAM)")
    AF_SPOT_CP_STEP = (16, "af_spot_custom_cp_c2_v1", CUSTOM_PINS[(16, "af_spot_custom_cp_c2_v1")], "level1617",
                       "Opt-In Wave 51 Custom Spot AF Box XS/XL & Cinema Bars zero-crash sp-relative CP hooks (W23_AF_BOX_REG 0x00115840)")
    AF_SPOT_RETICLE_STEP = (19, "af_spot_custom_reticle_c2_v1", CUSTOM_PINS[(19, "af_spot_custom_reticle_c2_v1")], "level1920",
                            "Opt-In Wave 51 Custom Spot AF AP Reticle RX cave — NULL-safe + Sony 640x480 OSD rescale (0x01655f00, hook 0x251c754)")
    AF_SPOT_PB_STEP = (37, "af_spot_custom_c2_v1", CUSTOM_PINS[(37, "af_spot_custom_c2_v1")], "level3638",
                       "Opt-In Wave 51 Custom Spot AF Menu — zero-NVRAM auto-Spot Focus Area switch (PID 0x4022) & live reticle resize (Slot #20, 0x43F)")
    CINEMA_TEXTURES_STEP = (37, "cinema_textures_c2_v1", CUSTOM_PINS[(37, "cinema_textures_c2_v1")], "level3638",
                            "Wave 25 ARRI-Style Optical Cinema Textures (Slot #21, 0x0454, decoupled YKNR/CAMNRS/LFNR/YAP; CCNR/EVF untouched, 0 B cave)")
    ASTRO_MACRO_LAB_STEP = (37, "astro_macro_lab_c2_v1", CUSTOM_PINS[(37, "astro_macro_lab_c2_v1")], "level3638",
                            "Wave 25 Astro & Macro Lab (Slot #22, 0x0057: >30s CP Bulb Intervalometer + DoF A->B Focus Stacker + 650nm Star HFR Meter, 0 B cave)")
    FILM_FX_LIVE_STEP = (37, "film_fx_live_c2_v1", CUSTOM_PINS[(37, "film_fx_live_c2_v1")], "level3638",
                         "Wave 26 Live Film FX (Slot #23, 0x0110: Real-Time ARM64 NEON Wide-Radius Halation + 35mm Grain Preview, 0 B cave, DMYL yield)")
    MOTION_LAB_STEP = (37, "motion_lab_c2_v1", CUSTOM_PINS[(37, "motion_lab_c2_v1")], "level3638",
                       "Wave 49 Motion Lab (Slot #25, 0x044B: Smooth Reflection NEON Stacker + Holy-Grail Timelapse + 1/12800s E-Shutter + Canonical libInfraFsys.so SD Fix, 0 B cave, 0 B CP)")
    IMOLA_MASTER_STEP = (19, "imola_cinema_master_c2_v1", CUSTOM_PINS[(19, "imola_cinema_master_c2_v1")], "level1920",
                         "Opt-In Wave 27 Imola2 Hardware Cinema Mastering (av-cam.bin 0x242794 SM_NONE flat 16x16 + RC-table HevcSaoMode=0 & DbfAlpha/Beta=-6; 0 B cave, 0 B CP, Wake-Heal safe)")
    IMOLA_TUNE_GRAIN_STEP = (19, "imola_tune_grain_c2_v1", CUSTOM_PINS[(19, "imola_tune_grain_c2_v1")], "level1920",
                             "Opt-In Legacy Wave 25 Imola2 --tune-grain (prefer --imola-master for true SM_NONE + SAO=0 + DBF=-6)")
    AVCAM_BT_AUDIO_STEP = (19, "avcam_bt_audio_c2_v1", CUSTOM_PINS[(19, "avcam_bt_audio_c2_v1")], "level1920",
                           "Opt-In Wave 49 av-cam.bin 48 kHz LPCM Bridge + Dual-Mono -12 dB Safety Track & True-Peak Brickwall Limiter (cave 0x089020, BTAB v1 @ 0x40146BF00, 0 Page-0, 0 B CP)")
    BT_MIC_STEP = (37, "bt_mic_c2_v1", CUSTOM_PINS[(37, "bt_mic_c2_v1")], "level3638",
                   "Opt-In Wave 28 Camera-Side Bluetooth Wireless Mic (G02 Tools, 0x0011: BSA SPP RFCOMM + synced BTAB 0x40146BF00 + auto stale-pairing heal)")
    RAW_STACK_STEP = (37, "raw_stack_c2_v1", CUSTOM_PINS[(37, "raw_stack_c2_v1")], "level3638",
                      "Wave 48 RAW NR Stack v3 NEON + 14-Bit Computational Live Digital ND (ND4/ND8/ND16/ND32/ND64) + HDR/Pixel Shift (G02 Tools #14, 0x043E, 0 B cave)")
    GHOST_OVERLAY_STEP = (37, "ghost_overlay_c2_v1", CUSTOM_PINS[(37, "ghost_overlay_c2_v1")], "level3638",
                          "Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (G02 Tools #15, 0x02A5, 7 dead rows, ARM64 NEON, 0 B cave)")
    PRO_AUDIO_LAB_STEP = (37, "pro_audio_lab_c2_v1", CUSTOM_PINS[(37, "pro_audio_lab_c2_v1")], "level3638",
                          "Wave 49 Pro Audio Lab + Row 6 Dual-Mono -12 dB Safety Track & True-Peak Limiter + VU/Phase/Scope + 1 kHz Tone + SMPTE LTC (G02 Tools #16, 0x03B4, 0 B cave)")
    CINEMA_VITALS_STEP = (37, "cinema_vitals_c2_v1", CUSTOM_PINS[(37, "cinema_vitals_c2_v1")], "level3638",
                          "Wave 31 Cinema Vitals HUD + 2-Axis Level + 48C Thermal Shield + Black-Box CSV (G02 Tools #17, 0x03B7, 0 B cave)")
    CINE_FIZ_CUE_STEP = (37, "cine_fiz_cue_c2_v1", CUSTOM_PINS[(37, "cine_fiz_cue_c2_v1")], "level3638",
                         "Wave 31 4-Point Programmable Cine FIZ Focus Cue Sequencer (G02 Tools #18, 0x03B5, 0 B cave)")
    SESSION_SNAP_STEP = (37, "session_snap_c2_v1", CUSTOM_PINS[(37, "session_snap_c2_v1")], "level3638",
                         "Wave 31 SD-Card Session Snapshot (22-Peer Atomic Save/Restore, G01 Video #14, 0x0170, 0 B cave)")
    HW_CINEMA_CTRL_STEP = (37, "hw_cinema_ctrl_c2_v1", CUSTOM_PINS[(37, "hw_cinema_ctrl_c2_v1")], "level3638",
                           "Wave 32.3 Hardware Cinema Control: Front Physical REC Tally LED (live AF-assist GPIO) + Auto Bokeh-Safe Hybrid Shutter + Thermal LCD Auto-Dim (live Panel-0) + Force 120 Hz EVF (G01 Video #15, 0x0174, 0 B cave)")
    SHUTTER_SOUND_STEP = (37, "shutter_sound_c2_v1", CUSTOM_PINS[(37, "shutter_sound_c2_v1")], "level3638",
                          "Wave 32.3 Custom Electronic Shutter Sounds: 5 integer-DSP presets + SD WAV (/PRIVATE/CINEMALAB/SHUTTER.WAV) + Preview (G02 Tools #18, 0x016F, 0 B cave, 0 NVRAM)")
    VERTICAL_NTSC_STEP = (37, "vertical_ntsc_c2_v1", CUSTOM_PINS[(37, "vertical_ntsc_c2_v1")], "level3638",
                          "Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup (0x0418, 0 B cave; ordered strictly after sleeper_pack & big6_pro)")
    LANG_UNLOCK_STEP = (37, "lang_unlock_c2_v1", CUSTOM_PINS[(37, "lang_unlock_c2_v1")], "level3638",
                        "Opt-In Wave 31 All-34 UI Language Unlock in Setup -> Language (0x031E/0x059C1A50, 0 NAND, 0 NVRAM)")
    LANG_FORCE_EN_STEP = (37, "lang_force_en_c2_v1", CUSTOM_PINS[(37, "lang_force_en_c2_v1")], "level3638",
                          "Opt-In Wave 31 All-34 UI Language Unlock + 1-Click Force-English (0x031E/0x059C1A50, 0 NAND, 0 NVRAM)")
    DDX_BADPIXEL_STEP = (37, "ddx_badpixel_c2_v1", CUSTOM_PINS[(37, "ddx_badpixel_c2_v1")], "level3638",
                         "Wave 33.0 Bad-Pixel DDX Defective-Pixel Remapper (G03 #1, 0x02A3/0x05AE6AD8, live OG+FF60p DB0/DB1 projection, 0 B cave, 0 NVRAM)")
    AUTO_RECOG_STEP = (37, "auto_recog_c2_v1", CUSTOM_PINS[(37, "auto_recog_c2_v1")], "level3638",
                       "Wave 33.0 Auto Subject AI Auto-Recognition (G03 #2, 0x00A8/0x05ADDDD8, live Human/Animal/Bird/Vehicle FSM, 0 B cave, 0 NVRAM)")
    FOCUS_HOLD_STEP = (37, "focus_hold_c2_v1", CUSTOM_PINS[(37, "focus_hold_c2_v1")], "level3638",
                       "Wave 33.0 Focus-Hold Pro AF Lock & Smart Trigger (G03 #3, 0x0268/0x05AE95C0, AF-Lock latch & distance assist, 0 B cave, 0 NVRAM)")
    ULTRA_HDR_STEP = (37, "ultra_hdr_c2_v1", CUSTOM_PINS[(37, "ultra_hdr_c2_v1")], "level3638",
                      "Wave 33.0 ISO 21496-1 Ultra HDR Gain Map & Playback UHDR Badge (G03 #4, 0x0175/0x05A12048, <=3 open FDs, 0 B cave, 0 NVRAM)")
    IBIS_ASSIST_STEP = (37, "ibis_assist_c2_v1", CUSTOM_PINS[(37, "ibis_assist_c2_v1")], "level3638",
                        "Wave 33.0 IBIS Stability Box (<=1/15s) & Zoom Focal-Length Pill (G03 #5, 0x02A6/0x05AB8B50, read-only CP DMA, 0 B cave, 0 NVRAM)")
    MENU_ICONS_UX_STEP = (37, "menu_icons_ux_c2_v1", CUSTOM_PINS[(37, "menu_icons_ux_c2_v1")], "level3638",
                          "Wave 51 Default-ON 48/48 Native 70x60 Sony UXC Icon Catalog (incl. 5 G03 Pro Labs) + Cinema Command Deck + Roll ID + Dual-DISP + 2x ISO (G03 #6, 0x0171/0x05A98018, 384 B cave 0x01655C00)")
    LENS_UNFILTER_STEP = (37, "lens_burst_unfilter_c2_v1", CUSTOM_PINS[(37, "lens_burst_unfilter_c2_v1")], "level3638",
                          "Opt-In Wave 33.0 3rd-Party Lens Unfilter & 12-Bit E-Shutter Continuous Burst Lab (G03 #7, 0x03B8/0x05AA7030, 0 B cave, 0 NVRAM)")
    ARCADE_OPTIN_STEP = (37, "arcade_optin_c2_v1", CUSTOM_PINS[(37, "arcade_optin_c2_v1")], "level3638",
                         "Opt-In Wave 34.0 Camera Arcade Suite (G03 #8, 0x0172/0x05A980D8, hideCpWidget full-screen clarity + 232 B onKeyEvent key-swallow cave 0x01655400, 0 mmap when Off)")
    RAW_VIDEO_CP_STEP = (16, "raw_video_cp_c2_v1", CUSTOM_PINS[(16, "raw_video_cp_c2_v1")], "level1617",
                         "Opt-In Lab R&D Wave 34.0 Path A Continuous 24p RAW Video CP Tap (472 B @ 0x00C2F5C0, 128 B mbox 0x00116900, SetParamL0 aif_id=30 -> DmmCfg 0x0047 ring, Default OFF)")
    RAW_VIDEO_AP_STEP = (37, "raw_video_c2_v1", CUSTOM_PINS[(37, "raw_video_c2_v1")], "level3638",
                         "Opt-In Lab R&D Wave 40.0 Path A Continuous 24p RAW Video AP Recorder (0x0296/0x05A9E208, 0 B cave, /dev/pcidma + ARM64 NEON LJ92 + 0-NAND /dev/mmcaa Fsys .MLV v2.0, Default OFF)")
    OG58K_50P_CP_STEP = (16, "og58k_50p_cp_c2_v1", CUSTOM_PINS[(16, "og58k_50p_cp_c2_v1")], "level1617",
                         "Opt-In Lab R&D Wave 35.0 5.8K (5760x2400) 12-Bit Unbinned PAL 50p (T_ro=18.942 ms) + FF 3.5K Oversampled 1080p 50/59.94p cpapp (0E/0W Oracle, 100% Lab Wake-Heal)")
    OG58K_50P_FILE_STEP = (19, "og58k_50p_file_c2_v1", CUSTOM_PINS[(19, "og58k_50p_file_c2_v1")], "level1920",
                           "Opt-In Lab R&D Wave 35.0 5.8K (5760x2400) PAL 50p 18-profile encoder+MP4 + FF 3.5K HD 50/59.94p (libmpr 0x2E4700, 0 collisions w/ bitrate_4k_pro)")
    BT_A2DP_MON_STEP = (37, "bt_a2dp_mon_c2_v1", CUSTOM_PINS[(37, "bt_a2dp_mon_c2_v1")], "level3638",
                        "Opt-In Wave 40.0 Wireless Bluetooth A2DP Headphone Monitoring (0x0294/0x05ACAB68, 48 kHz live BTAB tap + 1 kHz SBC tone, 0 B cave, 0 NVRAM)")
    BT_EARBUD_MIC_STEP = (37, "bt_earbud_mic_c2_v1", CUSTOM_PINS[(37, "bt_earbud_mic_c2_v1")], "level3638",
                          "Opt-In Wave 40.0 Direct AirPods / WF-1000XM5 BT Earbuds Wireless Mic (0x02A4/0x05ACAF28, bsa_server H4/eSCO + mSBC/CVSD -> BTAB 0x46BF00, 0 NAND/NVRAM)")
    FIELD_TRIGGERS_STEP = (37, "field_triggers_c2_v1", CUSTOM_PINS[(37, "field_triggers_c2_v1")], "level3638",
                           "Opt-In Wave 40.0 Field Triggers: Trap Focus, Motion, Lightning & Audio Clap Stills/Movie REC (0x03FA/0x05A87090, 0 B cave, 0 NAND/NVRAM)")
    VINTAGE_LENS_STEP = (37, "vintage_lens_c2_v1", CUSTOM_PINS[(37, "vintage_lens_c2_v1")], "level3638",
                         "Opt-In Wave 40.0 Vintage Manual Lens Sharpness Bar & 8-Slot Auto-IBIS Bank (0x0440/0x05A87150, 0-NAND /dev/mmcaa Fsys LENSES.CFG, 0 B cave, 0 NVRAM)")
    WIFI_GALLERY_STEP = (37, "wifi_gallery_c2_v1", CUSTOM_PINS[(37, "wifi_gallery_c2_v1")], "level3638",
                         "Opt-In Wave 40.0 PIN-Gated 5 GHz On-Camera Wi-Fi Browser Gallery & Volatile .cube Uploader (0x026B/0x05AE4AD0, 0-NAND /dev/mmcaa Fsys, 0 B cave, 0 NVRAM)")
    APPLE_LIVE_PHOTO_STEP = (37, "apple_live_photo_c2_v1", CUSTOM_PINS[(37, "apple_live_photo_c2_v1")], "level3638",
                             "Opt-In Wave 40.0 Full-Frame Apple Live Photo Paired JPEG + 1.5s QuickTime .MOV (0x0280/0x05A8DAF8, DCIM/100LIVE_, 0-NAND /dev/mmcaa Fsys, 0 B cave, 0 NVRAM)")
    FACE_AF_BURST_STEP = (37, "face_af_burst_c2_v1", CUSTOM_PINS[(37, "face_af_burst_c2_v1")], "level3638",
                          "Opt-In Wave 40.0 Face-Only Video AF Hold & Smart Burst Buffer Cadence Throttle (0x0291/0x05AB8850, PID 0x4008/0x406F, 0 B cave, 0 NVRAM)")
    MELANIN_LAB_STEP = (37, "melanin_tone_c2_v1", CUSTOM_PINS[(37, "melanin_tone_c2_v1")], "level3638",
                        "Opt-In Wave 40.0 Real-Tone Melanin Cinema Lab: MST 1-10 False Color + 4 Spectral 33^3 MLUTs + Live Sheen/Shadow Spot Meter (0x028F/0x05AB4688, UX_SRC=47, 0 B cave, 0 NVRAM)")
    AF_PRO_STEP = (37, "af_pro_tune_c2_v1", CUSTOM_PINS[(37, "af_pro_tune_c2_v1")], "level3638",
                   "Opt-In Wave 38.0 AF Pro & Melanin-Safe Face AE Tuning: 11 Cetus IPC Presets + Dual-Read frame_info_holder Lock Telemetry (0x00A1, UX_SRC=48, 0 B cave, 0 NVRAM)")
    USB_MIC_STEP = (37, "usb_audio_mic_c2_v1", CUSTOM_PINS[(37, "usb_audio_mic_c2_v1")], "level3638",
                    "Opt-In Wave 39.0 USB-C UAC2 Digital Wireless Mic: 48 kHz + -6 dB Safety Track via snd-usb-audio.ko -> BTAB 0x40146BF00 (0x0269, UX_SRC=49, 0 B cave, 0 NVRAM)")
    QR_LABS_STEP = (37, "qr_labs_c2_v1", CUSTOM_PINS[(37, "qr_labs_c2_v1")], "level3638",
                    "Opt-In Wave 39.0 Optical QR Sync (!T/!S/!C) & On-Screen Crew QR Renderer (0x026A, UX_SRC=50, GF(256) RS, RO dir==0 LC PRC, 0 B cave, 0 NVRAM)")
    SRT_MONITOR_STEP = (37, "srt_stream_c2_v1", CUSTOM_PINS[(37, "srt_stream_c2_v1")], "level3638",
                        "Opt-In Wave 39.0 Zero-Cable Native Hardware SRT (:9000 AES-128) + Constant-Time PIN Browser Monitor (:8089, 0x040B, UX_SRC=51, 0 B cave, 0 NVRAM)")
    ANAMORPHIC_IBIS_STEP = (37, "anamorphic_ibis_c2_v1", CUSTOM_PINS[(37, "anamorphic_ibis_c2_v1")], "level3638",
                            "Opt-In Wave 40.0 True Anamorphic IBIS Directional Scaling (1.33x-2.0x 52 B volatile Thumb-2 CP hook @ 0x00C2FF40) + 90deg Vertiscope Auto-Sync (0x040D/0x05ADE0D8, UX_SRC=52, 0 B AP cave, 0 NVRAM)")
    REC_MAG_STEP = (37, "rec_mag_c2_v1", CUSTOM_PINS[(37, "rec_mag_c2_v1")], "level3638",
                    "Wave 43.0 Default-ON Live Focus Magnifier During Active Movie REC (G01 #17, 0x059F/0x05AB4BC8, 200 B AP cave 0x01654800 -> avail_697 0x01BB60A0, S&Q hard-refused, NATV_SRC=56, 0 NVRAM)")
    TC_JAMSYNC_STEP = (37, "tc_jamsync_c2_v1", CUSTOM_PINS[(37, "tc_jamsync_c2_v1")], "level3638",
                       "Opt-In Wave 43.0 Dual-Mode Studio Timecode Jam-Sync: 3.5mm SMPTE 12M LTC + LAN UDP :9042 TCJ1 + TOD RTC + Drift Monitor (G04 #15, 0x026C/0x05AE6C58, NATV_SRC=57, 0 B cave, 0 NVRAM)")
    FREED_VP_STEP = (37, "freed_vp_c2_v1", CUSTOM_PINS[(37, "freed_vp_c2_v1")], "level3638",
                     "Opt-In Wave 43.0 Native FreeD D1 60Hz VP Tracker + SMPTE RIS camdkit Sidecar Logger (G04 #16, 0x03F9/0x05ADA248, NATV_SRC=58, 0 B cave, 0 NAND/NVRAM)")
    MIDI_FIZ_STEP = (37, "midi_fiz_c2_v1", CUSTOM_PINS[(37, "midi_fiz_c2_v1")], "level3638",
                     "Opt-In Wave 43.0 Zero-Motor USB-C MIDI/HID Cinema FIZ Deck + A-B Hard Stops (G04 #17, 0x0319/0x05A3C4B8, NATV_SRC=59, 0 B cave, 0 NAND/NVRAM)")
    INSTAX_PRINT_STEP = (37, "instax_print_c2_v1", CUSTOM_PINS[(37, "instax_print_c2_v1")], "level3638",
                         "Opt-In Wave 44.0 Direct Bluetooth Instax Link Instant Printer: Mini/Square/Wide via Ver. 2.01 libbsa.so BLE GATT Client + pure-integer JPEG (G04 #18, 0x02A8/0x05AD0970, NATV_SRC=60, 0 B cave, 0 NAND/NVRAM)")
    LOW_RS_CP_STEP = (16, "low_rs_cp_c2_v1", CUSTOM_PINS[(16, "low_rs_cp_c2_v1")], "level1617",
                      "Opt-In Lab R&D Wave 46.0 Low-Rolling-Shutter FF 4K 9.75 ms (23.98/25/29.97/50/59.94p) + FF HD 6.50 ms cpapp (RX 0x00C2F400..0x00C2FD04, mbox 0x00117000 'LRS0'/'LRS1', 0 av-cam/libmpr/DMM, 39/39 Lab Wake-Heal)")
    RS_GYRO_CP_STEP = (16, "rs_gyro_rtmd_cp_c2_v1", CUSTOM_PINS[(16, "rs_gyro_rtmd_cp_c2_v1")], "level1617",
                       "Opt-In Wave 46/49 Always-ON Open Gate 3:2 RTMD Vertical Fix + 1.04x/1.06x 8-Strip Gyro RS-Skew + Hardware Gyro Horizon Lock +-10/15 deg cpapp (ssdbg 0x00606F00, mbox 0x00115980 'RSG0'..'RSG4', 0 collisions)")
    RS_LAB_MENU_STEP = (37, "rs_lab_menu_c2_v1", CUSTOM_PINS[(37, "rs_lab_menu_c2_v1")], "level3638",
                        "Opt-In Wave 46/49/51 7-Row Rolling Shutter Lab & HW Horizon Lock (+-10/15 deg) — zero-NVRAM auto-Active Movie SteadyShot (PID 0x400c/0x400d) & auto-restore (Cinema Lab G03 #9 & Tab 2 G10, didx=0x0164, 0 NVRAM)")
    USB_SSD_REC_STEP = (37, "usb_ssd_rec_c2_v1", CUSTOM_PINS[(37, "usb_ssd_rec_c2_v1")], "level3638",
                        "Opt-In Wave 47/48/51 Direct External USB-C SSD Movie Recording + Sony Beets 5V/900mA Host/VBUS Activation + exFAT Benchmark + Safe Eject (Cinema Lab G03 #10 & Tab 7 G13, didx=0x045E, 0 B RX cave, 0 NAND/NVRAM)")
    SPLIT_LUT_STEP = (37, "split_lut_c2_v1", CUSTOM_PINS[(37, "split_lut_c2_v1")], "level3638",
                      "Opt-In Wave 49/51 Live Touch-Drag Split-Screen LUT Compare — 10%..90% capacitive LCD wipe + frameless divider ticks + NEON 20^3 IPSX wipe (Cinema Lab G03 #11 & Tab 2 G06, didx=0x0133, 0 B RX cave, 0 NAND/NVRAM)")
    CACHE_REC_STEP = (37, "cache_rec_c2_v1", CUSTOM_PINS[(37, "cache_rec_c2_v1")], "level3638",
                      "Opt-In Wave 50/51 In-Camera Video Pre-Record / Cache Rec 3s/5s/10s Rolling MJPEG + 48 kHz PCM + SMPTE TC .MOV — Cinema Line PRE 3S/5S/10S safe-zone indicator (Cinema Lab G03 #12 & Tab 2 G01, didx=0x00C0, 0 B RX cave, 0 NAND/NVRAM)")
    STEP_CROP_STEP = (37, "step_crop_c2_v1", CUSTOM_PINS[(37, "step_crop_c2_v1")], "level3638",
                      "Opt-In Wave 50/51 RX1R III / Leica Q3 Lossless Digital Teleconverter 1.0x/1.4x (16.8MP)/2.0x (8.3MP) — clean optical framelines + C2/Delete hold 1.4x<->2.0x cycle (Cinema Lab G03 #13 & Tab 2 G00, didx=0x00B1, 0 B RX cave, 0 NAND/NVRAM)")

    def wave15_cinema_lab_tail():
        """Exact Wave 27 safe apply order (exact reverse on Put-Back):
        mlut_ram v4 -> focus_rack -> frame_guides -> scope_osd (v4.1 3-IPC persistent DMM + DMYL) -> xpan CP -> Wake-Heal ->
        xpan UI (Live Film FX peer hook) -> film_rolls (61KB bulk DMA) -> stills_fx -> pixel_shift -> ff60p_menu ->
        Wave 24 AP upgrades (sd_speed_unlock, digital_slate, lcd_d65_cal, precap_timeshift, L19+L37 evf_auto_debounce,
        opt-in L16+L19+L37 af_spot_custom) -> Wave 25/26/27 (cinema_textures, astro_macro_lab, film_fx_live, motion_lab,
        opt-in imola_cinema_master / legacy imola_tune_grain, opt-in avcam_bt_audio + bt_mic) ->
        L19 cinema_lab (26 children) -> L37 cinema_lab_label -> L37 film_recipes.
        """
        out = []
        if not getattr(args, "no_mlut_ram", False):
            out.append(MLUT_RAM_STEP)
        if not getattr(args, "no_focus_rack", False):
            out.append(FOCUS_RACK_STEP)
        if not getattr(args, "no_frame_guides", False):
            out.append(FRAME_GUIDES_STEP)
        if not args.no_scopes:
            out.append(SCOPE_OSD_STEP)
        if not args.no_xpan:
            out.append(XPAN_CP_STEP)
            wh_fam = _wake_heal_family(args)
            if wh_fam == "NTSC":
                out.append(WAKE_HEAL_NTSC_STEP)
            elif wh_fam == "PAL":
                out.append(WAKE_HEAL_PAL_STEP)
            elif wh_fam == "LAB":
                out.append(WAKE_HEAL_LAB_STEP)
            out.append(XPAN_STILLS_STEP)
        if not args.no_film_rolls:
            out.append(FILM_ROLLS_STEP)
        if not args.no_stills_fx:
            out.append(STILLS_FX_STEP)
        if not getattr(args, "no_pixel_shift", False):
            out.append(PIXEL_SHIFT_STEP)
        if not getattr(args, "no_ff60p", False) and (args.mode in ("multi", "menus-only") or use_ff60p or lab_2a or lab_dual or lab_2d or lab_2d_4336 or lab_2e or lab_2f or lab_base or lab_pal50):
            if not highfps_scope and not lab_scope120p and not lab_allfps and not lab_6k30p_scope and not lab_sq240p and not lab_58k_50p and not lab_og1080_hfr and not lab_og1080_120p and not lab_gate3_pal50 and not lab_og30p_4k and not lab_scope30p_12b and not lab_raw_video and not lab_lowrs:
                out.append(FF60P_MENU_STEP)
        if not getattr(args, "no_sd_unlock", False):
            out.append(SD_SPEED_UNLOCK_STEP)
        if not getattr(args, "no_digital_slate", False):
            out.append(DIGITAL_SLATE_STEP)
        if not getattr(args, "no_lcd_cal", False):
            out.append(LCD_D65_CAL_STEP)
        if not getattr(args, "no_precap_timeshift", False) and not args.precap:
            out.extend([PRECAP_TS_CP_STEP, PRECAP_TIMESHIFT_STEP])
        if not getattr(args, "no_evf_debounce", False):
            out.extend([EVF_DEBOUNCE_MP_STEP, EVF_DEBOUNCE_PB_STEP])
        if not getattr(args, "no_proxy_autogate", False):
            out.append(PROXY_AUTOGATE_STEP)
        # Wave 32.3: swipe_clean_ui runs strictly AFTER xpan_stills (and reverses BEFORE xpan_stills on --putback)
        if not getattr(args, "no_swipe_clean_ui", False):
            out.append(SWIPE_CLEAN_UI_STEP)
        if getattr(args, "af_spot", False):
            out.extend([AF_SPOT_CP_STEP, AF_SPOT_RETICLE_STEP, AF_SPOT_PB_STEP])
        if not getattr(args, "no_cinema_textures", False):
            out.append(CINEMA_TEXTURES_STEP)
        if not getattr(args, "no_astro_macro", False):
            out.append(ASTRO_MACRO_LAB_STEP)
        if not getattr(args, "no_film_fx_live", False):
            out.append(FILM_FX_LIVE_STEP)
        if not getattr(args, "no_motion_lab", False):
            out.append(MOTION_LAB_STEP)
        if not getattr(args, "no_raw_stack", False):
            out.append(RAW_STACK_STEP)
        if not getattr(args, "no_ghost_overlay", False):
            out.append(GHOST_OVERLAY_STEP)
        if not getattr(args, "no_pro_audio", False):
            out.append(PRO_AUDIO_LAB_STEP)
        if not getattr(args, "no_cinema_vitals", False):
            out.append(CINEMA_VITALS_STEP)
        if not getattr(args, "no_cine_fiz", False):
            out.append(CINE_FIZ_CUE_STEP)
        if not getattr(args, "no_session_snap", False):
            out.append(SESSION_SNAP_STEP)
        if not getattr(args, "no_hw_ctrl", False):
            out.append(HW_CINEMA_CTRL_STEP)
        if not getattr(args, "no_shutter_sound", False):
            out.append(SHUTTER_SOUND_STEP)
        # Guardrail #5: vertical_ntsc_c2_v1 runs strictly AFTER sleeper_pack & big6_pro (and reverses FIRST on --putback)
        if not getattr(args, "no_vertical_ntsc", False):
            out.append(VERTICAL_NTSC_STEP)
        if getattr(args, "force_english", False):
            out.append(LANG_FORCE_EN_STEP)
        elif getattr(args, "unlock_lang", False):
            out.append(LANG_UNLOCK_STEP)
        if getattr(args, "imola_master", False):
            out.append(IMOLA_MASTER_STEP)
        elif getattr(args, "tune_grain", False):
            out.append(IMOLA_TUNE_GRAIN_STEP)
        need_btab_bridge = (
            getattr(args, "bt_mic", False)
            or getattr(args, "bt_earbud_mic", False)
            or getattr(args, "bt_a2dp", False)
            or getattr(args, "usb_mic", False)
            or getattr(args, "tc_jamsync", False)
        )
        if need_btab_bridge:
            out.append(AVCAM_BT_AUDIO_STEP)
        if getattr(args, "bt_mic", False):
            out.append(BT_MIC_STEP)
        # Wave 33.0 teardown invariant: cinema_lab L19 writes static G01/G02/G03 tables while n_groups==1,
        # then all Wave 33 L37 modules arm cleanly, then cinema_lab_label L37 activates n_groups 1->4 LAST.
        # On reverse --putback: cinema_lab_label L38 hides n_groups 4->1 FIRST -> all Wave 33 L38 modules drain
        # cleanly BEFORE cinema_lab L20, swipe_clean_ui L20, and xpan_cp L17!
        if not getattr(args, "no_cinema_lab", False):
            out.append(CINEMA_LAB_MP_STEP)
        if not getattr(args, "no_ddx", False):
            out.append(DDX_BADPIXEL_STEP)
        if not getattr(args, "no_auto_recog", False):
            out.append(AUTO_RECOG_STEP)
        if not getattr(args, "no_focus_hold", False):
            out.append(FOCUS_HOLD_STEP)
        if not getattr(args, "no_ultra_hdr", False):
            out.append(ULTRA_HDR_STEP)
        if not getattr(args, "no_ibis_assist", False):
            out.append(IBIS_ASSIST_STEP)
        if not getattr(args, "no_menu_icons", False):
            out.append(MENU_ICONS_UX_STEP)
        if not getattr(args, "no_rec_mag", False):
            out.append(REC_MAG_STEP)
        if getattr(args, "unfilter_lens", False):
            out.append(LENS_UNFILTER_STEP)
        if getattr(args, "arcade", False):
            out.append(ARCADE_OPTIN_STEP)
        if lab_raw_video:
            out.append(RAW_VIDEO_AP_STEP)
        if getattr(args, "bt_a2dp", False):
            out.append(BT_A2DP_MON_STEP)
        if getattr(args, "bt_earbud_mic", False):
            out.append(BT_EARBUD_MIC_STEP)
        if getattr(args, "field_triggers", False):
            out.append(FIELD_TRIGGERS_STEP)
        if getattr(args, "vintage_lens", False):
            out.append(VINTAGE_LENS_STEP)
        if getattr(args, "wifi_gallery", False):
            out.append(WIFI_GALLERY_STEP)
        if getattr(args, "apple_live_photo", False):
            out.append(APPLE_LIVE_PHOTO_STEP)
        if getattr(args, "face_af_burst", False):
            out.append(FACE_AF_BURST_STEP)
        if getattr(args, "melanin_lab", False):
            out.append(MELANIN_LAB_STEP)
        if getattr(args, "af_pro", False):
            out.append(AF_PRO_STEP)
        if getattr(args, "usb_mic", False):
            out.append(USB_MIC_STEP)
        if getattr(args, "qr_labs", False):
            out.append(QR_LABS_STEP)
        if getattr(args, "srt_monitor", False):
            out.append(SRT_MONITOR_STEP)
        if getattr(args, "anamorphic_ibis", False):
            out.append(ANAMORPHIC_IBIS_STEP)
        if getattr(args, "tc_jamsync", False):
            out.append(TC_JAMSYNC_STEP)
        if getattr(args, "freed_vp", False):
            out.append(FREED_VP_STEP)
        if getattr(args, "midi_fiz", False):
            out.append(MIDI_FIZ_STEP)
        if getattr(args, "instax_print", False):
            out.append(INSTAX_PRINT_STEP)
        if lab_lowrs or rs_gyro:
            out.append(RS_LAB_MENU_STEP)
        if getattr(args, "usb_ssd", False):
            out.append(USB_SSD_REC_STEP)
        if getattr(args, "split_lut", False):
            out.append(SPLIT_LUT_STEP)
        if getattr(args, "cache_rec", False):
            out.append(CACHE_REC_STEP)
        if getattr(args, "step_crop", False):
            out.append(STEP_CROP_STEP)
        if not getattr(args, "no_cinema_lab", False):
            out.append(CINEMA_LAB_LABEL_STEP)
        if not getattr(args, "no_film_recipes", False):
            out.append(FILM_RECIPES_STEP)
        return out

    PRECAP_CP_STEP = (16, "precap_cp_c2_v1", CUSTOM_PINS[(16, "precap_cp_c2_v1")], "level1617",
                      "Experimental Pre-Capture (cpapp RAM): [0x01a5317c] = 1")
    PRECAP_UI_STEP = (19, "precap_ui_c2_v1", CUSTOM_PINS[(19, "precap_ui_c2_v1")], "level1920",
                      "Experimental Pre-Capture (appFw UI): menu 0x119..0x11b, 0x1a7 + parent containers")

    highfps_scope = bool(getattr(args, "highfps_scope", False))
    lab_scope120p = bool(getattr(args, "lab_scope120p", False))
    lab_allfps = bool(getattr(args, "lab_allfps", False))
    lab_6k30p_scope = bool(getattr(args, "lab_6k30p_scope", False))
    lab_sq240p = bool(getattr(args, "lab_sq240p", False))
    lab_og1080_hfr = bool(getattr(args, "lab_og1080_hfr", False))
    lab_og1080_120p = bool(getattr(args, "lab_og1080_120p", False))
    lab_gate3_pal50 = bool(getattr(args, "lab_gate3_pal50", False))
    lab_og30p_4k = bool(getattr(args, "lab_og30p_4k", False))
    lab_scope30p_12b = bool(getattr(args, "lab_scope30p_12b", False))
    lab_58k_50p = bool(getattr(args, "lab_58k_50p", False))
    lab_raw_video = bool(getattr(args, "lab_raw_video", False))
    lab_lowrs   = bool(getattr(args, "lab_lowrs", False))
    rs_gyro     = bool(getattr(args, "rs_gyro", False))
    lab_pal50   = bool(getattr(args, "lab_pal50_ff", False))
    lab_ff60p   = bool(getattr(args, "lab_ff60p", False))
    lab_2a      = bool(getattr(args, "lab_ff60p_2a", False))
    lab_dual    = bool(getattr(args, "lab_ff60p_dual", False))
    lab_2d      = bool(getattr(args, "lab_ff60p_2d", False))
    lab_2d_4336 = bool(getattr(args, "lab_ff60p_2d_4336", False))
    lab_2e      = bool(getattr(args, "lab_ff60p_2e", False))
    lab_2f      = bool(getattr(args, "lab_ff60p_2f", False))
    lab_og32    = bool(getattr(args, "lab_ff60p_og32", False))
    lab_base    = bool(getattr(args, "lab_ff60p_baseline", False))
    use_ff60p   = lab_ff60p or lab_og32
    no_ff60p    = bool(getattr(args, "no_ff60p", False))
    no_play_cinema = bool(getattr(args, "no_play_cinema", False))

    family = "PAL" if (args.pal or args.mode in ("6.1k", "6.5k", "5.7k-4x3")) else "NTSC"
    if args.mode == "verify-subset":
        # 100%-covered verbose L18+L36 two-pass verification subset:
        # Apply [(37, scope_osd_c2_v1), (19, proxy_autogate_c2_v1)] ->
        # Put-back [(20, proxy_autogate_c2_v1), (38, scope_osd_c2_v1)] ->
        # Readback [(18, proxy_autogate_c2_v1), (36, scope_osd_c2_v1)].
        return [SCOPE_OSD_STEP, PROXY_AUTOGATE_STEP]
    if args.mode == "shutter-only":
        steps = [SHUTTER_STEP]
    elif args.mode == "menus-only":
        # dsqmenu_c2_v2 + evffill_c2_v1 do not need lcdfill_c2_v2 and default to Off (0x001157c0 == 0,
        # zero 16:9 stretch), working in Stills & 16:9 Movie -> included in menus-only unless --no-dsq.
        steps = []
        if lab_allfps or lab_6k30p_scope or lab_58k_50p:
            steps.append(OG.DMM)
        if not args.no_dsq:
            steps.append(EVFFILL_STEP)
        if not getattr(args, "no_focusmap_og", False):
            steps.append(FOCUSMAP_OG_STEP)
        if highfps_scope:
            steps.append(HIGHFPS_SCOPE_CP_STEP)
        elif lab_scope120p:
            steps.append(SCOPE120P_CP_STEP)
        elif lab_allfps:
            steps.append(OG_ALLFPS_CP_STEP)
        elif lab_6k30p_scope:
            steps.append(OG6K30P_SCOPE_CP_STEP)
        elif lab_sq240p:
            steps.append(SQ240P_CP_STEP)
        elif lab_58k_50p:
            steps.append(OG58K_50P_CP_STEP)
        elif lab_og1080_hfr:
            steps.append(OG1080_HFR_CP_STEP)
        elif lab_og1080_120p:
            steps.append(OG1080_120P_CP_STEP)
        elif lab_gate3_pal50:
            steps.append(GATE3_PAL50_12B_CP_STEP)
        elif lab_og30p_4k:
            steps.append(OG30P_4K_CP_STEP)
        elif lab_scope30p_12b:
            steps.append(SCOPE30P_12B_CP_STEP)
        elif lab_raw_video:
            steps.append(RAW_VIDEO_CP_STEP)
        elif lab_lowrs:
            steps.append(LOW_RS_CP_STEP)
        elif use_ff60p:
            steps.append(LAB_FF60P_STEP)
        elif lab_2f:
            steps.append(LAB_FF60P_2F_STEP)
        elif lab_2e:
            steps.append(LAB_FF60P_2E_STEP)
        elif lab_2d:
            steps.append(LAB_FF60P_2D_STEP)
        elif lab_2d_4336:
            steps.append(LAB_FF60P_2D_4336_STEP)
        elif lab_dual:
            steps.append(LAB_FF60P_DUAL_STEP)
        elif lab_2a:
            steps.append(LAB_FF60P_2A_STEP)
        elif lab_base or not no_ff60p:
            steps.append(LAB_FF60P_BASE_STEP)
        if rs_gyro:
            steps.append(RS_GYRO_CP_STEP)
        if highfps_scope or lab_scope120p or lab_allfps or lab_6k30p_scope or lab_sq240p or lab_58k_50p or lab_og1080_hfr or lab_og1080_120p or lab_gate3_pal50 or lab_og30p_4k or lab_scope30p_12b:
            if highfps_scope:
                steps.append(HIGHFPS_SCOPE_FILE_STEP)
            elif lab_scope120p:
                steps.append(SCOPE120P_FILE_STEP)
            elif lab_allfps:
                steps.append(OG_ALLFPS_FILE_STEP)
            elif lab_6k30p_scope:
                steps.append(OG6K30P_SCOPE_FILE_STEP)
            elif lab_sq240p:
                steps.append(SQ240P_FILE_STEP)
            elif lab_58k_50p:
                steps.append(OG58K_50P_FILE_STEP)
            elif lab_og1080_hfr:
                steps.append(OG1080_HFR_FILE_STEP)
            elif lab_og1080_120p:
                steps.append(OG1080_120P_FILE_STEP)
            elif lab_gate3_pal50:
                steps.append(GATE3_PAL50_12B_FILE_STEP)
            elif lab_og30p_4k:
                steps.append(OG30P_4K_FILE_STEP)
            else:
                steps.append(SCOPE30P_12B_FILE_STEP)
            if not args.no_play2560:
                steps.append(PLAY2560_STEP)
                steps.append(AVDEC_OG_STEP)
                if not no_play_cinema:
                    steps.append(AVCAM_ASPECT_COMPAT_STEP)
                    steps.append(PLAY_CINEMA_COMPAT_STEP)
            if (lab_6k30p_scope or lab_58k_50p) and not args.no_play57proxy:
                steps.append(PLAY57PROXY_STEP)
        if not getattr(args, "no_markers_og", False):
            steps.append(MARKERS_OG_STEP)
        if not args.no_dsq:
            steps.append(DSQ_V2_STEP)
        if not getattr(args, "no_tkhd_dsq", False):
            steps.append(TKHD_DSQ_STEP)
        if not args.no_shutter:
            steps.append(SHUTTER_STEP)
        if not args.no_fx3:
            steps.append(FX3_STEP)
        if not args.no_big6:
            steps.append(BIG6_STEP)
        if not args.no_cineei:
            steps.extend([CINEEI_CP_STEP, CINEEI_UI_STEP])
        if not args.no_main_ctrl:
            steps.append(MAIN_CTRL_STEP)
        if not args.no_sleepers:
            steps.append(SLEEPER_STEP)
        if not getattr(args, "no_flagship_sleepers", False):
            steps.append(FLAGSHIP_SLEEPERS_STEP)
        if not args.no_battery:
            steps.append(BATTERY_STEP)
        if not args.no_auto_eshutter:
            steps.append(AUTO_ESHUTTER_STEP)
        if not args.no_big6_pro:
            steps.append(BIG6_PRO_STEP)
        if not args.no_cinema_pro:
            steps.append(CINEMA_PRO_STEP)
        if not args.no_frontier:
            steps.append(FRONTIER_STEP)
        if args.hevc25:
            steps.append(OG.HEVC25)
        elif args.hevc30:
            steps.append(HEVC30_STEP)
        if args.pro_bitrate:
            steps.append(BITRATE_4K_PRO_STEP)
        if args.precap:
            steps.extend([PRECAP_CP_STEP, PRECAP_UI_STEP])
        steps.extend(wave15_cinema_lab_tail())
    else:
        st_key = {
            "multi": "default",
            "4k": "default",
            "5.7k": "real57",
            "6.9k": "size-6912x2880",
            "6.1k": "beyond-6144x4096",
            "6.5k": "beyond-6528x4288",
            "5.7k-4x3": "beyond-5760x4224",
        }[args.mode]
        steps = list(OG.STATES[st_key]["steps"])
        # Never include --cycle (collides with shutter_dial C2 hook at 0x1656000 / 0x1e79d64)
        steps = [s for s in steps if s != OG.CYCLE]
        steps = OG.for_family(steps, family)
        if args.mode == "multi":
            cp_multi = OG_MULTI_CP_PAL if family == "PAL" else OG_MULTI_CP_NTSC
            enc_multi = LAB_FF60P_OG32_FILE_STEP if lab_og32 else (OG_MULTI_FILE_PAL if family == "PAL" else OG_MULTI_FILE_NTSC)
            steps = [
                cp_multi if s[1] == "outsz2560_c2_v1" else (
                enc_multi if s[1] == "ogfile2560_hs_s_c2_v2" else s)
                for s in steps
            ]
        elif args.mode == "4k" and not args.legacy_4k:
            # Replace unconditional outsz2560_c2_v1 & ogfile2560_hs_s_c2_v2 with Dual-Res auto-safe v3!
            outsz_safe = OUTSZ_SAFE_PAL if family == "PAL" else OUTSZ_SAFE_NTSC
            ogfile_safe = OGFILE_SAFE_PAL if family == "PAL" else OGFILE_SAFE_NTSC
            steps = [
                outsz_safe if s[1] == "outsz2560_c2_v1" else (
                ogfile_safe if s[1] == "ogfile2560_hs_s_c2_v2" else s)
                for s in steps
            ]
        elif args.mode == "5.7k" and not args.si_hevc:
            # Upgrade 5.7K to 100% Auto-Safe Multi-Format (5.7K HS/S/S-I + 1080p 3:2 @ 24p/25p; 30/50/60/120p & Proxy stock 16:9!)
            cp_safe = OG57CP_SAFE_PAL if family == "PAL" else OG57CP_SAFE_NTSC
            enc_safe = OGFILE57_SAFE_PAL if family == "PAL" else OGFILE57_SAFE_NTSC
            steps = [
                cp_safe if s[1] == "og57cp_c2_v3" else (
                enc_safe if s[1] == "ogfile57r300m1_c2_v4" else s)
                for s in steps
            ]
        elif args.mode == "6.9k":
            # Upgrade 6.9K to 100% Auto-Safe Multi-Format (6.9K HS/S/S-I @ 24p/25p; 30/50/60/120p, 1080p & Proxy stock 16:9!)
            cp_safe = OG69CP_SAFE_PAL if family == "PAL" else OG69CP_SAFE_NTSC
            enc_safe = OGFILE69_SAFE_PAL if family == "PAL" else OGFILE69_SAFE_NTSC
            steps = [
                cp_safe if s[1] == "ogan69cp_c2_v1" else (
                enc_safe if s[1] == "ogfile69r300m1_c2_v4" else s)
                for s in steps
            ]
        if not args.no_play2560:
            steps.append(PLAY2560_STEP)
            steps.append(AVDEC_OG_STEP)
            if not no_play_cinema:
                steps.append(AVCAM_ASPECT_COMPAT_STEP)
        if not args.no_play57proxy:
            swap_enc = {
                "5.7k":     ("ogfile57r300m1_c2_v4",   OGFILE57_PROXY),
                "6.9k":     ("ogfile69r300m1_c2_v4",   OGFILE69_PROXY),
                "6.1k":     ("ogfile6144x4096_c2_v1",  OGFILE61_PROXY),
                "6.5k":     ("ogfile6528x4288_c2_v1",  OGFILE65_PROXY),
                "5.7k-4x3": ("ogfile5760x4224_c2_v1",  OGFILE57_43_PROXY),
            }.get(args.mode)
            if swap_enc:
                steps = [swap_enc[1] if s[1] == swap_enc[0] else s for s in steps]
            steps.append(PLAY57PROXY_STEP)
            if not no_play_cinema:
                steps.append(PLAY_CINEMA_COMPAT_STEP)
        if args.mode == "5.7k":
            if args.si and args.si_hevc:
                raise SystemExit("Pass either --si or --si-hevc, not both.")
            if args.si_hevc:
                steps.append(OG.SIH_57)
            # Note: --si (5.7K AVC All-Intra XAVC S-I) is natively built into Auto-Safe ogfile57_safe_c2_v2!
        if args.hevc25:
            steps.append(OG.HEVC25)
        elif args.hevc30:
            steps.append(HEVC30_STEP)
        if args.pro_bitrate:
            steps.append(BITRATE_4K_PRO_STEP)
        pos = next((i + 1 for i, s in enumerate(steps) if s[1] == "lcdfill_c2_v2"), None)
        if pos is None:
            raise SystemExit("Internal plan error: lcdfill_c2_v2 missing from Open Gate state. Nothing was sent.")
        if not args.no_dsq:
            # evffill_c2_v1 (L16) right after lcdfill_c2_v2; dsqmenu_c2_v2 replaces OG.DSQ_MENU (dsqmenu_c2_v1)
            steps.insert(pos, EVFFILL_STEP)
            pos += 1
            steps.append(DSQ_V2_STEP)
        if not getattr(args, "no_tkhd_dsq", False):
            steps.append(TKHD_DSQ_STEP)
        if not getattr(args, "no_focusmap_og", False):
            # focusmap_og_c2_v1 (L16) right alongside evffill_c2_v1 in the cpapp phase
            steps.insert(pos, FOCUSMAP_OG_STEP)
            pos += 1
        if lab_pal50:
            steps.insert(pos, LAB_PAL50_FF_STEP)
            pos += 1
        elif use_ff60p:
            steps.insert(pos, LAB_FF60P_STEP)
            pos += 1
        elif lab_2f:
            steps.insert(pos, LAB_FF60P_2F_STEP)
            pos += 1
        elif lab_2e:
            steps.insert(pos, LAB_FF60P_2E_STEP)
            pos += 1
        elif lab_2d:
            steps.insert(pos, LAB_FF60P_2D_STEP)
            pos += 1
        elif lab_2d_4336:
            steps.insert(pos, LAB_FF60P_2D_4336_STEP)
            pos += 1
        elif lab_dual:
            steps.insert(pos, LAB_FF60P_DUAL_STEP)
            pos += 1
        elif lab_2a:
            steps.insert(pos, LAB_FF60P_2A_STEP)
            pos += 1
        elif lab_raw_video:
            steps.insert(pos, RAW_VIDEO_CP_STEP)
            pos += 1
        elif lab_base or (args.mode == "multi" and not no_ff60p):
            steps.insert(pos, LAB_FF60P_BASE_STEP)
            pos += 1
        if rs_gyro:
            steps.insert(pos, RS_GYRO_CP_STEP)
            pos += 1
        if not getattr(args, "no_markers_og", False):
            # markers_og_c2_v1 (L19) right alongside focusmap_og_c2_v1 (100% stock pass-through in Mode 0 Off 16:9, live DSQ)
            steps.insert(pos, MARKERS_OG_STEP)
        if args.mode == "multi":
            steps.append(OG_MENU_PAL if family == "PAL" else OG_MENU_NTSC)
        if not args.no_shutter:
            steps.append(SHUTTER_STEP)
        if not args.no_fx3:
            steps.append(FX3_STEP)
        if not args.no_big6:
            steps.append(BIG6_STEP)
        if not args.no_cineei:
            steps.extend([CINEEI_CP_STEP, CINEEI_UI_STEP])
        if not args.no_main_ctrl:
            steps.append(MAIN_CTRL_STEP)
        if not args.no_sleepers:
            steps.append(SLEEPER_STEP)
        if not getattr(args, "no_flagship_sleepers", False):
            steps.append(FLAGSHIP_SLEEPERS_STEP)
        if not args.no_battery:
            steps.append(BATTERY_STEP)
        if not args.no_auto_eshutter:
            steps.append(AUTO_ESHUTTER_STEP)
        if not args.no_big6_pro:
            steps.append(BIG6_PRO_STEP)
        if not args.no_cinema_pro:
            steps.append(CINEMA_PRO_STEP)
        if not args.no_frontier:
            steps.append(FRONTIER_STEP)
        if args.precap:
            steps.extend([PRECAP_CP_STEP, PRECAP_UI_STEP])
        steps.extend(wave15_cinema_lab_tail())

    return steps



PUTBACK_LEVEL_MAP = {5: 6, 13: 14, 16: 17, 19: 20, 37: 38}


def build_putback_plan(apply_steps: list, pins_dict: dict) -> list:
    """Convert an ordered apply plan into its exact reverse-order put-back plan (L38->L20->L17->L14->L6)."""
    pb_steps = []
    for lv, design, _sha, facts, what in reversed(apply_steps):
        pb_lv = PUTBACK_LEVEL_MAP.get(lv)
        if pb_lv is None:
            raise SystemExit(f"Internal put-back error: no reverse level for L{lv} {design}. Nothing was sent.")
        pb_sha = CUSTOM_PINS.get((pb_lv, design)) or pins_dict.get((pb_lv, design))
        if not pb_sha:
            raise SystemExit(f"Internal put-back error: missing SHA-256 pin for L{pb_lv} {design}. Nothing was sent.")
        pb_steps.append((pb_lv, design, pb_sha, facts, f"Put back: {what}"))
    return pb_steps


_PUTBACK_FACTS_MAP = {5: "level56", 6: "level56", 13: "level1314", 14: "level1314", 16: "level1617", 17: "level1617", 19: "level1920", 20: "level1920", 37: "level3638", 38: "level3638"}


def _last_applied_suite_path(OG) -> Path:
    """Return path to session-local last_applied_suite.json under camera_private (never tracked in git)."""
    return Path(OG.PRIVATE) / "last_applied_suite.json"


def _is_valid_sha256_hex(val) -> bool:
    return isinstance(val, str) and bool(HEX64_RE.match(val))


def _validate_manifest_payload(data) -> dict | None:
    """Strictly validate last_applied_suite.json (mode, family, optional bool in_progress, non-empty non-duplicate [lv, design, sha256])."""
    if not isinstance(data, dict):
        return None
    mode = data.get("mode")
    family = data.get("family")
    raw_steps = data.get("steps")
    in_progress = data.get("in_progress", False)
    if not isinstance(in_progress, bool):
        return None
    if not isinstance(mode, str) or not mode.strip():
        return None
    if not isinstance(family, str) or family not in ("NTSC", "PAL"):
        return None
    if not isinstance(raw_steps, list) or len(raw_steps) == 0:
        return None
    norm_steps: list[tuple[int, str, str]] = []
    seen_pairs: set[tuple[int, str]] = set()
    seen_designs: set[str] = set()
    for item in raw_steps:
        if not isinstance(item, (list, tuple)) or len(item) != 3:
            return None
        lv, des, sha = item
        if isinstance(lv, bool) or not isinstance(lv, int) or lv not in PUTBACK_LEVEL_MAP:
            return None
        if not isinstance(des, str) or not des.strip():
            return None
        if not _is_valid_sha256_hex(sha):
            return None
        pair = (lv, des)
        if pair in seen_pairs or des in seen_designs:
            return None
        seen_pairs.add(pair)
        seen_designs.add(des)
        norm_steps.append((lv, des, sha.lower()))
    return {"mode": mode.strip(), "family": family, "steps": norm_steps, "in_progress": in_progress}


def _match_last_applied_suite(saved: dict | None, mode: str, family: str, apply_steps: list) -> bool:
    """Return True strictly when saved completed manifest matches mode, family, exact step order, and every SHA-256 pin."""
    if not isinstance(saved, dict) or not apply_steps:
        return False
    if saved.get("in_progress") is True:
        return False
    if saved.get("mode") != str(mode) or saved.get("family") != str(family):
        return False
    cur_triples: list[tuple[int, str, str]] = []
    seen_pairs: set[tuple[int, str]] = set()
    for step in apply_steps:
        if not isinstance(step, (list, tuple)) or len(step) < 3:
            return False
        lv, des, sha = step[0], step[1], step[2]
        if isinstance(lv, bool) or not isinstance(lv, int) or not isinstance(des, str) or not _is_valid_sha256_hex(sha):
            return False
        pair = (lv, des)
        if pair in seen_pairs:
            return False
        seen_pairs.add(pair)
        cur_triples.append((lv, des, sha.lower()))
    return saved.get("steps") == cur_triples


def _manifest_sha256(OG) -> str | None:
    """Return SHA-256 of last_applied_suite.json without following symlinks, or None if absent/symlink/unreadable."""
    p = _last_applied_suite_path(OG)
    try:
        if p.is_symlink() or not p.is_file():
            return None
        return hashlib.sha256(p.read_bytes()).hexdigest()
    except OSError:
        return None


def _save_last_applied_suite(OG, mode: str, family: str, apply_steps: list, *, in_progress: bool = False) -> bool:
    """Atomically persist last applied plan (mode, family, [[level, design, sha256], ...]; zero PII/paths)."""
    p = _last_applied_suite_path(OG)
    norm_steps: list[list] = []
    seen_pairs: set[tuple[int, str]] = set()
    for lv, design, sha, *_ in apply_steps:
        pair = (int(lv), str(design))
        if pair in seen_pairs or not _is_valid_sha256_hex(str(sha)):
            raise ValueError(f"Refusing to persist invalid/duplicate applied step in manifest: {pair}")
        seen_pairs.add(pair)
        norm_steps.append([int(lv), str(design), str(sha).lower()])
    payload: dict = {
        "mode": str(mode),
        "family": str(family),
        "steps": norm_steps,
    }
    if in_progress:
        payload["in_progress"] = True
    tmp_path: Path | None = None
    try:
        p.parent.mkdir(parents=True, exist_ok=True)
        if p.is_symlink():
            raise OSError(f"Refusing to write symlinked manifest {p.name}")
        fd, tmp_name = tempfile.mkstemp(prefix=f".{p.name}.", suffix=".tmp", dir=str(p.parent))
        tmp_path = Path(tmp_name)
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(json.dumps(payload, indent=2) + "\n")
            fh.flush()
            try:
                os.fsync(fh.fileno())
            except OSError:
                pass
        os.replace(tmp_path, p)
        tmp_path = None
        return True
    except OSError as exc:
        if tmp_path is not None:
            try:
                if tmp_path.exists():
                    tmp_path.unlink()
            except OSError:
                pass
        print(f"[WARN] Could not save {p.name}: {exc}")
        return False


def _load_last_applied_suite(OG) -> dict | None:
    """Load and strictly validate camera_private/last_applied_suite.json (rejects symlinks); return None on any schema/IO error."""
    p = _last_applied_suite_path(OG)
    if p.is_symlink() or not p.is_file():
        return None
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
    except Exception:
        return None
    return _validate_manifest_payload(data)


def _clear_last_applied_suite(OG, *, expected_sha256: str | None = None) -> bool:
    """Remove last_applied_suite.json after verified stock put-back; refuses symlinks and mid-putback mutations."""
    p = _last_applied_suite_path(OG)
    try:
        if p.is_symlink():
            print(f"[WARN] Refusing to unlink symlinked manifest {p.name}")
            return False
        if expected_sha256 is not None:
            if not p.is_file():
                print(f"[WARN] Manifest {p.name} disappeared mid-putback; refusing to treat as cleared")
                return False
            cur_sha = hashlib.sha256(p.read_bytes()).hexdigest()
            if cur_sha != expected_sha256.lower():
                print(f"[WARN] Manifest {p.name} changed mid-putback (TOCTOU); refusing to unlink")
                return False
        if p.is_file():
            p.unlink()
        return (not p.exists()) and (not p.is_symlink())
    except OSError as exc:
        print(f"[WARN] Could not clear {p.name}: {exc}")
        return False


def _install_identity_gate_into_kit(P, OG, *, service_required: bool = False):
    """Install mandatory ILCE-7CM2 Ver. 2.01 pre-staging/pre-cleanup identity gate onto CT1/CT6."""
    import camera_identity_gate as _cig
    req = bool(getattr(OG, "_a7cii_service_required", False) or service_required)
    OG._a7cii_service_required = req
    _cig.install_identity_gate(P.R, P.c, service_required=req)
    if not getattr(OG, "_a7cii_orig_one_session_modules", None):
        _orig_osm = OG.one_session_modules
        def _gated_one_session_modules():
            _c, _R, _osn = _orig_osm()
            _cig.install_identity_gate(_R, _c, service_required=bool(getattr(OG, "_a7cii_service_required", False)))
            return _c, _R, _osn
        OG._a7cii_orig_one_session_modules = _orig_osm
        OG.one_session_modules = _gated_one_session_modules
    return _cig


_FRESH_READBACK_ORIG_LEVEL = {36: 38, 18: 20}


def _resolve_putback_fresh_readback_steps(steps, pins_dict) -> tuple[list[tuple], list[tuple[int, str]]]:
    """Map EVERY put-back step to a dedicated read-only fresh stock readback check step.

    Returns `(check_steps, uncovered_steps)`:
      - L38 -> matching L36 (`level3638`) check step if pinned in CUSTOM_PINS or pins_dict
      - L20 -> matching L18 (`level18`) check step if pinned in CUSTOM_PINS or pins_dict
      - Any step without a pinned read-only stock check (including L6/L14/L17 or missing L36/L18 pin)
        is appended to `uncovered_steps` so recovery fails closed (`unverified`).
    """
    pins = pins_dict or {}
    check_steps: list[tuple] = []
    uncovered_steps: list[tuple[int, str]] = []
    for lv, design, _sha, _facts, _what in steps:
        if lv == 38:
            sha36 = CUSTOM_PINS.get((36, design)) or pins.get((36, design))
            if sha36:
                check_steps.append((36, design, sha36, "level3638", f"Fresh L36 stock readback: {design}"))
            else:
                uncovered_steps.append((lv, design))
        elif lv == 20:
            sha18 = CUSTOM_PINS.get((18, design)) or pins.get((18, design))
            if sha18:
                check_steps.append((18, design, sha18, "level18", f"Fresh L18 stock readback: {design}"))
            else:
                uncovered_steps.append((lv, design))
        else:
            uncovered_steps.append((lv, design))
    return check_steps, uncovered_steps


def _verify_fresh_readback_result(
    chk_step, ct6, *, raw_result=None, expected_spec=None, runtime_out=None
) -> tuple[bool, str]:
    """Strictly verify one fresh read-only L36 or L18 stock-site & guard-identity readback result."""
    import camera_identity_gate as _cig

    chk_lv, chk_des = chk_step[0], chk_step[1]
    if not isinstance(ct6, dict):
        return False, f"L{chk_lv} {chk_des} missing ct6 readback payload"
    if ct6.get("library_on_camera_after") is not False:
        return False, f"L{chk_lv} {chk_des} readback helper was not confirmed removed"
    if ct6.get("leftover_removed"):
        return False, f"L{chk_lv} {chk_des} encountered unexpected leftover helper removal during fresh readback"
    res_f = ct6.get("result")
    if not isinstance(res_f, dict):
        return False, f"L{chk_lv} {chk_des} missing result facts"
    if res_f.get("complete") is not True:
        return False, f"L{chk_lv} {chk_des} readback result incomplete"
    if res_f.get("header_ok") is not True:
        return False, f"L{chk_lv} {chk_des} readback result header_ok is not True"
    raw_bytes = raw_result if raw_result is not None else ct6.get("raw_result_bytes")
    return _cig.verify_raw_readback_guards_and_sites(
        chk_lv, chk_des, raw_bytes, res_f, expected_spec, runtime_out=runtime_out,
    )


def _run_putback_one_session(
    steps,
    firmware,
    family,
    clear,
    OG,
    P,
    *,
    applied_session_matched: bool = False,
    expected_readback_specs=None,
    strict_pins: bool = False,
    args=None,
) -> tuple[int, list[tuple[int, str, str]], dict]:
    """Run reverse put-back in ONE USB session + mandatory full-step two-pass verified stock readback."""
    import camera_identity_gate as _cig
    if not steps:
        return 0, [], {
            "status": "unverified",
            "verified": False,
            "applied_session_matched": bool(applied_session_matched),
            "all_putback_steps_ok": False,
            "fresh_readback_covers_all_steps": False,
            "uncovered_steps": [],
            "fresh_stock_calls": 0,
            "covered_steps": 0,
            "total_steps": 0,
            "helper_absent": False,
            "identity_stable": False,
            "stock_readback_ok": False,
            "readings": [],
            "reason": "empty put-back plan: no applied steps to restore or verify",
        }

    seen_pb_pairs: set[tuple[int, str]] = set()
    seen_pb_designs: set[str] = set()
    for st in steps:
        pair = (int(st[0]), str(st[1]))
        if pair in seen_pb_pairs or str(st[1]) in seen_pb_designs:
            return 0, [], {
                "status": "unverified",
                "verified": False,
                "applied_session_matched": bool(applied_session_matched),
                "all_putback_steps_ok": False,
                "fresh_readback_covers_all_steps": False,
                "uncovered_steps": [f"duplicate:L{pair[0]}:{pair[1]}"],
                "fresh_stock_calls": 0,
                "covered_steps": 0,
                "total_steps": len(steps),
                "helper_absent": False,
                "identity_stable": False,
                "stock_readback_ok": False,
                "readings": [],
                "reason": f"duplicate step in put-back plan: L{pair[0]}:{pair[1]}",
            }
        seen_pb_pairs.add(pair)
        seen_pb_designs.add(str(st[1]))

    try:
        ready = OG.wait_for_drive(first=True)
    except KeyboardInterrupt:
        ready = False
    if not ready:
        raise SystemExit("STOPPED: the camera did not show as a USB drive. Nothing was sent.")

    c, R, osn = OG.one_session_modules()
    _cig.install_identity_gate(R, c, service_required=True)
    # Mark all put-back steps as `soft` so one_session.py continues on non-hard refusals
    # while STILL hard-stopping immediately if `undo_incomplete` (hard=True) ever occurs!
    all_keys = tuple(design for _, design, *_ in steps)
    ad = osn.DesignAdapter(R, c, soft=all_keys, name=f"putback_{len(steps)}steps")
    libs = osn.libraries(steps, ad)

    # Load clean-room expected guard/site specifications for independent raw readback verification
    if expected_readback_specs is not None:
        readback_specs = dict(expected_readback_specs)
    else:
        try:
            readback_specs = _cig.load_readback_expectations()
        except Exception:
            readback_specs = {}

    # Resolve and prepare independent read-only stock readback checks covering EVERY applied step
    check_steps, uncovered_steps = _resolve_putback_fresh_readback_steps(steps, P.PINS)
    # H-4 / P2-2: Copy custom check helpers FIRST, then apply local_pins.json overrides (when not --strict-pins)
    # and sync updated pins into BOTH P.PINS and R.DESIGN_LIBS before ad.prepare(chk_step)!
    if check_steps:
        for cs in check_steps:
            try:
                ensure_custom_copied([(cs[0], cs[1])], args=args)
            except (Exception, SystemExit):
                pass
        check_steps = _apply_local_pin_overrides(check_steps, P.PINS, strict_pins, args)
        design_libs = getattr(R, "DESIGN_LIBS", None)
        for cs in check_steps:
            P.PINS[(cs[0], cs[1])] = cs[2]
            if isinstance(design_libs, dict):
                design_libs.setdefault(cs[1], {})[cs[0]] = (
                    f"../helper_c2/libJit_c2_level{cs[0]}_{cs[1]}.so",
                    cs[2],
                )
    prepared_checks: list[tuple[tuple, bytes, dict]] = []
    for chk_step in check_steps:
        chk_lv, chk_des = chk_step[0], chk_step[1]
        orig_lv = _FRESH_READBACK_ORIG_LEVEL.get(chk_lv, chk_lv)
        exp_spec = readback_specs.get((chk_lv, chk_des))
        if exp_spec is None:
            uncovered_steps.append((orig_lv, chk_des))
            continue
        try:
            chk_lib = ad.prepare(chk_step)
        except (Exception, SystemExit):
            uncovered_steps.append((orig_lv, chk_des))
        else:
            prepared_checks.append((chk_step, chk_lib, exp_spec))

    if firmware != c.EXPECTED_FIRMWARE:
        raise SystemExit(f"This is only for firmware {c.EXPECTED_FIRMWARE}. Nothing was sent.")
    for step in steps:
        ad.prepare(step)
        ad.offline_checks(step, libs[ad.key(step)])
    good, bad = osn.selftest(steps, libs, ad)
    if bad:
        raise SystemExit("The one-session self-test failed (%s). Nothing was sent." % "; ".join(bad))

    import ct1_stage2_service as service
    _cig.install_identity_gate(R, c, service, service_required=True)
    ad.prepare(steps[0])
    known_before = dict(R.KNOWN_LIBS) if hasattr(R, "KNOWN_LIBS") else None
    if known_before is not None:
        R.KNOWN_LIBS.update(osn.known_libs(steps, ad))
        for chk_step, _chk_lib, _exp_spec in prepared_checks:
            R.KNOWN_LIBS[chk_step[2]] = chk_step[1]

    uncovered_labels = [f"L{lv}:{des}" for lv, des in uncovered_steps]
    if not uncovered_labels and len(prepared_checks) != len(steps):
        uncovered_labels = [f"coverage_mismatch:{len(prepared_checks)}/{len(steps)}"]

    recovery_ver: dict = {
        "status": "unverified",
        "verified": False,
        "fresh_readback_covers_all_steps": False,
        "uncovered_steps": list(uncovered_labels),
        "fresh_stock_calls": 0,
        "covered_steps": len(prepared_checks),
        "total_steps": len(steps),
        "helper_absent": False,
        "identity_stable": False,
        "stock_readback_ok": False,
        "runtime_continuity_verified": False,
        "reason": "put-back session did not reach two-pass verification",
    }
    res: dict = {}
    session_completed = False
    try:
        with c.Session(ad.name, test="CT6") as session:
            session.results.update(
                firmware_shown_on_camera=firmware,
                plan=[ad.key(s) for s in steps],
                libraries={ad.key(s): ad.pin(s) for s in steps},
                which="putback_one_session",
                family=family,
                model=P.MODEL,
            )
            try:
                inner = service.connect(session)
            except c.StopTest as exc:
                session.results["one_session_stop"] = f"before the first step: {exc}"
                raise

            def _pb_body(cam):
                nonlocal recovery_ver
                osn.body(session, cam, steps, libs, ad, first_clear=clear)
                rec_inner = session.results.get("one_session") or {}
                steps_rec = rec_inner.get("steps") or []
                # C-4: require library_on_camera_after is False on EVERY reverse step
                all_ok = (
                    len(steps_rec) == len(steps)
                    and not rec_inner.get("stopped_at")
                    and all(
                        bool(e.get("ok"))
                        and (e.get("ct6") or {}).get("library_on_camera_after") is False
                        for e in steps_rec
                    )
                )
                last_res_sha = (
                    ((steps_rec[-1].get("ct6") or {}).get("result") or {}).get("sha256")
                    or steps_rec[-1].get("result_sha256")
                    or ((session.results.get("ct6") or {}).get("result") or {}).get("sha256")
                    or clear
                ) if steps_rec else clear
                fresh_stock_calls = 0

                res_path = getattr(R, "RESULT_PATH", None)
                clear_res_fn = getattr(R, "body_clear_result", None)
                can_clear_result = isinstance(res_path, (bytes, bytearray)) and callable(clear_res_fn)

                def _clear_result_file(sha_to_clear: str | None, tag_label: str) -> None:
                    if not (can_clear_result and sha_to_clear):
                        return
                    saved_clr = getattr(R, "CLEAR_SHA", None)
                    try:
                        R.CLEAR_SHA = sha_to_clear
                        ss_clr = osn.StepSession(session, f"clear_result_{tag_label}")
                        clear_res_fn(ss_clr, cam, b"")
                    finally:
                        R.CLEAR_SHA = saved_clr

                # C-3: clear stale RESULT_PATH before Pass 1 so capture_recovery_state verifies clean RAM disk
                if all_ok and applied_session_matched and not uncovered_labels and can_clear_result and last_res_sha:
                    _clear_result_file(last_res_sha, "pre_pass1")
                    last_res_sha = None

                def _fresh_readback(pass_idx: int) -> tuple[bool, str, dict | None]:
                    nonlocal last_res_sha, fresh_stock_calls
                    if uncovered_labels or len(prepared_checks) != len(steps) or len(steps) == 0:
                        return False, "fresh stock readback does not cover every applied step", None
                    summaries: list[str] = []
                    checked_keys: list[str] = []
                    pass_lib_bases: dict[str, tuple[int, int]] = {}
                    pass_av_phys: int | None = None
                    pass_ops_ptr: int | None = None
                    for chk_step, chk_lib, exp_spec in prepared_checks:
                        chk_lv, chk_des = chk_step[0], chk_step[1]
                        ad.prepare(chk_step)
                        osn.point_at(R, chk_lib, None)
                        saved_clear_sha = getattr(R, "CLEAR_SHA", None)
                        saved_known = dict(R.KNOWN_LIBS) if hasattr(R, "KNOWN_LIBS") else None
                        try:
                            R.CLEAR_SHA = last_res_sha
                            # C-4: clear R.KNOWN_LIBS during fresh readback so stray kit libs cannot be silently deleted
                            if saved_known is not None:
                                R.KNOWN_LIBS.clear()
                            ss = osn.StepSession(session, f"verify_r{pass_idx}_L{chk_lv}_{chk_des}")
                            captured_raw: dict[str, bytes | None] = {"readcheck_result.txt": None}
                            orig_save_bytes = getattr(ss, "save_bytes", None)

                            def _capturing_save_bytes(name, data, _orig=orig_save_bytes, _cap=captured_raw):
                                if name == "readcheck_result.txt" and isinstance(data, (bytes, bytearray)):
                                    _cap["readcheck_result.txt"] = bytes(data)
                                if callable(_orig):
                                    return _orig(name, data)
                                return None

                            ss.save_bytes = _capturing_save_bytes
                            R.body_run(ss, cam, chk_lib)
                        finally:
                            # L-1: always restore R.CLEAR_SHA & R.KNOWN_LIBS
                            R.CLEAR_SHA = saved_clear_sha
                            if saved_known is not None:
                                R.KNOWN_LIBS.clear()
                                R.KNOWN_LIBS.update(saved_known)
                        fresh_stock_calls += 1
                        ct6 = ss.results.get("ct6") or {}
                        res_f = ct6.get("result") or {}
                        if res_f.get("sha256"):
                            last_res_sha = res_f["sha256"]
                            session.results["ct6"] = ct6
                        raw_bytes = captured_raw["readcheck_result.txt"]
                        if raw_bytes is None and isinstance(ct6, dict):
                            raw_bytes = ct6.get("raw_result_bytes")
                        step_rt: dict = {}
                        ok_chk, detail_chk = _verify_fresh_readback_result(
                            chk_step, ct6, raw_result=raw_bytes, expected_spec=exp_spec, runtime_out=step_rt,
                        )
                        if not ok_chk:
                            return False, f"pass {pass_idx}: {detail_chk}", None
                        # C-3: verify intra-pass runtime address-space continuity across steps
                        checked_keys.append(str(step_rt.get("checked_key") or f"{chk_lv}:{chk_des}"))
                        for lib_nm, bounds in (step_rt.get("lib_bases") or {}).items():
                            prev_b = pass_lib_bases.get(lib_nm)
                            if prev_b is not None and prev_b != bounds:
                                return (
                                    False,
                                    f"pass {pass_idx}: intra-pass {lib_nm} base drifted "
                                    f"(0x{prev_b[0]:x}-0x{prev_b[1]:x} vs 0x{bounds[0]:x}-0x{bounds[1]:x})",
                                    None,
                                )
                            pass_lib_bases[lib_nm] = bounds
                        if step_rt.get("av_cam_phys") is not None:
                            if pass_av_phys is not None and pass_av_phys != step_rt["av_cam_phys"]:
                                return False, f"pass {pass_idx}: intra-pass av-cam.bin physical address drifted", None
                            pass_av_phys = step_rt["av_cam_phys"]
                        if step_rt.get("libobj_ops_ptr") is not None:
                            if pass_ops_ptr is not None and pass_ops_ptr != step_rt["libobj_ops_ptr"]:
                                return False, f"pass {pass_idx}: intra-pass libObj ops_ptr drifted", None
                            pass_ops_ptr = step_rt["libobj_ops_ptr"]
                        summaries.append(detail_chk)

                    # C-3: clear RESULT_PATH cleanly at end of Pass 1 and Pass 2
                    if can_clear_result and last_res_sha:
                        _clear_result_file(last_res_sha, f"post_pass{pass_idx}")
                        last_res_sha = None

                    pass_fp = {
                        "checked_keys": checked_keys,
                        "lib_bases": pass_lib_bases,
                        "av_cam_phys": pass_av_phys,
                        "libobj_ops_ptr": pass_ops_ptr,
                    }
                    return True, f"pass {pass_idx}: " + "; ".join(summaries), pass_fp

                recovery_ver = _cig.verify_two_pass_recovery(
                    session, cam, R.read, R.LIB_PATH, _fresh_readback, c.StopTest,
                    applied_session_matched=applied_session_matched,
                    all_putback_steps_ok=all_ok,
                    expected_step_count=len(steps),
                    uncovered_steps=uncovered_labels,
                    result_path=(bytes(res_path) if can_clear_result else None),
                    require_runtime_fingerprint=True,
                )
                recovery_ver["fresh_stock_calls"] = fresh_stock_calls
                recovery_ver["covered_steps"] = len(prepared_checks)
                recovery_ver["total_steps"] = len(steps)

            try:
                R.service_session(session, inner, _pb_body, libs[ad.key(steps[0])])
            except c.StopTest as exc:
                session.results["one_session_stop"] = str(exc)
                raise
            finally:
                import time as _t
                _t.sleep(3)
                c.print_pnp(session, "after the stop request")
            session_completed = True
        # C-1: dedented outside `with c.Session(...)` so StopTest never leaves `res` unbound!
        res = dict(session.results)
    finally:
        if known_before is not None:
            R.KNOWN_LIBS.clear()
            R.KNOWN_LIBS.update(known_before)

    rec = res.get("one_session") or {}
    done_cnt = 0
    refused: list[tuple[int, str, str]] = []
    for n, entry in enumerate(rec.get("steps", []), 1):
        st_txt = entry.get("text", "unknown")
        ct6_entry = entry.get("ct6") or {}
        has_residue = ct6_entry.get("library_on_camera_after") is not False
        print(f"Put-Back Step {n:2d}/{len(steps)}: {entry.get('step')} -> {st_txt}")
        if not entry.get("ok"):
            refused.append((n, str(entry.get("step")), str(st_txt)))
        if has_residue:
            refused.append((n, str(entry.get("step")), "helper /tmp/jiritsu/libJit.so was not confirmed deleted after step"))
        if entry.get("ok") and not has_residue:
            done_cnt += 1

    stop_msg = res.get("one_session_stop")
    stopped_at = rec.get("stopped_at")
    if stopped_at or stop_msg or not session_completed:
        why_stop = stop_msg or (f"stopped at step {stopped_at}" if stopped_at else "put-back session did not complete")
        if not refused:
            step_num = int(stopped_at) if isinstance(stopped_at, int) else 0
            refused.append((step_num, "session_stop", str(why_stop)))
        recovery_ver["verified"] = False
        recovery_ver["status"] = "unverified"
        if not recovery_ver.get("reason") or recovery_ver["reason"] == "put-back session did not reach two-pass verification":
            recovery_ver["reason"] = f"put-back session halted: {why_stop}"

    return done_cnt, refused, recovery_ver


def _is_usb_handshake_exception(exc: BaseException) -> bool:
    exc_name = type(exc).__name__
    exc_msg = str(exc)
    return exc_name in ("GenericUsbException", "USBError") or "libusb" in exc_msg.lower() or "usb" in exc_name.lower()


def _should_retry_usb_handshake(exc: BaseException, attempt: int, step1_started: bool) -> bool:
    """Only retry USB handshake errors before Step 1 starts (never retry mid-session after writes/reads began)."""
    return (attempt == 0) and (not step1_started) and _is_usb_handshake_exception(exc)


def _finalize_putback_decision(
    OG,
    steps,
    pb_done,
    pb_refused,
    pb_recovery,
    _cig,
    *,
    expected_manifest_sha: str | None = None,
    recovery_nonce: str | None = None,
) -> int:
    """Fail-closed put-back finalization: clear manifest and emit RESTORED only when every
    applied step passed fresh two-pass stock readback (fresh_stock_calls >= 2 * len(steps))."""
    if recovery_nonce is not None and not RECOVERY_NONCE_RE.fullmatch(str(recovery_nonce)):
        print(f"PUT-BACK RECOVERY UNVERIFIED: invalid recovery nonce")
        print(f"{_cig.RECOVERY_TOKEN_UNVERIFIED} (invalid recovery nonce)")
        return 1
    pb_rec = pb_recovery if isinstance(pb_recovery, dict) else {}
    try:
        fresh_calls = int(pb_rec.get("fresh_stock_calls", 0))
    except (TypeError, ValueError):
        fresh_calls = 0
    min_calls = 2 * len(steps)
    is_restored = (
        len(steps) > 0
        and int(pb_done) == len(steps)
        and len(pb_refused) == 0
        and pb_rec.get("verified") is True
        and pb_rec.get("status") == "restored"
        and pb_rec.get("fresh_readback_covers_all_steps") is True
        and not pb_rec.get("uncovered_steps")
        and fresh_calls >= min_calls
        and pb_rec.get("helper_absent") is not False
        and pb_rec.get("stranded_helper_detected") is not True
        and pb_rec.get("runtime_continuity_verified") is not False
    )
    if is_restored:
        if not _clear_last_applied_suite(OG, expected_sha256=expected_manifest_sha):
            print(f"PUT-BACK RECOVERY UNVERIFIED: failed to clear {_last_applied_suite_path(OG).name}")
            print(f"{_cig.RECOVERY_TOKEN_UNVERIFIED} (manifest could not be cleared)")
            return 1
        print(f"ALL {len(steps)} STEPS PUT BACK TO STOCK CLEANLY IN ONE USB SESSION!")
        if recovery_nonce:
            print(f"Recovery details: {pb_rec.get('reason', 'verified')}")
            print(f"{_cig.RECOVERY_TOKEN_RESTORED} [nonce={recovery_nonce}]")
        else:
            print(f"{_cig.RECOVERY_TOKEN_RESTORED} ({pb_rec.get('reason', 'verified')})")
        return 0

    why = pb_rec.get("reason")
    if not why:
        if len(pb_refused) > 0:
            why = f"{len(pb_refused)} put-back step(s) refused"
        elif len(steps) == 0:
            why = "empty put-back plan"
        elif pb_rec.get("fresh_readback_covers_all_steps") is not True:
            why = "fresh stock readback does not cover every applied step"
        elif fresh_calls < min_calls:
            why = f"insufficient fresh stock readback calls ({fresh_calls} < {min_calls})"
        else:
            why = "two-pass stock recovery verification did not pass"
    print(f"PUT-BACK RECOVERY UNVERIFIED: {pb_done}/{len(steps)} steps ok ({len(pb_refused)} refused) — {why}")
    for step_idx, step_des, step_why in pb_refused:
        print(f"  [REFUSED] Step {step_idx:2d} ({step_des}): {step_why}")
    print(f"{_cig.RECOVERY_TOKEN_UNVERIFIED} ({why})")
    print("Retaining last_applied_suite.json because recovery is unverified.")
    print("Pull the NP-FZ100 battery for 10-15 seconds to return volatile RAM to 100% stock (0 NAND touched).")
    return 1


def _run_telemetry_all(args, P, OG) -> None:
    """Run all 6 read-only Level 36 telemetry checks in ONE USB session (or offline/selftest)."""
    family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
    tele_steps = build_telemetry_plan(family)
    OG.check_libraries(tele_steps)
    print(f"Level 36 read-only telemetry ALL ({family}): {len(tele_steps)} checks in ONE USB session:")
    for i, (lv, design, sha, _, what) in enumerate(tele_steps, 1):
        print(f"  Check {i:2d}: L{lv} {design:24s} [{sha[:12]}...] - {what}")

    c, R, osn = OG.one_session_modules()

    class _TelemetryAdapter(osn.DesignAdapter):
        """Read-only Level 36 adapter: accepts any complete L36 verdict so all 6 checks run in one session."""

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

    ad = _TelemetryAdapter(R, c, name=f"telemetry_all_{family.lower()}_{len(tele_steps)}steps")
    libs = osn.libraries(tele_steps, ad)

    if not args.go:
        for st in tele_steps:
            ad.prepare(st)
            ad.offline_checks(st, libs[ad.key(st)])
            print(f"PASS  offline_checks: L{st[0]} {st[1]}")
        if args.selftest:
            # Verify Level 36 judge accepts every valid verdict without stopping mid-session
            for v in ("APPLIED", "READY", "PARTLY APPLIED", "NOT READY"):
                ok, txt, hard = ad.judge(tele_steps[0], {"complete": True, "level3638": {"verdict": v}})
                assert ok and not hard and v in txt, f"TelemetryAdapter failed on {v}: {(ok, txt, hard)}"
            ok, _, _ = ad.judge(tele_steps[0], {"complete": True, "level3638": {"verdict": None}})
            assert not ok, "TelemetryAdapter must reject missing verdict"
            good, bad = osn.selftest(tele_steps, libs, ad)
            for line in good:
                print("PASS  " + line)
            for line in bad:
                print("FAIL  " + line)
            if bad:
                raise SystemExit("TELEMETRY SELFTEST FAILED")
            print(f"ALL {len(tele_steps)} LEVEL-36 TELEMETRY STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
            return
        print("\nDry verification complete. Pass --go to read live telemetry in ONE USB session (or --selftest to simulate).")
        return

    clear = args.clear_result or OG.last_result_sha()
    if clear:
        print(f"Passing first_clear={clear[:16]}...")
    try:
        ready = OG.wait_for_drive(first=True)
    except KeyboardInterrupt:
        ready = False
    if not ready:
        raise SystemExit("STOPPED: the camera did not show as a USB drive. Nothing was sent.")

    import camera_identity_gate as _cig_t
    _cig_t.install_identity_gate(R, c, service_required=True)
    res = osn.run_live(
        tele_steps,
        libs,
        ad,
        P.FIRMWARE,
        first_clear=clear,
        record={"which": "telemetry_all", "family": family, "model": P.MODEL},
    )
    rec = res.get("one_session") or {}
    folder = Path(res["folder"]) if res.get("folder") else None

    print("\n" + "=" * 78)
    print(f"LEVEL 36 READ-ONLY TELEMETRY SUMMARY ({family}, {rec.get('done', 0)}/{len(tele_steps)} completed):")
    print("=" * 78)
    for n, (st, entry) in enumerate(zip(tele_steps, rec.get("steps", [])), 1):
        design = st[1]
        print(f"\n[{n}/{len(tele_steps)}] {design} -> {entry.get('text')}")
        raw_path = (folder / f"{design}_readcheck_result.txt") if folder else None
        if raw_path and raw_path.is_file():
            for ln in extract_telemetry_lines(raw_path.read_text(encoding="utf8", errors="replace")):
                print("  " + ln)
        else:
            print("  (result file not saved)")
    steps_rec = rec.get("steps") or []
    residue_steps = [
        e.get("step") for e in steps_rec
        if (e.get("ct6") or {}).get("library_on_camera_after") is not False
    ]
    if residue_steps:
        print(f"ERROR: helper /tmp/jiritsu/libJit.so removal not confirmed on telemetry step(s): {residue_steps}")
        raise SystemExit(1)
    if rec.get("done") != len(tele_steps) or rec.get("stopped_at") or res.get("one_session_stop"):
        raise SystemExit(1)


def main():
    ap = build_arg_parser()
    args = ap.parse_args()
    validate_cli_args(args)

    if not _is_valid_upstream(UPSTREAM_ROOT):
        profile = _recommended_setup_profile(args)
        py = _py_cmd_hint()
        mode_flag = f"--mode {args.mode}" + (" --lab-ff60p-2f" if getattr(args, "lab_ff60p_2f", False) else "")
        _print_preflight_panel(
            "UPSTREAM USB TRANSPORT REPO (a7cii-open-gate-test) NOT FOUND",
            [
                f"Expected upstream checkout at: {UPSTREAM_ROOT}",
                "Searched: <repo>/a7cii-open-gate-test, <repo>/tools/a7cii-open-gate-test,",
                "          $A7CII_UPSTREAM_DIR, and $A7CII_MOD_ROOT/a7cii-open-gate-{kit-v1,test}.",
            ],
            profile=profile,
            selftest_cmd=f"{py} -B tools/apply_a7cii_suite.py {mode_flag} --selftest",
        )
        raise SystemExit(1)

    # Pre-flight Python runtime dependency check (prevents cryptic ModuleNotFoundError: 'Crypto' / 'usb')
    import importlib.util as _ilu
    import subprocess as _sp
    _has_crypto = bool(_ilu.find_spec("Cryptodome") or _ilu.find_spec("Crypto"))
    _need_usb = bool(args.go)
    _has_usb = (not _need_usb) or bool(_ilu.find_spec("usb"))
    if not (_has_crypto and _has_usb):
        # Auto-detect project or upstream .venv if user ran system python without activating .venv
        _repo = _repo_root()
        _venv_cands = [
            _repo / ".venv" / ("Scripts" if os.name == "nt" else "bin") / ("python.exe" if os.name == "nt" else "python3"),
            _repo / ".venv" / ("Scripts" if os.name == "nt" else "bin") / "python",
            UPSTREAM_ROOT / "windows" / ".venv" / ("Scripts" if os.name == "nt" else "bin") / ("python.exe" if os.name == "nt" else "python3"),
            UPSTREAM_ROOT / ".venv" / ("Scripts" if os.name == "nt" else "bin") / ("python.exe" if os.name == "nt" else "python3"),
        ]
        _cur_py = Path(sys.executable).resolve()
        if not os.environ.get("A7CII_REEXECED_VENV"):
            for _vp in _venv_cands:
                if _vp.is_file() and _vp.resolve() != _cur_py:
                    _chk = _sp.run(
                        [str(_vp), "-B", "-c",
                         "import importlib.util as u, sys; "
                         "ok = bool(u.find_spec('Cryptodome') or u.find_spec('Crypto'))"
                         + (" and bool(u.find_spec('usb'))" if _need_usb else "")
                         + "; sys.exit(0 if ok else 1)"],
                        capture_output=True,
                    )
                    if _chk.returncode == 0:
                        _env = os.environ.copy()
                        _env["A7CII_REEXECED_VENV"] = "1"
                        raise SystemExit(_sp.call([str(_vp), "-B", str(Path(__file__).resolve()), *sys.argv[1:]], env=_env))
        _missing = []
        if not _has_crypto:
            _missing.append("pycryptodomex (provides Cryptodome for Sony Service Mode auth)")
        if not _has_usb:
            _missing.append("pyusb (required for live --go USB communication)")
        py = _py_cmd_hint()
        mode_flag = f"--mode {args.mode}" + (" --lab-ff60p-2f" if getattr(args, "lab_ff60p_2f", False) else "")
        _print_preflight_panel(
            "MISSING PYTHON RUNTIME DEPENDENCIES",
            [
                f"Active Python interpreter: {sys.executable}",
                "Missing package(s): " + "; ".join(_missing),
                f"Install cleanly into local .venv with:  {py} -B tools/setup_workspace.py --install-deps",
                f"Or into current Python with:            {py} -m pip install pycryptodomex pyusb",
            ],
            profile=_recommended_setup_profile(args),
            selftest_cmd=f"{py} -B tools/apply_a7cii_suite.py {mode_flag} --selftest",
        )
        raise SystemExit(1)

    sys.path.insert(0, str(KIT_CT6))
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    os.chdir(str(KIT_CT6.parents[1]))
    import c2_level_run as P
    import open_gate_apply_c2 as OG
    _cig = _install_identity_gate_into_kit(P, OG, service_required=bool(args.go))
    if args.remove_library:
        OG.REMOVE_LIBRARY = args.remove_library.lower()

    for k, sha in CUSTOM_PINS.items():
        P.PINS[k] = sha

    strict_pins = bool(getattr(args, "strict_pins", False)) and not bool(getattr(args, "allow_local_builds", False))

    if getattr(args, "probe_identity", False):
        P.install()
        P.c.use_pmca()
        _cig.install_identity_gate(P.R, P.c)
        if args.selftest or not args.go:
            sim = P.R.make_sim(b"\x00" * 16)
            ident_box: list[dict] = []
            sess_completed = False
            with P.c.Session("identity_probe_sim", write=False, test="CT6") as sess:
                P.R.service_session(
                    sess,
                    sim,
                    lambda cam: ident_box.append(
                        _cig.verify_camera_identity(sess, cam, P.R.read, P.c.StopTest, tag="probe_sim", collect_all=True)
                    ),
                    b"\x00" * 16,
                )
                sess_completed = True
            if not sess_completed or not ident_box or ident_box[0].get("verified") is not True:
                raise SystemExit("FAILED: --probe-identity offline selftest did not complete with verified=True.")
            print("PASS  ILCE-7CM2 Ver. 2.01 5-partition pre-staging identity gate verified offline (0 writes).")
            return
        if not OG.wait_for_drive(first=True):
            raise SystemExit("STOPPED: camera not detected in Mass Storage mode. Nothing was sent.")
        import ct1_stage2_service as _svc
        _cig.install_identity_gate(P.R, P.c, _svc, service_required=True)
        ident_live: list[dict] = []
        sess_completed = False
        with P.c.Session("identity_probe_ro", test="CT6") as sess:
            inner = _svc.connect(sess)
            P.R.service_session(
                sess,
                inner,
                lambda cam: ident_live.append(
                    _cig.verify_camera_identity(sess, cam, P.R.read, P.c.StopTest, tag="probe_live", collect_all=True)
                ),
                b"\x00" * 16,
            )
            sess_completed = True
        if not sess_completed or not ident_live or ident_live[0].get("verified") is not True:
            raise SystemExit("FAILED: --probe-identity live check did not complete with verified=True.")
        return

    if getattr(args, "probe_build_diff", False):
        P.install()
        P.c.use_pmca()
        _cig.install_identity_gate(P.R, P.c)
        unpacked_dir = getattr(args, "unpacked_dir", None)
        if args.selftest or not args.go:
            ref_lm, ref_af = _cig.load_verified_reference_binaries(unpacked_dir=unpacked_dir)
            sim_files = {
                b"../../usr/lib/libmpr.so": ref_lm,
                b"../../usr/lib/appFw.so": ref_af,
            }
            sim = P.R.make_sim(b"\x00" * 16, files=sim_files)
            report_box: list[dict] = []
            def _run_sim_diff(cam):
                report_box.append(
                    _cig.probe_build_diff(
                        sess, cam, P.R.read, P.c.StopTest,
                        ref_binaries=(ref_lm, ref_af),
                        tag="build_diff_sim",
                    )
                )
            sess_completed = False
            with P.c.Session("build_diff_sim", write=False, test="CT6") as sess:
                P.R.service_session(sess, sim, _run_sim_diff, b"\x00" * 16)
                sess_completed = True
            if not sess_completed or not report_box or report_box[0].get("verdict") != _cig.VERDICT_FULL_SUITE_CANDIDATE:
                raise SystemExit("FAILED: --probe-build-diff offline selftest did not reach FULL_SUITE_CANDIDATE.")
            print("PASS  --probe-build-diff offline selftest verified (0 writes, 0 disk dumps, 0 PII, 0 Sony bytes).")
            return
        # Live --go: verify local reference binaries FIRST before touching USB!
        ref_lm, ref_af = _cig.load_verified_reference_binaries(unpacked_dir=unpacked_dir)
        if not OG.wait_for_drive(first=True):
            raise SystemExit("STOPPED: camera not detected in Mass Storage mode. Nothing was sent.")
        import ct1_stage2_service as _svc
        _cig.install_identity_gate(P.R, P.c, _svc, service_required=True)
        live_report_box: list[dict] = []
        sess_completed = False
        with P.c.Session("build_diff_probe_ro", test="CT6") as sess:
            inner = _svc.connect(sess)
            P.R.service_session(
                sess,
                inner,
                lambda cam: live_report_box.append(
                    _cig.probe_build_diff(
                        sess, cam, P.R.read, P.c.StopTest,
                        ref_binaries=(ref_lm, ref_af),
                        tag="build_diff_live",
                    )
                ),
                b"\x00" * 16,
            )
            sess_completed = True
        if not sess_completed or not live_report_box:
            raise SystemExit("FAILED: --probe-build-diff live session did not complete cleanly.")
        return

    if getattr(args, "heal_bkid", False):
        ensure_custom_copied([(16, "heal_bkid_c2_v1")], args=args)
        heal_sha = CUSTOM_PINS[(16, "heal_bkid_c2_v1")]
        heal_steps = _apply_local_pin_overrides(
            [(16, "heal_bkid_c2_v1", heal_sha, "level1617",
              "Wave 45 Standalone BKID RAM Mirror Sanitizer (0x01A53494..97 -> 00, 0x01AC56D6..D7 -> 100,166)")],
            P.PINS,
            strict_pins,
            args,
        )
        heal_sha = heal_steps[0][2]
        P.PINS[(16, "heal_bkid_c2_v1")] = heal_sha
        if args.remove_library and hasattr(P, "EXTRA_LIBS"):
            P.EXTRA_LIBS[args.remove_library.lower()] = "user-specified --remove-library"
        P.install()
        _cig.install_identity_gate(P.R, P.c, service_required=bool(args.go))
        print("=" * 78)
        print("WAVE 45 STANDALONE BKID RAM MIRROR SANITIZER (--heal-bkid, 0 NAND, 0 Backup_write)")
        print("  Restores pre-v45.0 dirty 0x01A53494..97 (-> 00 00 00 00) and 0x01AC56D6..D7 (-> 100, 166).")
        print("  After completion, unplug USB and perform one clean Power-OFF cycle so stock defaults persist.")
        print("=" * 78)
        if not args.go and not args.selftest:
            print(f"Dry verification complete: L16 heal_bkid_c2_v1 [{heal_sha[:12]}...]. Pass --go to run on live camera.")
            return
        argv = ["c2_level_run.py"]
        if args.go:
            clear = args.clear_result or OG.last_result_sha()
            argv += ["--go", "--firmware-shown", P.FIRMWARE, "--library-sha256", heal_sha]
            if clear:
                print(f"Passing --clear-result {clear[:16]}...")
                argv += ["--clear-result", clear.lower()]
        else:
            argv += ["--selftest"]
        argv += ["--level", "16", "--design", "heal_bkid_c2_v1"]
        sys.argv = argv
        P.R.main()
        return

    if args.telemetry:
        if args.telemetry == "all":
            family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
            t_steps = build_telemetry_plan(family)
            ensure_custom_copied([(lv, d) for lv, d, *_ in t_steps], args=args)
            t_steps = _apply_local_pin_overrides(t_steps, P.PINS, strict_pins, args)
            for lv, d, sha, *_ in t_steps:
                CUSTOM_PINS[(lv, d)] = sha
            _run_telemetry_all(args, P, OG)
            return
        ensure_custom_copied([(36, args.telemetry)], args=args)
        tele_sha = CUSTOM_PINS[(36, args.telemetry)]
        tele_steps = _apply_local_pin_overrides(
            [(36, args.telemetry, tele_sha, "level3638", "telemetry")],
            P.PINS,
            strict_pins,
            args,
        )
        tele_sha = tele_steps[0][2]
        P.PINS[(36, args.telemetry)] = tele_sha
        # Wire --remove-library BEFORE P.install() so leftover removal works in single-design telemetry
        if args.remove_library and hasattr(P, "EXTRA_LIBS"):
            P.EXTRA_LIBS[args.remove_library.lower()] = "user-specified --remove-library"
        # Level 36 = read-only check of one applied Level 37 block (verdict + dw[] telemetry); writes nothing to camera RAM.
        P.install()
        _cig.install_identity_gate(P.R, P.c, service_required=bool(args.go))
        argv = ["c2_level_run.py"]
        if args.go:
            clear = args.clear_result or OG.last_result_sha()
            argv += ["--go", "--firmware-shown", P.FIRMWARE, "--library-sha256", tele_sha]
            if clear:
                print(f"Passing --clear-result {clear[:16]}...")
                argv += ["--clear-result", clear.lower()]
        else:
            argv += ["--selftest"] if args.selftest else ["--dry-run"]
        argv += ["--level", "36", "--design", args.telemetry]
        print(f"Level 36 read-only telemetry: {args.telemetry} [{tele_sha[:12]}...]")
        before_dirs = _snapshot_ct6_dirs(Path(OG.PRIVATE)) if args.go else set()
        sys.argv = argv
        P.R.main()
        if args.go:
            sess_dir = _newest_ct6_session_dir(Path(OG.PRIVATE), after_names=before_dirs)
            ok_m, msg_m = _verify_single_ct6_manifest(sess_dir, require_result=True)
            raw_path = _newest_ct6_result_file(Path(OG.PRIVATE), after_names=before_dirs)
            if raw_path is not None:
                print(f"\n--- Extracted Telemetry ({args.telemetry}) ---")
                for ln in extract_telemetry_lines(raw_path.read_text(encoding="utf8", errors="replace")):
                    print("  " + ln)
            if not ok_m or raw_path is None:
                raise SystemExit(f"FAILED: single telemetry run did not complete cleanly ({msg_m}).")
        return

    is_putback_last = bool(getattr(args, "putback_last", False))
    is_putback = bool(getattr(args, "putback", False)) or is_putback_last
    family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
    plan_mode = args.mode
    applied_session_matched = False

    if is_putback_last:
        saved = _load_last_applied_suite(OG)
        if not saved:
            raise SystemExit(
                f"STOPPED: --putback-last requested, but no valid saved session was found at {_last_applied_suite_path(OG)}. "
                "Pass explicit --putback flags matching your applied suite (or pull the NP-FZ100 battery for 10s)."
            )
        plan_mode = saved["mode"]
        family = saved["family"]
        apply_steps = [
            (lv, des, CUSTOM_PINS.get((lv, des)) or P.PINS.get((lv, des), ""), _PUTBACK_FACTS_MAP.get(lv, "level1920"), des)
            for lv, des, _saved_sha in saved["steps"]
        ]
        resolved_apply = _apply_local_pin_overrides(apply_steps, dict(P.PINS), strict_pins, args)
        applied_session_matched = _match_last_applied_suite(saved, plan_mode, family, resolved_apply)
        if not applied_session_matched:
            print("!" * 78)
            if saved.get("in_progress"):
                print(
                    "[PUT-BACK IN-PROGRESS APPLY WARNING] Saved last_applied_suite.json is from an interrupted/partial "
                    "apply session — recovery will remain UNVERIFIED unless a clean full apply completed."
                )
            else:
                print(
                    "[PUT-BACK PIN MISMATCH WARNING] Saved last_applied_suite.json SHA-256 pins do not match "
                    "current resolved apply pins — recovery will remain UNVERIFIED unless pins match."
                )
            print("!" * 78)
            if args.go and not getattr(args, "force_mismatch", False):
                raise SystemExit(
                    "STOPPED: --putback-last manifest is partial/in-progress or its SHA-256 pins do not match "
                    "current resolved apply pins (refusing before opening USB). Pass --force-mismatch to proceed "
                    "best-effort (recovery will stay UNVERIFIED), or pull the NP-FZ100 battery for 10-15s. Nothing was sent."
                )
        steps = build_putback_plan(apply_steps, P.PINS)
    else:
        apply_steps = build_plan(args, OG)
        if is_putback:
            saved = _load_last_applied_suite(OG)
            if saved:
                resolved_apply = _apply_local_pin_overrides(apply_steps, dict(P.PINS), strict_pins, args)
                if _match_last_applied_suite(saved, plan_mode, family, resolved_apply):
                    applied_session_matched = True
                else:
                    saved_pairs = [(lv, des) for lv, des, _s in saved["steps"]]
                    cur_pairs = [(int(lv), str(des)) for lv, des, *_ in resolved_apply]
                    saved_set = {des for _, des in saved_pairs}
                    cur_set = {des for _, des in cur_pairs}
                    missing_from_pb = sorted(saved_set - cur_set)
                    extra_in_pb = sorted(cur_set - saved_set)
                    print("!" * 78)
                    print(
                        f"[PUT-BACK FLAG/PIN MISMATCH WARNING] Last applied session was "
                        f"mode={saved.get('mode', '?')} ({saved.get('family', '?')}, {len(saved_pairs)} steps), "
                        f"but current --putback flags plan mode={plan_mode} ({family}, {len(cur_pairs)} steps) or pins differ!"
                    )
                    if missing_from_pb:
                        print(f"  Applied earlier but NOT in current --putback ({len(missing_from_pb)}): {', '.join(missing_from_pb[:8])}" + (" ..." if len(missing_from_pb) > 8 else ""))
                    if extra_in_pb:
                        print(f"  In current --putback but NOT in last applied ({len(extra_in_pb)}): {', '.join(extra_in_pb[:8])}" + (" ..." if len(extra_in_pb) > 8 else ""))
                    print("  Tip: pass the exact flags used to apply, or run --putback-last --go to match the last applied session.")
                    print("!" * 78)
                    if args.go and not getattr(args, "force_mismatch", False):
                        raise SystemExit(
                            "STOPPED: explicit --putback flags/pins do not match saved last_applied_suite.json "
                            "(refusing before opening USB). Use --putback-last --go, pass the exact flags used to apply, "
                            "or pass --force-mismatch to proceed best-effort (recovery will stay UNVERIFIED). Nothing was sent."
                        )
            steps = build_putback_plan(apply_steps, P.PINS)
        else:
            steps = apply_steps

    ensure_custom_copied([(lv, d) for lv, d, *_ in steps], args=args)
    if not is_putback and not getattr(args, "legacy_step_by_step", False):
        ensure_custom_copied([(37, "super_loader_c2_v1")], args=args)
    steps = _apply_local_pin_overrides(steps, P.PINS, strict_pins, args)
    OG.check_libraries(steps)
    if is_putback:
        print("=" * 78)
        print("SAFE BEST-EFFORT REVERSE PUT-BACK MODE (L38 -> L20 -> L17 -> L14 -> L6, 0 NAND/NVRAM)")
        print("Pre-flight: set STILLS mode, Open Gate=4K 3:2, FF 4K 60p=Off, De-Squeeze=Off, Film Roll=Stock,")
        print("            Recipes/XPAN/Guides/Stills FX=Off (or pull battery 10-15s instead).")
        print("=" * 78)
    else:
        banner = lab_rd_banner(args)
        if banner:
            print("=" * 78)
            print(banner)
            print("=" * 78)
        checklist = lab_preflight_checklist(args, family)
        if checklist:
            print(checklist)
    plan_tag = "Put-Back Plan" if is_putback else "Plan"
    print(f"{plan_tag} ({plan_mode}, {family}): {len(steps)} steps in ONE USB session:")
    for i, (lv, design, sha, _, what) in enumerate(steps, 1):
        print(f"  Step {i:2d}: L{lv} {design:24s} [{sha[:12]}...] - {what}")

    if args.selftest:
        c, R, osn = OG.one_session_modules()
        if is_putback:
            all_keys = tuple(design for _, design, *_ in steps)
            ad = osn.DesignAdapter(R, c, soft=all_keys, name=f"putback_{plan_mode}_{len(steps)}steps")
        else:
            ad = osn.DesignAdapter(R, c, name=f"suite_{plan_mode}_{len(steps)}steps")
        libs = osn.libraries(steps, ad)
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
            raise SystemExit("SELFTEST FAILED")
        print(f"ALL {len(steps)} STEPS PASSED ONE-SESSION SELFTEST (no USB touched).")
        return

    if not args.go:
        print("\nDry verification complete. Pass --go to send to live camera (or --selftest to simulate).")
        return

    clear = args.clear_result or OG.last_result_sha()
    if clear:
        print(f"Passing first_clear={clear[:16]}...")
    def _try_reset_stale_msc() -> bool:
        """Reset a single wedged Sony ILCE-7CM2 MSC endpoint (054C:0E8A); refuse if != 1 Sony USB device."""
        try:
            import struct as _st
            import time as _tm
            import usb.core as _uc
            import usb.util as _uu
        except Exception:
            return False
        sony_devs = list(_uc.find(find_all=True, idVendor=0x054C) or ())
        if len(sony_devs) != 1 or getattr(sony_devs[0], "idProduct", None) != 0x0E8A:
            return False
        dev = sony_devs[0]
        print("[USB AUTO-HEAL] Stale Mass Storage endpoint detected on single 054C:0E8A — issuing clean USB port reset...")
        try:
            dev.reset()
        except Exception:
            pass
        try:
            _uu.dispose_resources(dev)
        except Exception:
            pass
        deadline = _tm.monotonic() + 8.0
        while _tm.monotonic() < deadline:
            _tm.sleep(0.5)
            re_devs = list(_uc.find(find_all=True, idVendor=0x054C) or ())
            if len(re_devs) != 1 or getattr(re_devs[0], "idProduct", None) != 0x0E8A:
                continue
            d2 = re_devs[0]
            try:
                intf = d2.get_active_configuration()[(0, 0)]
                ep_o = _uu.find_descriptor(intf, custom_match=lambda e: _uu.endpoint_direction(e.bEndpointAddress) == _uu.ENDPOINT_OUT)
                ep_i = _uu.find_descriptor(intf, custom_match=lambda e: _uu.endpoint_direction(e.bEndpointAddress) == _uu.ENDPOINT_IN)
                cbw = _st.pack("<4sIIBBB", b"USBC", 1, 36, 0x80, 0, 6) + b"\x12\x00\x00\x00\x24\x00" + b"\x00" * 10
                d2.write(ep_o.bEndpointAddress, cbw, timeout=1500)
                d2.read(ep_i.bEndpointAddress, 36, timeout=1500)
                csw = d2.read(ep_i.bEndpointAddress, 13, timeout=1500).tobytes()
                _uu.dispose_resources(d2)
                if len(csw) == 13 and csw[:4] == b"USBS" and csw[12] == 0:
                    print("[USB AUTO-HEAL] 054C:0E8A re-enumerated and passed SCSI INQUIRY — retrying session!")
                    return True
            except Exception:
                try:
                    _uu.dispose_resources(d2)
                except Exception:
                    pass
        return False

    recovery_nonce = _resolve_recovery_nonce(args)
    expected_manifest_sha = _manifest_sha256(OG) if (is_putback and applied_session_matched) else None
    pb_done = 0
    pb_refused: list[tuple[int, str, str]] = []
    pb_recovery: dict = {"status": "unverified", "verified": False, "reason": "not run"}
    step1_started = [False]
    in_live_service_session = [False]
    apply_step_counter = [0]
    _c_track, _R_track, _osn_track = OG.one_session_modules()
    _orig_track_body_run = getattr(_R_track, "body_run", None)
    _orig_track_service_session = getattr(_R_track, "service_session", None)

    def _tracked_service_session(*s_args, **s_kwargs):
        _sim_cls = getattr(_R_track, "SimDriver", type(None))
        _is_live = (
            len(s_args) >= 2
            and not isinstance(s_args[1], _sim_cls)
            and getattr(s_args[0], "write", True) is not False
            and getattr(s_args[0], "stage", "") != "simulated"
        )
        if _is_live:
            in_live_service_session[0] = True
        try:
            return _orig_track_service_session(*s_args, **s_kwargs)
        finally:
            if _is_live:
                in_live_service_session[0] = False

    def _tracked_body_run(*b_args, **b_kwargs):
        if in_live_service_session[0]:
            step1_started[0] = True
            if not is_putback:
                apply_step_counter[0] += 1
                k = min(apply_step_counter[0], len(steps))
                # C-2: invalidate any stale prior manifest BEFORE Step 1 writes RAM, tracking exact started steps
                if k >= 1:
                    _save_last_applied_suite(OG, plan_mode, family, steps[:k], in_progress=True)
        out = _orig_track_body_run(*b_args, **b_kwargs)
        if in_live_service_session[0] and not is_putback and b_args:
            # C-4: fail immediately if /tmp/jiritsu/libJit.so was NOT confirmed deleted after a live apply step!
            ss_obj = b_args[0]
            ct6_res = (getattr(ss_obj, "results", None) or {}).get("ct6") or {}
            if ct6_res.get("library_on_camera_after") is not False:
                raise _c_track.StopTest(
                    f"RESIDUE STOP: /tmp/jiritsu/libJit.so was not confirmed removed after apply step {apply_step_counter[0]} "
                    f"(library_on_camera_after={ct6_res.get('library_on_camera_after')!r})"
                )
        return out

    for _attempt in range(2):
        step1_started[0] = False
        in_live_service_session[0] = False
        apply_step_counter[0] = 0
        if callable(_orig_track_service_session):
            _R_track.service_session = _tracked_service_session
        if callable(_orig_track_body_run):
            _R_track.body_run = _tracked_body_run
        try:
            if is_putback:
                pb_done, pb_refused, pb_recovery = _run_putback_one_session(
                    steps, P.FIRMWARE, family, clear, OG, P,
                    applied_session_matched=applied_session_matched,
                    strict_pins=strict_pins,
                    args=args,
                )
            else:
                import super_session as _ss
                super_res = _ss.run_super_session(
                    steps,
                    P.FIRMWARE,
                    family,
                    clear,
                    OG=OG,
                    P=P,
                    legacy_step_by_step=bool(getattr(args, "legacy_step_by_step", False)),
                    dry_run=False,
                    live=True,
                    on_before_batch_stage=lambda: (
                        step1_started.__setitem__(0, True),
                        _save_last_applied_suite(OG, plan_mode, family, steps, in_progress=True),
                    ),
                )
                if not getattr(args, "legacy_step_by_step", False):
                    _s_rec = (super_res or {}).get("one_session") or {}
                    _s_done = int(_s_rec.get("done", 0)) + len(_s_rec.get("soft_refused") or ())
                    if (super_res or {}).get("one_session_stop") or _s_done != len(steps):
                        print(f"[STOP] Super-session did not complete all {len(steps)} steps (done={_s_done}).")
                        raise SystemExit(1)
            break
        except Exception as exc:
            exc_name = type(exc).__name__
            exc_msg = str(exc)
            is_usb = _is_usb_handshake_exception(exc)
            if _should_retry_usb_handshake(exc, _attempt, step1_started[0]) and _try_reset_stale_msc():
                continue
            if is_usb:
                print("\n" + "!" * 78)
                print(f"[USB HANDSHAKE ERROR] {exc_name}: {exc_msg or 'camera MSC endpoint did not respond'}")
                print("  If this happened before Step 1, ZERO bytes were written to camera RAM.")
                print("  On Windows libusb-win32, this happens when Mass Storage (054C:0E8A) is stale,")
                print("  the camera auto-slept / has no active Mass Storage screen, or an older session is in RAM.")
                print("  Quick recovery (15 seconds, 0% brick risk):")
                print("    1. Unplug the USB-C cable.")
                print("    2. Power camera OFF and pull the NP-FZ100 battery for 10 seconds (clean stock RAM).")
                print("    3. Confirm an SD card is seated, reinsert battery, and Power ON in STILLS mode.")
                print("    4. Plug USB-C back in, select 'Mass Storage (MSC)' on the camera LCD, wait 2 s, and re-run.")
                print("!" * 78)
                raise SystemExit(2)
            raise
        finally:
            if callable(_orig_track_body_run):
                _R_track.body_run = _orig_track_body_run
            if callable(_orig_track_service_session):
                _R_track.service_session = _orig_track_service_session
    print("\n" + "=" * 78)
    if is_putback:
        rc = _finalize_putback_decision(
            OG,
            steps,
            pb_done,
            pb_refused,
            pb_recovery,
            _cig,
            expected_manifest_sha=expected_manifest_sha,
            recovery_nonce=recovery_nonce,
        )
        print("=" * 78)
        if rc != 0:
            raise SystemExit(rc)
        return
    else:
        _save_last_applied_suite(OG, plan_mode, family, steps, in_progress=False)
        print(f"ALL {len(steps)} STEPS APPLIED CLEANLY IN ONE USB SESSION!")
        if not getattr(args, "no_proxy_autogate", False):
            print("[OK] Smart Proxy Auto-Gate + ExcMgr Resume Guard ACTIVE: Proxy is auto-muted on 100p/120p/240p/FF60p/Lab 2CORE while 24p/25p play57proxy stays ON.")
        elif getattr(args, "lab_scope120p", False):
            fps_sel = "100p 100M (PAL)" if family == "PAL" else "120p 100M (NTSC)"
            print(f"[!] PRE-FLIGHT REMINDER (--no-proxy-autogate): Confirm Movie -> Proxy Recording = OFF before selecting XAVC S HD -> {fps_sel}.")
        elif getattr(args, "lab_allfps", False):
            print("[!] PRE-FLIGHT REMINDER (--no-proxy-autogate): Confirm Movie -> Proxy Recording = OFF before recording Unified All-FPS 3:2 Open Gate (50/60p or 100/120p).")
        elif getattr(args, "lab_sq240p", False):
            print("[!] PRE-FLIGHT REMINDER (--no-proxy-autogate): Confirm Movie -> Proxy Recording = OFF before selecting XAVC S HD 120p/100p or S&Q 120/100fps (239.76p 10x / 200p 8x).")
    print("=" * 78)


if __name__ == "__main__":
    main()
