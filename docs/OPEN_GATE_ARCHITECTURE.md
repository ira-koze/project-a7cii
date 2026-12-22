# Open Gate Architecture — Sony ILCE-7CM2 (a7C II, Ver. 2.01)

This document details the verified 3-CPU Open Gate recording and playback architecture for the Sony **ILCE-7CM2** (a7C II, firmware Ver. `2.01`, SoC `CXD90057` BIONZ XR, 33 MP full-frame `IMX710` CMOS sensor). All addresses, timing calculations, and module structures are derived directly from offline static analysis of Ver. `2.01` binaries and host-tested freestanding C/assembly implementations.

---

## 1. IMX710 Full-Height Sensor Readout Math

The ILCE-7CM2 shares the 33 MP `7008×4672` (`3:2`) `IMX710` sensor with the ILCE-7M4 (a7 IV), driven by a `72 MHz` INCK reference inside `cpapp-b.bin` (load base `CP_BASE = 0x00108000`, timing logic at `0x98bcbe`, `0x98deb4`, `0x131168`, `0x131490`; window/timing tables at `0xee01d6`, `0xee0c62`, `0xde9ca4`, `0xdea154`, `0xdea424`, `0x10fdcb0`).

### Verified IMX710 ADC & HMAX Silicon Floors

| ADC Bit Depth | Minimum `HMAX` (clocks/row) | Line Time @ `72 MHz` | Primary Movie Drive Modes |
| --- | --- | --- | --- |
| **11-bit** | `356` | `4.944 µs` | `0x0821` (APS-C 4K 50p/60p), `0x0ae0` (1080p 100p/120p), `0x5020` (`2334×1558` 3:2 binned) |
| **12-bit** | `488` | `6.778 µs` | `0x08c0` (FF 4K 23.98p), `0x0880` (FF 4K 25p PAL / 29.97p NTSC), `0xa100` (`7008×4672` 3:2) |
| **14-bit** | `1042` | `14.472 µs` | Full-resolution stills |

### Key Drive Modes & Full-Height Readout Budgets

`cpapp-b.bin`'s stream-0 window table (`0xee01d6`, stride `0x26`) maps each movie drive mode to its sensor crop window and vertical timing:

| Drive Mode | Table Entry | Stock Window | Open Gate Window | Frame Budget vs Readout (`ReadStart + Active + Footer`) | Verdict |
| --- | --- | --- | --- | --- | --- |
| `0x08c0` | `win[10]` (NTSC `23.98p` FF) | `7008×3942` (16:9) | **`7008×4672` (3:2)** | `41.708 ms` frame vs `~33.89 ms` readout (`188 + 4672 + 16 = 4876` rows) | **LIVE (`ogsq_c2_v1`, `og57n_c2_v1`, `ogan7008_c2_v1`)** |
| `0x0880` | `win[9]` (PAL `25p` FF) | `7008×3942` (16:9) | **`7008×4672` (3:2)** | `40.000 ms` (`V = 2880×2 = 5760` rows) vs `4876` rows (`+884` rows margin) | **LIVE (`ogsq880_c2_v1`, `og57n880_c2_v1`, Beyond-5.7K PAL)** |
| `0x0880` | `win[9]` (NTSC `29.97p` FF) | `7008×3942` (16:9) | `7008×4672` *(stock HMAX)* | Stock `H_avg=500.5, V=4800` (`33.367 ms`) vs `4876` rows (`33.895 ms`) → **`-76` rows overflow** *(conditionally feasible only via `0xdea154[9]` HMAX `490+2/7`, `V=2450` tightening; left stock 16:9 in auto-safe modes)* | **Stock 16:9 Fallback** *(see [Honest Limits](HONEST_NO_GOS_AND_LIMITS.md))* |
| `0x0821` | APS-C `4K 50p/60p` | `4608×2592` (S35) | Stock 16:9 | Disjoint from `0x08c0` / `0x0880` | **Auto-Safe Stock 16:9** |
| `0x08c1` | APS-C `4K 24p/30p` | `4608×2592` (S35) | Stock 16:9 | Disjoint from `0x08c0` / `0x0880` | **Auto-Safe Stock 16:9** |
| `0x0b20` | FF `1080p 50p/60p` | `2334×1314` (16:9) | Stock 16:9 | `win[6]` (`0x5020`, `2334×1558` 11-bit) finishes in `8.515 ms` (`+1652` rows @ 60p) | **Stock 16:9** *(future R&D candidate)* |
| `0x0ae0` | FF `1080p 100p/120p` | `2334×1314` (16:9) | Stock 16:9 | `1722` rows @ `H=356` min takes **`8.515 ms` (`117.4 fps` max)** → **physically impossible at `119.88p` (`8.342 ms`)** | **Hard Silicon Ceiling @ 120p NTSC** |

> Oversampled **1080p 3:2 Open Gate (`1920×1280`)** at `24p` (NTSC) / `25p` (PAL) requires **zero extra sensor patches**: `XAVC S HD 24p/25p` and `XAVC S-I HD 24p/25p` natively reuse the exact `7008×4672` full-frame `0x08c0` / `0x0880` readout and downsample through `cpapp` directly to `1920×1280`.

---

## 2. Three-Processor Open Gate Pipeline

Open Gate on BIONZ XR spans three distinct processors that must agree on raster dimensions, buffer allocations, and metadata on every recording and playback cycle:

```text
┌────────────────────────────────────────────────────────────────────────────┐
│ 1. Sensor / ISP Coprocessor — cpapp-b.bin (ARMv7 Thumb-2, VA 0x00108000)   │
│    • DMM raw write buffer: dmmwb4688_c2_v1 (4688-row buffer)               │
│    • Sensor + Scaler-1:    ogsq / og57n / ogan7008 (0x8c0 NTSC / 0x880 PAL)│
│    • Scaler-2 + YC pool:   SyncRCCalc.cpp (0x4d4298), 0x4c0e14, 0x4be72c   │
│    • Rear LCD 3:2 preview: lcdfill_c2_v2 (preserves native AF frames)      │
└───────────────────────────────┬────────────────────────────────────────────┘
                                │ YC Frame Buffers (DMM RAM)
                                ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ 2. Video Codec DSP — av-cam.bin (Imola2, physical AVCAM_PHYS 0x401000000)  │
│    • Encoder descriptors (0x39188c, stride 0x90) & profiles (0x3a901c,     │
│      stride 0x100) for 23.98p (f8=5) and 25p (f8=3) ONLY                   │
│    • Clip-format table (0x38f734: 7680x4320 -> 1920x1280 code 26)          │
│    • Playback Imola2 decoder table (0xbfe2c8 4K 2560 dpb=6, 0xbfe2f0 HD)   │
└───────────────────────────────┬────────────────────────────────────────────┘
                                │ ES / MP4 Mux & Playback Control
                                ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ 3. Linux Media Process — libmpr.so (AArch64 ELF, RX cave 0x2e4540..0x2e5000│
│    • g_videoParamComb[0..12] (0x2cdb08) kept 100% STOCK                    │
│    • Frame-rate-gated RX hooks: SetEncOpenParam (0xd2cbc),                 │
│      SetEncOpenParam2 (0xd2f9c), MP4TrackMerge (0x21f2f8), HEVC elst       │
│    • Universal 4K+1080p playback & level_idc gates (play2560_c2_v2)        │
│    • Instant >4K Proxy Playback Redirect v2 (play57proxy_c2_v2)            │
└────────────────────────────────────────────────────────────────────────────┘
```

All patches are applied in volatile RAM only via a single USB service-mode session (`tools/apply_a7cii_suite.py`), using stock-byte verification guards before every write and automatic rollback on any mismatch.

---

## 3. Auto-Safe Multi-Format Architecture (`4K`, `5.7K`, `6.9K`)

Early unconditional Open Gate patches overwrote `cpapp` `SIZE_TABLE[3]` (`0x1a531c8`), `libmpr.so` `g_videoParamComb`, and `0x1a533b4 = 3` globally. Switching to `30p`, `50p`, `60p`, `100p`, `120p`, `1080p`, or `Proxy` after applying those patches caused resolution mismatches or `FW: FATAL! Mode/GetInfo.cpp:1184` crashes.

The Auto-Safe architecture leaves Sony's static tables **100% stock** and gates every raster override strictly by active frame rate (`cpapp` `Fr` and `libmpr` `DefStruct::FrameRate`) and stream role (`is_sub`, bitrate enum).

### A. Dual-Res Auto-Safe `4K 3:2` + `1080p 3:2` (`--mode 4k`, Default)

- **Coprocessor (`outsz2560_safe_c2_v3` / `outsz2560_safe_pal_c2_v3`, L16/17, built by `tools/builders/build_cp_safe_v3.py`):**
  - Keeps `SIZE_TABLE` (`0x1a53130`) 100% stock and leaves `SyncRCCalc` Cases 0/1 (`0x4d438a..0x4d43a0`) 100% stock.
  - Branches Movie-only `SyncRCCalc.cpp` (`0x4d43b0` Case 3 4K UHD → `0x00c2f400`, `0x4d43cc` Case 5 1080p HD → `0x00c2f438`; Proxy uses separate `SyncProxyCalc @ 0x4d5bd4` and stays 100% stock 16:9) into two 56-byte Thumb-2 cave stubs checking **BOTH** `[r6, #0x88] == TARGET_FR` (`3` NTSC / `2` PAL) **AND** `([r8, #0xc]->[0xb98] & 7) not in {2, 4, 6}` (stock S&Q `0x4be2bc` + Time-Lapse `0x4d810c`/`0x4bf5d4` predicates):
    - Normal Movie `24p` (NTSC) / `25p` (PAL) emits **`3840×2560`** (`0x0a000f00`) for 4K and **`1920×1280`** (`0x05000780`) for 1080p.
    - All other frame rates (`30/50/60/100/120p`), S&Q Motion, and Time-Lapse emit stock `16:9` (`3840×2160` / `1920×1080`).
  - **NTSC `0x880` Split-Record Un-Sharing (`0x273220 -> 0x00c2f490`):** Bundled in `outsz2560_safe_c2_v3` (Wave 3 fix) so switching to NTSC 4K `30p` (`0x880`) restores stock `3942`-row L/R ISP split records instead of reading `ogsq_c2_v1`'s `4688`-row records!
- **Encoder + MP4 Muxer (`ogfile2560_safe_c2_v3` / `_pal`, L19/20, built by `tools/builders/build_ogfile2560_safe_v3.py`):**
  - **`av-cam.bin`:** Verified 4K 3:2 writes (`XAVC HS 4K`, `XAVC S 4K`, `XAVC S-I 4K` @ `23.98p`/`25p`, including `prof+0x90 -> 2560` across all 21 4K AVC profiles while keeping upstream `lv=0x33/0x96` for native `play2560_c2_v2` playback) + verified 1080p 3:2 writes (`12` main descriptors `f0 in {0x04, 0x18}, f4 == 0, f8 in {3, 5}`, `prof+0xa7 -> 0x33` AVC Level 5.1, `prof+0x90 -> 1280`, clip-format row 2 `0x38f734` `7680×4320 code 4 -> 1920×1280 code 26`, and `XAVC S-I HD` dual-core split rows `+0x56: 544 -> 640`). Zero Proxy, S&Q (`f4 != 0`), Streaming, or `30p/50p/60p/100p/120p` descriptors are touched.
  - **`libmpr.so` RX cave `0x2e4700..0x2e49c0` (`704 B`, `0` ADRP/ADR, `0 B` `.data`/`.bss`/`.rodata`):** Compiled from `tools/src/og_height_resolver_v3.c` + `og_libmpr_trampolines_v3.S` (host-tested across **`144,771`** checks). Gates every hook on `is_sub == 0u && sq_mode == 0u`:
    - `0x0d2cbc` (`SetEncOpenParam`, `fr` @ `[x20, #0x770]`, `sq_mode = w22`)
    - `0x0d2f9c` (`SetEncOpenParam2`, `fr` @ `[x20, #0x78c]`, `sq_mode = w22`, `is_sub = 1` — **never** alters Proxy/sub streams)
    - `0x11e3b4` (`ldrh w2,[x21,#0x138]` → `ldr w2,[x21,#0x134]`) passes exact `sq_mode` (`0`=Movie, `1`=S&Q, `2`=Time-Lapse) via unused `[x1, #0x28]` to **both** sync (`0x11e480`) and async (`0x116b7c`) `MP4TrackMerge` (`0x21f2f8`), covering `case_id == 0` (XAVC S 4K 8-bit 4:2:0) and explicitly excluding Proxy bitrates `{2, 6, 26..30}` on AVC 8-bit HD case 1.
  - Leaves `NonRealTimeMeta` XML intact so both native in-camera playback and **Gyroflow** `ILCE-7CM2` gyro stabilization work seamlessly.

### B. Auto-Safe Multi-Format `5.7K 3:2` & `6.9K 2.4:1` (`--mode 5.7k`, `--mode 6.9k`)

Built by `tools/builders/build_cp_safe_v3.py` (`og57cp_safe_c2_v2` / `_pal`, `ogan69cp_safe_c2_v2` / `_pal`, using `cp_split880_stub.bin` generated via `build_og57_69_cp_safe_v1.py`) and `tools/builders/build_ogfile57_69_safe_v2.py` (`ogfile57_safe_c2_v2` / `_pal`, `ogfile69_safe_c2_v2` / `_pal`), eliminating **all** real-hardware hazards found in legacy patches:

1. **Eliminates `1080p` `FW: FATAL! Mode/GetInfo.cpp:1184` (`0x4c0e50`):** Keeps `0x1a533b4 = 0` stock. In-place Thumb-2 rule at `0x4c0e14..0x4c0e2d` grants `4` scaler units (`r1 = 4`) **only** when `is_split == 1 && size_class == 3 (4K UHD) && Fr == TARGET_FR`.
2. **S&Q/Time-Lapse-Safe Conditional YC Buffer Pool (`0x4be72c -> 0x00c2fd50`):** Keeps `0x1a531cc = 0x2d9` and YC Case 1 (`0x4be6e6..0x4be6fc`) 100% stock. DMM row 241 (`0x025b8670/74`) repurposes unopenable `0x446` → `0x43f` (6 × `30.8 MB` units, key `0x5f2`). The 48-byte `yc_4k_pool` cave stub (`0x00c2fd50..0x00c2fd80`) selects `0x43f` **only** when `[fp, #0x4f4] == TARGET_FR` AND `([sp, #8]->[0xc]->[0xb98] & 7) not in {2, 4, 6}`, else stock `0x2d9`.
3. **S&Q/Time-Lapse-Safe `SyncRCCalc.cpp` (`0x00c2f400..0x00c2f470`):** Keeps `0x1a531c8` stock. Emits `5760×3840` + `1920×1280` (5.7K) or `6912×2880` + stock `1920×1080` (6.9K) **only** when `Fr == TARGET_FR` AND not S&Q/Time-Lapse — completely preventing the 14.4 MB YC buffer overrun during S&Q 24p/25p!
4. **NTSC `0x880` (4K `29.97p` FF) Split-Record Un-Sharing (`0x273220 -> 0x00c2f490`):**
   - In `cpapp-b.bin` `0x2731f8`, drive modes `0x8c0` (NTSC 24p) and `0x880` (NTSC 30p / PAL 25p) both branch to `0x2734aa`, sharing the split-record pair `0xd57c18` (`3000 B`) + `0xd587d0` (`3000 B`). On NTSC 4K/5.7K/6.9K, `ogsq_c2_v1` / `og57n_c2_v1` / `ogan7008_c2_v1` overwrites those records for `4672`/`4688` sensor rows while leaving `0x880` at `3942` rows.
   - `cp_split880_stub.c` (compiled into `cpapp-b.bin` `.text` tail cave `0x00c2f490..0x00c2fd44`, `2,228 B`, `0 B` `.data`/`.bss`, `0` external calls) intercepts `0x880` at `0x273220` and lazily LZSS-decompresses the bit-exact `6,000 B` stock records into verified unused full-RW RAM `0x00114000..0x0011576f` (`STOK` magic at `0x00115770`), restoring clean stock 4K 30p recording! *(Generated locally from your own unpacked `cpapp-b.bin`; never shipped in this repo.)*
5. **S&Q-Guarded HEVC `elst`, Level 5.1 1080p Profiles & Built-In `XAVC S-I 4K` (`libmpr.so` RX cave `0x2e4700..0x2e4a90`, `912 B` padded / `904 B` raw, `0` ADRP, `0 B` `.data`/`.bss`/`.rodata`):**
   - Compiled from `tools/src/og_57_69_resolver_v2.c` + `og_57_69_trampolines_v2.S` (**`441,795`** host checks PASS).
   - Hooks `0x0d2cbc`, `0x0d2f9c`, `0x21f2f8` (with `0x11e3b4` `sq_mode` relay and `case_id == 0` XAVC S 4K 8-bit), and **`0x11e420`** (setting HEVC edit list `elst = 0` **only** on normal-movie `sq_mode == 0` XAVC HS 4K `comb 5/7` at target FPS so `30p/50p/60p/100p/120p` and S&Q/Time-Lapse HEVC keep stock `csel` B-frame edit lists).
   - Fixes all 12 `1920×1280` 1080p AVC profiles in 5.7K (`prof+0xa7 -> 0x33` Level 5.1, `prof+0x90 -> 1280` → `0/45` profile defects) and bakes in the `24` verified `24p/25p` `XAVC S-I 4K` `av-cam.bin` profiles.
   - Preserves `0x220868` (`stsd` 8K branch) and `0x22247c` (`PROF` 8K branch) with zero overlap against `play57proxy_c2_v2`.
   - **Full-Frame Only Warning (`5.7K` / `6.9K`):** Keep **`APS-C S35 Shooting = Off`** in `5.7K` and `6.9K` 24p/25p — APS-C selects unpatched 16:9 sensor mode `0x08c1` (`4608×2592 < 5760×3840`), and `libmpr.so` has no APS-C flag.

### Auto-Safe Recording Matrix

| Camera Menu Setting | `--mode 4k` | `--mode 5.7k` | `--mode 6.9k` |
| --- | --- | --- | --- |
| **XAVC HS / S / S-I 4K @ `24p` (NTSC) or `25p` (PAL) (FF)** | **`3840×2560` (3:2)** | **`5760×3840` (3:2, 300M / S-I)** | **`6912×2880` (2.4:1, 300M / S-I)** |
| **XAVC S / S-I HD @ `24p` (NTSC) or `25p` (PAL)** | **`1920×1280` (3:2, L5.1)** | **`1920×1280` (3:2, L5.1)** | Stock `1920×1080` (16:9) |
| **Any 4K/HD @ `30p`, `50p`, `60p`, `100p`, `120p`** | Stock `16:9` | Stock `16:9` | Stock `16:9` |
| **S&Q Motion & Time-Lapse (ALL playback rates, Wave 3)** | Stock `16:9` | Stock `16:9` | Stock `16:9` |
| **720p / 1080p Proxy Stream (`Proxy = ON`)** | Stock `16:9` Proxy | Stock `16:9` Proxy | Stock `16:9` Proxy |

---

## 4. Beyond-5.7K PAL Modes & Codec Extensions

### Beyond-5.7K PAL Modes (`drive mode 0x880`, `XAVC S 4K 25p`, V90 SD Card Recommended)

Ported from the FX2 / a7C II upstream kit and wrapped with proxy-safe conditional `PROF` headers (`tools/builders/build_beyond_proxy_v1.py`, stripping the 3 unconditional `PROF` writes `0x221e1c`, `0x222258`, `0x22229c` so `play57proxy_c2_v2` handles `PROF` conditionally):

| Mode Flag | Resolution | Aspect / Pixel Aspect | Recommended Record Setting | Bitrate (`100M` / `140M` slot) |
| --- | --- | --- | --- | --- |
| `--mode 6.1k` | `6144×4096` | `3:2` (`PAR 1.000`) | `140M 4:2:2 10-bit` *(or `100M 4:2:0 8-bit`)* | `~300 Mbps` (I+P) |
| `--mode 6.5k` | `6528×4288` | Near-7K `3:2` (`PAR 0.985`) | **`100M 4:2:0 8-bit`** *(4:2:2 does not fit above ~25 MP)* | `~300 Mbps` (I+P) |
| `--mode 5.7k-4x3` | `5760×4224` | `4:3` (`PAR 1.100`, anamorphic) | `140M 4:2:2 10-bit` *(or `100M 4:2:0 8-bit`)* | `~300 Mbps` (I+P) |

> **Caution:** Beyond-5.7K PAL modes are **not** auto-safe across format/FPS switches — stay on `XAVC S 4K 25p` while loaded.

### Codec Flags (`--hevc25`, `--si-hevc`)

- **`--hevc25` (`hevc25_c2_v1`, PAL only) & `--hevc30` (`hevc25_c2_v1`, NTSC only):** Patches 2 instructions in `appFw.so` so `XAVC S 4K 25p` (PAL) or **`XAVC S 4K 30p` (29.97p NTSC, Wave 6 `--hevc30`)** `4:2:2 10-bit` records **HEVC (H.265)** instead of H.264/AVC. `--hevc25` is PAL-only; `--hevc30` is NTSC-only (`not --pal`, incompatible with `--hevc25`, `--si-hevc`, or PAL-only modes).
- **`--pro-bitrate` (`bitrate_4k_pro_c2_v1`, Wave 6 opt-in):** Pure `av-cam.bin` Rate-Control tuple boost across 32 4K/HD profiles (`0 B` code cave). **Strictly allowed ONLY on `--mode 4k` and `--mode menus-only`** (so it never overlaps `OG_AV_TBL` in `multi` / `5.7k` / `6.9k` / Beyond-5.7K; see [`WAVE6_FRONTIER_BREAKTHROUGHS.md`](WAVE6_FRONTIER_BREAKTHROUGHS.md)).
- **`--si-hevc` (`ogfilesih57p1_c2_v1`, `--mode 5.7k --si-hevc`):** Records `XAVC S-I 4K` as **5.7K All-Intra HEVC (H.265) 10-bit 4:2:2 @ ~300 Mbps** (every frame is a sync sample; uses `ogfile57_proxy_c2_v5` + `ogfilesih57p1_c2_v1`, V90 SD card required).

---

## 5. Universal In-Camera Playback Architecture

### A. Native 4K 3:2 (`3840×2560`) + 1080p 3:2 (`1920×1280`) Playback (`play2560_c2_v2` + `avdec_og_c2_v2`)

Loaded automatically across **all** Open Gate modes (so you can review 4K 3:2 and 1080p 3:2 clips even when currently booted into 5.7K or 6.9K mode):

1. **`avdec_og_c2_v2` (`av-cam.bin`, 3 data-only writes, `0 B` code touched):**
   - Decoder Table Entry 0 (`0xbfe2c8`): `4096×2160` → **`4096×2560`**, `dpb_size` (`0xbfe2d4`): `8` → **`6`** (`62.9 Mpx <= 70.8 Mpx` stock DPB; `14.06 MB <= 29.40 MB` stock `yc_unit 0x498` — zero DMM expansion needed).
   - Decoder Table Entry 2 (`0xbfe2f0`): `1920×1088` → **`1920×1280`** (`0xbfe2f2`: `0x0440 -> 0x0500`, `dpb_size = 3` untouched; `3.52 MB`/frame = **8× RAM headroom**).
2. **`play2560_c2_v2` (`libmpr.so` RX cave `0x2e4540..0x2e4680`, `320 B`, `0 B` `.data`/`.bss`):**
   - **17 verified gates** accepting `2160 || 2560` (`0x870 || 0xa00`) and `1080 || 1280` (`0x438 || 0x500`) across `CompareResolution` (`0x1811a4`, `0x1811b4`), `SizeToEnum` (`0x21eac8`, `0x21eabc`), `GetProfileId_AVC` (`0x21ee40`, `0x21ee38` — emits spec-compliant **AVC Level 5.1 `0x33`** via `0x21eeb8` for `1920×1280 = 9,600 MBs > Level 4.2 max 8,704 MBs`), `GetProfileId_HEVC` (`0x21ef9c`, `0x21efb0`), MP4 validators (`0x220a20`, `0x2215a0`), `XavcKey` tables (`0x241ef0`, `0x241fd0`, `0x241fd8`, `0x2421b4`, `0x2421bc`, `0x2424e0`), and `mpr::GetProfileLevel` (`0x0ca94c`).

### B. Instant `>4K` Proxy Playback Redirect v2 (`play57proxy_c2_v2`)

Why `5760×3840` / `6912×2880` / `6144×4096` / `6528×4288` cannot be natively decoded by Imola2 without rewriting `DmmCfg`: a 5.7K 10-bit YC frame exceeds stock `yc_unit 0x498` (`29.40 MB`) and `FrmBufLD` (`145.25 MB`) caps EBC DPB to ~4 frames.

`play57proxy_c2_v2` (`libmpr.so` RX cave `0x2e4ac0..0x2e5000`, `1,344 B`, `0 B` `.data`/`.bss`, `0` ADRP/ADR, `10/10` host test suites passing) solves in-camera review cleanly:

1. **Pre-Imola2 MP4 Probe & Transparent Redirect (`0x0ff364` `MoviePlayer::GetPbStartParam` + `0x100228` `MoviePlayer::ChangeContents`):**
   - Walks top-level MP4 boxes (including 64-bit `largesize` `mdat`) via `Fsys` PLTs (`0x7cdc0/0x7f550/0x7eb30/0x7e150`) to read `avc1`/`hvc1` width and codec.
   - `width <= 4096`: instant no-op (4K 3:2, 4K 16:9, and 1080p play natively with full LPCM audio).
   - `width > 4096`: locates `s_pbStartParam.proxyPath` or derives `/SUB/<stem>S03.MP4` / `S01.MP4` (264-byte path buffer supporting Sony's full `0x105` Cinema Clip Naming paths), rewrites `main_path`, sets real proxy codec (`AVC`/`HEVC`) & `gop_struct = 0`, clears `has_proxy = 0` (preventing `OpenAndLockNrtFiles` double-lock), and keeps `nrt_xml` intact.
2. **Fixes Silent Playback Freeze #1 — Video-Only `SetDecStartParam` (`0x101be0` `cave_decstart_audio`):**
   - Sony's `libXavcMp4::ReadAudioInfo` (`0x225084`) assumes constant-size 1440-sample LPCM and corrupts variable-size 1024-sample AAC (`mp4a`), so `cave_mute_aac` (`0x224a14`) zeroes `audioTrackNum` only when audio format `[x21, #0x38] == 1` (AAC).
   - When `hasAudio (+0x4a8) == 0 || audioTrackNum (+0x4ac) == 0`, `cave_decstart_audio` forces `w1 = 1` → stock `0x101c48` (`audioPiStartIndexNum = -1, audioInfoStartIndexNum = -1`). Inside `av-cam.bin`, this sets `is_valid_audio_index = 0`, skips `API[1]` & `ZM_AACD_`, puts `sfmc_dec_output` in video-only state `0x13` (free-running video clock), and fires `DEC_FRAME_HIDE_TO_SHOW` cleanly across play/pause/scrub/FF/RW!
3. **Fixes Silent Playback Freeze #2 — Clean No-Proxy Reject:**
   - If a `>4096px` clip was recorded with `Proxy Recording = OFF`, `og_proxy_redirect` sets `video_codec = 2` (cleanly rejected in `SendCodecDecOpen @ 0x1015dc` before `Codec::DecOpen`, freeing DMM) and `main_path = ""` → displays Sony's clean **`"Unable to display."`** message instead of hanging Imola2!
4. **Universal AAC Proxy Acceptance (`0x115988` `cave_execopen_aac`):**
   - Accepts all `mp4a` AAC proxies (`24kHz` / `48kHz`, `1/2/4ch`, any track count) by branching to `0x1159c0`, while executing untouched stock validation for all LPCM clips.
5. **Conditional `PROF` Width Clamp (`0x221e1c`, `0x222258`, `0x22229c`):**
   - Maps **only** `4097..7679` (`5760`, `6144`, `6528`, `6912`) → `3840` (`0xf00`), preserving `1280` (720p proxy), `1920` (1080p proxy), `3840`, `4096`, and `7680` during simultaneous `>4K + Proxy` recording!

---

## 6. S&Q Motion & Time-Lapse Auto-Safe Fallback

Offline disassembly of `appFw.so::set_movie_format_sq` (`0x3454e68..0x3454f28`, 17-entry table `0x4c53e14`), `cpapp-b.bin` (`0x4be2bc`, `0x4d810c`, `0x4bf5d4`), and `av-cam.bin` (`0x39188c`) explains both why **S&Q `3:2` Open Gate is a No-Go** and how **Wave 3 makes S&Q & Time-Lapse 100% auto-safe stock `16:9`**:

- For **all** S&Q capture frame rates (`1..60fps` NTSC / `1..50fps` PAL), `appFw.so` sends `PID 0x4000` (`SET_MOVIE_FORMAT` → `cpapp 0x35421c`) with **`Fr = 0`** (`60p`/`50p` sensor class, never `Fr = 3` / `Fr = 2`), so the sensor runs stock **16:9**. Meanwhile `av-cam.bin` S&Q descriptors carry `f4 != 0` (`120` for 4K S&Q / `240` for HD S&Q) and remain untouched stock `16:9`.
- **Wave 3 Fix (`outsz2560_safe_c2_v3`, `og57cp_safe_c2_v2`, `ogan69cp_safe_c2_v2`, `ogfile2560_safe_c2_v3`, `ogfile57_safe_c2_v2`, `ogfile69_safe_c2_v2`):**
  - `cpapp-b.bin` cave stubs (`0x00c2f400`, `0x00c2f438`, `0x00c2fd50`) check `([r8,#0xc]->[0xb98] & 7) not in {2, 4, 6}` (S&Q + Time-Lapse), returning stock `3840×2160` / `1920×1080` and stock `0x2d9` YC pool.
  - `libmpr.so` checks `sq_mode == 0` across all 4 hooks (`SetEncOpenParam`, `SetEncOpenParam2`, `MP4TrackMerge` via `0x11e3b4`, and `HEVC_elst_gate`).
- **Operational Rule:** S&Q & Time-Lapse now fall back cleanly to stock `16:9` in all Wave 3 Auto-Safe modes (`4k`, `5.7k`, `6.9k`). On legacy non-Auto-Safe Beyond-5.7K PAL modes (`6.1k`, `6.5k`, `5.7k-4x3`), stay in standard `XAVC S 4K 25p` (or use `50p` S&Q playback rate).

---

## 7. Live In-Camera Multi-Mode Open Gate Switching (`--mode multi`)

Wave 4 delivered a data-driven live switcher, extended in **Wave 10 to 5 modes**, for both **NTSC (`24p`)** and **PAL (`25p`)**. You can switch anytime in the field with **zero USB replug and zero reboot**:

> **`MENU -> Shooting -> Image Quality/Rec -> Open Gate`** (set dial to **Stills** before switching)
> Choices: **`Off 16:9`** | **`4K 3:2`** | **`5.7K 3:2`** | **`5.7K 2.4:1`** *(Wave 10)* | **`6.9K 2.4:1`** *(boots into `4K 3:2` immediately on USB load)*

### Wave 10 Mode Matrix & Native Bitrates

| Menu row | Mode reg (`0x00115780`) | 4K-class `24p/25p` frame | 1080p | Rec Settings bitrates |
| --- | --- | --- | --- | --- |
| `Off 16:9` | `0x4f470000` | stock `3840×2160` | stock `1920×1080` | 4K Pro Bitrate `200M` / `280M` / `150M` + `33M` 10-bit HEVC Proxy |
| `4K 3:2` | `0x4f470001` (or `0` at cold boot) | `3840×2560` | `1920×1280` | same as `Off 16:9` (bit-identical to the post-apply state, for clean Put-Back) |
| `5.7K 3:2` | `0x4f470002` | `5760×3840` | `1920×1280` | `100M/140M` → **300 Mbps**, `50M/60M` (PAL `45M/75M`) → **190 Mbps** |
| `5.7K 2.4:1` | `0x4f470004` | `5760×2400` | stock `1920×1080` | as `5.7K 3:2` |
| `6.9K 2.4:1` | `0x4f470003` | `6912×2880` | stock `1920×1080` | as `5.7K 3:2` |

- Other frame rates, S&Q, Time-Lapse and Proxy still fall back to stock `16:9`. In the 5.7K/6.9K modes, non-24/25p 4K keeps Pro Bitrate (`30p 200M/150M`, `50/60p 280M`).
- The 4K Pro Bitrate writes from `bitrate_4k_pro_c2_v1` are folded into the initial Mode `1` `av-cam.bin` state, which resolves the old `OG_AV_TBL` overlap. `--pro-bitrate` therefore stays restricted to `--mode 4k` / `--mode menus-only`, while `--mode multi` includes it natively.
- CP side (`og_multi_cp`): an unsigned range check `(mode - 0x4f470002) <= 2` picks the 30.8 MB YC pool and 4 scaler units for Modes 2–4. `libmpr` side (`og_multi_file`): the resolver maps `0x4f470004 -> 5760×2400`, and the width trampolines accept `5760` in Modes 2/4 and `6912` in Mode 3 (`912 B` / `944 B` cave).
- Menu side (`og_menu`): the new row is exclusive Angle donor row `1541` (`"5.7K 2.4:1"`). Visual order `[577, 578, 579, 1541, 1545]`; delta window `0x38f000..0x3d1000`.

### Hardware & Cache-Coherency Architecture (Zero Runtime `.text` Patching)

1. **In-Process `im.elf` Proof:** Real camera `/proc/self/maps` & `/proc/self/status` confirm `appFw.so`, `libmpr.so`, `libObj.so`, and `libsencore.so` all run inside the single `im.elf` process (`euid 0`, full capabilities). `og_menu[_pal]_c2_v1` callbacks inside `appFw.so` therefore coordinate all 4 subsystems directly in-process.
2. **`cpapp-b.bin` Write-Back Cacheable Mode Register (`0x00115780`) & Cache Proof (`og_multi_cp[_pal]_c2_v1`, L16/17):**
   - After early boot `0x00108438`, SOLID boot (`0x00610f24 -> 0x0061a1f4`, table `0x00eb7d90` `[3] "BOOT"` `0x00108000..0x00127fff`, `0x00610b28 -> 0x0061a81c`, `attr=0x0c`) remaps **`0x00115780`** (own 64B cache line, strictly disjoint from `cp_split880_stub` `0x00114000..0x00115773`) with ARMv7 **`L2 = 0x41f`** (`AP=Priv RW, XN=1, C=1, B=1, S=1` = **Normal Write-Back Cacheable RW**).
   - `sen_dma_transfer` does not invalidate CP caches automatically, while `_Z20sen_control_cache_cpimj` (`libsencore.so + 0x13b9c`, `CINV` via `slave_control_cache` `0x0056dd6c -> 0x00606544`: L1 `DCIMVAC` + L2 PL310 invalidate, **no** `ICIMVAU`) invalidates every Write-Back region including `0x00115780` (`ubfx #2,#1 -> 0x11` cached). Therefore runtime `.text` patching on `cpapp` would carry a stale I-cache hazard while pure-data updates (`0xd57c18`, `0xd587d0`, 11 sensor sites, `DrvParam` heap, `0x1f8f4c`, `0xec4350/c8/440`, and `0x00115780`) are 100% hardware cache-coherent because `og_menu_block.c` unconditionally executes `sen_control_cache_cp(1, ...)` post-DMA (`cached=1`, rolling back on failure) and resolves all 4 `libsencore.so` symbols directly via 8-word prologue verification (`dlsym` fallback, `cc != NULL` required).
   - *Narrow `dsqmenu_c2_v1` interop exception (legacy):* `0` `.text` writes occur on every `4K <-> 5.7K <-> 6.9K`, `Off -> OG`, and default `OG (3:2) -> Off` switch; only if the user previously changed `dsqmenu_c2_v1` away from default `3:2` does `OG -> Off` restore stock `9/16` at `0x1f9154..0x1f915b` strictly before Line A `0x1f8f4c` + `T0..T2` + `VDF` while idle in Stills mode. **Wave 10 suite plans use `dsqmenu_c2_v2` instead**, which never touches these LCD-spec tables (its ratio lives in RW word `0x001157c0` read by the `evffill_c2_v1` cold-boot cave), so every Open Gate switch is free of `.text` writes and keeps the selected De-Squeeze ratio.
   - All 5 modes dynamically read `0x00115780` (`0x00000000` cold boot / `0x4f470001` = `4K 3:2`, `0x4f470002` = `5.7K 3:2`, `0x4f470003` = `6.9K 2.4:1`, `0x4f470004` = `5.7K 2.4:1`, `0x4f470000` / other = `Off 16:9`), preserving S&Q/Time-Lapse guards and NTSC `0x880` 30p restore.
3. **`av-cam.bin` Write-Back Data Union (`0x401000000:ex`):**
   - `/proc/cmdline` confirms `memrsv=0x01000000@0x401000000:ex` (Write-Back Cacheable). `og_menu_block.c` maps `0x401000000 + 0x38f000` via `/dev/mem` (`O_RDWR`, no `O_SYNC`) + `dmb ish`. All runs are pure data. Wave 9 had **549 runs** (`0x38f724..0x3cd0bb`). Wave 10 widens the window to `0x42000` (`0x38f000..0x3d1000`) with 5-column delta tables (`av` = `776` runs) carrying the native bitrate tuples.
4. **`libmpr.so` Mode Register (`libmpr_base + 0x459f00`, `og_multi_file[_pal]_c2_v1`, L19/20):**
   - `0x459f00` lies strictly past `_end = 0x4591c0` inside the mapped anonymous RW `.bss` tail page `0x459000..0x45a000`.
   - Installed once into RX cave `0x2e4700..0x2e4a90` (Wave 10: `912 B` of the `944 B` budget, `226` insns; `tools/src/og_multi_resolver_v1.c` + `og_multi_trampolines_v1.S`, `0 B` `.data`/`.bss`/`.rodata`/`.got`, `x29/x30` preserved across `og_tramp_enc1/2`, `comb==13` `7680x4320` stock fallback, `5/5` trampoline `ADRP+LDR` strictly verified to `0x459f00`), dynamically resolving `SetEncOpenParam`/`2`, `MP4TrackMerge`, `HEVC_elst_gate`, `stsd_8k_width`, and `PROF_8k_width`.
5. **Menu Mount & Safety (`og_menu[_pal]_c2_v1`, Wave 9/10 L36/37/38, `tools/src/og_menu_block.c`; Wave 10 PIC block `28,136 B`):**
   - Mounted on 100%-dead donor leaf **`didx = 0x09a`** (`leaf = 0x5a43bc8`, Stills-visible `leaf+0x28=1` + rows `577/578/579` `+0x1c=1`, Main Menu `LEAF_VA+0x20 = 0x02e1` ENTER-to-commit list screen, clean `CID 0x3975` caution, Stills Main 1 `(1,19)` + Stills Fn Menu + Stills Custom Key shortcut, unused Angle donor rows `1545` (`6.9K`) and `1541` (`5.7K 2.4:1`, Wave 10) disjoint from the De-Squeeze rows), with runtime `libObj` `mktext` labels, Stills-only guard (`sysmode == 2`), lock-free RAM-only `og_get()` (0 DMM/DMA), CAS-serialized `og_commit()` + 15× DMM unit `0x192` retry backoff, `-DPB_DATA_WORDS=18` `dw[0..17]` Level 36 telemetry, full pre-flight verify + reverse-order rollback across all 8 stages, and **100% volatile RAM-only operation (0 NVRAM writes)** — deliberately never writing `0x02cf195c` (`BKID_APP_SETTING_ANGLE_OF_VIEW_QUALITY`), whose stock Ver. `2.01` exclusion map (`0x041d79a0`) only defines values `{0, 1, 2}` and would SEGV on stock PASM cold boot if written with `3`. See [`WAVE6_OG_MENU_UX.md`](WAVE6_OG_MENU_UX.md) & [`TROUBLESHOOTING_AND_PERSISTENCE.md`](TROUBLESHOOTING_AND_PERSISTENCE.md).
   - Wave 9 host verification: **`5,280`** `cpapp` cases (`test_og_multi_cp_v1.c`), **`113,400`** `libmpr` cases (`test_og_multi_resolver_v1.c`), **`6`** `test_og_menu_v1.c` suites (`16` transitions + `9` `dsqmenu` ratios + `9` foreign refusals + `24/24` rollbacks + 100× zero-DMM `og_get()` + CAS `busy_skip` + transient/exhausted `dmm_alloc` retries + `dw[6..17]` telemetry), Capstone-audited 0 NVRAM references & 0 ARMv8.1 LSE insns across all 27 functions / 2,120 instructions, and `verify_og_multi_wave4.py` (`17/17` `.so` parity including `scope_osd_c2_v1`, `0` collisions, `0` `.rela` overlaps).
   - **Wave 10 host verification (5 modes):** `test_og_multi_cp_v1.c` **6,600/6,600** cases, `test_og_multi_resolver_v1.c` **145,800/145,800** + **200/200** trampoline simulations, and `test_og_menu_v1.c` covering **25 (5×5) transitions**, 300M/190M/200M/280M/150M/33M RC and tile checks, 9 De-Squeeze ratios, 9 foreign-byte refusals, 25 mid-write rollbacks and a 5-mode Put-Back roundtrip. `audit_all_collisions.py` passes all 16 profiles, and the QEMU smoke harness exercises all 5 commits live ([`WAVE10_FEATURES_AND_QEMU.md`](WAVE10_FEATURES_AND_QEMU.md)).

> **Quick `16:9` via Frame Rate:** Even without opening the Open Gate menu, switching **Rec Frame Rate** from `24p` (NTSC) / `25p` (PAL) to `30p`/`50p`/`60p`/`100p`/`120p` always drops cleanly to stock `16:9` in all Auto-Safe modes (`multi`, `4k`, `5.7k`, `6.9k`).
