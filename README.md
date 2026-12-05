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
positions. Text origins align to physical framebuffer pixels only when drawing,
restoring crisp 1x text and allowing pixel-sized steps on Retina displays without
rounding scroll offsets or interaction coordinates. Applications and font sizes
still use logical coordinates. Rebuild the native extension on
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
(8 bits a channel, 7 of alpha under the SDR bit). A colour outside that range goes to
the packer the host registers once with `set_wide_color(packer)`, called as
`packer(r, g, b, a) -> ImU32`; MeltyGUI registers its HDR encoding. Without a packer
such a colour raises `ValueError`.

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
  that level as written, each a `StyleValue` of three channels (from 2.0.17). Its
  arithmetic is channel by channel, with a number, a bare tuple or another one:
  `parent + delta + 0.03`, `(parent + delta) * (1.0, 0.9, 0.8)`. The rule answers three
  channels or a number for all. `tint`, the view's own opaque background
  as extended sRGB `(r, g, b)`, is its first level.
- Everything else (text, lines, outlines, other shapes, see-through fills) keeps its
  written offset from the level it is drawn on.

Channels are extended Display P3 (P3 primaries, the sRGB curve, no ceiling). A colour
that ends outside sRGB is packed on the host's HDR curve, given once with
`set_style_curve(range, octaves)`. A rule is asked once per pair of parent and offset;
`forget_styles()` drops the answers when a rule is replaced. What a rule raises is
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

From 2.0.10 a rule may read what is outside it: `style_changed(rule)` asks the rule again
for all it has answered, at most once a frame, and is True when an answer is another one
now. The rule's answers are dropped then; the host runs again the views that were drawn
with the old ones.

From 2.0.11 one rule's answers can be dropped: `forget_style(address)`, with the rule's
`id`. Answers are kept by that address, so a host that frees a rule calls it before
another rule can be given the address.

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
