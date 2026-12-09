#pragma once
// Relative styles: a level is a scope of the pushes a view makes, and each property of what is drawn
// in it is what a rule makes of the level around it.
//
// Levels (Style::push, pop, box, ui; the hooks are in imgui.cpp, imgui_widgets.cpp and imgui_draw.cpp):
//   - pushes with no UI between them (PushID, BeginGroup, a clip on the current window's draw list,
//     a style block) are one run, and the run opens one level. A pop ends the run. A view call is a
//     level of its own (RetainedCapture opens it), and so is what Begin opens, until End.
//   - an opaque filled rectangle at least STYLE_LEAST on both axes is a box. One drawn while the level
//     has had no UI and no box is that level's box; any other opens a level of its own, which ends at
//     the first UI written in it outside its rectangle, or with the scope it was drawn in.
//   - everything else (text, outlines, lines, see-through fills, items) is UI on the current level.
//   - nested pushes are one level only when no UI comes between their pops too: a run that proves
//     otherwise is split (Style::split), corrected in the same run, and its next run opens it apart.
// A level has kinds (what opened or joined it: view, style, id, group, clip, background, window,
// widget). A property steps at a level when one of its kinds is in that property's mask
// (style_flag_masks, told by style_flags); elsewhere the level passes on the value around it. Each
// property of a level is resolved the first time something needs it (Style::tone, Style::round).
//
// Colours: a level's colour is what the rule makes of the level around it and of its own offset
// from that level as written (0 where it wrote none). Everything else drawn on it keeps its written
// offset from it. A colour is worked on as extended Rec. 2020: Rec. 2020 primaries, the sRGB curve,
// no ceiling, so a result above white is packed as an HDR colour and nothing is clamped but black.
// Corner radii go the same way (a level's box), and so does the width of the outline that hugs a
// level's box; any other outline keeps its offset.
//
// A font is relative to the font around it (FontRun, at the end of this file). It is drawing, not
// layout: what a view measures is unstyled, and its text is drawn at the styled font.
//
// Levers: EDGE, LEAST and HUG below; the kinds and the properties: STYLE_KINDS and STYLE_STEPPED.
#include "imgui.h"
#include "imgui_internal.h"
#include <cmath>
#include <cstring>
#include <set>
#include <unordered_map>
#include <vector>

namespace meltygui {

const float STYLE_EDGE = 1.0f;      // pixels a shape may reach past a fill and still be drawn on it
const float STYLE_LEAST = 4.0f;     // a fill thinner than this is a mark (a caret, a rule), not a level
const float STYLE_HUG = 3.0f;       // pixels the bounds of a shape may be from a fill's and still be that fill's own (its outline)
const float STYLE_OUTLINE = 16.0f;  // and how far outside it on every side alike: a thick outline

struct Tone {
    float r, g, b;
    bool operator==(const Tone& o) const { return r == o.r && g == o.g && b == o.b; }
};
// The radii of a rectangle's corners: top left, top right, bottom right, bottom left.
struct Radii {
    float tl, tr, br, bl;
    bool sharp() const { return tl <= 0.0f && tr <= 0.0f && br <= 0.0f && bl <= 0.0f; }
};
// The margins of a box, in pixels.
struct Sides {
    float l, t, r, b;
    bool none() const { return l == 0.0f && t == 0.0f && r == 0.0f && b == 0.0f; }
    bool operator==(const Sides& o) const { return l == o.l && t == o.t && r == o.r && b == o.b; }
};
// The margin around each item that the view which draws lays out in `window`, or none (`sides`
// null): ImGui::ItemSize and ImGui::SameLine put it between two items. A RetainedCapture sets it
// for its run (margin_enter) and gives it back as it ends.
struct ItemMargin { const Sides* sides = nullptr; const void* window = nullptr; };
inline ItemMargin& style_margin() { static thread_local ItemMargin value; return value; }

// The kinds of a level, one bit each in this order (style_level_kinds names them): a view call,
// a style block or @style, a push of an ID, a group or a clip from the code, a box, what Begin
// pushes, and any other push ImGui makes inside its widgets. One more is a name here and the
// place that adds it.
#define STYLE_KINDS(X) X(view) X(style) X(id) X(group) X(clip) X(background) X(window) X(widget)
#define X(name) LEVEL_##name,
enum { STYLE_KINDS(X) LEVEL_KINDS };
#undef X
// The properties that step, in the order style_flags takes their masks (relative_style.py:
// STEPPED). One more is a name here and a mask read where it is resolved.
#define STYLE_STEPPED(X) X(background) X(radius) X(outline) X(margin) X(font) X(weight) X(face) X(level)
#define X(name) STEP_##name,
enum { STYLE_STEPPED(X) STEPS };
#undef X
const unsigned short LEVEL_ALL = (1 << LEVEL_KINDS) - 1;
// Per property, the kinds of level it steps at (a bit per kind). Every kind until told.
inline unsigned short* style_flag_masks() {
    static unsigned short value[STEPS] = {LEVEL_ALL, LEVEL_ALL, LEVEL_ALL, LEVEL_ALL, LEVEL_ALL, LEVEL_ALL, LEVEL_ALL, LEVEL_ALL};
    return value;
}
inline int style_level_kind_count() { return LEVEL_KINDS; }
inline const char* style_level_kind(int at) {
#define X(name) #name,
    static const char* const names[] = {STYLE_KINDS(X)};
#undef X
    return names[at];
}
// Who pushes (Style::source): ImGui inside a widget, the code through the binding (core.pyx), a
// view call (RetainedCapture), Begin and End.
enum { SOURCE_WIDGET, SOURCE_CALLER, SOURCE_VIEW, SOURCE_WINDOW };

// A level (Style::levels). Its properties are resolved when first needed (`resolved`): what it
// wrote (`written`, `corners`, `stroke`; else the level around it's) and how it is drawn.
struct Level {
    ImVec2 min, max;            // its rectangle: its box, else its clip, group or view (`rect`)
    Tone written, styled;       // its colour as written and as drawn
    Radii corners, rounded;     // its corners as written and as drawn
    float stroke, stroked;      // the outline that hugs its box as written and as drawn, else the one around it
    Sides edge;                 // its margin (RetainedCapture::cascade)
    int on;                     // the level it is in
    int rules;                  // the rules in force where it opened (Style::told)
    int box;                    // the first vertex of its box on the view's list, or -1
    int opened;                 // the vertex where it opened (a split moves what was drawn from here)
    unsigned key;               // the key of the push that opened it (Style::splits)
    unsigned short kinds;       // a bit per kind (STYLE_KINDS), ORed as members join
    unsigned short given;       // a bit per property a style block or @style in it gives (style steps only those)
    unsigned char resolved;     // RESOLVED_* bits
    unsigned char open;         // its pushes still open
    unsigned char ui, boxed, holds, lone, rect, closed, sharp;
    unsigned char frame;        // a lone box a widget drew inside its own item: it ends with the widget (unframe);
                                // 2: one below the item's top (a slider's grab), a part the pointer goes past
    unsigned char apart;        // a learned split opened it apart from the run it would have joined
    unsigned char called;       // a view was called on it
    unsigned char placed;       // a style block in it gives the place on the stops as a number (`place`)
    float place;
    int font;                   // the font its text is drawn at (FontRun::levels), -1 until asked (Style::font_of)
    int font_from;              // the font a code push put in force where it opened, -1: the one of the level it is in
};
enum { RESOLVED_TONE = 1, RESOLVED_CORNERS = 2, RESOLVED_STROKE = 4 };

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
    X(depth, s.ask_depth)
#define X(name, value) STYLE_##name,
enum { STYLE_ARGUMENTS(X) STYLE_ARGUMENT_COUNT };
#undef X
static_assert(STYLE_ARGUMENT_COUNT <= 15, "a shape holds an argument's place in one hex digit");
const int STYLE_PER_VALUE = 1 << STYLE_parent | 1 << STYLE_delta;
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
// A rule that answers None (core.pyx gives NaN) leaves a colour or a corner as written.
inline float style_or(float answer, float written) { return answer != answer ? written : answer; }
struct Style;
struct FontRun;
// The arguments of `mask` that are read from the view that draws, for each of `count` values.
inline void style_context(const Style& s, int mask, int count, float (*given)[4]);

// A rule for `count` values (three channels, four corners), answered by the binding (core.pyx):
// `given` is four floats per argument, in the order of STYLE_ARGUMENTS; `shape` says which to pass.
// `each`: it is asked value by value with numbers (a margin's sides); otherwise once, with `parent`
// and `delta` all the values together (a colour, the corners: core.pyx StyleValue).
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
// Colours moved by a level's offset (Style::mark), for every view and run: a colour drawn on a
// level of the same tones as written and as styled is the same colour. Lever: MARK_MEMO (a power of 2).
const int MARK_MEMO = 1024;
struct MarkMemo { ImU32 col, styled; Tone written, shifted; bool used; };
inline MarkMemo* mark_memo() { static MarkMemo table[MARK_MEMO]; return table; }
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
struct RuleAnswer { float styled[4]; };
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
inline std::unordered_map<RuleKey, RuleAnswer, RuleHash>& rule_answers() {
    static std::unordered_map<RuleKey, RuleAnswer, RuleHash> value;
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
inline void rule_ask(const Style& s, void* rule, int shape, int mask, int count, bool each, const float* parent, const float* offset, float* styled) {
    RuleKey key;
    memset(&key, 0, sizeof key);    // the padding and the unused values are hashed
    key.rule = rule;
    key.count = count;
    key.each = each;
    if (mask & 1 << STYLE_parent) for (int i = 0; i < count; ++i) key.given[STYLE_parent][i] = parent[i];
    if (mask & 1 << STYLE_delta) for (int i = 0; i < count; ++i) key.given[STYLE_delta][i] = offset[i];
    if (mask & ~STYLE_PER_VALUE) style_context(s, mask, count, key.given);
    auto& answers = rule_answers();
    auto found = answers.find(key);
    if (found == answers.end()) {
        RuleAnswer answer = {};
        for (int i = 0; i < count; ++i) answer.styled[i] = parent[i] + offset[i];
        if (style_rule()) style_rule()(rule, shape, count, each, &key.given[0][0], answer.styled);
        if (answers.size() > 65536) {
            // Lever: how many answers are kept. Past it all go, and each rule's next recheck says it
            // answers anew: the views drawn with what it answered run again.
            answers.clear();
            for (auto& asked : rule_asked()) { asked.second.keys = std::vector<RuleKey>(); asked.second.dropped = true; }
        }
        found = answers.emplace(key, answer).first;
        RuleAsked& asked = rule_asked()[rule];
        asked.shape = shape;
        asked.keys.push_back(key);
    }
    for (int i = 0; i < count; ++i) styled[i] = found->second.styled[i];
}

// The rules in force from a place in the run on (Style::told, outlines, space): each level keeps
// the ones it opened under (Level::rules), so a level resolved later is resolved with them.
struct Rules {
    void* rule = nullptr;           // of colours, borrowed from the capture that owns the Style; null: as written
    int rule_shape = 0, rule_mask = 0;
    void* round = nullptr;          // of corner radii, or null: as written
    int round_shape = 0, round_mask = 0;
    void* outline = nullptr;        // of outline widths, or the fixed `outline_width`, or none (`outlining` false)
    int outline_shape = 0, outline_mask = 0;
    float outline_width = 0.0f;
    bool outlining = false;
    void* gap = nullptr;            // of margins (RetainedCapture::cascade), the fixed sides, or none (`gap_on` false)
    int gap_shape = 0;
    Sides gap_fixed = {0, 0, 0, 0};
    bool gap_on = false;
};

// The levels of one view's run (RetainedCapture::style). levels[0] is what the view sits on, [1]
// the view itself; `at` is the level what is drawn now is on.
struct Style {
    std::vector<Rules> told_rules;  // [now] is in force
    int now = 0;
    std::vector<Level> levels;
    int at = 0;
    bool run = false;               // the last thing was a push: a push now joins the level it opened
    bool viewing = false;           // the view's own pushes are being made: they join its level
    bool quiet = false;             // an item that is no UI is laid (the group's own, in ImGui::EndGroup)
    unsigned char source = SOURCE_WIDGET;   // who pushes now (SOURCE_*)
    ImDrawList* list = nullptr;     // the view's own draw list: its clips are pushes, its shapes are kept by level
    bool busy = false;              // a box is drawing: the shapes it is made of are styled already
    struct Seen { ImU32 col; int under; ImU32 styled; };
    Seen seen[16];                  // the last colours marked, by colour and level
    ImVec2 whole;                   // the view's size (a height that wraps: 1)
    // The pushes still open, by what they push (ID, GROUP, CLIP, STYLE), each a member.
    enum { SIDE_ID, SIDE_GROUP, SIDE_CLIP, SIDE_STYLE, SIDES };
    std::vector<int> sides[SIDES];
    // Each push of the run: what it pushed, the level it opened or joined, and the vertices of the
    // view's list as it was pushed and popped (Style::split moves what was drawn between).
    struct Member { unsigned key; unsigned short kind; int level, pushed, popped, levels_at; };
    std::vector<Member> members;
    int pending = -1;               // a member popped while its level has others open: a split if UI comes first
    int merging = -1;               // a level a learned split opened closed: merged back if its level's pop follows
    // Where the levels change on the view's own list: what is drawn from `vertex` on is on `level`.
    struct Segment { int vertex, level; };
    std::vector<Segment> segments;
    // The keys of the pushes whose runs split: kept from run to run, so the next one opens them apart.
    std::vector<unsigned> splits;
    bool moved = false;             // a split changed what is corrected on the next run only (corners, outlines, a child's ground)
    int ordinals[SIDES] = {0, 0, 0, 0};     // pushes of each kind since the ID on top (push keys)
    float ask_kind = 0.0f, ask_depth = 0.0f;    // the `kind` and `depth` of what a margin rule is asked for now
    unsigned serial = 0;            // counts each change of a level that was resolved (style_level keeps its last answer by it)
    // --- Fonts are drawing, not layout: ImGui keeps the fonts as written and every measure is
    // unstyled. A level's font steps where its kinds hit a font property's flags (font_of), the
    // AddText hook draws its runs at it (text), and the capture's reflow makes their room.
    FontRun* fonts = nullptr;       // the run's fonts (RetainedCapture::fonts), null: text as written
    struct CodeFont { int level, font; };
    std::vector<CodeFont> code_fonts;   // the fonts the code pushed (ImGui::PushFont), each at its level
    // Each text run drawn on the view's own list: its vertices, where it was written and how large,
    // written and drawn, and its letters (`letters`) to draw it again when a split changes its font.
    struct TextRun {
        int first, last, level, font, item, text, length;
        ImVec2 pos, written, drawn;
        float size, wrap;
        const ImFont* face;         // the font it was written in
        ImVec4 clip;
        bool fine, own;             // clipped on the CPU; drawn at its level's font (no code push)
    };
    std::vector<TextRun> texts;
    std::vector<char> letters;
    // Each item (ImGui::ItemAdd): its rectangle, the vertex it began at, and whether it follows the
    // last one on its line (SameLine with no offset): the reflow moves it with what grows before it.
    struct Item { ImVec2 min, max; int vertex; unsigned char flows; };
    std::vector<Item> items;
    bool flowing = false;
    // The last item, whatever the fonts (a box inside it after it is its widget's frame: `frame`).
    ImVec2 item_min, item_max;
    int item_vertex = -1;
    int font_of(int i);
    int font_now();
    void font_push(ImFont* font);
    void font_pop();
    bool text(ImDrawList* drawing, const ImFont* font, float size, const ImVec2& pos, ImU32 col,
              const char* begin, const char* end, float wrap, const ImVec4* fine);
    void refont_split(int from, int to, int first, int last);
    // A window begun in the run (ImGui::Begin): the levels there were and the one drawn on. End
    // closes what it opened. A popup, tooltip or menu opens over the view's ground.
    // Its pushes that are never popped (the host clip) end with it: `sides` are cut back to the note.
    struct Note { const void* window; int levels, at; int sides[SIDES]; };
    std::vector<Note> notes;
    void window_begin(const void* window, bool portal) {
        Note note{window, (int)levels.size(), at, {}};
        for (int k = 0; k < SIDES; ++k) note.sides[k] = (int)sides[k].size();
        notes.push_back(note);
        if (portal) at = 0;
        run = false;
    }
    void window_end(const void* window) {
        if (notes.empty() || notes.back().window != window) return;
        const Note note = notes.back();
        notes.pop_back();
        for (int x = note.levels; x < (int)levels.size(); ++x) if (!levels[x].closed) { levels[x].closed = 1; levels[x].open = 0; }
        for (int k = 0; k < SIDES; ++k) if ((int)sides[k].size() > note.sides[k]) sides[k].resize(note.sides[k]);
        if (pending >= 0 && members[pending].level >= note.levels) pending = -1;
        at = note.at;
        run = false;
    }

    const Rules& rules() const { return told_rules[now]; }
    void tell(const Rules& r) {
        if (told_rules.size() > 1024) {
            // (Rules told over and over in one run: keep the vector from growing without end.)
            told_rules[now] = r;
            return;
        }
        told_rules.push_back(r);
        now = (int)told_rules.size() - 1;
    }
    // The rules of what is drawn from here on, each with its shape.
    void told(void* rule_, int rule_shape_, void* round_, int round_shape_) {
        Rules r = rules();
        r.rule = rule_; r.rule_shape = rule_shape_; r.rule_mask = style_mask(rule_shape_);
        r.round = round_; r.round_shape = round_shape_; r.round_mask = style_mask(round_shape_);
        tell(r);
    }
    // The rule of outline widths from here on (borrowed), a fixed width when it is null, or none.
    void outlines(void* rule_, int shape_, float width, bool on) {
        Rules r = rules();
        r.outline = rule_; r.outline_shape = shape_; r.outline_mask = style_mask(shape_); r.outline_width = width; r.outlining = on;
        tell(r);
    }
    // The margin of the levels opened from here on: a rule asked for each side, the fixed sides
    // when it is null, or none.
    void space(void* rule_, int shape_, const Sides& fixed, bool on) {
        Rules r = rules();
        r.gap = rule_; r.gap_shape = shape_; r.gap_fixed = fixed; r.gap_on = on;
        tell(r);
    }
    // A run begins on `ground`, with the rules told before it.
    void begin(const Rules& r, const Level& ground, ImDrawList* own) {
        told_rules.clear();
        told_rules.push_back(r);
        now = 0;
        levels.clear();
        if (levels.capacity() < 256) levels.reserve(256);
        levels.push_back(ground);
        Level& g = levels[0];
        g.edge = Sides{0, 0, 0, 0};
        g.on = 0; g.rules = 0; g.box = -1; g.opened = 0; g.key = 0; g.kinds = 0; g.given = 0;
        g.resolved = RESOLVED_TONE | RESOLVED_CORNERS | RESOLVED_STROKE;
        g.open = 1; g.ui = 0; g.boxed = 0; g.holds = 0; g.lone = 0; g.rect = 0; g.closed = 0; g.sharp = 0; g.apart = 0; g.called = 0;
        g.placed = 0; g.place = 0.0f; g.font = 0; g.font_from = -1; g.frame = 0;
        code_fonts.clear(); texts.clear(); letters.clear(); items.clear(); flowing = false;
        item_vertex = -1;
        at = 0; run = viewing = quiet = busy = moved = false;
        source = SOURCE_WIDGET;
        list = own;
        for (auto& side : sides) side.clear();
        members.clear();
        if (members.capacity() < 256) members.reserve(256);
        segments.clear();
        notes.clear();
        pending = merging = -1;
        for (int& n : ordinals) n = 0;
        for (auto& seen_one : seen) seen_one.under = -1;
        ++serial;
    }
    int vertices() const { return list ? list->VtxBuffer.Size : 0; }
    // What is drawn from here on is on `at`.
    void segment(const ImDrawList* drawing) {
        if (drawing != list) return;
        const int vertex = list->VtxBuffer.Size;
        if (!segments.empty() && segments.back().level == at) return;
        if (!segments.empty() && segments.back().vertex == vertex) segments.back().level = at;
        else segments.push_back(Segment{vertex, at});
    }
    // A level opens over `at` with the kinds `kinds`, and is the one drawn on.
    int open(unsigned short kinds, unsigned key) {
        Level l;
        memset(&l, 0, sizeof l);
        l.on = at; l.rules = now; l.box = -1; l.opened = vertices(); l.key = key; l.kinds = kinds;
        l.font = -1;
        l.font_from = !code_fonts.empty() && code_fonts.back().level == at ? code_fonts.back().font : -1;
        if (fonts && at > 0) font_of(at);     // what it is in is whole now: its font is asked with the rules there
        levels.push_back(l);
        at = (int)levels.size() - 1;
        return at;
    }
    void close(int i) {
        Level& l = levels[i];
        l.closed = 1; l.open = 0;
        if (at == i) at = l.on;
    }
    // Level `i` ends, with what is open in it.
    void close_to(int i) {
        int x = at;
        while (x > i && x != levels[x].on) x = levels[x].on;
        if (x == i)
            for (int y = at; y != i; y = levels[y].on) close(y);
        if (at != i) { levels[i].closed = 1; levels[i].open = 0; return; }
        close(i);
    }
    // The view's own level, over its ground: its own pushes join it until `seal`.
    void view(unsigned short given) {
        open(1 << LEVEL_view, 0);
        Level& l = levels[at];
        l.given = given;
        if (given) l.kinds |= 1 << LEVEL_style;
        l.min = ImVec2(0, 0); l.max = whole; l.rect = 1;
        viewing = true;
        run = false;
    }
    void seal() { viewing = false; run = false; }
    // A view is called, or the code pushes (push): the frame a widget drew inside its item before
    // it (a hovered button's) has ended with that widget, so what follows is not on it.
    void unframe() {
        while (at > 1 && levels[at].frame && levels[at].lone && !levels[at].open) close(at);
    }
    // The view's tint: the box of its level, a sharp rectangle (the raster paints it so).
    void tint(Tone tone) {
        Level& l = levels[at];
        l.boxed = 1; l.sharp = 1; l.kinds |= 1 << LEVEL_background;
        l.written = tone;
        l.corners = Radii{0, 0, 0, 0};
        l.resolved = 0;
    }
    bool split_known(unsigned key) const {
        for (unsigned known : splits) if (known == key) return true;
        return false;
    }
    // The key of a push of `side` (Style::splits): an ID push by its ID, anything else by the ID on
    // top, what it is, and how many of it came since that ID.
    unsigned key_of(int side, unsigned id) {
        if (side == SIDE_ID) { for (int& n : ordinals) n = 0; return id; }
        const unsigned ordinal = (unsigned)ordinals[side]++;
        unsigned h = id * 2654435761u ^ (unsigned)(side + 1) * 40503u ^ ordinal * 2246822519u;
        return h ^ h >> 15;
    }
    // A push: its kind is its own from the code (`source` CALLER) or a style block, else whose it is.
    void push(int side, unsigned id, const ImVec2* a = nullptr, const ImVec2* c = nullptr) {
        static const int own[SIDES] = {LEVEL_id, LEVEL_group, LEVEL_clip, LEVEL_style};
        const bool code = side == SIDE_STYLE || source == SOURCE_CALLER;
        const int kind = code ? own[side]
                         : source == SOURCE_VIEW ? LEVEL_view : source == SOURCE_WINDOW ? LEVEL_window : LEVEL_widget;
        if (code) unframe();
        const unsigned key = key_of(side, id);
        const int pushed = vertices();
        int level;
        if (viewing) { level = at; levels[at].kinds |= (unsigned short)(1 << kind); }
        else if (run && !split_known(key) && at > 1) { level = at; levels[at].kinds |= (unsigned short)(1 << kind); }
        else {
            const bool would = run && at > 1;
            level = open((unsigned short)(1 << kind), key);
            levels[level].apart = would;
        }
        members.push_back(Member{key, (unsigned short)(1 << kind), level, pushed, -1, (int)levels.size()});
        sides[side].push_back((int)members.size() - 1);
        Level& l = levels[level];
        ++l.open;
        if (a && !l.rect) { l.min = *a; l.max = *c; l.rect = 1; }
        run = true;
        if (merging >= 0) merging = -1;
    }
    // The innermost push of `side` ends. `a`..`c`: what it held (a group's rectangle).
    void pop(int side, const ImVec2* a = nullptr, const ImVec2* c = nullptr) {
        std::vector<int>& open_ = sides[side];
        if (open_.empty()) return;
        const int m = open_.back();
        open_.pop_back();
        members[m].popped = vertices();
        const int i = members[m].level;
        run = false;
        if (side == SIDE_ID) for (int& n : ordinals) n = 0;
        Level& l = levels[i];
        if (l.closed) return;
        if (a && !l.rect) { l.min = *a; l.max = *c; l.rect = 1; }
        if (merging >= 0 && levels[merging].on == i) merge();
        merging = -1;
        if (--l.open == 0) {
            if (pending >= 0 && members[pending].level == i) pending = -1;     // its pops were adjacent: one level
            close_to(i);
            if (levels[i].apart) merging = i;
        } else if (i > 1 && !(levels[i].kinds & 1 << LEVEL_view)) pending = m;
    }
    // A style block opens: kind `style`, for the properties it gives (`given`, a bit per STEP_*).
    void block(unsigned short given) {
        const unsigned char was = source;
        source = SOURCE_CALLER;
        push(SIDE_STYLE, levels[at].key);
        source = was;
        Level& l = levels[at];
        l.given |= given;
    }
    static bool holding(const Level& l, const ImVec2& a, const ImVec2& c) {
        return a.x >= l.min.x - STYLE_EDGE && a.y >= l.min.y - STYLE_EDGE && c.x <= l.max.x + STYLE_EDGE && c.y <= l.max.y + STYLE_EDGE;
    }
    // A lone box's level ends at what is drawn in it outside its rectangle.
    void end_outside(const ImVec2& a, const ImVec2& c) {
        while (at > 1 && levels[at].lone && !levels[at].open && !holding(levels[at], a, c)) close(at);
    }
    // UI at `p`: the level it is on has UI, and a pending split is one.
    void ui(const ImVec2& p) {
        if (quiet) return;
        end_outside(p, p);
        levels[at].ui = 1;
        run = false;
        if (pending >= 0) split();
        merging = -1;
    }
    // An item from `p` to `q` (ImGui::ItemAdd).
    void item(const ImVec2& p, const ImVec2& q) {
        if (quiet) return;
        ui(p);
        levels[at].holds = 1;
        item_min = p; item_max = q; item_vertex = vertices();
        if (fonts) items.push_back(Item{p, q, vertices(), (unsigned char)flowing});
        flowing = false;
    }

    // --- What a level resolves to (lazily) --------------------------------------------------------
    bool steps(const Level& l, int step) const {
        unsigned short kinds = l.kinds;
        if (!(l.given & 1 << step)) kinds &= (unsigned short)~(1 << LEVEL_style);
        return (kinds & style_flag_masks()[step]) != 0;
    }
    // Its colour: what the rule makes of the one around it and its own offset from it (0: it
    // wrote none), where it steps; elsewhere its written offset from the one around it.
    void tone(int i) {
        if (levels[i].resolved & RESOLVED_TONE) return;
        const int on = levels[i].on;
        tone(on);
        const Tone pw = levels[on].written, ps = levels[on].styled;
        const Tone written = levels[i].boxed ? levels[i].written : pw;
        Tone styled = {written.r + ps.r - pw.r, written.g + ps.g - pw.g, written.b + ps.b - pw.b};
        const Rules& r = told_rules[levels[i].rules];
        if (r.rule && steps(levels[i], STEP_background)) {
            const Tone offset = {written.r - pw.r, written.g - pw.g, written.b - pw.b};
            Tone asked = styled;
            void* rule = r.rule;
            rule_ask(*this, rule, r.rule_shape, r.rule_mask, 3, false, &ps.r, &offset.r, &asked.r);
            styled = {style_or(asked.r, written.r), style_or(asked.g, written.g), style_or(asked.b, written.b)};
        }
        // A rule that leaves the colour where it was written leaves it exactly there: what is drawn
        // on it is not moved at all (mark).
        if (fabsf(styled.r - written.r) < 1e-5f && fabsf(styled.g - written.g) < 1e-5f && fabsf(styled.b - written.b) < 1e-5f)
            styled = written;
        Level& l = levels[i];
        l.written = written; l.styled = styled; l.resolved |= RESOLVED_TONE;
    }
    // Its corners the same way, with the rule of radii. A tint is sharp.
    void round(int i) {
        if (levels[i].resolved & RESOLVED_CORNERS) return;
        const int on = levels[i].on;
        round(on);
        const Radii pc = levels[on].corners, pr = levels[on].rounded;
        const bool sharp = levels[i].sharp;
        const Radii corners = sharp ? Radii{0, 0, 0, 0} : levels[i].boxed ? levels[i].corners : pc;
        Radii rounded = sharp ? corners : Radii{fmaxf(corners.tl + pr.tl - pc.tl, 0.0f), fmaxf(corners.tr + pr.tr - pc.tr, 0.0f),
                                                fmaxf(corners.br + pr.br - pc.br, 0.0f), fmaxf(corners.bl + pr.bl - pc.bl, 0.0f)};
        const Rules& r = told_rules[levels[i].rules];
        if (!sharp && r.round && steps(levels[i], STEP_radius)) {
            const Radii turn = {corners.tl - pc.tl, corners.tr - pc.tr, corners.br - pc.br, corners.bl - pc.bl};
            Radii asked = rounded;
            void* rule = r.round;
            rule_ask(*this, rule, r.round_shape, r.round_mask, 4, false, &pr.tl, &turn.tl, &asked.tl);
            rounded = {fmaxf(style_or(asked.tl, corners.tl), 0.0f), fmaxf(style_or(asked.tr, corners.tr), 0.0f),
                       fmaxf(style_or(asked.br, corners.br), 0.0f), fmaxf(style_or(asked.bl, corners.bl), 0.0f)};
        }
        Level& l = levels[i];
        l.corners = corners; l.rounded = rounded; l.resolved |= RESOLVED_CORNERS;
    }
    // Its outline: the one around it until one hugs its box (outlined).
    void stroke(int i) {
        if (levels[i].resolved & RESOLVED_STROKE) return;
        const int on = levels[i].on;
        stroke(on);
        Level& l = levels[i];
        l.stroke = levels[on].stroke; l.stroked = levels[on].stroked; l.resolved |= RESOLVED_STROKE;
    }

    // --- The hooks --------------------------------------------------------------------------------
    // An opaque rectangle at least STYLE_LEAST on both axes: the box of the level it is drawn on, or
    // a level of its own. Its colour as drawn; `corners` come in as written and go out as drawn.
    ImU32 box(const ImDrawList* drawing, const ImVec2& a, const ImVec2& c, ImU32 col, Radii& corners) {
        end_outside(a, c);
        Level* l = &levels[at];
        if (at > 0 && !l->ui && !l->boxed) {
            l->kinds |= 1 << LEVEL_background;
            if (l->resolved) ++serial;
            l->resolved = 0;
        } else {
            const bool framed = item_vertex >= 0 && vertices() >= item_vertex && a.x >= item_min.x - STYLE_EDGE
                && a.y >= item_min.y - STYLE_EDGE && c.x <= item_max.x + STYLE_EDGE && c.y <= item_max.y + STYLE_EDGE;
            open(1 << LEVEL_background, 0);
            l = &levels[at];
            l->lone = 1;
            l->frame = framed ? (a.y > item_min.y + STYLE_EDGE ? 2 : 1) : 0;
            run = true;
        }
        l->boxed = 1; l->written = unpack_tone(col); l->corners = corners;
        l->min = a; l->max = c; l->rect = 1;
        l->box = drawing == list ? vertices() : -1;
        segment(drawing);
        const int i = at;
        tone(i); round(i);
        corners = levels[i].rounded;
        return levels[i].styled == levels[i].written ? col : pack_tone(levels[i].styled, col);
    }
    // The corners of a rectangle that is no box (an outline, a thin fill): moved by what the corners
    // of the level it is drawn on moved.
    Radii turned(Radii corners) {
        round(at);
        const Level& l = levels[at];
        return {fmaxf(corners.tl + l.rounded.tl - l.corners.tl, 0.0f), fmaxf(corners.tr + l.rounded.tr - l.corners.tr, 0.0f),
                fmaxf(corners.br + l.rounded.br - l.corners.br, 0.0f), fmaxf(corners.bl + l.rounded.bl - l.corners.bl, 0.0f)};
    }
    // The width an outline of the rectangle a..c written `written` pixels wide is drawn. One that
    // hugs the box of the level it is on is that level's own: what the outline rule makes of the
    // outline around it and its own offset from that one, where the level steps; any other keeps
    // its written offset from the level's.
    float outlined(const ImDrawList* drawing, const ImVec2& a, const ImVec2& c, float written) {
        ui(a);
        segment(drawing);
        const int i = at;
        stroke(i);
        float width = written + levels[i].stroked - levels[i].stroke;
        if (hugs(i, a, c)) {
            const int on = levels[i].on;
            stroke(on);
            const float stroke_on = levels[on].stroke, stroked_on = levels[on].stroked;
            width = written + stroked_on - stroke_on;
            const Rules& r = rules();       // an outline is drawn under the rules in force as it is drawn
            if (r.outlining && steps(levels[i], STEP_outline)) {
                width = r.outline_width;
                if (r.outline) {
                    const float delta = written - stroke_on;
                    float asked = width;
                    void* rule = r.outline;
                    rule_ask(*this, rule, r.outline_shape, r.outline_mask, 1, true, &stroked_on, &delta, &asked);
                    width = style_or(asked, written);
                }
            }
            width = fmaxf(width, 0.0f);
            levels[i].stroke = written; levels[i].stroked = width;
        }
        return fmaxf(width, 0.0f);
    }
    // The bounds a..c are the rectangle of level `i`, within STYLE_HUG. The view's own level is the
    // view's rectangle, whose bottom is not known when its height wraps. Lever: which outline is a level's own.
    bool hugs(int i, const ImVec2& a, const ImVec2& c) const {
        const Level& l = levels[i];
        if (!l.rect) return false;
        const bool view = i == 1 && !(l.boxed && !l.sharp);
        const ImVec2 lo = view ? ImVec2(0.0f, 0.0f) : l.min, hi = view ? whole : l.max;
        return fabsf(a.x - lo.x) <= STYLE_HUG && fabsf(a.y - lo.y) <= STYLE_HUG && fabsf(c.x - hi.x) <= STYLE_HUG
               && (fabsf(c.y - hi.y) <= STYLE_HUG || (view && whole.y <= 1.0f));
    }
    // A colour drawn at `p`: moved by what the level it is on moved.
    ImU32 mark(const ImDrawList* drawing, const ImVec2& p, ImU32 col) {
        ui(p);
        segment(drawing);
        const int i = at;
        tone(i);
        const Level& l = levels[i];
        if (l.written == l.styled) return col;
        Seen& s = seen[((col * 2654435761u) >> 24 ^ (ImU32)i) & 15];
        if (s.col == col && s.under == i) return s.styled;
        ImU32 key;
        memcpy(&key, &l.styled.r, sizeof key);
        MarkMemo& m = mark_memo()[((col ^ key * 2246822519u) * 2654435761u >> 22) & (MARK_MEMO - 1)];
        if (!(m.used && m.col == col && m.written == l.written && m.shifted == l.styled)) {
            Tone t = unpack_tone(col);
            t = {t.r + l.styled.r - l.written.r, t.g + l.styled.g - l.written.g, t.b + l.styled.b - l.written.b};
            m = MarkMemo{col, pack_tone(t, col), l.written, l.styled, true};
        }
        s.col = col; s.under = i; s.styled = m.styled;
        return s.styled;
    }

    // --- Splits (pops work as pushes) ----------------------------------------------------------------
    // The level of member `pending` took UI after that member's pop and before the next one: it
    // and the members pushed after it are a level of their own, inside the rest. What was drawn
    // while they were open moves there, its colours corrected in place; the next run opens them
    // apart (`splits`). Corners, outlines and the ground of a view called there are the next run's.
    void split() {
        const int m = pending;
        pending = -1;
        const Member member = members[m];
        const int i = member.level;
        // What the members from `m` on pushed, and what stays.
        unsigned short moving = 0, staying = (unsigned short)(levels[i].kinds & (1 << LEVEL_background | 1 << LEVEL_style));
        for (int k = 0; k < (int)members.size(); ++k)
            if (members[k].level == i) {
                if (k >= m) moving |= members[k].kind;
                else staying |= members[k].kind;
            }
        std::vector<Tone> before;
        snapshot(i, before);
        Level inner;
        memset(&inner, 0, sizeof inner);
        inner.on = i; inner.rules = levels[i].rules; inner.box = -1; inner.opened = member.pushed;
        inner.key = member.key; inner.kinds = moving; inner.closed = 1; inner.ui = 1;
        inner.given = levels[i].given;
        inner.font = -1; inner.font_from = -1;
        // The box moves with them when it was drawn after their push.
        if (levels[i].boxed && levels[i].box >= member.pushed) {
            inner.boxed = 1; inner.written = levels[i].written; inner.corners = levels[i].corners;
            inner.min = levels[i].min; inner.max = levels[i].max; inner.rect = 1; inner.box = levels[i].box;
            inner.kinds |= 1 << LEVEL_background;
            levels[i].boxed = 0; levels[i].box = -1;
            staying &= (unsigned short)~(1 << LEVEL_background);
        }
        levels.push_back(inner);
        const int n = (int)levels.size() - 1;
        before[n] = before[i];      // what was drawn there was drawn at the offsets of `i`
        levels[i].kinds = staying;
        // The levels opened while they were open are in the new one.
        for (int x = member.levels_at; x < n; ++x)
            if (levels[x].on == i && levels[x].opened >= member.pushed) levels[x].on = n;
        retag(i, n, member.pushed, member.popped);
        recolour(i, before);
        if (fonts) refont_split(i, n, member.pushed, member.popped);
        if (!split_known(member.key)) splits.push_back(member.key);
    }
    // A level a learned split opened ended, and the pop of the level around it follows with no UI
    // between: it was one level after all. What was drawn in it is the outer level's again.
    void merge() {
        const int i = merging, outer = levels[i].on;
        merging = -1;
        std::vector<Tone> before;
        snapshot(outer, before);
        for (Segment& s : segments) if (s.level == i) s.level = outer;
        for (Level& l : levels) if (l.on == i && &l != &levels[i]) l.on = outer;
        levels[outer].kinds |= levels[i].kinds;
        recolour(outer, before);
        for (size_t k = 0; k < splits.size(); ++k)
            if (splits[k] == levels[i].key) { splits.erase(splits.begin() + (long)k); break; }
    }
    // The offsets (styled less written) of level `i` and the levels in it, before they change.
    void snapshot(int i, std::vector<Tone>& before) {
        before.assign(levels.size() + 1, Tone{0, 0, 0});
        for (int x = i; x < (int)levels.size(); ++x)
            if (x == i || inside(x, i)) {
                tone(x);
                before[x] = Tone{levels[x].styled.r - levels[x].written.r, levels[x].styled.g - levels[x].written.g,
                                 levels[x].styled.b - levels[x].written.b};
            }
    }
    bool inside(int x, int i) const {
        for (int y = x; y > i; y = levels[y].on) if (levels[y].on == i) return true;
        return false;
    }
    // What was drawn on `from` between the vertices `first` and `last` is on `to`.
    void retag(int from, int to, int first, int last) {
        if (last < 0) last = vertices();
        std::vector<Segment> out;
        out.reserve(segments.size() + 4);
        for (size_t k = 0; k < segments.size(); ++k) {
            const Segment s = segments[k];
            const int end = k + 1 < segments.size() ? segments[k + 1].vertex : vertices();
            if (s.level != from || end <= first || s.vertex >= last) { out.push_back(s); continue; }
            if (s.vertex < first) out.push_back(Segment{s.vertex, from});
            out.push_back(Segment{ImMax(s.vertex, first), to});
            if (end > last) out.push_back(Segment{last, from});
        }
        segments.swap(out);
    }
    // Level `i` and those in it are resolved anew, and what was drawn on them is moved by what
    // their colours moved. Corners and outlines that are others now are the next run's (`moved`).
    void recolour(int i, const std::vector<Tone>& before) {
        std::vector<Radii> rounded(levels.size());
        std::vector<float> stroked(levels.size());
        for (int x = i; x < (int)levels.size(); ++x)
            if (x == i || inside(x, i)) {
                round(x); stroke(x);
                rounded[x] = levels[x].rounded; stroked[x] = levels[x].stroked;
                levels[x].resolved = 0;
            }
        ++serial;
        for (auto& s : seen) s.under = -1;
        for (size_t k = 0; k < segments.size(); ++k) {
            const Segment s = segments[k];
            if (s.level != i && !inside(s.level, i)) continue;
            tone(s.level);
            const Level& l = levels[s.level];
            const Tone was = s.level < (int)before.size() ? before[s.level] : before[i];
            const Tone shift = {l.styled.r - l.written.r - was.r, l.styled.g - l.written.g - was.g, l.styled.b - l.written.b - was.b};
            if (fabsf(shift.r) < 1e-6f && fabsf(shift.g) < 1e-6f && fabsf(shift.b) < 1e-6f) continue;
            const int end = k + 1 < segments.size() ? segments[k + 1].vertex : vertices();
            ImDrawVert* v = list->VtxBuffer.Data;
            for (int at_ = s.vertex; at_ < end; ++at_) {
                Tone t = unpack_tone(v[at_].col);
                v[at_].col = pack_tone(Tone{t.r + shift.r, t.g + shift.g, t.b + shift.b}, v[at_].col);
            }
        }
        for (int x = i; x < (int)levels.size(); ++x)
            if (x == i || inside(x, i)) {
                round(x); stroke(x);
                if (x < (int)rounded.size() && (memcmp(&levels[x].rounded, &rounded[x], sizeof(Radii)) != 0 || levels[x].stroked != stroked[x]))
                    moved = true;
                if (levels[x].called) moved = true;        // a view was called there: its ground was another
            }
    }

    // --- Margins ------------------------------------------------------------------------------------
    // The margin of a level of `kinds` with `depth` margins around it, the nearest of them `around`.
    // False: it takes none (the rule answered None).
    bool room(void* rule_, int shape_, const Sides& fixed, const Sides& around, unsigned short kinds, int depth, Sides& out) {
        out = Sides{0, 0, 0, 0};
        if (!rule_) { out = fixed; return true; }
        const int mask = style_mask(shape_);
        ask_kind = (float)kinds; ask_depth = (float)depth;
        const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float got[4];
        rule_ask(*this, rule_, shape_, mask, 4, true, &around.l, none, got);
        if (got[0] != got[0] || got[1] != got[1] || got[2] != got[2] || got[3] != got[3]) return false;
        out = {fmaxf(got[0], 0.0f), fmaxf(got[1], 0.0f), fmaxf(got[2], 0.0f), fmaxf(got[3], 0.0f)};
        return true;
    }
};

// Who pushes, for the length of a call (Style::source): the binding's push wrappers (CALLER),
// RetainedCapture (VIEW), Begin and End (WINDOW).
struct StyleSource {
    Style* style; unsigned char was;
    StyleSource(Style* s, unsigned char source) : style(s), was(s ? s->source : 0) { if (s) s->source = source; }
    ~StyleSource() { if (style) style->source = was; }
};
// The Style of the view that is drawing, or null: nothing is styled. Every hook reads it from the
// draw list's shared data, one load.
inline Style*& style_top() { return GImGui->DrawListSharedData.Levels; }
// The binding's side (core.pyx): its push wrappers are the code's own pushes (`source` CALLER),
// and a style block is a push of kind `style` giving `given` (a bit per STEP_*).
inline unsigned char style_caller() {
    Style* s = GImGui ? style_top() : nullptr;
    if (!s) return 0xFF;
    const unsigned char was = s->source;
    s->source = SOURCE_CALLER;
    return was;
}
// The hooks are off between the two (a child's image is no shape of the view that draws it).
inline void* style_off() { if (!GImGui) return nullptr; Style* s = style_top(); style_top() = nullptr; return s; }
inline void style_on(void* s) { if (GImGui) style_top() = static_cast<Style*>(s); }
inline void style_source_back(unsigned char was) { if (was != 0xFF) if (Style* s = style_top()) s->source = was; }
inline void style_block_open(unsigned short given) { if (GImGui) if (Style* s = style_top()) s->block(given); }
inline void style_block_close() { if (GImGui) if (Style* s = style_top()) s->pop(Style::SIDE_STYLE); }
inline void style_flags_set(int at, unsigned short mask) { if (at >= 0 && at < STEPS) style_flag_masks()[at] = mask; }
inline int style_steps_count() { return STEPS; }
inline const char* style_step_name(int at) {
#define X(name) #name,
    static const char* const names[] = {STYLE_STEPPED(X)};
#undef X
    return names[at];
}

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
inline void style_curve_set(float range, float octaves) {
    style_curve().range = range; style_curve().octaves = octaves;
    for (int i = 0; i < MARK_MEMO; ++i) mark_memo()[i].used = false;     // HDR colours unpack by the curve
}
inline void style_forget() { rule_answers().clear(); rule_asked().clear(); }
// Drop what one rule answered: the host freed it, and its address may be the next rule's.
inline void style_forget_rule(void* rule) {
    auto asked = rule_asked().find(rule);
    if (asked == rule_asked().end()) return;
    for (const RuleKey& key : asked->second.keys) rule_answers().erase(key);
    rule_asked().erase(asked);
}
// Ask `rule` again for all it has answered, once a frame: a rule may read what is outside it. True
// when an answer is another one now, or the rule names other arguments than it was asked with
// (`shape`: its code was replaced); its answers are dropped then, and it is asked as shapes are drawn.
inline bool style_recheck(void* rule, int shape, int frame) {
    auto asked = rule_asked().find(rule);
    if (asked == rule_asked().end() || asked->second.checked == frame || !style_rule()) return false;
    asked->second.checked = frame;
    auto& answers = rule_answers();
    bool changed = asked->second.dropped || asked->second.shape != shape;
    if (!changed) for (const RuleKey& key : asked->second.keys) {
        auto found = answers.find(key);
        if (found == answers.end()) continue;
        float now[4];
        memcpy(now, found->second.styled, sizeof now);      // a rule that raises leaves its answer
        style_rule()(rule, shape, key.count, key.each, &key.given[0][0], now);
        if (memcmp(now, found->second.styled, sizeof(float) * key.count) != 0) { changed = true; break; }
    }
    if (changed) {
        for (const RuleKey& key : asked->second.keys) answers.erase(key);
        rule_asked().erase(asked);
    }
    return changed;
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
    // How many stops the longest list has: the place is held within them. 0: nothing is on stops.
    int reach() const {
        size_t most = 0;
        for (const FontRule* by : {&sizes, &weights, &faces})
            if (by->stops && by->stops->size() > most) most = by->stops->size();
        return (int)most;
    }
};
// What a font that comes into force without a push is asked (FontRun::entered): its size, its
// weight, its family, its place by the rule; FONT_STEPS: a view begins, one stop on without a
// rule; FONT_PLACED: its place is the number that is told with it.
enum { FONT_SIZE = 1, FONT_WEIGHT = 2, FONT_FACE = 4, FONT_PLACE = 8, FONT_STEPS = 16, FONT_PLACED = 32, FONT_VIEW = 31 };
// A font in force: its family, its size and weight as the code wrote them, and as styled
// (`faced`: the family it is drawn in), and its place on the stops.
// `family` -1: no font the host told. `size` 0: nothing is known of what is around.
struct FontLevel {
    int family = -1; float size = 0.0f, weight = 0.0f, sized = 0.0f, weighted = 0.0f;
    int faced = -1; float place = 0.0f;
};
inline FontLevel font_level(ImFont* font) {
    auto known = font_faces().find(font);
    if (known == font_faces().end()) return FontLevel();
    const Face& face = known->second;
    return FontLevel{face.family, face.size, face.weight, face.size, face.weight, face.family, 0.0f};
}
// The value of `stops` at `place`: between two a size and a weight blend, and a family is the
// nearer one (the further at the midpoint). Past either end the end holds.
inline float font_hold(float value, float least, float most) { return value < least ? least : value > most ? most : value; }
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

    void begin(const FontRules& by_, const FontLevel& around, Style* context_) {
        by = by_; context = context_; floor = 1;
        levels.clear();
        levels.push_back(around);
    }
    // One value of a font: the rule's of the one around it (`parent`, as styled) and its own
    // offset from that as written (`delta`; of a family, the family as written). `enters`: no code pushed it (a view begins, a style
    // block opens), which is where a number is the value. A rule's None is `written`.
    float value(const FontRule& by, float parent, float delta, float written, bool enters, float least, float most) {
        float styled = parent + delta;
        if (by.rule) {
            context->ask_kind = context->ask_depth = 0.0f;
            rule_ask(*context, by.rule, by.shape, style_mask(by.shape), 1, true, &parent, &delta, &styled);
            styled = style_or(styled, written);
        } else if (by.given && enters) styled = by.fixed;
        return styled < least ? least : styled > most ? most : styled;
    }
    // The family a font is drawn in, of what a rule or a stop answered: -1 is `around`, and the
    // typeface the code wrote stays the family it wrote (its own icons and glyph ranges).
    static int family(float answer, int around, int written) {
        const int faced = answer < 0.0f ? around : (int)answer;
        return font_kin(faced) == font_kin(written) ? written : faced;
    }
    // The font that comes into force over `top` under the rules `rules` without a push of the
    // code's (a view begins, a style block opens). `which` says what it is asked (FONT_SIZE and
    // the others); what is not asked stays as it is around. The place first: where it moves,
    // all that is on stops is read anew there. `placed` is the place with FONT_PLACED.
    FontLevel entered(const FontRules& rules, const FontLevel& top, int which, float placed) {
        FontLevel level = top;
        if (level.family < 0 || level.size <= 0.0f) return level;
        bool moved = false;
        if (const int reach = rules.reach()) {
            float place = top.place;
            if (which & FONT_PLACED) place = placed;
            else if (which & FONT_PLACE && rules.places.rule) place = value(rules.places, place, 0.0f, place, true, 0.0f, (float)(reach - 1));
            else if (which & FONT_STEPS) place += 1.0f;
            level.place = font_hold(place, 0.0f, (float)(reach - 1));
            moved = level.place != top.place;
        }
        const FontRule& sizes = rules.sizes; const FontRule& weights = rules.weights; const FontRule& faces = rules.faces;
        if (sizes.stops) {
            if (which & FONT_SIZE || moved) level.sized = font_hold(font_stop(*sizes.stops, level.place, true), FONT_SMALLEST, FONT_LARGEST);
        } else if (which & FONT_SIZE) level.sized = value(sizes, level.sized, 0.0f, level.size, true, FONT_SMALLEST, FONT_LARGEST);
        if (weights.stops) {
            if (which & FONT_WEIGHT || moved) level.weighted = font_hold(font_stop(*weights.stops, level.place, true), FONT_LIGHTEST, FONT_HEAVIEST);
        } else if (which & FONT_WEIGHT) level.weighted = value(weights, level.weighted, 0.0f, level.weight, true, FONT_LIGHTEST, FONT_HEAVIEST);
        if (faces.stops) {
            if (which & FONT_FACE || moved) level.faced = family(font_stop(*faces.stops, level.place, false), top.faced, level.family);
        } else if (which & FONT_FACE && (faces.rule || faces.given))
            level.faced = family(value(faces, (float)top.faced, (float)level.family, (float)level.family, true, -1.0f, FONT_FAMILIES), top.faced, level.family);
        return level;
    }
    // A font comes into force without a push of the code's (`entered`). Returns the font to draw
    // with: `current` while the styled one is not baked.
    ImFont* enter(int which, ImFont* current, float placed = 0.0f) {
        const FontLevel level = entered(by, levels.back(), which, placed);
        levels.push_back(level);
        ImFont* styled = font_for(level.faced, level.sized, level.weighted);
        return styled ? styled : current;
    }
    // The code pushes `font` (ImGui::PushFont) over `top`: the font it is drawn at. It keeps its
    // place, its offset in size and weight from the font around it, and its family: the family
    // around it when the code wrote the same typeface as around it, else the one it wrote (a code
    // font under a serif). A family rule is asked for each, with what was written as `delta`. A
    // font that is not the host's is as written (family -1), and what is pushed over it sees the
    // font under it.
    FontLevel pushing(const FontLevel& top, ImFont* font) {
        auto known = font_faces().find(font);
        if (known == font_faces().end())
            return FontLevel{-1, top.size, top.weight, top.sized, top.weighted, top.faced, top.place};
        const Face& face = known->second;
        const bool around = top.size > 0.0f;
        FontLevel level = {face.family, face.size, face.weight, 0.0f, 0.0f, face.family, top.place};
        level.sized = value(by.sizes, around ? top.sized : face.size, around ? face.size - top.size : 0.0f, face.size, false, FONT_SMALLEST, FONT_LARGEST);
        level.weighted = value(by.weights, around ? top.weighted : face.weight, around ? face.weight - top.weight : 0.0f, face.weight, false, FONT_LIGHTEST, FONT_HEAVIEST);
        const int kept = around && top.family >= 0 && top.faced >= 0 && font_kin(top.family) == font_kin(face.family) ? top.faced : face.family;
        level.faced = family(by.faces.rule && around && top.faced >= 0
                             ? value(by.faces, (float)top.faced, (float)face.family, (float)face.family, false, -1.0f, FONT_FAMILIES) : -1.0f,
                             kept, face.family);
        return level;
    }
    // The font a level written in `font` is drawn at: the styled one, `font` while that is not
    // baked or where it is as written.
    static ImFont* drawn_at(const FontLevel& level, ImFont* font) {
        if (level.family < 0 || (level.sized == level.size && level.weighted == level.weight && level.faced == level.family)) return font;
        ImFont* styled = font_for(level.faced, level.sized, level.weighted);
        return styled ? styled : font;
    }
    // Outside any view (FontLoose): the font to push in place of `font`.
    ImFont* push(ImFont* font) {
        const FontLevel level = pushing(levels.back(), font);
        levels.push_back(level);
        return drawn_at(level, font);
    }
    void pop() { if ((int)levels.size() > floor) levels.pop_back(); }

    // --- A view's styled run (Style::font_of): every font it draws at, by number. levels[k] is
    // written in written[k] (what ImGui has, and every measure) and drawn at drawn[k]; [0] is the
    // font around the view.
    std::vector<ImFont*> written, drawn;
    void start(const FontRules& by_, const FontLevel& around, ImFont* font, Style* context_) {
        by = by_; context = context_; floor = 1;
        levels.clear(); written.clear(); drawn.clear();
        add(around, font);
    }
    int add(const FontLevel& level, ImFont* font) {
        levels.push_back(level);
        written.push_back(font);
        drawn.push_back(drawn_at(level, font));
        return (int)levels.size() - 1;
    }
    // A level steps (`which`: FONT_SIZE and the others) over the font `base`: its number, `base`
    // itself where nothing changes.
    int step(int base, int which, float placed) {
        const FontLevel level = entered(by, levels[base], which, placed);
        if (memcmp(&level, &levels[base], sizeof level) == 0) return base;
        return add(level, written[base]);
    }
    // The code pushes `font` over `base`.
    int pushed(int base, ImFont* font) { return add(pushing(levels[base], font), font); }
};

// --- The fonts of a level (Style), now that FontRun is whole --------------------------------------
// Its font: the one in force where it opened (a code push in the level around it, else that
// level's), stepped for the font properties whose flags its kinds hit (StyleFlags).
inline int Style::font_of(int i) {
    if (levels[i].font >= 0) return levels[i].font;
    const int base = levels[i].font_from >= 0 ? levels[i].font_from : font_of(levels[i].on);
    const Level& l = levels[i];
    int which = 0;
    if (steps(l, STEP_font)) which |= FONT_SIZE;
    if (steps(l, STEP_weight)) which |= FONT_WEIGHT;
    if (steps(l, STEP_face)) which |= FONT_FACE;
    if (steps(l, STEP_level)) which |= FONT_PLACE | FONT_STEPS;
    if (l.placed) which |= FONT_PLACED;
    const float place = l.place;
    const int font = which ? fonts->step(base, which, place) : base;
    levels[i].font = font;
    return font;
}
// The font text is drawn at now: the code's last push while it is open where it was pushed or
// around the level drawn on, else the level's.
inline int Style::font_now() {
    if (code_fonts.empty()) return font_of(at);
    const CodeFont& top = code_fonts.back();
    if (top.level == at) return top.font;
    for (int x = at; x > 0; x = levels[x].on)
        if (levels[x].on == top.level) return font_of(at);      // a level opened inside it: its font steps from the push
    return top.font;
}
inline void Style::font_push(ImFont* font) {
    if (!fonts) return;
    const int base = font_now();
    code_fonts.push_back(CodeFont{at, fonts->pushed(base, font)});
}
inline void Style::font_pop() { if (!code_fonts.empty()) code_fonts.pop_back(); }
// A text run (ImDrawList::AddText), written in `font` at `size`: drawn at the font in force
// (font_now), and kept when it is on the view's own list. False: drawn as written by the caller
// (written in another font than ImGui has here, or on another list at the font it was written in).
inline bool Style::text(ImDrawList* drawing, const ImFont* font, float size, const ImVec2& pos, ImU32 col,
                        const char* begin, const char* end, float wrap, const ImVec4* fine) {
    const int f = font_now();
    if (fonts->written[f] != font) return false;
    ImFont* styled = fonts->drawn[f];
    const bool own = drawing == list;
    if (styled == font && !own) return false;
    const float at_size = styled == font ? size : size * styled->FontSize / font->FontSize;
    ImVec4 clip = drawing->_CmdHeader.ClipRect;
    if (fine) {
        clip.x = ImMax(clip.x, fine->x); clip.y = ImMax(clip.y, fine->y);
        clip.z = ImMin(clip.z, fine->z); clip.w = ImMin(clip.w, fine->w);
    }
    const int first = drawing->VtxBuffer.Size;
    const bool texture = styled->ContainerAtlas->TexID != drawing->_CmdHeader.TextureId;
    if (texture) drawing->PushTextureID(styled->ContainerAtlas->TexID);
    styled->RenderText(drawing, at_size, pos, col, clip, begin, end, wrap, fine != nullptr);
    if (texture) drawing->PopTextureID();
    if (!own) return true;
    TextRun run;
    run.first = first; run.last = drawing->VtxBuffer.Size; run.level = at; run.font = f;
    run.text = (int)letters.size(); run.length = (int)(end - begin);
    run.pos = pos; run.size = size; run.wrap = wrap; run.face = font; run.clip = clip; run.fine = fine != nullptr;
    run.own = code_fonts.empty() || f == font_of(at);
    run.written = font->CalcTextSizeA(size, FLT_MAX, wrap, begin, end);
    run.drawn = styled == font ? run.written : styled->CalcTextSizeA(at_size, FLT_MAX, wrap, begin, end);
    // The item it is the text of: the last one laid out, when it is in its rectangle.
    run.item = -1;
    if (!items.empty()) {
        const Item& it = items.back();
        if (it.vertex <= first && pos.x >= it.min.x - STYLE_EDGE && pos.y >= it.min.y - STYLE_EDGE
            && pos.x <= it.max.x + STYLE_EDGE && pos.y <= it.max.y + STYLE_EDGE)
            run.item = (int)items.size() - 1;
    }
    letters.insert(letters.end(), begin, end);
    texts.push_back(run);
    return true;
}
// A split moved what was drawn on `from` between the vertices `first` and `last` to `to`: a run
// there whose font is another one now is drawn again in place. One whose glyphs come out other
// (clipped otherwise) is the next run's (`moved`).
inline void Style::refont_split(int from, int to, int first, int last) {
    if (last < 0) last = vertices();
    static thread_local ImDrawList* scratch = nullptr;
    for (TextRun& run : texts) {
        if (run.level != from || run.first < first || run.first >= last) continue;
        run.level = to;
        if (!run.own) continue;
        const int f = font_of(to);
        if (f == run.font) continue;
        ImFont* styled = fonts->drawn[f];
        const float at_size = run.size * styled->FontSize / run.face->FontSize;
        if (!scratch) scratch = IM_NEW(ImDrawList)(list->_Data);
        scratch->_ResetForNewFrame();
        scratch->PushClipRect(ImVec2(run.clip.x, run.clip.y), ImVec2(run.clip.z, run.clip.w));
        scratch->PushTextureID(styled->ContainerAtlas->TexID);
        const char* begin = letters.data() + run.text;
        styled->RenderText(scratch, at_size, run.pos, 0xFFFFFFFFu, run.clip, begin, begin + run.length, run.wrap, run.fine);
        if (scratch->VtxBuffer.Size != run.last - run.first) { moved = true; continue; }
        ImDrawVert* to_ = list->VtxBuffer.Data + run.first;
        for (int k = 0; k < scratch->VtxBuffer.Size; ++k) { to_[k].pos = scratch->VtxBuffer[k].pos; to_[k].uv = scratch->VtxBuffer[k].uv; }
        run.font = f;
        run.drawn = styled->CalcTextSizeA(at_size, FLT_MAX, run.wrap, begin, begin + run.length);
    }
}
// The FontRun of the view that is drawing, or null: fonts are pushed as written.
inline FontRun*& font_top() {
    static thread_local FontRun* value = nullptr;
    return value;
}

// A font in force as one number, for a host that keeps which font was around a view's call: two
// calls under the same number are under the same font (family, size and weight, written and
// styled, and the place on the stops). 0 is no font. The numbers of sizes and weights outlive a bake: an atlas is baked again
// between runs, and a size stays what it was.
struct LevelHash {
    size_t operator()(const FontLevel& k) const {
        ImU32 words[7];
        memcpy(words, &k, sizeof words);
        size_t h = 1469598103934665603ull;
        for (ImU32 word : words) h = (h ^ word) * 1099511628211ull;
        return h ^ h >> 29;
    }
};
struct LevelSame {
    bool operator()(const FontLevel& a, const FontLevel& b) const { return memcmp(&a, &b, sizeof a) == 0; }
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
// What a view called here begins on, by one number (style_level): the font in force (font_token)
// and the level of the run it is called in, resolved. A host keeps the number per call and runs
// the view again when it is another one; a run of the view alone begins on the level it names
// (RetainedCapture::around).
struct Ground {
    Tone written, styled;
    Radii corners, rounded;
    float stroke, stroked;
    unsigned font;              // its font_token
    int styled_run;             // 1: called in a styled run, the rest is its level; 0: no level
};
struct GroundHash {
    size_t operator()(const Ground& k) const {
        ImU32 words[sizeof(Ground) / 4];
        memcpy(words, &k, sizeof words);
        size_t h = 1469598103934665603ull;
        for (ImU32 word : words) h = (h ^ word) * 1099511628211ull;
        return h ^ h >> 29;
    }
};
struct GroundSame {
    bool operator()(const Ground& a, const Ground& b) const { return memcmp(&a, &b, sizeof a) == 0; }
};
struct GroundTokens {
    std::unordered_map<Ground, unsigned, GroundHash, GroundSame> known;
    std::vector<Ground> grounds;        // grounds[token - first]
    unsigned first = 1;                 // no number is given twice
};
inline GroundTokens& ground_tokens() { static GroundTokens value; return value; }
// Lever: how many are kept by number. Past it all go, as with FONT_TOKENS.
const size_t GROUND_TOKENS = 4096;
inline unsigned ground_token(const Ground& ground) {
    GroundTokens& tokens = ground_tokens();
    auto found = tokens.known.find(ground);
    if (found != tokens.known.end()) return found->second;
    if (tokens.grounds.size() >= GROUND_TOKENS) {
        tokens.first += (unsigned)tokens.grounds.size();
        tokens.known.clear();
        tokens.grounds.clear();
    }
    const unsigned token = tokens.first + (unsigned)tokens.grounds.size();
    tokens.grounds.push_back(ground);
    tokens.known.emplace(ground, token);
    return token;
}
inline bool ground_of(unsigned token, Ground& ground) {
    const GroundTokens& tokens = ground_tokens();
    if (token < tokens.first || token - tokens.first >= tokens.grounds.size()) return false;
    ground = tokens.grounds[token - tokens.first];
    return true;
}
}
