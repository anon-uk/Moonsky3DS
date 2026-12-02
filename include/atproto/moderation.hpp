#pragma once

#include "atproto/models.hpp"
#include <string>

namespace moonsky {

struct ModerationDecision {
    bool filterOut = false;  // Completely hide from feed
    bool blurMedia = false;  // Blur/collapse media until tapped
    bool warnPost = false;   // Show content warning banner
    std::string reasonLabel; // Human-readable reason ("Muted word: ...", "Sensitive media", etc.)
};

class ModerationEngine {
public:
    static ModerationDecision evaluatePost(const PostView& post,
                                           const UserPreferences& prefs,
                                           const std::string& viewerDid,
                                           int64_t nowEpoch = 0,
                                           bool showAdultWarnings = true);

    static bool matchesMutedWord(const PostView& post,
                                 const MutedWord& word,
                                 const std::string& viewerDid,
                                 int64_t nowEpoch = 0);

    static std::string labelDisplayName(const std::string& labelVal);
};

} // namespace moonsky
