#include "demo/demo_bench.hpp"

#include "demo/demo_text.hpp"
#include "demo/log.hpp"
#include "mado.hpp"

#include <dwmapi.h>
#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

constexpr int WARM_UP_FRAMES = 15;
constexpr int FRAMES = 90;
// The best column is the 5th percentile: what it takes when the computer isn't busy with
// something else.

// Lines as wide as a 4K window, but few enough not to count as memory used.
constexpr size_t LINE_COLUMNS = 500;
constexpr size_t LINE_COUNT = 1000;
constexpr double SCROLL_STEP = 37.0;
constexpr float ROW_HEIGHT = 28.0f;
constexpr int LIST_ROWS = 1000000;
constexpr int GRID_COLUMNS = 40;
constexpr int GRID_ROWS = 32;
constexpr int HIDDEN_BUTTONS = 20000;
constexpr int TAB_COUNT = 500;
constexpr int FORM_COLUMNS = 8;
constexpr int FORM_ROWS = 25;

struct Bench
{
    TextView text;
    MadoScroll scroll;
    std::vector<std::string> fields;
    std::vector<std::string> tabs;
    int tab = 0;
    bool checked = false;
};

struct Scene
{
    const char* name;
    void (*frame)(Bench& bench, MadoRect rect, int frame);
};

static void scene_same(Bench& bench, MadoRect rect, int frame);
static void scene_typing(Bench& bench, MadoRect rect, int frame);
static void scene_text(Bench& bench, MadoRect rect, int frame);
static void scene_list(Bench& bench, MadoRect rect, int frame);
static void scene_list_hover(Bench& bench, MadoRect rect, int frame);
static void scene_buttons(Bench& bench, MadoRect rect, int frame);
static void scene_counters(Bench& bench, MadoRect rect, int frame);
static void scene_hidden(Bench& bench, MadoRect rect, int frame);
static void scene_tabs(Bench& bench, MadoRect rect, int frame);
static void scene_form(Bench& bench, MadoRect rect, int frame);
static void scene_pattern(Bench& bench, MadoRect rect, int frame);
static void scene_all_buttons(Bench& bench, MadoRect rect, int frame);
static void scene_all_boxes(Bench& bench, MadoRect rect, int frame);
static void scene_all_squares(Bench& bench, MadoRect rect, int frame);
static void scene_all_labels(Bench& bench, MadoRect rect, int frame);
static void scene_new_text(Bench& bench, MadoRect rect, int frame);

static constexpr Scene SCENES[] = {
    { "same", scene_same },             // nothing changes: a frame that wasn't needed
    { "typing", scene_typing },         // one character a frame into a full screen of text
    { "text", scene_text },             // that screen scrolling
    { "list", scene_list },             // a million rows, scrolling
    { "list-hover", scene_list_hover }, // the mouse moving down it
    { "buttons", scene_buttons },       // 1,280 buttons in view, the mouse moving over them
    { "counters", scene_counters },     // and every label changing in every frame
    { "hidden", scene_hidden },         // 20,000 buttons in a scrolling area, most out of view
    { "tabs", scene_tabs },             // 500 tabs
    { "form", scene_form },             // 200 text boxes and checkboxes
    { "pattern", scene_pattern },       // the shippo pattern with a moving button over it
    // Drawing everything again although nothing changed: the raw speed of the renderer.
    { "all-buttons", scene_all_buttons },
    { "all-boxes", scene_all_boxes },
    { "all-squares", scene_all_squares },
    { "all-labels", scene_all_labels },
    { "new-text", scene_new_text }, // and every label one never seen before
};

static bool run_scene(const Scene& scene, int width, int height, float scale);
static void button_grid(MadoRect rect, int frame, bool counting);
static MadoRect grid_cell(MadoRect rect, int i);
static double milliseconds_now();

bool bench_run(HWND window, const wchar_t* scene, int width, int height, float scale)
{
    // Behind everything, so a benchmark doesn't get in the way.
    SetWindowPos(window, HWND_BOTTOM, 0, 0, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    char name[32] = {};
    snprintf(name, sizeof(name), "%ls", scene);
    log_output("%dx%d at %.2f       best   median     95%%   build  (milliseconds)", width, height,
               scale);
    bool found = false;
    for (const Scene& entry : SCENES)
    {
        if (strcmp(name, "all") == 0 || strcmp(name, entry.name) == 0)
        {
            found = true;
            if (!run_scene(entry, width, height, scale))
            {
                log_error("%s: %s", entry.name, mado_error());
                return false;
            }
        }
    }
    return found;
}

static bool run_scene(const Scene& scene, int width, int height, float scale)
{
    Bench bench;
    text_view_load_sample(bench.text);
    bench.text.lines.resize(LINE_COUNT);
    bench.text.lines.shrink_to_fit();
    for (std::string& line : bench.text.lines)
    {
        std::string once = line.empty() ? "x = 1;" : line;
        while (line.size() < LINE_COLUMNS)
        {
            line += once;
        }
        line.resize(LINE_COLUMNS);
    }
    bench.fields.assign(FORM_COLUMNS * FORM_ROWS, "some text in a field");
    for (int i = 0; i < TAB_COUNT; i++)
    {
        bench.tabs.push_back("tab " + std::to_string(i));
    }

    std::vector<double> build;
    std::vector<double> total;
    MadoRect rect = { 0.0f, 0.0f, (float)width, (float)height };
    for (int i = 0; i < WARM_UP_FRAMES + FRAMES; i++)
    {
        // As in a real app, one frame per screen refresh. Without it frames collide with Windows
        // putting the screen together, and the numbers are mostly waiting.
        DwmFlush();
        double start = milliseconds_now();
        mado_begin_frame(width, height, scale, start / 1000.0);
        scene.frame(bench, rect, i);
        double built = milliseconds_now();
        if (!mado_end_frame())
        {
            return false;
        }
        double end = milliseconds_now();
        if (i >= WARM_UP_FRAMES)
        {
            build.push_back(built - start);
            total.push_back(end - start);
        }
    }
    std::sort(build.begin(), build.end());
    std::sort(total.begin(), total.end());

    PROCESS_MEMORY_COUNTERS_EX memory = {};
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&memory, sizeof(memory));
    log_output("%-16s %8.3f %8.3f %8.3f %8.3f   %.0f MB", scene.name, total[FRAMES / 20],
               total[FRAMES / 2], total[FRAMES * 95 / 100], build[FRAMES / 2],
               (double)memory.PrivateUsage / (1024.0 * 1024.0));
    return true;
}

static void scene_same(Bench& bench, MadoRect rect, int)
{
    text_view_frame(bench.text, "text", rect, "");
}

static void scene_typing(Bench& bench, MadoRect rect, int frame)
{
    std::string& line = bench.text.lines[10];
    line[(size_t)(10 + frame % 100)] = (char)('a' + frame % 26);
    text_view_frame(bench.text, "text", rect, "");
}

static void scene_text(Bench& bench, MadoRect rect, int)
{
    bench.text.scroll.target_y += SCROLL_STEP;
    bench.text.scroll.y = bench.text.scroll.target_y;
    text_view_frame(bench.text, "text", rect, "");
}

static void scene_list(Bench& bench, MadoRect rect, int)
{
    float row_height = mado_px(ROW_HEIGHT);
    bench.scroll.target_y += SCROLL_STEP;
    bench.scroll.y = bench.scroll.target_y;
    MadoRect view;
    mado_scroll_begin("list", rect, 0.0f, (double)row_height * LIST_ROWS, bench.scroll, view);
    int first = (int)(bench.scroll.y / row_height);
    int last = (int)((bench.scroll.y + view.height) / row_height) + 1;
    for (int i = first; i < last; i++)
    {
        mado_push_id(i);
        MadoRect row = { view.x, view.y + (float)(i * row_height - bench.scroll.y), view.width,
                         row_height };
        mado_list_row(("row number " + std::to_string(i)).c_str(), row, i % 9 == 0);
        mado_pop_id();
    }
    mado_scroll_end();
}

static void scene_list_hover(Bench& bench, MadoRect rect, int frame)
{
    mado_mouse_move(100.0f, (float)(frame * 9 % (int)rect.height));
    bench.scroll.target_y -= SCROLL_STEP;
    scene_list(bench, rect, frame);
}

static void scene_buttons(Bench&, MadoRect rect, int frame)
{
    mado_mouse_move((float)(frame * 17 % (int)rect.width), (float)(frame * 7 % (int)rect.height));
    button_grid(rect, frame, false);
}

static void scene_counters(Bench&, MadoRect rect, int frame)
{
    button_grid(rect, frame, true);
}

static void button_grid(MadoRect rect, int frame, bool counting)
{
    float width = rect.width / (float)GRID_COLUMNS;
    float height = rect.height / (float)GRID_ROWS;
    for (int i = 0; i < GRID_COLUMNS * GRID_ROWS; i++)
    {
        char label[32] = {};
        snprintf(label, sizeof(label), "%d##%d", counting ? i + frame : i, i);
        MadoRect cell = { (float)(i % GRID_COLUMNS) * width, (float)(i / GRID_COLUMNS) * height,
                          width - 2.0f, height - 2.0f };
        mado_button(label, cell, MadoButton::NORMAL);
    }
}

static void scene_hidden(Bench& bench, MadoRect rect, int)
{
    float row_height = mado_px(ROW_HEIGHT);
    bench.scroll.target_y += SCROLL_STEP;
    bench.scroll.y = bench.scroll.target_y;
    MadoRect view;
    mado_scroll_begin("hidden", rect, 0.0f, (double)row_height * HIDDEN_BUTTONS, bench.scroll,
                      view);
    for (int i = 0; i < HIDDEN_BUTTONS; i++)
    {
        char label[32] = {};
        snprintf(label, sizeof(label), "button %d", i);
        MadoRect row = { view.x, view.y + (float)(i * row_height - bench.scroll.y), view.width,
                         row_height - 2.0f };
        mado_button(label, row, MadoButton::NORMAL);
    }
    mado_scroll_end();
}

static void scene_tabs(Bench& bench, MadoRect rect, int frame)
{
    bench.tab = frame % 10;
    mado_tabs("tabs", { rect.x, rect.y, rect.width, mado_px(34.0f) }, bench.tabs, bench.tab);
}

static void scene_form(Bench& bench, MadoRect rect, int frame)
{
    float width = rect.width / (float)FORM_COLUMNS;
    float height = rect.height / (float)FORM_ROWS;
    bench.fields[3] = "changed " + std::to_string(frame);
    for (int i = 0; i < FORM_COLUMNS * FORM_ROWS; i++)
    {
        mado_push_id(i);
        MadoRect cell = { (float)(i % FORM_COLUMNS) * width, (float)(i / FORM_COLUMNS) * height,
                          width - 8.0f, height - 4.0f };
        MadoRect box = mado_cut_left(cell, cell.width * 0.5f);
        mado_checkbox("check", box, bench.checked);
        mado_text_box("text", cell, bench.fields[(size_t)i], "");
        mado_pop_id();
    }
}

static void scene_pattern(Bench&, MadoRect rect, int frame)
{
    mado_fill_rect(rect, mado_theme().viewer);
    mado_draw_shippo(rect);
    mado_button("moving", { (float)(frame * 3), 100.0f, 120.0f, 32.0f }, MadoButton::NORMAL);
}

static void scene_all_buttons(Bench&, MadoRect rect, int)
{
    mado_invalidate();
    button_grid(rect, 0, false);
}

static MadoRect grid_cell(MadoRect rect, int i)
{
    float width = rect.width / (float)GRID_COLUMNS;
    float height = rect.height / (float)GRID_ROWS;
    return { std::floor((float)(i % GRID_COLUMNS) * width),
             std::floor((float)(i / GRID_COLUMNS) * height), std::floor(width) - 2.0f,
             std::floor(height) - 2.0f };
}

static void scene_all_boxes(Bench&, MadoRect rect, int)
{
    mado_invalidate();
    for (int i = 0; i < GRID_COLUMNS * GRID_ROWS; i++)
    {
        mado_fill_round_rect(grid_cell(rect, i), 8.0f, mado_theme().frame);
    }
}

static void scene_all_squares(Bench&, MadoRect rect, int)
{
    mado_invalidate();
    for (int i = 0; i < GRID_COLUMNS * GRID_ROWS; i++)
    {
        mado_fill_rect(grid_cell(rect, i), mado_theme().frame);
    }
}

static void scene_all_labels(Bench&, MadoRect rect, int)
{
    mado_invalidate();
    for (int i = 0; i < GRID_COLUMNS * GRID_ROWS; i++)
    {
        mado_label(std::to_string(i), grid_cell(rect, i), false);
    }
}

static void scene_new_text(Bench&, MadoRect rect, int frame)
{
    for (int i = 0; i < GRID_COLUMNS * GRID_ROWS; i++)
    {
        mado_label(std::to_string(frame * GRID_COLUMNS * GRID_ROWS + i), grid_cell(rect, i),
                   false);
    }
}

static double milliseconds_now()
{
    LARGE_INTEGER frequency = {};
    LARGE_INTEGER now = {};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000.0 / (double)frequency.QuadPart;
}
