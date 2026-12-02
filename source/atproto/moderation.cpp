#include "atproto/moderation.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>

namespace moonsky {

namespace {

std::string toLowerAscii(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
    return out;
}

bool containsWordCaseInsensitive(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return false;
    std::string h = toLowerAscii(haystack);
    std::string n = toLowerAscii(needle);
    size_t pos = h.find(n);
    while (pos != std::string::npos) {
        bool leftOk = (pos == 0) || !std::isalnum(static_cast<unsigned char>(h[pos - 1]));
        size_t end = pos + n.size();
        bool rightOk = (end >= h.size()) || !std::isalnum(static_cast<unsigned char>(h[end]));
        if (leftOk && rightOk) return true;
        pos = h.find(n, pos + 1);
    }
    return false;
}

} // namespace

std::string ModerationEngine::labelDisplayName(const std::string& labelVal) {
    if (labelVal == "porn" || labelVal == "nsfw") return "Adult Content";
    if (labelVal == "sexual") return "Sexually Suggestive";
    if (labelVal == "nudity") return "Nudity";
    if (labelVal == "graphic-media" || labelVal == "gore") return "Graphic Media";
    if (labelVal == "spam") return "Spam";
    if (labelVal == "impersonation") return "Impersonation";
    if (labelVal == "spoiler") return "Spoiler";
    return labelVal;
}

bool ModerationEngine::matchesMutedWord(const PostView& post,
                                        const MutedWord& word,
                                        const std::string& viewerDid,
                                        int64_t nowEpoch) {
    if (word.value.empty()) return false;
    // Own posts are never hidden by own muted words
    if (!viewerDid.empty() && post.author.did == viewerDid) return false;
    if (word.excludeFollowing && post.author.isFollowing()) return false;

    if (!word.expiresAt.empty()) {
        int64_t exp = parseIso8601(word.expiresAt);
        int64_t now = nowEpoch > 0 ? nowEpoch : static_cast<int64_t>(std::time(nullptr));
        if (exp > 0 && now >= exp) return false;
    }

    if (word.targetContent) {
        if (containsWordCaseInsensitive(post.text, word.value)) return true;
        if (post.quote.present && containsWordCaseInsensitive(post.quote.text, word.value)) return true;
        for (const auto& img : post.images) {
            if (containsWordCaseInsensitive(img.alt, word.value)) return true;
        }
    }
    if (word.targetTag) {
        std::string targetLower = toLowerAscii(word.value);
        if (!targetLower.empty() && targetLower[0] == '#') targetLower.erase(0, 1);
        for (const auto& f : post.facets) {
            if (f.type == Facet::Type::Tag && toLowerAscii(f.value) == targetLower) {
                return true;
            }
        }
    }
    return false;
}

ModerationDecision ModerationEngine::evaluatePost(const PostView& post,
                                                  const UserPreferences& prefs,
                                                  const std::string& viewerDid,
                                                  int64_t nowEpoch,
                                                  bool showAdultWarnings) {
    ModerationDecision dec;

    // 1) Hidden posts list
    for (const auto& hiddenUri : prefs.hiddenPosts) {
        if (hiddenUri == post.uri) {
            dec.filterOut = true;
            dec.reasonLabel = "Hidden post";
            return dec;
        }
    }

    // 2) Blocked / muted author
    if (post.author.isBlocking() || post.author.viewerBlockedBy) {
        dec.filterOut = true;
        dec.reasonLabel = "Blocked account";
        return dec;
    }
    if (post.author.viewerMuted) {
        dec.filterOut = true;
        dec.reasonLabel = "Muted account";
        return dec;
    }

    // 3) Muted words & tags
    for (const auto& mw : prefs.mutedWords) {
        if (matchesMutedWord(post, mw, viewerDid, nowEpoch)) {
            dec.filterOut = true;
            dec.reasonLabel = "Muted word: " + mw.value;
            return dec;
        }
    }

    // 4) Content labels (system & labelers)
    for (const auto& lbl : post.labels) {
        if (lbl.neg) continue;
        if (lbl.val == "!hide") {
            dec.filterOut = true;
            dec.reasonLabel = "Hidden by moderation";
            return dec;
        }
        if (lbl.val == "!warn") {
            dec.warnPost = true;
            dec.blurMedia = true;
            dec.reasonLabel = "Content Warning";
            continue;
        }

        // Check user preference for this label
        std::string vis = "";
        for (const auto& lp : prefs.labelPrefs) {
            if (lp.label == lbl.val && (lp.labelerDid.empty() || lp.labelerDid == lbl.src)) {
                vis = lp.visibility;
                break;
            }
        }

        bool isAdultLabel = (lbl.val == "porn" || lbl.val == "sexual" || lbl.val == "nudity" || lbl.val == "nsfw");
        if (vis.empty()) {
            if (isAdultLabel && !prefs.adultContentEnabled) {
                vis = "hide";
            } else if (isAdultLabel || lbl.val == "graphic-media" || lbl.val == "gore") {
                vis = "warn";
            } else {
                vis = "ignore";
            }
        }

        if (vis == "hide") {
            dec.filterOut = true;
            dec.reasonLabel = labelDisplayName(lbl.val);
            return dec;
        } else if (vis == "warn") {
            if (isAdultLabel && prefs.adultContentEnabled && !showAdultWarnings) continue;
            dec.warnPost = true;
            dec.blurMedia = true;
            if (dec.reasonLabel.empty()) dec.reasonLabel = labelDisplayName(lbl.val);
        }
    }

    return dec;
}

} // namespace moonsky
