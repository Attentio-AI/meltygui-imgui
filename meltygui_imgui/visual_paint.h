#pragma once
// Resolve shared boundaries on original coordinates. The partition provides
// sibling order. ImGui retains ownership of controls and scrolling rows.
#include "visual_hierarchy.h"
#include "relative_style.h"

namespace meltygui { namespace visual {

struct Paint {
    struct Mark {
        int first, end, level;
        bool traced;
        int command = -1;
        ImVec4 limit;
    };
    enum Edge { Left = 1, Top = 2, Right = 4, Bottom = 8 };
    struct Placement {
        Rect box;
        Sides chain, edge;
        MarginDepth depth[4];
        int shared = 0;
        Axis flow = Overlay;
        bool fixed = false, pinned = false;
        float textRight = FLT_MAX;
        float advance = 0, cursor = 0, extra = 0;
        float top = FLT_MAX, bottom = -FLT_MAX, dy = 0, widest = 0;
        ImVec2 offset;
    };
    struct Decoration { Rect box; int first, end; ImGuiID scope; };
    struct Batch {
        ImDrawList* list = nullptr;
        ImGuiID window = 0;
        Style::Gap gap = {};
        Tree tree;
        std::vector<Leaf> leaves;
        std::vector<Mark> marks;
        std::vector<Decoration> decorations;
        std::unordered_map<ImGuiID, unsigned> sequence;
        std::vector<Placement> layout;
        struct Row {
            float y, b, extra, left, right;
            size_t first;
            ImGuiID id;
            float leading;
        };
        ImVec2 origin;
        ImGuiID exposed = 0;
        // The next item can be narrower than this one. Use the last submitted
        // silhouette only to return an exposed tail to its actual owner.
        void begin_rows(ImGuiWindow* w) {
            exposed = 0;
            if (window == w->ID && !rows.empty()) {
                ImVec2 p = ImGui::GetIO().MousePos;
                p.x += origin.x - w->DC.CursorStartPos.x;
                p.y += origin.y - w->DC.CursorStartPos.y;
                for (auto it = rows.rbegin(); it != rows.rend(); ++it)
                    if (p.x >= it->left && p.x < it->right && p.y >= it->y && p.y < it->b) {
                        if (it->extra < 0 && p.y >= it->b + it->extra) exposed = it->id;
                        break;
                    }
            }
            origin = w->DC.CursorStartPos;
            rows.clear();
        }
        std::vector<Row> rows;
        struct Wrap { size_t leaf; float growth; };
        std::vector<Wrap> wraps;
        std::vector<Leaf> authored;
        std::vector<Rect> positioned;

        const Rect& bounds(int i) const {
            return positioned.empty() ? tree.groups[i].box : positioned[i];
        }
        bool listRows = false;
        float growth = 0;
        ImGuiWindow* child = nullptr;
        bool inspect = false, tracing = false, moving = false;
        ImRect clip;
        std::vector<int> panels;

        bool continues(int first, ImGuiID scope) const {
            return !leaves.empty() && leaves.back().kind == Graphic && (leaves.back().id >> 32) == scope &&
                   marks.back().end == first && marks.back().traced == tracing;
        }

        void decorate(Rect box, int first, ImGuiID scope) {
            if (continues(first, scope) && leaves.back().box.contains(box)) {
                marks.back().end = list->VtxBuffer.Size;
                return;
            }
            decorations.push_back({box, first, list->VtxBuffer.Size, scope});
        }

        void add(Rect box, int kind, int first, int level, ImGuiID scope) {
            // A translucent face and matching border around a symbol travel
            // with it. A lone panel outline still belongs to its painted fill.
            if (kind == Graphic && decorations.size() >= 2) {
                const auto& border = decorations.back();
                const auto& face = decorations[decorations.size()-2];
                if (face.scope == scope && border.scope == scope && face.end == border.first &&
                    border.end == first && face.box == border.box && face.box.contains(box)) {
                    first = face.first;
                    box = face.box;
                    decorations.resize(decorations.size()-2);
                }
            }
            // Keep connected vector strokes/fills and an embedded image in
            // one slot. A texture switch changes shading, not vertex order.
            if ((kind == Graphic || kind == Image) && continues(first, scope) && marks.back().level == level) {
                Rect& outer = leaves.back().box;
                if (outer.contains(box) || (kind == Graphic && box.x <= outer.r && box.r >= outer.x &&
                                             box.y <= outer.b && box.b >= outer.y)) {
                    if (!outer.contains(box)) outer.include(box);
                    marks.back().end = list->VtxBuffer.Size;
                    return;
                }
            }
            uint64_t id = (uint64_t(scope) << 32) | sequence[scope]++;
            leaves.push_back({id, kind, box});
            marks.push_back({first, list->VtxBuffer.Size, level, tracing});
            const auto& clips = list->_ClipRectStack;
            if (kind == Text && clips.Size > 1) {
                const auto& a = clips.back();
                const auto& b = clips[clips.Size-2];
                if (a.x > b.x || a.y > b.y || a.z < b.z || a.w < b.w) {
                    marks.back().command = list->CmdBuffer.Size-1;
                    marks.back().limit = b;
                }
            }
        }

        // Keep near and far anchors. Only boxes spanning most of the parent stretch.
        static void anchor(float& a, float& b, float lo, float hi, float left, float right, bool box) {
            const float width = b - a, near = a - lo, far = hi - b;
            if (box && width > (hi - lo) * 0.6f) {
                a = left + near;
                b = right - far;
            } else {
                const float move = std::abs(near - far) < 2 ? (left + right - lo - hi) * 0.5f :
                                   near < far ? left - lo : right - hi;
                a += move;
                b += move;
            }
            if (box) {
                a = ImClamp(a, left, right);
                b = ImClamp(b, a, right);
            }
        }

        Rect inside(Rect box, int p, bool stretch) const {
            if (p < 0) return box;
            Rect from = bounds(p), to = layout[p].box;
            anchor(box.x, box.r, from.x, from.r, to.x, to.r, stretch);
            anchor(box.y, box.b, from.y, from.b, to.y, to.b, stretch);
            return box;
        }

        static void inset(float& a, float& b, float left, float right, float minimum = STYLE_LEAST) {
            float room = ImMax(0.f, b - a - minimum);
            float scale = left + right > room ? room / (left + right) : 1.f;
            a += left * scale;
            b -= right * scale;
        }

        // Each original edge consumes one stop. Matching a parent's boundary
        // inherits its position and its stop, even if other sides are distinct.
        void resolve(int i, Style& style, Sides chain, MarginDepth depth) {
            const auto& group = tree.groups[i];
            auto& at = layout[i];
            const int p = group.parent;
            const Rect a = group.box;
            if (p >= 0) {
                const Rect b = tree.groups[p].box;
                if (std::abs(a.x-b.x) <= STYLE_EDGE) at.shared |= Left;
                if (std::abs(a.y-b.y) <= STYLE_EDGE) at.shared |= Top;
                if (std::abs(a.r-b.r) <= STYLE_EDGE) at.shared |= Right;
                if (std::abs(a.b-b.b) <= STYLE_EDGE) at.shared |= Bottom;
                chain = layout[p].chain;
            }
            at.chain = chain;
            // Rules receive four sides together. Reuse the answer for every
            // side at the same stop, including rules which skip that stop.
            const int bits[] = {Left, Top, Right, Bottom};
            float Sides::*const parts[] = {&Sides::l, &Sides::t, &Sides::r, &Sides::b};
            int keys[4], n = 0;
            Sides answers[4];
            bool taken[4];
            for (int side = 0; side < 4; ++side) {
                auto& here = at.depth[side];
                here = p < 0 ? depth : layout[p].depth[side];
                if (at.shared & bits[side]) continue;
                void* rule = gap.stops ? gap.rule : nullptr;
                int key = here.at(rule), k = 0;
                while (k < n && keys[k] != key) ++k;
                if (k == n) {
                    keys[n++] = key;
                    MarginDepth ask = here;
                    taken[k] = style.room(gap.rule, gap.shape, gap.fixed, chain, STYLE_BOX, ask, gap.stops, answers[k]);
                }
                if (taken[k]) {
                    at.chain.*parts[side] = at.edge.*parts[side] = answers[k].*parts[side];
                    here.take(rule);
                }
            }
        }

        // Children are emitted before the next sibling, in spatial order.
        // Measure from the leaves up. Peers in one row contribute their tallest
        // growth only once. A control owns its hit area and its cursor advance.
        void measure() {
            growth = 0;
            for (int i = (int)layout.size()-1; i >= 0; --i) {
                const Group& g = tree.groups[i];
                auto& at = layout[i];
                Axis axis = tree.direction(g.parent);
                if (axis == Down && (listRows || at.fixed)) axis = Overlay;
                if (axis == Across && at.fixed) axis = Overlay;
                at.flow = axis;
                if (axis == Down)
                    at.advance = ImMax(1.f-g.box.height(), at.edge.t + at.extra + at.edge.b);
                if (axis == Across)
                    at.advance = ImMax(1.f-g.box.width(), at.edge.l + at.edge.r);
                if (g.parent < 0) {
                    if (axis == Down) growth += at.advance;
                    else growth = ImMax(growth, at.extra);
                } else {
                    auto& parent = layout[g.parent];
                    if (axis == Down) parent.extra += at.advance;
                    else parent.extra = ImMax(parent.extra, at.extra);
                }
            }
        }
        template<class Flow>
        void place(Style& style, Sides chain, MarginDepth depth, const Flow& flow) {
            // Keep a block of already shaped text together. Top and bottom insets
            // may use its whitespace, never squeeze the baselines toward each other.
            layout.assign(tree.groups.size(), Placement{});
            for (int i = 0; i < (int)leaves.size(); ++i) {
                int p = tree.owner[i];
                if (p < 0 || leaves[i].kind != Text) continue;
                layout[p].top = ImMin(layout[p].top, leaves[i].box.y);
                layout[p].widest = ImMax(layout[p].widest, leaves[i].box.width());
                layout[p].bottom = ImMax(layout[p].bottom, leaves[i].box.b);
            }
            for (int i = (int)layout.size()-1; i >= 0; --i) {
                int p = tree.groups[i].parent;
                if (p < 0) continue;
                layout[p].top = ImMin(layout[p].top, layout[i].top);
                layout[p].bottom = ImMax(layout[p].bottom, layout[i].bottom);
            }
            listRows = !rows.empty();
            for (int i = 0; i < (int)layout.size(); ++i) {
                const Group& group = tree.groups[i];
                const int p = group.parent;
                auto& at = layout[i];
                MarginDepth inherited = depth;
                Sides around = chain;
                if (p >= 0) at.offset = layout[p].offset;
                else if (list == style.canvas && group.fill >= 0 && !flow.empty()) {
                    int level = marks[group.fill].level;
                    int parent = flow[level].on;
                    inherited = flow[parent].deep;
                    around = style.levels[parent].edge;
                    at.offset = ImVec2(flow[level].cx, flow[level].base);
                }
                resolve(i, style, around, inherited);
                if (list == style.canvas) continue;
                for (const auto& c : style.controls) {
                    if (c.list != list) continue;
                    Rect area = {c.min.x, c.min.y, c.max.x, c.max.y};
                    if (bounds(i).contains(area)) at.fixed = true;
                    // A band of tab labels can span several buttons. It must
                    // stay at their positions even when another band follows.
                    if (!listRows && group.fill < 0 && group.box.x < area.r && group.box.r > area.x &&
                        group.box.y < area.b && group.box.b > area.y) {
                        at.pinned = at.fixed = true;
                        break;
                    }
                }
            }
            measure();
            float root = 0;
            for (int i = 0; i < (int)layout.size(); ++i) {
                const Group& group = tree.groups[i];
                int p = group.parent;
                auto& at = layout[i];
                const auto& edge = at.edge;
                const Rect a = bounds(i);
                Rect parent = p < 0 ? Rect{} : layout[p].box;
                if (at.pinned) {
                    at.box = a;
                    continue;
                }
                at.box = inside(a, p, true);
                float& cursor = p < 0 ? root : layout[p].cursor;
                if (at.flow == Across) {
                    at.box.x = a.x + (p < 0 ? 0 : parent.x-tree.groups[p].box.x) + cursor + edge.l;
                    at.box.r = at.box.x + a.width();
                    if (at.shared & Right) {
                        at.box.r = parent.r;
                        if (a.width() < tree.groups[p].box.width()*0.5f) {
                            // Move the trailing badge intact. The title before it can clip.
                            at.box.x = ImMax(parent.x, parent.r-a.width());
                            layout[p].textRight = at.box.x;
                        } else {
                            at.box.x = ImMin(at.box.x, at.box.r-STYLE_LEAST);
                        }
                    }
                } else {
                    float minimum = ImMax(STYLE_LEAST, ImMin(at.widest, a.height()));
                    inset(at.box.x, at.box.r, edge.l, edge.r, minimum);
                }
                if (listRows) {
                    // The row cursor already advanced, including clipped rows.
                    at.box.y = a.y;
                    at.box.b = a.b;
                } else if (at.flow == Down || at.extra != 0) {
                    at.box.y = a.y + (p < 0 ? 0 : layout[p].dy) + edge.t;
                    if (at.flow == Down) at.box.y += cursor;
                    at.box.b = at.box.y + ImMax(STYLE_LEAST, a.height() + at.extra);
                } else {
                    if (p >= 0 && group.fill < 0) {
                        at.box.y = a.y + layout[p].dy;
                        at.box.b = a.b + layout[p].dy;
                    }
                    float height = at.top <= at.bottom ? ImMax(STYLE_LEAST, at.bottom-at.top) : STYLE_LEAST;
                    inset(at.box.y, at.box.b, edge.t, edge.b, height);
                }
                cursor += at.advance;
                at.advance = cursor;  // total shift for plain leaves after this sibling
                if (at.shared & Left) at.box.x = parent.x;
                if (at.shared & Right) at.box.r = parent.r;
                if (at.shared & Top) at.box.y = parent.y;
                if (at.shared & Bottom) at.box.b = parent.b;
                if (group.fill >= 0 && list != style.canvas) {
                    for (const auto& control : style.controls) {
                        if (control.list != list) continue;
                        Rect area = {control.min.x, control.min.y, control.max.x, control.max.y};
                        if (area == a) {
                            at.box = area;  // the control's own highlight
                            break;
                        }
                        if (a.contains(area)) at.box.include(area);
                    }
                }
                at.dy = at.box.y - a.y;
                if (at.top <= at.bottom)
                    at.dy = ImMax(at.box.y-at.top, ImMin(at.dy, at.box.b-at.bottom));
            }
        }

        // Crop glyph quads with matching UVs. Clipping a whole draw command would
        // also clip siblings sharing its texture and scissor.
        static void crop(float& a, float& b, float& u, float& v, float lo, float hi) {
            if (b <= a) return;
            float ratio = (v-u)/(b-a);
            float x = ImClamp(a, lo, hi), y = ImClamp(b, lo, hi);
            u += (x-a)*ratio; v += (y-b)*ratio;
            a = x; b = y;
        }
        void text(const Mark& mark, Rect from, Rect to, Rect clip) {
            // A label may have a private clip (e.g. truncated title). Move it
            // with its glyphs, within the previous scissor. Never move a shared clip.
            if (mark.command >= 0 && mark.command < list->CmdBuffer.Size) {
                auto& cmd = list->CmdBuffer[mark.command];
                if (cmd.ElemCount && cmd.ElemCount == (unsigned)(mark.end-mark.first)/4*6 &&
                    cmd.IdxOffset < (unsigned)list->IdxBuffer.Size &&
                    cmd.VtxOffset + list->IdxBuffer[cmd.IdxOffset] == (unsigned)mark.first) {
                    ImVec4& c = cmd.ClipRect;
                    const auto& limit = mark.limit;
                    c.x = ImClamp(c.x + to.x-from.x, limit.x, limit.z);
                    c.y = ImClamp(c.y + to.y-from.y, limit.y, limit.w);
                    c.z = ImClamp(c.z + to.x-from.x, c.x, limit.z);
                    c.w = ImClamp(c.w + to.y-from.y, c.y, limit.w);
                }
            }
            ImDrawVert* v = list->VtxBuffer.Data + mark.first;
            for (int i = mark.first; i + 3 < mark.end; i += 4, v += 4) {
                v[0].pos.x += to.x-from.x; v[2].pos.x += to.x-from.x;
                v[0].pos.y += to.y-from.y; v[2].pos.y += to.y-from.y;
                crop(v[0].pos.x, v[2].pos.x, v[0].uv.x, v[2].uv.x, clip.x, clip.r);
                crop(v[0].pos.y, v[2].pos.y, v[0].uv.y, v[2].uv.y, clip.y, clip.b);
                v[1].pos = ImVec2(v[2].pos.x, v[0].pos.y); v[3].pos = ImVec2(v[0].pos.x, v[2].pos.y);
                v[1].uv = ImVec2(v[2].uv.x, v[0].uv.y); v[3].uv = ImVec2(v[0].uv.x, v[2].uv.y);
            }
        }

        // Draw last, through the original window clip, without submitting ImGui
        // items or sending diagnostic geometry back through any style hooks.
        static void frame(ImDrawList* draw, Rect a, ImU32 color) {
            if (a.width() < 2 || a.height() < 2) return;
            draw->PrimReserve(24, 16);
            draw->PrimRect(ImVec2(a.x,a.y), ImVec2(a.r,a.y+1), color);
            draw->PrimRect(ImVec2(a.x,a.b-1), ImVec2(a.r,a.b), color);
            draw->PrimRect(ImVec2(a.x,a.y+1), ImVec2(a.x+1,a.b-1), color);
            draw->PrimRect(ImVec2(a.r-1,a.y+1), ImVec2(a.r,a.b-1), color);
        }

        void outline(Rect before, Rect after, int depth) const {
            // Cyan, amber, pink, green and violet in Melty's packed sRGB format.
            static const ImU32 colors[] = {0xEEFFDC4B, 0xEE4CBDFF, 0xEEB36AFF, 0xEE98EF6F, 0xEEFF9AAD};
            if (!(before == after)) frame(list, before, 0xACFFFFFF);
            frame(list, after, colors[depth % 5]);
        }

        template<class Flow>
        void show(const Style& style, const Flow& flow) const {
            if (!inspect || (tree.groups.empty() && panels.empty())) return;
            list->PushClipRect(clip.Min, clip.Max, false);
            list->PushTextureID(ImGui::GetIO().Fonts->TexID);
            for (int i : panels) {
                const auto& l = style.levels[i];
                Rect a = {l.min.x, l.min.y, l.max.x, l.max.y};
                Rect b = a;
                if (!flow.empty()) {
                    const auto& placed = flow[i];
                    b = {placed.near.x, placed.near.y, placed.far.x, placed.far.y};
                }
                int depth = 0;
                for (int j = l.on; j > 0; j = style.levels[j].on)
                    if (style.levels[j].holds && style.levels[j].kind) ++depth;
                outline(a, b, depth);
            }
            // The switch can change inside a group. Keep the same layout and
            // outline only the chains containing an inspected drawing operation.
            std::vector<unsigned char> visible(tree.groups.size());
            for (int i = 0; i < (int)tree.owner.size(); ++i) {
                if (!marks[i].traced) continue;
                for (int j = tree.owner[i]; j >= 0 && !visible[j]; j = tree.groups[j].parent)
                    visible[j] = 1;
            }
            for (int i = 0; i < (int)tree.groups.size(); ++i) {
                if (!visible[i]) continue;
                const auto& g = tree.groups[i];
                int depth = 0;
                for (int j = g.parent; j >= 0; j = tree.groups[j].parent) ++depth;
                Rect b = bounds(i);
                if (moving) {
                    b = layout[i].box;
                    const ImVec2 offset = layout[i].offset;
                    b.x += offset.x; b.r += offset.x;
                    b.y += offset.y; b.b += offset.y;
                }
                outline(bounds(i), b, depth);
            }
            list->PopTextureID();
            list->PopClipRect();
        }
        void reshape(int first, int end, Rect from, Rect to) {
            // Keep rounded corners on their own side even for a very small inset box.
            auto shift = [](float x, float l, float r, float a, float b) {
                float mid = (a+b)*0.5f;
                return x < (l+r)*0.5f ? ImMin(mid, x+a-l) : ImMax(mid, x+b-r);
            };
            for (int v = first; v < end; ++v) {
                auto& xy = list->VtxBuffer[v].pos;
                xy.x = shift(xy.x, from.x, from.r, to.x, to.r);
                xy.y = shift(xy.y, from.y, from.b, to.y, to.b);
            }
        }

        // Row buttons advance the cursor immediately for hit testing and culling.
        // Undo only that advance for inference. Overlapping rows must not turn
        // horizontally paired icons and cards into independent columns.
        void groupRows() {
            positioned.clear();
            if (leaves.empty() || std::none_of(rows.begin(), rows.end(), [](const Row& r) { return r.extra || r.leading; })) {
                tree.update(leaves);
                return;
            }
            authored = leaves;
            // A panel drawn from the first preview shares its row's lead.
            for (size_t i = 0; i < rows.front().first; ++i) {
                auto& box = authored[i].box;
                if (box.y == rows.front().y) {
                    box.y -= rows.front().leading;
                    box.b -= rows.front().leading;
                }
            }
            float shift = 0;
            for (size_t j = 0; j < rows.size(); ++j) {
                const auto& row = rows[j];
                size_t end = j+1 < rows.size() ? rows[j+1].first : leaves.size();
                for (size_t i = row.first; i < end; ++i) {
                    auto& box = authored[i].box;
                    // Paint of this button starts at the old cursor. A panel
                    // opened after it already includes this button's advance.
                    bool after = (authored[i].id >> 32) != row.id && box.y >= row.b + ImMin(0.f, row.extra) - STYLE_EDGE;
                    float offset = shift + (after ? row.extra : row.leading);
                    box.y -= offset;
                    box.b -= offset;
                }
                shift += row.extra;
            }
            tree.update(authored);

            // Carry the actual spacing through the same tree for painting and
            // the overlay. A pre-painted panel spans the gaps inside it.
            for (const auto& wrap : wraps)
                if (wrap.leaf < leaves.size()) leaves[wrap.leaf].box.b += wrap.growth;
            positioned.assign(tree.groups.size(), Rect{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX});
            for (size_t i = 0; i < leaves.size(); ++i) {
                Rect& box = leaves[i].box;
                int p = tree.owner[i];
                if (p >= 0) positioned[p].include(box);
            }
            for (int i = (int)tree.groups.size()-1; i >= 0; --i) {
                const auto& group = tree.groups[i];
                if (group.fill >= 0) positioned[i] = leaves[group.fill].box;
                if (group.parent >= 0) positioned[group.parent].include(positioned[i]);
            }
        }
        void prepare(Style& style) {
            // A box that holds a layout item and everything on it move in cascade().
            // Keep those vertex ranges out of this pass, including on mixed canvases.
            if (list == style.canvas) {
                size_t n = 0;
                for (size_t i = 0; i < marks.size(); ++i) {
                    const Mark& mark = marks[i];
                    int on = mark.level;
                    if (on > 0 && style.levels[on].holds) {
                        if (mark.traced && leaves[i].kind == Fill && style.levels[on].kind) panels.push_back(on);
                        continue;
                    }
                    if (on > 0 && leaves[i].kind == Fill && !style.levels[on].kind) continue;
                    leaves[n] = leaves[i]; marks[n++] = mark;
                }
                leaves.resize(n);
                marks.resize(n);
            }
            // A stack of fills alone may be an ImGui hit target and its decorations.
            // Leave those to their existing rect rules until the body paints content.
            if (wraps.empty() && std::none_of(leaves.begin(), leaves.end(), [](const Leaf& a) { return a.kind != Fill; }))
                leaves.clear();
            groupRows();
            if (list != style.canvas || !gap.rule || !(style_mask(gap.shape) & (1 << STYLE_kind))) return;
            // A fill with painted contents is a box. A selective rule should
            // never move the same vertices first as a rect and again as a box.
            for (const Group& g : tree.groups) if (g.fill >= 0) {
                int level = marks[g.fill].level;
                auto at = std::lower_bound(style.gaps.begin(), style.gaps.end(), level,
                    [](const Style::Gap& s, int n) { return s.level < n; });
                if (at != style.gaps.end() && at->level == level) {
                    at->rule = nullptr;
                    at->fixed = {};
                }
            }
        }

        template<class Flow>
        void apply(Style& style, Sides chain, MarginDepth depth, const Flow& flow) {
            if (tree.groups.empty()) return;
            place(style, chain, depth, flow);
            for (int i = 0; i < (int)marks.size(); ++i) {
                int p = tree.owner[i];
                const Mark& mark = marks[i];
                if (mark.first == mark.end || mark.end > list->VtxBuffer.Size) continue;
                const int previous = tree.follows[i];
                const float advance = previous < 0 ? 0 : layout[previous].advance;
                if (p < 0 && advance == 0) continue;
                const float dx = tree.direction(p) == Across ? advance : 0;
                const float dy = tree.direction(p) == Down ? advance : 0;
                const Leaf& leaf = leaves[i];
                bool own = p >= 0 && tree.groups[p].fill == i;
                Rect from = leaf.box, to = own ? layout[p].box : inside(from, p, leaf.kind == Fill);
                if (leaf.kind == Graphic) {
                    // Follow the line like its text, or the nearer edge of a
                    // painted box like a status dot. Never deform the mesh.
                    ImVec2 move(to.x-from.x+dx, to.y-from.y+dy);
                    if (p >= 0) {
                        const Rect& parent = bounds(p);
                        if (tree.groups[p].fill < 0) {
                            move.x = layout[p].box.x - parent.x + dx;
                            move.y = layout[p].dy + dy;
                        } else {
                            // A trailing anchor already includes the outer edge's
                            // displacement. Don't push it again from the opposite side.
                            if (parent.r-from.r < from.x-parent.x) move.x = to.x-from.x;
                            if (parent.b-from.b < from.y-parent.y) move.y = to.y-from.y;
                        }
                    }
                    if (move.x != 0 || move.y != 0)
                        for (int v = mark.first; v < mark.end; ++v) {
                            auto& xy = list->VtxBuffer[v].pos;
                            xy.x += move.x;
                            xy.y += move.y;
                        }
                    continue;
                }
                if (listRows && leaf.kind == Fill && mark.level > 0)
                    from.b = style.levels[mark.level].max.y;
                if (leaf.kind == Text) {
                    Rect clip = {-FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX};
                    if (p >= 0) {
                        const auto& group = tree.groups[p];
                        const auto& at = layout[p];
                        if (at.box == bounds(p) && advance == 0) continue;
                        to.y = from.y + at.dy;
                        if (group.fill < 0 || from.width() > 0.6f*group.box.width())
                            to.x = from.x + at.box.x - group.box.x;
                        // Only a painted boundary can clip the last glyph.
                        int outer = p;
                        while (outer >= 0 && tree.groups[outer].fill < 0) outer = tree.groups[outer].parent;
                        if (outer >= 0) clip = layout[outer].box;
                        clip.r = ImMax(clip.x, ImMin(clip.r, at.textRight));
                        clip.x += at.offset.x; clip.r += at.offset.x;
                        clip.y += at.offset.y; clip.b += at.offset.y;
                    }
                    to.x += dx; to.y += dy;
                    text(mark, from, to, clip);
                    continue;
                }
                to.x += dx; to.r += dx;
                to.y += dy; to.b += dy;
                if (p >= 0 && leaf.kind == Image && (to.width() > layout[p].box.width() || to.height() > layout[p].box.height())) {
                    const Rect& room = layout[p].box;
                    float scale = ImMin(room.width()/from.width(), room.height()/from.height());
                    to.x = (room.x + room.r - from.width()*scale)*0.5f;
                    to.y = (room.y + room.b - from.height()*scale)*0.5f;
                    to.r = to.x + from.width()*scale;
                    to.b = to.y + from.height()*scale;
                }
                if (from == to) continue;
                if (leaf.kind == Fill && mark.level > 0) {
                    int first = style.levels[mark.level].look - 1;
                    if (first >= 0) {
                        int parts = (int)style.row_of[first].look->parts.size();
                        for (int n = first; n < first+parts; ++n) {
                            float* rect = style.rows[n].rect;
                            rect[0] += to.x-from.x; rect[1] += to.y-from.y;
                            rect[2] += to.r-from.r; rect[3] += to.b-from.b;
                        }
                    }
                }
                reshape(mark.first, mark.end, from, to);
                if (leaf.kind == Fill)
                    for (auto& d : decorations)
                        if (d.end && d.end <= list->VtxBuffer.Size &&
                            std::abs(d.box.x-from.x) <= STYLE_HUG && std::abs(d.box.r-from.r) <= STYLE_HUG &&
                            std::abs(d.box.y-from.y) <= STYLE_HUG+1 && std::abs(d.box.b-from.b) <= STYLE_HUG+1) {
                            reshape(d.first, d.end, from, to);
                            d.end = 0;
                        }
            }
            // Status dots and rules follow their nearest painted container.
            for (const auto& d : decorations) {
                if (!d.end || d.end > list->VtxBuffer.Size) continue;
                int on = -1;
                for (int j = 0; j < (int)tree.groups.size(); ++j) {
                    const auto& g = tree.groups[j];
                    if (g.fill >= 0 && bounds(j).contains(d.box) &&
                        (on < 0 || bounds(j).area() < bounds(on).area())) on = j;
                }
                if (on >= 0) reshape(d.first, d.end, d.box, inside(d.box, on, true));
            }
        }
    };

    std::vector<Batch> batches;
    size_t used = 0;
    Batch& open(ImDrawList* list, ImGuiWindow* window, const Style& style, bool inspect) {
        const bool moving = style.gap_on && (style.gap || !style.gap_fixed.none());
        if (used > 0) {
            auto& last = batches[used-1];
            if (last.list == list && last.moving == moving &&
                (!moving || (last.gap.rule == style.gap && last.gap.fixed == style.gap_fixed))) {
                last.tracing = inspect;
                if (inspect && !last.inspect) {
                    last.inspect = true;
                    last.clip = window->ClipRect;
                }
                return last;
            }
        }
        if (used == batches.size()) batches.emplace_back();
        auto& batch = batches[used++];
        batch.begin_rows(window);
        if (batch.window != window->ID) batch.tree = Tree();
        batch.list = list;
        batch.window = window->ID;
        batch.child = list != style.canvas ? window : nullptr;
        batch.growth = 0;

        batch.wraps.clear();
        batch.tracing = batch.inspect = inspect;
        batch.moving = moving;
        batch.panels.clear();
        if (inspect) batch.clip = window->ClipRect;
        batch.gap = moving ? Style::Gap{0, style.gap, style.gap_shape, style.gap_fixed, style.gap_stops} : Style::Gap{};
        batch.leaves.clear();
        batch.marks.clear();
        batch.decorations.clear();
        batch.sequence.clear();
        return batch;
    }
    void prepare(Style& style) {
        batches.resize(used);
        for (auto& batch : batches) batch.prepare(style);
    }
    template<class Flow>
    float finish(Style& style, Sides chain, MarginDepth depth, const Flow& flow) {
        float growth = 0;
        for (auto& batch : batches) {
            if (batch.moving) batch.apply(style, chain, depth, flow);
            if (batch.inspect) batch.show(style, flow);
            if (!batch.child) growth += batch.growth;
            else if (batch.moving && batch.rows.empty() && !batch.tree.groups.empty()) {
                auto& extent = batch.child->DC.CursorMaxPos;
                for (const auto& at : batch.layout) {
                    extent.y = ImMax(extent.y, at.box.b + at.edge.b);
                    extent.x = ImMax(extent.x, at.box.r + at.edge.r);
                }
            }
            batch.child = nullptr;
            batch.list = nullptr;
            batch.gap = {};
        }
        used = 0;
        return growth;
    }
};

}} // meltygui::visual
