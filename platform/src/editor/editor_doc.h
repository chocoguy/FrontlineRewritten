// The level editor's document: one stage's overlay as it's being edited
// (overlay.h), with undo, saving, and what the game has applied. On the
// display thread. FRONTLINE_EDITOR builds only.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "frontline/editor.h"
#include "overlay.h"

namespace frontline::editor {

class Document {
public:
    int mission = -1, stage = -1;

    // The stage's file, read again (what the game loaded at its last start).
    void Load(int mission, int stage);
    // Writes the file (or removes it when there's nothing left in it).
    bool Save();

    // The edit of a placed object as the frame has it: a disc record's, or
    // the clone it is (NativeEditorPlaced::clone). Null if it has none.
    const overlay::Edit* FindFor(const NativeEditorPlaced& placed) const;
    const overlay::Edit* Find(int record) const;  // a disc record's
    // The placed object's edit, made (with the record's identity) if a disc
    // record has none yet.
    overlay::Edit& EditFor(const NativeEditorPlaced& placed);
    void Revert(int record);  // a disc record's edits
    void RevertAll();         // back to the file

    // Clones, by ordinal (their place among the file's clones; a removed one
    // keeps its place, marked deleted, so the others keep theirs).
    int AddClone(const NativeEditorPlaced& source, const float position[3], const float orientation[4]);
    int NumClones() const { return (int)m_state.clones.size(); }
    overlay::Edit* Clone(int ordinal);
    const overlay::Edit* Clone(int ordinal) const;

    // A placed soldier's hand-set rank (the "ranks" block): its name
    // (contractor, grunt, guard, nco, officer), or "" for the rules' choice.
    // Setting "" removes it. Applies on Apply, as edits do.
    std::string RankFor(const NativeEditorPlaced& placed) const;
    void SetRank(const NativeEditorPlaced& placed, const std::string& rank);

    // A placed soldier's own lines (the "speech" block), null if he has
    // none. SpeechEdit makes his entry (with his identity, as ranks name
    // him); an entry left with no lines and no voice is dropped by
    // PruneSpeech. Applies on Apply, as edits do.
    const overlay::SpeechEntry* SpeechFor(const NativeEditorPlaced& placed) const;
    overlay::SpeechEntry* SpeechEdit(const NativeEditorPlaced& placed);
    void PruneSpeech();
    const std::vector<overlay::SpeechEntry>& SpeechEntries() const { return m_state.speech; }

    // The sets of patches and insignia a placed soldier wears by hand (the
    // "insignia" block), on top of what the rules give him. An empty list takes
    // his entry out. Applies on Apply, as edits do.
    const std::vector<std::string>& InsigniaFor(const NativeEditorPlaced& placed) const;
    void SetInsignia(const NativeEditorPlaced& placed, const std::vector<std::string>& wear);

    // The stage's cap on soldiers alive at once (0: the level's own).
    int MaxActiveSoldiers() const { return m_state.maxActiveSoldiers; }
    void SetMaxActiveSoldiers(int max) { m_state.maxActiveSoldiers = max; }

    // The stage's lighting (day/night). Changes preview at once
    // (LightingChanged); the light volume tint needs a restart.
    const overlay::Lighting& Lighting() const { return m_state.lighting; }
    overlay::Lighting& EditLighting() { return m_state.lighting; }
    // What the stage borrows from other stages (the "imports" block; I7).
    // Changes apply on Apply, as edits do.
    const std::vector<overlay::Import>& Imports() const { return m_state.imports; }
    std::vector<overlay::Import>& EditImports() { return m_state.imports; }

    // The variant this document is ("", "night" or "day"), as overlay::Variant() was
    // when it was loaded. A variant's file has its lighting and nothing else: the
    // rest is the plain file's, and saving a variant saves its changes there.
    const std::string& Variant() const { return m_variant; }

    // Undo: call before a change. Changes with the same nonzero `key` in a
    // row (one drag, one field being typed in) undo as one.
    void Checkpoint(uint32_t key = 0);
    bool Undo();
    bool Redo();
    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }

    int Count() const;     // edited records and clones (not counting removed clones)
    bool Dirty() const;    // differs from the file
    bool Pending() const;  // differs from what the game applied at the stage's start
    // The game restarted the stage: what it applied is the file as it is now.
    void MarkApplied();

    const std::string& Path() const { return m_path; }  // the plain file
    // The one the lighting is in.
    const std::string& LightingPath() const { return m_variant.empty() ? m_path : m_variantPath; }
    std::string status;  // the last save's, load's or error's message

private:
    struct State {
        std::map<int, overlay::Edit> edits;
        std::vector<overlay::Edit> clones;
        int maxActiveSoldiers = 0;
        overlay::Lighting lighting;
        std::vector<overlay::Import> imports;
        std::vector<overlay::RankEntry> ranks;  // the "ranks" block (RankFor, SetRank)
        std::vector<std::string> rankBranches;
        std::vector<overlay::SpeechEntry> speech;  // the "speech" block (SpeechFor, SpeechEdit)
        std::vector<overlay::InsigniaEntry> insignia;  // the "insignia" block (InsigniaFor, SetInsignia)
    };
    static bool Same(const State& a, const State& b);
    bool SaveVariant();

    State m_state, m_saved, m_applied;
    // Each record's identity as the editor first saw it (class, disc position),
    // kept after a revert: a moved record's live position isn't its identity.
    struct Identity {
        uint32_t classCRC;
        float at[3];
    };
    std::map<int, Identity> m_identity;
    // A placed object's identity for the "ranks" block: the record (or the
    // clone's ordinal), its class and its disc position (a clone's source's).
    bool RankIdentity(const NativeEditorPlaced& p, overlay::RankEntry* out) const;
    std::vector<State> m_undo, m_redo;
    uint32_t m_lastKey = 0;
    std::string m_path, m_variantPath;
    std::string m_variant;
    overlay::Lighting m_plainLighting;  // the plain file's, while the state's is a variant's
    std::string m_stamp, m_plainStamp;  // (kept as they were read)
};

// soldier-types.json, the composed soldier types every stage can import by
// name (overlay.h). One for the whole editor; saved by itself (a stage uses
// a type once its overlay imports it, and the game reads the file at boot).
class TypesDocument {
public:
    std::vector<overlay::SoldierTypeText> types;
    std::string status;

    void Load();  // the file as it is now (an empty list without one)
    bool Save();
    bool Dirty() const { return !(types == m_saved); }
    bool Pending() const { return !(m_saved == m_applied); }  // saved since the game last read it
    void MarkApplied() { m_applied = m_saved; }
    const std::string& Path() const { return m_path; }
    // The saved type of that name (what Apply would give the game), or null.
    const overlay::SoldierTypeText* Saved(const std::string& name) const;

private:
    std::vector<overlay::SoldierTypeText> m_saved, m_applied;
    std::string m_path;
};
TypesDocument& Types();

// The document of stage <mission>_<stage> in the variant the Time of day
// setting asks for, loaded the first time it's asked for. Documents of other
// stages and variants stay, unsaved changes included. A variant's document
// starts as a copy of the plain file while the stage has no file of that
// variant: saving it makes one.
Document& DocumentFor(int mission, int stage);

// Every document: after a reboot, each is marked applied.
void ForEachDocument(void (*fn)(Document&));

bool SameEdit(const overlay::Edit& a, const overlay::Edit& b);

}  // namespace frontline::editor
