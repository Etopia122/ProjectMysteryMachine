// Integration tests for the game's real mod path.
//
// It links the game's own pc/src/mods.cpp and pc/src/card.cpp, so the test
// covers what a start does: find .zip files in the mods folder, import them,
// write the marker, and choose the card folder. Both cache their first result,
// so each phase runs in a child process, like the next start of the game.
#include "mod_lib.h"
#include "pc_args.h"
#include "pc_mods.h"
#include "pc_platform.h"
#include "test_zip.h"

#include <windows.h>

#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// The card API used by the write check. It matches pc/src/card.cpp.
extern "C" {
struct CARDFileInfo
{
    long chan;
    long fileNo;
    long offset;
    long length;
    unsigned short iBlock;
    unsigned short padding;
};
void CARDInit(void);
long CARDMount(long chan, void* workArea, void (*detachCallback)(long, long));
long CARDCreate(long chan, const char* fileName, unsigned long size, CARDFileInfo* info);
long CARDClose(CARDFileInfo* info);
}

namespace {

using test_zip::make_zip;

int g_failures = 0;

#define CHECK(cond)                                                                  \
    do                                                                               \
    {                                                                                \
        if (!(cond))                                                                 \
        {                                                                            \
            std::cerr << __FILE__ << ":" << __LINE__ << ": " << #cond << std::endl;  \
            ++g_failures;                                                            \
        }                                                                            \
    } while (0)

// Values the settings stubs return in a child. The parent passes them in the
// environment, so one child tries one save-root combination.
std::string g_base;
std::string g_save_setting;
std::string g_mod_sub;
int g_separate = 1;
bool g_verbose = false;

std::string env_str(const char* name)
{
    const char* value = getenv(name);
    return value ? value : "";
}

std::string read_text(const fs::path& path)
{
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

std::string trim(const std::string& text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
    {
        return "";
    }
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

struct TestDir
{
    fs::path path;
    explicit TestDir()
    {
        static int counter = 0;
        path = fs::temp_directory_path() /
               ("pmm-mod-integration-" + std::to_string((unsigned long)GetCurrentProcessId()) + "-" +
                std::to_string((unsigned long long)GetTickCount64()) + "-" + std::to_string(counter++));
        fs::create_directories(path);
    }
    ~TestDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

std::wstring exe_path()
{
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;)
    {
        DWORD size = GetModuleFileNameW(NULL, buf.data(), (DWORD)buf.size());
        if (size > 0 && size < buf.size())
        {
            return std::wstring(buf.data(), size);
        }
        if (size == 0)
        {
            throw std::runtime_error("GetModuleFileNameW failed");
        }
        buf.resize(buf.size() * 2);
    }
}

// CreateProcessW quotes both paths, unlike _wspawnl, so a folder with a space
// in its name still starts the child.
int run_child(const std::wstring& args, const fs::path& result)
{
    std::wstring exe = exe_path();
    std::wstring command = L"\"" + exe + L"\" " + args + L" \"" + result.wstring() + L"\"";
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(exe.c_str(), &command[0], NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
    {
        std::cerr << "CreateProcessW failed: " << GetLastError() << std::endl;
        return -1;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return (int)code;
}

int run_import_child(const fs::path& result) { return run_child(L"--import", result); }
int run_card_child(const fs::path& result) { return run_child(L"--card", result); }
int run_card_write_child(const wchar_t* name, const fs::path& result)
{
    return run_child(std::wstring(L"--card-write ") + name, result);
}

int run_handoff_child(const fs::path& mods, const fs::path& save, const fs::path& result)
{
    std::wstring args = L"--handoff \"" + mods.wstring() + L"\" \"" + save.wstring() + L"\"";
    return run_child(args, result);
}

void set_env(const char* name, const std::string& value) { _putenv_s(name, value.c_str()); }
void clear_env(const char* name) { _putenv_s(name, ""); }

bool same_path(const fs::path& a, const fs::path& b)
{
    std::string left = a.lexically_normal().generic_string();
    std::string right = b.lexically_normal().generic_string();
    return _stricmp(left.c_str(), right.c_str()) == 0;
}

void write_file(const fs::path& path, const std::string& text)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
}

// The real auto-import path: the game finds the zip, imports it, writes the
// marker, and skips it while the marker matches and the mod folder exists.
void test_auto_import()
{
    TestDir t;
    fs::path work = t.path / "with space";
    fs::create_directories(work);
    fs::path mods = work / "mods";
    fs::create_directories(mods);

    fs::path zip = mods / "pack.zip";
    make_zip(zip, {{"mod.ini", "[mod]\nname = Pack\nid = pack\nversion = 1.0\nformat = 1\n", true},
                   {"data/value.txt", "one", true}});

    fs::path result = work / "import.txt";
    set_env("PC_MODS_DIR", mods.string());
    set_env("TEST_BASE", work.string());
    clear_env("PC_SAVE_DIR");

    CHECK(run_import_child(result) == 0);
    std::string report = read_text(result);
    CHECK(report.find("active=1") != std::string::npos);
    CHECK(report.find("files=1") != std::string::npos);
    fs::path installed = mods / "Pack";
    CHECK(read_text(installed / "data" / "value.txt") == "one");
    CHECK(fs::exists(mods / ".zips" / "pack.zip.done"));

    // The marker makes the next start skip the zip. Change the installed file:
    // a re-import would put "one" back.
    write_file(installed / "data" / "value.txt", "kept");
    CHECK(run_import_child(result) == 0);
    CHECK(read_text(result).find("active=1") != std::string::npos);
    CHECK(read_text(installed / "data" / "value.txt") == "kept");

    // A removed mod folder means the marker is stale, so the zip imports again.
    fs::remove_all(installed);
    CHECK(run_import_child(result) == 0);
    CHECK(read_text(installed / "data" / "value.txt") == "one");

    // A changed zip imports again; make it larger so its size cannot match.
    make_zip(zip, {{"mod.ini", "[mod]\nname = Pack\nid = pack\nversion = 1.0\nformat = 1\n", false},
                   {"data/value.txt", "two", false},
                   {"data/extra.bin", std::string(4096, 'x'), false}});
    CHECK(run_import_child(result) == 0);
    CHECK(read_text(result).find("files=2") != std::string::npos);
    CHECK(read_text(installed / "data" / "value.txt") == "two");
    CHECK(fs::exists(installed / "data" / "extra.bin"));
}

// The launcher and recomplauncher.json pass --mods and --save-dir. The game's
// parser must turn them into the env vars the rest of the game reads.
void test_arg_handoff()
{
    TestDir t;
    fs::path work = t.path / "with space";
    fs::create_directories(work);
    fs::path mods = work / "handoff mods";
    fs::create_directories(mods);
    make_zip(mods / "handoff.zip",
             {{"mod.ini", "[mod]\nname = Handoff\nid = handoff\nformat = 1\n", false},
              {"data/handoff.txt", "HANDOFF", false}});
    fs::path save = work / "handoff saves";
    fs::path result = work / "handoff.txt";

    set_env("TEST_BASE", work.string());
    set_env("TEST_SEPARATE", "1");
    clear_env("TEST_SAVE_SETTING");
    clear_env("TEST_MOD_SUB");
    clear_env("PC_MODS_DIR");
    clear_env("PC_SAVE_DIR");

    // The launcher passes both switches.
    std::error_code ec;
    fs::remove(result, ec);
    CHECK(run_handoff_child(mods, save, result) == 0);
    std::string report = read_text(result);
    CHECK(report.find("files=1") != std::string::npos);
    CHECK(fs::exists(mods / "Handoff" / "data" / "handoff.txt"));
    CHECK(fs::exists(mods / ".zips" / "handoff.zip.done"));
    fs::path card = trim(report.substr(0, report.find('\n')));
    CHECK(same_path(card, save / "mods" / "cardA"));
    CHECK(fs::is_directory(card));

    // RecompLauncher passes only --mods; the saves stay under the base folder.
    fs::path base = work / "base";
    fs::create_directories(base);
    set_env("TEST_BASE", base.string());
    fs::remove(result, ec);
    CHECK(run_handoff_child(mods, fs::path("-"), result) == 0);
    report = read_text(result);
    CHECK(report.find("files=1") != std::string::npos);
    card = trim(report.substr(0, report.find('\n')));
    CHECK(same_path(card, base / "save" / "mods" / "cardA"));
    CHECK(fs::is_directory(card));
}

void make_mod(const fs::path& folder)
{
    fs::create_directories(folder / "data");
    write_file(folder / "mod.ini", "[mod]\nname = Pack\nid = pack\nversion = 1.0\nformat = 1\n");
    write_file(folder / "data" / "value.txt", "one");
}

// The real card path: pc/src/card.cpp asks pc_mods_active(), then keeps the
// modded saves in a subfolder of the save root.
void test_card_saves()
{
    TestDir t;
    fs::path work = t.path / "with space";
    fs::create_directories(work);
    fs::path base = work / "base";
    fs::create_directories(base);
    fs::path mods = work / "mods";
    make_mod(mods / "Pack");
    fs::path empty = work / "empty";
    fs::create_directories(empty);
    fs::path result = work / "card.txt";

    set_env("TEST_BASE", base.string());
    set_env("TEST_SEPARATE", "1");
    clear_env("TEST_SAVE_SETTING");
    clear_env("TEST_MOD_SUB");
    clear_env("PC_SAVE_DIR");

    auto card_dir_for = [&](const fs::path& mods_dir) {
        set_env("PC_MODS_DIR", mods_dir.string());
        CHECK(run_card_child(result) == 0);
        fs::path dir = trim(read_text(result));
        CHECK(fs::is_directory(dir));
        return dir;
    };
    auto card_write_for = [&](const fs::path& mods_dir, const wchar_t* name) {
        set_env("PC_MODS_DIR", mods_dir.string());
        CHECK(run_card_write_child(name, result) == 0);
        fs::path dir = trim(read_text(result));
        CHECK(fs::is_directory(dir));
        return dir;
    };

    // Mods on: the saves go under save/mods; mods off: under save. A real
    // card write lands in the chosen folder.
    fs::path dir = card_dir_for(mods);
    CHECK(same_path(dir, base / "save" / "mods" / "cardA"));
    fs::path written = card_write_for(mods, L"MODTEST");
    CHECK(same_path(written, base / "save" / "mods" / "cardA"));
    CHECK(fs::exists(base / "save" / "mods" / "cardA" / "MODTEST.dat"));
    CHECK(!fs::exists(base / "save" / "cardA" / "MODTEST.dat"));

    dir = card_dir_for(empty);
    CHECK(same_path(dir, base / "save" / "cardA"));
    written = card_write_for(empty, L"BASETEST");
    CHECK(same_path(written, base / "save" / "cardA"));
    CHECK(fs::exists(base / "save" / "cardA" / "BASETEST.dat"));
    CHECK(!fs::exists(base / "save" / "mods" / "cardA" / "BASETEST.dat"));

    // --save-dir / PC_SAVE_DIR wins over the setting, and a relative value
    // stays under the program folder.
    set_env("PC_SAVE_DIR", (work / "alt").string());
    dir = card_dir_for(mods);
    CHECK(same_path(dir, work / "alt" / "mods" / "cardA"));
    set_env("PC_SAVE_DIR", "runs");
    dir = card_dir_for(mods);
    CHECK(same_path(dir, base / "runs" / "mods" / "cardA"));
    clear_env("PC_SAVE_DIR");

    // [game] save_dir is the next choice.
    set_env("TEST_SAVE_SETTING", "profiles");
    dir = card_dir_for(mods);
    CHECK(same_path(dir, base / "profiles" / "mods" / "cardA"));
    clear_env("TEST_SAVE_SETTING");

    // Turning separate saves off keeps the regular card folder.
    set_env("TEST_SEPARATE", "0");
    dir = card_dir_for(mods);
    CHECK(same_path(dir, base / "save" / "cardA"));
    set_env("TEST_SEPARATE", "1");

    // A custom subfolder name comes from [game] mod_saves.
    set_env("TEST_MOD_SUB", "modded");
    dir = card_dir_for(mods);
    CHECK(same_path(dir, base / "save" / "modded" / "cardA"));
    clear_env("TEST_MOD_SUB");

    // A disabled mod changes no game files, so it does not separate saves.
    write_file(mods / "Pack" / ".disabled", "");
    dir = card_dir_for(mods);
    CHECK(same_path(dir, base / "save" / "cardA"));
}

int write_result(const char* path, const std::string& text)
{
    FILE* f = fopen(path, "wb");
    if (!f)
    {
        return 2;
    }
    fwrite(text.data(), 1, text.size(), f);
    return fclose(f) == 0 ? 0 : 2;
}

} // namespace

// ---------------------------------------------------------------- stubs
// The game platform pieces the linked sources call. The test sets the values,
// so the real mod and card code runs without SDL or the game.

extern "C" const char* pc_base_path(void)
{
    static const std::string base = [] {
        std::string path = g_base.empty() ? "." : g_base;
        if (path.back() != '\\' && path.back() != '/')
        {
            path += '\\';
        }
        return path;
    }();
    return base.c_str();
}

extern "C" const char* pc_setting_str(const char* key, const char* def)
{
    if (!strcmp(key, "game.save_dir"))
    {
        return g_save_setting.empty() ? def : g_save_setting.c_str();
    }
    if (!strcmp(key, "game.mod_saves"))
    {
        return g_mod_sub.empty() ? def : g_mod_sub.c_str();
    }
    return def;
}

extern "C" int pc_setting_int(const char* key, int def)
{
    return !strcmp(key, "game.separate_mod_saves") ? g_separate : def;
}

extern "C" void pc_mkdir(const char* path)
{
    std::error_code ec;
    fs::create_directory(fs::path(path), ec);
}

extern "C" unsigned long pc_local_seconds_since_2000(void) { return 0; }

extern "C" void pc_log(const char* fmt, ...)
{
    if (!g_verbose)
    {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

void pc_irq_post(std::function<void()> fn) { fn(); }

// ---------------------------------------------------------------- child
// A child starts fresh, the way the next start of the game does: no cached
// mods folder, no cached card folder.

int main(int argc, char** argv)
{
    g_base = env_str("TEST_BASE");
    g_save_setting = env_str("TEST_SAVE_SETTING");
    g_mod_sub = env_str("TEST_MOD_SUB");
    std::string separate = env_str("TEST_SEPARATE");
    g_separate = separate.empty() ? 1 : atoi(separate.c_str());
    g_verbose = !env_str("TEST_VERBOSE").empty();

    if (argc == 3 && !strcmp(argv[1], "--import"))
    {
        pc_mods_init();
        return write_result(argv[2], "active=" + std::to_string(pc_mods_active() ? 1 : 0) + "\nfiles=" +
                                         std::to_string(pc_mod_overlay().size()) + "\n");
    }
    if (argc == 5 && !strcmp(argv[1], "--handoff"))
    {
        char prog[] = "scooby";
        char mods_flag[] = "--mods";
        char save_flag[] = "--save-dir";
        if (!strcmp(argv[3], "-"))
        {
            char* args[] = {prog, mods_flag, argv[2], NULL};
            pc_apply_args(3, args);
        }
        else
        {
            char* args[] = {prog, mods_flag, argv[2], save_flag, argv[3], NULL};
            pc_apply_args(5, args);
        }
        pc_mods_init();
        std::string text = std::string(pc_card_save_dir()) + "\nfiles=" +
                           std::to_string(pc_mod_overlay().size()) + "\n";
        return write_result(argv[4], text);
    }
    if (argc == 4 && !strcmp(argv[1], "--card-write"))
    {
        CARDInit();
        if (CARDMount(0, NULL, NULL) < 0)
        {
            return 3;
        }
        CARDFileInfo info = {};
        if (CARDCreate(0, argv[2], 8192, &info) < 0)
        {
            return 3;
        }
        CARDClose(&info);
        return write_result(argv[3], std::string(pc_card_save_dir()) + "\n");
    }
    if (argc == 3 && !strcmp(argv[1], "--card"))
    {
        return write_result(argv[2], std::string(pc_card_save_dir()) + "\n");
    }
    if (argc != 1)
    {
        return 2;
    }

    try
    {
        test_auto_import();
        test_arg_handoff();
        test_card_saves();
    }
    catch (const std::exception& e)
    {
        std::cerr << "exception: " << e.what() << std::endl;
        return 1;
    }
    if (g_failures)
    {
        std::cerr << g_failures << " test check(s) failed" << std::endl;
        return 1;
    }
    std::cout << "mod integration tests passed\n";
    return 0;
}
