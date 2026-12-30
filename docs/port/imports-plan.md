# Cross-stage imports

Hand-maintained. **Built 2026-12-19 (approved the same day; milestones I0–I8).** This is the design as built. The user's test: Arnhem Knights (3_3) with its 19 British paratroopers swapped for 82nd Airborne troopers and their guns ("Works great"). The test files were removed afterwards.

Each stage loads only what its own `level.viv`, `levelfile.lfc`, texture pack and sound banks hold. **Imports** let a stage borrow from any other stage:
- soldier types, with their models, textures and voices;
- props;
- enemy guns, with their fire sounds;
- the player's first-person guns.

Imports also build new soldier types from parts of different stages (**composed types**). Roles and ranks, allies anywhere, loadouts and new levels all need this.

## The user's decisions (2026-12-19)

- **Enemy uniforms and gear drive the first milestones.**
- **Sounds are included:** a borrowed gun fires, and a borrowed soldier speaks, with its home stage's sounds.
- **Composed soldier types are in scope.**
- Not asked: imports apply in single player only, once per level boot. A death restart keeps them; a level change reboots and starts over.

## Facts the design rests on

All checked over the 27 stages. `tools/assets.py check` and `tests/datacheck` keep checking them.

1. **File names are global.** Any file name in more than one `level.viv` has the same bytes everywhere (941 shared names, 0 differ). Only `levelfile.lfc` differs per stage. So a file can come from any stage that has it.
2. **Model CRCs are global.** The same type-9 (soldier), 0xA (prop), 0x13 (player gun) or 0x15 (hier) CRC is the same record in every stage (197 shared, 0 differ). An empty string field is kind 0/4 in some stages and plain 0 in others, so compare values, not kinds.
3. **Pack texture names are not global.** 58 of 139 shared names differ between stages, and every HTxx face does. `.dmf` bodies, faces and first-person guns bind textures by name from their stage's one `.tpk` (`CDMesh::BindTextures` writes into the mesh in place). So a borrowed one needs its home pack and its own copy of the `.dmf`. `.msh` props, helmets and enemy guns carry their own textures.
4. **The shared tables are identical:** `bsbifunc.dat`, the four `weapbul_*.dat`, `soldier.skl` and `eventsystem.aem`. Every stage knows all 45 weapon types, so a missing enemy gun is only a missing `.msh`. Every stage asks for 19–26 enemy-gun models it lacks; they load as NULL. That's why borrowing is explicit, never an automatic fallback.
5. **Sounds:** each bank kind has one bank id in every stage (GunBnk 692, VocBnk 2404, ImpBnk 1588, ScrBnk 2333, MovBnk 1787, VehBnk 4831, StrBnk 3810, Load 4014). A slot holds different samples in different stages, so banks can't be merged slot by slot. Only 2_1 and 3_3 have real voice banks (their allies' voices); the other stages have a 6 KB placeholder.
6. **Animations:** every stage's `.emt` already has first-person clips for all 16 player gun types (`weapon_cb`, callback 1300, keyed by weapon type). `animsnd.som` tables are tiny per-stage set-piece lists. So guns need no animation merge.

## Declaring imports

### Per stage: the overlay's `"imports"` block

In `content/levels/<m>_<s>.json`, next to the stage's edits. The full format is in `platform/src/overlay.h`.

```json
"imports": {
  "weapons":  [ { "type": 22, "from": "4_2", "name": "ENEMYSTG44" },
                { "type": 24, "from": "2_3", "player": true, "name": "STG-44" } ],
  "soldiers": [ { "from": "1_2", "crc": "FA80585F", "alias": "officer_1_2" } ],
  "props":    [ { "from": "2_2", "crc": "D4F81A06" } ],
  "types":    [ "us82_ht01c_net" ]
}
```

- **Weapons:**
  - Named by `type` (the index in `weapbul_*.dat`) or by `crc`.
  - The enemy model comes from any stage that has it.
  - `"from"` also routes the gun's fire and reload sounds to that stage's gun bank.
  - `"player": true` also brings the first-person gun from `"from"` (its 0x13 record, model, pack and HUD icon). The player still has to be given it: a pickup or a loadout.
- **Soldiers and props:** a record `"crc"` in stage `"from"`. The host wins: a stage that already has the CRC keeps its own, unless `"alias"` names the copy. The copy's CRC is then the alias's crc32 (`tools/assets.py crc NAME`).
- **Types:** composed types by name. A type's CRC is its name's crc32.
- **Using them:** put a soldier type's CRC (the record's, an alias's or a type's) in a placed soldier's kind (bpd 0x48), and a weapon's CRC in its gun fields (0x98, 0x9C, 0xA0). Both are ordinary overlay sets, which the editor's Inspector picks by name.

### Composed types: `content/levels/soldier-types.json`

One file for every stage, kept with the overlays.

```json
{ "format": "frontline-soldier-types", "version": 1,
  "types": [ { "name": "us82_ht01c_net", "base": "2_1:5EE2B74F",
               "face": "3_3:UHM3_3.dmf", "faceTexture": "3_3:HT01c",
               "headgear": "none", "headgearOffset": [0, 0.01, 0], "voice": "2_1", "note": "…" } ] }
```

- **`base`:** a soldier record (`<stage>:<CRC>`). It gives everything no part replaces: skeleton, hit boxes, helmet offset, and the voice stage unless `"voice"` names one.
- **Parts:** each is `<stage>:<name>`: `body` (.dmf), `uniform` (pack texture), `face` (.dmf), `faceTexture`, `headgear` (.msh, or `"none"`).
  - Each mesh binds with its own stage's pack.
  - A texture part comes from its stage's pack.
  - So a body from one stage can wear another stage's uniform, under a third stage's helmet.
- `tools/assets.py check` validates the file. So does the editor, as you edit.

### From code, and for tests

- `frontline::imports::AddImport(const NativeImport&)`: features (roles and ranks, loadouts) add imports in their level-start hook. That hook runs after `LevelStart` reads the overlay and before the contents table loads.
- `FRONTLINE_IMPORTS=<file>`: that file's `"imports"` block replaces every stage's (headless tests without touching content).
- `FRONTLINE_IMPORT_TRACE=1`: prints every import, allowed and borrowed file, built record, pack and bank, with its source.

## How it works

The game side is in `game/world/imports/`. The platform side reads the JSON (`platform/src/overlay.mm`) and hands it over through `sdk/frontline/overlay.h` (`NativeLevelImports`, `NativeSoldierTypes`).

### Layer 1: files (`DiscIndex.cpp`, `Imports.cpp`)

- **Disc index:** at the first import, each stage's `level.viv` directory is loaded (`FILE_loadbigheader`) by probing `data/<m>/<m>_<s>/level.viv`.
- **Reading an entry** from another archive goes through `FILESYS_opensync` and `readsync` into a 64-byte-aligned game-heap buffer.
- **The borrow set:** only names some import needs may come from another stage (`AllowFile`, at most 256). `TLT_LoadFileFromLevelBigFile` tries the host archive, then the original disc fallback, then `LoadBorrowed`. A stage without imports loads exactly as before.
- **Caching:** each borrowed file is read once and kept for the level, because `TLT_LoadFromRepository` dedupes and relocates by address. `TLT_CloseFile` leaves those buffers alone (`OwnsFile`). A stage's own copies (a donor's `.dmf` bound to the donor's pack) are cached by stage and name (`LoadFromStage`).
- **The repository:** its hash map reserves 256 more entries. `dwi::hash_map` never grows, and a full one loops forever.

### Layer 2: records (`Records.cpp`)

- **Donor contents:** each donor's `levelfile.lfc` is read once, checked to be that stage's, and relocated with `TLT_RelocateLevelContents`, split out of `TLT_LoadLevelContentsFile`.
- **The merged table:** `MergeRecords`, called in `TLT_Init` right after the stage's contents load, builds a new table. It holds the host's records, then the imported ones: soldiers and props copied from their donors, composed types built over their base (with their parts' strings written in), and player guns. The factories walk the table by type, so they pick imports up unchanged. The host's singletons (settings, sounds) stay first.
- **CRCs:** a player gun's CRC comes from `weapbul_hard.dat` (the type's entry).
- **A gun with an `alias`** (2026-12-23) is another gun than the one its record is from: the guns that aren't on the disc (`game/weapons/NewGuns.cpp`, [0014](../architecture/0014-new-models.md)). Its sounds and files are matched by its own type and alias, so a real one keeps the stage's. Overlays can't give a weapon one.
- **The borrow set** gets every file-like string field of a built record.
- **Per-record sources** (base, body, uniform, face, face texture, voice) are kept for the layers below: `PartsFor`, `ImportedFrom`, `VoiceStageFor`.
- **Slots:** the anim-object slot count grows by the number of imported player guns (`GameLoop.cpp`).

### Layer 3: texture packs per source

- **Loading:** `StagePack(m, s)` loads a donor's `.tpk` (its 0xD record's field 28) once, as its own `CTexturePack`. The host's own stage, or a pack name equal to the host's, means the host pack.
- **Soldiers:** `CAnimObjDef::m_pPack` binds each definition with its pack. `InitAnimObjectFromLevelContentsStruct` takes the body and face meshes from their stages through `LoadDefinitionMesh` (a private copy when the pack isn't the host's). It takes the body and face textures from the uniform's and face texture's packs.
- **Player guns:** `InitPlayerWeaponFromLevelContentsStruct` does the same. `BindImportedGun` rebinds the arm (parts textured `GI_256` or `Norm_256`) to the host's own arm texture, so a borrowed gun wears the stage's sleeve.

### Layer 4: sounds (`Sounds.cpp`, `game/ea/snd/saems.c`)

An event's begin finds its bank by the event link's resolution and makes a module instance keyed by the event's handle. Parameters, updates and ends reach the instance by link and handle.

- **Donor banks:** `LoadSoundBanks` (at the end of `LoadLevelSoundModules`) loads:
  - each weapon import's donor gun bank;
  - each imported soldier's voice bank. It's skipped when the file is the placeholder (under 16 KB).

  Each is loaded whole under a fresh bank id (0xF000 + n), so EA never resolves the host's events to it.
- **Resolution:** `SNDAEMS_NativeAddDonor` resolves every event link of that bank kind against the donor as well. Module order differs between stages, so this matches by module id and component hash.
- **Routing:** `SNDAEMS_NativeRoute(donor)`, called through `RouteNextSound`, makes the next begun event use the donor's resolution. Its handle stays routed (a 64-entry table) for its updates and end.
- **Global parameters and broadcasts** (the effects volume, for one) reach donor instances too (`AEMS_paramtodonors`, `AEMS_trigtodonors`). Without that, routed sounds were silent.
- **What's routed:**
  - gun fire and stop (`CWeapon::Fire`, events 1 and 9: `GunRoute` by weapon type and CRC);
  - reloads (`PlayReloadSound`, event 6: `ReloadRoute` by the owner's gun);
  - voice lines (`BIFunc_AEMSEvent`, event 8: `VoiceRoute` by the speaker's kind).
- **Limits:** SND's bank cap went from 8 to 16 (`Sound.cpp`). sndaems has 16 bank slots and up to 8 donors.

### Animations

Not merged. Every stage already has the player-gun clips (fact 6). Merging a donor's `.emt` would mean renumbering its file number in transitions' "from animation" keys and `ANIMTRAN_PLAY`, and room for a second stage's frames in the 8 MB animation pool. That waits until behaviour scripts are imported.

(Since 2026-12-26 single states can be borrowed: `game/anim/AnimBorrow.cpp` adds the states a stage lacks from another's file, with only their frames. Without their transitions, so it suits gestures, not whole behaviours. See [disguise-plan.md](disguise-plan.md).)

## The editor (F1, developer builds)

`docs/port/editor-status.md` ("Imports window") has the details:
- **The Imports window:** this stage's imports, with their options; browsing any stage's soldiers, enemy guns, player guns and props; and the soldier-types editor. Apply saves the overlay and the types file, then restarts the stage.
- **The Inspector's Soldier section:** a placed soldier's kind and three guns, by name. Picking a gun the stage lacks imports its model.
- **Where the lists come from:** read from the disc folder on the host (`platform/src/editor/editor_catalog.mm`), never the game's heap.

## Development tools

| | |
|---|---|
| `tools/assets.py catalog soldiers\|guns\|enemy-guns\|props\|banks [--stage S]` | what the disc holds, with readable names and where each is |
| `tools/assets.py where NAME\|TEXTURE\|CRC` | which stages have a file, pack texture or record |
| `tools/assets.py closure STAGE:CRC\|weapon:TYPE\|type:NAME --into S` | the files, textures and banks an import would pull in, and what the host lacks |
| `tools/assets.py crc NAME` | an alias's or type's CRC |
| `tools/assets.py check [--types FILE]` | the facts above, plus the soldier-types file |
| `tests/datacheck` | asserts facts 1, 2 and 4 on every run |
| `FRONTLINE_IMPORTS`, `FRONTLINE_IMPORT_TRACE` | above |

## Checking a change

- `ninja -C build/ninja`, then `build/ninja/tests/datacheck/frontline_datacheck orig/GMFE69/disc` and `tools/smoke.py` (boot and the 19 single-player stages). With no imports, nothing should change, and the trace prints nothing.
- Headless with a test block: `FRONTLINE_WARP=6_2:hard FRONTLINE_IMPORTS=<file> FRONTLINE_IMPORT_TRACE=1 frontline_headless <disc> 30 <dump folder>`. 6_2's start GIs (records 31–33) are the only soldiers alive from the first frame, which makes them the test bed for looks. Every soldier in 3_3 is spawned by a trigger.
- Sounds: `FRONTLINE_AUDIO_DUMP`, compared with a recording in the donor stage.

**Checked headless during I1–I7:**
- a borrowed enemy StG 44 in 6_2;
- 1_2's Kriegsmarine officer in 6_2, in 1_2's coat;
- composed types mixing three stages, and one bareheaded;
- a type with a missing body: logged, no crash;
- the player's Colt routed to another stage's gun bank;
- 2_3's first-person STG-44 in 6_2: it fires, reloads, and has the right sleeve;
- the editor's window and a save round trip.

**Checked by the user:** the 82nd Airborne swap in 3_3 (8 composed types on the 2_1 body with 3_3 heads, M1 Garand and Thompson from 2_1).

**Not checked:**
- a composed helmet flying off when shot;
- an enemy firing a borrowed gun, heard;
- a routed voice line, heard (voice banks load, but none fired headless);
- borrowed player guns picked up in play (rather than given).

## Possible follow-ups

- **Behaviour scripts and animations** (types 6 and 7, and the `.emt` merge above): needed for allies anywhere (GP14).
- **Tanks** (hier records, type 0x15): the record merge accepts them; the factory path isn't checked.
- **Borrowed guns' grip:** an enemy gun from another stage may need the original gun's hand and grip point. This belongs to roles and ranks; the framework only loads.
- **Voice lines:** a borrowed voice bank only helps where the host's voice events match the donor's. A stage's scripted dialogue (ScrBnk, event 7) isn't routed.

## Guns and animations (2026-12-22)

An import brings a gun's model, sounds and numbers, not the animations a soldier holds it with: those are the stage's own (`DATA/emt_<stage>.emt`). A Panzerschreck needs states 1902-1955 and 14092. 1_2, 2_2, 2_3, 3_3, 4_2, 4_3, 5_1 to 5_4 and 6_2 have them; 1_1, 1_3, 1_4, 2_1, 3_1, 3_2, 4_1 and 6_1 don't. There a soldier skips every launcher animation, each logged once ("animation state N isn't in this level's animations"). Pistols lack theirs on 2_2 and 6_1.
