// Minimal XDVDFS + Xbox HIP reader for the Xbox-only surface data in H001.
//
// The GameCube H001 HIP has an empty MAPR asset; the Xbox release keeps the
// material-to-surface entries, including the Creeper window's animated surface.
// The launcher extracts the H001 BSP and MAPR assets from an Xbox ISO into
// <data>/xbox/h001.bsp and h001.mapr; those files are used first. Without
// them, an Xbox ISO still works (PC_XBOX_ISO, the launcher's game.xbox_iso
// setting, data/xbox.iso, or Documents/Isos/xbox.iso). The Xbox BSP material
// names align to the GameCube world materials by name, because the two worlds
// number their materials differently.
#include "pc_platform.h"
#include "xbox_iso.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace {

struct MapEntry
{
    uint32_t surfaceID;
    uint32_t materialIndex;
};

struct XboxState
{
    bool tried = false;
    bool ok = false;
    std::string path;
    std::vector<std::string> materialNames;
    std::vector<MapEntry> mapEntries;
};

XboxState g_xbox;

uint32_t rd32le(const unsigned char* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t rd16le(const unsigned char* p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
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

std::string lower(const std::string& s)
{
    std::string out = s;
    for (size_t i = 0; i < out.size(); i++)
    {
        if (out[i] >= 'A' && out[i] <= 'Z')
        {
            out[i] = (char)(out[i] - 'A' + 'a');
        }
    }
    return out;
}

bool ends_with(const std::string& s, const char* tail)
{
    size_t n = strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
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

std::string find_xbox_iso()
{
    std::vector<std::string> candidates;
    const char* env = getenv("PC_XBOX_ISO");
    if (env && *env)
    {
        candidates.push_back(env);
    }
    const char* set = pc_setting_str("game.xbox_iso", NULL);
    if (set && *set)
    {
        candidates.push_back(setting_path(set));
    }
    const char* data = pc_data_dir();
    if (data && *data)
    {
        candidates.push_back(std::string(data) + "/xbox.iso");
    }
    const char* home = getenv("USERPROFILE");
    if (!home)
    {
        home = getenv("HOME");
    }
    if (home && *home)
    {
        candidates.push_back(std::string(home) + "/Documents/Isos/xbox.iso");
        candidates.push_back(std::string(home) + "/Documents/Isos/Xbox.iso");
        candidates.push_back(std::string(home) + "/Documents/Isos/XBOX.ISO");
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

// Finds the XDVDFS volume descriptor and returns its partition base offset.
bool find_volume(FILE* fp, uint64_t* baseOut, uint32_t* rootSector, uint32_t* rootSize)
{
    static const uint64_t bases[] = { 0x18300000ull, 0ull };
    for (size_t i = 0; i < sizeof(bases) / sizeof(bases[0]); i++)
    {
        unsigned char vol[32];
        if (!read_at(fp, bases[i] + 0x10000ull, vol, sizeof(vol)))
        {
            continue;
        }
        if (memcmp(vol, "MICROSOFT*XBOX*MEDIA", 20) != 0)
        {
            continue;
        }
        *baseOut = bases[i];
        *rootSector = rd32le(vol + 20);
        *rootSize = rd32le(vol + 24);
        return true;
    }
    return false;
}

// Walks an XDVDFS directory tree for a file whose lower-case path ends in
// "h0/h001.hip". Returns its absolute ISO offset and size.
bool find_file_in_dir(FILE* fp, uint64_t base, uint32_t sector, uint32_t size, const std::string& prefix,
                      uint64_t* fileOff, uint32_t* fileSize, int depth)
{
    if (depth > 8 || size == 0 || size > 16u * 1024u * 1024u)
    {
        return false;
    }
    std::vector<unsigned char> data(size);
    if (!read_at(fp, base + (uint64_t)sector * 2048ull, data.data(), size))
    {
        return false;
    }
    std::vector<unsigned char> seen(size / 4u + 1u, 0);
    std::vector<uint32_t> stack;
    stack.push_back(0);
    while (!stack.empty())
    {
        uint32_t o = stack.back();
        stack.pop_back();
        if ((o & 3u) != 0 || o + 14u > size || (o / 4u) >= seen.size() || seen[o / 4u])
        {
            continue;
        }
        seen[o / 4u] = 1;
        uint32_t left = rd16le(&data[o]);
        uint32_t right = rd16le(&data[o + 2]);
        uint32_t dsec = rd32le(&data[o + 4]);
        uint32_t dsz = rd32le(&data[o + 8]);
        unsigned char attr = data[o + 12];
        unsigned int nlen = data[o + 13];
        if (o + 14u + nlen > size || nlen == 0)
        {
            continue;
        }
        std::string name((const char*)&data[o + 14], nlen);
        if (left != 0xFFFFu && left != 0)
        {
            stack.push_back(left * 4u);
        }
        if (right != 0xFFFFu && right != 0)
        {
            stack.push_back(right * 4u);
        }
        if (attr & 0x10u)
        {
            if (find_file_in_dir(fp, base, dsec, dsz, prefix + name + "/", fileOff, fileSize, depth + 1))
            {
                return true;
            }
            continue;
        }
        std::string path = lower(prefix + name);
        if (ends_with(path, "h0/h001.hip"))
        {
            *fileOff = base + (uint64_t)dsec * 2048ull;
            *fileSize = dsz;
            return true;
        }
    }
    return false;
}

struct HipAsset
{
    uint32_t id;
    char type[5];
    uint32_t offset;
    uint32_t size;
};

bool is_type(const HipAsset& a, const char* t)
{
    return memcmp(a.type, t, 4) == 0;
}

bool find_hip_asset(const std::vector<HipAsset>& assets, const char* type, uint32_t id, HipAsset* out)
{
    for (size_t i = 0; i < assets.size(); i++)
    {
        if (is_type(assets[i], type) && assets[i].id == id)
        {
            *out = assets[i];
            return true;
        }
    }
    return false;
}

bool load_hip_assets(FILE* fp, uint64_t hipOff, uint32_t hipSize, std::vector<HipAsset>& assets)
{
    uint32_t headSize = hipSize < 2u * 1024u * 1024u ? hipSize : 2u * 1024u * 1024u;
    std::vector<unsigned char> head(headSize);
    if (!read_at(fp, hipOff, head.data(), headSize))
    {
        return false;
    }
    for (size_t i = 0; i + 36 <= head.size();)
    {
        size_t j = i;
        while (j + 36 <= head.size() && memcmp(&head[j], "AHDR", 4) != 0)
        {
            j++;
        }
        if (j + 36 > head.size())
        {
            break;
        }
        uint32_t aid = rd32be(&head[j + 8]);
        char type[5] = { 0, 0, 0, 0, 0 };
        memcpy(type, &head[j + 12], 4);
        uint32_t off = rd32be(&head[j + 16]);
        uint32_t sz = rd32be(&head[j + 20]);
        bool printable = true;
        for (int k = 0; k < 4; k++)
        {
            if (type[k] < 32 || type[k] > 126)
            {
                printable = false;
            }
        }
        if (printable && off < hipSize && sz <= hipSize - off)
        {
            HipAsset a;
            a.id = aid;
            memcpy(a.type, type, 5);
            a.offset = off;
            a.size = sz;
            assets.push_back(a);
        }
        i = j + 4;
    }
    return !assets.empty();
}

bool find_texture_name(const unsigned char* d, size_t start, size_t end, std::string& out)
{
    size_t o = start;
    while (o + 12 <= end)
    {
        uint32_t t = rd32le(d + o);
        uint32_t s = rd32le(d + o + 4);
        if (o + 12 + s > end)
        {
            return false;
        }
        if (t == 6) // RwTexture chunk
        {
            size_t q = o + 12;
            size_t qe = q + s;
            while (q + 12 <= qe)
            {
                uint32_t tt = rd32le(d + q);
                uint32_t ss = rd32le(d + q + 4);
                if (q + 12 + ss > qe)
                {
                    break;
                }
                if (tt == 2) // RwString chunk: texture name
                {
                    size_t n = ss < 31 ? ss : 31;
                    char name[32];
                    memcpy(name, d + q + 12, n);
                    name[n] = 0;
                    out = name;
                    return true;
                }
                q += 12 + ss;
            }
        }
        o += 12 + s;
    }
    return false;
}

bool parse_bsp_materials(const unsigned char* d, size_t size, std::vector<std::string>& names)
{
    if (size < 32 || rd32le(d) != 0x0Bu) // rwID_WORLD
    {
        return false;
    }
    uint64_t worldEnd64 = 12ull + rd32le(d + 4);
    if (worldEnd64 > size)
    {
        return false;
    }
    size_t worldEnd = (size_t)worldEnd64;
    size_t o = 12;
    while (o + 12 <= worldEnd)
    {
        uint32_t t = rd32le(d + o);
        uint32_t s = rd32le(d + o + 4);
        if (t == 8) // rwID_MATLIST
        {
            break;
        }
        if (o + 12 + s > worldEnd)
        {
            return false;
        }
        o += 12 + s;
    }
    if (o + 12 > worldEnd || rd32le(d + o) != 8)
    {
        return false;
    }
    size_t matListEnd = o + 12 + rd32le(d + o + 4);
    if (matListEnd > worldEnd)
    {
        return false;
    }
    size_t q = o + 12;
    if (q + 12 > matListEnd || rd32le(d + q) != 1) // STRUCT chunk
    {
        return false;
    }
    uint32_t structSize = rd32le(d + q + 4);
    if (q + 12 + structSize > matListEnd || structSize < 4)
    {
        return false;
    }
    uint32_t count = rd32le(d + q + 12);
    if (count == 0 || count > 512)
    {
        return false;
    }
    q += 12 + structSize;
    while (q + 12 <= matListEnd)
    {
        uint32_t t = rd32le(d + q);
        uint32_t s = rd32le(d + q + 4);
        if (q + 12 + s > matListEnd)
        {
            return false;
        }
        if (t == 7) // RpMaterial chunk
        {
            std::string name;
            find_texture_name(d, q + 12, q + 12 + s, name);
            names.push_back(name);
        }
        q += 12 + s;
    }
    return names.size() == count;
}

bool read_whole_file(FILE* fp, std::vector<unsigned char>& out)
{
    if (fseek(fp, 0, SEEK_END) != 0)
    {
        return false;
    }
    long size = ftell(fp);
    if (size <= 0)
    {
        return false;
    }
    out.resize((size_t)size);
    return read_at(fp, 0, out.data(), out.size());
}

// Reads the BSP material list and MAPR entries the launcher extracted from
// the Xbox ISO into <data>/xbox/.
bool load_extracted_h001()
{
    std::string dir = std::string(pc_data_dir()) + "/xbox/";
    std::string bspPath = dir + "h001.bsp";
    std::string maprPath = dir + "h001.mapr";
    FILE* fb = fopen(bspPath.c_str(), "rb");
    FILE* fm = fopen(maprPath.c_str(), "rb");
    if (!fb || !fm)
    {
        if (fb)
        {
            fclose(fb);
        }
        if (fm)
        {
            fclose(fm);
        }
        return false;
    }
    std::vector<unsigned char> bspData;
    std::vector<unsigned char> maprData;
    bool read = read_whole_file(fb, bspData) && read_whole_file(fm, maprData);
    fclose(fb);
    fclose(fm);
    if (!read || maprData.size() < 8 || bspData.size() < 32)
    {
        pc_log("[xboxiso] extracted H001 data in '%s' is incomplete", dir.c_str());
        return false;
    }
    uint32_t count = rd32le(maprData.data() + 4);
    if (count > 512 || 8ull + (uint64_t)count * 8ull > maprData.size())
    {
        pc_log("[xboxiso] extracted H001 MAPR in '%s' is invalid", dir.c_str());
        return false;
    }
    g_xbox.mapEntries.clear();
    for (uint32_t i = 0; i < count; i++)
    {
        MapEntry e;
        e.surfaceID = rd32le(&maprData[8 + i * 8]);
        e.materialIndex = rd32le(&maprData[12 + i * 8]);
        g_xbox.mapEntries.push_back(e);
    }
    g_xbox.materialNames.clear();
    if (!parse_bsp_materials(bspData.data(), bspData.size(), g_xbox.materialNames))
    {
        g_xbox.mapEntries.clear();
        g_xbox.materialNames.clear();
        pc_log("[xboxiso] extracted H001 BSP material list in '%s' is unreadable", dir.c_str());
        return false;
    }
    g_xbox.path = dir;
    pc_log("[xboxiso] opened extracted H001 data in '%s': MAPR %u entries, %u materials", dir.c_str(), count,
           (unsigned int)g_xbox.materialNames.size());
    return true;
}

bool init_xbox()
{
    if (g_xbox.tried)
    {
        return g_xbox.ok;
    }
    g_xbox.tried = true;
    if (load_extracted_h001())
    {
        g_xbox.ok = true;
        return true;
    }
    g_xbox.path = find_xbox_iso();
    if (g_xbox.path.empty())
    {
        pc_log("[xboxiso] no Xbox ISO found; H001 surface map disabled");
        return false;
    }
    FILE* fp = fopen(g_xbox.path.c_str(), "rb");
    if (!fp)
    {
        return false;
    }
    uint64_t base = 0;
    uint32_t rootSector = 0;
    uint32_t rootSize = 0;
    if (!find_volume(fp, &base, &rootSector, &rootSize))
    {
        pc_log("[xboxiso] '%s' is not an XDVDFS Xbox image", g_xbox.path.c_str());
        fclose(fp);
        return false;
    }
    uint64_t hipOff = 0;
    uint32_t hipSize = 0;
    if (!find_file_in_dir(fp, base, rootSector, rootSize, std::string(), &hipOff, &hipSize, 0))
    {
        pc_log("[xboxiso] '%s' has no H0/h001.HIP", g_xbox.path.c_str());
        fclose(fp);
        return false;
    }
    std::vector<HipAsset> assets;
    if (!load_hip_assets(fp, hipOff, hipSize, assets))
    {
        pc_log("[xboxiso] H001.HIP has no readable asset directory");
        fclose(fp);
        return false;
    }
    HipAsset env;
    bool hasEnv = false;
    for (size_t i = 0; i < assets.size(); i++)
    {
        if (is_type(assets[i], "ENV "))
        {
            env = assets[i];
            hasEnv = true;
            break;
        }
    }
    if (!hasEnv || env.size < 0x40)
    {
        pc_log("[xboxiso] H001.HIP has no H001 ENV asset");
        fclose(fp);
        return false;
    }
    unsigned char envData[0x40];
    if (!read_at(fp, hipOff + env.offset, envData, sizeof(envData)))
    {
        fclose(fp);
        return false;
    }
    uint32_t bspID = rd32le(envData + 0x08);
    uint32_t maprID = rd32le(envData + 0x34);
    HipAsset bsp;
    HipAsset mapr;
    if (!find_hip_asset(assets, "BSP ", bspID, &bsp) ||
        !find_hip_asset(assets, "MAPR", maprID, &mapr) || mapr.size < 8)
    {
        pc_log("[xboxiso] H001.HIP is missing its BSP or MAPR asset");
        fclose(fp);
        return false;
    }
    std::vector<unsigned char> maprData(mapr.size);
    if (!read_at(fp, hipOff + mapr.offset, maprData.data(), maprData.size()))
    {
        fclose(fp);
        return false;
    }
    uint32_t count = rd32le(maprData.data() + 4);
    if (rd32le(maprData.data()) != maprID || count > 512 ||
        8ull + (uint64_t)count * 8ull > maprData.size())
    {
        pc_log("[xboxiso] H001 MAPR is invalid");
        fclose(fp);
        return false;
    }
    g_xbox.mapEntries.clear();
    for (uint32_t i = 0; i < count; i++)
    {
        MapEntry e;
        e.surfaceID = rd32le(&maprData[8 + i * 8]);
        e.materialIndex = rd32le(&maprData[12 + i * 8]);
        g_xbox.mapEntries.push_back(e);
    }
    std::vector<unsigned char> bspData(bsp.size);
    if (!read_at(fp, hipOff + bsp.offset, bspData.data(), bspData.size()) ||
        !parse_bsp_materials(bspData.data(), bspData.size(), g_xbox.materialNames))
    {
        pc_log("[xboxiso] H001 BSP material list is unreadable");
        fclose(fp);
        return false;
    }
    fclose(fp);
    g_xbox.ok = true;
    pc_log("[xboxiso] opened '%s': H001 MAPR %u entries, %u materials",
           g_xbox.path.c_str(), count, (unsigned int)g_xbox.materialNames.size());
    return true;
}

} // namespace

extern "C" int pc_xbox_h001_map_surfaces(const char* const* gcNames, unsigned int gcCount,
                                          unsigned int* outSurfaces)
{
    if (!outSurfaces || gcCount == 0)
    {
        return 0;
    }
    memset(outSurfaces, 0, gcCount * sizeof(unsigned int));
    if (!gcNames || gcCount > 512 || !init_xbox())
    {
        return 0;
    }
    const std::vector<std::string>& xbNames = g_xbox.materialNames;
    size_t n = xbNames.size();
    size_t m = gcCount;
    std::vector<int> dp((n + 1) * (m + 1), 0);
    for (size_t i = 0; i < n; i++)
    {
        for (size_t j = 0; j < m; j++)
        {
            size_t idx = (i + 1) * (m + 1) + (j + 1);
            if (!xbNames[i].empty() && gcNames[j] && xbNames[i] == gcNames[j])
            {
                dp[idx] = dp[i * (m + 1) + j] + 1;
            }
            else
            {
                int a = dp[i * (m + 1) + (j + 1)];
                int b = dp[(i + 1) * (m + 1) + j];
                dp[idx] = a > b ? a : b;
            }
        }
    }
    std::vector<int> mapXb(n, -1);
    size_t i = n;
    size_t j = m;
    while (i > 0 && j > 0)
    {
        if (!xbNames[i - 1].empty() && gcNames[j - 1] && xbNames[i - 1] == gcNames[j - 1])
        {
            mapXb[i - 1] = (int)(j - 1);
            i--;
            j--;
        }
        else if (dp[(i - 1) * (m + 1) + j] >= dp[i * (m + 1) + (j - 1)])
        {
            i--;
        }
        else
        {
            j--;
        }
    }
    unsigned int matched = 0;
    for (size_t k = 0; k < g_xbox.mapEntries.size(); k++)
    {
        const MapEntry& e = g_xbox.mapEntries[k];
        if (e.materialIndex < n && mapXb[e.materialIndex] >= 0)
        {
            outSurfaces[mapXb[e.materialIndex]] = e.surfaceID;
            matched++;
        }
    }
    pc_log("[xboxiso] H001 surfaces: %u/%u entries aligned to GameCube materials",
           matched, (unsigned int)g_xbox.mapEntries.size());
    return 1;
}
