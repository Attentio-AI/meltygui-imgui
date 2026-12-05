"""Relative styles of a retained view: fills are levels, everything else keeps its offset."""
import ctypes

import pytest

import meltygui_imgui as imgui

SDR = 0x80000000
GROUND = 15             # ImGui's default window background, 0.06, as a byte


@pytest.fixture
def frame():
    context = imgui.create_context()
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    io.fonts.get_tex_data_as_rgba32()
    imgui.set_style_curve(64.0, 16.0)
    imgui.forget_styles()
    imgui.new_frame()
    imgui.begin('host')
    held = []
    try:
        yield lambda name: held.append(imgui.DrawCapture(name)) or held[-1]
    finally:
        for capture in held:
            capture.close()
        imgui.end()
        imgui.render()
        imgui.destroy_context(context)


def colours(capture):
    """The packed colour of every vertex the capture's own draw list holds."""
    draw = capture.draw_list
    return [ctypes.c_uint32.from_address(draw.vtx_buffer_data + at * 20 + 16).value
            for at in range(draw.vtx_buffer_size)]


def grey(packed):
    assert packed & SDR and packed & 0xFF == packed >> 8 & 0xFF == packed >> 16 & 0xFF
    return packed & 0xFF


def step(parent, delta):
    return parent + delta + 0.1


def test_a_view_without_a_rule_is_drawn_as_written(frame):
    capture = frame('plain')
    capture.begin(100, 40)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
    capture.end()
    assert grey(colours(capture)[0]) == 51


def test_fills_are_levels_and_marks_keep_their_offset(frame):
    capture = frame('levels')
    capture.restyle(step)
    capture.begin(100, 40)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))       # 0.14 over the window: 0.06 + 0.14 + 0.1
    draw.add_rect_filled(10, 10, 60, 30, (0.2, 0.2, 0.2))      # the same colour on it: one step on
    draw.add_rect_filled(20, 12, 21, 28, (0.6, 0.6, 0.6))      # a caret: a mark on the inner fill
    draw.add_rect_filled(70, 10, 90, 30, (0.6, 0.6, 0.6, 0.5))  # see-through: a mark on the outer one
    draw.add_line(12, 12, 50, 12, (0.5, 0.5, 0.5))
    capture.end()
    packed = colours(capture)
    assert grey(packed[0]) == pytest.approx(77, abs=1)         # 0.3
    assert grey(packed[4]) == pytest.approx(102, abs=1)        # 0.4
    assert grey(packed[8]) == pytest.approx(204, abs=1)        # 0.6 + 0.2
    assert grey(packed[12] | 0x7F000000) == pytest.approx(179, abs=1)      # 0.6 + 0.1
    assert packed[12] >> 24 == 0x80 | 64                       # its alpha as written
    assert capture.moved


def test_text_keeps_its_offset_from_the_fill_under_it(frame):
    capture = frame('text')
    capture.restyle(step)
    capture.begin(200, 40)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 40, (0.2, 0.2, 0.2))
    draw.add_text(8, 8, (0.5, 0.5, 0.5), 'label')
    capture.end()
    assert grey(colours(capture)[-1]) == pytest.approx(153, abs=1)         # 0.5 + 0.1


def test_parent_plus_delta_is_the_view_as_written(frame):
    capture = frame('same')
    capture.restyle(lambda parent, delta: parent + delta)
    capture.begin(100, 40)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 100, 40, (0.2, 0.3, 0.9))
    draw.add_text(8, 8, (0.9, 0.1, 0.5), 'label')
    capture.end()
    packed = colours(capture)
    assert packed[0] == SDR | 0x7F000000 | 230 << 16 | 77 << 8 | 51
    assert packed[-1] == SDR | 0x7F000000 | 128 << 16 | 26 << 8 | 230


def test_nothing_stops_at_white(frame):
    capture = frame('bright')
    capture.restyle(lambda parent, delta: parent + delta + 1.0)
    capture.begin(100, 40)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 100, 40, (0.5, 0.5, 0.5))
    draw.add_text(8, 8, (0.9, 0.9, 0.9), 'label')
    capture.end()
    fill, text = colours(capture)[0], colours(capture)[-1]
    assert not fill & SDR and not text & SDR                   # both packed on the HDR curve
    assert text & 0xFF > fill & 0xFF                           # and the text still brighter than its fill


@pytest.mark.parametrize('endless', [float('inf'), -float('inf'), 1e39])
@pytest.mark.parametrize('place', [0, 1], ids=['colour', 'corner'])
def test_an_answer_that_is_no_number_is_as_written(frame, place, endless):
    """inf, or more than a float holds, from the rule of colours or the rule of corners: as None."""
    def written(parent, delta):
        return parent + delta

    def drawn(name, rule, radius):
        capture = frame(name)
        capture.restyle(rule, None, False, None, radius)
        capture.begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2), 4.0)
        capture.end()
        draw = capture.draw_list
        return ctypes.string_at(draw.vtx_buffer_data, draw.vtx_buffer_size * 20)

    rules = [written, written]
    rules[place] = lambda parent, delta: endless
    assert drawn('endless', *rules) == drawn('written', written, written)


def test_a_tint_is_the_first_level(frame):
    capture = frame('tint')
    capture.restyle(step, (0.2, 0.2, 0.2))
    capture.begin(100, 40)
    imgui.get_window_draw_list().add_text(8, 8, (0.5, 0.5, 0.5), 'label')
    capture.end()
    assert capture.tint == pytest.approx((0.3, 0.3, 0.3), abs=0.005)
    assert grey(colours(capture)[-1]) == pytest.approx(153, abs=1)


def test_a_base_moves_the_ground_and_all_that_is_drawn_follows(frame):
    capture = frame('base')
    capture.restyle(lambda parent, delta: parent + delta, None, False, (0.5, 0.5, 0.5))
    capture.begin(100, 40)
    draw = imgui.get_window_draw_list()
    draw.add_text(8, 8, (0.26, 0.26, 0.26), 'label')           # 0.2 over the window's 0.06
    draw.add_rect_filled(10, 10, 60, 30, (0.16, 0.16, 0.16))   # 0.1 over it
    capture.end()
    packed = colours(capture)
    assert grey(packed[0]) == 128                              # the base, painted behind the view
    assert grey(packed[4]) == pytest.approx(179, abs=1)        # 0.7
    assert grey(packed[-1]) == pytest.approx(153, abs=1)       # 0.6


def test_corners_follow_the_radius_rule_from_level_to_level(frame):
    asked = []

    def radius(parent, delta):
        asked.append((parent, delta))
        return parent + delta + 2.0

    capture = frame('corners')
    capture.restyle(lambda parent, delta: parent + delta, None, False, None, radius)
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 100, (0.2, 0.2, 0.2))                  # sharp as written, on the window's 0
    sharp = len(colours(capture))
    draw.add_rect_filled(10, 10, 110, 60, (0.3, 0.3, 0.3), 4.0, imgui.DRAW_ROUND_CORNERS_TOP)
    draw.add_rect(10, 10, 110, 60, (0.9, 0.9, 0.9), 4.0, imgui.DRAW_ROUND_CORNERS_TOP)
    capture.end()
    # The four corners are asked together: the outer fill of the window's 0, the inner one of the outer's 2.
    assert asked == [((0.0,) * 4, (0.0,) * 4), ((2.0,) * 4, (4.0, 4.0, 0.0, 0.0))]
    assert sharp > 4                                                       # the sharp fill is drawn with 2 px corners
    capture.restyle(lambda parent, delta: parent + delta, None, False, None, lambda parent, delta: 0.0)
    capture.begin(200, 100)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 100, (0.2, 0.2, 0.2), 8.0)
    capture.end()
    assert len(colours(capture)) == 4                                      # a rule of 0 squares what was written round


def test_an_outline_keeps_the_shape_of_the_fill_under_it(frame):
    counts = []
    for radius in (None, lambda parent, delta: parent + delta + 6.0):
        capture = frame(f'outline {len(counts)}')
        capture.restyle(lambda parent, delta: parent + delta, None, False, None, radius)
        capture.begin(200, 100)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(10, 10, 110, 60, (0.3, 0.3, 0.3))
        filled = len(colours(capture))
        draw.add_rect(10, 10, 110, 60, (0.9, 0.9, 0.9))
        capture.end()
        counts.append((filled, len(colours(capture)) - filled))
    (sharp_fill, sharp_line), (round_fill, round_line) = counts
    assert sharp_fill == 4 and round_fill > 4
    assert round_line > sharp_line                                         # the outline is rounded with its fill


def test_a_view_sits_on_the_fill_of_its_parent_that_holds_it(frame):
    parent, child, popup = frame('parent'), frame('child'), frame('popup')
    for capture in (parent, child):
        capture.restyle(step)
    popup.restyle(step, None, True)
    parent.begin(200, 100, 0, 0)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 200, 100, (0.2, 0.2, 0.2))      # 0.3
    child.begin(50, 20, 10, 10)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 50, 20, (0.2, 0.2, 0.2))    # on the parent's fill: 0.4
    child.end()
    popup.begin(50, 20, 10, 40)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 50, 20, (0.2, 0.2, 0.2))    # where the parent sits: 0.3
    popup.end()
    draw.add_rect_filled(5, 5, 100, 35, (0.2, 0.2, 0.2))       # a box drawn around the child after it: 0.4
    parent.end()
    assert grey(colours(child)[0]) == pytest.approx(102, abs=1)
    assert grey(colours(popup)[0]) == pytest.approx(77, abs=1)
    # The parent has finished: the child sits on the box, and ran in this frame on another level.
    assert parent.seat(child, 10, 10) == 2
    assert parent.seat(child, 10, 10) == 0
    assert parent.seat(popup, 10, 40) == 0
    child.begin(50, 20, 10, 10)                                # its next run, alone, is styled on the box
    imgui.get_window_draw_list().add_rect_filled(0, 0, 50, 20, (0.2, 0.2, 0.2))
    child.end()
    assert grey(colours(child)[0]) == pytest.approx(128, abs=1)            # 0.5


def test_a_run_with_the_same_fills_has_not_moved(frame):
    capture = frame('still')
    capture.restyle(step)
    for moved in (True, False):
        capture.begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        capture.end()
        assert capture.moved is moved


def test_a_rule_is_asked_once_and_what_it_raises_reaches_buffers(frame):
    asked = []

    def rule(parent, delta):
        asked.append((parent, delta))
        return parent + delta

    capture = frame('asked')
    capture.restyle(rule)
    for _ in range(3):
        capture.begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        capture.end()
    assert len(asked) == 1                                     # one colour, one fill, three runs

    def broken(parent, delta):
        raise ZeroDivisionError

    capture.restyle(broken)
    capture.begin(100, 40)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.4, 0.4, 0.4))
    capture.end()
    with pytest.raises(ZeroDivisionError):
        capture.buffers()
    capture.buffers()


def test_the_rules_of_a_run_can_be_replaced_while_it_draws(frame):
    capture = frame('pushed')
    capture.restyle(lambda parent, delta: parent + delta)
    for run in range(2):                                                    # each run begins with restyle's rules
        capture.begin(200, 40)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 40, 40, (0.2, 0.2, 0.2))
        capture.rules(step)                                                 # a style pushed in the body
        draw.add_rect_filled(50, 0, 90, 40, (0.2, 0.2, 0.2))
        capture.rules(lambda parent, delta: parent + delta, lambda parent, delta: 0.0)
        draw.add_rect_filled(100, 0, 140, 40, (0.2, 0.2, 0.2), 8.0)
        capture.end()
        drawn = colours(capture)
        assert len(drawn) == 12                                             # the last one squared: 4 vertices
        assert [grey(drawn[at]) for at in (0, 4, 8)] == [51, 76, 51]
    plain = frame('plain')
    plain.begin(100, 40)
    plain.rules(step)                                                       # no styled run: nothing happens
    imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
    plain.end()
    assert grey(colours(plain)[0]) == 51


def test_a_rule_that_reads_outside_itself_is_asked_again(frame):
    step, calls = [0.1], []

    def rule(parent, delta):
        calls.append(parent)
        return parent + delta + step[0]

    capture = frame('live')
    capture.restyle(rule)

    def draw():
        capture.begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        capture.end()
        return grey(colours(capture)[0])

    assert draw() == 76
    assert not imgui.style_changed(rule)                # the same answers: they are kept
    step[0] = 0.2
    assert draw() == 76                                 # not asked, so the answer of before
    asked = len(calls)
    assert not imgui.style_changed(rule)                # once a frame, and this frame has asked
    assert len(calls) == asked
    imgui.end()
    imgui.render()
    imgui.new_frame()
    imgui.begin('host')
    assert imgui.style_changed(rule) and draw() == 102  # another answer now: dropped, and asked as it draws
    assert not imgui.style_changed(lambda parent, delta: parent)    # a rule that was never asked


def test_a_rule_asked_before_the_answers_were_dropped_is_taken_to_answer_anew(frame):
    step = [0.1]

    def rule(parent, delta):
        return parent + delta + step[0]

    capture, flood = frame('reads'), frame('flood')
    capture.restyle(rule)

    def draw():
        capture.begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        capture.end()
        return grey(colours(capture)[0])

    assert draw() == 76
    flood.restyle(lambda parent, delta: parent + delta)
    flood.begin(100, 40)
    fill = imgui.get_window_draw_list().add_rect_filled
    for colour in range(65536 + 8):                     # more answers than are kept (rule_ask): all are dropped
        fill(0, 0, 10, 10, 0xFF000000 | colour)
    flood.end()
    step[0] = 0.2
    assert imgui.style_changed(rule)                    # nothing is left to compare: the views drawn with it run again
    assert draw() == 102


def test_a_rule_that_is_gone_takes_its_answers_with_it(frame):
    calls = {'gone': 0, 'stays': 0}

    def gone(parent, delta):
        calls['gone'] += 1
        return parent + delta + 0.1

    def stays(parent, delta):
        calls['stays'] += 1
        return parent + delta + 0.1

    captures = {}
    for rule in (gone, stays):
        captures[rule] = frame(rule.__name__)
        captures[rule].restyle(rule)

    def draw(rule):
        captures[rule].begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        captures[rule].end()
        return grey(colours(captures[rule])[0])

    assert draw(gone) == 76 and draw(stays) == 76
    asked = dict(calls)
    assert draw(gone) == 76 and draw(stays) == 76 and calls == asked    # answered once, then kept
    imgui.forget_style(id(gone))                        # the host: that rule was freed
    assert draw(gone) == 76 and calls['gone'] == 2 * asked['gone']      # its address is asked as a new rule
    assert draw(stays) == 76 and calls['stays'] == asked['stays']       # the others keep their answers
    imgui.forget_style(id(calls))                       # an address that was never a rule


def fill(capture, shade, left=0):
    capture.begin(100, 40)
    imgui.get_window_draw_list().add_rect_filled(left, 0, left + 40, 40, (shade, shade, shade))
    capture.end()
    return grey(colours(capture)[0])


def test_a_rule_is_given_the_arguments_it_names(frame):
    assert imgui.style_arguments() == ('parent', 'delta', 'kind', 'depth')
    assert imgui.style_arguments(lambda delta, parent: 0) == ('delta', 'parent')
    capture = frame('named')
    held = []                   # answers are kept by a rule's address: none is freed here
    held.append(lambda delta, parent: parent + 2 * delta)       # 0.2 on the ground, 0.06
    capture.restyle(held[-1])
    assert fill(capture, 0.2) == 87
    seen = []
    held.append(lambda parent: seen.append(('parent', parent)) or 0.4)
    capture.restyle(held[-1])
    assert fill(capture, 0.2) == 102 and seen[0] == ('parent', pytest.approx((0.06,) * 3, abs=1e-3))
    held.append(lambda delta: seen.append(('delta', delta)) or 0.4)
    capture.restyle(held[-1])
    assert fill(capture, 0.2) == 102 and seen[-1] == ('delta', pytest.approx((0.14,) * 3, abs=1e-3))
    held.append(lambda: 0.4)
    capture.restyle(held[-1])
    assert fill(capture, 0.2) == 102
    held.append(lambda parent, delta, lift=0.1: parent + delta + lift)  # a default is no argument
    capture.restyle(held[-1])
    assert fill(capture, 0.2) == 76
    held.append(lambda: 3.0)
    capture.restyle(step, radius=held[-1])
    assert fill(capture, 0.2) == 76
    capture.buffers()


def test_a_name_that_is_no_argument_is_refused(frame):
    with pytest.raises(TypeError, match='parent, delta'):
        imgui.style_arguments(lambda parent, width: parent)
    capture = frame('refused')
    with pytest.raises(TypeError, match='width'):
        capture.restyle(lambda parent, width: parent)
    with pytest.raises(TypeError, match='width'):
        capture.restyle(step, radius=lambda width: width)


def test_an_argument_a_rule_does_not_name_asks_it_nothing_new(frame):
    asked = []

    def rule(parent):
        asked.append(parent)
        return parent + 0.1

    capture = frame('masked')
    capture.restyle(rule)
    capture.begin(100, 40)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 40, 40, (0.2, 0.2, 0.2))
    draw.add_rect_filled(50, 0, 90, 40, (0.6, 0.6, 0.6))    # another delta on the same parent
    capture.end()
    assert len(asked) == 1                                  # the colour, once


def test_the_same_code_and_other_defaults_is_another_signature(frame):
    from types import FunctionType

    def rule(parent, delta):
        return parent + delta

    assert imgui.style_arguments(rule) == ('parent', 'delta')
    lifted = FunctionType(rule.__code__, globals(), argdefs=(0.1,))     # delta is a default now
    assert imgui.style_arguments(lifted) == ('parent',)


def test_a_rule_takes_its_arguments_by_position(frame):
    def named(*, parent):
        return parent

    with pytest.raises(TypeError, match='position'):
        imgui.style_arguments(named)
    assert imgui.style_arguments(lambda parent, *, lift=0.1: parent + lift) == ('parent',)


def test_a_rule_whose_code_is_replaced_is_asked_with_its_new_arguments(frame):
    def rule(delta, parent):
        return parent + delta

    def swapped(parent):
        return parent + 0.34

    capture = frame('swapped')
    capture.restyle(rule)
    assert fill(capture, 0.2) == 51
    rule.__code__ = swapped.__code__                    # as a hotswap does, the function stays
    imgui.end()
    imgui.render()
    imgui.new_frame()
    imgui.begin('host')
    assert imgui.style_changed(rule)                    # other arguments: its answers are dropped
    capture.restyle(rule)
    assert fill(capture, 0.2) == 102
    capture.buffers()


def channels(capture, written, rule):
    """The bytes a fill written as the grey `written` is drawn with under `rule`: (red, green, blue)."""
    capture.restyle(rule)
    capture.begin(100, 40)
    imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (written, written, written))
    capture.end()
    packed = colours(capture)[0]
    return packed & 0xFF, packed >> 8 & 0xFF, packed >> 16 & 0xFF


def test_a_colour_rule_answers_each_channel(frame):
    capture = frame('channels')
    held = [lambda: (0.4, 0.2, 0.1), lambda: (0.4, 0.2, 0.2)]      # channels are extended Rec. 2020
    wanted, flat = (channels(capture, 0.2, rule) for rule in held)
    assert wanted[0] > wanted[1] > wanted[2] and flat != wanted
    # parent and delta do the arithmetic, with a number, a bare tuple or each other.
    held.append(lambda parent, delta: (parent + delta) * (2.0, 1.0, 0.5))
    assert channels(capture, 0.2, held[-1]) == wanted
    held.append(lambda parent, delta: (0.4, None, parent[2] + delta[2]))        # None: that channel as written
    assert channels(capture, 0.2, held[-1]) == flat
    held.append(lambda parent, delta: [0.4, 0.2, 0.1])                          # any tuple or list of three
    assert channels(capture, 0.2, held[-1]) == wanted
    capture.buffers()
    held.append(lambda: (0.4, 0.2))
    channels(capture, 0.2, held[-1])
    with pytest.raises(TypeError, match='3 of them'):
        capture.buffers()


def test_a_radius_rule_answers_each_corner(frame):
    asked = []

    def radius(parent, delta):
        asked.append(parent + delta)
        return (8.0, 0.0, 8.0, 0.0)

    def drawn(rule):
        capture = frame(f'corner-{len(asked)}-{rule is None}')
        capture.restyle(step, radius=rule)
        capture.begin(100, 40)
        imgui.get_window_draw_list().add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        capture.end()
        return len(colours(capture))

    sharp, both, all_four = drawn(lambda: 0.0), drawn(radius), drawn(lambda: 8.0)
    assert asked == [(0.0, 0.0, 0.0, 0.0)] and type(asked[0]) is imgui.StyleValue
    assert sharp < both < all_four                          # two corners are round, two are sharp


def test_style_values_do_arithmetic_value_by_value():
    value, other = imgui.StyleValue((0.1, 0.2, 0.4)), imgui.StyleValue((0.1, 0.0, -0.1))
    near = lambda got, *wanted: type(got) is imgui.StyleValue and got == pytest.approx(wanted)
    assert near(value + other + 0.1, 0.3, 0.3, 0.4) and near(0.1 + value, 0.2, 0.3, 0.5)
    assert near(value * (1.0, 0.5, 2.0), 0.1, 0.1, 0.8) and near((1.0, 1.0, 1.0) - value, 0.9, 0.8, 0.6)
    assert near(value / 2, 0.05, 0.1, 0.2) and near(1 / value, 10.0, 5.0, 2.5)
    assert near(-other, -0.1, 0.0, 0.1) and near(abs(other), 0.1, 0.0, 0.1)
    assert near(value.clip(0.15), 0.15, 0.2, 0.4) and near(value.clip(high=(1.0, 0.1, 0.3)), 0.1, 0.1, 0.3)
    assert value and not imgui.StyleValue((0.0,) * 4) and value[1] == 0.2 and len(value) == 3
    numpy = pytest.importorskip('numpy')
    assert near(numpy.float32(1.0) - value, 0.9, 0.8, 0.6) and near(value * numpy.float64(2.0), 0.2, 0.4, 0.8)
    for wrong in (lambda: value + (1.0, 2.0), lambda: value + 'a', lambda: value / 0, lambda: value > 0.5):
        with pytest.raises((TypeError, ZeroDivisionError)):
            wrong()
