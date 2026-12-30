# Checks the native mixer (platform/src/sound/) without the game:
#   cmake --build --preset ninja --target frontline_mixertest
#   build/ninja/tests/mixertest/frontline_mixertest
# frontline_mixertest_tsan is the same under the Thread Sanitizer, for the
# queues between the game's thread and the one that mixes.
set(_sources main.cpp engine.cpp
    "${PROJECT_SOURCE_DIR}/platform/src/sound/crunch.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/decode.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/engine.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/limiter.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/master.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/mixer.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/resample.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/reverb.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/sound/speakers.cpp")
foreach(_test frontline_mixertest frontline_mixertest_tsan)
    add_executable(${_test} EXCLUDE_FROM_ALL ${_sources})
    target_include_directories(${_test} PRIVATE "${PROJECT_SOURCE_DIR}/platform/src/sound" "${PROJECT_SOURCE_DIR}/sdk")
    set_target_properties(${_test} PROPERTIES CXX_STANDARD 20)
endforeach()
target_compile_options(frontline_mixertest_tsan PRIVATE -fsanitize=thread -O1 -g)
target_link_options(frontline_mixertest_tsan PRIVATE -fsanitize=thread)
