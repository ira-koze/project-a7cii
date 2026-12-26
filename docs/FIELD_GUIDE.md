[Project a7C II](../README.md) / [Guides](README.md)

# Camera controls

After a successful [USB session](SETUP.md), open **MENU → Cinema Lab**. The available controls depend on which tools you loaded. The screen images below come from the project’s renderer. Check the [testing status](FEATURES.md) for each mode.

## Open the Command Deck

From Movie or Stills live view, double-tap **C2 / Trash** within 350 ms. Use the directional pad to select a tile. Press **Center** to cycle its settings and **Menu** to close. Recording or entering playback also closes the deck.

| Movie | Stills |
| --- | --- |
| [![Movie deck with exposure scopes, guides and de-squeeze](site/assets/renders/natv_command_deck_movie.png)](site/assets/renders/natv_command_deck_movie.png) | [![Stills deck with exposure waveform, crop guides and a film profile](site/assets/renders/natv_command_deck_stills.png)](site/assets/renders/natv_command_deck_stills.png) |

Select a screen to enlarge it. Start with **Guides** to check a crop or **Scopes** to check exposure. A guide changes the overlay. To change the recorded frame, use the recording settings.

## While filming

<details>
<summary><strong>Keep the full width at 50p or 60p</strong></summary>

Choose **Cinema Flagship** in Studio Hub. In Movie standby, check the recording format and frame rate. Keep APS-C/Super 35 off for full-frame shooting. If Smart Proxy Auto-Gate is disabled, turn off Proxy Recording for full-frame 4K 50p/60p.

Record a short clip. Check its frame size, playback and audio. The camera-tested 16:9 result does not confirm every Open Gate combination.

[Mode notes](WAVE15_CINEMA_LAB_AND_FF60P.md) · [Proxy behavior](WAVE23_PROXY_UX_SAFETY.md)

</details>

<details>
<summary><strong>Frame for both horizontal and vertical delivery</strong></summary>

A 3:2 frame gives you more room above and below the subject than 16:9 at the same width. Try the [framing comparison](https://ira-koze.github.io/project-a7cii/#framing-demo) before choosing a mode. Check both intended crops with guides, then inspect the recorded clip.

![Recording display with horizontal and vertical framing guides](site/assets/renders/compare_cinema_hud_tally.png)

</details>

<details>
<summary><strong>Check highlights and focus</strong></summary>

Use the waveform to see where the brightest areas are. EL Zone assigns a color to each exposure level. For focus pulls, watch the distance scale and check both endpoints before rolling.

![Waveform and focus scale below the camera image](site/assets/renders/compare_skyline_waveform.png)

**Recording magnifier** · v43 adds **Cinema Lab → Video → REC Focus Mag**. In normal Movie mode, the assigned Focus Magnifier button enlarges the monitoring view. This is a [software-tested feature](WAVE43_REC_FOCUS_MAGNIFIER.md). Check your footage before relying on it.

</details>

<details>
<summary><strong>Clear the overlays, then bring them back</strong></summary>

Enable **Setup → Touch Operation** and return to live view. Swipe right once to hide the project overlays, then again to clear the Sony information bars. Swipe left or open Menu or Playback to restore the display. Check the recording and battery indicators before continuing.

</details>

## While taking photos

<details>
<summary><strong>Save the moment before the shutter press</strong></summary>

Set **Stills**, **Electronic Shutter** and a continuous drive mode. In **Cinema Lab → Tools → Pre-Capture**, choose 0.3, 0.5 or 1 second. Half-press until **PRE-CAP BUFFERING** appears, then press fully to save the burst.

</details>

<details>
<summary><strong>Try a film look or a focus preset</strong></summary>

Use **Film & Stills** for grain, color profiles and panoramic crops. On the Command Deck, select the film tile and press **Center** to compare recipes.

![Film recipe confirmation strip and color scale](site/assets/renders/natv_film_scrubber.png)

For a supported E-mount lens, open **Cinema Lab → Pro Lab → Focus-Hold Pro → Snap Focus / Lock**. The lens button cycles between 2.5 m, 5 m, hyperfocal, 1.5 m and focus lock. Check that the lens button is assigned to **Focus Hold**.

</details>

<details>
<summary><strong>What does Pixel Shift actually capture?</strong></summary>

The project has demonstrated sets of 4 or 16 RAW files. The required one-pixel sensor steps remain unconfirmed. Multiple files alone do not establish a higher-resolution result. [Read the evidence](WAVE41_NATIVE_CONTROLS_AND_PIXELSHIFT_AUDIT.md).

</details>

[End the session](SETUP.md#5-end-the-session) · [Screen gallery](https://ira-koze.github.io/project-a7cii/#gallery) · [Troubleshooting](TROUBLESHOOTING_AND_PERSISTENCE.md)
