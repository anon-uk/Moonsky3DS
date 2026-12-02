#include "ui/emoji.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace moonsky {

namespace {

constexpr uint32_t kEmojiAtlasBase = 0xE000;
constexpr uint32_t kEmojiAtlasCapacity = 1024;

struct EmojiAtlasEntry {
    uint32_t first;
    const char* suffix;
    uint16_t index;
};

#include "ui/emoji_atlas.inc"

uint32_t decodeUtf8(const std::string& s, size_t& i) {
    unsigned char c0 = static_cast<unsigned char>(s[i]);
    if (c0 < 0x80) { ++i; return c0; }
    unsigned int length = c0 >= 0xF0 ? 4 : c0 >= 0xE0 ? 3 : 2;
    if (c0 >= 0xC2 && c0 <= 0xF4 && length <= s.size() - i) {
        uint32_t cp = c0 & (0x7F >> length);
        for (unsigned int n = 1; n < length; ++n) {
            unsigned char ch = static_cast<unsigned char>(s[i + n]);
            if ((ch & 0xC0) != 0x80) {
                ++i;
                return 0xFFFD;
            }
            cp = (cp << 6) | (ch & 0x3F);
        }
        if ((length == 2 || cp >= 0x800) && (length != 4 || cp >= 0x10000) &&
            !(cp >= 0xD800 && cp <= 0xDFFF) && cp <= 0x10FFFF) {
            i += length;
            return cp;
        }
    }
    ++i;
    return 0xFFFD;
}

void encodeUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

const char* mapEmojiOrSymbol(uint32_t cp) {
    // Punctuation & typographic symbols often missing/tofu on 3DS system font
    switch (cp) {
        case 0x00A0: return " ";
        case 0x200B: case 0x200C: case 0x200D: case 0x200E: case 0x200F: case 0x2060:
        case 0xFE0E: case 0xFE0F: case 0xFEFF: return ""; // invisible joiners/VS
        case 0x2010: case 0x2011: case 0x2012: case 0x2013:
        case 0x2014: case 0x2015: case 0x2212: return "-";
        case 0x2018: case 0x2019: case 0x201A: case 0x2032: return "'";
        case 0x201C: case 0x201D: case 0x201E: case 0x2033: return "\"";
        case 0x2022: case 0x2023: case 0x2043: case 0x25E6: return "\xC2\xB7"; // middle dot (in 3DS font!)
        case 0x2026: return "...";
        case 0x2190: return "<-";
        case 0x2192: return "->";
        case 0x2191: return "^";
        case 0x2193: return "v";
        case 0x2194: return "<->";
        case 0x21D2: return "=>";
        case 0x2713: case 0x2714: return "[ok]";
        case 0x2715: case 0x2716: case 0x2717: case 0x2718: return "x";
        case 0x2705: return "[ok]";
        case 0x274C: case 0x274E: return "[x]";
        case 0x26A0: return "[!]";
        case 0x2757: case 0x2755: return "!";
        case 0x2753: case 0x2754: return "?";
        case 0x2728: return "\xE2\x98\x85"; // ★ (supported in 3DS system font!)
        case 0x2B50: return "\xE2\x98\x85"; // ★
        case 0x2764: case 0x2763: case 0x2665: case 0x1F499: case 0x1F49A:
        case 0x1F49B: case 0x1F49C: case 0x1F90D: case 0x1F90E: case 0x1F5A4:
        case 0x1F9E1: case 0x1FA75: case 0x1FA77: case 0x1F496: case 0x1F497:
        case 0x1F495: case 0x1F49E: return "\xE2\x99\xA5"; // ♥ (native 3DS font!)
        case 0x1F494: return "</3";
        case 0x2600: case 0x1F31E: return "\xE2\x98\x80"; // ☀ (native 3DS font)
        case 0x2601: return "\xE2\x98\x81"; // ☁
        case 0x2614: return "\xE2\x98\x82"; // ☂
        case 0x2603: case 0x26C4: return "\xE2\x98\x83"; // ☃
        case 0x1F3B5: case 0x1F3B6: return "\xE2\x99\xAA"; // ♪ (native 3DS font!)

        // Popular Bluesky emojis -> crisp legible shortcodes/emoticons
        case 0x1F600: case 0x1F603: case 0x1F604: case 0x1F601: return ":D";
        case 0x1F602: case 0x1F923: return "xD";
        case 0x1F605: case 0x1F606: return "XD";
        case 0x1F609: return ";)";
        case 0x1F60A: case 0x1F642: case 0x263A: return ":)";
        case 0x1F60D: case 0x1F970: case 0x1F618: return "<3";
        case 0x1F60E: return "B)";
        case 0x1F60F: return ";]";
        case 0x1F610: case 0x1F611: case 0x1F636: return ":|";
        case 0x1F614: case 0x1F61E: case 0x1F641: case 0x2639: return ":(";
        case 0x1F622: case 0x1F625: case 0x1F62D: return ":'(";
        case 0x1F620: case 0x1F621: case 0x1F92C: return ">:(";
        case 0x1F62E: case 0x1F62F: case 0x1F632: case 0x1F631: return ":O";
        case 0x1F61B: case 0x1F61C: case 0x1F61D: return ":P";
        case 0x1F914: return "hmm";
        case 0x1F97A: case 0x1F979: return ":(";
        case 0x1F92F: return "[mindblown]";
        case 0x1F644: return "[eyeroll]";
        case 0x1F634: return "zZz";
        case 0x1F921: return "[clown]";
        case 0x1F480: case 0x2620: return "[skull]";
        case 0x1F4A9: return "[poop]";
        case 0x1F47B: return "[ghost]";
        case 0x1F525: return "[fire]";
        case 0x1F4AF: return "100";
        case 0x1F440: return "[eyes]";
        case 0x1F44D: return "+1";
        case 0x1F44E: return "-1";
        case 0x1F44F: return "[clap]";
        case 0x1F44B: return "[wave]";
        case 0x1F64C: return "\\o/";
        case 0x1F64F: return "[please]";
        case 0x1F91D: return "[handshake]";
        case 0x1F4AA: return "[strong]";
        case 0x1F389: case 0x1F38A: return "[party]";
        case 0x1F680: return "[rocket]";
        case 0x1F319: case 0x1F31B: case 0x1F31C: case 0x1F315: return "[moon]";
        case 0x1F31F: case 0x1F320: return "\xE2\x98\x85"; // ★
        case 0x1F308: return "[rainbow]";
        case 0x1F98B: return "[bsky]";
        case 0x1F431: case 0x1F408: return "[cat]";
        case 0x1F436: case 0x1F415: return "[dog]";
        case 0x1F4CC: case 0x1F4CD: return "[pin]";
        case 0x1F517: return "[link]";
        case 0x1F4F7: case 0x1F4F8: return "[photo]";
        case 0x1F3AC: case 0x1F4F9: return "[video]";
        case 0x1F3AE: case 0x1F579: return "[game]";
        case 0x1F451: return "[crown]";
        case 0x1F3C6: return "[trophy]";
        case 0x1F4E2: case 0x1F4E3: return "[news]";
        case 0x1F4AC: case 0x1F5E8: return "[chat]";
        case 0x1F514: return "[bell]";
        case 0x1F512: return "[lock]";
        case 0x1F6E1: return "[shield]";
        case 0x1F30D: case 0x1F30E: case 0x1F30F: return "[earth]";
        case 0x26A1: return "[zap]";
        case 0x2744: return "[snow]";
        case 0x1F338: case 0x1F339: case 0x1F33A: case 0x1F33B: return "[flower]";
        case 0x2615: return "[coffee]";
        case 0x1F355: return "[pizza]";
        case 0x1F382: return "[cake]";
        default: break;
    }

    // Fitzpatrick skin-tone modifiers
    if (cp >= 0x1F3FB && cp <= 0x1F3FF) return "";

    // Any remaining astral-plane emoji (U+1F000..U+1FAFF) not in 3DS system font -> clean star instead of tofu!
    if (cp >= 0x1F000 && cp <= 0x1FAFF) return "\xE2\x98\x85"; // ★
    // Miscellaneous symbols/dingbats outside 3DS font
    if (cp >= 0x2600 && cp <= 0x27BF) {
        // Keep a small set known to exist in 3DS system font
        if (cp == 0x2605 || cp == 0x2606 || cp == 0x2660 || cp == 0x2663 ||
            cp == 0x2665 || cp == 0x2666 || cp == 0x266A || cp == 0x266B ||
            cp == 0x2600 || cp == 0x2601 || cp == 0x2602 || cp == 0x2603 ||
            cp == 0x2640 || cp == 0x2642) {
            return nullptr;
        }
        return "\xC2\xB7";
    }
    return nullptr;
}

} // namespace

int emojiAtlasIndexAt(const std::string& text, size_t offset) {
    if (offset >= text.size() || text.size() - offset < 3 ||
        static_cast<unsigned char>(text[offset]) != 0xEE) return -1;
    uint32_t cp = decodeUtf8(text, offset);
    if (cp >= kEmojiAtlasBase && cp < kEmojiAtlasBase + kEmojiAtlasCapacity) {
        return static_cast<int>(cp - kEmojiAtlasBase);
    }
    return -1;
}

bool emojiAtlasIsMonochrome(int index) {
    return index >= static_cast<int>(kFirstMonochromeEmoji);
}

std::string sanitizeFor3dsFont(const std::string& utf8, bool useEmojiAtlas) {
    if (utf8.empty()) return utf8;

    // Fast path: pure ASCII needs zero allocation or decoding!
    bool hasHighBit = false;
    for (unsigned char c : utf8) {
        if (c >= 0x80) {
            hasHighBit = true;
            break;
        }
    }
    if (!hasHighBit) return utf8;

    std::string out;
    out.reserve(utf8.size());
    size_t i = 0;
    while (i < utf8.size()) {
        uint32_t cp = decodeUtf8(utf8, i);
        if (useEmojiAtlas && cp >= 0x80) {
            auto glyph = std::lower_bound(std::begin(kEmojiGlyphs), std::end(kEmojiGlyphs), cp,
                [](const EmojiAtlasEntry& entry, uint32_t codePoint) { return entry.first < codePoint; });
            bool matched = false;
            for (; glyph != std::end(kEmojiGlyphs) && glyph->first == cp; ++glyph) {
                std::string_view suffix(glyph->suffix);
                if (std::string_view(utf8).substr(i, suffix.size()) != suffix) continue;
                encodeUtf8(out, kEmojiAtlasBase + glyph->index);
                i += suffix.size();
                matched = true;
                break;
            }
            if (matched) continue;
        }
        // Regional indicator flag letters -> ASCII A..Z (thread-safe!)
        if (cp >= 0x1F1E6 && cp <= 0x1F1FF) {
            out.push_back(static_cast<char>('A' + (cp - 0x1F1E6)));
            continue;
        }
        // Mathematical alphanumeric bold/italic Unicode letters -> ASCII (thread-safe!)
        if (cp >= 0x1D400 && cp <= 0x1D6A3) {
            uint32_t mod = (cp - 0x1D400) % 52;
            out.push_back(static_cast<char>(mod < 26 ? 'A' + mod : 'a' + (mod - 26)));
            continue;
        }
        if (cp >= 0x1D7CE && cp <= 0x1D7FF) {
            out.push_back(static_cast<char>('0' + (cp - 0x1D7CE) % 10));
            continue;
        }
        const char* mapped = mapEmojiOrSymbol(cp);
        if (mapped != nullptr) {
            out += mapped;
        } else if (cp <= 0xFFFF && cp != 0xFFFD &&
                   !(cp >= kEmojiAtlasBase && cp < kEmojiAtlasBase + kEmojiAtlasCapacity)) {
            encodeUtf8(out, cp);
        } else {
            out.push_back('?');
        }
    }
    return out;
}

std::string normalizeImageUrlFor3ds(const std::string& rawUrl) {
    if (rawUrl.empty()) return rawUrl;
    std::string url = rawUrl;

    // Bluesky CDN (cdn.bsky.app/img/...) returns WebP by default when no @format suffix is present,
    // or when @webp is requested. Requesting @jpeg returns standard image/jpeg (HTTP 200)!
    if (url.find("cdn.bsky.app/img/") != std::string::npos) {
        size_t qPos = url.find('?');
        std::string base = (qPos == std::string::npos) ? url : url.substr(0, qPos);
        std::string query = (qPos == std::string::npos) ? "" : url.substr(qPos);

        size_t atPos = base.rfind('@');
        size_t slashPos = base.rfind('/');
        if (atPos != std::string::npos && (slashPos == std::string::npos || atPos > slashPos)) {
            std::string fmt = base.substr(atPos);
            if (fmt == "@webp" || fmt == "@avif") {
                base.replace(atPos, fmt.size(), "@jpeg");
            }
        } else {
            // No @format suffix at all (Bluesky 2025/2026 default) -> append @jpeg!
            base += "@jpeg";
        }
        return base + query;
    }

    // Tenor GIF links: if a Tenor link ends in .webp or .mp4, try its .gif equivalent for giflib!
    if (url.find("media.tenor.com/") != std::string::npos) {
        size_t qPos = url.find('?');
        std::string base = (qPos == std::string::npos) ? url : url.substr(0, qPos);
        if (base.size() > 5 && base.compare(base.size() - 5, 5, ".webp") == 0) {
            base.replace(base.size() - 5, 5, ".gif");
            return base;
        }
    }

    return url;
}

} // namespace moonsky
