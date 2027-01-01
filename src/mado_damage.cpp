#include "mado_damage.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

constexpr int CELL_SIZE = 64;
// With more pieces than this, one piece around all of them is less work.
constexpr size_t MOST_RECTS = 24;
// Moving pixels costs by the area, drawing mostly by the letters. Measured, drawing a letter
// takes as long as moving about this many pixels.
constexpr float PIXELS_PER_LETTER = 1000.0f;
constexpr uint64_t HASH_START = 14695981039346656037ull;
constexpr uint64_t HASH_MULTIPLIER = 0x9E3779B97F4A7C15ull;

static uint64_t mix(uint64_t hash, uint64_t value);
static uint64_t mix_bytes(uint64_t hash, const char* bytes, size_t len);
static uint64_t mix_rect(uint64_t hash, const MadoRect& rect);
static uint64_t mix_floats(uint64_t hash, float a, float b);
static uint64_t mix_double(uint64_t hash, double value);
static uint64_t hash_command(const MadoCommand& command, const MadoDrawList& list);
static uint64_t hash_look(const MadoCommand& command, const MadoDrawList& list);
static uint64_t pack_color(MadoColor color);
static void find_moved(MadoDamage& damage, const MadoDrawList* layers, int layer_count,
                       const std::vector<MadoScrollView>& views);
static bool worth_moving(const MadoDrawList* layers, int layer_count, MadoRect area);
static void hash_rows(MadoDamage& damage, const MadoDrawList* layers, int layer_count,
                      const MadoScrollView& view);
static bool same_rect(const MadoRect& a, const MadoRect& b);
static bool cell_changed(const MadoDamage& damage, int x, int y);
static void collect_rects(MadoDamage& damage);
static void collect_rows(MadoDamage& damage);
static MadoRect cell_rect(const MadoDamage& damage, int left, int top, int right, int bottom);

void mado_damage_find(MadoDamage& damage, const MadoDrawList* layers, int layer_count, int width,
                      int height, MadoColor background, const std::vector<MadoScrollView>& views)
{
    if (damage.width != width || damage.height != height)
    {
        damage.width = width;
        damage.height = height;
        damage.columns = (width + CELL_SIZE - 1) / CELL_SIZE;
        damage.lines = (height + CELL_SIZE - 1) / CELL_SIZE;
        damage.all = true;
    }
    std::swap(damage.cells, damage.cells_before);
    damage.cells.assign((size_t)(damage.columns * damage.lines),
                        mix(HASH_START, pack_color(background)));

    for (int i = 0; i < layer_count; i++)
    {
        for (const MadoCommand& command : layers[i].commands)
        {
            const MadoRect& bounds = command.bounds;
            int left = std::max(0, (int)std::floor(bounds.x) / CELL_SIZE);
            int top = std::max(0, (int)std::floor(bounds.y) / CELL_SIZE);
            int right = std::min(damage.columns - 1,
                                 ((int)std::ceil(bounds.x + bounds.width) - 1) / CELL_SIZE);
            int bottom = std::min(damage.lines - 1,
                                  ((int)std::ceil(bounds.y + bounds.height) - 1) / CELL_SIZE);
            uint64_t hash = hash_command(command, layers[i]);
            for (int y = top; y <= bottom; y++)
            {
                uint64_t* row = &damage.cells[(size_t)(y * damage.columns)];
                for (int x = left; x <= right; x++)
                {
                    row[x] = mix(row[x], hash);
                }
            }
        }
    }

    damage.change = MadoChange();
    bool all = damage.all;
    find_moved(damage, layers, layer_count, views);
    if (all)
    {
        damage.change = MadoChange();
        damage.change.rects.push_back({ 0.0f, 0.0f, (float)width, (float)height });
    }
    else
    {
        collect_rects(damage);
        collect_rows(damage);
    }
    damage.all = false;

    float area = 0.0f;
    for (const MadoRect& rect : damage.change.rects)
    {
        area += rect.width * rect.height;
    }
    damage.share = area / ((float)width * (float)height);
}

// Finds an area that only scrolled up or down since the last frame, and whether its pixels can
// be moved.
static void find_moved(MadoDamage& damage, const MadoDrawList* layers, int layer_count,
                       const std::vector<MadoScrollView>& views)
{
    uint32_t moving_before = damage.moving;
    std::swap(damage.rows_now, damage.rows_before);
    damage.moving = 0;
    for (const MadoScrollView& view : views)
    {
        const MadoScrollView* before = nullptr;
        for (const MadoScrollView& entry : damage.views_before)
        {
            before = entry.id == view.id ? &entry : before;
        }
        if (before == nullptr || before->y == view.y || before->x != view.x ||
            !same_rect(before->rect, view.rect))
        {
            continue;
        }

        // One area at a time is enough: there is one mouse wheel.
        if (!worth_moving(layers, layer_count, view.rect))
        {
            break;
        }
        damage.moving = view.id;
        hash_rows(damage, layers, layer_count, view);
        double by = view.y - before->y;
        if (moving_before == view.id && std::fabs(by) < view.rect.height)
        {
            damage.change.moved = view.rect;
            damage.change.moved_by = (int)by;
        }
        break;
    }
    damage.views_before = views;
}

static bool worth_moving(const MadoDrawList* layers, int layer_count, MadoRect area)
{
    float letters = 0.0f;
    for (int i = 0; i < layer_count; i++)
    {
        for (const MadoCommand& command : layers[i].commands)
        {
            MadoRect part = mado_intersect(command.bounds, area);
            if (command.text_len > 0 && part.width > 0.0f && part.height > 0.0f)
            {
                // A long line counts only as far as it can be seen.
                constexpr float LETTER_WIDTH = 0.5f; // in font sizes
                float room = part.width / (command.size * LETTER_WIDTH);
                letters += std::min((float)command.text_len, room);
            }
        }
    }
    return letters * PIXELS_PER_LETTER > area.width * area.height;
}

static void hash_rows(MadoDamage& damage, const MadoDrawList* layers, int layer_count,
                      const MadoScrollView& view)
{
    const MadoRect& area = view.rect;
    int height = (int)area.height;
    double to_content = view.y - area.y;
    damage.rows_now.assign((size_t)height, HASH_START);
    for (int i = 0; i < layer_count; i++)
    {
        for (const MadoCommand& command : layers[i].commands)
        {
            const MadoRect& bounds = command.bounds;
            MadoRect part = mado_intersect(bounds, area);
            if (part.width <= 0.0f || part.height <= 0.0f)
            {
                continue;
            }

            uint64_t hash = hash_look(command, layers[i]);
            bool backdrop = command.type == MadoCommandType::FILL_RECT &&
                            same_rect(mado_intersect(bounds, area), area);
            if (!backdrop)
            {
                // Places are counted from the top of the content. Anything that doesn't scroll
                // with it gets another number in every frame, and so is drawn.
                const MadoRect& clip = command.clip;
                hash = mix_floats(hash, command.rect.x, command.rect.width);
                hash = mix_floats(hash, command.rect.height, 0.0f);
                hash = mix_double(hash, command.rect.y + to_content);
                if (!same_rect(clip, area))
                {
                    hash = mix_floats(hash, clip.x, clip.width);
                    hash = mix_double(hash, clip.y + to_content);
                    hash = mix_double(hash, clip.y + clip.height + to_content);
                }
            }
            int top = std::max(0, (int)std::floor(part.y - area.y));
            int bottom = std::min(height, (int)std::ceil(part.y + part.height - area.y));
            for (int y = top; y < bottom; y++)
            {
                damage.rows_now[(size_t)y] = mix(damage.rows_now[(size_t)y], hash);
            }
        }
    }
}

// The rows of the moved area that aren't what they should be after moving.
static void collect_rows(MadoDamage& damage)
{
    const MadoRect& area = damage.change.moved;
    int by = damage.change.moved_by;
    int height = (int)area.height;
    int start = -1;
    for (int y = 0; by != 0 && y <= height; y++)
    {
        int from = y + by;
        bool right =
            y == height || (from >= 0 && from < height &&
                            damage.rows_now[(size_t)y] == damage.rows_before[(size_t)from]);
        if (!right && start < 0)
        {
            start = y;
        }
        else if (right && start >= 0)
        {
            damage.change.rects.push_back(
                { area.x, area.y + (float)start, area.width, (float)(y - start) });
            start = -1;
        }
    }
}

static bool same_rect(const MadoRect& a, const MadoRect& b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static bool cell_changed(const MadoDamage& damage, int x, int y)
{
    size_t index = (size_t)(y * damage.columns + x);
    if (damage.cells[index] == damage.cells_before[index])
    {
        return false;
    }
    // Cells completely inside a moved area are judged by its rows instead.
    MadoRect cell = cell_rect(damage, x, y, x + 1, y + 1);
    return damage.change.moved_by == 0 ||
           !same_rect(mado_intersect(cell, damage.change.moved), cell);
}

// Changed cells next to each other become one rectangle, and the same stretch in the row below
// makes it taller.
static void collect_rects(MadoDamage& damage)
{
    int least_x = damage.columns;
    int most_x = 0;
    int least_y = damage.lines;
    int most_y = 0;
    for (int y = 0; y < damage.lines; y++)
    {
        int x = 0;
        while (x < damage.columns)
        {
            if (!cell_changed(damage, x, y))
            {
                x++;
                continue;
            }
            int start = x;
            while (x < damage.columns && cell_changed(damage, x, y))
            {
                x++;
            }
            least_x = std::min(least_x, start);
            most_x = std::max(most_x, x);
            least_y = std::min(least_y, y);
            most_y = std::max(most_y, y + 1);

            MadoRect rect = cell_rect(damage, start, y, x, y + 1);
            bool joined = false;
            for (MadoRect& above : damage.change.rects)
            {
                if (above.x == rect.x && above.width == rect.width &&
                    above.y + above.height == rect.y)
                {
                    above.height += rect.height;
                    joined = true;
                    break;
                }
            }
            if (!joined)
            {
                damage.change.rects.push_back(rect);
            }
        }
    }
    if (damage.change.rects.size() > MOST_RECTS)
    {
        damage.change.rects.clear();
        damage.change.rects.push_back(cell_rect(damage, least_x, least_y, most_x, most_y));
    }
}

// The pixels of a block of cells; the last row and column are cut off by the window's edge.
static MadoRect cell_rect(const MadoDamage& damage, int left, int top, int right, int bottom)
{
    int x = left * CELL_SIZE;
    int y = top * CELL_SIZE;
    return { (float)x, (float)y, (float)(std::min(right * CELL_SIZE, damage.width) - x),
             (float)(std::min(bottom * CELL_SIZE, damage.height) - y) };
}

// Everything that decides how a command looks.
static uint64_t hash_command(const MadoCommand& command, const MadoDrawList& list)
{
    uint64_t hash = mix_rect(hash_look(command, list), command.rect);
    return mix_rect(hash, command.clip);
}

// The same without where it is.
static uint64_t hash_look(const MadoCommand& command, const MadoDrawList& list)
{
    uint64_t kind = (uint64_t)command.type | (uint64_t)command.font << 8 |
                    (uint64_t)command.align << 16 | pack_color(command.color) << 32;
    uint64_t hash = mix_floats(mix(HASH_START, kind), command.radius, command.line_width);
    if (command.text_len > 0)
    {
        hash = mix_floats(hash, command.size, 0.0f);
        hash = mix_bytes(hash, list.text.data() + command.text_start, (size_t)command.text_len);
    }
    for (int i = 0; i < command.run_count; i++)
    {
        const MadoRun& run = list.runs[(size_t)(command.run_start + i)];
        hash = mix(hash, (uint64_t)(uint32_t)run.start << 32 | (uint32_t)run.len);
        hash = mix(hash, pack_color(run.color));
    }
    return hash;
}

static uint64_t mix(uint64_t hash, uint64_t value)
{
    hash = (hash ^ value) * HASH_MULTIPLIER;
    return hash ^ (hash >> 32);
}

static uint64_t mix_bytes(uint64_t hash, const char* bytes, size_t len)
{
    hash = mix(hash, len);
    while (len > 0)
    {
        uint64_t part = 0;
        size_t count = std::min(len, sizeof(part));
        memcpy(&part, bytes, count);
        hash = mix(hash, part);
        bytes += count;
        len -= count;
    }
    return hash;
}

static uint64_t mix_rect(uint64_t hash, const MadoRect& rect)
{
    return mix_floats(mix_floats(hash, rect.x, rect.y), rect.width, rect.height);
}

static uint64_t mix_floats(uint64_t hash, float a, float b)
{
    uint32_t bits[2] = {};
    memcpy(&bits[0], &a, sizeof(a));
    memcpy(&bits[1], &b, sizeof(b));
    return mix(hash, (uint64_t)bits[0] << 32 | bits[1]);
}

static uint64_t mix_double(uint64_t hash, double value)
{
    uint64_t bits = 0;
    memcpy(&bits, &value, sizeof(value));
    return mix(hash, bits);
}

static uint64_t pack_color(MadoColor color)
{
    return (uint64_t)color.r << 24 | (uint64_t)color.g << 16 | (uint64_t)color.b << 8 | color.a;
}
