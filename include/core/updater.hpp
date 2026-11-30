#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace moonsky {

struct UpdateInfo {
    bool updateAvailable = false;
    std::string latestVersion;
    std::string releaseTitle;
    std::string releaseNotes;
    std::string ciaDownloadUrl;
    std::string dsxDownloadUrl;
};

struct UpdateProgress {
    float fraction = 0.0f; // 0.0 .. 1.0
    uint64_t downloadedBytes = 0;
    uint64_t totalBytes = 0;
    std::string stage; // "Downloading...", "Installing CIA...", "Done!"
};

class AppUpdater {
public:
    // Compare semantic versions (strips optional leading 'v')
    static bool isNewerVersion(const std::string& currentVer, const std::string& remoteVer);

    // Check GitHub Releases API for latest version
    static bool checkForUpdate(UpdateInfo& out, std::string& errorOut);

    // Download and install update (.cia via AM service when installed as CIA, or .3dsx overwrite in Homebrew Launcher)
    static bool downloadAndInstall(const UpdateInfo& info,
                                   std::function<void(const UpdateProgress&)> progressCb,
                                   bool& installedAsCiaOut,
                                   std::string& errorOut);

    // Relaunch installed CIA title after successful in-app CIA update
    static void relaunchCiaTitle();
};

} // namespace moonsky
