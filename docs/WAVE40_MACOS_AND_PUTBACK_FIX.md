# Wave 40 — macOS Apple Silicon Mach-O `HOST_TEST` Fix, Studio Hub macOS Hardening & `--putback` Failure Audit

**Track:** `w40-macos-build-fix` (Project a7C II v40.0 — P0 Community Blockers)
**Target Environment Reproduced:** macOS Apple Silicon (`aarch64-macos`), Python 3.14.0, `ziglang 0.17.1`, Sony ILCE-7CM2 (Ver. 2.01).

---

## 1. Community Bug #1: macOS Apple Silicon `HOST_TEST` Mach-O Build Failures

### Root Causes Found Across the Repository
1. **Unguarded ELF-only `__attribute__((section(".text...")))` (70 C files repo-wide):**
   - Starting with the reported crash at `tools/src/cp_split880_stub.c:36` (`__attribute__((section(".text.entry"), used))`), Mach-O (`aarch64-macos` / `x86_64-macos`) rejects single-component ELF section names because Mach-O requires `"__SEGMENT,__section"` with a comma.
   - Across `tools/src/`, **53 non-conflicting files (150 section sites)** and **15 peer-owned Wave 40 files** had unguarded ELF `section(...)` attributes (many block files guarded `.text.0hdr` with `#ifndef HOST_TEST` but left `.text.1avail`..`.text.7putback` unguarded).
   - Additionally, 4 active builders (`build_shutter_dial_v22.py`, `build_ogfile2560_safe_v3.py`, `build_ogfile57_69_safe_v2.py`, `build_cineei_v1.py`) invoked host `ziglang cc` **without `-DHOST_TEST`** (and `test_shutter_dial_v22.c` did not `#define HOST_TEST`). Guarding sections with `#if !defined(HOST_TEST) && !defined(__APPLE__)` (preserving `used`/`noinline`/`aligned(...)` in `#else`) AND adding `-DHOST_TEST` in those builders provides double-layered protection while keeping camera AArch64/Thumb-2 ELF output **100% bit-for-bit identical**.
2. **Apple Silicon (`__aarch64__` + `__APPLE__`) Runtime Crash Traps in Host Tests:**
   - On x86_64 Windows/Linux, `#ifdef __aarch64__` is only true inside WSL2 `qemu-aarch64-static` (Linux AArch64). On **Apple Silicon Macs**, `__aarch64__` IS true natively during host tests while `__linux__` is FALSE!
   - **7 test suites** used `#ifdef __aarch64__` without `&& defined(__linux__)`:
     - `tools/tests/test_session_snap_v1.c` (L100, L119, L129, L155, L232, L270): executed raw **Linux AArch64 `svc #0` syscalls** (`SYS_mkdirat=34`, `SYS_openat=56`, etc.) directly on XNU macOS!
     - `tools/tests/test_af_spot_custom_v1.c`, `test_evf_auto_debounce_v1.c`, `test_proxy_autogate_v1.c`, `test_avcam_bt_audio_v1.c` (plus peer-owned `test_swipe_clean_ui_v1.c` & `test_bt_earbud_mic_v1.c`): attempted to include QEMU-only `*_cave_bytes.h` headers and execute `mmap(PROT_READ|PROT_WRITE|PROT_EXEC)` caves (rejected by Apple Silicon W^X `MAP_JIT` enforcement).
   - Fixed all 5 non-conflicting tests to `#if defined(__aarch64__) && defined(__linux__)` and notified peer track owners on board `#336`.
3. **OS-Specific Header Bugs Breaking macOS Host Compiles:**
   - `tools/tests/test_stills_fx_v1.c:46-47,305,314`: `#include <sys/syscall.h>` and `#include <linux/futex.h>` + `syscall(SYS_futex, ...)` compiled on non-Windows (including macOS). Guarded with `#elif defined(__linux__)` with a clean POSIX `sched_yield()` fallback for macOS.
   - `tools/tests/test_motion_lab_v1.c:26-32,191-195,336`: used `#if defined(__linux__) ... #else #include <direct.h> / _mkdir()`, which broke macOS (`!__linux__ && !_WIN32`). Fixed to `#if defined(_WIN32)` vs POSIX `#else`.
4. **`build_cp_safe_v3.py` & Active Builders Respecting `A7CII_SKIP_HOST_TESTS` + `-B` + `_paths` Overrides:**
   - `tools/builders/build_cp_safe_v3.py` previously ignored `_paths.skip_host_tests()` (so even `--skip-host-tests` crashed on macOS!), ignored `_paths.HELPER_DIR`/`_paths.HELPER_C2_DIR`/`_paths.DESIGNS_DIR`, and omitted `-B`. Fixed in `build_cp_safe_v3.py`, `build_shutter_dial_v22.py`, `build_ogfile2560_safe_v3.py`, `build_ogfile57_69_safe_v2.py`, `build_cineei_v1.py`, and `build_scope_probe_v1.py`.
5. **`ziglang 0.17.1` `-fsyntax-only` Cache-Rename Bug & Parallel Cache Isolation:**
   - `ziglang 0.17.1` fails on `zig cc -fsyntax-only` with `error: failed to rename '...o' into '.../zig/o/...': FileNotFound` because Zig expects an emitted object file to cache. Always use `-c -o <tmp.o>` instead of `-fsyntax-only`.
   - `tools/setup_workspace.py` now isolates per-builder `ZIG_LOCAL_CACHE_DIR` (under `.build_work/_zig_local_cache/<builder>`) and sets a shared `ZIG_GLOBAL_CACHE_DIR` when unset, eliminating parallel `--jobs > 1` cache rename races on macOS APFS and Windows NTFS.
   - `setup_workspace.py` also sets `sys.dont_write_bytecode = True`, reports host platform (`Darwin arm64`, Python version, `ziglang` version) in `--check`, prints the exact `.venv` Python path in next-step hints, and displays a concise macOS Studio Hub launch/quarantine hint.

### Automated Regression Guard
- Created **`tools/tests/test_macos_macho_compile.py`**:
  - **Gate 1 (Static Preprocessor-Aware ELF Section Guard):** scans every `.c`/`.h` in `tools/src/` and `tools/tests/` for unguarded single-component ELF `section("...")` attributes (runs even in GCC-only CI without `zig`).
  - **Gate 2 (Static Apple Silicon & OS Header Portability Guard):** rejects unguarded `<linux/...>`, `<sys/syscall.h>`, `<direct.h>`, and `#ifdef __aarch64__` blocks invoking Linux `svc #0` / `PROT_EXEC` caves without `defined(__linux__)`.
  - **Gate 3 (Real `aarch64-macos` Cross-Compile & Link Sweep):** compiles host-testable C files to real 64-bit Mach-O `.o` objects (`zig cc -target aarch64-macos -DHOST_TEST=1 -c -o <tmp.o>`) and links `test_cp_safe_v3.c` + `cp_split880_stub.c` under `-O2 -Wall -Wextra -Werror`, asserting 64-bit Mach-O magic (`cf fa ed fe`).

### Peer-Owned Wave 40 Files Flagged on Board (`#336`)
Per disjoint track ownership, these were NOT modified by `w40-macos-build-fix` and were posted to their respective owners in `#336`:
- **`w40-fsys-pshift-sfx`:** `pixel_shift_block.c` (L603,627,656,701), `pro_audio_lab_block.c` (L1173), `raw_stack_block.c` (L198,1787), `shutter_sound_block.c` (L1229).
- **`w40-frontier-menus`:** `cinema_lab_block.c` (L205), `wifi_gallery_block.c` (7 sites), `anamorphic_ibis_block.c` (7), `bt_a2dp_mon_block.c` (7), `bt_earbud_mic_block.c` (7), `field_triggers_block.c` (7), `srt_stream_block.c` (7), `vintage_lens_block.c` (7), plus `test_bt_earbud_mic_v1.c` (L20,589,772 `#if defined(__aarch64__)` -> `&& defined(__linux__)`).
- **`w40-livefx-swipe-icons`:** `film_fx_live_block.c` (L1408), `focus_hold_block.c` (L123,938), plus `test_swipe_clean_ui_v1.c` (L14,242,583,592 `#ifdef __aarch64__` -> `#if defined(__aarch64__) && defined(__linux__)`).
- **`w40-arcade-all-polished`:** `arcade_optin_block.c` (L1196).

---

## 2. Community Bug #2: Studio Hub App / Web Launch Reliability on macOS

### Root Causes Found
1. **`apps/studio_hub/launcher.py` (Fixed Directly):**
   - `webbrowser.open(url)` on macOS uses Python stdlib `MacOSXOSAScript` (`osascript -e 'open location ...'`), which silently fails under macOS Sequoia/Sonoma/Tahoe Automation TCC restrictions or inside windowed `.app` bundles with redirected stdio. **Fix:** prefer native LaunchServices `/usr/bin/open <url>` directly on `darwin`, falling back to `webbrowser.open(url)`.
   - `threading.Timer(0.35, ...)` raced HTTP server startup without verifying loopback readiness. **Fix:** added `_wait_for_server()` active loopback TCP readiness poll before launching PyWebView or opening the browser.
   - `_pick_port()` used `SO_REUSEADDR=1` (causing BSD/macOS false-positive bind when another service held `*:8765`) and had a TOCTOU window before `S.create_server()`. **Fix:** removed `SO_REUSEADDR` from port probing and added `_bind_server()` with automatic fallback to ephemeral port `0` on `OSError`.
   - PyWebView failures on macOS Python 3.14 (missing PyObjC/Cocoa/WebKit wheels or non-framework Python) failed silently. **Fix:** logs concise fallback notice, supports `STUDIO_HUB_BROWSER=1`, flushes stdout immediately, and falls back seamlessly to the browser.
   - Finder-launched `.app` bundles inherit a minimal `PATH` without Homebrew. **Fix:** `_bootstrap_macos_env()` adds existing `/opt/homebrew/bin`, `/usr/local/bin`, `/opt/homebrew/lib`, and `/usr/local/lib` to `PATH` and `DYLD_FALLBACK_LIBRARY_PATH`.
2. **`apps/studio_hub/build_macos.sh` (Read-Only Audit — Action Required for `integrator-v40`):**
   - `build_macos.sh` builds `Project-a7CII-Studio-Hub.app` with PyInstaller `--windowed` **without ad-hoc code signing**. On Apple Silicon (`arm64`), macOS AMFI/Gatekeeper kills unsigned or modified arm64 Mach-O bundles (`SIGKILL Code Signature Invalid`) or reports `"App is damaged"` when `com.apple.quarantine` is present.
   - **Exact Fix for `integrator-v40` in `apps/studio_hub/build_macos.sh` (right after line 83):**
     ```bash
     # Apple Silicon arm64 requires at least an ad-hoc Mach-O signature to launch without SIGKILL
     if command -v codesign >/dev/null 2>&1; then
         echo "Ad-hoc signing ${DIST_DIR}/Project-a7CII-Studio-Hub.app ..."
         codesign --force --deep --sign - "${DIST_DIR}/Project-a7CII-Studio-Hub.app"
     fi
     ```
     And print: `If downloaded from the web, clear quarantine before first open: xattr -cr Project-a7CII-Studio-Hub.app`.

---

## 3. Real-Silicon Forensic Audit: Why `apply_a7cii_suite.py --putback` Fails (and Exact Fix for `integrator-v40`)

> **User report:** *"i tried putback bu it failed so i jsut pulled battery"*
> **Read-only audit of:** `tools/apply_a7cii_suite.py`, `one_session.py`, `open_gate_apply_c2.py`, `ct6_level1_run.py`, `helper/readcheck.c`, `helper/expected_words_*.h`, `helper_pp/expected_pb_*.h`.

### Confirmed Root Causes (All 6 Verified in Code)

1. **Zero-Tolerance Abort on First Refusal (`apply_a7cii_suite.py:2725` -> `open_gate_apply_c2.py:348` -> `one_session.py:193-205`):**
   - `apply_a7cii_suite.py --putback` calls `OG.one_session_apply(steps, ...)`, which constructs `osn.DesignAdapter(R, c, name=...)` with **`soft = ()` (empty)**.
   - In `one_session.py:200-205`, if **ANY SINGLE STEP** out of 68 returns a non-hard refusal (`ok=False, hard=False`), `one_session.py` immediately raises `c.StopTest(...)` and **NEVER sends the remaining 50–67 put-back steps**, leaving the camera half-unpatched in RAM!
   - Upstream `open_gate_apply_c2.py` explicitly noted `--putback` was originally separate from strict fail-fast apply, but `apply_a7cii_suite.py` reused `one_session_apply` without a best-effort put-back adapter.

2. **CP RAM Guard & Mailbox Mismatches After Normal In-Camera Usage (L17 Refusals):**
   - **`ff60p_2f_8lane_c2_v1` (L17, PB Step 61):** `expected_words_ff60p_2f_8lane_c2_v1.h` pins `0x00117000` (`W15_FF60P_REG`) as `stock=0x00000000` / `new=0x46460000` (OFF). If the user enabled FF 4K 60p in Cinema Lab (`ff60p_menu_block.c:75,1266` writes `0x46460001..0x46460003`), **`readcheck.c:1750` refuses with `!! holds neither the earlier nor the new bytes; nothing is written`**! Even `apply_a7cii_suite.py:2635`'s pre-flight banner forgot to remind users to set `FF 4K 60p = Off`!
   - **`og_multi_cp_w15_c2_v1` (L17, PB Step 66):** `expected_words_og_multi_cp_w15_c2_v1.h:736` places a **16-byte all-zero guard directly at `0x001157c0..0x001157cf`** — the EXACT address of `DSQ_REG_CP` (`evf_dsq_block.c:124`) & `WH_CP_DSQ_REG` (`cp_wake_heal_block.c:97`)! If the user left De-Squeeze non-Off (or Wake-Heal wrote `0x001157c0`), **`readcheck.c:1733` refuses with `!! the bytes at 0x001157c0 are not as expected; nothing is written`**!
   - **`og_multi_cp_w15_c2_v1` (L17, PB Step 66) & `og_multi_file_w15_c2_v1` (L20, PB Step 65):** if the user switched Open Gate mode away from default `4K 3:2` via `og_menu_block.c` (e.g., to `5.7K`, `6.9K`, or `Off 16:9`), `og_menu_block.c:1146` mutated `0x00115780` + `av-cam.bin` encoder parameters; L20/L17 then refuse on non-default bytes.
   - **Why L38 doesn't auto-reset these mailboxes:** `readcheck.c:3765-3780` (used by `ff60p_menu`, `og_menu`, `dsqmenu`, `xpan_stills`, `cp_wake_heal`, `film_rolls`, `film_recipes`, `pixel_shift`) **never calls `pb_block + 0x34 e_putback()`** (unlike `reclaim_pb_loader.c:409`).

3. **DMM Unit Division Refusal After Entering Movie Mode (`dmmwb4688_c2_v1`, L14, PB Step 68 — `readcheck.c:1481-1495`):**
   - `level13()` runs `precheck()` for BOTH Level 13 (apply) AND Level 14 (put back).
   - If the user entered Movie mode at any point during the session and Sony's CP DMM server still holds an active unit matching `dmm_busy_keys`, `readcheck.c:1491` refuses:
     `!! a unit of key ... exists: a block is divided from the present records; nothing is written. Cold boot the camera and run this before movie mode is entered.`
   - Under `one_session.py`, even if Steps 1–67 succeeded, Step 68 refusing returns exit code 1!

4. **Silent Flag Mismatch When User Runs `--putback --go` Without Repeating Exact Apply Flags (`apply_a7cii_suite.py:2624-2627`):**
   - `apply_a7cii_suite.py` does NOT persist the last-applied plan/flags.
   - If the user applied flagship (`--mode multi --lab-ff60p-2f --go`), or `--mode menus-only --go`, or any opt-in flag (`--arcade`, `--bt-mic`, `--imola-master`, `--lab-allfps`), and later runs `python -B tools/apply_a7cii_suite.py --putback --go`:
     - Default `--mode` is `multi` **WITHOUT `--lab-ff60p-2f`** -> plans `ff60p_base_c2_v1` (Gate 1) instead of `ff60p_2f_8lane_c2_v1` (Gate 2G), AND **completely omits `cp_wake_heal_c2_v1`** (since Gate 1 NTSC is not wake-heal compatible!).
     - Result: `cp_wake_heal_c2_v1` remains hooked in RAM, and `ff60p_base_c2_v1` L17 immediately hits `holds neither the earlier nor the new bytes` -> hard abort!

5. **Stale `/tmp_wbshd/readcheck_result.txt` SHA Mismatch (`apply_a7cii_suite.py:2674`):**
   - If the user ran `grab_camera_screen.py`, another workspace/PC, or had an aborted prior session between `--go` and `--putback`, `OG.last_result_sha()` can return a SHA that does not match what is currently on `/tmp_wbshd/readcheck_result.txt`, causing `ct6_level1_run.py` to refuse Step 1 (`a result on the RAM disk that is not one saved here`).

6. **Misleading Console Messages (`open_gate_apply_c2.py:367` & `apply_a7cii_suite.py:2748`):**
   - On abort mid-putback, `open_gate_apply_c2.py:367` prints the apply error: `"Steps 1 to N are in the camera's memory, the rest are not. Do not record like this."`
   - On successful putback, `apply_a7cii_suite.py:2748` prints `"ALL N STEPS APPLIED CLEANLY IN ONE USB SESSION!"` followed by `"[OK] Smart Proxy Auto-Gate + ExcMgr Resume Guard ACTIVE..."`.

---

### Exact Clean Fix Recipe for `integrator-v40` (in `tools/apply_a7cii_suite.py`)

Zero changes to upstream `one_session.py` or camera `.so` pins are required to fix the user experience immediately:

1. **Add a Dedicated Best-Effort `_run_putback_one_session()` in `tools/apply_a7cii_suite.py`:**
   ```python
   def _run_putback_one_session(steps, firmware, family, clear, OG, P) -> tuple[int, list[tuple[int, str, str]]]:
       """Run reverse put-back in ONE USB session, continuing best-effort past non-hard step refusals."""
       try:
           ready = OG.wait_for_drive(first=True)
       except KeyboardInterrupt:
           ready = False
       if not ready:
           raise SystemExit("STOPPED: the camera did not show as a USB drive. Nothing was sent.")

       c, R, osn = OG.one_session_modules()
       # Mark all put-back steps as `soft` so one_session.py continues on non-hard refusals
       # while STILL hard-stopping immediately if `undo_incomplete` (hard=True) ever occurs!
       all_keys = tuple(design for _, design, *_ in steps)
       ad = osn.DesignAdapter(R, c, soft=all_keys, name=f"putback_{len(steps)}steps")
       libs = osn.libraries(steps, ad)

       res = osn.run_live(
           steps, libs, ad, firmware,
           first_clear=clear,
           record={"which": "putback_one_session", "family": family, "model": P.MODEL},
       )
       rec = res.get("one_session") or {}
       done_cnt = int(rec.get("done", 0))
       refused: list[tuple[int, str, str]] = []
       for n, entry in enumerate(rec.get("steps", []), 1):
           st_txt = entry.get("text", "unknown")
           print(f"Put-Back Step {n:2d}/{len(steps)}: {entry.get('step')} -> {st_txt}")
           if not entry.get("ok"):
               refused.append((n, str(entry.get("step")), str(st_txt)))
       if rec.get("stopped_at") and not refused:
           raise SystemExit(f"PUT-BACK HARD STOPPED at step {rec['stopped_at']}: {res.get('one_session_stop')}")
       return done_cnt, refused
   ```
   - When `len(refused) == 0`: print `"ALL {len(steps)} STEPS PUT BACK TO STOCK CLEANLY IN ONE USB SESSION!"` (NOT `"APPLIED CLEANLY"`!).
   - When `len(refused) > 0`: print the exact refused steps + reasons, note that `{done_cnt}/{len(steps)}` modules WERE cleanly restored, and give clear zero-panic recovery guidance:
     `"Pull the NP-FZ100 battery for 10 seconds to return remaining volatile RAM state (e.g. Movie-mode DMM division or non-Off FF60p/De-Squeeze mailbox) to 100% stock (0 NAND touched)."`

2. **Persist Last-Applied Plan (`camera_private/last_applied_suite.json`) on `--go` Apply & Auto-Detect Mismatch on `--putback`:**
   - At the end of a successful `--go` apply (non-putback), write `OG.PRIVATE / "last_applied_suite.json"` recording `{"mode": args.mode, "family": family, "steps": [[lv, design] for lv, design, *_ in steps]}` (zero PII/paths).
   - When `--putback` is invoked:
     - If `last_applied_suite.json` exists and the user's `--putback` flags produce a different step list than the saved applied session, print a loud warning showing the mismatch (e.g., `"Applied with --lab-ff60p-2f (68 steps), but --putback omitted --lab-ff60p-2f (67 steps)!"`) — and add a `--putback-last` convenience flag (or auto-use the saved plan when the user passes bare `--putback --go` without explicit mode overrides!).
   - On clean put-back completion, remove `last_applied_suite.json`.

3. **Update Pre-Flight & Completion Banners in `tools/apply_a7cii_suite.py`:**
   - Line 2635: add **`FF 4K 60p=Off`** to the pre-flight checklist:
     `"Pre-flight: set STILLS mode, Open Gate=4K 3:2, FF 4K 60p=Off, De-Squeeze=Off, Film Roll=Stock, Recipes/XPAN/Guides/Stills FX=Off (or pull battery 10-15s instead)."`
   - Line 2747-2758: guard the `"APPLIED CLEANLY"` + Proxy Auto-Gate block behind `if not is_putback:`.

4. **Long-Term Firmware-Side Improvement (Optional Future Pin Bump):**
   - If `og_menu_c2_v1`, `dsqmenu_c2_v2`, `ff60p_menu_c2_v1`, `xpan_stills_c2_v1`, and `cp_wake_heal_c2_v1` are ever rebuilt & re-pinned, migrate their L38 loader from `readcheck.c` to `reclaim_pb_loader.c` and implement `e_putback` at `H+0x34` to atomically reset CP mailboxes (`0x00115780`, `0x001157c0`, `0x00117000`, `0x00115800`) back to default stock/armed values BEFORE L17 put-back runs.

---

## 4. Verification Evidence (`w40-macos-build-fix`)

- **Bit-Exact Camera Binary Verification (`build_cp_safe_v3.py`, fresh `cp_split880_stub.bin` recompile in isolated temp workspace):**
  - Fresh Thumb-2 `cp_split880_stub.bin`: `2,226 B`, SHA-256 `4134033dd5912153ec665739a7feb9469674b01ef2b77f05d79485879ed1813e` (0 byte change).
  - All 6 NTSC `.so` helpers embedding `cp_split880_stub.bin` match `CUSTOM_PINS` & `$KIT` **6/6 bit-for-bit**:
    - `libJit_c2_level16_outsz2560_safe_c2_v3.so` (`26,320 B`): `71fe34d10d204b1c1ae71c89b0b110d7b8f5b226dc1ce0607c03d161aa6cb92b`
    - `libJit_c2_level17_outsz2560_safe_c2_v3.so` (`26,304 B`): `0a0a837bd85f3860dfecb65795624ad15a85cd6425f45bb3dac3d3e80d39726f`
    - `libJit_c2_level16_og57cp_safe_c2_v2.so` (`26,720 B`): `e64ff3f1325fbdd77632afbf28ea7e72442956d54af56563b4f7f4252f5cf0cd`
    - `libJit_c2_level17_og57cp_safe_c2_v2.so` (`26,704 B`): `fd1f7ff86c76f70acfd0404d885dc2a76aaecd32312dd67b4e3f307973c8fdbd`
    - `libJit_c2_level16_ogan69cp_safe_c2_v2.so` (`26,528 B`): `59957b33a893eaa13fa325bd9a9aad5ee613a47c4ee6bcfb12b7a0dd02f39c68`
    - `libJit_c2_level17_ogan69cp_safe_c2_v2.so` (`26,512 B`): `bd9c04175d73d67087088270ab08c79458c3f799b9cd95526d0eb305036d292a`
    *(The 6 PAL variants do not embed `cp_split880_stub.bin`; their generated `expected_words_*_pal_*.h` payloads are 100% byte-identical to `$KIT`, and their `.so` size differs from legacy `$KIT` solely because `$KIT`'s PAL `.so`s predate Wave 12's batched-L16 DMA `readcheck.c` patch.)*
- **Cross-Compiler Verification of `cp_split880_stub.c` + `test_cp_safe_v3.c`:**
  - `ziglang 0.17.1` `zig cc -target aarch64-macos -O2 -Wall -Wextra -Werror -DHOST_TEST=1`: **PASS** (links valid 64-bit Mach-O executable, magic `cf fa ed fe`, `51,960 B`).
  - Ubuntu GCC `13.3.0` `-O2 -Wall -Wextra -Werror -DHOST_TEST=1`: **PASS** (`ALL CPAPP-SAFE v3 HOST TESTS PASSED! 6000B bit-exact 0x880 LZSS + 1664 scaler checks + 9216 S&Q/TL/YC/SyncRC checks`).
- **Automated Mach-O CI Guard (`tools/tests/test_macos_macho_compile.py`):**
  - **PASS** across all non-conflicting repo files (`176 tools/src/*.[ch] + 89 tools/tests/*.[ch]`): `0` unguarded ELF sections, `0` OS-header/Apple Silicon `svc #0`/RWX-cave traps, `88` `aarch64-macos` Mach-O `.o` objects compiled + `test_cp_safe_v3` linked (`cf fa ed fe`), `0` failures.
- **Studio Hub & Workspace Tests (Python 3.14.0):**
  - `apps/studio_hub/test_studio_hub.py`: **36/36 PASS** (including `test_clean_room_zero_leak_audit` & `test_launcher_arg_parser`).
  - `apps/studio_hub/launcher.py` live loopback smoke test (ephemeral bind + readiness poll + HTTP 200 + busy-port fallback): **PASS**.
  - `tools/setup_workspace.py --check --profile menus-only`: **PASS** (`214/214` bit-exact pin matches).
