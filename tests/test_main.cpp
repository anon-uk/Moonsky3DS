#include "atproto/models.hpp"
#include "atproto/moderation.hpp"
#include "atproto/richtext.hpp"
#include "core/json.hpp"
#include "core/time_util.hpp"
#include "ui/m3e_motion.hpp"
#include "ui/m3e_theme.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace moonsky;

namespace {

int gTestsRun = 0;
int gTestsFailed = 0;

#define ASSERT_TRUE(cond) do { \
    ++gTestsRun; \
    if (!(cond)) { \
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        ++gTestsFailed; \
    } \
} while (0)

#define ASSERT_EQ(a, b) do { \
    ++gTestsRun; \
    if (!((a) == (b))) { \
        std::fprintf(stderr, "[FAIL] %s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b); \
        ++gTestsFailed; \
    } \
} while (0)

void testJson() {
    std::string raw = R"({
        "did": "did:plc:abc123",
        "handle": "alice.bsky.social",
        "count": 42,
        "ratio": -3.25,
        "active": true,
        "empty": null,
        "emoji": "\uD83E\uDD8B",
        "nested": {"items": [1, 2, "three"]}
    })";
    JsonValue v;
    std::string err;
    ASSERT_TRUE(JsonValue::parse(raw, v, &err));
    ASSERT_TRUE(v.isObject());
    ASSERT_EQ(v.str("did"), std::string("did:plc:abc123"));
    ASSERT_EQ(v.integer("count"), 42);
    ASSERT_TRUE(std::fabs(v["ratio"].asDouble() - (-3.25)) < 1e-6);
    ASSERT_TRUE(v.boolean("active"));
    ASSERT_TRUE(v["empty"].isNull());
    // UTF-16 surrogate pair \uD83E\uDD8B -> U+1F98B butterfly emoji (4 UTF-8 bytes: F0 9F A6 8B)
    ASSERT_EQ(v.str("emoji"), std::string("\xF0\x9F\xA6\x8B"));
    ASSERT_EQ(v["nested"]["items"].size(), static_cast<size_t>(3));
    ASSERT_EQ(v["nested"]["items"].at(2).asString(), std::string("three"));

    // Round-trip serialize & re-parse
    std::string dumped = v.dump(false);
    JsonValue v2;
    ASSERT_TRUE(JsonValue::parse(dumped, v2));
    ASSERT_EQ(v2.str("did"), std::string("did:plc:abc123"));
    ASSERT_EQ(v2.str("emoji"), std::string("\xF0\x9F\xA6\x8B"));

    // Reject malformed JSON
    JsonValue bad;
    ASSERT_TRUE(!JsonValue::parse("{bad json", bad));
}

void testRichTextAndFacets() {
    std::string text = "Hello @alice.bsky.social! Check https://bsky.app/profile/test.bsky.social. #Moonsky3DS #2026";
    auto facets = RichText::detectFacets(text);
    // #2026 must NOT be detected as a hashtag per Bluesky spec!
    ASSERT_EQ(facets.size(), static_cast<size_t>(3));
    ASSERT_EQ(facets[0].type, Facet::Type::Mention);
    ASSERT_EQ(facets[0].value, std::string("alice.bsky.social"));
    ASSERT_EQ(text.substr(facets[0].byteStart, facets[0].byteEnd - facets[0].byteStart),
              std::string("@alice.bsky.social"));

    ASSERT_EQ(facets[1].type, Facet::Type::Link);
    ASSERT_EQ(facets[1].value, std::string("https://bsky.app/profile/test.bsky.social"));

    ASSERT_EQ(facets[2].type, Facet::Type::Tag);
    ASSERT_EQ(facets[2].value, std::string("Moonsky3DS"));

    // Grapheme counting (ASCII + 4-byte emoji + combining mark)
    ASSERT_EQ(RichText::countGraphemes("abc"), static_cast<size_t>(3));
    ASSERT_EQ(RichText::countGraphemes("a\xCC\x81"), static_cast<size_t>(1)); // 'a' + combining acute
    ASSERT_EQ(RichText::countGraphemes("\xF0\x9F\xA6\x8B"), static_cast<size_t>(1)); // butterfly emoji

    // Span builder
    auto spans = RichText::buildSpans(text, facets);
    ASSERT_TRUE(spans.size() >= 6);
    std::string reconstructed;
    for (const auto& sp : spans) reconstructed += sp.text;
    ASSERT_EQ(reconstructed, text);
}

void testModerationEngine() {
    UserPreferences prefs;
    prefs.adultContentEnabled = false;
    MutedWord mw;
    mw.value = "spoiler";
    mw.targetContent = true;
    mw.targetTag = true;
    prefs.mutedWords.push_back(mw);

    PostView post;
    post.uri = "at://did:plc:other/app.bsky.feed.post/1";
    post.author.did = "did:plc:other";
    post.text = "Big movie SPOILER ahead!";

    auto dec = ModerationEngine::evaluatePost(post, prefs, "did:plc:viewer");
    ASSERT_TRUE(dec.filterOut);

    // Own posts are never filtered by own muted words
    auto ownDec = ModerationEngine::evaluatePost(post, prefs, "did:plc:other");
    ASSERT_TRUE(!ownDec.filterOut);

    // Content label warn vs hide
    PostView labeled;
    labeled.uri = "at://did:plc:other/app.bsky.feed.post/2";
    labeled.author.did = "did:plc:other";
    labeled.text = "Artwork";
    labeled.labels.push_back(Label{"did:plc:mod", "porn", false});
    auto adultHidden = ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer");
    ASSERT_TRUE(adultHidden.filterOut);

    prefs.adultContentEnabled = true;
    auto adultWarn = ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer");
    ASSERT_TRUE(!adultWarn.filterOut);
    ASSERT_TRUE(adultWarn.warnPost);
    ASSERT_TRUE(adultWarn.blurMedia);
}

void testM3EMotionAndTheme() {
    // Expressive spatial spring MUST overshoot target (damping < 1.0)
    M3EMotion::setScheme(MotionScheme::Expressive);
    SpringValue sp(0.0f, SpringToken::SpatialFast);
    sp.setTarget(100.0f);
    float peak = 0.0f;
    for (int i = 0; i < 120; ++i) {
        float v = sp.update(1.0f / 60.0f);
        if (v > peak) peak = v;
    }
    ASSERT_TRUE(peak > 102.0f); // Expressive bounce overshoot!
    ASSERT_TRUE(std::fabs(sp.value() - 100.0f) < 0.5f);

    // Effects spring MUST NOT overshoot (damping = 1.0)
    SpringValue eff(0.0f, SpringToken::EffectsDefault);
    eff.setTarget(100.0f);
    float effPeak = 0.0f;
    for (int i = 0; i < 120; ++i) {
        float v = eff.update(1.0f / 60.0f);
        if (v > effPeak) effPeak = v;
    }
    ASSERT_TRUE(effPeak <= 100.2f);
    ASSERT_TRUE(std::fabs(eff.value() - 100.0f) < 0.5f);

    // Reduced motion snaps immediately
    M3EMotion::setScheme(MotionScheme::Reduced);
    SpringValue red(0.0f, SpringToken::SpatialSlow);
    red.setTarget(50.0f);
    red.update(1.0f / 60.0f);
    ASSERT_TRUE(std::fabs(red.value() - 50.0f) < 0.01f);

    // KineticScroller pull-to-refresh & elastic clamp
    M3EMotion::setScheme(MotionScheme::Expressive);
    KineticScroller sc;
    sc.setBounds(1000.0f, 200.0f);
    sc.beginDrag(100.0f);
    sc.updateDrag(220.0f, 0.016f); // Drag down 120px -> overscroll negative
    ASSERT_TRUE(sc.pullDistance() > 38.0f);
    sc.endDrag();
    ASSERT_TRUE(sc.pullTriggered());
    sc.consumePullTrigger();
    for (int i = 0; i < 90; ++i) sc.update(1.0f / 60.0f);
    ASSERT_TRUE(std::fabs(sc.offset()) < 1.0f);

    // Material 3 Expressive Blue Color Schemes
    auto dark = M3ETheme::build(ThemeMode::BlueDark, BlueAccent::BlueskyAzure);
    auto light = M3ETheme::build(ThemeMode::BlueLight, BlueAccent::CobaltExpressive);
    auto oled = M3ETheme::build(ThemeMode::MidnightOled, BlueAccent::DeepOcean);
    ASSERT_TRUE(dark.isDark);
    ASSERT_TRUE(!light.isDark);
    ASSERT_EQ(oled.surface, rgbHex(0x000000));
    ASSERT_TRUE(dark.primary != light.primary);
}

void testTimeAndCounts() {
    int64_t t1 = parseIso8601("2026-11-30T12:00:00.000Z");
    int64_t t2 = parseIso8601("2026-11-30T12:05:00.000Z");
    ASSERT_EQ(t2 - t1, 300);
    ASSERT_EQ(formatRelativeTime("2026-11-30T12:00:00.000Z", t2), std::string("5m"));
    ASSERT_EQ(formatCompactCount(999), std::string("999"));
    ASSERT_EQ(formatCompactCount(1500), std::string("1.5K"));
    ASSERT_EQ(formatCompactCount(2400000), std::string("2.4M"));
}

void testSemverUpdater() {
    auto parseSemver = [](const std::string& s, int& maj, int& min, int& pat) {
        maj = min = pat = 0;
        size_t st = (!s.empty() && (s[0] == 'v' || s[0] == 'V')) ? 1 : 0;
        std::sscanf(s.c_str() + st, "%d.%d.%d", &maj, &min, &pat);
    };
    auto isNewer = [&](const std::string& cur, const std::string& rem) {
        int a1, a2, a3, b1, b2, b3;
        parseSemver(cur, a1, a2, a3);
        parseSemver(rem, b1, b2, b3);
        if (b1 != a1) return b1 > a1;
        if (b2 != a2) return b2 > a2;
        return b3 > a3;
    };
    ASSERT_TRUE(isNewer("1.1.0", "v1.2.0"));
    ASSERT_TRUE(isNewer("1.1.0", "v2.0.0"));
    ASSERT_TRUE(isNewer("1.1.0", "1.1.1"));
    ASSERT_TRUE(!isNewer("1.1.0", "v1.1.0"));
    ASSERT_TRUE(!isNewer("1.1.0", "v1.0.9"));
}

} // namespace

int main() {
    testJson();
    testRichTextAndFacets();
    testModerationEngine();
    testM3EMotionAndTheme();
    testTimeAndCounts();
    testSemverUpdater();

    std::printf("Moonsky3DS Unit Tests: %d run, %d failed\n", gTestsRun, gTestsFailed);
    return gTestsFailed == 0 ? 0 : 1;
}
