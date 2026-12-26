# Wave 43 Track 3: Native `FreeD` D1 60 Hz Virtual Production Camera Tracker + `SMPTE RIS camdkit` Live Lens Metadata (`freed_vp_c2_v1`)

**Target Firmware:** Sony ILCE-7CM2 (a7C II) Ver. `2.01` (`appFw.so` SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`, `libInfraFsys.so` SHA-256 `33451a884c353349f9d956a921495479ef0ad950d3556c243a9d61d7545a338c`)  
**Menu Location:** `Tab 0 G04 #16` (*Cinema Lab: Frontier*, opt-in `--freed-vp`)  
**Design Name:** `freed_vp_c2_v1`  
**`NATV_SRC` / `UX_SRC`:** `58` (`NATV_SRC_FREED_VP`, `0 B` AP/CP RX caves)

---

## 1. Overview

`freed_vp_c2_v1` turns a stock Sony a7C II (Ver. `2.01`) into a plug-and-play **60 Hz `FreeD` D1 Virtual Production camera** and **offline `SMPTE RIS camdkit` VFX matchmove logger** — running 100% in volatile RAM with zero NVRAM writes, zero NAND writes, zero `/tmp/` usage, and zero floating-point/SIMD instructions:

1. **Standard 29-Byte `FreeD` D1 UDP 60 Hz Stream (LAN-Only Fail-Closed):**
   - Streams exact BBC / Unreal Engine 5 LiveLink / Blender / Aximmetry / DaVinci Fusion `FreeD` D1 packets over non-blocking UDP (`UDP :40000` by default, configurable via `/PRIVATE/CINEMALAB/FREED.CFG`).
   - Enforces a strict **RFC1918 / link-local / loopback destination guard** (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`, `169.254.0.0/16`, `127.0.0.0/8`): any public IPv4 address fails closed before `socket()` is even called (`0` sockets opened, `0` packets sent).
2. **Simultaneous or Offline `SMPTE RIS camdkit` JSON Sidecars:**
   - Records a bounded ring of up to `2,400` frame-stamped IMU + focal + focus + aperture + shutter + SMPTE timecode samples during `REC` in an `mmap`'d scratch buffer (cleanly `munmap`'d on `Off` or Level 38 Put-Back).
   - Flushes `/PRIVATE/CINEMALAB/FREED_<CLIP>.JSON` on `REC 1 -> 0` stop via strict 0-NAND `libInfraFsys.so` removable-SD mount resolution.
   - Automatic lock-free fallback to Wave 40 **Vintage Lens Bank (`vintage_lens_c2_v1`, `'VLNS'` HUD `+0x0200`)** whenever an unchipped manual/vintage lens reports `0 mm` on the E-mount bus.
3. **Interactive `NATV` Live Telemetry Card & REC-Persistent Corner Pill:**
   - Displays live `P/Y/R` degrees, `FOCAL mm`, `FOCUS m`, `F-STOP`, `DST IP:PORT`, `TX HZ`, and packet/sample counters in a `NATV_KIND_CARD_CENTER` card.
   - **`[CTR]`** zeroes/tares the current world orientation origin in-place; **`[MENU]`** minimizes to a persistent `"FREED 60HZ :40000"` (`NATV_PF_SHOW_REC`) corner pill.
4. **Companion Host Tool (`tools/freed_vp_receiver.py`):**
   - Pure-Python (stdlib-only) `FreeD` D1 UDP receiver, Unreal Engine 5 LiveLink packet/cadence validator (`--ue5-check`), and Blender 4.x `.py` camera-animation importer generator (`--to-blender`) with strict identifier sanitization (`ast.parse()`-verified).

---

## 2. Disjoint Ver. `2.01` Resource Allocation & Verified Firmware Addresses

### 2.1 Donor Radio-List Leaf & Orphan Rows (`0` Collisions Across 114 Existing `appFw.so` Headers)
- **Donor Leaf (Gold Wave 40 Radio-List Archetype):** `LEAF_MID = 0x026D`, `LEAF_VA = 0x05A30DA0`, `LEAF_GRP = 612`, `LEAF_SID = 0x06DC`
  - Stock invariants verified in `appFw.so`: `en9 == 0`, `scr = (0x02E1, 0x04B7)`, `stmv = 0x0101`, `cond = 0x01BF20E0`, `sub_link (+0xBC) = 0x0B81`, `0` Tab `0..7` refs, `1` dead parent container (`cid=0x0266 @ 0x05AC1E98`, `vis4c == 0 && vis4e == 0`).
- **6 Orphan Rows:** `0x01A9 r[58..63]` (`ROW_OWNER_VA = 0x059FA610`, `en9 == 0`, `0` container parents) at `ROW_BASE_VA = 0x059A1568`
  - Aliases: `[1508, 1509, 1510, 1511, 1512, 1513]`
  - RB-tree relocation (`0x07602F70`): `grp 416 -> 612`
- **AP/CP RX Caves:** **`0 B`** (zero text caves).

### 2.2 Verified `appFw.so` Ver. `2.01` PRM Getters & RAM Slots (`17/17` Prologue-Verified at Build & Runtime)

| Signal | PRM / Function | Ver. `2.01` Getter VA | Ver. `2.01` RAM Slot | Notes |
|---|---|---|---|---|
| IMU Error Flag | `PRM 0x02D1` | `0x02861BFC` | `0x07E66A50` (`u32`) | `0` = valid (`set_digital_level @ 0x02668cd0`) |
| IMU Roll | `PRM 0x0F92` | `0x0287A598` | `0x07E82758` (`u32`) | Whole degrees `[0..359]` -> normalized `(-180..+180]` |
| IMU Pitch | `PRM 0x0F93` | `0x0287A5C0` | `0x07E82778` (`i32`) | Whole degrees `[-90..+90]` |
| Focal Length (`0.1 mm`) | `PRM` optics | `0x028805A8` | `0x07EAF728` (`u32`) | `40..20000` (`4.0..2000.0 mm`); Vintage Lens fallback if `0` |
| Focus Distance (`mm`) | `PRM` optics | `0x0287A8B8` | `0x07E829D8` (`u32`) | `0x7FFFFFFF` = infinity -> `0xFFFFFF` FreeD / `null` JSON |
| Focus Encoder Cur / Max | `PRM` lens | `0x0287A888` / `0x0287A860` | `0x07E829B8` / `0x07E82998` | Optional encoder-tick mode (`focus_unit=encoder`) |
| Aperture (`f * 100`) | `PRM` optics | `0x0286432C` | `0x07E69DB8` (`u16`) | Falls back to Cine Iris `0x07F03288 / 0x07F032A0` |
| Shutter (`num/den`) | `PRM` exp | `0x02864258` | `0x07E69CC0` / `0x07E69CC4` | Fractional shutter speed |
| APS-C / Super35 Crop | `PRM` crop | `0x028803B0` | `0x07EAFE20` (`u32`) | Selects `35.6x23.8 mm` FF vs `23.5x15.6 mm` S35 in `camdkit` |
| REC Status / Master | `PRM` rec | `0x0288603C` / `0x0288604C` | `0x07F45290` / `0x07F452A0` | Drives `REC 0->1` ring start & `REC 1->0` JSON flush |
| SMPTE Timecode | `PRM` tc | `0x02882A38` | `0x07E91620` (`u32`) | Packed BCD `HH:MM:SS:FF` |
| Clip Name | `PRM` clip | `0x028826AC` | `0x07F3E970` (`char[]`) | Sanitized to `[A-Za-z0-9_-]` stem |
| Movie Format / FPS | `PRM` mov | `0x028818D8` / `0x02881900` | `0x07F2F550` / `0x07F2F570` | Maps capture frame rate (`24000/1001`, `25/1`, `30000/1001`, `50/1`, `60000/1001`, etc.) |
| `dlsym` PLT / GOT | `appFw.so` | `0x0165E810` | GOT `0x05BC1C10` | GOT non-zero & outside `appFw.so` guarded before call |
| Vintage Lens Peer | Wave 40 leaf | `0x05A87150 + 0xA8` | `H.data + 0x0200` (`'VLNS'`) | Lock-free read-only peer discovery for manual lenses |

### 2.3 Verified `libInfraFsys.so` Exports (`0`-NAND Strict Removable-SD Guard)
`Fsys_GetMountDrives` (`0x31cb4`), `Fsys_GetDriveLetter` (`0x321b0`), `Fsys_Open` (`0x322c0`), `Fsys_Close` (`0x3246c`), `Fsys_Read` (`0x325bc`), `Fsys_Write` (`0x327d8`), `Fsys_Flush` (`0x33494`), `Fsys_Mkdir` (`0x34114`).  
Device probing exclusively inspects removable SD nodes (`/dev/mmcaa`..`/dev/mssdadp1`) cross-checked against `Fsys_GetMountDrives()` and the Ver. `2.01` mount table at `appFw.so + 0x07E5D0F8` (3 slots x `0x70 B`) filtered strictly by `fvp_fsys_is_removable_dev()`. Internal NAND flash partitions and `/tmp/` are never touched.

---

## 3. Menu Modes (6 Radio-List Rows)

| Row | Alias | Label | Behavior |
|---:|---:|---|---|
| 0 | `1508` | `Off` | Stops worker & UDP cleanly, flushes any in-progress take, unmaps scratch, clears `NATV` card & pill. |
| 1 | `1509` | `FreeD D1 60Hz (LAN)` | Streams 29-byte `FreeD` D1 UDP at configured Hz (`60 Hz` default) to RFC1918 LAN target + `NATV` live card (`[CTR]` Tare / `[MENU]` Pill). |
| 2 | `1510` | `FreeD + camdkit Log` | Simultaneous 60 Hz `FreeD` D1 UDP stream + REC-stop `SMPTE RIS camdkit` JSON sidecar to SD. |
| 3 | `1511` | `camdkit Sidecar Only` | Offline VFX matchmove logger (`0` UDP sockets, zero Wi-Fi required) — writes `/PRIVATE/CINEMALAB/FREED_<CLIP>.JSON` on REC stop. |
| 4 | `1512` | `Zero/Tare Origin` | 1-tap zeroes current Pitch/Yaw/Roll origin (keeps any active stream/logger running uninterrupted). |
| 5 | `1513` | `Live VP Telemetry RO` | 100% read-only `NATV_KIND_CARD_CENTER` (`0` UDP sockets, `0` SD writes) with `[CTR]` Tare & `[MENU]` Pill. |

---

## 4. Exact 29-Byte `FreeD` D1 Wire Format

All multi-byte fields are **big-endian**, using 100% pure-integer fixed-point arithmetic (zero FP/SIMD):

| Bytes | Field | Type | Scale / Convention |
|---:|---|---|---|
| `0` | Message Type | `u8` | `0xD1` (`FreeD` D1 Position/Orientation) |
| `1` | Camera ID | `u8` | `0..255` (default `1`, configurable via `cam_id`) |
| `2..4` | Pitch | `s24` BE | `1 / 32768 deg` (`[-180..+180]`, saturated to `[-8388608, +8388607]`) |
| `5..7` | Yaw | `s24` BE | `1 / 32768 deg` (`[-180..+180]`) |
| `8..10` | Roll | `s24` BE | `1 / 32768 deg` (`[-180..+180]`) |
| `11..13` | Pos X | `s24` BE | `1 / 64 mm` (from `FREED.CFG` rig origin `x_mm`) |
| `14..16` | Pos Y | `s24` BE | `1 / 64 mm` (`y_mm`) |
| `17..19` | Pos Z | `s24` BE | `1 / 64 mm` (`z_mm`) |
| `20..22` | Zoom | `u24` BE | `0.1 mm` focal length (`35.0 mm -> 350`) |
| `23..25` | Focus | `u24` BE | Focus distance in `mm` (`0xFFFFFF` = infinity; or raw encoder ticks if `focus_unit=encoder`) |
| `26..27` | Spare | `u16` BE | `0x0000` |
| `28` | Checksum | `u8` | `(0x40 - sum(bytes[0..27])) & 0xFF` |

---

## 5. Configuration (`/PRIVATE/CINEMALAB/FREED.CFG`)

Optional plain-text `key = value` file on the removable SD card (`<= 2048 B`):

```ini
# /PRIVATE/CINEMALAB/FREED.CFG — strict RFC1918 / link-local / loopback only!
ip = 192.168.1.50
port = 40000
cam_id = 1
hz = 60
smooth = 0
yaw_deg = 0
x_mm = 0
y_mm = 0
z_mm = 1500
focus_unit = mm
broadcast = 0
```

- **Fail-Closed Destination Guard:** If `ip` parses as a public IPv4 address (e.g., `8.8.8.8`), multicast, or invalid string, the worker immediately aborts with `FVP_ERR_PUBLIC_IP`, posts `"FREED: PUBLIC IP BLOCKED"`, unmaps scratch, and sends **0 packets**.
- If `FREED.CFG` is absent, `FreeD` defaults to the camera's active RFC1918 Wi-Fi `/24` subnet broadcast (or `192.168.122.255` fallback) on UDP port `40000`.

---

## 6. `SMPTE RIS camdkit` JSON Sidecars & Host Companion (`tools/freed_vp_receiver.py`)

Each completed take writes `/PRIVATE/CINEMALAB/FREED_<CLIP>.JSON` (`schema: "smpte.ris.camdkit.freed.v1"`, `privacy_redacted: true`) containing static camera/sensor dimensions, lens source/model, capture frame rate, and per-sample `frame`, `t_ms`, `tc`, `tracker.rotation_deg` (`pitch`/`yaw`/`roll`), `tracker.translation_mm` (`x`/`y`/`z`), and `lens` (`pinhole_focal_length_mm`, `focus_distance_m` or `null` for infinity, `f_number`, `shutter`).

### Host CLI Workflows (`tools/freed_vp_receiver.py`)
```bash
# 1. Verify live FreeD D1 60 Hz packets for Unreal Engine 5 LiveLink
python -B tools/freed_vp_receiver.py --port 40000 --ue5-check

# 2. Live UDP telemetry monitor (optionally record stream directly to camdkit JSON)
python -B tools/freed_vp_receiver.py --port 40000 --record take01.json

# 3. Convert on-camera /PRIVATE/CINEMALAB/FREED_C0042.JSON to a Blender 4.x camera script
python -B tools/freed_vp_receiver.py --to-blender FREED_C0042.JSON -o import_C0042.py

# 4. Run built-in receiver & Blender generator self-test
python -B tools/freed_vp_receiver.py --selftest
```

### Unreal Engine 5 LiveLink Setup
1. Enable the built-in **LiveLinkFreeD** plugin in Unreal Engine 5.
2. Open **Window -> Virtual Production -> Live Link -> + Source -> FreeD Source**.
3. Set UDP port `40000` (matching `FREED.CFG`), select the matching `Camera ID`, and bind a **CineCameraActor** (`35.6 x 23.8 mm` FF or `23.5 x 15.6 mm` S35 filmback).

---

## 7. Honest Hardware & Ver. `2.01` Limitations

- **2-Axis AP IMU (Pitch & Roll) at 1° Granularity:** Disassembly of Sony Ver. `2.01` `appFw.so` (`set_digital_level @ 0x02668cd0`) proves that AP RAM exposes `PRM 0x0F93` (Pitch) and `PRM 0x0F92` (Roll) as integer whole degrees (`sdiv` by 10 from 0.1° sensor input), and does **not** expose a magnetometer or absolute magnetic yaw heading. Yaw is therefore derived from configurable `yaw_deg` + pure-integer deadband yaw-rate integration + 1-tap Tare origin (not compass/optical heading).
- **3-DoF Orientation + Static Rig Origin (No Optical SLAM):** `FreeD` `X/Y/Z` values reflect the static tripod/jib origin configured in `FREED.CFG` (`x_mm`, `y_mm`, `z_mm`). For full 6-DoF dolly/crane translation, combine with an external optical/encoder tracker or set static rig height for nodal pans/tilts.
- **Unchipped Manual Lenses:** Lenses without electronic E-mount contacts report `0 mm` focal length on the stock bus; `freed_vp_c2_v1` automatically falls back to Wave 40 **Vintage Lens Bank (`'VLNS'`)** when active.
- **No Wi-Fi Auto-Connect:** The user connects the a7C II to their local LAN/AP via Sony's native Network menu first (zero credentials stored or modified by this module).
- **Volatile RAM Only:** Like all Cinema Lab Level 37 patches, `freed_vp_c2_v1` lives strictly in volatile RAM and vanishes cleanly on power-off or Level 38 Put-Back.

---

## 8. Build Artifacts & Full Verification Matrix

Staged cleanly under `.build_work/build_freed_vp_v1/`:

| Artifact | Size | Headroom (`<= 65,520 B`) | SHA-256 |
|---|---:|---:|---|
| `libJit_c2_level36_freed_vp_c2_v1.so` | `41,480 B` | `24,040 B` | `e3557ec3f17966e23bb47df303c1ce55efad78c2f07234f9c55a6dfdc0bf028e` |
| `libJit_c2_level37_freed_vp_c2_v1.so` | `43,344 B` | `22,176 B` | `0792369fd4bdf5de88146fbad44318d79a078fb9ed8a32836786c0c1d7724baf` |
| `libJit_c2_level38_freed_vp_c2_v1.so` | `43,112 B` | `22,408 B` | `d2bbebb4a6802795b6050ff89bb272a3a1c968c9505361e7ec88e8580994d9a6` |
| Embedded PIC block (`pb_block`) | `30,320 B` | code `0x40..0x6640`, rows `0x7220` | `0` ADRP, `0` LSE, `0` FP/SIMD, `0` ABS64/RELATIVE, Section 1B `0` ptrs |

### Verification Gates Executed & Passed
1. **Source Hygiene Audit:** `0` `/tmp/`, `0` `/dev/nflash*`, `0` NVRAM, `0` `M4ROOT`, `0` `LICENSE_TYPE_*`, strict RFC1918 + GOT + 0-NAND `libInfraFsys.so` verified.
2. **Ver. `2.01` Binary ABI Audit:** `17/17` `appFw.so` PRM getters + `dlsym` GOT `0x05BC1C10` + `8/8` `libInfraFsys.so` exports verified directly against unpacked Ver. `2.01` ELF images.
3. **Donor Leaf & AP Collision Audit:** Leaf `0x026D` + 6 orphan rows `0x01A9 r[58..63]` (RB `416->612`), **`0` collisions across `114` existing `appFw.so` headers**.
4. **ELF64 Relocation & Capstone PIC Audit:** `0` `R_AARCH64_ABS64`/`RELATIVE` across `318` relocs, `0` `.data.rel.ro*`, `0` ADRP, `0` ARMv8.1 LSE, `0` FP/SIMD insns & regs, Section 1B `0` internal ASCII ptrs, lock-free `fvp_get()`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`, `0` `pwrite64` in L36.
5. **Windows Host Zig CC C Test (`-Wall -Wextra -Werror`):** `89 passed, 0 failed` (+ `camdkit` JSON dump parsed & validated).
6. **Ubuntu WSL Native GCC Test (`-O2 -Wall -Wextra -Werror`):** `LOOPBACK_UDP=PASS`, **`131 passed, 0 failed`** (live loopback UDP `sendto`/`recvfrom`, `[CTR]` tare, `[MENU]` pill, REC-stop JSON flush, Row 5 RO 0-UDP/0-SD check, public IP `8.8.8.8` fail-closed rejection, L38 `fvp_putback` clean teardown).
7. **WSL2 QEMU AArch64 (`cortex-a53`) Static Test:** `LOOPBACK_UDP=PASS TARGET=AArch64`, **`131 passed, 0 failed`**.
8. **Python Companion Receiver & Blender Export Tests:** `freed_vp_receiver.py --selftest` PASS + `test_freed_vp_receiver.py` **`4/4` tests OK** (C<->Python bit-exact wire parity, saturation/corruption rejection, live localhost UDP loopback + UE5 check, Blender `.py` `ast.parse()` + mock-`bpy` execution + code-injection defense).
9. **`c2_level_run --selftest`:** Level 36 (`36/36`), Level 37 (`36/36`), Level 38 (`36/36`) — **`36/36 x 3 PASS`**.
10. **Solo Layer-1 QEMU Smoke:** `all_ok=True`, `menu_walker ok` (`112` containers, `1,425` leaves, `0` leaks), `live_leaf_leaks=0/962`, `didx=0x026d`, **`6/6` transitions & `6/6` runtime labels**, clean L38 put-back (`appfw_text_restored=true`, `cp_diff_bytes=0`).
11. **macOS Apple Silicon Mach-O Guards:** `test_macos_macho_compile.py --static-only` PASS + direct `zig cc -target aarch64-macos -O2 -Wall -Wextra -Werror -DHOST_TEST=1 -c test_freed_vp_v1.c` compiled cleanly (`rc=0`).
