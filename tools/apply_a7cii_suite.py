"""All-in-one RAM-only launcher for Sony a7C II (ILCE-7CM2, Ver. 2.01) — Wave 32 (`v32.0`) "HW CINEMA CONTROL + 240p/200p V-ROI S&Q + 95.5%-FF 120p + RAW STACK v3 NEON + VERTICAL DISPLAY" Flagship Suite.

Applies in ONE single USB session (no unplugging between steps; default --mode multi, 58 steps; Flagship --mode multi --lab-ff60p-2f / --pal, 59 steps; Full Flagship + --imola-master --bt-mic, 62 steps; Unified All-FPS OG --mode menus-only --lab-allfps, 53 steps; 6K 30p CinemaScope --mode menus-only --lab-6k30p-scope, 54 steps; True 240p/200p S&Q --mode menus-only --lab-sq240p, 52 steps):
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
USB re-apply / Put-Back prerequisite: in Stills mode set Open Gate = 4K 3:2, De-Squeeze = Off, Film Roll = Stock Sony,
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
    (16, "outsz2560_safe_pal_c2_v3"):  "cc46be3326df5932aecdb60a7f0acab748a83c1f4db2c7be2ddd64597544477f",
    (17, "outsz2560_safe_pal_c2_v3"):  "6e6efcfb4d2f2917ab447ae86c8bd6d1cc6ac3ad6e65dfccfd98ec3385d970af",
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
    (19, "play_cinema_compat_c2_v1"):  "d1e1e94c0febb67bf731b753910faaccd968403d0f6c19f94b503fbeb6c39a8d",
    (20, "play_cinema_compat_c2_v1"):  "673562e380f9efc5799892e32782147ecb752e4286cd81a9c93dfc103a445f64",
    # Wave 19b: Hardened Read-Only Screen Grabber L31 (VM_IO direct_vmio fallback + exact CT6 trailer + USB sysmode=4 PRC probe)
    (31, "screen_grab_c2_v1"):         "a8e3a9918270a0b6f4bc28c53e4f0260f0cab4d37e4aa41ba90900de848d5c1e",
    # Wave 14.1 (#278): Cave 2 0x09be00..0x09c090 cross-codec open_fmt/reopen_flag/reopen_open_pending (+0x459f28) + Hook #23 RecvCallbackDecOpenComplete (0x103740) + state-8 INTERNAL_PAUSE EOF reopen fix + 0x10c9a8 720p 24.00p sp=0x34->0x11 fix + zero-wedge No-Proxy recovery
    (19, "play57proxy_c2_v2"):         "5b869e7676550cdc01a218e5c966612c4778f453bd3ca33966effc278631c8b6",
    (20, "play57proxy_c2_v2"):         "7187eb7d09424d5152b9ef1d4574c9405b79ec6a14dd2d384b4ac091eeca17c3",
    (16, "og57cp_safe_c2_v2"):           "e64ff3f1325fbdd77632afbf28ea7e72442956d54af56563b4f7f4252f5cf0cd",
    (17, "og57cp_safe_c2_v2"):           "fd1f7ff86c76f70acfd0404d885dc2a76aaecd32312dd67b4e3f307973c8fdbd",
    (16, "og57cp_safe_pal_c2_v2"):       "8381bf76132bd5f6aeec841157061d0f4b803301ade6fb45a6ef695bc8cc7b0a",
    (17, "og57cp_safe_pal_c2_v2"):       "19a5267b25c0c0fe02d89a3a2a795cce79d65cc465f83149d39473529700e264",
    (16, "ogan69cp_safe_c2_v2"):         "59957b33a893eaa13fa325bd9a9aad5ee613a47c4ee6bcfb12b7a0dd02f39c68",
    (17, "ogan69cp_safe_c2_v2"):         "bd9c04175d73d67087088270ab08c79458c3f799b9cd95526d0eb305036d292a",
    (16, "ogan69cp_safe_pal_c2_v2"):     "6b9061433fb975d2354ef0e200d1e31dca0bdfe580a5956e435e13cd52951973",
    (17, "ogan69cp_safe_pal_c2_v2"):     "928b431320cb28b7f781e527a8ff7a417b04732c001c1825ee618e6bce6c4aca",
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
    (16, "cineei_cp_c2_v1"):             "db4d711dea4993749640810919b2c83245e12bd63a07e54e8c7e3bfa38b2fc2c",
    (17, "cineei_cp_c2_v1"):             "73ea607c10ca15700fbd4058830737d0c0fd8bd2a20c6b733a9ed2708fdbb6e8",
    # Wave 25 Track D [P3-01]: Cine EI v4 (preserves full Focus Peaking at clean Low Base ISO 800 / ei_idx <= 7u)
    (19, "cineei_ui_c2_v4"):             "cd86c83e720c39ef841d0e6ea1ae7e530681bdf002d7965ea97be19a70c89a55",
    (20, "cineei_ui_c2_v4"):             "f3f3ee420c548bfe65afe609ac3b5fd4dff16557d253e22b029e40f49f44c648",
    (19, "main_control_c2_v2"):          "2aaf179f82b94b40b8be1e3cf2a34c9155f398d9935e4b7b90035b8891516f87",
    (20, "main_control_c2_v2"):          "0b068f4937a1999cb086607a8744edf91f1611be1f5bd0b4464d05a79a7123dc",
    (19, "sleeper_pack_c2_v1"):          "500a35329a5ebf1383f766be5b4034eace76888bbdfb968b772de9b86e05e431",
    (20, "sleeper_pack_c2_v1"):          "b64dd45e7742755dfbce4ed24ac24f7ea1200c00fb19814fe0cfe360381cde50",
    (19, "battery_ui_c2_v1"):            "48294d631396f4dab09ca90656a3d9f79ee0af9d38390eb08bf0cca32b333f12",
    (20, "battery_ui_c2_v1"):            "75dc39f4a7588f609ea6232c6c3b0978c6dce8ef3eafd1ba35aec0ab6b864f42",
    (19, "big6_pro_c2_v1"):              "eeaa846acf5f19110ac64f2425508122ac6962d18cdf4fe56f5c7c28d58c4e6e",
    (20, "big6_pro_c2_v1"):              "2b927d0796d15514d53caa98084f50e359adefab43af2fc10579f102a82ebc59",
    (19, "cinema_pro_pack_c2_v1"):       "2681bc251d1de7d406d7aeaec902fb6cad332a5ddc0d940f4550b529fc2a77e1",
    (20, "cinema_pro_pack_c2_v1"):       "d22c2c718d8e20c2216ed64416239b0af878aff80ba23f523850cfa2b96fd403",
    (19, "frontier_cinema_c2_v1"):       "4a379859649308bd0e0786d1714dd5e56b51c96f18fb96f482982a114b8a8ac4",
    (20, "frontier_cinema_c2_v1"):       "36f0651f0276da7393c2b0e7654739880f3a48cb9b635d0eb732f6fc56c1f51d",
    # Wave 29 Zero-Leak (#585): 13-Mode Cinema Scopes OSD (dead-owner 0x5AB4B08 rows, 0 File Format leaks, Auto-ETTR + EL Zone + Astro Red + EVF margin_b=80)
    (36, "scope_osd_c2_v1"):             "512b056624e5878664e0835e9151ee0cf45abb51b396fef532e85d6e05e820f2",
    (37, "scope_osd_c2_v1"):             "4748dce6a8e618b6eb62a68ab54152d6a3690fb98ab8494a581f33b484be0b0b",
    (38, "scope_osd_c2_v1"):             "7578e00f06676d7ad3d26286f4ff8ca961d3e59aa95eed4762aeccb4bd264a75",
    # Wave 15.2 (#320): Master 23-Grid Composition Atlas, Dual-Aspect Cinema Frame Guides & NEON Matte (Leaf 3 0x166/0x05a86b50: 23 native exclusive rows 1188..1210, 0x02160094/95 CK)
    (36, "frame_guides_c2_v1"):          "4dcac60dbb5cb1173bfa97f7a879adcc0b8f7aac33028342f3542d25d6897d78",
    (37, "frame_guides_c2_v1"):          "57c8cd1d8dcbbd45bdd412e3bc73db5f885d0006703f4293691f171068f666fd",
    (38, "frame_guides_c2_v1"):          "fb01ca9b29eebbf4c6e0863560bbdfb27070c017306c4b34a9fceb7a872ba5fa",
    (19, "bitrate_4k_pro_c2_v1"):        "5669937106df0325c4ed9c36f779a282950dd0f1deca4adf5d2b615c2433724b",
    (20, "bitrate_4k_pro_c2_v1"):        "24380801addf748ee27d35931e0e363b97304cd560fca6c36ba90bdbbb4c3a4e",
    # Wave 12 Track 3 (#233): 6-Mode Live Open Gate + mode-independent 5.7K/6.9K MP4 parser + 0 runtime .text Line B writes
    (16, "og_multi_cp_c2_v1"):           "7ea18a063b24f4c85608b03e5814ba95992aceb8e062491f4a41d0b1484d24e9",
    (17, "og_multi_cp_c2_v1"):           "bb785356aff868dc9ad3252ed4c2f397a7ddd3526c50e16d7f22b8aebad9d3cc",
    (16, "og_multi_cp_pal_c2_v1"):       "dfd84749c8c96adb9c0292d9f9f01ee4407bcf4ddfc93eaf1fb9cd5e13f4a269",
    (17, "og_multi_cp_pal_c2_v1"):       "23fd4ab36d4084f86cd34a5980520782da6a00b177de9318e8b7f8ff8482bc8d",
    (19, "og_multi_file_c2_v1"):         "de149a1e2ef9eb697cc75a117b8840f0bd83d2b2be48785839f41b74fe4adf48",
    (20, "og_multi_file_c2_v1"):         "925493df4ed83c226e833134b750aa2f732f88206a389531fd0309935965650e",
    (19, "og_multi_file_pal_c2_v1"):     "a45ecdf9b9cc48e6ccdc9bf0e160f589eb222bcb9859aeb97b872fd659c14c57",
    (20, "og_multi_file_pal_c2_v1"):     "d9c7e6ca0facd847e2bad42c6db7fee756594c9ebbf712af80a9f6378a76280f",
    # Wave 25 Track D [AP-UVC]: Live 6-Mode Open Gate Switcher + UVC 16:9 safe guard (usb_streaming_mode 0x7eddbb8) + WBI CP-reload self-heal
    (36, "og_menu_c2_v1"):               "5ae6be396d6860e86189e150253873ad53de5f44b475e6bcd3a34b72d5cd07dd",
    (37, "og_menu_c2_v1"):               "15a655c5e77d1902b7a50a36b0692b9515e19bf234b9636b8acba850944d7da6",
    (38, "og_menu_c2_v1"):               "c7c7278d9744bd65b3f75dffca9dcfde2e5a02f555c376ff2f06851b9f99870e",
    (36, "og_menu_pal_c2_v1"):           "d7b0a7d2d631da8e8b8fe62ed6de77d6ba6a1f6e59f8ed229ebcdeacec1571e8",
    (37, "og_menu_pal_c2_v1"):           "9ebeaa00025e03d7fc5214ad484dd00fe5a3a2df065a20b8e03775ac263f210f",
    (38, "og_menu_pal_c2_v1"):           "94299e2df75fd95f54e2e8a3ce3813be57fd238d27f7a8ec83baee1e83588472",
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
    (36, "film_rolls_c2_v1"):            "277381cdc8e74b5370ea0de09e9223e5f601244869ebeab9e0fe5996919b256c",
    (37, "film_rolls_c2_v1"):            "fb343a2acb72a5c2d6f87df754be05871b841d3547200961219c98a7764ef2ac",
    (38, "film_rolls_c2_v1"):            "a7a99f26be48ef5fb7f047658ada6598ce60fdd2d923a8e2501cb923535f6a3e",
    # Wave 30: XPAN CP (untouched!) + HUD Polish / Proxy-OFF warning / HYP+ETTR+[AF LIM] telemetry / Slate + Astro + Live-FX + Continuity Ghost & Spot IRE peer hook
    (16, "xpan_cp_c2_v1"):               "37cdd18c743b9ff37fcdb590728a04d8839c0c884ad648c6b8d23ec598032411",
    (17, "xpan_cp_c2_v1"):               "246ce347228a74ff942b52078e88a64bb1ecf883a21418bae9e6bb77436fc4c9",
    (36, "xpan_stills_c2_v1"):           "4e142fa01fbeef41868d99a31ac3c4d1ca0979592198176d4fd1b9d7aa927654",
    (37, "xpan_stills_c2_v1"):           "4b2bac47b336866b70bf96e12fc4ce0bdfe1036a58a596a105f6fb59b0525e6d",
    (38, "xpan_stills_c2_v1"):           "e3d92ee1adb71591dde86f9183372346faaec623f282b76e8f0698115480da33",
    # Wave 21: RAM-only CP Wake-Heal after Suspend-to-RAM. Regional pools target
    # NTSC multi + Gate 2F and PAL default multi + Gate 1 base respectively.
    (36, "cp_wake_heal_c2_v1"):           "7c8ab7bc3ac8c84e2ef20b58cd46470596614b7546fdfbda4f3d5a51d58c18a0",
    (37, "cp_wake_heal_c2_v1"):           "2425cdb228630a0b0b000492570f9bccb67806b8e3cafbc4e3ee312cd3aba29a",
    (38, "cp_wake_heal_c2_v1"):           "959c58d3a5bbb8bc68bcea98fb247074aec9ed20a7b66982415a05e024e93034",
    (36, "cp_wake_heal_pal_c2_v1"):       "19cce7b4b273492f28d74f6f6b5359f114cf0182e63c2c9ab12d62baacc482ea",
    (37, "cp_wake_heal_pal_c2_v1"):       "fd454db560e8ce5609fda36f5bae3789efc92dca85c1af78eecb6e53e791f273",
    (38, "cp_wake_heal_pal_c2_v1"):       "740de7100a0944e685606a0c8e7d97acea4edd5ff4ce980ed586e724e51d160b",
    # Wave 25 Track D [P2-03]: 11-Row Accelerated Stills Film FX (250ms burst lock retry + deferred disarm_pending 0-leak drain + UXMB toasts + Grain 0..9 + /DCIM/101CLEAN/)
    (36, "stills_fx_c2_v1"):             "3b6870e8662bebd1f21e64808101bbe1d1a38f13ca84390d67db2217ed784a1e",
    (37, "stills_fx_c2_v1"):             "4c05093f7b804fea9d9ab3b059e8d06bed7267b731e7b5b5608c272bba23b248",
    (38, "stills_fx_c2_v1"):             "d70425bb6342dd5b979b82059e19114013e7946f8292ff8cfc87afee6621b8cc",
    # Wave 32: 2-Group Unified Cinema Lab Hub (Tab0 G01 "Cinema Lab: Video" gid=63 15 items incl. Session Snapshot + Cinema HW Control + Tab0 G02 "Cinema Lab: Tools" gid=65 18 items, Cont008 capped at 18 <= 18, 33 tools, ZERO x24 >20 overflow!)
    (36, "film_recipes_c2_v1"):          "562f8beeb72a84ae91965ebb37526a434ba634e6f57934d8556926176e453794",
    (37, "film_recipes_c2_v1"):          "0cf704927b38b4f1b56d5c969f2574cc9f1adb9917c7131931296b7f8dfbf10a",
    (38, "film_recipes_c2_v1"):          "bcc9e2fcb100b15d795320b34cdae977f31fe6d1f160e28c056803e5ccb10f83",
    (19, "cinema_lab_c2_v1"):            "61e4450f42d5049b00045d5a1cb1b9b7426ed073c793a600d478bf113c35f07d",
    (20, "cinema_lab_c2_v1"):            "034ce5d9ad687bf1a31394e7c1161b521d1f10a241bcf4fe48ec6c9c92632e3b",
    (36, "cinema_lab_label_c2_v1"):      "de593114aa179de51f18e49b284a0f36a0b9f741180a5bf411e262833ed4c1b5",
    (37, "cinema_lab_label_c2_v1"):      "22daa379ae2f10f7dc5d03b43f74efc4ce2bdd2305e9fc15fcca438482e189db",
    (38, "cinema_lab_label_c2_v1"):      "148661d83d1fd707157654bf68d505e9e68e63a1ee2005c50ea0b388488e75ac",
    # Wave 29 Zero-Leak (#585): Live FF 4K 60p Switcher (dead-owner 0x5AB4B08 rows, 0 didx=0x443 leaks, 2CORE_ESRAM_SPEED + HEVC L6.0 0xB4)
    (36, "ff60p_menu_c2_v1"):            "9fbe300d3738b70270506657fb2d25a5d0b52c42bf6b9e0f7fa24cedfe17c548",
    (37, "ff60p_menu_c2_v1"):            "fec159be1ee7c8cc8815c93920eabe3c952e9ab9ca939ef734aa3f40e004f73a",
    (38, "ff60p_menu_c2_v1"):            "69fccb2eccd038f7a9bd30daf83e1cdfe8fe6d3a4cf49907bf22430a31ae8813",
    # Wave 21.3: 100% Volatile Zero-NVRAM Native Sony Pixel Shift Multi Shooting (MID 0x130, 4/16 Shots + 18 Interval Sub-Rows, fail-closed NVRAM guard)
    (36, "pixel_shift_c2_v1"):           "17fd7079a6629227c9053383fabcff9fb8e849cef77fe4b774941fd7aa620faa",
    (37, "pixel_shift_c2_v1"):           "18ca01884c69970a256fac58ac0c25e348d0a1c620f717c5628ac8652490dd66",
    (38, "pixel_shift_c2_v1"):           "78c18005f879a637e2d6dec259c5e96d12029a61f045a194d6accc900e3fe2ba",
    # Wave 27 Color Science: Zero-Lag 60fps Hardware 3D-MLUT v4 — 11 spectral pure-integer built-ins (ARRI Reveal 709, Kodak 2383 D65/D55, Fuji 3513DI, CineStill 800T, Tri-X 400, Mono Clip, Tier-A MLSP) + 16-slot volatile mmap pool (27 native rows)
    (36, "mlut_ram_c2_v1"):              "ad55e35bcd070557501b3b1b22c6d1b28d3570af2a686d719ac34583d13d9d39",
    (37, "mlut_ram_c2_v1"):              "22dcab0ab2a2d30cec7816dadcb1dfa265db5fbcf43210b708b7bf391606c0da",
    (38, "mlut_ram_c2_v1"):              "ea9f511441e2fb0cc5649da77ea81284efe7014623829956d36a593adfdb4b2e",
    # Wave 28 Focus Rack: 1:1 Standby Punch-In ("1:1 ON · HALF-SHUTTER/C2 EXIT") + Focus Rack + Hyperfocal Servo Lock + Universal AF Focus Range Limiter A-B (Row 13)
    (36, "focus_rack_c2_v1"):            "993495bf1b449f25c63aeecfaa959beada976aa9c0dd1ab8081f2e8c1ba888db",
    (37, "focus_rack_c2_v1"):            "e79ade636bd3e2ad384f305fcddfae5a12835a22958ade15c47451b04183326c",
    (38, "focus_rack_c2_v1"):            "5979de223e7a7d5a6bcaf29c1c8878b3fe183a5c0195c55e9501c85d9a5400de",
    # Wave 15.1 Track D (#317): Strongly-Ordered RAM alignment fixed (-mno-unaligned-access) + DfeCoreCtrl (0x00873fb0/0x00874094) + 1080p HD 0x004c0e1a fix + stock 50p/60p 2160 parity + unified ff60p_og32_file
    (16, "og_multi_cp_w15_c2_v1"):       "5e603863008ff2e9cea97e60f59a18adaa795b43b23ef7414aaf4ee61257f583",
    (17, "og_multi_cp_w15_c2_v1"):       "0b3fce15aff7c3967b6c9867171b06b4b043d14af39946aa2f3703a8d6000d26",
    (16, "og_multi_cp_pal_w15_c2_v1"):   "58c2c337cf64a90b9ea30cdb57ed599bc54d410d56b98223db8112494566fe12",
    (17, "og_multi_cp_pal_w15_c2_v1"):   "e0a41b617d18e7400786125e01df5d2cc15683f85e4a3dbd684f7eef3de0bd47",
    (19, "og_multi_file_w15_c2_v1"):     "b3ef6b278b4988f64a65d09c74e31d3ee067bd873f813dbaf6e484215146c51e",
    (20, "og_multi_file_w15_c2_v1"):     "f2db7150ef97fe7eff11102be0d2b6a25ad487bf3acc0a6bd47fd2e0e8b2b160",
    (19, "og_multi_file_pal_w15_c2_v1"): "d13d47aae4c3947c8a9874ebedaccb8759d970e1e71757f397fd5e73dafb8a19",
    (20, "og_multi_file_pal_w15_c2_v1"): "a41f42c7364f87fb1e3ce83944e38fef412996f9c372acbbb089255c64b45d2f",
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
    (19, "ff60p_og32_file_c2_v1"):       "40d7ce3d0f8bb6fe4e6b81b8a4151565144916ece291d54357e814988b0ac327",
    (20, "ff60p_og32_file_c2_v1"):       "12b1cd9da3172eb6f0efba73a6c14debd4ce1053712f6020d34d76d6d52ebdd8",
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
    # Wave 19e (#388): Native-0x0821 8-Lane Dual-Core Gate 2F FF 4K 60p (8-lane MODE_SEL=0x08 r0111=0/r0652=3/r07d9=0 + live same-mode 0x0821->0x0821 SPI+SLVS-EC toggle in MainTick; default-OFF 0x00117000=0x46460000)
    (16, "ff60p_2f_8lane_c2_v1"):        "6f6cf6c1cd82d24e5c44792318311bac909d657e97404f23510f2a643ba1f1bd",
    (17, "ff60p_2f_8lane_c2_v1"):        "3c362f3ea6a52c1c2549d5dd0755a44602779004d6f220c838382f27ee348eef",
    (16, "precap_cp_c2_v1"):             "c986a0c3875e4090be55862cc602fac15ee817eafad5047990b447cfa19b0cce",
    (17, "precap_cp_c2_v1"):             "f62a3b71c1e7b1b2dedcf4c835bc29080127a43987b37e32f848790969d6e507",
    (19, "precap_ui_c2_v1"):             "76a960b482ada19fad7752f9ae1ceaa5a2af760d9cdfb4b6951fe8778fdb1a87",
    (20, "precap_ui_c2_v1"):             "5ce06942fb35c44d323d68885e21cbd453324df0a72ba799badfbda98ff026a2",
    # Wave 22: Opt-In Lab R&D Non-Licensed 100.00% FF 2x2-Binned 2.40:1 CinemaScope @ 119.88p / 100.00p (Stock FREE XAVC S HD 120p/100p, 0 LICENSE_TYPE_4K120P)
    (16, "scope120p_cp_c2_v1"):          "4b9a5d113413f0999bf74a2f7b65314d0d443727146c56550209d47cb50cfcee",
    (17, "scope120p_cp_c2_v1"):          "66c442094fc9727a5db84ea8109c67663ad874a8fa80bb261971da77dca1b156",
    (19, "scope120p_file_c2_v1"):        "dec067276ee30709f886cd5ecb796b6e2007704882c04b4fb213d7c3990efcb4",
    (20, "scope120p_file_c2_v1"):        "6f6f6579bb3f6654cc93df44f2c50b112992ed78fc2ac08546e82dde5aafa9cf",
    # Wave 25 Track C: Digital TC Slate + Hardware Sync Beep + Sensor Hours/Thermal/Pitch JSON + Row 6 SD Benchmark + Row 7 Shutter-Close Guard (Slot #16, 0x0A7)
    (36, "digital_slate_c2_v1"):         "ab67a03d9637e53baebaea5c8e4a5810389e3dfd93c32c08e7101933724e1002",
    (37, "digital_slate_c2_v1"):         "5b7e94e8266e252c556adb33f9fb54d07c04da1fc66b047d0d38a1c7719477bf",
    (38, "digital_slate_c2_v1"):         "b25b47de63963c5331ba8c87e247942a4f05d8972eaefae8e8e845af5b16e2df",
    # Wave 24 Parity: Rear LCD D65 Calibration (Slot #17, 0x138, 0 B cave, Rear LCD Panel-0 only) + SD UHS-I/V30/V60/V90 Speed Unlock (0x01655fa0)
    (36, "lcd_d65_cal_c2_v1"):           "28ee8e56611b7e75252357fd01b1b5aae04ecb0c22c22cc2bb0c1a188e0b1515",
    (37, "lcd_d65_cal_c2_v1"):           "063279c48fb1b9462c09124f71ff1984895b06b7bc94c9989267fc23102277f3",
    (38, "lcd_d65_cal_c2_v1"):           "f64b1550849167b15597fb8a916526bbfe2c7c00ab7dc7ef1fb3449003bdd19a",
    (19, "sd_speed_unlock_c2_v1"):       "404105c9776d334b4f7f929f9ff72a19b4ee9175155631cdd016b73f3e105ad6",
    (20, "sd_speed_unlock_c2_v1"):       "52e48f4e713174953ceafd1788547675a6881e0ad2bc7f9d3c89d0bcd4a73e09",
    # Wave 24 Reclaim: Pre-Capture Timeshift (Slot #18, 0x29A), EVF Auto:1/Auto:2 + 500ms Debounce (Slot #19, 0x02B), & Opt-In Custom Spot AF Size (Slot #20, 0x43F)
    (36, "precap_timeshift_c2_v1"):      "01fd0eaf4ef7c4f4658138ed0aa85c4136f20360b47ff56f3d9e76074471a30b",
    (37, "precap_timeshift_c2_v1"):      "3fb17e9f04ae9e765b4d4eb05d881b3627ca0484678af7b86f32b794e7e2c59f",
    (38, "precap_timeshift_c2_v1"):      "c49bc55dba4bb488c40d82c9bc278d087c37a18aea2389adeddbad8c30457c1c",
    (18, "evf_auto_debounce_cave_c2_v1"): "0df14e07bfcf65f34bfd9dc1803fc4a988e93f17c360837372e02d5329edd0a1",
    (19, "evf_auto_debounce_cave_c2_v1"): "ca77323144ac080779c9a64673cc7871d8e7f8c403e453f32a119b86bb81c25f",
    (20, "evf_auto_debounce_cave_c2_v1"): "75d10441c107c5481429b3ec066a04a1a09070a2ea30ab8a30de8d7fa0fdbc55",
    (36, "evf_auto_debounce_c2_v1"):     "d9b75c8d227b0ceb47e60b824422cfbfbd8d876aa9b07b37b73a776ec93f0030",
    (37, "evf_auto_debounce_c2_v1"):     "e9387111477ba6febe8cc8f1aab29296c538019422a2fa51ebff1f9d8fa907ff",
    (38, "evf_auto_debounce_c2_v1"):     "9ae22da7b0098868d413a548b017ade573b8db0f9635d2b98e9e30d0cc4cb0f6",
    (16, "af_spot_custom_cp_c2_v1"):     "1772c50f603f67dd385193ebd27bd8640d20acae20f3ae7ec9d44b1b8e3b7cd8",
    (17, "af_spot_custom_cp_c2_v1"):     "da763abd4dcb4cd87bc449e1e5c6fc2bad14207aaa1982d589fa9a8efbf14d0b",
    (18, "af_spot_custom_reticle_c2_v1"): "e5f03d99bceb9eafec15a65037345d937b2b81a6704f9626103673f5d9f4c8d1",
    (19, "af_spot_custom_reticle_c2_v1"): "9ddbbe1a715cb8859e8724efa1b33e9c620e4109ea0ed3ac3df37e200c240706",
    (20, "af_spot_custom_reticle_c2_v1"): "e488d6a1030f87e8c75c84224b5110608dc9f85c496149e6ff90827ad79ed3ef",
    (36, "af_spot_custom_c2_v1"):        "01c8a7bdc3f71e4d16eb9ac980a82b33795bbae4db3d6c9ccc39abf812465f03",
    (37, "af_spot_custom_c2_v1"):        "a3daac04c8b7251a95a3511fa8a834bf87d3fbff98ad9aa50b9a1383734988b2",
    (38, "af_spot_custom_c2_v1"):        "e92f596466ceadc8702ba888aa1992b34ea938a8c5bfd8ed0c09f72db3fcc852",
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
    (36, "cinema_textures_c2_v1"):       "b65e7a8e54392ac9786f8c9a97a378c9d8d059e526bf9503dcfeddded876b90b",
    (37, "cinema_textures_c2_v1"):       "54fc0f09d48ecdfe775f2fc838a41b99468b2a267163b400bb7d939385cbbf21",
    (38, "cinema_textures_c2_v1"):       "b349d0cecacb172516b3198affa2d057e5c678b7b4c59d3df8aefa3e1dc6628d",
    (19, "imola_tune_grain_c2_v1"):      "78bdbd18ebbdda95da355553e16f571b41c528920de3e37dec82c3fece88af0c",
    (20, "imola_tune_grain_c2_v1"):      "cf1cf403b58a452afd5296df550c966caf17df36994bce3d0eac4c16c39296bb",
    # Wave 28 Menu-Safe Astro & Macro Lab (0x0057/0x05AE7018: defers capture until Menu exit; >30s CP HW Bulb Intervalometer + Optical-DoF A->B Focus Stacker + 650nm Star HFR/FWHM Meter)
    (36, "astro_macro_lab_c2_v1"):       "e0e7f69762a68ac52b3b5d463a5473a5d048a97b23ce1537914d3bfcd5f8e054",
    (37, "astro_macro_lab_c2_v1"):       "cd3627c119048347b4ed8a97e639d691b7b95ff05d6729d8b9bc666433b3d079",
    (38, "astro_macro_lab_c2_v1"):       "94796074e61746cb26a0b78c8a5396ded6e65cdc3ed7be2214685308aa20a851",
    # Wave 26 Track B: Live Film FX (Slot #23, 0x0110/0x05ADDAD8: Real-Time ARM64 NEON Wide-Radius Halation + 35mm Band-Pass Grain Preview, 0 B cave, unified DMYL yield)
    (36, "film_fx_live_c2_v1"):          "506e5ec2968e7873f509711e7ba5c87741fd07a161236ff60b04c6625f88249f",
    (37, "film_fx_live_c2_v1"):          "0afcbfa0513b79a8ab0b32295ef55d3f15bdb3d25ab4db062e07c64c842ecb6a",
    (38, "film_fx_live_c2_v1"):          "ae58a3d49c7e1dc6efd806e77492168e9db6c3edc3403bf4f86ad3749ff2e619",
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
    # Wave 28 Menu-Safe Motion Lab (G02 Tools, 0x044B/0x05AF3EA8: defers capture until Menu exit; Zero-ND Smooth Reflection ARM64 NEON Stacker + Holy-Grail Exposure-Ramping Timelapse + Focus HyperTL)
    (36, "motion_lab_c2_v1"):            "cf24c9780eac349e9f2853b4b3e4ad770d47a34b2d08db555de9f294277faf99",
    (37, "motion_lab_c2_v1"):            "45e2401550986d5888722a8f85964bd3e2be86a7f683339a01f5d527e837e3c1",
    (38, "motion_lab_c2_v1"):            "3660565775a0e7658405d835ce9a4d7987a3d22344e15585b896aeae9bbfb204",
    # Wave 28 Relocated Camera-Side BT Wireless Mic (G02 Tools, 0x0011/0x05AF5978 + av-cam.bin cave 0x089020..0x0895F0 / BTAB 0x46BF00 phys 0x40146BF00, 0 Page-0 touches, 0 B CP, Wake-Heal safe)
    (19, "avcam_bt_audio_c2_v1"):        "1aff9b71bb1fd4c69a09f09b160f58c4cf5e5bf288591d446cacf7519047e9ef",
    (20, "avcam_bt_audio_c2_v1"):        "405e19bec6eebae4361d55793b985db815729a712d9a86dcce947d9632a51344",
    (36, "bt_mic_c2_v1"):                "40d05e3cb18871530d61a63956529e372a2eee171719af1f96435ee61415e458",
    (37, "bt_mic_c2_v1"):                "1adf7ecf48644b8d2049d63d88fee3ca13b5a0cd8ffc35fd6269db2a1f2bcf8a",
    (38, "bt_mic_c2_v1"):                "e66a08eb903b10c06c6edb44e8594903813714688c9418a98811346c3a6bb7d8",
    # Wave 32 Dual-Geometry 1080p 3:2 OG @ 119.88p NTSC (95.54%-FF, 0-overclock) & 100p PAL (100.00%-FF, 0E/0W Oracle, 100% Lab Wake-Heal covered)
    (16, "og1080_120p_cp_c2_v1"):        "41331df9c74477812baf4fa7433c14ada2c9fc76fdc9339cb936ffccd9d2d378",
    (17, "og1080_120p_cp_c2_v1"):        "5a629e91c2488a3e421634738562e2d229d02c5c4f550a3edaa60eb06000acb1",
    (19, "og1080_120p_file_c2_v1"):      "9f3d019fadffbd05c446080aa99c86d3551606a082ddd8f1bfeea85637ad3fc6",
    (20, "og1080_120p_file_c2_v1"):      "2363b3b3248d9c4797bba57e8e25f176b7f3f51bb5e25bcb0efb6b7ef86139db",
    # Wave 32 RAW NR Stack v3 NEON (+41.62 dB ghost suppression, 14-bit NEON pack, O_DIRECTORY=0x4000, async flush, atomic TMP->renameat, SR2 0x7313 + SLAT/CSNP, G02 Tools #14, 0x043E/0x05AC0618)
    (36, "raw_stack_c2_v1"):             "6b6a79e58bb6e3606c3fdc3d28615f8a2e9dc7e084a63b9b4fe962ff5b92b944",
    (37, "raw_stack_c2_v1"):             "037d49fb6d7e591ff48928202e215144ce7345fb3b1fe94c741f30314ad65c67",
    (38, "raw_stack_c2_v1"):             "36d50951e9c8f73a04615d3ec73ea2661ee6f34f186d5851c10993a39b92e01a",
    # Wave 30 Track 1: Unified All-FPS 3:2 Open Gate (--lab-allfps, 24p/25p 12-bit + 29.97p/50p/59.94p 11-bit 4K + 100p/119.88p A4 HD) + Universal Lab Suspend-to-RAM CP Wake-Heal
    (16, "og_allfps_cp_c2_v1"):          "88f827a06fbf0f28d784c5de02e5a49a956be28308ee5b5ffabe353ab3a2cbcd",
    (17, "og_allfps_cp_c2_v1"):          "c1b78241b42bb8a2b52a38887c64aa1a35be753daed81556f3bc3866baed2c2a",
    (19, "og_allfps_file_c2_v1"):        "f14ba7f83e1bb4c7a4e6eab79cebb8df25426d39acdb2c038cd6ea36d246e038",
    (20, "og_allfps_file_c2_v1"):        "2f5385aacd955df46a93db7a931aecd269fadfb16ba1fdc7792fe1d80d7f9419",
    (36, "cp_wake_heal_lab_c2_v1"):      "0539099a97e05738ced86c22631e0e4151096d654554f5bae9a837c97fcbe9de",
    (37, "cp_wake_heal_lab_c2_v1"):      "803a242e5ddc872dcccfea9873f6f55bbb5d17bd2bb55e748c53677b025bc200",
    (38, "cp_wake_heal_lab_c2_v1"):      "870d65d4b679ea69e2a22fd01919ffaac07577e663cc9c3e707244cde9cf934b",
    # Wave 30 Track 2: Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (G02 Tools #15, 0x02A5/0x05AB8C10, 7 dead iconless rows, ARM64 NEON, 0 B cave, 0 B CP)
    (36, "ghost_overlay_c2_v1"):         "9583d98d06953cdab5e11c7f5e041d350da98ae7dd4171f7acde5ed9e555870d",
    (37, "ghost_overlay_c2_v1"):         "d79334af74a603e267953a06a77eb95b52c0f2690442101183b66d7627245868",
    (38, "ghost_overlay_c2_v1"):         "403217479ab1c0c9d0d12ef162ba92125c7224b1a6f87fb477b3e1a79d60612f",
    # Wave 31 (v31.0): 6K 30p CinemaScope (5760x2400 12-bit), Pro Audio Lab + LTC (G02 #16), Cinema Vitals + 48C Shield (G02 #17), 4-Point Cine FIZ (G02 #18), All-34 Language Unlock & Force-English (0x059C1A50), SD Session Snapshot (G01 #14)
    (16, "og6k30p_scope_cp_c2_v1"):       "0dbd9e78f3ad22bcd10494f6a12b032f07386d3ffdc342766a977e7924450b57",
    (17, "og6k30p_scope_cp_c2_v1"):       "6a4d4c4a833dda8632b345a475e7c6b743ac8a618442b17ee2040ef34295fa0b",
    (19, "og6k30p_scope_file_c2_v1"):     "371fee5d33ddbf0046945e64811cf7d324b9388dfd531a3cc17c132f934eb17e",
    (20, "og6k30p_scope_file_c2_v1"):     "227f1b3e93f7d0b3115857c80b2d6cb0e8f7e6f0ea887d4aeb2f4b883a6093ea",
    (36, "pro_audio_lab_c2_v1"):          "dc79abab507dd8482c87cfb25f4cb3ba6475be5214ffb9f85429ed0182b7ddf5",
    (37, "pro_audio_lab_c2_v1"):          "5648c9d433c72d0433487b5c0cd865c65538eee2c3be5f04a2c320eaf0132cda",
    (38, "pro_audio_lab_c2_v1"):          "9b20b28a4bbf230654838cce1415c4e23d0a206ee6937a37e92ed379951421b8",
    (36, "cinema_vitals_c2_v1"):          "2d5ce1e98cee1e04a4c7ee16c160420b0685521c6846577547d3dbaf88e9c461",
    (37, "cinema_vitals_c2_v1"):          "a4d995ec1584c660e6a19bb437c63c1af24bf407ac0de317bdd2ca584ef3dbb4",
    (38, "cinema_vitals_c2_v1"):          "315fe67bfc363cea866b5966be8b30728e35c0818238ed83dcef584d7a374e38",
    (36, "cine_fiz_cue_c2_v1"):           "f506c5ab80cb34b681083d07693dcfc35592ec769dc22ea5e97d232ce028aaf8",
    (37, "cine_fiz_cue_c2_v1"):           "7cb728181caf85e5138b78014a8c3350df70d3ec4966cb5f20d4c5ac181b82ec",
    (38, "cine_fiz_cue_c2_v1"):           "1360d5516c5fb02aaf9dc13f5d518df5c96254f75f8de7f6cf0f5e3b88194d65",
    (36, "lang_unlock_c2_v1"):            "178ccd71dec48f7677ad0ba96b2d6b64c6b540411d0f24cc8028079da0920c28",
    (37, "lang_unlock_c2_v1"):            "7acf3ef052af1e1d208f84346892fa6cd5b7ca9420aeeef1ac3690f0b3f05630",
    (38, "lang_unlock_c2_v1"):            "cd6f53f0b3d27f5690b7c6c8f1e7111e3afec1a3f6e0e6448dfbb49d4d91de79",
    (36, "lang_force_en_c2_v1"):          "10fc0d1b30c6d928c0e111947e7ab827bf18afdb485fe0a9d93aa6611925c9e0",
    (37, "lang_force_en_c2_v1"):          "b030e1f58dfa0ad6ff45f96d482775d5d092c2334919631a9f9f376965d37729",
    (38, "lang_force_en_c2_v1"):          "a067d6be51429403b31b60b288130924c91faad79ad72db6989ecb4429cee9c1",
    (36, "session_snap_c2_v1"):           "902235d6c2d6e51bc4e26f903a961a8640d2fd5bc0102be328ec662955f8c8e0",
    (37, "session_snap_c2_v1"):           "a593ec1a54920513bd33e44050bdd4428db3b1e63f5ec453d747a7005cbeb99a",
    (38, "session_snap_c2_v1"):           "c466a1bb90f9b8ab3b3d05a33e85b04c09c63ff27914de8db8ce9a391e533145",
    # Wave 32 (v32.0): Hardware Cinema Control (G01 #15, 0x05A19C10), Native Vertical Display + NTSC/PAL Wake-Resume Skip (Tab 7 G06, 0 NVRAM), True 239.76p 10x / 200p 8x V-ROI S&Q
    (36, "hw_cinema_ctrl_c2_v1"):         "28eae9506553a1a7e7d77bf103f816c60a3d91e8791c7a3ce42ad7e57de6a44a",
    (37, "hw_cinema_ctrl_c2_v1"):         "a1c0a49cf1676f19991cf8a73d01982c7faea50974ffd10b1cfc7018d6dc1455",
    (38, "hw_cinema_ctrl_c2_v1"):         "f213ce993404dfd126ec8237df75d19c2e7dbfdc27b1a16608ad869ad1a14c63",
    (36, "vertical_ntsc_c2_v1"):          "f214f5e5c73efc469d9b4289023bd76b53822008a834a393f32b9f7d39aab84f",
    (37, "vertical_ntsc_c2_v1"):          "1c7c010a4dc5a8577339675d6fd74dffb14ab1a3d0d12994c846e2b6f108c071",
    (38, "vertical_ntsc_c2_v1"):          "60efda6b7463f00154c6074e1cf6b4c973863339d1a0fa28adef2e8ba561383d",
    (16, "sq240p_cp_c2_v1"):              "d96809a961045399905f463a672d398ed3de274509d07563496ee10af36c2cc5",
    (17, "sq240p_cp_c2_v1"):              "355f89592a4174d79f71bbda1623bc3eece20ffa6f9b3ea4b55889d269e0bfcf",
    (19, "sq240p_file_c2_v1"):            "d91156a37d3fc65f6f9b0f6bc7dc8007890f1078269297d2d396782e29e34317",
    (20, "sq240p_file_c2_v1"):            "cf069e4daec4668f0635fff88fac784481243a1a9dd6c1310f0f0612d2bc59bb",
}


HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
PAL_ONLY_MODES = ("6.1k", "6.5k", "5.7k-4x3")
HIGH_RES_MODES = ("multi", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3")
PRO_BITRATE_MODES = ("4k", "menus-only")
OPEN_GATE_MODES = ("multi", "4k", "5.7k", "6.9k", "6.1k", "6.5k", "5.7k-4x3")
MODE_CHOICES = OPEN_GATE_MODES + ("shutter-only", "menus-only")
TELEMETRY_DESIGNS = tuple(sorted(d for (lv, d) in CUSTOM_PINS if lv == 36))
TELEMETRY_CHOICES = ("all",) + TELEMETRY_DESIGNS


def build_telemetry_plan(family: str) -> list:
    """Return all 30 Wave 32 flagship read-only Level 36 telemetry check steps for `family` (NTSC or PAL)."""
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
        ("stills_fx_c2_v1",          "Read-only L36 telemetry: 11-Row Stills Film FX + Burst Retry + Per-Stock Grain 0..9 + /DCIM/101CLEAN/"),
        ("pixel_shift_c2_v1",        "Read-only L36 telemetry: 100% Volatile Zero-NVRAM Pixel Shift Multi Shooting (MID 0x130)"),
        ("digital_slate_c2_v1",      "Read-only L36 telemetry: Digital TC Slate + Hours/Thermal JSON + SD Bench + Shutter-Close Guard (0x0A7)"),
        ("lcd_d65_cal_c2_v1",        "Read-only L36 telemetry: Rear LCD D65 Calibration (Panel-0 23-slot LUTs, 0x138)"),
        ("precap_timeshift_c2_v1",   "Read-only L36 telemetry: Native CP Pre-Capture Timeshift (0.3s..1.0s S1/AF-ON, 0x29A)"),
        ("evf_auto_debounce_c2_v1",  "Read-only L36 telemetry: EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce (0x02B)"),
        ("cinema_textures_c2_v1",    "Read-only L36 telemetry: ARRI-Style Optical Cinema Textures (decoupled YKNR/CAMNRS/LFNR/YAP + DMYL, 0x0454)"),
        ("astro_macro_lab_c2_v1",    "Read-only L36 telemetry: Astro & Macro Lab (>30s Bulb + DoF Focus Stacker + 650nm Star HFR, 0x0057)"),
        ("film_fx_live_c2_v1",       "Read-only L36 telemetry: Live Film FX (ARM64 NEON Wide-Radius Halation + 35mm Grain Preview, 0x0110)"),
        ("motion_lab_c2_v1",         "Read-only L36 telemetry: Motion Lab (Smooth Reflection NEON Stacker + Holy-Grail Timelapse + HyperTL, 0x044B)"),
        ("bt_mic_c2_v1",             "Read-only L36 telemetry: Wave 28 Relocated BT Wireless Mic (BSA SPP Auto-Heal + BTAB 0x46BF00, 0x0011)"),
        ("raw_stack_c2_v1",          "Read-only L36 telemetry: Wave 32 RAW NR Stack v3 NEON (+41.62 dB ghost suppression, 14-bit pack, /DCIM/104CDNG/, 0x043E)"),
        ("ghost_overlay_c2_v1",      "Read-only L36 telemetry: Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE (0x02A5)"),
        ("pro_audio_lab_c2_v1",      "Read-only L36 telemetry: Wave 31 Pro Audio Lab + Stereo VU/Phase/Scope + SMPTE ST 12-1 LTC (G02 #16, 0x03B4)"),
        ("cinema_vitals_c2_v1",      "Read-only L36 telemetry: Wave 31 Cinema Vitals + 2-Axis Level + 48C Thermal Shield + Black-Box CSV (G02 #17, 0x03B7)"),
        ("cine_fiz_cue_c2_v1",       "Read-only L36 telemetry: Wave 31 4-Point Programmable Cine FIZ Cue Sequencer (G02 #18, 0x03B5)"),
        ("session_snap_c2_v1",       "Read-only L36 telemetry: Wave 31 SD-Card Session Snapshot (22-Peer State Restore, G01 #14, 0x0170)"),
        ("hw_cinema_ctrl_c2_v1",     "Read-only L36 telemetry: Wave 32 Hardware Cinema Control (Front Tally LED + Bokeh Hybrid Shutter + Thermal Dim + 120Hz EVF, G01 #15, 0x0174)"),
        ("vertical_ntsc_c2_v1",      "Read-only L36 telemetry: Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup (0x0418)"),
        ("cinema_lab_label_c2_v1",   "Read-only L36 telemetry: Wave 32 2-Group Cinema Lab Hub (G01=15 Video + G02=18 Tools = 33, Cont008=18)"),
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


def _newest_ct6_result_file(private_dir: Path) -> Path | None:
    if not private_dir.is_dir():
        return None
    for folder in sorted((p for p in private_dir.iterdir() if p.is_dir() and p.name.startswith("CT6_")), reverse=True):
        cand = folder / "readcheck_result.txt"
        if cand.is_file():
            return cand
    return None


LAB_WAKE_HEAL_FLAGS = (
    "lab_allfps",
    "lab_6k30p_scope",
    "lab_sq240p",
    "lab_og30p_4k",
    "lab_scope30p_12b",
    "lab_og1080_120p",
    "lab_og1080_hfr",
    "lab_gate3_pal50",
)


def _is_lab_wake_heal_eligible(args) -> bool:
    """Return True when `args` selects one of the 6 union-covered Wave 30 Lab CP modes."""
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
            "highfps_scope", "lab_scope120p", "lab_allfps", "lab_6k30p_scope", "lab_sq240p", "lab_og1080_hfr", "lab_og1080_120p",
            "lab_gate3_pal50", "lab_og30p_4k", "lab_scope30p_12b",
        )
    )
    if family == "NTSC" and lab_2f and not other_gate:
        return "NTSC"
    if family == "PAL" and not lab_2f and not other_gate:
        return "PAL"
    return None


def validate_cli_args(args) -> None:
    family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
    if args.clear_result and not HEX64_RE.match(args.clear_result):
        raise SystemExit("--clear-result must be a 64-character hex SHA-256. Nothing was sent.")
    if args.remove_library and not HEX64_RE.match(args.remove_library):
        raise SystemExit("--remove-library must be a 64-character hex SHA-256. Nothing was sent.")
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
    if int(highfps_scope) + int(lab_scope120p) + int(lab_allfps) + int(lab_6k30p_scope) + int(lab_sq240p) + int(lab_og1080_hfr) + int(lab_og1080_120p) + int(lab_gate3_pal50) + int(lab_og30p_4k) + int(lab_scope30p_12b) > 1:
        raise SystemExit(
            "--highfps-scope, --lab-scope120p, --lab-allfps, --lab-6k30p-scope, --lab-sq240p, --lab-og1080-hfr, --lab-og1080-120p, --lab-gate3-pal50, --lab-og30p-4k, and --lab-scope30p-12b share "
            "cpapp RX cave 0x00c2f400 and libmpr 0x2e4700 and are mutually exclusive. Nothing was sent."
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
        int(lab_scope120p) + int(lab_allfps) + int(lab_6k30p_scope) + int(lab_sq240p) + int(lab_og1080_hfr) + int(lab_og1080_120p) + int(lab_gate3_pal50) + int(lab_og30p_4k) + int(lab_scope30p_12b)
        + int(lab_pal50) + int(use_ff60p) + int(lab_2a) + int(lab_dual)
        + int(lab_2d) + int(lab_2d_4336) + int(lab_2e) + int(lab_2f) + int(lab_base)
    )
    if active_labs > 1:
        raise SystemExit(
            "Opt-in Lab R&D flags --lab-scope120p, --lab-allfps, --lab-6k30p-scope, --lab-sq240p, --lab-og1080-hfr, --lab-og1080-120p, --lab-gate3-pal50, --lab-og30p-4k, --lab-scope30p-12b, "
            "--lab-pal50-ff, --lab-ff60p/--lab-ff60p-og32, --lab-ff60p-2f, --lab-ff60p-2e, --lab-ff60p-2d, --lab-ff60p-2d-4336, "
            "--lab-ff60p-2a, --lab-ff60p-dual, and --lab-ff60p-baseline share cpapp RX cave 0x00c2f400..0x00c2fc3f "
            "and are mutually exclusive. Nothing was sent."
        )
    if getattr(args, "lab_wake_heal", False):
        if getattr(args, "no_wake_heal", False):
            raise SystemExit("--lab-wake-heal cannot be combined with --no-wake-heal. Nothing was sent.")
        if not _is_lab_wake_heal_eligible(args):
            raise SystemExit(
                "--lab-wake-heal (cp_wake_heal_lab_c2_v1) is strictly valid with --mode menus-only and one of "
                "--lab-allfps, --lab-6k30p-scope, --lab-sq240p, --lab-og30p-4k, --lab-scope30p-12b, --lab-og1080-120p, --lab-og1080-hfr, or --pal --lab-gate3-pal50 "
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
    if getattr(args, "lab_sq240p", False):
        target_desc = "200.00p 8x PAL (1280x720)" if family == "PAL" else "239.76p 10x NTSC (1280x544)"
        return "\n".join([
            "!" * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-sq240p (True {target_desc}, 0 Overclock)",
            "-" * 78,
            "  1. Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
            "     before selecting XAVC S HD 120p/100p or S&Q 120/100fps (10-bit 4:2:2 supported).",
            "  2. Select XAVC S HD 120p (NTSC -> 239.76p 10x) or 100p (PAL -> 200p 8x), or S&Q 120/100fps;",
            "     all 4K, 24..60p, S&Q <=60fps, Time-Lapse, and Stills remain 100% stock.",
            "  3. Universal Lab Wake-Heal preserves volatile CP patches across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            "!" * 78,
        ])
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
    if getattr(args, "lab_6k30p_scope", False):
        return "\n".join([
            "!" * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-6k30p-scope (12-Bit 6K 5760x2400 @ 29.97p, {family})",
            "-" * 78,
            "  1. Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
            "     (use a fast V60/V90 SD card; native 5760x2400 playback uses play57proxy_c2_v2).",
            "  2. Select XAVC HS/S/S-I 4K -> 30p (29.97p) in Movie mode; 24p/60p/HD & Stills stay stock.",
            "  3. Universal Lab Wake-Heal preserves volatile CP patches across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            "!" * 78,
        ])
    if getattr(args, "lab_allfps", False):
        return "\n".join([
            "!" * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-allfps (Unified All-FPS 3:2 Open Gate, {family})",
            "-" * 78,
            "  1. Set Movie -> Image Quality/Rec -> Proxy Settings -> Proxy Recording = OFF",
            "     before switching to 4K 50p/60p or XAVC S HD 100p/120p (2CORE_ESRAM_SPEED).",
            "  2. Switch frame rates normally in Sony's Movie menu (24/25p, 30p, 50/60p 4K 3:2",
            "     + 100/120p 1080p 3:2 on FREE XAVC S HD); S&Q, APS-C/S35 & Stills stay stock.",
            "  3. Universal Lab Wake-Heal preserves volatile CP patches across sleep/power-off",
            "     (pass --no-wake-heal to disable); battery pull (10 s) always restores stock.",
            "!" * 78,
        ])
    if getattr(args, "lab_scope120p", False):
        fps_target = "100p (PAL)" if family == "PAL" else "120p (NTSC)"
        return "\n".join([
            "!" * 78,
            f"  PRE-FLIGHT CHECKLIST -- --lab-scope120p (2.40:1 CinemaScope {fps_target})",
            "-" * 78,
            "  1. Set Movie -> Proxy Recording = OFF before switching to XAVC S HD 120p",
            "     (or 100p PAL). Sony fires VIDEO_ENC_OPEN on menu exit; leaving Proxy ON",
            "     triggers Imola2 2CORE_ESRAM_SPEED (0x46f) contention & immediate reboot.",
            "  2. Note: --mode menus-only --lab-scope120p runs standalone (no Open Gate / FF 60p menus in this session)",
            "  3. Battery pull (10 s) always restores 100% stock",
            "!" * 78,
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
    if (
        getattr(args, "tune_grain", False)
        or getattr(args, "imola_master", False)
        or getattr(args, "bt_mic", False)
        or getattr(args, "af_spot", False)
        or getattr(args, "pro_bitrate", False)
        or getattr(args, "precap", False)
        or getattr(args, "highfps_scope", False)
        or getattr(args, "lab_scope120p", False)
        or getattr(args, "lab_allfps", False)
        or getattr(args, "lab_6k30p_scope", False)
        or getattr(args, "lab_sq240p", False)
        or getattr(args, "unlock_lang", False)
        or getattr(args, "force_english", False)
        or getattr(args, "lab_og1080_hfr", False)
        or getattr(args, "lab_og1080_120p", False)
        or getattr(args, "lab_gate3_pal50", False)
        or getattr(args, "lab_og30p_4k", False)
        or getattr(args, "lab_scope30p_12b", False)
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
    ap.add_argument("--no-focusmap-og", action="store_true", help="Skip Sony Native Focus Map Full-Frame 45/45 Open Gate Fix (focusmap_og_c2_v1 L16)")
    ap.add_argument("--no-markers-og", action="store_true", help="Skip Full Open Gate 3:2 & CinemaScope 2.4:1 Sony Shooting Markers & free Grid Lines 1..4 (markers_og_c2_v1 L19)")
    ap.add_argument("--no-shutter", action="store_true", help="Skip Shutter Angle v22")
    ap.add_argument("--no-fx3", action="store_true", help="Skip Clean FX3 + Film Look Pack v3")
    ap.add_argument("--no-big6", action="store_true", help="Skip FX3/FX2 Big6 Home Screen v2")
    ap.add_argument("--no-cineei", action="store_true", help="Skip Dual-CPU True Cine EI / Cine EI Quick (ISO 800/3200 + Peaking coring)")
    ap.add_argument("--no-main-ctrl", action="store_true", help="Skip Main Control Cinema UX v2 + Big6 Touch/Fn/Custom Key pack")
    ap.add_argument("--no-sleepers", action="store_true", help="Skip 14 Verified Non-Licensed Cinema/AF Sleepers Pack")
    ap.add_argument("--no-battery", action="store_true", help="Skip 3rd-party battery %% display restore + caution nag fix")
    ap.add_argument("--no-big6-pro", action="store_true", help="Skip Big6 Pro UX (1-button HOME Custom Key, Swipe Down Movie Fn, Preset Focus/Zoom 1..5)")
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
    ap.add_argument("--no-stills-fx", action="store_true", help="Skip Stills Film FX & 33 MP Double Exposure (stills_fx_c2_v1)")
    ap.add_argument("--no-pixel-shift", action="store_true", help="Skip Wave 21.3 100%% Volatile Zero-NVRAM Pixel Shift Multi Shooting (pixel_shift_c2_v1, MID 0x130)")
    ap.add_argument("--no-digital-slate", action="store_true", help="Skip Wave 24 Digital TC Slate + Hardware Sync Beep + On-Set JSON Sidecar (digital_slate_c2_v1, Slot #16)")
    ap.add_argument("--no-lcd-cal", action="store_true", help="Skip Wave 24 Rear LCD D65 Studio & Warm Cinema Calibration (lcd_d65_cal_c2_v1, Slot #17)")
    ap.add_argument("--no-sd-unlock", action="store_true", help="Skip Wave 24 SD UHS-I / V30 / V60 / V90 Speed Class Unlock (sd_speed_unlock_c2_v1 L19)")
    ap.add_argument("--no-precap-timeshift", action="store_true", help="Skip Wave 24 Native CP Pre-Capture Timeshift 0.3s..1.0s (precap_timeshift_c2_v1, Slot #18)")
    ap.add_argument("--no-evf-debounce", action="store_true", help="Skip Wave 24 EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce + LCD-Only Lock (evf_auto_debounce_c2_v1, Slot #19)")
    ap.add_argument("--no-cinema-textures", action="store_true", help="Skip Wave 25 ARRI-Style Optical Cinema Textures (cinema_textures_c2_v1, Slot #21, 0x0454)")
    ap.add_argument("--no-astro-macro", action="store_true", help="Skip Wave 25 Astro & Macro Lab: >30s Bulb + DoF Focus Stacker + 650nm Star HFR Meter (astro_macro_lab_c2_v1, Slot #22, 0x0057)")
    ap.add_argument("--no-film-fx-live", action="store_true", help="Skip Wave 26 Live Film FX: Real-Time ARM64 NEON Wide-Radius Halation + 35mm Band-Pass Grain Preview (film_fx_live_c2_v1, Slot #23, 0x0110)")
    ap.add_argument("--no-motion-lab", action="store_true", help="Skip Wave 28 Menu-Safe Motion Lab: Zero-ND Smooth Reflection NEON Stacker + Holy-Grail Exposure-Ramping Timelapse + Focus HyperTL (motion_lab_c2_v1, 0x044B)")
    ap.add_argument("--no-raw-stack", action="store_true", help="Skip Wave 29 In-Camera 14-Bit RAW NR Stack + CinemaDNG 1.4 Seq (raw_stack_c2_v1, G02 Tools #14, 0x043E)")
    ap.add_argument("--no-ghost-overlay", action="store_true", help="Skip Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (ghost_overlay_c2_v1, G02 Tools #15, 0x02A5)")
    ap.add_argument("--no-pro-audio", action="store_true", help="Skip Wave 31 Pro Audio Lab + Stereo VU/Phase/Scope + 1 kHz Tone + SMPTE ST 12-1 LTC (pro_audio_lab_c2_v1, G02 Tools #16, 0x03B4)")
    ap.add_argument("--no-cinema-vitals", action="store_true", help="Skip Wave 31 Cinema Vitals HUD + 2-Axis Level + 48C Thermal Shield + Black-Box CSV (cinema_vitals_c2_v1, G02 Tools #17, 0x03B7)")
    ap.add_argument("--no-cine-fiz", action="store_true", help="Skip Wave 31 4-Point Programmable Cine FIZ Focus Cue Sequencer (cine_fiz_cue_c2_v1, G02 Tools #18, 0x03B5)")
    ap.add_argument("--no-session-snap", action="store_true", help="Skip Wave 31 SD-Card Session Snapshot 22-Peer Save/Restore (session_snap_c2_v1, G01 Video #14, 0x0170)")
    ap.add_argument("--no-hw-ctrl", action="store_true", help="Skip Wave 32 Hardware Cinema Control: Front Physical REC Tally LED + Auto Bokeh-Safe Hybrid Shutter + Thermal LCD Auto-Dim + Force 120 Hz EVF (hw_cinema_ctrl_c2_v1, G01 Video #15, 0x0174)")
    ap.add_argument("--no-vertical-ntsc", action="store_true", help="Skip Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup (vertical_ntsc_c2_v1)")
    ap.add_argument("--unlock-lang", action="store_true", help="Opt-in Wave 31 All-34 UI Language Unlock in Setup -> Language for JP/KR/CN bodies (lang_unlock_c2_v1, 0 NAND, 0 NVRAM; mutually exclusive with --force-english)")
    ap.add_argument("--force-english", action="store_true", help="Opt-in Wave 31 All-34 UI Language Unlock + 1-Click Force-English for JP/KR/CN bodies (lang_force_en_c2_v1, 0 NAND, 0 NVRAM; mutually exclusive with --unlock-lang)")
    ap.add_argument("--imola-master", action="store_true", help="Opt-in Wave 27 Imola2 Hardware Cinema Mastering (imola_cinema_master_c2_v1 L19: SM_NONE flat 16x16 @ 0x242794 + RC-table HevcSaoMode=0 & DbfAlpha/Beta=-6; 0 B cave, 0 B CP, Wake-Heal safe)")
    ap.add_argument("--tune-grain", action="store_true", help="[Legacy Wave 25 — prefer --imola-master] Opt-in Wave 25 imola_tune_grain_c2_v1 L19 (kept for backwards compatibility; use --imola-master for true SM_NONE + SAO=0 + DBF=-6)")
    ap.add_argument("--bt-mic", action="store_true", help="Opt-in Wave 28 Relocated Camera-Side Bluetooth Wireless Mic (avcam_bt_audio_c2_v1 L19 cave 0x089020/BTAB 0x46BF00 + bt_mic_c2_v1 L37, 0x0011; 0 Page-0, 0 B CP, Wake-Heal safe)")
    ap.add_argument("--no-wake-heal", action="store_true", help="Skip RAM-only CP Wake-Heal (Flagship cp_wake_heal[_pal]_c2_v1 OR Wave 30 Universal Lab cp_wake_heal_lab_c2_v1; required when combining --af-spot)")
    ap.add_argument("--lab-wake-heal", action="store_true", help="Explicit alias enabling Wave 30 Universal Lab Wake-Heal (cp_wake_heal_lab_c2_v1; default-ON on compatible --mode menus-only Lab modes unless --no-wake-heal is passed)")
    ap.add_argument("--af-spot", action="store_true", help="Opt-in Wave 24 Custom Spot AF Box XS/XL & Cinema Bars (af_spot_custom_{cp,reticle,menu}_c2_v1, Slot #20; pass --no-wake-heal on Flagship 2F/PAL or Lab modes)")
    ap.add_argument("--legacy-4k", action="store_true", help="Use legacy unconditional outsz2560/ogfile2560 instead of auto-safe multi-format 4K")
    ap.add_argument("--precap", action="store_true", help="Opt-in (requires --no-sleepers): include legacy experimental Pre-Capture (auto-skips precap_timeshift_c2_v1)")
    ap.add_argument("--highfps-scope", action="store_true", help="Opt-in (--mode menus-only): Mode A S35 4K 2.4:1 (3840x1600) @ 50p/60p (highfps_scope_cp + highfps_scope_file + 1600p playback)")
    ap.add_argument("--lab-scope120p", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 22 Non-Licensed 100%% FF 2x2-Binned 2.40:1 CinemaScope (3840x1600) @ 119.88p/100p via Stock FREE XAVC S HD 120p/100p (0 LICENSE_TYPE_4K120P; PRE-FLIGHT: set Movie -> Proxy Recording = OFF)")
    ap.add_argument("--lab-allfps", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 30 Unified All-FPS 3:2 Open Gate (24/25p 12-bit + 29.97p/50/59.94p 11-bit 4K 3:2 + 100/119.88p A4 1080p 3:2 FREE HD + dmmwb4688 + Lab Wake-Heal; PRE-FLIGHT: Proxy Recording = OFF)")
    ap.add_argument("--lab-6k30p-scope", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC): Wave 31 12-Bit Unbinned 6K (5760x2400) 2.40:1 CinemaScope @ 29.97p (+12.234 ms, dmmwb4688 + play57proxy_c2_v2 + Lab Wake-Heal; PRE-FLIGHT: Proxy Recording = OFF)")
    ap.add_argument("--lab-sq240p", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 32 True 239.76p 10x NTSC (1280x544) & 200p 8x PAL (1280x720) V-ROI S&Q + Normal Slow-Mo at 0 overclock + S&Q 10-bit 4:2:2 (sq240p_cp + sq240p_file + Lab Wake-Heal; PRE-FLIGHT: Proxy Recording = OFF)")
    ap.add_argument("--lab-og1080-hfr", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 24 1080p 3:2 Open Gate (1920x1280) @ 50p / 59.94p / 100p PAL (og1080_hfr_cp + og1080_hfr_file)")
    ap.add_argument("--lab-og1080-120p", action="store_true", help="Opt-in Lab R&D (--mode menus-only): Wave 32 Dual-Geometry 1080p 3:2 Open Gate (1920x1280) @ 119.88p NTSC (95.54%%-FF 0-overclock) & 100p PAL (100.00%%-FF, 0E/0W Oracle, strictly FREE HD 120p/100p)")
    ap.add_argument("--lab-gate3-pal50", action="store_true", help="Opt-in Lab R&D (--mode menus-only --pal): Wave 24 Gate 3 Mode B PAL 50p 28-Blk 12-bit 2.40:1 CinemaScope (gate3_pal50_12b_cp + gate3_pal50_12b_file)")
    ap.add_argument("--lab-og30p-4k", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC): Wave 27 Full-Frame 4K 3:2 Open Gate (3840x2560) @ 29.97p (+20.96 ms, ZERO V-ROI, 0E/0W Oracle)")
    ap.add_argument("--lab-scope30p-12b", action="store_true", help="Opt-in Lab R&D (--mode menus-only, NTSC): Wave 27 Full-Frame 12-bit Unbinned 4K 2.40:1 CinemaScope (3840x1600) @ 29.97p (+12.23 ms, Gate 3 V-ROI bench lab mode)")
    ap.add_argument("--no-ff60p", action="store_true", help="Skip silicon-proven Gate 1 Uncropped FF 4K 60p (ff60p_base_c2_v1) + Cinema Lab live toggle (ff60p_menu_c2_v1)")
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
                    help="Level 36 READ-ONLY check/telemetry of one applied Level 37 menu, or 'all' to run all 30 Wave 32 L36 checks in ONE USB session (writes nothing to camera RAM). "
                         "Combine with --selftest (simulated), nothing (dry run) or --go (live USB)")
    ap.add_argument("--putback", action="store_true", help="Reverse-order RAM put-back (L38 -> L20 -> L17 -> L14 -> L6) restoring stock bytes cleanly in ONE USB session; combine with --selftest, dry-run, or --go")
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
                      "Main Control Cinema UX v2: Main 1 (1,16) & Main 2 (2,17) Cinema Scopes + Stills (1,19) Open Gate + distinct 70x60 icons + Big6/Fn/Custom Key")
    SLEEPER_STEP = (19, "sleeper_pack_c2_v1", CUSTOM_PINS[(19, "sleeper_pack_c2_v1")], "level1920",
                    "14 Non-Licensed Sleepers (Wave 11): dead MonOffDurRec removed, Shoot Timing Display Stills-only gated, 16:9 Marker, Preset Focus/Zoom, Face Mem, WB Size, Audio Vol 0-5, Vert HUD, Power OFF w/ Mon, Top Image, Index 12/25, Touch PB-Only")
    BATTERY_STEP = (19, "battery_ui_c2_v1", CUSTOM_PINS[(19, "battery_ui_c2_v1")], "level1920",
                    "3rd-Party Battery UI Fix: restore real % display + suppress 0x450 caution nag (keeps charging & thermal safety 100% stock)")
    BIG6_PRO_STEP = (19, "big6_pro_c2_v1", CUSTOM_PINS[(19, "big6_pro_c2_v1")], "level1920",
                     "Big6 Pro UX + Cinema Custom Keys & Fn (Wave 11): Swipe Down on Movie Fn + 1-button HOME Custom Key + Swipe-Up dismiss, Preset Focus/Zoom 1..5, Audio Vol")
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
                       "1:1 Standby Punch-In ('1:1 ON · HALF-SHUTTER/C2 EXIT') + Closed-Loop A<->B Focus Rack + Hyperfocal Lock + AF Limiter (Wave 28)")
    CINEMA_LAB_MP_STEP = (19, "cinema_lab_c2_v1", CUSTOM_PINS[(19, "cinema_lab_c2_v1")], "level1920",
                          "Wave 32 2-Group 'Cinema Lab' Hub static tables (G01 Video gid=63 15 items + G02 Tools gid=65 18 items = 33 tools, Cont008=18 <= 18, ZERO >20 SEGV)")
    CINEMA_LAB_LABEL_STEP = (37, "cinema_lab_label_c2_v1", CUSTOM_PINS[(37, "cinema_lab_label_c2_v1")], "level3638",
                             "Wave 32 2-Group 'Cinema Lab' Hub 53 ASLR pointers & 4-slot runtime labelizer (activates LAST, hides FIRST)")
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
                      "Accelerated 9-Mode Stills Film FX (Wave 19): -O2 hot TU + 16-bit NEON Loeffler IDCT/FDCT + 3-core affinity + reusable stage pool + seqlock ghost")
    PIXEL_SHIFT_STEP = (37, "pixel_shift_c2_v1", CUSTOM_PINS[(37, "pixel_shift_c2_v1")], "level3638",
                        "Wave 21.3 100% Volatile Zero-NVRAM Pixel Shift Multi Shooting (MID 0x130, 4/16 Shots + 18 Interval Sub-Rows, fail-closed Backup map+RB-tree guard)")
    SD_SPEED_UNLOCK_STEP = (19, "sd_speed_unlock_c2_v1", CUSTOM_PINS[(19, "sd_speed_unlock_c2_v1")], "level1920",
                            "Wave 24 SD UHS-I / V30 / V60 / V90 Speed Class Unlock (dual libmpr.so + appFw.so 0x01655fa0; C4/V10/FAT32 stays safely blocked)")
    DIGITAL_SLATE_STEP = (37, "digital_slate_c2_v1", CUSTOM_PINS[(37, "digital_slate_c2_v1")], "level3638",
                          "Wave 24 Digital TC Slate + Hardware Speaker Sync Beep + On-Set JSON Sidecar (Slot #16, 0x0A7, 0 B cave)")
    LCD_D65_CAL_STEP = (37, "lcd_d65_cal_c2_v1", CUSTOM_PINS[(37, "lcd_d65_cal_c2_v1")], "level3638",
                        "Wave 24 Rear LCD D65 Studio & Warm Cinema Calibration (Slot #17, 0x138, 0 B cave, Rear LCD Panel-0 23-slot LUTs only)")
    PRECAP_TIMESHIFT_STEP = (37, "precap_timeshift_c2_v1", CUSTOM_PINS[(37, "precap_timeshift_c2_v1")], "level3638",
                             "Wave 24 Native CP Pre-Capture Timeshift (Slot #18, 0x29A, 0 B cave, 0.3s..1.0s S1/AF-ON 500-node RAM ring)")
    EVF_DEBOUNCE_MP_STEP = (19, "evf_auto_debounce_cave_c2_v1", CUSTOM_PINS[(19, "evf_auto_debounce_cave_c2_v1")], "level1920",
                            "Wave 24 EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce AP RX cave (0x01655e00, hooks 0x25fbaf4/0x268cd88/0x268cf14)")
    EVF_DEBOUNCE_PB_STEP = (37, "evf_auto_debounce_c2_v1", CUSTOM_PINS[(37, "evf_auto_debounce_c2_v1")], "level3638",
                            "Wave 24 EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce + LCD-Only Lock Menu (Slot #19, 0x02B)")
    AF_SPOT_CP_STEP = (16, "af_spot_custom_cp_c2_v1", CUSTOM_PINS[(16, "af_spot_custom_cp_c2_v1")], "level1617",
                       "Opt-In Wave 24 Custom Spot AF Box XS/XL & Cinema Bars CP hooks (W23_AF_BOX_REG 0x00115840)")
    AF_SPOT_RETICLE_STEP = (19, "af_spot_custom_reticle_c2_v1", CUSTOM_PINS[(19, "af_spot_custom_reticle_c2_v1")], "level1920",
                            "Opt-In Wave 24 Custom Spot AF AP Reticle RX cave (0x01655f00, hook 0x251c754)")
    AF_SPOT_PB_STEP = (37, "af_spot_custom_c2_v1", CUSTOM_PINS[(37, "af_spot_custom_c2_v1")], "level3638",
                       "Opt-In Wave 24 Custom Spot AF Box XS/XL & Cinema Bars Menu (Slot #20, 0x43F)")
    CINEMA_TEXTURES_STEP = (37, "cinema_textures_c2_v1", CUSTOM_PINS[(37, "cinema_textures_c2_v1")], "level3638",
                            "Wave 25 ARRI-Style Optical Cinema Textures (Slot #21, 0x0454, decoupled YKNR/CAMNRS/LFNR/YAP; CCNR/EVF untouched, 0 B cave)")
    ASTRO_MACRO_LAB_STEP = (37, "astro_macro_lab_c2_v1", CUSTOM_PINS[(37, "astro_macro_lab_c2_v1")], "level3638",
                            "Wave 25 Astro & Macro Lab (Slot #22, 0x0057: >30s CP Bulb Intervalometer + DoF A->B Focus Stacker + 650nm Star HFR Meter, 0 B cave)")
    FILM_FX_LIVE_STEP = (37, "film_fx_live_c2_v1", CUSTOM_PINS[(37, "film_fx_live_c2_v1")], "level3638",
                         "Wave 26 Live Film FX (Slot #23, 0x0110: Real-Time ARM64 NEON Wide-Radius Halation + 35mm Grain Preview, 0 B cave, DMYL yield)")
    MOTION_LAB_STEP = (37, "motion_lab_c2_v1", CUSTOM_PINS[(37, "motion_lab_c2_v1")], "level3638",
                       "Wave 27 Motion Lab (Slot #25, 0x044B: Zero-ND Smooth Reflection NEON Stacker + Holy-Grail Exposure-Ramping Timelapse + Focus HyperTL, 0 B cave, 0 B CP)")
    IMOLA_MASTER_STEP = (19, "imola_cinema_master_c2_v1", CUSTOM_PINS[(19, "imola_cinema_master_c2_v1")], "level1920",
                         "Opt-In Wave 27 Imola2 Hardware Cinema Mastering (av-cam.bin 0x242794 SM_NONE flat 16x16 + RC-table HevcSaoMode=0 & DbfAlpha/Beta=-6; 0 B cave, 0 B CP, Wake-Heal safe)")
    IMOLA_TUNE_GRAIN_STEP = (19, "imola_tune_grain_c2_v1", CUSTOM_PINS[(19, "imola_tune_grain_c2_v1")], "level1920",
                             "Opt-In Legacy Wave 25 Imola2 --tune-grain (prefer --imola-master for true SM_NONE + SAO=0 + DBF=-6)")
    AVCAM_BT_AUDIO_STEP = (19, "avcam_bt_audio_c2_v1", CUSTOM_PINS[(19, "avcam_bt_audio_c2_v1")], "level1920",
                           "Opt-In Wave 28 Relocated av-cam.bin 48 kHz LPCM Bluetooth Wireless Mic Bridge (cave 0x089020, BTAB v1 @ 0x40146BF00, 0 Page-0, 0 B CP)")
    BT_MIC_STEP = (37, "bt_mic_c2_v1", CUSTOM_PINS[(37, "bt_mic_c2_v1")], "level3638",
                   "Opt-In Wave 28 Camera-Side Bluetooth Wireless Mic (G02 Tools, 0x0011: BSA SPP RFCOMM + synced BTAB 0x40146BF00 + auto stale-pairing heal)")
    RAW_STACK_STEP = (37, "raw_stack_c2_v1", CUSTOM_PINS[(37, "raw_stack_c2_v1")], "level3638",
                      "Wave 32 RAW NR Stack v3 NEON (+41.62 dB ghost suppression, 14-bit pack, async flush, atomic rename, G02 Tools #14, 0x043E, 0 B cave)")
    GHOST_OVERLAY_STEP = (37, "ghost_overlay_c2_v1", CUSTOM_PINS[(37, "ghost_overlay_c2_v1")], "level3638",
                          "Wave 30 Continuity Ghost / Onion-Skin + Split-Wipe + Edge-Diff & Live Spot IRE Meter (G02 Tools #15, 0x02A5, 7 dead rows, ARM64 NEON, 0 B cave)")
    PRO_AUDIO_LAB_STEP = (37, "pro_audio_lab_c2_v1", CUSTOM_PINS[(37, "pro_audio_lab_c2_v1")], "level3638",
                          "Wave 31 Pro Audio Lab + Stereo VU/Phase/Scope + 1 kHz Tone + SMPTE ST 12-1 80-bit LTC WAV (G02 Tools #16, 0x03B4, 0 B cave)")
    CINEMA_VITALS_STEP = (37, "cinema_vitals_c2_v1", CUSTOM_PINS[(37, "cinema_vitals_c2_v1")], "level3638",
                          "Wave 31 Cinema Vitals HUD + 2-Axis Level + 48C Thermal Shield + Black-Box CSV (G02 Tools #17, 0x03B7, 0 B cave)")
    CINE_FIZ_CUE_STEP = (37, "cine_fiz_cue_c2_v1", CUSTOM_PINS[(37, "cine_fiz_cue_c2_v1")], "level3638",
                         "Wave 31 4-Point Programmable Cine FIZ Focus Cue Sequencer (G02 Tools #18, 0x03B5, 0 B cave)")
    SESSION_SNAP_STEP = (37, "session_snap_c2_v1", CUSTOM_PINS[(37, "session_snap_c2_v1")], "level3638",
                         "Wave 31 SD-Card Session Snapshot (22-Peer Atomic Save/Restore, G01 Video #14, 0x0170, 0 B cave)")
    HW_CINEMA_CTRL_STEP = (37, "hw_cinema_ctrl_c2_v1", CUSTOM_PINS[(37, "hw_cinema_ctrl_c2_v1")], "level3638",
                           "Wave 32 Hardware Cinema Control: Front Physical REC Tally LED + Auto Bokeh-Safe Hybrid Shutter + Thermal LCD Auto-Dim + Force 120 Hz EVF (G01 Video #15, 0x0174, 0 B cave)")
    VERTICAL_NTSC_STEP = (37, "vertical_ntsc_c2_v1", CUSTOM_PINS[(37, "vertical_ntsc_c2_v1")], "level3638",
                          "Wave 32 Native Vertical Display (Tab 7 G06, 0 NVRAM) + Skip NTSC/PAL Wake-Resume Popup (0x0418, 0 B cave; ordered strictly after sleeper_pack & big6_pro)")
    LANG_UNLOCK_STEP = (37, "lang_unlock_c2_v1", CUSTOM_PINS[(37, "lang_unlock_c2_v1")], "level3638",
                        "Opt-In Wave 31 All-34 UI Language Unlock in Setup -> Language (0x031E/0x059C1A50, 0 NAND, 0 NVRAM)")
    LANG_FORCE_EN_STEP = (37, "lang_force_en_c2_v1", CUSTOM_PINS[(37, "lang_force_en_c2_v1")], "level3638",
                          "Opt-In Wave 31 All-34 UI Language Unlock + 1-Click Force-English (0x031E/0x059C1A50, 0 NAND, 0 NVRAM)")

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
            if not highfps_scope and not lab_scope120p and not lab_allfps and not lab_6k30p_scope and not lab_sq240p and not lab_og1080_hfr and not lab_og1080_120p and not lab_gate3_pal50 and not lab_og30p_4k and not lab_scope30p_12b:
                out.append(FF60P_MENU_STEP)
        if not getattr(args, "no_sd_unlock", False):
            out.append(SD_SPEED_UNLOCK_STEP)
        if not getattr(args, "no_digital_slate", False):
            out.append(DIGITAL_SLATE_STEP)
        if not getattr(args, "no_lcd_cal", False):
            out.append(LCD_D65_CAL_STEP)
        if not getattr(args, "no_precap_timeshift", False) and not args.precap:
            out.append(PRECAP_TIMESHIFT_STEP)
        if not getattr(args, "no_evf_debounce", False):
            out.extend([EVF_DEBOUNCE_MP_STEP, EVF_DEBOUNCE_PB_STEP])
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
        if getattr(args, "bt_mic", False):
            out.extend([AVCAM_BT_AUDIO_STEP, BT_MIC_STEP])
        if not getattr(args, "no_cinema_lab", False):
            out.extend([CINEMA_LAB_MP_STEP, CINEMA_LAB_LABEL_STEP])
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
    if args.mode == "shutter-only":
        steps = [SHUTTER_STEP]
    elif args.mode == "menus-only":
        # dsqmenu_c2_v2 + evffill_c2_v1 do not need lcdfill_c2_v2 and default to Off (0x001157c0 == 0,
        # zero 16:9 stretch), working in Stills & 16:9 Movie -> included in menus-only unless --no-dsq.
        steps = []
        if lab_allfps or lab_6k30p_scope:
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
        if highfps_scope or lab_scope120p or lab_allfps or lab_6k30p_scope or lab_sq240p or lab_og1080_hfr or lab_og1080_120p or lab_gate3_pal50 or lab_og30p_4k or lab_scope30p_12b:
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
            if lab_6k30p_scope and not args.no_play57proxy:
                steps.append(PLAY57PROXY_STEP)
        if not getattr(args, "no_markers_og", False):
            steps.append(MARKERS_OG_STEP)
        if not args.no_dsq:
            steps.append(DSQ_V2_STEP)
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
        if not args.no_battery:
            steps.append(BATTERY_STEP)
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
        elif lab_base or (args.mode == "multi" and not no_ff60p):
            steps.insert(pos, LAB_FF60P_BASE_STEP)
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
        if not args.no_battery:
            steps.append(BATTERY_STEP)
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
    if rec.get("done") != len(tele_steps):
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
    os.chdir(str(KIT_CT6.parents[1]))
    import c2_level_run as P
    import open_gate_apply_c2 as OG
    if args.remove_library:
        OG.REMOVE_LIBRARY = args.remove_library.lower()

    for k, sha in CUSTOM_PINS.items():
        P.PINS[k] = sha

    strict_pins = bool(getattr(args, "strict_pins", False)) and not bool(getattr(args, "allow_local_builds", False))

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
        # Level 36 = read-only check of one applied Level 37 block (verdict + dw[] telemetry); writes nothing to camera RAM.
        P.install()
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
        sys.argv = argv
        P.R.main()
        if args.go:
            raw_path = _newest_ct6_result_file(OG.PRIVATE)
            if raw_path is not None:
                print(f"\n--- Extracted Telemetry ({args.telemetry}) ---")
                for ln in extract_telemetry_lines(raw_path.read_text(encoding="utf8", errors="replace")):
                    print("  " + ln)
        return

    steps = build_plan(args, OG)
    is_putback = bool(getattr(args, "putback", False))
    if is_putback:
        steps = build_putback_plan(steps, P.PINS)
    ensure_custom_copied([(lv, d) for lv, d, *_ in steps], args=args)
    steps = _apply_local_pin_overrides(steps, P.PINS, strict_pins, args)
    family = "PAL" if (args.pal or args.mode in PAL_ONLY_MODES) else "NTSC"
    OG.check_libraries(steps)
    if is_putback:
        print("=" * 78)
        print("SAFE REVERSE PUT-BACK MODE (L38 -> L20 -> L17 -> L14 -> L6, 0 NAND/NVRAM)")
        print("Pre-flight: set STILLS mode, Open Gate=4K 3:2, De-Squeeze=Off, Film Roll=Stock,")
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
    print(f"{plan_tag} ({args.mode}, {family}): {len(steps)} steps in ONE USB session:")
    for i, (lv, design, sha, _, what) in enumerate(steps, 1):
        print(f"  Step {i:2d}: L{lv} {design:24s} [{sha[:12]}...] - {what}")

    if args.selftest:
        c, R, osn = OG.one_session_modules()
        ad = osn.DesignAdapter(R, c, name=f"suite_{args.mode}_{len(steps)}steps")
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
    OG.one_session_apply(steps, P.FIRMWARE, family, clear)
    print("\n" + "=" * 78)
    print(f"ALL {len(steps)} STEPS APPLIED CLEANLY IN ONE USB SESSION!")
    if getattr(args, "lab_scope120p", False):
        fps_sel = "100p 100M (PAL)" if family == "PAL" else "120p 100M (NTSC)"
        print(f"[!] PRE-FLIGHT REMINDER: Confirm Movie -> Proxy Recording = OFF before selecting XAVC S HD -> {fps_sel}.")
    elif getattr(args, "lab_allfps", False):
        print("[!] PRE-FLIGHT REMINDER: Confirm Movie -> Proxy Recording = OFF before recording Unified All-FPS 3:2 Open Gate (50/60p or 100/120p).")
    elif getattr(args, "lab_sq240p", False):
        print("[!] PRE-FLIGHT REMINDER: Confirm Movie -> Proxy Recording = OFF before selecting XAVC S HD 120p/100p or S&Q 120/100fps (239.76p 10x / 200p 8x).")
    print("=" * 78)


if __name__ == "__main__":
    main()
