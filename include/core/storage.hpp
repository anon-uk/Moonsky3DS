#pragma once

#include "core/json.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace moonsky {

struct SdFileEntry {
    std::string name;
    std::string fullPath;
    bool isDir = false;
    uint64_t sizeBytes = 0;
};

class Storage {
public:
    static std::string baseDir();
    static std::string accountsPath();
    static std::string settingsPath();
    static std::string draftsPath();
    static std::string cacheDir();
    static std::string downloadsDir();

    static bool ensureDirectories();

    static bool readTextFile(const std::string& path, std::string& out);
    static bool writeTextFile(const std::string& path, const std::string& content);

    static bool readBinaryFile(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes = 4 * 1024 * 1024);
    static bool writeBinaryFile(const std::string& path, const std::vector<uint8_t>& data);

    static bool loadJson(const std::string& path, JsonValue& out);
    static bool saveJson(const std::string& path, const JsonValue& val);

    // List directory contents (for SD card image attachment picker)
    static std::vector<SdFileEntry> listDirectory(const std::string& dirPath, bool imagesOnly = false);

    // Cache helpers
    static std::string cacheKeyForUrl(const std::string& url);
    static void clearDiskCache();
    static uint64_t getDiskCacheSize();
};

} // namespace moonsky
