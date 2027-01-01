# Mado

A small drawing and UI library for native Windows desktop tools, in C-style C++. It is a leaner
alternative to Dear ImGui: the app owns its window and message loop, and Mado draws the shapes, text and
widgets inside it. *Mado* (窓) is Japanese for "window".

![The demo app: buttons, checkboxes, text boxes, tabs and a split pane](docs/screenshots/main.png)

## Features

- **Immediate mode**: a widget is a function call, `if (mado_button("Save", rect, MadoButton::NORMAL))`.
  There are no objects to keep in sync with the app's data.
- **Widgets**: buttons, checkboxes, text boxes with undo, lists, tabs, menus, context menus, dialogs,
  tooltips, scrolling areas, split panes, a status bar and a title bar.
- **Sharp text** through DirectWrite, with a fast path for a screen full of fixed-width text.
- **Sleeps when idle**: 0% processor use until there is input, and only the parts of the window that
  changed are drawn again.
- **Small**: the demo is one exe of about 400 KB and uses about 20 MB of memory at 1080p, because it
  draws without loading the GPU driver.
- **Long lists**: a list of millions of rows costs the same as the rows in view.
- **Themes**: Matsuri, Graphite, Daylight and Washi.
- **No dependencies** beyond the C++ standard library and Windows.

![A list of a million rows with a context menu](docs/screenshots/list.png)

![The four themes: Matsuri, Graphite, Daylight and Washi](docs/screenshots/themes.png)

## Status

Version 0.1.0, the first one. Everything above works and is tested, but no real app uses it yet, so
expect functions to change. It has no docking, one window per process, and no screen reader support. See
[the tasks](docs/TASKS.md).

## Requirements

Windows 10 or 11, 64-bit, and Visual Studio with the C++ workload. Built and tested on Windows 11 with
Visual Studio 2026.

## Building

```
git clone https://github.com/RoyalPizza/mado.git
cd mado
build.bat release
```

Without `release` it makes a debug build. Both go to `bin\`.

## Trying the demo

Run `bin\mado-demo.exe`, or get it from the
[latest release](https://github.com/RoyalPizza/mado/releases/latest). It has a page for
each kind of thing: controls, a list of a million rows, a long text, overlapping layers, and drawing.

## Using it in an app

There is no library to build or link. Add the files listed under `MADO` in [build.bat](build.bat) to the
app's own build, and include [mado.hpp](src/mado.hpp), which documents every function. The window code to
start from is [src/demo/main.cpp](src/demo/main.cpp), and [src/demo/demo_app.cpp](src/demo/demo_app.cpp)
shows the widgets in use.

```cpp
mado_begin_frame(width, height, scale, seconds);
if (mado_button("Save", { 10, 10, 100, 32 }, MadoButton::PRIMARY))
{
    save_file();
}
mado_end_frame();
```

## Tests

```
bin\mado-test.exe                              input, focus, overlap, menus, dialogs, text boxes
bin\mado-demo.exe --script src\demo\tour.txt   visits every widget and saves pictures to obj\
bin\mado-demo.exe --fuzz 1 300                 random drawing and input, checked pixel by pixel
bin\mado-demo.exe --bench all 1920 1080 1      times stress scenes
```

The demo is a window program, so add `2>&1 | more` to see what it prints.

## Docs

- [Design](docs/design.md): the decisions, how it works, and measurements.
- [Tasks](docs/TASKS.md): what is done and what is next.
