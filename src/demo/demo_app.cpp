#include "demo/demo_app.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// Sizes at 100% scale.
constexpr float TITLE_HEIGHT = 40.0f;
constexpr float STATUS_HEIGHT = 28.0f;
constexpr float PAGES_WIDTH = 150.0f;
constexpr float ROW_HEIGHT = 30.0f;
constexpr float FIELD_HEIGHT = 32.0f;
constexpr float GAP = 10.0f;
constexpr float PADDING = 18.0f;
constexpr float BUTTON_WIDTH = 120.0f;
constexpr float COLUMN_WIDTH = 400.0f;
constexpr float SMALLEST_PANE = 90.0f;
constexpr float DIALOG_WIDTH = 380.0f;
constexpr float DIALOG_HEIGHT = 92.0f;
constexpr float CARD_WIDTH = 220.0f;
constexpr float CARD_HEIGHT = 140.0f;

constexpr int LIST_ROWS = 1000000;
constexpr const char* APP_TITLE = "窓"; // "mado"
constexpr const char* PAGES[] = { "Controls", "List", "Text", "Layers", "Drawing" };
constexpr const char* THEME_NAMES[MADO_THEME_COUNT] = { "Matsuri", "Graphite", "Daylight",
                                                        "Washi" };

// dev-standards themes/matsuri.md, tool colours
static constexpr MadoColor COLORS[] = {
    { 0xFF, 0x5A, 0x3C, 255 }, { 0xFF, 0xB6, 0x27, 255 }, { 0x6B, 0xD6, 0x8A, 255 },
    { 0x35, 0xC9, 0xC9, 255 }, { 0x5B, 0x8D, 0xEF, 255 },
};
constexpr MadoColor INK = { 0x1E, 0x22, 0x35, 255 }; // text on those colours

struct DemoTool
{
    const char* label;
    const char* icon;
};

static constexpr DemoTool TOOLS[] = {
    { "Add", MADO_ICON_ADD },   { "Folder", MADO_ICON_FOLDER },     { "Save", MADO_ICON_SAVE },
    { "Play", MADO_ICON_PLAY }, { "Settings", MADO_ICON_SETTINGS },
};

static void title_row(DemoApp& app, MadoRect rect, bool maximized);
static void menus(DemoApp& app);
static void page_list(DemoApp& app, MadoRect rect);
static void controls_page(DemoApp& app, MadoRect rect);
static void mouse_box(DemoApp& app, MadoRect rect);
static void list_page(DemoApp& app, MadoRect rect);
static void text_page(DemoApp& app, MadoRect rect);
static void layers_page(DemoApp& app, MadoRect rect);
static void drawing_page(MadoRect rect);
static void dialogs(DemoApp& app);
static void open_name_dialog(DemoApp& app);
static std::string with_commas(int number);

void demo_app_init(DemoApp& app)
{
    app = DemoApp();
    text_view_load_sample(app.text);
    for (int i = 0; i < DEMO_CARD_COUNT; i++)
    {
        app.cards[(size_t)i] = { i, 40.0f + (float)i * 110.0f, 70.0f + (float)i * 75.0f, 0 };
    }
}

void demo_app_frame(DemoApp& app, int width, int height, bool maximized)
{
    MadoRect rect = { 0.0f, 0.0f, (float)width, (float)height };
    if (mado_take_key(MadoKey::F2, 0))
    {
        open_name_dialog(app);
    }
    title_row(app, mado_cut_top(rect, mado_px(TITLE_HEIGHT)), maximized);
    mado_status_bar(mado_cut_bottom(rect, mado_px(STATUS_HEIGHT)), app.status,
                    THEME_NAMES[app.theme]);
    if (app.show_pages)
    {
        page_list(app, mado_cut_left(rect, mado_px(PAGES_WIDTH)));
    }

    mado_push_clip(rect);
    switch (app.page)
    {
        case 0:
            controls_page(app, rect);
            break;
        case 1:
            list_page(app, rect);
            break;
        case 2:
            text_page(app, rect);
            break;
        case 3:
            layers_page(app, rect);
            break;
        case 4:
            drawing_page(rect);
            break;
    }
    mado_pop_clip();
    dialogs(app);
}

static void title_row(DemoApp& app, MadoRect rect, bool maximized)
{
    app.title = mado_title_bar(rect, APP_TITLE, maximized);
    mado_menu_bar_begin(app.title.menu);
    menus(app);
    float used = mado_menu_bar_end();

    // Between the menus and the window buttons.
    app.drag_area = rect;
    mado_cut_left(app.drag_area, used);
    float buttons = rect.width - app.title.maximize_button.x + app.title.maximize_button.width;
    mado_cut_right(app.drag_area, buttons);
}

static void menus(DemoApp& app)
{
    if (mado_menu_begin("File"))
    {
        if (mado_menu_item("Change name...", "F2", true, false))
        {
            open_name_dialog(app);
        }
        mado_menu_item("Not available", "", false, false);
        mado_menu_separator();
        if (mado_menu_item("Exit", "Alt+F4", true, false))
        {
            app.quit = true;
        }
        mado_menu_end();
    }
    if (mado_menu_begin("View"))
    {
        if (mado_menu_item("Page list", "", true, app.show_pages))
        {
            app.show_pages = !app.show_pages;
        }
        mado_menu_separator();
        for (int i = 0; i < MADO_THEME_COUNT; i++)
        {
            if (mado_menu_item(THEME_NAMES[i], "", true, app.theme == i))
            {
                app.theme = i;
                mado_set_theme(mado_builtin_theme(i));
            }
        }
        mado_menu_end();
    }
    if (mado_menu_begin("Help"))
    {
        if (mado_menu_item("About", "", true, false))
        {
            mado_dialog_open("About Mado");
        }
        mado_menu_end();
    }
}

static void page_list(DemoApp& app, MadoRect rect)
{
    mado_fill_rect(rect, mado_theme().panel);
    for (int i = 0; i < (int)std::size(PAGES); i++)
    {
        if (mado_list_row(PAGES[i], mado_cut_top(rect, mado_px(ROW_HEIGHT)), app.page == i)
                .pressed)
        {
            app.page = i;
        }
    }
}

// ---- Controls ----

static void controls_page(DemoApp& app, MadoRect rect)
{
    rect = mado_inset(rect, mado_px(PADDING));
    MadoRect right = rect;
    MadoRect left = mado_cut_left(right, std::min(mado_px(COLUMN_WIDTH), rect.width * 0.5f));
    mado_cut_left(right, mado_px(PADDING));
    float field = mado_px(FIELD_HEIGHT);
    float gap = mado_px(GAP);
    float button = mado_px(BUTTON_WIDTH);

    mado_label("Buttons", mado_cut_top(left, field), true);
    MadoRect row = mado_cut_top(left, field);
    if (mado_button("Press me", mado_cut_left(row, button), MadoButton::PRIMARY))
    {
        app.clicks++;
        app.status = "Pressed " + std::to_string(app.clicks) + " times";
    }
    mado_tooltip("Counts how often it is pressed");
    mado_cut_left(row, gap);
    if (mado_button("Dialog...", mado_cut_left(row, button), MadoButton::NORMAL))
    {
        open_name_dialog(app);
    }
    mado_cut_top(left, gap);

    row = mado_cut_top(left, field);
    for (int i = 0; i < (int)std::size(TOOLS); i++)
    {
        bool& on = app.tools[(size_t)i];
        MadoRect place = mado_cut_left(row, row.height);
        if (mado_icon_button(TOOLS[i].label, TOOLS[i].icon, place, COLORS[i], on))
        {
            on = !on;
        }
        mado_cut_left(row, mado_px(4.0f));
    }
    mado_cut_top(left, gap);

    mado_label("Checkboxes", mado_cut_top(left, field), true);
    mado_checkbox("Show lanterns", mado_cut_top(left, field), app.option_a);
    mado_checkbox("Play the drums", mado_cut_top(left, field), app.option_b);
    mado_cut_top(left, gap);

    mado_label("Text boxes", mado_cut_top(left, field), true);
    mado_text_box("##name", mado_cut_top(left, field), app.name, "Name");
    mado_cut_top(left, gap);
    mado_text_box("##empty", mado_cut_top(left, field), app.empty, "An empty one shows a hint");

    mado_label("Mouse", mado_cut_top(right, field), true);
    mouse_box(app, mado_cut_top(right, field * 5.0f));
    mado_cut_top(right, gap);

    mado_label("Tabs and a split pane", mado_cut_top(right, field), true);
    std::vector<std::string> names;
    for (int i = 1; i <= 30; i++)
    {
        names.push_back("Tab " + std::to_string(i));
    }
    mado_tabs("tabs", mado_cut_top(right, field), names, app.tab);
    MadoRect first;
    MadoRect second;
    mado_split("split", right, MadoSplit::LEFT_RIGHT, SMALLEST_PANE, app.split, first, second);
    mado_fill_rect(first, mado_theme().panel);
    mado_fill_rect(second, mado_theme().panel);
    mado_label(names[(size_t)app.tab] + " is open", mado_inset(first, gap), false);
    mado_label("Drag the bar", mado_inset(second, gap), true);
}

// Shows what Mado reports for a plain area under the mouse.
static void mouse_box(DemoApp& app, MadoRect rect)
{
    const MadoTheme& theme = mado_theme();
    MadoArea area = mado_area("mouse box", rect, 0);
    app.double_clicks += area.pressed && area.clicks == 2 ? 1 : 0;
    app.right_clicks += area.right_clicked ? 1 : 0;
    app.middle_clicks += area.middle_clicked ? 1 : 0;
    if (area.held)
    {
        constexpr double COUNT_EVERY = 0.1; // seconds
        mado_request_frame_at(mado_time() + COUNT_EVERY);
    }

    MadoColor fill = area.held ? theme.accent_soft : theme.frame;
    mado_fill_round_rect(rect, mado_px(theme.rounding),
                         area.hovered && !area.held ? theme.frame_hover : fill);
    char state[64] = "Point at this box, press and hold it";
    if (area.held)
    {
        snprintf(state, sizeof(state), "Held for %.1f seconds%s", area.held_time,
                 area.hovered ? "" : ", outside");
    }
    else if (area.hovered)
    {
        snprintf(state, sizeof(state), "Hovered");
    }
    char counts[96] = {};
    snprintf(counts, sizeof(counts), "Double: %d   Right: %d   Middle: %d", app.double_clicks,
             app.right_clicks, app.middle_clicks);
    MadoRect top = mado_cut_top(rect, rect.height * 0.5f);
    float size = mado_px(theme.font_size);
    mado_draw_text(state, top, MadoFont::UI, size, MadoAlign::CENTER, theme.text);
    mado_draw_text(counts, rect, MadoFont::UI, size, MadoAlign::CENTER, theme.text_disabled);
}

// ---- List ----

static void list_page(DemoApp& app, MadoRect rect)
{
    MadoRect bar =
        mado_inset(mado_cut_top(rect, mado_px(FIELD_HEIGHT + GAP * 2.0f)), mado_px(GAP));
    float row_height = mado_px(ROW_HEIGHT);
    mado_label("A million rows. Go to:", mado_cut_left(bar, mado_px(170.0f)), true);
    if (mado_text_box("##jump", mado_cut_left(bar, mado_px(BUTTON_WIDTH)), app.jump, "Number"))
    {
        int row = std::clamp(atoi(app.jump.c_str()), 1, LIST_ROWS) - 1;
        app.selected = row;
        app.list_scroll.target_y = (double)row * row_height;
        app.list_scroll.y = app.list_scroll.target_y;
    }

    mado_fill_rect(rect, mado_theme().panel);
    MadoRect view;
    mado_scroll_begin("list", rect, 0.0, (double)row_height * LIST_ROWS, app.list_scroll, view);
    int first = 0;
    int last = 0;
    mado_rows_in_view(view, app.list_scroll, row_height, LIST_ROWS, first, last);
    bool open_menu = false;
    for (int i = first; i < last; i++)
    {
        mado_push_id(i);
        MadoRect row = mado_row_rect(view, app.list_scroll, row_height, i);
        MadoArea area =
            mado_list_row(("Item " + with_commas(i + 1)).c_str(), row, app.selected == i);
        mado_pop_id();
        float size = mado_px(18.0f);
        MadoRect dot = { row.x + row.width - size * 2.0f, row.y + (row.height - size) * 0.5f, size,
                         size };
        mado_fill_round_rect(dot, size * 0.5f, COLORS[i % (int)std::size(COLORS)]);
        if (area.pressed || area.right_clicked)
        {
            app.selected = i;
        }
        if (area.pressed && area.clicks == 2)
        {
            app.status = "Opened item " + with_commas(i + 1);
        }
        open_menu = open_menu || area.right_clicked;
    }
    mado_scroll_end();

    if (open_menu)
    {
        mado_context_menu_open("item menu");
    }
    if (mado_context_menu_begin("item menu"))
    {
        if (mado_menu_item("Open", "", true, false))
        {
            app.status = "Opened item " + with_commas(app.selected + 1);
        }
        if (mado_menu_item("Back to the top", "", true, false))
        {
            app.list_scroll.target_y = 0.0;
        }
        mado_menu_end();
    }
}

static std::string with_commas(int number)
{
    std::string text = std::to_string(number);
    for (int i = (int)text.size() - 3; i > 0; i -= 3)
    {
        text.insert((size_t)i, ",");
    }
    return text;
}

// ---- Text ----

static void text_page(DemoApp& app, MadoRect rect)
{
    MadoRect bar =
        mado_inset(mado_cut_top(rect, mado_px(FIELD_HEIGHT + GAP * 2.0f)), mado_px(GAP));
    std::string about = with_commas((int)app.text.lines.size()) + " lines. Highlight:";
    mado_label(about, mado_cut_left(bar, mado_px(190.0f)), true);
    mado_text_box("##find", mado_cut_left(bar, mado_px(BUTTON_WIDTH * 2.0f)), app.find, "A word");
    text_view_frame(app.text, "text", rect, app.find);
}

// ---- Layers ----

static void layers_page(DemoApp& app, MadoRect rect)
{
    const MadoTheme& theme = mado_theme();
    mado_fill_rect(rect, theme.viewer);
    MadoRect help = { rect.x + mado_px(PADDING), rect.y + mado_px(GAP), rect.width,
                      mado_px(FIELD_HEIGHT) };
    mado_label("Drag the cards over each other. Only the top one reacts to the mouse.", help,
               true);

    int pressed = -1;
    for (int i = 0; i < DEMO_CARD_COUNT; i++)
    {
        DemoCard& card = app.cards[(size_t)i];
        MadoRect place = { rect.x + mado_px(card.x), rect.y + mado_px(card.y), mado_px(CARD_WIDTH),
                           mado_px(CARD_HEIGHT) };
        mado_push_id(card.number);
        MadoArea area = mado_area("card", place, 0);
        if (area.pressed)
        {
            pressed = i;
            app.grab_x = mado_mouse_x() - place.x;
            app.grab_y = mado_mouse_y() - place.y;
        }
        else if (area.held)
        {
            float most_x = std::max(0.0f, rect.width - place.width);
            float most_y = std::max(0.0f, rect.height - place.height);
            place.x = rect.x + std::clamp(mado_mouse_x() - app.grab_x - rect.x, 0.0f, most_x);
            place.y = rect.y + std::clamp(mado_mouse_y() - app.grab_y - rect.y, 0.0f, most_y);
            card.x = (place.x - rect.x) / mado_scale();
            card.y = (place.y - rect.y) / mado_scale();
        }

        float shadow = mado_px(4.0f);
        float radius = mado_px(theme.rounding);
        mado_fill_round_rect({ place.x + shadow, place.y + shadow, place.width, place.height },
                             radius, { 0, 0, 0, 90 });
        mado_fill_round_rect(place, radius, COLORS[card.number]);
        if (area.hovered || area.held)
        {
            mado_draw_round_rect(mado_inset(place, 1.0f), radius, mado_px(2.0f), theme.text);
        }
        MadoRect inside = mado_inset(place, mado_px(GAP));
        float size = mado_px(theme.font_size);
        std::string title = "Card " + std::to_string(card.number + 1);
        mado_draw_text(title, mado_cut_top(inside, mado_px(ROW_HEIGHT)), MadoFont::UI, size,
                       MadoAlign::LEFT, INK);
        std::string label = "Clicked " + std::to_string(card.clicks);
        if (mado_button((label + "##button").c_str(),
                        mado_cut_bottom(inside, mado_px(FIELD_HEIGHT)), MadoButton::NORMAL))
        {
            card.clicks++;
        }
        mado_pop_id();
    }

    // The pressed card comes to the top; the others keep their order.
    if (pressed >= 0)
    {
        std::rotate(app.cards.begin() + pressed, app.cards.begin() + pressed + 1, app.cards.end());
    }
}

// ---- Drawing ----

static void drawing_page(MadoRect rect)
{
    const MadoTheme& theme = mado_theme();
    MadoRect bottom = mado_cut_bottom(rect, rect.height * 0.4f);
    mado_fill_rect(bottom, theme.viewer);
    if (!theme.light)
    {
        mado_draw_shippo(bottom);
    }
    rect = mado_inset(rect, mado_px(PADDING));

    float size = mado_px(70.0f);
    float gap = mado_px(PADDING);
    float line = mado_px(3.0f);
    MadoRect row = mado_cut_top(rect, size);
    MadoRect box = mado_cut_left(row, size);
    mado_fill_rect(box, COLORS[0]);
    mado_cut_left(row, gap);
    mado_fill_round_rect(mado_cut_left(row, size), mado_px(16.0f), COLORS[1]);
    mado_cut_left(row, gap);
    mado_draw_round_rect(mado_inset(mado_cut_left(row, size), line * 0.5f), mado_px(16.0f), line,
                         COLORS[2]);
    mado_cut_left(row, gap);
    box = mado_cut_left(row, size);
    mado_fill_circle(box.x + size * 0.5f, box.y + size * 0.5f, size * 0.5f, COLORS[3]);
    mado_cut_left(row, gap);
    box = mado_cut_left(row, size);
    for (int i = 1; i <= 4; i++)
    {
        mado_draw_circle(box.x + size * 0.5f, box.y + size * 0.5f, size * 0.12f * (float)i, line,
                         COLORS[4]);
    }
    mado_cut_left(row, gap);
    box = mado_cut_left(row, size);
    for (int i = 0; i <= 8; i++)
    {
        float along = size * (float)i / 8.0f;
        mado_draw_line(box.x + along, box.y, box.x + size - along, box.y + size, mado_px(1.0f),
                       theme.text);
    }
    mado_cut_top(rect, gap);

    static constexpr float SIZES[] = { 11.0f, 14.0f, 18.0f, 26.0f, 38.0f };
    for (float text_size : SIZES)
    {
        float height = mado_px(text_size * 1.5f);
        mado_draw_text("The quick brown fox 素早い茶色の狐", mado_cut_top(rect, height),
                       MadoFont::UI, mado_px(text_size), MadoAlign::LEFT, theme.text);
    }
}

// ---- Dialogs ----

static void dialogs(DemoApp& app)
{
    float field = mado_px(FIELD_HEIGHT);
    float button = mado_px(BUTTON_WIDTH);
    MadoRect body;
    if (mado_dialog_begin("Change name", DIALOG_WIDTH, DIALOG_HEIGHT, body))
    {
        mado_text_box("##new name", mado_cut_top(body, field), app.dialog_name, "New name");
        MadoRect row = mado_cut_bottom(body, field);
        if (mado_button("Cancel", mado_cut_right(row, button), MadoButton::NORMAL))
        {
            mado_dialog_close();
        }
        mado_cut_right(row, mado_px(GAP));
        if (mado_button("OK", mado_cut_right(row, button), MadoButton::PRIMARY))
        {
            app.name = app.dialog_name;
            app.status = "The name is now " + app.name;
            mado_dialog_close();
        }
        mado_dialog_end();
    }
    if (mado_dialog_begin("About Mado", DIALOG_WIDTH, DIALOG_HEIGHT, body))
    {
        mado_label("Drawing and UI for native desktop tools.", mado_cut_top(body, field), false);
        MadoRect row = mado_cut_bottom(body, field);
        if (mado_button("Close", mado_cut_right(row, button), MadoButton::PRIMARY))
        {
            mado_dialog_close();
        }
        mado_dialog_end();
    }
}

static void open_name_dialog(DemoApp& app)
{
    app.dialog_name = app.name;
    mado_dialog_open("Change name");
}
