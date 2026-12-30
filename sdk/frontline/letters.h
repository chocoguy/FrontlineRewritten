// The game's text, drawn with EB Garamond by Core Text at the render's own
// resolution (platform/src/render/letters.mm), in place of the disc's fonts.
// CFont (game/render/Font.cpp) is what uses it: it knows how large the disc's
// font was, and so how large this has to be.
//
// Sizes and places are in the screen's 640 x 448 units; text is the game's
// Latin-1, one line of it.
#ifndef _NATIVE_LETTERS_H_
#define _NATIVE_LETTERS_H_

#ifdef __cplusplus
extern "C" {
#endif

// Whether there's a font to draw with. (Not if its file is missing, nor in 1999
// mode: then the disc's fonts are drawn.) The same all run.
int NativeLettersReady(void);
typedef struct {
    float em;      // the font's size
    float narrow;  // times as wide as the letters are: 1, or a little less
    int weight;    // small text is a little bolder
    int scene;     // for over the scene, not on paper: with a soft dark edge if it's light
} NativeLetters;
// Letters as large as those of a disc font whose "H" and "x" are this high.
// Capitals are as high; where the font's small letters are high for its capitals
// (its typewriter and sans serif ones), ours would look small, so they're made up
// to a fifth larger. `typewriter`: every letter in it is as wide. Those are the
// fonts for text over the scene.
NativeLetters NativeLettersLike(float capital, float small, int typewriter);
// Letters of a size of our own, for text over the scene that has its own place.
NativeLetters NativeLettersOf(float em);
// `look` for a line that took `room` in the disc's font: a longer one is narrowed
// by up to a tenth, and then made smaller. (It may take a unit more and this many
// times the room, which is hardly seen; over the scene there's space around it.)
#define NATIVE_LETTERS_SPARE 1.01f
#define NATIVE_LETTERS_SPARE_SCENE 1.25f
NativeLetters NativeLettersFit(NativeLetters look, const char* text, float room);
// How wide `text` is, without the spaces at its ends.
float NativeLettersWidth(const NativeLetters* look, const char* text);
// Draws it, between NativeFlatBegin and End: `y` is the line the letters stand
// on. Colors as for NATIVE_BRIGHT_TWICE.
void NativeLettersDraw(const NativeLetters* look, const char* text, float x, float y, unsigned rgba);

#ifdef __cplusplus
}
#endif

#endif
