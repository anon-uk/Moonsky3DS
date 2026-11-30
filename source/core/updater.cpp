#include "core/updater.hpp"
#include "core/http_client.hpp"
#include "core/json.hpp"
#include "core/storage.hpp"
#include "core/version.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

#ifdef __3DS__
#include <3ds.h>
#endif

namespace moonsky {

namespace {

void parseSemver(const std::string& s, int& maj, int& min, int& pat) {
    maj = min = pat = 0;
    size_t start = (!s.empty() && (s[0] == 'v' || s[0] == 'V')) ? 1 : 0;
    std::sscanf(s.c_str() + start, "%d.%d.%d", &maj, &min, &pat);
}

#ifdef __3DS__
bool installCiaFile(const std::string& path,
                    std::function<void(const UpdateProgress&)> progressCb,
                    std::string& errorOut) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        errorOut = "Could not open downloaded CIA file";
        return false;
    }
    std::fseek(fp, 0, SEEK_END);
    long totalSize = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (totalSize < 0x2040) {
        std::fclose(fp);
        errorOut = "Downloaded CIA file is too small/corrupt";
        return false;
    }

    // Verify CIA header size (0x2020)
    u32 hdrSize = 0;
    if (std::fread(&hdrSize, 1, 4, fp) != 4 || hdrSize != 0x2020) {
        std::fclose(fp);
        errorOut = "Invalid CIA header";
        return false;
    }
    std::fseek(fp, 0, SEEK_SET);

    Result res = amInit();
    if (R_FAILED(res)) {
        std::fclose(fp);
        errorOut = "amInit failed (saved CIA to SD for manual FBI install)";
        return false;
    }

    Handle ciaHandle = 0;
    res = AM_StartCiaInstall(MEDIATYPE_SD, &ciaHandle);
    if (R_FAILED(res)) {
        amExit();
        std::fclose(fp);
        errorOut = "AM_StartCiaInstall failed (saved CIA to SD)";
        return false;
    }

    constexpr size_t kChunk = 64 * 1024;
    std::vector<u8> buf(kChunk);
    u64 offset = 0;
    bool writeOk = true;

    while (offset < static_cast<u64>(totalSize)) {
        size_t got = std::fread(buf.data(), 1, kChunk, fp);
        if (got == 0) break;
        u32 bytesWritten = 0;
        res = FSFILE_Write(ciaHandle, &bytesWritten, offset, buf.data(), static_cast<u32>(got), FS_WRITE_FLUSH);
        if (R_FAILED(res) || bytesWritten != got) {
            writeOk = false;
            errorOut = "FSFILE_Write failed during CIA install";
            break;
        }
        offset += bytesWritten;
        if (progressCb) {
            UpdateProgress p;
            p.fraction = 0.5f + 0.5f * (static_cast<float>(offset) / static_cast<float>(totalSize));
            p.downloadedBytes = offset;
            p.totalBytes = static_cast<uint64_t>(totalSize);
            p.stage = "Installing CIA...";
            progressCb(p);
        }
    }

    std::fclose(fp);
    if (!writeOk) {
        AM_CancelCIAInstall(ciaHandle);
        amExit();
        return false;
    }

    res = AM_FinishCiaInstall(ciaHandle);
    amExit();
    if (R_FAILED(res)) {
        errorOut = "AM_FinishCiaInstall failed";
        return false;
    }

    std::remove(path.c_str());
    return true;
}
#endif

} // namespace

bool AppUpdater::isNewerVersion(const std::string& currentVer, const std::string& remoteVer) {
    int cMaj = 0, cMin = 0, cPat = 0;
    int rMaj = 0, rMin = 0, rPat = 0;
    parseSemver(currentVer, cMaj, cMin, cPat);
    parseSemver(remoteVer, rMaj, rMin, rPat);
    if (rMaj != cMaj) return rMaj > cMaj;
    if (rMin != cMin) return rMin > cMin;
    return rPat > cPat;
}

bool AppUpdater::checkForUpdate(UpdateInfo& out, std::string& errorOut) {
    out = UpdateInfo{};
    HttpClient http;
    http.setTimeoutSeconds(15);

    std::string url = std::string("https://api.github.com/repos/") + kGithubRepo + "/releases/latest";
    auto resp = http.get(url, {{"Accept", "application/vnd.github+json"}});
    if (!resp.ok()) {
        errorOut = resp.error.empty() ? ("GitHub HTTP " + std::to_string(resp.statusCode)) : resp.error;
        return false;
    }

    JsonValue j;
    if (!JsonValue::parse(resp.body, j) || !j.isObject()) {
        errorOut = "Invalid GitHub release JSON";
        return false;
    }

    out.latestVersion = j.str("tag_name");
    out.releaseTitle = j.str("name", out.latestVersion);
    out.releaseNotes = j.str("body");

    for (const auto& a : j["assets"].asArray()) {
        std::string name = a.str("name");
        std::string dl = a.str("browser_download_url");
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".cia") == 0) {
            out.ciaDownloadUrl = dl;
        } else if (name.size() >= 5 && name.compare(name.size() - 5, 5, ".3dsx") == 0) {
            out.dsxDownloadUrl = dl;
        }
    }

    out.updateAvailable = !out.latestVersion.empty() && isNewerVersion(kAppVersion, out.latestVersion);
    return true;
}

bool AppUpdater::downloadAndInstall(const UpdateInfo& info,
                                    std::function<void(const UpdateProgress&)> progressCb,
                                    bool& installedAsCiaOut,
                                    std::string& errorOut) {
    installedAsCiaOut = false;
    Storage::ensureDirectories();

    bool isHomebrew = true;
#ifdef __3DS__
    isHomebrew = envIsHomebrew();
#endif

    HttpClient http;
    http.setTimeoutSeconds(180);

    if (!isHomebrew && !info.ciaDownloadUrl.empty()) {
        installedAsCiaOut = true;
        std::string ciaPath = Storage::baseDir() + "/Moonsky3DS_update.cia";
        auto resp = http.downloadFile(info.ciaDownloadUrl, ciaPath,
            [&](uint64_t dlNow, uint64_t dlTotal) {
                if (progressCb) {
                    UpdateProgress p;
                    p.downloadedBytes = dlNow;
                    p.totalBytes = dlTotal;
                    p.fraction = dlTotal > 0 ? 0.5f * (static_cast<float>(dlNow) / static_cast<float>(dlTotal)) : 0.25f;
                    p.stage = "Downloading CIA...";
                    progressCb(p);
                }
            });
        if (!resp.ok()) {
            errorOut = resp.error.empty() ? ("Download HTTP " + std::to_string(resp.statusCode)) : resp.error;
            return false;
        }
#ifdef __3DS__
        return installCiaFile(ciaPath, progressCb, errorOut);
#else
        return true;
#endif
    } else if (!info.dsxDownloadUrl.empty()) {
        std::string tmpPath = Storage::baseDir() + "/Moonsky3DS.3dsx.tmp";
        std::string dstPath = Storage::baseDir() + "/Moonsky3DS.3dsx";
        auto resp = http.downloadFile(info.dsxDownloadUrl, tmpPath,
            [&](uint64_t dlNow, uint64_t dlTotal) {
                if (progressCb) {
                    UpdateProgress p;
                    p.downloadedBytes = dlNow;
                    p.totalBytes = dlTotal;
                    p.fraction = dlTotal > 0 ? (static_cast<float>(dlNow) / static_cast<float>(dlTotal)) : 0.4f;
                    p.stage = "Downloading 3DSX...";
                    progressCb(p);
                }
            });
        if (!resp.ok()) {
            errorOut = resp.error.empty() ? ("Download HTTP " + std::to_string(resp.statusCode)) : resp.error;
            return false;
        }
        // Verify 3DSX magic before replacing
        FILE* f = std::fopen(tmpPath.c_str(), "rb");
        char magic[4] = {};
        bool valid = f && std::fread(magic, 1, 4, f) == 4 && std::memcmp(magic, "3DSX", 4) == 0;
        if (f) std::fclose(f);
        if (!valid) {
            std::remove(tmpPath.c_str());
            errorOut = "Downloaded 3DSX file is invalid";
            return false;
        }
        std::remove(dstPath.c_str());
        if (std::rename(tmpPath.c_str(), dstPath.c_str()) != 0) {
            errorOut = "Could not replace Moonsky3DS.3dsx on SD card";
            return false;
        }
        return true;
    }

    errorOut = "No matching release asset found for this format";
    return false;
}

void AppUpdater::relaunchCiaTitle() {
#ifdef __3DS__
    if (!envIsHomebrew()) {
        APT_PrepareToDoApplicationJump(0, kCiaTitleId, MEDIATYPE_SD);
        APT_DoApplicationJump(nullptr, 0, nullptr);
    }
#endif
}

} // namespace moonsky
