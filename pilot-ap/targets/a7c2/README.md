# Sony ILCE-7CM2 (a7C II) Ver. 2.01 — Strict AP-Only Target Map

- **Map:** `patch.ap-only.json` (`pilot.patch-map.v1`, derived from `Himpq/Pilot` commit `368e58e4ee40cd9ccf9d71c1a62e155584a5391d`)
- **Stock `appFw.so`:** `99,960,744` bytes, SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`
- **Patched AP `appFw.so`:** `99,960,744` bytes, SHA-256 `2ae5a9f017a08bc39f3fbabf42943ed31f72f443025846023375868a6d4a578b`
- **4 Patched Windows Only:**
  1. `0x165cfc4` (`4 B`): `fd7bc1a8` → `4f27ed14` (`b 0x51a6d00`, `DT_INIT` tail hook)
  2. `0x51a6d00` (`1,280 B`): all-zero slack → `dlopen("/usr/lib/pilot.so")` island + `pilot_a7c2_v1_*` strings
  3. `0x60` (`8 B`): `PT_LOAD[0].p_filesz` `0x51a6cff` → `0x51a7200`
  4. `0x68` (`8 B`): `PT_LOAD[0].p_memsz` `0x51a6cff` → `0x51a7200`
- **Excluded Intentionally:**
  - All CP firmware (`cpapp-b.bin` / `nflasha8`) patches are stripped (`"cp_patching_allowed": false`).
  - Non-stock `appFw.so` source profiles (e.g., pre-flashed `fl23`) are rejected; canonical stock Ver. 2.01 only.
