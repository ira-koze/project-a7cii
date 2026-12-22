# Tools, Freestanding Sources & Verification Suite

This directory contains all original open-source Python builders, freestanding ARM64 / ARMv7 Thumb-2 C and assembly sources, linker scripts, pure-C host unit tests, the 1-session USB suite launcher, and the offline verification auditors for **Sony ILCE-7CM2 (a7C II, Ver. 2.01)**.

> **No proprietary Sony binaries or firmware-derived headers are stored here.** Every `.so` helper, `expected_*.h` header, `og_menu_pool_{ntsc,pal}.h` pool table, `scope_osd_*.h` header, and `cp_stock880_lzss.h` blob is generated locally from your own official Ver. 2.01 `BODYDATA.DAT` unpacked via `fwtool.py` (see [`docs/FIRMWARE_EXTRACTION.md`](../docs/FIRMWARE_EXTRACTION.md)).

## Directory Structure

```text
tools/
├── apply_a7cii_suite.py          # Single-USB-session RAM-only launcher & simulated-camera selftest runner (9 modes, 142 pins, Wave 15 Lab flags)
├── push_mlut_cube.py             # Wave 15 single-shot volatile RAM .cube MLUT USB pusher (0 /usr/data/lut writes)
├── ipsx_cube_compiler.py         # Bit-exact 17^3/33^3 .cube -> Sony IPSX 48,128 B LUT compiler
├── audit_all_collisions.py       # 62-module real-firmware stock-byte truth + 25-profile collision, clab_rel_ptrs, runtime DMA/BSS & .rela.dyn auditor
├── dump_wave10_telemetry.py      # Read-only 1-session L36 telemetry dumper (11 Wave 15 menus) + OG/XPAN/Film Rolls/MLUT/Focus Rack decoder
├── verify_all_modes.py           # Disassembly verifier + 40-profile simulated-camera selftest, 28 conflict guards & 14 L36 checks
├── verify_og_multi_wave4.py      # Wave 4-15 80-.so binary parity, relocation & cross-suite collision audit (12 L37 menus + High-FPS/FF 60p)
├── verify_nvram_persistence_c2.py # 10-suite binary verifier for BK4/BKID NVRAM persistence & donor-leaf audit
├── run_scope_probe.py            # Standalone zero-write Level 31 hardware scope probe USB runner
├── parse_scope_probe.py          # Offline VPH / MLUT / libObj OffBitmap capture decoder & GO/NO-GO verifier
├── builders/                     # Reproducible Python builders (cross-compile via ziglang + Capstone checks)
│   ├── build_mode_a_and_og_w15.py        # L16/17/19/20 Wave 15 Unified og_multi_*_w15 + Mode A High-FPS 4K 2.4:1 + Mode C 3:2 OG 60p
│   ├── build_modes_b_c_base.py           # L16/17 Wave 15 Opt-In Lab R&D Mode B (PAL 50p 95%-FF), Mode C (FF 3.5K->4K 60p) & 0x0b20 Baseline
│   ├── camcore_synth.py                  # Wave 15 IMX710 CamCore/SPI/ZpdOpb synthesis helpers for Mode B/C/Baseline
│   ├── build_frame_guides_v1.py          # L36/37/38 Wave 15.2 Dual-Aspect Cinema Frame Guides, 6-step NEON Matte & Master 23-Grid Composition Atlas (0x166)
│   ├── build_cinema_lab_v1.py            # L19/20 & L36/37/38 Wave 15.2 "Cinema Lab" Main-Menu Hub (13 children incl. 0x166) + ASLR pointers + runtime labelizer
│   ├── build_film_recipes_v1.py          # L36/37/38 Wave 15 9 Atomic Fuji/Leica/Kodak Film Recipes
│   ├── build_mlut_ram_v1.py              # L36/37/38 Wave 15 16-Slot Live S-Log3 33^3 RAM MLUT Selector + USB template builder
│   ├── build_focus_rack_v1.py            # L36/37/38 Wave 15 1:1 Punch-In + Closed-Loop A<->B Focus Rack
│   ├── build_og_multi_cp_v1.py           # L16/17 Wave 4 Unified 4-Mode Data-Driven cpapp (Off/4K/5.7K/6.9K, NTSC + PAL)
│   ├── build_og_multi_file_v1.py         # L19/20 Wave 4 Unified 4-Mode Data-Driven av-cam + libmpr (NTSC + PAL)
│   ├── build_og_menu_v1.py               # L36/37/38 Wave 6 Live Open Gate Switcher (didx=0x09a, CID 0x3975, Stills Fn/CK, NTSC + PAL)
│   ├── build_scope_osd_v1.py             # L36/37/38 Wave 6 Live Hardware Cinema Scopes OSD (Waveform/False Color/Histogram/Vectorscope)
│   ├── build_scope_probe_v1.py           # L31 Wave 5 Zero-Write Hardware Scope Probe
│   ├── build_cinema_pro_pack_v1.py       # L19/20 Wave 5 Cinema Pro Pack (13 verified hidden Sony Pro cinema/workflow gems)
│   ├── build_frontier_cinema_v1.py       # L19/20 Wave 6 Frontier Cinema Breakthroughs Pack
│   ├── build_bitrate_4k_pro_v1.py        # L19/20 Wave 6 Opt-In 4K Pro Bitrate RC boost (av-cam.bin pure data, 4k & menus-only)
│   ├── build_cp_safe_v3.py               # L16/17 Wave 3 S&Q/TL/0x880-Safe 4K, 5.7K & 6.9K cpapp-b.bin (NTSC + PAL)
│   ├── build_og57_69_cp_safe_v1.py       # Local LZSS generator for cp_stock880_lzss.h & cp_split880_stub.bin (from your cpapp-b.bin)
│   ├── build_ogfile2560_safe_v3.py       # L19/20 Wave 3 S&Q/TL-Safe Dual-Res 4K + 1080p 3:2 (L5.1) av-cam.bin + libmpr.so (NTSC + PAL)
│   ├── build_ogfile57_69_safe_v2.py      # L19/20 Wave 3 S&Q/TL-Safe 5.7K + 1080p (L5.1) & 6.9K av-cam.bin + libmpr.so (NTSC + PAL)
│   ├── build_beyond_proxy_v1.py          # L19/20 Proxy-safe 6.1K / 6.5K / 5.7K-4:3 PAL encoders
│   ├── build_play2560_v2.py              # L19/20 Universal 4K (2560) + 1080p (1280) level_idc & libmpr playback gates
│   ├── build_avdec_og_v2.py              # L19/20 Data-only Imola2 decoder table (4096x2560 dpb=6 + 1920x1280 dpb=3)
│   ├── build_play57proxy_v2.py           # L19/20 Instant Proxy Playback Redirect v2 (video-only DecStart + no-proxy guard)
│   ├── build_shutter_dial_v22.py         # L19/20 Wave 6 Shutter Angle v22 async-safe closed-loop sync (supersedes v21)
│   ├── build_fx3_pack_v3.py              # L19/20 Wave 6 Clean FX3 + Film Look Pack v3 (supersedes v2)
│   ├── build_big6_home_v2.py             # L19/20 Native Big6 Home Screen (scr7286_0001) + Swipe Down visibility
│   ├── build_big6_pro_v1.py              # L19/20 Big6 Pro UX (1-button HOME key, Swipe Up dismiss, 16 Cinema Fn/CK items)
│   ├── build_cineei_v1.py                # L16/17 cpapp-b.bin Dual Native ISO 800/3200 + BaseSens gates (cineei_cp_c2_v1)
│   ├── build_cineei_v4.py                # L19/20 appFw.so Wave 4 Cine EI v4 (0x34efc24 chokepoint, 20 .set/.act clamps, Still guard, StopEV)
│   ├── build_main_control_v2.py          # L19/20 Wave 6 Main Control Cinema UX v2 (supersedes v1)
│   ├── build_sleeper_pack_v1.py          # L19/20 15 Verified Non-Licensed Cinema/AF/Utility Sleepers
│   ├── build_precapture_v1.py            # L19/20 Opt-in R&D Pre-Capture UI probe (requires --no-sleepers)
│   ├── build_battery_ui_v1.py            # L19/20 3rd-Party Battery % Restore + 0x450 Caution Nag Fix (zero safety edits)
│   └── verify_safe_57_69_v1.py           # Exhaustive Auto-Safe 5.7K/6.9K verifier
├── src/                          # Freestanding ARM64 & ARMv7 Thumb-2 C, ASM, headers, and linker scripts (0 B .data/.bss)
│   ├── shutter_dial_v22.c / .ld (and v21)
│   ├── big6_home_v1.c / .ld
│   ├── cineei_logic.c / cineei_stubs_v3.{c,ld} / cineei_stubs_v4.{c,ld}
│   ├── main_control_v2.c / .ld (and v1)
│   ├── og_height_resolver_v3.c / .ld / og_libmpr_trampolines_v3.S
│   ├── og_57_69_resolver_v2.c / .ld / og_57_69_trampolines_v2.S
│   ├── og_multi_resolver_v1.c / .ld / og_multi_trampolines_v1.S
│   ├── og_menu_block.c               # Freestanding Wave 6 Level 37 4-mode Open Gate switcher block
│   ├── scope_osd_block.c / scope_osd_loader.c  # Freestanding Wave 6 Level 37 Live Hardware Cinema Scopes OSD
│   ├── scope_probe_c2_v1.c           # Freestanding Wave 5 Level 31 Zero-Write Hardware Scope Probe
│   ├── waveform_fc_core.h / .c       # Freestanding Waveform / False Color / Histogram / Vectorscope render core
│   ├── cp_split880_stub.c / .ld
│   ├── play57proxy_v2.h / .c / _tramp.S / .ld / _reopen.S / _reopen.ld
│   └── og_toggle_ref.h / .c          # Pure-C reference state machine for Level 37 in-camera Open Gate toggle
└── tests/                        # Pure-C host unit tests (-O2 -Wall -Wextra -Werror, zero camera required)
    ├── test_shutter_dial_v22.c (+ sony_4b84510_table.inc, and v21)
    ├── test_cinema_pro_pack_v1.c     # 4,446 checks
    ├── test_frontier_cinema_v1.c / test_bitrate_4k_pro_v1.c
    ├── test_fx3_pack_v3.c / test_main_control_v2.c (and v1)
    ├── test_scope_osd_v1.c / test_scope_probe_v1.c / test_waveform_fc_core.c
    ├── test_l16_batch_dma.c
    ├── test_big6_home_v1.c / test_big6_pro_v1.c
    ├── test_cineei_logic.c / test_cineei_stubs_v3.c / test_cineei_stubs_v4.c
    ├── test_og_height_resolver_v3.c / test_og_57_69_resolver_v2.c
    ├── test_og_multi_cp_v1.c / test_og_multi_resolver_v1.c / test_og_menu_v1.c
    ├── test_cp_safe_v3.c / test_cp_safe_57_69_v1.c
    └── test_play57proxy_v2.c / test_og_toggle_ref.c
```

## Prerequisites for Local Builds & Tests

1. **Python 3.11+** with `capstone` and `ziglang` installed (`pip install capstone ziglang`).
2. **Unpacked official Ver. 2.01 firmware** under `$A7CII_MOD_ROOT/unpacked_201/firmware.tar_unpacked/0700_part_image/dev/` (unpacked from your own Sony `BODYDATA.DAT` — SHA-256 `eb4943e6099754d64deaef5047942e9bfe258f232d0b7bc39fa23b3cd10e1e31`).
3. **Upstream Open Gate runner kit** (`a7cii-open-gate-test` / `a7cii-open-gate-kit-v1` derived from `ArcaneLantern/a7iv-open-gate-test` providing `helper/readcheck.c`, `c2_level_run.py`, `one_session.py`, and base sensor steps `dmmwb4688_c2_v1`, `ogsq_c2_v1`, `lcdfill_c2_v2`, `dsqmenu_c2_v1`).

## Running Standalone Host Unit Tests (Zero Firmware Required)

Pure-logic C modules compile and execute directly on any x86-64/ARM64 host with `zig cc` (or `gcc`/`clang`):

```bash
# Example: Shutter Angle v22, Main Control v2, Dual-Res & 5.7K/6.9K resolvers, Proxy Redirect v2, Waveform/False Color
python -m ziglang cc -O2 -Wall -Wextra -Werror -Itools/src -Itools/tests tools/tests/test_shutter_dial_v22.c -o test_shutter_v22.exe && ./test_shutter_v22.exe
python -m ziglang cc -O2 -Wall -Wextra -Werror -DHOST_TEST -Itools/src tools/tests/test_main_control_v2.c tools/src/main_control_v2.c -o test_main_v2.exe && ./test_main_v2.exe
python -m ziglang cc -O2 -Wall -Wextra -Werror -Itools/src tools/tests/test_og_height_resolver_v3.c tools/src/og_height_resolver_v3.c -o test_og4k.exe && ./test_og4k.exe
python -m ziglang cc -O2 -Wall -Wextra -Werror -Itools/src tools/tests/test_og_57_69_resolver_v2.c tools/src/og_57_69_resolver_v2.c -o test_og57.exe && ./test_og57.exe
python -m ziglang cc -O2 -Wall -Wextra -Werror -Itools/src tools/tests/test_play57proxy_v2.c tools/src/play57proxy_v2.c -o test_proxy.exe && ./test_proxy.exe
python -m ziglang cc -O2 -Wall -Wextra -Werror -Itools/src tools/tests/test_og_toggle_ref.c tools/src/og_toggle_ref.c -o test_og_toggle.exe && ./test_og_toggle.exe
python -m ziglang cc -O2 -Wall -Wextra -Werror -Itools/src tools/tests/test_waveform_fc_core.c tools/src/waveform_fc_core.c -o test_wfm.exe && ./test_wfm.exe
python -B tools/parse_scope_probe.py --selftest
```

## Full Verification Gate (With Local Unpacked Firmware & Kit)

Set `A7CII_MOD_ROOT` to your local workspace root containing `unpacked_201/`, `a7cii-open-gate-test/`, and `a7cii-open-gate-kit-v1/`, then run:

```bash
# 1. Verify 100% real-firmware stock-byte truth + 0 collisions + 0 .rela.dyn overlaps across all 24 profiles (62 modules)
python -B tools/audit_all_collisions.py

# 2. Verify cave disassembly + run all 37 Wave 15 one-session simulated-camera selftests + 25 conflict guards + 14 L36 checks
python -B tools/verify_all_modes.py

# 3. Verify Wave 4-15 80-.so parity, relocation & cross-suite collisions (12 L37 menus + W15 High-FPS/FF 60p)
python -B tools/verify_og_multi_wave4.py

# 4. Verify all 12 BK4 profiles, NVRAM persistence paths, and Level 37 Open Gate toggle donor leaf (10/10 suites)
python -B tools/verify_nvram_persistence_c2.py

# 5. Verify Wave 15 single-shot USB .cube MLUT compiler & template pusher (offline, 0 USB)
python -B tools/push_mlut_cube.py --selftest
```

See [`docs/MEMORY_MAP_AND_VERIFICATION.md`](../docs/MEMORY_MAP_AND_VERIFICATION.md) for the exact RX cave maps, guard invariants, and audit methodology.
