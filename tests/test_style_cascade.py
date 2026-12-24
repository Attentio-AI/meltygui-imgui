"""The margin of the fills a view draws (retained_capture.h: cascade): each is inset from the fill it
sits on, what is drawn on it moves with it, and the capture says where a layout position is drawn."""
import ctypes

import pytest

import meltygui_imgui as imgui

FOUR = (4.0, 4.0, 4.0, 4.0)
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


def boxes():
    """A background, a box in it with a line of text and an outline, and a box under that one."""
    draw = imgui.get_window_draw_list()
    marks = [draw.vtx_buffer_size]
    for shape in (lambda: draw.add_rect_filled(0, 0, WIDE, TALL, DARK),
                  lambda: draw.add_rect_filled(10, 20, WIDE, 60, GREY),
                  lambda: draw.add_text(16, 24, 0xFFFFFFFF, 'key'),
                  lambda: draw.add_rect(10, 20, WIDE, 60, 0xFFFFFFFF),
                  lambda: draw.add_rect_filled(10, 60, WIDE, 80, GREY),
                  lambda: draw.add_rect_filled(20, 90, 30, 96, 0x40FFFFFF)):
        shape()
        marks.append(draw.vtx_buffer_size)
    for top in (40, 64):            # an item on each box: a fill that holds one is a container
        imgui.set_cursor_screen_pos((16, top))
        imgui.dummy(10, 10)
    return marks


def test_literal_clip_identifies_the_live_push_after_an_equal_clip_pops(frame):
    capture = frame('coincident')

    def paint():
        imgui.core._clip_stack(capture, lambda index, parent, rect, outer: rect)
        current = imgui.core._clip_current
        path = [current()]
        for _ in range(2):
            imgui.push_clip_rect(12, 10, 135, 80, True)
            path.append(current())
        for _ in range(2):
            imgui.pop_clip_rect()
            path.append(current())
        return path

    assert run(capture, paint) == [-1, 0, 1, 0, -1]


def test_literal_clip_keeps_origin_when_cropped_and_insets_coincident_sides(frame):
    capture = frame('stack')

    def project(index, parent, rect, outer):
        return (-10, 10, 195, 94) if parent < 0 else (20, 16, 80, 70)

    def paint():
        imgui.core._clip_stack(capture, project)
        draw = imgui.get_window_draw_list()
        draw.push_clip_rect(10, 10, WIDE, TALL, False)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(25, 20, 35, 30, GREY)
        draw.push_clip_rect(40, 16, 100, 70, True)
        draw.add_rect_filled(42, 20, 52, 30, DARK)
        draw.pop_clip_rect()
        draw.pop_clip_rect()
        imgui.core._clip_stack(capture, None)
        return first

    first = run(capture, paint)
    assert box(capture, first, first+4) == (5, 20, 15, 30)
    assert box(capture, first+4, first+8) == (22, 20, 32, 30)
    assert tuple(capture.draw_list.commands[0].clip_rect) == (0, 10, 195, 94)


def test_literal_clip_encloses_nested_pushes_without_moving_their_origins(frame):
    capture = frame('contain')

    def paint():
        imgui.core._clip_stack(capture, lambda i, parent, rect, outer: rect)
        draw = imgui.get_window_draw_list()
        imgui.push_clip_rect(40, 30, 120, 70, True)
        draw.add_rect_filled(0, 0, WIDE, TALL, GREY)
        draw.push_clip_rect(50, 15, 105, 85, True)
        draw.add_rect_filled(50, 15, 105, 85, DARK)
        draw.push_clip_rect(8, 22, 162, 60, True)
        draw.add_rect_filled(8, 22, 162, 60, GREY)
        draw.pop_clip_rect()
        draw.pop_clip_rect()
        imgui.pop_clip_rect()

    run(capture, paint)
    commands = [tuple(row.clip_rect) for row in capture.draw_list.commands if row.elem_count]
    assert commands[:3] == [(8, 15, 162, 85), (8, 15, 162, 85), (8, 22, 162, 60)]


def test_literal_clip_error_restores_the_clip_stack(frame):
    capture = frame('recovery')

    def bad(*args):
        raise ValueError('bad clip')

    def paint():
        imgui.core._clip_stack(capture, bad)
        with pytest.raises(ValueError, match='bad clip'):
            imgui.push_clip_rect(10, 10, 160, 90, True)
        imgui.core._clip_stack(capture, None)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(1, 1, 4, 4, GREY)

    run(capture, paint)
    assert tuple(capture.draw_list.commands[0].clip_rect) == (0, 0, WIDE, TALL)


def test_literal_clip_crops_both_hit_dimensions(frame):
    capture = frame('limits')

    def paint():
        imgui.core._clip_stack(capture, lambda *args: (13, 14, 188, 86))
        imgui.push_clip_rect(10, 10, WIDE, TALL, True)
        imgui.set_cursor_screen_pos((140, 60))
        imgui.invisible_button('target', 60, 40)
        imgui.pop_clip_rect()

    run(capture, paint)
    assert capture.remap(140, 60, 60, 40) == (143, 64, 45, 22)


def test_a_view_without_a_margin_is_drawn_as_written(frame):
    capture = frame('plain')
    marks = run(capture, boxes)
    assert box(capture, marks[1], marks[2]) == (10, 20, WIDE, 60)


@pytest.mark.style_internal
def test_a_view_without_a_margin_is_drawn_as_written_internal(frame):
    capture = frame('plain')
    run(capture, boxes)
    assert not capture.cascaded and capture.grown == 0
    assert capture.remap(16, 24, 100, 10) == (16, 24, 100, 10)
    assert capture.unmap(16, 24) == (16, 24)


def test_a_fill_is_inset_from_the_fill_it_sits_on(frame):
    capture = frame('inset')
    capture.remargin(FOUR)
    marks = run(capture, boxes)
    assert box(capture, marks[0], marks[1]) == (0, 0, WIDE, TALL)           # the view's own background
    assert box(capture, marks[1], marks[2]) == (14, 24, WIDE - 4, 64)       # 4 from each edge it was written at
    assert box(capture, marks[4], marks[5]) == (14, 72, WIDE - 4, 92)       # under the first: its 4 below, this one's above
    assert box(capture, marks[5], marks[6]) == (20, 106, 30, 112)           # under both: pushed by both


@pytest.mark.style_internal
def test_a_fill_is_inset_from_the_fill_it_sits_on_internal(frame):
    capture = frame('inset')
    capture.remargin(FOUR)
    run(capture, boxes)
    assert capture.cascaded and capture.grown == 16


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
        assert box(capture, middle, middle + 4) == (pad + 4, pad + 4, WIDE - pad - 4, TALL - pad + 4)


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
        assert box(capture, middle, middle + 4) == (4, 4, bar[2] - 4, bar[3] + 4)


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
        boxes()
        draw = imgui.get_window_draw_list()
        first = draw.vtx_buffer_size
        draw.push_clip_rect(150, 30, 210, 50, True)
        draw.add_image(7, (150, 30), (210, 50))
        draw.pop_clip_rect()
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (154, 34, 214, 54)
    clip = [command.clip_rect for command in capture.draw_list.commands if command.clip_rect[0] > 0][0]
    assert tuple(clip) == (154, 34, WIDE - 4, 54)       # cut where the box it is on ends


@pytest.mark.style_internal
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


def test_a_fill_that_holds_no_item_is_a_mark(frame):
    capture = frame('mark')
    capture.remargin(FOUR)

    def body():
        marks = boxes()
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(100, 30, 120, 40, DARK)        # a knob on the first box
        return marks[-1]

    first = run(capture, body)
    assert box(capture, first, first + 4) == (104, 34, 124, 44)     # moved with the box, as large as written


@pytest.mark.style_internal
def test_the_frames_imgui_draws_are_no_containers(frame):
    capture = frame('widgets')
    capture.remargin(FOUR)
    run(capture, lambda: imgui.button('press'))
    assert not capture.cascaded and capture.grown == 0


def decoration(frame, other_box):
    """A 610 by 166 child under a signed margin and a 20 px mark drawn after it on its corner, and with
    `other_box` a box holding a child of its own: the capture, where the child's image begins, the draw list."""
    capture = frame('decoration')
    capture.remargin((-22, -4, 13, 6))
    capture.begin_view(800, 300, 0, 0, b'root')
    draw = imgui.get_window_draw_list()
    first = draw.vtx_buffer_size
    draw.push_clip_rect(0, 0, 610, 166, True)
    draw.add_image(7, (0, 0), (610, 166))
    draw.pop_clip_rect()
    imgui.set_cursor_screen_pos((0, 0))
    imgui.child_dummy(610, 166)
    draw.add_rect_filled(0, 0, 20, 20, (1., 0., 0.))
    if other_box:
        # Keep placement active so remap has to choose a fill independently.
        draw.add_rect_filled(640, 40, 760, 90, GREY)
        imgui.set_cursor_screen_pos((650, 45))
        imgui.child_dummy(40, 20)
    capture.end_view(True)
    return capture, first, draw


@pytest.mark.parametrize('other_box', [False, True])
def test_later_decoration_cannot_own_a_larger_child(frame, other_box):
    capture, first, draw = decoration(frame, other_box)
    assert box(capture, first, first + 4) == (0, 0, 610, 166)
    assert (0, 0, 610, 166) in [tuple(cmd.clip_rect) for cmd in draw.commands]
    assert box(capture, first + 4, first + 8) == (0, 0, 20, 20)


@pytest.mark.style_internal
@pytest.mark.parametrize('other_box', [False, True])
def test_later_decoration_cannot_own_a_larger_child_internal(frame, other_box):
    capture, _, _ = decoration(frame, other_box)
    assert capture.remap(0, 0, 610, 166) == (0, 0, 610, 166)
    assert capture.cascaded == other_box
    if other_box:
        assert capture.remap(650, 45, 40, 20) == (628, 41, 40, 20)


def separate(frame):
    """A fill in a child window under a constant colour and a signed margin, and an item of the parent
    over it: the capture and where the fill begins."""
    capture = frame('separate')
    capture.restyle(lambda: (0.6, 0.6, 0.6, 1.0))
    capture.remargin((-22, -4, 13, 6))
    capture.begin_view(240, 180, 0, 0, b'panel')
    imgui.set_cursor_screen_pos((0, 0))
    imgui.begin_child('guest', 200, 120, False)
    draw = imgui.get_window_draw_list()
    first = draw.vtx_buffer_size
    draw.add_rect_filled(20, 20, 160, 80, GREY)
    imgui.end_child()
    imgui.set_cursor_screen_pos((27, 40))
    imgui.dummy(80, 20)
    capture.end_view(True)
    return capture, first


def test_child_list_keeps_style_without_claiming_parent_items(frame):
    capture, first = separate(frame)
    child = capture.draw_lists[-1]
    vertex = child.vtx_buffer_data + first * 20
    assert tuple((ctypes.c_float * 2).from_address(vertex)) == (20, 20)
    assert ctypes.c_uint32.from_address(vertex + 16).value & 0xffffff == 0x999999


@pytest.mark.style_internal
def test_child_list_keeps_style_without_claiming_parent_items_internal(frame):
    capture, _ = separate(frame)
    assert not capture.cascaded
    assert capture.remap(27, 40, 80, 20) == (27, 40, 80, 20)


@pytest.mark.parametrize("child", [False, True])
@pytest.mark.parametrize("right", [22, -5])
def test_shared_right_edge_is_charged_once(frame, child, right):
    capture = frame('list')
    capture.remargin((0, 0, right, 0))
    capture.begin_view(300, 220, 0, 0, b'host')
    if child:
        imgui.begin_child('items', 280, 200, False)
    dl = imgui.get_window_draw_list()
    marks = []
    for y in (12, 82):
        dl.add_rect_filled(10, y+4, 55, y+50, GREY)
        dl.add_text(22, y+13, 0xFFFFFFFF, 'A')
        marks.append(dl.vtx_buffer_size)
        dl.add_rect_filled(70, y, 260, y+54, DARK)
        dl.add_text(80, y+7, 0xFFFFFFFF, 'Title')
        marks.append(dl.vtx_buffer_size)
        dl.add_rect_filled(78, y+25, 260, y+49, GREY)
        dl.add_text(85, y+29, 0xFFFFFFFF, 'Project')
    if child:
        imgui.end_child()
    capture.end_view(True)
    data = capture.draw_lists[-1].vtx_buffer_data
    assert [ctypes.c_float.from_address(data + (i+2)*20).value for i in marks] == [260-right]*4


@pytest.mark.parametrize("panel", [False, True])
@pytest.mark.parametrize("right", [13, 21])
def test_vertical_row_spacing_keeps_the_same_horizontal_groups(frame, right, panel):
    """A 54 px tile every 60 px overlaps its neighbour at a top margin of -9."""
    capture = frame('projects')
    texture = object()

    def render(top):
        capture.remargin((0, top, right, 0))
        capture.begin_view(400, 480, 0, 0, b'host')
        imgui.set_cursor_screen_pos((0, 0))
        imgui.begin_child('items', 380, 450)
        draw = imgui.get_window_draw_list()
        x, start = imgui.get_cursor_screen_pos()
        if panel:
            draw.add_rect_filled(x, start, x+345, start+310, DARK)
        marks = []
        for i in range(5):
            x, y = imgui.get_cursor_screen_pos()
            imgui.invisible_button(str(i), 350, 56)
            marks.append(draw.vtx_buffer_size)
            draw.add_rect_filled(x+6, y+4, x+50, y+48, GREY)
            draw.add_image(texture, (x+9, y+7), (x+47, y+45))
            draw.add_rect_filled(x+62, y, x+336, y+54, GREY)
            draw.add_text(x+72, y+7, 0xFFFFFFFF, 'Title')
            draw.add_text(x+72, y+30, 0xFFFFFFFF, 'Project')
        imgui.end_child()
        capture.end_view(True)
        data = capture.draw_lists[-1].vtx_buffer_data
        def coord(i, axis=0):
            return ctypes.c_float.from_address(data + i*20 + axis*4).value
        # Three quads per row: icon plate, its image and conversation card.
        edges = [(coord(i), coord(i+2), coord(i+4), coord(i+6), coord(i+8), coord(i+10))
                 for i in marks]
        assert coord(marks[1], 1) - coord(marks[0], 1) == 60 + top
        return edges

    original = render(0)
    assert render(-9) == original
    assert render(12) == original
    assert render(0) == original


def test_each_edge_keeps_its_own_margin_depth(frame):
    capture = frame('depth')
    capture.remargin(lambda depth: (0, 3, 5, 7, 9)[min(4, int(depth))])
    capture.begin_view(300, 240, 0, 0, b'host')
    dl = imgui.get_window_draw_list()
    start = dl.vtx_buffer_size
    dl.add_rect_filled(10, 10, 280, 220, DARK)
    dl.add_rect_filled(10, 20, 280, 210, GREY)
    dl.add_rect_filled(25, 40, 260, 195, DARK)
    dl.add_text(40, 55, 0xFFFFFFFF, 'Paint')
    capture.end_view(True)
    assert box(capture, start+4, start+8) == (13, 28, 277, 202)
    assert box(capture, start+8, start+12) == (33, 55, 252, 180)


def test_shared_right_edge_keeps_a_trailing_badge_whole(frame):
    capture = frame('badge')
    capture.remargin((0, 0, 22, 0))
    capture.begin_view(320, 140, 0, 0, b'host')
    dl = imgui.get_window_draw_list()
    dl.add_rect_filled(10, 10, 290, 95, DARK)
    dl.add_text(20, 21, 0xFFFFFFFF, 'A very long title')
    first = dl.vtx_buffer_size
    dl.add_rect_filled(262, 18, 290, 40, GREY)
    dl.add_text(272, 20, 0xFFFFFFFF, '1')
    dl.add_text(20, 55, 0xFFFFFFFF, 'Metadata')
    capture.end_view(True)
    assert box(capture, first, first+4) == (240, 18, 268, 40)


def test_text_tabs_do_not_leave_their_control_bands(frame):
    capture = frame('tabs')

    def draw(margin):
        capture.remargin(margin)
        capture.begin_view(420, 180, 0, 0, b'host')
        imgui.set_cursor_screen_pos((0, 0))
        imgui.begin_child('toolbar', 400, 160)
        dl = imgui.get_window_draw_list()
        first = dl.vtx_buffer_size
        for y in (10, 42):
            for x in (10, 180):
                imgui.set_cursor_screen_pos((x, y))
                imgui.invisible_button(str((x, y)), 170, 32)
                dl.add_text(x+60, y+8, 0xFFFFFFFF, 'Tab')
        imgui.end_child()
        capture.end_view(True)
        data = capture.draw_lists[-1].vtx_buffer_data
        return [ctypes.c_float.from_address(data+20*(first+n)+4).value for n in (0, 12, 24, 36)]

    assert draw((0, 19, 0, 0)) == draw(None)


def test_painted_sibling_pushes_a_plain_label_and_grows_its_container(frame):
    capture = frame('footer')
    capture.remargin(lambda depth: (0, 8, 0, 4) if depth == 2 else 0)
    capture.begin_view(280, 220, 0, 0, b'host')
    dl = imgui.get_window_draw_list()
    first = dl.vtx_buffer_size
    dl.add_rect_filled(10, 10, 250, 160, DARK)
    dl.add_rect_filled(20, 20, 235, 70, GREY)
    top = dl.vtx_buffer_size
    dl.add_text(32, 30, 0xFFFFFFFF, 'Label')
    bottom = dl.vtx_buffer_size
    dl.push_clip_rect(32, 100, 130, 122, True)
    dl.add_text(32, 105, 0xFFFFFFFF, 'Label')
    dl.pop_clip_rect()
    end = dl.vtx_buffer_size
    capture.end_view(True)
    assert box(capture, first, first+4) == (10, 10, 250, 172)
    assert box(capture, bottom, end)[1] - box(capture, top, bottom)[1] == 79
    assert tuple(capture.draw_list.commands[-1].clip_rect) == (32, 112, 130, 134)


def test_side_by_side_cards_keep_width_and_push_the_next(frame):
    capture = frame('horizontal')
    capture.remargin((4, 0, 6, 0))
    capture.begin_view(360, 140, 0, 0, b'host')
    dl = imgui.get_window_draw_list()
    marks = []
    for x in (10, 110, 210):
        marks.append(dl.vtx_buffer_size)
        dl.add_rect_filled(x, 10, x+90, 60, GREY)
        dl.add_text(x+8, 15, 0xFFFFFFFF, 'Label')
    capture.end_view(True)
    assert [box(capture, i, i+4) for i in marks] == [(14, 10, 104, 60), (124, 10, 214, 60), (234, 10, 324, 60)]


def painted_rows(capture, child):
    """Two painted rows, in a child window or not: the top left and bottom right of each."""
    capture.begin_view(240, 180, 0, 0, b'panel')
    if child:
        imgui.set_cursor_screen_pos((0, 0))
        imgui.begin_child('list', 220, 160, False)
    draw = imgui.get_window_draw_list()
    first = draw.vtx_buffer_size
    draw.add_rect_filled(10, 10, 190, 50, GREY)
    draw.add_text(16, 14, 0xFFFFFFFF, 'first')
    second = draw.vtx_buffer_size
    draw.add_rect_filled(10, 60, 190, 100, DARK)
    draw.add_text(16, 64, 0xFFFFFFFF, 'second')
    if child:
        imgui.end_child()
    capture.end_view(True)
    data = capture.draw_lists[-1].vtx_buffer_data
    return [tuple((ctypes.c_float * 2).from_address(data + index * 20)) for index in (first, first + 2, second, second + 2)]


@pytest.mark.parametrize("child", [False, True])
def test_painted_rows_keep_height_and_push_the_next(frame, child):
    capture = frame("painted rows")
    capture.remargin(lambda depth: 0 if depth == 0 else 3)
    for _ in range(2):
        assert painted_rows(capture, child) == [(13, 13), (187, 53), (13, 69), (187, 109)]


@pytest.mark.style_internal
@pytest.mark.parametrize("child", [False, True])
def test_painted_rows_keep_height_and_push_the_next_internal(frame, child):
    capture = frame("painted rows")
    capture.remargin(lambda depth: 0 if depth == 0 else 3)
    for _ in range(2):
        painted_rows(capture, child)
        assert capture.grown == (0 if child else 12)


def inspected(frame, child, margin):
    """A card drawn with the hierarchy overlay off, on and off again: each time the view's size, the
    card's vertex bytes and how many vertices the overlay added."""
    capture = frame("inspect")
    capture.remargin(margin)

    def draw(show):
        capture.begin_view(250, 190, 0, 0, b'host')
        if show:
            imgui.core._show_hierarchy(capture, True)
        if child:
            imgui.begin_child('tasks', 230, 170, False)
        dl = imgui.get_window_draw_list()
        dl.add_rect_filled(20, 20, 180, 110, GREY)
        dl.add_text(25, 32, 0xFFFFFFFF, 'A')
        dl.add_text(25, 54, 0xFFFFFFFF, 'B')
        end = dl.vtx_buffer_size
        if child:
            imgui.end_child()
        size = capture.end_view(True)[:2]
        rendered = capture.draw_lists[-1]
        data = rendered.vtx_buffer_data
        return size, ctypes.string_at(data, end * 20), rendered.vtx_buffer_size - end

    return draw(False), draw(True), draw(False)


@pytest.mark.parametrize("child", [False, True])
@pytest.mark.parametrize("margin", [None, (0, 0, 0, 0), (5, 3, 0, 0)])
def test_hierarchy_outlines_preserve_geometry_and_reset_each_run(frame, child, margin):
    before, after, again = inspected(frame, child, margin)
    assert before[:2] == after[:2]
    assert not before[2] and after[2]
    assert again == before


@pytest.mark.style_internal
@pytest.mark.parametrize("child", [False, True])
@pytest.mark.parametrize("margin", [None, (0, 0, 0, 0), (5, 3, 0, 0)])
def test_hierarchy_outlines_preserve_geometry_and_reset_each_run_internal(frame, child, margin):
    _, after, _ = inspected(frame, child, margin)
    assert after[2] == (32 if margin and margin[0] else 16)         # the outlines as this overlay draws them


def test_hierarchy_block_does_not_split_a_card(frame):
    capture = frame('mixed')
    capture.remargin(FOUR)
    capture.begin_view(250, 180, 0, 0, b'panel')
    dl = imgui.get_window_draw_list()
    first = dl.vtx_buffer_size
    dl.add_rect_filled(10, 10, 220, 80, GREY)
    imgui.core._show_hierarchy(capture, True)
    dl.add_text(18, 20, 0xFFFFFFFF, 'Title')
    imgui.core._show_hierarchy(capture, False)
    capture.end_view(True)
    assert box(capture, first, first+4) == (14, 14, 216, 76)


def test_visual_inset_keeps_baselines_and_outline_together(frame):
    capture = frame("card")
    capture.remargin(lambda depth: 0 if depth == 0 else 8)
    capture.begin_view(200, 100, 0, 0, b'card')
    draw = imgui.get_window_draw_list()
    start = draw.vtx_buffer_size
    draw.add_rect_filled(10, 10, 180, 70, GREY)
    first = draw.vtx_buffer_size
    draw.add_text(15, 19, 0xFFFFFFFF, 'line')
    second = draw.vtx_buffer_size
    draw.add_text(15, 40, 0xFFFFFFFF, 'line')
    outline = draw.vtx_buffer_size
    draw.add_rect(10, 10, 180, 70, 0xFFFFFFFF)
    end = draw.vtx_buffer_size
    capture.end_view(True)
    assert box(capture, start, first) == (18, 18, 172, 62)
    assert box(capture, second, outline)[1] - box(capture, first, second)[1] == 21
    assert box(capture, outline, end) == pytest.approx((18, 18, 172, 62), abs=1.1)


def test_text_only_paragraphs_in_a_child_block(frame):
    capture = frame("prose")
    capture.begin_view(270, 180, 0, 0, b'host')
    imgui.begin_child('notes', 260, 160, False)
    draw = imgui.get_window_draw_list()
    capture.margins((5, 0, 0, 0))
    first = draw.vtx_buffer_size
    for y in (10, 30, 90, 110):
        draw.add_text(12, y, 0xFFFFFFFF, 'Paragraph')
    capture.margins(None)
    other = draw.vtx_buffer_size
    draw.add_text(12, 135, 0xFFFFFFFF, 'Paragraph')
    imgui.end_child()
    capture.end_view(True)
    data = capture.draw_lists[-1].vtx_buffer_data
    def x(index):
        return ctypes.c_float.from_address(data + index * 20).value
    assert x(first) == x(other) + 5


def test_inferred_column_does_not_clip_last_word(frame):
    capture = frame("columns")

    def run_row(margin):
        capture.remargin(margin)
        capture.begin_view(300, 180, 0, 0, b'host')
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 60, 65, GREY)
        draw.add_text(12, 20, 0xFFFFFFFF, 'A')
        first = draw.vtx_buffer_size
        draw.add_text(72, 6, 0xFFFFFFFF, 'Conversation title')
        end = draw.vtx_buffer_size
        draw.add_text(72, 26, 0xFFFFFFFF, 'project')
        draw.add_text(138, 26, 0xFFFFFFFF, 'time')
        capture.end_view(True)
        left, _, right, _ = box(capture, first, end)
        return right-left

    assert run_row((6, 0, 6, 0)) == run_row(None)


def test_visual_label_clip_follows_text_inside_the_child_viewport(frame):
    capture = frame('chat')
    capture.remargin(lambda depth: 0 if depth == 0 else 7)
    capture.begin_view(240, 160, 0, 0, b'host')
    imgui.begin_child('list', 200, 140, False)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(12, 12, 190, 90, GREY)
    draw.push_clip_rect(26, 20, 120, 38, True)
    draw.add_text(26, 22, 0xFFFFFFFF, 'Conversation')
    draw.pop_clip_rect()
    imgui.end_child()
    capture.end_view(True)
    clips = [tuple(cmd.clip_rect) for cmd in capture.draw_lists[-1].commands]
    assert (33, 27, 127, 45) in clips


def test_painted_card_inherits_the_flow_panels_stop(frame):
    capture = frame('multiple')
    capture.remargin(lambda depth: (0, 3, 2, 1)[min(3, int(depth))])
    capture.begin_view(320, 210, 0, 0, b'host')
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(10, 10, 280, 170, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(20, 20, 260, 100, GREY)
    draw.add_text(30, 30, 0xFFFFFFFF, 'Title')
    imgui.set_cursor_screen_pos((20, 130))
    imgui.button('Open', 80, 24)
    capture.end_view(True)
    assert box(capture, first, first+4) == (25, 25, 261, 101)


def test_scrolling_a_title_above_the_clip_preserves_metadata(frame):
    capture = frame('scroll')
    capture.remargin(lambda depth: 0 if depth == 0 else 8)

    def offsets(y):
        capture.begin_view(270, 180, 0, 0, b'host')
        imgui.begin_child('messages', 250, 160, False)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(10, y, 230, y+68, GREY)
        draw.add_text(22, y+8, 0xFFFFFFFF, 'Title')
        first = draw.vtx_buffer_size
        draw.add_text(22, y+44, 0xFFFFFFFF, 'Project')
        draw.add_text(163, y+44, 0xFFFFFFFF, 'time')
        imgui.end_child()
        capture.end_view(True)
        data = capture.draw_lists[-1].vtx_buffer_data
        return tuple((ctypes.c_float.from_address(data + i*20).value,
                      ctypes.c_float.from_address(data + i*20+4).value-y)
                     for i in range(first, first+44))

    assert offsets(20) == offsets(-30)


def chart(frame, child, part):
    """Entry Points draws a disc and up to two wedges between the provider and time: the (x, y, u, v)
    of those and the time, with left margins of 0, 12, -3 and 0 on the card."""
    from math import pi

    capture = frame('chart')
    texture = object()
    rules = []

    def render(left):
        # The binding keys cached answers by rule identity. Keep each rule alive.
        rules.append(lambda depth: (left, 0, 0, 0) if depth else 0)
        capture.remargin(rules[-1])
        capture.begin_view(370, 180, 0, 0, b'host')
        if child:
            imgui.begin_child('chats', 360, 170)
        dl = imgui.get_window_draw_list()
        dl.add_rect_filled(10, 10, 340, 110, GREY)
        dl.add_text(26, 20, 0xFFFFFFFF, 'A much longer conversation title')
        first = dl.vtx_buffer_size
        dl.add_image(texture, (26, 62), (38, 74))
        dl.add_circle_filled(50, 68, 5.25, 0x20FFFFFF, 24)
        dl.push_texture_id(texture)
        if part == 1:
            dl.add_circle_filled(50, 68, 5.25, 0xFFFFFFFF, 24)
        else:
            start = -pi/2
            remaining = part * 2*pi
            while remaining > 0:
                piece = min(remaining, pi)
                dl.path_clear()
                dl.path_arc_to(50, 68, 5.25, start-piece, start, 24)
                dl.path_line_to(50, 68)
                dl.path_fill_convex(0xFFFFFFFF)
                start -= piece
                remaining -= piece
        dl.pop_texture_id()
        dl.add_text(62, 61, 0xFFFFFFFF, '27 min ago')
        end = dl.vtx_buffer_size
        if child:
            imgui.end_child()
        capture.end_view(True)
        data = capture.draw_lists[-1].vtx_buffer_data
        return [tuple((ctypes.c_float*4).from_address(data+i*20)) for i in range(first, end)]

    return [render(left) for left in (0, 12, -3, 0)]


@pytest.mark.parametrize('child', [True, False])
@pytest.mark.parametrize('part', [0, 0.08, 0.5, 0.8, 1])
def test_composite_chart_moves_with_metadata(frame, child, part):
    original, *moved = chart(frame, child, part)
    for left, vertices in zip((12, -3, 0), moved):
        assert len(original) == len(vertices)
        dx = vertices[0][0] - original[0][0]
        assert (dx > 0, dx < 0) == (left > 0, left < 0)        # the way the margin goes, and back at 0
        for (x, y, u, v), vertex in zip(original, vertices):
            assert vertex == pytest.approx((x+dx, y, u, v), abs=1e-4)


@pytest.mark.style_internal
@pytest.mark.parametrize('child', [True, False])
@pytest.mark.parametrize('part', [0, 0.08, 0.5, 0.8, 1])
def test_composite_chart_moves_with_metadata_internal(frame, child, part):
    original, *moved = chart(frame, child, part)
    assert [vertices[0][0] - original[0][0] for vertices in moved] == [24, -6, 0]     # the card's stop and its line's


@pytest.mark.parametrize('shape', [
    lambda d: d.add_quad(40, 30, 56, 30, 56, 42, 40, 42, 0xFFFFFFFF),
    lambda d: d.add_quad_filled(40, 30, 56, 30, 56, 42, 40, 42, 0xFFFFFFFF),
    lambda d: d.add_triangle(40, 30, 56, 30, 48, 42, 0xFFFFFFFF),
    lambda d: d.add_triangle_filled(40, 30, 56, 30, 48, 42, 0xFFFFFFFF),
    lambda d: d.add_bezier_cubic(40, 30, 45, 36, 50, 33, 56, 42, 0xFFFFFFFF, 2),
    lambda d: d.add_bezier_quadratic(40, 30, 48, 32, 56, 42, 0xFFFFFFFF, 2),
    lambda d: d.add_ngon(48, 36, 6, 0xFFFFFFFF, 5),
    lambda d: d.add_ngon_filled(48, 36, 6, 0xFFFFFFFF, 5),
    lambda d: d.add_polyline([(40, 30), (48, 33), (56, 41)], 0xFFFFFFFF),
    lambda d: d.add_rect_filled_multicolor(40, 30, 56, 42, *([0xFFFFFFFF]*4)),
    lambda d: (d.path_arc_to(48, 36, 6, 0, 2.6, 12), d.path_stroke(0xFFFFFFFF)),
    lambda d: (d.path_arc_to(48, 36, 6, 0, 2.6, 12), d.path_fill_convex(0xFFFFFFFF))
])
def test_custom_geometry_alone_is_card_content(frame, shape):
    capture = frame('paint')
    def render(left):
        capture.remargin((left, 0, 0, 0))
        capture.begin_view(240, 140, 0, 0, b'host')
        dl = imgui.get_window_draw_list()
        dl.add_rect_filled(20, 12, 210, 100, GREY)
        first = dl.vtx_buffer_size
        shape(dl)
        end = dl.vtx_buffer_size
        capture.end_view(True)
        return box(capture, first, end)

    x, y, r, b = render(0)
    assert render(9) == pytest.approx((x+9, y, r+9, b))


def budget(frame, disc, image):
    """A card with a pie at its right: the x of each of the pie's vertices with side margins of 0, 16 and -6."""
    from math import pi
    capture = frame('budget')
    texture = object()

    def render(offset):
        capture.remargin((offset, 0, offset, 0))
        capture.begin_view(560, 360, 0, 0, b'host')
        dl = imgui.get_window_draw_list()
        dl.add_rect_filled(0, 0, 420, 140, GREY)
        dl.add_text(16, 14, 0xFFFFFFFF, 'Budget')
        dl.add_text(16, 40, 0xFFFFFFFF, '75% allocated')
        first = dl.vtx_buffer_size
        if disc:
            dl.add_circle_filled(330, 70, 52, 0xFFFFFFFF, 48)
        start = -pi/2
        for i in range(4):
            sweep = 3*pi/8
            if i == 2:
                dl.push_texture_id(texture)
            dl.path_clear()
            dl.path_line_to(330, 70)
            dl.path_arc_to(330, 70, 52, start, start+sweep, 24)
            dl.path_fill_convex(0xFFFFFFFF)
            if i == 2:
                dl.pop_texture_id()
            start += sweep
        if image:
            dl.add_image(texture, (320, 60), (340, 80))
        end = dl.vtx_buffer_size
        capture.end_view(True)
        data = capture.draw_list.vtx_buffer_data
        return [ctypes.c_float.from_address(data+i*20).value for i in range(first, end)]

    return [render(offset) for offset in (0, 16, -6)]


@pytest.mark.parametrize('disc', [False, True])
@pytest.mark.parametrize('image', [False, True])
def test_trailing_graphic_keeps_its_anchor_and_shape(frame, disc, image):
    base, *moved = budget(frame, disc, image)
    for offset, xs in zip((16, -6), moved):
        dx = xs[0] - base[0]
        assert dx * offset < 0                          # the way the margin moves the card's right edge
        assert xs == pytest.approx([x + dx for x in base], abs=1e-4)


@pytest.mark.style_internal
@pytest.mark.parametrize('disc', [False, True])
@pytest.mark.parametrize('image', [False, True])
def test_trailing_graphic_keeps_its_anchor_and_shape_internal(frame, disc, image):
    base, *moved = budget(frame, disc, image)
    for offset, xs in zip((16, -6), moved):
        assert xs == pytest.approx([x - offset for x in base], abs=1e-4)      # the card's right edge takes one stop


def framed_symbol(frame):
    """A framed symbol before its label on a card: the x of each of its vertices with no left margin, then 8."""
    capture = frame('task')

    def render(left):
        capture.remargin((left, 0, 0, 0))
        capture.begin_view(300, 150, 0, 0, b'host')
        dl = imgui.get_window_draw_list()
        dl.add_rect_filled(10, 10, 260, 125, GREY)
        dl.add_text(22, 20, 0xFFFFFFFF, 'Project and tasks')
        start = dl.vtx_buffer_size
        dl.add_rect_filled(22, 60, 50, 80, (1, 1, 1, 0.2), 4)
        dl.add_rect(22, 60, 50, 80, 0xFFFFFFFF, 4)
        dl.add_triangle_filled(30, 65, 30, 75, 40, 70, 0xFFFFFFFF)
        dl.add_line(33, 69, 35, 71, 0xFFFFFFFF)
        end = dl.vtx_buffer_size
        dl.add_text(56, 62, 0xFFFFFFFF, 'Run task')
        capture.end_view(True)
        data = capture.draw_list.vtx_buffer_data
        return [ctypes.c_float.from_address(data+i*20).value for i in range(start, end)]

    return render(0), render(8)


def test_framed_symbol_stays_with_its_background_and_line(frame):
    base, moved = framed_symbol(frame)
    dx = moved[0] - base[0]
    assert dx > 0
    assert moved == pytest.approx([x + dx for x in base], abs=1e-4)


@pytest.mark.style_internal
def test_framed_symbol_stays_with_its_background_and_line_internal(frame):
    base, moved = framed_symbol(frame)
    assert moved == pytest.approx([x + 16 for x in base], abs=1e-4)          # the card's stop and its row's


def status_mark(frame):
    """A card with a status dot at its top right, under a margin of 5 below the view: the card's bounds and the dot's."""
    capture = frame('dot')
    capture.remargin(lambda depth: 0 if depth == 0 else 5)
    capture.begin_view(220, 120, 0, 0, b'host')
    draw = imgui.get_window_draw_list()
    card = draw.vtx_buffer_size
    draw.add_rect_filled(10, 10, 185, 75, GREY)
    draw.add_text(16, 21, 0xFFFFFFFF, 'Title')
    first = draw.vtx_buffer_size
    draw.add_circle_filled(168, 24, 5, 0xFFFFFFFF)
    last = draw.vtx_buffer_size
    capture.end_view(True)
    return box(capture, card, card + 4), box(capture, first, last)


def test_painted_status_mark_follows_its_card(frame):
    card, (x, y, r, b) = status_mark(frame)
    assert card != (10, 10, 185, 75)
    # The dot's centre is as far in from the card's right and top as it was written.
    assert (card[2] - (x + r) / 2, (y + b) / 2 - card[1]) == pytest.approx((185 - 168, 24 - 10), abs=0.5)


@pytest.mark.style_internal
def test_painted_status_mark_follows_its_card_internal(frame):
    _, (x, y, r, b) = status_mark(frame)
    assert (x+r, y+b) == pytest.approx((326, 58), abs=1)


def test_child_textures_keep_their_allocations_under_sibling_styles(frame):
    capture = frame('columns')
    capture.begin_view(1000, 600, 0, 0, b'columns')
    draw = imgui.get_window_draw_list()
    texture = object()
    for x, width, height in [(0, 400, 230), (415, 420, 494)]:
        capture.margins((6, 6, 6, 6))
        imgui.set_cursor_screen_pos((x, 0))
        draw.push_clip_rect(x, 0, x+width, height, True)
        draw.add_image(texture, (x, 0), (x+width, height), (0, 1), (1, 0))
        draw.pop_clip_rect()
        imgui.child_dummy(width, height)
        capture.margins(None)
    capture.end_view(True)
    assert box(capture, 0, 4) == (0, 0, 400, 230)
    assert box(capture, 4, 8) == (415, 0, 835, 494)


@pytest.mark.parametrize('highlight', [False, True])
def test_visual_card_respects_child_widget_bounds(frame, highlight):
    capture = frame('child widget')
    capture.remargin((-22, -4, 13, 6) if highlight else FOUR)
    capture.begin_view(300, 180, 0, 0, b'host')
    imgui.begin_child('list', 280, 160, False)
    draw = imgui.get_window_draw_list()
    if highlight:
        imgui.set_cursor_screen_pos((27, 42))
        imgui.invisible_button('task', 190, 26)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(27, 42, 217, 68, GREY)
        draw.add_text(35, 47, 0xFFFFFFFF, 'Write report')
    else:
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 10, 250, 80, GREY)
        draw.add_text(22, 16, 0xFFFFFFFF, 'Card title')
        imgui.set_cursor_screen_pos((12, 52))
        imgui.button('Open', 80, 26)
    imgui.end_child()
    capture.end_view(True)
    data = capture.draw_lists[-1].vtx_buffer_data
    def point(i):
        return tuple((ctypes.c_float * 2).from_address(data + i * 20))
    if highlight:
        assert point(first) == (27, 42)
        assert point(first + 2) == (217, 68)
    else:
        assert point(first) == (12, 14)
        assert point(first + 2) == (246, 78)


@pytest.mark.style_internal
def test_child_items_and_text_do_not_move_parent_fill(frame):
    capture = frame('separate text')
    capture.remargin((-22, -4, 13, 6))
    capture.begin_view(240, 180, 0, 0, b'panel')
    imgui.get_window_draw_list().add_rect_filled(20, 20, 160, 80, GREY)
    imgui.set_cursor_screen_pos((0, 0))
    imgui.begin_child('guest', 200, 120, False)
    imgui.set_cursor_screen_pos((27, 40))
    imgui.child_dummy(80, 20)
    imgui.set_cursor_screen_pos((27, 75))
    imgui.text('another row')
    imgui.end_child()
    capture.end_view(True)
    assert not capture.cascaded
    assert capture.displacement == (0, 0, 0, 0)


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


def item_under():
    """A box with an item where it ends."""
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(10, 20, WIDE, 60, GREY)
    imgui.set_cursor_screen_pos((16, 60))       # where the box ends: the row under it
    imgui.dummy(10, 10)
    return first


def test_an_item_under_a_fill_is_not_on_it(frame):
    capture = frame('under')
    capture.remargin(FOUR)
    first = run(capture, item_under)
    assert box(capture, first, first + 4) == (10, 20, WIDE, 60)


@pytest.mark.style_internal
def test_an_item_under_a_fill_is_not_on_it_internal(frame):
    capture = frame('under')
    capture.remargin(FOUR)
    run(capture, item_under)
    assert not capture.cascaded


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
    assert fill == pytest.approx((14.3, 24.6, 176.7, 64.2), abs=1e-4)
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
    assert box(capture, first, first + 4) == (0, 10, WIDE, TALL)


@pytest.mark.style_internal
def test_a_margin_needs_room_internal(frame):
    capture = frame('tight')
    capture.remargin(FOUR)
    run(capture, filled)
    assert not capture.cascaded


def test_a_view_that_scrolls_has_room(frame):
    capture = frame('scrolls')
    capture.remargin(FOUR, True)
    first = run(capture, filled)
    assert box(capture, first, first + 4) == (4, 14, WIDE - 4, TALL + 4)


@pytest.mark.style_internal
def test_a_view_that_scrolls_has_room_internal(frame):
    capture = frame('scrolls')
    capture.remargin(FOUR, True)
    run(capture, filled)
    assert capture.cascaded and capture.grown == 8



@pytest.mark.style_internal
def test_a_view_that_scrolls_holds_its_children_where_they_are_drawn(frame):
    """The host lays a scrolling view's children out in the layout that scrolls (child_dummy), and
    the body paints where things are drawn: the capture is told how far apart those are (rescroll)."""
    capture = frame('scrolled')
    capture.remargin(FOUR, True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, WIDE, 60, GREY)        # a box, painted where it is drawn
        imgui.set_cursor_screen_pos((16, 340))              # a child on it, in a layout scrolled by 300
        imgui.child_dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (10, 20, WIDE, 60) and not capture.cascaded    # not told: the child is on nothing
    capture.rescroll(0, 300)
    first = run(capture, body)
    assert capture.cascaded and box(capture, first, first + 4) == (14, 24, WIDE - 4, 64)
    capture.rescroll(0, 0)
    first = run(capture, body)
    assert not capture.cascaded


@pytest.mark.style_internal
def test_what_a_view_that_scrolls_lays_out_itself_is_on_the_fill_it_is_drawn_on(frame):
    """Only the room of a child is laid out where it scrolls: a widget of the body is where it is drawn."""
    capture = frame('own')
    capture.remargin(FOUR, True)
    capture.rescroll(0, 300)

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


@pytest.mark.style_internal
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
    assert all(abs(a - b) <= 5 for a, b in zip(outline, (14, 24, 176, 64)))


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


def test_a_box_is_inset_from_where_it_is_not_from_the_far_edge(frame):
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
    assert box(capture, first, first + 4) == (18, 28, 60, 58)


def test_a_margin_wider_than_its_box_leaves_the_box_its_least_width(frame):
    capture = frame('squeezed')
    capture.remargin((30.0, 4.0, 30.0, 4.0))

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, 35, 60, GREY)
        imgui.set_cursor_screen_pos((16, 30))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    left, _, right, _ = box(capture, first, first + 4)
    assert right - left == pytest.approx(4.0) and 10 <= left and right <= 35


@pytest.mark.style_internal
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

    def body():
        boxes()
        draw = imgui.get_window_draw_list()
        draw.push_clip_rect(0, 24, 90, 50, True)        # a row's label: the clip begins left of the box the text is on
        draw.add_text(16, 26, 0xFFFFFFFF, 'label')
        draw.pop_clip_rect()

    run(capture, body)
    clip = [command.clip_rect for command in capture.draw_list.commands if command.clip_rect[2] < WIDE][0]
    assert tuple(clip) == (4, 28, 94, 54)


@pytest.mark.style_internal
def test_a_point_on_the_edge_of_a_box_is_found_again(frame):
    capture = frame('edge')
    capture.remargin(FOUR)
    run(capture, boxes)
    # Within a pixel left of or above a box counts as on it (STYLE_EDGE), drawn and read back alike.
    assert capture.remap(9.5, 30, 1, 1) == (13.5, 34, 1, 1)
    assert capture.unmap(13.5, 34) == (9.5, 30)
    assert capture.remap(50, 19.5, 1, 1)[:2] == (54, 23.5)
    assert capture.unmap(54, 23.5) == (50, 19.5)


# Which elements take a margin is the rule's to say: it names `kind` ('view', 'box', 'rect',
# 'line') and `depth`, and answers None for one that is no element of the margin.
def test_a_rule_is_told_the_kind_of_what_it_is_asked_for(frame):
    capture = frame('kinds')
    seen = set()

    def rule(parent, kind):
        seen.add(kind)
        return 0.0

    capture.remargin(rule)
    run(capture, knob(None)[0])
    assert seen == {'view', 'box', 'rect'}


def test_a_rule_that_draws_while_it_is_asked_leaves_the_box_its_margin(frame):
    capture = frame('draws')
    drew = []

    def rule(kind):
        if kind == 'box' and not drew:                  # asked as the run ends (cascade)
            drew.append(kind)
            draw = imgui.get_window_draw_list()
            for at in range(8):                         # each fill a level more: the run's levels are moved in memory
                draw.add_rect_filled(300 + at * 12, 300, 310 + at * 12, 310, GREY)
        return 10.0 if kind == 'box' else 4.0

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
    capture.remargin(lambda kind: 4.0 if kind == 'rect' else None)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(20, 20, 100, 40, GREY)
        draw.add_rect_filled(20, 50, 100, 60, GREY)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4) == (24, 24, 96, 44)
    assert box(capture, first + 4, first + 8) == (24, 62, 96, 72)      # under the first one's margins, and its own


def knob(answer):
    """A view of margin 3 with a box (`answer` is the rule's for it) and a knob on that: the knob's bounds."""
    def body():
        marks = boxes()
        imgui.get_window_draw_list().add_rect_filled(100, 30, 120, 40, DARK)
        return marks[-1]
    return body, lambda parent, kind: 3.0 if kind == 'view' else answer if kind == 'box' else parent + 1.0


def test_none_is_no_element_and_what_is_on_it_sees_the_margin_around(frame):
    capture = frame('none')
    body, rule = knob(None)
    capture.remargin(rule)
    first = run(capture, body)
    assert box(capture, first, first + 4) == (104, 34, 116, 44)        # the view's 3 and 1


def test_zero_is_a_level_with_no_room(frame):
    capture = frame('zero')
    body, rule = knob(0.0)
    capture.remargin(rule)
    first = run(capture, body)
    assert box(capture, first, first + 4) == (101, 31, 119, 41)        # the box's 0 and 1


def answered(frame, endless):
    """`boxes` under a rule that answers None, then one that answers `endless`: (size, grown, vertex bytes) of each."""
    drawn = []
    for answer in (None, endless):
        capture = frame(f'answers {answer}')
        capture.remargin(lambda: answer, True)
        capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
        boxes()
        size = capture.end_view(True)[:2]
        draw = capture.draw_list
        drawn.append((size, capture.grown, ctypes.string_at(draw.vtx_buffer_data, draw.vtx_buffer_size * 20)))
    return drawn


@pytest.mark.parametrize('endless', [float('inf'), 1e39])
def test_an_answer_that_is_no_number_is_none(frame, endless):
    """inf, or more than a float holds: the margin is not taken, and nothing is drawn elsewhere."""
    (size, _, drawn), (endless_size, _, endless_drawn) = answered(frame, endless)
    assert (size, drawn) == (endless_size, endless_drawn)


@pytest.mark.style_internal
@pytest.mark.parametrize('endless', [float('inf'), 1e39])
def test_an_answer_that_is_no_number_is_none_internal(frame, endless):
    (_, grown, _), (_, endless_grown, _) = answered(frame, endless)
    assert grown == endless_grown


def test_a_rule_is_told_how_many_margins_are_around(frame):
    capture = frame('depth')
    capture.remargin(lambda kind, depth: 6.0 if kind == 'box' and depth < 1 else None)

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


def test_a_thin_fill_is_a_line(frame):
    capture = frame('line')
    seen = set()

    def rule(kind):
        seen.add(kind)
        return 4.0 if kind == 'line' else None

    capture.remargin(rule)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 20, 190, 22, GREY)
        draw.add_rect_filled(10, 30, 190, 50, GREY)
        return first

    first = run(capture, body)
    assert 'line' in seen
    assert box(capture, first, first + 4) == (14, 24, 186, 26)
    assert box(capture, first + 4, first + 8) == (10, 38, 190, 58)     # under the line's margins


def asked_without_kind(frame):
    """The parents a rule that names no kind is asked with for `boxes`, in order."""
    capture = frame('plain')
    asked = []

    def rule(parent):
        asked.append(parent)
        return parent + 2.0

    capture.remargin(rule)
    run(capture, boxes)
    return asked


def test_a_rule_that_names_no_kind_is_asked_for_views_and_boxes_only(frame):
    asked = asked_without_kind(frame)
    assert {tuple(parent) for parent in asked} == {(0,) * 4, (2,) * 4}      # the view, and the boxes on it


@pytest.mark.style_internal
def test_a_rule_that_names_no_kind_is_asked_for_views_and_boxes_only_internal(frame):
    assert asked_without_kind(frame) == [(0,) * 4, (2,) * 4]               # once each: the boxes share an answer
    assert imgui.style_arguments(lambda parent, kind, depth: 0.0) == ('parent', 'kind', 'depth')


def test_a_pushed_rule_is_kept_until_the_run_has_asked_it(frame):
    capture = frame('pushed')
    capture.remargin(FOUR, True)
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    capture.margins(lambda kind: 4.0 if kind == 'rect' else None)       # nothing else holds it
    draw = imgui.get_window_draw_list()
    first = draw.vtx_buffer_size
    draw.add_rect_filled(20, 20, 120, 40, GREY)
    capture.margins(None)
    capture.end_view(True)
    assert box(capture, first, first + 4) == (24, 24, 116, 44)


def test_a_margin_replaced_in_a_run_is_kept_until_the_run_has_asked_it(frame):
    capture = frame('replaced')
    capture.remargin(lambda parent, kind: parent + 4.0, True)  # nothing else holds it
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, TALL, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(10, 20, WIDE, 60, GREY)        # written under the rule: asked as the run ends
    imgui.set_cursor_screen_pos((16, 40))
    imgui.dummy(10, 10)
    capture.remargin(None)                              # the margin of the runs from now on
    capture.end_view(True)
    assert box(capture, first, first + 4) == (18, 28, 192, 68)


@pytest.mark.style_internal
def test_a_margin_replaced_in_a_run_is_kept_until_the_run_has_asked_it_internal(frame):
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
    draw.add_rect_filled(10, 20, WIDE, 60, GREY)        # written under the rule: asked as the run ends
    imgui.set_cursor_screen_pos((16, 40))
    imgui.dummy(10, 10)
    capture.remargin(None)                              # the margin of the runs from now on
    kept = getrefcount(rule)
    capture.end_view(True)
    assert kept == held                                 # the run's fills borrowed it: it is not freed under them
    assert asked == ['view', 'box']
    run(capture, lambda: None)
    assert getrefcount(rule) == held - 1                # let go as the next run begins


def test_a_refused_begin_leaves_the_run_its_rules(frame):
    capture = frame('refused')
    capture.remargin(FOUR, True)
    capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    capture.margins(lambda kind: 4.0 if kind == 'rect' else None)
    draw = imgui.get_window_draw_list()
    first = draw.vtx_buffer_size
    draw.add_rect_filled(20, 20, 120, 40, GREY)
    capture.margins(None)
    with pytest.raises(RuntimeError, match='Recursive'):
        capture.begin_view(WIDE, TALL, 0.0, 0.0, b'view')
    capture.end_view(True)
    assert box(capture, first, first + 4) == (24, 24, 116, 44)


def on_a_box():
    """A box across the view with a line, a see-through fill and a knob on it, and an item."""
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, WIDE, 200, DARK)
    first = draw.vtx_buffer_size
    draw.add_rect_filled(0, 10, WIDE, 80, GREY)                 # a box
    draw.add_rect_filled(0, 30, WIDE, 32, 0xFFFFFFFF)           # a line across it
    draw.add_rect_filled(0, 40, WIDE, 60, 0x80FFFFFF)           # a see-through fill across it
    draw.add_rect_filled(100, 62, 120, 72, DARK)                # a knob inside it: as written
    imgui.set_cursor_screen_pos((20, 12))
    imgui.dummy(10, 10)
    return first


def test_what_is_on_a_box_ends_where_the_box_ends(frame):
    capture = frame('ends')
    capture.remargin(FOUR, True)
    first = run(capture, on_a_box)
    assert box(capture, first, first + 4) == (4, 14, WIDE - 4, 84)
    assert box(capture, first + 4, first + 8) == (4, 34, WIDE - 4, 36)
    assert box(capture, first + 8, first + 12) == (4, 44, WIDE - 4, 64)
    assert box(capture, first + 12, first + 16) == (104, 66, 124, 76)


@pytest.mark.style_internal
def test_what_is_on_a_box_ends_where_the_box_ends_internal(frame):
    capture = frame('ends')
    capture.remargin(FOUR, True)
    run(capture, on_a_box)
    assert capture.remap(0, 40, WIDE, 10) == (4.0, 44.0, WIDE - 8, 10)   # a view called on the fill is no wider


def test_a_fill_on_a_fill_on_a_box_ends_where_the_box_ends(frame):
    capture = frame('deep')
    capture.remargin(lambda kind, depth: 6.0 if kind == 'box' and depth < 1 else 0.0 if kind == 'box' else None, True)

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


def test_a_box_in_the_part_its_parent_lost_ends_with_the_parent(frame):
    capture = frame('lost')
    capture.remargin((30.0, 4.0, 30.0, 4.0), True)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, WIDE, 200, DARK)
        first = draw.vtx_buffer_size
        draw.add_rect_filled(10, 10, 110, 90, GREY)                 # drawn from 40 to 80
        draw.add_rect_filled(80, 30, 105, 60, DARK)                 # written right of where its parent ends now
        imgui.set_cursor_screen_pos((85, 35))
        imgui.dummy(10, 10)
        return first

    first = run(capture, body)
    assert box(capture, first, first + 4)[::2] == (40, 80)
    assert max(box(capture, first + 4, first + 8)[::2]) <= 80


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


def wrapped(capture, text):
    """`text` wrapped on a box that a block widens by 7 on each side: its item size."""
    capture.begin_view(180, 8192, 0, 0, b'wrap')
    capture.margins((-7, 0, -7, 0))
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(15, 10, 85, 60, GREY)
    imgui.set_cursor_screen_pos((15, 10))
    imgui.text_wrapped(text)
    actual = imgui.get_item_rect_size()
    capture.margins(None)
    capture.end_view(True)
    return actual


def test_negative_block_wraps_text_in_the_expanded_box(frame):
    capture = frame('pushed')
    text = 'AA BB CC DD EE FF GG HH'
    expected = imgui.calc_text_size(text, wrap_width=84)
    for _ in range(3):
        assert wrapped(capture, text) == expected


@pytest.mark.style_internal
def test_negative_block_wraps_text_in_the_expanded_box_internal(frame):
    capture = frame('pushed')
    for _ in range(3):
        wrapped(capture, 'AA BB CC DD EE FF GG HH')
        assert capture.remap(15, 10, 84, 10) == (8, 10, 84, 10)


def shorter_stack(capture):
    """Three touching boxes, each with an item, in a view that wraps: its size."""
    capture.begin_view(200, 8192, 0, 0, b'view')
    draw = imgui.get_window_draw_list()
    for y in (10, 30, 50):
        draw.add_rect_filled(10, y, 70, y + 20, GREY)
        imgui.set_cursor_screen_pos((10, y))
        imgui.dummy(60, 20)
    return capture.end_view(True)[:2]


def test_negative_stack_wraps_last_row_without_clipping_it(frame):
    capture = frame('shorter')
    capture.remargin(lambda kind: (0, -4, 0, -4) if kind == 'box' else None)
    for _ in range(3):
        assert shorter_stack(capture) == (70, 50)


@pytest.mark.style_internal
def test_negative_stack_wraps_last_row_without_clipping_it_internal(frame):
    capture = frame('shorter')
    capture.remargin(lambda kind: (0, -4, 0, -4) if kind == 'box' else None)
    for _ in range(3):
        shorter_stack(capture)
        assert capture.grown == -24


def inline_child(frame):
    """A box that a block pushes up and left in a fixed view, with an image and an inline child on it
    below the view: the capture, where the image begins and the draw list."""
    capture = frame('inline')
    rule = lambda kind: (-6, -8, 0, 0) if kind == 'box' else None
    capture.begin_view(200, 100, 0, 0, b'view')
    capture.margins(rule)
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(10, 80, 190, 140, GREY)
    first = draw.vtx_buffer_size
    draw.push_clip_rect(20, 102, 84, 122, True)
    draw.add_image(7, (20, 102), (84, 122))
    draw.pop_clip_rect()
    imgui.set_cursor_screen_pos((20, 102))
    imgui.child_dummy(64, 20)
    capture.margins(None)
    capture.end_view(True)
    return capture, first, draw


def test_negative_pushed_box_reveals_inline_child_in_fixed_view(frame):
    capture, first, draw = inline_child(frame)
    assert box(capture, first, first + 4) == (14, 94, 78, 114)
    assert tuple(draw.commands[-1].clip_rect) == (14, 94, 78, 100)


@pytest.mark.style_internal
def test_negative_pushed_box_reveals_inline_child_in_fixed_view_internal(frame):
    capture, _, _ = inline_child(frame)
    assert capture.remap(20, 102, 64, 20) == (14, 94, 64, 20)
    assert capture.unmap(16, 99) == (22, 107)


def pulled_up(frame):
    """Text written below a fixed view after a box that a negative margin shortens: the capture, where the
    text begins and the draw list."""
    capture = frame('revealed')
    capture.remargin(lambda kind: (0, -12, 0, -8) if kind == 'box' else None)
    capture.begin_view(160, 100, 0, 0, b'view')
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(10, 16, 130, 60, GREY)
    imgui.set_cursor_screen_pos((14, 18))
    imgui.dummy(10, 10)
    start = draw.vtx_buffer_size
    draw.push_clip_rect(10, 102, 100, 120, True)
    imgui.set_cursor_screen_pos((14, 102))
    imgui.text('pulled up')
    draw.pop_clip_rect()
    capture.end_view(True)
    return capture, start, draw


def test_negative_box_pulls_offscreen_text_and_clip_into_view(frame):
    capture, start, draw = pulled_up(frame)
    assert draw.vtx_buffer_size > start
    assert tuple(draw.commands[-1].clip_rect) == (10, 82, 100, 100)
    assert 82 <= box(capture, start, draw.vtx_buffer_size)[1] < 96


@pytest.mark.style_internal
def test_negative_box_pulls_offscreen_text_and_clip_into_view_internal(frame):
    capture, _, _ = pulled_up(frame)
    assert capture.remap(14, 102, 30, 13) == (14, 82, 30, 13)


def test_negative_stack_moves_clips_and_hits_once(frame):
    capture = frame('stack')
    capture.remargin(lambda kind: (-3, -4, -2, -4) if kind == 'box' else None)
    stack = cards((10, 20, 96, 50), (10, 50, 96, 80))
    for _ in range(3):
        first, second, mark = run(capture, stack)
        assert box(capture, first, first + 4) == (7, 16, 98, 46)
        assert box(capture, second, second + 4) == (7, 38, 98, 68)
        assert box(capture, mark, mark + 4) == (20, 74, 30, 80)
    capture.remargin(None)
    first, second, mark = run(capture, stack)
    assert box(capture, first, first + 4) == (10, 20, 96, 50)            # without the rule: as written
    assert box(capture, second, second + 4) == (10, 50, 96, 80)
    assert box(capture, mark, mark + 4) == (20, 90, 30, 96)


@pytest.mark.style_internal
def test_negative_stack_moves_clips_and_hits_once_internal(frame):
    capture = frame('stack')
    capture.remargin(lambda kind: (-3, -4, -2, -4) if kind == 'box' else None)
    for _ in range(3):
        run(capture, cards((10, 20, 96, 50), (10, 50, 96, 80)))
        assert capture.grown == -16
        assert capture.displacement == (-3, -16, 0, 0)
        assert capture.remap(14, 54, 100, 4) == (11, 42, 87, 4)
        assert capture.unmap(11, 42) == (14, 54)
        assert capture.unmap(100, 76) == (100, 92)
    capture.remargin(None)
    run(capture, boxes)
    assert capture.displacement == (0, 0, 0, 0)


def test_negative_boxes_share_a_row_and_stop_at_edges(frame):
    capture = frame('edges')
    capture.remargin((-4,) * 4)
    left, right, mark = run(capture, cards((0, 0, 96, 40), (104, 0, WIDE, 40)))
    assert box(capture, left, left + 4) == (0, 0, 100, 40)
    assert box(capture, right, right + 4) == (100, 0, WIDE, 40)
    assert box(capture, mark, mark + 4) == (20, 86, 30, 92)


@pytest.mark.style_internal
def test_negative_boxes_share_a_row_and_stop_at_edges_internal(frame):
    capture = frame('edges')
    capture.remargin((-4,) * 4)
    run(capture, cards((0, 0, 96, 40), (104, 0, WIDE, 40)))
    assert capture.grown == -4


def test_boxes_beside_each_other_push_what_is_under_them_once(frame):
    capture = frame('beside')
    capture.remargin(FOUR, True)
    left, right, mark = run(capture, cards((0, 20, 96, 60), (104, 20, WIDE, 60)))
    assert box(capture, left, left + 4) == (4, 24, 92, 64)
    assert box(capture, right, right + 4) == (108, 24, WIDE - 4, 64)
    assert box(capture, mark, mark + 4) == (20, 98, 30, 104)            # the row's 4 above and 4 below, once


@pytest.mark.style_internal
def test_boxes_beside_each_other_push_what_is_under_them_once_internal(frame):
    capture = frame('beside')
    capture.remargin(FOUR, True)
    run(capture, cards((0, 20, 96, 60), (104, 20, WIDE, 60)))
    assert capture.grown == 8


def test_the_box_that_grows_most_pushes_what_is_under_a_row(frame):
    capture = frame('uneven')
    capture.remargin(FOUR, True)
    left, right, inner, mark = run(capture, cards((0, 20, 96, 60), (104, 20, WIDE, 60), (10, 30, 90, 50)))
    assert box(capture, inner, inner + 4) == (18, 38, 88, 58)           # a box on the left one
    assert box(capture, left, left + 4) == (4, 24, 92, 72)              # which is 8 taller for it
    assert box(capture, right, right + 4) == (108, 24, WIDE - 4, 64)    # the one beside it keeps its height
    assert box(capture, mark, mark + 4) == (20, 106, 30, 112)           # under both: the 16 of the taller


@pytest.mark.style_internal
def test_the_box_that_grows_most_pushes_what_is_under_a_row_internal(frame):
    capture = frame('uneven')
    capture.remargin(FOUR, True)
    run(capture, cards((0, 20, 96, 60), (104, 20, WIDE, 60), (10, 30, 90, 50)))
    assert capture.grown == 16


def test_a_box_under_one_of_two_is_pushed_by_that_one(frame):
    capture = frame('stacked')
    capture.remargin(FOUR, True)
    first, tall, second, mark = run(capture, cards((0, 10, 96, 40), (104, 10, WIDE, 80), (0, 44, 96, 70)))
    assert box(capture, first, first + 4) == (4, 14, 92, 44)
    assert box(capture, tall, tall + 4) == (108, 14, WIDE - 4, 84)
    assert box(capture, second, second + 4) == (4, 56, 92, 82)          # under the first: its 8, and 4 of its own
    assert box(capture, mark, mark + 4) == (20, 106, 30, 112)           # the two on the left reach further than the tall one


@pytest.mark.style_internal
def test_a_box_under_one_of_two_is_pushed_by_that_one_internal(frame):
    capture = frame('stacked')
    capture.remargin(FOUR, True)
    run(capture, cards((0, 10, 96, 40), (104, 10, WIDE, 80), (0, 44, 96, 70)))
    assert capture.grown == 16


@pytest.mark.style_internal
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
