// Animations from another stage; see AnimBorrow.h. The file format is AnimFileList.h's.
#include "anim/AnimBorrow.h"

#include <stdio.h>
#include <string.h>

#include <vector>

#include "anim/AnimDatabase.h"
#include "anim/AnimEmotion.h"
#include "anim/AnimFileList.h"
#include "anim/AnimSetup.h"
#include "anim/AnimSequence.h"
#include "world/LevelFile.h"

namespace {

const u16 kBorrowedFile = 1;  // its number in the database (every stage's own is 0)

// Calls `use` for each frame index in `anim`'s program.
template <typename F>
void EachFrame(AnimEmotAnimation_t* anim, F use) {
    for (u16* p = anim->program;; p++) {
        const u16 op = *p;
        if ((op & ANIMSEQ_OP_MASK) != ANIMSEQ_OP_MASK) {
            use(*p);
        } else if (op == ANIMSEQ_OP_END || op == ANIMSEQ_OP_STOP) {
            return;
        } else if ((op & 0xF000) == 0xF000) {
            p++;  // a long parameter's low word
        }
    }
}

// Leaves only `keep`'s states in a relocated file, then only the animations and frames
// they use, numbered anew. Returns the end of the frames' data.
u8* Cut(AnimFileFormat_t* file, const std::vector<int>& keep) {
    AnimEmotStateList_t* states = file->states;
    u32 kept = 0;
    std::vector<int> anims(file->anims->count, -1);
    std::vector<AnimEmotAnimation_t*> used;
    for (u32 i = 0; i < states->count; i++) {
        bool wanted = false;
        for (int id : keep) {
            wanted = wanted || states->states[i].state == id;
        }
        if (!wanted) {
            continue;
        }
        AnimEmotStateDef_t& state = states->states[kept++];
        state = states->states[i];
        state.transitions->count = 0;  // (they name the file's own animations)
        for (u32 k = 0; k < state.anims->count; k++) {
            u16& index = state.anims->anims[k].animIndex;
            if (anims[index] < 0) {
                anims[index] = (int)used.size();
                used.push_back(file->anims->anims[index]);
            }
            index = (u16)anims[index];
        }
    }
    states->count = kept;
    file->anims->count = (u32)used.size();

    std::vector<int> frames(file->numFrames, -1);
    std::vector<int> old;
    for (u32 i = 0; i < used.size(); i++) {
        file->anims->anims[i] = used[i];
        EachFrame(used[i], [&](u16& frame) {
            if (frames[frame] < 0) {
                frames[frame] = (int)old.size();
                old.push_back(frame);
            }
            frame = (u16)frames[frame];
        });
    }
    // The frames' data and their table, which follows it, each moved to its front.
    u8* const first = file->frames[0];
    std::vector<u8> data;
    std::vector<u32> starts;
    for (int f : old) {
        starts.push_back((u32)data.size());
        // (the last one's end isn't in the table)
        u8* end = f + 1 < file->numFrames ? (u8*)file->frames[f + 1] : (u8*)(PTR32(u8)*)file->frames;
        data.insert(data.end(), (u8*)file->frames[f], end);
    }
    memcpy(first, data.data(), data.size());
    for (u32 i = 0; i < old.size(); i++) {
        file->frames[i] = first + starts[i];
    }
    file->numFrames = (u16)old.size();
    file->frames[file->numFrames] = first + data.size();
    return first + data.size();
}

}  // namespace

int AnimBorrow(int mission, int stage, const int* states, int num) {
    char path[0xB0];
    sprintf(path, "data/emt_%d_%d.emt", mission, stage);
    AnimFileFormat_t* file = (AnimFileFormat_t*)TLT_LoadFileNormal(path, NULL, 0x100);
    if (file == NULL) {
        return 0;
    }
    AnimFileRelocate(file, 0);
    std::vector<int> keep;
    for (int i = 0; i < num; i++) {
        if (g_AnimDB.GetStateCallbackID(states[i], file->objectType) == -1) {
            keep.push_back(states[i]);
        }
    }
    int added = 0;
    if (!keep.empty()) {
        u8* end = Cut(file, keep);
        added = (int)file->states->count;
        if (added > 0) {
            file->fileNum = kBorrowedFile;
            g_AnimDB.AddFile(file, NULL, end);
        }
        fprintf(stderr, "frontline: %d of %d animations borrowed from %d_%d, %d frames in %d KB\n", added,
                (int)keep.size(), mission, stage, file->numFrames, (int)((end - (u8*)file->frames[0]) / 1024));
    }
    TLT_CloseFile(file);
    return added;
}
