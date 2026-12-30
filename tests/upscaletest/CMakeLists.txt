# Checks the HD textures' upscaler (platform/src/upscale/) without the game (the model runs on the GPU):
#   cmake --build --preset ninja --target frontline_upscaletest
#   build/ninja/tests/upscaletest/frontline_upscaletest [disc folder [texture dump [upscaled folder]]]
# With the disc and tools/extract_textures.py's dump of it, it compares every texture too.
add_executable(frontline_upscaletest EXCLUDE_FROM_ALL main.cpp disc.mm model.mm
    "${PROJECT_SOURCE_DIR}/platform/src/archive/viv.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/content_key.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/render/texture_decode.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/upscale/disc_textures.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/upscale/encode.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/upscale/pack.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/upscale/prepare.cpp"
    "${PROJECT_SOURCE_DIR}/platform/src/upscale/span.mm")
target_include_directories(frontline_upscaletest PRIVATE "${PROJECT_SOURCE_DIR}/platform/src")
target_compile_definitions(frontline_upscaletest PRIVATE FRONTLINE_SOURCE="${PROJECT_SOURCE_DIR}")
set_source_files_properties(disc.mm model.mm "${PROJECT_SOURCE_DIR}/platform/src/upscale/encode.mm"
    "${PROJECT_SOURCE_DIR}/platform/src/upscale/span.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(frontline_upscaletest PRIVATE "-framework CoreGraphics" "-framework Foundation" "-framework ImageIO"
    "-framework Metal" "-framework MetalPerformanceShaders" "-framework MetalPerformanceShadersGraph" "-late")
# (Optimized in every build: it goes through the whole disc.)
target_compile_options(frontline_upscaletest PRIVATE -O2)
set_target_properties(frontline_upscaletest PROPERTIES CXX_STANDARD 20)
