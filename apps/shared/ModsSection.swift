import SwiftUI

/// The mods, a toggle each (`Settings.mods`): the Mac's Settings and the TV's
/// setup screen.
struct ModsSection: View {
    var body: some View {
        Section("Mods") {
            ForEach(Settings.mods) { mod in
                ModToggle(mod: mod)
            }
            Text("Single player. A mod takes effect from the next mission or stage you start.")
                .foregroundStyle(.secondary)
        }
    }
}

private struct ModToggle: View {
    let mod: Settings.Mod
    @AppStorage private var on: Bool

    init(mod: Settings.Mod) {
        self.mod = mod
        _on = AppStorage(wrappedValue: false, mod.defaultsKey)
    }

    var body: some View {
        Toggle(isOn: $on) {
            Text(mod.title)
            Text(mod.summary)
        }
    }
}
