// PC input for the debug menu (pc/src/debug_menu.cpp): F1 or the controller's
// Back button opens it; arrows/Enter/Esc or the D-pad/A/B drive it. F3 shows
// the coordinates, F4 saves them, F5 returns to the saved spot. The menu is
// opt-in: the launcher's Controls page writes debug.menu = 1 in scooby.ini.
#include "pc_platform.h"

#include <SDL.h>

static bool debug_input_enabled()
{
    static int enabled = -1;
    if (enabled < 0)
    {
        enabled = pc_setting_int("debug.menu", 0) != 0;
    }
    return enabled != 0;
}

extern "C" int pc_platform_3ds() { return 0; }
extern "C" void pc_texture_patch(const char* name, unsigned char* rgba, int w, int h) {}
extern "C" unsigned char* pc_texture_replace(const char* name, int* w, int* h, int* fullscreen) { return NULL; }
extern "C" int pc_touch_read(int* x, int* y) { return 0; }

extern "C" const char* pc_debug_key_hint(int which)
{
    return which == PC_HINT_MENU ? "F1" : which == PC_HINT_SAVE ? "F4" : "F5";
}

extern "C" void pc_set_clipboard(const char* text)
{
    SDL_SetClipboardText(text);
}

// The time trial mode's fail and rank screens (pc/src/timetrial.cpp): A
// restarts, B goes to the title, and while one is up the game gets no input.
extern "C" int pc_timetrial_key(int key);
extern "C" int pc_timetrial_phase();

bool pc_timetrial_event(const SDL_Event& e)
{
    if (e.type == SDL_KEYDOWN)
    {
        switch (e.key.keysym.sym)
        {
        case SDLK_RETURN:
        case SDLK_SPACE: return pc_timetrial_key(PC_MENU_OK) != 0;
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE: return pc_timetrial_key(PC_MENU_BACK) != 0;
        default: return pc_timetrial_phase() != 0;
        }
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN)
    {
        switch (e.cbutton.button)
        {
        case SDL_CONTROLLER_BUTTON_A: return pc_timetrial_key(PC_MENU_OK) != 0;
        case SDL_CONTROLLER_BUTTON_B: return pc_timetrial_key(PC_MENU_BACK) != 0;
        default: return pc_timetrial_phase() != 0;
        }
    }
    return false;
}

// Handles one SDL event; returns true if it was consumed.
bool pc_debug_menu_event(const SDL_Event& e)
{
    if (!debug_input_enabled())
    {
        return false;
    }
    if (e.type == SDL_KEYDOWN)
    {
        SDL_Keycode k = e.key.keysym.sym;
        if (!e.key.repeat)
        {
            switch (k)
            {
            case SDLK_F1: pc_debug_menu_toggle(); return true;
            case SDLK_F3: pc_debug_coords_toggle(); return true;
            case SDLK_F4: pc_debug_coords_save(); return true;
            case SDLK_F5: pc_debug_coords_return(); return true;
            default: break;
            }
        }
        switch (k)
        {
        case SDLK_UP: return pc_debug_menu_key(PC_MENU_UP);
        case SDLK_DOWN: return pc_debug_menu_key(PC_MENU_DOWN);
        case SDLK_LEFT: return pc_debug_menu_key(PC_MENU_LEFT);
        case SDLK_RIGHT: return pc_debug_menu_key(PC_MENU_RIGHT);
        case SDLK_RETURN: case SDLK_SPACE: return pc_debug_menu_key(PC_MENU_OK);
        case SDLK_ESCAPE: case SDLK_BACKSPACE: return pc_debug_menu_key(PC_MENU_BACK);
        default: return pc_debug_menu_active();
        }
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN)
    {
        switch (e.cbutton.button)
        {
        case SDL_CONTROLLER_BUTTON_BACK: pc_debug_menu_toggle(); return true;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return pc_debug_menu_key(PC_MENU_UP);
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return pc_debug_menu_key(PC_MENU_DOWN);
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return pc_debug_menu_key(PC_MENU_LEFT);
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return pc_debug_menu_key(PC_MENU_RIGHT);
        case SDL_CONTROLLER_BUTTON_A: return pc_debug_menu_key(PC_MENU_OK);
        case SDL_CONTROLLER_BUTTON_B: return pc_debug_menu_key(PC_MENU_BACK);
        default: return pc_debug_menu_active();
        }
    }
    return false;
}
