#include "ui/app.hpp"
#include "core/json.hpp"
#include "core/storage.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#ifdef __3DS__
#include <3ds.h>
#endif

namespace moonsky {

MoonskyApp::MoonskyApp()
    : imageCache_(imageWorker_, 128) {}

MoonskyApp::~MoonskyApp() {
    shutdown();
}

bool MoonskyApp::init() {
#ifdef __3DS__
    APT_CheckNew3DS(&isNew3ds_);
    if (isNew3ds_) {
        osSetSpeedupEnable(true);
    }
#endif
    Storage::ensureDirectories();
    HttpClient::globalInit();

    if (!renderer_.init()) return false;
    worker_.start(128 * 1024);
    imageWorker_.start(128 * 1024);

    client_.setOnSessionUpdated([this](const Session& updated) {
        worker_.postToMain([this, updated]() {
            if (uiSession_.did != updated.did) return;
            uiSession_ = updated;
            rememberSession(updated);
        });
    });

    loadLocalState();
    applyTheme();
    lastFrameMs_ = monotonicMs();

    // Auto-resume last active session if saved on SD card
    bool resumed = false;
    for (size_t i = 0; i < accounts_.size(); ++i) {
        if (accounts_[i].active && accounts_[i].isValid()) {
            uiSession_ = accounts_[i];
            client_.setSession(accounts_[i]);
            onLoginSuccess(accounts_[i]);
            resumed = true;
            break;
        }
    }
    if (!resumed) {
        resetToScreen(AppScreen::Login);
    }

    // Silently check GitHub Releases for app updates in the background
    checkForAppUpdate(true);
    return true;
}

void MoonskyApp::shutdown() {
    videoPlayer_.close();
    imageWorker_.stop();
    worker_.stop();
    imageCache_.clearGpuCache();
    renderer_.shutdown();
    HttpClient::globalCleanup();
}

// =========================================================================
// Navigation Stack & Theme
// =========================================================================

void MoonskyApp::pushScreen(AppScreen s) {
    screenStack_.push_back(s);
    if (s == AppScreen::Settings) openSettingsPage(SettingsPage::Main);
    topShowcaseScroll_ = 0.0f;
    topShowcaseMaxScroll_ = 0.0f;
    screenSlide_.snap(36.0f);
    screenSlide_.setTarget(0.0f);
    modalSlide_.snap(220.0f);
    modalSlide_.setTarget(0.0f);
}

void MoonskyApp::popScreen() {
    if (screenStack_.size() > 1) {
        AppScreen popped = screenStack_.back();
        screenStack_.pop_back();
        topShowcaseScroll_ = 0.0f;
        topShowcaseMaxScroll_ = 0.0f;
        if (popped == AppScreen::VideoPlayer) {
            videoPlayer_.close();
        }
        screenSlide_.snap(-24.0f);
        screenSlide_.setTarget(0.0f);
        if (popped == AppScreen::UserProfile && currentScreen() == AppScreen::MainTabs &&
            activeTab_ == MainTab::Profile) {
            viewingOwnProfile_ = true;
            viewedProfile_ = myProfile_;
            fetchProfileContent(false);
        }
    }
}

void MoonskyApp::resetToScreen(AppScreen s) {
    videoPlayer_.close();
    screenStack_.clear();
    screenStack_.push_back(s);
    screenSlide_.snap(28.0f);
    screenSlide_.setTarget(0.0f);
}

void MoonskyApp::applyTheme() {
    theme_ = M3ETheme::build(settings_.themeMode, settings_.accent);
    M3EMotion::setScheme(settings_.motionScheme);
    renderer_.setWideMode(settings_.wideTopScreen);
    renderer_.setLargePostText(settings_.largePostText);
    renderer_.setLargerAltBadges(settings_.largerAltBadges);
    imageCache_.setAnimateGifs(settings_.animateGifs);
}

// =========================================================================
// SD Card Persistence (Accounts, Settings, Drafts)
// =========================================================================

void MoonskyApp::loadLocalState() {
    // 1) Settings
    JsonValue sj;
    if (Storage::loadJson(Storage::settingsPath(), sj)) {
        settings_.themeMode = static_cast<ThemeMode>(std::max<int64_t>(0, std::min<int64_t>(2, sj.integer("themeMode", 0))));
        settings_.accent = static_cast<BlueAccent>(std::max<int64_t>(0, std::min<int64_t>(3, sj.integer("accent", 0))));
        settings_.motionScheme = static_cast<MotionScheme>(std::max<int64_t>(0, std::min<int64_t>(2, sj.integer("motionScheme", 0))));
        settings_.wideTopScreen = sj.boolean("wideTopScreen", true);
        settings_.showAdultContentWarnings = sj.boolean("showAdultContentWarnings", true);
        settings_.showExternalPreviews = sj.boolean("showExternalPreviews", true);
        settings_.showTrendingTopics = sj.boolean("showTrendingTopics", true);
        settings_.showNotificationBadges = sj.boolean("showNotificationBadges", true);
        settings_.postLanguage = sj.str("postLanguage", "en");
        settings_.contentLanguage = sj.str("contentLanguage");
        settings_.largePostText = sj.boolean("largePostText");
        settings_.largerAltBadges = sj.boolean("largerAltBadges");
        settings_.requireAltText = sj.boolean("requireAltText");
        settings_.animateGifs = sj.boolean("animateGifs", true);
        settings_.threadTreeView = sj.boolean("threadTreeView", true);
    }

    // 2) Saved multi-accounts
    JsonValue aj;
    if (Storage::loadJson(Storage::accountsPath(), aj) && aj["accounts"].isArray()) {
        accounts_.clear();
        for (const auto& item : aj["accounts"].asArray()) {
            Session s;
            s.pdsUrl = item.str("pdsUrl", "https://bsky.social");
            s.did = item.str("did");
            s.handle = item.str("handle");
            s.email = item.str("email");
            s.accessJwt = item.str("accessJwt");
            s.refreshJwt = item.str("refreshJwt");
            s.displayName = item.str("displayName");
            s.avatarUrl = item.str("avatarUrl");
            s.active = item.boolean("active");
            s.allowInsecureTls = item.boolean("allowInsecureTls");
            if (s.isValid()) accounts_.push_back(std::move(s));
        }
    }

    // 3) Saved post drafts
    JsonValue dj;
    if (Storage::loadJson(Storage::draftsPath(), dj) && dj["drafts"].isArray()) {
        savedDrafts_.clear();
        for (const auto& d : dj["drafts"].asArray()) {
            ComposeDraft cd;
            cd.id = d.str("id");
            cd.updatedAt = d.str("updatedAt");
            if (d["langs"].isArray()) {
                cd.langs.clear();
                for (const auto& lang : d["langs"].asArray()) {
                    if (lang.isString()) cd.langs.push_back(lang.asString());
                }
            }
            for (const auto& t : d["texts"].asArray()) {
                if (t.isString()) cd.threadTexts.push_back(t.asString());
            }
            if (!cd.threadTexts.empty()) savedDrafts_.push_back(std::move(cd));
        }
    }
}

void MoonskyApp::saveAccounts() {
    JsonValue root = JsonValue::makeObject();
    JsonValue arr = JsonValue::makeArray();
    for (const auto& s : accounts_) {
        JsonValue item = JsonValue::makeObject();
        item["pdsUrl"] = s.pdsUrl;
        item["did"] = s.did;
        item["handle"] = s.handle;
        item["email"] = s.email;
        item["accessJwt"] = s.accessJwt;
        item["refreshJwt"] = s.refreshJwt;
        item["displayName"] = s.displayName;
        item["avatarUrl"] = s.avatarUrl;
        item["active"] = s.active;
        item["allowInsecureTls"] = s.allowInsecureTls;
        arr.push(std::move(item));
    }
    root["accounts"] = std::move(arr);
    Storage::saveJson(Storage::accountsPath(), root);
}

void MoonskyApp::saveSettings() {
    JsonValue root = JsonValue::makeObject();
    root["themeMode"] = static_cast<int>(settings_.themeMode);
    root["accent"] = static_cast<int>(settings_.accent);
    root["motionScheme"] = static_cast<int>(settings_.motionScheme);
    root["wideTopScreen"] = settings_.wideTopScreen;
    root["showAdultContentWarnings"] = settings_.showAdultContentWarnings;
    root["showExternalPreviews"] = settings_.showExternalPreviews;
    root["showTrendingTopics"] = settings_.showTrendingTopics;
    root["showNotificationBadges"] = settings_.showNotificationBadges;
    root["postLanguage"] = settings_.postLanguage;
    root["contentLanguage"] = settings_.contentLanguage;
    root["largePostText"] = settings_.largePostText;
    root["largerAltBadges"] = settings_.largerAltBadges;
    root["requireAltText"] = settings_.requireAltText;
    root["animateGifs"] = settings_.animateGifs;
    root["threadTreeView"] = settings_.threadTreeView;
    Storage::saveJson(Storage::settingsPath(), root);
}

void MoonskyApp::saveDrafts() {
    JsonValue root = JsonValue::makeObject();
    JsonValue arr = JsonValue::makeArray();
    for (const auto& d : savedDrafts_) {
        JsonValue item = JsonValue::makeObject();
        item["id"] = d.id;
        item["updatedAt"] = d.updatedAt;
        JsonValue texts = JsonValue::makeArray();
        for (const auto& t : d.threadTexts) texts.push(t);
        item["texts"] = std::move(texts);
        JsonValue languages = JsonValue::makeArray();
        for (const auto& lang : d.langs) languages.push(lang);
        item["langs"] = std::move(languages);
        arr.push(std::move(item));
    }
    root["drafts"] = std::move(arr);
    Storage::saveJson(Storage::draftsPath(), root);
}

// =========================================================================
// Auth & Session Management
// =========================================================================

void MoonskyApp::rebuildHomeFeeds() {
    homeFeeds_.clear();
    homeFeeds_.push_back(FeedTabEntry{"following", "Following", "timeline", "following"});

    std::vector<std::string> feedUris;
    for (const auto& sf : userPrefs_.savedFeeds) {
        if (!sf.pinned) continue;
        if (sf.type == "feed") {
            feedUris.push_back(sf.value);
            std::string shortName = "Feed";
            auto parts = BlueskyClient::parseAtUri(sf.value);
            if (parts.valid()) shortName = parts.rkey;
            homeFeeds_.push_back(FeedTabEntry{sf.id, shortName, "feed", sf.value});
        } else if (sf.type == "list") {
            auto parts = BlueskyClient::parseAtUri(sf.value);
            homeFeeds_.push_back(FeedTabEntry{sf.id, parts.valid() ? ("List:" + parts.rkey) : "List", "list", sf.value});
        }
    }

    // Default Discover feed if user hasn't pinned custom feeds yet
    if (homeFeeds_.size() == 1) {
        homeFeeds_.push_back(FeedTabEntry{
            "whats-hot", "Discover", "feed",
            "at://did:plc:z72i7hdynmk6r22z27h6tvur/app.bsky.feed.generator/whats-hot"
        });
    }

    if (activeHomeFeedIdx_ >= static_cast<int>(homeFeeds_.size())) activeHomeFeedIdx_ = 0;

    // Resolve pretty display names for pinned feed generators in background
    if (!feedUris.empty()) {
        worker_.enqueue([this, feedUris]() {
            std::vector<FeedGenerator> gens;
            std::string err;
            if (client_.getFeedGenerators(feedUris, gens, err)) {
                worker_.postToMain([this, gens = std::move(gens)]() {
                    for (auto& hf : homeFeeds_) {
                        for (const auto& g : gens) {
                            if (g.uri == hf.uri && !g.displayName.empty()) {
                                hf.label = g.displayName;
                            }
                        }
                    }
                });
            }
        });
    }
}

void MoonskyApp::onLoginSuccess(const Session& s) {
    uiSession_ = s;
    userPrefs_ = {};
    userPreferencesReady_ = false;
    activeHomeFeedIdx_ = 0;
    clearHomePosts();
    homeCursor_.clear();
    notifications_.clear();
    convos_.clear();
    bookmarks_.clear();
    unreadNotifCount_ = unreadChatCount_ = 0;
    notificationPrefs_ = {};
    notificationPrefsBusy_ = false;
    chatPrivacy_.clear();
    activityPrivacy_.clear();
    loggedOutLimit_.reset();
    appPasswordNames_.clear();
    newAppPassword_.clear();
    privacyPrefsBusy_ = false;
    appPasswordsBusy_ = false;
    activeTab_ = MainTab::Home;
    navIndicator_.snap(0.0f);
    resetToScreen(AppScreen::MainTabs);
    rebuildHomeFeeds();

    snackbar_.show("Welcome, @" + s.handle + "!");
    fetchUserPreferences();
    fetchHomeFeed(false);
    // Load the profile when its tab is opened.
    myProfile_ = {};
    profilePosts_.clear();
    ++profileRequestGen_;
    pollUnreadCounts();
}

void MoonskyApp::rememberSession(const Session& session) {
    if (!session.isValid()) return;
    for (auto& account : accounts_) account.active = false;
    auto account = std::find_if(accounts_.begin(), accounts_.end(),
        [&](const Session& existing) { return existing.did == session.did; });
    Session active = session;
    active.active = true;
    if (account == accounts_.end()) accounts_.push_back(std::move(active));
    else *account = std::move(active);
    saveAccounts();
}

void MoonskyApp::performLogin() {
    if (loginIdent_.empty() || loginPass_.empty()) {
        snackbar_.show("Enter your email/handle and password", true);
        return;
    }
    loading_ = true;
    std::string pds = loginPds_;
    std::string ident = loginIdent_;
    std::string pass = loginPass_;
    std::string tok = login2fa_;
    bool insecure = loginInsecureTls_;

    worker_.enqueue([this, pds, ident, pass, tok, insecure]() {
        std::string err;
        bool ok = client_.login(pds, ident, pass, insecure, err, tok);
        Session s = client_.session();
        worker_.postToMain([this, ok, s, err]() {
            loading_ = false;
            if (ok) {
                loginPass_.clear();
                login2fa_.clear();
                rememberSession(s);
                onLoginSuccess(s);
            } else if (err.find("AuthFactorTokenRequired") != std::string::npos) {
                // Automatically advance to dedicated 2FA verification page!
                login2fa_.clear();
                if (currentScreen() != AppScreen::LoginTwoFactor) {
                    pushScreen(AppScreen::LoginTwoFactor);
                }
                snackbar_.show("Check your email for a 2FA sign-in code");
            } else {
                snackbar_.show(err.empty() ? "Login failed" : err, true, 4.5f);
            }
        });
    });
}

void MoonskyApp::switchAccount(size_t idx) {
    if (idx >= accounts_.size()) return;
    for (size_t i = 0; i < accounts_.size(); ++i) accounts_[i].active = (i == idx);
    saveAccounts();
    Session session = accounts_[idx];
    worker_.enqueue([this, session] { client_.setSession(session); });
    onLoginSuccess(session);
}

void MoonskyApp::signOutCurrent() {
    std::string curDid = uiSession_.did;
    worker_.enqueue([this]() { client_.logout(); });
    uiSession_ = Session{};
    accounts_.erase(std::remove_if(accounts_.begin(), accounts_.end(),
                    [&](const Session& s) { return s.did == curDid; }),
                    accounts_.end());
    saveAccounts();
    clearHomePosts();
    homeCursor_.clear();
    homeLoading_ = false;
    ++feedRequestGen_;
    notifications_.clear();
    convos_.clear();
    bookmarks_.clear();
    resetToScreen(AppScreen::Login);
    snackbar_.show("Signed out");
}

// =========================================================================
// Async Bluesky API Fetches
// =========================================================================

void MoonskyApp::fetchUserPreferences() {
    auto did = uiSession_.did;
    worker_.enqueue([this, did]() {
        if (client_.session().did != did) return;
        UserPreferences p;
        std::string err;
        if (client_.getPreferences(p, err)) {
            worker_.postToMain([this, did, p = std::move(p)]() mutable {
                if (uiSession_.did != did) return;
                userPrefs_ = std::move(p);
                userPreferencesReady_ = true;
                rebuildHomeFeeds();
            });
        }
    });
}

void MoonskyApp::pushUserPreferences() {
    UserPreferences copy = userPrefs_;
    auto did = uiSession_.did;
    worker_.enqueue([this, copy, did]() {
        if (client_.session().did != did) return;
        std::string err;
        bool ok = client_.putPreferences(copy, err);
        worker_.postToMain([this, ok, err]() {
            if (!ok) snackbar_.show("Sync prefs failed: " + err, true);
        });
    });
}

void MoonskyApp::fetchHomeFeed(bool append) {
    if (homeFeeds_.empty()) rebuildHomeFeeds();
    if (activeHomeFeedIdx_ < 0 || activeHomeFeedIdx_ >= static_cast<int>(homeFeeds_.size())) {
        activeHomeFeedIdx_ = 0;
    }
    const auto feed = homeFeeds_[activeHomeFeedIdx_];
    if (append && (homeLoading_ || homeCursor_.empty() || homeCursorFeedId_ != feed.id)) return;
    if (homeCursorFeedId_ != feed.id) homeCursor_.clear();
    std::string cursor = append ? homeCursor_ : "";
    homeLoading_ = true;
    uint32_t gen = ++feedRequestGen_;

    worker_.enqueue([this, feed, cursor, append, gen]() {
        if (gen != feedRequestGen_.load()) return;
        PagedPosts res;
        if (feed.type == "timeline") {
            res = client_.getTimeline(cursor, 25);
        } else if (feed.type == "list") {
            res = client_.getListFeed(feed.uri, cursor, 25);
        } else {
            res = client_.getFeed(feed.uri, cursor, 25);
        }
        worker_.postToMain([this, res = std::move(res), feedId = feed.id, append, gen]() mutable {
            if (gen != feedRequestGen_.load()) return;
            homeLoading_ = false;
            if (!res.ok()) {
                snackbar_.show(res.error, true);
                return;
            }
            if (!append) {
                clearHomePosts();
                homeSelectedIdx_ = 0;
                homeScroll_.scrollTo(0.0f, true);
                topShowcaseScroll_ = 0.0f;
            }
            for (auto& p : res.posts) {
                if (!shouldFilterPost(p)) {
                    homePosts_.push_back(std::move(p));
                }
            }
            extendHomePostLayout();
            homeCursor_ = res.cursor;
            homeCursorFeedId_ = std::move(feedId);
        });
    });
}

void MoonskyApp::fetchTrendsAndExplore() {
    loading_ = true;
    bool showTrending = settings_.showTrendingTopics;
    worker_.enqueue([this, showTrending]() {
        std::vector<TrendItem> tr;
        std::string err1, err2, cur;
        if (showTrending) client_.getTrends(tr, err1, 15);
        std::vector<FeedGenerator> fgs;
        client_.getSuggestedFeeds(fgs, cur, err2, "", 20);
        auto sugActors = client_.getSuggestions("", 20);

        worker_.postToMain([this, tr = std::move(tr), fgs = std::move(fgs),
                            sugActors = std::move(sugActors)]() mutable {
            loading_ = false;
            if (settings_.showTrendingTopics) trends_ = std::move(tr);
            suggestedFeeds_ = std::move(fgs);
            suggestedActors_ = std::move(sugActors.actors);
        });
    });
}

void MoonskyApp::performSearch(bool append) {
    if (searchQuery_.empty()) return;
    loading_ = true;
    std::string q = searchQuery_;
    std::string sort = searchSort_;
    std::string cur = append ? searchPostsCursor_ : "";
    uint32_t gen = ++searchRequestGen_;

    worker_.enqueue([this, q, sort, cur, append, gen]() {
        auto posts = client_.searchPosts(q, sort, cur, 25);
        PagedActors actors;
        if (!append) actors = client_.searchActors(q, "", 20);
        worker_.postToMain([this, posts = std::move(posts), actors = std::move(actors), append, gen]() mutable {
            if (gen != searchRequestGen_) return;
            loading_ = false;
            if (!posts.ok()) {
                snackbar_.show(posts.error, true);
                return;
            }
            if (!append) {
                searchPosts_.clear();
                searchActors_ = std::move(actors.actors);
                exploreSelectedIdx_ = 0;
                exploreScroll_.scrollTo(0.0f, true);
            }
            for (auto& p : posts.posts) searchPosts_.push_back(std::move(p));
            searchPostsCursor_ = posts.cursor;
        });
    });
}

void MoonskyApp::fetchConvos() {
    loading_ = true;
    std::string status = (chatSubTab_ == 1) ? "request" : "accepted";
    worker_.enqueue([this, status]() {
        std::vector<ChatConvo> list;
        std::string cur, err;
        bool ok = client_.listConvos(list, cur, err, status, "", 25);
        worker_.postToMain([this, ok, list = std::move(list), err]() mutable {
            loading_ = false;
            if (!ok) {
                snackbar_.show("Chat: " + err, true, 4.0f);
                return;
            }
            convos_ = std::move(list);
            int unread = 0;
            for (const auto& c : convos_) unread += static_cast<int>(c.unreadCount);
            unreadChatCount_ = unread;
            if (chatSelectedIdx_ >= static_cast<int>(convos_.size())) chatSelectedIdx_ = 0;
        });
    });
}

void MoonskyApp::openChatWithActor(const std::string& did) {
    if (did.empty()) return;
    loading_ = true;
    worker_.enqueue([this, did]() {
        ChatConvo c;
        std::string err;
        bool ok = client_.getConvoForMembers({client_.session().did, did}, c, err);
        worker_.postToMain([this, ok, c = std::move(c), err]() mutable {
            loading_ = false;
            if (!ok) {
                snackbar_.show("Cannot open DM: " + err, true);
                return;
            }
            activeConvo_ = std::move(c);
            activeMessages_.clear();
            pushScreen(AppScreen::ChatRoom);
            fetchConvoMessages(activeConvo_.id);
        });
    });
}

void MoonskyApp::fetchConvoMessages(const std::string& convoId) {
    loading_ = true;
    worker_.enqueue([this, convoId]() {
        std::vector<ChatMessage> msgs;
        std::string cur, err;
        bool ok = client_.getMessages(convoId, msgs, cur, err, "", 40);
        if (ok && !msgs.empty()) {
            std::string rerr;
            client_.updateConvoRead(convoId, msgs.front().id, rerr);
        }
        worker_.postToMain([this, ok, msgs = std::move(msgs), err]() mutable {
            loading_ = false;
            if (!ok) {
                snackbar_.show(err, true);
                return;
            }
            // Reverse so oldest is top, newest is bottom
            std::reverse(msgs.begin(), msgs.end());
            activeMessages_ = std::move(msgs);
            msgSelectedIdx_ = activeMessages_.empty() ? 0 : static_cast<int>(activeMessages_.size()) - 1;
            chatMsgScroll_.scrollTo(99999.0f, true);
        });
    });
}

void MoonskyApp::sendChatMessage(const std::string& text) {
    if (text.empty() || activeConvo_.id.empty()) return;
    loading_ = true;
    std::string cid = activeConvo_.id;
    worker_.enqueue([this, cid, text]() {
        ChatMessage sent;
        std::string err;
        bool ok = client_.sendMessage(cid, text, sent, err);
        worker_.postToMain([this, ok, sent = std::move(sent), err]() mutable {
            loading_ = false;
            if (!ok) {
                snackbar_.show("Send failed: " + err, true);
                return;
            }
            activeMessages_.push_back(std::move(sent));
            msgSelectedIdx_ = static_cast<int>(activeMessages_.size()) - 1;
            chatMsgScroll_.scrollTo(99999.0f, false);
        });
    });
}

void MoonskyApp::fetchNotifications(bool append) {
    loading_ = true;
    std::string cur = append ? notifCursor_ : "";
    std::vector<std::string> reasons;
    if (notifSubTab_ == 1) reasons = {"mention", "reply", "quote"};
    else if (notifSubTab_ == 2) reasons = {"follow"};
    else if (notifSubTab_ == 3) reasons = {"like", "repost"};

    worker_.enqueue([this, cur, reasons, append]() {
        auto res = client_.listNotifications(cur, 30, false, reasons);
        worker_.postToMain([this, res = std::move(res), append]() mutable {
            loading_ = false;
            if (!res.ok()) {
                snackbar_.show(res.error, true);
                return;
            }
            if (!append) {
                notifications_.clear();
                notifSelectedIdx_ = 0;
                notifScroll_.scrollTo(0.0f, true);
            }
            for (auto& n : res.notifications) notifications_.push_back(std::move(n));
            notifCursor_ = res.cursor;
        });
    });
}

void MoonskyApp::markNotificationsRead() {
    worker_.enqueue([this]() {
        std::string err;
        bool ok = client_.updateNotificationsSeen(err);
        worker_.postToMain([this, ok]() {
            if (ok) {
                unreadNotifCount_ = 0;
                for (auto& n : notifications_) n.isRead = true;
                snackbar_.show("Notifications marked read");
            }
        });
    });
}

void MoonskyApp::fetchProfile(const std::string& actor, bool isOwn) {
    loading_ = true;
    viewingOwnProfile_ = isOwn;
    worker_.enqueue([this, actor, isOwn]() {
        ActorProfile prof;
        std::string err;
        bool ok = client_.getProfile(actor, prof, err);
        worker_.postToMain([this, ok, prof = std::move(prof), isOwn, err]() mutable {
            loading_ = false;
            if (!ok) {
                snackbar_.show("Profile: " + err, true);
                return;
            }
            if (isOwn) {
                myProfile_ = prof;
                viewedProfile_ = prof;
            } else {
                viewedProfile_ = prof;
            }
            fetchProfileContent(false);
        });
    });
}

void MoonskyApp::fetchProfileContent(bool append) {
    std::string actor = viewingOwnProfile_ ? uiSession_.did : viewedProfile_.did;
    if (actor.empty()) return;
    int tab = profileSubTab_;
    std::string cur = append ? profileCursor_ : "";
    loading_ = true;
    uint32_t gen = ++profileRequestGen_;

    worker_.enqueue([this, actor, tab, cur, append, gen]() {
        if (tab <= 4) {
            PagedPosts res;
            if (tab == 0) res = client_.getAuthorFeed(actor, "posts_no_replies", cur, 25);
            else if (tab == 1) res = client_.getAuthorFeed(actor, "posts_with_replies", cur, 25);
            else if (tab == 2) res = client_.getAuthorFeed(actor, "posts_with_media", cur, 25);
            else if (tab == 3) res = client_.getAuthorFeed(actor, "posts_with_video", cur, 25);
            else res = client_.getActorLikes(actor, cur, 25);

            worker_.postToMain([this, res = std::move(res), append, gen]() mutable {
                if (gen != profileRequestGen_) return;
                loading_ = false;
                if (!append) {
                    profilePosts_.clear();
                    profileSelectedIdx_ = 0;
                    profileScroll_.scrollTo(0.0f, true);
                }
                for (auto& p : res.posts) profilePosts_.push_back(std::move(p));
                profileCursor_ = res.cursor;
            });
        } else if (tab == 5) {
            std::vector<FeedGenerator> fgs;
            std::string err;
            client_.getActorFeeds(actor, fgs, err, 25);
            worker_.postToMain([this, fgs = std::move(fgs), gen]() mutable {
                if (gen != profileRequestGen_) return;
                loading_ = false;
                profileFeeds_ = std::move(fgs);
                profileSelectedIdx_ = 0;
            });
        } else if (tab == 6) {
            std::vector<GraphList> lists;
            std::string err;
            client_.getLists(actor, lists, err, 25);
            worker_.postToMain([this, lists = std::move(lists), gen]() mutable {
                if (gen != profileRequestGen_) return;
                loading_ = false;
                profileLists_ = std::move(lists);
                profileSelectedIdx_ = 0;
            });
        } else {
            std::vector<StarterPack> sps;
            std::string err;
            client_.getActorStarterPacks(actor, sps, err, 20);
            worker_.postToMain([this, sps = std::move(sps), gen]() mutable {
                if (gen != profileRequestGen_) return;
                loading_ = false;
                profileStarterPacks_ = std::move(sps);
                profileSelectedIdx_ = 0;
            });
        }
    });
}

void MoonskyApp::openThread(const std::string& uri) {
    if (uri.empty()) return;
    threadUri_ = uri;
    threadItems_.clear();
    threadSelectedIdx_ = 0;
    threadScroll_.scrollTo(0.0f, true);
    topShowcaseScroll_ = 0.0f;
    pushScreen(AppScreen::Thread);
    loading_ = true;

    std::string sort = userPrefs_.threadSort;
    bool prioritizeFollowing = userPrefs_.prioritizeFollowedUsers;
    worker_.enqueue([this, uri, sort, prioritizeFollowing]() {
        std::vector<ThreadItem> items;
        std::string err;
        bool ok = client_.getPostThread(uri, items, err, 6, sort, prioritizeFollowing);
        worker_.postToMain([this, uri, ok, items = std::move(items), err]() mutable {
            if (threadUri_ != uri) return;
            loading_ = false;
            if (!ok) {
                snackbar_.show(err, true);
                return;
            }
            threadItems_ = std::move(items);
            // Focus the focal post automatically
            for (size_t i = 0; i < threadItems_.size(); ++i) {
                if (threadItems_[i].isFocal) {
                    threadSelectedIdx_ = static_cast<int>(i);
                    break;
                }
            }
        });
    });
}

void MoonskyApp::fetchBookmarks(bool append) {
    loading_ = true;
    std::string cur = append ? bookmarksCursor_ : "";
    worker_.enqueue([this, cur, append]() {
        auto res = client_.getBookmarks(cur, 25);
        worker_.postToMain([this, res = std::move(res), append]() mutable {
            loading_ = false;
            if (!res.ok()) {
                snackbar_.show(res.error, true);
                return;
            }
            if (!append) {
                bookmarks_.clear();
                bookmarksSelectedIdx_ = 0;
                bookmarksScroll_.scrollTo(0.0f, true);
            }
            for (auto& p : res.posts) bookmarks_.push_back(std::move(p));
            bookmarksCursor_ = res.cursor;
        });
    });
}

void MoonskyApp::fetchMyLists() {
    loading_ = true;
    std::string me = uiSession_.did;
    worker_.enqueue([this, me]() {
        std::vector<GraphList> lists;
        std::string err;
        bool ok = client_.getLists(me, lists, err, 30);
        worker_.postToMain([this, ok, lists = std::move(lists), err]() mutable {
            loading_ = false;
            if (!ok) {
                snackbar_.show(err, true);
                return;
            }
            myLists_ = std::move(lists);
            listsSelectedIdx_ = 0;
        });
    });
}

void MoonskyApp::openListDetail(const GraphList& list) {
    activeList_ = list;
    listDetailTab_ = 0;
    listDetailPosts_.clear();
    listDetailMembers_.clear();
    listDetailSel_ = 0;
    listDetailScroll_.scrollTo(0.0f, true);
    pushScreen(AppScreen::ListDetail);
    loading_ = true;

    std::string uri = list.uri;
    worker_.enqueue([this, uri]() {
        auto feed = client_.getListFeed(uri, "", 25);
        PagedActors members;
        client_.getListMembers(uri, members, "", 30);
        worker_.postToMain([this, feed = std::move(feed), members = std::move(members)]() mutable {
            loading_ = false;
            listDetailPosts_ = std::move(feed.posts);
            listDetailMembers_ = std::move(members.actors);
        });
    });
}

void MoonskyApp::openStarterPack(const std::string& uri) {
    activeStarterPack_ = StarterPack{};
    starterPackSel_ = 0;
    starterPackScroll_.scrollTo(0.0f, true);
    pushScreen(AppScreen::StarterPackDetail);
    loading_ = true;

    worker_.enqueue([this, uri]() {
        StarterPack sp;
        std::string err;
        bool ok = client_.getStarterPack(uri, sp, err);
        worker_.postToMain([this, ok, sp = std::move(sp), err]() mutable {
            loading_ = false;
            if (!ok) snackbar_.show(err, true);
            else activeStarterPack_ = std::move(sp);
        });
    });
}

void MoonskyApp::openActorList(const std::string& title, const std::string& kind, const std::string& target) {
    actorListTitle_ = title;
    actorListKind_ = kind;
    actorListTarget_ = target;
    actorListItems_.clear();
    actorListCursor_.clear();
    actorListSel_ = 0;
    actorListScroll_.scrollTo(0.0f, true);
    pushScreen(AppScreen::ActorList);
    fetchActorList(false);
}

void MoonskyApp::fetchActorList(bool append) {
    loading_ = true;
    std::string kind = actorListKind_;
    std::string target = actorListTarget_;
    std::string cur = append ? actorListCursor_ : "";

    worker_.enqueue([this, kind, target, cur, append]() {
        PagedActors res;
        if (kind == "followers") res = client_.getFollowers(target, cur, 30);
        else if (kind == "follows") res = client_.getFollows(target, cur, 30);
        else if (kind == "known") res = client_.getKnownFollowers(target, cur, 30);
        else if (kind == "likes") res = client_.getLikes(target, cur, 30);
        else if (kind == "reposts") res = client_.getRepostedBy(target, cur, 30);
        else if (kind == "blocks") res = client_.getBlocks(cur, 30);
        else if (kind == "mutes") res = client_.getMutes(cur, 30);

        worker_.postToMain([this, res = std::move(res), append]() mutable {
            loading_ = false;
            if (!res.ok()) {
                snackbar_.show(res.error, true);
                return;
            }
            if (!append) actorListItems_.clear();
            for (auto& a : res.actors) actorListItems_.push_back(std::move(a));
            actorListCursor_ = res.cursor;
        });
    });
}

void MoonskyApp::pollUnreadCounts() {
    if (!uiSession_.isValid()) return;
    auto did = uiSession_.did;
    worker_.enqueue([this, did]() {
        if (client_.session().did != did) return;
        int64_t nCnt = client_.getUnreadNotificationCount();
        std::vector<ChatConvo> convs;
        std::string cur, err;
        int cCnt = 0;
        if (client_.listConvos(convs, cur, err, "accepted", "", 20)) {
            for (const auto& c : convs) cCnt += static_cast<int>(c.unreadCount);
        }
        worker_.postToMain([this, did, nCnt, cCnt]() {
            if (uiSession_.did != did) return;
            unreadNotifCount_ = static_cast<int>(nCnt);
            unreadChatCount_ = cCnt;
        });
    });
}

// =========================================================================
// Optimistic Social Mutations with M3E Spring Pop Feedback
// =========================================================================

void MoonskyApp::syncPostMutation(const PostView& updated) {
    auto apply = [&](std::vector<PostView>& vec) {
        for (auto& p : vec) {
            if (p.uri == updated.uri) {
                p.viewerLikeUri = updated.viewerLikeUri;
                p.likeCount = updated.likeCount;
                p.viewerRepostUri = updated.viewerRepostUri;
                p.repostCount = updated.repostCount;
                p.viewerBookmarked = updated.viewerBookmarked;
                p.bookmarkCount = updated.bookmarkCount;
            }
        }
    };
    apply(homePosts_);
    apply(searchPosts_);
    apply(profilePosts_);
    apply(bookmarks_);
    apply(listDetailPosts_);
    for (auto& ti : threadItems_) {
        if (ti.post.uri == updated.uri) {
            ti.post.viewerLikeUri = updated.viewerLikeUri;
            ti.post.likeCount = updated.likeCount;
            ti.post.viewerRepostUri = updated.viewerRepostUri;
            ti.post.repostCount = updated.repostCount;
            ti.post.viewerBookmarked = updated.viewerBookmarked;
            ti.post.bookmarkCount = updated.bookmarkCount;
        }
    }
}

void MoonskyApp::toggleLike(PostView& post) {
    likePop_.impulse(6.5f); // Expressive bouncy heart pop!
    PostView original = post;
    bool currentlyLiked = post.isLiked();
    std::string uri = post.uri;
    std::string cid = post.cid;
    std::string oldLikeUri = post.viewerLikeUri;

    if (currentlyLiked) {
        post.viewerLikeUri.clear();
        post.likeCount = std::max<int64_t>(0, post.likeCount - 1);
    } else {
        post.viewerLikeUri = "pending";
        post.likeCount++;
    }
    syncPostMutation(post);

    PostView snapshot = post;
    worker_.enqueue([this, currentlyLiked, uri, cid, oldLikeUri, snapshot, original]() mutable {
        std::string err;
        bool ok = false;
        if (currentlyLiked) {
            ok = client_.unlikePost(oldLikeUri, err);
        } else {
            std::string newUri;
            ok = client_.likePost(uri, cid, newUri, err);
            if (ok) snapshot.viewerLikeUri = newUri;
        }
        worker_.postToMain([this, ok, snapshot, original, err]() {
            if (ok) {
                syncPostMutation(snapshot);
            } else {
                syncPostMutation(original);
                snackbar_.show("Like failed: " + err, true);
            }
        });
    });
}

void MoonskyApp::toggleRepost(PostView& post) {
    repostPop_.impulse(6.0f);
    PostView original = post;
    bool currentlyReposted = post.isReposted();
    std::string uri = post.uri;
    std::string cid = post.cid;
    std::string oldRepUri = post.viewerRepostUri;

    if (currentlyReposted) {
        post.viewerRepostUri.clear();
        post.repostCount = std::max<int64_t>(0, post.repostCount - 1);
    } else {
        post.viewerRepostUri = "pending";
        post.repostCount++;
    }
    syncPostMutation(post);

    PostView snapshot = post;
    worker_.enqueue([this, currentlyReposted, uri, cid, oldRepUri, snapshot, original]() mutable {
        std::string err;
        bool ok = false;
        if (currentlyReposted) {
            ok = client_.unrepostPost(oldRepUri, err);
        } else {
            std::string newUri;
            ok = client_.repostPost(uri, cid, newUri, err);
            if (ok) snapshot.viewerRepostUri = newUri;
        }
        worker_.postToMain([this, ok, snapshot, original, err]() {
            if (ok) {
                syncPostMutation(snapshot);
                snackbar_.show(snapshot.isReposted() ? "Reposted!" : "Removed repost");
            } else {
                syncPostMutation(original);
                snackbar_.show("Repost failed: " + err, true);
            }
        });
    });
}

void MoonskyApp::toggleBookmark(PostView& post) {
    PostView original = post;
    bool cur = post.viewerBookmarked;
    post.viewerBookmarked = !cur;
    post.bookmarkCount = std::max<int64_t>(0, post.bookmarkCount + (cur ? -1 : 1));
    syncPostMutation(post);

    std::string uri = post.uri;
    std::string cid = post.cid;
    worker_.enqueue([this, cur, uri, cid, original]() {
        std::string err;
        bool ok = cur ? client_.deleteBookmark(uri, err) : client_.createBookmark(uri, cid, err);
        worker_.postToMain([this, ok, cur, original, err]() {
            if (ok) snackbar_.show(cur ? "Removed bookmark" : "Saved to Bookmarks");
            else {
                syncPostMutation(original);
                snackbar_.show("Bookmark error: " + err, true);
            }
        });
    });
}

void MoonskyApp::toggleFollow(ActorProfile& actor) {
    bool cur = actor.isFollowing();
    std::string did = actor.did;
    std::string oldUri = actor.viewerFollowingUri;
    actor.viewerFollowingUri = cur ? "" : "pending";

    worker_.enqueue([this, cur, did, oldUri]() {
        std::string err, newUri;
        bool ok = cur ? client_.unfollow(oldUri, err) : client_.follow(did, newUri, err);
        worker_.postToMain([this, ok, cur, did, oldUri, newUri, err]() {
            if (!ok) {
                if (viewedProfile_.did == did) viewedProfile_.viewerFollowingUri = oldUri;
                for (auto& a : actorListItems_) if (a.did == did) a.viewerFollowingUri = oldUri;
                for (auto& a : searchActors_) if (a.did == did) a.viewerFollowingUri = oldUri;
                for (auto& a : suggestedActors_) if (a.did == did) a.viewerFollowingUri = oldUri;
                snackbar_.show("Follow error: " + err, true);
                return;
            }
            if (viewedProfile_.did == did) {
                viewedProfile_.viewerFollowingUri = cur ? "" : newUri;
                viewedProfile_.followersCount = std::max<int64_t>(0, viewedProfile_.followersCount + (cur ? -1 : 1));
            }
            for (auto& a : actorListItems_) if (a.did == did) a.viewerFollowingUri = cur ? "" : newUri;
            for (auto& a : searchActors_) if (a.did == did) a.viewerFollowingUri = cur ? "" : newUri;
            for (auto& a : suggestedActors_) if (a.did == did) a.viewerFollowingUri = cur ? "" : newUri;
            snackbar_.show(cur ? "Unfollowed" : "Followed!");
        });
    });
}

void MoonskyApp::publishCurrentDraft() {
    if (settings_.requireAltText && std::any_of(draft_.images.begin(), draft_.images.end(),
        [](const LocalImageAttachment& image) { return image.alt.find_first_not_of(" \t\r\n") == std::string::npos; })) {
        snackbar_.show("Add alt text to every attached image before posting", true);
        return;
    }
    ComposeDraft copy = draft_;
    loading_ = true;
    worker_.enqueue([this, copy]() {
        StrongRef ref;
        std::string err;
        bool ok = client_.publishDraft(copy, ref, err);
        worker_.postToMain([this, ok, err]() {
            loading_ = false;
            if (ok) {
                snackbar_.show("Posted to Bluesky!");
                popScreen();
                fetchHomeFeed(false);
            } else {
                snackbar_.show("Post failed: " + err, true, 4.5f);
            }
        });
    });
}

// =========================================================================
// Composer / Lightbox / Video / Modals Helpers
// =========================================================================

void MoonskyApp::openNewPostComposer() {
    draft_ = ComposeDraft{};
    draft_.langs = {settings_.postLanguage};
    draft_.threadTexts.push_back("");
    composerPostIdx_ = 0;
    composerSel_ = 0;
    composerScroll_.scrollTo(0.0f, true);
    fabScale_.impulse(4.0f);
    pushScreen(AppScreen::Composer);
}

void MoonskyApp::openReplyComposer(const PostView& target) {
    draft_ = ComposeDraft{};
    draft_.langs = {settings_.postLanguage};
    draft_.threadTexts.push_back("");
    draft_.replyRoot = target.replyRoot.empty() ? StrongRef{target.uri, target.cid} : target.replyRoot;
    draft_.replyParent = StrongRef{target.uri, target.cid};
    draft_.replyToHandle = target.author.handle;
    composerPostIdx_ = 0;
    composerSel_ = 0;
    composerScroll_.scrollTo(0.0f, true);
    pushScreen(AppScreen::Composer);
}

void MoonskyApp::openQuoteComposer(const PostView& target) {
    draft_ = ComposeDraft{};
    draft_.langs = {settings_.postLanguage};
    draft_.threadTexts.push_back("");
    draft_.quoteRef = StrongRef{target.uri, target.cid};
    draft_.quoteAuthorHandle = target.author.handle;
    draft_.quotePreviewText = target.text;
    composerPostIdx_ = 0;
    composerSel_ = 0;
    composerScroll_.scrollTo(0.0f, true);
    pushScreen(AppScreen::Composer);
}

void MoonskyApp::openPostActions(const PostView& post) {
    actionTargetPost_ = post;
    actionSheetSel_ = 0;
    pushScreen(AppScreen::PostActions);
}

void MoonskyApp::openMediaLightbox(const std::vector<EmbedImage>& imgs, int startIdx) {
    if (imgs.empty()) return;
    lightboxImages_ = imgs;
    lightboxIdx_ = std::max(0, std::min(startIdx, static_cast<int>(imgs.size()) - 1));
    lightboxZoom_ = 1.0f;
    lightboxPanX_ = 0.0f;
    lightboxPanY_ = 0.0f;
    pushScreen(AppScreen::MediaLightbox);
}

void MoonskyApp::openVideoPlayer(const EmbedVideo& video) {
    if (!video.present || video.playlistUrl.empty()) {
        snackbar_.show("No playable video stream available", true);
        return;
    }
    videoPlayer_.open(video, video.isGif);
    pushScreen(AppScreen::VideoPlayer);
}

void MoonskyApp::openSdPicker(SdPickerTarget target) {
    sdPickerTarget_ = target;
#ifdef __3DS__
    sdPickerDir_ = "sdmc:/DCIM";
#else
    sdPickerDir_ = "/tmp";
#endif
    refreshSdPicker();
    pushScreen(AppScreen::SdFilePicker);
}

void MoonskyApp::refreshSdPicker() {
    sdEntries_ = Storage::listDirectory(sdPickerDir_, true);
    if (sdEntries_.empty() && sdPickerDir_ == "sdmc:/DCIM") {
        sdPickerDir_ = "sdmc:/";
        sdEntries_ = Storage::listDirectory(sdPickerDir_, true);
    }
    sdPickerSel_ = 0;
    sdPickerScroll_.scrollTo(0.0f, true);
}

std::string MoonskyApp::moderationWarningFor(const PostView& p) const {
    auto dec = ModerationEngine::evaluatePost(p, userPrefs_, uiSession_.did, 0,
                                               settings_.showAdultContentWarnings);
    return dec.warnPost ? dec.reasonLabel : "";
}

bool MoonskyApp::shouldFilterPost(const PostView& p) const {
    auto dec = ModerationEngine::evaluatePost(p, userPrefs_, uiSession_.did);
    if (dec.filterOut) return true;
    if (!settings_.contentLanguage.empty() && !p.langs.empty()) {
        const std::string& preferred = settings_.contentLanguage;
        auto matches = [&](const std::string& lang) {
            if (lang.size() < preferred.size() ||
                (lang.size() > preferred.size() && lang[preferred.size()] != '-')) return false;
            return std::equal(preferred.begin(), preferred.end(), lang.begin(),
                [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
        };
        if (std::none_of(p.langs.begin(), p.langs.end(), matches)) return true;
    }
    if (activeHomeFeedIdx_ == 0) {
        if (userPrefs_.hideReplies && p.isReply()) return true;
        if (userPrefs_.hideRepliesByUnfollowed && p.isReply() &&
            !p.replyParentFollowed && p.replyParentAuthorHandle != uiSession_.handle &&
            p.author.did != uiSession_.did) return true;
        if (userPrefs_.hideReposts && !p.repostedByName.empty()) return true;
        if (userPrefs_.hideQuotePosts && p.quote.present) return true;
    }
    return false;
}

// =========================================================================
// Main Loop Tick (60 FPS)
// =========================================================================

void MoonskyApp::switchMainTab(MainTab tab) {
    if (activeTab_ == tab) return;
    activeTab_ = tab;
    navIndicator_.setTarget(static_cast<float>(tab));
    topShowcaseScroll_ = 0.0f;

    if (tab == MainTab::Explore &&
        (settings_.showTrendingTopics ? trends_.empty() : suggestedActors_.empty() && suggestedFeeds_.empty())) {
        if (!settings_.showTrendingTopics && exploreSubTab_ == 0) exploreSubTab_ = 3;
        fetchTrendsAndExplore();
    }
    else if (tab == MainTab::Chat && convos_.empty()) fetchConvos();
    else if (tab == MainTab::Notifications && notifications_.empty()) fetchNotifications(false);
    else if (tab == MainTab::Profile) {
        viewingOwnProfile_ = true;
        if (myProfile_.did.empty()) fetchProfile(uiSession_.did, true);
        else {
            viewedProfile_ = myProfile_;
            if (profilePosts_.empty()) fetchProfileContent(false);
        }
    }
}

void MoonskyApp::handleMainNavInput(const InputState& in) {
    // New 3DS ZL / ZR quick switch between the 5 main tabs!
    if (in.pressedZL()) {
        int prev = (static_cast<int>(activeTab_) + 4) % 5;
        switchMainTab(static_cast<MainTab>(prev));
    } else if (in.pressedZR()) {
        int next = (static_cast<int>(activeTab_) + 1) % 5;
        switchMainTab(static_cast<MainTab>(next));
    }

    // Bottom M3E NavBar touch tap (y >= 200)
    if (in.tapped && in.tapY >= Renderer::kBotH - 40.0f) {
        int idx = static_cast<int>(in.tapX / (Renderer::kBotW / 5.0f));
        idx = std::max(0, std::min(4, idx));
        touchRipple_.trigger(in.tapX, in.tapY, 36.0f);
        switchMainTab(static_cast<MainTab>(idx));
    }

    // Select button anywhere on MainTabs opens Compose!
    if (in.pressedSelect()) {
        openNewPostComposer();
    }
}

void MoonskyApp::update(float dt) {
    elapsedSec_ += dt;
    worker_.pumpMainThread(16);
    videoPlayer_.update(dt);
    loader_.update(dt);
    snackbar_.update(dt);
    touchRipple_.update(dt);

    navIndicator_.update(dt);
    screenSlide_.update(dt);
    fabScale_.update(dt);
    likePop_.update(dt);
    repostPop_.update(dt);
    modalSlide_.update(dt);

    // Periodic background polling for unread notifications & DMs every 45s
    if (uiSession_.isValid()) {
        pollTimer_ += dt;
        if (pollTimer_ >= 45.0f) {
            pollTimer_ = 0.0f;
            pollUnreadCounts();
        }
    }

    input_.update(dt);
    const auto& in = input_.state();

    // Start + L + R cleanly exits to Homebrew Launcher
    if (in.pressedStart() && (in.held & (KEY_L | KEY_R)) == (KEY_L | KEY_R)) {
        running_ = false;
        return;
    }

    // C-Stick (New 3DS right nub) -> smooth top-screen scrolling across all views!
    if (currentScreen() != AppScreen::MediaLightbox && currentScreen() != AppScreen::ChatRoom) {
        if (std::fabs(in.cstickY) > 0.01f) {
            topShowcaseScroll_ = std::max(0.0f, std::min(topShowcaseMaxScroll_,
                topShowcaseScroll_ - in.cstickY * 260.0f * dt));
        } else if (topShowcaseScroll_ > topShowcaseMaxScroll_) {
            topShowcaseScroll_ = topShowcaseMaxScroll_;
        }
    }

    switch (currentScreen()) {
        case AppScreen::Login: updateLogin(dt, in); break;
        case AppScreen::LoginOptions: updateLoginOptions(dt, in); break;
        case AppScreen::LoginTwoFactor: updateLoginTwoFactor(dt, in); break;
        case AppScreen::MainTabs:
            handleMainNavInput(in);
            switch (activeTab_) {
                case MainTab::Home: updateHome(dt, in); break;
                case MainTab::Explore: updateExplore(dt, in); break;
                case MainTab::Chat: updateChatList(dt, in); break;
                case MainTab::Notifications: updateNotifications(dt, in); break;
                case MainTab::Profile: updateProfile(dt, in); break;
            }
            break;
        case AppScreen::Thread: updateThread(dt, in); break;
        case AppScreen::UserProfile: updateProfile(dt, in); break;
        case AppScreen::ChatRoom: updateChatRoom(dt, in); break;
        case AppScreen::Composer: updateComposer(dt, in); break;
        case AppScreen::SdFilePicker: updateSdPicker(dt, in); break;
        case AppScreen::MediaLightbox: updateMediaLightbox(dt, in); break;
        case AppScreen::VideoPlayer: updateVideoPlayer(dt, in); break;
        case AppScreen::Bookmarks: updateBookmarks(dt, in); break;
        case AppScreen::Lists: updateLists(dt, in); break;
        case AppScreen::ListDetail: updateListDetail(dt, in); break;
        case AppScreen::StarterPackDetail: updateStarterPack(dt, in); break;
        case AppScreen::ActorList: updateActorList(dt, in); break;
        case AppScreen::Moderation: updateModeration(dt, in); break;
        case AppScreen::Settings: updateSettings(dt, in); break;
        case AppScreen::Updater: updateUpdater(dt, in); break;
        case AppScreen::EditProfile: updateEditProfile(dt, in); break;
        case AppScreen::PostActions: updatePostActions(dt, in); break;
        case AppScreen::ReportSheet: updateReportSheet(dt, in); break;
    }
}

void MoonskyApp::renderTopScreen() {
    renderer_.beginTopScreen(theme_.surface);

    AppScreen scr = currentScreen();
    // Modal sheets keep the underlying screen visible on Top Screen!
    if ((scr == AppScreen::PostActions || scr == AppScreen::ReportSheet) && screenStack_.size() >= 2) {
        scr = screenStack_[screenStack_.size() - 2];
    }

    switch (scr) {
        case AppScreen::Login: renderLoginTop(); break;
        case AppScreen::LoginOptions: renderLoginOptionsTop(); break;
        case AppScreen::LoginTwoFactor: renderLoginTwoFactorTop(); break;
        case AppScreen::MainTabs:
            switch (activeTab_) {
                case MainTab::Home: renderHomeTop(); break;
                case MainTab::Explore: renderExploreTop(); break;
                case MainTab::Chat: renderChatListTop(); break;
                case MainTab::Notifications: renderNotificationsTop(); break;
                case MainTab::Profile: renderProfileTop(); break;
            }
            break;
        case AppScreen::Thread: renderThreadTop(); break;
        case AppScreen::UserProfile: renderProfileTop(); break;
        case AppScreen::ChatRoom: renderChatRoomTop(); break;
        case AppScreen::Composer: renderComposerTop(); break;
        case AppScreen::SdFilePicker: renderSdPickerTop(); break;
        case AppScreen::MediaLightbox: renderMediaLightboxTop(); break;
        case AppScreen::VideoPlayer: renderVideoPlayerTop(); break;
        case AppScreen::Bookmarks: renderBookmarksTop(); break;
        case AppScreen::Lists: renderListsTop(); break;
        case AppScreen::ListDetail: renderListDetailTop(); break;
        case AppScreen::StarterPackDetail: renderStarterPackTop(); break;
        case AppScreen::ActorList: renderActorListTop(); break;
        case AppScreen::Moderation: renderModerationTop(); break;
        case AppScreen::Settings: renderSettingsTop(); break;
        case AppScreen::Updater: renderUpdaterTop(); break;
        case AppScreen::EditProfile: renderEditProfileTop(); break;
        default: renderHomeTop(); break;
    }

    // Expressive morphing polygon loader badge in top-right when background network is active
    if (loading_ && scr != AppScreen::MediaLightbox && scr != AppScreen::VideoPlayer) {
        renderer_.drawPill(Renderer::kTopW - 34.0f, 28.0f, 26.0f, 26.0f,
                           colorScaleAlpha(theme_.primaryContainer, 0.92f));
        renderer_.drawMorphingLoader(Renderer::kTopW - 21.0f, 41.0f, 7.5f, loader_, theme_.primary);
    }

    M3EComponents::drawSnackbar(renderer_, theme_, snackbar_, Renderer::kTopW, Renderer::kTopH - 30.0f);
}

void MoonskyApp::renderBottomScreen() {
    renderer_.beginBottomScreen(theme_.surface);

#ifdef __3DS__
    float slideX = screenSlide_.value();
    if (std::fabs(slideX) > 0.25f) {
        C2D_ViewReset();
        C2D_ViewTranslate(slideX, 0.0f);
    }
#endif

    switch (currentScreen()) {
        case AppScreen::Login: renderLoginBottom(); break;
        case AppScreen::LoginOptions: renderLoginOptionsBottom(); break;
        case AppScreen::LoginTwoFactor: renderLoginTwoFactorBottom(); break;
        case AppScreen::MainTabs:
            switch (activeTab_) {
                case MainTab::Home: renderHomeBottom(); break;
                case MainTab::Explore: renderExploreBottom(); break;
                case MainTab::Chat: renderChatListBottom(); break;
                case MainTab::Notifications: renderNotificationsBottom(); break;
                case MainTab::Profile: renderProfileBottom(); break;
            }
#ifdef __3DS__
            C2D_ViewReset();
#endif
            M3EComponents::drawNavBar(renderer_, theme_, activeTab_, navIndicator_.value(),
                                      settings_.showNotificationBadges ? unreadNotifCount_ : 0,
                                      settings_.showNotificationBadges ? unreadChatCount_ : 0);
            break;
        case AppScreen::Thread: renderThreadBottom(); break;
        case AppScreen::UserProfile: renderProfileBottom(); break;
        case AppScreen::ChatRoom: renderChatRoomBottom(); break;
        case AppScreen::Composer: renderComposerBottom(); break;
        case AppScreen::SdFilePicker: renderSdPickerBottom(); break;
        case AppScreen::MediaLightbox: renderMediaLightboxBottom(); break;
        case AppScreen::VideoPlayer: renderVideoPlayerBottom(); break;
        case AppScreen::Bookmarks: renderBookmarksBottom(); break;
        case AppScreen::Lists: renderListsBottom(); break;
        case AppScreen::ListDetail: renderListDetailBottom(); break;
        case AppScreen::StarterPackDetail: renderStarterPackBottom(); break;
        case AppScreen::ActorList: renderActorListBottom(); break;
        case AppScreen::Moderation: renderModerationBottom(); break;
        case AppScreen::Settings: renderSettingsBottom(); break;
        case AppScreen::Updater: renderUpdaterBottom(); break;
        case AppScreen::EditProfile: renderEditProfileBottom(); break;
        case AppScreen::PostActions: renderPostActionsBottom(); break;
        case AppScreen::ReportSheet: renderReportSheetBottom(); break;
    }

#ifdef __3DS__
    C2D_ViewReset();
#endif
    renderer_.drawRipple(touchRipple_, theme_.primary);
}

bool MoonskyApp::tick() {
    uint64_t now = monotonicMs();
    float dt = static_cast<float>(now - lastFrameMs_) / 1000.0f;
    lastFrameMs_ = now;
    if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 60.0f;

    update(dt);
    if (!running_) return false;

    renderer_.beginFrame();
    // Uploads can evict textures that were submitted in the previous frame.
    imageWorker_.pumpMainThread(12);
    imageCache_.update(dt);
    renderTopScreen();
    renderBottomScreen();
    renderer_.endFrame();
    return true;
}

} // namespace moonsky
