#include "mado.hpp"

#include "mado_internal.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// Sizes at 100% scale.
constexpr float PADDING = 8.0f;
constexpr float CHECK_SIZE = 18.0f;
constexpr float ICON_SIZE = 16.0f;
constexpr float SMALL_ICON_SIZE = 12.0f;
constexpr float WINDOW_ICON_SIZE = 10.0f;
constexpr float WINDOW_BUTTON_WIDTH = 46.0f;
constexpr float TITLE_SIZE = 18.0f;
constexpr float FOCUS_LINE = 1.5f;
constexpr float CARET_WIDTH = 1.5f;
constexpr float TAB_PADDING = 14.0f;
constexpr float TAB_LINE = 2.0f;
constexpr float TAB_GAP = 2.0f;
constexpr float SPLIT_BAR = 6.0f;
constexpr float STATUS_TEXT_SIZE = 13.0f;
constexpr float MENU_ITEM_HEIGHT = 30.0f;
constexpr float MENU_TITLE_PADDING = 10.0f;
constexpr float MENU_CHECK_WIDTH = 30.0f;
constexpr float MENU_SHORTCUT_GAP = 32.0f;
constexpr float MENU_SEPARATOR_HEIGHT = 9.0f;
constexpr float MENU_BORDER = 5.0f;
constexpr float TOOLTIP_GAP = 6.0f;
constexpr float DIALOG_TITLE_HEIGHT = 44.0f;
constexpr float DIALOG_PADDING = 18.0f;
constexpr float SHIPPO_STEP = 30.0f;
constexpr float SHIPPO_LINE = 1.5f;
constexpr float SHIPPO_DOT = 2.5f;

constexpr double TOOLTIP_DELAY = 0.5;
constexpr double CARET_BLINK = 0.53;
constexpr size_t MOST_UNDO_STEPS = 200;
// A menu is built off screen once, to find its size.
constexpr float OFF_SCREEN = -100000.0f;
// Keeps menu titles' ids apart from the app's own widgets.
constexpr int MENU_BAR_ID = 0x6D656E75;

constexpr MadoColor DIM = { 0, 0, 0, 89 };
constexpr MadoColor SHADOW = { 0, 0, 0, 90 };
constexpr MadoColor CLOSE_HOVER = { 0xC4, 0x2B, 0x1C, 255 };
constexpr MadoColor WHITE = { 255, 255, 255, 255 };
constexpr MadoColor ON_ICON = { 0x1E, 0x22, 0x35, 255 }; // an icon on its own bright colour
constexpr MadoColor SHIPPO_RING = { 0x35, 0x3B, 0x5C, 255 };
constexpr MadoColor SHIPPO_GOLD = { 0xFF, 0xB6, 0x27, 255 };

// The open menu. There is at most one.
struct MadoMenu
{
    uint32_t id = 0; // 0: none is open
    bool in_bar = false;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f; // 0 until it has been built once
    float height = 0.0f;
    float scroll = 0.0f; // when it is taller than the window
    int selected = -1;
    bool reveal = false; // selected was moved by the keyboard, so bring it into view
    int item_count = 0;
    float mouse_x = 0.0f; // where the mouse last chose an item, or was when the menu opened
    float mouse_y = 0.0f;
    bool seen = false;   // built in this frame
    bool opened = false; // in this frame

    // While it is being built.
    float item_y = 0.0f;
    float widest = 0.0f;
    int next_item = 0;
    int border = 0;
    int background = 0;
};

// How far a row of tabs that doesn't fit is scrolled.
struct MadoTabStrip
{
    uint32_t id = 0;
    int current = -1; // in the last frame
    float scroll = 0.0f;
};

struct MadoMenuTitle
{
    uint32_t id = 0;
    MadoRect rect;
};

struct MadoDialog
{
    uint32_t id = 0; // 0: none is open
    uint32_t focus_before = 0;
    bool focus_first = false; // the first text box still has to get the keyboard
    bool seen = false;
    bool opened = false;
};

struct MadoTextStep
{
    std::string text;
    int caret = 0;
    int anchor = 0;
};

// The text box with the keyboard.
struct MadoTextEdit
{
    uint32_t id = 0;
    int caret = 0;
    int anchor = 0; // the other end of the selection
    float scroll = 0.0f;
    double moved = 0.0;
    bool word_drag = false; // the press was a double-click, so moving doesn't select
    bool typing = false;    // the last step was a typed character, so more typing joins it
    std::vector<MadoTextStep> undo;
    std::vector<MadoTextStep> redo;
};

struct MadoWidgetState
{
    MadoMenu menu;
    std::vector<MadoMenuTitle> titles; // of this frame's menu bar
    MadoRect bar;
    float bar_x = 0.0f;
    std::vector<MadoTabStrip> strips;
    MadoDialog dialog;
    MadoTextEdit edit;
    bool button_focused = false; // a button has the keyboard, so Enter is its
    bool next_button_focused = false;
};

static MadoWidgetState widgets;

static bool activated(const MadoArea& area);
static void draw_focus(const MadoArea& area, float radius);
static bool window_button(const char* label, const char* icon, MadoRect rect, MadoColor hover,
                          MadoColor hover_icon);
static MadoTabStrip& find_strip(uint32_t id);
static void open_menu(uint32_t id, bool in_bar, float x, float y);
static void close_menu();
static void build_menu();
static void menu_keys();
static void begin_edit(uint32_t id, const std::string& text);
static bool edit_keys(MadoTextEdit& edit, std::string& text);
static bool edit_shortcut(MadoTextEdit& edit, std::string& text, MadoKey key, bool& changed);
static void edit_select_word(MadoTextEdit& edit, const std::string& text, int offset);
static void edit_move(MadoTextEdit& edit, int offset, bool select);
static void edit_replace(MadoTextEdit& edit, std::string& text, const std::string& with,
                         bool typing);
static bool edit_step(std::vector<MadoTextStep>& from, std::vector<MadoTextStep>& to,
                      MadoTextEdit& edit, std::string& text);
static int find_word(const std::string& text, int offset, bool backward);
static bool is_word(uint32_t codepoint);
static std::string one_line(const std::string& text);

// ---- Internal ----

void mado_widgets_reset()
{
    widgets = MadoWidgetState();
}

void mado_widgets_end_frame()
{
    menu_keys();

    // Closed if the app stopped building it.
    MadoMenu& menu = widgets.menu;
    if (menu.id != 0 && !menu.seen && !menu.opened)
    {
        close_menu();
    }
    menu.seen = false;
    menu.opened = false;
    widgets.titles.clear();

    MadoDialog& dialog = widgets.dialog;
    if (dialog.id != 0 && !dialog.seen && !dialog.opened)
    {
        mado_dialog_close();
    }
    dialog.seen = false;
    dialog.opened = false;

    if (menu.id != 0)
    {
        mado_hold_input(MadoLayer::POPUP);
    }
    if (dialog.id != 0)
    {
        mado_hold_input(MadoLayer::DIALOG);
    }
    widgets.button_focused = widgets.next_button_focused;
    widgets.next_button_focused = false;
}

bool mado_widgets_popup_open()
{
    return widgets.menu.id != 0 || widgets.dialog.id != 0;
}

// ---- Simple widgets ----

void mado_label(std::string_view text, MadoRect rect, bool dim)
{
    const MadoTheme& theme = mado_theme();
    mado_draw_text(text, rect, MadoFont::UI, mado_px(theme.font_size), MadoAlign::LEFT,
                   dim ? theme.text_disabled : theme.text);
}

bool mado_button(const char* label, MadoRect rect, MadoButton kind)
{
    const MadoTheme& theme = mado_theme();
    MadoArea area = mado_area(label, rect, MADO_FOCUS_TAB);
    bool primary = kind == MadoButton::PRIMARY;
    bool used = activated(area);
    if (primary && !used && mado_building_layer() == MadoLayer::DIALOG && !widgets.button_focused)
    {
        used = mado_take_key(MadoKey::ENTER, 0);
    }

    MadoColor fill = primary ? theme.accent : theme.frame;
    MadoColor text = primary ? (theme.light ? WHITE : ON_ICON) : theme.text;
    if (area.held && area.hovered)
    {
        fill = theme.accent_soft;
        text = theme.text;
    }
    else if (area.hovered && !primary)
    {
        fill = theme.frame_hover;
    }
    float radius = mado_px(theme.rounding);
    mado_fill_round_rect(rect, radius, fill);
    if (theme.light && !primary)
    {
        mado_draw_round_rect(mado_inset(rect, 0.5f), radius, 1.0f, theme.border);
    }
    else if (primary && area.hovered && !area.held)
    {
        mado_draw_round_rect(mado_inset(rect, 1.0f), radius, mado_px(FOCUS_LINE), theme.text);
    }
    mado_draw_text(mado_label_text(label), rect, MadoFont::UI, mado_px(theme.font_size),
                   MadoAlign::CENTER, text);
    draw_focus(area, radius);
    return used;
}

bool mado_icon_button(const char* label, const char* icon, MadoRect rect, MadoColor color, bool on)
{
    const MadoTheme& theme = mado_theme();
    MadoArea area = mado_area(label, rect, MADO_FOCUS_TAB);
    bool used = activated(area);
    float radius = mado_px(theme.rounding);
    if (on)
    {
        mado_fill_round_rect(rect, radius, color);
    }
    else if (area.hovered)
    {
        mado_fill_round_rect(rect, radius, area.held ? theme.accent_soft : theme.frame_hover);
    }
    mado_draw_text(icon, rect, MadoFont::ICON, mado_px(ICON_SIZE), MadoAlign::CENTER,
                   on ? ON_ICON : color);
    draw_focus(area, radius);
    mado_tooltip(std::string(mado_label_text(label)).c_str());
    return used;
}

bool mado_checkbox(const char* label, MadoRect rect, bool& value)
{
    const MadoTheme& theme = mado_theme();
    MadoArea area = mado_area(label, rect, MADO_FOCUS_TAB);
    bool used = activated(area);
    if (used)
    {
        value = !value;
    }

    float size = mado_px(CHECK_SIZE);
    float radius = mado_px(theme.rounding * 0.5f);
    MadoRect box = mado_cut_left(rect, size);
    box.y += std::floor((box.height - size) * 0.5f);
    box.height = size;
    mado_fill_round_rect(box, radius, area.hovered ? theme.frame_hover : theme.frame);
    mado_draw_round_rect(mado_inset(box, 0.5f), radius, 1.0f, theme.border);
    if (value)
    {
        mado_draw_text(MADO_ICON_CHECK, box, MadoFont::ICON, mado_px(SMALL_ICON_SIZE),
                       MadoAlign::CENTER, theme.accent);
    }
    mado_cut_left(rect, mado_px(PADDING));
    mado_label(mado_label_text(label), rect, false);
    area.rect = box;
    draw_focus(area, radius);
    return used;
}

MadoArea mado_list_row(const char* label, MadoRect rect, bool selected)
{
    const MadoTheme& theme = mado_theme();
    MadoArea area = mado_area(label, rect, 0);
    if (selected)
    {
        mado_fill_rect(rect, theme.accent_soft);
    }
    else if (area.hovered)
    {
        mado_fill_rect(rect, theme.frame_hover);
    }
    mado_cut_left(rect, mado_px(PADDING));
    mado_cut_right(rect, mado_px(PADDING));
    mado_label(mado_label_text(label), rect, false);
    return area;
}

void mado_tooltip(const char* text)
{
    MadoArea area = mado_last_area();
    if (!area.hovered || area.held)
    {
        return;
    }
    double rested = mado_hover_time(area.id);
    if (rested < TOOLTIP_DELAY)
    {
        mado_request_frame_at(mado_time() + TOOLTIP_DELAY - rested);
        return;
    }

    const MadoTheme& theme = mado_theme();
    float size = mado_px(theme.font_size);
    float padding = mado_px(PADDING);
    float width = std::ceil(mado_text_width(text, MadoFont::UI, size)) + padding * 2.0f;
    float height = mado_px(MENU_ITEM_HEIGHT);
    float gap = mado_px(TOOLTIP_GAP);
    MadoRect rect = { area.rect.x, area.rect.y + area.rect.height + gap, width, height };
    rect.x = std::max(0.0f, std::min(rect.x, (float)mado_frame_width() - width));
    if (rect.y + height > (float)mado_frame_height())
    {
        rect.y = area.rect.y - gap - height;
    }

    mado_push_layer(MadoLayer::TOOLTIP);
    float radius = mado_px(theme.rounding * 0.5f);
    mado_fill_round_rect(rect, radius, theme.panel);
    mado_draw_round_rect(mado_inset(rect, 0.5f), radius, 1.0f, theme.border);
    mado_draw_text(text, rect, MadoFont::UI, size, MadoAlign::CENTER, theme.text);
    mado_pop_layer();
}

// ---- Text box ----

bool mado_text_box(const char* label, MadoRect rect, std::string& text, const char* hint)
{
    const MadoTheme& theme = mado_theme();
    MadoTextEdit& edit = widgets.edit;
    MadoArea area = mado_area(label, rect, MADO_FOCUS_TAB | MADO_FOCUS_CLICK);
    if (widgets.dialog.focus_first && mado_building_layer() == MadoLayer::DIALOG)
    {
        widgets.dialog.focus_first = false;
        mado_set_focus(area.id);
        area.focused = mado_input_layer() == MadoLayer::DIALOG;
    }

    float size = mado_px(theme.font_size);
    float padding = mado_px(PADDING);
    MadoRect inner = { rect.x + padding, rect.y, std::max(0.0f, rect.width - padding * 2.0f),
                       rect.height };
    bool changed = false;
    if (area.hovered)
    {
        mado_set_cursor(MadoCursor::TEXT);
    }
    if (area.focused)
    {
        if (edit.id != area.id)
        {
            begin_edit(area.id, text);
        }
        // The app may have changed the text since the last frame.
        edit.caret = std::clamp(edit.caret, 0, (int)text.size());
        edit.anchor = std::clamp(edit.anchor, 0, (int)text.size());

        int hit = 0;
        if (area.pressed || area.held)
        {
            hit = mado_text_hit(text, MadoFont::UI, size, mado_mouse_x() - inner.x + edit.scroll);
        }
        if (area.pressed && area.clicks == 2)
        {
            edit_select_word(edit, text, hit);
        }
        else if (area.pressed)
        {
            edit.word_drag = false;
            edit_move(edit, hit, mado_shift_held());
        }
        else if (area.held && hit != edit.caret && !edit.word_drag)
        {
            edit_move(edit, hit, true);
        }
        changed = edit_keys(edit, text);
    }
    else if (edit.id == area.id && mado_focused() != area.id)
    {
        edit = MadoTextEdit();
    }

    bool editing = edit.id == area.id;
    float caret_x = 0.0f;
    if (editing)
    {
        caret_x = mado_text_x(text, MadoFont::UI, size, edit.caret);
        float width = mado_text_width(text, MadoFont::UI, size);
        float line = std::max(1.0f, mado_px(CARET_WIDTH));
        float most = std::max(0.0f, width + line - inner.width);
        edit.scroll =
            std::clamp(edit.scroll, std::min(caret_x, caret_x + line - inner.width), caret_x);
        edit.scroll = std::floor(std::clamp(edit.scroll, 0.0f, most) + 0.5f);
    }
    float scroll = editing ? edit.scroll : 0.0f;

    float radius = mado_px(theme.rounding);
    mado_fill_round_rect(rect, radius, area.hovered ? theme.frame_hover : theme.frame);
    MadoColor edge = area.focused ? theme.accent : theme.border;
    if (area.focused || theme.light)
    {
        mado_draw_round_rect(mado_inset(rect, 0.5f), radius, 1.0f, edge);
    }

    mado_push_clip(inner);
    float line_height = std::floor(size * 1.5f);
    float top = std::floor(rect.y + (rect.height - line_height) * 0.5f);
    if (editing && edit.caret != edit.anchor)
    {
        float from = mado_text_x(text, MadoFont::UI, size, std::min(edit.caret, edit.anchor));
        float to = mado_text_x(text, MadoFont::UI, size, std::max(edit.caret, edit.anchor));
        mado_fill_rect({ inner.x + from - scroll, top, to - from, line_height },
                       theme.accent_soft);
    }
    if (text.empty())
    {
        mado_label(hint, inner, true);
    }
    // As wide as it needs to be, so that it is the clip that cuts it off.
    MadoRect text_rect = inner;
    text_rect.x -= scroll;
    text_rect.width = mado_text_width(text, MadoFont::UI, size) + padding;
    mado_label(text, text_rect, false);

    if (area.focused)
    {
        MadoRect caret = { std::floor(inner.x + caret_x - scroll), top,
                           std::max(1.0f, mado_px(CARET_WIDTH)), line_height };
        mado_set_caret(caret);
        double blinks = std::floor((mado_time() - edit.moved) / CARET_BLINK);
        if (std::fmod(blinks, 2.0) == 0.0)
        {
            mado_fill_rect(caret, theme.text);
        }
        mado_request_frame_at(edit.moved + (blinks + 1.0) * CARET_BLINK);
    }
    mado_pop_clip();
    return changed;
}

// ---- App frame ----

bool mado_tabs(const char* label, MadoRect rect, const std::vector<std::string>& names,
               int& current)
{
    const MadoTheme& theme = mado_theme();
    float size = mado_px(theme.font_size);
    float radius = mado_px(theme.rounding);
    int before = current;
    MadoTabStrip& strip = find_strip(mado_id(label));

    mado_push_id((int)mado_id(label));
    mado_push_clip(rect);
    float gap = mado_px(TAB_GAP);
    double wheel = mado_take_wheel("##strip", rect);
    float x = rect.x - strip.scroll;
    float total = 0.0f;
    float current_start = 0.0f;
    float current_end = 0.0f;
    for (int i = 0; i < (int)names.size(); i++)
    {
        const std::string& name = names[(size_t)i];
        std::string_view shown = mado_label_text(name.c_str());
        float width =
            std::ceil(mado_text_width(shown, MadoFont::UI, size)) + 2.0f * mado_px(TAB_PADDING);
        MadoRect tab = { x + total, rect.y, width, rect.height };
        if (i == current)
        {
            current_start = total;
            current_end = total + width;
        }
        total += width + gap;
        if (tab.x + width <= rect.x || tab.x >= rect.x + rect.width)
        {
            continue;
        }

        mado_push_id(i);
        MadoArea area = mado_area(name.c_str(), tab, MADO_FOCUS_TAB);
        mado_pop_id();
        if (activated(area) || area.pressed)
        {
            current = i;
        }

        // Rounded only at the top: the bottom corners are below the clip.
        MadoRect shape = { tab.x, tab.y, tab.width, tab.height + radius };
        bool open = i == current;
        mado_fill_round_rect(shape, radius, open || area.hovered ? theme.tab_selected : theme.tab);
        if (open)
        {
            mado_push_clip({ tab.x, tab.y, tab.width, mado_px(TAB_LINE) });
            mado_fill_round_rect(shape, radius, theme.accent);
            mado_pop_clip();
        }
        mado_draw_text(shown, tab, MadoFont::UI, size, MadoAlign::CENTER, theme.text);
        draw_focus(area, radius);
    }
    mado_pop_clip();
    mado_pop_id();

    float scroll = strip.scroll + (float)wheel;
    if (strip.current != current && current == before)
    {
        // Another tab was opened: bring it into view. (A clicked one is seen in the next frame.)
        scroll =
            std::clamp(scroll, std::min(current_end - rect.width, current_start), current_start);
        strip.current = current;
    }
    scroll = std::floor(std::clamp(scroll, 0.0f, std::max(0.0f, total - gap - rect.width)));
    if (scroll != strip.scroll)
    {
        strip.scroll = scroll;
        mado_request_frame();
    }
    return current != before;
}

void mado_split(const char* label, MadoRect rect, MadoSplit split, float smallest, float& size,
                MadoRect& first, MadoRect& second)
{
    const MadoTheme& theme = mado_theme();
    bool sideways = split == MadoSplit::LEFT_RIGHT;
    float bar_size = mado_px(SPLIT_BAR);
    float length = sideways ? rect.width : rect.height;
    float least = std::min(mado_px(smallest), std::max(0.0f, (length - bar_size) * 0.5f));
    float most = std::max(least, length - bar_size - least);
    float pixels = std::clamp(mado_px(size), least, most);

    MadoRect bar = sideways ? MadoRect{ rect.x + pixels, rect.y, bar_size, rect.height }
                            : MadoRect{ rect.x, rect.y + pixels, rect.width, bar_size };
    MadoArea area = mado_area(label, bar, 0);
    if (area.held && !area.pressed)
    {
        // The bar's middle follows the mouse.
        float mouse = sideways ? mado_mouse_x() - rect.x : mado_mouse_y() - rect.y;
        pixels = std::floor(std::clamp(mouse - bar_size * 0.5f, least, most));
        size = pixels / mado_scale();
        (sideways ? bar.x : bar.y) = (sideways ? rect.x : rect.y) + pixels;
    }
    if (area.hovered || area.held)
    {
        mado_set_cursor(sideways ? MadoCursor::SIZE_WE : MadoCursor::SIZE_NS);
    }
    mado_fill_rect(bar, theme.window);
    float line = std::max(1.0f, mado_px(1.0f));
    MadoRect middle =
        sideways
            ? MadoRect{ bar.x + std::floor((bar_size - line) * 0.5f), bar.y, line, bar.height }
            : MadoRect{ bar.x, bar.y + std::floor((bar_size - line) * 0.5f), bar.width, line };
    mado_fill_rect(middle, area.hovered || area.held ? theme.accent : theme.border);

    first = rect;
    second = rect;
    if (sideways)
    {
        first.width = pixels;
        mado_cut_left(second, pixels + bar_size);
    }
    else
    {
        first.height = pixels;
        mado_cut_top(second, pixels + bar_size);
    }
}

void mado_status_bar(MadoRect rect, std::string_view left, std::string_view right)
{
    const MadoTheme& theme = mado_theme();
    float size = mado_px(STATUS_TEXT_SIZE);
    mado_fill_rect(rect, theme.window);
    MadoRect line = rect;
    mado_fill_rect(mado_cut_top(line, std::max(1.0f, mado_px(1.0f))), theme.border);
    mado_cut_left(rect, mado_px(PADDING));
    mado_cut_right(rect, mado_px(PADDING));
    float right_width = std::ceil(mado_text_width(right, MadoFont::UI, size));
    MadoRect right_rect = mado_cut_right(rect, right_width);
    mado_cut_right(rect, mado_px(PADDING));
    mado_draw_text(left, rect, MadoFont::UI, size, MadoAlign::LEFT, theme.text_disabled);
    mado_draw_text(right, right_rect, MadoFont::UI, size, MadoAlign::LEFT, theme.text_disabled);
}

MadoTitleBar mado_title_bar(MadoRect rect, const char* title, bool maximized)
{
    const MadoTheme& theme = mado_theme();
    MadoTitleBar bar;
    mado_fill_rect(rect, theme.title_bar);
    float size = mado_px(TITLE_SIZE);
    mado_draw_text(title, rect, MadoFont::UI, size, MadoAlign::CENTER, theme.accent);
    float title_width = mado_text_width(title, MadoFont::UI, size);

    float button = mado_px(WINDOW_BUTTON_WIDTH);
    bar.menu = rect;
    bar.menu.width = std::max(0.0f, (rect.width - title_width) * 0.5f - mado_px(PADDING));
    MadoRect close = mado_cut_right(rect, button);
    bar.maximize_button = mado_cut_right(rect, button);
    MadoRect minimize = mado_cut_right(rect, button);
    bar.close = window_button("Close##window", MADO_ICON_CLOSE, close, CLOSE_HOVER, WHITE);
    bar.maximize =
        window_button("Maximize##window", maximized ? MADO_ICON_RESTORE : MADO_ICON_MAXIMIZE,
                      bar.maximize_button, theme.window_button_hover, theme.text);
    bar.minimize = window_button("Minimize##window", MADO_ICON_MINIMIZE, minimize,
                                 theme.window_button_hover, theme.text);
    return bar;
}

void mado_draw_shippo(MadoRect rect)
{
    // Rings on the even points of a grid, gold dots in the gaps between them.
    float step = mado_px(SHIPPO_STEP);
    float line = mado_scale() * SHIPPO_LINE;
    float dot = mado_scale() * SHIPPO_DOT;
    int columns = (int)(rect.width / step) + 2;
    int rows = (int)(rect.height / step) + 2;
    mado_push_clip(rect);
    for (int j = -1; j <= rows; j++)
    {
        for (int i = -1; i <= columns; i++)
        {
            float x = rect.x + (float)i * step;
            float y = rect.y + (float)j * step;
            if ((i + j) % 2 == 0)
            {
                mado_draw_circle(x, y, step, line, SHIPPO_RING);
            }
            else
            {
                mado_fill_circle(x, y, dot, SHIPPO_GOLD);
            }
        }
    }
    mado_pop_clip();
}

// ---- Menus ----

void mado_menu_bar_begin(MadoRect rect)
{
    widgets.bar = rect;
    widgets.bar_x = rect.x;
    mado_push_id(MENU_BAR_ID);
}

float mado_menu_bar_end()
{
    mado_pop_id();
    return widgets.bar_x - widgets.bar.x;
}

bool mado_menu_begin(const char* label)
{
    const MadoTheme& theme = mado_theme();
    MadoMenu& menu = widgets.menu;
    float size = mado_px(theme.font_size);
    std::string_view text = mado_label_text(label);
    float width =
        std::ceil(mado_text_width(text, MadoFont::UI, size)) + 2.0f * mado_px(MENU_TITLE_PADDING);
    MadoRect rect = { widgets.bar_x, widgets.bar.y, width, widgets.bar.height };
    widgets.bar_x += width;

    MadoArea area = mado_area(label, rect, 0);
    widgets.titles.push_back({ area.id, rect });
    bool open = menu.id == area.id;
    bool hovered = area.hovered;
    if (menu.id != 0 && menu.in_bar)
    {
        // The open menu has the input, but moving along the bar still changes menus.
        hovered = mado_watch_rect(area.id, rect);
        if (hovered && !open)
        {
            open_menu(area.id, true, rect.x, rect.y + rect.height);
        }
        else if (hovered && !menu.opened && mado_any_press())
        {
            close_menu();
        }
    }
    else if (area.pressed)
    {
        open_menu(area.id, true, rect.x, rect.y + rect.height);
    }

    open = menu.id == area.id;
    if (open || hovered)
    {
        mado_fill_rect(rect, open ? theme.panel : theme.frame_hover);
    }
    mado_draw_text(text, rect, MadoFont::UI, size, MadoAlign::CENTER, theme.text);
    if (open)
    {
        build_menu();
    }
    return open;
}

bool mado_menu_item(const char* label, const char* shortcut, bool enabled, bool checked)
{
    const MadoTheme& theme = mado_theme();
    MadoMenu& menu = widgets.menu;
    float size = mado_px(theme.font_size);
    float check_width = mado_px(MENU_CHECK_WIDTH);
    float border = mado_px(MENU_BORDER);
    std::string_view text = mado_label_text(label);
    float shortcut_width = mado_text_width(shortcut, MadoFont::UI, size);
    menu.widest = std::max(menu.widest, check_width + mado_text_width(text, MadoFont::UI, size) +
                                            mado_px(MENU_SHORTCUT_GAP) + shortcut_width +
                                            check_width * 0.5f);

    float x = menu.width > 0.0f ? menu.x : OFF_SCREEN;
    MadoRect row = { x + border, menu.item_y, std::max(0.0f, menu.width - border * 2.0f),
                     mado_px(MENU_ITEM_HEIGHT) };
    menu.item_y += row.height;
    int index = menu.next_item;
    menu.next_item++;

    MadoArea area = mado_area(label, row, 0);
    // Only a mouse that moves selects, not an item that scrolls under it.
    bool moved = mado_mouse_x() != menu.mouse_x || mado_mouse_y() != menu.mouse_y;
    if (area.hovered && moved)
    {
        menu.mouse_x = mado_mouse_x();
        menu.mouse_y = mado_mouse_y();
        menu.selected = index;
    }
    bool selected = menu.selected == index;
    if (selected && menu.reveal && menu.width > 0.0f)
    {
        menu.reveal = false;
        float bottom = (float)mado_frame_height() - border;
        menu.scroll += std::max(0.0f, row.y + row.height - bottom);
        menu.scroll -= std::max(0.0f, menu.y + border - row.y);
        mado_request_frame();
    }
    bool used = enabled && (area.clicked || (selected && mado_take_key(MadoKey::ENTER, 0)));

    if (selected)
    {
        mado_fill_round_rect(row, mado_px(theme.rounding * 0.5f),
                             area.held ? theme.accent_soft : theme.frame_hover);
    }
    MadoRect check = mado_cut_left(row, check_width - border);
    if (checked)
    {
        mado_draw_text(MADO_ICON_CHECK, check, MadoFont::ICON, mado_px(SMALL_ICON_SIZE),
                       MadoAlign::CENTER, theme.accent);
    }
    mado_label(text, row, !enabled);
    mado_cut_right(row, mado_px(PADDING));
    mado_draw_text(shortcut, row, MadoFont::UI, size, MadoAlign::RIGHT, theme.text_disabled);

    if (used)
    {
        close_menu();
    }
    return used;
}

void mado_menu_separator()
{
    MadoMenu& menu = widgets.menu;
    float height = mado_px(MENU_SEPARATOR_HEIGHT);
    float border = mado_px(MENU_BORDER);
    float x = menu.width > 0.0f ? menu.x : OFF_SCREEN;
    mado_fill_rect({ x + border, menu.item_y + std::floor(height * 0.5f),
                     std::max(0.0f, menu.width - border * 2.0f), std::max(1.0f, mado_px(1.0f)) },
                   mado_theme().border);
    menu.item_y += height;
}

void mado_menu_end()
{
    MadoMenu& menu = widgets.menu;
    float width = std::ceil(menu.widest + mado_px(MENU_BORDER) * 2.0f);
    float height = menu.item_y + mado_px(MENU_BORDER) - menu.y + menu.scroll;
    bool known = menu.width > 0.0f;
    MadoRect rect = { known ? menu.x : OFF_SCREEN, menu.y - menu.scroll, width, height };
    float wheel = (float)mado_take_wheel("##menu", rect);
    mado_patch_rect(menu.background, rect);
    mado_patch_rect(menu.border, mado_inset(rect, 0.5f));
    mado_pop_clip();
    mado_pop_id();
    mado_pop_layer();

    if (menu.id == 0)
    {
        return; // an item was used
    }
    menu.item_count = menu.next_item;
    if (menu.width != width || menu.height != height)
    {
        menu.width = width;
        menu.height = height;
        menu.x = std::max(0.0f, std::min(menu.x, (float)mado_frame_width() - width));
        if (!menu.in_bar)
        {
            menu.y = std::max(0.0f, std::min(menu.y, (float)mado_frame_height() - height));
        }
        mado_request_frame();
    }
    float hidden = std::max(0.0f, menu.y + height - (float)mado_frame_height());
    float scroll = std::floor(std::clamp(menu.scroll + wheel, 0.0f, hidden));
    if (scroll != menu.scroll)
    {
        menu.scroll = scroll;
        mado_request_frame();
    }
}

void mado_context_menu_open(const char* label)
{
    open_menu(mado_id(label), false, mado_mouse_x(), mado_mouse_y());
}

bool mado_context_menu_begin(const char* label)
{
    if (widgets.menu.id == 0 || widgets.menu.id != mado_id(label))
    {
        return false;
    }
    build_menu();
    return true;
}

// ---- Dialogs ----

void mado_dialog_open(const char* label)
{
    close_menu();
    MadoDialog& dialog = widgets.dialog;
    dialog.id = mado_id(label);
    dialog.focus_before = mado_focused();
    dialog.focus_first = true;
    dialog.opened = true;
    mado_set_focus(0);
    mado_request_frame();
}

bool mado_dialog_begin(const char* label, float width, float height, MadoRect& body)
{
    const MadoTheme& theme = mado_theme();
    MadoDialog& dialog = widgets.dialog;
    if (dialog.id == 0 || dialog.id != mado_id(label))
    {
        return false;
    }
    dialog.seen = true;
    mado_push_layer(MadoLayer::DIALOG);
    if (mado_take_key(MadoKey::ESCAPE, 0))
    {
        mado_dialog_close();
        mado_pop_layer();
        return false;
    }
    mado_push_id((int)dialog.id);

    float frame_width = (float)mado_frame_width();
    float frame_height = (float)mado_frame_height();
    float padding = mado_px(DIALOG_PADDING);
    float title_height = mado_px(DIALOG_TITLE_HEIGHT);
    MadoRect rect;
    rect.width = std::min(frame_width, mado_px(width) + padding * 2.0f);
    rect.height = std::min(frame_height, mado_px(height) + padding + title_height);
    rect.x = std::floor((frame_width - rect.width) * 0.5f);
    rect.y = std::floor((frame_height - rect.height) * 0.5f);

    mado_fill_rect({ 0.0f, 0.0f, frame_width, frame_height }, DIM);
    float radius = mado_px(theme.rounding);
    float shadow = mado_px(3.0f);
    mado_fill_round_rect({ rect.x + shadow, rect.y + shadow, rect.width, rect.height }, radius,
                         SHADOW);
    mado_fill_round_rect(rect, radius, theme.panel);
    mado_draw_round_rect(mado_inset(rect, 0.5f), radius, 1.0f, theme.border);

    body = mado_inset(rect, padding);
    body.y = rect.y + title_height;
    body.height = std::max(0.0f, rect.height - title_height - padding);
    MadoRect title = { body.x, rect.y, body.width, title_height };
    mado_draw_text(mado_label_text(label), title, MadoFont::UI, mado_px(TITLE_SIZE),
                   MadoAlign::LEFT, theme.accent);
    return true;
}

void mado_dialog_close()
{
    MadoDialog& dialog = widgets.dialog;
    if (dialog.id != 0)
    {
        mado_set_focus(dialog.focus_before);
        dialog = MadoDialog();
        mado_request_frame();
    }
}

void mado_dialog_end()
{
    mado_pop_id();
    mado_pop_layer();
}

// ---- Private ----

// Clicked, or pressed with the keyboard.
static bool activated(const MadoArea& area)
{
    if (!area.focused)
    {
        return area.clicked;
    }
    widgets.next_button_focused = true;
    return area.clicked || mado_take_key(MadoKey::SPACE, 0) || mado_take_key(MadoKey::ENTER, 0);
}

static void draw_focus(const MadoArea& area, float radius)
{
    if (area.focused && mado_focus_visible())
    {
        mado_draw_round_rect(mado_inset(area.rect, 1.0f), radius, mado_px(FOCUS_LINE),
                             mado_theme().accent);
    }
}

static bool window_button(const char* label, const char* icon, MadoRect rect, MadoColor hover,
                          MadoColor hover_icon)
{
    MadoArea area = mado_area(label, rect, 0);
    if (area.hovered)
    {
        mado_fill_rect(rect, hover);
    }
    mado_draw_text(icon, rect, MadoFont::ICON, mado_px(WINDOW_ICON_SIZE), MadoAlign::CENTER,
                   area.hovered ? hover_icon : mado_theme().text);
    return area.clicked;
}

static MadoTabStrip& find_strip(uint32_t id)
{
    for (MadoTabStrip& strip : widgets.strips)
    {
        if (strip.id == id)
        {
            return strip;
        }
    }
    widgets.strips.push_back({ .id = id });
    return widgets.strips.back();
}

static void open_menu(uint32_t id, bool in_bar, float x, float y)
{
    widgets.menu = MadoMenu();
    widgets.menu.id = id;
    widgets.menu.in_bar = in_bar;
    widgets.menu.x = std::floor(x);
    widgets.menu.y = std::floor(y);
    widgets.menu.opened = true;
    widgets.menu.mouse_x = mado_mouse_x();
    widgets.menu.mouse_y = mado_mouse_y();
    mado_request_frame();
}

static void close_menu()
{
    if (widgets.menu.id != 0)
    {
        widgets.menu.id = 0;
        mado_request_frame();
    }
}

static void build_menu()
{
    const MadoTheme& theme = mado_theme();
    MadoMenu& menu = widgets.menu;
    menu.seen = true;
    menu.item_y = menu.y + mado_px(MENU_BORDER) - menu.scroll;
    menu.widest = 0.0f;
    menu.next_item = 0;
    mado_push_layer(MadoLayer::POPUP);
    mado_push_id((int)menu.id);
    // A tall menu scrolls below its title, not over it.
    mado_push_clip({ 0.0f, menu.y, (float)mado_frame_width(),
                     std::max(0.0f, (float)mado_frame_height() - menu.y) });
    float radius = mado_px(theme.rounding);
    menu.background = mado_round_rect_later(radius, 0.0f, theme.panel);
    menu.border = mado_round_rect_later(radius, 1.0f, theme.border);
}

static void menu_keys()
{
    MadoMenu& menu = widgets.menu;
    const std::vector<MadoMenuTitle>& titles = widgets.titles;
    if (menu.id == 0)
    {
        bool wanted = mado_alt_tapped() || mado_take_key(MadoKey::F10, 0);
        if (wanted && !titles.empty() && mado_input_layer() == MadoLayer::WINDOW)
        {
            const MadoRect& rect = titles[0].rect;
            open_menu(titles[0].id, true, rect.x, rect.y + rect.height);
            menu.selected = 0;
        }
        return;
    }
    if (menu.opened)
    {
        return;
    }

    mado_push_layer(MadoLayer::POPUP);
    int count = menu.item_count;
    if (count > 0 && mado_take_key(MadoKey::DOWN, 0))
    {
        menu.selected = (menu.selected + 1) % count;
        menu.reveal = true;
        mado_request_frame();
    }
    if (count > 0 && mado_take_key(MadoKey::UP, 0))
    {
        menu.selected = menu.selected <= 0 ? count - 1 : menu.selected - 1;
        menu.reveal = true;
        mado_request_frame();
    }
    int move = mado_take_key(MadoKey::RIGHT, 0) ? 1 : 0;
    move -= mado_take_key(MadoKey::LEFT, 0) ? 1 : 0;
    bool close = mado_take_key(MadoKey::ESCAPE, 0) || mado_alt_tapped();
    mado_pop_layer();

    MadoRect rect = { menu.x, menu.y, menu.width, menu.height };
    if (close || (mado_any_press() && !mado_contains(rect, mado_mouse_x(), mado_mouse_y())))
    {
        close_menu();
        return;
    }
    if (move == 0 || !menu.in_bar)
    {
        return;
    }
    int title_count = (int)titles.size();
    for (int i = 0; i < title_count; i++)
    {
        if (titles[(size_t)i].id == menu.id)
        {
            const MadoMenuTitle& next = titles[(size_t)((i + move + title_count) % title_count)];
            open_menu(next.id, true, next.rect.x, next.rect.y + next.rect.height);
            menu.selected = 0;
            return;
        }
    }
}

// All of it is selected at first, so typing replaces it. A click then moves the caret.
static void begin_edit(uint32_t id, const std::string& text)
{
    widgets.edit = MadoTextEdit();
    widgets.edit.id = id;
    widgets.edit.anchor = 0;
    widgets.edit.caret = (int)text.size();
    widgets.edit.moved = mado_time();
}

static bool edit_keys(MadoTextEdit& edit, std::string& text)
{
    bool changed = false;
    for (int i = 0; i < mado_event_count(); i++)
    {
        MadoEvent& event = mado_event(i);
        if (event.consumed)
        {
            continue;
        }
        bool select = (event.modifiers & MADO_SHIFT) != 0;
        bool words = (event.modifiers & MADO_CTRL) != 0;
        bool selected = edit.caret != edit.anchor;
        int start = std::min(edit.caret, edit.anchor);
        int end = std::max(edit.caret, edit.anchor);
        if (event.key == MadoKey::NONE)
        {
            std::string typed;
            mado_utf8_append(typed, event.codepoint);
            edit_replace(edit, text, typed, true);
            event.consumed = true;
            changed = true;
            continue;
        }
        if ((event.modifiers & MADO_ALT) != 0)
        {
            continue;
        }

        event.consumed = true;
        int previous =
            words ? find_word(text, edit.caret, true) : mado_utf8_previous(text, edit.caret);
        int next = edit.caret;
        if (words)
        {
            next = find_word(text, edit.caret, false);
        }
        else if (next < (int)text.size())
        {
            mado_utf8_next(text, next);
        }
        switch (event.key)
        {
            case MadoKey::LEFT:
                edit_move(edit, selected && !select && !words ? start : previous, select);
                break;

            case MadoKey::RIGHT:
                edit_move(edit, selected && !select && !words ? end : next, select);
                break;

            case MadoKey::HOME:
                edit_move(edit, 0, select);
                break;

            case MadoKey::END:
                edit_move(edit, (int)text.size(), select);
                break;

            case MadoKey::BACKSPACE:
            case MadoKey::DELETE_KEY:
                if (!selected)
                {
                    edit.anchor = event.key == MadoKey::BACKSPACE ? previous : next;
                }
                if (edit.caret != edit.anchor)
                {
                    edit_replace(edit, text, "", false);
                    changed = true;
                }
                break;

            case MadoKey::SPACE:
                break; // typed as a character; taken so that it presses nothing

            default: // every other key is for someone else
                event.consumed = words && edit_shortcut(edit, text, event.key, changed);
                break;
        }
    }
    return changed;
}

// Ctrl with a letter. Returns false if it isn't a shortcut; sets changed if the text changed.
static bool edit_shortcut(MadoTextEdit& edit, std::string& text, MadoKey key, bool& changed)
{
    char letter =
        key >= MadoKey::A && key <= MadoKey::Z ? (char)('A' + ((int)key - (int)MadoKey::A)) : 0;
    int start = std::min(edit.caret, edit.anchor);
    int len = std::abs(edit.caret - edit.anchor);
    std::string pasted;
    switch (letter)
    {
        case 'A':
            edit.anchor = 0;
            edit.caret = (int)text.size();
            return true;

        case 'C':
        case 'X':
            if (len > 0)
            {
                mado_clipboard_write(text.substr((size_t)start, (size_t)len));
            }
            if (len > 0 && letter == 'X')
            {
                edit_replace(edit, text, "", false);
                changed = true;
            }
            return true;

        case 'V':
            if (mado_clipboard_read(pasted))
            {
                edit_replace(edit, text, one_line(pasted), false);
                changed = true;
            }
            return true;

        case 'Z':
            changed = edit_step(edit.undo, edit.redo, edit, text) || changed;
            return true;

        case 'Y':
            changed = edit_step(edit.redo, edit.undo, edit, text) || changed;
            return true;
    }
    return false;
}

// Selects the word around offset; nothing if there isn't one.
static void edit_select_word(MadoTextEdit& edit, const std::string& text, int offset)
{
    int start = offset;
    while (start > 0)
    {
        int i = mado_utf8_previous(text, start);
        int previous = i;
        if (!is_word(mado_utf8_next(text, i)))
        {
            break;
        }
        start = previous;
    }
    int end = offset;
    while (end < (int)text.size())
    {
        int next = end;
        if (!is_word(mado_utf8_next(text, next)))
        {
            break;
        }
        end = next;
    }
    edit_move(edit, end, false);
    edit.anchor = start;
    edit.word_drag = true;
}

static void edit_move(MadoTextEdit& edit, int offset, bool select)
{
    edit.caret = offset;
    if (!select)
    {
        edit.anchor = offset;
    }
    edit.moved = mado_time();
    edit.typing = false;
}

// Replaces the selection, or inserts at the caret.
static void edit_replace(MadoTextEdit& edit, std::string& text, const std::string& with,
                         bool typing)
{
    if (!typing || !edit.typing || edit.caret != edit.anchor)
    {
        edit.undo.push_back({ text, edit.caret, edit.anchor });
        if (edit.undo.size() > MOST_UNDO_STEPS)
        {
            edit.undo.erase(edit.undo.begin());
        }
    }
    edit.redo.clear();
    int start = std::min(edit.caret, edit.anchor);
    int len = std::abs(edit.caret - edit.anchor);
    text.replace((size_t)start, (size_t)len, with);
    edit_move(edit, start + (int)with.size(), false);
    edit.typing = typing;
}

static bool edit_step(std::vector<MadoTextStep>& from, std::vector<MadoTextStep>& to,
                      MadoTextEdit& edit, std::string& text)
{
    if (from.empty())
    {
        return false;
    }
    to.push_back({ text, edit.caret, edit.anchor });
    MadoTextStep step = from.back();
    from.pop_back();
    text = step.text;
    edit.caret = step.caret;
    edit.anchor = step.anchor;
    edit.moved = mado_time();
    edit.typing = false;
    return true;
}

// The nearest word edge before or after offset, past any spaces and punctuation between.
static int find_word(const std::string& text, int offset, bool backward)
{
    int len = (int)text.size();
    int i = offset;
    bool in_word = false;
    while (backward ? i > 0 : i < len)
    {
        int next = backward ? mado_utf8_previous(text, i) : i;
        int after = next;
        bool word = is_word(mado_utf8_next(text, after));
        if (in_word && !word)
        {
            break;
        }
        in_word = word;
        i = backward ? next : after;
    }
    return i;
}

static bool is_word(uint32_t codepoint)
{
    return codepoint == '_' || (codepoint >= '0' && codepoint <= '9') ||
           (codepoint >= 'a' && codepoint <= 'z') || (codepoint >= 'A' && codepoint <= 'Z') ||
           codepoint >= 0x80;
}

// Pasted text on one line: line breaks and tabs become spaces.
static std::string one_line(const std::string& text)
{
    std::string line;
    for (char c : text)
    {
        if (c == '\r')
        {
            continue;
        }
        line.push_back((uint8_t)c < 0x20 ? ' ' : c);
    }
    return line;
}
