#pragma once
// Geometry only. A capture and the offline runner both pass the current leaves to Tree::update.
// Indices into leaves never escape one snapshot. Only the ID joins successive snapshots.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace meltygui { namespace visual {

enum Kind { Text, Image, Fill, Line, Graphic };
struct Rect {
    float x, y, r, b;
    float width() const { return r - x; }
    float height() const { return b - y; }
    float area() const { return width() * height(); }
    float start(bool vertical) const { return vertical ? y : x; }
    float end(bool vertical) const { return vertical ? b : r; }
    void include(Rect a) {
        x = std::min(x, a.x); y = std::min(y, a.y);
        r = std::max(r, a.r); b = std::max(b, a.b);
    }
    bool contains(Rect a) const {
        return x <= a.x + 1 && y <= a.y + 1 && r >= a.r - 1 && b >= a.b - 1;
    }
    bool operator==(Rect a) const { return x == a.x && y == a.y && r == a.r && b == a.b; }
};
struct Leaf {
    uint64_t id;
    int kind;
    Rect box;
    void set(uint64_t key, int type, float x, float y, float r, float b) {
        id = key; kind = type; box = {x,y,r,b};
    }
    bool operator==(const Leaf& a) const { return id == a.id && kind == a.kind && box == a.box; }
};
enum Axis { Overlay, Across, Down };
struct Group {
    Rect box;
    int parent, fill;
    Axis axis = Overlay;   // how the next level is arranged
};

struct Tree {
    std::vector<Leaf> leaves;
    std::vector<int> owner;
    std::vector<int> follows;     // preceding group of an ungrouped leaf in a sequence
    std::vector<Group> groups;    // parent before child, -1 is the canvas
    Axis axis = Overlay;
    Axis direction(int p) const { return p < 0 ? axis : groups[p].axis; }

    void update(const std::vector<Leaf>& next);
    std::vector<std::vector<int>> members() const {
        std::vector<std::vector<int>> result(groups.size());
        for (int i = 0; i < (int)owner.size(); ++i)
            for (int p = owner[i]; p >= 0; p = groups[p].parent)
                result[p].push_back(i);
        return result;
    }
};

struct Partition {
    using Run = std::vector<int>;
    struct Band { Rect box; Run items; };
    using Bands = std::vector<Band>;
    const std::vector<Leaf>& items;
    const Tree& previous;
    Tree& tree;
    std::vector<Run> inside;
    std::unordered_map<uint64_t, int> old;

    Rect bounds(const Run& part) const {
        Rect box = items[part.front()].box;
        for (int i : part) box.include(items[i].box);
        return box;
    }

    // Project on both axes. A tall icon joins its two labels into a single row.
    Bands bands(Run part, bool vertical) const {
        std::sort(part.begin(), part.end(), [&](int i, int j) {
            const Rect a = items[i].box, b = items[j].box;
            if (a.start(vertical) != b.start(vertical)) return a.start(vertical) < b.start(vertical);
            if (a.start(!vertical) != b.start(!vertical)) return a.start(!vertical) < b.start(!vertical);
            return items[i].id < items[j].id;
        });
        Bands out;
        for (int i : part) {
            Rect box = items[i].box;
            if (out.empty() || box.start(vertical) >= out.back().box.end(vertical) - 0.5f)
                out.push_back({box, {i}});
            else {
                out.back().box.include(box);
                out.back().items.push_back(i);
            }
        }
        return out;
    }

    // Keep a near-threshold gap on its previous side while its neighbours move together.
    // A change of spacing larger than a fraction of a line releases that preference.
    float memory(int i, int j, bool vertical, float unit) const {
        auto a = old.find(items[i].id), b = old.find(items[j].id);
        if (a == old.end() || b == old.end()) return 0;
        int u = a->second, v = b->second;
        const Leaf& p = previous.leaves[u];
        const Leaf& q = previous.leaves[v];
        if (p.kind != items[i].kind || q.kind != items[j].kind) return 0;
        float gap = items[j].box.start(vertical) - items[i].box.end(vertical);
        float prior = q.box.start(vertical) - p.box.end(vertical);
        if (std::abs(gap - prior) > unit * 0.2f) return 0;
        return previous.owner[u] == previous.owner[v] ? 0.12f : -0.12f;
    }

    // Break a run at a wider gutter, using nearby gaps rather than the pitch of the page.
    // Equal gaps make one rhythm even when its last line is short.
    Bands sections(const Bands& lane, bool vertical) const {
        Bands result;
        auto gap = [&](int i) { return lane[i].box.start(vertical) - lane[i-1].box.end(vertical); };
        int n = (int)lane.size();
        for (int i = 0; i < n; ++i) {
            const Band& band = lane[i];
            bool split = i == 0;
            if (i) {
                const Band& before = lane[i-1];
                float unit = std::max(1.f, std::min(band.box.height(), before.box.height()));
                float local = i > 1 ? gap(i-1) : gap(i+1);
                if (i+1 < n) local = std::min(local, gap(i+1));
                float limit = std::max(unit * 0.65f, local + unit * 0.42f);
                limit += unit * memory(before.items.front(), band.items.front(), vertical, unit);
                split = gap(i) > limit;
            }
            if (split) result.push_back({band.box, {}});
            result.back().box.include(band.box);
            auto& group = result.back().items;
            group.insert(group.end(), band.items.begin(), band.items.end());
        }
        return result;
    }

    int group(Rect box, int parent, int fill = -1) {
        tree.groups.push_back({box, parent, fill});
        return (int)tree.groups.size() - 1;
    }

    // Indented lists return to an earlier left edge after a run of deeper siblings.
    bool indented(const Bands& rows, int parent, int depth) {
        float left = rows.front().box.x;
        bool returned = false, stepped = false;
        for (const auto& row : rows) {
            if (row.items.size() != 1 || items[row.items.front()].kind != Text || row.box.x < left-1)
                return false;
            if (row.box.x > left+1) stepped = true;
            else if (stepped) returned = true;
        }
        if (!returned) return false;
        for (size_t i = 0; i < rows.size();) {
            size_t j = i+1;
            while (j < rows.size() && rows[j].box.x > left+1) ++j;
            int first = rows[i].items.front();
            if (j == i+1) place(first, parent, depth);
            else {
                Run nested;
                for (size_t k = i+1; k < j; ++k) nested.push_back(rows[k].items.front());
                Rect box = bounds(nested);
                box.include(items[first].box);
                int branch = group(box, parent);
                place(first, branch, depth);
                divide(nested, branch, depth+1);
            }
            i = j;
        }
        return true;
    }

    void place(int i, int parent, int depth) {
        if (!inside[i].empty()) {
            parent = group(items[i].box, parent, i);
            divide(inside[i], parent, depth+1);
        }
        tree.owner[i] = parent;
    }

    void divide(const Run& part, int parent, int depth) {
        if (part.empty()) return;
        if (depth >= 64) {
            Run pending = part;
            while (!pending.empty()) {
                int i = pending.back();
                pending.pop_back();
                tree.owner[i] = parent;
                pending.insert(pending.end(), inside[i].begin(), inside[i].end());
            }
            return;
        }
        if (part.size() == 1) { place(part[0], parent, depth); return; }
        Bands rows = bands(part, true), columns = bands(part, false);
        // Shared baselines favour a row. Independent columns have a persistent gutter
        // and different starts or rhythms, even if a few of their lines happen to align.
        bool vertical = rows.size() > 1;
        if (vertical && columns.size() > 1) {
            int paired = 0;
            for (const auto& row : rows) {
                int aligned = 0;
                for (int i : row.items) {
                    auto a = items[i].box;
                    if (a.y - row.box.y <= a.height()*0.4f) ++aligned;
                }
                if (aligned > 1) ++paired;
            }
            vertical = paired * 2 >= (int)rows.size();
            // An icon and a taller stack of labels beside it form one asymmetric row.
            if (columns.size() == 2 && columns[0].items.size() == 1 &&
                items[columns[0].items.front()].kind == Image) vertical = false;
            // Wrapping equal cards onto another line doesn't make that line a parent.
            Rect first = items[part[0]].box;
            if (std::all_of(part.begin(), part.end(), [&](int i) {
                return items[i].kind == Fill && !inside[i].empty() &&
                    std::abs(items[i].box.width()-first.width()) < 1 &&
                    std::abs(items[i].box.height()-first.height()) < 1;
            })) {
                for (int i : part) place(i, parent, depth);
                return;
            }
        }
        const auto& lane = vertical ? rows : columns;
        if (lane.size() <= 1) {
            for (int i : part) place(i, parent, depth);
            return;
        }
        Bands breaks;
        if (lane.size() >= 3) breaks = sections(lane, vertical);
        if (vertical && breaks.size() <= 1 && lane.size() >= 3 && indented(lane, parent, depth)) return;
        // Consecutive paragraphs sharing a new indent make a section.
        if (vertical && breaks.size() >= 3) {
            Bands sections;
            const float left = bounds(part).x;
            for (const auto& b : breaks) {
                if (sections.empty() || b.box.x <= left+1 || std::abs(sections.back().box.x-b.box.x) > 1 ||
                    b.items.size() < 2 || sections.back().items.size() < 2)
                    sections.push_back({b.box, {}});
                sections.back().box.include(b.box);
                auto& run = sections.back().items;
                run.insert(run.end(), b.items.begin(), b.items.end());
            }
            if (sections.size() > 1 && sections.size() < breaks.size()) breaks.swap(sections);
        }
        const auto& runs = breaks.size() > 1 ? breaks : lane;
        bool paragraph = vertical && std::all_of(part.begin(), part.end(), [&](int i) { return items[i].kind == Text; });
        bool row = !vertical && columns.size() == 2 && columns.front().items.size() == 1 &&
                   items[columns.front().items.front()].kind != Text;
        if (parent == -1 && breaks.size() <= 1 && (paragraph || row))
            parent = group(bounds(part), parent);
        (parent < 0 ? tree.axis : tree.groups[parent].axis) = vertical ? Down : Across;
        int previousGroup = -1;
        for (const auto& run : runs) {
            int first = (int)tree.groups.size();
            int on = run.items.size() > 1 ? group(run.box, parent) : parent;
            divide(run.items, on, depth+1);
            if ((int)tree.groups.size() > first) previousGroup = first;
            else if (run.items.size() == 1) tree.follows[run.items.front()] = previousGroup;
        }
    }

    void build() {
        inside.resize(items.size());
        tree.owner.assign(items.size(), -1);
        tree.follows.assign(items.size(), -1);
        for (int i = 0; i < (int)previous.leaves.size(); ++i) old.emplace(previous.leaves[i].id, i);
        Run roots, fills;
        for (int i = 0; i < (int)items.size(); ++i)
            if (items[i].kind == Fill) fills.push_back(i);
        // Resolve containment before looking for whitespace. A strictly larger area
        // keeps coincident fills and overlaid highlights from producing cycles.
        for (int i = 0; i < (int)items.size(); ++i) {
            int parent = -1;
            Rect a = items[i].box;
            for (int j : fills) {
                Rect b = items[j].box;
                if (b.area() <= a.area() || !b.contains(a)) continue;
                if (parent < 0 || b.area() < items[parent].box.area()) parent = j;
            }
            (parent < 0 ? roots : inside[parent]).push_back(i);
        }
        divide(roots, -1, 0);
    }
};

inline void Tree::update(const std::vector<Leaf>& next) {
    if (next == leaves) return;
    Tree before;
    before.leaves.swap(leaves);
    before.owner.swap(owner);
    groups.clear();
    axis = Overlay;
    Partition{next, before, *this, {}, {}}.build();
    leaves = next;
}

}} // meltygui::visual
