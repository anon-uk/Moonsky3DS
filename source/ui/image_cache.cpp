#include "ui/image_cache.hpp"
#include "core/http_client.hpp"
#include "core/storage.hpp"
#include "ui/emoji.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>

#ifdef __3DS__
#include <csetjmp>
#include <gif_lib.h>
#include <jpeglib.h>
#include <png.h>
#endif

namespace moonsky {

namespace {

int nextPow2(int v) {
    int p = 8;
    while (p < v && p < 512) p <<= 1;
    return p;
}

inline uint32_t mortonTileOffset(uint32_t x, uint32_t y) {
    static const uint8_t kLut[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    return kLut[x & 7] | (kLut[y & 7] << 1);
}

#ifdef __3DS__
struct SafeJpegErr {
    struct jpeg_error_mgr pub;
    jmp_buf setjmpBuf;
};

void safeJpegErrorExit(j_common_ptr cinfo) {
    auto* myerr = reinterpret_cast<SafeJpegErr*>(cinfo->err);
    longjmp(myerr->setjmpBuf, 1);
}

bool decodeJpegRgba(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba, int& w, int& h) {
    struct jpeg_decompress_struct cinfo;
    SafeJpegErr jerr;
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = safeJpegErrorExit;
    if (setjmp(jerr.setjmpBuf)) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, data, static_cast<unsigned long>(size));
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    if (cinfo.image_width > 1024 || cinfo.image_height > 1024) {
        cinfo.scale_num = 1;
        cinfo.scale_denom = 4;
    } else if (cinfo.image_width > 512 || cinfo.image_height > 512) {
        cinfo.scale_num = 1;
        cinfo.scale_denom = 2;
    }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    w = static_cast<int>(cinfo.output_width);
    h = static_cast<int>(cinfo.output_height);
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    rgba.resize(static_cast<size_t>(w) * h * 4);
    std::vector<uint8_t> rowBuf(static_cast<size_t>(w) * 3);
    while (cinfo.output_scanline < cinfo.output_height) {
        JSAMPROW rowPtr = rowBuf.data();
        jpeg_read_scanlines(&cinfo, &rowPtr, 1);
        uint8_t* dst = rgba.data() + static_cast<size_t>(cinfo.output_scanline - 1) * w * 4;
        for (int x = 0; x < w; ++x) {
            dst[x * 4 + 0] = rowBuf[x * 3 + 0];
            dst[x * 4 + 1] = rowBuf[x * 3 + 1];
            dst[x * 4 + 2] = rowBuf[x * 3 + 2];
            dst[x * 4 + 3] = 255;
        }
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    return true;
}

struct PngMemReader {
    const uint8_t* data;
    size_t size;
    size_t offset;
};

void pngReadFn(png_structp pngPtr, png_bytep out, png_size_t len) {
    auto* r = static_cast<PngMemReader*>(png_get_io_ptr(pngPtr));
    if (!r || r->offset + len > r->size) {
        png_error(pngPtr, "EOF");
        return;
    }
    std::memcpy(out, r->data + r->offset, len);
    r->offset += len;
}

bool decodePngRgba(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba, int& w, int& h) {
    if (size < 8 || png_sig_cmp(data, 0, 8) != 0) return false;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) return false;
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }
    PngMemReader reader{data, size, 0};
    png_set_read_fn(png, &reader, pngReadFn);
    png_read_info(png, info);

    w = static_cast<int>(png_get_image_width(png, info));
    h = static_cast<int>(png_get_image_height(png, info));
    png_byte colorType = png_get_color_type(png, info);
    png_byte bitDepth = png_get_bit_depth(png, info);

    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) {
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }
    if (bitDepth == 16) png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    rgba.resize(static_cast<size_t>(w) * h * 4);
    std::vector<png_bytep> rows(static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) rows[y] = rgba.data() + static_cast<size_t>(y) * w * 4;
    png_read_image(png, rows.data());
    png_destroy_read_struct(&png, &info, nullptr);
    return true;
}

struct GifMemReader {
    const uint8_t* data;
    size_t size;
    size_t offset;
};

int gifReadFn(GifFileType* gif, GifByteType* buf, int count) {
    auto* r = static_cast<GifMemReader*>(gif->UserData);
    if (!r || r->offset >= r->size) return 0;
    int avail = static_cast<int>(std::min<size_t>(static_cast<size_t>(count), r->size - r->offset));
    std::memcpy(buf, r->data + r->offset, static_cast<size_t>(avail));
    r->offset += static_cast<size_t>(avail);
    return avail;
}

struct RawGifFrame {
    std::vector<uint8_t> rgba;
    int delayMs = 100;
};

bool decodeGifFrames(const uint8_t* data, size_t size, std::vector<RawGifFrame>& outFrames, int& w, int& h) {
    if (size < 6 || (std::memcmp(data, "GIF87a", 6) != 0 && std::memcmp(data, "GIF89a", 6) != 0)) {
        return false;
    }
    GifMemReader reader{data, size, 0};
    int err = 0;
    GifFileType* gif = DGifOpen(&reader, gifReadFn, &err);
    if (!gif) return false;

    if (DGifSlurp(gif) != GIF_OK || gif->ImageCount <= 0 ||
        gif->SWidth <= 0 || gif->SHeight <= 0 || gif->SWidth > 1024 || gif->SHeight > 1024) {
        DGifCloseFile(gif, &err);
        return false;
    }

    w = gif->SWidth;
    h = gif->SHeight;
    std::vector<uint8_t> canvas(static_cast<size_t>(w) * h * 4, 0);
    std::vector<uint8_t> prevCanvas = canvas;

    // Cap frames cleanly for smooth 3DS GPU memory usage (skip every Nth frame if very long GIF)
    int maxFrames = 36;
    int stride = std::max(1, (gif->ImageCount + maxFrames - 1) / maxFrames);

    for (int i = 0; i < gif->ImageCount; ++i) {
        const SavedImage& img = gif->SavedImages[i];
        const GifImageDesc& desc = img.ImageDesc;
        const ColorMapObject* cmap = desc.ColorMap ? desc.ColorMap : gif->SColorMap;
        if (!cmap || !img.RasterBits) continue;

        GraphicsControlBlock gcb{};
        gcb.DisposalMode = DISPOSAL_UNSPECIFIED;
        gcb.DelayTime = 10;
        gcb.TransparentColor = NO_TRANSPARENT_COLOR;
        DGifSavedExtensionToGCB(gif, i, &gcb);

        if (gcb.DisposalMode == DISPOSE_PREVIOUS) {
            prevCanvas = canvas;
        }

        for (int row = 0; row < desc.Height; ++row) {
            int dy = desc.Top + row;
            if (dy < 0 || dy >= h) continue;
            for (int col = 0; col < desc.Width; ++col) {
                int dx = desc.Left + col;
                if (dx < 0 || dx >= w) continue;
                uint8_t idx = img.RasterBits[row * desc.Width + col];
                if (gcb.TransparentColor != NO_TRANSPARENT_COLOR && idx == gcb.TransparentColor) {
                    continue;
                }
                if (idx >= cmap->ColorCount) continue;
                const GifColorType& c = cmap->Colors[idx];
                uint8_t* p = canvas.data() + (static_cast<size_t>(dy) * w + dx) * 4;
                p[0] = c.Red;
                p[1] = c.Green;
                p[2] = c.Blue;
                p[3] = 255;
            }
        }

        if (i % stride == 0) {
            RawGifFrame rf;
            rf.rgba = canvas;
            int ms = gcb.DelayTime * 10 * stride;
            rf.delayMs = (ms < 30) ? 80 : ms;
            outFrames.push_back(std::move(rf));
        }

        if (gcb.DisposalMode == DISPOSE_BACKGROUND) {
            for (int row = 0; row < desc.Height; ++row) {
                int dy = desc.Top + row;
                if (dy < 0 || dy >= h) continue;
                for (int col = 0; col < desc.Width; ++col) {
                    int dx = desc.Left + col;
                    if (dx < 0 || dx >= w) continue;
                    uint8_t* p = canvas.data() + (static_cast<size_t>(dy) * w + dx) * 4;
                    p[0] = p[1] = p[2] = p[3] = 0;
                }
            }
        } else if (gcb.DisposalMode == DISPOSE_PREVIOUS) {
            canvas = prevCanvas;
        }
    }

    DGifCloseFile(gif, &err);
    return !outFrames.empty();
}
#endif

void resizeAndSwizzle(const std::vector<uint8_t>& srcRgba, int srcW, int srcH,
                      int maxDim, bool circularMask,
                      int& outImgW, int& outImgH, int& outTexW, int& outTexH,
                      std::vector<uint32_t>& outTiled) {
    float scale = 1.0f;
    int maxSide = std::max(srcW, srcH);
    if (maxSide > maxDim) {
        scale = static_cast<float>(maxDim) / static_cast<float>(maxSide);
    }
    outImgW = std::max(1, std::min(512, static_cast<int>(std::round(srcW * scale))));
    outImgH = std::max(1, std::min(512, static_cast<int>(std::round(srcH * scale))));
    outTexW = nextPow2(outImgW);
    outTexH = nextPow2(outImgH);

    outTiled.assign(static_cast<size_t>(outTexW) * outTexH, 0u);

    float cx = outImgW * 0.5f;
    float cy = outImgH * 0.5f;
    float rad = std::min(cx, cy) - 0.5f;
    uint32_t tilesPerRow = static_cast<uint32_t>(outTexW) / 8;

    for (int y = 0; y < outImgH; ++y) {
        float sy = (static_cast<float>(y) + 0.5f) * static_cast<float>(srcH) / static_cast<float>(outImgH) - 0.5f;
        int iy = std::max(0, std::min(srcH - 1, static_cast<int>(std::round(sy))));

        // PICA200 tiled textures map row 0 to V=1.0 (subtex.top), so do not flip Y
        uint32_t dstY = static_cast<uint32_t>(y);
        uint32_t tileY = dstY >> 3;

        for (int x = 0; x < outImgW; ++x) {
            float sx = (static_cast<float>(x) + 0.5f) * static_cast<float>(srcW) / static_cast<float>(outImgW) - 0.5f;
            int ix = std::max(0, std::min(srcW - 1, static_cast<int>(std::round(sx))));

            const uint8_t* p = srcRgba.data() + (static_cast<size_t>(iy) * srcW + ix) * 4;
            uint8_t r = p[0], g = p[1], b = p[2], a = p[3];

            if (circularMask) {
                float dx = (x + 0.5f) - cx;
                float dy = (y + 0.5f) - cy;
                float d = std::sqrt(dx * dx + dy * dy);
                if (d > rad + 0.7f) {
                    a = 0;
                } else if (d > rad - 0.7f) {
                    float edge = (rad + 0.7f - d) / 1.4f;
                    a = static_cast<uint8_t>(a * std::max(0.0f, std::min(1.0f, edge)));
                }
            }

            uint32_t abgr = (static_cast<uint32_t>(r) << 24) |
                            (static_cast<uint32_t>(g) << 16) |
                            (static_cast<uint32_t>(b) << 8)  |
                            static_cast<uint32_t>(a);

            uint32_t ux = static_cast<uint32_t>(x);
            uint32_t tileIdx = tileY * tilesPerRow + (ux >> 3);
            uint32_t idx = (tileIdx << 6) + mortonTileOffset(ux, dstY);
            outTiled[idx] = abgr;
        }
    }
}

} // namespace

ImageCache::ImageCache(WorkerQueue& worker, size_t maxEntries)
    : worker_(worker), workerHttp_(new HttpClient()), maxEntries_(maxEntries) {
    workerHttp_->setTimeoutSeconds(12);
}

ImageCache::~ImageCache() {
    clearGpuCache();
    delete workerHttp_;
    workerHttp_ = nullptr;
}

void ImageCache::freeEntry(CachedImage* e) {
    if (!e) return;
#ifdef __3DS__
    for (auto& fr : e->frames) {
        C3D_TexDelete(&fr.tex);
    }
#endif
    delete e;
}

void ImageCache::clearGpuCache() {
    for (auto& kv : map_) {
        freeEntry(kv.second);
    }
    map_.clear();
    lru_.clear();
    inflight_.clear();
}

void ImageCache::evictIfNeeded() {
    while (map_.size() > maxEntries_ && !lru_.empty()) {
        std::string oldest = lru_.back();
        lru_.pop_back();
        auto it = map_.find(oldest);
        if (it != map_.end()) {
            freeEntry(it->second);
            map_.erase(it);
        }
    }
}

CachedImage* ImageCache::getOrRequest(const std::string& rawUrl, int maxDim, bool circularMask) {
    if (rawUrl.empty()) return nullptr;
    std::string url = normalizeImageUrlFor3ds(rawUrl);
    std::string key = url + "#" + std::to_string(maxDim) + (circularMask ? "#c" : "#r");

    auto it = map_.find(key);
    if (it != map_.end()) {
        // O(1) LRU promotion (zero allocation!)
        lru_.splice(lru_.begin(), lru_, it->second->lruIt);
        return it->second->ready ? it->second : nullptr;
    }

    if (inflight_.count(key) > 0) return nullptr;
    if (inflight_.size() >= 24) return nullptr;
    inflight_.insert(key);

    worker_.enqueue([this, url, key, maxDim, circularMask]() {
        std::vector<uint8_t> raw;
        std::string diskPath = Storage::cacheKeyForUrl(url);
        bool haveBytes = Storage::readBinaryFile(diskPath, raw, 4 * 1024 * 1024);

        if (!haveBytes && workerHttp_) {
            auto resp = workerHttp_->downloadBytes(url, raw, 4 * 1024 * 1024);
            if (resp.ok() && !raw.empty()) {
                haveBytes = true;
                Storage::writeBinaryFile(diskPath, raw);
            }
        }

        auto up = std::make_shared<DecodedUpload>();
        up->key = key;
        up->url = url;

#ifdef __3DS__
        if (haveBytes && raw.size() >= 6) {
            if (std::memcmp(raw.data(), "GIF87a", 6) == 0 || std::memcmp(raw.data(), "GIF89a", 6) == 0) {
                std::vector<RawGifFrame> gifFrames;
                int w = 0, h = 0;
                if (decodeGifFrames(raw.data(), raw.size(), gifFrames, w, h)) {
                    int gifDim = std::min(maxDim, 192); // keep multi-frame animated GIFs crisp & fast
                    for (const auto& gf : gifFrames) {
                        DecodedFrame df;
                        df.delayMs = gf.delayMs;
                        resizeAndSwizzle(gf.rgba, w, h, gifDim, circularMask,
                                         up->imgW, up->imgH, up->texW, up->texH, df.tiledAbgr);
                        up->frames.push_back(std::move(df));
                    }
                    up->ok = !up->frames.empty();
                }
            } else {
                std::vector<uint8_t> rgba;
                int w = 0, h = 0;
                bool dec = false;
                if (raw[0] == 0x89 && raw[1] == 0x50 && raw[2] == 0x4E && raw[3] == 0x47) {
                    dec = decodePngRgba(raw.data(), raw.size(), rgba, w, h);
                } else if (raw[0] == 0xFF && raw[1] == 0xD8) {
                    dec = decodeJpegRgba(raw.data(), raw.size(), rgba, w, h);
                } else {
                    dec = decodeJpegRgba(raw.data(), raw.size(), rgba, w, h) ||
                          decodePngRgba(raw.data(), raw.size(), rgba, w, h);
                }
                if (dec) {
                    DecodedFrame df;
                    df.delayMs = 0;
                    resizeAndSwizzle(rgba, w, h, maxDim, circularMask,
                                     up->imgW, up->imgH, up->texW, up->texH, df.tiledAbgr);
                    up->frames.push_back(std::move(df));
                    up->ok = true;
                }
            }
        }
#endif

        worker_.postToMain([this, up]() {
            inflight_.erase(up->key);
            uploadDecoded(std::move(*up));
        });
    });

    return nullptr;
}

void ImageCache::uploadDecoded(DecodedUpload&& up) {
    if (map_.count(up.key) > 0) return;

    auto* entry = new CachedImage();
    entry->url = up.url;
    entry->origW = up.imgW;
    entry->origH = up.imgH;
    entry->texW = up.texW;
    entry->texH = up.texH;

#ifdef __3DS__
    if (up.ok && !up.frames.empty()) {
        entry->frames.resize(up.frames.size());
        size_t initCount = 0;
        bool allOk = true;
        for (size_t i = 0; i < up.frames.size(); ++i) {
            auto& dst = entry->frames[i];
            dst.delayMs = up.frames[i].delayMs;
            if (!C3D_TexInit(&dst.tex, static_cast<u16>(up.texW), static_cast<u16>(up.texH), GPU_RGBA8)) {
                allOk = false;
                break;
            }
            initCount = i + 1;
            C3D_TexSetFilter(&dst.tex, GPU_LINEAR, GPU_LINEAR);
            C3D_TexSetWrap(&dst.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            std::memcpy(dst.tex.data, up.frames[i].tiledAbgr.data(),
                        up.frames[i].tiledAbgr.size() * sizeof(uint32_t));
            GSPGPU_FlushDataCache(dst.tex.data, up.frames[i].tiledAbgr.size() * sizeof(uint32_t));

            dst.subtex.width = static_cast<u16>(up.imgW);
            dst.subtex.height = static_cast<u16>(up.imgH);
            dst.subtex.left = 0.0f;
            dst.subtex.top = 1.0f;
            dst.subtex.right = static_cast<float>(up.imgW) / static_cast<float>(up.texW);
            dst.subtex.bottom = 1.0f - static_cast<float>(up.imgH) / static_cast<float>(up.texH);
            dst.image.tex = &dst.tex;
            dst.image.subtex = &dst.subtex;
        }
        if (allOk) {
            entry->ready = true;
            entry->isAnimated = (entry->frames.size() > 1);
            entry->fadeAlpha = 0.0f;
        } else {
            for (size_t k = 0; k < initCount; ++k) C3D_TexDelete(&entry->frames[k].tex);
            entry->frames.clear();
            entry->failed = true;
        }
    } else {
        entry->failed = true;
    }
#else
    entry->failed = !up.ok;
#endif

    lru_.push_front(up.key);
    entry->lruIt = lru_.begin();
    map_[up.key] = entry;
    evictIfNeeded();
}

void ImageCache::update(float dt) {
    float dtMs = dt * 1000.0f;
    for (auto& kv : map_) {
        CachedImage* e = kv.second;
        if (!e->ready) continue;
        if (e->fadeAlpha < 1.0f) {
            e->fadeAlpha = std::min(1.0f, e->fadeAlpha + dt * 6.0f);
        }
        if (e->isAnimated && e->frames.size() > 1) {
            e->frameTimerMs += dtMs;
            int delay = std::max(30, e->frames[e->currentFrame].delayMs);
            if (e->frameTimerMs >= static_cast<float>(delay)) {
                e->frameTimerMs -= static_cast<float>(delay);
                e->currentFrame = (e->currentFrame + 1) % e->frames.size();
            }
        }
    }
}

bool ImageCache::saveToDownloads(const std::string& rawUrl, std::string& savedPathOut) {
    if (rawUrl.empty()) return false;
    std::string url = normalizeImageUrlFor3ds(rawUrl);
    std::vector<uint8_t> raw;
    std::string cachePath = Storage::cacheKeyForUrl(url);
    if (!Storage::readBinaryFile(cachePath, raw, 4 * 1024 * 1024)) {
        HttpClient http;
        auto resp = http.downloadBytes(url, raw, 4 * 1024 * 1024);
        if (!resp.ok() || raw.empty()) return false;
    }
    std::string ext = ".jpg";
    if (raw.size() >= 6 && std::memcmp(raw.data(), "GIF8", 4) == 0) ext = ".gif";
    else if (raw.size() >= 4 && raw[0] == 0x89 && raw[1] == 0x50) ext = ".png";
    char fname[64];
    std::snprintf(fname, sizeof(fname), "moonsky_%llu%s",
                  static_cast<unsigned long long>(std::time(nullptr)), ext.c_str());
    savedPathOut = Storage::downloadsDir() + "/" + fname;
    return Storage::writeBinaryFile(savedPathOut, raw);
}

} // namespace moonsky
