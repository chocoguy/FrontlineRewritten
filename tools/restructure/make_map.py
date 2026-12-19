#!/usr/bin/env python3
"""Writes the restructure's file map (tools/restructure/map.tsv) and its review
summary (MAP.md) from the rules below. Phase R4 of the restructure plan:
review the map, edit the rules here, run this again; apply.py then moves the
files and rewrites the includes.

    python3 tools/restructure/make_map.py

Layout (headers sit next to their .cpp; includes are relative to game/ or sdk/):
    game/<folder>/       the game image's code, by area
    game/ea/, movie/, dwi/   EA's libraries, the movie player, EA's containers: folders only, names kept
    game/msl/            MSL rand.c and qsort.c; game/msl/include/ the MSL headers (found after the SDK's)
    sdk/                 what the platform and the game share: types.h, dolphin/ (the GameCube SDK the
                         platform implements), frontline/ (the hooks between them)
"""

import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DECOMP = ROOT / "game/decomp"

# game/decomp/src/game and include/game, by file name without extension: the
# new path under game/, without extension. Names follow the main class without
# its C (or the file's purpose), in PascalCase.
GAME = {
    # core: boot, the loop, memory, files, configuration, utilities
    "Moh2": "core/Main",
    "mainloop": "core/GameLoop",
    "system": "core/System",
    "gcSystem": "core/SystemInit",
    "MallocInit": "core/MallocInit",
    "memory": "core/Memory",
    "filesys": "core/FileSystem",
    "configfile": "core/ConfigFile",
    "CConfigSection": "core/ConfigSection",
    "gameconfig": "core/GameConfig",
    "real_bridge": "core/EASystemBridge",
    "destructor_queue": "core/DestructorQueue",
    "publisher": "core/Publisher",
    "LinkedList": "core/LinkedList",
    "debug_prof": "core/Profiler",
    "CProfileInitClass": "core/ProfileInit",
    "SProfileBin": "core/ProfileBin",
    "debug_picker": "core/DebugPicker",
    "gcscratchpad": "core/ScratchPad",
    "CSPRStack": "core/ScratchPadStack",
    "std": "core/Std",
    "endian": "core/Endian",
    "offsetptr": "core/OffsetPtr",
    "loadelf": "core/LoadElf",
    # math
    "vector": "math/Vector",
    "CVector4": "math/Vector4",
    "matrix": "math/Matrix",
    "matstack": "math/MatrixStack",
    "quaternion": "math/Quaternion",
    "plane": "math/Plane",
    "line": "math/Line",
    "trig": "math/Trig",
    "MathFun": "math/MathFun",
    "orient": "math/Orient",
    # script: the BS script machine and the objects scripts run on
    "bsmachin": "script/ScriptMachine",
    "bsfile": "script/ScriptFile",
    "bsevents": "script/ScriptEvents",
    "bsmessage": "script/ScriptMessages",
    "bsobject": "script/ScriptObject",
    "bsschedule": "script/ScriptSchedule",
    "bstimer": "script/ScriptTimer",
    "bsutil": "script/ScriptUtil",
    "bsbifunc": "script/BuiltIns",
    "bsbif": "script/BuiltInFunctions",
    "bstypes": "script/ScriptTypes",
    "BSGO_Basic": "script/ScriptGameObject",
    "BSGO_Dummy": "script/ScriptDummyObject",
    "objcreate": "script/ObjectCreation",
    # world: levels, scenes, objects placed in them
    "toilet": "world/LevelFile",
    "propdat": "world/PropertyData",
    "scene": "world/Scene",
    "compartment": "world/Compartment",
    "world_object": "world/WorldObject",
    "world_volume": "world/WorldVolume",
    "static_obj": "world/StaticObject",
    "staticobjfactory": "world/StaticObjectFactory",
    "StaticObjectTemplate": "world/StaticObjectTemplate",
    "hierobject": "world/HierObject",
    "attachobject": "world/AttachableObject",
    "animated_volume": "world/AnimatedVolume",
    "ISceneNode": "world/SceneNode",
    "IMovingSceneNode": "world/MovingSceneNode",
    "SLocalFrame": "world/LocalFrame",
    "dwi_CMemFactory": "world/MemFactory",
    "CFilenameTable": "world/FilenameTable",
    "proxtrig": "world/ProximityTrigger",
    "alarm": "world/Alarm",
    # collision
    "collision": "collision/Collision",
    "collisionvolume": "collision/CollisionVolume",
    "SClsnContact": "collision/CollisionContact",
    "clsn_table": "collision/CollisionTable",
    "cdb": "collision/CollisionDatabase",
    "cdbgeom": "collision/CDBGeometry",
    "cdbobject": "collision/CDBObject",
    "csg_volume": "collision/CSGVolume",
    "IVolume": "collision/Volume",
    "sphere": "collision/VolSphere",
    "box": "collision/VolBox",
    "capsule": "collision/VolCapsule",
    "fiber": "collision/VolFiber",
    "triangle": "collision/Triangle",
    "surfacetype": "collision/SurfaceType",
    "location_collision": "collision/LocationCollision",
    "CObjLocationCollisionMap_LocationInfo": "collision/LocationCollisionInfo",
    "volume_query_test": "collision/VolumeQueryTest",
    # anim
    "anim": "anim/AnimSetup",
    "animdb": "anim/AnimDatabase",
    "animfile": "anim/AnimFileList",
    "anim_callback": "anim/AnimCallbacks",
    "anim_obj": "anim/AnimObject",
    "CAnimObjDef": "anim/AnimObjectDef",
    "CAnimObject_CClsnInfo": "anim/AnimObjectCollisionInfo",
    "AnimObjFactory": "anim/AnimObjectFactory",
    "animated": "anim/Animated",
    "animchan": "anim/AnimChannel",
    "AnimChannel_t": "anim/AnimChannelTypes",
    "animemot": "anim/AnimEmotion",
    "animintf": "anim/AnimInterface",
    "animmorph": "anim/AnimMorph",
    "animmot": "anim/AnimMotion",
    "AnimMotWeightFrame_t": "anim/AnimMotionWeightFrame",
    "animseq": "anim/AnimSequence",
    "animskinned": "anim/AnimSkinned",
    "animst": "anim/AnimState",
    "animtran": "anim/AnimTransition",
    "animwgt": "anim/AnimWeight",
    "skeleton": "anim/Skeleton",
    "skelblend": "anim/SkeletonBlend",
    "jaw_controller": "anim/JawController",
    # render
    "dmesh": "render/DynamicMesh",
    "dmcluster": "render/DynamicMeshCluster",
    "dmgeom": "render/DynamicMeshGeometry",
    "dmmorph": "render/DynamicMeshMorph",
    "dmrender": "render/DynamicMeshRender",
    "staticmesh": "render/StaticMesh",
    "MSHMaterial": "render/MeshMaterial",
    "MSHNode": "render/MeshNode",
    "renderlist": "render/RenderList",
    "renderbin": "render/RenderBin",
    "CFinishPartBin": "render/FinishPartBin",
    "draw_context": "render/DrawContext",
    "texture": "render/Texture",
    "texpack": "render/TexturePack",
    "shape": "render/Shape",
    "light": "render/Light",
    "bpdlight": "render/LevelLight",
    "lightvolman": "render/LightVolumeManager",
    "shadow": "render/CharacterShadow",
    "decal": "render/Decal",
    "BulletDecal": "render/BulletDecal",
    "sprite": "render/Sprite",
    "skybox": "render/SkyBox",
    "CSkyBoxRenderBin": "render/SkyBoxRenderBin",
    "CSkyBox_SVertex": "render/SkyBoxVertex",
    "particlesystem": "render/ParticleSystem",
    "camera": "render/Camera",
    "viewport": "render/Viewport",
    "font": "render/Font",
    "Screen": "render/Screen",
    "gxstore": "render/GXStore",
    "color": "render/Color",
    "fader": "render/Fader",
    "CFadeIn": "render/FadeIn",
    "CFadeOut": "render/FadeOut",
    "CFog": "render/Fog",
    "CScreenFlash": "render/ScreenFlash",
    "motionblur": "render/MotionBlur",
    # ai: the original's AI
    "AIDoodad": "ai/AIDoodad",
    "AIFilter": "ai/AIFilter",
    "AIObject": "ai/AIObject",
    "AIPlayerDoodad": "ai/AIPlayerDoodad",
    "AIPlayerObject": "ai/AIPlayerObject",
    "AISoldierDoodad": "ai/AISoldierDoodad",
    "AISoldierObject": "ai/AISoldierObject",
    "AISplinePath": "ai/AISplinePath",
    "AIStatus": "ai/AIStatus",
    "AITankDoodad": "ai/AITankDoodad",
    "AITankObject": "ai/AITankObject",
    "Soldier_object": "ai/SoldierObject",
    "Tank_object": "ai/TankObject",
    "CoverPoint": "ai/CoverPoint",
    "ObstacleAvoidance": "ai/ObstacleAvoidance",
    "PathNode": "ai/PathNode",
    "PathNodeList": "ai/PathNodeList",
    "SearchNode": "ai/SearchNode",
    "SearchNodeList": "ai/SearchNodeList",
    "buddy": "ai/Buddy",
    "hearingvolume": "ai/HearingVolume",
    # player
    "player": "player/PlayerObject",
    "animplayer": "player/AnimatedPlayer",
    "input": "player/InputManager",
    "keymap": "player/KeyMap",
    "devicemgr": "player/DeviceManager",
    # weapons
    "weapon": "weapons/Weapon",
    "weaponfactory": "weapons/WeaponFactory",
    "player_weapon_object": "weapons/PlayerWeaponObject",
    "bullet": "weapons/Bullet",
    "bulletfactory": "weapons/BulletFactory",
    "projectilebullet": "weapons/ProjectileBullet",
    "thrownbullet": "weapons/ThrownBullet",
    "thrown_obj": "weapons/ThrownObject",
    "STracer": "weapons/Tracer",
    "explosion": "weapons/Explosion",
    "impact": "weapons/Impact",
    # audio
    "sound": "audio/Sound",
    "soundschedule": "audio/SoundSchedule",
    "SoundScheduleRegistrationRecord": "audio/SoundScheduleRecord",
    "soundtable": "audio/SoundTable",
    "path": "audio/MusicPath",
    "pathxSND": "audio/MusicStreams",
    "audioplayer": "movie/AudioPlayer",
    # ui: menus, HUD, messages
    "ShellMenu": "ui/ShellMenu",
    "Pause": "ui/Pause",
    "UserInterface": "ui/UserInterface",
    "popup": "ui/PopUpMessage",
    "pumhandler": "ui/UserMessages",
    "GameMessage": "ui/GameMessage",
    "MemoryCardGC": "ui/MemoryCard",
    "ConfigGC": "ui/ControllerConfig",
    "dvdStatus_base": "ui/DiscStatus",
    # ui/studio: EA's IStudio UI runtime ("iSiren") and the screens built with it
    "IStudio": "ui/studio/IStudio",
    "IStudioFuncs": "ui/studio/IStudioFuncs",
    "UIStudio": "ui/studio/UIStudio",
    "UISActionProcess": "ui/studio/UISActionProcess",
    "UISError": "ui/studio/UISError",
    "UISEvent": "ui/studio/UISEvent",
    "UISStack": "ui/studio/UISStack",
    "UISUtils": "ui/studio/UISUtils",
    "uistypes": "ui/studio/UISTypes",
    "uisswap": "ui/studio/UISSwap",
    "isexportdefs": "ui/studio/ExportDefs",
    "isShellGroup": "ui/studio/ShellGroup",
    "isShellLibrary": "ui/studio/ShellLibrary",
    "ispausegroup": "ui/studio/PauseGroup",
    "ispauselibrary": "ui/studio/PauseLibrary",
    "TibText": "ui/studio/TextControl",
    "TibPolygon": "ui/studio/PolygonControl",
}

# game/native/ (paths under it) and game/decomp/include/native/ (header names):
# Rewritten's own code, moved in with the original's.
NATIVE = {
    "entry.cpp": "entry/Entry.cpp",
    "exit_game.cpp": "entry/ExitGame.cpp",
    "script_patches.cpp": "script/ScriptPatches.cpp",
    "weapons.cpp": "weapons/RewrittenWeapons.cpp",
    "ironsights.cpp": "weapons/IronSights.cpp",
    "sight_math.h": "weapons/SightMath.h",
    "enemy_grenades.cpp": "weapons/EnemyGrenades.cpp",
    "grenade_indicator.cpp": "ui/GrenadeIndicator.cpp",
    "health.cpp": "player/RegenHealth.cpp",
    "hit_markers.cpp": "ui/HitMarkers.cpp",
    "hint_icons.cpp": "ui/HintIcons.cpp",
    "prompts.cpp": "ui/Prompts.cpp",
    "shape_file.h": "render/MakeShapeFile.h",
    "corpses.cpp": "world/Corpses.cpp",
    "editor_view.cpp": "editor/EditorView.cpp",
    "level_overlay.cpp": "editor/LevelOverlay.cpp",
    "render/blob_shadows.cpp": "render/BlobShadows.cpp",
    "render/flash_lights.cpp": "render/FlashLights.cpp",
    "render/scene_lights.cpp": "render/SceneLights.cpp",
    "mods/mods.cpp": "mods/Mods.cpp",
    "mods/mods_internal.h": "mods/ModsInternal.h",
    "mods/enemy_fists.cpp": "mods/EnemyFists.cpp",
    "mods/enemy_knives.cpp": "mods/EnemyKnives.cpp",
    "mods/flying.cpp": "mods/Flying.cpp",
    # Rewritten's AI, a layer over the original's
    "ai/ai_internal.h": "ai/enhanced/AIInternal.h",
    "ai/ai_math.h": "ai/enhanced/AIMath.h",
    "ai/aim.cpp": "ai/enhanced/Aim.cpp",
    "ai/cover.cpp": "ai/enhanced/Cover.cpp",
    "ai/director.cpp": "ai/enhanced/Director.cpp",
    "ai/drops.cpp": "ai/enhanced/Drops.cpp",
    "ai/grenades.cpp": "ai/enhanced/Grenades.cpp",
    "ai/navgraph.cpp": "ai/enhanced/NavGraph.cpp",
    "ai/script_bias.cpp": "ai/enhanced/ScriptBias.cpp",
    "ai/sightcache.cpp": "ai/enhanced/SightCache.cpp",
    "ai/squad.cpp": "ai/enhanced/Squad.cpp",
    "ai/state.cpp": "ai/enhanced/State.cpp",
    "ai/tactics.cpp": "ai/enhanced/Tactics.cpp",
    "ai/threat.cpp": "ai/enhanced/Threat.cpp",
}

# game/decomp/include/native/*.h: the hooks the game alone implements and calls
# go beside their code; those the platform implements or calls too go to
# sdk/frontline/ (the platform includes them).
NATIVE_HEADERS = {
    "ai.h": "game/ai/enhanced/EnhancedAI.h",
    "corpses.h": "game/world/Corpses.h",
    "enemy_grenades.h": "game/weapons/EnemyGrenades.h",
    "health.h": "game/player/RegenHealth.h",
    "hit_markers.h": "game/ui/HitMarkers.h",
    "ironsights.h": "game/weapons/IronSights.h",
    "lighting.h": "game/render/Lighting.h",
    "shadows.h": "game/render/BlobShadows.h",
    "weapons.h": "game/weapons/RewrittenWeapons.h",
    "address.h": "sdk/frontline/address.h",
    "editor.h": "sdk/frontline/editor.h",
    "hooks.h": "sdk/frontline/hooks.h",
    "limits.h": "sdk/frontline/limits.h",
    "mods.h": "sdk/frontline/mods.h",
    "overlay.h": "sdk/frontline/overlay.h",
    "ptr32.h": "sdk/frontline/ptr32.h",
    "render.h": "sdk/frontline/render.h",
    "swap.h": "sdk/frontline/swap.h",
}

# Headers at the root of game/decomp/include.
ROOT_HEADERS = {
    "types.h": "sdk/types.h",
    "game_types.h": "game/core/GameTypes.h",
}
MSL_HEADERS = {"ctype.h", "math.h", "stdarg.h", "stdio.h", "stdlib.h", "string.h"}


def rel(p: Path) -> str:
    return str(p.relative_to(ROOT))


def build() -> list:
    rows = []  # (old, new, kind)

    def add(old: Path, new: str, kind: str):
        rows.append((rel(old), new, kind))

    for d, kind in ((DECOMP / "src/game", "source"), (DECOMP / "include/game", "header")):
        for f in sorted(d.iterdir()):
            stem, ext = os.path.splitext(f.name)
            if stem not in GAME:
                sys.exit(f"make_map.py: no rule for game file {f.name}")
            add(f, f"game/{GAME[stem]}{ext}", kind)
    for f in sorted((ROOT / "game/native").rglob("*")):
        if f.is_file():
            key = str(f.relative_to(ROOT / "game/native"))
            if key not in NATIVE:
                sys.exit(f"make_map.py: no rule for {rel(f)}")
            add(f, f"game/{NATIVE[key]}", "rewritten")
    for f in sorted((DECOMP / "include/native").iterdir()):
        if f.name not in NATIVE_HEADERS:
            sys.exit(f"make_map.py: no rule for {rel(f)}")
        add(f, NATIVE_HEADERS[f.name], "rewritten" if NATIVE_HEADERS[f.name].startswith("game/") else "sdk")
    # EA's libraries, the movie player and EA's containers: folders only.
    for lib in ("ea/sys", "ea/snd", "movie"):
        for side, kind in (("src", "library"), ("include", "library")):
            for f in sorted((DECOMP / side / lib).iterdir()):
                add(f, f"game/{lib}/{f.name}", kind)
    for f in sorted((DECOMP / "include/ea").iterdir()):
        if f.is_file():  # real.h: EA's REAL system library
            add(f, f"game/ea/{f.name}", "library")
    for f in sorted((DECOMP / "include/dwi").iterdir()):
        add(f, f"game/dwi/{f.name}", "library")
    for f in sorted((DECOMP / "src/MSL_C.PPCEABI.bare.H").iterdir()):
        add(f, f"game/msl/{f.name}", "library")
    for f in sorted((DECOMP / "include/dolphin").rglob("*")):
        if f.is_file():
            add(f, f"sdk/dolphin/{f.relative_to(DECOMP / 'include/dolphin')}", "sdk")
    for f in sorted((DECOMP / "include").iterdir()):
        if f.is_file():
            if f.name in ROOT_HEADERS:
                add(f, ROOT_HEADERS[f.name], "sdk" if ROOT_HEADERS[f.name].startswith("sdk/") else "header")
            elif f.name in MSL_HEADERS:
                add(f, f"game/msl/include/{f.name}", "library")
            else:
                sys.exit(f"make_map.py: no rule for {rel(f)}")
    # Everything under game/decomp and game/native, once.
    listed = {r[0] for r in rows}
    for base in (DECOMP, ROOT / "game/native"):
        for f in base.rglob("*"):
            if f.is_file() and rel(f) not in listed and f.name != "Sources.cmake":
                sys.exit(f"make_map.py: {rel(f)} isn't in the map")
    news = [r[1] for r in rows]
    dupes = {n for n in news if news.count(n) > 1}
    if dupes:
        sys.exit(f"make_map.py: two files map to {sorted(dupes)}")
    return rows


def write(rows: list) -> None:
    out = ROOT / "tools/restructure"
    lines = ["# old path\tnew path\tkind (source, header, rewritten, library, sdk). Made by make_map.py.\n"]
    lines += [f"{o}\t{n}\t{k}\n" for o, n, k in rows]
    (out / "map.tsv").write_text("".join(lines))

    renamed = [(o, n) for o, n, k in rows if Path(o).name != Path(n).name]
    by_folder = {}
    for o, n, k in rows:
        by_folder.setdefault(str(Path(n).parent), []).append((o, n, k))
    md = ["# Restructure file map (R4) — for review\n",
          f"{len(rows)} files: {len(renamed)} renamed, the rest moved with their names. "
          "Made by `tools/restructure/make_map.py` (edit its tables, run it again); "
          "the full list is `map.tsv`.\n",
          "Headers move next to their source. Includes become relative to `game/` or `sdk/` "
          "(`#include \"game/dmesh.h\"` becomes `#include \"render/DynamicMesh.h\"`; "
          "`#include \"native/hooks.h\"` becomes `#include \"frontline/hooks.h\"`). "
          "Folders under `game/ea`, `game/movie`, `game/dwi`, `game/msl` and `sdk/dolphin` keep "
          "their file names, so their includes don't change.\n"]
    order = ["game/core", "game/math", "game/script", "game/world", "game/collision", "game/anim",
             "game/render", "game/ai", "game/ai/enhanced", "game/player", "game/weapons", "game/audio",
             "game/ui", "game/ui/studio", "game/editor", "game/mods", "game/entry"]
    folders = order + sorted(f for f in by_folder if f not in order)
    for folder in folders:
        items = by_folder.get(folder)
        if not items:
            continue
        stems = {}
        for o, n, k in items:
            stems.setdefault(Path(n).stem, []).append((o, n, k))
        same = all(Path(o).name == Path(n).name for o, n, k in items)
        count = f"{len(items)} file{'' if len(items) == 1 else 's'}"
        md.append(f"\n## `{folder}/` ({count}{', names kept' if same else ''})\n")
        if same:
            md.append(", ".join(sorted(f"`{Path(n).name}`" for o, n, k in items)) + "\n")
            continue
        md.append("| New | From |\n|---|---|\n")
        for stem in sorted(stems, key=str.lower):
            group = stems[stem]
            new = ", ".join(sorted(Path(n).name for o, n, k in group))
            old = ", ".join(sorted(o.replace("game/decomp/", "").replace("game/native/", "native: ")
                                   for o, n, k in group))
            md.append(f"| `{new}` | {old} |\n")
    (out / "MAP.md").write_text("".join(md))
    print(f"{len(rows)} files, {len(renamed)} renamed -> tools/restructure/map.tsv, MAP.md")


if __name__ == "__main__":
    write(build())
