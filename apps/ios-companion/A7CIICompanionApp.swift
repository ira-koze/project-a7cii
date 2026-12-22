import SwiftUI
#if canImport(UIKit)
import UIKit
#endif
#if canImport(AVFoundation)
import AVFoundation
#endif

// MARK: - Sony a7C II (ILCE-7CM2, Ver. 2.01) Native iOS / iPadOS SwiftUI Companion
//
// Honest Apple Sandbox Architecture:
//   - Unjailbroken iPhone cannot issue raw libusb / SCSI vendor transfers over USB-C.
//   - iPadOS 16+ direct USB requires an Apple-entitled USBDriverKit .dext
//     (com.apple.developer.driverkit.transport.usb scoped to VID 0x054C).
//   - Therefore this native SwiftUI app connects over local Wi-Fi or Personal Hotspot
//     to apps/bridge/bridge_server.py (Mac, Windows, or $15 pocket Raspberry Pi Zero 2 W)
//     using a per-session 256-bit Bearer token and live SSE streaming.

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
            id: "multi", title: "6-Mode Open Gate Switcher (Recommended)", raster: "Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1",
            aspect: "Live Menu", palOnly: false, openGate: true, recommended: true,
            summary: "Live MENU > Shooting > Image Quality/Rec > Open Gate 6-mode switcher (Off 16:9, 4K 3:2, 4K 2.4:1 3840x1600, 5.7K 3:2, 5.7K 2.4:1, 6.9K 2.4:1 @ 24p/25p; centered 1:1 2.4:1 crop; boots 4K 3:2; auto-safe 30/50/60/120p & S&Q). Natively includes 4K Pro Bitrate (200M L5.2 / 280M / 150M), 5.7K/6.9K 300M & 190M and stock 16M 10-bit HEVC L4.1 Proxy.",
            playbackNote: "Native 4K 3:2 / 4K 2.4:1 / 1080p 3:2 playback (incl. XAVC S-I + 90-vsync 1.5s underflow grace) + automatic Proxy Playback Redirect v2 (Cave 2 cross-codec reopen + 720p 24p fix + zero-wedge No-Proxy recovery) & per-clip 2.4:1/3:2/16:9 aspect ratio for 5.7K & 6.9K."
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
        ModuleToggleInfo(key: "shutter", cliFlag: "--no-shutter", label: "Shutter Angle v22", description: "Post-cpapp closed-loop sync (0 ghost 1/24-1/48-1/96 mismatch, appfw_lock + projected *0x285f130 convergence).", openGateOnly: false),
        ModuleToggleInfo(key: "cineei", cliFlag: "--no-cineei", label: "Dual-CPU True Cine EI v4", description: "ISO 800 / 3200 Dual Native ISO + Cine EI Quick.", openGateOnly: false),
        ModuleToggleInfo(key: "fx3", cliFlag: "--no-fx3", label: "FX3 + Film Look Pack v3", description: "FL2/FL3, Embed LUT (0 dupes), Cinema Clip Naming, Speed Boost.", openGateOnly: false),
        ModuleToggleInfo(key: "big6", cliFlag: "--no-big6", label: "Big6 Home Screen v2", description: "Swipe-Down FX3/FX2 Home Screen.", openGateOnly: false),
        ModuleToggleInfo(key: "big6_pro", cliFlag: "--no-big6-pro", label: "Big6 Pro UX", description: "1-button HOME Custom Key, Preset Focus/Zoom 1..5, Cinema Fn.", openGateOnly: false),
        ModuleToggleInfo(key: "main_ctrl", cliFlag: "--no-main-ctrl", label: "Main Control Cinema UX v2", description: "Main 1 (1,16) & Main 2 (2,17) Cinema Scopes + Stills (1,19) Open Gate + distinct 70x60 icons.", openGateOnly: false),
        ModuleToggleInfo(key: "dsq", cliFlag: "--no-dsq", label: "Universal EVF/LCD/HDMI Anamorphic De-Squeeze (Off, 1.33x..2.0x, V)", description: "evffill_c2_v1 (L16) + dsqmenu_c2_v2 (L37): EVF + Rear LCD + HDMI de-squeeze & per-clip playback aspect (defaults Off).", openGateOnly: false),
        ModuleToggleInfo(key: "focusmap_og", cliFlag: "--no-focusmap-og", label: "Focus Map 45/45 Open Gate Fix", description: "focusmap_og_c2_v1 (L16, cpapp 0x00a45344 bls->b): full 3:2 Open Gate edge-to-edge Focus Map (0 OOB, bit-identical in 16:9).", openGateOnly: false),
        ModuleToggleInfo(key: "markers_og", cliFlag: "--no-markers-og", label: "Full Open Gate & CinemaScope Markers + Grid Lines", description: "markers_og_c2_v1 (L19, appFw.so RX cave): full 3:2 Open Gate & 2.4:1 CinemaScope Sony Shooting Markers, Aspect Markers, Safety Zone, Guideframe, Center Marker, red REC border & free Grid Lines 1..4 (0 paid licenses, live DSQ).", openGateOnly: false),
        ModuleToggleInfo(key: "sleepers", cliFlag: "--no-sleepers", label: "14 Non-Licensed Sleepers", description: "16:9 Marker, Face Memory, Audio Vol 0..5, Vertical HUD, Stills-only Shoot Timing Display.", openGateOnly: false),
        ModuleToggleInfo(key: "battery", cliFlag: "--no-battery", label: "3rd-Party Battery % Fix", description: "Restores XX% readout & clears 0x450 nag.", openGateOnly: false),
        ModuleToggleInfo(key: "cinema_pro", cliFlag: "--no-cinema-pro", label: "Cinema Pro Gems Pack", description: "11 non-licensed FX3/FX2/a1II cinema workflow unlocks.", openGateOnly: false),
        ModuleToggleInfo(key: "frontier", cliFlag: "--no-frontier", label: "Frontier Cinema Pack", description: "Bright Mon Focus Mag, S1/S2 Recall Hold, Audio Level Display, 20s Power Save.", openGateOnly: false),
        ModuleToggleInfo(key: "scopes", cliFlag: "--no-scopes", label: "6-Mode Zero-Ghosting NEON Cinema Scopes OSD", description: "Full 640x480 OG / 640x300 CS / EVF / De-Squeeze viewport + crisp 352x20 IRE Legend Bar under Sony HUD.", openGateOnly: false),
        ModuleToggleInfo(key: "film_rolls", cliFlag: "--no-film-rolls", label: "Film Rolls (Photochemical Engine v2, Photo==Movie)", description: "film_rolls_c2_v1 (L37): Region 14 Movie GamDir[41..44][0..5] + pure-RAM cur_cl->ST->cur_cl bounce + 1.00x Photo==Movie parity & strong Roll A vs B separation.", openGateOnly: false),
        ModuleToggleInfo(key: "xpan", cliFlag: "--no-xpan", label: "XPan / Pano Crop (65:24 & 2.35:1) + 60 fps OSD Toasts", description: "xpan_cp_c2_v1 (L16) + xpan_stills_c2_v1 (L37): atomic pending_alias coalescing + CP-reload self-heal + 3.0s RED CP-reload toast + crisp Pano toasts.", openGateOnly: false),
        ModuleToggleInfo(key: "stills_fx", cliFlag: "--no-stills-fx", label: "Stills Film FX (Direct DCT Grain / NEON Halation / Double Exp)", description: "stills_fx_c2_v1 (L37): Direct DCT-domain seamless coprime 35mm grain (~0.7-0.85s) + hybrid highlight-only NEON halation (~1.0-1.35s), 2x smaller JPEGs, 1c==4c bit-exact.", openGateOnly: false),
        ModuleToggleInfo(key: "play2560", cliFlag: "--no-play2560", label: "All-OG 4K/5.7K/6.9K + 1080p Playback + Underflow Fix", description: "Valid L5.2/L6.0 level_idc, 6-way chk_h6 + avdec_og_c2_v2 90-vsync 1.5s underflow grace (VIPT) + native Imola2 playback.", openGateOnly: true),
        ModuleToggleInfo(key: "play57proxy", cliFlag: "--no-play57proxy", label: ">4K Proxy Redirect, Cross-Codec Reopen & Aspect Bridge v2", description: "Cave 2 cross-codec open_fmt/reopen_flag state machine + 720p 24p proxy fix + zero-wedge No-Proxy recovery + per-clip aspect bridge.", openGateOnly: true),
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

    enum CodingKeys: String, CodingKey {
        case platform, cameras
        case bridgeVersion = "bridge_version"
        case lanEnabled = "lan_enabled"
        case suiteAvailable = "suite_available"
        case usbError = "usb_error"
        case activeJobId = "active_job_id"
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
    let disabledModules: [String]
    let action: String

    enum CodingKeys: String, CodingKey {
        case mode, pal, hevc25, hevc30, precap, action
        case proBitrate = "pro_bitrate"
        case siHevc = "si_hevc"
        case legacy4k = "legacy_4k"
        case disabledModules = "disabled_modules"
    }
}

struct JobSnapshotDTO: Codable {
    let jobId: String
    let status: String
    let step: Int
    let totalSteps: Int
    let currentLabel: String
    let exitCode: Int?
    let error: String?
    let lines: [String]
    let warnings: [String]?

    enum CodingKeys: String, CodingKey {
        case status, step, error, lines, warnings
        case jobId = "job_id"
        case totalSteps = "total_steps"
        case currentLabel = "current_label"
        case exitCode = "exit_code"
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
    @Published var useHevc25: Bool = false
    @Published var useHevc30: Bool = false
    @Published var useProBitrate: Bool = false
    @Published var useSiHevc: Bool = false
    @Published var useLegacy4k: Bool = false
    @Published var usePrecap: Bool = false
    @Published var disabledModules: Set<String> = []

    @Published var activeJobId: String?
    @Published var isRunning = false
    @Published var progressStep = 0
    @Published var progressTotal = 1
    @Published var progressLabel = "Pair with local USB bridge to scan camera & apply."
    @Published var logs: [String] = []
    @Published var lastError: String?

    private var streamTask: Task<Void, Never>?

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
            bridgeStatus = try JSONDecoder().decode(BridgeStatusDTO.self, from: data)
            connected = true
            lastError = nil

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

    func startJob(action: String) async {
        guard config.isConfigured else {
            lastError = "Pair with your USB bridge first."
            return
        }
        let payload = JobCreatePayload(
            mode: selectedModeId,
            pal: effectivePal,
            hevc25: useHevc25,
            hevc30: !effectivePal && selectedModeId != "shutter-only" ? useHevc30 : false,
            proBitrate: (selectedModeId == "4k" || selectedModeId == "menus-only") ? useProBitrate : false,
            siHevc: selectedModeId == "5.7k" ? useSiHevc : false,
            legacy4k: selectedModeId == "4k" ? useLegacy4k : false,
            precap: selectedModeId != "shutter-only" ? usePrecap : false,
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
            activeJobId = snap.jobId
            isRunning = true
            progressStep = snap.step
            progressTotal = max(1, snap.totalSteps)
            progressLabel = "Running \(action) (\(selectedModeId))..."
            lastError = nil
            appendLog("=== Job \(snap.jobId) started (\(action), mode=\(selectedModeId)) ===")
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

    func cancelActiveJob() async {
        guard let jobId = activeJobId else { return }
        if let req = try? authorizedRequest(path: "/api/jobs/\(jobId)/cancel", method: "POST", body: Data("{}".utf8)) {
            _ = try? await URLSession.shared.data(for: req)
            appendLog("Cancel requested for job \(jobId).")
        }
    }

    private func streamEvents(jobId: String) async {
        defer { isRunning = false }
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
                        await refreshStatus()
                        return
                    }
                }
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
            return
        }
        switch event {
        case "log":
            if let line = obj["line"] as? String {
                appendLog(line)
            }
        case "progress":
            if let s = obj["step"] as? Int { progressStep = s }
            if let t = obj["total_steps"] as? Int, t > 0 { progressTotal = t }
            if let lbl = obj["label"] as? String { progressLabel = lbl }
        case "done":
            let st = (obj["status"] as? String) ?? "done"
            progressLabel = st == "succeeded" ? "Completed cleanly." : "Finished: \(st)"
            appendLog("=== Job \(st) ===")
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
                progressStep = snap.step
                progressTotal = max(1, snap.totalSteps)
                progressLabel = snap.currentLabel
                logs = snap.lines
                if snap.status != "running" {
                    isRunning = false
                    await refreshStatus()
                    return
                }
            } catch {
                lastError = "Polling error: \(error.localizedDescription)"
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
            .navigationTitle("a7C II Cinema Loader")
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
                }
            }
            .onChange(of: client.usePal) { isPal in
                if !isPal && !client.selectedMode.palOnly {
                    client.useHevc25 = false
                }
                if isPal {
                    client.useHevc30 = false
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
                Text("\(cam.label) (driver: \(cam.driver))")
                    .font(.caption)
                    .foregroundStyle(CinemaTheme.muted)
            } else {
                Text("Connect bridge host (Mac / Windows / Pi Zero 2 W) to a7C II via USB-C.")
                    .font(.caption)
                    .foregroundStyle(CinemaTheme.muted)
            }
        }
    }

    private var statusColor: Color {
        guard client.connected else { return CinemaTheme.muted }
        guard let state = client.bridgeStatus?.cameras.first?.state else { return CinemaTheme.accent }
        switch state {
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
        CinemaSectionCard(title: "TV STANDARD & CODEC OPTIONS") {
            Picker("TV Standard", selection: $client.usePal) {
                Text("NTSC (24p)").tag(false)
                Text("PAL (25p)").tag(true)
            }
            .pickerStyle(.segmented)
            .disabled(client.selectedMode.palOnly)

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
        CinemaSectionCard(title: "CINEMA & UTILITY MODULES") {
            ForEach(client.modules.filter { !$0.openGateOnly || client.selectedMode.openGate }) { mod in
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

                if client.isRunning {
                    Button("Stop") {
                        Task { await client.cancelActiveJob() }
                    }
                    .buttonStyle(.bordered)
                    .tint(CinemaTheme.red)
                }
            }

            Text(client.progressLabel)
                .font(.caption)
                .foregroundStyle(CinemaTheme.text)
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
