# Port docs: plans and status logs

These are the feature plans and dated status logs from the port's phases (Phase 1 to 4, the editor, the installer, the Rewritten features). Most were written before the restructure of 2026-12-19, and they're kept as the record of what was done and why.

What changed since, which these logs still describe the old way:
- **The code moved.** The decomp submodule (`FrontlineDecompiled/`) and `game/native/` are gone; the code is in `game/<area>/` and `sdk/` (see [0004](../architecture/0004-compiler-rules.md)). File paths in these docs were updated to the new names (`tools/restructure/fix_paths.py`); header names in the old include style (`game/dmesh.h`, `native/hooks.h`) became the new ones (`render/DynamicMesh.h`, `frontline/hooks.h`).
- **Classic mode is gone.** "Rewritten only", "0 in Classic" and Classic comparisons are history. Iron sights, regenerating health, the squad AI, the Rewritten weapons, the color palette and the Modern renderer are always on (the gameplay ones in single player); their settings and `FRONTLINE_*` switches were removed.
- **GX is gone (E2, 2026-12-22).** "The GX layer", `gx_*.mm`, `native/mesh` and `FRONTLINE_GX_*` in older logs are now the renderer in `platform/src/render/` ([renderer-plan.md](renderer-plan.md)).
- **The high frame rate is gone** (`FRONTLINE_HFR*`, `gx_record`, `frame_motion`). Headless's `FRONTLINE_HFR_RATE` is now `FRONTLINE_DISPLAY_RATE`.
- **Enemy grenades (GP13) are parked:** built, then switched off in `NativeEnemyGrenades()`.
- **There's no GameCube build.** "`regress.py`: 0 dropped", `FRONTLINE_NATIVE` blocks and "shared-source edits" describe the old workflow; checks now use `tools/codecheck.py` and `tools/smoke.py` ([development.md](../development.md)).
- **Builds were macOS only** from 2026-12-19 to 2026-12-30. The iPhone, iPad and Apple TV apps are back: [devices-plan.md](devices-plan.md).
