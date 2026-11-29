#ifndef PC_PLATFORM_H
#define PC_PLATFORM_H

// Shared helpers of the PC platform layer (pc/src). Not seen by game code.

#include <stdio.h>

#ifdef __cplusplus
#include <functional>

// Queue work to run as an "interrupt": on the interrupt thread, with
// interrupts disabled from the game's point of view.
void pc_irq_post(std::function<void()> fn);

// PC_DBG debug switches (PC_DBG=noat,nocull: names separated by commas or
// spaces). Only whole names match, so "noatomic" is not "noat".
bool pc_dbg_enabled(const char* name);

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
enum { PC_MENU_UP, PC_MENU_DOWN, PC_MENU_LEFT, PC_MENU_RIGHT, PC_MENU_OK, PC_MENU_BACK, PC_MENU_Y };
// PC_MENU_Y is the pad's Y: the Time Trial page's key on the main menu.
void pc_debug_menu_toggle(void);
int pc_debug_menu_key(int key);
int pc_debug_menu_active(void);
void pc_debug_menu_frame(void);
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

// Time trial mode (pc/src/timetrial.cpp, pc/docs/timetrial.md): the Time Trial
// page on the main menu, or PC_TIMETRIAL=1-4, starts a boss trial. Once per
// frame, the page and the fail/rank screens' input, and the scene the trial
// starts its run in.
void pc_timetrial_frame(void);
enum { PC_TT_PREV, PC_TT_NEXT, PC_TT_OK, PC_TT_BACK, PC_TT_OPEN };
int pc_timetrial_input(int what); // nonzero when the mode took the input
int pc_timetrial_phase(void);
unsigned int pc_timetrial_boot_scene(unsigned int fallback);
// What the pads and the world do while one of the mode's screens is up: the game
// gets no input (pc/src/pad.cpp), and the fail and rank screens no frames
// (zGame.cpp).
int pc_timetrial_blocks_input(void);
int pc_timetrial_holds_world(void);
// What the pad says, one bit per PC_MENU_* index: the mode's screens read it, so
// they take the pad the same way whether or not the game is being given it.
unsigned int pc_pad_buttons(void);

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
