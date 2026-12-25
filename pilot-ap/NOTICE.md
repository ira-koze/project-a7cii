# Notice & Attribution

`project-a7cii-pilot-ap` is licensed under the **GNU General Public License v3.0 (`GPL-3.0-only`)** — see [LICENSE](../LICENSE). It is integrated as an optional advanced tier inside the unified `GPL-3.0-only` [Project a7C II](https://github.com/ira-koze/project-a7cii) repository while keeping the default volatile RAM-only tier (0 NAND, 0% brick risk) strictly separate.

## Upstream & Community Credits

1. **[Himpq/Pilot](https://github.com/Himpq/Pilot)** (`GPL-3.0-only`, pinned at commit `368e58e4ee40cd9ccf9d71c1a62e155584a5391d`):
   - Core AP-only bootstrap framework (`patch/pilot*.c`, `patch/pilot*.h`, `patch/pilot_ap_flash.c`, `patch/prepare_ap.py`, `models.json`, and `targets/a7c2/patch.json` AP DT_INIT windows).
   - Research foundation from [Himpq/FireHydrant](https://github.com/Himpq/FireHydrant).
2. **[UzLung1435/Pilot-a7c2](https://github.com/UzLung1435/Pilot-a7c2)** (`GPL-3.0-only`, reference commit `92149058d4912440ec187bb00dd6d76e81c49965`):
   - A7C II (ILCE-7CM2 Ver. 2.01) community AP startup map, cold-boot SD readiness findings, and hardware testing notes. CP NAND flashing modifications are intentionally excluded from this workspace.
3. **[Project a7C II](https://github.com/ira-koze/project-a7cii)** (`MIT`):
   - Original volatile RAM-only Cinema Lab, Open Gate, FF 4K 60p, De-Squeeze, Cinema Scopes, and 0-CP-NAND `cp_wake_heal` modules bridged from SD card by `modules/project_a7cii_bridge/`.

## Clean-Room & Safety Boundaries

- Zero proprietary Sony firmware images (`BODYDATA.DAT`, `appFw.so`, `cpapp-b.bin`), decryption keys, or compiled binaries are stored in this repository.
- CP firmware patching (`cpapp-b.bin` / `nflasha8`) is strictly excluded.
- All installation packages are generated offline from the user's own official Sony Ver. 2.01 firmware without touching the camera.
