// PlayStation 2 realtime cutscene player on the PC port.
//
// The PS2 version of the game plays its story cutscenes from CSN assets: a
// camera/actor timeline with SKB skeletal animation and inline models. The
// GameCube release replaced them with Bink FMV movies. This file implements the
// xCutscene API from the PS2 build using the PS2 CSN data read out of the disc
// image (pc/src/ps2_iso.cpp), while zCutsceneMgr keeps its FMV path as the
// fallback when no PS2 ISO is available.
//
// Models, SKB animation, per-atomic visibility, camera tracks, FOV keys,
// DataType 4 morph targets and the inline PS2 SPU-ADPCM soundtrack are
// implemented.
#include "pc_platform.h"
#include "ps2_iso.h"

#include "rwtypes.h"
#include "xMath3.h"
#include "xstransvc.h"
#include "zGlobals.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

class RpAtomic;
class RwCamera;

// Game functions used here (defined in the game code and the PC RW layer).
void iAnimEval(void* RawData, float time, unsigned int flags, _xVec3* tran, _xQuat* quat);
unsigned int iModelNumBones(RpAtomic* model);
void iModelQuatToMat(_xQuat* quat, _xVec3* tran, RwMatrixTag* mat);
void iModelAnimMatrices(RpAtomic* model, _xQuat* quat, _xVec3* tran, RwMatrixTag* mat);
void iModelRender(RpAtomic* model, RwMatrixTag* mat);
RpAtomic* iModelFileNew(void* buffer, unsigned int size);
RpAtomic* iModelFile_RWMultiAtomic(RpAtomic* model);
void iModelUnload(RpAtomic* userdata);
unsigned int iModelVertCount(RpAtomic* model);
void iMorphRender(RpAtomic* model, RwMatrixTag* mat, signed short** v_array, signed short* weight,
                  unsigned int normals, float scale);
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
    unsigned int morphLogMask;
    unsigned char cameraSaved;
    _xMat4x3 savedCameraMat;
    _xQuat savedCameraRot;
    float savedCameraFov;
    float lastAudioTime;
    float audioStallTime;
};

namespace {

unsigned int s_cutTocCount;
const unsigned char* s_cutTocInfo;
bool s_debugBypassToc;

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

unsigned short readU16(const unsigned char* p)
{
    unsigned short v;
    memcpy(&v, p, sizeof(v));
    return v;
}

unsigned int readU32(const unsigned char* p)
{
    unsigned int v;
    memcpy(&v, p, sizeof(v));
    return v;
}

float readF32(const unsigned char* p)
{
    float v;
    memcpy(&v, p, sizeof(v));
    return v;
}

// One DataType 4 record: a keyed MPH1 morph target file. The key times are
// absolute cutscene times; the vertex targets are full positions scaled by the
// header scale (already divided by 16384 for iMorphRender's Q14 weights).
struct CutMorph
{
    bool valid;
    unsigned int numVerts;
    float scale;
    signed short* vArray[4];
    signed short weights[4];
};

void setupCutMorph(const unsigned char* payload, unsigned int size, float camTime, CutMorph* out)
{
    out->valid = false;
    memset(out, 0, sizeof(*out));
    if (!payload || size < 0x24)
    {
        return;
    }
    unsigned int numKeys = readU32(payload);
    if (numKeys == 0 || numKeys > 4096)
    {
        return;
    }
    unsigned int keyTable = 4u + numKeys * 8u;
    if (keyTable > size)
    {
        return;
    }
    unsigned int mphOff = (keyTable + 15u) & ~15u;
    if (mphOff + 0x20u > size)
    {
        return;
    }
    const unsigned char* mph = payload + mphOff;
    if (memcmp(mph, "MPH1", 4) != 0)
    {
        return;
    }
    unsigned int numTargets = readU16(mph + 4);
    unsigned int numVerts = readU16(mph + 6);
    unsigned int flags = readU32(mph + 8);
    float scale = readF32(mph + 0xc);
    if (numTargets == 0 || numTargets > 4096 || numKeys > numTargets || numVerts == 0)
    {
        return;
    }
    unsigned int packedShorts = (numVerts * 3u + 7u) & ~7u;
    unsigned int stride = packedShorts * ((flags & 1u) ? 2u : 1u) * 2u;
    unsigned long long need = (unsigned long long)mphOff + 0x20ull + (unsigned long long)numTargets * stride;
    if (stride == 0 || need > size)
    {
        return;
    }

    unsigned int prev;
    unsigned int curr;
    if (numKeys <= 2)
    {
        prev = 0;
        curr = numKeys > 1 ? 1 : 0;
    }
    else
    {
        unsigned int v0 = 1;
        unsigned int last = numKeys - 1;
        while (v0 < last && readF32(payload + 4u + v0 * 8u) < camTime)
        {
            v0++;
        }
        prev = v0 - 1;
        curr = v0;
    }
    float tPrev = readF32(payload + 4u + prev * 8u);
    float tCurr = readF32(payload + 4u + curr * 8u);
    int frac16 = 0;
    if (curr != prev && tCurr > tPrev)
    {
        float u = 16384.0f * (camTime - tPrev) / (tCurr - tPrev);
        if (u > 0.0f)
        {
            frac16 = u >= 16384.0f ? 16384 : (int)u;
        }
    }
    const unsigned char* targets = mph + 0x20;
    out->vArray[0] = (signed short*)(targets + (size_t)prev * stride);
    out->vArray[1] = (signed short*)(targets + (size_t)curr * stride);
    out->weights[0] = (signed short)(16384 - frac16);
    out->weights[1] = (signed short)frac16;
    out->numVerts = numVerts;
    out->scale = scale / 16384.0f;
    out->valid = true;
}

// Collect the DataType 5 payloads in time-block order into one continuous PS2
// SPU-ADPCM stream (the predictor history carries across chunks), decode it at
// 48 kHz and start playback.
bool startCutsceneAudio(xCutscene* csn)
{
    if (!csn || !csn->fileData || !csn->TimeChunkOffs)
    {
        return false;
    }
    std::vector<unsigned char> adpcm;
    unsigned int chunks = 0;
    for (unsigned int ti = 0; ti < csn->Info->NumTime; ti++)
    {
        unsigned int a = csn->TimeChunkOffs[ti];
        unsigned int b = csn->TimeChunkOffs[ti + 1];
        if (b <= a || b > csn->fileSize || b - a < 16)
        {
            continue;
        }
        const unsigned char* block = csn->fileData + a;
        const unsigned char* blockEnd = csn->fileData + b;
        xCutsceneTime tb;
        memcpy(&tb, block, sizeof(tb));
        if (tb.NumData > 4096)
        {
            continue;
        }
        const unsigned char* recPtr = block + 16;
        for (unsigned int r = 0; r < tb.NumData; r++)
        {
            if (recPtr + 16 > blockEnd)
            {
                break;
            }
            xCutsceneData rec;
            memcpy(&rec, recPtr, sizeof(rec));
            const unsigned char* payload = recPtr + 16;
            unsigned long long remaining = (unsigned long long)(blockEnd - recPtr) - 16ull;
            if (rec.DataType == 5 && rec.ChunkSize != 0 && rec.ChunkSize <= remaining)
            {
                unsigned int payloadOff = (unsigned int)(payload - csn->fileData);
                unsigned int dataOff = (payloadOff + 63u) & ~63u;
                if (dataOff >= payloadOff && dataOff - payloadOff < rec.ChunkSize)
                {
                    unsigned int len = rec.ChunkSize - (dataOff - payloadOff);
                    len &= ~15u;
                    if (len != 0 && dataOff + len <= csn->fileSize)
                    {
                        adpcm.insert(adpcm.end(), csn->fileData + dataOff, csn->fileData + dataOff + len);
                        chunks++;
                    }
                }
            }
            unsigned long long step =
                16ull + (((unsigned long long)rec.ChunkSize + 15ull) & ~15ull);
            if (step > (unsigned long long)(blockEnd - recPtr))
            {
                break;
            }
            recPtr += step;
        }
    }
    if (adpcm.size() < 32)
    {
        pc_log("[cutscene] no inline audio in %08X", csn->Info->AssetID);
        return false;
    }

    static const int kFilter[5][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } };
    std::vector<short> pcm;
    pcm.reserve((adpcm.size() / 16) * 28);
    int yn1 = 0;
    int yn2 = 0;
    for (size_t off = 0; off + 16 <= adpcm.size(); off += 16)
    {
        const unsigned char* blk = &adpcm[off];
        unsigned int shift = blk[0] & 0xFu;
        unsigned int filter = (blk[0] >> 4) & 7u;
        if (shift > 12)
        {
            shift = 9;
        }
        if (filter > 4)
        {
            filter = 4;
        }
        int c1 = kFilter[filter][0];
        int c2 = kFilter[filter][1];
        int factor = 1 << (12 - shift);
        for (int j = 2; j < 16; j++)
        {
            unsigned int byte = blk[j];
            for (int k = 0; k < 2; k++)
            {
                int nib = k == 0 ? (int)(byte & 0xFu) : (int)(byte >> 4);
                int val = (nib & 8) ? nib - 16 : nib;
                int sample = val * factor + ((c1 * yn1 + c2 * yn2 + 32) >> 6);
                if (sample < -32768)
                {
                    sample = -32768;
                }
                else if (sample > 32767)
                {
                    sample = 32767;
                }
                yn2 = yn1;
                yn1 = sample;
                pcm.push_back((short)sample);
            }
        }
        if (blk[1] & 1)
        {
            break;
        }
    }
    if (pcm.empty())
    {
        return false;
    }
    pc_log("[cutscene] audio: %u chunks, %u ADPCM bytes, %u samples (%.2f s)", chunks,
           (unsigned int)adpcm.size(), (unsigned int)pcm.size(), pcm.size() / 48000.0);
    pc_audio_cutscene_play(pcm.data(), (unsigned int)pcm.size());
    return true;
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
    pc_audio_cutscene_stop();
    xCutscene* csn = NULL;
    const unsigned char* tocEntry = NULL;
    if (!s_debugBypassToc && !s_cutTocInfo)
    {
        return NULL;
    }
    if (!s_debugBypassToc)
    {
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
    }

    void* data = NULL;
    unsigned int size = 0;
    char source[160];
    if (!pc_ps2_load_csn(id, &data, &size, source, sizeof(source)))
    {
        pc_log("[cutscene] id %08X: no PS2 CSN data (extract the PS2 ISO in the launcher or set PC_PS2_ISO); "
               "using FMV fallback", id);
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
    xSndStopAll();
    xSndUpdate(0.0f);
    pc_audio_cutscene_stop();
    pc_log("[cutscene] created %08X from %s (%u bytes, %u models, %u frames, %u blocks, %u breaks)",
           id, source, size, info->NumData, info->NumTime, info->NumTime, info->BreakCount);
    return csn;
}

// Test hook (PC_CUTSCENE): create a CSN from the ISO without the scene CTOC,
// so any cutscene can be played in-game for testing.
xCutscene* xCutscene_DebugCreate(unsigned int id)
{
    s_debugBypassToc = true;
    xCutscene* csn = xCutscene_Create(id);
    s_debugBypassToc = false;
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
    csn->lastAudioTime = 0.0f;
    csn->audioStallTime = 0.0f;
    csn->savedCameraMat = globals.camera.hi_cam.mat;
    csn->savedCameraRot = globals.camera.hi_cam.rot;
    csn->savedCameraFov = globals.camera.hi_cam.fov;
    csn->cameraSaved = 1;
    csn->Ready = 1;
    pc_log("[cutscene] ready: %u models loaded (%u failed), block 0 %u bytes, first %.2f..%.2f, %u records",
           loaded, failed, csn->playSize, csn->Play->StartTime, csn->Play->EndTime, csn->Play->NumData);
    startCutsceneAudio(csn);
    return 1;
}

signed int xCutscene_Update(xCutscene* csn, float dt)
{
    if (!csn || !csn->Ready || !csn->Play)
    {
        return 0;
    }
    // Follow the audio clock so the picture stays with the sound. If the
    // cutscene has no audio, its audio ended slightly early, or the audio clock
    // stops advancing, fall back to the frame time so it cannot freeze.
    double audioTime = pc_audio_cutscene_time();
    if (audioTime >= 0.0)
    {
        float at = (float)audioTime;
        if (at > csn->lastAudioTime + 1e-5f)
        {
            csn->lastAudioTime = at;
            csn->audioStallTime = 0.0f;
            csn->Time = at;
        }
        else
        {
            csn->audioStallTime += dt;
            if (csn->audioStallTime < 0.25f)
            {
                csn->Time = at;
            }
            else
            {
                csn->Time += dt;
            }
        }
    }
    else
    {
        csn->lastAudioTime = 0.0f;
        csn->audioStallTime = 0.0f;
        csn->Time += dt;
    }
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
    const unsigned char* block = (const unsigned char*)csn->Play;
    const unsigned char* blockEnd = block + csn->playSize;
    const unsigned int maxMorphs = 64;
    CutMorph morphs[maxMorphs];
    memset(morphs, 0, sizeof(morphs));

    // DataType 4 records follow the models in a time block, so collect each
    // model's current morph targets before drawing the models below.
    const unsigned char* recBase = block;
    for (unsigned int i = 0; i < csn->Play->NumData; i++)
    {
        if (recBase + 32 > blockEnd)
        {
            break;
        }
        const xCutsceneData* rec = (const xCutsceneData*)(recBase + 16);
        if (rec->DataType == 1)
        {
            break;
        }
        const unsigned char* payload = recBase + 32;
        if (rec->DataType == 4 && rec->AssetID < maxMorphs &&
            rec->ChunkSize <= (unsigned int)(blockEnd - payload))
        {
            setupCutMorph(payload, rec->ChunkSize, camTime, &morphs[rec->AssetID]);
        }
        unsigned long long step = ((unsigned long long)rec->ChunkSize + 15ull) & ~15ull;
        if (step > (unsigned long long)(blockEnd - (const unsigned char*)rec))
        {
            break;
        }
        recBase = (const unsigned char*)rec + step;
    }

    recBase = block;
    unsigned int modelIndex = 0;
    for (unsigned int i = 0; i < csn->Play->NumData; i++)
    {
        if (recBase + 32 > blockEnd)
        {
            break;
        }
        const xCutsceneData* rec = (const xCutsceneData*)(recBase + 16);
        const unsigned char* payload = recBase + 32;
        if (rec->DataType == 1)
        {
            break;
        }
        if (rec->DataType == 2 && rec->ChunkSize >= 0x14 &&
            rec->ChunkSize <= (unsigned int)(blockEnd - payload))
        {
            RpAtomic* model = modelForRecord(csn, rec);
            if (model)
            {
                unsigned int mask = visibilityMask(csn, modelIndex, camTime);
                RwMatrixTag animMat[130];
                memset(animMat, 0, sizeof(animMat));
                csCalcAnimMatrices(animMat, model, (xCutsceneAnimHdr*)payload,
                                   camTime - csn->Play->StartTime);
                CutMorph* morph = modelIndex < maxMorphs ? &morphs[modelIndex] : NULL;
                unsigned int atomicIndex = 0;
                for (RpAtomic* a = model; a != NULL; a = iModelFile_RWMultiAtomic(a))
                {
                    if (mask & (1u << (atomicIndex & 31u)))
                    {
                        // Do not cull atomics here: iModelCull tests the bind-pose
                        // bounding sphere, and an animated limb or head can move
                        // outside it (for example while a character bends over).
                        if (morph && morph->valid && iModelVertCount(a) == morph->numVerts)
                        {
                            if (modelIndex < 32 && !(csn->morphLogMask & (1u << modelIndex)))
                            {
                                csn->morphLogMask |= 1u << modelIndex;
                                pc_log("[cutscene] morph: model %u atomic %u (%u verts, w %d/%d)",
                                       modelIndex, atomicIndex, morph->numVerts,
                                       (int)morph->weights[0], (int)morph->weights[1]);
                            }
                            iMorphRender(a, animMat, morph->vArray, morph->weights, 0,
                                         morph->scale);
                        }
                        else
                        {
                            iModelRender(a, animMat);
                        }
                    }
                    atomicIndex++;
                }
            }
        }
        if (rec->DataType == 2)
        {
            modelIndex++;
        }
        unsigned long long step = ((unsigned long long)rec->ChunkSize + 15ull) & ~15ull;
        if (step > (unsigned long long)(blockEnd - (const unsigned char*)rec))
        {
            break;
        }
        recBase = (const unsigned char*)rec + step;
    }
}

void xCutscene_RestoreCamera(xCutscene* csn)
{
    if (!csn || !csn->cameraSaved)
    {
        return;
    }
    csn->cameraSaved = 0;
    // Put the gameplay camera back the way the cutscene found it. The
    // cutscene camera track overwrites the field of view every frame, so
    // without this the next gameplay scene stays zoomed in.
    globals.camera.hi_cam.mat = csn->savedCameraMat;
    globals.camera.hi_cam.rot = csn->savedCameraRot;
    globals.camera.hi_cam.fov = csn->savedCameraFov;
    gCameraLastFov = 0.0f;
    if (globals.camera.lo_cam)
    {
        iCameraUpdatePos(globals.camera.lo_cam, &globals.camera.hi_cam.mat);
        iCameraSetFOV(globals.camera.lo_cam, globals.camera.hi_cam.fov);
    }
    pc_log("[cutscene] camera restored (fov %.2f)", csn->savedCameraFov);
}

signed int xCutscene_Destroy(xCutscene* csn)
{
    if (!csn)
    {
        return 1;
    }
    pc_audio_cutscene_stop();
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
