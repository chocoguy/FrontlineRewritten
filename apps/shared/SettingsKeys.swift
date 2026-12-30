import Foundation

/// The apps' settings: user defaults keys, their defaults and the choices
/// offered. Each app adds its screen's `screenAspect`.
enum Settings {
    /// Mouse look speed, a multiple of `Input.radiansPerCount` (default 1).
    static let mouseSensitivity = "mouseSensitivity"
    /// Moving the mouse up looks down.
    static let invertMouse = "invertMouse"
    /// The field of view: degrees across at 4:3 (70, the original, to
    /// 110). Applies while the game runs.
    static let fieldOfView = "fieldOfView"
    static let fieldOfViews: ClosedRange<Double> = 70...110

    static func fieldOfView(_ defaults: UserDefaults) -> Double {
        let degrees = defaults.object(forKey: fieldOfView) == nil ? 70 : defaults.double(forKey: fieldOfView)
        return min(max(degrees, fieldOfViews.lowerBound), fieldOfViews.upperBound)
    }

    /// Degrees across at 4:3 widened to the width a level renders at (Hor+).
    static func widenedFieldOfView(_ degrees: Double, width: Int) -> Double {
        let half = degrees / 2 * .pi / 180
        return 2 * atan(tan(half) * Double(width) / 640) * 180 / .pi
    }

    /// Full Auto Springfield: it fires for as long as the trigger
    /// is held. Applies while the game runs.
    static let fullAutoSpringfield = "fullAutoSpringfield"

    /// Slam fire (GPM7): the Winchester 1897 fires each time its pump
    /// closes while the trigger is held. On the Mac, O turns it on and off
    /// in play. Applies while the game runs.
    static let slamFire = "slamFire"

    /// The carrot rifle (GPM8): an extra gun in every single-player stage. A
    /// stage has it or not from its start.
    static let carrotRifle = "carrotRifle"

    /// Mods: the game's catalog (platform/src/mods.cpp), each on
    /// or off under `defaultsKey`. They apply from the next level started.
    struct Mod: Identifiable {
        let index: Int32
        let key: String
        let title: String
        let summary: String

        var id: String { key }
        var defaultsKey: String { "mod." + key }
    }

    static let mods: [Mod] = (0..<FrontlineModCount()).map { i in
        Mod(index: i, key: String(cString: FrontlineModKey(i)), title: String(cString: FrontlineModTitle(i)),
            summary: String(cString: FrontlineModSummary(i)))
    }

    /// Pause the game when the app goes to the background (on if unset).
    static let pauseInBackground = "pauseInBackground"

    static var pausesInBackground: Bool {
        UserDefaults.standard.object(forKey: pauseInBackground) == nil
            || UserDefaults.standard.bool(forKey: pauseInBackground)
    }

    /// The share of the screen the picture fills, for TVs that crop its edges
    /// (1 if unset).
    static let pictureSize = "pictureSize"
    static let pictureSizes: [(share: Double, name: String)] = [
        (1, "Full screen"), (0.95, "95%"), (0.9, "90%"),
    ]

    static func pictureSize(_ defaults: UserDefaults) -> Double {
        let share = defaults.object(forKey: pictureSize) == nil ? 1 : defaults.double(forKey: pictureSize)
        return pictureSizes.contains { $0.share == share } ? share : 1
    }

    /// iPhone and iPad's touch controls: "auto" (the default: hidden while a
    /// gamepad is played), "always" or "off".
    static let touchControls = "touchControls"
    static let touchAuto = "auto"
    static let touchAlways = "always"
    static let touchOff = "off"

    static func touchControls(_ defaults: UserDefaults) -> String {
        let mode = defaults.string(forKey: touchControls) ?? touchAuto
        return [touchAuto, touchAlways, touchOff].contains(mode) ? mode : touchAuto
    }

    /// How opaque the touch controls are drawn (0.6 if unset).
    static let touchOpacity = "touchOpacity"
    static let touchOpacities: [(value: Double, name: String)] = [
        (0.3, "Faint"), (0.6, "Normal"), (0.9, "Strong"),
    ]

    static func touchOpacity(_ defaults: UserDefaults) -> Double {
        defaults.object(forKey: touchOpacity) == nil ? 0.6 : defaults.double(forKey: touchOpacity)
    }

    /// Touch look speed, a multiple of TouchControls' (1 if unset).
    static let touchLookSensitivity = "touchLookSensitivity"

    static func touchLookSensitivity(_ defaults: UserDefaults) -> Double {
        let value = defaults.object(forKey: touchLookSensitivity) == nil ? 1 : defaults.double(forKey: touchLookSensitivity)
        return min(max(value, 0.25), 4)
    }

    /// Dragging up looks down.
    static let touchInvertLook = "touchInvertLook"

    // The setup screen's, for the whole run.

    /// The render's height on a 480-line screen.
    static let renderLines = "renderLines"
    /// Widescreen in the display's shape.
    static let widescreen = "widescreen"
    /// Samples a pixel: 1 (off) or 4 (4 if unset).
    static let msaa = "msaa"
    /// Times the level's own draw distance.
    static let drawDistance = "drawDistance"
    /// Corrected lighting: true directional and point
    /// lights.
    static let correctedLighting = "correctedLighting"
    /// The blob shadows under characters.
    static let blobShadows = "blobShadows"
    /// Heavy smoke and spray drawn at about the original resolution (on if
    /// unset).
    static let fastSmoke = "fastSmoke"
    /// Textures drawn larger than they are filtered bicubically, not
    /// bilinearly (on if unset).
    static let bicubicTextures = "bicubicTextures"
    /// Creases and the ground under things darkened.
    static let ambientOcclusion = "ambientOcclusion"
    /// Gunfire and explosions light what's around them.
    static let flashLights = "flashLights"
    /// Ray tracing, on chips that do it in hardware (M3 and later). It has
    /// corrected lighting and flash lighting on.
    static let rayTracing = "rayTracing"
    /// Gunfire, fire, the sun and the moon brighter than white, on a screen
    /// that can show it (on if unset; off on Apple TV, where the TV has to change
    /// its mode for it).
    static let hdr = "hdr"
    /// The sky the GPU draws for each stage as it loads, not the disc's
    /// painted one (on if unset).
    static let realisticSky = "realisticSky"
    /// The sea and rivers the GPU draws, not the disc's still, tiled ones (on
    /// if unset).
    static let realisticWater = "realisticWater"
    /// Muzzle flashes and explosions the GPU draws, not the disc's small
    /// pictures (on if unset).
    static let realisticEffects = "realisticEffects"
    /// The HD textures, once they're made, in place of the disc's (on if unset).
    static let hdTextures = "hdTextures"
    /// Making them was started and isn't finished, nor paused by the player: the
    /// launcher goes on with it when it opens.
    static let hdTexturesUnfinished = "hdTexturesUnfinished"
    /// 1999 mode: the picture, HUD, health packs and sound of a console of 1999,
    /// whatever the picture's other settings say.
    static let mode1999 = "mode1999"
    /// Unfair AI: Hard's enemies aim perfectly, sense everything, press the
    /// attack, punch rapidly up close, hit twice as hard, don't flinch and have
    /// three times the health, and yours comes back more slowly.
    static let unfairAI = "unfairAI"

    /// The render resolutions offered: lines on the 480-line screen.
    static let resolutions: [(lines: Int, name: String)] = [
        (480, "Original"), (720, "720p"), (1080, "1080p"), (1440, "1440p"), (2160, "4K"),
    ]

    static func renderLines(_ defaults: UserDefaults) -> Int {
        let lines = defaults.integer(forKey: renderLines)
        return resolutions.contains { $0.lines == lines } ? lines : 480
    }

    static let defaultMsaa = 4
    static let defaultFastSmoke = true
    static let defaultBicubicTextures = true
    #if os(tvOS)
    static let defaultHdr = false
    #else
    static let defaultHdr = true
    #endif
    static let defaultRealisticSky = true
    static let defaultRealisticWater = true
    static let defaultRealisticEffects = true
    static let defaultHdTextures = true

    static func hdr(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: hdr) == nil ? defaultHdr : defaults.bool(forKey: hdr)
    }

    static func realisticSky(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: realisticSky) == nil ? defaultRealisticSky : defaults.bool(forKey: realisticSky)
    }

    static func realisticWater(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: realisticWater) == nil ? defaultRealisticWater : defaults.bool(forKey: realisticWater)
    }

    static func realisticEffects(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: realisticEffects) == nil
            ? defaultRealisticEffects : defaults.bool(forKey: realisticEffects)
    }

    static func hdTextures(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: hdTextures) == nil ? defaultHdTextures : defaults.bool(forKey: hdTextures)
    }

    static func bicubicTextures(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: bicubicTextures) == nil ? defaultBicubicTextures
                                                        : defaults.bool(forKey: bicubicTextures)
    }

    static func fastSmoke(_ defaults: UserDefaults) -> Bool {
        defaults.object(forKey: fastSmoke) == nil ? defaultFastSmoke : defaults.bool(forKey: fastSmoke)
    }

    static func msaa(_ defaults: UserDefaults) -> Int {
        defaults.object(forKey: msaa) == nil ? defaultMsaa : defaults.integer(forKey: msaa)
    }

    /// The draw distances offered: times the level's own.
    static let drawDistances: [(times: Double, name: String)] = [
        (1, "Original"), (2, "Far (2×)"), (4, "Farthest (4×)"),
    ]
    static let defaultDrawDistance = 2.0

    static func drawDistance(_ defaults: UserDefaults) -> Double {
        let times = defaults.object(forKey: drawDistance) == nil ? defaultDrawDistance
                                                                  : defaults.double(forKey: drawDistance)
        return drawDistances.contains { $0.times == times } ? times : 1
    }

    /// The width the game renders a level at for `aspect`, in the console's
    /// pixels (as NativeRenderWidth works it out).
    static func renderWidth(aspect: CGFloat?) -> Int {
        guard let aspect, aspect > 4.0 / 3.0 else {
            return 640
        }
        return min(1136, max(640, Int((448 * aspect / 16).rounded()) * 16))
    }

    /// Hands the game the setup screen's settings, for the whole run; call
    /// before FrontlineStart. `aspect`: the screen's, which widescreen follows.
    /// `showsHdr`: whether it can show more than white.
    static func apply(_ defaults: UserDefaults, aspect: CGFloat, showsHdr: Bool = false) {
        FrontlineSetRenderLines(Int32(renderLines(defaults)))
        FrontlineSetWidescreen(defaults.bool(forKey: widescreen) ? Float(aspect) : 0)
        FrontlineSetMsaa(Int32(msaa(defaults)))
        FrontlineSetDrawDistance(Float(drawDistance(defaults)))
        FrontlineSetCorrectedLighting(defaults.bool(forKey: correctedLighting))
        FrontlineSetBlobShadows(defaults.bool(forKey: blobShadows))
        FrontlineSetFastSmoke(fastSmoke(defaults))
        FrontlineSetBicubicTextures(bicubicTextures(defaults))
        FrontlineSetAmbientOcclusion(defaults.bool(forKey: ambientOcclusion))
        FrontlineSetFlashLights(defaults.bool(forKey: flashLights))
        FrontlineSetRayTracing(defaults.bool(forKey: rayTracing))
        FrontlineSetHdr(showsHdr && hdr(defaults))
        FrontlineSetRealisticSky(realisticSky(defaults))
        FrontlineSetRealisticWater(realisticWater(defaults))
        FrontlineSetRealisticEffects(realisticEffects(defaults))
        FrontlineSetUnfairAI(defaults.bool(forKey: unfairAI))
        FrontlineSetMode1999(defaults.bool(forKey: mode1999))
        FrontlineSetPictureSize(Float(pictureSize(defaults)))
    }

    /// Hands the game the settings that apply while it runs; call every frame.
    static func applyLive(_ defaults: UserDefaults) {
        FrontlineSetFieldOfView(Float(fieldOfView(defaults)))
        FrontlineSetFullAutoSpringfield(defaults.bool(forKey: fullAutoSpringfield))
        FrontlineSetSlamFire(defaults.bool(forKey: slamFire))
        FrontlineSetCarrotRifle(defaults.bool(forKey: carrotRifle))
        for mod in mods {
            FrontlineSetModOn(mod.index, defaults.bool(forKey: mod.defaultsKey))
        }
    }
}
