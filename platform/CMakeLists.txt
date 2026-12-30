# The platform layer: native replacements for the GameCube system libraries
# (OS, DVD, VI, PAD, CARD, AR) and the 32-bit address map.

add_library(frontline_platform STATIC
    src/address.cpp
    src/archive/viv.cpp
    src/aram.cpp
    src/beach.mm
    src/disguise.mm
    src/dvd.cpp
    src/editor/editor.mm
    src/editor/editor_catalog.mm
    src/editor/editor_doc.mm
    src/editor/editor_effects.mm
    src/editor/editor_imports.mm
    src/editor/editor_sky.mm
    src/editor/editor_speech.mm
    src/editor/editor_ui.mm
    src/editor/editor_crates.mm
    src/editor/editor_shine.mm
    src/editor/editor_water.mm
    src/effects_file.mm
    src/effects_format.mm
    src/game_hooks.cpp
    src/grade.mm
    src/loudness.mm
    src/guns.mm
    src/guns_format.cpp
    src/key_icons.mm
    src/model_file.mm
    src/model_format.mm
    src/mods.cpp
    src/mtx.cpp
    src/overlay.mm
    src/os/crash.cpp
    src/os/game_memory.cpp
    src/os/memory.cpp
    src/os/misc.cpp
    src/os/reboot.cpp
    src/os/rewind.cpp
    src/os/thread.cpp
    src/os/time.cpp
    src/controls.cpp
    src/pad.cpp
    src/photo.mm
    src/prompts.cpp
    src/ranks.mm
    src/render/ahead.mm
    src/render/color_grade.cpp
    src/render/commit.mm
    src/render/content_key.cpp
    src/render/display.mm
    src/render/effect_looks.cpp
    src/render/effect_shader.cpp
    src/render/effects.mm
    src/render/effect_sheets.mm
    src/render/flash_shader.cpp
    src/render/flashes.mm
    src/render/flat.mm
    src/render/frame.mm
    src/render/geometry.cpp
    src/render/hdr.cpp
    src/render/letters.mm
    src/render/look_shader.cpp
    src/render/sheet_shader.cpp
    src/render/mode.cpp
    src/render/movie.mm
    src/render/objects.mm
    src/render/output_shader.cpp
    src/render/outputs.mm
    src/render/particles.cpp
    src/render/particles.mm
    src/render/perf.mm
    src/render/rays.mm
    src/render/rays_shader.cpp
    src/render/replace.mm
    src/render/scene_gpu.mm
    src/render/scene_shader.cpp
    src/render/sky.mm
    src/render/sky_shader.cpp
    src/render/texture_decode.cpp
    src/render/textures.mm
    src/render/tint.cpp
    src/render/water.mm
    src/render/water_map.cpp
    src/render/water_shader.cpp
    src/render/water_waves.cpp
    src/render/water_waves.mm
    src/render/world.mm
    src/save.mm
    src/sound/clock.cpp
    src/sound/crunch.cpp
    src/sound/decode.cpp
    src/sound/engine.cpp
    src/sound/limiter.cpp
    src/sound/master.cpp
    src/sound/mixer.cpp
    src/sound/output.cpp
    src/sound/resample.cpp
    src/sound/reverb.cpp
    src/sound/speakers.cpp
    src/sky_file.mm
    src/speech.mm
    src/settings.cpp
    src/stickers.mm
    src/stickers_format.mm
    src/text.mm
    src/vi.cpp
    src/warp.cpp
    src/shine_file.mm
    src/shine_format.mm
    src/upscale/disc_textures.cpp
    src/upscale/encode.mm
    src/upscale/job.mm
    src/upscale/pack.cpp
    src/upscale/prepare.cpp
    src/upscale/span.mm
    src/water_file.mm
    src/water_format.mm)

target_include_directories(frontline_platform PUBLIC include)

# sdk/ (frontline/hooks.h and the other shared headers) and the game headers
# the platform reads (game/). -idirafter, as for the game itself, so the game's
# own C library headers (game/msl/include) never shadow Apple's.
# (Not for Swift, whose compiler doesn't take the flag; the app's Swift reaches
# the game only through its bridging header.)
target_compile_options(frontline_platform PUBLIC
    "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:SHELL:-idirafter \"${PROJECT_SOURCE_DIR}/game\">"
    "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:SHELL:-idirafter \"${PROJECT_SOURCE_DIR}/sdk\">"
    "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:SHELL:-idirafter \"${PROJECT_SOURCE_DIR}/game/msl/include\">")

target_compile_features(frontline_platform PUBLIC cxx_std_20)
target_include_directories(frontline_platform PRIVATE src)

# The renderer, the editor and what reads the overlays are Objective-C++.
set_source_files_properties(
    src/beach.mm
    src/disguise.mm
    src/editor/editor.mm
    src/editor/editor_catalog.mm
    src/editor/editor_doc.mm
    src/editor/editor_effects.mm
    src/editor/editor_imports.mm
    src/editor/editor_sky.mm
    src/editor/editor_speech.mm
    src/editor/editor_ui.mm
    src/editor/editor_crates.mm
    src/editor/editor_shine.mm
    src/editor/editor_water.mm
    src/effects_file.mm
    src/effects_format.mm
    src/guns.mm
    src/model_file.mm
    src/model_format.mm
    src/overlay.mm
    src/photo.mm
    src/ranks.mm
    src/render/ahead.mm
    src/render/commit.mm
    src/render/display.mm
    src/render/effects.mm
    src/render/effect_sheets.mm
    src/render/flashes.mm
    src/render/flat.mm
    src/render/frame.mm
    src/render/letters.mm
    src/render/movie.mm
    src/render/objects.mm
    src/render/outputs.mm
    src/render/particles.mm
    src/render/perf.mm
    src/render/rays.mm
    src/render/replace.mm
    src/render/scene_gpu.mm
    src/render/sky.mm
    src/render/textures.mm
    src/render/water.mm
    src/render/water_waves.mm
    src/render/world.mm
    src/save.mm
    src/sky_file.mm
    src/speech.mm
    src/stickers.mm
    src/stickers_format.mm
    src/text.mm
    src/shine_file.mm
    src/shine_format.mm
    src/upscale/encode.mm
    src/upscale/job.mm
    src/upscale/span.mm
    src/water_file.mm
    src/water_format.mm
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The level editor's overlay (FRONTLINE_EDITOR, macOS dev builds): Dear ImGui
# and ImGuizmo from third_party/, drawn by src/editor/editor.mm. Without it,
# editor.mm's calls do nothing and none of third_party/ is compiled.
if(FRONTLINE_EDITOR)
    set(FRONTLINE_THIRD_PARTY "${PROJECT_SOURCE_DIR}/third_party")
    target_sources(frontline_platform PRIVATE
        ${FRONTLINE_THIRD_PARTY}/imgui/imgui.cpp
        ${FRONTLINE_THIRD_PARTY}/imgui/imgui_demo.cpp
        ${FRONTLINE_THIRD_PARTY}/imgui/imgui_draw.cpp
        ${FRONTLINE_THIRD_PARTY}/imgui/imgui_tables.cpp
        ${FRONTLINE_THIRD_PARTY}/imgui/imgui_widgets.cpp
        ${FRONTLINE_THIRD_PARTY}/imgui/backends/imgui_impl_metal.mm
        ${FRONTLINE_THIRD_PARTY}/imguizmo/ImGuizmo.cpp)
    set_source_files_properties(${FRONTLINE_THIRD_PARTY}/imgui/backends/imgui_impl_metal.mm
        PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_include_directories(frontline_platform PRIVATE
        ${FRONTLINE_THIRD_PARTY}/imgui ${FRONTLINE_THIRD_PARTY}/imguizmo)
    # The editor reads and saves the stages' overlays in the source tree.
    target_compile_definitions(frontline_platform PRIVATE FRONTLINE_EDITOR=1
        "FRONTLINE_SOURCE_LEVELS=\"${PROJECT_SOURCE_DIR}/content/levels\""
        "FRONTLINE_SOURCE_TEXT=\"${PROJECT_SOURCE_DIR}/content/text\""
        # Texture replacements as tools/upscale_textures.py writes them, and
        # the dump's index.json that says which texture each PNG replaces, and
        # the ones made by hand, which come first.
        "FRONTLINE_SOURCE_TEXTURES=\"${PROJECT_SOURCE_DIR}/build/textures_up\""
        "FRONTLINE_SOURCE_TEXTURES_MADE=\"${PROJECT_SOURCE_DIR}/build/textures_made\""
        "FRONTLINE_SOURCE_TEXTURE_DUMP=\"${PROJECT_SOURCE_DIR}/build/textures\"")
endif()
target_link_libraries(frontline_platform PUBLIC
    "-framework AudioToolbox" "-framework CoreAudio" "-framework Metal" "-framework QuartzCore" "-framework Foundation"
    "-framework CoreGraphics" "-framework CoreText" "-framework ImageIO"
    # (the HD textures' upscaler: the model, and Apple's texture encoder)
    "-framework MetalPerformanceShaders" "-late")
# (which the tvOS simulator doesn't have: upscale/span.mm)
string(TOLOWER "${CMAKE_OSX_SYSROOT}" _sdk)
if(NOT _sdk MATCHES "appletvsimulator")
    target_link_libraries(frontline_platform PUBLIC "-framework MetalPerformanceShadersGraph")
endif()

# iOS and tvOS play through the shared audio session.
if(FRONTLINE_UIKIT)
    target_sources(frontline_platform PRIVATE src/sound/session.mm)
    set_source_files_properties(src/sound/session.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(frontline_platform PUBLIC "-framework AVFAudio")
endif()
