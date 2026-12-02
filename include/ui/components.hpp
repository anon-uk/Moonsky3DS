#pragma once

#include "atproto/models.hpp"
#include "ui/image_cache.hpp"
#include "ui/m3e_motion.hpp"
#include "ui/m3e_theme.hpp"
#include "ui/renderer.hpp"

#include <string>
#include <vector>

namespace moonsky {

enum class MainTab {
    Home = 0,
    Explore = 1,
    Chat = 2,
    Notifications = 3,
    Profile = 4
};

enum class ButtonStyle {
    Filled,
    Tonal,
    Outlined,
    Text,
    Danger
};

struct SnackbarState {
    std::string message;
    bool isError = false;
    float timer = 0.0f;
    SpringValue slideY{40.0f, SpringToken::SpatialFast};

    void show(const std::string& msg, bool err = false, float duration = 3.2f);
    void update(float dt);
    bool visible() const { return timer > 0.0f || slideY.value() < 36.0f; }
};

class M3EComponents {
public:
    // Top-screen status bar (time, Wi-Fi, battery, New 3DS badge, active account handle)
    static void drawStatusBar(Renderer& r, const M3EColorScheme& theme,
                              const std::string& leftTitle,
                              const std::string& rightHandle,
                              bool isNew3ds, bool busy);

    // Expressive Top App Bar for Bottom Screen (320px wide)
    static void drawTopAppBar(Renderer& r, const M3EColorScheme& theme,
                              const std::string& title,
                              bool showBack,
                              IconType rightIcon,
                              bool hasRightIcon,
                              bool loading,
                              float wavyPhase);

    // Expressive 5-destination Navigation Bar with spring-morphing blue pill indicator & badges
    static void drawNavBar(Renderer& r, const M3EColorScheme& theme,
                           MainTab activeTab,
                           float indicatorTabPos, // Spring-animated 0..4
                           int unreadNotifs,
                           int unreadChats);

    // Expressive Button (Filled/Tonal/Outlined/Text/Danger)
    static void drawButton(Renderer& r, const M3EColorScheme& theme,
                           const Rect& bounds,
                           const std::string& label,
                           ButtonStyle style,
                           bool focused = false,
                           bool hasIcon = false,
                           IconType icon = IconType::Check);

    // Expressive Material 3 Text Input Field (left-aligned label/value + leading icon + focus ring)
    static void drawTextField(Renderer& r, const M3EColorScheme& theme,
                              const Rect& bounds,
                              const std::string& value,
                              const std::string& placeholder,
                              IconType leadingIcon,
                              bool focused = false);

    // Expressive Floating Action Button (Compose) with spring scale
    static void drawFAB(Renderer& r, const M3EColorScheme& theme,
                        float cx, float cy, float size,
                        float scaleMul, IconType icon);

    // Expressive Filter/Choice Chip
    static void drawChip(Renderer& r, const M3EColorScheme& theme,
                         const Rect& bounds,
                         const std::string& label,
                         bool selected,
                         bool focused = false);

    // Expressive Toggle Switch
    static void drawSwitch(Renderer& r, const M3EColorScheme& theme,
                           float x, float y, bool on, float animT);

    // Avatar with GPU texture or expressive blue-harmonized initials badge
    static void drawAvatar(Renderer& r, ImageCache& cache, const M3EColorScheme& theme,
                           const std::string& avatarUrl, const std::string& fallbackName,
                           float x, float y, float size, bool ring = false);

    // Compact Post Card for Bottom Screen interactive list (returns card height)
    static float measurePostCardHeight(Renderer& r, const PostView& post, float cardW, bool compact = true);
    static float drawPostCard(Renderer& r, ImageCache& cache, const M3EColorScheme& theme,
                              const PostView& post, float x, float y, float w,
                              bool selected, int indentLevel = 0,
                              const std::string& modWarning = "");

    // Rich Full Post Showcase on Top Screen (400x240); returns max vertical scroll in pixels
    static float drawTopPostShowcase(Renderer& r, ImageCache& cache, const M3EColorScheme& theme,
                                     const PostView& post, float scrollY,
                                     float likePopScale, float repostPopScale,
                                     const std::string& modWarning, bool showExternalPreviews = true);

    // Snackbar overlay
    static void drawSnackbar(Renderer& r, const M3EColorScheme& theme,
                             const SnackbarState& sb, float screenW, float baseY);
};

} // namespace moonsky
