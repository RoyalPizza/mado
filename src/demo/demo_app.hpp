#pragma once

#include "demo/demo_text.hpp"
#include "mado.hpp"

#include <array>
#include <string>

// What the demo shows: every widget, a page for each kind. It knows nothing about Win32, so the
// window and the test scripts can both run it.

constexpr int DEMO_CARD_COUNT = 4;

// A card that can be dragged, on the Layers page.
struct DemoCard
{
    int number = 0;
    float x = 0.0f; // in the page, at 100% scale
    float y = 0.0f;
    int clicks = 0;
};

struct DemoApp
{
    int page = 0;
    int theme = 0;
    bool show_pages = true;
    std::string status = "Ready";
    bool quit = false;

    // Controls
    int clicks = 0;
    int tab = 0;
    bool option_a = true;
    bool option_b = false;
    std::array<bool, 5> tools = { true, false, false, true, false };
    std::string name = "Hanako";
    std::string empty;
    std::string dialog_name;
    float split = 250.0f; // at 100% scale
    int double_clicks = 0;
    int right_clicks = 0;
    int middle_clicks = 0;

    // List
    MadoScroll list_scroll;
    int selected = 2;
    std::string jump;

    // Text
    TextView text;
    std::string find = "street";

    // Layers; the last card is on top
    std::array<DemoCard, DEMO_CARD_COUNT> cards;
    float grab_x = 0.0f;
    float grab_y = 0.0f;

    // From the last frame, for the window.
    MadoTitleBar title;
    MadoRect drag_area; // the part of the title bar that moves the window
};

void demo_app_init(DemoApp& app);

// Builds one frame. Call it between mado_begin_frame and mado_end_frame.
void demo_app_frame(DemoApp& app, int width, int height, bool maximized);
