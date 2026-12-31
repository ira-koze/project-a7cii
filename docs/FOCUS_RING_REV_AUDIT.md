# Wave 50 Track 50B (`w50-custom-focus-rev`) — Definitive Silicon & E-Mount Protocol Forensic Audit: Focus Ring Rotate (`didx=0x03bc`)

**Target Hardware:** Sony ILCE-7CM2 (a7C II) — Sony CXD90057 / CXD90058 (BIONZ XR ARMv7-R CP RTOS + AArch64 Cortex-A53 Linux AP), Firmware Ver. `2.01`  
**Audited Binaries (SHA-256 Verified):**
- `nflasha8_unpacked/cpapp-b.bin` (`18,090,880 B`, ARMv7-R Thumb-2, **load base `CP_BASE = 0x00108000`**, VA `0x00108000..0x01248B80`, SHA-256 `f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428`)
- `nflasha15_unpacked/lib/appFw.so` (`99,960,744 B`, AArch64 `ET_DYN`, `PT_LOAD[0] 0x0..0x51a6cff`, `PT_LOAD[1] VA 0x51b7718..0x5f63fb8`, SHA-256 `2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`)
- `nflasha15_unpacked/share/app/string_english_{horizontal,vertical,f,func_j}.uxc` (Ver. `2.01` English UI string tables)

**Policy:** 100% honest instruction-level forensics — **zero snake oil**, zero fake stubs, zero NAND/NVRAM/BKID writes.

---

## 1. Executive Verdict

| Question | Definitive Ver. `2.01` Forensic Verdict |
|---|---|
| **Can `cpapp-b.bin` or `appFw.so` reverse the physical focus ring direction (`Left(inf) <-> Right(inf)`) on an attached Sony E-mount lens?** | **NO — HARD HARDWARE & E-MOUNT PROTOCOL NO-GO (NO `focus_ring_rev_c2_v1` / `focus_ring_rev_cp_c2_v1` MODULE SHIPPED).** |
| **Does an E-mount lens run fly-by-wire focus through `cpapp-b.bin` (ring delta -> CP -> motor drive)?** | **NO — CLOSED-LOOP INSIDE THE LENS MCU.** Every VSYNC, L2B sub-tag `0x07` (`0x00a8daa4`) populates `0x01b1a783[0..5]`, where `(int8_t)0x01b1a783[0]` (`0x00a4cb6e`) reports focus-ring rotation telemetry. Exhaustive disassembly of **all 18 callers of `0x00a8dc4e`, all 6 callers of `0x00a8dc58`, all 3 callers of `0x00a4cb6e`, and the 1 caller of `0x00a5e23a`** proves **0** of them ever drive the focus motor (`0x00a4aad8`/`0x00a4ab00`/`0x00a4abca`/`0x00a4aa74`, `BL:MOVE_FC` `0x1d`, `BL:MOVE_FC_A` `0x43`). They drive only HUD distance-bar arrows, MF Assist triggers, DMF debounce, and remote-MF cancellation. |
| **Does `cpapp-b.bin` contain an E-mount Body-to-Lens (`B2L`) command or flag bit to tell the lens MCU to reverse its focus ring?** | **NO — ABSENT ACROSS ALL 99 E-MOUNT COMMANDS (`0x01..0x63` @ `0x0120553c`).** Auditing periodic VSYNC B2L `0x03` (`ch0`/`ch1`/`ch2`), periodic VSYNC B2L `0x04` (`0x00a5c04a`), all 19 async senders (`0x00406238`), all 24 sync senders (`0x00406800`), all 11 focus-queue senders (`0x00a5c366`), and `0x00402bf4` proves **zero** B2L packets carry a Focus Ring Direction bit. |
| **Then what ARE `appFw.so` `didx=0x03bc` (`0x05a22080`, `Focus Ring Rotate`) and CP `PID 0x40D7` (`SET_RING_FOCUS_DIRECTION`)?** | **Shared fixed-lens body-ring boilerplate (RX100 / RX10 / ZV-1).** On AP, `sequence_set_focus_ring_direction` (`0x0344a2f4 -> 0x034ccf48 -> 0x0352d77c`) hits a compiled-out 2-instruction stub (`str wzr, [x1]; ret`) that never sends `PID 0x40D7`. On CP, `PID 0x40D7` (`0x010fbb54 -> 0x008db3d5`) writes `*(0x0165a720 + 0x78c)`, which is **never read by any E-mount `LIF:`/`Mount_*` function**. Its sole functional reader (`0x003a9ab0`) lives inside the fixed-lens body quadrature ring loop (`0x003a99fa -> 0x00872190 -> 0x00a4da3c`), which immediately exits (`0x003a9a3a: beq.w #0x3a9ba8`) because ILCE-7CM2 has zero fixed-lens barrel rings (`0x01b1e1bb/bf/c3 == 0`). Even stock `string_english_f.uxc` (`0x021c6dff`) still carries the fixed-lens help string (`"zoom in (telephoto)/zoom out (wide) to the left/right rotation of the focus ring"`). |
| **How does Sony's working `Zoom Ring Rotate` (`PID 0x40C7`) compare?** | **The smoking-gun contrast.** `PID 0x40C7` (`appFw.so 0x034ccf08 -> 0x03542da0`) IS live on ILCE-7CM2: CP `0x003594d9` writes `*(0x0165a720 + 0x788)`, which `0x003e260c` packs into the E-mount B2L `0x03` ch0 struct (`+0x3c`), and `0x00a8d978..0x00a8d996` sets **B2L `0x03` byte `0x0d` bit 7 (`0x80`)** when the lens advertises capability byte `(*(0x01a03cdc))[0x51]` bit 6 (`0x00a97ee8`). No analogous wiring exists for `*(0x0165a720 + 0x78c)` (`PID 0x40D7`) anywhere in `cpapp-b.bin`. |
| **Is there a real, working way to get reversed manual focus rotation on ILCE-7CM2 today?** | **YES — FOR EXTERNAL / SOFTWARE FIZ CONTROLLERS (ALREADY BUILT).** `midi_fiz_c2_v1` (`tools/src/midi_fiz_core.h`, `FOCUS_INVERT=1` in `MIDI.CFG`) already provides real hardware-driven direction reversal for any USB-C MIDI/HID follow-focus wheel via E-mount `PID 0x4020` (`dir: 0=Far, 1=Near`, `step: 1..64`) with zero CP patches. Software/button/PTP MF (`PID 0x4020`, `0x4069`, `0x40DD`) is similarly reversible in AP without touching the lens barrel ring. |

**Why no patch is shipped:**
- Hooking `PID 0x40D7` / `0x003a9ab0` / `0x00a4da3c` is dead code on ILCE-7CM2 (`0x01b1e1bb/bf/c3 == 0`, no body quadrature ring hardware).
- Negating L2B telemetry `(int8_t)0x01b1a783[0]` in `0x00a4cb6e` / `0x00a8dc4e` would only flip the HUD distance-bar arrows (`0x00137be2`) while the physical lens motor continues moving in the unreversed direction — pure snake oil.
- Speculatively toggling undocumented reserved bits in B2L `0x03` (e.g., byte `0x0d` bit 6, which is skipped by both builder `0x00a8d8c0` and merger `0x00a8d9ac`) without any compiled E-mount lens protocol definition risks protocol desync or lens hang and violates strict zero-guesswork standards.

---

## 2. Smoking-Gun Contrast: `Zoom Ring Rotate` (`PID 0x40C7`) vs. `Focus Ring Rotate` (`PID 0x40D7`)

Comparing the two adjacent ring-direction features side by side across `appFw.so` and `cpapp-b.bin` settles the question beyond doubt:

| Pipeline Stage | `Zoom Ring Rotate` (`PID 0x40C7`) — **REAL E-MOUNT** | `Focus Ring Rotate` (`PID 0x40D7`) — **DEAD FIXED-LENS ONLY** |
|---|---|---|
| **`appFw.so` sequence caller** | `0x034ccf08` (`id = 0x65`) -> `bl #0x03542da0` | `0x034ccf48` (`id = 0x66`, called from `0x0344a2f4`) -> `bl #0x0352d77c` |
| **`appFw.so` Cetus IPC sender** | `0x03542da0`: builds Cetus packet with **`mov w2, #0x40c7`**, sends via `bl #0x036825d0` | `0x0352d77c`: **`str wzr, [x1]; ret`** (2-insn compiled-out stub; never sends `0x40d7`!) |
| **`cpapp-b.bin` Cetus PID table** | `0x010fba28`: `PID=0x40c7`, handler `0x003594d9`, check `0x00363931` | `0x010fbb54`: `PID=0x40d7`, handler `0x008db3d5`, check `0x00363fc9` |
| **`cpapp-b.bin` setting RAM slot** | `*(u32*)(0x0165a720 + 0x788)` (`0x0165aea8`) | `*(u32*)(0x0165a720 + 0x78c)` (`0x0165aeac`) |
| **Read by E-mount B2L `0x03` struct writer?** | **YES** — `0x003e260c: ldr.w r2, [r1, #0x788]; str r2, [sp, #0x6c]` (`struct+0x3c`) -> `0x0040c38c` -> `0x00a91b92` (`0x01a03d28`) | **NO** — `0` reads from `+0x78c` in any `LIF:` / `Mount_*` / B2L function across all `18.09 MB` |
| **Packed into E-mount B2L wire packet?** | **YES** — `0x00a8d978..0x00a8d996`: gated by `0x00a97ee8` (`(*(0x01a03cdc))[0x51]` bit 6) -> **B2L `0x03` byte `0x0d` bit 7 (`0x80`)** | **NO** — **0** B2L wire bits anywhere in `cpapp-b.bin` |
| **Read by fixed-lens body-ring loop (`0x003a99fa`)?** | YES (`0x003a9ade` for fixed-lens zoom ring) | **ONLY functional reader** (`0x003a9ab0`, unreachable because `0x01b1e1bb/bf/c3 == 0`) |

### Exact Disassembly Proof (`appFw.so` `0x034ccf08` vs `0x034ccf48`)

```asm
; appFw.so @ 0x034ccf08 — Zoom Ring Direction (LIVE: calls 0x03542da0 -> PID 0x40C7)
0x034ccf20: mov     w1, #0x65
0x034ccf24: bl      #0x3683324
0x034ccf28: mov     x1, x20
0x034ccf2c: mov     x0, x19
0x034ccf30: bl      #0x3542da0           ; constructs Cetus IPC packet: mov w2, #0x40c7 -> bl #0x36825d0

; appFw.so @ 0x034ccf48 — Focus Ring Direction (STUBBED: sole caller 0x0344a2f4)
0x034ccf60: mov     w1, #0x66
0x034ccf64: bl      #0x3683324
0x034ccf68: mov     x1, x20
0x034ccf6c: mov     x0, x19
0x034ccf70: bl      #0x352d77c           ; compiled-out no-op stub!

; appFw.so @ 0x0352d77c (complete function body = 8 bytes)
0x0352d77c: str     wzr, [x1]
0x0352d780: ret
```

### Exact Disassembly Proof (`cpapp-b.bin` B2L `0x03` ch0 Writer & Packer)

```asm
; cpapp-b.bin @ 0x003e260a (sole caller of 0x0040c38c -> 0x00a91b92 double-buffered 0x01a03d28)
0x003e260a: ldr     r1, [r4]             ; r1 = 0x0165a720 (Cetus camera setting struct)
0x003e260c: ldr.w   r2, [r1, #0x788]     ; SET_RING_ZOOM_DIRECTION (NEVER reads +0x78c!)
0x003e2610: str     r2, [sp, #0x6c]      ; struct+0x3c (base r0 = sp + 0x30 at 0x003e266a)
...
0x003e266a: add     r0, sp, #0x30
0x003e266c: bl      #0x40c38c            ; -> 0x00a91b92 -> double buffer @ 0x01a03d28

; cpapp-b.bin @ 0x00a8d978 (B2L 0x03 ch0 packet builder @ 0x00a8d8c0)
0x00a8d978: ldr     r0, [r5, #0x3c]      ; SET_RING_ZOOM_DIRECTION
0x00a8d97a: cmp     r0, #1
0x00a8d97c: bne     #0xa8d98e
0x00a8d97e: bl      #0xa97ee8            ; returns ((*(u8**)(0x01a03cdc))[0x51] >> 6) & 1
0x00a8d982: ldrb    r1, [r4, #0xd]
0x00a8d984: cmp     r0, #0
0x00a8d986: it      ne
0x00a8d988: movs    r0, #1
0x00a8d98a: lsls    r0, r0, #7           ; bit 7 (0x80) = Zoom Ring Rotate
0x00a8d98c: b       #0xa8d990
0x00a8d98e: movs    r0, #0
0x00a8d990: and     r1, r1, #0x7f
0x00a8d994: orrs    r0, r1
0x00a8d996: strb    r0, [r4, #0xd]       ; B2L 0x03 byte 0x0d bit 7
0x00a8d998: and     r0, r0, #0xdf
0x00a8d99c: ldrb.w  r1, [r5, #0x42]
0x00a8d9a0: orr.w   r0, r0, r1, lsl #5   ; B2L 0x03 byte 0x0d bit 5 (bit 6 is NEVER written!)
0x00a8d9a4: strb    r0, [r4, #0xd]
```

Even the companion ch0 merger function immediately following at `0x00a8d9ac..0x00a8da14` copies byte `0x0d` bit-by-bit using `bfi` for bits `0, 1, 2, 3, 4, 5` (`0x00a8d9d0..0x00a8da06`), **explicitly skips bit 6**, and masks bit 7 (`and r1, r1, #0x80` @ `0x00a8da0e`). Neither B2L `0x03` ch1 (`0x0041e094`, bytes `0x0e..0x13`) nor ch2 (`0x00a84986`, bytes `1..8`) ever touches byte `0x0d`.

---

## 3. Complete `cpapp-b.bin` Audit of `PID 0x40D7` & Fixed-Lens Body-Ring Path (`0x003a99fa`)

Scanning all `18,090,880 B` of `cpapp-b.bin` for accesses to `*(0x0165a720 + 0x78c)` (`SET_RING_FOCUS_DIRECTION`) yields **exactly four readers**:

| Reader VA | Function Role | Consumed by E-Mount Lens? |
|---|---|---:|
| `0x00363fda` | `CheckSetRingFocusDirection` (Cetus PID `0x40D7` parameter validator @ `0x010fbb54+0x10`) | NO |
| `0x00131f88` | Diagnostic trace logger | NO |
| `0x003aad4c` | Diagnostic/snapshot state copy buffer | NO |
| `0x003a9ab0` | Fixed-lens body control-ring quadrature polling loop (`0x003a99fa..0x003a9c18`) | **NO (gated off on ILCE-7CM2)** |

### Proof That `0x003a99fa` Is Fixed-Lens Body-Ring Hardware (Permanently Disabled on ILCE-7CM2)

1. **Hardware Existence Gate (`0x003a99fa..0x003a9a3a`):**
   At boot (`0x004b8962..0x004b89e4`), `cpapp-b.bin` loads 15 hardware-capability BKIDs from `0x0110fcd0` / `0x0110fd10` into destination RAM slots `0x0110fc88`:
   - Slot 10 (`0x0110fcb0`): `BKID 0x0003008d` -> `*(u8*)0x01b1e1bb` (body ring 0 exist)
   - Slot 11 (`0x0110fcb4`): `BKID 0x00030146` -> `*(u8*)0x01b1e1bf` (body ring 1 exist)
   - Slot 12 (`0x0110fcb8`): `BKID 0x00030147` -> `*(u8*)0x01b1e1c3` (body ring 2 exist)

   ```asm
   ; cpapp-b.bin @ 0x003a99fa
   0x003a99fa: movw    r1, #0xe1bb; movt r1, #0x1b1  ; body ring 0 exist
   0x003a9a00: movw    r0, #0xe1bf; movt r0, #0x1b1  ; body ring 1 exist
   0x003a9a0c: ldrb.w  sb, [r1]
   0x003a9a10: ldrb    r0, [r0]
   ...
   0x003a9a1e: movw    r0, #0xe1c3; movt r0, #0x1b1  ; body ring 2 exist
   ; sb = (ring0 != 0) + (ring1 != 0) + (ring2 != 0)
   0x003a9a36: cmp.w   sb, #0
   0x003a9a3a: beq.w   #0x3a9ba8                     ; ALWAYS TAKEN on ILCE-7CM2 -> writes 0 to 0x00a4da3c & exits!
   ```

2. **Hardware Quadrature Ring Driver (`0x008720c2..0x008721f2`):**
   Inside the `sb > 0` branch, `0x003a9a9e` calls `0x00872190(ring_id)`, which reads physical quadrature encoder counters from body-ring driver objects `0x01867f1c[0..2]` (used on fixed-lens RX100 / RX10 / ZV-1 cameras with barrel `LENS_RING_FOCUS_ZOOM` / `LENS_RING_FOCUS_IRIS` — see `appFw.so` enum strings at `0x04fcbd04` / `0x04fcbd19`).
3. **Sign-Negation Helper (`0x00a4da3c`) Is Exclusive to `0x003a99fa`:**
   ```asm
   ; cpapp-b.bin @ 0x00a4da3c (ONLY 3 callers in all 18.09 MB: 0x003a9b9a, 0x003a9bac, 0x003a9bde!)
   0x00a4da3c: movw    r1, #0xf69c; movt r1, #0x1ab
   0x00a4da44: ldrb.w  r1, [r1, #0x83]  ; fixed-lens focus-ring invert flag
   0x00a4da48: cbz     r1, #0xa4da4e
   0x00a4da4a: uxth    r0, r0
   0x00a4da4c: rsbs    r0, r0, #0       ; negate signed 16-bit encoder delta
   0x00a4da4e: movw    r1, #0xdf18; movt r1, #0x169
   0x00a4da56: strh    r0, [r1, #0xa]   ; store to 0x0169df18 + 0xa
   0x00a4da58: bx      lr
   ```
   All three callers of `0x00a4da3c` (`0x003a9b9a`, `0x003a9bac`, `0x003a9bde`) reside inside `0x003a99fa`, and the sole reader of `0x0169df18 + 0xa` (`0x00a4de46`, called only at `0x003a0944`) tests `delta != 0` solely as an activity/event bit (`orr.w r5, r5, r0, lsl #2` -> `0x009b78f8(1, 0xe00a)`). None of this path receives E-mount lens focus-ring packets.

---

## 4. Complete E-Mount L2B Telemetry Audit (`0x01b1a783[0..5]`): Proof That Lens Focus Ring Is Closed-Loop Inside the Lens MCU

When an E-mount lens is attached, `cpapp-b.bin` parses periodic Lens-to-Body (`L2B`) VSYNC sub-tag `0x07` (`0x00a8daa4`: `bl #0xa903a8(..., 7)`) into the 6-byte state array `0x01b1a783[0..5]`. Byte `0` — returned as `int8_t` by `0x00a4cb6e` (`bl #0xa8dc4e; ldrsb.w r0, [r0]; pop`) — is the live E-mount focus-ring rotation report (`<0` / `0` / `>0`).

Every single caller of the array getters `0x00a8dc4e` (`18` callers) and `0x00a8dc58` (`6` callers), plus every caller of `0x00a4cb6e` (`3` callers) and `0x00a5e23a` (`1` caller), was disassembled end-to-end:

| Entry / Caller VA | Bytes Read | Exact Behavior (Disassembly-Verified) | Drives Lens Motor? |
|---|---|---|---:|
| `0x00a5e23a` -> `0x00137be2` | `[0]` (signed) | Feeds `0x01b188f3` / `0x01b188f4` for on-screen MF Focus Distance bar (`0..0x77`) and near/far direction indicator arrows | **NO** |
| `0x003ea554` | `[0] != 0` | Cancels active remote/PTP/power-focus (`0x0169df18 + 3/4/7`) when the user manually touches the lens focus ring | **NO** |
| `0x00a6091e` | `[0] != 0` | Sets boolean `0x01b188fb` ("MF ring moved while not in AF" -> MF Assist / magnifier trigger) | **NO** |
| `0x00a97f9a` (`0x00a97f82`) | `[0] != 0` | Maintains debounced boolean `0x01b1ad17` + counter `0x01b1ad18` ("lens MF ring currently rotating") | **NO** |
| `0x00a4cb6e` -> `0x003a5d3e` | `[0] == 1 && ([2] & 1)` | Fires internal state notification `0x00996f34(0x11)` | **NO** |
| `0x00a4cb6e` -> `0x0099e5a6` | `[0] != 0` | Boolean ring-activity check during AF/DMF state machine | **NO** |
| `0x00a4cb6e` -> `0x0099ede2` | `[0] != 0` | 10-frame ring-activity debounce into `0x01b160eb` | **NO** |
| `0x00a5e7c8` | `[0]` | Lens-ID `0x802e` quirk timer only | **NO** |
| `0x004070f2..0x00407124` | `[0..5]` | Diagnostic trace copy buffer | **NO** |
| `0x0040c9e8` (`Mount_GetLensSwitchInfo`) | `[0..5]` | Exports lens switch/ring status struct | **NO** |
| `0x00a4cb20/30/60/80`, `0x00a97268/53e/6e8/803a/8824` | `[1..5]` | Zoom ring/rocker, AF/MF switch, Focus Hold button, iris/OSS switches | **NO** |

### Additional Telemetry Confirmation: `FocusRingPosition` (`0x0169dbb0 + 0x1b0`)
`FocusRingPosition` (`0x0169dbb0 + 0x1b0`, memcpy'd from `0x0169d958 + 0x1b0`) is **not** an encoder input; it is computed at `0x00138248` as:
```c
FocusRingPosition = 0xFFFFu ^ (uint16_t)(((pos - min_pos) * 0xFFFFu) / (max_pos - min_pos));
```
It is read-only normalized focus-distance telemetry for UI / HDMI / RTMD metadata.

### Where E-Mount Focus Motor Commands Actually Originate
In `cpapp-b.bin`, all camera-commanded E-mount MF step drives (`0x00a5e93c`: `mul r5, r0, r6; bl #0x00a4aa74` -> B2L `0x1d` `BL:MOVE_FC` / `0x43` `BL:MOVE_FC_A`) are dispatched from `0x003ea59a..0x003ea5bc` reading **`0x0169df18 + 3/4/5/7`** (Cetus AP/PTP/remote MF commands `PID 0x4020` / `0x4069` / `0x40DD`), **never** from `0x01b1a783[0]`. When the user turns the physical focus ring on a Sony E-mount lens, the lens's own internal MCU reads its ring encoder and directly drives its linear/SSM/XD focus actuator closed-loop, reporting movement (`0x01b1a783[0]`) to the body only as telemetry.

---

## 5. Exhaustive E-Mount B2L Protocol Audit (`0x01..0x63` @ `0x0120553c`)

To verify whether `cpapp-b.bin` implements a lens-MCU configuration command (analogous to `Zoom Ring Rotate` in B2L `0x03` byte `0x0d` bit 7), every E-mount protocol table entry and every B2L transmit site in `cpapp-b.bin` was audited:

1. **Command Table (`0x0120553c`, 99 entries `0x01..0x63`, 6 B/entry):** Every defined B2L/L2B opcode and length was decoded.
2. **Periodic VSYNC B2L `0x03` (21 B):**
   - `ch0` (`0x00a8d8c0`): byte `3` (bit 3), bytes `9..0xc`, byte `0xd` bits `0..5` + bit `7` (`Zoom Ring Rotate`, gated on `0x00a97ee8`). Bit `6` is never written or copied.
   - `ch1` (`0x0041e094`): bytes `0x0e..0x13` (AE/iris/shutter/flash fields from `0x01b1b79d`).
   - `ch2` (`0x00a84986`): bytes `1..8` (exposure/body flags from `0x00a85d56`).
3. **Periodic VSYNC B2L `0x04` (14 B, `0x00a5c04a`):**
   - Byte `4`: `0x80 | ([+0x184] << 1) | 1` (AF/MF control flags).
   - Byte `7`: focus drive speed.
   - Byte `0xa`: `*(u8*)0x01b187ea`.
   - Byte `0xb`: bit 0 (`+0x138 & ~+0x15a`), bit 1 (`0x00999b06` AF mode), bit 2 (`(*(0x010ff414))[+0x76]` set at `0x00997b8c`), bit 3 (`!0x00a989f2`), bits `[5:4]` (`+0x153`), bits `[7:6]` (`0x00999184`).
   - Bytes `0xc..0xd`: hardcoded `0, 0`.
4. **All On-Demand B2L Senders:**
   - **All 19 callers of async send `0x00406238`**, **all 24 callers of sync send `0x00406800`**, **all 11 callers of focus queue `0x00a5c366`**, and `0x00402bf4` (`0x13`/`0x4b`):
   - Startup capability/config: `0x01`, `0x07`, `0x08`, `0x09`, `0x0d`, `0x0e`, `0x0f`, `0x2b`, `0x32`, `0x3d`, `0x3f`, `0x4c`, `0x4e`, `0x5a`.
   - Focus motor drive: `0x1c..0x1f`, `0x22`, `0x23`, `0x34`, `0x3c`, `0x43..0x46`, `0x49`.
   - IS / OSS / Iris / Zoom: `0x13`, `0x19`, `0x24`, `0x26`, `0x4b`, `0x4f`, `0x50..0x54`, `0x5b`, `0x5d`, `0x5f`, `0x62`, `0x63`.
   - **Result:** **ZERO** E-mount B2L commands or bitfields anywhere in `cpapp-b.bin` configure Focus Ring Rotation direction.

---

## 6. Complete `appFw.so` Anatomy of Donor Leaf `0x05a22080` (`didx=0x03bc`)

Inspecting Ver. `2.01` `appFw.so` (with `SHT_RELA` `R_AARCH64_RELATIVE` applied) and `string_english_{horizontal,vertical,f}.uxc`:

| Field / Offset | Exact Ver. `2.01` Value | Decoded Meaning |
|---|---|---|
| `LEAF_INDEX` (`0x051c4f48`) | `didx = 0x03bc`, `leaf = 0x05a22080` | Setup menu operation-customize table (`0x051f2e80`, between `0x03ba` `REC w/ Shutter` and `0x03bd`) |
| `GRP_TO_DIDX` (`0x03df8d40`) | `grp = 943 (0x03af) -> didx = 0x03bc` | Leaf `+0x14` = `0x00000b81` (`2945`), `scr = (0x02e1, 0x04b7)` |
| Title (`+0x00`) & Help (`+0x0c`) | `0x0200aac5` / `0x021c6dff` | `"Focus Ring Rotate"` / `"Assigns [icon]zoom in (telephoto)/[icon]zoom out (wide) to the left/right rotation of the focus ring."` |
| Menu enabled flag (`+0x50`) & mode masks (`+0x30..+0x4c`) | `en9 = 0x00000000`, masks = `0x0` | **DISABLED** on ILCE-7CM2 |
| `sid` (`+0x64`) / `evt` (`+0x68`) | `sid = 0x07aa`, `evt = 0x39ae` | PRM storage `0x0286c2f8` (`0x07e72bb0`) / `0x0286c30c` (`0x07e72bb8`) |
| Callbacks (`+0x70/+0x78/+0x80/+0x88/+0xa8`) | `0x01bf20e0` / `0x01ba8148` / `0x01c10544` / `0x01c26dac` / `0x01ba80a0` | `fn88` dispatches event `0x39ae` (`0x02576854`) -> `sequence_set_focus_ring_direction` (`0x0344a2f4 -> 0x034ccf48 -> 0x0352d77c` stub) |
| Native rows (`+0x54 = 2`, `+0x58 = 0x059d5790`) | Row 0 (`0x059d5790`, alias `0x0ba8`, `avail 0x01ba8110`)<br>Row 1 (`0x059d5848`, alias `0x0ba9`, `avail 0x01ba80d8`) | Row 0: `0x021c6e2d` `"Left[icon]/Right[icon]"` (`0x021c6e02`: `"Assigns zoom in (telephoto) to the left rotation..."`)<br>Row 1: `0x021c6e2c` `"Right[icon]/Left[icon]"` (`0x021c6e04`: `"Assigns zoom out (wide) to the left rotation..."`) |

Even the English help strings in `string_english_f.uxc` confirm `0x05a22080` is a leftover fixed-lens control-ring setting, not an E-mount lens focus-ring reversal protocol.

---

## 7. Viable Real-Silicon Alternatives for Reversed Manual Focus on ILCE-7CM2

While reversing the **physical E-mount lens barrel focus ring** is blocked by the lens MCU's internal closed-loop motor drive and the absence of a B2L reversal bit in Ver. `2.01`, **camera-commanded / external-controller manual focus reversal IS 100% viable** (and already implemented for external FIZ controllers):

1. **Already Built & Verified in Repo — `midi_fiz_c2_v1` (`FOCUS_INVERT=1`):**
   - `tools/src/midi_fiz_core.h` (field `focus_invert` at line 404, parser key `FOCUS_INVERT` at line 507, inversion helper `mfiz_ab_map_target` at lines 543–545, focus loop at lines 638–654) **already implements real hardware direction reversal** (`0 = CW Far`, `1 = CW Near`) for any USB-C MIDI or HID Cinema FIZ follow-focus wheel.
   - Drives any autofocus E-mount lens cleanly over `appFw.so` `PID 0x4020` (`0x034cf348`, `dir: 0=Far / 1=Near`, bounded `step: 1..64`) with A/B hard stops (`PID 0x414D` position readback) and **zero CP patches**.
2. **Future Optional AP-Only Enhancement (Software / Button / Remote MF Polarity):**
   - Any AP-side manual focus controller driving `PID 0x4020` (`dir: 0=Far, 1=Near`), `PID 0x4069` (`wire_dir: 1=Near, 2=Far`), or `PID 0x40DD` (`wire_dir: 1=Near, 2=Far`) — such as `focus_rack_c2_v1`, `focus_hold_c2_v1`, `cine_fiz_cue_c2_v1`, or a future body-dial/custom-button MF driver — can trivially invert its `dir` polarity in AP RAM (or in CP `0x00a5e93c` for PTP remote focus), **strictly labeled as External/Remote/Dial MF Direction** so users are never misled into expecting physical lens-barrel ring reversal.

---

## 8. Final Track 50B Decision & Resource Disposition

- **Verdict:** **HONEST NO-GO FOR `focus_ring_rev_cp_c2_v1` / `focus_ring_rev_c2_v1`.** No fake menu unhide, no dead fixed-lens `0x003a9ab0` hook, and no telemetry-only `0x01b1a783[0]` inversion is shipped.
- **Exclusive Resources Returned 100% Untouched & Free (0 Collisions):**
  - **Donor Leaf:** `0x05a22080` (`didx=0x03bc`, `Focus Ring Rotate`, `en9=0`, `nrows=2`, `rows=0x059d5790`, `sid=0x07aa`, `evt=0x39ae`, `grp=2945 / 0x0b81`) — untouched and free for future modules.
  - **CP Volatile Mailbox:** `0x00115a00..0x00115a3f` (`64 B`) — untouched and free.
  - **`NATV_SRC` ID:** `61u` — untouched and free.
- **Deliverable Written:** `docs/FOCUS_RING_REV_AUDIT.md` (LF `\n`, `0` CRLF, `0` edits to any shared or peer files, `0` writes to sibling kits).
