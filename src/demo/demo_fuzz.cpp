#include "demo/demo_fuzz.hpp"

#include "demo/demo_app.hpp"
#include "demo/log.hpp"
#include "mado.hpp"
#include "mado_internal.hpp"

#include <windows.h>
#include <psapi.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

constexpr int WIDTH = 700;
constexpr int HEIGHT = 500;
constexpr int SHAPE_COUNT = 60;
constexpr double FRAME_TIME = 1.0 / 120.0;

struct FuzzShape
{
    int kind = 0;
    MadoRect rect;
    MadoColor color;
    std::string text;
    float size = 15.0f;
    float line = 1.0f;
    bool clipped = false;
    MadoRect clip;
};

static uint32_t random_state = 1;

static bool fuzz_shapes(int frames);
static bool fuzz_scrolling(int frames);
static bool fuzz_app(int frames);
static bool picture_right();
static void random_input();
static FuzzShape random_shape();
static void draw_shape(const FuzzShape& shape);
static MadoRect random_rect();
static DWORD handle_count();
static int random_below(int limit);
static float random_float(float limit);

bool demo_fuzz_run(unsigned seed, int frames)
{
    random_state = seed * 2654435761u + 1u;
    bool ok = fuzz_shapes(frames) && fuzz_scrolling(frames) && fuzz_app(frames);
    PROCESS_MEMORY_COUNTERS_EX memory = {};
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&memory, sizeof(memory));
    log_output("seed %u, %d frames: %.0f MB, %lu GDI objects, %lu handles", seed, frames * 3,
               (double)memory.PrivateUsage / (1024.0 * 1024.0),
               GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), handle_count());
    if (!ok)
    {
        log_error("seed %u: %s", seed, mado_error());
    }
    return ok;
}

static bool fuzz_shapes(int frames)
{
    std::vector<FuzzShape> shapes;
    for (int i = 0; i < SHAPE_COUNT; i++)
    {
        shapes.push_back(random_shape());
    }
    for (int i = 0; i < frames; i++)
    {
        // Most frames change a little; now and then shapes change places.
        int changes = random_below(3);
        for (int j = 0; j < changes; j++)
        {
            shapes[(size_t)random_below(SHAPE_COUNT)] = random_shape();
        }
        if (random_below(4) == 0)
        {
            // One after the other: the order of two calls in one line is up to the compiler.
            int first = random_below(SHAPE_COUNT);
            int second = random_below(SHAPE_COUNT);
            std::swap(shapes[(size_t)first], shapes[(size_t)second]);
        }
        mado_begin_frame(WIDTH, HEIGHT, 1.0f, i * FRAME_TIME);
        for (const FuzzShape& shape : shapes)
        {
            draw_shape(shape);
        }
        if (!mado_end_frame() || !picture_right())
        {
            log_error("shapes, frame %d", i);
            return false;
        }
    }
    return true;
}

// Scrolling areas with shapes as content, things over them, and fractional sizes.
static bool fuzz_scrolling(int frames)
{
    constexpr int ROWS = 400;
    std::vector<FuzzShape> shapes;
    for (int i = 0; i < ROWS; i++)
    {
        shapes.push_back(random_shape());
        shapes.back().clipped = false;
    }
    MadoScroll scroll;
    MadoRect area = { 50.0f, 40.0f, 500.0f, 400.0f };
    FuzzShape over = random_shape();
    bool backdrop = true;
    for (int i = 0; i < frames; i++)
    {
        switch (random_below(12))
        {
            case 0:
                area = { (float)random_below(200), (float)random_below(200),
                         200.0f + (float)random_below(300), 100.0f + (float)random_below(300) };
                break;
            case 1:
                shapes[(size_t)random_below(ROWS)].color.g ^= 0x40;
                break;
            case 2:
                over = random_shape();
                break;
            case 3:
                backdrop = !backdrop;
                break;
            case 4:
                scroll.target_x = random_float(300.0f);
                break;
            case 5:
                scroll.y = scroll.target_y = random_float(4000.0f);
                break;
            default:
                scroll.target_y += random_float(300.0f) - 140.0f;
                break;
        }
        float row_height = random_below(40) == 0 ? 20.0f : 20.5f;
        mado_begin_frame(WIDTH, HEIGHT, 1.0f, i * FRAME_TIME);
        if (backdrop)
        {
            mado_fill_rect(area, mado_theme().panel);
        }
        MadoRect view;
        mado_scroll_begin("area", area, 900.0, (double)row_height * ROWS, scroll, view);
        int first = 0;
        int last = 0;
        mado_rows_in_view(view, scroll, row_height, ROWS, first, last);
        for (int row = first; row < last; row++)
        {
            FuzzShape shape = shapes[(size_t)row];
            MadoRect place = mado_row_rect(view, scroll, row_height, row);
            shape.rect.x = place.x + shape.rect.x * 0.5f;
            shape.rect.y = place.y;
            shape.rect.height = row_height * (1.0f + (float)(row % 3));
            shape.clipped = row % 5 == 0;
            shape.clip = place;
            if (shape.kind >= 1 && shape.kind <= 4)
            {
                // Direct2D draws curves and slopes on a fraction of a pixel a few shades
                // differently from place to place, so moving those isn't exact. Nobody can see
                // it, but this check can.
                shape.rect = { std::floor(shape.rect.x), std::floor(shape.rect.y),
                               std::floor(shape.rect.width), std::floor(shape.rect.height) };
                shape.size = std::floor(shape.size);
                shape.line = std::floor(shape.line);
            }
            draw_shape(shape);
        }
        mado_scroll_end();
        draw_shape(over);
        if (!mado_end_frame() || !picture_right())
        {
            log_error("scrolling, frame %d", i);
            return false;
        }
    }
    return true;
}

static bool fuzz_app(int frames)
{
    DemoApp app;
    demo_app_init(app);
    double time = 100.0;
    float scale = 1.0f;
    int width = WIDTH;
    int height = HEIGHT;
    for (int i = 0; i < frames; i++)
    {
        int inputs = random_below(4);
        for (int j = 0; j < inputs; j++)
        {
            random_input();
        }
        if (random_below(200) == 0)
        {
            scale = 1.0f + (float)random_below(5) * 0.25f;
        }
        time += random_below(10) == 0 ? 0.6 : FRAME_TIME;
        if (random_below(50) == 0)
        {
            width = 1 + random_below(WIDTH * 2);
            height = 1 + random_below(HEIGHT * 2);
        }
        mado_begin_frame(width, height, scale, time);
        demo_app_frame(app, width, height, false);
        if (!mado_end_frame() || !picture_right())
        {
            log_error("demo, frame %d", i);
            return false;
        }
    }
    return true;
}

static bool picture_right()
{
    if (mado_check_picture())
    {
        return true;
    }
    std::string message = mado_error();
    log_warning("first look: %s", message.c_str());
    if (mado_check_picture())
    {
        log_warning("second look: right");
        return true;
    }
    log_warning("second look: %s", mado_error());
    return false;
}

static void random_input()
{
    static constexpr std::array KEYS = {
        MadoKey::ENTER, MadoKey::ESCAPE,  MadoKey::TAB,       MadoKey::SPACE, MadoKey::LEFT,
        MadoKey::RIGHT, MadoKey::UP,      MadoKey::DOWN,      MadoKey::HOME,  MadoKey::END,
        MadoKey::F2,    MadoKey::F10,     MadoKey::PAGE_DOWN, MadoKey::ALT,   MadoKey::BACKSPACE,
        MadoKey::A,     MadoKey::PAGE_UP,
    };
    MadoMouse button = random_below(5) == 0 ? MadoMouse::RIGHT : MadoMouse::LEFT;
    MadoKey key = KEYS[(size_t)random_below((int)KEYS.size())];
    int modifiers = random_below(4) == 0 ? random_below(8) : 0;
    switch (random_below(10))
    {
        case 0:
        case 1:
        case 2:
            mado_mouse_move((float)random_below(WIDTH), (float)random_below(HEIGHT));
            break;
        case 3:
            mado_mouse_down(button, 1 + random_below(2));
            break;
        case 4:
        case 5:
            mado_mouse_up(button);
            break;
        case 6:
            mado_mouse_wheel(0.0f, (float)(random_below(7) - 4));
            break;
        case 7:
            mado_key_down(key, modifiers);
            mado_key_up(key, 0);
            break;
        case 8:
            mado_char(random_below(3) == 0 ? 0x3042u + (uint32_t)random_below(80)
                                           : 'a' + (uint32_t)random_below(26));
            break;
        case 9:
            if (random_below(6) == 0)
            {
                mado_focus_lost();
                mado_mouse_leave();
            }
            break;
    }
}

static FuzzShape random_shape()
{
    static constexpr std::array<const char*, 6> TEXTS = {
        "Text", "fjgÅy_|", "窓の外", "W", "a longer piece of text \\ ~", "jjjj"
    };
    FuzzShape shape;
    shape.kind = random_below(8);
    shape.rect = random_rect();
    shape.color = { (uint8_t)random_below(256), (uint8_t)random_below(256),
                    (uint8_t)random_below(256),
                    (uint8_t)(random_below(3) == 0 ? random_below(256) : 255) };
    shape.text = TEXTS[(size_t)random_below((int)TEXTS.size())];
    // A few sizes, as in an app. With dozens of them Direct2D seems to run out of room for its
    // letters, and then draws the same text a few shades differently from time to time.
    static constexpr std::array SIZES = { 11.0f, 14.0f, 17.0f, 23.0f, 34.0f };
    shape.size = SIZES[(size_t)random_below((int)SIZES.size())];
    shape.line = 1.0f + shape.size * 0.1f;
    shape.clipped = random_below(3) == 0;
    shape.clip = random_rect();
    return shape;
}

static void draw_shape(const FuzzShape& shape)
{
    const MadoRect& rect = shape.rect;
    float line = shape.line;
    if (shape.clipped)
    {
        mado_push_clip(shape.clip);
    }
    switch (shape.kind)
    {
        case 0:
            mado_fill_rect(rect, shape.color);
            break;
        case 1:
            mado_fill_round_rect(rect, shape.size * 0.5f, shape.color);
            break;
        case 2:
            mado_draw_round_rect(rect, shape.size * 0.5f, line, shape.color);
            break;
        case 3:
            mado_draw_line(rect.x, rect.y, rect.x + rect.width, rect.y + rect.height, line,
                           shape.color);
            break;
        case 4:
            mado_draw_circle(rect.x, rect.y, shape.size, line, shape.color);
            break;
        case 5:
            mado_draw_mono(shape.text, rect.x, rect.y, shape.size, nullptr, 0, shape.color);
            break;
        default: // text is the hard part, so there is more of it
            mado_draw_text(shape.text, rect, MadoFont::UI, shape.size,
                           (MadoAlign)((int)shape.size % 3), shape.color);
            break;
    }
    if (shape.clipped)
    {
        mado_pop_clip();
    }
}

static MadoRect random_rect()
{
    return { random_float((float)WIDTH) - 50.0f, random_float((float)HEIGHT) - 50.0f,
             random_float(250.0f), random_float(120.0f) };
}

static DWORD handle_count()
{
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return count;
}

static int random_below(int limit)
{
    // xorshift
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return (int)(random_state % (uint32_t)limit);
}

static float random_float(float limit)
{
    return (float)random_below(1000000) / 1000000.0f * limit;
}
