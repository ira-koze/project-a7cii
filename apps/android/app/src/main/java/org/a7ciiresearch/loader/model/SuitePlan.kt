package org.a7ciiresearch.loader.model

import java.security.MessageDigest

/**
 * Wave 44 (v46.0) domain model mirroring tools/apply_a7cii_suite.py modes, options,
 * 45 default-ON modular toggles, conflict guards, and exact step ordering for
 * Sony ILCE-7CM2 (a7C II, Ver. 2.01).
 *
 * Zero proprietary Sony binaries or compiled .so payloads are bundled here;
 * users supply their locally built helper_c2/ pack + pins.json via Android
 * Storage Access Framework (SAF).
 */
enum class SuiteMode(
    val cliValue: String,
    val title: String,
    val raster: String,
    val aspect: String,
    val palOnly: Boolean,
    val openGate: Boolean,
    val summary: String,
    val playbackNote: String,
) {
    OG_MULTI(
        cliValue = "multi",
        title = "6-Mode Open Gate + Cinema Lab Flagship (Recommended)",
        raster = "Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1",
        aspect = "Live Menu",
        palOnly = false,
        openGate = true,
        summary = "Live 6-mode Open Gate switcher with Gate 2G v2 100% FF 4K 50p/60p (--lab-ff60p-2f) or Gate 1 baseline, native 4K Pro Bitrate (200M/280M/150M), 5.7K/6.9K 300M, Scopes v4.1, 11-Stock Spectral 3D-MLUT v4, Live Film FX, Motion Lab, 14-Bit RAW Stack NR + CinemaDNG 1.4, Continuity Ghost & Spot IRE (G02 #15), Pro Audio Lab + LTC (G02 #16), Cinema Vitals + 48°C Shield (G02 #17), 4-Point Cine FIZ (G02 #18), Session Snapshot (G01 #14), Hardware Cinema Control (G01 #15), Live Focus Magnifier During Movie REC (G01 #17), Native Vertical Display + NTSC Popup Skip, 4-Group 61-Tool Cinema Lab, opt-in Timecode Jam-Sync / FreeD D1 VP / USB-C MIDI FIZ / Instax Link Print & Proven 911 ms Wake-Heal.",
        playbackNote = "Native 4K 3:2 / 4K 2.4:1 / 1080p 3:2 playback (90-vsync underflow grace + av-cam aspect compat) + Proxy Playback Redirect v2 for 5.7K & 6.9K.",
    ),
    OG_4K(
        cliValue = "4k",
        title = "4K 3:2 Auto-Safe",
        raster = "3840x2560 + 1920x1280",
        aspect = "3:2",
        palOnly = false,
        openGate = true,
        summary = "Dual-Res 4K + 1080p 3:2 @ 24p/25p (HS/S/S-I). 30/50/60/120p, S&Q & Proxy auto-fall back to 16:9.",
        playbackNote = "Native in-camera playback with full LPCM audio.",
    ),
    OG_57K(
        cliValue = "5.7k",
        title = "5.7K 3:2 Auto-Safe",
        raster = "5760x3840 + 1920x1280",
        aspect = "3:2",
        palOnly = false,
        openGate = true,
        summary = "5.7K 3:2 @ ~300 Mbps + 1080p 3:2 @ 24p/25p (HS/S/S-I). V60/V90 card recommended.",
        playbackNote = "Set Proxy Recording = ON for instant Proxy Playback Redirect v2.",
    ),
    OG_69K(
        cliValue = "6.9k",
        title = "6.9K 2.4:1 Anamorphic",
        raster = "6912x2880",
        aspect = "2.4:1",
        palOnly = false,
        openGate = true,
        summary = "Full 3:2 sensor squeezed 1.6x vertically for native 1.6x anamorphic square-pixel capture (~300 Mbps).",
        playbackNote = "Set Proxy Recording = ON for instant Proxy Playback Redirect v2.",
    ),
    OG_61K(
        cliValue = "6.1k",
        title = "6.1K 3:2 (PAL 25p)",
        raster = "6144x4096",
        aspect = "3:2",
        palOnly = true,
        openGate = true,
        summary = "PAL XAVC S 4K 25p 140M 4:2:2 10-bit (~300 Mbps, V90). Supports optional --hevc25.",
        playbackNote = "Set Proxy Recording = ON for proxy playback.",
    ),
    OG_65K(
        cliValue = "6.5k",
        title = "6.5K 3:2 (PAL 25p)",
        raster = "6528x4288",
        aspect = "3:2",
        palOnly = true,
        openGate = true,
        summary = "PAL XAVC S 4K 25p 100M 4:2:0 8-bit (~300 Mbps, V90).",
        playbackNote = "Set Proxy Recording = ON for proxy playback.",
    ),
    OG_57K_4X3(
        cliValue = "5.7k-4x3",
        title = "5.7K 4:3 (PAL 25p)",
        raster = "5760x4224",
        aspect = "4:3",
        palOnly = true,
        openGate = true,
        summary = "PAL XAVC S 4K 25p 4:3 raster (PAR 1.100, ~300 Mbps, V90).",
        playbackNote = "Set Proxy Recording = ON for proxy playback.",
    ),
    MENUS_ONLY(
        cliValue = "menus-only",
        title = "Menus, Scopes & Tools Only",
        raster = "Stock 16:9",
        aspect = "16:9",
        palOnly = false,
        openGate = false,
        summary = "Full Cinema Lab v46.0 UX (Live Focus Magnifier During Movie REC, 6-Tile Command Deck, 1/12800 s E-Shutter, 4K 3:2 OG Fix), Scopes v4.1, 11-Stock Spectral 3D-MLUT v4, Live Film FX, Motion Lab, 14-Bit RAW Stack NR + CinemaDNG 1.4, Continuity Ghost & Spot IRE, Fast Film Rolls, Cine EI, Shutter Angle, Pixel Shift, opt-in Timecode Jam-Sync / FreeD D1 VP / USB-C MIDI FIZ & optional Unified All-FPS / Silicon Lab modes with Universal Lab Wake-Heal (stock 16:9 base).",
        playbackNote = "100% stock video recording & playback (supports --pro-bitrate, --hevc25/--hevc30 & Silicon Lab modes).",
    ),
    SHUTTER_ONLY(
        cliValue = "shutter-only",
        title = "Shutter Angle v22 Only",
        raster = "Stock 16:9",
        aspect = "16:9",
        palOnly = false,
        openGate = false,
        summary = "Single-step Shutter Angle v22 post-cpapp closed-loop sync.",
        playbackNote = "100% stock video recording & playback.",
    ),
}

enum class TvFamily(val label: String) {
    NTSC("NTSC (24p/60p)"),
    PAL("PAL (25p/50p)"),
}

enum class ModuleToggle(
    val key: String,
    val cliFlag: String,
    val label: String,
    val openGateOnly: Boolean = false,
    val stepWeight: Int = 1,
) {
    SHUTTER("shutter", "--no-shutter", "Shutter Angle v22"),
    CINEEI("cineei", "--no-cineei", "Dual-CPU True Cine EI v4", stepWeight = 2),
    FX3("fx3", "--no-fx3", "FX3 + Film Look Pack v3"),
    BIG6("big6", "--no-big6", "Big6 Home Screen v2"),
    BIG6_PRO("big6_pro", "--no-big6-pro", "Big6 Pro UX"),
    MAIN_CTRL("main_ctrl", "--no-main-ctrl", "Main Control Cinema UX v2"),
    DSQ("dsq", "--no-dsq", "Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)", stepWeight = 2),
    FOCUSMAP_OG("focusmap_og", "--no-focusmap-og", "Focus Map 45/45 Open Gate Fix"),
    MARKERS_OG("markers_og", "--no-markers-og", "Full Open Gate & CinemaScope Markers + Grid Lines"),
    SLEEPERS("sleepers", "--no-sleepers", "14 Non-Licensed Sleepers"),
    BATTERY("battery", "--no-battery", "3rd-Party Battery % Fix"),
    CINEMA_PRO("cinema_pro", "--no-cinema-pro", "Cinema Pro Gems Pack"),
    FRONTIER("frontier", "--no-frontier", "Frontier Cinema Pack"),
    SCOPES("scopes", "--no-scopes", "11-Mode NEON Cinema Scopes v4.1 (3-IPC DMM scope_dmm_yield)"),
    FRAME_GUIDES("frame_guides", "--no-frame-guides", "12 Dual-Aspect Frame Guides + 23 Composition Grids"),
    MLUT_RAM("mlut_ram", "--no-mlut-ram", "11-Stock Spectral 3D MLUTs v4 + 16-Slot Volatile Pool"),
    FOCUS_RACK("focus_rack", "--no-focus-rack", "Focus Rack A<->B + Hyperfocal Lock + AF Limiter A-B"),
    CINEMA_LAB("cinema_lab", "--no-cinema-lab", "Dedicated 4-Group 'Cinema Lab' Hub (61 Tools)", stepWeight = 2),
    FILM_RECIPES("film_recipes", "--no-film-recipes", "9 Atomic Fuji/Leica/Kodak Film Recipes"),
    FILM_ROLLS("film_rolls", "--no-film-rolls", "Photochemical Film Rolls (12 Looks, >3x Faster 61 KB Bulk)"),
    XPAN("xpan", "--no-xpan", "XPAN 65:24 & 2.35:1 Stills + Telemetry HUD", stepWeight = 2),
    STILLS_FX("stills_fx", "--no-stills-fx", "Stills Film FX (Direct DCT Grain / NEON Halation / Double Exp)"),
    PIXEL_SHIFT("pixel_shift", "--no-pixel-shift", "Zero-NVRAM Pixel Shift Multi Shooting (4/16-Shot)"),
    SD_SPEED_UNLOCK("sd_speed_unlock", "--no-sd-unlock", "SD UHS-I / V30 / V60 / V90 Speed Class Unlock"),
    DIGITAL_SLATE("digital_slate", "--no-digital-slate", "Digital TC Slate + SD Speed Bench & Shutter-Close Guard"),
    LCD_D65_CAL("lcd_d65_cal", "--no-lcd-cal", "Rear LCD D65 Studio & Warm Cinema Calibration"),
    PRECAP_TIMESHIFT("precap_timeshift", "--no-precap-timeshift", "Native CP Pre-Capture Timeshift (0.3s-1.0s)", stepWeight = 2),
    EVF_AUTO_DEBOUNCE("evf_auto_debounce", "--no-evf-debounce", "EVF Auto:1 / Auto:2 Anti-Chest Debounce + LCD Lock", stepWeight = 2),
    PROXY_AUTOGATE("proxy_autogate", "--no-proxy-autogate", "Smart Proxy Auto-Gate + ExcMgr Resume Crash Guard"),
    CINEMA_TEXTURES("cinema_textures", "--no-cinema-textures", "ARRI-Style Optical Cinema Textures (6 Profiles)"),
    ASTRO_MACRO_LAB("astro_macro_lab", "--no-astro-macro", "Astro & Macro Lab (Bulb / Focus Stacker / Star HFR)"),
    FILM_FX_LIVE("film_fx_live", "--no-film-fx-live", "Live Film FX (NEON Halation & 35mm Grain)"),
    MOTION_LAB("motion_lab", "--no-motion-lab", "Motion & Time Lab (Smooth Reflection / Holy-Grail / HyperTL)"),
    RAW_STACK("raw_stack", "--no-raw-stack", "14-Bit Computational RAW Stack NR + CinemaDNG 1.4 (4/8/16f)"),
    GHOST_OVERLAY("ghost_overlay", "--no-ghost-overlay", "Continuity Ghost / Onion-Skin + Live Spot IRE Meter"),
    PRO_AUDIO_LAB("pro_audio_lab", "--no-pro-audio", "Pro Audio Lab (VU + Phase + Scope + 1 kHz + SMPTE LTC)"),
    CINEMA_VITALS("cinema_vitals", "--no-cinema-vitals", "Cinema Vitals HUD + 48 °C Thermal Shield + Black Box"),
    CINE_FIZ("cine_fiz", "--no-cine-fiz", "4-Point Programmable Cinema FIZ Focus Cue Sequencer"),
    SESSION_SNAP("session_snap", "--no-session-snap", "SD-Card Session Snapshot (Quick Save / Restore)"),
    HW_CTRL("hw_ctrl", "--no-hw-ctrl", "Hardware Cinema Control (Tally LED, Hybrid Shutter, 120 Hz EVF)"),
    VERTICAL_NTSC("vertical_ntsc", "--no-vertical-ntsc", "Native Vertical Display (0 NVRAM) & NTSC/PAL Popup Skip"),
    REC_MAG("rec_mag", "--no-rec-mag", "Live Focus Magnifier During Movie REC (G01 #17)"),
    PLAY2560("play2560", "--no-play2560", "All-OG 4K/5.7K/6.9K + 1080p Native Playback + Underflow Fix", openGateOnly = true, stepWeight = 3),
    PLAY57PROXY("play57proxy", "--no-play57proxy", ">4K Proxy Redirect, Cross-Codec Reopen & Aspect Bridge v2", openGateOnly = true, stepWeight = 2),
    PLAY_CINEMA("play_cinema", "--no-play-cinema", "Cinema Playback Compat Pack (24.000p & Pro-BR)", openGateOnly = true, stepWeight = 0),
}

data class StepDescriptor(
    val level: Int,
    val design: String,
    val factsKey: String,
    val description: String,
) {
    val fileName: String
        get() = "libJit_c2_level${level}_${design}.so"

    val pinKey: String
        get() = "${level}:${design}"
}

data class SuitePlan(
    val mode: SuiteMode = SuiteMode.OG_MULTI,
    val family: TvFamily = TvFamily.NTSC,
    val hevc25: Boolean = false,
    val hevc30: Boolean = false,
    val proBitrate: Boolean = false,
    val si: Boolean = false,
    val siHevc: Boolean = false,
    val legacy4k: Boolean = false,
    val precap: Boolean = false,
    val wakeHeal: Boolean = true,
    val imolaMaster: Boolean = false,
    val tuneGrain: Boolean = false,
    val btMic: Boolean = false,
    val btA2dp: Boolean = false,
    val btEarbudMic: Boolean = false,
    val fieldTriggers: Boolean = false,
    val vintageLens: Boolean = false,
    val wifiGallery: Boolean = false,
    val appleLivePhoto: Boolean = false,
    val faceAfBurst: Boolean = false,
    val melaninLab: Boolean = false,
    val afPro: Boolean = false,
    val usbMic: Boolean = false,
    val qrLabs: Boolean = false,
    val srtMonitor: Boolean = false,
    val anamorphicIbis: Boolean = false,
    val tcJamsync: Boolean = false,
    val freedVp: Boolean = false,
    val midiFiz: Boolean = false,
    val instaxPrint: Boolean = false,
    val afSpot: Boolean = false,
    val noFf60p: Boolean = false,
    val highfpsScope: Boolean = false,
    val labPal50Ff: Boolean = false,
    val labFf60p2f: Boolean = false,
    val labAllfps: Boolean = false,
    val lab6k30pScope: Boolean = false,
    val labSq240p: Boolean = false,
    val lab58k50p: Boolean = false,
    val labOg30p4k: Boolean = false,
    val labScope30p12b: Boolean = false,
    val labOg1080Hfr: Boolean = false,
    val labOg1080120p: Boolean = false,
    val labGate3Pal50: Boolean = false,
    val labScope120p: Boolean = false,
    val unlockLang: Boolean = false,
    val forceEnglish: Boolean = false,
    val disabledModules: Set<ModuleToggle> = emptySet(),
) {
    fun effectiveFamily(): TvFamily =
        if (mode.palOnly || family == TvFamily.PAL) TvFamily.PAL else TvFamily.NTSC

    fun hasStandaloneLab(): Boolean =
        highfpsScope || labAllfps || lab6k30pScope || labSq240p || lab58k50p || labScope120p || labOg1080Hfr || labOg1080120p || labGate3Pal50 || labOg30p4k || labScope30p12b

    fun labWakeHealActive(): Boolean {
        if (!wakeHeal || mode != SuiteMode.MENUS_ONLY || ModuleToggle.XPAN in disabledModules) return false
        val eff = effectiveFamily()
        return labAllfps || labScope120p || labSq240p || lab58k50p || labOg1080Hfr || labOg1080120p ||
            (labOg30p4k && eff == TvFamily.NTSC) ||
            (labScope30p12b && eff == TvFamily.NTSC) ||
            (lab6k30pScope && eff == TvFamily.NTSC) ||
            (labGate3Pal50 && eff == TvFamily.PAL)
    }

    /** Returns NTSC or PAL when RAM-only CP Wake-Heal activates for this plan, else null. */
    fun wakeHealFamily(): TvFamily? {
        if (!wakeHeal) return null
        if (
            mode != SuiteMode.OG_MULTI ||
            noFf60p ||
            ModuleToggle.XPAN in disabledModules ||
            ModuleToggle.DSQ in disabledModules ||
            ModuleToggle.FOCUSMAP_OG in disabledModules ||
            ModuleToggle.CINEEI in disabledModules
        ) {
            return null
        }
        val otherGate = labPal50Ff || hasStandaloneLab()
        val eff = effectiveFamily()
        if (eff == TvFamily.NTSC && labFf60p2f && !otherGate) return TvFamily.NTSC
        if (eff == TvFamily.PAL && !labFf60p2f && !otherGate) return TvFamily.PAL
        return null
    }

    fun validate(): List<String> {
        val errors = mutableListOf<String>()
        val effFamily = effectiveFamily()

        if (si && siHevc) {
            errors += "Choose either --si or --si-hevc, not both."
        }
        if ((si || siHevc) && mode != SuiteMode.OG_57K) {
            errors += "--si and --si-hevc are only valid with 5.7K mode."
        }
        if (legacy4k && mode != SuiteMode.OG_4K) {
            errors += "--legacy-4k is only valid with 4K mode."
        }
        if (proBitrate && mode != SuiteMode.OG_4K && mode != SuiteMode.MENUS_ONLY) {
            errors += "--pro-bitrate (bitrate_4k_pro_c2_v1) is strictly valid ONLY with 4K or Menus-Only mode (multi already includes 4K Pro Bitrate + stock 16M HEVC Proxy natively)."
        }
        if (hevc25 && hevc30) {
            errors += "Choose either --hevc25 (PAL 25p) or --hevc30 (NTSC 30p), not both."
        }
        if (hevc25) {
            when {
                mode == SuiteMode.SHUTTER_ONLY ->
                    errors += "--hevc25 is not supported in Shutter Only mode."
                effFamily != TvFamily.PAL ->
                    errors += "--hevc25 requires PAL (25p); for NTSC 30p HEVC use --hevc30."
                mode == SuiteMode.OG_65K ->
                    errors += "--hevc25 does not apply to 6.5K (4:2:0 8-bit)."
                si || siHevc ->
                    errors += "--hevc25 cannot be combined with --si or --si-hevc."
            }
        }
        if (hevc30) {
            when {
                mode == SuiteMode.SHUTTER_ONLY ->
                    errors += "--hevc30 is not supported in Shutter Only mode."
                effFamily != TvFamily.NTSC ->
                    errors += "--hevc30 requires NTSC (30p/29.97p); for PAL 25p HEVC use --hevc25."
                si || siHevc ->
                    errors += "--hevc30 cannot be combined with --si or --si-hevc."
            }
        }
        if (precap) {
            when {
                mode == SuiteMode.SHUTTER_ONLY ->
                    errors += "--precap is not supported in Shutter Only mode."
                ModuleToggle.SLEEPERS !in disabledModules ->
                    errors += "--precap requires --no-sleepers (precap_ui_c2_v1 and sleeper_pack_c2_v1 share appFw.so:ld 0x5a595f4)."
            }
        }
        if (imolaMaster && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--imola-master is not valid with Shutter Only mode."
        }
        if (tuneGrain && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--tune-grain is not valid with Shutter Only mode."
        }
        if (imolaMaster && tuneGrain) {
            errors += "--imola-master and legacy --tune-grain are mutually exclusive (prefer --imola-master)."
        }
        if (btMic && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--bt-mic is not valid with Shutter Only mode."
        }
        if (btA2dp && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--bt-a2dp is not valid with Shutter Only mode."
        }
        if (btEarbudMic && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--bt-earbud-mic is not valid with Shutter Only mode."
        }
        if (fieldTriggers && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--field-triggers is not valid with Shutter Only mode."
        }
        if (vintageLens && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--vintage-lens is not valid with Shutter Only mode."
        }
        if (wifiGallery && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--wifi-gallery is not valid with Shutter Only mode."
        }
        if (appleLivePhoto && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--apple-live-photo is not valid with Shutter Only mode."
        }
        if (faceAfBurst && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--face-af-burst is not valid with Shutter Only mode."
        }
        if (melaninLab && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--melanin-lab is not valid with Shutter Only mode."
        }
        if (afPro && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--af-pro is not valid with Shutter Only mode."
        }
        if (usbMic && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--usb-mic is not valid with Shutter Only mode."
        }
        if (qrLabs && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--qr-labs is not valid with Shutter Only mode."
        }
        if (srtMonitor && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--srt-monitor is not valid with Shutter Only mode."
        }
        if (anamorphicIbis && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--anamorphic-ibis is not valid with Shutter Only mode."
        }
        if (tcJamsync && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--tc-jamsync is not valid with Shutter Only mode."
        }
        if (freedVp && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--freed-vp is not valid with Shutter Only mode."
        }
        if (midiFiz && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--midi-fiz is not valid with Shutter Only mode."
        }
        if (instaxPrint && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--instax-print is not valid with Shutter Only mode."
        }
        if (anamorphicIbis && (labAllfps || lab58k50p || labOg1080Hfr)) {
            errors += "--anamorphic-ibis cannot be combined with --lab-allfps, --lab-58k-50p, or --lab-og1080-hfr (shared CP cave 0x00C2FD00..0x00C2FD3F)."
        }
        if (unlockLang && forceEnglish) {
            errors += "Choose either --unlock-lang or --force-english, not both."
        }
        if ((unlockLang || forceEnglish) && mode == SuiteMode.SHUTTER_ONLY) {
            errors += "--unlock-lang and --force-english are not valid with Shutter Only mode."
        }
        if (afSpot) {
            if (mode == SuiteMode.SHUTTER_ONLY) {
                errors += "--af-spot is not valid with Shutter Only mode."
            } else {
                val whFam = wakeHealFamily()
                if (whFam != null || labWakeHealActive()) {
                    errors += "--af-spot is incompatible with Wake-Heal / Lab Wake-Heal; disable Wake-Heal (--no-wake-heal) first."
                }
            }
        }
        if (highfpsScope && mode != SuiteMode.MENUS_ONLY) {
            errors += "--highfps-scope requires Menus-Only mode."
        }
        if (labAllfps && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-allfps requires Menus-Only mode."
        }
        if (lab6k30pScope) {
            if (mode != SuiteMode.MENUS_ONLY) {
                errors += "--lab-6k30p-scope requires Menus-Only mode."
            }
            if (effFamily != TvFamily.NTSC) {
                errors += "--lab-6k30p-scope targets NTSC 29.97p (do not use PAL)."
            }
        }
        if (labSq240p && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-sq240p requires Menus-Only mode."
        }
        if (lab58k50p && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-58k-50p requires Menus-Only mode."
        }
        if (labScope120p && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-scope120p requires Menus-Only mode."
        }
        if (labOg1080Hfr && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-og1080-hfr requires Menus-Only mode."
        }
        if (labOg1080120p && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-og1080-120p requires Menus-Only mode."
        }
        if (labGate3Pal50) {
            if (mode != SuiteMode.MENUS_ONLY) {
                errors += "--lab-gate3-pal50 requires Menus-Only mode with PAL."
            }
            if (effFamily != TvFamily.PAL) {
                errors += "--lab-gate3-pal50 requires PAL (--pal)."
            }
        }
        if (labOg30p4k) {
            if (mode != SuiteMode.MENUS_ONLY) {
                errors += "--lab-og30p-4k requires Menus-Only mode."
            }
            if (effFamily != TvFamily.NTSC) {
                errors += "--lab-og30p-4k targets NTSC 29.97p (do not use PAL)."
            }
        }
        if (labScope30p12b) {
            if (mode != SuiteMode.MENUS_ONLY) {
                errors += "--lab-scope30p-12b requires Menus-Only mode."
            }
            if (effFamily != TvFamily.NTSC) {
                errors += "--lab-scope30p-12b targets NTSC 29.97p (do not use PAL)."
            }
        }
        if (labPal50Ff) {
            if (mode != SuiteMode.OG_MULTI) {
                errors += "--lab-pal50-ff requires Multi mode with PAL."
            } else if (effFamily != TvFamily.PAL) {
                errors += "--lab-pal50-ff requires PAL (--pal)."
            }
        }
        if (labFf60p2f && mode != SuiteMode.OG_MULTI && mode != SuiteMode.MENUS_ONLY) {
            errors += "--lab-ff60p-2f requires Multi or Menus-Only mode."
        }
        val activeLabCount = listOf(highfpsScope, labAllfps, lab6k30pScope, labSq240p, lab58k50p, labScope120p, labOg1080Hfr, labOg1080120p, labGate3Pal50, labOg30p4k, labScope30p12b, labPal50Ff, labFf60p2f).count { it }
        if (activeLabCount > 1) {
            errors += "Lab flags (--highfps-scope, --lab-allfps, --lab-sq240p, --lab-58k-50p, --lab-scope120p, --lab-og1080-hfr, --lab-og1080-120p, --lab-gate3-pal50, --lab-og30p-4k, --lab-scope30p-12b, --lab-pal50-ff, --lab-ff60p-2f) are mutually exclusive."
        }
        if (noFf60p && (labFf60p2f || labPal50Ff)) {
            errors += "--no-ff60p cannot be combined with --lab-ff60p-2f or --lab-pal50-ff."
        }
        if (mode != SuiteMode.SHUTTER_ONLY) {
            if (ModuleToggle.BIG6 in disabledModules && ModuleToggle.BIG6_PRO !in disabledModules) {
                errors += "--no-big6 requires --no-big6-pro (big6_pro_c2_v1 depends on big6_home_c2_v2)."
            }
            if (ModuleToggle.FX3 in disabledModules && ModuleToggle.MAIN_CTRL !in disabledModules) {
                errors += "--no-fx3 requires --no-main-ctrl (main_control_c2_v2 Embed LUT depends on fx3_pack_c2_v3)."
            }
        }
        return errors
    }

    /** Non-fatal advisories mirroring apply_a7cii_suite.py & Studio Hub warnings (never block a run). */
    fun warnings(): List<String> {
        if (mode == SuiteMode.SHUTTER_ONLY) return emptyList()
        val out = mutableListOf<String>()
        if (ModuleToggle.FX3 in disabledModules && ModuleToggle.FILM_ROLLS !in disabledModules) {
            out += "WARNING: --no-fx3 without --no-film-rolls: film rolls' FL2/FL3 slots are unreachable from the Creative Look menu (FL2/FL3 rows are unlocked by fx3_pack_c2_v3); the other 4 slots still work."
        }
        val proxyAuto = ModuleToggle.PROXY_AUTOGATE !in disabledModules
        val pLead = if (proxyAuto) "INFO: Smart Proxy Auto-Gate active — " else "WARNING: Set Movie -> Proxy Recording = Off before recording — "
        if (labScope120p) out += "${pLead}XAVC S HD 120p/100p CinemaScope."
        if (labOg1080Hfr) out += "${pLead}1080p 3:2 Open Gate HFR (50p/59.94p/100p PAL)."
        if (labOg1080120p) out += "${pLead}Wave 32 1080p 3:2 @ 119.88p/100p."
        if (labGate3Pal50) out += "${pLead}Gate 3 Mode B PAL 50p 12-bit 2.40:1 CinemaScope."
        if (highfpsScope || labPal50Ff) out += "${pLead}high-FPS CinemaScope Lab modes."
        if (labAllfps) out += "${pLead}Wave 30 Unified All-FPS 3:2 Open Gate (24p/30p/60p/120p)."
        if (lab6k30pScope) out += "${pLead}Wave 31 6K (5760x2400) 12-Bit 2.40:1 CinemaScope @ 29.97p."
        if (labSq240p) out += "${pLead}Wave 32 239.76p 10x / 200p 8x V-ROI S&Q Slow-Mo."
        if (lab58k50p) out += "${pLead}Wave 35 5760x2400 12-bit unbinned PAL 50p (18.942 ms) + FF 3.5K Oversampled 1080p 50/59.94p."
        if (labScope30p12b) out += "${pLead}--lab-scope30p-12b Gate 3 30-block V-ROI."
        return out
    }

    /** Exact apply_a7cii_suite.py CLI flags matching this SuitePlan (v46.0 parity). */
    fun toCliArgs(actionFlag: String = "--go"): List<String> {
        val argv = mutableListOf("--mode", mode.cliValue)
        if (family == TvFamily.PAL && !mode.palOnly) argv += "--pal"
        if (hevc25) argv += "--hevc25"
        if (hevc30) argv += "--hevc30"
        if (proBitrate) argv += "--pro-bitrate"
        if (si) argv += "--si"
        if (siHevc) argv += "--si-hevc"
        if (legacy4k) argv += "--legacy-4k"
        if (precap) argv += "--precap"
        if (noFf60p && mode != SuiteMode.SHUTTER_ONLY) argv += "--no-ff60p"
        if (highfpsScope) argv += "--highfps-scope"
        if (labAllfps) argv += "--lab-allfps"
        if (lab6k30pScope) argv += "--lab-6k30p-scope"
        if (labSq240p) argv += "--lab-sq240p"
        if (lab58k50p) argv += "--lab-58k-50p"
        if (labScope120p) argv += "--lab-scope120p"
        if (labOg1080Hfr) argv += "--lab-og1080-hfr"
        if (labOg1080120p) argv += "--lab-og1080-120p"
        if (labGate3Pal50) argv += "--lab-gate3-pal50"
        if (labOg30p4k) argv += "--lab-og30p-4k"
        if (labScope30p12b) argv += "--lab-scope30p-12b"
        if (labPal50Ff) argv += "--lab-pal50-ff"
        if (labFf60p2f) argv += "--lab-ff60p-2f"

        if (mode != SuiteMode.SHUTTER_ONLY) {
            val standalone = hasStandaloneLab()
            for (mod in ModuleToggle.entries) {
                if (mod.openGateOnly && !mode.openGate) {
                    if (!((standalone && (mod == ModuleToggle.PLAY2560 || mod == ModuleToggle.PLAY_CINEMA)) || ((lab6k30pScope || lab58k50p) && mod == ModuleToggle.PLAY57PROXY))) {
                        continue
                    }
                }
                if (mod in disabledModules) {
                    argv += mod.cliFlag
                }
            }
            if (imolaMaster) argv += "--imola-master"
            else if (tuneGrain) argv += "--tune-grain"
            if (btMic) argv += "--bt-mic"
            if (btA2dp) argv += "--bt-a2dp"
            if (btEarbudMic) argv += "--bt-earbud-mic"
            if (fieldTriggers) argv += "--field-triggers"
            if (vintageLens) argv += "--vintage-lens"
            if (wifiGallery) argv += "--wifi-gallery"
            if (appleLivePhoto) argv += "--apple-live-photo"
            if (faceAfBurst) argv += "--face-af-burst"
            if (melaninLab) argv += "--melanin-lab"
            if (afPro) argv += "--af-pro"
            if (usbMic) argv += "--usb-mic"
            if (qrLabs) argv += "--qr-labs"
            if (srtMonitor) argv += "--srt-monitor"
            if (anamorphicIbis) argv += "--anamorphic-ibis"
            if (tcJamsync) argv += "--tc-jamsync"
            if (freedVp) argv += "--freed-vp"
            if (midiFiz) argv += "--midi-fiz"
            if (instaxPrint) argv += "--instax-print"
            if (afSpot) argv += "--af-spot"
            if (forceEnglish) argv += "--force-english"
            else if (unlockLang) argv += "--unlock-lang"
            if (!wakeHeal) argv += "--no-wake-heal"
        }
        if (actionFlag.isNotEmpty()) argv += actionFlag
        return argv
    }

    /**
     * Produces the ordered v46.0 one-session step plan matching tools/apply_a7cii_suite.py.
     */
    fun buildSteps(): List<StepDescriptor> {
        val eff = effectiveFamily()
        val isPal = eff == TvFamily.PAL
        val noPlayCinema = ModuleToggle.PLAY_CINEMA in disabledModules
        val standaloneLab = hasStandaloneLab()

        if (mode == SuiteMode.SHUTTER_ONLY) {
            return listOf(SHUTTER_STEP)
        }

        val steps = mutableListOf<StepDescriptor>()
        if (mode.openGate) {
            steps += DMM_STEP
            when (mode) {
                SuiteMode.OG_MULTI -> {
                    steps += if (isPal) {
                        StepDescriptor(5, "ogsq880_c2_v1", "level56", "Full-height 3:2 sensor readout (PAL 25p)")
                    } else {
                        StepDescriptor(5, "ogsq_c2_v1", "level56", "Full-height 3:2 sensor readout (NTSC 24p)")
                    }
                    steps += StepDescriptor(
                        16,
                        if (isPal) "og_multi_cp_pal_w15_c2_v1" else "og_multi_cp_w15_c2_v1",
                        "level1617",
                        "Unified 6-Mode Auto-Safe cpapp (${eff.name})",
                    )
                    steps += StepDescriptor(
                        19,
                        if (isPal) "og_multi_file_pal_w15_c2_v1" else "og_multi_file_w15_c2_v1",
                        "level1920",
                        "Unified 6-Mode Auto-Safe encoder + MP4 (${eff.name})",
                    )
                }
                SuiteMode.OG_4K -> {
                    steps += if (isPal) {
                        StepDescriptor(5, "ogsq880_c2_v1", "level56", "Full-height 3:2 sensor readout (PAL 25p)")
                    } else {
                        StepDescriptor(5, "ogsq_c2_v1", "level56", "Full-height 3:2 sensor readout (NTSC 24p)")
                    }
                    if (legacy4k) {
                        steps += StepDescriptor(16, "outsz2560_c2_v1", "level1617", "4K 3840x2560 cpapp output (legacy)")
                        steps += StepDescriptor(19, "ogfile2560_hs_s_c2_v2", "level1920", "4K 3840x2560 encoder + MP4 (legacy)")
                    } else {
                        steps += StepDescriptor(
                            16,
                            if (isPal) "outsz2560_safe_pal_c2_v3" else "outsz2560_safe_c2_v3",
                            "level1617",
                            "Auto-Safe Dual-Res 4K + 1080p cpapp v3 (${eff.name})",
                        )
                        steps += StepDescriptor(
                            19,
                            if (isPal) "ogfile2560_safe_pal_c2_v3" else "ogfile2560_safe_c2_v3",
                            "level1920",
                            "Auto-Safe Dual-Res 4K + 1080p encoder + MP4 v3 (${eff.name})",
                        )
                    }
                }
                SuiteMode.OG_57K -> {
                    steps += if (isPal) {
                        StepDescriptor(5, "og57n880_c2_v1", "level56", "5.7K first-scaler readout (PAL 25p)")
                    } else {
                        StepDescriptor(5, "og57n_c2_v1", "level56", "5.7K first-scaler readout (NTSC 24p)")
                    }
                    if (siHevc) {
                        steps += StepDescriptor(16, "og57cp_c2_v3", "level1617", "5.7K cpapp scaler & buffer")
                        val encDesign = if (ModuleToggle.PLAY57PROXY !in disabledModules) {
                            "ogfile57_proxy_c2_v5"
                        } else {
                            "ogfile57r300m1_c2_v4"
                        }
                        steps += StepDescriptor(19, encDesign, "level1920", "5.7K encoder + MP4 (SI-HEVC base)")
                    } else {
                        steps += StepDescriptor(
                            16,
                            if (isPal) "og57cp_safe_pal_c2_v2" else "og57cp_safe_c2_v2",
                            "level1617",
                            "Auto-Safe 5.7K + 1080p cpapp v2 (${eff.name})",
                        )
                        steps += StepDescriptor(
                            19,
                            if (isPal) "ogfile57_safe_pal_c2_v2" else "ogfile57_safe_c2_v2",
                            "level1920",
                            "Auto-Safe 5.7K + 1080p encoder + MP4 v2 (${eff.name})",
                        )
                    }
                }
                SuiteMode.OG_69K -> {
                    steps += if (isPal) {
                        StepDescriptor(5, "ogan7008_880_c2_v1", "level56", "6.9K 2.4:1 sensor readout (PAL 25p)")
                    } else {
                        StepDescriptor(5, "ogan7008_c2_v1", "level56", "6.9K 2.4:1 sensor readout (NTSC 24p)")
                    }
                    steps += StepDescriptor(
                        16,
                        if (isPal) "ogan69cp_safe_pal_c2_v2" else "ogan69cp_safe_c2_v2",
                        "level1617",
                        "Auto-Safe 6.9K cpapp v2 (${eff.name})",
                    )
                    steps += StepDescriptor(
                        19,
                        if (isPal) "ogfile69_safe_pal_c2_v2" else "ogfile69_safe_c2_v2",
                        "level1920",
                        "Auto-Safe 6.9K encoder + MP4 v2 (${eff.name})",
                    )
                }
                SuiteMode.OG_61K -> {
                    val proxyEnc = ModuleToggle.PLAY57PROXY !in disabledModules
                    steps += StepDescriptor(5, "og6144x4096n880_c2_v1", "level56", "6.1K sensor readout (PAL 25p)")
                    steps += StepDescriptor(16, "og6144x4096cp_c2_v1", "level1617", "6.1K cpapp scaler & buffer")
                    steps += StepDescriptor(
                        19,
                        if (proxyEnc) "ogfile6144x4096_proxy_c2_v1" else "ogfile6144x4096_c2_v1",
                        "level1920",
                        "6.1K encoder + MP4",
                    )
                }
                SuiteMode.OG_65K -> {
                    val proxyEnc = ModuleToggle.PLAY57PROXY !in disabledModules
                    steps += StepDescriptor(5, "og6528x4288n880_c2_v1", "level56", "6.5K sensor readout (PAL 25p)")
                    steps += StepDescriptor(16, "og6528x4288cp_c2_v1", "level1617", "6.5K cpapp scaler & buffer")
                    steps += StepDescriptor(
                        19,
                        if (proxyEnc) "ogfile6528x4288_proxy_c2_v1" else "ogfile6528x4288_c2_v1",
                        "level1920",
                        "6.5K encoder + MP4",
                    )
                }
                SuiteMode.OG_57K_4X3 -> {
                    val proxyEnc = ModuleToggle.PLAY57PROXY !in disabledModules
                    steps += StepDescriptor(5, "og5760x4224n880_c2_v1", "level56", "5.7K 4:3 sensor readout (PAL 25p)")
                    steps += StepDescriptor(16, "og5760x4224cp_c2_v1", "level1617", "5.7K 4:3 cpapp scaler & buffer")
                    steps += StepDescriptor(
                        19,
                        if (proxyEnc) "ogfile5760x4224_proxy_c2_v1" else "ogfile5760x4224_c2_v1",
                        "level1920",
                        "5.7K 4:3 encoder + MP4",
                    )
                }
                else -> Unit
            }

            steps += StepDescriptor(16, "lcdfill_c2_v2", "level1617", "Rear LCD 3:2 display with AF frames")
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += EVFFILL_STEP
            }
            if (ModuleToggle.FOCUSMAP_OG !in disabledModules) {
                steps += FOCUSMAP_OG_STEP
            }
            when {
                labPal50Ff -> steps += StepDescriptor(16, "pal50_ff241_lab_c2_v1", "level1617", "Gate 3 PAL 50p 95%-FF 2.40:1")
                labFf60p2f -> steps += FF60P_2F_STEP
                mode == SuiteMode.OG_MULTI && !noFf60p -> steps += FF60P_BASE_STEP
            }
            if (ModuleToggle.MARKERS_OG !in disabledModules) {
                steps += MARKERS_OG_STEP
            }

            if (ModuleToggle.PLAY2560 !in disabledModules) {
                steps += PLAY2560_STEP
                steps += AVDEC_OG_STEP
                if (!noPlayCinema) {
                    steps += AVCAM_ASPECT_COMPAT_STEP
                }
            }
            if (ModuleToggle.PLAY57PROXY !in disabledModules) {
                steps += PLAY57PROXY_STEP
                if (!noPlayCinema) {
                    steps += PLAY_CINEMA_COMPAT_STEP
                }
            }
            if (mode == SuiteMode.OG_57K && siHevc) {
                steps += StepDescriptor(19, "ogfilesih57p1_c2_v1", "level1920", "5.7K All-Intra HEVC 300M")
            }
            if (hevc25) {
                steps += HEVC25_STEP
            } else if (hevc30) {
                steps += HEVC30_STEP
            }
            if (proBitrate) {
                steps += BITRATE_4K_PRO_STEP
            }
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += DSQMENU_STEP
            }
            if (mode == SuiteMode.OG_MULTI) {
                steps += StepDescriptor(
                    37,
                    if (isPal) "og_menu_pal_c2_v1" else "og_menu_c2_v1",
                    "level3638",
                    "Live In-Camera 6-Mode Open Gate Switcher Menu (${eff.name})",
                )
            }
        } else {
            // menus-only
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += EVFFILL_STEP
            }
            if (ModuleToggle.FOCUSMAP_OG !in disabledModules) {
                steps += FOCUSMAP_OG_STEP
            }
            when {
                highfpsScope -> {
                    steps += StepDescriptor(16, "highfps_scope_cp_c2_v1", "level1617", "Mode A S35 4K 2.40:1 @ 50p/60p cpapp")
                    steps += StepDescriptor(19, "highfps_scope_file_c2_v1", "level1920", "Mode A S35 4K 2.40:1 @ 50p/60p Encoder")
                }
                labAllfps -> {
                    steps += DMM_STEP
                    steps += StepDescriptor(16, "og_allfps_cp_c2_v1", "level1617", "Wave 30 Unified All-FPS 3:2 Open Gate cpapp (24/30/60/120p)")
                    steps += StepDescriptor(19, "og_allfps_file_c2_v1", "level1920", "Wave 30 Unified All-FPS 3:2 Open Gate Encoder")
                }
                lab6k30pScope -> {
                    steps += DMM_STEP
                    steps += StepDescriptor(16, "og6k30p_scope_cp_c2_v1", "level1617", "Wave 31 6K (5760x2400) 12-Bit 2.40:1 CinemaScope @ 29.97p cpapp")
                    steps += StepDescriptor(19, "og6k30p_scope_file_c2_v1", "level1920", "Wave 31 6K 5760x2400 2.40:1 @ 29.97p Encoder")
                }
                labSq240p -> {
                    steps += StepDescriptor(16, "sq240p_cp_c2_v1", "level1617", "Wave 32 True 239.76p 10x / 200p 8x V-ROI S&Q cpapp (0 overclock)")
                    steps += StepDescriptor(19, "sq240p_file_c2_v1", "level1920", "Wave 32 True 239.76p / 200p S&Q 10-bit 4:2:2 Encoder")
                }
                lab58k50p -> {
                    steps += DMM_STEP
                    steps += StepDescriptor(16, "og58k_50p_cp_c2_v1", "level1617", "Wave 35 5760x2400 12-Bit Unbinned PAL 50p + FF 3.5K Oversampled 1080p 50/59.94p cpapp")
                    steps += StepDescriptor(19, "og58k_50p_file_c2_v1", "level1920", "Wave 35 5760x2400 PAL 50p + FF 3.5K 1080p 50/59.94p 10-Bit 4:2:2 Encoder")
                }
                labScope120p -> {
                    steps += StepDescriptor(16, "scope120p_cp_c2_v1", "level1617", "Lab R&D Non-Licensed FF 2.40:1 @ 120p/100p cpapp")
                    steps += StepDescriptor(19, "scope120p_file_c2_v1", "level1920", "Lab R&D Non-Licensed 2.40:1 @ 120p/100p Encoder")
                }
                labOg1080Hfr -> {
                    steps += StepDescriptor(16, "og1080_hfr_cp_c2_v1", "level1617", "1080p 3:2 Open Gate @ 50/59.94/100p PAL cpapp")
                    steps += StepDescriptor(19, "og1080_hfr_file_c2_v1", "level1920", "1080p 3:2 Open Gate HFR Encoder")
                }
                labOg1080120p -> {
                    steps += StepDescriptor(16, "og1080_120p_cp_c2_v1", "level1617", "Wave 28 Winner A4 91.4%-FF 1080p 3:2 @ 119.88p/100p cpapp")
                    steps += StepDescriptor(19, "og1080_120p_file_c2_v1", "level1920", "Wave 28 Winner A4 1080p 3:2 120p Encoder")
                }
                labGate3Pal50 -> {
                    steps += StepDescriptor(16, "gate3_pal50_12b_cp_c2_v1", "level1617", "Gate 3 Mode B PAL 50p 12-Bit 2.40:1 cpapp")
                    steps += StepDescriptor(19, "gate3_pal50_12b_file_c2_v1", "level1920", "Gate 3 Mode B PAL 50p 3840x1600 Encoder")
                }
                labOg30p4k -> {
                    steps += StepDescriptor(16, "og30p_4k_cp_c2_v1", "level1617", "Wave 27 FF 4K 3:2 Open Gate @ 29.97p (+20.96 ms) cpapp")
                    steps += StepDescriptor(19, "og30p_4k_file_c2_v1", "level1920", "Wave 27 FF 4K 3:2 Open Gate @ 29.97p Encoder")
                }
                labScope30p12b -> {
                    steps += StepDescriptor(16, "scope30p_12b_cp_c2_v1", "level1617", "Wave 27 12-Bit FF 4K 2.40:1 @ 29.97p (+12.23 ms) cpapp")
                    steps += StepDescriptor(19, "scope30p_12b_file_c2_v1", "level1920", "Wave 27 12-Bit FF 4K 2.40:1 @ 29.97p Encoder")
                }
                labFf60p2f -> steps += FF60P_2F_STEP
                !noFf60p -> steps += FF60P_BASE_STEP
            }
            if (standaloneLab && ModuleToggle.PLAY2560 !in disabledModules) {
                steps += PLAY2560_STEP
                steps += AVDEC_OG_STEP
                if (!noPlayCinema) {
                    steps += AVCAM_ASPECT_COMPAT_STEP
                    steps += PLAY_CINEMA_COMPAT_STEP
                }
            }
            if ((lab6k30pScope || lab58k50p) && ModuleToggle.PLAY57PROXY !in disabledModules) {
                steps += PLAY57PROXY_STEP
            }
            if (ModuleToggle.MARKERS_OG !in disabledModules) {
                steps += MARKERS_OG_STEP
            }
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += DSQMENU_STEP
            }
        }

        // Core ergonomics (11 steps)
        if (ModuleToggle.SHUTTER !in disabledModules) steps += SHUTTER_STEP
        if (ModuleToggle.FX3 !in disabledModules) steps += StepDescriptor(19, "fx3_pack_c2_v3", "level1920", "FX3 + Film Look Pack v3")
        if (ModuleToggle.BIG6 !in disabledModules) steps += StepDescriptor(19, "big6_home_c2_v2", "level1920", "Big6 Home Screen v2")
        if (ModuleToggle.CINEEI !in disabledModules) {
            steps += StepDescriptor(16, "cineei_cp_c2_v1", "level1617", "Dual-CPU Cine EI (cpapp ISO 800/3200)")
            steps += StepDescriptor(19, "cineei_ui_c2_v4", "level1920", "Dual-CPU Cine EI v4 (appFw UI)")
        }
        if (ModuleToggle.MAIN_CTRL !in disabledModules) steps += StepDescriptor(19, "main_control_c2_v2", "level1920", "Main Control Cinema UX v2 + Big6 Touch")
        if (ModuleToggle.SLEEPERS !in disabledModules) steps += StepDescriptor(19, "sleeper_pack_c2_v1", "level1920", "14 Non-Licensed Sleepers Pack")
        if (ModuleToggle.BATTERY !in disabledModules) steps += StepDescriptor(19, "battery_ui_c2_v1", "level1920", "3rd-Party Battery % UI Fix")
        if (ModuleToggle.BIG6_PRO !in disabledModules) steps += StepDescriptor(19, "big6_pro_c2_v1", "level1920", "Big6 Pro UX + Cinema Fn/Keys")
        if (ModuleToggle.CINEMA_PRO !in disabledModules) steps += StepDescriptor(19, "cinema_pro_pack_c2_v1", "level1920", "Cinema Pro Gems Pack (11 unlocks)")
        if (ModuleToggle.FRONTIER !in disabledModules) steps += StepDescriptor(19, "frontier_cinema_c2_v1", "level1920", "Frontier Cinema Pack")

        if (!mode.openGate) {
            if (hevc25) steps += HEVC25_STEP else if (hevc30) steps += HEVC30_STEP
            if (proBitrate) steps += BITRATE_4K_PRO_STEP
        }
        if (precap) {
            steps += StepDescriptor(16, "precap_cp_c2_v1", "level1617", "Experimental Pre-Capture (cpapp RAM)")
            steps += StepDescriptor(19, "precap_ui_c2_v1", "level1920", "Experimental Pre-Capture (appFw UI)")
        }

        // Wave 27 Cinema Lab tail (exact apply_a7cii_suite.py order)
        if (ModuleToggle.MLUT_RAM !in disabledModules) {
            steps += StepDescriptor(37, "mlut_ram_c2_v1", "level3638", "11-Stock Spectral 3D MLUTs v4 + 16-Slot Volatile Pool")
        }
        if (ModuleToggle.FOCUS_RACK !in disabledModules) {
            steps += StepDescriptor(37, "focus_rack_c2_v1", "level3638", "Focus Rack A<->B + Hyperfocal Lock + AF Limiter A-B")
        }
        if (ModuleToggle.FRAME_GUIDES !in disabledModules) {
            steps += StepDescriptor(37, "frame_guides_c2_v1", "level3638", "12 Dual-Aspect Frame Guides + 23 Composition Grids")
        }
        if (ModuleToggle.SCOPES !in disabledModules) {
            steps += SCOPE_OSD_STEP
        }
        if (ModuleToggle.XPAN !in disabledModules) {
            steps += StepDescriptor(16, "xpan_cp_c2_v1", "level1617", "XPAN 65:24 & 2.35:1 Pano Crop (cpapp)")
            when {
                labWakeHealActive() -> steps += StepDescriptor(37, "cp_wake_heal_lab_c2_v1", "level3638", "Wave 30 Universal Lab Suspend-to-RAM CP Wake-Heal (0 NAND)")
                wakeHealFamily() == TvFamily.NTSC -> steps += StepDescriptor(37, "cp_wake_heal_c2_v1", "level3638", "Proven No-Battery-Pull CP Wake-Heal (NTSC Gate 2G, 911 ms)")
                wakeHealFamily() == TvFamily.PAL -> steps += StepDescriptor(37, "cp_wake_heal_pal_c2_v1", "level3638", "Proven No-Battery-Pull CP Wake-Heal (PAL Gate 1)")
            }
            steps += StepDescriptor(37, "xpan_stills_c2_v1", "level3638", "XPAN Pano Menu + Cinema Telemetry Pro HUD")
        }
        if (ModuleToggle.FILM_ROLLS !in disabledModules) {
            steps += StepDescriptor(37, "film_rolls_c2_v1", "level3638", "12 Live Photochemical Film Rolls (>3x Faster 61 KB Bulk Switching)")
        }
        if (ModuleToggle.STILLS_FX !in disabledModules) {
            steps += StepDescriptor(37, "stills_fx_c2_v1", "level3638", "Direct-DCT 35mm Grain, NEON Halation & 33 MP Double Exposure")
        }
        if (ModuleToggle.PIXEL_SHIFT !in disabledModules) {
            steps += StepDescriptor(37, "pixel_shift_c2_v1", "level3638", "Zero-NVRAM Pixel Shift Multi Shooting (4/16-Shot, MID 0x130)")
        }
        if (!noFf60p && !standaloneLab && (mode == SuiteMode.OG_MULTI || mode == SuiteMode.MENUS_ONLY || labFf60p2f || labPal50Ff)) {
            steps += StepDescriptor(37, "ff60p_menu_c2_v1", "level3638", "Live In-Camera FF 4K 60p Switcher")
        }
        if (ModuleToggle.SD_SPEED_UNLOCK !in disabledModules) {
            steps += StepDescriptor(19, "sd_speed_unlock_c2_v1", "level1920", "SD UHS-I / V30 / V60 / V90 Speed Class Unlock")
        }
        if (ModuleToggle.DIGITAL_SLATE !in disabledModules) {
            steps += StepDescriptor(37, "digital_slate_c2_v1", "level3638", "Digital TC Slate + SD Speed Bench & Shutter-Close Guard (Slot #16)")
        }
        if (ModuleToggle.LCD_D65_CAL !in disabledModules) {
            steps += StepDescriptor(37, "lcd_d65_cal_c2_v1", "level3638", "Rear LCD D65 Studio & Warm Cinema Calibration (Slot #17)")
        }
        if (ModuleToggle.PRECAP_TIMESHIFT !in disabledModules && !precap) {
            steps += StepDescriptor(16, "precap_ts_cp_c2_v1", "level1617", "Wave 45 Zero-BKID Pre-Capture Timeshift CP Hook (0x00115880)")
            steps += StepDescriptor(37, "precap_timeshift_c2_v1", "level3638", "Native CP Pre-Capture Timeshift 0.3s..1.0s (Slot #18)")
        }
        if (ModuleToggle.EVF_AUTO_DEBOUNCE !in disabledModules) {
            steps += StepDescriptor(19, "evf_auto_debounce_cave_c2_v1", "level1920", "EVF Anti-Chest Debounce AP RX Cave")
            steps += StepDescriptor(37, "evf_auto_debounce_c2_v1", "level3638", "EVF Anti-Chest Debounce + LCD-Only Lock Menu (Slot #19)")
        }
        if (ModuleToggle.PROXY_AUTOGATE !in disabledModules) {
            steps += StepDescriptor(19, "proxy_autogate_c2_v1", "level1920", "Wave 32.1 Smart Proxy Auto-Gate + ExcMgr INT_MIN Resume Guard")
        }
        if (afSpot) {
            steps += StepDescriptor(16, "af_spot_custom_cp_c2_v1", "level1617", "Opt-In Custom Spot AF Box XS/XL & Cinema Bars CP Hooks")
            steps += StepDescriptor(19, "af_spot_custom_reticle_c2_v1", "level1920", "Opt-In Custom Spot AF Reticle AP RX Cave")
            steps += StepDescriptor(37, "af_spot_custom_c2_v1", "level3638", "Opt-In Custom Spot AF Box XS/XL & Cinema Bars Menu (Slot #20)")
        }
        if (ModuleToggle.CINEMA_TEXTURES !in disabledModules) {
            steps += StepDescriptor(37, "cinema_textures_c2_v1", "level3638", "ARRI-Style Optical Cinema Textures (Slot #21)")
        }
        if (ModuleToggle.ASTRO_MACRO_LAB !in disabledModules) {
            steps += StepDescriptor(37, "astro_macro_lab_c2_v1", "level3638", "Astro & Macro Lab (>30s Bulb + DoF Focus Stacker + Star HFR, Slot #22)")
        }
        if (ModuleToggle.FILM_FX_LIVE !in disabledModules) {
            steps += StepDescriptor(37, "film_fx_live_c2_v1", "level3638", "Live Film FX (NEON Halation & 35mm Grain Preview, 7 Presets, 0 B Cave, Slot #23)")
        }
        if (ModuleToggle.MOTION_LAB !in disabledModules) {
            steps += StepDescriptor(37, "motion_lab_c2_v1", "level3638", "Motion & Time Lab (Smooth Reflection NEON Stacker + Holy-Grail + HyperTL, Slot #25)")
        }
        if (ModuleToggle.RAW_STACK !in disabledModules) {
            steps += StepDescriptor(37, "raw_stack_c2_v1", "level3638", "14-Bit Computational RAW Stack NR + CinemaDNG 1.4 (4/8/16f ARM64 NEON, G02 #14)")
        }
        if (ModuleToggle.GHOST_OVERLAY !in disabledModules) {
            steps += StepDescriptor(37, "ghost_overlay_c2_v1", "level3638", "Wave 30 Continuity Ghost / Onion-Skin + Live Spot IRE Meter (ARM64 NEON, G02 #15)")
        }
        if (ModuleToggle.PRO_AUDIO_LAB !in disabledModules) {
            steps += StepDescriptor(37, "pro_audio_lab_c2_v1", "level3638", "Wave 31 Pro Audio Lab (VU + Phase + Scope + 1 kHz + SMPTE LTC, G02 #16)")
        }
        if (ModuleToggle.CINEMA_VITALS !in disabledModules) {
            steps += StepDescriptor(37, "cinema_vitals_c2_v1", "level3638", "Wave 31 Cinema Vitals HUD + 48°C Thermal Shield + Black Box (G02 #17)")
        }
        if (ModuleToggle.CINE_FIZ !in disabledModules) {
            steps += StepDescriptor(37, "cine_fiz_cue_c2_v1", "level3638", "Wave 31 4-Point Programmable Cinema FIZ Focus Cue Sequencer (G02 #18)")
        }
        if (ModuleToggle.SESSION_SNAP !in disabledModules) {
            steps += StepDescriptor(37, "session_snap_c2_v1", "level3638", "Wave 31 SD-Card Session Snapshot Quick Save / Restore (G01 #14)")
        }
        if (ModuleToggle.HW_CTRL !in disabledModules) {
            steps += StepDescriptor(37, "hw_cinema_ctrl_c2_v1", "level3638", "Wave 32 Hardware Cinema Control (Tally LED, Hybrid Shutter, Thermal Dim, 120 Hz EVF, G01 #15)")
        }
        if (ModuleToggle.VERTICAL_NTSC !in disabledModules) {
            steps += StepDescriptor(37, "vertical_ntsc_c2_v1", "level3638", "Wave 32 Native Vertical Display (0 NVRAM) & Skip NTSC/PAL Wake Popup")
        }
        if (ModuleToggle.REC_MAG !in disabledModules) {
            steps += StepDescriptor(19, "rec_mag_c2_v1", "level1920", "Wave 43 Live Focus Magnifier During Movie REC (avail_697 cave, G01 #17)")
        }
        if (forceEnglish) {
            steps += StepDescriptor(37, "lang_force_en_c2_v1", "level3638", "Wave 31 All-34 Language Unlock + Force-English (JP/KR/CN -> EN, RAM only)")
        } else if (unlockLang) {
            steps += StepDescriptor(37, "lang_unlock_c2_v1", "level3638", "Wave 31 All-34 Language Unlock for JP/KR/CN Bodies (RAM only)")
        }
        if (imolaMaster) {
            steps += StepDescriptor(19, "imola_cinema_master_c2_v1", "level1920", "Opt-In Imola2 Cinema Master (SM_NONE flat 16x16 + SAO=0 + DBF=-6)")
        } else if (tuneGrain) {
            steps += StepDescriptor(19, "imola_tune_grain_c2_v1", "level1920", "Opt-In Imola2 --tune-grain (HevcSaoMode=0, DbfAlpha/Beta=-6)")
        }
        if (btMic || btEarbudMic || btA2dp || usbMic || tcJamsync) {
            steps += StepDescriptor(19, "avcam_bt_audio_c2_v1", "level1920", "Shared av-cam 48 kHz LPCM BTAB Audio Ring Bridge (0 B cave)")
        }
        if (btMic) {
            steps += StepDescriptor(37, "bt_mic_c2_v1", "level3638", "Opt-In Camera-Side BT Wireless Mic Menu & BSA SPP Daemon (Slot #24)")
        }
        if (btA2dp) {
            steps += StepDescriptor(37, "bt_a2dp_mon_c2_v1", "level3638", "Opt-In Wave 35 Wireless Bluetooth A2DP Headphone Monitoring (48 kHz Stereo SBC)")
        }
        if (btEarbudMic) {
            steps += StepDescriptor(37, "bt_earbud_mic_c2_v1", "level3638", "Opt-In Wave 36 Direct Bluetooth Earbuds Mic (HFP/mSBC 16->48 kHz BTAB)")
        }
        if (fieldTriggers) {
            steps += StepDescriptor(37, "field_triggers_c2_v1", "level3638", "Opt-In Wave 36 Optical Motion & Acoustic Clap/Snap Field Triggers")
        }
        if (vintageLens) {
            steps += StepDescriptor(37, "vintage_lens_c2_v1", "level3638", "Opt-In Wave 36 Vintage Manual Lens Profiles (SD LENSES.CFG + IBIS)")
        }
        if (wifiGallery) {
            steps += StepDescriptor(37, "wifi_gallery_c2_v1", "level3638", "Opt-In Wave 36 In-Camera Wi-Fi Instant Photo Gallery & Web Server")
        }
        if (appleLivePhoto) {
            steps += StepDescriptor(37, "apple_live_photo_c2_v1", "level3638", "Opt-In Wave 37 Live Photos (3 s MJPEG .MOV + UUID JPEG)")
        }
        if (faceAfBurst) {
            steps += StepDescriptor(37, "face_af_burst_c2_v1", "level3638", "Opt-In Wave 37 Face-Only Video AF Hold + Smart Burst Buffer Throttle")
        }
        if (melaninLab) {
            steps += StepDescriptor(37, "melanin_tone_c2_v1", "level3638", "Opt-In Wave 38 Real-Tone Melanin Cinema Lab (MST 1-10 False Color + 4 Spectral MLUTs + Spot Meter)")
        }
        if (afPro) {
            steps += StepDescriptor(37, "af_pro_tune_c2_v1", "level3638", "Opt-In Wave 38 AF Pro & Melanin-Safe Face AE Tuning + Dual-Read Lock Telemetry")
        }
        if (usbMic) {
            steps += StepDescriptor(37, "usb_audio_mic_c2_v1", "level3638", "Opt-In Wave 39 Direct USB-C UAC2 Microphone Input (ALSA -> 48 kHz BTAB)")
        }
        if (qrLabs) {
            steps += StepDescriptor(37, "qr_labs_c2_v1", "level3638", "Opt-In Wave 39 Optical QR Labs Config, Sub-Frame Timecode Sync & Crew QR")
        }
        if (srtMonitor) {
            steps += StepDescriptor(37, "srt_stream_c2_v1", "level3638", "Opt-In Wave 39 Wi-Fi Director Monitor (AES-128 SRT + PIN HTTP MJPEG)")
        }
        if (anamorphicIbis) {
            steps += StepDescriptor(37, "anamorphic_ibis_c2_v1", "level3638", "Opt-In Wave 39 True Anamorphic IBIS Axis Scaling (1.33x-2.0x + Vertiscope)")
        }
        if (tcJamsync) {
            steps += StepDescriptor(37, "tc_jamsync_c2_v1", "level3638", "Opt-In Wave 43 Dual-Mode Studio Timecode Jam-Sync (3.5 mm LTC + LAN UDP :9042 + TOD RTC, G04 #15)")
        }
        if (freedVp) {
            steps += StepDescriptor(37, "freed_vp_c2_v1", "level3638", "Opt-In Wave 43 Native FreeD D1 60 Hz Virtual Production + SMPTE RIS camdkit JSON (G04 #16)")
        }
        if (midiFiz) {
            steps += StepDescriptor(37, "midi_fiz_c2_v1", "level3638", "Opt-In Wave 43 Zero-Motor USB-C MIDI / HID Cinema FIZ (G04 #17)")
        }
        if (instaxPrint) {
            steps += StepDescriptor(37, "instax_print_c2_v1", "level3638", "Opt-In Wave 44 Direct Bluetooth Instax Link Instant Printer (Mini / Square / Wide, libbsa.so BLE GATT, G04 #18)")
        }
        if (ModuleToggle.CINEMA_LAB !in disabledModules) {
            steps += StepDescriptor(19, "cinema_lab_c2_v1", "level1920", "Dedicated 4-Group 'Cinema Lab' Hub Static Tables (61 Tools)")
            steps += StepDescriptor(37, "cinema_lab_label_c2_v1", "level3638", "'Cinema Lab' Hub ASLR Child Pointers & Runtime Labels")
        }
        if (ModuleToggle.FILM_RECIPES !in disabledModules) {
            steps += StepDescriptor(37, "film_recipes_c2_v1", "level3638", "9 Atomic Fuji/Leica/Kodak Film Recipes")
        }

        return steps
    }

    companion object {
        const val APP_VERSION = "47.1"

        private val DMM_STEP = StepDescriptor(13, "dmmwb4688_c2_v1", "level1314", "DMM raw write buffer height (4688)")
        private val SHUTTER_STEP = StepDescriptor(19, "shutter_dial_c2_v22", "level1920", "Shutter Angle v22 post-cpapp closed-loop sync")
        private val HEVC25_STEP = StepDescriptor(19, "hevc25_c2_v1", "level1920", "PAL 25p XAVC S 4K -> 10-bit 4:2:2 HEVC")
        private val HEVC30_STEP = StepDescriptor(19, "hevc25_c2_v1", "level1920", "NTSC 30p (29.97p) XAVC S 4K -> 10-bit 4:2:2 HEVC")
        private val BITRATE_4K_PRO_STEP = StepDescriptor(19, "bitrate_4k_pro_c2_v1", "level1920", "High-Bitrate 4K (200M/280M/150M)")
        private val SCOPE_OSD_STEP = StepDescriptor(37, "scope_osd_c2_v1", "level3638", "11-Mode NEON Cinema Scopes v4.1 (3-IPC persistent DMM scope_dmm_yield, EL Zone + Astro + Auto-ETTR)")
        private val EVFFILL_STEP = StepDescriptor(16, "evffill_c2_v1", "level1617", "Universal EVF/LCD/HDMI De-Squeeze scaler (cpapp)")
        private val FOCUSMAP_OG_STEP = StepDescriptor(16, "focusmap_og_c2_v1", "level1617", "Sony Native Focus Map 45/45 Open Gate Fix (cpapp 0x00a45344)")
        private val MARKERS_OG_STEP = StepDescriptor(19, "markers_og_c2_v1", "level1920", "Full Open Gate 3:2 & CinemaScope 2.4:1 Sony Shooting Markers & free Grid Lines 1..4")
        private val DSQMENU_STEP = StepDescriptor(37, "dsqmenu_c2_v2", "level3638", "Universal Anamorphic De-Squeeze menu (Off, 1.33x..2.0x, V)")
        private val FF60P_2F_STEP = StepDescriptor(16, "ff60p_2f_8lane_c2_v1", "level1617", "Gate 2G v2 100% FF 4K 50p/60p (8-Lane Native 0x0821)")
        private val FF60P_BASE_STEP = StepDescriptor(16, "ff60p_base_c2_v1", "level1617", "Gate 1 Proven 12-Bit Uncropped FF 4K 60p Baseline")
        private val PLAY2560_STEP = StepDescriptor(19, "play2560_c2_v2", "level1920", "All-OG 4K/5.7K/6.9K + 1080p playback gates")
        private val AVDEC_OG_STEP = StepDescriptor(19, "avdec_og_c2_v2", "level1920", "Imola2 native playback + 90-vsync underflow grace (VIPT)")
        private val AVCAM_ASPECT_COMPAT_STEP = StepDescriptor(19, "avcam_aspect_compat_c2_v1", "level1920", "av-cam Cinema Aspect Compat (VIPT)")
        private val PLAY57PROXY_STEP = StepDescriptor(19, "play57proxy_c2_v2", "level1920", ">4K Proxy Playback Redirect v2")
        private val PLAY_CINEMA_COMPAT_STEP = StepDescriptor(19, "play_cinema_compat_c2_v1", "level1920", "libmpr 24.000p / 2.40:1 / Pro-BR Playback Compat")
    }
}

/**
 * Parses a user-supplied pins.json inside their locally built SAF module folder.
 *
 * Expected format:
 *   {
 *     "pins": {
 *       "13:dmmwb4688_c2_v1": "<64-hex-sha256>",
 *       "19:shutter_dial_c2_v22": "<64-hex-sha256>"
 *     }
 *   }
 */
data class PinManifest(
    val pins: Map<String, String>,
) {
    fun expectedSha256(step: StepDescriptor): String? = pins[step.pinKey]

    fun allKnownHashes(): Set<String> = pins.values.toSet()

    companion object {
        private val HEX64 = Regex("^[0-9a-fA-F]{64}$")
        private const val EXPECTED_MODEL = "ILCE-7CM2"
        private const val EXPECTED_FIRMWARE = "2.01"

        private class JsonNumber(val raw: String)

        private class StrictJsonParser(private val src: String) {
            private var pos = 0

            fun parseRootObject(): Map<String, Any?> {
                skipWs()
                if (pos >= src.length || src[pos] != '{') {
                    throw IllegalArgumentException("Malformed pins.json: root must be a JSON object.")
                }
                val obj = parseObject()
                skipWs()
                if (pos != src.length) {
                    throw IllegalArgumentException("Malformed pins.json: unexpected trailing content at offset $pos.")
                }
                return obj
            }

            private fun skipWs() {
                while (pos < src.length && src[pos] in " \t\r\n") pos++
            }

            private fun parseValue(): Any? {
                skipWs()
                if (pos >= src.length) throw IllegalArgumentException("Malformed pins.json: unexpected end of input.")
                return when (src[pos]) {
                    '{' -> parseObject()
                    '[' -> parseArray()
                    '"' -> parseString()
                    't' -> expectLiteral("true", true)
                    'f' -> expectLiteral("false", false)
                    'n' -> expectLiteral("null", null)
                    '-', in '0'..'9' -> parseNumber()
                    else -> throw IllegalArgumentException("Malformed pins.json: unexpected character '${src[pos]}' at offset $pos.")
                }
            }

            private fun expectLiteral(lit: String, value: Any?): Any? {
                if (!src.startsWith(lit, pos)) {
                    throw IllegalArgumentException("Malformed pins.json: invalid literal at offset $pos.")
                }
                pos += lit.length
                return value
            }

            private fun parseObject(): Map<String, Any?> {
                pos++ // '{'
                val out = LinkedHashMap<String, Any?>()
                skipWs()
                if (pos < src.length && src[pos] == '}') {
                    pos++
                    return out
                }
                while (true) {
                    skipWs()
                    if (pos >= src.length || src[pos] != '"') {
                        throw IllegalArgumentException("Malformed pins.json: expected string key at offset $pos.")
                    }
                    val key = parseString()
                    if (out.containsKey(key)) {
                        throw IllegalArgumentException("Malformed pins.json: duplicate key '$key'.")
                    }
                    skipWs()
                    if (pos >= src.length || src[pos] != ':') {
                        throw IllegalArgumentException("Malformed pins.json: expected ':' after key '$key'.")
                    }
                    pos++
                    out[key] = parseValue()
                    skipWs()
                    if (pos >= src.length) {
                        throw IllegalArgumentException("Malformed pins.json: unterminated object.")
                    }
                    when (src[pos]) {
                        ',' -> pos++
                        '}' -> {
                            pos++
                            return out
                        }
                        else -> throw IllegalArgumentException("Malformed pins.json: expected ',' or '}' at offset $pos.")
                    }
                }
            }

            private fun parseArray(): List<Any?> {
                pos++ // '['
                val out = ArrayList<Any?>()
                skipWs()
                if (pos < src.length && src[pos] == ']') {
                    pos++
                    return out
                }
                while (true) {
                    out.add(parseValue())
                    skipWs()
                    if (pos >= src.length) {
                        throw IllegalArgumentException("Malformed pins.json: unterminated array.")
                    }
                    when (src[pos]) {
                        ',' -> pos++
                        ']' -> {
                            pos++
                            return out
                        }
                        else -> throw IllegalArgumentException("Malformed pins.json: expected ',' or ']' at offset $pos.")
                    }
                }
            }

            private fun parseString(): String {
                pos++ // '"'
                val sb = StringBuilder()
                while (pos < src.length) {
                    val c = src[pos++]
                    if (c == '"') return sb.toString()
                    if (c.code < 0x20) {
                        throw IllegalArgumentException("Malformed pins.json: unescaped control character in string.")
                    }
                    if (c == '\\') {
                        if (pos >= src.length) throw IllegalArgumentException("Malformed pins.json: truncated string escape.")
                        when (val esc = src[pos++]) {
                            '"', '\\', '/' -> sb.append(esc)
                            'b' -> sb.append('\b')
                            'f' -> sb.append('\u000C')
                            'n' -> sb.append('\n')
                            'r' -> sb.append('\r')
                            't' -> sb.append('\t')
                            'u' -> {
                                if (pos + 4 > src.length) {
                                    throw IllegalArgumentException("Malformed pins.json: truncated \\u escape.")
                                }
                                val hex = src.substring(pos, pos + 4)
                                val code = hex.toIntOrNull(16)
                                    ?: throw IllegalArgumentException("Malformed pins.json: invalid \\u$hex escape.")
                                sb.append(code.toChar())
                                pos += 4
                            }
                            else -> throw IllegalArgumentException("Malformed pins.json: invalid escape '\\$esc'.")
                        }
                    } else {
                        sb.append(c)
                    }
                }
                throw IllegalArgumentException("Malformed pins.json: unterminated string.")
            }

            private fun parseNumber(): JsonNumber {
                val start = pos
                if (src[pos] == '-') pos++
                if (pos >= src.length || src[pos] !in '0'..'9') {
                    throw IllegalArgumentException("Malformed pins.json: invalid number at offset $start.")
                }
                if (src[pos] == '0') {
                    pos++
                } else {
                    while (pos < src.length && src[pos] in '0'..'9') pos++
                }
                if (pos < src.length && src[pos] == '.') {
                    pos++
                    if (pos >= src.length || src[pos] !in '0'..'9') {
                        throw IllegalArgumentException("Malformed pins.json: invalid fraction at offset $start.")
                    }
                    while (pos < src.length && src[pos] in '0'..'9') pos++
                }
                if (pos < src.length && (src[pos] == 'e' || src[pos] == 'E')) {
                    pos++
                    if (pos < src.length && (src[pos] == '+' || src[pos] == '-')) pos++
                    if (pos >= src.length || src[pos] !in '0'..'9') {
                        throw IllegalArgumentException("Malformed pins.json: invalid exponent at offset $start.")
                    }
                    while (pos < src.length && src[pos] in '0'..'9') pos++
                }
                return JsonNumber(src.substring(start, pos))
            }
        }

        @Suppress("UNCHECKED_CAST")
        fun parse(jsonText: String): PinManifest {
            val trimmed = jsonText.trim()
            if (trimmed.isEmpty()) {
                throw IllegalArgumentException("pins.json is empty.")
            }
            val root = StrictJsonParser(trimmed).parseRootObject()
            if (root.containsKey("model")) {
                val model = root["model"] as? String
                if (model == null || model.trim() != EXPECTED_MODEL) {
                    throw IllegalArgumentException("Unsupported pins.json model '$model'; expected '$EXPECTED_MODEL'.")
                }
            }
            if (root.containsKey("firmware")) {
                val fw = root["firmware"] as? String
                if (fw == null || fw.trim() != EXPECTED_FIRMWARE) {
                    throw IllegalArgumentException("Unsupported pins.json firmware '$fw'; expected '$EXPECTED_FIRMWARE'.")
                }
            }
            val hasPinsWrapper = root.containsKey("pins")
            val pinsObj: Map<String, Any?> = if (hasPinsWrapper) {
                (root["pins"] as? Map<String, Any?>)
                    ?: throw IllegalArgumentException("Malformed pins.json: 'pins' field must be a JSON object.")
            } else {
                root
            }
            val map = LinkedHashMap<String, String>()
            for ((key, rawVal) in pinsObj) {
                if (!hasPinsWrapper && (key == "model" || key == "firmware" || key == "notes")) {
                    continue
                }
                if (key.isBlank()) {
                    throw IllegalArgumentException("Malformed pins.json: blank pin key.")
                }
                if (rawVal !is String) {
                    throw IllegalArgumentException(
                        "Malformed SHA-256 pin for '$key' in pins.json: expected 64-hex string."
                    )
                }
                val rawHash = rawVal.trim().lowercase()
                if (!HEX64.matches(rawHash)) {
                    throw IllegalArgumentException(
                        "Malformed SHA-256 pin for '$key' in pins.json: must be exactly 64 hex characters."
                    )
                }
                map[key] = rawHash
            }
            if (map.isEmpty()) {
                throw IllegalArgumentException("pins.json contains no valid 64-hex SHA-256 entries.")
            }
            return PinManifest(map)
        }

        fun sha256Hex(data: ByteArray): String {
            val digest = MessageDigest.getInstance("SHA-256").digest(data)
            return digest.joinToString("") { "%02x".format(it) }
        }
    }
}
