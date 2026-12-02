#pragma once

#include "atproto/models.hpp"
#include "core/http_client.hpp"
#include "core/json.hpp"

#include <functional>
#include <string>
#include <vector>

namespace moonsky {

struct AtUriParts {
    std::string repo;
    std::string collection;
    std::string rkey;
    bool valid() const { return !repo.empty() && !collection.empty() && !rkey.empty(); }
};

class BlueskyClient {
public:
    BlueskyClient();

    void setSession(const Session& s);
    const Session& session() const { return session_; }
    bool isLoggedIn() const { return session_.isValid(); }
    void clearSession() { session_ = Session{}; }

    // Called whenever tokens are refreshed so caller can persist updated JWTs
    void setOnSessionUpdated(std::function<void(const Session&)> cb) {
        onSessionUpdated_ = std::move(cb);
    }

    static AtUriParts parseAtUri(const std::string& uri);

    // ---- Auth & Identity ----
    bool login(const std::string& pdsUrl,
               const std::string& identifier,
               const std::string& password,
               bool allowInsecureTls,
               std::string& errorOut,
               const std::string& authFactorToken = "");
    bool refreshSession(std::string& errorOut);
    bool logout();
    bool resolveHandle(const std::string& handle, std::string& didOut, std::string& errorOut);

    // ---- Feeds & Timelines ----
    PagedPosts getTimeline(const std::string& cursor = "", int limit = 30);
    PagedPosts getFeed(const std::string& feedUri, const std::string& cursor = "", int limit = 30);
    PagedPosts getListFeed(const std::string& listUri, const std::string& cursor = "", int limit = 30);
    PagedPosts getAuthorFeed(const std::string& actor,
                             const std::string& filter = "posts_with_replies",
                             const std::string& cursor = "",
                             int limit = 30);
    PagedPosts getActorLikes(const std::string& actor, const std::string& cursor = "", int limit = 30);

    bool getFeedGenerators(const std::vector<std::string>& uris,
                           std::vector<FeedGenerator>& out,
                           std::string& errorOut);
    bool getSuggestedFeeds(std::vector<FeedGenerator>& out,
                           std::string& cursorOut,
                           std::string& errorOut,
                           const std::string& cursor = "",
                           int limit = 25);
    bool getActorFeeds(const std::string& actor,
                       std::vector<FeedGenerator>& out,
                       std::string& errorOut,
                       int limit = 25);

    // ---- Posts, Threads & Engagement ----
    bool getPostThread(const std::string& uri,
                       std::vector<ThreadItem>& out,
                       std::string& errorOut,
                       int depth = 6, const std::string& sort = "top", bool prioritizeFollowing = false);
    PagedActors getLikes(const std::string& uri, const std::string& cursor = "", int limit = 30);
    PagedActors getRepostedBy(const std::string& uri, const std::string& cursor = "", int limit = 30);
    PagedPosts getQuotes(const std::string& uri, const std::string& cursor = "", int limit = 30);

    // Full post / self-thread publisher (facets, mentions, images, link card, quote, reply, labels, threadgate, postgate)
    bool publishDraft(const ComposeDraft& draft, StrongRef& firstPostOut, std::string& errorOut);
    bool deletePost(const std::string& postUri, std::string& errorOut);

    bool likePost(const std::string& uri, const std::string& cid, std::string& likeUriOut, std::string& errorOut);
    bool unlikePost(const std::string& likeUri, std::string& errorOut);
    bool repostPost(const std::string& uri, const std::string& cid, std::string& repostUriOut, std::string& errorOut);
    bool unrepostPost(const std::string& repostUri, std::string& errorOut);
    bool pinPost(const std::string& uri, const std::string& cid, std::string& errorOut);

    // ---- Bookmarks ----
    PagedPosts getBookmarks(const std::string& cursor = "", int limit = 30);
    bool createBookmark(const std::string& uri, const std::string& cid, std::string& errorOut);
    bool deleteBookmark(const std::string& uri, std::string& errorOut);

    // ---- Search & Discovery ----
    PagedPosts searchPosts(const std::string& query,
                           const std::string& sort = "top",
                           const std::string& cursor = "",
                           int limit = 25);
    PagedActors searchActors(const std::string& query, const std::string& cursor = "", int limit = 25);
    PagedActors searchActorsTypeahead(const std::string& query, int limit = 10);
    PagedActors getSuggestions(const std::string& cursor = "", int limit = 25);
    bool getTrends(std::vector<TrendItem>& out, std::string& errorOut, int limit = 15);

    // ---- Profiles & Social Graph ----
    bool getProfile(const std::string& actor, ActorProfile& out, std::string& errorOut);
    bool updateProfile(const std::string& displayName,
                       const std::string& description,
                       const std::string& avatarPath,
                       const std::string& bannerPath,
                       std::string& errorOut);

    bool follow(const std::string& did, std::string& followUriOut, std::string& errorOut);
    bool unfollow(const std::string& followUri, std::string& errorOut);
    bool block(const std::string& did, std::string& blockUriOut, std::string& errorOut);
    bool unblock(const std::string& blockUri, std::string& errorOut);
    bool muteActor(const std::string& did, std::string& errorOut);
    bool unmuteActor(const std::string& did, std::string& errorOut);
    bool muteThread(const std::string& rootUri, std::string& errorOut);
    bool unmuteThread(const std::string& rootUri, std::string& errorOut);

    PagedActors getFollowers(const std::string& actor, const std::string& cursor = "", int limit = 30);
    PagedActors getFollows(const std::string& actor, const std::string& cursor = "", int limit = 30);
    PagedActors getKnownFollowers(const std::string& actor, const std::string& cursor = "", int limit = 30);
    PagedActors getBlocks(const std::string& cursor = "", int limit = 30);
    PagedActors getMutes(const std::string& cursor = "", int limit = 30);

    // ---- Lists & Starter Packs ----
    bool getLists(const std::string& actor, std::vector<GraphList>& out, std::string& errorOut, int limit = 30);
    bool getListMembers(const std::string& listUri, PagedActors& out, const std::string& cursor = "", int limit = 30);
    bool createList(const std::string& name,
                    const std::string& description,
                    bool isModList,
                    std::string& listUriOut,
                    std::string& errorOut);
    bool deleteList(const std::string& listUri, std::string& errorOut);
    bool addUserToList(const std::string& listUri, const std::string& userDid, std::string& itemUriOut, std::string& errorOut);
    bool muteList(const std::string& listUri, std::string& errorOut);
    bool unmuteList(const std::string& listUri, std::string& errorOut);
    bool blockList(const std::string& listUri, std::string& blockUriOut, std::string& errorOut);

    bool getActorStarterPacks(const std::string& actor, std::vector<StarterPack>& out, std::string& errorOut, int limit = 20);
    bool getStarterPack(const std::string& uri, StarterPack& out, std::string& errorOut);

    // ---- Notifications ----
    PagedNotifications listNotifications(const std::string& cursor = "",
                                         int limit = 30,
                                         bool priorityOnly = false,
                                         const std::vector<std::string>& reasons = {});
    int64_t getUnreadNotificationCount();
    bool updateNotificationsSeen(std::string& errorOut);

    // ---- Direct Messages (chat.bsky.convo.* via Atproto-Proxy) ----
    bool listConvos(std::vector<ChatConvo>& out,
                    std::string& cursorOut,
                    std::string& errorOut,
                    const std::string& statusFilter = "", // "", "accepted", "request"
                    const std::string& cursor = "",
                    int limit = 25);
    bool getConvoForMembers(const std::vector<std::string>& memberDids, ChatConvo& out, std::string& errorOut);
    bool getMessages(const std::string& convoId,
                     std::vector<ChatMessage>& out,
                     std::string& cursorOut,
                     std::string& errorOut,
                     const std::string& cursor = "",
                     int limit = 40);
    bool sendMessage(const std::string& convoId,
                     const std::string& text,
                     ChatMessage& out,
                     std::string& errorOut);
    bool deleteMessageForSelf(const std::string& convoId, const std::string& msgId, std::string& errorOut);
    bool updateConvoRead(const std::string& convoId, const std::string& msgId, std::string& errorOut);
    bool muteConvo(const std::string& convoId, std::string& errorOut);
    bool unmuteConvo(const std::string& convoId, std::string& errorOut);
    bool leaveConvo(const std::string& convoId, std::string& errorOut);
    bool acceptConvo(const std::string& convoId, std::string& errorOut);
    bool addReaction(const std::string& convoId, const std::string& msgId, const std::string& emoji, std::string& errorOut);
    bool removeReaction(const std::string& convoId, const std::string& msgId, const std::string& emoji, std::string& errorOut);
    bool setChatAllowIncoming(const std::string& policy, std::string& errorOut); // "all", "following", "none"

    // ---- Preferences, Labelers & Reporting ----
    bool getPreferences(UserPreferences& out, std::string& errorOut);
    bool putPreferences(const UserPreferences& prefs, std::string& errorOut);
    bool getNotificationPreferences(JsonValue& out, std::string& errorOut);
    bool setNotificationPreference(const std::string& key, const JsonValue& pref,
                                   JsonValue& out, std::string& errorOut);
    bool getPrivacyPreference(bool chat, std::string& value, std::string& errorOut);
    bool setActivitySubscriptions(const std::string& value, std::string& errorOut);
    bool getLoggedOutVisibility(bool& limited, std::string& errorOut);
    bool setLoggedOutVisibility(bool limited, std::string& errorOut);
    bool listAppPasswords(std::vector<std::string>& names, std::string& errorOut);
    bool createAppPassword(const std::string& name, bool allowMessages, std::string& password, std::string& errorOut);
    bool revokeAppPassword(const std::string& name, std::string& errorOut);
    bool getLabelers(const std::vector<std::string>& dids, std::vector<LabelerService>& out, std::string& errorOut);
    bool createReport(const std::string& reasonType,
                      const std::string& reasonText,
                      const std::string& subjectDid,
                      const StrongRef& subjectPost,
                      std::string& errorOut);

    // Public JSON parsers (exposed for unit tests too)
    static ActorProfile parseActor(const JsonValue& j);
    static PostView parsePostView(const JsonValue& j);
    static FeedGenerator parseFeedGenerator(const JsonValue& j);
    static GraphList parseGraphList(const JsonValue& j);
    static StarterPack parseStarterPack(const JsonValue& j);
    static ChatConvo parseChatConvo(const JsonValue& j);
    static ChatMessage parseChatMessage(const JsonValue& j);

private:
    HttpClient http_;
    Session session_;
    std::function<void(const Session&)> onSessionUpdated_;
    JsonValue rawPreferencesArray_; // Preserves unknown preference objects when round-tripping putPreferences
    std::string rawPreferencesOwner_;

    std::string baseUrl() const;
    bool readOwnProfileRecord(JsonValue& record, std::string& errorOut);
    std::map<std::string, std::string> authHeaders(bool chatProxy = false, bool useRefreshJwt = false) const;

    bool xrpcGet(const std::string& nsid,
                 const std::vector<std::pair<std::string, std::string>>& params,
                 JsonValue& outJson,
                 std::string& errorOut,
                 bool chatProxy = false,
                 bool requireAuth = true);

    bool xrpcPost(const std::string& nsid,
                  const JsonValue& body,
                  JsonValue& outJson,
                  std::string& errorOut,
                  bool chatProxy = false,
                  bool requireAuth = true,
                  bool useRefreshJwt = false);

    bool uploadBlob(const std::string& filePath,
                    const std::string& mimeType,
                    JsonValue& blobObjOut,
                    std::string& errorOut);

    bool createRecord(const std::string& collection,
                      const JsonValue& record,
                      StrongRef& outRef,
                      std::string& errorOut,
                      const std::string& rkey = "");

    bool putRecord(const std::string& collection,
                   const std::string& rkey,
                   const JsonValue& record,
                   StrongRef& outRef,
                   std::string& errorOut);

    bool deleteRecord(const std::string& collection,
                      const std::string& rkey,
                      std::string& errorOut);

    static std::string extractApiError(const HttpResponse& resp, const JsonValue* parsed = nullptr);
};

} // namespace moonsky
