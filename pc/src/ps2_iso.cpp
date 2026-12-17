// Minimal ISO9660 + PS2 HIP directory reader for runtime PS2 cutscene data.
//
// The launcher extracts the cutscenes from a PS2 ISO into <data>/ps2/<ID>.csn;
// those files are used first. Without them, a PS2 ISO still works
// (PC_PS2_ISO, the launcher's game.ps2_iso setting, data/ps2.iso, or
// Documents/Isos/ps2.iso): this finds the CSN asset in the disc's HIP archives
// and returns it for pc/src/xcutscene.cpp.
#include "pc_platform.h"
#include "ps2_iso.h"

#include <ctype.h>
#include <dirent.h>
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

// A path from scooby.ini: relative ones are beside the program, like game.data.
std::string setting_path(const char* p)
{
    if (p[0] != '/' && p[0] != '\\' && !(p[1] && p[1] == ':'))
    {
        return std::string(pc_base_path()) + p;
    }
    return p;
}

std::string find_iso()
{
    std::vector<std::string> candidates;
    const char* env = getenv("PC_PS2_ISO");
    if (env && *env)
    {
        candidates.push_back(env);
    }
    const char* set = pc_setting_str("game.ps2_iso", NULL);
    if (set && *set)
    {
        candidates.push_back(setting_path(set));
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

// Extracted by the launcher: <data>/ps2/<ASSETID>.csn, the CSN asset bytes.
std::string extracted_csn_path(unsigned int assetID)
{
    char name[32];
    snprintf(name, sizeof(name), "ps2/%08X.csn", assetID);
    return std::string(pc_data_dir()) + "/" + name;
}

bool load_extracted_csn(unsigned int assetID, void** data, unsigned int* sizeOut, char* sourceOut,
                        unsigned int sourceOutSize)
{
    std::string path = extracted_csn_path(assetID);
    FILE* fp = fopen(path.c_str(), "rb");
    if (!fp)
    {
        return false;
    }
    long size = -1;
    if (fseek(fp, 0, SEEK_END) == 0)
    {
        size = ftell(fp);
    }
    if (size < 0x50 || fseek(fp, 0, SEEK_SET) != 0)
    {
        fclose(fp);
        return false;
    }
    unsigned char* buf = (unsigned char*)malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, fp) != (size_t)size)
    {
        free(buf);
        fclose(fp);
        return false;
    }
    fclose(fp);
    if (rd32le(buf) != 0x4E535443u || rd32le(buf + 4) != assetID)
    {
        pc_log("[ps2iso] '%s' is not cutscene %08X", path.c_str(), assetID);
        free(buf);
        return false;
    }
    if (sourceOut && sourceOutSize)
    {
        snprintf(sourceOut, sourceOutSize, "ps2/%08X.csn", assetID);
    }
    *data = buf;
    *sizeOut = (unsigned int)size;
    return true;
}

// The CSN header names its sound on the left (and sometimes right) tracks.
bool sound_matches(const unsigned char* hdr, const char* soundName)
{
    return strncmp((const char*)hdr + 0x30, soundName, 16) == 0 ||
           strncmp((const char*)hdr + 0x40, soundName, 16) == 0;
}

// Finds a cutscene by its sound name among the launcher's extracted files.
bool find_extracted_csn_by_sound(const char* soundName, unsigned int* assetIDOut)
{
    std::string dir = std::string(pc_data_dir()) + "/ps2";
    DIR* d = opendir(dir.c_str());
    if (!d)
    {
        return false;
    }
    bool found = false;
    struct dirent* e;
    while (!found && (e = readdir(d)) != NULL)
    {
        const char* name = e->d_name;
        if (strlen(name) != 12 || name[8] != '.' || (name[9] != 'c' && name[9] != 'C') ||
            (name[10] != 's' && name[10] != 'S') || (name[11] != 'n' && name[11] != 'N'))
        {
            continue;
        }
        bool hex = true;
        for (int i = 0; i < 8 && hex; i++)
        {
            hex = isxdigit((unsigned char)name[i]) != 0;
        }
        if (!hex)
        {
            continue;
        }
        unsigned int aid = (unsigned int)strtoul(std::string(name, name + 8).c_str(), NULL, 16);
        std::string path = dir + "/" + name;
        unsigned char hdr[0x50];
        FILE* fp = fopen(path.c_str(), "rb");
        if (fp && fread(hdr, 1, sizeof(hdr), fp) == sizeof(hdr) && rd32le(hdr) == 0x4E535443u &&
            rd32le(hdr + 4) == aid && sound_matches(hdr, soundName))
        {
            if (assetIDOut)
            {
                *assetIDOut = aid;
            }
            found = true;
        }
        if (fp)
        {
            fclose(fp);
        }
    }
    closedir(d);
    return found;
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
    if (load_extracted_csn(assetID, data, sizeOut, sourceOut, sourceOutSize))
    {
        return 1;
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
    if (!soundName || !*soundName)
    {
        return 0;
    }
    unsigned int extracted = 0;
    if (find_extracted_csn_by_sound(soundName, &extracted))
    {
        if (assetIDOut)
        {
            *assetIDOut = extracted;
        }
        return 1;
    }
    if (!init_iso())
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
        if (sound_matches(hdr, soundName))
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
