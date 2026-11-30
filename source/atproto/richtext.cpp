#include "atproto/richtext.hpp"

#include <algorithm>
#include <cctype>

namespace moonsky {

namespace {

uint32_t nextCodepoint(const std::string& s, size_t& i) {
    unsigned char c0 = static_cast<unsigned char>(s[i]);
    if (c0 < 0x80) {
        ++i;
        return c0;
    }
    if ((c0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint32_t cp = ((c0 & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return cp;
    }
    if ((c0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint32_t cp = ((c0 & 0x0F) << 12) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return cp;
    }
    if ((c0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint32_t cp = ((c0 & 0x07) << 18) |
                      ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                      ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return cp;
    }
    ++i;
    return 0xFFFD;
}

bool isCombiningMark(uint32_t cp) {
    return (cp >= 0x0300 && cp <= 0x036F) ||
           (cp >= 0x1AB0 && cp <= 0x1AFF) ||
           (cp >= 0x1DC0 && cp <= 0x1DFF) ||
           (cp >= 0x20D0 && cp <= 0x20FF) ||
           (cp >= 0xFE00 && cp <= 0xFE0F) || // Variation selectors
           (cp >= 0x1F3FB && cp <= 0x1F3FF); // Skin tone modifiers
}

bool isWsOrStart(const std::string& s, size_t idx) {
    if (idx == 0) return true;
    unsigned char c = static_cast<unsigned char>(s[idx - 1]);
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '(' || c == '[' || c == '"';
}

bool isHandleChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.';
}

bool isUrlChar(unsigned char c) {
    return c > 0x20 && c < 0x7F && c != '<' && c != '>' && c != '"' && c != '\'' && c != '`';
}

bool isTrailingPunct(char c) {
    return c == '.' || c == ',' || c == '!' || c == '?' || c == ';' || c == ':' ||
           c == ')' || c == ']' || c == '}' || c == '"' || c == '\'';
}

} // namespace

size_t RichText::countGraphemes(const std::string& utf8) {
    size_t count = 0;
    size_t i = 0;
    bool afterZwj = false;
    while (i < utf8.size()) {
        uint32_t cp = nextCodepoint(utf8, i);
        if (cp == 0x200D) { // Zero-width joiner merges next emoji into same grapheme
            afterZwj = true;
            continue;
        }
        if (cp == '\r' && i < utf8.size() && utf8[i] == '\n') {
            continue; // CRLF = 1 grapheme
        }
        if (isCombiningMark(cp)) {
            continue;
        }
        if (afterZwj) {
            afterZwj = false;
            continue;
        }
        ++count;
    }
    return count;
}

std::vector<Facet> RichText::detectFacets(const std::string& utf8) {
    std::vector<Facet> facets;
    size_t n = utf8.size();
    size_t i = 0;

    while (i < n) {
        // 1) URLs: http:// or https://
        if ((utf8.compare(i, 8, "https://") == 0 || utf8.compare(i, 7, "http://") == 0) &&
            isWsOrStart(utf8, i)) {
            size_t start = i;
            size_t end = i;
            while (end < n && isUrlChar(static_cast<unsigned char>(utf8[end]))) ++end;
            while (end > start && isTrailingPunct(utf8[end - 1])) {
                // Keep balanced ')' inside Wikipedia-like URLs
                if (utf8[end - 1] == ')') {
                    std::string sub = utf8.substr(start, end - start);
                    if (std::count(sub.begin(), sub.end(), '(') >= std::count(sub.begin(), sub.end(), ')')) {
                        break;
                    }
                }
                --end;
            }
            if (end > start + 10) {
                Facet f;
                f.byteStart = start;
                f.byteEnd = end;
                f.type = Facet::Type::Link;
                f.value = utf8.substr(start, end - start);
                facets.push_back(std::move(f));
                i = end;
                continue;
            }
        }

        // 2) Mentions: @handle.domain
        if (utf8[i] == '@' && isWsOrStart(utf8, i)) {
            size_t start = i;
            size_t end = i + 1;
            while (end < n && isHandleChar(utf8[end])) ++end;
            while (end > start + 1 && (utf8[end - 1] == '.' || utf8[end - 1] == '-')) --end;
            std::string handle = utf8.substr(start + 1, end - (start + 1));
            // Valid ATProto handle must contain a dot and at least 3 chars
            if (handle.size() >= 3 && handle.find('.') != std::string::npos &&
                handle.front() != '.' && handle.back() != '.') {
                Facet f;
                f.byteStart = start;
                f.byteEnd = end;
                f.type = Facet::Type::Mention;
                f.value = handle;
                facets.push_back(std::move(f));
                i = end;
                continue;
            }
        }

        // 3) Hashtags: #tag (per Bluesky spec: at least one non-digit/non-punct char, <= 64 chars)
        if (utf8[i] == '#' && isWsOrStart(utf8, i)) {
            size_t start = i;
            size_t end = i + 1;
            while (end < n) {
                unsigned char c = static_cast<unsigned char>(utf8[end]);
                if (c <= 0x20 || c == '#') break;
                ++end;
            }
            while (end > start + 1 && isTrailingPunct(utf8[end - 1])) --end;
            std::string tag = utf8.substr(start + 1, end - (start + 1));
            bool hasNonDigit = false;
            for (unsigned char c : tag) {
                if (c >= 0x80 || std::isalpha(c) || c == '_') {
                    hasNonDigit = true;
                    break;
                }
            }
            if (!tag.empty() && tag.size() <= 64 && hasNonDigit) {
                Facet f;
                f.byteStart = start;
                f.byteEnd = end;
                f.type = Facet::Type::Tag;
                f.value = tag;
                facets.push_back(std::move(f));
                i = end;
                continue;
            }
        }

        ++i;
    }
    return facets;
}

std::vector<RichTextSpan> RichText::buildSpans(const std::string& utf8,
                                               const std::vector<Facet>& facets) {
    std::vector<RichTextSpan> spans;
    if (utf8.empty()) return spans;

    std::vector<Facet> sorted = facets;
    std::sort(sorted.begin(), sorted.end(), [](const Facet& a, const Facet& b) {
        return a.byteStart < b.byteStart;
    });

    size_t cursor = 0;
    for (const auto& f : sorted) {
        if (f.byteStart >= utf8.size() || f.byteEnd > utf8.size() || f.byteStart >= f.byteEnd) {
            continue;
        }
        if (f.byteStart < cursor) continue; // skip overlapping facet
        if (f.byteStart > cursor) {
            RichTextSpan plain;
            plain.text = utf8.substr(cursor, f.byteStart - cursor);
            plain.isFacet = false;
            spans.push_back(std::move(plain));
        }
        RichTextSpan fs;
        fs.text = utf8.substr(f.byteStart, f.byteEnd - f.byteStart);
        fs.isFacet = true;
        fs.facetType = f.type;
        fs.facetValue = f.value;
        spans.push_back(std::move(fs));
        cursor = f.byteEnd;
    }

    if (cursor < utf8.size()) {
        RichTextSpan tail;
        tail.text = utf8.substr(cursor);
        tail.isFacet = false;
        spans.push_back(std::move(tail));
    }
    return spans;
}

std::string RichText::truncateUtf8(const std::string& utf8, size_t maxBytes) {
    if (utf8.size() <= maxBytes) return utf8;
    size_t len = maxBytes;
    while (len > 0 && (static_cast<unsigned char>(utf8[len]) & 0xC0) == 0x80) {
        --len;
    }
    return utf8.substr(0, len);
}

} // namespace moonsky
