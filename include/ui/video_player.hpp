#pragma once

#include "atproto/models.hpp"
#include "core/thread_pool.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#ifdef __3DS__
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#endif

namespace moonsky {

// Hardware-accelerated New 3DS HLS H.264 Video & Bluesky GIF-Video Player (mvd:STD)
class VideoPlayer {
public:
    VideoPlayer();
    ~VideoPlayer();

    void open(const EmbedVideo& video, bool autoLoop = false);
    void close();
    void togglePause();
    void restart();

    // Call every frame on the main thread to upload latest decoded RGB565 frame to GPU
    void update(float dt);

    bool isActive() const { return active_.load(); }
    bool isPaused() const { return paused_.load(); }
    bool hasFrame() const { return hasGpuFrame_; }
    bool isBuffering() const { return buffering_.load(); }
    std::string statusText() const;
    float progress() const { return progress_.load(); }
    const EmbedVideo& video() const { return video_; }
    int frameWidth() const { return dispW_; }
    int frameHeight() const { return dispH_; }

#ifdef __3DS__
    const C2D_Image& frameImage() const { return gpuImage_; }
#endif

    // Exposed static helpers for host unit testing
    static std::string selectHlsVariant(const std::string& masterM3u8, const std::string& baseUrl);
    static std::vector<std::string> parseHlsSegments(const std::string& variantM3u8, const std::string& baseUrl);
    static void demuxMpegTsH264(const std::vector<uint8_t>& tsData, std::vector<uint8_t>& h264Out);

private:
    EmbedVideo video_;
    bool autoLoop_ = false;
    std::atomic<bool> active_{false};
    std::atomic<bool> stopReq_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> restartReq_{false};
    std::atomic<bool> buffering_{false};
    std::atomic<float> progress_{0.0f};

    mutable std::mutex stateMtx_;
    std::string statusText_;
    std::vector<uint16_t> pendingTiledRgb565_;
    int pendingW_ = 0;
    int pendingH_ = 0;
    bool hasPendingFrame_ = false;

    int dispW_ = 320;
    int dispH_ = 180;
    bool hasGpuFrame_ = false;

#ifdef __3DS__
    Thread decodeThread_ = nullptr;
    std::vector<uint16_t> uploadTiledRgb565_; // Reused by the UI thread between texture uploads.
    C3D_Tex gpuTex_{};
    Tex3DS_SubTexture gpuSubtex_{};
    C2D_Image gpuImage_{};
    bool gpuTexReady_ = false;
#endif

    void setStatus(const std::string& s);
    static void threadEntry(void* arg);
    void decodeLoop();
};

} // namespace moonsky
