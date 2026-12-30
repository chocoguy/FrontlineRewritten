import AppKit
import QuartzCore
import SwiftUI

/// Hosts the Metal view the game shows in.
struct GameView: NSViewRepresentable {
    func makeCoordinator() -> Renderer {
        Renderer()
    }

    func makeNSView(context: Context) -> GameSurfaceView {
        let view = GameSurfaceView()
        view.input = context.coordinator.input
        context.coordinator.attach(view)
        return view
    }

    func updateNSView(_ view: GameSurfaceView, context: Context) {}
}

/// The game's picture: a Metal layer the display thread presents to
/// (`Renderer`), sized to the view in pixels.
///
/// It takes the keyboard focus, so key presses reach the game (read through
/// GCKeyboard) instead of beeping, and passes the mouse's buttons, wheel and
/// movement to `input`.
///
/// While the game is being played in the key window, the view captures the
/// pointer: it hides it and holds it still, so the mouse only looks around.
/// It lets go when the game pauses or a menu comes up, and when the window
/// or the app loses focus. Capturing starts with the pointer over the view,
/// so it doesn't grab a pointer that is busy elsewhere (on the title bar,
/// say).
///
/// In development builds with the level editor (`FrontlineEditorAvailable`),
/// F1 shows or hides its overlay. While it shows, the keyboard and mouse go to
/// the editor instead of the game, and the pointer is free.
final class GameSurfaceView: NSView {
    var input: Input?
    /// Called when the window moves to another screen (its refresh rate may differ).
    var onScreenChange: (() -> Void)?
    private(set) var captured = false
    let metalLayer = CAMetalLayer()

    override init(frame: NSRect) {
        super.init(frame: frame)
        metalLayer.device = FrontlineDevice()
        show(hdr: FrontlineHdr())
        metalLayer.backgroundColor = CGColor(gray: 0, alpha: 1)
        wantsLayer = true
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) is not used")
    }

    /// How the layer takes the picture: its colors are sRGB's, which macOS fits to
    /// the screen's own. (Sent as they are, they look far too strong on a screen in
    /// HDR mode, whose red, green and blue are BT.2020's.) In HDR 1 is white and
    /// what's over it is brighter: the game fits that to the screen itself
    /// (display.mm), so macOS leaves it alone.
    func show(hdr: Bool) {
        metalLayer.pixelFormat = hdr ? .rgba16Float : .bgra8Unorm
        metalLayer.colorspace = CGColorSpace(name: hdr ? CGColorSpace.extendedSRGB : CGColorSpace.sRGB)
        metalLayer.wantsExtendedDynamicRangeContent = hdr
        metalLayer.preferredDynamicRange = hdr ? .high : .standard
        metalLayer.toneMapMode = hdr ? .never : .automatic
    }

    /// How many times as bright as white the window's screen can get now.
    var headroom: Float {
        Float(window?.screen?.maximumExtendedDynamicRangeColorComponentValue ?? 1)
    }

    override func makeBackingLayer() -> CALayer {
        metalLayer
    }

    override var acceptsFirstResponder: Bool { true }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        window?.makeFirstResponder(self)
        window?.acceptsMouseMovedEvents = true
        updateDrawableSize()
        // Let go at once on losing focus: a hidden window gets no more frames.
        let notes: [(Notification.Name, Any?)] = [
            (NSWindow.didResignKeyNotification, window), (NSApplication.didResignActiveNotification, nil),
        ]
        for (name, object) in notes {
            NotificationCenter.default.addObserver(forName: name, object: object, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated {
                    self?.updateCapture(playing: false)
                }
            }
        }
        // Pause the game when the app goes to the background or the window to
        // the Dock: it keeps running otherwise, with its keys let go. Not when
        // only the key window changes, so the Settings window can be used
        // while playing.
        let pauses: [(Notification.Name, Any?)] = [
            (NSApplication.didResignActiveNotification, nil), (NSWindow.didMiniaturizeNotification, window),
        ]
        for (name, object) in pauses {
            NotificationCenter.default.addObserver(forName: name, object: object, queue: .main) { _ in
                MainActor.assumeIsolated {
                    if Settings.pausesInBackground && (FrontlineIsPlaying() || FrontlineIsLiveCamera()) {
                        FrontlinePressAction(0, UInt32(FrontlineActionPause))
                    }
                }
            }
        }
        NotificationCenter.default.addObserver(forName: NSWindow.didChangeScreenNotification, object: window,
                                               queue: .main) { [weak self] _ in
            MainActor.assumeIsolated {
                self?.updateDrawableSize()
                self?.onScreenChange?()
            }
        }
        onScreenChange?()
    }

    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        updateDrawableSize()
    }

    override func setFrameSize(_ newSize: NSSize) {
        super.setFrameSize(newSize)
        updateDrawableSize()
    }

    /// The layer's drawables in the screen's pixels, as MTKView sized them.
    private func updateDrawableSize() {
        let scale = window?.backingScaleFactor ?? NSScreen.main?.backingScaleFactor ?? 1
        metalLayer.contentsScale = scale
        FrontlineSetEditorScale(Float(scale))
        let size = CGSize(width: (bounds.width * scale).rounded(), height: (bounds.height * scale).rounded())
        if size.width > 0 && size.height > 0 {
            metalLayer.drawableSize = size
        }
    }

    var focused: Bool {
        NSApp.isActive && (window?.isKeyWindow ?? false)
    }

    /// Each display frame: captures or lets go of the pointer.
    func updateCapture(playing: Bool) {
        let want = playing && focused && (captured || pointerInside)
        guard want != captured else {
            return
        }
        captured = want
        if want {
            if let window {
                let center = window.convertPoint(toScreen: convert(NSPoint(x: bounds.midX, y: bounds.midY), to: nil))
                // Quartz's global coordinates start at the main display's top left.
                let height = NSScreen.screens.first?.frame.height ?? 0
                CGWarpMouseCursorPosition(CGPoint(x: center.x, y: height - center.y))
            }
            CGAssociateMouseAndMouseCursorPosition(0)
            NSCursor.hide()
        } else {
            CGAssociateMouseAndMouseCursorPosition(1)
            NSCursor.unhide()
        }
        input?.setCaptured(want)
    }

    private var pointerInside: Bool {
        guard let window else {
            return false
        }
        return bounds.contains(convert(window.mouseLocationOutsideOfEventStream, from: nil))
    }

    // The game reads the keyboard through GCKeyboard; key events only reach
    // the level editor's overlay (and F1 toggles it), F2, which turns
    // texture replacements off and on when there are any, F3 and F4, which make
    // and load the quick save, F5, which flies the live camera or puts it away,
    // and O, which turns the Winchester's slam fire on and off (the Settings
    // window's toggle).

    /// Whether the level editor's overlay has the keyboard and mouse.
    private var editing: Bool { FrontlineEditorVisible() }

    private static let f1KeyCode: UInt16 = 0x7A
    private static let f2KeyCode: UInt16 = 0x78
    private static let f3KeyCode: UInt16 = 0x63
    private static let f4KeyCode: UInt16 = 0x76
    private static let f5KeyCode: UInt16 = 0x60
    private static let oKeyCode: UInt16 = 0x1F

    override func keyDown(with event: NSEvent) {
        if event.keyCode == Self.f2KeyCode && FrontlineTextureReplacementsAvailable() {
            if !event.isARepeat {
                FrontlineSetTextureReplacementsOn(!FrontlineTextureReplacementsOn())
            }
            return
        }
        if event.keyCode == Self.f1KeyCode && FrontlineEditorAvailable() {
            if !event.isARepeat {
                FrontlineSetEditorVisible(!editing)
            }
            return
        }
        if !editing && FrontlineTextEntryActive() && event.modifierFlags.isDisjoint(with: [.command, .control]) {
            type(event)
            return
        }
        guard editing else {
            guard !event.isARepeat, event.modifierFlags.isDisjoint(with: [.command, .control, .option]) else {
                return
            }
            switch event.keyCode {
            case Self.f3KeyCode:
                FrontlineQuickSave()
            case Self.f4KeyCode:
                FrontlineQuickLoad()
            case Self.f5KeyCode:
                FrontlineToggleLiveCamera()
            case Self.oKeyCode:
                let defaults = UserDefaults.standard
                defaults.set(!defaults.bool(forKey: Settings.slamFire), forKey: Settings.slamFire)
            default:
                break
            }
            return
        }
        FrontlineEditorKey(Int32(event.keyCode), true)
        // Typed text, without the function keys' private-use characters.
        if let text = event.characters, let scalar = text.unicodeScalars.first,
           scalar.value >= 0x20 && scalar.value != 0x7F && !(0xF700...0xF8FF).contains(scalar.value) {
            FrontlineEditorText(text)
        }
    }

    /// A key while the game has a name typed (a save's).
    private func type(_ event: NSEvent) {
        switch event.keyCode {
        case 0x24, 0x4C:  // Return, Enter
            if !event.isARepeat {
                FrontlineTypeText("\r")
            }
        case 0x33:  // Delete
            FrontlineTypeText("\u{8}")
        case 0x35:  // Esc
            if !event.isARepeat {
                FrontlineTypeText("\u{1B}")
            }
        default:
            // (Without the function keys' private-use characters.)
            if let text = event.characters, let scalar = text.unicodeScalars.first,
               scalar.value >= 0x20 && scalar.value != 0x7F && !(0xF700...0xF8FF).contains(scalar.value) {
                FrontlineTypeText(text)
            }
        }
    }

    override func keyUp(with event: NSEvent) {
        if editing && event.keyCode != Self.f1KeyCode && event.keyCode != Self.f2KeyCode {
            FrontlineEditorKey(Int32(event.keyCode), false)
        }
    }

    override func flagsChanged(with event: NSEvent) {
        guard editing else {
            return
        }
        // A modifier key changed: it's down if its flag is now set.
        let flags: [UInt16: NSEvent.ModifierFlags] = [
            0x38: .shift, 0x3C: .shift, 0x3B: .control, 0x3E: .control,
            0x3A: .option, 0x3D: .option, 0x37: .command, 0x36: .command, 0x39: .capsLock,
        ]
        if let flag = flags[event.keyCode] {
            FrontlineEditorKey(Int32(event.keyCode), event.modifierFlags.contains(flag))
        }
    }

    /// The pointer in points from the view's top left, for the editor.
    private func editorPointer(_ event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        FrontlineEditorMouseMoved(Float(p.x), Float(isFlipped ? p.y : bounds.height - p.y))
    }

    // A press goes to the editor while it shows, else to the game. Releases go
    // to both, so neither keeps a button held that it never sees let go.
    private func button(_ number: Int, down: Bool, _ event: NSEvent) {
        if editing {
            editorPointer(event)
            FrontlineEditorMouseButton(Int32(number), down)
            if down {
                return
            }
        } else if !down && FrontlineEditorAvailable() {
            FrontlineEditorMouseButton(Int32(number), false)
        }
        input?.mouseButton(number, down: down)
    }

    override func mouseDown(with event: NSEvent) { button(0, down: true, event) }
    override func mouseUp(with event: NSEvent) { button(0, down: false, event) }
    override func rightMouseDown(with event: NSEvent) { button(1, down: true, event) }
    override func rightMouseUp(with event: NSEvent) { button(1, down: false, event) }
    override func otherMouseDown(with event: NSEvent) { button(event.buttonNumber, down: true, event) }
    override func otherMouseUp(with event: NSEvent) { button(event.buttonNumber, down: false, event) }

    private func moved(_ event: NSEvent) {
        if editing {
            editorPointer(event)
        } else {
            input?.pointerMoved(event)
        }
    }

    override func mouseMoved(with event: NSEvent) { moved(event) }
    override func mouseDragged(with event: NSEvent) { moved(event) }
    override func rightMouseDragged(with event: NSEvent) { moved(event) }
    override func otherMouseDragged(with event: NSEvent) { moved(event) }

    override func scrollWheel(with event: NSEvent) {
        if editing {
            // Lines; a trackpad's or smooth wheel's points scaled down to about that.
            let k: CGFloat = event.hasPreciseScrollingDeltas ? 0.1 : 1
            FrontlineEditorScrolled(Float(event.scrollingDeltaX * k), Float(event.scrollingDeltaY * k))
        } else {
            input?.scrolled(event)
        }
    }
}
