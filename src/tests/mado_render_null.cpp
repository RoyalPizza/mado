#include "mado_render.hpp"

// A renderer that draws nothing, for the tests. Every character is TEST_ADVANCE wide.

constexpr float TEST_ADVANCE = 10.0f;

bool mado_render_init(void*, std::string&)
{
    return true;
}

void mado_render_shutdown()
{
}

void mado_render_set_ui_font(const char*)
{
}

bool mado_render_draw(const MadoDrawList*, int, int, int, MadoColor, const MadoChange&,
                      std::string&)
{
    return true;
}

bool mado_render_check(const MadoDrawList*, int, MadoColor, std::string&)
{
    return true;
}

bool mado_render_save_png(const MadoDrawList*, int, int, int, MadoColor, const char*, std::string&)
{
    return true;
}

float mado_render_text_width(std::string_view text, MadoFont font, float size)
{
    return mado_render_text_x(text, font, size, (int)text.size());
}

float mado_render_text_x(std::string_view text, MadoFont, float, int offset)
{
    float x = 0.0f;
    int i = 0;
    while (i < offset && i < (int)text.size())
    {
        mado_utf8_next(text, i);
        x += TEST_ADVANCE;
    }
    return x;
}

int mado_render_text_hit(std::string_view text, MadoFont, float, float x)
{
    int i = 0;
    while (i < (int)text.size() && x >= TEST_ADVANCE * 0.5f)
    {
        mado_utf8_next(text, i);
        x -= TEST_ADVANCE;
    }
    return i;
}

void mado_render_mono_cell(float, float& width, float& height)
{
    width = TEST_ADVANCE;
    height = TEST_ADVANCE * 2.0f;
}
