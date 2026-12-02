#include "ui/app.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace moonsky {

void MoonskyApp::refreshSettingsCacheSize() {
    if (settingsCacheScanPending_ || settingsCacheClearing_) return;
    settingsCacheScanPending_ = true;
    imageWorker_.enqueue([this]() {
        uint64_t bytes = Storage::getDiskCacheSize();
        imageWorker_.postToMain([this, bytes]() {
            settingsCacheSize_ = std::to_string(bytes / 1024) + " KB";
            settingsCacheScanPending_ = false;
        });
    });
}

void MoonskyApp::clearSettingsImageCache() {
    if (settingsCacheClearing_) return;
    settingsCacheClearing_ = true;
    // Queue the clear with image downloads so it cannot race with a cache write.
    imageWorker_.enqueue([this]() {
        bool ok = Storage::clearDiskCache();
        uint64_t bytes = ok ? 0 : Storage::getDiskCacheSize();
        imageWorker_.postToMain([this, ok, bytes]() {
            imageCache_.clearGpuCache();
            settingsCacheSize_ = std::to_string(bytes / 1024) + " KB";
            settingsCacheClearing_ = false;
            snackbar_.show(ok ? "Image & GPU cache cleared!" : "Could not clear some disk cache files", !ok);
        });
    });
}

namespace {

constexpr float kListTop = 36.0f;
constexpr float kRowSpacing = 25.0f;
constexpr float kRowHeight = 22.0f;

std::string toggleLabel(const char* name, bool enabled) {
    return std::string(name) + (enabled ? ": On" : ": Off");
}

bool normalizeLanguage(std::string& lang) {
    if (lang.empty()) return true;
    size_t start = 0;
    while (start < lang.size()) {
        size_t end = lang.find('-', start);
        if (end == std::string::npos) end = lang.size();
        size_t length = end - start;
        if (length == 0 || length > 8 || (start == 0 && length < 2)) return false;
        for (size_t i = start; i < end; ++i) {
            unsigned char c = lang[i];
            bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            if (!letter && (start == 0 || c < '0' || c > '9')) return false;
            lang[i] = static_cast<char>(std::tolower(c));
        }
        if (end == lang.size()) return true;
        start = end + 1;
    }
    return false;
}

struct NotificationKind {
    const char* key;
    const char* title;
};

constexpr NotificationKind kNotificationKinds[] = {
    {"like", "Likes"}, {"repost", "Reposts"}, {"follow", "New followers"},
    {"mention", "Mentions"}, {"reply", "Replies"}, {"quote", "Quotes"},
    {"likeViaRepost", "Likes of your reposts"}, {"repostViaRepost", "Reposts of your reposts"},
    {"subscribedPost", "Activity subscriptions"}, {"starterpackJoined", "Starter pack joins"},
    {"verified", "Verification granted"}, {"unverified", "Verification removed"},
    {"directMessage", "Direct messages"}, {"messageRequest", "Message requests"}
};

} // namespace

void MoonskyApp::openSettingsPage(SettingsPage page) {
    if (settingsPage_ == SettingsPage::AppPasswords && page != settingsPage_) newAppPassword_.clear();
    settingsPage_ = page;
    settingsSelectedIdx_ = 0;
    settingsScroll_ = {};
    notificationPrefKey_.clear();
    if (page == SettingsPage::Content || page == SettingsPage::About) refreshSettingsCacheSize();
    if (page == SettingsPage::Notifications) loadNotificationSettings();
    if (page == SettingsPage::Privacy) loadPrivacySettings();
    if (page == SettingsPage::AppPasswords) loadAppPasswords();
    if ((page == SettingsPage::Moderation || page == SettingsPage::Following ||
         page == SettingsPage::Threads || page == SettingsPage::Feeds) && !userPreferencesReady_) {
        fetchUserPreferences();
    }
}

const char* MoonskyApp::settingsPageName() const {
    switch (settingsPage_) {
        case SettingsPage::Main: return "Settings";
        case SettingsPage::Account: return "Account";
        case SettingsPage::Privacy: return "Privacy and security";
        case SettingsPage::Notifications: return "Notifications";
        case SettingsPage::Moderation: return "Moderation";
        case SettingsPage::Content: return "Content and media";
        case SettingsPage::Following: return "Following feed";
        case SettingsPage::Threads: return "Threads";
        case SettingsPage::Feeds: return "Saved feeds";
        case SettingsPage::Appearance: return "Appearance";
        case SettingsPage::Accessibility: return "Accessibility";
        case SettingsPage::Languages: return "Languages";
        case SettingsPage::About: return "About Moonsky3DS";
        case SettingsPage::Help: return "Help";
        case SettingsPage::AppPasswords: return "App passwords";
    }
    return "Settings";
}

std::vector<MoonskyApp::SettingsRow> MoonskyApp::settingsRows() {
    std::vector<SettingsRow> rows;
    auto add = [&](std::string label, std::function<void()> action) {
        rows.push_back({std::move(label), std::move(action)});
    };
    auto page = [&](const char* label, SettingsPage target) {
        add(label, [this, target] { openSettingsPage(target); });
    };
    auto localToggle = [&](const char* label, bool& value) {
        add(toggleLabel(label, value), [this, &value] {
            value = !value;
            saveSettings();
        });
    };
    auto syncedToggle = [&](const char* label, bool& value, bool reloadHome) {
        add(toggleLabel(label, value), [this, &value, reloadHome] {
            if (!userPreferencesReady_) {
                fetchUserPreferences();
                snackbar_.show("Loading your Bluesky preferences");
                return;
            }
            value = !value;
            pushUserPreferences();
            if (reloadHome) fetchHomeFeed(false);
        });
    };

    switch (settingsPage_) {
        case SettingsPage::Main:
            page("Account", SettingsPage::Account);
            page("Privacy and security", SettingsPage::Privacy);
            page("Moderation", SettingsPage::Moderation);
            page("Notifications", SettingsPage::Notifications);
            page("Content and media", SettingsPage::Content);
            page("Appearance", SettingsPage::Appearance);
            page("Accessibility", SettingsPage::Accessibility);
            page("Languages", SettingsPage::Languages);
            add("Find people", [this] {
                exploreSubTab_ = 4;
                exploreSelectedIdx_ = 0;
                exploreScroll_.scrollTo(0.0f, true);
                resetToScreen(AppScreen::MainTabs);
                switchMainTab(MainTab::Explore);
            });
            page("Help", SettingsPage::Help);
            page("About and updates", SettingsPage::About);
            break;
        case SettingsPage::Account:
            if (myProfile_.did == uiSession_.did && !myProfile_.did.empty()) {
                add("Edit profile", [this] {
                    editDisplayName_ = myProfile_.displayName;
                    editBio_ = myProfile_.description;
                    editAvatarPath_.clear();
                    editBannerPath_.clear();
                    pushScreen(AppScreen::EditProfile);
                });
            }
            for (size_t i = 0; i < accounts_.size(); ++i) {
                if (accounts_[i].did != uiSession_.did) {
                    add("Switch to @" + accounts_[i].handle, [this, i] { switchAccount(i); });
                }
            }
            add("Add account", [this] { resetToScreen(AppScreen::Login); });
            add("Sign out @" + uiSession_.handle, [this] { signOutCurrent(); });
            break;
        case SettingsPage::Privacy:
            page("App passwords", SettingsPage::AppPasswords);
            add("Who can message you: " + (chatPrivacy_.empty() ? "Load" : chatPrivacy_), [this] {
                changePrivacySetting(true);
            });
            add("Who can subscribe to posts: " + (activityPrivacy_.empty() ? "Load" : activityPrivacy_), [this] {
                changePrivacySetting(false);
            });
            add("Blocked accounts", [this] { openActorList("Blocked Accounts", "blocks", ""); });
            add(loggedOutLimit_.has_value() ? toggleLabel("Limit logged-out visibility", *loggedOutLimit_)
                                          : "Load logged-out visibility", [this] { toggleLoggedOutVisibility(); });
            break;
        case SettingsPage::AppPasswords:
            add("Create app password", [this] { changeAppPassword(false); });
            add("Create app password with DM access", [this] { changeAppPassword(true); });
            add("Refresh app passwords", [this] { loadAppPasswords(); });
            for (const auto& name : appPasswordNames_) {
                add("Revoke " + name, [this, name] { changeAppPassword(false, name); });
            }
            break;
        case SettingsPage::Notifications:
            if (notificationPrefKey_.empty()) {
                localToggle("Unread badges", settings_.showNotificationBadges);
                if (!notificationPrefs_.isObject()) {
                    add(notificationPrefsBusy_ ? "Loading notification settings…" : "Load notification settings",
                        [this] { loadNotificationSettings(); });
                } else {
                    for (const auto& kind : kNotificationKinds) {
                        if (!notificationPrefs_.has(kind.key)) continue;
                        add(kind.title, [this, key = kind.key] {
                            notificationPrefKey_ = key;
                            settingsSelectedIdx_ = 0;
                            settingsScroll_ = {};
                        });
                    }
                }
            } else {
                const auto& pref = static_cast<const JsonValue&>(notificationPrefs_)[notificationPrefKey_];
                if (pref.has("include")) {
                    add(pref.str("include") == "follows" ? "From: People I follow" : "From: Everyone",
                        [this] { changeNotificationSetting("include"); });
                }
                if (pref.has("list")) {
                    add(toggleLabel("In-app notifications", pref.boolean("list")),
                        [this] { changeNotificationSetting("list"); });
                }
                if (pref.has("push")) {
                    add(toggleLabel("Mobile push notifications", pref.boolean("push")),
                        [this] { changeNotificationSetting("push"); });
                }
            }
            break;
        case SettingsPage::Moderation:
            syncedToggle("Allow adult content", userPrefs_.adultContentEnabled, true);
            localToggle("Adult content warnings", settings_.showAdultContentWarnings);
            add("Muted words and accounts", [this] { pushScreen(AppScreen::Moderation); });
            add("Blocked accounts", [this] { openActorList("Blocked Accounts", "blocks", ""); });
            for (const auto* label : {"porn", "sexual", "nudity", "graphic-media"}) {
                auto pref = std::find_if(userPrefs_.labelPrefs.begin(), userPrefs_.labelPrefs.end(),
                    [&](const ContentLabelPref& p) { return p.label == label && p.labelerDid.empty(); });
                auto visibility = pref == userPrefs_.labelPrefs.end() ? std::string("Default") : pref->visibility;
                add(ModerationEngine::labelDisplayName(label) + ": " + visibility, [this, label] {
                    if (!userPreferencesReady_) { fetchUserPreferences(); return; }
                    auto current = std::find_if(userPrefs_.labelPrefs.begin(), userPrefs_.labelPrefs.end(),
                        [&](const ContentLabelPref& p) { return p.label == label && p.labelerDid.empty(); });
                    if (current == userPrefs_.labelPrefs.end()) userPrefs_.labelPrefs.push_back({"", label, "hide"});
                    else if (current->visibility == "hide") current->visibility = "warn";
                    else if (current->visibility == "warn") current->visibility = "ignore";
                    else userPrefs_.labelPrefs.erase(current);
                    pushUserPreferences();
                    fetchHomeFeed(false);
                });
            }
            break;
        case SettingsPage::Content:
            page("Manage saved feeds", SettingsPage::Feeds);
            page("Following feed preferences", SettingsPage::Following);
            page("Thread preferences", SettingsPage::Threads);
            localToggle("External media previews", settings_.showExternalPreviews);
            add(toggleLabel("Autoplay animated GIFs", settings_.animateGifs), [this] {
                settings_.animateGifs = !settings_.animateGifs;
                imageCache_.setAnimateGifs(settings_.animateGifs);
                saveSettings();
            });
            add(toggleLabel("Trending topics", settings_.showTrendingTopics), [this] {
                settings_.showTrendingTopics = !settings_.showTrendingTopics;
                trends_.clear();
                exploreSubTab_ = settings_.showTrendingTopics ? 0 : 3;
                saveSettings();
            });
            add(settingsCacheClearing_ ? "Clearing image cache…" : "Clear image cache", [this] {
                clearSettingsImageCache();
            });
            break;
        case SettingsPage::Following:
            syncedToggle("Hide replies", userPrefs_.hideReplies, true);
            syncedToggle("Hide replies to people I don't follow", userPrefs_.hideRepliesByUnfollowed, true);
            syncedToggle("Hide reposts", userPrefs_.hideReposts, true);
            syncedToggle("Hide quote posts", userPrefs_.hideQuotePosts, true);
            break;
        case SettingsPage::Threads:
            add("Sort replies: " + userPrefs_.threadSort, [this] {
                if (!userPreferencesReady_) { fetchUserPreferences(); return; }
                auto& sort = userPrefs_.threadSort;
                sort = sort == "top" ? "oldest" : sort == "oldest" ? "newest" : "top";
                pushUserPreferences();
            });
            syncedToggle("Show followed users first", userPrefs_.prioritizeFollowedUsers, false);
            localToggle("Thread tree view", settings_.threadTreeView);
            break;
        case SettingsPage::Feeds:
            for (size_t i = 0; i < userPrefs_.savedFeeds.size(); ++i) {
                const auto& feed = userPrefs_.savedFeeds[i];
                auto atUri = BlueskyClient::parseAtUri(feed.value);
                auto name = std::find_if(homeFeeds_.begin(), homeFeeds_.end(),
                    [&](const FeedTabEntry& entry) { return entry.uri == feed.value; });
                auto label = name != homeFeeds_.end() ? name->label : atUri.valid() ? atUri.rkey : feed.value;
                if (feed.type == "timeline") {
                    add("Following", {});
                } else {
                    add((feed.pinned ? "Pinned: " : "Unpinned: ") + label, [this, i] {
                        if (!userPreferencesReady_ || i >= userPrefs_.savedFeeds.size()) return;
                        userPrefs_.savedFeeds[i].pinned = !userPrefs_.savedFeeds[i].pinned;
                        pushUserPreferences();
                        rebuildHomeFeeds();
                    });
                }
            }
            break;
        case SettingsPage::Appearance:
            add("Theme: " + M3ETheme::themeModeName(settings_.themeMode), [this] {
                settings_.themeMode = static_cast<ThemeMode>((static_cast<int>(settings_.themeMode) + 1) % 3);
                applyTheme();
                saveSettings();
            });
            add("Accent: " + M3ETheme::accentName(settings_.accent), [this] {
                settings_.accent = static_cast<BlueAccent>((static_cast<int>(settings_.accent) + 1) % 4);
                applyTheme();
                saveSettings();
            });
            add(toggleLabel("Wide top screen", settings_.wideTopScreen), [this] {
                settings_.wideTopScreen = !settings_.wideTopScreen;
                applyTheme();
                saveSettings();
            });
            break;
        case SettingsPage::Accessibility:
            localToggle("Require alt text before posting", settings_.requireAltText);
            add(toggleLabel("Larger alt text badges", settings_.largerAltBadges), [this] {
                settings_.largerAltBadges = !settings_.largerAltBadges;
                renderer_.setLargerAltBadges(settings_.largerAltBadges);
                saveSettings();
            });
            add("Motion: " + M3EMotion::schemeName(settings_.motionScheme), [this] {
                settings_.motionScheme = static_cast<MotionScheme>((static_cast<int>(settings_.motionScheme) + 1) % 3);
                applyTheme();
                saveSettings();
            });
            add(toggleLabel("Larger post text", settings_.largePostText), [this] {
                settings_.largePostText = !settings_.largePostText;
                applyTheme();
                homePostOffsets_.resize(1);
                extendHomePostLayout();
                homeScroll_.scrollTo(0.0f, true);
                homeSelectedIdx_ = 0;
                saveSettings();
            });
            break;
        case SettingsPage::Languages:
            add("Post language: " + settings_.postLanguage, [this] {
                auto lang = settings_.postLanguage;
                if (!InputManager::promptText("Post language code (e.g. en, pt-BR)", lang, 20)) return;
                if (lang.empty() || !normalizeLanguage(lang)) {
                    snackbar_.show("Enter a valid language code", true);
                    return;
                }
                settings_.postLanguage = std::move(lang);
                saveSettings();
            });
            add("Home language: " + (settings_.contentLanguage.empty() ? "Any" : settings_.contentLanguage),
                [this] {
                    auto lang = settings_.contentLanguage;
                    if (!InputManager::promptText("Home language code, blank for any", lang, 20)) return;
                    if (!normalizeLanguage(lang)) {
                        snackbar_.show("Enter a valid language code", true);
                        return;
                    }
                    settings_.contentLanguage = std::move(lang);
                    saveSettings();
                    fetchHomeFeed(false);
                });
            break;
        case SettingsPage::About:
            add(updateInfo_.updateAvailable ? "Update available: " + updateInfo_.latestVersion : "Check for updates",
                [this] {
                    pushScreen(AppScreen::Updater);
                    if (updateInfo_.latestVersion.empty()) checkForAppUpdate(false);
                });
            break;
        case SettingsPage::Help:
            break;
    }
    return rows;
}

void MoonskyApp::loadNotificationSettings() {
    if (notificationPrefsBusy_ || uiSession_.did.empty()) return;
    notificationPrefsBusy_ = true;
    auto did = uiSession_.did;
    worker_.enqueue([this, did] {
        if (client_.session().did != did) return;
        JsonValue prefs;
        std::string error;
        bool ok = client_.getNotificationPreferences(prefs, error);
        worker_.postToMain([this, did, ok, prefs = std::move(prefs), error]() mutable {
            if (uiSession_.did != did) return;
            notificationPrefsBusy_ = false;
            if (ok) notificationPrefs_ = std::move(prefs);
            else snackbar_.show(error.empty() ? "Could not load notification settings" : error, true);
        });
    });
}

void MoonskyApp::changeNotificationSetting(const char* field) {
    if (notificationPrefsBusy_ || uiSession_.did.empty() || notificationPrefKey_.empty()) return;
    auto key = notificationPrefKey_;
    JsonValue pref = static_cast<const JsonValue&>(notificationPrefs_)[key];
    if (!pref.has(field)) return;
    if (std::string_view(field) == "include") pref[field] = pref.str(field) == "follows" ? "all" : "follows";
    else pref[field] = !pref.boolean(field);
    notificationPrefsBusy_ = true;
    auto did = uiSession_.did;
    worker_.enqueue([this, did, key, pref = std::move(pref)] {
        if (client_.session().did != did) return;
        JsonValue prefs;
        std::string error;
        bool ok = client_.setNotificationPreference(key, pref, prefs, error);
        worker_.postToMain([this, did, key, ok, prefs = std::move(prefs), error]() mutable {
            if (uiSession_.did != did) return;
            notificationPrefsBusy_ = false;
            if (ok) notificationPrefs_[key] = std::move(prefs);
            else snackbar_.show(error.empty() ? "Could not save notification setting" : error, true);
        });
    });
}

void MoonskyApp::loadPrivacySettings() {
    if (privacyPrefsBusy_ || uiSession_.did.empty()) return;
    privacyPrefsBusy_ = true;
    auto did = uiSession_.did;
    worker_.enqueue([this, did] {
        if (client_.session().did != did) return;
        std::string chat, activity, error;
        client_.getPrivacyPreference(true, chat, error);
        client_.getPrivacyPreference(false, activity, error);
        bool limited = false;
        bool visibilityLoaded = client_.getLoggedOutVisibility(limited, error);
        worker_.postToMain([this, did, chat, activity, visibilityLoaded, limited] {
            if (uiSession_.did != did) return;
            privacyPrefsBusy_ = false;
            if (!chat.empty()) chatPrivacy_ = chat;
            if (!activity.empty()) activityPrivacy_ = activity;
            if (visibilityLoaded) loggedOutLimit_ = limited;
            if (chat.empty() || activity.empty() || !visibilityLoaded) {
                snackbar_.show("Some privacy settings could not be loaded", true);
            }
        });
    });
}

void MoonskyApp::changePrivacySetting(bool chat) {
    if (privacyPrefsBusy_ || uiSession_.did.empty()) return;
    const auto& current = chat ? chatPrivacy_ : activityPrivacy_;
    if (current.empty()) { loadPrivacySettings(); return; }
    std::string value;
    if (chat) value = current == "following" ? "all" : current == "all" ? "none" : "following";
    else value = current == "followers" ? "mutuals" : current == "mutuals" ? "none" : "followers";
    privacyPrefsBusy_ = true;
    auto did = uiSession_.did;
    worker_.enqueue([this, did, chat, value] {
        if (client_.session().did != did) return;
        std::string error;
        bool ok = chat ? client_.setChatAllowIncoming(value, error) : client_.setActivitySubscriptions(value, error);
        worker_.postToMain([this, did, chat, value, ok, error] {
            if (uiSession_.did != did) return;
            privacyPrefsBusy_ = false;
            if (ok) (chat ? chatPrivacy_ : activityPrivacy_) = value;
            else snackbar_.show(error.empty() ? "Could not save privacy setting" : error, true);
        });
    });
}

void MoonskyApp::toggleLoggedOutVisibility() {
    if (privacyPrefsBusy_ || uiSession_.did.empty()) return;
    if (!loggedOutLimit_.has_value()) { loadPrivacySettings(); return; }
    privacyPrefsBusy_ = true;
    bool limited = !*loggedOutLimit_;
    auto did = uiSession_.did;
    worker_.enqueue([this, did, limited] {
        if (client_.session().did != did) return;
        std::string error;
        bool ok = client_.setLoggedOutVisibility(limited, error);
        worker_.postToMain([this, did, limited, ok, error] {
            if (uiSession_.did != did) return;
            privacyPrefsBusy_ = false;
            if (ok) loggedOutLimit_ = limited;
            else snackbar_.show(error.empty() ? "Could not save visibility settings" : error, true);
        });
    });
}

void MoonskyApp::loadAppPasswords() {
    if (appPasswordsBusy_ || uiSession_.did.empty()) return;
    appPasswordsBusy_ = true;
    auto did = uiSession_.did;
    worker_.enqueue([this, did] {
        if (client_.session().did != did) return;
        std::vector<std::string> names;
        std::string error;
        bool ok = client_.listAppPasswords(names, error);
        worker_.postToMain([this, did, ok, names = std::move(names), error]() mutable {
            if (uiSession_.did != did) return;
            appPasswordsBusy_ = false;
            if (ok) appPasswordNames_ = std::move(names);
            else snackbar_.show(error.empty() ? "Could not load app passwords" : error, true);
        });
    });
}

void MoonskyApp::changeAppPassword(bool allowMessages, const std::string& revoke) {
    if (appPasswordsBusy_ || uiSession_.did.empty()) return;
    std::string name;
    const bool removing = !revoke.empty();
    const std::string prompt = removing ? "Type " + revoke + " to revoke"
        : allowMessages ? "App password name (allows DM access)" : "App password name";
    if (!InputManager::promptText(prompt, name, 64) || name.empty() || (removing && name != revoke)) return;
    appPasswordsBusy_ = true;
    auto did = uiSession_.did;
    worker_.enqueue([this, did, name, allowMessages, removing] {
        if (client_.session().did != did) return;
        std::string password, error;
        bool ok = removing ? client_.revokeAppPassword(name, error)
                           : client_.createAppPassword(name, allowMessages, password, error);
        worker_.postToMain([this, did, removing, ok, password = std::move(password), error]() mutable {
            if (uiSession_.did != did) return;
            appPasswordsBusy_ = false;
            if (!ok) {
                snackbar_.show(error.empty() ? "App password change failed" : error, true);
                return;
            }
            if (!removing) newAppPassword_ = std::move(password);
            loadAppPasswords();
        });
    });
}

void MoonskyApp::updateSettings(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        if (!notificationPrefKey_.empty()) {
            notificationPrefKey_.clear();
            settingsSelectedIdx_ = 0;
            settingsScroll_ = {};
        } else if (settingsPage_ == SettingsPage::Main) {
            popScreen();
        } else if (settingsPage_ == SettingsPage::AppPasswords) {
            openSettingsPage(SettingsPage::Privacy);
        } else {
            bool inContent = settingsPage_ == SettingsPage::Following ||
                             settingsPage_ == SettingsPage::Threads || settingsPage_ == SettingsPage::Feeds;
            openSettingsPage(inContent ? SettingsPage::Content : SettingsPage::Main);
        }
        return;
    }

    auto rows = settingsRows();
    if (rows.empty()) return;
    int count = static_cast<int>(rows.size());
    const float height = Renderer::kBotH - kListTop;
    settingsScroll_.setBounds(count * kRowSpacing, height);
    settingsSelectedIdx_ = std::clamp(settingsSelectedIdx_, 0, count - 1);
    if (in.navDown || in.navUp) {
        settingsSelectedIdx_ = (settingsSelectedIdx_ + (in.navDown ? 1 : count - 1)) % count;
        float y = settingsSelectedIdx_ * kRowSpacing;
        settingsScroll_.ensureVisible(y, y + kRowHeight, 3.0f);
    }
    if (settingsScroll_.maxScroll() > 0.0f) {
        if (in.touchDown && in.touchY >= kListTop) settingsScroll_.beginDrag(in.touchY);
        else if (in.touchHeld && settingsScroll_.isDragging()) settingsScroll_.updateDrag(in.touchY, dt);
        else if (in.touchUp && settingsScroll_.isDragging()) settingsScroll_.endDrag();
        settingsScroll_.scrollBy(-in.cpadY * 240.0f * dt);
    }
    settingsScroll_.update(dt);
    int activate = in.pressedA() ? settingsSelectedIdx_ : -1;
    if (in.tapped && in.tapY >= kListTop && in.tapX >= 10.0f && in.tapX <= Renderer::kBotW - 10.0f) {
        float y = in.tapY - kListTop + settingsScroll_.offset();
        int row = static_cast<int>(y / kRowSpacing);
        if (y >= 0 && row < count && y - row * kRowSpacing <= kRowHeight) {
            settingsSelectedIdx_ = row;
            activate = row;
        }
    }
    if (activate >= 0 && rows[activate].activate) rows[activate].activate();
}

void MoonskyApp::renderSettingsTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, settingsPageName(), uiSession_.handle, isNew3ds_,
                                 updateChecking_ || notificationPrefsBusy_ || privacyPrefsBusy_ || appPasswordsBusy_);
    renderer_.drawGradientRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 70.0f,
                               theme_.heroGradTop, theme_.heroGradBottom);
    uint32_t hero = lerpColor(theme_.heroGradTop, theme_.heroGradBottom, 0.5f);
    renderer_.drawMoonLogo(44.0f, 65.0f, 17.0f, elapsedSec_ * 2.0f, rgbHex(0xFFFFFF), hero);
    const char* title = settingsPageName();
    for (const auto& kind : kNotificationKinds) {
        if (notificationPrefKey_ == kind.key) title = kind.title;
    }
    renderer_.drawText(title, 76.0f, 53.0f, M3ETheme::typography().headline, rgbHex(0xFFFFFF), true);

    if (settingsPage_ == SettingsPage::About || settingsPage_ == SettingsPage::Content) {
        renderer_.drawText("Moonsky3DS v" + std::string(kAppVersion), 24.0f, 116.0f, 0.42f, theme_.onSurface);
        renderer_.drawText("Image cache: " + (settingsCacheClearing_ ? "Clearing..." : settingsCacheSize_),
                           24.0f, 146.0f, 0.37f, theme_.onSurfaceVariant);
    }
    if (settingsPage_ == SettingsPage::Account) {
        renderer_.drawTextTruncated("@" + uiSession_.handle, 24.0f, 116.0f, 350.0f, 0.45f, theme_.onSurface);
        renderer_.drawTextTruncated(uiSession_.pdsUrl, 24.0f, 146.0f, 350.0f, 0.37f, theme_.onSurfaceVariant);
    }
    if (settingsPage_ == SettingsPage::Help) {
        renderer_.drawText("Bluesky support: bsky.social/about/support", 24.0f, 116.0f, 0.37f, theme_.onSurface);
        renderer_.drawText("Moonsky3DS: github.com/anon-uk/Moonsky3DS", 24.0f, 142.0f, 0.37f, theme_.onSurface);
        renderer_.drawText("D-Pad or touch to navigate. Press B to go back.", 24.0f, 168.0f, 0.37f, theme_.onSurface);
    }
    if (settingsPage_ == SettingsPage::Privacy) {
        renderer_.drawWrappedText("Visibility requests apply to apps that honor them. Public posts may still appear elsewhere.",
                                  24.0f, 116.0f, 350.0f, 0.37f, theme_.onSurface, 3);
    }
    if (settingsPage_ == SettingsPage::AppPasswords && !newAppPassword_.empty()) {
        renderer_.drawText("Copy your new app password before leaving.", 24.0f, 115.0f, 0.38f, theme_.onSurface);
        renderer_.drawText(newAppPassword_, 24.0f, 145.0f, 0.57f, theme_.primary, true);
    }
    if (settingsPage_ == SettingsPage::Feeds && userPrefs_.savedFeeds.empty()) {
        renderer_.drawText("Find more feeds in Explore.", 24.0f, 116.0f, 0.39f, theme_.onSurface);
    }
}

void MoonskyApp::renderSettingsBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, settingsPageName(), true, IconType::Settings, false,
                                 updateChecking_, elapsedSec_);
    renderer_.pushClip(0, kListTop, Renderer::kBotW, Renderer::kBotH - kListTop);
    auto rows = settingsRows();
    for (size_t i = 0; i < rows.size(); ++i) {
        float y = kListTop + i * kRowSpacing - settingsScroll_.offset();
        if (y + kRowHeight <= kListTop) continue;
        if (y >= Renderer::kBotH) break;
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, y, Renderer::kBotW - 20.0f, kRowHeight},
                                  rows[i].label, ButtonStyle::Tonal, i == static_cast<size_t>(settingsSelectedIdx_));
    }
    renderer_.popClip();
}

} // namespace moonsky
