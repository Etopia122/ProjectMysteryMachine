// Player settings: scooby.ini in the program's folder (pc_base_path), which
// the launcher writes. Plain "[section]" headers and "key = value" lines;
// settings are looked up as "section.key". A missing file or key gives the
// caller's default, so the game runs the same without one. PC_SETTINGS=<file>
// reads another file instead.
#include "pc_platform.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

// Where a changed setting goes: the same file the game read at startup.
static std::string settings_path()
{
    const char* env = getenv("PC_SETTINGS");
    return env ? std::string(env) : std::string(pc_base_path()) + "scooby.ini";
}

// Bumped by every setter, so values a frame cached (brightness, draw
// distance, ...) are read again the next time they are used.
static int s_revision = 1;

static std::map<std::string, std::string>& settings()
{
    static std::map<std::string, std::string> s_map;
    static bool s_loaded;
    if (s_loaded)
    {
        return s_map;
    }
    s_loaded = true;
    std::string path = settings_path();
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        return s_map;
    }
    char line[512];
    std::string section;
    while (fgets(line, sizeof(line), f))
    {
        char* s = line;
        while (isspace((unsigned char)*s))
        {
            s++;
        }
        char* end = s + strlen(s);
        while (end > s && isspace((unsigned char)end[-1]))
        {
            *--end = 0;
        }
        if (!*s || *s == ';' || *s == '#')
        {
            continue;
        }
        if (*s == '[')
        {
            char* close = strchr(s, ']');
            section.assign(s + 1, close ? close : end);
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq)
        {
            continue;
        }
        char* k = eq;
        while (k > s && isspace((unsigned char)k[-1]))
        {
            k--;
        }
        char* v = eq + 1;
        while (isspace((unsigned char)*v))
        {
            v++;
        }
        std::string key = section.empty() ? std::string(s, k) : section + "." + std::string(s, k);
        for (char& c : key)
        {
            c = (char)tolower((unsigned char)c);
        }
        s_map[key] = v;
    }
    fclose(f);
    pc_log("[settings] %s: %d settings", path.c_str(), (int)s_map.size());
    return s_map;
}

extern "C" const char* pc_setting_str(const char* key, const char* def)
{
    std::map<std::string, std::string>& m = settings();
    std::map<std::string, std::string>::const_iterator it = m.find(key);
    return it != m.end() ? it->second.c_str() : def;
}

extern "C" int pc_setting_int(const char* key, int def)
{
    const char* v = pc_setting_str(key, NULL);
    return v && *v ? atoi(v) : def;
}

// graphics.fps: 60, or 30 as on the GameCube (PC_FPS=<n> overrides, for test
// runs).
extern "C" int pc_game_fps(void)
{
    static int fps;
    if (!fps)
    {
        const char* env = getenv("PC_FPS");
        fps = env ? atoi(env) : pc_setting_int("graphics.fps", 30);
        fps = fps == 60 ? 60 : 30;
    }
    return fps;
}

extern "C" float pc_setting_float(const char* key, float def)
{
    const char* v = pc_setting_str(key, NULL);
    return v && *v ? (float)atof(v) : def;
}

extern "C" int pc_settings_revision(void)
{
    return s_revision;
}

// Writes one key to scooby.ini, keeping the launcher's comments and every
// other key as they are. The running game uses the new value at once: the
// caches compare pc_settings_revision.
extern "C" int pc_setting_set_str(const char* key, const char* value)
{
    if (!key || !value)
    {
        return 0;
    }
    std::string k = key;
    for (char& c : k)
    {
        c = (char)tolower((unsigned char)c);
    }
    settings()[k] = value;
    s_revision++;
    std::string path = settings_path();
    size_t dot = k.find('.');
    std::string section = dot == std::string::npos ? std::string() : k.substr(0, dot);
    std::string name = dot == std::string::npos ? k : k.substr(dot + 1);
#ifdef _WIN32
    if (!WritePrivateProfileStringA(section.c_str(), name.c_str(), value, path.c_str()))
    {
        pc_log("[settings] could not write %s to %s", k.c_str(), path.c_str());
        return 0;
    }
    pc_log("[settings] %s = %s", k.c_str(), value);
    return 1;
#else
    // The in-memory value is live; only this platform has no ini writer.
    pc_log("[settings] %s = %s (not saved to a file)", k.c_str(), value);
    return 0;
#endif
}

extern "C" int pc_setting_set_int(const char* key, int value)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    return pc_setting_set_str(key, text);
}

extern "C" int pc_setting_set_float(const char* key, float value)
{
    char text[32];
    snprintf(text, sizeof(text), "%.2f", value);
    return pc_setting_set_str(key, text);
}
