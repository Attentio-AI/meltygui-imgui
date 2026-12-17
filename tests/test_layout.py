"""Layout predictions are made from one run. Only the oracle draws variants."""
import pytest

import meltygui_imgui as ui
from meltygui_imgui.layout import Recorder


@pytest.fixture(autouse=True)
def frame():
    context = ui.create_context()
    io = ui.get_io()
    io.ini_file_name = None
    io.display_size = (960, 760)
    io.fonts.get_tex_data_as_rgba32()
    ui.new_frame()
    ui.set_next_window_size(850, 680)
    ui.begin("host")
    try:
        yield
    finally:
        ui.end()
        ui.render()
        ui.destroy_context(context)


def check(scene, **values):
    """Compare all submitted boxes, getters and cursor reads with pixel-scale steps."""
    origin = ui.get_cursor_screen_pos()
    with Recorder() as tape:
        scene("base", **{k: tape.seed(k, v) for k, v in values.items()})
    baseline = tape.records
    assert baseline
    for name, value in values.items():
        predicted = tape.forward(**{name: 1})
        ui.set_cursor_screen_pos(origin)
        with Recorder() as other:
            scene(name, **{**values, name: value + 4})
        for a, b, d in zip(baseline, other.records, predicted, strict=True):
            assert a.kind == b.kind == d.kind
            assert d.values == pytest.approx([(y - x) / 4 for x, y in zip(a.values, b.values)]), (name, a, d)
    return tape


def test_rows_and_available():
    def scene(_, w, h):
        ui.invisible_button("first", w, h)
        ui.get_item_rect_min()
        ui.get_item_rect_max()
        ui.get_item_rect_size()
        x, y = ui.get_cursor_screen_pos()
        width, height = ui.get_content_region_available()
        ui.set_cursor_screen_pos((x + w / 4, y + 2 * h))
        ui.dummy(width - w, height / 4)
        ui.get_cursor_pos()
    t = check(scene, w=48, h=32)
    row, = [s for s in t.forward(h=1) if s.kind == "dummy"]
    assert row.values == (0, 3, 0, 2.75)
    assert next(s.values for s in t.forward(h=1) if s.kind == "available") == (0, -1)


@pytest.mark.parametrize("h", [16, 32, 48])
def test_same_line_and_wrapped_group(h):
    def scene(_, width, height, gap):
        with ui.begin_group():
            ui.button("one", width, height)
            ui.same_line(spacing=gap)
            ui.dummy(15, 32)
            ui.same_line(position=180 + gap)
            ui.dummy(24, 18)
        w, h = ui.get_item_rect_size()
        ui.dummy(w, h)
    tape = check(scene, width=64, height=h, gap=4)
    assert [r.values[1] for r in tape.forward(height=1) if r.kind == "dummy"] == [0, 0, int(h >= 32)]


def test_replay_switches_the_wrapping_sibling_without_resubmitting():
    origin = ui.get_cursor_screen_pos()

    def pair(a, b):
        with ui.begin_group():
            ui.dummy(60, a)
            ui.same_line()
            ui.dummy(40, b)
        ui.dummy(120, 12)

    with Recorder() as tape:
        pair(tape.seed("a", 96), tape.seed("b", 40))
    first = tape.records
    for a, b in [(12, 12), (40, 40), (65, 40), (0, 40), (36, 48), (96, 40)]:
        point = tape.at(a=a, b=b)
        ui.set_cursor_screen_pos(origin)
        with Recorder() as oracle:
            pair(a, b)
        assert point.records == oracle.records
        for da, db in [(1, 0), (-1, 0), (0, 1), (1, 1), (-1, -1)]:
            expected = max(a + da, b + db) - max(a, b)
            group, next_row = point.forward(a=da, b=db)[2:]
            assert group.values == (0, 0, 0, expected)
            assert next_row.values == (0, expected, 0, expected)
    assert tape.records is first
    assert tape.forward(a=1)[-1].values[1] == 1
    measures = {"wrap": ((2, 1), (2, 3)), "gap": ((2, 3), (3, 1))}
    points = [{"a": a} for a in (16, 40, 64)]
    assert tape.sweep(points, measures) == {
        ("wrap", "a"): (0, 1, 1), ("wrap", "b"): (1, 1, 0)}
    assert tape.sweep(points, measures, {"both": {"a": 1, "b": 1}}) == {
        ("wrap", "both"): (1, 1, 1)}


def test_replay_fractional_capture_does_not_break_an_exact_tie():
    with Recorder() as tape:
        with ui.begin_group():
            ui.dummy(20, tape.seed("a", 99.1))
            ui.same_line()
            ui.dummy(20, tape.seed("b", 41.6))
        ui.dummy(60, 12)
    for value in (40, 47.25, 60):
        tied = tape.at(a=value, b=value)
        group = tied.records[2].values
        assert group[3] - group[1] == value
        for seed in ("a", "b"):
            assert tied.forward(**{seed: 1})[-1].values[1] == 1
            assert tied.forward(**{seed: -1})[-1].values[1] == 0


def test_replay_native_fill_clamp_and_horizontal_wrap():
    room = ui.get_content_region_available().x
    with Recorder() as tape:
        with ui.begin_group():
            ui.dummy(tape.seed("width", 70), 12)
            ui.dummy(60, 12)
        ui.same_line()
        ui.button("rest", -8, 20)
    for width in (20, 60, 128, room - 12 - ui.get_style().item_spacing.x, room):
        point = tape.at(width=width)
        first, _, group, button = point.records
        assert group.values[2] - first.values[0] == max(60, width)
        available = room - (button.values[0] - first.values[0]) - 8
        assert button.values[2] - button.values[0] == max(4, available)
        assert point.forward(width=1)[3].values[2] == (width >= 60 and available <= 4)


def test_boundaries_follow_the_selected_output_through_a_handoff():
    with Recorder() as tape:
        a = tape.seed("a", 80)
        b = tape.seed("b", 40)
        with ui.begin_group():
            ui.dummy(40, a)
            ui.same_line()
            ui.dummy(40, b)
        ui.dummy(10, tape.maximum(a, 67))
    edges = [(2, 1), (2, 3)]
    base = tape.at().boundaries(edges, a=1, b=-1)
    switch, = [key for key, values in base.items() if values == (40, 2)]
    assert switch[0] == "max"
    assert tape.at(a=40).boundaries(edges, b=1)[switch] == (0, -1)
    assert tape.at(b=90).boundaries(edges, a=1)[switch] == (-10, 1)
    assert (13, 1) not in base.values()
    assert (13, 1) in tape.at().boundaries(a=1).values()
    assert not tape.at().boundaries([])
    with pytest.raises(IndexError):
        tape.at().boundaries([(2, 4)])


def test_boundary_of_a_hidden_item_survives_without_an_output():
    with Recorder() as tape:
        if tape.seed("width", 80) > 100:
            ui.dummy(100, 20)
    assert not tape.records
    gate, = tape.at().boundaries(width=1).items()
    assert gate[0][0] == "guard" and gate[1] == (-20, 1)
    assert tape.at(width=120).boundaries(width=1)[gate[0]] == (20, 1)


def test_crossing_a_guard_invalidates_later_decisions():
    with Recorder() as tape:
        h = tape.seed("h", 10)
        if h >= 20:
            ui.dummy(30, 20)
        ui.dummy(40, tape.maximum(h, 15))
    gates = tape.at(h=25).boundaries(h=1)
    assert next(iter(gates.values())) == (5, 1)
    assert list(gates.values())[1:] == [(None, None)]
    assert (1, 1) in tape.at(h=16).boundaries(h=1).values()


def test_replay_joint_product_clamp_and_division():
    with Recorder() as tape:
        h = tape.seed("height", 80)
        part = tape.seed("part", 0)
        ui.dummy(120 / h, tape.minimum(60, tape.maximum(1, h * part)))
        ui.dummy(h / (part + 1), abs(h - 50))
    for h, p in [(50, .5), (64, 0), (80, .75), (100, 1), (100, .01)]:
        point = tape.at(height=h, part=p)
        first, second = point.records
        assert first.values[2] - first.values[0] == pytest.approx(120 / h, abs=1e-5)
        assert first.values[3] - first.values[1] == pytest.approx(min(60, max(1, h*p)))
        assert second.values[2] - second.values[0] == pytest.approx(h / (p+1), abs=1e-5)
        assert second.values[3] - second.values[1] == abs(h - 50)
        a, b = point.forward(height=1, part=1)
        assert a.values[2] == pytest.approx(-120 / h**2)
        assert a.values[3] == pytest.approx(h + p if 1 <= h*p < 60 else 0)
        assert b.values[2] == pytest.approx((p+1-h) / (p+1)**2)
        assert b.values[3] - b.values[1] == (1 if h >= 50 else -1)
    assert tape.at(height=0).records[0].values[2] is None


@pytest.mark.parametrize("value", [0, 30, -2.5])
def test_seed_truth_preserves_the_draw_and_tracks_the_decision(value):
    with Recorder() as tape:
        height = tape.seed("height", value)
        assert bool(height) == bool(value)
        ui.dummy(20, height or 40)
    assert tape.records[0].values[3] - tape.records[0].values[1] == (value or 40)
    assert tape.at(height=0 if value else 12).records[0].values[-1] is None


def test_measured_label_uses_the_original_integer():
    with Recorder() as tape:
        amount = tape.seed("amount", 25)
        assert str(amount) == "25"
        assert f"{amount + 2:03d}" == "027"
        assert str(tape.seed("fraction", 25.0)) == "25.0"
        ui.dummy(40, amount)
    assert tape.at(amount=26).records[0].values[-1] is None


@pytest.mark.style_internal
def test_strict_prediction_distinguishes_a_fixed_value_from_a_lost_one():
    with Recorder() as tape:
        h = tape.seed("height", 30)
        lost = tape.unknown(18)
        if h > 10:
            end = h + 2
    assert tape.at(height=11)._known_value(end) == 13
    assert tape.at(height=9)._known_value(end) is None
    assert tape.at()._known_value(lost) is None
    assert tape.at()._value(lost) == 18


def test_horizontal_scrollbar_boundary_invalidates_available_height():
    with Recorder() as tape:
        with ui.begin_child("wide", 200, 80, False, ui.WINDOW_HORIZONTAL_SCROLLING_BAR):
            ui.get_content_region_available()
            ui.dummy(tape.seed("width", 199), 30)
    assert tape.at(width=201).records[0].values[1] is None
    assert tape.at(width=200).records[0].values[1] == 80


def test_scrollbar_boundary_invalidates_an_earlier_available_width():
    with Recorder() as tape:
        with ui.begin_child("exact", 200, 80):
            ui.get_content_region_available()
            ui.dummy(20, tape.seed("height", 80))
    assert tape.forward(height=1)[0].values[0] is None
    assert tape.at(height=81).records[0].values[0] is None
    assert tape.at(height=60).records[0].values[0] == 200
    with Recorder() as fixed:
        with ui.begin_child("fixed", 200, 80, False, ui.WINDOW_NO_SCROLLBAR):
            ui.get_content_region_available()
            ui.dummy(20, fixed.seed("height", 80))
    assert fixed.forward(height=1)[0].values[0] == 0
    assert fixed.at(height=81).records[0].values[0] == 200


def test_replay_guarded_python_branch_and_loss():
    with Recorder() as tape:
        h = tape.seed("h", 10)
        ui.dummy(40, h)
        ui.dummy(20, h if h > 5 else 12)
        ui.dummy(20, int(h))
    assert tape.at(h=6).records[1].values[-1] is not None
    assert tape.at(h=6).records[2].values[-1] is None
    point = tape.at(h=3)
    assert point.records[0].values[-1] is not None
    assert point.records[1].values[-1] is None
    assert point.forward(h=1)[1].values[-1] is None
    assert tape.sweep([{"h": 6}, {"h": 3}], {"row": ((1, 1), (1, 3))}) == {
        ("row", "h"): (1, None)}
    assert tape.at().records == tape.records
    with pytest.raises(KeyError):
        tape.at(missing=1)
    with pytest.raises(IndexError):
        tape.sweep([{}], {"bad": ((0, 0), (0, 4))})


def test_replay_comparison_with_another_real_type():
    from fractions import Fraction

    with Recorder() as tape:
        h = tape.seed("h", 10)
        ui.dummy(20, h if h > Fraction(5) else 12)
    assert tape.at(h=6).records[0].values[3] is not None
    assert tape.at(h=4).records[0].values[3] is None


@pytest.mark.parametrize("label", [str, repr, lambda x: f"{x:.0f} px"])
def test_replay_formatted_auto_width_is_unknown(label):
    with Recorder() as tape:
        h = tape.seed("h", 9)
        ui.dummy(20, h)
        ui.button(label(h))
        ui.same_line()
        ui.dummy(20, 10)
    assert label(h)
    assert tape.at(h=100).records[0].values[-1] is not None
    assert tape.at(h=100).records[1].values[2] is None
    assert tape.forward(h=1)[2].values[0] is None


@pytest.mark.style_internal
def test_relative_box_margins_resolve_original_stops_and_shared_edges():
    capture = ui.DrawCapture("relative")
    capture.remargin(lambda kind, depth: (0, 0, depth, depth + 1) if kind == "box" else 0)
    leaves = [(10, 2, 0, 0, 160, 110), (20, 2, 10, 10, 160, 50),
              (21, 0, 18, 14, 68, 34), (30, 2, 10, 60, 150, 110), (31, 0, 18, 65, 68, 85)]
    try:
        capture.begin_view(240, 200, 0, 0, b"host")
        try:
            assert ui.core._layout_margins(capture, leaves) == (
                (10, -1, (0, 0, 1, 2)), (20, 0, (0, 0, 0, 3)), (30, 0, (0, 0, 2, 0)))
        finally:
            capture.end_view(True)
        with pytest.raises(RuntimeError):
            ui.core._layout_margins(capture, leaves)
    finally:
        capture.close()


@pytest.mark.style_internal
def test_consumed_flow_keeps_outer_margin_and_resets_between_runs():
    capture = ui.DrawCapture("consumed")
    capture.remargin((0, 0, 0, 7))
    try:
        def draw(take):
            capture.begin_view(250, 200, 0, 0, b"host")
            try:
                if take:
                    ui.core._layout_take(capture, 1)
                ui.dummy(50, 28)
                y = ui.get_cursor_screen_pos().y
                ui.dummy(50, 28)
            finally:
                result = capture.end_view(True)
            return y, result[1]
        base = draw(False)
        assert draw(True) == (base[0] - 7, base[1] - 7)
        assert draw(False) == base
    finally:
        capture.close()


@pytest.mark.style_internal
def test_measured_rows_do_not_reverse_an_opening_allocation():
    capture = ui.DrawCapture("growing")
    capture.remargin((0, -8, 0, -3))
    try:
        capture.begin_view(250, 200, 0, 0, b"host")
        ui.begin_child("short", 200, 150)
        try:
            origin = ui.get_cursor_screen_pos().y
            ui.core._layout_row(capture, True)
            ui.invisible_button("start", 200, 1)
            assert ui.get_cursor_screen_pos().y == origin
        finally:
            ui.end_child()
            capture.end_view(True)
    finally:
        capture.close()


@pytest.mark.style_internal
def test_commit_moves_the_recording_frame_before_end_group():
    capture = ui.DrawCapture("commit")
    capture.remargin((0, 0, 0, 4))
    try:
        capture.begin_view(250, 200, 0, 0, b"panel")
        try:
            ui.core._layout_take(capture, -1)
            with Recorder() as tape:
                h = tape.seed("gap", 10)
                ui.dummy(40, 30)
                ui.dummy(0, h)
                x, y = ui.get_cursor_screen_pos()
                ui.get_window_draw_list().add_rect_filled(x, y, x+100, y+30, 0xffffffff)
                ui.invisible_button("second", 100, 30)
                ui.get_cursor_screen_pos()
            dest = tape.at(gap=19).records
            assert not ui.core._layout_commit(capture, 1, dest[1:])
            assert ui.core._layout_commit(capture, 1, dest)
            assert ui.get_cursor_screen_pos().y == dest[-1].values[1]
        finally:
            height = capture.end_view(True)[1]
        assert height == dest[-2].values[3] + 8
    finally:
        capture.close()


@pytest.mark.style_internal
def test_commit_updates_both_axes_in_one_capture():
    capture = ui.DrawCapture("axes")
    capture.remargin((0, 0, 0, 4))
    try:
        capture.begin_view(250, 200, 0, 0, b"axes")
        try:
            ui.core._layout_take(capture, -1)
            with Recorder() as tape:
                x, y = tape.seed("x", 10), tape.seed("y", 20)
                ui.set_cursor_screen_pos((x, y))
                ui.invisible_button("second", 40, 30)
                ui.get_window_draw_list().add_rect_filled(x, y, x + 40, y + 30, 0xffffffff)
                ui.set_cursor_screen_pos((x + 40, y + 30))
                ui.get_cursor_screen_pos()
            dest = tape.at(x=32, y=45).records
            assert ui.core._layout_commit(capture, 2, dest)
            assert ui.get_cursor_screen_pos() == dest[-1].values
        finally:
            size = capture.end_view(True)
        assert size[:2] == (72, 83)
    finally:
        capture.close()


@pytest.mark.style_internal
def test_observed_return_value_uses_the_selected_point_after_other_queries():
    with Recorder() as tape:
        gap = tape.seed("gap", 8)
        total = (gap + 40) * 3
        ui.dummy(80, total)
    point = tape.at(gap=20)
    tape.forward(gap=1)
    assert point._value(total) == 180
    assert tape.at()._value(total) == 144


def test_sweep_absolute_edges_preserves_sign_zero_and_unknown():
    with Recorder() as tape:
        w = tape.seed("w", 50)
        ui.dummy(100 - w, 20)
        ui.dummy(tape.unknown(20), 20)
    measures = {"right": (None, (0, 2)), "back": ((0, 2), None),
                "still": (None, (0, 1)), "lost": (None, (1, 2))}
    assert tape.sweep([{}], measures) == {
        ("right", "w"): (-1.,), ("back", "w"): (1.,), ("lost", "w"): (None,)}
    assert tape.sweep([{}], {}, {}) == {}


def test_replay_empty_and_sparse_relative_stack():
    with Recorder() as empty:
        pass
    assert empty.at().records == ()
    assert empty.sweep([{}], {}) == {}
    with Recorder() as tape:
        for i in range(32):
            ui.dummy(40, tape.seed(str(i), 16))
    outputs = {f"height{i}": ((i, 1), (i, 3)) for i in range(32)}
    outputs.update({f"gap{i}": ((i-1, 3), (i, 1)) for i in range(1, 32)})
    assert tape.sweep([{}, {"1": 90}], outputs) == {
        (f"height{i}", str(i)): (1, 1) for i in range(32)}


def test_child_fill_fixed_and_sibling():
    def scene(name, h, w):
        ui.dummy(w, h)
        with ui.begin_child("outer" + name, w * 2, 160):
            ui.get_window_position()
            ui.get_window_size()
            ui.set_cursor_pos((8, h / 2))
            with ui.begin_child("inner" + name, -8, 0):
                ui.get_cursor_screen_pos()
                ui.get_cursor_pos()
                ui.dummy(*ui.get_content_region_available())
            ui.get_item_rect_max()
        ui.dummy(20, 20)
    t = check(scene, h=40, w=96)
    assert [r.values for r in t.forward(h=1) if r.kind == "child"] == [(0, 1.5, 0, 1), (0, 1, 0, 1)]


def anchored(anchor):
    """A fill anchored at `anchor` of its height and a fixed outline, checked against the oracle with the
    hierarchy overlay on: the forward rates for the height, then the records."""
    capture = ui.DrawCapture("layout")
    try:
        capture.begin_view(360, 420, 0, 0, b"panel")
        ui.core._show_hierarchy(capture, True)

        def scene(_, h):
            draw = ui.get_window_draw_list()
            y = 100 - anchor * h
            draw.add_rect_filled(10, y, 110, y + h, 0xffffffff)
            draw.add_rect(10, 10, 110, 180, 0xffffffff)
        t = check(scene, h=48)
        return t.forward(h=1), t.records
    finally:
        capture.end_view(True)
        capture.close()


@pytest.mark.parametrize("anchor", [0, 0.5, 1])
def test_wrap_fixed_anchor_and_retained_leaf(anchor):
    (wrap, fixed), records = anchored(anchor)
    assert wrap.values == (0, -anchor, 0, 1 - anchor)
    assert fixed.values == (0, 0, 0, 0)
    assert wrap.leaf is not None
    assert records[0].values == (10, 100 - anchor * 48, 110, 148 - anchor * 48)


@pytest.mark.style_internal
@pytest.mark.parametrize("anchor", [0, 0.5, 1])
def test_wrap_fixed_anchor_and_retained_leaf_internal(anchor):
    (wrap, _), _ = anchored(anchor)
    assert wrap.leaf >> 32 == wrap.scope           # a leaf's id begins with its scope


def test_math_directions_clamp_and_identity():
    with Recorder() as t:
        a, b = t.seed("a", 10), t.seed("b", 10)
        ui.dummy(a * b / 5, 100 / b - (-a))
        ui.dummy(max(12, a), abs(-b))
        ui.dummy(-a, 10)
        ui.get_content_region_available()
    first, second, third, _ = t.forward(a=1, b=-1)
    assert first.values == (0, 0, 0, 2)
    assert second.values == (0, 2, 0, 1)
    assert third.values == (0, 1, -1, 1)
    assert t.forward(a=1)[0].values[2] == 2
    assert t.forward(b=1)[1].values[2] == 0
    with pytest.raises(KeyError):
        t.forward(missing=1)


def test_lost_cast_reflow_and_lifetime():
    with Recorder() as t:
        h = t.seed("h", 40)
        ui.dummy(30, 10)
        ui.calc_text_size("a measured line", wrap_width=h)
        ui.dummy(30, float(h))
    fixed, text, lost = t.forward(h=1)
    assert fixed.values == (0, 0, 0, 0)
    assert text.values == (None, None)
    assert lost.values[-1] is None
    assert t.losses
    with Recorder() as fresh, pytest.raises(ValueError):
        ui.dummy(20, h)
    assert not fresh.records
    assert t.forward(h=1)[0] == fixed


def test_abort_and_disabled_types():
    with pytest.raises(ZeroDivisionError), Recorder() as t:
        with pytest.raises(RuntimeError), Recorder():
            pass
        t.seed("a", 10) / 0
    assert type(ui.get_cursor_screen_pos().x) is float
    assert type(ui.get_content_region_available().y) is float
    with Recorder() as fresh:
        ui.dummy(20, fresh.seed("h", 40))
    assert fresh.forward(h=1)[0].values == (0, 0, 0, 1)


def test_child_keeps_the_fractional_parent_cursor():
    def scene(name, h):
        ui.dummy(50, h)
        with ui.begin_child("fractional" + name, 90, 100):
            ui.get_cursor_screen_pos()
        ui.get_cursor_screen_pos()

    tape = check(scene, h=29.5)
    assert tape.forward(h=1)[1].values == (0, 1)

def test_measurement_identity_and_opaque_height():
    with Recorder() as t:
        first = t.seed("first", ui.calc_text_size("label").y)
        second = ui.calc_text_size("label").y
        ui.dummy(first, second)
        ui.dummy(10, t.unknown(second))
        ui.get_cursor_screen_pos()
    a, b, c = t.forward(first=1)[-3:]
    assert a.values == (0, 0, 1, 0)
    assert b.values == (0, 0, 0, None)
    assert c.values == (0, None)


def test_local_axes_negative_size_and_native_clamp():
    def scene(_, width, height):
        ui.set_cursor_pos_x(width)
        ui.set_cursor_pos_y(height)
        ui.button("fill", -width, -height)
        ui.set_cursor_pos((ui.get_cursor_pos_x() + 16, ui.get_cursor_pos_y() + 4))
        ui.invisible_button("clamped", -1000 - width, -1000 - height)
        ui.get_cursor_screen_pos()
    tape = check(scene, width=24, height=40)
    assert tape.forward(width=1)[0].values == (1, 0, -1, 0)
    assert tape.forward(height=1)[-1].values == (0, -1)


def test_snapshot_is_one_submission():
    with Recorder() as tape:
        h = tape.seed("h", 30)
        ui.dummy(10, h)
        ui.dummy(10, round(h))
    with pytest.raises(RuntimeError), tape:
        pass
    assert tape.losses == [(1, "round")]
    assert tape.forward(h=1)[1].values[-1] is None
    assert tape.forward(h=0)[1].values == (0, 0, 0, 0)


def test_styled_advance_is_not_inferred_as_original_geometry():
    capture = ui.DrawCapture("margin")
    capture.remargin((4, 4, 4, 4))
    try:
        capture.begin_view(240, 160, 0, 0, b"margin")
        with Recorder() as tape:
            ui.dummy(24, tape.seed("height", 20))
            ui.get_cursor_screen_pos()
        assert tape.losses
        assert tape.forward(height=1)[1].values[1] is None
    finally:
        capture.end_view(True)
        capture.close()


def test_draw_list_text_and_clipped_right_edge():
    def scene(_, x, y):
        draw = ui.get_window_draw_list()
        draw.add_text(x, y, 0xffffffff, "heading")
        draw.push_clip_rect(0, 0, 216, 500, True)
        draw.add_text(x, y, 0xffffffff, "a long caption")
        draw.pop_clip_rect()
    with Recorder() as tape:
        scene("", tape.seed("x", 210), tape.seed("y", 120))
    first, clipped = tape.forward(x=1, y=-1)
    assert first.values == (1, -1, 1, -1)
    assert clipped.values == (1, -1, None, -1)
