"""Levels from pushes (relative_style.h: Style::push, pop, box, ui) and the flags that choose, per
property, at which kinds of level it steps (style_flags). Fonts are drawing, not layout: a body
measures unstyled, and the capture draws its text at the styled font and reflows what holds it.

Each test sets the flags it needs; the fixture puts every property back at every kind."""
import ctypes

import pytest

import meltygui_imgui as imgui
from test_style_font import FILE, Atlas

pytestmark = pytest.mark.skipif(FILE is None, reason='no TrueType font to bake')

KINDS = ('view', 'style', 'id', 'group', 'clip', 'background', 'window', 'widget')
PROPERTIES = ('background', 'radius', 'outline', 'margin', 'font', 'weight', 'face', 'level')


def flags(**given):
    """Tell the binding where each property steps: a tuple of kind names, every kind when not given."""
    imgui.style_flags(*(sum(1 << KINDS.index(kind) for kind in given.get(name, KINDS) if kind in KINDS)
                        for name in PROPERTIES))


def step(parent, delta):
    return parent + delta + 0.1


def smaller(parent, delta):
    return parent + delta - 2


@pytest.fixture
def scene():
    before = imgui.get_current_context()
    context = imgui.create_context()
    imgui.set_current_context(context)
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    fonts = Atlas(io)
    imgui.set_style_curve(64.0, 16.0)
    imgui.forget_styles()
    flags()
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
        flags()
        imgui.destroy_context(context)
        if before is not None:
            imgui.set_current_context(before)


def vertices(capture, at=0):
    """(x, y, u, v, colour) of every vertex of a draw list: a capture's (its own, or its child
    window `at`), or a draw list itself."""
    draw = capture.draw_lists[at] if isinstance(capture, imgui.DrawCapture) else capture
    data = draw.vtx_buffer_data
    out = []
    for at in range(draw.vtx_buffer_size):
        x, y, u, v = (ctypes.c_float.from_address(data + at * 20 + 4 * i).value for i in range(4))
        out.append((x, y, u, v, ctypes.c_uint32.from_address(data + at * 20 + 16).value))
    return out


def grey(packed):
    """The shade of a grey vertex colour, to the hundredth: a colour is written and drawn as a
    byte, so a shade of hundredths comes back within 1/255 of itself."""
    r, g, b = packed & 0xFF, packed >> 8 & 0xFF, packed >> 16 & 0xFF
    assert packed & 0x80000000 and max(r, g, b) - min(r, g, b) <= 1, hex(packed)
    return round(g / 255, 2)


def glyphs(capture, at=0):
    """The text drawn, by drawn grey: {grey byte: (height of its tallest glyph, top, bottom, left, right)}."""
    found = {}
    listed = vertices(capture, at)
    white = imgui.get_font_tex_uv_white_pixel()
    for at in range(0, len(listed) - 3, 4):
        quad = listed[at:at + 4]
        if any(abs(u - white[0]) < 1e-6 and abs(v - white[1]) < 1e-6 for _, _, u, v, _ in quad):
            continue
        # A glyph is a quad of one colour whose corners are apart on the texture both ways (a
        # textured line's are one row of it).
        if len({col for *_, col in quad}) != 1 or quad[0][2] == quad[2][2] or quad[0][3] == quad[2][3]:
            continue
        key = grey_or_none(quad[0][4])
        if key is None:
            continue        # brighter than white (ImGui's own text stepped up): no shade of these tests
        top, bottom = min(y for _, y, *_ in quad), max(y for _, y, *_ in quad)
        left, right = min(x for x, *_ in quad), max(x for x, *_ in quad)
        tall, low, high, near, far = found.get(key, (0.0, 1e9, -1e9, 1e9, -1e9))
        found[key] = (max(tall, bottom - top), min(low, top), max(high, bottom), min(near, left), max(far, right))
    return found


def tall(scene, size, text):
    """How tall the tallest glyph of `text` is at a baked `size`, drawn unstyled: compared with
    the same text drawn styled (glyphs are of other heights)."""
    capture = imgui.DrawCapture(f'tall-{size}')
    capture.begin(400, 100)
    imgui.push_font(scene[size])
    imgui.get_window_draw_list().add_text(0, 0, imgui.get_color_u32_rgba(0.5, 0.5, 0.5, 1), text)
    imgui.pop_font()
    capture.end()
    height = glyphs(capture)[0.5][0]
    capture.close()
    return height


def text(label, shade):
    """ImGui text of a grey written `shade`: found again by its drawn grey (`glyphs`)."""
    imgui.text_colored(label, shade, shade, shade)


def button(label):
    """An ImGui button in opaque greys: its frame is a box (a level of kind background) and its
    label a grey (`glyphs`)."""
    for colour in (imgui.COLOR_BUTTON, imgui.COLOR_BUTTON_HOVERED, imgui.COLOR_BUTTON_ACTIVE):
        imgui.push_style_color(colour, 0.25, 0.25, 0.25, 1.0)
    imgui.push_style_color(imgui.COLOR_TEXT, 0.7, 0.7, 0.7, 1.0)
    pressed = imgui.button(label)
    imgui.pop_style_color(4)
    return pressed


def byte(shade):
    return round(shade, 2)


def styled(capture, body, width=400.0, height=300.0, font=smaller, rule=step):
    capture.restyle(rule)
    if font is not None:
        capture.refont(font)
    capture.begin_view(width, height, 0.0, 0.0, b'view')
    seen = body()
    capture.end_view(True)
    return seen


# --- Lukas's examples: background and font at every kind -----------------------------------------

def test_example_1_pushes_with_no_ui_between_are_one_level(scene):
    capture = scene.capture('one')

    def body():
        text('view', 0.3)
        imgui.push_id('a')
        imgui.begin_group()
        imgui.push_clip_rect(0, 0, 400, 300, True)
        text('level 1', 0.5)
        imgui.pop_clip_rect()
        imgui.end_group()
        imgui.pop_id()

    styled(capture, body)
    drawn = glyphs(capture)
    # The view is one step over the window, the run one step over the view.
    assert set(drawn) == {byte(0.4), byte(0.7)}
    assert drawn[byte(0.4)][0] == tall(scene, 16, 'view')
    assert drawn[byte(0.7)][0] == tall(scene, 14, 'level 1')


def test_example_2_ui_between_pushes_makes_two_levels(scene):
    capture = scene.capture('two')

    def body():
        imgui.push_id('a')
        imgui.begin_group()
        text('level 1', 0.3)
        imgui.push_clip_rect(0, 0, 400, 300, True)
        text('level 2', 0.5)
        imgui.pop_clip_rect()
        imgui.end_group()
        imgui.pop_id()

    styled(capture, body)
    drawn = glyphs(capture)
    assert set(drawn) == {byte(0.5), byte(0.8)}
    assert drawn[byte(0.5)][0] == tall(scene, 14, 'level 1')
    assert drawn[byte(0.8)][0] == tall(scene, 12, 'level 2')


def pop_example():
    imgui.begin_group()
    imgui.push_id('a')
    text('level2', 0.3)
    imgui.pop_id()
    text('level1', 0.5)
    imgui.end_group()


def test_the_pop_example_splits_the_run_in_the_same_run(scene):
    capture = scene.capture('pops')
    styled(capture, pop_example)
    drawn = glyphs(capture)
    # level2 is two below the view, level1 one: both right in the first run, fonts included.
    assert set(drawn) == {byte(0.6), byte(0.7)}
    assert drawn[byte(0.6)][0] == tall(scene, 12, 'level2')
    assert drawn[byte(0.7)][0] == tall(scene, 14, 'level1')
    assert not capture.moved            # nothing left for a run in the next frame
    styled(capture, pop_example)        # the next run opens the split as it is pushed
    assert glyphs(capture) == drawn
    assert not capture.moved


def test_a_loop_of_pushes_makes_siblings_and_asks_the_rule_once_for_them(scene):
    asked = []

    def counted(parent, delta):
        asked.append(tuple(parent))
        return parent + delta + 0.1

    capture = scene.capture('loop')

    def body():
        for i in range(10):
            text('outer', 0.3)
            imgui.push_id(str(i))
            text('inner', 0.5)
            imgui.pop_id()
            text('outer', 0.3)

    styled(capture, body, rule=counted)
    drawn = glyphs(capture)
    assert set(drawn) == {byte(0.4), byte(0.7)}             # not accumulating
    assert drawn[byte(0.7)][0] == tall(scene, 14, 'inner')
    assert len(asked) == 2                                  # the view, and its ten children once


# --- Structure ----------------------------------------------------------------------------------

def test_a_pop_ends_the_run_and_nested_pushes_with_nothing_between_are_one(scene):
    capture = scene.capture('siblings')

    def body():
        imgui.push_id('a')
        imgui.pop_id()
        imgui.push_id('b')              # after a pop: a sibling, not a member of a's run
        imgui.push_id('c')              # and c joins b
        text('bc', 0.5)
        imgui.pop_id()
        imgui.pop_id()

    styled(capture, body, font=None)
    assert set(glyphs(capture)) == {byte(0.7)}


def test_the_box_rule(scene):
    capture = scene.capture('boxes')

    def body():
        draw = imgui.get_window_draw_list()
        imgui.push_id('joins')
        draw.add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))       # in the run: its box
        draw.add_text(4, 4, imgui.get_color_u32_rgba(0.30, 0.30, 0.30, 1), 'a')
        imgui.pop_id()
        draw.add_text(4, 50, imgui.get_color_u32_rgba(0.32, 0.32, 0.32, 1), 'b')      # the view's
        draw.add_rect_filled(0, 60, 100, 100, (0.2, 0.2, 0.2))     # after UI: a level of its own
        draw.add_text(4, 64, imgui.get_color_u32_rgba(0.34, 0.34, 0.34, 1), 'c')
        draw.add_text(4, 120, imgui.get_color_u32_rgba(0.36, 0.36, 0.36, 1), 'd')     # outside it: ended
        imgui.push_id('scope')
        draw.add_text(4, 130, imgui.get_color_u32_rgba(0.38, 0.38, 0.38, 1), 'e')
        draw.add_rect_filled(0, 140, 100, 200, (0.2, 0.2, 0.2))    # a lone box in that scope
        imgui.pop_id()
        draw.add_text(4, 150, imgui.get_color_u32_rgba(0.40, 0.40, 0.40, 1), 'f')     # inside it, after the pop
        imgui.push_id('two')
        draw.add_rect_filled(0, 210, 100, 290, (0.2, 0.2, 0.2))    # the run's box
        draw.add_rect_filled(10, 220, 90, 280, (0.2, 0.2, 0.2))    # a second box in the run nests
        draw.add_text(14, 224, imgui.get_color_u32_rgba(0.42, 0.42, 0.42, 1), 'g')
        imgui.pop_id()

    styled(capture, body, font=None)
    drawn = glyphs(capture)
    expected = {
        'a': 0.30 + 0.2,        # the run with its box is one level under the view
        'b': 0.32 + 0.1,        # the view
        'c': 0.34 + 0.2,        # the lone box, one under the view
        'd': 0.36 + 0.1,        # ended by UI outside it
        'e': 0.38 + 0.2,        # the scope's
        'f': 0.40 + 0.1,        # ended with its scope
        'g': 0.42 + 0.3,        # in the second box of the run, one under the run's
    }
    assert set(drawn) == {byte(shade) for shade in expected.values()}
    fills = [grey(col) for *_, col in vertices(capture)[:4]]
    assert fills[0] == byte(0.2 + 0.2)


def test_a_view_right_after_a_push_is_one_level_deeper_and_sits_on_the_level_at_its_call(scene):
    parent, child = scene.capture('parent'), scene.capture('child')
    child.restyle(step)

    def body():
        imgui.push_id('around')
        child.begin_view(100, 40, 10, 10, b'child')
        text('in child', 0.5)
        child.end_view(True)
        imgui.pop_id()

    styled(parent, body, font=None)
    # parent view, the push around the call, the child view: three over the window.
    assert set(glyphs(child)) == {byte(0.8)}
    assert not child.moved


def test_a_view_called_after_a_widget_sits_beside_its_frame_not_on_it(scene):
    """A widget's frame is a level of its own (a box inside the item, drawn after it was added)
    that ends at the next view call: the view sits on the level around the widget."""
    parent, child = scene.capture('parent'), scene.capture('child')
    child.restyle(step)

    def body():
        button('go')
        child.begin_view(100, 40, 10, 40, b'child')
        text('in child', 0.5)
        child.end_view(True)

    styled(parent, body, font=None)
    # parent view and the child view over the window, not the button's frame between them.
    assert set(glyphs(child)) == {byte(0.7)}


def test_a_push_after_a_widget_is_not_on_its_frame(scene):
    """The code's next push ends the frame too: a block opened after a button is on the level
    around the button, not in its frame (a margin there would be the frame's)."""
    capture = scene.capture('after')

    def body():
        button('go')
        imgui.push_id('after')
        text('after', 0.5)
        imgui.pop_id()

    styled(capture, body, font=None)
    # the view and the push over the window: two steps, not three with the frame between.
    assert byte(0.7) in set(glyphs(capture)) and byte(0.8) not in set(glyphs(capture))


def test_end_closes_the_levels_of_begin_and_a_popup_sits_on_the_ground_of_its_view(scene):
    capture = scene.capture('windows')
    lists = {}

    def body():
        imgui.begin_child('inside', 100, 60)
        text('child window', 0.3)
        imgui.end_child()
        text('after', 0.5)
        imgui.push_id('deeper')
        imgui.begin_tooltip()
        lists['tip'] = imgui.get_window_draw_list()
        text('tip', 0.2)
        imgui.end_tooltip()
        imgui.pop_id()

    styled(capture, body, font=None)
    drawn = glyphs(capture)
    assert byte(0.6) in drawn                   # after End: the view's level again
    assert byte(0.6) in drawn and byte(0.3 + 0.3) in drawn
    # The tooltip's two window levels over the view's ground, not over the push it was declared in.
    assert set(glyphs(lists['tip'])) == {byte(0.2 + 0.2)}


def test_an_image_of_a_child_and_a_clip_on_another_list_make_no_level(scene):
    capture = scene.capture('images')

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_child_image(imgui.get_io().fonts.texture_id, 0, 0, 50, 50, 0, 0, 50, 50)
        imgui.get_foreground_draw_list().push_clip_rect(0, 0, 10, 10)
        text('view', 0.5)
        imgui.get_foreground_draw_list().pop_clip_rect()

    styled(capture, body, font=None)
    assert set(glyphs(capture)) == {byte(0.6), 1.0}     # the image as written


# --- Flags ---------------------------------------------------------------------------------------

def kinds_scene(capture, child):
    """One level of each kind, each with a text of its own shade: {name: shade}."""
    shades = {}

    def body():
        draw = imgui.get_window_draw_list()
        for name, shade in (('view', 0.30),):
            text(name, shade)
        imgui.push_id('id')
        text('id', 0.31)
        imgui.pop_id()
        imgui.begin_group()
        text('group', 0.32)
        imgui.end_group()
        imgui.push_clip_rect(0, 0, 400, 300, True)
        text('clip', 0.33)
        imgui.pop_clip_rect()
        capture.rules(step)
        capture.push(('background',))
        text('style', 0.35)
        capture.pop()
        imgui.begin_child('window', 100, 40)
        text('window', 0.36)
        imgui.end_child()
        child.begin_view(100, 30, 0, 200, b'child')
        text('child view', 0.37)
        child.end_view(True)
        # Last: a box after UI is a level of its own, and what follows it inside it is on it.
        draw.add_rect_filled(0, 240, 200, 280, (0.2, 0.2, 0.2))
        draw.add_text(4, 244, imgui.get_color_u32_rgba(0.34, 0.34, 0.34, 1), 'background')

    styled(capture, body, font=None)
    return {'view': 0.30, 'id': 0.31, 'group': 0.32, 'clip': 0.33, 'background': 0.34, 'style': 0.35,
            'window': 0.36, 'child': 0.37}


# How many levels of the kind step under each text of kinds_scene.
STEPPED = {
    'view': {'view': 1, 'id': 1, 'group': 1, 'clip': 1, 'background': 1, 'style': 1, 'window': 1, 'child': 2},
    'id': {'id': 1}, 'group': {'group': 1}, 'clip': {'clip': 1}, 'background': {'background': 1},
    'style': {'style': 1}, 'window': {'window': 1},
}


def all_glyphs(capture):
    found = {}
    for at in range(len(capture.draw_lists)):
        found.update(glyphs(capture, at))
    return found


@pytest.mark.parametrize('kind', tuple(STEPPED))
def test_only_the_levels_of_a_kind_in_its_flags_step(scene, kind):
    flags(background=(kind,))
    capture, child = scene.capture('kinds'), scene.capture('child')
    child.restyle(step)
    shades = kinds_scene(capture, child)
    drawn = {**all_glyphs(capture), **glyphs(child)}
    for name, shade in shades.items():
        assert byte(shade + 0.1 * STEPPED[kind].get(name, 0)) in drawn, (name, sorted(drawn))


def test_the_pushes_of_a_view_call_are_view_only(scene):
    flags(background=('id',))
    parent, child = scene.capture('parent'), scene.capture('child')
    child.restyle(step)

    def body():
        child.begin_view(100, 40, 0, 0, b'child')
        text('child', 0.5)
        child.end_view(True)

    styled(parent, body, font=None)
    assert set(glyphs(child)) == {byte(0.5)}


def test_missing_steps_everywhere_and_empty_never(scene):
    flags(background=())
    capture = scene.capture('never')

    def body():
        draw = imgui.get_window_draw_list()
        draw.add_rect_filled(0, 0, 100, 40, (0.2, 0.2, 0.2))
        imgui.push_id('a')
        draw.add_text(4, 4, imgui.get_color_u32_rgba(0.5, 0.5, 0.5, 1), 'a')
        imgui.pop_id()

    styled(capture, body, font=None)
    assert grey(vertices(capture)[0][4]) == byte(0.2)
    assert set(glyphs(capture)) == {byte(0.5)}
    flags(radius=())                    # background not given: every kind
    again = scene.capture('always')
    styled(again, body, font=None)
    assert set(glyphs(again)) == {byte(0.5 + 0.2)}


def flip_scene(capture):
    def body():
        draw = imgui.get_window_draw_list()
        text('view', 0.3)
        imgui.push_id('flipped')        # its box and outline are its own: a level of kinds id and background
        draw.add_rect_filled(10, 60, 200, 120, (0.2, 0.2, 0.2), 4.0)
        draw.add_rect(10, 60, 200, 120, imgui.get_color_u32_rgba(0.6, 0.6, 0.6, 1), 4.0, 0, 1.0)
        draw.add_text(14, 64, imgui.get_color_u32_rgba(0.4, 0.4, 0.4, 1), 'Hi')
        imgui.set_cursor_pos((20, 84))
        imgui.text('in box')
        imgui.pop_id()
        imgui.set_cursor_pos((20, 140))
        imgui.text('after')

    capture.restyle(step, None, False, None, lambda parent, delta: parent + delta + 2, lambda parent, delta: parent + delta + 1)
    capture.refont(smaller)
    capture.remargin(lambda parent: parent + 3)
    capture.begin_view(400, 300, 0.0, 0.0, b'view')
    body()
    capture.end_view(True)
    return vertices(capture), glyphs(capture)


@pytest.mark.parametrize('name', PROPERTIES[:5])
def test_flipping_one_flag_changes_only_that_property(scene, name):
    narrow = ('view', 'clip')
    flags(**{prop: narrow for prop in PROPERTIES})
    before, text_before = flip_scene(scene.capture('before'))
    flags(**{prop: narrow + (('id',) if prop == name else ()) for prop in PROPERTIES})
    after, text_after = flip_scene(scene.capture('after'))
    white = imgui.get_font_tex_uv_white_pixel()

    def glyph(vertex):
        return not (abs(vertex[2] - white[0]) < 1e-6 and abs(vertex[3] - white[1]) < 1e-6)

    assert before != after
    if name == 'background':
        assert [v[:4] for v in before] == [v[:4] for v in after]
    elif name in ('radius', 'outline'):
        # The box's corners or its outline's width: the text and the colours are the same.
        assert text_before == text_after
        assert sorted({v[4] for v in before}) == sorted({v[4] for v in after})
    elif name == 'margin':
        assert [(v[2], v[3], v[4]) for v in before] == [(v[2], v[3], v[4]) for v in after]
    else:
        assert sorted({v[4] for v in before if not glyph(v)}) == sorted({v[4] for v in after if not glyph(v)})


def test_a_style_block_steps_only_what_it_gives(scene):
    flags(font=('style',))
    capture = scene.capture('block')

    def body():
        text('outside', 0.3)
        capture.rules(step)
        capture.push(('background',))
        text('inside', 0.5)
        capture.pop()

    styled(capture, body)
    drawn = glyphs(capture)
    assert drawn[byte(0.4)][0] == tall(scene, 18, 'outside') and drawn[byte(0.7)][0] == tall(scene, 18, 'inside')


def test_measurements_are_unstyled(scene):
    flags(font=('id',))
    capture = scene.capture('measure')
    plain = {}

    def body(into):
        def run():
            imgui.push_id('a')
            into['size'] = tuple(imgui.calc_text_size('Hello'))
            into['line'] = imgui.get_text_line_height()
            into['font'] = imgui.get_font_size()
            imgui.pop_id()
        return run

    styled(scene.capture('plain'), body(plain), font=None)
    seen = {}
    styled(capture, body(seen), font=lambda parent, delta: parent + delta + 6)
    assert seen == plain


def test_a_framed_label_is_drawn_stepped_and_its_frame_resizes_with_it(scene):
    flags(font=('background',))
    written, drawn = scene.capture('written'), scene.capture('drawn')

    def body():
        button('Press me')

    styled(written, body, font=None)
    styled(drawn, body, font=lambda parent, delta: parent + delta + 6)
    frame = lambda capture: [v for v in vertices(capture) if grey_or_none(v[4]) is not None][:4]
    before, after = frame(written), frame(drawn)
    wide = lambda quad: max(v[0] for v in quad) - min(v[0] for v in quad)
    high = lambda quad: max(v[1] for v in quad) - min(v[1] for v in quad)
    assert wide(after) > wide(before) and high(after) > high(before)
    text_before, text_after = glyphs(written), glyphs(drawn)
    assert max(t[0] for t in text_after.values()) == tall(scene, 24, 'Press me')
    assert max(t[0] for t in text_before.values()) == tall(scene, 18, 'Press me')


def grey_or_none(packed):
    r, g, b = packed & 0xFF, packed >> 8 & 0xFF, packed >> 16 & 0xFF
    if packed & 0x80000000 and max(r, g, b) - min(r, g, b) <= 1:
        return grey(packed)
    return None


# --- Reflow ---------------------------------------------------------------------------------------

def test_the_view_sees_the_same_world_styled_as_unstyled(scene):
    flags(font=('view',))

    def body(into):
        def run():
            into['size'] = tuple(imgui.calc_text_size('Hello'))
            into['line'] = imgui.get_text_line_height()
            into['pressed'] = imgui.button('Button')
            into['cursor'] = tuple(imgui.get_cursor_pos())
            into['avail'] = tuple(imgui.get_content_region_available())
        return run

    plain, seen = {}, {}
    styled(scene.capture('plain'), body(plain), font=None)
    styled(scene.capture('styled'), body(seen), font=lambda parent, delta: parent + delta + 6)
    assert seen == plain


@pytest.mark.parametrize('change', (6, -4))
def test_rows_resize_with_their_text_and_what_follows_moves_by_the_sum(scene, change):
    flags(font=('id',))
    capture = scene.capture('column')
    shades = (0.30, 0.32, 0.34)

    def body():
        draw = imgui.get_window_draw_list()
        text('top', 0.24)                       # the view's own: not resized
        draw.add_rect_filled(0, 30, 300, 120, (0.1, 0.1, 0.1))     # a box around the labels
        imgui.set_cursor_pos((4, 34))
        for at, shade in enumerate(shades):
            imgui.push_id(str(at))
            text('row', shade)
            imgui.pop_id()
        imgui.set_cursor_pos((4, 130))
        text('after', 0.46)

    styled(capture, body, font=lambda parent, delta: parent + delta + change)
    drawn = glyphs(capture)
    plain = scene.capture('written')
    styled(plain, body, font=None)
    written = glyphs(plain)
    line = imgui.get_text_line_height()
    spacing = imgui.get_style().item_spacing[1]
    lead = tall(scene, 18 + change, 'row') - tall(scene, 18, 'row')
    tops = [drawn[byte(shade + 0.2)][1] for shade in shades]
    assert drawn[byte(0.30 + 0.2)][0] == tall(scene, 18 + change, 'row')
    # Each row is as tall as its styled line: the next one is that much further down.
    styled_line = line * (18 + change) / 18
    for upper, lower in zip(tops, tops[1:]):
        assert lower - upper == pytest.approx(styled_line + spacing, abs=1.5)
    # What follows the rows is lower (higher) by the three changes.
    after = drawn[byte(0.46 + 0.1)][1]
    assert after == pytest.approx(written[byte(0.46 + 0.1)][1] + 3 * (styled_line - line), abs=1.5)
    fill = [v for v in vertices(capture) if grey_or_none(v[4]) == byte(0.1 + 0.2)][:4]
    assert max(v[1] for v in fill) == pytest.approx(120 + 3 * (styled_line - line), abs=1.5)
    del lead


def test_two_runs_of_other_sizes_each_resize_by_their_own_change(scene):
    flags(font=('id',))
    capture = scene.capture('grain')

    def body():
        imgui.push_id('one')
        text('a', 0.30)
        imgui.push_id('two')            # one deeper: two steps
        text('b', 0.32)
        imgui.pop_id()
        imgui.pop_id()
        text('c', 0.34)

    styled(capture, body, font=lambda parent, delta: parent + delta + 3)
    drawn = glyphs(capture)
    line = imgui.get_text_line_height()
    spacing = imgui.get_style().item_spacing[1]
    a, b, c = (drawn[byte(shade)] for shade in (0.30 + 0.2, 0.32 + 0.3, 0.34 + 0.1))
    assert a[0] == tall(scene, 21, 'a') and b[0] == tall(scene, 24, 'b') and c[0] == tall(scene, 18, 'c')
    assert c[1] - a[1] == pytest.approx(line * 21 / 18 + line * 24 / 18 + 2 * spacing, abs=2.0)


def test_a_key_and_its_value_on_one_row_resize_it_once_and_columns_stay_aligned(scene):
    flags(font=('id',))
    capture = scene.capture('bands')

    def body():
        for at in range(3):
            text('xxx', 0.30)          # the view's: no step (glyphs of one height: one top per row)
            imgui.same_line(120)
            imgui.push_id(f'value{at}')
            text('value', 0.40)         # one step
            imgui.pop_id()

    styled(capture, body, font=lambda parent, delta: parent + delta + 3)
    listed = vertices(capture)
    white = imgui.get_font_tex_uv_white_pixel()
    keys = sorted({round(min(v[1] for v in listed[at:at + 4])) for at in range(0, len(listed), 4)
                   if grey_or_none(listed[at][4]) == byte(0.40)})
    values = [v for v in listed if grey_or_none(v[4]) == byte(0.60)]
    assert len(keys) == 3
    line = imgui.get_text_line_height()
    spacing = imgui.get_style().item_spacing[1]
    # Each row as tall as its larger change, the value's: the keys of the rows below move with it.
    assert keys[1] - keys[0] == pytest.approx(line * 21 / 18 + spacing, abs=2.0)
    assert min(v[0] for v in values) == pytest.approx(120, abs=1.0)
    del white


def test_a_button_grows_and_the_item_after_it_on_its_line_moves_right_and_coordinates_stay(scene):
    flags(font=('background',))
    written, drawn = scene.capture('written'), scene.capture('drawn')

    def body():
        button('Wide')
        imgui.same_line()
        text('next', 0.5)
        imgui.set_cursor_pos((200, 60))
        text('placed', 0.6)

    styled(written, body, font=None, rule=lambda parent, delta: parent + delta)
    styled(drawn, body, font=lambda parent, delta: parent + delta + 6, rule=lambda parent, delta: parent + delta)
    before, after = glyphs(written), glyphs(drawn)
    assert after[byte(0.5)][3] > before[byte(0.5)][3] + 4      # moved right by the frame's growth
    assert after[byte(0.6)][3] == before[byte(0.6)][3]         # placed at coordinates: stays


def test_a_key_wider_than_its_clip_is_clipped(scene):
    flags(font=('clip',))
    capture = scene.capture('clipped')

    def body():
        imgui.push_clip_rect(0, 0, 40, 300, True)
        text('a long key', 0.5)
        imgui.pop_clip_rect()

    styled(capture, body, font=lambda parent, delta: parent + delta + 8)
    cmds = capture.draw_list.commands
    assert any(abs(cmd.clip_rect[2] - 40) < 1.0 for cmd in cmds)


def test_a_click_on_the_grown_part_of_a_button_presses_it(scene):
    flags(font=('background',))
    capture = scene.capture('press')
    io = imgui.get_io()
    capture.restyle(lambda parent, delta: parent + delta)
    capture.refont(lambda parent, delta: parent + delta + 10)
    capture.begin_view(400, 300, 0, 0, b'view')
    button('B')
    rect = imgui.get_item_rect_max()
    capture.end_view(True)
    # The written button ends at rect; drawn it is wider: a point just past the written edge is on it.
    x, y = rect[0] + 3, rect[1] - 2
    point = capture.unmap(x, y)
    assert point is not None and point[0] < rect[0]
    del io


def test_a_point_on_a_view_drawn_taller_here_is_that_point_of_the_view(scene):
    """A view called here and drawn taller than written moves whole, its image is not stretched: the
    pointer anywhere on the image is on the same point of the view (its own unmap goes on from
    there), and under it on what follows, as written."""
    capture = scene.capture('child')
    capture.begin_view(400, 300, 0, 0, b'view')
    text('above', 0.5)
    top = imgui.get_cursor_screen_pos()[1]
    imgui.get_window_draw_list().add_child_image(1, 0, top, 200, top + 100, 0, top, 200, top + 160)
    imgui.dummy(200, 100)
    below = imgui.get_cursor_screen_pos()[1]
    text('below', 0.6)
    capture.end_view(True)
    for down in (10, 90, 150):
        assert capture.unmap(50, top + down) == (50, top + down)
    assert capture.unmap(20, below + 64) == (20, below + 4)


def test_a_view_drawn_at_another_size_here_moves_whole_where_its_caller_places_it(scene):
    """A view called here drawn taller or shorter than written moves whole, by where its top is
    drawn: its image is not stretched nor moved by its middle, and it is where `remap` says a view
    of that rectangle is drawn (where the host puts it when it moves without this run)."""
    capture = scene.capture('child')
    capture.begin_view(400, 400, 0, 0, b'view')
    text('above', 0.5)
    draw = imgui.get_window_draw_list()
    images = []
    for written, drawn in ((100, 160), (100, 60), (40, 40)):
        top = imgui.get_cursor_screen_pos()[1]
        images.append((draw.vtx_buffer_size, top, drawn))
        draw.add_child_image(1, 0, top, 200, top + written, 0, top, 200, top + drawn)
        imgui.dummy(200, written)
    capture.end_view(True)
    drawn_at = vertices(capture)
    for first, top, drawn in images:
        ys = [vertex[1] for vertex in drawn_at[first:first + 4]]
        assert (min(ys), max(ys) - min(ys)) == (capture.remap(0, top, 200, drawn)[1], drawn)


def test_a_point_in_a_resized_run_is_on_the_same_character(scene):
    flags(font=('id',))
    capture = scene.capture('caret')

    def body():
        imgui.push_id('field')
        text('abcdefghij', 0.5)
        imgui.pop_id()

    styled(capture, body, font=lambda parent, delta: parent + delta + 6)
    five = imgui.calc_text_size('abcde')[0]
    six = imgui.calc_text_size('abcdef')[0]
    run = glyphs(capture)[byte(0.7)]
    drawn_five = run[3] + five * (run[4] - run[3]) / imgui.calc_text_size('abcdefghij')[0]
    padding = imgui.get_style().window_padding
    point = capture.unmap(drawn_five + 2, run[1] + 4)
    assert point is not None and five <= point[0] - run[3] + 0.5 < six
    del padding
