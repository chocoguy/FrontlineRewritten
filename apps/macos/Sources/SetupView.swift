import SwiftUI

/// The setup screen before the game starts: 1999 mode, the picture (render resolution,
/// widescreen, anti-aliasing, draw distance, sky, water, effects, HDR, lighting), the HD
/// textures and Unfair AI.
/// The choices hold for the whole run, since the game can't change them once it's
/// running.
struct SetupView: View {
    let play: () -> Void

    @AppStorage(Settings.renderLines) private var lines = 480
    @AppStorage(Settings.widescreen) private var widescreen = false
    @AppStorage(Settings.msaa) private var msaa = Settings.defaultMsaa
    @AppStorage(Settings.drawDistance) private var drawDistance = Settings.defaultDrawDistance
    @AppStorage(Settings.correctedLighting) private var corrected = false
    @AppStorage(Settings.blobShadows) private var shadows = false
    @AppStorage(Settings.fastSmoke) private var fastSmoke = Settings.defaultFastSmoke
    @AppStorage(Settings.bicubicTextures) private var bicubic = Settings.defaultBicubicTextures
    @AppStorage(Settings.ambientOcclusion) private var occlusion = false
    @AppStorage(Settings.flashLights) private var flashLights = false
    @AppStorage(Settings.rayTracing) private var rayTracing = false
    @AppStorage(Settings.hdr) private var hdr = Settings.defaultHdr
    @AppStorage(Settings.realisticSky) private var realisticSky = Settings.defaultRealisticSky
    @AppStorage(Settings.realisticWater) private var realisticWater = Settings.defaultRealisticWater
    @AppStorage(Settings.realisticEffects) private var realisticEffects = Settings.defaultRealisticEffects
    @AppStorage(Settings.unfairAI) private var unfairAI = false
    @AppStorage(Settings.mode1999) private var mode1999 = false
    @AppStorage(Disc.key) private var discFolder = ""
    @State private var showsHdr = Settings.screenShowsHdr

    var body: some View {
        VStack(spacing: 20) {
            VStack(spacing: 4) {
                Text("Frontline Rewritten")
                    .font(.largeTitle.weight(.bold))
                Text(BuildStamp.text)
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .textSelection(.enabled)
                    .help(Bundle.main.bundlePath)
            }

            Form {
                Section {
                    Toggle("1999 mode", isOn: $mode1999)
                    Text("The game as on a console of 1999: 320 × 224 pixels at 4:3, few colors, small textures that bend and shimmer, and crunchy sound. Health doesn't come back by itself: look for health packs. The picture settings below don't count while it's on.")
                        .foregroundStyle(.secondary)
                }

                Section("Picture") {
                    Picker("Resolution", selection: $lines) {
                        ForEach(Settings.resolutions, id: \.lines) { resolution in
                            Text(label(resolution.name, lines: resolution.lines)).tag(resolution.lines)
                        }
                    }
                    Toggle("Widescreen", isOn: $widescreen)
                    Picker("Anti-aliasing", selection: $msaa) {
                        Text("Off (original)").tag(1)
                        Text("4× MSAA").tag(4)
                    }
                    Picker("Texture filtering", selection: $bicubic) {
                        Text("Bilinear (original)").tag(false)
                        Text("Bicubic").tag(true)
                    }
                    Picker("Draw distance", selection: $drawDistance) {
                        ForEach(Settings.drawDistances, id: \.times) { distance in
                            Text(distance.name).tag(distance.times)
                        }
                    }
                    Picker("Sky", selection: $realisticSky) {
                        Text("Original").tag(false)
                        Text("Realistic").tag(true)
                    }
                    Picker("Water", selection: $realisticWater) {
                        Text("Original").tag(false)
                        Text("Realistic").tag(true)
                    }
                    Picker("Effects", selection: $realisticEffects) {
                        Text("Original").tag(false)
                        Text("Realistic").tag(true)
                    }
                    Picker("Ray tracing", selection: Binding(get: { rays }, set: { rayTracing = $0 })) {
                        Text("Off (original)").tag(false)
                        Text("On").tag(true)
                    }
                    .disabled(!raysSupported)
                    if !raysSupported {
                        Text("Ray tracing needs a Mac with an M3 or later.")
                            .foregroundStyle(.secondary)
                    }
                    Picker("HDR", selection: Binding(get: { hdr && showsHdr }, set: { hdr = $0 })) {
                        Text("Off (original)").tag(false)
                        Text("On").tag(true)
                    }
                    .disabled(!showsHdr)
                    Text(showsHdr
                        ? "Gunfire, fire, the sun and the moon are brighter than white."
                        : "This screen isn't showing HDR. If it can, turn on High Dynamic Range for it in System Settings › Displays.")
                        .foregroundStyle(.secondary)
                    Picker("Lighting", selection: withRays($corrected)) {
                        Text("Original").tag(false)
                        Text("Corrected").tag(true)
                    }
                    .disabled(rays)
                    Picker("Ambient occlusion", selection: $occlusion) {
                        Text("Off (original)").tag(false)
                        Text("On").tag(true)
                    }
                    Picker("Flash lighting", selection: withRays($flashLights)) {
                        Text("Off (original)").tag(false)
                        Text("On").tag(true)
                    }
                    .disabled(rays)
                    Picker("Shadows", selection: $shadows) {
                        Text("Off (original)").tag(false)
                        Text("Blob").tag(true)
                    }
                    Picker("Smoke", selection: $fastSmoke) {
                        Text("Fast").tag(true)
                        Text("Full resolution").tag(false)
                    }
                    if rays {
                        Text("Ray tracing uses Corrected lighting and Flash lighting, so both are on with it.")
                            .foregroundStyle(.secondary)
                    } else if corrected {
                        Text("Corrected lighting lights characters and props from the level's light directions, not from the camera.")
                            .foregroundStyle(.secondary)
                    } else if lines >= 2160 && msaa > 1 {
                        Text("4K with 4× MSAA is the most demanding picture; slower Macs may not keep 60 fps.")
                            .foregroundStyle(.secondary)
                    } else if lines >= 2160 {
                        Text("4K renders about 20 times the original's pixels; slower Macs may not keep 60 fps.")
                            .foregroundStyle(.secondary)
                    } else if widescreen {
                        Text("Levels fill the screen's shape; menus and movies stay 4:3.")
                            .foregroundStyle(.secondary)
                    }
                }
                .disabled(mode1999)

                HdTexturesSection()

                Section("Enemies") {
                    Toggle("Unfair AI", isOn: $unfairAI)
                    Text("On Hard: enemies aim perfectly, know where you are, hit twice as hard, don't flinch, punch rapidly up close and have three times the health."
                        + (mode1999 ? "" : " Yours comes back more slowly."))
                        .foregroundStyle(.secondary)
                }

                Section("Disc") {
                    LabeledContent("Extracted disc") {
                        HStack {
                            Text(discName).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
                            Button("Change…") {
                                Disc.choose()
                            }
                        }
                    }
                }
            }
            .formStyle(.grouped)
            // Scrolls only when the window is too short for all of it.
            .frame(width: 480)
            .frame(minHeight: 300, idealHeight: 862, maxHeight: 862)

            Button(action: play) {
                Text("Play").frame(width: 120)
            }
            .keyboardShortcut(.defaultAction)
            .controlSize(.large)
        }
        .padding(24)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Color(nsColor: .windowBackgroundColor))
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didChangeScreenParametersNotification)) { _ in
            showsHdr = Settings.screenShowsHdr
        }
    }

    private var raysSupported: Bool { FrontlineRayTracingSupported() }
    private var rays: Bool { rayTracing && raysSupported }

    /// A setting that ray tracing has on, whatever was chosen for it.
    private func withRays(_ choice: Binding<Bool>) -> Binding<Bool> {
        rays ? .constant(true) : choice
    }

    private var discName: String {
        if let folder = Disc.current() {
            return (folder as NSString).abbreviatingWithTildeInPath
        }
        return discFolder.isEmpty ? "Not chosen" : "Not found"
    }

    /// "1080p · 1920 × 1080 (2.41×)": the render size at this resolution
    /// (as RenderScale works it out: widescreen's 448 lines fill the height).
    private func label(_ name: String, lines: Int) -> String {
        let width = Settings.renderWidth(aspect: widescreen ? Settings.screenAspect : nil)
        let scale = Double(lines) / (width > 640 ? 448 : 480)
        let size = "\(Int((Double(width) * scale).rounded())) × \(Int((448 * scale).rounded()))"
        if lines == 480 {
            return "\(name) · \(size)"
        }
        let factor = scale == scale.rounded() ? String(format: "%.0f×", scale) : String(format: "%g×", scale)
        return "\(name) · \(size) (\(factor))"
    }
}
