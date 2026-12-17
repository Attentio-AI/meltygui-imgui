"""A retained view that skipped a frame still has the pointer in its child window when it runs again."""
import pytest
import meltygui_imgui as imgui


def run(capture):
    """One execution of a view at (30, 40) with a child window; whether the child's button is hovered."""
    capture.begin(300, 200, 30, 40)
    imgui.begin_child('list', 0, 100, False)
    imgui.invisible_button('row', 200, 18)
    hovered = imgui.is_item_hovered()
    imgui.end_child()
    capture.end()
    return hovered


@pytest.fixture
def mouse():
    context = imgui.create_context()
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    io.fonts.get_tex_data_as_rgba32()
    imgui.forget_styles()
    parent, child = imgui.DrawCapture('parent'), imgui.DrawCapture('child')

    def frame(body, point, down=False):
        io.mouse_pos = point
        io.mouse_down[0] = down
        imgui.new_frame()
        imgui.set_next_window_position(0, 0)
        imgui.set_next_window_size(400, 300)
        imgui.begin('host', flags=imgui.WINDOW_NO_TITLE_BAR)
        result = body()
        restored = tuple(io.mouse_pos)
        imgui.end()
        imgui.render()
        assert restored == point
        return result

    try:
        yield parent, child, frame
    finally:
        child.close()
        parent.close()
        imgui.destroy_context(context)


def button():
    pressed = imgui.invisible_button('target', 60, 24)
    return (tuple(imgui.get_mouse_pos()), imgui.is_item_hovered(), imgui.is_item_active(),
            pressed, tuple(imgui.get_mouse_drag_delta(0, 0)))


def tiles(parent, child, margin, scroll):
    """A panel at (30, 40) of two boxes under a signed box margin, with a tile view on the second:
    (tile, panel), each a run that returns what `button` saw."""
    rule = lambda kind: margin if kind == 'box' else None
    parent.remargin(rule, bool(scroll))
    parent.rescroll(0, scroll)
    child.surround(parent)

    def tile():
        # Capture origins are already in the scrolled host frame.
        child.begin_view(60, 24, 50, 74, b'tile')
        result = button()
        child.end_view(False)
        child.end()
        return result

    def panel():
        parent.begin_view(180, 120, 30, 40, b'panel')
        draw = imgui.get_window_draw_list()
        for y in (20, 50):
            draw.add_rect_filled(10, y, 130, y + 30, (0.3,) * 3)
        imgui.set_cursor_screen_pos((20, 55))
        imgui.dummy(4, 4)
        result = tile()
        imgui.set_cursor_screen_pos((20, 34 + scroll))
        imgui.child_dummy(60, 24)
        parent.end_view(False)
        parent.end()
        return result

    return tile, panel


@pytest.mark.parametrize('alone', [False, True])
@pytest.mark.parametrize('scroll', [0, 70])
@pytest.mark.parametrize('margin', [-6, 6])
def test_child_mouse_uses_its_own_box_across_a_sibling_or_gap(mouse, margin, scroll, alone):
    parent, child, frame = mouse
    tile, panel = tiles(parent, child, margin, scroll)
    frame(panel, (300, 200))
    show = tile if alone else panel
    point = (55 + margin, 93 + margin)
    assert frame(show, point)[:2] == ((5, 19), True)
    assert frame(show, point, True)[2]
    assert frame(show, point)[3]
    assert frame(show, point, True)[2]
    drag = frame(show, (point[0] + 17, point[1] + 24), True)
    assert drag[0] == (22, 43) and drag[2] and drag[4] == (17, 24)
    assert not frame(show, (point[0] + 17, point[1] + 24))[3]


@pytest.mark.style_internal
@pytest.mark.parametrize('scroll', [0, 70])
@pytest.mark.parametrize('margin', [-6, 6])
def test_child_mouse_uses_its_own_box_across_a_sibling_or_gap_internal(mouse, margin, scroll):
    parent, child, frame = mouse
    _, panel = tiles(parent, child, margin, scroll)
    frame(panel, (300, 200))
    assert parent.remap(20, 34, 60, 24) == (20 + margin, 34 + margin, 60, 24)


@pytest.mark.parametrize('margin', [-6, 6])
def test_widget_drag_keeps_pressed_box_transform(mouse, margin):
    parent, _, frame = mouse
    parent.remargin(lambda kind: margin if kind == 'box' else None)

    def panel():
        parent.begin_view(180, 120, 30, 40, b'panel')
        imgui.get_window_draw_list().add_rect_filled(10, 20, 130, 54, (0.3,) * 3)
        imgui.set_cursor_screen_pos((20, 24))
        result = button()
        parent.end_view(False)
        parent.end()
        return result

    frame(panel, (300, 200))
    point = (55 + margin, 68 + margin)
    assert frame(panel, point)[:2] == ((25, 28), True)
    assert frame(panel, point, True)[2]
    drag = frame(panel, (point[0] + 16, point[1] + 46), True)
    assert drag[0] == (41, 74) and drag[2] and drag[4] == (16, 46)
    assert not frame(panel, (point[0] + 16, point[1] + 46))[3]


def clipped_tile(parent, child):
    """A tile view on a box that a margin of 4 on each side cuts: (tile, panel), each a run that returns
    what `button` saw."""
    parent.remargin(lambda kind: (4, 0, 4, 0) if kind == 'box' else None)
    child.surround(parent)

    def tile():
        child.begin_view(60, 24, 90, 30, b'tile')
        result = button()
        child.end_view(False)
        child.end()
        return result

    def panel():
        parent.begin_view(180, 120, 0, 0, b'panel')
        imgui.get_window_draw_list().add_rect_filled(10, 20, 130, 70, (0.3,) * 3)
        result = tile()
        imgui.set_cursor_screen_pos((90, 30))
        imgui.child_dummy(60, 24)
        parent.end_view(False)
        parent.end()
        return result

    return tile, panel


@pytest.mark.parametrize('alone', [False, True])
def test_child_mouse_respects_drawn_clip(mouse, alone):
    parent, child, frame = mouse
    tile, panel = clipped_tile(parent, child)
    frame(panel, (300, 200))
    show = tile if alone else panel
    assert frame(show, (125, 40))[1]
    assert not frame(show, (135, 40))[1]
    assert not frame(show, (135, 40), True)[2]
    assert not frame(show, (135, 40))[3]


@pytest.mark.style_internal
def test_child_mouse_respects_drawn_clip_internal(mouse):
    parent, child, frame = mouse
    _, panel = clipped_tile(parent, child)
    frame(panel, (300, 200))
    assert parent.remap(90, 30, 60, 24) == (94, 30, 32, 24)


@pytest.mark.parametrize('alone', [False, True])
def test_later_decoration_keeps_child_clickable(mouse, alone):
    parent, child, frame = mouse
    parent.remargin((-22, -4, 13, 6))
    child.surround(parent)

    def tile():
        child.begin_view(610, 166, 0, 0, b'collection')
        imgui.set_cursor_screen_pos((260, 80))
        result = button()
        child.end_view(False)
        child.end()
        return result

    def panel():
        parent.begin_view(800, 300, 0, 0, b'root')
        result = tile()
        imgui.set_cursor_screen_pos((0, 0))
        imgui.child_dummy(610, 166)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 20, 20, (1., 0., 0.))
        draw.add_rect_filled(640, 40, 760, 90, (0.3,) * 3)
        imgui.set_cursor_screen_pos((650, 45))
        imgui.child_dummy(40, 20)
        parent.end_view(False)
        parent.end()
        return result

    frame(panel, (10, 200))
    show = tile if alone else panel
    assert frame(show, (300, 90))[:2] == ((300, 90), True)
    assert frame(show, (300, 90), True)[2]
    assert frame(show, (300, 90))[3]


def test_widget_cannot_claim_clipped_tail(mouse):
    parent, _, frame = mouse
    parent.remargin(lambda kind: (4, 0, 4, 0) if kind == 'box' else None)

    def panel():
        parent.begin_view(180, 120, 0, 0, b'panel')
        imgui.get_window_draw_list().add_rect_filled(10, 20, 130, 70, (0.3,) * 3)
        imgui.set_cursor_screen_pos((90, 30))
        result = button()
        parent.end_view(False)
        parent.end()
        return result

    frame(panel, (300, 200))
    assert frame(panel, (125, 40))[1]
    assert not frame(panel, (135, 40))[1]
    assert frame(panel, (125, 40), True)[2]
    assert not frame(panel, (135, 40))[3]


def opaque_button(parent, pushed):
    """A panel at (30, 40) with a button past its box's right edge, under a signed margin given to the
    view or pushed in its body: a run that returns (hovered, pressed)."""
    sides = (-22, -4, 13, 6)
    if not pushed:
        parent.remargin(sides)

    def panel():
        parent.begin_view(200, 120, 30, 40, b'panel')
        if pushed:
            parent.margins(sides)
        imgui.get_window_draw_list().add_rect_filled(28, 20, 180, 54, (0.3,) * 3)
        imgui.set_cursor_screen_pos((142, 24))
        # The frame extends past the right edge and becomes opaque on hover.
        pressed = imgui.button('test', 60, 24)
        hovered = imgui.is_item_hovered()
        if pushed:
            parent.margins(None)
        parent.end_view(False)
        parent.end()
        return hovered, pressed

    return panel


@pytest.mark.parametrize('pushed', [False, True])
def test_asymmetric_margin_stays_put_when_button_becomes_opaque(mouse, pushed):
    parent, _, frame = mouse
    panel = opaque_button(parent, pushed)
    frame(panel, (300, 200))
    for down, pressed in [(False, False), (False, False), (True, False), (False, True)]:
        assert frame(panel, (155, 66), down) == (True, pressed)
    assert not frame(panel, (197, 66))[0]


@pytest.mark.style_internal
@pytest.mark.parametrize('pushed', [False, True])
def test_asymmetric_margin_stays_put_when_button_becomes_opaque_internal(mouse, pushed):
    parent, _, frame = mouse
    panel = opaque_button(parent, pushed)
    frame(panel, (300, 200))
    for down in (False, False, True, False):
        frame(panel, (155, 66), down)
        assert parent.remap(142, 24, 60, 24) == (120, 20, 47, 24)
        assert parent.grown == 2


def test_child_row_spacing_tracks_hits_and_scroll_range(mouse):
    capture, _, frame = mouse
    capture.remargin((0, 6, 0, 4))

    def rows():
        capture.begin_view(300, 200, 0, 0, b'panel')
        imgui.begin_child('messages', 270, 150)
        states = []
        for index in range(8):
            x, y = imgui.get_cursor_screen_pos()
            clicked = imgui.invisible_button(str(index), 230, 30)
            states.append((y, imgui.is_item_hovered(), clicked))
            if imgui.is_item_visible():
                dl = imgui.get_window_draw_list()
                dl.add_rect_filled(x, y, x+220, y+28, (0.2,)*3)
                dl.add_text(x+5, y+6, 0xFFFFFFFF, 'Title')
        limit = imgui.get_scroll_max_y()
        imgui.end_child()
        capture.end_view(False)
        capture.end()
        return states, limit

    frame(rows, (50, 180))
    states, limit = frame(rows, (50, 70))
    assert states[1][0] - states[0][0] == 40 + imgui.get_style().item_spacing.y
    assert limit >= 8 * 30 + 7 * 10 - 150
    point = (55, states[1][0]+24)
    assert frame(rows, point)[0][1][1]
    frame(rows, point, True)
    assert frame(rows, point)[0][1][2]


def drawn_row(capture, nested, mixed):
    """A row in a child list under a signed margin, with `mixed` a box of the main list behind it: a run
    that returns what the row saw and the pointer after the child."""
    capture.remargin((-22, -4, 13, 6))

    def panel():
        capture.begin_view(680, 240, 0, 0, b'panel')
        if mixed:
            # The main list really does move behind the child.
            imgui.get_window_draw_list().add_rect_filled(20, 30, 640, 90, (0.2,) * 3)
            imgui.set_cursor_screen_pos((24, 36))
            imgui.dummy(10, 10)
        imgui.set_cursor_screen_pos((0, 0))
        imgui.begin_child('guest', 660, 180, False)
        if nested:
            imgui.set_cursor_screen_pos((0, 0))
            imgui.begin_child('nested', 650, 150, False)
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(20, 30, 620, 80, (0.4,) * 3)
        imgui.set_cursor_screen_pos((27, 40))
        pressed = imgui.invisible_button('task', 567, 25)
        result = (tuple(imgui.get_mouse_pos()), imgui.is_item_hovered(), pressed,
                  tuple(imgui.get_mouse_drag_delta(0, 0)))
        if nested:
            imgui.end_child()
        imgui.end_child()
        after = tuple(imgui.get_mouse_pos())
        capture.end_view(False)
        capture.end()
        return result, after

    return panel


@pytest.mark.parametrize('nested', [False, True])
@pytest.mark.parametrize('mixed', [False, True])
def test_child_list_mouse_stays_on_drawn_row(mouse, nested, mixed):
    capture, _, frame = mouse
    panel = drawn_row(capture, nested, mixed)
    frame(panel, (200, 210))
    for x in (18, 27, 580, 593, 594):
        row, after = frame(panel, (x, 50))
        assert row[:2] == ((x, 50), 27 <= x < 594)
        if mixed and x == 580:
            assert after == (600, 54)
    frame(panel, (580, 50), True)
    assert frame(panel, (580, 50))[0][2]
    frame(panel, (18, 50), True)
    assert not frame(panel, (18, 50))[0][2]
    frame(panel, (580, 50), True)
    assert frame(panel, (15, 110), True)[0][3] == (-565, 60)
    assert not frame(panel, (15, 110))[0][2]


@pytest.mark.style_internal
@pytest.mark.parametrize('nested', [False, True])
@pytest.mark.parametrize('mixed', [False, True])
def test_child_list_mouse_stays_on_drawn_row_internal(mouse, nested, mixed):
    capture, _, frame = mouse
    panel = drawn_row(capture, nested, mixed)
    frame(panel, (200, 210))
    for x in (18, 27, 580, 593, 594):
        frame(panel, (x, 50))
        assert capture.cascaded == mixed


def test_negative_overlap_routes_press_to_last_widget():
    context = imgui.create_context()
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    io.fonts.get_tex_data_as_rgba32()
    capture = imgui.DrawCapture('overlap')
    capture.remargin((-4,) * 4)
    try:
        for down in (False, True, False):
            io.mouse_pos = (20, 18)
            io.mouse_down[0] = down
            imgui.new_frame()
            imgui.set_next_window_position(0, 0)
            imgui.set_next_window_size(400, 300)
            imgui.begin('host', flags=imgui.WINDOW_NO_TITLE_BAR)
            capture.begin_view(100, 80, 0, 0, b'buttons')
            pressed = [imgui.invisible_button(key, 50, 20) for key in ('first', 'last')]
            capture.end_view(False)
            capture.end()
            imgui.end()
            imgui.render()
        assert pressed == [False, True]
    finally:
        capture.close()
        imgui.destroy_context(context)


def test_child_window_is_hovered_after_a_frame_the_view_did_not_run_in():
    context = imgui.create_context()
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    io.fonts.get_tex_data_as_rgba32()
    capture = imgui.DrawCapture('hover')
    seen = []
    try:
        # The view runs in frames 0, 1 and 2, is cached in 3 and 4, and runs for a press in 5.
        for frame in range(6):
            io.mouse_pos = (50, 50) if frame else (500, 500)   # over the row, in the host's coordinates
            imgui.new_frame()
            imgui.set_next_window_position(0, 0)
            imgui.set_next_window_size(400, 300)
            imgui.begin('host', flags=imgui.WINDOW_NO_TITLE_BAR)
            if frame not in (3, 4):
                seen.append(run(capture))
            imgui.end()
            imgui.render()
        assert seen == [False, True, True, True]
    finally:
        capture.close()
        imgui.destroy_context(context)
