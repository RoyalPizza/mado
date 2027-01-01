# Tasks

Design: [design.md](design.md). Each milestone ends with a demo that runs.

## 0. Design

- [x] Owner approves `design.md`

## 1. Scrolling text

The risky part, before anything is built on it.

- [x] `build.bat`, debug and release
- [x] Demo window: plain Win32, per-monitor DPI, a message loop that sleeps
- [x] Command list and the Direct2D renderer: rectangles, lines, clipping, text
- [x] `mado_draw_mono`: a full screen of fixed-width text with colours
- [x] Smooth scrolling by wheel and keyboard, and typing into the text
- [x] Measure idle use, memory and frame time at 1080p and 4K against the targets
- [x] Decide: stay on software Direct2D, or not

## 2. Widget core

- [x] Ids, hover, press, focus, Tab between widgets
- [x] Layers, and blocking input below popups
- [x] Matsuri theme
- [x] Label, button, icon button, checkbox, list row, tooltip
- [x] Scripted input, PNG capture and the `assert` tests

## 3. App frame

- [x] Scrolling area, scrollbars, split pane, tabs, status bar
- [x] Menu bar, context menu, dialog
- [x] Text box: selection, clipboard, undo, IME position
- [x] Title bar, with the Win32 side and snap layouts in the demo
- [x] Demo shows every widget

## 4. Testing and speed

- [x] Input in order, topmost area wins, simulated mouse tests
- [x] Draw only what changed; move pixels when scrolling
- [x] Stress scenes, and a fuzz test that checks every pixel
- [x] Tabs and menus that don't fit can be scrolled; middle click; press and hold

## Next

- [ ] Build a real app on Mado, and fix what that shows is wrong
