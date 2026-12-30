# The macOS app: a SwiftUI window with the game's Metal view, keyboard, mouse
# and game controller input, and a Settings window. Swift reaches the game
# through the shared bridge (apps/shared/Bridge), and compiles in the shared
# Swift sources (frontline_swift_app).

set(FRONTLINE_BUNDLE_ID "io.github.chocoguy.FrontlineRewritten"
    CACHE STRING "Bundle identifier for the macOS app")

# Who signs local builds: this Mac's Apple Development certificate if it has
# one, else nobody ("-", ad hoc). macOS ties what the user allowed the app (the
# Documents folder) to its signature, and an ad hoc one is new with every build,
# so it would ask again each time.
if(NOT DEFINED FRONTLINE_SIGN_IDENTITY)
    execute_process(COMMAND security find-identity -v -p codesigning OUTPUT_VARIABLE _identities ERROR_QUIET)
    string(REGEX MATCH "([0-9A-F]+) \"Apple Development" _found "${_identities}")
    if(_found)
        set(FRONTLINE_SIGN_IDENTITY "${CMAKE_MATCH_1}" CACHE STRING "Signs local builds (- for ad hoc)")
    else()
        set(FRONTLINE_SIGN_IDENTITY "-" CACHE STRING "Signs local builds (- for ad hoc)")
    endif()
endif()

add_executable(FrontlineMac MACOSX_BUNDLE
    Sources/Bindings.swift
    Sources/BindingsView.swift
    Sources/BuildStamp.swift
    Sources/ControlsLink.swift
    Sources/FrontlineApp.swift
    Sources/GameView.swift
    Sources/HdTextures.swift
    Sources/HdTexturesSection.swift
    Sources/Input.swift
    Sources/Power.swift
    Sources/Renderer.swift
    Sources/Settings.swift
    Sources/SetupView.swift
    AppIcon.icns)
set_source_files_properties(AppIcon.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
# Assets.xcassets holds AccentColor (#8AA6EE), the app's accent. Only Xcode compiles asset catalogs;
# other generators get the tint in code alone (Color.brand).
if(CMAKE_GENERATOR STREQUAL "Xcode")
    target_sources(FrontlineMac PRIVATE Assets.xcassets)
    set_source_files_properties(Assets.xcassets PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(FrontlineMac PROPERTIES
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_GLOBAL_ACCENT_COLOR_NAME AccentColor)
endif()

set_target_properties(FrontlineMac PROPERTIES
    OUTPUT_NAME "Frontline Rewritten"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "${FRONTLINE_BUNDLE_ID}"
    MACOSX_BUNDLE_BUNDLE_NAME "Frontline Rewritten"
    MACOSX_BUNDLE_BUNDLE_VERSION "${FRONTLINE_BUILD_NUMBER}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE AppIcon
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${FRONTLINE_BUNDLE_ID}"
    # Sign to run locally; nothing here is distributed as a binary (see ROADMAP gotcha 12).
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Manual
    XCODE_ATTRIBUTE_ENABLE_HARDENED_RUNTIME YES
    XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_CURRENT_SOURCE_DIR}/FrontlineMac.entitlements"
    XCODE_GENERATE_SCHEME ON)

frontline_swift_app(FrontlineMac)

# Rewritten's level overlays (content/levels, written by the level editor) go
# in Resources/levels, where the game looks for them (platform/src/overlay.h).
file(GLOB _levels CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/levels/*.json")
if(_levels)
    target_sources(FrontlineMac PRIVATE ${_levels})
    set_source_files_properties(${_levels} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/levels)
endif()

# The pictures of the patches and insignia on uniforms (content/stickers) go in
# Resources/stickers, beside the levels' folder (platform/src/stickers_file.h).
file(GLOB _stickers CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/stickers/*.png")
if(_stickers)
    target_sources(FrontlineMac PRIVATE ${_stickers})
    set_source_files_properties(${_stickers} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/stickers)
endif()

# The HUD's pictures and the logo (content/hud) go in Resources/hud, and the text's
# font with its license (content/fonts) in Resources/fonts, beside the levels' folder.
file(GLOB _hud CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/hud/*.png"
     "${PROJECT_SOURCE_DIR}/content/hud/overrides.json")
if(_hud)
    target_sources(FrontlineMac PRIVATE ${_hud})
    set_source_files_properties(${_hud} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/hud)
endif()
file(GLOB _fonts CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/fonts/*.ttf"
     "${PROJECT_SOURCE_DIR}/content/fonts/OFL.txt")
if(_fonts)
    target_sources(FrontlineMac PRIVATE ${_fonts})
    set_source_files_properties(${_fonts} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/fonts)
endif()

# Models of our own (content/models) go in Resources/models, beside the levels' folder
# (platform/src/model_file.h).
file(GLOB _models CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/models/*.glb")
if(_models)
    target_sources(FrontlineMac PRIVATE ${_models})
    set_source_files_properties(${_models} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/models)
endif()

# The speech director's lines (content/speech: lines.json, addresses.json)
# go in Resources/speech, where the game looks for them (platform/src/speech.mm).
file(GLOB _speech CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/speech/*.json")
if(_speech)
    target_sources(FrontlineMac PRIVATE ${_speech})
    set_source_files_properties(${_speech} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/speech)
endif()

# Rewritten's text overrides (content/text: objectives, hints, subtitles) go
# in Resources/text, where the game looks for them (platform/src/text.mm).
file(GLOB _text CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/text/*.json")
if(_text)
    target_sources(FrontlineMac PRIVATE ${_text})
    set_source_files_properties(${_text} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/text)
endif()

# The HD textures' upscaler: its model and the textures it leaves alone (content/upscale) go
# in Resources/upscale, beside the levels' folder (platform/src/upscale/job.mm).
set(_upscale "${PROJECT_SOURCE_DIR}/content/upscale/span.safetensors" "${PROJECT_SOURCE_DIR}/content/upscale/skip.json")
target_sources(FrontlineMac PRIVATE ${_upscale})
set_source_files_properties(${_upscale} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/upscale)

# The game image goes in the app's Frameworks folder (Bridge finds it there),
# and both are signed. (Xcode signs the app itself.)
set(_app "$<TARGET_BUNDLE_DIR:FrontlineMac>")
set(_app_image "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks/$<TARGET_FILE_NAME:frontline_game>")
set(_put_game_in_app
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks"
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:frontline_game>" "${_app_image}"
    COMMAND codesign --force --sign "${FRONTLINE_SIGN_IDENTITY}" --timestamp=none "${_app_image}")
if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
    list(APPEND _put_game_in_app
        COMMAND codesign --force --sign "${FRONTLINE_SIGN_IDENTITY}" --timestamp=none
            --identifier "${FRONTLINE_BUNDLE_ID}" "${_app}")
endif()
add_custom_command(TARGET FrontlineMac POST_BUILD ${_put_game_in_app} VERBATIM)

# That only runs when the app itself relinks, so a change to the game alone
# (most work) would never reach the bundle: the app would keep running the old
# game image. This does it again whenever the game image changes, or the files
# in Resources, which the signature covers.
set(_game_stamp "${CMAKE_CURRENT_BINARY_DIR}/game_in_app.stamp")
add_custom_command(OUTPUT "${_game_stamp}"
    ${_put_game_in_app}
    COMMAND "${CMAKE_COMMAND}" -E touch "${_game_stamp}"
    DEPENDS "$<TARGET_FILE:frontline_game>" ${_levels} ${_stickers} ${_hud} ${_fonts} ${_models} ${_speech} ${_text} ${_upscale}
    COMMENT "Copying the game image into Frontline Rewritten.app"
    VERBATIM)
add_custom_target(FrontlineMacGame ALL DEPENDS "${_game_stamp}")
add_dependencies(FrontlineMacGame FrontlineMac frontline_game)

target_link_libraries(FrontlineMac PRIVATE
    "-framework AppKit"
    "-framework CoreHaptics"
    "-framework GameController"
    "-framework IOKit"
    "-framework SwiftUI"
    "-framework Metal"
    "-framework QuartzCore")
