#include "demo/demo_text.hpp"

#include <algorithm>
#include <cmath>

constexpr int SAMPLE_COPIES = 2100;
constexpr double CARET_BLINK = 0.53; // seconds on, then off
constexpr int CARET_MARGIN = 2;      // lines kept visible above and below the caret
constexpr float PADDING = 12.0f;
constexpr int TAB_SPACES = 4;

static constexpr const char* SAMPLE =
    "The summer festival\n"
    "\n"
    "By six in the evening the street was already full. Paper lanterns hung between the houses,\n"
    "red and gold, and somebody was testing a drum behind the shrine. Children ran past with\n"
    "wooden sandals clacking, holding goldfish in little bags of water.\n"
    "\n"
    "The food stalls opened one by one. Grilled corn, sweet bean cakes, shaved ice in colours "
    "that\n"
    "don't exist in nature. An old man had sold the same paper fans from the same corner for "
    "forty\n"
    "years, and he still waved to everybody who walked by. 夏祭り\n"
    "\n"
    "When the first firework went up, the whole street stopped and looked at the sky.\n"
    "\n";

static std::vector<MadoRun> runs; // of the line being drawn; reused

static void set_text(TextView& view, const std::string& text);
static void find_matches(const std::string& line, const std::string& find, MadoColor color);
static void handle_keys(TextView& view, int page);
static void insert_text(TextView& view, const std::string& text);
static void split_line(TextView& view);
static void delete_backward(TextView& view);
static void move_caret(TextView& view, MadoKey key, int page);
static void reveal_caret(TextView& view, MadoRect shown, float cell_width, float cell_height);

void text_view_load_sample(TextView& view)
{
    std::string text;
    for (int i = 0; i < SAMPLE_COPIES; i++)
    {
        text += SAMPLE;
    }
    set_text(view, text);
}

void text_view_frame(TextView& view, const char* label, MadoRect rect, const std::string& find)
{
    const MadoTheme& theme = mado_theme();
    float size = mado_px(theme.mono_size);
    float cell_width = 0.0f;
    float cell_height = 0.0f;
    mado_mono_cell(size, cell_width, cell_height);

    mado_fill_rect(rect, theme.panel);
    mado_cut_left(rect, mado_px(PADDING));

    std::string name = label;
    MadoRect shown;
    double content_width = (double)(view.widest + 1) * cell_width;
    double content_height = (double)view.lines.size() * cell_height;
    mado_scroll_begin(label, rect, content_width, content_height, view.scroll, shown);

    MadoArea area = mado_area((name + "##text").c_str(), shown, MADO_FOCUS_TAB | MADO_FOCUS_CLICK);
    if (area.hovered)
    {
        mado_set_cursor(MadoCursor::TEXT);
    }
    if (area.pressed)
    {
        int line = (int)((mado_mouse_y() - shown.y + view.scroll.y) / cell_height);
        view.caret_line = std::clamp(line, 0, (int)view.lines.size() - 1);
        float column = (float)((mado_mouse_x() - shown.x + view.scroll.x) / cell_width);
        view.caret_offset = mado_mono_offset(view.lines[(size_t)view.caret_line], column);
        view.caret_moved = mado_time();
    }
    if (area.focused)
    {
        mado_keep_tab();
        int line = view.caret_line;
        int offset = view.caret_offset;
        handle_keys(view, std::max(1, (int)(shown.height / cell_height) - 1));
        if (line != view.caret_line || offset != view.caret_offset)
        {
            view.caret_moved = mado_time();
            reveal_caret(view, shown, cell_width, cell_height);
            mado_request_frame();
        }
    }

    int first = 0;
    int last = 0;
    mado_rows_in_view(shown, view.scroll, cell_height, (int)view.lines.size(), first, last);
    float x = shown.x - (float)view.scroll.x;
    for (int i = first; i < last; i++)
    {
        float y = mado_row_rect(shown, view.scroll, cell_height, i).y;
        const std::string& line = view.lines[(size_t)i];
        find_matches(line, find, theme.accent);
        mado_draw_mono(line, x, y, size, runs.data(), (int)runs.size(), theme.text);
    }

    if (area.focused)
    {
        const std::string& line = view.lines[(size_t)view.caret_line];
        float column = (float)mado_mono_column(line, view.caret_offset);
        float y = mado_row_rect(shown, view.scroll, cell_height, view.caret_line).y;
        MadoRect caret = { x + column * cell_width, y, std::max(1.0f, mado_px(2.0f)),
                           cell_height };
        mado_set_caret(caret);
        double blinks = std::floor((mado_time() - view.caret_moved) / CARET_BLINK);
        if (std::fmod(blinks, 2.0) == 0.0)
        {
            mado_fill_rect(caret, theme.accent);
        }
        mado_request_frame_at(view.caret_moved + (blinks + 1.0) * CARET_BLINK);
    }
    mado_scroll_end();
}

static void set_text(TextView& view, const std::string& text)
{
    view = TextView();
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end;
        size_t len = end - start;
        if (len > 0 && text[end - 1] == '\r')
        {
            len--;
        }
        view.lines.push_back(text.substr(start, len));
        view.widest = std::max(view.widest, mado_mono_column(view.lines.back(), (int)len));
        start = end + 1;
    }
}

static void find_matches(const std::string& line, const std::string& find, MadoColor color)
{
    runs.clear();
    size_t at = find.empty() ? std::string::npos : line.find(find);
    while (at != std::string::npos)
    {
        runs.push_back({ (int)at, (int)find.size(), color });
        at = line.find(find, at + find.size());
    }
}

static void handle_keys(TextView& view, int page)
{
    for (int i = 0; i < mado_event_count(); i++)
    {
        MadoEvent& event = mado_event(i);
        if (event.consumed)
        {
            continue;
        }
        if (event.key == MadoKey::NONE)
        {
            std::string typed;
            mado_utf8_append(typed, event.codepoint);
            insert_text(view, typed);
            event.consumed = true;
            continue;
        }
        if ((event.modifiers & ~MADO_SHIFT) != 0)
        {
            continue; // shortcuts are the app's
        }

        event.consumed = true;
        switch (event.key)
        {
            case MadoKey::ENTER:
                split_line(view);
                break;

            case MadoKey::TAB:
                insert_text(view, std::string(TAB_SPACES, ' '));
                break;

            case MadoKey::BACKSPACE:
                delete_backward(view);
                break;

            case MadoKey::LEFT:
            case MadoKey::RIGHT:
            case MadoKey::UP:
            case MadoKey::DOWN:
            case MadoKey::HOME:
            case MadoKey::END:
            case MadoKey::PAGE_UP:
            case MadoKey::PAGE_DOWN:
                move_caret(view, event.key, page);
                break;

            default: // every other key is left for the app
                event.consumed = false;
                break;
        }
    }
}

static void insert_text(TextView& view, const std::string& text)
{
    std::string& line = view.lines[(size_t)view.caret_line];
    line.insert((size_t)view.caret_offset, text);
    view.caret_offset += (int)text.size();
    view.widest = std::max(view.widest, mado_mono_column(line, (int)line.size()));
}

static void split_line(TextView& view)
{
    std::string rest = view.lines[(size_t)view.caret_line].substr((size_t)view.caret_offset);
    view.lines[(size_t)view.caret_line].resize((size_t)view.caret_offset);
    view.lines.insert(view.lines.begin() + view.caret_line + 1, rest);
    view.caret_line++;
    view.caret_offset = 0;
}

static void delete_backward(TextView& view)
{
    std::string& line = view.lines[(size_t)view.caret_line];
    if (view.caret_offset > 0)
    {
        int start = mado_utf8_previous(line, view.caret_offset);
        line.erase((size_t)start, (size_t)(view.caret_offset - start));
        view.caret_offset = start;
    }
    else if (view.caret_line > 0)
    {
        std::string& above = view.lines[(size_t)view.caret_line - 1];
        view.caret_offset = (int)above.size();
        above += line;
        view.lines.erase(view.lines.begin() + view.caret_line);
        view.caret_line--;
    }
}

static void move_caret(TextView& view, MadoKey key, int page)
{
    const std::string& line = view.lines[(size_t)view.caret_line];
    int last = (int)view.lines.size() - 1;
    int to_line = view.caret_line;
    switch (key)
    {
        case MadoKey::LEFT:
            view.caret_offset = mado_utf8_previous(line, view.caret_offset);
            return;

        case MadoKey::RIGHT:
            if (view.caret_offset < (int)line.size())
            {
                mado_utf8_next(line, view.caret_offset);
            }
            return;

        case MadoKey::HOME:
            view.caret_offset = 0;
            return;

        case MadoKey::END:
            view.caret_offset = (int)line.size();
            return;

        case MadoKey::UP:
            to_line -= 1;
            break;

        case MadoKey::DOWN:
            to_line += 1;
            break;

        case MadoKey::PAGE_UP:
            to_line -= page;
            break;

        case MadoKey::PAGE_DOWN:
            to_line += page;
            break;

        default: // only called for the keys above
            return;
    }
    float column = (float)mado_mono_column(line, view.caret_offset);
    view.caret_line = std::clamp(to_line, 0, last);
    view.caret_offset = mado_mono_offset(view.lines[(size_t)view.caret_line], column);
}

static void reveal_caret(TextView& view, MadoRect shown, float cell_width, float cell_height)
{
    double margin = (double)CARET_MARGIN * cell_height;
    double top = (double)view.caret_line * cell_height;
    double lowest = top + cell_height + margin - shown.height;
    view.scroll.target_y = std::clamp(view.scroll.target_y, std::min(lowest, top - margin),
                                      std::max(lowest, top - margin));

    const std::string& line = view.lines[(size_t)view.caret_line];
    double x = (double)mado_mono_column(line, view.caret_offset) * cell_width;
    double rightmost = x + cell_width * 2.0 - shown.width;
    view.scroll.target_x =
        std::clamp(view.scroll.target_x, std::min(rightmost, x), std::max(rightmost, x));
}
