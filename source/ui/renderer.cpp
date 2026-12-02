#include "ui/renderer.hpp"
#include "atproto/richtext.hpp"
#include "ui/emoji.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace moonsky {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kZ = 0.5f;
constexpr size_t kWrapCacheSize = 128;
constexpr float kEmojiAdvance = 26.0f;

size_t findAtlasGlyph(const std::string& text, size_t pos, int& index) {
    while ((pos = text.find('\xEE', pos)) != std::string::npos) {
        index = emojiAtlasIndexAt(text, pos);
        if (index >= 0) return pos;
        ++pos;
    }
    return std::string::npos;
}

uint64_t fnv1a64(const std::string& s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

} // namespace

bool Renderer::init() {
    wrapCache_.assign(kWrapCacheSize, WrapCacheEntry{});
    wrapCacheCursor_ = 0;
#ifdef __3DS__
    gfxInitDefault();
    gfxSet3D(false);
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
    C2D_Init(16384);
    C2D_Prepare();

    topTarget_ = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    botTarget_ = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    textBuf_ = C2D_TextBufNew(16384);
    measureBuf_ = C2D_TextBufNew(512);
    emojiAtlas_ = C2D_SpriteSheetLoad("romfs:/emoji.t3x");
    return topTarget_ != nullptr && botTarget_ != nullptr && textBuf_ != nullptr && measureBuf_ != nullptr;
#else
    return true;
#endif
}

void Renderer::setWideMode(bool enable) {
    if (wideMode_ == enable) return;
    wideMode_ = enable;
#ifdef __3DS__
    if (topTarget_) {
        C3D_RenderTargetDelete(topTarget_);
        topTarget_ = nullptr;
    }
    gfxSet3D(false);
    gfxSetWide(enable);
    topTarget_ = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    if (!topTarget_ && enable) {
        // Fallback safely to 400px if wide target creation ever fails (e.g. Old 2DS)
        wideMode_ = false;
        gfxSetWide(false);
        topTarget_ = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    }
#endif
}

void Renderer::shutdown() {
#ifdef __3DS__
    if (emojiAtlas_) {
        C2D_SpriteSheetFree(emojiAtlas_);
        emojiAtlas_ = nullptr;
    }
    if (measureBuf_) {
        C2D_TextBufDelete(measureBuf_);
        measureBuf_ = nullptr;
    }
    if (textBuf_) {
        C2D_TextBufDelete(textBuf_);
        textBuf_ = nullptr;
    }
    if (topTarget_) {
        C3D_RenderTargetDelete(topTarget_);
        topTarget_ = nullptr;
    }
    if (botTarget_) {
        C3D_RenderTargetDelete(botTarget_);
        botTarget_ = nullptr;
    }
    C2D_Fini();
    C3D_Fini();
    gfxExit();
#endif
}

void Renderer::beginFrame() {
#ifdef __3DS__
    C2D_TextBufClear(textBuf_);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
#endif
    clipStack_.clear();
}

void Renderer::beginTopScreen(uint32_t clearColor) {
    curScreenW_ = kTopW;
    curScreenH_ = kTopH;
    onTopScreen_ = true;
    clipStack_.clear();
#ifdef __3DS__
    C2D_TargetClear(topTarget_, clearColor);
    C2D_SceneBegin(topTarget_);
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
#endif
}

void Renderer::beginBottomScreen(uint32_t clearColor) {
    curScreenW_ = kBotW;
    curScreenH_ = kBotH;
    onTopScreen_ = false;
    clipStack_.clear();
#ifdef __3DS__
    C2D_TargetClear(botTarget_, clearColor);
    C2D_SceneBegin(botTarget_);
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
#endif
}

void Renderer::endFrame() {
#ifdef __3DS__
    C2D_Flush();
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    C3D_FrameEnd(0);
#endif
}

void Renderer::pushClip(float x, float y, float w, float h) {
    Rect r{x, y, w, h};
    if (!clipStack_.empty()) {
        const Rect& p = clipStack_.back();
        float x0 = std::max(r.x, p.x);
        float y0 = std::max(r.y, p.y);
        float x1 = std::min(r.x + r.w, p.x + p.w);
        float y1 = std::min(r.y + r.h, p.y + p.h);
        r = Rect{x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
    }
    clipStack_.push_back(r);
    applyCurrentClip();
}

void Renderer::popClip() {
    if (!clipStack_.empty()) clipStack_.pop_back();
    applyCurrentClip();
}

void Renderer::applyCurrentClip() {
#ifdef __3DS__
    C2D_Flush();
    if (clipStack_.empty()) {
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
        return;
    }
    const Rect& r = clipStack_.back();
    int sx0 = std::max(0, std::min(static_cast<int>(curScreenW_), static_cast<int>(std::floor(r.x))));
    int sy0 = std::max(0, std::min(static_cast<int>(curScreenH_), static_cast<int>(std::floor(r.y))));
    int sx1 = std::max(0, std::min(static_cast<int>(curScreenW_), static_cast<int>(std::ceil(r.x + r.w))));
    int sy1 = std::max(0, std::min(static_cast<int>(curScreenH_), static_cast<int>(std::ceil(r.y + r.h))));

    // PICA200 rotated framebuffer coordinates: fb_x = 240 - screen_y, fb_y = screen_x (x2 in 800px wide mode!)
    int fbLeft = 240 - sy1;
    int fbRight = 240 - sy0;
    int xMul = (onTopScreen_ && wideMode_) ? 2 : 1;
    int maxFbY = static_cast<int>(curScreenW_) * xMul;
    int fbTop = std::min(maxFbY, sx0 * xMul);
    int fbBot = std::min(maxFbY, sx1 * xMul);
    if (fbLeft >= fbRight || fbTop >= fbBot) {
        // Tiny empty scissor safely avoids unsigned underflow in C3D_SetScissor (right-1, bot-1)
        C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 0, 1, 1);
        return;
    }
    C3D_SetScissor(GPU_SCISSOR_NORMAL,
                   static_cast<u32>(fbLeft),
                   static_cast<u32>(fbTop),
                   static_cast<u32>(fbRight),
                   static_cast<u32>(fbBot));
#endif
}

void Renderer::drawRect(float x, float y, float w, float h, uint32_t color) {
    if (w <= 0.0f || h <= 0.0f || ((color >> 24) & 0xFF) == 0) return;
#ifdef __3DS__
    C2D_DrawRectSolid(x, y, kZ, w, h, color);
#endif
}

void Renderer::drawGradientRect(float x, float y, float w, float h, uint32_t topColor, uint32_t botColor) {
    if (w <= 0.0f || h <= 0.0f) return;
#ifdef __3DS__
    C2D_DrawRectangle(x, y, kZ, w, h, topColor, topColor, botColor, botColor);
#endif
}

void Renderer::drawCircle(float cx, float cy, float radius, uint32_t color) {
    if (radius <= 0.0f || ((color >> 24) & 0xFF) == 0) return;
#ifdef __3DS__
    C2D_DrawCircleSolid(cx, cy, kZ, radius, color);
#endif
}

void Renderer::drawCircleRing(float cx, float cy, float radius, float thickness, uint32_t color) {
    if (radius <= 0.0f || thickness <= 0.0f) return;
    constexpr int kSegs = 20;
    for (int i = 0; i < kSegs; ++i) {
        float a0 = (static_cast<float>(i) / kSegs) * 2.0f * kPi;
        float a1 = (static_cast<float>(i + 1) / kSegs) * 2.0f * kPi;
        drawLine(cx + std::cos(a0) * radius, cy + std::sin(a0) * radius,
                 cx + std::cos(a1) * radius, cy + std::sin(a1) * radius,
                 thickness, color);
    }
}

void Renderer::drawLine(float x0, float y0, float x1, float y1, float thickness, uint32_t color) {
    if (((color >> 24) & 0xFF) == 0) return;
#ifdef __3DS__
    C2D_DrawLine(x0, y0, color, x1, y1, color, thickness, kZ);
#endif
}

void Renderer::drawRoundedRect(float x, float y, float w, float h, float radius, uint32_t color) {
    if (w <= 0.0f || h <= 0.0f || ((color >> 24) & 0xFF) == 0) return;
    float r = std::min(radius, std::min(w * 0.5f, h * 0.5f));
    if (r <= 0.5f) {
        drawRect(x, y, w, h, color);
        return;
    }
#ifdef __3DS__
    // Center + left/right bars + 4 corner discs (zero overlap seams on solid colors!)
    // For translucent colors, use non-overlapping center cross + quarter fans
    uint8_t alpha = static_cast<uint8_t>((color >> 24) & 0xFF);
    if (alpha == 255) {
        C2D_DrawRectSolid(x + r, y, kZ, w - 2.0f * r, h, color);
        C2D_DrawRectSolid(x, y + r, kZ, w, h - 2.0f * r, color);
        C2D_DrawCircleSolid(x + r, y + r, kZ, r, color);
        C2D_DrawCircleSolid(x + w - r, y + r, kZ, r, color);
        C2D_DrawCircleSolid(x + r, y + h - r, kZ, r, color);
        C2D_DrawCircleSolid(x + w - r, y + h - r, kZ, r, color);
    } else {
        // Non-overlapping decomposition so semi-transparent surfaces look ultra-clean!
        C2D_DrawRectSolid(x + r, y, kZ, w - 2.0f * r, h, color);
        C2D_DrawRectSolid(x, y + r, kZ, r, h - 2.0f * r, color);
        C2D_DrawRectSolid(x + w - r, y + r, kZ, r, h - 2.0f * r, color);
        auto drawQuarter = [&](float cx, float cy, float aStart) {
            constexpr int kSteps = 6;
            for (int i = 0; i < kSteps; ++i) {
                float a0 = aStart + (kPi * 0.5f) * (static_cast<float>(i) / kSteps);
                float a1 = aStart + (kPi * 0.5f) * (static_cast<float>(i + 1) / kSteps);
                C2D_DrawTriangle(cx, cy, color,
                                 cx + std::cos(a0) * r, cy + std::sin(a0) * r, color,
                                 cx + std::cos(a1) * r, cy + std::sin(a1) * r, color, kZ);
            }
        };
        drawQuarter(x + w - r, y + h - r, 0.0f);
        drawQuarter(x + r, y + h - r, kPi * 0.5f);
        drawQuarter(x + r, y + r, kPi);
        drawQuarter(x + w - r, y + r, kPi * 1.5f);
    }
#endif
}

void Renderer::drawRoundedRectOutline(float x, float y, float w, float h, float radius, float thickness, uint32_t color) {
    if (w <= 0.0f || h <= 0.0f || thickness <= 0.0f) return;
    float r = std::min(radius, std::min(w * 0.5f, h * 0.5f));
    drawLine(x + r, y, x + w - r, y, thickness, color);
    drawLine(x + r, y + h, x + w - r, y + h, thickness, color);
    drawLine(x, y + r, x, y + h - r, thickness, color);
    drawLine(x + w, y + r, x + w, y + h - r, thickness, color);
    if (r > 0.5f) {
        auto arc = [&](float cx, float cy, float aStart) {
            constexpr int kSteps = 5;
            for (int i = 0; i < kSteps; ++i) {
                float a0 = aStart + (kPi * 0.5f) * (static_cast<float>(i) / kSteps);
                float a1 = aStart + (kPi * 0.5f) * (static_cast<float>(i + 1) / kSteps);
                drawLine(cx + std::cos(a0) * r, cy + std::sin(a0) * r,
                         cx + std::cos(a1) * r, cy + std::sin(a1) * r, thickness, color);
            }
        };
        arc(x + w - r, y + h - r, 0.0f);
        arc(x + r, y + h - r, kPi * 0.5f);
        arc(x + r, y + r, kPi);
        arc(x + w - r, y + r, kPi * 1.5f);
    }
}

void Renderer::drawPill(float x, float y, float w, float h, uint32_t color) {
    drawRoundedRect(x, y, w, h, h * 0.5f, color);
}

void Renderer::drawShadow(float x, float y, float w, float h, float radius, float elevation) {
    if (elevation <= 0.0f) return;
    drawRoundedRect(x - 1.0f, y + elevation, w + 2.0f, h + 1.0f, radius + 1.0f, rgba32(0, 8, 24, 34));
    drawRoundedRect(x, y + elevation * 0.6f, w, h, radius, rgba32(0, 8, 24, 28));
}

void Renderer::drawMorphingLoader(float cx, float cy, float radius,
                                  const MorphingLoaderState& state, uint32_t color) {
#ifdef __3DS__
    // Material 3 Expressive morphing polygon: smoothly interpolates radial lobe harmonics
    // between 4 signature M3E decorative shapes (4-lobe clover, 6-petal flower, 8-scallop, squircle)
    static const float kLobes[4] = {4.0f, 6.0f, 8.0f, 3.0f};
    static const float kAmp[4]   = {0.22f, 0.16f, 0.12f, 0.19f};

    int cur = state.shapeIndex & 3;
    int prev = (cur + 3) & 3;
    float t = std::max(0.0f, std::min(1.15f, state.morphSpring.value()));

    constexpr int kVerts = 32;
    auto samplePoint = [&](int i, float& px, float& py) {
        float ang = (static_cast<float>(i) / kVerts) * 2.0f * kPi;
        float rPrev = radius * (1.0f + kAmp[prev] * std::cos(kLobes[prev] * ang));
        float rCur  = radius * (1.0f + kAmp[cur]  * std::cos(kLobes[cur]  * ang));
        float r = rPrev + (rCur - rPrev) * t;
        float rotAng = ang + state.rotation;
        px = cx + std::cos(rotAng) * r;
        py = cy + std::sin(rotAng) * r;
    };

    for (int i = 0; i < kVerts; ++i) {
        float x0, y0, x1, y1;
        samplePoint(i, x0, y0);
        samplePoint((i + 1) % kVerts, x1, y1);
        C2D_DrawTriangle(cx, cy, color, x0, y0, color, x1, y1, color, kZ);
    }
#endif
}

void Renderer::drawWavyProgress(float x, float y, float w, float progress, float phase,
                                uint32_t trackColor, uint32_t activeColor) {
    progress = std::max(0.0f, std::min(1.0f, progress));
    drawPill(x, y - 1.5f, w, 3.0f, trackColor);
    float activeW = w * progress;
    if (activeW <= 2.0f) return;

    // Expressive sine wave stroke
    constexpr float kStep = 4.0f;
    float px = x;
    float py = y + std::sin(phase) * 2.0f;
    for (float dx = kStep; dx <= activeW; dx += kStep) {
        float nx = x + dx;
        float ny = y + std::sin(phase + dx * 0.28f) * 2.0f;
        drawLine(px, py, nx, ny, 2.5f, activeColor);
        px = nx;
        py = ny;
    }
}

void Renderer::drawRipple(const RippleEffect& r, uint32_t color) {
    if (!r.active || r.alpha <= 0.01f) return;
    float rad = r.maxRadius * (0.25f + 0.75f * r.progress);
    drawCircle(r.x, r.y, rad, colorScaleAlpha(color, r.alpha));
}

void Renderer::drawMoonLogo(float cx, float cy, float radius, float glowPhase,
                            uint32_t moonColor, uint32_t cutColor) {
    float pulse = (glowPhase > 0.0f) ? (1.0f + 0.06f * std::sin(glowPhase)) : 1.0f;
    // Soft ambient moonlight halo
    drawCircle(cx, cy, radius * 1.32f * pulse, colorScaleAlpha(moonColor, 0.16f));
    // Crescent moon: crisp outer disc + offset inner cutout disc matching background
    drawCircle(cx, cy, radius, moonColor);
    drawCircle(cx + radius * 0.44f, cy - radius * 0.24f, radius * 0.84f, cutColor);
}

void Renderer::drawIcon(IconType icon, float cx, float cy, float s, uint32_t color) {
    float r = s * 0.5f;
    // Slightly bolder proportional stroke keeps icons razor-sharp on the 3DS LCD at identical size
    float st = std::max(1.6f, s * 0.165f);
    switch (icon) {
        case IconType::Home: {
            // Crisp overhanging roof + solid house body
#ifdef __3DS__
            C2D_DrawTriangle(cx, cy - r * 0.96f, color,
                             cx - r * 1.02f, cy - r * 0.02f, color,
                             cx + r * 1.02f, cy - r * 0.02f, color, kZ);
#endif
            drawRoundedRect(cx - r * 0.72f, cy - r * 0.12f, r * 1.44f, r * 1.04f, 1.8f, color);
            break;
        }
        case IconType::Search: {
            drawCircleRing(cx - r * 0.16f, cy - r * 0.16f, r * 0.56f, std::max(2.0f, st * 1.1f), color);
            drawLine(cx + r * 0.26f, cy + r * 0.26f, cx + r * 0.88f, cy + r * 0.88f, std::max(2.4f, st * 1.25f), color);
            break;
        }
        case IconType::Chat: {
            drawRoundedRect(cx - r * 0.88f, cy - r * 0.68f, r * 1.76f, r * 1.26f, r * 0.45f, color);
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.46f, cy + r * 0.42f, color,
                             cx - r * 0.82f, cy + r * 0.95f, color,
                             cx + r * 0.08f, cy + r * 0.52f, color, kZ);
#endif
            break;
        }
        case IconType::Bell: {
            drawCircle(cx, cy - r * 0.84f, r * 0.16f, color);
            drawCircle(cx, cy - r * 0.24f, r * 0.55f, color);
            drawRect(cx - r * 0.55f, cy - r * 0.24f, r * 1.10f, r * 0.64f, color);
            drawPill(cx - r * 0.84f, cy + r * 0.30f, r * 1.68f, r * 0.30f, color);
            drawCircle(cx, cy + r * 0.78f, r * 0.23f, color);
            break;
        }
        case IconType::Profile: {
            drawCircle(cx, cy - r * 0.40f, r * 0.42f, color);
            drawRoundedRect(cx - r * 0.76f, cy + r * 0.10f, r * 1.52f, r * 0.80f, r * 0.48f, color);
            break;
        }
        case IconType::Heart:
        case IconType::HeartFilled: {
            float hr = r * 0.47f;
            if (icon == IconType::HeartFilled) {
                drawCircle(cx - hr * 0.78f, cy - hr * 0.25f, hr, color);
                drawCircle(cx + hr * 0.78f, cy - hr * 0.25f, hr, color);
#ifdef __3DS__
                C2D_DrawTriangle(cx - hr * 1.56f, cy + hr * 0.05f, color,
                                 cx + hr * 1.56f, cy + hr * 0.05f, color,
                                 cx, cy + r * 0.96f, color, kZ);
#endif
            } else {
                float hst = std::max(1.75f, st);
                drawLine(cx, cy - r * 0.24f, cx - r * 0.44f, cy - r * 0.68f, hst, color);
                drawLine(cx - r * 0.44f, cy - r * 0.68f, cx - r * 0.86f, cy - r * 0.14f, hst, color);
                drawLine(cx - r * 0.86f, cy - r * 0.14f, cx, cy + r * 0.84f, hst, color);
                drawLine(cx, cy - r * 0.24f, cx + r * 0.44f, cy - r * 0.68f, hst, color);
                drawLine(cx + r * 0.44f, cy - r * 0.68f, cx + r * 0.86f, cy - r * 0.14f, hst, color);
                drawLine(cx + r * 0.86f, cy - r * 0.14f, cx, cy + r * 0.84f, hst, color);
            }
            break;
        }
        case IconType::Repost: {
            float rst = std::max(1.8f, st);
            drawLine(cx - r * 0.76f, cy - r * 0.36f, cx + r * 0.66f, cy - r * 0.36f, rst, color);
            drawLine(cx + r * 0.66f, cy - r * 0.36f, cx + r * 0.66f, cy + r * 0.16f, rst, color);
            drawLine(cx + r * 0.76f, cy + r * 0.36f, cx - r * 0.66f, cy + r * 0.36f, rst, color);
            drawLine(cx - r * 0.66f, cy + r * 0.36f, cx - r * 0.66f, cy - r * 0.16f, rst, color);
            // Crisp dual-wing arrowheads
            drawLine(cx - r * 0.78f, cy - r * 0.36f, cx - r * 0.36f, cy - r * 0.74f, rst, color);
            drawLine(cx - r * 0.78f, cy - r * 0.36f, cx - r * 0.36f, cy - r * 0.02f, rst, color);
            drawLine(cx + r * 0.78f, cy + r * 0.36f, cx + r * 0.36f, cy + r * 0.74f, rst, color);
            drawLine(cx + r * 0.78f, cy + r * 0.36f, cx + r * 0.36f, cy + r * 0.02f, rst, color);
            break;
        }
        case IconType::Reply: {
            float rst = std::max(1.75f, st);
            drawRoundedRectOutline(cx - r * 0.78f, cy - r * 0.62f, r * 1.56f, r * 1.08f, r * 0.38f, rst, color);
            drawLine(cx - r * 0.34f, cy + r * 0.44f, cx - r * 0.68f, cy + r * 0.88f, rst, color);
            drawLine(cx - r * 0.68f, cy + r * 0.88f, cx - r * 0.08f, cy + r * 0.46f, rst, color);
            break;
        }
        case IconType::Bookmark:
        case IconType::BookmarkFilled: {
            if (icon == IconType::BookmarkFilled) {
                drawRoundedRect(cx - r * 0.58f, cy - r * 0.82f, r * 1.16f, r * 1.36f, 2.0f, color);
#ifdef __3DS__
                C2D_DrawTriangle(cx - r * 0.58f, cy + r * 0.38f, color,
                                 cx - r * 0.58f, cy + r * 0.92f, color,
                                 cx, cy + r * 0.44f, color, kZ);
                C2D_DrawTriangle(cx + r * 0.58f, cy + r * 0.38f, color,
                                 cx + r * 0.58f, cy + r * 0.92f, color,
                                 cx, cy + r * 0.44f, color, kZ);
#endif
            } else {
                float bst = std::max(1.75f, st);
                drawLine(cx - r * 0.56f, cy - r * 0.76f, cx + r * 0.56f, cy - r * 0.76f, bst, color);
                drawLine(cx - r * 0.56f, cy - r * 0.76f, cx - r * 0.56f, cy + r * 0.82f, bst, color);
                drawLine(cx + r * 0.56f, cy - r * 0.76f, cx + r * 0.56f, cy + r * 0.82f, bst, color);
                drawLine(cx - r * 0.56f, cy + r * 0.82f, cx, cy + r * 0.34f, bst, color);
                drawLine(cx + r * 0.56f, cy + r * 0.82f, cx, cy + r * 0.34f, bst, color);
            }
            break;
        }
        case IconType::Compose: {
            drawLine(cx - r * 0.62f, cy + r * 0.62f, cx + r * 0.56f, cy - r * 0.56f, std::max(2.6f, st * 1.4f), color);
            drawCircle(cx + r * 0.64f, cy - r * 0.64f, r * 0.21f, color);
            drawLine(cx - r * 0.76f, cy + r * 0.76f, cx - r * 0.22f, cy + r * 0.66f, std::max(2.0f, st), color);
            break;
        }
        case IconType::Send: {
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.76f, cy - r * 0.68f, color,
                             cx + r * 0.88f, cy, color,
                             cx - r * 0.76f, cy + r * 0.68f, color, kZ);
#endif
            break;
        }
        case IconType::Back: {
            float bst = std::max(2.2f, st * 1.2f);
            drawLine(cx + r * 0.68f, cy, cx - r * 0.68f, cy, bst, color);
            drawLine(cx - r * 0.68f, cy, cx - r * 0.04f, cy - r * 0.62f, bst, color);
            drawLine(cx - r * 0.68f, cy, cx - r * 0.04f, cy + r * 0.62f, bst, color);
            break;
        }
        case IconType::More: {
            drawCircle(cx - r * 0.64f, cy, r * 0.23f, color);
            drawCircle(cx, cy, r * 0.23f, color);
            drawCircle(cx + r * 0.64f, cy, r * 0.23f, color);
            break;
        }
        case IconType::Settings: {
            // Unmistakable 8-tooth precision gear icon!
            float toothW = std::max(2.0f, r * 0.34f);
            for (int i = 0; i < 8; ++i) {
                float ang = static_cast<float>(i) * (kPi * 0.25f);
                drawLine(cx + std::cos(ang) * r * 0.56f, cy + std::sin(ang) * r * 0.56f,
                         cx + std::cos(ang) * r * 0.96f, cy + std::sin(ang) * r * 0.96f,
                         toothW, color);
            }
            drawCircleRing(cx, cy, r * 0.56f, std::max(2.2f, r * 0.34f), color);
            drawCircle(cx, cy, r * 0.22f, color);
            break;
        }
        case IconType::Verified: {
            drawCircle(cx, cy, r * 0.88f, color);
            drawLine(cx - r * 0.40f, cy + r * 0.04f, cx - r * 0.08f, cy + r * 0.40f, std::max(1.8f, st), rgbHex(0xFFFFFF));
            drawLine(cx - r * 0.08f, cy + r * 0.40f, cx + r * 0.46f, cy - r * 0.34f, std::max(1.8f, st), rgbHex(0xFFFFFF));
            break;
        }
        case IconType::Image: {
            drawRoundedRectOutline(cx - r * 0.84f, cy - r * 0.68f, r * 1.68f, r * 1.36f, 2.0f, std::max(1.75f, st), color);
            drawCircle(cx - r * 0.34f, cy - r * 0.24f, r * 0.20f, color);
            drawLine(cx - r * 0.66f, cy + r * 0.52f, cx - r * 0.04f, cy - r * 0.02f, std::max(1.75f, st), color);
            drawLine(cx - r * 0.04f, cy - r * 0.02f, cx + r * 0.62f, cy + r * 0.52f, std::max(1.75f, st), color);
            break;
        }
        case IconType::Video: {
            drawRoundedRectOutline(cx - r * 0.88f, cy - r * 0.64f, r * 1.76f, r * 1.28f, 2.5f, std::max(1.8f, st), color);
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.24f, cy - r * 0.36f, color,
                             cx + r * 0.44f, cy, color,
                             cx - r * 0.24f, cy + r * 0.36f, color, kZ);
#endif
            break;
        }
        case IconType::Play: {
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.52f, cy - r * 0.72f, color,
                             cx + r * 0.76f, cy, color,
                             cx - r * 0.52f, cy + r * 0.72f, color, kZ);
#endif
            break;
        }
        case IconType::Pause: {
            drawRoundedRect(cx - r * 0.62f, cy - r * 0.68f, r * 0.44f, r * 1.36f, 1.5f, color);
            drawRoundedRect(cx + r * 0.18f, cy - r * 0.68f, r * 0.44f, r * 1.36f, 1.5f, color);
            break;
        }
        case IconType::Link: {
            drawCircleRing(cx - r * 0.30f, cy, r * 0.44f, std::max(1.8f, st), color);
            drawCircleRing(cx + r * 0.30f, cy, r * 0.44f, std::max(1.8f, st), color);
            break;
        }
        case IconType::Lock: {
            drawCircleRing(cx, cy - r * 0.28f, r * 0.40f, std::max(1.9f, st), color);
            drawRoundedRect(cx - r * 0.62f, cy - r * 0.06f, r * 1.24f, r * 0.88f, 2.0f, color);
            break;
        }
        case IconType::Shield: {
            drawRoundedRect(cx - r * 0.68f, cy - r * 0.78f, r * 1.36f, r * 0.96f, 2.5f, color);
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.68f, cy + r * 0.14f, color,
                             cx + r * 0.68f, cy + r * 0.14f, color,
                             cx, cy + r * 0.94f, color, kZ);
#endif
            break;
        }
        case IconType::List: {
            for (float dy : {-0.50f, 0.0f, 0.50f}) {
                drawCircle(cx - r * 0.64f, cy + dy * r, r * 0.17f, color);
                drawLine(cx - r * 0.24f, cy + dy * r, cx + r * 0.78f, cy + dy * r, std::max(2.0f, st), color);
            }
            break;
        }
        case IconType::StarterPack: {
            drawRoundedRectOutline(cx - r * 0.74f, cy - r * 0.74f, r * 1.48f, r * 1.48f, 3.0f, std::max(1.8f, st), color);
            drawCircle(cx, cy - r * 0.14f, r * 0.30f, color);
            drawPill(cx - r * 0.42f, cy + r * 0.24f, r * 0.84f, r * 0.28f, color);
            break;
        }
        case IconType::Trending: {
            float tst = std::max(2.0f, st * 1.1f);
            drawLine(cx - r * 0.76f, cy + r * 0.46f, cx - r * 0.16f, cy - r * 0.10f, tst, color);
            drawLine(cx - r * 0.16f, cy - r * 0.10f, cx + r * 0.18f, cy + r * 0.20f, tst, color);
            drawLine(cx + r * 0.18f, cy + r * 0.20f, cx + r * 0.76f, cy - r * 0.52f, tst, color);
            drawLine(cx + r * 0.32f, cy - r * 0.52f, cx + r * 0.76f, cy - r * 0.52f, tst, color);
            drawLine(cx + r * 0.76f, cy - r * 0.08f, cx + r * 0.76f, cy - r * 0.52f, tst, color);
            break;
        }
        case IconType::Plus: {
            float pst = std::max(2.4f, st * 1.25f);
            drawLine(cx - r * 0.72f, cy, cx + r * 0.72f, cy, pst, color);
            drawLine(cx, cy - r * 0.72f, cx, cy + r * 0.72f, pst, color);
            break;
        }
        case IconType::Check: {
            float cst = std::max(2.2f, st * 1.2f);
            drawLine(cx - r * 0.64f, cy + r * 0.04f, cx - r * 0.12f, cy + r * 0.56f, cst, color);
            drawLine(cx - r * 0.12f, cy + r * 0.56f, cx + r * 0.70f, cy - r * 0.50f, cst, color);
            break;
        }
        case IconType::Close: {
            float cst = std::max(2.2f, st * 1.2f);
            drawLine(cx - r * 0.60f, cy - r * 0.60f, cx + r * 0.60f, cy + r * 0.60f, cst, color);
            drawLine(cx + r * 0.60f, cy - r * 0.60f, cx - r * 0.60f, cy + r * 0.60f, cst, color);
            break;
        }
        case IconType::Pin: {
            drawCircle(cx, cy - r * 0.36f, r * 0.40f, color);
            drawLine(cx, cy, cx, cy + r * 0.84f, std::max(2.0f, st), color);
            break;
        }
        case IconType::Trash: {
            drawLine(cx - r * 0.72f, cy - r * 0.54f, cx + r * 0.72f, cy - r * 0.54f, std::max(2.0f, st), color);
            drawRoundedRectOutline(cx - r * 0.52f, cy - r * 0.46f, r * 1.04f, r * 1.28f, 2.0f, std::max(1.75f, st), color);
            break;
        }
        case IconType::Refresh: {
            drawCircleRing(cx, cy, r * 0.62f, std::max(2.0f, st * 1.1f), color);
            drawLine(cx + r * 0.36f, cy - r * 0.74f, cx + r * 0.74f, cy - r * 0.24f, std::max(2.0f, st * 1.1f), color);
            drawLine(cx + r * 0.74f, cy - r * 0.24f, cx + r * 0.26f, cy - r * 0.16f, std::max(2.0f, st * 1.1f), color);
            break;
        }
        case IconType::Download: {
            float dst = std::max(2.1f, st * 1.15f);
            drawLine(cx, cy - r * 0.74f, cx, cy + r * 0.36f, dst, color);
            drawLine(cx - r * 0.48f, cy - r * 0.04f, cx, cy + r * 0.42f, dst, color);
            drawLine(cx + r * 0.48f, cy - r * 0.04f, cx, cy + r * 0.42f, dst, color);
            drawLine(cx - r * 0.68f, cy + r * 0.74f, cx + r * 0.68f, cy + r * 0.74f, dst, color);
            break;
        }
        case IconType::Globe: {
            drawCircleRing(cx, cy, r * 0.74f, std::max(1.75f, st), color);
            drawLine(cx - r * 0.72f, cy, cx + r * 0.72f, cy, 1.5f, color);
            drawLine(cx, cy - r * 0.72f, cx, cy + r * 0.72f, 1.5f, color);
            break;
        }
        case IconType::Quote: {
            drawRoundedRect(cx - r * 0.68f, cy - r * 0.46f, r * 0.48f, r * 0.60f, 2.0f, color);
            drawRoundedRect(cx + r * 0.16f, cy - r * 0.46f, r * 0.48f, r * 0.60f, 2.0f, color);
            break;
        }
    }
}

std::string Renderer::prepareText(const std::string& text) const {
#ifdef __3DS__
    return sanitizeFor3dsFont(text, emojiAtlas_ != nullptr);
#else
    return sanitizeFor3dsFont(text);
#endif
}

float Renderer::measurePlainText(const std::string& clean, float scale) {
    if (clean.empty()) return 0.0f;
#ifdef __3DS__
    if (!measureBuf_) return static_cast<float>(clean.size()) * 14.0f * scale;
    C2D_TextBufClear(measureBuf_);
    C2D_Text t;
    C2D_TextParse(&t, measureBuf_, clean.c_str());
    float w = 0.0f, h = 0.0f;
    C2D_TextGetDimensions(&t, scale, scale, &w, &h);
    return w;
#else
    return static_cast<float>(clean.size()) * 14.0f * scale;
#endif
}

float Renderer::measureSanitized(const std::string& clean, float scale) {
    int index;
    if (findAtlasGlyph(clean, 0, index) == std::string::npos) return measurePlainText(clean, scale);
    size_t newline = clean.find('\n');
    if (newline != std::string::npos) {
        return std::max(measureSanitized(clean.substr(0, newline), scale),
                        measureSanitized(clean.substr(newline + 1), scale));
    }
    float width = 0.0f;
    size_t pos = 0;
    size_t glyph;
    while ((glyph = findAtlasGlyph(clean, pos, index)) != std::string::npos) {
        if (glyph > pos) width += measurePlainText(clean.substr(pos, glyph - pos), scale);
        width += kEmojiAdvance * scale;
        pos = glyph + 3;
    }
    return width + measurePlainText(clean.substr(pos), scale);
}

void Renderer::drawPlainText(const std::string& clean, float x, float y, float scale, uint32_t color,
                             bool emphasized, bool centered, bool rightAlign) {
    if (clean.empty() || ((color >> 24) & 0xFF) == 0) return;
#ifdef __3DS__
    C2D_Text t;
    C2D_TextParse(&t, textBuf_, clean.c_str());
    C2D_TextOptimize(&t);
    u32 flags = C2D_WithColor;
    if (centered) flags |= C2D_AlignCenter;
    else if (rightAlign) flags |= C2D_AlignRight;

    C2D_DrawText(&t, flags, x, y, kZ, scale, scale, color);
    if (emphasized) {
        // Material 3 Expressive emphasized weight without altering layout metrics
        C2D_DrawText(&t, flags, x + 0.55f, y, kZ, scale, scale, colorScaleAlpha(color, 0.78f));
    }
#endif
}

void Renderer::drawSanitized(const std::string& clean, float x, float y, float scale, uint32_t color,
                             bool emphasized, bool centered, bool rightAlign) {
#ifdef __3DS__
    int index;
    size_t glyph = findAtlasGlyph(clean, 0, index);
    if (emojiAtlas_ && glyph != std::string::npos) {
        size_t lineStart = 0, newline;
        if (clean.find('\n') != std::string::npos) {
            do {
                newline = clean.find('\n', lineStart);
                drawSanitized(clean.substr(lineStart, newline - lineStart), x, y, scale, color,
                              emphasized, centered, rightAlign);
                y += 29.0f * scale;
                lineStart = newline + 1;
            } while (newline != std::string::npos);
            return;
        }
        if (centered || rightAlign) {
            x -= measureSanitized(clean, scale) * (centered ? 0.5f : 1.0f);
        }
        const auto sheet = C2D_SpriteSheetGetImage(emojiAtlas_, 0);
        const float size = kEmojiAdvance * scale;
        const float alpha = static_cast<float>(color >> 24) / 255.0f;
        size_t pos = 0;
        do {
            if (glyph > pos) {
                const auto run = clean.substr(pos, glyph - pos);
                drawPlainText(run, x, y, scale, color, emphasized, false, false);
                x += measurePlainText(run, scale);
            }
            constexpr float kCells = 32.0f;
            const float left = (index % 32) / kCells;
            const float top = 1.0f - (index / 32) / kCells;
            const Tex3DS_SubTexture sub{16, 16, left, top, left + 1.0f / kCells, top - 1.0f / kCells};
            const C2D_Image image{sheet.tex, &sub};
            if (emojiAtlasIsMonochrome(index)) {
                C2D_ImageTint tint;
                C2D_PlainImageTint(&tint, color, 1.0f);
                C2D_DrawImageAt(image, x, y + scale, kZ, &tint, size / 16.0f, size / 16.0f);
            } else {
                drawTexture(image, x, y + scale, size, size, alpha);
            }
            x += size;
            pos = glyph + 3;
        } while ((glyph = findAtlasGlyph(clean, pos, index)) != std::string::npos);
        drawPlainText(clean.substr(pos), x, y, scale, color, emphasized, false, false);
        return;
    }
#endif
    drawPlainText(clean, x, y, scale, color, emphasized, centered, rightAlign);
}

float Renderer::measureText(const std::string& text, float scale) {
    if (text.empty()) return 0.0f;
    return measureSanitized(prepareText(text), scale);
}

void Renderer::drawText(const std::string& text, float x, float y, float scale, uint32_t color,
                        bool emphasized, bool centered, bool rightAlign) {
    if (text.empty() || ((color >> 24) & 0xFF) == 0) return;
    drawSanitized(prepareText(text), x, y, scale, color, emphasized, centered, rightAlign);
}

void Renderer::drawTextTruncated(const std::string& text, float x, float y, float maxW,
                                 float scale, uint32_t color, bool emphasized) {
    if (text.empty() || maxW <= 4.0f) return;
    std::string clean = prepareText(text);
    if (measureSanitized(clean, scale) <= maxW) {
        drawSanitized(clean, x, y, scale, color, emphasized, false, false);
        return;
    }
    const std::string ell = "...";
    float ellW = measureSanitized(ell, scale);
    // Binary search safe UTF-8 prefix
    size_t lo = 0, hi = clean.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        std::string sub = RichText::truncateUtf8(clean, mid);
        if (measureSanitized(sub, scale) + ellW <= maxW) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    std::string finalStr = RichText::truncateUtf8(clean, lo) + ell;
    drawSanitized(finalStr, x, y, scale, color, emphasized, false, false);
}

const std::vector<std::string>& Renderer::getWrappedLines(const std::string& text, float maxW, float scale, int maxLines) {
    static const std::vector<std::string> kEmpty;
    if (text.empty()) return kEmpty;
    if (wrapCache_.empty()) wrapCache_.assign(kWrapCacheSize, WrapCacheEntry{});

    uint64_t h = fnv1a64(text);
    int mw = static_cast<int>(std::round(maxW));
    int sc = static_cast<int>(std::round(scale * 1000.0f));
    size_t len = text.size();

    for (const auto& entry : wrapCache_) {
        if (entry.valid && entry.keyHash == h && entry.textLen == len &&
            entry.maxWInt == mw && entry.scaleInt == sc && entry.maxLines == maxLines) {
            return entry.lines;
        }
    }

    // Cache miss -> sanitize once and wrap words into lines
    std::string clean = prepareText(text);
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos <= clean.size()) {
        size_t nl = clean.find('\n', pos);
        std::string para = (nl == std::string::npos) ? clean.substr(pos) : clean.substr(pos, nl - pos);

        if (para.empty()) {
            lines.push_back("");
        } else {
            std::string cur;
            size_t i = 0;
            while (i < para.size()) {
                while (i < para.size() && para[i] == ' ' && cur.empty()) ++i;
                if (i >= para.size()) break;

                size_t sp = para.find(' ', i);
                std::string word = (sp == std::string::npos) ? para.substr(i) : para.substr(i, sp - i);
                i = (sp == std::string::npos) ? para.size() : sp + 1;

                std::string candidate = cur.empty() ? word : (cur + " " + word);
                if (measureSanitized(candidate, scale) <= maxW) {
                    cur = std::move(candidate);
                } else {
                    if (!cur.empty()) {
                        lines.push_back(std::move(cur));
                        cur.clear();
                        if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) break;
                    }
                    if (measureSanitized(word, scale) > maxW) {
                        std::string chunk;
                        size_t wi = 0;
                        while (wi < word.size()) {
                            size_t cpLen = 1;
                            unsigned char lead = static_cast<unsigned char>(word[wi]);
                            if ((lead & 0xE0) == 0xC0) cpLen = 2;
                            else if ((lead & 0xF0) == 0xE0) cpLen = 3;
                            else if ((lead & 0xF8) == 0xF0) cpLen = 4;
                            if (wi + cpLen > word.size()) cpLen = word.size() - wi;

                            std::string next = chunk + word.substr(wi, cpLen);
                            if (!chunk.empty() && measureSanitized(next, scale) > maxW) {
                                lines.push_back(std::move(chunk));
                                chunk = word.substr(wi, cpLen);
                                if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) break;
                            } else {
                                chunk = std::move(next);
                            }
                            wi += cpLen;
                        }
                        cur = std::move(chunk);
                    } else {
                        cur = std::move(word);
                    }
                }
                if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) break;
            }
            if (!cur.empty() && (maxLines <= 0 || static_cast<int>(lines.size()) < maxLines)) {
                lines.push_back(std::move(cur));
            }
        }

        if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) {
            lines.resize(static_cast<size_t>(maxLines));
            break;
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }

    WrapCacheEntry& slot = wrapCache_[wrapCacheCursor_];
    wrapCacheCursor_ = (wrapCacheCursor_ + 1) % wrapCache_.size();
    slot.keyHash = h;
    slot.textLen = len;
    slot.maxWInt = mw;
    slot.scaleInt = sc;
    slot.maxLines = maxLines;
    slot.lines = std::move(lines);
    slot.valid = true;
    return slot.lines;
}

float Renderer::measureWrappedHeight(const std::string& text, float maxW, float scale, int maxLines) {
    const auto& lines = getWrappedLines(text, maxW, scale, maxLines);
    float lineH = 29.0f * scale;
    return static_cast<float>(lines.size()) * lineH;
}

float Renderer::drawWrappedText(const std::string& text, float x, float y, float maxW,
                                float scale, uint32_t color, int maxLines,
                                const std::vector<Facet>* facets,
                                uint32_t facetColor) {
    const auto& lines = getWrappedLines(text, maxW, scale, maxLines);
    float lineH = 29.0f * scale;
    bool highlight = (facets != nullptr && !facets->empty() && facetColor != 0);

    float curY = y;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::string& line = lines[li];
        if (!highlight) {
            drawSanitized(line, x, curY, scale, color, false, false, false);
        } else {
            auto lineFacets = RichText::detectFacets(line);
            if (lineFacets.empty()) {
                drawSanitized(line, x, curY, scale, color, false, false, false);
            } else {
                auto spans = RichText::buildSpans(line, lineFacets);
                float curX = x;
                for (const auto& sp : spans) {
                    drawSanitized(sp.text, curX, curY, scale, sp.isFacet ? facetColor : color,
                                  sp.isFacet, false, false);
                    curX += measureSanitized(sp.text, scale);
                }
            }
        }
        curY += lineH;
    }
    return static_cast<float>(lines.size()) * lineH;
}

void Renderer::drawWifiIcon(float x, float y, int strength, uint32_t color, uint32_t dimColor) {
    for (int i = 0; i < 3; ++i) {
        float bh = 3.2f + i * 2.6f;
        uint32_t c = (i < strength) ? color : dimColor;
        drawRoundedRect(x + i * 4.2f, y + (8.4f - bh), 3.0f, bh, 1.0f, c);
    }
}

void Renderer::drawBatteryIcon(float x, float y, int percent, bool charging, uint32_t color, uint32_t lowColor) {
    int pct = std::max(0, std::min(100, percent));
    uint32_t frameCol = (pct <= 15 && !charging) ? lowColor : color;
    uint32_t fillCol = charging ? rgbHex(0x4ADE80)
                       : (pct <= 15 ? lowColor : (pct <= 25 ? rgbHex(0xFBBF24) : color));

    // Crisp battery shell + positive terminal cap
    drawRoundedRectOutline(x, y, 16.0f, 9.0f, 1.8f, 1.3f, frameCol);
    drawRect(x + 16.0f, y + 2.5f, 2.0f, 4.0f, frameCol);

    // Accurate continuous fill bar proportional to real 0..100% battery charge
    float fillW = std::max(pct > 0 ? 1.5f : 0.0f, 12.6f * (static_cast<float>(pct) / 100.0f));
    if (fillW > 0.0f) {
        drawRoundedRect(x + 1.7f, y + 1.7f, fillW, 5.6f, 1.0f, fillCol);
    }

    // Crisp charging indicator bolt when plugged into AC/USB
    if (charging) {
        drawLine(x + 9.0f, y + 1.2f, x + 6.5f, y + 4.8f, 1.4f, rgbHex(0x0A1624));
        drawLine(x + 6.5f, y + 4.8f, x + 9.5f, y + 4.8f, 1.4f, rgbHex(0x0A1624));
        drawLine(x + 9.5f, y + 4.8f, x + 7.0f, y + 8.0f, 1.4f, rgbHex(0x0A1624));
    }
}

#ifdef __3DS__
void Renderer::drawTexture(const C2D_Image& img, float x, float y, float w, float h, float alpha) {
    if (!img.tex || !img.subtex || img.subtex->width == 0 || img.subtex->height == 0) return;
    C2D_DrawParams params;
    params.pos.x = x;
    params.pos.y = y;
    params.pos.w = w;
    params.pos.h = h;
    params.center.x = 0.0f;
    params.center.y = 0.0f;
    params.depth = kZ;
    params.angle = 0.0f;
    if (alpha < 0.99f) {
        C2D_ImageTint tint;
        C2D_AlphaImageTint(&tint, alpha);
        C2D_DrawImage(img, &params, &tint);
    } else {
        C2D_DrawImage(img, &params, nullptr);
    }
}
#endif

} // namespace moonsky
