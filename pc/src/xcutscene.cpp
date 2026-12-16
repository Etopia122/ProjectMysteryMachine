// PlayStation 2 realtime cutscene player on the PC port.
//
// The PS2 version of the game plays its story cutscenes from CSN assets: a
// camera/actor timeline with SKB skeletal animation and inline models. The
// GameCube release replaced them with Bink FMV movies. This file implements the
// xCutscene API from the PS2 build using the PS2 CSN data read out of the disc
// image (pc/src/ps2_iso.cpp), while zCutsceneMgr keeps its FMV path as the
// fallback when no PS2 ISO is available.
//
// Simplified versus the PS2 original: inline PS2 ADPCM cutscene audio and
// DataType 4 morph targets (fake entities) are skipped; models, SKB animation,
// per-atomic visibility, camera tracks and FOV keys are implemented.
#include "pc_platform.h"
#include "ps2_iso.h"

#include "rwtypes.h"
#include "xMath3.h"
#include "xstransvc.h"
#include "zGlobals.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

class RpAtomic;
class RwCamera;

// Game functions used here (defined in the game code and the PC RW layer).
void iAnimEval(void* RawData, float time, unsigned int flags, _xVec3* tran, _xQuat* quat);
unsigned int iModelNumBones(RpAtomic* model);
void iModelQuatToMat(_xQuat* quat, _xVec3* tran, RwMatrixTag* mat);
void iModelAnimMatrices(RpAtomic* model, _xQuat* quat, _xVec3* tran, RwMatrixTag* mat);
signed int iModelCull(RpAtomic* model, RwMatrixTag* mat);
void iModelRender(RpAtomic* model, RwMatrixTag* mat);
RpAtomic* iModelFileNew(void* buffer, unsigned int size);
RpAtomic* iModelFile_RWMultiAtomic(RpAtomic* model);
void iModelUnload(RpAtomic* userdata);
void xQuatToMat(_xQuat* q, _xMat3x3* m);
void xMat3x3LMulRotY(_xMat3x3* o, _xMat3x3* m, float t);
void iCameraUpdatePos(RwCamera* cam, _xMat4x3* pos);
void iCameraSetFOV(RwCamera* cam, float fov);
void xSndStopAll();
void xSndUpdate(float dt);
extern float gCameraLastFov;

namespace {

const float kPi = 3.14159265358979323846f;

struct xCutsceneInfo
{
    unsigned int Magic; // "CTSN"
    unsigned int AssetID;
    unsigned int NumData;
    unsigned int NumTime;
    unsigned int MaxModel;
    unsigned int MaxBufEven;
    unsigned int MaxBufOdd;
    unsigned int HeaderSize;
    unsigned int VisCount;
    unsigned int VisSize;
    unsigned int BreakCount;
    unsigned int pad;
    char SoundLeft[16];
    char SoundRight[16];
};

struct xCutsceneData
{
    unsigned int DataType;
    unsigned int AssetID;
    unsigned int ChunkSize;
    union
    {
        unsigned int FileOffset;
        void* DataPtr;
    };
};

struct xCutsceneTime
{
    float StartTime;
    float EndTime;
    unsigned int NumData;
    unsigned int ChunkIndex;
};

struct xCutsceneBreak
{
    float Time;
    signed int Index;
};

struct xCutsceneAnimHdr
{
    unsigned int RootIndex;
    float Translate[3];
};

} // namespace

class xCutscene
{
public:
    xCutsceneInfo* Info;
    xCutsceneData* Data;
    unsigned int* TimeChunkOffs;
    unsigned int* Visibility;
    xCutsceneBreak* BreakList;
    xCutsceneTime* Play;
    xCutsceneTime* Stream;
    float Time;
    float CamTime;
    unsigned int PlayIndex;
    unsigned int Ready;
    float PlaybackSpeed;
    unsigned int Opened;

    // PC bookkeeping: CSN bytes own the tables above; models are loaded from
    // the CSN's model chunks (or borrowed from the scene asset store).
    unsigned char* fileData;
    unsigned int fileSize;
    void** models;
    unsigned char* modelOwned;
    unsigned int numModels;
    unsigned int playSize;
    xCutsceneTime* blockA;
    xCutsceneTime* blockB;
};

namespace {

unsigned int s_cutTocCount;
const unsigned char* s_cutTocInfo;

xCutsceneTime* readTimeBlock(xCutscene* csn, unsigned int index, xCutsceneTime* dest, unsigned int* destSize)
{
    if (!csn || !csn->TimeChunkOffs || index >= csn->Info->NumTime)
    {
        return NULL;
    }
    unsigned int start = csn->TimeChunkOffs[index];
    unsigned int end = csn->TimeChunkOffs[index + 1];
    if (end < start || end > csn->fileSize || start > csn->fileSize)
    {
        return NULL;
    }
    unsigned int size = end - start;
    memcpy(dest, csn->fileData + start, size);
    if (destSize)
    {
        *destSize = size;
    }
    return dest;
}

float snapCameraTime(const xCutscene* csn, float time)
{
    if (csn->Info->BreakCount != 0 && csn->BreakList)
    {
        for (unsigned int i = 0; i < csn->Info->BreakCount; i++)
        {
            if (csn->BreakList[i].Index == -1)
            {
                float dt = csn->BreakList[i].Time - time;
                if (dt > 0.0f && dt < 0.033333335f)
                {
                    return csn->BreakList[i].Time - 0.033333335f;
                }
            }
        }
    }
    return time;
}

void csCalcAnimMatrices(RwMatrixTag* animMat, RpAtomic* model, xCutsceneAnimHdr* ahdr, float time)
{
    _xVec3 tran[128];
    _xQuat quat[128];
    memset(tran, 0, sizeof(tran));
    memset(quat, 0, sizeof(quat));
    iAnimEval((unsigned char*)ahdr + 0x10, time, 0, tran, quat);

    unsigned int numBones = iModelNumBones(model);
    if (numBones > 128)
    {
        numBones = 128;
    }
    if (numBones == 0)
    {
        xQuatToMat(&quat[0], (_xMat3x3*)&animMat[0]);
        animMat[0].pos.x = tran[0].x + ahdr->Translate[0];
        animMat[0].pos.y = tran[0].y + ahdr->Translate[1];
        animMat[0].pos.z = tran[0].z + ahdr->Translate[2];
        animMat[0].pad3 = 0;
        return;
    }

    memset(&animMat[0], 0, sizeof(RwMatrixTag));
    animMat[0].right.x = 1.0f;
    animMat[0].up.y = 1.0f;
    animMat[0].at.z = 1.0f;
    animMat[0].pos.x = ahdr->Translate[0];
    animMat[0].pos.y = ahdr->Translate[1];
    animMat[0].pos.z = ahdr->Translate[2];

    // The root bones' translations place the actor; their rotations stay in the
    // bone matrices built by iModelAnimMatrices below.
    unsigned int rootIndex = ahdr->RootIndex;
    for (unsigned int i = 0; i < numBones && i <= rootIndex; i++)
    {
        animMat[0].pos.x += tran[i].x;
        animMat[0].pos.y += tran[i].y;
        animMat[0].pos.z += tran[i].z;
        tran[i].x = 0.0f;
        tran[i].y = 0.0f;
        tran[i].z = 0.0f;
    }
    iModelAnimMatrices(model, quat, tran, animMat + 1);
}

unsigned int visibilityMask(const xCutscene* csn, unsigned int modelIndex, float camTime)
{
    if (csn->Info->VisCount == 0 || !csn->Visibility)
    {
        return 0xFFFFFFFFu;
    }
    unsigned int mask = 0xFFFFFFFFu;
    unsigned int frame = (unsigned int)(camTime * 30.0f);
    const unsigned int* p = csn->Visibility;
    for (unsigned int i = 0; i < csn->Info->VisCount; i++)
    {
        unsigned int w0 = p[0];
        unsigned int w1 = p[1];
        unsigned int visModel = w0 & 0xFFFFu;
        unsigned int bit = (w0 >> 16) & 0x1Fu;
        unsigned int startFrame = w1 & 0xFFFFu;
        unsigned int endFrame = w1 >> 16;
        unsigned int span = endFrame - startFrame;
        if (visModel == modelIndex)
        {
            unsigned int idx = frame < span ? frame : span;
            if (((p[(idx >> 5) + 2] >> (idx & 31u)) & 1u) == 0)
            {
                mask &= ~(1u << bit);
            }
        }
        p += ((endFrame - startFrame) >> 5) + 3u;
    }
    return mask;
}

RpAtomic* modelForRecord(xCutscene* csn, const xCutsceneData* rec)
{
    for (unsigned int i = 0; i < csn->numModels; i++)
    {
        if (csn->Data[i].AssetID == rec->AssetID)
        {
            RpAtomic* model = (RpAtomic*)csn->models[i];
            if (model)
            {
                return model;
            }
            break;
        }
    }
    return (RpAtomic*)xSTFindAsset(rec->AssetID, NULL);
}

} // namespace

// ------------------------------------------------------------------ C++ API

void xCutscene_Init(void* toc)
{
    s_cutTocCount = 0;
    s_cutTocInfo = NULL;
    if (toc)
    {
        s_cutTocCount = *(unsigned int*)toc;
        s_cutTocInfo = (const unsigned char*)toc + 4;
    }
    pc_log("[cutscene] init: %u entries", s_cutTocCount);
}

xCutscene* xCutscene_Create(unsigned int id)
{
    xCutscene* csn = NULL;
    const unsigned char* tocEntry = NULL;
    if (!s_cutTocInfo)
    {
        return NULL;
    }
    const unsigned char* p = s_cutTocInfo;
    for (unsigned int i = 0; i < s_cutTocCount; i++)
    {
        const xCutsceneInfo* tinfo = (const xCutsceneInfo*)p;
        if (tinfo->Magic != 0x4E535443u || tinfo->HeaderSize < 0x50 || tinfo->HeaderSize > 0x100000)
        {
            pc_log("[cutscene] CTOC entry %u is invalid (magic %08X, header %X)", i,
                   tinfo->Magic, tinfo->HeaderSize);
            break;
        }
        if (tinfo->AssetID == id)
        {
            tocEntry = p;
            break;
        }
        p += tinfo->HeaderSize;
    }
    if (!tocEntry)
    {
        pc_log("[cutscene] id %08X not in scene CTOC", id);
        return NULL;
    }

    void* data = NULL;
    unsigned int size = 0;
    char source[160];
    if (!pc_ps2_load_csn(id, &data, &size, source, sizeof(source)))
    {
        pc_log("[cutscene] id %08X: no PS2 CSN data (set PC_PS2_ISO); using FMV fallback", id);
        return NULL;
    }
    if (size < 0x50 || *(unsigned int*)data != 0x4E535443u)
    {
        pc_log("[cutscene] id %08X: bad CSN data from %s", id, source);
        free(data);
        return NULL;
    }

    const xCutsceneInfo* info = (const xCutsceneInfo*)data;
    if (info->AssetID != id || info->NumData > 4096 || info->NumTime > 100000 ||
        info->HeaderSize < 0x50 || info->HeaderSize > size)
    {
        pc_log("[cutscene] id %08X: invalid CSN header in %s (aid %08X, data %u, time %u)",
               id, source, info->AssetID, info->NumData, info->NumTime);
        free(data);
        return NULL;
    }
    // Data, time-chunk, visibility and break tables all live before HeaderSize.
    uint64_t dataEnd = 0x50ull + (uint64_t)info->NumData * 16ull;
    uint64_t timeEnd = dataEnd + ((uint64_t)info->NumTime + 1ull) * 4ull;
    uint64_t visEnd = timeEnd + (uint64_t)info->VisSize * 4ull;
    uint64_t breakEnd = visEnd + (uint64_t)info->BreakCount * (uint64_t)sizeof(xCutsceneBreak);
    if (dataEnd > size || timeEnd > size || visEnd > size || breakEnd > size ||
        breakEnd > info->HeaderSize)
    {
        pc_log("[cutscene] id %08X: malformed CSN tables in %s", id, source);
        free(data);
        return NULL;
    }

    csn = (xCutscene*)calloc(1, sizeof(xCutscene));
    if (!csn)
    {
        free(data);
        return NULL;
    }
    csn->Info = (xCutsceneInfo*)data;
    csn->fileData = (unsigned char*)data;
    csn->fileSize = size;
    csn->Data = (xCutsceneData*)(csn->fileData + 0x50);
    csn->TimeChunkOffs = (unsigned int*)((unsigned char*)csn->Data + info->NumData * 16u);
    csn->Visibility = (unsigned int*)((unsigned char*)csn->TimeChunkOffs + (info->NumTime + 1u) * 4u);
    csn->BreakList = (xCutsceneBreak*)((unsigned char*)csn->Visibility + info->VisSize * 4u);
    csn->numModels = info->NumData;
    csn->models = (void**)calloc(info->NumData ? info->NumData : 1, sizeof(void*));
    csn->modelOwned = (unsigned char*)calloc(info->NumData ? info->NumData : 1, 1);
    if (!csn->models || !csn->modelOwned)
    {
        free(csn->models);
        free(csn->modelOwned);
        free(csn);
        free(data);
        return NULL;
    }
    csn->PlaybackSpeed = 1.0f;
    xSndStopAll();
    xSndUpdate(0.0f);
    pc_log("[cutscene] created %08X from %s (%u bytes, %u models, %u frames, %u blocks, %u breaks)",
           id, source, size, info->NumData, info->NumTime, info->NumTime, info->BreakCount);
    return csn;
}

signed int xCutscene_LoadStart(xCutscene* csn)
{
    if (!csn)
    {
        return 0;
    }
    csn->Opened = 1;
    return 1;
}

signed int xCutscene_LoadStep(xCutscene* csn)
{
    if (!csn)
    {
        return 0;
    }
    if (csn->Ready)
    {
        return 1;
    }
    if (!csn->Opened)
    {
        return 0;
    }
    xCutsceneInfo* info = csn->Info;
    unsigned int loaded = 0;
    unsigned int failed = 0;
    for (unsigned int i = 0; i < info->NumData; i++)
    {
        xCutsceneData* d = &csn->Data[i];
        if (csn->models[i])
        {
            continue;
        }
        void* asset = xSTFindAsset(d->AssetID, NULL);
        if (asset)
        {
            csn->models[i] = asset;
            loaded++;
            continue;
        }
        if (d->DataType == 4 || d->ChunkSize == 0)
        {
            continue;
        }
        if (d->FileOffset >= csn->fileSize || d->ChunkSize > csn->fileSize - d->FileOffset)
        {
            pc_log("[cutscene] model %u (asset %08X): bad chunk %X+%X", i, d->AssetID, d->FileOffset,
                   d->ChunkSize);
            failed++;
            continue;
        }
        RpAtomic* model = iModelFileNew(csn->fileData + d->FileOffset, d->ChunkSize);
        if (!model)
        {
            pc_log("[cutscene] model %u (asset %08X): load failed (%u bytes)", i, d->AssetID,
                   d->ChunkSize);
            failed++;
            continue;
        }
        csn->models[i] = model;
        csn->modelOwned[i] = 1;
        loaded++;
    }

    unsigned int maxBlock = 0;
    for (unsigned int i = 0; i < info->NumTime; i++)
    {
        unsigned int a = csn->TimeChunkOffs[i];
        unsigned int b = csn->TimeChunkOffs[i + 1];
        if (b > a && b <= csn->fileSize && b - a > maxBlock)
        {
            maxBlock = b - a;
        }
    }
    unsigned int blockCap = info->MaxBufEven > info->MaxBufOdd ? info->MaxBufEven : info->MaxBufOdd;
    if (maxBlock > blockCap)
    {
        blockCap = maxBlock;
    }
    if (blockCap < 0x100)
    {
        blockCap = 0x100;
    }
    blockCap += 64;
    csn->blockA = (xCutsceneTime*)malloc(blockCap);
    csn->blockB = (xCutsceneTime*)malloc(blockCap);
    csn->Play = csn->blockA;
    csn->Stream = csn->blockB;
    if (!csn->Play || !csn->Stream)
    {
        pc_log("[cutscene] out of memory for time block buffers (%u bytes)", blockCap);
        free(csn->blockA);
        free(csn->blockB);
        csn->blockA = NULL;
        csn->blockB = NULL;
        csn->Play = NULL;
        csn->Stream = NULL;
        return 0;
    }
    if (info->NumTime == 0 || !readTimeBlock(csn, 0, csn->Play, &csn->playSize))
    {
        pc_log("[cutscene] first time block is missing or invalid");
        return 0;
    }
    csn->PlayIndex = 0;
    csn->Time = 0.0f;
    csn->CamTime = 0.0f;
    csn->Ready = 1;
    pc_log("[cutscene] ready: %u models loaded (%u failed), block 0 %u bytes, first %.2f..%.2f, %u records",
           loaded, failed, csn->playSize, csn->Play->StartTime, csn->Play->EndTime, csn->Play->NumData);
    return 1;
}

signed int xCutscene_Update(xCutscene* csn, float dt)
{
    if (!csn || !csn->Ready || !csn->Play)
    {
        return 0;
    }
    csn->Time += csn->PlaybackSpeed * dt;
    csn->CamTime = snapCameraTime(csn, csn->Time);

    unsigned int result = 1;
    if (csn->Play->EndTime < csn->Time)
    {
        if (csn->PlayIndex + 1u >= csn->Info->NumTime)
        {
            csn->Time = csn->Play->EndTime;
            result = 0;
        }
        else if (csn->CamTime == csn->Time)
        {
            float endTime = csn->Play->EndTime;
            xCutsceneTime* tmp = csn->Play;
            csn->Play = csn->Stream;
            csn->Stream = tmp;
            csn->PlayIndex++;
            if (!readTimeBlock(csn, csn->PlayIndex, csn->Play, &csn->playSize))
            {
                csn->Time = endTime;
                result = 0;
            }
        }
    }
    return result;
}

signed int xCutscene_IsReady(xCutscene* csn)
{
    return csn ? (signed int)csn->Ready : 0;
}

float xCutscene_GetTime(xCutscene* csn)
{
    return csn ? csn->Time : 0.0f;
}

void xCutscene_SetCamera(xCutscene* csn)
{
    if (!csn || !csn->Ready || !csn->Play)
    {
        return;
    }
    const unsigned char* recBase = (const unsigned char*)csn->Play;
    for (unsigned int i = 0; i < csn->Play->NumData; i++)
    {
        const xCutsceneData* rec = (const xCutsceneData*)(recBase + 16);
        const unsigned char* payload = recBase + 32;
        if (rec->DataType == 3)
        {
            float fov = 0.0f;
            unsigned int countOrMagic = *(const unsigned int*)(payload + 0x10);
            const unsigned char* skb = NULL;
            bool haveSkb = false;
            if (countOrMagic == 0x31424B53u) // "SKB1"
            {
                skb = payload + 0x10;
                haveSkb = true;
            }
            else
            {
                unsigned int count = countOrMagic;
                const unsigned char* keys = payload + 0x14;
                if (count == 0)
                {
                    fov = 0.0f;
                }
                else if (count == 1)
                {
                    fov = *(const float*)(keys + 4);
                }
                else
                {
                    unsigned int k = 1;
                    while (k < count && *(const float*)(keys + k * 8) < csn->CamTime)
                    {
                        k++;
                    }
                    if (k == count)
                    {
                        fov = *(const float*)(keys + (count - 1) * 8 + 4);
                    }
                    else
                    {
                        float t0 = *(const float*)(keys + (k - 1) * 8);
                        float t1 = *(const float*)(keys + k * 8);
                        float f0 = *(const float*)(keys + (k - 1) * 8 + 4);
                        float f1 = *(const float*)(keys + k * 8 + 4);
                        float u = (t1 != t0) ? (csn->CamTime - t0) / (t1 - t0) : 0.0f;
                        fov = f0 * (1.0f - u) + f1 * u;
                    }
                }
                skb = payload + 0x14 + count * 8;
                haveSkb = count != 0;
            }

            if (!haveSkb)
            {
                recBase = (const unsigned char*)rec + ((rec->ChunkSize + 15u) & ~15u);
                continue;
            }
            _xVec3 tran[2];
            _xQuat quat[2];
            memset(tran, 0, sizeof(tran));
            memset(quat, 0, sizeof(quat));
            iAnimEval((void*)skb, csn->CamTime - csn->Play->StartTime, 0, tran, quat);
            quat[0].s = -quat[0].s;
            RwMatrixTag mat;
            iModelQuatToMat(&quat[0], &tran[0], &mat);
            xMat3x3LMulRotY((_xMat3x3*)&mat, (_xMat3x3*)&mat, kPi);
            mat.pos.x += *(const float*)(payload + 0x04);
            mat.pos.y += *(const float*)(payload + 0x08);
            mat.pos.z += *(const float*)(payload + 0x0C);

            if (globals.camera.lo_cam)
            {
                iCameraUpdatePos(globals.camera.lo_cam, (_xMat4x3*)&mat);
            }
            globals.camera.hi_cam.mat = *(_xMat4x3*)&mat;
            if (fov != 0.0f)
            {
                gCameraLastFov = 0.0f;
                if (globals.camera.lo_cam)
                {
                    iCameraSetFOV(globals.camera.lo_cam, fov);
                }
                globals.camera.hi_cam.fov = fov;
            }
        }
        recBase = (const unsigned char*)rec + ((rec->ChunkSize + 15u) & ~15u);
    }
}

void xCutscene_Render(xCutscene* csn)
{
    if (!csn || !csn->Ready || !csn->Play)
    {
        return;
    }
    float camTime = snapCameraTime(csn, csn->CamTime);
    const unsigned char* recBase = (const unsigned char*)csn->Play;
    unsigned int modelIndex = 0;
    for (unsigned int i = 0; i < csn->Play->NumData; i++)
    {
        const xCutsceneData* rec = (const xCutsceneData*)(recBase + 16);
        const unsigned char* payload = recBase + 32;
        if (rec->DataType == 1)
        {
            break;
        }
        if (rec->DataType == 2)
        {
            RpAtomic* model = modelForRecord(csn, rec);
            if (model)
            {
                unsigned int mask = visibilityMask(csn, modelIndex, camTime);
                RwMatrixTag animMat[130];
                memset(animMat, 0, sizeof(animMat));
                csCalcAnimMatrices(animMat, model, (xCutsceneAnimHdr*)payload,
                                   camTime - csn->Play->StartTime);
                unsigned int atomicIndex = 0;
                for (RpAtomic* a = model; a != NULL; a = iModelFile_RWMultiAtomic(a))
                {
                    if (mask & (1u << (atomicIndex & 31u)))
                    {
                        if (!iModelCull(a, animMat))
                        {
                            iModelRender(a, animMat);
                        }
                    }
                    atomicIndex++;
                }
            }
            modelIndex++;
        }
        recBase = (const unsigned char*)rec + ((rec->ChunkSize + 15u) & ~15u);
    }
}

signed int xCutscene_Destroy(xCutscene* csn)
{
    if (!csn)
    {
        return 1;
    }
    if (csn->models && csn->modelOwned)
    {
        for (unsigned int i = 0; i < csn->numModels; i++)
        {
            if (csn->modelOwned[i] && csn->models[i])
            {
                iModelUnload((RpAtomic*)csn->models[i]);
            }
        }
    }
    free(csn->models);
    free(csn->modelOwned);
    free(csn->blockA);
    free(csn->blockB);
    free(csn->fileData);
    free(csn);
    pc_log("[cutscene] destroyed");
    return 1;
}
