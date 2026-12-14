// Shared mod folder and zip handling. See pc/include/mod_lib.h.
//
// The zip reader is small on purpose: mods are plain zip files (stored or
// deflated) made by Explorer, 7-Zip or any other tool. ZIP64, encryption and
// other compression methods are refused with a message the player can act on.
#include "mod_lib.h"

#include <windows.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

const uint32_t EOCD_SIG = 0x06054b50;
const uint32_t CENTRAL_SIG = 0x02014b50;
const uint32_t LOCAL_SIG = 0x04034b50;

struct ZipEntry
{
    std::string name;
    uint16_t flags = 0;
    uint16_t method = 0;
    uint32_t crc = 0;
    uint32_t compressed = 0;
    uint32_t size = 0;
    uint32_t local = 0;
    uint64_t data = 0;
};

std::string narrow(const std::wstring& w)
{
    if (w.empty())
    {
        return std::string();
    }
    int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

std::wstring widen_utf8(const std::string& s)
{
    if (s.empty())
    {
        return std::wstring();
    }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), (int)s.size(), NULL, 0);
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (n <= 0)
    {
        cp = CP_ACP;
        flags = 0;
        n = MultiByteToWideChar(cp, flags, s.c_str(), (int)s.size(), NULL, 0);
    }
    std::wstring w(n, 0);
    if (n > 0)
    {
        MultiByteToWideChar(cp, flags, s.c_str(), (int)s.size(), &w[0], n);
    }
    return w;
}

std::string narrow_utf8(const std::wstring& w)
{
    if (w.empty())
    {
        return std::string();
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

std::wstring normalize_dir(std::wstring path)
{
    for (wchar_t& c : path)
    {
        if (c == L'/')
        {
            c = L'\\';
        }
    }
    while (path.size() > 1 && path.back() == L'\\')
    {
        path.pop_back();
    }
    return path;
}

std::wstring full_path(const std::wstring& path)
{
    DWORD n = GetFullPathNameW(path.c_str(), 0, NULL, NULL);
    if (!n)
    {
        return path;
    }
    std::wstring out(n, L'\0');
    DWORD got = GetFullPathNameW(path.c_str(), n, &out[0], NULL);
    if (!got || got >= n)
    {
        return path;
    }
    out.resize(got);
    return out;
}

bool same_dir(const std::wstring& zip, const std::wstring& mods_dir)
{
    size_t slash = zip.find_last_of(L"\\/");
    if (slash == std::wstring::npos)
    {
        return false;
    }
    return _wcsicmp(normalize_dir(full_path(zip.substr(0, slash))).c_str(),
                    normalize_dir(full_path(mods_dir)).c_str()) == 0;
}

std::string trim(const std::string& t)
{
    size_t a = t.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
    {
        return std::string();
    }
    size_t b = t.find_last_not_of(" \t\r\n");
    return t.substr(a, b - a + 1);
}

std::string lower(std::string s)
{
    for (char& c : s)
    {
        c = (char)tolower((unsigned char)c);
    }
    return s;
}

bool file_exists(const std::wstring& path)
{
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

uint32_t le32(const unsigned char* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t le16(const unsigned char* p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

std::wstring base_name(const std::wstring& path)
{
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool read_file(const std::wstring& path, std::string* out, size_t limit)
{
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f)
    {
        return false;
    }
    out->clear();
    char buf[4096];
    while (out->size() < limit)
    {
        size_t n = fread(buf, 1, sizeof(buf), f);
        if (!n)
        {
            break;
        }
        out->append(buf, n);
    }
    bool ok = !ferror(f);
    fclose(f);
    return ok;
}

// Parses mod.ini's [mod] section. format gets its optional format value.
void parse_manifest(const std::string& text, ModInfo* info, std::string* format)
{
    size_t pos = 0;
    std::string section;
    // Skip a UTF-8 BOM.
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
    {
        pos = 3;
    }
    while (pos <= text.size())
    {
        size_t end = text.find('\n', pos);
        std::string line = trim(text.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
        if (end == std::string::npos)
        {
            pos = text.size() + 1;
        }
        else
        {
            pos = end + 1;
        }
        if (line.empty() || line[0] == ';' || line[0] == '#')
        {
            continue;
        }
        if (line[0] == '[')
        {
            size_t close = line.find(']');
            section = lower(line.substr(1, close == std::string::npos ? std::string::npos : close - 1));
            continue;
        }
        if (section != "mod")
        {
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos)
        {
            continue;
        }
        std::string key = lower(trim(line.substr(0, eq)));
        std::string value = trim(line.substr(eq + 1));
        if (key == "name")
        {
            info->name = value;
        }
        else if (key == "version")
        {
            info->version = value;
        }
        else if (key == "author")
        {
            info->author = value;
        }
        else if (key == "description")
        {
            info->description = value;
        }
        else if (key == "id")
        {
            info->id = value;
        }
        else if (key == "format" && format)
        {
            *format = value;
        }
    }
}

int count_data_files(const std::wstring& folder)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(mod_join(folder, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    int n = 0;
    do
    {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
        {
            continue;
        }
        std::wstring path = mod_join(folder, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            n += count_data_files(path);
        }
        else
        {
            n++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

bool safe_segment(const std::wstring& seg)
{
    if (seg.empty() || seg == L"." || seg == L"..")
    {
        return false;
    }
    if (seg.back() == L'.' || seg.back() == L' ')
    {
        return false;
    }
    for (wchar_t c : seg)
    {
        if (c < 32 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' || c == L'\\' ||
            c == L'|' || c == L'?' || c == L'*')
        {
            return false;
        }
    }
    static const wchar_t* reserved[] = { L"CON", L"PRN", L"AUX", L"NUL", L"COM1", L"COM2", L"COM3",
                                         L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9", L"LPT1",
                                         L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8",
                                         L"LPT9" };
    std::wstring stem = seg;
    size_t dot = stem.find(L'.');
    if (dot != std::wstring::npos)
    {
        stem = stem.substr(0, dot);
    }
    for (const wchar_t* r : reserved)
    {
        if (!_wcsicmp(stem.c_str(), r))
        {
            return false;
        }
    }
    return true;
}

// Converts a zip entry's relative path to a safe Windows relative path. False
// when it is absolute, escapes the folder, or names something Windows cannot
// store.
bool safe_relative(const std::string& raw, std::wstring* out)
{
    std::string s = raw;
    for (char& c : s)
    {
        if (c == '\\')
        {
            c = '/';
        }
    }
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
    {
        s = s.substr(2);
    }
    if (s.empty() || s[0] == '/')
    {
        return false;
    }
    if (s.size() >= 2 && s[1] == ':')
    {
        return false;
    }
    std::wstring w = widen_utf8(s);
    std::wstring result;
    size_t start = 0;
    while (start <= w.size())
    {
        size_t slash = w.find(L'/', start);
        std::wstring seg = w.substr(start, slash == std::wstring::npos ? std::wstring::npos : slash - start);
        if (!safe_segment(seg))
        {
            return false;
        }
        if (!result.empty())
        {
            result += L'\\';
        }
        result += seg;
        if (slash == std::wstring::npos)
        {
            break;
        }
        start = slash + 1;
        if (start == w.size())
        {
            return false; // trailing slash: a file entry cannot end there
        }
    }
    *out = result;
    return true;
}

// ----- zip reading ------------------------------------------------------

bool read_at(FILE* f, uint64_t offset, void* buf, size_t len)
{
    if (_fseeki64(f, (long long)offset, SEEK_SET) != 0)
    {
        return false;
    }
    return fread(buf, 1, len, f) == len;
}


bool inflate_at(FILE* f, const ZipEntry& e, const std::wstring& out, std::wstring* err)
{
    FILE* o = _wfopen(out.c_str(), L"wb");
    if (!o)
    {
        *err = L"Can't write " + out + L".";
        return false;
    }
    if (_fseeki64(f, (long long)e.data, SEEK_SET) != 0)
    {
        fclose(o);
        *err = L"The zip file ended early.";
        return false;
    }
    z_stream z = {};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
    {
        fclose(o);
        *err = L"Can't start the zip decompressor.";
        return false;
    }
    std::vector<unsigned char> in(1 << 16), buf(1 << 16);
    uint32_t left = e.compressed;
    uint64_t total = 0;
    uLong crc = crc32(0L, Z_NULL, 0);
    bool ok = true;
    int ret = Z_OK;
    while (ok)
    {
        if (z.avail_in == 0 && left)
        {
            size_t chunk = left < in.size() ? left : in.size();
            if (fread(in.data(), 1, chunk, f) != chunk)
            {
                ok = false;
                break;
            }
            left -= (uint32_t)chunk;
            z.next_in = in.data();
            z.avail_in = (uInt)chunk;
        }
        z.next_out = buf.data();
        z.avail_out = (uInt)buf.size();
        ret = inflate(&z, Z_NO_FLUSH);
        size_t made = buf.size() - z.avail_out;
        if (made)
        {
            if (total + made > e.size || fwrite(buf.data(), 1, made, o) != made)
            {
                ok = false;
                break;
            }
            total += made;
            crc = crc32(crc, buf.data(), (uInt)made);
        }
        if (ret == Z_STREAM_END)
        {
            break;
        }
        if (ret != Z_OK && ret != Z_BUF_ERROR)
        {
            ok = false;
            break;
        }
        if (!left && z.avail_in == 0 && ret == Z_BUF_ERROR)
        {
            ok = false;
            break;
        }
    }
    inflateEnd(&z);
    fclose(o);
    if (!ok || ret != Z_STREAM_END || total != e.size || (uint32_t)crc != e.crc)
    {
        DeleteFileW(out.c_str());
        *err = L"The zip entry is damaged (its checksum or size is wrong).";
        return false;
    }
    return true;
}

bool read_zip_entries(FILE* f, uint64_t file_size, std::vector<ZipEntry>* entries, std::wstring* err)
{
    if (file_size < 22)
    {
        *err = L"This file is not a zip archive.";
        return false;
    }
    size_t tail_len = (size_t)std::min<uint64_t>(file_size, 65557);
    std::vector<unsigned char> tail(tail_len);
    if (!read_at(f, file_size - tail_len, tail.data(), tail_len))
    {
        *err = L"Can't read the zip file.";
        return false;
    }
    long found = -1;
    for (long i = (long)tail_len - 22; i >= 0; i--)
    {
        if (le32(&tail[(size_t)i]) == EOCD_SIG)
        {
            uint32_t cd_size = le32(&tail[(size_t)i + 12]);
            uint32_t cd_off = le32(&tail[(size_t)i + 16]);
            uint16_t count = le16(&tail[(size_t)i + 10]);
            if ((uint64_t)cd_off + cd_size <= file_size && count < 0xFFFF && cd_size < (64u << 20))
            {
                found = i;
                break;
            }
        }
    }
    if (found < 0)
    {
        *err = L"This file is not a zip archive (or it is a split or self-extracting one).";
        return false;
    }
    const unsigned char* p = &tail[(size_t)found];
    uint16_t count = le16(p + 10);
    uint32_t cd_size = le32(p + 12);
    uint32_t cd_off = le32(p + 16);
    std::vector<unsigned char> cd(cd_size);
    if (!read_at(f, cd_off, cd.data(), cd_size))
    {
        *err = L"The zip's file list can't be read.";
        return false;
    }
    size_t at = 0;
    for (uint16_t i = 0; i < count; i++)
    {
        if (at + 46 > cd.size() || le32(&cd[at]) != CENTRAL_SIG)
        {
            *err = L"The zip's file list is damaged.";
            return false;
        }
        size_t start = at;
        uint16_t name_len = le16(&cd[start + 28]);
        uint16_t extra_len = le16(&cd[start + 30]);
        uint16_t comment_len = le16(&cd[start + 32]);
        if (start + 46 + name_len + extra_len + comment_len > cd.size())
        {
            *err = L"The zip's file list is damaged.";
            return false;
        }
        ZipEntry e;
        e.flags = le16(&cd[start + 8]);
        e.method = le16(&cd[start + 10]);
        e.crc = le32(&cd[start + 16]);
        e.compressed = le32(&cd[start + 20]);
        e.size = le32(&cd[start + 24]);
        e.local = le32(&cd[start + 42]);
        e.name.assign((const char*)&cd[start + 46], name_len);
        uint32_t ext = le32(&cd[start + 38]);
        at = start + 46 + name_len + extra_len + comment_len;
        if (e.flags & 1)
        {
            *err = L"This zip is password-protected; mods cannot be encrypted.";
            return false;
        }
        if (e.method != 0 && e.method != 8)
        {
            *err = L"This zip uses a compression method Windows can't read. Re-save it as a normal .zip.";
            return false;
        }
        if (e.compressed == 0xFFFFFFFFu || e.size == 0xFFFFFFFFu || e.local == 0xFFFFFFFFu)
        {
            *err = L"This is a ZIP64 archive; re-save it as a normal .zip (not 7z) and try again.";
            return false;
        }
        if (((ext >> 16) & 0xF000) == 0xA000)
        {
            *err = L"This zip contains a shortcut (symlink); mods may only hold ordinary files.";
            return false;
        }
        unsigned char local[30];
        if (!read_at(f, e.local, local, sizeof(local)) || le32(local) != LOCAL_SIG)
        {
            *err = L"The zip's data is damaged.";
            return false;
        }
        e.data = (uint64_t)e.local + 30 + le16(local + 26) + le16(local + 28);
        if (e.data + e.compressed > file_size)
        {
            *err = L"The zip ends early; it may be incomplete.";
            return false;
        }
        entries->push_back(e);
    }
    return true;
}

bool write_zip_entry(FILE* f, const ZipEntry& e, const std::wstring& out, std::wstring* err)
{
    if (_fseeki64(f, (long long)e.data, SEEK_SET) != 0)
    {
        *err = L"The zip file ended early.";
        return false;
    }
    if (e.method == 0)
    {
        if (e.compressed != e.size)
        {
            *err = L"The zip's stored file has the wrong size.";
            return false;
        }
        FILE* o = _wfopen(out.c_str(), L"wb");
        if (!o)
        {
            *err = L"Can't write " + out + L".";
            return false;
        }
        std::vector<unsigned char> buf(1 << 16);
        uint32_t left = e.compressed;
        uLong crc = crc32(0L, Z_NULL, 0);
        bool ok = true;
        while (left)
        {
            size_t chunk = left < buf.size() ? left : buf.size();
            if (fread(buf.data(), 1, chunk, f) != chunk || fwrite(buf.data(), 1, chunk, o) != chunk)
            {
                ok = false;
                break;
            }
            crc = crc32(crc, buf.data(), (uInt)chunk);
            left -= (uint32_t)chunk;
        }
        fclose(o);
        if (!ok || (uint32_t)crc != e.crc)
        {
            DeleteFileW(out.c_str());
            *err = L"The zip entry is damaged (its checksum is wrong).";
            return false;
        }
        return true;
    }
    return inflate_at(f, e, out, err);
}

std::string normal_name(const std::string& raw)
{
    std::string s = raw;
    for (char& c : s)
    {
        if (c == '\\')
        {
            c = '/';
        }
    }
    while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
    {
        s = s.substr(2);
    }
    return s;
}

bool file_entry(const std::string& name)
{
    if (name.empty() || name.back() == '/')
    {
        return false;
    }
    std::string low = lower(name);
    if (low.rfind("__macosx/", 0) == 0 || low == ".ds_store" || low.find("/.ds_store") != std::string::npos)
    {
        return false;
    }
    return true;
}

bool starts_ci(const std::string& s, const std::string& prefix)
{
    return s.size() >= prefix.size() && !_strnicmp(s.c_str(), prefix.c_str(), prefix.size());
}

bool game_file(const std::string& name)
{
    size_t slash = name.find_last_of('/');
    std::string base = slash == std::string::npos ? name : name.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    std::string ext = dot == std::string::npos ? std::string() : lower(base.substr(dot));
    if (ext.empty())
    {
        return true; // extensionless files can still be data
    }
    static const char* keep[] = { ".hip", ".bik", ".tpl", ".bkp", ".bnr", ".ini", ".dff", ".dat",
                                  ".wav", ".hps", ".thp", ".szs", ".gci", ".raw", ".bin", ".dol",
                                  ".rel", ".arc", ".pak", ".bmd", ".bdl", ".bti" };
    for (const char* k : keep)
    {
        if (ext == k)
        {
            return true;
        }
    }
    static const char* drop[] = { ".txt", ".pdf", ".md", ".nfo", ".png", ".jpg", ".jpeg", ".gif",
                                  ".webp",  ".doc", ".docx", ".zip", ".7z", ".rar", ".exe", ".dll",
                                  ".bat",  ".cmd", ".url", ".lnk", ".mp4", ".mp3", ".ogg" };
    for (const char* d : drop)
    {
        if (ext == d)
        {
            return false;
        }
    }
    return true;
}

// Works out where the game files start in an archive made by another tool:
// data/ (this format), <folder>/data/, <folder>/files/, files/, <folder>/, or
// the disc root itself. Old 100 Frights mods use the last three.
bool detect_layout(const std::vector<std::string>& names, std::string* prefix, std::wstring* err)
{
    bool has_data = false, has_files = false;
    std::map<std::string, int> top_files, top_data;
    std::vector<std::string> tops;
    for (const std::string& n : names)
    {
        if (!file_entry(n))
        {
            continue;
        }
        size_t slash = n.find('/');
        if (slash == std::string::npos)
        {
            if (!tops.empty() && tops.back() != "")
            {
                tops.push_back("");
            }
            else if (tops.empty())
            {
                tops.push_back("");
            }
            continue;
        }
        std::string top = n.substr(0, slash);
        std::string rest = n.substr(slash + 1);
        if (!tops.empty() && tops.back() == top)
        {
            // same top, keep one entry
        }
        else if (std::find(tops.begin(), tops.end(), top) == tops.end())
        {
            tops.push_back(top);
        }
        std::string low_rest = lower(rest);
        if (starts_ci(low_rest, "files/"))
        {
            top_files[top]++;
        }
        if (starts_ci(low_rest, "data/"))
        {
            top_data[top]++;
        }
        if (starts_ci(lower(n), "data/"))
        {
            has_data = true;
        }
        if (starts_ci(lower(n), "files/"))
        {
            has_files = true;
        }
    }
    if (top_files.size() > 1 || top_data.size() > 1)
    {
        *err = L"This zip holds more than one mod folder. Convert or import each mod on its own.";
        return false;
    }
    auto most = [](const std::map<std::string, int>& m) -> std::string {
        std::string best;
        int count = 0;
        for (const auto& kv : m)
        {
            if (kv.second > count)
            {
                best = kv.first;
                count = kv.second;
            }
        }
        return best;
    };
    if (has_data)
    {
        *prefix = "data/";
    }
    else if (!top_data.empty())
    {
        *prefix = most(top_data) + "/data/";
    }
    else if (!top_files.empty())
    {
        *prefix = most(top_files) + "/files/";
    }
    else if (has_files)
    {
        *prefix = "files/";
    }
    else if (tops.size() == 1 && !tops[0].empty())
    {
        // A wrapped disc root has sd2.ini or boot.HIP inside. A lone H0/ or
        // B0/ is a level folder, not a wrapper: keep its name.
        std::string top = tops[0];
        bool marker = false;
        bool level = top.size() == 2 && isalpha((unsigned char)top[0]) && isdigit((unsigned char)top[1]);
        for (const std::string& n : names)
        {
            std::string low = lower(n);
            marker |= low == lower(top) + "/sd2.ini" || low == lower(top) + "/boot.hip";
        }
        *prefix = marker && !level ? top + "/" : "";
    }
    else
    {
        *prefix = ""; // the disc root itself (Party at Mystic Manor)
    }
    int files = 0;
    for (const std::string& n : names)
    {
        if (!file_entry(n) || !starts_ci(n, *prefix))
        {
            continue;
        }
        std::string rel = n.substr(prefix->size());
        if (rel.empty() || lower(rel) == "mod.ini")
        {
            continue;
        }
        if (prefix->empty() && !game_file(rel))
        {
            continue;
        }
        files++;
    }
    if (!files)
    {
        *err = L"This zip has no game files. A mod is mod.ini plus a data folder, or the older "
               L"files/ or disc-root layout.";
        return false;
    }
    return true;
}

void derive_name(const std::wstring& zip, std::string* name, std::string* version)
{
    std::string s = narrow(base_name(zip));
    size_t dot = s.find_last_of('.');
    if (dot != std::string::npos)
    {
        s = s.substr(0, dot);
    }
    for (char& c : s)
    {
        if (c == '_')
        {
            c = ' ';
        }
    }
    // A version at the end: "v1.3" or "2.0".
    size_t end = s.find_last_not_of(' ');
    size_t start = end == std::string::npos ? std::string::npos : s.find_last_of(' ', end);
    std::string last = end == std::string::npos ? std::string()
                                                : s.substr(start == std::string::npos ? 0 : start + 1,
                                                           end - (start == std::string::npos ? 0 : start + 1) + 1);
    std::string number = last.size() > 1 && (last[0] == 'v' || last[0] == 'V') ? last.substr(1) : last;
    bool numbered = !number.empty();
    for (char c : number)
    {
        numbered &= (c >= '0' && c <= '9') || c == '.';
    }
    if (numbered && number.find_first_of("0123456789") != std::string::npos)
    {
        *version = number;
        s = s.substr(0, start == std::string::npos ? 0 : start);
    }
    // "... Files" and "... Mod Files" are packaging words, not the name.
    for (const char* suffix : { " Mod Files", " Files" })
    {
        size_t n = strlen(suffix);
        if (s.size() >= n && !_stricmp(s.c_str() + s.size() - n, suffix))
        {
            s.resize(s.size() - n);
            break;
        }
    }
    while (!s.empty() && s.back() == ' ')
    {
        s.pop_back();
    }
    if (s.empty())
    {
        s = "Mod";
    }
    *name = s;
}

std::string slug(const std::string& name)
{
    std::string s;
    for (char c : lower(name))
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
        {
            s += c;
        }
        else if (!s.empty() && s.back() != '-')
        {
            s += '-';
        }
    }
    while (!s.empty() && s.back() == '-')
    {
        s.pop_back();
    }
    return s.empty() ? "mod" : s;
}

std::wstring unique_temp(const std::wstring& mods_dir)
{
    wchar_t name[128];
    _snwprintf(name, 128, L".import-%lu-%llu", (unsigned long)GetCurrentProcessId(),
               (unsigned long long)GetTickCount64());
    name[127] = 0;
    return mod_join(mods_dir, name);
}

} // namespace

std::wstring mod_join(const std::wstring& dir, const std::wstring& name)
{
    if (dir.empty())
    {
        return name;
    }
    if (dir.back() == L'\\' || dir.back() == L'/')
    {
        return dir + name;
    }
    return dir + L"\\" + name;
}

bool mod_dir_exists(const std::wstring& path)
{
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool mod_make_dirs(const std::wstring& path)
{
    if (path.empty() || mod_dir_exists(path))
    {
        return true;
    }
    for (size_t i = 1; i < path.size(); i++)
    {
        if (path[i] == L'\\' || path[i] == L'/')
        {
            std::wstring part = path.substr(0, i);
            if (!part.empty() && part.back() != L':')
            {
                CreateDirectoryW(part.c_str(), NULL);
            }
        }
    }
    return CreateDirectoryW(path.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS ||
           mod_dir_exists(path);
}

bool mod_mark_imported(const std::wstring& zip, const std::wstring& mods_dir,
                       const std::wstring& installed)
{
    if (!same_dir(zip, mods_dir))
    {
        return false;
    }
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExW(zip.c_str(), GetFileExInfoStandard, &info))
    {
        return false;
    }
    unsigned long long size = ((unsigned long long)info.nFileSizeHigh << 32) | info.nFileSizeLow;
    unsigned long long time = ((unsigned long long)info.ftLastWriteTime.dwHighDateTime << 32) |
                              info.ftLastWriteTime.dwLowDateTime;
    std::wstring done_dir = mod_join(mods_dir, L".zips");
    if (!mod_make_dirs(done_dir))
    {
        return false;
    }
    std::wstring marker = mod_join(done_dir, base_name(zip) + L".done");
    FILE* f = _wfopen(marker.c_str(), L"wb");
    if (!f)
    {
        return false;
    }
    bool ok = fprintf(f, "%llu %llu\n%s\n", size, time,
                      narrow_utf8(base_name(installed)).c_str()) > 0;
    if (fclose(f) != 0)
    {
        ok = false;
    }
    return ok;
}

bool mod_is_imported(const std::wstring& zip, const std::wstring& mods_dir)
{
    if (!same_dir(zip, mods_dir))
    {
        return false;
    }
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExW(zip.c_str(), GetFileExInfoStandard, &info))
    {
        return false;
    }
    std::wstring marker = mod_join(mod_join(mods_dir, L".zips"), base_name(zip) + L".done");
    FILE* f = _wfopen(marker.c_str(), L"rb");
    if (!f)
    {
        return false;
    }
    char first[128] = "", second[512] = "";
    bool read = fgets(first, sizeof(first), f) != NULL && fgets(second, sizeof(second), f) != NULL;
    fclose(f);
    second[strcspn(second, "\r\n")] = 0;
    unsigned long long size = 0, time = 0;
    bool parsed = read && sscanf(first, "%llu %llu", &size, &time) == 2;
    std::wstring folder = widen_utf8(second);
    if (!parsed || folder.empty() || !mod_dir_exists(mod_join(mods_dir, folder)))
    {
        return false;
    }
    unsigned long long zsize = ((unsigned long long)info.nFileSizeHigh << 32) | info.nFileSizeLow;
    unsigned long long ztime = ((unsigned long long)info.ftLastWriteTime.dwHighDateTime << 32) |
                               info.ftLastWriteTime.dwLowDateTime;
    return size == zsize && time == ztime;
}

std::string mod_save_root(const std::string& root, bool mods_active, bool separate,
                          const std::string& sub)
{
    std::string out = root;
    while (out.size() > 1 && (out.back() == '/' || out.back() == '\\'))
    {
        // C:\ is a drive root, not a trailing slash on a normal path.
        if (out.size() == 3 && out[1] == ':')
        {
            break;
        }
        out.pop_back();
    }
    if (!mods_active || !separate)
    {
        return out;
    }
    std::string name = sub;
    while (!name.empty() && (name.front() == '/' || name.front() == '\\'))
    {
        name.erase(0, 1);
    }
    while (!name.empty() && (name.back() == '/' || name.back() == '\\'))
    {
        name.pop_back();
    }
    if (name.empty())
    {
        return out;
    }
    if (!out.empty() && out.back() != '/' && out.back() != '\\')
    {
        out += '/';
    }
    out += name;
    return out;
}

bool mod_remove(const std::wstring& folder)
{
    if (!mod_dir_exists(folder))
    {
        return true;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(mod_join(folder, L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            {
                continue;
            }
            std::wstring path = mod_join(folder, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                mod_remove(path);
            }
            else
            {
                SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(path.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(folder.c_str(), FILE_ATTRIBUTE_NORMAL);
    return RemoveDirectoryW(folder.c_str()) || !mod_dir_exists(folder);
}

std::wstring mod_folder_name(const std::string& name)
{
    std::wstring w = widen_utf8(name);
    std::wstring out;
    bool space = false;
    for (wchar_t c : w)
    {
        if (c < 32 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' || c == L'\\' ||
            c == L'|' || c == L'?' || c == L'*')
        {
            c = L'_';
        }
        if (c == L' ')
        {
            space = true;
            continue;
        }
        if (space && !out.empty())
        {
            out += L' ';
        }
        space = false;
        out += c;
    }
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.'))
    {
        out.pop_back();
    }
    if (out.empty())
    {
        out = L"Mod";
    }
    if (out.size() > 64)
    {
        out.resize(64);
        while (!out.empty() && out.back() == L' ')
        {
            out.pop_back();
        }
    }
    return out.empty() ? std::wstring(L"Mod") : out;
}

bool mod_read_manifest(const std::wstring& folder, ModInfo* info)
{
    info->folder = folder;
    info->files = count_data_files(mod_join(folder, L"data"));
    info->format = 1;
    info->supported = true;
    info->enabled = !file_exists(mod_join(folder, L".disabled"));
    std::string text;
    if (!read_file(mod_join(folder, L"mod.ini"), &text, 256 * 1024))
    {
        info->name = narrow(base_name(folder));
        return false;
    }
    std::string format;
    parse_manifest(text, info, &format);
    info->format = format.empty() ? 1 : atoi(format.c_str());
    info->supported = format.empty() || format == "1";
    if (info->name.empty())
    {
        info->name = narrow(base_name(folder));
    }
    return true;
}

std::vector<ModInfo> mod_scan(const std::wstring& mods_dir)
{
    std::vector<ModInfo> list;
    if (!mod_dir_exists(mods_dir))
    {
        return list;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(mod_join(mods_dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
    {
        return list;
    }
    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !wcscmp(fd.cFileName, L".") ||
            !wcscmp(fd.cFileName, L"..") || fd.cFileName[0] == L'.')
        {
            continue;
        }
        ModInfo info;
        mod_read_manifest(mod_join(mods_dir, fd.cFileName), &info);
        if (!file_exists(mod_join(info.folder, L"mod.ini")) && !mod_dir_exists(mod_join(info.folder, L"data")))
        {
            continue; // not a mod, just another folder
        }
        list.push_back(info);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(list.begin(), list.end(), [](const ModInfo& a, const ModInfo& b) {
        return _wcsicmp(a.folder.c_str(), b.folder.c_str()) < 0;
    });
    return list;
}

bool mod_set_enabled(const std::wstring& folder, bool enabled)
{
    std::wstring marker = mod_join(folder, L".disabled");
    if (enabled)
    {
        if (!file_exists(marker))
        {
            return true;
        }
        return DeleteFileW(marker.c_str()) != 0;
    }
    FILE* f = _wfopen(marker.c_str(), L"wb");
    if (!f)
    {
        return false;
    }
    fclose(f);
    return true;
}

std::wstring mod_import_zip(const std::wstring& zip, const std::wstring& mods_dir, bool replace,
                            std::wstring* out_folder)
{
    FILE* f = _wfopen(zip.c_str(), L"rb");
    if (!f)
    {
        return L"Can't open " + zip + L".";
    }
    if (_fseeki64(f, 0, SEEK_END) != 0)
    {
        fclose(f);
        return L"Can't read " + zip + L".";
    }
    long long size = _ftelli64(f);
    std::vector<ZipEntry> entries;
    std::wstring err;
    if (size < 0 || !read_zip_entries(f, (uint64_t)size, &entries, &err))
    {
        fclose(f);
        return err.empty() ? L"Can't read this zip archive." : err;
    }

    // Old mods use files/, <folder>/files/ or the disc root; this format uses
    // data/. Detect the layout before writing anything.
    std::vector<std::string> names;
    names.reserve(entries.size());
    for (const ZipEntry& e : entries)
    {
        names.push_back(normal_name(e.name));
    }
    std::string prefix;
    if (!detect_layout(names, &prefix, &err))
    {
        fclose(f);
        return err;
    }

    int manifest_index = -1;
    for (size_t i = 0; i < names.size(); i++)
    {
        if (lower(names[i]) == "mod.ini")
        {
            manifest_index = (int)i;
            break;
        }
    }
    // A current-format mod zipped inside a folder has mod.ini beside data/.
    if (manifest_index < 0)
    {
        std::string base = prefix;
        if (base.size() >= 5 && lower(base).rfind("data/") == base.size() - 5)
        {
            base = base.substr(0, base.size() - 5);
        }
        std::string want = base + "mod.ini";
        for (size_t i = 0; i < names.size(); i++)
        {
            if (!_stricmp(names[i].c_str(), want.c_str()))
            {
                manifest_index = (int)i;
                break;
            }
        }
        if (manifest_index < 0)
        {
            for (size_t i = 0; i < names.size(); i++)
            {
                if (!_stricmp(names[i].c_str(), "mod.ini"))
                {
                    manifest_index = (int)i; // a root manifest beside files/
                    break;
                }
            }
        }
    }
    std::string manifest_text, format;
    ModInfo info;
    if (manifest_index >= 0)
    {
        const ZipEntry& m = entries[(size_t)manifest_index];
        if (m.size > 256 * 1024)
        {
            fclose(f);
            return L"mod.ini is too large (the limit is 256 KB).";
        }
        // The manifest can be stored or deflated like any other entry. Write it
        // through the same reader as the data files, then read the text back.
        wchar_t temp_dir[MAX_PATH], temp_file[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, temp_dir);
        if (!n || !GetTempFileNameW(temp_dir, L"pmm", 0, temp_file))
        {
            fclose(f);
            return L"Can't open the zip manifest (no temp folder).";
        }
        std::wstring entry_err;
        if (!write_zip_entry(f, m, temp_file, &entry_err))
        {
            DeleteFileW(temp_file);
            fclose(f);
            return entry_err.empty() ? L"Can't read mod.ini from the zip." : entry_err;
        }
        std::string text;
        bool ok = read_file(temp_file, &text, 256 * 1024);
        DeleteFileW(temp_file);
        if (!ok)
        {
            fclose(f);
            return L"Can't read mod.ini from the zip.";
        }
        manifest_text = text;
        parse_manifest(manifest_text, &info, &format);
        if (!format.empty() && format != "1")
        {
            fclose(f);
            return L"This mod is for a newer version of the game (mod.ini format " + widen_utf8(format) +
                   L").";
        }
    }
    if (info.name.empty())
    {
        derive_name(zip, &info.name, &info.version);
    }
    if (info.id.empty())
    {
        info.id = slug(info.name);
    }
    // Keep the author's mod.ini when it has a [mod] name. An old mod (or an
    // XML manifest) gets a generated one, so the player still sees a name,
    // version and id.
    bool keep_manifest = manifest_index >= 0 && !manifest_text.empty() && !info.name.empty();
    if (!keep_manifest)
    {
        manifest_text = "[mod]\nname = " + info.name + "\n";
        if (!info.version.empty())
        {
            manifest_text += "version = " + info.version + "\n";
        }
        manifest_text += "id = " + info.id + "\nformat = 1\nsource = " + narrow(base_name(zip)) + "\n";
    }

    // A mod with the same id, or the same name when it has no id, updates in
    // place. Otherwise the folder name comes from the mod's name.
    std::vector<ModInfo> installed = mod_scan(mods_dir);
    const ModInfo* existing = NULL;
    for (const ModInfo& m : installed)
    {
        bool same = !info.id.empty() && !m.id.empty() ? !_stricmp(info.id.c_str(), m.id.c_str())
                                                       : !_stricmp(info.name.c_str(), m.name.c_str());
        if (same)
        {
            existing = &m;
            break;
        }
    }
    if (existing && !replace)
    {
        fclose(f);
        return L"\"" + widen_utf8(existing->name) + L"\" is already installed.";
    }
    std::wstring target;
    bool was_enabled = true;
    if (existing)
    {
        target = existing->folder;
        was_enabled = existing->enabled;
    }
    else
    {
        std::wstring base = mod_join(mods_dir, mod_folder_name(info.name));
        target = base;
        for (int i = 2; mod_dir_exists(target) && i < 1000; i++)
        {
            wchar_t suffix[32];
            _snwprintf(suffix, 32, L" (%d)", i);
            target = base + suffix;
        }
    }

    if (!mod_make_dirs(mods_dir))
    {
        fclose(f);
        return L"Can't create the mods folder " + mods_dir + L".";
    }
    std::wstring temp = unique_temp(mods_dir);
    mod_remove(temp);
    std::wstring data_dir = mod_join(temp, L"data");
    if (!mod_make_dirs(data_dir))
    {
        fclose(f);
        return L"Can't create " + temp + L" (is the disk full?).";
    }
    FILE* ini = _wfopen(mod_join(temp, L"mod.ini").c_str(), L"wb");
    if (!ini || fwrite(manifest_text.data(), 1, manifest_text.size(), ini) != manifest_text.size())
    {
        if (ini)
        {
            fclose(ini);
        }
        fclose(f);
        mod_remove(temp);
        return L"Can't write mod.ini.";
    }
    fclose(ini);

    int files = 0;
    uint64_t total = 0;
    for (size_t i = 0; i < entries.size(); i++)
    {
        const ZipEntry& e = entries[i];
        if (!file_entry(names[i]) || !starts_ci(names[i], prefix))
        {
            continue;
        }
        std::string name = names[i].substr(prefix.size());
        if (name.empty() || lower(name) == "mod.ini")
        {
            continue;
        }
        if (prefix.empty() && !game_file(name))
        {
            continue;
        }
        std::wstring rel;
        if (!safe_relative(name, &rel))
        {
            fclose(f);
            mod_remove(temp);
            return L"The zip contains an unsafe path (\"" + widen_utf8(name) + L"\") and was not imported.";
        }
        std::wstring out = mod_join(data_dir, rel);
        if (out.size() >= MAX_PATH)
        {
            fclose(f);
            mod_remove(temp);
            return L"A file path in this mod is too long for Windows: " + rel;
        }
        size_t slash = out.find_last_of(L'\\');
        if (slash != std::wstring::npos && !mod_make_dirs(out.substr(0, slash)))
        {
            fclose(f);
            mod_remove(temp);
            return L"Can't create a folder inside the mod.";
        }
        total += e.size;
        if (total > (4ull << 30))
        {
            fclose(f);
            mod_remove(temp);
            return L"This mod is larger than 4 GB unpacked, which is too big to load.";
        }
        if (!write_zip_entry(f, e, out, &err))
        {
            fclose(f);
            mod_remove(temp);
            return err;
        }
        files++;
    }
    fclose(f);
    if (!files)
    {
        mod_remove(temp);
        return L"This mod has no game files. Put them under a data folder in the zip, with the same "
               L"names as the extracted disc (for example data/boot.HIP).";
    }

    // Swap it in only after everything was read and written. An update keeps
    // the old folder until the new one is in place, so a failed move does not
    // lose the installed mod.
    std::wstring backup;
    if (mod_dir_exists(target))
    {
        backup = temp + L"-old";
        mod_remove(backup);
        if (!MoveFileW(target.c_str(), backup.c_str()))
        {
            mod_remove(temp);
            return L"Can't replace " + target + L" (is it open in another program?).";
        }
    }
    if (!MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
    {
        if (!backup.empty())
        {
            MoveFileW(backup.c_str(), target.c_str());
        }
        mod_remove(temp);
        return L"Can't put the mod in " + target + L".";
    }
    if (!backup.empty())
    {
        mod_remove(backup);
    }
    if (existing && !was_enabled)
    {
        mod_set_enabled(target, false);
    }
    if (out_folder)
    {
        *out_folder = target;
    }
    return L"";
}
