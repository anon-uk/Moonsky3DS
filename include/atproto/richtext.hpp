#pragma once

#include "atproto/models.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace moonsky {

// Bluesky official post limits
constexpr size_t kMaxPostGraphemes = 300;
constexpr size_t kMaxPostBytes = 3000;

struct RichTextSpan {
    std::string text;
    bool isFacet = false;
    Facet::Type facetType = Facet::Type::Link;
    std::string facetValue;
};

class RichText {
public:
    // Count user-perceived characters (UTF-8 grapheme approximation handling combining marks & ZWJ emoji)
    static size_t countGraphemes(const std::string& utf8);

    // Detect @mentions, #hashtags, and https:// URLs with exact UTF-8 byte offsets
    // Note: Mentions initially store the handle in Facet::value until resolved to a DID.
    static std::vector<Facet> detectFacets(const std::string& utf8);

    // Split text into ordered rendering spans using the post's facets
    static std::vector<RichTextSpan> buildSpans(const std::string& utf8,
                                                const std::vector<Facet>& facets);

    // Truncate UTF-8 safely to maxBytes without splitting multi-byte codepoints
    static std::string truncateUtf8(const std::string& utf8, size_t maxBytes);
};

} // namespace moonsky
