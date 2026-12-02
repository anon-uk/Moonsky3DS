#include "atproto/models.hpp"
#include "atproto/moderation.hpp"
#include "atproto/richtext.hpp"
#include "core/json.hpp"
#include "core/time_util.hpp"
#include "ui/emoji.hpp"
#include "ui/m3e_motion.hpp"
#include "ui/m3e_theme.hpp"
#include "ui/video_player.hpp"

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

    auto noAdultWarning = ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer", 0, false);
    ASSERT_TRUE(!noAdultWarning.filterOut && !noAdultWarning.warnPost && !noAdultWarning.blurMedia);

    labeled.labels.push_back(Label{"did:plc:mod", "graphic-media", false});
    auto otherWarning = ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer", 0, false);
    ASSERT_TRUE(otherWarning.warnPost && otherWarning.blurMedia);
    ASSERT_EQ(otherWarning.reasonLabel, std::string("Graphic Media"));
    labeled.labels.pop_back();

    prefs.labelPrefs.push_back(ContentLabelPref{"did:plc:mod", "porn", "hide"});
    ASSERT_TRUE(ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer", 0, false).filterOut);
    prefs.labelPrefs.clear();

    labeled.labels.front().val = "nsfw";
    ASSERT_TRUE(ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer").warnPost);
    prefs.adultContentEnabled = false;
    ASSERT_TRUE(ModerationEngine::evaluatePost(labeled, prefs, "did:plc:viewer", 0, false).filterOut);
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

void testEmojiAndImageUrls() {
    // Pure ASCII fast path
    ASSERT_EQ(sanitizeFor3dsFont("Hello 3DS!"), std::string("Hello 3DS!"));

    // Smart quotes, dashes, arrows, emojis, ZWJ/VS removal
    std::string raw = "\xE2\x80\x9CHello\xE2\x80\x9D \xE2\x80\x94 \xE2\x86\x92 \xE2\x9D\xA4\xEF\xB8\x8F \xF0\x9F\x94\xA5 \xF0\x9F\x98\x82";
    std::string clean = sanitizeFor3dsFont(raw);
    ASSERT_TRUE(clean.find("\"Hello\"") != std::string::npos);
    ASSERT_TRUE(clean.find("->") != std::string::npos);
    ASSERT_TRUE(clean.find("\xE2\x99\xA5") != std::string::npos); // native 3DS ♥
    ASSERT_TRUE(clean.find("[fire]") != std::string::npos);
    ASSERT_TRUE(clean.find("xD") != std::string::npos);
    ASSERT_TRUE(clean.find("\xEF\xB8\x8F") == std::string::npos); // variation selector stripped

    auto emoji = sanitizeFor3dsFont("A❤️‍🔥👍🏿🇺🇸∞", true);
    ASSERT_EQ(emoji.size(), size_t{13});
    ASSERT_TRUE(emojiAtlasIndexAt(emoji, 0) == -1);
    ASSERT_TRUE(emojiAtlasIndexAt(emoji, 1) >= 0);
    ASSERT_TRUE(emojiAtlasIndexAt(emoji, 4) >= 0);
    ASSERT_TRUE(emojiAtlasIndexAt(emoji, 7) >= 0);
    ASSERT_TRUE(emojiAtlasIsMonochrome(emojiAtlasIndexAt(emoji, 10)));
    ASSERT_EQ(sanitizeFor3dsFont("𝟙𝟚𝟛"), std::string("123"));
    ASSERT_EQ(sanitizeFor3dsFont("\xC2" "a"), std::string("?a"));

    // Bluesky CDN WebP -> @jpeg normalization
    std::string noSuffix = "https://cdn.bsky.app/img/avatar/plain/did:plc:abc/bafkrei123";
    ASSERT_EQ(normalizeImageUrlFor3ds(noSuffix),
              std::string("https://cdn.bsky.app/img/avatar/plain/did:plc:abc/bafkrei123@jpeg"));

    std::string webpUrl = "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:abc/bafkrei123@webp";
    ASSERT_EQ(normalizeImageUrlFor3ds(webpUrl),
              std::string("https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:abc/bafkrei123@jpeg"));

    std::string jpegUrl = "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:abc/bafkrei123@jpeg";
    ASSERT_EQ(normalizeImageUrlFor3ds(jpegUrl), jpegUrl);

    std::string tenorWebp = "https://media.tenor.com/xyz123/funny.webp";
    ASSERT_EQ(normalizeImageUrlFor3ds(tenorWebp), std::string("https://media.tenor.com/xyz123/funny.gif"));
}

void testHlsVideoDemuxer() {
    std::string master =
        "#EXTM3U\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=2500000,RESOLUTION=1280x720\n"
        "720p/video.m3u8\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=860000,RESOLUTION=640x360\n"
        "360p/video.m3u8\n";
    std::string varUrl = VideoPlayer::selectHlsVariant(master, "https://video.bsky.app/watch/did/cid/playlist.m3u8");
    ASSERT_EQ(varUrl, std::string("https://video.bsky.app/watch/did/cid/360p/video.m3u8"));

    std::string variant =
        "#EXTM3U\n"
        "#EXTINF:6.0,\n"
        "video0.ts\n"
        "#EXTINF:5.5,\n"
        "video1.ts\n"
        "#EXT-X-ENDLIST\n";
    auto segs = VideoPlayer::parseHlsSegments(variant, varUrl);
    ASSERT_EQ(segs.size(), static_cast<size_t>(2));
    ASSERT_EQ(segs[0], std::string("https://video.bsky.app/watch/did/cid/360p/video0.ts"));
    ASSERT_EQ(segs[1], std::string("https://video.bsky.app/watch/did/cid/360p/video1.ts"));

    // Synthesize minimal 3-packet MPEG-TS (PAT -> PMT PID 0x100 -> H.264 PID 0x101 PES -> NAL)
    std::vector<uint8_t> ts(188 * 3, 0xFF);
    // Packet 0: PAT (PID 0x0000, PUSI=1, AFC=1)
    ts[0] = 0x47; ts[1] = 0x40; ts[2] = 0x00; ts[3] = 0x10;
    ts[4] = 0x00; // pointer field
    ts[5] = 0x00; // table_id PAT
    ts[6] = 0xB0; ts[7] = 0x0D; // section_length = 13 (5 header + 4 prog + 4 crc)
    ts[13] = 0x00; ts[14] = 0x01; // program_number = 1
    ts[15] = 0xE1; ts[16] = 0x00; // PMT PID = 0x0100

    // Packet 1: PMT (PID 0x0100, PUSI=1, AFC=1)
    uint8_t* p1 = ts.data() + 188;
    p1[0] = 0x47; p1[1] = 0x41; p1[2] = 0x00; p1[3] = 0x10;
    p1[4] = 0x00; // pointer
    p1[5] = 0x02; // table_id PMT
    p1[6] = 0xB0; p1[7] = 0x12; // section_length = 18 (9 header + 5 stream + 4 crc)
    p1[15] = 0xF0; p1[16] = 0x00; // program_info_length = 0
    p1[17] = 0x1B; // H.264 stream_type
    p1[18] = 0xE1; p1[19] = 0x01; // elem PID = 0x0101
    p1[20] = 0xF0; p1[21] = 0x00; // es_info_length = 0

    // Packet 2: Video PES (PID 0x0101, PUSI=1, AFC=1) containing H.264 SPS NAL
    uint8_t* p2 = ts.data() + 376;
    p2[0] = 0x47; p2[1] = 0x41; p2[2] = 0x01; p2[3] = 0x10;
    p2[4] = 0x00; p2[5] = 0x00; p2[6] = 0x01; p2[7] = 0xE0; // PES start code + stream id
    p2[12] = 0x00; // PES header data length = 0
    p2[13] = 0x00; p2[14] = 0x00; p2[15] = 0x00; p2[16] = 0x01; p2[17] = 0x67; // SPS NAL!

    std::vector<uint8_t> h264;
    VideoPlayer::demuxMpegTsH264(ts, h264);
    ASSERT_TRUE(h264.size() >= 5);
    ASSERT_EQ(h264[0], static_cast<uint8_t>(0x00));
    ASSERT_EQ(h264[1], static_cast<uint8_t>(0x00));
    ASSERT_EQ(h264[2], static_cast<uint8_t>(0x00));
    ASSERT_EQ(h264[3], static_cast<uint8_t>(0x01));
    ASSERT_EQ(h264[4], static_cast<uint8_t>(0x67));
}

} // namespace

int main() {
    testJson();
    testRichTextAndFacets();
    testModerationEngine();
    testM3EMotionAndTheme();
    testTimeAndCounts();
    testSemverUpdater();
    testEmojiAndImageUrls();
    testHlsVideoDemuxer();

    std::printf("Moonsky3DS Unit Tests: %d run, %d failed\n", gTestsRun, gTestsFailed);
    return gTestsFailed == 0 ? 0 : 1;
}
