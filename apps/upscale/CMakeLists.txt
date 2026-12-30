# The HD textures' upscaler from the command line, for tests and for tools/tvos/port, which puts
# them in the iPhone, iPad and Apple TV apps (the Mac's launcher runs the same job):
#   cmake --build --preset release --target frontline_upscale
#   build/release/apps/upscale/frontline_upscale orig/GMFE69/disc build/hd-pack
add_executable(frontline_upscale EXCLUDE_FROM_ALL main.mm)
set_target_properties(frontline_upscale PROPERTIES XCODE_GENERATE_SCHEME ON)
set_source_files_properties(main.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_include_directories(frontline_upscale PRIVATE "${PROJECT_SOURCE_DIR}/platform/src")
target_link_libraries(frontline_upscale PRIVATE frontline_platform)
