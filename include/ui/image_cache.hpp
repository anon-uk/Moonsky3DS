#pragma once

#include "core/thread_pool.hpp"

#include <cstdint>
#include <list>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef __3DS__
#include <citro2d.h>
#include <citro3d.h>
#endif

namespace moonsky {

struct CachedImageFrame {
    int delayMs = 100;
#ifdef __3DS__
    C3D_Tex tex{};
    Tex3DS_SubTexture subtex{};
    C2D_Image image{};
#endif
};

struct CachedImage {
    std::string url;
    int origW = 0;
    int origH = 0;
    int texW = 0;
    int texH = 0;
    bool ready = false;
    uint64_t retryAtMs = 0;
    bool isAnimated = false;
    float fadeAlpha = 0.0f;

    // Multi-frame animation support (for real animated GIFs!)
    std::vector<CachedImageFrame> frames;
    size_t currentFrame = 0;
    float frameTimerMs = 0.0f;
    std::list<std::string>::iterator lruIt;

#ifdef __3DS__
    const C2D_Image& currentImage() const {
        return frames[currentFrame < frames.size() ? currentFrame : 0].image;
    }
#endif
};

class HttpClient;

class ImageCache {
public:
    explicit ImageCache(WorkerQueue& worker, size_t maxEntries = 128);
    ~ImageCache();

    // Request image/GIF by URL; returns pointer if already GPU-ready, else schedules async download+decode
    CachedImage* getOrRequest(const std::string& url, int maxDim = 256, bool circularMask = false,
                              const std::string& fallbackUrl = {});

    // Must be called each frame on main thread to advance GIF animations & fade-ins
    void update(float dt);
    void setAnimateGifs(bool enabled) { animateGifs_ = enabled; }

    // Free all GPU textures
    void clearGpuCache();

    // Save raw image bytes from URL/cache to SD downloads directory
    bool saveToDownloads(const std::string& url, std::string& savedPathOut);

private:
    struct DecodedFrame {
        int delayMs = 100;
        std::vector<uint32_t> tiledAbgr;
    };

    struct DecodedUpload {
        std::string key;
        std::string url;
        int imgW = 0;
        int imgH = 0;
        int texW = 0;
        int texH = 0;
        std::vector<DecodedFrame> frames;
        bool retryable = false;
    };

    WorkerQueue& worker_;
    HttpClient* workerHttp_ = nullptr; // Used solely on image worker thread for TLS keep-alive!
    size_t maxEntries_;
    size_t textureBytes_ = 0;
    bool animateGifs_ = true;

    std::list<std::string> lru_;
    std::unordered_map<std::string, CachedImage*> map_;
    std::unordered_set<std::string> inflight_;

    void evictIfNeeded();
    void evictOldest();
    void freeEntry(CachedImage* e);
    bool loadDecodedImage(const std::string& url, int maxDim, bool circularMask, DecodedUpload& up);
    static bool decodeBytes(const std::vector<uint8_t>& raw, int maxDim, bool circularMask, DecodedUpload& up);
    void uploadDecoded(DecodedUpload&& up);
};

} // namespace moonsky
