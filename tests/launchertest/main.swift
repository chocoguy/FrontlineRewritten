// frontline_launchertest: the launcher's HD textures without its window (CMakeLists.txt says how
// to run it). Its settings are this program's own, not the app's.

import AppKit
import SwiftUI

var failures = 0

@MainActor func check(_ condition: Bool, _ what: String, line: Int = #line) {
    if !condition {
        failures += 1
        print("FAIL (line \(line)): \(what)")
    }
}

/// The app's (FrontlineApp.swift), without asking anyone.
@MainActor
enum Disc {
    static var folder = ""
    static func current() -> String? { folder.isEmpty ? nil : folder }
    static func locate() -> String? { current() }
}

let arguments = CommandLine.arguments
guard arguments.count > 1 else {
    print("usage: frontline_launchertest <disc> [pictures folder] [folder on a full disk]")
    exit(2)
}
let disc = arguments[1]
let pictures = arguments.count > 2 ? URL(fileURLWithPath: arguments[2], isDirectory: true) : nil

NSApplication.shared.setActivationPolicy(.prohibited)
let defaults = UserDefaults.standard
for key in [Settings.hdTextures, Settings.hdTexturesUnfinished, Settings.mode1999] {
    defaults.removeObject(forKey: key)
}

/// Draws the section as it is now, in a window that's never shown.
@MainActor func draw(_ name: String) {
    guard let pictures else {
        return
    }
    try? FileManager.default.createDirectory(at: pictures, withIntermediateDirectories: true)
    for dark in [false, true] {
        let view = NSHostingView(rootView: Form { HdTexturesSection() }.formStyle(.grouped).frame(width: 480, height: 230))
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 480, height: 230), styleMask: .borderless,
                              backing: .buffered, defer: false)
        window.appearance = NSAppearance(named: dark ? .darkAqua : .aqua)
        window.contentView = view
        view.layoutSubtreeIfNeeded()
        RunLoop.main.run(until: Date().addingTimeInterval(0.05))
        if let image = view.bitmapImageRepForCachingDisplay(in: view.bounds) {
            view.cacheDisplay(in: view.bounds, to: image)
            try? image.representation(using: .png, properties: [:])?
                .write(to: pictures.appendingPathComponent("\(name)\(dark ? "-dark" : "").png"))
        }
        window.contentView = nil
    }
}

@MainActor func wait(atMost seconds: Double, until done: () -> Bool) async {
    let end = Date().addingTimeInterval(seconds)
    while !done() && Date() < end {
        try? await Task.sleep(for: .milliseconds(20))
    }
}

let textures = HdTextures.shared
let unfinished = { defaults.bool(forKey: Settings.hdTexturesUnfinished) }
check(ProcessInfo.processInfo.environment["FRONTLINE_HD_TEXTURES"] != nil, "FRONTLINE_HD_TEXTURES must name a folder to use")
guard failures == 0 else {
    exit(2)
}

// Nothing yet, and nothing starts by itself.
Disc.folder = disc
textures.delete()
textures.goOn()
check(textures.work == .none && textures.made == 0 && !textures.finished && !unfinished(), "something's there at first")
draw("1 not made")

// A disc that isn't one.
textures.start(disc: "/nonexistent")
await wait(atMost: 10) { textures.work == .none }
check(textures.problem?.contains("disc") == true && !unfinished(), "a missing disc: \(textures.problem ?? "no problem")")
draw("2 no disc")

// Started, then paused: it stays paused when the launcher opens again.
textures.start(disc: disc)
check(textures.work == .reading && unfinished() && textures.problem == nil, "it doesn't start")
draw("3 reading")
await wait(atMost: 60) { textures.made > 1500 && textures.work != .reading }
draw("4 working")
let asked = Date()
textures.pause()
check(Date().timeIntervalSince(asked) < 1, "pausing took \(Date().timeIntervalSince(asked)) s")
let paused = textures.made
check(textures.work == .none && paused >= 1500 && paused < textures.total && !unfinished(), "paused at \(paused) of \(textures.total)")
check(textures.total > 6000 && textures.bytes > 0, "\(textures.total) textures, \(textures.bytes) bytes")
draw("5 paused")
textures.goOn()
check(textures.work == .none, "it goes on though the player paused it")

// Going on, then Play: the game can have it, and the launcher goes on when it opens again.
textures.start(disc: disc)
await wait(atMost: 60) { textures.made > paused + 500 && textures.work != .reading }
defaults.set(false, forKey: Settings.hdTextures)
textures.prepareToPlay()
check(textures.work == .none && textures.made > paused && unfinished(), "Play: \(textures.work), \(textures.made) made")
check(!FrontlineTextureReplacementsOn(), "Original, but the game has them on")
defaults.removeObject(forKey: Settings.hdTextures)
textures.prepareToPlay()
textures.goOn()
check(textures.work != .none, "it doesn't go on when the launcher opens")
await wait(atMost: 120) { textures.work == .none }
check(textures.finished && textures.problem == nil && !unfinished(), "ended at \(textures.made) of \(textures.total): \(textures.problem ?? "")")
check(textures.bytes > 700_000_000 && abs(textures.bytes - HdTextures.expectedBytes) < 5_000_000, "\(textures.bytes) bytes")
draw("6 done")
defaults.set(true, forKey: Settings.mode1999)
draw("7 done, in 1999 mode")
defaults.removeObject(forKey: Settings.mode1999)

// Deleted, folder and all.
textures.delete()
check(textures.made == 0 && !FileManager.default.fileExists(atPath: textures.folder), "it's still there")

// A disk that's too full.
if arguments.count > 3 {
    let full = arguments[3]
    FrontlineHdStart(disc, full)
    await wait(atMost: 30) { FrontlineHdGetStatus().stage == .failed }
    let status = FrontlineHdGetStatus()
    check(status.stage == .failed && status.problem == .noSpace && status.bytesNeeded > 700_000_000,
          "a full disk: stage \(status.stage.rawValue), problem \(status.problem.rawValue)")
}

print(failures == 0 ? "launchertest: all passed" : "launchertest: \(failures) FAILED")
exit(failures == 0 ? 0 : 1)
