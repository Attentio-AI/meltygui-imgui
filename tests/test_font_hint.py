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
# fractional size, a bold face, and small sizes where hinting grows glyphs a row.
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


ROOM = 4       # font_bake.h GLYPH_ROOM: the room stb leaves left of and above a glyph, in texels


def hint_atlas(width, height, pixels, fonts):
    """`fonts`: (handle, path, size, ranges) per font to hint. Returns the A8 bytes, the stats and
    each glyph's place as the probe reads it, (x0, y0, x1, y1, tx0, ty0, tx1, ty1) by codepoint."""
    load_flags = (freetype.FT_LOAD_TARGET_LIGHT | freetype.FT_LOAD_FORCE_AUTOHINT
                  | freetype.FT_LOAD_NO_BITMAP)
    subpixel = freetype.FT_LOAD_TARGET_MONO | freetype.FT_LOAD_FORCE_AUTOHINT | freetype.FT_LOAD_NO_BITMAP
    alpha = np.frombuffer(pixels, np.uint8).reshape(height, width).copy()
    stats, faces, places = [], {}, []
    for handle, path, size, ranges in fonts:
        cps = expand_ranges(ranges)
        rects = probe_glyph_rects(handle, cps, width, height)
        if path not in faces:
            faces[path] = freetype.Face(str(path))
        face = faces[path]
        box = face.ascender - face.descender
        scale = size / box
        baseline = math.floor(face.ascender * scale + 1)
        em = int(round(size * face.units_per_EM / box * 64))
        face.set_char_size(0, em, 72, 72)
        seen, moved = set(), {}
        hinted = fallback = 0
        for cp, (qx0, qy0, qx1, qy1, tx0, ty0, tx1, ty1) in rects.items():
            if (tx0, ty0) in seen:
                continue
            seen.add((tx0, ty0))
            if face.get_char_index(cp) == 0:
                continue
            # x from the mono fit on a grid of subpixels, y from the light one
            face.set_char_size(0, em, 216, 72)
            face.load_char(chr(cp), subpixel)
            fit = face.glyph._FT_GlyphSlot.contents.outline
            xs = [fit.points[i].x for i in range(fit.n_points)]
            face.set_char_size(0, em, 72, 72)
            face.load_char(chr(cp), load_flags)
            outline = face.glyph._FT_GlyphSlot.contents.outline
            if len(xs) == outline.n_points:
                for i, x in enumerate(xs):
                    outline.points[i].x = math.floor(x / 3 + 0.5)
            g = face.glyph
            g.render(freetype.FT_RENDER_MODE_LCD)
            bm = g.bitmap
            rows, bw, pitch = bm.rows, bm.width, abs(bm.pitch)
            if rows == 0 or bw == 0:
                continue
            raw = ctypes.string_at(bm._FT_Bitmap.buffer, rows * pitch)
            src = np.frombuffer(raw, np.uint8).reshape(rows, pitch)[:, :bw]
            ink_rows, ink_cols = np.flatnonzero(src.any(1)), np.flatnonzero(src.any(0))
            if not ink_rows.size:
                continue
            i0, i1, j0, j1 = int(ink_rows[0]), int(ink_rows[-1]) + 1, int(ink_cols[0]), int(ink_cols[-1]) + 1
            # a texel more on a side whose outermost ink is a pixel's far subpixel (a blue first, a red last)
            left, right = int(j0 % 3 == 2), int((j1 - 1) % 3 == 0)
            quad = j1 - j0 + left + right
            px0, py0 = tx0 - ROOM, ty0 - ROOM          # the glyph's place, after an empty first column and row
            if 1 + quad + (tx1 == width) > tx1 - px0 or 1 + i1 - i0 > ty1 - py0:
                fallback += 1
                continue
            alpha[ty0:ty1, tx0:tx1] = 0
            alpha[py0 + 1:py0 + 1 + i1 - i0, px0 + 1 + left:px0 + 1 + left + j1 - j0] = src[i0:i1, j0:j1]
            x0, y0 = g.bitmap_left + (j0 - left) / 3, baseline - g.bitmap_top + i0
            moved[(tx0, ty0)] = (x0, y0, x0 + quad / 3, y0 + i1 - i0, px0 + 1, py0 + 1, px0 + 1 + quad, py0 + 1 + i1 - i0)
            hinted += 1
        stats.append((hinted, fallback))
        places.append({cp: moved.get(rect[4:6], rect) for cp, rect in rects.items()})
    return alpha.tobytes(), stats, places


def placed(atlas, handles):
    """Each hinted font's glyphs as the probe reads them from `atlas`, by codepoint."""
    before = imgui.get_current_context()
    context = imgui.create_context(atlas)
    imgui.set_current_context(context)
    try:
        return [probe_glyph_rects(handles[2 * n], expand_ranges(ranges), atlas.texture_width, atlas.texture_height)
                for n, (path, px, ranges) in enumerate(FONTS)]
    finally:
        imgui.destroy_context(context)
        if before is not None:
            imgui.set_current_context(before)


def test_a_hinted_glyph_keeps_its_quad_on_the_subpixel_grid():
    # The LCD shader reads a glyph right when its quad starts on a third of a pixel and a whole row,
    # with three texels a pixel across and one a row: hinting moves quads by whole texels and rows.
    atlas = imgui.FontAtlas()
    rung, handles, stats, ms = atlas.bake(entries(), FIT, 16384)
    off = [(px, chr(cp), rect) for (path, px, ranges), glyphs in zip(FONTS, placed(atlas, handles))
           for cp, rect in glyphs.items()
           if abs(3 * rect[0] - round(3 * rect[0])) > 1e-3 or abs(rect[1] - round(rect[1])) > 1e-3
           or abs(rect[6] - rect[4] - 3 * (rect[2] - rect[0])) > 1e-3 or abs(rect[7] - rect[5] - (rect[3] - rect[1])) > 1e-3]
    assert not off, f'{len(off)} glyph quads off the grid, e.g. {off[:3]}'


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


@pytest.mark.parametrize('snap', [True, False])
def test_every_pixel_a_glyph_inks_is_drawn(snap):
    # Found in a real render on 12-10: a quad trimmed to its ink left out the pixel of an outermost
    # subpixel (a blue first, a red last), so no fragment ran there and that colour was lost. Each
    # inked texel's pixel centre is in the quad, and the texels the shader taps past it are empty.
    atlas = imgui.FontAtlas()
    wanted = [(*e[:5], snap and e[5], *e[6:]) for e in entries()]
    rung, handles, stats, ms = atlas.bake(wanted, FIT, 16384)
    assert all(hinted and not kept for hinted, kept in stats[::2])
    alpha = np.frombuffer(bytes(atlas.alpha()), np.uint8).reshape(atlas.texture_height, atlas.texture_width)
    centre = lambda third: third // 3 * 3 + 1.5             # the centre of the pixel a third is in, in thirds
    lost = []
    for (path, px, ranges), glyphs in zip(FONTS, placed(atlas, handles)):
        for cp, (x0, y0, x1, y1, tx0, ty0, tx1, ty1) in glyphs.items():
            ink = np.flatnonzero(alpha[ty0:ty1, tx0:tx1].any(0))
            if not ink.size:
                continue
            start, end = round(3 * x0), round(3 * x1)
            past = [column for column in (tx0 - 1, tx1) if 0 <= column < atlas.texture_width]
            # Any amount of padding works if the ink survives each possible pen position.
            for phase in (0,) if snap else (0, 1, 2):
                if (centre(start + phase + ink[0]) < start + phase or centre(start + phase + ink[-1]) >= end + phase
                        or alpha[ty0:ty1, past].any()):
                    lost.append((px, chr(cp), phase))
    assert not lost, f'{len(lost)} glyphs with inked pixels left undrawn, e.g. {lost[:6]}'


def test_the_hint_is_the_python_pass_byte_for_byte():
    # stb's bitmaps in the layout of a bake with entries to hint: those entries, with no FreeType
    assert not imgui.set_freetype(ctypes.util.find_library('c'))
    stb = imgui.FontAtlas()
    rung, handles, stats, ms = stb.bake(entries(), FIT, 16384)
    assert stats == [(0, 0)] * len(stats)
    assert imgui.set_freetype(LIBRARY)
    start = time.perf_counter()
    expected, expected_stats, expected_places = oracle(stb, handles)
    python_ms = (time.perf_counter() - start) * 1e3

    hinted = imgui.FontAtlas()
    rung, handles, stats, ms = hinted.bake(entries(), FIT, 16384)
    assert (hinted.texture_width, hinted.texture_height) == (stb.texture_width, stb.texture_height)
    print(f'hint: C++ {ms["hint"]:.1f} ms, Python {python_ms:.1f} ms, {len(FONTS)} fonts, stats {stats[::2]}')
    assert stats[::2] == expected_stats and stats[1::2] == [(0, 0)] * len(FONTS)    # merges are not hinted
    # every hinted glyph has room, the ones hinting grows a row included
    assert all(kept == 0 and count > 200 for count, kept in expected_stats)
    got = bytes(hinted.alpha())
    assert got != bytes(stb.alpha())
    assert got == expected
    got_places = placed(hinted, handles)
    assert [sorted(font) for font in got_places] == [sorted(font) for font in expected_places]
    assert [rect for font in got_places for cp in sorted(font) for rect in font[cp]] == pytest.approx(
        [rect for font in expected_places for cp in sorted(font) for rect in font[cp]], abs=1e-4)


def test_a_stem_covers_whole_subpixels_at_every_size():
    # Lukas: the text "needs to always align with the sub pixels", at any size. A stem on whole
    # subpixels (texels) comes out of FreeType's LCD filter, which is symmetric, the same both ways;
    # one with an edge texel partly covered does not. 4 levels of 255: the snapped x is kept in 26.6,
    # so an edge may be a 64th of a pixel off.
    sizes = [12 + step / 2 for step in range(13)]
    atlas = imgui.FontAtlas()
    rung, handles, stats, ms = atlas.bake([entry(DEJAVU, px, (0x20, 0x7F, 0)) for px in sizes], FIT, 16384)
    context = imgui.create_context(atlas)
    imgui.set_current_context(context)
    try:
        width, height = atlas.texture_width, atlas.texture_height
        alpha = np.frombuffer(bytes(atlas.alpha()), np.uint8).reshape(height, width)
        off = []
        for px, handle in zip(sizes, handles):
            for ch in 'lI|':
                qx0, qy0, qx1, qy1, tx0, ty0, tx1, ty1 = probe_glyph_rects(handle, [ord(ch)], width, height)[ord(ch)]
                row = alpha[(ty0 + ty1) // 2, tx0:tx1].astype(int)
                row = row[np.flatnonzero(row)[0]:np.flatnonzero(row)[-1] + 1]
                if np.abs(row - row[::-1]).max() > 4:
                    off.append((px, ch, row.tolist()))
    finally:
        imgui.destroy_context(context)
    assert not off, f'{len(off)} of {3 * len(sizes)} stems between subpixels, e.g. {off[:3]}'


def test_only_a_font_at_three_texels_a_pixel_is_hinted():
    stb, hinted = imgui.FontAtlas(), imgui.FontAtlas()
    wanted = [entry(DEJAVU, 18.0, hint=False), entry(DEJAVU, 16.0, oversample=2), entry(MONO, 14.0, hint=False)]
    stb.bake(wanted, FIT, 16384)
    rung, handles, stats, ms = hinted.bake([entry(DEJAVU, 18.0, hint=False)] + wanted[1:], FIT, 16384)
    assert stats == [(0, 0)] * 3 and bytes(hinted.alpha()) == bytes(stb.alpha())


def test_a_library_without_freetype_hints_nothing():
    stb, plain = imgui.FontAtlas(), imgui.FontAtlas()
    stb_handles = stb.bake(entries(hint=False), FIT, 16384)[1]
    assert not imgui.set_freetype(ctypes.util.find_library('c'))
    rung, handles, stats, ms = plain.bake(entries(), FIT, 16384)
    assert stats == [(0, 0)] * len(stats)
    # Each glyph as stb drew it, the same quad and texels, in the roomier layout of a bake to hint.
    def drawn(atlas, handles):
        alpha = np.frombuffer(bytes(atlas.alpha()), np.uint8).reshape(atlas.texture_height, atlas.texture_width)
        return [{cp: (rect[:4], alpha[rect[5]:rect[7], rect[4]:rect[6]].tobytes()) for cp, rect in font.items()}
                for font in placed(atlas, handles)]
    assert drawn(plain, handles) == drawn(stb, stb_handles)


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
