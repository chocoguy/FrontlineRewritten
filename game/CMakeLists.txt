# The game image, FrontlineGame.so: the game's code in game/ (by area:
# core/, render/, ai/, ...; EA's libraries in ea/, the movie player in movie/),
# compiled with clang for arm64. sdk/ holds what it shares with the platform.

include("${CMAKE_CURRENT_SOURCE_DIR}/Sources.cmake")

list(TRANSFORM FRONTLINE_GAME_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
list(TRANSFORM FRONTLINE_GAME_CXX_C_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
set_source_files_properties(${FRONTLINE_GAME_CXX_C_SOURCES} PROPERTIES LANGUAGE CXX)

# Main.cpp includes data extracted from the user's DOL (the built-in font): by tools/extract_dol.py into build/extracted, or by
# tools/tvos/port prepare, which passes its own folder.
if(FRONTLINE_EXTRACTED_DIR MATCHES "FrontlineDecompiled")
    # A cache from before the decomp moved in: it pointed at the GameCube build.
    unset(FRONTLINE_EXTRACTED_DIR CACHE)
endif()
set(FRONTLINE_EXTRACTED_DIR "${PROJECT_SOURCE_DIR}/build/extracted"
    CACHE PATH "Headers extracted from the game's DOL (tools/extract_dol.py)")
set(_extracted "${FRONTLINE_EXTRACTED_DIR}")
if(NOT EXISTS "${_extracted}/game/Moh2_InternalFont.inc")
    message(WARNING
        "${_extracted} is missing. Run python3 tools/extract_dol.py (or tools/tvos/port prepare); "
        "Main.cpp needs it.")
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

set_target_properties(frontline_game PROPERTIES
    C_STANDARD 11
    C_EXTENSIONS ON
    CXX_STANDARD 14
    CXX_EXTENSIONS ON
    # Keep the Xcode project browsable by the game's folders.
    XCODE_GENERATE_SCHEME ON)

# Includes are relative to game/ or sdk/. The game's own C library headers
# (MSL's string.h, math.h, ...) are in msl/include/. -idirafter puts all of
# them after the SDK's, so the real C library wins. The paths are quoted: the
# installer builds under "Application Support/Frontline Rewritten Installer",
# and SHELL: splits at spaces.
target_compile_options(frontline_game PRIVATE
    "SHELL:-include \"${PROJECT_SOURCE_DIR}/platform/include/msl_compat.h\""
    "SHELL:-idirafter \"${CMAKE_CURRENT_SOURCE_DIR}\""
    "SHELL:-idirafter \"${PROJECT_SOURCE_DIR}/sdk\""
    "SHELL:-idirafter \"${CMAKE_CURRENT_SOURCE_DIR}/msl/include\""
    "SHELL:-idirafter \"${_extracted}\""
    # See docs/architecture/0004-compiler-rules.md.
    -fno-strict-aliasing
    -fwrapv
    -ffp-contract=off
    -fsigned-char
    # The game replaces operator new/delete (core/Memory.cpp) but not the sized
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

source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${FRONTLINE_GAME_SOURCES})

# The game replaces the global operator new/delete (core/Memory.cpp). Keep
# those inside the game image: exported, dyld would hand them to every
# framework in the process too. The platform layer and the app keep the
# system allocator.
target_link_options(frontline_game PRIVATE
    "LINKER:-unexported_symbol,__Znwm"
    "LINKER:-unexported_symbol,__Znam"
    "LINKER:-unexported_symbol,__ZnamPc"
    "LINKER:-unexported_symbol,__ZdlPv"
    "LINKER:-unexported_symbol,__ZdaPv"
    # And the C++ library's templates: dyld would merge those that both images
    # have into the platform's, whose memory is the system's. A list the game
    # grew there wouldn't be in its own memory, which a quick save copies
    # (platform/src/os/rewind.cpp).
    "LINKER:-unexported_symbol,__ZNSt3__1*"
    "LINKER:-unexported_symbol,__ZNKSt3__1*"
    # The platform layer's functions are the executable's (frontline_game_host).
    "LINKER:-undefined,dynamic_lookup")

# The game's main() runs on a game thread (frontline::StartGame), so the
# executable's own main can be the app's.
set_source_files_properties(core/Main.cpp PROPERTIES COMPILE_DEFINITIONS "main=FrontlineGameMain")

# The Squad AI's sight cache is built when a stage is first visited, with
# millions of line tests (ai/enhanced/SightCache.cpp, CCDBObject::LineBlocked
# in cdbobject.cpp): those two files are optimized in debug builds too
# (1_3 builds in 11.6 s unoptimized, 4.3 s so). Every configuration, since
# the Xcode generator takes no per-configuration options on one file.
set_source_files_properties(ai/enhanced/SightCache.cpp collision/CDBObject.cpp
    PROPERTIES COMPILE_OPTIONS "-O2")

# What an executable that runs the game links: the whole platform layer
# (the game image calls functions the executable itself never does) with its
# symbols exported for the game image to find, and the game image built
# alongside. FRONTLINE_GAME_IMAGE is where the build put it.
add_library(frontline_game_host INTERFACE)
target_link_libraries(frontline_game_host INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,frontline_platform>")
target_link_options(frontline_game_host INTERFACE "LINKER:-export_dynamic")
target_compile_definitions(frontline_game_host INTERFACE "FRONTLINE_GAME_IMAGE=\"$<TARGET_FILE:frontline_game>\"")

