// PC input for the options menu (pc/src/options_menu.cpp): F2 opens it, or the
// controller's Back button when the debug menu is off (with debug.menu = 1 the
// Back button belongs to the debug menu, and F2 still opens the options).
// Arrows/Enter/Esc or the D-pad/A/B drive it. Game input is ignored while the
// menu is open (pc/src/pad.cpp).
#include "pc_platform.h"

#include <SDL.h>

static bool debug_menu_enabled()
{
    static int enabled = -1;
    if (enabled < 0)
    {
        enabled = pc_setting_int("debug.menu", 0) != 0;
    }
    return enabled != 0;
}

static int key_for(SDL_Keycode k)
{
    switch (k)
    {
    case SDLK_UP: return PC_MENU_UP;
    case SDLK_DOWN: return PC_MENU_DOWN;
    case SDLK_LEFT: return PC_MENU_LEFT;
    case SDLK_RIGHT: return PC_MENU_RIGHT;
    case SDLK_RETURN:
    case SDLK_SPACE: return PC_MENU_OK;
    case SDLK_ESCAPE:
    case SDLK_BACKSPACE: return PC_MENU_BACK;
    default: return -1;
    }
}

static int key_for_pad(Uint8 b)
{
    switch (b)
    {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PC_MENU_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PC_MENU_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PC_MENU_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PC_MENU_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return PC_MENU_OK;
    case SDL_CONTROLLER_BUTTON_B: return PC_MENU_BACK;
    default: return -1;
    }
}

// Handles one SDL event; returns true if it was consumed.
bool pc_options_menu_event(const SDL_Event& e)
{
    if (e.type == SDL_KEYDOWN)
    {
        if (!e.key.repeat && e.key.keysym.sym == SDLK_F2)
        {
            pc_options_toggle();
            return true;
        }
        if (pc_options_active())
        {
            if (e.key.keysym.sym == SDLK_TAB)
            {
                pc_options_page((e.key.keysym.mod & KMOD_SHIFT) ? -1 : 1);
                return true;
            }
            int key = key_for(e.key.keysym.sym);
            if (key >= 0)
            {
                pc_options_key(key);
            }
            return true;
        }
        return false;
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN)
    {
        if (!pc_options_active() && e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK && !debug_menu_enabled())
        {
            pc_options_toggle();
            return true;
        }
        if (pc_options_active())
        {
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER)
            {
                pc_options_page(-1);
            }
            else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
            {
                pc_options_page(1);
            }
            else
            {
                int key = key_for_pad(e.cbutton.button);
                if (key >= 0)
                {
                    pc_options_key(key);
                }
            }
            return true;
        }
    }
    if (pc_options_active())
    {
        if (e.type == SDL_MOUSEMOTION)
        {
            SDL_Window* win = SDL_GetWindowFromID(e.motion.windowID);
            int ww = 0, wh = 0;
            if (win)
            {
                SDL_GetWindowSize(win, &ww, &wh);
            }
            pc_options_pointer(ww, wh, e.motion.x, e.motion.y, 0, 0);
            return true;
        }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
        {
            SDL_Window* win = SDL_GetWindowFromID(e.button.windowID);
            int ww = 0, wh = 0;
            if (win)
            {
                SDL_GetWindowSize(win, &ww, &wh);
            }
            pc_options_pointer(ww, wh, e.button.x, e.button.y, 1, 0);
            return true;
        }
        if (e.type == SDL_MOUSEWHEEL)
        {
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            SDL_Window* win = SDL_GetMouseFocus();
            int ww = 0, wh = 0;
            if (win)
            {
                SDL_GetWindowSize(win, &ww, &wh);
            }
            pc_options_pointer(ww, wh, mx, my, 0, e.wheel.y != 0 ? (e.wheel.y > 0 ? 1 : -1) : 0);
            return true;
        }
    }
    return false;
}
