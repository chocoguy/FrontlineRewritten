import GameController
import SwiftUI

/// The setup screen before the game starts: 1999 mode, the picture and game options,
/// the controls, and (tvOS) the picture size. The choices hold for the whole run,
/// since the game can't change them once it's running.
///
/// On the TV it's two lists side by side for the focus engine; on iPhone and
/// iPad, one list. As the Mac's, except: the field of view is a list (tvOS has
/// no slider), and the disc comes with the app.
struct SetupView: View {
    /// Starts the game; the reason, if it can't.
    let play: () -> String?

    @AppStorage(Settings.renderLines) private var lines = 480
    @AppStorage(Settings.widescreen) private var widescreen = true
    @AppStorage(Settings.msaa) private var msaa = Settings.defaultMsaa
    @AppStorage(Settings.drawDistance) private var drawDistance = Settings.defaultDrawDistance
    @AppStorage(Settings.correctedLighting) private var corrected = false
    @AppStorage(Settings.blobShadows) private var shadows = false
    @AppStorage(Settings.fastSmoke) private var fastSmoke = Settings.defaultFastSmoke
    @AppStorage(Settings.bicubicTextures) private var bicubic = Settings.defaultBicubicTextures
    @AppStorage(Settings.hdTextures) private var hdTextures = Settings.defaultHdTextures
    @AppStorage(Settings.ambientOcclusion) private var occlusion = false
    @AppStorage(Settings.flashLights) private var flashLights = false
    @AppStorage(Settings.rayTracing) private var rayTracing = false
    @AppStorage(Settings.hdr) private var hdr = Settings.defaultHdr
    @AppStorage(Settings.realisticSky) private var realisticSky = Settings.defaultRealisticSky
    @AppStorage(Settings.realisticWater) private var realisticWater = Settings.defaultRealisticWater
    @AppStorage(Settings.realisticEffects) private var realisticEffects = Settings.defaultRealisticEffects
    @AppStorage(Settings.mode1999) private var mode1999 = false
    @AppStorage(Settings.unfairAI) private var unfairAI = false
    @AppStorage(Settings.fieldOfView) private var fieldOfView = 70.0
    @AppStorage(Settings.fullAutoSpringfield) private var fullAutoSpringfield = false
    @AppStorage(Settings.slamFire) private var slamFire = false
    @AppStorage(Settings.carrotRifle) private var carrotRifle = false
    @AppStorage(Settings.pictureSize) private var pictureSize = 1.0
    @AppStorage(Settings.touchControls) private var touchControls = Settings.touchAuto
    @AppStorage(Settings.touchOpacity) private var touchOpacity = 0.6
    @AppStorage(Settings.touchLookSensitivity) private var touchLook = 1.0
    @AppStorage(Settings.touchInvertLook) private var touchInvert = false
    @AppStorage(Settings.pauseInBackground) private var pauseInBackground = true

    @State private var problem: String?
    @State private var gamepad = Self.hasGamepad
    /// (Looked at again as the app comes up: before that it may have no screen yet, and a
    /// TV's mode can change meanwhile.)
    @State private var showsHdr = Settings.screenShowsHdr

    /// The field of views offered, degrees across at 4:3.
    private static let fieldOfViews = Array(stride(from: 70.0, through: 110, by: 5))

    var body: some View {
        NavigationStack {
            #if os(tvOS)
            VStack(spacing: 0) {
                header
                columns
            }
            #else
            list
            #endif
        }
        .onAppear {
            showsHdr = Settings.screenShowsHdr
        }
        .onReceive(NotificationCenter.default.publisher(for: UIApplication.didBecomeActiveNotification)) { _ in
            showsHdr = Settings.screenShowsHdr
        }
        .onReceive(NotificationCenter.default.publisher(for: .GCControllerDidConnect)) { _ in
            gamepad = Self.hasGamepad
        }
        .onReceive(NotificationCenter.default.publisher(for: .GCControllerDidDisconnect)) { _ in
            gamepad = Self.hasGamepad
        }
    }

    /// The title, fixed above the lists on a solid bar so they don't scroll
    /// under it (a navigation title let rows show through, 2026-11-14).
    private var header: some View {
        Text("Frontline Rewritten")
            .font(.title2.bold())
            .frame(maxWidth: .infinity)
            .padding(.top, 20)
            .padding(.bottom, 24)
            .background(Color(white: 0.08).ignoresSafeArea(edges: [.top, .horizontal]))
            .zIndex(1)
    }

    #if os(iOS)
    /// One list on iPhone and iPad.
    private var list: some View {
        Form {
            playSection
            modeSection
            pictureSection
            gameSection
            weaponsSection
            ModsSection()
            controlsSection
            touchSection
            Section("App") {
                Toggle("Pause when the app is in the background", isOn: $pauseInBackground)
            }
        }
        .navigationTitle("Frontline Rewritten")
    }
    #endif

    private var columns: some View {
        // Two lists side by side, to use the TV's width: starting the game
        // and the picture on the left, the rest on the right. The focus
        // engine moves between them, and each scrolls on its own.
        HStack(alignment: .top, spacing: 40) {
            Form {
                playSection
                modeSection
                pictureSection
            }
            .frame(maxWidth: .infinity)
            Form {
                gameSection
                weaponsSection
                ModsSection()
                controlsSection
                screenSection
            }
            .frame(maxWidth: .infinity)
        }
    }

    private var playSection: some View {
        Section {
            Button("Play") {
                problem = play()
            }
            if let problem {
                Text(problem).foregroundStyle(.red)
            }
            #if os(tvOS)
            if !gamepad {
                Text("No game controller is connected. The Siri Remote works the menus; playing needs a controller.")
                    .foregroundStyle(.secondary)
            }
            #endif
        }
    }

    private var modeSection: some View {
        Section {
            Toggle(isOn: $mode1999) {
                Text("1999 mode")
                Text("The game as on a console of 1999: 320 × 224 pixels at 4:3, few colors, small textures that bend and shimmer, and crunchy sound. Health doesn't come back by itself: look for health packs. The picture settings below don't count while it's on.")
            }
        }
    }

    private var pictureSection: some View {
        Section("Picture") {
            ChoiceRow("Resolution", selection: $lines, options: Settings.resolutions.map { ($0.lines, $0.name) })
            Toggle("Widescreen", isOn: $widescreen)
            ChoiceRow("Anti-aliasing", selection: $msaa, options: [(1, "Off (original)"), (4, "4× MSAA")])
            if HdTextures.folder != nil {
                ChoiceRow("Textures", selection: $hdTextures, options: [(false, "Original"), (true, "HD")])
            }
            ChoiceRow("Texture filtering", selection: $bicubic,
                      options: [(false, "Bilinear (original)"), (true, "Bicubic")])
            ChoiceRow("Draw distance", selection: $drawDistance,
                      options: Settings.drawDistances.map { ($0.times, $0.name) })
            ChoiceRow("Sky", selection: $realisticSky, options: Self.originalOrRealistic)
            ChoiceRow("Water", selection: $realisticWater, options: Self.originalOrRealistic)
            ChoiceRow("Effects", selection: $realisticEffects, options: Self.originalOrRealistic)
            if Self.raysSupported {
                ChoiceRow("Ray tracing", selection: $rayTracing, options: [(false, "Off (original)"), (true, "On")])
                if rays {
                    Text("Ray tracing uses Corrected lighting and Flash lighting, so both are on with it.")
                        .foregroundStyle(.secondary)
                }
            }
            if showsHdr {
                ChoiceRow("HDR", selection: $hdr, options: [(false, "Off (original)"), (true, "On")])
                #if os(tvOS)
                if hdr {
                    Text("Gunfire, fire, the sun and the moon are brighter than white. The TV switches to HDR as the game starts, with Match Dynamic Range on in the Apple TV's Settings, under Video and Audio, Match Content.")
                        .foregroundStyle(.secondary)
                }
                #endif
            }
            ChoiceRow("Lighting", selection: withRays($corrected), options: [(false, "Original"), (true, "Corrected")])
                .disabled(rays)
            ChoiceRow("Ambient occlusion", selection: $occlusion, options: [(false, "Off (original)"), (true, "On")])
            ChoiceRow("Flash lighting", selection: withRays($flashLights), options: [(false, "Off (original)"), (true, "On")])
                .disabled(rays)
            ChoiceRow("Shadows", selection: $shadows, options: [(false, "Off (original)"), (true, "Blob")])
            ChoiceRow("Smoke", selection: $fastSmoke, options: [(true, "Fast"), (false, "Full resolution")])
        }
        .disabled(mode1999)
    }

    /// Chips that trace in hardware.
    private static let raysSupported = FrontlineRayTracingSupported()
    private var rays: Bool { rayTracing && Self.raysSupported }

    /// A setting that ray tracing has on, whatever was chosen for it.
    private func withRays(_ choice: Binding<Bool>) -> Binding<Bool> {
        rays ? .constant(true) : choice
    }

    private static let originalOrRealistic = [(value: false, name: "Original"), (value: true, name: "Realistic")]

    private var gameSection: some View {
        Section("Game") {
            ChoiceRow("Field of view", selection: $fieldOfView, options: Self.fieldOfViews.map { degrees in
                (degrees, degrees == 70 ? "70° (original)" : "\(Int(degrees))°")
            })
            Toggle(isOn: $unfairAI) {
                Text("Unfair AI")
                Text("On Hard: enemies aim perfectly, know where you are, hit twice as hard, don't flinch, punch rapidly up close and have three times the health."
                    + (mode1999 ? "" : " Yours comes back more slowly."))
            }
        }
    }

    private var weaponsSection: some View {
        Section("Weapons") {
            Toggle(isOn: $fullAutoSpringfield) {
                Text("Full Auto Springfield")
                Text("The Springfield fires for as long as the trigger is held.")
            }
            Toggle(isOn: $slamFire) {
                Text("Winchester slam fire")
                Text("Held, the Winchester 1897 fires each time its pump closes, about twice as fast.")
            }
            Toggle(isOn: $carrotRifle) {
                Text("Carrot Rifle")
                Text("A sniper rifle made of a carrot, beside your other guns in every single-player stage.")
            }
        }
    }

    private var controlsSection: some View {
        Section("Controls") {
            NavigationLink("Controller buttons") {
                PadBindingsView().navigationTitle("Controller Buttons")
            }
        }
    }

    #if os(iOS)
    private var touchSection: some View {
        Section {
            ChoiceRow("Touch controls", selection: $touchControls, options: [
                (Settings.touchAuto, "Auto"), (Settings.touchAlways, "Always"), (Settings.touchOff, "Off"),
            ])
            ChoiceRow("Opacity", selection: $touchOpacity, options: Settings.touchOpacities.map { ($0.value, $0.name) })
            VStack(alignment: .leading) {
                Text("Look speed")
                Slider(value: $touchLook, in: 0.25...4)
            }
            Toggle("Invert look", isOn: $touchInvert)
        } header: {
            Text("Touch")
        } footer: {
            Text("Auto hides the touch controls while a game controller is played; touching the screen brings them back. Drag on the right side to look.")
        }
    }
    #endif

    private var screenSection: some View {
        Section("Screen") {
            ChoiceRow("Picture size", selection: $pictureSize,
                      options: Settings.pictureSizes.map { ($0.share, $0.name) })
            Text("Shrinks the picture for TVs that cut off its edges.").foregroundStyle(.secondary)
        }
    }

    private static var hasGamepad: Bool {
        GCController.controllers().contains { $0.extendedGamepad != nil }
    }
}
