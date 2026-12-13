# Third-party code

Vendored as is (no local changes), for the developer-only level editor (`FRONTLINE_EDITOR`,
macOS dev builds only; see `docs/port/editor-status.md`). Nothing here is in the installer's,
tvOS or iOS builds.

| Folder | What | Version | License |
|---|---|---|---|
| `imgui/` | [Dear ImGui](https://github.com/ocornut/imgui): the core sources and the Metal backend | v1.93.1 (`1ddd7ee`) | MIT (`imgui/LICENSE.txt`) |
| `imguizmo/` | [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo): `ImGuizmo.cpp/.h` only (it was `src/` upstream) | `5b473bc` (2026-11-24) | MIT (`imguizmo/LICENSE`) |

To update, copy the same files from a newer checkout and update the table.
