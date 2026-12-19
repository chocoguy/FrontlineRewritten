# Checks the geometry of Rewritten's enemy AI (game/ai/enhanced/AIMath.h)
# without the game:
#   cmake --build --preset ninja --target frontline_aitest
#   build/ninja/tests/aitest/frontline_aitest
add_executable(frontline_aitest EXCLUDE_FROM_ALL main.cpp)
target_include_directories(frontline_aitest PRIVATE "${PROJECT_SOURCE_DIR}/game")
set_target_properties(frontline_aitest PROPERTIES CXX_STANDARD 14)
