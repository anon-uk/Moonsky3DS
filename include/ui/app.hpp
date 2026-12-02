#pragma once

#include "atproto/client.hpp"
#include "atproto/moderation.hpp"
#include "core/storage.hpp"
#include "core/thread_pool.hpp"
#include "core/updater.hpp"
#include "core/version.hpp"
#include "ui/components.hpp"
#include "ui/image_cache.hpp"
#include "ui/input.hpp"
#include "ui/m3e_motion.hpp"
#include "ui/m3e_theme.hpp"
#include "ui/renderer.hpp"
#include "ui/video_player.hpp"

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace moonsky {

enum class AppScreen {
    Login,
    LoginOptions,
    LoginTwoFactor,
    MainTabs,
    Thread,
    UserProfile,
    ChatRoom,
    Composer,
    SdFilePicker,
    MediaLightbox,
    VideoPlayer,
    Bookmarks,
    Lists,
    ListDetail,
    StarterPackDetail,
    ActorList,
    Moderation,
    Settings,
    Updater,
    EditProfile,
    PostActions,
    ReportSheet
};

struct AppSettings {
    ThemeMode themeMode = ThemeMode::BlueDark;
    BlueAccent accent = BlueAccent::BlueskyAzure;
    MotionScheme motionScheme = MotionScheme::Expressive;
    bool wideTopScreen = true; // 800px wide mode on New 3DS top screen
    bool showAdultContentWarnings = true;
    bool showExternalPreviews = true;
    bool showTrendingTopics = true;
    bool showNotificationBadges = true;
    std::string postLanguage = "en";
    std::string contentLanguage;
    bool largePostText = false;
    bool largerAltBadges = false;
    bool requireAltText = false;
    bool animateGifs = true;
    bool threadTreeView = true;
};

struct FeedTabEntry {
    std::string id;
    std::string label;
    std::string type;  // "timeline", "feed", "list"
    std::string uri;
};

class MoonskyApp {
public:
    MoonskyApp();
    ~MoonskyApp();

    bool init();
    void shutdown();
    bool tick(); // Returns false when app should exit
    bool shouldRelaunchCia() const { return relaunchAfterExit_; }

private:
    // Core subsystems
    Renderer renderer_;
    WorkerQueue worker_;      // Dedicated to snappy Bluesky API requests
    WorkerQueue imageWorker_; // Dedicated to async image/GIF downloads & decodes
    ImageCache imageCache_;
    VideoPlayer videoPlayer_;
    InputManager input_;
    BlueskyClient client_;
    Session uiSession_; // Main-thread safe snapshot of active session

    bool isNew3ds_ = false;
    bool running_ = true;
    bool relaunchAfterExit_ = false;
    uint64_t lastFrameMs_ = 0;
    float elapsedSec_ = 0.0f;
    std::atomic<uint32_t> feedRequestGen_{0};
    uint32_t profileRequestGen_ = 0;
    uint32_t searchRequestGen_ = 0;

    // In-app updater state
    UpdateInfo updateInfo_;
    UpdateProgress updateProgress_;
    bool updateChecking_ = false;
    bool updateInstalling_ = false;
    bool updateDone_ = false;
    bool updateDoneAsCia_ = false;
    std::string updateError_;
    int loginOptSel_ = 0;

    // Theme & Expressive Motion state
    AppSettings settings_;
    M3EColorScheme theme_;
    MorphingLoaderState loader_;
    SnackbarState snackbar_;
    RippleEffect touchRipple_;

    SpringValue navIndicator_{0.0f, SpringToken::SpatialFast};
    SpringValue screenSlide_{0.0f, SpringToken::SpatialDefault};
    SpringValue fabScale_{1.0f, SpringToken::SpatialFast};
    SpringValue likePop_{1.0f, SpringToken::SpatialFast};
    SpringValue repostPop_{1.0f, SpringToken::SpatialFast};
    SpringValue modalSlide_{240.0f, SpringToken::SpatialDefault};

    // Navigation stack
    std::vector<AppScreen> screenStack_;
    AppScreen currentScreen() const { return screenStack_.empty() ? AppScreen::Login : screenStack_.back(); }
    void pushScreen(AppScreen s);
    void popScreen();
    void resetToScreen(AppScreen s);

    // Multi-account persistence
    std::vector<Session> accounts_;
    UserPreferences userPrefs_;
    bool userPreferencesReady_ = false;
    std::vector<ComposeDraft> savedDrafts_;
    int unreadNotifCount_ = 0;
    int unreadChatCount_ = 0;
    float pollTimer_ = 0.0f;

    // Login screen fields
    std::string loginPds_ = "https://bsky.social";
    std::string loginIdent_;
    std::string loginPass_;
    std::string login2fa_;
    bool loginInsecureTls_ = false;
    int loginSelectedIdx_ = 0;

    // Main tab state
    MainTab activeTab_ = MainTab::Home;
    bool loading_ = false;
    std::string statusBanner_;

    // Home Feeds state
    std::vector<FeedTabEntry> homeFeeds_;
    int activeHomeFeedIdx_ = 0;
    std::vector<PostView> homePosts_;
    std::vector<float> homePostOffsets_{6.0f}; // Card starts followed by the end of the list.
    std::string homeCursor_;
    std::string homeCursorFeedId_;
    bool homeLoading_ = false;
    int homeSelectedIdx_ = 0;
    KineticScroller homeScroll_;
    float topShowcaseScroll_ = 0.0f;
    float topShowcaseMaxScroll_ = 0.0f;

    // Explore / Search state
    int exploreSubTab_ = 0; // 0=Trends, 1=Posts, 2=People, 3=Feeds, 4=Suggested
    std::string searchQuery_;
    std::string searchSort_ = "top"; // top or latest
    std::vector<TrendItem> trends_;
    std::vector<PostView> searchPosts_;
    std::string searchPostsCursor_;
    std::vector<ActorProfile> searchActors_;
    std::vector<FeedGenerator> suggestedFeeds_;
    std::vector<ActorProfile> suggestedActors_;
    int exploreSelectedIdx_ = 0;
    KineticScroller exploreScroll_;

    // Chat / DM state
    int chatSubTab_ = 0; // 0=Inbox, 1=Requests
    std::vector<ChatConvo> convos_;
    int chatSelectedIdx_ = 0;
    KineticScroller chatListScroll_;
    ChatConvo activeConvo_;
    std::vector<ChatMessage> activeMessages_;
    int msgSelectedIdx_ = 0;
    KineticScroller chatMsgScroll_;

    // Notifications state
    int notifSubTab_ = 0; // 0=All, 1=Mentions, 2=Follows, 3=Likes/Reposts
    std::vector<NotificationItem> notifications_;
    std::string notifCursor_;
    int notifSelectedIdx_ = 0;
    KineticScroller notifScroll_;

    // Own & Viewed User Profile state
    ActorProfile myProfile_;
    ActorProfile viewedProfile_;
    bool viewingOwnProfile_ = true;
    int profileSubTab_ = 0; // 0=Posts, 1=Replies, 2=Media, 3=Videos, 4=Likes, 5=Feeds, 6=Lists, 7=StarterPacks
    std::vector<PostView> profilePosts_;
    std::string profileCursor_;
    std::vector<FeedGenerator> profileFeeds_;
    std::vector<GraphList> profileLists_;
    std::vector<StarterPack> profileStarterPacks_;
    int profileSelectedIdx_ = 0;
    KineticScroller profileScroll_;

    // Edit Profile fields
    std::string editDisplayName_;
    std::string editBio_;
    std::string editAvatarPath_;
    std::string editBannerPath_;

    // Thread View state
    std::string threadUri_;
    std::vector<ThreadItem> threadItems_;
    int threadSelectedIdx_ = 0;
    KineticScroller threadScroll_;

    // Bookmarks state
    std::vector<PostView> bookmarks_;
    std::string bookmarksCursor_;
    int bookmarksSelectedIdx_ = 0;
    KineticScroller bookmarksScroll_;

    // Lists & Starter Pack detail state
    std::vector<GraphList> myLists_;
    int listsSelectedIdx_ = 0;
    KineticScroller listsScroll_;
    GraphList activeList_;
    int listDetailTab_ = 0; // 0=Feed, 1=Members
    std::vector<PostView> listDetailPosts_;
    std::vector<ActorProfile> listDetailMembers_;
    int listDetailSel_ = 0;
    KineticScroller listDetailScroll_;

    StarterPack activeStarterPack_;
    int starterPackSel_ = 0;
    KineticScroller starterPackScroll_;

    // Generic Actor List state (Followers / Following / Liked By / Reposted By / Mutes / Blocks)
    std::string actorListTitle_;
    std::string actorListKind_;
    std::string actorListTarget_;
    std::vector<ActorProfile> actorListItems_;
    std::string actorListCursor_;
    int actorListSel_ = 0;
    KineticScroller actorListScroll_;

    // Composer & SD Photo Picker state
    ComposeDraft draft_;
    int composerPostIdx_ = 0;
    int composerSel_ = 0;
    KineticScroller composerScroll_;
    std::string sdPickerDir_ = "sdmc:/DCIM";
    std::vector<SdFileEntry> sdEntries_;
    int sdPickerSel_ = 0;
    KineticScroller sdPickerScroll_;
    enum class SdPickerTarget { PostImage, ProfileAvatar, ProfileBanner };
    SdPickerTarget sdPickerTarget_ = SdPickerTarget::PostImage;

    // Media Lightbox state
    std::vector<EmbedImage> lightboxImages_;
    int lightboxIdx_ = 0;
    float lightboxZoom_ = 1.0f;
    float lightboxPanX_ = 0.0f;
    float lightboxPanY_ = 0.0f;

    // Post Action Sheet & Report Sheet state
    PostView actionTargetPost_;
    int actionSheetSel_ = 0;
    std::string reportSubjectDid_;
    StrongRef reportSubjectPost_;
    int reportReasonIdx_ = 0;
    std::string reportNote_;

    // Moderation & Settings state
    int modSelectedIdx_ = 0;
    KineticScroller modScroll_;
    int settingsSelectedIdx_ = 0;
    KineticScroller settingsScroll_;
    std::string settingsCacheSize_ = "Calculating...";
    bool settingsCacheScanPending_ = false;
    bool settingsCacheClearing_ = false;
    enum class SettingsPage {
        Main, Account, Privacy, Notifications, Moderation, Content, Following,
        Threads, Feeds, Appearance, Accessibility, Languages, About, Help, AppPasswords
    };
    struct SettingsRow {
        std::string label;
        std::function<void()> activate;
    };
    SettingsPage settingsPage_ = SettingsPage::Main;
    JsonValue notificationPrefs_;
    std::string notificationPrefKey_;
    std::string chatPrivacy_;
    std::string activityPrivacy_;
    std::optional<bool> loggedOutLimit_;
    std::vector<std::string> appPasswordNames_;
    std::string newAppPassword_;
    bool notificationPrefsBusy_ = false;
    bool privacyPrefsBusy_ = false;
    bool appPasswordsBusy_ = false;

    // ---- Persistence & Bootstrap ----
    void loadLocalState();
    void saveAccounts();
    void saveSettings();
    void saveDrafts();
    void applyTheme();
    void rebuildHomeFeeds();

    // ---- Async API Operations ----
    void onLoginSuccess(const Session& s);
    void rememberSession(const Session& s);
    void performLogin();
    void switchAccount(size_t idx);
    void signOutCurrent();

    void fetchUserPreferences();
    void pushUserPreferences();
    void fetchHomeFeed(bool append = false);
    void fetchTrendsAndExplore();
    void performSearch(bool append = false);
    void fetchConvos();
    void openChatWithActor(const std::string& did);
    void fetchConvoMessages(const std::string& convoId);
    void sendChatMessage(const std::string& text);
    void fetchNotifications(bool append = false);
    void markNotificationsRead();
    void fetchProfile(const std::string& actor, bool isOwn);
    void fetchProfileContent(bool append = false);
    void openThread(const std::string& uri);
    void fetchBookmarks(bool append = false);
    void fetchMyLists();
    void openListDetail(const GraphList& list);
    void openStarterPack(const std::string& uri);
    void openActorList(const std::string& title, const std::string& kind, const std::string& target);
    void fetchActorList(bool append = false);
    void pollUnreadCounts();

    // Post mutations (optimistic UI + spring pop!)
    void toggleLike(PostView& post);
    void toggleRepost(PostView& post);
    void toggleBookmark(PostView& post);
    void toggleFollow(ActorProfile& actor);
    void publishCurrentDraft();
    void syncPostMutation(const PostView& updated);

    // Helper: open composer pre-populated for new post, reply, or quote
    void openNewPostComposer();
    void openReplyComposer(const PostView& target);
    void openQuoteComposer(const PostView& target);
    void openPostActions(const PostView& post);
    void openMediaLightbox(const std::vector<EmbedImage>& imgs, int startIdx = 0);
    void openVideoPlayer(const EmbedVideo& video);
    void openSdPicker(SdPickerTarget target);
    void refreshSdPicker();

    // ---- Update & Render Dispatch ----
    void update(float dt);
    void renderTopScreen();
    void renderBottomScreen();

    // Screen-specific Update + Top/Bottom Render methods
    // (views_feed.cpp)
    void clearHomePosts();
    void extendHomePostLayout();
    void updateHome(float dt, const InputState& in);
    void renderHomeTop();
    void renderHomeBottom();

    void updateThread(float dt, const InputState& in);
    void renderThreadTop();
    void renderThreadBottom();

    void updateBookmarks(float dt, const InputState& in);
    void renderBookmarksTop();
    void renderBookmarksBottom();

    void updateLists(float dt, const InputState& in);
    void renderListsTop();
    void renderListsBottom();

    void updateListDetail(float dt, const InputState& in);
    void renderListDetailTop();
    void renderListDetailBottom();

    void updateStarterPack(float dt, const InputState& in);
    void renderStarterPackTop();
    void renderStarterPackBottom();

    void updatePostActions(float dt, const InputState& in);
    void renderPostActionsBottom();

    void updateMediaLightbox(float dt, const InputState& in);
    void renderMediaLightboxTop();
    void renderMediaLightboxBottom();

    void updateVideoPlayer(float dt, const InputState& in);
    void renderVideoPlayerTop();
    void renderVideoPlayerBottom();

    // (views_social.cpp)
    void updateExplore(float dt, const InputState& in);
    void renderExploreTop();
    void renderExploreBottom();

    void updateChatList(float dt, const InputState& in);
    void renderChatListTop();
    void renderChatListBottom();

    void updateChatRoom(float dt, const InputState& in);
    void renderChatRoomTop();
    void renderChatRoomBottom();

    void updateNotifications(float dt, const InputState& in);
    void renderNotificationsTop();
    void renderNotificationsBottom();

    void updateProfile(float dt, const InputState& in);
    void renderProfileTop();
    void renderProfileBottom();

    void updateEditProfile(float dt, const InputState& in);
    void renderEditProfileTop();
    void renderEditProfileBottom();

    void updateActorList(float dt, const InputState& in);
    void renderActorListTop();
    void renderActorListBottom();

    // (views_compose.cpp)
    void checkForAppUpdate(bool silent);
    void startUpdateInstall();

    void updateLogin(float dt, const InputState& in);
    void renderLoginTop();
    void renderLoginBottom();

    void updateLoginOptions(float dt, const InputState& in);
    void renderLoginOptionsTop();
    void renderLoginOptionsBottom();

    void updateLoginTwoFactor(float dt, const InputState& in);
    void renderLoginTwoFactorTop();
    void renderLoginTwoFactorBottom();

    void updateUpdater(float dt, const InputState& in);
    void renderUpdaterTop();
    void renderUpdaterBottom();

    void updateComposer(float dt, const InputState& in);
    void renderComposerTop();
    void renderComposerBottom();

    void updateSdPicker(float dt, const InputState& in);
    void renderSdPickerTop();
    void renderSdPickerBottom();

    void updateModeration(float dt, const InputState& in);
    void renderModerationTop();
    void renderModerationBottom();

    void refreshSettingsCacheSize();
    void clearSettingsImageCache();
    void openSettingsPage(SettingsPage page);
    std::vector<SettingsRow> settingsRows();
    const char* settingsPageName() const;
    void loadNotificationSettings();
    void changeNotificationSetting(const char* field);
    void loadPrivacySettings();
    void changePrivacySetting(bool chat);
    void toggleLoggedOutVisibility();
    void loadAppPasswords();
    void changeAppPassword(bool allowMessages, const std::string& revoke = {});
    void updateSettings(float dt, const InputState& in);
    void renderSettingsTop();
    void renderSettingsBottom();

    void updateReportSheet(float dt, const InputState& in);
    void renderReportSheetBottom();

    // Common helpers
    void handleMainNavInput(const InputState& in);
    void switchMainTab(MainTab tab);
    std::string moderationWarningFor(const PostView& p) const;
    bool shouldFilterPost(const PostView& p) const;
};

} // namespace moonsky
