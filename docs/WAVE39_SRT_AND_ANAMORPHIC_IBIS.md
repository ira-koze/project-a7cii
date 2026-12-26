# Wave 39: Native Hardware SRT / LAN Director's Stream (`srt_stream_c2_v1`) & True 2-Axis Anamorphic IBIS Directional Scaling (`anamorphic_ibis_c2_v1`)

**Target Camera:** Sony ILCE-7CM2 (a7C II), Firmware Ver. `2.01` (`ARMv8.0-A` Cortex-A53 AP + `ARMv7` Thumb-2 CP)  
**Volatility Guarantee:** `0` NAND writes, `0` NVRAM writes, `0` `LICENSE_TYPE_*` touches, `0 B` `appFw.so` RX cave, `100%` clean Level 38 Put-Back (`H+0x34`).

---

## 1. Exclusive Ver. `2.01` Dead-Parent Donor Allocations (Zero Live-Leaf Leaks)

Both modules use dead-parent donor leaves (`en9 == 0`, `0` direct Tab `0..7` references, sole parent container `cid=0x40A @ 0x05AC0DE8` has `vis4c == 0 && vis4e == 0`) paired with exclusive sole-owned orphan rows borrowed from dead leaf `0x05F7` (`0x05A7F340`, `en9 == 0`, `0` parent containers, `0` Tab refs):

| Module | `UX_SRC` | Donor Leaf | `grp` / `sid` | Orphan Rows (`0x05F7`) | Aliases | RB-Tree `0x7602f70` | Rows |
|---|---|---|---|---|---|---|---|
| `srt_stream_c2_v1` (`--srt-monitor`) | `51u` | `0x040B` (`0x05AE4950`) | `1022` / `0x07D6` | `r[20..25]` (`0x05A0A218..0x05A0A667`) | `5221..5226` | `1513 -> 1022` | 6 (`Off` + 5) |
| `anamorphic_ibis_c2_v1` (`--anamorphic-ibis`) | `52u` | `0x040C` (`0x05ADE018`) | `1023` / `0x07D7` | `r[26..32]` (`0x05A0A668..0x05A0AB6F`) | `5227..5233` | `1513 -> 1023` | 7 (`Off` + 6) |

---

## 2. Deliverable 1: `srt_stream_c2_v1` (`--srt-monitor`)

### 2.1 Ver. `2.01` Binary Forensics (`nflasha15_unpacked/lib/`)

| Binary | Size | SHA-256 | Verified Role & Symbols |
|---|---|---|---|
| `libsrt.so.1.4` | `529,312 B` | `f7cb68523d6f93b1840c0cbb4d06c4d5633c40289620046fd4eaf6bc0b3aa956` | Haivision SRT **v1.4.4** (`srt_getversion @ 0x66eb8`: `mov w0, #0x404; movk w0, #1, lsl #16; ret` -> `0x00010404`). Exports 69 `srt_*` C APIs. |
| `libInfraSrtLiveStreaming.so` | `94,344 B` | `387071ab8b5f7e76371a783d4f8586be7d02fd1040e705514b5d25083d347743` | `InfraSrtLiveStreaming_Init` (`0xad94`), `InfraSrtLiveStreaming_Exit` (`0xbdb0`), `DefInfraSrtLiveStreaming::StartFuncCmd` (`0xc954`), `checkpassphrase` (`0xbb30`), `SrtPipeline::PipelineGstSrt::SetSrtLatency` (`0xf4b0`). |
| `gstplugin/libPluginSrtLiveStream.so` | `270,240 B` | `44c1dc5c2cabda1f7b08a935f86fa5ba5457bc298ef3d1cc393a5c3a7ebfec4a` | `gst_plugin_PluginSrtLiveStream_register` (`0x33cc`), `gst_srt_video_es_src_*` (`0x4e7c..0x6298`), `gst_srt_audio_es_src_*` (`0x374c..0x4c7c`). |
| `gstplugin/libgstsrt.so` | `60,736 B` | `8e995ef263410726180477d3aa03ae625fa53ec3c47b743106727ea825c119b7` | GStreamer `srtsrc`/`srtsink`/`srtserversink` calling `libsrt.so.1.4` listener & caller APIs. |
| `appFw.so` | `93,865,624 B` | `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b` | 381 `LiveStreaming*` UI strings & 38 RTTI classes (stock UI restricts SRT to outbound caller mode; `srt_stream_c2_v1` unlocks local listener mode directly via GOT-guarded `dlopen`/`dlsym`). |

#### Verified `libsrt.so.1.4` Exports & `CSrtConfig::set` (`0x63b68`) Option Constants

- **Verified Entry Points:** `srt_startup` (`0x661f0`), `srt_cleanup` (`0x661f8`), `srt_create_socket` (`0x66208`), `srt_bind` (`0x66210`), `srt_listen` (`0x66220`), `srt_accept` (`0x66228`), `srt_setsockopt` (`0x66350`), `srt_getsockflag` (`0x66358`), `srt_setsockflag` (`0x66370`, tail-calls `srt_setsockopt(u, 0, opt, val, len)`), `srt_sendmsg2` (`0x66a38`, accepts `mctrl == NULL`), `srt_getlasterror_str` (`0x66ac8`), `srt_getlasterror` (`0x66ae0`), `srt_getsockstate` (`0x66cc8`), `srt_close` (`0x66cd0`), `srt_getversion` (`0x66eb8`).
- **Disassembly-Verified `SRT_SOCKOPT` Enum Values** (jump table `0x6d610`: `ldrh w0, [x0, w1, uxtw #1]; adr x1, #0x63bbc; add x0, x1, w0, sxth #2; br x0`):
  - `SRTO_SNDSYN = 1`, `SRTO_RCVSYN = 2`, `SRTO_REUSEADDR = 15`, `SRTO_LATENCY = 23`
  - `SRTO_PASSPHRASE = 26` (`sub w0, w3, #0xa; cmp w0, #0x46; ccmp w3, #0, #4, hi` -> len `0` or `10..79` B)
  - `SRTO_PBKEYLEN = 27` (`tst w0, #0xffffffef` -> `0`, `16`, `24`, `32`)
  - `SRTO_MESSAGEAPI = 48` (bool), `SRTO_PAYLOADSIZE = 49` (`<= 0x5b0 = 1456`), `SRTO_TRANSTYPE = 50` (`0 = SRTT_LIVE`, `1 = SRTT_FILE`).

### 2.2 Dual-Mode Zero-Cable Architecture & Security Hardening

1. **Mode A — Native `libsrt.so.1.4` Listener (UDP `:9000`):**
   - Dynamically loads `/lib/libsrt.so.1.4` via GOT-guarded `APPFW_DLSYM` (`0x0165E810`, GOT `0x05BC1C10`).
   - Enforces `SRTT_LIVE`, `SRTO_MESSAGEAPI = 1`, `SRTO_PAYLOADSIZE = 1316` (`7 x 188 B` MPEG-TS), `SRTO_LATENCY = 120 ms`, `SRTO_PBKEYLEN = 16` (AES-128 CTR), and a 12-character CSPRNG passphrase (`getrandom` syscall `278`, `/dev/urandom` fallback; all-zero entropy rejected).
   - Encapsulates baseline JFIF frames into valid 188-byte MPEG-TS packets (`0x47` sync, PAT PID `0x0000` + PMT PID `0x1000` with exact MPEG-2 CRC32, PES `00 00 01 E0` with 90 kHz PTS).
2. **Mode B — PIN-Gated Browser MJPEG Live Feed (TCP `:8089`):**
   - Zero-install pure-HTML viewer (`/` -> `<form method=POST action=/api/auth>` -> `<img src=/stream>`): **0 `<script>`, 0 DOM injection, 0 external CDNs**.
   - Constant-time 6-digit CSPRNG PIN (`srtm_ct_eq`), 5-strike 300-second lockout (`429 Too Many Requests` + `Retry-After: 300`), `HttpOnly; SameSite=Strict` 32-hex session cookie, never trusts `X-Forwarded-For`, handles split-TCP POST body segments.
   - Emits exact `Content-Security-Policy: default-src 'none'; sandbox`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`, and `Cache-Control: no-store` on `/stream`, `/api/*`, and auth/error responses.
3. **Zero-Allocation Pure-Integer Baseline JPEG Encoder (`320x180` UYVY 4:2:2):**
   - Exact IJG/Loeffler 8x8 integer FDCT (0 FP/SIMD instructions, 0 FP/SIMD registers, 0 malloc) + Annex K quantization & Huffman coding. Independently decoded to pixel-accurate 320x180 RGB SMPTE color bars via Windows GDI+ (`(235,235,235)` white through `(16,16,16)` black).
4. **Cooperative RO Capture (`dir == 0` ONLY) & Clean Teardown:**
   - Captures `LC PRC` (`0x0169D840`, `192 B`) Level 1 (`320x180`) read-only via ephemeral 4096 B DMM (`DMYL` yield-aware), encoding once and fanning out to both SRT and HTTP in Dual mode (`Row 4`).
   - Menu Rows: `Off`, `Probe SRT + Wi-Fi IP`, `Start SRT Monitor :9000`, `Start Browser Live :8089`, `Start Dual (SRT + Web)`, `Self-Test Loopback`.
   - `Off` & L38 Put-Back (`H+0x34`) close all SRT/HTTP sockets, invoke `srt_cleanup()`, drain worker thread, `munmap` scratch (`mmap_live == 0`), and wipe volatile PIN/passphrase/session state.

---

## 3. Deliverable 2: `anamorphic_ibis_c2_v1` (`--anamorphic-ibis`)

### 3.1 Honest Ver. `2.01` `cpapp-b.bin` Silicon Forensics Proof

Binary: `cpapp-b.bin` (`18,090,880 B`, base `0x00108000`, SHA-256 `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428`).

1. **Ground Truth on `GyroPIDOUT_Gain_0` / `GyroPIDOUT_Gain_1`:**
   - The telemetry CSV header string at `0x00F89240` (`...HallPIDOut_Gain_0,GyroPIDOUT_Gain_0,FusionOUT_Gain_0,...HallPIDOut_Gain_1,GyroPIDOUT_Gain_1,FusionOUT_Gain_1`) is logged by `0x00A6DEC4` from **read-only SPI RX telemetry buffers** (`0x012114E0` Axis 0 and `0x01211560` Axis 1) returned *from* the IBIS servo DSP. Writing to those RX buffers would have zero effect on actuator drive.
   - Similarly, `0x01A0A930/AA30/AB30` (`0x01B1ADB8/B9`, consumed at `0x00AA4168`) controls ONLY the panning/tripod shake-threshold detector, not actuator PID gain.
2. **True Upstream Single-Scalar Bottleneck Proven by Thumb-2 Disassembly:**
   - **BOTH** Sony Ver. `2.01` IBIS hardware backends —
     - CXD90057 Integrated BIS DSP (`0x0041CE32` with `r0=0` Pitch -> `[pkt+0x72]`, `0x0041CE3C` with `r0=1` Yaw -> `[pkt+0x74]`), AND
     - External SPI IBIS Servo MCU (`0x00A6ACD8` with `r0=0` Pitch -> `0x01B18B19..1A`, `0x00A6ACE2` with `r0=1` Yaw -> `0x01B18B1B..1C`, packed into SPI TX at `0x00A6A05A`) —
     call the **exact same 10-byte leaf function `0x00AB7AFA`** (`get_gyro_sensitivity(uint32_t axis, int32_t temp, uint16_t *out)`):
     ```asm
     0x00ab7afa: 41 f6 35 30   movw  r0, #0x1b35   ; 6965 (ignores r0 axis!)
     0x00ab7afe: 10 80         strh  r0, [r2]      ; *out = 0x1b35
     0x00ab7b00: 01 20         movs  r0, #1
     0x00ab7b02: 70 47         bx    lr
     ```
   - Because Yaw & Pitch share that single hardcoded scalar `0x1B35`, genuine directional anamorphic IBIS (`Yaw != Pitch`) requires a minimal fail-closed per-axis hook at `0x00AB7AFA`.

### 3.2 Minimal 52-Byte (`< 64 B`) Thumb-2 Hook & Strict CP Safety Fence

- **100% Free All-Zero Ver. `2.01` CP RAM Windows (`0` Collisions Across All 102 CP Headers):**
  - **Mailbox (`0x001158C0..0x001158FF`, 64 B):** `+0x00 magic ('ABIS' = 0x53494241)`, `+0x04 u16 gain_ax0 (Pitch)`, `+0x06 u16 gain_ax1 (Yaw)`, `+0x08 u32 seq`, `+0x0C u32 flags`.
  - **52-Byte Fail-Closed Thumb-2 Hook (`0x00115900..0x00115933`, single 64 B cache line):**
    ```asm
    0x00115900: 0128      cmp    r0, #1
    0x00115902: 12d8      bhi    #0x11592a          ; axis > 1 -> stock 0x1b35
    0x00115904: 45f6c003  movw   r3, #0x58c0
    0x00115908: c0f21103  movt   r3, #0x11          ; r3 = 0x001158c0
    0x0011590c: d3f800c0  ldr.w  ip, [r3]           ; magic
    0x00115910: 44f24121  movw   r1, #0x4241
    0x00115914: c5f24931  movt   r1, #0x5349        ; 'ABIS'
    0x00115918: 8c45      cmp    ip, r1
    0x0011591a: 06d1      bne    #0x11592a          ; magic mismatch -> stock 0x1b35
    0x0011591c: 0433      adds   r3, #4             ; &gain_ax0
    0x0011591e: 33f81010  ldrh.w r1, [r3, r0, lsl #1]
    0x00115922: 11b1      cbz    r1, #0x11592a      ; zero gain -> stock 0x1b35
    0x00115924: 1180      strh   r1, [r2]
    0x00115926: 0120      movs   r0, #1
    0x00115928: 7047      bx     lr
    0x0011592a: 41f63530  movw   r0, #0x1b35        ; fail-closed stock fallback
    0x0011592e: 1080      strh   r0, [r2]
    0x00115930: 0120      movs   r0, #1
    0x00115932: 7047      bx     lr
    ```
  - **4-Byte Branch Site (`0x00AB7AFA..0x00AB7AFD`):** `41 f6 35 30` -> `5d f6 01 9f` (`b.w #0x00115900`), applied via 64-byte cache-line RMW on `0x00AB7AC0` (`+0x3A..+0x3D`), followed by proven Wake-Heal UIPC `ICIALLUIS+BPIALLIS` CP I-cache flush (`0x00C2FF00` verified all-zero and restored to all-zero immediately). Subsequent live ratio & 90-degree orientation updates touch **only** the 64 B data mailbox (`0` code writes).
- **Exact Integer Ratio Scaling (Clamped `[3483..13930]`, `0.50x..2.00x` of Stock `6965`):**
  - `Off`: `6965 / 6965` | `1.33x`: `6965 / 9263` | `1.5x`: `6965 / 10448` | `1.6x`: `6965 / 11144` | `1.8x`: `6965 / 12537` | `2.0x`: `6965 / 13930`.
- **Row 6 (`Auto-Sync De-Sq + 90deg` — True Vertiscope IBIS):**
  - Lock-free polls peer `dsqmenu_c2_v2` (`0x05A10C08`, magic `'DSQ2'`, `dw[15]` `0..10`, handling both horizontal `1..5` and vertical-mounted `6..10` anamorphic lenses) AND Ver. `2.01` `PRM 0x0F92` Roll (`0x0287A598 -> 0x07E82758`, `[0..359]` deg) + `PRM 0x02D1` IMU Invalid (`0x02861BFC -> 0x07E66A50`).
  - 15-degree hysteresis deadband (`[60..120]` / `[240..300]` enter vertical; `<=30` / `>=330` / `[150..210]` return horizontal) automatically swaps Axis 0 (Pitch) and Axis 1 (Yaw) when rotating the camera 90 degrees vertical.
- **Safety Invariants:** Strict `rec_status == 0` guard (`0x0285C1E0 -> 0x07E54C38`, refuses switching during REC), ephemeral 4096 B DMM (`DMYL` yield-aware), strict whitelist address fence (`anib_cp_write_allowed`), volatile RAM snapshot before first write, readback verification with automatic rollback on fault, and 100% bit-exact stock CP RAM restore on `Off` and L38 Put-Back (`H+0x34`).

---

## 4. Verification Summary

- **`srt_stream_c2_v1`**:
  - Host Clang (`zig cc -O2 -Wall -Wextra -Werror`): **61/61 PASS** + independent Windows GDI+ JPEG decode verified `320x180` RGB SMPTE 8-bar fidelity.
  - Ubuntu GCC 13 (`-O2 -Wall -Wextra -Werror -DHOST_TEST=1`): **82/82 PASS** (`LOOPBACK_HTTP=PASS`, live TCP `/stream` MJPEG + 401/429/303/CSP/cookie + mock `libsrt.so.1.4` Dual mode + L38 putback).
  - WSL2 QEMU AArch64 (`cortex-a53`): **82/82 PASS** (`TARGET=AArch64 LOOPBACK_HTTP=PASS`).
  - Capstone PIC/ELF: `0` ADRP, `0` LSE, `0` FP/SIMD insns/regs, `0` ABS64/RELATIVE (`250` relocs), `0` Section 1B ptrs, lock-free `srtm_get()`, `0` `pwrite64` in L36, `DT_SONAME=libJit.so`, `0 DT_NEEDED`, all `.so <= 48,344 B`.
  - `c2_level_run.py --selftest`: **36/36 x 3 PASS**.
  - Layer-1 QEMU Coexistence: **PASS** (`0/962` live-leaf leaks, `6/6` transitions, `6/6` runtime labels, clean L38 putback).
- **`anamorphic_ibis_c2_v1`**:
  - Host Clang / Ubuntu GCC 13 / WSL2 QEMU AArch64 (`cortex-a53`): **60/60 PASS** on all 3 targets.
  - Capstone ARM64 PIC + Thumb-2 Hook: `0` ADRP, `0` LSE, `0` FP/SIMD insns/regs, `0` ABS64/RELATIVE (`143` relocs), `0` Section 1B ptrs, lock-free `anib_get()`, `0` `pwrite64` in L36, `52 B` Thumb-2 hook + `b.w #0x00115900` decoded cleanly, all `.so <= 27,584 B`.
  - `c2_level_run.py --selftest`: **36/36 x 3 PASS**.
  - Layer-1 QEMU Coexistence (solo & combined with `srt_stream_c2_v1`): **PASS** (`0/962` live-leaf leaks, `7/7` transitions, `7/7` runtime labels, clean L38 putback).
- **Global Collision & PIC-Ptr Audit (`tools/audit_all_collisions.py`)**: **69/69** mode profiles PASS, **0** Section 1B ptrs, **0** AP/CP collisions, **0** `.rela.dyn` overlaps, **0** `.pyc` files.

---

## 5. SHA-256 Manifest

| SHA-256 | Size | Path |
|---|---:|---|
| `a37554ba45c7c9bdb9db044ec89c9458f39941b7fb396e3f4ccb734339dfe61a` | `46,480 B` | `.build_work/build_srt_stream_v1/helper_c2/libJit_c2_level36_srt_stream_c2_v1.so` |
| `d1a0b96e9cf4aabadc1da4439193525f693cecc4450edea98b594d128070d200` | `48,344 B` | `.build_work/build_srt_stream_v1/helper_c2/libJit_c2_level37_srt_stream_c2_v1.so` |
| `5cc80ea1e9064dc9df5e39b9fa5ad985c4d859df6471c48ca31e7d9d32c2fa0e` | `48,112 B` | `.build_work/build_srt_stream_v1/helper_c2/libJit_c2_level38_srt_stream_c2_v1.so` |
| `93407cb326e6120c2c5d1b142b1a32de99408cb8af754c29f1c13f5328068c6a` | `232,531 B` | `.build_work/build_srt_stream_v1/helper_pp/expected_pb_srt_stream_c2_v1.h` |
| `54bd42afecd4320d17d4bfa54474330f55ccf6f439a98d8ae9cae78a2f63d93b` | `25,720 B` | `.build_work/build_anamorphic_ibis_v1/helper_c2/libJit_c2_level36_anamorphic_ibis_c2_v1.so` |
| `c41e3b3d1cd14d59a1ceab348c7f0c3b02e30590458def1fcd0895cd5e6cd830` | `27,584 B` | `.build_work/build_anamorphic_ibis_v1/helper_c2/libJit_c2_level37_anamorphic_ibis_c2_v1.so` |
| `cd3dcde13253040c06a1064492c3d81397d58f8e1b7dd465e7fbcd74d3d8725f` | `27,352 B` | `.build_work/build_anamorphic_ibis_v1/helper_c2/libJit_c2_level38_anamorphic_ibis_c2_v1.so` |
| `6aaeef99f80bfb89d09303c732a4ad2ef5acaf1ea0219ab66a07af76e3d96265` | `102,330 B` | `.build_work/build_anamorphic_ibis_v1/helper_pp/expected_pb_anamorphic_ibis_c2_v1.h` |
| `699e5b630996087fada54cc58fbc985fc1d3c6976ac804290694295c14fb22ad` | `48,818 B` | `tools/src/srt_stream_core.h` |
| `e2a98c5048bae73d71890b9596f6ebc235e540f462a14d3f7d1c133ebbae8505` | `58,152 B` | `tools/src/srt_stream_block.c` |
| `0f1d1306d88e29bfc1c3d71003e8e6dd01ec8ef3db5c7fd275faa8afa1f1ea96` | `46,005 B` | `tools/builders/build_srt_stream_v1.py` |
| `e2a6d169fc01cd2fc58eb171ac5f4b76e1ae88cfb6207bf2acbad2b6441ecb80` | `26,285 B` | `tools/tests/test_srt_stream_v1.c` |
| `3980d69e7b195f27c9195480f41b0ace1886492acbecfd1ddf1dea0f8e788a64` | `18,184 B` | `tools/src/anamorphic_ibis_core.h` |
| `bb2f5cc8777d989b23d9f3572f1075ed2a237f143bd249972bbc7deed073576e` | `41,497 B` | `tools/src/anamorphic_ibis_block.c` |
| `320369224537421dd28457015672b3c1646239b1ca3ea88ae8f62950dc96c9a9` | `45,779 B` | `tools/builders/build_anamorphic_ibis_v1.py` |
| `5a0ec284ce126677481bb60fefad76eac1bb2259ec16a3b44cff522ee0be94fb` | `17,473 B` | `tools/tests/test_anamorphic_ibis_v1.c` |
