# Mado design

**Status: approved 2027-01-01.**

This is a first version to learn from. It may be rebuilt completely once real apps have used it, so
when in doubt it picks the smaller, simpler option.

## What Mado is

A drawing and UI library for native desktop tools: shapes, sharp text, and the widgets that make up
an app's frame. The app draws its own content (a page, a canvas, a grid of cells, a long text)
with the same shape and text calls the widgets use.

| The app owns | Mado owns |
| --- | --- |
| `WinMain`, the window, the message loop, `window_proc` | Drawing to the window |
| File dialogs, files, settings | Fonts, measuring and drawing text |
| Its data and its content area | Widgets, and their hover, focus and click state |
| Win32 side of a custom title bar (`WM_NCHITTEST`, snap layouts) | How the title bar looks |

There is no platform layer. Window code is direct Win32 in each app; the demo is the copy to start
from. The cost is that each app repeats it, which is accepted.

## Decisions

| Topic | Decision | Why |
| --- | --- | --- |
| UI style | Immediate mode | Less code, no objects to keep in sync with app data |
| Renderer | One interface; the implementation is chosen at compile time | The app's code doesn't change, and the exe holds only the renderer it uses |
| First renderer | Direct2D in software mode, with DirectWrite | Already proven in Jimusho. Soroban measured about 10 MB instead of 39 MB without the GPU driver |
| More renderers | Only when a real app needs one (Linux, or one that is too slow) | Each one is real work, mostly for text |
| Platform | Windows only for now | Same |
| Use in apps | Source compiled into the app by its own build script | No library build to keep in step; matches the no-build-system standard |
| Windows | One per process | Lets state be file-level `static`. Supporting more means passing a context to every call |
| Units | Physical pixels; Mado scales its own widgets by the DPI scale | Same as Jimusho |
| Look | Matsuri by default; the theme is a plain struct of colours and sizes | `dev-standards/themes` |
| Proof | A demo app in this repo | No real app is at risk if Mado is rebuilt |

## Files

```
src/mado.hpp               the only header apps include
src/mado.cpp               input, frames, the command list
src/mado_widgets.cpp       widgets, built only on mado.hpp and the shared state
src/mado_theme.cpp         themes
src/mado_damage.cpp        finds the parts of the window that changed
src/mado_render.hpp        internal: what a renderer must provide
src/mado_render_d2d.cpp    the Direct2D renderer
src/mado_internal.hpp      internal: what the widgets need from mado.cpp
src/demo/                  the demo app; main.cpp is the window code to copy
src/tests/                 tests, with a renderer that draws nothing
```

Choosing a renderer means compiling one `mado_render_*.cpp` and not the others. No defines.

## How a frame works

1. `window_proc` passes input to Mado, which stores it.
2. When a frame is due, the app calls `mado_begin_frame`, its own UI code, then `mado_end_frame`.
3. Draw calls don't draw at once. They are added to a command list, in layers: window, popups,
   dialogs, tooltips.
4. `mado_end_frame` hands the list to the renderer, lowest layer first.

The list is there because a menu is called early in the frame but must appear over content drawn
after it. It also keeps renderers small: they only play back a list.

```cpp
// window_proc
case WM_MOUSEMOVE:
    mado_mouse_move((float)GET_X_LPARAM(lparam), (float)GET_Y_LPARAM(lparam));
    return 0;

// one frame
mado_begin_frame(width, height, scale);
if (mado_button("Save", save_rect))
    save_file();
draw_page(content_rect); // the app's own drawing
mado_end_frame();
```

### Idle

`mado_wait_ms()` tells the message loop how long it may sleep: 0 when a frame is due now, a time when
something is pending (a blinking caret, a tooltip), or forever. The app passes it to
`MsgWaitForMultipleObjects`, along with handles for its own background work. Mouse movement only asks
for a frame when what's under the mouse changes or a button is held. `mado_request_frame()` is for the
app's own changes.

Every frame that handled a click or a key is followed by one more. Something drawn early in the frame
may show the state from before the click, such as a status bar above the widget that changed it.

### Input

Input waits in a queue, in order. A frame takes only as much as it can tell apart: one mouse position
and one press and release, and nothing typed after a key that can move the keyboard, such as Tab. The
rest gets the next frame. So ten clicks at once are ten clicks, and a press counts where the mouse was.

### Who has the mouse

One area has the mouse, decided once at the start of a frame: the highest layer with input, and in it
the area made last, which is drawn on top. It goes by where areas were in the last frame, since that
is what the user saw. While an area is held, no other one is hovered.

### Drawing only what changed

The window is divided into 64 pixel cells. Each gets a number made from everything drawn in it, and
only cells whose number changed are drawn again. Apps do nothing for this. When a frame changes
nothing, nothing is drawn or copied.

An area that scrolls up or down and holds a lot of text has its pixels moved, and only the new rows
drawn. That needs rows that are a whole number of pixels high, as `mado_px` gives.

Direct2D is slow at switching between shapes and text, so text waits until a shape would cover it.

### Which widget is which

A widget is identified by a hash of its label plus the ids pushed around it with `mado_push_id`. Text
after `##` in a label counts for the id but isn't shown. Two widgets with the same id in one frame
assert in debug builds.

### Popups and input

While a popup or dialog is open, widgets on lower layers don't react to the mouse or keyboard. This
uses the popup rectangles from the previous frame, because this frame's aren't known yet.

## Text

- UTF-8 in the API, converted to UTF-16 inside the renderer.
- UI text goes through DirectWrite layouts, cached by text, font and size. Entries unused for a while
  are dropped, so memory stays flat.
- Long fixed-width text gets its own call, `mado_draw_mono`: a line of text with colour runs, on a fixed cell grid,
  drawn as glyph runs without building a layout. This is the fast path for a full screen of text.
  Characters the font lacks fall back to a layout.
- Measuring, and finding the character under the mouse, are part of the renderer interface.
- Japanese input (IME): Mado reports where the caret is and the app positions the composition window.
- Rich text, such as Kami's page, is out.

## Widgets in the first version

Label, button, icon button, checkbox, text box (one line), selectable list row, tabs, menu bar,
context menu, dialog, tooltip, scrolling area with scrollbars, split pane, status bar, title bar.

Widgets take a rectangle. Small helpers cut rows and columns off a rectangle; there is no automatic
layout engine.

Text boxes need the clipboard, which belongs to the app: it gives Mado two functions at startup, one
to read text and one to write it.

## Left out on purpose

- Docking and panels that pull out into their own windows
- More than one window per process
- Rich text, and a multi-line text box
- Animation beyond smooth scrolling
- Screen reader support. A real gap, and worth revisiting before anything is meant for other people
- Linux, macOS and GPU renderers
- Moving the Jimusho apps over. Possible later, now that it wouldn't cost them memory

## Checking it

- `mado-demo --script <file>` plays a list of input without showing a window and saves frames as PNGs.
  `src/demo/tour.txt` visits every widget.
- `mado-demo --fuzz <seed> <frames>` draws random shapes and plays random input, and compares every
  frame pixel by pixel with drawing all of it in the plainest way.
- `mado-test` covers the parts without a window: clicks, focus, menus, dialogs, text boxes, scrolling
  and sleeping.
- `mado-demo --bench <scene or all> <width> <height> <scale>` times stress scenes.

| Release build, 1080p | Target | First version | Now |
| --- | --- | --- | --- |
| Full screen of dense text, scrolling | Under 7 ms | 3.7 ms | 2.4 ms |
| The same at 4K, 100% scaling | Under 16 ms | 13.6 ms | 5 ms |
| A frame where nothing changed | | 3.7 ms | 0.3 ms |
| 1,280 buttons, mouse moving over them | | 9.1 ms | 0.5 ms |
| 20,000 buttons, most out of view | | 38 ms | 3.8 ms |
| A million rows, scrolling | | 1.6 ms | 1.6 ms |
| Private memory, demo window | Under 30 MB | 20 to 28 MB | 20 to 27 MB |

In the demo's window, as a share of one core: idle 0%, typing 6% (was 39%), moving over a list 4%
(was 23%), smooth scrolling about 32% (was about 53%).

Measured on an i7-13650HX with other programs running. The 4K numbers are from a 1080p screen.

## Drawing without the GPU

Decided at milestone 1: stay with software Direct2D. What remains is Direct2D's own speed (about 2.5
microseconds for a rounded box or a short label) and copying to the window (0.5 ms or more at 1080p). A
faster version would need the GPU or drawing code of our own.

Frames are drawn into one bitmap and copied to the window with GDI. Direct2D's own window target keeps
two bitmaps: it used about 10 MB more at 1080p and was about 20% slower.

## Known small differences

Direct2D draws curves with a fractional line width a few shades differently from place to place, and
with dozens of font sizes in use it does the same with text. So a pixel that was kept can be a few
shades off from one drawn again. It can't be seen; the fuzz test avoids both cases to stay exact.
