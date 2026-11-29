#pragma once

// Minimal PNG writer (8-bit RGBA, no interlace) for screenshots.

#include <zlib.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace minecpp {

namespace detail {

inline void png_put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24U));
    out.push_back(static_cast<std::uint8_t>(value >> 16U));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
    out.push_back(static_cast<std::uint8_t>(value));
}

inline void png_chunk(std::vector<std::uint8_t>& out, const char* type, const std::vector<std::uint8_t>& body) {
    png_put32(out, static_cast<std::uint32_t>(body.size()));
    std::vector<std::uint8_t> typed(type, type + 4);
    typed.insert(typed.end(), body.begin(), body.end());
    out.insert(out.end(), typed.begin(), typed.end());
    png_put32(out, static_cast<std::uint32_t>(crc32(0L, typed.data(), static_cast<uInt>(typed.size()))));
}

}  // namespace detail

// `rgba` holds width*height*4 bytes, top row first. Set `flip_vertical` for
// data from glReadPixels (bottom row first).
inline std::vector<std::uint8_t> encode_png_rgba(int width, int height, const std::vector<std::uint8_t>& rgba,
                                                 bool flip_vertical = false) {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) throw std::runtime_error("Bad image size");
    const std::size_t row_bytes = static_cast<std::size_t>(width) * 4U;
    if (rgba.size() != row_bytes * static_cast<std::size_t>(height)) throw std::runtime_error("Image data has the wrong size");

    std::vector<std::uint8_t> raw;
    raw.reserve((row_bytes + 1U) * static_cast<std::size_t>(height));
    for (int y = 0; y < height; ++y) {
        const int source_row = flip_vertical ? height - 1 - y : y;
        raw.push_back(0);   // filter: none
        const auto begin = rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(source_row) * row_bytes);
        raw.insert(raw.end(), begin, begin + static_cast<std::ptrdiff_t>(row_bytes));
    }

    uLongf compressed_size = compressBound(static_cast<uLong>(raw.size()));
    std::vector<std::uint8_t> compressed(compressed_size);
    if (compress2(compressed.data(), &compressed_size, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK) {
        throw std::runtime_error("PNG compression failed");
    }
    compressed.resize(compressed_size);

    std::vector<std::uint8_t> out{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<std::uint8_t> header;
    detail::png_put32(header, static_cast<std::uint32_t>(width));
    detail::png_put32(header, static_cast<std::uint32_t>(height));
    header.push_back(8);   // bit depth
    header.push_back(6);   // colour type RGBA
    header.push_back(0);
    header.push_back(0);
    header.push_back(0);
    detail::png_chunk(out, "IHDR", header);
    detail::png_chunk(out, "IDAT", compressed);
    detail::png_chunk(out, "IEND", {});
    return out;
}

inline void write_png_file(const std::filesystem::path& path, int width, int height,
                           const std::vector<std::uint8_t>& rgba, bool flip_vertical = false) {
    const std::vector<std::uint8_t> bytes = encode_png_rgba(width, height, rgba, flip_vertical);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) throw std::runtime_error("Cannot write " + path.string());
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) throw std::runtime_error("Failed writing " + path.string());
}

}  // namespace minecpp
