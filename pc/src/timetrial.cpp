// Time trial mode (pc/docs/timetrial.md): PC_TIMETRIAL=<1-4> starts a run of the
// boss time trials when the game boots. The game side (src/Game/zPCTimeTrial.cpp)
// owns the trials and their scenes; this owns the run: the intro, the clock,
// the rules once the level is up, the fail screen on a death, the rank screen
// when the trial's boss dies.
//
// It draws with the platform's overlay text (pc_render_set_banner and
// pc_render_set_timer), which is the debug layer's monospaced font rather than
// the game's; the design's stylised START! art and a HUD-font timer are a later
// pass, as are the recorded S-rank times the letters are scaled from.
#include "pc_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
// Game side (src/Game/zPCTimeTrial.cpp).
int pc_tt_count();
const char* pc_tt_name(int trial);
unsigned int pc_tt_start_scene(int trial);
unsigned int pc_tt_boss_scene(int trial);
int pc_tt_boss_subtype(int trial);
int pc_tt_mastermind_beaten(int trial);
int pc_tt_playing();
int pc_tt_apply_rules();
void pc_tt_hold_health();
int pc_tt_warp_to(unsigned int scene);
void pc_tt_quit_to_title();
unsigned int pc_tt_scene();
int pc_tt_at_menu();
int pc_tt_start_new_game();
// This file's own, for the pad's buttons (pc/src/pad.cpp).
int pc_timetrial_input(int what);
int pc_tt_menu_row();
void pc_tt_menu_frame();
// Renderer (pc/rw/rw_render.cpp).
void pc_render_set_banner(const char* text, int dim);
void pc_render_set_timer(const char* text);
void pc_render_set_hint(const char* text);
}

// The game side (src/Game/zPCTimeTrial.cpp): the menu's own way back from the
// page's key: choosing the row, which plays the menu's own camera and timer.
extern "C" void pc_tt_menu_choose();

namespace {

enum Phase { OFF, INTRO, RUNNING, FAILED, RANKED, PAGE };

// Provisional rank times in seconds, best first: S, A, B, C; slower than C is a
// D. The design records the S times from real runs; until they exist these are
// placeholders of the right shape, not tuned.
struct RankTimes
{
    unsigned int s, a, b, c;
};

RankTimes kTimes[] = {
    { 8 * 60, 10 * 60, 14 * 60, 20 * 60 }, // The Black Knight
    { 8 * 60, 10 * 60, 14 * 60, 20 * 60 }, // The Green Ghost
    { 7 * 60, 9 * 60, 12 * 60, 18 * 60 },  // Redbeard
    { 6 * 60, 8 * 60, 11 * 60, 16 * 60 },  // The Mastermind
};

Phase s_phase = OFF;
int s_trial = -1;
int s_cursor;        // the trial page's row
int s_menuTrial = -1; // the page's choice, until the new game boots
unsigned int s_startScene, s_bossScene;
unsigned int s_lastTick, s_timeMs, s_introMs;
bool s_rulesApplied;
char s_result[64]; // the rank letter, once the trial is done
// When the page opened: the press that opened it (the menu row's A) must not
// also choose a trial, so keys are ignored for a moment.
unsigned int s_pageOpenedMs;
const unsigned int kPageSettle = 250;

unsigned int scene_id_from_text(const char* s)
{
    if (!s || strlen(s) != 4)
    {
        return 0;
    }
    return (unsigned int)(unsigned char)s[0] << 24 | (unsigned int)(unsigned char)s[1] << 16 |
           (unsigned int)(unsigned char)s[2] << 8 | (unsigned int)(unsigned char)s[3];
}

void scene_text(unsigned int id, char* out)
{
    for (int i = 0; i < 4; i++)
    {
        char c = (char)(id >> (24 - i * 8));
        out[i] = c ? c : '?';
    }
    out[4] = 0;
}

void clock_text(unsigned int ms, char* out, size_t n)
{
    // Minutes and seconds only, as the design asks; a run past 99 minutes reads
    // as 99:59 rather than wrapping the field.
    unsigned int total = ms / 1000;
    unsigned int minutes = total / 60, seconds = total % 60;
    if (minutes > 99)
    {
        minutes = 99;
        seconds = 59;
    }
    snprintf(out, n, "%02u:%02u", minutes, seconds);
}

const char* rank_for(unsigned int ms)
{
    unsigned int secs = ms / 1000;
    const RankTimes& t = kTimes[s_trial];
    if (secs <= t.s) return "S";
    if (secs <= t.a) return "A";
    if (secs <= t.b) return "B";
    if (secs <= t.c) return "C";
    return "D";
}

void finish()
{
    char clock[16];
    clock_text(s_timeMs, clock, sizeof(clock));
    const char* rank = rank_for(s_timeMs);
    snprintf(s_result, sizeof(s_result), "%s", rank);
    s_phase = RANKED;
    pc_log("[tt] finished trial %d in %s: rank %s", s_trial + 1, clock, rank);
}

void retry()
{
    // Back to the trial's first scene with the rules put back on arrival. The
    // warp is refused outside gameplay, which is where a quit leaves us.
    if (!pc_tt_warp_to(s_startScene))
    {
        pc_log("[tt] cannot restart: no level is running");
        return;
    }
    s_timeMs = 0;
    s_introMs = 0;
    s_rulesApplied = false;
    s_result[0] = 0;
    s_lastTick = pc_ticks_ms();
    s_phase = INTRO;
    pc_log("[tt] retry trial %d", s_trial + 1);
}

void quit_to_title()
{
    pc_log("[tt] leaving trial %d for the title", s_trial + 1);
    pc_render_set_banner("", 0);
    pc_render_set_timer("");
    s_phase = OFF;
    pc_tt_quit_to_title();
}

// The Time Trial page's two ways out. Starting is a new game beyond the menu
// (pc_tt_start_new_game), so the trial is remembered until that new game asks
// for its scene (pc_timetrial_boot_scene).
void close_page()
{
    s_phase = OFF;
    pc_render_set_banner("", 0);
    pc_render_set_timer("");
}

void start_from_page()
{
    int trial = s_cursor;
    pc_log("[tt] page: trial %d %s", trial + 1, pc_tt_name(trial));
    close_page();
    s_menuTrial = trial;
    if (!pc_tt_start_new_game())
    {
        s_menuTrial = -1;
        pc_log("[tt] page: the menu did not take the start");
    }
}

// The page's words, set when it opens and after every key. The load screen it
// comes up over runs its own loop, so the once-a-frame update below is not
// guaranteed to run while that screen is up.
void show_page()
{
    char list[512];
    char banner[256];
    list[0] = 0;
    for (int i = 0; i < pc_tt_count(); i++)
    {
        snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%c %s", i ? "\n" : "",
                 i == s_cursor ? '>' : ' ', pc_tt_name(i));
    }
    snprintf(banner, sizeof(banner), "TIME TRIAL\n\n%s\n\nA  START\nB  BACK", list);
    pc_render_set_banner(banner, 1);
    pc_render_set_timer("");
}

// The pad, for the page and the fail/rank screens: pc/src/pad.cpp reports the
// buttons whether or not the game is being given them, and only a press counts
// (a button held from before the screen came up is not an input).
void read_pad()
{
    static unsigned int prev;
    unsigned int pad = pc_pad_buttons();
    unsigned int down = pad & ~prev;
    prev = pad;
    if (down & (1u << PC_MENU_UP))
    {
        pc_timetrial_input(PC_TT_PREV);
    }
    else if (down & (1u << PC_MENU_DOWN))
    {
        pc_timetrial_input(PC_TT_NEXT);
    }
    else if (down & (1u << PC_MENU_OK))
    {
        pc_timetrial_input(PC_TT_OK);
    }
    else if (down & (1u << PC_MENU_BACK))
    {
        pc_timetrial_input(PC_TT_BACK);
    }
    else if (down & (1u << PC_MENU_Y))
    {
        pc_timetrial_input(PC_TT_OPEN);
    }
}

} // namespace

// The scene New Game starts in (zMain.cpp through pc_debug_start_scene): a
// trial replaces it with its own first scene.
extern "C" unsigned int pc_timetrial_boot_scene(unsigned int fallback)
{
    if (s_phase != OFF)
    {
        return fallback;
    }
    // The page's choice first; PC_TIMETRIAL is the developer switch for starting
    // a trial without the menu.
    s_trial = s_menuTrial;
    s_menuTrial = -1;
    if (s_trial < 0)
    {
        const char* v = getenv("PC_TIMETRIAL");
        if (!v || !*v)
        {
            return fallback;
        }
        int n = atoi(v);
        if (n < 1 || n > pc_tt_count())
        {
            pc_log("[tt] PC_TIMETRIAL=%s: trials are 1-%d", v, pc_tt_count());
            return fallback;
        }
        s_trial = n - 1;
    }
    s_startScene = pc_tt_start_scene(s_trial);
    s_bossScene = pc_tt_boss_scene(s_trial);
    // Testing: PC_TT_SCENE=<id> starts the trial at that scene, so the harness
    // can reach a boss without playing five areas first.
    if (const char* at = getenv("PC_TT_SCENE"))
    {
        unsigned int scene = scene_id_from_text(at);
        if (scene)
        {
            s_startScene = scene;
        }
    }
    char start[5], boss[5];
    scene_text(s_startScene, start);
    scene_text(s_bossScene, boss);
    s_phase = INTRO;
    s_introMs = 0;
    s_timeMs = 0;
    s_lastTick = pc_ticks_ms();
    pc_log("[tt] trial %d %s: start %.4s, boss %.4s", s_trial + 1, pc_tt_name(s_trial), start, boss);
    return s_startScene;
}

// Once per presented frame (pc_events_pump).
extern "C" void pc_timetrial_frame()
{
    pc_tt_menu_frame(); // the menu's row is shown with the menu's list
    if (s_phase == OFF)
    {
        read_pad(); // the menu's row is the way in; this is its keyboard shortcut
        return;
    }
    read_pad();
    if (s_phase == OFF)
    {
        return; // the pad's B closed the page
    }
    unsigned int now = pc_ticks_ms();
    unsigned int dt = now - s_lastTick;
    s_lastTick = now;

    if (s_phase == INTRO || s_phase == RUNNING)
    {
        if (!s_rulesApplied && pc_tt_playing())
        {
            s_rulesApplied = pc_tt_apply_rules() != 0;
            if (s_rulesApplied)
            {
                pc_log("[tt] trial %d rules on: 1 hit point, all upgrades, gates open", s_trial + 1);
            }
        }
        if (s_rulesApplied)
        {
            pc_tt_hold_health();
        }
        if (s_phase == INTRO && pc_tt_playing())
        {
            s_introMs += dt;
            if (s_introMs >= 3000)
            {
                s_phase = RUNNING;
                s_timeMs = 0;
                pc_log("[tt] trial %d running", s_trial + 1);
            }
        }
        else if (s_phase == RUNNING && pc_tt_playing())
        {
            s_timeMs += dt;
        }
        // The Mastermind has no villain subtype: its flag is the end of trial 4.
        if (s_phase == RUNNING && pc_tt_boss_subtype(s_trial) == 0 && pc_tt_mastermind_beaten(s_trial))
        {
            finish();
        }
    }

    char banner[256];
    char clock[16];
    clock_text(s_timeMs, clock, sizeof(clock));
    switch (s_phase)
    {
    case INTRO:
        snprintf(banner, sizeof(banner), "TIME TRIAL %d\n%s\n\nSTART!", s_trial + 1, pc_tt_name(s_trial));
        pc_render_set_banner(banner, 1);
        pc_render_set_timer(clock);
        break;
    case RUNNING:
        pc_render_set_banner("", 0);
        pc_render_set_timer(clock);
        break;
    case FAILED:
        snprintf(banner, sizeof(banner), "RUN FAILED\n\nTIME  %s\n\nA  RETRY\nB  MAIN MENU", clock);
        pc_render_set_banner(banner, 1);
        pc_render_set_timer(clock);
        break;
    case RANKED:
        // The same spacing as the fail screen: a blank line between the entries.
        snprintf(banner, sizeof(banner), "TRIAL COMPLETE\n\nTIME  %s\n\nRANK  %s\n\nA  RETRY\nB  MAIN MENU",
                 clock, s_result);
        pc_render_set_banner(banner, 1);
        pc_render_set_timer(clock);
        break;
    case PAGE:
    {
        // The design's page beside New Game and Load Game: the four trials, the
        // cursor on one, and the keys. The screen stays dimmed behind it.
        show_page();
        break;
    }
    default:
        break;
    }
}

// The trial's boss died (zEntVillain.cpp, the villains' death goal).
extern "C" void pc_timetrial_boss_defeated(int subtype)
{
    if (s_phase != RUNNING)
    {
        return;
    }
    int boss = pc_tt_boss_subtype(s_trial);
    if (boss != 0 && subtype == boss)
    {
        finish();
    }
}

// A hit is about to be taken off (zEntPlayer.cpp, before the game subtracts
// it). The trial's one hit point is put back here as well as once a frame, so a
// hit that lands just after the game refilled him (a respawn, a save point, a
// scene change) is still the run's last one: at one point any damage is all of
// it, whatever the game had just given him.
extern "C" void pc_timetrial_before_hit()
{
    if (s_phase == INTRO || s_phase == RUNNING)
    {
        pc_tt_hold_health();
    }
}

// Scooby lost his one hit point (zEntPlayer.cpp, the death branch). The game
// respawns him at the checkpoint; the clock is already stopped, and A starts
// the trial again from its first scene. The intro's three seconds are play too,
// with the rules already on, so a hit there ends the run as well.
extern "C" void pc_timetrial_player_died()
{
    if (s_phase != INTRO && s_phase != RUNNING)
    {
        return;
    }
    s_phase = FAILED;
    pc_log("[tt] failed trial %d after %.1fs", s_trial + 1, s_timeMs / 1000.0);
}

// The main menu's own Time Trial row (a finished game's, see
// src/Game/zPCTimeTrial.cpp) asks for the page, exactly as the keyboard does: the
// list is the same one either way.
extern "C" void pc_timetrial_page_open()
{
    // The row has hidden the menu's own list by now, so this cannot wait for it
    // to be on screen: the row is the proof that the page is wanted.
    if (s_phase == OFF && pc_tt_menu_row())
    {
        s_cursor = 0;
        s_phase = PAGE;
        s_pageOpenedMs = pc_ticks_ms();
        pc_log("[tt] page open");
        show_page();
    }
}

// The page and the fail/rank screens' input: the SDL layer's keys and the pad's
// buttons both come here, and a screen that is up takes everything, so nothing
// reaches the game behind it.
extern "C" int pc_timetrial_input(int what)
{
    switch (s_phase)
    {
    case PAGE:
        if (pc_ticks_ms() - s_pageOpenedMs < kPageSettle)
        {
            return 1;
        }
        if (what == PC_TT_PREV)
        {
            s_cursor = (s_cursor + pc_tt_count() - 1) % pc_tt_count();
            show_page();
        }
        else if (what == PC_TT_NEXT)
        {
            s_cursor = (s_cursor + 1) % pc_tt_count();
            show_page();
        }
        else if (what == PC_TT_OK)
        {
            start_from_page();
        }
        else if (what == PC_TT_BACK)
        {
            pc_log("[tt] page closed");
            close_page();
            return 0; // the screen under the page gets the B and goes back itself
        }
        return 1;
    case FAILED:
    case RANKED:
        if (what == PC_TT_OK)
        {
            retry();
        }
        else if (what == PC_TT_BACK)
        {
            quit_to_title();
        }
        return 1;
    default:
        if (what == PC_TT_OPEN && s_phase == OFF && pc_tt_menu_row())
        {
            s_cursor = 0;
            pc_tt_menu_choose(); // the menu's own transition, then the page
            return 1;
        }
        return 0;
    }
}

// A page or a screen is up: the game gets no input (pc/src/pad.cpp).
extern "C" int pc_timetrial_blocks_input()
{
    return s_phase == PAGE || s_phase == FAILED || s_phase == RANKED;
}

// The fail and rank screens stop the world (zGame.cpp): the clock is already
// stopped, and nothing done behind them can change the frame they show.
extern "C" int pc_timetrial_holds_world() { return s_phase == FAILED || s_phase == RANKED; }

extern "C" int pc_timetrial_phase() { return s_phase; }

// The menu row's words. The game's text assets are a four byte prefix then the
// string, which is all zUIFont_Render reads (text + 4), so the port can serve one
// of its own: xSTFindAsset asks pc_asset_override first (xstransvc.cpp).
static const char sRowText[] = "\0\0\0\0TIME TRIAL";

extern "C" unsigned int pc_timetrial_row_text_id()
{
    // Not an xStrHash name: the port's own mark, in a range no packaged asset
    // (whose ids are hashes of four character scene names) lands in.
    return 0x7EE70001u;
}

extern "C" void* pc_asset_override(unsigned int aid, unsigned int* size)
{
    if (aid != pc_timetrial_row_text_id())
    {
        return NULL;
    }
    if (size)
    {
        *size = sizeof(sRowText);
    }
    return (void*)sRowText;
}
