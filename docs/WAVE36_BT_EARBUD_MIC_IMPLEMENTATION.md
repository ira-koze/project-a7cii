# Wave 36 Implementation: Direct Bluetooth Earbuds / AirPods / Sony WF-1000XM5 Wireless Mic (`bt_earbud_mic_c2_v1`)

**Target:** Sony `ILCE-7CM2` (a7C II), Firmware Ver. `2.01` (`ARMv8.0-A` Cortex-A53)  
**Opt-In Flag:** `--bt-earbud-mic` (`100%` volatile RAM-only, `0` NAND, `0` NVRAM, `0` paid Sony licenses)  
**Architecture:** Approach B from [WAVE36_BT_OWN_HFP_ESCO_RESEARCH.md](./WAVE36_BT_OWN_HFP_ESCO_RESEARCH.md) — Live In-RAM `bsa_server` H4 `0x03` SCO Sidecar Hook + Stock `BSA_Ag*` HFP 1.6 WBS Control Plane + Pure-Integer mSBC/CVSD Decoder + Existing Silicon-Proven `avcam_bt_audio_c2_v1` (`BTAB v1 @ 0x46BF00`) Bridge.

---

## 1. Ver. `2.01` Binary Proofs & Verified Addresses

All firmware constants are verified against the unpacked Ver. `2.01` binaries at build time in `tools/builders/build_bt_earbud_mic_v1.py`:

| Firmware Binary | Verified SHA-256 | Role |
|---|---|---|
| `appFw.so` | `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b` | Menu host (`didx=0x01a7`, `LEAF_VA=0x05AE6118`), `dlsym` (`0x0165E810` / GOT `0x05BC1C10`) |
| `libObj.so` | `c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc` | Runtime label table (`INST 0x00174F78`, `MKTEXT 0x0012459C`, `IMPL 0x002EC9B8`) |
| `libsencore.so` | `3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7` | Contiguous physical DMM audio ring (`_Z9dmm_allocjPj @ 0x0000EDA0`, `_Z8dmm_freej @ 0x0000EFA4`) |
| `libbsa.so` | `4b59efa6874e09c783bd4bca5a325253287ffd3a020a1e18bc14632e6ae30187` | Stock Broadcom BSA client (`30/30` verified dynamic exports for `Mgt`, `TmVsc`, `TmHci`, `TmGetHandle`, `Ag`, `Disc`, `SecBond`) |
| `bsa_server` | `4e2c75171967ceaf99ddc5f63dde64a905035802c39da16d8b4f2cb560a230ea` | Non-PIE fixed-VA `ET_EXEC` (`0x00400000`, zero ASLR; stays `100%` alive so `libInfraBluetooth.so @ 0x00b780` `brk #0x3e8` never trips and RMT-P1BT / Creators' App / A2DP keep working) |

### 1.1 Exclusive Dead Ver. `2.01` Donor Leaf (`0` Live-Leaf Leaks, `0` Collisions)
- **`didx`:** `0x01A7`, **`LEAF_VA`:** `0x05AE6118` (`grp=414`, `sid=0x0635`, `en9 = 0 -> 1`, iconless, `nrows = 6` exact).
- **Exclusive Rows:** `0x05AC6858..0x05AC6CA7` (`6 x 0xB8 B`), aliases `1442..1447` (`en9 = 0 -> 1`), all `5` leaf + `12` row callback pointers verified `R_AARCH64_RELATIVE` in `PT_GNU_RELRO`.
- **HUD Telemetry & Toast Bus:** Lock-free `struct btemic_hud_telemetry` (`'BEMC'` v1) at `H.data + 0x0200`; `UXMB` v1 source `UX_SRC_BTEMIC = 36u`.

### 1.2 Verified Ver. `2.01` `bsa_server` Sidecar Cave & 4 Atomic Hook Sites
`bsa_server` is patched **only in volatile RAM** via `/proc/<bsa_pid>/mem` **before `BSA_AgRegister()`** whenever Pair / Connect (Row 2) or Live Mic (Row 3 or Row 4) runs (keeping Row 1 Phase-0 Probe strictly `0`-`bsa_server`-patch!), gated by an exact 20-byte stock-word verification guard (fail-closed on any mismatch) and atomically rolled back on partial failure, Row 0 `Off`, Row 1 `Probe`, Row 5 `Self-Test`, or Level 38 Put-Back (`btemic_putback @ H+0x34`).

- **Dead RX Cave:** `uipc_sv_sco_*` at `0x0040C424..0x0040CAE0` (`1,724 B` max; built cave = **`1,696 B`**, `395` instructions, `0 ADRP`, `0 ARMv8.1 LSE`, `0 FP/NEON`).
  - `btemic_cave_sco_rx @ 0x0040C424`: Intercepts `btu_task` case `0x1200` (`BT_EVT_TO_BTU_HCI_SCO`), copies raw H4 `0x03` SCO payloads (`<= 64 B`) into `/tmp_bt/sco_rx.shm` lock-free SPSC ring (128 x 80 B slots), optionally sends 1:1 silent TX keepalive via `GKI_getpoolbuf(6)` (deterministically zeroing full 8 B `BT_HDR` via `str xzr, [x21]` before setting `len = 63`) + `bte_hcisu_send(p_tx, 0x2200)`, calls `GKI_freebuf(x19)`, and returns to `0x0047E1F0` (fixing stock Bluedroid's bug that misrouted SCO RX to `btu_hcif_process_event`).
  - `btemic_cave_evt_tap @ 0x0040C5D0`: Intercepts `btu_hcif_process_event` (`0x0047CC78`) ONLY for `0x2C` (`Synchronous_Connection_Complete`, reading `air_mode` at byte 18), `0x04` (`Connection_Request` with `link_type != 1` for incoming eSCO auto-accept via `GKI_getpoolbuf(2)` with `str xzr, [x0]` + `0x043E`/`0x0429`), and `0x05` (`Disconnection_Complete` matching `active_sco_handle` only). Every other HCI event executes the displaced `stp x29, x30, [sp, #-0x80]!` and branches to `0x0047CC7C`. Zero GKI leak: disassembly of `btu_task @ 0x0047E25C..0x0047E264` proves `btu_task` frees `x19` after `btu_hcif_process_event` returns.
  - `btemic_cave_doorbell @ 0x0040C80C`: Wraps `btu_task`'s `bl GKI_wait` (`0x0047E108`) with a 2-tick (~20 ms) poll, lazily mmaps `/tmp_bt/sco_rx.shm` into dead `.bss` slot `uipc_sv_sco_cb @ 0x0065AFE8`, executes `BTM_VendorSpecificCommand`, raw HCI (`0x0C26`/`0x0C2F`/`0x0428`/`0x043D`/`0x0406`) via `GKI_getpoolbuf(2)` (with `str xzr, [x0]` zeroing recycled `BT_HDR[0..7]`) + `btu_hcif_send_cmd(0, p_buf)`, and `BTM_GetHCIConnHandle` safely on `BTU_TASK`, and unmaps + zeroes `0x0065AFE8` cleanly on `teardown_req`.
- **4 Verified Hook Sites (Guard -> Patch -> Restore):**
  - `0x0047E180` (`btu_task` SCO RX): stock `0x540006A0` (`b.eq #0x47e254`) -> patch `0x54C71520` (`b.eq #0x40c424`)
  - `0x0047CC78` (`btu_hcif_process_event`): stock `0xA9B87BFD` (`stp x29, x30, [sp, #-0x80]!`) -> patch `0x17FE3E56` (`b #0x40c5d0`)
  - `0x0047E108` (`btu_task` `GKI_wait`): stock `0x97FE1B43` (`bl #0x404e14`) -> patch `0x97FE39C1` (`bl #0x40c80c`)
  - `0x004908F4` (`bta_ag_add_record` SDP version): stock `0x528020A2` (`mov w2, #0x105`) -> patch `0x528020C2` (`mov w2, #0x106`, active BEFORE `BSA_AgRegister()`!)
- **7 Disassembly-Verified `bsa_server` Helper ABIs:**
  - `GKI_getpoolbuf @ 0x00402FF4(u8 pool_id)`
  - `GKI_freebuf @ 0x00403170(void *p_buf)`
  - `GKI_wait @ 0x00404E14(u16 flag, u32 timeout)`
  - `bte_hcisu_send @ 0x004B51FC(void *p_buf /* x0 */, u16 event /* w1 */)` (argument order verified directly from `0x004B5208..0x004B5218`!)
  - `btu_hcif_send_cmd @ 0x0047C9F4(u8 controller_id /* w0 */, void *p_buf /* x1 */)`
  - `BTM_VendorSpecificCommand @ 0x0042D154(u16 opcode, u8 len, u8 *pl, void *cb)`
  - `BTM_GetHCIConnHandle @ 0x00428D88(const u8 *bd_addr, u8 transport)`

### 1.3 Verified Ver. `2.01` `libbsa.so` ABI Details
- Exact export is `BSA_TmHciInit` (`0x013ED8`), not `BSA_TmHciCmdInit`.
- `tBSA_TM_HCI_CMD` (`0x106 B`): MUST set `no_opcode_swap @ +0x06 = 1` so `bsa_sv_tm_hci_hdlr @ 0x004D685C` preserves `0x1002`/`0x1005` opcode byte order; `bsa_sv_tm_hci_cback @ 0x004D60B0` writes HCI command-complete payload (after status byte) at `+0x07`.
- `tBSA_TM_VSC`: `bsa_sv_tm_vsc_cback @ 0x004D59B4` sets `vsc.status = 0x044D` (returned by `BSA_TmVsc @ 0x013ED0`) on non-zero HCI command-complete status while placing the real BCM4339 HCI error byte in `vsc.data[0]`; Row 1 Probe unmasks `vsc.data[0]` on `0x044D` so toasts display the true controller error (e.g. `0x12`), not `0x4D`.
- `tBSA_AG_REGISTER` (`0x138 B`): MUST set `sco_route @ +0x134 = 0` (`BSA_SCO_ROUTE_PCM`) to bypass `bsa_sco_set_route` error `0xD2`.
- `tBSA_AG_RESULT` (`0x114 B`): `res = 20` (`UNAT`) sends `+BCS: 2` (`ok_flag = 0`) and `OK` (`ok_flag = 1`) over RFCOMM without invoking stubbed `bta_ag_sco_open`.
- **0-NAND Runtime SHM Guard & AArch64 Syscalls:** `be_open_create_shm()` executes Linux AArch64 `statfs("/tmp_bt", &sfs)` (`SYS_statfs = 43`) and refuses to open `/tmp_bt/sco_rx.shm` unless `f_type` is `TMPFS_MAGIC (0x01021994)` or `RAMFS_MAGIC (0x858458F6)`. `/proc` PID scan uses exact Linux AArch64 `O_DIRECTORY = 0x4000`.

---

## 2. 6-Row Opt-In Menu (`BT Earbud Mic`, Donor Leaf `0x01A7`)

| Row | Alias | Label | Behavior |
|---|---|---|---|
| 0 | `1442` | `Off` | Disarms `BTAB 0x46BF00`, sends `0x0406` SCO disconnect, restores `0xFC1C [0,0,0,0,0]`, unmaps `/tmp_bt/sco_rx.shm`, restores all 4 `bsa_server` hook words + `1,696 B` stock cave bytes, frees DMM & anonymous mmap (`mmap_live == 0`). |
| 1 | `1443` | `BCM4339 SCO Probe (5s)` | **Safe Phase-0 Silicon Probe (ZERO `bsa_server` RAM patches!)** using stock `BSA_TmHciCmd` (`0x1002` Read_Local_Supported_Commands parsing BT Core Spec §6.27 Octets 9/10/16/29; `0x1005` Read_Buffer_Size sync buffers `>= 60 B x 2`) + `BSA_TmVsc(0xFC1C, [0x01,0,0,0,0])` immediately followed by restore `[0x00,0,0,0,0]`. Unmasks `0x044D` `vsc.data[0]` real HCI errors and emits unmistakable UXMB toast (`BT SCO PROBE · PASS (043D)`, `BT SCO PROBE · PASS (0428)`, or exact failure hex status e.g. `BT SCO PROBE · FC1C 0x12`). |
| 2 | `1444` | `Pair / Connect Earbuds` | Installs guarded `bsa_server` hook (activating Hook 3 `0x004908F4` `0x105 -> 0x106`) BEFORE `BSA_AgRegister(sco_route=0)` so AG SDP advertises HFP 1.6 WBS (`+BRSF` bit 9), discovers HFP/HSP earbuds (filtering out phones), bonds via `BSA_SecBond`, opens SLC via `BSA_AgOpen`, and negotiates `AT+BAC` -> `+BCS: 2` -> `AT+BCS=2` -> `OK` once without spam. |
| 3 | `1445` | `Live Mic (16kHz mSBC)` | Installs guarded `bsa_server` cave, sends `0xFC1C [1,0,0,0,0]` + `0x0C26 (0x0063)` + `0x0C2F (1)` + `0x043D` (`Enhanced_Setup_Synchronous_Connection`, graceful `0x0428` fallback only if prior `0x1002` probe showed `0x043D` absent), drains 60 B H2-framed mSBC packets from `/tmp_bt/sco_rx.shm`, decodes 16 kHz PCM -> 3x 48 kHz stereo PCM -> `BTAB 0x46BF00` (`0x1800 B` slots). |
| 4 | `1446` | `Live Mic (8kHz CVSD)` | Universal narrowband HFP fallback (`0x0428` CVSD, `Packet_Type = 0x038F`, `voice_setting = 0x0060`) -> pure-integer 3-bit syllabic companding CVSD decoder -> 6x 48 kHz stereo PCM -> `BTAB 0x46BF00`. |
| 5 | `1447` | `Loopback Self-Test` | Runs offline in-RAM 16 kHz mSBC + 8 kHz CVSD encode -> eSCO packet -> decode -> 3x/6x polyphase 48 kHz -> `BTAB` ring verification with live UXMB toast (`BT MIC TEST · PASS`). |

---

## 3. Pure-Integer Audio DSP (`tools/src/bt_earbud_mic_msbc.c`)

Strictly freestanding pure integer (`0` FP/NEON, `0` libc, `0` mutable globals):
- **Wideband 16 kHz mSBC (A2DP Spec v1.3.2 Table 12.23 + HFP 1.6):** Bit-exact CRC-8 (`x^8+x^4+x^3+x^2+1`, init `0x0F`), loudness bit allocation (`bitpool=26`, `blocks=15`, `subbands=8`), H2 sync/reassembly (`0x01` + `{0x08,0x38,0xC8,0xF8}` for both aligned 60 B and segmented 30+30 B eSCO packets), bad-CRC/lost-packet PLC decay, and exact 8-subband polyphase synthesis (`D[i] = -8 * C[i]`). Produces a **bit-exact 57/57 B match** to the official Bluetooth SIG HFP 1.6 silent mSBC frame (`AD 00 00 C5 ... 6C`) and achieves **`69.22 dB`** 16 kHz round-trip SNR (`68.93 dB` after 3x 48 kHz upsampling).
- **Narrowband 8 kHz CVSD (BT Core Vol 2 Part B §9):** 64 kHz 1-bit delta modulation (`J=3`, `delta_min=10`, `delta_max=1280`, `beta=1023/1024`, `h=31/32`) with centered 8-tap 64 kHz -> 8 kHz boxcar decimation (`18.99 dB` 8 kHz SNR, `18.96 dB` after 6x 48 kHz upsampling at `12,000` peak 1 kHz sine).
- **Unified Integer-Grid Polyphase FIR Upsampler (Q15):** Shared 48-tap Blackman-windowed sinc table (`BTEMIC_POLY6_Q15[6][8]`, exact `32768` DC sum per phase, zero fractional phase shift; `step=2` for 3x 16->48 kHz **`73.29 dB`** pure SNR, `step=1` for 6x 8->48 kHz **`63.70 dB`** pure SNR).

---

## 4. Verification Summary & Honest Offline-vs-Silicon Boundary

### 4.1 Verified Offline Gates (100% PASS)
- **Ver. `2.01` Binary & ABI Audit:** `30/30` `libbsa.so` exports + `libsencore.so` DMM + `bsa_server` SHA-256 + 4 stock hook words + 4 stock cave prologue words + all 7 `bsa_server` helper ABIs verified.
- **ELF64 Relocs (`-g0`):** `0 R_AARCH64_ABS64/RELATIVE` / `0 .data.rel.ro*` across `cave.o` (`24` relocs), `blk.o` (`199` relocs), `msbc.o` (`32` relocs).
- **BSA Cave Capstone Audit:** `1,696 / 1,724 B` (`395` insns, `0 ADRP`, `0 LSE`, `0 FP`), all 3 encoded branch patches (`0x0047E180`, `0x0047CC78`, `0x0047E108`) Capstone-verified.
- **PIC Block Capstone & Section 1B Audit:** `22,672 B` (`4,684` insns, `0 ADRP`, `0 LSE`, `0 FP-arith`, `0 NVRAM`, `0` Section `1B` internal ASCII ptrs, lock-free `btemic_get()`).
- **Host x86_64 Unit Tests (`-O2 -Wall -Wextra -Werror`):** **`3,694 passed, 0 failed`**.
- **WSL2 QEMU AArch64 (`cortex-a53`, `-static`) + Real Cave Execution:** **`CAVE_EXEC=PASS TARGET=AArch64 bt_earbud_mic_c2_v1: 3,714 passed, 0 failed`** (directly executes assembled `btemic_cave_sco_rx`, `btemic_cave_evt_tap`, and `btemic_cave_doorbell` on AArch64 with `0xAA`-poisoned recycled GKI buffers!).
- **`c2_level_run.py --selftest`:** Level 36 (`36/36`), Level 37 (`36/36`), Level 38 (`36/36`) **ALL PASS**.
- **Layer-1 QEMU Coexistence (`bt_mic`, `pro_audio_lab`, `raw_stack`, `bt_a2dp_mon`, `bt_earbud_mic`):** **`PASS`** (`all_ok=True`, `menu_walker ok`, `live_leaf_leaks=0/962`, `didx=0x01a7` callbacks & labels verified, clean L38 Put-Back + re-apply).
- **`audit_all_collisions.py`** (combined across all staged Wave 35–37 `helper_pp` dirs): **`PASS [bt_earbud_mic_c2_v1] 22672 B pb_block -> 0 unrelocated internal string ptrs`**; **`ALL 59 MODE PROFILES (52 MP + 36 CP + 47 L37 PB; 55 expected_pb_*.h PIC-ptr clean) PASSED`**.

### 4.2 Honest Real-Silicon Validation Step (Phase-0 First!)
While every `appFw.so`, `libbsa.so`, `bsa_server`, `libsencore.so`, and `BTAB 0x46BF00` binary interface is proven against Ver. `2.01` firmware and executed under Cortex-A53 QEMU, the `BCM4339` internal Mask ROM's live response to `0xFC1C (SCO_Routing = 1)` and H4 `0x03` SCO clocking over `/dev/ttyAMA3` can only be observed on physical camera hardware. Run **Row 1 (`BCM4339 SCO Probe (5s)`)** first on real silicon: it installs **zero** `bsa_server` patches, restores `0xFC1C` immediately, and reports `BT SCO PROBE · PASS (043D)` / `PASS (0428)` (or the exact controller hex status) before engaging Row 2/Row 3/Row 4.

---

## 5. Staged Artifacts (`.build_work/build_bt_earbud_mic_v1/`)

| Artifact | Size | Headroom (`<= 65,520 B`) | SHA-256 |
|---|---:|---:|---|
| `helper_pp/expected_pb_bt_earbud_mic_c2_v1.h` | `149,937 B` | — (`22,672 B` block) | `718d4d90d0f874d61bcc2fdaba3221454443db442a0f7ce44626511aa9a9477b` |
| `helper_c2/libJit_c2_level36_bt_earbud_mic_c2_v1.so` | `32,288 B` | `33,232 B` free (`0 pwrite64`) | `1a3ccaf229bea8013ec6b02d103bb23ee12353494ca178834dd0abef3215f16f` |
| `helper_c2/libJit_c2_level37_bt_earbud_mic_c2_v1.so` | `33,888 B` | `31,632 B` free | `33a31cb0c9b2570e05f734a3897e517c54af2418d4a85bde367cb7104f1e04ef` |
| `helper_c2/libJit_c2_level38_bt_earbud_mic_c2_v1.so` | `33,632 B` | `31,888 B` free | `f944b7adcb1ea32335d0c8153d1008642c5387d3963c2e43c5bf38ecb3a1c9da` |
| `designs/bt_earbud_mic_c2_v1.json` | `2,453 B` | — | `90ea7aaded7935f40407a863687deb492e92cc98c9b8af12c4ce224f15d060fa` |
