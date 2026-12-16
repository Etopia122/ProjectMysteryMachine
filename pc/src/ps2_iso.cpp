// Minimal ISO9660 + PS2 HIP directory reader for runtime PS2 cutscene data.
//
// The PC port normally runs from extracted GameCube files, which have FMV
// movies instead of the realtime cutscene data. When a PS2 ISO is available
// (PC_PS2_ISO, data/ps2.iso, or Documents/Isos/ps2.iso) this finds the CSN
// asset in the disc's HIP archives and returns it for pc/src/xcutscene.cpp.
#include "pc_platform.h"
#include "ps2_iso.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct IsoFile
{
    std::string path;
    uint64_t offset;
    uint32_t size;
};

struct HipFile
{
    std::string name;
    uint64_t offset;
    uint32_t size;
};

struct CsnsLocation
{
    std::string hip;
    uint64_t hipOffset;
    uint32_t assetOffset;
    uint32_t assetSize;
};

struct IsoState
{
    bool tried = false;
    bool ok = false;
    std::string path;
    FILE* fp = NULL;
    std::vector<HipFile> hips;
    std::unordered_map<unsigned int, CsnsLocation> csns;
};

IsoState g_iso;

uint32_t rd32le(const unsigned char* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint32_t rd32be(const unsigned char* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

bool seek_at(FILE* fp, uint64_t off)
{
#ifdef _WIN32
    return _fseeki64(fp, (__int64)off, SEEK_SET) == 0;
#else
    return fseeko(fp, (off_t)off, SEEK_SET) == 0;
#endif
}

bool read_at(FILE* fp, uint64_t off, void* dst, size_t n)
{
    return seek_at(fp, off) && fread(dst, 1, n, fp) == n;
}

std::string find_iso()
{
    std::vector<std::string> candidates;
    const char* env = getenv("PC_PS2_ISO");
    if (env && *env)
    {
        candidates.push_back(env);
    }
    const char* data = pc_data_dir();
    if (data && *data)
    {
        candidates.push_back(std::string(data) + "/ps2.iso");
    }
    const char* home = getenv("USERPROFILE");
    if (!home)
    {
        home = getenv("HOME");
    }
    if (home && *home)
    {
        candidates.push_back(std::string(home) + "/Documents/Isos/ps2.iso");
        candidates.push_back(std::string(home) + "/Documents/Isos/PS2.iso");
    }
    for (size_t i = 0; i < candidates.size(); i++)
    {
        FILE* fp = fopen(candidates[i].c_str(), "rb");
        if (fp)
        {
            fclose(fp);
            return candidates[i];
        }
    }
    return std::string();
}

void scan_directory(FILE* fp, uint32_t lba, uint32_t size, const std::string& prefix,
                    std::vector<IsoFile>& files, int depth)
{
    if (depth > 8 || size == 0 || size > 8 * 1024 * 1024)
    {
        return;
    }
    std::vector<unsigned char> data(size);
    if (!read_at(fp, (uint64_t)lba * 2048u, data.data(), data.size()))
    {
        return;
    }
    size_t o = 0;
    while (o < data.size())
    {
        unsigned char len = data[o];
        if (len == 0)
        {
            size_t next = (o / 2048u + 1u) * 2048u;
            if (next <= o)
            {
                break;
            }
            o = next;
            continue;
        }
        if (len < 34 || o + len > data.size())
        {
            break;
        }
        const unsigned char* rec = &data[o];
        uint32_t extent = rd32le(rec + 2);
        uint32_t extentSize = rd32le(rec + 10);
        unsigned char flags = rec[25];
        unsigned char nameLen = rec[32];
        if (33u + nameLen > len)
        {
            break;
        }
        if (nameLen == 1 && (rec[33] == 0 || rec[33] == 1))
        {
            o += len;
            continue;
        }
        std::string name((const char*)rec + 33, nameLen);
        size_t semi = name.find(';');
        if (semi != std::string::npos)
        {
            name.resize(semi);
        }
        std::string full = prefix + name;
        if (flags & 2)
        {
            scan_directory(fp, extent, extentSize, full + "/", files, depth + 1);
        }
        else
        {
            IsoFile f;
            f.path = full;
            f.offset = (uint64_t)extent * 2048u;
            f.size = extentSize;
            files.push_back(f);
        }
        o += len;
    }
}

bool ends_with_hip(const std::string& s)
{
    if (s.size() < 4)
    {
        return false;
    }
    std::string tail = s.substr(s.size() - 4);
    for (size_t i = 0; i < tail.size(); i++)
    {
        char c = tail[i];
        if (c >= 'A' && c <= 'Z')
        {
            tail[i] = (char)(c - 'A' + 'a');
        }
    }
    return tail == ".hip";
}

void scan_hip_directory(const HipFile& hip)
{
    // Every PS2 HIP keeps its complete AHDR list near the start, inside the
    // DICT chunk; 512 KB covers all of them with plenty of room to spare.
    const uint32_t headCap = 512 * 1024;
    uint32_t headSize = hip.size < headCap ? hip.size : headCap;
    if (headSize < 0x60)
    {
        return;
    }
    std::vector<unsigned char> head(headSize);
    if (!read_at(g_iso.fp, hip.offset, head.data(), head.size()))
    {
        return;
    }
    for (size_t i = 0; i + 36 <= head.size();)
    {
        size_t j = head.size();
        for (size_t k = i; k + 4 <= head.size(); k++)
        {
            if (head[k] == 'A' && head[k + 1] == 'H' && head[k + 2] == 'D' && head[k + 3] == 'R')
            {
                j = k;
                break;
            }
        }
        if (j == head.size())
        {
            break;
        }
        uint32_t chunkSize = rd32be(&head[j + 4]);
        uint32_t aid = rd32be(&head[j + 8]);
        const unsigned char* typ = &head[j + 12];
        uint32_t off = rd32be(&head[j + 16]);
        uint32_t sz = rd32be(&head[j + 20]);
        bool isCsn = typ[0] == 'C' && typ[1] == 'S' && typ[2] == 'N' && (typ[3] == ' ' || typ[3] == 0);
        if (isCsn && chunkSize >= 24 && sz >= 0x50 && off < hip.size && sz <= hip.size - off &&
            g_iso.csns.find(aid) == g_iso.csns.end())
        {
            CsnsLocation loc;
            loc.hip = hip.name;
            loc.hipOffset = hip.offset;
            loc.assetOffset = off;
            loc.assetSize = sz;
            g_iso.csns[aid] = loc;
        }
        i = j + 4;
    }
}

bool init_iso()
{
    if (g_iso.tried)
    {
        return g_iso.ok;
    }
    g_iso.tried = true;
    g_iso.path = find_iso();
    if (g_iso.path.empty())
    {
        return false;
    }
    g_iso.fp = fopen(g_iso.path.c_str(), "rb");
    if (!g_iso.fp)
    {
        return false;
    }
    unsigned char pvd[2048];
    if (!read_at(g_iso.fp, 16u * 2048u, pvd, sizeof(pvd)) ||
        memcmp(pvd + 1, "CD001", 5) != 0)
    {
        pc_log("[ps2iso] '%s' is not an ISO9660 image", g_iso.path.c_str());
        fclose(g_iso.fp);
        g_iso.fp = NULL;
        return false;
    }
    uint32_t rootLba = rd32le(pvd + 156 + 2);
    uint32_t rootSize = rd32le(pvd + 156 + 10);
    std::vector<IsoFile> files;
    scan_directory(g_iso.fp, rootLba, rootSize, std::string(), files, 0);
    for (size_t i = 0; i < files.size(); i++)
    {
        if (!ends_with_hip(files[i].path))
        {
            continue;
        }
        HipFile h;
        h.name = files[i].path;
        h.offset = files[i].offset;
        h.size = files[i].size;
        g_iso.hips.push_back(h);
        scan_hip_directory(h);
    }
    if (g_iso.hips.empty())
    {
        pc_log("[ps2iso] '%s' has no usable HIP archives", g_iso.path.c_str());
        fclose(g_iso.fp);
        g_iso.fp = NULL;
        g_iso.csns.clear();
        return false;
    }
    pc_log("[ps2iso] opened '%s': %u files, %u HIPs, %u CSN assets", g_iso.path.c_str(),
           (unsigned int)files.size(), (unsigned int)g_iso.hips.size(),
           (unsigned int)g_iso.csns.size());
    g_iso.ok = true;
    return true;
}

} // namespace

extern "C" int pc_ps2_load_csn(unsigned int assetID, void** data, unsigned int* sizeOut, char* sourceOut,
                               unsigned int sourceOutSize)
{
    if (data)
    {
        *data = NULL;
    }
    if (sizeOut)
    {
        *sizeOut = 0;
    }
    if (sourceOut && sourceOutSize)
    {
        sourceOut[0] = 0;
    }
    if (!init_iso())
    {
        return 0;
    }
    std::unordered_map<unsigned int, CsnsLocation>::const_iterator it = g_iso.csns.find(assetID);
    if (it == g_iso.csns.end())
    {
        return 0;
    }
    const CsnsLocation& loc = it->second;
    unsigned char* buf = (unsigned char*)malloc(loc.assetSize);
    if (!buf)
    {
        return 0;
    }
    if (!read_at(g_iso.fp, loc.hipOffset + loc.assetOffset, buf, loc.assetSize) ||
        rd32le(buf) != 0x4E535443u) // "CTSN"
    {
        free(buf);
        return 0;
    }
    if (sourceOut && sourceOutSize)
    {
        snprintf(sourceOut, sourceOutSize, "%s+%X", loc.hip.c_str(), loc.assetOffset);
    }
    *data = buf;
    *sizeOut = loc.assetSize;
    return 1;
}

extern "C" int pc_ps2_find_csn_by_sound(const char* soundName, unsigned int* assetIDOut)
{
    if (!soundName || !*soundName || !init_iso())
    {
        return 0;
    }
    for (std::unordered_map<unsigned int, CsnsLocation>::const_iterator it = g_iso.csns.begin();
         it != g_iso.csns.end(); ++it)
    {
        unsigned char hdr[0x50];
        if (!read_at(g_iso.fp, it->second.hipOffset + it->second.assetOffset, hdr, sizeof(hdr)) ||
            memcmp(hdr, "CTSN", 4) != 0)
        {
            continue;
        }
        const char* left = (const char*)(hdr + 0x30);
        if (strncmp(left, soundName, 16) == 0)
        {
            if (assetIDOut)
            {
                *assetIDOut = it->first;
            }
            return 1;
        }
    }
    return 0;
}
