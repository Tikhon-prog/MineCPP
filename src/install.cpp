#include "install.hpp"

#include "launch.hpp"
#include "sha1.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <process.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace minecpp::launcher {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kAllowedHosts[] = {
    "piston-meta.mojang.com", "piston-data.mojang.com",  "launchermeta.mojang.com",
    "launcher.mojang.com",    "libraries.minecraft.net", "resources.download.minecraft.net",
};

std::uint64_t json_size(const Json& value) {
    return value.is_number() && value.number > 0.0 ? static_cast<std::uint64_t>(value.number) : 0U;
}

bool is_hex_hash(const std::string& text) {
    if (text.size() != 40) return false;
    return std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string read_text_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool file_matches(const fs::path& path, const DownloadItem& item, bool check_hash) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return false;
    if (item.size > 0 && fs::file_size(path, error) != item.size) return false;
    if (check_hash && !item.sha1.empty() && sha1_file_hex(path) != item.sha1) return false;
    return true;
}

}  // namespace

bool allowed_download_url(std::string_view url) {
    constexpr std::string_view kPrefix = "https://";
    if (url.substr(0, kPrefix.size()) != kPrefix) return false;
    for (const char c : url) {
        const auto u = static_cast<unsigned char>(c);
        if (u <= 0x20 || u == 0x7F || c == '\\') return false;
    }
    const std::string_view rest = url.substr(kPrefix.size());
    const std::size_t host_end = rest.find_first_of("/?#");
    const std::string_view host = host_end == std::string_view::npos ? rest : rest.substr(0, host_end);
    if (host.find('@') != std::string_view::npos || host.find(':') != std::string_view::npos) return false;
    return std::find(std::begin(kAllowedHosts), std::end(kAllowedHosts), host) != std::end(kAllowedHosts);
}

bool safe_relative_path(const std::string& path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\') return false;
    if (path.find(':') != std::string::npos || path.find('\\') != std::string::npos) return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

VersionManifest parse_version_manifest(const Json& manifest) {
    VersionManifest result;
    result.latest_release = manifest["latest"]["release"].as_string();
    result.latest_snapshot = manifest["latest"]["snapshot"].as_string();
    const Json& versions = manifest["versions"];
    if (!versions.is_array()) return result;
    for (const Json& entry : versions.items) {
        ManifestEntry e;
        e.id = entry["id"].as_string();
        e.type = entry["type"].as_string();
        e.url = entry["url"].as_string();
        e.sha1 = entry["sha1"].as_string();
        if (!e.id.empty() && !e.url.empty()) result.versions.push_back(std::move(e));
    }
    return result;
}

const ManifestEntry* resolve_version(const VersionManifest& manifest, const std::string& wanted) {
    std::string id = wanted;
    if (wanted == "latest" || wanted == "release") id = manifest.latest_release;
    else if (wanted == "snapshot") id = manifest.latest_snapshot;
    for (const ManifestEntry& entry : manifest.versions) {
        if (entry.id == id) return &entry;
    }
    return nullptr;
}

std::vector<DownloadItem> plan_version_downloads(const Json& version, const std::string& version_id,
                                                 const std::string& os_name, bool is_64bit) {
    std::vector<DownloadItem> items;
    std::set<std::string> seen;
    auto add = [&](const std::string& url, const std::string& relative, const std::string& sha1, std::uint64_t size) {
        if (!allowed_download_url(url) || !safe_relative_path(relative)) return;
        if (!seen.insert(relative).second) return;
        items.push_back({url, fs::path(relative), sha1, size});
    };

    if (safe_version_id(version_id)) {
        const Json& client = version["downloads"]["client"];
        if (client.is_object()) {
            add(client["url"].as_string(), "versions/" + version_id + "/" + version_id + ".jar", client["sha1"].as_string(),
                json_size(client["size"]));
        }
    }

    const Json& libraries = version["libraries"];
    if (libraries.is_array()) {
        for (const Json& lib : libraries.items) {
            if (const Json* rules = lib.find("rules"); rules != nullptr && !rules_allow(*rules, os_name, is_64bit, false)) continue;
            const Json& artifact = lib["downloads"]["artifact"];
            if (artifact.is_object()) {
                std::string path = artifact["path"].as_string();
                if (path.empty()) path = library_relative_path(lib["name"].as_string());
                add(artifact["url"].as_string(), "libraries/" + path, artifact["sha1"].as_string(), json_size(artifact["size"]));
            }
            // Older versions ship natives as separate "classifier" archives.
            std::string classifier = lib["natives"][os_name].as_string();
            const std::size_t arch = classifier.find("${arch}");
            if (arch != std::string::npos) classifier.replace(arch, 7, is_64bit ? "64" : "32");
            if (!classifier.empty()) {
                const Json& native = lib["downloads"]["classifiers"][classifier];
                if (native.is_object()) {
                    add(native["url"].as_string(), "libraries/" + native["path"].as_string(), native["sha1"].as_string(),
                        json_size(native["size"]));
                }
            }
        }
    }

    const Json& index = version["assetIndex"];
    if (index.is_object() && safe_version_id(index["id"].as_string())) {
        add(index["url"].as_string(), "assets/indexes/" + index["id"].as_string() + ".json", index["sha1"].as_string(),
            json_size(index["size"]));
    }
    const Json& logging = version["logging"]["client"]["file"];
    if (logging.is_object() && safe_version_id(logging["id"].as_string())) {
        add(logging["url"].as_string(), "assets/log_configs/" + logging["id"].as_string(), logging["sha1"].as_string(),
            json_size(logging["size"]));
    }
    return items;
}

std::vector<DownloadItem> plan_asset_downloads(const Json& asset_index) {
    std::vector<DownloadItem> items;
    const Json& objects = asset_index["objects"];
    if (!objects.is_object()) return items;
    std::set<std::string> seen;
    for (const Json& object : objects.items) {
        const std::string hash = object["hash"].as_string();
        if (!is_hex_hash(hash) || !seen.insert(hash).second) continue;
        const std::string folder = hash.substr(0, 2);
        items.push_back({std::string(kAssetServer) + folder + "/" + hash, fs::path("assets/objects") / folder / hash, hash,
                         json_size(object["size"])});
    }
    return items;
}

std::string runtime_platform(const std::string& os_name, bool is_64bit, bool arm) {
    if (os_name == "windows") return is_64bit ? (arm ? "windows-arm64" : "windows-x64") : "windows-x86";
    if (os_name == "osx") return arm ? "mac-os-arm64" : "mac-os";
    if (os_name == "linux") return (is_64bit && !arm) ? "linux" : (is_64bit ? "" : "linux-i386");
    return "";
}

bool find_runtime_manifest(const Json& runtime_index, const std::string& platform, const std::string& component,
                           DownloadItem& manifest) {
    if (!safe_version_id(component) || !safe_version_id(platform)) return false;
    const Json& entries = runtime_index[platform][component];
    if (!entries.is_array() || entries.size() == 0) return false;
    const Json& m = entries[0]["manifest"];
    if (!m.is_object() || !allowed_download_url(m["url"].as_string())) return false;
    manifest.url = m["url"].as_string();
    manifest.sha1 = m["sha1"].as_string();
    manifest.size = json_size(m["size"]);
    manifest.path = fs::path("minecpp-cache") / ("runtime-" + component + "-" + platform + ".json");
    return true;
}

std::vector<RuntimeFile> plan_runtime_files(const Json& manifest, const std::string& component, const std::string& platform) {
    std::vector<RuntimeFile> files;
    const Json& entries = manifest["files"];
    if (!entries.is_object() || !safe_version_id(component) || !safe_version_id(platform)) return files;
    for (std::size_t i = 0; i < entries.keys.size(); ++i) {
        const std::string& name = entries.keys[i];
        const Json& entry = entries.items[i];
        if (entry["type"].as_string() != "file") continue;
        const Json& raw = entry["downloads"]["raw"];
        const std::string relative = "runtime/" + component + "/" + platform + "/" + component + "/" + name;
        if (!raw.is_object() || !allowed_download_url(raw["url"].as_string()) || !safe_relative_path(name) ||
            !safe_relative_path(relative)) continue;
        RuntimeFile file;
        file.item = {raw["url"].as_string(), fs::path(relative), raw["sha1"].as_string(), json_size(raw["size"])};
        file.executable = entry["executable"].as_bool();
        files.push_back(std::move(file));
    }
    return files;
}

std::vector<DownloadItem> items_to_fetch(const fs::path& minecraft_dir, const std::vector<DownloadItem>& items, bool check_hash) {
    std::vector<DownloadItem> missing;
    for (const DownloadItem& item : items) {
        if (!file_matches(minecraft_dir / item.path, item, check_hash)) missing.push_back(item);
    }
    return missing;
}

bool curl_fetch(const std::string& url, const fs::path& destination, std::string& error) {
    if (!allowed_download_url(url)) {
        error = "URL not allowed: " + url;
        return false;
    }
    const std::string part = destination.string() + ".part";
    const std::vector<std::string> arguments = {"curl", "-fsSL", "--retry", "3", "--connect-timeout", "20",
                                                "--max-time", "900", "-o", part, url};
    std::vector<const char*> argv;
    for (const std::string& a : arguments) argv.push_back(a.c_str());
    argv.push_back(nullptr);

    int code = -1;
#ifdef _WIN32
    code = static_cast<int>(_spawnvp(_P_WAIT, "curl", argv.data()));
#else
    pid_t pid = 0;
    const int spawned = posix_spawnp(&pid, "curl", nullptr, nullptr, const_cast<char* const*>(argv.data()), environ);
    if (spawned != 0) {
        error = "Cannot start curl (is it installed?): error " + std::to_string(spawned);
        return false;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }
    code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    std::error_code ignored;
    if (code != 0) {
        fs::remove(part, ignored);
        error = "curl failed (exit " + std::to_string(code) + ") for " + url;
        return false;
    }
    std::error_code rename_error;
    fs::rename(part, destination, rename_error);
    if (rename_error) {
        fs::remove(part, ignored);
        error = "Cannot move the download into place: " + rename_error.message();
        return false;
    }
    return true;
}

namespace {

constexpr std::size_t kMaxErrors = 20;

// Fetches one item and checks size and hash; one retry on a bad file.
bool fetch_item(const Fetcher& fetch, const fs::path& root, const DownloadItem& item, std::string& error) {
    const fs::path destination = root / item.path;
    std::error_code ignored;
    fs::create_directories(destination.parent_path(), ignored);
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!fetch(item.url, destination, error)) return false;
        if (file_matches(destination, item, true)) return true;
        fs::remove(destination, ignored);
        error = "Wrong size or hash after download: " + item.path.generic_string();
    }
    return false;
}

void fetch_all(const Fetcher& fetch, const fs::path& root, const std::vector<DownloadItem>& items, const InstallOptions& options,
               std::size_t already_done, std::size_t grand_total, InstallResult& result) {
    std::atomic<std::size_t> next{0};
    std::atomic<std::size_t> done{already_done};
    std::mutex lock;
    auto worker = [&]() {
        while (true) {
            const std::size_t i = next.fetch_add(1);
            if (i >= items.size()) return;
            std::string error;
            const bool ok = fetch_item(fetch, root, items[i], error);
            const std::lock_guard<std::mutex> guard(lock);
            if (ok) {
                ++result.downloaded;
            } else if (result.errors.size() < kMaxErrors) {
                result.errors.push_back(error);
            }
            ++done;
            if (options.progress) options.progress({done.load(), grand_total, items[i].path.generic_string()});
        }
    };
    const std::size_t count = std::clamp<std::size_t>(static_cast<std::size_t>(std::max(1, options.threads)), 1, std::max<std::size_t>(1, items.size()));
    std::vector<std::thread> threads;
    for (std::size_t t = 1; t < count; ++t) threads.emplace_back(worker);
    worker();
    for (std::thread& t : threads) t.join();
}

}  // namespace

// Fetches the Java runtime a version asks for unless it is already there.
static void install_java_runtime(const Fetcher& fetch, const std::string& component, const InstallOptions& options,
                                 const std::string& os, InstallResult& result) {
    const fs::path root = options.minecraft_dir;
    const std::string platform = runtime_platform(os, options.is_64bit, options.is_arm);
    if (platform.empty() || !safe_version_id(component)) {
        result.notes.push_back("Mojang has no Java runtime for this system; install Java yourself.");
        return;
    }
    const fs::path java_home = root / "runtime" / component / platform / component;
    const std::string exe = os == "windows" ? "java.exe" : "java";
    std::error_code ignored;
    const bool have_java = fs::is_regular_file(java_home / "bin" / exe, ignored);
    if (have_java && !options.check_existing_hashes) {
        ++result.already_present;
        return;
    }

    std::string error;
    const fs::path index_path = root / "minecpp-cache" / "java-runtimes.json";
    fs::create_directories(index_path.parent_path(), ignored);
    if (!fetch(kRuntimeIndexUrl, index_path, error)) {
        result.errors.push_back("Cannot get the Java runtime list: " + error);
        return;
    }
    DownloadItem manifest_item;
    std::vector<RuntimeFile> files;
    try {
        if (!find_runtime_manifest(parse_json(read_text_file(index_path)), platform, component, manifest_item)) {
            result.notes.push_back("Mojang's list has no Java runtime '" + component + "' for " + platform + "; install Java yourself.");
            return;
        }
        if (!fetch_item(fetch, root, manifest_item, error)) {
            result.errors.push_back("Cannot get the Java runtime manifest: " + error);
            return;
        }
        files = plan_runtime_files(parse_json(read_text_file(root / manifest_item.path)), component, platform);
    } catch (const std::exception& e) {
        result.errors.push_back(std::string("The Java runtime list is not valid JSON: ") + e.what());
        return;
    }
    std::vector<DownloadItem> all_items;
    for (const RuntimeFile& file : files) all_items.push_back(file.item);
    const std::vector<DownloadItem> missing = items_to_fetch(root, all_items, options.check_existing_hashes);
    result.already_present += all_items.size() - missing.size();
    fetch_all(fetch, root, missing, options, 0, missing.size(), result);
    for (const RuntimeFile& file : files) {
        if (!file.executable) continue;
        fs::permissions(root / file.item.path, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                        fs::perm_options::add, ignored);
    }
}

InstallResult install_version(const Fetcher& fetch, const std::string& wanted, const InstallOptions& options) {
    InstallResult result;
    const fs::path root = options.minecraft_dir;
    const std::string os = options.os_name.empty() ? host_os_name() : options.os_name;
    std::error_code ignored;
    fs::create_directories(root, ignored);

    // 1. Which versions exist.
    const fs::path manifest_path = root / "minecpp-cache" / "version_manifest_v2.json";
    fs::create_directories(manifest_path.parent_path(), ignored);
    std::string error;
    if (!fetch(kVersionManifestUrl, manifest_path, error)) {
        result.errors.push_back("Cannot get the version list: " + error);
        return result;
    }
    VersionManifest manifest;
    try {
        manifest = parse_version_manifest(parse_json(read_text_file(manifest_path)));
    } catch (const std::exception& e) {
        result.errors.push_back(std::string("The version list is not valid JSON: ") + e.what());
        return result;
    }
    const ManifestEntry* entry = resolve_version(manifest, wanted);
    if (entry == nullptr) {
        result.errors.push_back("Unknown version: " + wanted);
        return result;
    }
    if (!safe_version_id(entry->id) || !allowed_download_url(entry->url)) {
        result.errors.push_back("Refusing a suspicious version entry: " + entry->id);
        return result;
    }
    result.version_id = entry->id;

    // 2. The version file itself (kept exactly as Mojang published it).
    const DownloadItem version_item{entry->url, fs::path("versions") / entry->id / (entry->id + ".json"), entry->sha1, 0};
    if (!file_matches(root / version_item.path, version_item, true)) {
        if (!fetch_item(fetch, root, version_item, error)) {
            result.errors.push_back("Cannot get the version file: " + error);
            return result;
        }
        ++result.downloaded;
    } else {
        ++result.already_present;
    }
    Json version;
    try {
        version = parse_json(read_text_file(root / version_item.path));
    } catch (const std::exception& e) {
        result.errors.push_back(std::string("The version file is not valid JSON: ") + e.what());
        return result;
    }

    // 3. Jar, libraries, asset index, logging config.
    const std::vector<DownloadItem> base = plan_version_downloads(version, entry->id, os, options.is_64bit);
    std::vector<DownloadItem> todo = items_to_fetch(root, base, options.check_existing_hashes);
    result.already_present += base.size() - todo.size();
    fetch_all(fetch, root, todo, options, 0, todo.size(), result);

    // 4. Asset objects, listed by the asset index that was just fetched.
    const std::string index_id = version["assetIndex"]["id"].as_string();
    if (!index_id.empty() && safe_version_id(index_id)) {
        const fs::path index_path = root / "assets" / "indexes" / (index_id + ".json");
        try {
            const std::vector<DownloadItem> assets = plan_asset_downloads(parse_json(read_text_file(index_path)));
            std::vector<DownloadItem> missing = items_to_fetch(root, assets, options.check_existing_hashes);
            result.already_present += assets.size() - missing.size();
            fetch_all(fetch, root, missing, options, 0, missing.size(), result);
        } catch (const std::exception& e) {
            result.errors.push_back(std::string("The asset index is not valid JSON: ") + e.what());
        }
    }
    const std::string component = version["javaVersion"]["component"].as_string();
    if (options.with_java && !component.empty()) install_java_runtime(fetch, component, options, os, result);
    result.ok = result.errors.empty();
    return result;
}

}  // namespace minecpp::launcher
