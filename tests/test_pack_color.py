"""pack_color and style_color in the binding give the bytes of the Python packer they replaced.

`reference` below is that packer (meltygui hdr_color.py, 2026-12-10), kept here to compare against.
"""
import math
import random

import pytest

import meltygui_imgui as imgui

SDR = 0x80000000
GAMUT = ((0.6274039409879355, 0.3292829774978541, 0.04331308151421036),
         (0.06909727778274018, 0.919540438674391, 0.011362283542869014),
         (0.016391420754644927, 0.08801332126905458, 0.8955952579763005))
NAN, INF = float('nan'), float('inf')


def decode(c):
    s = -1.0 if c < 0.0 else 1.0
    c = abs(c)
    return s * c / 12.92 if c <= 0.04045 else s * ((c + 0.055) / 1.055) ** 2.4


def code(v, rng, octaves):
    if v <= 0.0:
        return 0
    c = int(1.0 + 254.0 * (1.0 + math.log2(v / rng) / octaves) + 0.5)
    return 0 if c < 1 else (255 if c > 255 else c)


def reference(r, g, b, a=1.0, rng=64.0, octaves=12.0, gamut=GAMUT):
    if a != a:
        a = 0.0
    alpha = int(a * 127.0 + 0.5)
    alpha = 0 if alpha < 0 else (127 if alpha > 127 else alpha)
    if 0.0 <= r <= 1.0 and 0.0 <= g <= 1.0 and 0.0 <= b <= 1.0:
        return SDR | alpha << 24 | int(b * 255.0 + 0.5) << 16 | int(g * 255.0 + 0.5) << 8 | int(r * 255.0 + 0.5)
    if r >= -0.02 and g >= -0.02 and b >= -0.02 and r <= 1.0 and g <= 1.0 and b <= 1.0:
        return reference(max(0.0, r), max(0.0, g), max(0.0, b), a, rng, octaves, gamut)
    v = decode(r), decode(g), decode(b)
    lin = [m[0] * v[0] + m[1] * v[1] + m[2] * v[2] for m in gamut]
    codes = [code(min(rng, max(0.0, c)), rng, octaves) for c in lin]
    return alpha << 24 | codes[2] << 16 | codes[1] << 8 | codes[0]


def reference_style(*color, **curve):
    packed = reference(*color, **curve)
    return ((packed & 0xFF) / 255.0, (packed >> 8 & 0xFF) / 255.0, (packed >> 16 & 0xFF) / 255.0, (packed >> 24 & 0xFF) / 255.0)


def colours(seed=7):
    rand = random.Random(seed)
    u = rand.uniform
    alphas = [1.0, 0.0, 0.5, NAN, -1.0, 2.0, 1e30, -1e30, -0.0, 0.5 / 127, 126.5 / 127, 0.49999 / 127, -0.003, 1.0000001]
    edges = [0.0, -0.0, 1.0, 0.5, -0.02, -0.020000001, -0.019999, 1.0000001, 0.9999999, 0.04045, 0.040451, -0.04045,
             1e-300, -1e-300, 5e-324, 2.0, 64.0, 1e6, -3.0, NAN, INF, -INF, 0.5 / 255, 1.5 / 255, 254.5 / 255]
    out = [(r, g, b, 1.0) for r in edges for g in edges for b in edges]
    out += [(0.3, 0.6, 0.9, a) for a in alphas] + [(3.0, -0.2, 0.9, a) for a in alphas]
    for _ in range(1500):
        out.append((u(0, 1), u(0, 1), u(0, 1), u(-0.2, 1.2)))                 # inside sRGB
        out.append((u(0, 12), u(0, 12), u(0, 12), u(0, 1)))                   # brighter than white
        out.append((u(-2, 2), u(-2, 2), u(-2, 2), u(0, 1)))                   # outside the gamut
        out.append((u(-0.03, 0.01), u(-0.03, 1.01), u(-0.03, 0.5), u(0, 1)))  # around the snap to sRGB
        out.append((2.0 ** u(-14, 7), 2.0 ** u(-14, 7), -2.0 ** u(-14, 2), 1.0))  # the whole log curve
    return out


@pytest.fixture
def curve():
    yield imgui.set_color_curve
    imgui.set_color_curve(64.0, 12.0)
    imgui.set_color_gamut(GAMUT)


def test_every_colour_packs_to_the_bytes_of_the_python_packer(curve):
    wrong = [c for c in colours() if imgui.pack_color(*c) != reference(*c)]
    assert not wrong, (len(wrong), wrong[:5])


def test_a_style_colour_is_the_packed_bytes_as_floats(curve):
    wrong = [c for c in colours() if imgui.style_color(*c) != reference_style(*c)]
    assert not wrong, (len(wrong), wrong[:5])
    assert imgui.style_color(0.2, 0.4, 0.6) == (51 / 255.0, 102 / 255.0, 153 / 255.0, 1.0)


def test_alpha_is_optional_and_the_arguments_have_their_names(curve):
    assert imgui.pack_color(0.2, 0.4, 0.6) == imgui.pack_color(r=0.2, g=0.4, b=0.6, a=1.0) == SDR | 0x7F000000 | 153 << 16 | 102 << 8 | 51
    assert imgui.pack_color(1, 0, 0) == SDR | 0x7F0000FF
    assert isinstance(imgui.pack_color(4.0, 4.0, 4.0), int)


def test_a_new_range_and_octaves_reach_the_packer(curve):
    sample = [c for c in colours(3)[-2000:]]
    before = [imgui.pack_color(*c) for c in sample]
    for rng, octaves in ((16.0, 8.0), (64.0, 16.0), (4.0, 12.0)):
        curve(rng, octaves)
        now = [imgui.pack_color(*c) for c in sample]
        assert now == [reference(*c, rng=rng, octaves=octaves) for c in sample]
        assert now != before
    curve(64.0, 12.0)
    assert [imgui.pack_color(*c) for c in sample] == before


def test_a_new_gamut_reaches_the_packer(curve):
    plain = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
    imgui.set_color_gamut(plain)
    sample = colours(5)[-500:]
    assert [imgui.pack_color(*c) for c in sample] == [reference(*c, gamut=plain) for c in sample]
