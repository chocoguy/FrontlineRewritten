import AppKit
import QuartzCore

/// Drives the game's view at the screen's refresh rate, up to 120 Hz. On the
/// main thread, each refresh hands the game the controller's and the keyboard
/// and mouse's state; a display thread of its own (`Presenter`) shows the
/// game's latest frame.
///
/// The game keeps its own 59.94 Hz clock (ROADMAP gotcha 5): a faster screen
/// only shows each frame sooner, or, with Rewritten's high frame rate, draws
/// the frames in between.
@MainActor
final class Renderer: NSObject {
    /// The fastest the game is shown.
    static let maxRate = 120

    let input = Input()
    private let controllers = Controllers()
    private lazy var controls = ControlsLink(controllers)
    private weak var view: GameSurfaceView?
    private var inputLink: CADisplayLink?
    private var presenter: Presenter?
    private var lastHeadroom: Float = 0
    /// FRONTLINE_HDR_SWAP=<seconds>: the layer takes the picture in HDR and as
    /// without it by turns, that long each, to compare their colors (development).
    /// The window's title says which.
    private let swapEvery = Double(ProcessInfo.processInfo.environment["FRONTLINE_HDR_SWAP"] ?? "") ?? 0
    private var swapped = false

    func attach(_ view: GameSurfaceView) {
        self.view = view
        let link = view.displayLink(target: self, selector: #selector(step))
        link.add(to: .main, forMode: .common)
        inputLink = link
        presenter = Presenter(layer: view.metalLayer)
        view.onScreenChange = { [weak self] in
            self?.updateRate()
        }
        updateRate()
    }

    /// As fast as the window's screen refreshes, from 60 to `maxRate`.
    private func updateRate() {
        let screen = view?.window?.screen?.maximumFramesPerSecond ?? 60
        let rate = Float(min(max(screen, 60), Self.maxRate))
        let range = CAFrameRateRange(minimum: 60, maximum: rate, preferred: rate)
        inputLink?.preferredFrameRateRange = range
        presenter?.setRange(range)
    }

    /// Tells the game how bright the screen can get: macOS changes it with the
    /// brightness, and gives it a moment after the window first asks for more.
    private func updateHdr(_ view: GameSurfaceView, at time: Double) {
        let headroom = view.headroom
        FrontlineSetHeadroom(headroom)
        if abs(headroom - lastHeadroom) > 0.05 {
            lastHeadroom = headroom
            let most = view.window?.screen?.maximumPotentialExtendedDynamicRangeColorComponentValue ?? 1
            let line = String(format: "[hdr] %@: %.2f times white now, %.2f at most\n",
                              view.window?.screen?.localizedName ?? "no screen", headroom, most)
            FileHandle.standardError.write(Data((line + Self.colors(of: view.window?.screen)).utf8))
        }
        if swapEvery > 0 {
            let swap = Int(time / swapEvery) % 2 == 1, title = swap ? "Without HDR" : "HDR"
            if swap != swapped || view.window?.title != title {
                swapped = swap
                view.metalLayer.takePicture(hdr: !swap)
                view.window?.title = title
            }
        }
    }

    /// The screen's own red, green and blue, as sRGB has them: past 0 to 1, it's
    /// wider, and the game's colors look stronger on it as they are.
    private static func colors(of screen: NSScreen?) -> String {
        guard let own = screen?.colorSpace?.cgColorSpace, let srgb = CGColorSpace(name: CGColorSpace.extendedSRGB) else {
            return ""
        }
        let colors = [[1, 0, 0, 1], [0, 1, 0, 1], [0, 0, 1, 1] as [CGFloat]].map { color in
            let there = CGColor(colorSpace: own, components: color)?
                .converted(to: srgb, intent: .relativeColorimetric, options: nil)?.components ?? []
            return there.prefix(3).map { String(format: "%.2f", $0) }.joined(separator: " ")
        }
        return "[hdr] its colors (\(screen?.colorSpace?.localizedName ?? "no name")): \(colors.joined(separator: " | "))\n"
    }

    @objc private func step(_ link: CADisplayLink) {
        controls.update()
        input.settingControl = controls.takesKeys
        if let view {
            // The level editor's overlay, while it shows, has the keyboard and
            // mouse (development builds only): the game gets neither.
            let editing = FrontlineEditorVisible()
            view.updateCapture(playing: (FrontlineIsPlaying() || FrontlineIsFlyingCamera()) && !editing)
            input.sendKeyboardMouse(focused: view.focused && !editing)
            if FrontlineHdr() {
                updateHdr(view, at: link.timestamp)
            }
        }
        controllers.update()
        // Rewritten's field of view follows the Settings window as it changes.
        Settings.applyLive(.standard)
    }
}
