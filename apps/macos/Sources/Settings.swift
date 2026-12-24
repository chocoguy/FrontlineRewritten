import AppKit
import GameController
import SwiftUI

/// The Mac's screen, for the shared settings (SettingsKeys.swift), and the
/// Settings window.
extension Settings {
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
    @AppStorage(Settings.slamFire) private var slamFire = false
    @AppStorage(Settings.carrotRifle) private var carrotRifle = false
    @AppStorage(Settings.showCompass) private var showCompass = true
    @AppStorage(Settings.widescreen) private var widescreen = false
    @State private var showingPadBindings = false

    var body: some View {
        Form {
            Section("Game") {
                Toggle("Pause when Frontline is in the background", isOn: $pauseInBackground)
            }
            Section("View") {
                Slider(value: $fieldOfView, in: Settings.fieldOfViews, step: 1) {
                    Text("Field of view")
                } minimumValueLabel: {
                    Text("70°")
                } maximumValueLabel: {
                    Text("110°")
                }
                Text(fieldOfViewNote).foregroundStyle(.secondary)
                Toggle("Compass and health meter", isOn: $showCompass)
                Text("Off hides the compass and its health meter; hits then show as red arcs around the crosshair, pointing where they came from.")
                    .foregroundStyle(.secondary)
            }
            Section("Weapons") {
                Toggle("Full Auto Springfield", isOn: $fullAutoSpringfield)
                Text("The Springfield fires for as long as the trigger is held.")
                    .foregroundStyle(.secondary)
                Toggle("Winchester slam fire", isOn: $slamFire)
                Text("Held, the Winchester 1897 fires each time its pump closes, about twice as fast. O turns it on and off while you play.")
                    .foregroundStyle(.secondary)
                Toggle("Carrot Rifle", isOn: $carrotRifle)
                Text("A sniper rifle made of a carrot, beside your other guns in every single-player stage. Applies from the next stage you start.")
                    .foregroundStyle(.secondary)
            }
            ModsSection()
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
