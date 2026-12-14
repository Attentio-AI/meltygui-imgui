#pragma once
// Painted boxes have a fixed allocation. Resolve them on the original draw-list
// coordinates once the last sibling is known. ImGui flow items keep their own layout.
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
    struct Placement {
        Rect box;
        Sides chain;
        MarginDepth depth;
        float top = FLT_MAX, bottom = -FLT_MAX, dy = 0, widest = 0;
        ImVec2 offset;
    };
    struct Decoration { Rect box; int first, end; };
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
        bool inspect = false, tracing = false, moving = false;
        ImRect clip;
        std::vector<int> panels;

        void add(Rect box, int kind, int first, int level, ImGuiID scope) {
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
            Rect from = tree.groups[p].box, to = layout[p].box;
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
            for (int i = 0; i < (int)layout.size(); ++i) {
                const Group& group = tree.groups[i];
                int p = group.parent;
                auto& at = layout[i];
                at.chain = p < 0 ? chain : layout[p].chain;
                at.depth = p < 0 ? depth : layout[p].depth;
                if (p >= 0) at.offset = layout[p].offset;
                else if (list == style.canvas && group.fill >= 0 && !flow.empty()) {
                    // A flow parent has already moved these vertices. Continue its
                    // list of stops and clip in the coordinate space it produced.
                    int level = marks[group.fill].level;
                    int parent = flow[level].on;
                    at.depth = flow[parent].deep;
                    at.chain = style.levels[parent].edge;
                    at.offset = ImVec2(flow[level].cx, flow[level].base);
                }
                at.box = inside(group.box, p, true);
                if (p >= 0 && group.fill < 0) {
                    at.box.y = group.box.y + layout[p].dy;
                    at.box.b = group.box.b + layout[p].dy;
                }
                Sides edge;
                if (style.room(gap.rule, gap.shape, gap.fixed, at.chain, STYLE_BOX, at.depth, gap.stops, edge)) {
                    at.chain = edge;
                    // A short count needs enough room for its digits. Longer text clips.
                    float minimum = ImMax(STYLE_LEAST, ImMin(at.widest, at.box.height()));
                    inset(at.box.x, at.box.r, edge.l, edge.r, minimum);
                    float height = at.top <= at.bottom ? ImMax(STYLE_LEAST, at.bottom-at.top) : STYLE_LEAST;
                    inset(at.box.y, at.box.b, edge.t, edge.b, height);
                }
                if (group.fill >= 0 && list != style.canvas) {
                    for (const auto& control : style.controls) {
                        if (control.list != list) continue;
                        Rect bounds = {control.min.x, control.min.y, control.max.x, control.max.y};
                        if (bounds == group.box) {
                            at.box = bounds;  // the control's own highlight
                            break;
                        }
                        if (group.box.contains(bounds)) at.box.include(bounds);
                    }
                }
                at.dy = at.box.y - group.box.y;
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
                Rect b = g.box;
                if (moving) {
                    b = layout[i].box;
                    const ImVec2 offset = layout[i].offset;
                    b.x += offset.x; b.r += offset.x;
                    b.y += offset.y; b.b += offset.y;
                }
                outline(g.box, b, depth);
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
            if (std::none_of(leaves.begin(), leaves.end(), [](const Leaf& a) { return a.kind != Fill; }))
                leaves.clear();
            tree.update(leaves);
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
                if (p < 0) continue;
                const Mark& mark = marks[i];
                if (mark.first == mark.end || mark.end > list->VtxBuffer.Size) continue;
                const Leaf& leaf = leaves[i];
                bool own = tree.groups[p].fill == i;
                Rect from = leaf.box, to = own ? layout[p].box : inside(from, p, leaf.kind == Fill);
                if (leaf.kind == Text) {
                    Rect clip = layout[p].box;
                    const Rect original = tree.groups[p].box;
                    to.y = from.y + layout[p].dy;
                    if (tree.groups[p].fill < 0 || from.width() > 0.6f*original.width())
                        to.x = from.x + clip.x - original.x;
                    // An inferred line has no painted boundary that could hide its last glyph.
                    int outer = p;
                    while (outer >= 0 && tree.groups[outer].fill < 0) outer = tree.groups[outer].parent;
                    clip = outer >= 0 ? layout[outer].box : Rect{-FLT_MAX,-FLT_MAX,FLT_MAX,FLT_MAX};
                    clip.x += layout[p].offset.x; clip.r += layout[p].offset.x;
                    clip.y += layout[p].offset.y; clip.b += layout[p].offset.y;
                    if (!(layout[p].box == original)) text(mark, from, to, clip);
                    continue;
                }
                if (leaf.kind == Image && (to.width() > layout[p].box.width() || to.height() > layout[p].box.height())) {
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
                    if (g.fill >= 0 && g.box.contains(d.box) &&
                        (on < 0 || g.box.area() < tree.groups[on].box.area())) on = j;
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
        if (batch.window != window->ID) batch.tree = Tree();
        batch.list = list;
        batch.window = window->ID;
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
    void finish(Style& style, Sides chain, MarginDepth depth, const Flow& flow) {
        for (auto& batch : batches) {
            if (batch.moving) batch.apply(style, chain, depth, flow);
            if (batch.inspect) batch.show(style, flow);
            batch.list = nullptr;
            batch.gap = {};
        }
        used = 0;
    }
};

}} // meltygui::visual
