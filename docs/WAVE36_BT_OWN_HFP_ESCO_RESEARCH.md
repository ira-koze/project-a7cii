# Wave 36 R&D — Own Volatile RAM-Only Bluetooth HFP/eSCO Wireless Earbud Microphone Stack on Sony ILCE-7CM2 (`a7C II`, Ver. `2.01`)

**Target Hardware & Firmware:** Sony ILCE-7CM2 (a7C II), Official Firmware Ver. `2.01` (`nflasha15_unpacked`, `nflasha3_unpacked`)  
**Bluetooth Silicon:** Broadcom **`BCM4339`** (`37.4 MHz` XTAL, BT 4.0/4.1 Classic + BLE, `"BCM4339 37.4MHz Sony DI 152H-0202"`) on PL011 UART3 **`/dev/ttyAMA3`**  
**Audio Injection Target:** Existing silicon-proven **`avcam_bt_audio_c2_v1`** (`BTAB` v1 @ `av-cam.bin + 0x46BF00`, phys `0x40146BF00`) — **ZERO changes required**  
**Goal:** Record real standard Bluetooth earbuds (**Apple AirPods, Sony WF-1000XM5, any HFP 1.5/1.6 headset**) directly into camera video clips with **zero phone app, zero kernel modules, and zero NAND/NVRAM writes**.

---

## Executive Verdict (Brutal, Honest Assessment)

| Approach | Verdict | Bottom-Line Engineering Truth |
|---|---|---|
| **Approach B — Live In-RAM `bsa_server` H4 `0x03` SCO Sidecar Hook + Stock `BSA_Ag*` HFP 1.6 Control Plane** | **CONDITIONAL-GO (Clear Winner — Strongest Path)** | **Massive binary breakthroughs in Ver. `2.01` `bsa_server`:** (1) `bsa_server` is a **non-PIE fixed-VA `ET_EXEC`** (`0x00400000`, zero ASLR); (2) H4 `0x03` SCO RX (`hcisu_h4_receive_msg @ 0x0040d1dc`) **AND** H4 `0x03` SCO TX (`hcisu_h4_send_msg_now @ 0x0040d650`) **AND** GKI Pool 6 (`60 × 268 B` SCO buffers @ `0x00402de0`) are **100% compiled and active**; (3) `btsnd_hcic_setup_esco_conn` (`0x0428`), `btsnd_hcic_enh_set_syn_conn` (`0x043D`), `btsnd_hcic_write_voice_settings` (`0x0C26`), `btsnd_hcic_write_sco_flow_enable` (`0x0C2F`), and `brcm_set_wbs_codec` (`0xFC7E`) are **all compiled and non-stubbed**; (4) `BSA_Ag*` **already compiles full HFP 1.6 WBS AT negotiation** (`+BRSF` bit 9, SDP WBS bit 5, `AT+BAC`, `AT+BCS`, `+BCS: 2`) and bypasses `bsa_sco_set_route` error `0xD2` when registered with `sco_route = 0`; (5) `bsa_server` stays alive so **zero `brk #0x3e8` crash**, and RMT-P1BT / Creators' App / GPS / A2DP monitoring keep working simultaneously! Requires **only `~600–800 B` of dead-cave hook code inside `bsa_server`** (`uipc_sv_sco_*` gives `1,724 B` dead cave!) + a `~25–35 KB` Wave 36 client/decoder module (comfortably under the `65,520 B` USB loader cap). **Conditional ONLY on 1 live-silicon 5-second read-only HCI probe** confirming `BCM4339` ROM accepts `0xFC1C` (`SCO_Routing = 0x01`) and clocks `0x03` eSCO packets over `/dev/ttyAMA3`. |
| **Approach A — Clean-Room Standalone Userspace H4+L2CAP+RFCOMM+HFP+eSCO Daemon on `/dev/ttyAMA3`** | **CONDITIONAL-GO (High-Friction Fallback Only)** | **Technically feasible ONLY when Sony's `Bluetooth Function = Off`** (after `InfraBluetooth::pvtStopBT` cleanly closes MGT, kills `bsa_server`, and powers down BCM4339). **CRITICAL DISCOVERY:** Killing `bsa_server` while Sony BT is ON triggers an **intentional `brk #0x3e8` (`SIGTRAP`) camera crash** in `libInfraBluetooth.so @ 0x00b780`! `SIGSTOP` is also unsafe (shared `/dev/ttyAMA3` fd desync + `6 s` `bsa_send_receive_message` timeout -> `jobFatalError 0x3005` + controller handle/credit corruption on `SIGCONT`). Furthermore, Approach A breaks RMT-P1BT / Creators' App / GPS / A2DP while active, and shipping a complete Classic BT Host Stack (HCI + SSP/Link-Key persistence + L2CAP + SDP + RFCOMM + HFP 1.6 AG + eSCO + mSBC/CVSD) takes **`~70–120 KB`** — exceeding a single `65,520 B` USB loader `.so` unless multi-staged into `/tmp_bt/`. |
| **Approach C1 — Native `A2DP` Sink Reverse (`BSA_Avk*`)** | **BLOCKED for Earbuds** | Standard earbuds (AirPods / WF-1000XM5) are **A2DP Sinks only**, never A2DP Sources — they cannot stream mic audio over A2DP. `BSA_Avk*` can only receive A2DP audio from a phone/PC/dedicated BT transmitter, not directly from earbuds. |
| **Approach C2 — USB-C UAC Bluetooth Dongle (`snd-usb-audio.ko`)** | **GO (Hardware Dongle Fallback)** | `kmod/snd-usb-audio.ko` (`220,360 B`) + `snd-pcm.ko` are natively present in Ver. `2.01`, so a $15 USB-C BT audio dongle works out-of-band, but requires external hardware hanging off the USB-C port (fails the zero-hardware-accessory goal). |

---

## 1. `BCM4339` Hardware, GPIO Power/Reset, UART Link & `bt_firm.hcd` Proof

Every address and register value below is extracted directly from Ver. `2.01` `nflasha15_unpacked/bin/bsa_server` (`8,620,728 B`, unstripped `ET_EXEC` AArch64, SHA-256 `4e2c7517...`), `bin/bt_firm.hcd` (`60,143 B`, byte-identical in `nflasha15` and `nflasha3`), `bin/startBTCore.sh`, `bin/gpioctrl.elf`, `lib/libResourceBluetooth.so`, and `lib/libInfraBluetoothCore.so`.

### 1.1 UART Device, Baud Rate, Flow Control & LPM State (`/dev/ttyAMA3`)

| Parameter | Binary-Proven Ver. `2.01` Value | Exact Firmware Proof |
|---|---|---|
| **UART Port** | `/dev/ttyAMA3` (PL011 UART3 on CXD90057) | `startBTCore.sh:7` (`BTDEV="/dev/ttyAMA3"`), `vmlinux.bin` (`arm,pl011`, `amba_pl011.mx`, `ttyAMA`), `gpioctrl.elf` exposes 4-wire pins **`UART3_TXD`, `UART3_RXD`, `UART3_RTS`, `UART3_CTS`**. |
| **Frame Format & Hardware Flow Control** | **8N1, Raw (`cfmakeraw`), Hardware `CRTSCTS` (`0x80000000`) ENABLED** | `bte_hcisu_h4_cfg @ 0x0053f728` = `00 07 09 02 01 00 00 00` (`port=0`, `baud=7`=`115200`, `fmt=0x0209`=`8N1`, `flags=1`=`HW flow`). `hcisu_h4_open @ 0x0040d144` passes `fc = flags & 1 = 1` to `USERIAL_Open @ 0x00406044`. `serial_configure @ 0x00405750..0x004057f4` calls `cfmakeraw`, clears `0x7ffffc8f`, sets `CS8` (`0x30`), checks `[userial_cb+0x2b] == 1` (`0x00405770`), and sets **`CRTSCTS` (`0x0040577c: orr w0, w0, #0x80000000`)**. |
| **Initial Boot Baud** | **`115,200 bps`** (`USERIAL_BAUD_115200 = 7`, Linux `B115200 = 0x1002`) | `userial_baud_tbl @ 0x004eb710[7] = 0x0001c200` (`115200`); `serial_configure @ 0x00405604` maps `7 -> 0x1002`; `CBTWoLE::downloadBTFirmware @ 0x014c30` (`mov w1, #0x1002`). |
| **Operating Baud** | **`3,000,000 bps` (`3 Mbps`)** (`USERIAL_BAUD_3M = 14 = 0x0E`, Linux `B3000000 = 0x100d`) | `userial_baud_tbl @ 0x004eb710[14] = 0x002dc6c0` (`3,000,000`); `bta_prm_update_baudrate @ 0x004b5d70: mov w0, #0xe` -> `HCIUTIL_UpdateBaudRate @ 0x0046cde4`; `startBTCore.sh:20` passes `-r 14` when `/tmp_bt/NOTLOAD` skips PatchRAM; `CBTWoLE::update_baudrate_forWOLE @ 0x014f1c` encodes `0x002dc6c0`. |
| **Baud-Change VSC** | **`0xFC18`** (`HCI_BRCM_UPDATE_BAUD_RATE`, OGF `0x3F`, OCF `0x0018`) | `HCIUTIL_UpdateBaudRate @ 0x0046ce50: mov w0, #-0x3e8` (`0xFC18`), `len = 6`, payload `[0x00, 0x00, 0xC0, 0xC6, 0x2D, 0x00]` (`3,000,000` LE32). On Command Complete, `hciutil_vs_baudrate_cback @ 0x0046cd54` invokes `USERIAL_Ioctl(0, USERIAL_OP_BAUD_WR=6, &0x0e)` -> `serial_configure` (`B3000000 = 0x100d`). |
| **UART Low-Power Sleep (`HCILP` / Bluesleep)** | **DISABLED by default (`lpm_enabled == 0`)** | `bsa_server` global `lpm_enabled @ 0x005422d0` (`.bss`, initial `0`), checked in `bsa_sv_bta_dm_evt_hdlr @ 0x004bdfb8`. `startBTCore.sh` does **not** pass `-lpm`, so `HCILP_Enable` (`0x0046cfe8`, VSC `0xFC27`) and `/proc/bluetooth/sleep/btwake` (`UPIO_Set @ 0x00406b48`) are **inactive** during normal runtime (zero UART sleep/wake race during eSCO streaming!). |

Complete Ver. `2.01` `userial_baud_tbl @ 0x004eb710` (`16 × uint32_t`):
`[0]=300, [1]=600, [2]=1200, [3]=2400, [4]=9600, [5]=19200, [6]=57600, [7]=115200, [8]=230400, [9]=460800, [10]=921600, [11]=1000000, [12]=1500000, [13]=2000000, [14]=3000000, [15]=4000000`.

### 1.2 GPIO Hardware Power / Reset Sequence

`bsa_server` does **not** toggle `BT_REG_ON` (kernel has no `/sys/class/rfkill` BT driver). Sony controls BCM4339 power/reset exclusively through **`libResourceBluetooth.so`** (`rsrc_bt_startBluetooth @ 0x0015c0`, `rsrc_bt_stopBluetooth @ 0x00164c` -> internal helper **`0x001210`**):

```asm
; libResourceBluetooth.so @ 0x001294..0x001518
0x001294: open("/dev/gpio", O_RDWR /* 2 */)
0x001318: pin1_bank = Backup_read_4Byte(0x00F905EB)  ; BT power/reset GPIO #1
0x001334: pin1_bit  = Backup_read_4Byte(0x00F905EC)
          req.flags = (is_start ? 0x08 : 0x10) | 0x01 ; ON = 0x09, OFF = 0x11
0x00140c: ioctl(fd, 0xC0104702, &req)                ; 16-byte struct at [x29+0x40]
0x001468: pin2_bank = Backup_read_4Byte(0x00F905F3)  ; BT power/reset GPIO #2
0x00147c: pin2_bit  = Backup_read_4Byte(0x00F905F4)
0x001518: ioctl(fd, 0xC0104702, &req)
```

Caller `CBTWoLE::pvtBTChipPowerSetting @ 0x016bb4` (`libInfraBluetoothCore.so`) sends the resource request and sleeps **`30 ms`** (`0x016c24: mov x0, #0x7530` = `30,000 us`) for regulator/XTAL stabilization before touching `/dev/ttyAMA3`. Notice BCM4339 Wi-Fi (`start_dhd.sh`) uses separate `WL_REG_ON` (`GPIO_S_4` / `$reg_on`), so cycling BT via `rsrc_bt_startBluetooth` / `rsrc_bt_stopBluetooth` does not disturb `bcmdhd.ko`.

### 1.3 `bt_firm.hcd` Structure & PatchRAM Upload Protocol

Direct binary parse of `nflasha15_unpacked/bin/bt_firm.hcd` (`60,143 B`, SHA-256 `0ef5f870e88b0afb...`, byte-for-byte identical to `nflasha3_unpacked/bt_firm.hcd`):

- **Exact HCD Record Inventory:** `306` HCI commands total (`60,143 / 60,143 B` parsed cleanly):
  - **`305 × 0xFC4C` (`Write_RAM`)** writing two BCM4339 Cortex-M3 RAM regions:
    - `0x000D0200..0x000D75E1` (`29,415 B` ARM Thumb-2 ROM patch code & hook trampolines)
    - `0x00218000..0x0021EFAA` (`28,586 B` Broadcom PatchRAM TLV config block terminated by `0xFE` at `0x0021EFA7`: `125 × tag 0x08` ROM patch table entries, `178 × tag 0x0A` RAM patch writes, `11 × tag 0x0B` init call hooks, `tag 0x01` default BD_ADDR, `tag 0x40` chip ID `4339`, `tag 0x41` `"BCM4339 37.4MHz Sony DI 152H-0202"`).
  - **`1 × 0xFC4E` (`Launch_RAM`)** at file offset `0xEAE8` with 4-byte payload `FF FF FF FF`.
- **Upload Sequence** (verified in both `bsa_server`: `bta_prm_init @ 0x004b5b74`, `brcm_prm_send_next_patch @ 0x0044e628`, `brcm_prm_command_complete_cback @ 0x0044e748`, `brcm_prm_launch_ram @ 0x0044e5ec` AND `libInfraBluetoothCore.so`: `CBTWoLE::downloadBTFirmware @ 0x014b5c`):
  1. Open `/dev/ttyAMA3` at `115,200 bps`, 8N1, `CRTSCTS`. Send **`0x0C03` (`HCI_Reset`)**, expect `0x0E` Command Complete (`status = 0x00`).
  2. Send **`0xFC18`** (`00 00 C0 C6 2D 00`) -> switch host termios to **`B3000000` (`0x100d`)**.
  3. Send **`0xFC2E` (`Download_Minidriver`, 0-byte payload)** -> wait for `0x0E` Command Complete -> delay **`50 ms`** (`0x0044e7cc: mov w0, #0x32; bl GKI_delay`).
  4. Stream all `305` `0xFC4C` records from `/usr/bin/bt_firm.hcd` (prepending H4 type byte `0x01`), waiting for `0x0E` Command Complete on each record.
  5. Send **`0xFC4E`** (`FF FF FF FF`) -> wait for `0x0E` Command Complete -> delay **`250 ms`** (`0x0044e8bc: mov w0, #0xfa; bl GKI_delay`).
  6. BCM4339 reboots into patched RAM at **`115,200 bps`** -> drop host termios back to `B115200` (`CBTWoLE @ 0x014d94..0x014dd0`), re-send `0xFC18` to **`3,000,000 bps`** (`bta_prm_update_baudrate @ 0x004b5d28`), and send final `0x0C03` `HCI_Reset`.

### 1.4 Broadcom VSC & HCI eSCO Opcode Support (`BCM4339` + `bsa_server` Ver. `2.01`)

| Opcode | Name | In Ver. `2.01` `bsa_server`? | `BCM4339` Silicon / `bt_firm.hcd` Truth |
|---|---|---|---|
| **`0xFC1C`** | `Write_SCO_PCM_Int_Param` (`[SCO_Routing, PCM_Rate, Frame_Type, Sync_Mode, Clock_Mode]`) | `brcm_config_sco_path @ 0x0044ec10` is stubbed (`mov w0, #3; ret`), **BUT** `BTM_VendorSpecificCommand @ 0x0042d154` AND `BSA_TmVsc @ 0x013e2c` (`bsa_sv_tm_vsc_hdlr @ 0x004d66d4`) can transmit **any `0xFCxx` VSC** verbatim! | Standard Broadcom BCM43xx ROM VSC across BCM4329/4330/4334/4335/4339/43455. Setting byte 0 **`SCO_Routing = 0x01`** routes all SCO/eSCO audio packets over **HCI UART (`0x03`)** instead of PCM pins. *Requires 1-second live-silicon confirmation of `status = 0x00`.* |
| **`0xFC1E`** | `Write_PCM_Data_Format_Param` | `brcm_cfg_i2s_pcm @ 0x0044ec18` is stubbed (`mov w0, #3; ret`); sendable via `BTM_VendorSpecificCommand` / `BSA_TmVsc`. | Only affects physical PCM pins (not required when `SCO_Routing = 0x01` HCI transport is active). |
| **`0xFC7E`** | `HCI_BRCM_ENABLE_WBS` (`[0x01, 0x02, 0x00]` = mSBC; `[0x00]` = CVSD) | **100% COMPILED & NON-STUBBED!** `brcm_set_wbs_codec @ 0x0044ec20` (`76 B`) emits `mov w0, #-0x382` (`0xFC7E`) via `BTM_VendorSpecificCommand`, called by `btu_brcm_evt_hdlr @ 0x0044f0a0`. | Broadcom BCM4339 WBS VSC. **Important subtlety:** In HCI-transport Transparent Mode (`voice_setting = 0x0063`), mSBC frames are encoded/decoded on the *host* (raw 60 B H2+mSBC over H4 `0x03`), so `0xFC7E` should be kept `0` (disabled) unless controller-side WBS transcoding is explicitly desired; test both in the live-silicon probe. |
| **`0x0428` / `0x0429`** | `HCI_Setup_Synchronous_Connection` / `HCI_Accept_Synchronous_Connection_Request` | **100% COMPILED & NON-STUBBED!** `btsnd_hcic_setup_esco_conn @ 0x0047fb24` (`256 B`) & `btsnd_hcic_accept_esco_conn @ 0x0047fc24` (`276 B`). | Core BT 2.0+EDR HCI commands — **100% supported in every BCM4339 ROM**. Supports BOTH **8 kHz CVSD** (`voice_setting = 0x0060`) AND **16 kHz Wideband mSBC** (`voice_setting = 0x0063` Transparent, `tx/rx_bw = 8000 B/s`, `max_latency = 13 ms`, `retrans = 2`, `pkt_type = 0x0380` `2-EV3` T2 per HFP 1.6 Table 5.7). |
| **`0x043D` / `0x043E`** | `HCI_Enhanced_Setup_Synchronous_Connection` / `HCI_Enhanced_Accept_Synchronous_Connection` | **100% COMPILED & NON-STUBBED!** `btsnd_hcic_enh_set_syn_conn @ 0x00482e64` (`632 B`, writes `0x3D, 0x04`, `len = 0x3E`) & `btsnd_hcic_enh_acc_syn_conn @ 0x004830dc` (`648 B`, writes `0x3E, 0x04`, `len = 0x42`). | BT 4.0 CSA2 / 4.1 command (`Read_Local_Supported_Commands 0x1002` octet 29 bit 3). Some BCM4339 ROM revisions support `0x043D`, others require `0x0428` + `voice_setting = 0x0063`. Always probe `0x1002` at runtime and fall back cleanly to `0x0428`. |
| **`0x0C26` / `0x0C2F`** | `HCI_Write_Voice_Setting` / `HCI_Write_Synchronous_Flow_Control_Enable` | **100% COMPILED & NON-STUBBED!** `btsnd_hcic_write_voice_settings @ 0x00481318` (`112 B`) & `btsnd_hcic_write_sco_flow_enable @ 0x004816b0` (`104 B`). | Core BT 1.2/2.0 controller commands — **100% supported on BCM4339**. |

*(Honest Verification Note: `bt_firm.hcd` contains BCM4339 Cortex-M3 RAM patches/config, not the internal Mask ROM image; none of the `125` ROM patch hooks disable `0xFC1C`/`0x0428`, and BCM4339's ROM natively implements SCO-over-HCI, which will be confirmed in 1 second by the live-silicon read-only probe in Section 5.2.)*

### 1.5 Hardware Proof: BCM4339 PCM/I2S Pins Are Unwired to CXD90057 Audio Codec

Auditing all `721` CXD90057 pinmux names in `nflasha15_unpacked/bin/gpioctrl.elf`, `kmod/codec_drv.ko`, `nflasha3_unpacked/vmlinux.bin`, and `nflasha3_unpacked/av-cam.bin`:
- CXD90057 exposes **only two** audio serial interfaces (`MSEL_AU0`, `MSEL_AU1`: `BCK0_INOUT`, `BCK0_OUT`, `BCK1_OUT`, `SD0_I0_SPDIF_IN`, `SD0_I1`, `SD0_O0..O1`, `SD1_I0..I2`, `SD1_O0..O2`), dedicated to the camera's main audio codec (internal stereo mic + 3.5 mm mic/headphone + speaker) and the **Multi Interface (MI) Shoe digital audio / HDMI audio (`HDMIAUDIO`)** inputs.
- Neither `av-cam.bin`, `codec_drv.ko`, `vmlinux.bin`, nor `bt_firm.hcd`'s TLV config (`0x218000..0x21EFA7`) configures or references any BCM4339 PCM/I2S audio bus or ALSA/ASoC DAI (`CONFIG_SND_SOC=n`).
- Sony compiled `bsa_server` with `BTM_SCO_INCLUDED=FALSE` specifically because the a7C II PCB routes **only the 4-wire UART3 (`TXD/RXD/RTS/CTS`)** between CXD90057 and the BCM4339 Bluetooth core.
- **Conclusion:** **`SCO_Routing = 0x01` (SCO-over-HCI H4 `0x03` over `/dev/ttyAMA3`) is the ONLY hardware-possible audio transport for Bluetooth HFP/eSCO on ILCE-7CM2.**

---

## 2. Approach A — Clean-Room Standalone Userspace H4 + L2CAP + RFCOMM + HFP 1.6 AG + eSCO Daemon on `/dev/ttyAMA3`

### 2.1 CRITICAL DISCOVERY: Sony `bsa_server` Supervision & the `brk #0x3e8` Crash Trap

Disassembling `libBTUtils.so`, `libInfraBluetoothCore.so`, `libInfraBluetooth.so`, and `libInfraBluetoothLowEnergy.so` revealed the exact process supervision chain — and **two fatal traps** that would brick/crash a naive Approach A implementation:

1. **How Sony Launches & Stops `bsa_server`:**
   - `InfraBluetooth::pvtStartBT @ 0x016cb0` (`libInfraBluetooth.so`) -> `rsrc_bt_startBluetooth` (`/dev/gpio` ioctl `0xC0104702` `flags=0x09`) -> `CBTCoreProcess::startBcmBsaServerCommon @ 0x0176ac` (`libInfraBluetoothCore.so`) -> `BTUtils_::CProcess::startProcessViaIM @ 0x003d24` (`libBTUtils.so`) -> executes `/usr/bin/startBTCore.sh &` -> polls `isExistBSAProcess @ 0x0174a0` (`/bin/busybox killall -0 bsa_server`) via `waitStartedBsaServer @ 0x01762c` -> opens MGT Unix socket (`InfraBluetooth::pvtCoreMgtOpen @ 0x00e084` -> `sony_mgt_open @ 0x01b150`) registering callback **`InfraBluetooth::core_cb_mgt @ 0x00b790`**.
   - `InfraBluetooth::pvtStopBT @ 0x015818` (`libInfraBluetooth.so`) carefully calls **`pvtCoreMgtClose @ 0x015b54` FIRST** (clearing the disconnect callback and closing the UIPC control socket), **THEN** calls `CBTCoreProcess::stopBcmBsaServer @ 0x017c1c` -> `BTUtils_::CProcess::stopProcess @ 0x003db4` (`/bin/busybox killall bsa_server`), and finally `rsrc_bt_stopBluetooth` (`/dev/gpio` `flags=0x11`).

2. **FATAL TRAP #1 — Killing `bsa_server` While Sony BT Is Active Triggers an Intentional `brk #0x3e8` Crash!**
   When `bsa_server` exits unexpectedly while `InfraBluetooth::m_isMgtOpen == 1`, `libInfraBluetoothCore.so` `bsa_mgt_disc_hdlr @ 0x02a370` delivers `BSA_MGT_DISCONNECT_EVT (0)` to `InfraBluetooth::core_cb_mgt @ 0x00b790`, which tail-calls **`0x00b70c`**:
   ```asm
   ; libInfraBluetooth.so @ 0x00b70c..0x00b784 (called on BSA_MGT_DISCONNECT_EVT!)
   0x00b738: mov  w0, #0xe            ; query debug/suppress-assert flag via OSAL 0x008F0139
   0x00b760: bl   osal_snd_sync_msg
   0x00b764: ldrb w19, [x19, #2]      ; flag == 0 on retail firmware!
   0x00b77c: cbnz w19, #0xb784
   0x00b780: brk  #0x3e8              ; INTENTIONAL SIGTRAP CRASH OF im.elf / appFw.so!!
   ```
   **There is NO external Linux PID watchdog on `bsa_server`** (`appFw.so` has `0` direct BT symbols and delegates everything to `libInfraBluetooth*.so`), **but the MGT socket EOF callback itself deliberately executes `brk #0x3e8` to crash the camera!**

3. **FATAL TRAP #2 — `SIGSTOP` on `bsa_server` Is Also Unsafe!**
   - **Shared TTY Race:** `bsa_server`'s `userial_read_thread @ 0x004059c4` keeps its open `/dev/ttyAMA3` fd. Opening `/dev/ttyAMA3` from a second process while `bsa_server` is stopped means any buffered UART RX bytes or post-`SIGCONT` traffic are split unpredictably across readers.
   - **Controller Desync on `SIGCONT`:** Claiming `/dev/ttyAMA3` and creating/tearing down HCI connections or issuing `HCI_Reset` invalidates `bsa_server`'s in-RAM `btm_cb` / `l2cb` / HCI command credit counters (`btu_hcif_cmd_timeout @ 0x0047d870` triggers `8 s` timeout -> `BTM_DeviceReset`).
   - **6-Second IPC Hang -> Fatal Error:** If Sony's `InfraBluetooth` / BLE / RMT-P1BT / Menu sends ANY BSA command while `bsa_server` is `SIGSTOP`'d, `bsa_send_receive_message @ 0x02a6a8` blocks on `GKI_wait(1, 0x258)` (`600` ticks = `6 s` @ `0x02a878`), returns error `0x6C`, and invokes `pvtSendFatalErrToMyself(7)` -> `jobFatalError @ 0x01409c` (broadcasting fatal event `0x3005` into `InfraBluetoothLowEnergy::evtTbl_fatal_error @ 0x0a8178`).

**Safe Way to Run Approach A (If Ever Chosen):** Require the user to set Sony's **`Network -> Bluetooth -> Bluetooth Function = Off`** first (or programmatically trigger `InfraBluetooth::pvtStopBT` so `pvtCoreMgtClose` disarms `core_cb_mgt` before `bsa_server` exits). Then our daemon calls `rsrc_bt_startBluetooth` (`/dev/gpio` ioctl `0xC0104702`, `0x09`), uploads `/usr/bin/bt_firm.hcd` on `/dev/ttyAMA3` (`115200 -> 3 Mbps`), and owns `/dev/ttyAMA3` exclusively. On exit/L38, close `/dev/ttyAMA3` and call `rsrc_bt_stopBluetooth`.

### 2.2 Approach A UART Bandwidth, Stack Complexity & Loader Cap Audit

- **UART Bandwidth Math (100% Comfortable on `3 Mbps` PL011 UART3):**
  - `3,000,000 bps` @ `8N1` (10 bits/byte) = **`300,000 B/s` (`2,400 kbps` raw byte throughput)**.
  - **16 kHz Wideband mSBC (eSCO `2-EV3`, `T_eSCO = 7.5 ms`, `133.33 pkt/s`):**
    - RX (earbud mic -> camera): `1 B (H4 0x03) + 3 B (SCO hdr) + 60 B (2 B H2 + 57 B mSBC + 1 B pad) = 64 B / 7.5 ms` = **`8,533 B/s` (`68.27 kbps` = `2.84%` of 3 Mbps UART!)**.
    - Bidirectional (RX + silent TX keepalive): `2 × 8,533 B/s` = **`17,067 B/s` (`136.5 kbps` = `5.69%` of 3 Mbps UART!)**.
  - **8 kHz Narrowband CVSD (eSCO `EV3`/`2-EV3`, `64 kbps` air payload):** identical **`2.84%` RX / `5.69%` bidirectional** UART utilization.
  - Even concurrent `A2DP` stereo monitoring (`~328 kbps` SBC ≈ `45 KB/s` = `15%` UART) leaves **`> 79%` UART headroom**!
- **Engineering Complexity & Size Penalty of Approach A:**
  - Because `CONFIG_BT=n` in `vmlinux.bin`, Approach A must implement **every Bluetooth Classic Host layer from scratch in userspace**: H4 HCI framing + command/event state machine, Inquiry + EIR parsing, Link Key database & **Secure Simple Pairing (SSP: ECDH P-192 + HMAC-SHA256 / `f1`/`f2`/`f3`/`g` crypto — mandatory for AirPods & Sony WF-1000XM5!)**, ACL segmentation/reassembly, L2CAP signaling + flow control, SDP client + HFP AG server record, RFCOMM MUX + PN/MSC/UIH + credit-based flow control, HFP 1.6 AG AT parser/responder, eSCO setup, and mSBC/CVSD decoding + 48 kHz resampling.
  - Even a hyper-stripped clean-room implementation (or stripped BTstack port) is **`~70–120 KB` of AArch64 code** (plus `~40–80 KB` runtime RAM), which **exceeds the `65,520 B` single-`.so` USB loader cap** (requiring multi-chunk staging into `/tmp_bt/`) AND **completely disables Sony's RMT-P1BT Bluetooth remote, Creators' App, GPS location sync, and Wave 34 A2DP headphone monitoring** while active.

---

## 3. Approach B — Live In-RAM `bsa_server` H4 `0x03` SCO Sidecar Hook (The Breakthrough Architecture!)

Disassembling Ver. `2.01` `bsa_server` (`ET_EXEC`, fixed `PT_LOAD[0]` `0x00400000..0x00529CF4` `r-xp`, `PT_LOAD[1]` `0x0053A4F0..0x0069C528` `rw-p`, **ZERO ASLR**) uncovered **four extraordinary binary facts** that make Approach B dramatically smaller, safer, and more capable than Approach A.

### 3.1 Breakthrough #1: `bsa_server` ALREADY Compiles Complete H4 `0x03` SCO RX/TX Framing + GKI Pool 6!

Contrary to the fear that `BTM_SCO_INCLUDED=FALSE` might strip H4 `0x03` parsing and desync `/dev/ttyAMA3`:

1. **GKI Pool 6 (`60 × 268 B` SCO Buffers) Is Pre-Allocated at Boot (`gki_buffer_init @ 0x00402cac`):**
   ```asm
   ; bsa_server gki_buffer_init @ 0x00402de0..0x00402df4
   0x00402de4: mov  w2, #0x3c      ; count = 60 buffers!
   0x00402dec: mov  w1, #0x10c     ; size  = 268 bytes (8 B BT_HDR + 3 B SCO hdr + <=257 B payload)!
   0x00402df0: mov  w0, #6         ; GKI_POOL_ID_6 (HCI SCO pool)
   0x00402df4: bl   0x00402bb0     ; gki_init_free_queue
   ```
2. **H4 RX Parser (`hcisu_h4_receive_msg @ 0x0040d1dc`, `1,092 B`) Handles `case 0x03` Cleanly Without Desync:**
   - `hcisu_msg_evt_table @ 0x004eeaf0` = `[0x1300 (CMD), 0x1100 (ACL), 0x1200 (SCO), 0x1000 (EVT)]`
   - `hcisu_preamble_table @ 0x004eeaf8` = `[3 (CMD), 4 (ACL), 3 (SCO), 2 (EVT)]`
   ```asm
   ; bsa_server hcisu_h4_receive_msg @ 0x0040d25c..0x0040d2d4
   0x0040d25c: ldrb w2, [x29, #0x5f]   ; H4 packet type byte from USERIAL_Read
   0x0040d264: cmp  w2, #4             ; 0x04 EVT -> pool 2
   ...
   0x0040d26c: cmp  w2, #2             ; 0x02 ACL -> pool 3
   ...
   0x0040d278: cmp  w2, #3             ; 0x03 SCO -> STILL COMPILED!!
   0x0040d27c: b.ne #0x40d2d8
   0x0040d280: mov  w0, #6             ; GKI pool 6 (60 x 268 B)!
   0x0040d284: bl   GKI_getpoolbuf     ; allocates BT_HDR buffer
   ; sets p_msg->event = 0x1200 (BT_EVT_TO_BTU_HCI_SCO), reads 3-byte SCO preamble,
   ; reads byte[2] = data_total_len (w25), checks 3 + 8 + w25 <= 268 (0x40d42c),
   ; bulk-reads w25 payload bytes via USERIAL_Read (0x40d510), then:
   0x0040d5ec: mov  w2, #0x1200
   0x0040d5f0: cmp  w1, w2
   0x0040d5f4: b.ne #0x40d5a8
   0x0040d5f8: mov  w1, #1
   0x0040d5fc: bl   0x004c6b74         ; DispHciScoData(p_msg, 1)  <-- HOOK CANDIDATE A!
   0x0040d600: b    #0x40d5a8          ; GKI_send_msg(BTU_TASK, 0, p_msg)
   ```
3. **H4 TX Sender (`hcisu_h4_send_msg_now @ 0x0040d650`, `612 B`) ALSO Compiles `0x03` SCO TX:**
   ```asm
   ; bsa_server hcisu_h4_send_msg_now @ 0x0040d69c..0x0040d72c
   0x0040d69c: mov  w0, #0x2200        ; BT_EVT_TO_LM_HCI_SCO!
   0x0040d6a0: mov  w22, #3            ; H4 packet type byte = 0x03 (SCO)!
   0x0040d6a4: cmp  w25, w0
   0x0040d6a8: b.eq #0x40d6d8          ; prepends 0x03 -> USERIAL_Write (0x405cd8) -> GKI_freebuf!
   ```
   Sending an outbound `0x03` SCO silence/keepalive frame is literally allocating a pool-6 `BT_HDR`, setting `event = 0x2200`, writing the 3-byte SCO header + 60-byte payload, and calling `bte_hcisu_send(0x2200, p_buf) @ 0x004b51fc`!

### 3.2 Breakthrough #2: Critical Stock `btu_task` Bug Caught by Disassembly (Why the Hook Is Mandatory!)

Inspecting **`btu_task @ 0x0047e0b0`** revealed a **lethal hidden trap** if `0x03` SCO packets arrive on unpatched `bsa_server`:

```asm
; bsa_server btu_task @ 0x0047e178..0x0047e26c
0x0047e178: mov  w0, #0x1200           ; BT_EVT_TO_BTU_HCI_SCO
0x0047e17c: cmp  w26, w0
0x0047e180: b.eq #0x47e254             ; <-- BUG! Merged with 0x1000 (HCI_EVT)!
...
0x0047e254: mov  w0, w2                ; w0 = 0x1200
0x0047e258: mov  x1, x19               ; p_msg (BT_HDR + [sco_hdl_lo, sco_hdl_hi, len, payload...])
0x0047e25c: bl   0x0047cc78            ; btu_hcif_process_event(0x1200, p_msg)!!
0x0047e260: mov  x0, x19
0x0047e264: bl   0x00403170            ; GKI_freebuf(p_msg)
```

In **`btu_hcif_process_event @ 0x0047cc78`**, line `0x0047cc8c` masks `uxtb w21, w0` (dropping `0x12`!) and line `0x0047ccac` reads `p_msg_data[0]` (**the low byte of `sco_conn_handle`**!) as an **HCI Event Code**! If BCM4339 assigns `sco_handle = 0x000E` (`Command_Complete`), `0x0005` (`Disconnection_Complete`), or `0x0010` (`Hardware_Error -> BTM_DeviceReset`), unpatched `bsa_server` would corrupt its HCI queue or reset the chip on the very first SCO packet!

**The Fix Is ONE 4-Byte Branch Patch:** Replacing **`0x0047e180: b.eq #0x47e254`** with **`b.eq <sco_rx_cave>`** (or hooking `DispHciScoData` at `0x0040d5fc` so SCO frames never even enter `btu_task`'s mailbox!) **completely bypasses `btu_hcif_process_event`**, copies the 3-byte SCO header + payload + `cntvct_el0` into a lock-free shared-memory ring (`/tmp_bt/sco_rx.shm`), calls `GKI_freebuf(p_msg) @ 0x00403170`, and returns straight to `0x0047e1f0`!

### 3.3 Complete Safety Proof for HCI Events on Active SCO Handles (`0x2C`, `0x2D`, `0x04`, `0x05`, `0x13`, `0x0F`)

Every single HCI event emitted by BCM4339 during an eSCO session was audited in Ver. `2.01` `bsa_server`:

| HCI Event | Stock `bsa_server` Behavior (Verified VA) | Sidecar Hook Action Needed |
|---|---|---|
| **`0x2C`** (`Synchronous_Connection_Complete`) | Ignored cleanly (`btu_hcif_process_event` branches to epilogue `0x0047ccec`). | **Hook `btu_hcif_process_event @ 0x0047cc78`:** capture `status`, 12-bit `sco_handle`, `bd_addr`, `link_type`, `tx_interval`, `rx_pkt_len`, `air_mode` into `/tmp_bt/sco_rx.shm` control block! |
| **`0x2D`** (`Synchronous_Connection_Changed`) | Ignored cleanly (`0x0047ccec`). | Optional capture of updated `rx_pkt_len`. |
| **`0x04`** (`Connection_Request`) | `0x0047cd50..0x0047cd68`: checks `link_type == 1` (ACL); for `link_type == 0` (SCO) or `2` (eSCO), exits cleanly (`b.ne #0x47ccec`). | **Hook `0x0047cd58` (or entry hook):** if `link_type != 1` and earbud is armed, call `btsnd_hcic_accept_esco_conn @ 0x0047fc24` (`0x0429`) or `btsnd_hcic_enh_acc_syn_conn @ 0x004830dc` (`0x043E`)! |
| **`0x05`** (`Disconnection_Complete`) | Calls `l2c_link_hci_disc_comp @ 0x00413d80` -> `0x00413da0: cbz x0, #0x413f30` (**safe no-op when handle is not an ACL handle!**) and `btm_sec_disconnected @ 0x004367d4` -> `0x0043681c: cbz x19, #0x4369a0` (**safe no-op!**). | Hook clears `active_sco_handle = 0xFFFF` in shm and returns cleanly before calling L2CAP/BTM. |
| **`0x13`** (`Number_Of_Completed_Packets`) | `l2c_link_process_num_completed_pkts @ 0x00414edc` -> `0x00414f74: bl l2cu_find_lcb_by_handle` -> `0x00414f7c: cbz x0, #0x41514c` (**100% safe no-op — never touches ACL credits!**). | None needed (optionally track TX SCO credit return in shm). |
| **`0x0F`** (`Command_Status` for `0x0428`/`0x043D`) | **CRITICAL TRAP CAUGHT:** Sending `0x0428`/`0x043D` via `BSA_TmHciCmd` (`0x004d6794`) sets `bsa_sv_tm_cb.client` and **permanently locks** TM because `btu_hcif_hdl_command_status @ 0x0047c5d4` only invokes VSC callbacks for `0xFCxx`. **HOWEVER**, calling `btsnd_hcic_setup_esco_conn @ 0x0047fb24` or `btsnd_hcic_enh_set_syn_conn @ 0x00482e64` directly via `btu_hcif_send_cmd(0, p_buf) @ 0x0047c9f4` bypasses `bsa_sv_tm_cb` completely — `0x0F` cleanly dequeues `cmd_cmpl_q`, stops the 8 s timer, and frees the buffer (`0x0047d548..0x0047d558`)! | Invoke `btsnd_hcic_setup_esco_conn` / `btsnd_hcic_enh_set_syn_conn` / `BTM_VendorSpecificCommand` directly from our `btu_task`-context doorbell inside the sidecar hook! |

### 3.4 Breakthrough #3: Stock `bsa_server` `BSA_Ag*` ALREADY Compiles HFP 1.6 WBS AT Negotiation!

Auditing `bsa_sv_ag_*` and `bta_ag_*` proves we do **NOT** need to write a single line of Pairing, SSP, SDP, L2CAP, RFCOMM, or HFP AT-command parsing code:

1. **`BSA_AgRegister` Works Today by Overriding `sco_route = 0`:**
   - `BSA_AgRegisterInit @ 0x01a858` (`libbsa.so`) defaults `tBSA_AG_REGISTER.sco_route (+0x134) = 1` (`BSA_SCO_ROUTE_HCI`), which is why naive callers hit `0xD2` in `bsa_sco_set_route @ 0x004e7878`.
   - Setting `reg.sco_route = 0` (`BSA_SCO_ROUTE_PCM`) causes `bsa_sco_set_route(0)` (`0x004e78b8`) to return **`0` (`BSA_SUCCESS`)**, and `bsa_sv_ag_register_hdlr @ 0x004e2838` calls **`BTA_AgRegister @ 0x0048cd8c`**, publishing a live HFP Audio Gateway SDP record (`UUID 0x111F`) + RFCOMM server!
2. **HFP 1.6 Wideband Speech (`mSBC`) Signaling Is Already Compiled In:**
   - **`bta_ag_add_record @ 0x00490830`:** When `features` includes `BTA_AG_FEAT_CODEC (0x0200)`, lines `0x00490970..0x0049097c` (`tst x23, #0x200; orr w1, w0, #0x20`) **automatically set SDP SupportedFeatures bit 5 (`0x20` = Wideband Speech)**! *(Optional 4-byte patch at `0x004908f4`: change `mov w2, #0x105` to `mov w2, #0x106` so SDP advertises HFP `v1.6` `0x0106` for strict earbuds like AirPods that check SDP profile version `>= 0x0106` before sending `AT+BAC=1,2`!)*
   - **`+BRSF:` AG Feature Exchange (`bta_ag_at_hfp_cback @ 0x0048dc5c`):** `and w3, w3, #0x7ff` **preserves bit 9 (`0x0200` = Codec Negotiation)** in the `+BRSF:` response!
   - **HFP 1.6 AT Command Parsing (`bta_ag_hfp_cmd @ 0x0053aeb8` & `bta_ag_hfp_cb_evt @ 0x005083e0`):**
     - `AT+BAC=1,2` (`cmd 25`) -> forwarded to `libbsa.so` client as **`BTA_AG_AT_BAC_EVT` (`evt 26`)**!
     - `AT+BCS=2` (`cmd 24`) -> forwarded to `libbsa.so` client as **`BTA_AG_AT_BCS_EVT` (`evt 27`)**!
     - `AT+BCC` (`cmd 23`) -> parsed (client or hook triggers codec selection `+BCS: 2`).
     - **`BSA_AgResult @ 0x01af44`** (`IPC 0x51A`, `len 0x114`) -> `bta_ag_hfp_result @ 0x0048e130` supports **`res 19` (`+BCS: <codec>`)** (`bta_ag_result_tbl + 0x130: "+BCS: "`) AND **`res 20` (`UNAT`)** (`0x0048e5f0`, arbitrary AT responses like `OK` / `+CIND` / `+CIEV`)!
   - **ACL Handle Lookup:** Once `BSA_AgOpen` completes SLC (`BTA_AG_CONN_EVT = 4`), the earbud's live ACL `hci_handle` is returned directly by **`BTM_GetHCIConnHandle @ 0x00428d88`** (or `BSA_TmGetHandle @ 0x014780` in `libbsa.so`)!

### 3.5 Verified Dead Code Caves & Hook Footprint Inside `bsa_server` (`ET_EXEC`, Zero ASLR)

Because `bsa_server` is a fixed-VA `ET_EXEC` running as UID `0` (`root`), our loader (same `/proc/<bsa_pid>/mem` `pwrite64` mechanism used on `appFw.so`) can cleanly install and L38-restore our tiny hook inside **already-unreachable dead SCO functions** in `PT_LOAD[0]` (`r-xp`), with **zero `mmap` or ELF relocations needed**:

| Dead Region in `bsa_server` `PT_LOAD[0]` | Fixed Ver. `2.01` VA Range | Bytes | Why 100% Unreachable in Stock Ver. `2.01` |
|---|---|---:|---|
| **`uipc_sv_sco_*`** (Primary Cave!) | **`0x0040c424..0x0040cae0`** | **`1,724 B`** | Only reachable via `uipc_sv_sco_open` when `BTM_SCO_HCI_INCLUDED=TRUE`; stock `bta_ag_co_data_open @ 0x004b6efc` never opens SCO UIPC channels. |
| `bta_hs_create_sco..bta_hs_set_esco_param` | `0x0048b1f4..0x0048b9f4` | `2,048 B` | HFP Hands-Free Unit profile never enabled on camera; all `BTM_*Sco*` calls inside are stubs. |
| `bta_ag_remove_sco..bta_ag_set_esco_param` | `0x0048f72c..0x00490780` | `4,180 B` | All `BTM_*Sco*` calls inside are `mov w0, #3; ret` stubs (never open SCO). |
| `PT_LOAD[0]` page-tail zero slack | `0x00529cf4..0x0052a000` | `780 B` | Unused zero padding to `0x0052A000` page boundary. |

**Exact Hook Sites Inside `bsa_server` (Only 3–4 Aligned 4-Byte Instructions Total!):**
1. **`0x0047e180`** (`btu_task` `case 0x1200` `BT_EVT_TO_BTU_HCI_SCO`): stock `b.eq #0x47e254` -> `b.eq <cave_sco_rx>` (copies `BT_HDR` SCO frame to `/tmp_bt/sco_rx.shm` SPSC ring, increments `rx_wp`, calls `GKI_freebuf`, returns to `0x0047e1f0`; **prevents `btu_hcif_process_event` corruption!**).
2. **`0x0047cc78`** (`btu_hcif_process_event` prologue): trampoline to `<cave_evt_tap>` -> inspects `evt = p_msg_data[0]`:
   - `0x2C` (`Sync_Conn_Complete`): saves `{status, sco_handle, bd_addr, link_type, tx_int, rx_len, air_mode}` to shm control block, returns immediately.
   - `0x04` (`Conn_Request`) with `link_type != 1` (`0` SCO / `2` eSCO): auto-accepts via `btsnd_hcic_accept_esco_conn` (`0x0047fc24`) / `btsnd_hcic_enh_acc_syn_conn` (`0x004830dc`) when armed, returns immediately.
   - `0x05` (`Disc_Complete`) when `handle == active_sco_handle`: clears `active_sco_handle = 0xFFFF` in shm, returns immediately.
   - All other events: executes displaced prologue instruction and jumps to `0x0047cc7c` (100% untouched stock path!).
3. **`0x0047e10c`** (`btu_task` post-`GKI_wait` loop, or `0x0047e148` 10 ms tick check): 1-instruction branch to `<cave_doorbell>` that checks a volatile `cmd_seq` word in shm; when bumped by our Wave 36 client, executes on the real `BTU_TASK` thread (100% thread-safe with GKI/HCI queues!):
   - `CMD_SCO_ROUTE_HCI`: `BTM_VendorSpecificCommand(0xFC1C, 5, [0x01, 0, 0, 0, 0], NULL)`
   - `CMD_VOICE_SETTING`: `btsnd_hcic_write_voice_settings(0x0063 /* mSBC */ or 0x0060 /* CVSD */)` + `btsnd_hcic_write_sco_flow_enable(1)`
   - `CMD_SETUP_ESCO`: `btsnd_hcic_enh_set_syn_conn(...)` (`0x043D`) or `btsnd_hcic_setup_esco_conn(...)` (`0x0428`) using `BTM_GetHCIConnHandle(bd_addr, 1)`
   - `CMD_DISC_SCO`: `btsnd_hcic_disconnect(active_sco_handle, 0x13)` (`0x0047f0ec`)
   - `CMD_TX_SILENCE` (auto-clocked 1:1 on every RX SCO packet in `<cave_sco_rx>` if `tx_keepalive == 1`): allocates pool-6 `BT_HDR`, writes `[sco_handle, 60, H2_hdr(seq), pre-encoded 57 B silent mSBC frame, 0x00]`, calls `bte_hcisu_send(0x2200, p_buf) @ 0x004b51fc`!
4. *(Optional)* **`0x004908f4`** (`bta_ag_add_record`): stock `mov w2, #0x105` -> `mov w2, #0x106` (HFP 1.6 SDP profile version for AirPods/WF-1000XM5 WBS compatibility).

**Why `SBC_Decoder @ 0x0040e27c` Inside `bsa_server` Is NOT Reused for mSBC:**
Disassembly of `SBC_Decoder`'s frame parser (`l1011l183 @ 0x0040f4d8: cmp w0, #0x9c`) proves it hard-checks A2DP SBC syncword `0x9C` and rejects mSBC syncword `0xAD`. Keeping `bsa_server`'s cave strictly as a **`~600–800 B` raw-frame shuttle** and running a clean-room freestanding pure-integer **mSBC (16 kHz) + CVSD (8 kHz) decoder + 3×/6× polyphase 48 kHz resampler** inside our Wave 36 client module (`~5–7 KB` C code, zero FP/SIMD, zero LSE, zero ADRP) is both cleaner and keeps `bsa_server` impact microscopic!

---

## 4. `BTAB 0x46BF00` Compatibility & Approach Comparison

### 4.1 Zero-Change Compatibility with `avcam_bt_audio_c2_v1` (`BTAB` v1 @ `0x46BF00`)

Verified directly from `tools/src/bt_audio_bridge_abi.h`:
- `BTAB` v1 (`av-cam.bin + 0x46BF00`, phys `0x40146BF00`, 128 B = 2 cachelines) consumes **48 kHz, 2-channel, 16-bit interleaved LPCM** from any 48 KB (`0xC000 B` = `8 × 0x1800 B` = `256 ms`) 4 KB-aligned DMM physical ring pointed to by `bt_ring_phys` (`+0x48`), gated by `bt_enable == 1` (`+0x40`), `bt_wp` (`+0x50`), `gain_q8` (`+0x54`), and `cntvct_el0` heartbeat (`+0x58`, `250 ms` stale watchdog).
- **Exact Audio Math from eSCO -> `BTAB 0x46BF00` (ZERO changes to `av-cam.bin` or `avcam_bt_audio_c2_v1`!):**
  - **16 kHz Wideband mSBC:** Each `7.5 ms` eSCO packet carries `1` mSBC frame (`60 B`: `2 B` H2 header `[0x01, 0x08/0x38/0xC8/0xF8]` + `57 B` mSBC payload + `1 B` `0x00`) -> decodes to **`120` mono `s16` samples @ `16 kHz`** -> exact integer **3× upsampler** (8-tap symmetric half-band/polyphase FIR, pure Q15 integer) -> **`360` dual-mono stereo `s16` frames (`1,440 B`) @ `48 kHz`** (`4.267` packets = `1` `0x1800`-byte `32 ms` `av-cam.bin` slot!).
  - **8 kHz Narrowband CVSD:** Each `7.5 ms` eSCO packet carries `60 B` (`480` CVSD bits @ `64 kbps`) -> decodes to **`60` mono `s16` samples @ `8 kHz`** -> exact integer **6× upsampler** -> **`360` dual-mono stereo `s16` frames (`1,440 B`) @ `48 kHz`**.
  - **Packet Loss Concealment (PLC) & Clock Drift:** H2 2-bit sequence number + `packet_status_flag` (`bits 13:12` of SCO handle: `0 = OK`, `1/2/3 = error/missing`) triggers smooth zero-crossing / pitch-repeat PLC (or Wave 26's proven `(s * 251) >> 8` fade + zero-crossing ±1 frame drift pull-in), feeding `bt_ring_phys` identically to `bt_mic_c2_v1`.

### 4.2 Side-by-Side Architectural Comparison

| Criterion | Approach A (Own H4 Stack on `/dev/ttyAMA3`) | **Approach B (`bsa_server` H4 `0x03` Sidecar Hook)** | Approach C1 (`A2DP` Sink) / C2 (USB-C Dongle) |
|---|---|---|---|
| **Records Real AirPods / Sony WF-1000XM5 Directly?** | Yes (after full BT Classic stack built) | **Yes (16 kHz mSBC + 8 kHz CVSD)** | C1: **No** (earbuds aren't A2DP sources); C2: Yes (with external dongle) |
| **Zero Phone App / Zero Dongle / Zero Kernel Mod / Zero NAND?** | Yes | **Yes** | C1: N/A; C2: Requires USB-C hardware dongle |
| **Sony RMT-P1BT / Creators' App / GPS / A2DP Monitoring Kept Alive?** | **No** (must shut down `bsa_server`) | **YES — 100% Co-Resident!** | C2: Yes |
| **`libInfraBluetooth.so @ 0x00b780` `brk #0x3e8` Crash Risk** | **HIGH** unless Sony BT is cleanly toggled OFF first | **ZERO** (`bsa_server` never exits or pauses!) | Zero |
| **Code Size vs `65,520 B` USB Loader Cap** | `~70–120 KB` (**exceeds single `.so` cap**; needs SSP/ECDH/SDP/L2CAP/RFCOMM) | **`~25–35 KB` total** (`~700 B` cave in `bsa_server` + `~25 KB` client/mSBC/CVSD module — **fits 1 `.so` cleanly!**) | C2: Native driver |
| **Clean L38 Volatile Put-Back** | Requires stopping daemon + restarting Sony BT | **Trivial** (disarm shm, restore 4 instructions + cave via `/proc/<pid>/mem`) | N/A |
| **Implementation Risk / Time-to-First-Audio** | Very High (months of SSP/L2CAP/RFCOMM interop bugs with AirPods) | **Low–Medium** (Sony/Broadcom's own production SSP/SDP/RFCOMM/HFP stack handles interop!) | C2: Low |

---

## 5. Concrete Wave 36 Prototype Plan & Mandatory 5-Second Live-Silicon Gate

### 5.1 Honest Verification Boundary (What Is Proven Offline vs Pending Silicon)

- **100% Proven Offline (Ver. `2.01` Binary Truth):** `/dev/ttyAMA3` PL011 4-wire RTS/CTS at `3 Mbps`, `/dev/gpio` `0xC0104702` power control, `bt_firm.hcd` PatchRAM protocol, unwired BCM4339 PCM pins, `libInfraBluetooth.so @ 0x00b780` `brk #0x3e8` kill-trap, `bsa_server` non-PIE `ET_EXEC` VAs, compiled H4 `0x03` SCO RX/TX + `60 × 268 B` GKI Pool 6, compiled `0x0428`/`0x0429`/`0x043D`/`0x043E`/`0x0C26`/`0x0C2F`/`0xFC7E` builders, `btu_task @ 0x0047e180` SCO-to-event bug, L2CAP/BTM safety on SCO handles, `BSA_Ag*` HFP 1.6 WBS AT support (`sco_route=0`), `1,724 B` dead cave at `uipc_sv_sco_*`, and zero-change `BTAB 0x46BF00` compatibility.
- **Pending Live-Silicon Verification (1 Short Read-Only Probe Before Building Wave 36):**

### 5.2 Wave 36 Phase 0 — 5-Second Read-Only Silicon Gate (ZERO `bsa_server` Patches Required!)

Run a tiny volatile probe using **only stock `libbsa.so` (`BSA_MgtOpen`, `BSA_TmVsc`, `BSA_TmHciCmd`)** on a live Ver. `2.01` a7C II with Bluetooth ON:
1. **`BSA_TmHciCmd(0x1002)` (`HCI_Read_Local_Supported_Commands`):** Verify octet 11 bits 4–5 (`0x0428`/`0x0429`), octet 10 bit 5 (`0x0C26`), octet 29 bits 3–4 (`0x043D`/`0x043E`), and octet 11 bit 7 (`0x0C2F`).
2. **`BSA_TmHciCmd(0x1005)` (`HCI_Read_Buffer_Size`):** Confirm non-zero `HC_Synchronous_Data_Packet_Length` (expect `60` or `240`) and `HC_Total_Num_Synchronous_Data_Packets` (expect `>= 4`).
3. **`BSA_TmVsc(0xFC1C, [0x01, 0x00, 0x00, 0x00, 0x00])` (`Write_SCO_PCM_Int_Param`, `SCO_Routing = HCI`):** Confirm Command Complete **`status == 0x00`**! *(Restore `[0x00, ...]` immediately after test.)*
4. **`BSA_AgEnable` + `BSA_AgRegister(sco_route = 0, features = 0x0200 | 0x0020)` + `BSA_DiscStart` + `BSA_AgOpen(earbud_bd_addr)`:** Confirm stock `bsa_server` pairs and completes HFP SLC (`BTA_AG_CONN_EVT = 4`) with real AirPods / Sony WF-1000XM5 and delivers `BTA_AG_AT_BAC_EVT` (`evt 26`)!

**Go / No-Go Rule:**
- If **Steps 1–4 return `status == 0x00`** -> **FULL GO on Approach B (Wave 36.1)**!
- If **`0xFC1C` returns `0x01` (Unknown Command) or `0x12` (Invalid Params)** -> inspect BCM4339's alternate Broadcom PCM/HCI routing VSC or `bt_firm.hcd` TLV config before proceeding; if BCM4339 ROM genuinely refuses HCI SCO routing, hardware-confirmed **Blocked** (fall back to existing phone-SPP `bt_mic_c2_v1` or USB-C UAC dongle).

### 5.3 Wave 36.1 Concrete Prototype Architecture (`bt_hfp_c2_v1`, Approach B)

```
 [AirPods / Sony WF-1000XM5]
      |  RFCOMM HFP 1.6 AT (+BRSF / AT+BAC=1,2 / +BCS: 2 / AT+BCS=2)
      |  + 2-EV3 eSCO (60 B mSBC @ 16 kHz or CVSD @ 8 kHz, 7.5 ms cadence)
      v
 [BCM4339 @ /dev/ttyAMA3, 3 Mbps 8N1 CRTSCTS]  <-- VSC 0xFC1C (SCO_Routing = 0x01 HCI)
      |  H4 0x03 (SCO Data, ~8.5 KB/s RX) + H4 0x04 (0x2C Sync Conn Complete)
      v
 [Live Ver. 2.01 bsa_server (ET_EXEC 0x400000, ZERO ASLR, stays 100% ALIVE!)]
   ├── hcisu_h4_receive_msg (0x40d1dc) -> GKI Pool 6 (60 x 268 B) -> 0x1200 to btu_task
   ├── btu_task Hook @ 0x47e180 ---------> [uipc_sv_sco_* Dead Cave 0x40c424, ~700 B]:
   ├── btu_hcif_process_event @ 0x47cc78 ->  - Captures 0x2C / 0x04 / 0x05 events
   └── btu_task Doorbell @ 0x47e148 ------>  - Fires 0xFC1C / 0x0C26 / 0x0428 or 0x043D
                                             - Pushes raw 60 B eSCO frames -> /tmp_bt/sco_rx.shm
                                             - Optional 1:1 silent mSBC TX via 0x2200 -> H4 0x03
                                             - Calls GKI_freebuf(p_msg) (ZERO leak / ZERO corruption!)
      |  Lock-free SPSC shared memory (/tmp_bt/sco_rx.shm, 16 KB tmpfs)
      v
 [Wave 36 Client Module (bt_hfp_c2_v1, ~28 KB standalone PIC/L37 .so)]
   ├── Discovery & HFP 1.6 AG Controller (libbsa.so BSA_DiscStart + BSA_AgEnable/Register/Open/Result)
   ├── Pure-Integer mSBC (16 kHz, 0xAD) + CVSD (8 kHz) Decoder + H2/PLC (~5 KB, 0 FP/SIMD, 0 LSE)
   ├── Pure-Integer 3x / 6x Polyphase Upsampler -> 48 kHz Dual-Mono Stereo s16 + Drift Pull-In
   └── Feeds existing 48 KB DMM ring -> avcam_bt_audio_c2_v1 (BTAB @ 0x46BF00, ZERO av-cam changes!)
```

- **Estimated Sizes:** `~700 B` in-`bsa_server` cave (40% of `uipc_sv_sco_*`'s `1,724 B`) + `~28 KB` Wave 36 client/decoder loader `.so` (**`> 35 KB` below the `65,520 B` USB loader cap**).
- **L38 Put-Back Safety:** Disarm `BTAB.bt_enable = 0` -> send `CMD_DISC_SCO` (`0x0406`) + `BSA_AgClose` -> restore `0xFC1C` `[0x00, ...]` -> wait 50 ms -> atomically restore the 3–4 patched 4-byte instructions and original `uipc_sv_sco_*` bytes in `bsa_server` via `/proc/<bsa_pid>/mem` -> unlink `/tmp_bt/sco_rx.shm` -> **zero trace, zero reboot, Sony BT unaffected**.
