#ifdef PC_PORT
// Time trial mode, game side (the mode itself is pc/src/timetrial.cpp, the
// design pc/docs/timetrial.md). This holds what only the game knows: which
// scene each trial starts in, which boss ends it, and the calls that set a run
// up (rules) and leave one (warp back, quit to the title).
#include <stdio.h>
#include "zGlobals.h"
#include "zScene.h"

extern "C" {
void pc_log(const char* fmt, ...);
int pc_dbg_warp(unsigned int sceneID);
void pc_dbg_all_upgrades();
void pc_dbg_all_warps();
signed int zGameStateGet();
void zGameStateSwitch(signed int state);
signed int zMenuRunning();
unsigned int zVarEntryCB_eVareVarDefeatedMM();
}

// One trial. The start scenes are the area table's own order: a trial starts
// five areas before its boss's area, at the first scene there.
//   Black Knight: O008 is area 24 (O005, O006, O008) -> area 19 (I001).
//   Green Ghost:  G009 is area 9  (G007, G008, G009) -> area 4  (E007).
//   Redbeard:     W028 is area 18 (W027, W028)       -> area 13 (L011).
//   Mastermind:   S004 is area 29 (S004, S005)       -> area 24 (O005).
// The last trial is the whole game from the hub and is not built yet: its
// rules (no saving, warping from the map screen anywhere) need the map screen.
struct PcTrial
{
    const char* name;
    unsigned int startScene;
    unsigned int bossScene; // 0 for the Mastermind, which ends on its own flag
    int bossSubtype;        // 0 for the Mastermind
};

static PcTrial sTrials[] = {
    { "The Black Knight", 'I001', 'O008', 41 },
    { "The Green Ghost", 'E007', 'G009', 42 },
    { "Redbeard", 'L011', 'W028', 43 },
    { "The Mastermind", 'O005', 'S004', 0 },
};

enum { ePcTrials = (int)(sizeof(sTrials) / sizeof(sTrials[0])) };

extern "C" int pc_tt_count() { return ePcTrials; }

extern "C" const char* pc_tt_name(int i)
{
    return i >= 0 && i < ePcTrials ? sTrials[i].name : "";
}

extern "C" unsigned int pc_tt_start_scene(int i)
{
    return i >= 0 && i < ePcTrials ? sTrials[i].startScene : 0;
}

extern "C" unsigned int pc_tt_boss_scene(int i)
{
    return i >= 0 && i < ePcTrials ? sTrials[i].bossScene : 0;
}

extern "C" int pc_tt_boss_subtype(int i) { return i >= 0 && i < ePcTrials ? sTrials[i].bossSubtype : 0; }

// The Mastermind has no villain subtype: it ends on the zVar flag the game sets
// when the endgame call runs (the achievements' own `beat_mastermind`).
extern "C" int pc_tt_mastermind_beaten(int i)
{
    return i >= 0 && i < ePcTrials && sTrials[i].bossSubtype == 0 && zVarEntryCB_eVareVarDefeatedMM() != 0;
}

// A level is running and no menu is up: what the clock counts. The same test
// the achievements' watchers use for "play has begun" (pc_ach_playing), so the
// clock and the milestones agree on when a run is live.
extern "C" int pc_tt_playing() { return !zMenuRunning() && globals.sceneCur != NULL; }

extern "C" unsigned int pc_tt_scene() { return globals.sceneCur ? globals.sceneCur->sceneID : 0; }

// The trial's rules that can be set from outside play: one hit point and every
// upgrade. The gates are the game's own "all warp gates" cheat; the snack
// gates and locked doors are entities in the scenes, which a first pass does
// not open (pc/docs/timetrial.md, "Not built yet").
extern "C" int pc_tt_apply_rules()
{
    if (globals.sceneCur == NULL)
    {
        return 0;
    }
    globals.player.Health = 1;
    pc_dbg_all_upgrades();
    pc_dbg_all_warps();
    return 1;
}

// The game gives the player his full health back as scenes come up (a respawn
// sets three, a level load restores five), so the trial's one hit point is held
// every frame of a run rather than set once.
extern "C" void pc_tt_hold_health()
{
    if (globals.sceneCur != NULL && globals.player.Health > 1)
    {
        globals.player.Health = 1;
    }
}

extern "C" int pc_tt_warp_to(unsigned int scene) { return pc_dbg_warp(scene); }

// Leaves the game loop; zMain shows the menu again on its next pass, which is
// the title screen the pause menu's quit reaches as well.
extern "C" void pc_tt_quit_to_title() { zGameStateSwitch(7); }

#endif // PC_PORT
