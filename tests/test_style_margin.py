"""The margin of a retained view (DrawCapture.remargin): around the view, and around each item its body lays out."""
import ctypes

import pytest

import meltygui_imgui as imgui

FOUR = (4.0, 4.0, 4.0, 4.0)
SPACING = 4.0, 8.0      # ImGui's default ItemSpacing: under an item, beside one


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


def view(capture, body, width=200.0, height=8192.0, x=0.0, y=0.0):
    """One run of a view: what its body returned, and the size it measured."""
    capture.begin_view(width, height, x, y, b'view')
    seen = body()
    measured = capture.end_view(True)[:2]
    return seen, measured


def box():
    at = imgui.get_cursor_screen_pos()
    imgui.dummy(50, 20)
    return at, imgui.get_cursor_screen_pos()


@pytest.mark.parametrize("separation", [0, 2])
@pytest.mark.parametrize("margin", [(0,) * 4, lambda: None])
def test_neutral_margin_keeps_touching_paragraph_width(frame, margin, separation):
    def invoice():
        imgui.push_style_var(imgui.STYLE_ITEM_SPACING, (0, separation))
        imgui.push_style_color(imgui.COLOR_BUTTON, 0.2, 0.2, 0.2, 1.0)
        imgui.button("Pay")
        imgui.pop_style_color()
        button = imgui.get_item_rect_size()
        imgui.text_wrapped("Payment is due within 30 days. Please include the invoice number.")
        imgui.pop_style_var()
        return button, imgui.get_item_rect_size()

    def vertices(capture):
        draw = capture.draw_list
        return ctypes.string_at(draw.vtx_buffer_data, draw.vtx_buffer_size * 20)

    base, styled = frame("plain"), frame("styled")
    plain = view(base, invoice)
    styled.remargin(margin)
    assert view(styled, invoice) == plain
    assert vertices(styled) == vertices(base)


def test_a_view_without_a_margin_is_laid_out_as_before(frame):
    (first, second), measured = view(frame('plain'), box)
    assert first == (0, 0) and second == (0, 20 + SPACING[0]) and measured == (50, 20)


@pytest.mark.parametrize('margin,gap', [(-1, 2), (-2, 0), (-4, -4)])
def test_negative_spacing_preserves_wrapped_edges(frame, margin, gap):
    capture = frame('tight')
    capture.remargin((margin,) * 4)

    def body():
        first, second = box()
        imgui.dummy(50, 20)
        imgui.same_line()
        beside = imgui.get_cursor_screen_pos()
        imgui.dummy(50, 20)
        return first, second, beside

    for _ in range(3):
        positions, measured = view(capture, body)
        assert positions == ((0, 0), (0, 20 + gap), (58 + 2 * margin, 20 + gap))
        assert measured == (108 + 2 * margin, 40 + gap)


def test_negative_child_trailing_sides_only_reduce_advance(frame):
    capture = frame('child pull')

    def body():
        imgui.set_cursor_screen_pos((5, 21))
        imgui.child_dummy(40, 20, 3, 5)
        size = imgui.get_item_rect_size()
        after = imgui.get_cursor_screen_pos()
        imgui.same_line()
        return size, after, imgui.get_cursor_screen_pos()

    assert view(capture, body) == (((40, 20), (0, 40), (50, 21)), (45, 41))


def test_negative_view_outset_only_reports_room_beyond_parent_flow(frame):
    parent, child = frame('parent'), frame('child')
    parent.remargin((-2,) * 4)
    child.remargin((-5, -2, -3, -6))
    view(parent, lambda: view(child, box))
    assert child.outset == (3, 0, 1, 4)
    child.surround(parent)
    assert view(child, box)[1] == (50, 20)
    assert child.outset == (3, 0, 1, 4)
    child.restyle(None, None, True)
    view(parent, lambda: view(child, box))
    assert child.outset is None


def test_outset_skips_zero_and_only_pulls_smaller_sides(frame):
    parent, child = frame('parent'), frame('child')
    assert child.outset is None
    parent.remargin(FOUR)
    for sides, expected in [((4, 2, 6, -3), (0, 2, 0, 7)), (FOUR, None), ((8,) * 4, None), (None, None)]:
        child.remargin(sides)
        view(parent, lambda: view(child, box))
        assert child.outset == expected
    child.close()
    assert child.outset is None


def test_negative_pushed_sides_use_previous_trailing_margin(frame):
    capture = frame('pushed')

    def body():
        imgui.dummy(40, 20)
        capture.margins((-3, -2, -5, -6))
        start = imgui.get_cursor_screen_pos()
        imgui.dummy(40, 20)
        capture.margins(None)
        after = imgui.get_cursor_screen_pos()
        imgui.same_line()
        return start, after, imgui.get_cursor_screen_pos()

    assert view(capture, body)[0] == ((0, 22), (0, 40), (43, 22))


def test_a_margin_is_around_the_view_and_around_each_item(frame):
    capture = frame('own')
    capture.remargin(FOUR)
    (first, second), measured = view(capture, box)
    assert first == (8, 8)                                  # 4 around the view, 4 around the item
    assert second == (8, 8 + 20 + SPACING[0] + 4 + 4)       # under the item, over the next
    assert measured == (8 + 50 + 8, 8 + 20 + 8)

    def beside():
        imgui.dummy(50, 20)
        imgui.same_line()
        return imgui.get_cursor_screen_pos()

    assert view(capture, beside)[0] == (8 + 50 + SPACING[1] + 4 + 4, 8)
    capture.remargin(None)
    assert view(capture, box) == (((0, 0), (0, 24)), (50, 20))


def test_a_view_in_the_flow_of_a_margin_keeps_what_the_flow_gave_it(frame):
    parent, child = frame('parent'), frame('child')
    parent.remargin(FOUR)
    child.remargin(FOUR)

    def body():
        at = imgui.get_cursor_screen_pos()
        # A view that fills its parent reaches the parent's right edge: 192 wide from 8.
        seen = view(child, lambda: (imgui.get_cursor_screen_pos(), imgui.get_content_region_available()[0], imgui.dummy(50, 20)),
                    width=192.0, x=at[0], y=at[1])
        return at, seen

    (at, ((start, room, _), measured)), _ = view(parent, body)
    assert at == (8, 8)
    assert start == (4, 4)                      # no margin of its own again: the flow placed it
    assert room == 192 - 8 - 4 - 4              # short of the parent's margin, and of its own items'
    assert measured == (4 + 50 + 4, 4 + 20 + 4)


def test_a_view_with_a_margin_in_a_view_without_one_brings_its_own(frame):
    parent, child = frame('parent'), frame('child')
    child.remargin(FOUR)
    (start, measured), _ = view(parent, lambda: view(child, imgui.get_cursor_screen_pos, width=100.0, x=10.0, y=10.0))
    assert start == (8, 8)


def test_margin_vector_is_asked_once_with_all_four_sides(frame):
    parent, child = frame('parent'), frame('child')
    asked = []

    def rule(parent, delta):
        asked.append((parent, delta))
        return parent + delta + (2, 3, 4, 5)

    parent.remargin(rule)
    child.remargin(rule)
    (outer, inner), _ = view(parent, lambda: (imgui.get_cursor_screen_pos(),
                                              view(child, imgui.get_cursor_screen_pos, width=100.0, x=4.0, y=4.0)[0]))
    assert outer == (4, 6)
    assert inner == (6, 9)
    assert asked == [((0,) * 4, (0,) * 4), ((2, 3, 4, 5), (0,) * 4)]
    with pytest.raises(TypeError, match='width'):
        parent.remargin(lambda width: 1.0)
    with pytest.raises(TypeError, match='four sides'):
        parent.remargin((1.0, 2.0))


def test_signed_style_margin_passes_its_negative_parent_to_the_next_rule(frame):
    parent, child = frame('parent'), frame('child')
    parent.remargin(lambda: -4)
    seen = []
    def inside(parent):
        seen.append(tuple(parent))
        return parent + 7
    child.remargin(inside)
    view(parent, lambda: view(child, imgui.get_cursor_screen_pos))
    assert seen == [(-4,)*4]


def test_a_pushed_margin_holds_for_the_items_until_it_is_replaced(frame):
    capture = frame('pushed')

    def body():
        imgui.dummy(50, 20)
        capture.margins(FOUR)
        inside = imgui.get_cursor_screen_pos()
        imgui.dummy(50, 20)
        capture.margins(None)
        return inside, imgui.get_cursor_screen_pos()

    (inside, after), _ = view(capture, body)
    assert inside == (4, 24 + 4)
    assert after == (0, 28 + 20 + 4 + SPACING[0])           # the last item's margin stays under it


def test_an_inset_view_paints_its_own_background(frame):
    capture = frame('painted')
    assert not capture.paint((0.2, 0.2, 0.2, 1.0), False, False)
    capture.remargin(FOUR)
    view(capture, box, width=100.0, height=40.0)
    assert capture.paint((0.2, 0.2, 0.2, 1.0), False, False)
    draw = capture.draw_list
    corners = [tuple(ctypes.c_float.from_address(draw.vtx_buffer_data + at * 20 + 4 * axis).value for axis in (0, 1))
               for at in range(4)]
    assert corners == [(4, 4), (96, 4), (96, 36), (4, 36)]
    assert ctypes.c_uint32.from_address(draw.vtx_buffer_data + 16).value == 0xFF333333
    view(capture, box)                                      # as wide and as tall as its content
    assert capture.paint((0.2, 0.2, 0.2, 0.5), True, True)
    far = tuple(ctypes.c_float.from_address(draw.vtx_buffer_data + 2 * 20 + 4 * axis).value for axis in (0, 1))
    assert far == (66 - 4, 36 - 4)


def test_a_view_that_runs_alone_takes_the_margin_now_around_it(frame):
    parent, child = frame('parent'), frame('child')
    parent.remargin(FOUR)
    child.remargin(lambda parent: parent + 2.0)
    nested = lambda: view(child, imgui.get_cursor_screen_pos, width=100.0, x=8.0, y=8.0)[0]
    assert view(parent, nested)[0] == (2 + 6, 2 + 6)        # 6 of its own, 4 of them from the flow
    parent.remargin((12.0, 12.0, 12.0, 12.0))
    view(parent, lambda: None)                              # the parent alone: the child was not run
    child.surround(parent)
    assert view(child, imgui.get_cursor_screen_pos, width=100.0, x=24.0, y=24.0)[0] == (2 + 14, 2 + 14)


def test_a_view_that_floats_is_not_in_the_flow_around_it(frame):
    parent, child = frame('parent'), frame('child')
    parent.remargin(FOUR)
    child.remargin(FOUR)
    child.restyle(None, None, True)                         # a floating window

    def floating():     # past the right edge of its parent's content, where one in the flow keeps clear
        return view(child, lambda: (imgui.get_cursor_screen_pos(), imgui.get_content_region_available()[0]),
                    width=100.0, x=150.0, y=8.0)[0]

    start, room = view(parent, floating)[0]
    assert start == (4, 4) and room == 100 - 4 - 4          # the margin around its items, and no more
    assert not child.paint((0.2, 0.2, 0.2, 1.0), False, False)


def test_a_filling_view_that_runs_alone_keeps_clear_of_the_margin_now_around_it(frame):
    parent, child = frame('parent'), frame('child')
    parent.remargin(FOUR)
    child.remargin(FOUR)
    room = lambda: imgui.get_content_region_available()[0]
    assert view(parent, lambda: view(child, room, width=192.0, x=8.0, y=8.0)[0])[0] == 192 - 8 - 4 - 4
    wide = (12.0, 12.0, 12.0, 12.0)
    parent.remargin(wide)
    child.remargin(wide)
    view(parent, lambda: None)                              # the parent alone: the child was not run
    child.surround(parent)
    alone = view(child, room, width=176.0, x=24.0, y=24.0)[0]
    assert alone == 176 - 24 - 12 - 12                      # as a run inside the parent finds it
    assert view(parent, lambda: view(child, room, width=176.0, x=24.0, y=24.0)[0])[0] == alone
