# Checks the scene renderer's plain math (platform/src/render/) without the
# game or a GPU:
#   cmake --build --preset ninja --target frontline_scenetest
#   build/ninja/tests/scenetest/frontline_scenetest
add_executable(frontline_scenetest EXCLUDE_FROM_ALL main.cpp effects.mm hdr.mm models.mm particles.mm rays.mm shine.mm stickers.mm water.mm
    "${PROJECT_SOURCE_DIR}/platform/src/effects_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/guns_format.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/model_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/render/color_grade.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/effect_looks.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/effect_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/flash_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/geometry.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/hdr.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/look_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/sheet_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/particles.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/rays_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/scene_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/water_map.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/water_shader.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/water_waves.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/stickers_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/shine_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/water_format.mm")
target_include_directories(frontline_scenetest PRIVATE "${PROJECT_SOURCE_DIR}/platform/src" "${PROJECT_SOURCE_DIR}/sdk")
set_source_files_properties(effects.mm hdr.mm models.mm particles.mm rays.mm shine.mm stickers.mm water.mm "${PROJECT_SOURCE_DIR}/platform/src/effects_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/model_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/stickers_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/shine_format.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/water_format.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_compile_definitions(frontline_scenetest PRIVATE FRONTLINE_SOURCE="${PROJECT_SOURCE_DIR}")
target_link_libraries(frontline_scenetest PRIVATE "-framework Metal" "-framework Foundation")
set_target_properties(frontline_scenetest PROPERTIES CXX_STANDARD 20)
