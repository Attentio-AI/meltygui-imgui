#pragma once
// Relative styles: a colour is kept as its offset from the fill it is drawn on.
//
// While a Style is on top (style_top, set by a RetainedCapture for the run of its view), ImDrawList
// asks it for every colour it is about to write (the hooks in imgui_draw.cpp):
//   - fill(): an opaque filled rectangle is a level. Its colour is what the rule makes of the level
//     under it and of its own offset from that level as written. What is drawn inside it later sits on it.
//   - ink(): text can specify its own offset from the resolved fill or transform the incoming one.
//   - mark(): shapes follow the fill under them unless decoration changes their colour.
// A colour is worked on as extended Rec. 2020: Rec. 2020 primaries, the sRGB curve, no ceiling, so a result
// above white is packed as an HDR colour and nothing is clamped but black.
// Corner radii go the same way, with a rule of their own (Style::round): the four radii of a level
// are what that rule makes of the radii of the level under it and its own offsets from them; a
// mark's rectangle (an outline, a thin fill) keeps its written offset. Pixels, never under 0.
// So does the width of an outline (Style::outlined), the one mark a rule is asked for: what its rule
// makes of the outline of the fill it is drawn on and its own offset from that one as written.
//
//
// A font is relative to the font around it (FontRun, at the end of this file): its size and its
// weight are what their rules make of the font in force around it, as styled, and of its own
// offset from that font as written. Views, blocks and pushes set the layout font. Opaque fills
// step from the font below them for both flow text (TextEx) and draw-list glyphs.
//
// An effect is a fragment shader of the host's that draws a level in place of its fill (Look, below
// Level): the fill is written as a draw command of its own with a row of what the shader is given.
//
// Levers: EDGE and LEAST below; which shapes are levels is decided in ImDrawList::AddRectFilled.
#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <set>
#include <unordered_map>
#include <vector>

namespace meltygui {

const float STYLE_EDGE = 1.0f;      // pixels a shape may reach past a fill and still be drawn on it
const float STYLE_LEAST = 4.0f;     // a fill thinner than this is a mark (a caret, a rule), not a level
const float STYLE_HUG = 3.0f;       // pixels the bounds of a shape may be from a fill's and still be that fill's own (its outline)
const float STYLE_OUTLINE = 16.0f;  // and how far outside it on every side alike: a thick outline

struct Tone {
    float r, g, b, a = 1.0f;
    bool operator==(const Tone& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};
// The radii of a rectangle's corners: top left, top right, bottom right, bottom left.
struct Radii {
    float tl, tr, br, bl;
    bool operator==(const Radii& o) const { return tl == o.tl && tr == o.tr && br == o.br && bl == o.bl; }
    bool sharp() const { return tl <= 0.0f && tr <= 0.0f && br <= 0.0f && bl <= 0.0f; }
};
// A box can clip one axis. A decoration at the same origin, smaller
// on both axes, cannot own the item or change its input transform.
inline bool holds_item(ImVec2 lo, ImVec2 hi, ImVec2 start, ImVec2 end) {
    return start.x >= lo.x - STYLE_EDGE && start.y >= lo.y - STYLE_EDGE &&
           start.x < hi.x && start.y < hi.y &&
           (end.x <= hi.x + STYLE_EDGE || end.y <= hi.y + STYLE_EDGE);
}
// The margins of a box, in pixels.
struct Sides {
    float l, t, r, b;
    bool negative() const { return l < 0 || t < 0 || r < 0 || b < 0; }
    bool none() const { return l == 0.0f && t == 0.0f && r == 0.0f && b == 0.0f; }
    bool operator==(const Sides& o) const { return l == o.l && t == o.t && r == o.r && b == o.b; }
};
// A rule can ask for the total depth. A list counts only margins taken under that list.
struct MarginDepth {
    void* list = nullptr;
    int count = 0, total = 0;
    int at(void* stops) const { return !stops ? total : stops == list ? count : 0; }
    void take(void* stops) {
        count = stops ? at(stops) + 1 : 0;
        list = stops;
        ++total;
    }
};
// The margin around each item that the view which draws lays out in `window`, or none (`sides`
// null): ImGui::ItemSize and ImGui::SameLine put it between two items. A RetainedCapture sets it
// for its run (margin_enter) and gives it back as it ends.
struct ItemHit { ImGuiID id; ImVec2 min, max, start, end; };
struct ItemMargin {
    const Sides* sides = nullptr;
    const void* window = nullptr;
    float right = 0;     // the previous item, even across a style pop
    ImVec2 pad, extent;  // trailing room for a wrapped style block
    int depth = 0, last = -1;
    bool canvas = false;  // custom draw-list allocation with its own placement
    bool child = false;
    ImVec2 pull;         // trailing sides of a child view
    std::vector<ItemHit>* hits = nullptr;
    ImGuiID front = 0;
    const void* outside = nullptr;   // pointer outside this capture's painted clip
    bool behind(const void* owner, ImGuiID id) const {
        return front && id && id != front && owner == window;
    }
};
inline ItemMargin& style_margin() { static thread_local ItemMargin value; return value; }
// The shape being added was written by the view's code, not by an ImGui widget (core.pyx sets it
// around ImDrawList.add_rect_filled): only such a fill takes a margin.
inline bool& style_own() { static thread_local bool value = false; return value; }
inline void style_own_set(bool own) { style_own() = own; }
// The item being laid out is the room of a child view, which the host lays where the child is
// declared (core.pyx: child_dummy): in a view that scrolls that is not where it is drawn.
inline void style_child_set(bool child, float right, float bottom) {
    ItemMargin& margin = style_margin();
    margin.child = child;
    margin.pull = ImVec2(right, bottom);
}
// A font in force: its family, its size and weight as the code wrote them, and as styled
// (`faced`: the family it is drawn in), and its place on the stops.
// `family` -1: no font the host told. `size` 0: nothing is known of what is around.
// Tokens compare the participating stages, never the vector storage.
struct Step {
    unsigned id;
    float value;
    bool operator==(const Step& other) const {
        return id == other.id && memcmp(&value, &other.value, sizeof value) == 0;
    }
};
using Steps = std::vector<Step>;
struct FontLevel {
    int family = -1; float size = 0.0f, weight = 0.0f, sized = 0.0f, weighted = 0.0f;
    int faced = -1; float place = 0.0f;
    // Offsets from enclosing scopes survive a change of stop and an authored font push.
    float size_shift = 0.0f, weight_shift = 0.0f;
    // Under layers (FontRules::layered): its size and weight after each.
    Steps sizes, weights;
    size_t hash(size_t seed) const {
        ImU32 words[(offsetof(FontLevel, weight_shift) + sizeof(float)) / sizeof(ImU32)];
        memcpy(words, this, sizeof words);
        for (auto word : words) seed = (seed ^ word) * 1099511628211ull;
        for (auto steps : {&sizes, &weights}) {
            seed = (seed ^ steps->size()) * 1099511628211ull;
            for (const Step& step : *steps) {
                ImU32 bits;
                memcpy(&bits, &step.value, sizeof bits);
                seed = ((seed ^ step.id) * 1099511628211ull ^ bits) * 1099511628211ull;
            }
        }
        return seed;
    }
};
struct FontRun;
// --- Layers ----------------------------------------------------------------------------------------
// A style context is an ordered list of layers, outer first (MeltyGUI: core/styling/relative_style.py). A
// property of an element is folded through them (Style::fold): before the first layer it is the
// value as written, and each layer makes it rule(the parent's value after this layer, its own value
// before this layer less the parent's before it), or adds a fixed offset. A Trail is what an element
// keeps for the elements on it: its value after each layer, the layers by `id`, and how many of
// the elements down to it took an answer from each (`taken`: what a rule is given as `depth`).
// A list of stops tells the font run how far it can step.
struct Slot { void* rule = nullptr; int shape = 0, mask = 0; float add[4] = {0, 0, 0, 0}; unsigned id = 0; int stops = 0; };
using Slots = std::vector<Slot>;
struct Stage {
    float value[4] = {};
    unsigned id;
    int taken;
    bool operator==(const Stage& other) const {
        return id == other.id && taken == other.taken && memcmp(value, other.value, sizeof value) == 0;
    }
};
using Trail = std::vector<Stage>;

// An outline can leave no level of its own. Only the selected call needs its trail.
struct PickedStroke {
    int on = -1;
    float parent, styled, written, width;
    Trail below, steps;
};
inline PickedStroke& picked_stroke() {
    static thread_local PickedStroke pick;
    return pick;
}
// A fill: where it is, its colour as written and as drawn, its corners as written and as drawn.
// Its margin (retained_capture.h: cascade): `edge` is what the margin rule makes of the margin of
// the level it sits on (`on`). `kind` 0: the view's own ground or background; 1: a fill the view's
// code wrote under a margin; 2: any other; 3: a thin one of the view's (Style::line); 4: a
// separate draw list, styled in place without a placement pass. `holds`: an
// item was laid on it (Style::item). `stroke` and `stroked`: the width of the outline in force on
// it, as written and as drawn: its own (Style::outlined), else the one of the level under it.
// `look`: the first of its rows under an effect (Style::rows) plus one, or 0: it is drawn as a plain fill.
struct Level { ImVec2 min, max; Tone written, styled; Radii corners, rounded; Sides edge; int on, kind, holds; float stroke, stroked; int look; void* palette; void* rounding; int depth, radius_depth;
    // Nearest enclosing outline. An unoutlined fill passes this through unchanged.
    void* stroke_rule;
    int stroke_depth;
    int fills = 0;  // Nested opaque backgrounds, including those under a cached child.
    // Under layers (Style::layered): its colour, corners and outline after each layer.
    Trail tones, rounds, strokes;
    // A fill over the first row of a view as tall as its content: the view's background if it
    // reaches the last row, else a box. Known as the run ends (RetainedCapture::cascade_flow).
    bool maybe = false;
};

// --- Effects ---------------------------------------------------------------------------------------
// A level under effects is drawn by the host's raster with programs of the host's (MeltyGUI:
// core/styling/effect.py assembles them, native/gui_prototype/src/texture.rs draws them). Here its
// fill is written as it always is, in a draw command of its own whose texture is the address of a
// LookRow with the low bit set (look_tag: no texture object has an odd address). The raster copies
// the row with the command and draws those triangles with the row's program, so the shape, its
// corners and the smooth edge are the fill's own. A part that is drawn under the shape (`reach`)
// is a quad that far out, written before the fill, with a row of its own.
// A value is told as numbers or as a rule: a rule is asked with the value on the level around it
// that is under the same effects (`parent`; as written on the outermost).
// Levers: LOOK_VALUES, how many floats the values of one program hold.
const int LOOK_VALUES = 32;
// LOOK_UNDER: drawn under the shape, out to `reach`. LOOK_GROUND: such a part of the view's own ground (its
// tint, or a fill that covers the view: Level::kind 0), which the host's raster does not cut at the view's edge.
enum { LOOK_UNDER = 1, LOOK_GROUND = 2 };
// What the raster reads for one command, all 4 byte words (texture.rs: LookRow is the same).
struct LookRow {
    unsigned program, flags, count, index;  // the host's number of the program, LOOK_*, how many `values`, its place in Style::rows
    float rect[4], radii[4], reach;         // the shape in the view as drawn (min, max: a margin's cascade places it), its corners, how far out the quad is
    float values[LOOK_VALUES];              // the program's uniforms, in its order
};
inline int look_row_bytes() { return (int)sizeof(LookRow); }
struct LookValue { int count; float fixed[4], written[4]; void* rule; int shape; };
struct LookPart { unsigned program; bool under; float reach; std::vector<LookValue> values; };
// The effects of a style, as the host told them: the parts under the shape, then the one inside it
// (at most one). `id` is the host's number for them: two tellings of one are the same effects.
struct Look { unsigned id = 0; std::vector<LookPart> parts; };
inline ImTextureID look_tag(const LookRow* row) { return (ImTextureID)((uintptr_t)row | 1); }

// The arguments a rule can name: X(name, value). `parent` and `delta` are per value (a channel, a
// corner) and are given where the rule is asked (Style::add), so their `value` is not read. Any
// other is one line here, with `value` a float read from `s`, the Style of the view that draws:
//     X(count, (float)s.levels.size())
// `kind` and `depth` are a margin rule's (Style::room): what it is asked for, and how many margins
// are around that.
// A rule is given the ones its signature names (core.pyx: style_arguments), and only those tell
// its answers apart. They travel as the rule's shape: one hex digit per argument it names, in the
// order it names them, each the argument's place here plus one (so at most 15 here, 7 in a rule).
#define STYLE_ARGUMENTS(X) \
    X(parent, 0.0f) \
    X(delta, 0.0f) \
    X(kind, s.ask_kind) \
    X(depth, s.ask_depth) \
    X(_written, 0.0f)
#define X(name, value) STYLE_##name,
enum { STYLE_ARGUMENTS(X) STYLE_ARGUMENT_COUNT };
#undef X
static_assert(STYLE_ARGUMENT_COUNT <= 15, "a shape holds an argument's place in one hex digit");
const int STYLE_PER_VALUE = 1 << STYLE_parent | 1 << STYLE_delta | 1 << STYLE__written;
// One bit per argument a shape names.
inline int style_mask(int shape) {
    int mask = 0;
    for (; shape; shape >>= 4) mask |= 1 << ((shape & 15) - 1);
    return mask;
}
inline int style_argument_count() { return STYLE_ARGUMENT_COUNT; }
inline const char* style_argument_name(int at) {
#define X(name, value) #name,
    static const char* const names[] = {STYLE_ARGUMENTS(X)};
#undef X
    return names[at];
}
// What a margin rule is asked for, its `kind` (core.pyx names them: _style_kinds): a view or an
// ImGui widget, a fill of the view's that holds one, a fill that holds none, a thin fill.
enum { STYLE_VIEW, STYLE_BOX, STYLE_RECT, STYLE_LINE };
// A rule that answers None (core.pyx gives NaN) leaves a colour or a corner as written.
inline float style_or(float answer, float written) { return answer != answer ? written : answer; }
struct Style;
// The arguments of `mask` that are read from the view that draws, for each of `count` values.
inline void style_context(const Style& s, int mask, int count, float (*given)[4]);
inline void style_forget_rule(void* rule);

// A rule for `count` values (three channels, four corners), answered by the binding (core.pyx):
// `given` is four floats per argument, in the order of STYLE_ARGUMENTS; `shape` says which to pass.
// Scalar rules take numbers. Colours, corners and margins take a StyleValue.
typedef void (*StyleRule)(void* rule, int shape, int count, int each, const float* given, float* styled);
inline StyleRule& style_rule() { static StyleRule value = nullptr; return value; }

// The host's HDR byte curve (hdr_color.py: Toggles.HDR.vertex_range / vertex_octaves).
struct StyleCurve { float range = 64.0f, octaves = 16.0f; };
inline StyleCurve& style_curve() { static StyleCurve value; return value; }

inline float srgb_decode(float c) {
    float s = c < 0.0f ? -1.0f : 1.0f; c = fabsf(c);
    return s * (c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f));
}
inline float srgb_encode(float v) {
    float s = v < 0.0f ? -1.0f : 1.0f; v = fabsf(v);
    return s * (v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1.0f / 2.4f) - 0.055f);
}
// Linear sRGB <-> linear Rec. 2020 (hdr_color.py: SRGB_TO_BT2020, BT2020_TO_SRGB).
inline Tone to_wide(Tone c) {
    return {0.6274039f * c.r + 0.3292830f * c.g + 0.0433131f * c.b, 0.0690973f * c.r + 0.9195405f * c.g + 0.0113623f * c.b,
            0.0163914f * c.r + 0.0880133f * c.g + 0.8955953f * c.b};
}
inline Tone to_srgb(Tone c) {
    return {1.6604909f * c.r - 0.5876409f * c.g - 0.0728499f * c.b, -0.1245504f * c.r + 1.1328998f * c.g - 0.0083494f * c.b,
            -0.0181507f * c.r - 0.1005789f * c.g + 1.1187296f * c.b};
}
// Extended sRGB floats (a Melty colour tuple) <-> extended Rec. 2020.
inline Tone tone_of_srgb(float r, float g, float b) {
    Tone p = to_wide({srgb_decode(r), srgb_decode(g), srgb_decode(b)});
    return {srgb_encode(p.r), srgb_encode(p.g), srgb_encode(p.b)};
}
inline Tone srgb_of_tone(Tone t) {
    Tone s = to_srgb({srgb_decode(t.r), srgb_decode(t.g), srgb_decode(t.b)});
    return {srgb_encode(s.r), srgb_encode(s.g), srgb_encode(s.b)};
}
// A packed vertex colour (hdr_color.py: bit 31 says plain sRGB bytes, else Rec. 2020 on the log curve).
inline Tone unpack_tone(ImU32 col) {
    float r = (float)(col & 0xFF), g = (float)((col >> 8) & 0xFF), b = (float)((col >> 16) & 0xFF);
    if (col & 0x80000000u) return tone_of_srgb(r / 255.0f, g / 255.0f, b / 255.0f);
    const StyleCurve& curve = style_curve();
    auto light = [&](float code) { return code <= 0.0f ? 0.0f : curve.range * exp2f(curve.octaves * ((code - 1.0f) / 254.0f - 1.0f)); };
    return {srgb_encode(light(r)), srgb_encode(light(g)), srgb_encode(light(b))};
}
// Packed again with the alpha bits of `like`: plain bytes when the colour is inside sRGB, else HDR.
inline ImU32 pack_tone(Tone t, ImU32 like) {
    ImU32 alpha = like & 0x7F000000u;
    Tone p = {srgb_decode(t.r > 0.0f ? t.r : 0.0f), srgb_decode(t.g > 0.0f ? t.g : 0.0f), srgb_decode(t.b > 0.0f ? t.b : 0.0f)};
    Tone s = to_srgb(p);
    s = {srgb_encode(s.r), srgb_encode(s.g), srgb_encode(s.b)};
    // As pack_color: a little under zero is noise of the conversion, not a colour outside sRGB.
    if (s.r >= -0.02f && s.g >= -0.02f && s.b >= -0.02f && s.r <= 1.0f && s.g <= 1.0f && s.b <= 1.0f) {
        auto byte = [](float c) { return (ImU32)((c > 0.0f ? c : 0.0f) * 255.0f + 0.5f); };
        return 0x80000000u | alpha | (byte(s.b) << 16) | (byte(s.g) << 8) | byte(s.r);
    }
    const StyleCurve& curve = style_curve();
    auto code = [&](float v) -> ImU32 {
        if (v <= 0.0f) return 0;
        if (v > curve.range) v = curve.range;
        int c = (int)(1.0f + 254.0f * (1.0f + log2f(v / curve.range) / curve.octaves) + 0.5f);
        return (ImU32)(c < 1 ? 0 : (c > 255 ? 255 : c));
    };
    return alpha | (code(p.b) << 16) | (code(p.g) << 8) | code(p.r);
}

// What a rule answered: the rule, how many values, and the arguments it names (the rest 0).
struct RuleKey {
    void* rule; int count, each; float given[STYLE_ARGUMENT_COUNT][4];
    bool operator==(const RuleKey& o) const { return memcmp(this, &o, sizeof(RuleKey)) == 0; }
};
struct RuleAnswer { float styled[4]; uint64_t last_draw = 0; };
using Answer = std::shared_ptr<RuleAnswer>;

// The cache owns one reference. Each drawing keeps the answers it still displays,
// including hits on answers shared with other views. A foreground pass replaces
// only the marks after the body, even when the body itself hasn't run.
struct RuleReads {
    std::vector<Answer> held;
    size_t body = 0;
    uint64_t draw = 0;

    void begin(size_t keep = 0) {
        held.resize(keep);
        body = keep;
        draw = 0;
    }
    void use(const Answer& answer) {
        static uint64_t serial = 0;
        if (!draw) draw = ++serial;
        if (answer->last_draw == draw) return;
        answer->last_draw = draw;
        held.push_back(answer);
    }
};
inline void style_read(const Style& s, const Answer& answer);
struct RuleHash {
    size_t operator()(const RuleKey& k) const {
        static_assert(sizeof(RuleKey) % sizeof(size_t) == 0, "a key is hashed a word at a time");
        size_t words[sizeof(RuleKey) / sizeof(size_t)];
        memcpy(words, &k, sizeof words);
        size_t h = 1469598103934665603ull;
        for (size_t word : words) h = (h ^ word) * 1099511628211ull;
        return h ^ h >> 29;
    }
};
inline std::unordered_map<RuleKey, Answer, RuleHash>& rule_answers() {
    static std::unordered_map<RuleKey, Answer, RuleHash> value;
    return value;
}
// What each rule was asked, to ask it again (style_recheck), and the frame that was last done in.
// `dropped`: answers of it went with all the others (rule_ask), so there is nothing to compare.
struct RuleAsked { std::vector<RuleKey> keys; int checked = -1; int shape = 0; bool dropped = false; };
inline std::unordered_map<void*, RuleAsked>& rule_asked() {
    static std::unordered_map<void*, RuleAsked> value;
    return value;
}
// The rule for `count` values, asked of the binding once per new set of the arguments in `mask`
// (style_mask of its `shape`). `each`: value by value with numbers; otherwise all of them together.
inline void rule_ask(const Style& s, void* rule, int shape, int mask, int count, int each, const float* parent, const float* offset, float* styled, const float* written = nullptr) {
    RuleKey key;
    memset(&key, 0, sizeof key);    // the padding and the unused values are hashed
    key.rule = rule;
    key.count = count;
    key.each = each;
    if (mask & 1 << STYLE_parent) for (int i = 0; i < count; ++i) key.given[STYLE_parent][i] = parent[i];
    if (mask & 1 << STYLE_delta) for (int i = 0; i < count; ++i) key.given[STYLE_delta][i] = offset[i];
    if (written && (mask & 1 << STYLE__written))
        for (int i = 0; i < count; ++i) key.given[STYLE__written][i] = written[i];
    if (mask & ~STYLE_PER_VALUE) style_context(s, mask, count, key.given);
    auto& answers = rule_answers();
    auto found = answers.find(key);
    if (found == answers.end()) {
        auto answer = std::make_shared<RuleAnswer>();
        for (int i = 0; i < count; ++i) answer->styled[i] = parent[i] + offset[i];
        if (style_rule()) style_rule()(rule, shape, count, each, &key.given[0][0], answer->styled);
        if (answers.size() > 65536) {
            // Lever: how many answers are kept. Past it all go, and each rule's next recheck says it
            // answers anew: the views drawn with what it answered run again.
            answers.clear();
            for (auto& asked : rule_asked()) { asked.second.keys = std::vector<RuleKey>(); asked.second.dropped = true; }
        }
        found = answers.emplace(key, std::move(answer)).first;
        RuleAsked& asked = rule_asked()[rule];
        asked.shape = shape;
        asked.keys.push_back(key);
    }
    style_read(s, found->second);
    for (int i = 0; i < count; ++i) styled[i] = found->second->styled[i];
}

struct Style {
    static constexpr int separate_list = 4;
    mutable RuleReads reads;
    ImDrawList* canvas = nullptr;   // the only list moved by cascade()
    bool separate = false;
    // ImGui child windows share IO with this capture, but their vertices
    // stay where written. Swap once at each crossing of the canvas boundary.
    struct Pointer {
        ImVec2 pos, previous, clicks[5];
        void swap(ImGuiIO& io) {
            std::swap(pos, io.MousePos);
            std::swap(previous, io.MousePosPrev);
            for (int i = 0; i < 5; ++i) std::swap(clicks[i], io.MouseClickedPos[i]);
        }
    };
    Pointer* alternate = nullptr;
    void select(ImDrawList* list, ImGuiIO& io) {
        const bool other = canvas && list != canvas;
        if (separate != other && alternate) alternate->swap(io);
        separate = other;
    }
    void* rule = nullptr;           // the rule of colours, borrowed from the capture that owns this Style
    void* round = nullptr;          // the rule of corner radii, or null: corners are drawn as written
    int rule_shape = 0, round_shape = 0;    // the arguments each rule names (STYLE_ARGUMENTS)
    int rule_mask = 0, round_mask = 0;      // style_mask of each
    // The width of outlines (outlined): a rule (borrowed), the offset `outline_width` when it is
    // null, or as written (`outlining` false).
    void* outline = nullptr;
    int outline_shape = 0, outline_mask = 0;
    float outline_width = 0.0f;
    bool outlining = false;
    // The layers in force (Slots, above Level), each property its own list. When `layered`, fills
    // and outlines are folded through them and the single rules above are not asked.
    bool layered = false;
    Slots tones, rounds, strokes, inks, marks;
    // Corners are the style's to draw (imgui_draw.cpp): a rule of radii, or a layer that gives them.
    bool turning() const { return layered ? !rounds.empty() : round != nullptr; }
    bool colors_text() const { return layered && !inks.empty(); }
    // One property of an element through the layers `by`: `written` in, `styled` out, and `out`
    // for what is drawn on it. `below` is the element it is on, with that one's value as written
    // and as drawn. A layer the parent is not under leaves the parent what it is drawn as.
    void fold(const Slots& by, int count, int each, const float* below_written, const float* below_styled,
              const Trail& below, const float* written, Trail& out, float* styled) {
        out.resize(by.size());
        const float* own = written;
        const float* under = below_written;
        bool shared = true;
        for (size_t i = 0; i < by.size(); ++i) {
            const Slot& slot = by[i];
            if (shared && !(i < below.size() && below[i].id == slot.id)) {
                shared = false;
                under = below_styled;
            }
            const float* parent = shared ? below[i].value : under;
            const int taken = shared ? below[i].taken : 0;
            float delta[4] = {0, 0, 0, 0};
            for (int k = 0; k < count; ++k) delta[k] = own[k] - under[k];
            float* got = out[i].value;
            bool skipped = false;
            if (slot.rule) {
                ask_depth = (float)taken;
                rule_ask(*this, slot.rule, slot.shape, slot.mask, count, each, parent, delta, got, own);
                ask_depth = 0.0f;
                // A rule that answers None for all of it takes no stop: what is on this asks the same one.
                skipped = true;
                const int told = each == 2 ? 3 : count;     // a colour's None still answers an alpha (core.pyx)
                for (int k = 0; k < count; ++k) {
                    if (k < told && got[k] == got[k]) skipped = false;
                    got[k] = style_or(got[k], own[k]);
                }
                if (skipped && each == 2) got[3] = own[3];
            } else {
                for (int k = 0; k < count; ++k) got[k] = own[k] + slot.add[k];
            }
            out[i].id = slot.id;
            out[i].taken = taken + (skipped ? 0 : 1);
            own = got;
            under = parent;
        }
        for (int k = 0; k < count; ++k) styled[k] = own[k];
    }
    std::vector<Level> levels;      // [0] is what the view sits on; then its tint and its fills, as drawn
    // Only runs with relative fonts need these. Index by fill, including the ground at 0.
    FontRun* letters = nullptr;
    std::vector<FontLevel> type;
    int last_parent = -1;         // consecutive siblings in one font scope share an answer
    FontLevel font_at(int at) const { return at < (int)type.size() ? type[at] : FontLevel(); }
    void step(int on);
    void text(int at, const ImFont*& font, float& size, int fills = 0);
    bool busy = false;              // a fill is drawing: the shapes it is made of are styled already
    // The effects of the levels drawn from here on (borrowed), or null. `rows`: one per level and
    // part, where the raster reads them (their addresses stay until the next run). `row_of`: the
    // part each is of, its level, and the row of the level around it it was asked with (or -1).
    const Look* look = nullptr;
    std::deque<LookRow> rows;
    struct RowOf { const Look* look; int part, level, parent; };
    std::vector<RowOf> row_of;
    // The values of one row. A rule is asked with the value around it: through the kept answers as a
    // shape is drawn (`kept`), else itself, now (retone). True when a value is another one.
    bool look_values(const LookPart& by, const LookRow* parent, LookRow& row, bool kept) {
        int at = 0;
        bool changed = false;
        for (const LookValue& value : by.values) {
            float got[4] = {value.fixed[0], value.fixed[1], value.fixed[2], value.fixed[3]};
            if (value.rule) {
                const float* around = parent && at + value.count <= LOOK_VALUES ? parent->values + at : value.written;
                const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                if (kept) {
                    ask_kind = ask_depth = 0.0f;
                    rule_ask(*this, value.rule, value.shape, style_mask(value.shape), value.count, value.count == 1, around, none, got);
                } else if (style_rule()) {
                    float given[STYLE_ARGUMENT_COUNT][4] = {};
                    for (int i = 0; i < value.count; ++i) given[STYLE_parent][i] = got[i] = around[i];
                    style_rule()(value.rule, value.shape, value.count, value.count == 1, &given[0][0], got);
                }
                for (int i = 0; i < value.count; ++i) got[i] = style_or(got[i], value.written[i]);
            }
            for (int i = 0; i < value.count && at + i < LOOK_VALUES; ++i)
                if (row.values[at + i] != got[i]) { row.values[at + i] = got[i]; changed = true; }
            at += value.count;
        }
        row.count = (unsigned)(at < LOOK_VALUES ? at : LOOK_VALUES);
        return changed;
    }
    // The rows of the level `at`, the shape a..c, under the look in force: the first one, or -1 under none.
    int look_rows(int at, const ImVec2& a, const ImVec2& c, const Radii& corners) {
        if (!look || look->parts.empty()) return -1;
        int around = -1;        // the rows of the nearest level around it that is under these effects
        for (int on = levels[at].on; ; on = levels[on].on) {
            const int first = levels[on].look - 1;
            if (first >= 0 && row_of[first].look->id == look->id) { around = first; break; }
            if (on == 0) break;
        }
        const int first = (int)rows.size();
        for (int part = 0; part < (int)look->parts.size(); ++part) {
            const LookPart& by = look->parts[part];
            LookRow row = {};
            row.program = by.program; row.flags = by.under ? LOOK_UNDER : 0; row.index = (unsigned)rows.size();
            row.rect[0] = a.x; row.rect[1] = a.y; row.rect[2] = c.x; row.rect[3] = c.y;
            row.radii[0] = corners.tl; row.radii[1] = corners.tr; row.radii[2] = corners.br; row.radii[3] = corners.bl;
            row.reach = by.reach;
            look_values(by, around >= 0 ? &rows[around + part] : nullptr, row, true);
            rows.push_back(row);
            row_of.push_back(RowOf{look, part, at, around >= 0 ? around + part : -1});
        }
        levels[at].look = first + 1;
        return first;
    }
    // The level just added is under a look: what is under the shape is drawn here (a quad out to each
    // part's reach), and the fill the caller draws next is the row's of the part inside the shape.
    // True when there is such a part: the caller pops its texture after the fill.
    bool looked(ImDrawList* draw, const ImVec2& a, const ImVec2& c, ImU32 col, const Radii& corners) {
        const int first = look_rows((int)levels.size() - 1, a, c, corners);
        if (first < 0) return false;
        // A fill that covers the view is the view's own ground (kind 0), as its tint is: what goes
        // under it is not cut at the view's edge (LOOK_GROUND: the raster draws it under the clip around the view).
        const bool ground = levels.back().kind == 0;
        for (int part = 0; part < (int)look->parts.size(); ++part) {
            LookRow& row = rows[first + part];
            draw->PushTextureID(look_tag(&row));
            if (!(row.flags & LOOK_UNDER)) return true;
            if (ground) row.flags |= LOOK_GROUND;
            draw->PrimReserve(6, 4);
            draw->PrimRect(ImVec2(a.x - row.reach, a.y - row.reach), ImVec2(c.x + row.reach, c.y + row.reach), col);
            draw->PopTextureID();
        }
        return false;
    }
    // Ask the rules of the rows again, in the order they were written (a row comes after the one it
    // is asked with): a rule may read what is outside it, and no run draws for that. True when a
    // value moved: the host hands the rows to its raster again. The rule's kept answers go then.
    bool retone() {
        bool moved = false;
        for (size_t i = 0; i < rows.size(); ++i) {
            const RowOf& of = row_of[i];
            const LookPart& by = of.look->parts[of.part];
            bool ruled = false;
            for (const LookValue& value : by.values) ruled = ruled || value.rule;
            if (ruled && look_values(by, of.parent >= 0 ? &rows[of.parent] : nullptr, rows[i], false)) {
                moved = true;
                for (const LookValue& value : by.values) if (value.rule) style_forget_rule(value.rule);
            }
        }
        return moved;
    }
    struct Seen { ImU32 col; int under; ImU32 styled; };
    Seen seen[16];                  // the last colours marked, by colour and level
    // Only a picked drawing asks which level supplied the shift of a mark.
    bool trace_mark = false;
    int marked = -1;
    ImU32 mark_color = 0;
    // The margin of the fills written from here on (space): a rule for all sides, the fixed
    // sides when it is null, or none. `whole` is the view's size: a fill that covers it is the
    // view's own background. `cascades`: a fill of this run has a margin.
    bool gap_on = false, cascades = false;
    int measured_axis = -1;  // a native placement already supplied this axis inside the view
    void* gap = nullptr;
    int gap_shape = 0;
    Sides gap_fixed = {0, 0, 0, 0};
    ImVec2 whole;
    bool wraps = false;     // the view is as tall as its content: `whole.y` is its first pixel row
    bool gap_stops = false;
    bool has_gap() const { return gap || !gap_fixed.none(); }
    void space(void* rule_, int shape_, const Sides& fixed, bool on, bool stops) {
        gap = rule_; gap_shape = shape_; gap_fixed = fixed; gap_on = on; gap_stops = stops;
    }
    // The margin each fill of the view's was written under, by level: asked as the run ends
    // (RetainedCapture::cascade), when it is known which of them hold an item.
    struct Gap { int level; void* rule; int shape; Sides fixed; bool stops; };
    std::vector<Gap> gaps;
    float ask_kind = 0.0f, ask_depth = 0.0f;    // the `kind` and `depth` of what a margin rule is asked for now
    // The margin of one thing of `kind` with `depth` margins around it, the nearest of them
    // `around`. False: it takes none and is no level of the margin (the rule answered None; fixed
    // sides, or a rule that names no `kind`, are for views and boxes).
    // Lever: who takes a margin without being named.
    bool room(void* rule_, int shape_, const Sides& fixed, const Sides& around, int kind,
              MarginDepth& depth, bool stops, Sides& out) {
        const bool taken = margin_room(rule_, shape_, fixed, around, kind, depth, stops, out);
        if (kind == STYLE_BOX && measured_axis >= 0) {
            if (measured_axis != 0) out.t = out.b = 0;
            if (measured_axis != 1) out.l = out.r = 0;
        }
        return taken;
    }
    bool margin_room(void* rule_, int shape_, const Sides& fixed, const Sides& around, int kind,
                     MarginDepth& depth, bool stops, Sides& out, bool perimeter = false) {
        out = Sides{0, 0, 0, 0};
        const int mask = rule_ ? style_mask(shape_) : 0;
        if (!(mask & 1 << STYLE_kind) && kind != STYLE_VIEW && kind != STYLE_BOX) return false;
        if (!rule_) { out = fixed; depth.take(nullptr); return true; }
        void* list = stops ? rule_ : nullptr;
        ask_kind = (float)kind; ask_depth = (float)depth.at(list);
        const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float got[4];
        const ImVec2 spacing = ImGui::GetStyle().ItemSpacing;
        const float half[] = {spacing.x * .5f, spacing.y * .5f, spacing.x * .5f, spacing.y * .5f};
        // Only siblings share ItemSpacing. Flush edges and canvas coordinates start at zero.
        rule_ask(*this, rule_, shape_, mask, 4, false, &around.l, none, got,
                 !perimeter && (kind == STYLE_VIEW || separate) ? half : none);
        ask_kind = ask_depth = 0.0f;
        if (got[0] != got[0] || got[1] != got[1] || got[2] != got[2] || got[3] != got[3]) return false;
        depth.take(list);
        out = {got[0], got[1], got[2], got[3]};
        return true;
    }
    // Only Layer Flow asks for the live spacing. Legacy item margins have
    // already been resolved by their capture.
    Sides line_gap(const Sides* placed) {
        if (measured_axis >= 0 || !gap_stops || !(style_mask(gap_shape) & (1 << STYLE__written)))
            return placed ? *placed : gap_fixed;
        MarginDepth depth = inner;
        if (placed) {
            depth.list = gap;
            depth.count = style_margin().depth;
        }
        Sides result;
        room(gap, gap_shape, gap_fixed, levels.front().edge, STYLE_VIEW, depth, true, result);
        return result;
    }
    // Content width is known before the height. Use the same horizontal bounds for
    // word wrapping during layout and for the final placement of fills and children.
    struct Span {
        float cx = 0, left = 0, right = FLT_MAX;
        void inset(float from, float to, const Sides& edge) {
            // Expand into spare room, stopping at the enclosing span.
            const float outer_left = left, outer_right = right;
            right = fminf(to + cx, right);
            left = fminf(from + cx, right);
            const float room = fmaxf(right - left - STYLE_LEAST, 0.0f);
            const float l = fmaxf(edge.l, fminf(0, outer_left - left));
            const float r = fmaxf(edge.r, fminf(0, right - outer_right));
            const float sides = l + r;
            const float scale = sides > room ? room / sides : 1.0f;
            cx += l * scale;
            left += l * scale;
            right -= r * scale;
        }
    };
    MarginDepth inner;
    Sides inset(int i, const Gap* gap, int kind, MarginDepth& depth, Sides& chain, Span& span) {
        Sides edge = {};
        if (gap && room(gap->rule, gap->shape, gap->fixed, chain, kind, depth, gap->stops, edge))
            chain = edge;
        if (span.right == FLT_MAX) { span.left = -scrolled.x; span.right = whole.x; }
        span.inset(levels[i].min.x, levels[i].max.x, edge);
        return edge;
    }
    // A flow item makes its enclosing fills boxes. Other fills can wait for cascade().
    std::vector<int> ancestors;
    float wrap(int at, float x, float width) {
        if (separate || !at || !levels[at].kind) return width;
        // Under a margin only a fill the view's code wrote holds text. A widget's own frame (a
        // button the text touches or overlaps) is no box: the paragraph keeps the width it had.
        if (gap_on && levels[at].kind == 2) return width;
        if (gaps.empty()) return fmaxf(1.0f, fminf(width, levels[at].max.x - x));
        ancestors.clear();
        for (int i = at; i && levels[i].kind; i = levels[i].on) ancestors.push_back(i);
        Span span;
        MarginDepth depth = inner;
        Sides chain = levels[0].edge;
        for (int n = (int)ancestors.size() - 1; n >= 0; --n) {
            const int i = ancestors[n];
            auto gap = std::lower_bound(gaps.begin(), gaps.end(), i, [](const Gap& g, int index) { return g.level < index; });
            inset(i, gap != gaps.end() && gap->level == i ? &*gap : nullptr,
                  levels[i].kind == 3 ? STYLE_LINE : STYLE_BOX, depth, chain, span);
        }
        return fmaxf(1.0f, fminf(width, span.right - span.cx - x));
    }
    // Overflow affects the drawn box, never the bounds used to resolve its font.
    struct Extent { int level; float bottom; };
    std::vector<Extent> overflow;
    void fit(int at, float bottom) {
        // (A widget's own frame is no box under a margin, as in wrap: text that overlaps a button leaves it its size.)
        if (!separate && at && bottom > levels[at].max.y && !(gap_on && levels[at].kind == 2)) {
            overflow.push_back({at, bottom});
            cascades = true;
        }
    }
    // An item laid at `p` under a margin: the fill that holds it, drawn before or after it, is a
    // container (RetainedCapture::cascade finds it as the run ends). `scrolled` is how far the
    // view's layout is scrolled (RetainedCapture::rescroll): the room of a child is laid out that
    // much further than the body paints its fills. What the body lays out itself is where it is drawn.
    struct Item { ImVec2 min, max; };
    std::vector<Item> laid;
    // Child-window controls keep their input bounds. Their containing paint must still cover them.
    struct Control { ImDrawList* list; ImVec2 min, max; };
    std::vector<Control> controls;
    ImVec2 scrolled = ImVec2(0.0f, 0.0f);
    void item(ImVec2 p, ImVec2 end) {
        if (!gap_on || separate) return;
        if (style_margin().child) {
            p.x -= scrolled.x; p.y -= scrolled.y;
            end.x -= scrolled.x; end.y -= scrolled.y;
        }
        laid.push_back({p, end});
    }

    // The rules of what is drawn from here on, each with its shape.
    void told(void* rule_, int rule_shape_, void* round_, int round_shape_) {
        rule = rule_; rule_shape = rule_shape_; rule_mask = style_mask(rule_shape_);
        round = round_; round_shape = round_shape_; round_mask = style_mask(round_shape_);
    }
    void begin(void* rule_, int rule_shape_, void* round_, int round_shape_, const Level& ground) {
        told(rule_, rule_shape_, round_, round_shape_);
        levels.clear();
        type.clear();
        last_parent = -1;
        levels.push_back(ground);
        trace_mark = false;
        levels[0].edge = Sides{0, 0, 0, 0};
        levels[0].on = levels[0].kind = levels[0].holds = levels[0].look = 0;
        look = nullptr;
        rows.clear();
        row_of.clear();
        gap_on = gap_stops = cascades = false;
        gap_fixed = {}; gap = nullptr;
        measured_axis = -1;
        laid.clear();
        controls.clear();
        gaps.clear();
        overflow.clear();
        inner = {};
        busy = false;
        for (auto& s : seen) s.under = -1;
    }
    // The last fill drawn that holds the point, or the rectangle. 0: none, the view's own ground.
    ImVec2 origin;     // The canvas origin when drawing on another list.
    int under(ImVec2 p) const {
        p.x -= origin.x; p.y -= origin.y;
        for (int i = (int)levels.size() - 1; i > 0; --i) {
            const Level& l = levels[i];
            if (!separate && l.kind == separate_list) continue;
            if (p.x >= l.min.x - STYLE_EDGE && p.y >= l.min.y - STYLE_EDGE && p.x <= l.max.x + STYLE_EDGE && p.y <= l.max.y + STYLE_EDGE)
                return i;
        }
        return 0;
    }
    int under(ImVec2 a, ImVec2 c, bool widget = false) const {
        a.x -= origin.x; a.y -= origin.y;
        c.x -= origin.x; c.y -= origin.y;
        for (int i = (int)levels.size() - 1; i > 0; --i) {
            const Level& l = levels[i];
            if (!separate && l.kind == separate_list) continue;
            if (a.x < l.min.x - STYLE_EDGE || a.y < l.min.y - STYLE_EDGE) continue;
            if (c.x <= l.max.x + STYLE_EDGE && c.y <= l.max.y + STYLE_EDGE) return i;
            // A widget can extend past its box. Its opaque hover frame must
            // stay on the same box as the item, which is placed by its start.
            if (widget && l.kind == 1 && holds_item(l.min, l.max, a, c)) return i;
        }
        return 0;
    }
    // A new level over the one that holds it: its colour and its corners are the rules'.
    const Level& add(const ImVec2& a, const ImVec2& c, Tone written, Radii corners, bool detached = false) {
        const bool widget = gap_on && (!style_own() || !gap) && !laid.empty() &&
                            a.x == laid.back().min.x && a.y == laid.back().min.y;
        const int on = under(a, c, widget);
        const Level below = levels[on];
        Tone offset = {written.r - below.written.r, written.g - below.written.g, written.b - below.written.b};
        offset.a = written.a - below.written.a;
        const int depth = !layered && rule && (rule_mask & (1 << STYLE_depth)) && below.palette == rule ? below.depth + 1 : 0;
        Tone styled = written;      // no rule of colours (a margin alone): as written
        Radii rounded = corners;
        Trail tone_trail = {}, round_trail = {};
        if (layered) {
            fold(tones, 4, 2, &below.written.r, &below.styled.r, below.tones, &written.r, tone_trail, &styled.r);
            fold(rounds, 4, 0, &below.corners.tl, &below.rounded.tl, below.rounds, &corners.tl, round_trail, &rounded.tl);
        } else if (rule) {
            // Colour mode keeps RGBA cache entries distinct from four corner radii.
            ask_depth = (float)depth;
            rule_ask(*this, rule, rule_shape, rule_mask, 4, 2, &below.styled.r, &offset.r, &styled.r, &written.r);
            ask_depth = 0.0f;
            styled = {style_or(styled.r, written.r), style_or(styled.g, written.g), style_or(styled.b, written.b),
                      style_or(styled.a, written.a)};
        }
        // A rule that leaves the colour where it was written leaves it exactly there: what is
        // drawn on such a fill is not moved at all (mark).
        if (fabsf(styled.r - written.r) < 1e-5f && fabsf(styled.g - written.g) < 1e-5f && fabsf(styled.b - written.b) < 1e-5f && styled.a == written.a)
            styled = written;
        void* rounding = !layered && (round_mask & (1 << STYLE_depth)) ? round : nullptr;
        const int radius_depth = rounding && below.rounding == rounding ? below.radius_depth + 1 : 0;
        if (round && !layered) {
            Radii turn = {corners.tl - below.corners.tl, corners.tr - below.corners.tr,
                          corners.br - below.corners.br, corners.bl - below.corners.bl};
            ask_depth = (float)radius_depth;
            rule_ask(*this, round, round_shape, round_mask, 4, false, &below.rounded.tl, &turn.tl, &rounded.tl, &corners.tl);
            ask_depth = 0.0f;
            rounded = {style_or(rounded.tl, corners.tl), style_or(rounded.tr, corners.tr),
                       style_or(rounded.br, corners.br), style_or(rounded.bl, corners.bl)};
        }
        Level level = {a, c, written, styled, corners, rounded, below.edge, on, 2, 0, below.stroke, below.stroked, 0,
                       (rule_mask & (1 << STYLE_depth)) ? rule : nullptr, rounding, depth, radius_depth,
                       below.stroke_rule, below.stroke_depth};
        if (layered) {
            level.fills = below.fills + 1;
            level.palette = nullptr;
            level.tones = std::move(tone_trail); level.rounds = std::move(round_trail); level.strokes = below.strokes;
        }
        if (detached)
            level.kind = separate_list;
        else if (below.kind == 0 && a.x <= STYLE_EDGE && a.y <= STYLE_EDGE && c.x >= whole.x - STYLE_EDGE && c.y >= whole.y - STYLE_EDGE) {
            level.kind = 0;
            if (wraps && gap_on && style_own() && (gap || !gap_fixed.none())) {
                // (A full-width first row, a card or a header, is asked its margin like any box.)
                level.maybe = true;
                gaps.push_back(Gap{(int)levels.size(), gap, gap_shape, gap_fixed, gap_stops});
                cascades = true;
            }
        }
        else if (gap_on && style_own()) {
            level.kind = 1;
            if (gap || !gap_fixed.none()) {
                gaps.push_back(Gap{(int)levels.size(), gap, gap_shape, gap_fixed, gap_stops});
                cascades = true;
            }
        }
        if (letters) step(on);
        levels.push_back(std::move(level));
        return levels.back();
    }
    // A thin fill of the view's (imgui_draw.cpp: under STYLE_LEAST) under a margin rule that names
    // `kind`: a level of the margin only, coloured and cornered as a mark on the fill under it.
    void line(const ImVec2& a, const ImVec2& c) {
        if (!gap_on || !gap || !style_own() || !(style_mask(gap_shape) & 1 << STYLE_kind)) return;
        if (c.x - a.x >= STYLE_LEAST && c.y - a.y >= STYLE_LEAST) return;      // a translucent fill: a mark
        const int on = under(a, c);
        Level level = levels[on];
        level.min = a; level.max = c; level.on = on; level.kind = 3; level.holds = level.look = 0;
        if (letters) {
            last_parent = -1;
            const FontLevel held = font_at(on);
            type.resize(levels.size());
            type.push_back(held);
        }
        gaps.push_back(Gap{(int)levels.size(), gap, gap_shape, gap_fixed, gap_stops});
        levels.push_back(std::move(level));
        cascades = true;
    }
    // The colour of a fill that is a level; `corners` come in as written and go out as drawn.
    ImU32 fill(ImDrawList* list, const ImVec2& a, const ImVec2& c, ImU32 col, Radii& corners) {
        const Level& level = add(a, c, unpack_tone(col), corners, canvas && list != canvas);
        // Level retains signed values for descendants. Limit only the drawing inputs.
        const Radii& r = level.rounded;
        corners = {fmaxf(r.tl, 0), fmaxf(r.tr, 0), fmaxf(r.br, 0), fmaxf(r.bl, 0)};
        const float alpha = fminf(1, fmaxf(0, level.styled.a));
        if (layered ? tones.empty() : !rule) return col;
        return pack_tone(level.styled, (ImU32)(alpha * 127.0f + 0.5f) << 24);
    }
    // The corners of a rectangle that is a mark (an outline, a thin fill): moved by what the corners
    // of the level under it moved.
    Radii turned(const ImVec2& a, const ImVec2& c, Radii corners) const {
        if (layered ? rounds.empty() : !round) return corners;
        const Level& l = levels[under(a, c)];
        return {fmaxf(corners.tl + l.rounded.tl - l.corners.tl, 0.0f), fmaxf(corners.tr + l.rounded.tr - l.corners.tr, 0.0f),
                fmaxf(corners.br + l.rounded.br - l.corners.br, 0.0f), fmaxf(corners.bl + l.rounded.bl - l.corners.bl, 0.0f)};
    }
    // The rule of outline widths from here on (borrowed), a signed offset, or none.
    void outlines(void* rule_, int shape_, float width, bool on) {
        outline = rule_; outline_shape = shape_; outline_mask = style_mask(shape_); outline_width = width; outlining = on;
    }
    // The width an outline of the rectangle a..c written `written` pixels wide is drawn: what the
    // outline rule makes of the outline of the fill it is drawn on (`parent`, as drawn) and of its
    // own offset from that one as written (`delta`). One that hugs that fill is the fill's own, and
    // what is drawn inside the fill measures from it; any other holds nothing.
    float outlined(const ImVec2& a, const ImVec2& c, float written) {
        const int on = under(a, c);
        const Level& l = levels[on];
        const bool own = hugs(l, a, c);
        void* sequence = (outline_mask & (1 << STYLE_depth)) ? outline : nullptr;
        const int depth = sequence && l.stroke_rule == sequence ? l.stroke_depth + 1 : 0;
        float width = written;
        if (layered) {
            Trail trail = {};
            if (!strokes.empty()) fold(strokes, 1, 1, &l.stroke, &l.stroked, l.strokes, &written, trail, &width);
            if (trace_mark && !trail.empty()) {
                auto& pick = picked_stroke();
                pick.on = pick.on == -1 ? on : -2;
                pick.parent = l.stroke;
                pick.styled = l.stroked;
                pick.written = written;
                pick.width = width;
                pick.below = l.strokes;
                pick.steps = trail;
            }
            if (own) {
                Level& held = levels[on];
                held.stroke = written; held.stroked = width; held.strokes = std::move(trail);
            }
            return fmaxf(width, 0.0f);
        }
        if (outlining) {
            const float delta = written - l.stroke;
            if (outline) {
                ask_depth = (float)depth;
                rule_ask(*this, outline, outline_shape, outline_mask, 1, true, &l.stroked, &delta, &width, &written);
                ask_depth = 0.0f;
                width = style_or(width, written);
            } else {
                width += outline_width;
            }
        }
        if (own) {
            Level& held = levels[on];
            held.stroke = written; held.stroked = width;
            held.stroke_rule = sequence; held.stroke_depth = depth;
        }
        return fmaxf(width, 0.0f);
    }
    // The bounds a..c are the rectangle of `l`, within STYLE_HUG. The ground and the view's own
    // backgrounds (kind 0: its tint, a fill that covers it) are the view's rectangle, `whole`,
    // whose bottom is not known when its height wraps. Lever: which outline is a fill's own.
    bool hugs(const Level& l, const ImVec2& a, const ImVec2& c) const {
        const bool view = l.kind == 0;
        const ImVec2 lo = view ? ImVec2(0.0f, 0.0f) : l.min, hi = view ? whole : l.max;
        return fabsf(a.x - lo.x) <= STYLE_HUG && fabsf(a.y - lo.y) <= STYLE_HUG && fabsf(c.x - hi.x) <= STYLE_HUG
               && (fabsf(c.y - hi.y) <= STYLE_HUG || (view && whole.y <= 1.0f));
    }
    // Background-only layers carry the difference forward without rounding at each step.
    // Text offsets start at the background. Decoration offsets start at the incoming mark.
    ImU32 foreground(int at, ImU32 col, const Slots& layers, bool text) {
        const Level& l = levels[at];
        Tone value = !text || layers.front().rule ? unpack_tone(col) : Tone{};
        value.a = ((col >> 24) & 127) / 127.0f;
        const float* before = &l.written.r;
        size_t stage = 0;
        for (const Slot& slot : layers) {
            // Match in application order, including repeated layers. A block
            // opened after the fill was painted sees its finished colour.
            while (stage < l.tones.size() && l.tones[stage].id != slot.id) ++stage;
            const float* prior = stage ? l.tones[stage-1].value : &l.written.r;
            const float* bg = stage < l.tones.size() ? l.tones[stage++].value : &l.styled.r;
            const Tone delta = {value.r - before[0], value.g - before[1], value.b - before[2], value.a - bg[3]};
            const Tone base = text ? Tone{bg[0], bg[1], bg[2], value.a}
                                   : Tone{prior[0] + delta.r, prior[1] + delta.g, prior[2] + delta.b, value.a};
            if (!slot.rule) {
                value = {base.r + slot.add[0], base.g + slot.add[1], base.b + slot.add[2], base.a + slot.add[3]};
            } else {
                Tone answer;
                ask_depth = (float)std::max(0, l.fills - 1);
                rule_ask(*this, slot.rule, slot.shape, slot.mask, 4, text ? 2 : 3, bg, &delta.r, &answer.r, &base.r);
                ask_depth = 0;
                if (std::isnan(answer.r) && std::isnan(answer.g) && std::isnan(answer.b)) continue;
                const Tone keep = {bg[0] + delta.r, bg[1] + delta.g, bg[2] + delta.b, bg[3] + delta.a};
                answer = {style_or(answer.r, keep.r), style_or(answer.g, keep.g),
                          style_or(answer.b, keep.b), style_or(answer.a, keep.a)};
                if (answer == keep) continue;
                value = answer;
            }
            before = bg;
        }
        // Use the identical packing path when every rule kept the original offset.
        if (before == &l.written.r) return mark(at, col);
        value.r += l.styled.r - before[0];
        value.g += l.styled.g - before[1];
        value.b += l.styled.b - before[2];
        return pack_tone(value, (ImU32)(ImClamp(value.a, 0.0f, 1.0f) * 127.0f + 0.5f) << 24);
    }
    ImU32 ink(int at, ImU32 col) { return foreground(at, col, inks, true); }
    ImU32 mark(const ImVec2& p, ImU32 col) {
        const int at = under(p);
        return layered && !marks.empty() ? foreground(at, col, marks, false) : mark(at, col);
    }
    ImU32 mark(int at, ImU32 col) {
        const Level& l = levels[at];
        if (trace_mark) {
            marked = marked == -1 ? at : -2;  // More than one mark is ambiguous.
            mark_color = col;
        }
        if (l.written.r == l.styled.r && l.written.g == l.styled.g && l.written.b == l.styled.b) return col;
        Seen& s = seen[((col * 2654435761u) >> 24 ^ (ImU32)at) & 15];
        if (s.col == col && s.under == at) return s.styled;
        Tone t = unpack_tone(col);
        t = {t.r + l.styled.r - l.written.r, t.g + l.styled.g - l.written.g, t.b + l.styled.b - l.written.b};
        s.col = col; s.under = at; s.styled = pack_tone(t, col);
        return s.styled;
    }
    // What a second run would have to repeat for the views inside to sit where they sit.
    size_t shape() const {
        size_t h = 1469598103934665603ull;
        // Exclude alignment padding after the final counter.
        constexpr size_t bytes = offsetof(Level, fills) + sizeof(int);
        for (const Level& l : levels) {
            ImU32 words[bytes / sizeof(ImU32)];
            memcpy(words, &l, sizeof words);
            for (ImU32 word : words) h = (h ^ word) * 1099511628211ull;
        }
        for (const FontLevel& font : type) h = font.hash(h);
        return h;
    }
};

inline void style_read(const Style& s, const Answer& answer) { s.reads.use(answer); }
inline void style_context(const Style& s, int mask, int count, float (*given)[4]) {
    int at = 0;
#define X(name, value) \
    if (mask & ~STYLE_PER_VALUE & 1 << at) { float read = (value); for (int i = 0; i < count; ++i) given[at][i] = read; } \
    ++at;
    STYLE_ARGUMENTS(X)
#undef X
}

// What the binding sets: who answers a rule, the host's curve, and a fresh start for the answers.
inline void style_answers(StyleRule rule) { style_rule() = rule; }
inline void style_curve_set(float range, float octaves) { style_curve().range = range; style_curve().octaves = octaves; }
inline void style_forget() { rule_answers().clear(); rule_asked().clear(); }
// Drop what one rule answered: the host freed it, and its address may be the next rule's.
inline void style_forget_rule(void* rule) {
    auto asked = rule_asked().find(rule);
    if (asked == rule_asked().end()) return;
    for (const RuleKey& key : asked->second.keys) rule_answers().erase(key);
    rule_asked().erase(asked);
}
// Recheck only answers still used by a drawing. A rule may read what is outside it. True
// when an answer is another one now, or the rule names other arguments than it was asked with
// (`shape`: its code was replaced); its answers are dropped then, and it is asked as shapes are drawn.
inline bool style_recheck(void* rule, int shape, int frame) {
    auto asked = rule_asked().find(rule);
    if (asked == rule_asked().end() || asked->second.checked == frame || !style_rule()) return false;
    asked->second.checked = frame;
    auto& answers = rule_answers();
    bool changed = asked->second.dropped || asked->second.shape != shape;
    auto& keys = asked->second.keys;
    for (size_t i = 0; !changed && i < keys.size();) {
        const RuleKey& key = keys[i];
        auto found = answers.find(key);
        if (found == answers.end() || found->second.use_count() == 1) {
            if (found != answers.end()) answers.erase(found);
            keys[i] = keys.back();
            keys.pop_back();
            continue;
        }
        ++i;
        float now[4];
        const auto& answer = found->second;
        memcpy(now, answer->styled, sizeof now);      // a rule that raises leaves its answer
        style_rule()(rule, shape, key.count, key.each, &key.given[0][0], now);
        changed = memcmp(now, answer->styled, sizeof(float) * key.count) != 0;
    }
    if (changed) {
        for (const RuleKey& key : asked->second.keys) answers.erase(key);
        rule_asked().erase(asked);
    }
    return changed;
}

// The Style of the view that is drawing, or null: nothing is styled.
inline Style*& style_top() {
    static thread_local Style* value = nullptr;
    return value;
}

inline void style_use(Style* next, bool entering) {
    if (entering && next && next != style_top()) next->reads.begin(next->reads.body);
    style_top() = next;
}
// --- Fonts ---------------------------------------------------------------------------------------
// Sizes are authored points (a font baked for 18 is 18 at any UI scale), weights 100 to 900.
// Lever: the range a rule's answer is kept in. The host bakes no font outside it (MeltyGUI:
// FontManager.styled_font in core/styling/fonts.py).
const float FONT_SMALLEST = 4.0f, FONT_LARGEST = 96.0f;
const float FONT_LIGHTEST = 100.0f, FONT_HEAVIEST = 900.0f;
const float FONT_FAMILIES = 16777216.0f;    // past the last number a family can have

// A baked font as the host told it (font_tell): its family (the host's number for the file and
// the icons merged into it), and the size and weight it was written with.
struct Face { int family; float size, weight; };
// The typeface of each family, by the host's number for it (fonts_kin): two families of one
// typeface are the same letters with other icons or glyph ranges. A family that was not told is
// a typeface of its own.
inline std::vector<int>& font_kins() { static std::vector<int> value; return value; }
inline int font_kin(int family) {
    const std::vector<int>& kins = font_kins();
    return family >= 0 && family < (int)kins.size() ? kins[family] : family;
}
// A list of stops, kept for good: a rule that is stops borrows it (FontRule::stops).
inline const std::vector<float>* stops_keep(const std::vector<float>& stops) {
    static std::set<std::vector<float>> kept;
    return &*kept.insert(stops).first;
}
struct FaceKey {
    int family; float size, weight;
    bool operator==(const FaceKey& o) const { return family == o.family && size == o.size && weight == o.weight; }
};
struct FaceHash {
    size_t operator()(const FaceKey& k) const {
        ImU32 words[3];
        memcpy(words, &k, sizeof words);
        size_t h = 1469598103934665603ull;
        for (ImU32 word : words) h = (h ^ word) * 1099511628211ull;
        return h ^ h >> 29;
    }
};
// The fonts of the atlas as it is baked now, and what the host answered for a family at a size
// and weight since (null: not baked, the host bakes it before the next frame). Both go with each
// bake (fonts_forget): every font of the old atlas is freed.
inline std::unordered_map<ImFont*, Face>& font_faces() { static std::unordered_map<ImFont*, Face> value; return value; }
inline std::unordered_map<FaceKey, ImFont*, FaceHash>& fonts_found() { static std::unordered_map<FaceKey, ImFont*, FaceHash> value; return value; }
// The host's font of `family` nearest `size` and `weight`, or null while it is not baked.
typedef ImFont* (*FontResolver)(int family, float size, float weight);
inline FontResolver& font_resolver() { static FontResolver value = nullptr; return value; }
// The fonts the host did not tell, each by the number a host knows it by (font_token): gone with a bake.
inline std::unordered_map<ImFont*, unsigned>& fonts_untold() { static std::unordered_map<ImFont*, unsigned> value; return value; }
// Counts each change of what the host told: an answer kept from before (font_here) is asked anew.
inline unsigned& fonts_told() { static unsigned value = 0; return value; }
inline void fonts_forget() { font_faces().clear(); fonts_found().clear(); fonts_untold().clear(); ++fonts_told(); }
inline void font_tell(ImFont* font, int family, float size, float weight) { font_faces()[font] = Face{family, size, weight}; ++fonts_told(); }
inline void fonts_answer(FontResolver resolver) { font_resolver() = resolver; }
inline ImFont* font_for(int family, float size, float weight) {
    if (family < 0 || !font_resolver()) return nullptr;
    // Keep the unbounded logical font in FontLevel, including through pushes and reseating.
    size = fminf(FONT_LARGEST, fmaxf(FONT_SMALLEST, size));
    weight = fminf(FONT_HEAVIEST, fmaxf(FONT_LIGHTEST, weight));
    const FaceKey key = {family, size, weight};
    auto& found = fonts_found();
    auto known = found.find(key);
    if (known == found.end()) known = found.emplace(key, font_resolver()(family, size, weight)).first;
    return known->second;
}

// What decides a size, a weight, a family or a place: a rule (borrowed), a number (`given`: the
// value where the style that gives it comes into force), stops (borrowed, stops_keep: the value
// at the place the font is on), or none: the font around it by its written offset.
struct FontRule {
    void* rule = nullptr; int shape = 0; float fixed = 0.0f; bool given = false;
    const std::vector<float>* stops = nullptr;
};
// The four of a font. A family is the host's number for it, and -1 the family around; `places`
// is a rule or nothing, since a place that is a number is told where it holds (FontRun::entered).
struct FontRules {
    FontRule sizes, weights, faces, places;
    // `layered`: sizes and weights are folded through ordered layers (FontRun::fold) and `sizes`
    // and `weights` above are not asked. A family and a place stay the nearest style's.
    bool layered = false;
    Slots size_layers, weight_layers;
    Slots inks, tones, marks;  // Immediate roots have no DrawCapture to carry their colours.
    bool steps() const {
        if (layered)
            for (const Slots* by : {&size_layers, &weight_layers})
                for (const Slot& slot : *by) if (slot.rule) return true;
        return sizes.rule || weights.rule || sizes.stops || weights.stops || faces.stops;
    }
    // How many stops the longest list has: the place is held within them. 0: nothing is on stops.
    int reach() const {
        size_t most = 0;
        for (const FontRule* by : {&sizes, &weights, &faces})
            if (by->stops && by->stops->size() > most) most = by->stops->size();
        if (layered)
            for (const Slots* by : {&size_layers, &weight_layers})
                for (const Slot& slot : *by) most = std::max(most, (size_t)slot.stops);
        return (int)most;
    }
};
// How a font meets the layers (FontRun::fold): a view begins or a fill nests (a new element, asked
// of every layer); the code pushes a font (asked with its written offset, on the stop of the font
// around it); a block opens (the same text under one more layer: only what is new is asked).
enum { FOLD_STEP, FOLD_PUSH, FOLD_OPEN };
// What a font that comes into force without a push is asked (FontRun::entered): its size, its
// weight, its family, its place by the rule; FONT_STEPS: a view begins, one stop on without a
// rule; FONT_PLACED: its place is the number that is told with it.
enum { FONT_SIZE = 1, FONT_WEIGHT = 2, FONT_FACE = 4, FONT_PLACE = 8, FONT_STEPS = 16, FONT_PLACED = 32, FONT_VIEW = 31 };
inline FontLevel font_level(ImFont* font) {
    auto known = font_faces().find(font);
    if (known == font_faces().end()) return FontLevel();
    const Face& face = known->second;
    return FontLevel{face.family, face.size, face.weight, face.size, face.weight, face.family, 0.0f};
}
// The value of `stops` at `place`: between two a size and a weight blend, and a family is the
// nearer one (the further at the midpoint). Past either end the end holds.
inline float font_stop(const std::vector<float>& stops, float place, bool blends) {
    const int last = (int)stops.size() - 1;
    if (place <= 0.0f || last <= 0) return stops[0];
    if (place >= (float)last) return stops[last];
    if (!blends) return stops[(int)(place + 0.5f)];
    const int low = (int)place;
    return stops[low] + (stops[low + 1] - stops[low]) * (place - (float)low);
}

// The fonts in force in the run of one view: [0] is the font around the view, then its own, then
// what its body pushes (a font of the code's, or a style block). A RetainedCapture owns one.
struct FontRun {
    FontRules by;                   // for what comes into force from here on
    std::vector<FontLevel> levels;
    Style* context = nullptr;       // whose `kind` and `depth` a rule that names them reads
    int floor = 1;                  // the levels that are not the body's to pop
    // A block overrides earlier fills only for properties it sets.
    struct Block { int first, which; float place; FontRules rules; };
    std::vector<Block> blocks;

    void begin(const FontRules& by_, const FontLevel& around, Style* context_) {
        blocks.clear();
        by = by_; context = context_; floor = 1;
        levels.clear();
        levels.push_back(around);
    }
    // One value of a font: the rule's of the one around it (`parent`, as styled) and its own
    // offset from that as written (`delta`; of a family, the family as written). `enters`: no code pushed it (a view begins, a style
    // block opens), where an offset applies once. A rule's None is `written`.
    float value(const FontRule& by, float parent, float delta, float written, bool enters, float place = 0) {
        float styled = parent + delta;
        if (by.rule) {
            context->ask_kind = 0.0f;
            context->ask_depth = place;
            rule_ask(*context, by.rule, by.shape, style_mask(by.shape), 1, true, &parent, &delta, &styled, &written);
            context->ask_depth = 0.0f;
            return style_or(styled, written);
        }
        return by.given && enters ? styled + by.fixed : styled;
    }
    // A size or a weight through the layers `by` (Style::fold for one number, the place as `depth`):
    // `written` in, the styled value out, and `out` for the fonts on it. `below` is the font
    // around it, as written and as styled. A layer `below` is not under takes it as it is drawn.
    // `moved`: the place is another one than around, so a block reads its stops anew there.
    float fold(const Slots& by, const Steps& below, float below_written, float below_styled, float written,
               int mode, float place, bool moved, Steps& out) {
        out.resize(by.size());
        float own = written, under = below_written;
        bool shared = true, anew = false;
        for (size_t i = 0; i < by.size(); ++i) {
            const Slot& slot = by[i];
            if (shared && !(i < below.size() && below[i].id == slot.id)) {
                shared = false;
                under = below_styled;
                // A block's text comes to its new layers as it is drawn around the block.
                if (mode == FOLD_OPEN && !anew) own = below_styled;
            }
            const float parent = shared ? below[i].value : under;
            float delta = own - under, got = own;
            if (shared && mode == FOLD_OPEN && !(slot.stops && moved)) got = anew ? own + (parent - under) : parent;
            else if (!slot.rule) got = own + slot.add[0];
            else if (slot.stops && mode == FOLD_PUSH) got = parent + delta;
            else {
                if (shared && mode == FOLD_OPEN) { anew = true; delta = 0.0f; }
                context->ask_kind = 0.0f;
                context->ask_depth = place;
                rule_ask(*context, slot.rule, slot.shape, slot.mask, 1, true, &parent, &delta, &got, &own);
                context->ask_depth = 0.0f;
                got = style_or(got, own);
            }
            out[i] = {slot.id, got};
            own = got;
            under = parent;
        }
        return own;
    }
    // The family a font is drawn in, of what a rule or a stop answered: -1 is `around`, and the
    // typeface the code wrote stays the family it wrote (its own icons and glyph ranges).
    static int family(float answer, int around, int written) {
        const int faced = answer < 0 ? around : (int)fminf(answer, FONT_FAMILIES);
        return font_kin(faced) == font_kin(written) ? written : faced;
    }
    // The font that comes into force over `top` under the rules `rules` without a push of the
    // code's (a view begins, a style block opens). `which` says what it is asked (FONT_SIZE and
    // the others); what is not asked stays as it is around. The place first: where it moves,
    // all that is on stops is read anew there. `placed` is the place with FONT_PLACED.
    FontLevel entered(const FontRules& rules, const FontLevel& top, int which, float placed, const FontLevel* written = nullptr) {
        FontLevel level = top;
        if (written) {
            level.family = written->family;
            level.size = written->size;
            level.weight = written->weight;
            if (font_kin(level.family) != font_kin(top.family)) level.faced = written->faced;
        }
        if (level.family < 0 || level.size <= 0.0f) return level;
        bool moved = false;
        if (rules.reach()) {
            float place = top.place;
            if (which & FONT_PLACED) place += placed;
            else if (which & FONT_PLACE && rules.places.rule) place = value(rules.places, place, 0.0f, place, true);
            else if (which & FONT_STEPS) place += 1.0f;
            level.place = place;
            moved = level.place != top.place;
        }
        const FontRule& sizes = rules.sizes; const FontRule& weights = rules.weights; const FontRule& faces = rules.faces;
        if (rules.layered) {
            const int mode = (which & FONT_STEPS) ? FOLD_STEP : FOLD_OPEN;
            level.sized = fold(rules.size_layers, top.sizes, top.size, top.sized, level.size, mode, level.place, moved, level.sizes);
            level.weighted = fold(rules.weight_layers, top.weights, top.weight, top.weighted, level.weight, mode, level.place, moved,
                                  level.weights);
        } else {
        if ((which & FONT_SIZE) || (sizes.stops && moved)) {
            if (!written && sizes.given) level.size_shift += sizes.fixed;
            const float base = level.size + (sizes.stops ? level.size_shift : 0.0f);
            level.sized = sizes.stops && !sizes.rule ? base + font_stop(*sizes.stops, level.place, true)
                : value(sizes, top.sized, level.size - top.size, base, !written, level.place);
        }
        if ((which & FONT_WEIGHT) || (weights.stops && moved)) {
            if (!written && weights.given) level.weight_shift += weights.fixed;
            const float base = level.weight + (weights.stops ? level.weight_shift : 0.0f);
            level.weighted = weights.stops && !weights.rule ? base + font_stop(*weights.stops, level.place, true)
                : value(weights, top.weighted, level.weight - top.weight, base, !written, level.place);
        }
        }
        if (faces.stops) {
            if (which & FONT_FACE || moved) level.faced = family(font_stop(*faces.stops, level.place, false), top.faced, level.family);
        } else if (which & FONT_FACE && (faces.rule || faces.given))
            level.faced = family(faces.given ? faces.fixed :
                value(faces, (float)top.faced, (float)level.family, (float)level.family, true), top.faced, level.family);
        return level;
    }
    // The level at this position, with any later block applied over it.
    FontLevel over(int at) {
        const FontLevel below = context->font_at(at);
        if (below.family < 0) return levels.back();
        if (blocks.empty() || at >= blocks.back().first) return below;
        FontLevel current = below;
        for (const Block& block : blocks)
            if (at < block.first) current = entered(block.rules, current, block.which, block.place);
        return current;
    }
    // A font comes into force without a push of the code's (`entered`). Returns the font to draw
    // with: `current` while the styled one is not baked.
    ImFont* enter(int which, ImFont* current, float placed = 0.0f) {
        context->last_parent = -1;
        levels.push_back(entered(by, levels.back(), which, placed));
        const auto& level = levels.back();
        ImFont* styled = font_for(level.faced, level.sized, level.weighted);
        return styled ? styled : current;
    }
    // The code pushes `font` (ImGui::PushFont): the font to push in its place. It keeps its place,
    // its offset in size and weight from the font around it, and its family: the family around
    // it when the code wrote the same typeface as around it, else the one it wrote (a code font
    // under a serif). A family rule is asked for each, with what was written as `delta`.
    ImFont* push(ImFont* font) {
        context->last_parent = -1;
        const FontLevel top = levels.back();
        auto known = font_faces().find(font);
        if (known == font_faces().end()) {
            // Not a font of the host's: as written, and what is pushed over it sees the font under it.
            FontLevel as_written = top;
            as_written.family = -1;
            levels.push_back(as_written);
            return font;
        }
        const Face& face = known->second;
        const bool around = top.size > 0.0f;
        FontLevel level = {face.family, face.size, face.weight, 0.0f, 0.0f, face.family, top.place, top.size_shift, top.weight_shift};
        if (by.layered && around) {
            level.sized = fold(by.size_layers, top.sizes, top.size, top.sized, face.size, FOLD_PUSH, top.place, false, level.sizes);
            level.weighted = fold(by.weight_layers, top.weights, top.weight, top.weighted, face.weight, FOLD_PUSH, top.place, false, level.weights);
        } else if (by.layered) {
            level.sized = face.size; level.weighted = face.weight;
        } else {
        level.sized = by.sizes.stops ? top.sized + face.size - top.size :
            value(by.sizes, around ? top.sized : face.size, around ? face.size - top.size : 0.0f, face.size, false);
        level.weighted = by.weights.stops ? top.weighted + face.weight - top.weight :
            value(by.weights, around ? top.weighted : face.weight, around ? face.weight - top.weight : 0.0f, face.weight, false);
        }
        const int kept = around && top.family >= 0 && top.faced >= 0 && font_kin(top.family) == font_kin(face.family) ? top.faced : face.family;
        level.faced = family(by.faces.rule && around && top.faced >= 0
                             ? value(by.faces, (float)top.faced, (float)face.family, (float)face.family, false) : -1.0f,
                             kept, face.family);
        levels.push_back(std::move(level));
        if (level.sized == face.size && level.weighted == face.weight && level.faced == face.family) return font;
        ImFont* styled = font_for(level.faced, level.sized, level.weighted);
        return styled ? styled : font;
    }
    void pop() {
        context->last_parent = -1;
        if ((int)levels.size() > floor) levels.pop_back();
    }
};
// Resolve once per fill. Only text needs an atlas lookup, using the same containment
// search as its colour. Keep the written offset of a pushed font and ImGui's UI scale.
inline void Style::step(int on) {
    if (last_parent == on) {
        type.push_back(type.back());
        return;
    }
    last_parent = on;
    const FontLevel below = letters->over(on);
    const FontLevel& here = letters->levels.back();
    if (type.size() < levels.size()) type.resize(levels.size());
    type.push_back(letters->entered(letters->by, below, FONT_VIEW, 0, &here));
}
inline void Style::text(int at, const ImFont*& font, float& size, int fills) {
    if (!fills && (at >= (int)type.size() || type[at].family < 0)) return;
    const FontLevel& here = letters->levels.back();
    if (here.family < 0) return;
    FontLevel below = letters->over(at);
    // Measure a box before its width is known, using the same steps as Style::step.
    for (int i = 0; i < fills; ++i)
        below = letters->entered(letters->by, below, FONT_VIEW, 0, &here);
    const int face = here.family == below.family || font_kin(here.family) == font_kin(below.family) ? below.faced : here.faced;
    const float points = below.sized + (here.size - below.size);
    const float weight = below.weighted + (here.weight - below.weight);
    if (points == here.sized && weight == here.weighted && face == here.faced) return;
    if (ImFont* styled = font_for(face, points, weight)) {
        size = (size / font->FontSize) * styled->FontSize;
        font = styled;
    }
}
// The FontRun of the view that is drawing, or null: fonts are pushed as written.
inline FontRun*& font_top() {
    static thread_local FontRun* value = nullptr;
    return value;
}

// A text grid measured in one view may be painted in several captures. Resolve its
// face in the current atlas, and keep the same metrics over fills such as the gutter.
inline bool push_grid_font(int family, float size, float weight) {
    ImFont* font = font_for(family, size, weight);
    if (!font) return false;
    FontRun* run = font_top();
    if (run) {
        run->context->last_parent = -1;
        run->levels.push_back(FontLevel{});   // as for an unregistered font, popped by PopFont
        font_top() = nullptr;
    }
    try {
        ImGui::PushFont(font);
    } catch (...) {
        font_top() = run;
        if (run) run->pop();
        throw;
    }
    font_top() = run;
    return true;
}

// A font in force as one number, for a host that keeps which font was around a view's call: two
// calls under the same number are under the same font (family, size and weight, written and
// styled, and the place on the stops). 0 is no font. The numbers of sizes and weights outlive a bake: an atlas is baked again
// between runs, and a size stays what it was.
struct LevelHash {
    size_t operator()(const FontLevel& k) const {
        size_t h = k.hash(1469598103934665603ull);
        return h ^ h >> 29;
    }
};
struct LevelSame {
    bool operator()(const FontLevel& a, const FontLevel& b) const {
        return !memcmp(&a, &b, offsetof(FontLevel, weight_shift) + sizeof(float))
            && a.sizes == b.sizes && a.weights == b.weights;
    }
};
const unsigned FONT_UNTOLD = 0x80000000u;    // the numbers from here on are fonts the host did not tell
struct FontTokens {
    std::unordered_map<FontLevel, unsigned, LevelHash, LevelSame> known;
    std::vector<FontLevel> levels;      // levels[token - first]
    unsigned first = 1, untold = 0;     // no number is given twice
};
inline FontTokens& font_tokens() { static FontTokens value; return value; }
// Lever: how many fonts are kept by number. Past it all go: a view told an old number keeps the
// font it was last told, and its next call tells it anew.
const size_t FONT_TOKENS = 4096;
inline unsigned font_token(const FontLevel& level, ImFont* font) {
    FontTokens& tokens = font_tokens();
    if (level.family < 0) {
        // A font the host did not tell: known by itself, until the next bake frees it.
        if (!font) return 0;
        auto found = fonts_untold().find(font);
        if (found == fonts_untold().end()) found = fonts_untold().emplace(font, FONT_UNTOLD | ++tokens.untold).first;
        return found->second;
    }
    auto found = tokens.known.find(level);
    if (found != tokens.known.end()) return found->second;
    if (tokens.levels.size() >= FONT_TOKENS) {
        tokens.first += (unsigned)tokens.levels.size();
        tokens.known.clear();
        tokens.levels.clear();
    }
    const unsigned token = tokens.first + (unsigned)tokens.levels.size();
    tokens.levels.push_back(level);
    tokens.known.emplace(level, token);
    return token;
}
// The font a number stands for. False for 0, a font that was not told and a number that is gone.
inline bool font_of(unsigned token, FontLevel& level) {
    const FontTokens& tokens = font_tokens();
    if (token >= FONT_UNTOLD || token < tokens.first || token - tokens.first >= tokens.levels.size()) return false;
    level = tokens.levels[token - tokens.first];
    return true;
}
}
