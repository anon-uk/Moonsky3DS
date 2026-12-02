#include "atproto/client.hpp"
#include "atproto/richtext.hpp"
#include "core/storage.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cstdio>

namespace moonsky {

namespace {

constexpr const char* kChatProxyHeader = "did:web:api.bsky.chat#bsky_chat";
constexpr const char* kPublicAppView = "https://public.api.bsky.app";

std::string trimTrailingSlash(std::string s) {
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

std::string guessMimeType(const std::string& path) {
    size_t dot = path.rfind('.');
    if (dot != std::string::npos) {
        std::string ext = path.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        });
        if (ext == "png") return "image/png";
        if (ext == "webp") return "image/webp";
        if (ext == "gif") return "image/gif";
    }
    return "image/jpeg";
}

std::vector<Label> parseLabels(const JsonValue& arr) {
    std::vector<Label> out;
    if (!arr.isArray()) return out;
    for (const auto& it : arr.asArray()) {
        Label l;
        l.src = it.str("src");
        l.val = it.str("val");
        l.neg = it.boolean("neg");
        if (!l.val.empty()) out.push_back(std::move(l));
    }
    return out;
}

std::vector<Facet> parseFacets(const JsonValue& arr) {
    std::vector<Facet> out;
    if (!arr.isArray()) return out;
    for (const auto& f : arr.asArray()) {
        const auto& idx = f["index"];
        size_t bs = static_cast<size_t>(std::max<int64_t>(0, idx.integer("byteStart")));
        size_t be = static_cast<size_t>(std::max<int64_t>(0, idx.integer("byteEnd")));
        const auto& feats = f["features"];
        if (!feats.isArray() || feats.size() == 0) continue;
        const auto& feat = feats.at(0);
        std::string type = feat.str("$type");
        Facet facet;
        facet.byteStart = bs;
        facet.byteEnd = be;
        if (type.find("mention") != std::string::npos) {
            facet.type = Facet::Type::Mention;
            facet.value = feat.str("did");
        } else if (type.find("link") != std::string::npos) {
            facet.type = Facet::Type::Link;
            facet.value = feat.str("uri");
        } else if (type.find("tag") != std::string::npos) {
            facet.type = Facet::Type::Tag;
            facet.value = feat.str("tag");
        } else {
            continue;
        }
        out.push_back(std::move(facet));
    }
    return out;
}

void parseImagesEmbed(const JsonValue& embed, std::vector<EmbedImage>& out) {
    const auto& imgs = embed["images"];
    if (!imgs.isArray()) return;
    for (const auto& im : imgs.asArray()) {
        EmbedImage ei;
        ei.thumbUrl = im.str("thumb");
        ei.fullsizeUrl = im.str("fullsize");
        ei.alt = im.str("alt");
        if (im.has("aspectRatio")) {
            ei.width = static_cast<int>(im["aspectRatio"].integer("width"));
            ei.height = static_cast<int>(im["aspectRatio"].integer("height"));
        }
        out.push_back(std::move(ei));
    }
}

void parseRecordEmbed(const JsonValue& rec, QuotedPost& q) {
    if (!rec.isObject()) return;
    std::string type = rec.str("$type");
    q.present = true;
    if (type.find("viewNotFound") != std::string::npos) {
        q.notFound = true;
        q.uri = rec.str("uri");
        return;
    }
    if (type.find("viewBlocked") != std::string::npos) {
        q.blocked = true;
        q.uri = rec.str("uri");
        return;
    }
    if (type.find("viewDetached") != std::string::npos) {
        q.detached = true;
        q.uri = rec.str("uri");
        return;
    }
    if (type.find("viewRecord") != std::string::npos) {
        q.uri = rec.str("uri");
        q.cid = rec.str("cid");
        q.author = BlueskyClient::parseActor(rec["author"]);
        const auto& val = rec["value"];
        q.text = val.str("text");
        q.createdAt = val.str("createdAt");
        const auto& embeds = rec["embeds"];
        if (embeds.isArray() && embeds.size() > 0) {
            parseImagesEmbed(embeds.at(0), q.images);
        }
    } else if (type.find("feed.defs#generatorView") != std::string::npos) {
        q.uri = rec.str("uri");
        q.author = BlueskyClient::parseActor(rec["creator"]);
        q.text = "[Feed] " + rec.str("displayName") + "\n" + rec.str("description");
    } else if (type.find("graph.defs#listView") != std::string::npos) {
        q.uri = rec.str("uri");
        q.author = BlueskyClient::parseActor(rec["creator"]);
        q.text = "[List] " + rec.str("name") + "\n" + rec.str("description");
    } else if (type.find("starterPackViewBasic") != std::string::npos) {
        q.uri = rec.str("uri");
        q.author = BlueskyClient::parseActor(rec["creator"]);
        q.text = "[Starter Pack] " + rec["record"].str("name");
    } else {
        q.present = false;
    }
}

void parseEmbed(const JsonValue& embed, PostView& post) {
    if (!embed.isObject()) return;
    std::string type = embed.str("$type");
    if (type.find("embed.images#view") != std::string::npos) {
        parseImagesEmbed(embed, post.images);
    } else if (type.find("embed.video#view") != std::string::npos) {
        post.video.present = true;
        post.video.cid = embed.str("cid");
        post.video.playlistUrl = embed.str("playlist");
        post.video.thumbnailUrl = embed.str("thumbnail");
        post.video.alt = embed.str("alt");
        post.video.isGif = (embed.str("presentation") == "gif");
        if (embed.has("aspectRatio")) {
            post.video.width = static_cast<int>(embed["aspectRatio"].integer("width"));
            post.video.height = static_cast<int>(embed["aspectRatio"].integer("height"));
        }
    } else if (type.find("embed.external#view") != std::string::npos) {
        const auto& ext = embed["external"];
        post.external.present = true;
        post.external.uri = ext.str("uri");
        post.external.title = ext.str("title");
        post.external.description = ext.str("description");
        post.external.thumbUrl = ext.str("thumb");
        std::string lowUri = post.external.uri;
        std::transform(lowUri.begin(), lowUri.end(), lowUri.begin(), [](unsigned char c) {
            return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        });
        post.external.isGif = (lowUri.find(".gif") != std::string::npos ||
                               lowUri.find("media.tenor.com/") != std::string::npos ||
                               lowUri.find("media.giphy.com/") != std::string::npos);
    } else if (type.find("embed.record#view") != std::string::npos) {
        parseRecordEmbed(embed["record"], post.quote);
    } else if (type.find("embed.recordWithMedia#view") != std::string::npos) {
        parseEmbed(embed["media"], post);
        parseRecordEmbed(embed["record"]["record"], post.quote);
    }
}

void parseFeedItem(const JsonValue& item, std::vector<PostView>& out) {
    const auto& postJson = item["post"];
    if (!postJson.isObject()) return;
    PostView pv = BlueskyClient::parsePostView(postJson);
    if (item.has("reason") && item["reason"].isObject()) {
        const auto& r = item["reason"];
        std::string rtype = r.str("$type");
        if (rtype.find("reasonRepost") != std::string::npos) {
            auto by = BlueskyClient::parseActor(r["by"]);
            pv.repostedByName = by.bestName();
            pv.repostedByHandle = by.handle;
        } else if (rtype.find("reasonPin") != std::string::npos) {
            pv.isPinnedReason = true;
        }
    }
    if (item.has("reply") && item["reply"].isObject()) {
        const auto& parent = item["reply"]["parent"];
        if (parent.isObject() && parent.has("author")) {
            pv.replyParentAuthorHandle = parent["author"].str("handle");
            pv.replyParentFollowed = !parent["author"]["viewer"].str("following").empty();
        }
    }
    out.push_back(std::move(pv));
}

void flattenThreadParents(const JsonValue& node, std::vector<ThreadItem>& parents) {
    if (!node.isObject()) return;
    if (node.has("parent") && node["parent"].isObject()) {
        flattenThreadParents(node["parent"], parents);
    }
    std::string type = node.str("$type");
    ThreadItem ti;
    ti.isParent = true;
    ti.depth = -1;
    if (type.find("notFoundPost") != std::string::npos) {
        ti.notFound = true;
        parents.push_back(std::move(ti));
    } else if (type.find("blockedPost") != std::string::npos) {
        ti.blocked = true;
        parents.push_back(std::move(ti));
    } else if (node.has("post")) {
        ti.post = BlueskyClient::parsePostView(node["post"]);
        parents.push_back(std::move(ti));
    }
}

void flattenThreadReplies(const JsonValue& repliesArr, int depth, std::vector<ThreadItem>& out,
                          const std::string& sort, bool prioritizeFollowing) {
    if (!repliesArr.isArray() || depth > 5) return;
    struct Reply {
        ThreadItem item;
        const JsonValue* children;
    };
    std::vector<Reply> replies;
    for (const auto& rep : repliesArr.asArray()) {
        std::string type = rep.str("$type");
        if (type.find("notFoundPost") != std::string::npos ||
            type.find("blockedPost") != std::string::npos) {
            continue;
        }
        if (!rep.has("post")) continue;
        ThreadItem ti;
        ti.post = BlueskyClient::parsePostView(rep["post"]);
        ti.depth = depth;
        replies.push_back({std::move(ti), &rep["replies"]});
    }
    if (prioritizeFollowing || sort == "oldest" || sort == "newest") {
        std::stable_sort(replies.begin(), replies.end(), [&](const Reply& left, const Reply& right) {
            const auto& a = left.item.post;
            const auto& b = right.item.post;
            if (prioritizeFollowing && a.author.isFollowing() != b.author.isFollowing()) {
                return a.author.isFollowing();
            }
            if (sort == "oldest") return a.createdAt < b.createdAt;
            if (sort == "newest") return a.createdAt > b.createdAt;
            return false;
        });
    }
    for (auto& reply : replies) {
        out.push_back(std::move(reply.item));
        flattenThreadReplies(*reply.children, depth + 1, out, sort, prioritizeFollowing);
    }
}

} // namespace

BlueskyClient::BlueskyClient() {
    rawPreferencesArray_ = JsonValue::makeArray();
}

void BlueskyClient::setSession(const Session& s) {
    session_ = s;
    http_.setVerifyTls(!session_.allowInsecureTls);
}

AtUriParts BlueskyClient::parseAtUri(const std::string& uri) {
    AtUriParts parts;
    if (uri.compare(0, 5, "at://") != 0) return parts;
    std::string rest = uri.substr(5);
    size_t s1 = rest.find('/');
    if (s1 == std::string::npos) return parts;
    size_t s2 = rest.find('/', s1 + 1);
    if (s2 == std::string::npos) return parts;
    parts.repo = rest.substr(0, s1);
    parts.collection = rest.substr(s1 + 1, s2 - s1 - 1);
    parts.rkey = rest.substr(s2 + 1);
    return parts;
}

std::string BlueskyClient::baseUrl() const {
    if (!session_.pdsUrl.empty()) {
        return trimTrailingSlash(session_.pdsUrl);
    }
    return kPublicAppView;
}

std::map<std::string, std::string> BlueskyClient::authHeaders(bool chatProxy, bool useRefreshJwt) const {
    std::map<std::string, std::string> h;
    const std::string& tok = useRefreshJwt ? session_.refreshJwt : session_.accessJwt;
    if (!tok.empty()) {
        h["Authorization"] = "Bearer " + tok;
    }
    if (chatProxy) {
        h["Atproto-Proxy"] = kChatProxyHeader;
    }
    return h;
}

std::string BlueskyClient::extractApiError(const HttpResponse& resp, const JsonValue* parsed) {
    if (!resp.error.empty()) return "Network: " + resp.error;
    if (parsed && parsed->isObject()) {
        std::string msg = parsed->str("message");
        std::string err = parsed->str("error");
        if (!msg.empty()) return err.empty() ? msg : (err + ": " + msg);
        if (!err.empty()) return err;
    }
    return "HTTP " + std::to_string(resp.statusCode);
}

bool BlueskyClient::xrpcGet(const std::string& nsid,
                            const std::vector<std::pair<std::string, std::string>>& params,
                            JsonValue& outJson,
                            std::string& errorOut,
                            bool chatProxy,
                            bool requireAuth) {
    std::string base = (requireAuth && isLoggedIn()) ? baseUrl() : kPublicAppView;
    std::string url = base + "/xrpc/" + nsid;
    bool first = true;
    for (const auto& kv : params) {
        if (kv.second.empty()) continue;
        url += first ? "?" : "&";
        first = false;
        url += HttpClient::urlEncode(kv.first) + "=" + HttpClient::urlEncode(kv.second);
    }

    auto headers = (requireAuth && isLoggedIn()) ? authHeaders(chatProxy, false) : std::map<std::string, std::string>{};
    HttpResponse resp = http_.get(url, headers);
    JsonValue parsed;
    bool jsonOk = !resp.body.empty() && JsonValue::parse(resp.body, parsed);

    // Auto-refresh expired JWT once
    if (requireAuth && isLoggedIn() && (resp.statusCode == 400 || resp.statusCode == 401) &&
        jsonOk && parsed.str("error") == "ExpiredToken") {
        std::string refErr;
        if (refreshSession(refErr)) {
            headers = authHeaders(chatProxy, false);
            resp = http_.get(url, headers);
            jsonOk = !resp.body.empty() && JsonValue::parse(resp.body, parsed);
        }
    }

    if (!resp.ok()) {
        errorOut = extractApiError(resp, jsonOk ? &parsed : nullptr);
        return false;
    }
    if (!jsonOk) {
        if (resp.body.empty()) {
            outJson = JsonValue::makeObject();
            return true;
        }
        errorOut = "Invalid JSON response";
        return false;
    }
    outJson = std::move(parsed);
    return true;
}

bool BlueskyClient::xrpcPost(const std::string& nsid,
                             const JsonValue& body,
                             JsonValue& outJson,
                             std::string& errorOut,
                             bool chatProxy,
                             bool requireAuth,
                             bool useRefreshJwt) {
    std::string url = baseUrl() + "/xrpc/" + nsid;
    auto headers = requireAuth ? authHeaders(chatProxy, useRefreshJwt) : std::map<std::string, std::string>{};
    std::string payload = body.isNull() ? "" : body.dump(false);

    HttpResponse resp = http_.postJson(url, payload, headers);
    JsonValue parsed;
    bool jsonOk = !resp.body.empty() && JsonValue::parse(resp.body, parsed);

    if (requireAuth && !useRefreshJwt && isLoggedIn() &&
        (resp.statusCode == 400 || resp.statusCode == 401) &&
        jsonOk && parsed.str("error") == "ExpiredToken") {
        std::string refErr;
        if (refreshSession(refErr)) {
            headers = authHeaders(chatProxy, false);
            resp = http_.postJson(url, payload, headers);
            jsonOk = !resp.body.empty() && JsonValue::parse(resp.body, parsed);
        }
    }

    if (!resp.ok()) {
        errorOut = extractApiError(resp, jsonOk ? &parsed : nullptr);
        return false;
    }
    outJson = jsonOk ? std::move(parsed) : JsonValue::makeObject();
    return true;
}

bool BlueskyClient::uploadBlob(const std::string& filePath,
                               const std::string& mimeType,
                               JsonValue& blobObjOut,
                               std::string& errorOut) {
    std::vector<uint8_t> bytes;
    if (!Storage::readBinaryFile(filePath, bytes, 2 * 1024 * 1024)) {
        errorOut = "Could not read image (max 2MB): " + filePath;
        return false;
    }
    std::string url = baseUrl() + "/xrpc/com.atproto.repo.uploadBlob";
    HttpResponse resp = http_.postBinary(url, bytes, mimeType, authHeaders(false, false));
    JsonValue parsed;
    bool jsonOk = JsonValue::parse(resp.body, parsed);
    if (!resp.ok() || !jsonOk || !parsed.has("blob")) {
        errorOut = extractApiError(resp, jsonOk ? &parsed : nullptr);
        return false;
    }
    blobObjOut = parsed["blob"];
    return true;
}

bool BlueskyClient::createRecord(const std::string& collection,
                                 const JsonValue& record,
                                 StrongRef& outRef,
                                 std::string& errorOut,
                                 const std::string& rkey) {
    JsonValue body = JsonValue::makeObject();
    body["repo"] = session_.did;
    body["collection"] = collection;
    body["record"] = record;
    if (!rkey.empty()) body["rkey"] = rkey;

    JsonValue res;
    if (!xrpcPost("com.atproto.repo.createRecord", body, res, errorOut)) return false;
    outRef.uri = res.str("uri");
    outRef.cid = res.str("cid");
    return true;
}

bool BlueskyClient::putRecord(const std::string& collection,
                              const std::string& rkey,
                              const JsonValue& record,
                              StrongRef& outRef,
                              std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["repo"] = session_.did;
    body["collection"] = collection;
    body["rkey"] = rkey;
    body["record"] = record;

    JsonValue res;
    if (!xrpcPost("com.atproto.repo.putRecord", body, res, errorOut)) return false;
    outRef.uri = res.str("uri");
    outRef.cid = res.str("cid");
    return true;
}

bool BlueskyClient::deleteRecord(const std::string& collection,
                                 const std::string& rkey,
                                 std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["repo"] = session_.did;
    body["collection"] = collection;
    body["rkey"] = rkey;
    JsonValue res;
    return xrpcPost("com.atproto.repo.deleteRecord", body, res, errorOut);
}

// =========================================================================
// JSON Parsers
// =========================================================================

ActorProfile BlueskyClient::parseActor(const JsonValue& j) {
    ActorProfile a;
    if (!j.isObject()) return a;
    a.did = j.str("did");
    a.handle = j.str("handle");
    a.displayName = j.str("displayName");
    a.avatar = j.str("avatar");
    a.banner = j.str("banner");
    a.description = j.str("description");
    a.followersCount = j.integer("followersCount");
    a.followsCount = j.integer("followsCount");
    a.postsCount = j.integer("postsCount");
    a.labels = parseLabels(j["labels"]);

    if (j.has("verification") && j["verification"].isObject()) {
        std::string vStatus = j["verification"].str("verifiedStatus");
        a.isVerified = (vStatus == "valid");
    }
    if (j.has("associated") && j["associated"].isObject()) {
        const auto& chat = j["associated"]["chat"];
        if (chat.isObject()) {
            a.chatAllowIncoming = chat.str("allowIncoming", "following");
        }
    }
    if (j.has("pinnedPost") && j["pinnedPost"].isObject()) {
        a.pinnedPostUri = j["pinnedPost"].str("uri");
    }
    if (j.has("viewer") && j["viewer"].isObject()) {
        const auto& v = j["viewer"];
        a.viewerFollowingUri = v.str("following");
        a.viewerFollowedByUri = v.str("followedBy");
        a.viewerBlockingUri = v.str("blocking");
        a.viewerMuted = v.boolean("muted");
        a.viewerBlockedBy = v.boolean("blockedBy");
    }
    return a;
}

PostView BlueskyClient::parsePostView(const JsonValue& j) {
    PostView p;
    if (!j.isObject()) return p;
    p.uri = j.str("uri");
    p.cid = j.str("cid");
    p.author = parseActor(j["author"]);
    p.indexedAt = j.str("indexedAt");
    p.replyCount = j.integer("replyCount");
    p.repostCount = j.integer("repostCount");
    p.likeCount = j.integer("likeCount");
    p.quoteCount = j.integer("quoteCount");
    p.bookmarkCount = j.integer("bookmarkCount");
    p.labels = parseLabels(j["labels"]);

    const auto& rec = j["record"];
    if (rec.isObject()) {
        p.text = rec.str("text");
        p.createdAt = rec.str("createdAt", p.indexedAt);
        p.facets = parseFacets(rec["facets"]);
        if (rec["langs"].isArray()) {
            for (const auto& l : rec["langs"].asArray()) {
                if (l.isString()) p.langs.push_back(l.asString());
            }
        }
        if (rec.has("reply") && rec["reply"].isObject()) {
            p.replyRoot.uri = rec["reply"]["root"].str("uri");
            p.replyRoot.cid = rec["reply"]["root"].str("cid");
            p.replyParent.uri = rec["reply"]["parent"].str("uri");
            p.replyParent.cid = rec["reply"]["parent"].str("cid");
        }
    }

    if (j.has("viewer") && j["viewer"].isObject()) {
        const auto& v = j["viewer"];
        p.viewerLikeUri = v.str("like");
        p.viewerRepostUri = v.str("repost");
        p.viewerBookmarked = v.boolean("bookmarked");
        p.viewerThreadMuted = v.boolean("threadMuted");
        p.viewerReplyDisabled = v.boolean("replyDisabled");
        p.viewerEmbeddingDisabled = v.boolean("embeddingDisabled");
        p.viewerPinned = v.boolean("pinned");
    }

    if (j.has("embed")) {
        parseEmbed(j["embed"], p);
    }
    return p;
}

FeedGenerator BlueskyClient::parseFeedGenerator(const JsonValue& j) {
    FeedGenerator fg;
    fg.uri = j.str("uri");
    fg.cid = j.str("cid");
    fg.did = j.str("did");
    fg.creator = parseActor(j["creator"]);
    fg.displayName = j.str("displayName");
    fg.description = j.str("description");
    fg.avatar = j.str("avatar");
    fg.likeCount = j.integer("likeCount");
    return fg;
}

GraphList BlueskyClient::parseGraphList(const JsonValue& j) {
    GraphList gl;
    gl.uri = j.str("uri");
    gl.cid = j.str("cid");
    gl.creator = parseActor(j["creator"]);
    gl.name = j.str("name");
    gl.purpose = j.str("purpose");
    gl.description = j.str("description");
    gl.avatar = j.str("avatar");
    gl.listItemCount = j.integer("listItemCount");
    if (j.has("viewer") && j["viewer"].isObject()) {
        gl.viewerMuted = j["viewer"].boolean("muted");
        gl.viewerBlockedUri = j["viewer"].str("blocked");
    }
    return gl;
}

StarterPack BlueskyClient::parseStarterPack(const JsonValue& j) {
    StarterPack sp;
    sp.uri = j.str("uri");
    sp.cid = j.str("cid");
    sp.creator = parseActor(j["creator"]);
    const auto& rec = j["record"];
    sp.name = rec.str("name");
    sp.description = rec.str("description");
    sp.listUri = rec.str("list");
    sp.joinedWeekCount = j.integer("joinedWeekCount");
    sp.joinedAllTimeCount = j.integer("joinedAllTimeCount");
    if (j["feeds"].isArray()) {
        for (const auto& f : j["feeds"].asArray()) {
            sp.feeds.push_back(parseFeedGenerator(f));
        }
    }
    if (j["listItemsSample"].isArray()) {
        for (const auto& li : j["listItemsSample"].asArray()) {
            if (li.has("subject")) sp.sampleMembers.push_back(parseActor(li["subject"]));
        }
    }
    return sp;
}

ChatMessage BlueskyClient::parseChatMessage(const JsonValue& j) {
    ChatMessage m;
    if (!j.isObject()) return m;
    m.id = j.str("id");
    m.rev = j.str("rev");
    std::string type = j.str("$type");
    if (type.find("deletedMessageView") != std::string::npos) {
        m.isDeleted = true;
        m.text = "[Message deleted]";
    } else {
        m.text = j.str("text");
    }
    m.senderDid = j["sender"].str("did");
    m.sentAt = j.str("sentAt");
    m.facets = parseFacets(j["facets"]);
    if (j["reactions"].isArray()) {
        for (const auto& r : j["reactions"].asArray()) {
            ChatReaction cr;
            cr.value = r.str("value");
            cr.senderDid = r["sender"].str("did");
            m.reactions.push_back(std::move(cr));
        }
    }
    return m;
}

ChatConvo BlueskyClient::parseChatConvo(const JsonValue& j) {
    ChatConvo c;
    c.id = j.str("id");
    c.rev = j.str("rev");
    c.unreadCount = j.integer("unreadCount");
    c.muted = j.boolean("muted");
    c.status = j.str("status", "accepted");
    if (j["members"].isArray()) {
        for (const auto& m : j["members"].asArray()) {
            c.members.push_back(parseActor(m));
        }
    }
    if (j.has("lastMessage") && j["lastMessage"].isObject()) {
        c.lastMessage = parseChatMessage(j["lastMessage"]);
    }
    return c;
}

// =========================================================================
// Auth & Identity
// =========================================================================

bool BlueskyClient::login(const std::string& pdsUrl,
                          const std::string& identifier,
                          const std::string& password,
                          bool allowInsecureTls,
                          std::string& errorOut,
                          const std::string& authFactorToken) {
    session_.pdsUrl = pdsUrl.empty() ? "https://bsky.social" : trimTrailingSlash(pdsUrl);
    if (session_.pdsUrl.find("://") == std::string::npos) {
        session_.pdsUrl = "https://" + session_.pdsUrl;
    }
    session_.allowInsecureTls = allowInsecureTls;
    http_.setVerifyTls(!allowInsecureTls);

    JsonValue body = JsonValue::makeObject();
    body["identifier"] = identifier;
    body["password"] = password;
    if (!authFactorToken.empty()) body["authFactorToken"] = authFactorToken;

    JsonValue res;
    if (!xrpcPost("com.atproto.server.createSession", body, res, errorOut, false, false)) {
        return false;
    }

    session_.did = res.str("did");
    session_.handle = res.str("handle");
    session_.email = res.str("email");
    session_.accessJwt = res.str("accessJwt");
    session_.refreshJwt = res.str("refreshJwt");
    session_.active = true;

    // Resolve actual PDS endpoint from didDoc if present (critical for self-hosted PDS & DM proxy!)
    if (res.has("didDoc") && res["didDoc"]["service"].isArray()) {
        for (const auto& svc : res["didDoc"]["service"].asArray()) {
            if (svc.str("id") == "#atproto_pds" && !svc.str("serviceEndpoint").empty()) {
                session_.pdsUrl = trimTrailingSlash(svc.str("serviceEndpoint"));
                break;
            }
        }
    }

    // Fetch displayName & avatar
    ActorProfile me;
    std::string profErr;
    if (getProfile(session_.did, me, profErr)) {
        session_.displayName = me.bestName();
        session_.avatarUrl = me.avatar;
    }

    if (onSessionUpdated_) onSessionUpdated_(session_);
    return true;
}

bool BlueskyClient::refreshSession(std::string& errorOut) {
    if (session_.refreshJwt.empty()) {
        errorOut = "No refresh token available";
        return false;
    }
    JsonValue res;
    if (!xrpcPost("com.atproto.server.refreshSession", JsonValue(nullptr), res, errorOut,
                  false, true, true)) {
        return false;
    }
    session_.accessJwt = res.str("accessJwt");
    session_.refreshJwt = res.str("refreshJwt");
    if (!res.str("handle").empty()) session_.handle = res.str("handle");
    if (onSessionUpdated_) onSessionUpdated_(session_);
    return true;
}

bool BlueskyClient::logout() {
    if (!session_.refreshJwt.empty()) {
        JsonValue res;
        std::string err;
        xrpcPost("com.atproto.server.deleteSession", JsonValue(nullptr), res, err, false, true, true);
    }
    clearSession();
    return true;
}

bool BlueskyClient::resolveHandle(const std::string& handle, std::string& didOut, std::string& errorOut) {
    JsonValue res;
    if (!xrpcGet("com.atproto.identity.resolveHandle", {{"handle", handle}}, res, errorOut)) {
        return false;
    }
    didOut = res.str("did");
    return !didOut.empty();
}

// =========================================================================
// Feeds & Timelines
// =========================================================================

PagedPosts BlueskyClient::getTimeline(const std::string& cursor, int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getTimeline",
                 {{"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["feed"].asArray()) parseFeedItem(item, out.posts);
    return out;
}

PagedPosts BlueskyClient::getFeed(const std::string& feedUri, const std::string& cursor, int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getFeed",
                 {{"feed", feedUri}, {"limit", std::to_string(limit)}, {"cursor", cursor}},
                 res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["feed"].asArray()) parseFeedItem(item, out.posts);
    return out;
}

PagedPosts BlueskyClient::getListFeed(const std::string& listUri, const std::string& cursor, int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getListFeed",
                 {{"list", listUri}, {"limit", std::to_string(limit)}, {"cursor", cursor}},
                 res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["feed"].asArray()) parseFeedItem(item, out.posts);
    return out;
}

PagedPosts BlueskyClient::getAuthorFeed(const std::string& actor,
                                        const std::string& filter,
                                        const std::string& cursor,
                                        int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getAuthorFeed",
                 {{"actor", actor}, {"filter", filter}, {"limit", std::to_string(limit)}, {"cursor", cursor}},
                 res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["feed"].asArray()) parseFeedItem(item, out.posts);
    return out;
}

PagedPosts BlueskyClient::getActorLikes(const std::string& actor, const std::string& cursor, int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getActorLikes",
                 {{"actor", actor}, {"limit", std::to_string(limit)}, {"cursor", cursor}},
                 res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["feed"].asArray()) parseFeedItem(item, out.posts);
    return out;
}

bool BlueskyClient::getFeedGenerators(const std::vector<std::string>& uris,
                                      std::vector<FeedGenerator>& out,
                                      std::string& errorOut) {
    if (uris.empty()) return true;
    std::vector<std::pair<std::string, std::string>> params;
    for (const auto& u : uris) params.emplace_back("feeds", u);
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getFeedGenerators", params, res, errorOut)) return false;
    for (const auto& fg : res["feeds"].asArray()) out.push_back(parseFeedGenerator(fg));
    return true;
}

bool BlueskyClient::getSuggestedFeeds(std::vector<FeedGenerator>& out,
                                      std::string& cursorOut,
                                      std::string& errorOut,
                                      const std::string& cursor,
                                      int limit) {
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getSuggestedFeeds",
                 {{"limit", std::to_string(limit)}, {"cursor", cursor}}, res, errorOut)) {
        return false;
    }
    cursorOut = res.str("cursor");
    for (const auto& fg : res["feeds"].asArray()) out.push_back(parseFeedGenerator(fg));
    return true;
}

bool BlueskyClient::getActorFeeds(const std::string& actor,
                                  std::vector<FeedGenerator>& out,
                                  std::string& errorOut,
                                  int limit) {
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getActorFeeds",
                 {{"actor", actor}, {"limit", std::to_string(limit)}}, res, errorOut)) {
        return false;
    }
    for (const auto& fg : res["feeds"].asArray()) out.push_back(parseFeedGenerator(fg));
    return true;
}

// =========================================================================
// Posts, Threads & Engagement
// =========================================================================

bool BlueskyClient::getPostThread(const std::string& uri,
                                  std::vector<ThreadItem>& out,
                                  std::string& errorOut,
                                  int depth, const std::string& sort, bool prioritizeFollowing) {
    out.clear();
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getPostThread",
                 {{"uri", uri}, {"depth", std::to_string(depth)}, {"parentHeight", "12"}},
                 res, errorOut)) {
        return false;
    }
    const auto& thread = res["thread"];
    if (!thread.isObject() || !thread.has("post")) {
        errorOut = "Post not found or blocked";
        return false;
    }

    if (thread.has("parent") && thread["parent"].isObject()) {
        flattenThreadParents(thread["parent"], out);
    }

    ThreadItem focal;
    focal.post = parsePostView(thread["post"]);
    focal.depth = 0;
    focal.isFocal = true;
    out.push_back(std::move(focal));

    if (thread.has("replies")) {
        flattenThreadReplies(thread["replies"], 1, out, sort, prioritizeFollowing);
    }
    return true;
}

PagedActors BlueskyClient::getLikes(const std::string& uri, const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getLikes",
                 {{"uri", uri}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["likes"].asArray()) {
        out.actors.push_back(parseActor(item["actor"]));
    }
    return out;
}

PagedActors BlueskyClient::getRepostedBy(const std::string& uri, const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getRepostedBy",
                 {{"uri", uri}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["repostedBy"].asArray()) {
        out.actors.push_back(parseActor(item));
    }
    return out;
}

PagedPosts BlueskyClient::getQuotes(const std::string& uri, const std::string& cursor, int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.getQuotes",
                 {{"uri", uri}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& item : res["posts"].asArray()) {
        out.posts.push_back(parsePostView(item));
    }
    return out;
}

bool BlueskyClient::publishDraft(const ComposeDraft& draft, StrongRef& firstPostOut, std::string& errorOut) {
    if (draft.threadTexts.empty()) {
        errorOut = "Post cannot be empty";
        return false;
    }

    StrongRef chainRoot = draft.replyRoot;
    StrongRef chainParent = draft.replyParent;

    for (size_t idx = 0; idx < draft.threadTexts.size(); ++idx) {
        const std::string& text = draft.threadTexts[idx];
        if (text.empty() && (idx > 0 || draft.images.empty())) {
            continue;
        }
        if (RichText::countGraphemes(text) > kMaxPostGraphemes || text.size() > kMaxPostBytes) {
            errorOut = "Post exceeds 300 character limit";
            return false;
        }

        JsonValue record = JsonValue::makeObject();
        record["$type"] = "app.bsky.feed.post";
        record["text"] = text;
        record["createdAt"] = nowIso8601();

        // Languages
        if (!draft.langs.empty()) {
            JsonValue langs = JsonValue::makeArray();
            for (const auto& l : draft.langs) langs.push(l);
            record["langs"] = std::move(langs);
        }

        // RichText facets with mention DID resolution
        auto detected = RichText::detectFacets(text);
        if (!detected.empty()) {
            JsonValue facetsArr = JsonValue::makeArray();
            for (const auto& f : detected) {
                JsonValue feat = JsonValue::makeObject();
                if (f.type == Facet::Type::Mention) {
                    std::string did, resErr;
                    if (!resolveHandle(f.value, did, resErr)) continue;
                    feat["$type"] = "app.bsky.richtext.facet#mention";
                    feat["did"] = did;
                } else if (f.type == Facet::Type::Link) {
                    feat["$type"] = "app.bsky.richtext.facet#link";
                    feat["uri"] = f.value;
                } else {
                    feat["$type"] = "app.bsky.richtext.facet#tag";
                    feat["tag"] = f.value;
                }
                JsonValue fObj = JsonValue::makeObject();
                JsonValue idxObj = JsonValue::makeObject();
                idxObj["byteStart"] = static_cast<int64_t>(f.byteStart);
                idxObj["byteEnd"] = static_cast<int64_t>(f.byteEnd);
                fObj["index"] = std::move(idxObj);
                JsonValue feats = JsonValue::makeArray();
                feats.push(std::move(feat));
                fObj["features"] = std::move(feats);
                facetsArr.push(std::move(fObj));
            }
            if (facetsArr.size() > 0) record["facets"] = std::move(facetsArr);
        }

        // Reply reference (for reply posts or self-thread continuation)
        if (!chainParent.empty()) {
            JsonValue replyObj = JsonValue::makeObject();
            JsonValue rootObj = JsonValue::makeObject();
            rootObj["uri"] = chainRoot.empty() ? chainParent.uri : chainRoot.uri;
            rootObj["cid"] = chainRoot.empty() ? chainParent.cid : chainRoot.cid;
            JsonValue parentObj = JsonValue::makeObject();
            parentObj["uri"] = chainParent.uri;
            parentObj["cid"] = chainParent.cid;
            replyObj["root"] = std::move(rootObj);
            replyObj["parent"] = std::move(parentObj);
            record["reply"] = std::move(replyObj);
        }

        // Media / Quote / External embeds on first post of thread
        if (idx == 0) {
            JsonValue mediaEmbed;
            bool hasMedia = false;

            if (!draft.images.empty()) {
                JsonValue imgsArr = JsonValue::makeArray();
                for (size_t imIdx = 0; imIdx < draft.images.size() && imIdx < 4; ++imIdx) {
                    const auto& img = draft.images[imIdx];
                    JsonValue blobObj;
                    if (!uploadBlob(img.path, guessMimeType(img.path), blobObj, errorOut)) {
                        return false;
                    }
                    JsonValue imRec = JsonValue::makeObject();
                    imRec["alt"] = img.alt;
                    imRec["image"] = std::move(blobObj);
                    if (img.width > 0 && img.height > 0) {
                        JsonValue ar = JsonValue::makeObject();
                        ar["width"] = img.width;
                        ar["height"] = img.height;
                        imRec["aspectRatio"] = std::move(ar);
                    }
                    imgsArr.push(std::move(imRec));
                }
                mediaEmbed = JsonValue::makeObject();
                mediaEmbed["$type"] = "app.bsky.embed.images";
                mediaEmbed["images"] = std::move(imgsArr);
                hasMedia = true;
            } else if (!draft.externalLink.empty()) {
                mediaEmbed = JsonValue::makeObject();
                mediaEmbed["$type"] = "app.bsky.embed.external";
                JsonValue ext = JsonValue::makeObject();
                ext["uri"] = draft.externalLink;
                ext["title"] = draft.externalLink;
                ext["description"] = "";
                mediaEmbed["external"] = std::move(ext);
                hasMedia = true;
            }

            if (!draft.quoteRef.empty() && hasMedia) {
                JsonValue rwm = JsonValue::makeObject();
                rwm["$type"] = "app.bsky.embed.recordWithMedia";
                JsonValue recEmb = JsonValue::makeObject();
                recEmb["$type"] = "app.bsky.embed.record";
                JsonValue qref = JsonValue::makeObject();
                qref["uri"] = draft.quoteRef.uri;
                qref["cid"] = draft.quoteRef.cid;
                recEmb["record"] = std::move(qref);
                rwm["record"] = std::move(recEmb);
                rwm["media"] = std::move(mediaEmbed);
                record["embed"] = std::move(rwm);
            } else if (!draft.quoteRef.empty()) {
                JsonValue recEmb = JsonValue::makeObject();
                recEmb["$type"] = "app.bsky.embed.record";
                JsonValue qref = JsonValue::makeObject();
                qref["uri"] = draft.quoteRef.uri;
                qref["cid"] = draft.quoteRef.cid;
                recEmb["record"] = std::move(qref);
                record["embed"] = std::move(recEmb);
            } else if (hasMedia) {
                record["embed"] = std::move(mediaEmbed);
            }

            // Self labels
            if (!draft.selfLabels.empty()) {
                JsonValue lblObj = JsonValue::makeObject();
                lblObj["$type"] = "com.atproto.label.defs#selfLabels";
                JsonValue vals = JsonValue::makeArray();
                for (const auto& lv : draft.selfLabels) {
                    JsonValue v = JsonValue::makeObject();
                    v["val"] = lv;
                    vals.push(std::move(v));
                }
                lblObj["values"] = std::move(vals);
                record["labels"] = std::move(lblObj);
            }
        }

        StrongRef created;
        if (!createRecord("app.bsky.feed.post", record, created, errorOut)) {
            return false;
        }
        if (idx == 0) {
            firstPostOut = created;
            if (chainRoot.empty()) chainRoot = created;

            // Optional Threadgate (reply interaction controls)
            auto parts = parseAtUri(created.uri);
            if (draft.threadgate != ThreadgateMode::Everyone && parts.valid()) {
                JsonValue tg = JsonValue::makeObject();
                tg["$type"] = "app.bsky.feed.threadgate";
                tg["post"] = created.uri;
                tg["createdAt"] = nowIso8601();
                JsonValue allow = JsonValue::makeArray();
                if (draft.threadgate == ThreadgateMode::MentionedOnly) {
                    JsonValue r = JsonValue::makeObject();
                    r["$type"] = "app.bsky.feed.threadgate#mentionRule";
                    allow.push(std::move(r));
                } else if (draft.threadgate == ThreadgateMode::FollowingOnly) {
                    JsonValue r = JsonValue::makeObject();
                    r["$type"] = "app.bsky.feed.threadgate#followingRule";
                    allow.push(std::move(r));
                } else if (draft.threadgate == ThreadgateMode::FollowersOnly) {
                    JsonValue r = JsonValue::makeObject();
                    r["$type"] = "app.bsky.feed.threadgate#followerRule";
                    allow.push(std::move(r));
                }
                // Nobody = empty allow array
                tg["allow"] = std::move(allow);
                StrongRef tgRef;
                std::string tgErr;
                createRecord("app.bsky.feed.threadgate", tg, tgRef, tgErr, parts.rkey);
            }

            // Optional Postgate (disable quote posts)
            if (draft.disableQuotes && parts.valid()) {
                JsonValue pg = JsonValue::makeObject();
                pg["$type"] = "app.bsky.feed.postgate";
                pg["post"] = created.uri;
                pg["createdAt"] = nowIso8601();
                JsonValue rules = JsonValue::makeArray();
                JsonValue r = JsonValue::makeObject();
                r["$type"] = "app.bsky.feed.postgate#disableRule";
                rules.push(std::move(r));
                pg["embeddingRules"] = std::move(rules);
                StrongRef pgRef;
                std::string pgErr;
                createRecord("app.bsky.feed.postgate", pg, pgRef, pgErr, parts.rkey);
            }
        }
        chainParent = created;
    }

    return true;
}

bool BlueskyClient::deletePost(const std::string& postUri, std::string& errorOut) {
    auto p = parseAtUri(postUri);
    if (!p.valid()) {
        errorOut = "Invalid post URI";
        return false;
    }
    return deleteRecord("app.bsky.feed.post", p.rkey, errorOut);
}

bool BlueskyClient::likePost(const std::string& uri, const std::string& cid, std::string& likeUriOut, std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.feed.like";
    rec["createdAt"] = nowIso8601();
    JsonValue sub = JsonValue::makeObject();
    sub["uri"] = uri;
    sub["cid"] = cid;
    rec["subject"] = std::move(sub);
    StrongRef ref;
    if (!createRecord("app.bsky.feed.like", rec, ref, errorOut)) return false;
    likeUriOut = ref.uri;
    return true;
}

bool BlueskyClient::unlikePost(const std::string& likeUri, std::string& errorOut) {
    auto p = parseAtUri(likeUri);
    if (!p.valid()) return false;
    return deleteRecord("app.bsky.feed.like", p.rkey, errorOut);
}

bool BlueskyClient::repostPost(const std::string& uri, const std::string& cid, std::string& repostUriOut, std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.feed.repost";
    rec["createdAt"] = nowIso8601();
    JsonValue sub = JsonValue::makeObject();
    sub["uri"] = uri;
    sub["cid"] = cid;
    rec["subject"] = std::move(sub);
    StrongRef ref;
    if (!createRecord("app.bsky.feed.repost", rec, ref, errorOut)) return false;
    repostUriOut = ref.uri;
    return true;
}

bool BlueskyClient::unrepostPost(const std::string& repostUri, std::string& errorOut) {
    auto p = parseAtUri(repostUri);
    if (!p.valid()) return false;
    return deleteRecord("app.bsky.feed.repost", p.rkey, errorOut);
}

bool BlueskyClient::pinPost(const std::string& uri, const std::string& cid, std::string& errorOut) {
    JsonValue existing;
    std::string getErr;
    JsonValue rec = JsonValue::makeObject();
    if (xrpcGet("com.atproto.repo.getRecord",
                {{"repo", session_.did}, {"collection", "app.bsky.actor.profile"}, {"rkey", "self"}},
                existing, getErr) && existing["value"].isObject()) {
        rec = existing["value"];
    }
    rec["$type"] = "app.bsky.actor.profile";
    if (!uri.empty() && !cid.empty()) {
        JsonValue pin = JsonValue::makeObject();
        pin["uri"] = uri;
        pin["cid"] = cid;
        rec["pinnedPost"] = std::move(pin);
    }
    StrongRef outRef;
    return putRecord("app.bsky.actor.profile", "self", rec, outRef, errorOut);
}

// =========================================================================
// Bookmarks
// =========================================================================

PagedPosts BlueskyClient::getBookmarks(const std::string& cursor, int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.bookmark.getBookmarks",
                 {{"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& bm : res["bookmarks"].asArray()) {
        const auto& item = bm["item"];
        if (item.isObject() && item.str("$type").find("postView") != std::string::npos) {
            PostView pv = parsePostView(item);
            pv.viewerBookmarked = true;
            out.posts.push_back(std::move(pv));
        }
    }
    return out;
}

bool BlueskyClient::createBookmark(const std::string& uri, const std::string& cid, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["uri"] = uri;
    body["cid"] = cid;
    JsonValue res;
    return xrpcPost("app.bsky.bookmark.createBookmark", body, res, errorOut);
}

bool BlueskyClient::deleteBookmark(const std::string& uri, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["uri"] = uri;
    JsonValue res;
    return xrpcPost("app.bsky.bookmark.deleteBookmark", body, res, errorOut);
}

// =========================================================================
// Search & Discovery
// =========================================================================

PagedPosts BlueskyClient::searchPosts(const std::string& query,
                                      const std::string& sort,
                                      const std::string& cursor,
                                      int limit) {
    PagedPosts out;
    JsonValue res;
    if (!xrpcGet("app.bsky.feed.searchPosts",
                 {{"q", query}, {"sort", sort}, {"limit", std::to_string(limit)}, {"cursor", cursor}},
                 res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& p : res["posts"].asArray()) {
        out.posts.push_back(parsePostView(p));
    }
    return out;
}

PagedActors BlueskyClient::searchActors(const std::string& query, const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.actor.searchActors",
                 {{"q", query}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["actors"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

PagedActors BlueskyClient::searchActorsTypeahead(const std::string& query, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.actor.searchActorsTypeahead",
                 {{"q", query}, {"limit", std::to_string(limit)}}, res, out.error)) {
        return out;
    }
    for (const auto& a : res["actors"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

PagedActors BlueskyClient::getSuggestions(const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.actor.getSuggestions",
                 {{"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["actors"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

bool BlueskyClient::getTrends(std::vector<TrendItem>& out, std::string& errorOut, int limit) {
    out.clear();
    JsonValue res;
    if (xrpcGet("app.bsky.unspecced.getTrends", {{"limit", std::to_string(limit)}}, res, errorOut)) {
        for (const auto& t : res["trends"].asArray()) {
            TrendItem ti;
            ti.topic = t.str("topic");
            ti.displayName = t.str("displayName", ti.topic);
            ti.link = t.str("link");
            ti.category = t.str("category");
            ti.status = t.str("status");
            ti.postCount = t.integer("postCount");
            out.push_back(std::move(ti));
        }
        return true;
    }
    // Fallback to lightweight getTrendingTopics
    if (xrpcGet("app.bsky.unspecced.getTrendingTopics", {{"limit", std::to_string(limit)}}, res, errorOut)) {
        for (const auto& t : res["topics"].asArray()) {
            TrendItem ti;
            ti.topic = t.str("topic");
            ti.displayName = ti.topic;
            ti.link = t.str("link");
            out.push_back(std::move(ti));
        }
        return true;
    }
    return false;
}

// =========================================================================
// Profiles & Social Graph
// =========================================================================

bool BlueskyClient::getProfile(const std::string& actor, ActorProfile& out, std::string& errorOut) {
    JsonValue res;
    if (!xrpcGet("app.bsky.actor.getProfile", {{"actor", actor}}, res, errorOut)) return false;
    out = parseActor(res);
    return true;
}

bool BlueskyClient::updateProfile(const std::string& displayName,
                                  const std::string& description,
                                  const std::string& avatarPath,
                                  const std::string& bannerPath,
                                  std::string& errorOut) {
    JsonValue existing;
    std::string getErr;
    JsonValue rec = JsonValue::makeObject();
    if (xrpcGet("com.atproto.repo.getRecord",
                {{"repo", session_.did}, {"collection", "app.bsky.actor.profile"}, {"rkey", "self"}},
                existing, getErr) && existing["value"].isObject()) {
        rec = existing["value"];
    }
    rec["$type"] = "app.bsky.actor.profile";
    rec["displayName"] = displayName;
    rec["description"] = description;

    if (!avatarPath.empty()) {
        JsonValue blob;
        if (!uploadBlob(avatarPath, guessMimeType(avatarPath), blob, errorOut)) return false;
        rec["avatar"] = std::move(blob);
    }
    if (!bannerPath.empty()) {
        JsonValue blob;
        if (!uploadBlob(bannerPath, guessMimeType(bannerPath), blob, errorOut)) return false;
        rec["banner"] = std::move(blob);
    }
    StrongRef outRef;
    return putRecord("app.bsky.actor.profile", "self", rec, outRef, errorOut);
}

bool BlueskyClient::follow(const std::string& did, std::string& followUriOut, std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.graph.follow";
    rec["subject"] = did;
    rec["createdAt"] = nowIso8601();
    StrongRef ref;
    if (!createRecord("app.bsky.graph.follow", rec, ref, errorOut)) return false;
    followUriOut = ref.uri;
    return true;
}

bool BlueskyClient::unfollow(const std::string& followUri, std::string& errorOut) {
    auto p = parseAtUri(followUri);
    if (!p.valid()) return false;
    return deleteRecord("app.bsky.graph.follow", p.rkey, errorOut);
}

bool BlueskyClient::block(const std::string& did, std::string& blockUriOut, std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.graph.block";
    rec["subject"] = did;
    rec["createdAt"] = nowIso8601();
    StrongRef ref;
    if (!createRecord("app.bsky.graph.block", rec, ref, errorOut)) return false;
    blockUriOut = ref.uri;
    return true;
}

bool BlueskyClient::unblock(const std::string& blockUri, std::string& errorOut) {
    auto p = parseAtUri(blockUri);
    if (!p.valid()) return false;
    return deleteRecord("app.bsky.graph.block", p.rkey, errorOut);
}

bool BlueskyClient::muteActor(const std::string& did, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["actor"] = did;
    JsonValue res;
    return xrpcPost("app.bsky.graph.muteActor", body, res, errorOut);
}

bool BlueskyClient::unmuteActor(const std::string& did, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["actor"] = did;
    JsonValue res;
    return xrpcPost("app.bsky.graph.unmuteActor", body, res, errorOut);
}

bool BlueskyClient::muteThread(const std::string& rootUri, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["root"] = rootUri;
    JsonValue res;
    return xrpcPost("app.bsky.graph.muteThread", body, res, errorOut);
}

bool BlueskyClient::unmuteThread(const std::string& rootUri, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["root"] = rootUri;
    JsonValue res;
    return xrpcPost("app.bsky.graph.unmuteThread", body, res, errorOut);
}

PagedActors BlueskyClient::getFollowers(const std::string& actor, const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getFollowers",
                 {{"actor", actor}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["followers"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

PagedActors BlueskyClient::getFollows(const std::string& actor, const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getFollows",
                 {{"actor", actor}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["follows"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

PagedActors BlueskyClient::getKnownFollowers(const std::string& actor, const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getKnownFollowers",
                 {{"actor", actor}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["followers"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

PagedActors BlueskyClient::getBlocks(const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getBlocks",
                 {{"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["blocks"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

PagedActors BlueskyClient::getMutes(const std::string& cursor, int limit) {
    PagedActors out;
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getMutes",
                 {{"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return out;
    }
    out.cursor = res.str("cursor");
    for (const auto& a : res["mutes"].asArray()) out.actors.push_back(parseActor(a));
    return out;
}

// =========================================================================
// Lists & Starter Packs
// =========================================================================

bool BlueskyClient::getLists(const std::string& actor, std::vector<GraphList>& out, std::string& errorOut, int limit) {
    out.clear();
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getLists",
                 {{"actor", actor}, {"limit", std::to_string(limit)}}, res, errorOut)) {
        return false;
    }
    for (const auto& l : res["lists"].asArray()) out.push_back(parseGraphList(l));
    return true;
}

bool BlueskyClient::getListMembers(const std::string& listUri, PagedActors& out, const std::string& cursor, int limit) {
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getList",
                 {{"list", listUri}, {"limit", std::to_string(limit)}, {"cursor", cursor}}, res, out.error)) {
        return false;
    }
    out.cursor = res.str("cursor");
    for (const auto& it : res["items"].asArray()) {
        if (it.has("subject")) out.actors.push_back(parseActor(it["subject"]));
    }
    return true;
}

bool BlueskyClient::createList(const std::string& name,
                               const std::string& description,
                               bool isModList,
                               std::string& listUriOut,
                               std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.graph.list";
    rec["name"] = name;
    rec["description"] = description;
    rec["purpose"] = isModList ? "app.bsky.graph.defs#modlist" : "app.bsky.graph.defs#curatelist";
    rec["createdAt"] = nowIso8601();
    StrongRef ref;
    if (!createRecord("app.bsky.graph.list", rec, ref, errorOut)) return false;
    listUriOut = ref.uri;
    return true;
}

bool BlueskyClient::deleteList(const std::string& listUri, std::string& errorOut) {
    auto p = parseAtUri(listUri);
    if (!p.valid()) return false;
    return deleteRecord("app.bsky.graph.list", p.rkey, errorOut);
}

bool BlueskyClient::addUserToList(const std::string& listUri, const std::string& userDid, std::string& itemUriOut, std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.graph.listitem";
    rec["subject"] = userDid;
    rec["list"] = listUri;
    rec["createdAt"] = nowIso8601();
    StrongRef ref;
    if (!createRecord("app.bsky.graph.listitem", rec, ref, errorOut)) return false;
    itemUriOut = ref.uri;
    return true;
}

bool BlueskyClient::muteList(const std::string& listUri, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["list"] = listUri;
    JsonValue res;
    return xrpcPost("app.bsky.graph.muteActorList", body, res, errorOut);
}

bool BlueskyClient::unmuteList(const std::string& listUri, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["list"] = listUri;
    JsonValue res;
    return xrpcPost("app.bsky.graph.unmuteActorList", body, res, errorOut);
}

bool BlueskyClient::blockList(const std::string& listUri, std::string& blockUriOut, std::string& errorOut) {
    JsonValue rec = JsonValue::makeObject();
    rec["$type"] = "app.bsky.graph.listblock";
    rec["subject"] = listUri;
    rec["createdAt"] = nowIso8601();
    StrongRef ref;
    if (!createRecord("app.bsky.graph.listblock", rec, ref, errorOut)) return false;
    blockUriOut = ref.uri;
    return true;
}

bool BlueskyClient::getActorStarterPacks(const std::string& actor, std::vector<StarterPack>& out, std::string& errorOut, int limit) {
    out.clear();
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getActorStarterPacks",
                 {{"actor", actor}, {"limit", std::to_string(limit)}}, res, errorOut)) {
        return false;
    }
    for (const auto& sp : res["starterPacks"].asArray()) out.push_back(parseStarterPack(sp));
    return true;
}

bool BlueskyClient::getStarterPack(const std::string& uri, StarterPack& out, std::string& errorOut) {
    JsonValue res;
    if (!xrpcGet("app.bsky.graph.getStarterPack", {{"starterPack", uri}}, res, errorOut)) return false;
    out = parseStarterPack(res["starterPack"]);
    return true;
}

// =========================================================================
// Notifications
// =========================================================================

PagedNotifications BlueskyClient::listNotifications(const std::string& cursor,
                                                    int limit,
                                                    bool priorityOnly,
                                                    const std::vector<std::string>& reasons) {
    PagedNotifications out;
    std::vector<std::pair<std::string, std::string>> params = {
        {"limit", std::to_string(limit)},
        {"cursor", cursor}
    };
    if (priorityOnly) params.emplace_back("priority", "true");
    for (const auto& r : reasons) params.emplace_back("reasons", r);

    JsonValue res;
    if (!xrpcGet("app.bsky.notification.listNotifications", params, res, out.error)) return out;
    out.cursor = res.str("cursor");
    out.seenAt = res.str("seenAt");
    for (const auto& n : res["notifications"].asArray()) {
        NotificationItem ni;
        ni.uri = n.str("uri");
        ni.cid = n.str("cid");
        ni.author = parseActor(n["author"]);
        ni.reason = n.str("reason");
        ni.reasonSubject = n.str("reasonSubject");
        ni.recordText = n["record"].str("text");
        ni.indexedAt = n.str("indexedAt");
        ni.isRead = n.boolean("isRead");
        out.notifications.push_back(std::move(ni));
    }
    return out;
}

int64_t BlueskyClient::getUnreadNotificationCount() {
    JsonValue res;
    std::string err;
    if (!xrpcGet("app.bsky.notification.getUnreadCount", {}, res, err)) return 0;
    return res.integer("count");
}

bool BlueskyClient::updateNotificationsSeen(std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["seenAt"] = nowIso8601();
    JsonValue res;
    return xrpcPost("app.bsky.notification.updateSeen", body, res, errorOut);
}

// =========================================================================
// Direct Messages (chat.bsky.convo.*)
// =========================================================================

bool BlueskyClient::listConvos(std::vector<ChatConvo>& out,
                               std::string& cursorOut,
                               std::string& errorOut,
                               const std::string& statusFilter,
                               const std::string& cursor,
                               int limit) {
    out.clear();
    std::vector<std::pair<std::string, std::string>> params = {
        {"limit", std::to_string(limit)},
        {"cursor", cursor}
    };
    if (!statusFilter.empty()) params.emplace_back("status", statusFilter);
    JsonValue res;
    if (!xrpcGet("chat.bsky.convo.listConvos", params, res, errorOut, true)) return false;
    cursorOut = res.str("cursor");
    for (const auto& c : res["convos"].asArray()) out.push_back(parseChatConvo(c));
    return true;
}

bool BlueskyClient::getConvoForMembers(const std::vector<std::string>& memberDids, ChatConvo& out, std::string& errorOut) {
    std::vector<std::pair<std::string, std::string>> params;
    for (const auto& d : memberDids) params.emplace_back("members", d);
    JsonValue res;
    if (!xrpcGet("chat.bsky.convo.getConvoForMembers", params, res, errorOut, true)) return false;
    out = parseChatConvo(res["convo"]);
    return true;
}

bool BlueskyClient::getMessages(const std::string& convoId,
                                std::vector<ChatMessage>& out,
                                std::string& cursorOut,
                                std::string& errorOut,
                                const std::string& cursor,
                                int limit) {
    out.clear();
    JsonValue res;
    if (!xrpcGet("chat.bsky.convo.getMessages",
                 {{"convoId", convoId}, {"limit", std::to_string(limit)}, {"cursor", cursor}},
                 res, errorOut, true)) {
        return false;
    }
    cursorOut = res.str("cursor");
    for (const auto& m : res["messages"].asArray()) out.push_back(parseChatMessage(m));
    return true;
}

bool BlueskyClient::sendMessage(const std::string& convoId,
                                const std::string& text,
                                ChatMessage& out,
                                std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    JsonValue msg = JsonValue::makeObject();
    msg["text"] = text;
    body["message"] = std::move(msg);
    JsonValue res;
    if (!xrpcPost("chat.bsky.convo.sendMessage", body, res, errorOut, true)) return false;
    out = parseChatMessage(res);
    return true;
}

bool BlueskyClient::deleteMessageForSelf(const std::string& convoId, const std::string& msgId, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    body["messageId"] = msgId;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.deleteMessageForSelf", body, res, errorOut, true);
}

bool BlueskyClient::updateConvoRead(const std::string& convoId, const std::string& msgId, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    if (!msgId.empty()) body["messageId"] = msgId;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.updateRead", body, res, errorOut, true);
}

bool BlueskyClient::muteConvo(const std::string& convoId, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.muteConvo", body, res, errorOut, true);
}

bool BlueskyClient::unmuteConvo(const std::string& convoId, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.unmuteConvo", body, res, errorOut, true);
}

bool BlueskyClient::leaveConvo(const std::string& convoId, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.leaveConvo", body, res, errorOut, true);
}

bool BlueskyClient::acceptConvo(const std::string& convoId, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.acceptConvo", body, res, errorOut, true);
}

bool BlueskyClient::addReaction(const std::string& convoId, const std::string& msgId, const std::string& emoji, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    body["messageId"] = msgId;
    body["value"] = emoji;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.addReaction", body, res, errorOut, true);
}

bool BlueskyClient::removeReaction(const std::string& convoId, const std::string& msgId, const std::string& emoji, std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["convoId"] = convoId;
    body["messageId"] = msgId;
    body["value"] = emoji;
    JsonValue res;
    return xrpcPost("chat.bsky.convo.removeReaction", body, res, errorOut, true);
}

bool BlueskyClient::setChatAllowIncoming(const std::string& policy, std::string& errorOut) {
    const char* collection = "chat.bsky.actor.declaration";
    JsonValue existing;
    bool found = xrpcGet("com.atproto.repo.getRecord",
                         {{"repo", session_.did}, {"collection", collection}, {"rkey", "self"}},
                         existing, errorOut);
    if (!found && errorOut.find("RecordNotFound") == std::string::npos) return false;
    errorOut.clear();
    JsonValue rec = found && existing["value"].isObject() ? existing["value"] : JsonValue::makeObject();
    rec["$type"] = collection;
    rec["allowIncoming"] = policy;
    StrongRef ref;
    return putRecord(collection, "self", rec, ref, errorOut);
}

bool BlueskyClient::getPrivacyPreference(bool chat, std::string& value, std::string& errorOut) {
    const char* collection = chat ? "chat.bsky.actor.declaration" : "app.bsky.notification.declaration";
    const char* field = chat ? "allowIncoming" : "allowSubscriptions";
    const char* defaultValue = chat ? "following" : "followers";
    JsonValue result;
    if (!xrpcGet("com.atproto.repo.getRecord",
                 {{"repo", session_.did}, {"collection", collection}, {"rkey", "self"}},
                 result, errorOut)) {
        if (errorOut.find("RecordNotFound") == std::string::npos) return false;
        errorOut.clear();
        value = defaultValue;
        return true;
    }
    value = result["value"].str(field, defaultValue);
    return true;
}

bool BlueskyClient::setActivitySubscriptions(const std::string& value, std::string& errorOut) {
    JsonValue record = JsonValue::makeObject();
    record["$type"] = "app.bsky.notification.declaration";
    record["allowSubscriptions"] = value;
    StrongRef ref;
    return putRecord("app.bsky.notification.declaration", "self", record, ref, errorOut);
}

bool BlueskyClient::readOwnProfileRecord(JsonValue& record, std::string& errorOut) {
    JsonValue result;
    if (!xrpcGet("com.atproto.repo.getRecord",
                 {{"repo", session_.did}, {"collection", "app.bsky.actor.profile"}, {"rkey", "self"}},
                 result, errorOut)) {
        if (errorOut.find("RecordNotFound") == std::string::npos) return false;
        errorOut.clear();
        record = JsonValue::makeObject();
        return true;
    }
    record = std::move(result["value"]);
    return record.isObject();
}

bool BlueskyClient::getLoggedOutVisibility(bool& limited, std::string& errorOut) {
    JsonValue record;
    if (!readOwnProfileRecord(record, errorOut)) return false;
    const auto& values = static_cast<const JsonValue&>(record)["labels"]["values"].asArray();
    limited = std::any_of(values.begin(), values.end(),
        [](const JsonValue& label) { return label.str("val") == "!no-unauthenticated"; });
    return true;
}

bool BlueskyClient::setLoggedOutVisibility(bool limited, std::string& errorOut) {
    JsonValue record;
    if (!readOwnProfileRecord(record, errorOut)) return false;
    constexpr const char* labelValue = "!no-unauthenticated";
    auto labels = record["labels"]["values"].asArray();
    labels.erase(std::remove_if(labels.begin(), labels.end(),
        [&](const JsonValue& label) { return label.str("val") == labelValue; }), labels.end());
    if (limited) {
        JsonValue label = JsonValue::makeObject();
        label["val"] = labelValue;
        labels.push_back(std::move(label));
    }
    record["$type"] = "app.bsky.actor.profile";
    if (labels.empty()) {
        record.asObjectMut().erase("labels");
    } else {
        record["labels"]["$type"] = "com.atproto.label.defs#selfLabels";
        record["labels"]["values"] = JsonValue(std::move(labels));
    }
    StrongRef ref;
    return putRecord("app.bsky.actor.profile", "self", record, ref, errorOut);
}

bool BlueskyClient::listAppPasswords(std::vector<std::string>& names, std::string& errorOut) {
    JsonValue result;
    if (!xrpcGet("com.atproto.server.listAppPasswords", {}, result, errorOut)) return false;
    names.clear();
    for (const auto& password : result["passwords"].asArray()) {
        auto name = password.str("name");
        if (!name.empty()) names.push_back(std::move(name));
    }
    return true;
}

bool BlueskyClient::createAppPassword(const std::string& name, bool allowMessages, std::string& password,
                                      std::string& errorOut) {
    JsonValue request = JsonValue::makeObject();
    request["name"] = name;
    request["privileged"] = allowMessages;
    JsonValue result;
    if (!xrpcPost("com.atproto.server.createAppPassword", request, result, errorOut)) return false;
    password = result.str("password");
    return !password.empty();
}

bool BlueskyClient::revokeAppPassword(const std::string& name, std::string& errorOut) {
    JsonValue request = JsonValue::makeObject();
    request["name"] = name;
    JsonValue result;
    return xrpcPost("com.atproto.server.revokeAppPassword", request, result, errorOut);
}

bool BlueskyClient::getNotificationPreferences(JsonValue& out, std::string& errorOut) {
    JsonValue result;
    if (!xrpcGet("app.bsky.notification.getPreferences", {}, result, errorOut)) return false;
    out = std::move(result["preferences"]);
    if (!out.isObject()) return false;
    JsonValue chat;
    std::string chatError;
    if (xrpcGet("chat.bsky.notification.getPreferences", {}, chat, chatError, true)) {
        const auto& prefs = static_cast<const JsonValue&>(chat)["preferences"];
        if (prefs["chat"].isObject()) out["directMessage"] = prefs["chat"];
        if (prefs["chatRequest"].isObject()) out["messageRequest"] = prefs["chatRequest"];
    }
    return true;
}

bool BlueskyClient::setNotificationPreference(const std::string& key, const JsonValue& pref,
                                             JsonValue& out, std::string& errorOut) {
    JsonValue request = JsonValue::makeObject();
    const bool chat = key == "directMessage" || key == "messageRequest";
    const std::string field = chat ? (key == "directMessage" ? "chat" : "chatRequest") : key;
    request[field] = pref;
    JsonValue result;
    const char* endpoint = chat ? "chat.bsky.notification.putPreferences" : "app.bsky.notification.putPreferencesV2";
    if (!xrpcPost(endpoint, request, result, errorOut, chat)) return false;
    out = std::move(result["preferences"][field]);
    return out.isObject();
}

// =========================================================================
// Preferences, Labelers & Reporting
// =========================================================================

bool BlueskyClient::getPreferences(UserPreferences& out, std::string& errorOut) {
    JsonValue res;
    if (!xrpcGet("app.bsky.actor.getPreferences", {}, res, errorOut)) return false;

    out = UserPreferences{};
    rawPreferencesArray_ = res["preferences"];
    rawPreferencesOwner_ = session_.did;
    if (!rawPreferencesArray_.isArray()) return true;

    for (const auto& pref : rawPreferencesArray_.asArray()) {
        std::string type = pref.str("$type");
        if (type == "app.bsky.actor.defs#adultContentPref") {
            out.adultContentEnabled = pref.boolean("enabled");
        } else if (type == "app.bsky.actor.defs#contentLabelPref") {
            ContentLabelPref lp;
            lp.labelerDid = pref.str("labelerDid");
            lp.label = pref.str("label");
            lp.visibility = pref.str("visibility", "warn");
            out.labelPrefs.push_back(std::move(lp));
        } else if (type == "app.bsky.actor.defs#savedFeedsPrefV2") {
            for (const auto& it : pref["items"].asArray()) {
                SavedFeedPref sf;
                sf.id = it.str("id");
                sf.type = it.str("type");
                sf.value = it.str("value");
                sf.pinned = it.boolean("pinned");
                out.savedFeeds.push_back(std::move(sf));
            }
        } else if (type == "app.bsky.actor.defs#mutedWordsPref") {
            for (const auto& it : pref["items"].asArray()) {
                MutedWord mw;
                mw.id = it.str("id");
                mw.value = it.str("value");
                mw.expiresAt = it.str("expiresAt");
                mw.excludeFollowing = (it.str("actorTarget") == "exclude-following");
                mw.targetContent = false;
                mw.targetTag = false;
                for (const auto& t : it["targets"].asArray()) {
                    if (t.asString() == "content") mw.targetContent = true;
                    if (t.asString() == "tag") mw.targetTag = true;
                }
                if (!mw.targetContent && !mw.targetTag) mw.targetContent = true;
                out.mutedWords.push_back(std::move(mw));
            }
        } else if (type == "app.bsky.actor.defs#feedViewPref" && pref.str("feed") == "home") {
            out.hideReplies = pref.boolean("hideReplies");
            out.hideRepliesByUnfollowed = pref.boolean("hideRepliesByUnfollowed");
            out.hideReposts = pref.boolean("hideReposts");
            out.hideQuotePosts = pref.boolean("hideQuotePosts");
        } else if (type == "app.bsky.actor.defs#threadViewPref") {
            out.threadSort = pref.str("sort", "top");
            out.prioritizeFollowedUsers = pref.boolean("prioritizeFollowedUsers", true);
        } else if (type == "app.bsky.actor.defs#hiddenPostsPref") {
            for (const auto& u : pref["items"].asArray()) {
                if (u.isString()) out.hiddenPosts.push_back(u.asString());
            }
        } else if (type == "app.bsky.actor.defs#labelersPref") {
            for (const auto& l : pref["labelers"].asArray()) {
                if (!l.str("did").empty()) out.subscribedLabelers.push_back(l.str("did"));
            }
        }
    }
    return true;
}

bool BlueskyClient::putPreferences(const UserPreferences& prefs, std::string& errorOut) {
    if (session_.did.empty() || rawPreferencesOwner_ != session_.did) {
        errorOut = "Load your Bluesky preferences before changing them";
        return false;
    }
    JsonValue arr = JsonValue::makeArray();

    // Preserve unknown pref entries from server
    if (rawPreferencesArray_.isArray()) {
        for (const auto& p : rawPreferencesArray_.asArray()) {
            std::string t = p.str("$type");
            if (t == "app.bsky.actor.defs#adultContentPref" ||
                t == "app.bsky.actor.defs#contentLabelPref" ||
                t == "app.bsky.actor.defs#savedFeedsPrefV2" ||
                t == "app.bsky.actor.defs#mutedWordsPref" ||
                (t == "app.bsky.actor.defs#feedViewPref" && p.str("feed") == "home") ||
                t == "app.bsky.actor.defs#threadViewPref" ||
                t == "app.bsky.actor.defs#hiddenPostsPref") {
                continue;
            }
            arr.push(p);
        }
    }

    // Adult content pref
    {
        JsonValue p = JsonValue::makeObject();
        p["$type"] = "app.bsky.actor.defs#adultContentPref";
        p["enabled"] = prefs.adultContentEnabled;
        arr.push(std::move(p));
    }

    // Content label prefs
    for (const auto& lp : prefs.labelPrefs) {
        JsonValue p = JsonValue::makeObject();
        p["$type"] = "app.bsky.actor.defs#contentLabelPref";
        if (!lp.labelerDid.empty()) p["labelerDid"] = lp.labelerDid;
        p["label"] = lp.label;
        p["visibility"] = lp.visibility;
        arr.push(std::move(p));
    }

    // Saved feeds V2
    if (!prefs.savedFeeds.empty()) {
        JsonValue p = JsonValue::makeObject();
        p["$type"] = "app.bsky.actor.defs#savedFeedsPrefV2";
        JsonValue items = JsonValue::makeArray();
        for (const auto& sf : prefs.savedFeeds) {
            JsonValue it = JsonValue::makeObject();
            it["id"] = sf.id.empty() ? sf.value : sf.id;
            it["type"] = sf.type;
            it["value"] = sf.value;
            it["pinned"] = sf.pinned;
            items.push(std::move(it));
        }
        p["items"] = std::move(items);
        arr.push(std::move(p));
    }

    // Muted words
    {
        JsonValue p = JsonValue::makeObject();
        p["$type"] = "app.bsky.actor.defs#mutedWordsPref";
        JsonValue items = JsonValue::makeArray();
        for (const auto& mw : prefs.mutedWords) {
            JsonValue it = JsonValue::makeObject();
            if (!mw.id.empty()) it["id"] = mw.id;
            it["value"] = mw.value;
            it["actorTarget"] = mw.excludeFollowing ? "exclude-following" : "all";
            if (!mw.expiresAt.empty()) it["expiresAt"] = mw.expiresAt;
            JsonValue targets = JsonValue::makeArray();
            if (mw.targetContent) targets.push("content");
            if (mw.targetTag) targets.push("tag");
            it["targets"] = std::move(targets);
            items.push(std::move(it));
        }
        p["items"] = std::move(items);
        arr.push(std::move(p));
    }

    // Preserve fields other Bluesky clients added to the same preference objects.
    auto existingPref = [&](const std::string& type, bool homeOnly = false) {
        for (const auto& p : rawPreferencesArray_.asArray()) {
            if (p.str("$type") == type && (!homeOnly || p.str("feed") == "home")) return p;
        }
        return JsonValue::makeObject();
    };

    // Home feed view pref
    {
        JsonValue p = existingPref("app.bsky.actor.defs#feedViewPref", true);
        p["$type"] = "app.bsky.actor.defs#feedViewPref";
        p["feed"] = "home";
        p["hideReplies"] = prefs.hideReplies;
        p["hideRepliesByUnfollowed"] = prefs.hideRepliesByUnfollowed;
        p["hideReposts"] = prefs.hideReposts;
        p["hideQuotePosts"] = prefs.hideQuotePosts;
        arr.push(std::move(p));
    }

    // Thread view pref
    {
        JsonValue p = existingPref("app.bsky.actor.defs#threadViewPref");
        p["$type"] = "app.bsky.actor.defs#threadViewPref";
        p["sort"] = prefs.threadSort;
        p["prioritizeFollowedUsers"] = prefs.prioritizeFollowedUsers;
        arr.push(std::move(p));
    }

    // Hidden posts
    if (!prefs.hiddenPosts.empty()) {
        JsonValue p = JsonValue::makeObject();
        p["$type"] = "app.bsky.actor.defs#hiddenPostsPref";
        JsonValue items = JsonValue::makeArray();
        for (const auto& u : prefs.hiddenPosts) items.push(u);
        p["items"] = std::move(items);
        arr.push(std::move(p));
    }

    JsonValue body = JsonValue::makeObject();
    body["preferences"] = arr;
    JsonValue res;
    if (!xrpcPost("app.bsky.actor.putPreferences", body, res, errorOut)) return false;
    rawPreferencesArray_ = std::move(arr);
    return true;
}

bool BlueskyClient::getLabelers(const std::vector<std::string>& dids, std::vector<LabelerService>& out, std::string& errorOut) {
    out.clear();
    if (dids.empty()) return true;
    std::vector<std::pair<std::string, std::string>> params;
    for (const auto& d : dids) params.emplace_back("dids", d);
    JsonValue res;
    if (!xrpcGet("app.bsky.labeler.getServices", params, res, errorOut)) return false;
    for (const auto& v : res["views"].asArray()) {
        LabelerService ls;
        ls.uri = v.str("uri");
        ls.creator = parseActor(v["creator"]);
        ls.did = ls.creator.did;
        ls.likeCount = v.integer("likeCount");
        ls.subscribed = true;
        out.push_back(std::move(ls));
    }
    return true;
}

bool BlueskyClient::createReport(const std::string& reasonType,
                                 const std::string& reasonText,
                                 const std::string& subjectDid,
                                 const StrongRef& subjectPost,
                                 std::string& errorOut) {
    JsonValue body = JsonValue::makeObject();
    body["reasonType"] = reasonType; // e.g. "com.atproto.moderation.defs#reasonSpam"
    if (!reasonText.empty()) body["reason"] = reasonText;

    JsonValue sub = JsonValue::makeObject();
    if (!subjectPost.empty()) {
        sub["$type"] = "com.atproto.repo.strongRef";
        sub["uri"] = subjectPost.uri;
        sub["cid"] = subjectPost.cid;
    } else {
        sub["$type"] = "com.atproto.admin.defs#repoRef";
        sub["did"] = subjectDid;
    }
    body["subject"] = std::move(sub);
    JsonValue res;
    return xrpcPost("com.atproto.moderation.createReport", body, res, errorOut);
}

} // namespace moonsky
