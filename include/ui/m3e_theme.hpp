#pragma once

#include <cstdint>
#include <string>

namespace moonsky {

// Packed RGBA8 color matching citro2d C2D_Color32(r, g, b, a):
// bits 0..7 = R, 8..15 = G, 16..23 = B, 24..31 = A
constexpr uint32_t rgba32(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return static_cast<uint32_t>(r) |
           (static_cast<uint32_t>(g) << 8) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(a) << 24);
}

constexpr uint32_t rgbHex(uint32_t hex, uint8_t a = 255) {
    return rgba32(static_cast<uint8_t>((hex >> 16) & 0xFF),
                  static_cast<uint8_t>((hex >> 8) & 0xFF),
                  static_cast<uint8_t>(hex & 0xFF),
                  a);
}

uint32_t colorWithAlpha(uint32_t c, uint8_t a);
uint32_t colorScaleAlpha(uint32_t c, float alphaMul);
uint32_t lerpColor(uint32_t a, uint32_t b, float t);
uint32_t blendOver(uint32_t bg, uint32_t fg);

enum class ThemeMode {
    BlueDark = 0,
    BlueLight = 1,
    MidnightOled = 2
};

enum class BlueAccent {
    BlueskyAzure = 0,
    CobaltExpressive = 1,
    SkyMist = 2,
    DeepOcean = 3
};

struct M3EColorScheme {
    // Primary roles
    uint32_t primary = 0;
    uint32_t onPrimary = 0;
    uint32_t primaryContainer = 0;
    uint32_t onPrimaryContainer = 0;

    // Secondary roles
    uint32_t secondary = 0;
    uint32_t onSecondary = 0;
    uint32_t secondaryContainer = 0;
    uint32_t onSecondaryContainer = 0;

    // Tertiary roles
    uint32_t tertiary = 0;
    uint32_t onTertiary = 0;
    uint32_t tertiaryContainer = 0;
    uint32_t onTertiaryContainer = 0;

    // Surface tonal elevation roles (M3 Expressive 5-step containers)
    uint32_t surface = 0;
    uint32_t surfaceDim = 0;
    uint32_t surfaceBright = 0;
    uint32_t surfaceContainerLowest = 0;
    uint32_t surfaceContainerLow = 0;
    uint32_t surfaceContainer = 0;
    uint32_t surfaceContainerHigh = 0;
    uint32_t surfaceContainerHighest = 0;

    uint32_t onSurface = 0;
    uint32_t onSurfaceVariant = 0;
    uint32_t outline = 0;
    uint32_t outlineVariant = 0;

    uint32_t inverseSurface = 0;
    uint32_t inverseOnSurface = 0;
    uint32_t inversePrimary = 0;

    uint32_t error = 0;
    uint32_t onError = 0;
    uint32_t errorContainer = 0;
    uint32_t onErrorContainer = 0;
    uint32_t scrim = 0;

    // Expressive semantic social accents harmonized with M3E blue
    uint32_t likeAccent = 0;
    uint32_t repostAccent = 0;
    uint32_t bookmarkAccent = 0;
    uint32_t verifiedAccent = 0;
    uint32_t linkAccent = 0;
    uint32_t onlineGreen = 0;

    // Hero expressive gradient stops
    uint32_t heroGradTop = 0;
    uint32_t heroGradBottom = 0;

    bool isDark = true;
};

struct M3EShapeTokens {
    float extraSmall = 4.0f;
    float small = 8.0f;
    float medium = 12.0f;
    float large = 16.0f;
    float largeIncreased = 20.0f;
    float extraLarge = 24.0f;
    float full = 999.0f;
};

struct M3ETypeScale {
    // 3DS C2D system font scale factors (1.0f ~ 30px height, so 0.42..0.78 are crisp on 240p)
    float display = 0.72f;
    float headline = 0.60f;
    float titleLarge = 0.54f;
    float titleMedium = 0.48f;
    float bodyLarge = 0.45f;
    float bodyMedium = 0.41f;
    float labelLarge = 0.40f;
    float labelSmall = 0.35f;
};

class M3ETheme {
public:
    static M3EColorScheme build(ThemeMode mode, BlueAccent accent);
    static const M3EShapeTokens& shapes();
    static const M3ETypeScale& typography();
    static std::string themeModeName(ThemeMode m);
    static std::string accentName(BlueAccent a);
};

} // namespace moonsky
