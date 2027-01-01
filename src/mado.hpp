#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Mado: drawing and immediate mode UI for native desktop tools. This is the only header an app
// includes. The app owns its window and message loop; it passes input to Mado, then builds a
// frame between mado_begin_frame and mado_end_frame.
//
// Positions and sizes are in physical pixels unless a comment says "at 100% scale". Text is
// UTF-8. Text offsets are in bytes. Times are in seconds on any clock that only goes forward.

// ---- Types ----

struct MadoRect
{
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

struct MadoPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

struct MadoColor
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;
};

enum class MadoAlign
{
    LEFT,
    CENTER,
    RIGHT,
};

enum class MadoFont
{
    UI,
    MONO,
    ICON, // Windows' icon font; text is one of the MADO_ICON_ strings
};

// A stretch of a line in one colour, for mado_draw_mono. Offsets are in bytes.
struct MadoRun
{
    int start = 0;
    int len = 0;
    MadoColor color;
};

enum class MadoCursor
{
    ARROW,
    TEXT,
    HAND,
    SIZE_WE,
    SIZE_NS,
};

enum class MadoMouse
{
    LEFT,
    RIGHT,
    MIDDLE,
};

// A to Z, DIGIT_0 to DIGIT_9 and F1 to F12 are each in order, so they can be computed.
enum class MadoKey
{
    NONE,
    ENTER,
    ESCAPE,
    BACKSPACE,
    DELETE_KEY,
    TAB,
    SPACE,
    LEFT,
    RIGHT,
    UP,
    DOWN,
    HOME,
    END,
    PAGE_UP,
    PAGE_DOWN,
    ALT,
    A,
    Z = A + 25,
    DIGIT_0,
    DIGIT_9 = DIGIT_0 + 9,
    F1,
    F2 = F1 + 1,
    F10 = F1 + 9,
    F12 = F1 + 11,
};

constexpr int MADO_CTRL = 1;
constexpr int MADO_SHIFT = 2;
constexpr int MADO_ALT = 4;

// A key press or a typed character, in the order they happened.
struct MadoEvent
{
    MadoKey key = MadoKey::NONE; // NONE: a typed character, in codepoint
    int modifiers = 0;           // MADO_CTRL, MADO_SHIFT and MADO_ALT added together
    uint32_t codepoint = 0;
    bool consumed = false; // a widget has already acted on it
};

// Colours and sizes of every widget. Sizes are at 100% scale.
struct MadoTheme
{
    const char* key = ""; // the name to save in settings
    const char* ui_font = "Segoe UI";
    MadoColor window;
    MadoColor panel;
    MadoColor title_bar;
    MadoColor frame;
    MadoColor frame_hover;
    MadoColor border;
    MadoColor text;
    MadoColor text_disabled;
    MadoColor accent;
    MadoColor accent_soft;
    MadoColor viewer;
    MadoColor tab;
    MadoColor tab_selected;
    MadoColor window_button_hover;
    bool light = false;
    float rounding = 8.0f;
    float font_size = 15.0f;
    float mono_size = 14.0f;
};

// Icons for MadoFont::ICON, from Segoe Fluent Icons (Windows 11) and Segoe MDL2 Assets (10).
#define MADO_ICON_MINIMIZE "\xEE\xA4\xA1"
#define MADO_ICON_MAXIMIZE "\xEE\xA4\xA2"
#define MADO_ICON_RESTORE "\xEE\xA4\xA3"
#define MADO_ICON_CLOSE "\xEE\xA2\xBB"
#define MADO_ICON_CHECK "\xEE\x9C\xBE"
#define MADO_ICON_SEARCH "\xEE\x9C\xA1"
#define MADO_ICON_SETTINGS "\xEE\x9C\x93"
#define MADO_ICON_SAVE "\xEE\x9D\x8E"
#define MADO_ICON_FOLDER "\xEE\xA2\xB7"
#define MADO_ICON_ADD "\xEE\x9C\x90"
#define MADO_ICON_DELETE "\xEE\x9D\x8D"
#define MADO_ICON_PLAY "\xEE\x9D\xA8"

// ---- Starting up ----

// Starts Mado for a window (an HWND on Windows). Returns false on failure; see mado_error.
bool mado_init(void* window);

// Releases everything. Call it before the window is destroyed.
void mado_shutdown();

// What went wrong in the last call that failed.
const char* mado_error();

// The functions text boxes use for the clipboard. Without them, copy and paste do nothing.
// read returns false if the clipboard holds no text.
void mado_set_clipboard(bool (*read)(std::string& text), void (*write)(const std::string& text));

// ---- Input, from window_proc ----
//
// Input is kept in order and handed to frames so that none of it is lost or mixed up, even if a
// lot arrives before the next frame: a press is always seen where the mouse was at the time.

void mado_mouse_move(float x, float y);
void mado_mouse_leave();

// clicks: 2 for the second press of a double-click, otherwise 1.
void mado_mouse_down(MadoMouse button, int clicks);
void mado_mouse_up(MadoMouse button);

// Wheel notches: y positive away from the user, x positive to the right.
void mado_mouse_wheel(float x, float y);

void mado_key_down(MadoKey key, int modifiers);
void mado_key_up(MadoKey key, int modifiers);

// A typed character. Control characters are ignored; they arrive as keys.
void mado_char(uint32_t codepoint);

// The window lost the keyboard or the mouse capture: lets go of anything held.
void mado_focus_lost();

// ---- Frames ----

// Asks for another frame, for changes Mado can't know about.
void mado_request_frame();

// How long the message loop may sleep, in milliseconds: 0 when a frame is due now, -1 for
// until the next input.
int mado_wait_ms(double now);

// The window lost its picture, or needs it again: the next frame draws all of it. Otherwise
// only the parts that changed are drawn. Call it for WM_PAINT.
void mado_invalidate();

void mado_begin_frame(int width, int height, float scale, double now);

// Draws the frame to the window. Returns false if drawing failed; see mado_error.
bool mado_end_frame();

// Saves the last finished frame as a PNG, drawn again off screen. Returns false on failure.
bool mado_save_png(const char* path);

// What the last frame took, for finding out why one is slow.
struct MadoStats
{
    int commands = 0;   // shapes and texts in view
    int areas = 0;      // widgets in view
    float drawn = 0.0f; // the share of the window that changed, 0 to 1
};

MadoStats mado_stats();

// The mouse pointer the last frame wants.
MadoCursor mado_cursor();

// Where typed text goes, for placing an input method's window. False if nothing takes text.
bool mado_caret(MadoRect& rect);

// True while a menu or dialog is open, when the title bar should not drag the window.
bool mado_popup_open();

// ---- Layout helpers ----

// A size at 100% scale in physical pixels, rounded to a whole pixel.
float mado_px(float size);

// The scale given to mado_begin_frame.
float mado_scale();

// Cut a strip off one side of rect and return it; rect keeps the rest.
MadoRect mado_cut_left(MadoRect& rect, float width);
MadoRect mado_cut_right(MadoRect& rect, float width);
MadoRect mado_cut_top(MadoRect& rect, float height);
MadoRect mado_cut_bottom(MadoRect& rect, float height);

// rect made smaller by amount on every side.
MadoRect mado_inset(MadoRect rect, float amount);

bool mado_contains(MadoRect rect, float x, float y);

// The part both rectangles cover; zero size if they don't touch.
MadoRect mado_intersect(MadoRect a, MadoRect b);

// ---- Drawing ----

void mado_fill_rect(MadoRect rect, MadoColor color);
void mado_fill_round_rect(MadoRect rect, float radius, MadoColor color);
void mado_draw_round_rect(MadoRect rect, float radius, float line_width, MadoColor color);
void mado_fill_circle(float x, float y, float radius, MadoColor color);
void mado_draw_circle(float x, float y, float radius, float line_width, MadoColor color);
void mado_draw_line(float x1, float y1, float x2, float y2, float line_width, MadoColor color);

// One line of text, vertically centred in rect and cut off at its edges.
void mado_draw_text(std::string_view text, MadoRect rect, MadoFont font, float size,
                    MadoAlign align, MadoColor color);

// One line of fixed-width text with its top-left cell at (x, y), on a grid of mado_mono_cell sized
// cells. Runs must be in order; text between them uses color.
void mado_draw_mono(std::string_view text, float x, float y, float size, const MadoRun* runs,
                    int run_count, MadoColor color);

// Limits drawing and the mouse to rect, inside any clip already set.
void mado_push_clip(MadoRect rect);
void mado_pop_clip();

// ---- Text ----

float mado_text_width(std::string_view text, MadoFont font, float size);

// The x of the gap before the byte at offset, from the start of the text.
float mado_text_x(std::string_view text, MadoFont font, float size, int offset);

// The byte offset of the gap nearest x.
int mado_text_hit(std::string_view text, MadoFont font, float size, float x);

// Size of one cell of that grid, in whole pixels.
void mado_mono_cell(float size, float& width, float& height);

// The column at a byte offset, and the byte offset nearest a column. Tabs go to the next
// multiple of MADO_TAB_COLUMNS; wide East Asian characters take two columns.
constexpr int MADO_TAB_COLUMNS = 4;
int mado_mono_column(std::string_view text, int offset);
int mado_mono_offset(std::string_view text, float column);

// Decodes the character at offset and moves offset past it. Bad bytes give U+FFFD.
uint32_t mado_utf8_next(std::string_view text, int& offset);

// The offset of the character before offset.
int mado_utf8_previous(std::string_view text, int offset);

void mado_utf8_append(std::string& text, uint32_t codepoint);

// ---- Interaction, for the app's own widgets ----

// Everything between push and pop gets its ids from this one too, so repeated labels in lists
// don't clash. In any label, text after "##" counts for the id but isn't shown.
void mado_push_id(int id);
void mado_pop_id();

constexpr int MADO_FOCUS_TAB = 1;   // Tab moves the keyboard focus here
constexpr int MADO_FOCUS_CLICK = 2; // clicking moves the keyboard focus here

struct MadoArea
{
    uint32_t id = 0;
    MadoRect rect;
    bool hovered = false;
    bool pressed = false; // the left button went down on it in this frame
    int clicks = 0;       // with pressed: 2 for a double-click
    bool held = false;    // pressed earlier and still down, even if the mouse has left
    bool clicked = false; // pressed and released on it
    bool right_clicked = false;
    bool middle_clicked = false;
    double held_time = 0.0; // how long it has been held, for press-and-hold; see mado_time
    bool focused = false;
};

// Makes rect react to the mouse and keyboard focus. Every widget is built on this. Where areas
// overlap only the one made last, which is drawn on top, has the mouse. It is decided by where
// areas were in the last frame, because that is what the user was looking at.
MadoArea mado_area(const char* label, MadoRect rect, int focus_flags);

// Gives the keyboard to an area, by the id from MadoArea. 0 takes it away.
void mado_set_focus(uint32_t id);

// Keeps Tab for the focused area in this frame, for text that can hold tabs.
void mado_keep_tab();

// Uses up a key press. Returns false if it wasn't pressed, or a menu or dialog has the keyboard.
bool mado_take_key(MadoKey key, int modifiers);

// This frame's key presses and characters, for the app's own text. None while a menu or dialog has
// the keyboard. Mark the ones acted on as consumed.
int mado_event_count();
MadoEvent& mado_event(int index);

float mado_mouse_x();
float mado_mouse_y();
bool mado_shift_held();
void mado_set_cursor(MadoCursor cursor);
void mado_set_caret(MadoRect rect);

// The time given to mado_begin_frame, and asking for a frame at a later time.
double mado_time();
void mado_request_frame_at(double time);

// ---- Scrolling ----

// Where a scrolling area is. The app keeps one for each.
struct MadoScroll
{
    double x = 0.0; // doubles, because a long list is taller than a float can count
    double y = 0.0;
    double target_x = 0.0; // x and y glide here
    double target_y = 0.0;
};

// Starts a scrolling area in rect with scrollbars as needed. view is the part content shows in
// (rect without the scrollbars); draw content at view.x - scroll.x, view.y - scroll.y. Drawing
// is clipped to view until mado_scroll_end. With one inside another, the wheel moves the inner.
void mado_scroll_begin(const char* label, MadoRect rect, double content_width,
                       double content_height, MadoScroll& scroll, MadoRect& view);
void mado_scroll_end();

// For lists of any length: the rows that are in view, first up to but not including last, and
// where a row goes. Only make widgets for those.
void mado_rows_in_view(MadoRect view, const MadoScroll& scroll, float row_height, int count,
                       int& first, int& last);
MadoRect mado_row_rect(MadoRect view, const MadoScroll& scroll, float row_height, int row);

// ---- Widgets ----
//
// Widgets return true in the frame they are used. A label is also the widget's id: see
// mado_push_id for how to keep ids apart.

// One line of text in the theme's font. dim is for secondary text.
void mado_label(std::string_view text, MadoRect rect, bool dim);

enum class MadoButton
{
    NORMAL,
    PRIMARY, // the main choice; Enter presses it in a dialog
};

bool mado_button(const char* label, MadoRect rect, MadoButton kind);

// A flat button showing one of the MADO_ICON_ strings in color, filled with it while on. The
// label is its tooltip.
bool mado_icon_button(const char* label, const char* icon, MadoRect rect, MadoColor color,
                      bool on);

bool mado_checkbox(const char* label, MadoRect rect, bool& value);

// One row of a list. See clicks for double-clicks and right_clicked for context menus.
MadoArea mado_list_row(const char* label, MadoRect rect, bool selected);

// One line of editable text. Returns true when the text changed. hint shows while it's empty.
bool mado_text_box(const char* label, MadoRect rect, std::string& text, const char* hint);

// Shows text by the widget made just before, once the mouse has rested on it.
void mado_tooltip(const char* text);

// A row of tabs; current is the open one. Returns true when it changed. If they don't all fit,
// the wheel scrolls them and the open one is kept in view.
bool mado_tabs(const char* label, MadoRect rect, const std::vector<std::string>& names,
               int& current);

enum class MadoSplit
{
    LEFT_RIGHT,
    TOP_BOTTOM,
};

// Divides rect in two with a bar between to drag. size is the first part's, at 100% scale; the
// app keeps it. Neither part gets smaller than smallest, also at 100%.
void mado_split(const char* label, MadoRect rect, MadoSplit split, float smallest, float& size,
                MadoRect& first, MadoRect& second);

void mado_status_bar(MadoRect rect, std::string_view left, std::string_view right);

// The title row of a window without Windows' own. Draw menus into menu afterwards.
struct MadoTitleBar
{
    bool minimize = false; // the buttons, in the frame they are clicked
    bool maximize = false;
    bool close = false;
    MadoRect menu;            // room for a menu bar, left of the title
    MadoRect maximize_button; // for WM_NCHITTEST: HTMAXBUTTON shows the snap layouts
};

MadoTitleBar mado_title_bar(MadoRect rect, const char* title, bool maximized);

// Menus. Items only run when mado_menu_begin returned true:
//
//     mado_menu_bar_begin(rect);
//     if (mado_menu_begin("File"))
//     {
//         if (mado_menu_item("Save", "Ctrl+S", true, false))
//         {
//             save_file();
//         }
//         mado_menu_end();
//     }
//     float used = mado_menu_bar_end();
//
// The shortcut is only shown; act on it with mado_take_key.
void mado_menu_bar_begin(MadoRect rect);
float mado_menu_bar_end(); // the width the titles took
bool mado_menu_begin(const char* label);
// A menu taller than the window scrolls with the wheel.
bool mado_menu_item(const char* label, const char* shortcut, bool enabled, bool checked);
void mado_menu_separator();
void mado_menu_end();

// A menu at the mouse, opened by mado_context_menu_open. Ends with mado_menu_end. Call both
// outside any mado_push_id, or inside the same one.
void mado_context_menu_open(const char* label);
bool mado_context_menu_begin(const char* label);

// A dialog over everything else, opened by mado_dialog_open. Escape closes it. Width and height
// are of body, at 100% scale. Only call mado_dialog_end when mado_dialog_begin returned true.
void mado_dialog_open(const char* label);
bool mado_dialog_begin(const char* label, float width, float height, MadoRect& body);
void mado_dialog_close();
void mado_dialog_end();

// Matsuri's background pattern, for behind an app's content.
void mado_draw_shippo(MadoRect rect);

// ---- Theme ----

constexpr int MADO_THEME_COUNT = 4;

// The built-in themes; 0 is Matsuri, the default.
const MadoTheme& mado_builtin_theme(int index);

void mado_set_theme(const MadoTheme& theme);
const MadoTheme& mado_theme();
