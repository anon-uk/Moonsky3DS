#pragma once

#include <cstdint>
#include <string>

namespace moonsky {

// Sanitizes UTF-8 strings for crisp rendering with the Nintendo 3DS system font:
// - Normalizes smart quotes, em/en dashes, bullets, arrows, math/currency symbols
//   not present in Nintendo's system font into crisp equivalents.
// - Strips zero-width joiners (U+200D), variation selectors (U+FE0E/U+FE0F),
//   and Fitzpatrick skin-tone modifiers so zero tofu boxes appear.
// - Converts modern Unicode emojis (U+1F000+, U+2600..U+27BF) into either native
//   3DS system-font symbols (♥ ★ ☀ ☁ ♪ etc.) or clean readable shortcodes.
std::string sanitizeFor3dsFont(const std::string& utf8, bool useEmojiAtlas = false);
int emojiAtlasIndexAt(const std::string& text, size_t offset);
bool emojiAtlasIsMonochrome(int index);

// Normalize Bluesky CDN image URLs so cdn.bsky.app serves JPEG instead of WebP
std::string normalizeImageUrlFor3ds(const std::string& rawUrl);

} // namespace moonsky
