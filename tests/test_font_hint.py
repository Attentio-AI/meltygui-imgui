"""The FreeType hint pass of FontAtlas.bake (font_bake.h: hint_font) against the Python pass MeltyGUI
hinted with before it, kept here as the oracle."""
import ctypes
import ctypes.util
import math
import struct
import time
from pathlib import Path

import pytest

import meltygui_imgui as imgui

freetype = pytest.importorskip('freetype')
np = pytest.importorskip('numpy')

RESOURCES = Path(__file__).parents[2] / 'meltygui/meltygui/resources'
DEJAVU, BOLD, ICONS, MONO = (RESOURCES / 'dejavu/DejaVuSans.ttf', RESOURCES / 'dejavu/DejaVuSans-Bold.ttf',
                             RESOURCES / 'fontawesome-webfont.ttf', RESOURCES / 'JetBrainsMono-Regular.ttf')
pytestmark = pytest.mark.skipif(not all(path.is_file() for path in (DEJAVU, BOLD, ICONS, MONO)),
                                reason='no MeltyGUI fonts to bake')

UI = (0x20, 0xFF, 0x2010, 0x2027, 0x2190, 0x21FF, 0x25A0, 0x25FF, 0x2600, 0x27BF, 0)
TUI = (0x20, 0xFF, 0x2010, 0x2027, 0x2190, 0x21FF, 0x2500, 0x257F, 0x2580, 0x259F, 0x25A0, 0x25FF,
       0x2600, 0x27BF, 0x2B00, 0x2BFF, 0)
FA = (0xF000, 0xFFFF, 0)
FIT = ((0, 3), (8192, 3), (8192, 2), (8192, 1), (16384, 1))
LIBRARY = freetype.raw._lib._name         # the library freetype-py loaded: the oracle and the bake call the same


@pytest.fixture(autouse=True)
def hints():
    assert imgui.set_freetype(LIBRARY)
    yield


def entry(path, px, ranges=UI, hint=True, oversample=3):
    return (path.read_bytes(), px, ranges, False, oversample, True, 0.0, 0.0, hint)


def icons(px):
    return (ICONS.read_bytes(), px * 14 / 18, FA, True, 3, False, 2.0, 2.0, True)


# A spread of what MeltyGUI hints: its UI font with icons, the code face with its TUI ranges, a
# fractional size, a bold face, and small sizes where hinting grows glyphs a row (`kept`).
FONTS = [(DEJAVU, 18.0, UI), (MONO, 21.0, TUI), (DEJAVU, 27.75, UI), (BOLD, 13.5, UI), (MONO, 9.0, UI),
         (DEJAVU, 10.0, UI)]


def entries(hint=True):
    return [each for path, px, ranges in FONTS for each in (entry(path, px, ranges, hint), icons(px))]


# --- The oracle: MeltyGUI's former Python pass, on an A8 atlas ------------------------------------
def expand_ranges(ranges):
    out = []
    it = iter(ranges)
    for lo in it:
        if lo == 0:
            break
        hi = next(it)
        out.extend(range(lo, hi + 1))
    return out


def probe_glyph_rects(handle, cps, tex_w, tex_h):
    live = imgui.get_current_context()
    scratch = imgui.create_context(imgui.get_io().fonts)
    imgui.set_current_context(scratch)
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (4096.0, 4096.0)
    io.delta_time = 1.0 / 60.0
    io.font_global_scale = 1.0
    out = {}
    try:
        imgui.new_frame()
        dl = imgui.get_background_draw_list()
        imgui.push_font(handle)
        order = []
        cell = 64
        for i, cp in enumerate(cps):
            x = float((i % 60) * cell)
            y = float((i // 60) * cell)
            n0 = dl.vtx_buffer_size
            dl.add_text(x, y, 0xFFFFFFFF, chr(cp))
            if dl.vtx_buffer_size == n0 + 4:
                order.append((cp, n0, x, y))
        imgui.pop_font()
        imgui.render()
        dd = imgui.get_draw_data()
        lists = dd.commands_lists
        if not lists:
            return out
        cl = lists[0]
        buf = ctypes.string_at(cl.vtx_buffer_data, cl.vtx_buffer_size * imgui.VERTEX_SIZE)
        vs = imgui.VERTEX_SIZE
        for cp, n0, x, y in order:
            v0 = struct.unpack_from("ffff", buf, n0 * vs)
            v2 = struct.unpack_from("ffff", buf, (n0 + 2) * vs)
            out[cp] = (v0[0] - x, v0[1] - y, v2[0] - x, v2[1] - y,
                       int(round(v0[2] * tex_w)), int(round(v0[3] * tex_h)),
                       int(round(v2[2] * tex_w)), int(round(v2[3] * tex_h)))
    finally:
        imgui.set_current_context(live)
        imgui.destroy_context(scratch)
        imgui.set_current_context(live)
    return out


def hint_atlas(width, height, pixels, fonts):
    """`fonts`: (handle, path, size, ranges) per font to hint. Returns the A8 bytes and the stats."""
    load_flags = (freetype.FT_LOAD_TARGET_LIGHT | freetype.FT_LOAD_FORCE_AUTOHINT
                  | freetype.FT_LOAD_NO_BITMAP)
    alpha = np.frombuffer(pixels, np.uint8).reshape(height, width).copy()
    stats, faces = [], {}
    for handle, path, size, ranges in fonts:
        cps = expand_ranges(ranges)
        rects = probe_glyph_rects(handle, cps, width, height)
        if path not in faces:
            faces[path] = freetype.Face(str(path))
        face = faces[path]
        box = face.ascender - face.descender
        scale = size / box
        baseline = math.floor(face.ascender * scale + 1)
        face.set_char_size(0, int(round(size * face.units_per_EM / box * 64)), 72, 72)
        seen = set()
        hinted = fallback = 0
        for cp, (qx0, qy0, qx1, qy1, tx0, ty0, tx1, ty1) in rects.items():
            if (tx0, ty0) in seen:
                continue
            seen.add((tx0, ty0))
            if face.get_char_index(cp) == 0:
                continue
            face.load_char(chr(cp), load_flags)
            g = face.glyph
            g.render(freetype.FT_RENDER_MODE_LCD)
            bm = g.bitmap
            rows, bw, pitch = bm.rows, bm.width, abs(bm.pitch)
            if rows == 0 or bw == 0:
                continue
            rect_w, rect_h = tx1 - tx0, ty1 - ty0
            r0 = baseline - g.bitmap_top - int(round(qy0))
            if r0 < 0 or r0 + rows > rect_h:
                fallback += 1
                continue
            c0 = int(round(3 * (g.bitmap_left - qx0)))
            j0, j1 = max(0, -c0), min(bw, rect_w - c0)
            if j1 <= j0:
                fallback += 1
                continue
            raw = ctypes.string_at(bm._FT_Bitmap.buffer, rows * pitch)
            src = np.frombuffer(raw, np.uint8).reshape(rows, pitch)[:, :bw]
            alpha[ty0:ty1, tx0:tx1] = 0
            alpha[ty0 + r0:ty0 + r0 + rows, tx0 + c0 + j0:tx0 + c0 + j1] = src[:, j0:j1]
            hinted += 1
        stats.append((hinted, fallback))
    return alpha.tobytes(), stats


def oracle(atlas, handles):
    """The Python pass on `atlas` as stb built it, in a context of its own on that atlas."""
    before = imgui.get_current_context()
    context = imgui.create_context(atlas)
    imgui.set_current_context(context)
    try:
        fonts = [(handles[2 * n], path, px, ranges) for n, (path, px, ranges) in enumerate(FONTS)]
        return hint_atlas(atlas.texture_width, atlas.texture_height, bytes(atlas.alpha()), fonts)
    finally:
        imgui.destroy_context(context)
        if before is not None:
            imgui.set_current_context(before)


def test_the_hint_is_the_python_pass_byte_for_byte():
    stb = imgui.FontAtlas()
    rung, handles, stats, ms = stb.bake(entries(hint=False), FIT, 16384)
    assert stats == [(0, 0)] * len(stats)
    start = time.perf_counter()
    expected, expected_stats = oracle(stb, handles)
    python_ms = (time.perf_counter() - start) * 1e3

    hinted = imgui.FontAtlas()
    rung, handles, stats, ms = hinted.bake(entries(), FIT, 16384)
    assert (hinted.texture_width, hinted.texture_height) == (stb.texture_width, stb.texture_height)
    print(f'hint: C++ {ms["hint"]:.1f} ms, Python {python_ms:.1f} ms, {len(FONTS)} fonts, stats {stats[::2]}')
    assert stats[::2] == expected_stats and stats[1::2] == [(0, 0)] * len(FONTS)    # merges are not hinted
    assert sum(kept for hinted_count, kept in expected_stats) > 0 and all(count > 200 for count, _ in expected_stats)
    got = bytes(hinted.alpha())
    assert got != bytes(stb.alpha())
    assert got == expected


def test_only_a_font_at_three_texels_a_pixel_is_hinted():
    stb, hinted = imgui.FontAtlas(), imgui.FontAtlas()
    wanted = [entry(DEJAVU, 18.0, hint=False), entry(DEJAVU, 16.0, oversample=2), entry(MONO, 14.0, hint=False)]
    stb.bake(wanted, FIT, 16384)
    rung, handles, stats, ms = hinted.bake([entry(DEJAVU, 18.0, hint=False)] + wanted[1:], FIT, 16384)
    assert stats == [(0, 0)] * 3 and bytes(hinted.alpha()) == bytes(stb.alpha())


def test_a_library_without_freetype_hints_nothing():
    stb, plain = imgui.FontAtlas(), imgui.FontAtlas()
    stb.bake(entries(hint=False), FIT, 16384)
    assert not imgui.set_freetype(ctypes.util.find_library('c'))
    rung, handles, stats, ms = plain.bake(entries(), FIT, 16384)
    assert stats == [(0, 0)] * len(stats) and bytes(plain.alpha()) == bytes(stb.alpha())


def test_a_library_that_does_not_open_raises_and_changes_nothing():
    with pytest.raises(OSError, match='no-such-freetype'):
        imgui.set_freetype('/no-such-freetype/libfreetype.so')
    rung, handles, stats, ms = imgui.FontAtlas().bake([entry(DEJAVU, 18.0)], FIT, 16384)
    assert stats[0][0] > 500


def test_python_runs_on_another_thread_while_a_bake_builds_and_hints(beside):
    atlas, wanted = imgui.FontAtlas(), entries() * 3        # read here: the bake's thread waits for the GIL to read files
    (rung, handles, stats, ms), took, ran = beside(lambda: atlas.bake(wanted, FIT, 16384))
    build, hint = ms['build'] / 1e3, ms['hint'] / 1e3
    outside = took - build - hint       # each phase starts at most this late and ends no earlier than without it
    print(f'hinted bake build {build * 1e3:.1f} + hint {hint * 1e3:.1f} ms, this thread ran {len(ran)} times')
    assert sum(count for count, _ in stats) > 1000 and min(build, hint) > outside
    # Holding the GIL in either phase, the bake would leave this thread no turn through it.
    assert any(outside < at < build for at in ran) and any(outside + build < at < build + hint for at in ran)


def test_a_font_with_no_glyph_in_its_ranges_is_not_hinted():
    empty = entry(DEJAVU, 18.0, ranges=(0x4E00, 0x4EFF, 0))       # DejaVu has no CJK
    atlas = imgui.FontAtlas()
    rung, handles, stats, ms = atlas.bake([empty, entry(DEJAVU, 20.0)], FIT, 16384)
    assert rung == 0 and stats[0] == (0, 0) and stats[1][0] > 500
