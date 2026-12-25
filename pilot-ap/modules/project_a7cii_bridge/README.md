# `project_a7cii_bridge.so` — Project a7C II SD-Card Bridge Module

**License:** `GPL-3.0-only`  
**Target Model Tag:** `pilot_module_model_a7c2` (Sony ILCE-7CM2 / a7C II Ver. 2.01 ONLY)

## Why This Eliminates CP NAND Flashing

Other Pilot a7C II setups flash `cpapp-b.bin` (CP NAND) to persist coprocessor mods — which carries a much higher brick risk and cannot be bypassed by pulling the SD card.

`project_a7cii_bridge.so` takes a cleaner path:

1. Runs strictly as an **AP-only SD-card module** loaded by `/usr/lib/pilot.so` inside `im.elf`.
2. Reads `<SD>:/pilot/modules/project_a7cii_bridge/profile.txt` through `PilotFileApi`.
3. Verifies every listed `.so` step against its pinned **FIPS 180-4 SHA-256** digest and strict AArch64 ELF64 bounds (`<= 65,536 B`) before mapping a single byte.
4. Waits cleanly on a detached worker thread until `appFw.so`, `libObj.so`, `libmpr.so` (and `libsencore.so` when CP RAM steps are present) are mapped in `im.elf`.
5. Executes each Project a7C II volatile RAM step sequentially via an in-memory `DT_INIT_ARRAY` loader (bypassing glibc `DT_SONAME=libJit.so` caching) and verifies `/tmp_wbshd/readcheck_result.txt` returns `DONE` or `NOTHING TO DO`.
6. Because Project a7C II's `cp_wake_heal` engine patches CP LPDDR4 RAM strictly over stock `libsencore.so` DMM/IPC with **0 CP NAND writes**, pulling the SD card or touching `/pilot/disable` (or `<SD>:/pilot/modules/project_a7cii_bridge/disable`) reverts **both AP and CP** cleanly to stock on the next battery pull.

## SD Card Layout

```text
<SD>:/pilot/
├── modules.json
├── disable                          # Optional global Pilot kill-switch (create to bypass all modules)
└── modules/
    ├── project_a7cii_bridge.so      # Exports pilot_module_model_a7c2 + pilot_module_init
    └── project_a7cii_bridge/
        ├── profile.txt              # Schema, model/fw guard, pinned SHA-256 step list
        ├── disable                  # Optional bridge-only kill-switch
        ├── s01_*.so                 # Verified Project a7C II volatile RAM step modules
        ├── ...
        └── module.log               # Step-by-step audit log written via PilotModuleLogApi
```
