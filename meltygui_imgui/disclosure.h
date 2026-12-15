// A style holds tree nodes and collapsing headers open or shut: meltygui `style(expanded=...)`.
//
// Three values stay apart for one node:
// - displayed: what the style in force says (`force_open`), returned to the caller and drawn;
// - asked: what the app passed to SetNextItemOpen for this submission;
// - saved: the node's entry in its window's StateStorage, which a click writes.
// A held node is submitted with HELD (imgui_widgets.cpp, TreeNodeBehavior): no click, key or drag
// flips it, its arrow is drawn disabled, and its row still hovers and takes the clicks an app
// reads with IsItemClicked. Its saved entry is put back after the submission.
//
// An app that assigns the returned bit to its model and asks with it again (SetNextItemOpen every
// frame) would lose its choice to that echo. So the choice is kept beside the node (KEPT) from
// the first held submission, and given back as the ask of the first submission after the hold.
// An ask that differs from the last answer is the app's own edit and replaces the kept choice.
// Limit: an edit that equals the held direction cannot be told from the echo and is lost.
//
// Levers: HELD (the flag bit), KEPT (where a kept choice is stored).
#pragma once
#include "imgui.h"
#include "imgui_internal.h"

namespace meltygui {

const ImGuiTreeNodeFlags HELD = 1 << 20;    // read in imgui_widgets.cpp: keep both in step
const ImGuiID KEPT = 0x4b455054;            // xor on a node's id: its kept choice, 4 | last answer << 1 | choice

static int g_forced = -1;                   // the style in force: 1 open, 0 shut, -1 none
static int g_kept = 0;                      // kept choices not yet given back: 0 costs a submission nothing

// The style in force from here on. Returns the one before, for the caller to put back.
inline int force_open(int forced) {
    int before = g_forced;
    g_forced = forced;
    return before;
}

inline int forced_open() { return g_forced; }

inline void forget(ImGuiStorage* storage, ImGuiID key) {
    ImVector<ImGuiStorage::ImGuiStoragePair>& data = storage->Data;
    int low = 0, high = data.Size;
    while (low < high) {
        int middle = (low + high) / 2;
        if (data[middle].key < key) low = middle + 1; else high = middle;
    }
    if (low < data.Size && data[low].key == key)
        data.erase(data.Data + low);
}

inline bool submit(const char* label, bool* visible, ImGuiTreeNodeFlags flags, bool header) {
    if (!header)
        return ImGui::TreeNodeEx(label, flags);
    return visible ? ImGui::CollapsingHeader(label, visible, flags) : ImGui::CollapsingHeader(label, flags);
}

// TreeNodeEx or CollapsingHeader under the style in force.
inline bool disclose(const char* label, bool* visible, ImGuiTreeNodeFlags flags, bool header) {
    if (g_forced < 0 && g_kept == 0)
        return submit(label, visible, flags, header);
    ImGuiContext& g = *GImGui;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    // A leaf has no open state, a skipped window draws nothing and a hidden header returns before its id.
    if (window->SkipItems || (flags & ImGuiTreeNodeFlags_Leaf) || (header && visible && !*visible))
        return submit(label, visible, flags, header);
    const ImGuiID id = window->GetID(label);
    ImGuiStorage* storage = window->DC.StateStorage;
    const bool asked = (g.NextItemData.Flags & ImGuiNextItemDataFlags_HasOpen) != 0;
    const bool always = asked && (g.NextItemData.OpenCond & ImGuiCond_Always);
    const int kept = storage->GetInt(id ^ KEPT, 0);
    if (g_forced < 0) {
        if (kept) {
            // The hold is over. An ask that echoes the last answer gets the kept choice.
            if (always && g.NextItemData.OpenVal == (((kept >> 1) & 1) != 0))
                g.NextItemData.OpenVal = (kept & 1) != 0;
            forget(storage, id ^ KEPT);
            g_kept--;
        }
        return submit(label, visible, flags, header);
    }
    const int wanted = asked ? (g.NextItemData.OpenVal ? 1 : 0) : -1;
    int choice = storage->GetInt(id, -1);       // what the saved entry holds after the submission: -1 none
    if (always) {
        // The app's model is the choice. After the first held submission its ask is our answer
        // coming back, unless it differs from that answer.
        choice = wanted;
        if (kept && choice == ((kept >> 1) & 1))
            choice = kept & 1;
        if (!kept)
            g_kept++;
        storage->SetInt(id ^ KEPT, 4 | (g_forced << 1) | choice);
    } else if (choice < 0 && asked) {
        choice = wanted;                        // a first-use ask is where the node starts, as with no hold
    }
    g.NextItemData.Flags |= ImGuiNextItemDataFlags_HasOpen;
    g.NextItemData.OpenVal = g_forced != 0;
    g.NextItemData.OpenCond = ImGuiCond_Always;
    const bool open = submit(label, visible, flags | HELD, header);
    // The saved entry as it was: the submission wrote the forced value there.
    if (choice < 0)
        forget(storage, id);
    else
        storage->SetInt(id, choice);
    return open;
}

// What is kept of a node of the current window: saved (-1 none), kept choice (-1 none).
inline void disclosed(const char* label, int* saved, int* choice) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImGuiID id = window->GetID(label);
    ImGuiStorage* storage = window->DC.StateStorage;
    const int kept = storage->GetInt(id ^ KEPT, 0);
    *saved = storage->GetInt(id, -1);
    *choice = kept ? (kept & 1) : -1;
}

}  // namespace meltygui
