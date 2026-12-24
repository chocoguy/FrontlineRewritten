// Single player's subtitles (docs/port/menu-plan.md, UI4), implemented in
// game/ui/SubtitleLog.cpp. In play they're a log at the bottom left: each starts
// with ">", the newest is at the bottom, and there are four lines in all. In
// cinematics they're larger, in the lower black bar.
//
// The disc has none for the multiplayer levels.
#ifndef _GAME_SUBTITLELOG_H_
#define _GAME_SUBTITLELOG_H_

namespace subtitles {

// A level starts, and ends: the fonts.
void Init();
void Shutdown();

// A line being said (or its text override).
void Show(const char* text);

// Once a frame unless paused, `dt` frames of time.
void Update(float dt);
void Draw();

// The level restarts.
void Clear();

}  // namespace subtitles

#endif
