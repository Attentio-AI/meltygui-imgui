"""CPU median per submission. Run from the binding environment with Python."""
from statistics import median
from time import perf_counter_ns

import meltygui_imgui as ui


def rows(height):
    draw = ui.get_window_draw_list()
    for label in LABELS:
        x, y = ui.get_cursor_screen_pos()
        ui.invisible_button(label, 184, height)
        draw.add_rect_filled(x, y, x + 184, y + height, 0xff555555)


LABELS = tuple(map(str, range(512)))


def benchmark():
    context = ui.create_context()
    io = ui.get_io()
    io.ini_file_name = None
    io.display_size = (640, 480)
    io.fonts.get_tex_data_as_rgba32()
    ui.new_frame()
    ui.begin("bench")
    capture = ui.DrawCapture("rows")
    times = [[] for _ in range(5)]
    try:
        for _ in range(34):
            start = perf_counter_ns()
            capture.begin(200, 20000)
            rows(28.)
            capture.end()
            plain = perf_counter_ns()
            if hasattr(ui.core, "_LayoutTape"):
                from meltygui_imgui.layout import Recorder

                capture.begin(200, 20000)
                with Recorder() as tape:
                    rows(tape.seed("height", 28))
                capture.end()
                recorded = perf_counter_ns()
                result = tape.forward(height=1)
                queried = perf_counter_ns()
                assert result[-1].values == (0, 511, 0, 512)
                times[1].append(recorded - plain)
                times[2].append(queried - recorded)
                if hasattr(tape, "at"):
                    replay = tape.at(height=12).records
                    end = perf_counter_ns()
                    assert replay[-1].values[-1] == tape.records[-1].values[-1] - 16 * len(LABELS)
                    times[3].append(end - queried)
                    last = len(replay) - 1
                    curves = tape.sweep([{"height": h} for h in (1, 8, 16, 32, 64)],
                                        {"last": ((last, 1), (last, 3))})
                    times[4].append(perf_counter_ns() - end)
                    assert curves == {("last", "height"): (1,) * 5}
            times[0].append(plain - start)
        for label, samples in zip(("plain", "record", "direction", "replay", "5-point sweep"), times, strict=True):
            if samples:
                print(f"{len(LABELS)} rows {label} {median(samples[4:]) / 1e6:.3f} ms")
    finally:
        capture.close()
        ui.end()
        ui.render()
        ui.destroy_context(context)


if __name__ == "__main__":
    benchmark()
