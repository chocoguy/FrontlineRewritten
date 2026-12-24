import Foundation
import GameController

/// The controls screen in the game (game/ui/ControlsScreen.cpp): hands it the
/// keyboard's and the controller's bindings, and does what it asks. They're the
/// Settings window's (`Bindings`, `PadBindings`), so a change in one shows in the
/// other.
@MainActor
final class ControlsLink {
    private let controllers: Controllers
    private let editor = BindingsEditor()
    private struct Row: Equatable {
        let name: String
        var bound: [String]
    }
    // As last handed over.
    private var sent: [Int: [Row]] = [:]
    private var waiting = false

    init(_ controllers: Controllers) {
        self.controllers = controllers
    }

    /// Whether the keyboard and mouse are setting a control, and no input.
    var takesKeys: Bool { waiting && editor.capturing != nil }

    /// Call once a refresh.
    func update() {
        // (The screen is one of the menus'.)
        guard sent.isEmpty || !FrontlineIsPlaying() else {
            return
        }
        send(FrontlineDeviceKeyboard, keyboardRows())
        send(FrontlineDeviceController, controllerRows())
        FrontlineSetMouseInverted(UserDefaults.standard.bool(forKey: Settings.invertMouse))
        while true {
            let request = FrontlineTakeControlRequest()
            if request.kind == Int32(FrontlineControlNothing) {
                break
            }
            handle(request)
        }
        // A key was taken, or Esc pressed.
        if waiting && editor.capturing == nil && controllers.capture == nil {
            done(editor.note)
        }
    }

    private func send(_ device: Int, _ rows: [Row]) {
        guard sent[device] != rows else {
            return
        }
        sent[device] = rows
        FrontlineBeginControls()
        for row in rows {
            FrontlineAddControl(row.name, row.bound.first ?? "", row.bound.dropFirst().first ?? "")
        }
        FrontlineEndControls(Int32(device))
    }

    private func keyboardRows() -> [Row] {
        let bindings = Bindings.load()
        return Bindings.actions.map { Row(name: $0.name, bound: (bindings[$0.id] ?? []).map(\.name)) }
    }

    /// The controller used last.
    private var gamepad: (kind: String, pad: GCExtendedGamepad)? {
        let current = GCController.current.flatMap { $0.extendedGamepad == nil ? nil : $0 }
        guard let controller = current ?? GCController.controllers().first(where: { $0.extendedGamepad != nil }),
              let pad = controller.extendedGamepad else {
            return nil
        }
        return (PadBindings.kind(of: controller), pad)
    }

    private func controllerRows() -> [Row] {
        guard let (kind, pad) = gamepad else {
            return []
        }
        let profile = PadBindings.profile(for: kind)
        return PadBindings.controls.map { control in
            // (Only the buttons this controller has.)
            let inputs = profile.inputs(for: control).filter { $0.element(pad) != nil }
            return Row(name: control.name, bound: inputs.map { Self.name($0, pad) })
        }
    }

    private static func name(_ input: PadBindings.Input, _ pad: GCExtendedGamepad) -> String {
        let name = input.element(pad)?.localizedName ?? input.name
        return name.hasSuffix(" Button") ? String(name.dropLast(" Button".count)) : name
    }

    private func handle(_ request: FrontlineControlRequest) {
        let row = Int(request.row), slot = Int(request.slot)
        let keyboard = request.device == Int32(FrontlineDeviceKeyboard)
        switch Int(request.kind) {
        case FrontlineControlAsk:
            stop()
            if keyboard, Bindings.actions.indices.contains(row) {
                waiting = true
                editor.begin(Bindings.actions[row].id, slot)
            } else if !keyboard, PadBindings.controls.indices.contains(row) {
                waiting = true
                controllers.capture = { [weak self] controller, input in
                    self?.bind(controller, input, to: PadBindings.controls[row], slot)
                }
            } else {
                FrontlineControlDone("")
            }
        case FrontlineControlCancel:
            stop()
            done(nil)
        case FrontlineControlClear:
            if keyboard, Bindings.actions.indices.contains(row) {
                editor.clear(Bindings.actions[row].id, slot)
            } else if !keyboard, PadBindings.controls.indices.contains(row), let kind = gamepad?.kind {
                var profile = PadBindings.profile(for: kind)
                profile.clear(PadBindings.controls[row], slot: slot)
                PadBindings.save(profile, for: kind)
            }
        case FrontlineControlReset:
            if keyboard {
                editor.reset()
            } else if let kind = gamepad?.kind {
                PadBindings.save(PadBindings.Profile(), for: kind)
            }
        case FrontlineControlInvertMouse:
            UserDefaults.standard.set(request.on, forKey: Settings.invertMouse)
        default:
            break
        }
    }

    private func bind(_ controller: GCController, _ input: PadBindings.Input, to control: PadBindings.Control,
                      _ slot: Int) {
        controllers.capture = nil
        let kind = PadBindings.kind(of: controller)
        var profile = PadBindings.profile(for: kind)
        let from = profile.bind(input, to: control, slot: slot)
        PadBindings.save(profile, for: kind)
        let name = controller.extendedGamepad.map { Self.name(input, $0) } ?? input.name
        done(from.map { "\(name) moved from \($0.name)." })
    }

    private func stop() {
        editor.cancel()
        controllers.capture = nil
        waiting = false
    }

    private func done(_ note: String?) {
        waiting = false
        // (What changed first, so the screen shows it with the note.)
        send(FrontlineDeviceKeyboard, keyboardRows())
        send(FrontlineDeviceController, controllerRows())
        FrontlineControlDone(note ?? "")
    }
}
