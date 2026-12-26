# `project-a7cii-pilot-ap` — Narrow AP-Only Pilot Bootstrap & Project a7C II SD Bridge

**License:** GNU General Public License v3.0 (`GPL-3.0-only`) — see [LICENSE](../LICENSE), [../NOTICE.md](../NOTICE.md), and [NOTICE.md](NOTICE.md).  
**Target:** Sony ILCE-7CM2 (a7C II), Official Firmware Ver. `2.01` ONLY.  
**Scope:** Strictly AP-only resident bootstrap + SD-card runtime modules. **CP NAND firmware patching (`cpapp-b.bin` / `nflasha8`) is completely excluded.**

> **Important Honesty & Brick-Risk Warning**
>
> - **Project a7C II's default mode remains 100% volatile RAM-only (0 NAND writes, 0% brick risk).**
> - This companion workspace is an **optional, advanced AP-only bootstrap** derived from [Himpq/Pilot](https://github.com/Himpq/Pilot) (`368e58e4ee40`) and [UzLung1435/Pilot-a7c2](https://github.com/UzLung1435/Pilot-a7c2) (`92149058d491`).
> - While all feature modules live on the SD card (and pulling the SD card or creating `/pilot/disable` bypasses them on next boot), installing the resident AP bootstrap performs a **one-time boot-critical NAND write** to `nflasha15:/lib/appFw.so`, `/usr/lib/pilot.so`, and `/dev/nflasha5` (WBI2 header).
> - Calling a NAND bootstrap "completely safe" would be misleading: if power drops or a corrupted AP image prevents USB service mode from starting, recovery requires a hardware USB-C/UART debrick board.
> - **This workspace generates and verifies all packages 100% offline — it never touches your camera.**

## What This Build Enforces

1. **Pinned Upstream & Stock Firmware Hashes ([UPSTREAM_PIN.json](UPSTREAM_PIN.json)):**
   - Upstream `Himpq/Pilot` commit: `368e58e4ee40cd9ccf9d71c1a62e155584a5391d`
   - Community `UzLung1435/Pilot-a7c2` reference: `92149058d4912440ec187bb00dd6d76e81c49965`
   - Canonical stock Ver. `2.01` `appFw.so`: `99,960,744` B, SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`
   - Expected AP-patched `appFw.so`: SHA-256 `2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b`
2. **Pre-`dlopen()` Foreign-Model Rejection (`patch/pilot_elf_preflight.c`):**
   - Unlike upstream Pilot (which calls `dlopen(..., RTLD_NOW | RTLD_GLOBAL)` first and checks `pilot_module_model_a7c2` afterward), this build statically parses ELF64 AArch64 `.dynsym`/`.dynstr` (and `PT_DYNAMIC` fallback for stripped binaries) **before `dlopen()` is ever called**.
   - Any foreign (`a6700`/`fx30`), dual-tagged, untagged, non-AArch64, missing-`pilot_module_init`, or malformed `.so` is unlinked and rejected with zero constructor execution.
3. **Zero CP NAND Patching (`patch/pilot_cp_mem_stub.c` & `targets/a7c2/patch.ap-only.json`):**
   - The `cp` section is stripped from `targets/a7c2/patch.ap-only.json` (`cp_patching_allowed: false`), and `build_ap_package.py` hard-fails if any CP patch is ever introduced.
   - `modules/project_a7cii_bridge/` loads Project a7C II's volatile RAM steps from SD card (verified against per-step SHA-256 digests in `profile.txt`). Because Project a7C II's `cp_wake_heal` patches CP RAM strictly via stock `libsencore.so` DMM/IPC with **0 CP NAND writes**, pulling the SD card or creating `/pilot/disable` reverts both AP and CP cleanly to stock after a battery pull.
4. **Offline Package Generation & Rollback Verification:**
   - `tools/build_ap_package.py` verifies stock `appFw.so`, forward-patch SHA-256, and reverse-rollback round-trip SHA-256 offline, cross-compiles `pilot_a7c2.so`, `pilot_ap_flash_a7c2.so`, and `project_a7cii_bridge.so` (targeting `GLIBC_2.25`, Cortex-A53, 0 LSE, 0 TEXTREL, 4 KiB segments, `<= 65,520 B`), and emits `rollback_manifest.json`.
   - `tools/verify_rollback_backup.py` verifies backed-up original `appFw.so` and `/dev/nflasha5` WBI2 (`pilot_wbi_hdr.bak`) images offline.

## Quick Offline Build & Test (0 Camera Touches)

```powershell
# 1. Build & audit the complete offline AP-only installation + rollback package
python -B tools/build_ap_package.py --appfw <path/to/official_2.01_appFw.so>

# 2. Stage SHA-256-verified Project a7C II modules for SD card (ap-only, flagship-ntsc, or flagship-pal)
python -B tools/stage_sd_card.py --profile ap-only
# or: python -B tools/stage_sd_card.py --profile flagship-ntsc

# 3. Run the complete offline verification suite (host + WSL2 QEMU AArch64 + fault injection + clean-room)
python -B tests/run_all_tests.py
```

## Windows USB Driver Note

If you later choose to run upstream `Himpq/Pilot`'s `tools/pilot.py flash` against your camera, note that Pilot uses `libusb-1.0` and requires **WinUSB** bound to `054C:0336` in service mode (not `libusb-win32`).

## Aerospace First-User Guide & Hardened Tools

- **Step-by-Step First-User Guide (No UART Jig Required):** [FIRST_USER_PREFLIGHT_GUIDE.md](FIRST_USER_PREFLIGHT_GUIDE.md)
- **Triple-Fail-Safe Bootloader (`patch/pilot_safemode.c`):** No SD card -> stock boot; `/pilot/disable` -> stock boot; automatic `/pilot/.boot_guard` crash-counter Safe Mode + 10s clean-survival settle thread + `/pilot/safe_mode.log`; read-only Ver. `2.01` `InfraInput` physical `TRASH/C2` / `PLAY` Safe-Mode hold; mandatory pre-`dlopen` SHA-256 verification on `pilot.modules.v2`.
- **Zero-Brick Host Flasher & Rollback CLI:** `tools/pilot_ap_flasher.py` (`--preflight-only`, `--install`, `--rollback`).
- **Verified Cinema Lab SD Stager & Auditor:** `tools/stage_sd_cinemalab.py` (`--profile`, `--verify-sd`).
