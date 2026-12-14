# The decomp's game code (Game, Movie, EA System and EA Sound libraries),
# compiled with clang for arm64, plus this repo's own game-side code
# (game/native/), as the game image FrontlineGame.so.

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(_decomp "${FRONTLINE_DECOMP_DIR}")
set(_sources_cmake "${CMAKE_CURRENT_BINARY_DIR}/GameSources.cmake")

execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/gen_sources.py"
            "${_decomp}" "${_sources_cmake}"
    COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_decomp}/configure.py" "${PROJECT_SOURCE_DIR}/tools/gen_sources.py")
include("${_sources_cmake}")

list(TRANSFORM FRONTLINE_GAME_SOURCES PREPEND "${_decomp}/")
list(TRANSFORM FRONTLINE_GAME_CXX_C_SOURCES PREPEND "${_decomp}/")
set_source_files_properties(${FRONTLINE_GAME_CXX_C_SOURCES} PROPERTIES LANGUAGE CXX)

# A few units include data extracted from the user's DOL (the memory card icon
# and the built-in font): by the GameCube build, or by tools/tvos/port prepare,
# which passes its own folder.
set(FRONTLINE_EXTRACTED_DIR "${_decomp}/build/GMFE69/include"
    CACHE PATH "Headers extracted from the game's DOL (dtk dol split's include/)")
set(_extracted "${FRONTLINE_EXTRACTED_DIR}")
if(NOT EXISTS "${_extracted}/game/Moh2_InternalFont.inc")
    message(WARNING
        "${_extracted} is missing. Run tools/tvos/port prepare, or build the GameCube "
        "reference (see FrontlineDecompiled/README.md); Moh2.cpp and MemoryCardGC.cpp need it.")
endif()

# The game is an image of its own (a Mach-O bundle the platform loads at
# start, frontline::LoadGame), so its static data can be put back as it was
# at startup and the game rebooted in place between levels (platform/src/os/
# reboot.cpp). It calls into the platform layer in the executable, found when
# it loads.
add_library(frontline_game MODULE ${FRONTLINE_GAME_SOURCES})
set_target_properties(frontline_game PROPERTIES
    OUTPUT_NAME FrontlineGame
    PREFIX ""
    SUFFIX ".so"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/game")
if(FRONTLINE_UIKIT)
    # The app signs it with its own identity when it embeds it.
    set_target_properties(frontline_game PROPERTIES XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED NO)
endif()

# Native-only game code of this repo's own (game/native/), built like the
# decomp's: the hooks it implements are declared in the shared headers.
target_sources(frontline_game PRIVATE
    # What the platform calls in the game image (native/entry.h)
    native/entry.cpp
    # Exit Game on the main menu (native/hooks.h, NativeExitGameOffered)
    native/exit_game.cpp
    native/hint_icons.cpp
    native/prompts.cpp
    # Rewritten's changes to the level scripts (game/bsfile.h)
    native/script_patches.cpp
    # Rewritten's player guns (native/weapons.h)
    native/weapons.cpp
    # Rewritten's iron sights (native/ironsights.h)
    native/ironsights.cpp
    # Rewritten's enhanced enemy AI (native/ai.h)
    native/ai/aim.cpp
    native/ai/cover.cpp
    native/ai/director.cpp
    native/ai/drops.cpp
    native/ai/grenades.cpp
    native/ai/navgraph.cpp
    native/ai/script_bias.cpp
    native/ai/sightcache.cpp
    native/ai/squad.cpp
    native/ai/tactics.cpp
    native/ai/threat.cpp
    native/ai/state.cpp
    # Rewritten's regenerating health (native/health.h)
    native/health.cpp
    # Rewritten's hit markers, with the compass hidden (native/hit_markers.h)
    native/hit_markers.cpp
    # Rewritten's enemy grenades (native/enemy_grenades.h)
    native/enemy_grenades.cpp
    native/grenade_indicator.cpp
    # Rewritten keeps the bodies of the dead (native/corpses.h)
    native/corpses.cpp
    # The level editor's view of the game (native/editor.h; developer only)
    native/editor_view.cpp
    # Rewritten's level overlays, applied as a stage loads (native/overlay.h)
    native/level_overlay.cpp
    # Rewritten's mods (native/mods.h)
    native/mods/mods.cpp
    native/mods/enemy_fists.cpp
    native/mods/enemy_knives.cpp
    native/mods/flying.cpp
    # The Modern renderer's corrected lighting (native/lighting.h)
    native/render/scene_lights.cpp
    native/render/flash_lights.cpp
    # Rewritten's blob shadows (native/shadows.h)
    native/render/blob_shadows.cpp)

set_target_properties(frontline_game PROPERTIES
    C_STANDARD 11
    C_EXTENSIONS ON
    CXX_STANDARD 14
    CXX_EXTENSIONS ON
    # Keep the Xcode project browsable by the decomp's own folder layout.
    XCODE_GENERATE_SCHEME ON)

target_compile_definitions(frontline_game PRIVATE
    FRONTLINE_NATIVE=1
    BUILD_VERSION=0
    VERSION_GMFE69)

# The game's MSL headers (string.h, math.h, ...) live at the root of the
# decomp's include/ folder. -idirafter puts that folder after the SDK, so the
# real C library wins and the game's own headers (game/, ea/, dolphin/, ...)
# are still found. The paths are quoted: the installer builds under
# "Application Support/Frontline Rewritten Installer", and SHELL: splits at spaces.
target_compile_options(frontline_game PRIVATE
    "SHELL:-include \"${PROJECT_SOURCE_DIR}/platform/include/msl_compat.h\""
    "SHELL:-idirafter \"${_decomp}/include\""
    "SHELL:-idirafter \"${_extracted}\""
    # See docs/architecture/0004-compiler-rules.md.
    -fno-strict-aliasing
    -fwrapv
    -ffp-contract=off
    -fsigned-char
    # The game replaces operator new/delete (game/memory.cpp) but not the sized
    # delete, so every delete must go through the unsized one.
    -fno-sized-deallocation
    -ferror-limit=0
    # Old code: silence warnings, except ones that are always 64-bit bugs.
    # (-w would silence those too, even when promoted to errors.)
    -Wno-everything
    -Werror=int-to-pointer-cast
    -Werror=pointer-to-int-cast
    -Werror=int-conversion
    -Werror=incompatible-pointer-types
    -Werror=implicit-function-declaration
    -Werror=return-type)

source_group(TREE "${_decomp}/src" PREFIX "src" FILES ${FRONTLINE_GAME_SOURCES})

# The game replaces the global operator new/delete (game/memory.cpp). Keep
# those inside the game image: exported, dyld would hand them to every
# framework in the process too. The platform layer and the app keep the
# system allocator.
target_link_options(frontline_game PRIVATE
    "LINKER:-unexported_symbol,__Znwm"
    "LINKER:-unexported_symbol,__Znam"
    "LINKER:-unexported_symbol,__ZnamPc"
    "LINKER:-unexported_symbol,__ZdlPv"
    "LINKER:-unexported_symbol,__ZdaPv"
    # The platform layer's functions are the executable's (frontline_game_host).
    "LINKER:-undefined,dynamic_lookup")

# The game's main() runs on a game thread (frontline::StartGame), so the
# executable's own main can be the app's.
set_source_files_properties("${_decomp}/src/game/Moh2.cpp" PROPERTIES COMPILE_DEFINITIONS "main=FrontlineGameMain")

# The Squad AI's sight cache is built when a stage is first visited, with
# millions of line tests (native/ai/sightcache.cpp, CCDBObject::LineBlocked
# in cdbobject.cpp): those two files are optimized in debug builds too
# (1_3 builds in 11.6 s unoptimized, 4.3 s so). Every configuration, since
# the Xcode generator takes no per-configuration options on one file.
set_source_files_properties(native/ai/sightcache.cpp "${_decomp}/src/game/cdbobject.cpp"
    PROPERTIES COMPILE_OPTIONS "-O2")

# What an executable that runs the game links: the whole platform layer
# (the game image calls functions the executable itself never does) with its
# symbols exported for the game image to find, and the game image built
# alongside. FRONTLINE_GAME_IMAGE is where the build put it.
add_library(frontline_game_host INTERFACE)
target_link_libraries(frontline_game_host INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,frontline_platform>")
target_link_options(frontline_game_host INTERFACE "LINKER:-export_dynamic")
target_compile_definitions(frontline_game_host INTERFACE "FRONTLINE_GAME_IMAGE=\"$<TARGET_FILE:frontline_game>\"")

