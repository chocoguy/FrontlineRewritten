#if os(tvOS)
import AVKit
import CoreMedia
#endif
import GameController
import QuartzCore
import UIKit

#if os(tvOS)
/// tvOS: a GCEventViewController with UIKit's controller handling off, so
/// Menu and the remote's Back reach the game instead of leaving the app.
typealias GameViewControllerBase = GCEventViewController
#else
typealias GameViewControllerBase = UIViewController
#endif

/// The game: its picture, and the controllers, each on a port of its own (on
/// tvOS the Siri Remote works controller 1's menus; on iPhone and iPad the
/// touch controls add to controller 1).
///
/// Each refresh on the main thread hands the game the controllers' state; a
/// display thread of its own (`Presenter`) shows the game's latest frame.
///
/// Exit Game: B on the game's main menu asks to leave the game. While the
/// dialog is up, UIKit gets the controllers and the game gets none of their
/// input; leaving stops the game and calls `exited`.
final class GameViewController: GameViewControllerBase {
    /// Called once the game has stopped for Exit Game.
    var exited: (() -> Void)?

    private let controllers = Controllers()
    private lazy var controls = ControlsLink(controllers)
    private var inputLink: CADisplayLink?
    private var presenter: Presenter?
    private var askingToExit = false
    private var lastHeadroom: CGFloat = 0
    #if os(iOS)
    private lazy var touchControls = TouchControls(controllers: controllers)
    #endif

    override func loadView() {
        view = GameSurfaceView()
    }

    override func viewDidLoad() {
        super.viewDidLoad()
        setControllerInteraction(false)
        controllers.separatePorts = true
        #if os(tvOS)
        controllers.remoteMenus = true
        #else
        touchControls.frame = view.bounds
        touchControls.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(touchControls)
        #endif
        if let surface = view as? GameSurfaceView {
            presenter = Presenter(layer: surface.metalLayer)
        }
        let link = CADisplayLink(target: self, selector: #selector(step))
        link.add(to: .main, forMode: .common)
        inputLink = link
        setRate(Self.frameRange)
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        UIApplication.shared.isIdleTimerDisabled = true
        #if os(tvOS)
        matchDisplay()
        #else
        setRate(Self.frameRange)
        #endif
    }

    /// The refresh range: 60 Hz (the game keeps its own 59.94 Hz clock).
    private static let frameRange = CAFrameRateRange(minimum: 60, maximum: 60, preferred: 60)

    private func setRate(_ range: CAFrameRateRange) {
        inputLink?.preferredFrameRateRange = range
        presenter?.setRange(range)
    }

    private func setControllerInteraction(_ on: Bool) {
        #if os(tvOS)
        controllerUserInteractionEnabled = on
        #endif
    }

    #if os(tvOS)
    /// Asks a TV with Match Frame Rate on to run at the game's 59.94 Hz, so its
    /// frames don't judder against a 60 Hz screen; and one with Match Dynamic Range
    /// on to be in HDR10 with HDR on, else in SDR. A mode is asked for by describing
    /// a video that would want it.
    private func matchDisplay() {
        guard let window = view.window else {
            return
        }
        let hdr = FrontlineHdr()
        let colors: [CFString: CFString] = [
            kCMFormatDescriptionExtension_ColorPrimaries: kCMFormatDescriptionColorPrimaries_ITU_R_2020,
            kCMFormatDescriptionExtension_TransferFunction: kCMFormatDescriptionTransferFunction_SMPTE_ST_2084_PQ,
            kCMFormatDescriptionExtension_YCbCrMatrix: kCMFormatDescriptionYCbCrMatrix_ITU_R_2020,
        ]
        var format: CMVideoFormatDescription?
        CMVideoFormatDescriptionCreate(allocator: nil, codecType: hdr ? kCMVideoCodecType_HEVC : kCMVideoCodecType_H264,
                                       width: hdr ? 3840 : 1920, height: hdr ? 2160 : 1080,
                                       extensions: hdr ? colors as CFDictionary : nil, formatDescriptionOut: &format)
        if hdr {
            log("[hdr] asked the TV for HDR10; Match Content is "
                + (window.avDisplayManager.isDisplayCriteriaMatchingEnabled ? "on" : "off, so it stays as it is"))
        }
        if let format {
            window.avDisplayManager.preferredDisplayCriteria = AVDisplayCriteria(refreshRate: 59.94,
                                                                                 formatDescription: format)
        }
    }
    #else
    override var prefersStatusBarHidden: Bool { true }
    override var prefersHomeIndicatorAutoHidden: Bool { true }
    // The game's controls reach the screen's edges: a swipe from one first
    // goes to the game, and a second swipe to the system.
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .all }
    override var supportedInterfaceOrientations: UIInterfaceOrientationMask { .landscape }
    #endif

    /// Tells the game how bright the screen can get, which changes with its
    /// brightness, and as a TV goes into HDR.
    private func updateHeadroom() {
        guard FrontlineHdr(), let screen = view.window?.windowScene?.screen else {
            return
        }
        let headroom = screen.currentEDRHeadroom
        FrontlineSetHeadroom(Float(headroom))
        if abs(headroom - lastHeadroom) > 0.05 {
            lastHeadroom = headroom
            log(String(format: "[hdr] %.2f times white now, %.2f at most", headroom, screen.potentialEDRHeadroom))
        }
    }

    private func log(_ line: String) {
        FileHandle.standardError.write(Data((line + "\n").utf8))
    }

    @objc private func step(_ link: CADisplayLink) {
        if !askingToExit && FrontlineTakeExitGameRequest() {
            askToExit()
        }
        #if os(iOS)
        touchControls.update()
        #endif
        updateHeadroom()
        controls.update()
        controllers.update()
        Settings.applyLive(.standard)
    }

    private func askToExit() {
        askingToExit = true
        controllers.holdInput = true
        setControllerInteraction(true)
        let alert = UIAlertController(title: "Exit Game?",
                                      message: "You'll go back to the setup screen. Progress you haven't saved will be lost.",
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "Exit Game", style: .destructive) { [weak self] _ in
            self?.exitGame()
        })
        alert.addAction(UIAlertAction(title: "Cancel", style: .cancel) { [weak self] _ in
            self?.resume()
        })
        present(alert, animated: true)
    }

    private func resume() {
        askingToExit = false
        setControllerInteraction(false)
        // The press that answered the dialog stays the dialog's.
        controllers.holdInput = false
    }

    private func exitGame() {
        guard Game.stop() else {
            resume()  // the game didn't stop: carry on
            return
        }
        inputLink?.invalidate()
        inputLink = nil
        presenter?.stop()
        presenter = nil
        controllers.stopRumble()
        UIApplication.shared.isIdleTimerDisabled = false
        exited?()
    }
}

/// The game's picture: a Metal layer the display thread presents to, sized to
/// the view in the screen's pixels (3840 × 2160 on a 4K TV), edge to edge.
final class GameSurfaceView: UIView {
    override class var layerClass: AnyClass { CAMetalLayer.self }

    var metalLayer: CAMetalLayer {
        // The layer is a CAMetalLayer (layerClass).
        layer as! CAMetalLayer
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        metalLayer.device = FrontlineDevice()
        metalLayer.takePicture(hdr: FrontlineHdr())
        backgroundColor = .black
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) is not used")
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let scale = window?.windowScene?.screen.nativeScale ?? traitCollection.displayScale
        metalLayer.contentsScale = scale
        let size = CGSize(width: (bounds.width * scale).rounded(), height: (bounds.height * scale).rounded())
        if size.width > 0 && size.height > 0 {
            metalLayer.drawableSize = size
        }
    }
}

#if os(iOS)
/// The phone's or tablet's screen, for the shared settings (SettingsKeys.swift).
extension Settings {
    /// The screen's width / height in landscape, which widescreen follows.
    @MainActor static var screenAspect: CGFloat {
        guard let size = screen?.bounds.size, min(size.width, size.height) > 0 else {
            return 16.0 / 9.0
        }
        return max(size.width, size.height) / min(size.width, size.height)
    }

    /// Whether the screen can be brighter than white.
    @MainActor static var screenShowsHdr: Bool {
        (screen?.potentialEDRHeadroom ?? 1) > 1
    }
}
#endif
