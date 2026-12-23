# Wave 29 — Zero-Leak Stock Menu Architecture, Live-Leaf CI Guards & Studio Hub `v29.0` Showcase

**Target Hardware:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`appFw.so`)  
**Safety Boundary:** Strictly **100% volatile RAM-only** (`0` NAND/NVRAM writes, `0` paid Sony commercial license touches, `<= 65,520 B` per `.so`, `DT_SONAME=libJit.so`, `0` LSE, `0` FP/SIMD in loader `.text`).

---

## 1. Root Cause of Wave 28 Stock-Menu Label Leaks

Live testing on real Sony a7C II Ver. `2.01` silicon uncovered two subtle stock-menu label leaks inside live Sony submenus:

1. **`scope_osd_c2_v1` (`didx=0x422`, Cinema Scopes OSD):** Previously borrowed option rows from `File Format` (`0x59D72E0..0x59D75C0`), causing active shooting menu `File Format` labels to inherit modified strings when `scope_osd` was applied.
2. **`ff60p_menu_c2_v1` (`didx=0x441`, Live FF 4K 60p Switcher):** Previously borrowed rows overlapping live leaf `didx=0x443` (`0x59C0BD0..0x59C0EB0`).

### Zero-Leak Donor Fix (`0x05AB4B08`, `en9=0`)

Direct Ver. `2.01` `appFw.so` menu-tree audit identified verified **dead-owner** donor **`0x05AB4B08`** (`en9 = 0`, `nrows = 8`, `rows_ptr = 0x059E1D58`) which is unreachable from any live (`en9 == 1`) Sony menu leaf:

- **`scope_osd_c2_v1` (L36/37/38):** Rebuilt (`62,160 / 64,848 / 64,928 B`, `77/77` VA-mapped stock sites verified against Ver. `2.01` `appFw.so`). Zero touches to `File Format` (`0x59D72E0..0x59D75C0`) and zero touches to any of the `554` live (`en9 == 1`) leaves' rows.
- **`ff60p_menu_c2_v1` (L36/37/38):** Rebuilt (`25,432 / 27,472 / 26,960 B`, `35/35` VA-mapped stock sites verified against Ver. `2.01` `appFw.so`). Zero touches to `didx=0x443` (`0x59C0BD0..0x59C0EB0`) and zero touches to any live leaf's rows.
- Both modules retain `0` pairwise collisions and `0` external collisions across all peer `appFw.so` headers, and pass full ARMv7/AArch64 ISA checks (`ADRP=0`, `LSE=0`, `FPAR=0`).

---

## 2. Permanent Anti-Leak CI Guards (Static + Live QEMU)

To make stock-menu row leaks structurally impossible in future waves, Wave 29 adds **two independent, self-enforcing anti-leak gates**:

1. **Static Build-Time Guard (`tools/audit_all_collisions.py`):** Maps every `appFw.so` write across all `48/48` profile combinations against the full Ver. `2.01` live-leaf (`en9 == 1`) option row table and fails with non-zero exit code if any non-owned module writes a single byte into a live stock leaf's rows (`0` leaks across all `48/48` profiles).
2. **Live Layer-1 QEMU Guard (`tools/qemu_smoke/layer1_qemu_harness.py`):** Adds `audit_no_live_leaf_row_leaks()` alongside `audit_menu_list_bounds()`. After live AArch64 execution of every `DT_INIT_ARRAY` constructor in QEMU, it scans all **`962` live leaves / `4,146` stock option rows** in mapped `appFw.so` process memory and asserts `0` unauthorized mutations (`live_leaf_row_leaks.ok = True`, `menu_list_bounds.ok = True` with `G01=13`, `G02=14`, `cid=0x8=18`).

---

## 3. Studio Hub `v29.0` Polish, Live 5-View Interactive Site & Release CI Fix

- **Interactive 5-View `#studio-hub` Showcase (`docs/site/`):** Overhauled the GitHub Pages monograph with a live 5-view Studio Hub preview (Quick Install, Custom Modules, real HTML5 `<canvas>` 17³ tetrahedral LUT wipe, Post Bridge, and Forensics Doctor), `#hub-downloads` cards, and a 6-option `#hub-configurator` whose generated CLI combinations validate cleanly against `apply_a7cii_suite.py` (`0` external CDNs, WCAG AA Dark + Light, exact `All (30)` == `30` capability cards).
- **Cinema Lab Studio Hub `v29.0` (`apps/studio_hub/`):** Polished static HTML/CSS/JS with full `v29.0` parity across all 6 companion apps (`apps/studio_hub`, `desktop`, `bridge`, `android`, `android-bt-mic`, `ios-companion`).
- **macOS Release CI Fix (`.github/workflows/release-studio-hub.yml`):** Updated `build-macos` to `runs-on: macos-15` (Apple Silicon arm64, replacing retired `macos-14`) with `timeout-minutes: 25` across Windows, macOS, and Linux build jobs and live HTTP smoke checks asserting `app_version == "29.0"`.
