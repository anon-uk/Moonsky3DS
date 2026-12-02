#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace moonsky {

struct Session {
    std::string pdsUrl = "https://bsky.social";
    std::string did;
    std::string handle;
    std::string email;
    std::string accessJwt;
    std::string refreshJwt;
    std::string displayName;
    std::string avatarUrl;
    bool active = false;
    bool allowInsecureTls = false;

    bool isValid() const { return !did.empty() && !accessJwt.empty(); }
};

struct StrongRef {
    std::string uri;
    std::string cid;
    bool empty() const { return uri.empty() || cid.empty(); }
};

struct Label {
    std::string src;
    std::string val;
    bool neg = false;
};

struct Facet {
    enum class Type { Mention, Link, Tag };
    size_t byteStart = 0;
    size_t byteEnd = 0;
    Type type = Type::Link;
    std::string value; // DID for mention, URI for link, tag string for tag
};

struct ActorProfile {
    std::string did;
    std::string handle;
    std::string displayName;
    std::string avatar;
    std::string banner;
    std::string description;
    int64_t followersCount = 0;
    int64_t followsCount = 0;
    int64_t postsCount = 0;
    bool isVerified = false;
    std::string chatAllowIncoming = "following"; // all, following, none
    std::string pinnedPostUri;

    // Viewer relationship
    std::string viewerFollowingUri;
    std::string viewerFollowedByUri;
    std::string viewerBlockingUri;
    bool viewerMuted = false;
    bool viewerBlockedBy = false;

    std::vector<Label> labels;

    std::string bestName() const { return displayName.empty() ? handle : displayName; }
    bool isFollowing() const { return !viewerFollowingUri.empty(); }
    bool isFollowedBy() const { return !viewerFollowedByUri.empty(); }
    bool isBlocking() const { return !viewerBlockingUri.empty(); }
};

struct EmbedImage {
    std::string thumbUrl;
    std::string fullsizeUrl;
    std::string alt;
    int width = 0;
    int height = 0;
};

struct EmbedVideo {
    std::string cid;
    std::string playlistUrl;
    std::string thumbnailUrl;
    std::string alt;
    int width = 0;
    int height = 0;
    bool isGif = false;
    bool present = false;
};

struct EmbedExternal {
    std::string uri;
    std::string title;
    std::string description;
    std::string thumbUrl;
    bool isGif = false;
    bool present = false;
};

struct QuotedPost {
    bool present = false;
    bool notFound = false;
    bool blocked = false;
    bool detached = false;
    std::string uri;
    std::string cid;
    ActorProfile author;
    std::string text;
    std::string createdAt;
    std::vector<EmbedImage> images;
};

struct PostView {
    std::string uri;
    std::string cid;
    ActorProfile author;
    std::string text;
    std::string createdAt;
    std::string indexedAt;
    std::vector<Facet> facets;
    std::vector<std::string> langs;
    std::vector<Label> labels;

    int64_t replyCount = 0;
    int64_t repostCount = 0;
    int64_t likeCount = 0;
    int64_t quoteCount = 0;
    int64_t bookmarkCount = 0;

    // Viewer state
    std::string viewerLikeUri;
    std::string viewerRepostUri;
    bool viewerBookmarked = false;
    bool viewerThreadMuted = false;
    bool viewerReplyDisabled = false;
    bool viewerEmbeddingDisabled = false;
    bool viewerPinned = false;

    // Reply context
    StrongRef replyRoot;
    StrongRef replyParent;
    bool replyParentFollowed = false;
    std::string replyParentAuthorHandle;

    // Feed reason
    std::string repostedByName;
    std::string repostedByHandle;
    bool isPinnedReason = false;

    // Embeds
    std::vector<EmbedImage> images;
    EmbedVideo video;
    EmbedExternal external;
    QuotedPost quote;

    // Moderation UI state (local toggle for warn-labeled posts)
    bool moderationRevealed = false;

    bool isLiked() const { return !viewerLikeUri.empty(); }
    bool isReposted() const { return !viewerRepostUri.empty(); }
    bool isReply() const { return !replyParent.uri.empty(); }
};

struct ThreadItem {
    PostView post;
    int depth = 0; // <0 = parent chain, 0 = focal post, >0 = reply depth
    bool isParent = false;
    bool isFocal = false;
    bool notFound = false;
    bool blocked = false;
};

struct NotificationItem {
    std::string uri;
    std::string cid;
    ActorProfile author;
    std::string reason; // like, repost, follow, mention, reply, quote, starterpack-joined, like-via-repost, repost-via-repost
    std::string reasonSubject;
    std::string recordText;
    std::string indexedAt;
    bool isRead = false;
};

struct FeedGenerator {
    std::string uri;
    std::string cid;
    std::string did;
    ActorProfile creator;
    std::string displayName;
    std::string description;
    std::string avatar;
    int64_t likeCount = 0;
    bool pinned = false;
    bool saved = false;
};

struct GraphList {
    std::string uri;
    std::string cid;
    ActorProfile creator;
    std::string name;
    std::string purpose; // app.bsky.graph.defs#curatelist / modlist / referencelist
    std::string description;
    std::string avatar;
    int64_t listItemCount = 0;
    bool viewerMuted = false;
    std::string viewerBlockedUri;

    bool isModList() const { return purpose.find("modlist") != std::string::npos; }
};

struct StarterPack {
    std::string uri;
    std::string cid;
    ActorProfile creator;
    std::string name;
    std::string description;
    std::string listUri;
    int64_t joinedWeekCount = 0;
    int64_t joinedAllTimeCount = 0;
    std::vector<FeedGenerator> feeds;
    std::vector<ActorProfile> sampleMembers;
};

struct ChatReaction {
    std::string value;
    std::string senderDid;
};

struct ChatMessage {
    std::string id;
    std::string rev;
    std::string text;
    std::string senderDid;
    std::string sentAt;
    bool isDeleted = false;
    std::vector<Facet> facets;
    std::vector<ChatReaction> reactions;
};

struct ChatConvo {
    std::string id;
    std::string rev;
    std::vector<ActorProfile> members;
    ChatMessage lastMessage;
    int64_t unreadCount = 0;
    bool muted = false;
    std::string status = "accepted"; // accepted or request

    const ActorProfile* otherMember(const std::string& myDid) const {
        for (const auto& m : members) {
            if (m.did != myDid) return &m;
        }
        return members.empty() ? nullptr : &members[0];
    }
};

struct TrendItem {
    std::string topic;
    std::string displayName;
    std::string link;
    std::string category;
    std::string status; // hot, etc.
    int64_t postCount = 0;
};

struct MutedWord {
    std::string id;
    std::string value;
    bool targetContent = true;
    bool targetTag = true;
    bool excludeFollowing = false;
    std::string expiresAt; // empty = forever
};

struct ContentLabelPref {
    std::string labelerDid;
    std::string label;
    std::string visibility = "warn"; // hide, warn, ignore
};

struct SavedFeedPref {
    std::string id;
    std::string type;  // "timeline", "feed", "list"
    std::string value; // "following" or AT-URI
    bool pinned = false;
};

struct LabelerService {
    std::string uri;
    std::string did;
    ActorProfile creator;
    int64_t likeCount = 0;
    bool subscribed = false;
};

struct UserPreferences {
    std::vector<SavedFeedPref> savedFeeds;
    std::vector<MutedWord> mutedWords;
    std::vector<ContentLabelPref> labelPrefs;
    std::vector<std::string> hiddenPosts;
    std::vector<std::string> subscribedLabelers;
    bool adultContentEnabled = false;
    bool hideReplies = false;
    bool hideRepliesByUnfollowed = false;
    bool hideReposts = false;
    bool hideQuotePosts = false;
    std::string threadSort = "top"; // top, oldest, newest
    bool prioritizeFollowedUsers = true;
};

enum class ThreadgateMode {
    Everyone = 0,
    MentionedOnly,
    FollowingOnly,
    FollowersOnly,
    Nobody
};

struct LocalImageAttachment {
    std::string path;
    std::string alt;
    int width = 0;
    int height = 0;
};

struct ComposeDraft {
    std::string id;
    std::vector<std::string> threadTexts; // 1+ posts for self-threads
    std::vector<LocalImageAttachment> images;
    StrongRef replyRoot;
    StrongRef replyParent;
    std::string replyToHandle;
    StrongRef quoteRef;
    std::string quotePreviewText;
    std::string quoteAuthorHandle;
    std::string externalLink;
    std::vector<std::string> langs = {"en"};
    std::vector<std::string> selfLabels; // nudity, sexual, porn, graphic-media
    ThreadgateMode threadgate = ThreadgateMode::Everyone;
    bool disableQuotes = false;
    std::string updatedAt;
};

struct PagedPosts {
    std::vector<PostView> posts;
    std::string cursor;
    std::string error;
    bool ok() const { return error.empty(); }
};

struct PagedActors {
    std::vector<ActorProfile> actors;
    std::string cursor;
    std::string error;
    bool ok() const { return error.empty(); }
};

struct PagedNotifications {
    std::vector<NotificationItem> notifications;
    std::string cursor;
    std::string seenAt;
    std::string error;
    bool ok() const { return error.empty(); }
};

} // namespace moonsky
