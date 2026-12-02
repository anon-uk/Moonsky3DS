#include "ui/app.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace moonsky {

namespace {

int findSelectedRowForScroll(const std::vector<float>& itemY, const std::vector<float>& itemH, float scrollOff) {
    if (itemY.empty()) return 0;
    float focusY = scrollOff + 24.0f;
    for (size_t i = 0; i < itemY.size(); ++i) {
        if (focusY <= itemY[i] + itemH[i] + 4.0f) return static_cast<int>(i);
    }
    return static_cast<int>(itemY.size()) - 1;
}

} // namespace

// =========================================================================
// EXPLORE & SEARCH (Trends, Search Posts, Search People, Feeds Directory, Suggested)
// =========================================================================

void MoonskyApp::updateExplore(float dt, const InputState& in) {
    // Sub-tabs with L / R: 0=Trends, 1=Posts, 2=People, 3=Feeds, 4=Suggested
    if (in.pressedL()) {
        exploreSubTab_ = (exploreSubTab_ + 4) % 5;
        exploreSelectedIdx_ = 0;
        exploreScroll_.scrollTo(0.0f, true);
    } else if (in.pressedR()) {
        exploreSubTab_ = (exploreSubTab_ + 1) % 5;
        exploreSelectedIdx_ = 0;
        exploreScroll_.scrollTo(0.0f, true);
    }

    // Tap Search Bar (top 34px) or press X to type search query
    if ((in.tapped && in.tapY < 34.0f) || in.pressedX()) {
        std::string q = searchQuery_;
        if (InputManager::promptText("Search Bluesky posts, people, #tags...", q, 128) && !q.empty()) {
            searchQuery_ = q;
            if (exploreSubTab_ == 0 || exploreSubTab_ >= 3) exploreSubTab_ = 1;
            performSearch(false);
        }
        return;
    }

    // Tap sub-tab chips (y: 36..60)
    if (in.tapped && in.tapY >= 36.0f && in.tapY < 62.0f) {
        static const float kWidths[5] = {54.0f, 52.0f, 58.0f, 54.0f, 70.0f};
        float cx = 6.0f;
        for (int i = 0; i < 5; ++i) {
            Rect r{cx, 38.0f, kWidths[i], 22.0f};
            if (r.contains(in.tapX, in.tapY)) {
                touchRipple_.trigger(in.tapX, in.tapY, 24.0f);
                if (exploreSubTab_ == 1 && i == 1) {
                    searchSort_ = (searchSort_ == "top") ? "latest" : "top";
                    if (!searchQuery_.empty()) performSearch(false);
                } else {
                    exploreSubTab_ = i;
                    exploreSelectedIdx_ = 0;
                    exploreScroll_.scrollTo(0.0f, true);
                }
                return;
            }
            cx += kWidths[i] + 4.0f;
        }
    }

    constexpr float listTop = 64.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;

    std::vector<float> itemY, itemH;
    float totalH = 4.0f;
    if (exploreSubTab_ == 1) {
        for (const auto& p : searchPosts_) {
            float h = M3EComponents::measurePostCardHeight(renderer_, p, Renderer::kBotW - 16.0f, true);
            itemY.push_back(totalH);
            itemH.push_back(h);
            totalH += h + 6.0f;
        }
    } else {
        size_t count = 0;
        if (exploreSubTab_ == 0) count = trends_.size();
        else if (exploreSubTab_ == 2) count = searchActors_.size();
        else if (exploreSubTab_ == 3) count = suggestedFeeds_.size();
        else count = suggestedActors_.size();
        for (size_t i = 0; i < count; ++i) {
            itemY.push_back(totalH);
            itemH.push_back(42.0f);
            totalH += 48.0f;
        }
    }
    size_t count = itemY.size();
    exploreScroll_.setBounds(totalH + 8.0f, listBot - listTop);

    // Left Stick smooth bottom-screen scrolling! (C-Stick scrolls Top Screen)
    if (std::fabs(in.cpadY) > 0.01f) {
        exploreScroll_.scrollBy(-in.cpadY * 280.0f * dt);
        if (count > 0) {
            exploreSelectedIdx_ = findSelectedRowForScroll(itemY, itemH, exploreScroll_.offset());
            topShowcaseScroll_ = 0.0f;
        }
    }

    if (in.touchDown && in.touchY >= listTop && in.touchY < listBot) exploreScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && exploreScroll_.isDragging()) exploreScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && exploreScroll_.isDragging()) exploreScroll_.endDrag();
    exploreScroll_.update(dt);

    if (count > 0) {
        exploreSelectedIdx_ = std::max(0, std::min(exploreSelectedIdx_, static_cast<int>(count) - 1));
        if (in.navDown && exploreSelectedIdx_ + 1 < static_cast<int>(count)) {
            exploreSelectedIdx_++;
            topShowcaseScroll_ = 0.0f;
            exploreScroll_.ensureVisible(itemY[exploreSelectedIdx_], itemY[exploreSelectedIdx_] + itemH[exploreSelectedIdx_]);
        } else if (in.navUp && exploreSelectedIdx_ > 0) {
            exploreSelectedIdx_--;
            topShowcaseScroll_ = 0.0f;
            exploreScroll_.ensureVisible(itemY[exploreSelectedIdx_], itemY[exploreSelectedIdx_] + itemH[exploreSelectedIdx_]);
        }

        int activateIdx = -1;
        if (in.pressedA()) activateIdx = exploreSelectedIdx_;
        if (in.tapped && in.tapY >= listTop && in.tapY < listBot) {
            float cy = in.tapY - listTop + exploreScroll_.offset();
            for (size_t i = 0; i < count; ++i) {
                if (cy >= itemY[i] && cy <= itemY[i] + itemH[i]) {
                    if (exploreSelectedIdx_ == static_cast<int>(i)) activateIdx = static_cast<int>(i);
                    else {
                        exploreSelectedIdx_ = static_cast<int>(i);
                        topShowcaseScroll_ = 0.0f;
                    }
                    break;
                }
            }
        }

        if (activateIdx >= 0) {
            if (exploreSubTab_ == 0) {
                searchQuery_ = trends_[activateIdx].topic;
                exploreSubTab_ = 1;
                performSearch(false);
            } else if (exploreSubTab_ == 1) {
                openThread(searchPosts_[activateIdx].uri);
            } else if (exploreSubTab_ == 2) {
                pushScreen(AppScreen::UserProfile);
                fetchProfile(searchActors_[activateIdx].did, false);
            } else if (exploreSubTab_ == 3) {
                const auto& fg = suggestedFeeds_[activateIdx];
                bool exists = false;
                for (auto& sf : userPrefs_.savedFeeds) {
                    if (sf.value == fg.uri) {
                        sf.pinned = !sf.pinned;
                        exists = true;
                        snackbar_.show(sf.pinned ? ("Pinned " + fg.displayName) : ("Unpinned " + fg.displayName));
                        break;
                    }
                }
                if (!exists) {
                    SavedFeedPref sf;
                    sf.id = fg.cid.empty() ? fg.uri : fg.cid.substr(0, 12);
                    sf.type = "feed";
                    sf.value = fg.uri;
                    sf.pinned = true;
                    userPrefs_.savedFeeds.push_back(sf);
                    snackbar_.show("Pinned " + fg.displayName + " to Home!");
                }
                rebuildHomeFeeds();
                pushUserPreferences();
            } else if (exploreSubTab_ == 4) {
                pushScreen(AppScreen::UserProfile);
                fetchProfile(suggestedActors_[activateIdx].did, false);
            }
        }

        if (in.pressedY()) {
            if (exploreSubTab_ == 1) toggleLike(searchPosts_[exploreSelectedIdx_]);
            else if (exploreSubTab_ == 2) toggleFollow(searchActors_[exploreSelectedIdx_]);
            else if (exploreSubTab_ == 4) toggleFollow(suggestedActors_[exploreSelectedIdx_]);
        }
    }
}

void MoonskyApp::renderExploreTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Explore & Search", uiSession_.handle, isNew3ds_, loading_);

    if (exploreSubTab_ == 1 && !searchPosts_.empty()) {
        int idx = std::max(0, std::min<int>(exploreSelectedIdx_, static_cast<int>(searchPosts_.size()) - 1));
        topShowcaseMaxScroll_ = M3EComponents::drawTopPostShowcase(
            renderer_, imageCache_, theme_, searchPosts_[idx], topShowcaseScroll_,
            likePop_.value(), repostPop_.value(), moderationWarningFor(searchPosts_[idx]), settings_.showExternalPreviews);
        return;
    }

    if ((exploreSubTab_ == 2 && !searchActors_.empty()) || (exploreSubTab_ == 4 && !suggestedActors_.empty())) {
        const auto& vec = (exploreSubTab_ == 2) ? searchActors_ : suggestedActors_;
        const auto& a = vec[std::max(0, std::min<int>(exploreSelectedIdx_, static_cast<int>(vec.size()) - 1))];
        renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 180.0f, 22.0f, theme_.surfaceContainerLow);
        M3EComponents::drawAvatar(renderer_, imageCache_, theme_, a.avatar, a.bestName(), 30.0f, 48.0f, 46.0f, true);
        renderer_.drawTextTruncated(a.bestName(), 88.0f, 52.0f, 270.0f, M3ETheme::typography().headline, theme_.onSurface, true);
        renderer_.drawTextTruncated("@" + a.handle, 88.0f, 74.0f, 270.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
        renderer_.drawWrappedText(a.description.empty() ? "No bio yet." : a.description,
                                  30.0f, 108.0f, Renderer::kTopW - 60.0f, M3ETheme::typography().bodyMedium, theme_.onSurface, 4);
        renderer_.drawText("Press A to view Profile  ·  Y to Follow/Unfollow",
                           30.0f, 194.0f, M3ETheme::typography().labelSmall, theme_.primary, true);
        return;
    }

    if (exploreSubTab_ == 3 && !suggestedFeeds_.empty()) {
        const auto& fg = suggestedFeeds_[std::max(0, std::min<int>(exploreSelectedIdx_, static_cast<int>(suggestedFeeds_.size()) - 1))];
        renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 180.0f, 22.0f, theme_.surfaceContainerLow);
        M3EComponents::drawAvatar(renderer_, imageCache_, theme_, fg.avatar, fg.displayName, 30.0f, 48.0f, 44.0f, true);
        renderer_.drawTextTruncated(fg.displayName, 86.0f, 50.0f, 280.0f, M3ETheme::typography().headline, theme_.onSurface, true);
        renderer_.drawTextTruncated("by @" + fg.creator.handle + "  ·  " + formatCompactCount(fg.likeCount) + " likes",
                                    86.0f, 72.0f, 280.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
        renderer_.drawWrappedText(fg.description, 30.0f, 106.0f, Renderer::kTopW - 60.0f, M3ETheme::typography().bodyMedium, theme_.onSurface, 4);
        renderer_.drawText("Press A to Pin / Unpin this Feed on your Home tab!",
                           30.0f, 194.0f, M3ETheme::typography().labelSmall, theme_.primary, true);
        return;
    }

    // Default Explore hero banner + Trending highlight
    renderer_.drawGradientRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 84.0f, theme_.heroGradTop, theme_.heroGradBottom);
    renderer_.drawIcon(IconType::Trending, 38.0f, 72.0f, 24.0f, rgbHex(0xFFFFFF));
    renderer_.drawText("Discover Bluesky", 60.0f, 48.0f, M3ETheme::typography().headline, rgbHex(0xFFFFFF), true);
    renderer_.drawText("Tap Search bar or press X to search posts, #hashtags & people.",
                       60.0f, 74.0f, M3ETheme::typography().labelLarge, rgbHex(0xE0F2FF));

    if (!trends_.empty()) {
        const auto& t = trends_[std::max(0, std::min<int>(exploreSelectedIdx_, static_cast<int>(trends_.size()) - 1))];
        renderer_.drawRoundedRect(12.0f, 126.0f, Renderer::kTopW - 24.0f, 90.0f, 18.0f, theme_.surfaceContainerLow);
        renderer_.drawText("TRENDING NOW", 26.0f, 136.0f, 0.34f, theme_.primary, true);
        renderer_.drawTextTruncated(t.displayName, 26.0f, 152.0f, 340.0f, M3ETheme::typography().headline, theme_.onSurface, true);
        std::string meta = (t.category.empty() ? "Trending" : t.category);
        if (t.postCount > 0) meta += "  ·  " + formatCompactCount(t.postCount) + " posts";
        renderer_.drawText(meta, 26.0f, 180.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
    }
}

void MoonskyApp::renderExploreBottom() {
    // Expressive Search Pill Bar at top
    renderer_.drawRect(0, 0, Renderer::kBotW, 34.0f, theme_.surfaceContainerLow);
    renderer_.drawPill(8.0f, 5.0f, Renderer::kBotW - 16.0f, 24.0f, theme_.surfaceContainerHigh);
    renderer_.drawIcon(IconType::Search, 22.0f, 17.0f, 11.0f, theme_.primary);
    renderer_.drawTextTruncated(searchQuery_.empty() ? "Search Bluesky... (Tap or X)" : searchQuery_,
                                34.0f, 10.0f, Renderer::kBotW - 50.0f, M3ETheme::typography().labelLarge,
                                searchQuery_.empty() ? theme_.onSurfaceVariant : theme_.onSurface);

    static const char* kTabs[5] = {"Trends", "Posts", "People", "Feeds", "Suggest"};
    static const float kWidths[5] = {54.0f, 52.0f, 58.0f, 54.0f, 70.0f};
    float cx = 6.0f;
    for (int i = 0; i < 5; ++i) {
        std::string lbl = kTabs[i];
        if (i == 1 && exploreSubTab_ == 1) lbl = (searchSort_ == "top") ? "Top" : "Latest";
        M3EComponents::drawChip(renderer_, theme_, Rect{cx, 38.0f, kWidths[i], 22.0f}, lbl, exploreSubTab_ == i);
        cx += kWidths[i] + 4.0f;
    }

    constexpr float listTop = 64.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;
    renderer_.pushClip(0, listTop, Renderer::kBotW, listBot - listTop);
    float y = listTop + 4.0f - exploreScroll_.offset();

    if (exploreSubTab_ == 0) {
        for (size_t i = 0; i < trends_.size(); ++i) {
            bool sel = static_cast<int>(i) == exploreSelectedIdx_;
            if (y + 44.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f, 1.5f, theme_.primary);
                renderer_.drawPill(14.0f, y + 11.0f, 22.0f, 18.0f, theme_.primaryContainer);
                renderer_.drawText(std::to_string(i + 1), 25.0f, y + 14.0f, 0.34f, theme_.onPrimaryContainer, true, true);
                renderer_.drawTextTruncated(trends_[i].displayName, 44.0f, y + 7.0f, 248.0f,
                                            M3ETheme::typography().titleMedium, theme_.onSurface, true);
                std::string sub = trends_[i].category.empty() ? "Tap to search posts" : trends_[i].category;
                renderer_.drawTextTruncated(sub, 44.0f, y + 22.0f, 248.0f, 0.32f, theme_.onSurfaceVariant);
            }
            y += 48.0f;
        }
    } else if (exploreSubTab_ == 1) {
        for (size_t i = 0; i < searchPosts_.size(); ++i) {
            float h = M3EComponents::measurePostCardHeight(renderer_, searchPosts_[i], Renderer::kBotW - 16.0f, true);
            if (y + h >= listTop - 10.0f && y <= listBot + 10.0f) {
                M3EComponents::drawPostCard(renderer_, imageCache_, theme_, searchPosts_[i],
                                            8.0f, y, Renderer::kBotW - 16.0f, static_cast<int>(i) == exploreSelectedIdx_);
            }
            y += h + 6.0f;
        }
    } else if (exploreSubTab_ == 2 || exploreSubTab_ == 4) {
        const auto& vec = (exploreSubTab_ == 2) ? searchActors_ : suggestedActors_;
        for (size_t i = 0; i < vec.size(); ++i) {
            bool sel = static_cast<int>(i) == exploreSelectedIdx_;
            if (y + 44.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f, 1.5f, theme_.primary);
                M3EComponents::drawAvatar(renderer_, imageCache_, theme_, vec[i].avatar, vec[i].bestName(), 14.0f, y + 7.0f, 28.0f);
                renderer_.drawTextTruncated(vec[i].bestName(), 48.0f, y + 7.0f, 175.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
                renderer_.drawTextTruncated("@" + vec[i].handle, 48.0f, y + 22.0f, 175.0f, 0.32f, theme_.onSurfaceVariant);
                M3EComponents::drawButton(renderer_, theme_, Rect{232.0f, y + 10.0f, 70.0f, 22.0f},
                                          vec[i].isFollowing() ? "Following" : "Follow",
                                          vec[i].isFollowing() ? ButtonStyle::Outlined : ButtonStyle::Filled);
            }
            y += 48.0f;
        }
    } else if (exploreSubTab_ == 3) {
        for (size_t i = 0; i < suggestedFeeds_.size(); ++i) {
            bool sel = static_cast<int>(i) == exploreSelectedIdx_;
            if (y + 44.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f, 1.5f, theme_.primary);
                M3EComponents::drawAvatar(renderer_, imageCache_, theme_, suggestedFeeds_[i].avatar,
                                          suggestedFeeds_[i].displayName, 14.0f, y + 7.0f, 28.0f);
                renderer_.drawTextTruncated(suggestedFeeds_[i].displayName, 48.0f, y + 7.0f, 185.0f,
                                            M3ETheme::typography().titleMedium, theme_.onSurface, true);
                renderer_.drawTextTruncated("@" + suggestedFeeds_[i].creator.handle, 48.0f, y + 22.0f, 185.0f,
                                            0.32f, theme_.onSurfaceVariant);
                renderer_.drawPill(242.0f, y + 11.0f, 60.0f, 20.0f, theme_.primaryContainer);
                renderer_.drawText("Pin", 272.0f, y + 15.0f, 0.34f, theme_.onPrimaryContainer, true, true);
            }
            y += 48.0f;
        }
    }
    renderer_.popClip();
}

// =========================================================================
// DIRECT MESSAGES (CHAT LIST & CHAT ROOM)
// =========================================================================

void MoonskyApp::updateChatList(float dt, const InputState& in) {
    if (in.pressedL() || in.pressedR()) {
        chatSubTab_ = 1 - chatSubTab_;
        fetchConvos();
    }

    constexpr float listTop = 32.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;

    // Compact top strip (no redundant "Messages" title!): Inbox, Requests, Refresh + '+' New DM button
    if ((in.tapped && in.tapY < listTop && in.tapX > Renderer::kBotW - 34.0f) || in.pressedX()) {
        std::string handle;
        if (InputManager::promptText("Enter @handle to message", handle, 80) && !handle.empty()) {
            if (!handle.empty() && handle[0] == '@') handle.erase(0, 1);
            loading_ = true;
            worker_.enqueue([this, handle]() {
                std::string did, err;
                bool ok = client_.resolveHandle(handle, did, err);
                worker_.postToMain([this, ok, did, err]() {
                    loading_ = false;
                    if (ok) openChatWithActor(did);
                    else snackbar_.show("User not found: " + err, true);
                });
            });
        }
        return;
    }

    if (in.tapped && in.tapY < listTop) {
        if (in.tapX < 92.0f) { chatSubTab_ = 0; fetchConvos(); }
        else if (in.tapX < 186.0f) { chatSubTab_ = 1; fetchConvos(); }
        else fetchConvos();
        return;
    }

    chatListScroll_.setBounds(convos_.size() * 54.0f + 12.0f, listBot - listTop);
    if (std::fabs(in.cpadY) > 0.01f) {
        chatListScroll_.scrollBy(-in.cpadY * 260.0f * dt);
        if (!convos_.empty()) {
            int idx = static_cast<int>((chatListScroll_.offset() + 20.0f) / 54.0f);
            chatSelectedIdx_ = std::max(0, std::min(idx, static_cast<int>(convos_.size()) - 1));
        }
    }
    if (in.touchDown && in.touchY >= listTop && in.touchY < listBot) chatListScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && chatListScroll_.isDragging()) chatListScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && chatListScroll_.isDragging()) chatListScroll_.endDrag();
    chatListScroll_.update(dt);

    if (!convos_.empty()) {
        chatSelectedIdx_ = std::max(0, std::min(chatSelectedIdx_, static_cast<int>(convos_.size()) - 1));
        if (in.navDown && chatSelectedIdx_ + 1 < static_cast<int>(convos_.size())) {
            chatSelectedIdx_++;
            chatListScroll_.ensureVisible(chatSelectedIdx_ * 54.0f, (chatSelectedIdx_ + 1) * 54.0f);
        } else if (in.navUp && chatSelectedIdx_ > 0) {
            chatSelectedIdx_--;
            chatListScroll_.ensureVisible(chatSelectedIdx_ * 54.0f, (chatSelectedIdx_ + 1) * 54.0f);
        }
        auto openSel = [&]() {
            activeConvo_ = convos_[chatSelectedIdx_];
            activeMessages_.clear();
            pushScreen(AppScreen::ChatRoom);
            fetchConvoMessages(activeConvo_.id);
        };
        if (in.pressedA()) openSel();
        if (in.tapped && in.tapY >= listTop && in.tapY < listBot) {
            int idx = static_cast<int>((in.tapY - listTop + chatListScroll_.offset()) / 54.0f);
            if (idx >= 0 && idx < static_cast<int>(convos_.size())) {
                chatSelectedIdx_ = idx;
                openSel();
            }
        }
    }
}

void MoonskyApp::renderChatListTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Direct Messages", uiSession_.handle, isNew3ds_, loading_);
    if (convos_.empty()) {
        renderer_.drawIcon(IconType::Chat, Renderer::kTopW * 0.5f, 96.0f, 32.0f, theme_.primary);
        renderer_.drawText(chatSubTab_ == 1 ? "No message requests" : "Your Bluesky DMs",
                           Renderer::kTopW * 0.5f, 128.0f, M3ETheme::typography().titleLarge, theme_.onSurface, true, true);
        renderer_.drawText("Tap + or press X to start a new conversation.",
                           Renderer::kTopW * 0.5f, 150.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant, false, true);
        renderer_.drawText("Tip: Enable 'Direct messages' on your App Password in Bluesky Settings.",
                           Renderer::kTopW * 0.5f, 174.0f, 0.34f, theme_.primary, false, true);
        return;
    }

    const auto& c = convos_[std::max(0, std::min<int>(chatSelectedIdx_, static_cast<int>(convos_.size()) - 1))];
    const auto* other = c.otherMember(uiSession_.did);
    renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 184.0f, 22.0f, theme_.surfaceContainerLow);
    if (other) {
        M3EComponents::drawAvatar(renderer_, imageCache_, theme_, other->avatar, other->bestName(), 30.0f, 48.0f, 44.0f, true);
        renderer_.drawTextTruncated(other->bestName(), 86.0f, 50.0f, 270.0f, M3ETheme::typography().headline, theme_.onSurface, true);
        renderer_.drawTextTruncated("@" + other->handle, 86.0f, 72.0f, 270.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
    }
    renderer_.drawRoundedRect(26.0f, 108.0f, Renderer::kTopW - 52.0f, 68.0f, 16.0f, theme_.surfaceContainerHigh);
    renderer_.drawWrappedText(c.lastMessage.text.empty() ? "No messages yet" : c.lastMessage.text,
                              36.0f, 118.0f, Renderer::kTopW - 72.0f, M3ETheme::typography().bodyLarge, theme_.onSurface, 3);
    renderer_.drawText("Press A or tap conversation to open Chat Room",
                       Renderer::kTopW * 0.5f, 192.0f, M3ETheme::typography().labelLarge, theme_.primary, true, true);
}

void MoonskyApp::renderChatListBottom() {
    // Compact top control bar (no redundant "Messages" header!)
    renderer_.drawRect(0, 0.0f, Renderer::kBotW, 31.0f, theme_.surfaceContainerLow);
    M3EComponents::drawChip(renderer_, theme_, Rect{6.0f, 4.5f, 84.0f, 22.0f}, "Inbox", chatSubTab_ == 0);
    M3EComponents::drawChip(renderer_, theme_, Rect{95.0f, 4.5f, 90.0f, 22.0f}, "Requests", chatSubTab_ == 1);
    M3EComponents::drawChip(renderer_, theme_, Rect{190.0f, 4.5f, 86.0f, 22.0f}, "Refresh", false);
    renderer_.drawCircle(Renderer::kBotW - 17.0f, 15.5f, 11.5f, theme_.primaryContainer);
    renderer_.drawIcon(IconType::Plus, Renderer::kBotW - 17.0f, 15.5f, 11.0f, theme_.onPrimaryContainer);
    if (loading_) {
        float prog = 0.35f + 0.35f * (0.5f + 0.5f * std::sin(elapsedSec_ * 2.2f));
        renderer_.drawWavyProgress(0.0f, 30.5f, Renderer::kBotW, prog, elapsedSec_ * 4.5f,
                                   theme_.surfaceContainerHighest, theme_.primary);
    } else {
        renderer_.drawRect(0, 31.0f, Renderer::kBotW, 1.0f, theme_.outlineVariant);
    }

    constexpr float listTop = 32.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;
    renderer_.pushClip(0, listTop, Renderer::kBotW, listBot - listTop);
    float y = listTop + 4.0f - chatListScroll_.offset();
    for (size_t i = 0; i < convos_.size(); ++i) {
        const auto& c = convos_[i];
        const auto* other = c.otherMember(uiSession_.did);
        bool sel = static_cast<int>(i) == chatSelectedIdx_;
        if (y + 50.0f >= listTop && y <= listBot) {
            renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 48.0f, 14.0f,
                                      sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
            if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 48.0f, 14.0f, 1.6f, theme_.primary);
            std::string name = other ? other->bestName() : "Chat";
            M3EComponents::drawAvatar(renderer_, imageCache_, theme_, other ? other->avatar : "", name, 14.0f, y + 9.0f, 30.0f);
            renderer_.drawTextTruncated(name, 52.0f, y + 7.0f, 200.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
            renderer_.drawTextTruncated(c.lastMessage.text, 52.0f, y + 23.0f, 215.0f, 0.34f, theme_.onSurfaceVariant);
            if (c.unreadCount > 0) {
                renderer_.drawCircle(Renderer::kBotW - 22.0f, y + 24.0f, 7.0f, theme_.primary);
                renderer_.drawText(std::to_string(c.unreadCount), Renderer::kBotW - 22.0f, y + 18.0f, 0.30f, theme_.onPrimary, true, true);
            }
        }
        y += 54.0f;
    }
    renderer_.popClip();
}

void MoonskyApp::updateChatRoom(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 38.0f) {
        fetchConvoMessages(activeConvo_.id);
        return;
    }
    if (!activeMessages_.empty()) {
        msgSelectedIdx_ = std::max(0, std::min(msgSelectedIdx_, static_cast<int>(activeMessages_.size()) - 1));
        if (in.navUp && msgSelectedIdx_ > 0) msgSelectedIdx_--;
        else if (in.navDown && msgSelectedIdx_ + 1 < static_cast<int>(activeMessages_.size())) msgSelectedIdx_++;

        // C-Stick & Left Stick smooth scrolling through top-screen message history
        static float sStickAccum = 0.0f;
        float scrollAxis = (std::fabs(in.cstickY) > 0.01f) ? in.cstickY : in.cpadY;
        if (std::fabs(scrollAxis) > 0.16f) {
            sStickAccum += scrollAxis * dt * 8.5f;
            if (sStickAccum >= 1.0f) {
                if (msgSelectedIdx_ > 0) msgSelectedIdx_--;
                sStickAccum = 0.0f;
            } else if (sStickAccum <= -1.0f) {
                if (msgSelectedIdx_ + 1 < static_cast<int>(activeMessages_.size())) msgSelectedIdx_++;
                sStickAccum = 0.0f;
            }
        } else {
            sStickAccum = 0.0f;
        }
    }

    // Compose & Send message (A or tap main Compose button)
    if (in.pressedA() || (in.tapped && in.tapY >= 46.0f && in.tapY < 86.0f)) {
        std::string txt;
        if (InputManager::promptText("Write message...", txt, 500, true) && !txt.empty()) {
            sendChatMessage(txt);
        }
        return;
    }

    // Quick Emoji Reaction buttons on selected message (y: 98..126)
    if (in.tapped && in.tapY >= 98.0f && in.tapY < 130.0f && !activeMessages_.empty()) {
        static const char* kUtf8[5] = {"\xE2\x9D\xA4\xEF\xB8\x8F", "\xF0\x9F\x91\x8D", "\xF0\x9F\x98\x82", "\xF0\x9F\x94\xA5", "\xF0\x9F\x91\x80"};
        int idx = static_cast<int>((in.tapX - 8.0f) / 61.0f);
        if (idx >= 0 && idx < 5) {
            std::string cid = activeConvo_.id;
            std::string mid = activeMessages_[msgSelectedIdx_].id;
            std::string em = kUtf8[idx];
            worker_.enqueue([this, cid, mid, em]() {
                std::string err;
                bool ok = client_.addReaction(cid, mid, em, err);
                worker_.postToMain([this, ok, cid, err]() {
                    if (ok) {
                        snackbar_.show("Reaction sent!");
                        fetchConvoMessages(cid);
                    } else {
                        snackbar_.show(err, true);
                    }
                });
            });
        }
        return;
    }

    // Convo actions row (y: 142..224)
    if (in.tapped && in.tapY >= 142.0f) {
        std::string cid = activeConvo_.id;
        if (in.tapY < 176.0f) {
            if (in.tapX < 160.0f) {
                bool isReq = (activeConvo_.status == "request");
                bool muted = activeConvo_.muted;
                worker_.enqueue([this, cid, isReq, muted]() {
                    std::string err;
                    bool ok = isReq ? client_.acceptConvo(cid, err)
                                    : (muted ? client_.unmuteConvo(cid, err) : client_.muteConvo(cid, err));
                    worker_.postToMain([this, ok, isReq, muted, err]() {
                        if (ok) {
                            if (isReq) activeConvo_.status = "accepted";
                            else activeConvo_.muted = !muted;
                            snackbar_.show(isReq ? "Request accepted!" : (muted ? "Unmuted chat" : "Muted chat"));
                        } else {
                            snackbar_.show(err, true);
                        }
                    });
                });
            } else if (!activeMessages_.empty()) {
                std::string mid = activeMessages_[msgSelectedIdx_].id;
                worker_.enqueue([this, cid, mid]() {
                    std::string err;
                    bool ok = client_.deleteMessageForSelf(cid, mid, err);
                    worker_.postToMain([this, ok, cid, err]() {
                        if (ok) {
                            snackbar_.show("Message deleted");
                            fetchConvoMessages(cid);
                        } else snackbar_.show(err, true);
                    });
                });
            }
        } else if (in.tapY < 212.0f) {
            if (in.tapX < 160.0f) {
                const auto* other = activeConvo_.otherMember(uiSession_.did);
                if (other) {
                    pushScreen(AppScreen::UserProfile);
                    fetchProfile(other->did, false);
                }
            } else {
                worker_.enqueue([this, cid]() {
                    std::string err;
                    bool ok = client_.leaveConvo(cid, err);
                    worker_.postToMain([this, ok, err]() {
                        if (ok) {
                            snackbar_.show("Left conversation");
                            popScreen();
                            fetchConvos();
                        } else snackbar_.show(err, true);
                    });
                });
            }
        }
    }
    chatMsgScroll_.update(dt);
}

void MoonskyApp::renderChatRoomTop() {
    const auto* other = activeConvo_.otherMember(uiSession_.did);
    M3EComponents::drawStatusBar(renderer_, theme_, other ? other->bestName() : "Chat",
                                 other ? other->handle : "", isNew3ds_, loading_);

    renderer_.pushClip(0, 24.0f, Renderer::kTopW, Renderer::kTopH - 24.0f);
    if (activeMessages_.empty()) {
        renderer_.drawText(loading_ ? "Loading messages..." : "Say hello! Tap 'Send Message' below.",
                           Renderer::kTopW * 0.5f, 112.0f, M3ETheme::typography().titleMedium,
                           theme_.onSurfaceVariant, true, true);
        renderer_.popClip();
        return;
    }

    // Properly follow msgSelectedIdx_ so scrolling up reveals older messages!
    int endIdx = std::max(0, std::min<int>(static_cast<int>(activeMessages_.size()) - 1, msgSelectedIdx_ + 1));
    float curY = Renderer::kTopH - 12.0f;

    for (int i = endIdx; i >= 0 && curY > 20.0f; --i) {
        const auto& m = activeMessages_[i];
        bool mine = (m.senderDid == uiSession_.did);
        bool sel = (i == msgSelectedIdx_);
        float maxW = 240.0f;
        float textH = renderer_.measureWrappedHeight(m.text, maxW - 18.0f, M3ETheme::typography().bodyMedium, 5);
        float bubH = std::max(26.0f, textH + 16.0f + (m.reactions.empty() ? 0.0f : 12.0f));
        float bubW = std::min(maxW, std::max(72.0f, renderer_.measureText(m.text, M3ETheme::typography().bodyMedium) + 22.0f));
        float bx = mine ? (Renderer::kTopW - bubW - 12.0f) : 12.0f;
        float by = curY - bubH;

        uint32_t bg = mine ? theme_.primary : theme_.surfaceContainerHigh;
        uint32_t fg = mine ? theme_.onPrimary : theme_.onSurface;
        renderer_.drawRoundedRect(bx, by, bubW, bubH, 14.0f, bg);
        if (sel) renderer_.drawRoundedRectOutline(bx, by, bubW, bubH, 14.0f, 1.8f, mine ? theme_.tertiary : theme_.primary);
        renderer_.drawWrappedText(m.text, bx + 9.0f, by + 6.0f, bubW - 18.0f,
                                  M3ETheme::typography().bodyMedium, fg, 5);
        if (!m.reactions.empty()) {
            std::string rstr;
            for (const auto& rx : m.reactions) rstr += rx.value + " ";
            renderer_.drawPill(bx + 8.0f, by + bubH - 14.0f, std::min(bubW - 16.0f, 70.0f), 12.0f,
                               theme_.surfaceContainerLowest);
            renderer_.drawTextTruncated(rstr, bx + 13.0f, by + bubH - 13.5f, 60.0f, 0.30f, theme_.onSurface);
        }
        curY = by - 7.0f;
    }
    renderer_.popClip();
}

void MoonskyApp::renderChatRoomBottom() {
    const auto* other = activeConvo_.otherMember(uiSession_.did);
    M3EComponents::drawTopAppBar(renderer_, theme_, other ? other->bestName() : "Chat Room",
                                 true, IconType::Refresh, true, loading_, elapsedSec_);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 46.0f, Renderer::kBotW - 20.0f, 36.0f},
                              "Send Message (A / Tap)", ButtonStyle::Filled, true, true, IconType::Send);

    renderer_.drawText("React to selected message (Stick / D-Pad):", 12.0f, 86.0f, 0.33f, theme_.onSurfaceVariant);
    static const char* kLabels[5] = {"Love", "Like", "Haha", "Fire", "Eyes"};
    for (int i = 0; i < 5; ++i) {
        M3EComponents::drawButton(renderer_, theme_, Rect{8.0f + i * 61.5f, 100.0f, 57.0f, 26.0f},
                                  kLabels[i], ButtonStyle::Tonal);
    }

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 144.0f, 146.0f, 28.0f},
                              activeConvo_.status == "request" ? "Accept Request" : (activeConvo_.muted ? "Unmute Chat" : "Mute Chat"),
                              ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{164.0f, 144.0f, 146.0f, 28.0f},
                              "Delete Msg", ButtonStyle::Outlined, false, true, IconType::Trash);
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 180.0f, 146.0f, 28.0f},
                              "View Profile", ButtonStyle::Tonal, false, true, IconType::Profile);
    M3EComponents::drawButton(renderer_, theme_, Rect{164.0f, 180.0f, 146.0f, 28.0f},
                              "Leave Chat", ButtonStyle::Danger, false, true, IconType::Close);
}

// =========================================================================
// NOTIFICATIONS
// =========================================================================

void MoonskyApp::updateNotifications(float dt, const InputState& in) {
    if (in.pressedL()) { notifSubTab_ = (notifSubTab_ + 3) % 4; fetchNotifications(false); }
    else if (in.pressedR()) { notifSubTab_ = (notifSubTab_ + 1) % 4; fetchNotifications(false); }

    constexpr float listTop = 32.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;

    // Top-right check icon marks all notifications read!
    if ((in.tapped && in.tapY < listTop && in.tapX > Renderer::kBotW - 34.0f) || in.pressedY()) {
        markNotificationsRead();
        return;
    }

    // Compact filter chips at y: 0..31 (no redundant "Notifications" title!)
    if (in.tapped && in.tapY < listTop) {
        static const float kW[4] = {46.0f, 76.0f, 66.0f, 76.0f};
        float cx = 6.0f;
        for (int i = 0; i < 4; ++i) {
            if (Rect{cx, 4.0f, kW[i], 22.0f}.contains(in.tapX, in.tapY)) {
                notifSubTab_ = i;
                fetchNotifications(false);
                return;
            }
            cx += kW[i] + 4.0f;
        }
        return;
    }

    notifScroll_.setBounds(notifications_.size() * 52.0f + 16.0f, listBot - listTop);
    if (std::fabs(in.cpadY) > 0.01f) {
        notifScroll_.scrollBy(-in.cpadY * 270.0f * dt);
        if (!notifications_.empty()) {
            int idx = static_cast<int>((notifScroll_.offset() + 20.0f) / 52.0f);
            notifSelectedIdx_ = std::max(0, std::min(idx, static_cast<int>(notifications_.size()) - 1));
        }
    }
    if (in.touchDown && in.touchY >= listTop && in.touchY < listBot) notifScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && notifScroll_.isDragging()) notifScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && notifScroll_.isDragging()) notifScroll_.endDrag();
    notifScroll_.update(dt);

    if (notifScroll_.pullTriggered()) {
        notifScroll_.consumePullTrigger();
        fetchNotifications(false);
    }

    if (!notifications_.empty()) {
        notifSelectedIdx_ = std::max(0, std::min(notifSelectedIdx_, static_cast<int>(notifications_.size()) - 1));
        if (in.navDown && notifSelectedIdx_ + 1 < static_cast<int>(notifications_.size())) {
            notifSelectedIdx_++;
            notifScroll_.ensureVisible(notifSelectedIdx_ * 52.0f, (notifSelectedIdx_ + 1) * 52.0f);
        } else if (in.navUp && notifSelectedIdx_ > 0) {
            notifSelectedIdx_--;
            notifScroll_.ensureVisible(notifSelectedIdx_ * 52.0f, (notifSelectedIdx_ + 1) * 52.0f);
        }
        auto openSel = [&]() {
            const auto& n = notifications_[notifSelectedIdx_];
            if (n.reason == "follow" || n.reason == "starterpack-joined") {
                pushScreen(AppScreen::UserProfile);
                fetchProfile(n.author.did, false);
            } else {
                std::string target = !n.reasonSubject.empty() ? n.reasonSubject : n.uri;
                openThread(target);
            }
        };
        if (in.pressedA()) openSel();
        if (in.tapped && in.tapY >= listTop && in.tapY < listBot) {
            int idx = static_cast<int>((in.tapY - listTop + notifScroll_.offset()) / 52.0f);
            if (idx >= 0 && idx < static_cast<int>(notifications_.size())) {
                if (notifSelectedIdx_ == idx) openSel();
                else notifSelectedIdx_ = idx;
            }
        }
    }
}

void MoonskyApp::renderNotificationsTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Notifications", uiSession_.handle, isNew3ds_, loading_);
    if (notifications_.empty()) {
        renderer_.drawIcon(IconType::Bell, Renderer::kTopW * 0.5f, 102.0f, 32.0f, theme_.primary);
        renderer_.drawText("All caught up!", Renderer::kTopW * 0.5f, 136.0f,
                           M3ETheme::typography().titleLarge, theme_.onSurface, true, true);
        return;
    }
    const auto& n = notifications_[std::max(0, std::min<int>(notifSelectedIdx_, static_cast<int>(notifications_.size()) - 1))];
    renderer_.drawRoundedRect(14.0f, 32.0f, Renderer::kTopW - 28.0f, 186.0f, 22.0f, theme_.surfaceContainerLow);
    M3EComponents::drawAvatar(renderer_, imageCache_, theme_, n.author.avatar, n.author.bestName(), 30.0f, 46.0f, 42.0f, true);
    renderer_.drawTextTruncated(n.author.bestName(), 84.0f, 48.0f, 270.0f, M3ETheme::typography().headline, theme_.onSurface, true);
    renderer_.drawTextTruncated("@" + n.author.handle + "  ·  " + formatRelativeTime(n.indexedAt),
                                84.0f, 70.0f, 270.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);

    std::string actionText = "interacted with you";
    if (n.reason == "like") actionText = "liked your post";
    else if (n.reason == "repost") actionText = "reposted your post";
    else if (n.reason == "follow") actionText = "followed you";
    else if (n.reason == "reply") actionText = "replied to your post";
    else if (n.reason == "mention") actionText = "mentioned you";
    else if (n.reason == "quote") actionText = "quoted your post";
    else if (n.reason == "starterpack-joined") actionText = "joined via your Starter Pack";

    renderer_.drawPill(28.0f, 98.0f, 180.0f, 20.0f, theme_.primaryContainer);
    renderer_.drawText(actionText, 38.0f, 102.0f, 0.36f, theme_.onPrimaryContainer, true);

    if (!n.recordText.empty()) {
        renderer_.drawWrappedText(n.recordText, 28.0f, 128.0f, Renderer::kTopW - 56.0f,
                                  M3ETheme::typography().bodyLarge, theme_.onSurface, 4);
    }
    renderer_.drawText("A: Open Thread/Profile  ·  Y: Mark All Read  ·  Stick: Scroll",
                       Renderer::kTopW * 0.5f, 198.0f, 0.33f, theme_.primary, true, true);
}

void MoonskyApp::renderNotificationsBottom() {
    // Clean compact filter chip bar at top (no redundant "Notifications" category text!)
    renderer_.drawRect(0, 0.0f, Renderer::kBotW, 31.0f, theme_.surfaceContainerLow);
    static const char* kTabs[4] = {"All", "Mentions", "Follows", "Likes/RP"};
    static const float kW[4] = {46.0f, 76.0f, 66.0f, 76.0f};
    float cx = 6.0f;
    for (int i = 0; i < 4; ++i) {
        M3EComponents::drawChip(renderer_, theme_, Rect{cx, 4.5f, kW[i], 22.0f}, kTabs[i], notifSubTab_ == i);
        cx += kW[i] + 4.0f;
    }
    renderer_.drawCircle(Renderer::kBotW - 17.0f, 15.5f, 11.5f, theme_.primaryContainer);
    renderer_.drawIcon(IconType::Check, Renderer::kBotW - 17.0f, 15.5f, 11.0f, theme_.onPrimaryContainer);
    if (loading_) {
        float prog = 0.35f + 0.35f * (0.5f + 0.5f * std::sin(elapsedSec_ * 2.2f));
        renderer_.drawWavyProgress(0.0f, 30.5f, Renderer::kBotW, prog, elapsedSec_ * 4.5f,
                                   theme_.surfaceContainerHighest, theme_.primary);
    } else {
        renderer_.drawRect(0, 31.0f, Renderer::kBotW, 1.0f, theme_.outlineVariant);
    }

    constexpr float listTop = 32.0f;
    constexpr float listBot = Renderer::kBotH - 40.0f;
    renderer_.pushClip(0, listTop, Renderer::kBotW, listBot - listTop);
    float y = listTop + 4.0f - notifScroll_.offset();
    for (size_t i = 0; i < notifications_.size(); ++i) {
        const auto& n = notifications_[i];
        bool sel = static_cast<int>(i) == notifSelectedIdx_;
        if (y + 48.0f >= listTop && y <= listBot) {
            uint32_t bg = sel ? theme_.surfaceContainerHighest
                              : (n.isRead ? theme_.surfaceContainerLow : theme_.surfaceContainerHigh);
            renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 46.0f, 12.0f, bg);
            if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 46.0f, 12.0f, 1.5f, theme_.primary);

            IconType ico = IconType::Bell;
            uint32_t icoCol = theme_.primary;
            if (n.reason == "like") { ico = IconType::HeartFilled; icoCol = theme_.likeAccent; }
            else if (n.reason == "repost") { ico = IconType::Repost; icoCol = theme_.repostAccent; }
            else if (n.reason == "follow") { ico = IconType::Profile; icoCol = theme_.primary; }
            else if (n.reason == "reply" || n.reason == "mention") { ico = IconType::Reply; icoCol = theme_.tertiary; }
            else if (n.reason == "quote") { ico = IconType::Quote; icoCol = theme_.primary; }

            renderer_.drawIcon(ico, 22.0f, y + 23.0f, 12.0f, icoCol);
            M3EComponents::drawAvatar(renderer_, imageCache_, theme_, n.author.avatar, n.author.bestName(), 34.0f, y + 10.0f, 24.0f);
            renderer_.drawTextTruncated(n.author.bestName() + " · " + n.reason, 64.0f, y + 7.0f, 215.0f,
                                        M3ETheme::typography().titleMedium, theme_.onSurface, !n.isRead);
            renderer_.drawTextTruncated(n.recordText.empty() ? ("@" + n.author.handle) : n.recordText,
                                        64.0f, y + 22.0f, 232.0f, 0.33f, theme_.onSurfaceVariant);
            if (!n.isRead) {
                renderer_.drawCircle(Renderer::kBotW - 16.0f, y + 12.0f, 3.5f, theme_.primary);
            }
        }
        y += 52.0f;
    }
    renderer_.popClip();
}

// =========================================================================
// PROFILE VIEW (OWN PROFILE HUB & ANY ACTOR PROFILE + ALL 8 TABS)
// =========================================================================

void MoonskyApp::updateProfile(float dt, const InputState& in) {
    bool isStackScreen = (currentScreen() == AppScreen::UserProfile);
    if (isStackScreen && (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f))) {
        popScreen();
        return;
    }

    // L / R cycles through all 8 official Bluesky profile tabs!
    if (in.pressedL()) { profileSubTab_ = (profileSubTab_ + 7) % 8; fetchProfileContent(false); }
    else if (in.pressedR()) { profileSubTab_ = (profileSubTab_ + 1) % 8; fetchProfileContent(false); }

    // On MainTabs (own profile), skip the redundant "My Profile" TopAppBar for +34px more content!
    float baseY = isStackScreen ? 36.0f : 4.0f;

    // Top right icon only when stacked UserProfile bar is visible
    if (isStackScreen && in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 38.0f) {
        fetchProfile(viewedProfile_.did, false);
        return;
    }

    // Quick Action Row (y: baseY .. baseY + 26)
    if (in.tapped && in.tapY >= baseY && in.tapY < baseY + 28.0f) {
        if (viewingOwnProfile_) {
            if (in.tapX < 66.0f) {
                editDisplayName_ = myProfile_.displayName;
                editBio_ = myProfile_.description;
                editAvatarPath_.clear();
                editBannerPath_.clear();
                pushScreen(AppScreen::EditProfile);
            } else if (in.tapX < 130.0f) {
                pushScreen(AppScreen::Bookmarks);
                fetchBookmarks(false);
            } else if (in.tapX < 186.0f) {
                pushScreen(AppScreen::Lists);
                fetchMyLists();
            } else if (in.tapX < 252.0f) {
                modSelectedIdx_ = 0;
                pushScreen(AppScreen::Moderation);
            } else {
                settingsSelectedIdx_ = 0;
                pushScreen(AppScreen::Settings);
            }
        } else {
            if (in.tapX < 84.0f) {
                toggleFollow(viewedProfile_);
            } else if (in.tapX < 146.0f) {
                openChatWithActor(viewedProfile_.did);
            } else if (in.tapX < 204.0f) {
                std::string did = viewedProfile_.did;
                bool m = viewedProfile_.viewerMuted;
                worker_.enqueue([this, did, m]() {
                    std::string err;
                    bool ok = m ? client_.unmuteActor(did, err) : client_.muteActor(did, err);
                    worker_.postToMain([this, ok, m]() {
                        if (ok) {
                            viewedProfile_.viewerMuted = !m;
                            snackbar_.show(m ? "Unmuted account" : "Muted account");
                        }
                    });
                });
            } else if (in.tapX < 262.0f) {
                std::string did = viewedProfile_.did;
                bool blk = viewedProfile_.isBlocking();
                std::string bUri = viewedProfile_.viewerBlockingUri;
                worker_.enqueue([this, did, blk, bUri]() {
                    std::string outUri, err;
                    bool ok = blk ? client_.unblock(bUri, err) : client_.block(did, outUri, err);
                    worker_.postToMain([this, ok, blk, outUri]() {
                        if (ok) {
                            viewedProfile_.viewerBlockingUri = blk ? "" : outUri;
                            snackbar_.show(blk ? "Unblocked account" : "Blocked account");
                        }
                    });
                });
            } else {
                reportSubjectDid_ = viewedProfile_.did;
                reportSubjectPost_ = StrongRef{};
                reportReasonIdx_ = 0;
                reportNote_.clear();
                pushScreen(AppScreen::ReportSheet);
            }
        }
        return;
    }

    // Followers / Following / Sub-tabs strip (y: baseY + 29 .. baseY + 54)
    if (in.tapped && in.tapY >= baseY + 28.0f && in.tapY < baseY + 54.0f) {
        if (in.tapX < 74.0f) {
            openActorList("Followers", "followers", viewedProfile_.did);
        } else if (in.tapX < 148.0f) {
            openActorList("Following", "follows", viewedProfile_.did);
        } else {
            profileSubTab_ = (profileSubTab_ + 1) % 8;
            fetchProfileContent(false);
        }
        return;
    }

    float listTop = baseY + 56.0f;
    float listBot = isStackScreen ? Renderer::kBotH : (Renderer::kBotH - 40.0f);

    std::vector<float> itemY, itemH;
    float totalH = 4.0f;
    if (profileSubTab_ <= 4) {
        for (const auto& p : profilePosts_) {
            float h = M3EComponents::measurePostCardHeight(renderer_, p, Renderer::kBotW - 16.0f, true);
            itemY.push_back(totalH);
            itemH.push_back(h);
            totalH += h + 6.0f;
        }
    } else {
        size_t count = (profileSubTab_ == 5) ? profileFeeds_.size()
                       : ((profileSubTab_ == 6) ? profileLists_.size() : profileStarterPacks_.size());
        for (size_t i = 0; i < count; ++i) {
            itemY.push_back(totalH);
            itemH.push_back(42.0f);
            totalH += 48.0f;
        }
    }
    size_t count = itemY.size();
    profileScroll_.setBounds(totalH + 8.0f, listBot - listTop);

    // Left Stick smooth scrolling!
    if (std::fabs(in.cpadY) > 0.01f) {
        profileScroll_.scrollBy(-in.cpadY * 280.0f * dt);
        if (count > 0) {
            profileSelectedIdx_ = findSelectedRowForScroll(itemY, itemH, profileScroll_.offset());
        }
    }

    if (in.touchDown && in.touchY >= listTop && in.touchY < listBot) profileScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && profileScroll_.isDragging()) profileScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && profileScroll_.isDragging()) profileScroll_.endDrag();
    profileScroll_.update(dt);

    if (count > 0) {
        profileSelectedIdx_ = std::max(0, std::min(profileSelectedIdx_, static_cast<int>(count) - 1));
        if (in.navDown && profileSelectedIdx_ + 1 < static_cast<int>(count)) {
            profileSelectedIdx_++;
            profileScroll_.ensureVisible(itemY[profileSelectedIdx_], itemY[profileSelectedIdx_] + itemH[profileSelectedIdx_]);
        } else if (in.navUp && profileSelectedIdx_ > 0) {
            profileSelectedIdx_--;
            profileScroll_.ensureVisible(itemY[profileSelectedIdx_], itemY[profileSelectedIdx_] + itemH[profileSelectedIdx_]);
        }
        int actIdx = -1;
        if (in.pressedA()) actIdx = profileSelectedIdx_;
        if (in.tapped && in.tapY >= listTop && in.tapY < listBot) {
            float cy = in.tapY - listTop + profileScroll_.offset();
            for (size_t i = 0; i < count; ++i) {
                if (cy >= itemY[i] && cy <= itemY[i] + itemH[i]) {
                    if (profileSelectedIdx_ == static_cast<int>(i)) actIdx = static_cast<int>(i);
                    else profileSelectedIdx_ = static_cast<int>(i);
                    break;
                }
            }
        }
        if (actIdx >= 0) {
            if (profileSubTab_ <= 4) openThread(profilePosts_[actIdx].uri);
            else if (profileSubTab_ == 6) openListDetail(profileLists_[actIdx]);
            else if (profileSubTab_ == 7) openStarterPack(profileStarterPacks_[actIdx].uri);
        }
        if (profileSubTab_ <= 4 && in.pressedY()) toggleLike(profilePosts_[profileSelectedIdx_]);
        if (profileSubTab_ <= 4 && in.pressedX()) openPostActions(profilePosts_[profileSelectedIdx_]);
    }
}

void MoonskyApp::renderProfileTop() {
    const auto& p = viewedProfile_;
    M3EComponents::drawStatusBar(renderer_, theme_, p.bestName().empty() ? "Profile" : p.bestName(),
                                 uiSession_.handle, isNew3ds_, loading_);

    float sy = topShowcaseScroll_;
    renderer_.pushClip(0, 22.0f, Renderer::kTopW, Renderer::kTopH - 40.0f);

    // Banner (y: 22..86)
    renderer_.drawGradientRect(0, 22.0f - sy, Renderer::kTopW, 64.0f, theme_.heroGradTop, theme_.heroGradBottom);
    CachedImage* ban = imageCache_.getOrRequest(p.banner, 384, false);
#ifdef __3DS__
    if (ban && ban->ready && !ban->frames.empty()) {
        float bannerY = 22.0f - sy;
        float scale = std::max(Renderer::kTopW / ban->origW, 64.0f / ban->origH);
        float w = ban->origW * scale;
        float h = ban->origH * scale;
        renderer_.pushClip(0.0f, bannerY, Renderer::kTopW, 64.0f);
        renderer_.drawTexture(ban->currentImage(), (Renderer::kTopW - w) * 0.5f, bannerY + (64.0f - h) * 0.5f,
                              w, h, ban->fadeAlpha);
        renderer_.popClip();
    }
#else
    (void)ban;
#endif

    // Expressive overlapping avatar with surface border
    renderer_.drawCircle(42.0f, 84.0f - sy, 27.0f, theme_.surface);
    M3EComponents::drawAvatar(renderer_, imageCache_, theme_, p.avatar, p.bestName(), 18.0f, 60.0f - sy, 48.0f, true);

    // Name, Handle, Verified, Follows You badge
    renderer_.drawTextTruncated(p.bestName(), 76.0f, 90.0f - sy, 240.0f, M3ETheme::typography().headline, theme_.onSurface, true);
    if (p.isVerified) {
        float nw = std::min(240.0f, renderer_.measureText(p.bestName(), M3ETheme::typography().headline));
        renderer_.drawIcon(IconType::Verified, 76.0f + nw + 10.0f, 98.0f - sy, 12.0f, theme_.verifiedAccent);
    }
    renderer_.drawTextTruncated("@" + p.handle, 76.0f, 108.0f - sy, 220.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);

    if (p.isFollowedBy()) {
        renderer_.drawPill(Renderer::kTopW - 88.0f, 92.0f - sy, 76.0f, 16.0f, theme_.primaryContainer);
        renderer_.drawText("Follows you", Renderer::kTopW - 50.0f, 94.5f - sy, 0.30f, theme_.onPrimaryContainer, true, true);
    }

    // Counters pill row
    std::string stats = formatCompactCount(p.followersCount) + " followers  ·  " +
                        formatCompactCount(p.followsCount) + " following  ·  " +
                        formatCompactCount(p.postsCount) + " posts";
    renderer_.drawText(stats, 16.0f, 126.0f - sy, M3ETheme::typography().labelLarge, theme_.primary, true);

    // Full Bio text (scrollable with C-Stick!)
    float bioH = renderer_.drawWrappedText(p.description.empty() ? "No bio yet." : p.description,
                                           16.0f, 144.0f - sy, Renderer::kTopW - 36.0f, M3ETheme::typography().bodyMedium,
                                           theme_.onSurface, 18);
    float contentBottom = 144.0f + bioH + 10.0f;
    float viewH = Renderer::kTopH - 40.0f;
    topShowcaseMaxScroll_ = std::max(0.0f, contentBottom - (Renderer::kTopH - 18.0f));

    if (topShowcaseMaxScroll_ > 1.0f) {
        float trackY = 26.0f;
        float trackH = viewH - 8.0f;
        float thumbH = std::max(22.0f, trackH * (viewH / std::max(viewH + 1.0f, viewH + topShowcaseMaxScroll_)));
        float frac = std::max(0.0f, std::min(1.0f, sy / topShowcaseMaxScroll_));
        float thumbY = trackY + frac * (trackH - thumbH);
        renderer_.drawPill(Renderer::kTopW - 6.0f, trackY, 3.0f, trackH, colorScaleAlpha(theme_.outlineVariant, 0.45f));
        renderer_.drawPill(Renderer::kTopW - 6.0f, thumbY, 3.0f, thumbH, theme_.primary);
    }
    renderer_.popClip();

    // Bottom active tab hint
    static const char* kTabNames[8] = {"Posts", "Replies", "Media", "Videos", "Likes", "Feeds", "Lists", "Starter Packs"};
    renderer_.drawRect(0, Renderer::kTopH - 18.0f, Renderer::kTopW, 18.0f, theme_.surfaceContainer);
    renderer_.drawText("Tab: " + std::string(kTabNames[profileSubTab_]) + " (L/R)  ·  A:Open  Y:Like  X:Actions  C-Stick:Top",
                       Renderer::kTopW * 0.5f, Renderer::kTopH - 15.0f, 0.30f, theme_.onSurfaceVariant, false, true);
}

void MoonskyApp::renderProfileBottom() {
    bool isStackScreen = (currentScreen() == AppScreen::UserProfile);
    if (isStackScreen) {
        M3EComponents::drawTopAppBar(renderer_, theme_, "@" + viewedProfile_.handle,
                                     true, IconType::Refresh, true, loading_, elapsedSec_);
    } else {
        // No redundant "My Profile" category header on MainTabs!
        renderer_.drawRect(0, 0.0f, Renderer::kBotW, 59.0f, theme_.surfaceContainerLow);
    }

    float baseY = isStackScreen ? 38.0f : 4.0f;

    // Action row (y: baseY .. baseY + 24)
    if (viewingOwnProfile_) {
        M3EComponents::drawButton(renderer_, theme_, Rect{6.0f, baseY, 58.0f, 24.0f}, "Edit", ButtonStyle::Tonal);
        M3EComponents::drawButton(renderer_, theme_, Rect{68.0f, baseY, 62.0f, 24.0f}, "Saved", ButtonStyle::Tonal);
        M3EComponents::drawButton(renderer_, theme_, Rect{134.0f, baseY, 50.0f, 24.0f}, "Lists", ButtonStyle::Outlined);
        M3EComponents::drawButton(renderer_, theme_, Rect{188.0f, baseY, 62.0f, 24.0f}, "Safety", ButtonStyle::Outlined);
        M3EComponents::drawButton(renderer_, theme_, Rect{254.0f, baseY, 60.0f, 24.0f}, "Prefs", ButtonStyle::Filled);
    } else {
        M3EComponents::drawButton(renderer_, theme_, Rect{6.0f, baseY, 76.0f, 24.0f},
                                  viewedProfile_.isFollowing() ? "Following" : "Follow",
                                  viewedProfile_.isFollowing() ? ButtonStyle::Outlined : ButtonStyle::Filled);
        M3EComponents::drawButton(renderer_, theme_, Rect{86.0f, baseY, 58.0f, 24.0f}, "DM", ButtonStyle::Tonal);
        M3EComponents::drawButton(renderer_, theme_, Rect{148.0f, baseY, 54.0f, 24.0f},
                                  viewedProfile_.viewerMuted ? "Unmute" : "Mute", ButtonStyle::Outlined);
        M3EComponents::drawButton(renderer_, theme_, Rect{206.0f, baseY, 54.0f, 24.0f},
                                  viewedProfile_.isBlocking() ? "Unblk" : "Block", ButtonStyle::Danger);
        M3EComponents::drawButton(renderer_, theme_, Rect{264.0f, baseY, 50.0f, 24.0f}, "Report", ButtonStyle::Danger);
    }

    // Followers / Following / Active Tab cycler
    float chipY = baseY + 29.0f;
    static const char* kTabNames[8] = {"Posts", "Replies", "Media", "Videos", "Likes", "Feeds", "Lists", "Packs"};
    M3EComponents::drawChip(renderer_, theme_, Rect{6.0f, chipY, 68.0f, 22.0f}, "Followers", false);
    M3EComponents::drawChip(renderer_, theme_, Rect{78.0f, chipY, 68.0f, 22.0f}, "Following", false);
    M3EComponents::drawChip(renderer_, theme_, Rect{150.0f, chipY, 164.0f, 22.0f},
                            "Tab: " + std::string(kTabNames[profileSubTab_]) + " (Tap/LR)", true);

    float listTop = isStackScreen ? 94.0f : 60.0f;
    if (!isStackScreen) {
        if (loading_) {
            float prog = 0.35f + 0.35f * (0.5f + 0.5f * std::sin(elapsedSec_ * 2.2f));
            renderer_.drawWavyProgress(0.0f, listTop - 1.5f, Renderer::kBotW, prog, elapsedSec_ * 4.5f,
                                       theme_.surfaceContainerHighest, theme_.primary);
        } else {
            renderer_.drawRect(0, listTop - 1.0f, Renderer::kBotW, 1.0f, theme_.outlineVariant);
        }
    }

    float listBot = isStackScreen ? Renderer::kBotH : (Renderer::kBotH - 40.0f);
    renderer_.pushClip(0, listTop, Renderer::kBotW, listBot - listTop);
    float y = listTop + 4.0f - profileScroll_.offset();

    if (profileSubTab_ <= 4) {
        for (size_t i = 0; i < profilePosts_.size(); ++i) {
            float h = M3EComponents::measurePostCardHeight(renderer_, profilePosts_[i], Renderer::kBotW - 16.0f, true);
            if (y + h >= listTop - 10.0f && y <= listBot + 10.0f) {
                M3EComponents::drawPostCard(renderer_, imageCache_, theme_, profilePosts_[i],
                                            8.0f, y, Renderer::kBotW - 16.0f, static_cast<int>(i) == profileSelectedIdx_);
            }
            y += h + 6.0f;
        }
    } else if (profileSubTab_ == 5) {
        for (size_t i = 0; i < profileFeeds_.size(); ++i) {
            bool sel = static_cast<int>(i) == profileSelectedIdx_;
            if (y + 44.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                renderer_.drawTextTruncated(profileFeeds_[i].displayName, 18.0f, y + 7.0f, 280.0f,
                                            M3ETheme::typography().titleMedium, theme_.onSurface, true);
                renderer_.drawTextTruncated(profileFeeds_[i].description, 18.0f, y + 22.0f, 280.0f, 0.32f, theme_.onSurfaceVariant);
            }
            y += 48.0f;
        }
    } else if (profileSubTab_ == 6) {
        for (size_t i = 0; i < profileLists_.size(); ++i) {
            bool sel = static_cast<int>(i) == profileSelectedIdx_;
            if (y + 44.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                renderer_.drawTextTruncated(profileLists_[i].name, 18.0f, y + 7.0f, 280.0f,
                                            M3ETheme::typography().titleMedium, theme_.onSurface, true);
                renderer_.drawTextTruncated(profileLists_[i].description, 18.0f, y + 22.0f, 280.0f, 0.32f, theme_.onSurfaceVariant);
            }
            y += 48.0f;
        }
    } else {
        for (size_t i = 0; i < profileStarterPacks_.size(); ++i) {
            bool sel = static_cast<int>(i) == profileSelectedIdx_;
            if (y + 44.0f >= listTop && y <= listBot) {
                renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                          sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
                renderer_.drawTextTruncated(profileStarterPacks_[i].name, 18.0f, y + 7.0f, 280.0f,
                                            M3ETheme::typography().titleMedium, theme_.onSurface, true);
                renderer_.drawText(formatCompactCount(profileStarterPacks_[i].joinedAllTimeCount) + " joined",
                                   18.0f, y + 22.0f, 0.32f, theme_.primary);
            }
            y += 48.0f;
        }
    }
    renderer_.popClip();
}

// =========================================================================
// EDIT PROFILE
// =========================================================================

void MoonskyApp::updateEditProfile(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.tapped && in.tapY >= 44.0f) {
        if (in.tapY < 80.0f) {
            InputManager::promptText("Display Name", editDisplayName_, 64);
        } else if (in.tapY < 118.0f) {
            InputManager::promptText("Bio / Description", editBio_, 256, true);
        } else if (in.tapY < 154.0f) {
            if (in.tapX < 160.0f) openSdPicker(SdPickerTarget::ProfileAvatar);
            else openSdPicker(SdPickerTarget::ProfileBanner);
        } else if (in.tapY >= 170.0f && in.tapY < 214.0f) {
            loading_ = true;
            std::string dn = editDisplayName_, bio = editBio_, av = editAvatarPath_, bn = editBannerPath_;
            worker_.enqueue([this, dn, bio, av, bn]() {
                std::string err;
                bool ok = client_.updateProfile(dn, bio, av, bn, err);
                worker_.postToMain([this, ok, err]() {
                    loading_ = false;
                    if (ok) {
                        snackbar_.show("Profile updated!");
                        popScreen();
                        fetchProfile(uiSession_.did, true);
                    } else {
                        snackbar_.show("Update failed: " + err, true);
                    }
                });
            });
        }
    }
}

void MoonskyApp::renderEditProfileTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Edit Profile", uiSession_.handle, isNew3ds_, loading_);
    renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 180.0f, 22.0f, theme_.surfaceContainerLow);
    renderer_.drawText("LIVE PREVIEW", 28.0f, 44.0f, 0.34f, theme_.primary, true);
    renderer_.drawTextTruncated(editDisplayName_.empty() ? uiSession_.handle : editDisplayName_,
                                28.0f, 64.0f, 340.0f, M3ETheme::typography().headline, theme_.onSurface, true);
    renderer_.drawText("@" + uiSession_.handle, 28.0f, 86.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
    renderer_.drawWrappedText(editBio_.empty() ? "(No bio)" : editBio_,
                              28.0f, 110.0f, 344.0f, M3ETheme::typography().bodyMedium, theme_.onSurface, 4);
    if (!editAvatarPath_.empty()) {
        renderer_.drawText("New Avatar: " + editAvatarPath_, 28.0f, 178.0f, 0.32f, theme_.primary);
    }
    if (!editBannerPath_.empty()) {
        renderer_.drawText("New Banner: " + editBannerPath_, 28.0f, 192.0f, 0.32f, theme_.primary);
    }
}

void MoonskyApp::renderEditProfileBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Edit Profile", true, IconType::Check, false, loading_, elapsedSec_);
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 44.0f, Renderer::kBotW - 20.0f, 32.0f},
                              "Display Name: " + (editDisplayName_.empty() ? "(Tap to edit)" : editDisplayName_),
                              ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 82.0f, Renderer::kBotW - 20.0f, 32.0f},
                              "Edit Bio (" + std::to_string(editBio_.size()) + "/256)",
                              ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 120.0f, 146.0f, 32.0f},
                              "Pick Avatar SD", ButtonStyle::Tonal, false, true, IconType::Image);
    M3EComponents::drawButton(renderer_, theme_, Rect{164.0f, 120.0f, 146.0f, 32.0f},
                              "Pick Banner SD", ButtonStyle::Tonal, false, true, IconType::Image);
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 174.0f, Renderer::kBotW - 20.0f, 36.0f},
                              loading_ ? "Saving..." : "Save Profile Changes",
                              ButtonStyle::Filled, true, true, IconType::Check);
}

// =========================================================================
// GENERIC ACTOR LIST (Followers / Following / Likes / Reposts / Mutes / Blocks)
// =========================================================================

void MoonskyApp::updateActorList(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    actorListScroll_.setBounds(actorListItems_.size() * 48.0f + 16.0f, Renderer::kBotH - 36.0f);
    if (std::fabs(in.cpadY) > 0.01f) {
        actorListScroll_.scrollBy(-in.cpadY * 270.0f * dt);
        if (!actorListItems_.empty()) {
            int idx = static_cast<int>((actorListScroll_.offset() + 20.0f) / 48.0f);
            actorListSel_ = std::max(0, std::min(idx, static_cast<int>(actorListItems_.size()) - 1));
        }
    }
    if (in.touchDown && in.touchY >= 36.0f) actorListScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && actorListScroll_.isDragging()) actorListScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && actorListScroll_.isDragging()) actorListScroll_.endDrag();
    actorListScroll_.update(dt);

    if (!actorListItems_.empty()) {
        actorListSel_ = std::max(0, std::min(actorListSel_, static_cast<int>(actorListItems_.size()) - 1));
        if (in.navDown && actorListSel_ + 1 < static_cast<int>(actorListItems_.size())) {
            actorListSel_++;
            actorListScroll_.ensureVisible(actorListSel_ * 48.0f, (actorListSel_ + 1) * 48.0f);
        } else if (in.navUp && actorListSel_ > 0) {
            actorListSel_--;
            actorListScroll_.ensureVisible(actorListSel_ * 48.0f, (actorListSel_ + 1) * 48.0f);
        }
        if (in.pressedA()) {
            pushScreen(AppScreen::UserProfile);
            fetchProfile(actorListItems_[actorListSel_].did, false);
        } else if (in.pressedY()) {
            toggleFollow(actorListItems_[actorListSel_]);
        }
        if (in.tapped && in.tapY >= 36.0f) {
            int idx = static_cast<int>((in.tapY - 40.0f + actorListScroll_.offset()) / 48.0f);
            if (idx >= 0 && idx < static_cast<int>(actorListItems_.size())) {
                actorListSel_ = idx;
                if (in.tapX > 228.0f) toggleFollow(actorListItems_[idx]);
                else {
                    pushScreen(AppScreen::UserProfile);
                    fetchProfile(actorListItems_[idx].did, false);
                }
            }
        }
    }
}

void MoonskyApp::renderActorListTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, actorListTitle_, uiSession_.handle, isNew3ds_, loading_);
    if (actorListItems_.empty()) {
        renderer_.drawText(loading_ ? "Loading accounts..." : "No accounts found.",
                           Renderer::kTopW * 0.5f, 114.0f, M3ETheme::typography().titleLarge,
                           theme_.onSurfaceVariant, true, true);
        return;
    }
    const auto& a = actorListItems_[std::max(0, std::min<int>(actorListSel_, static_cast<int>(actorListItems_.size()) - 1))];
    renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 180.0f, 22.0f, theme_.surfaceContainerLow);
    M3EComponents::drawAvatar(renderer_, imageCache_, theme_, a.avatar, a.bestName(), 30.0f, 48.0f, 46.0f, true);
    renderer_.drawTextTruncated(a.bestName(), 88.0f, 52.0f, 270.0f, M3ETheme::typography().headline, theme_.onSurface, true);
    renderer_.drawTextTruncated("@" + a.handle, 88.0f, 74.0f, 270.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
    renderer_.drawWrappedText(a.description, 30.0f, 108.0f, 340.0f, M3ETheme::typography().bodyMedium, theme_.onSurface, 4);
    renderer_.drawText("A: Open Profile  ·  Y: Follow / Unfollow  ·  Stick: Scroll", 30.0f, 194.0f, 0.34f, theme_.primary, true);
}

void MoonskyApp::renderActorListBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, actorListTitle_, true, IconType::Refresh, false, loading_, elapsedSec_);
    renderer_.pushClip(0, 36.0f, Renderer::kBotW, Renderer::kBotH - 36.0f);
    float y = 40.0f - actorListScroll_.offset();
    for (size_t i = 0; i < actorListItems_.size(); ++i) {
        const auto& a = actorListItems_[i];
        bool sel = static_cast<int>(i) == actorListSel_;
        if (y + 44.0f >= 36.0f && y <= Renderer::kBotH) {
            renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f,
                                      sel ? theme_.surfaceContainerHighest : theme_.surfaceContainerLow);
            if (sel) renderer_.drawRoundedRectOutline(8.0f, y, Renderer::kBotW - 16.0f, 42.0f, 12.0f, 1.5f, theme_.primary);
            M3EComponents::drawAvatar(renderer_, imageCache_, theme_, a.avatar, a.bestName(), 14.0f, y + 7.0f, 28.0f);
            renderer_.drawTextTruncated(a.bestName(), 48.0f, y + 7.0f, 175.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
            renderer_.drawTextTruncated("@" + a.handle, 48.0f, y + 22.0f, 175.0f, 0.32f, theme_.onSurfaceVariant);
            M3EComponents::drawButton(renderer_, theme_, Rect{232.0f, y + 10.0f, 70.0f, 22.0f},
                                      a.isFollowing() ? "Following" : "Follow",
                                      a.isFollowing() ? ButtonStyle::Outlined : ButtonStyle::Filled);
        }
        y += 48.0f;
    }
    renderer_.popClip();
}

} // namespace moonsky
