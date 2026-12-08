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


class Atlas:
    """The fonts a host would bake, and what it was asked for."""

    def __init__(self, io):
        # 18 first: ImGui's own font, the one around a view nothing was pushed for.
        self.fonts = {(size, 400): io.fonts.add_font_from_file_ttf(FILE, size) for size in sorted(SIZES, key=lambda size: size != 18)}
        self.fonts[18, 700] = io.fonts.add_font_from_file_ttf(FILE, 33)
        self.other = io.fonts.add_font_from_file_ttf(FILE, 40)     # a font the host does not tell
        self.asked = []
        self.missing = set()
        io.fonts.get_tex_data_as_rgba32()
        self.tell()

    def tell(self):
        imgui.set_style_fonts([(font, 0, size, weight) for (size, weight), font in self.fonts.items()], self.resolve)

    def resolve(self, family, size, weight):
        self.asked.append((family, size, weight))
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


def test_a_view_without_a_font_pushes_fonts_as_written(atlas):
    assert view(atlas.capture('plain'), lambda: pushed(atlas[24])) == (18, 24)
    assert atlas.asked == []


def test_a_number_is_the_size_and_a_pushed_font_keeps_its_offset(atlas):
    capture = atlas.capture('number')
    capture.refont(16)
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
    parent.refont(24)
    view(parent)
    child.refont(lambda parent: parent - 2, above=parent)
    assert view(child)[0] == 22


def test_a_style_block_is_a_font_of_its_own(atlas):
    capture = atlas.capture('block')
    capture.refont(16)

    def body():
        capture.fonts(lambda parent: parent + 4)
        capture.font_open(True, False)
        inside = imgui.get_font_size(), pushed(atlas[24])       # a font pushed in it is asked the block's rule
        capture.font_close()
        capture.fonts(16)
        return inside, imgui.get_font_size(), pushed(atlas[24])

    assert view(capture, body) == (16, ((20, 24), 16, 22))


def test_a_block_in_a_view_without_a_font_holds_until_it_closes(atlas):
    capture = atlas.capture('late')

    def body():
        before = pushed(atlas[24])
        capture.fonts(20)
        capture.font_open(True, False)
        inside = imgui.get_font_size(), pushed(atlas[24])
        capture.font_close()
        capture.fonts(on=False)
        return before, inside, pushed(atlas[24]), imgui.get_font_size()

    assert view(capture, body) == (18, (24, (20, 26), 24, 18))


def test_a_block_left_open_ends_with_the_run(atlas):
    capture = atlas.capture('open')
    capture.refont(16)

    def body():
        capture.fonts(24)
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
    capture.refont(20, 950.0 - 50.0)
    view(capture)
    assert atlas.asked[-1] == (0, 20.0, 900.0)
    capture.refont(200, 50)                                     # a number is held in the range like an answer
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
    capture.refont(16)
    assert view(capture, lambda: pushed(atlas[18])) == (18, 18)
    assert view(capture)[0] == 18
    assert atlas.asked == [(0, 16.0, 400.0)]
    atlas.missing.clear()
    atlas.tell()                                                # the host baked it
    assert view(capture)[0] == 16
    assert atlas.asked == [(0, 16.0, 400.0)] * 2


def test_a_font_the_host_did_not_tell_is_pushed_as_written(atlas):
    capture = atlas.capture('other')
    capture.refont(16)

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
    for size in (16, 20, 16):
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
    imgui.open_style_font(24, None, True, False)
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
    capture.refont(16)
    assert view(capture, lambda: imgui.style_font_inside()) == (16, 16)
    capture.refont(on=False)
    assert view(capture, lambda: imgui.style_font_inside()) == (18, 18)
    assert imgui.style_font_inside() == 18              # outside any view: the font here
