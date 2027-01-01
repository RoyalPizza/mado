#include "tests/mado_test.hpp"

#include "mado.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// A simulated mouse over real widgets: who is hovered, who wins where they overlap, and what
// press, hold, release and double-click look like. Each test builds its own small window.

constexpr int WIDTH = 1000;
constexpr int HEIGHT = 600;
constexpr double FRAME_TIME = 0.01;
constexpr int AREA_COUNT = 60;
constexpr int HUGE_ROWS = 10000000;

// Everything the small windows below need. A plain global, as only tests see it.
struct Stage
{
    std::vector<MadoArea> areas; // what each area reported in the last frame
    std::vector<MadoRect> rects;
    std::vector<int> counts;
    bool present = true;
    MadoArea late;
    bool popup_item = false;
    bool dialog_button = false;
    bool open_dialog = false;
    int current = 0;
    int picked = -1;
    MadoScroll outer;
    MadoScroll inner;
    std::string first;
    std::string second;
    MadoRect view;
    int hovered_row = -1;
    MadoRect hovered_rect;
};

static Stage stage;
static double now = 1000.0;
static uint32_t random_state = 12345;

static void begin_test(void (*build)());
static void frame(void (*build)());
static void settle(void (*build)());
static void move(void (*build)(), float x, float y);
static void press(void (*build)(), MadoMouse button);
static void release(void (*build)(), MadoMouse button);
static int random_below(int limit);

static void build_areas();
static void build_clipped();
static void build_layers();
static void build_huge_list();
static void build_nested();
static void build_tabs();
static void build_tall_menu();
static void build_fields();
static void build_tooltip();
static void build_tiny();

static void test_overlap();
static void test_overlap_sweep();
static void test_press_states();
static void test_other_buttons();
static void test_fast_input();
static void test_moving_widgets();
static void test_clipping();
static void test_layers();
static void test_huge_list();
static void test_nested_scroll();
static void test_many_tabs();
static void test_tall_menu();
static void test_typed_order();
static void test_tooltip();
static void test_random_typing();
static void test_tiny();

void test_interaction()
{
    test_overlap();
    test_overlap_sweep();
    test_press_states();
    test_other_buttons();
    test_fast_input();
    test_moving_widgets();
    test_clipping();
    test_layers();
    test_huge_list();
    test_nested_scroll();
    test_many_tabs();
    test_tall_menu();
    test_typed_order();
    test_tooltip();
    test_random_typing();
    test_tiny();
}

// Two buttons over each other: only the top one reacts where they overlap.
static void test_overlap()
{
    stage = Stage();
    stage.rects = { { 100, 100, 200, 100 }, { 200, 150, 200, 100 } };
    begin_test(build_areas);
    move(build_areas, 250, 170);
    check(!stage.areas[0].hovered && stage.areas[1].hovered, "overlap: only the top is hovered");
    press(build_areas, MadoMouse::LEFT);
    release(build_areas, MadoMouse::LEFT);
    check(stage.counts[0] == 0 && stage.counts[1] == 1, "overlap: only the top is clicked");
    move(build_areas, 120, 120);
    check(stage.areas[0].hovered && !stage.areas[1].hovered,
          "overlap: the rest of the bottom one");
    move(build_areas, 700, 500);
    check(!stage.areas[0].hovered && !stage.areas[1].hovered, "overlap: neither");

    std::swap(stage.rects[0], stage.rects[1]);
    mado_request_frame();
    move(build_areas, 250, 170);
    check(stage.rects[1].x == 100 && stage.areas[1].hovered && !stage.areas[0].hovered,
          "overlap: the other way round");

    // The edges: a rectangle has its left and top edge, not its right and bottom one.
    stage.rects = { { 100, 100, 50, 50 }, { 150, 100, 50, 50 } };
    mado_request_frame();
    move(build_areas, 149.5f, 120);
    check(stage.areas[0].hovered && !stage.areas[1].hovered, "edges: just left of the border");
    move(build_areas, 150, 120);
    check(!stage.areas[0].hovered && stage.areas[1].hovered, "edges: on the border");
    move(build_areas, 100, 100);
    check(stage.areas[0].hovered, "edges: the corner belongs to it");
    move(build_areas, 199.9f, 149.9f);
    check(stage.areas[1].hovered, "edges: the last pixel");
    move(build_areas, 200, 150);
    check(!stage.areas[1].hovered, "edges: and no further");
}

// Many random areas and mouse positions, against the plain definition of who is on top.
static void test_overlap_sweep()
{
    bool right = true;
    bool clicked_right = true;
    for (int round = 0; round < 20; round++)
    {
        stage = Stage();
        for (int i = 0; i < AREA_COUNT; i++)
        {
            stage.rects.push_back({ (float)random_below(900), (float)random_below(500),
                                    (float)random_below(250), (float)random_below(200) });
        }
        begin_test(build_areas);
        for (int step = 0; step < 100; step++)
        {
            float x = (float)random_below(WIDTH);
            float y = (float)random_below(HEIGHT);
            int top = -1;
            for (int i = 0; i < AREA_COUNT; i++)
            {
                top = mado_contains(stage.rects[(size_t)i], x, y) ? i : top;
            }
            move(build_areas, x, y);
            for (int i = 0; i < AREA_COUNT; i++)
            {
                right = right && stage.areas[(size_t)i].hovered == (i == top);
            }
            stage.counts.assign(AREA_COUNT, 0);
            press(build_areas, MadoMouse::LEFT);
            release(build_areas, MadoMouse::LEFT);
            for (int i = 0; i < AREA_COUNT; i++)
            {
                clicked_right = clicked_right && stage.counts[(size_t)i] == (i == top ? 1 : 0);
            }
        }
    }
    check(right, "sweep: exactly the top area is hovered, at 2000 places");
    check(clicked_right, "sweep: and exactly it is clicked");
}

static void test_press_states()
{
    stage = Stage();
    stage.rects = { { 100, 100, 100, 50 }, { 300, 100, 100, 50 } };
    begin_test(build_areas);
    const MadoArea& area = stage.areas[0];
    const MadoArea& other = stage.areas[1];
    move(build_areas, 150, 120);
    check(area.hovered && !area.pressed && !area.held && !area.clicked, "states: hovered only");

    mado_mouse_down(MadoMouse::LEFT, 1);
    frame(build_areas);
    check(area.pressed && area.held && !area.clicked && area.clicks == 1, "states: pressed");
    frame(build_areas);
    check(!area.pressed && area.held && area.hovered,
          "states: pressed lasts one frame, held stays");
    now += 1.0;
    frame(build_areas);
    check(area.held_time > 1.0 && area.held_time < 1.1, "states: how long it is held");

    move(build_areas, 350, 120);
    check(area.held && !area.hovered && !other.hovered, "states: held outside, others stay quiet");
    move(build_areas, 150, 120);
    check(area.held && area.hovered, "states: and back");
    mado_mouse_up(MadoMouse::LEFT);
    frame(build_areas);
    check(area.clicked && !area.held && area.held_time == 0.0, "states: clicked on release");
    frame(build_areas);
    check(!area.clicked && area.hovered, "states: clicked lasts one frame");

    press(build_areas, MadoMouse::LEFT);
    move(build_areas, 350, 120);
    release(build_areas, MadoMouse::LEFT);
    check(stage.counts[0] == 1 && stage.counts[1] == 0,
          "states: dragging onto another clicks none");
    check(other.hovered, "states: which is hovered once let go");

    mado_mouse_down(MadoMouse::LEFT, 2);
    frame(build_areas);
    check(other.pressed && other.clicks == 2, "states: double click");
    release(build_areas, MadoMouse::LEFT);
}

static void test_other_buttons()
{
    stage = Stage();
    stage.rects = { { 100, 100, 100, 50 }, { 300, 100, 100, 50 } };
    begin_test(build_areas);
    move(build_areas, 150, 120);
    const MadoArea& area = stage.areas[0];
    for (MadoMouse button : { MadoMouse::RIGHT, MadoMouse::MIDDLE })
    {
        bool is_right = button == MadoMouse::RIGHT;
        mado_mouse_down(button, 1);
        frame(build_areas);
        check(!area.pressed && !area.held && !area.right_clicked && !area.middle_clicked,
              "buttons: nothing on press");
        mado_mouse_up(button);
        frame(build_areas);
        check(area.right_clicked == is_right && area.middle_clicked == !is_right && !area.clicked,
              "buttons: the right one on release");
        frame(build_areas);
        mado_mouse_down(button, 1);
        settle(build_areas);
        move(build_areas, 350, 120);
        mado_mouse_up(button);
        frame(build_areas);
        check(!area.right_clicked && !area.middle_clicked && !stage.areas[1].right_clicked &&
                  !stage.areas[1].middle_clicked,
              "buttons: let go elsewhere");
        move(build_areas, 150, 120);
    }
}

// A lot of input between two frames, as on a busy computer.
static void test_fast_input()
{
    stage = Stage();
    stage.rects = { { 100, 100, 100, 50 }, { 300, 100, 100, 50 } };
    begin_test(build_areas);

    mado_mouse_move(150, 120);
    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_mouse_move(350, 120);
    mado_mouse_up(MadoMouse::LEFT);
    settle(build_areas);
    check(stage.counts[0] == 0 && stage.counts[1] == 0, "fast: a drag is not a click on its end");

    for (int i = 0; i < 5; i++)
    {
        mado_mouse_move(150, 120);
        mado_mouse_down(MadoMouse::LEFT, 1);
        mado_mouse_up(MadoMouse::LEFT);
        mado_mouse_move(350, 120);
        mado_mouse_down(MadoMouse::LEFT, 1);
        mado_mouse_up(MadoMouse::LEFT);
    }
    settle(build_areas);
    check(stage.counts[0] == 5 && stage.counts[1] == 5, "fast: ten clicks at once all count");

    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_mouse_up(MadoMouse::LEFT);
    mado_mouse_down(MadoMouse::LEFT, 2);
    mado_mouse_up(MadoMouse::LEFT);
    settle(build_areas);
    check(stage.counts[1] == 7, "fast: a double click is two clicks");
    check(mado_wait_ms(now) == -1, "fast: and then it sleeps");

    mado_mouse_up(MadoMouse::LEFT);
    settle(build_areas);
    check(stage.counts[1] == 7, "fast: a release without a press does nothing");
}

static void test_moving_widgets()
{
    stage = Stage();
    stage.rects = { { 100, 100, 100, 50 }, { 300, 100, 100, 50 } };
    begin_test(build_areas);
    move(build_areas, 150, 120);
    stage.rects[0].x = 500;
    stage.rects[1].x = 100;
    mado_request_frame();
    settle(build_areas);
    check(!stage.areas[0].hovered && stage.areas[1].hovered,
          "moving: hover follows the widgets under a still mouse");

    press(build_areas, MadoMouse::LEFT);
    stage.rects[1].x = 700; // gone from under the mouse while held
    mado_request_frame();
    settle(build_areas);
    release(build_areas, MadoMouse::LEFT);
    check(stage.counts[1] == 0, "moving: moved away while held is no click");

    stage.rects = { { 100, 100, 100, 50 } };
    stage.counts = { 0 };
    settle(build_areas);
    move(build_areas, 150, 120);
    press(build_areas, MadoMouse::LEFT);
    stage.rects.clear();
    stage.areas.clear();
    mado_request_frame();
    settle(build_areas);
    stage.rects = { { 0, 0, 10, 10 }, { 100, 100, 100, 50 } }; // another one in its place
    stage.counts = { 0, 0 };
    mado_request_frame();
    settle(build_areas);
    release(build_areas, MadoMouse::LEFT);
    check(stage.counts[1] == 0, "moving: what took its place isn't clicked");
    check(stage.areas[1].hovered, "moving: but is hovered after");
}

static void test_clipping()
{
    stage = Stage();
    begin_test(build_clipped);
    move(build_clipped, 150, 120);
    check(stage.areas[0].hovered, "clip: the part in view");
    move(build_clipped, 150, 180);
    check(!stage.areas[0].hovered, "clip: the part cut off");
    check(mado_stats().areas == 1, "clip: one fully outside isn't there at all");
}

// The same place in the window, a menu and a dialog.
static void test_layers()
{
    stage = Stage();
    begin_test(build_layers);
    move(build_layers, 500, 300);
    check(stage.late.hovered && !stage.areas[0].hovered, "layers: the last made in the window");
    move(build_layers, 300, 300);
    check(stage.areas[0].hovered, "layers: the window");

    press(build_layers, MadoMouse::RIGHT);
    release(build_layers, MadoMouse::RIGHT);
    move(build_layers, 320, 320);
    check(!stage.areas[0].hovered && mado_popup_open(), "layers: a menu takes the mouse");
    press(build_layers, MadoMouse::LEFT);
    release(build_layers, MadoMouse::LEFT);
    check(stage.popup_item && stage.counts[0] == 0, "layers: and the click");
    check(stage.areas[0].hovered, "layers: the window has it back");

    // A menu and a dialog over the late one: they still win.
    move(build_layers, 405, 205);
    stage.popup_item = false;
    mado_mouse_move(395, 205);
    press(build_layers, MadoMouse::RIGHT);
    release(build_layers, MadoMouse::RIGHT);
    move(build_layers, 425, 222);
    check(!stage.late.hovered, "layers: a menu over something made later");
    press(build_layers, MadoMouse::LEFT);
    release(build_layers, MadoMouse::LEFT);
    check(stage.popup_item, "layers: still gets the click");

    move(build_layers, 500, 300);
    stage.open_dialog = true;
    mado_request_frame();
    settle(build_layers);
    check(!stage.areas[0].hovered && !stage.late.hovered, "layers: a dialog takes the mouse");
    press(build_layers, MadoMouse::LEFT);
    release(build_layers, MadoMouse::LEFT);
    check(stage.dialog_button && stage.counts[0] == 0, "layers: its button is clicked");
    move(build_layers, 10, 10);
    press(build_layers, MadoMouse::LEFT);
    release(build_layers, MadoMouse::LEFT);
    check(stage.counts[0] == 0 && mado_popup_open(), "layers: beside it nothing happens");
}

// Ten million rows: positions are exact to the pixel everywhere.
static void test_huge_list()
{
    stage = Stage();
    begin_test(build_huge_list);
    bool right = true;
    for (int i = 0; i < 300; i++)
    {
        double most = (double)HUGE_ROWS * 28.0 - HEIGHT;
        double target = std::floor((double)random_below(1000000) / 999999.0 * most);
        target = i == 0 ? most : target;
        stage.outer.y = target;
        stage.outer.target_y = target;
        mado_request_frame();
        float y = (float)random_below(HEIGHT);
        move(build_huge_list, 300, y);
        int wanted = (int)((stage.outer.y + y) / 28.0);
        double top = wanted * 28.0 - stage.outer.y;
        right = right && stage.outer.y == target && stage.hovered_row == wanted &&
                stage.hovered_rect.y == (float)top;
    }
    check(right, "huge list: the row under the mouse, at 300 places");
    check(mado_stats().areas < 30, "huge list: only rows in view are made");
    double before = stage.outer.y;
    move(build_huge_list, 994, 300);
    stage.outer.y = stage.outer.target_y = std::floor((double)HUGE_ROWS * 14.0);
    mado_request_frame();
    settle(build_huge_list);
    before = stage.outer.y;
    press(build_huge_list, MadoMouse::LEFT);
    release(build_huge_list, MadoMouse::LEFT);
    check(stage.outer.y == before, "huge list: pressing the thumb doesn't move it");
}

static void test_nested_scroll()
{
    stage = Stage();
    begin_test(build_nested);
    move(build_nested, 200, 200);
    mado_mouse_wheel(0, -1);
    settle(build_nested);
    check(stage.inner.y > 0.0 && stage.outer.y == 0.0, "nested: the wheel moves the inner one");
    move(build_nested, 500, 300);
    double inner = stage.inner.y;
    mado_mouse_wheel(0, -1);
    settle(build_nested);
    check(stage.inner.y == inner && stage.outer.y > 0.0, "nested: or the outer one beside it");

    mado_key_down(MadoKey::NONE, MADO_SHIFT);
    mado_key_up(MadoKey::NONE, 0);
    double outer = stage.outer.y;
    mado_mouse_wheel(0, -1);
    settle(build_nested);
    check(stage.outer.y > outer, "nested: shift let go scrolls down again, not sideways");
}

static void test_many_tabs()
{
    stage = Stage();
    begin_test(build_tabs);
    check(mado_stats().areas < 30, "tabs: only those in view");
    move(build_tabs, 500, 10);
    for (int i = 0; i < 1000; i++)
    {
        mado_mouse_wheel(0, -1);
    }
    settle(build_tabs);
    move(build_tabs, WIDTH - 5, 10);
    press(build_tabs, MadoMouse::LEFT);
    release(build_tabs, MadoMouse::LEFT);
    check(stage.current == 499, "tabs: the wheel reaches the last one");
    stage.current = 0;
    mado_request_frame();
    settle(build_tabs);
    move(build_tabs, 5, 10);
    check(mado_stats().areas < 30, "tabs: still");
    press(build_tabs, MadoMouse::LEFT);
    release(build_tabs, MadoMouse::LEFT);
    check(stage.current == 0, "tabs: opening one from the app brings it into view");
}

static void test_tall_menu()
{
    stage = Stage();
    begin_test(build_tall_menu);
    move(build_tall_menu, 10, 10);
    press(build_tall_menu, MadoMouse::LEFT);
    release(build_tall_menu, MadoMouse::LEFT);
    move(build_tall_menu, 30, 300);
    for (int i = 0; i < 100; i++)
    {
        mado_mouse_wheel(0, -1);
    }
    settle(build_tall_menu);
    move(build_tall_menu, 30, HEIGHT - 12);
    press(build_tall_menu, MadoMouse::LEFT);
    release(build_tall_menu, MadoMouse::LEFT);
    check(stage.picked == 99, "tall menu: the wheel reaches the last item");

    stage.picked = -1;
    mado_key_down(MadoKey::F10, 0);
    for (int i = 0; i < 70; i++)
    {
        mado_key_down(MadoKey::DOWN, 0);
        settle(build_tall_menu);
    }
    mado_key_down(MadoKey::ENTER, 0);
    settle(build_tall_menu);
    check(stage.picked == 70, "tall menu: and so does the keyboard");
}

static void test_typed_order()
{
    stage = Stage();
    begin_test(build_fields);
    move(build_fields, 50, 10);
    press(build_fields, MadoMouse::LEFT);
    release(build_fields, MadoMouse::LEFT);
    mado_char('a');
    mado_key_down(MadoKey::TAB, 0);
    mado_char('b');
    mado_mouse_move(50, 10);
    mado_mouse_down(MadoMouse::LEFT, 1);
    mado_mouse_up(MadoMouse::LEFT);
    mado_char('c');
    settle(build_fields);
    std::string both = stage.first + "|" + stage.second;
    check(both == "ac|b" || both == "ca|b", "order: keys go to the field they were typed in");
}

static void test_tooltip()
{
    stage = Stage();
    begin_test(build_tooltip);
    int quiet = mado_stats().commands;
    move(build_tooltip, 50, 10);
    check(mado_stats().commands == quiet, "tooltip: not at once");
    int wait = mado_wait_ms(now);
    check(wait > 300 && wait <= 501, "tooltip: asks to be woken");
    now += 0.51;
    settle(build_tooltip);
    check(mado_stats().commands > quiet, "tooltip: shows after a moment");
    check(mado_wait_ms(now) == -1, "tooltip: and then it sleeps");
    press(build_tooltip, MadoMouse::LEFT);
    check(mado_stats().commands == quiet, "tooltip: hidden while pressed");
    release(build_tooltip, MadoMouse::LEFT);
}

// Random editing must always leave whole characters and a sleeping window.
static void test_random_typing()
{
    stage = Stage();
    begin_test(build_fields);
    move(build_fields, 50, 10);
    press(build_fields, MadoMouse::LEFT);
    release(build_fields, MadoMouse::LEFT);
    static constexpr MadoKey KEYS[] = { MadoKey::LEFT,
                                        MadoKey::RIGHT,
                                        MadoKey::HOME,
                                        MadoKey::END,
                                        MadoKey::BACKSPACE,
                                        MadoKey::DELETE_KEY,
                                        (MadoKey)((int)MadoKey::A + 25),
                                        (MadoKey)((int)MadoKey::A + 24) };
    static constexpr uint32_t LETTERS[] = { 'a', ' ', 0xE9, 0x7A93, 0x1F600, '_' };
    bool whole = true;
    for (int i = 0; i < 5000; i++)
    {
        if (random_below(3) != 0)
        {
            mado_char(LETTERS[random_below(6)]);
        }
        else
        {
            mado_key_down(KEYS[random_below(8)], random_below(4)); // with ctrl and shift
        }
        if (random_below(50) == 0)
        {
            mado_mouse_move((float)random_below(300), 10);
            mado_mouse_down(MadoMouse::LEFT, 1 + random_below(2));
            mado_mouse_up(MadoMouse::LEFT);
        }
        settle(build_fields);
        int offset = 0;
        while (offset < (int)stage.first.size())
        {
            whole = whole && mado_utf8_next(stage.first, offset) != 0xFFFD;
        }
    }
    check(whole, "random typing: 5000 steps never cut a character");
}

// Widgets with hardly any room, as in a window made very small, must not trip an assert.
static void test_tiny()
{
    stage = Stage();
    stage.first = "some text";
    begin_test(build_tiny);
    for (int i = 0; i < 40; i++)
    {
        stage.current = i;
        mado_key_down(MadoKey::TAB, 0);
        settle(build_tiny);
        mado_char('x');
        mado_key_down(MadoKey::END, 0);
        settle(build_tiny);
    }
    check(stage.first.find('x') != std::string::npos, "tiny: text boxes still take text");
}

// ---- Small windows ----

static void build_areas()
{
    stage.areas.resize(stage.rects.size());
    stage.counts.resize(stage.rects.size());
    for (size_t i = 0; i < stage.rects.size(); i++)
    {
        mado_push_id((int)i);
        stage.areas[i] = mado_area("area", stage.rects[i], 0);
        mado_pop_id();
        stage.counts[i] += stage.areas[i].clicked ? 1 : 0;
    }
}

static void build_clipped()
{
    stage.areas.resize(2);
    mado_push_clip({ 100, 100, 100, 50 });
    stage.areas[0] = mado_area("half", { 100, 100, 100, 100 }, 0);
    stage.areas[1] = mado_area("outside", { 100, 300, 100, 100 }, 0);
    mado_pop_clip();
}

static void build_layers()
{
    stage.rects = { { 0, 0, WIDTH, HEIGHT } };
    build_areas();
    if (stage.areas[0].right_clicked)
    {
        mado_context_menu_open("menu");
    }
    if (mado_context_menu_begin("menu"))
    {
        stage.popup_item = mado_menu_item("Item", "", true, false) || stage.popup_item;
        mado_menu_end();
    }
    if (stage.open_dialog)
    {
        stage.open_dialog = false;
        mado_dialog_open("Dialog");
    }
    MadoRect body;
    if (mado_dialog_begin("Dialog", 400, 300, body))
    {
        stage.dialog_button = mado_button("OK", body, MadoButton::NORMAL) || stage.dialog_button;
        mado_dialog_end();
    }
    // Made last but still in the window, so below the menu and the dialog.
    stage.late = mado_area("late", { 400, 200, 400, 300 }, 0);
}

static void build_huge_list()
{
    constexpr float ROW = 28.0f;
    stage.hovered_row = -1;
    mado_scroll_begin("list", { 0, 0, WIDTH, HEIGHT }, 0.0, (double)HUGE_ROWS * ROW, stage.outer,
                      stage.view);
    int first = 0;
    int last = 0;
    mado_rows_in_view(stage.view, stage.outer, ROW, HUGE_ROWS, first, last);
    for (int i = first; i < last; i++)
    {
        mado_push_id(i);
        MadoRect rect = mado_row_rect(stage.view, stage.outer, ROW, i);
        if (mado_list_row("row", rect, false).hovered)
        {
            stage.hovered_row = i;
            stage.hovered_rect = rect;
        }
        mado_pop_id();
    }
    mado_scroll_end();
}

static void build_nested()
{
    MadoRect view;
    mado_scroll_begin("outer", { 0, 0, 800, 500 }, 0.0, 2000.0, stage.outer, view);
    MadoRect inner_view;
    MadoRect inner = { 100, 100 - (float)stage.outer.y, 200, 200 };
    mado_scroll_begin("inner", inner, 0.0, 1000.0, stage.inner, inner_view);
    mado_scroll_end();
    mado_scroll_end();
}

static void build_tabs()
{
    static constexpr int TABS = 500;
    std::vector<std::string> names;
    for (int i = 0; i < TABS; i++)
    {
        names.push_back("tab " + std::to_string(i));
    }
    mado_tabs("tabs", { 0, 0, WIDTH, 30 }, names, stage.current);
}

static void build_tall_menu()
{
    mado_menu_bar_begin({ 0, 0, 400, 30 });
    if (mado_menu_begin("Many"))
    {
        for (int i = 0; i < 100; i++)
        {
            if (mado_menu_item(std::to_string(i).c_str(), "", true, false))
            {
                stage.picked = i;
            }
        }
        mado_menu_end();
    }
    mado_menu_bar_end();
}

static void build_fields()
{
    mado_text_box("first", { 0, 0, 300, 30 }, stage.first, "");
    mado_text_box("second", { 0, 40, 300, 30 }, stage.second, "");
}

static void build_tooltip()
{
    // An area, as a button would also look different while hovered.
    mado_area("thing", { 0, 0, 100, 30 }, 0);
    mado_tooltip("About this thing");
}

static void build_tiny()
{
    float size = (float)stage.current * 0.7f;
    MadoRect rect = { 0, 0, size, size };
    mado_text_box("box", rect, stage.first, "hint");
    std::vector<std::string> names = { "one", "two" };
    int tab = 0;
    mado_tabs("tabs", { 0, 50, size, size }, names, tab);
    MadoRect first;
    MadoRect second;
    float split = 100.0f;
    mado_split("split", { 0, 100, size, size }, MadoSplit::LEFT_RIGHT, 50.0f, split, first,
               second);
    MadoRect view;
    mado_scroll_begin("scroll", { 0, 150, size, size }, 500.0, 500.0, stage.outer, view);
    mado_scroll_end();
    mado_status_bar({ 0, 200, size, size }, "left", "right");
    mado_title_bar({ 0, 250, size, size }, "title", false);
}

// ---- Helpers ----

static void begin_test(void (*build)())
{
    mado_init(nullptr);
    settle(build);
}

static void frame(void (*build)())
{
    now += FRAME_TIME;
    mado_begin_frame(WIDTH, HEIGHT, 1.0f, now);
    build();
    mado_end_frame();
}

static void settle(void (*build)())
{
    constexpr int MOST_FRAMES = 2000;
    for (int i = 0; i < MOST_FRAMES; i++)
    {
        if (mado_wait_ms(now) != 0)
        {
            return;
        }
        frame(build);
    }
    check(false, "it never stops asking for frames");
}

static void move(void (*build)(), float x, float y)
{
    mado_mouse_move(x, y);
    settle(build);
}

static void press(void (*build)(), MadoMouse button)
{
    mado_mouse_down(button, 1);
    settle(build);
}

static void release(void (*build)(), MadoMouse button)
{
    mado_mouse_up(button);
    settle(build);
}

static int random_below(int limit)
{
    // xorshift
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return (int)(random_state % (uint32_t)limit);
}
