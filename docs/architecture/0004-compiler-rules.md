# 0004: Compiler, types and code conventions

**Status:** accepted (Phase 0, 2026-10-21); rewritten for the restructure (2026-12-19) · **Covers:** ROADMAP gotchas 2 and 7, and how the game code is laid out and edited

Until the restructure, the game code lived in the decomp submodule and every edit had to leave its GameCube build byte-for-byte the same (`FRONTLINE_NATIVE` blocks, hooks, `regress.py`). That rule is gone: the code is this repo's own, and there's one build, the native one.

## Where the code lives

- **`game/`**: the game image (`FrontlineGame.so`), by area: `core/`, `math/`, `script/`, `world/`, `collision/`, `anim/`, `render/`, `ai/` (with Rewritten's layer in `ai/enhanced/`), `player/`, `weapons/`, `audio/`, `ui/` (`ui/studio/` for EA's IStudio runtime), `editor/`, `mods/`, `entry/`. EA's libraries (`ea/sys`, `ea/snd`), the movie player (`movie/`), EA's containers (`dwi/`) and MSL's `rand.c`/`qsort.c` (`msl/`) keep their original file names.
- **`sdk/`**: what the game and the platform share: `types.h`, the GameCube SDK headers the platform implements (`dolphin/`), and the hooks between them (`frontline/`: `hooks.h`, `overlay.h`, `editor.h`, `mods.h`, `render.h`, `limits.h`, `address.h`, `ptr32.h`, `swap.h`).
- **Headers sit beside their source.** Includes are relative to `game/` or `sdk/`: `#include "render/DynamicMesh.h"`, `#include "frontline/hooks.h"`, `#include "dolphin/gx.h"`.
- **File names** follow the main class without its `C` (or the file's purpose), in PascalCase. Class and function names are still the decomp's.
- **New sources** go in `game/Sources.cmake`, under their folder.

## Editing the game code

- Change the code directly. A hook in `sdk/frontline/` is only for something the platform provides or calls; game-only code is ordinary code in its area.
- **Changes meant to leave the program alone** (moves, renames, dead-code removal) are checked with `tools/codecheck.py`: snapshot before, snapshot after, compare. Every function should come out the same.
- **Everything else** is checked with `tools/smoke.py` (the boot and every stage of missions 1–6, headless) and, for behavior, by playing.
- The Mac is where changes are tried; the iPhone, iPad and Apple TV apps are compiled when what they share changes. See [docs/development.md](../development.md).

## Integer types

`u32`/`s32` are `uint32_t`/`int32_t` (`sdk/types.h`): CodeWarrior's `unsigned long`/`long` are 64 bits on Apple arm64. A `%ld`/`%lu` given a `u32` is fixed where it turns up. Callbacks passed to SDK functions take `u32`/`s32`, never `unsigned long`/`long`.

## Compiler flags (game code)

| Flag | Why |
|---|---|
| `-fno-strict-aliasing` | The code type-puns all the time (`*(u32*)&float`, the `RELOCATE` macro). |
| `-fwrapv` | Signed overflow wraps, as on CodeWarrior. |
| `-ffp-contract=off` | No fused multiply-adds, matching the EA libraries' `-fp_contract off`; the simulation shouldn't depend on what the optimizer fuses (gotcha 9). |
| `-fsigned-char` | CodeWarrior's `char` is signed. It already is on Apple arm64; the flag states it. |
| `-fno-sized-deallocation` | The game replaces only the unsized `operator delete`. |
| C11 / gnu++14 | What the old code compiles as. Newer C++ is a later phase of the restructure plan. |

**Warnings.** The game builds with `-Wno-everything`, plus these as errors because they're always 64-bit or ABI bugs: `int-to-pointer-cast`, `pointer-to-int-cast`, `int-conversion`, `incompatible-pointer-types`, `implicit-function-declaration`, `return-type`.

## How the build finds headers

`game/`, `sdk/` and `game/msl/include` are added with `-idirafter`, so Apple's headers win and MSL's minimal C library headers (`string.h`, `math.h`, …) are only a fallback. The platform gets the same roots (it reads some game headers, for the meshes, level data and the data check). Where the game relies on a CodeWarrior C library function Apple doesn't have (`stricmp`, `__sys_alloc`, …), the platform provides it.

**MSL compatibility.** `platform/include/msl_compat.h` is force-included. It declares `stricmp`, maps MSL's `_FILE`, and renames EA's `random()` to `EA_random` (it clashes with libc's). CodeWarrior's own `rand()` and `qsort()` are compiled from `game/msl/` and renamed `MSL_rand`, `MSL_srand` and `MSL_qsort`: the game's random sequences and its sort orders (a heap sort, so equal keys land in their own order) depend on them. Math functions come from Apple's libm.

## Known differences from CodeWarrior

- **Class layout.** CodeWarrior places the vtable pointer differently. That only matters for structs laid over file data, which must not have virtual functions.
- **Bitfield order.** CodeWarrior on PowerPC fills bitfields from the most significant bit, clang on arm64 from the least: structs laid over file data declare theirs in reverse (`game/render/Shape.h`).
- **Shifts by 32 or more.** PowerPC gives 0; ARM wraps the count (`TOP_BITS` in `sdk/types.h`).
- **Static constructor order** follows link order.
- **Enums** are int-sized on both.
- **Missing return values.** CodeWarrior let `int` functions return nothing; the game never uses those values. They `return 0` now (the `RETURN_NOTHING` macro was replaced by that in R3).
