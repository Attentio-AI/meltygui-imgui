#pragma once
#include <Python.h>
#include <stdexcept>
#include "visual_paint.h"

namespace meltygui {

// Raw clips own consecutive ranges of vertices, effects and pointer targets.
struct ClipLayout {
    struct Region {
        ImVec4 rect;
        int parent, depth;
        ImVec2 offset;
        ImVec4 placed;
        bool inspect;
    };
    struct Mark { int vertex, command, effect; size_t hit; };
    struct Run { int region; Mark begin, end; };
    struct Target { ImVec2 pos, offset; float right, bottom; };
    std::vector<Region> regions;
    std::vector<Run> runs;
    std::vector<Target> targets;
    Mark begin = {};
    int current = -1;
    bool inspect = false;
    Sides work = {};
    PyObject* project = nullptr;  // held by DrawCapture._asked

    void reset() {
        regions.clear();
        runs.clear();
        targets.clear();
        current = -1;
        project = nullptr;
        work = {};
    }

    // Split on push and pop. Each vertex and hit belongs to one innermost
    // region, regardless of the number of enclosing clips.
    void split(ImDrawList& draw, const Style& style, size_t hits) {
        Mark end{draw.VtxBuffer.Size, draw.CmdBuffer.Size, (int)style.rows.size(), hits};
        if (current >= 0 && (begin.vertex < end.vertex || begin.hit < end.hit))
            runs.push_back({current, begin, end});
        begin = end;
        --begin.command;
    }

    void push(ImDrawList& draw, const Style& style, size_t hits) {
        const auto& stack = draw._ClipRectStack;
        const auto a = stack.back();
        const auto b = current < 0 ? stack[stack.Size-2] : regions[current].rect;
        PyObject* result = PyObject_CallFunction(project, "ii(ffff)(ffff)",
            (int)regions.size(), current, a.x, a.y, a.z, a.w, b.x, b.y, b.z, b.w);
        if (!result) throw std::runtime_error("Clip projection failed");
        ImVec4 rect;
        const int ok = PyArg_ParseTuple(result, "ffff", &rect.x, &rect.y, &rect.z, &rect.w);
        Py_DECREF(result);
        if (!ok) throw std::runtime_error("Expected four clip coordinates");
        split(draw, style, hits);
        // Cropping limits visibility. Children inherit the full translation.
        const ImVec4 outer = current < 0 ? b : regions[current].placed;
        const float x = ImMax(outer.x, rect.x), y = ImMax(outer.y, rect.y);
        const ImVec4 placed(x, y, ImMax(x, ImMin(outer.z, rect.z)), ImMax(y, ImMin(outer.w, rect.w)));
        regions.push_back({a, current, stack.Size, ImVec2(rect.x - a.x, rect.y - a.y), placed, inspect});
        current = (int)regions.size() - 1;
    }

    void pop(ImDrawList& draw, const Style& style, const std::vector<ItemHit>& hits) {
        auto& r = regions[current];
        if (r.depth != draw._ClipRectStack.Size) return;
        split(draw, style, hits.size());
        current = r.parent;
        // PopClipRect may reuse the last command when both clips coincide.
        if (current >= 0 && draw.CmdBuffer.back().ElemCount) ++begin.command;
    }

    void target(ImVec2 pos, const Region& r) {
        targets.push_back({pos, r.offset, r.placed.z, r.placed.w});
    }

    bool remap(float& x, float& y, float& width, float& height) const {
        for (const auto& t : targets) {
            if (t.pos.x != x || t.pos.y != y) continue;
            x += t.offset.x;
            y += t.offset.y;
            width = ImClamp(width, 0.f, ImMax(0.f, t.right - x));
            height = ImClamp(height, 0.f, ImMax(0.f, t.bottom - y));
            return true;
        }
        return false;
    }

    void apply(ImDrawList& draw, Style& style, const std::vector<ItemHit>& hits) {
        for (const auto& run : runs) {
            const auto& r = regions[run.region];
            const auto d = r.offset;
            if (d.x == 0 && d.y == 0 && r.placed.x == r.rect.x && r.placed.y == r.rect.y &&
                r.placed.z == r.rect.z && r.placed.w == r.rect.w) continue;
            const auto& a = run.begin;
            const auto& b = run.end;
            for (size_t i = a.hit; i < b.hit; ++i)
                target(hits[i].start, r);
            for (int i = a.vertex; i < b.vertex; ++i) {
                auto& p = draw.VtxBuffer[i].pos;
                p.x += d.x;
                p.y += d.y;
            }
            for (int i = a.effect; i < b.effect && i < (int)style.rows.size(); ++i) {
                auto& box = style.rows[i].rect;
                box[0] += d.x; box[1] += d.y; box[2] += d.x; box[3] += d.y;
            }
            for (int i = a.command; i < b.command && i < draw.CmdBuffer.Size; ++i) {
                auto& cmd = draw.CmdBuffer[i];
                if (!cmd.ElemCount || cmd.IdxOffset >= (unsigned)draw.IdxBuffer.Size) continue;
                const int first = cmd.VtxOffset + draw.IdxBuffer[cmd.IdxOffset];
                if (first < a.vertex || first >= b.vertex) continue;
                auto& clip = cmd.ClipRect;
                clip.x = ImMax(clip.x + d.x, r.placed.x);
                clip.y = ImMax(clip.y + d.y, r.placed.y);
                const float right = clip.z == r.rect.z ? r.placed.z : clip.z + d.x;
                const float bottom = clip.w == r.rect.w ? r.placed.w : clip.w + d.y;
                clip.z = ImMax(clip.x, ImMin(right, r.placed.z));
                clip.w = ImMax(clip.y, ImMin(bottom, r.placed.w));
            }
        }
        for (const auto& r : regions) {
            if (!r.inspect) continue;
            visual::Rect a{r.rect.x, r.rect.y, r.rect.z, r.rect.w};
            visual::Paint::Batch::frame(&draw, a, 0xACFFFFFF);
            const auto& clip = r.placed;
            visual::Paint::Batch::frame(&draw, {clip.x, clip.y, clip.z, clip.w}, 0xEEFFDC4B);
        }
    }
};

} // namespace meltygui
