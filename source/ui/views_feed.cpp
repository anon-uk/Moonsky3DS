#include "ui/app.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace moonsky {

namespace {

// Sync selected item index to whichever item sits near the upper third of the viewport while smooth-scrolling
int findSelectedForScroll(const std::vector<float>& itemY, const std::vector<float>& itemH, float scrollOff) {
    if (itemY.empty()) return 0;
    float focusY = scrollOff + 28.0f;
    for (size_t i = 0; i < itemY.size(); ++i) {
        if (focusY <= itemY[i] + itemH[i] + 4.0f) {
            return static_cast<int>(i);
        }
    }
    return static_cast<int>(itemY.size()) - 1;
}

} // namespace

// =========================================================================
// HOME & PINNED FEEDS / LISTS
// =========================================================================

void MoonskyApp::clearHomePosts() {
    homePosts_.clear();
    homePostOffsets_.resize(1);
}

void MoonskyApp::extendHomePostLayout() {
    for (size_t i = homePostOffsets_.size() - 1; i < homePosts_.size(); ++i) {
        float height = M3EComponents::measurePostCardHeight(renderer_, homePosts_[i], Renderer::kBotW - 16.0f, true);
        homePostOffsets_.push_back(homePostOffsets_.back() + height + 6.0f);
    }
}

void MoonskyApp::updateHome(float dt, const InputState& in) {
    // Switch pinned feeds with L / R
    if (in.pressedL() && !homeFeeds_.empty()) {
        activeHomeFeedIdx_ = (activeHomeFeedIdx_ + static_cast<int>(homeFeeds_.size()) - 1) % static_cast<int>(homeFeeds_.size());
        fetchHomeFeed(false);
    } else if (in.pressedR() && !homeFeeds_.empty()) {
        activeHomeFeedIdx_ = (activeHomeFeedIdx_ + 1) % static_cast<int>(homeFeeds_.size());
        fetchHomeFeed(false);
    }

    // Compact chip strip at y: 0..32 (no redundant category header on bottom screen!)
    constexpr float listTop = 32.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;
    float viewH = listBot - listTop;

    float totalH = homePostOffsets_.back();
    if (!homeCursor_.empty()) totalH += 36.0f;
    homeScroll_.setBounds(totalH, viewH);

    // Top-right refresh icon button in the compact chip strip
    if (in.tapped && in.tapY < listTop && in.tapX > Renderer::kBotW - 34.0f) {
        touchRipple_.trigger(in.tapX, in.tapY, 22.0f);
        fetchHomeFeed(false);
        return;
    }

    // Pinned feed chips row (y: 0..31)
    if (in.tapped && in.tapY < listTop) {
        float cx = 6.0f;
        for (size_t i = 0; i < homeFeeds_.size(); ++i) {
            float cw = std::max(54.0f, renderer_.measureText(homeFeeds_[i].label, M3ETheme::typography().labelSmall) + 16.0f);
            if (cx + cw > Renderer::kBotW - 36.0f) break;
            Rect r{cx, 4.0f, cw, 22.0f};
            if (r.contains(in.tapX, in.tapY)) {
                touchRipple_.trigger(in.tapX, in.tapY, 26.0f);
                activeHomeFeedIdx_ = static_cast<int>(i);
                fetchHomeFeed(false);
                return;
            }
            cx += cw + 5.0f;
        }
        return;
    }

    // Floating Compose FAB (bottom right above navbar)
    Rect fabRect{Renderer::kBotW - 48.0f, listBot - 44.0f, 40.0f, 40.0f};
    if (in.tapped && fabRect.contains(in.tapX, in.tapY)) {
        touchRipple_.trigger(in.tapX, in.tapY, 34.0f);
        openNewPostComposer();
        return;
    }

    // Left Stick (Circle Pad) smooth bottom-screen scrolling! (C-Stick scrolls Top Screen)
    if (std::fabs(in.cpadY) > 0.01f) {
        homeScroll_.scrollBy(-in.cpadY * 290.0f * dt);
        if (!homePosts_.empty()) {
            // The next card starts 6 px after the current card ends.
            float focus = homeScroll_.offset() + 28.0f;
            auto firstEnd = homePostOffsets_.begin() + 1;
            auto end = std::lower_bound(firstEnd, homePostOffsets_.end() - 1, focus + 2.0f);
            int synced = static_cast<int>(end - firstEnd);
            if (synced != homeSelectedIdx_) {
                homeSelectedIdx_ = synced;
                topShowcaseScroll_ = 0.0f;
            }
        }
    }

    // Touch drag scrolling in feed area
    if (in.touchDown && in.touchY >= listTop && in.touchY < listBot && !fabRect.contains(in.touchX, in.touchY)) {
        homeScroll_.beginDrag(in.touchY);
    } else if (in.touchHeld && homeScroll_.isDragging()) {
        homeScroll_.updateDrag(in.touchY, dt);
    } else if (in.touchUp && homeScroll_.isDragging()) {
        homeScroll_.endDrag();
    }
    homeScroll_.update(dt);

    if (homeScroll_.pullTriggered()) {
        homeScroll_.consumePullTrigger();
        fetchHomeFeed(false);
    }

    // D-Pad discrete selection
    if (!homePosts_.empty()) {
        homeSelectedIdx_ = std::max(0, std::min(homeSelectedIdx_, static_cast<int>(homePosts_.size()) - 1));
        if (in.navDown && homeSelectedIdx_ + 1 < static_cast<int>(homePosts_.size())) {
            homeSelectedIdx_++;
            topShowcaseScroll_ = 0.0f;
            homeScroll_.ensureVisible(homePostOffsets_[homeSelectedIdx_], homePostOffsets_[homeSelectedIdx_ + 1] - 6.0f);
        } else if (in.navUp && homeSelectedIdx_ > 0) {
            homeSelectedIdx_--;
            topShowcaseScroll_ = 0.0f;
            homeScroll_.ensureVisible(homePostOffsets_[homeSelectedIdx_], homePostOffsets_[homeSelectedIdx_ + 1] - 6.0f);
        }
        // Auto paginate near bottom
        if (!homeLoading_ && !homeCursor_.empty() &&
            (homeSelectedIdx_ + 3 >= static_cast<int>(homePosts_.size()) ||
             homeScroll_.offset() + viewH >= totalH - 60.0f)) {
            fetchHomeFeed(true);
        }
    }

    // Tap on post card or Load More button
    if (in.tapped && in.tapY >= listTop && in.tapY < listBot) {
        float contentY = in.tapY - listTop + homeScroll_.offset();
        auto nextCard = std::upper_bound(homePostOffsets_.begin(), homePostOffsets_.end(), contentY);
        if (nextCard != homePostOffsets_.begin() && nextCard != homePostOffsets_.end() &&
            contentY <= *nextCard - 6.0f) {
            size_t i = static_cast<size_t>(nextCard - homePostOffsets_.begin() - 1);
            touchRipple_.trigger(in.tapX, in.tapY, 44.0f);
            if (homeSelectedIdx_ == static_cast<int>(i)) {
                if (!moderationWarningFor(homePosts_[i]).empty() && !homePosts_[i].moderationRevealed) {
                    homePosts_[i].moderationRevealed = true;
                } else {
                    openThread(homePosts_[i].uri);
                }
            } else {
                homeSelectedIdx_ = static_cast<int>(i);
                topShowcaseScroll_ = 0.0f;
            }
            return;
        }
        if (!homeCursor_.empty() && contentY > totalH - 38.0f && !homeLoading_) {
            fetchHomeFeed(true);
        }
    }

    // Physical button shortcuts on selected post
    if (!homePosts_.empty()) {
        homeSelectedIdx_ = std::max(0, std::min(homeSelectedIdx_, static_cast<int>(homePosts_.size()) - 1));
        PostView& sel = homePosts_[homeSelectedIdx_];
        if (in.pressedA()) {
            if (!moderationWarningFor(sel).empty() && !sel.moderationRevealed) {
                sel.moderationRevealed = true;
            } else {
                openThread(sel.uri);
            }
        } else if (in.pressedY()) {
            toggleLike(sel);
        } else if (in.pressedX()) {
            openPostActions(sel);
        }
    }
}

void MoonskyApp::renderHomeTop() {
    int safeFeedIdx = homeFeeds_.empty() ? 0 : std::max(0, std::min(activeHomeFeedIdx_, static_cast<int>(homeFeeds_.size()) - 1));
    std::string feedName = homeFeeds_.empty() ? "Home" : homeFeeds_[safeFeedIdx].label;
    M3EComponents::drawStatusBar(renderer_, theme_, "Moonsky · " + feedName,
                                 uiSession_.handle, isNew3ds_, homeLoading_);

    if (homePosts_.empty()) {
        if (homeLoading_) {
            renderer_.drawMorphingLoader(Renderer::kTopW * 0.5f, 118.0f, 18.0f, loader_, theme_.primary);
            renderer_.drawText("Loading " + feedName + "...", Renderer::kTopW * 0.5f, 148.0f,
                               M3ETheme::typography().titleMedium, theme_.onSurfaceVariant, true, true);
        } else {
            renderer_.drawMoonLogo(Renderer::kTopW * 0.5f, 102.0f, 22.0f, elapsedSec_ * 2.0f,
                                   theme_.primary, theme_.surface);
            renderer_.drawText("No posts in " + feedName, Renderer::kTopW * 0.5f, 142.0f,
                               M3ETheme::typography().titleLarge, theme_.onSurface, true, true);
            renderer_.drawText("Pull down or tap Refresh to load posts.", Renderer::kTopW * 0.5f, 168.0f,
                               M3ETheme::typography().labelLarge, theme_.onSurfaceVariant, false, true);
        }
        return;
    }

    int idx = std::max(0, std::min(homeSelectedIdx_, static_cast<int>(homePosts_.size()) - 1));
    const auto& post = homePosts_[idx];
    topShowcaseMaxScroll_ = M3EComponents::drawTopPostShowcase(
        renderer_, imageCache_, theme_, post, topShowcaseScroll_,
        likePop_.value(), repostPop_.value(), moderationWarningFor(post), settings_.showExternalPreviews);

    // Bottom subtle control hint bar
    renderer_.drawRect(0, Renderer::kTopH - 16.0f, Renderer::kTopW, 16.0f,
                       colorScaleAlpha(theme_.surfaceContainer, 0.92f));
    renderer_.drawText("A:Thread  Y:Like  X:Actions  L/R:Feeds  ZL/ZR:Tabs  C-Stick:Top  SELECT:Post",
                       Renderer::kTopW * 0.5f, Renderer::kTopH - 13.5f, 0.29f,
                       theme_.onSurfaceVariant, false, true);
}

void MoonskyApp::renderHomeBottom() {
    // Clean compact feed chip strip at very top (no category header text!)
    renderer_.drawRect(0, 0.0f, Renderer::kBotW, 31.0f, theme_.surfaceContainerLow);
    float cx = 6.0f;
    for (size_t i = 0; i < homeFeeds_.size(); ++i) {
        float cw = std::max(54.0f, renderer_.measureText(homeFeeds_[i].label, M3ETheme::typography().labelSmall) + 16.0f);
        if (cx + cw > Renderer::kBotW - 36.0f) break;
        M3EComponents::drawChip(renderer_, theme_, Rect{cx, 4.5f, cw, 22.0f},
                                homeFeeds_[i].label, static_cast<int>(i) == activeHomeFeedIdx_);
        cx += cw + 5.0f;
    }

    // Crisp circular refresh button on right edge
    renderer_.drawCircle(Renderer::kBotW - 17.0f, 15.5f, 11.5f, theme_.primaryContainer);
    renderer_.drawIcon(IconType::Refresh, Renderer::kBotW - 17.0f, 15.5f, 11.0f, theme_.onPrimaryContainer);

    if (homeLoading_) {
        float prog = 0.35f + 0.35f * (0.5f + 0.5f * std::sin(elapsedSec_ * 2.2f));
        renderer_.drawWavyProgress(0.0f, 30.5f, Renderer::kBotW, prog, elapsedSec_ * 4.5f,
                                   theme_.surfaceContainerHighest, theme_.primary);
    } else {
        renderer_.drawRect(0, 31.0f, Renderer::kBotW, 1.0f, theme_.outlineVariant);
    }

    // Pull-to-refresh expressive morphing loader indicator
    constexpr float listTop = 32.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;
    renderer_.pushClip(0, listTop, Renderer::kBotW, listBot - listTop);

    if (homeScroll_.pullDistance() > 8.0f) {
        float py = listTop + std::min(22.0f, homeScroll_.pullDistance() * 0.5f);
        renderer_.drawMorphingLoader(Renderer::kBotW * 0.5f, py, 8.0f, loader_, theme_.primary);
    }

    float scroll = homeScroll_.offset();
    auto firstEnd = homePostOffsets_.begin() + 1;
    auto visibleEnd = std::lower_bound(firstEnd, homePostOffsets_.end(), scroll - 10.0f + 6.0f);
    size_t first = static_cast<size_t>(visibleEnd - firstEnd);
    for (size_t i = first; i < homePosts_.size(); ++i) {
        float y = listTop + homePostOffsets_[i] - scroll;
        if (y > listBot + 10.0f) break;
        M3EComponents::drawPostCard(renderer_, imageCache_, theme_, homePosts_[i],
                                    8.0f, y, Renderer::kBotW - 16.0f,
                                    static_cast<int>(i) == homeSelectedIdx_, 0,
                                    moderationWarningFor(homePosts_[i]));
    }

    float y = listTop + homePostOffsets_.back() - scroll;
    if (!homeCursor_.empty() && y <= listBot + 20.0f) {
        M3EComponents::drawButton(renderer_, theme_, Rect{70.0f, y + 2.0f, 180.0f, 26.0f},
                                  homeLoading_ ? "Loading..." : "Load More Posts", ButtonStyle::Tonal);
    }

    renderer_.popClip();

    // Floating M3E Compose Button
    M3EComponents::drawFAB(renderer_, theme_, Renderer::kBotW - 28.0f, listBot - 24.0f,
                           36.0f, fabScale_.value(), IconType::Compose);
}

// =========================================================================
// POST THREAD VIEW
// =========================================================================

void MoonskyApp::updateThread(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 38.0f) {
        openThread(threadUri_);
        return;
    }

    constexpr float listTop = 36.0f;
    constexpr float listBot = Renderer::kBotH - 36.0f;
    std::vector<float> itemY, itemH;
    itemY.reserve(threadItems_.size());
    itemH.reserve(threadItems_.size());
    float totalH = 6.0f;
    for (const auto& ti : threadItems_) {
        int indent = settings_.threadTreeView ? std::clamp(ti.depth, 0, 3) : 0;
        float h = (ti.notFound || ti.blocked)
                      ? 30.0f
                      : M3EComponents::measurePostCardHeight(renderer_, ti.post, Renderer::kBotW - 16.0f - indent * 10.0f, true);
        itemY.push_back(totalH);
        itemH.push_back(h);
        totalH += h + 6.0f;
    }
    threadScroll_.setBounds(totalH, listBot - listTop);

    // Left Stick smooth bottom-screen scrolling (C-Stick scrolls Top Screen)
    if (std::fabs(in.cpadY) > 0.01f) {
        threadScroll_.scrollBy(-in.cpadY * 290.0f * dt);
        if (!threadItems_.empty()) {
            int synced = findSelectedForScroll(itemY, itemH, threadScroll_.offset());
            if (synced != threadSelectedIdx_) {
                threadSelectedIdx_ = synced;
                topShowcaseScroll_ = 0.0f;
            }
        }
    }

    // Bottom quick Reply / Actions bar
    if (in.tapped && in.tapY >= listBot) {
        if (!threadItems_.empty()) {
            int safeIdx = std::max(0, std::min(threadSelectedIdx_, static_cast<int>(threadItems_.size()) - 1));
            const auto& sel = threadItems_[safeIdx];
            if (!sel.notFound && !sel.blocked) {
                if (in.tapX < 185.0f) openReplyComposer(sel.post);
                else if (in.tapX < 252.0f) toggleLike(threadItems_[safeIdx].post);
                else openPostActions(sel.post);
            }
        }
        return;
    }

    if (in.touchDown && in.touchY >= listTop && in.touchY < listBot) threadScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && threadScroll_.isDragging()) threadScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && threadScroll_.isDragging()) threadScroll_.endDrag();
    threadScroll_.update(dt);

    if (!threadItems_.empty()) {
        threadSelectedIdx_ = std::max(0, std::min(threadSelectedIdx_, static_cast<int>(threadItems_.size()) - 1));
        if (in.navDown && threadSelectedIdx_ + 1 < static_cast<int>(threadItems_.size())) {
            threadSelectedIdx_++;
            topShowcaseScroll_ = 0.0f;
            threadScroll_.ensureVisible(itemY[threadSelectedIdx_], itemY[threadSelectedIdx_] + itemH[threadSelectedIdx_]);
        } else if (in.navUp && threadSelectedIdx_ > 0) {
            threadSelectedIdx_--;
            topShowcaseScroll_ = 0.0f;
            threadScroll_.ensureVisible(itemY[threadSelectedIdx_], itemY[threadSelectedIdx_] + itemH[threadSelectedIdx_]);
        }
        if (in.tapped && in.tapY >= listTop && in.tapY < listBot) {
            float cy = in.tapY - listTop + threadScroll_.offset();
            for (size_t i = 0; i < threadItems_.size(); ++i) {
                if (cy >= itemY[i] && cy <= itemY[i] + itemH[i]) {
                    if (threadSelectedIdx_ == static_cast<int>(i) && !threadItems_[i].notFound && !threadItems_[i].blocked) {
                        openPostActions(threadItems_[i].post);
                    } else {
                        threadSelectedIdx_ = static_cast<int>(i);
                        topShowcaseScroll_ = 0.0f;
                    }
                    break;
                }
            }
        }
        auto& cur = threadItems_[threadSelectedIdx_];
        if (!cur.notFound && !cur.blocked) {
            if (in.pressedA()) openReplyComposer(cur.post);
            else if (in.pressedY()) toggleLike(cur.post);
            else if (in.pressedX()) openPostActions(cur.post);
        }
    }
}

void MoonskyApp::renderThreadTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Post Thread", uiSession_.handle, isNew3ds_, loading_);
    if (threadItems_.empty()) {
        renderer_.drawMorphingLoader(Renderer::kTopW * 0.5f, 120.0f, 16.0f, loader_, theme_.primary);
        return;
    }
    int idx = std::max(0, std::min(threadSelectedIdx_, static_cast<int>(threadItems_.size()) - 1));
    const auto& ti = threadItems_[idx];
    if (ti.notFound || ti.blocked) {
        renderer_.drawText(ti.blocked ? "Blocked post" : "Post not found", Renderer::kTopW * 0.5f, 110.0f,
                           M3ETheme::typography().titleLarge, theme_.onSurfaceVariant, true, true);
        return;
    }
    topShowcaseMaxScroll_ = M3EComponents::drawTopPostShowcase(
        renderer_, imageCache_, theme_, ti.post, topShowcaseScroll_,
        likePop_.value(), repostPop_.value(), moderationWarningFor(ti.post), settings_.showExternalPreviews);
    renderer_.drawRect(0, Renderer::kTopH - 16.0f, Renderer::kTopW, 16.0f, colorScaleAlpha(theme_.surfaceContainer, 0.92f));
    renderer_.drawText("A:Reply  Y:Like  X:Actions/Video  B:Back  C-Stick:Top",
                       Renderer::kTopW * 0.5f, Renderer::kTopH - 13.5f, 0.31f, theme_.onSurfaceVariant, false, true);
}

void MoonskyApp::renderThreadBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Thread", true, IconType::Refresh, true, loading_, elapsedSec_);
    constexpr float listTop = 36.0f;
    constexpr float listBot = Renderer::kBotH - 36.0f;
    renderer_.pushClip(0, listTop, Renderer::kBotW, listBot - listTop);

    float y = listTop + 6.0f - threadScroll_.offset();
    for (size_t i = 0; i < threadItems_.size(); ++i) {
        const auto& ti = threadItems_[i];
        if (ti.notFound || ti.blocked) {
            if (y + 30.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 28.0f, 10.0f, theme_.surfaceContainerHigh);
                renderer_.drawText(ti.blocked ? "Blocked post" : "Deleted or missing post",
                                   18.0f, y + 7.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
            }
            y += 34.0f;
            continue;
        }
        int indent = settings_.threadTreeView ? std::clamp(ti.depth, 0, 3) : 0;
        float h = M3EComponents::measurePostCardHeight(renderer_, ti.post, Renderer::kBotW - 16.0f - indent * 10.0f, true);
        if (y + h >= listTop - 10.0f && y <= listBot + 10.0f) {
            M3EComponents::drawPostCard(renderer_, imageCache_, theme_, ti.post,
                                        8.0f, y, Renderer::kBotW - 16.0f,
                                        static_cast<int>(i) == threadSelectedIdx_, indent,
                                        moderationWarningFor(ti.post));
        }
        y += h + 6.0f;
    }
    renderer_.popClip();

    // Expressive Reply Floating Toolbar at bottom
    renderer_.drawRect(0, listBot, Renderer::kBotW, 36.0f, theme_.surfaceContainer);
    renderer_.drawRect(0, listBot, Renderer::kBotW, 1.0f, theme_.outlineVariant);
    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, listBot + 5.0f, 174.0f, 26.0f},
                              "Write a reply...", ButtonStyle::Tonal, false, true, IconType::Reply);
    M3EComponents::drawButton(renderer_, theme_, Rect{188.0f, listBot + 5.0f, 60.0f, 26.0f},
                              "Like", ButtonStyle::Outlined, false, true, IconType::Heart);
    M3EComponents::drawButton(renderer_, theme_, Rect{254.0f, listBot + 5.0f, 58.0f, 26.0f},
                              "More", ButtonStyle::Filled, false, true, IconType::More);
}

// =========================================================================
// BOOKMARKS (SAVED POSTS)
// =========================================================================

void MoonskyApp::updateBookmarks(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 38.0f) {
        fetchBookmarks(false);
        return;
    }
    constexpr float listTop = 36.0f;
    constexpr float listBot = Renderer::kBotH;
    std::vector<float> itemY, itemH;
    float totalH = 6.0f;
    for (const auto& p : bookmarks_) {
        float h = M3EComponents::measurePostCardHeight(renderer_, p, Renderer::kBotW - 16.0f, true);
        itemY.push_back(totalH);
        itemH.push_back(h);
        totalH += h + 6.0f;
    }
    bookmarksScroll_.setBounds(totalH, listBot - listTop);

    if (std::fabs(in.cpadY) > 0.01f) {
        bookmarksScroll_.scrollBy(-in.cpadY * 290.0f * dt);
        if (!bookmarks_.empty()) {
            bookmarksSelectedIdx_ = findSelectedForScroll(itemY, itemH, bookmarksScroll_.offset());
        }
    }

    if (in.touchDown && in.touchY >= listTop) bookmarksScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && bookmarksScroll_.isDragging()) bookmarksScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && bookmarksScroll_.isDragging()) bookmarksScroll_.endDrag();
    bookmarksScroll_.update(dt);

    if (!bookmarks_.empty()) {
        bookmarksSelectedIdx_ = std::max(0, std::min(bookmarksSelectedIdx_, static_cast<int>(bookmarks_.size()) - 1));
        if (in.navDown && bookmarksSelectedIdx_ + 1 < static_cast<int>(bookmarks_.size())) {
            bookmarksSelectedIdx_++;
            bookmarksScroll_.ensureVisible(itemY[bookmarksSelectedIdx_], itemY[bookmarksSelectedIdx_] + itemH[bookmarksSelectedIdx_]);
        } else if (in.navUp && bookmarksSelectedIdx_ > 0) {
            bookmarksSelectedIdx_--;
            bookmarksScroll_.ensureVisible(itemY[bookmarksSelectedIdx_], itemY[bookmarksSelectedIdx_] + itemH[bookmarksSelectedIdx_]);
        }
        if (in.tapped && in.tapY >= listTop) {
            float cy = in.tapY - listTop + bookmarksScroll_.offset();
            for (size_t i = 0; i < bookmarks_.size(); ++i) {
                if (cy >= itemY[i] && cy <= itemY[i] + itemH[i]) {
                    if (bookmarksSelectedIdx_ == static_cast<int>(i)) openThread(bookmarks_[i].uri);
                    else bookmarksSelectedIdx_ = static_cast<int>(i);
                    break;
                }
            }
        }
        if (in.pressedA()) openThread(bookmarks_[bookmarksSelectedIdx_].uri);
        else if (in.pressedY()) toggleLike(bookmarks_[bookmarksSelectedIdx_]);
        else if (in.pressedX()) openPostActions(bookmarks_[bookmarksSelectedIdx_]);
    }
}

void MoonskyApp::renderBookmarksTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Saved Bookmarks", uiSession_.handle, isNew3ds_, loading_);
    if (bookmarks_.empty()) {
        renderer_.drawIcon(IconType::Bookmark, Renderer::kTopW * 0.5f, 105.0f, 32.0f, theme_.primary);
        renderer_.drawText("No saved bookmarks yet", Renderer::kTopW * 0.5f, 136.0f,
                           M3ETheme::typography().titleLarge, theme_.onSurface, true, true);
        return;
    }
    int idx = std::max(0, std::min<int>(bookmarksSelectedIdx_, static_cast<int>(bookmarks_.size()) - 1));
    topShowcaseMaxScroll_ = M3EComponents::drawTopPostShowcase(
        renderer_, imageCache_, theme_, bookmarks_[idx],
        topShowcaseScroll_, likePop_.value(), repostPop_.value(), "", settings_.showExternalPreviews);
}

void MoonskyApp::renderBookmarksBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Bookmarks", true, IconType::Refresh, true, loading_, elapsedSec_);
    renderer_.pushClip(0, 36.0f, Renderer::kBotW, Renderer::kBotH - 36.0f);
    float y = 42.0f - bookmarksScroll_.offset();
    for (size_t i = 0; i < bookmarks_.size(); ++i) {
        float h = M3EComponents::measurePostCardHeight(renderer_, bookmarks_[i], Renderer::kBotW - 16.0f, true);
        if (y + h >= 26.0f && y <= Renderer::kBotH + 10.0f) {
            M3EComponents::drawPostCard(renderer_, imageCache_, theme_, bookmarks_[i],
                                        8.0f, y, Renderer::kBotW - 16.0f,
                                        static_cast<int>(i) == bookmarksSelectedIdx_);
        }
        y += h + 6.0f;
    }
    renderer_.popClip();
}

// =========================================================================
// LISTS & LIST DETAIL
// =========================================================================

void MoonskyApp::updateLists(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    // Create new list (+ button top right)
    if (in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 38.0f) {
        std::string name, desc;
        if (InputManager::promptText("New List Name", name, 64) && !name.empty()) {
            InputManager::promptText("Description (optional)", desc, 200);
            loading_ = true;
            worker_.enqueue([this, name, desc]() {
                std::string uri, err;
                bool ok = client_.createList(name, desc, false, uri, err);
                worker_.postToMain([this, ok, err]() {
                    loading_ = false;
                    if (ok) {
                        snackbar_.show("List created!");
                        fetchMyLists();
                    } else {
                        snackbar_.show("Create list failed: " + err, true);
                    }
                });
            });
        }
        return;
    }

    listsScroll_.setBounds(myLists_.size() * 54.0f + 16.0f, Renderer::kBotH - 36.0f);
    if (std::fabs(in.cpadY) > 0.01f) {
        listsScroll_.scrollBy(-in.cpadY * 260.0f * dt);
        if (!myLists_.empty()) {
            int idx = static_cast<int>((listsScroll_.offset() + 20.0f) / 54.0f);
            listsSelectedIdx_ = std::max(0, std::min(idx, static_cast<int>(myLists_.size()) - 1));
        }
    }
    if (in.touchDown && in.touchY >= 36.0f) listsScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && listsScroll_.isDragging()) listsScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && listsScroll_.isDragging()) listsScroll_.endDrag();
    listsScroll_.update(dt);

    if (!myLists_.empty()) {
        listsSelectedIdx_ = std::max(0, std::min(listsSelectedIdx_, static_cast<int>(myLists_.size()) - 1));
        if (in.navDown && listsSelectedIdx_ + 1 < static_cast<int>(myLists_.size())) {
            listsSelectedIdx_++;
            listsScroll_.ensureVisible(listsSelectedIdx_ * 54.0f, (listsSelectedIdx_ + 1) * 54.0f);
        } else if (in.navUp && listsSelectedIdx_ > 0) {
            listsSelectedIdx_--;
            listsScroll_.ensureVisible(listsSelectedIdx_ * 54.0f, (listsSelectedIdx_ + 1) * 54.0f);
        }
        if (in.pressedA()) openListDetail(myLists_[listsSelectedIdx_]);
        if (in.tapped && in.tapY >= 36.0f) {
            int idx = static_cast<int>((in.tapY - 40.0f + listsScroll_.offset()) / 54.0f);
            if (idx >= 0 && idx < static_cast<int>(myLists_.size())) {
                listsSelectedIdx_ = idx;
                openListDetail(myLists_[idx]);
            }
        }
    }
}

void MoonskyApp::renderListsTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Your Lists", uiSession_.handle, isNew3ds_, loading_);
    if (myLists_.empty()) {
        renderer_.drawIcon(IconType::List, Renderer::kTopW * 0.5f, 104.0f, 32.0f, theme_.primary);
        renderer_.drawText("No lists yet", Renderer::kTopW * 0.5f, 136.0f,
                           M3ETheme::typography().titleLarge, theme_.onSurface, true, true);
        renderer_.drawText("Tap + on the bottom screen to create a User or Mod List.",
                           Renderer::kTopW * 0.5f, 158.0f, M3ETheme::typography().labelLarge,
                           theme_.onSurfaceVariant, false, true);
        return;
    }
    const auto& gl = myLists_[std::max(0, std::min<int>(listsSelectedIdx_, static_cast<int>(myLists_.size()) - 1))];
    renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 186.0f, M3ETheme::shapes().extraLarge, theme_.surfaceContainerLow);
    renderer_.drawIcon(IconType::List, 38.0f, 62.0f, 22.0f, theme_.primary);
    renderer_.drawTextTruncated(gl.name, 58.0f, 50.0f, 310.0f, M3ETheme::typography().headline, theme_.onSurface, true);
    renderer_.drawPill(58.0f, 74.0f, 110.0f, 18.0f, gl.isModList() ? theme_.errorContainer : theme_.primaryContainer);
    renderer_.drawText(gl.isModList() ? "Moderation List" : "User List", 113.0f, 77.0f, 0.34f,
                       gl.isModList() ? theme_.onErrorContainer : theme_.onPrimaryContainer, true, true);
    renderer_.drawWrappedText(gl.description.empty() ? "No description" : gl.description,
                              28.0f, 104.0f, Renderer::kTopW - 56.0f, M3ETheme::typography().bodyLarge,
                              theme_.onSurfaceVariant, 4);
    renderer_.drawText("Members: " + std::to_string(gl.listItemCount) + "  ·  Press A to open",
                       28.0f, 194.0f, M3ETheme::typography().labelLarge, theme_.primary, true);
}

void MoonskyApp::renderListsBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Lists", true, IconType::Plus, true, loading_, elapsedSec_);
    renderer_.pushClip(0, 36.0f, Renderer::kBotW, Renderer::kBotH - 36.0f);
    float y = 42.0f - listsScroll_.offset();
    for (size_t i = 0; i < myLists_.size(); ++i) {
        bool sel = static_cast<int>(i) == listsSelectedIdx_;
        if (y + 50.0f >= 36.0f && y <= Renderer::kBotH) {
            renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 48.0f, 14.0f,
                                      sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
            if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 48.0f, 14.0f, 1.6f, theme_.primary);
            renderer_.drawIcon(IconType::List, 24.0f, y + 24.0f, 14.0f, theme_.primary);
            renderer_.drawTextTruncated(myLists_[i].name, 40.0f, y + 8.0f, 250.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
            renderer_.drawTextTruncated(myLists_[i].description, 40.0f, y + 24.0f, 250.0f, M3ETheme::typography().labelSmall, theme_.onSurfaceVariant);
        }
        y += 54.0f;
    }
    renderer_.popClip();
}

void MoonskyApp::updateListDetail(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.pressedL() || in.pressedR()) {
        listDetailTab_ = 1 - listDetailTab_;
        listDetailSel_ = 0;
        listDetailScroll_.scrollTo(0.0f, true);
    }
    if (in.tapped && in.tapY >= 36.0f && in.tapY < 62.0f) {
        if (in.tapX < 110.0f) { listDetailTab_ = 0; listDetailSel_ = 0; listDetailScroll_.scrollTo(0.0f, true); }
        else if (in.tapX < 215.0f) { listDetailTab_ = 1; listDetailSel_ = 0; listDetailScroll_.scrollTo(0.0f, true); }
        else {
            std::string uri = activeList_.uri;
            bool muted = activeList_.viewerMuted;
            worker_.enqueue([this, uri, muted]() {
                std::string err;
                bool ok = muted ? client_.unmuteList(uri, err) : client_.muteList(uri, err);
                worker_.postToMain([this, ok, muted]() {
                    if (ok) {
                        activeList_.viewerMuted = !muted;
                        snackbar_.show(muted ? "List unmuted" : "List muted");
                    }
                });
            });
        }
        return;
    }

    constexpr float listTop = 64.0f;
    float viewH = Renderer::kBotH - listTop;
    std::vector<float> itemY, itemH;
    float totalH = 4.0f;
    if (listDetailTab_ == 0) {
        for (const auto& p : listDetailPosts_) {
            float h = M3EComponents::measurePostCardHeight(renderer_, p, Renderer::kBotW - 16.0f, true);
            itemY.push_back(totalH);
            itemH.push_back(h);
            totalH += h + 6.0f;
        }
    } else {
        for (size_t i = 0; i < listDetailMembers_.size(); ++i) {
            itemY.push_back(totalH);
            itemH.push_back(40.0f);
            totalH += 45.0f;
        }
    }
    listDetailScroll_.setBounds(totalH + 8.0f, viewH);

    if (std::fabs(in.cpadY) > 0.01f) {
        listDetailScroll_.scrollBy(-in.cpadY * 280.0f * dt);
        if (!itemY.empty()) listDetailSel_ = findSelectedForScroll(itemY, itemH, listDetailScroll_.offset());
    }
    if (in.touchDown && in.touchY >= listTop) listDetailScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && listDetailScroll_.isDragging()) listDetailScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && listDetailScroll_.isDragging()) listDetailScroll_.endDrag();
    listDetailScroll_.update(dt);

    size_t count = itemY.size();
    if (count > 0) {
        listDetailSel_ = std::max(0, std::min(listDetailSel_, static_cast<int>(count) - 1));
        if (in.navDown && listDetailSel_ + 1 < static_cast<int>(count)) {
            listDetailSel_++;
            listDetailScroll_.ensureVisible(itemY[listDetailSel_], itemY[listDetailSel_] + itemH[listDetailSel_]);
        } else if (in.navUp && listDetailSel_ > 0) {
            listDetailSel_--;
            listDetailScroll_.ensureVisible(itemY[listDetailSel_], itemY[listDetailSel_] + itemH[listDetailSel_]);
        }

        int actIdx = -1;
        if (in.pressedA()) actIdx = listDetailSel_;
        if (in.tapped && in.tapY >= listTop) {
            float cy = in.tapY - listTop + listDetailScroll_.offset();
            for (size_t i = 0; i < count; ++i) {
                if (cy >= itemY[i] && cy <= itemY[i] + itemH[i]) {
                    if (listDetailSel_ == static_cast<int>(i)) actIdx = static_cast<int>(i);
                    else listDetailSel_ = static_cast<int>(i);
                    break;
                }
            }
        }
        if (actIdx >= 0) {
            if (listDetailTab_ == 0) openThread(listDetailPosts_[actIdx].uri);
            else {
                pushScreen(AppScreen::UserProfile);
                fetchProfile(listDetailMembers_[actIdx].did, false);
            }
        }
    }
}

void MoonskyApp::renderListDetailTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "List: " + activeList_.name, uiSession_.handle, isNew3ds_, loading_);
    if (listDetailTab_ == 0 && !listDetailPosts_.empty()) {
        int idx = std::max(0, std::min<int>(listDetailSel_, static_cast<int>(listDetailPosts_.size()) - 1));
        topShowcaseMaxScroll_ = M3EComponents::drawTopPostShowcase(
            renderer_, imageCache_, theme_, listDetailPosts_[idx], topShowcaseScroll_, 1.0f, 1.0f, "", settings_.showExternalPreviews);
    } else if (listDetailTab_ == 1 && !listDetailMembers_.empty()) {
        const auto& a = listDetailMembers_[std::max(0, std::min<int>(listDetailSel_, static_cast<int>(listDetailMembers_.size()) - 1))];
        renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 170.0f, 20.0f, theme_.surfaceContainerLow);
        M3EComponents::drawAvatar(renderer_, imageCache_, theme_, a.avatar, a.bestName(), 30.0f, 50.0f, 44.0f, true);
        renderer_.drawTextTruncated(a.bestName(), 86.0f, 52.0f, 280.0f, M3ETheme::typography().headline, theme_.onSurface, true);
        renderer_.drawTextTruncated("@" + a.handle, 86.0f, 74.0f, 280.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
        renderer_.drawWrappedText(a.description, 30.0f, 108.0f, Renderer::kTopW - 60.0f, M3ETheme::typography().bodyMedium, theme_.onSurface, 4);
    } else {
        renderer_.drawText(loading_ ? "Loading list..." : "No items in this list",
                           Renderer::kTopW * 0.5f, 110.0f, M3ETheme::typography().titleLarge, theme_.onSurfaceVariant, true, true);
    }
}

void MoonskyApp::renderListDetailBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, activeList_.name, true, IconType::List, false, loading_, elapsedSec_);
    M3EComponents::drawChip(renderer_, theme_, Rect{8.0f, 38.0f, 96.0f, 22.0f}, "List Feed", listDetailTab_ == 0);
    M3EComponents::drawChip(renderer_, theme_, Rect{110.0f, 38.0f, 96.0f, 22.0f}, "Members", listDetailTab_ == 1);
    M3EComponents::drawChip(renderer_, theme_, Rect{212.0f, 38.0f, 100.0f, 22.0f},
                            activeList_.viewerMuted ? "Unmute" : "Mute List", activeList_.viewerMuted);

    renderer_.pushClip(0, 64.0f, Renderer::kBotW, Renderer::kBotH - 64.0f);
    float y = 68.0f - listDetailScroll_.offset();
    if (listDetailTab_ == 0) {
        for (size_t i = 0; i < listDetailPosts_.size(); ++i) {
            float h = M3EComponents::measurePostCardHeight(renderer_, listDetailPosts_[i], Renderer::kBotW - 16.0f, true);
            if (y + h >= 58.0f && y <= Renderer::kBotH + 10.0f) {
                M3EComponents::drawPostCard(renderer_, imageCache_, theme_, listDetailPosts_[i],
                                            8.0f, y, Renderer::kBotW - 16.0f, static_cast<int>(i) == listDetailSel_);
            }
            y += h + 6.0f;
        }
    } else {
        for (size_t i = 0; i < listDetailMembers_.size(); ++i) {
            bool sel = static_cast<int>(i) == listDetailSel_;
            if (y + 42.0f >= 60.0f && y <= Renderer::kBotH) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 40.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                M3EComponents::drawAvatar(renderer_, imageCache_, theme_, listDetailMembers_[i].avatar,
                                          listDetailMembers_[i].bestName(), 16.0f, y + 6.0f, 28.0f);
                renderer_.drawTextTruncated(listDetailMembers_[i].bestName(), 52.0f, y + 6.0f, 240.0f,
                                            M3ETheme::typography().titleMedium, theme_.onSurface, true);
                renderer_.drawTextTruncated("@" + listDetailMembers_[i].handle, 52.0f, y + 20.0f, 240.0f,
                                            0.33f, theme_.onSurfaceVariant);
            }
            y += 45.0f;
        }
    }
    renderer_.popClip();
}

// =========================================================================
// STARTER PACK DETAIL
// =========================================================================

void MoonskyApp::updateStarterPack(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    // Follow all sample members button
    if (in.tapped && in.tapY >= 38.0f && in.tapY < 66.0f) {
        auto members = activeStarterPack_.sampleMembers;
        worker_.enqueue([this, members]() {
            int followed = 0;
            for (const auto& m : members) {
                if (!m.isFollowing() && !m.did.empty()) {
                    std::string u, e;
                    if (client_.follow(m.did, u, e)) ++followed;
                }
            }
            worker_.postToMain([this, followed]() {
                snackbar_.show("Followed " + std::to_string(followed) + " people from Starter Pack!");
            });
        });
        return;
    }

    starterPackScroll_.setBounds(activeStarterPack_.sampleMembers.size() * 42.0f + 12.0f, Renderer::kBotH - 68.0f);
    if (std::fabs(in.cpadY) > 0.01f) {
        starterPackScroll_.scrollBy(-in.cpadY * 260.0f * dt);
        if (!activeStarterPack_.sampleMembers.empty()) {
            int idx = static_cast<int>((starterPackScroll_.offset() + 16.0f) / 42.0f);
            starterPackSel_ = std::max(0, std::min(idx, static_cast<int>(activeStarterPack_.sampleMembers.size()) - 1));
        }
    }
    if (in.touchDown && in.touchY >= 68.0f) starterPackScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && starterPackScroll_.isDragging()) starterPackScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && starterPackScroll_.isDragging()) starterPackScroll_.endDrag();
    starterPackScroll_.update(dt);

    if (!activeStarterPack_.sampleMembers.empty()) {
        starterPackSel_ = std::max(0, std::min(starterPackSel_, static_cast<int>(activeStarterPack_.sampleMembers.size()) - 1));
        if (in.navDown && starterPackSel_ + 1 < static_cast<int>(activeStarterPack_.sampleMembers.size())) {
            starterPackSel_++;
            starterPackScroll_.ensureVisible(starterPackSel_ * 42.0f, (starterPackSel_ + 1) * 42.0f);
        } else if (in.navUp && starterPackSel_ > 0) {
            starterPackSel_--;
            starterPackScroll_.ensureVisible(starterPackSel_ * 42.0f, (starterPackSel_ + 1) * 42.0f);
        }
        if (in.pressedA()) {
            pushScreen(AppScreen::UserProfile);
            fetchProfile(activeStarterPack_.sampleMembers[starterPackSel_].did, false);
        }
        if (in.tapped && in.tapY >= 68.0f) {
            int idx = static_cast<int>((in.tapY - 72.0f + starterPackScroll_.offset()) / 42.0f);
            if (idx >= 0 && idx < static_cast<int>(activeStarterPack_.sampleMembers.size())) {
                starterPackSel_ = idx;
                pushScreen(AppScreen::UserProfile);
                fetchProfile(activeStarterPack_.sampleMembers[idx].did, false);
            }
        }
    }
}

void MoonskyApp::renderStarterPackTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Starter Pack", uiSession_.handle, isNew3ds_, loading_);
    renderer_.drawGradientRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 76.0f, theme_.heroGradTop, theme_.heroGradBottom);
    renderer_.drawTextTruncated(activeStarterPack_.name.empty() ? "Starter Pack" : activeStarterPack_.name,
                                24.0f, 40.0f, 352.0f, M3ETheme::typography().headline, rgbHex(0xFFFFFF), true);
    renderer_.drawText("By @" + activeStarterPack_.creator.handle + "  ·  " +
                       formatCompactCount(activeStarterPack_.joinedAllTimeCount) + " joined",
                       24.0f, 66.0f, M3ETheme::typography().labelLarge, rgbHex(0xE0F2FF));
    renderer_.drawWrappedText(activeStarterPack_.description, 20.0f, 118.0f, Renderer::kTopW - 40.0f,
                              M3ETheme::typography().bodyLarge, theme_.onSurface, 5);
}

void MoonskyApp::renderStarterPackBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Starter Pack", true, IconType::StarterPack, false, loading_, elapsedSec_);
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 38.0f, Renderer::kBotW - 20.0f, 26.0f},
                              "Follow All Members", ButtonStyle::Filled, false, true, IconType::Plus);
    renderer_.pushClip(0, 68.0f, Renderer::kBotW, Renderer::kBotH - 68.0f);
    float y = 72.0f - starterPackScroll_.offset();
    for (size_t i = 0; i < activeStarterPack_.sampleMembers.size(); ++i) {
        const auto& m = activeStarterPack_.sampleMembers[i];
        bool sel = static_cast<int>(i) == starterPackSel_;
        if (y + 40.0f >= 68.0f && y <= Renderer::kBotH) {
            renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 38.0f, 12.0f,
                                      sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
            M3EComponents::drawAvatar(renderer_, imageCache_, theme_, m.avatar, m.bestName(), 16.0f, y + 5.0f, 28.0f);
            renderer_.drawTextTruncated(m.bestName(), 52.0f, y + 6.0f, 240.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
            renderer_.drawTextTruncated("@" + m.handle, 52.0f, y + 20.0f, 240.0f, 0.33f, theme_.onSurfaceVariant);
        }
        y += 42.0f;
    }
    renderer_.popClip();
}

// =========================================================================
// POST ACTIONS MODAL SHEET (ALL OFFICIAL BLUESKY POST ACTIONS!)
// =========================================================================

void MoonskyApp::updatePostActions(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    bool isOwn = (actionTargetPost_.author.did == uiSession_.did);
    int totalActions = isOwn ? 13 : 12;

    if (in.navDown) actionSheetSel_ = (actionSheetSel_ + 1) % totalActions;
    else if (in.navUp) actionSheetSel_ = (actionSheetSel_ + totalActions - 1) % totalActions;

    int chosen = -1;
    if (in.pressedA()) chosen = actionSheetSel_;
    if (in.tapped && in.tapY >= 38.0f) {
        int col = in.tapX < Renderer::kBotW * 0.5f ? 0 : 1;
        int row = static_cast<int>((in.tapY - 40.0f) / 28.0f);
        int idx = row * 2 + col;
        if (idx >= 0 && idx < totalActions) {
            actionSheetSel_ = idx;
            chosen = idx;
        }
    }

    if (chosen < 0) return;

    PostView post = actionTargetPost_;
    popScreen(); // Close action sheet first

    switch (chosen) {
        case 0: toggleLike(post); break;
        case 1: toggleRepost(post); break;
        case 2: openReplyComposer(post); break;
        case 3: openQuoteComposer(post); break;
        case 4: toggleBookmark(post); break;
        case 5:
            if (post.video.present) {
                openVideoPlayer(post.video);
            } else if (!post.images.empty()) {
                openMediaLightbox(post.images, 0);
            } else if (post.external.present && post.external.isGif) {
                EmbedImage gifImg;
                gifImg.thumbUrl = post.external.thumbUrl;
                gifImg.fullsizeUrl = post.external.uri;
                gifImg.alt = post.external.title;
                openMediaLightbox({gifImg}, 0);
            } else {
                snackbar_.show("This post has no photos or video");
            }
            break;
        case 6:
            pushScreen(AppScreen::UserProfile);
            fetchProfile(post.author.did, post.author.did == uiSession_.did);
            break;
        case 7: openActorList("Liked By", "likes", post.uri); break;
        case 8: openActorList("Reposted By", "reposts", post.uri); break;
        case 9: {
            // Mute Thread
            std::string root = post.replyRoot.empty() ? post.uri : post.replyRoot.uri;
            worker_.enqueue([this, root]() {
                std::string err;
                bool ok = client_.muteThread(root, err);
                worker_.postToMain([this, ok, err]() {
                    snackbar_.show(ok ? "Thread muted" : ("Mute error: " + err), !ok);
                });
            });
            break;
        }
        case 10: {
            // Hide Post via preferences
            userPrefs_.hiddenPosts.push_back(post.uri);
            pushUserPreferences();
            snackbar_.show("Post hidden from feeds");
            fetchHomeFeed(false);
            break;
        }
        case 11:
            if (isOwn) {
                // Pin Post to Profile
                worker_.enqueue([this, post]() {
                    std::string err;
                    bool ok = client_.pinPost(post.uri, post.cid, err);
                    worker_.postToMain([this, ok, err]() {
                        snackbar_.show(ok ? "Pinned to your profile!" : ("Pin failed: " + err), !ok);
                    });
                });
            } else {
                // Report Post
                reportSubjectDid_ = post.author.did;
                reportSubjectPost_ = StrongRef{post.uri, post.cid};
                reportReasonIdx_ = 0;
                reportNote_.clear();
                pushScreen(AppScreen::ReportSheet);
            }
            break;
        case 12:
            if (isOwn) {
                worker_.enqueue([this, post]() {
                    std::string err;
                    bool ok = client_.deletePost(post.uri, err);
                    worker_.postToMain([this, ok, err]() {
                        if (ok) {
                            snackbar_.show("Post deleted");
                            fetchHomeFeed(false);
                        } else {
                            snackbar_.show("Delete failed: " + err, true);
                        }
                    });
                });
            }
            break;
    }
}

void MoonskyApp::renderPostActionsBottom() {
    float offY = modalSlide_.value();
    renderer_.drawRect(0, 0, Renderer::kBotW, Renderer::kBotH, theme_.surface);
    M3EComponents::drawTopAppBar(renderer_, theme_, "Post Actions", true, IconType::Close, false, false, elapsedSec_);

    bool isOwn = (actionTargetPost_.author.did == uiSession_.did);
    struct ActItem { std::string label; IconType icon; ButtonStyle style; };
    std::string mediaLabel = "View Photos (" + std::to_string(actionTargetPost_.images.size()) + ")";
    IconType mediaIcon = IconType::Image;
    ButtonStyle mediaStyle = !actionTargetPost_.images.empty() ? ButtonStyle::Tonal : ButtonStyle::Outlined;
    if (actionTargetPost_.video.present) {
        mediaLabel = actionTargetPost_.video.isGif ? "Play GIF" : "Play Video";
        mediaIcon = IconType::Play;
        mediaStyle = ButtonStyle::Filled;
    } else if (actionTargetPost_.external.present && actionTargetPost_.external.isGif) {
        mediaLabel = "View GIF";
        mediaIcon = IconType::Image;
        mediaStyle = ButtonStyle::Tonal;
    }

    std::vector<ActItem> items = {
        {actionTargetPost_.isLiked() ? "Unlike" : "Like", IconType::HeartFilled, ButtonStyle::Tonal},
        {actionTargetPost_.isReposted() ? "Unrepost" : "Repost", IconType::Repost, ButtonStyle::Tonal},
        {"Reply", IconType::Reply, ButtonStyle::Filled},
        {"Quote Post", IconType::Quote, ButtonStyle::Tonal},
        {actionTargetPost_.viewerBookmarked ? "Unbookmark" : "Bookmark", IconType::BookmarkFilled, ButtonStyle::Outlined},
        {mediaLabel, mediaIcon, mediaStyle},
        {"Author Profile", IconType::Profile, ButtonStyle::Outlined},
        {"Liked By", IconType::Heart, ButtonStyle::Outlined},
        {"Reposted By", IconType::Repost, ButtonStyle::Outlined},
        {"Mute Thread", IconType::Bell, ButtonStyle::Outlined},
        {"Hide Post", IconType::Close, ButtonStyle::Outlined},
        {isOwn ? "Pin to Profile" : "Report Post", isOwn ? IconType::Pin : IconType::Shield,
         isOwn ? ButtonStyle::Tonal : ButtonStyle::Danger},
    };
    if (isOwn) {
        items.push_back({"Delete Post", IconType::Trash, ButtonStyle::Danger});
    }

    float colW = (Renderer::kBotW - 22.0f) * 0.5f;
    for (size_t i = 0; i < items.size(); ++i) {
        int col = static_cast<int>(i % 2);
        int row = static_cast<int>(i / 2);
        Rect r{8.0f + col * (colW + 6.0f), 40.0f + row * 28.0f + offY, colW, 24.0f};
        M3EComponents::drawButton(renderer_, theme_, r, items[i].label, items[i].style,
                                  static_cast<int>(i) == actionSheetSel_, true, items[i].icon);
    }
}

// =========================================================================
// FULLSCREEN MEDIA LIGHTBOX (512px GPU ZOOM/PAN + ANIMATED GIF + SAVE TO SD)
// =========================================================================

void MoonskyApp::updateMediaLightbox(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (lightboxImages_.empty()) return;

    // Multi-photo switching (Left / Right D-Pad)
    if (in.pressedLeft() && lightboxIdx_ > 0) {
        lightboxIdx_--;
        lightboxZoom_ = 1.0f;
        lightboxPanX_ = lightboxPanY_ = 0.0f;
    } else if (in.pressedRight() && lightboxIdx_ + 1 < static_cast<int>(lightboxImages_.size())) {
        lightboxIdx_++;
        lightboxZoom_ = 1.0f;
        lightboxPanX_ = lightboxPanY_ = 0.0f;
    }

    // Zoom with L / R
    if (in.pressedR()) lightboxZoom_ = std::min(3.0f, lightboxZoom_ + 0.5f);
    if (in.pressedL()) {
        lightboxZoom_ = std::max(1.0f, lightboxZoom_ - 0.5f);
        if (lightboxZoom_ <= 1.01f) lightboxPanX_ = lightboxPanY_ = 0.0f;
    }

    // Pan zoomed top-screen photo with C-Stick or Left Stick
    if (lightboxZoom_ > 1.01f) {
        float panX = in.cstickX + in.cpadX;
        float panY = in.cstickY + in.cpadY;
        lightboxPanX_ = std::max(-180.0f, std::min(180.0f, lightboxPanX_ - panX * 220.0f * dt));
        lightboxPanY_ = std::max(-120.0f, std::min(120.0f, lightboxPanY_ + panY * 220.0f * dt));
    }

    // Bottom buttons: Prev, Next, Zoom+, Save to SD
    if (in.tapped && in.tapY >= 192.0f && in.tapY <= 230.0f) {
        if (in.tapX < 75.0f && lightboxIdx_ > 0) { lightboxIdx_--; lightboxZoom_ = 1.0f; lightboxPanX_ = lightboxPanY_ = 0.0f; }
        else if (in.tapX < 150.0f && lightboxIdx_ + 1 < static_cast<int>(lightboxImages_.size())) { lightboxIdx_++; lightboxZoom_ = 1.0f; lightboxPanX_ = lightboxPanY_ = 0.0f; }
        else if (in.tapX < 225.0f) {
            lightboxZoom_ = (lightboxZoom_ >= 2.5f) ? 1.0f : lightboxZoom_ + 0.5f;
            if (lightboxZoom_ <= 1.01f) lightboxPanX_ = lightboxPanY_ = 0.0f;
        } else {
            // Save to SD card!
            std::string url = lightboxImages_[lightboxIdx_].fullsizeUrl.empty()
                                  ? lightboxImages_[lightboxIdx_].thumbUrl
                                  : lightboxImages_[lightboxIdx_].fullsizeUrl;
            worker_.enqueue([this, url]() {
                std::string path;
                bool ok = imageCache_.saveToDownloads(url, path);
                worker_.postToMain([this, ok, path]() {
                    snackbar_.show(ok ? ("Saved: " + path) : "Save to SD failed", !ok, 4.0f);
                });
            });
        }
    }
}

void MoonskyApp::renderMediaLightboxTop() {
    renderer_.drawRect(0, 0, Renderer::kTopW, Renderer::kTopH, rgbHex(0x030812));
    if (lightboxImages_.empty()) return;

    const auto& im = lightboxImages_[lightboxIdx_];
    CachedImage* ci = imageCache_.getOrRequest(im.fullsizeUrl, 512, false, im.thumbUrl);
#ifdef __3DS__
    if (ci && ci->ready && !ci->frames.empty()) {
        float srcAspect = static_cast<float>(ci->origW) / std::max(1, ci->origH);
        float dstAspect = Renderer::kTopW / Renderer::kTopH;
        float dw = Renderer::kTopW, dh = Renderer::kTopH;
        if (srcAspect > dstAspect) dh = Renderer::kTopW / srcAspect;
        else dw = Renderer::kTopH * srcAspect;
        dw *= lightboxZoom_;
        dh *= lightboxZoom_;
        float x = (Renderer::kTopW - dw) * 0.5f + lightboxPanX_;
        float y = (Renderer::kTopH - dh) * 0.5f + lightboxPanY_;
        renderer_.drawTexture(ci->currentImage(), x, y, dw, dh, ci->fadeAlpha);
    } else {
        renderer_.drawMorphingLoader(Renderer::kTopW * 0.5f, Renderer::kTopH * 0.5f, 18.0f, loader_, theme_.primary);
    }
#else
    (void)ci;
#endif

    // Subtle floating pill counter
    std::string badge = std::to_string(lightboxIdx_ + 1) + " / " + std::to_string(lightboxImages_.size());
    renderer_.drawPill(10.0f, 8.0f, 54.0f, 18.0f, rgba32(0, 12, 28, 190));
    renderer_.drawText(badge, 37.0f, 11.0f, 0.36f, rgbHex(0xFFFFFF), true, true);
}

void MoonskyApp::renderMediaLightboxBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Media Viewer", true, IconType::Download, false, false, elapsedSec_);
    if (lightboxImages_.empty()) return;

    const auto& im = lightboxImages_[lightboxIdx_];
    renderer_.drawRoundedRect(10.0f, 42.0f, Renderer::kBotW - 20.0f, 142.0f, 16.0f, theme_.surfaceContainerLow);
    renderer_.drawText("ALT TEXT DESCRIPTION", 20.0f, 50.0f, 0.34f, theme_.primary, true);
    renderer_.drawWrappedText(im.alt.empty() ? "No alt text provided by author." : im.alt,
                              20.0f, 66.0f, Renderer::kBotW - 40.0f, M3ETheme::typography().bodyMedium,
                              theme_.onSurface, 8);

    char zoomLbl[24];
    std::snprintf(zoomLbl, sizeof(zoomLbl), "Zoom %.1fx", lightboxZoom_);
    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 196.0f, 68.0f, 30.0f}, "Prev", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{80.0f, 196.0f, 68.0f, 30.0f}, "Next", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{152.0f, 196.0f, 72.0f, 30.0f}, zoomLbl, ButtonStyle::Tonal);
    M3EComponents::drawButton(renderer_, theme_, Rect{228.0f, 196.0f, 84.0f, 30.0f}, "Save SD", ButtonStyle::Filled,
                              false, true, IconType::Download);
}

// =========================================================================
// NEW 3DS HARDWARE H.264 VIDEO & BLUESKY GIF-VIDEO PLAYER (mvd:STD)
// =========================================================================

void MoonskyApp::updateVideoPlayer(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.pressedA()) {
        if (videoPlayer_.progress() >= 0.99f) videoPlayer_.restart();
        else videoPlayer_.togglePause();
    } else if (in.pressedY()) {
        videoPlayer_.restart();
    }

    if (in.tapped && in.tapY >= 178.0f && in.tapY <= 228.0f) {
        if (in.tapX < 180.0f) {
            if (videoPlayer_.progress() >= 0.99f) videoPlayer_.restart();
            else videoPlayer_.togglePause();
        } else {
            videoPlayer_.restart();
        }
    }
}

void MoonskyApp::renderVideoPlayerTop() {
    renderer_.drawRect(0, 0, Renderer::kTopW, Renderer::kTopH, rgbHex(0x040912));

#ifdef __3DS__
    if (videoPlayer_.hasFrame()) {
        float srcAspect = static_cast<float>(videoPlayer_.frameWidth()) / std::max(1, videoPlayer_.frameHeight());
        float dstAspect = Renderer::kTopW / Renderer::kTopH;
        float dw = Renderer::kTopW, dh = Renderer::kTopH;
        if (srcAspect > dstAspect) dh = Renderer::kTopW / srcAspect;
        else dw = Renderer::kTopH * srcAspect;
        renderer_.drawTexture(videoPlayer_.frameImage(),
                              (Renderer::kTopW - dw) * 0.5f,
                              (Renderer::kTopH - dh) * 0.5f,
                              dw, dh, 1.0f);
    } else {
        // Show video thumbnail while HLS stream buffers
        // Reuse the thumbnail texture requested by the post showcase.
        CachedImage* thumb = imageCache_.getOrRequest(videoPlayer_.video().thumbnailUrl, 384, false);
        if (thumb && thumb->ready && !thumb->frames.empty()) {
            float srcAspect = static_cast<float>(thumb->origW) / std::max(1, thumb->origH);
            float dstAspect = Renderer::kTopW / Renderer::kTopH;
            float dw = Renderer::kTopW, dh = Renderer::kTopH;
            if (srcAspect > dstAspect) dh = Renderer::kTopW / srcAspect;
            else dw = Renderer::kTopH * srcAspect;
            renderer_.drawTexture(thumb->currentImage(),
                                  (Renderer::kTopW - dw) * 0.5f,
                                  (Renderer::kTopH - dh) * 0.5f,
                                  dw, dh, 0.55f);
        }
    }
#endif

    if (videoPlayer_.isBuffering()) {
        renderer_.drawCircle(Renderer::kTopW * 0.5f, Renderer::kTopH * 0.5f, 22.0f, rgba32(0, 12, 28, 195));
        renderer_.drawMorphingLoader(Renderer::kTopW * 0.5f, Renderer::kTopH * 0.5f, 12.0f, loader_, theme_.primary);
    } else if (videoPlayer_.isPaused()) {
        renderer_.drawCircle(Renderer::kTopW * 0.5f, Renderer::kTopH * 0.5f, 22.0f, rgba32(0, 12, 28, 195));
        renderer_.drawIcon(IconType::Pause, Renderer::kTopW * 0.5f, Renderer::kTopH * 0.5f, 16.0f, rgbHex(0xFFFFFF));
    }

    // Subtle floating status pill
    std::string st = videoPlayer_.statusText();
    if (!st.empty()) {
        float pw = std::min(280.0f, renderer_.measureText(st, 0.33f) + 18.0f);
        renderer_.drawPill(10.0f, 8.0f, pw, 18.0f, rgba32(0, 12, 28, 195));
        renderer_.drawTextTruncated(st, 19.0f, 11.0f, pw - 16.0f, 0.33f, rgbHex(0xFFFFFF), true);
    }
}

void MoonskyApp::renderVideoPlayerBottom() {
    std::string title = videoPlayer_.video().isGif ? "GIF Player" : "Video Player";
    M3EComponents::drawTopAppBar(renderer_, theme_, title, true, IconType::Video, false,
                                 videoPlayer_.isBuffering(), elapsedSec_);

    // Progress + status card
    renderer_.drawRoundedRect(10.0f, 42.0f, Renderer::kBotW - 20.0f, 52.0f, 16.0f, theme_.surfaceContainerLow);
    renderer_.drawTextTruncated(videoPlayer_.statusText(), 20.0f, 50.0f, Renderer::kBotW - 40.0f,
                                M3ETheme::typography().titleMedium, theme_.onSurface, true);
    renderer_.drawWavyProgress(20.0f, 76.0f, Renderer::kBotW - 40.0f, videoPlayer_.progress(),
                               videoPlayer_.isPaused() ? 0.0f : elapsedSec_ * 4.0f,
                               theme_.surfaceContainerHighest, theme_.primary);

    // Alt text / video info card
    renderer_.drawRoundedRect(10.0f, 102.0f, Renderer::kBotW - 20.0f, 70.0f, 16.0f, theme_.surfaceContainerLow);
    renderer_.drawText("DESCRIPTION / ALT TEXT", 20.0f, 110.0f, 0.33f, theme_.primary, true);
    renderer_.drawWrappedText(videoPlayer_.video().alt.empty()
                                  ? "New 3DS hardware H.264 playback (mvd:STD). Press B to close."
                                  : videoPlayer_.video().alt,
                              20.0f, 126.0f, Renderer::kBotW - 40.0f, M3ETheme::typography().bodyMedium,
                              theme_.onSurfaceVariant, 3);

    // Controls
    bool finished = (videoPlayer_.progress() >= 0.99f);
    std::string playLbl = finished ? "Replay (A)" : (videoPlayer_.isPaused() ? "Resume (A)" : "Pause (A)");
    IconType playIco = (finished || videoPlayer_.isPaused()) ? IconType::Play : IconType::Pause;
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 184.0f, 168.0f, 36.0f},
                              playLbl, ButtonStyle::Filled, true, true, playIco);
    M3EComponents::drawButton(renderer_, theme_, Rect{186.0f, 184.0f, 124.0f, 36.0f},
                              "Restart (Y)", ButtonStyle::Tonal, false, true, IconType::Refresh);
}

} // namespace moonsky
