#ifdef PC_PORT
// Time trial mode, game side (the mode itself is pc/src/timetrial.cpp, the
// design pc/docs/timetrial.md). This holds what only the game knows: which
// scene each trial starts in, which boss ends it, and the calls that set a run
// up (rules) and leave one (warp back, quit to the title).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zGlobals.h"
#include "zScene.h"
#include "zUI.h"
#include "zCounter.h"
#include "xMemMgr.h"
#include "xString.h"

extern unsigned int gActiveHeap;
// The mode's row's words: a text asset the port serves (pc/src/timetrial.cpp).
extern "C" unsigned int pc_timetrial_row_text_id();
// zScene.cpp's: registers a UI font row the port made with the current scene.
_zUIFont* pc_scene_add_uifont(const _zUIFont* ent);

extern "C" {
// The port's own functions: pc/src/*, and the mode switch zGameState.cpp adds.
void pc_log(const char* fmt, ...);
int pc_dbg_warp(unsigned int sceneID);
void pc_dbg_all_upgrades();
void pc_dbg_all_warps();
void pc_tt_leave_menu_for_new_game();
}

// The game's own, and so C++ linkage: inside the block above they resolve to the
// linker's generated stubs, which return 0 — zMenuRunning would never report the
// menu (the clock would start on the title screen), quitting to the title would
// do nothing, and the Mastermind's flag would never be set, so trial 4 could
// never finish.
signed int zGameStateGet();
void zGameStateSwitch(signed int state);
signed int zMenuRunning();
unsigned int zVarEntryCB_eVareVarDefeatedMM();
unsigned int xEntIsVisible(_xEnt* ent);
char* xSTAssetName(unsigned int aid);
void* xSTFindAsset(unsigned int aid, unsigned int* size);
void zVarUnlockEndGame();
void zEntEvent(xBase* to, unsigned int toEvent);
signed int zUIFontEventCB(xBase* from, xBase* to, unsigned int toEvent, float* toParam,
                          xBase* toParamWidget);
// zEntPickup.cpp's: takes a trial scene's snack gates out of it.
signed int zEntPickup_PCHideSnackGates();
extern "C" void pc_timetrial_page_open();

// Set once the menu has offered the mode's row: a finished game's menu only.
static int s_menuRow = 0;
static _zUIFont* s_menuRowEnt = NULL;

// A trial's rules are on: this scene is a run, not the story. Only then does a
// scene's locked door come open and its snack gates leave (pc_tt_hold_health).
static int s_rulesOn = 0;
static unsigned int s_gatesScene; // the scene whose gates were opened for the run

// One trial. The start scenes are the area table's own order: a trial starts
// five areas before its boss's area, at the first scene there, except where the
// design names the level.
//   Black Knight: the design starts it in Don't Panic in the Attic Part 3, the
//                 attic area's (23: O001, O002, O003, O004) third level, one
//                 area before O008's (area 24).
//   Green Ghost:  G009 is area 9  (G007, G008, G009) -> area 4  (E007).
//   Redbeard:     W028 is area 18 (W027, W028)       -> area 13 (L011).
//   Mastermind:   S004 is area 29, after the Little Lab of Horrors (area 28:
//                 S001, S002, S003). Its trial starts in the lab's first
//                 level, Little Lab of Horrors Part 1 (S001).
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
    { "The Black Knight", 'O003', 'O008', 41 },
    { "The Green Ghost", 'E007', 'G009', 42 },
    { "Redbeard", 'L011', 'W028', 43 },
    { "The Mastermind", 'S001', 'S004', 0 },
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

// The trial's rules that can be set from outside play: one hit point, every
// upgrade, and every warp gate open. A scene's locked door and snack gates are
// entities in it, which the run opens as it enters (pc_tt_open_gates).
extern "C" int pc_tt_apply_rules()
{
    if (globals.sceneCur == NULL)
    {
        return 0;
    }
    globals.player.Health = 1;
    pc_dbg_all_upgrades();
    pc_dbg_all_warps();
    s_rulesOn = 1;
    s_gatesScene = 0; // the first frame opens this scene's gates
    return 1;
}

// The gates a run must not be stopped by: a locked door that wants keys and its
// keys, and the snack gates. The scene drives its door through its own counter
// (each key found decrements it, and the last one fires the links that open the
// door), so the counter is walked down the same way rather than the door being
// forced: the door's own script runs. The keys still standing on the ledge and
// the planks on the door are hidden with event 0x56, which removes them and
// their collision. The snack gates are not just opened but taken out of the
// scene, so a run never sees one (zEntPickup_PCHideSnackGates).
// Returns nonzero once the scene's objects were there to open; a scene that is
// still loading has none of them, and the caller tries again next frame.
static int pc_tt_open_gates()
{
    zScene* s = globals.sceneCur;
    _zCounter* keys;
    xBase* keyGroup;
    xBase* lockGroup;
    signed int gates;
    char scene[5];
    unsigned int i;
    int walked = 0;

    if (s == NULL)
    {
        return 0;
    }
    keys = (_zCounter*)zSceneFindObject(xStrHash("KEY_COUNTER"));
    keyGroup = zSceneFindObject(xStrHash("KEYS_GRP"));
    lockGroup = zSceneFindObject(xStrHash("LOCKS_GRP"));
    gates = zEntPickup_PCHideSnackGates();
    if (keys == NULL && keyGroup == NULL && lockGroup == NULL && gates == 0)
    {
        return 0; // the level is not up yet
    }
    if (keys != NULL)
    {
        while (keys->count > 0 && walked < 16)
        {
            zEntEvent((xBase*)keys, (xBase*)keys, 0xC); // a key found: the door's own path
            walked++;
        }
        keys->count = 0;
    }
    if (keyGroup != NULL)
    {
        zEntEvent((char*)"KEYS_GRP", 0x56); // the keys still on their ledge go
    }
    if (lockGroup != NULL)
    {
        zEntEvent((char*)"LOCKS_GRP", 0x56); // and the locks come off the door
    }
    globals.player.Inv_Key = 99; // anything scripted to read the count passes
    for (i = 0; i < 4; i++)
    {
        scene[i] = (char)(s->sceneID >> (24 - i * 8));
    }
    scene[4] = 0;
    pc_log("[tt] gates open in %s: key counter walked %d, keys %s, locks %s, snack gates hidden %d",
           scene, walked, keyGroup ? "hidden" : "none", lockGroup ? "hidden" : "none", gates);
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
    // Each scene of the run gets its gates opened once, as a scene load resets
    // them: a door the trial crosses must not be one it has to find keys for.
    if (s_rulesOn && globals.sceneCur != NULL && globals.sceneCur->sceneID != s_gatesScene)
    {
        if (pc_tt_open_gates())
        {
            s_gatesScene = globals.sceneCur->sceneID;
        }
    }
}

extern "C" int pc_tt_warp_to(unsigned int scene) { return pc_dbg_warp(scene); }

// Leaves the game loop; zMain shows the menu again on its next pass, which is
// the title screen the pause menu's quit reaches as well.
extern "C" void pc_tt_quit_to_title()
{
    s_rulesOn = 0;
    zGameStateSwitch(7);
}

// The design's way in: a Time Trial page beside New Game and Load Game. The menu
// is a scripted scene whose items are entities, so there is no row this code can
// add to it; the page is the port's own (pc/src/timetrial.cpp), offered while the
// menu's list is up. That is the test the menu's attract timer uses: the New Game
// button shown.
extern "C" int pc_tt_at_menu()
{
    if (!zMenuRunning() || globals.sceneCur == NULL)
    {
        return 0;
    }
    xBase* newGame = zSceneFindObject(xStrHash("MNU3 START NEWGAME"));
    return newGame != NULL && xEntIsVisible((_xEnt*)newGame) != 0;
}

// Selecting the row: the menu's own links send 0x60 to the row (see the splice
// below), which opens the port's trial page. Everything else is the UI font's.
static signed int pc_tt_row_event(xBase* from, xBase* to, unsigned int event, float* param,
                                  xBase* widget)
{
    if (getenv("PC_TTMENU") != NULL)
    {
        pc_log("[ttmenu] row event %02X", event);
    }
    if (event == 0x60)
    {
        pc_timetrial_page_open();
        return 1;
    }
    return zUIFontEventCB(from, to, event, param, widget);
}

static _zUIFont* pc_tt_find_row(zScene* s, const char* name)
{
    _zUIFont* rows = (_zUIFont*)s->baseList[33];
    unsigned int id = xStrHash((char*)name);
    unsigned int i;

    for (i = 0; i < s->baseCount[33]; i++)
    {
        if (rows[i].id == id)
        {
            return &rows[i];
        }
    }
    return NULL;
}

// One link of a row, by the event it answers and the event it sends on. Returns
// how many links it re-aimed (0 if the row has none of that kind).
static int pc_tt_point_link(_zUIFont* row, unsigned short from, unsigned short to,
                            unsigned int target, unsigned short targetEvent)
{
    int done = 0;
    unsigned int i;

    for (i = 0; i < row->linkCount; i++)
    {
        if (row->link[i].srcEvent == from && row->link[i].dstEvent == to)
        {
            row->link[i].dstAssetID = target;
            if (targetEvent)
            {
                row->link[i].dstEvent = targetEvent;
            }
            done++;
        }
    }
    return done;
}

// A link a row does not have: the row's links are replaced by a copy with the new
// one last (the shipped ones are the scene's memory and are left alone).
static void pc_tt_add_link(_zUIFont* row, unsigned short from, unsigned short to,
                           unsigned int target)
{
    unsigned int n = row->linkCount;
    p2LinkAsset* links = (p2LinkAsset*)xMemAlloc(gActiveHeap, (n + 1) * sizeof(p2LinkAsset));

    if (links == NULL)
    {
        return;
    }
    if (n != 0)
    {
        memcpy(links, row->link, n * sizeof(p2LinkAsset));
    }
    memset(&links[n], 0, sizeof(p2LinkAsset));
    links[n].srcEvent = from;
    links[n].dstEvent = to;
    links[n].dstAssetID = target;
    row->link = links;
    row->linkCount = (unsigned char)(n + 1);
}

// The mode's row is the menu's last one, below Credits: made here rather than
// taken from a shipped row, so the trailer's BONUS row keeps its place and its
// film. It is a copy of the Credits row's font, colours and size with its own
// words ("TIME TRIAL", a text asset the port serves: pc/src/timetrial.cpp),
// its own event handler, and its own links. The shipped rows are scene objects;
// pc_scene_add_uifont (zScene.cpp) registers this one in the same three places,
// which is what makes it render, update and answer the menu's links by id.
static const char* kRowName = "MNU3 START TIMETRIAL";
static unsigned int sRowId = 0; // xStrHash(kRowName), once
static int s_menuRowShown = 0;

// The row this port added, if the current scene still has it: the copy
// pc_scene_add_uifont made is what the scene walks, so a pointer from before a
// scene change is not it (and not one to write through).
static _zUIFont* pc_tt_our_row(zScene* s)
{
    _zUIFont* rows;
    xBase* found;
    unsigned int i;

    if (sRowId == 0)
    {
        sRowId = xStrHash((char*)kRowName);
    }
    found = zSceneFindObject(sRowId);
    rows = (_zUIFont*)s->baseList[33];
    for (i = 0; found != NULL && i < s->baseCount[33]; i++)
    {
        if ((xBase*)&rows[i] == found)
        {
            return &rows[i];
        }
    }
    return NULL;
}

// The mode's row, built from the Credits row (its font, colours, size and
// highlight) and handed to the scene.
static _zUIFont* pc_tt_make_row(_zUIFont* from, unsigned int rowId)
{
    _zUIFont row;
    zUIFontAsset* face;
    p2LinkAsset* links;
    unsigned int move = xStrHash((char*)"MNU3 TECHBUTTON1_MOVE");
    unsigned int confirm = xStrHash((char*)"MNU3 TECHBUTTON2_CONFIRM");

    face = (zUIFontAsset*)xMemAlloc(gActiveHeap, sizeof(zUIFontAsset));
    links = (p2LinkAsset*)xMemAlloc(gActiveHeap, 5 * sizeof(p2LinkAsset));
    if (face == NULL || links == NULL)
    {
        return NULL;
    }

    *face = *from->fasset;
    face->pos.y = from->fasset->pos.y + 40.0f; // one row under Credits
    face->textAssetID = pc_timetrial_row_text_id();

    row = *from;
    row.id = rowId;
    row.fasset = face;
    row.uiFontFlags = face->uiFontFlags;
    // The row's flags as shipped (0x34: 0x4 is what zUIFont_Render draws, so a row
    // is drawn at all), less the highlight (0x2) it has not earned yet, plus the
    // focus (0x8) the menu gives its rows through the group they are in — a group
    // this row is not in, and a row reads the pad only while focused and
    // highlighted (zUI_PreUpdate).
    row.uiFlags = (from->uiFlags & ~2u) | 8u;
    row.uiButton = 0;
    row.flags &= ~1; // hidden until the list is up (pc_tt_menu_frame)
    row.eventFunc = pc_tt_row_event;
    row.link = links;
    row.linkCount = 5;

    // Up to Credits, the menu's own highlight move and confirm, and the way in:
    // 0x60 is the port's marker, which opens the page. No link down: the mode's
    // row is the last one in the list.
    memset(links, 0, 5 * sizeof(p2LinkAsset));
    links[0].srcEvent = 0x49;
    links[0].dstEvent = 0x50;
    links[0].dstAssetID = rowId;
    links[1].srcEvent = 0x49;
    links[1].dstEvent = 0x4F;
    links[1].dstAssetID = from->id;
    links[2].srcEvent = 0x4F;
    links[2].dstEvent = 0x18;
    links[2].dstAssetID = move;
    links[3].srcEvent = 0x3F;
    links[3].dstEvent = 0x18;
    links[3].dstAssetID = confirm;
    links[4].srcEvent = 0x3F;
    links[4].dstEvent = 0x60;
    links[4].dstAssetID = rowId;

    return pc_scene_add_uifont(&row);
}

// The main menu's rows and the links that move between them (zMenu.cpp calls this
// from zMenuSetup). PC_TTMENU=1 dumps them: the shipped rows, then the mode's.
extern "C" void pc_tt_menu_setup()
{
    zScene* s = globals.sceneCur;
    _zUIFont* credits;
    _zUIFont* row;

    if (s == NULL || s->sceneID != 'MNU3')
    {
        return;
    }

    if (getenv("PC_TTMENU") != NULL)
    {
        _zUIFont* rows = (_zUIFont*)s->baseList[33];
        unsigned int i;
        for (i = 0; i < s->baseCount[33]; i++)
        {
            _zUIFont* f = &rows[i];
            unsigned int j;
            pc_log("[ttmenu] %08X %s pos %.0f,%.0f vis %d baseFlags %u uiFlags %u links %u",
                   f->id, xSTAssetName(f->id), f->fasset->pos.x, f->fasset->pos.y,
                   xEntIsVisible((_xEnt*)f), f->baseFlags, f->uiFlags, f->linkCount);
            pc_log("[ttmenu]    color %u,%u,%u,%u mode %u font %u", f->fasset->color[0],
                   f->fasset->color[1], f->fasset->color[2], f->fasset->color[3],
                   f->fasset->mode, f->fasset->fontID);
            for (j = 0; j < f->linkCount; j++)
            {
                p2LinkAsset* l = &f->link[j];
                pc_log("[ttmenu]    src %02X dst %02X -> %08X %s chk %08X", l->srcEvent, l->dstEvent,
                       l->dstAssetID, xSTAssetName(l->dstAssetID), l->chkAssetID);
            }
        }
    }

    if (getenv("PC_ENDGAME") != NULL)  // a debug switch, like PC_SCENE: see debug_hooks.cpp
    {
        zVarUnlockEndGame();
    }

    // The menu is entered more than once in the same scene (title, menu, title),
    // so the row is only made the first time.
    row = pc_tt_our_row(s);
    if (row == NULL)
    {
        credits = pc_tt_find_row(s, "MNU3 START CREDITS");
        if (credits == NULL)
        {
            return;
        }
        row = pc_tt_make_row(credits, sRowId);
        if (row == NULL)
        {
            return;
        }
        pc_log("[tt] time trial row added below credits");
    }

    // Credits is the list's last row and has no way down, so the mode's row hangs
    // off it. That one link, which Credits gains, is the only change to a shipped
    // row: every other row keeps its place, its links and its behaviour.
    credits = pc_tt_find_row(s, "MNU3 START CREDITS");
    if (credits != NULL)
    {
        if (pc_tt_point_link(credits, 0x4A, 0x4F, row->id, 0) == 0)
        {
            pc_tt_add_link(credits, 0x4A, 0x4F, row->id);
        }
    }

    s_menuRowEnt = row; // s_menuRow follows Credits from pc_tt_menu_frame
}

// The menu's own script shows, hides and fades the rows it shipped; the mode's
// row follows the Credits row instead of being driven: same colours (the menu
// fades a row's text, not the screen, so this is the fade) and up only while
// Credits is, which leaves it away over the attract film, the trailer, Options,
// Credits and the game, and with the list in a transition.
extern "C" void pc_tt_menu_frame()
{
    zScene* s = globals.sceneCur;
    _zUIFont* row;
    _zUIFont* credits;
    int up;

    if (s == NULL || s->sceneID != 'MNU3')
    {
        s_menuRowEnt = NULL;
        s_menuRowShown = 0;
        s_menuRow = 0;
        return;
    }
    row = pc_tt_our_row(s);
    credits = pc_tt_find_row(s, "MNU3 START CREDITS");
    if (row == NULL || credits == NULL)
    {
        return;
    }
    s_menuRowEnt = row;
    memcpy(row->fasset->color, credits->fasset->color, 4);
    memcpy(row->fasset->bcolor, credits->fasset->bcolor, 4);

    up = xEntIsVisible((_xEnt*)credits) != 0;
    if (up != s_menuRowShown)
    {
        zEntEvent((xBase*)row, up ? 3 : 4); // the UI font's show and hide
        s_menuRowShown = up;
    }
    s_menuRow = up;
}

// The page's keyboard shortcut: choosing the row, so it plays the same camera
// and timer the pad's A does and the page comes up over the computer.
extern "C" void pc_tt_menu_choose()
{
    if (s_menuRowEnt != NULL)
    {
        zEntEvent((xBase*)s_menuRowEnt, 0x3F);
    }
}

// The menu's row is up: the page, and its keyboard shortcut, only open from it.
extern "C" int pc_tt_menu_row() { return s_menuRow; }

// Starting from the page is a new game like the menu's own: the mode switch ends
// zMenuLoop, and zMain starts a new game, in the scene the trial asks for
// (pc_timetrial_boot_scene).
extern "C" int pc_tt_start_new_game()
{
    if (!zMenuRunning())
    {
        return 0;
    }
    pc_tt_leave_menu_for_new_game();
    return 1;
}

#endif // PC_PORT
