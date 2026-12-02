#pragma once

// Minimal ZIP reader for native-library archives (LWJGL 2/3.2 "natives-linux" jars).
// Stored and DEFLATE entries only, no ZIP64, no encryption. Paths are checked so
// nothing can be written outside the output folder.

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace minecpp::launcher {

struct ZipExtractResult {
    std::size_t extracted = 0;
    std::size_t skipped = 0;           // excluded, directories or unsafe names
    std::string error;                 // empty = ok
};

// Extracts every file of `zip_path` into `output_dir`. Entries whose name starts
// with one of `exclude_prefixes` (for example "META-INF/") are skipped.
// Never throws: problems are reported in `error`.
ZipExtractResult extract_zip(const std::filesystem::path& zip_path,
                             const std::filesystem::path& output_dir,
                             const std::vector<std::string>& exclude_prefixes = {});

// A zip entry name is safe when it is relative, has no "..", no backslash, no drive.
bool safe_zip_entry_name(const std::string& name);

}  // namespace minecpp::launcher
