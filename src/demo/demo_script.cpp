#include "demo/demo_script.hpp"

#include "demo/demo_app.hpp"
#include "demo/log.hpp"
#include "mado.hpp"
#include "mado_internal.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

constexpr double FRAME_TIME = 1.0 / 120.0;
// A script step settles in far fewer frames than this unless something redraws forever.
constexpr int MOST_FRAMES = 1000;

struct ScriptKey
{
    const char* name;
    MadoKey key;
};

static constexpr ScriptKey KEYS[] = {
    { "enter", MadoKey::ENTER },
    { "escape", MadoKey::ESCAPE },
    { "tab", MadoKey::TAB },
    { "space", MadoKey::SPACE },
    { "left", MadoKey::LEFT },
    { "right", MadoKey::RIGHT },
    { "up", MadoKey::UP },
    { "down", MadoKey::DOWN },
    { "home", MadoKey::HOME },
    { "end", MadoKey::END },
    { "pagedown", MadoKey::PAGE_DOWN },
    { "pageup", MadoKey::PAGE_UP },
    { "backspace", MadoKey::BACKSPACE },
    { "delete", MadoKey::DELETE_KEY },
    { "alt", MadoKey::ALT },
    { "f2", MadoKey::F2 },
    { "f10", MadoKey::F10 },
};

struct Script
{
    DemoApp app;
    double time = 1.0;
    int width = 1200;
    int height = 800;
    float scale = 1.0f;
};

static bool run_line(Script& script, const std::string& line);
static bool settle(Script& script);
static bool frame(Script& script);
static bool wait(Script& script, double seconds);
static void press(MadoMouse button, int clicks);
static bool press_key(std::string name);

bool demo_script_run(const wchar_t* path)
{
    FILE* file = _wfopen(path, L"rb");
    if (file == nullptr)
    {
        log_error("can't open the script");
        return false;
    }
    std::vector<std::string> lines;
    std::array<char, 1024> buffer;
    while (fgets(buffer.data(), (int)buffer.size(), file) != nullptr)
    {
        std::string line = buffer.data();
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        {
            line.pop_back();
        }
        lines.push_back(line);
    }
    fclose(file);

    Script script;
    demo_app_init(script.app);
    for (size_t i = 0; i < lines.size(); i++)
    {
        if (!run_line(script, lines[i]) || !settle(script))
        {
            log_error("script line %d: %s (%s)", (int)i + 1, lines[i].c_str(), mado_error());
            return false;
        }
    }
    return true;
}

static bool run_line(Script& script, const std::string& line)
{
    size_t space = line.find(' ');
    std::string command = line.substr(0, space);
    std::string rest = space == std::string::npos ? "" : line.substr(space + 1);
    float x = 0.0f;
    float y = 0.0f;
    int numbers = sscanf(rest.c_str(), "%f %f", &x, &y);

    if (command.empty() || command[0] == '#')
    {
        return true;
    }
    if (command == "size")
    {
        mado_request_frame();
        return sscanf(rest.c_str(), "%d %d %f", &script.width, &script.height, &script.scale) == 3;
    }
    if (command == "text")
    {
        int i = 0;
        while (i < (int)rest.size())
        {
            mado_char(mado_utf8_next(rest, i));
        }
        return true;
    }
    if (command == "key")
    {
        return press_key(rest);
    }
    if (command == "check")
    {
        return mado_check_picture();
    }
    if (command == "png")
    {
        return mado_save_png(rest.c_str());
    }
    if (command == "down")
    {
        mado_mouse_down(MadoMouse::LEFT, 1);
        return true;
    }
    if (command == "up")
    {
        mado_mouse_up(MadoMouse::LEFT);
        return true;
    }
    if (command == "wheel" && numbers >= 1)
    {
        mado_mouse_wheel(0.0f, x);
        return true;
    }
    if (command == "wait" && numbers >= 1)
    {
        return wait(script, (double)x / 1000.0);
    }
    if (numbers < 2)
    {
        return false;
    }

    mado_mouse_move(x, y);
    if (command == "move")
    {
        return true;
    }
    if (!settle(script))
    {
        return false;
    }
    if (command == "click" || command == "double")
    {
        press(MadoMouse::LEFT, command == "double" ? 2 : 1);
        return true;
    }
    if (command == "right")
    {
        press(MadoMouse::RIGHT, 1);
        return true;
    }
    return false;
}

// Builds frames until the app would go to sleep.
static bool settle(Script& script)
{
    for (int i = 0; i < MOST_FRAMES; i++)
    {
        if (mado_wait_ms(script.time) != 0)
        {
            return true;
        }
        if (!frame(script))
        {
            return false;
        }
    }
    log_error("it never stops asking for frames");
    return false;
}

static bool frame(Script& script)
{
    mado_begin_frame(script.width, script.height, script.scale, script.time);
    demo_app_frame(script.app, script.width, script.height, false);
    script.time += FRAME_TIME;
    return mado_end_frame();
}

static bool wait(Script& script, double seconds)
{
    double end = script.time + seconds;
    while (true)
    {
        int next = mado_wait_ms(script.time);
        if (next < 0 || script.time + (double)next / 1000.0 > end)
        {
            script.time = end;
            return true;
        }
        script.time += (double)next / 1000.0;
        if (!frame(script))
        {
            return false;
        }
    }
}

// Down and up before the next frame, as a quick click on a busy computer would be.
static void press(MadoMouse button, int clicks)
{
    mado_mouse_down(button, clicks);
    mado_mouse_up(button);
}

static bool press_key(std::string name)
{
    struct Modifier
    {
        const char* name;
        int value;
    };
    static constexpr Modifier MODIFIERS[] = { { "ctrl+", MADO_CTRL },
                                              { "shift+", MADO_SHIFT },
                                              { "alt+", MADO_ALT } };
    int modifiers = 0;
    for (const Modifier& modifier : MODIFIERS)
    {
        if (name.rfind(modifier.name, 0) == 0)
        {
            modifiers |= modifier.value;
            name.erase(0, strlen(modifier.name));
        }
    }

    MadoKey key = MadoKey::NONE;
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
    {
        key = (MadoKey)((int)MadoKey::A + (name[0] - 'a'));
    }
    for (const ScriptKey& entry : KEYS)
    {
        if (name == entry.name)
        {
            key = entry.key;
        }
    }
    mado_key_down(key, modifiers);
    mado_key_up(key, 0);
    return key != MadoKey::NONE;
}
