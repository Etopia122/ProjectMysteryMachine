// Minimal zip writer for the mod tests. It makes stored and raw-deflated
// entries, the two methods the importer supports, so a test needs no zip tool.
#ifndef PC_TESTS_TEST_ZIP_H
#define PC_TESTS_TEST_ZIP_H

#include <zlib.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_zip {

struct Entry
{
    std::string name;
    std::string data;
    bool deflate = false;
};

namespace detail {

inline void put16(std::ofstream& f, uint16_t v)
{
    char b[2] = {(char)(v & 0xff), (char)((v >> 8) & 0xff)};
    f.write(b, 2);
}

inline void put32(std::ofstream& f, uint32_t v)
{
    char b[4] = {(char)(v & 0xff), (char)((v >> 8) & 0xff), (char)((v >> 16) & 0xff),
                 (char)((v >> 24) & 0xff)};
    f.write(b, 4);
}

inline std::vector<unsigned char> deflate_raw(const std::string& data)
{
    z_stream z = {};
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
                     Z_DEFAULT_STRATEGY) != Z_OK)
    {
        throw std::runtime_error("deflateInit2 failed");
    }
    z.next_in = (Bytef*)data.data();
    z.avail_in = (uInt)data.size();
    std::vector<unsigned char> out(deflateBound(&z, (uLong)data.size()) + 16);
    z.next_out = out.data();
    z.avail_out = (uInt)out.size();
    int result = deflate(&z, Z_FINISH);
    size_t size = z.total_out;
    deflateEnd(&z);
    if (result != Z_STREAM_END)
    {
        throw std::runtime_error("deflate failed");
    }
    out.resize(size);
    return out;
}

struct Central
{
    std::string name;
    uint32_t crc = 0;
    uint32_t compressed = 0;
    uint32_t original = 0;
    uint32_t offset = 0;
    uint16_t method = 0;
};

} // namespace detail

inline void make_zip(const std::filesystem::path& path, const std::vector<Entry>& entries)
{
    std::ofstream f(path, std::ios::binary);
    if (!f)
    {
        throw std::runtime_error("cannot write " + path.string());
    }
    std::vector<detail::Central> central;
    uint32_t offset = 0;
    for (const Entry& e : entries)
    {
        std::vector<unsigned char> stored;
        const void* body = e.data.data();
        uint32_t body_size = (uint32_t)e.data.size();
        if (e.deflate)
        {
            stored = detail::deflate_raw(e.data);
            body = stored.data();
            body_size = (uint32_t)stored.size();
        }
        uint32_t crc = (uint32_t)crc32(0L, (const Bytef*)e.data.data(), (uInt)e.data.size());
        uint16_t method = e.deflate ? 8 : 0;
        const uint16_t time = 0;
        const uint16_t date = 0x5021; // 2020-01-01
        detail::put32(f, 0x04034b50);
        detail::put16(f, 20);
        detail::put16(f, 0);
        detail::put16(f, method);
        detail::put16(f, time);
        detail::put16(f, date);
        detail::put32(f, crc);
        detail::put32(f, body_size);
        detail::put32(f, (uint32_t)e.data.size());
        detail::put16(f, (uint16_t)e.name.size());
        detail::put16(f, 0);
        f.write(e.name.data(), (std::streamsize)e.name.size());
        f.write((const char*)body, (std::streamsize)body_size);
        detail::Central c;
        c.name = e.name;
        c.crc = crc;
        c.compressed = body_size;
        c.original = (uint32_t)e.data.size();
        c.offset = offset;
        c.method = method;
        central.push_back(c);
        offset += 30 + (uint32_t)e.name.size() + body_size;
    }
    uint32_t cd_start = offset;
    for (const detail::Central& c : central)
    {
        detail::put32(f, 0x02014b50);
        detail::put16(f, 20);
        detail::put16(f, 20);
        detail::put16(f, 0);
        detail::put16(f, c.method);
        detail::put16(f, 0);
        detail::put16(f, 0x5021);
        detail::put32(f, c.crc);
        detail::put32(f, c.compressed);
        detail::put32(f, c.original);
        detail::put16(f, (uint16_t)c.name.size());
        detail::put16(f, 0);
        detail::put16(f, 0);
        detail::put16(f, 0);
        detail::put16(f, 0);
        detail::put32(f, 0);
        detail::put32(f, c.offset);
        f.write(c.name.data(), (std::streamsize)c.name.size());
        offset += 46 + (uint32_t)c.name.size();
    }
    detail::put32(f, 0x06054b50);
    detail::put16(f, 0);
    detail::put16(f, 0);
    detail::put16(f, (uint16_t)central.size());
    detail::put16(f, (uint16_t)central.size());
    detail::put32(f, offset - cd_start);
    detail::put32(f, cd_start);
    detail::put16(f, 0);
}

} // namespace test_zip

#endif // PC_TESTS_TEST_ZIP_H
