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
    ImVec2 screen, screen_work;         // where the surface starts for ImGui, as the run began
    bool skip = false;
    bool active = false;
    bool entered = false;       // enter's scopes are open (leave)
    int window_depth = 0;
    std::vector<std::unique_ptr<ImDrawList>> child_draws;
    std::vector<ImGuiWindow*> handled_children;
    int child_draw_count = 0;
    std::vector<ImGuiWindow*> begun;    // child windows this capture detached itself, in frame `begun_frame`
    int begun_frame = -1;
    ImVec2 begun_origin;                // `origin` of that run: where those windows were left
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
    // The view's relative style (relative_style.h). `rule`, `tinted`, `tint`, `portal`, `given` and
    // `base` are told before each run (restyle); a null rule leaves the view as written.
    Style style;
    unsigned short given_steps = 0;     // a bit per property its @style gives (relative_style.h: STEP_*)
    void* rule = nullptr;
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
    Sides edges = {0, 0, 0, 0};
    bool margined = false;
    Sides margin = {0, 0, 0, 0};    // this run's own margin: what `edge` made of the margin around
    Sides chain = {0, 0, 0, 0};     // the margin what is in it sees around itself: its own, or the one around when it took none
    bool taken = false;             // it took a margin (Style::room): it is one of those around what is in it
    int deep = 0, above_deep = 0;   // how many margins are around it, and around a view called in the one set with surround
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
    Level ground = {};          // the level the view sits on: its caller's where it was called, as last found
    ImVec2 sized;               // its size (a height that wraps: its first pixel row)
    bool grounded = false;
    bool styling = false;       // this run is styled
    Style* style_above = nullptr;
    // The view's font (relative_style.h: FontRun), told with refont: the rules of its size,
    // weight, family and place. A run under them begins with the font they make of the one
    // around the view, and asks them again for each font its body pushes.
    FontRun fonts;
    bool font_on = false;               // the runs from now on have a font of their own
    FontRules font_by;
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
    bool moved = false;         // that run split a level: corners, outlines and a child's ground are the next run's (Style::moved)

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
        // A widget's frame ended with the widget: the view is not on it (Style::unframe).
        if (parent && parent->styling && !portal) parent->style.unframe();
        origin = ImVec2(x, y);
        ImVec2 parent_origin = parent ? parent->origin : ImVec2(0, 0);
        ImVec2 delta(x - parent_origin.x, y - parent_origin.y);
        parent_draw = window->DrawList;
        window_depth = context->CurrentWindowStack.Size;
        font_begin();       // before the stacks are counted: the view's font is not its body's to pop
        stack_sizes.SetToCurrentState();
        table_at_begin = context->CurrentTable;
        tab_at_begin = context->CurrentTabBar;
        child_draw_count = 0;
        handled_children.clear();
        children_drawn.clear();
        style_begin(delta, width, height);
        margin_above = style_margin();
        style_margin() = ItemMargin();
        margin = items = band = chain = Sides{0, 0, 0, 0};
        taken = false;
        given = ImVec2(width, height);
        paint_at = -1;
        hover_children(shifted(context->IO.MousePos, parent_origin));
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
        io.MousePos = local(mouse, delta);
        io.MousePosPrev = local(mouse_previous, delta);
        // The surface, seen from the view like the pointer: ImGui fits a window it owns (a combo's
        // list, a popup, a tooltip) inside it, and opens one the other way that would leave it.
        // ImGui's own two draw lists take the surface's rectangle when a frame first asks for them:
        // that is asked here, before it moves.
        ImGui::GetBackgroundDrawList(); ImGui::GetForegroundDrawList();
        ImGuiViewportP* surface = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
        screen = surface->Pos; screen_work = surface->WorkPos;
        surface->Pos = shifted(screen, ImVec2(-delta.x, -delta.y));
        surface->WorkPos = shifted(screen_work, ImVec2(-delta.x, -delta.y));
        for (int i = 0; i < 5; ++i) {
            clicks[i] = io.MouseClickedPos[i];
            io.MouseClickedPos[i] = local(clicks[i], delta);
        }
        laid = false; entered = false;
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
        // The view's own level, over its ground; its own pushes (the scope key here, the label and
        // the group of begin_view or enter) join it, and none of its body's.
        StyleSource viewing(style_top(), SOURCE_VIEW);
        if (styling) {
            style.view(given_steps);
            if (tinted) style.tint(tint);
            if (font_placed) { style.levels[style.at].placed = 1; style.levels[style.at].place = font_place; }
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
        if (styling) style.seal();
        capture_top() = this;
        active = true;
    }
    // The view's style for this run. A view sits on the level its caller is on where it is called
    // (a popup or floating window: on its caller's ground). Alone it sits where it sat in its last
    // run inside its caller, and before any such run on the window's background.
    void style_begin(ImVec2 place, float width, float height) {
        (void)place;
        style_above = style_top();
        // Under a margin or a font alone its fills are levels too, drawn as written.
        styling = rule != nullptr || margined || fonted;
        sized = ImVec2(width, height >= 8192.0f ? 1.0f : height);
        if (styling) style_start();
        style_top() = styling ? &style : nullptr;
    }
    // Its levels from here on, on its ground: from style_begin, or from the style block that gives
    // the first font of a run that began with none (font_rules).
    void style_start() {
        RetainedCapture* above = parent && parent->styling ? parent : nullptr;
        if (above) {
            Style& held = above->style;
            const int at = portal ? 0 : held.at;
            held.tone(at); held.round(at); held.stroke(at);
            ground = held.levels[at];
            held.levels[held.at].called = 1;
        } else if (!grounded) {
            ImVec4 back = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
            Tone tone = tone_of_srgb(back.x, back.y, back.z);
            ground = Level();
            memset(&ground, 0, sizeof ground);
            ground.written = ground.styled = tone;
        }
        grounded = true;
        // A base moves the ground itself: all the view draws follows it by its written offset.
        Level floor = ground;
        if (based) floor.styled = base;
        Rules told;
        told.rule = rule; told.rule_shape = rule_shape; told.rule_mask = style_mask(rule_shape);
        told.round = round; told.round_shape = round_shape; told.round_mask = style_mask(round_shape);
        told.outline = outline; told.outline_shape = outline_shape; told.outline_mask = style_mask(outline_shape);
        told.outline_width = outline_width; told.outlining = outlining;
        style.whole = sized;
        style.begin(told, floor, &draw);
        style.fonts = fonted ? &fonts : nullptr;
    }
    // The view's fonts for this run, for drawing only (relative_style.h: Style::font_of): what its
    // rules make of the font around it. ImGui keeps the font as written, so every measure is the
    // unstyled one: inside the run of the view it is called in, the font written there; alone, the
    // one written around its last call, put on ImGui's stack here so the body measures what it
    // measured there. A run with no rule of its own still draws at the font around it.
    void font_begin() {
        font_above = font_top();
        font_top() = nullptr;
        fonted = font_pushed = false;
        ImFont* current = context->Font;
        FontLevel around;
        ImFont* written = current;
        if (parent) {
            around = parent->fonted ? parent->fonts.levels[parent->style.font_now()] : font_level(current);
            font_seen = around; font_saw = true;
        } else {
            const bool told = font_above || font_saw || font_besides;
            if (font_above) { around = font_above->levels.back(); font_seen = around; font_saw = true; }
            else if (told) around = font_saw ? font_seen : font_beside;
            if (!told || around.family < 0) around = font_level(current);
            else if (ImFont* was = font_for(around.family, around.size, around.weight)) written = was;
        }
        if (written != current) {
            font_before = current;
            context->FontStack.push_back(written);
            ImGui::SetCurrentFont(written);
            font_pushed = true;
        }
        fonted = font_on || FontRun::drawn_at(around, written) != written;
        if (fonted) {
            fonts.start(font_on ? font_by : FontRules(), around, written, &style);
            font_own = around;
        }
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
        font_by = by; font_on = on; font_placed = placed; font_place = place;
        font_besides = above && above->font_on;
        if (font_besides) font_beside = above->font_own;
    }
    // What the view is called on, by its number (style_level): the font in force there and the
    // level of the run it is called in. A run of the view alone begins with them; a host tells it
    // when the number is another one, and runs the view again then.
    void around_told(unsigned token) {
        Ground called;
        if (!ground_of(token, called)) return;
        FontLevel level;
        if (font_of(called.font, level)) { font_seen = level; font_saw = true; }
        if (called.styled_run) {
            memset(&ground, 0, sizeof ground);
            ground.written = called.written; ground.styled = called.styled;
            ground.corners = called.corners; ground.rounded = called.rounded;
            ground.stroke = called.stroke; ground.stroked = called.stroked;
            grounded = true;
        }
    }
    // The rules of the fonts that come into force from here on in the run that is drawing: a
    // style pushed or popped inside the view's body. A run without a font of its own takes them
    // from here, over the font ImGui has, until they are none again.
    void font_rules(const FontRules& by, bool on) {
        if (!active || capture_top() != this) return;
        if (fonted) {
            style.font_of(style.at);        // the level drawn on is asked with the rules it was opened under
            fonts.by = by;
        } else if (on) {
            if (!styling) {
                // A style block gives a font in a run that began with no style: its levels begin
                // here, the view's own first, and what was drawn before is as written.
                styling = true;
                style_start();
                style_top() = &style;
                StyleSource viewing(style_top(), SOURCE_VIEW);
                style.view(given_steps);
                style.seal();
            }
            // What was drawn before is as written.
            for (Level& l : style.levels) if (l.font < 0) l.font = 0;
            fonts.start(by, font_level(context->Font), context->Font, &style);
            style.fonts = &fonts;
            fonted = true;
        }
    }
    // A style block just opened (DrawCapture.push): its level steps what it gives where the flags
    // say (Style::font_of). `place` with FONT_PLACED in `which`: its place on the stops is that number.
    void font_open(int which, float place) {
        if (!fonted || !active || capture_top() != this) return;
        if (which & FONT_PLACED) { Level& l = style.levels[style.at]; l.placed = 1; l.place = place; }
    }
    // It ends with its level (DrawCapture.pop): nothing to do here.
    void font_close() {}
    void style_end() {
        style_top() = style_above;
        if (styling) moved = style.moved;
    }
    // What the next run is styled with: the rule (borrowed, null for none), the view's own opaque
    // background as an extended sRGB colour, whether the view floats over its caller, and what its
    // @style gives (a bit per STEP_*: a style steps only those, relative_style.h).
    void restyle(void* rule_, int shape_, bool tinted_, float r, float g, float b, bool portal_, unsigned short given_) {
        rule = rule_; rule_shape = shape_; tinted = tinted_; portal = portal_; given_steps = given_;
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
    // The colour the view's ground is drawn as from the next run on (extended sRGB), or none.
    void rebase(bool based_, float r, float g, float b) {
        based = based_;
        if (based) base = tone_of_srgb(r, g, b);
    }
    // The view's own background as styled, in extended sRGB. False without one.
    bool tint_styled(float* out) {
        if (!styling || !tinted || style.levels.size() < 2) return false;
        style.tone(1);
        Tone s = srgb_of_tone(style.levels[1].styled);
        out[0] = s.r; out[1] = s.g; out[2] = s.b;
        return true;
    }
    // One retained view in a single call: the capture scope, the view's ID
    // scope and the group that measures its content.
    void begin_view(float width, float height, float x, float y, const char* label) {
        begin(width, height, x, y);
        enter(label);
    }
    // The view's label scope and the group that measures its content: begin_view's, or the
    // caller's own after begin (Rust's run that is not fused). They are the view's pushes.
    void enter(const char* label) {
        entered = true;
        StyleSource viewing(style_top(), SOURCE_VIEW);
        if (styling) style.viewing = true;
        ImGui::PushID(label);
        ImGui::BeginGroup();
        if (styling) style.seal();
        margin_enter();
    }
    // And their end: the group, then the label.
    void leave() {
        if (!entered) return;
        entered = false;
        StyleSource viewing(style_top(), SOURCE_VIEW);
        ImGui::EndGroup();
        ImGui::PopID();
    }

    // The margins of the fills the view's code wrote (relative_style.h: Level), on what the reflow
    // drew (it runs first). A fill that takes a margin is a container: its margin is outside it,
    // so it is moved right by its left margin and down by its top one, and what follows it on the
    // fill under it by its top and bottom margin more. It wraps what is drawn on it: that moves with
    // it, the containers on it make it taller by what they push, and it keeps its width as far as
    // the fill under it leaves room (its right margin from that one's right edge). Containers beside
    // each other share a push: what is under several is as far down as the furthest of them takes
    // it. cascade() moves the run's draw list as the run ends and keeps `placed` for remap and
    // unmap until the next run ends.
    // Levers: which fills are containers (Placed::kind, set in cascade); the axes (moved and cut
    // across, pushed and grown down); who shares a push (the `push` loop in cascade, and below).
    struct Placed {
        ImVec2 min, max;        // the fill as written
        ImVec2 near, far;       // and as drawn
        float cx = 0;           // what is drawn on it is this much further right
        float base = 0;         // and this much further down, more under the fills on it that end above (below)
        float push = 0;         // how far down the fills that end above it on its level take it
        float grow = 0;         // how much taller the containers on it make it
        float after = 0;        // a container's margin above and below it
        int on = 0, kind = 0;   // the level it sits on; 0: the view's ground, 1: a mark, 2: a container
        int deep = 0;           // how many margins are around what is on it
        bool part = false;      // a part of a widget that moves with its value (Level::frame 2): it moves nothing under the pointer
    };
    std::vector<Placed> placed;
    // `placed` read by bisection (margin_cascade builds them): every level by its written top, with
    // the nearest one before it in that order that reaches further down (`taller`), and each
    // level's containers by their written bottom, with the furthest push down to there (`pushes`,
    // `pushed[on]` the range of level `on`'s).
    std::vector<int> tops, taller;
    struct Push { float bottom, reach; };
    std::vector<Push> pushes;
    std::vector<std::pair<int, int>> pushed;
    std::vector<int> rows;      // cascade's own: the levels with a rectangle, the deepest first, each depth's from the top down
    std::vector<int> nest;      // and how deep each level is
    bool cascaded = false;      // the last finished run has containers: `placed` holds its levels
    bool laid = false;          // this run's cascade is done
    bool scrolls = false;       // the view scrolls (remargin): what it lays out may reach past its height
    float grown = 0.0f;         // how much taller the margins made what the view drew
    RetainedCapture* above = nullptr;   // the view it is called in, for a run alone (core.pyx sets it as each run begins)

    // How far down what is written at `y` on the level `on` is drawn: as far as the furthest of
    // the fills on it that end above takes it. Two of them beside each other count once.
    float below(int on, float y) const {
        int low = pushed[on].first, high = pushed[on].second;
        const int first = low;
        while (low < high) { const int mid = (low + high) / 2; if (pushes[mid].bottom <= y + 0.5f) low = mid + 1; else high = mid; }
        return placed[on].base + (low > first ? pushes[low - 1].reach : 0.0f);
    }
    // The levels whose written top is at most `top` and whose bottom is below `bottom`: `visit(i)` for each.
    template <class F> void crossing(float top, float bottom, F visit) const {
        int low = 0, high = (int)tops.size();
        while (low < high) { const int mid = (low + high) / 2; if (placed[tops[mid]].min.y <= top) low = mid + 1; else high = mid; }
        for (int k = low - 1; k >= 0;) {
            if (placed[tops[k]].max.y > bottom) { visit(tops[k]); --k; }
            else k = taller[k];
        }
    }
    // The last fill written that holds what begins at `a` and ends at `c`, or 0: the view's ground.
    int level_at(ImVec2 a, ImVec2 c) const {
        int found = 0;
        crossing(a.y + STYLE_EDGE, a.y, [&](int i) {
            const Placed& l = placed[i];
            if (i > found && l.kind && a.x >= l.min.x - STYLE_EDGE && a.y >= l.min.y - STYLE_EDGE && a.x < l.max.x && a.y < l.max.y
                && !(c.x > l.max.x + STYLE_EDGE && c.y > l.max.y + STYLE_EDGE))
                found = i;
        });
        return found;
    }
    // How deep level `i` is (cascade): a split may have put a level in one opened after it.
    int nested(int i) {
        if (nest[i] >= 0) return nest[i];
        return nest[i] = i ? nested(style.levels[i].on) + 1 : 0;
    }
    // As the run ends: the room of what is drawn at another size than written, then the margins of
    // its fills on that (their rectangles as the reflow drew them).
    void cascade() {
        reflow();
        margin_cascade();
    }
    void margin_cascade() {
        laid = true; cascaded = false; grown = 0.0f;
        if (!styling) { placed.clear(); return; }
        std::vector<Level>& levels = style.levels;
        const int count = (int)levels.size();
        // The levels that take a margin: those with a rectangle the flags step it at (StyleFlags.margin).
        bool any = false;
        for (int i = 2; i < count && !any; ++i)
            any = levels[i].rect && style.told_rules[levels[i].rules].gap_on && style.steps(levels[i], STEP_margin);
        if (!any) { placed.clear(); return; }
        // A level that holds an item holds it for every level it is in.
        for (int i = 2; i < count; ++i)
            if (levels[i].holds)
                for (int x = levels[i].on; x > 0 && !levels[x].holds; x = levels[x].on) levels[x].holds = 1;
        nest.assign(count, -1);
        rows.clear();
        for (int i = 0; i < count; ++i) { nested(i); rows.push_back(i); }
        std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) { return nest[a] < nest[b]; });
        placed.assign(count, Placed());
        // A rule may draw while it is asked: what it draws is no level of this run.
        Style* drawing = style_top();
        style_top() = nullptr;
        for (int i : rows) {
            Placed& p = placed[i];
            p.min = levels[i].min; p.max = levels[i].max;
            if (reflowed && i) reflow_box(p.min, p.max, levels[i].box >= 0 ? levels[i].box : levels[i].opened);
            p.near = p.min; p.far = p.max;
            p.deep = i ? placed[levels[i].on].deep : deep + taken;
            // The ground and the view's own level are no container (margin_enter keeps the view's margin).
            p.kind = i > 1 && levels[i].rect ? 1 : 0;
            if (p.kind) {
                // Its margin is the rule's for its kinds: one that takes none sees the margin of the level under it.
                levels[i].edge = levels[levels[i].on].edge;
                const Rules& r = style.told_rules[levels[i].rules];
                Sides edge;
                if (r.gap_on && style.steps(levels[i], STEP_margin)
                    && style.room(r.gap, r.gap_shape, r.gap_fixed, levels[i].edge, levels[i].kinds, p.deep, edge)) {
                    levels[i].edge = edge;
                    ++p.deep;
                    if (!edge.none()) p.kind = 2;
                }
            } else if (i) levels[i].edge = levels[levels[i].on].edge;
            int on = i ? levels[i].on : 0;
            while (on && placed[on].kind == 0) on = levels[on].on;
            p.on = on;
            if (p.kind == 2) { p.after = levels[i].edge.t + levels[i].edge.b; cascaded = true; }
            p.part = levels[i].frame == 2;
        }
        style_top() = drawing;
        if (!cascaded) { placed.clear(); return; }
        // A fill is pushed by the fills that end above it on its level, as far as the furthest
        // of them was pushed and reaches, and its level grows by the furthest of them all: a row
        // of fills beside each other counts once. The levels last first (what is on a fill was
        // written after it, so its height is known), each level's fills from the top down.
        std::vector<int> order;
        order.swap(rows);
        rows.clear();
        for (int i : order)
            if (placed[i].kind) rows.push_back(i);
        std::sort(rows.begin(), rows.end(), [&](int a, int b) {
            const Placed& p = placed[a]; const Placed& q = placed[b];
            return p.on != q.on ? nest[p.on] > nest[q.on] || (nest[p.on] == nest[q.on] && p.on > q.on)
                 : p.min.y != q.min.y ? p.min.y < q.min.y : a < b;
        });
        // Each level's fills that ended above (a heap by bottom), the furthest push among them in `most`.
        std::vector<Push> ended;
        auto later = [](const Push& a, const Push& b) { return a.bottom > b.bottom; };
        float most = 0.0f;
        for (size_t at = 0; at < rows.size(); ++at) {
            Placed& p = placed[rows[at]];
            if (at == 0 || placed[rows[at - 1]].on != p.on) { ended.clear(); most = 0.0f; }
            while (!ended.empty() && ended.front().bottom <= p.min.y + 0.5f) {
                most = ImMax(most, ended.front().reach);
                std::pop_heap(ended.begin(), ended.end(), later); ended.pop_back();
            }
            p.push = most;
            ended.push_back(Push{p.max.y, p.push + p.after + p.grow});
            std::push_heap(ended.begin(), ended.end(), later);
            placed[p.on].grow = ImMax(placed[p.on].grow, p.push + p.after + p.grow);
        }
        // For below: each level's containers by bottom, and the furthest push down to each.
        pushes.clear();
        pushed.assign(count, std::pair<int, int>(0, 0));
        std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {
            const Placed& p = placed[a]; const Placed& q = placed[b];
            return p.on != q.on ? p.on < q.on : p.max.y < q.max.y;
        });
        for (size_t at = 0; at < rows.size(); ++at) {
            const Placed& p = placed[rows[at]];
            const bool start = at == 0 || placed[rows[at - 1]].on != p.on;
            if (start) pushed[p.on].first = (int)pushes.size();
            const float reach = p.push + p.after + p.grow;
            pushes.push_back(Push{p.max.y, start ? reach : ImMax(reach, pushes.back().reach)});
            pushed[p.on].second = (int)pushes.size();
        }
        // For level_at and place: every level by its top, each with the nearest before it that reaches further down.
        tops.clear();
        for (int i = 1; i < count; ++i)
            if (placed[i].min.y <= placed[i].max.y) tops.push_back(i);
        std::sort(tops.begin(), tops.end(), [&](int a, int b) { return placed[a].min.y < placed[b].min.y; });
        taller.assign(tops.size(), -1);
        for (int k = 0; k < (int)tops.size(); ++k) {
            int j = k - 1;
            while (j >= 0 && placed[tops[j]].max.y <= placed[tops[k]].max.y) j = taller[j];
            taller[k] = j;
        }
        for (int i : order) {
            Placed& p = placed[i];
            if (!p.kind) continue;
            const Placed& under = placed[p.on];
            Sides edge = p.kind == 2 ? levels[i].edge : Sides{0, 0, 0, 0};
            // It moves with the fill under it and its own margin, and keeps its width up to where
            // the fill under it ends (the view's width on its ground), less its right margin; a
            // margin larger than the room there shrinks, leaving it STYLE_LEAST wide at least.
            const float end = p.on ? under.far.x : given.x < 8192.0f ? given.x : FLT_MAX;
            const float right = ImMin(p.max.x + under.cx, end);
            const float left = ImMin(p.min.x + under.cx, right);     // written in the part the fill under it lost: nothing of it is left
            const float room = ImMax(end - left - STYLE_LEAST, 0.0f);
            if (edge.l + edge.r > room) {
                const float scale = room / (edge.l + edge.r);
                edge.l *= scale; edge.r *= scale;
            }
            p.cx = under.cx + edge.l;
            p.base = under.base + p.push + edge.t;
            p.near = ImVec2(left + edge.l, p.min.y + p.base);
            p.far = ImVec2(ImMin(p.max.x + under.cx + edge.l, end - edge.r), p.max.y + p.base + p.grow);
        }
        grown = placed[0].grow;
        // A margin needs room: a view that neither wraps nor scrolls keeps its fills as written
        // when a container and the margin under it would reach past its height.
        const float high = reflowed ? down(given.y) : given.y;
        if (given.y < 8192.0f && !scrolls)
            for (int i = 1; i < count; ++i)
                if (placed[i].kind == 2 && placed[i].far.y + levels[i].edge.b > high + 0.5f) {
                    cascaded = false; grown = 0.0f; placed.clear();
                    return;
                }
        // Each shape is a run of vertices its triangles share: moved whole, by where it begins.
        const ImDrawIdx* indices = draw.IdxBuffer.Data;
        const ImTextureID font = context->IO.Fonts->TexID;
        for (ImDrawCmd& cmd : draw.CmdBuffer) {
            if (cmd.UserCallback) continue;
            // A clip is around what is drawn in it (a row's label, a view called here): it moves
            // with the first shape in it, and ends where the container that shape is on ends. Its
            // first shape a container's own fill, it is that container's clip: its drawn rectangle.
            // The view's own clip (as the reflow drew it: `high`) stays.
            ImVec4& clip = cmd.ClipRect;
            bool clipped = !(clip.x == 0.0f && clip.y == 0.0f && clip.z == given.x && clip.w == high);
            auto shape = [&](int first, int last) {
                int on = 0;
                ImVec2 grew;
                const ImVec2 moved = place(first, last, cmd.TextureId == font, &on, &grew);
                if (!clipped) return;
                clipped = false;
                const float written = clip.z;
                clip.x += moved.x; clip.z += grew.x; clip.y += moved.y; clip.w += grew.y;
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
    // one ends (text is not: a glyph is not narrowed). Returns how far its top left moved, in
    // `grew` how far its bottom right did, and in `on` the level it is on.
    ImVec2 place(int first, int last, bool shape, int* on, ImVec2* grew) {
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
        int own = 0;
        float nearest = STYLE_OUTLINE + 1.0f;
        // Its top is within STYLE_OUTLINE of the fill's: the levels with a top from there down.
        int from = 0, to = shape ? (int)tops.size() : 0;
        while (from < to) { const int mid = (from + to) / 2; if (placed[tops[mid]].min.y < a.y - STYLE_OUTLINE) from = mid + 1; else to = mid; }
        if (shape) for (int k = from; k < (int)tops.size() && placed[tops[k]].min.y <= a.y + STYLE_OUTLINE; ++k) {
            const int i = tops[k];
            const Placed& p = placed[i];
            const float out[4] = {p.min.x - a.x, p.min.y - a.y, c.x - p.max.x, c.y - p.max.y};
            const float most = ImMax(ImMax(fabsf(out[0]), fabsf(out[1])), ImMax(fabsf(out[2]), fabsf(out[3])));
            const float low = ImMin(ImMin(out[0], out[1]), ImMin(out[2], out[3])), high = ImMax(ImMax(out[0], out[1]), ImMax(out[2], out[3]));
            const bool around = low >= 0.0f && high - low <= STYLE_EDGE && most <= STYLE_OUTLINE;
            // The view's own background (kind 0) is drawn as written, and these bounds are its own
            // within STYLE_EDGE: no outline of a panel padded alike on it, and on no box at its top left.
            if ((p.kind ? most <= STYLE_HUG || around : most <= STYLE_EDGE) && (most < nearest || (most == nearest && i < own))) { nearest = most; own = i; }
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
            *grew = ImVec2(p.far.x - p.max.x, p.far.y - p.max.y);
            return ImVec2(p.near.x - p.min.x, p.near.y - p.min.y);
        }
        const int at = level_at(a, c);
        const ImVec2 moved(placed[at].cx, below(at, a.y));
        *on = at;
        *grew = moved;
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
    void remap(float* x, float* y, float* wide) const {
        if (reflowed) *y = down(*y);
        if (!cascaded) return;
        const float drawn_y = *y;     // as the reflow drew it: the margins' coordinates
        const int at = level_at(ImVec2(*x, drawn_y), ImVec2(*x, drawn_y));
        const Placed& p = placed[at];
        *y += below(at, drawn_y);
        const float written = *x + *wide;
        *x += p.cx;
        *wide = ImMax(0.0f, ends(at, written, *x + *wide) - *x);
    }
    // The point of the view's layout that is drawn at `p`: back through the margins, then the
    // reflow. False over a container's margin: nothing is there.
    bool unmap(ImVec2& p) const {
        if (cascaded && !unplace(p)) return false;
        if (reflowed) unflow(p);
        return true;
    }
    // The point the reflow drew at what the margins moved to `p`. A widget is one level for the
    // pointer: a part of it that moves with its value (a slider's grab) moves nothing, or the
    // pointer would move it.
    bool unplace(ImVec2& p) const {
        const int count = (int)placed.size();
        int at = 0;
        for (int i = count - 1; i > 0 && !at; --i) {
            const Placed& l = placed[i];
            // As level_at takes what begins within STYLE_EDGE left of or above a fill to be on it.
            if (l.kind && !l.part && p.x >= l.near.x - STYLE_EDGE && p.y >= l.near.y - STYLE_EDGE && p.x < l.far.x && p.y < l.far.y) at = i;
        }
        // What was written at `y` is drawn below(at, y) further down, and that is one of a few
        // amounts: with none of the fills on this level above it, or with those down to one of
        // them. The `y` that one of them holds for is the point; where none does, the point is
        // in the margin under a container.
        float y = p.y - placed[at].base;
        bool found = below(at, y) == placed[at].base;
        for (int i = 1; i < count && !found; ++i) {
            const Placed& c = placed[i];
            if (!c.kind || c.on != at || i == at) continue;
            const float down = below(at, c.max.y);
            y = p.y - down;
            found = below(at, y) == down;
        }
        // The rows a part's margins add under it are on its last row.
        for (int i = 1; i < count && !found; ++i) {
            const Placed& c = placed[i];
            if (!c.part || c.kind != 2 || c.on != at) continue;
            const float top = c.max.y - 0.5f + below(at, c.max.y - 1.0f);
            y = c.max.y - 1.0f;
            found = p.y >= top && p.y < top + c.after;
        }
        if (!found) return false;
        const ImVec2 written(p.x - placed[at].cx, y);
        for (int i = 1; i < count; ++i) {
            const Placed& c = placed[i];
            if (c.kind == 2 && !c.part && c.on == at && written.x >= c.min.x && written.y >= c.min.y && written.x < c.max.x && written.y < c.max.y)
                return false;
        }
        p = written;
        return true;
    }
    // --- The reflow: fonts are drawing, not layout (relative_style.h: Style::text) -----------------
    // The body laid out what it wrote; what is drawn at another size makes its room as the run
    // ends. What resizes: each text run (Style::texts), the item that holds it (Style::items: a
    // frame grows with its label) and each view called here that is drawn at another size than
    // written (`children_drawn`, add_child_image). Vertically everything moves: the spans of what
    // resized are `bands` (overlapping ones merged, changed by the largest change among them), y
    // maps linearly inside a band and shifts by the changes above it below (`down`, `up`). Across,
    // only where ImGui flows: an item that follows another on its line (SameLine with no offset)
    // moves right by what grew before it; what is placed at coordinates stays. Text is not
    // stretched, and anything that is not text keeps its written size unless it holds what
    // resized (`reshape`). Levers: the grain (what records a span in `reflow`), how a band changes
    // (the merge in `reflow`), what stretches and what moves whole (`reshape`).
    struct Grown { ImVec2 min, max, drawn; int first, last; };
    std::vector<Grown> children_drawn;  // the views called here drawn at another size: written rectangle, drawn size, image vertices
    // And where the last run drew them: each moved whole, by `dy`, not stretched (reshape). Kept
    // for the pointer until the next run ends: a point on one is that point of the view (unflow).
    struct Image { ImVec2 min, max; float dy; };
    std::vector<Image> images;
    struct Band { float top, bottom, change, before; };
    std::vector<Band> bands;
    std::vector<ImVec2> item_grow;      // per item (Style::items): how much larger it is drawn
    std::vector<float> item_shift;      // and how far right it moves
    bool reflowed = false;              // the last finished run drew something at another size: `bands` hold it
    bool texted = false;                // and its text runs and items: `item_grow` and `item_shift` hold them
    float wider = 0.0f;                 // how much further right its rightmost item is drawn than written (drawn_of)
    bool itemized = false;              // `wider` is known from the items (a run with fonts)
    // What the last run drew wider or moved across (an item, a text run outside one): written from
    // `min` to `max`, drawn from `left` to `right`. Kept for the pointer until the next run ends.
    struct Flowed { ImVec2 min, max; float left, right; };
    std::vector<Flowed> flowed;
    ImVec2 drawn_size;                  // what end_view reported as drawn
    // A view called here is drawn from `a` to `c` as written and `drawn` large (add_child_image),
    // its image the vertices `first` to `last`.
    void child_drawn(ImVec2 a, ImVec2 c, ImVec2 drawn, int first, int last) {
        if (fabsf(drawn.x - (c.x - a.x)) <= 1.0f && fabsf(drawn.y - (c.y - a.y)) <= 1.0f) return;
        children_drawn.push_back(Grown{a, c, drawn, first, last});
    }
    // Where what is written at `y` is drawn, and the reverse.
    float down(float y) const {
        int low = 0, high = (int)bands.size();
        while (low < high) { const int mid = (low + high) / 2; if (bands[mid].top < y) low = mid + 1; else high = mid; }
        if (low == 0) return y;
        const Band& b = bands[low - 1];
        if (y < b.bottom) return y + b.before + (y - b.top) * b.change / (b.bottom - b.top);
        return y + b.before + b.change;
    }
    float up(float y) const {
        int low = 0, high = (int)bands.size();
        while (low < high) { const int mid = (low + high) / 2; if (bands[mid].top + bands[mid].before < y) low = mid + 1; else high = mid; }
        if (low == 0) return y;
        const Band& b = bands[low - 1];
        const float top = b.top + b.before, tall = b.bottom - b.top;
        if (y < top + tall + b.change && tall + b.change > 0.0f) return b.top + (y - top) * tall / (tall + b.change);
        return y - b.before - b.change;
    }
    void reflow() {
        reflowed = false;
        bands.clear();
        flowed.clear();
        images.clear();
        wider = 0.0f; itemized = false;
        const bool texts = texted = styling && style.fonts && !style.texts.empty();
        if (!texts && children_drawn.empty()) return;
        bool across = false;
        if (texts) {
            const auto& items = style.items;
            item_grow.assign(items.size(), ImVec2(0, 0));
            for (const auto& run : style.texts) {
                const ImVec2 d(run.drawn.x - run.written.x, run.drawn.y - run.written.y);
                if (d.x == 0.0f && d.y == 0.0f) continue;
                if (run.item >= 0) {
                    ImVec2& g = item_grow[run.item];
                    if (fabsf(d.x) > fabsf(g.x)) g.x = d.x;
                    if (fabsf(d.y) > fabsf(g.y)) g.y = d.y;
                } else if (d.y != 0.0f) bands.push_back(Band{run.pos.y, run.pos.y + run.written.y, d.y, 0.0f});
                across = across || d.x != 0.0f;
            }
            for (size_t k = 0; k < items.size(); ++k)
                if (item_grow[k].y != 0.0f) bands.push_back(Band{items[k].min.y, items[k].max.y, item_grow[k].y, 0.0f});
            item_shift.assign(items.size(), 0.0f);
            for (size_t k = 1; k < items.size(); ++k)
                if (items[k].flows) item_shift[k] = item_shift[k - 1] + item_grow[k - 1].x;
            for (size_t k = 0; k < items.size(); ++k)
                if (item_shift[k] != 0.0f || item_grow[k].x != 0.0f)
                    flowed.push_back(Flowed{items[k].min, items[k].max, items[k].min.x + item_shift[k], items[k].max.x + item_shift[k] + item_grow[k].x});
            for (const auto& run : style.texts)
                if (run.item < 0 && run.drawn.x != run.written.x)
                    flowed.push_back(Flowed{run.pos, ImVec2(run.pos.x + run.written.x, run.pos.y + run.written.y), run.pos.x, run.pos.x + run.drawn.x});
            // The rightmost item as drawn against as written: a view called here (its item follows
            // its image) by the size it is drawn at.
            float written_right = -FLT_MAX, drawn_right = -FLT_MAX;
            size_t ch = 0;
            for (size_t k = 0; k < items.size(); ++k) {
                float right = items[k].max.x + item_shift[k] + item_grow[k].x;
                if (ch < children_drawn.size() && items[k].vertex >= children_drawn[ch].last
                    && fabsf(items[k].min.x - children_drawn[ch].min.x) < 1.0f && fabsf(items[k].min.y - children_drawn[ch].min.y) < 1.0f)
                    right = children_drawn[ch].min.x + item_shift[k] + children_drawn[ch++].drawn.x;
                written_right = ImMax(written_right, items[k].max.x);
                drawn_right = ImMax(drawn_right, right);
            }
            for (; ch < children_drawn.size(); ++ch) drawn_right = ImMax(drawn_right, children_drawn[ch].min.x + children_drawn[ch].drawn.x);
            if (!items.empty()) { wider = drawn_right - written_right; itemized = true; }
        }
        for (const Grown& c : children_drawn) {
            const float change = c.drawn.y - (c.max.y - c.min.y);
            if (change != 0.0f) bands.push_back(Band{c.min.y, c.max.y, change, 0.0f});
            across = across || c.drawn.x != c.max.x - c.min.x;
        }
        if (bands.empty() && !across) return;
        // Overlapping spans are one band, changed by the largest change among them.
        std::sort(bands.begin(), bands.end(), [](const Band& a, const Band& b) { return a.top < b.top; });
        size_t kept = 0;
        for (size_t k = 0; k < bands.size(); ++k) {
            if (kept && bands[k].top < bands[kept - 1].bottom - 0.5f) {
                Band& b = bands[kept - 1];
                b.bottom = ImMax(b.bottom, bands[k].bottom);
                b.change = ImMax(b.change, bands[k].change);
            } else bands[kept++] = bands[k];
        }
        bands.resize(kept);
        float before = 0.0f;
        for (Band& b : bands) {
            if (b.bottom - b.top < 0.5f) b.bottom = b.top + 0.5f;
            b.before = before;
            before += b.change;
        }
        for (const Grown& c : children_drawn) {
            const float dy = down(c.min.y) - c.min.y;
            images.push_back(Image{ImVec2(c.min.x, c.min.y + dy), ImVec2(c.min.x + c.drawn.x, c.min.y + dy + c.drawn.y), dy});
        }
        reflowed = true;
        reshape(texts);
    }
    // How the reflow draws what is written from `a` to `c` and is no text run and no view's image,
    // with `item` the last item recorded before it (-1: none): in an item that it hugs it grows
    // with the item (its right half `grow` further right) and any other in it moves whole by its
    // middle, and outside any item it stretches when it holds a whole band (a box around rows)
    // and moves whole by its middle otherwise. Across, it moves `dx`; down, through `down` when
    // it `stretches`, else by `dy`.
    struct Reshaped { float dx, grow, dy; bool stretches; };
    Reshaped reshaped(ImVec2 a, ImVec2 c, int item) const {
        const ImVec2 middle((a.x + c.x) * 0.5f, (a.y + c.y) * 0.5f);
        if (item >= 0) {
            const auto& m = style.items[item];
            if (a.x >= m.min.x - STYLE_EDGE && a.y >= m.min.y - STYLE_EDGE && c.x <= m.max.x + STYLE_EDGE && c.y <= m.max.y + STYLE_EDGE) {
                if (fabsf(a.x - m.min.x) <= STYLE_HUG && fabsf(a.y - m.min.y) <= STYLE_HUG
                    && fabsf(c.x - m.max.x) <= STYLE_HUG && fabsf(c.y - m.max.y) <= STYLE_HUG)
                    return Reshaped{item_shift[item], item_grow[item].x, 0.0f, true};
                return Reshaped{item_shift[item], 0.0f, down(middle.y) - middle.y, false};
            }
        }
        int low = 0, high = (int)bands.size();
        while (low < high) { const int mid = (low + high) / 2; if (bands[mid].top < a.y - STYLE_EDGE) low = mid + 1; else high = mid; }
        if (low < (int)bands.size() && bands[low].bottom <= c.y + STYLE_EDGE) return Reshaped{0.0f, 0.0f, 0.0f, true};
        return Reshaped{0.0f, 0.0f, down(middle.y) - middle.y, false};
    }
    // A level's rectangle as the reflow draws its box (`vertex` its first vertex, or where it opened).
    void reflow_box(ImVec2& a, ImVec2& c, int vertex) const {
        int item = -1;
        if (texted) {
            int low = 0, high = (int)style.items.size();
            while (low < high) { const int mid = (low + high) / 2; if (style.items[mid].vertex <= vertex) low = mid + 1; else high = mid; }
            item = low - 1;
        }
        const Reshaped r = reshaped(a, c, item);
        a.x += r.dx; c.x += r.dx + r.grow;
        if (r.stretches) { a.y = down(a.y); c.y = down(c.y); }
        else { a.y += r.dy; c.y += r.dy; }
    }
    // Move the vertices of the view's own list: a text run by where its top is drawn (and its
    // item's move right), a view's image the same, and any other shape as `reshaped` says.
    void reshape(bool texts) {
        static const std::vector<Style::TextRun> no_runs;
        static const std::vector<Style::Item> no_items;
        const auto& runs = texts ? style.texts : no_runs;
        const auto& items = texts ? style.items : no_items;
        ImDrawVert* vertices = draw.VtxBuffer.Data;
        const ImDrawIdx* indices = draw.IdxBuffer.Data;
        size_t r = 0, ch = 0, it = 0;
        auto move = [&](int first, int last, float dx, float dy) {
            if (dx == 0.0f && dy == 0.0f) return;
            for (int v = first; v <= last; ++v) { vertices[v].pos.x += dx; vertices[v].pos.y += dy; }
        };
        auto shape = [&](int first, int last) {
            while (r < runs.size() && runs[r].last <= first) ++r;
            if (r < runs.size() && runs[r].first <= first && last < runs[r].last) {
                const auto& run = runs[r];
                move(first, last, run.item >= 0 ? item_shift[run.item] : 0.0f, down(run.pos.y) - run.pos.y);
                return;
            }
            while (ch < children_drawn.size() && children_drawn[ch].last < first) ++ch;          // last: its image's last vertex
            if (ch < children_drawn.size() && children_drawn[ch].first <= first && last <= children_drawn[ch].last) {
                move(first, last, 0.0f, down(children_drawn[ch].min.y) - children_drawn[ch].min.y);
                return;
            }
            ImVec2 a = vertices[first].pos, c = a;
            for (int v = first + 1; v <= last; ++v) {
                const ImVec2& p = vertices[v].pos;
                a.x = ImMin(a.x, p.x); a.y = ImMin(a.y, p.y); c.x = ImMax(c.x, p.x); c.y = ImMax(c.y, p.y);
            }
            while (it + 1 < items.size() && items[it + 1].vertex <= first) ++it;
            const Reshaped to = reshaped(a, c, it < items.size() && items[it].vertex <= first ? (int)it : -1);
            if (!to.stretches) { move(first, last, to.dx, to.dy); return; }
            const float middle = (a.x + c.x) * 0.5f;
            for (int v = first; v <= last; ++v) {
                ImVec2& p = vertices[v].pos;
                p.x += to.dx + (p.x > middle ? to.grow : 0.0f);
                p.y = down(p.y);
            }
        };
        for (ImDrawCmd& cmd : draw.CmdBuffer) {
            if (cmd.UserCallback) continue;
            cmd.ClipRect.y = down(cmd.ClipRect.y);
            cmd.ClipRect.w = down(cmd.ClipRect.w);
            int first = -1, last = -1;
            for (unsigned int at = 0; at + 2 < cmd.ElemCount; at += 3) {
                const ImDrawIdx* corner = indices + cmd.IdxOffset + at;
                const int low = (int)cmd.VtxOffset + ImMin(corner[0], ImMin(corner[1], corner[2]));
                const int high = (int)cmd.VtxOffset + ImMax(corner[0], ImMax(corner[1], corner[2]));
                if (first >= 0 && (low > last || high < first)) { shape(first, last); first = -1; }
                if (first < 0) { first = low; last = high; }
                else { first = ImMin(first, low); last = ImMax(last, high); }
            }
            if (first >= 0) shape(first, last);
        }
    }
    // The point of the layout that is drawn at `p` (the reverse of the reflow): on a view called
    // here drawn at another size, back by its move; elsewhere y back through the bands, and inside
    // an item or a run drawn wider, x back linearly across it.
    void unflow(ImVec2& p) const {
        for (const Image& i : images)
            if (p.x >= i.min.x && p.y >= i.min.y && p.x < i.max.x && p.y < i.max.y) { p.y -= i.dy; return; }
        p.y = up(p.y);
        for (const Flowed& f : flowed)
            if (p.y >= f.min.y && p.y < f.max.y && p.x >= f.left && p.x < f.right) {
                p.x = f.min.x + (p.x - f.left) * (f.max.x - f.min.x) / (f.right - f.left);
                return;
            }
    }
    // How large the run is drawn, written `measured`: down by the bands, across to what grew furthest.
    ImVec2 drawn_of(ImVec2 measured) const {
        if (!reflowed) return measured;
        // A height the run was given (8192: one that wraps, its content's) is drawn where its bottom
        // maps; across, its rightmost item moves (`wider`), or with no items known a view grows it.
        const float h = given.y < 8192.0f ? given.y : measured.y;
        ImVec2 out(measured.x > 0.0f ? measured.x + wider : measured.x, h > 0.0f ? down(h) : h);
        if (!itemized) for (const Grown& c : children_drawn) out.x = ImMax(out.x, c.min.x + c.drawn.x);
        return out;
    }
    // A position of the host as the views above this one and this one wrote it.
    ImVec2 written(ImVec2 p) const {
        if (above) p = above->written(p);
        ImVec2 inside(p.x - origin.x, p.y - origin.y);
        return (cascaded || reflowed) && unmap(inside) ? shifted(inside, origin) : p;
    }
    // A pointer position of the frame this view is called in, in the view's own layout: where its
    // body wrote what is drawn under the pointer now.
    ImVec2 local(ImVec2 p, ImVec2 delta) const {
        if (!parent && above) p = above->written(p);
        p = shifted(p, ImVec2(-delta.x, -delta.y));
        if ((cascaded || reflowed) && !unmap(p)) p = ImVec2(-FLT_MAX, -FLT_MAX);
        return p;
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
            around = parent->chain; flow = parent->items;
            deep = parent->deep + parent->taken;
            surrounded = false;
            reaching(parent->origin, parent->given, ImVec2(parent->band.r + parent->reach.r + flow.r, parent->band.b + parent->reach.b + flow.b));
        } else if (surrounded) {
            deep = above_deep;
            reaching(above_origin, above_given, above_clear);
        } else {
            deep = 0;
        }
        // A popup or a floating window is in no flow and has no place among the items around it:
        // its margin is the one around its own items.
        if (portal) flow = reach = Sides{0, 0, 0, 0};
        if (!margined && flow.none() && reach.none()) return;
        if (margined) {
            // The view's own margin, where the flags step margins at a view (StyleFlags.margin).
            taken = (style_flag_masks()[STEP_margin] & 1 << LEVEL_view) && style.room(edge, edge_shape, edges, around, 1 << LEVEL_view, deep, margin);
            chain = taken ? margin : around;
        }
        if (styling) {
            for (Level& level : style.levels) level.edge = chain;       // its ground and its tint
            style.space(edge, edge_shape, edges, margined);
        }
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
        around = above.chain;
        above_deep = above.deep + above.taken;
        surrounded = true;
        above_origin = above.origin; above_given = above.given;
        above_clear = ImVec2(above.band.r + above.reach.r + flow.r, above.band.b + above.reach.b + flow.b);
    }
    // The margin of the runs from now on: a rule (borrowed) asked for each side, the fixed sides
    // when it is null, or none (`on` false).
    void remargin(void* rule_, int shape_, float l, float t, float r, float b, bool on, bool scrolls_) {
        edge = rule_; edge_shape = shape_; edges = {l, t, r, b}; margined = on; scrolls = scrolls_;
    }
    // The margin around the items laid out from here on in the run that is drawing: a style pushed
    // or popped inside the view's body. The run's own margin is the one it began with.
    void margins(void* rule_, int shape_, float l, float t, float r, float b, bool on) {
        if (!active || capture_top() != this) return;
        Sides fixed = {l, t, r, b};
        bool own = on && margined && rule_ == edge && shape_ == edge_shape && fixed == edges;
        Sides pushed = {0, 0, 0, 0};
        if (on && !own) style.room(rule_, shape_, fixed, chain, 1 << LEVEL_style, deep + taken, pushed);
        lay(own ? margin : pushed);
        if (styling) style.space(rule_, shape_, fixed, on);
    }
    // The view's own background (extended sRGB and alpha), inside its margin: the raster paints a
    // view's whole rectangle, so one that is inset draws it here, after the run that measured it.
    // It wraps what the run drew: its size as drawn (drawn_of), the reflow's and the margins'.
    // `wide` / `tall`: the view is as large as its content along that axis. False: it is not inset.
    bool paint(float r, float g, float b, float a, bool wide, bool tall) {
        if (paint_at < 0 || paint_at + 4 > draw.VtxBuffer.Size) return false;
        const ImVec2 size(wide ? ImMin(drawn_size.x, given.x) : given.x - reach.r,
                          tall ? drawn_size.y : (reflowed ? down(given.y) : given.y) - reach.b);
        ImVec2 near(band.l, band.t);
        ImVec2 far(size.x - band.r, size.y - band.b);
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
    bool end_view(bool end_if_idle, float* width, float* height, bool* live, float* drawn_width = nullptr, float* drawn_height = nullptr) {
        if (!active || capture_top() != this || ImGui::GetCurrentContext() != context)
            throw std::runtime_error("Unbalanced DrawCapture scope");
        cascade();
        leave();
        measured = ImGui::GetItemRectSize();
        if (measured.y > 0.0f) measured.y += grown;
        // What it drew, and the margins after it: the last item's, and the view's own.
        if (measured.x > 0.0f) measured.x += items.r + band.r;
        if (measured.y > 0.0f) measured.y += items.b + band.b;
        *width = measured.x; *height = measured.y;
        drawn_size = drawn_of(measured);
        if (drawn_width) { *drawn_width = drawn_size.x; *drawn_height = drawn_size.y; }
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
        shift_window(child, origin);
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
        if (fonted && style.levels.size() > 1) font_own = fonts.levels[style.font_of(1)];
        font_end();
        if (!laid) cascade();
        style_margin() = margin_above;
        if (parent && context->ActiveId && context->ActiveIdIsAlive == context->ActiveId)
            parent->child_active = context->ActiveId;
        if (!context->ActiveIdIsAlive && previous_alive == context->ActiveId)
            context->ActiveIdIsAlive = previous_alive;
        begun_frame = context->FrameCount; begun_origin = origin;
        for (int i = layout.ChildWindows.Size; i < window->DC.ChildWindows.Size; ++i)
            detach_child(window->DC.ChildWindows[i]);
        floating = floats(true);
        if (parent) parent->handled_children.insert(parent->handled_children.end(), handled_children.begin(), handled_children.end());
        // Child windows remain part of the host frame's navigation/window tree.
        layout.ChildWindows = window->DC.ChildWindows;
        style_top() = nullptr;      // the clip begin pushed before the view's list was the window's
        draw.PopClipRect();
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
        capture_top() = parent;
        active = false;
        style_end();
    }
};

// The font in force here, by its number (relative_style.h: font_token): in the styled run of a
// view the one its text is drawn at now (Style::font_now), outside any view a loose style's, and
// anywhere else the font ImGui has.
inline unsigned font_here() {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context || !context->Font) return 0;
    // A host asks at every view call, and most calls are under one font: the last answer is kept
    // while the font, its level in the run and what the host told are the same.
    static thread_local struct { ImFont* font; FontLevel level; bool run; unsigned told, first, token; } last = {};
    Style* s = style_top();
    const FontRun* run = s && s->fonts ? s->fonts : font_top();
    const FontLevel level = !run ? font_level(context->Font) : run == font_top() ? run->levels.back() : run->levels[s->font_now()];
    if (last.token && last.font == context->Font && last.run == (run != nullptr) && last.told == fonts_told()
        && last.first == font_tokens().first && (!run || LevelSame()(last.level, level)))
        return last.token;
    last = {context->Font, level, run != nullptr, fonts_told(), font_tokens().first, font_token(level, context->Font)};
    return last.token;
}

// What a view called here begins on, by one number (relative_style.h: Ground): the font in force
// (font_here) and the level the run that is drawing is on, resolved. 0 outside a frame.
inline unsigned style_level() {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context) return 0;
    Style* s = style_top();
    if (s) s->unframe();
    const unsigned font = font_here();
    // Most calls are on a level already numbered: the last answer is kept while the font, the
    // drawing run, its level and that level's resolution (Style::serial) are the same.
    static thread_local struct { unsigned font; const Style* style; int at; unsigned serial, first, token; } last = {};
    if (last.token && last.font == font && last.style == s && (!s || (last.at == s->at && last.serial == s->serial))
        && last.first == ground_tokens().first)
        return last.token;
    Ground called;
    memset(&called, 0, sizeof called);
    called.font = font;
    if (s && !s->levels.empty()) {
        const int at = s->at;
        s->tone(at); s->round(at); s->stroke(at);
        const Level& l = s->levels[at];
        called.written = l.written; called.styled = l.styled;
        called.corners = l.corners; called.rounded = l.rounded;
        called.stroke = l.stroke; called.stroked = l.stroked;
        called.styled_run = 1;
    }
    const unsigned token = ground_token(called);
    last = {font, s, s ? s->at : 0, s ? s->serial : 0, ground_tokens().first, token};
    return token;
}

// A view called here was drawn on `list` from `first` to `last` (its image), written from `a` to
// `c` and drawn `drawn` large: the reflow of the view drawing it makes its room (RetainedCapture::child_drawn).
inline void child_drawn_here(const ImDrawList* list, ImVec2 a, ImVec2 c, ImVec2 drawn, int first, int last) {
    RetainedCapture* capture = capture_top();
    if (capture && list == &capture->draw && last > first) capture->child_drawn(a, c, drawn, first, last - 1);
}
// A view called here at `a` to `c` as written is drawn `drawn` large where its image is not drawn
// here (a view that scrolls composes its children): its room is made all the same.
inline void child_drawn_beside(ImVec2 a, ImVec2 c, ImVec2 drawn) {
    RetainedCapture* capture = capture_top();
    if (capture && capture->active) {
        const int at = capture->draw.VtxBuffer.Size;
        capture->child_drawn(a, c, drawn, at, at - 1);
    }
}

// The fonts of a style that is pushed outside any view (the body of a host that draws on every
// frame): the text drawn there is ImGui's own, so the font is pushed for it here. One run for
// all of them, each push a level of it; the views called there begin with its top (font_here).
struct FontLoose {
    FontRun run;
    Style style;        // no view's: a font rule names `parent` and `delta` alone
    int depth = 0;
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
    if (!loose.depth) loose.run.begin(by, font_level(context->Font), &loose.style);
    else loose.run.by = by;
    ImFont* opened = loose.run.enter(which, context->Font, place);
    font_top() = nullptr;
    ImGui::PushFont(opened);
    font_top() = &loose.run;
    ++loose.depth;
}
// The last of them ends: `by` are the rules of the one under it.
inline void font_loose_close(const FontRules& by) {
    FontLoose& loose = font_loose();
    if (!loose.depth || capture_top()) return;
    font_top() = nullptr;
    ImGui::PopFont();
    loose.run.levels.pop_back();
    loose.run.by = by;
    font_top() = --loose.depth ? &loose.run : nullptr;
}
}
