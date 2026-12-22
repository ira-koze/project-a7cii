package org.a7ciiresearch.loader.model

import org.json.JSONObject
import java.security.MessageDigest

/**
 * Mirrors tools/apply_a7cii_suite.py modes, options, and step ordering for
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
        title = "6-Mode Open Gate Switcher (Recommended)",
        raster = "Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1",
        aspect = "Live Menu",
        palOnly = false,
        openGate = true,
        summary = "Live MENU > Shooting > Image Quality/Rec > Open Gate 6-mode switcher (Off 16:9, 4K 3:2, 4K 2.4:1 3840x1600, 5.7K 3:2, 5.7K 2.4:1, 6.9K 2.4:1 @ 24p/25p; centered 1:1 2.4:1 crop; boots 4K 3:2; auto-safe 30/50/60/120p & S&Q). Natively includes 4K Pro Bitrate (200M L5.2 / 280M / 150M), 5.7K/6.9K 300M & 190M and stock 16M 10-bit HEVC L4.1 Proxy.",
        playbackNote = "Native 4K 3:2 / 4K 2.4:1 / 1080p 3:2 playback (incl. XAVC S-I + 90-vsync 1.5s underflow grace) + automatic Proxy Playback Redirect v2 (Cave 2 cross-codec reopen + 720p 24p fix + zero-wedge No-Proxy recovery) & per-clip 2.4:1/3:2/16:9 aspect ratio for 5.7K & 6.9K.",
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
        title = "Menus, Scopes & Sleepers Only",
        raster = "Stock 16:9",
        aspect = "16:9",
        palOnly = false,
        openGate = false,
        summary = "Shutter Angle v22, Dual-CPU Cine EI v4, FX3 Pack v3, Big6, Main Control v2, Universal EVF/LCD/HDMI De-Squeeze, Focus Map Open Gate Fix, Full Open Gate/CinemaScope Shooting Markers & Grid Lines, Sleepers, Battery % Fix, Cinema Pro Gems, Frontier Pack, Live Hardware Scopes OSD, Film Rolls, XPan & Stills Film FX (stock 16:9).",
        playbackNote = "100% stock video recording & playback (supports --pro-bitrate & --hevc25/--hevc30).",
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
    NTSC("NTSC (24p)"),
    PAL("PAL (25p)"),
}

enum class ModuleToggle(
    val key: String,
    val label: String,
    val openGateOnly: Boolean = false,
    val stepWeight: Int = 1,
) {
    SHUTTER("shutter", "Shutter Angle v22"),
    CINEEI("cineei", "Dual-CPU True Cine EI v4", stepWeight = 2),
    FX3("fx3", "FX3 + Film Look Pack v3"),
    BIG6("big6", "Big6 Home Screen v2"),
    BIG6_PRO("big6_pro", "Big6 Pro UX"),
    MAIN_CTRL("main_ctrl", "Main Control Cinema UX v2"),
    DSQ("dsq", "Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)", stepWeight = 2),
    FOCUSMAP_OG("focusmap_og", "Focus Map 45/45 Open Gate Fix"),
    MARKERS_OG("markers_og", "Full Open Gate & CinemaScope Markers + Grid Lines"),
    SLEEPERS("sleepers", "14 Non-Licensed Sleepers"),
    BATTERY("battery", "3rd-Party Battery % Fix"),
    CINEMA_PRO("cinema_pro", "Cinema Pro Gems Pack"),
    FRONTIER("frontier", "Frontier Cinema Pack"),
    SCOPES("scopes", "6-Mode Zero-Ghosting NEON Cinema Scopes OSD"),
    FILM_ROLLS("film_rolls", "Film Rolls (Photochemical Engine v2, Photo==Movie)"),
    XPAN("xpan", "XPan / Pano Crop (65:24 & 2.35:1) + 60 fps OSD Toasts", stepWeight = 2),
    STILLS_FX("stills_fx", "Stills Film FX (Direct DCT Grain / NEON Halation / Double Exp)"),
    PLAY2560("play2560", "All-OG 4K/5.7K/6.9K + 1080p Native Playback", openGateOnly = true, stepWeight = 2),
    PLAY57PROXY("play57proxy", ">4K Proxy Redirect, Cross-Codec Reopen & Aspect Bridge v2", openGateOnly = true),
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
    val disabledModules: Set<ModuleToggle> = emptySet(),
) {
    fun effectiveFamily(): TvFamily =
        if (mode.palOnly || family == TvFamily.PAL) TvFamily.PAL else TvFamily.NTSC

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

    /** Non-fatal advisories mirroring apply_a7cii_suite.py WARNING lines (never block a run). */
    fun warnings(): List<String> {
        if (mode == SuiteMode.SHUTTER_ONLY) return emptyList()
        val out = mutableListOf<String>()
        if (ModuleToggle.FX3 in disabledModules && ModuleToggle.FILM_ROLLS !in disabledModules) {
            out += "WARNING: --no-fx3 without --no-film-rolls: film rolls' FL2/FL3 slots are unreachable from the Creative Look menu (FL2/FL3 rows are unlocked by fx3_pack_c2_v3); the other 4 slots still work."
        }
        return out
    }

    /**
     * Produces the ordered one-session step plan matching tools/apply_a7cii_suite.py.
     */
    fun buildSteps(): List<StepDescriptor> {
        val eff = effectiveFamily()
        val isPal = eff == TvFamily.PAL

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
                        if (isPal) "og_multi_cp_pal_c2_v1" else "og_multi_cp_c2_v1",
                        "level1617",
                        "Unified 4-Mode Auto-Safe cpapp (${eff.name}): live Off/4K/5.7K/6.9K",
                    )
                    steps += StepDescriptor(
                        19,
                        if (isPal) "og_multi_file_pal_c2_v1" else "og_multi_file_c2_v1",
                        "level1920",
                        "Unified 4-Mode Auto-Safe encoder + MP4 (${eff.name}): live Off/4K/5.7K/6.9K",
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
            if (ModuleToggle.MARKERS_OG !in disabledModules) {
                steps += MARKERS_OG_STEP
            }

            if (ModuleToggle.PLAY2560 !in disabledModules) {
                steps += StepDescriptor(19, "play2560_c2_v2", "level1920", "4K + 1080p 3:2 level_idc + libmpr playback")
                steps += StepDescriptor(19, "avdec_og_c2_v2", "level1920", "Imola2 native 4K/1080p 3:2 decoder + 90-vsync underflow grace (VIPT)")
            }
            if (ModuleToggle.PLAY57PROXY !in disabledModules) {
                steps += StepDescriptor(19, "play57proxy_c2_v2", "level1920", ">4K Proxy Playback Redirect v2")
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
            // Wave 10: dsqmenu_c2_v2 takes dsqmenu_c2_v1's slot (evffill_c2_v1 already inserted after lcdfill_c2_v2)
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += DSQMENU_STEP
            }
            if (mode == SuiteMode.OG_MULTI) {
                steps += StepDescriptor(
                    37,
                    if (isPal) "og_menu_pal_c2_v1" else "og_menu_c2_v1",
                    "level3638",
                    "Live In-Camera 6-Mode Open Gate Switcher Menu (${eff.name}): Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 + Stills Fn/Custom Key",
                )
            }
        } else {
            // menus-only: universal de-squeeze & Focus Map fix first (works in Stills + stock 16:9 Movie)
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += EVFFILL_STEP
            }
            if (ModuleToggle.FOCUSMAP_OG !in disabledModules) {
                steps += FOCUSMAP_OG_STEP
            }
            if (ModuleToggle.MARKERS_OG !in disabledModules) {
                steps += MARKERS_OG_STEP
            }
            if (ModuleToggle.DSQ !in disabledModules) {
                steps += DSQMENU_STEP
            }
        }

        if (ModuleToggle.SHUTTER !in disabledModules) {
            steps += SHUTTER_STEP
        }
        if (ModuleToggle.FX3 !in disabledModules) {
            steps += StepDescriptor(19, "fx3_pack_c2_v3", "level1920", "FX3 + Film Look Pack v3")
        }
        if (ModuleToggle.BIG6 !in disabledModules) {
            steps += StepDescriptor(19, "big6_home_c2_v2", "level1920", "Big6 Home Screen v2")
        }
        if (ModuleToggle.CINEEI !in disabledModules) {
            steps += StepDescriptor(16, "cineei_cp_c2_v1", "level1617", "Dual-CPU Cine EI (cpapp ISO 800/3200)")
            steps += StepDescriptor(19, "cineei_ui_c2_v4", "level1920", "Dual-CPU Cine EI v4 (appFw UI)")
        }
        if (ModuleToggle.MAIN_CTRL !in disabledModules) {
            steps += StepDescriptor(19, "main_control_c2_v2", "level1920", "Main Control Cinema UX v2 + Big6 Touch")
        }
        if (ModuleToggle.SLEEPERS !in disabledModules) {
            steps += StepDescriptor(19, "sleeper_pack_c2_v1", "level1920", "14 Non-Licensed Sleepers Pack")
        }
        if (ModuleToggle.BATTERY !in disabledModules) {
            steps += StepDescriptor(19, "battery_ui_c2_v1", "level1920", "3rd-Party Battery % UI Fix")
        }
        if (ModuleToggle.BIG6_PRO !in disabledModules) {
            steps += StepDescriptor(19, "big6_pro_c2_v1", "level1920", "Big6 Pro UX + Cinema Fn/Keys")
        }
        if (ModuleToggle.CINEMA_PRO !in disabledModules) {
            steps += StepDescriptor(19, "cinema_pro_pack_c2_v1", "level1920", "Cinema Pro Gems Pack (11 unlocks)")
        }
        if (ModuleToggle.FRONTIER !in disabledModules) {
            steps += StepDescriptor(19, "frontier_cinema_c2_v1", "level1920", "Frontier Cinema Pack (Bright Mon Mag, S1/S2 Hold, Audio Level, 20s)")
        }
        // Match apply_a7cii_suite.py menus-only ordering (hevc25/hevc30 + pro-bitrate after frontier, then scope_osd, then the Wave 10 stills trio)
        if (!mode.openGate) {
            if (hevc25) {
                steps += HEVC25_STEP
            } else if (hevc30) {
                steps += HEVC30_STEP
            }
            if (proBitrate) {
                steps += BITRATE_4K_PRO_STEP
            }
        }
        if (precap) {
            steps += StepDescriptor(16, "precap_cp_c2_v1", "level1617", "Experimental Pre-Capture (cpapp RAM)")
            steps += StepDescriptor(19, "precap_ui_c2_v1", "level1920", "Experimental Pre-Capture (appFw UI)")
        }
        if (ModuleToggle.SCOPES !in disabledModules) {
            steps += SCOPE_OSD_STEP
        }
        // Wave 10 stills trio always comes LAST (after scope_osd) in every mode
        if (ModuleToggle.FILM_ROLLS !in disabledModules) {
            steps += StepDescriptor(37, "film_rolls_c2_v1", "level3638", "Film Rolls (Creative Look slots)")
        }
        if (ModuleToggle.XPAN !in disabledModules) {
            steps += StepDescriptor(16, "xpan_cp_c2_v1", "level1617", "XPan 65:24 (cpapp)")
            steps += StepDescriptor(37, "xpan_stills_c2_v1", "level3638", "XPan 65:24 Stills (appFw)")
        }
        if (ModuleToggle.STILLS_FX !in disabledModules) {
            steps += StepDescriptor(37, "stills_fx_c2_v1", "level3638", "Stills Film FX (35mm Grain / Double Exposure / Anamorphic JPEG)")
        }

        return steps
    }

    companion object {
        private val DMM_STEP = StepDescriptor(13, "dmmwb4688_c2_v1", "level1314", "DMM raw write buffer height (4688)")
        private val SHUTTER_STEP = StepDescriptor(19, "shutter_dial_c2_v22", "level1920", "Shutter Angle v22 post-cpapp closed-loop sync")
        private val HEVC25_STEP = StepDescriptor(19, "hevc25_c2_v1", "level1920", "PAL 25p XAVC S 4K -> 10-bit 4:2:2 HEVC")
        private val HEVC30_STEP = StepDescriptor(19, "hevc25_c2_v1", "level1920", "NTSC 30p (29.97p) XAVC S 4K -> 10-bit 4:2:2 HEVC")
        private val BITRATE_4K_PRO_STEP = StepDescriptor(19, "bitrate_4k_pro_c2_v1", "level1920", "High-Bitrate 4K (200M/280M/150M)")
        private val SCOPE_OSD_STEP = StepDescriptor(37, "scope_osd_c2_v1", "level3638", "6-Mode Zero-Ghosting Cinema Scopes OSD (Off / Waveform / Vectorscope / Histogram / False Color / IRE Spectrum + Legend Bar)")
        private val EVFFILL_STEP = StepDescriptor(16, "evffill_c2_v1", "level1617", "Universal EVF/LCD/HDMI De-Squeeze scaler (cpapp)")
        private val FOCUSMAP_OG_STEP = StepDescriptor(16, "focusmap_og_c2_v1", "level1617", "Sony Native Focus Map 45/45 Open Gate Fix (cpapp 0x00a45344)")
        private val MARKERS_OG_STEP = StepDescriptor(19, "markers_og_c2_v1", "level1920", "Full Open Gate 3:2 & CinemaScope 2.4:1 Sony Shooting Markers & free Grid Lines 1..4 (appFw.so RX cave, 0 paid licenses)")
        private val DSQMENU_STEP = StepDescriptor(37, "dsqmenu_c2_v2", "level3638", "Universal Anamorphic De-Squeeze menu (Off, 1.33x..2.0x, V)")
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

        fun parse(jsonText: String): PinManifest {
            val trimmed = jsonText.trim()
            if (trimmed.isEmpty()) {
                throw IllegalArgumentException("pins.json is empty.")
            }
            val root = try {
                JSONObject(trimmed)
            } catch (e: Exception) {
                throw IllegalArgumentException("Malformed pins.json: ${e.message ?: e.javaClass.simpleName}", e)
            }
            val pinsObj = if (root.has("pins")) {
                root.optJSONObject("pins")
                    ?: throw IllegalArgumentException("Malformed pins.json: 'pins' field must be a JSON object.")
            } else {
                root
            }
            val map = LinkedHashMap<String, String>()
            val keys = pinsObj.keys()
            while (keys.hasNext()) {
                val key = keys.next()
                val rawHash = pinsObj.optString(key, "").trim().lowercase()
                if (HEX64.matches(rawHash)) {
                    map[key] = rawHash
                }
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
