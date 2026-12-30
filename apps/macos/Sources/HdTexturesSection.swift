import SwiftUI

/// The setup screen's HD textures: making them, how far that has got, and using them or not.
struct HdTexturesSection: View {
    @AppStorage(Settings.hdTextures) private var on = Settings.defaultHdTextures
    @AppStorage(Settings.mode1999) private var mode1999 = false
    @State private var askingToDelete = false

    private var textures: HdTextures { .shared }

    var body: some View {
        Section("HD textures") {
            if textures.made > 0 {
                Picker("Textures", selection: $on) {
                    Text("Original").tag(false)
                    Text("HD").tag(true)
                }
                .disabled(mode1999)
            }
            switch textures.work {
            case .reading:
                progress(nil, "Looking through the disc…")
            case .working(let secondsLeft):
                progress(Double(textures.made) / Double(max(textures.total, 1)), workingText(secondsLeft))
            case .none:
                resting
            }
            if let problem = textures.problem {
                Text(problem).foregroundStyle(.red)
            }
            note
        }
        .onAppear {
            textures.goOn()
        }
        .confirmationDialog("Delete the HD textures?", isPresented: $askingToDelete) {
            Button("Delete", role: .destructive) {
                textures.delete()
            }
        } message: {
            Text("This frees \(size(textures.bytes)). The game goes back to the original textures, and you can make these again.")
        }
    }

    @ViewBuilder
    private var resting: some View {
        if textures.made == 0 {
            LabeledContent("Not made yet") {
                Button("Upscale Textures", action: start)
            }
        } else {
            LabeledContent(textures.finished
                ? "\(textures.made.formatted()) textures, \(size(textures.bytes))"
                : "Paused at \(count)") {
                HStack {
                    if !textures.finished {
                        Button("Continue", action: start)
                    }
                    Button("Delete…") {
                        askingToDelete = true
                    }
                }
            }
        }
    }

    private func progress(_ share: Double?, _ text: String) -> some View {
        HStack {
            ProgressView(value: share) {
                Text(text).monospacedDigit()
            }
            Button("Pause") {
                textures.pause()
            }
        }
    }

    private var note: some View {
        Group {
            if mode1999 && textures.made > 0 {
                Text("1999 mode keeps the original textures.")
            } else if textures.work != .none {
                Text("You can play now: this pauses, and goes on the next time you open the app.")
            } else if textures.made == 0 {
                Text("Sharpens the textures of every level on this Mac, from your own disc. It takes about 20 seconds on an M5, longer on older Macs, and \(size(HdTextures.expectedBytes)) of disk space.")
            } else {
                Text(textures.finished
                    ? "F2 switches between the original and HD textures while you play."
                    : "The game uses those made so far.")
            }
        }
        .foregroundStyle(.secondary)
    }

    private func start() {
        if let disc = Disc.locate() {
            textures.start(disc: disc)
        }
    }

    private func workingText(_ secondsLeft: Double?) -> String {
        guard let secondsLeft else {
            return count
        }
        if secondsLeft < 60 {
            return "\(count), less than a minute left"
        }
        let minutes = Int((secondsLeft / 60).rounded(.up))
        return "\(count), about \(minutes) \(minutes == 1 ? "minute" : "minutes") left"
    }

    private var count: String {
        textures.made.formatted() + (textures.total > 0 ? " of \(textures.total.formatted())" : "")
    }

    private func size(_ bytes: Int64) -> String { bytes.formatted(.byteCount(style: .file)) }
}
