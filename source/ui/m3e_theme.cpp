#include "ui/m3e_theme.hpp"

#include <algorithm>
#include <cmath>

namespace moonsky {

namespace {

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

} // namespace

uint32_t colorWithAlpha(uint32_t c, uint8_t a) {
    return (c & 0x00FFFFFFu) | (static_cast<uint32_t>(a) << 24);
}

uint32_t colorScaleAlpha(uint32_t c, float alphaMul) {
    uint8_t a = static_cast<uint8_t>((c >> 24) & 0xFF);
    uint8_t na = static_cast<uint8_t>(std::round(a * clamp01(alphaMul)));
    return colorWithAlpha(c, na);
}

uint32_t lerpColor(uint32_t a, uint32_t b, float t) {
    t = clamp01(t);
    auto ch = [t](uint32_t x, uint32_t y, int shift) -> uint8_t {
        float fx = static_cast<float>((x >> shift) & 0xFF);
        float fy = static_cast<float>((y >> shift) & 0xFF);
        return static_cast<uint8_t>(std::round(fx + (fy - fx) * t));
    };
    return rgba32(ch(a, b, 0), ch(a, b, 8), ch(a, b, 16), ch(a, b, 24));
}

uint32_t blendOver(uint32_t bg, uint32_t fg) {
    float a = static_cast<float>((fg >> 24) & 0xFF) / 255.0f;
    return colorWithAlpha(lerpColor(bg, fg, a), 255);
}

const M3EShapeTokens& M3ETheme::shapes() {
    static const M3EShapeTokens kShapes{};
    return kShapes;
}

const M3ETypeScale& M3ETheme::typography() {
    static const M3ETypeScale kType{};
    return kType;
}

std::string M3ETheme::themeModeName(ThemeMode m) {
    switch (m) {
        case ThemeMode::BlueDark: return "Blue Dark";
        case ThemeMode::BlueLight: return "Blue Light";
        case ThemeMode::MidnightOled: return "Midnight OLED";
    }
    return "Blue Dark";
}

std::string M3ETheme::accentName(BlueAccent a) {
    switch (a) {
        case BlueAccent::BlueskyAzure: return "Bluesky Azure";
        case BlueAccent::CobaltExpressive: return "Cobalt Expressive";
        case BlueAccent::SkyMist: return "Sky Mist";
        case BlueAccent::DeepOcean: return "Deep Ocean";
    }
    return "Bluesky Azure";
}

M3EColorScheme M3ETheme::build(ThemeMode mode, BlueAccent accent) {
    M3EColorScheme c;

    // Accent palette stops (Light primary, Dark primary, Light container, Dark container, Tertiary)
    uint32_t lightPrimary = rgbHex(0x0066CC);
    uint32_t darkPrimary = rgbHex(0x7CC4FF);
    uint32_t lightPrimaryContainer = rgbHex(0xD4E9FF);
    uint32_t darkPrimaryContainer = rgbHex(0x00498A);
    uint32_t lightTertiary = rgbHex(0x2F5BE0);
    uint32_t darkTertiary = rgbHex(0xAFC6FF);
    uint32_t heroTop = rgbHex(0x005CE6);
    uint32_t heroBot = rgbHex(0x0099FF);

    switch (accent) {
        case BlueAccent::BlueskyAzure:
            lightPrimary = rgbHex(0x0066CC);
            darkPrimary = rgbHex(0x64B8FF);
            lightPrimaryContainer = rgbHex(0xCFE8FF);
            darkPrimaryContainer = rgbHex(0x004885);
            lightTertiary = rgbHex(0x2658D9);
            darkTertiary = rgbHex(0xA6C4FF);
            heroTop = rgbHex(0x0066E8);
            heroBot = rgbHex(0x14A4FF);
            break;
        case BlueAccent::CobaltExpressive:
            lightPrimary = rgbHex(0x1D4ED8);
            darkPrimary = rgbHex(0x93B4FF);
            lightPrimaryContainer = rgbHex(0xDBE6FF);
            darkPrimaryContainer = rgbHex(0x183A9E);
            lightTertiary = rgbHex(0x0284C7);
            darkTertiary = rgbHex(0x7DD3FC);
            heroTop = rgbHex(0x1E40AF);
            heroBot = rgbHex(0x3B82F6);
            break;
        case BlueAccent::SkyMist:
            lightPrimary = rgbHex(0x0277BD);
            darkPrimary = rgbHex(0x7DD8FF);
            lightPrimaryContainer = rgbHex(0xCBEFFF);
            darkPrimaryContainer = rgbHex(0x004E7C);
            lightTertiary = rgbHex(0x006B8F);
            darkTertiary = rgbHex(0x88E2F7);
            heroTop = rgbHex(0x0284C7);
            heroBot = rgbHex(0x38BDF8);
            break;
        case BlueAccent::DeepOcean:
            lightPrimary = rgbHex(0x1E4B9E);
            darkPrimary = rgbHex(0x8BB5FF);
            lightPrimaryContainer = rgbHex(0xD6E4FF);
            darkPrimaryContainer = rgbHex(0x12377A);
            lightTertiary = rgbHex(0x3B5CCC);
            darkTertiary = rgbHex(0xB5C4FF);
            heroTop = rgbHex(0x153B82);
            heroBot = rgbHex(0x2563EB);
            break;
    }

    c.heroGradTop = heroTop;
    c.heroGradBottom = heroBot;

    if (mode == ThemeMode::BlueLight) {
        c.isDark = false;
        c.primary = lightPrimary;
        c.onPrimary = rgbHex(0xFFFFFF);
        c.primaryContainer = lightPrimaryContainer;
        c.onPrimaryContainer = rgbHex(0x001E3C);

        c.secondary = rgbHex(0x3C6086);
        c.onSecondary = rgbHex(0xFFFFFF);
        c.secondaryContainer = rgbHex(0xD3E5FA);
        c.onSecondaryContainer = rgbHex(0x0A2540);

        c.tertiary = lightTertiary;
        c.onTertiary = rgbHex(0xFFFFFF);
        c.tertiaryContainer = rgbHex(0xDDE5FF);
        c.onTertiaryContainer = rgbHex(0x0B1E59);

        c.surface = rgbHex(0xF6FAFF);
        c.surfaceDim = rgbHex(0xD7E3F2);
        c.surfaceBright = rgbHex(0xFFFFFF);
        c.surfaceContainerLowest = rgbHex(0xFFFFFF);
        c.surfaceContainerLow = rgbHex(0xEFF6FF);
        c.surfaceContainer = rgbHex(0xE6F0FD);
        c.surfaceContainerHigh = rgbHex(0xDCE9FA);
        c.surfaceContainerHighest = rgbHex(0xD1E1F6);

        c.onSurface = rgbHex(0x0F1D2E);
        c.onSurfaceVariant = rgbHex(0x43576E);
        c.outline = rgbHex(0x6D8299);
        c.outlineVariant = rgbHex(0xBDD0E6);

        c.inverseSurface = rgbHex(0x1C2B3D);
        c.inverseOnSurface = rgbHex(0xEEF5FF);
        c.inversePrimary = darkPrimary;

        c.error = rgbHex(0xBA1A1A);
        c.onError = rgbHex(0xFFFFFF);
        c.errorContainer = rgbHex(0xFFDAD6);
        c.onErrorContainer = rgbHex(0x410002);
        c.scrim = rgba32(8, 22, 42, 140);

        c.likeAccent = rgbHex(0xE91E63);
        c.repostAccent = rgbHex(0x0F9D58);
        c.bookmarkAccent = lightPrimary;
        c.verifiedAccent = rgbHex(0x0085FF);
        c.linkAccent = rgbHex(0x0066CC);
        c.onlineGreen = rgbHex(0x16A34A);
    } else if (mode == ThemeMode::BlueDark) {
        c.isDark = true;
        c.primary = darkPrimary;
        c.onPrimary = rgbHex(0x002B52);
        c.primaryContainer = darkPrimaryContainer;
        c.onPrimaryContainer = rgbHex(0xD6EBFF);

        c.secondary = rgbHex(0xA6C6E8);
        c.onSecondary = rgbHex(0x102E4C);
        c.secondaryContainer = rgbHex(0x213D5C);
        c.onSecondaryContainer = rgbHex(0xD4E8FF);

        c.tertiary = darkTertiary;
        c.onTertiary = rgbHex(0x0A255E);
        c.tertiaryContainer = rgbHex(0x1D3B7D);
        c.onTertiaryContainer = rgbHex(0xDCE6FF);

        c.surface = rgbHex(0x0C131E);
        c.surfaceDim = rgbHex(0x090F18);
        c.surfaceBright = rgbHex(0x28364A);
        c.surfaceContainerLowest = rgbHex(0x070C14);
        c.surfaceContainerLow = rgbHex(0x121B29);
        c.surfaceContainer = rgbHex(0x172334);
        c.surfaceContainerHigh = rgbHex(0x1F2E44);
        c.surfaceContainerHighest = rgbHex(0x283A54);

        c.onSurface = rgbHex(0xE4EFFB);
        c.onSurfaceVariant = rgbHex(0x9BB2CC);
        c.outline = rgbHex(0x5E7692);
        c.outlineVariant = rgbHex(0x2C3F58);

        c.inverseSurface = rgbHex(0xE4EFFB);
        c.inverseOnSurface = rgbHex(0x162231);
        c.inversePrimary = lightPrimary;

        c.error = rgbHex(0xFFB4AB);
        c.onError = rgbHex(0x690005);
        c.errorContainer = rgbHex(0x93000A);
        c.onErrorContainer = rgbHex(0xFFDAD6);
        c.scrim = rgba32(0, 6, 16, 175);

        c.likeAccent = rgbHex(0xFF5C8D);
        c.repostAccent = rgbHex(0x34D399);
        c.bookmarkAccent = darkPrimary;
        c.verifiedAccent = rgbHex(0x38A8FF);
        c.linkAccent = rgbHex(0x6EC1FF);
        c.onlineGreen = rgbHex(0x4ADE80);
    } else {
        // Midnight OLED Blue
        c.isDark = true;
        c.primary = darkPrimary;
        c.onPrimary = rgbHex(0x002447);
        c.primaryContainer = darkPrimaryContainer;
        c.onPrimaryContainer = rgbHex(0xD8ECFF);

        c.secondary = rgbHex(0x98BEE8);
        c.onSecondary = rgbHex(0x0A2440);
        c.secondaryContainer = rgbHex(0x142A45);
        c.onSecondaryContainer = rgbHex(0xCFE4FF);

        c.tertiary = darkTertiary;
        c.onTertiary = rgbHex(0x081E4D);
        c.tertiaryContainer = rgbHex(0x132B66);
        c.onTertiaryContainer = rgbHex(0xD9E4FF);

        c.surface = rgbHex(0x000000);
        c.surfaceDim = rgbHex(0x000000);
        c.surfaceBright = rgbHex(0x182538);
        c.surfaceContainerLowest = rgbHex(0x000000);
        c.surfaceContainerLow = rgbHex(0x070D17);
        c.surfaceContainer = rgbHex(0x0C1524);
        c.surfaceContainerHigh = rgbHex(0x122036);
        c.surfaceContainerHighest = rgbHex(0x1B2D4A);

        c.onSurface = rgbHex(0xECF4FF);
        c.onSurfaceVariant = rgbHex(0x8FA9C7);
        c.outline = rgbHex(0x4D6582);
        c.outlineVariant = rgbHex(0x1C2E45);

        c.inverseSurface = rgbHex(0xECF4FF);
        c.inverseOnSurface = rgbHex(0x08101C);
        c.inversePrimary = lightPrimary;

        c.error = rgbHex(0xFFB4AB);
        c.onError = rgbHex(0x690005);
        c.errorContainer = rgbHex(0x8C0009);
        c.onErrorContainer = rgbHex(0xFFDAD6);
        c.scrim = rgba32(0, 0, 0, 195);

        c.likeAccent = rgbHex(0xFF5C8D);
        c.repostAccent = rgbHex(0x34D399);
        c.bookmarkAccent = darkPrimary;
        c.verifiedAccent = rgbHex(0x38A8FF);
        c.linkAccent = rgbHex(0x74C4FF);
        c.onlineGreen = rgbHex(0x4ADE80);
    }

    return c;
}

} // namespace moonsky
