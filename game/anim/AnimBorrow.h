// Rewritten: animations from another stage. A stage has one animation file
// (DATA/emt_<stage>.emt); this loads a few states of another stage's beside it.
// Soldiers share one skeleton, so any stage's soldier can play them.
#ifndef _GAME_ANIMBORROW_H_
#define _GAME_ANIMBORROW_H_

// At level load, after the stage's own file: adds those of `states` that stage
// <mission>_<stage> has and this level lacks, with only their frames. They blend in
// and out as any state without transitions does. Returns how many were added.
int AnimBorrow(int mission, int stage, const int* states, int num);

#endif
