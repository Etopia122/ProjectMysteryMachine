// Mod folder and zip handling shared by the launcher and the game.
//
// A mod is a folder with mod.ini ([mod] name, version, author, description,
// id) and a data/ tree that mirrors the extracted disc. A .zip with the same
// shape is imported into the mods folder. Both programs use the same importer
// and the same folder rules, so a mod installed by either one is found by the
// other.
//
// Windows only (wide file APIs), no SDL: the launcher links this too.
#ifndef PC_MOD_LIB_H
#define PC_MOD_LIB_H

#include <string>
#include <vector>

struct ModInfo
{
    std::wstring folder; // full path of the mod's folder
    std::string name;    // mod.ini name, or the folder name when it has none
    std::string version;
    std::string author;
    std::string description;
    std::string id;      // optional stable id, for replacing an installed mod
    int files = 0;       // files under data/
    int format = 1;      // mod.ini format this game understands
    bool supported = true; // false when the manifest asks for a newer format
    bool enabled = true; // no .disabled marker
};

// Mods in mods_dir, sorted by folder name (the load order: later wins).
// Folders without mod.ini count as a mod too, named after the folder.
std::vector<ModInfo> mod_scan(const std::wstring& mods_dir);

// Reads mod.ini in folder. False when it is missing; info still gets the
// folder name and file count.
bool mod_read_manifest(const std::wstring& folder, ModInfo* info);

// Turns a mod name into a folder name that Windows accepts. Never empty.
std::wstring mod_folder_name(const std::string& name);

// Imports zip into mods_dir: mod.ini at the top, game files under data/. The
// zip is left alone. Returns an error for the player, or "" on success and
// *out_folder gets the installed folder. With replace, an installed mod with
// the same id (or the same name when it has no id) is updated in place and
// keeps its on/off state; without it, that is an error.
std::wstring mod_import_zip(const std::wstring& zip, const std::wstring& mods_dir, bool replace,
                            std::wstring* out_folder);

// Creates or removes the .disabled marker. False when the change failed.
bool mod_set_enabled(const std::wstring& folder, bool enabled);

// Deletes a mod folder and everything in it. False when something remains.
bool mod_remove(const std::wstring& folder);

// True when path is a folder.
bool mod_dir_exists(const std::wstring& path);

// Makes path and its parents. True when it exists afterwards.
bool mod_make_dirs(const std::wstring& path);

// Joins a folder and a relative path with one backslash.
std::wstring mod_join(const std::wstring& dir, const std::wstring& name);

// Records that zip (directly inside mods_dir) was unpacked into installed, in
// mods_dir/.zips/<zip name>.done. False when zip is not in mods_dir or the
// marker cannot be written.
bool mod_mark_imported(const std::wstring& zip, const std::wstring& mods_dir,
                       const std::wstring& installed);

// True when the marker matches zip's size and write time and the installed
// folder still exists. A removed mod folder therefore imports its zip again.
bool mod_is_imported(const std::wstring& zip, const std::wstring& mods_dir);

// The save root for a run. With mods active and separate saves on, appends sub
// (for example "mods"); an empty sub keeps the root. Trailing slashes and
// doubled separators are removed.
std::string mod_save_root(const std::string& root, bool mods_active, bool separate,
                          const std::string& sub);

#endif // PC_MOD_LIB_H
