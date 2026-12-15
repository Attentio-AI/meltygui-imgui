#pragma once
// A tape belongs to one submission. Only integer node IDs travel with layout.
// 0 is a constant, 1 an unknown. Replay uses displacements from the submitted
// values, so constant offsets (padding, origins, spacing) need no nodes.
#include "imgui_internal.h"
#include "relative_style.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace meltygui { namespace layout {

enum Input { Dummy, Button, Invisible, Child, Same, Local, LocalX, LocalY, Screen, PaintMin, Fill, Outline, Image, Text, Clip };
enum Output { Cursor, Position, Available, Region, WindowPos, WindowSize, ItemMin, ItemMax, ItemSize, Measure };
struct Pair { int x = 0, y = 0; };
struct Node {
    enum Op { Linear, Seed, Maximum, Product, Ratio, Check, Lost, Snap, Narrow } op;
    int a, b;
    double x, y;  // coefficients for Linear, original operands otherwise
};
struct Sample {
    const char* kind;
    unsigned window, scope;
    unsigned long long leaf = 0;
    int count, guard;
    float value[4];
    int node[4];
};
struct State {
    Pair origin, size, cursor, previous, maximum, start, end, extent;
    int indent = 0, line = 0, previous_line = 0;
    int first_room = -1;
};
struct Tape;
inline Tape*& active() {
    static thread_local Tape* tape = nullptr;
    return tape;
}

struct Tape {
    void* owner = nullptr;
    ImGuiContext* context = nullptr;
    int frame = 0;
    std::vector<Node> nodes;
    std::vector<Sample> samples;
    std::vector<double> shift, slope;
    std::unordered_map<ImGuiWindow*, State> windows;
    std::vector<State> groups, captures;
    int guard = 0;
    Pair supplied, paint;
    ImVec2 corner;
    const char* pending = nullptr;
    int label = -1;
    int unsupported = -1;

    void begin(void* who) {
        if (active() || !nodes.empty()) throw std::runtime_error("Use one fresh layout recorder per submission");
        if (!GImGui || !GImGui->WithinFrameScope || !GImGui->CurrentWindow)
            throw std::runtime_error("Record inside an ImGui frame");
        nodes.resize(2);
        context = GImGui;
        frame = context->FrameCount;
        owner = who;
        active() = this;
    }
    bool valid() const {
        return context == GImGui && context && context->FrameCount == frame && context->WithinFrameScope;
    }
    void check(int n) const {
        if (active() != this || !valid()) throw std::runtime_error("Expired layout measurement");
        if (n < 0 || size_t(n) >= nodes.size()) throw std::out_of_range("Invalid layout node");
    }
    void end() {
        if (active() != this) throw std::runtime_error("Layout recorder is not active on this thread");
        active() = nullptr;
        owner = nullptr;
        windows.clear();
        if (!valid()) throw std::runtime_error("Layout recording crossed a frame or context boundary");
    }
    int add_node(Node n) {
        nodes.push_back(n);
        return int(nodes.size()) - 1;
    }
    int seed() { return add_node({Node::Seed, 0, 0, 0, 0}); }
    void viewport(int x, int y) {
        check(x);
        check(y);
        windows[context->CurrentWindow].size = {x, y};
    }
    int linear(int a, int b, double da=1, double db=1) {
        if (a == b && a != 1) { da += db; b = 0; }
        if (!a || !da) {
            if (!b || !db) return 0;
            return db == 1 ? b : add_node({Node::Linear, b, 0, db, 0});
        }
        if (!b || !db) return da == 1 ? a : add_node({Node::Linear, a, 0, da, 0});
        return add_node({Node::Linear, a, b, da, db});
    }
    int maximum(double a, double b, int x, int y) {
        return x == y ? x : add_node({Node::Maximum, x, y, a, b});
    }
    // Match ImGui's float boundaries before comparing candidates. A few ulps
    // left over from a fractional recording would otherwise break an exact tie.
    int narrow(int n, double x) {
        return n > 1 ? add_node({Node::Narrow, n, 0, x, 0}) : n;
    }
    int arithmetic(int a, int b, double x, double y, bool divide) {
        return add_node({divide ? Node::Ratio : Node::Product, a, b, x, y});
    }
    // An ordinary Python branch may change which operations exist. Everything
    // after a crossed comparison must wait for a fresh recording.
    void condition(int a, int b, double x, double y) {
        if (a != b) guard = linear(guard, add_node({Node::Check, a, b, x, y}));
    }
    int lost(int n) { return n ? add_node({Node::Lost, n, 0, 0, 0}) : 0; }
    void lose(int n) { guard = linear(guard, lost(n)); }
    void gap() {
        if (unsupported < 0) unsupported = int(samples.size());
        guard = 1;
    }
    void reset() {
        if (nodes.empty()) throw std::runtime_error("Layout recorder has not started");
        shift.assign(nodes.size(), 0);
        slope.assign(nodes.size(), 0);
        shift[1] = slope[1] = NAN;
    }
    void input(int n, double amount, bool derivative) {
        if (nodes.at(n).op != Node::Seed) throw std::invalid_argument("Invalid layout seed");
        if (!std::isfinite(amount)) throw std::invalid_argument("Non-finite layout seed");
        (derivative ? slope : shift)[n] = amount;
    }

    // Backward slice once per sweep. Both alternatives of each maximum matter.
    std::vector<int> dependencies(const std::vector<int>& targets) const {
        std::vector<char> used(nodes.size());
        for (int i : targets) used.at(i) = 1;
        std::vector<int> order;
        for (int i = int(nodes.size())-1; i >= 2; --i) if (used[i]) {
            used[nodes[i].a] = used[nodes[i].b] = 1;
            order.push_back(i);
        }
        std::reverse(order.begin(), order.end());
        return order;
    }
    void forward(const std::vector<int>* order = nullptr) {
        size_t count = order ? order->size() : nodes.size();
        for (size_t j = order ? 0 : 2; j < count; ++j) {
            size_t i = order ? (*order)[j] : j;
            const Node& n = nodes[i];
            if (n.op == Node::Seed) continue;
            double u = shift[n.a], v = shift[n.b], a = slope[n.a], b = slope[n.b];
            double x = n.x + u, y = n.y + v;
            double& d = shift[i];
            double& g = slope[i];
            if (!std::isfinite(u) || !std::isfinite(v)) { d = g = NAN; continue; }
            switch (n.op) {
                case Node::Linear:
                    d = u*n.x + v*n.y;
                    g = a*n.x + b*n.y;
                    break;
                case Node::Maximum:
                    d = ImMax(x,y) - ImMax(n.x,n.y);
                    g = x > y ? a : x < y ? b :
                        (std::isnan(a) || std::isnan(b)) ? NAN : ImMax(a,b);
                    break;
                case Node::Product:
                    d = u*n.y + x*v;
                    g = a*y + x*b;
                    break;
                case Node::Ratio:
                    if (!y) { d = g = NAN; break; }
                    d = (u - v*(n.x/n.y)) / y;
                    g = (a - b*(x/y)) / y;
                    break;
                case Node::Check:
                    d = ((x < y) == (n.x < n.y) && (x > y) == (n.x > n.y)) ? 0 : NAN;
                    g = x == y && a != b ? NAN : d;
                    break;
                case Node::Lost:
                    d = u == 0 ? 0 : NAN;
                    g = a == 0 ? d : NAN;
                    break;
                case Node::Narrow:
                    d = double(float(x)) - double(float(n.x));
                    g = a;
                    break;
                case Node::Snap:
                    d = std::trunc(x) - std::trunc(n.x);
                    g = a;  // ImGui child sizes use whole-pixel steps
                    break;
                case Node::Seed: break;
            }
            if (!std::isfinite(d)) d = g = NAN;
            if (!std::isfinite(g)) g = NAN;
        }
    }
    Pair sum(Pair a, Pair b) { return {linear(a.x,b.x), linear(a.y,b.y)}; }
    Pair difference(Pair a, Pair b) { return {linear(a.x,b.x,1,-1), linear(a.y,b.y,1,-1)}; }
    Pair available(State& s) { return difference(sum(s.origin,s.size), s.cursor); }

    Sample& record(const char* name, ImVec2 a, Pair p, int count=2, ImVec2 b={}, Pair q={}) {
        ImGuiWindow* w = context->CurrentWindow;
        const auto& margin = style_margin();
        if ((margin.window == w && margin.sides && !margin.sides->none()) ||
            (margin.child && (margin.pull.x || margin.pull.y)) || w->DC.CurrentColumns || context->CurrentTable)
            gap();
        samples.push_back({name, w->ID, w->IDStack.back(), 0, count, guard,
                           {a.x,a.y,b.x,b.y}, {p.x,p.y,q.x,q.y}});
        return samples.back();
    }
    Pair read(Output op, ImVec2 value, int wrap=0) {
        State& s = windows[context->CurrentWindow];
        static const char* names[] = {"cursor","local","available","region","window","size","min","max","extent","measure"};
        Pair p;
        switch (op) {
            case Cursor: p = s.cursor; break;
            case Position: p = difference(s.cursor, s.origin); break;
            case Available: p = available(s); break;
            case Region: case WindowSize: p = s.size; break;
            case WindowPos: p = s.origin; break;
            case ItemMin: p = s.start; break;
            case ItemMax: p = s.end; break;
            case ItemSize: p = s.extent; break;
            case Measure: p.x = p.y = lost(wrap); break;
        }
        if ((op == Available || op == Region) && s.first_room < 0)
            s.first_room = int(samples.size());
        record(names[op], value, p);
        return p;
    }
    void set(Input op, ImVec2 v, int x, int y) {
        ImGuiWindow* w = context->CurrentWindow;
        State& s = windows[w];
        Pair p{x,y};
        if (op == Clip) return;
        if (op == PaintMin) { paint = p; corner = v; return; }
        if (op == Fill || op == Outline || op == Image) {
            record(op == Fill ? "fill" : op == Image ? "image" : "outline", corner, paint, 4, v, p);
            return;
        }
        if (op == Text) { paint = p; return; }
        if (op == Screen || op == Local || op == LocalX || op == LocalY) {
            if (op != Screen) p = sum(s.origin, p);
            if (op != LocalY) {
                float at = op == Screen ? v.x : w->Pos.x - w->Scroll.x + v.x;
                s.maximum.x = maximum(at, w->DC.CursorMaxPos.x, p.x, s.maximum.x);
                s.cursor.x = p.x;
            }
            if (op != LocalX) {
                float at = op == Screen ? v.y : w->Pos.y - w->Scroll.y + v.y;
                s.maximum.y = maximum(at, w->DC.CursorMaxPos.y, p.y, s.maximum.y);
                s.cursor.y = p.y;
            }
            return;
        }
        if (w->SkipItems && op != Child) return;
        supplied = p;
        pending = op == Button ? "button" : op == Invisible ? "invisible" : op == Dummy ? "dummy" : nullptr;
        if (op == Button || op == Invisible || op == Child) {
            const bool child = op == Child;
            const ImVec2 size = child ? ImFloor(v) : v;
            if (child) {
                if (x) supplied.x = x = add_node({Node::Snap, x, 0, v.x, 0});
                if (y) supplied.y = y = add_node({Node::Snap, y, 0, v.y, 0});
            }
            // Zero and negative arguments select different ImGui sizing modes.
            condition(x, 0, size.x, 0);
            condition(y, 0, size.y, 0);
            if (size.x <= 0 || size.y <= 0) {
                ImVec2 room = ImGui::GetContentRegionAvail();
                Pair delta = available(s);
                if (size.x < 0 || (child && !size.x))
                    supplied.x = maximum(4, room.x+size.x, 0, linear(delta.x,x));
                else if (!size.x) supplied.x = lost(x);
                if (size.y < 0 || (child && !size.y))
                    supplied.y = maximum(4, room.y+size.y, 0, linear(delta.y,y));
                else if (!size.y) supplied.y = lost(y);
            }
        }
    }
    // Called at ItemSize before the real cursor moves. Follow the same active
    // line-height branch, including a directional maximum at an exact tie.
    void item(ImGuiWindow* w, ImVec2 size, float offset) {
        State& s = windows[w];
        Pair extent = pending ? supplied : Pair{1,1};
        s.start = s.cursor;
        s.extent = extent;
        ImVec2 at = w->DC.CursorPos;
        ImVec2 end(at.x+size.x, at.y+size.y);
        Pair far = {narrow(linear(s.cursor.x, extent.x), double(at.x) + size.x),
                    narrow(linear(s.cursor.y, extent.y), double(at.y) + size.y)};
        s.end = far;
        record(pending ? pending : "item", at, s.cursor, 4, end, far);
        label = int(samples.size()) - 1;
        pending = nullptr;
        supplied = {};
        float height = size.y + offset;
        int itemHeight = offset ? narrow(extent.y, double(size.y) + offset) : extent.y;
        int line = maximum(w->DC.CurrLineSize.y, height, s.line, itemHeight);
        double y = double(at.y) + ImMax(w->DC.CurrLineSize.y, height);
        int bottom = line == extent.y ? far.y : narrow(linear(s.cursor.y, line), y);
        s.maximum.x = maximum(w->DC.CursorMaxPos.x, end.x, s.maximum.x, far.x);
        s.maximum.y = maximum(w->DC.CursorMaxPos.y, float(y), s.maximum.y, bottom);
        s.previous = {far.x, s.cursor.y};
        float spacing = context->Style.ItemSpacing.y;
        int next = spacing ? narrow(bottom, double(float(y)) + spacing) : bottom;
        s.cursor = {linear(s.origin.x, s.indent), next};
        s.previous_line = line;
        s.line = 0;
    }
    void identify(unsigned id) {
        if (label >= 0 && id) samples[label].scope = id;
        label = -1;
    }
    void same(ImGuiWindow* w, float position, float spacing) {
        State& s = windows[w];
        condition(supplied.x, 0, position, 0);
        condition(supplied.y, 0, spacing, 0);
        int base = position ? linear(linear(s.origin.x, s.indent), supplied.x) : s.previous.x;
        s.cursor = {linear(base, spacing < 0 ? 0 : supplied.y), s.previous.y};
        s.line = s.previous_line;
        supplied = {};
    }
    void child(ImGuiWindow* parent, ImGuiWindow* w) {
        State& p = windows[parent];
        State& c = windows[w];
        c = {};
        c.origin = c.cursor = c.maximum = p.cursor;
        c.size = supplied;
        supplied = {};
        if (w->BeginCount != 1 || w->Pos.x != parent->DC.CursorPos.x || w->Pos.y != parent->DC.CursorPos.y)
            gap();
    }
    // A scrollbar depends on the completed child, but on the next frame
    // it changes available space even at the first read inside the child.
    void scrollbar(ImGuiWindow* w, const State& s, int axis, int far, int origin, int span) {
        if (w->ContentSizeExplicit[axis]) return;
        int content = linear(far, origin, 1, -1);
        if (content == span) return;
        float used = w->DC.CursorMaxPos[axis] - w->DC.CursorStartPos[axis];
        if (content > 1) content = add_node({Node::Snap, content, 0, used, 0});
        float need = std::trunc(used) + 2 * w->WindowPadding[axis];
        float room = w->InnerRect.GetSize()[axis];
        int limit = maximum(need, room, content, span);
        int check = add_node({Node::Check, limit, span, ImMax(need, room), room});
        for (size_t i = s.first_room; i < samples.size(); ++i)
            samples[i].guard = linear(samples[i].guard, check);
    }
    void finish_child(ImGuiWindow* w) {
        const State& s = windows[w];
        if (s.first_room >= 0 && !(w->Flags & ImGuiWindowFlags_NoScrollbar)) {
            if (!(w->Flags & ImGuiWindowFlags_AlwaysVerticalScrollbar))
                scrollbar(w, s, 1, s.maximum.y, s.origin.y, s.size.y);
            if (w->Flags & ImGuiWindowFlags_HorizontalScrollbar && !(w->Flags & ImGuiWindowFlags_AlwaysHorizontalScrollbar))
                scrollbar(w, s, 0, s.maximum.x, s.origin.x, s.size.x);
        }
        supplied = s.size;
        pending = "child";
    }
    void group(ImGuiWindow* w) {
        State& s = windows[w];
        groups.push_back(s);
        s.indent = linear(s.cursor.x, s.origin.x, 1,-1);
        s.maximum = s.cursor;
        s.line = 0;
    }
    void finish_group(ImGuiWindow* w, const ImGuiGroupData& data) {
        if (groups.empty()) { gap(); return; }
        State& s = windows[w];
        Pair far = s.maximum;
        int room = s.first_room;
        s = groups.back();
        s.first_room = room;
        groups.pop_back();
        ImVec2 a = data.BackupCursorMaxPos, b = w->DC.CursorMaxPos;
        s.maximum.x = maximum(a.x, b.x, s.maximum.x, far.x);
        s.maximum.y = maximum(a.y, b.y, s.maximum.y, far.y);
        if (data.EmitItem) {
            supplied = difference(far, s.cursor);
            pending = "group";
        }
    }
    void capture(ImGuiWindow* w) {
        captures.push_back(windows[w]);
        windows[w] = {};
    }
    void finish_capture(ImGuiWindow* w) {
        if (captures.empty()) { gap(); return; }
        windows[w] = captures.back();
        captures.pop_back();
    }
    void text(ImVec2 a, ImVec2 b, bool clipped) {
        record("text", a, paint, 4, b, {clipped ? 1 : paint.x, paint.y});
    }
    void link(unsigned long long id, bool graphic, ImVec2 a, ImVec2 b) {
        if (graphic) record("graphic", a, {1,1}, 4, b, {1,1});
        if (samples.empty()) return;
        Sample& sample = samples.back();
        sample.leaf = id;
        sample.scope = unsigned(id >> 32);
    }
};

inline Tape* recording() {
    Tape* t = active();
    return t && t->valid() ? t : nullptr;
}

}} // namespace meltygui::layout
