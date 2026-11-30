#include "ui/renderer.hpp"
#include "atproto/richtext.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace moonsky {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kZ = 0.5f;

std::vector<std::string> wrapLines(Renderer& r, const std::string& text, float maxW, float scale, int maxLines) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string para = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);

        if (para.empty()) {
            lines.push_back("");
        } else {
            std::string cur;
            size_t i = 0;
            while (i < para.size()) {
                // Skip leading spaces on new wrapped lines
                while (i < para.size() && para[i] == ' ' && cur.empty()) ++i;
                if (i >= para.size()) break;

                size_t sp = para.find(' ', i);
                std::string word = (sp == std::string::npos) ? para.substr(i) : para.substr(i, sp - i);
                i = (sp == std::string::npos) ? para.size() : sp + 1;

                std::string candidate = cur.empty() ? word : (cur + " " + word);
                if (r.measureText(candidate, scale) <= maxW) {
                    cur = std::move(candidate);
                } else {
                    if (!cur.empty()) {
                        lines.push_back(std::move(cur));
                        cur.clear();
                        if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) return lines;
                    }
                    // Break very long single word (e.g. URL) by characters
                    if (r.measureText(word, scale) > maxW) {
                        std::string chunk;
                        size_t wi = 0;
                        while (wi < word.size()) {
                            // Step one UTF-8 codepoint
                            size_t cpLen = 1;
                            unsigned char lead = static_cast<unsigned char>(word[wi]);
                            if ((lead & 0xE0) == 0xC0) cpLen = 2;
                            else if ((lead & 0xF0) == 0xE0) cpLen = 3;
                            else if ((lead & 0xF8) == 0xF0) cpLen = 4;
                            if (wi + cpLen > word.size()) cpLen = word.size() - wi;

                            std::string next = chunk + word.substr(wi, cpLen);
                            if (!chunk.empty() && r.measureText(next, scale) > maxW) {
                                lines.push_back(std::move(chunk));
                                chunk = word.substr(wi, cpLen);
                                if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) return lines;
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
            }
            if (!cur.empty()) {
                lines.push_back(std::move(cur));
            }
        }

        if (maxLines > 0 && static_cast<int>(lines.size()) >= maxLines) {
            lines.resize(static_cast<size_t>(maxLines));
            return lines;
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}

} // namespace

bool Renderer::init() {
#ifdef __3DS__
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
    C2D_Init(16384);
    C2D_Prepare();

    topTarget_ = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    botTarget_ = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    textBuf_ = C2D_TextBufNew(12288);
    return topTarget_ != nullptr && botTarget_ != nullptr && textBuf_ != nullptr;
#else
    return true;
#endif
}

void Renderer::shutdown() {
#ifdef __3DS__
    if (textBuf_) {
        C2D_TextBufDelete(textBuf_);
        textBuf_ = nullptr;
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

    // PICA200 rotated framebuffer coordinates: fb_x = 240 - screen_y, fb_y = screen_x
    int fbLeft = 240 - sy1;
    int fbRight = 240 - sy0;
    int fbTop = sx0;
    int fbBot = sx1;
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

void Renderer::drawButterflyLogo(float cx, float cy, float size, float flapPhase,
                                 uint32_t primaryColor, uint32_t accentColor) {
#ifdef __3DS__
    float flap = 0.88f + 0.12f * std::sin(flapPhase);
    // Subtle M3E crescent moon aura behind the butterfly
    drawCircle(cx + size * 0.22f, cy - size * 0.22f, size * 0.42f, colorScaleAlpha(accentColor, 0.35f));

    // Symmetric expressive butterfly wings built with smooth discs + triangles
    for (int side : {-1, 1}) {
        float sx = static_cast<float>(side) * flap;
        // Upper wing
        float ux = cx + sx * size * 0.42f;
        float uy = cy - size * 0.20f;
        C2D_DrawCircleSolid(ux, uy, kZ, size * 0.32f, primaryColor);
        C2D_DrawTriangle(cx, cy, primaryColor,
                         ux, uy - size * 0.28f, primaryColor,
                         ux + sx * size * 0.16f, uy + size * 0.18f, primaryColor, kZ);
        // Lower wing
        float lx = cx + sx * size * 0.30f;
        float ly = cy + size * 0.26f;
        C2D_DrawCircleSolid(lx, ly, kZ, size * 0.22f, primaryColor);
        C2D_DrawTriangle(cx, cy + size * 0.05f, primaryColor,
                         lx, ly + size * 0.16f, primaryColor,
                         lx + sx * size * 0.14f, ly - size * 0.12f, primaryColor, kZ);
    }
    // Center body
    drawPill(cx - size * 0.08f, cy - size * 0.24f, size * 0.16f, size * 0.56f, primaryColor);
#endif
}

void Renderer::drawIcon(IconType icon, float cx, float cy, float s, uint32_t color) {
    float r = s * 0.5f;
    switch (icon) {
        case IconType::Home: {
            // Roof triangle + house body
#ifdef __3DS__
            C2D_DrawTriangle(cx, cy - r, color,
                             cx - r, cy - r * 0.05f, color,
                             cx + r, cy - r * 0.05f, color, kZ);
#endif
            drawRoundedRect(cx - r * 0.68f, cy - r * 0.1f, r * 1.36f, r * 1.05f, 2.0f, color);
            break;
        }
        case IconType::Search: {
            drawCircleRing(cx - r * 0.15f, cy - r * 0.15f, r * 0.58f, 1.8f, color);
            drawLine(cx + r * 0.28f, cy + r * 0.28f, cx + r * 0.85f, cy + r * 0.85f, 2.2f, color);
            break;
        }
        case IconType::Chat: {
            drawRoundedRect(cx - r * 0.85f, cy - r * 0.65f, r * 1.7f, r * 1.25f, r * 0.45f, color);
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.45f, cy + r * 0.45f, color,
                             cx - r * 0.75f, cy + r * 0.92f, color,
                             cx + r * 0.05f, cy + r * 0.55f, color, kZ);
#endif
            break;
        }
        case IconType::Bell: {
            drawCircle(cx, cy - r * 0.22f, r * 0.52f, color);
            drawRect(cx - r * 0.52f, cy - r * 0.22f, r * 1.04f, r * 0.65f, color);
            drawPill(cx - r * 0.78f, cy + r * 0.34f, r * 1.56f, r * 0.28f, color);
            drawCircle(cx, cy + r * 0.75f, r * 0.22f, color);
            break;
        }
        case IconType::Profile: {
            drawCircle(cx, cy - r * 0.38f, r * 0.40f, color);
            drawRoundedRect(cx - r * 0.72f, cy + r * 0.12f, r * 1.44f, r * 0.76f, r * 0.45f, color);
            break;
        }
        case IconType::Heart:
        case IconType::HeartFilled: {
            float hr = r * 0.46f;
            if (icon == IconType::HeartFilled) {
                drawCircle(cx - hr * 0.78f, cy - hr * 0.25f, hr, color);
                drawCircle(cx + hr * 0.78f, cy - hr * 0.25f, hr, color);
#ifdef __3DS__
                C2D_DrawTriangle(cx - hr * 1.55f, cy + hr * 0.05f, color,
                                 cx + hr * 1.55f, cy + hr * 0.05f, color,
                                 cx, cy + r * 0.95f, color, kZ);
#endif
            } else {
                drawLine(cx, cy - r * 0.25f, cx - r * 0.45f, cy - r * 0.68f, 1.5f, color);
                drawLine(cx - r * 0.45f, cy - r * 0.68f, cx - r * 0.85f, cy - r * 0.15f, 1.5f, color);
                drawLine(cx - r * 0.85f, cy - r * 0.15f, cx, cy + r * 0.82f, 1.6f, color);
                drawLine(cx, cy - r * 0.25f, cx + r * 0.45f, cy - r * 0.68f, 1.5f, color);
                drawLine(cx + r * 0.45f, cy - r * 0.68f, cx + r * 0.85f, cy - r * 0.15f, 1.5f, color);
                drawLine(cx + r * 0.85f, cy - r * 0.15f, cx, cy + r * 0.82f, 1.6f, color);
            }
            break;
        }
        case IconType::Repost: {
            drawLine(cx - r * 0.75f, cy - r * 0.35f, cx + r * 0.65f, cy - r * 0.35f, 1.6f, color);
            drawLine(cx + r * 0.65f, cy - r * 0.35f, cx + r * 0.65f, cy + r * 0.15f, 1.6f, color);
            drawLine(cx + r * 0.75f, cy + r * 0.35f, cx - r * 0.65f, cy + r * 0.35f, 1.6f, color);
            drawLine(cx - r * 0.65f, cy + r * 0.35f, cx - r * 0.65f, cy - r * 0.15f, 1.6f, color);
            // Arrowheads
            drawLine(cx - r * 0.75f, cy - r * 0.35f, cx - r * 0.35f, cy - r * 0.70f, 1.6f, color);
            drawLine(cx + r * 0.75f, cy + r * 0.35f, cx + r * 0.35f, cy + r * 0.70f, 1.6f, color);
            break;
        }
        case IconType::Reply: {
            drawRoundedRectOutline(cx - r * 0.75f, cy - r * 0.60f, r * 1.5f, r * 1.05f, r * 0.38f, 1.5f, color);
            drawLine(cx - r * 0.35f, cy + r * 0.45f, cx - r * 0.65f, cy + r * 0.85f, 1.5f, color);
            break;
        }
        case IconType::Bookmark:
        case IconType::BookmarkFilled: {
            if (icon == IconType::BookmarkFilled) {
                drawRoundedRect(cx - r * 0.55f, cy - r * 0.80f, r * 1.1f, r * 1.35f, 2.0f, color);
#ifdef __3DS__
                C2D_DrawTriangle(cx - r * 0.55f, cy + r * 0.40f, color,
                                 cx - r * 0.55f, cy + r * 0.90f, color,
                                 cx, cy + r * 0.45f, color, kZ);
                C2D_DrawTriangle(cx + r * 0.55f, cy + r * 0.40f, color,
                                 cx + r * 0.55f, cy + r * 0.90f, color,
                                 cx, cy + r * 0.45f, color, kZ);
#endif
            } else {
                drawLine(cx - r * 0.55f, cy - r * 0.75f, cx + r * 0.55f, cy - r * 0.75f, 1.5f, color);
                drawLine(cx - r * 0.55f, cy - r * 0.75f, cx - r * 0.55f, cy + r * 0.80f, 1.5f, color);
                drawLine(cx + r * 0.55f, cy - r * 0.75f, cx + r * 0.55f, cy + r * 0.80f, 1.5f, color);
                drawLine(cx - r * 0.55f, cy + r * 0.80f, cx, cy + r * 0.35f, 1.5f, color);
                drawLine(cx + r * 0.55f, cy + r * 0.80f, cx, cy + r * 0.35f, 1.5f, color);
            }
            break;
        }
        case IconType::Compose: {
            drawLine(cx - r * 0.65f, cy + r * 0.65f, cx + r * 0.55f, cy - r * 0.55f, 2.4f, color);
            drawCircle(cx + r * 0.62f, cy - r * 0.62f, r * 0.18f, color);
            drawLine(cx - r * 0.72f, cy + r * 0.72f, cx - r * 0.25f, cy + r * 0.65f, 1.8f, color);
            break;
        }
        case IconType::Send: {
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.75f, cy - r * 0.65f, color,
                             cx + r * 0.85f, cy, color,
                             cx - r * 0.75f, cy + r * 0.65f, color, kZ);
#endif
            break;
        }
        case IconType::Back: {
            drawLine(cx + r * 0.65f, cy, cx - r * 0.65f, cy, 2.0f, color);
            drawLine(cx - r * 0.65f, cy, cx - r * 0.05f, cy - r * 0.60f, 2.0f, color);
            drawLine(cx - r * 0.65f, cy, cx - r * 0.05f, cy + r * 0.60f, 2.0f, color);
            break;
        }
        case IconType::More: {
            drawCircle(cx - r * 0.62f, cy, r * 0.20f, color);
            drawCircle(cx, cy, r * 0.20f, color);
            drawCircle(cx + r * 0.62f, cy, r * 0.20f, color);
            break;
        }
        case IconType::Settings: {
            drawCircleRing(cx, cy, r * 0.58f, 2.2f, color);
            drawCircle(cx, cy, r * 0.24f, color);
            break;
        }
        case IconType::Verified: {
            drawCircle(cx, cy, r * 0.85f, color);
            drawLine(cx - r * 0.38f, cy + r * 0.05f, cx - r * 0.08f, cy + r * 0.38f, 1.6f, rgbHex(0xFFFFFF));
            drawLine(cx - r * 0.08f, cy + r * 0.38f, cx + r * 0.45f, cy - r * 0.32f, 1.6f, rgbHex(0xFFFFFF));
            break;
        }
        case IconType::Image: {
            drawRoundedRectOutline(cx - r * 0.8f, cy - r * 0.65f, r * 1.6f, r * 1.3f, 2.0f, 1.5f, color);
            drawCircle(cx - r * 0.32f, cy - r * 0.22f, r * 0.18f, color);
            drawLine(cx - r * 0.65f, cy + r * 0.50f, cx - r * 0.05f, cy, 1.5f, color);
            drawLine(cx - r * 0.05f, cy, cx + r * 0.55f, cy + r * 0.50f, 1.5f, color);
            break;
        }
        case IconType::Video: {
            drawRoundedRectOutline(cx - r * 0.85f, cy - r * 0.60f, r * 1.7f, r * 1.2f, 2.5f, 1.5f, color);
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.22f, cy - r * 0.32f, color,
                             cx + r * 0.38f, cy, color,
                             cx - r * 0.22f, cy + r * 0.32f, color, kZ);
#endif
            break;
        }
        case IconType::Link: {
            drawCircleRing(cx - r * 0.28f, cy, r * 0.42f, 1.6f, color);
            drawCircleRing(cx + r * 0.28f, cy, r * 0.42f, 1.6f, color);
            break;
        }
        case IconType::Lock: {
            drawCircleRing(cx, cy - r * 0.28f, r * 0.38f, 1.6f, color);
            drawRoundedRect(cx - r * 0.58f, cy - r * 0.05f, r * 1.16f, r * 0.85f, 2.0f, color);
            break;
        }
        case IconType::Shield: {
            drawRoundedRect(cx - r * 0.65f, cy - r * 0.75f, r * 1.3f, r * 0.95f, 2.5f, color);
#ifdef __3DS__
            C2D_DrawTriangle(cx - r * 0.65f, cy + r * 0.15f, color,
                             cx + r * 0.65f, cy + r * 0.15f, color,
                             cx, cy + r * 0.90f, color, kZ);
#endif
            break;
        }
        case IconType::List: {
            for (float dy : {-0.48f, 0.0f, 0.48f}) {
                drawCircle(cx - r * 0.62f, cy + dy * r, r * 0.14f, color);
                drawLine(cx - r * 0.25f, cy + dy * r, cx + r * 0.75f, cy + dy * r, 1.8f, color);
            }
            break;
        }
        case IconType::StarterPack: {
            drawRoundedRectOutline(cx - r * 0.72f, cy - r * 0.72f, r * 1.44f, r * 1.44f, 3.0f, 1.6f, color);
            drawCircle(cx, cy - r * 0.12f, r * 0.28f, color);
            drawPill(cx - r * 0.40f, cy + r * 0.24f, r * 0.80f, r * 0.26f, color);
            break;
        }
        case IconType::Trending: {
            drawLine(cx - r * 0.75f, cy + r * 0.45f, cx - r * 0.15f, cy - r * 0.10f, 1.8f, color);
            drawLine(cx - r * 0.15f, cy - r * 0.10f, cx + r * 0.18f, cy + r * 0.20f, 1.8f, color);
            drawLine(cx + r * 0.18f, cy + r * 0.20f, cx + r * 0.75f, cy - r * 0.50f, 1.8f, color);
            drawLine(cx + r * 0.35f, cy - r * 0.50f, cx + r * 0.75f, cy - r * 0.50f, 1.8f, color);
            drawLine(cx + r * 0.75f, cy - r * 0.10f, cx + r * 0.75f, cy - r * 0.50f, 1.8f, color);
            break;
        }
        case IconType::Plus: {
            drawLine(cx - r * 0.70f, cy, cx + r * 0.70f, cy, 2.2f, color);
            drawLine(cx, cy - r * 0.70f, cx, cy + r * 0.70f, 2.2f, color);
            break;
        }
        case IconType::Check: {
            drawLine(cx - r * 0.62f, cy + r * 0.05f, cx - r * 0.12f, cy + r * 0.55f, 2.0f, color);
            drawLine(cx - r * 0.12f, cy + r * 0.55f, cx + r * 0.68f, cy - r * 0.48f, 2.0f, color);
            break;
        }
        case IconType::Close: {
            drawLine(cx - r * 0.58f, cy - r * 0.58f, cx + r * 0.58f, cy + r * 0.58f, 2.0f, color);
            drawLine(cx + r * 0.58f, cy - r * 0.58f, cx - r * 0.58f, cy + r * 0.58f, 2.0f, color);
            break;
        }
        case IconType::Pin: {
            drawCircle(cx, cy - r * 0.35f, r * 0.36f, color);
            drawLine(cx, cy, cx, cy + r * 0.80f, 1.8f, color);
            break;
        }
        case IconType::Trash: {
            drawLine(cx - r * 0.68f, cy - r * 0.52f, cx + r * 0.68f, cy - r * 0.52f, 1.8f, color);
            drawRoundedRectOutline(cx - r * 0.50f, cy - r * 0.45f, r * 1.0f, r * 1.25f, 2.0f, 1.5f, color);
            break;
        }
        case IconType::Refresh: {
            drawCircleRing(cx, cy, r * 0.62f, 1.8f, color);
            drawLine(cx + r * 0.45f, cy - r * 0.62f, cx + r * 0.75f, cy - r * 0.15f, 1.8f, color);
            break;
        }
        case IconType::Download: {
            drawLine(cx, cy - r * 0.72f, cx, cy + r * 0.35f, 2.0f, color);
            drawLine(cx - r * 0.45f, cy - r * 0.05f, cx, cy + r * 0.40f, 2.0f, color);
            drawLine(cx + r * 0.45f, cy - r * 0.05f, cx, cy + r * 0.40f, 2.0f, color);
            drawLine(cx - r * 0.65f, cy + r * 0.72f, cx + r * 0.65f, cy + r * 0.72f, 2.0f, color);
            break;
        }
        case IconType::Globe: {
            drawCircleRing(cx, cy, r * 0.72f, 1.5f, color);
            drawLine(cx - r * 0.70f, cy, cx + r * 0.70f, cy, 1.2f, color);
            drawLine(cx, cy - r * 0.70f, cx, cy + r * 0.70f, 1.2f, color);
            break;
        }
        case IconType::Quote: {
            drawRoundedRect(cx - r * 0.65f, cy - r * 0.45f, r * 0.45f, r * 0.55f, 2.0f, color);
            drawRoundedRect(cx + r * 0.15f, cy - r * 0.45f, r * 0.45f, r * 0.55f, 2.0f, color);
            break;
        }
    }
}

float Renderer::measureText(const std::string& text, float scale) {
    if (text.empty()) return 0.0f;
#ifdef __3DS__
    C2D_Text t;
    C2D_TextParse(&t, textBuf_, text.c_str());
    float w = 0.0f, h = 0.0f;
    C2D_TextGetDimensions(&t, scale, scale, &w, &h);
    return w;
#else
    return static_cast<float>(text.size()) * 14.0f * scale;
#endif
}

void Renderer::drawText(const std::string& text, float x, float y, float scale, uint32_t color,
                        bool emphasized, bool centered, bool rightAlign) {
    if (text.empty() || ((color >> 24) & 0xFF) == 0) return;
#ifdef __3DS__
    C2D_Text t;
    C2D_TextParse(&t, textBuf_, text.c_str());
    C2D_TextOptimize(&t);
    u32 flags = C2D_WithColor;
    if (centered) flags |= C2D_AlignCenter;
    else if (rightAlign) flags |= C2D_AlignRight;

    C2D_DrawText(&t, flags, x, y, kZ, scale, scale, color);
    if (emphasized) {
        // Material 3 Expressive emphasized weight without altering layout metrics
        C2D_DrawText(&t, flags, x + 0.55f, y, kZ, scale, scale, colorScaleAlpha(color, 0.75f));
    }
#endif
}

void Renderer::drawTextTruncated(const std::string& text, float x, float y, float maxW,
                                 float scale, uint32_t color, bool emphasized) {
    if (text.empty() || maxW <= 4.0f) return;
    if (measureText(text, scale) <= maxW) {
        drawText(text, x, y, scale, color, emphasized);
        return;
    }
    std::string ell = "...";
    float ellW = measureText(ell, scale);
    // Binary search safe UTF-8 prefix
    size_t lo = 0, hi = text.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        std::string sub = RichText::truncateUtf8(text, mid);
        if (measureText(sub, scale) + ellW <= maxW) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    std::string finalStr = RichText::truncateUtf8(text, lo) + ell;
    drawText(finalStr, x, y, scale, color, emphasized);
}

float Renderer::measureWrappedHeight(const std::string& text, float maxW, float scale, int maxLines) {
    auto lines = wrapLines(*this, text, maxW, scale, maxLines);
    float lineH = 29.0f * scale;
    return static_cast<float>(lines.size()) * lineH;
}

float Renderer::drawWrappedText(const std::string& text, float x, float y, float maxW,
                                float scale, uint32_t color, int maxLines,
                                const std::vector<Facet>* facets,
                                uint32_t facetColor) {
    auto lines = wrapLines(*this, text, maxW, scale, maxLines);
    float lineH = 29.0f * scale;
    bool highlight = (facets != nullptr && !facets->empty() && facetColor != 0);

    float curY = y;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::string& line = lines[li];
        if (!highlight) {
            drawText(line, x, curY, scale, color);
        } else {
            // Colorize @mentions, #tags, https:// links inline on this line!
            auto lineFacets = RichText::detectFacets(line);
            if (lineFacets.empty()) {
                drawText(line, x, curY, scale, color);
            } else {
                auto spans = RichText::buildSpans(line, lineFacets);
                float curX = x;
                for (const auto& sp : spans) {
                    drawText(sp.text, curX, curY, scale, sp.isFacet ? facetColor : color, sp.isFacet);
                    curX += measureText(sp.text, scale);
                }
            }
        }
        curY += lineH;
    }
    return static_cast<float>(lines.size()) * lineH;
}

void Renderer::drawWifiIcon(float x, float y, int strength, uint32_t color, uint32_t dimColor) {
    for (int i = 0; i < 3; ++i) {
        float bh = 3.0f + i * 2.5f;
        uint32_t c = (i < strength) ? color : dimColor;
        drawRoundedRect(x + i * 4.0f, y + (8.0f - bh), 2.8f, bh, 1.0f, c);
    }
}

void Renderer::drawBatteryIcon(float x, float y, uint8_t level, bool charging, uint32_t color, uint32_t lowColor) {
    uint32_t col = (level <= 1 && !charging) ? lowColor : color;
    drawRoundedRectOutline(x, y, 14.0f, 8.0f, 1.5f, 1.0f, col);
    drawRect(x + 14.0f, y + 2.0f, 2.0f, 4.0f, col);
    float fill = std::max(0.15f, std::min(1.0f, static_cast<float>(level) / 5.0f));
    drawRoundedRect(x + 1.5f, y + 1.5f, 11.0f * fill, 5.0f, 1.0f, charging ? rgbHex(0x4ADE80) : col);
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
