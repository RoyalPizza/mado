#include "mado.hpp"

#include <array>
#include <cstdint>

constexpr MadoColor rgb(uint32_t value)
{
    return { (uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value, 255 };
}

constexpr MadoColor HOVER_ON_DARK = { 255, 255, 255, 30 };
constexpr MadoColor HOVER_ON_LIGHT = { 0, 0, 0, 20 };

// dev-standards themes/themes.md
static constexpr std::array<MadoTheme, MADO_THEME_COUNT> THEMES = { {
    {
        .key = "matsuri",
        .ui_font = "UD Digi Kyokasho NP",
        .window = rgb(0x1E2235),
        .panel = rgb(0x262B42),
        .title_bar = rgb(0x161A2B),
        .frame = rgb(0x323856),
        .frame_hover = rgb(0x3D4466),
        .border = rgb(0x3A4062),
        .text = rgb(0xF6EEDF),
        .text_disabled = rgb(0x8D93B0),
        .accent = rgb(0xFF5A3C),
        .accent_soft = rgb(0x5B3048),
        .viewer = rgb(0x2A2F4A),
        .tab = rgb(0x363D63),
        .tab_selected = rgb(0x505A8F),
        .window_button_hover = HOVER_ON_DARK,
    },
    {
        .key = "graphite",
        .window = rgb(0x202020),
        .panel = rgb(0x1A1A1A),
        .title_bar = rgb(0x1A1A1A),
        .frame = rgb(0x2D2D2D),
        .frame_hover = rgb(0x383838),
        .border = rgb(0x303030),
        .text = rgb(0xE6E6E6),
        .text_disabled = rgb(0x8C8C8C),
        .accent = rgb(0x4C8DF6),
        .accent_soft = rgb(0x2E3F5C),
        .viewer = rgb(0x2B2B2B),
        .tab = rgb(0x1A1A1A),
        .tab_selected = rgb(0x2B2B2B),
        .window_button_hover = HOVER_ON_DARK,
        .rounding = 6.0f,
    },
    {
        .key = "daylight",
        .window = rgb(0xF3F3F3),
        .panel = rgb(0xFBFBFB),
        .title_bar = rgb(0xEBEBEB),
        .frame = rgb(0xFFFFFF),
        .frame_hover = rgb(0xEDEDED),
        .border = rgb(0xDCDCDC),
        .text = rgb(0x1B1B1B),
        .text_disabled = rgb(0x8A8A8A),
        .accent = rgb(0x0067C0),
        .accent_soft = rgb(0xD6E6F7),
        .viewer = rgb(0xE3E3E3),
        .tab = rgb(0xFBFBFB),
        .tab_selected = rgb(0xE3E3E3),
        .window_button_hover = HOVER_ON_LIGHT,
        .light = true,
        .rounding = 6.0f,
    },
    {
        .key = "washi",
        .window = rgb(0xF4EFE6),
        .panel = rgb(0xFAF7F1),
        .title_bar = rgb(0xEBE3D5),
        .frame = rgb(0xFFFDF9),
        .frame_hover = rgb(0xEFE7DA),
        .border = rgb(0xDCD2C2),
        .text = rgb(0x2B2622),
        .text_disabled = rgb(0x8F857A),
        .accent = rgb(0xB8292F),
        .accent_soft = rgb(0xF1D6D2),
        .viewer = rgb(0xDDD4C5),
        .tab = rgb(0xFAF7F1),
        .tab_selected = rgb(0xDDD4C5),
        .window_button_hover = HOVER_ON_LIGHT,
        .light = true,
        .rounding = 4.0f,
    },
} };

const MadoTheme& mado_builtin_theme(int index)
{
    return THEMES[(size_t)index];
}
