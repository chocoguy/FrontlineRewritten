// Runs the game without a window or sound: a smoke test of the platform layer
// and the game's startup on the user's disc.
//   frontline_headless <disc folder> [seconds] [dump folder|-] [buttons]
// With a dump folder, the displayed frame is written there as a PPM image
// every second. Buttons is a FRONTLINE_INPUT script for controller 1 (see
// platform/src/pad.cpp): "5:A,8:START+1,12.5:A". FRONTLINE_DISPLAY_RATE=<Hz>
// shows the game as a screen refreshing that fast would (for the display's
// FRONTLINE_PERF and FRONTLINE_DISPLAY_DUMP).

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "controls.h"
#include "frontline/platform.h"
#include "frontline/hooks.h"
#include "types.h"

namespace {

// The displayed frame, if there's one yet.
void Dump(const char* folder, int second) {
    uint32_t w, h;
    if (!frontline::ReadDisplayedFrame(nullptr, &w, &h)) {
        return;
    }
    char path[1024];
    std::snprintf(path, sizeof(path), "%s/frame%03d.ppm", folder, second);
    FILE* f = std::fopen(path, "wb");
    if (f == nullptr) {
        return;
    }
    uint8_t* rgba = static_cast<uint8_t*>(std::malloc(w * h * 4));
    frontline::ReadDisplayedFrame(rgba, &w, &h);
    std::fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (uint32_t i = 0; i < w * h; i++) {
        std::fwrite(rgba + i * 4, 1, 3, f);
    }
    std::free(rgba);
    std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <disc folder> [seconds] [dump folder|-] [buttons]\n", argv[0]);
        return 2;
    }
    frontline::SetDiscRoot(argv[1]);
    // FRONTLINE_AUDIO_DUMP still records it. FRONTLINE_AUDIO=silent runs the output
    // device as the app does, playing silence.
    frontline::SetAudioOutput(std::getenv("FRONTLINE_AUDIO") != nullptr);
    int seconds = argc > 2 ? std::atoi(argv[2]) : 10;
    const char* dump = argc > 3 && std::strcmp(argv[3], "-") != 0 ? argv[3] : nullptr;
    if (argc > 4) {
        setenv("FRONTLINE_INPUT", argv[4], 1);  // pad.cpp
    }
    PADStatus pad = {};  // controller 1, connected
    frontline::SetPadState(0, pad);
    // The game image the build made, or FRONTLINE_GAME_IMAGE=<path>.
    const char* image = std::getenv("FRONTLINE_GAME_IMAGE");
    frontline::GameMain gameMain = frontline::LoadGame(image != nullptr ? image : FRONTLINE_GAME_IMAGE);
    if (gameMain == nullptr) {
        return 1;
    }
    StartControls();
    frontline::StartGame(gameMain);
    if (const char* rate = std::getenv("FRONTLINE_DISPLAY_RATE")) {
        frontline::StartOffscreenDisplay(std::atof(rate));
    }
    // FRONTLINE_EXIT_GAME=1 offers Exit Game on the main menu and confirms it
    // at once, as the app would; the game starts again a second later, with
    // FRONTLINE_EXIT_LINES=<lines> and FRONTLINE_EXIT_MSAA=<samples> as its new
    // settings, if set.
    const char* exitGame = std::getenv("FRONTLINE_EXIT_GAME");
    const bool offerExit = exitGame != nullptr && std::atoi(exitGame) != 0;
    frontline::SetExitGameOffered(offerExit);
    double restartAt = -1;
    // FRONTLINE_WARP_AT=<seconds>:<stage> asks for a stage warp mid-run, as
    // the level editor's Apply does (FRONTLINE_WARP warps the first boot).
    double warpAt = -1;
    char warpStage[32] = "";
    if (const char* at = std::getenv("FRONTLINE_WARP_AT")) {
        if (std::sscanf(at, "%lf:%31s", &warpAt, warpStage) != 2) {
            warpAt = -1;
        }
    }
    for (int i = 1; i <= seconds; i++) {
        for (int tick = 0; tick < 10; tick++) {
            usleep(100000);
            const double now = i - 1 + (tick + 1) / 10.0;
            UpdateControls(now);
            if (offerExit && frontline::TakeExitGameRequest()) {
                const bool stopped = frontline::StopGame();
                std::fprintf(stderr, "[headless] %.1f s: exit game: %s\n", now, stopped ? "stopped" : "still running");
                restartAt = stopped ? now + 1 : -1;
            }
            if (warpAt >= 0 && now >= warpAt) {
                warpAt = -1;
                std::fprintf(stderr, "[headless] %.1f s: warp to %s: %s\n", now, warpStage,
                             frontline::WarpToStage(warpStage) ? "asked" : "refused");
            }
            if (restartAt >= 0 && now >= restartAt) {
                restartAt = -1;
                if (const char* lines = std::getenv("FRONTLINE_EXIT_LINES")) {
                    frontline::SetRenderLines(std::atoi(lines));
                }
                if (const char* msaa = std::getenv("FRONTLINE_EXIT_MSAA")) {
                    frontline::SetMsaa(std::atoi(msaa));
                }
                std::fprintf(stderr, "[headless] %.1f s: starting again\n", now);
                frontline::StartGame(gameMain);
            }
        }
        frontline::DisplayedFrame f = frontline::GetDisplayedFrame();
        uint32_t w = 0, h = 0;
        bool rendered = frontline::ReadDisplayedFrame(nullptr, &w, &h);
        std::fprintf(stderr, "[headless] %d s: retrace %u, frame buffer %#x%s%s\n", i, f.retrace, f.xfb,
                     f.black ? " (black)" : "", rendered ? " (rendered)" : "");
        if (dump != nullptr && f.xfb != 0) {
            Dump(dump, i);
        }
    }
    // The game's threads are still running: leave without static destructors.
    _exit(0);
}
