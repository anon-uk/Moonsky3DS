#include "ui/video_player.hpp"
#include "core/http_client.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace moonsky {

namespace {

inline uint32_t mortonTileOffset(uint32_t x, uint32_t y) {
    static const uint8_t kLut[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    return kLut[x & 7] | (kLut[y & 7] << 1);
}

std::string resolveRelativeUrl(const std::string& baseUrl, const std::string& rel) {
    if (rel.empty()) return "";
    if (rel.compare(0, 7, "http://") == 0 || rel.compare(0, 8, "https://") == 0) return rel;
    size_t q = baseUrl.find('?');
    std::string cleanBase = (q == std::string::npos) ? baseUrl : baseUrl.substr(0, q);
    if (rel[0] == '/') {
        size_t schemeEnd = cleanBase.find("://");
        if (schemeEnd != std::string::npos) {
            size_t hostEnd = cleanBase.find('/', schemeEnd + 3);
            std::string origin = (hostEnd == std::string::npos) ? cleanBase : cleanBase.substr(0, hostEnd);
            return origin + rel;
        }
    }
    size_t lastSlash = cleanBase.rfind('/');
    if (lastSlash != std::string::npos) {
        return cleanBase.substr(0, lastSlash + 1) + rel;
    }
    return rel;
}

std::string trimLine(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
    return s;
}

#ifdef __3DS__
void swizzleRgb565ToTex512x256(const uint16_t* src, int w, int h, std::vector<uint16_t>& outTiled) {
    constexpr int kTexW = 512;
    constexpr int kTexH = 256;
    // Output dimensions are fixed for this playback session, so padding stays zero.
    outTiled.resize(static_cast<size_t>(kTexW) * kTexH);
    int cw = std::min(w, kTexW);
    int ch = std::min(h, kTexH);
    uint32_t tilesPerRow = kTexW / 8;

    for (int y = 0; y < ch; ++y) {
        // PICA200 tiled textures map row 0 to V=1.0 (subtex.top), so do not flip Y
        uint32_t dstY = static_cast<uint32_t>(y);
        uint32_t tileY = dstY >> 3;
        const uint16_t* row = src + static_cast<size_t>(y) * w;
        for (int x = 0; x < cw; ++x) {
            uint32_t ux = static_cast<uint32_t>(x);
            uint32_t tileIdx = tileY * tilesPerRow + (ux >> 3);
            uint32_t idx = (tileIdx << 6) + mortonTileOffset(ux, dstY);
            outTiled[idx] = row[x];
        }
    }
}
#endif

} // namespace

std::string VideoPlayer::selectHlsVariant(const std::string& masterM3u8, const std::string& baseUrl) {
    int bestBw = INT_MAX;
    std::string bestUrl;
    int pendingBw = 0;
    bool expectingUri = false;

    size_t pos = 0;
    while (pos < masterM3u8.size()) {
        size_t nl = masterM3u8.find('\n', pos);
        std::string line = trimLine(nl == std::string::npos ? masterM3u8.substr(pos) : masterM3u8.substr(pos, nl - pos));
        pos = (nl == std::string::npos) ? masterM3u8.size() : nl + 1;
        if (line.empty()) continue;

        if (line.compare(0, 18, "#EXT-X-STREAM-INF:") == 0) {
            pendingBw = 1000000;
            size_t bwPos = line.find("BANDWIDTH=");
            if (bwPos != std::string::npos) {
                pendingBw = std::atoi(line.c_str() + bwPos + 10);
            }
            expectingUri = true;
        } else if (expectingUri && line[0] != '#') {
            expectingUri = false;
            // Pick lowest-bandwidth (360p) H.264 stream — ideal for New 3DS Wi-Fi & 240p screen!
            if (pendingBw < bestBw || bestUrl.empty()) {
                bestBw = pendingBw;
                bestUrl = resolveRelativeUrl(baseUrl, line);
            }
        }
    }
    return bestUrl;
}

std::vector<std::string> VideoPlayer::parseHlsSegments(const std::string& variantM3u8, const std::string& baseUrl) {
    std::vector<std::string> segs;
    size_t pos = 0;
    while (pos < variantM3u8.size()) {
        size_t nl = variantM3u8.find('\n', pos);
        std::string line = trimLine(nl == std::string::npos ? variantM3u8.substr(pos) : variantM3u8.substr(pos, nl - pos));
        pos = (nl == std::string::npos) ? variantM3u8.size() : nl + 1;
        if (line.empty() || line[0] == '#') continue;
        segs.push_back(resolveRelativeUrl(baseUrl, line));
    }
    return segs;
}

void VideoPlayer::demuxMpegTsH264(const std::vector<uint8_t>& tsData, std::vector<uint8_t>& h264Out) {
    h264Out.clear();
    if (tsData.size() < 188) return;

    uint16_t pmtPid = 0xFFFF;
    uint16_t videoPid = 0xFFFF;

    // Align to first 0x47 sync byte
    size_t offset = 0;
    while (offset + 188 <= tsData.size() && tsData[offset] != 0x47) ++offset;

    for (; offset + 188 <= tsData.size(); offset += 188) {
        const uint8_t* pkt = tsData.data() + offset;
        if (pkt[0] != 0x47) continue;

        bool pusi = (pkt[1] & 0x40) != 0;
        uint16_t pid = static_cast<uint16_t>(((pkt[1] & 0x1F) << 8) | pkt[2]);
        uint8_t afc = (pkt[3] >> 4) & 0x03;
        if (afc == 0 || afc == 2) continue; // no payload

        size_t pay = 4;
        if (afc == 3) {
            uint8_t adaptLen = pkt[4];
            pay = 5 + adaptLen;
        }
        if (pay >= 188) continue;

        // PAT (PID 0x0000) -> discover PMT PID
        if (pid == 0x0000 && pusi && pmtPid == 0xFFFF) {
            size_t p = pay + 1 + pkt[pay]; // pointer field
            if (p + 12 < 188 && pkt[p] == 0x00) {
                uint16_t secLen = static_cast<uint16_t>(((pkt[p + 1] & 0x0F) << 8) | pkt[p + 2]);
                size_t end = std::min<size_t>(188, p + 3 + secLen - 4);
                for (size_t i = p + 8; i + 4 <= end; i += 4) {
                    uint16_t progNum = static_cast<uint16_t>((pkt[i] << 8) | pkt[i + 1]);
                    uint16_t mapPid = static_cast<uint16_t>(((pkt[i + 2] & 0x1F) << 8) | pkt[i + 3]);
                    if (progNum != 0) {
                        pmtPid = mapPid;
                        break;
                    }
                }
            }
            continue;
        }

        // PMT -> discover H.264 video elementary stream PID (stream_type == 0x1B)
        if (pid == pmtPid && pusi && videoPid == 0xFFFF) {
            size_t p = pay + 1 + pkt[pay];
            if (p + 12 < 188 && pkt[p] == 0x02) {
                uint16_t secLen = static_cast<uint16_t>(((pkt[p + 1] & 0x0F) << 8) | pkt[p + 2]);
                uint16_t progInfoLen = static_cast<uint16_t>(((pkt[p + 10] & 0x0F) << 8) | pkt[p + 11]);
                size_t i = p + 12 + progInfoLen;
                size_t end = std::min<size_t>(188, p + 3 + secLen - 4);
                while (i + 5 <= end) {
                    uint8_t streamType = pkt[i];
                    uint16_t elemPid = static_cast<uint16_t>(((pkt[i + 1] & 0x1F) << 8) | pkt[i + 2]);
                    uint16_t esInfoLen = static_cast<uint16_t>(((pkt[i + 3] & 0x0F) << 8) | pkt[i + 4]);
                    if (streamType == 0x1B) { // H.264 / AVC
                        videoPid = elemPid;
                        break;
                    }
                    i += 5 + esInfoLen;
                }
            }
            continue;
        }

        // Fallback: if PMT was missing/non-standard, auto-detect video PID from PES stream_id 0xE0..0xEF
        if (videoPid == 0xFFFF && pusi && pid != 0x0000 && pid != pmtPid &&
            pay + 9 <= 188 && pkt[pay] == 0x00 && pkt[pay + 1] == 0x00 &&
            pkt[pay + 2] == 0x01 && (pkt[pay + 3] & 0xF0) == 0xE0) {
            videoPid = pid;
        }

        // Video elementary stream PES packets -> strip PES header and emit raw Annex-B H.264
        if (pid == videoPid) {
            size_t dataOff = pay;
            if (pusi && dataOff + 9 <= 188 &&
                pkt[dataOff] == 0x00 && pkt[dataOff + 1] == 0x00 && pkt[dataOff + 2] == 0x01) {
                uint8_t pesHdrLen = pkt[dataOff + 8];
                dataOff += 9 + pesHdrLen;
            }
            if (dataOff < 188) {
                h264Out.insert(h264Out.end(), pkt + dataOff, pkt + 188);
            }
        }
    }
}

VideoPlayer::VideoPlayer() = default;

VideoPlayer::~VideoPlayer() {
    close();
}

void VideoPlayer::setStatus(const std::string& s) {
    std::lock_guard<std::mutex> lk(stateMtx_);
    statusText_ = s;
}

std::string VideoPlayer::statusText() const {
    std::lock_guard<std::mutex> lk(stateMtx_);
    return statusText_;
}

void VideoPlayer::open(const EmbedVideo& video, bool autoLoop) {
    close();
    video_ = video;
    autoLoop_ = autoLoop;
    active_.store(true);
    stopReq_.store(false);
    paused_.store(false);
    restartReq_.store(false);
    buffering_.store(true);
    progress_.store(0.0f);
    hasGpuFrame_ = false;
    setStatus("Loading HLS stream...");

    // Compute clean even output dimensions fitting Top Screen (max 384x216, aligned to 16px for MVD)
    int vw = video.width > 0 ? video.width : 16;
    int vh = video.height > 0 ? video.height : 9;
    float aspect = static_cast<float>(vw) / static_cast<float>(vh);
    if (aspect >= 400.0f / 220.0f) {
        dispW_ = 384;
        dispH_ = static_cast<int>(std::round(384.0f / aspect));
    } else {
        dispH_ = 208;
        dispW_ = static_cast<int>(std::round(208.0f * aspect));
    }
    dispW_ = std::max(64, std::min(384, (dispW_ + 15) & ~15));
    dispH_ = std::max(64, std::min(224, (dispH_ + 15) & ~15));

#ifdef __3DS__
    if (!gpuTexReady_) {
        if (C3D_TexInit(&gpuTex_, 512, 256, GPU_RGB565)) {
            C3D_TexSetFilter(&gpuTex_, GPU_LINEAR, GPU_LINEAR);
            C3D_TexSetWrap(&gpuTex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            gpuTexReady_ = true;
        }
    }
    bool isNew3ds = false;
    APT_CheckNew3DS(&isNew3ds);
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    s32 vpPrio = std::min<s32>(0x3F, prio + 2);
    decodeThread_ = threadCreate(&VideoPlayer::threadEntry, this, 96 * 1024, vpPrio, isNew3ds ? 2 : -2, false);
#endif
}

void VideoPlayer::close() {
    stopReq_.store(true);
    active_.store(false);
#ifdef __3DS__
    if (decodeThread_) {
        threadJoin(decodeThread_, U64_MAX);
        threadFree(decodeThread_);
        decodeThread_ = nullptr;
    }
    if (gpuTexReady_) {
        C3D_TexDelete(&gpuTex_);
        gpuTexReady_ = false;
    }
    std::vector<uint16_t>().swap(uploadTiledRgb565_);
#endif
    hasGpuFrame_ = false;
    {
        std::lock_guard<std::mutex> lk(stateMtx_);
        std::vector<uint16_t>().swap(pendingTiledRgb565_);
        hasPendingFrame_ = false;
    }
}

void VideoPlayer::togglePause() {
    paused_.store(!paused_.load());
}

void VideoPlayer::restart() {
    restartReq_.store(true);
    paused_.store(false);
}

void VideoPlayer::update(float dt) {
    (void)dt;
#ifdef __3DS__
    if (!gpuTexReady_) return;
    int w = 0, h = 0;
    {
        std::lock_guard<std::mutex> lk(stateMtx_);
        if (!hasPendingFrame_) return;
        uploadTiledRgb565_.swap(pendingTiledRgb565_);
        w = pendingW_;
        h = pendingH_;
        hasPendingFrame_ = false;
    }
    if (!uploadTiledRgb565_.empty() && gpuTex_.data) {
        size_t bytes = uploadTiledRgb565_.size() * sizeof(uint16_t);
        std::memcpy(gpuTex_.data, uploadTiledRgb565_.data(), bytes);
        GSPGPU_FlushDataCache(gpuTex_.data, bytes);
        gpuSubtex_.width = static_cast<u16>(w);
        gpuSubtex_.height = static_cast<u16>(h);
        gpuSubtex_.left = 0.0f;
        gpuSubtex_.top = 1.0f;
        gpuSubtex_.right = static_cast<float>(w) / 512.0f;
        gpuSubtex_.bottom = 1.0f - static_cast<float>(h) / 256.0f;
        gpuImage_.tex = &gpuTex_;
        gpuImage_.subtex = &gpuSubtex_;
        hasGpuFrame_ = true;
    }
#endif
}

void VideoPlayer::threadEntry(void* arg) {
    static_cast<VideoPlayer*>(arg)->decodeLoop();
}

void VideoPlayer::decodeLoop() {
#ifdef __3DS__
    HttpClient http;
    http.setTimeoutSeconds(18);

    // 1) Fetch HLS master playlist & select lowest-bandwidth H.264 stream + parse RESOLUTION=WxH
    auto masterResp = http.get(video_.playlistUrl, {}, &stopReq_);
    if (stopReq_.load()) return;
    if (!masterResp.ok()) {
        buffering_.store(false);
        setStatus("Video playlist error: " + masterResp.error);
        return;
    }

    int srcW = video_.width > 0 ? video_.width : 640;
    int srcH = video_.height > 0 ? video_.height : 360;
    std::string variantUrl = selectHlsVariant(masterResp.body, video_.playlistUrl);
    {
        // Parse RESOLUTION=WxH associated with the lowest-bandwidth stream
        int bestBw = INT_MAX;
        size_t pos = 0;
        while (pos < masterResp.body.size()) {
            size_t nl = masterResp.body.find('\n', pos);
            std::string line = trimLine(nl == std::string::npos ? masterResp.body.substr(pos)
                                                                : masterResp.body.substr(pos, nl - pos));
            pos = (nl == std::string::npos) ? masterResp.body.size() : nl + 1;
            if (line.compare(0, 18, "#EXT-X-STREAM-INF:") == 0) {
                int bw = 1000000;
                size_t bwPos = line.find("BANDWIDTH=");
                if (bwPos != std::string::npos) bw = std::atoi(line.c_str() + bwPos + 10);
                size_t resPos = line.find("RESOLUTION=");
                if (resPos != std::string::npos && bw < bestBw) {
                    int rw = 0, rh = 0;
                    if (std::sscanf(line.c_str() + resPos + 11, "%dx%d", &rw, &rh) == 2 && rw > 0 && rh > 0) {
                        bestBw = bw;
                        srcW = rw;
                        srcH = rh;
                    }
                }
            }
        }
    }
    // Align MVD input dimensions to 16px macroblocks
    u32 inW = static_cast<u32>(std::max(64, std::min(1280, (srcW + 15) & ~15)));
    u32 inH = static_cast<u32>(std::max(64, std::min(720, (srcH + 15) & ~15)));

    std::string segPlaylist = masterResp.body;
    std::string segBase = video_.playlistUrl;
    if (!variantUrl.empty()) {
        auto varResp = http.get(variantUrl, {}, &stopReq_);
        if (stopReq_.load()) return;
        if (varResp.ok()) {
            segPlaylist = varResp.body;
            segBase = variantUrl;
        }
    }

    auto segments = parseHlsSegments(segPlaylist, segBase);
    if (segments.empty()) {
        buffering_.store(false);
        setStatus("No playable HLS video segments found");
        return;
    }

    // 2) Initialize New 3DS Hardware H.264 MVD Decoder
    Result ret = mvdstdInit(MVDMODE_VIDEOPROCESSING, MVD_INPUT_H264, MVD_OUTPUT_RGB565,
                            MVD_DEFAULT_WORKBUF_SIZE, nullptr);
    if (R_FAILED(ret)) {
        buffering_.store(false);
        char errBuf[64];
        std::snprintf(errBuf, sizeof(errBuf), "MVD init failed (0x%08X)", static_cast<unsigned>(ret));
        setStatus(errBuf);
        return;
    }

    u8* nalBuf = static_cast<u8*>(linearMemAlign(512 * 1024, 0x40));
    u16* outRgb = static_cast<u16*>(linearMemAlign(512 * 256 * sizeof(u16), 0x40));
    if (!nalBuf || !outRgb) {
        if (nalBuf) linearFree(nalBuf);
        if (outRgb) linearFree(outRgb);
        mvdstdExit();
        buffering_.store(false);
        setStatus("Out of linear RAM for video buffer");
        return;
    }

    MVDSTD_Config config{};
    mvdstdGenerateDefaultConfig(&config, inW, inH,
                                static_cast<u32>(dispW_), static_cast<u32>(dispH_),
                                nullptr, reinterpret_cast<u32*>(outRgb), reinterpret_cast<u32*>(outRgb));
    MVDSTD_SetConfig(&config);

    std::vector<uint8_t> tsBytes;
    std::vector<uint8_t> h264Bytes;
    std::vector<uint16_t> tiledFrame;
    std::vector<size_t> nalStarts;
    // Keep a small first segment in memory so restart and looping can begin immediately.
    constexpr size_t kReplayCacheLimit = 1024 * 1024;
    std::vector<uint8_t> firstSegment;

    do {
        restartReq_.store(false);
        int totalDecodedFrames = 0;
        Result lastProcRet = 0;
        Result lastRendRet = 0;
        size_t totalNals = 0;

        for (size_t sIdx = 0; sIdx < segments.size() && !stopReq_.load() && !restartReq_.load(); ++sIdx) {
            bool useCachedSegment = sIdx == 0 && !firstSegment.empty();
            if (!useCachedSegment) {
                buffering_.store(true);
                setStatus("Streaming segment " + std::to_string(sIdx + 1) + "/" + std::to_string(segments.size()));
                auto sResp = http.downloadBytes(segments[sIdx], tsBytes, 4 * 1024 * 1024, &stopReq_);
                if (stopReq_.load() || restartReq_.load()) break;
                if (!sResp.ok() || tsBytes.empty()) continue;
            }

            demuxMpegTsH264(useCachedSegment ? firstSegment : tsBytes, h264Bytes);
            if (h264Bytes.size() < 8) {
                setStatus("Segment " + std::to_string(sIdx + 1) + " has no H.264 TS stream");
                continue;
            }
            if (sIdx == 0 && !useCachedSegment && tsBytes.capacity() <= kReplayCacheLimit) {
                firstSegment.swap(tsBytes);
            }
            buffering_.store(false);
            setStatus("Playing (" + std::to_string(sIdx + 1) + "/" + std::to_string(segments.size()) + ")");

            // Walk Annex-B NAL units (00 00 01 or 00 00 00 01)
            nalStarts.clear();
            for (size_t i = 0; i + 4 < h264Bytes.size(); ++i) {
                if (h264Bytes[i] == 0x00 && h264Bytes[i + 1] == 0x00) {
                    if (h264Bytes[i + 2] == 0x01) {
                        nalStarts.push_back(i);
                        i += 2;
                    } else if (h264Bytes[i + 2] == 0x00 && h264Bytes[i + 3] == 0x01) {
                        nalStarts.push_back(i);
                        i += 3;
                    }
                }
            }
            totalNals += nalStarts.size();

            uint64_t lastFrameMs = monotonicMs();
            for (size_t n = 0; n < nalStarts.size() && !stopReq_.load() && !restartReq_.load(); ++n) {
                while (paused_.load() && !stopReq_.load() && !restartReq_.load()) {
                    svcSleepThread(30 * 1000 * 1000LL);
                }
                if (stopReq_.load() || restartReq_.load()) break;

                size_t start = nalStarts[n];
                size_t end = (n + 1 < nalStarts.size()) ? nalStarts[n + 1] : h264Bytes.size();
                size_t nalLen = end - start;
                if (nalLen < 4 || nalLen > 512 * 1024) continue;

                // Strip leading 0x00 if 4-byte start code -> MVD expects 3-byte 00 00 01 prefix
                if (h264Bytes[start] == 0x00 && h264Bytes[start + 1] == 0x00 &&
                    h264Bytes[start + 2] == 0x00 && h264Bytes[start + 3] == 0x01) {
                    start += 1;
                    nalLen -= 1;
                }

                // Skip AUD (9) and Filler (12) delimiter NAL units
                uint8_t nalType = h264Bytes[start + 3] & 0x1F;
                if (nalType == 9 || nalType == 12) continue;

                std::memcpy(nalBuf, h264Bytes.data() + start, nalLen);
                GSPGPU_FlushDataCache(nalBuf, nalLen);

                MVDSTD_ProcessNALUnitOut tmpOut{};
                void* mvdInBuf = osConvertOldLINEARMemToNew(nalBuf);
                ret = mvdstdProcessVideoFrame(mvdInBuf ? mvdInBuf : nalBuf, nalLen, 0, &tmpOut);
                lastProcRet = ret;
                if (!MVD_CHECKNALUPROC_SUCCESS(ret)) continue;

                // Render on any picture-ready status (OK, FRAMEREADY, NALUPROCFLAG — matches devkitPro example)
                if (ret != MVD_STATUS_PARAMSET && ret != MVD_STATUS_INCOMPLETEPROCESSING) {
                    config.physaddr_outdata0 = osConvertVirtToPhys(outRgb);
                    Result r2 = mvdstdRenderVideoFrame(&config, true);
                    lastRendRet = r2;
                    if (r2 == MVD_STATUS_OK || r2 == 0) {
                        GSPGPU_InvalidateDataCache(outRgb, static_cast<size_t>(dispW_) * dispH_ * sizeof(u16));
                        swizzleRgb565ToTex512x256(outRgb, dispW_, dispH_, tiledFrame);
                        {
                            std::lock_guard<std::mutex> lk(stateMtx_);
                            pendingTiledRgb565_.swap(tiledFrame);
                            pendingW_ = dispW_;
                            pendingH_ = dispH_;
                            hasPendingFrame_ = true;
                        }
                        totalDecodedFrames++;
                        // Pace playback cleanly (~30fps)
                        uint64_t nowMs = monotonicMs();
                        if (nowMs - lastFrameMs < 33) {
                            svcSleepThread(static_cast<s64>(33 - (nowMs - lastFrameMs)) * 1000 * 1000LL);
                        }
                        lastFrameMs = monotonicMs();
                    }
                }
                float segProg = (static_cast<float>(sIdx) + static_cast<float>(n) / std::max<size_t>(1, nalStarts.size()))
                                / static_cast<float>(segments.size());
                progress_.store(segProg);
            }
        }
        if (!stopReq_.load() && !restartReq_.load() && !autoLoop_) {
            progress_.store(1.0f);
            if (totalDecodedFrames == 0) {
                char diag[96];
                std::snprintf(diag, sizeof(diag), "No video frames (nals=%u p=0x%X r=0x%X)",
                              static_cast<unsigned>(totalNals),
                              static_cast<unsigned>(lastProcRet),
                              static_cast<unsigned>(lastRendRet));
                setStatus(diag);
            } else {
                setStatus("Finished (Press A to replay)");
            }
            // Wait until user restarts or closes
            while (!stopReq_.load() && !restartReq_.load()) {
                svcSleepThread(40 * 1000 * 1000LL);
            }
        }
    } while (!stopReq_.load());

    linearFree(nalBuf);
    linearFree(outRgb);
    mvdstdExit();
#endif
}

} // namespace moonsky
