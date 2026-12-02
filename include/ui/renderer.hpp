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
    Quote,
    Play,
    Pause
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
    void setLargePostText(bool enabled) { largePostText_ = enabled; }
    float postTextScale(float size) const { return largePostText_ ? size * 1.17f : size; }
    void setLargerAltBadges(bool enabled) { largerAltBadges_ = enabled; }
    float altBadgeScale() const { return largerAltBadges_ ? 1.35f : 1.0f; }
    void shutdown();

    // New 3DS 800px Wide Mode for razor-sharp top screen rendering
    void setWideMode(bool enable);
    bool isWideMode() const { return wideMode_; }

    void beginFrame();
    void beginTopScreen(uint32_t clearColor);
    void beginBottomScreen(uint32_t clearColor);
    void endFrame();

    // Scissor clipping (screen-space coords, automatically rotated & scaled for PICA200)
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

    // Text rendering & layout (using citro2d system font + emoji/symbol sanitization)
    float measureText(const std::string& text, float scale);
    void drawText(const std::string& text, float x, float y, float scale, uint32_t color,
                  bool emphasized = false, bool centered = false, bool rightAlign = false);
    void drawTextTruncated(const std::string& text, float x, float y, float maxW,
                           float scale, uint32_t color, bool emphasized = false);

    // Word-wrapping text (with cached layout & optional facet highlighting); returns total height in px
    float measureWrappedHeight(const std::string& text, float maxW, float scale, int maxLines = 0);
    float drawWrappedText(const std::string& text, float x, float y, float maxW,
                          float scale, uint32_t color, int maxLines = 0,
                          const std::vector<Facet>* facets = nullptr,
                          uint32_t facetColor = 0);

    // Hardware status icons (Wi-Fi bars, Real 0-100% Battery)
    void drawWifiIcon(float x, float y, int strength, uint32_t color, uint32_t dimColor);
    void drawBatteryIcon(float x, float y, int percent, bool charging, uint32_t color, uint32_t lowColor);

#ifdef __3DS__
    void drawTexture(const C2D_Image& img, float x, float y, float w, float h, float alpha = 1.0f);
#endif

private:
    struct WrapCacheEntry {
        uint64_t keyHash = 0;
        size_t textLen = 0;
        int maxWInt = 0;
        int scaleInt = 0;
        int maxLines = 0;
        std::vector<std::string> lines;
        bool valid = false;
    };

    float curScreenW_ = kTopW;
    float curScreenH_ = kTopH;
    bool wideMode_ = false;
    bool largePostText_ = false;
    bool largerAltBadges_ = false;
    bool onTopScreen_ = false;
    std::vector<Rect> clipStack_;
    std::vector<WrapCacheEntry> wrapCache_;
    size_t wrapCacheCursor_ = 0;

    void applyCurrentClip();
    std::string prepareText(const std::string& text) const;
    const std::vector<std::string>& getWrappedLines(const std::string& text, float maxW, float scale, int maxLines);
    float measureSanitized(const std::string& clean, float scale);
    float measurePlainText(const std::string& clean, float scale);
    void drawSanitized(const std::string& clean, float x, float y, float scale, uint32_t color,
                       bool emphasized, bool centered, bool rightAlign);
    void drawPlainText(const std::string& clean, float x, float y, float scale, uint32_t color,
                       bool emphasized, bool centered, bool rightAlign);

#ifdef __3DS__
    C3D_RenderTarget* topTarget_ = nullptr;
    C3D_RenderTarget* botTarget_ = nullptr;
    C2D_TextBuf textBuf_ = nullptr;
    C2D_TextBuf measureBuf_ = nullptr;
    C2D_SpriteSheet emojiAtlas_ = nullptr;
#endif
};

} // namespace moonsky
