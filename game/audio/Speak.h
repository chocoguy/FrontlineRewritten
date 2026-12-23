// Rewritten: speech (milestone S0 of the speech plan): a disc voice line from
// any stage's ScrBnk or Load<n>.abk, said by a soldier, with the line's own
// subtitle and lip-sync. Lines play as the sound tables' entries do (through
// PlayScriptedSound): a ScrBnk line is AEMS event 7, a Load bank's event 0xE
// (the tables' "alt" flag), and both take a category (1-10) and a variant.
// The category picks a group of the bank's samples (in a ScrBnk, 1 is mostly
// dialogue; 2 and 3 other groups) and the variant a sample of the group, so
// neither follows the samples' order in the file. A line of another stage
// (or of a Load bank) needs its bank loaded at level start (NeedBank), and is
// routed to it (world/imports/Sounds.cpp). The speech director
// (game/ai/enhanced/Speech.cpp) decides who says what.
#ifndef _GAME_SPEAK_H_
#define _GAME_SPEAK_H_

class ISceneNode;

namespace frontline {
namespace speech {

// A voice line: variant `variant` of category `category` in stage
// <mission>_<stage>'s bank `bank` (0: the ScrBnk, n: Load<n>.abk).
struct Line {
    int mission, stage;
    int bank;
    int category;
    int variant;
};

// A level-start hook's call (after imports::LevelStart, before TLT_Init):
// loads the bank a line needs (nothing for the stage's own ScrBnk).
void NeedBank(int mission, int stage, int bank);

// Whether `line` can be said in this level (its bank loaded).
bool CanSay(const Line& line);

// `speaker` (a soldier, or the player for a voice right at him) says `line`:
// the sound follows him (g_SoundSchedule) and moves his face. volume: 0 for the
// usual dialogue level. asScene: sent as a script's own line would be (the
// director's tests). Returns the sound's handle, or -1.
int Speak(ISceneNode* speaker, const Line& line, int volume = 0, bool asScene = false);

// Voice-set categories (event 15; tools/speech.py VOICE_CATEGORIES).
enum {
    SHOUT_PAIN = 1,
    SHOUT_DEATH,
    SHOUT_COMBAT,
    SHOUT_COVER,
    SHOUT_GRENADE,
    SHOUT_SUSPICIOUS,
    SHOUT_MELEE,
    SHOUT_ALARM,
};

// `speaker` shouts category `category` of the voice set in the Load bank
// routed to `donor` (event 15, variant 1: the category's main range, drawn at
// random), as the soldier scripts' own shouts. Returns the handle, or -1.
int Shout(ISceneNode* speaker, int donor, int category);

// `speaker` says one line of a voice set: sample `patch` of the Load bank routed
// to `donor`, which the set's category `category` may draw. As Shout, but for
// the drawing. The speaker may be the player (a voice right at him).
int ShoutLine(ISceneNode* speaker, int donor, int category, int patch);

// Whether Speak or Shout is sending a line now (so the hooks that notice a
// script's own dialogue can tell the director's apart).
bool Speaking();

// Cuts off a line Speak started (as the scripts' EndSound).
void Hush(int handle);

// The editor's audition: plays sample `patch` of stage <mission>_<stage>'s
// bank `bank` straight from the bank (any sample, voice-set lines included),
// at the listener, loading the bank first if the level hasn't; or stops the
// last one (stop). Writes what happened to `status`.
void Audition(int mission, int stage, int bank, int patch, bool stop, char* status, int size);

// Whether FRONTLINE_SPEECH_TRACE is on.
bool Tracing();

}  // namespace speech
}  // namespace frontline

#endif
