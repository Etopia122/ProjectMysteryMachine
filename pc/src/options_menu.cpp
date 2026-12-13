// In-game options menu: the port's own settings (display, graphics, controls)
// without going back to the launcher. F2 opens it on PC. Up/Down choose a row,
// Left/Right change it, Tab (or a click) changes page, Esc/B closes. The mouse
// can hover rows, click values and use the wheel.
//
// Every change is written to scooby.ini at once (pc_setting_set_*), and the
// game uses it on the next frame: brightness, draw distances, field of view,
// HUD layout and stick swap read their caches again. Settings the engine fixed
// at startup (frame rate, shadows, filtering, antialiasing) say so and apply on
// the next start.
#include "pc_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

namespace {

// ---------------------------------------------------------------- settings
enum Page { PAGE_DISPLAY, PAGE_GRAPHICS, PAGE_CONTROLS, PAGE_COUNT };

struct Item
{
    const char* label;
    int section;
};

static const Item kItems[PAGE_COUNT][8] = {
    { { "DISPLAY MODE", 0 }, { "RESOLUTION", 0 }, { "VSYNC", 0 }, { "ASPECT", 1 }, { "HUD LAYOUT", 1 } },
    { { "DRAW DISTANCE", 0 }, { "EFFECTS DISTANCE", 0 }, { "SHADOW MAP", 0 }, { "FILTERING", 0 },
      { "ANTIALIASING", 0 }, { "FIELD OF VIEW", 1 }, { "BRIGHTNESS", 1 }, { "FRAME RATE", 1 } },
    { { "SWAP STICKS", 0 }, { "RUMBLE", 0 } },
};
static const int kItemCount[PAGE_COUNT] = { 5, 8, 2 };
static const char* kPages[PAGE_COUNT] = { "DISPLAY", "GRAPHICS", "CONTROLS" };
static const char* kSections[PAGE_COUNT][2] = {
    { "WINDOW", "PICTURE" },
    { "DETAIL", "VIEW" },
    { "CONTROLLER", NULL },
};
static const int kSectionCount[PAGE_COUNT] = { 2, 2, 1 };

static const char* kDescriptions[PAGE_COUNT][8] = {
    { "HOW THE GAME WINDOW FILLS THE SCREEN", "WINDOW SIZE OR FULLSCREEN PICTURE SIZE",
      "STOPS TEARING, MAY ADD INPUT DELAY", "SHAPE OF THE 3D VIEW, AUTO FITS THE WINDOW",
      "WIDE MOVES THE HUD TO THE SCREEN EDGES" },
    { "HOW FAR THE CAMERA SEES, LOWER IS FASTER", "HOW FAR SMOKE AND PARTICLES ARE DRAWN",
      "SHADOW DETAIL, HIGHER COSTS MORE", "TEXTURE SHARPNESS AT ANGLES", "SMOOTH EDGES, NEEDS A RESTART",
      "EXTRA VIEW WIDTH IN DEGREES", "SCALES THE FINISHED PICTURE", "30 AS ON GAMECUBE, OR 60" },
    { "MOVE WITH THE RIGHT STICK INSTEAD", "CONTROLLER VIBRATION" },
};

static const char* kModeValues[] = { "windowed", "borderless", "fullscreen" };
static const char* kModeLabels[] = { "WINDOWED", "BORDERLESS", "FULLSCREEN" };
static const char* kAspectValues[] = { "auto", "4:3", "16:9", "16:10", "21:9" };
static const char* kAspectLabels[] = { "AUTO", "4:3", "16:9", "16:10", "21:9" };
static const int kShadowValues[] = { 256, 512, 1024, 2048 };
static const struct
{
    int trilinear, anisotropy;
    const char* label;
} kFilters[] = {
    { 0, 1, "ORIGINAL" }, { 1, 1, "TRILINEAR" }, { 1, 4, "ANISO 4X" }, { 1, 8, "ANISO 8X" }, { 1, 16, "ANISO 16X" },
};
static const int kMsaaValues[] = { 0, 2, 4, 8 };
static const char* kMsaaLabels[] = { "OFF", "2X", "4X", "8X" };

// Common window sizes, 4:3 and wide. The player's own size is added when it is
// not one of these, so opening the menu never loses it.
static const int kBaseRes[][2] = {
    { 960, 720 },   { 1024, 768 },  { 1280, 720 },  { 1280, 960 },  { 1366, 768 },
    { 1440, 1080 }, { 1600, 900 },  { 1600, 1200 }, { 1920, 1080 }, { 1920, 1440 },
    { 2560, 1440 }, { 2560, 1920 }, { 3840, 2160 },
};
static struct
{
    int w, h;
} s_res[16];
static int s_resCount;

struct Values
{
    int mode;       // kModeValues
    int res;        // s_res
    int vsync;
    int aspect;     // kAspectValues
    int hud;        // 0 wide, 1 classic
    int fps;        // 0: 30, 1: 60
    int draw;       // quarter steps, 4-32 (1.00-8.00)
    int effects;    // quarter steps
    int fov;        // 0-30 degrees
    int brightness; // twentieths, 10-40 (0.50-2.00)
    int shadow;     // kShadowValues
    int filter;     // kFilters
    int msaa;       // kMsaaValues
    int sticks;     // 0 normal, 1 swapped
    int rumble;
};
static Values s_val;

static int s_page = PAGE_DISPLAY;
static int s_cursor[PAGE_COUNT];
static bool s_open;
static std::string s_status;
static unsigned int s_statusUntil;
static bool s_statusError;

// ---------------------------------------------------------------- layout
struct Rect
{
    float x, y, w, h;
};
static Rect s_tabHit[PAGE_COUNT];
static Rect s_rowHit[8];
static Rect s_valHit[8];
static Rect s_closeHit;
static int s_rowHits;
static int s_hoverTab = -1;
static bool s_hoverClose;
static int s_drawW, s_drawH;
static bool s_layoutValid;

// Dark panel with a warm accent, like the launcher's pages.
static const unsigned int kDim = 0x080A0DC9;
static const unsigned int kPanel = 0x141922F2;
static const unsigned int kPanelEdge = 0x3C465CFF;
static const unsigned int kText = 0xF3F6FBFF;
static const unsigned int kLabel = 0xC7CEDBFF;
static const unsigned int kMuted = 0x8B95A7FF;
static const unsigned int kAccent = 0xF6C445FF;
static const unsigned int kAccentSoft = 0xF6C44522;
static const unsigned int kSelected = 0xFFFFFF0D;
static const unsigned int kPill = 0x232B39FF;
static const unsigned int kPillEdge = 0x3A455CFF;
static const unsigned int kOnText = 0x12151BFF;
static const unsigned int kDivider = 0xFFFFFF16;
static const unsigned int kBad = 0xE86A5EFF;

static void note(const char* msg, unsigned int ms, bool error = false)
{
    s_status = msg;
    s_statusUntil = pc_ticks_ms() + ms;
    s_statusError = error;
}

static int wrap(int value, int count)
{
    return (value % count + count) % count;
}

static int index_of(const int* values, int count, int value)
{
    for (int i = 0; i < count; i++)
    {
        if (values[i] == value)
        {
            return i;
        }
    }
    return 0;
}

static bool in_rect(const Rect& r, float x, float y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static int find_resolution(int w, int h)
{
    for (int i = 0; i < s_resCount; i++)
    {
        if (s_res[i].w == w && s_res[i].h == h)
        {
            return i;
        }
    }
    return -1;
}

static void build_resolutions(int w, int h)
{
    s_resCount = 0;
    for (size_t i = 0; i < sizeof(kBaseRes) / sizeof(kBaseRes[0]) && s_resCount < 15; i++)
    {
        s_res[s_resCount].w = kBaseRes[i][0];
        s_res[s_resCount].h = kBaseRes[i][1];
        s_resCount++;
    }
    if (find_resolution(w, h) < 0 && s_resCount < 16)
    {
        s_res[s_resCount].w = w;
        s_res[s_resCount].h = h;
        s_resCount++;
    }
    s_val.res = find_resolution(w, h) < 0 ? 0 : find_resolution(w, h);
}

static void load_values()
{
    memset(&s_val, 0, sizeof(s_val));
    const char* mode = pc_setting_str("display.mode", "windowed");
    s_val.mode = !strcmp(mode, "fullscreen") ? 2 : !strcmp(mode, "borderless") ? 1 : 0;
    build_resolutions(pc_setting_int("display.width", 1280), pc_setting_int("display.height", 960));
    s_val.vsync = pc_setting_int("display.vsync", 1) != 0;
    const char* aspect = pc_setting_str("display.aspect", "auto");
    s_val.aspect = 0;
    for (int i = 0; i < 5; i++)
    {
        if (!strcmp(aspect, kAspectValues[i]))
        {
            s_val.aspect = i;
        }
    }
    s_val.hud = !strcmp(pc_setting_str("display.hud", "wide"), "classic");
    s_val.fps = pc_setting_int("graphics.fps", 30) == 60;
    int draw = (int)(pc_setting_float("graphics.draw_distance", 1.0f) * 4.0f + 0.5f);
    s_val.draw = draw < 4 ? 4 : draw > 32 ? 32 : draw;
    int effects = (int)(pc_setting_float("graphics.effects_distance", 1.0f) * 4.0f + 0.5f);
    s_val.effects = effects < 4 ? 4 : effects > 32 ? 32 : effects;
    int fov = pc_setting_int("graphics.fov", 0);
    s_val.fov = fov < 0 ? 0 : fov > 30 ? 30 : fov;
    int bright = (int)(pc_setting_float("graphics.brightness", 1.0f) * 20.0f + 0.5f);
    s_val.brightness = bright < 10 ? 10 : bright > 40 ? 40 : bright;
    s_val.shadow = index_of(kShadowValues, 4, pc_setting_int("graphics.shadow_res", 256));
    int tri = pc_setting_int("graphics.trilinear", 0);
    int aniso = pc_setting_int("graphics.anisotropy", 1);
    s_val.filter = 0;
    for (int i = 0; i < 5; i++)
    {
        if (kFilters[i].trilinear == tri && kFilters[i].anisotropy == aniso)
        {
            s_val.filter = i;
        }
    }
    s_val.msaa = index_of(kMsaaValues, 4, pc_setting_int("display.msaa", 0));
    s_val.sticks = !strcmp(pc_setting_str("controller.sticks", "normal"), "swapped");
    s_val.rumble = pc_setting_int("controller.rumble", 1) != 0;
    for (int i = 0; i < PAGE_COUNT; i++)
    {
        if (s_cursor[i] < 0 || s_cursor[i] >= kItemCount[i])
        {
            s_cursor[i] = 0;
        }
    }
}

static void apply_display()
{
    pc_display_apply(kModeValues[s_val.mode], s_res[s_val.res].w, s_res[s_val.res].h, s_val.vsync);
}

static bool is_slider(int page, int row)
{
    return page == PAGE_GRAPHICS && (row == 0 || row == 1 || row == 5 || row == 6);
}

static bool is_toggle(int page, int row)
{
    return (page == PAGE_DISPLAY && row == 2) || (page == PAGE_CONTROLS && row == 1);
}

// Values the engine fixes at startup; their row carries a RESTART tag.
static bool needs_restart(int page, int row)
{
    return page == PAGE_GRAPHICS && (row == 2 || row == 3 || row == 4 || row == 7);
}

static bool toggle_on(int page, int row)
{
    if (page == PAGE_DISPLAY)
    {
        return s_val.vsync != 0;
    }
    return s_val.rumble != 0;
}

static float slider_fraction(int page, int row)
{
    (void)page;
    switch (row)
    {
    case 0: return (s_val.draw - 4) / 28.0f;
    case 1: return (s_val.effects - 4) / 28.0f;
    case 5: return s_val.fov / 30.0f;
    case 6: return (s_val.brightness - 10) / 30.0f;
    }
    return 0.0f;
}

static void value_text(int row, char* out, int n)
{
    switch (s_page)
    {
    case PAGE_DISPLAY:
        switch (row)
        {
        case 0: snprintf(out, n, "%s", kModeLabels[s_val.mode]); break;
        case 1: snprintf(out, n, "%dX%d", s_res[s_val.res].w, s_res[s_val.res].h); break;
        case 2: snprintf(out, n, "%s", s_val.vsync ? "ON" : "OFF"); break;
        case 3: snprintf(out, n, "%s", kAspectLabels[s_val.aspect]); break;
        case 4: snprintf(out, n, "%s", s_val.hud ? "CLASSIC" : "WIDE"); break;
        }
        break;
    case PAGE_GRAPHICS:
        switch (row)
        {
        case 0: snprintf(out, n, "%.2f", s_val.draw / 4.0f); break;
        case 1: snprintf(out, n, "%.2f", s_val.effects / 4.0f); break;
        case 2: snprintf(out, n, "%d", kShadowValues[s_val.shadow]); break;
        case 3: snprintf(out, n, "%s", kFilters[s_val.filter].label); break;
        case 4: snprintf(out, n, "%s", kMsaaLabels[s_val.msaa]); break;
        case 5: snprintf(out, n, "%d DEG", s_val.fov); break;
        case 6: snprintf(out, n, "%.2f", s_val.brightness / 20.0f); break;
        case 7: snprintf(out, n, "%d", s_val.fps ? 60 : 30); break;
        }
        break;
    case PAGE_CONTROLS:
        switch (row)
        {
        case 0: snprintf(out, n, "%s", s_val.sticks ? "SWAPPED" : "NORMAL"); break;
        case 1: snprintf(out, n, "%s", s_val.rumble ? "ON" : "OFF"); break;
        }
        break;
    }
}

// Applies one change. Returns false when the setting could not be written.
static bool change(int row, int dir)
{
    bool ok = true, restart = false;
    switch (s_page)
    {
    case PAGE_DISPLAY:
        switch (row)
        {
        case 0:
            s_val.mode = wrap(s_val.mode + dir, 3);
            ok = pc_setting_set_str("display.mode", kModeValues[s_val.mode]) != 0;
            apply_display();
            break;
        case 1:
            s_val.res = wrap(s_val.res + dir, s_resCount);
            ok = pc_setting_set_int("display.width", s_res[s_val.res].w) != 0;
            ok = pc_setting_set_int("display.height", s_res[s_val.res].h) != 0 && ok;
            apply_display();
            break;
        case 2:
            s_val.vsync = !s_val.vsync;
            ok = pc_setting_set_int("display.vsync", s_val.vsync) != 0;
            pc_display_set_vsync(s_val.vsync);
            break;
        case 3:
            s_val.aspect = wrap(s_val.aspect + dir, 5);
            ok = pc_setting_set_str("display.aspect", kAspectValues[s_val.aspect]) != 0;
            pc_display_set_aspect(kAspectValues[s_val.aspect]);
            break;
        case 4:
            s_val.hud = !s_val.hud;
            ok = pc_setting_set_str("display.hud", s_val.hud ? "classic" : "wide") != 0;
            break;
        }
        break;
    case PAGE_GRAPHICS:
        switch (row)
        {
        case 0:
            s_val.draw = s_val.draw + dir < 4 ? 4 : s_val.draw + dir > 32 ? 32 : s_val.draw + dir;
            ok = pc_setting_set_float("graphics.draw_distance", s_val.draw / 4.0f) != 0;
            break;
        case 1:
            s_val.effects = s_val.effects + dir < 4 ? 4 : s_val.effects + dir > 32 ? 32 : s_val.effects + dir;
            ok = pc_setting_set_float("graphics.effects_distance", s_val.effects / 4.0f) != 0;
            break;
        case 2:
            s_val.shadow = wrap(s_val.shadow + dir, 4);
            ok = pc_setting_set_int("graphics.shadow_res", kShadowValues[s_val.shadow]) != 0;
            restart = true;
            break;
        case 3:
            s_val.filter = wrap(s_val.filter + dir, 5);
            ok = pc_setting_set_int("graphics.trilinear", kFilters[s_val.filter].trilinear) != 0;
            ok = pc_setting_set_int("graphics.anisotropy", kFilters[s_val.filter].anisotropy) != 0 && ok;
            restart = true;
            break;
        case 4:
            s_val.msaa = wrap(s_val.msaa + dir, 4);
            ok = pc_setting_set_int("display.msaa", kMsaaValues[s_val.msaa]) != 0;
            restart = true;
            break;
        case 5:
            s_val.fov = s_val.fov + dir < 0 ? 0 : s_val.fov + dir > 30 ? 30 : s_val.fov + dir;
            ok = pc_setting_set_int("graphics.fov", s_val.fov) != 0;
            break;
        case 6:
            s_val.brightness =
                s_val.brightness + dir < 10 ? 10 : s_val.brightness + dir > 40 ? 40 : s_val.brightness + dir;
            ok = pc_setting_set_float("graphics.brightness", s_val.brightness / 20.0f) != 0;
            break;
        case 7:
            s_val.fps = !s_val.fps;
            ok = pc_setting_set_int("graphics.fps", s_val.fps ? 60 : 30) != 0;
            restart = true;
            break;
        }
        break;
    case PAGE_CONTROLS:
        switch (row)
        {
        case 0:
            s_val.sticks = !s_val.sticks;
            ok = pc_setting_set_str("controller.sticks", s_val.sticks ? "swapped" : "normal") != 0;
            break;
        case 1:
            s_val.rumble = !s_val.rumble;
            ok = pc_setting_set_int("controller.rumble", s_val.rumble) != 0;
            break;
        }
        break;
    }
    if (!ok)
    {
        note("COULD NOT SAVE SETTINGS", 3500, true);
    }
    else if (restart)
    {
        note("RESTART THE GAME TO APPLY", 3000);
    }
    else
    {
        note("SAVED", 1200);
    }
    return ok;
}

static void navigate(int key)
{
    int rows = kItemCount[s_page];
    int& cursor = s_cursor[s_page];
    switch (key)
    {
    case PC_MENU_UP: cursor = wrap(cursor - 1, rows); break;
    case PC_MENU_DOWN: cursor = wrap(cursor + 1, rows); break;
    case PC_MENU_LEFT: change(cursor, -1); break;
    case PC_MENU_RIGHT:
    case PC_MENU_OK: change(cursor, 1); break;
    case PC_MENU_BACK: s_open = false; break;
    }
}

// ---------------------------------------------------------------- drawing
static int text_w(const char* text, int scale)
{
    return pc_ui_text_width(text, scale);
}

static void text_at(float x, float y, int scale, unsigned int color, const char* text)
{
    pc_ui_text(x, y, scale, text, color);
}

static void text_center(float x, float w, float y, int scale, unsigned int color, const char* text)
{
    int tw = text_w(text, scale);
    pc_ui_text(x + (w - tw) * 0.5f, y, scale, text, color);
}

static void draw_row(int row, float x, float y, float w, int S, int rowH)
{
    bool selected = row == s_cursor[s_page];
    char value[48];
    value_text(row, value, sizeof(value));
    if (selected)
    {
        pc_ui_rect(x, y + 1, w, rowH - 2, kSelected);
        pc_ui_rect(x, y + 4 * S, 2 * S, rowH - 8 * S, kAccent);
    }
    int labelY = (int)(y + (rowH - 7 * S) / 2);
    const char* label = kItems[s_page][row].label;
    text_at(x + 5 * S, (float)labelY, S, selected ? kText : kLabel, label);
    if (needs_restart(s_page, row))
    {
        text_at(x + 5 * S + text_w(label, S) + 4 * S, (float)labelY, S, kMuted, "(RESTART)");
    }

    int pillW = 82 * S;
    int pillH = 7 * S + 10;
    bool slider = is_slider(s_page, row);
    int slotH = pillH + (slider ? 4 * S : 0);
    float pillX = x + w - pillW - 2 * S;
    float pillY = y + (rowH - slotH) * 0.5f;
    s_valHit[row] = Rect{ pillX, pillY, (float)pillW, (float)slotH };

    if (is_toggle(s_page, row))
    {
        bool on = toggle_on(s_page, row);
        pc_ui_rect(pillX, pillY, (float)pillW, (float)pillH, on ? kAccent : kPill);
        if (!on)
        {
            pc_ui_rect(pillX, pillY, (float)pillW, 1, kPillEdge);
            pc_ui_rect(pillX, pillY + pillH - 1, (float)pillW, 1, kPillEdge);
        }
        text_center(pillX, (float)pillW, pillY + (pillH - 7 * S) * 0.5f, S, on ? kOnText : kMuted, value);
        return;
    }

    pc_ui_rect(pillX, pillY, (float)pillW, (float)pillH, kPill);
    pc_ui_rect(pillX, pillY, (float)pillW, 1, kPillEdge);
    pc_ui_rect(pillX, pillY + pillH - 1, (float)pillW, 1, kPillEdge);
    text_center(pillX, (float)pillW, pillY + (pillH - 7 * S) * 0.5f, S, kText, value);
    pc_ui_tri(pillX + 10 * S, pillY + pillH * 0.5f, 3 * S, -1, kMuted);
    pc_ui_tri(pillX + pillW - 10 * S, pillY + pillH * 0.5f, 3 * S, 1, kMuted);

    if (slider)
    {
        float trackY = pillY + pillH + 2 * S;
        pc_ui_rect(pillX, trackY, (float)pillW, 2 * S, 0xFFFFFF24);
        pc_ui_rect(pillX, trackY, pillW * slider_fraction(s_page, row), 2 * S, kAccent);
    }
}

extern "C" void pc_options_draw()
{
    int w = 0, h = 0;
    pc_ui_begin(&w, &h);
    if (w < 2 || h < 2)
    {
        pc_ui_end();
        return;
    }
    s_drawW = w;
    s_drawH = h;

    int m = w < h ? w : h;
    int S = m >= 1400 ? 4 : m >= 950 ? 3 : m >= 600 ? 2 : 1;
    int pad = 7 * S;
    int rowH = 8 * S + 20;
    int secH = 5 * S + 16;
    int tabH = 7 * S + 14;
    int footerH = 14 * S + 22;
    int extraH = s_page == PAGE_CONTROLS ? 10 * S : 0;
    int contentH = kSectionCount[s_page] * secH + kItemCount[s_page] * rowH + extraH;
    int headerH = 7 * (2 * S) + 5 * S + 2 + 4 * S + tabH + 3 * S;
    int panelW = 300 * S;
    int panelH = pad + headerH + contentH + 14 * S + footerH + pad;
    int maxContentH = kSectionCount[PAGE_GRAPHICS] * secH + kItemCount[PAGE_GRAPHICS] * rowH;
    int maxPanelH = pad + headerH + maxContentH + 14 * S + footerH + pad;
    int margin = 4 * S;
    if (panelW > w - 2 * margin)
    {
        panelW = w - 2 * margin;
    }
    if (panelH > h - 2 * margin)
    {
        panelH = h - 2 * margin;
    }
    if (maxPanelH > h - 2 * margin)
    {
        maxPanelH = h - 2 * margin;
    }
    int px = (w - panelW) / 2;
    int py = (h - maxPanelH) / 2;
    if (py < margin)
    {
        py = margin;
    }

    // Dim the game, then the panel with a thin edge.
    pc_ui_rect(0, 0, (float)w, (float)h, kDim);
    pc_ui_rect((float)px, (float)py, (float)panelW, (float)panelH, kPanelEdge);
    int edge = S >= 3 ? 2 : 1;
    pc_ui_rect((float)(px + edge), (float)(py + edge), (float)(panelW - 2 * edge), (float)(panelH - 2 * edge),
               kPanel);

    int y = py + pad;
    text_at((float)(px + pad), (float)y, 2 * S, kText, "OPTIONS");
    int closeW = text_w("CLOSE", S) + 8 * S;
    int closeH = 7 * S + 8;
    float closeX = px + panelW - pad - closeW;
    float closeY = y + (14 * S - closeH) * 0.5f;
    s_closeHit = Rect{ closeX, closeY, (float)closeW, (float)closeH };
    pc_ui_rect(closeX, closeY, (float)closeW, (float)closeH, 0x3A455CFF);
    pc_ui_rect(closeX + 1, closeY + 1, (float)closeW - 2, (float)closeH - 2,
               s_hoverClose ? 0x2B3547FF : 0x1D2431FF);
    text_center(closeX, (float)closeW, closeY + (closeH - 7 * S) * 0.5f, S, kText, "CLOSE");
    const char* keyHint = "F2/ESC";
    text_at(closeX - 5 * S - text_w(keyHint, S), closeY + (closeH - 7 * S) * 0.5f, S, kMuted, keyHint);
    y += 7 * (2 * S) + 5 * S;
    pc_ui_rect((float)(px + pad), (float)y, (float)(panelW - 2 * pad), 2, kAccent);
    y += 2 + 4 * S;

    // Page tabs with the active one underlined.
    int tabX = px + pad;
    for (int i = 0; i < PAGE_COUNT; i++)
    {
        int tw = text_w(kPages[i], S) + 10 * S;
        Rect r = Rect{ (float)tabX, (float)y, (float)tw, (float)tabH };
        s_tabHit[i] = r;
        if (i == s_page)
        {
            pc_ui_rect(r.x, r.y, r.w, r.h, kAccentSoft);
            pc_ui_rect(r.x, r.y + r.h - 2, r.w, 2, kAccent);
        }
        else if (i == s_hoverTab)
        {
            pc_ui_rect(r.x, r.y, r.w, r.h, 0xFFFFFF08);
        }
        unsigned int color = i == s_page ? kAccent : kMuted;
        text_at(r.x + 5 * S, r.y + (tabH - 7 * S) * 0.5f, S, color, kPages[i]);
        tabX += tw + 4 * S;
    }
    y += tabH + 3 * S;

    // Sections and rows, the same order as kItems.
    int rowW = panelW - 2 * pad;
    int item = 0;
    s_rowHits = 0;
    for (int sec = 0; sec < kSectionCount[s_page]; sec++)
    {
        const char* name = kSections[s_page][sec];
        text_at((float)(px + pad + 2 * S), (float)(y + (secH - 7 * S) / 2), S, kAccent, name);
        int ruleX = px + pad + 2 * S + text_w(name, S) + 5 * S;
        pc_ui_rect((float)ruleX, (float)(y + secH / 2), (float)(px + panelW - pad - ruleX), 1, kDivider);
        y += secH;
        if (s_page == PAGE_CONTROLS && sec == 0)
        {
            text_at((float)(px + pad + 2 * S), (float)y, S, kMuted,
                    "KEYS AND BUTTONS: SET THEM IN THE LAUNCHER");
            y += 9 * S;
        }
        while (item < kItemCount[s_page] && kItems[s_page][item].section == sec)
        {
            draw_row(item, (float)(px + pad), (float)y, (float)rowW, S, rowH);
            s_rowHit[item] = Rect{ (float)(px + pad), (float)y, (float)rowW, (float)rowH };
            item++;
            y += rowH;
        }
        s_rowHits = item;
    }
    int footerY = py + panelH - pad - footerH;
    if (!s_status.empty() && pc_ticks_ms() < s_statusUntil)
    {
        text_at((float)(px + pad), (float)(footerY - 12 * S), S, s_statusError ? kBad : kAccent, s_status.c_str());
    }
    else
    {
        text_at((float)(px + pad), (float)(footerY - 12 * S), S, kMuted,
                kDescriptions[s_page][s_cursor[s_page]]);
    }
    pc_ui_rect((float)(px + pad), (float)footerY, (float)(panelW - 2 * pad), 1, kDivider);
    text_at((float)(px + pad), (float)(footerY + 4 * S), S, kMuted, "ARROWS CHANGE  TAB/LB/RB PAGE  B CLOSE");
    text_at((float)(px + pad), (float)(footerY + 4 * S + 9 * S), S, kMuted,
            "CLICK A VALUE  OR USE THE MOUSE WHEEL");

    s_layoutValid = true;
    pc_ui_end();
}

// Mouse: hover selects a row, a click on a value changes it (left third goes
// back), the wheel steps it. Window points become panel pixels here.
extern "C" int pc_options_pointer(int window_w, int window_h, int x, int y, int click, int wheel)
{
    if (!s_open || !s_layoutValid || window_w <= 0 || window_h <= 0 || s_drawW <= 0 || s_drawH <= 0)
    {
        return 0;
    }
    float mx = (float)x * s_drawW / window_w;
    float my = (float)y * s_drawH / window_h;

    s_hoverClose = in_rect(s_closeHit, mx, my);
    s_hoverTab = -1;
    if (!s_hoverClose)
    {
        for (int i = 0; i < PAGE_COUNT; i++)
        {
            if (in_rect(s_tabHit[i], mx, my))
            {
                s_hoverTab = i;
            }
        }
    }
    int hit = -1;
    for (int i = 0; i < s_rowHits; i++)
    {
        if (in_rect(s_rowHit[i], mx, my))
        {
            hit = i;
        }
    }
    if (hit >= 0)
    {
        s_cursor[s_page] = hit;
    }
    if (wheel != 0 && hit >= 0)
    {
        change(hit, wheel > 0 ? 1 : -1);
    }
    else if (click)
    {
        if (s_hoverClose)
        {
            s_open = false;
        }
        else if (s_hoverTab >= 0)
        {
            s_page = s_hoverTab;
        }
        else if (hit >= 0 && in_rect(s_valHit[hit], mx, my))
        {
            float rel = (mx - s_valHit[hit].x) / s_valHit[hit].w;
            change(hit, rel < 0.34f ? -1 : 1);
        }
    }
    return 1;
}

// ---------------------------------------------------------------- menu input
static int key_from_name(const char* name)
{
    if (!strcmp(name, "UP")) return PC_MENU_UP;
    if (!strcmp(name, "DOWN")) return PC_MENU_DOWN;
    if (!strcmp(name, "LEFT")) return PC_MENU_LEFT;
    if (!strcmp(name, "RIGHT")) return PC_MENU_RIGHT;
    if (!strcmp(name, "OK")) return PC_MENU_OK;
    if (!strcmp(name, "BACK")) return PC_MENU_BACK;
    return -1;
}

// Testing hooks in the style of PC_MENU/PC_WARP (pc/src/debug_menu.cpp):
// PC_OPTIONS=1|display|graphics|controls opens the menu at that page;
// PC_OPTIONS_KEYS=<sec>:<KEY>,... presses UP/DOWN/LEFT/RIGHT/OK/BACK at those
// times; PC_OPTIONS_CLICK=<sec>:<x>,<y>[;...] clicks a point, so the mouse
// path can be checked without moving the real pointer.
static void test_hooks()
{
    static bool started;
    static const char* keys;
    static const char* clicks;
    if (!started)
    {
        started = true;
        const char* env = getenv("PC_OPTIONS");
        if (env != NULL)
        {
            s_open = true;
            if (!strcmp(env, "graphics")) s_page = PAGE_GRAPHICS;
            else if (!strcmp(env, "controls")) s_page = PAGE_CONTROLS;
            load_values();
        }
        keys = getenv("PC_OPTIONS_KEYS");
        clicks = getenv("PC_OPTIONS_CLICK");
    }
    if (keys && s_open && pc_ticks_ms() >= (unsigned int)(atof(keys) * 1000))
    {
        const char* colon = strchr(keys, ':');
        const char* comma = strchr(keys, ',');
        if (colon)
        {
            std::string name(colon + 1, comma ? (size_t)(comma - colon - 1) : strlen(colon + 1));
            int key = key_from_name(name.c_str());
            if (key >= 0)
            {
                pc_log("[options] key %s at %u ms", name.c_str(), pc_ticks_ms());
                navigate(key);
            }
        }
        keys = comma ? comma + 1 : NULL;
    }
    if (clicks && s_open && pc_ticks_ms() >= (unsigned int)(atof(clicks) * 1000))
    {
        const char* colon = strchr(clicks, ':');
        const char* semi = strchr(clicks, ';');
        if (colon)
        {
            int x = (int)strtol(colon + 1, NULL, 10);
            const char* comma = strchr(colon, ',');
            int y = comma ? atoi(comma + 1) : 0;
            pc_log("[options] click %d,%d", x, y);
            pc_options_pointer(s_drawW, s_drawH, x, y, 1, 0);
        }
        clicks = semi ? semi + 1 : NULL;
    }
}

} // namespace

extern "C" int pc_options_active()
{
    return s_open;
}

extern "C" void pc_options_toggle()
{
    s_open = !s_open;
    if (s_open)
    {
        // One menu at a time; the debug menu and this one share the input.
        if (pc_debug_menu_active())
        {
            pc_debug_menu_toggle();
        }
        load_values();
        s_status.clear();
        s_hoverTab = -1;
    }
    else
    {
        s_layoutValid = false;
    }
}

extern "C" void pc_options_page(int dir)
{
    if (!s_open)
    {
        return;
    }
    s_page = wrap(s_page + (dir < 0 ? -1 : 1), PAGE_COUNT);
}

// A menu key; returns nonzero if the open menu took it.
extern "C" int pc_options_key(int key)
{
    if (!s_open)
    {
        return 0;
    }
    navigate(key);
    return 1;
}

// Once per presented frame.
extern "C" void pc_options_frame()
{
    test_hooks();
}
