import Foundation
import Observation

/// The HD textures: the disc's level textures upscaled on this Mac, kept in Application Support
/// (platform/src/upscale). They're made while the setup screen is open. Play pauses that, so the
/// game has the GPU to itself and uses those that are done; it goes on the next time the app opens.
@MainActor
@Observable
final class HdTextures {
    static let shared = HdTextures()

    enum Work: Equatable {
        case none
        case reading
        case working(secondsLeft: Double?)
    }

    private(set) var work = Work.none
    /// Textures made, how many there will be (0: not known yet), and the disk space they take.
    private(set) var made = 0
    private(set) var total = 0
    private(set) var bytes: Int64 = 0
    /// Why it stopped, if something went wrong.
    private(set) var problem: String?

    var finished: Bool { made > 0 && made == total }

    /// About what all of them take, to say before the first is made.
    static let expectedBytes: Int64 = 812_000_000

    /// Where they're kept: FRONTLINE_HD_TEXTURES, as in the game, or Application Support.
    let folder: String = {
        if let folder = ProcessInfo.processInfo.environment["FRONTLINE_HD_TEXTURES"], !["", "0", "off"].contains(folder) {
            return folder
        }
        let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSTemporaryDirectory(), isDirectory: true)
        return support.appendingPathComponent("Frontline Rewritten/Textures", isDirectory: true).path
    }()

    private var watching: Task<Void, Never>?
    /// Keeps the Mac from idling to sleep meanwhile.
    private var activity: (any NSObjectProtocol)?

    private init() {
        refresh()
    }

    /// The setup screen opened: what was unfinished goes on.
    func goOn() {
        refresh()
        // (Of those made by frontline_upscale before it kept the total, it looks how many there are.)
        if UserDefaults.standard.bool(forKey: Settings.hdTexturesUnfinished) || (made > 0 && total == 0),
           let disc = Disc.current() {
            start(disc: disc)
        }
    }

    func start(disc: String) {
        guard work == .none else {
            return
        }
        problem = nil
        work = .reading
        UserDefaults.standard.set(true, forKey: Settings.hdTexturesUnfinished)
        activity = ProcessInfo.processInfo.beginActivity(options: .userInitiated, reason: "Upscaling Frontline's textures")
        FrontlineHdStart(disc, folder)
        watching = Task {
            while !Task.isCancelled && update() {
                try? await Task.sleep(for: .milliseconds(200))
            }
        }
    }

    /// The player's Pause: it doesn't go on by itself.
    func pause() {
        stop()
        UserDefaults.standard.set(false, forKey: Settings.hdTexturesUnfinished)
    }

    func delete() {
        pause()
        FrontlineHdDelete(folder)
        refresh()
    }

    /// Play: the game takes what's made.
    func prepareToPlay() {
        stop()
        FrontlineSetHdTexturesFolder(folder)
        // (Without any, a developer's own replacements stay on.)
        if made > 0 {
            FrontlineSetTextureReplacementsOn(Settings.hdTextures(.standard))
        }
    }

    private func stop() {
        guard work != .none else {
            return
        }
        FrontlineHdStop()
        _ = update()
    }

    /// Follows the work; false once it's over.
    private func update() -> Bool {
        let status = FrontlineHdGetStatus()
        switch status.stage {
        case .reading:
            work = .reading
            return true
        case .working:
            made = status.done
            total = status.total
            work = .working(secondsLeft: status.secondsLeft >= 0 ? status.secondsLeft : nil)
            return true
        default:
            break
        }
        if status.stage == .done || status.stage == .failed {
            UserDefaults.standard.set(false, forKey: Settings.hdTexturesUnfinished)
        }
        problem = status.stage == .failed ? explain(status) : nil
        work = .none
        watching?.cancel()
        watching = nil
        if let activity {
            ProcessInfo.processInfo.endActivity(activity)
        }
        activity = nil
        refresh()
        return false
    }

    private func refresh() {
        let info = FrontlineHdGetInfo(folder)
        made = info.textures
        total = info.total
        bytes = info.bytes
    }

    private func explain(_ status: FrontlineHdStatus) -> String {
        switch status.problem {
        case .noTextures:
            return "No level textures were found on the disc. Check the disc folder below."
        case .noSpace:
            // (With some to spare: kSpareBytes in job.mm.)
            let needed = (status.bytesNeeded + 500_000_000).formatted(.byteCount(style: .file))
            return "There isn't enough space on the disk: this needs about \(needed) free."
        case .cantWrite:
            return "The textures can't be saved. Another copy of the app may be making them already."
        default:
            return "The upscaler couldn't run on this Mac."
        }
    }
}
