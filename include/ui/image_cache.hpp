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

struct CachedImage {
    std::string url;
    int origW = 0;
    int origH = 0;
    int texW = 0;
    int texH = 0;
    bool ready = false;
    bool failed = false;
    float fadeAlpha = 0.0f; // Smooth M3E Effects fade-in once loaded

#ifdef __3DS__
    C3D_Tex tex{};
    Tex3DS_SubTexture subtex{};
    C2D_Image image{};
#endif
};

class ImageCache {
public:
    explicit ImageCache(WorkerQueue& worker, size_t maxEntries = 48);
    ~ImageCache();

    // Request image by URL; returns pointer if already GPU-ready, else schedules async download+decode
    CachedImage* getOrRequest(const std::string& url, int maxDim = 256, bool circularMask = false);

    // Must be called each frame on main thread to upload finished CPU-decoded textures to GPU & fade in
    void update(float dt);

    // Free all GPU textures (e.g. on logout or clear cache)
    void clearGpuCache();

    // Save raw image bytes from URL/cache to SD downloads directory
    bool saveToDownloads(const std::string& url, std::string& savedPathOut);

private:
    struct DecodedUpload {
        std::string key;
        std::string url;
        int imgW = 0;
        int imgH = 0;
        int texW = 0;
        int texH = 0;
        std::vector<uint32_t> tiledAbgr; // Pre-swizzled PICA200 8x8 Morton buffer
        bool ok = false;
    };

    WorkerQueue& worker_;
    size_t maxEntries_;

    std::list<std::string> lru_;
    std::unordered_map<std::string, CachedImage*> map_;
    std::unordered_set<std::string> inflight_;

    void evictIfNeeded();
    void freeEntry(CachedImage* e);
    void uploadDecoded(DecodedUpload&& up);
};

} // namespace moonsky
