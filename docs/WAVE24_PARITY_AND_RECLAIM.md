# Wave 24 — Tier-1 Parity Gems, Reclaimed No-Gos & USB-C Webcam Guard

**Target:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` — 100% Volatile RAM-Only (`0` NAND writes, `0` NVRAM writes, `0` paid Sony commercial licenses, `0` ARMv8.1 LSE, `0` ADRP in PIC/caves, `DT_SONAME=libJit.so`, all binaries `<= 65,520 B`).

---

## Part I — Tier-1 Parity Gems

### 1. Rear LCD D65 Color Calibration (`lcd_d65_cal_c2_v1`, L36/37/38)
- **Architecture:** `0 B` RX cave, `0` NVRAM writes, pure `sen_dma_transfer` calibration strictly fenced to the disjoint Rear LCD LUT table (`panel_idx=0`: `0x0226a420..0x022728da`, 23 slots × 3-channel 49-knot 11-bit LUTs at `0x0226a7be`, `0x0226f94a`, `0x022705d6 + k*0x160`, `8,096 B`). The OLED EVF table (`panel_idx=2`: `0x0227ad94..0x0228324e`) is physically separate and **0 bytes touched**.
- **Calibration Modes:** `Off (Stock LCD)` · `D65 Studio` · `D65 Warm Cinema` — corrects the factory Rear LCD's measured `+43.8%` shadow lift, cool 50% gray shift, and `-4.2%` green 75% dip, posts a `UXMB` v1 toast (`LCD CAL · D65 STUDIO (EVF STOCK)`), and restores bit-exact stock LUTs on `Off` and Level 38 Put-Back.
- **Donor Leaf:** `0x05aadd50` (`didx=0x0138`, `grp=311`, `sid=0x05e0`, native iconless rows `1008..1010 @ 0x05a7a9d0`, `UX_SRC_LCD_CAL=15u`).
- **Verification:** Host C `6,319/6,319 PASS` · WSL2 QEMU AArch64 `6,319/6,319 PASS` · `c2_level_run --selftest` `108/108 PASS`.

### 2. SD Card V60/V90 Speed-Class Unlock with Smart V30+ Floor (`sd_speed_unlock_c2_v1`, L19/20)
- **Gate 1 (`libmpr.so`):** `0x1056b0` (32 B in-place smart `>= 240 Mbps` V30+ floor, `0 B` cave) + `0x1058a0` / `0x1058d4` (`cset w1, hs` allowing SDXC=4 and CFexpress=16 while keeping FAT32 SDHC=3 safely blocked).
- **Gate 2 (`appFw.so`):** 40 B zero-ADRP, zero-LSE cave at `0x01655fa0..0x01655fc7` (inside `.rela.dyn` tail, cleanly disjoint from `evf_auto_debounce` `0x01655e00..0x01655e93`, `af_spot_custom` `0x01655f00..0x01655f6f`, and `focus_rack` `0x01656750..0x016567c7`), hooked at `0x3551b24`, clamping V30+ SDXC/CFx pre-record checks to `max(w0, 3200)` across all 6 HAITA thresholds while keeping V10/C4/FAT32 blocked and runtime `Fsys_Write` / FIFO overflow safety 100% stock.
- **Verification:** Real WSL2 QEMU AArch64 machine-code tests `67/67 PASS` (V10 blocked, V30/V60/V90/CFx unlocked) · `c2_level_run --selftest` `72/72 PASS`.

### 3. CineStill 800T 3200K Auto-Tungsten & Composable Per-Stock Grain + Clean Copy
- **Film Recipes (`film_recipes_c2_v1`, L36/37/38):** Recipe #3 (*CineStill 800T*) automatically applies volatile Tungsten WB (`3200K`, Color Temp mode `11` → Cetus `0x0d`, `AB=-1500`, `GM=+500`) via `APPFW_PID_4006 @ 0x34cce88`, notifies Ver. `2.01` WB property IDs (`0x0665`/`0x0fd1`/`0x0fcb`/`0x0fce`), restores the user's prior WB on switch or `Off`, and posts a `UXMB` v1 toast. (`504/504` Host & QEMU AArch64 PASS.)
- **Stills FX (`stills_fx_c2_v1`, L36/37/38):** Adds **Row 9 (`Stock Grain +`, alias `999 @ 0x5a68d18`)** for composable per-stock grain strength (`Off, 1..9`, single-pass with geometry FX preserving cinema matte & Gallery border) and **Row 10 (`Clean Copy`, alias `1000 @ 0x5a68dd0`)** writing bit-exact clean originals to `/DCIM/101CLEAN/CLN0xxxx.JPG` while keeping `mpr::RecordStill @ 0x0eb260` called strictly once. (`11/11` Host & QEMU suites PASS; L37 `62,944 B` with `2,576 B` headroom.)

### 4. USB-C Webcam (UVC) 12-Byte Thumb-2 Guard Proof (`cpapp-b.bin`)
- **Live UVC Active Flag:** `*(u32 *)(0x0165a894)` (`[0x0165a720 + 0x174]`), set by Sony `cpapp-b.bin` **PID `0x414f` (`0x00358a20`)** when USB Streaming starts (`!= 0`) and cleared (`0`) when USB Streaming stops.
- **Why Required:** PAL 25p Open Gate (`Fr = 2`) collides with UVC 30p (`Fr = 2`), and FF 60p Mode C (`Fr <= 1`) collides with UVC 60p (`Fr = 0`).
- **Exact 12-Byte Cortex-R5 Thumb-2 Guard:** Placed at the entry of `rc4k_w15` (`4af69401c0f265110868a0bb`) and `aspect_w15` (`4af69401c0f26511086810bb`):
  ```arm
  movw  r1, #0xa894
  movt  r1, #0x165
  ldr   r0, [r1]
  cbnz  r0, <stock_16x9_return>
  ```
- **Companion AP Check:** `appFw.so + 0x7eddbb8` tracks USB Streaming on AP; together, hot-plugging USB-C Webcam while Open Gate or FF 60p is armed immediately falls back to clean `3840x2160` (`16:9`) on the next `SyncRCCalc` tick.
- **Verification:** Concrete ARMv7-R `ARMv7RStrictITSim` **`40/40 PASS`** across PAL (`W15_TARGET_FR=2`) and NTSC (`W15_TARGET_FR=3`).

---

## Part II — Reclaimed Former No-Gos (`wave24_reclaim_impl`)

Deep Ver. `2.01` disassembly overturned three features previously classified as stripped at the AP IPC boundary by driving live CP/AP hardware mechanisms directly in volatile RAM:

### 5. Native CP Pre-Capture (`precap_timeshift_c2_v1`, L36/37/38)
- **Architecture:** `0 B` RX cave, `0` CP code patches, `0` NVRAM. Drives Sony's live 500-node `TimeshiftQueueController` directly via coherent CP DMA (`0x01a53140+64`, `0x01a53480+64`, and BOOT RAM `0x00115880+64`).
- **Critical Ver. `2.01` Protocol Proof:** Disassembly of `TIMESHIFT_SETTING (0x04b5334..0x04b534c)` & `TimeshiftQueueCfg (0x0b11d32)` confirmed `[0x01a53495]` requires both enable bit 0 and trigger bit (`0x11` S1 Half-Press / `0x21` AF-ON) and `[0x01a53497]` encodes pre-capture window in `10 ms` units (`30 / 50 / 100` → exact `300 ms / 500 ms / 1000 ms`).
- **Donor Leaf:** `0x05ab8a90` (`didx=0x29a`, `grp=656`, `sid=0x06f9`, aliases `2726..2730`, `UX_SRC_PRECAP=17`). Bit-exact stock restore on `Off` & Level 38 Put-Back.
- **Verification:** Host C `35/35 PASS` · WSL2 QEMU AArch64 `35/35 PASS` · ARMv7-R CP Oracle `3/3 PASS` · `c2_level_run --selftest` `108/108 PASS`.

### 6. EVF `Auto:1` (LCD-Open Lock) / `Auto:2` + 500 ms Anti-Chest Debounce (`evf_auto_debounce_c2_v1`, L18/19/20 + L36/37/38)
- **Architecture:** 148 B AP RX cave at `0x01655e00..0x01655e93` hooking proximity/LCD-hinge transitions (`0x25fbaf4`, `0x268cd88`, `0x268cf14`).
- **Behavior:** `Auto:1` locks the EVF sensor off whenever the vari-angle rear LCD is flipped open (eliminating waist/gimbal chest-trigger blackouts); `Auto:2` adds a `500 ms` anti-chest proximity debounce before switching to EVF.
- **Donor Leaf:** `0x05ae9440` (`didx=0x02b`, `grp=43`, `sid=0x051c`, aliases `210..214`, `UX_SRC_EVF=18`). Clean L38 Put-Back worker drain.
- **Verification:** Host C `25/25 PASS` · WSL2 QEMU AArch64 `36/36 PASS` (real 148 B cave execution) · `c2_level_run --selftest` `216/216 PASS`.

### 7. Real Spot `XS` / `XL` & Custom Cinema AF (`af_spot_custom_c2_v1`, L16/17 CP + L18/19/20 AP Reticle + L36/37/38 Menu)
- **Architecture:** Instead of touching read-only AF table `0x165cf50` (`0` bytes mutated), writes active box dimensions into CP BOOT RAM `0x00115840`, intercepts all 5 real CP AF window consumers (`0x003a26f6`, `0x009a72ee`, `0x009a7330`, `0x009a2b1a`, `0x009fad92`) across 6 zero-filled Thumb-2 slices (`176 B` total, leaving `cp_wake_heal WH_ICACHE_STUB 0x00c2ff00..0x00c2ff3f` 100% untouched), and scales the AP viewfinder reticle synchronously via 112 B cave `0x01655f00..0x01655f6f` (hook `0x251c754`).
- **Donor Leaf:** `0x05ac06d8` (`didx=0x43f`, `grp=1074`, `sid=0x07fe`, aliases `3319..3324`, `UX_SRC_AFSPOT=19`). Opt-in via `--af-spot` so default flagship preserves the bit-exact 7-module Wake-Heal CP pool.
- **Verification:** Host C `33/33 PASS` · WSL2 QEMU AArch64 `44/44 PASS` (real 112 B reticle cave execution) · ARMv7-R CP Oracle `24/24 PASS` (all 5 hooks × 6 presets, `0` alignment/RO faults) · `c2_level_run --selftest` `288/288 PASS`.
