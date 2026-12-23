# Wave 28 — Live-Silicon Fixes, 2-Group Cinema Lab, BT Mic Page-0 Relocation & Calm 5-View UX

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`v28.0`)  
**Scope:** Strictly **100% volatile RAM-only** (`0` NAND/NVRAM writes, `0` paid commercial license touches, `250/250` verified SHA-256 module pins).

---

## 1. Overflow-Safe 2-Group Cinema Lab (`G01 Video` 13 + `G02 Tools` 14 = 27 Tools `<= 18`)

### Root Cause
In Wave 27 (`v27.0`), consolidating 26 tools into a single `Tab 0 G01` menu group exceeded Sony's native `appFw.so` `ListView` safe per-group item capacity (`<= 20` items; safe engineering cap `<= 18`), triggering scrolling truncation and an `x24` `ListView` crash on physical Ver. `2.01` silicon.

### Wave 28 Fix (`cinema_lab_c2_v1` L19/20 + `cinema_lab_label_c2_v1` L36/37/38)
- Verified directly against unmodified Ver. `2.01` `appFw.so` that `Tab 1 G00 (0x051E2410)` owns `gid=64`, while `gid=63` and `gid=65` have `0` owners across all 8 tabs, and both `Tab 0 G01 (0x051DFBC0)` and `Tab 0 G02 (0x051DFEA0)` (`0x2E0 B` each) are 100% zero-initialized in stock Ver. `2.01`.
- Split Cinema Lab cleanly into two balanced groups strictly under the `<= 18` limit:
  - **`Tab 0 G01 "Cinema Lab: Video"` (`gid=63`, `13` items):** Video, Open Gate, Scopes, MLUTs, De-Squeeze, Guides, Cinema Textures, Live Film FX, and Focus Rack controls.
  - **`Tab 0 G02 "Cinema Lab: Tools"` (`gid=65`, `14` items):** Stills, Film Rolls/Recipes, XPAN, Pixel Shift, Motion & Time Lab, Astro & Macro Lab, Digital TC Slate, Rear LCD D65 Cal, Pre-Capture, EVF Debounce, BT Wireless Mic, and Wave 28's new **`raw_stack_c2_v1` (`0x05AC0618`, `didx=0x043E`, item `#14`)**.
  - Container `cid=0x008` capped cleanly at `18` children (`<= 18`).
- **Permanent CI Regression Guard (`tools/qemu_smoke/layer1_qemu_harness.py`):** Added `MAX_GROUP_ITEMS = 20` and `audit_menu_list_bounds()` directly into the WSL2 Layer-1 QEMU smoke harness so any future PR exceeding 20 items in any menu group or container fails Gate 4 immediately. (Negative-tested against legacy Wave 27 `cinema_lab`: caught both `Tab 0 G01 n_items=26 > 20` and `Container cid=0x8 n_children=26 > 20`.)

---

## 2. Menu-Safe Capture Guards & Focus Rack 1:1 Toast

- **`motion_lab_c2_v1` & `astro_macro_lab_c2_v1` (L36/37/38):** Upgraded with lock-free Ver. `2.01` `ScreenManager` top-screen checks (`is_shooting_screen`), deferring silent e-shutter burst/interval capture until the user exits `MENU` to Live View (`200 ms` settle debounce) and aborting cleanly with stock shutter restoration if `MENU` is re-opened mid-sequence.
- **`focus_rack_c2_v1` (L36/37/38):** Added an explicit `UXMB` toast (`1:1 ON · HALF-SHUTTER/C2 EXIT`) when activating `1:1` standby magnification so operators immediately know how to exit punch-in cleanly.

---

## 3. Page-0 BT Mic Cave Relocation (`0x089020` / `BTAB 0x46BF00`) & Forensics Doctor `#13`

### Root Cause
Live-silicon testing of Wave 27's opt-in `--bt-mic` (`avcam_bt_audio_c2_v1`) encountered a preflight refusal at `av-cam.bin` Page 0 (`0x04073680` / `av site 0x0200`) because Sony's live runtime mutates early `av-cam.bin` Page-0 header state after boot.

### Wave 28 Fix (`avcam_bt_audio_c2_v1` L19/20 + `bt_mic_c2_v1` L36/37/38)
- Exhaustive 13.8 MB `av-cam.bin` scan confirmed **`0` direct / `.text` / `ADRP` / unaligned-KVA xrefs** to zero-filled RX cave **`0x089020..0x0895F0`** (`0` sites in Page 0!) and zero-tail mailbox page **`0x46B000`** (`BTAB` at `0x46BF00`, physical **`0x40146BF00`**).
- Synced `bt_mic_c2_v1` to map `SYS_mmap(0x40146B000) + 0xF00` (`phys 0x40146BF00`), verified via Capstone disassembly, real AArch64 cave execution (`38/38` L19 + `37/37` L20), and Layer-1 QEMU smoke (`all_ok=True`, `0` collisions across all peers).
- **Forensics Doctor `v28.0` (`tools/forensics_analyzer.py`):** Added signature **`#13 PREFLIGHT_SITE_MISMATCH`** (`test_forensics_analyzer.py` **16/16 PASS**), automatically diagnosing `readcheck` site/guard refusals with exact module attribution and zero-PII GitHub issue bundle export.

---

## 4. Calm 5-View Studio Hub `v28.0`, Scannable README & Interactive Monograph

- **Cinema Lab Studio Hub `v28.0` (`apps/studio_hub/`):** Calm 5-view Leica-grade workspace (`Quick Install`, `Custom Modules`, `Spectral LUT Lab`, `Post Bridge`, `Forensics Doctor`) with live USB status, `36` modular toggles (`--no-raw-stack`), `--lab-og1080-120p`, `23` read-only L36 telemetry checks, `/api/auto-restore` & `/api/profile/sync-sd`, and `22/22` REST/SSE/CSRF/0-leak tests PASS.
- **Documentation & GitHub Pages (`README.md`, `docs/site/`):** 6-category scannable README matrix, `All (30)` live-searchable capability catalog, 4-pair interactive before/after wipe comparator, WCAG AA dark+light contrast, and strict 0-jargon Filmmaker default (`verify_site.py` **0 errors, 0 leaks**).
- **Full 6-App `v28.0` Parity & `250/250` Cold-Clone Setup:** Synced `studio_hub`, `desktop`, `bridge` (`v2.8.0` w/ `--auto-restore`), `android`, `android-bt-mic`, and `ios-companion`, with `tools/setup_workspace.py` compiling and verifying all **`250/250`** `v28.0` pins from a cold git clone + official Ver. `2.01` `BODYDATA.DAT`.
