#include "demo/log.hpp"
#include "mado.hpp"
#include "tests/mado_test.hpp"

#include <crtdbg.h>

#include <cstdlib>
#include <string>

// Tests of everything that doesn't need a window: input, focus, menus, dialogs, text editing
// and scrolling. The page below has one of each.

constexpr float FAR_AWAY = 500.0f;

struct Page
{
    std::string text = "one two";
    std::string other;
    std::string dialog_text;
    int presses = 0;
    int opened = 0;
    int accepted = 0;
    int context = 0;
    bool checked = false;
    MadoScroll scroll;
    float split = 100.0f;
    int tab = 0;
    bool open_dialog = false;
};

static int failures = 0;
static double test_time = 0.0;
static std::string clipboard;

static void start(Page& page);
static void frame(Page& page);
static void settle(Page& page);
static void click(Page& page, float x, float y);
static void key(Page& page, MadoKey key, int modifiers);
static void type(Page& page, const char* text);
static bool read_clipboard(std::string& text);
static void write_clipboard(const std::string& text);
static MadoKey letter(char c);

static void test_utf8();
static void test_columns();
static void test_clicks();
static void test_focus();
static void test_menu();
static void test_dialog();
static void test_text_box();
static void test_scroll();
static void test_split();
static void test_idle();

int main()
{
    // A failed assert ends the tests instead of waiting for a click in a message box.
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    test_utf8();
    test_columns();
    test_clicks();
    test_focus();
    test_menu();
    test_dialog();
    test_text_box();
    test_scroll();
    test_split();
    test_idle();
    test_interaction();
    log_output(failures == 0 ? "all tests passed" : "%d checks failed", failures);
    return failures == 0 ? 0 : 1;
}

static void test_utf8()
{
    std::string text;
    mado_utf8_append(text, 'a');
    mado_utf8_append(text, 0xE9);
    mado_utf8_append(text, 0x7A93);
    mado_utf8_append(text, 0x1F600);
    check(text.size() == 10, "utf8: sizes");
    int i = 0;
    check(mado_utf8_next(text, i) == 'a' && mado_utf8_next(text, i) == 0xE9 &&
              mado_utf8_next(text, i) == 0x7A93 && mado_utf8_next(text, i) == 0x1F600,
          "utf8: round trip");
    check(mado_utf8_previous(text, 10) == 6 && mado_utf8_previous(text, 6) == 3 &&
              mado_utf8_previous(text, 3) == 1 && mado_utf8_previous(text, 0) == 0,
          "utf8: backwards");
    i = 0;
    check(mado_utf8_next("\xE7\xAA", i) == 0xFFFD && i == 1, "utf8: cut off");
    i = 0;
    check(mado_utf8_next("\xC0\x80", i) == 0xFFFD, "utf8: overlong");
}

static void test_columns()
{
    check(mado_mono_column("\ta", 1) == 4 && mado_mono_column("ab\ta", 3) == 4, "columns: tabs");
    check(mado_mono_column("\xE7\xAA\x93x", 3) == 2, "columns: wide characters");
    check(mado_mono_offset("\tab", 1.0f) == 0 && mado_mono_offset("\tab", 3.0f) == 1 &&
              mado_mono_offset("ab", 99.0f) == 2,
          "columns: nearest offset");
}

static void test_clicks()
{
    Page page;
    start(page);
    click(page, 50.0f, 15.0f);
    check(page.presses == 1, "click: pressed once");

    mado_mouse_move(50.0f, 15.0f);
    mado_mouse_down(MadoMouse::LEFT, 1);
    settle(page);
    mado_mouse_move(FAR_AWAY, FAR_AWAY);
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
    check(page.presses == 1, "click: let go elsewhere");

    mado_mouse_move(50.0f, 15.0f);
    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_focus_lost();
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
    check(page.presses == 1, "click: focus lost while down");

    mado_mouse_move(50.0f, 15.0f);
    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_mouse_up(MadoMouse::LEFT);
    mado_mouse_leave();
    settle(page);
    check(page.presses == 2, "click: a tap that leaves before the next frame");

    click(page, 50.0f, 75.0f);
    check(page.checked, "click: checkbox on");
    click(page, 50.0f, 75.0f);
    check(!page.checked, "click: checkbox off");

    click(page, 290.0f, 15.0f);
    check(page.tab == 1, "click: second tab");
}

static void test_focus()
{
    Page page;
    start(page);
    key(page, MadoKey::TAB, 0);
    key(page, MadoKey::SPACE, 0);
    check(page.presses == 1, "focus: tab then space presses the button");
    key(page, MadoKey::ENTER, 0);
    check(page.presses == 2, "focus: enter presses it too");
    key(page, MadoKey::TAB, 0);
    type(page, "x");
    check(page.text == "x", "focus: tabbing into a field selects all of it");
    key(page, MadoKey::TAB, MADO_SHIFT);
    key(page, MadoKey::SPACE, 0);
    check(page.presses == 3, "focus: shift+tab goes back");
}

static void test_menu()
{
    Page page;
    start(page);
    click(page, 10.0f, 210.0f);
    check(mado_popup_open(), "menu: opens");
    click(page, 50.0f, 15.0f);
    check(!mado_popup_open() && page.presses == 0, "menu: a click outside only closes it");

    click(page, 10.0f, 210.0f);
    click(page, 50.0f, 240.0f);
    check(page.opened == 1 && !mado_popup_open(), "menu: clicking an item");
    click(page, 50.0f, 15.0f);
    check(page.presses == 1, "menu: the window works again after");

    mado_key_down(MadoKey::ALT, MADO_ALT);
    mado_key_up(MadoKey::ALT, 0);
    settle(page);
    check(mado_popup_open(), "menu: alt opens it");
    key(page, MadoKey::ENTER, 0);
    check(page.opened == 2, "menu: enter uses the first item");

    key(page, MadoKey::F10, 0);
    key(page, MadoKey::RIGHT, 0);
    key(page, MadoKey::DOWN, 0);
    key(page, MadoKey::ENTER, 0);
    check(page.opened == 102, "menu: right, down, enter in the second menu");
    key(page, MadoKey::F10, 0);
    key(page, MadoKey::ESCAPE, 0);
    check(!mado_popup_open(), "menu: escape closes it");

    mado_mouse_move(FAR_AWAY, 450.0f);
    mado_mouse_down(MadoMouse::RIGHT, 1);
    mado_mouse_up(MadoMouse::RIGHT);
    settle(page);
    check(mado_popup_open(), "menu: right click opens the context menu");
    click(page, FAR_AWAY + 20.0f, 470.0f);
    check(page.context == 1 && !mado_popup_open(), "menu: context item");
}

static void test_dialog()
{
    Page page;
    start(page);
    click(page, 100.0f, 45.0f); // the text box gets the keyboard
    page.open_dialog = true;
    mado_request_frame();
    settle(page);
    check(mado_popup_open(), "dialog: opens");
    click(page, 50.0f, 15.0f);
    check(page.presses == 0 && mado_popup_open(), "dialog: blocks the window");
    type(page, "abc");
    check(page.dialog_text == "abc" && page.text == "one two",
          "dialog: its field has the keyboard");
    key(page, MadoKey::ENTER, 0);
    check(page.accepted == 1 && !mado_popup_open(), "dialog: enter accepts");
    key(page, MadoKey::END, 0);
    type(page, "!");
    check(page.text == "one two!", "dialog: the keyboard goes back");

    page.open_dialog = true;
    mado_request_frame();
    settle(page);
    key(page, MadoKey::ESCAPE, 0);
    check(page.accepted == 1 && !mado_popup_open(), "dialog: escape cancels");

    page.open_dialog = true;
    mado_request_frame();
    settle(page);
    key(page, MadoKey::TAB, 0); // from the field to Cancel
    key(page, MadoKey::ENTER, 0);
    check(page.accepted == 1 && !mado_popup_open(), "dialog: enter on Cancel cancels");
}

static void test_text_box()
{
    Page page;
    start(page);
    click(page, 148.0f, 45.0f);
    type(page, "X");
    check(page.text == "one Xtwo", "text: click puts the caret");
    key(page, MadoKey::BACKSPACE, 0);
    key(page, MadoKey::HOME, 0);
    key(page, MadoKey::DELETE_KEY, MADO_CTRL);
    check(page.text == " two", "text: ctrl+delete takes a word");
    key(page, letter('Z'), MADO_CTRL);
    check(page.text == "one two", "text: undo");
    key(page, letter('Y'), MADO_CTRL);
    check(page.text == " two", "text: redo");
    key(page, letter('Z'), MADO_CTRL);

    key(page, MadoKey::END, 0);
    type(page, "abc");
    key(page, letter('Z'), MADO_CTRL);
    check(page.text == "one two", "text: typing is undone together");

    key(page, MadoKey::HOME, 0);
    key(page, MadoKey::RIGHT, MADO_CTRL | MADO_SHIFT);
    key(page, letter('X'), MADO_CTRL);
    check(clipboard == "one" && page.text == " two", "text: cut");
    clipboard = "a\r\nb";
    key(page, letter('V'), MADO_CTRL);
    check(page.text == "a b two", "text: paste on one line");
    key(page, letter('A'), MADO_CTRL);
    type(page, "\xE7\xAA\x93\xE7\xAA\x93");
    key(page, MadoKey::BACKSPACE, 0);
    check(page.text == "\xE7\xAA\x93", "text: whole characters");

    page.text = "one two";
    mado_mouse_move(158.0f, 45.0f);
    mado_mouse_down(MadoMouse::LEFT, 2);
    settle(page);
    settle(page);
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
    type(page, "2");
    check(page.text == "one 2", "text: double click selects a word");

    page.text = "one two";
    mado_mouse_move(108.0f, 45.0f);
    mado_mouse_down(MadoMouse::LEFT, 1);
    settle(page);
    mado_mouse_move(138.0f, 45.0f);
    settle(page);
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
    type(page, "1");
    check(page.text == "1 two", "text: dragging selects");
}

static void test_scroll()
{
    Page page;
    start(page);
    mado_mouse_move(50.0f, 350.0f);
    mado_mouse_wheel(0.0f, -1.0f);
    settle(page);
    check(page.scroll.y == 90.0f && page.scroll.y == page.scroll.target_y, "scroll: one notch");
    mado_mouse_wheel(0.0f, -100.0f);
    settle(page);
    check(page.scroll.y == 900.0f, "scroll: stops at the end");
    mado_mouse_wheel(0.0f, 100.0f);
    settle(page);
    check(page.scroll.y == 0.0f, "scroll: and at the start");
    mado_mouse_move(FAR_AWAY, FAR_AWAY);
    mado_mouse_wheel(0.0f, -1.0f);
    settle(page);
    check(page.scroll.y == 0.0f, "scroll: only under the mouse");

    mado_mouse_move(194.0f, 305.0f);
    mado_mouse_down(MadoMouse::LEFT, 1);
    settle(page);
    mado_mouse_move(194.0f, FAR_AWAY);
    settle(page);
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
    check(page.scroll.y == 900.0f, "scroll: dragging the thumb");
}

static void test_split()
{
    Page page;
    start(page);
    mado_mouse_move(703.0f, 50.0f);
    mado_mouse_down(MadoMouse::LEFT, 1);
    settle(page);
    mado_mouse_move(743.0f, 50.0f);
    settle(page);
    check(page.split == 140.0f, "split: follows the mouse");
    mado_mouse_move(0.0f, 50.0f);
    settle(page);
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
    check(page.split == 20.0f, "split: stops at the smallest size");
}

static void test_idle()
{
    Page page;
    start(page);
    check(mado_wait_ms(test_time) == -1, "idle: sleeps until input");
    mado_mouse_move(FAR_AWAY, FAR_AWAY);
    settle(page);
    mado_mouse_move(FAR_AWAY + 1.0f, FAR_AWAY);
    check(mado_wait_ms(test_time) == -1, "idle: moving over nothing needs no frame");
    mado_mouse_move(50.0f, 15.0f);
    check(mado_wait_ms(test_time) == 0, "idle: moving onto a button does");
    settle(page);
    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_mouse_up(MadoMouse::LEFT);
    frame(page);
    check(mado_wait_ms(test_time) == 0, "idle: a click is drawn again with its result");
    settle(page);
    check(mado_wait_ms(test_time) == -1, "idle: and then it sleeps");
    click(page, 100.0f, 45.0f);
    int wait = mado_wait_ms(test_time);
    check(wait > 400 && wait <= 531, "idle: the caret blinks");
}

// ---- Helpers ----

void check(bool ok, const char* what)
{
    if (!ok)
    {
        log_error("failed: %s", what);
        failures++;
    }
}

static void start(Page& page)
{
    mado_init(nullptr);
    mado_set_clipboard(read_clipboard, write_clipboard);
    settle(page);
}

static void frame(Page& page)
{
    test_time += 0.01;
    mado_begin_frame(1000, 600, 1.0f, test_time);
    if (mado_button("Press", { 0.0f, 0.0f, 100.0f, 30.0f }, MadoButton::NORMAL))
    {
        page.presses++;
    }
    mado_text_box("text", { 100.0f, 30.0f, 200.0f, 30.0f }, page.text, "");
    mado_checkbox("Check", { 0.0f, 60.0f, 100.0f, 30.0f }, page.checked);
    mado_tabs("tabs", { 200.0f, 0.0f, 300.0f, 30.0f }, { "one", "two" }, page.tab);

    MadoRect view;
    mado_scroll_begin("list", { 0.0f, 300.0f, 200.0f, 100.0f }, 0.0f, 1000.0f, page.scroll, view);
    mado_scroll_end();
    MadoRect first;
    MadoRect second;
    mado_split("split", { 600.0f, 0.0f, 300.0f, 100.0f }, MadoSplit::LEFT_RIGHT, 20.0f, page.split,
               first, second);

    mado_menu_bar_begin({ 0.0f, 200.0f, 400.0f, 30.0f });
    if (mado_menu_begin("File"))
    {
        page.opened += mado_menu_item("Open", "", true, false) ? 1 : 0;
        mado_menu_item("Off", "", false, false);
        mado_menu_end();
    }
    if (mado_menu_begin("Edit"))
    {
        page.opened += mado_menu_item("Cut", "", true, false) ? 10 : 0;
        page.opened += mado_menu_item("Copy", "", true, false) ? 100 : 0;
        mado_menu_end();
    }
    mado_menu_bar_end();

    if (mado_area("canvas", { 400.0f, 400.0f, 400.0f, 200.0f }, 0).right_clicked)
    {
        mado_context_menu_open("context");
    }
    if (mado_context_menu_begin("context"))
    {
        page.context += mado_menu_item("Paste", "", true, false) ? 1 : 0;
        mado_menu_end();
    }

    if (page.open_dialog)
    {
        page.open_dialog = false;
        mado_dialog_open("Dialog");
    }
    MadoRect body;
    if (mado_dialog_begin("Dialog", 300.0f, 100.0f, body))
    {
        mado_text_box("field", mado_cut_top(body, 30.0f), page.dialog_text, "");
        if (mado_button("Cancel", mado_cut_left(body, 100.0f), MadoButton::NORMAL))
        {
            mado_dialog_close();
        }
        if (mado_button("OK", mado_cut_left(body, 100.0f), MadoButton::PRIMARY))
        {
            page.accepted++;
            mado_dialog_close();
        }
        mado_dialog_end();
    }
    mado_end_frame();
}

static void settle(Page& page)
{
    constexpr int MOST_FRAMES = 1000;
    for (int i = 0; i < MOST_FRAMES; i++)
    {
        if (mado_wait_ms(test_time) != 0)
        {
            return;
        }
        frame(page);
    }
    check(false, "settle: it never stops asking for frames");
}

static void click(Page& page, float x, float y)
{
    mado_mouse_move(x, y);
    settle(page);
    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_mouse_up(MadoMouse::LEFT);
    settle(page);
}

static void key(Page& page, MadoKey key, int modifiers)
{
    mado_key_down(key, modifiers);
    mado_key_up(key, 0);
    settle(page);
}

static void type(Page& page, const char* text)
{
    std::string_view all = text;
    int i = 0;
    while (i < (int)all.size())
    {
        mado_char(mado_utf8_next(all, i));
    }
    settle(page);
}

static bool read_clipboard(std::string& text)
{
    text = clipboard;
    return true;
}

static void write_clipboard(const std::string& text)
{
    clipboard = text;
}

static MadoKey letter(char c)
{
    return (MadoKey)((int)MadoKey::A + (c - 'A'));
}
