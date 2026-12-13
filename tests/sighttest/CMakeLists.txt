# Checks the geometry of Rewritten's iron sights (game/native/sight_math.h)
# without the game:
#   cmake --build --preset ninja --target frontline_sighttest
#   build/ninja/tests/sighttest/frontline_sighttest
add_executable(frontline_sighttest EXCLUDE_FROM_ALL main.cpp)
target_include_directories(frontline_sighttest PRIVATE "${PROJECT_SOURCE_DIR}/game/native")
set_target_properties(frontline_sighttest PROPERTIES CXX_STANDARD 14)
