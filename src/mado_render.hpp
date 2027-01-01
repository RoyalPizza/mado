#pragma once

#include "mado.hpp"

#include <string>
#include <string_view>
#include <vector>

// Internal: what a renderer must provide. Each mado_render_*.cpp implements all of it, and an
// app's build script compiles exactly one of them.

enum class MadoCommandType
{
    FILL_RECT,
    FILL_ROUND_RECT,
    DRAW_ROUND_RECT,
    DRAW_LINE,
    TEXT,
    MONO,
};

struct MadoCommand
{
    MadoCommandType type = MadoCommandType::FILL_RECT;
    MadoRect clip;
    MadoRect bounds;  // everything it can draw on, inside clip
    MadoRect rect;    // DRAW_LINE: from (x, y) to (x + width, y + height). MONO: top-left only
    bool cut = false; // it reaches outside clip
    MadoColor color;
    float radius = 0.0f;
    float line_width = 0.0f;
    MadoFont font = MadoFont::UI;
    MadoAlign align = MadoAlign::LEFT;
    float size = 0.0f;
    int text_start = 0; // in MadoDrawList::text
    int text_len = 0;
    int run_start = 0; // in MadoDrawList::runs
    int run_count = 0;
};

// One layer of a frame.
struct MadoDrawList
{
    std::vector<MadoCommand> commands;
    std::string text;
    std::vector<MadoRun> runs;
};

// Starts the renderer for a window. Returns false on failure, with a message in error.
bool mado_render_init(void* window, std::string& error);
void mado_render_shutdown();

// The family for MadoFont::UI. Falls back to Segoe UI if it isn't installed.
void mado_render_set_ui_font(const char* family);

// What has to happen to the last frame's picture to make it this frame's.
struct MadoChange
{
    // First the pixels in moved go up by moved_by (down if negative), for scrolling. Zero: none.
    MadoRect moved;
    int moved_by = 0;
    // Then these are drawn. Whole pixels.
    std::vector<MadoRect> rects;
};

// Draws layers, first at the bottom, and shows them in the window.
bool mado_render_draw(const MadoDrawList* layers, int layer_count, int width, int height,
                      MadoColor background, const MadoChange& change, std::string& error);

// For tests: whether the picture in the window is exactly what drawing all of it would give.
bool mado_render_check(const MadoDrawList* layers, int layer_count, MadoColor background,
                       std::string& error);

// Draws the same off screen and saves it as a PNG.
bool mado_render_save_png(const MadoDrawList* layers, int layer_count, int width, int height,
                          MadoColor background, const char* path, std::string& error);

// See mado_text_x, mado_text_hit, mado_text_width and mado_mono_cell.
float mado_render_text_width(std::string_view text, MadoFont font, float size);
float mado_render_text_x(std::string_view text, MadoFont font, float size, int offset);
int mado_render_text_hit(std::string_view text, MadoFont font, float size, float x);
void mado_render_mono_cell(float size, float& width, float& height);
