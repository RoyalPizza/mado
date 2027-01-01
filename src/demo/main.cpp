#include "demo/demo_app.hpp"
#include "demo/demo_bench.hpp"
#include "demo/demo_fuzz.hpp"
#include "demo/demo_script.hpp"
#include "demo/log.hpp"
#include "mado.hpp"

#include <windows.h>
#include <crtdbg.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>

#include <cstdlib>
#include <string>

// The window side of an app that uses Mado, in plain Win32: copy this file to start a new app.

constexpr const wchar_t* WINDOW_CLASS = L"MadoDemo";
constexpr const wchar_t* WINDOW_TITLE = L"Mado demo";
constexpr int WINDOW_WIDTH = 1100; // at 100% scale
constexpr int WINDOW_HEIGHT = 720;
constexpr int MIN_WINDOW_WIDTH = 640;
constexpr int MIN_WINDOW_HEIGHT = 400;
constexpr float BASE_DPI = 96.0f;
constexpr float RESIZE_BORDER = 6.0f; // inside the window's edge, at 100% scale
// Stops Windows from painting its own frame when the window gains or loses focus.
constexpr LPARAM NO_FRAME_REPAINT = -1;

struct KeyMap
{
    WPARAM virtual_key;
    MadoKey key;
};

static constexpr KeyMap KEY_MAP[] = {
    { VK_RETURN, MadoKey::ENTER },   { VK_ESCAPE, MadoKey::ESCAPE },
    { VK_BACK, MadoKey::BACKSPACE }, { VK_DELETE, MadoKey::DELETE_KEY },
    { VK_TAB, MadoKey::TAB },        { VK_SPACE, MadoKey::SPACE },
    { VK_LEFT, MadoKey::LEFT },      { VK_RIGHT, MadoKey::RIGHT },
    { VK_UP, MadoKey::UP },          { VK_DOWN, MadoKey::DOWN },
    { VK_HOME, MadoKey::HOME },      { VK_END, MadoKey::END },
    { VK_PRIOR, MadoKey::PAGE_UP },  { VK_NEXT, MadoKey::PAGE_DOWN },
    { VK_MENU, MadoKey::ALT },
};

static HWND window = nullptr;
static bool running = true;
static int buttons_down = 0;
static bool tracking_mouse = false;
static bool tracking_frame = false;
static wchar_t high_surrogate = 0;
static DemoApp app;

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
static bool create_window(HINSTANCE instance, bool bench);
static void draw_frame();
static float window_scale();
static LRESULT hit_test(LPARAM lparam);
static void on_calc_size(WPARAM wparam, LPARAM lparam);
static void on_maximize_button(UINT msg, LPARAM lparam);
static void on_mouse_move(LPARAM lparam);
static void on_mouse_down(MadoMouse button, LPARAM lparam, int clicks);
static void on_mouse_up(MadoMouse button);
static void on_char(wchar_t unit);
static void on_dpi_changed(const RECT* suggested);
static void place_input_method();
static MadoKey find_key(WPARAM virtual_key);
static int modifiers_held();
static bool read_clipboard(std::string& text);
static void write_clipboard(const std::string& text);
static double seconds_now();

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    if (__argc > 1)
    {
        // Run by a script: a failed assert ends the program instead of waiting for a click.
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
        _set_error_mode(_OUT_TO_STDERR);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    }

    // mado-demo --bench <scene or all> <width> <height> <scale>
    // mado-demo --script <file>
    // mado-demo --fuzz <seed> <frames>
    bool bench = __argc >= 6 && wcscmp(__wargv[1], L"--bench") == 0;
    bool script = __argc >= 3 && wcscmp(__wargv[1], L"--script") == 0;
    if (!create_window(instance, bench))
    {
        return 1;
    }
    if (!mado_init(window))
    {
        log_error("starting Mado: %s", mado_error());
        return 1;
    }
    mado_set_clipboard(read_clipboard, write_clipboard);
    if (__argc >= 4 && wcscmp(__wargv[1], L"--fuzz") == 0)
    {
        bool ok = demo_fuzz_run((unsigned)_wtoi(__wargv[2]), _wtoi(__wargv[3]));
        mado_shutdown();
        return ok ? 0 : 1;
    }
    if (script)
    {
        bool ok = demo_script_run(__wargv[2]);
        mado_shutdown();
        return ok ? 0 : 1;
    }
    if (bench)
    {
        bool ok = bench_run(window, __wargv[2], _wtoi(__wargv[3]), _wtoi(__wargv[4]),
                            (float)_wtof(__wargv[5]));
        mado_shutdown();
        return ok ? 0 : 1;
    }

    demo_app_init(app);
    ShowWindow(window, show);
    while (running)
    {
        MSG msg = {};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        int wait = IsIconic(window) ? -1 : mado_wait_ms(seconds_now());
        if (running && wait == 0)
        {
            draw_frame();
            DwmFlush(); // at most one frame per screen refresh
            continue;
        }
        // Background work: pass its event handles here too.
        MsgWaitForMultipleObjectsEx(0, nullptr, wait < 0 ? INFINITE : (DWORD)wait, QS_ALLINPUT,
                                    MWMO_INPUTAVAILABLE);
    }
    return 0;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg)
    {
        // Drawn from here and not only from the main loop, because Windows runs its own loop
        // while the window is being moved or resized.
        case WM_PAINT:
            ValidateRect(hwnd, nullptr);
            mado_invalidate();
            draw_frame();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_NCCALCSIZE:
            on_calc_size(wparam, lparam);
            return 0;

        case WM_NCHITTEST:
            return hit_test(lparam);

        case WM_NCACTIVATE:
            return DefWindowProcW(hwnd, msg, wparam, NO_FRAME_REPAINT);

        // Windows only shows the snap layouts over a maximize button of its own, so ours claims
        // to be one and its mouse messages come here.
        case WM_NCMOUSEMOVE:
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
        case WM_NCLBUTTONUP:
            if (wparam == HTMAXBUTTON)
            {
                on_maximize_button(msg, lparam);
                return 0;
            }
            break;
        case WM_NCMOUSELEAVE:
            tracking_frame = false;
            mado_mouse_leave();
            return 0;

        case WM_GETMINMAXINFO:
        {
            MINMAXINFO* info = (MINMAXINFO*)lparam;
            info->ptMinTrackSize.x = (LONG)((float)MIN_WINDOW_WIDTH * window_scale());
            info->ptMinTrackSize.y = (LONG)((float)MIN_WINDOW_HEIGHT * window_scale());
            return 0;
        }

        case WM_SIZE:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

        case WM_DPICHANGED:
            on_dpi_changed((const RECT*)lparam);
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lparam) == HTCLIENT)
            {
                return TRUE; // set after each frame, in draw_frame
            }
            break;

        case WM_MOUSEMOVE:
            on_mouse_move(lparam);
            return 0;
        case WM_MOUSELEAVE:
            tracking_mouse = false;
            mado_mouse_leave();
            return 0;

        case WM_LBUTTONDOWN:
            on_mouse_down(MadoMouse::LEFT, lparam, 1);
            return 0;
        case WM_LBUTTONDBLCLK:
            on_mouse_down(MadoMouse::LEFT, lparam, 2);
            return 0;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            on_mouse_down(MadoMouse::RIGHT, lparam, 1);
            return 0;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
            on_mouse_down(MadoMouse::MIDDLE, lparam, 1);
            return 0;
        case WM_LBUTTONUP:
            on_mouse_up(MadoMouse::LEFT);
            return 0;
        case WM_RBUTTONUP:
            on_mouse_up(MadoMouse::RIGHT);
            return 0;
        case WM_MBUTTONUP:
            on_mouse_up(MadoMouse::MIDDLE);
            return 0;

        case WM_MOUSEWHEEL:
            mado_mouse_wheel(0.0f, (float)GET_WHEEL_DELTA_WPARAM(wparam) / (float)WHEEL_DELTA);
            return 0;
        case WM_MOUSEHWHEEL:
            mado_mouse_wheel((float)GET_WHEEL_DELTA_WPARAM(wparam) / (float)WHEEL_DELTA, 0.0f);
            return 0;

        case WM_CAPTURECHANGED:
            if (buttons_down != 0 && (HWND)lparam != hwnd)
            {
                buttons_down = 0;
                mado_focus_lost();
            }
            return 0;

        case WM_KILLFOCUS:
            buttons_down = 0;
            mado_focus_lost();
            return 0;

        case WM_KEYDOWN:
            mado_key_down(find_key(wparam), modifiers_held());
            return 0;

        // Alt+F4 and Alt+Space keep their Windows meaning.
        case WM_SYSKEYDOWN:
            if ((wparam == VK_F4 || wparam == VK_SPACE) && GetKeyState(VK_MENU) < 0)
            {
                break;
            }
            mado_key_down(find_key(wparam), modifiers_held());
            return 0;
        case WM_SYSCHAR:
            if (wparam == VK_SPACE)
            {
                break;
            }
            return 0; // no beep for Alt with a letter

        case WM_KEYUP:
        case WM_SYSKEYUP:
            mado_key_up(find_key(wparam), modifiers_held());
            return 0;

        case WM_CHAR:
            on_char((wchar_t)wparam);
            return 0;

        case WM_DESTROY:
            mado_shutdown();
            running = false;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static bool create_window(HINSTANCE instance, bool bench)
{
    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_DBLCLKS;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.lpszClassName = WINDOW_CLASS;
    if (RegisterClassExW(&window_class) == 0)
    {
        log_error("RegisterClassExW failed: %lu", GetLastError());
        return false;
    }
    DWORD style = bench ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    window = CreateWindowExW(0, WINDOW_CLASS, WINDOW_TITLE, style, CW_USEDEFAULT, CW_USEDEFAULT,
                             WINDOW_WIDTH, WINDOW_HEIGHT, nullptr, nullptr, instance, nullptr);
    if (window == nullptr)
    {
        log_error("CreateWindowExW failed: %lu", GetLastError());
        return false;
    }
    SetWindowPos(window, nullptr, 0, 0, (int)((float)WINDOW_WIDTH * window_scale()),
                 (int)((float)WINDOW_HEIGHT * window_scale()),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    return true;
}

static void draw_frame()
{
    RECT client = {};
    GetClientRect(window, &client);
    if (client.right == 0 || client.bottom == 0)
    {
        return;
    }
    mado_begin_frame(client.right, client.bottom, window_scale(), seconds_now());
    demo_app_frame(app, client.right, client.bottom, IsZoomed(window) != FALSE);
    if (!mado_end_frame())
    {
        log_error("drawing: %s", mado_error());
    }

    const LPCWSTR CURSORS[] = { IDC_ARROW, IDC_IBEAM, IDC_HAND, IDC_SIZEWE, IDC_SIZENS };
    SetCursor(LoadCursorW(nullptr, CURSORS[(int)mado_cursor()]));
    place_input_method();

    // After the frame, because these send messages that may draw another.
    if (app.title.minimize)
    {
        ShowWindow(window, SW_MINIMIZE);
    }
    else if (app.title.maximize)
    {
        ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
    }
    else if (app.title.close || app.quit)
    {
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
}

static float window_scale()
{
    return (float)GetDpiForWindow(window) / BASE_DPI;
}

static LRESULT hit_test(LPARAM lparam)
{
    POINT point = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
    ScreenToClient(window, &point);
    RECT client = {};
    GetClientRect(window, &client);

    if (!IsZoomed(window))
    {
        // Which third of the frame, as a row and column into this table.
        static constexpr LRESULT EDGES[3][3] = {
            { HTTOPLEFT, HTTOP, HTTOPRIGHT },
            { HTLEFT, HTCLIENT, HTRIGHT },
            { HTBOTTOMLEFT, HTBOTTOM, HTBOTTOMRIGHT },
        };
        LONG border = (LONG)(RESIZE_BORDER * window_scale());
        int column = point.x < border ? 0 : (point.x >= client.right - border ? 2 : 1);
        int row = point.y < border ? 0 : (point.y >= client.bottom - border ? 2 : 1);
        if (EDGES[row][column] != HTCLIENT)
        {
            return EDGES[row][column];
        }
    }

    // With a menu or dialog open, a click on the title bar closes the menu or does nothing.
    if (mado_popup_open())
    {
        return HTCLIENT;
    }
    if (mado_contains(app.title.maximize_button, (float)point.x, (float)point.y))
    {
        return HTMAXBUTTON;
    }
    return mado_contains(app.drag_area, (float)point.x, (float)point.y) ? HTCAPTION : HTCLIENT;
}

// The whole window is ours to draw: no title bar or border from Windows.
static void on_calc_size(WPARAM wparam, LPARAM lparam)
{
    if (wparam == TRUE && IsZoomed(window))
    {
        // A maximized window hangs over the screen's edges by its frame: pull it back in.
        RECT* rect = &((NCCALCSIZE_PARAMS*)lparam)->rgrc[0];
        UINT dpi = GetDpiForWindow(window);
        int frame = GetSystemMetricsForDpi(SM_CXFRAME, dpi) +
                    GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        InflateRect(rect, -frame, -frame);
    }
}

static void on_maximize_button(UINT msg, LPARAM lparam)
{
    if (!tracking_frame)
    {
        TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0 };
        tracking_frame = TrackMouseEvent(&track) != FALSE;
    }
    POINT point = { GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
    ScreenToClient(window, &point);
    mado_mouse_move((float)point.x, (float)point.y);
    if (msg == WM_NCLBUTTONDOWN || msg == WM_NCLBUTTONDBLCLK)
    {
        mado_mouse_down(MadoMouse::LEFT, 1);
    }
    else if (msg == WM_NCLBUTTONUP)
    {
        mado_mouse_up(MadoMouse::LEFT);
    }
}

static void on_mouse_move(LPARAM lparam)
{
    if (!tracking_mouse)
    {
        TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, window, 0 };
        tracking_mouse = TrackMouseEvent(&track) != FALSE;
    }
    mado_mouse_move((float)GET_X_LPARAM(lparam), (float)GET_Y_LPARAM(lparam));
}

static void on_mouse_down(MadoMouse button, LPARAM lparam, int clicks)
{
    // Captured, so a drag that leaves the window still ends here.
    if (buttons_down == 0)
    {
        SetCapture(window);
    }
    buttons_down |= 1 << (int)button;
    mado_mouse_move((float)GET_X_LPARAM(lparam), (float)GET_Y_LPARAM(lparam));
    mado_mouse_down(button, clicks);
}

static void on_mouse_up(MadoMouse button)
{
    buttons_down &= ~(1 << (int)button);
    mado_mouse_up(button);
    if (buttons_down == 0)
    {
        ReleaseCapture();
    }
}

static void on_char(wchar_t unit)
{
    // Characters past U+FFFF, such as emoji, arrive as two halves.
    if (IS_HIGH_SURROGATE(unit))
    {
        high_surrogate = unit;
        return;
    }
    uint32_t codepoint = unit;
    if (IS_LOW_SURROGATE(unit))
    {
        if (high_surrogate == 0)
        {
            return;
        }
        codepoint =
            0x10000 + (((uint32_t)high_surrogate - 0xD800) << 10) + ((uint32_t)unit - 0xDC00);
    }
    high_surrogate = 0;
    mado_char(codepoint);
}

static void on_dpi_changed(const RECT* suggested)
{
    SetWindowPos(window, nullptr, suggested->left, suggested->top,
                 suggested->right - suggested->left, suggested->bottom - suggested->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(window, nullptr, FALSE);
}

// Puts the window an input method types into (Japanese and others) at the caret.
static void place_input_method()
{
    MadoRect caret;
    HIMC context = mado_caret(caret) ? ImmGetContext(window) : nullptr;
    if (context == nullptr)
    {
        return;
    }
    COMPOSITIONFORM form = {};
    form.dwStyle = CFS_POINT;
    form.ptCurrentPos = { (LONG)caret.x, (LONG)caret.y };
    ImmSetCompositionWindow(context, &form);
    ImmReleaseContext(window, context);
}

static MadoKey find_key(WPARAM virtual_key)
{
    if (virtual_key >= 'A' && virtual_key <= 'Z')
    {
        return (MadoKey)((int)MadoKey::A + (int)(virtual_key - 'A'));
    }
    if (virtual_key >= '0' && virtual_key <= '9')
    {
        return (MadoKey)((int)MadoKey::DIGIT_0 + (int)(virtual_key - '0'));
    }
    if (virtual_key >= VK_F1 && virtual_key <= VK_F12)
    {
        return (MadoKey)((int)MadoKey::F1 + (int)(virtual_key - VK_F1));
    }
    for (const KeyMap& map : KEY_MAP)
    {
        if (map.virtual_key == virtual_key)
        {
            return map.key;
        }
    }
    return MadoKey::NONE;
}

static int modifiers_held()
{
    int modifiers = 0;
    modifiers |= GetKeyState(VK_CONTROL) < 0 ? MADO_CTRL : 0;
    modifiers |= GetKeyState(VK_SHIFT) < 0 ? MADO_SHIFT : 0;
    modifiers |= GetKeyState(VK_MENU) < 0 ? MADO_ALT : 0;
    return modifiers;
}

static bool read_clipboard(std::string& text)
{
    if (!OpenClipboard(window))
    {
        return false;
    }
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* wide = data != nullptr ? (const wchar_t*)GlobalLock(data) : nullptr;
    if (wide != nullptr)
    {
        int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
        text.resize((size_t)len);
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, text.data(), len, nullptr, nullptr);
        text.resize((size_t)len - 1); // without the ending zero
        GlobalUnlock(data);
    }
    CloseClipboard();
    return wide != nullptr;
}

static void write_clipboard(const std::string& text)
{
    int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, (size_t)len * sizeof(wchar_t));
    wchar_t* wide = data != nullptr ? (wchar_t*)GlobalLock(data) : nullptr;
    if (wide == nullptr)
    {
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide, len);
    GlobalUnlock(data);

    bool taken = false;
    if (OpenClipboard(window))
    {
        EmptyClipboard();
        taken = SetClipboardData(CF_UNICODETEXT, data) != nullptr; // the clipboard owns it now
        CloseClipboard();
    }
    if (!taken)
    {
        GlobalFree(data);
    }
}

static double seconds_now()
{
    LARGE_INTEGER frequency = {};
    LARGE_INTEGER now = {};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)frequency.QuadPart;
}
