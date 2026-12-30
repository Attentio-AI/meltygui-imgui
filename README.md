# meltygui-imgui

Namespaced imgui bindings maintained for MeltyGUI, based on the upstream source
recorded in [UPSTREAM.json](UPSTREAM.json). Original authorship and licenses are
preserved. This repository contains the binding source and its release tooling.

```sh
uv pip install meltygui-imgui
```

```python
import meltygui_imgui
```

The current release is **2.0.0.post3**, with wheels for Linux x86-64 (glibc 2.28
or newer) and Windows x86-64 on CPython 3.11, 3.12 and 3.13. It installs `meltygui_imgui` without
overwriting the upstream `imgui` package. The 3.13 wheel is generated with
Cython 3.2; 3.11 and 3.12 keep the Cython 0.29 bindings.

### When no wheel matches

On any other platform or Python, pip and uv fall back to the source archive
without saying that no wheel matched. The build prints a banner naming your
platform and the prebuilt targets (installers show it with `-v`, or when the
build fails). A source build needs a C++ compiler and takes a few minutes. uv
ignores the upper Python bound, so on a newer Python it also builds from
source; pip refuses instead. Pass `--only-binary meltygui-imgui` to make a
missing wheel an error rather than a compilation.

The bundled Dear ImGui and font-helper license notices are included in the artifacts.

## Fractional coordinates (2.0.3)

The maintained binding retains fractional mouse, window, scroll and cursor
positions. From 2.0.25 measurement keeps fractional advances all the way through
wrapping and box layout. At drawing time a 3x horizontal atlas with PixelSnapH
disabled aligns each glyph to the nearest third of a physical pixel and each
line to a pixel row. Other fonts keep whole-pixel origins. A `DrawCapture` view's text
aligns to the view's own pixels, as a host draws it at a whole pixel. Applications
and font sizes still use logical coordinates. Rebuild the native extension on
each target platform when upgrading; copying Python modules is insufficient.
Hosts that interpolate a dense font atlas can define
`IMGUI_ENABLE_FRACTIONAL_TEXT`; Hub's iOS Retina runtime does this to retain
continuous touch scrolling.

## Shared-context draw capture

The 2.0.4 binding adds `DrawCapture(identity)` and `is_frame_active()` for MeltyGUI's
retained renderer. A capture owns draw buffers, while widget IDs, keyboard/text
state, clipboard and frame lifecycle remain in the host ImGui context. `begin`
temporarily provides local view coordinates; `end` restores the parent layout,
input coordinates and unfinished child/style scopes. Read `draw_lists` before
reusing or closing the capture. The host calls `new_frame` and `render` once.

A window ImGui owns that the view's body begins (a combo's list, a popup, a menu,
a tooltip) is no part of the capture: ImGui draws it over the frame. As `end`
returns it is left where the view is on the host, and the next `begin` finds it
where the body put it. `DrawCapture.floating` says whether the last run began one,
as bits (1 some, 2 one needs another frame, 4 the pointer is over one): ImGui
draws such a window only in a frame its view runs in, so a host runs that view in
every frame it draws. `DrawCapture.floats_at(x, y)` says whether one is at a place
on the host, where the pointer is the view's and not what lies beneath.

```python
capture = imgui.DrawCapture("stable-view-key")
capture.begin(width, height, origin_x, origin_y)
try:
    draw_view()
finally:
    capture.end()
# Copy capture.draw_lists into the renderer's owned command packets.
```

2.0.5 adds a fused scope for one retained view. `begin_view(width, height, x, y,
label)` is `begin` plus `push_id(label)` and `begin_group()`. `end_view(end_if_idle)`
closes the group and ID scope and returns `(content_width, content_height, live,
buffers)`; a view without a live widget also ends its capture there when
`end_if_idle` is set, otherwise the caller reads item and input state, calls `end()`
and then `buffers()`. `buffers()` gives the address and element count of each draw
list's command, vertex and index buffer, for a renderer that copies them natively.

## Draw list colours

From 2.0.6 every colour of a draw list call is `(r, g, b)` or `(r, g, b, a)` floats;
a packed `ImU32` is still taken. Inside [0, 1] the floats are packed by the binding
(8 bits a channel, 7 of alpha under the SDR bit). A colour outside that range is packed
by the binding too, as MeltyGUI's HDR encoding (`pack_color.h`): Rec. 2020 on a log curve.
`pack_color(r, g, b, a=1.0)` is that packer as a call, `style_color(r, g, b, a=1.0)` the
four floats of it for a style entry. The host sets the curve with
`set_color_curve(range, octaves)` and the primaries with `set_color_gamut(rows)`.
`set_wide_color(packer)` still puts a packer of the host's, called as
`packer(r, g, b, a) -> ImU32`, in place of the binding's for the colours outside [0, 1].

```python
draw_list = imgui.get_window_draw_list()
draw_list.add_rect_filled(0, 0, 120, 40, (0.2, 0.24, 0.3))
draw_list.add_text(8, 12, (1.0, 1.0, 1.0, 0.8), "label")
```


## Relative styles

From 2.0.7 a retained view can be drawn with relative colours. `DrawCapture.restyle(rule,
tint=None, portal=False, base=None)` sets it for the view's runs from then on; `rule` None
leaves the view as written. `base`, extended sRGB `(r, g, b)`, is drawn in place of what
the view sits on: it is painted behind the view, and all the view draws follows it. While the view draws, into its own draw list or those of ImGui's
child windows:

- An opaque filled rectangle is a level. Its colour is `rule(parent, delta)`: `parent`
  is the colour of the level it is drawn on, as styled, and `delta` its own offset from
  that level as written, each an RGBA `StyleValue` before compositing. Its
  arithmetic is channel by channel, with a number, a bare tuple or another one:
  `parent + delta + 0.03`, `(parent + delta) * (1.0, 0.9, 0.8)`. Scalar and RGB arithmetic preserve alpha. Return RGB for opaque fills or RGBA for explicit opacity.
  A styled transparent rectangle still holds its original children. `tint`, the view's own opaque background
  as extended sRGB `(r, g, b)`, is its first level.
- Everything else (text, lines, outlines, other shapes, see-through fills) keeps its
  written offset from the level it is drawn on.

Channels are extended Rec. 2020 (the sRGB curve, no ceiling). A colour
that ends outside sRGB is packed on the host's HDR curve, given once with
`set_style_curve(range, octaves)`. The binding caches one answer per pair of parent
and offset. An ordering comparison on a `StyleValue`, including Python's `min` and
`max`, restarts the rule with floats for each RGB channel, corner or side.
For example, `lambda parent, delta: min(0.2, parent + delta)` caps RGB and keeps
opacity. Keep rules free of side effects. Comparing an individual channel
like `parent.r` keeps the whole value available.
`forget_styles()` drops answers when a rule is replaced. What a rule raises is
raised by `buffers()`.

From 2.0.8 corner radii are relative the same way: `restyle(..., radius=rule)` asks
`rule(parent, delta)` once for the four corners of a level (top left, top right, bottom
right, bottom left, in pixels), with the corners of the level it is drawn on and its own
written offsets from them, each a `StyleValue` of four; it answers four radii or a number
for all. An outline or a thin fill keeps its written offset from the
corners of the fill under it, so it follows that fill's shape. Each corner is drawn with
its own radius.

From 2.0.9 the rules of a run can be replaced while it draws: `capture.rules(rule,
radius=None)` styles what the view draws from there on, in place of the rules its run
began with, and the levels drawn so far stay. A host uses it for a style that holds for
a part of a view's body. The next run begins with the rules of `restyle` again; a run
that is not styled ignores it. `STYLE_RULES` says the binding has it.

A rule can read values outside it. At most once a frame, `style_changed(rule)`
rechecks the answers still used by drawings and discards unused entries.
A cached view keeps its answers until it redraws or closes. Repainting its
foreground replaces only the foreground's answers. If a live answer changes,
the binding drops the rule's cache and the host redraws the affected views.

From 2.0.11 one rule's answers can be dropped: `forget_style(address)`, with the rule's
`id`. Answers are kept by that address, so a host that frees a rule calls it before
another rule can be given the address.

A margin rule gets all four sides together as a `StyleValue` in left, top, right, bottom
order. For example, `lambda parent: parent + (4, 0, 0, 0)` adds four pixels on the left.
It can return four sides, a uniform number, or None to skip that element.
From 2.0.20 the width of an outline is relative the same way: `restyle(..., outline=rule)`
asks `rule(parent, delta)` once for each outline (`add_rect`, and ImGui's frame and window
borders) with numbers: `parent` the width of the outline of the fill it is drawn on, as drawn (0
where none is), and `delta` its own width as written less that one's as written. It answers a
width, or None for the one written. A signed number shifts the original width.
Zero leaves the outline unchanged. A rule can ask for `depth` to
step through nested outlines.
An outline that hugs its fill is that fill's own, and what is drawn inside the fill measures from
it. A wider outline keeps its outer edge and grows inward, its round corners with it; one under a
pixel is a fainter pixel and 0 draws none. `rules(rule, radius, outline)` takes it for a push, and
a child that styles outlines is seated again when the outline around it changes. Lines, circles
and other strokes keep their width. `STYLE_STROKE` says the binding has it.

From 2.0.21 a level can be drawn by a host's shader in place of its fill: `DrawCapture.relook(look)`
tells a view's effects, `looks(look)` those of the levels drawn from here on in a run. A level under
effects is written as a draw command of its own whose texture is the address of a row (its shape,
its corners as drawn and the values of the host's program: `relative_style.h`, `LookRow`) with the
low bit set, which the host's raster reads in place of a texture; a part with a reach is a quad
that far out, written before the fill. A value can be a rule of that value on the level around it,
and `retone()` asks those rules again between runs and returns the rows when one moved.
`STYLE_EFFECT` says a binding has it.

Since 2.0.23, `DrawCapture.layers(font_color=...)` sets text colour relative
to the opaque fill under the text. Fixed RGB values pin an offset and keep
the text's alpha. In 2.0.24 each rule receives its own layer's resolved fill
as `parent` and the text minus the fill entering that layer as `delta`.
Use the same layer ID in both sequences. A zero background offset records
the position of a text-only rule between fill changes.

In 2.0.22, `STYLE_LAYERS` indicates ordered composition. `DrawCapture.layers`
accepts sequences of layer IDs and rules for fills, corners and outlines.
Size and weight use the same order in `refont`, `fonts` and `open_style_font`.
Each property stores as many steps as the active styles supply. A child
that redraws independently reads its parent's intermediate results.

Relative sizes, weights and stops also follow the opaque fills of a capture. The
font for a fill is resolved from the one below, using the same containment as colour.
Text keeps its written offset on that fill. A block still styles bare text directly.
Flowing text uses this font for both measurement and drawing. Wrapped text uses
the narrower of its wrap limit and the space inside the enclosing box. Direct
draw-list text reserves no layout space. A child takes its fill's font when seated.

From 2.0.18 a font is relative to the font around it. The host tells the fonts of its atlas
after each bake, `set_style_fonts([(font, family, size, weight), ...], resolver)`, with
`resolver(family, size, weight)` giving the font of a family at a size in authored points and
a weight, or None while it is not baked (asked once per bake). `capture.refont(font=None,
weight=None, on=True, above=None)` gives a view its rules for the runs from then on: each a
rule, a number or None. A run begins with the font they make of the font around the view
(the one current where it is drawn, or as its last run inside `above` found it when it runs
alone), and every `push_font` in its body is pushed as they answer. A rule is asked
`rule(parent, delta)` or `rule(parent)`: `parent` is the size (or weight) in force around
it, as styled, and `delta` how much larger the code wrote this font, 0 unless it pushed
one. A number shifts the value where it enters, and a pushed font keeps its written offset
from it; None keeps the written offset. Sizes are held to 4..96 and weights to 100..900. A
font the host did not tell is pushed as written. `capture.fonts(font, weight, on)` replaces
the rules for the rest of a run, and `font_open(sizes, weights)` / `font_close()` are a
block that asks them of the font in force. `STYLE_FONT` says the binding has it.

A host keeps the font around each view call: `style_font()` is the font in force here as a
number (the same number is the same family, size and weight, written and styled), and
`capture.around(number)` tells a view the font at its call, which a run of the view alone
begins with, with or without a rule. `open_style_font(font, weight, sizes, weights)` and
`close_style_font()` push a style's font outside any view, for the text a host draws on
every frame; a view called under it begins with it. `style_font_inside(depth=1)` is the size
in pixels of the font a view called here begins with, asked of the rule ahead: what lays
out the views it calls measures their rows with it.

The binding also measures labels before painting a box. It starts at the
enclosing fill of the current view and steps through the same fonts as the
draw list, including the selected segment of a control. This keeps measured
bounds independent of the preceding sibling or the previous frame.

From 2.0.19 the typeface is relative too, and a property can be stops. Each of `font`,
`weight`, `face` and `level` of `capture.refont(font, weight, on, above, face, level, place)`
is a rule, a number or None, and the first three may be a list: the stops, read at the place
of the text. Numeric stops shift the written size and weight. Each run moves by `place` when supplied, else to
what the `level` rule makes of the place around the view, else one stop on; the place is held
to the longest list. Between two stops a size and a weight are linear and a family is the
nearer one. A family is the host's number (`set_style_fonts(fonts, resolver, kin)`, with `kin`
the typeface of each family: a pushed font takes the family around it only when it is of the
typeface the code wrote there). A face rule is asked `rule(parent, delta)` with the family
around and the family as written, and answers a family, -1 for the one around or None for the
one written. `capture.fonts(font, weight, on, face, level)` replaces the rules for the rest of
a run, `font_open(sizes, weights, faces, levels, place)` opens a block (a block keeps the
place unless it is given one or a `level` rule), and `open_style_font(font, weight, sizes,
weights, face, level, faces, levels, place)` does it outside any view. `style_font()` also
tells places apart. `STYLE_FACE` says the binding has it.

A view that runs inside its parent sits on the fill of the parent that holds it. A child
is drawn over everything its parent draws, so once the parent's run has ended
`parent.seat(child, x, y)` seats the child on the parent's finished levels, and says
whether the child was styled on another one and is to run again. `moved` says whether a
run drew other levels than the run before it, and `tint` gives the styled tint back.

```python
capture.restyle(lambda parent, delta: parent + delta + 0.04, tint=(0.14, 0.15, 0.17))
capture.begin_view(width, height, x, y, b'view')
```

The hooks are in `imgui-cpp/imgui_draw.cpp` (`AddRectFilled`, `AddConvexPolyFilled`,
`AddPolyline`, `AddRectFilledMultiColor`, `AddText`); the state and the colour math in
`meltygui_imgui/relative_style.h`. With no styled view drawing they cost one test of a
thread local pointer.

## Experimental layout recording

Inside an active ImGui window, seed a measurement once and reuse the value
at each related call. After the recording, query a direction with `forward`
or replay an absolute input with `at`. Neither query calls the view again.

```python
import meltygui_imgui as imgui
from meltygui_imgui.layout import Recorder

with Recorder() as tape:
    height = tape.seed("height", 40)
    imgui.dummy(120, height)
    imgui.get_cursor_screen_pos()

row, cursor = tape.forward(height=1)
# The row bottom and following cursor each move down one pixel.
assert row.values[3] == cursor.values[1] == 1
larger = tape.at(height=46).records
```

[The recorder](meltygui_imgui/layout.py) exposes the submitted values and
signed responses from [the native tape](meltygui_imgui/layout.h). Zero means
stationary for this query. A component of `None` means unknown. Inspect
`tape.losses` for detected losses and record again after a branch changes
which items are submitted. See [layout tests](tests/test_layout.py).

[Visual grouping](meltygui_imgui/visual_hierarchy.h) answers which marks
belong together. [Placement](meltygui_imgui/visual_paint.h) shares coincident
edges per side. Draw-list text can carry a visual leaf ID. Ordinary text
widgets currently record generic items. Clip pushes are outside the tape,
so matching predicted coordinates alone cannot verify clipped pixels or
input. The [capture code](meltygui_imgui/retained_capture.h) applies the
first placement and maps hits.

## Fonts baked off the render thread

`FontAtlas()` is an atlas of its own. `atlas.bake(entries, rungs, max_texture)` adds each
`(data, size_pixels, glyph_ranges, merge, oversample_h, pixel_snap_h, spacing_x, spacing_y, hint)`
from the font file's bytes (copied), builds, tries each `(width, oversample_cap)` rung until the
texture is at most `max_texture` high, and hints the entries marked `hint` with FreeType once
`set_freetype(path)` has opened the FreeType library: the autohinter fits each glyph vertically
(light) and puts its stems on whole subpixels across (its mono fit on a grid three times as fine),
so text sits on the same subpixels at every size. The LCD render goes into the glyph's place, its
stb rect with the room stb leaves left of and above it (`GLYPH_ROOM`, 4 texels for a hinted bake
plus 2 for fractional placement, `font_bake.h`), and the glyph's quad moves to it by whole texels, a texel wider on a
side whose edge pixel would otherwise not be drawn: no hinted glyph is clipped, loses an edge
subpixel or is left as stb drew it. It holds no GIL:
call it on a thread. It returns the rung used, the font of each entry (None when stb cannot read
it), the hinted and kept glyph counts and the build and hint times. Between frames a context's
atlas takes the result, `io.fonts.adopt(atlas)`: its pointer, its texture id and every context on
it stay, and `atlas.release()` (on a thread) frees the old contents. `io.fonts.alpha()` is the
texels without a copy.

`font_stand_in(font, targets, family, size, weight)` is a font of a size not baked yet: the
glyphs of `font` at native resolution within one pixel for fractional advances, scaled about the
baseline otherwise. Every advance, the line height and the baseline match what a
bake of `targets` (that bake's entries as `bake` takes them, the base, then its merges) will
have, so wrapping stays put when the real font lands. It is told as
`set_style_fonts` tells a font, and freed when its atlas adopts or is cleared. The code is in
`meltygui_imgui/font_bake.h` and `ImFontStandIn` in `imgui-cpp/imgui_draw.cpp`.

## IntelliJ IDEA / PyCharm

The package ships `.pyi` signatures for its native extensions, including the
top-level re-exports. These give the IDE the real Python keyword names, such as
`begin(label, closable=False, flags=0)`, instead of names reconstructed from
Cython's C-style docstrings (`str_label`, `ImGuiWindowFlags_flags`). Runtime
functions and calling conventions are unchanged. Types that are not fully
modeled remain `Any` to avoid rejecting supported conversions and callbacks.
The stubs also retain the positional-only restrictions of Cython 0.29 builds on
Python 3.11/3.12; Python 3.13 builds use Cython 3's keyword support.

Install the updated package into the IDE's selected Python interpreter. If an
existing project still shows the old generated skeleton, reload the interpreter
paths or invalidate the IDE caches and restart.

After editing the Cython API, regenerate the checked-in stubs:

```sh
uv run --no-project --with Cython==0.29.37 python tools/generate_stubs.py
```

CI checks for stale stubs and verifies that wheels and the source archive contain
both `.pyi` files and the `py.typed` marker.

## Build

Docker is required. The manylinux image and Python build dependencies are pinned.
The wheel is built from the generated source archive, which is also published
for local compilation when a matching wheel is unavailable.

```sh
python3 tools/build.py
python3 tools/verify.py dist
uvx --from twine==7.0.0 twine check --strict dist/*.whl dist/*.tar.gz
```

Use `--sudo-docker` if Docker requires sudo. Source builds require a C++ compiler.

The Windows wheels are built on Windows from that same source archive. With the
MSVC build tools and uv installed, and the archive from `tools/build.py` in `dist`:

```sh
python tools/build_windows.py
python tools/verify.py dist --platform windows
```

delvewheel bundles the MSVC C++ runtime, so the wheels need no redistributable.

## Publish

Pushes to `main` and pull requests build and test without uploading. A `v*` tag
or a manual run with `publish=true` publishes the verified Linux and Windows wheels and the source
archive through PyPI trusted publishing. Published versions cannot be replaced.
Publishing downloads the existing artifacts from a successful release-workflow
run for the exact source commit; it does not rebuild or retest. Run preparation
again if those artifacts are missing or expired.

Configure a pending GitHub publisher at https://pypi.org/manage/account/publishing/:

| Field | Value |
| --- | --- |
| PyPI project | `meltygui-imgui` |
| Owner | `Attentio-AI` |
| Repository | `meltygui-imgui` |
| Workflow | `release.yml` |
| Environment | `pypi` |

Then, after the main-branch build passes, create and push `v2.0.0.post3`.
No API token belongs in this repository.

## Licenses and changes

See [LICENSE](LICENSE), [LICENSES](LICENSES), and [MELTYGUI.md](MELTYGUI.md).
The primary changes are the Python namespace, pinned build dependencies,
Python 3.12 support, and rebuilt Cython extensions.
