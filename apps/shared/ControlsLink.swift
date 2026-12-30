import Foundation
import GameController

/// The controls screen in the game (game/ui/ControlsScreen.cpp): hands it the
/// controller's bindings (`PadBindings`) and, on the Mac, the keyboard's (`Bindings`),
/// and does what it asks. They're those of the Mac's Settings window and of the
/// setup screen's Controller Buttons, so a change in one shows in the other.
///
/// On iPhone, iPad and Apple TV the screen always has the controller's rows: with
/// none connected, a controller's as they come, which can't be changed. (Without any
/// rows the disc's own controller screens would come up, and their layouts.)
@MainActor
final class ControlsLink {
    private let controllers: Controllers
    #if os(macOS)
    private let editor = BindingsEditor()
    #endif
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

    #if os(macOS)
    /// Whether the keyboard and mouse are setting a control, and no input.
    var takesKeys: Bool { waiting && editor.capturing != nil }
    #endif

    /// Call once a refresh.
    func update() {
        // (The screen is one of the menus'.)
        guard sent.isEmpty || !FrontlineIsPlaying() else {
            return
        }
        sendRows()
        FrontlineSetMouseInverted(UserDefaults.standard.bool(forKey: Settings.invertMouse))
        while true {
            let request = FrontlineTakeControlRequest()
            if request.kind == Int32(FrontlineControlNothing) {
                break
            }
            handle(request)
        }
        #if os(macOS)
        // A key was taken, or Esc pressed.
        if waiting && editor.capturing == nil && controllers.capture == nil {
            done(editor.note)
        }
        #endif
    }

    private func sendRows() {
        #if os(macOS)
        send(FrontlineDeviceKeyboard, keyboardRows())
        #endif
        send(FrontlineDeviceController, controllerRows())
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

    #if os(macOS)
    private func keyboardRows() -> [Row] {
        let bindings = Bindings.load()
        return Bindings.actions.map { Row(name: $0.name, bound: (bindings[$0.id] ?? []).map(\.name)) }
    }
    #endif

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
            #if os(macOS)
            return []
            #else
            return PadBindings.controls.map { control in
                Row(name: control.name, bound: PadBindings.Profile().inputs(for: control).map(\.name))
            }
            #endif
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
        #if os(macOS)
        if request.device == Int32(FrontlineDeviceKeyboard) && handleKeyboard(request) {
            return
        }
        #endif
        switch Int(request.kind) {
        case FrontlineControlAsk:
            stop()
            if gamepad == nil {
                FrontlineControlDone(Self.noGamepad)
            } else if PadBindings.controls.indices.contains(row) {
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
            guard let kind = gamepad?.kind else {
                FrontlineControlDone(Self.noGamepad)
                break
            }
            if PadBindings.controls.indices.contains(row) {
                var profile = PadBindings.profile(for: kind)
                profile.clear(PadBindings.controls[row], slot: slot)
                PadBindings.save(profile, for: kind)
            }
        case FrontlineControlReset:
            guard let kind = gamepad?.kind else {
                FrontlineControlDone(Self.noGamepad)
                break
            }
            PadBindings.save(PadBindings.Profile(), for: kind)
        case FrontlineControlInvertMouse:
            UserDefaults.standard.set(request.on, forKey: Settings.invertMouse)
        default:
            break
        }
    }

    private static let noGamepad = "Connect a controller to change its buttons."

    #if os(macOS)
    /// What's asked of the keyboard's rows; false for what isn't about a row.
    private func handleKeyboard(_ request: FrontlineControlRequest) -> Bool {
        let row = Int(request.row), slot = Int(request.slot)
        switch Int(request.kind) {
        case FrontlineControlAsk:
            stop()
            if Bindings.actions.indices.contains(row) {
                waiting = true
                editor.begin(Bindings.actions[row].id, slot)
            } else {
                FrontlineControlDone("")
            }
        case FrontlineControlClear:
            if Bindings.actions.indices.contains(row) {
                editor.clear(Bindings.actions[row].id, slot)
            }
        case FrontlineControlReset:
            editor.reset()
        default:
            return false
        }
        return true
    }
    #endif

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
        #if os(macOS)
        editor.cancel()
        #endif
        controllers.capture = nil
        waiting = false
    }

    private func done(_ note: String?) {
        waiting = false
        // (What changed first, so the screen shows it with the note.)
        sendRows()
        FrontlineControlDone(note ?? "")
    }
}
