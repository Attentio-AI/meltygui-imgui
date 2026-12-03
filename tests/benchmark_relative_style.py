"""What a style rule costs in the binding, per fill: kept answers, new answers and the recheck.

    python tests/benchmark_relative_style.py

- plain: the run with no rule, what the others are read against.
- kept: every answer is known (relative_style.h: rule_ask finds it).
- asked: every answer is new, so the rule is called (core.pyx: _style_answer).
- recheck: style_changed asks a rule again for all it answered, once a frame.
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


def run(capture):
    draw = imgui.get_window_draw_list
    capture.begin(FILLS * 10, 10)
    for at in range(FILLS):
        shade = 0.1 + 0.8 * at / FILLS
        draw().add_rect_filled(at * 10, 0, at * 10 + 9, 9, (shade, shade, shade))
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
    io.fonts.get_tex_data_as_rgba32()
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
    plain.close()
    styled.close()
    imgui.end()
    imgui.render()
    imgui.destroy_context(context)


if __name__ == '__main__':
    main()
