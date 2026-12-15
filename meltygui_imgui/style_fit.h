#pragma once
// Trial F2 (branch styling-w1-f2, docs/GUI_STYLING_TRIALS.md "Fit"): keep the footprint, spend slack.
//
// A relative font draws text at another size than the code measured it with: the code measures
// with the layout font (ImGui::CalcTextSize), the text is drawn with the font of the fill it is on.
// Nothing here moves a box, an item or a hit rectangle. It places what is drawn inside the room
// its box already has, in this order, and gives each back as the text shrinks again:
//   1. text on a fill (fit_text): a label keeps its written place while the trailing inset holds
//      it, then gives up the leading inset, then overflows as written (no clip, no smaller font).
//   2. a wrapped paragraph that crosses the bottom of its box (fit_wrap): the wrap widens into the
//      trailing inset, as far as the clip ImGui already has.
//   3. a child window of a set height that cannot scroll (fit_child_begin / fit_child_end): its
//      content starts higher, up to the top padding, and only then its lines close up (fit_plan).
//      The height is the one its last run measured; a run whose content came out another height
//      asks for one more run (Style::refit). Past that the window clips as it always did.
// Everything is a function of what the run submits: no state decides a place but the measured
// height of (3), so a value reached from either side, or fresh, is drawn the same once settled.
// With FIT_OFF, with no relative font, and for text drawn at the size it was measured with,
// nothing is asked and nothing moves.
//
// Levers: FIT_LABEL (how tall a fill may be and still be one label's own box), FIT_EVEN (insets
// this close are a centred label), the order above, and fit_axis for what each mode does.
#include "imgui_internal.h"
#include <cstdlib>

namespace meltygui {

// FIT_HOLD: the leading inset stays until room runs out. FIT_CENTER: the text keeps its middle.
// FIT_ANCHOR: a label written with even insets keeps its middle, any other holds its nearer inset.
enum { FIT_OFF = 0, FIT_HOLD = 1, FIT_CENTER = 2, FIT_ANCHOR = 3 };
enum { FIT_TEXT = 1, FIT_WRAP = 2, FIT_CHILD = 3 };
const float FIT_LABEL = 2.0f;   // a fill under this many lines of the text is the label's own box
const float FIT_EVEN = 2.0f;    // pixels

// What one placement did, for the report (style_fit_report): requested, resolved, drawn.
//   FIT_TEXT:  from/to the written and the drawn top left, authored/styled the two sizes.
//   FIT_WRAP:  from.x/to.x the wrap width before and after, authored/styled the paragraph's size before and after.
//   FIT_CHILD: from.y/to.y where the content would start and where it starts, from.x/to.x the spacing between
//              lines before and after, styled.y the content's height, authored.y the room, level the line breaks.
// missing: what the drawn content still lacks in the box per axis. surplus: what the box has left over.
struct FitRow { int kind, level; float box[4], from[2], to[2], authored[2], styled[2], missing[2], surplus[2]; };

struct Fit {
    int mode = FIT_OFF;
    int flowing = 0;                // ImGui::TextEx is drawing: that text is laid out at its styled size already
    bool keep = false;              // rows are wanted (style_fit_report turns it on)
    std::vector<FitRow> rows;
    // A child window this pass holds. `content`: the height of what its last run laid out, as it is with
    // the full spacing. `gaps`: the line breaks in it. `shift` and `squeeze`: what this run spends.
    struct Child { float content = -1.0f, room = 0.0f, spare = 0.0f, spacing = 0.0f, shift = 0.0f, squeeze = 0.0f, line = 0.0f; int lines = 0, gaps = 0; bool pushed = false; };
    std::unordered_map<ImGuiID, Child> children;
    struct Open { ImGuiWindow* window; Child* held; };
    std::vector<Open> open;         // the held children being drawn, innermost last
    void row(const FitRow& made) { if (keep && rows.size() < 8192) rows.push_back(made); }
};
// This build is the trial's candidate: FIT_ANCHOR unless MELTY_F2_FIT names another mode
// (off, hold, center, anchor) or style_fit_set changes it while the app runs.
inline int fit_default() {
    const char* named = getenv("MELTY_F2_FIT");
    static const char* const names[] = {"off", "hold", "center", "anchor"};
    for (int mode = 0; named && mode < 4; ++mode) if (!strcmp(named, names[mode])) return mode;
    return FIT_ANCHOR;
}
inline Fit& fit_state() {
    static Fit value;
    static bool told = false;
    if (!told) { told = true; value.mode = fit_default(); }
    return value;
}
inline void style_fit_set(int mode) { fit_state().mode = mode; }
inline int style_fit_get() { return fit_state().mode; }
struct FitFlow {        // around ImGui::TextEx's drawing
    FitFlow() { ++fit_state().flowing; }
    ~FitFlow() { --fit_state().flowing; }
};

// One axis of a text: written at `a0` with size `s0`, drawn with size `s1`, in the box b0..b1.
// `own`: the box is this label's own (one line high). Any other box is shared with neighbours
// this pass cannot see: across it stays as written, and down the line keeps its middle, so what
// ImGui laid beside it with the layout font (a check box, an icon, a frame) stays level with it.
inline float fit_axis(int mode, bool own, bool down, float a0, float s0, float s1, float b0, float b1) {
    const float lead = a0 - b0, trail = b1 - (a0 + s0), grow = s1 - s0, size = b1 - b0;
    if (!own || lead < -0.5f || trail < -0.5f)      // shared, or written past its box already: nothing to spend
        return down && mode != FIT_HOLD ? a0 - grow * 0.5f : a0;
    int how = mode;
    if (how == FIT_ANCHOR) how = fabsf(lead - trail) < FIT_EVEN ? FIT_CENTER : lead <= trail ? FIT_HOLD : -FIT_HOLD;
    if (how == FIT_CENTER)      // the middle stays; an edge stops it; past the box it overflows both ways alike
        return s1 > size ? b0 + (size - s1) * 0.5f : ImClamp(a0 - grow * 0.5f, b0, b1 - s1);
    if (how == FIT_HOLD)        // the trailing inset goes first, then the leading one, then it overflows at the end
        return a0 + s1 <= b1 ? a0 : ImMax(b0, b1 - s1);
    const float start = a0 - grow;      // written against the far edge: the mirror of FIT_HOLD
    return start >= b0 ? start : s1 <= size ? b0 : b1 - s1;
}

// Where a text written at `pos` in `written` is drawn in `styled`, on the fill `on` of `style`.
inline ImVec2 fit_text(const Style& style, int on, ImVec2 pos, const ImFont* written, float written_size,
                       const ImFont* styled, float styled_size, const char* begin, const char* end) {
    Fit& fit = fit_state();
    const Level& box = style.levels[on];
    const ImVec2 was = written->CalcTextSizeA(written_size, FLT_MAX, 0.0f, begin, end);
    const ImVec2 now = styled->CalcTextSizeA(styled_size, FLT_MAX, 0.0f, begin, end);
    const bool own = box.kind != 0 && box.max.y - box.min.y < FIT_LABEL * ImMax(was.y, now.y);
    ImVec2 to = pos;        // FIT_OFF with rows wanted: measured, drawn as written
    if (fit.mode)
        to = ImVec2(fit_axis(fit.mode, own, false, pos.x, was.x, now.x, box.min.x, box.max.x),
                    fit_axis(fit.mode, own, true, pos.y, was.y, now.y, box.min.y, box.max.y));
    if (to.x != pos.x) to.x = floorf(to.x + 0.5f);      // glyphs stay on whole pixels
    if (to.y != pos.y) to.y = floorf(to.y + 0.5f);
    if (fit.keep) {
        FitRow made = {FIT_TEXT, on, {box.min.x, box.min.y, box.max.x, box.max.y}, {pos.x, pos.y}, {to.x, to.y},
                       {was.x, was.y}, {now.x, now.y}, {}, {}};
        const float lo[2] = {box.min.x, box.min.y}, hi[2] = {box.max.x, box.max.y}, at[2] = {to.x, to.y}, size[2] = {now.x, now.y};
        for (int axis = 0; axis < 2; ++axis) {
            made.missing[axis] = ImMax(0.0f, lo[axis] - at[axis]) + ImMax(0.0f, at[axis] + size[axis] - hi[axis]);
            made.surplus[axis] = ImMax(0.0f, at[axis] - lo[axis]) + ImMax(0.0f, hi[axis] - at[axis] - size[axis]);
        }
        fit.row(made);
    }
    return to;
}

// A wrapped paragraph at `pos` that is `size` at `wrap` and crosses the bottom of its box: the
// widest wrap up to `most` (the clip ImGui has) is tried, and the narrowest that is as short is
// taken. `rise` is what the box's content was raised by (fit_child_begin): the decision is made
// as if it were not, so the wrap does not depend on the padding spent after it.
template<class Measure>
inline float fit_wrap(const Style& style, int level, ImVec2 pos, float rise, float wrap, float most, ImVec2& size, const Measure& measure) {
    Fit& fit = fit_state();
    const Level& box = style.levels[level];
    const float bottom = box.max.y;
    if (!fit.mode || pos.y + rise + size.y <= bottom || most <= wrap + 1.0f) return wrap;
    const ImVec2 widest = measure(most);
    if (widest.y >= size.y) return wrap;
    float low = wrap, high = most;      // `high` is as short as the widest
    for (int step = 0; step < 8 && high - low > 1.0f; ++step) {
        const float middle = floorf((low + high) * 0.5f);
        if (measure(middle).y <= widest.y) high = middle; else low = middle;
    }
    const ImVec2 made = measure(high);
    FitRow row = {FIT_WRAP, level, {box.min.x, box.min.y, box.max.x, box.max.y}, {wrap, pos.y}, {high, pos.y},
                  {size.x, size.y}, {made.x, made.y}, {0.0f, ImMax(0.0f, pos.y + rise + made.y - bottom)},
                  {ImMax(0.0f, most - high), ImMax(0.0f, bottom - pos.y - rise - made.y)}};
    fit.row(row);
    size = made;
    return high;
}

// What a child of `content` height with `gaps` line breaks spends to fit `room`: first the top
// padding (`spare`), whole pixels; then the spacing between its lines, each alike, down to none.
inline void fit_plan(float content, int gaps, float room, float scroll, float spare, float spacing, float& shift, float& squeeze) {
    const float missing = content - room - scroll;
    shift = content < 0.0f ? 0.0f : ImClamp(ceilf(missing), 0.0f, spare);
    squeeze = content < 0.0f || gaps <= 0 ? 0.0f : ImClamp((missing - shift) / (float)gaps, 0.0f, ImMax(0.0f, spacing));
}
// A child window of a set height that cannot scroll has begun (ImGui::BeginChildEx, after Begin):
// its content starts as much higher as its last run's content was too tall, within the top padding,
// and then its lines close up. What scrolling already shows of that is not spent twice.
inline void fit_child_begin(ImGuiWindow* child, ImGuiWindowFlags flags, int auto_fit_axises) {
    Fit& fit = fit_state();
    Style* style = style_top();
    if ((!fit.mode && !fit.keep) || !style || !style->letters || style->fit_aware || style->busy) return;
    if ((auto_fit_axises & (1 << ImGuiAxis_Y)) || !(flags & ImGuiWindowFlags_NoScrollbar) || child->BeginCount != 1 || child->SkipItems) return;
    Fit::Child& at = fit.children[child->ID];
    // A body that raised inside this child left it open: its spacing went with ImGui's style stack.
    fit.open.erase(std::remove_if(fit.open.begin(), fit.open.end(), [&](const Fit::Open& o) { return o.window == child; }), fit.open.end());
    const ImGuiStyle& look = ImGui::GetStyle();
    at.spare = ImMax(0.0f, child->WindowPadding.y - child->WindowBorderSize);
    at.room = child->Size.y - child->WindowPadding.y - child->WindowBorderSize;     // from the content's start to the clip
    at.spacing = look.ItemSpacing.y;
    fit_plan(at.content, at.gaps, at.room, child->Scroll.y, at.spare, at.spacing, at.shift, at.squeeze);
    if (!fit.mode) at.shift = at.squeeze = 0.0f;       // measured only
    at.lines = 0;
    at.line = -FLT_MAX;
    if (at.shift > 0.0f) {
        ImGuiWindowTempData& dc = child->DC;
        dc.CursorPos.y -= at.shift; dc.CursorStartPos.y -= at.shift; dc.CursorPosPrevLine.y -= at.shift;
        dc.CursorMaxPos.y -= at.shift; dc.IdealMaxPos.y -= at.shift;
    }
    // On ImGui's own stack, so a body that raises leaves the spacing as it found it.
    at.pushed = at.squeeze > 0.0f;
    if (at.pushed) ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(look.ItemSpacing.x, look.ItemSpacing.y - at.squeeze));
    fit.open.push_back({child, &at});
}
// The child being drawn, when this pass holds it (a set height, no scroll bar): else null.
inline Fit::Child* fit_child(const ImGuiWindow* child) {
    Fit& fit = fit_state();
    return !fit.open.empty() && fit.open.back().window == child ? fit.open.back().held : nullptr;
}
// An item is laid in `window` (ImGui::ItemSize): a new line of a held child is counted.
inline void fit_child_item(const ImGuiWindow* window) {
    if (Fit::Child* at = fit_child(window))
        if (window->DC.CursorPos.y != at->line) { at->line = window->DC.CursorPos.y; ++at->lines; }
}
// The child ends (ImGui::EndChild, before End): its content's height, as it is with its full
// spacing, is kept for the next run. One that needs another start or spacing than it was given
// asks for that run (Style::refit).
inline void fit_child_end(ImGuiWindow* child) {
    Fit& fit = fit_state();
    Fit::Child* held = fit_child(child);
    if (!held) return;
    Fit::Child& at = *held;
    fit.open.pop_back();
    if (at.pushed) ImGui::PopStyleVar();
    at.pushed = false;
    at.gaps = ImMax(0, at.lines - 1);
    const float drawn = child->DC.CursorMaxPos.y - child->DC.CursorStartPos.y;
    at.content = drawn + at.squeeze * (float)at.gaps;
    float shift, squeeze;
    fit_plan(at.content, at.gaps, at.room, child->Scroll.y, at.spare, at.spacing, shift, squeeze);
    if (fit.mode && (shift != at.shift || fabsf(squeeze - at.squeeze) > 0.01f))
        if (Style* style = style_top()) style->refit = true;
    if (fit.keep) {
        const float start = child->DC.CursorStartPos.y;
        FitRow row = {FIT_CHILD, at.gaps, {child->Pos.x, child->Pos.y, child->Pos.x + child->Size.x, child->Pos.y + child->Size.y},
                      {at.spacing, start + at.shift}, {at.spacing - at.squeeze, start},
                      {0.0f, at.room}, {0.0f, at.content}, {0.0f, ImMax(0.0f, drawn - at.room - at.shift)},
                      {0.0f, ImMax(0.0f, at.room + at.shift - drawn)}};
        fit.row(row);
    }
}

} // namespace meltygui
