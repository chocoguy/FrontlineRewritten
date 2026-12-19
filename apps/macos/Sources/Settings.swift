import AppKit
import GameController
import SwiftUI

/// The Mac's screen, for the shared settings (SettingsKeys.swift), and the
/// Settings window.
extension Settings {
    /// How fast the main screen refreshes, in Hz.
    @MainActor static var screenRate: Int {
        NSScreen.main?.maximumFramesPerSecond ?? 60
    }

    /// The display's width / height, which widescreen follows.
    @MainActor static var screenAspect: CGFloat {
        guard let frame = NSScreen.main?.frame, frame.height > 0 else {
            return 16.0 / 9.0
        }
        return frame.width / frame.height
    }
}

struct SettingsView: View {
    @AppStorage(Settings.mouseSensitivity) private var sensitivity = 1.0
    @AppStorage(Settings.invertMouse) private var invert = false
    @AppStorage(Settings.pauseInBackground) private var pauseInBackground = true
    @AppStorage(Settings.fieldOfView) private var fieldOfView = 70.0
    @AppStorage(Settings.fullAutoSpringfield) private var fullAutoSpringfield = false
    @AppStorage(Settings.ironSights) private var ironSights = true
    @AppStorage(Settings.regenHealth) private var regenHealth = true
    @AppStorage(Settings.showCompass) private var showCompass = true
    @AppStorage(Settings.enemyGrenades) private var enemyGrenades = true
    @AppStorage(Settings.squadAI) private var squadAI = true
    @AppStorage(Settings.rewrittenWeapons) private var rewrittenWeapons = true
    @AppStorage(Settings.colorPalette) private var colorPalette = true
    @AppStorage(Settings.gameMode) private var mode = Settings.classic
    @AppStorage(Settings.widescreen) private var widescreen = false
    @State private var showingPadBindings = false

    var body: some View {
        Form {
            Section("Game") {
                Toggle("Pause when Frontline is in the background", isOn: $pauseInBackground)
            }
            Section("View") {
                Slider(value: mode == Settings.rewritten ? $fieldOfView : .constant(70),
                       in: Settings.fieldOfViews, step: 1) {
                    Text("Field of view")
                } minimumValueLabel: {
                    Text("70°")
                } maximumValueLabel: {
                    Text("110°")
                }
                .disabled(mode != Settings.rewritten)
                Text(fieldOfViewNote).foregroundStyle(.secondary)
                Picker("Color palette", selection: mode == Settings.rewritten ? $colorPalette : .constant(false)) {
                    Text("Original").tag(false)
                    Text("Vivid").tag(true)
                }
                .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Vivid makes the picture warmer and more colorful: greener grass, bluer skies, less gray haze. D-Day keeps the original's gray."
                     : "Classic keeps the original colors.")
                    .foregroundStyle(.secondary)
            }
            Section("Weapons") {
                Toggle("Rewritten weapons",
                       isOn: mode == Settings.rewritten ? $rewrittenWeapons : .constant(false))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Magazines, fire rates and names closer to the real guns, a tighter shotgun, partial reloads and a round in the chamber, and the faster, semi-automatic guns. Off: the original guns. The M1 Garand's reload follows this from the next stage."
                     : "Classic keeps the original guns.")
                    .foregroundStyle(.secondary)
                Toggle("Full Auto Springfield",
                       isOn: mode == Settings.rewritten ? $fullAutoSpringfield : .constant(false))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "The Springfield fires for as long as the trigger is held."
                     : "Classic keeps the original bolt action.")
                    .foregroundStyle(.secondary)
                Toggle("Iron sights",
                       isOn: mode == Settings.rewritten ? $ironSights : .constant(false))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Aiming raises the gun and looks down its sights. Off: the original zoom on the crosshair."
                     : "Classic keeps the original zoom on the crosshair.")
                    .foregroundStyle(.secondary)
            }
            Section("Health") {
                Toggle("Regenerating health",
                       isOn: mode == Settings.rewritten ? $regenHealth : .constant(false))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Health refills after a few seconds without damage, and there are no health pickups. Pickups follow this from the next stage."
                     : "Classic keeps the original health pickups.")
                    .foregroundStyle(.secondary)
                Toggle("Compass and health meter",
                       isOn: mode == Settings.rewritten ? $showCompass : .constant(true))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Off hides the compass and its health meter; hits then show as red arcs around the crosshair, pointing where they came from."
                     : "Classic always shows the compass.")
                    .foregroundStyle(.secondary)
            }
            Section("Enemies") {
                Toggle("Enemy grenades",
                       isOn: mode == Settings.rewritten ? $enemyGrenades : .constant(false))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Every enemy carries grenades and throws them often, blasts are wider, and a marker points at live grenades near you. Arming follows this from the next stage."
                     : "Classic keeps the original grenadiers.")
                    .foregroundStyle(.secondary)
                Toggle("Squad AI",
                       isOn: mode == Settings.rewritten ? $squadAI : .constant(false))
                    .disabled(mode != Settings.rewritten)
                Text(mode == Settings.rewritten
                     ? "Enemies fight as squads: they cover each other's moves, flank by hidden routes, rush when you reload, fall back and search together."
                     : "Classic keeps the original soldiers, each fighting alone.")
                    .foregroundStyle(.secondary)
            }
            ModsSection(rewritten: mode == Settings.rewritten)
            Section("Mouse") {
                Slider(value: $sensitivity, in: 0.1...4) {
                    Text("Look speed")
                } minimumValueLabel: {
                    Text("Slow")
                } maximumValueLabel: {
                    Text("Fast")
                }
                Toggle("Invert vertical look", isOn: $invert)
            }
            ControlsSection()
            Section("Game controller") {
                LabeledContent("Rebind its buttons, swap or invert its sticks") {
                    Button("Controller Buttons…") {
                        showingPadBindings = true
                    }
                }
            }
        }
        .formStyle(.grouped)
        .frame(width: 520, height: 680)
        .sheet(isPresented: $showingPadBindings) {
            VStack(spacing: 0) {
                PadBindingsView().formStyle(.grouped)
                HStack {
                    Spacer()
                    Button("Done") {
                        showingPadBindings = false
                    }
                    .keyboardShortcut(.defaultAction)
                }
                .padding()
            }
            .frame(width: 520, height: 640)
        }
    }

    private var fieldOfViewNote: String {
        if mode != Settings.rewritten {
            return "Classic keeps the original 70° (across, at 4:3)."
        }
        let degrees = Int(fieldOfView.rounded())
        let width = Settings.renderWidth(aspect: widescreen ? Settings.screenAspect : nil)
        if width > 640 {
            let wide = Int(Settings.widenedFieldOfView(fieldOfView, width: width).rounded())
            return "\(degrees)° across at 4:3, \(wide)° across in widescreen levels."
                + (degrees == 70 ? " The original." : "")
        }
        return "\(degrees)° across." + (degrees == 70 ? " The original." : "")
    }
}
