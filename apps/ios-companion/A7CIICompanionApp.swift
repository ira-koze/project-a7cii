import SwiftUI
#if canImport(UIKit)
import UIKit
#endif
#if canImport(AVFoundation)
import AVFoundation
#endif

// MARK: - Sony a7C II (ILCE-7CM2, Ver. 2.01 · v45.1) Native iOS / iPadOS SwiftUI Companion
//
// Honest Apple Sandbox Architecture:
//   - Unjailbroken iPhone cannot issue raw libusb / SCSI vendor transfers over USB-C.
//   - iPadOS 16+ direct USB requires an Apple-entitled USBDriverKit .dext
//     (com.apple.developer.driverkit.transport.usb scoped to VID 0x054C).
//   - Therefore this native SwiftUI app connects over local Wi-Fi or Personal Hotspot
//     to apps/bridge/bridge_server.py v3.2.0 (Mac, Windows, or $15 pocket Raspberry Pi Zero 2 W)
//     using a per-session 256-bit Bearer token and live SSE streaming.

private let companionAppVersion = "45.1"

@main
struct A7CIICompanionApp: App {
    var body: some Scene {
        WindowGroup {
            CompanionRootView()
                .preferredColorScheme(.dark)
        }
    }
}

// MARK: - Cinema Dark Theme

private enum CinemaTheme {
    static let bg = Color(red: 0.055, green: 0.067, blue: 0.086)       // #0E1116
    static let surface = Color(red: 0.086, green: 0.106, blue: 0.133)  // #161B22
    static let border = Color(red: 0.169, green: 0.204, blue: 0.259)   // #2B3442
    static let text = Color(red: 0.902, green: 0.929, blue: 0.953)     // #E6EDF3
    static let muted = Color(red: 0.604, green: 0.643, blue: 0.698)    // #9AA4B2
    static let accent = Color(red: 0.961, green: 0.620, blue: 0.043)   // #F59E0B
    static let green = Color(red: 0.133, green: 0.773, blue: 0.369)    // #22C55E
    static let sky = Color(red: 0.220, green: 0.741, blue: 0.973)      // #38BDF8
    static let red = Color(red: 0.937, green: 0.267, blue: 0.267)      // #EF4444
    static let consoleBg = Color(red: 0.035, green: 0.047, blue: 0.063)
}

// MARK: - Domain & Bridge Wire Models

struct BridgeConfig: Equatable {
    var host: String = "127.0.0.1"
    var port: Int = 8742
    var token: String = ""

    var baseURL: URL? {
        URL(string: "http://\(host):\(port)")
    }

    var isConfigured: Bool {
        !host.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty && !token.isEmpty
    }

    /// Parses `a7cii-bridge://<host>:<port>?token=<bearer>` from QR scan or clipboard.
    static func parsePairingURI(_ raw: String) -> BridgeConfig? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let comps = URLComponents(string: trimmed),
              comps.scheme == "a7cii-bridge",
              let host = comps.host, !host.isEmpty else {
            return nil
        }
        let port = comps.port ?? 8742
        let token = comps.queryItems?.first(where: { $0.name == "token" })?.value ?? ""
        guard !token.isEmpty else { return nil }
        return BridgeConfig(host: host, port: port, token: token)
    }
}

struct SuiteModeInfo: Identifiable, Codable, Hashable {
    let id: String
    let title: String
    let raster: String
    let aspect: String
    let palOnly: Bool
    let openGate: Bool
    let recommended: Bool
    let summary: String
    let playbackNote: String

    enum CodingKeys: String, CodingKey {
        case id, title, raster, aspect, recommended, summary
        case palOnly = "pal_only"
        case openGate = "open_gate"
        case playbackNote = "playback_note"
    }

    static let fallbackModes: [SuiteModeInfo] = [
        SuiteModeInfo(
            id: "multi", title: "Cinema Lab v45.1 Flagship + 6-Mode Open Gate (Recommended)", raster: "Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1",
            aspect: "Live Menu", palOnly: false, openGate: true, recommended: true,
            summary: "Live 6-mode Open Gate switcher with Gate 2G v2 100% FF 4K 50p/60p (--lab-ff60p-2f), native 4K Pro Bitrate (200M/280M/150M), 5.7K/6.9K 300M, Scopes v4.1, 11-Stock Spectral 3D-MLUT v4, Live Film FX, Motion Lab, 14-Bit RAW Stack NR -> DNG, Pro Audio + LTC, Cinema Vitals + 48°C Shield, 4-Point Cine FIZ, Session Snapshot, Hardware Cinema Control (G01 #15), Live Focus Magnifier During Movie REC (G01 #17), Native Vertical Display + NTSC Popup Skip, 4-Group 61-Tool Cinema Lab, opt-in Timecode Jam-Sync / FreeD D1 VP / USB-C MIDI FIZ / Instax Link Print & Proven 911 ms Wake-Heal.",
            playbackNote: "Native 4K 3:2 / 4K 2.4:1 / 1080p 3:2 playback (90-vsync underflow grace + av-cam aspect compat) + Proxy Playback Redirect v2 for 5.7K & 6.9K."
        ),
        SuiteModeInfo(
            id: "4k", title: "4K 3:2 Auto-Safe", raster: "3840x2560 + 1920x1280",
            aspect: "3:2", palOnly: false, openGate: true, recommended: false,
            summary: "Dual-Res 4K + 1080p 3:2 @ 24p/25p (HS/S/S-I). Other frame rates & S&Q auto-fall back to 16:9.",
            playbackNote: "Native in-camera playback with full LPCM audio."
        ),
        SuiteModeInfo(
            id: "5.7k", title: "5.7K 3:2 Auto-Safe", raster: "5760x3840 + 1920x1280",
            aspect: "3:2", palOnly: false, openGate: true, recommended: false,
            summary: "5.7K 3:2 @ ~300 Mbps + 1080p 3:2 @ 24p/25p. V60/V90 card recommended.",
            playbackNote: "Enable Proxy Recording = ON for instant Proxy Playback Redirect v2."
        ),
        SuiteModeInfo(
            id: "6.9k", title: "6.9K 2.4:1 Anamorphic", raster: "6912x2880",
            aspect: "2.4:1", palOnly: false, openGate: true, recommended: false,
            summary: "1.6x anamorphic native full-sensor readout (~300 Mbps, V90).",
            playbackNote: "Enable Proxy Recording = ON for instant Proxy Playback Redirect v2."
        ),
        SuiteModeInfo(
            id: "6.1k", title: "6.1K 3:2 (PAL 25p)", raster: "6144x4096",
            aspect: "3:2", palOnly: true, openGate: true, recommended: false,
            summary: "PAL XAVC S 4K 25p 140M 4:2:2 10-bit (~300 Mbps, V90).",
            playbackNote: "Enable Proxy Recording = ON for proxy playback."
        ),
        SuiteModeInfo(
            id: "6.5k", title: "6.5K 3:2 (PAL 25p)", raster: "6528x4288",
            aspect: "3:2", palOnly: true, openGate: true, recommended: false,
            summary: "PAL XAVC S 4K 25p 100M 4:2:0 8-bit (~300 Mbps, V90).",
            playbackNote: "Enable Proxy Recording = ON for proxy playback."
        ),
        SuiteModeInfo(
            id: "5.7k-4x3", title: "5.7K 4:3 (PAL 25p)", raster: "5760x4224",
            aspect: "4:3", palOnly: true, openGate: true, recommended: false,
            summary: "PAL XAVC S 4K 25p 4:3 raster (PAR 1.100, ~300 Mbps, V90).",
            playbackNote: "Enable Proxy Recording = ON for proxy playback."
        ),
        SuiteModeInfo(
            id: "menus-only", title: "Menus, Scopes & Sleepers Only", raster: "Stock 16:9",
            aspect: "16:9", palOnly: false, openGate: false, recommended: false,
            summary: "Shutter Angle v22, Dual-CPU Cine EI v4, FX3 Pack v3, Big6, Main Control v2, Universal EVF/LCD/HDMI De-Squeeze, Focus Map Open Gate Fix, Full Open Gate/CinemaScope Shooting Markers & Grid Lines, Sleepers, Battery Fix, Cinema Pro Gems, Frontier Pack, Live Scopes OSD, Film Rolls, XPan & Stills Film FX.",
            playbackNote: "100% stock recording & playback (supports --pro-bitrate & --hevc25/--hevc30)."
        ),
        SuiteModeInfo(
            id: "shutter-only", title: "Shutter Angle v22 Only", raster: "Stock 16:9",
            aspect: "16:9", palOnly: false, openGate: false, recommended: false,
            summary: "Minimal single-step session for post-cpapp closed-loop Shutter Angle v22.",
            playbackNote: "100% stock recording & playback."
        ),
    ]
}

struct ModuleToggleInfo: Identifiable, Codable, Hashable {
    var id: String { key }
    let key: String
    let cliFlag: String
    let label: String
    let description: String
    let openGateOnly: Bool

    enum CodingKeys: String, CodingKey {
        case key, label, description
        case cliFlag = "cli_flag"
        case openGateOnly = "open_gate_only"
    }

    static let fallbackModules: [ModuleToggleInfo] = [
        ModuleToggleInfo(key: "shutter", cliFlag: "--no-shutter", label: "Shutter Angle v22", description: "Zero-busy async Shutter Angle sync (180° <-> 1/50) & Flex Tv fix.", openGateOnly: false),
        ModuleToggleInfo(key: "cineei", cliFlag: "--no-cineei", label: "Dual-CPU True Cine EI v4", description: "ISO 800 / 3200 Dual Native ISO + Cine EI Quick + clean ISO 800 Focus Peaking.", openGateOnly: false),
        ModuleToggleInfo(key: "fx3", cliFlag: "--no-fx3", label: "FX3 + Film Look Pack v3", description: "FL2/FL3, Embed LUT (0 dupes), Cinema Clip Naming, Speed Boost.", openGateOnly: false),
        ModuleToggleInfo(key: "big6", cliFlag: "--no-big6", label: "Big6 Home Screen v2", description: "Swipe-Down FX3/FX2 Home Screen.", openGateOnly: false),
        ModuleToggleInfo(key: "big6_pro", cliFlag: "--no-big6-pro", label: "Big6 Pro UX", description: "1-button HOME Custom Key, Preset Focus/Zoom 1..5, Cinema Fn.", openGateOnly: false),
        ModuleToggleInfo(key: "main_ctrl", cliFlag: "--no-main-ctrl", label: "Main Control Cinema UX v2", description: "Main 1 & Main 2 Cinema Scopes + Open Gate tiles with custom icons.", openGateOnly: false),
        ModuleToggleInfo(key: "dsq", cliFlag: "--no-dsq", label: "Universal EVF/LCD/HDMI Anamorphic De-Squeeze", description: "EVF + Rear LCD + HDMI de-squeeze (1.33x..2.0x + V) & per-clip playback aspect.", openGateOnly: false),
        ModuleToggleInfo(key: "focusmap_og", cliFlag: "--no-focusmap-og", label: "Focus Map 45/45 Open Gate Fix", description: "Full 3:2 Open Gate edge-to-edge Focus Map (0 OOB, bit-identical in 16:9).", openGateOnly: false),
        ModuleToggleInfo(key: "markers_og", cliFlag: "--no-markers-og", label: "Open Gate & CinemaScope Markers + Grid Lines", description: "Full 3:2 & 2.40:1 Sony Shooting Markers, Safety Zone, REC border & free Grid Lines 1..4.", openGateOnly: false),
        ModuleToggleInfo(key: "sleepers", cliFlag: "--no-sleepers", label: "14 Non-Licensed Sleepers", description: "16:9 Marker, Face Memory, Audio Vol 0..5, Vertical HUD, Index 12/25 & more.", openGateOnly: false),
        ModuleToggleInfo(key: "battery", cliFlag: "--no-battery", label: "3rd-Party Battery % Fix", description: "Restores XX% readout & clears 0x450 nag.", openGateOnly: false),
        ModuleToggleInfo(key: "cinema_pro", cliFlag: "--no-cinema-pro", label: "Cinema Pro Gems Pack", description: "11 non-licensed FX3/FX2/a1II cinema workflow unlocks.", openGateOnly: false),
        ModuleToggleInfo(key: "frontier", cliFlag: "--no-frontier", label: "Frontier Cinema Pack", description: "Bright Mon Focus Mag, S1/S2 Recall Hold, Audio Level Display, 20s Power Save.", openGateOnly: false),
        ModuleToggleInfo(key: "scopes", cliFlag: "--no-scopes", label: "11-Mode NEON Cinema Scopes v4.1 + Auto-ETTR", description: "3-IPC persistent DMM (scope_dmm_yield) Waveform, Vectorscope, Parade, Histogram, False Color, EL Zone, Astro Red & Auto-ETTR.", openGateOnly: false),
        ModuleToggleInfo(key: "frame_guides", cliFlag: "--no-frame-guides", label: "12 Dual-Aspect Frame Guides + 23 Grids", description: "Dual cinema aspect guides, 6 HUD-preserving NEON mattes & 23-Grid Composition Atlas.", openGateOnly: false),
        ModuleToggleInfo(key: "mlut_ram", cliFlag: "--no-mlut-ram", label: "11-Stock Spectral 3D MLUTs v4 + 16-Slot Pool", description: "11 instant spectral IPSX 3D LUTs (Kodak 2383, Fuji 3513DI, ARRI Reveal, CineStill 800T, Tri-X 400 + 5 classic stocks) + 16-slot volatile pool.", openGateOnly: false),
        ModuleToggleInfo(key: "focus_rack", cliFlag: "--no-focus-rack", label: "Focus Rack A↔B + Hyperfocal + AF Limiter", description: "Closed-loop E-mount A↔B pulls, Hyperfocal Lock, AF Focus Range Limiter A–B & 1:1 punch-in.", openGateOnly: false),
        ModuleToggleInfo(key: "cinema_lab", cliFlag: "--no-cinema-lab", label: "Dedicated 4-Group 'Cinema Lab' Hub (61 Tools)", description: "Overflow-safe 4-group Tab 0 Cinema Lab hub (G01=17 / G02=18 / G03=8 / G04=18, every group <= 18, zero menu truncation).", openGateOnly: false),
        ModuleToggleInfo(key: "film_recipes", cliFlag: "--no-film-recipes", label: "9 Atomic Film Recipes", description: "One-tap Fuji/Leica/Kodak recipes combining Film Roll + WB Shift + Stills FX + XPAN.", openGateOnly: false),
        ModuleToggleInfo(key: "film_rolls", cliFlag: "--no-film-rolls", label: "Photochemical Film Rolls (>3× Faster Bulk)", description: "12 calibrated Fuji/Kodak/Ricoh looks with >3× faster 61 KB bulk Film Rolls switching, live Cetus ISP refresh & Photo==Movie parity.", openGateOnly: false),
        ModuleToggleInfo(key: "xpan", cliFlag: "--no-xpan", label: "XPAN 65:24 & 2.35:1 Stills + Telemetry HUD", description: "True panoramic stills crop + 60 fps Cinema Telemetry HUD compositor.", openGateOnly: false),
        ModuleToggleInfo(key: "stills_fx", cliFlag: "--no-stills-fx", label: "Stills Film FX + 33 MP Double Exposure", description: "Sub-second NEON Loeffler DCT 35mm grain (0..9 + /DCIM/101CLEAN/), halation & Double Exposure.", openGateOnly: false),
        ModuleToggleInfo(key: "pixel_shift", cliFlag: "--no-pixel-shift", label: "Zero-NVRAM Pixel Shift (4/16-Shot)", description: "100% volatile RAM-only 4-shot & 16-shot Pixel Shift with 18 intervals & fail-closed NVRAM guard.", openGateOnly: false),
        ModuleToggleInfo(key: "sd_speed_unlock", cliFlag: "--no-sd-unlock", label: "SD UHS-I / V30 / V60 / V90 Speed Unlock", description: "Removes artificial V60/V90 card-class nag blocks while keeping C4/V10/FAT32 blocked.", openGateOnly: false),
        ModuleToggleInfo(key: "digital_slate", cliFlag: "--no-digital-slate", label: "Digital TC Slate + SD Bench + Shutter Guard", description: "Clapper slate with live TC, 1 kHz beep, Sensor Hours/Thermal JSON, SD Write Bench & Shutter-Close guard.", openGateOnly: false),
        ModuleToggleInfo(key: "lcd_d65_cal", cliFlag: "--no-lcd-cal", label: "Rear LCD D65 Studio & Warm Calibration", description: "Hardware 23-slot Rear LCD Panel-0 D65 & Warm Cinema calibration LUTs.", openGateOnly: false),
        ModuleToggleInfo(key: "precap_timeshift", cliFlag: "--no-precap-timeshift", label: "Native CP Pre-Capture Timeshift (0.3s–1.0s)", description: "Native 500-node volatile RAM pre-capture ring buffer (zero conflict with Sleepers).", openGateOnly: false),
        ModuleToggleInfo(key: "evf_auto_debounce", cliFlag: "--no-evf-debounce", label: "EVF Anti-Chest Debounce + LCD Lock", description: "500 ms EVF proximity debounce eliminates hip-level chest blackouts + LCD-Only Lock.", openGateOnly: false),
        ModuleToggleInfo(key: "proxy_autogate", cliFlag: "--no-proxy-autogate", label: "Smart Proxy Auto-Gate + ExcMgr Guard", description: "Auto-mutes Proxy upstream on 100p/120p/240p/FF 4K 60p/Lab 2CORE while keeping 24p/25p ON, plus ExcMgr INT_MIN resume guard.", openGateOnly: false),
        ModuleToggleInfo(key: "cinema_textures", cliFlag: "--no-cinema-textures", label: "ARRI-Style Optical Cinema Textures", description: "6 decoupled Luma-NR & YAP micro-contrast profiles (G733 500T, P180 Pro-Mist, D210, S16).", openGateOnly: false),
        ModuleToggleInfo(key: "astro_macro_lab", cliFlag: "--no-astro-macro", label: "Astro & Macro Lab (Bulb / Stacker / Star HFR)", description: ">30s thermal-guarded Bulb Intervalometer, Optical-DoF Focus Stacker & 650 nm Star HFR meter.", openGateOnly: false),
        ModuleToggleInfo(key: "film_fx_live", cliFlag: "--no-film-fx-live", label: "Live Film FX (NEON Halation & 35mm Grain)", description: "Real-time Cortex-A53 NEON wide-radius red-orange halation & 35mm band-pass grain preview on EVF/LCD (film_fx_live_c2_v1, 7 presets, 0 B cave, HUD-preserving, yields to False Color/EL Zone).", openGateOnly: false),
        ModuleToggleInfo(key: "motion_lab", cliFlag: "--no-motion-lab", label: "Motion & Time Lab (Smooth Reflection / Holy-Grail / HyperTL)", description: "Zero-ND Smooth Reflection NEON stacker, Holy-Grail exposure-ramping timelapse & Focus HyperTL (Slot #25, 0 B cave).", openGateOnly: false),
        ModuleToggleInfo(key: "raw_stack", cliFlag: "--no-raw-stack", label: "14-Bit Computational RAW Stack NR + CinemaDNG 1.4 (4/8/16f)", description: "ARM64 NEON 4/8/16-shot & handheld 8-shot 14-bit Bayer RAW NR (+6/+9/+12 dB SNR) + 14-bit CinemaDNG 1.4 Seq (/DCIM/104CDNG/, 0 B cave, 0 NAND).", openGateOnly: false),
        ModuleToggleInfo(key: "ghost_overlay", cliFlag: "--no-ghost-overlay", label: "Continuity Ghost / Onion-Skin + Live Spot IRE Meter", description: "ARM64 NEON Reference Frame Grab, Onion Skin 30%/50%, Split Wipe 50/50, Edge-Diff alignment & center 16x16 Spot IRE / S-Log3 Stop meter (G02 #15, 0 B cave, 0 NAND).", openGateOnly: false),
        ModuleToggleInfo(key: "pro_audio_lab", cliFlag: "--no-pro-audio", label: "Pro Audio Lab (VU + Phase + Scope + 1 kHz + SMPTE LTC)", description: "Stereo VU meters, L/R phase correlation, audio scope, 1 kHz tone & SMPTE ST 12-1 80-bit LTC WAV generator (G02 #16, 0 B cave, 0 NAND).", openGateOnly: false),
        ModuleToggleInfo(key: "cinema_vitals", cliFlag: "--no-cinema-vitals", label: "Cinema Vitals HUD + 48 °C Thermal Shield + Black Box", description: "Live temp/battery/SD vitals pill, 2-axis level, automatic 48 °C Thermal Shield & THERMAL_LOG.CSV logger (G02 #17, 0 B cave, 0 NAND).", openGateOnly: false),
        ModuleToggleInfo(key: "cine_fiz", cliFlag: "--no-cine-fiz", label: "4-Point Programmable Cinema FIZ Focus Cue Sequencer", description: "4-point A→B→C→D E-mount focus cue sequencer with S-curve easing, 0.5–10 s pulls & dwell timers (G02 #18, 0 B cave, 0 NAND).", openGateOnly: false),
        ModuleToggleInfo(key: "session_snap", cliFlag: "--no-session-snap", label: "SD-Card Session Snapshot (Quick Save / Restore)", description: "1-tap SD-card snapshot/restore of Cinema Lab settings to /PRIVATE/CINEMALAB/SESSION_STATE.BIN (G01 #14, 0 NAND, 0 NVRAM).", openGateOnly: false),
        ModuleToggleInfo(key: "hw_ctrl", cliFlag: "--no-hw-ctrl", label: "Hardware Cinema Control (Tally LED, Hybrid Shutter, 120 Hz EVF)", description: "Front physical REC tally LED, bokeh-safe hybrid shutter, thermal LCD auto-dim & 120 Hz EVF lock (G01 #15, 0 B cave, 0 NAND).", openGateOnly: false),
        ModuleToggleInfo(key: "vertical_ntsc", cliFlag: "--no-vertical-ntsc", label: "Native Vertical Display (0 NVRAM) & NTSC/PAL Popup Skip", description: "Native Setup Tab 7 Vertical Display in volatile RAM + suppresses Running on NTSC/PAL wake popup (0 B cave, 0 NVRAM).", openGateOnly: false),
        ModuleToggleInfo(key: "rec_mag", cliFlag: "--no-rec-mag", label: "Live Focus Magnifier During Movie REC (G01 #17)", description: "Lifts AP HAITA gate strictly during normal Movie REC (hard S&Q refusal, Imager/Encoder locked untouched, 0 NAND/NVRAM).", openGateOnly: false),
        ModuleToggleInfo(key: "play2560", cliFlag: "--no-play2560", label: "All-OG 4K/5.7K/6.9K + 1080p Playback + Underflow Fix", description: "Native 4K 3:2 / 2.40:1 / 1080p 3:2 playback + 90-vsync underflow grace + av-cam aspect compat.", openGateOnly: true),
        ModuleToggleInfo(key: "play57proxy", cliFlag: "--no-play57proxy", label: ">4K Proxy Redirect & Cross-Codec Playback v2", description: "Instant proxy redirect, cross-codec reopen state machine & per-clip 2.40:1 aspect bridge.", openGateOnly: true),
        ModuleToggleInfo(key: "play_cinema", cliFlag: "--no-play-cinema", label: "Cinema Playback Compat Pack (24.000p & Pro-BR)", description: "Preserves 2.40:1 aspect & Pro-Bitrate playback compatibility in libmpr + av-cam.", openGateOnly: true),
    ]
}

struct UsbCameraInfoDTO: Codable, Identifiable {
    var id: String { "\(vidPid)-\(driver)" }
    let vidPid: String
    let state: String
    let label: String
    let driver: String

    enum CodingKeys: String, CodingKey {
        case state, label, driver
        case vidPid = "vid_pid"
    }
}

struct BridgeStatusDTO: Codable {
    let bridgeVersion: String
    let platform: String
    let lanEnabled: Bool
    let suiteAvailable: Bool
    let cameras: [UsbCameraInfoDTO]
    let usbError: String?
    let activeJobId: String?
    let activeJobAction: String?

    enum CodingKeys: String, CodingKey {
        case platform, cameras
        case bridgeVersion = "bridge_version"
        case lanEnabled = "lan_enabled"
        case suiteAvailable = "suite_available"
        case usbError = "usb_error"
        case activeJobId = "active_job_id"
        case activeJobAction = "active_job_action"
    }
}

struct ModeCatalogDTO: Codable {
    let targetModel: String
    let targetFirmware: String
    let modes: [SuiteModeInfo]
    let modules: [ModuleToggleInfo]

    enum CodingKeys: String, CodingKey {
        case modes, modules
        case targetModel = "target_model"
        case targetFirmware = "target_firmware"
    }
}

struct JobCreatePayload: Codable {
    let mode: String
    let pal: Bool
    let hevc25: Bool
    let hevc30: Bool
    let proBitrate: Bool
    let siHevc: Bool
    let legacy4k: Bool
    let precap: Bool
    let wakeHeal: Bool
    let imolaMaster: Bool
    let tuneGrain: Bool
    let btMic: Bool
    let btA2dp: Bool
    let btEarbudMic: Bool
    let fieldTriggers: Bool
    let vintageLens: Bool
    let wifiGallery: Bool
    let appleLivePhoto: Bool
    let faceAfBurst: Bool
    let melaninLab: Bool
    let afPro: Bool
    let usbMic: Bool
    let qrLabs: Bool
    let srtMonitor: Bool
    let anamorphicIbis: Bool
    let tcJamsync: Bool
    let freedVp: Bool
    let midiFiz: Bool
    let instaxPrint: Bool
    let afSpot: Bool
    let labFf60p2f: Bool
    let labAllfps: Bool
    let lab6k30pScope: Bool
    let labSq240p: Bool
    let lab58k50p: Bool
    let labOg30p4k: Bool
    let labScope30p12b: Bool
    let labOg1080Hfr: Bool
    let labOg1080120p: Bool
    let labGate3Pal50: Bool
    let labScope120p: Bool
    let unlockLang: Bool
    let forceEnglish: Bool
    let disabledModules: [String]
    let action: String

    enum CodingKeys: String, CodingKey {
        case mode, pal, hevc25, hevc30, precap, action
        case proBitrate = "pro_bitrate"
        case siHevc = "si_hevc"
        case legacy4k = "legacy_4k"
        case wakeHeal = "wake_heal"
        case imolaMaster = "imola_master"
        case tuneGrain = "tune_grain"
        case btMic = "bt_mic"
        case btA2dp = "bt_a2dp"
        case btEarbudMic = "bt_earbud_mic"
        case fieldTriggers = "field_triggers"
        case vintageLens = "vintage_lens"
        case wifiGallery = "wifi_gallery"
        case appleLivePhoto = "apple_live_photo"
        case faceAfBurst = "face_af_burst"
        case melaninLab = "melanin_lab"
        case afPro = "af_pro"
        case usbMic = "usb_mic"
        case qrLabs = "qr_labs"
        case srtMonitor = "srt_monitor"
        case anamorphicIbis = "anamorphic_ibis"
        case tcJamsync = "tc_jamsync"
        case freedVp = "freed_vp"
        case midiFiz = "midi_fiz"
        case instaxPrint = "instax_print"
        case afSpot = "af_spot"
        case labFf60p2f = "lab_ff60p_2f"
        case labAllfps = "lab_allfps"
        case lab6k30pScope = "lab_6k30p_scope"
        case labSq240p = "lab_sq240p"
        case lab58k50p = "lab_58k_50p"
        case labOg30p4k = "lab_og30p_4k"
        case labScope30p12b = "lab_scope30p_12b"
        case labOg1080Hfr = "lab_og1080_hfr"
        case labOg1080120p = "lab_og1080_120p"
        case labGate3Pal50 = "lab_gate3_pal50"
        case labScope120p = "lab_scope120p"
        case unlockLang = "unlock_lang"
        case forceEnglish = "force_english"
        case disabledModules = "disabled_modules"
    }
}

struct PutbackPlanPayload: Codable {
    let mode: String
    let pal: Bool
    let hevc25: Bool
    let hevc30: Bool
    let proBitrate: Bool
    let siHevc: Bool
    let legacy4k: Bool
    let precap: Bool
    let wakeHeal: Bool
    let imolaMaster: Bool
    let tuneGrain: Bool
    let btMic: Bool
    let btA2dp: Bool
    let btEarbudMic: Bool
    let fieldTriggers: Bool
    let vintageLens: Bool
    let wifiGallery: Bool
    let appleLivePhoto: Bool
    let faceAfBurst: Bool
    let melaninLab: Bool
    let afPro: Bool
    let usbMic: Bool
    let qrLabs: Bool
    let srtMonitor: Bool
    let anamorphicIbis: Bool
    let tcJamsync: Bool
    let freedVp: Bool
    let midiFiz: Bool
    let instaxPrint: Bool
    let afSpot: Bool
    let labFf60p2f: Bool
    let labAllfps: Bool
    let lab6k30pScope: Bool
    let labSq240p: Bool
    let lab58k50p: Bool
    let labOg30p4k: Bool
    let labScope30p12b: Bool
    let labOg1080Hfr: Bool
    let labOg1080120p: Bool
    let labGate3Pal50: Bool
    let labScope120p: Bool
    let unlockLang: Bool
    let forceEnglish: Bool
    let disabledModules: [String]

    enum CodingKeys: String, CodingKey {
        case mode, pal, hevc25, hevc30, precap
        case proBitrate = "pro_bitrate"
        case siHevc = "si_hevc"
        case legacy4k = "legacy_4k"
        case wakeHeal = "wake_heal"
        case imolaMaster = "imola_master"
        case tuneGrain = "tune_grain"
        case btMic = "bt_mic"
        case btA2dp = "bt_a2dp"
        case btEarbudMic = "bt_earbud_mic"
        case fieldTriggers = "field_triggers"
        case vintageLens = "vintage_lens"
        case wifiGallery = "wifi_gallery"
        case appleLivePhoto = "apple_live_photo"
        case faceAfBurst = "face_af_burst"
        case melaninLab = "melanin_lab"
        case afPro = "af_pro"
        case usbMic = "usb_mic"
        case qrLabs = "qr_labs"
        case srtMonitor = "srt_monitor"
        case anamorphicIbis = "anamorphic_ibis"
        case tcJamsync = "tc_jamsync"
        case freedVp = "freed_vp"
        case midiFiz = "midi_fiz"
        case instaxPrint = "instax_print"
        case afSpot = "af_spot"
        case labFf60p2f = "lab_ff60p_2f"
        case labAllfps = "lab_allfps"
        case lab6k30pScope = "lab_6k30p_scope"
        case labSq240p = "lab_sq240p"
        case lab58k50p = "lab_58k_50p"
        case labOg30p4k = "lab_og30p_4k"
        case labScope30p12b = "lab_scope30p_12b"
        case labOg1080Hfr = "lab_og1080_hfr"
        case labOg1080120p = "lab_og1080_120p"
        case labGate3Pal50 = "lab_gate3_pal50"
        case labScope120p = "lab_scope120p"
        case unlockLang = "unlock_lang"
        case forceEnglish = "force_english"
        case disabledModules = "disabled_modules"
    }
}

struct PutbackCreatePayload: Codable {
    let mode: String
    let pal: Bool
    let live: Bool
    let plan: PutbackPlanPayload
}

struct JobSnapshotDTO: Codable {
    let jobId: String
    let action: String?
    let status: String
    let step: Int
    let totalSteps: Int
    let currentLabel: String
    let exitCode: Int?
    let error: String?
    let lines: [String]
    let warnings: [String]?
    let recoveryStatus: String?
    let recoveryLabel: String?

    enum CodingKeys: String, CodingKey {
        case action, status, step, error, lines, warnings
        case jobId = "job_id"
        case totalSteps = "total_steps"
        case currentLabel = "current_label"
        case exitCode = "exit_code"
        case recoveryStatus = "recovery_status"
        case recoveryLabel = "recovery_label"
    }
}

// MARK: - Bridge HTTP + SSE Client

@MainActor
final class BridgeClient: ObservableObject {
    @Published var config = BridgeConfig()
    @Published var connected = false
    @Published var bridgeStatus: BridgeStatusDTO?
    @Published var modes: [SuiteModeInfo] = SuiteModeInfo.fallbackModes
    @Published var modules: [ModuleToggleInfo] = ModuleToggleInfo.fallbackModules

    @Published var selectedModeId: String = "multi"
    @Published var usePal: Bool = false
    @Published var useWakeHeal: Bool = true
    @Published var useLabFf60p2f: Bool = true
    @Published var useImolaMaster: Bool = false
    @Published var useTuneGrain: Bool = false
    @Published var useBtMic: Bool = false
    @Published var useBtA2dp: Bool = false
    @Published var useBtEarbudMic: Bool = false
    @Published var useFieldTriggers: Bool = false
    @Published var useVintageLens: Bool = false
    @Published var useWifiGallery: Bool = false
    @Published var useAppleLivePhoto: Bool = false
    @Published var useFaceAfBurst: Bool = false
    @Published var useMelaninLab: Bool = false
    @Published var useAfPro: Bool = false
    @Published var useUsbMic: Bool = false
    @Published var useQrLabs: Bool = false
    @Published var useSrtMonitor: Bool = false
    @Published var useAnamorphicIbis: Bool = false
    @Published var useTcJamsync: Bool = false
    @Published var useFreedVp: Bool = false
    @Published var useMidiFiz: Bool = false
    @Published var useInstaxPrint: Bool = false
    @Published var useAfSpot: Bool = false
    @Published var useLabAllfps: Bool = false
    @Published var useLab6k30pScope: Bool = false
    @Published var useLabSq240p: Bool = false
    @Published var useLab58k50p: Bool = false
    @Published var useLabOg30p4k: Bool = false
    @Published var useLabScope30p12b: Bool = false
    @Published var useLabOg1080Hfr: Bool = false
    @Published var useLabOg1080120p: Bool = false
    @Published var useLabGate3Pal50: Bool = false
    @Published var useLabScope120p: Bool = false
    @Published var useHevc25: Bool = false
    @Published var useHevc30: Bool = false
    @Published var useProBitrate: Bool = false
    @Published var useSiHevc: Bool = false
    @Published var useLegacy4k: Bool = false
    @Published var usePrecap: Bool = false
    @Published var useUnlockLang: Bool = false
    @Published var useForceEnglish: Bool = false
    @Published var disabledModules: Set<String> = []

    @Published var activeJobId: String?
    @Published var activeJobAction: String?
    @Published var recoveryStatus: String?
    @Published var recoveryLabel: String?
    @Published var isRunning = false
    @Published var progressStep = 0
    @Published var progressTotal = 1
    @Published var progressLabel = "Pair with local USB bridge to scan camera & apply."
    @Published var logs: [String] = []
    @Published var lastError: String?

    private var streamTask: Task<Void, Never>?
    private var completedJobId: String?

    var selectedMode: SuiteModeInfo {
        modes.first(where: { $0.id == selectedModeId }) ?? modes[0]
    }

    var effectivePal: Bool {
        usePal || selectedMode.palOnly
    }

    func appendLog(_ line: String) {
        logs.append(line)
        if logs.count > 300 {
            logs.removeFirst(logs.count - 300)
        }
    }

    private func authorizedRequest(path: String, method: String = "GET", body: Data? = nil) throws -> URLRequest {
        guard let base = config.baseURL,
              let url = URL(string: path, relativeTo: base) else {
            throw URLError(.badURL)
        }
        var req = URLRequest(url: url)
        req.httpMethod = method
        req.setValue("Bearer \(config.token)", forHTTPHeaderField: "Authorization")
        if let body {
            req.httpBody = body
            req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        }
        return req
    }

    func refreshStatus() async {
        guard config.isConfigured else {
            connected = false
            lastError = "Bridge not paired yet."
            return
        }
        do {
            let req = try authorizedRequest(path: "/api/status")
            let (data, resp) = try await URLSession.shared.data(for: req)
            guard let http = resp as? HTTPURLResponse else { return }
            if http.statusCode == 401 {
                connected = false
                lastError = "Bridge rejected Bearer token (401)."
                return
            }
            guard http.statusCode == 200 else {
                connected = false
                lastError = "Bridge returned HTTP \(http.statusCode)."
                return
            }
            let decodedStatus = try JSONDecoder().decode(BridgeStatusDTO.self, from: data)
            bridgeStatus = decodedStatus
            connected = true
            lastError = nil

            // Re-attach cleanly when the bridge already has an active job running.
            if let remoteJobId = decodedStatus.activeJobId,
               !remoteJobId.isEmpty,
               remoteJobId != completedJobId,
               (!isRunning || activeJobId != remoteJobId) {
                let remoteAction = decodedStatus.activeJobAction.flatMap { $0.isEmpty ? nil : $0 }
                activeJobId = remoteJobId
                activeJobAction = remoteAction
                recoveryStatus = nil
                recoveryLabel = nil
                isRunning = true
                progressLabel = initialProgressLabel(for: remoteAction ?? "job")
                streamTask?.cancel()
                streamTask = Task { [weak self] in
                    await self?.streamEvents(jobId: remoteJobId)
                }
            }

            if let modeReq = try? authorizedRequest(path: "/api/modes"),
               let (mData, mResp) = try? await URLSession.shared.data(for: modeReq),
               (mResp as? HTTPURLResponse)?.statusCode == 200,
               let catalog = try? JSONDecoder().decode(ModeCatalogDTO.self, from: mData) {
                modes = catalog.modes
                modules = catalog.modules
            }
        } catch {
            connected = false
            lastError = "Cannot reach bridge: \(error.localizedDescription)"
        }
    }

    var hasStandaloneLab: Bool {
        selectedModeId == "menus-only" && (useLabAllfps || useLab6k30pScope || useLabSq240p || useLab58k50p || useLabOg30p4k || useLabScope30p12b || useLabOg1080Hfr || useLabOg1080120p || useLabGate3Pal50 || useLabScope120p)
    }

    var hasSiliconLabProxyWarning: Bool {
        selectedModeId == "menus-only" && (useLabAllfps || useLab6k30pScope || useLabSq240p || useLab58k50p || useLabScope30p12b || useLabOg1080Hfr || useLabOg1080120p || useLabGate3Pal50 || useLabScope120p)
    }

    enum LabModeFlag {
        case ff60p2f, allfps, scope6k30p, sq240p, og58k50p, og30p4k, scope30p12b, og1080Hfr, og1080120p, gate3Pal50, scope120p
    }

    /// Symmetrically clears every mutually exclusive `--lab-*` flag except `active`.
    func clearOtherLabModes(keeping active: LabModeFlag) {
        if active != .ff60p2f { useLabFf60p2f = false }
        if active != .allfps { useLabAllfps = false }
        if active != .scope6k30p { useLab6k30pScope = false }
        if active != .sq240p { useLabSq240p = false }
        if active != .og58k50p { useLab58k50p = false }
        if active != .og30p4k { useLabOg30p4k = false }
        if active != .scope30p12b { useLabScope30p12b = false }
        if active != .og1080Hfr { useLabOg1080Hfr = false }
        if active != .og1080120p { useLabOg1080120p = false }
        if active != .gate3Pal50 { useLabGate3Pal50 = false }
        if active != .scope120p { useLabScope120p = false }
    }

    func startJob(action: String) async {
        guard config.isConfigured else {
            lastError = "Pair with your USB bridge first."
            return
        }
        // Clear any prior job's recovery badge before dispatching a new request.
        completedJobId = nil
        recoveryStatus = nil
        recoveryLabel = nil
        activeJobAction = action
        let isMenus = selectedModeId == "menus-only"
        let allow2f = selectedModeId == "multi" || isMenus
        let payload = JobCreatePayload(
            mode: selectedModeId,
            pal: effectivePal,
            hevc25: useHevc25,
            hevc30: !effectivePal && selectedModeId != "shutter-only" ? useHevc30 : false,
            proBitrate: (selectedModeId == "4k" || isMenus) ? useProBitrate : false,
            siHevc: selectedModeId == "5.7k" ? useSiHevc : false,
            legacy4k: selectedModeId == "4k" ? useLegacy4k : false,
            precap: selectedModeId != "shutter-only" ? usePrecap : false,
            wakeHeal: selectedModeId != "shutter-only" ? useWakeHeal : true,
            imolaMaster: selectedModeId != "shutter-only" ? useImolaMaster : false,
            tuneGrain: (selectedModeId != "shutter-only" && !useImolaMaster) ? useTuneGrain : false,
            btMic: selectedModeId != "shutter-only" ? useBtMic : false,
            btA2dp: selectedModeId != "shutter-only" ? useBtA2dp : false,
            btEarbudMic: selectedModeId != "shutter-only" ? useBtEarbudMic : false,
            fieldTriggers: selectedModeId != "shutter-only" ? useFieldTriggers : false,
            vintageLens: selectedModeId != "shutter-only" ? useVintageLens : false,
            wifiGallery: selectedModeId != "shutter-only" ? useWifiGallery : false,
            appleLivePhoto: selectedModeId != "shutter-only" ? useAppleLivePhoto : false,
            faceAfBurst: selectedModeId != "shutter-only" ? useFaceAfBurst : false,
            melaninLab: selectedModeId != "shutter-only" ? useMelaninLab : false,
            afPro: selectedModeId != "shutter-only" ? useAfPro : false,
            usbMic: selectedModeId != "shutter-only" ? useUsbMic : false,
            qrLabs: selectedModeId != "shutter-only" ? useQrLabs : false,
            srtMonitor: selectedModeId != "shutter-only" ? useSrtMonitor : false,
            anamorphicIbis: selectedModeId != "shutter-only" ? useAnamorphicIbis : false,
            tcJamsync: selectedModeId != "shutter-only" ? useTcJamsync : false,
            freedVp: selectedModeId != "shutter-only" ? useFreedVp : false,
            midiFiz: selectedModeId != "shutter-only" ? useMidiFiz : false,
            instaxPrint: selectedModeId != "shutter-only" ? useInstaxPrint : false,
            afSpot: selectedModeId != "shutter-only" ? useAfSpot : false,
            labFf60p2f: allow2f && !hasStandaloneLab ? useLabFf60p2f : false,
            labAllfps: isMenus ? useLabAllfps : false,
            lab6k30pScope: (isMenus && !effectivePal) ? useLab6k30pScope : false,
            labSq240p: isMenus ? useLabSq240p : false,
            lab58k50p: isMenus ? useLab58k50p : false,
            labOg30p4k: (isMenus && !effectivePal) ? useLabOg30p4k : false,
            labScope30p12b: (isMenus && !effectivePal) ? useLabScope30p12b : false,
            labOg1080Hfr: isMenus ? useLabOg1080Hfr : false,
            labOg1080120p: isMenus ? useLabOg1080120p : false,
            labGate3Pal50: (isMenus && effectivePal) ? useLabGate3Pal50 : false,
            labScope120p: isMenus ? useLabScope120p : false,
            unlockLang: (selectedModeId != "shutter-only" && !useForceEnglish) ? useUnlockLang : false,
            forceEnglish: selectedModeId != "shutter-only" ? useForceEnglish : false,
            disabledModules: Array(disabledModules).sorted(),
            action: action
        )
        do {
            let body = try JSONEncoder().encode(payload)
            let req = try authorizedRequest(path: "/api/jobs", method: "POST", body: body)
            let (data, resp) = try await URLSession.shared.data(for: req)
            guard let http = resp as? HTTPURLResponse else { return }
            guard http.statusCode == 202 else {
                let text = String(data: data, encoding: .utf8) ?? "HTTP \(http.statusCode)"
                lastError = "Bridge refused job (\(http.statusCode)): \(text)"
                appendLog("FAIL  \(lastError ?? "")")
                return
            }
            let snap = try JSONDecoder().decode(JobSnapshotDTO.self, from: data)
            let resolvedAction = snap.action ?? action
            activeJobId = snap.jobId
            activeJobAction = resolvedAction
            recoveryStatus = snap.recoveryStatus == "unverified" ? "unverified" : nil
            recoveryLabel = snap.recoveryStatus == "unverified" ? "Recovery unverified" : nil
            isRunning = true
            progressStep = snap.step
            progressTotal = max(1, snap.totalSteps)
            progressLabel = initialProgressLabel(for: resolvedAction)
            lastError = nil
            appendLog("=== Job \(snap.jobId) started (\(resolvedAction), mode=\(selectedModeId)) ===")
            for warning in snap.warnings ?? [] {
                appendLog(warning)
            }

            streamTask?.cancel()
            streamTask = Task { [weak self] in
                await self?.streamEvents(jobId: snap.jobId)
            }
        } catch {
            lastError = "Failed to start job: \(error.localizedDescription)"
            appendLog("FAIL  \(lastError ?? "")")
        }
    }

    private func buildCurrentPutbackPlan() -> PutbackPlanPayload {
        let isMenus = selectedModeId == "menus-only"
        let allow2f = selectedModeId == "multi" || isMenus
        return PutbackPlanPayload(
            mode: selectedModeId,
            pal: effectivePal,
            hevc25: useHevc25,
            hevc30: !effectivePal && selectedModeId != "shutter-only" ? useHevc30 : false,
            proBitrate: (selectedModeId == "4k" || isMenus) ? useProBitrate : false,
            siHevc: selectedModeId == "5.7k" ? useSiHevc : false,
            legacy4k: selectedModeId == "4k" ? useLegacy4k : false,
            precap: selectedModeId != "shutter-only" ? usePrecap : false,
            wakeHeal: selectedModeId != "shutter-only" ? useWakeHeal : true,
            imolaMaster: selectedModeId != "shutter-only" ? useImolaMaster : false,
            tuneGrain: (selectedModeId != "shutter-only" && !useImolaMaster) ? useTuneGrain : false,
            btMic: selectedModeId != "shutter-only" ? useBtMic : false,
            btA2dp: selectedModeId != "shutter-only" ? useBtA2dp : false,
            btEarbudMic: selectedModeId != "shutter-only" ? useBtEarbudMic : false,
            fieldTriggers: selectedModeId != "shutter-only" ? useFieldTriggers : false,
            vintageLens: selectedModeId != "shutter-only" ? useVintageLens : false,
            wifiGallery: selectedModeId != "shutter-only" ? useWifiGallery : false,
            appleLivePhoto: selectedModeId != "shutter-only" ? useAppleLivePhoto : false,
            faceAfBurst: selectedModeId != "shutter-only" ? useFaceAfBurst : false,
            melaninLab: selectedModeId != "shutter-only" ? useMelaninLab : false,
            afPro: selectedModeId != "shutter-only" ? useAfPro : false,
            usbMic: selectedModeId != "shutter-only" ? useUsbMic : false,
            qrLabs: selectedModeId != "shutter-only" ? useQrLabs : false,
            srtMonitor: selectedModeId != "shutter-only" ? useSrtMonitor : false,
            anamorphicIbis: selectedModeId != "shutter-only" ? useAnamorphicIbis : false,
            tcJamsync: selectedModeId != "shutter-only" ? useTcJamsync : false,
            freedVp: selectedModeId != "shutter-only" ? useFreedVp : false,
            midiFiz: selectedModeId != "shutter-only" ? useMidiFiz : false,
            instaxPrint: selectedModeId != "shutter-only" ? useInstaxPrint : false,
            afSpot: selectedModeId != "shutter-only" ? useAfSpot : false,
            labFf60p2f: allow2f && !hasStandaloneLab ? useLabFf60p2f : false,
            labAllfps: isMenus ? useLabAllfps : false,
            lab6k30pScope: (isMenus && !effectivePal) ? useLab6k30pScope : false,
            labSq240p: isMenus ? useLabSq240p : false,
            lab58k50p: isMenus ? useLab58k50p : false,
            labOg30p4k: (isMenus && !effectivePal) ? useLabOg30p4k : false,
            labScope30p12b: (isMenus && !effectivePal) ? useLabScope30p12b : false,
            labOg1080Hfr: isMenus ? useLabOg1080Hfr : false,
            labOg1080120p: isMenus ? useLabOg1080120p : false,
            labGate3Pal50: (isMenus && effectivePal) ? useLabGate3Pal50 : false,
            labScope120p: isMenus ? useLabScope120p : false,
            unlockLang: (selectedModeId != "shutter-only" && !useForceEnglish) ? useUnlockLang : false,
            forceEnglish: selectedModeId != "shutter-only" ? useForceEnglish : false,
            disabledModules: Array(disabledModules).sorted()
        )
    }

    func startPutback(live: Bool) async {
        guard config.isConfigured else {
            lastError = "Pair with your USB bridge first."
            return
        }
        // Clear any prior job's recovery badge before dispatching put-back (including dry-run / non-202 errors).
        completedJobId = nil
        recoveryStatus = nil
        recoveryLabel = nil
        activeJobAction = live ? "putback" : "putback-selftest"
        let payload = PutbackCreatePayload(
            mode: selectedModeId,
            pal: effectivePal,
            live: live,
            plan: buildCurrentPutbackPlan()
        )
        let fallbackAction = live ? "putback" : "putback-selftest"
        do {
            let body = try JSONEncoder().encode(payload)
            let req = try authorizedRequest(path: "/api/remote/putback", method: "POST", body: body)
            let (data, resp) = try await URLSession.shared.data(for: req)
            guard let http = resp as? HTTPURLResponse else { return }
            guard http.statusCode == 202 else {
                let text = String(data: data, encoding: .utf8) ?? "HTTP \(http.statusCode)"
                lastError = "Bridge refused put-back (\(http.statusCode)): \(text)"
                if live {
                    applyTerminalState(
                        action: "putback",
                        status: "failed",
                        recoveryStatus: "unverified",
                        recoveryLabel: nil,
                        error: lastError
                    )
                }
                appendLog("FAIL  \(lastError ?? "")")
                return
            }
            let snap = try JSONDecoder().decode(JobSnapshotDTO.self, from: data)
            let resolvedAction = snap.action ?? fallbackAction
            activeJobId = snap.jobId
            activeJobAction = resolvedAction
            recoveryStatus = snap.recoveryStatus == "unverified" ? "unverified" : nil
            recoveryLabel = snap.recoveryStatus == "unverified" ? "Recovery unverified" : nil
            isRunning = true
            progressStep = snap.step
            progressTotal = max(1, snap.totalSteps)
            progressLabel = initialProgressLabel(for: resolvedAction)
            lastError = nil
            appendLog("=== Job \(snap.jobId) started (\(resolvedAction), mode=\(selectedModeId)) ===")
            for warning in snap.warnings ?? [] {
                appendLog(warning)
            }

            streamTask?.cancel()
            streamTask = Task { [weak self] in
                await self?.streamEvents(jobId: snap.jobId)
            }
        } catch {
            lastError = "Failed to start put-back: \(error.localizedDescription)"
            if live {
                applyTerminalState(
                    action: "putback",
                    status: "failed",
                    recoveryStatus: "unverified",
                    recoveryLabel: nil,
                    error: lastError
                )
            }
            appendLog("FAIL  \(lastError ?? "")")
        }
    }

    func cancelActiveJob() async {
        guard let jobId = activeJobId else { return }
        if let req = try? authorizedRequest(path: "/api/jobs/\(jobId)/cancel", method: "POST", body: Data("{}".utf8)) {
            _ = try? await URLSession.shared.data(for: req)
            appendLog("Cancel requested for job \(jobId).")
        }
    }

    private func initialProgressLabel(for action: String) -> String {
        switch action {
        case "selftest":
            return "Running offline self-test (\(selectedModeId))..."
        case "putback":
            return "Running live Put-Back recovery (\(selectedModeId))..."
        case "putback-selftest":
            return "Running Put-Back dry-run check (\(selectedModeId))..."
        case "go":
            return "Applying live RAM suite (\(selectedModeId))..."
        default:
            return "Running \(action) (\(selectedModeId))..."
        }
    }

    private func isPutbackAction(_ action: String?, recoveryStatus: String?) -> Bool {
        action == "putback" || recoveryStatus != nil
    }

    private func formatTerminalLabel(
        action: String?,
        status: String,
        recoveryStatus: String?,
        recoveryLabel: String?,
        error: String?
    ) -> String {
        if isPutbackAction(action, recoveryStatus: recoveryStatus) {
            // Fail closed: ONLY display "Restored" when status == "succeeded" AND recovery_status == "restored".
            if status == "succeeded" && recoveryStatus == "restored" {
                if let lbl = recoveryLabel, !lbl.isEmpty {
                    return lbl
                }
                return "Restored"
            }
            if status == "cancelled" {
                return "Recovery unverified (cancelled — pull camera battery 10–15s to restore stock)."
            }
            return "Recovery unverified — pull camera battery for 10–15s to restore stock."
        }
        if status == "succeeded" {
            switch action {
            case "selftest":
                return "Self-test passed (simulation only — camera unchanged)."
            case "putback-selftest":
                return "Put-Back dry-run check passed (simulation only — camera unchanged)."
            case "go":
                return "Live RAM apply completed cleanly."
            default:
                return "Completed cleanly."
            }
        }
        if status == "cancelled" {
            return "Cancelled."
        }
        if let err = error, !err.isEmpty {
            return "Failed: \(err)"
        }
        return "Finished: \(status)"
    }

    private func applyTerminalState(
        action: String?,
        status: String,
        recoveryStatus incomingRecoveryStatus: String?,
        recoveryLabel incomingRecoveryLabel: String?,
        error: String?
    ) {
        if let act = action, !act.isEmpty {
            activeJobAction = act
        }
        let effectiveAction = action ?? activeJobAction
        let isPutback = isPutbackAction(effectiveAction, recoveryStatus: incomingRecoveryStatus ?? recoveryStatus)
        if isPutback {
            if status == "succeeded" && incomingRecoveryStatus == "restored" {
                recoveryStatus = "restored"
                recoveryLabel = (incomingRecoveryLabel?.isEmpty == false) ? incomingRecoveryLabel! : "Restored"
            } else {
                // Fail closed: never trust a spoofed or stale recovery_label on any non-restored outcome.
                recoveryStatus = "unverified"
                recoveryLabel = "Recovery unverified"
            }
        } else {
            recoveryStatus = nil
            recoveryLabel = nil
        }
        progressLabel = formatTerminalLabel(
            action: effectiveAction,
            status: status,
            recoveryStatus: recoveryStatus,
            recoveryLabel: recoveryLabel,
            error: error
        )
    }

    private func streamEvents(jobId: String) async {
        defer { isRunning = false }
        var sawDone = false
        do {
            let req = try authorizedRequest(path: "/api/jobs/\(jobId)/events")
            let (bytes, resp) = try await URLSession.shared.bytes(for: req)
            guard (resp as? HTTPURLResponse)?.statusCode == 200 else {
                await pollUntilDone(jobId: jobId)
                return
            }
            var currentEvent = ""
            for try await line in bytes.lines {
                if Task.isCancelled { return }
                if line.hasPrefix("event:") {
                    currentEvent = line.dropFirst(6).trimmingCharacters(in: .whitespaces)
                } else if line.hasPrefix("data:") {
                    let jsonStr = line.dropFirst(5).trimmingCharacters(in: .whitespaces)
                    handleSsePayload(event: currentEvent, jsonText: jsonStr)
                    if currentEvent == "done" {
                        sawDone = true
                        completedJobId = jobId
                        await refreshStatus()
                        return
                    }
                }
            }
            // Clean SSE EOF without a terminal "done" frame: poll final state rather than hanging on "Running...".
            if !sawDone && !Task.isCancelled {
                await pollUntilDone(jobId: jobId)
            }
        } catch {
            if !Task.isCancelled {
                await pollUntilDone(jobId: jobId)
            }
        }
    }

    private func handleSsePayload(event: String, jsonText: String) {
        guard let data = jsonText.data(using: .utf8),
              let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else {
            if event == "done" {
                applyTerminalState(
                    action: activeJobAction,
                    status: "failed",
                    recoveryStatus: isPutbackAction(activeJobAction, recoveryStatus: recoveryStatus) ? "unverified" : nil,
                    recoveryLabel: nil,
                    error: "Unparseable completion payload"
                )
                isRunning = false
            }
            return
        }
        let payloadAction = (obj["action"] as? String).flatMap { $0.isEmpty ? nil : $0 }
        if let act = payloadAction {
            activeJobAction = act
        }
        let payloadRecoveryStatus: String?
        if let rs = obj["recovery_status"] as? String, !rs.isEmpty {
            payloadRecoveryStatus = rs
        } else {
            payloadRecoveryStatus = nil
        }
        let payloadRecoveryLabel: String?
        if let rl = obj["recovery_label"] as? String, !rl.isEmpty {
            payloadRecoveryLabel = rl
        } else {
            payloadRecoveryLabel = nil
        }

        switch event {
        case "log":
            if let line = obj["line"] as? String {
                appendLog(line)
            }
        case "progress":
            if let s = obj["step"] as? Int { progressStep = s }
            if let t = obj["total_steps"] as? Int, t > 0 { progressTotal = t }
            let st = (obj["status"] as? String) ?? "running"
            if st != "running" {
                applyTerminalState(
                    action: payloadAction ?? activeJobAction,
                    status: st,
                    recoveryStatus: payloadRecoveryStatus,
                    recoveryLabel: payloadRecoveryLabel,
                    error: obj["error"] as? String
                )
            } else {
                // Never display "restored" while status == "running"; only surface unverified faults mid-run.
                if payloadRecoveryStatus == "unverified" {
                    recoveryStatus = "unverified"
                    recoveryLabel = "Recovery unverified"
                }
                if let lbl = obj["label"] as? String { progressLabel = lbl }
            }
        case "done":
            let st = (obj["status"] as? String) ?? "failed"
            let errMsg = obj["error"] as? String
            applyTerminalState(
                action: payloadAction ?? activeJobAction,
                status: st,
                recoveryStatus: payloadRecoveryStatus,
                recoveryLabel: payloadRecoveryLabel,
                error: errMsg
            )
            let suffix = recoveryLabel.map { " (\($0))" } ?? ""
            appendLog("=== Job \(st)\(suffix) ===")
            isRunning = false
        default:
            break
        }
    }

    private func pollUntilDone(jobId: String) async {
        while !Task.isCancelled {
            do {
                let req = try authorizedRequest(path: "/api/jobs/\(jobId)")
                let (data, _) = try await URLSession.shared.data(for: req)
                let snap = try JSONDecoder().decode(JobSnapshotDTO.self, from: data)
                if let act = snap.action, !act.isEmpty {
                    activeJobAction = act
                }
                progressStep = snap.step
                progressTotal = max(1, snap.totalSteps)
                logs = snap.lines
                if snap.status != "running" {
                    applyTerminalState(
                        action: snap.action ?? activeJobAction,
                        status: snap.status,
                        recoveryStatus: snap.recoveryStatus,
                        recoveryLabel: snap.recoveryLabel,
                        error: snap.error
                    )
                    completedJobId = jobId
                    isRunning = false
                    await refreshStatus()
                    return
                }
                if snap.recoveryStatus == "unverified" {
                    recoveryStatus = "unverified"
                    recoveryLabel = "Recovery unverified"
                }
                progressLabel = snap.currentLabel
            } catch {
                lastError = "Polling error: \(error.localizedDescription)"
                if isPutbackAction(activeJobAction, recoveryStatus: recoveryStatus) {
                    applyTerminalState(
                        action: activeJobAction,
                        status: "failed",
                        recoveryStatus: "unverified",
                        recoveryLabel: nil,
                        error: lastError
                    )
                }
                isRunning = false
                return
            }
            try? await Task.sleep(nanoseconds: 750_000_000)
        }
    }
}

// MARK: - SwiftUI Views

struct CompanionRootView: View {
    @StateObject private var client = BridgeClient()
    @State private var showPairingSheet = false
    @State private var showLiveConfirm = false
    @State private var showPutbackConfirm = false

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 14) {
                    statusCard
                    safetyCard
                    modeCard
                    optionsCard
                    if client.selectedModeId != "shutter-only" {
                        modulesCard
                    }
                    executionCard
                    applePlatformNoteCard
                }
                .padding(14)
            }
            .background(CinemaTheme.bg.ignoresSafeArea())
            .navigationTitle("a7C II Loader v\(companionAppVersion)")
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button("Pair Bridge") { showPairingSheet = true }
                        .foregroundStyle(CinemaTheme.accent)
                }
            }
            .sheet(isPresented: $showPairingSheet) {
                BridgePairingSheet(config: $client.config) {
                    Task { await client.refreshStatus() }
                }
            }
            .alert("Apply Volatile RAM Suite Over USB?", isPresented: $showLiveConfirm) {
                Button("Cancel", role: .cancel) {}
                Button("Apply Live", role: .destructive) {
                    Task { await client.startJob(action: "go") }
                }
            } message: {
                Text("Ensure camera is cold-booted, Mode dial on STILLS, and USB Connection Mode = Mass Storage. Zero NAND flash is written.")
            }
            .alert("Restore Camera to Stock (Put-Back)?", isPresented: $showPutbackConfirm) {
                Button("Cancel", role: .cancel) {}
                Button("Run Put-Back", role: .destructive) {
                    Task { await client.startPutback(live: true) }
                }
            } message: {
                Text("Runs verified reverse-order volatile RAM Put-Back over USB. If recovery is unverified, power camera OFF and pull the NP-FZ100 battery for 10–15 seconds.")
            }
            .onChange(of: client.selectedModeId) { _ in
                if client.selectedMode.palOnly {
                    client.usePal = true
                    client.useHevc30 = false
                }
                if client.selectedModeId != "5.7k" {
                    client.useSiHevc = false
                }
                if client.selectedModeId != "4k" {
                    client.useLegacy4k = false
                }
                if client.selectedModeId != "4k" && client.selectedModeId != "menus-only" {
                    client.useProBitrate = false
                }
                if client.selectedModeId == "6.5k" || client.selectedModeId == "shutter-only" {
                    client.useHevc25 = false
                }
                if client.selectedModeId == "shutter-only" {
                    client.useHevc30 = false
                    client.usePrecap = false
                    client.useImolaMaster = false
                    client.useTuneGrain = false
                    client.useBtMic = false
                    client.useBtA2dp = false
                    client.useBtEarbudMic = false
                    client.useFieldTriggers = false
                    client.useVintageLens = false
                    client.useWifiGallery = false
                    client.useAppleLivePhoto = false
                    client.useFaceAfBurst = false
                    client.useMelaninLab = false
                    client.useAfPro = false
                    client.useUsbMic = false
                    client.useQrLabs = false
                    client.useSrtMonitor = false
                    client.useAnamorphicIbis = false
                    client.useTcJamsync = false
                    client.useFreedVp = false
                    client.useMidiFiz = false
                    client.useInstaxPrint = false
                    client.useAfSpot = false
                    client.useUnlockLang = false
                    client.useForceEnglish = false
                }
                if client.selectedModeId != "multi" && client.selectedModeId != "menus-only" {
                    client.useLabFf60p2f = false
                }
                if client.selectedModeId != "menus-only" {
                    client.useLabAllfps = false
                    client.useLab6k30pScope = false
                    client.useLabSq240p = false
                    client.useLab58k50p = false
                    client.useLabOg30p4k = false
                    client.useLabScope30p12b = false
                    client.useLabOg1080Hfr = false
                    client.useLabOg1080120p = false
                    client.useLabGate3Pal50 = false
                    client.useLabScope120p = false
                }
            }
            .onChange(of: client.usePal) { isPal in
                if !isPal && !client.selectedMode.palOnly {
                    client.useHevc25 = false
                    client.useLabGate3Pal50 = false
                }
                if isPal {
                    client.useHevc30 = false
                    client.useLab6k30pScope = false
                    client.useLabOg30p4k = false
                    client.useLabScope30p12b = false
                    if client.selectedModeId == "multi" && client.useWakeHeal {
                        client.useLabFf60p2f = false
                    }
                }
            }
        }
    }

    private var statusCard: some View {
        CinemaSectionCard(title: "BRIDGE & USB CAMERA STATUS") {
            HStack {
                Circle()
                    .fill(statusColor)
                    .frame(width: 10, height: 10)
                Text(statusHeadline)
                    .font(.subheadline.bold())
                    .foregroundStyle(CinemaTheme.text)
                Spacer()
                Button("Refresh") {
                    Task { await client.refreshStatus() }
                }
                .buttonStyle(.bordered)
                .tint(CinemaTheme.accent)
            }
            if let err = client.lastError {
                Text(err)
                    .font(.caption)
                    .foregroundStyle(CinemaTheme.red)
            } else if let cam = client.bridgeStatus?.cameras.first {
                if isStuckServiceCamera(cam) {
                    Text("Camera is stuck in Sony Service PID 054C:096F. Unplug USB, turn power OFF, remove the NP-FZ100 battery for 10–15 seconds, then boot in STILLS + Mass Storage.")
                        .font(.caption)
                        .foregroundStyle(CinemaTheme.red)
                } else {
                    Text("\(cam.label) (driver: \(cam.driver))")
                        .font(.caption)
                        .foregroundStyle(CinemaTheme.muted)
                }
            } else {
                Text("Connect bridge host (Mac / Windows / Pi Zero 2 W) to a7C II via USB-C.")
                    .font(.caption)
                    .foregroundStyle(CinemaTheme.muted)
            }
        }
    }

    private func isStuckServiceCamera(_ cam: UsbCameraInfoDTO) -> Bool {
        cam.state == "stuck_service" || cam.vidPid.uppercased() == "054C:096F"
    }

    private var statusColor: Color {
        guard client.connected else { return CinemaTheme.muted }
        guard let cam = client.bridgeStatus?.cameras.first else { return CinemaTheme.accent }
        if isStuckServiceCamera(cam) {
            return CinemaTheme.red
        }
        switch cam.state {
        case "mass_storage": return CinemaTheme.green
        case "service_mode": return CinemaTheme.sky
        default: return CinemaTheme.accent
        }
    }

    private var statusHeadline: String {
        guard client.connected else { return "Bridge Offline — Tap Pair Bridge" }
        guard let cam = client.bridgeStatus?.cameras.first else {
            return "Bridge Online — No Sony Camera Detected"
        }
        if isStuckServiceCamera(cam) {
            return "\(cam.vidPid) · Stuck Service Mode — Power OFF & Pull Battery (10–15s)"
        }
        switch cam.state {
        case "service_mode":
            return "\(cam.vidPid) · Service Mode"
        case "mass_storage":
            return "\(cam.vidPid) · Mass Storage"
        default:
            return "\(cam.vidPid) · Other Sony USB (Switch to Mass Storage)"
        }
    }

    private var safetyCard: some View {
        CinemaSectionCard(title: "100% VOLATILE RAM-ONLY SAFETY") {
            Text("Zero NAND flash writes, zero brick risk. Pull the NP-FZ100 battery for 10–15 seconds to return executable camera memory to 100% stock.")
                .font(.caption)
                .foregroundStyle(CinemaTheme.text)
        }
    }

    private var modeCard: some View {
        CinemaSectionCard(title: "CAPTURE MODE") {
            Picker("Mode", selection: $client.selectedModeId) {
                ForEach(client.modes) { mode in
                    Text("\(mode.title) [\(mode.raster)]").tag(mode.id)
                }
            }
            .pickerStyle(.menu)
            .tint(CinemaTheme.accent)

            Text(client.selectedMode.summary)
                .font(.caption)
                .foregroundStyle(CinemaTheme.muted)
            Text("Playback: \(client.selectedMode.playbackNote)")
                .font(.caption2)
                .foregroundStyle(CinemaTheme.sky)
        }
    }

    private var optionsCard: some View {
        CinemaSectionCard(title: "TV STANDARD, WAKE-HEAL & LAB/CODEC OPTIONS") {
            Picker("TV Standard", selection: $client.usePal) {
                Text("NTSC (24p/60p)").tag(false)
                Text("PAL (25p/50p)").tag(true)
            }
            .pickerStyle(.segmented)
            .disabled(client.selectedMode.palOnly)

            if client.selectedModeId != "shutter-only" {
                Toggle("RAM-only CP Wake-Heal (Proven 911 ms; Off = --no-wake-heal)", isOn: $client.useWakeHeal)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useWakeHeal) { on in
                        if on { client.useAfSpot = false }
                    }

                if client.selectedModeId == "multi" || client.selectedModeId == "menus-only" {
                    Toggle("--lab-ff60p-2f (Gate 2G v2 100% FF 4K 50p/60p)", isOn: $client.useLabFf60p2f)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLabFf60p2f) { on in
                            if on { client.clearOtherLabModes(keeping: .ff60p2f) }
                        }
                }

                Toggle("--imola-master (Imola2 Cinema Master: flat 16x16 SM_NONE + SAO=0 + DBF=-6)", isOn: $client.useImolaMaster)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useImolaMaster) { on in
                        if on { client.useTuneGrain = false }
                    }

                Toggle("--tune-grain (Legacy Wave 25 SAO=0 / DBF=-6; prefer --imola-master)", isOn: $client.useTuneGrain)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useTuneGrain) { on in
                        if on { client.useImolaMaster = false }
                    }

                Toggle("--bt-mic (Camera-Side BT Wireless Mic, Slot #24; Wake-Heal safe)", isOn: $client.useBtMic)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--bt-a2dp (Wireless Bluetooth A2DP Headphone Monitor, 48 kHz SBC; Wake-Heal safe)", isOn: $client.useBtA2dp)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--bt-earbud-mic (Direct BT Earbuds Mic, HFP/mSBC 16->48 kHz; Wake-Heal safe)", isOn: $client.useBtEarbudMic)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--field-triggers (Optical Motion & Acoustic Clap/Snap Field Triggers)", isOn: $client.useFieldTriggers)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--vintage-lens (Vintage Manual Lens Profiles: SD LENSES.CFG + IBIS + Focus Assist)", isOn: $client.useVintageLens)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--wifi-gallery (In-Camera Wi-Fi Instant Photo Gallery & Web Server, Read-Only SD)", isOn: $client.useWifiGallery)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--apple-live-photo (Native Apple Live Photos: 3 s MJPEG .MOV + UUID JPEG)", isOn: $client.useAppleLivePhoto)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--face-af-burst (Face-Only Video AF Hold + Smart Burst Buffer Throttle & Gauge)", isOn: $client.useFaceAfBurst)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--melanin-lab (Real-Tone Melanin Cinema Lab: MST 1–10 False Color + 4 Spectral MLUTs)", isOn: $client.useMelaninLab)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--af-pro (AF Pro & Melanin-Safe Face AE Tuning + Dual-Read Lock Telemetry)", isOn: $client.useAfPro)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--usb-mic (Direct USB-C UAC2 Microphone Input -> 48 kHz BTAB + Dual-Mono Safety)", isOn: $client.useUsbMic)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--qr-labs (Optical QR Labs Config, Sub-Frame Timecode Sync & Crew QR)", isOn: $client.useQrLabs)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--srt-monitor (Wi-Fi Director Monitor: AES-128 SRT + PIN-Locked HTTP MJPEG)", isOn: $client.useSrtMonitor)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--anamorphic-ibis (True Anamorphic IBIS Axis Scaling 1.33x–2.0x + Vertiscope)", isOn: $client.useAnamorphicIbis)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--tc-jamsync (Dual-Mode Timecode Jam-Sync: 3.5 mm LTC + LAN UDP :9042 + TOD RTC)", isOn: $client.useTcJamsync)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--freed-vp (Native FreeD D1 60 Hz Virtual Production UDP + SMPTE RIS camdkit JSON)", isOn: $client.useFreedVp)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--midi-fiz (Zero-Motor USB-C MIDI / HID Cinema FIZ: Focus, Iris, ISO, Shutter, A-B & REC)", isOn: $client.useMidiFiz)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--instax-print (Direct Bluetooth Instax Link Instant Printer: Mini / Square / Wide, 0-film Dry-Run)", isOn: $client.useInstaxPrint)
                    .font(.caption)
                    .tint(CinemaTheme.accent)

                Toggle("--af-spot (Custom Spot AF XS/XL/Bars; sets --no-wake-heal)", isOn: $client.useAfSpot)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useAfSpot) { on in
                        if on { client.useWakeHeal = false }
                    }

                Toggle("--force-english (JP/KR/CN -> English + All-34 Languages, RAM only)", isOn: $client.useForceEnglish)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useForceEnglish) { on in
                        if on { client.useUnlockLang = false }
                    }
                Toggle("--unlock-lang (All-34 Language Unlock for JP/KR/CN bodies, RAM only)", isOn: $client.useUnlockLang)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useUnlockLang) { on in
                        if on { client.useForceEnglish = false }
                    }

                if client.selectedModeId == "menus-only" {
                    Toggle("--lab-allfps (Unified All-FPS 3:2 OG 24/30/60/120p + Lab WH; Proxy=Off)", isOn: $client.useLabAllfps)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLabAllfps) { on in
                            if on { client.clearOtherLabModes(keeping: .allfps) }
                        }
                    Toggle("--lab-sq240p (True 239.76p 10x / 200p 8x V-ROI S&Q + Lab WH; Proxy=Off)", isOn: $client.useLabSq240p)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLabSq240p) { on in
                            if on { client.clearOtherLabModes(keeping: .sq240p) }
                        }
                    Toggle("--lab-58k-50p (5760x2400 12-bit PAL 50p + FF 3.5K 1080p 50/59.94p + Lab WH)", isOn: $client.useLab58k50p)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLab58k50p) { on in
                            if on { client.clearOtherLabModes(keeping: .og58k50p) }
                        }
                    if !client.effectivePal {
                        Toggle("--lab-6k30p-scope (12-bit 6K 5760x2400 2.40:1 @ 29.97p + Lab WH; Proxy=Off)", isOn: $client.useLab6k30pScope)
                            .font(.caption)
                            .tint(CinemaTheme.accent)
                            .onChange(of: client.useLab6k30pScope) { on in
                                if on { client.clearOtherLabModes(keeping: .scope6k30p) }
                            }
                        Toggle("--lab-og30p-4k (FF 4K 3:2 Open Gate @ 29.97p, +20.96 ms, 0 V-ROI)", isOn: $client.useLabOg30p4k)
                            .font(.caption)
                            .tint(CinemaTheme.accent)
                            .onChange(of: client.useLabOg30p4k) { on in
                                if on { client.clearOtherLabModes(keeping: .og30p4k) }
                            }
                        Toggle("--lab-scope30p-12b (12-bit 4K 2.40:1 @ 29.97p, +12.23 ms; Proxy=Off)", isOn: $client.useLabScope30p12b)
                            .font(.caption)
                            .tint(CinemaTheme.accent)
                            .onChange(of: client.useLabScope30p12b) { on in
                                if on { client.clearOtherLabModes(keeping: .scope30p12b) }
                            }
                    }
                    Toggle("--lab-og1080-hfr (1080p 3:2 OG 50/60/100p; Proxy=Off)", isOn: $client.useLabOg1080Hfr)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLabOg1080Hfr) { on in
                            if on { client.clearOtherLabModes(keeping: .og1080Hfr) }
                        }
                    Toggle("--lab-og1080-120p (Winner A4 91.4%-FF 1080p 3:2 @ 119.88p/100p; Proxy=Off)", isOn: $client.useLabOg1080120p)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLabOg1080120p) { on in
                            if on { client.clearOtherLabModes(keeping: .og1080120p) }
                        }
                    if client.effectivePal {
                        Toggle("--lab-gate3-pal50 (PAL 50p 12-bit 2.40:1; Proxy=Off)", isOn: $client.useLabGate3Pal50)
                            .font(.caption)
                            .tint(CinemaTheme.accent)
                            .onChange(of: client.useLabGate3Pal50) { on in
                                if on { client.clearOtherLabModes(keeping: .gate3Pal50) }
                            }
                    }
                    Toggle("--lab-scope120p (FF 2.40:1 @ 120p/100p; Proxy=Off)", isOn: $client.useLabScope120p)
                        .font(.caption)
                        .tint(CinemaTheme.accent)
                        .onChange(of: client.useLabScope120p) { on in
                            if on { client.clearOtherLabModes(keeping: .scope120p) }
                        }
                }
            }

            if client.hasSiliconLabProxyWarning {
                Text("WARNING: Set Movie -> Proxy Recording = Off on camera before recording Silicon Lab high-FPS modes.")
                    .font(.caption2.bold())
                    .foregroundStyle(CinemaTheme.accent)
            }

            if client.effectivePal && client.selectedModeId != "6.5k" && client.selectedModeId != "shutter-only" {
                Toggle("--hevc25 (PAL 25p 10-bit 4:2:2 HEVC)", isOn: $client.useHevc25)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useHevc25) { on in
                        if on {
                            client.useHevc30 = false
                            client.useSiHevc = false
                        }
                    }
            }
            if !client.effectivePal && client.selectedModeId != "shutter-only" {
                Toggle("--hevc30 (NTSC 30p/29.97p 10-bit 4:2:2 HEVC)", isOn: $client.useHevc30)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useHevc30) { on in
                        if on {
                            client.useHevc25 = false
                            client.useSiHevc = false
                        }
                    }
            }
            if client.selectedModeId == "4k" || client.selectedModeId == "menus-only" {
                Toggle("--pro-bitrate (4K & menus-only; multi includes it natively)", isOn: $client.useProBitrate)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
            }
            if client.selectedModeId == "5.7k" {
                Toggle("--si-hevc (5.7K All-Intra HEVC 300M)", isOn: $client.useSiHevc)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.useSiHevc) { on in
                        if on {
                            client.useHevc25 = false
                            client.useHevc30 = false
                        }
                    }
            }
            if client.selectedModeId == "4k" {
                Toggle("--legacy-4k (Unconditional tables)", isOn: $client.useLegacy4k)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
            }
            if client.selectedModeId != "shutter-only" {
                Toggle("--precap (Experimental Pre-Capture; sets --no-sleepers)", isOn: $client.usePrecap)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
                    .onChange(of: client.usePrecap) { on in
                        if on {
                            client.disabledModules.insert("sleepers")
                        }
                    }
            }
        }
    }

    private var modulesCard: some View {
        CinemaSectionCard(title: "CINEMA & UTILITY MODULES (\(client.modules.count))") {
            ForEach(client.modules.filter {
                !$0.openGateOnly ||
                    client.selectedMode.openGate ||
                    (client.hasStandaloneLab && ($0.key == "play2560" || $0.key == "play_cinema")) ||
                    ((client.useLab6k30pScope || client.useLab58k50p) && $0.key == "play57proxy")
            }) { mod in
                let binding = Binding<Bool>(
                    get: { !client.disabledModules.contains(mod.key) },
                    set: { enabled in
                        if enabled {
                            client.disabledModules.remove(mod.key)
                            if mod.key == "big6_pro" { client.disabledModules.remove("big6") }
                            if mod.key == "main_ctrl" { client.disabledModules.remove("fx3") }
                            if mod.key == "sleepers" { client.usePrecap = false }
                        } else {
                            client.disabledModules.insert(mod.key)
                            if mod.key == "big6" { client.disabledModules.insert("big6_pro") }
                            if mod.key == "fx3" { client.disabledModules.insert("main_ctrl") }
                        }
                    }
                )
                Toggle(mod.label, isOn: binding)
                    .font(.caption)
                    .tint(CinemaTheme.accent)
            }
        }
    }

    private var executionCard: some View {
        CinemaSectionCard(title: "EXECUTE & LIVE PROGRESS") {
            HStack(spacing: 10) {
                Button("Simulate (Selftest)") {
                    Task { await client.startJob(action: "selftest") }
                }
                .buttonStyle(.bordered)
                .tint(CinemaTheme.sky)
                .disabled(!client.connected || client.isRunning)

                Button("Apply Live") {
                    showLiveConfirm = true
                }
                .buttonStyle(.borderedProminent)
                .tint(CinemaTheme.accent)
                .foregroundStyle(.black)
                .disabled(!client.connected || client.isRunning)

                Button("Put-Back") {
                    showPutbackConfirm = true
                }
                .buttonStyle(.bordered)
                .tint(CinemaTheme.green)
                .disabled(!client.connected || client.isRunning)

                if client.isRunning {
                    Button("Stop") {
                        Task { await client.cancelActiveJob() }
                    }
                    .buttonStyle(.bordered)
                    .tint(CinemaTheme.red)
                }
            }

            if let recLabel = client.recoveryLabel,
               client.recoveryStatus == "unverified" || (!client.isRunning && client.recoveryStatus == "restored") {
                let isVerifiedRestored = !client.isRunning && client.recoveryStatus == "restored"
                Text(isVerifiedRestored ? recLabel : "Recovery unverified")
                    .font(.caption2.bold())
                    .padding(.horizontal, 8)
                    .padding(.vertical, 3)
                    .background((isVerifiedRestored ? CinemaTheme.green : CinemaTheme.red).opacity(0.18))
                    .foregroundStyle(isVerifiedRestored ? CinemaTheme.green : CinemaTheme.red)
                    .clipShape(Capsule())
            }

            Text(client.progressLabel)
                .font(.caption)
                .foregroundStyle(
                    client.recoveryStatus == "unverified"
                        ? CinemaTheme.red
                        : ((!client.isRunning && client.recoveryStatus == "restored") ? CinemaTheme.green : CinemaTheme.text)
                )
            ProgressView(value: Double(client.progressStep), total: Double(max(1, client.progressTotal)))
                .tint(CinemaTheme.accent)

            VStack(alignment: .leading, spacing: 3) {
                ForEach(Array(client.logs.suffix(16).enumerated()), id: \.offset) { _, line in
                    Text(line)
                        .font(.system(size: 10.5, design: .monospaced))
                        .foregroundStyle(logColor(line))
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .padding(8)
            .background(CinemaTheme.consoleBg)
            .clipShape(RoundedRectangle(cornerRadius: 8))
        }
    }

    private var applePlatformNoteCard: some View {
        CinemaSectionCard(title: "iOS / iPadOS USB ARCHITECTURE NOTE") {
            Text("Unjailbroken iPhone does not permit raw libusb / SCSI vendor transfers over USB-C; iPadOS 16+ direct USB requires an Apple-entitled USBDriverKit .dext. Pairing to our local USB Bridge (Mac, Windows, or $15 Raspberry Pi Zero 2 W on iPhone Hotspot) provides full one-session control without jailbreaking.")
                .font(.caption)
                .foregroundStyle(CinemaTheme.muted)
        }
    }

    private func logColor(_ line: String) -> Color {
        if line.hasPrefix("PASS") || line.hasPrefix("ALL ") { return CinemaTheme.green }
        if line.hasPrefix("FAIL") || line.hasPrefix("STOP") { return CinemaTheme.red }
        if line.hasPrefix("===") || line.contains("Step ") { return CinemaTheme.accent }
        return CinemaTheme.text
    }
}

private struct CinemaSectionCard<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(title)
                .font(.caption2.bold())
                .tracking(0.8)
                .foregroundStyle(CinemaTheme.accent)
            content
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(CinemaTheme.surface)
        .overlay(
            RoundedRectangle(cornerRadius: 12)
                .stroke(CinemaTheme.border, lineWidth: 1)
        )
        .clipShape(RoundedRectangle(cornerRadius: 12))
    }
}

// MARK: - Pairing Sheet (Manual + Pairing URI + Optional Camera QR Scanner)

private struct BridgePairingSheet: View {
    @Binding var config: BridgeConfig
    var onPaired: () -> Void
    @Environment(\.dismiss) private var dismiss

    @State private var hostText = ""
    @State private var portText = "8742"
    @State private var tokenText = ""
    @State private var pairingUriText = ""
    @State private var showScanner = false
    @State private var parseMessage: String?

    var body: some View {
        NavigationStack {
            Form {
                Section("Quick Pairing URI / QR") {
                    TextField("a7cii-bridge://192.168.1.42:8742?token=...", text: $pairingUriText)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                    Button("Parse Pairing URI") {
                        applyUri(pairingUriText)
                    }
                    #if canImport(AVFoundation) && canImport(UIKit) && !targetEnvironment(simulator)
                    Button("Scan Bridge QR Code") {
                        showScanner = true
                    }
                    #endif
                    if let msg = parseMessage {
                        Text(msg).font(.caption).foregroundStyle(CinemaTheme.accent)
                    }
                }

                Section("Manual Connection") {
                    TextField("Bridge Host / IP", text: $hostText)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                    TextField("Port", text: $portText)
                        .keyboardType(.numberPad)
                    SecureField("Session Bearer Token", text: $tokenText)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                }
            }
            .navigationTitle("Pair USB Bridge")
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { dismiss() }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Connect") {
                        config = BridgeConfig(
                            host: hostText.trimmingCharacters(in: .whitespacesAndNewlines),
                            port: Int(portText) ?? 8742,
                            token: tokenText.trimmingCharacters(in: .whitespacesAndNewlines)
                        )
                        onPaired()
                        dismiss()
                    }
                    .disabled(hostText.isEmpty || tokenText.isEmpty)
                }
            }
            .onAppear {
                hostText = config.host
                portText = String(config.port)
                tokenText = config.token
            }
            #if canImport(AVFoundation) && canImport(UIKit) && !targetEnvironment(simulator)
            .sheet(isPresented: $showScanner) {
                QRCodeScannerView { code in
                    showScanner = false
                    pairingUriText = code
                    applyUri(code)
                }
            }
            #endif
        }
    }

    private func applyUri(_ raw: String) {
        if let parsed = BridgeConfig.parsePairingURI(raw) {
            hostText = parsed.host
            portText = String(parsed.port)
            tokenText = parsed.token
            parseMessage = "Parsed bridge \(parsed.host):\(parsed.port)."
        } else {
            parseMessage = "Expected format: a7cii-bridge://<host>:<port>?token=<bearer>"
        }
    }
}

#if canImport(AVFoundation) && canImport(UIKit) && !targetEnvironment(simulator)
private struct QRCodeScannerView: UIViewControllerRepresentable {
    let onFound: (String) -> Void

    func makeUIViewController(context: Context) -> ScannerVC {
        let vc = ScannerVC()
        vc.onFound = onFound
        return vc
    }

    func updateUIViewController(_ uiViewController: ScannerVC, context: Context) {}

    final class ScannerVC: UIViewController, AVCaptureMetadataOutputObjectsDelegate {
        var onFound: ((String) -> Void)?
        private let session = AVCaptureSession()

        override func viewDidLoad() {
            super.viewDidLoad()
            view.backgroundColor = .black
            guard let device = AVCaptureDevice.default(for: .video),
                  let input = try? AVCaptureDeviceInput(device: device),
                  session.canAddInput(input) else {
                return
            }
            session.addInput(input)
            let output = AVCaptureMetadataOutput()
            if session.canAddOutput(output) {
                session.addOutput(output)
                output.setMetadataObjectsDelegate(self, queue: .main)
                output.metadataObjectTypes = [.qr]
            }
            let preview = AVCaptureVideoPreviewLayer(session: session)
            preview.frame = view.layer.bounds
            preview.videoGravity = .resizeAspectFill
            view.layer.addSublayer(preview)
            DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                self?.session.startRunning()
            }
        }

        override func viewWillDisappear(_ animated: Bool) {
            super.viewWillDisappear(animated)
            session.stopRunning()
        }

        func metadataOutput(
            _ output: AVCaptureMetadataOutput,
            didOutput metadataObjects: [AVMetadataObject],
            from connection: AVCaptureConnection
        ) {
            guard let obj = metadataObjects.first as? AVMetadataMachineReadableCodeObject,
                  let text = obj.stringValue else {
                return
            }
            session.stopRunning()
            onFound?(text)
        }
    }
}
#endif
