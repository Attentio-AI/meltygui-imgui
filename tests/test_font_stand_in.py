"""font_stand_in: a font of one size drawn with the glyph bitmaps of another, with the metrics a bake
of its own size has (advances, line height, baseline), so nothing moves when the real font lands."""
import time
from pathlib import Path

import pytest

import meltygui_imgui as imgui

RESOURCES = Path(__file__).parents[2] / 'meltygui/meltygui/resources'
DEJAVU, ICONS = RESOURCES / 'dejavu/DejaVuSans.ttf', RESOURCES / 'fontawesome-webfont.ttf'
pytestmark = pytest.mark.skipif(not (DEJAVU.is_file() and ICONS.is_file()), reason='no MeltyGUI fonts to bake')

# As MeltyGUI bakes them (fonts.py: _UI_RANGE, _FA_ICON_RANGE, FONTAWESOME_14 merged into DEJAVU_SANS_18).
UI = (0x20, 0xFF, 0x2010, 0x2027, 0x2190, 0x21FF, 0x25A0, 0x25FF, 0x2600, 0x27BF, 0)
FA = (0xF000, 0xFFFF, 0)
RATIO = 14 / 18
# Source size -> stand-in size, in points (the layout jump table of the design), at UI scales 1 and 1.5.
PAIRS = ((18, 17.5), (18, 19), (16, 20), (24, 20), (12, 18), (14, 28))
SCALES = (1.0, 1.5)


def codepoints(ranges):
    return [c for lo, hi in zip(ranges[:-1:2], ranges[1::2]) for c in range(lo, hi + 1)]


def targets(px, scale, ranges=UI):
    """The entries of a bake of `px` pixels, as FontAtlas.bake takes them: the base, then the icons merged in."""
    return [(DEJAVU.read_bytes(), px, ranges, False, 3, True, 0.0, 0.0, True),
            (ICONS.read_bytes(), px * RATIO, FA, True, 3, False, 2.0 * scale, 2.0 * scale, False)]


class Atlas:
    """A context's atlas with each (size, ranges) added as MeltyGUI adds a family, the icons merged in."""

    def __init__(self, families):
        self.before = imgui.get_current_context()
        self.context = imgui.create_context()
        imgui.set_current_context(self.context)
        io = imgui.get_io()
        io.ini_file_name = None
        io.display_size = (800, 600)
        io.delta_time = 1 / 60
        self.fonts, self.ranges = io.fonts, []
        self.baked = {}
        for px, scale, ranges in families:
            base = self.add(DEJAVU, px, imgui.FontConfig(oversample_h=3, oversample_v=1, pixel_snap_h=True), ranges)
            self.add(ICONS, px * RATIO, imgui.FontConfig(merge_mode=True, oversample_h=3, oversample_v=1,
                                                         glyph_extra_spacing_x=2.0 * scale,
                                                         glyph_extra_spacing_y=2.0 * scale), FA)
            self.baked[px, scale, ranges] = base
        self.fonts.get_tex_data_as_alpha8()

    def add(self, path, px, config, ranges):
        self.ranges.append(imgui.GlyphRanges(ranges))
        return self.fonts.add_font_from_file_ttf(str(path), px, config, self.ranges[-1])

    def close(self):
        imgui.set_style_fonts((), None)
        imgui.destroy_context(self.context)
        if self.before is not None:
            imgui.set_current_context(self.before)


@pytest.fixture(scope='module')
def atlas():
    sizes = {(px * scale, scale, UI) for pair in PAIRS for px in pair for scale in SCALES}
    atlas = Atlas(sorted(sizes) + [(18.0, 1.0, (0x20, 0x7E, 0))])
    yield atlas
    atlas.close()


@pytest.mark.parametrize('scale', SCALES)
@pytest.mark.parametrize('pair', PAIRS)
def test_a_stand_in_has_the_metrics_of_a_bake_of_its_size(atlas, pair, scale):
    source, real = (atlas.baked[px * scale, scale, UI] for px in pair)
    stand_in = imgui.font_stand_in(source, targets(pair[1] * scale, scale), 0, pair[1], 400.0)
    ratio = real.size / source.size
    assert (stand_in.size, stand_in.ascent, stand_in.descent) == (real.size, real.ascent, real.descent)
    top, source_top, real_top = round(stand_in.ascent), round(source.ascent), round(real.ascent)
    compared = 0
    for c in codepoints(UI) + codepoints(FA):
        glyph, baked, borrowed = stand_in.glyph(c), real.glyph(c), source.glyph(c)
        assert (glyph is None) == (baked is None), hex(c)
        if glyph is None:
            continue
        advance, x0, y0, x1, y1, u0, v0, u1, v1, visible = glyph
        assert advance == baked[0], hex(c)              # PixelSnapH and the icons' extra spacing as baked
        if not borrowed[-1]:
            assert not visible
            continue
        # The source's bitmap, its box scaled about the baseline: within a pixel of the real box.
        assert (u0, v0, u1, v1) == borrowed[5:9]
        assert x0 == pytest.approx(borrowed[1] * ratio, abs=1e-4) and x1 == pytest.approx(borrowed[3] * ratio, abs=1e-4)
        assert y0 - top == pytest.approx((borrowed[2] - source_top) * ratio, abs=1e-4)
        assert y1 - top == pytest.approx((borrowed[4] - source_top) * ratio, abs=1e-4)
        near = max(1.0, ratio) + 1e-3
        assert abs((y0 - top) - (baked[2] - real_top)) <= near and abs((y1 - top) - (baked[4] - real_top)) <= near
        assert abs(x0 - baked[1]) <= near and abs(x1 - baked[3]) <= near
        compared += 1
    assert compared > 1000                              # the UI glyphs and the icons


def test_a_codepoint_the_source_lacks_keeps_its_advance_and_is_invisible(atlas):
    latin, real = atlas.baked[18.0, 1.0, (0x20, 0x7E, 0)], atlas.baked[19.0, 1.0, UI]
    assert latin.glyph(0xE9) is None
    stand_in = imgui.font_stand_in(latin, targets(19.0, 1.0), 0, 19.0, 400.0)
    advance, x0, y0, x1, y1 = stand_in.glyph(0xE9)[:5]
    assert advance == real.glyph(0xE9)[0] and not stand_in.glyph(0xE9)[-1] and x0 == x1
    assert stand_in.glyph(ord('e'))[-1]


def test_a_stand_in_lays_out_text_as_its_bake_and_draws_with_the_source_bitmaps(atlas):
    source, real = atlas.baked[18.0, 1.0, UI], atlas.baked[19.0, 1.0, UI]
    stand_in = imgui.font_stand_in(source, targets(19.0, 1.0), 0, 19.0, 400.0)
    text = 'iiiiiiiiii The quick brown fox jumps 1234567890 '
    imgui.new_frame()
    try:
        widths = []
        for font in (stand_in, real):
            imgui.push_font(font)
            widths.append((imgui.get_font_size(), imgui.calc_text_size(text)))
            imgui.pop_font()
        assert widths[0] == widths[1]
        draw = imgui.get_background_draw_list()
        imgui.push_font(stand_in)
        before = draw.vtx_buffer_size
        draw.add_text(10, 10, 0xFFFFFFFF, 'A')
        imgui.pop_font()
        assert draw.vtx_buffer_size == before + 4       # one quad, sampled where the source's A is
    finally:
        imgui.render()


def test_a_stand_in_is_told_as_the_font_it_stands_in_for(atlas):
    source, larger = atlas.baked[18.0, 1.0, UI], atlas.baked[24.0, 1.0, UI]
    asked = []

    def resolve(family, size, weight):
        asked.append((family, size, weight))
        return larger

    imgui.set_style_fonts([(source, 0, 18.0, 400.0), (larger, 0, 24.0, 400.0)], resolve, (0,))
    stand_in = imgui.font_stand_in(source, targets(19.0, 1.0), 0, 19.0, 400.0)
    imgui.forget_styles()
    imgui.new_frame()
    imgui.begin('host')
    capture = imgui.DrawCapture('told')
    try:
        # A view in the stand-in: its rule is asked with the size the stand-in was told (an untold
        # font around a view is nothing known, and no font is asked). Its body measures the
        # stand-in as written: the styled font is for drawing.
        imgui.push_font(stand_in)
        capture.refont(lambda parent: parent + 1)
        capture.begin_view(200.0, 200.0, 0.0, 0.0, b'view')
        began = imgui.get_font_size()
        imgui.get_window_draw_list().add_text(0, 0, 0xFFFFFFFF, 'A')     # drawn at the styled font: it is asked
        capture.end_view(True)
        imgui.pop_font()
    finally:
        capture.close()
        imgui.end()
        imgui.render()
        imgui.set_style_fonts((), None)
    assert asked == [(0, 20.0, 400.0)] and began == stand_in.size


def test_stand_ins_are_freed_when_their_atlas_is_cleared():
    atlas = Atlas([(18.0, 1.0, UI)])
    try:
        source = atlas.baked[18.0, 1.0, UI]
        made = [imgui.font_stand_in(source, targets(px, 1.0), 0, px, 400.0) for px in (17.0, 19.0, 20.0)]
        assert atlas.fonts.stand_ins == 3 and all(font.size for font in made)
        atlas.fonts.clear()
        assert atlas.fonts.stand_ins == 0
    finally:
        atlas.close()


def test_a_stand_in_costs_under_a_quarter_of_a_frame(atlas):
    """It is made on the render thread in the frame that first draws its size: at most 2 ms of a 120 fps
    frame's 8.3, counted in this thread's CPU time, so time the scheduler gives other work is not."""
    source = atlas.baked[18.0, 1.0, UI]
    wanted = targets(20.0, 1.0)
    times = []
    for _ in range(20):
        start = time.thread_time()
        imgui.font_stand_in(source, wanted, 0, 20.0, 400.0)
        times.append((time.thread_time() - start) * 1e3)
    print(f'font_stand_in: best {min(times):.3f} ms, median {sorted(times)[10]:.3f} ms')
    assert min(times) < 2.0
