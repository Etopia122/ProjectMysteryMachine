#ifndef PC_PLATFORM_H
#define PC_PLATFORM_H

// Shared helpers of the PC platform layer (pc/src). Not seen by game code.

#include <stdio.h>

#ifdef __cplusplus
#include <functional>

// Queue work to run as an "interrupt": on the interrupt thread, with
// interrupts disabled from the game's point of view.
void pc_irq_post(std::function<void()> fn);

// Run work as an "interrupt" right now, on the calling thread.
void pc_irq_run(const std::function<void()>& fn);
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Folder holding the extracted disc files: the setting game.data, else data/
// or game/files beside the program.
const char* pc_data_dir(void);

// Player settings from scooby.ini (pc/src/settings.cpp), looked up as
// "section.key"; def when the file or key is missing.
const char* pc_setting_str(const char* key, const char* def);
int pc_setting_int(const char* key, int def);
float pc_setting_float(const char* key, float def);
// Changes one setting: the file is updated in place and the game uses the new
// value at once (caches compare pc_settings_revision). 1 on success.
int pc_setting_set_str(const char* key, const char* value);
int pc_setting_set_int(const char* key, int value);
int pc_setting_set_float(const char* key, float value);
int pc_settings_revision(void);

// Display changes from the options menu (pc/rw/gpu_gl.cpp), applied at once.
void pc_display_apply(const char* mode, int width, int height, int vsync);
void pc_display_set_aspect(const char* aspect);
void pc_display_set_vsync(int on);

// Folder the program runs from, with a trailing slash (saves go under it).
const char* pc_base_path(void);

// Creates a folder; an existing one is fine.
void pc_mkdir(const char* path);

// Shuts the platform down and ends the program.
void pc_exit(int code);

// Starts a detached helper thread (VI retrace, interrupts, audio timer). On
// the 3DS these run above the game's priority: threads there aren't
// time-sliced, and the game busy-waits on them.
void pc_thread_start(void (*fn)(void), const char* name);

// PC_AUTOPAD test script: adds its buttons and stick to the pad state.
void pc_autopad(unsigned short* buttons, int* sx, int* sy);

// High-resolution timer for profiling.
unsigned long long pc_perf_counter(void);
double pc_perf_seconds(unsigned long long ticks);

// Long-frame diagnosis (PC_PROF): time a frame spent waiting, by kind; the
// renderer logs frames over 150 ms with their totals.
enum { PC_STALL_VI, PC_STALL_FILE, PC_STALL_PRESENT, PC_STALL_COUNT };
void pc_stall_note(int kind, unsigned long long ticks);

// Puts text on the system clipboard (where there is one).
void pc_set_clipboard(const char* text);

// Debug menu (pc/src/debug_menu.cpp), driven by the platform's input.
enum { PC_MENU_UP, PC_MENU_DOWN, PC_MENU_LEFT, PC_MENU_RIGHT, PC_MENU_OK, PC_MENU_BACK };
void pc_debug_menu_toggle(void);
int pc_debug_menu_key(int key);
int pc_debug_menu_active(void);
void pc_debug_menu_frame(void);
// In-game options menu (pc/src/options_menu.cpp), F2 on PC.
void pc_options_toggle(void);
int pc_options_key(int key);
int pc_options_active(void);
void pc_options_frame(void);
void pc_options_page(int dir);
// Its panel is drawn instead of the debug readout while it is open.
void pc_options_draw(void);
// Mouse use: window size, pointer position, left click, wheel steps.
int pc_options_pointer(int window_w, int window_h, int x, int y, int click, int wheel);

// Small immediate-mode UI for the options panel (pc/rw/rw_render.cpp):
// rectangles, arrowheads and the 5x7 font, in window pixels.
void pc_ui_begin(int* width, int* height);
void pc_ui_rect(float x, float y, float w, float h, unsigned int rgba);
void pc_ui_tri(float cx, float cy, float size, int dir, unsigned int rgba);
void pc_ui_text(float x, float y, int scale, const char* text, unsigned int rgba);
int pc_ui_text_width(const char* text, int scale);
void pc_ui_end(void);
void pc_debug_coords_toggle(void);
void pc_debug_coords_save(void);
void pc_debug_coords_return(void);
// Environment-driven test hooks (pc/src/debug_hooks.cpp), once per frame.
void pc_debug_hooks_frame(void);

// Recomp Achievements (pc/src/achievements.cpp): reports what the player earned
// to RecompLauncher over its local channel. Started without RecompLauncher
// there is nobody to report to and every call does nothing.
void pc_achievements_init(void);
void pc_achievements_frame(void);
void pc_achievements_event(const char* name);
// What keeps Ranked honest: a loaded save, or a cheat used (debug menu or a
// PC_* switch). Unlocks after it are kept but don't count on the leaderboards.
void pc_achievements_save_loaded(void);
void pc_achievements_casual(const char* reason);

// The platform's key names for the menu's hints.
enum { PC_HINT_MENU, PC_HINT_SAVE, PC_HINT_RETURN };
const char* pc_debug_key_hint(int which);

// 1 on the New 3DS (its button names, the bottom screen), 0 on PC.
int pc_platform_3ds(void);

// The platform's changes to a texture's pixels as it loads (RGBA8), by name:
// the New 3DS draws its own buttons over the GameCube's. The renderer calls it
// for named textures; pc_raster_patch (rw layer) for ones the game finds by asset.
void pc_texture_patch(const char* name, unsigned char* rgba, int w, int h);
// The platform's own picture for a texture, any size (malloc'd RGBA, w and h
// set), or NULL; fullscreen 1: the model showing it is drawn as that picture
// over the whole game area instead (a backdrop made for 4:3).
unsigned char* pc_texture_replace(const char* name, int* w, int* h, int* fullscreen);

// The bottom screen's touch, in the HUD's 640x480 space: 1 while touched.
int pc_touch_read(int* x, int* y);

// The ports' own flags for a save slot (0-2), kept beside the saves: what the
// game's save data has no room for. PC_SAVE_FLAG_WARP: walked by a warp gate.
enum { PC_SAVE_FLAG_WARP = 1 };
int pc_save_flags_get(int slot);
void pc_save_flags_set(int slot, int value);

// The folder this run's memory card lives in (save/cardA, or save/mods/cardA
// with mods on). Created on the first call.
const char* pc_card_save_dir(void);

// Milliseconds since the program started.
unsigned int pc_ticks_ms(void);

// ARAM contents (audio RAM), addressed in bytes.
unsigned char* pc_aram_ptr(unsigned long addr);

// Audio output (per platform): opens a 16-bit stereo stream at 'rate' Hz
// that pulls samples with pc_audio_mix; false when there is no device.
int pc_audio_output_open(int rate);
void pc_audio_mix(short* out, int frames);

// Movie playback support (audio.cpp, pc_gl.cpp).
void pc_audio_fmv_queue(const float* samples, int frames);
double pc_audio_fmv_queued(void);
void pc_audio_fmv_clear(void);
void pc_render_fmv_frame(const unsigned char* rgba, int w, int h, int letterbox);

// Realtime cutscene audio (audio.cpp): mono 48 kHz samples decoded from the
// PS2 CSN inline ADPCM, mixed into the 32 kHz output.
void pc_audio_cutscene_play(const short* samples, unsigned int frames);
void pc_audio_cutscene_stop(void);
// Seconds of cutscene audio already mixed, or -1 when no cutscene audio plays.
double pc_audio_cutscene_time(void);

// Local time as seconds since 2000-01-01 (the GameCube clock's epoch).
unsigned long pc_local_seconds_since_2000(void);

// Logging for the platform layer. The release build has no console, so
// pc_log also writes to the log file main.cpp opens under
// %APPDATA%\ProjectMysteryMachine\logs.
extern FILE* pc_log_stream;
void pc_log(const char* fmt, ...);

#ifdef __cplusplus
}
#endif

#endif // PC_PLATFORM_H
