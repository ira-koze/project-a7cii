# First-User Pre-Flight & Zero-Brick Guide — AP-Only Pilot for Sony ILCE-7CM2 (a7C II, Ver. 2.01)

> **WHO THIS GUIDE IS FOR**
> This guide is written specifically for a **first-time user who does NOT own a UART/solder debrick jig**. Every command below enforces strict read-only pre-flight checks, full host-PC backups verified on disk by SHA-256, triple-fail-safe SD recovery, and verified 1-click stock rollback.
>
> **STRICT AP-ONLY BOUNDARY:** This kit performs **`0` CP NAND writes** (`cpapp-b.bin` / `nflasha8` is completely excluded), **`0` kernel writes** (`nflasha3` untouched), and **`0` bootloader writes** (NOR untouched).

---

## 0. Honest Residual-Risk Disclaimer (Read First!)

- **If you want literal 0.00% NAND brick risk:** Use Project a7C II's default **100% volatile RAM-only USB mode** (0 NAND writes, battery pull always restores 100% stock).
- **What this AP-only kit writes:** A one-time update to internal flash partition `nflasha15` (`/usr/lib/pilot.so` and `1,300` bytes across 4 verified windows inside `/usr/lib/appFw.so`) plus clearing the 512-byte warm-boot header on `/dev/nflasha5` (`WBI2`) after backing it up.
- **Honest Sony ILCE-7CM2 Ver. 2.01 `nflasha15` Free-Space Reality (Binary-Verified from `partinf.conf`):**
  - Stock Sony ILCE-7CM2 Ver. `2.01` `nflasha15` (`/usr`) is **`734.36 MiB` total** (`751,980` 1 KiB ext2 blocks) with **`58.50 MiB` (`61,339,648 B`) free**, whereas `appFw.so` itself is **`95.33 MiB` (`99,960,744 B`)**.
  - Because two copies of `appFw.so` (`190.66 MiB`) physically cannot coexist in `58.50 MiB` of free space on a stock `nflasha15` partition:
    1. **`/usr/lib/pilot.so` (`<= 64 KiB`) & `/usr/lib/pilot_wbi_hdr.bak` (`512 B`)** ALWAYS use full atomic `.new/.tmp -> fsync() -> SHA-256 readback -> rename() -> dir fsync()`.
    2. **Atomic full-image swap (`--strategy atomic-swap` / `write-atomic`)** enforces `>= 120 MiB` free on `/usr` and **honestly refuses with `-ENOSPC` before writing 1 byte** when `/usr` has `< 120 MiB` free.
    3. **On stock `58.50 MiB`-free Sony ILCE-7CM2 Ver. 2.01 hardware**, `--strategy 2stage-barrier` uses `O_RDWR` (NEVER `O_TRUNC`, 0 new ext2 blocks allocated -> `ENOSPC` impossible!) with a **2-stage `fsync` barrier + full SHA-256 verification**:
       - Stage 1 writes windows `{1, 2, 3}` (dead zero-slack island + `PT_LOAD[0]` bounds) -> `fsync()` -> readback verify (camera still boots 100% stock while Window 0 is stock!).
       - Stage 2 writes the single aligned **4-byte** branch instruction at `0x165cfc4` (`fd7bc1a8 -> 4f27ed14`) -> `fsync()` -> verifies full `99,960,744 B` SHA-256 (`2ae5a9f0...`).
- **Remaining physical risk (no UART jig):** If battery/USB power is violently yanked *during* the exact millisecond a flash erase-block containing `appFw.so` is being committed by the NAND FTL, or if a corrupted image prevents USB service mode (`054C:0336`) from starting, recovery would require a hardware UART/USB-C debrick board. Following the checklist below minimizes this window to milliseconds.

---

## 1. Mandatory Hardware & Pre-Flight Checklist

Verify EVERY box before connecting your camera:

- [ ] **Exact Camera & Firmware:** Sony **ILCE-7CM2 (a7C II)** running Official Firmware **Ver. `2.01`** ONLY (`Menu -> Setup -> Setup Option -> Version`). **DO NOT RUN** on Ver. 1.00, 1.01, 1.02, 2.00, or any other model (`a6700`, `FX30`, `a7CR`).
- [ ] **Battery >= 60%:** Genuine Sony NP-FZ100 charged to **>= 60%** (recommended **>= 80%**). Both the host CLI and on-camera writer (`pilot_ap_flash_a7c2.so`) **fail closed** if battery is `< 60%` OR unreadable.
- [ ] **Rock-Solid USB-C Cable:** Short, data-rated USB-C cable plugged **directly into a rear motherboard USB port** — NO front-panel headers, NO unpowered hubs, NO loose adapters.
- [ ] **Windows Driver (Windows Only):** Pilot's USB transport uses `libusb-1.0` and requires **WinUSB** (via Zadig) bound to `054C:0336` in service mode — **NOT** `libusb-win32`.
- [ ] **Clean SD Card Ready:** Freshly formatted exFAT SD card (V30/V60/V90) tested in-camera, with `<= 1` copy of `/pilot/`.
- [ ] **Aerospace USB Transport CLI (`--pilot-cli`):** `pilot_ap_flasher.py` invokes `--pilot-cli` with `--writer <pilot_ap_flash_a7c2.so>` and `--strategy` across `flash {preflight, probe, backup-pull, install, restore, purge, restore-wbi}`. If a transport CLI does not support any check or returns malformed/incomplete telemetry, `pilot_ap_flasher.py` **fails closed with `0` NAND bytes written**.
- [ ] **Pinned Official Ver. 2.01 Signatures:**
  - Stock `appFw.so` size: **`99,960,744` bytes**
  - Stock `appFw.so` SHA-256: `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`
  - Expected AP-patched `appFw.so` SHA-256: `2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b`
  - Stock 4 patch windows:
    - `0x165cfc4` (`4 B`): `fd7bc1a8` (`ldp x29, x30, [sp], #0x10`)
    - `0x51a6d00` (`1,280 B`): all-zero slack bytes
    - `0x60` (`8 B`, `p_filesz`): `ff6c1a0500000000`
    - `0x68` (`8 B`, `p_memsz`): `ff6c1a0500000000`

---

## 2. Build & Stage Offline (0 Camera Touches)

```powershell
# 1. Build & SHA-256 round-trip verify the AP-only bootstrap package (0 USB touches)
python -B pilot-ap/tools/build_ap_package.py --appfw <path/to/official_2.01_appFw.so>

# 2. Stage your SHA-256-pinned Project a7C II Cinema Lab SD card tree
#    Profiles:
#      ap-only         -> Pure AP menus/scopes/vitals/recipes (0 CP RAM steps, 0 CP NAND)
#      cinema-lab-core -> Cinema Lab core suite (0 CP NAND)
#      flagship-ntsc   -> Full Flagship NTSC Open Gate + FF 4K 60p + Wake-Heal (0 CP NAND)
#      flagship-pal    -> Full Flagship PAL  Open Gate + FF 4K 50p + Wake-Heal (0 CP NAND)
python -B pilot-ap/tools/stage_sd_cinemalab.py --profile flagship-ntsc --out-sd <SD_DRIVE_ROOT>

# 3. Cryptographically audit the staged SD card before inserting it into the camera
python -B pilot-ap/tools/stage_sd_cinemalab.py --verify-sd <SD_DRIVE_ROOT>
```

Confirm `--verify-sd` prints `PASS: Verified staged Cinema Lab SD card ... (0 CP NAND writes)`.

---

## 3. Read-Only Pre-Flight & Verified Host Backup (`0` Bytes Written to NAND!)

Run `--preflight-only` FIRST. This mode **writes ZERO bytes to internal NAND** and refuses to unlock `--install` until EVERY check passes and your full PC-side stock backup is re-read and SHA-256 verified on disk:

```powershell
python -B pilot-ap/tools/pilot_ap_flasher.py `
  --preflight-only `
  --strategy 2stage-barrier `
  --map pilot-ap/dist/a7c2-pilot-ap-pkg/patch.ap-only.json `
  --writer pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_ap_flash_a7c2.so `
  --pilot-dso pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_a7c2.so `
  --backup-dir <SAFE_PC_FOLDER>/a7c2_stock_backup_201 `
  --pilot-cli <PILOT_CLONE>/tools/pilot.py
```

What `--preflight-only` verifies before returning `PASS`:
1. Exact camera model `ILCE-7CM2` and firmware Ver. `2.01` via `--writer pilot_ap_flash_a7c2.so`.
2. **USB MSC link stability probe:** `100` consecutive clean reads with `0` retries and `0` byte mismatches.
3. Battery `>= 60%` (fails closed if `< 60%` or unreadable).
4. `nflasha15` (`/usr`) filesystem magic (`0xef53`) & free-space check (`>= 120 MiB` for `--strategy atomic-swap`, or `>= 2 MiB` for `--strategy 2stage-barrier` on stock `58.50 MiB` Ver. `2.01` `nflasha15`).
5. Exact `appFw.so` size (`99,960,744 B`), full SHA-256 (`2ea02f7e...`), and all 4 stock windows.
6. Exact `WBI2` magic on `/dev/nflasha5` (`512 B` header).
7. Saves full `99,960,744 B` stock `appFw.stock.so` + `512 B` stock `pilot_wbi_hdr.stock.bak` + `backup_manifest.json` to `--backup-dir` and **re-reads them from PC disk to confirm exact SHA-256 match**.

### Independent Offline Backup Double-Check (Recommended)

Before touching NAND, independently verify your PC backup files:

```powershell
python -B pilot-ap/tools/verify_rollback_backup.py `
  --appfw-backup <SAFE_PC_FOLDER>/a7c2_stock_backup_201/appFw.stock.so `
  --wbi-backup   <SAFE_PC_FOLDER>/a7c2_stock_backup_201/pilot_wbi_hdr.stock.bak
```

Confirm output shows:
- `Rollback Backup Verification: PASS`
- `appFw.so : stock_canonical_2.01 (99960744 B, sha256=2ea02f7ecbc5bb91...)`
- `WBI2 hdr : VALID_WBI2_HEADER (512 B, ...)`

**Keep a copy of `<SAFE_PC_FOLDER>/a7c2_stock_backup_201` on two drives (e.g. PC + USB stick)!**

---

## 3.5. Mandatory Zero-NAND Live Silicon & Physical `TRASH` Button Rehearsal (`--rehearse-ram`)

Before ever touching internal NAND, insert your verified SD card into the camera and run **`--rehearse-ram`** over your normal Project a7C II USB Service Mode connection (`0` NAND bytes written, `0` `/usr` remounts, `90 s` USB timeout protection):

```powershell
# Pass A: Normal rehearsal (do NOT hold TRASH) — verifies live Fsys SD 'C:/pilot/' + .boot_guard round-trip
python -B pilot-ap/tools/pilot_ap_flasher.py `
  --rehearse-ram --json `
  --pilot-dso pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_a7c2.so `
  --sd-dir <SD_DRIVE_ROOT>

# Pass B: Physical Safe-Mode escape drill — HOLD DOWN the camera's physical TRASH (C2) button while running:
python -B pilot-ap/tools/pilot_ap_flasher.py `
  --rehearse-ram --json `
  --pilot-dso pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_a7c2.so
```

Confirm:
- Pass A reports `"nand_writes": 0`, `"fsys_ok": 1`, `"sd_drive": "C"`, `"boot_guard_roundtrip": "PASS"`, and `"safe_mode_key_held": "NONE"`.
- Pass B (while holding `TRASH`) reports `"safe_mode_key_held": "TRASH/C2"` and `"safe_mode_would_abort_modules": 1` — proving **Fail-Safe 3B works physically on your exact camera body** before a single byte of NAND is flashed!
- Remove the SD card again before running Step 4 (`--install`).

---

## 4. One-Time AP-Only Install (Do Not Unplug or Power Off During Write!)

Once Step 3 passes and your backup is verified:

```powershell
python -B pilot-ap/tools/pilot_ap_flasher.py `
  --install --yes `
  --strategy 2stage-barrier `
  --map pilot-ap/dist/a7c2-pilot-ap-pkg/patch.ap-only.json `
  --writer pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_ap_flash_a7c2.so `
  --pilot-dso pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_a7c2.so `
  --backup-dir <SAFE_PC_FOLDER>/a7c2_stock_backup_201 `
  --pilot-cli <PILOT_CLONE>/tools/pilot.py
```

1. Wait for `PASS: pilot_ap_flasher [INSTALL]` and confirmed final SHA-256 `2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b`.
2. Unplug USB-C, power camera OFF, **pull the NP-FZ100 battery for >= 5 seconds**, reinsert battery.
3. **First cold boot WITHOUT SD card (Fail-Safe 1 proof):** Power ON with NO SD card inserted. Camera MUST boot 100% stock Sony cleanly. Power OFF.
4. Insert your SHA-256-verified Cinema Lab SD card from Step 2 and power ON. Wait ~10 seconds in LiveView so `/pilot/.boot_guard` clears cleanly and Project a7C II Cinema Lab activates!

---

## 5. Triple-Fail-Safe Escape Hatches (Zero USB Needed!)

Even after installation, `/usr/lib/pilot.so` enforces **three independent, hardware-tested escape hatches** that force a 100% stock Sony boot:

1. **Fail-Safe 1 — Pull the SD Card:**
   - Power OFF, eject the SD card, pull NP-FZ100 battery for `>= 5 s`, reinsert, and power ON.
   - `0` modules load -> **100% stock Sony AP & CP boot**.
2. **Fail-Safe 2 — Create `/pilot/disable`:**
   - On any PC/phone/card reader, create an empty file at `<SD>:/pilot/disable` (or `<SD>:/pilot/modules/project_a7cii_bridge/disable` to mute only the Cinema Lab bridge).
   - Next boot skips all SD modules -> **100% stock Sony boot**.
3. **Fail-Safe 3A — Automatic Bootloop Crash-Counter Failsafe (`/pilot/.boot_guard`):**
   - Right before `dlopen()`-ing each SD module, `/usr/lib/pilot.so` writes and flushes `<SD>:/pilot/.boot_guard` naming that exact module, then starts a bounded **10-second settle timer**.
   - `/pilot/.boot_guard` is deleted **ONLY** if `appFw.so` survives a full 10 seconds cleanly.
   - If ANY SD module crashes, hangs, or power-fails before 10 seconds, `.boot_guard` remains on the SD card. On the very next power-on, Pilot **automatically enters Safe Mode**, skips ALL SD modules, boots **100% stock Sony**, and writes `<SD>:/pilot/safe_mode.log` naming the exact offending module!
   - To exit Safe Mode after fixing/removing the bad module from `modules.json`: delete `<SD>:/pilot/.boot_guard`.
4. **Fail-Safe 3B — Physical Safe-Mode Key Hold (`TRASH/C2` or `PLAY`):**
   - Even if the SD card stays seated, **hold the `TRASH/C2` button (or `PLAY` button)** while powering ON the camera.
   - Pilot's read-only Ver. 2.01 `InfraInput` check detects the held escape key, skips ALL SD modules, logs `reason=physical_key_hold` to `<SD>:/pilot/safe_mode.log`, and boots **100% stock Sony**.

---

## 6. 1-Click Verified Stock Rollback (Return to 100% Factory Stock)

To completely remove the AP bootstrap, restore bit-exact stock `appFw.so` (`2ea02f7e...`), purge `/usr/lib/pilot.so`, and restore your backed-up 512 B stock `WBI2` header in one command (`restore` -> `purge` -> `restore-wbi`):

```powershell
python -B pilot-ap/tools/pilot_ap_flasher.py `
  --rollback --yes `
  --strategy 2stage-barrier `
  --map pilot-ap/dist/a7c2-pilot-ap-pkg/patch.ap-only.json `
  --writer pilot-ap/dist/a7c2-pilot-ap-pkg/pilot_ap_flash_a7c2.so `
  --backup-dir <SAFE_PC_FOLDER>/a7c2_stock_backup_201 `
  --pilot-cli <PILOT_CLONE>/tools/pilot.py
```

Wait for `PASS: pilot_ap_flasher [ROLLBACK]` confirming:
- `restored_appfw_sha256 == 2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`
- `pilot_purged == true`
- `wbi_restored_magic == "WBI2"`

Then unplug USB-C, pull the NP-FZ100 battery for `>= 5 s`, reinsert, and boot — your camera is back to **100% bit-exact factory Ver. `2.01` stock**.
