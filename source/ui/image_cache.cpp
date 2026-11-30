#include "ui/image_cache.hpp"
#include "core/http_client.hpp"
#include "core/storage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef __3DS__
#include <csetjmp>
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

// PICA200 8x8 Morton Z-order swizzle offset inside an 8x8 tile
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
    // Scale down huge photos in DCT domain for ultra-fast decoding on ARM11!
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
#endif

bool decodeImageAuto(const std::vector<uint8_t>& bytes, std::vector<uint8_t>& rgba, int& w, int& h) {
    if (bytes.size() < 4) return false;
#ifdef __3DS__
    if (bytes[0] == 0x89 && bytes[1] == 0x50 && bytes[2] == 0x4E && bytes[3] == 0x47) {
        return decodePngRgba(bytes.data(), bytes.size(), rgba, w, h);
    }
    if (bytes[0] == 0xFF && bytes[1] == 0xD8) {
        return decodeJpegRgba(bytes.data(), bytes.size(), rgba, w, h);
    }
    // Fallback try JPEG then PNG
    if (decodeJpegRgba(bytes.data(), bytes.size(), rgba, w, h)) return true;
    return decodePngRgba(bytes.data(), bytes.size(), rgba, w, h);
#else
    (void)rgba;
    w = 0;
    h = 0;
    return false;
#endif
}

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

        // Flip Y into PICA200 texture space so Tex3DS_SubTexture(top=1.0, bottom=1-h/texH) draws upright
        uint32_t dstY = static_cast<uint32_t>(outTexH - 1 - y);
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

            // PICA200 GPU_RGBA8 little-endian word = (R<<24)|(G<<16)|(B<<8)|A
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
    : worker_(worker), maxEntries_(maxEntries) {}

ImageCache::~ImageCache() {
    clearGpuCache();
}

void ImageCache::freeEntry(CachedImage* e) {
    if (!e) return;
#ifdef __3DS__
    if (e->ready) {
        C3D_TexDelete(&e->tex);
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
    std::string url = rawUrl;
    if (url.size() > 5 && url.compare(url.size() - 5, 5, "@webp") == 0) {
        url.replace(url.size() - 5, 5, "@jpeg");
    }
    std::string key = url + "#" + std::to_string(maxDim) + (circularMask ? "#c" : "#r");

    auto it = map_.find(key);
    if (it != map_.end()) {
        // Touch LRU
        lru_.remove(key);
        lru_.push_front(key);
        return it->second->ready ? it->second : nullptr;
    }

    if (inflight_.count(key) > 0) return nullptr;
    inflight_.insert(key);

    // Limit concurrent downloads so timeline text/API requests stay snappy
    if (inflight_.size() > 12) {
        inflight_.erase(key);
        return nullptr;
    }

    worker_.enqueue([this, url, key, maxDim, circularMask]() {
        std::vector<uint8_t> raw;
        std::string diskPath = Storage::cacheKeyForUrl(url);
        bool haveBytes = Storage::readBinaryFile(diskPath, raw, 3 * 1024 * 1024);

        if (!haveBytes) {
            HttpClient http;
            http.setTimeoutSeconds(12);
            auto resp = http.downloadBytes(url, raw, 3 * 1024 * 1024);
            if (resp.ok() && !raw.empty()) {
                haveBytes = true;
                Storage::writeBinaryFile(diskPath, raw);
            }
        }

        auto up = std::make_shared<DecodedUpload>();
        up->key = key;
        up->url = url;
        if (haveBytes) {
            std::vector<uint8_t> rgba;
            int w = 0, h = 0;
            if (decodeImageAuto(raw, rgba, w, h)) {
                resizeAndSwizzle(rgba, w, h, maxDim, circularMask,
                                 up->imgW, up->imgH, up->texW, up->texH, up->tiledAbgr);
                up->ok = true;
            }
        }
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
    if (up.ok && !up.tiledAbgr.empty() &&
        C3D_TexInit(&entry->tex, static_cast<u16>(up.texW), static_cast<u16>(up.texH), GPU_RGBA8)) {
        C3D_TexSetFilter(&entry->tex, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&entry->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        std::memcpy(entry->tex.data, up.tiledAbgr.data(), up.tiledAbgr.size() * sizeof(uint32_t));
        GSPGPU_FlushDataCache(entry->tex.data, up.tiledAbgr.size() * sizeof(uint32_t));

        entry->subtex.width = static_cast<u16>(up.imgW);
        entry->subtex.height = static_cast<u16>(up.imgH);
        entry->subtex.left = 0.0f;
        entry->subtex.top = 1.0f;
        entry->subtex.right = static_cast<float>(up.imgW) / static_cast<float>(up.texW);
        entry->subtex.bottom = 1.0f - static_cast<float>(up.imgH) / static_cast<float>(up.texH);
        entry->image.tex = &entry->tex;
        entry->image.subtex = &entry->subtex;
        entry->ready = true;
        entry->fadeAlpha = 0.0f;
    } else {
        entry->failed = true;
    }
#else
    entry->failed = !up.ok;
#endif

    map_[up.key] = entry;
    lru_.push_front(up.key);
    evictIfNeeded();
}

void ImageCache::update(float dt) {
    for (auto& kv : map_) {
        if (kv.second->ready && kv.second->fadeAlpha < 1.0f) {
            kv.second->fadeAlpha = std::min(1.0f, kv.second->fadeAlpha + dt * 6.0f);
        }
    }
}

bool ImageCache::saveToDownloads(const std::string& url, std::string& savedPathOut) {
    if (url.empty()) return false;
    std::vector<uint8_t> raw;
    std::string cachePath = Storage::cacheKeyForUrl(url);
    if (!Storage::readBinaryFile(cachePath, raw, 4 * 1024 * 1024)) {
        HttpClient http;
        auto resp = http.downloadBytes(url, raw, 4 * 1024 * 1024);
        if (!resp.ok() || raw.empty()) return false;
    }
    std::string ext = ".jpg";
    if (raw.size() >= 4 && raw[0] == 0x89 && raw[1] == 0x50) ext = ".png";
    char fname[64];
    std::snprintf(fname, sizeof(fname), "moonsky_%llu%s",
                  static_cast<unsigned long long>(std::time(nullptr)), ext.c_str());
    savedPathOut = Storage::downloadsDir() + "/" + fname;
    return Storage::writeBinaryFile(savedPathOut, raw);
}

} // namespace moonsky
