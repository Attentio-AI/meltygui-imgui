#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include "relative_style.h"
#include <stdexcept>
#include <vector>
#include <memory>
#include <algorithm>
#include <string>

// A draw buffer and a temporary local layout scope, never an ImGui context.
// The host owns NewFrame/Render and all widget/keyboard/text-edit state.
namespace meltygui {
struct RetainedCapture;
inline RetainedCapture*& capture_top() {
    static thread_local RetainedCapture* value = nullptr;
    return value;
}
inline ImVec2 shifted(ImVec2 p, ImVec2 delta) { return ImVec2(p.x + delta.x, p.y + delta.y); }
inline void shift_rect(ImRect& rect, ImVec2 delta) {
    rect.Min = shifted(rect.Min, delta); rect.Max = shifted(rect.Max, delta);
}
inline bool frame_active() { return ImGui::GetCurrentContext() && GImGui->WithinFrameScope; }

struct RetainedCapture {
    ImGuiContext* context;
    ImDrawList draw;
    ImGuiWindow* window = nullptr;
    ImDrawList* parent_draw = nullptr;
    RetainedCapture* parent = nullptr;
    ImGuiWindowTempData layout;
    ImVector<ImGuiID> ids;
    ImVec2 origin, position, size, size_full, content, content_ideal, scroll;
    ImRect work, parent_work, inner, inner_clip, clip, content_region;
    ImVec2 mouse, mouse_previous, clicks[5];
    bool skip = false;
    bool active = false;
    int window_depth = 0;
    std::vector<std::unique_ptr<ImDrawList>> child_draws;
    std::vector<ImGuiWindow*> handled_children;
    int child_draw_count = 0;
    std::vector<ImGuiWindow*> begun;    // child windows this capture detached itself, in frame `begun_frame`
    int begun_frame = -1;
    ImVec2 begun_origin;                // `origin` of that run: where those windows were left
    ImGuiStackSizes stack_sizes;
    ImGuiTable* table_at_begin = nullptr;
    ImGuiTabBar* tab_at_begin = nullptr;
    std::string scope_key;
    ImGuiID previous_alive = 0;
    ImGuiID child_active = 0;
    // The view's relative style (relative_style.h). `rule`, `tinted`, `tint`, `portal` and `base`
    // are told before each run (restyle); a null rule leaves the view as written.
    Style style;
    void* rule = nullptr;
    void* round = nullptr;      // the rule of corner radii, told with reround
    int rule_shape = 0, round_shape = 0;    // the arguments each names (relative_style.h: STYLE_ARGUMENTS)
    // The view's margin (relative_style.h: Sides), told with remargin: `edge` is its rule (borrowed)
    // or null for the fixed `edges`. A margin is around the view and around each item its body lays out.
    void* edge = nullptr;
    int edge_shape = 0;
    Sides edges = {0, 0, 0, 0};
    bool margined = false;
    Sides margin = {0, 0, 0, 0};    // this run's own margin: what `edge` made of the margin around
    Sides items = {0, 0, 0, 0};     // the margin around each item its body lays out now (margins changes it)
    Sides band = {0, 0, 0, 0};      // its margin beyond what the flow of the view around it gave it: kept clear inside its rectangle
    Sides reach = {0, 0, 0, 0};     // how far its rectangle is past the content of the view around it (right, bottom)
    Sides around = {0, 0, 0, 0};    // the margin of the view around it, and of the items where it was called (`flow`),
    Sides flow = {0, 0, 0, 0};      // as its last run inside that view found them
    // The view around it as surround was told it, for a run of this view alone: where it is, its
    // size, and what it keeps clear on the right and at the bottom.
    bool surrounded = false;
    ImVec2 above_origin, above_given, above_clear;
    ItemMargin margin_above;        // style_margin() of the capture this one runs in
    ImVec2 given;                   // the size its run began with
    ImVec2 measured;                // what end_view reported
    int paint_at = -1;              // the first vertex of its own background (paint), or none: it is not inset
    bool tinted = false, portal = false, based = false;
    Tone tint = {0, 0, 0};
    Tone base = {0, 0, 0};      // what the view's ground is drawn as, and painted behind the view
    Level ground = {};          // the level the view sits on, as its parent's run last found it
    ImVec2 sized;               // the size it was looked up with (a height that wraps: its first pixel row)
    bool grounded = false;
    bool styling = false;       // this run is styled
    Style* style_above = nullptr;
    size_t shape = 0;           // Style::shape of the last styled run
    bool moved = false;         // that run's levels were not the ones of the run before

    RetainedCapture(const char* key) : context(ImGui::GetCurrentContext()), draw(ImGui::GetDrawListSharedData()), scope_key(key) {
        if (!context) throw std::runtime_error("DrawCapture requires the host ImGui context");
    }
    ~RetainedCapture() {
        if (active && ImGui::GetCurrentContext() == context && capture_top() == this) end();
    }
    void nav_shift(ImVec2 screen_delta, ImVec2 relative_delta) {
        ImGuiContext& g = *context;
        shift_rect(g.NavScoringRect, screen_delta);
        for (int layer = 0; layer < ImGuiNavLayer_COUNT; ++layer)
            shift_rect(window->NavRectRel[layer], relative_delta);
        if (g.NavWindow == window) shift_rect(g.NavInitResultRectRel, relative_delta);
        ImGuiNavMoveResult* results[] = {&g.NavMoveResultLocal, &g.NavMoveResultLocalVisibleSet, &g.NavMoveResultOther};
        for (auto* result : results)
            if (result->Window == window) shift_rect(result->RectRel, relative_delta);
    }
    void begin(float width, float height, float x, float y) {
        if (active) throw std::runtime_error("Recursive capture of the same view");
        if (ImGui::GetCurrentContext() != context || !frame_active())
            throw std::runtime_error("DrawCapture must run inside its host's active frame");
        window = ImGui::GetCurrentWindow();
        parent = capture_top();
        origin = ImVec2(x, y);
        ImVec2 parent_origin = parent ? parent->origin : ImVec2(0, 0);
        ImVec2 delta(x - parent_origin.x, y - parent_origin.y);
        parent_draw = window->DrawList;
        window_depth = context->CurrentWindowStack.Size;
        stack_sizes.SetToCurrentState();
        table_at_begin = context->CurrentTable;
        tab_at_begin = context->CurrentTabBar;
        child_draw_count = 0;
        handled_children.clear();
        style_begin(delta, width, height);
        margin_above = style_margin();
        style_margin() = ItemMargin();
        margin = items = band = Sides{0, 0, 0, 0};
        given = ImVec2(width, height);
        paint_at = -1;
        hover_children(shifted(context->IO.MousePos, parent_origin));
        renew_children();
        previous_alive = context->ActiveIdIsAlive;
        child_active = 0;
        context->ActiveIdIsAlive = 0;
        layout = window->DC;
        ids = window->IDStack;
        position = window->Pos; size = window->Size; size_full = window->SizeFull;
        content = window->ContentSize; content_ideal = window->ContentSizeIdeal;
        scroll = window->Scroll; skip = window->SkipItems;
        work = window->WorkRect; parent_work = window->ParentWorkRect;
        inner = window->InnerRect; inner_clip = window->InnerClipRect;
        clip = window->ClipRect; content_region = window->ContentRegionRect;
        ImGuiIO& io = context->IO;
        mouse = io.MousePos; mouse_previous = io.MousePosPrev;
        io.MousePos = shifted(mouse, ImVec2(-delta.x, -delta.y));
        io.MousePosPrev = shifted(mouse_previous, ImVec2(-delta.x, -delta.y));
        for (int i = 0; i < 5; ++i) {
            clicks[i] = io.MouseClickedPos[i];
            io.MouseClickedPos[i] = shifted(clicks[i], ImVec2(-delta.x, -delta.y));
        }
        nav_shift(ImVec2(-delta.x, -delta.y), ImVec2(position.x - delta.x, position.y - delta.y));
        draw._ResetForNewFrame();
        draw.PushTextureID(io.Fonts->TexID);
        draw.PushClipRect(ImVec2(0, 0), ImVec2(width, height), false);
        if (styling && based) {
            // The base itself, behind all the view draws: not a shape of the view, so not styled.
            style_top() = nullptr;
            draw.AddRectFilled(ImVec2(0, 0), ImVec2(width, height), pack_tone(base, 0x7F000000u));
            style_top() = &style;
        }
        window->DrawList = &draw;
        window->Pos = ImVec2(0, 0);
        window->Size = window->SizeFull = ImVec2(width, height);
        window->ContentSize = window->ContentSizeIdeal = ImVec2(width, height);
        window->Scroll = ImVec2(0, 0);
        window->SkipItems = false;
        window->WorkRect = window->ParentWorkRect = window->InnerRect = window->InnerClipRect =
            window->ClipRect = window->ContentRegionRect = ImRect(0, 0, width, height);
        auto& dc = window->DC;
        dc.CursorPos = dc.CursorPosPrevLine = dc.CursorStartPos = dc.CursorMaxPos = dc.IdealMaxPos = ImVec2(0, 0);
        dc.CurrLineSize = dc.PrevLineSize = ImVec2(0, 0);
        dc.CurrLineTextBaseOffset = dc.PrevLineTextBaseOffset = 0;
        dc.Indent.x = dc.ColumnsOffset.x = dc.GroupOffset.x = 0;
        dc.ItemWidth = width * .65f;
        dc.TextWrapPos = -1;
        dc.LastItemId = 0; dc.LastItemStatusFlags = 0;
        dc.LastItemRect = dc.LastItemDisplayRect = ImRect();
        // Independent recapture must give widgets the same ID as nested capture.
        window->IDStack.resize(1);
        ImGui::PushID(scope_key.c_str());
        capture_top() = this;
        active = true;
    }
    // The view's style for this run. A view sits where its parent's last finished run seated it (seat).
    // In its first run that is not known yet: it takes the fill of its running parent that holds it,
    // of those drawn so far (a popup or floating window: where the parent sits), and a view with no
    // styled parent the window's background.
    void style_begin(ImVec2 place, float width, float height) {
        style_above = style_top();
        styling = rule != nullptr;
        if (styling) {
            sized = ImVec2(width, height >= 8192.0f ? 1.0f : height);
            RetainedCapture* above = parent && parent->styling ? parent : nullptr;
            if (above && portal) ground = above->style.levels[0];
            else if (above && !grounded) {
                const Style& held = above->style;
                ground = held.levels[held.under(place, ImVec2(place.x + sized.x, place.y + sized.y))];
            } else if (!grounded) {
                ImVec4 back = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
                Tone tone = tone_of_srgb(back.x, back.y, back.z);
                ground = {ImVec2(0, 0), ImVec2(0, 0), tone, tone};
            }
            grounded = true;
            // A base moves the ground itself: all the view draws follows it by its written offset.
            Level floor = ground;
            if (based) floor.styled = base;
            style.begin(rule, rule_shape, round, round_shape, floor);
            // The raster paints a tint as a sharp rectangle: its corners are no rule's.
            if (tinted) {
                void* turning = style.round;
                style.round = nullptr;
                style.add(ImVec2(-1e9f, -1e9f), ImVec2(1e9f, 1e9f), tint, Radii{0, 0, 0, 0});
                style.round = turning;
            }
        }
        style_top() = styling ? &style : nullptr;
    }
    void style_end() {
        style_top() = style_above;
        if (styling) {
            size_t now = style.shape();
            moved = now != shape;
            shape = now;
        }
    }
    // What the next run is styled with: the rule (borrowed, null for none), the view's own opaque
    // background as an extended sRGB colour, and whether the view floats over its parent.
    void restyle(void* rule_, int shape_, bool tinted_, float r, float g, float b, bool portal_) {
        rule = rule_; rule_shape = shape_; tinted = tinted_; portal = portal_;
        if (tinted) tint = tone_of_srgb(r, g, b);
    }
    // The rule of corner radii from the next run on (borrowed), or null: corners as written.
    void reround(void* rule_, int shape_) { round = rule_; round_shape = shape_; }
    // The rules of the shapes drawn from here on in the run that is drawing (both borrowed; a null
    // `round_` draws corners as written): a style pushed or popped inside the view's body. The next
    // run begins with the rules of restyle and reround again.
    void rules(void* rule_, int shape_, void* round_, int round_shape_) {
        if (!styling || !rule_) return;
        style.told(rule_, shape_, round_, round_shape_);
    }
    // The colour the view's ground is drawn as from the next run on (extended sRGB), or none.
    void rebase(bool based_, float r, float g, float b) {
        based = based_;
        if (based) base = tone_of_srgb(r, g, b);
    }
    // Seat `child`, now at (x, y) of this view, on the level this view's finished run has for it: its
    // own ground for one that floats, else the last fill drawn that holds the child. A child is drawn
    // over everything its parent draws, so this is known only once the parent has finished.
    // 0: the child was styled on that level. 1: it was not, and has not run in this frame.
    // 2: it was not, and has run in this frame.
    int seat(RetainedCapture& child, float x, float y) const {
        if (!child.grounded || style.levels.empty()) return 0;
        const Level& l = style.levels[child.portal ? 0 : style.under(ImVec2(x, y), ImVec2(x + child.sized.x, y + child.sized.y))];
        if (l.written == child.ground.written && l.styled == child.ground.styled) return 0;
        child.ground = l;
        return child.begun_frame == context->FrameCount ? 2 : 1;
    }
    // The view's own background as styled, in extended sRGB. False without one.
    bool tint_styled(float* out) const {
        if (!styling || !tinted || style.levels.size() < 2) return false;
        Tone s = srgb_of_tone(style.levels[1].styled);
        out[0] = s.r; out[1] = s.g; out[2] = s.b;
        return true;
    }
    // One retained view in a single call: the capture scope, the view's ID
    // scope and the group that measures its content.
    void begin_view(float width, float height, float x, float y, const char* label) {
        begin(width, height, x, y);
        ImGui::PushID(label);
        ImGui::BeginGroup();
        margin_enter();
    }
    // What a margin is now: a rule's answer for each side, with `parent` the margin around.
    Sides sides_of(void* rule_, int shape_, const Sides& fixed, const Sides& around_) {
        if (!rule_) return fixed;
        const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float out[4];
        rule_ask(style, rule_, shape_, style_mask(shape_), 4, &around_.l, none, out);
        return {fmaxf(out[0], 0.0f), fmaxf(out[1], 0.0f), fmaxf(out[2], 0.0f), fmaxf(out[3], 0.0f)};
    }
    // The room its body lays its items out in, and the margin between them.
    void lay(const Sides& now) {
        ImGuiWindowTempData& dc = window->DC;
        dc.CursorPos.x += now.l - items.l; dc.CursorPos.y += now.t - items.t;
        dc.Indent.x += now.l - items.l;
        window->WorkRect.Max.x -= now.r - items.r; window->ContentRegionRect.Max.x -= now.r - items.r;
        window->WorkRect.Max.y -= now.b - items.b; window->ContentRegionRect.Max.y -= now.b - items.b;
        items = now;
        style_margin() = items.none() ? ItemMargin() : ItemMargin{&items, window};
    }
    // The view's margin for this run, as its measuring group has begun. A view called in the flow
    // of a margin was placed by it (ImGui::ItemSize), so it keeps clear only what its own margin
    // is more (`band`). The flow gives no right or bottom edge to a view that fills: what reaches
    // past the content of the view around it is kept clear too (`reach`).
    void margin_enter() {
        if (parent) {
            around = parent->margin; flow = parent->items;
            surrounded = false;
            reaching(parent->origin, parent->given, ImVec2(parent->band.r + parent->reach.r + flow.r, parent->band.b + parent->reach.b + flow.b));
        } else if (surrounded) {
            reaching(above_origin, above_given, above_clear);
        }
        // A popup or a floating window is in no flow and has no place among the items around it:
        // its margin is the one around its own items.
        if (portal) flow = reach = Sides{0, 0, 0, 0};
        if (!margined && flow.none() && reach.none()) return;
        if (margined) margin = sides_of(edge, edge_shape, edges, around);
        if (!portal)
            band = {fmaxf(margin.l - flow.l, 0.0f), fmaxf(margin.t - flow.t, 0.0f), fmaxf(margin.r - flow.r, 0.0f), fmaxf(margin.b - flow.b, 0.0f)};
        Sides inset = {band.l, band.t, band.r + reach.r, band.b + reach.b};
        if (!inset.none()) {
            // Its own background, drawn by paint once the run has measured it: under all it draws.
            Style* styled = style_top();
            style_top() = nullptr;
            paint_at = draw.VtxBuffer.Size;
            draw.PrimReserve(6, 4);
            draw.PrimRect(ImVec2(0, 0), ImVec2(0, 0), 0);
            style_top() = styled;
            ImGuiWindowTempData& dc = window->DC;
            dc.CursorPos.x += inset.l; dc.CursorPos.y += inset.t;
            dc.Indent.x += inset.l;
            ImRect room(inset.l, inset.t, given.x - inset.r, given.y - inset.b);
            window->WorkRect = window->ParentWorkRect = window->ContentRegionRect = room;
        }
        lay(margin);
        window->DC.CursorStartPos = window->DC.CursorPosPrevLine = window->DC.CursorPos;
    }
    // How far this view's rectangle is past the content of the view around it, at `at` and as
    // large as `size`, which keeps `clear` on its right and at its bottom.
    void reaching(ImVec2 at, ImVec2 size, ImVec2 clear) {
        reach = {0, 0, clear.x <= 0.0f ? 0.0f : ImClamp(origin.x + given.x - (at.x + size.x - clear.x), 0.0f, clear.x),
                 clear.y <= 0.0f ? 0.0f : ImClamp(origin.y + given.y - (at.y + size.y - clear.y), 0.0f, clear.y)};
    }
    // The view this one is called in, for a run of this view alone (in a run inside that one,
    // margin_enter finds it): its margin now is the one around this view, and the one of the flow
    // this view was placed by, unless that was a pushed one.
    void surround(const RetainedCapture& above) {
        if (flow == around) flow = above.margin;
        around = above.margin;
        surrounded = true;
        above_origin = above.origin; above_given = above.given;
        above_clear = ImVec2(above.band.r + above.reach.r + flow.r, above.band.b + above.reach.b + flow.b);
    }
    // The margin of the runs from now on: a rule (borrowed) asked for each side, the fixed sides
    // when it is null, or none (`on` false).
    void remargin(void* rule_, int shape_, float l, float t, float r, float b, bool on) {
        edge = rule_; edge_shape = shape_; edges = {l, t, r, b}; margined = on;
    }
    // The margin around the items laid out from here on in the run that is drawing: a style pushed
    // or popped inside the view's body. The run's own margin is the one it began with.
    void margins(void* rule_, int shape_, float l, float t, float r, float b, bool on) {
        if (!active || capture_top() != this) return;
        Sides fixed = {l, t, r, b};
        bool own = on && margined && rule_ == edge && shape_ == edge_shape && fixed == edges;
        lay(!on ? Sides{0, 0, 0, 0} : own ? margin : sides_of(rule_, shape_, fixed, margin));
    }
    // The view's own background (extended sRGB and alpha), inside its margin: the raster paints a
    // view's whole rectangle, so one that is inset draws it here, after the run that measured it.
    // `wide` / `tall`: the view is as large as its content along that axis. False: it is not inset.
    bool paint(float r, float g, float b, float a, bool wide, bool tall) {
        if (paint_at < 0 || paint_at + 4 > draw.VtxBuffer.Size) return false;
        ImVec2 near(band.l, band.t);
        ImVec2 far((wide ? ImMin(measured.x, given.x) : given.x - reach.r) - band.r, (tall ? measured.y : given.y - reach.b) - band.b);
        ImU32 col = pack_tone(tone_of_srgb(r, g, b), (ImU32)(ImClamp(a, 0.0f, 1.0f) * 127.0f + 0.5f) << 24);
        ImDrawVert* corner = draw.VtxBuffer.Data + paint_at;
        corner[0].pos = near; corner[1].pos = ImVec2(far.x, near.y); corner[2].pos = far; corner[3].pos = ImVec2(near.x, far.y);
        for (int i = 0; i < 4; ++i) corner[i].col = col;
        return true;
    }
    // Close the group and ID scope and report the measured content size and
    // whether this view owns the live widget. With end_if_idle, a view without
    // a live widget also ends its capture here; the return value says whether
    // it did. Otherwise the caller reads item/input state and calls end().
    bool end_view(bool end_if_idle, float* width, float* height, bool* live) {
        if (!active || capture_top() != this || ImGui::GetCurrentContext() != context)
            throw std::runtime_error("Unbalanced DrawCapture scope");
        ImGui::EndGroup();
        ImGui::PopID();
        measured = ImGui::GetItemRectSize();
        // What it drew, and the margins after it: the last item's, and the view's own.
        if (measured.x > 0.0f) measured.x += items.r + band.r;
        if (measured.y > 0.0f) measured.y += items.b + band.b;
        *width = measured.x; *height = measured.y;
        *live = active_widget();
        if (end_if_idle && !*live) { end(); return true; }
        return false;
    }
    // The view did not run in the last frame, so its child windows were not active in it and NewFrame
    // did not look for the pointer in them: it found this capture's window, and no item in a child
    // would be hovered in this run (a press on a still pointer, the release after it). The pointer
    // (in the host's coordinates) is given to the innermost of them it is over, the later of two siblings.
    void hover_children(ImVec2 pointer) {
        if (begun.empty() || begun_frame >= context->FrameCount - 1 || context->HoveredWindow != window) return;
        ImVec2 moved(origin.x - begun_origin.x, origin.y - begun_origin.y);
        ImGuiWindow* over = nullptr;
        for (auto* child : begun) {
            if (child->Flags & ImGuiWindowFlags_NoMouseInputs) continue;
            ImRect rect = child->OuterRectClipped;
            shift_rect(rect, moved);
            if (rect.Contains(pointer) && (!over || !ImGui::IsWindowChildOf(over, child))) over = child;
        }
        if (over) context->HoveredWindow = context->HoveredWindowUnderMovingWindow = over;
    }
    // The view runs again in a frame it already ran in (alone for input, then under its resized
    // parent): its child windows were detached by that run. A second Begin would only append, at
    // the old size and shifted position, into a draw list no capture collects. Made new for this
    // frame, they are begun, sized and detached as in the first run.
    void renew_children() {
        if (begun_frame != context->FrameCount) { begun.clear(); return; }
        auto& listed = window->DC.ChildWindows;
        for (auto* child : begun) {
            child->LastFrameActive = context->FrameCount - 1;
            child->BeginCount = 0;      // as NewFrame leaves it: Begin asserts on it
            listed.find_erase(child);
        }
        begun.clear();
    }
    void detach_child(ImGuiWindow* child) {
        if (std::find(handled_children.begin(), handled_children.end(), child) != handled_children.end()) return;
        if (child->DrawList->IdxBuffer.Size) {
            if (child_draw_count == (int)child_draws.size())
                child_draws.emplace_back(new ImDrawList(ImGui::GetDrawListSharedData()));
            auto& copy = *child_draws[child_draw_count++];
            copy.CmdBuffer = child->DrawList->CmdBuffer;
            copy.IdxBuffer = child->DrawList->IdxBuffer;
            copy.VtxBuffer = child->DrawList->VtxBuffer;
            copy._PopUnusedDrawCmd();
            child->DrawList->_ResetForNewFrame();
        }
        child->Pos = shifted(child->Pos, origin);
        shift_rect(child->OuterRectClipped, origin);
        shift_rect(child->InnerRect, origin); shift_rect(child->InnerClipRect, origin);
        shift_rect(child->WorkRect, origin); shift_rect(child->ParentWorkRect, origin);
        shift_rect(child->ClipRect, origin); shift_rect(child->ContentRegionRect, origin);
        child->DC.CursorPos = shifted(child->DC.CursorPos, origin);
        child->DC.CursorPosPrevLine = shifted(child->DC.CursorPosPrevLine, origin);
        child->DC.CursorStartPos = shifted(child->DC.CursorStartPos, origin);
        child->DC.CursorMaxPos = shifted(child->DC.CursorMaxPos, origin);
        child->DC.IdealMaxPos = shifted(child->DC.IdealMaxPos, origin);
        for (auto* nested : child->DC.ChildWindows) detach_child(nested);
        handled_children.push_back(child);
        begun.push_back(child);
    }
    int draw_count() const { return 1 + child_draw_count; }
    bool active_widget() const {
        return active && context->ActiveId && context->ActiveIdIsAlive == context->ActiveId
            && child_active != context->ActiveId;
    }
    ImDrawList* draw_at(int index) {
        if (index == 0) return &draw;
        if (index < 1 || index > child_draw_count) throw std::out_of_range("capture draw list");
        return child_draws[index - 1].get();
    }
    void restore_stacks(const ImGuiStackSizes& sizes) {
        while (context->FontStack.Size > sizes.SizeOfFontStack) ImGui::PopFont();
        while (context->ColorStack.Size > sizes.SizeOfColorStack) ImGui::PopStyleColor();
        while (context->StyleVarStack.Size > sizes.SizeOfStyleVarStack) ImGui::PopStyleVar();
        while (context->FocusScopeStack.Size > sizes.SizeOfFocusScopeStack) ImGui::PopFocusScope();
        while (context->GroupStack.Size > sizes.SizeOfGroupStack) ImGui::EndGroup();
    }
    void end() {
        if (!active || capture_top() != this || ImGui::GetCurrentContext() != context)
            throw std::runtime_error("Unbalanced DrawCapture scope");
        while (context->CurrentTable && context->CurrentTable != table_at_begin) ImGui::EndTable();
        while (context->CurrentTabBar && context->CurrentTabBar != tab_at_begin) ImGui::EndTabBar();
        while (context->CurrentWindowStack.Size > window_depth) {
            restore_stacks(context->CurrentWindow->DC.StackSizesOnBegin);
            if (context->CurrentWindow->Flags & ImGuiWindowFlags_ChildWindow) ImGui::EndChild();
            else ImGui::End();
        }
        restore_stacks(stack_sizes);
        style_margin() = margin_above;
        if (parent && context->ActiveId && context->ActiveIdIsAlive == context->ActiveId)
            parent->child_active = context->ActiveId;
        if (!context->ActiveIdIsAlive && previous_alive == context->ActiveId)
            context->ActiveIdIsAlive = previous_alive;
        begun_frame = context->FrameCount; begun_origin = origin;
        for (int i = layout.ChildWindows.Size; i < window->DC.ChildWindows.Size; ++i)
            detach_child(window->DC.ChildWindows[i]);
        if (parent) parent->handled_children.insert(parent->handled_children.end(), handled_children.begin(), handled_children.end());
        // Child windows remain part of the host frame's navigation/window tree.
        layout.ChildWindows = window->DC.ChildWindows;
        draw.PopClipRect();
        draw.PopTextureID();
        draw._PopUnusedDrawCmd();
        ImVec2 parent_origin = parent ? parent->origin : ImVec2(0, 0);
        ImVec2 delta(origin.x - parent_origin.x, origin.y - parent_origin.y);
        nav_shift(delta, ImVec2(delta.x - position.x, delta.y - position.y));
        auto& io = context->IO;
        io.MousePos = mouse; io.MousePosPrev = mouse_previous;
        for (int i = 0; i < 5; ++i) io.MouseClickedPos[i] = clicks[i];
        // Keep global navigation item counts, but restore the parent's layout.
        int nav_mask = window->DC.NavLayerActiveMaskNext;
        int regular = window->DC.FocusCounterRegular, tab = window->DC.FocusCounterTabStop;
        window->DrawList = parent_draw;
        window->DC = layout;
        window->DC.NavLayerActiveMaskNext |= nav_mask;
        window->DC.FocusCounterRegular = regular;
        window->DC.FocusCounterTabStop = tab;
        window->IDStack = ids;
        window->Pos = position; window->Size = size; window->SizeFull = size_full;
        window->ContentSize = content; window->ContentSizeIdeal = content_ideal;
        window->Scroll = scroll; window->SkipItems = skip;
        window->WorkRect = work; window->ParentWorkRect = parent_work;
        window->InnerRect = inner; window->InnerClipRect = inner_clip;
        window->ClipRect = clip; window->ContentRegionRect = content_region;
        capture_top() = parent;
        active = false;
        style_end();
    }
};
}
