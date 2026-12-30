# Checks the native loaders of GameCube-only data against the user's disc:
#   cmake --build --preset ninja --target frontline_datacheck
#   build/ninja/tests/datacheck/frontline_datacheck orig/GMFE69/disc
add_executable(frontline_datacheck EXCLUDE_FROM_ALL main.cpp aems.cpp bpd.cpp compartments.cpp font.cpp imports.cpp letters.cpp lfc.cpp messages.cpp mpf.cpp scr.cpp
    # The font compiled into the game (FONTstandfile).
    ${PROJECT_SOURCE_DIR}/game/ea/sys/fontstdf.cpp
    # Measuring with the disc's fonts, for how our letters fit in their place.
    ${PROJECT_SOURCE_DIR}/game/ea/sys/fontchar.cpp
    ${PROJECT_SOURCE_DIR}/game/ea/sys/fontdraw.cpp
    ${PROJECT_SOURCE_DIR}/game/ea/sys/fontdriver.cpp
    ${PROJECT_SOURCE_DIR}/game/ea/sys/fontkern.cpp
    ${PROJECT_SOURCE_DIR}/game/ea/sys/fontnull.cpp)
target_link_libraries(frontline_datacheck PRIVATE frontline_platform)
# (the .viv reader)
target_include_directories(frontline_datacheck PRIVATE "${PROJECT_SOURCE_DIR}/platform/src/archive")
# Same environment as the game code, since it includes game headers.
target_compile_options(frontline_datacheck PRIVATE
    -fno-strict-aliasing -fsigned-char
    "SHELL:-include \"${PROJECT_SOURCE_DIR}/platform/include/msl_compat.h\"")
