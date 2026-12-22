import Foundation

/// Which build this is, for the setup screen: when the app or the game image
/// inside it was last built, whichever is newer. (The version and commit don't
/// change until something's committed.)
enum BuildStamp {
    /// "Built Dec 21, 2026 at 8:08 PM · release"
    static let text: String = {
        let image = Bundle.main.privateFrameworksURL?.appendingPathComponent("FrontlineGame.so")
        let built = [Bundle.main.executableURL, image].compactMap { file in
            try? file?.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate
        }.max()
        guard let built else {
            return "Unknown build"
        }
        let when = "Built \(built.formatted(date: .abbreviated, time: .shortened))"
        return folder.map { "\(when) · \($0)" } ?? when
    }()

    /// The build folder it runs from (build/<folder>/…), if it does.
    private static var folder: String? {
        let parts = Bundle.main.bundleURL.pathComponents
        guard let build = parts.lastIndex(of: "build"), build + 1 < parts.count - 1 else {
            return nil
        }
        return parts[build + 1]
    }
}
