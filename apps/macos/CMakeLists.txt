# The macOS app: a SwiftUI window with the game's Metal view, keyboard, mouse
# and game controller input, and a Settings window. Swift reaches the game
# through the shared bridge (apps/shared/Bridge), and compiles in the shared
# Swift sources (frontline_swift_app).

set(FRONTLINE_BUNDLE_ID "io.github.chocoguy.FrontlineRewritten"
    CACHE STRING "Bundle identifier for the macOS app")

add_executable(FrontlineMac MACOSX_BUNDLE
    Sources/Bindings.swift
    Sources/BindingsView.swift
    Sources/BuildStamp.swift
    Sources/FrontlineApp.swift
    Sources/GameView.swift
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

# The game image goes in the app's Frameworks folder (Bridge finds it there).
add_custom_command(TARGET FrontlineMac POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks"
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:frontline_game>" "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks/"
    COMMAND codesign --force --sign - "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks/$<TARGET_FILE_NAME:frontline_game>"
    VERBATIM)

# That copy only runs when the app itself relinks, so a change to the game
# alone (most work) would never reach the bundle: the app would keep running
# the old game image. This copies it again whenever the game image changes.
set(_game_stamp "${CMAKE_CURRENT_BINARY_DIR}/game_in_app.stamp")
add_custom_command(OUTPUT "${_game_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks"
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:frontline_game>" "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks/"
    COMMAND codesign --force --sign - "$<TARGET_BUNDLE_CONTENT_DIR:FrontlineMac>/Frameworks/$<TARGET_FILE_NAME:frontline_game>"
    COMMAND "${CMAKE_COMMAND}" -E touch "${_game_stamp}"
    DEPENDS "$<TARGET_FILE:frontline_game>"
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
