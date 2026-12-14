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


@pytest.mark.parametrize("anchor", [0, 0.5, 1])
def test_wrap_fixed_anchor_and_retained_leaf(anchor):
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
        wrap, fixed = t.forward(h=1)
        assert wrap.values == (0, -anchor, 0, 1 - anchor)
        assert fixed.values == (0, 0, 0, 0)
        assert wrap.leaf is not None and wrap.leaf >> 32 == wrap.scope
        assert t.records[0].values == (10, 100 - anchor * 48, 110, 148 - anchor * 48)
    finally:
        capture.end_view(True)
        capture.close()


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
