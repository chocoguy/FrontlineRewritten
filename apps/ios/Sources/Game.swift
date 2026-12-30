#if os(tvOS)
import AVFoundation
#endif
import UIKit

/// Starting the game with the setup screen's settings (`Settings`).
@MainActor
enum Game {
    /// The game is running (not before Play, nor after Exit Game).
    private(set) static var started = false

    /// Starts the game; the reason, if it can't. After Exit Game, it starts
    /// again from a cold boot with the setup screen's settings as they are
    /// now.
    static func start() -> String? {
        guard !started else {
            return nil
        }
        guard let disc = Disc.locate() else {
            return Disc.missing
        }
        #if os(tvOS)
        SaveBackup.restoreIfNeeded(folder: Saves.folder)
        FrontlineSetSaveChangeCallback(saveChanged)
        #endif
        FrontlineSetSaveFolder(Saves.folder.path)
        Settings.apply(.standard, aspect: Settings.screenAspect, showsHdr: Settings.screenShowsHdr)
        if let textures = HdTextures.folder {
            FrontlineSetHdTexturesFolder(textures)
            FrontlineSetTextureReplacementsOn(Settings.hdTextures(.standard))
        }
        FrontlineSetExitGameOffered(true)
        guard FrontlineStart(disc) else {
            return "The game image (FrontlineGame.so) is missing or didn't load. Rebuild the app."
        }
        started = true
        return nil
    }

    /// Exit Game: stops the game in place, for the setup screen. False if it
    /// didn't stop within a few seconds (it's still running).
    static func stop() -> Bool {
        guard started, FrontlineStopGame() else {
            return false
        }
        started = false
        return true
    }
}

extension Settings {
    /// The screen the app is on.
    @MainActor static var screen: UIScreen? {
        UIApplication.shared.connectedScenes.compactMap { ($0 as? UIWindowScene)?.screen }.first
    }
}

#if os(tvOS)
/// The TV's screen, for the shared settings (SettingsKeys.swift).
extension Settings {
    /// A TV is 16:9.
    static let screenAspect: CGFloat = 16.0 / 9.0

    /// Whether the TV can show more than white: it's in an HDR mode, or can be put
    /// in one (GameViewController asks for it).
    @MainActor static var screenShowsHdr: Bool {
        (screen?.potentialEDRHeadroom ?? 1) > 1 || AVPlayer.eligibleForHDRPlayback
    }
}

/// The saves' change hook (FrontlineSetSaveChangeCallback): backs them up
/// (SaveBackup). It runs on the game's thread, so it's a top-level function
/// with no actor of its own: a closure written in a main-actor function
/// would be the main actor's, and Swift's isolation check stops the app when
/// another thread calls it.
private func saveChanged(_ path: UnsafePointer<CChar>?, _ removed: Bool) {
    SaveBackup.schedule(folder: Saves.folder)
}
#endif

/// The app's Caches folder: the only place a tvOS app writes (the saves
/// are backed up in the user defaults, SaveBackup), and where a disc is
/// pushed during development.
enum Caches {
    static func folder(_ name: String) -> URL? {
        guard let caches = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask).first else {
            return nil
        }
        return caches.appendingPathComponent(name, isDirectory: true)
    }
}

/// The folder the saves are kept in (platform/src/save.mm makes it): in
/// Application Support on iPhone and iPad, which lasts; in Caches on the TV,
/// the only place it can write.
enum Saves {
    static var folder: URL {
        #if os(tvOS)
        let base = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)
        #else
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)
        #endif
        let root = base.first ?? URL(fileURLWithPath: NSTemporaryDirectory(), isDirectory: true)
        return root.appendingPathComponent("Saves", isDirectory: true)
    }
}

/// The HD textures built into the app (tools/tvos/port makes them on the Mac, from the same
/// disc), read where they are.
enum HdTextures {
    /// Their folder, or nil if the app was built without them.
    static let folder: String? = {
        guard let folder = Bundle.main.url(forResource: "HdTextures", withExtension: nil)?.path,
              FrontlineHdGetInfo(folder).textures > 0 else {
            return nil
        }
        return folder
    }()
}

/// Finds the extracted disc (the folder holding sys/ and files/): the
/// FRONTLINE_DISC environment variable, a Disc folder in Caches (pushed there
/// during development), or the Disc folder in the app.
enum Disc {
    static let missing = """
        No disc found. Build the app with the disc in it, or launch it with FRONTLINE_DISC set to \
        an extracted disc folder.
        """

    static func locate() -> String? {
        let candidates = [
            ProcessInfo.processInfo.environment["FRONTLINE_DISC"],
            Caches.folder("Disc")?.path,
            Bundle.main.url(forResource: "Disc", withExtension: nil)?.path,
        ]
        return candidates.compactMap { $0 }.first { FrontlineIsDisc($0) }
    }
}
