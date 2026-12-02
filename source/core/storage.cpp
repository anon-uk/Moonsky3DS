#include "core/storage.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>

namespace moonsky {

namespace {

bool mkDirIfNeeded(const std::string& path) {
    struct stat st{};
    if (stat(path.c_str(), &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    return mkdir(path.c_str(), 0755) == 0;
}

bool hasImageExtension(const std::string& name) {
    size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
    return ext == "jpg" || ext == "jpeg" || ext == "png";
}

} // namespace

std::string Storage::baseDir() {
#ifdef __3DS__
    return "sdmc:/3ds/Moonsky3DS";
#else
    return "/tmp/Moonsky3DS";
#endif
}

std::string Storage::accountsPath() { return baseDir() + "/accounts.json"; }
std::string Storage::settingsPath() { return baseDir() + "/settings.json"; }
std::string Storage::draftsPath() { return baseDir() + "/drafts.json"; }
std::string Storage::cacheDir() { return baseDir() + "/cache"; }
std::string Storage::downloadsDir() { return baseDir() + "/downloads"; }

bool Storage::ensureDirectories() {
#ifdef __3DS__
    mkDirIfNeeded("sdmc:/3ds");
#endif
    bool ok = mkDirIfNeeded(baseDir());
    mkDirIfNeeded(cacheDir());
    mkDirIfNeeded(downloadsDir());
    return ok;
}

bool Storage::readTextFile(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long len = std::ftell(f);
    if (len < 0) {
        std::fclose(f);
        return false;
    }
    std::fseek(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(len));
    if (len > 0) {
        size_t got = std::fread(&out[0], 1, static_cast<size_t>(len), f);
        out.resize(got);
    }
    std::fclose(f);
    return true;
}

bool Storage::writeTextFile(const std::string& path, const std::string& content) {
    ensureDirectories();
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t written = std::fwrite(content.data(), 1, content.size(), f);
    std::fclose(f);
    return written == content.size();
}

bool Storage::readBinaryFile(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long len = std::ftell(f);
    if (len < 0 || static_cast<size_t>(len) > maxBytes) {
        std::fclose(f);
        return false;
    }
    std::fseek(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(len));
    if (len > 0) {
        size_t got = std::fread(out.data(), 1, static_cast<size_t>(len), f);
        out.resize(got);
    }
    std::fclose(f);
    return true;
}

bool Storage::writeBinaryFile(const std::string& path, const std::vector<uint8_t>& data) {
    ensureDirectories();
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t written = std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    return written == data.size();
}

bool Storage::loadJson(const std::string& path, JsonValue& out) {
    std::string text;
    if (!readTextFile(path, text)) return false;
    return JsonValue::parse(text, out);
}

bool Storage::saveJson(const std::string& path, const JsonValue& val) {
    return writeTextFile(path, val.dump(true));
}

std::vector<SdFileEntry> Storage::listDirectory(const std::string& dirPath, bool imagesOnly) {
    std::vector<SdFileEntry> entries;
    DIR* dir = opendir(dirPath.c_str());
    if (!dir) return entries;

    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;
        std::string full = dirPath;
        if (!full.empty() && full.back() != '/') full.push_back('/');
        full += name;

        struct stat st{};
        if (stat(full.c_str(), &st) != 0) continue;
        bool isDir = S_ISDIR(st.st_mode);
        if (!isDir && imagesOnly && !hasImageExtension(name)) continue;

        SdFileEntry item;
        item.name = std::move(name);
        item.fullPath = std::move(full);
        item.isDir = isDir;
        item.sizeBytes = static_cast<uint64_t>(st.st_size);
        entries.push_back(std::move(item));
    }
    closedir(dir);

    std::sort(entries.begin(), entries.end(), [](const SdFileEntry& a, const SdFileEntry& b) {
        if (a.isDir != b.isDir) return a.isDir > b.isDir;
        return a.name < b.name;
    });
    return entries;
}

std::string Storage::cacheKeyForUrl(const std::string& url) {
    // 64-bit FNV-1a hash
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : url) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%016llx.img", static_cast<unsigned long long>(h));
    return cacheDir() + "/" + buf;
}

bool Storage::clearDiskCache() {
    auto files = listDirectory(cacheDir(), false);
    bool ok = true;
    for (const auto& f : files) {
        if (!f.isDir && std::remove(f.fullPath.c_str()) != 0) ok = false;
    }
    return ok;
}

uint64_t Storage::getDiskCacheSize() {
    uint64_t total = 0;
    auto files = listDirectory(cacheDir(), false);
    for (const auto& f : files) {
        if (!f.isDir) total += f.sizeBytes;
    }
    return total;
}

} // namespace moonsky
