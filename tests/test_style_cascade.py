"""The margin of the fills a view draws (retained_capture.h: cascade): each is inset from the fill it
sits on and keeps its width while that one leaves room, what is drawn on it moves with it, and the
capture says where a layout position is drawn."""
import ctypes

import pytest

import meltygui_imgui as imgui

FOUR = (4.0, 4.0, 4.0, 4.0)
KINDS = imgui.style_level_kinds()
PROPERTIES = ('background', 'radius', 'outline', 'margin', 'font', 'weight', 'face', 'level')


def flags(**given):
    """Where each property steps (style_flags): a tuple of kind names, every kind when not given."""
    imgui.style_flags(*(sum(1 << KINDS.index(kind) for kind in given.get(name, KINDS)) for name in PROPERTIES))
GREY, DARK = (0.3, 0.3, 0.3), (0.1, 0.1, 0.1)
WIDE, TALL = 200.0, 100.0


@pytest.fixture
def frame():
    context = imgui.create_context()
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    io.fonts.get_tex_data_as_rgba32()
    imgui.set_style_curve(64.0, 16.0)
    imgui.forget_styles()
    flags()
    imgui.new_frame()
    imgui.begin('host')
    held = []
    try:
        yield lambda name: held.append(imgui.DrawCapture(name)) or held[-1]
    finally:
        for capture in held:
            capture.close()
        flags()
        imgui.end()
        imgui.render()
        imgui.destroy_context(context)


def run(capture, body):
    """One run of a view WIDE by TALL: what its body returned (vertex counts between its shapes)."""
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    seen = body()
    capture.end_view(True)
    return seen


def box(capture, first, last):
    """The bounds of the vertices `first` up to `last`."""
    data = capture.draw_list.vtx_buffer_data
    spots = [(ctypes.c_float.from_address(data + at * 20).value, ctypes.c_float.from_address(data + at * 20 + 4).value)
             for at in range(first, last)]
    return (min(x for x, _ in spots), min(y for _, y in spots), max(x for x, _ in spots), max(y for _, y in spots))


def boxes(extra=None):
    """A background, a box in it with a line of text, an outline and what `extra` draws on it, and
    a box under that one."""
    draw = imgui.get_window_draw_list()
    marks = [draw.vtx_buffer_size]
    drawn = extra or (lambda: None)
    for shape in (lambda: draw.add_rect_filled(0, 0, WIDE, TALL, DARK),
                  lambda: draw.add_rect_filled(10, 20, WIDE, 60, GREY),
                  lambda: draw.add_text(16, 24, 0xFFFFFFFF, 'key'),
                  lambda: draw.add_rect(10, 20, WIDE, 60, 0xFFFFFFFF),
                  drawn,
                  lambda: draw.add_rect_filled(10, 60, WIDE, 80, GREY),
                  lambda: draw.add_rect_filled(20, 90, 30, 96, 0x40FFFFFF)):
        shape()
        if shape is not drawn:      # what `extra` drew is no shape of its own here
            marks.append(draw.vtx_buffer_size)
    for top in (40, 64):            # an item on each box: a fill that holds one is a container
        imgui.set_cursor_screen_pos((16, top))
        imgui.dummy(10, 10)
    return marks


def test_a_view_without_a_margin_is_drawn_as_written(frame):
    capture = frame('plain')
    marks = run(capture, boxes)
    assert not capture.cascaded and capture.grown == 0
    assert box(capture, marks[1], marks[2]) == (10, 20, WIDE, 60)
    assert capture.remap(16, 24, 100, 10) == (16, 24, 100, 10)
    assert capture.unmap(16, 24) == (16, 24)


def test_a_fill_is_inset_from_the_fill_it_sits_on(frame):
    capture = frame('inset')
    capture.remargin(FOUR)
    marks = run(capture, boxes)
    assert capture.cascaded
    assert box(capture, marks[0], marks[1]) == (0, 0, WIDE, TALL)           # the view's own background
    assert box(capture, marks[1], marks[2]) == (14, 24, WIDE - 4, 64)       # 4 from each edge it was written at
    assert box(capture, marks[4], marks[5]) == (14, 72, WIDE - 4, 92)       # under the first: its 4 below, this one's above
    assert capture.grown == 16


def test_the_background_is_no_outline_of_a_panel_padded_alike(frame):
    """The view's own background keeps its rectangle, however evenly the one panel on it is padded."""
    for pad in (2, 8, 16):
        capture = frame(f'padded {pad}')
        capture.remargin(FOUR, True)

        def body():
            draw = imgui.get_window_draw_list()
            first = draw.vtx_buffer_size
            draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
            middle = draw.vtx_buffer_size
            draw.add_rect_filled(pad, pad, WIDE - pad, TALL - pad, GREY)
            imgui.set_cursor_screen_pos((pad + 4, pad + 4))
            imgui.dummy(10, 10)
            return first, middle

        first, middle = run(capture, body)
        assert box(capture, first, middle) == (0, 0, WIDE, TALL)
        assert box(capture, middle, middle + 4) == (pad + 4, pad + 4, min(WIDE - pad + 4, WIDE - 4), TALL - pad + 4)


def test_the_background_is_not_on_a_box_at_its_top_left(frame):
    """Nor does it move with a box that begins where it begins: a bar across the top, a column down the left."""
    for bar in ((0, 0, WIDE, 30), (0, 0, 60, TALL)):
        capture = frame(f'bar {bar[2]}')
        capture.remargin(FOUR, True)

        def body():
            draw = imgui.get_window_draw_list()
            first = draw.vtx_buffer_size
            draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
            middle = draw.vtx_buffer_size
            draw.add_rect_filled(*bar, GREY)
            imgui.set_cursor_screen_pos((8, 8))
            imgui.dummy(10, 10)
            return first, middle

        first, middle = run(capture, body)
        assert box(capture, first, middle) == (0, 0, WIDE, TALL)
        assert box(capture, middle, middle + 4) == (4, 4, min(bar[2] + 4, WIDE - 4), bar[3] + 4)


def test_what_is_drawn_on_a_fill_moves_with_it(frame):
    capture = frame('carried')
    marks = run(capture, boxes)
    text = box(capture, marks[2], marks[3])
    capture.remargin(FOUR)
    marks = run(capture, boxes)
    moved = box(capture, marks[2], marks[3])
    assert moved == (text[0] + 4, text[1] + 4, text[2] + 4, text[3] + 4)
    outline, fill = box(capture, marks[3], marks[4]), box(capture, marks[1], marks[2])
    assert all(abs(a - b) <= 1 for a, b in zip(outline, fill))             # an outline keeps to its fill
    assert box(capture, marks[5], marks[6]) == (20, 90 + 16, 30, 96 + 16)   # under both boxes: pushed by both


def test_a_view_called_on_a_fill_moves_with_it(frame):
    capture = frame('child')
    capture.remargin(FOUR)

    def body():
        first = []

        def image():        # on the box: a child's image and its clip are no level (add_child_image)
            draw = imgui.get_window_draw_list()
            first.append(draw.vtx_buffer_size)
            draw.add_child_image(7, 150, 30, 210, 50, 150, 30, 210, 50)

        boxes(image)
        return first[0]

    first = run(capture, body)
    assert box(capture, first, first + 4) == (154, 34, 214, 54)
    clip = [command.clip_rect for command in capture.draw_list.commands if command.clip_rect[0] > 0][0]
    assert tuple(clip) == (154, 34, WIDE - 4, 54)       # cut where the box it is on ends


def test_the_capture_says_where_a_layout_position_is_drawn(frame):
    capture = frame('asked')
    capture.remargin(FOUR)
    run(capture, boxes)
    assert capture.remap(16, 24, 100, 10) == (20, 28, 100, 10)
    assert capture.remap(150, 24, 60, 10) == (154, 28, 42, 10)      # no wider than the box it is on
    assert capture.remap(0, 90, 10, 5) == (0, 106, 10, 5)
    assert capture.unmap(20, 28) == (16, 24)
    assert capture.unmap(5, 106) == (5, 90)
    assert capture.unmap(12, 30) is None                            # in the margin of the box: on nothing


@pytest.mark.parametrize('frame_colour', [1.0, 0.5], ids=['opaque frame', 'see-through frame'])
def test_a_slider_is_one_level_for_the_pointer_and_its_grab_moves_nothing(frame, frame_colour):
    """A slider's grab is a box inside the slider, a level with a margin of its own that moves with
    the value. The pointer goes by the slider's level all the way across it and from its top to its
    bottom as drawn: on the grab, in the grab's margin and beside it, a point is on the slider, and
    along a row the same distance from where it is drawn."""
    capture = frame('slider')
    capture.remargin(FOUR)
    spans = []

    def body():
        for colour in (imgui.COLOR_FRAME_BACKGROUND, imgui.COLOR_FRAME_BACKGROUND_HOVERED, imgui.COLOR_FRAME_BACKGROUND_ACTIVE):
            imgui.push_style_color(colour, 0.3, 0.3, 0.3, frame_colour)
        imgui.push_style_color(imgui.COLOR_SLIDER_GRAB, 0.6, 0.6, 0.6, 1.0)
        imgui.push_item_width(150)
        first = imgui.get_window_draw_list().vtx_buffer_size
        imgui.slider_float('amount', 0.4, 0.0, 1.0)
        spans.append((first, imgui.get_window_draw_list().vtx_buffer_size))
        spans.append((imgui.get_item_rect_min(), imgui.get_item_rect_max()))
        imgui.pop_item_width()
        imgui.pop_style_color(4)

    run(capture, body)
    (first, last), (low, high) = spans
    left, top, right, bottom = box(capture, first, last)
    for row in (0.05, 0.3, 0.5, 0.7, 0.95):
        y = top + (bottom - top) * row
        shifts = set()
        for x in range(int(left) + 1, int(min(right, left + 150)) - 1):
            point = capture.unmap(x, y)
            assert point is not None and low[1] <= point[1] < high[1], (row, x, point)
            shifts.add((round(x - point[0], 3), round(y - point[1], 3)))
        assert len(shifts) == 1, (row, shifts)


def test_the_pointer_is_where_the_body_wrote_what_it_is_over(frame):
    capture = frame('pointed')
    capture.remargin(FOUR)
    run(capture, boxes)
    imgui.get_io().mouse_pos = (20, 28)

    def body():
        boxes()
        return tuple(imgui.get_mouse_pos())

    assert run(capture, body) == (16, 24)


def test_a_rule_is_asked_for_each_fill_with_the_margin_of_the_fill_under_it(frame):
    capture = frame('ruled')

    def rule(parent):
        return parent + 2.0

    capture.remargin(rule)                              # the view: 2, a box in it: 4, a box in that: 6

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(0, 10, WIDE, 80, GREY)
        draw.add_rect_filled(0, 30, WIDE, 60, DARK)
        imgui.set_cursor_screen_pos((20, 40))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (4, 14, WIDE - 4, 84 + 12)
    assert box(capture, first + 4, first + 8) == (10, 40, WIDE - 10, 70)


def test_a_fill_on_a_box_moves_with_it_and_takes_its_own_margin(frame):
    capture = frame('mark')
    capture.remargin(FOUR, True)        # the knob's margins make the boxes taller than the view

    def body():
        first = []

        def knob():
            draw = imgui.get_window_draw_list()
            first.append(draw.vtx_buffer_size)
            draw.add_rect_filled(100, 30, 120, 40, DARK)    # a knob on the first box: a level in it

        boxes(knob)
        return first[0]

    first = run(capture, body)
    assert box(capture, first, first + 4) == (108, 38, 128, 48)     # the box's 4 and its own, as wide as written


def test_the_frames_imgui_draws_are_no_containers(frame):
    capture = frame('widgets')
    capture.remargin(FOUR)
    run(capture, lambda: imgui.button('press'))
    assert not capture.cascaded and capture.grown == 0


def test_a_fill_drawn_over_an_item_holds_it(frame):
    capture = frame('after')
    capture.remargin(FOUR)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        imgui.set_cursor_screen_pos((16, 26))       # the item first, as a view called before its box is drawn
        imgui.dummy(10, 10)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, WIDE, 60, GREY)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (14, 24, WIDE - 4, 64)


def test_an_outline_keeps_to_its_fill_between_pixels(frame):
    capture = frame('between')
    capture.remargin(FOUR)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10.3, 20.6, 180.7, 60.2, GREY)
        middle = draw.vtx_buffer_size
        draw.add_rect(10.3, 20.6, 180.7, 60.2, 0xFFFFFFFF, 3.0)
        imgui.set_cursor_screen_pos((16, 30))
        imgui.dummy(10, 10)
        return first, middle, draw.vtx_buffer_size

    first, middle, last = run(capture, body)
    fill, outline = box(capture, first, middle), box(capture, middle, last)
    assert fill == pytest.approx((14.3, 24.6, 184.7, 64.2), abs=1e-4)
    assert all(abs(a - b) <= 1.5 for a, b in zip(outline, fill))


def filled():
    """A box that fills the view's height under a bar: its margin has no room in a view that neither wraps nor scrolls."""
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(0, 10, WIDE, TALL, GREY)
    imgui.set_cursor_screen_pos((16, 30))
    imgui.dummy(10, 10)
    return first


def test_a_margin_needs_room(frame):
    capture = frame('tight')
    capture.remargin(FOUR)
    first = run(capture, filled)
    assert not capture.cascaded and box(capture, first, first + 4) == (0, 10, WIDE, TALL)


def test_a_view_that_scrolls_has_room(frame):
    capture = frame('scrolls')
    capture.remargin(FOUR, True)
    first = run(capture, filled)
    assert capture.cascaded and box(capture, first, first + 4) == (4, 14, WIDE - 4, TALL + 4)
    assert capture.grown == 8



def test_what_a_view_that_scrolls_lays_out_itself_is_on_the_fill_it_is_drawn_on(frame):
    """Only the room of a child is laid out where it scrolls: a widget of the body is where it is drawn."""
    capture = frame('own')
    capture.remargin(FOUR, True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, WIDE, 60, GREY)
        imgui.set_cursor_screen_pos((16, 40))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert capture.cascaded and box(capture, first, first + 4) == (14, 24, WIDE - 4, 64)


def test_the_band_under_a_box_is_on_nothing(frame):
    capture = frame('band')
    capture.remargin(FOUR)
    run(capture, boxes)
    # The first box is drawn down to 64, the one under it from 72: between them is their margin.
    assert capture.unmap(5, 66) is None and capture.unmap(100, 70) is None
    assert capture.unmap(5, 106) == (5, 90)


def test_shapes_in_reordered_channels_keep_their_own_vertices(frame):
    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        draw.channels_split(2)
        draw.channels_set_current(1)
        draw.add_rect_filled(10, 20, WIDE, 60, GREY)
        first = draw.vtx_buffer_size
        draw.channels_set_current(0)
        draw.add_text(16, 24, 0xFFFFFFFF, 'key')
        last = draw.vtx_buffer_size
        draw.channels_merge()
        imgui.set_cursor_screen_pos((16, 40))
        imgui.dummy(10, 10)
        return first, last

    plain = frame('channels plain')
    written = box(plain, *run(plain, body))
    capture = frame('channels')
    capture.remargin(FOUR)
    moved = box(capture, *run(capture, body))
    assert moved == (written[0] + 4, written[1] + 4, written[2] + 4, written[3] + 4)


def test_a_thick_outline_keeps_to_its_fill(frame):
    capture = frame('thick')
    capture.remargin(FOUR)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        draw.add_rect_filled(10, 20, 180, 60, GREY)
        first = draw.vtx_buffer_size
        draw.add_rect(10, 20, 180, 60, 0xFFFFFFFF, 0.0, 0, 8.0)
        imgui.set_cursor_screen_pos((16, 30))
        imgui.dummy(10, 10)
        return first, draw.vtx_buffer_size

    outline = box(capture, *run(capture, body))
    assert all(abs(a - b) <= 5 for a, b in zip(outline, (14, 24, 184, 64)))


def test_a_glyph_on_a_box_its_own_size_keeps_its_size(frame):
    """A glyph is no fill's rectangle and no outline: on a box that hugs it, it moves with the box as large as written."""
    def glyph():
        draw = imgui.get_window_draw_list()
        first = draw.vtx_buffer_size
        draw.add_text(40, 40, 0xFFFFFFFF, 'W')
        return first, draw.vtx_buffer_size

    plain = frame('glyph plain')
    written = box(plain, *run(plain, glyph))
    for hug in (1, 2, 3):
        capture = frame(f'glyph {hug}')
        capture.remargin(FOUR, True)

        def body():
            draw = imgui.get_window_draw_list()
            draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
            draw.add_rect_filled(written[0] - hug, written[1] - hug, written[2] + hug, written[3] + hug, GREY)     # an icon's box
            imgui.set_cursor_screen_pos((written[0], written[1]))
            imgui.dummy(4, 4)
            return glyph()

        drawn = box(capture, *run(capture, body))
        assert (drawn[2] - drawn[0], drawn[3] - drawn[1]) == (written[2] - written[0], written[3] - written[1])
        assert drawn[1] == written[1] + 4       # down with the box


def test_a_box_far_from_the_far_edge_keeps_its_width(frame):
    capture = frame('narrow')
    capture.remargin(FOUR)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        draw.add_rect_filled(0, 10, WIDE, 70, GREY)         # a box across the view: 4 in from each side
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, 60, 50, DARK)          # a narrow one on it, far from its right edge
        imgui.set_cursor_screen_pos((16, 30))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (18, 28, 68, 58)


def test_a_margin_wider_than_the_room_left_leaves_the_box_its_least_width(frame):
    capture = frame('squeezed')
    capture.remargin((30.0, 4.0, 30.0, 4.0))

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(150, 20, 175, 60, GREY)        # 50 from the view's right edge: less than its margins
        imgui.set_cursor_screen_pos((156, 30))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    left, _, right, _ = box(capture, first, first + 4)
    assert right - left == pytest.approx(4.0) and 150 <= left and right <= WIDE


def test_a_point_beside_two_close_boxes_is_found_again(frame):
    capture = frame('inverse')
    capture.remargin((20.0, 20.0, 20.0, 20.0), True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        for top, bottom in ((20, 60), (66, 75)):
            draw.add_rect_filled(10, top, 100, bottom, GREY)
            imgui.set_cursor_screen_pos((16, top + 2))
            imgui.dummy(4, 4)

    run(capture, body)
    drawn = capture.remap(190, 65, 5, 4)
    assert drawn == (190, 105, 5, 4)                    # under the first box, beside the second
    assert capture.unmap(drawn[0], drawn[1]) == (190, 65)
    for y in (0, 19, 61, 65, 80, 99):                   # each layout point outside the boxes is found again
        x, down = capture.remap(190, y, 1, 1)[:2]
        assert capture.unmap(x, down) == (190, y)


def test_a_clip_moves_with_what_is_drawn_in_it(frame):
    capture = frame('clipped')
    capture.remargin(FOUR)
    flags(margin=tuple(kind for kind in KINDS if kind != 'clip'))     # a clip takes no margin of its own

    def body():
        def label():        # a row's label: the clip begins left of the box the text is on
            draw = imgui.get_window_draw_list()
            draw.push_clip_rect(0, 24, 90, 50, True)
            draw.add_text(16, 26, 0xFFFFFFFF, 'label')
            draw.pop_clip_rect()

        boxes(label)

    run(capture, body)
    clip = [command.clip_rect for command in capture.draw_list.commands if command.clip_rect[2] < WIDE][0]
    assert tuple(clip) == (4, 28, 94, 54)


def test_a_point_on_the_edge_of_a_box_is_found_again(frame):
    capture = frame('edge')
    capture.remargin(FOUR)
    run(capture, boxes)
    # Within a pixel left of or above a box counts as on it (STYLE_EDGE), drawn and read back alike.
    assert capture.remap(9.5, 30, 1, 1) == (13.5, 34, 1, 1)
    assert capture.unmap(13.5, 34) == (9.5, 30)
    assert capture.remap(50, 19.5, 1, 1)[:2] == (54, 23.5)
    assert capture.unmap(54, 23.5) == (50, 19.5)


# Which elements take a margin is the rule's to say: it names `kind`, the kinds of the level it is
# asked for as a frozenset (style_level_kinds), and `depth`, and answers None for one that is no
# element of the margin. The flags say which kinds it is asked for at all (style_flags).
def test_a_rule_is_told_the_kind_of_what_it_is_asked_for(frame):
    capture = frame('kinds')
    seen = set()

    def rule(parent, kind):
        seen.add(kind)
        return 0.0

    capture.remargin(rule)
    run(capture, knob(None)[0])
    assert seen == {frozenset({'view'}), frozenset({'background'}), frozenset({'id', 'background'})}


def test_a_rule_that_draws_while_it_is_asked_leaves_the_box_its_margin(frame):
    capture = frame('draws')
    drew = []

    def rule(kind):
        if 'background' in kind and not drew:           # asked as the run ends (cascade)
            drew.append(kind)
            draw = imgui.get_window_draw_list()
            for at in range(8):                         # each fill a level more: the run's levels are moved in memory
                draw.add_rect_filled(300 + at * 12, 300, 310 + at * 12, 310, GREY)
        return 10.0 if 'background' in kind else 4.0

    capture.remargin(rule, True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, WIDE, 60, GREY)
        imgui.set_cursor_screen_pos((16, 40))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert drew and box(capture, first, first + 4) == (20, 30, 190, 70)     # the box's own 10, not the view's 4


def test_a_fill_that_holds_nothing_takes_the_margin_a_rule_gives_it(frame):
    capture = frame('rect')
    capture.remargin(lambda kind: 4.0 if kind == {'background'} else None)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(20, 20, 100, 40, GREY)
        draw.add_rect_filled(20, 50, 100, 60, GREY)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (24, 24, 104, 44)
    assert box(capture, first + 4, first + 8) == (24, 62, 104, 72)     # under the first one's margins, and its own


def knob(answer):
    """A view of margin 3 with a box (`answer` is the rule's for it) and a knob in an ID on that:
    the knob's first vertex."""
    def body():
        first = []

        def knob():
            draw = imgui.get_window_draw_list()
            imgui.push_id('knob')
            first.append(draw.vtx_buffer_size)
            draw.add_rect_filled(100, 30, 120, 40, DARK)
            imgui.pop_id()

        boxes(knob)
        return first[0]
    return body, lambda parent, kind: 3.0 if kind == {'view'} else answer if kind == {'background'} else parent + 1.0


def test_none_is_no_element_and_what_is_on_it_sees_the_margin_around(frame):
    capture = frame('none')
    body, rule = knob(None)
    capture.remargin(rule)
    first = run(capture, body)
    assert box(capture, first, first + 4) == (104, 34, 124, 44)        # the view's 3 and 1


def test_zero_is_a_level_with_no_room(frame):
    capture = frame('zero')
    body, rule = knob(0.0)
    capture.remargin(rule)
    first = run(capture, body)
    assert box(capture, first, first + 4) == (101, 31, 121, 41)        # the box's 0 and 1


@pytest.mark.parametrize('endless', [float('inf'), 1e39])
def test_an_answer_that_is_no_number_is_none(frame, endless):
    """inf, or more than a float holds: the margin is not taken, and nothing is drawn elsewhere."""
    drawn = []
    for answer in (None, endless):
        capture = frame(f'answers {answer}')
        capture.remargin(lambda: answer, True)
        capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
        boxes()
        size = capture.end_view(True)[:2]
        draw = capture.draw_list
        drawn.append((size, capture.grown, ctypes.string_at(draw.vtx_buffer_data, draw.vtx_buffer_size * 20)))
    assert drawn[0] == drawn[1]


def test_a_rule_is_told_how_many_margins_are_around(frame):
    capture = frame('depth')
    capture.remargin(lambda kind, depth: 6.0 if 'background' in kind and depth < 1 else None)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, 200, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(0, 10, WIDE, 80, GREY)
        draw.add_rect_filled(0, 30, WIDE, 60, DARK)
        imgui.set_cursor_screen_pos((20, 40))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (6, 16, WIDE - 6, 86)
    assert box(capture, first + 4, first + 8) == (6, 36, WIDE - 6, 66)     # on the box, with no margin of its own: it ends where the box ends


def test_a_thin_fill_is_a_mark(frame):
    capture = frame('line')
    seen = set()

    def rule(kind):
        seen.add(kind)
        return 4.0 if 'background' in kind else None

    capture.remargin(rule)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, 190, 22, GREY)
        draw.add_rect_filled(10, 30, 190, 50, GREY)
        return first

    first = run(capture, body)
    assert seen == {frozenset({'view'}), frozenset({'background'})}
    assert box(capture, first, first + 4) == (10, 20, 190, 22)         # thinner than STYLE_LEAST: a mark on the view
    assert box(capture, first + 4, first + 8) == (14, 34, 194, 54)


def test_a_rule_that_names_no_kind_is_asked_for_views_and_boxes_only(frame):
    capture = frame('plain')
    asked = []

    def rule(parent):
        asked.append(parent)
        return parent + 2.0

    capture.remargin(rule)
    run(capture, boxes)
    assert sorted(set(asked)) == [0.0, 2.0]             # the view, and the boxes on it
    assert imgui.style_arguments(lambda parent, kind, depth: 0.0) == ('parent', 'kind', 'depth')


def test_a_pushed_rule_is_kept_until_the_run_has_asked_it(frame):
    capture = frame('pushed')
    capture.remargin(FOUR, True)
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    capture.margins(lambda kind: 4.0 if kind == {'background'} else None)     # nothing else is asked for it
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, TALL, DARK)        # the view's own box
    first = draw.vtx_buffer_size
    draw.add_rect_filled(20, 20, 120, 40, GREY)
    capture.margins(None)
    capture.end_view(True)
    assert box(capture, first, first + 4) == (24, 24, 124, 44)


def test_a_margin_replaced_in_a_run_is_kept_until_the_run_has_asked_it(frame):
    from sys import getrefcount
    capture = frame('replaced')
    asked = []

    def rule(parent, kind):
        asked.append(kind)
        return parent + 4.0

    capture.remargin(rule, True)
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    held = getrefcount(rule)                            # the capture holds it, and this test
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(10, 20, WIDE, 60, GREY)        # written under the rule: asked as the run ends
    imgui.set_cursor_screen_pos((16, 40))
    imgui.dummy(10, 10)
    capture.remargin(None)                              # the margin of the runs from now on
    kept = getrefcount(rule)
    capture.end_view(True)
    assert kept == held                                 # the run's fills borrowed it: it is not freed under them
    assert asked == [frozenset({'view'})] * 4 + [frozenset({'background'})] * 4
    assert box(capture, first, first + 4) == (18, 28, 192, 68)
    run(capture, lambda: None)
    assert getrefcount(rule) == held - 1                # let go as the next run begins


def test_a_refused_begin_leaves_the_run_its_rules(frame):
    capture = frame('refused')
    capture.remargin(FOUR, True)
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    capture.margins(lambda kind: 4.0 if kind == {'background'} else None)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(20, 20, 120, 40, GREY)
    capture.margins(None)
    with pytest.raises(RuntimeError, match='Recursive'):
        capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    capture.end_view(True)
    assert box(capture, first, first + 4) == (24, 24, 124, 44)


def test_what_is_on_a_box_ends_where_the_box_ends(frame):
    capture = frame('ends')
    capture.remargin(FOUR, True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, 200, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(0, 10, WIDE, 80, GREY)                 # a box
        draw.add_rect_filled(0, 30, WIDE, 32, 0xFFFFFFFF)           # a line across it
        draw.add_rect_filled(0, 40, WIDE, 60, 0x80FFFFFF)           # a see-through fill across it
        draw.add_rect_filled(100, 62, 120, 72, DARK)                # a knob inside it: a level with its own margin
        imgui.set_cursor_screen_pos((20, 12))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (4, 14, WIDE - 4, 92)         # 8 taller for the knob's margins
    assert box(capture, first + 4, first + 8) == (4, 34, WIDE - 4, 36)
    assert box(capture, first + 8, first + 12) == (4, 44, WIDE - 4, 64)
    assert box(capture, first + 12, first + 16) == (108, 70, 128, 80)
    assert capture.remap(0, 40, WIDE, 10) == (4.0, 44.0, WIDE - 8, 10)   # a view called on the fill is no wider


def test_a_fill_on_a_fill_on_a_box_ends_where_the_box_ends(frame):
    capture = frame('deep')
    capture.remargin(lambda kind, depth: 6.0 if 'background' in kind and depth < 1 else 0.0 if 'background' in kind else None, True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, 200, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(0, 10, WIDE, 90, GREY)
        draw.add_rect_filled(0, 30, WIDE, 80, DARK)                 # a level with no room
        draw.add_rect_filled(0, 50, WIDE, 70, GREY)                 # and one on that
        imgui.set_cursor_screen_pos((20, 55))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first + 4, first + 8) == (6, 36, WIDE - 6, 86)
    assert box(capture, first + 8, first + 12) == (6, 56, WIDE - 6, 76)


def test_the_clip_around_a_box_is_its_drawn_rectangle(frame):
    """A clip pushed around a box and what is on it (a nested dict's scope) grows with the box: the
    rows its margins push down stay in it."""
    capture = frame('scope')
    capture.remargin(FOUR, True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        draw.push_clip_rect(10, 20, WIDE, 80, True)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, WIDE, 80, GREY)
        for top in (24, 44, 64):            # three rows, each a box with an item: each pushes the next down
            draw.add_rect_filled(20, top, 120, top + 12, DARK)
            imgui.set_cursor_screen_pos((24, top + 2))
            imgui.dummy(4, 4)
        last = draw.vtx_buffer_size
        draw.pop_clip_rect()
        return first, last

    first, last = run(capture, body)
    fill, row = box(capture, first, first + 4), box(capture, last - 4, last)
    clips = {tuple(command.clip_rect) for command in capture.draw_list.commands if command.elem_count}
    scope = [clip for clip in clips if clip[1] > 0]
    assert scope == [fill] and row[3] <= fill[3]


def test_a_box_in_the_part_its_parent_lost_ends_with_the_parent(frame):
    capture = frame('lost')
    capture.remargin((30.0, 4.0, 30.0, 4.0), True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, 200, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 10, WIDE - 10, 90, GREY)           # drawn from 40 to the view's edge less 30
        draw.add_rect_filled(WIDE - 25, 30, WIDE - 15, 60, DARK)    # written right of where its parent ends now
        imgui.set_cursor_screen_pos((WIDE - 24, 35))
        imgui.dummy(4, 4)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4)[::2] == (40, WIDE - 30)
    assert max(box(capture, first + 4, first + 8)[::2]) <= WIDE - 30


# Boxes beside each other share a push: what is under several is as far down as the furthest of
# them takes it, a row of them counts once.
def cards(*spans):
    """A background, a box per span `(left, top, right, bottom)` with an item on it, and a mark
    under them all: the vertex count before each box and around the mark."""
    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        marks = []
        for left, top, right, bottom in spans:
            marks.append(draw.vtx_buffer_size)
            draw.add_rect_filled(left, top, right, bottom, GREY)
            imgui.set_cursor_screen_pos((left + 4, top + 4))
            imgui.dummy(4, 4)
        marks.append(draw.vtx_buffer_size)
        draw.add_rect_filled(20, 90, 30, 96, 0x40FFFFFF)
        return marks
    return body


def test_boxes_beside_each_other_push_what_is_under_them_once(frame):
    capture = frame('beside')
    capture.remargin(FOUR, True)
    left, right, mark = run(capture, cards((0, 20, 96, 60), (104, 20, WIDE, 60)))
    assert box(capture, left, left + 4) == (4, 24, 100, 64)
    assert box(capture, right, right + 4) == (108, 24, WIDE - 4, 64)
    assert box(capture, mark, mark + 4) == (20, 98, 30, 104)            # the row's 4 above and 4 below, once
    assert capture.grown == 8


def test_the_box_that_grows_most_pushes_what_is_under_a_row(frame):
    capture = frame('uneven')
    capture.remargin(FOUR, True)
    left, inner, right, mark = run(capture, cards((0, 20, 96, 60), (10, 30, 90, 50), (104, 20, WIDE, 60)))
    assert box(capture, inner, inner + 4) == (18, 38, 96, 58)           # a box on the left one, cut at its right margin
    assert box(capture, left, left + 4) == (4, 24, 100, 72)             # which is 8 taller for it
    assert box(capture, right, right + 4) == (108, 24, WIDE - 4, 64)    # the one beside it keeps its height
    assert box(capture, mark, mark + 4) == (20, 106, 30, 112)           # under both: the 16 of the taller
    assert capture.grown == 16


def test_a_box_under_one_of_two_is_pushed_by_that_one(frame):
    capture = frame('stacked')
    capture.remargin(FOUR, True)
    first, tall, second, mark = run(capture, cards((0, 10, 96, 40), (104, 10, WIDE, 80), (0, 44, 96, 70)))
    assert box(capture, first, first + 4) == (4, 14, 100, 44)
    assert box(capture, tall, tall + 4) == (108, 14, WIDE - 4, 84)
    assert box(capture, second, second + 4) == (4, 56, 100, 82)         # under the first: its 8, and 4 of its own
    assert box(capture, mark, mark + 4) == (20, 106, 30, 112)           # the two on the left reach further than the tall one
    assert capture.grown == 16


def test_a_point_beside_a_row_of_boxes_is_found_again(frame):
    capture = frame('row')
    capture.remargin(FOUR, True)
    run(capture, cards((0, 20, 96, 60), (104, 20, WIDE, 60)))
    assert capture.remap(100, 61, 1, 1)[:2] == (100, 69)                # under the row: one push
    for y in (0, 19, 30, 59, 61, 80, 99):                               # between the boxes and under them
        x, down = capture.remap(100, y, 1, 1)[:2]
        assert capture.unmap(x, down) == (100, y)
    assert capture.unmap(100, 66) is None                               # the row's margin: on nothing
    assert capture.unmap(50, 30) == (46, 26) and capture.unmap(150, 30) == (146, 26)
