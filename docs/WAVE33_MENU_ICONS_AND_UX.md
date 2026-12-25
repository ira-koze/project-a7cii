# Wave 33 — Custom Menu Icons & Daily UX Craft (`menu_icons_ux_c2_v1`)

**Target:** Sony ILCE-7CM2 (a7C II, Firmware Ver. `2.01`, AArch64 Cortex-A53)  
**Architecture:** Standalone Volatile RAM-Only Level 36/37/38 (`appFw.so`) — `0` NAND writes, `0` NVRAM writes, `0` paid Sony license touches, `0` ADRP, `0` ARMv8.1 LSE, `0` FP/SIMD registers, `<= 65,520 B` (`DT_SONAME=libJit.so`), plain `"Off"` Row 0 label.

---

## 1. Disassembly-Proven Ver. `2.01` Menu Icon Pipeline (`appFw.so` + `libObj.so` + `/share/app/*.uxc`)

### 1.1 Menu Group List View & Central Icon Resolver
- **Menu Group List View (`appFw.so 0x0180DCAC..0x0180DD68`):** Populates 20-entry row arrays on the list controller (`x24 + 0x208 = title_ids[20]`, `x24 + 0x258 = icon_ids[20]`, `x24 + 0x2A8 = val_struct[20]` with stride `0x2D4`) and assigns `[row_widget + 0x30]` (title), `[row_widget + 0x34]` (icon ID), and `[row_widget + 0x38]` (value widget).
- **Central Icon Getter (`appFw.so 0x01B638FC` — `MenuDataMgr::getItemIconId(this=x0, didx=w1)`):**
  - Vtable slots: `appFw+0x0597D698` and `appFw+0x0597E248`.
  - Thin wrapper `appFw+0x01B6AFE4` fans out to **62 UI call sites** across Main Menu, My Menu, Fn, and Submenu headers.
  - Stock prologue (`0x01B638FC`): `stp x29, x30, [sp, #-0x30]!` (`0xA9BD7BFD`), continuing at `0x01B63900`.
- **Why Hooking `0x01B638FC` Beats Mutating Other Leaves' `+0x60`:**
  - 29 of 34 existing Cinema Lab leaves carry read-only `kind=0` guards overlapping `leaf + 0x60` in their `expected_pb_*.h` headers; mutating `leaf + 0x60` directly would trigger cross-step guard clashes.
  - Intercepting `0x01B638FC` via our ASLR-safe RX cave trampoline (`tramp_get_item_icon @ 0x01655C08`) supplies verified `70x60` (`flg=0xC0000000`) authentic Sony UXC icons to **all 43 Cinema Lab items** (Container `0x008` + 16 G01 + 18 G02 + 8 Wave 33 G03, incl. `0x02A3` Bad-Pixel DDX) with **zero writes to any sibling leaf**, instant ON/OFF toggling, and 100% clean Level 38 put-back.
- **UXC Image Catalog (`image_00/01/02_32_IPSX.uxc`):** 10,313 verified assets (`rid = icon_id + 0x18000000`, 20-byte directory entries `<IIHHII>`). Build-time proof asserts all 43/43 curated Cinema Lab icon IDs exist in Ver. `2.01` UXC catalogs at exact `70x60, flg=0xC0000000`.
- **Dynamic `libObj.so` Resource Table (`0x00124314`):** `0x0012459C` (`type=7` `makeText`), `0x001243EC` (`type=3`, 48 B dynamic image buffer via `DecodeImageData::setBuffer @ 0x00119324`), `0x00124494` (`type=0xA`, 12 B sub-image crop), and `ResourceManager::createImage` (`0x00175468`, `0x001754A4`).

---

## 2. Tab 0 `G03 @ 0x051E0180` & Unused `gid` Audit (for `integrator-v33`)

Verified directly against Ver. `2.01` `appFw.so` (`SHA-256 = 2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b`):

| Field | Ver. `2.01` VA | Stock Value | Wave 33 Target | Verification |
|---|---|---:|---:|---|
| `TAB0_HDR_VA` | `0x051DF8C8` | Tab 0 | Tab 0 | Stride `0x2B30`, group stride `0x2E0` -> capacity `14` groups (`G00..G13`) |
| `TAB0_NGROUPS_VA` | `0x051DF8D8` | `1` (`G00`) | `4` (`G00..G03`) | All 6 `TAB0_HDR_VA` readers (`0x1B5A270`, `0x1B5AC80`, `0x1B5AFC4`, `0x1B5B028`, `0x1B5B130`, `0x1B5FC28`) loop dynamically over `ng = *(u32*)(tab+0x10)` with 0 hardcoded `gid` ceiling |
| `TAB0_G03_VA` (`+0x00` `gid`) | `0x051E0180` | `0` | **`66`** | Stock Tabs `0..7` use `{0..62, 64}` (`63=G01`, `65=G02`, **`66` unused**; `67..99` also free) |
| `TAB0_G03_TITLE_VA` (`+0x04`) | `0x051E0184` | `0` | Runtime `0x01xxxxxx` (`libObj::makeText`) | Inside `PT_GNU_RELRO`, `0` `.rela.dyn` entries |
| `TAB0_G03_NITEM_VA` (`+0x08`) | `0x051E0188` | `0` | `<= 18` | Keeps every Tab 0 group strictly `<= 18` items (Sony 20-slot `x24` list cap) |
| `TAB0_G03_ITEMS_VA` (`+0x10`) | `0x051E0190` | All-zero (`0x2E0` B) | Stride 24 B `{u64 didx; u64 leaf_va; u64 cont_va;}` | `0x051E0180..0x051E0460` is 100% all-zero, strictly inside `PT_GNU_RELRO`, `0` `.rela.dyn` |

---

## 3. Ver. `2.01` Daily Ergonomics Disassembly Proofs

### 3.1 350 ms Double-Tap ISO Button -> Toggle Auto-ISO (Volatile RAM, 0 NVRAM)
- **ISO Event IDs (`appFw.so` event table & ISO leaf `didx=0x01AF @ 0x05A112C8`):**
  - `EVENT_FUNC_ISO_SENSITIVITY_ON  = 0x0216003E`
  - `EVENT_FUNC_ISO_SENSITIVITY_OFF = 0x0216003F`
  - ISO quick-popup screen: `sid = 0x00D7` (`scr7036_0012`).
- **Event Dispatcher Hook (`appFw.so 0x01E79E88`):**
  - Stock instruction: `bl #0x01791C38` (`0x97E45F6C`), 12 bytes past `focus_rack_c2_v1`'s `0x01E79E7C` (`0` overlap).
  - Cave trampoline (`tramp_iso_event @ 0x01655CA8`) executes a 4-instruction fast-path check on `*(u32*)(x1 + 8) == 0x0216003E`; all non-ISO events tail-branch directly to `0x01791C38` with zero overhead.
- **Volatile ISO Getter, Full 15-Word PID `0x4029` Preservation & Volatile Model/UI Sync (0 NVRAM, 0 `Backup_write`):**
  - Getter: **`PRM_setting_iso_sensitivity` (PRM `0x063B`, 153 callers): `0x02868ECC -> appFw+0x07E6FE08`** (`0 = AUTO`, `1 = 40 [en9=0]`, `2..38 = ISO 50..204800`, `39..41 = ISO 256000..409600`, `42 [0x2A] = "-"` unset/invalid sentinel rejected cleanly; verified against `appFw+0x04C67038[0..40]` & `string_english_horizontal.uxc`). Meta/shadow `0x02868EE0 -> 0x07E6FE10`, inhibit byte `0x07E6FE24` (`meta + 0x14`).
  - Setter: Mirrors `N5model27sequence_set_iso_speed_rateE` (`0x0310BEA8 -> 0x0344DA24 -> 0x034CD088 -> 0x035428E4 -> 0x0352A640 -> 0x0351D7FC(0=0x00, 1..41=0x07..0x2F)`), reading `in[0] = 0x0352D794()` and ALL 13 live companion PRMs (`in[2] = 0x07EAE468` ISO Auto Min, `in[3] = 0x07EAE540` ISO Auto Max, `in[4..5] = 0x07EAE048/0x07EAE090` Flash Min/Max, `in[6] = 0x07E705F0`, `in[7..8] = 0x07EEBFD8/0x07EEBF58` ISO Auto Min-SS mode/value, `in[9..14] = 0x07E6E478..0x07E74CE0`) so ISO Auto Min/Max/Min-SS are **100% preserved**.
  - On `err == 0`, atomically updates volatile RAM (`0x07E6FE08`, `0x07E6FE10`, optional `.bss` shadow pointer) and invokes Sony's volatile observer notify/flush (`0x02506FF0(0x063B)`, `0x02506218(0x063B)`, `0x024CB494()`, proven **0 calls to `Backup_write`**) so Sony's native ISO HUD and subsequent toggles stay 100% in sync!
  - FSM (`uxer_iso_dtap_step`): `25 ms` bounce reject, `<= 350 ms` double-tap window, `200 ms` post-toggle cooldown, remembers last manual ISO (`2..41`, fallback `5 = ISO 100`), gated strictly to shooting modes `sm in {2, 3}` on LiveView or ISO popup `0xD7`, and suppressed when ISO is inhibited or unset (`0x2A`).

### 3.2 Playback Custom Film-Roll ID Badge
- **Cross-Check with `film_rolls_c2_v1` ABI:** Lock-free discovery via `0x05A22440 + 0xA8` -> magic `'FILM'` (`0x4D4C4946`), `cur_roll @ data + 0x38` (`0 = Stock Sony`, `1 = Fuji/Ricoh 6`, `2 = Kodak/Cine 6`), combined with Ver. `2.01` Creative Look value `0x0286964C -> 0x07E70598` & inhibit `0x07E705B4` (swapped slots `4=VV2, 5=FL, 17=FL2, 18=FL3, 6=IN, 7=SH`).
- **Playback Screen Classifier (`controller_api::get_playback_screen_id`):** Renders a translucent pill with a bespoke `14x12` 35mm film-canister bitmap icon strictly on verified single-frame with-info Playback screens (`54,55,60,61, 65,66,71,72, 76,77,79,80,82,83, 92..97, 100,102,103,105, 109,110,112,113, 129,130,135,136, 837`), automatically suppressing on `noinfo` / error screens and compositing Porter-Duff UNDER Sony's native Playback HUD.

### 3.3 Simultaneous Histogram + 2-Axis Roll/Pitch Level
- **DISP Mode Enums (`0x05825A58` / `0x05825B28`):** `0=ALL_INFO`, `1=NO_INFO`, `2=HISTOGRAM`, `3=LEVEL`, `4=HISTOGRAM_LEVEL`, `5=FOR_VIEWFINDER/MONITOR_OFF`, `6=MONITOR_OFF`; RAM via `0x0286F8B4` (`0x07E76D70` Still Mon, `0x07E76E50` Movie Mon, `0x07E7C508` Still EVF, `0x07E7C528` Movie EVF).
- **Zero-DMA Hardware Telemetry:** IMU roll (`0x0287A570 -> 0x07E82720`), IMU pitch (`0x0287A598 -> 0x07E82758`), and 128-bin HW Luma Histogram (`0x0287D17C -> 0x07E8A3C0`).
- **Coexistence Rules (`uxer_plan_dual_disp`):**
  - `Auto Pair` mode: pairs 2-Axis Level on `DISP=HISTOGRAM(2)` and 128-bin HW Histogram on `DISP=LEVEL(3)`.
  - `Always Both` mode: displays both Histogram + 2-Axis Level on standard LiveView (`ALL_INFO`, `HISTOGRAM`, `LEVEL`, `HISTOGRAM_LEVEL`).
  - Automatically yields the Level if `cinema_vitals_c2_v1` (`0x05AAE590`, `'VITL'`, `mode in {2,3}`) is already drawing its level, yields the Histogram if `scope_osd_c2_v1` (`0x05A196D0`, `'SCOP'`, `state.mode @ +0x18 != 0`) is active, and suppresses cleanly on `DISP=NO_INFO`, `MONITOR_OFF`, clean screens, and Swipe Clean View (`xpan+0x0FE4`).

---

## 4. Exclusive Resource Allocation & `'UXER'` Peer ABI (for `integrator-v33`)

- **Donor Leaf:** `0x05A98018` (`didx=0x0171`, `grp=366`, `sid=0x060D`, `en9=0->1`, `scr20=0x02E1`, `scr24=0x00F0->0x04B7`, `ic60=0x02003AAF->0x02002607`, `in_tab=0`, sole dead parent `cid=0x016E @ 0x05A60218 vis4c=0/vis4e=0`).
- **Native Rows (8):** `0x05A8C078..0x05A8C580` (aliases `1265..1272`, native `grp=366`, `0` RB-tree rebinds, `0` live-leaf leaks).
  - Row `0`: `"Off"` | `1`: `"All UX Pro"` | `2`: `"Cinema Menu Icons"` | `3`: `"Playback Film Badge"` | `4`: `"2x ISO -> Auto-ISO"` | `5`: `"Dual Hist + Level"` | `6`: `"Icons+Badge+Dual"` | `7`: `"All + Always H+L"`.
- **AP RX Cave:** `0x01655C00..0x01655D44` (`324 B <= 512 B` budget in `.rela.dyn` tail; hooks `0x01B638FC` and `0x01E79E88`).
- **UXMB Toast Source ID:** `UX_SRC_UX_ERGO = 40`.
- **Peer OffBitmap Hook ABI (`'UXER'` v1) for `xpan_stills_block.c`:**
  - `PEER_UXER_LEAF_VA = 0x05A98018UL`, `PEER_UXER_MAGIC = 0x52455855u` (`'UXER'`), `PEER_UXER_VERSION = 1u`, `hdr.e_hook @ +0x34` (6-arg `peer_offbmp_render_fn_t`).
  - Discover via `probe_peer_offbmp_hook(0x05A98018UL, 0x52455855u, 1u)`.
  - **Integration Note for `integrator-v33`:** Invoke `uxer_fn` in **both** LiveView (`lv_vis`, NOT gated on `hud_mode != 0`) **and** Playback (`sm == 4 && gfxeng != 0`, adding `uxer_pb_active` to `active` and `force_full_rect` so the Playback Film-Roll ID Badge composites cleanly without requiring any extra RX cave!).
