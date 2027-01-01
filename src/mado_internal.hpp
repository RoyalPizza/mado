#pragma once

#include "mado.hpp"

// Internal: what mado_widgets.cpp needs from mado.cpp beyond the public functions.

// Drawn in this order, each over the one before.
enum class MadoLayer
{
    WINDOW,
    POPUP,
    DIALOG,
    TOOLTIP,
};
constexpr int MADO_LAYER_COUNT = 4;

// Everything until the matching pop is drawn on layer, unclipped, and only reacts to input when
// that layer has it.
void mado_push_layer(MadoLayer layer);
void mado_pop_layer();

// Gives all input to layer from the next frame on. Call it in every frame it should keep it.
void mado_hold_input(MadoLayer layer);

// The layer that has the input in this frame, and the one being built.
MadoLayer mado_input_layer();
MadoLayer mado_building_layer();

// The id a label has here, without making an area.
uint32_t mado_id(const char* label);

// The part of a label that is shown: up to "##".
std::string_view mado_label_text(const char* label);

// Whether the left or right button went down in this frame, anywhere.
bool mado_any_press();

// Lets the mouse wake the app over rect although a menu has the input. Returns whether the mouse
// is there.
bool mado_watch_rect(uint32_t id, MadoRect rect);

// For something that scrolls without scrollbars: how far the wheel was turned over rect, in
// pixels, down or right being positive.
double mado_take_wheel(const char* label, MadoRect rect);

// The area with the keyboard; 0 for none.
uint32_t mado_focused();

// The last area made, and how long the mouse has been resting on it (0 if it isn't).
const MadoArea& mado_last_area();
double mado_hover_time(uint32_t id);

// Whether to show which widget has the keyboard: only after Tab has been used.
bool mado_focus_visible();

// Alt was pressed and released with nothing in between.
bool mado_alt_tapped();

int mado_frame_width();
int mado_frame_height();

// A shape added now whose size isn't known yet: returns its index, for mado_patch_rect before
// the layer is popped. line_width 0 fills it.
int mado_round_rect_later(float radius, float line_width, MadoColor color);
void mado_patch_rect(int index, MadoRect rect);

bool mado_clipboard_read(std::string& text);
void mado_clipboard_write(const std::string& text);

// For tests: see mado_render_check.
bool mado_check_picture();

// Forgets widget state kept in mado_widgets.cpp. Called by mado_init.
void mado_widgets_reset();
// Ends the widgets' part of a frame. Called by mado_end_frame.
void mado_widgets_end_frame();
bool mado_widgets_popup_open();
