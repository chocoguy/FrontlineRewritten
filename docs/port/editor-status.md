# Level editor status

Hand-maintained. The in-game level editor is a developer-only, macOS-only tool. With it, the [ROADMAP](../../ROADMAP.md) features that change level content are authored: first GP2 (more soldiers) and GP8 (day/night). The editor itself never ships. The overlay files it saves do ship, as Rewritten content.

The approved plan has milestones E0–E4:
- E0 groundwork
- E1 viewer
- E2 editing and overlays
- E3 more soldiers
- E4 day/night (done 2026-12-12)

The user's choices:
- A Dear ImGui overlay.
- Edits take effect by restarting the stage, not live.
- First uses: GP2 and GP8.

## E0: groundwork (started 2026-12-12)

| Piece | State |
|---|---|
| `tools/bpd.py`, the placed-object dumper | done |
| `.bpd` check in `tests/datacheck` | done: all 27 stages pass |
| Stage warp (`FRONTLINE_WARP=6_1`) | done: tested headless on 6_1, 2_2 and a mid-level warp to 3_1 |
| ImGui overlay groundwork (`FRONTLINE_EDITOR`, F1) | done: builds on and off; the overlay shows in display dumps; F1 not yet tried in the app |
| **E1 viewer** (freeze, free camera, markers, objects, inspector) | done; checked headless; not yet tried in the app (see below) |
| **E2 editing and overlays** (move, turn, fields, delete, undo, save, Apply; the loader) | done; the loader checked headless; editing not yet tried in the app (see below) |
| **E3 more soldiers** (clones, raised limits, Limits panel) | done; 93 soldiers alive at once on D-Day stage 2, headless; clone tools not yet tried in the app (see below) |

### tools/bpd.py

```
tools/bpd.py 6_1                  every record of D-Day stage 1, one line each
tools/bpd.py 6_1 --type soldier   one type (name or number)
tools/bpd.py 6_1 --record 12      one record: named fields, numbered properties, hex
tools/bpd.py 6_1 --varies soldier the bytes that differ between records of a type, and whether a field covers them
tools/bpd.py 6_1 --json           every record as JSON
tools/bpd.py --check              parse every stage; exits 1 on a problem
```

Stages are named by disc folder (`DATA/<mission>/<stage>`), which is not the in-game mission order. The tool reads the stage's `level.viv` with `bsdis.read_viv`.

`frontline_datacheck` walks the same records through the game's own structs (`BPDHeader`, `xyzProperty_Struct`, `TriggerObjectData_struct`). It prints a `bpd:` line with the counts.

### The overlay (FRONTLINE_EDITOR)

A Dear ImGui overlay drawn over the picture the display presents. In E0 it holds only a placeholder "Editor" window: the ImGui version, the size and frame rate, and a checkbox for ImGui's demo window.

**Which builds have it:**
- **On:** the `ninja` and `release` presets (`FRONTLINE_EDITOR` in `CMakePresets.json`). For example, `build/ninja/apps/macos/Frontline Rewritten.app`.
- **Off:** the `xcode` preset, which is the installer's and the day-to-day Xcode project. Pass `-DFRONTLINE_EDITOR=ON` to get it there.
- **Never:** tvOS and iOS. Asking for it there is forced off, with a message.
- With the option off, nothing from `third_party/` is compiled, and the editor calls in `platform.h` and the bridge do nothing (`EditorAvailable()` is false).

**Libraries** (`third_party/`, unmodified; versions in `third_party/README.md`), both MIT:
- Dear ImGui v1.93.1: the core sources, the demo window, and the Metal backend.
- ImGuizmo at `5b473bc`: `ImGuizmo.cpp/.h`, which nothing uses until E2's gizmos.

**How it works** (`platform/src/editor/editor.mm`):
- **Threads:** ImGui lives on the display thread. `display.mm`'s `Show()` calls `editor::Encode` after the game's picture is encoded, and that builds and draws the overlay's frame over the drawable. The app's events arrive on the main thread; they're queued, then handed to ImGui at the start of the next frame.
- **Display dumps:** `WritePicture` draws the last frame again over the dump's picture (`EncodeAgain`), so `FRONTLINE_DISPLAY_DUMP` shows the overlay.
- **Scale:** the view tells it the backing scale (`SetEditorScale`), so ImGui works in points and stays sharp on Retina.
- **No layout file yet:** `io.IniFilename` is null. Where one should live is for E1.

**In the Mac app** (`GameView.swift`, `Renderer.swift`):
- **F1** (key code 0x7A) shows or hides the overlay, in builds that have it. On a laptop keyboard that may need fn, unless the function keys are set to work as standard keys.
- **While it shows:**
  - Keys, typed text, modifiers, the mouse, its buttons and the wheel go to the editor.
  - The game gets no keyboard or mouse: `sendKeyboardMouse(focused: false)`, and the pointer isn't captured, so it's visible and free. Game controllers still drive the game.
  - Mouse releases go to both sides, so neither keeps a button held that it never saw let go.
- The game keeps running under the overlay. Freezing it is E1.

**Checking it without a screen:** `FRONTLINE_EDITOR_SHOW=1 FRONTLINE_HFR_RATE=60 FRONTLINE_DISPLAY_DUMP=<folder> frontline_headless <disc> 40 -` (with `FRONTLINE_WARP=6_1` for a level under it). The `displayNNN.ppm` files show the window over the game.

**Checked on 2026-12-12:**
- The overlay shows over D-Day's boat at 60 fps, and over the memory card prompt, in display dumps.
- With the editor off, the build has no ImGui symbols.
- The `xcode` and `tvos-sim` presets configure with no ImGui files.
- **Not checked:** F1, the mouse and typing in the real app (the user has to try them), and building the tvOS and iOS apps with the new bridge calls (they're stubs there).

### Stage warp

Starts a stage straight away, skipping the intro movies and the menus.

**How to use it:**
- **At launch:** `FRONTLINE_WARP=<mission>_<stage>[:easy|medium|hard]` warps the run's first boot. Headless example: `FRONTLINE_MODE=rewritten FRONTLINE_RESOLUTION=448 FRONTLINE_WARP=6_1 frontline_headless <disc> 90 <dump folder>`.
- **Mid-run:** `frontline::WarpToStage("6_1")` (`platform.h`) can be called from any thread, from the shell or a level. This is the editor's Apply. Headless tests it with `FRONTLINE_WARP_AT=<seconds>:<stage>`.

**Stage names** are disc folders (`DATA/6/6_1`). These are the game's own mission and stage numbers (the shell's `m_mission`/`m_stage`), not the order the menus list missions in.

**How it works:**
- `platform/src/warp.cpp` keeps the pending warp. It's platform state, so it outlives the reboot.
- `WarpToStage` sets the warp and raises a flag. At the game's next input update (`NativeTakeInput`, port 0, where Exit Game halts too), `WarpRebootIfAsked` reboots in place from the running game thread.
- At each boot, `main()` (`Moh2.cpp`) asks `NativeWarpStage` once.
- When a warp is pending, the movies are skipped, and the game does what the menus do to start a mission. It sets the difficulty, then does all of `GM_LOAD_MISSION` (the new-game sign, the mission and stage, the difficulty/controls/new-game flags, and `g_FinalSinglePlayerController = 0`: controller 1 is the player's), then `GM_KILL_SHELL`. The shell loop then runs once and leaves for `LoadTheGame`.
  - Without the controller, the player's `m_controllerPort` was garbage, and `CPlayerObject::BeginUpdate` crashed on `m_dpadLocked[m_controllerPort]`.
- **No memory card:** during a warp, the boot's memory card check goes on without saving instead of waiting for A (`NativeWarpPending`, `ShellMenu.cpp MemoryCardBootUpCheck`). A card that is there is still checked and autoloaded as usual.
- A stage the disc lacks (no `data/<m>/<m>_<s>/level.viv`) is logged and dropped, and the game boots normally, memory card prompt included. A malformed value is logged and ignored.
- Without a difficulty suffix, the shell's difficulty is kept: Easy (1) on a fresh boot, or the save's when `FRONTLINE_CARD_A` loads one.

**Tested headless (2026-12-12, Rewritten, 448 lines, no controller input):**
- `6_1`: the landing cutscene at 30 s, first-person play with the HUD by 75 s. The menu route reaches play at about 160 s.
- `2_2`: Arnhem's streets in play by 59 s.
- A mid-level warp, `FRONTLINE_WARP_AT=60:3_1:hard`: a 1.6 ms reboot. The AI logged its hard profile, and the stage was in play by 130 s.
- `6_1:medium` logs the medium profile.
- `9_9` and `junk` boot normally, with a message.
- Not tried: the macOS app (`WarpToStage` has no caller there until the editor), and a run with a memory card.

## E1: the viewer (2026-12-12)

The overlay now looks at the level. While the overlay shows, the game freezes, and a free camera flies through the frozen frame. Markers show every placed object and every live soldier, tank and box. A click selects one, and the inspector shows what it is.

**In the Mac app (F1):**
- **Free camera:**
  - Right-drag to look; WASD to move; E/Q up and down; Shift is 4x; the wheel changes speed.
  - It starts where the game's camera was: the player's, or a cutscene's.
  - "Camera to game's" puts it back there; double-click in Objects or "Go to" in the inspector flies to an object.
- **Editor window:**
  - The stage and the counts.
  - "Freeze game", which can be turned off to watch the AI run under the markers.
  - "Free camera", which can be turned off to look through the game's own camera.
  - Speed, and marker options: placed, live, labels, a distance limit, and each type on or off.
- **Markers:**
  - Placed objects are outlined circles colored by type.
  - Live objects sit at the object's position: soldiers as filled dots (green allied, red enemy, white no team, grey dead), tanks and boxes as squares.
  - Hover for a label; click to select; click empty ground to clear.
  - A selected live soldier shows a red line to its AI target.
- **Objects window:**
  - Placed (every record) and Live tabs.
  - A filter matching script, type, kind name or CRC, or record number. "Hide type 0" is on by default.
  - Distance from the camera, and click to select.
- **Inspector window:**
  - **For a record:** script, kind, class, team, position, yaw, size and its script's thread 0 state. Then the named core fields (and a soldier's skill, aim time, range, sight, hearing and drops), and the raw bytes.
  - **For a live object:** script, record ("Its record" selects it), team, position, health, AI move mode and target, and each script thread's state.

**How it works:**
- **`frontline/editor.h`** (decomp) is the contract: a `NativeEditorFrame` the game fills, and the hooks.
- **`game/editor/EditorView.cpp`:**
  - **`NativeEditorBeginDraw`**, before the single player's `g_scene.Draw` in `GameLoop`:
    - It takes a frame buffer (only while the overlay shows) and records the game's camera.
    - While the free camera flies, it moves whichever camera the scene draws with to the editor's rows, and rebuilds `m_worldToCamera` and `m_worldToClip`, and the camera's scene extents, as `AttemptUpdate` would. (Since 2026-12-30 that's `game/render/FreeView.cpp`, which the player's free camera uses too: [free-camera-plan.md](free-camera-plan.md).)
  - **`NativeEditorEndDraw`** puts the camera back exactly (matrices, frustum, extents), then fills:
    - every record (from `g_pTriggerObjects`), with its script's thread 0 state when that script is still the record's (script objects are pooled: `m_uniqueID != -1` and `m_trigger` matching);
    - the live objects, from `g_pGermanList`, `g_pTankList` and `g_pBoxList`: scene node position, script data health, and the AI's `m_status`, move mode and target;
    - the selected record's bytes.
- **Freezing:** `NativeEditorFrozen()` skips the update in `GameLoop` like a pause, without the pause menu. It waits until the free camera has started from a camera the level placed. Frozen from the very first level frame (the overlay shown from boot), the camera would be at the origin forever.
- **`platform/src/editor/editor.mm`:**
  - It keeps three frames, so the game never writes the one being read or the latest one.
  - The display's `Encode` reports where the picture went (`SetPicture`), and the markers map NDC onto that rectangle.
  - `ResetEditor` (in the reboot's `Reset*` list) drops the frames, the camera and the selection.
- **`editor_ui.mm`** builds the panels and markers, and publishes the camera for `NativeEditorCamera`. It answers only while the overlay shows, so closing it gives the game its camera back.
- **Camera rows:** a CCamera's local-to-world rows are, for the view `UpdateWorldToCamera` makes, screen right, view direction and screen up. Its `RotateZ(pi)` negates the first two, and GX's eye looks down -z. So the free camera writes `{right, forward, up}` from yaw and pitch, with z up.

**Env switches for display dumps:**
- `FRONTLINE_EDITOR_SHOW=1` shows the overlay from boot.
- `FRONTLINE_EDITOR_SELECT=<record>` starts with a record selected.
- `FRONTLINE_EDITOR_FREEZE=0` and `FRONTLINE_EDITOR_FREECAM=0` start those toggles off.

**Checked headless (D-Day, `FRONTLINE_WARP=6_1`):**
- Frozen: the free camera starts at the player's start, and the counts read 675 placed and 92 live.
- With record 12 selected, the inspector shows its fields: an allied soldier, skill 1, sight 70, hearing 40.
- Unfrozen, through the game's camera: the live markers follow the allied soldiers in the boat during the landing cutscene.
- The GameCube build: `regress.py` shows 0 dropped.

**Not checked:** flying, picking, typing in the filter and double-click in the real app (the user has to try them); and HFR, where replayed frames would not match the markers.

**Known limits:**
- The weapon in hand is drawn at the free camera.
- Markers come from the latest drawn frame, which can be a frame ahead of the one shown.
- The live list holds at most 512 objects.
- Multiplayer (split screen) isn't hooked.

## E2: editing and level overlays (2026-12-12)

The viewer now edits. Each stage's edits are an **overlay**: `content/levels/<m>_<s>.json` in the repo, written by the editor and applied by Rewritten as the stage loads. Classic never applies one. The overlays ship; the editor doesn't.

**Editing in the app (F1, Rewritten):**
- **Moving and turning:**
  - The gizmo on the selected placed object: T moves (all axes), R turns about z; Select hides it.
  - Or the inspector's position and yaw.
  - A cyan diamond shows where a moved object will be, joined to where it is now.
- **Fields:** the inspector's fields are edited in place:
  - team; the core fields from 0x2C on;
  - a soldier's skill, aim time, search delay, range, sight, hearing and drops.
  - An edited field shows in cyan, with an x to put it back.
- **Delete** (the button, or Delete/Backspace) marks the object to be removed: a red X. Undelete reverses it.
- **Notes:** "Revert this record" drops the record's edits, and a note can say why an edit was made.
- **In the Objects window:** edited rows start with `*` (or `x` for deleted), and "Edited only" lists just those.
- **Overlay section:** the count, "unsaved" and "not applied".
  - Save writes the file, or removes it once no edits are left.
  - **Apply** saves, then restarts the stage on the same difficulty (`RestartStage`, using the stage warp), so the game loads it with its overlay.
  - Undo/Redo (200 steps; one drag or one field's typing is one step), and Revert (back to the file).
  - Cmd+S, Cmd+Z, Cmd+Shift+Z.
- **Across Apply:**
  - The camera and the selection stay for the same stage.
  - The stage runs for 90 frames before it freezes again, so its scripts start and soldiers appear.
  - Documents of other stages stay in memory, unsaved changes included.

**The file** (`platform/src/overlay.h` has the full format):

```json
{ "format": "frontline-level-overlay", "version": 1, "stage": "6_1",
  "edits": [ { "record": 1, "class": "3A5E75AD", "at": [41.53, -149.68, -22.75],
               "position": [46.53, -149.68, -22.75], "orientation": [w, x, y, z],
               "set": [ { "offset": "0x73", "width": 1, "value": 2, "field": "skill" } ],
               "note": "moved 5 east, skill 2" } ] }
```

- `record`, `class` and `at` (the disc position) name the object the edit was made for.
- A move has both `position` and `orientation`.
- `"delete": true` removes the object.
- `set` writes 1, 2 or 4 bytes. A 12.4 field's value is its s16.

**How it applies** (`game/editor/LevelOverlay.cpp`, from `LoadPropertyData` right after `PatchUpAllPropertyData`):
- Once per load. A restart after death reuses the patched records, edits included.
- **An edit is skipped and logged** if the record's class or position differs from `class`/`at`.
- **Writes are refused** into:
  - the header (below 0x2C);
  - the patched pointers: 0x40, 0x44, 0x4C, 0x54, 0x58–0x6C, a particle's 0xEC, a light's 0x74 and 0x78;
  - beyond the record.
- **Delete** sets the type to 0, which the creation loop skips.
- It logs `frontline: overlay 6_1: N record(s) edited, M skipped`.

**Where files are read from** (`overlay.mm`), the first folder holding the stage's file:
1. `FRONTLINE_OVERLAYS=<folder>`.
2. The source tree's `content/levels`, in builds with the editor.
3. The app's `levels` resources.

The editor saves to `FRONTLINE_OVERLAYS`, else the source tree's folder. The Mac app bundles `content/levels/*.json` into `Resources/levels`, and the iOS/tvOS app into `levels/` (globbed: a new file reconfigures).

**Checked (2026-12-12):**
- Headless D-Day with a hand-written overlay:
  - record 1 moved 5 east with skill 2 (the inspector showed both);
  - record 2 deleted (gone from the list);
  - record 3's wrong class skipped with a message;
  - record 4's write into the script pointer refused.
- Classic with the same overlay applied nothing; the editor-off build applied it.
- A JSON in `content/levels` landed in the Mac app's `Resources/levels`.
- The tvOS simulator's platform and game libraries build.
- The GameCube build: `regress.py` shows 0 dropped.
- The editing UI rendered with the overlay loaded (counts, `*` marks, the editable inspector).

**Not checked:** dragging the gizmo, typing in fields, Save, Apply and undo in the real app (headless can't click or type). These are the user's to try. Also: whether the game reads a turned record's quaternion the way the gizmo shows it.

## E3: more soldiers (GP2, 2026-12-12)

An overlay can now add placed objects (clones), and raise how many soldiers may be alive at once. The game's pools are larger natively, so a stage can hold far more soldiers than the GameCube's 25.

**Clones** (overlay `"clone": <source>` edits; `game/editor/LevelOverlay.cpp`):
- **What one is:** a new placed object, made from a copy of its source record as the disc has it (before the source's own edits), at the clone's position, with its sets. It's appended to `g_pTriggerObjects` after the disc's records.
- **Shared pointers:** the copy's pointers (script name, groups, message lists) still point into the source record, which stays loaded. So a clone has its source's script and groups, and appears when its source would: a `StartOnInitialize` soldier at once, a `StartById…` one when its ID fires.
- **No proximity events:** clones aren't in the property BSP tree's leaves. That's fine for soldiers and pickups; a copy of a volume trigger wouldn't fire.
- **Ordinals:** each clone keeps its ordinal (its place among the file's clones). A removed clone stays in the file with `"delete": true`, so the others keep their place, and their records keep matching the editor's document. The game publishes each record's ordinal (`NativeOverlayCloneOrdinal`).
- **Order:** clones are made before the regular edits apply, so a deleted or edited source still copies as it was. Clones of one source share its identity check (class and disc position).

**The cap on soldiers alive** (overlay `"level": {"maxActiveSoldiers": N}`):
- In Rewritten single player it replaces the level's own number (`LS_MAX_SOLDIERS`; D-Day stage 2's is 15), up to `NATIVE_MAX_ACTORS`.
- `NativeMaxActiveSoldiers` reads it in `InitObjectCreators`, before the records load.
- Classic and multiplayer keep the level's own number.

**Raised limits** (native only, both modes; `sdk/frontline/limits.h`). The GameCube build keeps its sizes through `GC_SIZE`:

| Limit | Where | GameCube | Native |
|---|---|---|---|
| Placed objects | `MAX_TRIGGERS`, propdat.h | 2000 | 4096 |
| Live soldiers and tanks | actor pool, objcreate.cpp | 25 | 160 |
| Animated object slots | factory, mainloop.cpp | 26 (+ corpses) | 161 (+ corpses) |
| Animated volumes (2 per soldier) | objcreate.cpp | 50 | 370 |
| Box volumes | objcreate.cpp | 450 | 770 |
| Weapons | weaponfactory.cpp | 150 | 790 |
| Script objects | bsobject.cpp | 880 | 4096 |
| Script instance pools S/M/L | bsutil.cpp | 800/50/30 | 4000/400/400 |
| Script events and their blocks | bsevents.cpp | 128/128 | 1024/1024 |
| Script timers / schedules | bstimer.cpp, bsschedule.cpp | 256/128 | 2048/1024 |
| Message registrations | bsutil.cpp | the level's | 8× the level's |
| Draw list | `theRenderList`, Moh2.cpp | 192 KB | 3 MB (was 768 KB) |

**How they were found:** a stress overlay cloned D-Day stage 2's three `StartOnInitialize` GIs 30 times each (90 clones, cap 120), and each crash showed the next limit:
1. animated volumes (`CSoldierObject::Init`);
2. weapons (`CWeaponFactory::CreateWeapon`, which doesn't check for running out);
3. script event records;
4. the draw list overrunning 768 KB in `CPartBin::Link`. Nothing checks it: it corrupts quietly. 24 and 48 clones ran, 90 didn't, and 3 MB fixed it.

Then 93 soldiers were alive at once for 45 s: the trench full of GIs, and 156 live objects in the editor.

**Editing clones in the app:**
- **The inspector's "Copies" section:**
  - **Clone:** one copy beside the object, selected.
  - **Place by clicking:** each click in the picture places a copy where the pointer meets the object's height (Esc stops).
  - **Spray:** N copies within a radius at its height, facing random ways if "turn" is on.
- **Pending clones** (not applied yet) show as cyan crosses. They're listed in Objects as `+n`, and can be selected, moved with the gizmo, and have their fields edited (shown with the source's bytes). After Apply they're real records: the selection follows, and the inspector says "Clone n of #source".
- **"Remove clone"** marks one deleted (undo brings it back). A clone of a clone copies the same source with the same sets.
- **The Limits panel** (Editor window) shows, colored at 70% and 90%:
  - placed objects (disc and clones) and soldiers alive against the cap (with the level's own);
  - the soldier/tank pool, object slots and script objects;
  - script memory S/M/L, and the draw list's peak.
  - It has a field for the overlay's "Soldiers alive at once" (0: the level's own).

**Not checked:**
- Clone, spray, click placement and the Limits field in the real app. Headless checked the loader and the limits.
- Frame rate with 90+ soldiers (each is skinned, animated and thinks every frame).
- Clones of types other than soldiers.
- Whether soldiers sprayed onto uneven ground stand on it: they're placed at the source's height, so stairs and slopes may need the gizmo's z.

**Next (E4):** day/night (GP8): fog, lights, and a world tint. Done; see below.

## E4: day/night (GP8, 2026-12-12)

**Changed 2026-12-30** ([0023](../architecture/0023-day-and-night.md)): a variant's file (now `.night.json` or `.day.json`) holds only its lighting and stamp, and other edits are the plain file's in both versions; the menus offer it once a stage is finished, and the setup screens' Time of day picker is gone. `worldLift` is new. What's below about whole-overlay variants and the setting is how it was.

An overlay can now relight a stage, and a stage can have a night version of its own, chosen by a new Rewritten **Time of day** setting.

**Where a level's lighting comes from** (found 2026-12-12):
- **The level settings resource** (`levelfile.lfc`, resource 0xD; `LoadLevelSettings` in `mainloop.cpp`):

  | Field | Meaning |
  |---|---|
  | 18–20, 21, 22 | fog color, start, end |
  | 23–25 | clear color |
  | 29–31, 32 | ambient color and intensity |
  | 33–39, 40–46, 47–53 | three directional lights: dir, color, intensity |

  Fields 1–6 are the sky box's faces. Scripts' `SetDefaultFogParams` reads the fog back later. Some stages leave fields empty (6_2 has no ambient or directional values).
- **Light volumes** (`.bpd`, `BPDLightVolume`, 0x30 bytes): an AABB (the first 6 floats, which the struct had as unknown), planes, and lights (an ambient and directional lights, colors 0..1). Inside one, characters and props are lit by its lights; outside every volume, by the level's default lights (above). So outdoors and indoors are relit separately.
- **The world** is baked vertex color. It doesn't use these lights, only the animated point lights near it.
- **Animated lights** (type 14, `MOH_animatedLight_Struct`) keep a pointer to their record and play color and intensity frames (behind pointers at 0x74/0x78). LOOP and PINGPONG ones are made at load (`CreateObject`); ONCE ones are made on demand by ID. Only 14 are on the whole disc, in 2_1, 2_2, 4_1, 5_1, 5_2 and 5_4. Their pool is 10 on GameCube (now `NATIVE_MAX_ANIM_LIGHTS`, 64, natively).
- **Fog records** (type 15, `FogParams`): the script reads properties 22–26 (0x78 start, 0x7C end, 0x70/0x72/0x74 RGB) and calls `SetFogParams`.

**The overlay's lighting** (`"level"` block; `platform/src/overlay.h` has the format):
- `fog`, `clearColor`, `ambient`, `lights` (up to 3, `null` keeps one): written into the settings resource by `NativeApplyLevelSettings`, at the top of `LoadLevelSettings`, every load and restart. A pristine copy of the fields is kept per stage, so a part turned off goes back to the level's own.
- `worldTint`, `skyTint`: per-channel factors (1 = unchanged, up to 2) on the world bin's vertex colors and the sky box's (`platform/src/gx/gx_tint.h`). Both renderers apply them: the GX path scales the decoded vertex color in `gx_vertex.cpp` `Draw`; Modern passes the packed tint in `MeshUniforms` (the spare word) to `mesh_vertex` and `mesh_vertex_lit`. The sky is recognised by its draw class (`NATIVE_DRAW_SKY`), the world by its bin (`NATIVE_BIN_WORLD`).
- `volumeTint`: multiplies every light volume's light colors once a load (in `NativeApplyLevelOverlay`).
- **A "light" edit** (`"light": {"color": [r, g, b], "intensity": x}`, type 14 only) gives the light one frame of its own color and intensity, in new memory, looping. It also drops the record's script: a scripted light (`StartLight`) is made only when message 0x34 switches it on, while a light without a script is made at load (`LoadPropertyData`), so a steady light is always on. It works on clones too, so lights are added by cloning one (the stage must have one).
- Classic never applies any of it; without a file nothing changes (tints stay identity).

**Variants:** `content/levels/<m>_<s>.night.json` is a whole overlay of its own. It's used instead of `<m>_<s>.json` when Time of day is Night and the stage has one; otherwise the plain file applies. A variant starts in the editor as a copy of the day file (its document loads the plain file until the variant is saved), so later day edits don't carry over by themselves.

**Time of day setting:** Original or Night (where made), on the Mac and iOS/tvOS setup screens (Rewritten only). `frontline::SetTimeOfDay`, bridge `FrontlineSetTimeOfDay`; `FRONTLINE_TIME_OF_DAY=original|night` overrides it. The editor changes it while the game runs.

**The editor's Level window** (collapsed at first, below Editor):
- **Version:** Day / Night switches the setting and restarts the stage in that version. It shows the file being edited, and whether saving will create it.
- **Night preset** fills in the look tried on 6_2; **Level's own lighting** clears it.
- **Parts:** each has a checkbox that starts it from the level's own values: fog, clear color, sky tint, world tint, ambient, lights 1–3, volume tint.
- **Live preview:** every change shows at once. The game thread applies fog, clear color and default lights before the next drawn frame (`NativeEditorTakeLighting`, then `NativeApplyLevelLightingNow`); tints apply on the display thread. The volume tint needs Apply. Changes undo, save and apply like the other edits.
- **Light volumes:** "Show light volumes" draws their boxes, colored by their ambient light, and lists them (click one to fly there).
- **Inspector:**
  - Animated lights show radius, ID, mode and frames, and a **Steady color** section (the "light" edit).
  - Fog records show their start, end and RGB. Float fields can be edited.
- **Limits** shows the animated light pool.

**Checked (headless, 2026-12-12):**
- D-Day stage 2 night (`6_2.night.json` with the preset's values):
  - World, sky and fog go dark blue on GX and on Modern.
  - With the volume tint, the soldiers and the weapon darken too. Without it they stayed lit: the trench is inside light volumes.
  - The log reads "64 light volume(s) tinted" and "level lighting applied (flags 0x4f)".
- With Time of day Original, the same folder's plain `6_2.json` applied instead (its soldier cap), not the night file.
- On 4_1, a clone of record 0 (a `StartLight` light) with a steady red color and an 8 m radius: before the script was dropped it was cloned but never made (0 of 64 in the pool); after, it's made at load (1 of 64). Its glow wasn't seen in a dumped frame (the start camera may not face it).
- The Level window collapsed and the Editor, Objects and Inspector windows draw over the night picture (editor shown, 6_2 night).
- Classic with Time of day Night and the same files: no overlay or lighting applied.
- A build with the editor off compiles, with no ImGui symbols.
- The GameCube build: `regress.py` 0 dropped.

**Not checked:**
- The Level window, preview and Version switch in the real app (only headless display dumps).
- How the night looks while playing through a whole stage.
- Scripted fog changes (`SetFogParams` from FogParams records and scripts) still use their daytime colors unless their records are edited.
- Particles (smoke, fire, muzzle flashes) and the HUD aren't tinted.
- The iOS/tvOS builds of these files, and the Time of day picker on those setup screens.
- Whether the added light lights the world and characters as expected (only that it's made).

## Imports window (I7 of the imports plan, 2026-12-19)

The editor can now say what a stage borrows from other stages (the overlay's `"imports"` block; `platform/src/overlay.h` has the format, `content/levels/README.md` the overview) without editing JSON by hand.

**The Imports window** (collapsed at first, below Squad; `platform/src/editor/editor_imports.mm`):
- **This stage's imports:** the block as it will be saved. Each entry has its options: a soldier's or prop's alias (needed when the stage already has that CRC, flagged "here already"), and a gun's "first person" switch (only when its donor stage has the player version). The x button removes an entry.
- **Browse a stage:** another stage's soldiers, enemy guns, player guns and props, with a filter. Each row says "here" (the stage has it), "imported", or offers **Import**. A soldier the stage already has can be imported as a **Copy** under an alias. Importing a player gun turns an existing enemy import of the same gun into the whole gun.
- **Soldier types:** `soldier-types.json`'s composed types. Each has a "used here" checkbox, which adds or removes the stage's import of it, and an editor: the base (a stage, then one of its soldiers), each part (the base's, or a stage and one of the names its soldiers use, or any name typed in; headgear also "none"), the headgear offset, the voice stage and a note. Problems show in red: the file's rules, a name whose CRC is a disc soldier's, a duplicate name, and a base, body, face or headgear the named stage lacks. Uniform and face textures aren't checked against the packs. The file is saved by itself ("Save types").
- **Apply** saves the overlay (and the types file if changed), then restarts the stage. Imports changes undo with the stage's other edits; the types file has Revert.

**The Inspector** has a **Soldier** section for placed soldiers: **kind** (the look at 0x48: the stage's own soldier types, then what it imports) and **gun 1–3** (0x98, 0x9C, 0xA0: every weapon with an enemy model, by name). Picking a gun the stage neither has nor imports adds a weapon import from the first stage with the model, which also gives its fire sound.

**Where the lists come from:** `platform/src/editor/editor_catalog.mm` reads each stage's `level.viv` directory, `levelfile.lfc` records and the weapon table straight from the disc folder (`frontline::os::DiscHostPath`), once per stage, so browsing never touches the game's heap. Opening the gun list the first time reads every stage's records (a fraction of a second).

**Checked (headless, 2026-12-19):** on 6_2 with a test overlay (a weapon, a soldier, a prop and the three I4 test types) and record 31 selected, display dumps show the imports table, 1_1's 21 soldiers, 3 player guns and 52 props, the Inspector's kind as "[type] mixed_officer_test" and gun 1 as the Thompson, and the type editor with `broken_test` flagged. Saving from the window wrote the overlay and `soldier-types.json` back identical to what was read (imports, edits, types).

**Not checked:** clicking through any of it in the real app (combos, Import buttons, Apply), since a headless run can't click.

## What the .bpd holds (found 2026-12-12)

**The file is little-endian on the disc.** The GameCube build swaps it at load; native builds use it as is.

**Records** are back to back from `BPDHeader::m_properties`. Each starts with `xyzProperty_Struct`:
- `classCRC` at 0x0, `size` at 0x4, `type` at 0xC, position (3 floats) at 0x10, and a quaternion (w, x, y, z) at 0x1C.
- The core properties run from 0x2C to 0x6C. Type data starts at 0x70.
- Pointers are **offsets from the record's start** until `PatchUpCore` fixes them up:
  - the script (class) name at 0x40
  - the groups list at 0x44
  - the message lists at 0x58–0x68
  - two more pointers at 0x4C and 0x54

**Script properties.** Scripts read properties by number through `_LoadPropertyData` (`bsmachin.cpp`), and `tools/bpd.py` names fields by those numbers (`p<n>`). The core properties:

| Property | Offset | Meaning |
|---|---|---|
| p0 | 0x36 | a category, not an ID: 7 for every soldier, 3 for every mechanic |
| p4 | 0x35 | team |
| p5 | 0x48 | the kind CRC (the CRCs named in `propdat.cpp`) |
| p7 | 0x50 | what `CreateObject` creates |
| p8 | 0x2C | shape |
| p9–p11 | 0x2E–0x32 | extents, 12.4 fixed point |
| p18, p20 | 0x34 | flag bits |
| p2, p19, p21 | 0x38, 0x3A, 0x3C | not decoded yet |

**Type 3 (`MOH_enemy_Struct`) is every AI soldier, allies included.** D-Day's landing craft soldiers are type 3 with team 1. The tool calls the type "soldier".

**Teams:** 0, 1 or 2. On D-Day, 38 soldiers are team 1 (allies), 15 are team 2, and 10 are team 0. The scripts may set the team of the team 0 ones.

**Known soldier fields** (from the swaps and the property reader):
- skill (0x73)
- aim time (0x75)
- range, sight and hearing (0x7E, 0x80, 0x82; 12.4 fixed point)
- drop type and drop ID (0x71, 0x90)

On D-Day, `--varies soldier` shows that every byte that differs between soldiers falls inside a known or numbered field.

**Type 0 records** are skipped by the game's creation loop. They can be shorter than the core: most stages end with a 0x3C-byte one. The plan's `delete` edit sets a record's type to 0.

**Invariants on every record of all 27 stages:**
- the quaternion has unit length
- teams are 0–2
- the script and groups offsets fall inside their record
- the group IDs are sorted (`(category << 16) | group`)

**Counts:**
- 12,621 records in all.
- The largest stage is 2_2, with 1,089 records. `MAX_TRIGGERS` is 2000, so there's room to add soldiers even before the planned raise to 4000.

| Type | Records |
|---|---|
| 0 (none) | 279 |
| 1 (core) | 3,688 |
| 2 (mechanic) | 2,314 |
| 3 (soldier) | 1,508 |
| 4 (powerup) | 1,880 |
| 5 (waypoint) | 2,275 |
| 8 (mechenvmod) | 30 |
| 9 (particle) | 464 |
| 10 (projgen) | 92 |
| 11 (projtarget) | 63 |
| 13 (playerpath) | 3 |
| 14 (light) | 14 |
| 15 (fog) | 11 |

- Stages `7_1`–`7_8` are almost all powerups: the multiplayer maps.
- D-Day stage 1 (`6_1`) has 675 records, including 63 soldiers, 2 fog records, 4 light volumes and 44 AI paths. It has no A* path nodes.
- Only 14 animated-light records exist on the whole disc, so GP8's night versions will mostly add lights rather than edit them.

## Open questions for later milestones

- The undecoded core fields p2, p19 and p21, and the pointers at 0x4C and 0x54.
- Whether team 0 soldiers get their team from their scripts.
- How groups are used: scripts that count a group's kills would also count clones.
