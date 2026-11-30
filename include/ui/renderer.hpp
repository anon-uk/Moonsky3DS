#pragma once

#include "atproto/models.hpp"
#include "ui/m3e_motion.hpp"
#include "ui/m3e_theme.hpp"

#include <cstdint>
#include <string>
#include <vector>

#ifdef __3DS__
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#endif

namespace moonsky {

enum class IconType {
    Home,
    Search,
    Chat,
    Bell,
    Profile,
    Heart,
    HeartFilled,
    Repost,
    Reply,
    Bookmark,
    BookmarkFilled,
    Compose,
    Send,
    Back,
    More,
    Settings,
    Verified,
    Image,
    Video,
    Link,
    Lock,
    Shield,
    List,
    StarterPack,
    Trending,
    Plus,
    Check,
    Close,
    Pin,
    Trash,
    Refresh,
    Download,
    Globe,
    Quote
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    bool contains(float px, float py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

class Renderer {
public:
    static constexpr float kTopW = 400.0f;
    static constexpr float kTopH = 240.0f;
    static constexpr float kBotW = 320.0f;
    static constexpr float kBotH = 240.0f;

    bool init();
    void shutdown();

    void beginFrame();
    void beginTopScreen(uint32_t clearColor);
    void beginBottomScreen(uint32_t clearColor);
    void endFrame();

    // Scissor clipping (screen-space coords, automatically rotated for PICA200)
    void pushClip(float x, float y, float w, float h);
    void popClip();

    // Core M3E geometric primitives
    void drawRect(float x, float y, float w, float h, uint32_t color);
    void drawGradientRect(float x, float y, float w, float h, uint32_t topColor, uint32_t botColor);
    void drawCircle(float cx, float cy, float radius, uint32_t color);
    void drawCircleRing(float cx, float cy, float radius, float thickness, uint32_t color);
    void drawLine(float x0, float y0, float x1, float y1, float thickness, uint32_t color);

    void drawRoundedRect(float x, float y, float w, float h, float radius, uint32_t color);
    void drawRoundedRectOutline(float x, float y, float w, float h, float radius, float thickness, uint32_t color);
    void drawPill(float x, float y, float w, float h, uint32_t color);
    void drawShadow(float x, float y, float w, float h, float radius, float elevation = 2.0f);

    // Expressive M3E artwork & animations
    void drawMorphingLoader(float cx, float cy, float radius, const MorphingLoaderState& state, uint32_t color);
    void drawWavyProgress(float x, float y, float w, float progress, float phase,
                          uint32_t trackColor, uint32_t activeColor);
    void drawRipple(const RippleEffect& r, uint32_t color);
    void drawMoonLogo(float cx, float cy, float radius, float glowPhase,
                      uint32_t moonColor, uint32_t cutColor);

    // Crisp vector icon renderer
    void drawIcon(IconType icon, float cx, float cy, float size, uint32_t color);

    // Text rendering & layout (using citro2d system font)
    float measureText(const std::string& text, float scale);
    void drawText(const std::string& text, float x, float y, float scale, uint32_t color,
                  bool emphasized = false, bool centered = false, bool rightAlign = false);
    void drawTextTruncated(const std::string& text, float x, float y, float maxW,
                           float scale, uint32_t color, bool emphasized = false);

    // Word-wrapping text (with optional facet color highlighting); returns total height in px
    float measureWrappedHeight(const std::string& text, float maxW, float scale, int maxLines = 0);
    float drawWrappedText(const std::string& text, float x, float y, float maxW,
                          float scale, uint32_t color, int maxLines = 0,
                          const std::vector<Facet>* facets = nullptr,
                          uint32_t facetColor = 0);

    // Hardware status icons (Wi-Fi bars, Battery)
    void drawWifiIcon(float x, float y, int strength, uint32_t color, uint32_t dimColor);
    void drawBatteryIcon(float x, float y, uint8_t level, bool charging, uint32_t color, uint32_t lowColor);

#ifdef __3DS__
    void drawTexture(const C2D_Image& img, float x, float y, float w, float h, float alpha = 1.0f);
#endif

private:
    float curScreenW_ = kTopW;
    float curScreenH_ = kTopH;
    std::vector<Rect> clipStack_;
    void applyCurrentClip();

#ifdef __3DS__
    C3D_RenderTarget* topTarget_ = nullptr;
    C3D_RenderTarget* botTarget_ = nullptr;
    C2D_TextBuf textBuf_ = nullptr;
    C2D_TextBuf measureBuf_ = nullptr;
#endif
};

} // namespace moonsky
