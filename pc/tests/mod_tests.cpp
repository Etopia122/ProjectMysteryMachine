// Focused tests for the shared mod code. No game, SDL or disc data needed.
#include "mod_lib.h"
#include "test_zip.h"

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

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

using test_zip::Entry;
using test_zip::make_zip;

std::string read_text(const fs::path& path)
{
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

struct TestDir
{
    fs::path path;
    explicit TestDir(const fs::path& base = fs::temp_directory_path())
    {
        static int counter = 0;
        path = base /
               ("pmm-mod-tests-" + std::to_string((unsigned long)GetCurrentProcessId()) + "-" +
                std::to_string((unsigned long long)GetTickCount64()) + "-" + std::to_string(counter++));
        fs::create_directories(path);
    }
    ~TestDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

std::wstring import_zip(const fs::path& zip, const fs::path& mods, fs::path* out)
{
    std::wstring installed;
    std::wstring err = mod_import_zip(zip.wstring(), mods.wstring(), true, &installed);
    if (out)
    {
        *out = fs::path(installed);
    }
    return err;
}

void test_current_and_wrapped()
{
    TestDir t;
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);

    fs::path zip = t.path / "current.zip";
    make_zip(zip, {{"mod.ini",
                    "[mod]\nname = Current\nid = current\nversion = 1.0\nformat = 1\n", true},
                   {"data/boot.HIP", "BOOT", true}});
    fs::path out;
    std::wstring err = import_zip(zip, mods, &out);
    CHECK(err.empty());
    CHECK(out.filename() == L"Current");
    CHECK(read_text(out / "mod.ini").find("id = current") != std::string::npos);
    CHECK(fs::exists(out / "data" / "boot.HIP"));
    CHECK(read_text(out / "data" / "boot.HIP") == "BOOT");

    fs::path wrapped = t.path / "wrapped.zip";
    make_zip(wrapped, {{"Wrap/mod.ini", "[mod]\nname = Wrapped Current\nid = wrapped\nformat = 1\n", true},
                       {"Wrap/data/sd2.ini", "SD2", true}});
    fs::path wrapped_out;
    err = import_zip(wrapped, mods, &wrapped_out);
    CHECK(err.empty());
    CHECK(wrapped_out.filename() == L"Wrapped Current");
    CHECK(read_text(wrapped_out / "mod.ini").find("id = wrapped") != std::string::npos);
    CHECK(read_text(wrapped_out / "data" / "sd2.ini") == "SD2");
    CHECK(!fs::exists(wrapped_out / "data" / "Wrap"));
}

void test_legacy_layouts()
{
    TestDir t;
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);

    fs::path files = t.path / "files.zip";
    make_zip(files, {{"files/sd2.ini", "SD2", false},
                     {"files/H0/h001.HIP", "LEVEL", false},
                     {"readme.txt", "notes", false}});
    fs::path out;
    CHECK(import_zip(files, mods, &out).empty());
    CHECK(fs::exists(out / "data" / "sd2.ini"));
    CHECK(fs::exists(out / "data" / "H0" / "h001.HIP"));
    CHECK(!fs::exists(out / "data" / "readme.txt"));

    fs::path wrapped_files = t.path / "wrapped-files.zip";
    make_zip(wrapped_files, {{"Wrap/files/sd2.ini", "SD2", false},
                             {"Wrap/files/H0/h001.HIP", "LEVEL", false}});
    fs::path wrapped_out;
    CHECK(import_zip(wrapped_files, mods, &wrapped_out).empty());
    CHECK(fs::exists(wrapped_out / "data" / "H0" / "h001.HIP"));
    CHECK(!fs::exists(wrapped_out / "data" / "files"));

    fs::path disc = t.path / "disc.zip";
    make_zip(disc, {{"sd2.ini", "SD2", false}, {"H0/h001.HIP", "LEVEL", false}});
    fs::path disc_out;
    CHECK(import_zip(disc, mods, &disc_out).empty());
    CHECK(fs::exists(disc_out / "data" / "sd2.ini"));
    CHECK(fs::exists(disc_out / "data" / "H0" / "h001.HIP"));

    fs::path level = t.path / "level.zip";
    make_zip(level, {{"H0/h001.HIP", "LEVEL", false}});
    fs::path level_out;
    CHECK(import_zip(level, mods, &level_out).empty());
    CHECK(fs::exists(level_out / "data" / "H0" / "h001.HIP"));
}

void test_rejections()
{
    TestDir t;
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);

    fs::path unsafe = t.path / "unsafe.zip";
    make_zip(unsafe, {{"data/boot.HIP", "BOOT", false}, {"data/../evil.txt", "BAD", false}});
    std::wstring err = import_zip(unsafe, mods, nullptr);
    CHECK(err.find(L"unsafe path") != std::wstring::npos);
    CHECK(fs::is_empty(mods));

    fs::path multi = t.path / "multi.zip";
    make_zip(multi, {{"A/files/a.txt", "A", false}, {"B/files/b.txt", "B", false}});
    err = import_zip(multi, mods, nullptr);
    CHECK(err.find(L"more than one mod folder") != std::wstring::npos);
    CHECK(fs::is_empty(mods));

    fs::path newer = t.path / "newer.zip";
    make_zip(newer, {{"mod.ini", "[mod]\nname = Newer\nformat = 2\n", false},
                     {"data/boot.HIP", "BOOT", false}});
    err = import_zip(newer, mods, nullptr);
    CHECK(err.find(L"newer version") != std::wstring::npos);
    CHECK(fs::is_empty(mods));
}

void test_crc_failure()
{
    TestDir t;
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);
    fs::path zip = t.path / "crc.zip";
    make_zip(zip, {{"mod.ini", "[mod]\nname = CRC\nformat = 1\n", false},
                    {"data/boot.HIP", "CRC-ME", false}});

    std::string bytes;
    {
        std::ifstream in(zip, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    size_t at = bytes.find("CRC-ME");
    CHECK(at != std::string::npos);
    if (at != std::string::npos)
    {
        bytes[at] = 'X';
        std::ofstream out(zip, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), (std::streamsize)bytes.size());
    }
    std::wstring err = import_zip(zip, mods, nullptr);
    CHECK(err.find(L"checksum") != std::wstring::npos);
    CHECK(fs::is_empty(mods));
}

void test_update_and_scan()
{
    TestDir t;
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);

    fs::path one = t.path / "one.zip";
    make_zip(one, {{"mod.ini", "[mod]\nname = Update\nid = update\nformat = 1\n", false},
                   {"data/value.txt", "one", false}});
    fs::path first;
    CHECK(import_zip(one, mods, &first).empty());
    CHECK(mod_set_enabled(first.wstring(), false));
    CHECK(fs::exists(first / ".disabled"));

    fs::path two = t.path / "two.zip";
    make_zip(two, {{"mod.ini", "[mod]\nname = Update\nid = update\nformat = 1\n", false},
                   {"data/value.txt", "two", false}});
    fs::path second;
    CHECK(import_zip(two, mods, &second).empty());
    CHECK(first == second);
    CHECK(fs::exists(first / ".disabled"));
    CHECK(read_text(first / "data" / "value.txt") == "two");

    fs::path alpha = t.path / "alpha.zip";
    fs::path beta = t.path / "beta.zip";
    make_zip(alpha, {{"mod.ini", "[mod]\nname = Alpha\nformat = 1\n", false}, {"data/a", "a", false}});
    make_zip(beta, {{"mod.ini", "[mod]\nname = Beta\nformat = 1\n", false}, {"data/b", "b", false}});
    CHECK(import_zip(alpha, mods, nullptr).empty());
    CHECK(import_zip(beta, mods, nullptr).empty());
    std::vector<ModInfo> list = mod_scan(mods.wstring());
    CHECK(list.size() == 3);
    CHECK(list[0].name == "Alpha");
    CHECK(list[1].name == "Beta");
    CHECK(list[2].name == "Update");
    CHECK(!list[2].enabled);
}

void test_marker_lifecycle()
{
    TestDir t;
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);

    fs::path zip = mods / "marker.zip";
    make_zip(zip, {{"mod.ini", "[mod]\nname = Marker\nid = marker\nformat = 1\n", false},
                   {"data/boot.HIP", "BOOT", false}});
    CHECK(!mod_is_imported(zip.wstring(), mods.wstring()));
    fs::path out;
    CHECK(import_zip(zip, mods, &out).empty());
    CHECK(mod_mark_imported(zip.wstring(), mods.wstring(), out.wstring()));
    CHECK(mod_is_imported(zip.wstring(), mods.wstring()));

    CHECK(mod_remove(out.wstring()));
    CHECK(!mod_is_imported(zip.wstring(), mods.wstring()));

    CHECK(import_zip(zip, mods, &out).empty());
    CHECK(mod_mark_imported(zip.wstring(), mods.wstring(), out.wstring()));
    make_zip(zip, {{"mod.ini", "[mod]\nname = Marker\nid = marker\nformat = 1\n", false},
                   {"data/boot.HIP", "BOOT2", false}});
    CHECK(!mod_is_imported(zip.wstring(), mods.wstring()));

    fs::path outside = t.path / "outside.zip";
    make_zip(outside, {{"data/boot.HIP", "BOOT", false}});
    CHECK(!mod_mark_imported(outside.wstring(), mods.wstring(), out.wstring()));
    CHECK(!fs::exists(mods / ".zips" / "outside.zip.done"));

    CHECK(import_zip(zip, mods, &out).empty());
    fs::path marker = mods / ".zips" / "marker.zip.done";
    {
        std::ofstream f(marker, std::ios::binary | std::ios::trunc);
        f << "0 0\n";
    }
    CHECK(!mod_is_imported(zip.wstring(), mods.wstring()));
}

void test_relative_marker()
{
    // Keep the fixture under the test's current folder so the zip argument can
    // stay relative even when the system temp folder is on another drive.
    TestDir t(fs::current_path());
    fs::path mods = t.path / "mods";
    fs::create_directories(mods);
    fs::path zip = mods / "rel.zip";
    make_zip(zip, {{"mod.ini", "[mod]\nname = Relative\nformat = 1\n", false},
                    {"data/boot.HIP", "BOOT", false}});
    fs::path out;
    CHECK(import_zip(zip, mods, &out).empty());
    fs::path relative = t.path.filename() / "mods" / "rel.zip";
    CHECK(mod_mark_imported(relative.wstring(), mods.wstring(), out.wstring()));
    CHECK(mod_is_imported(relative.wstring(), mods.wstring()));
}

void test_save_root()
{
    CHECK(mod_save_root("save", true, true, "mods") == "save/mods");
    CHECK(mod_save_root("save/", true, true, "mods") == "save/mods");
    CHECK(mod_save_root("C:/Saves/", true, true, "profile") == "C:/Saves/profile");
    CHECK(mod_save_root("save", false, true, "mods") == "save");
    CHECK(mod_save_root("save", true, false, "mods") == "save");
    CHECK(mod_save_root("save", true, true, "") == "save");
    CHECK(mod_save_root("save", true, true, "/mods/") == "save/mods");
    CHECK(mod_save_root("C:/", true, true, "mods") == "C:/mods");
    CHECK(mod_save_root("C:\\", true, true, "mods") == "C:\\mods");
    CHECK(mod_save_root("C:/", false, true, "mods") == "C:/");
}

} // namespace

int main()
{
    try
    {
        test_current_and_wrapped();
        test_legacy_layouts();
        test_rejections();
        test_crc_failure();
        test_update_and_scan();
        test_marker_lifecycle();
        test_relative_marker();
        test_save_root();
    }
    catch (const std::exception& e)
    {
        std::cerr << "exception: " << e.what() << std::endl;
        return 1;
    }
    if (g_failures)
    {
        std::cerr << g_failures << " test check(s) failed";
        return 1;
    }
    std::cout << "mod tests passed\n";
    return 0;
}
