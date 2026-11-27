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
// Renderer (pc/rw/rw_render.cpp).
void pc_render_set_banner(const char* text, int dim);
void pc_render_set_timer(const char* text);
}

namespace {

enum Phase { OFF, INTRO, RUNNING, FAILED, RANKED };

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
unsigned int s_startScene, s_bossScene;
unsigned int s_lastTick, s_timeMs, s_introMs;
bool s_rulesApplied;
char s_result[64]; // the rank letter, once the trial is done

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

} // namespace

// The scene New Game starts in (zMain.cpp through pc_debug_start_scene): a
// trial replaces it with its own first scene.
extern "C" unsigned int pc_timetrial_boot_scene(unsigned int fallback)
{
    const char* v = getenv("PC_TIMETRIAL");
    if (!v || !*v || s_phase != OFF)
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
    if (s_phase == OFF)
    {
        return;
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
        snprintf(banner, sizeof(banner), "TRIAL COMPLETE\n\nTIME  %s\nRANK  %s\n\nA  RETRY\nB  MAIN MENU", clock,
                 s_result);
        pc_render_set_banner(banner, 1);
        pc_render_set_timer(clock);
        break;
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

// Overlay input while a fail or rank screen is up: A restarts, B goes to the
// title. Returns nonzero when the key was used.
extern "C" int pc_timetrial_key(int key)
{
    if (s_phase != FAILED && s_phase != RANKED)
    {
        return 0;
    }
    if (key == PC_MENU_OK)
    {
        retry();
    }
    else if (key == PC_MENU_BACK)
    {
        quit_to_title();
    }
    return 1;
}

extern "C" int pc_timetrial_phase() { return s_phase; }
