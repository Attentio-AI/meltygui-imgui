#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include "relative_style.h"
#include "visual_paint.h"
#include "layout.h"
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
// Move what ImGui keeps of where a window is by `delta`: where it is hit and where its items go.
inline void shift_window(ImGuiWindow* moved, ImVec2 delta) {
    moved->Pos = shifted(moved->Pos, delta);
    shift_rect(moved->OuterRectClipped, delta);
    shift_rect(moved->InnerRect, delta); shift_rect(moved->InnerClipRect, delta);
    shift_rect(moved->WorkRect, delta); shift_rect(moved->ParentWorkRect, delta);
    shift_rect(moved->ClipRect, delta); shift_rect(moved->ContentRegionRect, delta);
    moved->DC.CursorPos = shifted(moved->DC.CursorPos, delta);
    moved->DC.CursorPosPrevLine = shifted(moved->DC.CursorPosPrevLine, delta);
    moved->DC.CursorStartPos = shifted(moved->DC.CursorStartPos, delta);
    moved->DC.CursorMaxPos = shifted(moved->DC.CursorMaxPos, delta);
    moved->DC.IdealMaxPos = shifted(moved->DC.IdealMaxPos, delta);
}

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
    struct Placement { ImVec2 at; ImRect clip; };
    Placement painted;
    Style::Pointer local_mouse;
    bool in_child = false;
    RetainedCapture* host = nullptr;  // outermost active capture, with the original host samples
    ImVec2 screen, screen_work;         // where the surface starts for ImGui, as the run began
    bool skip = false;
    bool active = false;
    int window_depth = 0;
    std::vector<std::unique_ptr<ImDrawList>> child_draws;
    std::vector<ImGuiWindow*> handled_children;
    int child_draw_count = 0;
    std::vector<ImGuiWindow*> begun;    // child windows this capture detached itself, in frame `begun_frame`
    int begun_frame = -1;
    ImVec2 begun_origin;                // where those windows were left on screen
    // Windows ImGui owns that the view's body began (a combo's list, a popup, a tooltip): ImGui
    // draws them over the frame, in each frame the view runs in. As a run ends they are left where
    // the view is on the host (floats), and the next run finds them where its body put them
    // (land_windows). `floating` is what the host reads: it keeps running a view that has one, and
    // gives it the pointer over them (floats_at).
    std::vector<ImGuiWindow*> floated;
    ImVec2 floated_by;                  // how far that run moved them
    int windows_at_begin = 0;           // how many windows ImGui had begun in the frame as the run began
    int floating = 0;                   // the run's FLOATS_* bits: 0 when it began none
    enum { FLOATS_SOME = 1, FLOATS_NEXT_FRAME = 2, FLOATS_HOVERED = 4 };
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
    std::unique_ptr<visual::Paint> painted_groups;
    ImGuiWindow* measuring = nullptr;
    Sides row_margin = {};
    std::unique_ptr<visual::Paint::Batch> measured_groups;  // original geometry for live rule changes
    bool inspect = false;
    void* round = nullptr;      // the rule of corner radii, told with reround
    int rule_shape = 0, round_shape = 0;    // the arguments each names (relative_style.h: STYLE_ARGUMENTS)
    // The width of outlines, told with reoutline: a rule (borrowed), or the fixed `outline_width`
    // when it is null. `outlining` false: as written.
    void* outline = nullptr;
    int outline_shape = 0;
    float outline_width = 0.0f;
    bool outlining = false;
    // The view's margin (relative_style.h: Sides), told with remargin: `edge` is its rule (borrowed)
    // or null for the fixed `edges`. A margin is around the view and around each item its body lays out.
    void* edge = nullptr;
    int edge_shape = 0;
    bool edge_stops = false;
    Sides edges = {0, 0, 0, 0};
    bool margined = false;
    bool scoped = false;  // Melty lays the perimeter out once, in the caller.
    ImVec2 caller_spacing, saved_spacing;
    bool has_spacing = false;
    Sides inherited = {}, perimeter = {};  // outer edges at entry and in the current block
    int placed_axes = 0;  // axes already moved by the caller, x=1 and y=2
    Sides margin = {0, 0, 0, 0};    // this run's own margin: what `edge` made of the margin around
    Sides chain = {0, 0, 0, 0};     // the margin what is in it sees around itself: its own, or the one around when it took none
    MarginDepth deep, above_deep;   // margins inside this view and inside its parent
    Sides items = {0, 0, 0, 0};     // the margin around each item its body lays out now (margins changes it)
    Sides band = {0, 0, 0, 0};      // its margin beyond what the flow of the view around it gave it: kept clear inside its rectangle
    Sides reach = {0, 0, 0, 0};     // how far its rectangle is past the content of the view around it (right, bottom)
    Sides around = {0, 0, 0, 0};    // the margin of the view around it, and of the items where it was called (`flow`),
    Sides flow = {0, 0, 0, 0};      // as its last run inside that view found them
    // The view around it as surround was told it, for a run of this view alone: where it is, its
    // size, and what it keeps clear on the right and at the bottom.
    bool surrounded = false;
    ImVec2 above_origin, above_given, above_clear;
    Sides remaining = {};          // item spacing on the axis still owned by ImGui
    ItemMargin margin_above;        // style_margin() of the capture this one runs in
    std::vector<ItemHit> hits;     // interactive items of the last overlapping flow
    ImVec2 given;                   // the size its run began with
    ImVec2 measured;                // what end_view reported
    int paint_at = -1;              // the first vertex of its own background (paint), or none: it is not inset
    bool tinted = false, portal = false, based = false;
    Tone tint = {0, 0, 0};
    Tone base = {0, 0, 0};      // what the view's ground is drawn as, and painted behind the view
    Level ground = {};          // the level the view sits on, as its parent's run last found it
    int seat_at = -1;           // which of its parent's levels that is (seat, or its first run)
    FontLevel ground_font;      // the font of the fill under the child, also for solo runs
    ImVec2 sized;               // the size it was looked up with (a height that wraps: its first pixel row)
    bool grounded = false;
    bool styling = false;       // this run is styled
    Style* style_above = nullptr;
    // The view's font (relative_style.h: FontRun), told with refont: the rules of its size,
    // weight, family and place. A run under them begins with the font they make of the one
    // around the view, and asks them again for each font its body pushes.
    FontRun fonts;
    bool font_on = false;               // the runs from now on have a font of their own
    FontRules font_by;
    int font_overrides = 0;          // local rules over the font of a containing fill
    bool font_placed = false;           // the view's place on the stops is `font_place`, not one stop on
    float font_place = 0.0f;
    bool fonted = false;                // the run that is drawing styles its fonts: `fonts` holds them
    bool font_pushed = false;           // and began with the view's own
    FontRun* font_above = nullptr;
    ImFont* font_before = nullptr;      // the font ImGui had as the run began
    // The font around the view, for a run of it alone: as its last run inside the view it is
    // called in found it (`font_seen`), and before any such run that view's own (`font_beside`,
    // told with refont). Sizes and weights, not fonts: an atlas is baked again between runs.
    FontLevel font_seen, font_beside, font_own;
    bool font_saw = false, font_besides = false;
    size_t shape = 0;           // Style::shape of the last styled run
    bool moved = false;         // that run's levels were not the ones of the run before
    // The view's effects (relative_style.h: Look), told with relook: for its own ground and for the
    // fills of its runs. `looks_run`: those told while the run draws (looks), kept until the next.
    Look look_own;
    bool look_on = false;
    std::deque<Look> looks_run;
    // Its own ground under effects: the first of its rows (or -1), and the first vertex of each
    // quad under it. The view draws that ground itself (margin_enter reserves it, paint places it).
    int tint_rows = -1;
    std::vector<int> tint_under;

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
        if (parent) in_child = parent_draw != &parent->draw;
        else if (!above) in_child = false;
        window_depth = context->CurrentWindowStack.Size;
        style.reads.begin();
        font_begin();       // before the stacks are counted: the view's font is not its body's to pop
        stack_sizes.SetToCurrentState();
        // A cached body may run without its caller's pushed ItemSpacing.
        saved_spacing = context->Style.ItemSpacing;
        if (parent && scoped) {
            caller_spacing = saved_spacing;
            has_spacing = true;
        } else if (has_spacing) {
            context->Style.ItemSpacing = caller_spacing;
        }
        table_at_begin = context->CurrentTable;
        tab_at_begin = context->CurrentTabBar;
        child_draw_count = 0;
        handled_children.clear();
        measuring = nullptr;
        style_begin(delta, width, height);
        inspect = false;
        margin_above = style_margin();
        style_margin() = ItemMargin();
        margin = items = band = chain = Sides{0, 0, 0, 0};
        inherited = perimeter = {};
        outset = ImVec4();
        deferred = false;
        given = ImVec2(width, height);
        paint_at = -1;
        host = parent ? parent->host : this;
        painted = placement(parent ? parent : above);
        hover_children(parent ? host->mouse : context->IO.MousePos);
        renew_children();
        land_windows();
        windows_at_begin = context->WindowsActiveCount;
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
        for (int i = 0; i < 5; ++i) clicks[i] = io.MouseClickedPos[i];
        map_input(io);
        // The surface, seen from the view like the pointer: ImGui fits a window it owns (a combo's
        // list, a popup, a tooltip) inside it, and opens one the other way that would leave it.
        // ImGui's own two draw lists take the surface's rectangle when a frame first asks for them:
        // that is asked here, before it moves.
        ImGui::GetBackgroundDrawList(); ImGui::GetForegroundDrawList();
        ImGuiViewportP* surface = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
        screen = surface->Pos; screen_work = surface->WorkPos;
        surface->Pos = shifted(screen, ImVec2(-delta.x, -delta.y));
        surface->WorkPos = shifted(screen_work, ImVec2(-delta.x, -delta.y));
        laid = false;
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
        if (auto* tape = layout::recording()) tape->capture(window);
        active = true;
    }
    // The view's style for this run. A view sits where its parent's last finished run seated it (seat).
    // In its first run that is not known yet: it takes the fill of its running parent that holds it,
    // of those drawn so far (a popup or floating window: where the parent sits), and a view with no
    // styled parent the window's background.
    void style_begin(ImVec2 place, float width, float height, bool block = false) {
        if (!block) {
            style_above = style_top();
            style.canvas = &draw;
            style.separate = false;
            style.alternate = nullptr;
        }
        style.letters = fonted && fonts.by.steps() ? &fonts : nullptr;
        styling = block || rule != nullptr || margined || style.letters;
        if (styling) {
            sized = ImVec2(width, height >= 8192.0f ? 1.0f : height);
            RetainedCapture* above = parent && parent->styling ? parent : nullptr;
            if (above && (portal || !grounded)) {
                const Style& held = above->style;
                const int at = portal ? 0 : held.under(place, ImVec2(place.x + sized.x, place.y + sized.y));
                ground = held.levels[at];
                ground_font = held.font_at(at);
                seat_at = at;
            } else if (above) {
                // Its parent is running again and has drawn the fill it was seated on: taken as this
                // run draws it, so a parent whose fills changed costs the view one run, not a second
                // one after seat. A fill drawn after the view is still seat's to find.
                const Style& held = above->style;
                const int at = held.under(place, ImVec2(place.x + sized.x, place.y + sized.y));
                // A block can first activate styling partway through its caller.
                // The caller's own tint then appears on the next full capture.
                if ((at == seat_at || (seat_at == 0 && at == 1 && above->tinted)) && at < (int)held.levels.size()) {
                    seat_at = at;
                    ground = held.levels[at];
                    ground_font = held.font_at(at);
                }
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
            style.layered = layered;
            if (layered) { style.tones = tones; style.rounds = rounds; style.strokes = strokes; style.inks = inks; style.marks = marks; }
            if (style.letters && ground_font.family >= 0) {
                // Inherited rules have already stepped on the fill. Only local rules
                // start anew here, with the fill as their parent.
                int which = font_overrides;
                if (font_placed) which |= FONT_PLACED;
                if (font_by.sizes.given || (font_placed && font_by.sizes.stops)) which |= FONT_SIZE;
                if (font_by.weights.given || (font_placed && font_by.weights.stops)) which |= FONT_WEIGHT;
                if (font_by.faces.given || (font_placed && font_by.faces.stops)) which |= FONT_FACE;
                // Under layers the fill's font continues: only the layers it is not under yet are asked.
                if (font_by.layered) which |= FONT_SIZE | FONT_WEIGHT;
                style.type.push_back(which ? fonts.entered(font_by, ground_font, which, font_place) : ground_font);
            }
            style.outlines(outline, outline_shape, outline_width, outlining);
            style.whole = sized;
            style.wraps = height >= 8192.0f;
            style.look = look_on ? &look_own : nullptr;
            // The raster paints a tint as a sharp rectangle: its corners are no rule's.
            if (tinted) {
                void* turning = style.round;
                Slots turns;
                style.round = nullptr;
                turns.swap(style.rounds);
                style.add(ImVec2(-1e9f, -1e9f), ImVec2(1e9f, 1e9f), tint, Radii{0, 0, 0, 0});
                style.round = turning;
                turns.swap(style.rounds);
            }
        }
        if (!styling && !style.rows.empty()) { style.look = nullptr; style.rows.clear(); style.row_of.clear(); }
        if (!looks_run.empty()) looks_run.clear();
        tint_rows = -1;
        style_top() = styling ? &style : nullptr;
    }
    // The effects of the runs from now on (borrowed rules), or none (`on` false).
    void relook(const Look& look, bool on) { look_own = look; look_on = on; }
    // The effects of the levels drawn from here on in the run that is drawing: `told` (how 1),
    // none (2), or the ones the run began with (0). A style pushed or popped in the view's body.
    void looks(const Look& told, int how) {
        if (!styling) return;
        if (how == 0) style.look = look_on ? &look_own : nullptr;
        else if (how == 2) style.look = nullptr;
        else { looks_run.push_back(told); style.look = &looks_run.back(); }
    }
    // The effects told `at`th in this run are those of the levels drawn from here on: a block that
    // opens again in one run (one around each of many fills) is told by its place, with nothing copied.
    void looks_again(int at) {
        if (styling && at >= 0 && at < (int)looks_run.size()) style.look = &looks_run[at];
    }
    // The rules of the values of the last run's effects are asked again (Style::retone).
    bool retone() { return styling && !active && style.retone(); }
    int row_count() const { return (int)style.rows.size(); }
    const LookRow* row_at(int at) const { return &style.rows[at]; }
    // The view's own ground is a level of its effects: what is under it and the ground itself are
    // written first, under all the view draws, and placed once the run has measured the view (paint).
    void ground_reserve() {
        Style* styled = style_top();
        style_top() = nullptr;
        const ImVec2 none(0, 0);
        tint_under.clear();
        tint_rows = style.look_rows(1, none, none, Radii{0, 0, 0, 0});
        bool inside = false;
        for (int part = 0; tint_rows >= 0 && part < (int)style.look->parts.size(); ++part) {
            LookRow& row = style.rows[tint_rows + part];
            draw.PushTextureID(look_tag(&row));
            if (!(row.flags & LOOK_UNDER)) { inside = true; break; }
            row.flags |= LOOK_GROUND;
            tint_under.push_back(draw.VtxBuffer.Size);
            draw.PrimReserve(6, 4);
            draw.PrimRect(none, none, 0);
            draw.PopTextureID();
        }
        paint_at = draw.VtxBuffer.Size;
        draw.PrimReserve(6, 4);
        draw.PrimRect(none, none, 0);
        if (inside) draw.PopTextureID();
        style_top() = styled;
    }
    // The view's font for this run: what its rules make of the font around it. Inside the run of
    // the view it is called in that is the font in force there; alone, the one that run found.
    // While the styled font is not baked the run draws with the one around it.
    void font_begin() {
        font_above = font_top();
        font_top() = nullptr;
        fonted = font_pushed = false;
        if (!font_on) {
            // No rule: its fonts are as written. Alone, it still begins with the font that was
            // around its call (font_around): ImGui has the host's there, not the caller's.
            if (!parent && font_saw && font_seen.family >= 0) {
                ImFont* was = font_for(font_seen.faced, font_seen.sized, font_seen.weighted);
                if (was && was != context->Font) {
                    font_before = context->Font;
                    context->FontStack.push_back(was);
                    ImGui::SetCurrentFont(was);
                    font_pushed = true;
                }
            }
            return;
        }
        ImFont* current = context->Font;
        FontLevel around;
        if (parent) {
            around = parent->fonted ? parent->fonts.levels.back() : font_level(current);
            font_seen = around; font_saw = true;
        } else if (font_saw || font_besides) {
            around = font_saw ? font_seen : font_beside;
            if (around.family < 0) around = font_level(current);
            if (ImFont* was = font_for(around.faced, around.sized, around.weighted)) current = was;
        } else around = font_level(current);
        fonts.begin(font_by, around, &style);
        ImFont* own = fonts.enter(font_placed ? FONT_VIEW | FONT_PLACED : FONT_VIEW, current, font_place);
        fonts.floor = 2;
        font_own = fonts.levels.back();
        font_before = context->Font;
        context->FontStack.push_back(own);
        ImGui::SetCurrentFont(own);
        font_top() = &fonts;
        fonted = font_pushed = true;
    }
    void font_end() {
        font_top() = font_above;
        if (font_pushed) {
            context->FontStack.pop_back();
            ImGui::SetCurrentFont(font_before);
        }
        fonted = font_pushed = false;
    }
    // The rules of the runs from now on (each borrowed), or none (`on` false): fonts as written.
    // `above` is the view this one is called in, when it has a font of its own.
    // `placed`: the view's own text is at `place` on the stops (they are written above it, or
    // its style gives the place as a number).
    void refont(const FontRules& by, bool on, const RetainedCapture* above, bool placed, float place) {
        if (on && by.steps()) {
            // On a solo run keep the rule comparison made at the call site. A block
            // around the child may already have closed.
            if (!font_on || !above || above->active) {
                const FontRules& outer = above && above->fonted ? above->fonts.by : above ? above->font_by : by;
                font_overrides = 0;
                if (by.sizes.rule != outer.sizes.rule) font_overrides |= FONT_SIZE;
                if (by.weights.rule != outer.weights.rule) font_overrides |= FONT_WEIGHT;
                if (by.faces.rule != outer.faces.rule) font_overrides |= FONT_FACE;
                if (by.places.rule != outer.places.rule) font_overrides |= FONT_PLACE;
            }
        }
        font_by = by; font_on = on; font_placed = placed; font_place = place;
        font_besides = above && above->font_on;
        if (font_besides) font_beside = above->font_own;
    }
    // The font in force where the view is called, by its number (font_here): what a run of the
    // view alone begins with, and a run its caller starts outside any view. A host tells it when
    // that font is another one, and runs the view again then.
    void font_around(unsigned token) {
        FontLevel level;
        if (font_of(token, level)) { font_seen = level; font_saw = true; }
    }
    // The rules of the fonts that come into force from here on in the run that is drawing: a
    // style pushed or popped inside the view's body. A run without a font of its own takes them
    // from here, over the font ImGui has, until they are none again.
    void font_rules(const FontRules& by, bool on) {
        if (!active || capture_top() != this) return;
        if (fonted) {
            fonts.by = by;
            if (!on && !font_pushed && (int)fonts.levels.size() <= fonts.floor) { font_top() = font_above; fonted = false; }
        } else if (on) {
            fonts.begin(by, font_level(context->Font), &style);
            font_top() = &fonts;
            fonted = true;
        }
        style.last_parent = -1;
        style.letters = on && by.steps() ? &fonts : nullptr;
        if (style.letters && !styling) start_block();
    }
    // A pushed font or margin may be the first style this view encounters.
    void start_block() {
        const ImVec2 outer = parent ? parent->origin : ImVec2();
        style_begin(ImVec2(origin.x - outer.x, origin.y - outer.y), given.x, given.y, true);
        for (Level& level : style.levels) level.edge = chain;
        style.inner = deep;
    }
    // A style block opens: a font comes into force that no code pushed. `which`: what the block
    // gives (relative_style.h: FONT_SIZE and the others), `place` its place with FONT_PLACED.
    // Pushed as the code's own are, so it ends with font_close, or with the run.
    void font_open(int which, float place) {
        if (!fonted || !active || capture_top() != this) return;
        fonts.blocks.push_back({(int)style.levels.size(), which, place, fonts.by});
        ImFont* opened = fonts.enter(which, context->Font, place);
        font_top() = nullptr;
        ImGui::PushFont(opened);
        font_top() = &fonts;
    }
    void font_close() {
        if (fonted && active && capture_top() == this && context->FontStack.Size > stack_sizes.SizeOfFontStack) {
            ImGui::PopFont();
            if (!fonts.blocks.empty()) fonts.blocks.pop_back();
        }
    }
    void style_end() {
        style.reads.body = style.reads.held.size();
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
    // The width of outlines from the next run on: a rule (borrowed), the fixed `width` when it is
    // null, or as written (`on` false).
    void reoutline(void* rule_, int shape_, float width, bool on) {
        outline = rule_; outline_shape = shape_; outline_width = width; outlining = on;
    }
    // The rules of the shapes drawn from here on in the run that is drawing (all borrowed; a null
    // `round_` draws corners as written, `outlining_` false outlines): a style pushed or popped
    // inside the view's body. The next run begins with the rules of restyle, reround and reoutline again.
    void rules(void* rule_, int shape_, void* round_, int round_shape_, void* outline_, int outline_shape_,
               float outline_width_, bool outlining_) {
        if (!styling || !rule_) return;
        style.told(rule_, shape_, round_, round_shape_);
        style.outlines(outline_, outline_shape_, outline_width_, outlining_);
    }
    // The layers of the next runs (relative_style.h: Slots, rules borrowed), each property its own
    // list, or the single rules of restyle again (`on` false). `layers_now`: of what is drawn from
    // here on in the run that is drawing, a block that opens or closes in the view's body.
    Slots tones, rounds, strokes, inks, marks;
    bool layered = false;
    void relayer(const Slots& tones_, const Slots& rounds_, const Slots& strokes_, const Slots& inks_, const Slots& marks_, bool on) {
        tones = tones_; rounds = rounds_; strokes = strokes_; inks = inks_; marks = marks_; layered = on;
    }
    void layers_now(const Slots& tones_, const Slots& rounds_, const Slots& strokes_, const Slots& inks_, const Slots& marks_) {
        if (!active || capture_top() != this) return;
        // A block in a run that began unstyled: styled from here on, as a pushed margin starts one.
        if (!styling) start_block();
        style.layered = true;
        style.tones = tones_; style.rounds = rounds_; style.strokes = strokes_; style.inks = inks_; style.marks = marks_;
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
        if (!child.grounded || !styling || style.levels.empty()) return 0;
        const int at = child.portal ? 0 : style.under(ImVec2(x, y), ImVec2(x + child.sized.x, y + child.sized.y));
        const Level& l = style.levels[at];
        const FontLevel font = style.font_at(at);
        // Keep the ground current even while a child has a fixed font.
        const bool changed = child.font_on && child.font_by.steps() && !LevelSame()(font, child.ground_font);
        child.ground_font = font;
        // A newly painted tint can renumber a level without changing its color.
        child.seat_at = at;
        if (!changed
            && l.palette == child.ground.palette && l.depth == child.ground.depth
            && l.rounding == child.ground.rounding && l.radius_depth == child.ground.radius_depth
            && l.corners == child.ground.corners && l.rounded == child.ground.rounded
            && l.written == child.ground.written && l.styled == child.ground.styled
            && ((child.inks.empty() && child.marks.empty()) || l.fills == child.ground.fills)
            // (Under layers a child reads its ground's trail of a property only where it has layers of it:
            // an outline its parent drew after it, a widget's frame, is nothing to a child that styles none.)
            && (!child.layered || ((child.tones.empty() || l.tones == child.ground.tones)
                                   && (child.rounds.empty() || l.rounds == child.ground.rounds)
                                   && (child.strokes.empty() || (l.strokes == child.ground.strokes && l.stroke == child.ground.stroke
                                                                && l.stroked == child.ground.stroked))))
            && (!child.outlining || (l.stroke == child.ground.stroke && l.stroked == child.ground.stroked
                && l.stroke_rule == child.ground.stroke_rule && l.stroke_depth == child.ground.stroke_depth))) return 0;
        child.ground = l;
        return child.begun_frame == context->FrameCount ? 2 : 1;
    }
    // The view's own background as styled, in extended sRGB. False without one.
    bool tint_styled(float* out) const {
        if (!styling || !tinted || style.levels.size() < 2) return false;
        Tone s = srgb_of_tone(style.levels[1].styled);
        out[0] = s.r; out[1] = s.g; out[2] = s.b; out[3] = ImClamp(style.levels[1].styled.a, 0.0f, 1.0f);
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

    // The margins of the fills the view's code wrote (relative_style.h: Level). A fill that holds an
    // item (a widget, a view called on it) is a container: its sides are inset from where it was
    // written, it is moved down by its top margin, and what follows it on the fill under it by its
    // top and bottom margin more. Containers beside each other share that push: what is under
    // several is as far down as the furthest of them takes it. What is drawn on a fill moves with
    // it. cascade() moves the run's draw list as the run ends and keeps `placed` for remap and
    // unmap until the next run ends.
    // Levers: which fills are containers (Placed::kind, set in cascade); the axes (inset across, push
    // down); who shares a push (the `push` loop in cascade, and below).
    struct Placed : Style::Span {
        ImVec2 min, max;        // the fill as written
        ImVec2 near, far;       // and as drawn
        float bottom = 0;       // end of the flow before margins, including any text past max.y
        float base = 0;         // vertical shift of content, before earlier rows on this level
        float push = 0;         // how far down the fills that end above it on its level take it
        float grow = 0;         // how much taller the containers on it make it
        float top = 0, after = 0;   // effective top and signed advance after the box
        size_t first = 0, end = 0;  // its children in rows, in written order by y
        int on = 0, kind = 0;   // the level it sits on; 0: the view's ground, 1: a mark, 2: a container
        MarginDepth deep;
    };
    std::vector<Placed> placed;
    std::vector<int> rows;      // cascade's own: the fills by level, each level's from the top down
    bool cascaded = false;      // the last finished run has containers: `placed` holds its levels
    bool laid = false;          // this run's cascade is done
    bool scrolls = false;       // the view scrolls (remargin): what it lays out may reach past its height
    float grown = 0.0f;         // signed change to the flow
    ImVec4 displacement;        // min x/y and max x/y of remap translations
    ImVec4 outset;              // how much the host may pull the view into its siblings
    bool deferred = false;
    bool tightened = false;
    RetainedCapture* above = nullptr;   // the view it is called in, for a run alone (core.pyx sets it as each run begins)

    // Keep only the last completed row. An older row's shift is already
    // included in its successors, which may now have a smaller shift.
    float below(int on, float y) const {
        const Placed& level = placed[on];
        float most = -FLT_MAX, start = -FLT_MAX;
        for (size_t i = level.end; i > level.first;) {
            const Placed& c = placed[rows[--i]];
            if (c.bottom > y + 0.5f || (c.kind != 2 && !c.grow)) continue;
            if (c.bottom <= start + 0.5f) continue;
            start = ImMax(start, c.min.y);
            most = ImMax(most, c.push + c.after + c.grow);
        }
        return level.base + (most == -FLT_MAX ? 0.0f : most);
    }
    // The last fill written that holds what begins at `a` and ends at `c`, or 0: the view's ground.
    int level_at(ImVec2 a, ImVec2 c) const {
        for (int i = (int)placed.size() - 1; i > 0; --i) {
            const Placed& l = placed[i];
            if (l.kind && holds_item(l.min, ImVec2(l.max.x, l.bottom), a, c)) return i;
        }
        return 0;
    }
    void cascade() {
        laid = true;
        cascade_flow();
        if (painted_groups) grown += painted_groups->finish(style, chain, deep, placed);
    }
    void cascade_flow() {
        cascaded = tightened = false; grown = 0.0f;
        displacement = ImVec4();
        if (!styling || !style.cascades) {
            if (painted_groups) painted_groups->prepare(style);
            placed.clear();
            return;
        }
        std::vector<Level>& levels = style.levels;
        const int count = (int)levels.size();
        // The content's height is known now: a fill over the first row that stops short of the
        // last one is no background of the view but a box in it, with a margin of its own.
        float last = 0.0f;
        for (int i = 1; i < count; ++i) last = ImMax(last, levels[i].max.y);
        for (const auto& item : style.laid) last = ImMax(last, item.max.y);
        for (int i = 1; i < count; ++i)
            if (levels[i].maybe && levels[i].max.y < last - STYLE_EDGE) levels[i].kind = 1;
        // The last fill over each item holds it, and so does every fill that one sits on. What
        // begins where a fill ends (the row under a box) is not on it.
        for (const auto& item : style.laid)
            for (int i = count - 1; i > 0; --i) {
                Level& l = levels[i];
                if (l.kind != Style::separate_list && holds_item(l.min, l.max, item.min, item.max)) {
                    // A face sharing the item's origin has already advanced by
                    // its fixed margin in ItemSize. A larger panel has not.
                    l.holds = l.min.x == item.min.x && l.min.y == item.min.y && l.max.x == item.max.x ? 2 : 1;
                    break;
                }
            }
        for (int i = count - 1; i > 0; --i)
            if (levels[i].holds) levels[levels[i].on].holds = 1;
        if (painted_groups) painted_groups->prepare(style);
        placed.assign(count, Placed());
        size_t gap = 0;
        for (int i = 0; i < count; ++i) {
            Level& l = levels[i];
            Placed& p = placed[i];
            p.min = p.near = l.min; p.max = p.far = l.max;
            p.bottom = l.max.y;
            int on = i ? l.on : 0;
            while (on && placed[on].kind == 0) on = levels[on].on;
            p.on = on;
            p.deep = i ? placed[on].deep : deep;
            if (i && !l.kind && gap < style.gaps.size() && style.gaps[gap].level == i) ++gap;   // (a background after all)
            if (!i || !l.kind || l.kind == Style::separate_list) continue;
            p.left = placed[on].left;
            p.cx = placed[on].cx;
            p.right = placed[on].right;
            Sides chain = levels[on].edge;
            const Style::Gap* asked = gap < style.gaps.size() && style.gaps[gap].level == i ? &style.gaps[gap++] : nullptr;
            const int kind = l.kind == 3 ? STYLE_LINE : l.holds ? STYLE_BOX : STYLE_RECT;
            Sides edge = style.inset(i, asked, kind, p.deep, chain, p);
            if (asked && ((levels[i].holds == 2 && !asked->rule) ||
                (asked->stops && style.wraps && !on && p.min.y == 0 && p.max.y == last)))
                edge.t = edge.b = 0;
            // A box that begins where the box it is in begins has no neighbour before it: that
            // side is the outer box's own, so its leading margin opens nothing there.
            if (on && levels[on].kind && levels[i].min.y <= levels[on].min.y + STYLE_EDGE) edge.t = 0.0f;
            levels[i].edge = chain;     // a rule can draw and reallocate levels
            p.kind = edge.none() ? 1 : 2;
            if (p.kind == 2) {
                p.top = edge.t;
                p.after = edge.t + edge.b;
                tightened |= edge.negative();
                cascaded = true;
            }
        }
        // ImGui already advanced the cursor by the measured text. Stretch each
        // enclosing box to cover it without adding that height to the flow again.
        for (const auto& content : style.overflow) {
            Placed& p = placed[content.level];
            p.bottom = ImMax(p.bottom, content.bottom);
            cascaded = true;
        }
        if (!style.overflow.empty())
            for (int i = count - 1; i > 0; --i) {
                const Placed& p = placed[i];
                const int on = levels[i].on;
                if (on && p.bottom > p.max.y)
                    placed[on].bottom = ImMax(placed[on].bottom, p.bottom);
            }
        if (!cascaded) { placed.clear(); return; }
        // A fill is pushed by the fills that end above it on its level, as far as the furthest
        // of them was pushed and reaches, and its level grows by the furthest of them all: a row
        // of fills beside each other counts once. The levels last first (what is on a fill was
        // written after it, so its height is known), each level's fills from the top down.
        rows.clear();
        for (int i = 1; i < count; ++i)
            if (placed[i].kind) rows.push_back(i);
        std::sort(rows.begin(), rows.end(), [&](int a, int b) {
            const Placed& p = placed[a]; const Placed& q = placed[b];
            return p.on != q.on ? p.on > q.on : p.min.y != q.min.y ? p.min.y < q.min.y : a < b;
        });
        for (size_t at = 0; at < rows.size(); ++at) {
            Placed& p = placed[rows[at]];
            Placed& parent = placed[p.on];
            p.push = below(p.on, p.min.y);
            if (p.top < 0) {
                const float floor = p.on ? parent.min.y : -style.scrolled.y;
                const float top = ImMax(p.top, ImMin(0.0f, floor - p.min.y - p.push));
                p.after += top - p.top;
                p.top = top;
            }
            // Extreme overlap can consume the row, never reverse it.
            p.after = ImMax(p.after, p.min.y - p.bottom - p.grow);
            if (!parent.end) parent.first = at;
            parent.end = at + 1;
            if (at + 1 == rows.size() || placed[rows[at + 1]].on != p.on)
                parent.grow = below(p.on, FLT_MAX);
        }
        for (int i = 1; i < count; ++i) {
            Placed& p = placed[i];
            if (!p.kind) {
                p.far.y = p.bottom;
                continue;
            }
            const Placed& under = placed[p.on];
            p.base = under.base + p.push + p.top;
            p.near = ImVec2(p.left, p.min.y + p.base);
            p.far = ImVec2(p.right, ImMax(p.near.y, p.bottom + p.base + p.grow));
            const float next = under.base + (p.push + p.after + p.grow);
            displacement.x = ImMin(displacement.x, p.cx);
            displacement.y = ImMin(displacement.y, ImMin(p.base, next));
            displacement.z = ImMax(displacement.z, p.cx);
            displacement.w = ImMax(displacement.w, ImMax(p.base, next));
        }
        grown = placed[0].grow;
        // A margin needs room: a view that neither wraps nor scrolls keeps its fills as written
        // when a container and the margin under it would reach past its height.
        if (given.y < 8192.0f && !scrolls && !tightened)
            for (int i = 1; i < count; ++i)
                if (placed[i].kind == 2 && placed[i].far.y + ImMax(0.0f, levels[i].edge.b) > given.y + 0.5f) {
                    cascaded = tightened = false; grown = 0.0f; placed.clear();
                    displacement = ImVec4();
                    return;
                }
        // Each shape is a run of vertices its triangles share: moved whole, by where it begins.
        const ImDrawIdx* indices = draw.IdxBuffer.Data;
        const ImTextureID font = context->IO.Fonts->TexID;
        for (ImDrawCmd& cmd : draw.CmdBuffer) {
            if (cmd.UserCallback) continue;
            // A clip is around what is drawn in it (a row's label, a view called here): it moves
            // with the first shape in it, and ends where the container that shape is on ends.
            ImVec4& clip = cmd.ClipRect;
            const ImVec4& limit = draw._ClipRectStack[0];
            bool clipped = !(clip.x == 0 && clip.y == 0 && clip.z == limit.z && clip.w == limit.w);
            // A level under effects (relative_style.h: look_tag): the fill of its own command, or the quad
            // under it. It is that level's shape and takes its drawn rectangle, as far out as it was written;
            // its row is given that rectangle too, since the effect draws the fill as it is drawn.
            int level = 0;
            if ((uintptr_t)cmd.TextureId & 1) {
                LookRow* row = (LookRow*)((uintptr_t)cmd.TextureId & ~(uintptr_t)1);
                level = row->index < style.row_of.size() ? style.row_of[row->index].level : 0;
                if (level > 0 && level < (int)placed.size() && (placed[level].kind || placed[level].bottom > placed[level].max.y)) {
                    const Placed& p = placed[level];
                    row->rect[0] = p.near.x; row->rect[1] = p.near.y; row->rect[2] = p.far.x; row->rect[3] = p.far.y;
                } else level = 0;
            }
            auto shape = [&](int first, int last) {
                int on = 0;
                const ImVec2 moved = place(first, last, cmd.TextureId == font, &on, level);
                if (!clipped) return;
                clipped = false;
                const float written = clip.z;
                clip.x += moved.x; clip.z += moved.x; clip.y += moved.y; clip.w += moved.y;
                clip.z = ends(on, written, clip.z);
            };
            int first = -1, last = -1;
            for (unsigned int at = 0; at + 2 < cmd.ElemCount; at += 3) {
                const ImDrawIdx* corner = indices + cmd.IdxOffset + at;
                const int low = (int)cmd.VtxOffset + ImMin(corner[0], ImMin(corner[1], corner[2]));
                const int high = (int)cmd.VtxOffset + ImMax(corner[0], ImMax(corner[1], corner[2]));
                // Another shape: its vertices are after the ones so far, or before them (channels merged out of order).
                if (first >= 0 && (low > last || high < first)) { shape(first, last); first = -1; }
                if (first < 0) { first = low; last = high; }
                else { first = ImMin(first, low); last = ImMax(last, high); }
            }
            if (first >= 0) shape(first, last);
        }
    }
    // Where what was written up to `written` on the level `at`, and is drawn up to `drawn`, ends:
    // no further right than the nearest level around it that held it as written, or the container
    // it is on. What a view draws on an inset box ends where the box ends.
    float ends(int at, float written, float drawn) const {
        for (; at; at = placed[at].on) {
            const Placed& p = placed[at];
            if (p.kind == 2 || written <= p.max.x + STYLE_EDGE) return ImMin(drawn, p.far.x);
        }
        return drawn;
    }
    // Move the vertices `first` to `last`, one shape: a fill's own rectangle and outline take its
    // drawn rectangle, anything else moves whole with the fill it begins on and is cut where that
    // one ends (text is not: a glyph is not narrowed). Returns how far its top left moved, and in
    // `on` the level it is on. `level`: the fill these vertices are the shape of, when the caller knows
    // (a level under effects), else 0: found by its bounds.
    ImVec2 place(int first, int last, bool shape, int* on, int level = 0) {
        ImDrawVert* vertices = draw.VtxBuffer.Data;
        ImVec2 a = vertices[first].pos, c = a;
        for (int i = first + 1; i <= last; ++i) {
            const ImVec2& at = vertices[i].pos;
            a.x = ImMin(a.x, at.x); a.y = ImMin(a.y, at.y); c.x = ImMax(c.x, at.x); c.y = ImMax(c.y, at.y);
        }
        // A glyph is no fill's rectangle and no outline: it is a quad of the font's texture, its
        // corners apart there too (a fill's are one point of it, a line's one row).
        if (last - first >= 3 && vertices[first].uv.x != vertices[first + 2].uv.x && vertices[first].uv.y != vertices[first + 2].uv.y)
            shape = false;
        // The container whose rectangle these bounds are, the nearest of them: within STYLE_HUG,
        // or outside it by the same on every side (an outline of any thickness up to STYLE_OUTLINE).
        int own = level;
        float nearest = STYLE_OUTLINE + 1.0f;
        if (shape && !own) for (int i = 1; i < (int)placed.size(); ++i) {
            if (style.levels[i].kind == Style::separate_list) continue;
            const Placed& p = placed[i];
            const float out[4] = {p.min.x - a.x, p.min.y - a.y, c.x - p.max.x, c.y - p.max.y};
            const float most = ImMax(ImMax(fabsf(out[0]), fabsf(out[1])), ImMax(fabsf(out[2]), fabsf(out[3])));
            const float low = ImMin(ImMin(out[0], out[1]), ImMin(out[2], out[3])), high = ImMax(ImMax(out[0], out[1]), ImMax(out[2], out[3]));
            const bool around = low >= 0.0f && high - low <= STYLE_EDGE && most <= STYLE_OUTLINE;
            // The view's own background (kind 0) is drawn as written, and these bounds are its own
            // within STYLE_EDGE: no outline of a panel padded alike on it, and on no box at its top left.
            if ((p.kind ? most <= STYLE_HUG || around : most <= STYLE_EDGE) && most < nearest) { nearest = most; own = i; }
        }
        if (own) {
            const Placed& p = placed[own];
            const ImVec2 middle((a.x + c.x) * 0.5f, (a.y + c.y) * 0.5f);
            for (int v = first; v <= last; ++v) {
                ImVec2& at = vertices[v].pos;
                at.x += at.x < middle.x ? p.near.x - p.min.x : p.far.x - p.max.x;
                at.y += at.y < middle.y ? p.near.y - p.min.y : p.far.y - p.max.y;
            }
            *on = p.on;
            return ImVec2(p.near.x - p.min.x, p.near.y - p.min.y);
        }
        const int at = level_at(a, c);
        const ImVec2 moved(placed[at].cx, below(at, a.y));
        *on = at;
        if (moved.x != 0.0f || moved.y != 0.0f)
            for (int v = first; v <= last; ++v) { vertices[v].pos.x += moved.x; vertices[v].pos.y += moved.y; }
        const float right = ends(at, c.x, c.x + moved.x);
        const ImVec2 white = draw._Data->TexUvWhitePixel;
        if (right < c.x + moved.x && vertices[first].uv.x == white.x && vertices[first].uv.y == white.y)
            for (int v = first; v <= last; ++v) vertices[v].pos.x = ImMin(vertices[v].pos.x, right);
        return moved;
    }
    // Where the rectangle of the view's layout is drawn (a view called there by position): moved
    // with the fill it begins on, and no wider than that container.
    void remap(float* x, float* y, float* wide, float height) const {
        if (!cascaded) return;
        const int at = level_at(ImVec2(*x, *y), ImVec2(*x + *wide, *y + height));
        const Placed& p = placed[at];
        *y += below(at, *y);
        const float written = *x + *wide;
        *x += p.cx;
        *wide = ImMax(0.0f, ends(at, written, *x + *wide) - *x);
    }
    // The point of the view's layout that is drawn at `p`. False over a container's margin: nothing is there.
    bool unmap(ImVec2& p) const {
        if (!cascaded) return true;
        const int count = (int)placed.size();
        int at = 0;
        for (int i = count - 1; i > 0 && !at; --i) {
            const Placed& l = placed[i];
            // As level_at takes what begins within STYLE_EDGE left of or above a fill to be on it.
            if (l.kind && p.x >= l.near.x - STYLE_EDGE && p.y >= l.near.y - STYLE_EDGE && p.x < l.far.x && p.y < l.far.y) at = i;
        }
        // What was written at `y` is drawn below(at, y) further down, and that is one of a few
        // amounts: with none of the fills on this level above it, or with those down to one of
        // them. The `y` that one of them holds for is the point; where none does, the point is
        // in the margin under a container.
        float y = p.y - placed[at].base;
        bool found = below(at, y) == placed[at].base;
        const Placed& level = placed[at];
        for (size_t i = level.end; i > level.first && (!found || tightened);) {
            const Placed& c = placed[rows[--i]];
            const float down = level.base + (c.push + c.after + c.grow);
            const float candidate = p.y - down;
            if ((!found || candidate > y) && below(at, candidate) == down) {
                y = candidate;
                found = true;
            }
        }
        if (!found) return false;
        const ImVec2 written(p.x - placed[at].cx, y);
        for (int i = 1; i < count; ++i) {
            const Placed& c = placed[i];
            if (c.kind == 2 && c.on == at && written.x >= c.min.x && written.y >= c.min.y && written.x < c.max.x && written.y < c.bottom)
                return false;
        }
        p = written;
        return true;
    }
    // A known child follows its own box even when the pointer crosses a gap
    // or another box. Origins already include scrolling. For a solo run,
    // rebuild the same chain from the captures supplied by surround().
    Placement placement(const RetainedCapture* outer) const {
        if (!outer || portal) return {origin, ImRect(origin, shifted(origin, given))};
        const Placement parent_place = outer->active ? outer->painted : outer->placement(outer->above);
        ImVec2 at(origin.x - outer->origin.x, origin.y - outer->origin.y);
        float width = given.x;
        if (!in_child) outer->remap(&at.x, &at.y, &width, given.y);
        at = shifted(at, parent_place.at);
        ImRect bounds(at, ImVec2(at.x + width, at.y + given.y));
        bounds.ClipWith(parent_place.clip);
        return {at, bounds};
    }

    void map_input(ImGuiIO& io) {
        auto& spacing = style_margin();
        if (!painted.clip.Contains(host->mouse)) spacing.outside = window;
        ImVec2 offset = painted.at;
        const ImVec2 point(host->mouse.x - offset.x, host->mouse.y - offset.y);
        if (cascaded) {
            const ImVec2 delta(-offset.x, -offset.y);
            local_mouse.pos = point;
            local_mouse.previous = shifted(host->mouse_previous, delta);
            for (int i = 0; i < 5; ++i) local_mouse.clicks[i] = shifted(host->clicks[i], delta);
            style.alternate = &local_mouse;
        }
        // A held widget keeps its own translation for the entire drag. Otherwise
        // the last visible widget under the pointer gets the press.
        for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
            const bool held = it->id == context->ActiveId;
            if (!held && (spacing.front || point.x < it->min.x + displacement.x ||
                point.x >= it->max.x + displacement.z || point.y < it->min.y + displacement.y ||
                point.y >= it->max.y + displacement.w)) continue;
            ImVec2 at = it->start;
            float width = it->end.x - at.x;
            remap(&at.x, &at.y, &width, it->end.y - at.y);
            const ImVec2 move(at.x - it->start.x, at.y - it->start.y);
            ImRect visible(shifted(it->min, move), shifted(it->max, move));
            visible.Max.x = ImMin(visible.Max.x, at.x + width);
            if (!visible.Contains(point)) {
                if (!held) continue;
                spacing.outside = window;  // keep dragging, but don't click on release
            }
            spacing.front = it->id;
            offset = shifted(painted.at, move);
            if (held || !context->ActiveId) break;
        }
        auto local = [&](ImVec2 p) {
            p.x -= offset.x; p.y -= offset.y;
            if (!spacing.front && cascaded && !unmap(p)) return ImVec2(-FLT_MAX, -FLT_MAX);
            return p;
        };
        io.MousePos = local(host->mouse);
        // Outside a box the point inverse can land on a widget's clipped tail.
        if (!spacing.front && cascaded && !spacing.outside)
            for (const auto& hit : hits)
                if (ImRect(hit.min, hit.max).Contains(io.MousePos)) {
                    spacing.outside = window;
                    break;
                }
        hits.clear();
        io.MousePosPrev = local(host->mouse_previous);
        for (int i = 0; i < 5; ++i) io.MouseClickedPos[i] = local(host->clicks[i]);
    }
    // The room its body lays its items out in, and the margin between them.
    void lay(const Sides& now, const Sides& edge) {
        ImGuiWindowTempData& dc = window->DC;
        auto& spacing = style_margin();
        // A block can change the space around its contents. Inherited spacing
        // separates siblings only, even when their parent has just one child.
        auto excess = [](float side, float base) { return ImMax(side - base, 0.f); };
        const float indent = excess(edge.l, inherited.l) - excess(perimeter.l, inherited.l);
        const float x = dc.CursorPos.x == dc.Indent.x ? indent : now.l - items.l;
        dc.CursorPos.x = ImMax(0.f, dc.CursorPos.x + x);
        dc.Indent.x += indent;
        if (!scoped || dc.CurrLineSize.y == 0) {
            const float shift = dc.CursorMaxPos.y > 0 ? now.t - items.t :
                excess(edge.t, inherited.t) - excess(perimeter.t, inherited.t);
            dc.CursorPos.y = ImMax(0.f, dc.CursorPos.y + shift);
        }
        // Move the available region with the margin. The parent's clip
        // bounds overflow, while wrapping still includes the far edges.
        const float dx = scoped ? -indent : excess(edge.r, inherited.r) - excess(perimeter.r, inherited.r);
        const float dy = scoped ? excess(perimeter.t, inherited.t) - excess(edge.t, inherited.t)
                                : excess(edge.b, inherited.b) - excess(perimeter.b, inherited.b);
        if (scoped) spacing.pad = ImVec2(excess(edge.r, inherited.r), excess(edge.b, inherited.b));
        perimeter = edge;
        window->WorkRect.Max.x -= dx; window->ContentRegionRect.Max.x -= dx;
        window->WorkRect.Max.y -= dy; window->ContentRegionRect.Max.y -= dy;
        items = now;
        spacing.sides = &items;
        spacing.window = window;
        if (items.negative() || (styling && (style.gap || !style.gap_fixed.none()))) spacing.hits = &hits;
        // Delay the view boundary until after placement. Otherwise ImGui
        // discards text and clips just below the viewport before it can move.
        if (!deferred && styling && style.gap_on && (style.gap || style.gap_fixed.negative()) && draw._ClipRectStack.Size == 1) {
            deferred = true;
            window->ClipRect.Max = ImVec2(ImMax(given.x, 8192.f), ImMax(given.y, 8192.f));
            draw.PopClipRect();
            draw.PushClipRect(ImVec2(), window->ClipRect.Max);
        }
    }
    // The view's margin for this run, as its measuring group has begun. A view called in the flow
    // of a margin was placed by it (ImGui::ItemSize), so it keeps clear only what its own margin
    // is more (`band`). The flow gives no right or bottom edge to a view that fills: what reaches
    // past the content of the view around it is kept clear too (`reach`).
    void margin_enter() {
        if (parent) {
            around = parent->chain; flow = parent->items;
            deep = parent->deep;
            surrounded = false;
            if (!scoped)
                reaching(parent->origin, parent->given, ImVec2(parent->band.r + parent->reach.r + flow.r,
                                                             parent->band.b + parent->reach.b + flow.b));
        } else if (surrounded) {
            deep = above_deep;
            if (!scoped) reaching(above_origin, above_given, above_clear);
        } else {
            deep = {};
        }
        // A popup or a floating window is in no flow and has no place among the items around it:
        // its margin is the one around its own items.
        if (portal) flow = reach = Sides{0, 0, 0, 0};
        if (styling && tinted && style.look && style.levels.size() > 1) ground_reserve();
        if (!margined && flow.none() && reach.none()) return;
        if (margined) {
            const bool taken = style.room(edge, edge_shape, edges, around, STYLE_VIEW, deep, edge_stops, margin);
            chain = taken ? margin : around;
            if (placed_axes & 1) { flow.l = margin.l; flow.r = margin.r; reach.r = 0; }
            if (placed_axes & 2) { flow.t = margin.t; flow.b = margin.b; reach.b = 0; }
            if (taken && !portal)
                outset = ImVec4(ImMax(0.f, flow.l - margin.l), ImMax(0.f, flow.t - margin.t),
                                ImMax(0.f, flow.r - margin.r), ImMax(0.f, flow.b - margin.b));
        }
        if (styling) {
            for (Level& level : style.levels) level.edge = chain;       // its ground and its tint
            style.inner = deep;
            style.space(edge, edge_shape, edges, margined && !scoped, edge_stops);
        }
        if (!portal)
            band = {fmaxf(margin.l - flow.l, 0.0f), fmaxf(margin.t - flow.t, 0.0f), fmaxf(margin.r - flow.r, 0.0f), fmaxf(margin.b - flow.b, 0.0f)};
        Sides inset = {band.l, band.t, band.r + reach.r, band.b + reach.b};
        if (!inset.none()) {
            // Its own background, drawn by paint once the run has measured it: under all it draws.
            if (paint_at < 0) {
                Style* styled = style_top();
                style_top() = nullptr;
                paint_at = draw.VtxBuffer.Size;
                draw.PrimReserve(6, 4);
                draw.PrimRect(ImVec2(0, 0), ImVec2(0, 0), 0);
                style_top() = styled;
            }
            ImGuiWindowTempData& dc = window->DC;
            dc.CursorPos.x += inset.l; dc.CursorPos.y += inset.t;
            dc.Indent.x += inset.l;
            ImRect room(inset.l, inset.t, scoped ? given.x + inset.l : given.x - inset.r,
                        scoped ? given.y + inset.t : given.y - inset.b);
            window->WorkRect = window->ParentWorkRect = window->ContentRegionRect = room;
        }
        if (scoped) inherited = perimeter = items = margin;
        lay(margin, margin);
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
        if (!scoped && flow == around) flow = above.margin;
        around = above.chain;
        above_deep = above.deep;
        surrounded = true;
        above_origin = above.origin; above_given = above.given;
        if (!scoped)
            above_clear = ImVec2(above.band.r + above.reach.r + flow.r, above.band.b + above.reach.b + flow.b);
    }
    // The margin of the runs from now on: a rule (borrowed) for all sides, the fixed sides
    // when it is null, or none (`on` false).
    void remargin(void* rule_, int shape_, float l, float t, float r, float b, bool on, bool scrolls_, bool stops) {
        edge_stops = stops;
        edge = rule_; edge_shape = shape_; edges = {l, t, r, b}; margined = on; scrolls = scrolls_;
    }
    // Where the view's layout is scrolled to in the runs from now on. The host lays the children
    // of a view that scrolls out in that layout, while its body paints where things are drawn: a
    // child is on the fill painted this much before its room (Style::item, for which fills are
    // containers).
    void rescroll(float x, float y) { style.scrolled = ImVec2(x, y); }
    // The margin around the items laid out from here on in the run that is drawing: a style pushed
    // or popped inside the view's body. The run's own margin is the one it began with.
    void margins(void* rule_, int shape_, float l, float t, float r, float b, bool on, bool stops,
                 bool body, bool paint) {
        if (!active || capture_top() != this) return;
        Sides fixed = {l, t, r, b};
        if (context->CurrentWindow->DrawList != &draw) {
            if (on && !styling) {
                start_block();
                style.select(context->CurrentWindow->DrawList, context->IO);
            }
            if (styling) style.space(rule_, shape_, fixed, on && paint, stops);
            return;
        }
        bool own = on && margined && rule_ == edge && shape_ == edge_shape && fixed == edges;
        Sides pushed = {0, 0, 0, 0};
        MarginDepth inside = deep;
        if (on && !own) style.room(rule_, shape_, fixed, chain, STYLE_VIEW, inside, stops, pushed);
        if (on && !styling) start_block();
        if (styling) style.space(rule_, shape_, fixed, on && paint, stops);
        if (own) pushed = margin;
        Sides border = pushed;
        if (scoped && on && stops) {
            inside = deep;
            style.margin_room(rule_, shape_, fixed, chain, STYLE_VIEW, inside, stops, border, true);
        }
        if (body) {
            inherited = perimeter = border;
            items = pushed;
        }
        lay(pushed, border);
    }
    // The view's own background (extended sRGB and alpha), inside its margin: the raster paints a
    // view's whole rectangle, so one that is inset draws it here, after the run that measured it.
    // `wide` / `tall`: the view is as large as its content along that axis. False: it is not inset.
    bool paint(float r, float g, float b, float a, bool wide, bool tall) {
        if (paint_at < 0 || paint_at + 4 > draw.VtxBuffer.Size) return false;
        ImVec2 near(band.l, band.t);
        ImVec2 far((wide ? ImMin(measured.x, given.x) : given.x - reach.r) - band.r, (tall ? measured.y : given.y - reach.b) - band.b);
        ImU32 col = pack_tone(tone_of_srgb(r, g, b), (ImU32)(ImClamp(a, 0.0f, 1.0f) * 127.0f + 0.5f) << 24);
        auto place = [&](int at, ImVec2 a, ImVec2 c) {
            ImDrawVert* corner = draw.VtxBuffer.Data + at;
            corner[0].pos = a; corner[1].pos = ImVec2(c.x, a.y); corner[2].pos = c; corner[3].pos = ImVec2(a.x, c.y);
            for (int i = 0; i < 4; ++i) corner[i].col = col;
        };
        place(paint_at, near, far);
        // Under effects: the rows of the ground take its rectangle, and each quad under it its reach.
        size_t under = 0;
        for (int part = 0; tint_rows >= 0 && part < (int)style.row_of[tint_rows].look->parts.size(); ++part) {
            LookRow& row = style.rows[tint_rows + part];
            row.rect[0] = near.x; row.rect[1] = near.y; row.rect[2] = far.x; row.rect[3] = far.y;
            if (row.flags & LOOK_UNDER && under < tint_under.size())
                place(tint_under[under++], ImVec2(near.x - row.reach, near.y - row.reach), ImVec2(far.x + row.reach, far.y + row.reach));
        }
        return true;
    }
    // Close the group and ID scope and report the measured content size and
    // whether this view owns the live widget. With end_if_idle, a view without
    // a live widget also ends its capture here; the return value says whether
    // it did. Otherwise the caller reads item/input state and calls end().
    bool end_view(bool end_if_idle, float* width, float* height, bool* live) {
        if (!active || capture_top() != this || ImGui::GetCurrentContext() != context)
            throw std::runtime_error("Unbalanced DrawCapture scope");
        cascade();
        const size_t count = style.laid.size();  // exclude EndGroup's synthetic item
        ImGui::EndGroup();
        ImGui::PopID();
        measured = ImGui::GetItemRectSize();
        if (measured.y > 0.0f) measured.y = ImMax(0.f, measured.y + grown);
        // A negative advance can move the next row over this one. Keep the
        // texture large enough for the full last item, even when it overlaps.
        if (tightened) {
            for (const auto& p : placed)
                if (p.kind == 2) measured.y = ImMax(measured.y, p.far.y);
            for (size_t i = 0; i < count; ++i) {
                const auto& item = style.laid[i];
                const int on = level_at(item.min, item.max);
                measured.x = ImMax(measured.x, item.max.x + placed[on].cx);
                measured.y = ImMax(measured.y, item.max.y + below(on, item.min.y));
            }
        }
        if (scoped) measured = ImMax(measured, style_margin().extent);
        if (measured.x > 0.0f) measured.x += (scoped ? 0.f : ImMax(items.r, 0.f)) + band.r;
        if (measured.y > 0.0f) measured.y += (scoped ? 0.f : ImMax(items.b, 0.f)) + band.b;
        *width = measured.x; *height = measured.y;
        floating = floats(false);
        *live = active_widget() || floating;
        if (end_if_idle && !*live) { end(); return true; }
        return false;
    }
    // The view did not run in the last frame, so its child windows were not active in it and NewFrame
    // did not look for the pointer in them: it found this capture's window, and no item in a child
    // would be hovered in this run (a press on a still pointer, the release after it). The pointer
    // (in the host's coordinates) is given to the innermost of them it is over, the later of two siblings.
    void hover_children(ImVec2 pointer) {
        if (begun.empty() || begun_frame >= context->FrameCount - 1 || context->HoveredWindow != window) return;
        ImVec2 moved(painted.at.x - begun_origin.x, painted.at.y - begun_origin.y);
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
        shift_window(child, painted.at);
        for (auto* nested : child->DC.ChildWindows) detach_child(nested);
        handled_children.push_back(child);
        begun.push_back(child);
    }
    // A window ImGui owns, with its child windows (a menu's list), moved by `delta`, and with
    // `drawn` what they drew in this frame: ImGui renders that itself, where the vertices are.
    static void move_window(ImGuiWindow* owned, ImVec2 delta, bool drawn) {
        shift_window(owned, delta);
        if (drawn) {
            for (ImDrawVert& vertex : owned->DrawList->VtxBuffer) vertex.pos = shifted(vertex.pos, delta);
            for (ImDrawCmd& cmd : owned->DrawList->CmdBuffer) {
                cmd.ClipRect.x += delta.x; cmd.ClipRect.y += delta.y; cmd.ClipRect.z += delta.x; cmd.ClipRect.w += delta.y;
            }
        }
        for (ImGuiWindow* child : owned->DC.ChildWindows) move_window(child, delta, drawn);
    }
    // The windows ImGui owns that this run began, as FLOATS_* bits: SOME, NEXT_FRAME when one needs
    // another frame (ImGui hides a new window for a frame to measure it; a popup its own run closed
    // is still drawn in this frame, and so is one a press closes as the frame ends) and HOVERED when
    // the pointer is over one. With `move` they float: left where the view is on the host, on whole
    // pixels as the view is drawn. A child of the view's window is none of them (detach_child), nor
    // is a window that a view called in this run has floated.
    int floats(bool move) {
        if (context->WindowsActiveCount == windows_at_begin) return 0;      // the usual run: it began no window
        if (move) floated_by = ImVec2(ImFloor(origin.x + 0.5f), ImFloor(origin.y + 0.5f));
        const bool pressed = context->IO.MouseClicked[0] || context->IO.MouseClicked[1];
        int found = 0;
        for (ImGuiWindow* owned : context->Windows) {
            if (owned->LastFrameActive != context->FrameCount || owned->BeginOrderWithinContext < windows_at_begin
                || owned->RootWindow != owned
                || std::find(handled_children.begin(), handled_children.end(), owned) != handled_children.end())
                continue;
            const bool popup = (owned->Flags & ImGuiWindowFlags_Popup) != 0;
            found |= FLOATS_SOME;
            if (owned->Hidden || (popup && (pressed || !ImGui::IsPopupOpen(owned->PopupId, ImGuiPopupFlags_AnyPopupLevel))))
                found |= FLOATS_NEXT_FRAME;
            if (context->HoveredWindow && context->HoveredWindow->RootWindow == owned) found |= FLOATS_HOVERED;
            if (!move) continue;
            move_window(owned, floated_by, true);
            floated.push_back(owned);
            handled_children.push_back(owned);
        }
        return found;
    }
    // Before a run: the windows the last one floated are where its body put them again. One that
    // another view has begun since is that view's. In a frame the view already ran in they are made
    // new, as renew_children makes its child windows: a second Begin would only append to them.
    void land_windows() {
        const bool again = begun_frame == context->FrameCount;
        for (ImGuiWindow* owned : floated) {
            if (owned->LastFrameActive != begun_frame) continue;
            move_window(owned, ImVec2(-floated_by.x, -floated_by.y), false);
            if (again) renew_window(owned);
        }
        floated.clear();
    }
    // Whether a window the last run floated, or a child window of one (a menu's list), is at a
    // place on the host: what ImGui hit tests, so not a tooltip.
    static bool covers(const ImGuiWindow* owned, ImVec2 place) {
        if (owned->Hidden || (owned->Flags & ImGuiWindowFlags_NoMouseInputs)) return false;
        if (owned->OuterRectClipped.Contains(place)) return true;
        for (const ImGuiWindow* child : owned->DC.ChildWindows) if (covers(child, place)) return true;
        return false;
    }
    bool floats_at(float x, float y) const {
        for (const ImGuiWindow* owned : floated) if (covers(owned, ImVec2(x, y))) return true;
        return false;
    }
    void renew_window(ImGuiWindow* owned) const {
        owned->LastFrameActive = context->FrameCount - 1;
        owned->BeginCount = 0;
        owned->Active = false;      // drawn in this frame only if this run begins it too
        for (ImGuiWindow* child : owned->DC.ChildWindows) renew_window(child);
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
        font_end();
        if (!laid) cascade();
        if (has_spacing) context->Style.ItemSpacing = saved_spacing;
        style_margin() = margin_above;
        if (parent && context->ActiveId && context->ActiveIdIsAlive == context->ActiveId)
            parent->child_active = context->ActiveId;
        if (!context->ActiveIdIsAlive && previous_alive == context->ActiveId)
            context->ActiveIdIsAlive = previous_alive;
        begun_frame = context->FrameCount; begun_origin = painted.at;
        for (int i = layout.ChildWindows.Size; i < window->DC.ChildWindows.Size; ++i)
            detach_child(window->DC.ChildWindows[i]);
        floating = floats(true);
        if (parent) parent->handled_children.insert(parent->handled_children.end(), handled_children.begin(), handled_children.end());
        // Child windows remain part of the host frame's navigation/window tree.
        layout.ChildWindows = window->DC.ChildWindows;
        draw.PopClipRect();
        if (deferred) {
            for (auto& cmd : draw.CmdBuffer) {
                ImVec4& c = cmd.ClipRect;
                c.x = ImClamp(c.x, 0.f, given.x); c.y = ImClamp(c.y, 0.f, given.y);
                c.z = ImClamp(c.z, c.x, given.x); c.w = ImClamp(c.w, c.y, given.y);
            }
        }
        draw.PopTextureID();
        draw._PopUnusedDrawCmd();
        ImVec2 parent_origin = parent ? parent->origin : ImVec2(0, 0);
        ImVec2 delta(origin.x - parent_origin.x, origin.y - parent_origin.y);
        nav_shift(delta, ImVec2(delta.x - position.x, delta.y - position.y));
        auto& io = context->IO;
        io.MousePos = mouse; io.MousePosPrev = mouse_previous;
        for (int i = 0; i < 5; ++i) io.MouseClickedPos[i] = clicks[i];
        ImGuiViewportP* surface = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
        surface->Pos = screen; surface->WorkPos = screen_work;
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
        if (auto* tape = layout::recording()) tape->finish_capture(window);
        capture_top() = parent;
        active = false;
        style_end();
    }
};

// The public draw-list methods, independent of the ImGui primitives used to
// implement widgets. Only the view's own canvas and its retained children move.
inline void show_hierarchy(RetainedCapture* c, bool on) {
    if (!c || !c->active || c != capture_top()) return;
    if (on && !c->styling) {
        c->start_block();
        c->style.select(c->context->CurrentWindow->DrawList, c->context->IO);
    }
    c->inspect = on;
}
// Ask the same margin resolver as the paint pass, on the original leaves.
// -1 records neutral advances, 0 and 1 consume one axis, 2 consumes both.
// The view's own outer inset always belongs to the host.
inline void check_layout(RetainedCapture* c) {
    if (!c || !c->active || c != capture_top() || c->window != c->context->CurrentWindow)
        throw std::runtime_error("Layout needs the active view capture");
}
inline void layout_take(RetainedCapture* c, int axis) {
    check_layout(c);
    if (axis < -1 || axis > 2) throw std::invalid_argument("Invalid layout axis");
    c->remaining = c->items;
    if (axis != 0) c->remaining.t = c->remaining.b = 0;
    if (axis != 1) c->remaining.l = c->remaining.r = 0;
    style_margin().sides = &c->remaining;
    c->style.measured_axis = axis;
    // An explicit layout recording opts in to placement of painted groups.
    if (c->style.has_gap()) c->style.gap_on = true;
}

struct LayoutMargin {
    unsigned long long leaf;
    int parent;
    Sides sides;
};
inline std::vector<LayoutMargin> layout_margins(RetainedCapture* c, const std::vector<visual::Leaf>& leaves) {
    check_layout(c);
    auto& s = c->style;
    if (!s.has_gap()) return {};
    if (!c->measured_groups) c->measured_groups.reset(new visual::Paint::Batch);
    auto& batch = *c->measured_groups;
    batch.gap = Style::Gap{0, s.gap, s.gap_shape, s.gap_fixed, s.gap_stops};
    batch.tree.update(leaves);
    const auto& tree = batch.tree;
    batch.layout.assign(tree.groups.size(), visual::Paint::Placement{});
    std::vector<int> anchor(tree.groups.size(), -1);
    for (int j = 0; j < (int)leaves.size(); ++j) {
        int p = tree.owner[j];
        while (p >= 0 && anchor[p] < 0) {
            anchor[p] = j;
            p = tree.groups[p].parent;
        }
    }
    std::vector<LayoutMargin> result;
    result.reserve(tree.groups.size());
    for (int i = 0; i < (int)tree.groups.size(); ++i) {
        const auto& g = tree.groups[i];
        batch.resolve(i, s, c->chain, c->deep);
        int j = g.fill < 0 ? anchor[i] : g.fill;
        if (j < 0) return {};
        result.push_back({leaves[j].id, g.parent, batch.layout[i].edge});
    }
    return result;
}
// Finish the recording frame in the same geometry as the next direct call.
// Check the complete correspondence before touching a vertex or hit rectangle.
inline bool layout_commit(RetainedCapture* c, int axis, const std::vector<visual::Leaf>& paint,
                          const std::vector<visual::Leaf>& items, ImVec2 cursor) {
    check_layout(c);
    if (axis < 0 || axis > 2 || !std::isfinite(cursor.x) || !std::isfinite(cursor.y) || !c->painted_groups ||
        c->painted_groups->used != 1 || c->style.laid.size() != items.size()) return false;
    auto& batch = c->painted_groups->batches[0];
    if (batch.list != &c->draw || batch.leaves.size() != paint.size() || !batch.decorations.empty()) return false;
    for (size_t i = 0; i < paint.size(); ++i) {
        if (paint[i].id != batch.leaves[i].id || batch.marks[i].end > c->draw.VtxBuffer.Size) return false;
    }
    auto& dc = c->window->DC;
    const int first = axis == 2 ? 0 : axis, last = axis == 2 ? 1 : axis;
    ImVec2 far;
    size_t next_hit = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        auto& item = c->style.laid[i];
        const auto& to = items[i].box;
        ItemHit* hit = next_hit < c->hits.size() ? &c->hits[next_hit] : nullptr;
        if (hit && items[i].id && hit->id == items[i].id &&
            hit->start.x == item.min.x && hit->start.y == item.min.y) ++next_hit;
        else hit = nullptr;
        for (int d = first; d <= last; ++d) {
            item.min[d] = to.start(d == 1);
            item.max[d] = to.end(d == 1);
            far[d] = ImMax(far[d], item.max[d]);
            if (hit) {
                hit->start[d] = item.min[d];
                hit->end[d] = item.max[d];
                hit->min[d] = ImMax(hit->start[d], c->window->ClipRect.Min[d]);
                hit->max[d] = ImMin(hit->end[d], c->window->ClipRect.Max[d]);
            }
        }
    }
    for (size_t i = 0; i < paint.size(); ++i) {
        const auto& mark = batch.marks[i];
        auto& leaf = batch.leaves[i];
        const auto& to = paint[i].box;
        batch.reshape(mark.first, mark.end, leaf.box, to);
        leaf.box = to;
        if (leaf.kind == visual::Fill && mark.level > 0 && mark.level < (int)c->style.levels.size()) {
            auto& level = c->style.levels[mark.level];
            for (int d = first; d <= last; ++d) {
                level.min[d] = to.start(d == 1);
                level.max[d] = to.end(d == 1);
            }
        }
    }
    for (int d = first; d <= last; ++d) {
        dc.CursorPos[d] = cursor[d];
        dc.CursorMaxPos[d] = far[d];
    }
    layout_take(c, axis);
    return true;
}
inline RetainedCapture* visual_capture(ImDrawList* list) {
    auto* c = capture_top();
    if (!c || !c->styling || c->laid || c->style.busy) return nullptr;
    if (!c->inspect && (!c->style.gap_on || (!c->style.gap && c->style.gap_fixed.none()))) return nullptr;
    ImGuiWindow* w = ImGui::GetCurrentWindowRead();
    if (!w || w->DrawList != list) return nullptr;
    while (w != c->window) {
        if (!(w->Flags & ImGuiWindowFlags_ChildWindow) || (w->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)))
            return nullptr;
        w = w->ParentWindow;
        if (!w) return nullptr;
    }
    return c;
}

// Resolve sibling allocations before a hosted child starts drawing.
inline Sides layout_space(RetainedCapture* c) {
    if (!c || c != capture_top() || !c->styling || !c->style.gap_on || layout::recording()) return {};
    auto* w = ImGui::GetCurrentWindowRead();
    if (!w || w->SkipItems || w->DC.CurrentColumns || c->context->CurrentTable ||
        !visual_capture(w->DrawList)) return {};
    MarginDepth depth = c->deep;
    auto& style = c->style;
    Sides edge{};
    if (!style.room(style.gap, style.gap_shape, style.gap_fixed, c->chain, STYLE_BOX,
                    depth, style.gap_stops, edge)) return {};
    return edge;
}
// Only a measured accumulation feeding a painted far edge can wrap.
inline bool layout_panel(RetainedCapture* c, float bottom) {
    if (!c || c != capture_top() || !c->painted_groups || !c->painted_groups->used) return false;
    auto& batch = c->painted_groups->batches[c->painted_groups->used-1];
    if (batch.child != ImGui::GetCurrentWindowRead() || !batch.moving || batch.leaves.empty() ||
        batch.leaves.back().kind != visual::Fill || batch.leaves.back().box.b != bottom ||
        batch.marks.back().end != batch.list->VtxBuffer.Size) return false;
    batch.wraps.push_back({batch.leaves.size()-1, 0});
    return true;
}

// Source pairs the cursor read with the row's allocation. Move before either
// is observed so clipping, visible-only paint and input all use the live box.
inline Sides layout_row(RetainedCapture* c, bool enter) {
    if (!c || c != capture_top() || !c->styling || !c->style.has_gap() || layout::recording()) return {};
    auto* w = ImGui::GetCurrentWindowRead();
    if (w == c->window || w->SkipItems || w->DC.LayoutType != ImGuiLayoutType_Vertical ||
        w->DC.CurrentColumns || c->context->CurrentTable || w->DC.CurrLineSize.y ||
        !(w->Flags & ImGuiWindowFlags_ChildWindow) || (w->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)))
        return {};
    MarginDepth depth = c->deep;
    Sides edge{}, chain = c->chain;
    auto& style = c->style;
    if (c->painted_groups && c->painted_groups->used) {
        auto& batch = c->painted_groups->batches[c->painted_groups->used-1];
        if (batch.child == w) for (const auto& wrap : batch.wraps) {
            const auto& box = batch.leaves[wrap.leaf].box;
            if (w->DC.CursorPos.y < box.y-STYLE_EDGE || w->DC.CursorPos.y >= box.b+wrap.growth) continue;
            if (style.room(style.gap, style.gap_shape, style.gap_fixed, chain, STYLE_BOX,
                           depth, style.gap_stops, edge)) chain = edge;
        }
    }
    // Ordinary child rows need their signed advance before hit testing.
    // Only a rule targeting the drawing traverses painted boxes.
    if (!style.gap_on) edge = style.line_gap(nullptr);
    else if (!style.room(style.gap, style.gap_shape, style.gap_fixed, chain, STYLE_BOX,
                         depth, style.gap_stops, edge)) edge = {};
    if (enter) {
        c->measuring = w;
        c->row_margin = edge;
        w->DC.CursorPos.y += edge.t;
    }
    return edge;
}

// A cursor read previews the same leading edge the next allocation will use.
// Reads never spend the gap. A spacer between groups reports the raw boundary.
inline ImVec2 visual_cursor(ImVec2 at) {
    auto* c = capture_top();
    if (!c || !c->styling || !c->style.has_gap()) return at;
    auto* w = ImGui::GetCurrentWindowRead();
    if (w == c->window || c->measuring == w || std::abs(w->DC.CursorPos.x - w->WorkRect.Min.x) > STYLE_EDGE) return at;
    if (!w->DC.LastItemId && w->DC.LastItemRect.GetWidth() == 0 && w->DC.LastItemRect.GetHeight() > 0) {
        if (!c->painted_groups || !c->painted_groups->used) return at;
        const auto& batch = c->painted_groups->batches[c->painted_groups->used-1];
        if (batch.child != w || batch.wraps.empty()) return at;
        const auto& wrap = batch.wraps.back();
        if (w->DC.CursorPos.y >= batch.leaves[wrap.leaf].box.b + wrap.growth) return at;
    }
    at.y += layout_row(c, false).t;
    return at;
}

// Spend the signed gap before ImGui tests input. Only the hit stops at the
// next origin. Paint and visibility still use the complete authored face.
inline bool layout_button(RetainedCapture* c, ImGuiWindow* w, const char* name,
                          ImVec2 size, ImGuiButtonFlags flags) {
    c->measuring = nullptr;
    const Sides edge = c->row_margin;
    const float height = size.y < 0 ? ImGui::CalcItemSize(size, 0, 0).y : size.y;
    const float y = w->DC.CursorPos.y;
    const float pitch = height + c->context->Style.ItemSpacing.y;
    const float extra = ImMax(edge.t + edge.b, -pitch);
    const float previous = w->DC.CursorMaxPos.y;
    if (!c->painted_groups) c->painted_groups.reset(new visual::Paint);
    auto& batch = c->painted_groups->open(w->DrawList, w, c->style, c->inspect);
    bool pressed;
    {
        auto& outside = style_margin().outside;
        struct Restore {
            const void*& value;
            const void* saved;
            ~Restore() { value = saved; }
        } restore{outside, outside};
        if (c->context->IO.MousePos.y >= y + pitch + extra &&
            (!batch.exposed || batch.exposed != w->GetID(name))) outside = w;
        pressed = ImGui::InvisibleButton(name, size, flags);
    }
    const ImRect& hit = w->DC.LastItemRect;
    batch.rows.push_back({y, hit.Max.y, extra, hit.Min.x, hit.Max.x, batch.leaves.size(), w->DC.LastItemId, edge.t});
    for (auto& wrap : batch.wraps) {
        const auto& box = batch.leaves[wrap.leaf].box;
        if (y-edge.t >= box.y-STYLE_EDGE && y-edge.t < box.b+wrap.growth)
            wrap.growth += extra;
    }
    w->DC.CursorPos.y = y + pitch + extra - edge.t;
    w->DC.CursorMaxPos.y = ImMax(previous, y + height + extra - edge.t);
    return pressed;
}

// Only public group and ID calls nest a style. ImGui's private widget IDs
// and the capture's own measuring group are implementation details.
inline ImVec2 margin_offset() {
    auto* c = capture_top();
    if (!c || !c->scoped || c->window != ImGui::GetCurrentWindowRead()) return {};
    return ImVec2(ImMax(0.f, c->perimeter.l - c->inherited.l) + c->band.l,
                  ImMax(0.f, c->perimeter.t - c->inherited.t) + c->band.t);
}
inline int margin_depth() { return style_margin().depth; }
inline void margin_scope(int step, bool id) {
    auto* c = capture_top();
    if (!c || !c->scoped) return;
    auto& m = style_margin();
    const int old = m.depth;
    m.depth = ImMax(old + step, 0);
    if (!c->styling || !c->style.gap_stops || !m.sides) return;
    const auto before = c->items;
    c->items = c->style.line_gap(m.sides);
    // EndGroup emits its own item. PopID only restores the name stack,
    // so finish the last row with the enclosing scope's trailing sides.
    if (id && step < 0 && m.last == old && m.window == ImGui::GetCurrentWindowRead()) {
        auto& dc = c->window->DC;
        if (!dc.CurrLineSize.y)
            dc.CursorPos.y += c->items.t + c->items.b - before.t - before.b;
        m.right = c->items.r;
        m.last = m.depth;
    }
}

// Multi-stop rules can explicitly place custom canvas rows. Their dummy
// or invisible hit target must not also advance as a second widget.
struct CanvasItem {
    ItemMargin& m = style_margin();
    CanvasItem() {
        auto* c = capture_top();
        m.canvas = c && c->scoped && c->styling && c->style.gap_on && !m.depth;
    }
    ~CanvasItem() { m.canvas = false; }
};
inline void visual_dummy(ImVec2 size) {
    CanvasItem item;
    ImGui::Dummy(size);
}
inline bool visual_button(const char* name, ImVec2 size, ImGuiButtonFlags flags) {
    auto* w = ImGui::GetCurrentWindowRead();
    auto* c = capture_top();
    if (c && w != c->window && c->styling && c->style.has_gap() && !w->SkipItems) {
        if (c->measuring != w && std::abs(w->DC.CursorPos.x - w->WorkRect.Min.x) <= STYLE_EDGE)
            layout_row(c, true);
        if (c->measuring == w) return layout_button(c, w, name, size, flags);
    }
    CanvasItem item;
    return ImGui::InvisibleButton(name, size, flags);
}
// Both declaration paths submit the child's texture immediately before child_dummy.
// Its window and clip already follow the child's layout. Keep it out of painted groups.
inline void visual_child(float right, float bottom) {
    style_child_set(true, right, bottom);
    auto* c = capture_top();
    if (!c || !c->painted_groups || !c->painted_groups->used) return;
    auto& batch = c->painted_groups->batches[c->painted_groups->used-1];
    ImGuiWindow* w = ImGui::GetCurrentWindowRead();
    if (batch.list != w->DrawList || batch.leaves.empty() || batch.leaves.back().kind != visual::Image ||
        batch.marks.back().end != batch.list->VtxBuffer.Size) return;
    const auto& box = batch.leaves.back().box;
    if (std::abs(box.x-w->DC.CursorPos.x) <= 0.5f && std::abs(box.y-w->DC.CursorPos.y) <= 0.5f) {
        batch.leaves.pop_back();
        batch.marks.pop_back();
    }
}
inline void visual_record(RetainedCapture* c, ImDrawList* draw, int first, int kind, visual::Rect box, int level) {
    if ((kind != visual::Text && draw->VtxBuffer.Size <= first) || box.width() <= 0 || box.height() <= 0) return;
    ImGuiWindow* w = ImGui::GetCurrentWindowRead();
    if (!c->painted_groups) c->painted_groups.reset(new visual::Paint);
    auto& batch = c->painted_groups->open(draw, w, c->style, c->inspect);
    ImGuiID scope = w->DC.LastItemId ? w->DC.LastItemId : w->IDStack.back();
    batch.add(box, kind, first, level, scope);
    if (auto* tape = layout::recording())
        tape->link(batch.leaves.back().id, kind == visual::Graphic,
                   ImVec2(box.x, box.y), ImVec2(box.r, box.b));
}

inline void visual_decoration(ImDrawList* draw, int first, ImVec2 a, ImVec2 b) {
    if (draw->VtxBuffer.Size == first) return;
    if (auto* c = visual_capture(draw)) {
        if (!c->painted_groups) c->painted_groups.reset(new visual::Paint);
        auto* w = ImGui::GetCurrentWindowRead();
        auto& batch = c->painted_groups->open(draw, w, c->style, c->inspect);
        batch.decorate({a.x,a.y,b.x,b.y}, first, w->DC.LastItemId ? w->DC.LastItemId : w->IDStack.back());
    }
}
inline void visual_line(ImDrawList* draw, ImVec2 a, ImVec2 b, ImU32 color, float width) {
    int first = draw->VtxBuffer.Size;
    draw->AddLine(a, b, color, width);
    visual_decoration(draw, first, ImMin(a,b), ImMax(a,b));
}
// The finished vertex range includes the whole tessellated stroke or fill.
// Record only explicit drawing calls, never ImGui's internal widget geometry.
inline void visual_graphic(RetainedCapture* c, ImDrawList* draw, int first, visual::Rect bounds) {
    if (!c || first == draw->VtxBuffer.Size) return;
    visual_record(c, draw, first, visual::Graphic, bounds, c->style.under(
        ImVec2((bounds.x+bounds.r)*0.5f, (bounds.y+bounds.b)*0.5f)));
}

inline void visual_geometry(ImDrawList* draw, int first) {
    auto* capture = visual_capture(draw);
    if (first == draw->VtxBuffer.Size || !capture) return;
    visual::Rect box{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (int i = first; i < draw->VtxBuffer.Size; ++i) {
        const auto& p = draw->VtxBuffer[i].pos;
        box.include({p.x, p.y, p.x, p.y});
    }
    visual_graphic(capture, draw, first, box);
}

inline void visual_path(ImDrawList* draw, ImU32 color, ImDrawFlags flags, float width, bool fill) {
    int first = draw->VtxBuffer.Size;
    // Measure before tessellation. A sharp join can extend the antialiasing
    // fringe outside the shape that owns the path.
    visual::Rect box{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    auto* capture = visual_capture(draw);
    if (capture) {
        for (const auto& p : draw->_Path) box.include({p.x, p.y, p.x, p.y});
    }
    if (fill) draw->PathFillConvex(color);
    else draw->PathStroke(color, flags, width);
    if (capture) {
        if (box.width() > 0 && box.height() > 0) visual_graphic(capture, draw, first, box);
        else visual_geometry(draw, first);
    }
}
inline void visual_circle(ImDrawList* draw, ImVec2 a, float r, ImU32 color, int count, float width) {
    int first = draw->VtxBuffer.Size;
    draw->AddCircle(a, r, color, count, width);
    visual_graphic(visual_capture(draw), draw, first, {a.x-r, a.y-r, a.x+r, a.y+r});
}
inline void visual_disc(ImDrawList* draw, ImVec2 a, float r, ImU32 color, int count) {
    int first = draw->VtxBuffer.Size;
    draw->AddCircleFilled(a, r, color, count);
    visual_graphic(visual_capture(draw), draw, first, {a.x-r, a.y-r, a.x+r, a.y+r});
}
inline void visual_outline(ImDrawList* draw, ImVec2 a, ImVec2 b, ImU32 color, float rounding, ImDrawFlags flags, float width) {
    int first = draw->VtxBuffer.Size;
    draw->AddRect(a, b, color, rounding, flags, width);
    visual_decoration(draw, first, a, b);
}
inline void visual_fill(ImDrawList* draw, ImVec2 a, ImVec2 b, ImU32 color, float rounding, ImDrawFlags flags) {
    int first = draw->VtxBuffer.Size;
    draw->AddRectFilled(a, b, color, rounding, flags);
    if (b.x-a.x < STYLE_LEAST || b.y-a.y < STYLE_LEAST) return;
    if ((color & 0x7F000000) != 0x7F000000) return visual_decoration(draw, first, a, b);
    if (auto* c = visual_capture(draw)) {
        visual_record(c, draw, first, visual::Fill, {a.x,a.y,b.x,b.y}, (int)c->style.levels.size()-1);
        auto* w = ImGui::GetCurrentWindowRead();
        // A fill starting just before a fresh line and enclosing the cursor
        // owns that line. Let it grow with allocations inside it.
        if (w != c->window && !w->DC.LastItemId && a.y < w->DC.CursorPos.y &&
            b.y > w->DC.CursorPos.y && a.x <= w->DC.CursorPos.x && b.x > w->DC.CursorPos.x)
            layout_panel(c, b.y);
    }
}

inline void visual_text(ImDrawList* draw, ImVec2 at, ImU32 color, const char* text, const char* end) {
    int first = draw->VtxBuffer.Size;
    draw->AddText(at, color, text, end);
    auto* c = visual_capture(draw);
    auto* tape = layout::recording();
    if (c || tape) {
        // The clip can hide all glyphs in a line while a row is scrolled.
        // Its layout remains present as long as the app submits the line.
        const ImFont* font = draw->_Data->Font;
        float size = draw->_Data->FontSize;
        int level = c ? c->style.under(at) : 0;
        if (c && c->style.letters) c->style.text(level, font, size);
        ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0, text, end);
        // Leave one pixel for the baked descenders at the baseline.
        visual::Rect box = {at.x, at.y, ImMin(at.x+extent.x, draw->_CmdHeader.ClipRect.z), at.y+extent.y+1};
        if (tape) tape->text(at, ImVec2(box.r, box.b), at.x+extent.x >= draw->_CmdHeader.ClipRect.z);
        if (c) visual_record(c, draw, first, visual::Text, box, level);
    }
}

inline void visual_image(ImDrawList* draw, ImTextureID texture, ImVec2 a, ImVec2 b, ImVec2 uv0, ImVec2 uv1,
                         ImU32 color, float rounding = 0, ImDrawFlags flags = 0) {
    int first = draw->VtxBuffer.Size;
    if (rounding > 0) draw->AddImageRounded(texture, a, b, uv0, uv1, color, rounding, flags);
    else draw->AddImage(texture, a, b, uv0, uv1, color);
    if (auto* c = visual_capture(draw))
        visual_record(c, draw, first, visual::Image, {a.x,a.y,b.x,b.y}, c->style.under(a));
}
// The font in force here, by its number (relative_style.h: font_token): in the run of a view
// what its rules made of the fonts pushed so far, anywhere else the font ImGui has.
inline unsigned font_here() {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context || !context->Font) return 0;
    // A host asks at every view call, and most calls are under one font: the last answer is kept
    // while the font, its level in the run and what the host told are the same.
    static thread_local struct { ImFont* font; FontLevel level; bool run; unsigned told, first, token; } last = {};
    FontRun* run = font_top();
    if (last.token && last.font == context->Font && last.run == (run != nullptr) && last.told == fonts_told()
        && last.first == font_tokens().first && (!run || LevelSame()(last.level, run->levels.back())))
        return last.token;
    const FontLevel level = run ? run->levels.back() : font_level(context->Font);
    last = {context->Font, level, run != nullptr, fonts_told(), font_tokens().first, font_token(level, context->Font)};
    return last.token;
}

// Text on a view's own boxes starts at the fill the view sits on. Measuring
// before painting keeps sibling fills and the previous frame out of the answer.
inline ImVec2 box_text(const char* text, int fills) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImFont* font = g.Font;
    float size = g.FontSize;
    Style* style = style_top();
    if (style && style->letters) {
        RetainedCapture* view = capture_top();
        style->text(view && view->tinted ? 1 : 0, font, size, fills);
    }
    if (!*text) return ImVec2(0, size);
    if (font == g.Font) return ImGui::CalcTextSize(text);
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0, text);
    extent.x = IM_FLOOR(extent.x + 0.99999f);
    return extent;
}
// The size in pixels of the font a view called here begins with (`depth` 1; 2: a view called in
// that one, and so on): what the rule in force makes of the font here, as each view's own run will
// ask it. A number is the font of the view it is written above, so the views inside keep the font
// around them. What lays out the views it calls asks this, since `ImGui::GetFontSize` is the size
// of what it draws itself.
inline float font_inside(int depth) {
    ImGuiContext* context = ImGui::GetCurrentContext();
    FontRun* run = font_top();
    if (!run || depth < 1 || !context->Font || context->Font->FontSize <= 0.0f) return context->FontSize;
    const FontLevel level = run->levels.back();
    if (level.family < 0 || level.size <= 0.0f) return context->FontSize;
    FontRules by = run->by;
    by.sizes.given = by.weights.given = by.faces.given = false;
    FontLevel inside = level;
    for (int at = 0; at < depth; ++at) inside = run->entered(by, inside, FONT_VIEW, 0.0f);
    if (inside.sized == level.sized && inside.weighted == level.weighted && inside.faced == level.faced) return context->FontSize;
    ImFont* styled = font_for(inside.faced, inside.sized, inside.weighted);
    return styled ? context->FontSize * styled->FontSize / context->Font->FontSize : context->FontSize;
}

// The fonts of a style that is pushed outside any view (the body of a host that draws on every
// frame): the text drawn there is ImGui's own, so the font is pushed for it here. One run for
// all of them, each push a level of it; the views called there begin with its top (font_here).
struct FontLoose {
    FontRun run;
    Style style;
    int depth = 0;
    bool drawing = false;
    void apply() {
        if (depth && (run.by.steps() || !run.by.inks.empty() || !run.by.marks.empty())) {
            if (!drawing) {
                ImVec4 back = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
                Tone tone = tone_of_srgb(back.x, back.y, back.z);
                style.begin(nullptr, 0, nullptr, 0, Level{ImVec2(), ImVec2(), tone, tone});
                style.whole = ImGui::GetIO().DisplaySize;
                drawing = true;
            }
            style.layered = true;
            style.inks = run.by.inks;
            style.marks = run.by.marks;
            style.tones = run.by.tones;
            style.letters = run.by.steps() ? &run : nullptr;
            style_top() = &style;
        } else if (drawing) {
            style_top() = nullptr;
            if (!depth) drawing = false;
        }
    }
};
inline FontLoose& font_loose() { static FontLoose value; return value; }
// A style with a font is pushed outside any view: `which` says what it gives (relative_style.h:
// FONT_SIZE and the others; `place` with FONT_PLACED), `by` are the rules in force from here
// on. A number is the value here.
inline void font_loose_open(const FontRules& by, int which, float place) {
    ImGuiContext* context = ImGui::GetCurrentContext();
    FontLoose& loose = font_loose();
    if (!context || !frame_active() || !context->CurrentWindow || !context->Font) return;
    if (capture_top() || (font_top() && font_top() != &loose.run)) return;
    if (!loose.depth) {
        loose.style.reads.begin();
        loose.run.begin(by, font_level(context->Font), &loose.style);
        loose.style.levels.clear();
    }
    else loose.run.by = by;
    ++loose.depth;
    loose.apply();
    loose.run.blocks.push_back({(int)loose.style.levels.size(), which, place, by});
    ImFont* opened = loose.run.enter(which, context->Font, place);
    font_top() = nullptr;
    ImGui::PushFont(opened);
    font_top() = &loose.run;
}
// The last of them ends: `by` are the rules of the one under it.
inline void font_loose_close(const FontRules& by) {
    FontLoose& loose = font_loose();
    if (!loose.depth || capture_top()) return;
    font_top() = nullptr;
    ImGui::PopFont();
    loose.run.pop();
    loose.run.blocks.pop_back();
    loose.run.by = by;
    font_top() = --loose.depth ? &loose.run : nullptr;
    loose.apply();
}
}
