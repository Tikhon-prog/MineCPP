#include "zip_extract.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>

#include <zlib.h>

namespace minecpp::launcher {
namespace fs = std::filesystem;
namespace {

constexpr std::uint64_t kMaxZipBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t kMaxEntryBytes = 256U * 1024U * 1024U;

std::uint16_t rd16(const std::vector<std::uint8_t>& d, std::size_t p) {
    return static_cast<std::uint16_t>(d[p] | (d[p + 1] << 8));
}

std::uint32_t rd32(const std::vector<std::uint8_t>& d, std::size_t p) {
    return static_cast<std::uint32_t>(d[p]) | (static_cast<std::uint32_t>(d[p + 1]) << 8U) |
           (static_cast<std::uint32_t>(d[p + 2]) << 16U) | (static_cast<std::uint32_t>(d[p + 3]) << 24U);
}

bool inflate_raw(const std::uint8_t* in, std::size_t in_size, std::vector<std::uint8_t>& out) {
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return false;
    stream.next_in = const_cast<Bytef*>(in);
    stream.avail_in = static_cast<uInt>(in_size);
    stream.next_out = out.data();
    stream.avail_out = static_cast<uInt>(out.size());
    const int result = inflate(&stream, Z_FINISH);
    const bool ok = result == Z_STREAM_END && stream.total_out == out.size();
    inflateEnd(&stream);
    return ok;
}

}  // namespace

bool safe_zip_entry_name(const std::string& name) {
    if (name.empty() || name.front() == '/' || name.find('\\') != std::string::npos) return false;
    if (name.size() >= 2 && name[1] == ':') return false;
    if (name.find('\0') != std::string::npos) return false;
    std::size_t begin = 0;
    while (begin <= name.size()) {
        std::size_t end = name.find('/', begin);
        if (end == std::string::npos) end = name.size();
        if (name.compare(begin, end - begin, "..") == 0) return false;
        begin = end + 1;
    }
    return true;
}

ZipExtractResult extract_zip(const fs::path& zip_path, const fs::path& output_dir,
                             const std::vector<std::string>& exclude_prefixes) {
    ZipExtractResult result;
    std::error_code ec;
    const std::uint64_t size = fs::file_size(zip_path, ec);
    if (ec) {
        result.error = "cannot open " + zip_path.string();
        return result;
    }
    if (size < 22 || size > kMaxZipBytes) {
        result.error = "not a usable zip file: " + zip_path.string();
        return result;
    }
    std::ifstream file(zip_path, std::ios::binary);
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.size() != size) {
        result.error = "cannot read " + zip_path.string();
        return result;
    }

    // End of central directory: last 22 + comment bytes.
    std::size_t eocd = std::string::npos;
    for (std::size_t i = data.size() - 22;; --i) {
        if (rd32(data, i) == 0x06054b50U && i + 22 + rd16(data, i + 20) == data.size()) {
            eocd = i;
            break;
        }
        if (i == 0) break;
    }
    if (eocd == std::string::npos) {
        result.error = "zip has no central directory";
        return result;
    }
    const std::uint16_t entries = rd16(data, eocd + 10);
    std::size_t cursor = rd32(data, eocd + 16);

    for (std::uint16_t n = 0; n < entries; ++n) {
        if (cursor + 46 > data.size() || rd32(data, cursor) != 0x02014b50U) {
            result.error = "damaged central directory";
            return result;
        }
        const std::uint16_t flags = rd16(data, cursor + 8);
        const std::uint16_t method = rd16(data, cursor + 10);
        const std::uint32_t packed = rd32(data, cursor + 20);
        const std::uint32_t unpacked = rd32(data, cursor + 24);
        const std::uint16_t name_len = rd16(data, cursor + 28);
        const std::uint16_t extra_len = rd16(data, cursor + 30);
        const std::uint16_t comment_len = rd16(data, cursor + 32);
        const std::uint32_t local = rd32(data, cursor + 42);
        if (cursor + 46 + name_len > data.size()) {
            result.error = "damaged central directory";
            return result;
        }
        const std::string name(reinterpret_cast<const char*>(data.data() + cursor + 46), name_len);
        cursor += 46U + name_len + extra_len + comment_len;

        bool skip = name.empty() || name.back() == '/' || !safe_zip_entry_name(name);
        for (const std::string& prefix : exclude_prefixes) {
            if (!prefix.empty() && name.compare(0, prefix.size(), prefix) == 0) skip = true;
        }
        if (skip) {
            ++result.skipped;
            continue;
        }
        if ((flags & 1U) != 0 || (method != 0 && method != 8) || unpacked > kMaxEntryBytes) {
            result.error = "unsupported zip entry: " + name;
            return result;
        }
        if (static_cast<std::uint64_t>(local) + 30 > data.size() || rd32(data, local) != 0x04034b50U) {
            result.error = "damaged local header: " + name;
            return result;
        }
        const std::size_t body = static_cast<std::size_t>(local) + 30U + rd16(data, local + 26) + rd16(data, local + 28);
        if (static_cast<std::uint64_t>(body) + packed > data.size()) {
            result.error = "truncated entry: " + name;
            return result;
        }
        std::vector<std::uint8_t> content(unpacked);
        if (method == 0) {
            if (packed != unpacked) {
                result.error = "damaged entry: " + name;
                return result;
            }
            content.assign(data.begin() + static_cast<std::ptrdiff_t>(body),
                           data.begin() + static_cast<std::ptrdiff_t>(body + packed));
        } else if (!inflate_raw(data.data() + body, packed, content)) {
            result.error = "corrupt entry: " + name;
            return result;
        }
        const fs::path target = output_dir / fs::path(name);
        fs::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) {
            result.error = "cannot write " + target.string();
            return result;
        }
        if (!content.empty()) out.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
        if (!out) {
            result.error = "cannot write " + target.string();
            return result;
        }
        ++result.extracted;
    }
    return result;
}

}  // namespace minecpp::launcher
