// Mod support on the game side: finds the mods folder, imports zips players
// drop in, and lists the enabled mods' files for the DVD layer to overlay.
//
// A mod's data/ folder mirrors the extracted disc: data/boot.HIP replaces the
// game's boot.HIP, and a file the base game does not have adds one. Folders
// are read in name order, so a later mod wins when two change the same file.
// A .disabled file in a mod folder turns it off (the launcher's switch).
#include "pc_platform.h"
#include "pc_mods.h"
#include "mod_lib.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <string>
#include <vector>

namespace {

std::wstring widen(const std::string& s)
{
    if (s.empty())
    {
        return std::wstring();
    }
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), NULL, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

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

bool absolute(const std::string& p)
{
    return !p.empty() && (p[0] == '/' || p[0] == '\\' || (p.size() > 1 && p[1] == ':'));
}

std::wstring resolve(const std::string& value)
{
    std::wstring w = widen(value);
    if (!absolute(value))
    {
        w = widen(pc_base_path()) + w;
    }
    return w;
}

std::wstring resolve_mods_dir()
{
    const char* env = getenv("PC_MODS_DIR");
    if (env && *env)
    {
        return resolve(env);
    }
    const char* set = pc_setting_str("game.mods", NULL);
    if (set && *set)
    {
        return resolve(set);
    }
    return widen(pc_base_path()) + L"mods";
}

bool s_started;
std::wstring s_dir;
std::vector<ModOverlayFile> s_files;

std::wstring lower_key(const std::wstring& path)
{
    std::wstring key;
    for (wchar_t c : path)
    {
        if (c == L'\\')
        {
            key += L'/';
        }
        else
        {
            key += (wchar_t)towlower(c);
        }
    }
    return key;
}

void scan_mod_data(const std::wstring& folder, const std::wstring& rel,
                   std::vector<ModOverlayFile>* out)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(mod_join(folder, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
        {
            continue;
        }
        std::wstring child = mod_join(folder, fd.cFileName);
        std::wstring key = rel.empty() ? fd.cFileName : rel + L"/" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            scan_mod_data(child, key, out);
        }
        else
        {
            ModOverlayFile f;
            f.key = narrow(lower_key(key));
            f.path = narrow(child);
            out->push_back(f);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

void import_zips(const std::wstring& dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(mod_join(dir, L"*.zip").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || fd.cFileName[0] == L'.')
        {
            continue;
        }
        std::wstring zip = mod_join(dir, fd.cFileName);
        if (mod_is_imported(zip, dir))
        {
            continue;
        }
        std::wstring installed;
        std::wstring err = mod_import_zip(zip, dir, true, &installed);
        if (!err.empty())
        {
            pc_log("[mods] could not import %s: %s", narrow(fd.cFileName).c_str(), narrow(err).c_str());
            continue;
        }
        mod_mark_imported(zip, dir, installed);
        pc_log("[mods] imported %s -> %s", narrow(fd.cFileName).c_str(),
               narrow(installed.substr(installed.find_last_of(L"\\/") + 1)).c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

} // namespace

void pc_mods_init()
{
    if (s_started)
    {
        return;
    }
    s_started = true;
    s_dir = resolve_mods_dir();
    pc_log("[mods] folder: %s", narrow(s_dir).c_str());
    mod_make_dirs(s_dir);
    import_zips(s_dir);

    std::vector<ModInfo> mods = mod_scan(s_dir);
    int enabled = 0;
    for (const ModInfo& m : mods)
    {
        if (!m.enabled)
        {
            continue;
        }
        if (!m.supported)
        {
            pc_log("[mods] %s needs a newer game format (format %d); skipped", m.name.c_str(), m.format);
            continue;
        }
        enabled++;
        scan_mod_data(mod_join(m.folder, L"data"), L"", &s_files);
    }
    pc_log("[mods] %d mod(s), %d on, %d file(s)", (int)mods.size(), enabled, (int)s_files.size());
}

bool pc_mods_active()
{
    pc_mods_init();
    return !s_files.empty();
}

const std::vector<ModOverlayFile>& pc_mod_overlay()
{
    pc_mods_init();
    return s_files;
}
