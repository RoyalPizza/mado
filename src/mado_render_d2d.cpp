#include "mado_render.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

// The Direct2D renderer. It draws in software: that skips loading the GPU driver, which costs
// about 30 MB. Text goes through DirectWrite. Frames are drawn into one bitmap the size of the
// window and copied to it with GDI; Direct2D's own window target keeps two such bitmaps.

constexpr float BASE_DPI = 96.0f; // one Direct2D unit is one pixel; Mado scales by itself
constexpr const wchar_t* FONT_LOCALE = L"en-us";
constexpr const wchar_t* FALLBACK_UI_FONT = L"Segoe UI";
constexpr const wchar_t* MONO_FONTS[] = { L"Cascadia Mono", L"Consolas", L"Courier New" };
constexpr const wchar_t* ICON_FONTS[] = { L"Segoe Fluent Icons", L"Segoe MDL2 Assets" };
// Layouts are this big, so a line never wraps.
constexpr float LAYOUT_SIZE = 100000.0f;
// Layouts not used for this many frames are dropped, once there are this many.
constexpr uint64_t KEEP_LAYOUT_FRAMES = 120;
constexpr size_t MANY_LAYOUTS = 512;
// With more than this, only those in the last frame are kept: text that changes all the time
// would otherwise pile up, at over a kilobyte each.
constexpr size_t TOO_MANY_LAYOUTS = 4096;
// Ends of the range of characters whose mono glyphs are kept in a plain table.
constexpr uint32_t GLYPH_TABLE_SIZE = 128;
// For holding text back: see play_piece.
constexpr float HOLD_CELL = 8.0f;
constexpr int MOST_HOLD_CELLS = 2048; // a shape covering more isn't worth looking into
constexpr float TEXT_OVERHANG = 2.0f; // pixels a letter can reach outside its line
constexpr float COLOR_SCALE = 1.0f / 255.0f;

struct MadoD2dFormat
{
    MadoFont font = MadoFont::UI;
    float size = 0.0f;
    IDWriteTextFormat* format = nullptr;
};

struct MadoD2dLayout
{
    IDWriteTextLayout* layout = nullptr;
    float width = 0.0f;
    float height = 0.0f;
    uint64_t last_used = 0; // frame number
};

// What one drawing pass draws to.
struct MadoD2dCanvas
{
    ID2D1RenderTarget* target = nullptr;
    ID2D1SolidColorBrush* brush = nullptr;
};

// Text waiting to be drawn.
struct MadoHeldText
{
    const MadoCommand* command = nullptr;
    const MadoDrawList* list = nullptr;
    bool clipped = false;
};

struct MadoD2dState
{
    HWND window = nullptr;
    ID2D1Factory* d2d_factory = nullptr;
    IDWriteFactory* dwrite_factory = nullptr;
    IWICImagingFactory* wic_factory = nullptr;
    bool com_started = false;

    // The window's picture.
    IWICBitmap* frame_bitmap = nullptr;
    MadoD2dCanvas frame_canvas;
    int frame_width = 0;
    int frame_height = 0;

    std::wstring ui_font = FALLBACK_UI_FONT;
    std::wstring mono_font;
    std::wstring icon_font;
    std::vector<MadoD2dFormat> formats;
    std::unordered_map<std::string, MadoD2dLayout> layouts;
    std::string layout_key; // reused, so looking a layout up doesn't allocate
    uint64_t frame = 0;

    IDWriteFontFace* mono_face = nullptr;
    DWRITE_FONT_METRICS mono_metrics = {};
    float mono_advance = 0.0f; // of one cell, as a share of the font size
    UINT16 glyph_table[GLYPH_TABLE_SIZE] = {};
    std::unordered_map<uint32_t, UINT16> glyphs;

    std::vector<MadoHeldText> held;
    std::vector<uint32_t> held_cells; // equal to held_round where text is waiting
    uint32_t held_round = 1;
    int held_columns = 0;
    int held_rows = 0;
    MadoRect piece;        // what is being drawn; see play_piece
    bool in_order = false; // for mado_render_check: no holding back
    bool clip_set = false;
    MadoRect clip;

    // The glyph run being built; reused between lines.
    std::vector<UINT16> run_glyphs;
    std::vector<FLOAT> run_advances;
};

static MadoD2dState state;

static bool create_canvas(int width, int height, IWICBitmap*& bitmap, MadoD2dCanvas& canvas,
                          std::string& error);
static void release_canvas(IWICBitmap*& bitmap, MadoD2dCanvas& canvas);
static bool show_bitmap(IWICBitmap* bitmap, int width, int height, const MadoChange& change,
                        std::string& error);
static void copy_to_window(HDC dc, MadoRect rect, int height, const BYTE* pixels,
                           const BITMAPINFO& info);
static bool move_pixels(MadoRect rect, int by, std::string& error);
static bool play(MadoD2dCanvas& canvas, const MadoDrawList* layers, int layer_count,
                 MadoColor background, const MadoRect* damage, int damage_count,
                 std::string& error);
static void play_piece(MadoD2dCanvas& canvas, const MadoDrawList* layers, int layer_count,
                       MadoRect piece);
static void hold_text(const MadoCommand& command, const MadoDrawList& list);
static bool covers_held(MadoRect bounds);
static void draw_held(MadoD2dCanvas& canvas);
static void use_clip(MadoD2dCanvas& canvas, MadoRect clip, bool needed);
static std::string_view command_text(const MadoCommand& command, const MadoDrawList& list);
static D2D1_POINT_2F text_origin(const MadoCommand& command, const MadoD2dLayout& layout);
static void draw_command(MadoD2dCanvas& canvas, const MadoCommand& command,
                         const MadoDrawList& list);
static void draw_text(MadoD2dCanvas& canvas, const MadoCommand& command, std::string_view text);
static void draw_mono(MadoD2dCanvas& canvas, const MadoCommand& command, std::string_view text,
                      const MadoRun* runs);
static void draw_mono_span(MadoD2dCanvas& canvas, const MadoCommand& command,
                           std::string_view text, int start, int end, int& column,
                           MadoColor color);
static void flush_glyphs(MadoD2dCanvas& canvas, float x, float baseline, float size);
static UINT16 find_glyph(uint32_t codepoint);
static MadoD2dLayout* get_layout(std::string_view text, MadoFont font, float size);
static void drop_old_layouts();
static void release_layouts();
static void release_formats();
static IDWriteTextFormat* get_format(MadoFont font, float size);
static bool font_exists(const wchar_t* family);
static std::wstring first_font(const wchar_t* const* families, int count);
static bool load_mono_face(std::string& error);
static bool save_bitmap(IWICBitmap* bitmap, const char* path, std::string& error);
static bool fail(std::string& error, const char* what, HRESULT hr);
static void release(IUnknown* object);
static std::wstring to_wide(std::string_view text);
static UINT32 to_unit(std::string_view text, int offset);
static int to_offset(std::string_view text, UINT32 unit);
static D2D1_COLOR_F d2d_color(MadoColor color);
static D2D1_RECT_F d2d_rect(MadoRect rect);

bool mado_render_init(void* window, std::string& error)
{
    state = MadoD2dState();
    state.window = (HWND)window;
    // WIC needs COM. Single-threaded, as file dialogs and drag and drop in the app want it.
    state.com_started =
        SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));

    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                   nullptr, (void**)&state.d2d_factory);
    if (FAILED(hr))
    {
        return fail(error, "D2D1CreateFactory", hr);
    }
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                             (IUnknown**)&state.dwrite_factory);
    if (FAILED(hr))
    {
        return fail(error, "DWriteCreateFactory", hr);
    }
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                          __uuidof(IWICImagingFactory), (void**)&state.wic_factory);
    if (FAILED(hr))
    {
        return fail(error, "starting WIC", hr);
    }

    state.mono_font = first_font(MONO_FONTS, (int)std::size(MONO_FONTS));
    state.icon_font = first_font(ICON_FONTS, (int)std::size(ICON_FONTS));
    return load_mono_face(error);
}

void mado_render_shutdown()
{
    release_layouts();
    release_formats();
    release(state.mono_face);
    release_canvas(state.frame_bitmap, state.frame_canvas);
    release(state.wic_factory);
    release(state.dwrite_factory);
    release(state.d2d_factory);
    if (state.com_started)
    {
        CoUninitialize();
    }
    state = MadoD2dState();
}

void mado_render_set_ui_font(const char* family)
{
    std::wstring wide = to_wide(family);
    if (!font_exists(wide.c_str()))
    {
        wide = FALLBACK_UI_FONT;
    }
    if (wide != state.ui_font)
    {
        state.ui_font = wide;
        release_layouts();
        release_formats();
    }
}

bool mado_render_draw(const MadoDrawList* layers, int layer_count, int width, int height,
                      MadoColor background, const MadoChange& change, std::string& error)
{
    // A new size always comes with all of the window as damage.
    if (state.frame_bitmap == nullptr || state.frame_width != width ||
        state.frame_height != height)
    {
        release_canvas(state.frame_bitmap, state.frame_canvas);
        if (!create_canvas(width, height, state.frame_bitmap, state.frame_canvas, error))
        {
            return false;
        }
        state.frame_width = width;
        state.frame_height = height;
    }

    bool ok = (change.moved_by == 0 || move_pixels(change.moved, change.moved_by, error)) &&
              play(state.frame_canvas, layers, layer_count, background, change.rects.data(),
                   (int)change.rects.size(), error) &&
              show_bitmap(state.frame_bitmap, width, height, change, error);
    state.frame++;
    drop_old_layouts();
    if (!ok)
    {
        release_canvas(state.frame_bitmap, state.frame_canvas); // made again for the next frame
    }
    return ok;
}

bool mado_render_check(const MadoDrawList* layers, int layer_count, MadoColor background,
                       std::string& error)
{
    IWICBitmap* bitmap = nullptr;
    MadoD2dCanvas canvas;
    int width = state.frame_width;
    int height = state.frame_height;
    MadoRect all = { 0.0f, 0.0f, (float)width, (float)height };
    state.in_order = true;
    bool ok = create_canvas(width, height, bitmap, canvas, error) &&
              play(canvas, layers, layer_count, background, &all, 1, error);
    state.in_order = false;

    std::vector<uint32_t> shown((size_t)(width * height));
    std::vector<uint32_t> wanted(shown.size());
    UINT stride = (UINT)width * sizeof(uint32_t);
    UINT size = stride * (UINT)height;
    ok = ok &&
         SUCCEEDED(state.frame_bitmap->CopyPixels(nullptr, stride, size, (BYTE*)shown.data())) &&
         SUCCEEDED(bitmap->CopyPixels(nullptr, stride, size, (BYTE*)wanted.data()));
    release_canvas(bitmap, canvas);
    if (!ok)
    {
        return false;
    }
    // Direct2D doesn't draw a curve on a fraction of a pixel exactly the same everywhere in the
    // window, so pixels that were moved by scrolling can be off by a shade nobody can see.
    constexpr int SHADES = 4;
    for (size_t i = 0; i < shown.size(); i++)
    {
        for (int shift = 0; shift < 24; shift += 8)
        {
            int difference = (int)(shown[i] >> shift & 0xFF) - (int)(wanted[i] >> shift & 0xFF);
            if (std::abs(difference) > SHADES)
            {
                char message[128] = {};
                snprintf(message, sizeof(message), "wrong pixel at %d, %d: %08x instead of %08x",
                         (int)(i % (size_t)width), (int)(i / (size_t)width), shown[i], wanted[i]);
                error = message;
                return false;
            }
        }
    }
    return true;
}

bool mado_render_save_png(const MadoDrawList* layers, int layer_count, int width, int height,
                          MadoColor background, const char* path, std::string& error)
{
    IWICBitmap* bitmap = nullptr;
    MadoD2dCanvas canvas;
    MadoRect all = { 0.0f, 0.0f, (float)width, (float)height };
    bool ok = create_canvas(width, height, bitmap, canvas, error) &&
              play(canvas, layers, layer_count, background, &all, 1, error) &&
              save_bitmap(bitmap, path, error);
    release_canvas(bitmap, canvas);
    return ok;
}

float mado_render_text_width(std::string_view text, MadoFont font, float size)
{
    MadoD2dLayout* cached = text.empty() ? nullptr : get_layout(text, font, size);
    return cached != nullptr ? cached->width : 0.0f;
}

float mado_render_text_x(std::string_view text, MadoFont font, float size, int offset)
{
    MadoD2dLayout* cached = text.empty() ? nullptr : get_layout(text, font, size);
    if (cached == nullptr)
    {
        return 0.0f;
    }
    FLOAT x = 0.0f;
    FLOAT y = 0.0f;
    DWRITE_HIT_TEST_METRICS metrics = {};
    cached->layout->HitTestTextPosition(to_unit(text, offset), FALSE, &x, &y, &metrics);
    return x;
}

int mado_render_text_hit(std::string_view text, MadoFont font, float size, float x)
{
    MadoD2dLayout* cached = text.empty() ? nullptr : get_layout(text, font, size);
    if (cached == nullptr)
    {
        return 0;
    }
    BOOL trailing = FALSE;
    BOOL inside = FALSE;
    DWRITE_HIT_TEST_METRICS metrics = {};
    cached->layout->HitTestPoint(x, 0.0f, &trailing, &inside, &metrics);
    UINT32 unit = metrics.textPosition + (trailing ? metrics.length : 0);
    return to_offset(text, unit);
}

void mado_render_mono_cell(float size, float& width, float& height)
{
    const DWRITE_FONT_METRICS& metrics = state.mono_metrics;
    float line = (float)(metrics.ascent + metrics.descent + metrics.lineGap);
    width = std::max(1.0f, std::floor(size * state.mono_advance + 0.5f));
    height = std::max(1.0f, std::ceil(size * line / (float)metrics.designUnitsPerEm));
}

static bool create_canvas(int width, int height, IWICBitmap*& bitmap, MadoD2dCanvas& canvas,
                          std::string& error)
{
    HRESULT hr = state.wic_factory->CreateBitmap(
        (UINT)width, (UINT)height, GUID_WICPixelFormat32bppBGR, WICBitmapCacheOnLoad, &bitmap);
    if (FAILED(hr))
    {
        return fail(error, "CreateBitmap", hr);
    }

    // No alpha channel, which ClearType text needs.
    D2D1_RENDER_TARGET_PROPERTIES properties = {};
    properties.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    properties.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    properties.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
    properties.dpiX = BASE_DPI;
    properties.dpiY = BASE_DPI;
    hr = state.d2d_factory->CreateWicBitmapRenderTarget(bitmap, &properties, &canvas.target);
    if (SUCCEEDED(hr))
    {
        D2D1_COLOR_F white = { 1.0f, 1.0f, 1.0f, 1.0f };
        hr = canvas.target->CreateSolidColorBrush(&white, nullptr, &canvas.brush);
    }
    if (FAILED(hr))
    {
        release_canvas(bitmap, canvas);
        return fail(error, "CreateWicBitmapRenderTarget", hr);
    }
    return true;
}

static void release_canvas(IWICBitmap*& bitmap, MadoD2dCanvas& canvas)
{
    release(canvas.brush);
    release(canvas.target);
    release(bitmap);
    canvas = MadoD2dCanvas();
    bitmap = nullptr;
}

static bool show_bitmap(IWICBitmap* bitmap, int width, int height, const MadoChange& change,
                        std::string& error)
{
    IWICBitmapLock* lock = nullptr;
    WICRect all = { 0, 0, width, height };
    HRESULT hr = bitmap->Lock(&all, WICBitmapLockRead, &lock);
    if (FAILED(hr))
    {
        return fail(error, "locking the frame", hr);
    }

    UINT size = 0;
    BYTE* pixels = nullptr;
    hr = lock->GetDataPointer(&size, &pixels);
    if (SUCCEEDED(hr))
    {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height; // top row first
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        HDC dc = GetDC(state.window);
        // One copy of the smallest rectangle around everything: several small ones are slower,
        // because Windows may wait for the screen between them.
        MadoRect around = change.moved_by != 0 ? change.moved : change.rects[0];
        for (const MadoRect& rect : change.rects)
        {
            float right = std::max(around.x + around.width, rect.x + rect.width);
            float bottom = std::max(around.y + around.height, rect.y + rect.height);
            around.x = std::min(around.x, rect.x);
            around.y = std::min(around.y, rect.y);
            around.width = right - around.x;
            around.height = bottom - around.y;
        }
        copy_to_window(dc, around, height, pixels, info);
        ReleaseDC(state.window, dc);
    }
    release(lock);
    return SUCCEEDED(hr) || fail(error, "reading the frame", hr);
}

static void copy_to_window(HDC dc, MadoRect rect, int height, const BYTE* pixels,
                           const BITMAPINFO& info)
{
    // GDI counts the source's rows from the bottom.
    int x = (int)rect.x;
    int y = (int)rect.y;
    int down = (int)rect.height;
    SetDIBitsToDevice(dc, x, y, (DWORD)rect.width, (DWORD)down, x, height - y - down, 0,
                      (UINT)height, pixels, &info, DIB_RGB_COLORS);
}

// Moves the frame's pixels inside rect up, or down if by is negative.
static bool move_pixels(MadoRect rect, int by, std::string& error)
{
    WICRect area = { (INT)rect.x, (INT)rect.y, (INT)rect.width, (INT)rect.height };
    IWICBitmapLock* lock = nullptr;
    HRESULT hr = state.frame_bitmap->Lock(&area, WICBitmapLockRead | WICBitmapLockWrite, &lock);
    if (FAILED(hr))
    {
        return fail(error, "locking the frame", hr);
    }
    UINT stride = 0;
    UINT size = 0;
    BYTE* pixels = nullptr;
    lock->GetStride(&stride);
    hr = lock->GetDataPointer(&size, &pixels);
    if (SUCCEEDED(hr))
    {
        int rows = area.Height - std::abs(by);
        size_t row_size = (size_t)area.Width * sizeof(uint32_t);
        for (int i = 0; i < rows; i++)
        {
            // Away from the side it moves to, so no row is written over before it's read.
            int to = by > 0 ? i : area.Height - 1 - i;
            memcpy(pixels + (size_t)to * stride, pixels + (size_t)(to + by) * stride, row_size);
        }
    }
    release(lock);
    return SUCCEEDED(hr) || fail(error, "moving the frame", hr);
}

static bool play(MadoD2dCanvas& canvas, const MadoDrawList* layers, int layer_count,
                 MadoColor background, const MadoRect* damage, int damage_count,
                 std::string& error)
{
    D2D1_COLOR_F clear = d2d_color(background);
    D2D1_SIZE_F size = canvas.target->GetSize();
    state.held_columns = (int)(size.width / HOLD_CELL) + 1;
    state.held_rows = (int)(size.height / HOLD_CELL) + 1;
    state.held_cells.assign((size_t)(state.held_columns * state.held_rows), 0);
    state.held_round = 1;
    canvas.target->BeginDraw();
    for (int i = 0; i < damage_count; i++)
    {
        D2D1_RECT_F piece = d2d_rect(damage[i]);
        canvas.target->PushAxisAlignedClip(&piece, D2D1_ANTIALIAS_MODE_ALIASED);
        canvas.target->Clear(&clear);
        play_piece(canvas, layers, layer_count, damage[i]);
        canvas.target->PopAxisAlignedClip();
    }
    HRESULT hr = canvas.target->EndDraw();
    return SUCCEEDED(hr) || fail(error, "EndDraw", hr);
}

// Draws everything that touches piece. Direct2D is much faster at shapes together and texts
// together than at switching between them, so text is held back until a shape comes that would
// cover it. The result is the same as drawing in order.
static void play_piece(MadoD2dCanvas& canvas, const MadoDrawList* layers, int layer_count,
                       MadoRect piece)
{
    state.piece = piece;
    for (int i = 0; i < layer_count; i++)
    {
        for (const MadoCommand& command : layers[i].commands)
        {
            MadoRect part = mado_intersect(command.bounds, piece);
            if (part.width <= 0.0f || part.height <= 0.0f)
            {
                continue;
            }
            bool is_text =
                command.type == MadoCommandType::TEXT || command.type == MadoCommandType::MONO;
            if (is_text)
            {
                hold_text(command, layers[i]);
                if (state.in_order)
                {
                    draw_held(canvas);
                }
                continue;
            }
            if (covers_held(command.bounds))
            {
                draw_held(canvas);
            }
            use_clip(canvas, command.clip, command.cut);
            draw_command(canvas, command, layers[i]);
        }
    }
    draw_held(canvas);
    use_clip(canvas, {}, false);
}

static void hold_text(const MadoCommand& command, const MadoDrawList& list)
{
    std::string_view text = command_text(command, list);
    MadoRect box = command.rect;
    if (command.type == MadoCommandType::MONO)
    {
        float cell_width = 0.0f;
        mado_render_mono_cell(command.size, cell_width, box.height);
        box.width = command.bounds.x + command.bounds.width - box.x;
    }
    else if (MadoD2dLayout* layout = get_layout(text, command.font, command.size))
    {
        D2D1_POINT_2F origin = text_origin(command, *layout);
        box = { origin.x, origin.y, std::min(layout->width, command.rect.width), layout->height };
    }
    box = mado_inset(box, -TEXT_OVERHANG);
    MadoRect inside = mado_intersect(box, command.clip);
    bool clipped = command.type == MadoCommandType::MONO || inside.width < box.width ||
                   inside.height < box.height;
    state.held.push_back({ &command, &list, clipped });

    int left = std::max(0, (int)(inside.x / HOLD_CELL));
    int top = std::max(0, (int)(inside.y / HOLD_CELL));
    int right = std::min(state.held_columns - 1, (int)((inside.x + inside.width) / HOLD_CELL));
    int bottom = std::min(state.held_rows - 1, (int)((inside.y + inside.height) / HOLD_CELL));
    for (int y = top; y <= bottom; y++)
    {
        for (int x = left; x <= right; x++)
        {
            state.held_cells[(size_t)(y * state.held_columns + x)] = state.held_round;
        }
    }
}

// Whether a shape could touch text that is waiting. May say yes when it's only close.
static bool covers_held(MadoRect bounds)
{
    if (state.held.empty())
    {
        return false;
    }
    int left = std::max(0, (int)(bounds.x / HOLD_CELL));
    int top = std::max(0, (int)(bounds.y / HOLD_CELL));
    int right = std::min(state.held_columns - 1, (int)((bounds.x + bounds.width) / HOLD_CELL));
    int bottom = std::min(state.held_rows - 1, (int)((bounds.y + bounds.height) / HOLD_CELL));
    if ((right - left + 1) * (bottom - top + 1) > MOST_HOLD_CELLS)
    {
        return true;
    }
    for (int y = top; y <= bottom; y++)
    {
        for (int x = left; x <= right; x++)
        {
            if (state.held_cells[(size_t)(y * state.held_columns + x)] == state.held_round)
            {
                return true;
            }
        }
    }
    return false;
}

static void draw_held(MadoD2dCanvas& canvas)
{
    for (const MadoHeldText& held : state.held)
    {
        use_clip(canvas, held.command->clip, held.clipped);
        draw_command(canvas, *held.command, *held.list);
    }
    state.held.clear();
    state.held_round++;
}

// Sets the clip for the next drawing, only if it would cut something off.
static void use_clip(MadoD2dCanvas& canvas, MadoRect clip, bool needed)
{
    bool same = state.clip_set && clip.x == state.clip.x && clip.y == state.clip.y &&
                clip.width == state.clip.width && clip.height == state.clip.height;
    if (needed && same)
    {
        return;
    }
    if (state.clip_set)
    {
        canvas.target->PopAxisAlignedClip();
        state.clip_set = false;
    }
    if (needed)
    {
        D2D1_RECT_F bounds = d2d_rect(clip);
        canvas.target->PushAxisAlignedClip(&bounds, D2D1_ANTIALIAS_MODE_ALIASED);
        state.clip = clip;
        state.clip_set = true;
    }
}

static std::string_view command_text(const MadoCommand& command, const MadoDrawList& list)
{
    return std::string_view(list.text).substr((size_t)command.text_start,
                                              (size_t)command.text_len);
}

// Where a line of text starts: on whole pixels, so the same text always looks the same.
static D2D1_POINT_2F text_origin(const MadoCommand& command, const MadoD2dLayout& layout)
{
    const MadoRect& rect = command.rect;
    float room = std::max(0.0f, rect.width - layout.width);
    float x = rect.x;
    if (command.align == MadoAlign::CENTER)
    {
        x += room * 0.5f;
    }
    else if (command.align == MadoAlign::RIGHT)
    {
        x += room;
    }
    return { std::floor(x + 0.5f),
             std::floor(rect.y + (rect.height - layout.height) * 0.5f + 0.5f) };
}

static void draw_command(MadoD2dCanvas& canvas, const MadoCommand& command,
                         const MadoDrawList& list)
{
    D2D1_COLOR_F color = d2d_color(command.color);
    canvas.brush->SetColor(&color);
    D2D1_ROUNDED_RECT rounded = { d2d_rect(command.rect), command.radius, command.radius };
    std::string_view text = command_text(command, list);
    switch (command.type)
    {
        case MadoCommandType::FILL_RECT:
            canvas.target->FillRectangle(&rounded.rect, canvas.brush);
            break;

        case MadoCommandType::FILL_ROUND_RECT:
            canvas.target->FillRoundedRectangle(&rounded, canvas.brush);
            break;

        case MadoCommandType::DRAW_ROUND_RECT:
            canvas.target->DrawRoundedRectangle(&rounded, canvas.brush, command.line_width);
            break;

        case MadoCommandType::DRAW_LINE:
            canvas.target->DrawLine({ rounded.rect.left, rounded.rect.top },
                                    { rounded.rect.right, rounded.rect.bottom }, canvas.brush,
                                    command.line_width);
            break;

        case MadoCommandType::TEXT:
            draw_text(canvas, command, text);
            break;

        case MadoCommandType::MONO:
            draw_mono(canvas, command, text, list.runs.data() + command.run_start);
            break;
    }
}

static void draw_text(MadoD2dCanvas& canvas, const MadoCommand& command, std::string_view text)
{
    MadoD2dLayout* cached = get_layout(text, command.font, command.size);
    if (cached == nullptr)
    {
        return;
    }

    const MadoRect& rect = command.rect;
    D2D1_POINT_2F origin = text_origin(command, *cached);
    bool too_wide = cached->width > rect.width;
    if (too_wide)
    {
        D2D1_RECT_F bounds = { rect.x, command.clip.y, rect.x + rect.width,
                               command.clip.y + command.clip.height };
        canvas.target->PushAxisAlignedClip(&bounds, D2D1_ANTIALIAS_MODE_ALIASED);
    }
    canvas.target->DrawTextLayout(origin, cached->layout, canvas.brush,
                                  D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    if (too_wide)
    {
        canvas.target->PopAxisAlignedClip();
    }
}

static void draw_mono(MadoD2dCanvas& canvas, const MadoCommand& command, std::string_view text,
                      const MadoRun* runs)
{
    int column = 0;
    int position = 0;
    int len = (int)text.size();
    for (int i = 0; i < command.run_count; i++)
    {
        int start = std::clamp(runs[i].start, position, len);
        int end = std::clamp(runs[i].start + runs[i].len, start, len);
        draw_mono_span(canvas, command, text, position, start, column, command.color);
        draw_mono_span(canvas, command, text, start, end, column, runs[i].color);
        position = end;
    }
    draw_mono_span(canvas, command, text, position, len, column, command.color);
}

static void draw_mono_span(MadoD2dCanvas& canvas, const MadoCommand& command,
                           std::string_view text, int start, int end, int& column, MadoColor color)
{
    if (start >= end)
    {
        return;
    }
    float cell_width = 0.0f;
    float cell_height = 0.0f;
    mado_render_mono_cell(command.size, cell_width, cell_height);
    const DWRITE_FONT_METRICS& metrics = state.mono_metrics;
    float ascent = (float)metrics.ascent + (float)metrics.lineGap * 0.5f;
    float baseline = std::floor(command.rect.y +
                                command.size * ascent / (float)metrics.designUnitsPerEm + 0.5f);
    // Characters next to the piece count too: some letters lean out of their cell.
    MadoRect part = mado_intersect(command.clip, state.piece);
    float clip_left = part.x - cell_width;
    float clip_right = part.x + part.width + cell_width;

    D2D1_COLOR_F brush_color = d2d_color(color);
    canvas.brush->SetColor(&brush_color);
    float run_x = 0.0f;
    int i = start;
    while (i < end)
    {
        int char_start = i;
        uint32_t codepoint = mado_utf8_next(text, i);
        // Column widths come from one place: measure this character as a line of its own.
        int width = 1;
        if (codepoint == '\t')
        {
            width = MADO_TAB_COLUMNS - column % MADO_TAB_COLUMNS;
        }
        else if (codepoint >= GLYPH_TABLE_SIZE)
        {
            std::string_view character = text.substr((size_t)char_start, (size_t)(i - char_start));
            width = mado_mono_column(character, i - char_start);
        }
        float x = command.rect.x + (float)column * cell_width;
        float advance = (float)width * cell_width;
        column += width;
        if (x >= clip_right)
        {
            break;
        }
        if (x + advance <= clip_left)
        {
            continue;
        }

        UINT16 glyph = find_glyph(codepoint == '\t' ? ' ' : codepoint);
        if (glyph != 0)
        {
            if (state.run_glyphs.empty())
            {
                run_x = x;
            }
            state.run_glyphs.push_back(glyph);
            state.run_advances.push_back(advance);
            continue;
        }

        // Not in the fixed-width font: let DirectWrite find one that has it.
        flush_glyphs(canvas, run_x, baseline, command.size);
        MadoCommand fallback = command;
        fallback.rect = { x, command.rect.y, advance, cell_height };
        fallback.align = MadoAlign::CENTER;
        draw_text(canvas, fallback, text.substr((size_t)char_start, (size_t)(i - char_start)));
    }
    flush_glyphs(canvas, run_x, baseline, command.size);
}

static void flush_glyphs(MadoD2dCanvas& canvas, float x, float baseline, float size)
{
    if (state.run_glyphs.empty())
    {
        return;
    }
    DWRITE_GLYPH_RUN run = {};
    run.fontFace = state.mono_face;
    run.fontEmSize = size;
    run.glyphCount = (UINT32)state.run_glyphs.size();
    run.glyphIndices = state.run_glyphs.data();
    run.glyphAdvances = state.run_advances.data();
    canvas.target->DrawGlyphRun({ x, baseline }, &run, canvas.brush,
                                DWRITE_MEASURING_MODE_NATURAL);
    state.run_glyphs.clear();
    state.run_advances.clear();
}

// The fixed-width font's glyph for a character; 0 if it has none.
static UINT16 find_glyph(uint32_t codepoint)
{
    if (codepoint < GLYPH_TABLE_SIZE)
    {
        return state.glyph_table[codepoint];
    }
    auto found = state.glyphs.find(codepoint);
    if (found != state.glyphs.end())
    {
        return found->second;
    }
    UINT16 glyph = 0;
    state.mono_face->GetGlyphIndices(&codepoint, 1, &glyph);
    state.glyphs[codepoint] = glyph;
    return glyph;
}

// Returns null on failure. Good until the end of the frame.
static MadoD2dLayout* get_layout(std::string_view text, MadoFont font, float size)
{
    std::string& key = state.layout_key;
    key.clear();
    key.push_back((char)font);
    key.append((const char*)&size, sizeof(size));
    key.append(text);
    auto found = state.layouts.find(key);
    if (found != state.layouts.end())
    {
        found->second.last_used = state.frame;
        return &found->second;
    }

    IDWriteTextFormat* format = get_format(font, size);
    if (format == nullptr)
    {
        return nullptr;
    }
    std::wstring wide = to_wide(text);
    MadoD2dLayout cached;
    HRESULT hr = state.dwrite_factory->CreateTextLayout(wide.c_str(), (UINT32)wide.size(), format,
                                                        LAYOUT_SIZE, LAYOUT_SIZE, &cached.layout);
    if (FAILED(hr))
    {
        return nullptr;
    }

    // Some Japanese fonts draw a backslash as a yen sign and a tilde as an overline.
    if (font == MadoFont::UI && state.ui_font != FALLBACK_UI_FONT)
    {
        for (UINT32 i = 0; i < (UINT32)wide.size(); i++)
        {
            if (wide[i] == L'\\' || wide[i] == L'~')
            {
                cached.layout->SetFontFamilyName(FALLBACK_UI_FONT, { i, 1 });
            }
        }
    }

    DWRITE_TEXT_METRICS metrics = {};
    cached.layout->GetMetrics(&metrics);
    cached.width = metrics.widthIncludingTrailingWhitespace;
    cached.height = metrics.height;
    cached.last_used = state.frame;
    return &(state.layouts[key] = cached);
}

static void drop_old_layouts()
{
    bool too_many = state.layouts.size() > TOO_MANY_LAYOUTS;
    uint64_t keep = too_many ? 1 : KEEP_LAYOUT_FRAMES;
    if (state.layouts.size() < MANY_LAYOUTS || state.frame % keep != 0)
    {
        return;
    }
    for (auto it = state.layouts.begin(); it != state.layouts.end();)
    {
        if (it->second.last_used + keep < state.frame)
        {
            it->second.layout->Release();
            it = state.layouts.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

static void release_layouts()
{
    for (auto& entry : state.layouts)
    {
        entry.second.layout->Release();
    }
    state.layouts.clear();
}

static void release_formats()
{
    for (MadoD2dFormat& format : state.formats)
    {
        format.format->Release();
    }
    state.formats.clear();
}

static IDWriteTextFormat* get_format(MadoFont font, float size)
{
    for (const MadoD2dFormat& format : state.formats)
    {
        if (format.font == font && format.size == size)
        {
            return format.format;
        }
    }

    const wchar_t* family = state.ui_font.c_str();
    if (font == MadoFont::MONO)
    {
        family = state.mono_font.c_str();
    }
    else if (font == MadoFont::ICON)
    {
        family = state.icon_font.c_str();
    }
    MadoD2dFormat format = { font, size, nullptr };
    HRESULT hr = state.dwrite_factory->CreateTextFormat(
        family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, size, FONT_LOCALE, &format.format);
    if (FAILED(hr))
    {
        return nullptr;
    }
    format.format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    state.formats.push_back(format);
    return format.format;
}

static bool font_exists(const wchar_t* family)
{
    IDWriteFontCollection* fonts = nullptr;
    if (FAILED(state.dwrite_factory->GetSystemFontCollection(&fonts, FALSE)))
    {
        return false;
    }
    UINT32 index = 0;
    BOOL exists = FALSE;
    fonts->FindFamilyName(family, &index, &exists);
    fonts->Release();
    return exists != FALSE;
}

// The first family that is installed, or the last one if none is.
static std::wstring first_font(const wchar_t* const* families, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (font_exists(families[i]))
        {
            return families[i];
        }
    }
    return families[count - 1];
}

static bool load_mono_face(std::string& error)
{
    IDWriteFontCollection* fonts = nullptr;
    IDWriteFontFamily* family = nullptr;
    IDWriteFont* font = nullptr;
    UINT32 index = 0;
    BOOL exists = FALSE;

    HRESULT hr = state.dwrite_factory->GetSystemFontCollection(&fonts, FALSE);
    if (SUCCEEDED(hr))
    {
        hr = fonts->FindFamilyName(state.mono_font.c_str(), &index, &exists);
    }
    if (SUCCEEDED(hr) && !exists)
    {
        hr = DWRITE_E_NOFONT;
    }
    if (SUCCEEDED(hr))
    {
        hr = fonts->GetFontFamily(index, &family);
    }
    if (SUCCEEDED(hr))
    {
        hr = family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                          DWRITE_FONT_STYLE_NORMAL, &font);
    }
    if (SUCCEEDED(hr))
    {
        hr = font->CreateFontFace(&state.mono_face);
    }
    release(font);
    release(family);
    release(fonts);
    if (FAILED(hr))
    {
        return fail(error, "loading the fixed-width font", hr);
    }

    state.mono_face->GetMetrics(&state.mono_metrics);
    UINT32 codepoints[GLYPH_TABLE_SIZE] = {};
    for (UINT32 i = 0; i < GLYPH_TABLE_SIZE; i++)
    {
        codepoints[i] = i;
    }
    state.mono_face->GetGlyphIndices(codepoints, GLYPH_TABLE_SIZE, state.glyph_table);
    DWRITE_GLYPH_METRICS glyph = {};
    state.mono_face->GetDesignGlyphMetrics(&state.glyph_table['0'], 1, &glyph, FALSE);
    state.mono_advance = (float)glyph.advanceWidth / (float)state.mono_metrics.designUnitsPerEm;
    return true;
}

static bool save_bitmap(IWICBitmap* bitmap, const char* path, std::string& error)
{
    std::wstring wide_path = to_wide(path);
    UINT width = 0;
    UINT height = 0;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;

    // Each step runs only if every step before it succeeded.
    HRESULT hr = bitmap->GetSize(&width, &height);
    if (SUCCEEDED(hr))
    {
        hr = state.wic_factory->CreateStream(&stream);
    }
    if (SUCCEEDED(hr))
    {
        hr = stream->InitializeFromFilename(wide_path.c_str(), GENERIC_WRITE);
    }
    if (SUCCEEDED(hr))
    {
        hr = state.wic_factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    }
    if (SUCCEEDED(hr))
    {
        hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    }
    if (SUCCEEDED(hr))
    {
        hr = encoder->CreateNewFrame(&frame, nullptr);
    }
    if (SUCCEEDED(hr))
    {
        hr = frame->Initialize(nullptr);
    }
    if (SUCCEEDED(hr))
    {
        hr = frame->SetSize(width, height);
    }
    if (SUCCEEDED(hr))
    {
        hr = frame->SetPixelFormat(&format);
    }
    if (SUCCEEDED(hr))
    {
        hr = frame->WriteSource(bitmap, nullptr);
    }
    if (SUCCEEDED(hr))
    {
        hr = frame->Commit();
    }
    if (SUCCEEDED(hr))
    {
        hr = encoder->Commit();
    }

    release(frame);
    release(encoder);
    release(stream);
    return SUCCEEDED(hr) || fail(error, "saving a PNG", hr);
}

// Always returns false, so a caller can return it.
static bool fail(std::string& error, const char* what, HRESULT hr)
{
    char message[128] = {};
    snprintf(message, sizeof(message), "%s failed: 0x%08lx", what, (unsigned long)hr);
    error = message;
    return false;
}

static void release(IUnknown* object)
{
    if (object != nullptr)
    {
        object->Release();
    }
}

static std::wstring to_wide(std::string_view text)
{
    std::wstring wide;
    if (text.empty())
    {
        return wide;
    }
    int len = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    wide.resize((size_t)len);
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), len);
    return wide;
}

// Offsets in UTF-8 to positions in UTF-16, and back.
static UINT32 to_unit(std::string_view text, int offset)
{
    UINT32 unit = 0;
    int i = 0;
    while (i < offset && i < (int)text.size())
    {
        unit += mado_utf8_next(text, i) >= 0x10000 ? 2 : 1;
    }
    return unit;
}

static int to_offset(std::string_view text, UINT32 unit)
{
    UINT32 position = 0;
    int i = 0;
    while (position < unit && i < (int)text.size())
    {
        position += mado_utf8_next(text, i) >= 0x10000 ? 2 : 1;
    }
    return i;
}

static D2D1_COLOR_F d2d_color(MadoColor color)
{
    return { (float)color.r * COLOR_SCALE, (float)color.g * COLOR_SCALE,
             (float)color.b * COLOR_SCALE, (float)color.a * COLOR_SCALE };
}

static D2D1_RECT_F d2d_rect(MadoRect rect)
{
    return { rect.x, rect.y, rect.x + rect.width, rect.y + rect.height };
}
