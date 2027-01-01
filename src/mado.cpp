#include "mado.hpp"

#include "mado_damage.hpp"
#include "mado_internal.hpp"
#include "mado_render.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <string>
#include <vector>

constexpr uint32_t HASH_START = 2166136261u;
constexpr uint32_t HASH_PRIME = 16777619u;
constexpr double NEVER = 1e300;
constexpr int MOUSE_BUTTON_COUNT = 3;
constexpr uint32_t REPLACEMENT_CHARACTER = 0xFFFD;

// Scrolling, at 100% scale.
constexpr float SCROLLBAR_SIZE = 12.0f;
constexpr float SCROLLBAR_PADDING = 3.0f;
constexpr float SCROLLBAR_MIN_THUMB = 28.0f;
constexpr float WHEEL_STEP = 90.0f;
// How fast scrolling glides: the share of the way left shrinks by e this many times a second.
constexpr double SCROLL_SPEED = 22.0;
// A long pause must not make the first step of a glide jump.
constexpr double LONGEST_STEP = 0.033;

struct MadoAreaRect
{
    uint32_t id = 0;
    MadoRect rect;
    MadoLayer layer = MadoLayer::WINDOW;
};

struct MadoLayerEntry
{
    MadoLayer layer = MadoLayer::WINDOW;
    size_t clip_count = 0;
};

enum class MadoInputType
{
    MOVE,
    LEAVE,
    DOWN,
    UP,
    WHEEL,
    KEY,
    ALT_TAP,
    LOST,
};

// One thing that happened, waiting for its frame.
struct MadoInputEvent
{
    MadoInputType type = MadoInputType::MOVE;
    float x = 0.0f; // MOVE: the position. WHEEL: the notches
    float y = 0.0f;
    MadoMouse button = MadoMouse::LEFT;
    int clicks = 0;
    MadoEvent key;
};

// What this frame sees: what happened, and what is held down.
struct MadoInput
{
    float mouse_x = -1.0f;
    float mouse_y = -1.0f;
    bool mouse_inside = false;
    std::array<bool, MOUSE_BUTTON_COUNT> down = {};
    std::array<bool, MOUSE_BUTTON_COUNT> pressed = {};
    std::array<bool, MOUSE_BUTTON_COUNT> released = {};
    int clicks = 0;
    float wheel_x = 0.0f;
    float wheel_y = 0.0f;
    std::vector<MadoEvent> events;
    bool alt_tapped = false;
};

struct MadoCoreState
{
    std::string error;
    MadoTheme theme;
    std::vector<MadoInputEvent> queue;
    MadoInput input;
    bool shift = false; // held right now, not when the frame's input happened
    bool alt_alone = false;

    int width = 0;
    int height = 0;
    float scale = 1.0f;
    double time = 0.0;
    double last_time = 0.0;
    double next_frame = 0.0; // when a frame is wanted; NEVER for none
    bool frame_requested = true;
    bool in_frame = false;

    std::array<MadoDrawList, MADO_LAYER_COUNT> lists;
    MadoDamage damage;
    std::vector<MadoRect> clips;
    std::vector<MadoLayerEntry> layers;
    MadoLayer input_layer = MadoLayer::WINDOW;
    MadoLayer next_input_layer = MadoLayer::WINDOW;

    std::vector<uint32_t> id_stack;
    std::vector<uint32_t> ids;             // every id of this frame, to find repeats
    std::vector<uint32_t> tab_order;       // areas Tab stops at
    std::vector<MadoAreaRect> areas;       // this frame's areas
    std::vector<MadoAreaRect> shown_areas; // the last finished frame's
    std::vector<MadoAreaRect> scrolls;     // the same for scrolling areas that can scroll
    std::vector<MadoAreaRect> shown_scrolls;
    std::vector<MadoScrollView> views;

    MadoArea last_area;
    uint32_t active = 0; // the left button went down on it and is still down
    double active_since = 0.0;
    std::array<uint32_t, MOUSE_BUTTON_COUNT> other_active = {}; // the same for other buttons
    uint32_t hot = 0;                                           // the topmost area under the mouse
    uint32_t hot_scroll = 0;
    double hot_since = 0.0;
    uint32_t focus = 0;
    bool focus_visible = false;
    bool tab_kept = false;

    MadoCursor cursor = MadoCursor::ARROW;
    bool caret_set = false;
    MadoRect caret;

    float drag_mouse = 0.0f; // where a scrollbar drag started, and the scroll position then
    double drag_position = 0.0;

    bool (*clipboard_read)(std::string& text) = nullptr;
    void (*clipboard_write)(const std::string& text) = nullptr;
};

static MadoCoreState state;

static uint32_t hash_bytes(uint32_t hash, const void* data, size_t len);
static uint32_t hash_label(const char* label);
static MadoLayer current_layer();
static MadoDrawList& current_list();
static MadoRect current_clip();
static bool add_command(MadoCommand& command);
static void add_text_command(MadoCommand& command, std::string_view text, const MadoRun* runs,
                             int run_count);
static bool other_click(uint32_t id, bool inside, MadoMouse button);
static void queue_input(const MadoInputEvent& event);
static void take_input();
static bool click_waiting();
static uint32_t find_topmost(const std::vector<MadoAreaRect>& areas, MadoLayer layer, float x,
                             float y);
static void set_bounds(MadoCommand& command);
static MadoRect command_bounds(const MadoCommand& command);
static void move_focus(bool backward);
static void scroll_bar(const char* label, MadoRect track, bool vertical, double content,
                       double shown, double& position, double& target);
static double glide(double position, double target, double step);
static int column_width(uint32_t codepoint, int column);
static MadoColor mix(MadoColor a, MadoColor b, float amount);

// ---- Starting up ----

bool mado_init(void* window)
{
    state = MadoCoreState();
    mado_widgets_reset();
    if (!mado_render_init(window, state.error))
    {
        return false;
    }
    mado_set_theme(mado_builtin_theme(0));
    return true;
}

void mado_shutdown()
{
    mado_render_shutdown();
    state = MadoCoreState();
}

const char* mado_error()
{
    return state.error.c_str();
}

void mado_set_clipboard(bool (*read)(std::string& text), void (*write)(const std::string& text))
{
    state.clipboard_read = read;
    state.clipboard_write = write;
}

// ---- Input ----

void mado_mouse_move(float x, float y)
{
    // A move straight after a move replaces it.
    MadoInputEvent event = { .type = MadoInputType::MOVE, .x = x, .y = y };
    if (!state.queue.empty() && state.queue.back().type == MadoInputType::MOVE)
    {
        state.queue.back() = event;
    }
    else
    {
        state.queue.push_back(event);
    }

    // Only a change of what's under the mouse, or a drag, is worth a frame.
    const MadoInput& input = state.input;
    bool held = input.down[0] || input.down[1] || input.down[2];
    if (held || find_topmost(state.shown_areas, state.next_input_layer, x, y) != state.hot)
    {
        mado_request_frame();
    }
}

void mado_mouse_leave()
{
    state.queue.push_back({ .type = MadoInputType::LEAVE });
    if (state.hot != 0)
    {
        mado_request_frame();
    }
}

void mado_mouse_down(MadoMouse button, int clicks)
{
    state.alt_alone = false;
    queue_input({ .type = MadoInputType::DOWN, .button = button, .clicks = clicks });
}

void mado_mouse_up(MadoMouse button)
{
    queue_input({ .type = MadoInputType::UP, .button = button });
}

void mado_mouse_wheel(float x, float y)
{
    queue_input({ .type = MadoInputType::WHEEL, .x = x, .y = y });
}

void mado_key_down(MadoKey key, int modifiers)
{
    state.shift = (modifiers & MADO_SHIFT) != 0;
    state.alt_alone = key == MadoKey::ALT;
    if (key != MadoKey::NONE && key != MadoKey::ALT)
    {
        queue_input({ .type = MadoInputType::KEY, .key = { .key = key, .modifiers = modifiers } });
    }
}

void mado_key_up(MadoKey key, int modifiers)
{
    state.shift = (modifiers & MADO_SHIFT) != 0;
    if (key == MadoKey::ALT && state.alt_alone)
    {
        state.alt_alone = false;
        queue_input({ .type = MadoInputType::ALT_TAP });
    }
}

void mado_char(uint32_t codepoint)
{
    if (codepoint >= 0x20 && codepoint != 0x7F)
    {
        queue_input({ .type = MadoInputType::KEY, .key = { .codepoint = codepoint } });
    }
}

void mado_focus_lost()
{
    state.shift = false;
    state.alt_alone = false;
    queue_input({ .type = MadoInputType::LOST });
}

// ---- Frames ----

void mado_request_frame()
{
    state.frame_requested = true;
}

void mado_request_frame_at(double time)
{
    state.next_frame = std::min(state.next_frame, time);
}

void mado_invalidate()
{
    state.damage.all = true;
    mado_request_frame();
}

MadoStats mado_stats()
{
    MadoStats stats;
    for (const MadoDrawList& list : state.lists)
    {
        stats.commands += (int)list.commands.size();
    }
    stats.areas = (int)state.shown_areas.size();
    stats.drawn = state.damage.share;
    return stats;
}

int mado_wait_ms(double now)
{
    if (state.frame_requested || state.next_frame <= now)
    {
        return 0;
    }
    if (state.next_frame == NEVER)
    {
        return -1;
    }
    // Rounded up, so the loop doesn't spin through the last part of a millisecond.
    return (int)((state.next_frame - now) * 1000.0) + 1;
}

void mado_begin_frame(int width, int height, float scale, double now)
{
    assert(!state.in_frame);
    state.in_frame = true;
    state.width = width;
    state.height = height;
    state.scale = scale;
    state.last_time = state.time;
    state.time = now;
    state.frame_requested = false;
    state.next_frame = NEVER;

    for (MadoDrawList& list : state.lists)
    {
        list.commands.clear();
        list.text.clear();
        list.runs.clear();
    }

    state.input_layer = state.next_input_layer;
    state.next_input_layer = MadoLayer::WINDOW;
    state.layers.clear();
    state.clips.clear();
    mado_push_layer(MadoLayer::WINDOW);

    state.id_stack.clear();
    state.ids.clear();
    state.tab_order.clear();
    state.areas.clear();
    state.scrolls.clear();
    state.views.clear();
    state.last_area = MadoArea();
    state.tab_kept = false;
    state.cursor = MadoCursor::ARROW;
    state.caret_set = false;

    take_input();
    if (mado_any_press())
    {
        state.focus_visible = false;
    }

    // Who has the mouse is settled once, from what the user saw: the last frame.
    const MadoInput& input = state.input;
    uint32_t hot = 0;
    state.hot_scroll = 0;
    if (input.mouse_inside)
    {
        hot = find_topmost(state.shown_areas, state.input_layer, input.mouse_x, input.mouse_y);
        state.hot_scroll =
            find_topmost(state.shown_scrolls, state.input_layer, input.mouse_x, input.mouse_y);
    }
    if (hot != state.hot)
    {
        state.hot = hot;
        state.hot_since = now;
    }
}

bool mado_end_frame()
{
    assert(state.in_frame);
    assert(state.id_stack.empty()); // a mado_push_id without its pop
    mado_widgets_end_frame();

    int backward = MADO_SHIFT;
    if (!state.tab_kept)
    {
        for (MadoEvent& event : state.input.events)
        {
            if (event.key == MadoKey::TAB && !event.consumed &&
                (event.modifiers == 0 || event.modifiers == backward))
            {
                event.consumed = true;
                move_focus(event.modifiers == backward);
            }
        }
    }

    mado_pop_layer();
    assert(state.layers.empty());

#ifndef NDEBUG
    std::sort(state.ids.begin(), state.ids.end());
    bool repeated = std::adjacent_find(state.ids.begin(), state.ids.end()) != state.ids.end();
    assert(!repeated); // two widgets with the same label: use "##" or mado_push_id
#endif

    if (!state.input.down[(size_t)MadoMouse::LEFT])
    {
        state.active = 0;
    }
    for (size_t i = 0; i < MOUSE_BUTTON_COUNT; i++)
    {
        if (!state.input.down[i])
        {
            state.other_active[i] = 0;
        }
    }
    std::swap(state.areas, state.shown_areas);
    std::swap(state.scrolls, state.shown_scrolls);

    // Something else may be under the mouse now that this frame is built.
    if (state.input.mouse_inside &&
        find_topmost(state.shown_areas, state.next_input_layer, state.input.mouse_x,
                     state.input.mouse_y) != state.hot)
    {
        mado_request_frame();
    }

    // Opening or closing a menu or dialog changes who gets input: settle it right away.
    if (state.next_input_layer != state.input_layer)
    {
        mado_request_frame();
    }

    // What was drawn before a widget reacted to a click or key may show the old state, so every
    // frame with one is followed by another.
    if (!state.input.events.empty() || click_waiting())
    {
        mado_request_frame();
    }
    state.input.pressed = {};
    state.input.released = {};
    state.input.clicks = 0;
    state.input.wheel_x = 0.0f;
    state.input.wheel_y = 0.0f;
    state.input.events.clear();
    state.input.alt_tapped = false;
    state.in_frame = false;

    mado_damage_find(state.damage, state.lists.data(), MADO_LAYER_COUNT, state.width, state.height,
                     state.theme.window, state.views);
    const MadoChange& change = state.damage.change;
    if (change.rects.empty() && change.moved_by == 0)
    {
        return true;
    }
    bool ok = mado_render_draw(state.lists.data(), MADO_LAYER_COUNT, state.width, state.height,
                               state.theme.window, change, state.error);
    state.damage.all = !ok;
    return ok;
}

bool mado_check_picture()
{
    return mado_render_check(state.lists.data(), MADO_LAYER_COUNT, state.theme.window,
                             state.error);
}

bool mado_save_png(const char* path)
{
    return mado_render_save_png(state.lists.data(), MADO_LAYER_COUNT, state.width, state.height,
                                state.theme.window, path, state.error);
}

MadoCursor mado_cursor()
{
    return state.cursor;
}

bool mado_caret(MadoRect& rect)
{
    rect = state.caret;
    return state.caret_set;
}

bool mado_popup_open()
{
    return state.next_input_layer != MadoLayer::WINDOW || mado_widgets_popup_open();
}

// ---- Layout helpers ----

float mado_px(float size)
{
    return std::floor(size * state.scale + 0.5f);
}

float mado_scale()
{
    return state.scale;
}

MadoRect mado_cut_left(MadoRect& rect, float width)
{
    width = std::clamp(width, 0.0f, std::max(0.0f, rect.width));
    MadoRect cut = { rect.x, rect.y, width, rect.height };
    rect.x += width;
    rect.width -= width;
    return cut;
}

MadoRect mado_cut_right(MadoRect& rect, float width)
{
    width = std::clamp(width, 0.0f, std::max(0.0f, rect.width));
    rect.width -= width;
    return { rect.x + rect.width, rect.y, width, rect.height };
}

MadoRect mado_cut_top(MadoRect& rect, float height)
{
    height = std::clamp(height, 0.0f, std::max(0.0f, rect.height));
    MadoRect cut = { rect.x, rect.y, rect.width, height };
    rect.y += height;
    rect.height -= height;
    return cut;
}

MadoRect mado_cut_bottom(MadoRect& rect, float height)
{
    height = std::clamp(height, 0.0f, std::max(0.0f, rect.height));
    rect.height -= height;
    return { rect.x, rect.y + rect.height, rect.width, height };
}

MadoRect mado_inset(MadoRect rect, float amount)
{
    rect.x += amount;
    rect.y += amount;
    rect.width = std::max(0.0f, rect.width - 2.0f * amount);
    rect.height = std::max(0.0f, rect.height - 2.0f * amount);
    return rect;
}

bool mado_contains(MadoRect rect, float x, float y)
{
    return x >= rect.x && y >= rect.y && x < rect.x + rect.width && y < rect.y + rect.height;
}

MadoRect mado_intersect(MadoRect a, MadoRect b)
{
    float left = std::max(a.x, b.x);
    float top = std::max(a.y, b.y);
    float right = std::min(a.x + a.width, b.x + b.width);
    float bottom = std::min(a.y + a.height, b.y + b.height);
    return { left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top) };
}

// ---- Drawing ----

void mado_fill_rect(MadoRect rect, MadoColor color)
{
    MadoCommand command = { .type = MadoCommandType::FILL_RECT, .rect = rect, .color = color };
    add_command(command);
}

void mado_fill_round_rect(MadoRect rect, float radius, MadoColor color)
{
    MadoCommand command = {
        .type = MadoCommandType::FILL_ROUND_RECT, .rect = rect, .color = color, .radius = radius
    };
    add_command(command);
}

void mado_draw_round_rect(MadoRect rect, float radius, float line_width, MadoColor color)
{
    MadoCommand command = { .type = MadoCommandType::DRAW_ROUND_RECT,
                            .rect = rect,
                            .color = color,
                            .radius = radius,
                            .line_width = line_width };
    add_command(command);
}

// A circle is a rounded square whose corners meet.
void mado_fill_circle(float x, float y, float radius, MadoColor color)
{
    mado_fill_round_rect({ x - radius, y - radius, radius * 2.0f, radius * 2.0f }, radius, color);
}

void mado_draw_circle(float x, float y, float radius, float line_width, MadoColor color)
{
    mado_draw_round_rect({ x - radius, y - radius, radius * 2.0f, radius * 2.0f }, radius,
                         line_width, color);
}

void mado_draw_line(float x1, float y1, float x2, float y2, float line_width, MadoColor color)
{
    MadoCommand command = { .type = MadoCommandType::DRAW_LINE,
                            .rect = { x1, y1, x2 - x1, y2 - y1 },
                            .color = color,
                            .line_width = line_width };
    add_command(command);
}

void mado_draw_text(std::string_view text, MadoRect rect, MadoFont font, float size,
                    MadoAlign align, MadoColor color)
{
    MadoCommand command = { .type = MadoCommandType::TEXT,
                            .rect = rect,
                            .color = color,
                            .font = font,
                            .align = align,
                            .size = size };
    add_text_command(command, text, nullptr, 0);
}

void mado_draw_mono(std::string_view text, float x, float y, float size, const MadoRun* runs,
                    int run_count, MadoColor color)
{
    MadoCommand command = { .type = MadoCommandType::MONO,
                            .rect = { x, y, 0.0f, 0.0f },
                            .color = color,
                            .font = MadoFont::MONO,
                            .size = size };
    add_text_command(command, text, runs, run_count);
}

void mado_push_clip(MadoRect rect)
{
    state.clips.push_back(mado_intersect(rect, current_clip()));
}

void mado_pop_clip()
{
    assert(state.clips.size() > state.layers.back().clip_count);
    state.clips.pop_back();
}

int mado_round_rect_later(float radius, float line_width, MadoColor color)
{
    MadoCommandType type =
        line_width > 0.0f ? MadoCommandType::DRAW_ROUND_RECT : MadoCommandType::FILL_ROUND_RECT;
    std::vector<MadoCommand>& commands = current_list().commands;
    commands.push_back({ .type = type,
                         .clip = current_clip(),
                         .color = color,
                         .radius = radius,
                         .line_width = line_width });
    return (int)commands.size() - 1;
}

void mado_patch_rect(int index, MadoRect rect)
{
    MadoCommand& command = current_list().commands[(size_t)index];
    command.rect = rect;
    set_bounds(command);
}

// ---- Text ----

float mado_text_width(std::string_view text, MadoFont font, float size)
{
    return mado_render_text_width(text, font, size);
}

float mado_text_x(std::string_view text, MadoFont font, float size, int offset)
{
    return mado_render_text_x(text, font, size, offset);
}

int mado_text_hit(std::string_view text, MadoFont font, float size, float x)
{
    return mado_render_text_hit(text, font, size, x);
}

void mado_mono_cell(float size, float& width, float& height)
{
    mado_render_mono_cell(size, width, height);
}

int mado_mono_column(std::string_view text, int offset)
{
    int column = 0;
    int i = 0;
    while (i < offset && i < (int)text.size())
    {
        column += column_width(mado_utf8_next(text, i), column);
    }
    return column;
}

int mado_mono_offset(std::string_view text, float column)
{
    int position = 0;
    int i = 0;
    while (i < (int)text.size())
    {
        int next = i;
        int width = column_width(mado_utf8_next(text, next), position);
        if (column < (float)position + (float)width * 0.5f)
        {
            return i;
        }
        position += width;
        i = next;
    }
    return i;
}

uint32_t mado_utf8_next(std::string_view text, int& offset)
{
    uint8_t first = (uint8_t)text[(size_t)offset];
    offset++;
    if (first < 0x80)
    {
        return first;
    }

    int extra = 0;
    uint32_t codepoint = 0;
    uint32_t smallest = 0;
    if ((first & 0xE0) == 0xC0)
    {
        extra = 1;
        codepoint = first & 0x1Fu;
        smallest = 0x80;
    }
    else if ((first & 0xF0) == 0xE0)
    {
        extra = 2;
        codepoint = first & 0x0Fu;
        smallest = 0x800;
    }
    else if ((first & 0xF8) == 0xF0)
    {
        extra = 3;
        codepoint = first & 0x07u;
        smallest = 0x10000;
    }
    else
    {
        return REPLACEMENT_CHARACTER;
    }

    int end = offset;
    for (int i = 0; i < extra; i++)
    {
        if (end >= (int)text.size() || ((uint8_t)text[(size_t)end] & 0xC0) != 0x80)
        {
            return REPLACEMENT_CHARACTER;
        }
        codepoint = (codepoint << 6) | ((uint8_t)text[(size_t)end] & 0x3Fu);
        end++;
    }
    if (codepoint < smallest || codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF))
    {
        return REPLACEMENT_CHARACTER;
    }
    offset = end;
    return codepoint;
}

int mado_utf8_previous(std::string_view text, int offset)
{
    if (offset <= 0)
    {
        return 0;
    }
    // Back over at most three continuation bytes, and only if they belong to one character.
    for (int start = offset - 1; start >= 0 && start >= offset - 4; start--)
    {
        if (((uint8_t)text[(size_t)start] & 0xC0) != 0x80)
        {
            int end = start;
            mado_utf8_next(text, end);
            return end == offset ? start : offset - 1;
        }
    }
    return offset - 1;
}

void mado_utf8_append(std::string& text, uint32_t codepoint)
{
    if (codepoint < 0x80)
    {
        text.push_back((char)codepoint);
    }
    else if (codepoint < 0x800)
    {
        text.push_back((char)(0xC0 | (codepoint >> 6)));
        text.push_back((char)(0x80 | (codepoint & 0x3F)));
    }
    else if (codepoint < 0x10000)
    {
        text.push_back((char)(0xE0 | (codepoint >> 12)));
        text.push_back((char)(0x80 | ((codepoint >> 6) & 0x3F)));
        text.push_back((char)(0x80 | (codepoint & 0x3F)));
    }
    else
    {
        text.push_back((char)(0xF0 | (codepoint >> 18)));
        text.push_back((char)(0x80 | ((codepoint >> 12) & 0x3F)));
        text.push_back((char)(0x80 | ((codepoint >> 6) & 0x3F)));
        text.push_back((char)(0x80 | (codepoint & 0x3F)));
    }
}

// ---- Interaction ----

void mado_push_id(int id)
{
    uint32_t parent = state.id_stack.empty() ? HASH_START : state.id_stack.back();
    state.id_stack.push_back(hash_bytes(parent, &id, sizeof(id)));
}

void mado_pop_id()
{
    state.id_stack.pop_back();
}

MadoArea mado_area(const char* label, MadoRect rect, int focus_flags)
{
    MadoArea area;
    area.id = hash_label(label);
    area.rect = rect;
    state.ids.push_back(area.id);

    const MadoInput& input = state.input;
    MadoLayer layer = current_layer();
    bool has_input = layer == state.input_layer;
    MadoRect visible = mado_intersect(rect, current_clip());
    if (visible.width > 0.0f && visible.height > 0.0f)
    {
        state.areas.push_back({ area.id, visible, layer });
    }

    bool inside = has_input && state.hot == area.id;
    area.hovered = inside && (state.active == 0 || state.active == area.id);

    if (area.hovered && input.pressed[(size_t)MadoMouse::LEFT])
    {
        state.active = area.id;
        state.active_since = state.time;
        area.pressed = true;
        area.clicks = input.clicks;
        if ((focus_flags & MADO_FOCUS_CLICK) != 0)
        {
            state.focus = area.id;
        }
    }
    area.right_clicked = other_click(area.id, inside, MadoMouse::RIGHT);
    area.middle_clicked = other_click(area.id, inside, MadoMouse::MIDDLE);
    if (inside && input.pressed[(size_t)MadoMouse::RIGHT] && (focus_flags & MADO_FOCUS_CLICK) != 0)
    {
        state.focus = area.id;
    }

    area.held = state.active == area.id && input.down[(size_t)MadoMouse::LEFT];
    area.held_time = area.held ? state.time - state.active_since : 0.0;
    area.clicked = inside && state.active == area.id && input.released[(size_t)MadoMouse::LEFT];

    if (has_input && focus_flags != 0)
    {
        if ((focus_flags & MADO_FOCUS_TAB) != 0)
        {
            state.tab_order.push_back(area.id);
        }
        area.focused = state.focus == area.id;
    }

    state.last_area = area;
    return area;
}

void mado_set_focus(uint32_t id)
{
    if (state.focus != id)
    {
        state.focus = id;
        mado_request_frame();
    }
}

void mado_keep_tab()
{
    state.tab_kept = true;
}

bool mado_take_key(MadoKey key, int modifiers)
{
    int count = mado_event_count();
    for (int i = 0; i < count; i++)
    {
        MadoEvent& event = mado_event(i);
        if (!event.consumed && event.key == key && event.modifiers == modifiers)
        {
            event.consumed = true;
            return true;
        }
    }
    return false;
}

int mado_event_count()
{
    return current_layer() == state.input_layer ? (int)state.input.events.size() : 0;
}

MadoEvent& mado_event(int index)
{
    return state.input.events[(size_t)index];
}

float mado_mouse_x()
{
    return state.input.mouse_x;
}

float mado_mouse_y()
{
    return state.input.mouse_y;
}

bool mado_shift_held()
{
    return state.shift;
}

void mado_set_cursor(MadoCursor cursor)
{
    state.cursor = cursor;
}

void mado_set_caret(MadoRect rect)
{
    state.caret_set = true;
    state.caret = rect;
}

double mado_time()
{
    return state.time;
}

// ---- Scrolling ----

void mado_scroll_begin(const char* label, MadoRect rect, double content_width,
                       double content_height, MadoScroll& scroll, MadoRect& view)
{
    float bar = mado_px(SCROLLBAR_SIZE);
    view = rect;
    // Each bar takes room the other direction may then be short of.
    bool vertical = content_height > rect.height;
    bool horizontal = content_width > rect.width - (vertical ? bar : 0.0f);
    vertical = vertical || (horizontal && content_height > rect.height - bar);
    MadoRect bottom = horizontal ? mado_cut_bottom(view, bar) : MadoRect();
    MadoRect side = vertical ? mado_cut_right(view, bar) : MadoRect();
    bottom.width = view.width;

    const MadoInput& input = state.input;
    std::string name = label;
    uint32_t id = hash_label((name + "##scroll").c_str());
    if (vertical || horizontal)
    {
        state.scrolls.push_back({ id, mado_intersect(rect, current_clip()), current_layer() });
    }
    if (state.hot_scroll == id)
    {
        bool sideways = state.shift && input.wheel_x == 0.0f;
        float wheel_x = sideways ? -input.wheel_y : input.wheel_x;
        float wheel_y = sideways ? 0.0f : input.wheel_y;
        scroll.target_x += wheel_x * mado_px(WHEEL_STEP);
        scroll.target_y -= wheel_y * mado_px(WHEEL_STEP);
    }

    // Whole pixels everywhere, so a glide ends exactly on its target.
    double most_x = std::ceil(std::max(0.0, content_width - view.width));
    double most_y = std::ceil(std::max(0.0, content_height - view.height));
    scroll.target_x = std::clamp(std::floor(scroll.target_x + 0.5), 0.0, most_x);
    scroll.target_y = std::clamp(std::floor(scroll.target_y + 0.5), 0.0, most_y);

    double seconds = std::min(state.time - state.last_time, LONGEST_STEP);
    double step = 1.0 - std::exp(-seconds * SCROLL_SPEED);
    scroll.x = std::clamp(glide(scroll.x, scroll.target_x, step), 0.0, most_x);
    scroll.y = std::clamp(glide(scroll.y, scroll.target_y, step), 0.0, most_y);

    if (vertical)
    {
        scroll_bar((name + "##vertical").c_str(), side, true, content_height, view.height,
                   scroll.y, scroll.target_y);
    }
    if (horizontal)
    {
        scroll_bar((name + "##horizontal").c_str(), bottom, false, content_width, view.width,
                   scroll.x, scroll.target_x);
    }
    if (scroll.x != scroll.target_x || scroll.y != scroll.target_y)
    {
        mado_request_frame();
    }
    mado_push_clip(view);

    // Its pixels can be moved if it covers whole ones and nothing else cuts it off.
    MadoRect clip = current_clip();
    bool whole = view.x == std::floor(view.x) && view.y == std::floor(view.y) &&
                 view.width == std::floor(view.width) && view.height == std::floor(view.height);
    bool complete = clip.x == view.x && clip.y == view.y && clip.width == view.width &&
                    clip.height == view.height;
    if (whole && complete && view.width > 0.0f && view.height > 0.0f)
    {
        state.views.push_back({ id, view, scroll.x, scroll.y });
    }
}

void mado_scroll_end()
{
    mado_pop_clip();
}

void mado_rows_in_view(MadoRect view, const MadoScroll& scroll, float row_height, int count,
                       int& first, int& last)
{
    first = std::clamp((int)(scroll.y / row_height), 0, count);
    double bottom = std::ceil((scroll.y + view.height) / row_height);
    last = std::clamp((int)bottom, first, count);
}

MadoRect mado_row_rect(MadoRect view, const MadoScroll& scroll, float row_height, int row)
{
    return { view.x - (float)scroll.x, view.y + (float)((double)row * row_height - scroll.y),
             view.width + (float)scroll.x, row_height };
}

// ---- Theme ----

void mado_set_theme(const MadoTheme& theme)
{
    state.theme = theme;
    mado_render_set_ui_font(theme.ui_font);
    mado_invalidate(); // the same text in another font
}

const MadoTheme& mado_theme()
{
    return state.theme;
}

// ---- Internal ----

void mado_push_layer(MadoLayer layer)
{
    state.layers.push_back({ layer, state.clips.size() });
    state.clips.push_back({ 0.0f, 0.0f, (float)state.width, (float)state.height });
}

void mado_pop_layer()
{
    // Anything beyond the layer's own clip is a mado_push_clip without its pop.
    assert(state.clips.size() == state.layers.back().clip_count + 1);
    state.clips.resize(state.layers.back().clip_count);
    state.layers.pop_back();
}

void mado_hold_input(MadoLayer layer)
{
    state.next_input_layer = std::max(state.next_input_layer, layer);
}

MadoLayer mado_input_layer()
{
    return state.input_layer;
}

MadoLayer mado_building_layer()
{
    return current_layer();
}

bool mado_watch_rect(uint32_t id, MadoRect rect)
{
    state.areas.push_back({ id, rect, state.input_layer });
    return state.hot == id;
}

double mado_take_wheel(const char* label, MadoRect rect)
{
    uint32_t id = hash_label(label);
    state.scrolls.push_back({ id, mado_intersect(rect, current_clip()), current_layer() });
    if (state.hot_scroll != id)
    {
        return 0.0;
    }
    return ((double)state.input.wheel_x - (double)state.input.wheel_y) * mado_px(WHEEL_STEP);
}

uint32_t mado_focused()
{
    return state.focus;
}

uint32_t mado_id(const char* label)
{
    return hash_label(label);
}

std::string_view mado_label_text(const char* label)
{
    std::string_view text = label;
    return text.substr(0, text.find("##"));
}

bool mado_any_press()
{
    const MadoInput& input = state.input;
    return input.pressed[0] || input.pressed[1] || input.pressed[2];
}

const MadoArea& mado_last_area()
{
    return state.last_area;
}

double mado_hover_time(uint32_t id)
{
    return id != 0 && id == state.hot ? state.time - state.hot_since : 0.0;
}

bool mado_focus_visible()
{
    return state.focus_visible;
}

bool mado_alt_tapped()
{
    return state.input.alt_tapped;
}

int mado_frame_width()
{
    return state.width;
}

int mado_frame_height()
{
    return state.height;
}

bool mado_clipboard_read(std::string& text)
{
    return state.clipboard_read != nullptr && state.clipboard_read(text);
}

void mado_clipboard_write(const std::string& text)
{
    if (state.clipboard_write != nullptr)
    {
        state.clipboard_write(text);
    }
}

// ---- Private ----

static uint32_t hash_bytes(uint32_t hash, const void* data, size_t len)
{
    const uint8_t* bytes = (const uint8_t*)data;
    for (size_t i = 0; i < len; i++)
    {
        hash = (hash ^ bytes[i]) * HASH_PRIME;
    }
    return hash;
}

static uint32_t hash_label(const char* label)
{
    uint32_t parent = state.id_stack.empty() ? HASH_START : state.id_stack.back();
    std::string_view text = label;
    uint32_t hash = hash_bytes(parent, text.data(), text.size());
    return hash != 0 ? hash : 1; // 0 means no widget
}

static MadoLayer current_layer()
{
    return state.layers.back().layer;
}

static MadoDrawList& current_list()
{
    return state.lists[(size_t)current_layer()];
}

static MadoRect current_clip()
{
    return state.clips.back();
}

// Leaves out what can't be seen, and returns false for it.
static bool add_command(MadoCommand& command)
{
    command.clip = current_clip();
    set_bounds(command);
    if (command.bounds.width <= 0.0f || command.bounds.height <= 0.0f)
    {
        return false;
    }
    current_list().commands.push_back(command);
    return true;
}

static void set_bounds(MadoCommand& command)
{
    MadoRect all = command_bounds(command);
    if (all.width <= 0.0f || all.height <= 0.0f)
    {
        command.bounds = {};
        return;
    }
    // Smooth edges reach into the pixel next door, but never past the clip.
    all = mado_inset(all, -1.0f);
    command.bounds = mado_intersect(all, command.clip);
    command.cut = command.bounds.width < all.width || command.bounds.height < all.height;
}

// Everything a command can draw on, on the generous side for text: letters reach outside their
// line, and nobody has measured it yet.
static MadoRect command_bounds(const MadoCommand& command)
{
    constexpr float REACH_ACROSS = 0.5f; // in font sizes
    constexpr float REACH_DOWN = 2.0f;
    constexpr float FAR_RIGHT = 1e6f;
    const MadoRect& rect = command.rect;
    float across = command.size * REACH_ACROSS;
    float down = command.size * REACH_DOWN;
    float line = command.line_width;
    switch (command.type)
    {
        case MadoCommandType::FILL_RECT:
        case MadoCommandType::FILL_ROUND_RECT:
            return rect;

        case MadoCommandType::DRAW_ROUND_RECT:
            return mado_inset(rect, -line);

        case MadoCommandType::DRAW_LINE:
        {
            MadoRect box = { std::min(rect.x, rect.x + rect.width),
                             std::min(rect.y, rect.y + rect.height), std::fabs(rect.width),
                             std::fabs(rect.height) };
            return mado_inset(box, -line);
        }

        case MadoCommandType::TEXT:
        {
            float middle = rect.y + rect.height * 0.5f;
            return { rect.x - across, middle - down, rect.width + across * 2.0f, down * 2.0f };
        }

        case MadoCommandType::MONO:
            return { rect.x - across, rect.y - across, FAR_RIGHT, down + across * 2.0f };
    }
    return rect;
}

static void add_text_command(MadoCommand& command, std::string_view text, const MadoRun* runs,
                             int run_count)
{
    if (text.empty() || !add_command(command))
    {
        return;
    }
    MadoDrawList& list = current_list();
    MadoCommand& added = list.commands.back();
    added.text_start = (int)list.text.size();
    added.text_len = (int)text.size();
    added.run_start = (int)list.runs.size();
    added.run_count = run_count;
    list.text.append(text);
    list.runs.insert(list.runs.end(), runs, runs + run_count);
}

// Whether a button went down or up since the last frame.
static bool click_waiting()
{
    for (size_t i = 0; i < MOUSE_BUTTON_COUNT; i++)
    {
        if (state.input.pressed[i] || state.input.released[i])
        {
            return true;
        }
    }
    return false;
}

// Follows a press and release of the right or middle button. Returns true when it is a click.
static bool other_click(uint32_t id, bool inside, MadoMouse button)
{
    uint32_t& active = state.other_active[(size_t)button];
    if (inside && state.input.pressed[(size_t)button])
    {
        active = id;
    }
    return inside && active == id && state.input.released[(size_t)button];
}

static void queue_input(const MadoInputEvent& event)
{
    state.queue.push_back(event);
    mado_request_frame();
}

// Gives this frame as much of the waiting input as it can tell apart. A frame has one mouse
// position and one press and release per button, and doesn't know whether a click or a key came
// first; what goes past that waits for the next frame.
static void take_input()
{
    MadoInput& input = state.input;
    bool clicked = false;
    bool let_go = false;
    bool typed = false;
    bool moved_on = false;
    size_t taken = 0;
    for (const MadoInputEvent& event : state.queue)
    {
        bool is_button = event.type == MadoInputType::DOWN || event.type == MadoInputType::UP;
        bool is_key = event.type == MadoInputType::KEY || event.type == MadoInputType::ALT_TAP;
        bool release = event.type == MadoInputType::UP;
        bool wait = is_button ? typed || let_go || (clicked && !release) : clicked;
        wait = wait || (event.type == MadoInputType::LOST && typed) || (is_key && moved_on);
        if (wait)
        {
            break;
        }
        clicked = clicked || is_button;
        let_go = let_go || release;
        typed = typed || is_key;
        // These can move the keyboard somewhere else, and what is typed next belongs there.
        MadoKey key = event.key.key;
        moved_on = moved_on || (is_key && (key == MadoKey::TAB || key == MadoKey::ENTER ||
                                           key == MadoKey::ESCAPE || key >= MadoKey::F1 ||
                                           (event.key.modifiers & (MADO_CTRL | MADO_ALT)) != 0 ||
                                           event.type == MadoInputType::ALT_TAP));
        taken++;

        switch (event.type)
        {
            case MadoInputType::MOVE:
                input.mouse_x = event.x;
                input.mouse_y = event.y;
                input.mouse_inside = true;
                break;

            case MadoInputType::LEAVE:
                input.mouse_inside = false;
                break;

            case MadoInputType::DOWN:
                input.down[(size_t)event.button] = true;
                input.pressed[(size_t)event.button] = true;
                input.clicks = event.clicks;
                break;

            case MadoInputType::UP:
                // Only if the press was seen: one on another window can end over this one.
                input.released[(size_t)event.button] = input.down[(size_t)event.button];
                input.down[(size_t)event.button] = false;
                break;

            case MadoInputType::WHEEL:
                input.wheel_x += event.x;
                input.wheel_y += event.y;
                break;

            case MadoInputType::KEY:
                input.events.push_back(event.key);
                break;

            case MadoInputType::ALT_TAP:
                input.alt_tapped = true;
                break;

            case MadoInputType::LOST:
                input.down = {};
                state.active = 0;
                state.other_active = {};
                break;
        }
    }
    state.queue.erase(state.queue.begin(), state.queue.begin() + (ptrdiff_t)taken);
    if (!state.queue.empty())
    {
        mado_request_frame();
    }
}

// The last made area at a point, which is the one drawn on top. 0 if there is none.
static uint32_t find_topmost(const std::vector<MadoAreaRect>& areas, MadoLayer layer, float x,
                             float y)
{
    for (size_t i = areas.size(); i > 0; i--)
    {
        const MadoAreaRect& area = areas[i - 1];
        if (area.layer == layer && mado_contains(area.rect, x, y))
        {
            return area.id;
        }
    }
    return 0;
}

static void move_focus(bool backward)
{
    int count = (int)state.tab_order.size();
    if (count == 0)
    {
        return;
    }
    auto found = std::find(state.tab_order.begin(), state.tab_order.end(), state.focus);
    int index = backward ? count - 1 : 0;
    if (found != state.tab_order.end())
    {
        int current = (int)(found - state.tab_order.begin());
        index = (current + (backward ? count - 1 : 1)) % count;
    }
    state.focus = state.tab_order[(size_t)index];
    state.focus_visible = true;
    mado_request_frame();
}

static void scroll_bar(const char* label, MadoRect track, bool vertical, double content,
                       double shown, double& position, double& target)
{
    MadoArea area = mado_area(label, track, 0);
    float length = vertical ? track.height : track.width;
    float start = vertical ? track.y : track.x;
    float mouse = (vertical ? state.input.mouse_y : state.input.mouse_x) - start;
    double most = content - shown;
    float thumb = std::min(
        length, std::max(mado_px(SCROLLBAR_MIN_THUMB), (float)(length * shown / content)));
    float room = std::max(1.0f, length - thumb);
    float thumb_start = (float)(position / most * room);

    if (area.pressed)
    {
        if (mouse < thumb_start || mouse >= thumb_start + thumb)
        {
            // Beside the thumb: jump there, with the thumb's middle under the mouse.
            double wanted = std::floor((mouse - thumb * 0.5f) / room * most + 0.5);
            position = std::clamp(wanted, 0.0, most);
        }
        target = position;
        state.drag_mouse = mouse;
        state.drag_position = position;
    }
    else if (area.held)
    {
        // By how far the mouse has moved, so that just pressing the thumb moves nothing.
        double moved = (mouse - state.drag_mouse) / room * most;
        target = std::clamp(std::floor(state.drag_position + moved + 0.5), 0.0, most);
        position = target;
    }
    thumb_start = (float)(position / most * room);

    float padding = mado_px(SCROLLBAR_PADDING);
    MadoRect rect = vertical ? MadoRect{ track.x, track.y + thumb_start, track.width, thumb }
                             : MadoRect{ track.x + thumb_start, track.y, thumb, track.height };
    rect = mado_inset(rect, padding);
    constexpr float REST_MIX = 0.3f; // dev-standards themes/matsuri.md
    MadoColor color = mix(state.theme.border, state.theme.text_disabled, REST_MIX);
    if (area.held)
    {
        color = state.theme.accent;
    }
    else if (area.hovered)
    {
        color = state.theme.text_disabled;
    }
    mado_fill_round_rect(rect, std::min(rect.width, rect.height) * 0.5f, color);
}

// Moves position towards target, always by whole pixels so text stays sharp.
static double glide(double position, double target, double step)
{
    double distance = target - position;
    double move = distance * step;
    if (std::fabs(distance) < 1.0)
    {
        return target;
    }
    if (std::fabs(move) < 1.0)
    {
        move = distance > 0.0 ? 1.0 : -1.0;
    }
    return std::floor(position + move + 0.5);
}

static int column_width(uint32_t codepoint, int column)
{
    if (codepoint == '\t')
    {
        return MADO_TAB_COLUMNS - column % MADO_TAB_COLUMNS;
    }
    // East Asian wide and fullwidth blocks, and emoji.
    bool wide = (codepoint >= 0x1100 && codepoint <= 0x115F) ||
                (codepoint >= 0x2E80 && codepoint <= 0xA4CF) ||
                (codepoint >= 0xAC00 && codepoint <= 0xD7A3) ||
                (codepoint >= 0xF900 && codepoint <= 0xFAFF) ||
                (codepoint >= 0xFE30 && codepoint <= 0xFE6F) ||
                (codepoint >= 0xFF00 && codepoint <= 0xFF60) ||
                (codepoint >= 0xFFE0 && codepoint <= 0xFFE6) ||
                (codepoint >= 0x1F300 && codepoint <= 0x1FAFF) ||
                (codepoint >= 0x20000 && codepoint <= 0x3FFFD);
    return wide ? 2 : 1;
}

static MadoColor mix(MadoColor a, MadoColor b, float amount)
{
    return { (uint8_t)((float)a.r + ((float)b.r - (float)a.r) * amount),
             (uint8_t)((float)a.g + ((float)b.g - (float)a.g) * amount),
             (uint8_t)((float)a.b + ((float)b.b - (float)a.b) * amount), 255 };
}
