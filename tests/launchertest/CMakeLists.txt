# The launcher's HD textures (apps/macos/Sources/HdTextures*.swift) with no window: made, paused,
# gone on with, deleted, and what can go wrong. It upscales the disc for real (about half a minute):
#   cmake --build --preset release --target frontline_launchertest
#   build/release/tests/launchertest/frontline_launchertest <disc> [pictures folder] [folder on a full disk]
# With a pictures folder, it draws the section there as it looks in each state.
add_executable(frontline_launchertest EXCLUDE_FROM_ALL main.swift
    "${PROJECT_SOURCE_DIR}/apps/macos/Sources/HdTextures.swift"
    "${PROJECT_SOURCE_DIR}/apps/macos/Sources/HdTexturesSection.swift")
frontline_swift_app(frontline_launchertest)
target_link_libraries(frontline_launchertest PRIVATE "-framework AppKit" "-framework SwiftUI" "-framework GameController")
