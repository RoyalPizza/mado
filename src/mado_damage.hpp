#pragma once

#include "mado_render.hpp"

#include <cstdint>
#include <vector>

// Internal: finds which parts of the window changed since the last frame, so only those are
// drawn. The window is divided into square cells. Everything drawn in a cell goes into one
// number for it; a cell whose number is the same as last time looks the same too.

//
// Scrolling changes every cell, but most of the pixels only move. For an area that is scrolling,
// each row of pixels also gets a number, counted from the top of the content instead of the
// window. Rows whose number is the same as it was at their old place are moved, not drawn.

// A scrolling area as it was in one frame.
struct MadoScrollView
{
    uint32_t id = 0;
    MadoRect rect;
    double x = 0.0; // how far it is scrolled, in whole pixels
    double y = 0.0;
};

struct MadoDamage
{
    int width = 0;
    int height = 0;
    int columns = 0;
    int lines = 0;   // of cells
    bool all = true; // the next frame must draw everything
    std::vector<uint64_t> cells;
    std::vector<uint64_t> cells_before;
    std::vector<MadoScrollView> views_before;
    uint32_t moving = 0; // the area that rows are kept for; 0 for none
    std::vector<uint64_t> rows_now;
    std::vector<uint64_t> rows_before;

    MadoChange change;  // the result
    float share = 0.0f; // how much of the window it draws
};

void mado_damage_find(MadoDamage& damage, const MadoDrawList* layers, int layer_count, int width,
                      int height, MadoColor background, const std::vector<MadoScrollView>& views);
