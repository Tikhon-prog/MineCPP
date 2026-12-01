#pragma once

// Installing a vanilla Minecraft version from Mojang's servers into a normal
// .minecraft folder: version manifest, version JSON, client jar, libraries, asset
// index, asset objects and the logging config. The planning is pure (testable
// without a network); the actual transfer goes through a `Fetcher` callback, and
// the real one runs `curl` (no shell, https only, hosts on an allow list).
// Every file is checked against the SHA-1 Mojang publishes.
//
// Not included: the Java runtime itself (a system Java is needed), mod loaders,
// sign-in.

#include "json.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace minecpp::launcher {

inline constexpr const char* kVersionManifestUrl = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
inline constexpr const char* kAssetServer = "https://resources.download.minecraft.net/";
// Mojang's list of Java runtimes per platform (the address is written from memory).
inline constexpr const char* kRuntimeIndexUrl =
    "https://launchermeta.mojang.com/v1/products/java-runtime/2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json";

struct DownloadItem {
    std::string url;
    std::filesystem::path path;   // relative to the minecraft folder
    std::string sha1;             // hex, may be empty (then only the size is checked)
    std::uint64_t size = 0;       // 0 = unknown
};

// https only, a Mojang / Minecraft host from the allow list, no credentials, port or spaces.
bool allowed_download_url(std::string_view url);

// Relative, no "..", no drive letters or leading separators, no empty parts.
bool safe_relative_path(const std::string& path);

struct ManifestEntry {
    std::string id;
    std::string type;   // release, snapshot, old_beta, old_alpha
    std::string url;
    std::string sha1;
};

struct VersionManifest {
    std::string latest_release;
    std::string latest_snapshot;
    std::vector<ManifestEntry> versions;   // newest first, as published
};

VersionManifest parse_version_manifest(const Json& manifest);

// "latest" or "release" -> newest release, "snapshot" -> newest snapshot, else the id itself.
// Returns nullptr when the version does not exist.
const ManifestEntry* resolve_version(const VersionManifest& manifest, const std::string& wanted);

// Client jar, libraries that apply to this OS, asset index and logging config of a version file.
// Items with an unsafe path or a URL off the allow list are skipped.
std::vector<DownloadItem> plan_version_downloads(const Json& version, const std::string& version_id,
                                                 const std::string& os_name, bool is_64bit);

// One item per asset object of an asset index file (assets/objects/<xx>/<hash>).
std::vector<DownloadItem> plan_asset_downloads(const Json& asset_index);

// Mojang's platform key for the Java runtime list: "linux", "windows-x64", "mac-os", "mac-os-arm64".
// Empty when Mojang ships no runtime for this system (then a system Java is needed).
std::string runtime_platform(const std::string& os_name, bool is_64bit, bool arm);

// The manifest of one runtime component (e.g. "java-runtime-delta") for a platform, from the list.
// False when it is not there. The item's path is inside minecpp-cache/.
bool find_runtime_manifest(const Json& runtime_index, const std::string& platform, const std::string& component,
                           DownloadItem& manifest);

struct RuntimeFile {
    DownloadItem item;
    bool executable = false;
};

// Files of a runtime manifest (directories and links are not listed), placed where the launcher
// looks for them: runtime/<component>/<platform>/<component>/<file>.
std::vector<RuntimeFile> plan_runtime_files(const Json& manifest, const std::string& component, const std::string& platform);

// The items that are missing or differ from the expected size / hash.
std::vector<DownloadItem> items_to_fetch(const std::filesystem::path& minecraft_dir, const std::vector<DownloadItem>& items,
                                         bool check_hash);

// Downloads `url` to `destination` (the parent folder exists). Returns false and sets `error` on failure.
// Must be safe to call from several threads.
using Fetcher = std::function<bool(const std::string& url, const std::filesystem::path& destination, std::string& error)>;

// The real transfer: runs curl without a shell. Fails with a clear message when curl is missing.
bool curl_fetch(const std::string& url, const std::filesystem::path& destination, std::string& error);

// True when this program was built for an ARM processor.
constexpr bool host_is_arm() {
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
    return true;
#else
    return false;
#endif
}

struct InstallProgress {
    std::size_t done = 0;
    std::size_t total = 0;
    std::string current;   // relative path of the file just finished
};

struct InstallOptions {
    std::filesystem::path minecraft_dir;
    std::string os_name;            // empty = this machine
    bool is_64bit = true;
    bool is_arm = host_is_arm();
    int threads = 8;
    bool check_existing_hashes = false;   // re-hash files that are already there
    bool with_java = true;                // also fetch the Java runtime the version asks for
    std::function<void(const InstallProgress&)> progress;
};

struct InstallResult {
    bool ok = false;
    std::string version_id;         // the resolved id
    std::size_t downloaded = 0;
    std::size_t already_present = 0;
    std::vector<std::string> errors;
    std::vector<std::string> notes;   // not fatal, e.g. "no Java runtime for this system"
};

// Installs `wanted` ("latest", "snapshot" or an id). Never throws for network problems: see `errors`.
InstallResult install_version(const Fetcher& fetch, const std::string& wanted, const InstallOptions& options);

}  // namespace minecpp::launcher
