"""FontAtlas: an atlas baked on a thread with no GIL, adopted by a context's atlas between frames, its
old contents released on a thread."""
import threading
import time
from pathlib import Path

import pytest

import meltygui_imgui as imgui

RESOURCES = Path(__file__).parents[2] / 'meltygui/meltygui/resources'
DEJAVU, ICONS, MONO = (RESOURCES / 'dejavu/DejaVuSans.ttf', RESOURCES / 'fontawesome-webfont.ttf',
                       RESOURCES / 'JetBrainsMono-Regular.ttf')
pytestmark = pytest.mark.skipif(not all(path.is_file() for path in (DEJAVU, ICONS, MONO)),
                                reason='no MeltyGUI fonts to bake')

UI = (0x20, 0xFF, 0x2010, 0x2027, 0x2190, 0x21FF, 0x25A0, 0x25FF, 0x2600, 0x27BF, 0)
FA = (0xF000, 0xFFFF, 0)
FIT = ((0, 3), (8192, 3), (8192, 2), (8192, 1), (16384, 1))     # FontManager._FIT
BYTES = {path: path.read_bytes() for path in (DEJAVU, ICONS, MONO)}


def family(path, px, hint=False):
    """A base font and the icons merged into it, as FontManager adds a family."""
    return [(BYTES[path], px, UI, False, 3, True, 0.0, 0.0, hint),
            (BYTES[ICONS], px * 14 / 18, FA, True, 3, False, 2.0, 2.0, False)]


def fonts(count):
    """`count` families, DejaVu and JetBrains Mono at sizes from 12 px up."""
    return [entry for n in range(count) for entry in family((DEJAVU, MONO)[n % 2], 12.0 + n)]


class Context:
    """A context of its own, made current, with its atlas built from `entries` by add_font."""

    def __init__(self, entries=(), shared=None):
        self.before = imgui.get_current_context()
        self.context = imgui.create_context(shared)
        imgui.set_current_context(self.context)
        self.io = imgui.get_io()
        self.io.ini_file_name = None
        self.io.display_size = (800, 600)
        self.io.delta_time = 1 / 60
        self.ranges, self.fonts = [], []
        for data, px, ranges, merge, over, snap, sx, sy, hint in entries:
            path = next(path for path, known in BYTES.items() if known is data)
            self.ranges.append(imgui.GlyphRanges(ranges))
            config = imgui.FontConfig(merge_mode=merge, oversample_h=over, oversample_v=1, pixel_snap_h=snap,
                                      glyph_extra_spacing_x=sx, glyph_extra_spacing_y=sy)
            self.fonts.append(self.io.fonts.add_font_from_file_ttf(str(path), px, config, self.ranges[-1]))
        if entries:
            self.io.fonts.get_tex_data_as_alpha8()

    def close(self):
        imgui.destroy_context(self.context)
        if self.before is not None:
            imgui.set_current_context(self.before)


@pytest.fixture
def context():
    made = []
    yield lambda *args, **kwargs: made.append(Context(*args, **kwargs)) or made[-1]
    for each in reversed(made):
        each.close()


def test_a_bake_is_what_add_font_builds(context):
    entries = family(DEJAVU, 18.0) + family(MONO, 14.0)
    built = context(entries)
    atlas = imgui.FontAtlas()
    rung, handles, stats, ms = atlas.bake(entries, FIT, 16384)
    assert rung == 0 and stats == [(0, 0)] * 4 and set(ms) == {'build', 'hint'}
    width, height, pixels = built.io.fonts.get_tex_data_as_alpha8()
    assert (atlas.texture_width, atlas.texture_height) == (width, height)
    assert bytes(atlas.alpha()) == pixels and len(atlas.alpha()) == width * height
    # A merge's handle is its base's.
    for at in (0, 1, 2, 3):
        assert handles[at].size == built.fonts[at].size
        for c in (0x41, 0xE9, 0x2192, 0xF000, 0xF2B5):
            assert handles[at].glyph(c) == built.fonts[at].glyph(c)
    assert handles[1].glyph(0x41) == handles[0].glyph(0x41)


def test_a_font_stb_cannot_read_is_skipped_with_its_merges():
    garbage = (b'\0\1\0\0' + b'\xff' * 60, 18.0, UI, False, 3, True, 0.0, 0.0, True)
    entries = [garbage, family(DEJAVU, 18.0)[1], family(DEJAVU, 18.0)[1]] + family(DEJAVU, 20.0)
    atlas = imgui.FontAtlas()
    rung, handles, stats, ms = atlas.bake(entries, FIT, 16384)
    assert rung == 0 and handles[:3] == [None, None, None] and handles[3].size == 20.0 and handles[4].size == 20.0
    assert stats == [(0, 0)] * 5


def test_an_empty_bake_holds_imguis_default_font():
    atlas = imgui.FontAtlas()
    assert atlas.bake([], FIT, 16384)[:3] == (0, [], [])
    assert atlas.texture_width > 0 and len(atlas.alpha()) == atlas.texture_width * atlas.texture_height
    atlas.release()
    assert len(atlas.alpha()) == 0


def test_rungs_are_tried_until_the_texture_fits():
    entries = fonts(4)          # 2048x2048 at ImGui's width, 8192 wide: 512 high at 3x, 256 at 2x, 128 at 1x
    atlas = imgui.FontAtlas()
    rung, handles, stats, ms = atlas.bake(entries, FIT, 256)
    # The first build's texels rule out 8192 at 3x and at 2x (FontManager._bake), so 1x it is.
    assert rung == 3 and atlas.texture_width == 8192 and atlas.texture_height == 128
    # None fits: the last build stays.
    rung, handles, stats, ms = atlas.bake(entries, FIT[:2], 128)
    assert rung == -1 and atlas.texture_width == 2048 and atlas.texture_height > 128 and handles[0].size == 12.0


def test_an_assertion_on_the_bake_thread_is_raised_by_bake():
    atlas, raised = imgui.FontAtlas(), []

    def bake():
        try:
            atlas.bake(family(DEJAVU, 18.0), ((64, 3),), 16384)   # 64 texels wide: ImGui's own rects do not pack
        except imgui.ImGuiError as error:
            raised.append(error)

    thread = threading.Thread(target=bake)
    thread.start()
    thread.join()
    assert len(raised) == 1 and 'IsPacked' in str(raised[0])
    atlas.release()


def test_a_bake_holds_no_gil(context):
    """A 2 ms Python loop beside a bake on a thread keeps its pace (gil_probe.py)."""
    atlas, done = imgui.FontAtlas(), threading.Event()
    entries = fonts(16)

    def bake():
        start = time.perf_counter()
        atlas.bake(entries, FIT, 16384)
        done.took = time.perf_counter() - start
        done.set()

    thread = threading.Thread(target=bake)
    loops, last = [], time.perf_counter()
    thread.start()
    while not done.is_set():
        start = time.perf_counter()
        while time.perf_counter() - start < 0.002:
            pass
        now = time.perf_counter()
        loops.append(now - last)
        last = now
    thread.join()
    print(f'bake {done.took * 1e3:.1f} ms beside {len(loops)} loops, longest {max(loops) * 1e3:.2f} ms')
    assert len(loops) >= 10 and max(loops) < 0.0025


def test_a_bake_counts_no_allocations_in_the_current_context(context):
    io = context().io
    before = io.metrics_active_allocations
    atlas = imgui.FontAtlas()
    atlas.bake(family(DEJAVU, 18.0), FIT, 16384)
    assert io.metrics_active_allocations == before
    atlas.release()
    assert io.metrics_active_allocations == before


def test_adopt_takes_the_contents_and_the_context_draws_with_them(context):
    live = context(family(DEJAVU, 18.0))
    other = context(shared=live.io.fonts)                   # a second surface on the same atlas
    imgui.set_current_context(live.context)
    fonts, old = live.io.fonts, live.fonts[0]
    fonts.texture_id = 7
    made = [imgui.font_stand_in(old, [(BYTES[DEJAVU], px, UI, True, 0.0)], 0, px, 400.0) for px in (19.0, 21.0)]
    assert fonts.stand_ins == 2 and made
    old_size = fonts.texture_width, fonts.texture_height
    old_alpha = bytes(fonts.alpha())

    baked = imgui.FontAtlas()
    entries = family(DEJAVU, 20.0) + family(MONO, 14.0)
    rung, handles, stats, ms = baked.bake(entries, FIT, 16384)
    new_size, new_alpha = (baked.texture_width, baked.texture_height), bytes(baked.alpha())
    fonts.adopt(baked)

    assert fonts.texture_id == 7 and fonts.stand_ins == 0
    assert (fonts.texture_width, fonts.texture_height) == new_size and bytes(fonts.alpha()) == new_alpha
    assert (baked.texture_width, baked.texture_height) == old_size and bytes(baked.alpha()) == old_alpha
    assert live.io.fonts is fonts                           # the wrapper taken before is the context's still
    for each in (live, other):
        imgui.set_current_context(each.context)
        imgui.new_frame()
        assert imgui.get_font_size() == 20.0                # the first font of the bake is the default
        imgui.push_font(handles[2])
        assert imgui.get_font_size() == 14.0
        imgui.get_background_draw_list().add_text(10, 10, 0xFFFFFFFF, 'Adopted ')
        imgui.pop_font()
        imgui.render()
        commands = imgui.get_draw_data().commands_lists
        assert commands and all(command.texture_id == 7 for draw in commands for command in draw.commands)
    imgui.set_current_context(live.context)

    released = threading.Thread(target=baked.release)
    released.start()
    released.join()
    assert len(baked.alpha()) == 0

    # The copies the fonts were added from stay with them: the atlas builds again from them.
    fonts.clear_tex_data()
    width, height, pixels = fonts.get_tex_data_as_alpha8()
    assert (width, height) == new_size and pixels == new_alpha


def test_adopt_between_new_frame_and_render_raises(context):
    live = context(family(DEJAVU, 18.0))
    baked = imgui.FontAtlas()
    baked.bake(family(DEJAVU, 20.0), FIT, 16384)
    imgui.new_frame()
    try:
        with pytest.raises(imgui.ImGuiError, match='locked'):
            live.io.fonts.adopt(baked)
    finally:
        imgui.render()
    with pytest.raises(ValueError):
        live.io.fonts.adopt(live.io.fonts)
