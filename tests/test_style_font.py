"""The font of a retained view (DrawCapture.refont): what its rules make of the font around it,
as the view begins, as a style block opens (font_open) and for each font its body pushes."""
from pathlib import Path

import pytest

import meltygui_imgui as imgui

# Any scalable font: the tests read which size is in force, not its glyphs.
FILES = (Path(__file__).parents[2] / 'meltygui/meltygui/resources/dejavu/DejaVuSans.ttf',
         Path('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'), Path('/usr/share/fonts/TTF/DejaVuSans.ttf'),
         Path('/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf'))
FILE = next((str(path) for path in FILES if path.is_file()), None)
pytestmark = pytest.mark.skipif(FILE is None, reason='no TrueType font to bake')
SIZES = range(10, 31)       # the sizes that are baked, at weight 400: a font's pixels are its points here
FACED = (13, 16, 18, 19, 22, 24, 26, 30)    # the sizes the other families are baked at
STOPS = (12, 4, -2, -5)   # relative to the atlas default, 18


class Atlas:
    """The fonts a host would bake, and what it was asked for."""

    def __init__(self, io):
        # 18 first: ImGui's own font, the one around a view nothing was pushed for.
        self.fonts = {(size, 400): io.fonts.add_font_from_file_ttf(FILE, size) for size in sorted(SIZES, key=lambda size: size != 18)}
        self.fonts[18, 700] = io.fonts.add_font_from_file_ttf(FILE, 33)
        self.other = io.fonts.add_font_from_file_ttf(FILE, 40)     # a font the host does not tell
        # Families 1 to 3, each baked a quarter pixel per family over its points: the size in
        # force says which is drawn (`faced`). 1 and 2 are typefaces of their own, 3 is the one of 0.
        self.faces = {family: {size: io.fonts.add_font_from_file_ttf(FILE, size + family / 4) for size in FACED}
                      for family in (1, 2, 3)}
        self.asked = []
        self.missing = set()
        io.fonts.get_tex_data_as_rgba32()
        self.tell()

    def tell(self):
        imgui.set_style_fonts([(font, 0, size, weight) for (size, weight), font in self.fonts.items()]
                              + [(font, family, size, 400) for family, sizes in self.faces.items() for size, font in sizes.items()],
                              self.resolve, (0, 1, 2, 0))

    def resolve(self, family, size, weight):
        self.asked.append((family, size, weight))
        if family:
            return self.faces[family].get(round(size))
        heavy = 700 if weight >= 550 else 400
        key = (18, 700) if heavy == 700 else (round(size), 400)
        return None if key in self.missing else self.fonts.get(key)

    def __getitem__(self, size):
        return self.fonts[size, 400]


@pytest.fixture
def atlas():
    # Made current: a context another test left behind stays the current one otherwise.
    before = imgui.get_current_context()
    context = imgui.create_context()
    imgui.set_current_context(context)
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    fonts = Atlas(io)
    imgui.forget_styles()
    imgui.new_frame()
    imgui.begin('host')
    held = []
    fonts.capture = lambda name: held.append(imgui.DrawCapture(name)) or held[-1]
    try:
        yield fonts
    finally:
        for capture in held:
            capture.close()
        imgui.end()
        imgui.render()
        imgui.set_style_fonts((), None)
        imgui.destroy_context(context)
        if before is not None:
            imgui.set_current_context(before)


def view(capture, body=lambda: None, x=0.0, y=0.0):
    """One run of a view: the size of the font it began with, and what its body returned."""
    capture.begin_view(200.0, 8192.0, x, y, b'view')
    began = imgui.get_font_size()
    seen = body()
    capture.end_view(True)
    return began, seen


def pushed(font):
    """The size in force while `font` is pushed."""
    imgui.push_font(font)
    size = imgui.get_font_size()
    imgui.pop_font()
    return size


def glyph(draw, x, y):
    """The actual glyph quad, independent of ImGui's layout metrics."""
    import ctypes
    start = draw.vtx_buffer_size
    draw.add_text(x, y, (1., 1., 1.), 'M')
    assert draw.vtx_buffer_size == start + 4
    quad = (ctypes.c_float * 20).from_address(draw.vtx_buffer_data + start * 20)
    return tuple(quad[i] for i in (2, 3, 12, 13))


def test_level_text_is_painted_at_the_fill_font_without_moving_layout(atlas):
    capture = atlas.capture('paint')
    capture.refont(lambda parent, delta: parent + delta + 1, lambda parent: parent + 50)

    def draw():
        pen = imgui.get_window_draw_list()
        before = imgui.calc_text_size('MM'), imgui.get_cursor_pos()
        pen.add_rect_filled(0, 0, 170, 110, (0., 0., 0.))
        first = glyph(pen, 5, 5)
        pen.add_rect_filled(10, 30, 140, 100, (0., 0., 0.))
        second = glyph(pen, 15, 35)
        imgui.push_font(atlas[24])
        pushed = glyph(pen, 15, 65)
        imgui.pop_font()
        assert before == (imgui.calc_text_size('MM'), imgui.get_cursor_pos())
        assert first == glyph(pen, 145, 35)
        return first, second, pushed, glyph(pen, 175, 5)

    began, painted = view(capture, draw)
    assert began == 19
    assert (0, 21, 550) in atlas.asked and (0, 27, 550) in atlas.asked
    assert painted == tuple(reference(atlas, font) for font in (atlas[20], atlas.fonts[18, 700], atlas.fonts[18, 700], atlas[19]))


def reference(atlas, font):
    def draw():
        imgui.push_font(font)
        result = glyph(imgui.get_window_draw_list(), 5, 5)
        imgui.pop_font()
        return result
    return view(atlas.capture('reference'), draw)[1]


@pytest.mark.parametrize('base,size,width', [(20, 22, 100), (16, 14, 75), (18, 24, 110)])
def test_flow_text_measures_the_painted_lines_and_places_the_next_hit(atlas, base, size, width):
    capture = atlas.capture('paragraph')
    capture.refont((base - 18, size - 18), place=0)
    text = 'MM MM MM MM MM MM'
    imgui.push_font(atlas[size])
    expected = imgui.calc_text_size(text, wrap_width=width)
    imgui.pop_font()
    for _ in range(3):
        capture.begin_view(width, 8192, 0, 0, b'flow')
        imgui.get_window_draw_list().add_rect_filled(0, 0, width, 200, (0., 0., 0.))
        imgui.text_wrapped(text)
        item = imgui.get_item_rect_size()
        imgui.invisible_button('next', 40, 12)
        top = imgui.get_item_rect_min().y
        height = capture.end_view(True)[1]
        assert item == expected
        assert top == expected.y + imgui.get_style().item_spacing.y
        assert height == top + 12


def test_box_text_matches_drawn_size_on_nested_fills_and_seated_children(atlas):
    rule = lambda parent: parent + 2
    parent, child = atlas.capture('outer'), atlas.capture('inner')
    parent.refont(rule)
    child.refont(rule, above=parent)
    expected = []
    for size in (22, 24, 26):
        imgui.push_font(atlas[size])
        expected.append(imgui.calc_text_size('sample'))
        imgui.pop_font()

    def inner():
        return imgui.core._box_text('sample'), imgui.core._box_text('sample', 2)

    def body():
        pen = imgui.get_window_draw_list()
        before = imgui.core._box_text('sample')
        pen.add_rect_filled(0, 0, 200, 100, (0., 0., 0.))
        pen.add_rect_filled(10, 5, 90, 80, (0., 0., 0.))
        return before, imgui.core._box_text('sample', 2), view(child, inner)[1]

    assert view(parent, body)[1] == (*expected[:2], tuple(expected[1:]))
    assert view(child, inner)[1] == tuple(expected[1:])
    assert imgui.core._box_text('sample') == imgui.calc_text_size('sample')


def test_box_text_scrolled_left_stays_in_its_field_font(atlas):
    capture = atlas.capture('field')
    capture.refont(lambda parent: parent + 2)

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 100, 30, (0.1,) * 3)
        draw.push_clip_rect(5, 0, 96, 30, True)
        result = glyph(draw, -4, 3)
        draw.pop_clip_rect()
        return result

    assert view(capture, body)[1] == reference(atlas, atlas[22])


def test_flow_text_extends_a_wrapping_views_own_background(atlas):
    import ctypes
    capture = atlas.capture('full width')
    capture.refont((0, 4), place=0)
    capture.begin_view(100, 8192, 0, 0, b'flow')
    draw = imgui.get_window_draw_list()
    draw.add_rect_filled(0, 0, 100, 24, (0.2,) * 3)
    imgui.text_wrapped('MM MM MM MM MM MM')
    bottom = imgui.get_item_rect_max().y
    height = capture.end_view(True)[1]
    vertices = (ctypes.c_float * 20).from_address(draw.vtx_buffer_data)
    assert max(vertices[1::5]) == bottom == height > 24


def test_flow_text_weight_and_same_line_use_the_drawn_metrics(atlas):
    capture = atlas.capture('weight')
    capture.refont(weight=(0, 300), place=0)
    imgui.push_font(atlas.fonts[18, 700])
    expected = imgui.calc_text_size('Wide')
    imgui.pop_font()
    capture.begin_view(240, 8192, 0, 0, b'weight')
    imgui.get_window_draw_list().add_rect_filled(0, 0, 240, 120, (0., 0., 0.))
    imgui.text('Wide')
    imgui.same_line()
    beside = imgui.get_cursor_screen_pos().x
    imgui.dummy(3, 4)
    height = capture.end_view(True)[1]
    assert beside == expected.x + imgui.get_style().item_spacing.x
    assert height == expected.y


def test_flow_wrap_fits_nested_margins_and_extends_the_box_once(atlas):
    import ctypes
    capture = atlas.capture('nested')
    capture.refont((0, 2, 4), place=0)
    capture.remargin(lambda kind: (5, 3, 7, 2) if kind == 'box' else None)
    text = 'MM MM MM MM MM MM'
    imgui.push_font(atlas[22])
    # The inner box starts at 10 and ends at 110. The two side margins take 12.
    expected = imgui.calc_text_size(text, wrap_width=110 - 10 - 12)
    imgui.pop_font()
    for _ in range(3):
        capture.begin_view(180, 8192, 0, 0, b'nested')
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 130, 45, (0.1,) * 3)
        start = draw.vtx_buffer_size
        draw.add_rect_filled(10, 10, 110, 40, (0.2,) * 3)
        imgui.set_cursor_screen_pos((10, 10))
        imgui.text_wrapped(text)
        item = imgui.get_item_rect_size()
        imgui.invisible_button('next', 35, 12)
        top = imgui.get_item_rect_min().y
        height = capture.end_view(True)[1]
        assert item == expected
        vertices = (ctypes.c_float * 20).from_address(draw.vtx_buffer_data + start * 20)
        assert max(vertices[1::5]) == 10 + expected.y + 6
        assert capture.grown == 10
        assert height == top + 12 + 10
        assert capture.unmap(15, top + 10 + 1) == (15, top + 1)


def test_painted_stops_and_bare_block_override(atlas):
    capture = atlas.capture('stops')
    capture.refont(STOPS, place=0)

    def draw():
        pen = imgui.get_window_draw_list()
        result = [glyph(pen, 0, 0)]
        for i in range(4):
            y = 35 * (i + 1)
            pen.add_rect_filled(0, y, 180, 250, (0., 0., 0.))
            result.append(glyph(pen, 5, y))
        capture.fonts(lambda: 24)
        capture.font_open(True, False)
        result.append(glyph(pen, 5, 160))
        capture.font_close()
        capture.fonts(STOPS)
        result.append(glyph(pen, 5, 190))
        return result

    assert view(capture, draw)[1] == [reference(atlas, atlas[n]) for n in (30, 22, 16, 13, 13, 24, 13)]


def test_painted_block_starts_at_the_font_of_the_box_under_the_text(atlas):
    capture = atlas.capture('heading')
    capture.refont(lambda parent: parent + 1)

    def draw():
        pen = imgui.get_window_draw_list()
        pen.add_rect_filled(0, 0, 100, 80, (0., 0., 0.))
        capture.fonts(lambda parent: parent + 3)
        capture.font_open(True, False)
        result = glyph(pen, 5, 5), glyph(pen, 110, 5)
        capture.font_close()
        return result

    assert view(capture, draw)[1] == (reference(atlas, atlas[23]), reference(atlas, atlas[22]))


def test_painted_immediate_root_and_its_block_close(atlas):
    pen = imgui.get_window_draw_list()
    imgui.open_style_font(lambda parent: parent + 1, None, True, False)
    try:
        pen.push_clip_rect(0, 0, 500, 500, False)
        pen.add_rect_filled(0, 0, 100, 80, (0., 0., 0.))
        painted = glyph(pen, 5, 5)
        pen.pop_clip_rect()
    finally:
        imgui.close_style_font()
    assert painted == reference(atlas, atlas[20])
    assert imgui.get_font_size() == 18


@pytest.mark.parametrize('font', [-2, (-2, -2)])
def test_painted_weight_preserves_pushed_size(atlas, font):
    capture = atlas.capture('offset')
    capture.refont(font, lambda parent: parent + 10)

    def draw():
        pen = imgui.get_window_draw_list()
        imgui.push_font(atlas[24])
        outside = glyph(pen, 110, 5)
        pen.add_rect_filled(0, 0, 100, 80, (0., 0., 0.))
        inside = glyph(pen, 5, 5)
        imgui.pop_font()
        return outside, inside

    assert view(capture, draw)[1] == (reference(atlas, atlas[22]),) * 2


def test_painted_nested_blocks_compose_on_a_box(atlas):
    capture = atlas.capture('heading')
    capture.refont(lambda parent: parent + 1)

    def draw():
        pen = imgui.get_window_draw_list()
        pen.add_rect_filled(0, 0, 100, 80, (0., 0., 0.))
        capture.fonts(lambda parent: parent + 3)
        capture.font_open(True, False)
        capture.fonts(lambda parent: parent + 4)
        capture.font_open(True, False)
        result = glyph(pen, 5, 5), glyph(pen, 110, 5)
        capture.font_close()
        capture.font_close()
        return result

    assert view(capture, draw)[1] == (reference(atlas, atlas[27]), reference(atlas, atlas[26]))


def test_painted_siblings_follow_pushes_and_rule_changes(atlas):
    capture = atlas.capture('siblings')
    capture.refont(lambda parent, delta: parent + delta + 1)

    def draw():
        pen = imgui.get_window_draw_list()
        def label(y):
            pen.add_rect_filled(0, y, 90, y + 36, (0., 0., 0.))
            return glyph(pen, 5, y + 1)
        pen.add_rect_filled(0, 0, 150, 200, (0., 0., 0.))
        first = label(5)
        imgui.push_font(atlas[24])
        second = label(50)
        imgui.pop_font()
        third = label(95)
        capture.fonts(lambda parent: parent - 3)
        return first, second, third, label(140)

    assert view(capture, draw)[1] == tuple(reference(atlas, atlas[n]) for n in (21, 27, 21, 17))


def test_painted_child_override_uses_the_fill_as_parent(atlas):
    parent, child = atlas.capture('outer'), atlas.capture('inner')
    parent.refont(lambda parent: parent + 1)
    child.refont(lambda parent: parent + 4, above=parent)

    def label():
        return glyph(imgui.get_window_draw_list(), 5, 5)

    def draw():
        pen = imgui.get_window_draw_list()
        pen.add_rect_filled(0, 0, 300, 200, (0., 0., 0.))
        return view(child, label, 10, 20)[1]

    assert view(parent, draw)[1] == reference(atlas, atlas[24])
    assert view(child, label)[1] == reference(atlas, atlas[24])


def test_painted_child_follows_its_fill_on_a_solo_run(atlas):
    parent, child = atlas.capture('outer'), atlas.capture('inner')
    rule = lambda parent: parent + 2
    parent.refont(rule)
    child.refont(rule, above=parent)

    def draw():
        pen = imgui.get_window_draw_list()
        pen.add_rect_filled(0, 0, 300, 200, (0., 0., 0.))
        pen.add_rect_filled(5, 5, 280, 180, (0., 0., 0.))
        return view(child, label, 10, 20)[1]

    def label():
        return glyph(imgui.get_window_draw_list(), 5, 5)

    assert view(parent, draw)[1] == reference(atlas, atlas[24])
    assert view(child, label)[1] == reference(atlas, atlas[24])
    assert parent.seat(child, 300, 200) == 2
    assert view(child, label)[1] == reference(atlas, atlas[22])


def test_a_view_without_a_font_pushes_fonts_as_written(atlas):
    assert view(atlas.capture('plain'), lambda: pushed(atlas[24])) == (18, 24)
    assert atlas.asked == []


def test_signed_style_font_offsets_keep_unclipped_values(atlas):
    outer = atlas.capture('small')
    outer.refont(-20, -400)
    child = atlas.capture('inside')
    observed = []
    def larger(parent):
        observed.append(parent)
        return parent + 20
    child.refont(larger, lambda parent: parent + 400, above=outer)
    assert view(outer, lambda: view(child)[0])[1] == 18
    assert observed == [-2]
    assert (0, 4, 100) in atlas.asked
    assert (0, 18, 400) in atlas.asked
    outer.refont(4)
    assert view(outer, lambda: pushed(atlas[24])) == (22, 28)
    outer.refont(0, 0)
    assert view(outer, lambda: pushed(atlas[24])) == (18, 24)


def test_signed_style_font_stops_and_relative_level(atlas):
    def body(capture):
        capture.fonts((4, 2, 0, -2))
        capture.font_open(False, False, False, False, -1)
        result = imgui.get_font_size()
        capture.font_close()
        return result
    began, seen, _ = nested(atlas, 'relative', 3, body, font=(4, 2, 0, -2))
    assert began == [(0, 22), (0, 20), (0, 18)]
    assert seen == 20


def test_a_number_shifts_the_size_and_a_pushed_font_keeps_its_offset(atlas):
    capture = atlas.capture('number')
    capture.refont(-2)
    began, sizes = view(capture, lambda: (pushed(atlas[24]), pushed(atlas[14]), imgui.get_font_size()))
    assert began == 16
    assert sizes == (22, 12, 16)            # 6 over the 18 around as written, 4 under it, and its own again
    assert imgui.get_font_size() == 18      # the font around the view is back
    capture.refont(on=False)
    assert view(capture, lambda: pushed(atlas[24])) == (18, 24)


def test_a_rule_is_asked_where_a_font_comes_into_force(atlas):
    asked = []

    def rule(parent, delta):
        asked.append((parent, delta))
        return parent + delta - 1

    capture = atlas.capture('rule')
    capture.refont(rule)
    began, sizes = view(capture, lambda: (pushed(atlas[24]), pushed(atlas[24])))
    assert began == 17 and sizes == (22, 22)
    assert asked == [(18.0, 0.0), (17.0, 6.0)]      # the view, then a font 6 larger; the same again is kept
    # A font pushed inside a pushed font is asked with that one around it.
    def nested():
        imgui.push_font(atlas[24])
        inner = pushed(atlas[20])
        imgui.pop_font()
        return inner
    assert view(capture, nested)[1] == 22 - 4 - 1
    assert asked[-1] == (22.0, -4.0)


def test_a_view_called_in_a_view_takes_the_font_in_force_there(atlas):
    parent, child = atlas.capture('parent'), atlas.capture('child')
    rule = lambda parent: parent + 2
    parent.refont(rule)
    child.refont(rule, above=parent)

    def body():
        inside = view(child, x=10.0, y=10.0)[0]
        imgui.push_font(atlas[14])              # 2 over the 20 it is in, whatever it was written as
        under = view(child, x=10.0, y=10.0)[0]
        imgui.pop_font()
        return inside, under

    assert view(parent, body) == (20, (22, 24))
    assert view(child, x=10.0, y=10.0)[0] == 24         # alone: as its last run in the parent found it
    assert imgui.get_font_size() == 18


def test_a_view_that_never_ran_in_the_view_around_it_takes_that_views_font(atlas):
    parent, child = atlas.capture('parent'), atlas.capture('child')
    parent.refont(6)
    view(parent)
    child.refont(lambda parent: parent - 2, above=parent)
    assert view(child)[0] == 22


def test_ordered_blocks_rebase_the_authored_difference(atlas):
    capture = atlas.capture("layers")

    def draw():
        pair = lambda: (imgui.get_font_size(), pushed(atlas[12]))
        samples = [pair()]
        capture.fonts(6)
        capture.font_open(True, False)
        samples.append(pair())
        capture.font_close()
        capture.fonts(lambda parent, delta: parent + (delta - 2 if delta else 6))
        capture.font_open(True, False)
        samples.append(pair())
        capture.fonts(2)
        capture.font_open(True, False)
        samples.append(pair())
        capture.font_close()
        capture.font_close()
        capture.fonts(on=False)
        samples.append(pair())
        return samples

    assert view(capture, draw)[1] == [(18, 12), (24, 18), (24, 16), (26, 18), (18, 12)]

def test_a_style_block_is_a_font_of_its_own(atlas):
    capture = atlas.capture('block')
    capture.refont(-2)

    def body():
        capture.fonts(lambda parent: parent + 4)
        capture.font_open(True, False)
        inside = imgui.get_font_size(), pushed(atlas[24])       # a font pushed in it is asked the block's rule
        capture.font_close()
        capture.fonts(-2)
        return inside, imgui.get_font_size(), pushed(atlas[24])

    assert view(capture, body) == (16, ((20, 24), 16, 22))


def test_a_block_in_a_view_without_a_font_holds_until_it_closes(atlas):
    capture = atlas.capture('late')

    def body():
        before = pushed(atlas[24])
        capture.fonts(2)
        capture.font_open(True, False)
        inside = imgui.get_font_size(), pushed(atlas[24])
        capture.font_close()
        capture.fonts(on=False)
        return before, inside, pushed(atlas[24]), imgui.get_font_size()

    assert view(capture, body) == (18, (24, (20, 26), 24, 18))


def test_a_block_left_open_ends_with_the_run(atlas):
    capture = atlas.capture('open')
    capture.refont(-2)

    def body():
        capture.fonts(8)
        capture.font_open(True, False)
        imgui.push_font(atlas[20])

    view(capture, body)
    assert imgui.get_font_size() == 18
    assert view(capture) == (16, None)


def test_a_weight_is_relative_the_same_way(atlas):
    capture = atlas.capture('weight')
    capture.refont(weight=lambda parent, delta: parent + delta + 300)
    assert view(capture)[0] == 33                               # the one font of weight 700
    assert atlas.asked[-1] == (0, 18.0, 700.0)
    capture.refont(2, 500)
    view(capture)
    assert atlas.asked[-1] == (0, 20.0, 900.0)
    capture.refont(200, -350)                                     # a number is held in the range like an answer
    view(capture)
    assert atlas.asked[-1] == (0, 96.0, 100.0)


def test_a_size_is_kept_in_the_range_fonts_are_baked_in(atlas):
    capture = atlas.capture('range')
    capture.refont(lambda: 500)
    view(capture)
    assert atlas.asked[-1] == (0, 96.0, 400.0)
    capture.refont(lambda: -3)
    view(capture)
    assert atlas.asked[-1] == (0, 4.0, 400.0)
    capture.refont(lambda parent: None)                         # None: as written
    assert view(capture)[0] == 18


def test_a_font_that_is_not_baked_is_drawn_as_the_one_around_it_and_asked_once_per_bake(atlas):
    atlas.missing.add((16, 400))
    capture = atlas.capture('late')
    capture.refont(-2)
    assert view(capture, lambda: pushed(atlas[18])) == (18, 18)
    assert view(capture)[0] == 18
    assert atlas.asked == [(0, 16.0, 400.0)]
    atlas.missing.clear()
    atlas.tell()                                                # the host baked it
    assert view(capture)[0] == 16
    assert atlas.asked == [(0, 16.0, 400.0)] * 2


def test_a_font_the_host_did_not_tell_is_pushed_as_written(atlas):
    capture = atlas.capture('other')
    capture.refont(-2)

    def body():
        imgui.push_font(atlas.other)
        sizes = imgui.get_font_size(), pushed(atlas[24])        # what is pushed over it sees the 16 under it
        imgui.pop_font()
        return sizes

    assert view(capture, body) == (16, (40, 22))


def test_a_rule_that_raises_is_raised_as_the_buffers_are_read(atlas):
    capture = atlas.capture('raises')
    capture.refont(lambda parent: parent / 0)
    capture.begin_view(200.0, 100.0, 0.0, 0.0, b'view')
    assert imgui.get_font_size() == 18
    capture.end_view(False)
    capture.end()
    with pytest.raises(ZeroDivisionError):
        capture.buffers()


def test_a_view_without_a_rule_begins_alone_with_the_font_around_its_call(atlas):
    """A host reads the font in force at a view's call as a number and tells the view's capture:
    alone, the view begins with that font, where ImGui has the host's."""
    outer, inner = atlas.capture('outer'), atlas.capture('inner')
    seen = {}

    def body():
        imgui.push_font(atlas[24])
        seen['token'] = imgui.style_font()
        inner.around(seen['token'])
        seen['inside'] = view(inner, lambda: pushed(atlas[14]))
        imgui.pop_font()
        seen['after'] = imgui.style_font()

    view(outer, body)
    assert seen['inside'] == (24, 14)                   # no rule: the fonts its body pushes are as written
    assert seen['token'] != seen['after'] and 0 not in (seen['token'], seen['after'])
    assert view(inner, lambda: pushed(atlas[14])) == (24, 14)
    assert imgui.get_font_size() == 18                  # and the host's font is back
    inner.around(seen['after'])
    assert view(inner) == (18, None)


def test_the_number_of_a_font_tells_sizes_as_written_and_as_styled_apart(atlas):
    capture = atlas.capture('number')
    tokens = []
    for size in (-2, 2, -2):
        capture.refont(size)
        view(capture, lambda: tokens.append(imgui.style_font()))
    assert tokens[0] == tokens[2] != tokens[1]
    plain = imgui.style_font()                          # 18 as written is another font than 18 styled to 16
    assert plain not in tokens
    imgui.push_font(atlas.other)                        # a font the host did not tell has a number too
    other = imgui.style_font()
    imgui.pop_font()
    assert other not in (0, plain)


def test_the_number_of_a_font_is_asked_anew_after_the_host_told_other_fonts(atlas):
    """`style_font` keeps its last answer for the calls under one font (a host asks at every view
    call); what the host tells after a bake ends it."""
    plain = imgui.style_font()
    assert plain == imgui.style_font() != 0
    imgui.push_font(atlas.other)
    other = imgui.style_font()
    assert other == imgui.style_font() and other not in (0, plain)
    imgui.set_style_fonts([(atlas.other, 0, 40, 400)], atlas.resolve)      # the host tells it now, and no other
    told = imgui.style_font()
    imgui.pop_font()
    assert told not in (0, plain, other)
    assert imgui.style_font() not in (0, plain, told)                       # the 18 it no longer tells
    atlas.tell()
    assert imgui.style_font() == plain


def test_a_style_opened_outside_a_view_is_the_font_of_the_text_there_and_of_the_views_called(atlas):
    capture = atlas.capture('called')
    capture.refont(lambda parent: parent + 2)
    imgui.open_style_font(6, None, True, False)
    assert imgui.get_font_size() == 24
    assert pushed(atlas[20]) == 26                      # a font pushed there keeps its offset: 2 over the 18 around
    capture.around(imgui.style_font())
    assert view(capture) == (26, None)                  # a view called there begins with it
    imgui.open_style_font(lambda parent: parent - 4, 700, True, True)
    assert imgui.get_font_size() == 33                  # the one bold face the atlas has: its weight took
    imgui.close_style_font()
    assert imgui.get_font_size() == 24
    imgui.close_style_font()
    assert imgui.get_font_size() == 18 and pushed(atlas[20]) == 20
    imgui.close_style_font()                            # one too many ends nothing


def test_the_font_of_a_view_called_here_is_asked_ahead(atlas):
    """What lays out the views it calls: a rule that makes each view larger gives them another
    size than its own; a number is the view's own, and the views inside keep it."""
    capture = atlas.capture('ahead')
    capture.refont(lambda parent: parent + 4)
    assert view(capture, lambda: (imgui.style_font_inside(), imgui.style_font_inside(2))) == (22, (26, 30))
    capture.refont(-2)
    assert view(capture, lambda: imgui.style_font_inside()) == (16, 16)
    capture.refont(on=False)
    assert view(capture, lambda: imgui.style_font_inside()) == (18, 18)
    assert imgui.style_font_inside() == 18              # outside any view: the font here


def faced():
    """(family, size) of the font in force (Atlas.faces)."""
    pixels = imgui.get_font_size()
    return round(pixels % 1 * 4), int(pixels)


def nested(atlas, name, depth, innermost=lambda capture: None, **rules):
    """Views called one in the other under `rules`, the first where the stops are written: what
    each began with, outermost first, what `innermost` returned in the last, and their captures."""
    captures = [atlas.capture(f'{name}{at}') for at in range(depth)]
    for at, capture in enumerate(captures):
        capture.refont(above=captures[at - 1] if at else None, place=None if at else 0, **rules)
    began = []

    def run(at):
        def body():
            began.append(faced())
            return run(at + 1) if at + 1 < depth else innermost(captures[at])
        return view(captures[at], body, x=1.0 * at, y=1.0 * at)[1]
    return began, run(0), captures


def test_each_view_is_one_stop_further_and_the_last_stop_holds(atlas):
    began, _, _ = nested(atlas, 'stops', 6, font=STOPS)
    assert began == [(0, 30), (0, 22), (0, 16), (0, 13), (0, 13), (0, 13)]
    assert imgui.get_font_size() == 18
    with pytest.raises(ValueError):
        atlas.capture('none').refont(font=())


def test_lists_of_other_lengths_each_hold_their_last_value(atlas):
    began, _, _ = nested(atlas, 'lengths', 4, font=STOPS, weight=(300, 0), face=(1, 0))
    assert began == [(1, 30), (0, 22), (0, 16), (0, 13)]
    assert atlas.asked == [(1, 30.0, 700.0), (0, 22.0, 400.0), (0, 16.0, 400.0), (0, 13.0, 400.0)]


def test_between_two_stops_size_and_weight_blend_and_the_family_is_the_nearer(atlas):
    began, _, _ = nested(atlas, 'blend', 4, font=STOPS, weight=(300, 0), face=(1, 0), level=lambda parent: parent + 0.5)
    # Places 0, 0.5, 1 and 1.5: the rule is the step of the views inside, not of the one the stops are written above.
    assert atlas.asked == [(1, 30.0, 700.0), (0, 26.0, 550.0), (0, 22.0, 400.0), (0, 19.0, 400.0)]
    assert began[0] == (1, 30) and began[2:] == [(0, 22), (0, 19)]
    atlas.asked.clear()
    nested(atlas, 'near', 2, font=STOPS, face=(1, 0), level=lambda parent: parent + 0.25)
    assert atlas.asked[-1] == (1, 28.0, 400.0)         # a quarter of the way: still the first family


def test_a_block_moves_its_place_by_the_rule_or_to_a_number_and_is_held_within_the_stops(atlas):
    climb, far = lambda parent: parent - 1, lambda parent: parent - 5

    def body(capture):
        seen = [faced()]
        for rule, place in ((climb, None), (None, -2), (far, None), (lambda parent: parent + 9, None)):
            capture.fonts(STOPS, None, True, None, rule)
            capture.font_open(False, False, False, rule is not None, place)
            seen.append(faced())
            capture.font_close()
        capture.fonts(STOPS, None, True)
        capture.font_open(False, True)                  # a block that gives no place keeps it
        seen.append(faced())
        capture.font_close()
        return seen + [faced()]

    _, seen, _ = nested(atlas, 'block', 3, body, font=STOPS)
    assert seen == [(0, 16), (0, 22), (0, 30), (0, 30), (0, 13), (0, 16), (0, 16)]


def test_a_pushed_font_keeps_the_place_and_its_offset(atlas):
    inner = atlas.capture('under')
    inner.refont(font=STOPS)

    def body(capture):
        larger = pushed(atlas[24])                      # 6 over the 18 around as written
        imgui.push_font(atlas[24])
        inner.refont(font=STOPS, above=capture)
        called = view(inner, x=5.0, y=5.0)[0]           # one stop on from the place of the pushed font
        imgui.pop_font()
        return larger, called

    began, seen, _ = nested(atlas, 'push', 2, body, font=STOPS)
    assert began == [(0, 30), (0, 22)] and seen == (28, 22)


def test_a_family_holds_for_the_typeface_around_and_another_typeface_keeps_its_own(atlas):
    capture, child = atlas.capture('face'), atlas.capture('inside')
    capture.refont(face=1)
    child.refont(above=capture)                         # a name is the view's: the views inside keep the family around them

    def pushes():
        seen = [faced()]
        for font in (atlas[24], atlas.faces[2][16], atlas.faces[3][24]):
            imgui.push_font(font)
            seen.append(faced())
            imgui.pop_font()
        return seen

    def body():
        return pushes(), view(child, pushes, x=5.0, y=5.0)[1]

    # Its own text, a larger font of the same typeface, a code font, and the typeface of the first in another family.
    assert view(capture, body)[1] == ([(1, 18), (1, 24), (2, 16), (1, 24)],) * 2
    capture.refont(on=False)
    assert view(capture, pushes)[1] == [(0, 18), (0, 24), (2, 16), (3, 24)]


def test_a_family_rule_is_asked_with_the_family_around_and_the_family_written(atlas):
    asked = []

    def rule(parent, delta):
        asked.append((parent, delta))
        return delta if delta else 2.0                  # the first typeface is drawn in family 2, any other as written

    capture = atlas.capture('rule')
    capture.refont(face=rule)
    seen = view(capture, lambda: (faced(), pushed(atlas[24]), pushed(atlas.faces[1][16])))[1]
    assert seen == ((2, 18), 24.5, 16.25)
    assert asked == [(0.0, 0.0), (2.0, 0.0), (2.0, 1.0)]
    # -1 is the family around the font, None the family as written.
    capture.refont(face=lambda parent, delta: -1.0)
    assert view(capture, lambda: (faced(), pushed(atlas.faces[1][16])))[1] == ((0, 18), 16.25)
    outer = atlas.capture('outer')
    outer.refont(face=1)
    capture.refont(face=lambda: None, above=outer)
    assert view(outer, lambda: view(capture, faced, x=5.0, y=5.0)[1])[1] == (0, 18)
    capture.refont(face=lambda: -1.0, above=outer)
    assert view(outer, lambda: view(capture, faced, x=5.0, y=5.0)[1])[1] == (1, 18)


def test_a_stop_that_is_no_family_keeps_the_family_around(atlas):
    began, _, _ = nested(atlas, 'gap', 4, font=(0,), face=(1, -1, 0, -1))
    assert began == [(1, 18), (1, 18), (0, 18), (0, 18)]


def test_the_number_of_a_font_tells_places_and_families_apart_and_a_view_alone_begins_as_called(atlas):
    tokens = []
    began, _, captures = nested(atlas, 'token', 3, lambda capture: tokens.append(imgui.style_font()), font=(0, 0, 0), face=(1, 1, 0))
    assert began == [(1, 18), (1, 18), (0, 18)]
    # The same size and family on another place is another font: a view under it steps from there.
    view(captures[0], lambda: tokens.append(imgui.style_font()))
    view(captures[0], lambda: view(captures[1], lambda: tokens.append(imgui.style_font()), x=1.0, y=1.0))
    assert len(set(tokens)) == 3 and 0 not in tokens
    # Alone, each begins with what its last run in the view around it found there.
    assert [view(capture, faced)[1] for capture in captures] == began
    assert imgui.get_font_size() == 18


def test_the_font_of_a_view_called_here_is_asked_ahead_on_the_stops(atlas):
    _, seen, _ = nested(atlas, 'ahead', 1, lambda capture: (imgui.style_font_inside(), imgui.style_font_inside(2), imgui.style_font_inside(9)),
                        font=STOPS, face=(1, 0))
    assert seen == (22, 16, 13)
    _, seen, _ = nested(atlas, 'half', 1, lambda capture: imgui.style_font_inside(), font=STOPS, level=lambda parent: parent + 0.5)
    assert seen == 26


def test_stops_written_outside_a_view_are_the_text_there_and_the_views_called_step_on(atlas):
    capture = atlas.capture('called')
    capture.refont(font=STOPS, face=(1, 0))
    imgui.open_style_font(STOPS, None, True, False, (1, 0), None, True, False, 0)
    assert faced() == (1, 30) and pushed(atlas[14]) == 26.25     # the text there, and a pushed font 4 under it
    capture.around(imgui.style_font())
    assert view(capture, faced) == (22, (0, 22))
    imgui.open_style_font(STOPS, None, False, False, (1, 0), lambda parent: parent + 2, False, True)
    assert faced() == (0, 16)                                    # a block there moves by its rule
    imgui.close_style_font()
    assert faced() == (1, 30)
    imgui.close_style_font()
    assert faced() == (0, 18)
