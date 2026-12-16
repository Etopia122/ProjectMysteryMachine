#include "xBase.h"
#include "xString.h"
#include "xserializer.h"
#include "zGlobals.h"
#include "zEnt.h"

#ifdef PC_PORT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern "C" void pc_log(const char* fmt, ...);
extern "C" int pc_ps2_find_csn_by_sound(const char* soundName, unsigned int* assetIDOut);
extern "C" unsigned int pc_debug_scene_id();
signed int zGameStateGet();
#endif

class xCutscene;
class zCutsceneZbufferHack;

class zCutsceneMgrAsset : public p2BaseAsset
{
public:
    unsigned int cutsceneAssetID; // 0x8
    unsigned int flags;           // 0xC
    float interpSpeed;            // 0x10
    float startTime[15];          // 0x14
    float endTime[15];            // 0x50
    unsigned int emitID[15];      // 0x8C
};

class _zCutsceneMgr : public xBase
{
public:
    zCutsceneMgrAsset* tasset;   // 0x10
    xCutscene* csn;              // 0x14
    unsigned int stop;           // 0x18
    zCutsceneZbufferHack* zhack; // 0x1C
    unsigned int state;          // 0x20: 1/2 FMV load/play, 4 PC realtime cutscene
};

// The GameCube build plays each cutscene as an FMV (fmvName).
class zCutSceneNames
{
public:
    char name[64];     // 0x0
    signed int played; // 0x40
    signed int skipOK; // 0x44
    char fmvName[64];  // 0x48
};

static zCutSceneNames zCutSceneNamesTable[14] = {
    { "cin_1", 0, 1, "cin1" },
    { "cin_2", 0, 1, "cin2" },
    { "cin_3", 0, 1, "cin3" },
    { "cin_4", 0, 1, "cin4" },
    { "cin_5", 0, 1, "cin5" },
    { "cin_6", 0, 1, "cin6" },
    { "cin_7", 0, 1, "cin7" },
    { "cin_8", 0, 1, "cin8" },
    { "cin_9", 0, 1, "cin9" },
    { "cin_10", 0, 1, "cin10" },
    { "cin_11", 0, 0, "cin11" },
    { "cin_mm_post_death", 0, 0, "cin_mmpd" },
    { "cin_mm_scare", 0, 1, "cin_mmsc" },
    { "cin_sh_barrel", 0, 1, "cin_shbr" },
};

static signed int gCutsceneSkipOK;

void iCameraSetNearFarClip(float nearPlane, float farPlane);
signed int xCutscene_Destroy(xCutscene* csn);
unsigned int zFMVPlay(char* filename, unsigned int buttons, float time);
#ifdef PC_PORT
xCutscene* xCutscene_Create(unsigned int id);
xCutscene* xCutscene_DebugCreate(unsigned int id);
signed int xCutscene_LoadStart(xCutscene* csn);
signed int xCutscene_LoadStep(xCutscene* csn);
signed int xCutscene_Update(xCutscene* csn, float dt);
signed int xCutscene_IsReady(xCutscene* csn);
float xCutscene_GetTime(xCutscene* csn);
void xCutscene_SetCamera(xCutscene* csn);
void xCutscene_Render(xCutscene* csn);
void xCutscene_RestoreCamera(xCutscene* csn);
#endif

void zMusicPause();
void zMusicUnpause(signed int);

signed int zCutsceneMgrEventCB(xBase* from, xBase* to, unsigned int toEvent, float* toParam,
                               xBase* toParamWidget);

// Functions are in reverse DOL order (-inline deferred emits last to first).

void zCutsceneMgrInit(void* b, void* tasset)
{
    _zCutsceneMgr* t = (_zCutsceneMgr*)b;

    xBaseInit(t, (p2BaseAsset*)tasset);
    t->eventFunc = zCutsceneMgrEventCB;
    t->tasset = (zCutsceneMgrAsset*)tasset;
    t->csn = 0;
    if (t->linkCount)
    {
        t->link = (p2LinkAsset*)(t->tasset + 1);
    }
    else
    {
        t->link = 0;
    }
}

void zCutsceneMgrSave(_zCutsceneMgr*, xSerial* s)
{
    for (unsigned int i = 0; i < 14; i++)
    {
        if (zCutSceneNamesTable[i].played)
        {
            s->Write_b1(1);
        }
        else
        {
            s->Write_b1(0);
        }
    }
}

void zCutsceneMgrLoad(_zCutsceneMgr*, xSerial* s)
{
    for (unsigned int i = 0; i < 14; i++)
    {
        s->Read_b1(&zCutSceneNamesTable[i].played);
    }
}

void zCutSceneNamesTable_clearAll()
{
    for (signed int i = 0; i < 14; i++)
    {
        zCutSceneNamesTable[i].played = 0;
    }
}

signed int zCutsceneMgrEventCB(xBase* from, xBase* to, unsigned int toEvent, float* toParam,
                               xBase* toParamWidget)
{
    _zCutsceneMgr* t = (_zCutsceneMgr*)to;

    switch (toEvent)
    {
    case 0x18:
    {
        unsigned int idx = 0;
        gCutsceneSkipOK = 1;
        for (unsigned int i = 0; i < 14; i++)
        {
            if (t->tasset->cutsceneAssetID == xStrHash(zCutSceneNamesTable[i].name))
            {
                idx = i;
                zCutSceneNamesTable[i].played = 1;
                gCutsceneSkipOK = zCutSceneNamesTable[i].skipOK;
                break;
            }
        }
#ifdef PC_PORT
        // In realtime mode the cutscene is already playing from the PS2 data.
        if (!(t->state & 4))
        {
            zFMVPlay(zCutSceneNamesTable[idx].fmvName,
                        zCutSceneNamesTable[idx].skipOK ? 0x10000 : 0, 3.0f);
            t->state |= 2;
        }
#else
        zFMVPlay(zCutSceneNamesTable[idx].fmvName,
                    zCutSceneNamesTable[idx].skipOK ? 0x10000 : 0, 3.0f);
        t->state |= 2;
#endif
        break;
    }
    case 0x13:
        t->stop = 1;
        break;
    case 0xBE:
        zMusicPause();
#ifdef PC_PORT
        if (!globals.cmgr)
        {
            t->stop = 0;
            t->csn = xCutscene_Create(t->tasset->cutsceneAssetID);
            if (t->csn)
            {
                xCutscene_LoadStart(t->csn);
                t->state = 4;
                globals.cmgr = t;
            }
            else
            {
                // No PS2 ISO/CSN data: fall back to the GameCube FMV.
                t->state = 1;
                globals.cmgr = t;
            }
        }
#else
        if (!globals.cmgr)
        {
            t->stop = 0;
            globals.cmgr = t;
        }
        t->state = 1;
#endif
        break;
    case 0xBF:
        break;
    case 0xA:
        xBaseReset(t, t->tasset);
        if (t->csn)
        {
            xCutscene_Destroy(t->csn);
        }
        t->csn = 0;
#ifdef PC_PORT
        if (globals.cmgr == t)
        {
            globals.cmgr = 0;
        }
        t->state = 0;
#endif
        break;
    }

    return 1;
}

void zCutsceneMgrFinishLoad(xBase* to)
{
    _zCutsceneMgr* volatile t = (_zCutsceneMgr*)to;
}

#ifdef PC_PORT
static void zCutsceneMgrFinish(_zCutsceneMgr* t)
{
    signed int unpause;
    if (t->tasset->cutsceneAssetID == xStrHash("cin_2") ||
        t->tasset->cutsceneAssetID == xStrHash("cin_4") ||
        t->tasset->cutsceneAssetID == xStrHash("cin_6") ||
        t->tasset->cutsceneAssetID == xStrHash("cin_10"))
    {
        unpause = 1;
    }
    else
    {
        unpause = 0;
    }
    globals.cmgr = 0;
    zMusicUnpause(unpause);
    zEntEvent(t, t, 0xBF);
    zEntEvent(&globals.player.ent, 9);
    zEntEvent(&globals.player.ent, 3);
    iCameraSetNearFarClip(0.0f, 0.0f);
    t->stop = 0;
}
#endif

void zCutsceneMgrUpdate(xBase* to, _xScene* sc, float dt)
{
    _zCutsceneMgr* t = (_zCutsceneMgr*)to;

#ifdef PC_PORT
    if (t->state & 4)
    {
        if (!t->csn)
        {
            t->state &= ~4;
            globals.cmgr = 0;
            t->stop = 0;
            return;
        }
        if (!xCutscene_IsReady(t->csn))
        {
            if (!xCutscene_LoadStep(t->csn))
            {
                // Could not load the PS2 data: use the GameCube FMV fallback.
                xCutscene_Destroy(t->csn);
                t->csn = 0;
                t->state = 1;
                t->stop = 0;
                return;
            }
            zEntEvent(t, t, 0x18);
            zEntEvent(&globals.player.ent, 8);
            zEntEvent(&globals.player.ent, 4);
            return;
        }
        if (!t->stop)
        {
            if (xCutscene_Update(t->csn, dt) != 0)
            {
                if (gCutsceneSkipOK && xCutscene_GetTime(t->csn) > 4.0f && globals.pad0 &&
                    (globals.pad0->pressed & 0xF0001u))
                {
                    t->stop = 1;
                }
                return;
            }
        }
        xCutscene_RestoreCamera(t->csn);
        xCutscene_Destroy(t->csn);
        t->csn = 0;
        t->state &= ~4;
        zCutsceneMgrFinish(t);
        return;
    }
#endif

    if (t->state & 1)
    {
        t->state &= ~1;
        zEntEvent(t, t, 0x18);
    }
    if (t->state & 2)
    {
        t->state &= 2;
        zEntEvent(t, t, 0x13);
    }

    if (t->stop)
    {
#ifdef PC_PORT
        zCutsceneMgrFinish(t);
#else
        signed int unpause;
        if (t->tasset->cutsceneAssetID == xStrHash("cin_2") ||
            t->tasset->cutsceneAssetID == xStrHash("cin_4") ||
            t->tasset->cutsceneAssetID == xStrHash("cin_6") ||
            t->tasset->cutsceneAssetID == xStrHash("cin_10"))
        {
            unpause = 1;
        }
        else
        {
            unpause = 0;
        }
        globals.cmgr = 0;
        zMusicUnpause(unpause);
        zEntEvent(t, t, 0xBF);
        zEntEvent(&globals.player.ent, 9);
        zEntEvent(&globals.player.ent, 3);
        iCameraSetNearFarClip(0.0f, 0.0f);
        t->stop = 0;
#endif
    }
}

unsigned int zCutSceneNamesTable_getStatus(unsigned int number)
{
    return zCutSceneNamesTable[number - 1].played != 0;
}

#ifdef PC_PORT
// Called by zSceneRender and zGameLoop: the PS2 build draws the cutscene
// actors on top of the scene and drives the camera from the cutscene track.
void zCutsceneMgrRender()
{
    _zCutsceneMgr* t = (_zCutsceneMgr*)globals.cmgr;
    if (t && t->csn && xCutscene_IsReady(t->csn))
    {
        xCutscene_Render(t->csn);
    }
}

signed int zCutsceneMgrSetCamera()
{
    _zCutsceneMgr* t = (_zCutsceneMgr*)globals.cmgr;
    if (t && t->csn && xCutscene_IsReady(t->csn))
    {
        xCutscene_SetCamera(t->csn);
        return 1;
    }
    return 0;
}

// Debug test hook (PC_CUTSCENE): starts any PS2 cutscene in the running level,
// bypassing the scene's CTOC, so all realtime cutscenes can be played in-game.
static _zCutsceneMgr s_debugCutsceneMgr;
static zCutsceneMgrAsset s_debugCutsceneAsset;

extern "C" int pc_dbg_play_cutscene(const char* name)
{
    unsigned int sceneID = pc_debug_scene_id();
    if (!name || !*name || globals.sceneCur == NULL || globals.cmgr != NULL || sceneID == 0 ||
        sceneID == 0x4D4E5533u || zGameStateGet() != 1) // MNU3 title, scene loading
    {
        return 0;
    }
    unsigned int assetID = 0;
    if (name[0] == '0' && (name[1] == 'x' || name[1] == 'X'))
    {
        assetID = (unsigned int)strtoul(name, NULL, 16);
    }
    else
    {
        char sound[32];
        int n = 0;
        if (strcmp(name, "cin_sh_barrel") == 0)
        {
            strcpy(sound, "cin_shba_m");
        }
        else if (strcmp(name, "cin_mm_scare") == 0)
        {
            strcpy(sound, "cin_mmsc_m");
        }
        else if (strcmp(name, "cin_mm_post_death") == 0)
        {
            strcpy(sound, "cin_mmpd_m");
        }
        else if (sscanf(name, "cin_%d", &n) == 1 && n > 0 && n < 100)
        {
            snprintf(sound, sizeof(sound), "cin_%02d_m", n);
        }
        else
        {
            return 0;
        }
        if (!pc_ps2_find_csn_by_sound(sound, &assetID) || assetID == 0)
        {
            return 0;
        }
    }
    memset(&s_debugCutsceneMgr, 0, sizeof(s_debugCutsceneMgr));
    memset(&s_debugCutsceneAsset, 0, sizeof(s_debugCutsceneAsset));
    s_debugCutsceneAsset.cutsceneAssetID = xStrHash((char*)name);
    zCutsceneMgrInit(&s_debugCutsceneMgr, &s_debugCutsceneAsset);
    s_debugCutsceneMgr.csn = xCutscene_DebugCreate(assetID);
    if (!s_debugCutsceneMgr.csn)
    {
        pc_log("[debug] cutscene %s (asset %08X): no CSN data", name, assetID);
        return 0;
    }
    zMusicPause();
    xCutscene_LoadStart(s_debugCutsceneMgr.csn);
    s_debugCutsceneMgr.state = 4;
    s_debugCutsceneMgr.stop = 0;
    globals.cmgr = &s_debugCutsceneMgr;
    pc_log("[debug] cutscene %s (asset %08X) starting", name, assetID);
    return 1;
}
#endif

#ifdef PC_PORT
// Achievements harness: marks the first n cutscenes seen, the state playing
// them leaves behind (PC_CUTSCENES). Returns 0 until a level runs, so it is
// retried rather than firing on the title screen.
extern "C" int pc_dbg_unlock_cutscenes(unsigned int count)
{
    if (globals.sceneCur == NULL || count < 1 ||
        count > sizeof(zCutSceneNamesTable) / sizeof(zCutSceneNamesTable[0]))
    {
        return 0;
    }
    for (unsigned int i = 0; i < count; i++)
    {
        zCutSceneNamesTable[i].played = 1;
    }
    return 1;
}
#endif
