"""What a style rule costs in the binding, per fill: kept answers, new answers and the recheck.

    python tests/benchmark_relative_style.py

- plain: the run with no rule, what the others are read against.
- kept: every answer is known (relative_style.h: rule_ask finds it).
- asked: every answer is new, so the rule is called (core.pyx: _style_answer).
- recheck: style_changed asks a rule again for all it answered, once a frame.
- font plain, kept, asked: a push_font and its pop_font in a run with no font rule, with one
  whose answers are known, and with one that is asked (relative_style.h: FontRun::push).
- font stops: the same push in a run that sits on stops (a list for `font`), which asks no rule.
- labels: a row of sibling rectangles with one glyph each, plain, with colour and radius,
  or with colour and relative size and weight.
- outline written, kept, asked, number: an outline drawn on each fill, in a styled run with no
  outline rule, with one whose answers are known, with one that is asked for each (each another
  width), and with a number (relative_style.h: Style::outlined).
FILLS and RUNS are the levers.
"""
from time import perf_counter_ns

import meltygui_imgui as imgui

FILLS = 64          # fills per run, side by side, each another colour
RUNS = 300          # runs per case; the fastest is reported


def colour(parent, delta):
    return parent + delta + 0.03


def corner(parent, delta):
    return parent + delta + 2.0


def ring(parent, delta):
    return parent + delta + 0.5


def run(capture, outlined=False, varied=False):
    draw = imgui.get_window_draw_list
    capture.begin(FILLS * 10, 10)
    for at in range(FILLS):
        shade = 0.1 + 0.8 * at / FILLS
        draw().add_rect_filled(at * 10, 0, at * 10 + 9, 9, (shade, shade, shade))
        if outlined:
            draw().add_rect(at * 10, 0, at * 10 + 9, 9, (0.5, 0.5, 0.5), 2.0, 0, 1.5 + at / FILLS if varied else 1.5)
    capture.end()


def labels(capture):
    capture.begin(FILLS * 10, 24)
    draw = imgui.get_window_draw_list()
    for i in range(FILLS):
        x = i * 10
        draw.add_rect_filled(x, 0, x + 9, 24, (0.2, 0.2, 0.2))
        draw.add_text(x + 1, 1, (1., 1., 1.), 'A')
    capture.end()


def letters(capture, font, pushes=FILLS):
    capture.begin(100, 10)
    for _ in range(pushes):
        imgui.push_font(font)
        imgui.pop_font()
    capture.end()


def fastest(body, before=None):
    best = None
    for _ in range(RUNS):
        if before is not None:
            before()
        start = perf_counter_ns()
        body()
        took = perf_counter_ns() - start
        best = took if best is None or took < best else best
    return best


def next_frame():
    imgui.end()
    imgui.render()
    imgui.new_frame()
    imgui.begin('host')


def main():
    context = imgui.create_context()
    io = imgui.get_io()
    io.ini_file_name = None
    io.display_size = (800, 600)
    # Two fonts told as 13 and 14 points of one family: what a host's bake tells (set_style_fonts).
    small, large = io.fonts.add_font_default(), io.fonts.add_font_default()
    io.fonts.get_tex_data_as_rgba32()
    sizes = {13.0: small, 14.0: large}
    imgui.set_style_fonts([(small, 0, 13.0, 400.0), (large, 0, 14.0, 400.0)], lambda family, size, weight: sizes.get(size))
    imgui.set_style_curve(64.0, 16.0)
    imgui.new_frame()
    imgui.begin('host')
    plain, styled = imgui.DrawCapture('plain'), imgui.DrawCapture('styled')
    styled.restyle(colour, radius=corner)
    results = {
        'plain': fastest(lambda: run(plain)),
        'kept': fastest(lambda: run(styled)),
        'asked': fastest(lambda: run(styled), imgui.forget_styles),
    }
    run(styled)
    recheck = fastest(lambda: (imgui.style_changed(colour), imgui.style_changed(corner)), next_frame)
    for name, took in results.items():
        print(f'{name:8} {took / FILLS:8.1f} ns a fill')
    print(f'{"recheck":8} {recheck / FILLS:8.1f} ns a fill')
    lettered = imgui.DrawCapture('lettered')
    lettered.refont(lambda parent, delta: parent + delta)
    stopped = imgui.DrawCapture('stopped')
    stopped.refont((14.0, 13.0), place=0.0)
    empty = fastest(lambda: letters(plain, large, 0))
    pushes = {
        'plain': (fastest(lambda: letters(plain, large)) - empty) / FILLS,
        'kept': (fastest(lambda: letters(lettered, large)) - fastest(lambda: letters(lettered, large, 0))) / FILLS,
        'asked': fastest(lambda: letters(lettered, large, 1), imgui.forget_styles) - fastest(lambda: letters(lettered, large, 0), imgui.forget_styles),
        'stops': (fastest(lambda: letters(stopped, large)) - fastest(lambda: letters(stopped, large, 0))) / FILLS,
    }
    for name, took in pushes.items():
        print(f'font {name:8} {took:8.1f} ns a push and pop')
    lettered.restyle(colour)
    lettered.refont(lambda parent: 14 if parent == 13 else 13, lambda parent: parent + 100)
    for name, capture in (('plain', plain), ('colour', styled), ('relative', lettered)):
        print(f'labels {name:8} {fastest(lambda: labels(capture)) / FILLS:8.1f} ns a fill with text')
    lettered.close()
    stopped.close()
    written = imgui.DrawCapture('written')
    written.restyle(colour)
    bare = fastest(lambda: run(written))
    rings = {'written': (fastest(lambda: run(written, True)) - bare) / FILLS}
    if hasattr(imgui, 'STYLE_STROKE'):
        # asked: each outline another width, so each is a new answer
        for name, outline, before in (('kept', ring, None), ('asked', ring, imgui.forget_styles), ('number', 2.0, None)):
            written.restyle(colour, outline=outline)
            varied = before is not None
            rings[name] = (fastest(lambda: run(written, True, varied), before) - fastest(lambda: run(written), before)) / FILLS
    for name, took in rings.items():
        print(f'outline {name:8} {took:8.1f} ns an outline')
    written.close()
    imgui.set_style_fonts((), None)
    plain.close()
    styled.close()
    imgui.end()
    imgui.render()
    imgui.destroy_context(context)


if __name__ == '__main__':
    main()
