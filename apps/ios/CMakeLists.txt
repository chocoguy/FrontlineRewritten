# The UIKit app, for Apple TV (FrontlineTV) and for iPhone and iPad
# (Frontline): a UIKit scene with the SwiftUI setup screen, then the game's
# Metal view, played with game controllers (and the Siri Remote in the menus
# on tvOS, touch controls on iOS). Swift reaches the game through the shared
# bridge (apps/shared/Bridge), and compiles in the shared Swift sources
# (frontline_swift_app). The saves stay on the device.

# One App ID for both platforms.
set(FRONTLINE_TV_BUNDLE_ID "com.vanillacoffeesoft.FrontlineRewritten"
    CACHE STRING "Bundle identifier for the iOS and tvOS app")

if(FRONTLINE_TVOS)
    set(FRONTLINE_APP FrontlineTV)
    set(_family "3")
    # The layered tvOS icon (App Store size too) and Top Shelf images.
    set(_assets Assets.xcassets)
    set(_entitlements "")
    set(_sources Sources/SaveBackup.swift)
    # Controllers drive the setup screen's focus; the game view turns that off
    # while playing (GameViewController). The Siri Remote is a micro gamepad.
    set(FRONTLINE_PLIST_PLATFORM_KEYS [=[
	<key>GCSupportsControllerUserInteraction</key>
	<true/>
	<key>GCSupportedGameControllers</key>
	<array>
		<dict>
			<key>ProfileName</key>
			<string>ExtendedGamepad</string>
		</dict>
		<dict>
			<key>ProfileName</key>
			<string>MicroGamepad</string>
		</dict>
	</array>]=])
else()
    set(FRONTLINE_APP Frontline)
    set(_family "1,2")
    # A flat 1024 px icon, the tvOS icon's layers stacked.
    set(_assets Assets-iOS.xcassets)
    set(_entitlements "${CMAKE_CURRENT_SOURCE_DIR}/Frontline-iOS.entitlements")
    set(_sources Sources/TouchControls.swift)
    # Landscape only, the whole screen, no status bar; ProMotion's 120 Hz; a
    # game for Game Mode; extended gamepads only.
    set(FRONTLINE_PLIST_PLATFORM_KEYS [=[
	<key>UISupportedInterfaceOrientations</key>
	<array>
		<string>UIInterfaceOrientationLandscapeLeft</string>
		<string>UIInterfaceOrientationLandscapeRight</string>
	</array>
	<key>UISupportedInterfaceOrientations~ipad</key>
	<array>
		<string>UIInterfaceOrientationLandscapeLeft</string>
		<string>UIInterfaceOrientationLandscapeRight</string>
	</array>
	<key>UIRequiresFullScreen</key>
	<true/>
	<key>UIStatusBarHidden</key>
	<true/>
	<key>CADisableMinimumFrameDurationOnPhone</key>
	<true/>
	<key>GCSupportsGameMode</key>
	<true/>
	<key>GCSupportedGameControllers</key>
	<array>
		<dict>
			<key>ProfileName</key>
			<string>ExtendedGamepad</string>
		</dict>
	</array>]=])
endif()

add_executable(${FRONTLINE_APP} MACOSX_BUNDLE
    Sources/AppDelegate.swift
    Sources/Game.swift
    Sources/GameViewController.swift
    Sources/SetupView.swift
    ${_sources}
    ${_assets})

set_target_properties(${FRONTLINE_APP} PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "${FRONTLINE_TV_BUNDLE_ID}"
    MACOSX_BUNDLE_BUNDLE_NAME "Frontline Rewritten"
    MACOSX_BUNDLE_BUNDLE_VERSION "${FRONTLINE_BUILD_NUMBER}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${FRONTLINE_TV_BUNDLE_ID}"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "${_family}"
    # As a resource, Xcode compiles the catalog into Assets.car.
    RESOURCE ${_assets}
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
    # The team comes from FRONTLINE_DEVELOPMENT_TEAM (the root CMakeLists).
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
    XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${_entitlements}"
    XCODE_GENERATE_SCHEME ON)

frontline_swift_app(${FRONTLINE_APP})

# Rewritten's level overlays (content/levels, written by the level editor) go
# in levels/ of the (flat) bundle, where the game looks for them
# (platform/src/overlay.h).
file(GLOB _levels CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/levels/*.json")
if(_levels)
    target_sources(${FRONTLINE_APP} PRIVATE ${_levels})
    set_source_files_properties(${_levels} PROPERTIES MACOSX_PACKAGE_LOCATION levels)
endif()

# The pictures of the patches and insignia on uniforms (content/stickers) go in
# stickers, beside the levels' folder (platform/src/stickers_file.h).
file(GLOB _stickers CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/stickers/*.png")
if(_stickers)
    target_sources(${FRONTLINE_APP} PRIVATE ${_stickers})
    set_source_files_properties(${_stickers} PROPERTIES MACOSX_PACKAGE_LOCATION stickers)
endif()

# The HUD's pictures and the logo (content/hud) go in hud, and the text's
# font with its license (content/fonts) in fonts, beside the levels' folder.
file(GLOB _hud CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/hud/*.png"
     "${PROJECT_SOURCE_DIR}/content/hud/overrides.json")
if(_hud)
    target_sources(${FRONTLINE_APP} PRIVATE ${_hud})
    set_source_files_properties(${_hud} PROPERTIES MACOSX_PACKAGE_LOCATION hud)
endif()
file(GLOB _fonts CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/fonts/*.ttf"
     "${PROJECT_SOURCE_DIR}/content/fonts/OFL.txt")
if(_fonts)
    target_sources(${FRONTLINE_APP} PRIVATE ${_fonts})
    set_source_files_properties(${_fonts} PROPERTIES MACOSX_PACKAGE_LOCATION fonts)
endif()

# Models of our own (content/models) go in models, beside the levels' folder
# (platform/src/model_file.h).
file(GLOB _models CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/models/*.glb")
if(_models)
    target_sources(${FRONTLINE_APP} PRIVATE ${_models})
    set_source_files_properties(${_models} PROPERTIES MACOSX_PACKAGE_LOCATION models)
endif()

# The speech director's lines (content/speech: lines.json, addresses.json)
# go in speech, where the game looks for them (platform/src/speech.mm).
file(GLOB _speech CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/speech/*.json")
if(_speech)
    target_sources(${FRONTLINE_APP} PRIVATE ${_speech})
    set_source_files_properties(${_speech} PROPERTIES MACOSX_PACKAGE_LOCATION speech)
endif()

# Rewritten's text overrides (content/text: objectives, hints, subtitles) go
# in text, where the game looks for them (platform/src/text.mm).
file(GLOB _text CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/content/text/*.json")
if(_text)
    target_sources(${FRONTLINE_APP} PRIVATE ${_text})
    set_source_files_properties(${_text} PROPERTIES MACOSX_PACKAGE_LOCATION text)
endif()

# The game image goes in the app's Frameworks folder (Bridge finds it there),
# signed with the app's identity: iOS and tvOS only load code the app's team
# signed.
add_custom_command(TARGET ${FRONTLINE_APP} POST_BUILD
    COMMAND /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/embed_game.sh" "$<TARGET_FILE:frontline_game>"
    VERBATIM)

# The disc goes in the app (tvOS keeps nothing on disk for good, and on iOS
# it saves an import step). Build it with your own extracted disc; the app is
# for your own devices only (README).
# FRONTLINE_DISC_IN_BUNDLE=OFF leaves it out, for an app that installs
# quickly: the disc is then pushed once into the app's Caches, or (simulator)
# named by FRONTLINE_DISC.
if(FRONTLINE_DISC_DIR MATCHES "FrontlineDecompiled/orig")
    # A cache from when the disc lived in the decomp submodule.
    unset(FRONTLINE_DISC_DIR CACHE)
endif()
set(FRONTLINE_DISC_DIR "${PROJECT_SOURCE_DIR}/orig/GMFE69/disc"
    CACHE PATH "The extracted GMFE69 disc (sys/ and files/) bundled into the app")
option(FRONTLINE_DISC_IN_BUNDLE "Copy the disc into the app" ON)
if(FRONTLINE_DISC_IN_BUNDLE)
    set(_boot "${FRONTLINE_DISC_DIR}/sys/boot.bin")
    if(NOT EXISTS "${_boot}" OR NOT IS_DIRECTORY "${FRONTLINE_DISC_DIR}/files")
        message(FATAL_ERROR "${FRONTLINE_DISC_DIR} isn't an extracted disc (sys/boot.bin and files/). "
                            "Set FRONTLINE_DISC_DIR, or FRONTLINE_DISC_IN_BUNDLE=OFF.")
    endif()
    file(READ "${_boot}" _game_id LIMIT 6)
    if(NOT _game_id STREQUAL "GMFE69")
        message(FATAL_ERROR "${FRONTLINE_DISC_DIR} is ${_game_id}, not GMFE69 (Medal of Honor: Frontline, USA).")
    endif()
    add_custom_command(TARGET ${FRONTLINE_APP} POST_BUILD
        COMMAND /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/embed_disc.sh" "${FRONTLINE_DISC_DIR}"
        VERBATIM)
endif()

# The HD textures, made on the Mac from the same disc (tools/tvos/port): tvOS would keep none
# made on the TV. Without them the app plays with the disc's own.
set(FRONTLINE_HD_TEXTURES_DIR "" CACHE PATH "The HD textures (textures.pack and textures.idx) bundled into the app, or none")
if(FRONTLINE_HD_TEXTURES_DIR AND NOT EXISTS "${FRONTLINE_HD_TEXTURES_DIR}/textures.idx")
    message(FATAL_ERROR "${FRONTLINE_HD_TEXTURES_DIR} has no HD textures (textures.idx). "
                        "Make them with frontline_upscale (apps/upscale), or leave FRONTLINE_HD_TEXTURES_DIR empty.")
endif()
add_custom_command(TARGET ${FRONTLINE_APP} POST_BUILD
    COMMAND /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/embed_hd_textures.sh" "${FRONTLINE_HD_TEXTURES_DIR}"
    VERBATIM)

target_link_libraries(${FRONTLINE_APP} PRIVATE
    "-framework AVKit"
    "-framework CoreHaptics"
    "-framework CoreMedia"
    "-framework GameController"
    "-framework Metal"
    "-framework QuartzCore"
    "-framework SwiftUI"
    "-framework UIKit")
