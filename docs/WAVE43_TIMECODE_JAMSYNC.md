# Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync (`tc_jamsync_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)  
**Opt-In Flag:** `--tc-jamsync` (`Tab 0 G04 #15`, Cinema Lab: Frontier)  
**Module Identity:** `DESIGN = tc_jamsync_c2_v1`, `MAGIC = 0x534A4354 ('TCJS')`, `NATV_SRC_TC_JAM = 57`  
**Memory & Storage Safety:** 100% Volatile RAM-Only (`0` NVRAM, `0` NAND, `0` `/tmp/`, `0` AP/CP RX Caves, `0` ADRP, `0` ARMv8.1 LSE, `0` FP/SIMD, `0` paid Sony licenses)

---

## 1. Studio Problem & Architecture

Sony omitted the BNC / Multi-Terminal Timecode-In hardware port on the ILCE-7CM2 (a7C II) to differentiate it from the FX3, leaving multi-cam shooters forced to either burn an audio track with continuous LTC audible bleed or manually slate every take.

`tc_jamsync_c2_v1` restores **studio-grade native internal Timecode Jam-Sync** (`tmcd` MP4/XAVC metadata track) via three complementary jam modes — all strictly RAM-only and zero-NVRAM:

1. **3.5 mm Jack SMPTE 12M LTC Jam-Sync ("2-Second Jam & Unplug!"):**
   - Pure-integer freestanding SMPTE 12M-1 bi-phase mark LTC decoder running at 48,000 Hz across all 6 broadcast frame rates (`23.976`, `24`, `25` EBU, `29.97 NDF`, `29.97 DF`, `30 fps`).
   - Adaptive 1st-order DC blocker, envelope-scaled hysteresis Schmitt trigger, sub-sample Q8 zero-crossing interpolation, polarity invariance, `0xBFFC` sync word validation, reverse-sync (`0x3FFD`) rejection, and a strict **3 consecutive monotonically incrementing valid frames** lock threshold (zero false triggers on speech, music, silence, or sine tones!).
   - Dual-channel L + R read-only tap of Ver. 2.01 `av-cam.bin` 48 kHz LPCM via the read-only `BTAB` mailbox (`openat("/dev/mem", O_RDONLY | O_SYNC)`, `PROT_READ` only, zero writes!) with lock-free `appFw` RAM audio level PRM fallback (`0x07E827F8` / `0x07E82818`) when `avcam_bt_audio_c2_v1` is not loaded.
   - Upon 3/3 frame lock: advances target timecode by `+1` frame to match the next frame boundary, jams Sony's native internal **`TimeCodeCounter`** in CP volatile RAM via verified Ver. 2.01 `appFw.so` BB IPCs (`0x200D / 0x0400..0x0404`), updates peer `digital_slate_c2_v1` if loaded, triggers Sony's native confirmation beep (`0x034C7D98`, 0 NVRAM), and pops a crisp `NATV_KIND_CARD_CENTER` card (`TC JAMMED` / `UNPLUG 3.5MM CABLE NOW`) before transitioning to a passive corner pill (`TC HH:MM:SS:FF`) so you unplug the LTC cable immediately and keep both audio channels 100% clean!

2. **Wi-Fi / LAN UDP Timecode Beacon Sync (`UDP :9042`, `TCJ1` Protocol):**
   - Non-blocking raw-syscall AArch64 UDP `:9042` listener (`SO_REUSEADDR | O_NONBLOCK`) receiving compact 32-byte big-endian `TCJ1` authenticated timecode beacons from `tools/tc_beacon_sender.py`, Studio Hub, a smartphone, or a `$5` ESP32 master clock.
   - Strict security gates: IEEE 802.3 CRC-32 integrity check, monotonic per-sender anti-replay sequence gate, strict RFC1918 (`10/8`, `172.16/12`, `192.168/16`) / RFC3927 link-local (`169.254/16`) / loopback (`127/8`) IPv4 source filter, and pure-integer one-way latency + subframe compensation (`0..500 ms`).

3. **1-Tap Time-of-Day (`TOD`) RTC Jam + Crystal Drift Monitor + Live RO LTC Signal Meter:**
   - Instant Free-Run Time-of-Day jam from Linux `CLOCK_REALTIME` matching the camera's active movie frame rate and DF/NDF setting.
   - Continuous crystal drift monitor comparing `CLOCK_MONOTONIC` elapsed time against Sony's live `SMPTE_TC` RAM counter (`0x07EEC278`), reporting signed drift in frames, milliseconds, and parts-per-million (`ppm`).
   - Dedicated read-only `LTC Signal Monitor` (`NATV_KIND_RETICLE_METER`) displaying live dual L/R input peak meters, decoded `HH:MM:SS:FF`, auto-detected FPS, DF/NDF status, and lock frame count (`0/3..3/3`) with **zero TC write IPCs**.

---

## 2. Disassembly-Verified Ver. 2.01 `appFw.so` TimeCode & Supporting ABIs

All addresses below are disassembly-verified against stock Ver. 2.01 `appFw.so` (`SHA-256: 2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`) and enforced on every build by `verify_ver201_tc_abis()` in `tools/builders/build_tc_jamsync_v1.py`.

### 2.1 Native CP Volatile TimeCode BB IPCs (`0` NVRAM!)

Every wrapper below routes exclusively through OSAL BB IPC endpoint `0x92840747`, Service `0x200D` -> CP `VDF::VdfSrvcCmdSetTimeCode` (RTTI `0x00cd32f0` in `cpapp-b.bin`). None of these four functions call `Backup_write` (`0x0250BB00`) or touch `0x02CFxxxx` NVRAM keys.

| Symbol / Role | Wrapper VA | Impl VA | BB Svc / Cmd | ABI & Semantics |
| --- | --- | --- | --- | --- |
| `sys_set_timecode_tcmode` | `0x034C8598` | `0x034EF084` | `0x200D / 0x0400` | `u32 mode`: `0 = Preset`, `1 = Regenerate` |
| `sys_set_timecode_dfmode` | `0x034C8518` | `0x034EEE30` | `0x200D / 0x0401` | `u32 dfmode`: `0 = DF`, `1 = NDF` |
| `sys_set_timecode_run` | `0x034C8558` | `0x034EEF60` | `0x200D / 0x0402` | `u32 run`: `0 = Rec Run`, `1 = Free Run` |
| `vdf_srvc_set_timecode` | `0x034C8498` | `0x034EED20` | `0x200D / 0x0404` | `struct { u32 hh, mm, ss, ff; }` serialized as 4 plain binary bytes `[hh, mm, ss, ff]` (NOT BCD) |

**Fail-Closed Recording Guard:** Before issuing ANY of the four TC write IPCs above, `tcj_perform_jam()` reads Sony's fused 3-PRM recording state (`0x07E54C20` `REC_MASTER`, `0x07E54C38` `REC_STATUS`, `0x07E54C60` `REC_SLOT1`) after verifying each getter's 5-instruction Ver. 2.01 prologue. If `H.base < 0x10000`, if **none** of the 3 `REC_*` prologues verify (`verified_mask == 0`), or if any PRM is `1`, `2`, or `3` (active recording / flush), **all TC writes are hard-blocked** (`TCJ_STATE_REC_GUARD`, `NATV` warning pill `TC REC GUARD`), protecting active MP4/XAVC `tmcd` tracks from mid-clip discontinuity.

### 2.2 Supporting Ver. 2.01 PRMs, Beep IPC & Peer ABI

| Purpose | Getter / Function VA | Resolved RAM VA | Notes |
| --- | --- | --- | --- |
| `REC_MASTER` / `REC_STATUS` / `REC_SLOT1` | `0x0285C1B8 / 1E0 / 208` | `0x07E54C20 / 4C38 / 4C60` | Fail-closed REC guard (`active iff in {1,2,3}`) |
| Live `SMPTE_TC` RAM Counter | `0x0288E5F8` | `0x07EEC278` | Live camera TC read for drift monitor |
| `TC_DFMODE` PRM | `0x0286851C` | `0x07E6F500` | Current camera DF (`0`) / NDF (`1`) setting |
| Movie Format & FPS PRMs | `0x0286608C / 60DC` | `0x07E6CBD8 / CC28` | Active movie framerate detection for TOD jam |
| Lock-Free Audio Level PRMs (Ch1/Ch2) | `0x0287A660 / A688` | `0x07E827F8 / 2818` | Fallback peak meter when `BTAB` is absent |
| Hardware Confirm Beep IPC | `0x034C7D98` | — | `beep_id = 5` (`BEEP_ID_RECSTART`), 0 NVRAM |
| Peer `digital_slate_c2_v1` Sync | Leaf `0x05AE6598 + 0xA8` | `data + 0xF4` | Magic `'SLAT'`, v1; lock-free sync of `card_snap.tc_*` |

### 2.3 Disjoint Donor Leaf & Orphan Row Allocation

- **Donor Leaf (Gold Wave 40 Radio-List Archetype):** `LEAF_MID = 0x026C`, `LEAF_VA = 0x05AE6C58`, `LEAF_GRP = 611` (`0x3DF8D40[0x026C] = (611, 620)`), `LEAF_SID = 0x06DB`, `en9 = 0 -> 1`, `scr = (0x02E1, 0x04B7)`, `stmv = [1, 1]`, `cond = 0x01BF20E0`, `sub_link = 0x0B81`, `0` Tab `0..7` refs, only `2` total RELATIVE references in `appFw.so` (its own directory slot + `1` dead parent container `cid=0x266` with `vis4c=0 && vis4e=0`).
- **6 Exclusive Orphan Rows:** `0x05F7 r[12..17]` (`0x05A09C58..0x05A0A0A7`), `ALIASES = [5213, 5214, 5215, 5216, 5217, 5218]`, `0` parent containers, `0` Tab refs, RB-tree remapped `1513 -> 611`.

---

## 3. Menu Rows & `NATV` UX (`NATV_SRC_TC_JAM = 57`)

| Row | Alias | Menu Label | Runtime Behavior & `NATV` Presentation |
| --- | --- | --- | --- |
| `0` | `5213` | `Off` | Stops worker cleanly, closes UDP `:9042` & RO `/dev/mem` mappings (`mmap_live == 0`), clears `NATV` card & pill |
| `1` | `5214` | `Jam 3.5mm LTC (2s)` | Arms RO 3.5 mm dual-channel L+R SMPTE 12M LTC decoder (`NATV_KIND_RETICLE_METER`); on 3/3 monotonic frame lock -> jams `TimeCodeCounter` + peer `digital_slate` + beep -> shows `TC JAMMED` / `UNPLUG 3.5MM CABLE NOW` (`4.5 s`) -> transitions to passive corner pill `TC HH:MM:SS:FF` (`NATV_PF_SHOW_REC`) |
| `2` | `5215` | `Wi-Fi UDP TC Sync` | Non-blocking LAN-only UDP `:9042` `TCJ1` listener; validates CRC-32, anti-replay, RFC1918/link-local source, applies latency comp -> jams `TimeCodeCounter` -> shows `TC UDP * SYNCED` pill |
| `3` | `5216` | `Auto-Jam + Drift Mon` | Arms both 3.5 mm LTC + UDP `:9042` concurrently; after jam, monitors elapsed crystal drift via `CLOCK_MONOTONIC` vs live `SMPTE_TC` on passive corner pill `TC HH:MM:SS:FF` (`NATV_PF_SHOW_REC`) |
| `4` | `5217` | `Jam System Clock TOD` | Instant 1-tap Free-Run Time-of-Day jam from Linux RTC into Sony `TimeCodeCounter` + confirm beep + `TC JAMMED` card |
| `5` | `5218` | `LTC Signal Monitor` | 100% read-only `NATV_KIND_RETICLE_METER` showing live L/R peak bars, decoded `HH:MM:SS:FF`, auto-detected FPS, DF/NDF, and lock count (`0/3..3/3`) — **zero TC writes!** |

---

## 4. `TCJ1` Compact UDP Timecode Beacon Specification (`UDP :9042`)

32 bytes, big-endian (network byte order), shared verbatim between `tools/src/tc_jamsync_core.h` and `tools/tc_beacon_sender.py`:

| Byte Offset | Size | Field | Description |
| --- | --- | --- | --- |
| `0..3` | 4 B | `magic` | ASCII `"TCJ1"` (`0x54434A31`) |
| `4` | 1 B | `version` | Protocol version (`1`) |
| `5` | 1 B | `flags` | `b0 = DROP_FRAME`, `b1 = FREE_RUN`, `b2 = FORCE_JAM`, `b3 = TONE_BEEP` |
| `6` | 1 B | `fps_code` | `0=23.976`, `1=24`, `2=25`, `3=29.97NDF`, `4=29.97DF`, `5=30` |
| `7` | 1 B | `reserved` | `0` |
| `8..11` | 4 B | `seq` | Monotonic per-sender anti-replay sequence number (`u32`) |
| `12..15` | 4 B | `hh, mm, ss, ff` | Binary SMPTE timecode fields (`0..23`, `0..59`, `0..59`, `0..nominal-1`) |
| `16..19` | 4 B | `subframe_us` | Elapsed microseconds within current frame (`0..999999`) |
| `20..21` | 2 B | `latency_comp_ms` | One-way LAN/Wi-Fi latency compensation (`0..500 ms`) |
| `22..23` | 2 B | `sender_id` | 16-bit master clock identifier |
| `24..27` | 4 B | `tx_epoch_s` | Sender Unix timestamp seconds (`u32`) |
| `28..31` | 4 B | `crc32` | Standard IEEE 802.3 CRC-32 (`0xEDB88320`) over bytes `0..27` |

---

## 5. Companion Host Tool (`tools/tc_beacon_sender.py`)

Pure Python 3 standard library (zero external dependencies):

```bash
# 1. Broadcast live Time-of-Day at 23.976 fps to a camera on studio Wi-Fi:
python3 -B tools/tc_beacon_sender.py --target 192.168.1.50 --fps 23.976 --tod

# 2. Multi-camera synchronized 29.97 DF studio jam with 12 ms Wi-Fi latency comp:
python3 -B tools/tc_beacon_sender.py \
    --target 192.168.1.50 --target 192.168.1.51 --target 192.168.1.52 \
    --fps 29.97df --start-tc 14:22:08;00 --latency-ms 12

# 3. Export a broadcast-grade 48 kHz SMPTE 12M .WAV LTC file for 3.5 mm jack jam-sync
#    and verify every frame with the built-in reference bi-phase mark decoder:
python3 -B tools/tc_beacon_sender.py \
    --export-ltc-wav ltc_23976.wav --fps 23.976 --start-tc 14:22:08:11 \
    --duration 15 --level-db -9 --stereo-mode stereo-both --verify-wav
```

---

## 6. Build Artifacts & Verification Summary

Staged under `.build_work/build_tc_jamsync_v1/` by `python -B tools/builders/build_tc_jamsync_v1.py`:

| Artifact | Byte Size | Free Budget (`<= 65,520 B`) | SHA-256 |
| --- | --- | --- | --- |
| `libJit_c2_level36_tc_jamsync_c2_v1.so` | `35,632 B` | `29,888 B` | `3d86276d02011bcec659b5eea649144fc12b1357d684e07cf6faf8e985dd0998` |
| `libJit_c2_level37_tc_jamsync_c2_v1.so` | `37,496 B` | `28,024 B` | `27aa0e36bfbcd715a61224134868af393534bf1385a3cce91fcb1225f3abbe01` |
| `libJit_c2_level38_tc_jamsync_c2_v1.so` | `37,264 B` | `28,256 B` | `007aa11ff2a1f77dfce84d95ff8e168fa49155dc2cccd3c4d915189007281d62` |

### Verification Gates (100% PASS)

- **Ver. 2.01 ABI Disassembly Proof:** 4 BB TC IPCs (`0x034C8498 / 518 / 558 / 598`, `0x200D / 0x0400..0x0404`), 9 PRM getters, confirm beep `0x034C7D98` (0 NVRAM).
- **Dead-Owner & Collision Audits:** Donor `0x026C` (`0x05AE6C58`, `grp=611`, `1` dead parent `vis4c=0/vis4e=0`) + 6 orphan rows `0x05F7[12..17]` (`RB-tree 1513->611`); `0` collisions across `117` existing `appFw.so` headers.
- **ELF64 Reloc & Capstone PIC Audit:** `0` `R_AARCH64_ABS64/RELATIVE`, `0` `.data.rel.ro*` across `202` relocs; `0` ADRP, `0` ARMv8.1 LSE, `0` FP/SIMD insns/regs, `0` NVRAM, `0` `/tmp/`, Section 1B `0` ptrs, lock-free `tcj_get()`, total PIC block `24,208 B`, `DT_SONAME=libJit.so`, `0` `DT_NEEDED`.
- **Host Zig CC C Unit Tests:** `108/108 PASS` (all 6 FPS LTC waveform synthesis/decode, 29.97 DF drop & 10th-min rules, polarity inversion, -30 dBFS + DC + noise, edge jitter, 2-frame non-lock, reverse `0x3FFD` rejection, silence/noise/2kHz false-trigger rejection, `TCJ1` codec/CRC/replay/LAN/latency, TOD + drift math, E2E all 6 rows, fail-closed REC guard incl. 0/3 unverified prologues, peer `digital_slate` `_Static_assert` + sync, `NATV` cards/pills, L38 teardown).
- **Ubuntu WSL GCC `-Werror` Tests (incl. real POSIX live loopback UDP `:9042`):** `116/116 PASS`.
- **WSL2 QEMU AArch64 Native Tests (incl. real POSIX live loopback UDP `:9042`):** `116/116 PASS`.
- **`c2_level_run --selftest` (Levels 36, 37, 38):** `36/36 x 3 PASS`.
- **Solo Layer-1 QEMU Smoke:** `PASS` (`all_ok=True`, `menu_walker ok`, `live_leaf_leaks=0/962`, `didx=0x026c`, `transitions=6/6`, `labels=6/6`, clean L38 putback & reapply).
- **Python Beacon & `.WAV` Generator Tests (`tools/tests/test_tc_beacon_sender.py`):** `11/11 PASS`.
- **macOS Apple Silicon Mach-O Static Audit (`test_macos_macho_compile.py --static-only`):** `PASS` (`0` unguarded ELF sections, `0` OS-header/svc#0 traps).
