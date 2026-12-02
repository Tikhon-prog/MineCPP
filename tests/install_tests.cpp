#include "install.hpp"
#include "sha1.hpp"
#include "zip_extract.hpp"

#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace minecpp;
using namespace minecpp::launcher;
namespace fs = std::filesystem;

#define CHECK(expression) do { if (!(expression)) throw std::runtime_error("Test failed: " #expression); } while (false)

static std::string read_all(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void write_all(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// Builds a small zip in memory: each entry is stored or deflated.
struct ZipEntrySpec {
    std::string name;
    std::string data;
    bool deflate = false;
};

static void put16(std::string& s, unsigned v) {
    s.push_back(static_cast<char>(v & 0xffU));
    s.push_back(static_cast<char>((v >> 8U) & 0xffU));
}
static void put32(std::string& s, unsigned long v) {
    put16(s, static_cast<unsigned>(v & 0xffffUL));
    put16(s, static_cast<unsigned>((v >> 16U) & 0xffffUL));
}

static std::string make_zip(const std::vector<ZipEntrySpec>& entries) {
    std::string body;
    std::string central;
    for (const ZipEntrySpec& e : entries) {
        std::string packed = e.data;
        if (e.deflate) {
            z_stream z{};
            CHECK(deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK);
            packed.assign(e.data.size() + 64, '\0');
            z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(e.data.data()));
            z.avail_in = static_cast<uInt>(e.data.size());
            z.next_out = reinterpret_cast<Bytef*>(packed.data());
            z.avail_out = static_cast<uInt>(packed.size());
            CHECK(deflate(&z, Z_FINISH) == Z_STREAM_END);
            packed.resize(z.total_out);
            deflateEnd(&z);
        }
        const unsigned long crc = crc32(0L, reinterpret_cast<const Bytef*>(e.data.data()), static_cast<uInt>(e.data.size()));
        const unsigned method = e.deflate ? 8U : 0U;
        const std::size_t local = body.size();
        put32(body, 0x04034b50UL); put16(body, 20); put16(body, 0); put16(body, method);
        put16(body, 0); put16(body, 0); put32(body, crc);
        put32(body, packed.size()); put32(body, e.data.size());
        put16(body, static_cast<unsigned>(e.name.size())); put16(body, 0);
        body += e.name; body += packed;
        put32(central, 0x02014b50UL); put16(central, 20); put16(central, 20); put16(central, 0); put16(central, method);
        put16(central, 0); put16(central, 0); put32(central, crc);
        put32(central, packed.size()); put32(central, e.data.size());
        put16(central, static_cast<unsigned>(e.name.size())); put16(central, 0); put16(central, 0);
        put16(central, 0); put16(central, 0); put32(central, 0); put32(central, local);
        central += e.name;
    }
    std::string out = body;
    const std::size_t central_offset = out.size();
    out += central;
    put32(out, 0x06054b50UL); put16(out, 0); put16(out, 0);
    put16(out, static_cast<unsigned>(entries.size())); put16(out, static_cast<unsigned>(entries.size()));
    put32(out, central.size()); put32(out, central_offset); put16(out, 0);
    return out;
}

int main() {
    // SHA-1 against the published test vectors.
    CHECK(sha1_hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    CHECK(sha1_hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK(sha1_hex("The quick brown fox jumps over the lazy dog") == "2fd4e1c67a2d28fced849ee1bb76e7391b93eb12");
    CHECK(sha1_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    {
        Sha1 sha;
        const std::string chunk(1000, 'a');
        for (int i = 0; i < 1000; ++i) sha.update(chunk.data(), chunk.size());
        CHECK(sha.hex_digest() == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    }

    // Allowed URLs and safe paths.
    CHECK(allowed_download_url("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"));
    CHECK(allowed_download_url("https://libraries.minecraft.net/a/b.jar"));
    CHECK(allowed_download_url("https://resources.download.minecraft.net/ab/abcdef"));
    CHECK(!allowed_download_url("http://piston-meta.mojang.com/x"));
    CHECK(!allowed_download_url("https://evil.example.com/x"));
    CHECK(!allowed_download_url("https://piston-meta.mojang.com.evil.com/x"));
    CHECK(!allowed_download_url("https://piston-meta.mojang.com@evil.com/x"));
    CHECK(!allowed_download_url("https://piston-meta.mojang.com:8080/x"));
    CHECK(!allowed_download_url("https://piston-meta.mojang.com/x y"));
    CHECK(!allowed_download_url("https://piston-meta.mojang.com/x\\y"));
    CHECK(!allowed_download_url("file:///etc/passwd") && !allowed_download_url("") && !allowed_download_url("-o"));
    CHECK(safe_relative_path("libraries/a/b.jar") && safe_relative_path("a"));
    CHECK(!safe_relative_path("") && !safe_relative_path("/etc/passwd") && !safe_relative_path("../x") &&
          !safe_relative_path("a/../b") && !safe_relative_path("a//b") && !safe_relative_path("C:/x") &&
          !safe_relative_path("a\\b") && !safe_relative_path("a/./b") && !safe_relative_path("a/"));

    // Manifest.
    const Json manifest = parse_json(R"({
      "latest": {"release": "1.21.4", "snapshot": "25w01a"},
      "versions": [
        {"id": "25w01a", "type": "snapshot", "url": "https://piston-meta.mojang.com/v1/packages/aa/25w01a.json", "sha1": "aa"},
        {"id": "1.21.4", "type": "release", "url": "https://piston-meta.mojang.com/v1/packages/bb/1.21.4.json", "sha1": "bb"},
        {"id": "broken", "type": "release"}
      ]})");
    const VersionManifest parsed = parse_version_manifest(manifest);
    CHECK(parsed.latest_release == "1.21.4" && parsed.latest_snapshot == "25w01a" && parsed.versions.size() == 2);
    CHECK(resolve_version(parsed, "latest") != nullptr && resolve_version(parsed, "latest")->id == "1.21.4");
    CHECK(resolve_version(parsed, "release")->id == "1.21.4");
    CHECK(resolve_version(parsed, "snapshot")->id == "25w01a");
    CHECK(resolve_version(parsed, "1.21.4")->sha1 == "bb");
    CHECK(resolve_version(parsed, "1.0") == nullptr && resolve_version(parsed, "broken") == nullptr);
    CHECK(parse_version_manifest(parse_json("{}")).versions.empty());

    // Planning a version's downloads.
    const std::string h = std::string(40, 'a');
    const Json version = parse_json(R"({
      "id": "1.21.4",
      "downloads": {"client": {"url": "https://piston-data.mojang.com/v1/objects/c/client.jar", "sha1": ")" + h + R"(", "size": 100}},
      "assetIndex": {"id": "19", "url": "https://piston-meta.mojang.com/v1/packages/i/19.json", "sha1": ")" + h + R"(", "size": 50},
      "logging": {"client": {"file": {"id": "client-1.12.xml", "url": "https://piston-data.mojang.com/v1/objects/l/client-1.12.xml", "sha1": ")" + h + R"(", "size": 5}}},
      "libraries": [
        {"name": "com.example:lib:1.0", "downloads": {"artifact": {"path": "com/example/lib/1.0/lib-1.0.jar", "url": "https://libraries.minecraft.net/com/example/lib/1.0/lib-1.0.jar", "sha1": ")" + h + R"(", "size": 10}}},
        {"name": "com.example:lib:1.0", "downloads": {"artifact": {"path": "com/example/lib/1.0/lib-1.0.jar", "url": "https://libraries.minecraft.net/com/example/lib/1.0/lib-1.0.jar"}}},
        {"name": "org.lwjgl:lwjgl:3.3.3:natives-linux", "rules": [{"action": "allow", "os": {"name": "linux"}}],
         "downloads": {"artifact": {"path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-linux.jar", "url": "https://libraries.minecraft.net/lwjgl-linux.jar"}}},
        {"name": "org.lwjgl:lwjgl:3.3.3:natives-windows", "rules": [{"action": "allow", "os": {"name": "windows"}}],
         "downloads": {"artifact": {"path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-windows.jar", "url": "https://libraries.minecraft.net/lwjgl-win.jar"}}},
        {"name": "evil:host:1", "downloads": {"artifact": {"path": "evil/host.jar", "url": "https://evil.example.com/host.jar"}}},
        {"name": "evil:path:1", "downloads": {"artifact": {"path": "../../escape.jar", "url": "https://libraries.minecraft.net/escape.jar"}}},
        {"name": "old:native:1", "natives": {"linux": "natives-linux-${arch}"},
         "downloads": {"classifiers": {"natives-linux-64": {"path": "old/native/1/native-1-natives-linux-64.jar", "url": "https://libraries.minecraft.net/old-native.jar"}}}}
      ]})");
    const std::vector<DownloadItem> plan = plan_version_downloads(version, "1.21.4", "linux", true);
    auto has = [&](const std::string& path) {
        for (const DownloadItem& item : plan) {
            if (item.path.generic_string() == path) return true;
        }
        return false;
    };
    CHECK(has("versions/1.21.4/1.21.4.jar") && has("libraries/com/example/lib/1.0/lib-1.0.jar"));
    CHECK(has("libraries/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-linux.jar"));
    CHECK(!has("libraries/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-windows.jar"));
    CHECK(!has("libraries/evil/host.jar") && !has("libraries/../../escape.jar"));
    CHECK(has("libraries/old/native/1/native-1-natives-linux-64.jar"));
    CHECK(has("assets/indexes/19.json") && has("assets/log_configs/client-1.12.xml"));
    CHECK(plan.size() == 6);   // jar, lib (once), linux natives, old natives, index, logging
    CHECK(plan[0].size == 100 && plan[0].sha1 == h);
    const std::vector<DownloadItem> windows_plan = plan_version_downloads(version, "1.21.4", "windows", true);
    bool windows_has_natives = false;
    for (const DownloadItem& item : windows_plan) {
        if (item.path.generic_string().find("natives-windows") != std::string::npos) windows_has_natives = true;
    }
    CHECK(windows_has_natives);
    CHECK(plan_version_downloads(version, "../bad", "linux", true).size() == 5);   // no client jar for an unsafe id

    // Assets: one item per distinct hash.
    const std::string ha = std::string(40, 'a');
    const std::string hb = "ab" + std::string(38, 'c');
    const Json assets = parse_json(R"({"objects": {
        "icons/a.png": {"hash": ")" + ha + R"(", "size": 3},
        "icons/b.png": {"hash": ")" + ha + R"(", "size": 3},
        "sounds/c.ogg": {"hash": ")" + hb + R"(", "size": 7},
        "bad/hash": {"hash": "XYZ", "size": 1},
        "bad/upper": {"hash": ")" + std::string(40, 'A') + R"(", "size": 1}}})");
    const std::vector<DownloadItem> asset_items = plan_asset_downloads(assets);
    CHECK(asset_items.size() == 2);
    CHECK(asset_items[0].url == std::string(kAssetServer) + "aa/" + ha);
    CHECK(asset_items[0].path.generic_string() == "assets/objects/aa/" + ha && asset_items[0].sha1 == ha);
    CHECK(asset_items[1].path.generic_string() == "assets/objects/ab/" + hb && asset_items[1].size == 7);

    // Whole installation against a fake server.
    const fs::path root = fs::temp_directory_path() / "minecpp_install_test";
    fs::remove_all(root);
    const std::string jar = "JARDATA";
    const std::string lib = "LIBDATA";
    const std::string obj_a = "A";
    const std::string obj_b = "BB";
    const std::string hash_a = sha1_hex(obj_a);
    const std::string hash_b = sha1_hex(obj_b);
    const std::string index_text = R"({"objects": {"x/a": {"hash": ")" + hash_a + R"(", "size": 1}, "y/b": {"hash": ")" + hash_b +
                                   R"(", "size": 2}, "y/a2": {"hash": ")" + hash_a + R"(", "size": 1}}})";
    const std::string version_text = R"({"id": "9.9", "downloads": {"client": {"url": "https://piston-data.mojang.com/client.jar", "sha1": ")" +
                                     sha1_hex(jar) + R"(", "size": 7}}, "assetIndex": {"id": "99", "url": "https://piston-meta.mojang.com/index99.json", "sha1": ")" +
                                     sha1_hex(index_text) + R"(", "size": )" + std::to_string(index_text.size()) +
                                     R"(}, "libraries": [{"name": "a:b:1", "downloads": {"artifact": {"path": "a/b/1/b-1.jar", "url": "https://libraries.minecraft.net/b-1.jar", "sha1": ")" +
                                     sha1_hex(lib) + R"(", "size": 7}}}]})";
    const std::string manifest_text = R"({"latest": {"release": "9.9", "snapshot": "9.9"}, "versions": [{"id": "9.9", "type": "release", "url": "https://piston-meta.mojang.com/v9.9.json", "sha1": ")" +
                                      sha1_hex(version_text) + R"("}]})";
    std::map<std::string, std::string> server = {
        {kVersionManifestUrl, manifest_text},
        {"https://piston-meta.mojang.com/v9.9.json", version_text},
        {"https://piston-data.mojang.com/client.jar", jar},
        {"https://libraries.minecraft.net/b-1.jar", lib},
        {"https://piston-meta.mojang.com/index99.json", index_text},
        {std::string(kAssetServer) + hash_a.substr(0, 2) + "/" + hash_a, obj_a},
        {std::string(kAssetServer) + hash_b.substr(0, 2) + "/" + hash_b, obj_b},
    };
    std::atomic<int> calls{0};
    const Fetcher fake = [&](const std::string& url, const fs::path& destination, std::string& error) {
        ++calls;
        const auto it = server.find(url);
        if (it == server.end()) {
            error = "404 " + url;
            return false;
        }
        write_all(destination, it->second);
        return true;
    };

    InstallOptions options;
    options.minecraft_dir = root;
    options.os_name = "linux";
    options.threads = 4;
    std::size_t last_done = 0;
    std::size_t last_total = 0;
    options.progress = [&](const InstallProgress& p) {
        last_done = std::max(last_done, p.done);
        last_total = p.total;
    };
    InstallResult result = install_version(fake, "latest", options);
    CHECK(result.ok && result.errors.empty() && result.version_id == "9.9");
    CHECK(result.downloaded == 6);   // version file, jar, library, index, two distinct objects
    CHECK(read_all(root / "versions/9.9/9.9.jar") == jar && read_all(root / "libraries/a/b/1/b-1.jar") == lib);
    CHECK(read_all(root / "versions/9.9/9.9.json") == version_text);
    CHECK(read_all(root / "assets/objects" / hash_a.substr(0, 2) / hash_a) == obj_a);
    CHECK(read_all(root / "assets/objects" / hash_b.substr(0, 2) / hash_b) == obj_b);
    CHECK(last_total > 0 && last_done >= last_total);

    // Second run: nothing left to download (only the version list is fetched again).
    calls = 0;
    result = install_version(fake, "9.9", options);
    CHECK(result.ok && result.downloaded == 0 && calls == 1 && result.already_present == 6);

    // A damaged file (wrong size) is fetched again.
    write_all(root / "libraries/a/b/1/b-1.jar", "bad");
    result = install_version(fake, "9.9", options);
    CHECK(result.ok && result.downloaded == 1 && read_all(root / "libraries/a/b/1/b-1.jar") == lib);
    // Same size but wrong content: only found with hash checking.
    write_all(root / "libraries/a/b/1/b-1.jar", "XXXXXXX");
    result = install_version(fake, "9.9", options);
    CHECK(result.ok && result.downloaded == 0);
    options.check_existing_hashes = true;
    result = install_version(fake, "9.9", options);
    CHECK(result.ok && result.downloaded == 1 && read_all(root / "libraries/a/b/1/b-1.jar") == lib);
    options.check_existing_hashes = false;

    // A server that sends wrong data: error, and the bad file is not kept.
    fs::remove_all(root);
    server["https://libraries.minecraft.net/b-1.jar"] = "TAMPER!";
    result = install_version(fake, "9.9", options);
    CHECK(!result.ok && !result.errors.empty());
    CHECK(!fs::exists(root / "libraries/a/b/1/b-1.jar"));
    CHECK(fs::exists(root / "versions/9.9/9.9.jar"));   // the rest still arrived
    server["https://libraries.minecraft.net/b-1.jar"] = lib;

    // Unknown version, and a dead server.
    result = install_version(fake, "0.0.1", options);
    CHECK(!result.ok && result.errors.size() == 1 && result.errors[0].find("Unknown version") != std::string::npos);
    const Fetcher dead = [](const std::string&, const fs::path&, std::string& error) {
        error = "offline";
        return false;
    };
    result = install_version(dead, "latest", options);
    CHECK(!result.ok && result.errors.size() == 1 && result.errors[0].find("offline") != std::string::npos);

    // Java runtime: platform keys, manifest lookup, file plan.
    CHECK(runtime_platform("linux", true, false) == "linux" && runtime_platform("linux", true, true).empty());
    CHECK(runtime_platform("windows", true, false) == "windows-x64" && runtime_platform("osx", true, true) == "mac-os-arm64");
    CHECK(runtime_platform("osx", true, false) == "mac-os" && runtime_platform("plan9", true, false).empty());
    const std::string java_bin = "JAVABIN";
    const std::string modules = "MODULES";
    const std::string rt_manifest = R"({"files": {
        "bin": {"type": "directory"},
        "bin/java": {"type": "file", "executable": true, "downloads": {"raw": {"sha1": ")" + sha1_hex(java_bin) +
                                    R"(", "size": 7, "url": "https://piston-data.mojang.com/rt/java"}}},
        "lib/modules": {"type": "file", "executable": false, "downloads": {"raw": {"sha1": ")" + sha1_hex(modules) +
                                    R"(", "size": 7, "url": "https://piston-data.mojang.com/rt/modules"}}},
        "legal/license": {"type": "link", "target": "../x"},
        "../evil": {"type": "file", "downloads": {"raw": {"sha1": "aa", "url": "https://piston-data.mojang.com/rt/evil"}}},
        "bad/url": {"type": "file", "downloads": {"raw": {"sha1": "aa", "url": "https://evil.example.com/x"}}}}})";
    const std::vector<RuntimeFile> rt_files = plan_runtime_files(parse_json(rt_manifest), "jre-test", "linux");
    CHECK(rt_files.size() == 2);
    CHECK(rt_files[0].item.path.generic_string() == "runtime/jre-test/linux/jre-test/bin/java" && rt_files[0].executable);
    CHECK(rt_files[1].item.path.generic_string() == "runtime/jre-test/linux/jre-test/lib/modules" && !rt_files[1].executable);
    CHECK(plan_runtime_files(parse_json(rt_manifest), "../x", "linux").empty());
    const std::string rt_index = R"({"linux": {"jre-test": [{"manifest": {"sha1": ")" + sha1_hex(rt_manifest) + R"(", "size": )" +
                                 std::to_string(rt_manifest.size()) + R"(, "url": "https://piston-data.mojang.com/rt/manifest.json"}}]}, "windows-x64": {}})";
    DownloadItem rt_item;
    CHECK(find_runtime_manifest(parse_json(rt_index), "linux", "jre-test", rt_item) && rt_item.url == "https://piston-data.mojang.com/rt/manifest.json");
    CHECK(!find_runtime_manifest(parse_json(rt_index), "linux", "nope", rt_item));
    CHECK(!find_runtime_manifest(parse_json(rt_index), "mac-os", "jre-test", rt_item));
    CHECK(!find_runtime_manifest(parse_json(rt_index), "linux", "../x", rt_item));

    // Installing with a runtime.
    {
        fs::remove_all(root);
        const std::string java_version = "{\"javaVersion\": {\"component\": \"jre-test\", \"majorVersion\": 21}, " + version_text.substr(1);
        server[kVersionManifestUrl] = R"({"latest": {"release": "9.9", "snapshot": "9.9"}, "versions": [{"id": "9.9", "type": "release", "url": "https://piston-meta.mojang.com/v9.9.json", "sha1": ")" +
                                      sha1_hex(java_version) + R"("}]})";
        server["https://piston-meta.mojang.com/v9.9.json"] = java_version;
        server[kRuntimeIndexUrl] = rt_index;
        server["https://piston-data.mojang.com/rt/manifest.json"] = rt_manifest;
        server["https://piston-data.mojang.com/rt/java"] = java_bin;
        server["https://piston-data.mojang.com/rt/modules"] = modules;
        options.os_name = "linux";
        options.is_arm = false;
        result = install_version(fake, "9.9", options);
        CHECK(result.ok && result.errors.empty() && result.notes.empty());
        const fs::path home = root / "runtime/jre-test/linux/jre-test";
        CHECK(read_all(home / "bin/java") == java_bin && read_all(home / "lib/modules") == modules);
#ifndef _WIN32
        CHECK((fs::status(home / "bin/java").permissions() & fs::perms::owner_exec) != fs::perms::none);
#endif
        // Again: the runtime is already there, so only the version list is fetched.
        calls = 0;
        result = install_version(fake, "9.9", options);
        CHECK(result.ok && result.downloaded == 0 && calls == 1);

        // Switched off: no runtime folder.
        fs::remove_all(root);
        options.with_java = false;
        result = install_version(fake, "9.9", options);
        CHECK(result.ok && !fs::exists(root / "runtime"));
        options.with_java = true;

        // A system Mojang has no runtime for: a note, not an error.
        fs::remove_all(root);
        options.os_name = "osx";
        result = install_version(fake, "9.9", options);
        CHECK(result.ok && result.notes.size() == 1 && !fs::exists(root / "runtime"));
        options.os_name = "linux";
    }

    // Zip extraction: stored + deflated entries, excludes, directories, unsafe names.
    {
        const fs::path zroot = fs::temp_directory_path() / "minecpp_zip_test";
        fs::remove_all(zroot);
        const std::string big(5000, 'x');
        write_all(zroot / "a.zip", make_zip({
            {"liblwjgl.so", "binary-bytes", false},
            {"sub/dir/big.txt", big, true},
            {"META-INF/MANIFEST.MF", "skip me", false},
            {"../evil.txt", "bad", false},
            {"empty.dat", "", false},
        }));
        const ZipExtractResult done = extract_zip(zroot / "a.zip", zroot / "out", {"META-INF/"});
        CHECK(done.error.empty());
        CHECK(done.extracted == 3 && done.skipped == 2);
        CHECK(read_all(zroot / "out" / "liblwjgl.so") == "binary-bytes");
        CHECK(read_all(zroot / "out" / "sub" / "dir" / "big.txt") == big);
        CHECK(fs::exists(zroot / "out" / "empty.dat") && fs::file_size(zroot / "out" / "empty.dat") == 0);
        CHECK(!fs::exists(zroot / "out" / "META-INF"));
        CHECK(!fs::exists(zroot / "evil.txt"));

        CHECK(safe_zip_entry_name("a/b.so"));
        CHECK(!safe_zip_entry_name("../x") && !safe_zip_entry_name("a/../x") && !safe_zip_entry_name("/abs"));
        CHECK(!safe_zip_entry_name("a\\b") && !safe_zip_entry_name("C:/x") && !safe_zip_entry_name(""));

        write_all(zroot / "bad.zip", "this is not a zip file at all, really");
        CHECK(!extract_zip(zroot / "bad.zip", zroot / "out2").error.empty());
        CHECK(!extract_zip(zroot / "missing.zip", zroot / "out3").error.empty());
        fs::remove_all(zroot);
    }

    // The real fetcher refuses hosts off the list before starting anything.
    std::string error;
    CHECK(!curl_fetch("https://evil.example.com/x", root / "x", error) && error.find("not allowed") != std::string::npos);

    fs::remove_all(root);
    std::cout << "install tests passed\n";
    return 0;
}
