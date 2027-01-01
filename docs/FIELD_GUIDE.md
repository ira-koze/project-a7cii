[Project a7C II](../README.md) / [Guides](README.md)

# Camera controls and field tips

After a successful [USB session](SETUP.md), open **MENU → Cinema Lab**. The available items depend on which modules you loaded. Every new feature stays off until you turn it on, and removing the battery for 10 seconds restores stock Sony 2.01 behavior. Check the [feature guide](FEATURES.md) for each mode’s testing status.

## Open the Command Deck

From Movie or Stills live view, double-tap **C2 / Trash** within 350 ms. Use the directional pad to pick a tile, press **Center** to cycle it, and press **Menu** to close. Starting a recording or entering playback also closes the deck.

| Movie | Stills |
| --- | --- |
| [![Movie deck with exposure scopes, guides and de-squeeze](site/assets/renders/natv_command_deck_movie.png)](site/assets/renders/natv_command_deck_movie.png) | [![Stills deck with exposure waveform, crop guides and a film profile](site/assets/renders/natv_command_deck_stills.png)](site/assets/renders/natv_command_deck_stills.png) |

Start with **Guides** to check a crop or **Scopes** to check exposure. Guides change only the viewfinder overlay; to change the recorded file, use the recording mode controls below.

## While filming

<details>
<summary><strong>Record Internal Bayer RAW video (.MLV → CinemaDNG)</strong></summary>

1. Load `--lab-raw-video` and put the camera in **Movie standby**.
2. Open **MENU → Cinema Lab → Video → Internal RAW Video**.
3. Run **1-Frame Silicon Probe** first if you want a quick single-frame check.
4. Pick **`2.3K OG 12b 24p`**, **`2.3K 16:9 12b 24p`**, or **`3.5K LJ92 24p`** (2.5× lossless). **Recording starts immediately** as soon as you select the mode — do **not** press Sony’s red Movie REC button.
5. Close the menu and film as long as you want. (Pressing Sony’s red Movie REC button starts a competing XAVC MP4 recording, which triggers the safety guard and switches RAW Video back to **Off**.)
6. Reopen the menu and select **Off** to flush and close the file cleanly (`RAWV · SAVED <N>F MLV` in `/DCIM/107RAWV/`).
7. Convert `.MLV` clips to DaVinci Resolve-ready CinemaDNG with `python tools/mlv_to_cinemadng.py`.

</details>

<details>
<summary><strong>Shoot 240p (NTSC) or 200p (PAL) slow motion</strong></summary>

1. Load `--mode menus-only --lab-sq240p` and keep **Proxy Recording = Off**.
2. While **Cinema Lab → Video → 240p Slow-Mo** is **Off**, stock `1080p 120p/100p` and `S&Q 1–120fps` work normally.
3. Switch **240p Slow-Mo → On (240p / 200p)** (teal confirmation banner: `240P SLOW-MO * ON (USE 120P)`).
4. **In Movie mode:** select **XAVC S HD 120p** (NTSC) for real `239.76p` (`1280×544`, 2.35:1) or **100p** (PAL) for `200p` (`1280×720`, 16:9) with in-sync audio.
5. **In S&Q mode:** select **120fps** (NTSC) for in-camera `10×` slow motion or **100fps** (PAL) for `8×` slow motion. `S&Q 1–60fps` stays stock `1080p`.
6. Switch back to **Off** anytime to return to stock `120p/100p`.

</details>

<details>
<summary><strong>Keep full width at 50p / 60p or switch Open Gate frame rates live</strong></summary>

- **Full-frame 4K 50p / 60p:** Choose **Cinema Flagship** in Studio Hub, switch APS-C/Super 35 **Off**, and enable **Cinema Lab → Video → FF 4K 60p**. Set Sony’s recording frame rate to **60p** (or **50p** in PAL). Smart Proxy Auto-Gate automatically mutes Proxy Recording on 50p/60p/120p and restores it on 24p/25p.
- **Open Gate across frame rates (`--lab-allfps`):** Use Sony’s regular **Frame Rate** menu in Movie standby to move between `24p`, `30p`, `60p`, and `120p` 3:2 Open Gate in one session without restarting.
- Always record a short test clip and confirm frame size, audio, and playback before a paid shoot.

[Mode notes](WAVE15_CINEMA_LAB_AND_FF60P.md) · [Proxy behavior](WAVE23_PROXY_UX_SAFETY.md)

</details>

<details>
<summary><strong>Frame for both horizontal and vertical delivery</strong></summary>

A 3:2 Open Gate clip gives you more headroom above and below the subject than 16:9 at the same width. Try the [framing comparison](https://ira-koze.github.io/project-a7cii/#framing-demo) before choosing a mode, turn on dual guides in **Cinema Lab → Display → Frame Guides**, and check your clip in playback.

![Recording display with horizontal and vertical framing guides](site/assets/renders/compare_cinema_hud_tally.png)

</details>

<details>
<summary><strong>Cut rolling shutter and enable Horizon Lock</strong></summary>

1. Load `--lab-lowrs` (fast 9.75 ms full-frame sensor readout) and/or `--rs-gyro` (gyro skew correction and Horizon Lock).
2. Open **Image Stabilization → Rolling Shutter Lab** (also mirrored in **Cinema Lab → Pro Lab → Rolling Shutter Lab**).
3. **Low-RS 9.75 ms mode:** Trades a touch of 7K oversampled sharpness for nearly 3× faster readout in 4K — best toggled on for fast pans and action.
4. **Gyro RS Warper / Horizon Lock (`±10°` / `±15°`):** Automatically turns Sony Movie SteadyShot to **Active** while enabled and restores your previous SteadyShot setting when turned **Off**.

</details>

<details>
<summary><strong>Capture Video Pre-Record (3–10 s Cache Rec)</strong></summary>

1. Load `--cache-rec` and open **Cinema Lab → Pro Lab → Video Pre-Record**.
2. Pick **3s**, **5s**, or **10s** (`PRE 3S / 5S / 10S` appears top-left).
3. Choose **Save Now** (or stop a rolling capture) to write the buffered seconds to `/DCIM/103PREC/PREC_####.MOV`.
4. Open **Review Last Clip** inside the same menu to play back saved pre-record clips right on the camera.

</details>

<details>
<summary><strong>Check exposure, LUTs, and focus while rolling</strong></summary>

- **Scopes & S-Log3 Clip Guard:** Turn on Waveform, Vectorscope, Parade, False Color, or EL Zone from **Cinema Lab → Display → Scopes** (or the Command Deck). In EL Zone S-Log3, enable the clip/skin sub-mode to blink clipped highlights (`>=94%`) and mark 18% grey and skin tones.
- **50/50 Split-Screen LUT Compare (`--split-lut`):** Enable in **Cinema Lab → Pro Lab → Split LUT Compare** while a Monitor LUT or Film Look is active, then **touch and drag horizontally** across the rear LCD (`10%–90%`) to compare log vs look live.
- **Recording focus magnifier:** Enable **Cinema Lab → Video → REC Focus Mag**, then press your assigned Focus Magnifier button during normal Movie recording to zoom the monitor view without affecting the recorded clip.

![Waveform and focus scale below the camera image](site/assets/renders/compare_skyline_waveform.png)

</details>

<details>
<summary><strong>Clear the overlays, then bring them back</strong></summary>

Enable **Setup → Touch Operation** and return to live view. **Swipe right once** to hide Cinema Lab overlays, and **swipe right a second time** to clear Sony’s own information bars for clean glass. **Swipe left**, or press **Menu** / **Playback**, to restore everything.

</details>

## Focus and lens controls

<details>
<summary><strong>Resize Custom Spot AF boxes live (XS–XL)</strong></summary>

1. Load `--af-spot` and open **Cinema Lab → Pro Lab → Spot AF Size**.
2. Picking any preset automatically switches Sony’s Focus Area to **Spot** (in RAM only, zero NVRAM writes) and draws the scaled reticle.
3. In live view, **hold C2 / Trash + press the D-pad** to stretch or shrink the box width and height live.

</details>

<details>
<summary><strong>Run 4-Point Focus Pulls (Cine-FIZ) & Snap Focus</strong></summary>

- **4-Point Focus Sequencer:** Switch a compatible E-mount lens to **MF** and open **Cinema Lab → Video → 4-Point Focus Seq.** Focus to your first mark and choose **Store Point 1**, repeat for Points 2–4, then pick **Run A→B→C→D** for repeatable eased pulls.
- **Snap Focus / Hyperfocal:** Assign your lens Focus Hold button to **Focus Hold** in Sony Custom Key settings, then enable **Cinema Lab → Pro Lab → Focus-Hold Pro → Snap Focus / Lock**. Pressing the lens button cycles `2.5 m → 5 m → Hyperfocal → 1.5 m → AF Lock`.
- **A–B Focus Rack & Hyperfocal Lock:** Set **MF** (or hold half-shutter exit) in **Cinema Lab → Video → Focus Rack** to glide smoothly between two distances.

</details>

## While taking photos

<details>
<summary><strong>Save the moment before you press the shutter (Pre-Capture)</strong></summary>

1. Set the camera to **Stills**, **Electronic Shutter**, and a **Continuous Drive** mode (turn Touch Shutter off if testing AF-ON trigger).
2. Open **Cinema Lab → Tools → Pre-Capture** and pick **0.3s**, **0.5s**, or **1.0s** (or an **AF-ON** mode).
3. Half-press and hold until **`PRE-CAP BUFFERING`** appears on screen, then press fully to save the pre-shutter burst.

</details>

<details>
<summary><strong>Shoot 1.4× / 2.0× Step Crop and Surround View</strong></summary>

1. Load `--step-crop` and open **Cinema Lab → Pro Lab → Step Crop Teleconv.** in Stills mode.
2. Pick **1.4×** (`16.8 MP`) or **2.0×** (`8.3 MP`). Your untouched full-res photo saves normally while the cropped JPEG (with updated equivalent focal EXIF) saves to `/DCIM/104CROP/`.
3. **Hold C2 / Trash** for `0.6 s` in live view to toggle `1.4× ↔ 2.0×`, or switch between solid blackout and **Surround View** translucent outer dim so you can see subjects before they enter your crop.

</details>

<details>
<summary><strong>Try film looks, X-Half diptychs, crops, and Live Photos</strong></summary>

- **Film Rolls & Atomic Recipes:** Use **Film & Stills** in Studio Hub for 12 Photo=Movie looks, live grain, mist, and color chrome. On the Command Deck, pick the film tile and press **Center** to cycle recipes live.
- **X-Half 2-in-1 Diptych & Analog Roll (`--xhalf`):** Enable in **Cinema Lab → Pro Lab → X-Half Diptych**. Every 2 consecutive stills auto-stitch into one side-by-side JPEG in `/DCIM/105DIPT/`, with an optional 24/36-frame roll counter.
- **Custom Crops & Double Exposure:** Enable **Cinema Lab → Tools → XPAN / Custom Crop** for 9 ratios (with automatic Lightroom Upright `.xmp` sidecars) or hold **C2 / Trash** for 33 MP in-camera double exposures.
- **Electronic Shutter in AUTO mode:** Enable **Cinema Lab → Tools → AUTO E-Shutter** to shoot silently in green `AUTO` mode (automatically yields to flash or Long Exposure NR).
- **Live Photos (`--live-photo`):** Enable in **Cinema Lab → Frontier → Live Photo** to save a paired short `.MOV` alongside your still.

![Film recipe confirmation strip and color scale](site/assets/renders/natv_film_scrubber.png)

</details>

<details>
<summary><strong>Use Automatic Photo Triggers, Pixel Shift, and RAW Stacking</strong></summary>

- **Automatic Photo Triggers (`--auto-triggers`):** Open **Cinema Lab → Frontier → Auto Triggers** and pick **Focus Trap** (set lens to MF), **Motion**, **Lightning**, or **Sound / Clap**. Put the camera on a tripod and wait for the trigger reticle to fire automatically.
- **Native Pixel Shift:** Open **Cinema Lab → Tools → Pixel Shift** in PASM mode (electronic shutter, tripod) to shoot a 4- or 16-shot `.ARW` burst for PC merging. Turn Pixel Shift **Off** before powering down.
- **In-Camera RAW Stacking:** Open **Cinema Lab → Tools → RAW NR / HDR Stack** to merge bursts directly into one `.DNG` file on the SD card for low-light noise reduction or exposure-bracket HDR.

</details>

## Wireless, production tools & verification

<details>
<summary><strong>Browse files and upload LUTs over Wi-Fi Gallery</strong></summary>

1. Load `--wifi-gallery` and open **Cinema Lab → Frontier → Wi-Fi Gallery**.
2. Connect your phone or laptop to the camera’s Wi-Fi network (or same LAN) and scan the on-camera QR card.
3. Enter the **4-digit PIN** shown on screen to browse/download photos and clips or push `.cube` LUTs straight into volatile RAM.

</details>

<details>
<summary><strong>Flag clips, sign provenance, and play Camera Arcade</strong></summary>

- **Clip Flagging (`KEEP` / `OK` / `NG`):** Tag takes from **Digital Slate** (`CLIP_FLAGS.CSV`) so **Post Bridge** exports only your selects into DaVinci Resolve, Premiere, or FCPXML.
- **Ed25519 Capture Provenance (`--provenance`):** Enable in **Cinema Lab → Pro Lab → Ed25519 Provenance** to write a signed `.prov.json` sidecar beside each shot; verify offline with `python tools/verify_provenance.py`.
- **Camera Arcade (`--arcade`):** Open **Cinema Lab → Frontier → Camera Arcade** for Mini-DOOM, Digital Rain, Snake, and Breakout. Use the **D-pad / wheels** or **touch-drag** on the rear LCD to move and tap to fire.

</details>

[End the session](SETUP.md#5-end-the-session) · [Screen gallery](https://ira-koze.github.io/project-a7cii/#gallery) · [Troubleshooting](TROUBLESHOOTING_AND_PERSISTENCE.md)
