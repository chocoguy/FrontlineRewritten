# Checks the save files (platform/src/save.mm) without the game, in a
# temporary folder:
#   cmake --build --preset ninja --target frontline_savetest
#   build/ninja/tests/savetest/frontline_savetest
add_executable(frontline_savetest EXCLUDE_FROM_ALL main.cpp)
target_link_libraries(frontline_savetest PRIVATE frontline_platform)
