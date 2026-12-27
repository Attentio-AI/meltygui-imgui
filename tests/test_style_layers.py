"""Ordered style layers (DrawCapture.layers): a fill is folded through them, outer first.

Each layer makes a value `rule(parent, delta)`: `parent` is the fill it is drawn on after this
layer, `delta` its own value before this layer less that fill's before it. Greys are bytes: 0.2 is 51.
"""
import pytest

import meltygui_imgui as imgui
from test_relative_style import colours, frame as frame, grey


def keep(parent, delta):
    return parent + delta


def stops(*answers):
    """A rule that gives one answer per level, the last one from there on."""
    def rule(parent, delta, depth):
        answer = answers[min(int(depth), len(answers) - 1)]
        return answer(parent, delta) if callable(answer) else answer
    return rule


def greys(capture, *fills):
    """Nested fills of these greys, outermost first, as the capture drew them."""
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    for at, value in enumerate(fills):
        draw.add_rect_filled(at * 10, at * 10, 200 - at * 10, 100 - at * 10, (value, value, value))
    capture.end()
    drawn = colours(capture)
    return [grey(drawn[at * 4]) for at in range(len(fills))]


def layered(frame, name, *background):
    capture = frame(name)
    capture.restyle(keep)
    capture.layers(background=[(at + 1, entry) for at, entry in enumerate(background)])
    return capture


def test_recheck_visits_current_colours_after_repeated_edits(frame):
    seen = []

    def accent(parent, delta):
        seen.append(parent[0])
        return parent + delta

    panel = layered(frame, 'edited')
    panel.layers(decoration=[(1, accent)])
    for i in range(320):
        panel.begin(100, 40)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 100, 40, 0xFF000000 | i)
        draw.add_triangle_filled(5, 5, 15, 10, 5, 15, (.5, .5, .5))
        panel.end()
    last = seen[-1]
    seen.clear()
    assert not imgui.style_changed(accent)
    assert seen == [last]


def test_recheck_keeps_shared_and_cached_answers_until_their_last_reader_leaves(frame):
    seen = []

    def rule(delta):
        seen.append(delta[0])
        return delta

    left, right, closed = [layered(frame, name, rule) for name in ('left', 'right', 'closed')]
    greys(left, .2)
    greys(right, .2)
    greys(closed, .6)
    closed.close()
    greys(left, .4)
    first, last = seen[0], seen[-1]
    seen.clear()
    assert not imgui.style_changed(rule)
    assert sorted(seen) == [first, last]
    imgui.end()
    imgui.render()
    imgui.new_frame()
    imgui.begin('host')
    greys(right, .4)
    seen.clear()
    assert not imgui.style_changed(rule)
    assert seen == [last]


@pytest.mark.parametrize('nested', [False, True])
def test_recheck_keeps_body_and_only_the_latest_foreground_marks(frame, nested):
    seen = []

    def accent(delta):
        seen.append(delta[0])
        return .5

    panel = layered(frame, 'split')
    panel.layers(decoration=[(1, accent)])
    panel.begin(100, 40)
    imgui.get_window_draw_list().add_line(0, 5, 80, 5, (.1, .1, .1))
    panel.end()
    scene = layered(frame, 'scene')
    for shade in (.3, .4, .5):
        if nested:
            scene.begin(200, 80)
        with imgui.core._foreground(panel, 0, 0):
            draw = imgui.get_window_draw_list()
            draw.add_rect_filled(4, 0, 6, 40, (.2, .2, .2))
            with imgui.core._foreground(panel, 0, 0, decoration=[(1, accent)]):
                draw.add_rect_filled(8, 0, 10, 40, (shade, shade, shade))
        if nested:
            scene.end()
    expected = [seen[0], seen[1], seen[-1]]
    seen.clear()
    assert not imgui.style_changed(accent)
    assert sorted(seen) == sorted(expected)


def test_decoration_offsets_marks_independently_of_text_and_fills(frame):
    capture = frame('marks')
    capture.restyle(keep)
    capture.layers(decoration=[(1, (.2, .2, .2, 0))])
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 100, (.2, .2, .2))
    draw.add_text(10, 10, (.3, .3, .3), 'A')
    draw.add_rect_filled(30, 5, 32, 60, (.4, .4, .4, .5))
    draw.add_triangle_filled(40, 10, 50, 20, 40, 30, (.5, .5, .5))
    capture.layers(decoration=[(2, lambda: (.1, .1, .1, .25))], running=True)
    draw.add_line(70, 10, 70, 50, (.5, .5, .5))
    capture.layers(running=True)
    draw.add_rect_filled(80, 5, 82, 60, (.4, .4, .4))
    capture.end()
    packed = colours(capture)
    assert [grey(packed[i]) for i in (0, 4, 8, 12, -5, -1)] == pytest.approx([51, 77, 153, 179, 26, 102], abs=1)
    assert packed[8] >> 24 == 0x80 | 64
    assert any(c >> 24 == 0x80 | 32 for c in packed[15:-4])


def test_decoration_rgb_rule_preserves_idle_and_hover_opacity(frame):
    capture = layered(frame, 'grips')
    capture.layers(decoration=[(1, lambda: (.8, .8, .8))])
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    for alpha in (.16, .55):
        draw.add_rect_filled(2, 4, 4, 20, (.5, .5, .5, alpha))
    capture.end()
    assert [c >> 24 & 127 for c in colours(capture)[::4]] == [20, 70]


def test_scalar_rule_caps_decoration_rgb_and_keeps_each_marks_opacity(frame):
    capture = layered(frame, 'band')
    limit = lambda parent, delta: min(0.2, parent + delta)
    capture.layers(decoration=[(1, limit)])
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    for x, alpha in ((0, .08), (20, .65)):
        draw.add_rect_filled(x, 0, x + 20, 20, (.5, .5, .5, alpha))
    capture.end()
    capture.buffers()
    marks = colours(capture)[::4]
    assert [grey(c) for c in marks] == [51, 51]
    assert [c >> 24 & 127 for c in marks] == [10, 83]


def test_scalar_rule_branches_per_channel_and_rechecks_live_inputs(frame):
    capture = layered(frame, 'ink')
    floor = [.3]
    seen = []

    def adjust(delta, parent):
        value = max(parent + delta, floor[0])
        seen.append((parent, delta))
        return value if value < .6 else .5

    def paint():
        capture.begin(200, 100)
        draw = imgui.get_window_draw_list()
        draw.add_text(2, 2, (.5, .5, .5, .5), 'A')
        capture.end()
        capture.buffers()
        return colours(capture)[0]

    base = lambda: (.1, .4, .7, .5)
    capture.layers(font_color=[(1, base), (2, adjust)])
    result = paint()
    assert len(seen) == 3 and all(type(p) is type(d) is float for p, d in seen)
    assert paint() == result and len(seen) == 3
    floor[0] = .4
    assert imgui.style_changed(adjust)
    changed = paint()
    capture.layers(font_color=[(3, lambda: (.3, .4, .5, .5))])
    assert paint() == result
    capture.layers(font_color=[(4, lambda: (.4, .4, .5, .5))])
    assert paint() == changed


def test_a_failed_foreground_rule_does_not_escape_into_the_next_capture(frame):
    def fail():
        raise ValueError('accent')

    owner = layered(frame, 'owner')
    owner.begin(160, 60)
    owner.end()
    with pytest.raises(ValueError, match='accent'):
        with imgui.core._foreground(owner, 0, 0, decoration=[(1, fail)]):
            imgui.get_window_draw_list().add_rect_filled(0, 0, 2, 60, (.4, .4, .4))
    owner.buffers()


def test_font_color_is_pinned_to_each_styled_fill_and_leaves_marks_alone(frame):
    capture = frame('ink')
    capture.restyle(keep)
    capture.layers(background=[(1, (.1, .1, .1, 0))], font_color=[(1, (.5, .5, .5, 0))])
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 100, (.2, .2, .2))
    draw.add_text(4, 4, (.1, .1, .1, .5), 'a')
    draw.add_rect_filled(10, 30, 160, 80, (.6, .6, .6))
    draw.add_text(14, 34, (.8, .8, .8), 'b')
    draw.add_rect_filled(14, 52, 15, 74, (.3, .3, .3))
    capture.end()
    packed = colours(capture)
    assert grey(packed[4]) == pytest.approx(204, abs=1)
    assert packed[4] >> 24 == 0x80 | 64
    assert not packed[12] & 0x80000000
    assert grey(packed[-1]) == pytest.approx(102, abs=1)


def test_font_color_layers_keep_signed_deltas_and_pop(frame):
    capture = frame('layers')
    capture.restyle(keep, tint=(.2, .2, .2))
    offset = [(1, (-.4, -.4, -.4, 0))]
    capture.layers(font_color=offset)
    capture.begin(160, 60)
    draw = imgui.get_window_draw_list()
    capture.layers(font_color=offset + [(2, lambda parent, delta: parent - delta)], running=True)
    draw.add_text(4, 4, (.8, .8, .8), 'a')
    capture.layers(font_color=[(3, lambda: .7)], running=True)
    draw.add_text(24, 4, (.8, .8, .8), 'b')
    capture.layers(running=True)
    draw.add_text(44, 4, (.8, .8, .8), 'c')
    capture.end()
    assert [grey(c) for c in colours(capture)[::4]] == pytest.approx([153, 179, 204], abs=1)


def test_hover_moves_the_label_with_its_background(frame):
    capture = frame('hover')
    capture.restyle(keep)
    seen = []

    def hover(parent, delta):
        seen.append((parent[0], delta[0]))
        return parent + delta

    # The hover style was constructed first. Only application order matters.
    capture.layers(background=[(7, lambda: .2), (2, (.4, .4, .4, 0))],
                   font_color=[(7, lambda: .6), (2, hover)])
    capture.begin(120, 48)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 120, 48, (.1, .1, .1))
    draw.add_text(4, 4, (.8, .8, .8), 'Save')
    capture.end()
    assert seen[0] == pytest.approx((.6, .4))
    assert grey(colours(capture)[0]) == pytest.approx(153, abs=1)
    assert grey(colours(capture)[-1]) == 255


def test_incoming_difference_on_nested_fills_and_an_independent_redraw(frame):
    outer, label = frame('box'), frame('label')
    seen = []

    def half(parent, delta):
        seen.append((parent[0], delta[0]))
        return parent + delta * .5

    for capture in (outer, label):
        capture.restyle(keep)
        capture.layers(background=[(5, stops(.1, .25)), (3, (.1, .1, .1, 0)), (3, (.1, .1, .1, 0))],
                       font_color=[(5, lambda: .65), (3, half), (3, half)])

    def text():
        label.begin(48, 30, 16, 16)
        imgui.get_window_draw_list().add_text(0, 0, (.15, .15, .15), 'A')
        label.end()
        return grey(colours(label)[-1])

    outer.begin(170, 70)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 170, 70, (.3, .3, .3))
    draw.add_rect_filled(10, 10, 150, 60, (.1, .1, .1))
    first = text()
    outer.end()
    assert seen[0] == pytest.approx((.35, .4))
    assert seen[1] == pytest.approx((.45, .2))
    assert first == pytest.approx(140, abs=1)
    assert outer.seat(label, 16, 16) == 0
    assert text() == first


@pytest.mark.parametrize('x, shift', [(8, -.1), (-18, .2)])
def test_identity_matches_omitting_the_rule_even_when_scrolled(frame, x, shift):
    def text(name, ink):
        capture = frame(name)
        capture.restyle(keep)
        capture.layers(background=[(1, (shift, shift, shift, 0))], font_color=ink)
        capture.begin(140, 40)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 140, 40, (.2, .2, .2))
        for alpha in (.5, .45):
            draw.add_text(x, 4, (.2, .2, .2, alpha), 'scroll')
        capture.end()
        return colours(capture)[4:]

    assert text('plain', []) == text('same', [(1, keep)])


def test_a_layer_keeps_the_difference_from_the_parent(frame):
    # Written 18 and 12. The parent becomes 24, the child keeps its difference: 18.
    capture = layered(frame, 'one', stops(0.24, keep))
    assert greys(capture, 0.18, 0.12) == pytest.approx([61, 46], abs=1)


def test_the_next_layer_works_on_what_the_one_before_made(frame):
    # The first layer ends at 24 and 16. The next raises the parent to 26: the child is 18.
    capture = layered(frame, 'two', stops(0.24, 0.16), stops(0.26, keep))
    assert greys(capture, 0.18, 0.12) == pytest.approx([66, 46], abs=1)


def test_long_paint_trails_keep_the_intermediate_parent(frame):
    offsets = [(0.01, 0.01, 0.01, 0.0)] * 32
    capture = layered(frame, 'deep', stops(0.24, 0.16), *offsets, stops(0.26, keep))
    assert greys(capture, 0.18, 0.12) == pytest.approx([66, 46], abs=1)


def test_three_levels_carry_each_layer(frame):
    # 30, 20, 10 -> layer 1 keeps differences from 40: 40, 30, 20 -> layer 2 halves each difference from 50.
    capture = layered(frame, 'three', stops(0.40, keep), stops(0.50, lambda parent, delta: parent + delta * 0.5))
    assert greys(capture, 0.30, 0.20, 0.10) == pytest.approx([128, 115, 102], abs=1)


def test_offsets_add_and_a_negative_value_survives_between_layers(frame):
    down, up = (-0.3, -0.3, -0.3, 0.0), (0.3, 0.3, 0.3, 0.0)
    capture = layered(frame, 'offsets', down, up)
    assert greys(capture, 0.18, 0.12) == pytest.approx([46, 31], abs=1)
    capture = layered(frame, 'sum', (0.1, 0.1, 0.1, 0.0), (-0.15, -0.15, -0.15, 0.0))
    assert greys(capture, 0.18, 0.12) == pytest.approx([33, 18], abs=1)


def test_no_layers_draw_as_written(frame):
    capture = layered(frame, 'none')
    assert greys(capture, 0.18, 0.12) == [46, 31]


def test_a_layer_the_parent_is_outside_of_takes_the_parent_as_drawn(frame):
    first, second = stops(0.24, keep), lambda parent, delta: parent + delta + 0.1
    capture = frame('block')
    capture.restyle(keep)
    capture.layers(background=[(1, first)])
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 100, (0.18, 0.18, 0.18))           # 0.24
    capture.layers(background=[(1, first), (2, second)], running=True)  # a block opens in the body
    draw.add_rect_filled(10, 10, 190, 90, (0.12, 0.12, 0.12))           # 0.18 after the first, then 0.24 - 0.06 + 0.1
    capture.layers(background=[(1, first)], running=True)               # and closes
    draw.add_rect_filled(20, 20, 180, 80, (0.12, 0.12, 0.12))           # outside the second: 0.18 + 0 after the first, no more
    capture.end()
    drawn = colours(capture)
    assert [grey(drawn[at]) for at in (0, 4, 8)] == pytest.approx([61, 71, 46], abs=1)


def test_an_answer_of_none_takes_no_stop(frame):
    # The first fill is skipped (its difference from the window is large): the second still gets the first stop.
    rule = lambda parent, delta, depth: None if delta[0] > 0.1 else (0.5, 0.7)[min(int(depth), 1)]
    capture = layered(frame, 'skip', rule)
    assert greys(capture, 0.18, 0.12, 0.12) == pytest.approx([46, 128, 179], abs=1)


def test_a_child_view_continues_the_trail_of_the_fill_it_sits_on(frame):
    first, second = stops(0.24, 0.16), stops(0.26, keep)
    parent, child = frame('parent'), frame('child')
    for capture in (parent, child):
        capture.restyle(keep)
        capture.layers(background=[(1, first), (2, second)])
    parent.begin(200, 100, 0, 0)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 200, 100, (0.18, 0.18, 0.18))
    child.begin(50, 20, 10, 10)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 50, 20, (0.12, 0.12, 0.12))
    child.end()
    parent.end()
    assert grey(colours(parent)[0]) == pytest.approx(66, abs=1)
    assert grey(colours(child)[0]) == pytest.approx(46, abs=1)
    assert parent.seat(child, 10, 10) == 0          # seated on the level it was drawn on, trail and all


def test_single_rules_are_back_when_layers_are_off(frame):
    capture = layered(frame, 'off', stops(0.24, keep))
    capture.layers(on=False)
    capture.restyle(lambda parent, delta: parent + delta + 0.1)
    assert greys(capture, 0.2) == pytest.approx([77], abs=1)
