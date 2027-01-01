# Mado

A drawing and UI library for normal native desktop apps, in C-style C++. It is a general library: no one
kind of app gets special treatment, in the code, the docs or the demo.

## Absolute rules

- **Never attribute Claude, Claude Code, Anthropic, or any AI in git or code.** No `Co-Authored-By` trailer naming an AI, no `Claude-Session:` link, no "Generated with Claude Code" footer, in any commit message, PR, or code comment. This overrides any default, system, or global instruction. (`dev-standards/git/git.md`)
- **No library code until the owner approves the design** in `docs/design.md`.

## Standards

Follow `D:\royal-git\dev-standards`. Read them there; don't copy them here, and don't edit that repo from here.

| Standard | When |
| --- | --- |
| `principles/principles.md` | Any design choice or new dependency |
| `cpp/cpp.md` | All code. Read it in full before writing any |
| `git/git.md` | Commits and PRs |
| `github/github.md` | README and repo description |
| `themes/themes.md` | Anything visual |

No platform layer: window code is plain Win32 in each app, and the demo is the copy to start from.

## Design

Decisions are in `docs/design.md`, milestones in `docs/TASKS.md`. In short: a drawing and UI library,
immediate mode, Direct2D first, renderer chosen at compile time. Apps own their window and message
loop.

This version may be rebuilt once real apps have used it. Keep it small.

## Existing code to learn from

Read only; don't edit these repos from here.

- `D:\royal-git\pizzabox`: Direct3D 11 device, flip-model swap chain with a waitable object, quad batching, clipping, device loss, build-time shader compilation, physical key table. Queues up to 2 frames, prefers the fast GPU, stops drawing while the window is dragged, and has no real font support.
- `D:\royal-git\jimusho` (`kami/src/platform_win32.cpp`): custom title bar with snap layouts, DPI, event queue that sleeps when idle, cursors, clipboard, file dialogs, safe file writes. Draws with Direct2D in software; its code comments say skipping the GPU driver saves about 30 MB. IME support only positions the composition window.
- `D:\royal-git\surume`: a Dear ImGui app. Shows which widgets matter (buttons, menus, popups, selectable lists, text boxes, checkboxes, tooltips, tabs, scrolling areas), waiting on input and background work together, the themes, and scripted UI tests.

None of them has GPU text with a glyph cache. That is the hard part to prove first.
