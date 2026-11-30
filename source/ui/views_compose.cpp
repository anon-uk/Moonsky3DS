#include "ui/app.hpp"
#include "atproto/richtext.hpp"
#include "core/storage.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace moonsky {

namespace {

const char* threadgateName(ThreadgateMode m) {
    switch (m) {
        case ThreadgateMode::Everyone: return "Everyone";
        case ThreadgateMode::MentionedOnly: return "Mentioned";
        case ThreadgateMode::FollowingOnly: return "Following";
        case ThreadgateMode::FollowersOnly: return "Followers";
        case ThreadgateMode::Nobody: return "Nobody";
    }
    return "Everyone";
}

} // namespace

// =========================================================================
// LOGIN & MULTI-ACCOUNT SWITCHER
// =========================================================================

void MoonskyApp::updateLogin(float dt, const InputState& in) {
    (void)dt;
    int totalRows = 6 + static_cast<int>(accounts_.size());
    if (in.navDown) loginSelectedIdx_ = (loginSelectedIdx_ + 1) % totalRows;
    else if (in.navUp) loginSelectedIdx_ = (loginSelectedIdx_ + totalRows - 1) % totalRows;

    auto activateRow = [&](int row) {
        if (row == 0) {
            InputManager::promptText("Handle or Email (e.g. alice.bsky.social)", loginIdent_, 120);
        } else if (row == 1) {
            InputManager::promptText("App Password (from bsky.app Settings)", loginPass_, 120, false, true);
        } else if (row == 2) {
            InputManager::promptText("PDS Server URL (default https://bsky.social)", loginPds_, 128);
            if (loginPds_.empty()) loginPds_ = "https://bsky.social";
        } else if (row == 3) {
            InputManager::promptText("2FA Email Code (optional)", login2fa_, 32);
        } else if (row == 4) {
            performLogin();
        } else if (row == 5) {
            loginInsecureTls_ = !loginInsecureTls_;
            snackbar_.show(loginInsecureTls_ ? "TLS verification relaxed (dev PDS)" : "Strict mbedTLS verification enabled");
        } else {
            size_t accIdx = static_cast<size_t>(row - 6);
            if (accIdx < accounts_.size()) switchAccount(accIdx);
        }
    };

    if (in.pressedA()) activateRow(loginSelectedIdx_);
    if (in.tapped && in.tapY >= 36.0f) {
        if (in.tapY < 66.0f) activateRow(0);
        else if (in.tapY < 96.0f) activateRow(1);
        else if (in.tapY < 126.0f) {
            if (in.tapX < 210.0f) activateRow(2);
            else activateRow(3);
        } else if (in.tapY < 164.0f) {
            activateRow(4);
        } else if (in.tapY < 192.0f && !accounts_.empty()) {
            activateRow(6);
        } else if (in.tapY >= 196.0f) {
            if (accounts_.size() > 1 && in.tapX < 200.0f) activateRow(7);
            else activateRow(5);
        }
    }
}

void MoonskyApp::renderLoginTop() {
    // Expressive Material 3 Blue Gradient Hero Canvas
    renderer_.drawGradientRect(0, 0, Renderer::kTopW, Renderer::kTopH, theme_.heroGradTop, theme_.heroGradBottom);

    // Animated floating expressive tonal orbs
    for (int i = 0; i < 5; ++i) {
        float fi = static_cast<float>(i);
        float ox = 50.0f + fi * 78.0f + std::sin(elapsedSec_ * 0.7f + fi) * 14.0f;
        float oy = 48.0f + std::cos(elapsedSec_ * 0.9f + fi * 1.4f) * 26.0f + (i % 2) * 110.0f;
        renderer_.drawCircle(ox, oy, 22.0f + (i % 3) * 10.0f, rgba32(255, 255, 255, 20));
    }

    // Center animated Bluesky butterfly + crescent moon emblem
    float bobY = std::sin(elapsedSec_ * 2.2f) * 4.0f;
    renderer_.drawCircle(Renderer::kTopW * 0.5f, 82.0f + bobY, 40.0f, rgba32(255, 255, 255, 36));
    renderer_.drawButterflyLogo(Renderer::kTopW * 0.5f, 82.0f + bobY, 44.0f, elapsedSec_ * 3.4f,
                                rgbHex(0xFFFFFF), rgbHex(0xBFE6FF));

    renderer_.drawText("Moonsky3DS", Renderer::kTopW * 0.5f, 134.0f, M3ETheme::typography().display,
                       rgbHex(0xFFFFFF), true, true);
    renderer_.drawText("Bluesky for New Nintendo 3DS · Material 3 Expressive",
                       Renderer::kTopW * 0.5f, 162.0f, M3ETheme::typography().labelLarge,
                       rgbHex(0xDCEFFF), false, true);

    renderer_.drawPill(62.0f, 188.0f, 276.0f, 22.0f, rgba32(0, 22, 56, 120));
    renderer_.drawTextTruncated("PDS: " + loginPds_, 74.0f, 193.0f, 252.0f, 0.36f, rgbHex(0xFFFFFF));

    if (loading_) {
        renderer_.drawMorphingLoader(Renderer::kTopW - 26.0f, 26.0f, 10.0f, loader_, rgbHex(0xFFFFFF));
    }
}

void MoonskyApp::renderLoginBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Sign in to Bluesky", false, IconType::Globe, false, loading_, elapsedSec_);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 40.0f, Renderer::kBotW - 20.0f, 24.0f},
                              loginIdent_.empty() ? "Handle / Email (Tap to enter)" : loginIdent_,
                              ButtonStyle::Outlined, loginSelectedIdx_ == 0);
    std::string masked(loginPass_.size(), '*');
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 69.0f, Renderer::kBotW - 20.0f, 24.0f},
                              loginPass_.empty() ? "App Password (Tap to enter)" : masked,
                              ButtonStyle::Outlined, loginSelectedIdx_ == 1);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 98.0f, 196.0f, 24.0f},
                              "PDS: " + loginPds_, ButtonStyle::Tonal, loginSelectedIdx_ == 2);
    M3EComponents::drawButton(renderer_, theme_, Rect{210.0f, 98.0f, 100.0f, 24.0f},
                              login2fa_.empty() ? "2FA Code" : ("2FA:" + login2fa_),
                              ButtonStyle::Outlined, loginSelectedIdx_ == 3);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 128.0f, Renderer::kBotW - 20.0f, 32.0f},
                              loading_ ? "Signing In..." : "Sign In to Bluesky",
                              ButtonStyle::Filled, loginSelectedIdx_ == 4, true, IconType::Check);

    // Quick Saved Multi-Account switcher cards
    if (!accounts_.empty()) {
        renderer_.drawText("Saved Accounts:", 12.0f, 165.0f, 0.33f, theme_.onSurfaceVariant, true);
        float y = 179.0f;
        for (size_t i = 0; i < accounts_.size() && i < 2; ++i) {
            M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, y, 200.0f, 24.0f},
                                      "@" + accounts_[i].handle, ButtonStyle::Tonal,
                                      loginSelectedIdx_ == static_cast<int>(6 + i), true, IconType::Profile);
            y += 28.0f;
        }
    } else {
        renderer_.drawWrappedText("Tip: Generate an App Password in Bluesky Settings with Direct Messages enabled for full DM support.",
                                  12.0f, 168.0f, Renderer::kBotW - 24.0f, 0.33f, theme_.onSurfaceVariant, 3);
    }

    M3EComponents::drawButton(renderer_, theme_, Rect{218.0f, 206.0f, 94.0f, 24.0f},
                              loginInsecureTls_ ? "TLS: Off" : "TLS: Strict",
                              ButtonStyle::Outlined, loginSelectedIdx_ == 5);
}

// =========================================================================
// FULL POST & SELF-THREAD COMPOSER
// =========================================================================

void MoonskyApp::updateComposer(float dt, const InputState& in) {
    (void)dt;
    if (draft_.threadTexts.empty()) draft_.threadTexts.push_back("");
    if (composerPostIdx_ >= static_cast<int>(draft_.threadTexts.size())) composerPostIdx_ = 0;

    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }

    // Publish button in top-right or Start
    if ((in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 44.0f) || in.pressedStart()) {
        publishCurrentDraft();
        return;
    }

    // L / R switches between posts in a self-thread!
    if (in.pressedL() && composerPostIdx_ > 0) composerPostIdx_--;
    else if (in.pressedR() && composerPostIdx_ + 1 < static_cast<int>(draft_.threadTexts.size())) composerPostIdx_++;

    // Interactive composer controls grid on Bottom Screen
    if (in.tapped && in.tapY >= 38.0f) {
        if (in.tapY < 76.0f) {
            // Row 1: Edit post text via Nintendo 3DS native swkbd!
            std::string txt = draft_.threadTexts[composerPostIdx_];
            if (InputManager::promptText("What's on your mind? (300 chars)", txt, 300, true)) {
                draft_.threadTexts[composerPostIdx_] = txt;
            }
        } else if (in.tapY < 110.0f) {
            // Row 2: Attach Image from SD | Edit Image Alt | Add External Link
            if (in.tapX < 108.0f) {
                if (draft_.images.size() >= 4) snackbar_.show("Maximum 4 images per post", true);
                else openSdPicker(SdPickerTarget::PostImage);
            } else if (in.tapX < 214.0f) {
                if (draft_.images.empty()) {
                    snackbar_.show("Attach an image first");
                } else {
                    std::string alt = draft_.images.back().alt;
                    if (InputManager::promptText("Image ALT text description", alt, 500, true)) {
                        draft_.images.back().alt = alt;
                        snackbar_.show("Alt text updated");
                    }
                }
            } else {
                std::string link = draft_.externalLink;
                if (InputManager::promptText("External Link URL (https://...)", link, 256)) {
                    draft_.externalLink = link;
                }
            }
        } else if (in.tapY < 144.0f) {
            // Row 3: Threadgate | Postgate (Quotes) | Self Content Label
            if (in.tapX < 108.0f) {
                draft_.threadgate = static_cast<ThreadgateMode>((static_cast<int>(draft_.threadgate) + 1) % 5);
                snackbar_.show(std::string("Who can reply: ") + threadgateName(draft_.threadgate));
            } else if (in.tapX < 214.0f) {
                draft_.disableQuotes = !draft_.disableQuotes;
                snackbar_.show(draft_.disableQuotes ? "Quote posts disabled" : "Quote posts allowed");
            } else {
                static const char* kLabels[5] = {"", "sexual", "nudity", "porn", "graphic-media"};
                int cur = 0;
                if (!draft_.selfLabels.empty()) {
                    for (int i = 1; i < 5; ++i) {
                        if (draft_.selfLabels[0] == kLabels[i]) { cur = i; break; }
                    }
                }
                int next = (cur + 1) % 5;
                draft_.selfLabels.clear();
                if (next > 0) draft_.selfLabels.push_back(kLabels[next]);
                snackbar_.show(next == 0 ? "Content label: None" : ("Label: " + std::string(kLabels[next])));
            }
        } else if (in.tapY < 178.0f) {
            // Row 4: + Add Thread Post | Language Tag | Save / Load Draft
            if (in.tapX < 108.0f) {
                if (draft_.threadTexts.size() < 10) {
                    draft_.threadTexts.push_back("");
                    composerPostIdx_ = static_cast<int>(draft_.threadTexts.size()) - 1;
                    snackbar_.show("Added post " + std::to_string(composerPostIdx_ + 1) + " to thread");
                }
            } else if (in.tapX < 214.0f) {
                static const char* kLangs[7] = {"en", "ja", "es", "fr", "de", "pt", "ko"};
                int cur = 0;
                if (!draft_.langs.empty()) {
                    for (int i = 0; i < 7; ++i) if (draft_.langs[0] == kLangs[i]) { cur = i; break; }
                }
                draft_.langs = {kLangs[(cur + 1) % 7]};
                snackbar_.show("Post language: " + draft_.langs[0]);
            } else {
                // Save current draft to SD card (or load latest if empty)
                if (!draft_.threadTexts[0].empty()) {
                    draft_.id = std::to_string(std::time(nullptr));
                    draft_.updatedAt = nowIso8601();
                    savedDrafts_.insert(savedDrafts_.begin(), draft_);
                    if (savedDrafts_.size() > 15) savedDrafts_.resize(15);
                    saveDrafts();
                    snackbar_.show("Draft saved to SD card!");
                } else if (!savedDrafts_.empty()) {
                    draft_ = savedDrafts_.front();
                    composerPostIdx_ = 0;
                    snackbar_.show("Loaded latest draft!");
                } else {
                    snackbar_.show("No saved drafts yet");
                }
            }
        } else if (in.tapY < 224.0f) {
            // Row 5: Big Expressive Publish Button!
            publishCurrentDraft();
        }
    }

    if (in.pressedA()) {
        std::string txt = draft_.threadTexts[composerPostIdx_];
        if (InputManager::promptText("Write Bluesky post (300 chars)", txt, 300, true)) {
            draft_.threadTexts[composerPostIdx_] = txt;
        }
    }
}

void MoonskyApp::renderComposerTop() {
    std::string mode = "New Post";
    if (!draft_.replyToHandle.empty()) mode = "Reply to @" + draft_.replyToHandle;
    else if (!draft_.quoteRef.empty()) mode = "Quote Post";
    else if (draft_.threadTexts.size() > 1) {
        mode = "Thread (" + std::to_string(composerPostIdx_ + 1) + "/" +
               std::to_string(draft_.threadTexts.size()) + ")";
    }
    M3EComponents::drawStatusBar(renderer_, theme_, mode, client_.session().handle, isNew3ds_, loading_);

    const std::string& curText = draft_.threadTexts.empty() ? "" : draft_.threadTexts[composerPostIdx_];
    size_t graphemes = RichText::countGraphemes(curText);
    float ratio = std::min(1.0f, static_cast<float>(graphemes) / static_cast<float>(kMaxPostGraphemes));
    bool overLimit = graphemes > kMaxPostGraphemes;

    // Live Post Preview Card
    renderer_.drawRoundedRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 166.0f, 20.0f, theme_.surfaceContainerLow);
    renderer_.drawRoundedRectOutline(12.0f, 30.0f, Renderer::kTopW - 24.0f, 166.0f, 20.0f, 1.0f, theme_.outlineVariant);

    M3EComponents::drawAvatar(renderer_, imageCache_, theme_, client_.session().avatarUrl,
                              client_.session().handle, 24.0f, 40.0f, 30.0f, true);
    renderer_.drawTextTruncated(client_.session().displayName.empty() ? client_.session().handle : client_.session().displayName,
                                62.0f, 41.0f, 240.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
    renderer_.drawText("@" + client_.session().handle, 62.0f, 55.0f, 0.34f, theme_.onSurfaceVariant);

    // Character counter badge
    std::string cntStr = std::to_string(graphemes) + "/300";
    renderer_.drawPill(Renderer::kTopW - 76.0f, 42.0f, 54.0f, 18.0f,
                       overLimit ? theme_.errorContainer : theme_.primaryContainer);
    renderer_.drawText(cntStr, Renderer::kTopW - 49.0f, 45.0f, 0.34f,
                       overLimit ? theme_.onErrorContainer : theme_.onPrimaryContainer, true, true);

    if (curText.empty()) {
        renderer_.drawText("Tap 'Edit Text' or press A to open the 3DS keyboard...",
                           24.0f, 82.0f, M3ETheme::typography().bodyMedium, theme_.onSurfaceVariant);
    } else {
        auto facets = RichText::detectFacets(curText);
        renderer_.drawWrappedText(curText, 24.0f, 78.0f, Renderer::kTopW - 48.0f,
                                  M3ETheme::typography().bodyLarge, theme_.onSurface, 5,
                                  &facets, theme_.linkAccent);
    }

    // Attachments & Metadata Pills at bottom of preview
    float px = 22.0f;
    float py = 170.0f;
    if (!draft_.images.empty()) {
        std::string s = std::to_string(draft_.images.size()) + " IMG";
        renderer_.drawPill(px, py, 48.0f, 16.0f, theme_.primaryContainer);
        renderer_.drawText(s, px + 24.0f, py + 2.5f, 0.31f, theme_.onPrimaryContainer, true, true);
        px += 54.0f;
    }
    if (!draft_.quoteRef.empty()) {
        renderer_.drawPill(px, py, 78.0f, 16.0f, theme_.tertiaryContainer);
        renderer_.drawText("Quoting @" + draft_.quoteAuthorHandle.substr(0, 8), px + 6.0f, py + 2.5f, 0.30f, theme_.onTertiaryContainer);
        px += 84.0f;
    }
    if (!draft_.selfLabels.empty()) {
        renderer_.drawPill(px, py, 64.0f, 16.0f, theme_.errorContainer);
        renderer_.drawText(draft_.selfLabels[0], px + 32.0f, py + 2.5f, 0.30f, theme_.onErrorContainer, true, true);
        px += 70.0f;
    }
    renderer_.drawPill(px, py, 86.0f, 16.0f, theme_.surfaceContainerHigh);
    renderer_.drawText(std::string("Reply: ") + threadgateName(draft_.threadgate),
                       px + 43.0f, py + 2.5f, 0.30f, theme_.onSurfaceVariant, true, true);

    // M3E Wavy Progress bar showing 300-grapheme usage!
    renderer_.drawWavyProgress(14.0f, 212.0f, Renderer::kTopW - 28.0f, ratio, elapsedSec_ * 3.0f,
                               theme_.surfaceContainerHighest, overLimit ? theme_.error : theme_.primary);
    renderer_.drawText("L/R: Switch thread post  ·  START: Publish",
                       Renderer::kTopW * 0.5f, 222.0f, 0.32f, theme_.onSurfaceVariant, false, true);
}

void MoonskyApp::renderComposerBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Compose Post", true, IconType::Send, true, loading_, elapsedSec_);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 40.0f, Renderer::kBotW - 20.0f, 32.0f},
                              "Edit Post Text (A / Tap Keyboard)", ButtonStyle::Tonal, true, true, IconType::Compose);

    // Row 2: Media & Link
    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 78.0f, 98.0f, 28.0f},
                              "+ Photo (" + std::to_string(draft_.images.size()) + "/4)", ButtonStyle::Outlined, false, true, IconType::Image);
    M3EComponents::drawButton(renderer_, theme_, Rect{111.0f, 78.0f, 98.0f, 28.0f},
                              "Alt Text", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{214.0f, 78.0f, 98.0f, 28.0f},
                              draft_.externalLink.empty() ? "+ Link" : "Link Set", ButtonStyle::Outlined, false, true, IconType::Link);

    // Row 3: Interaction & Label Controls
    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 112.0f, 98.0f, 28.0f},
                              threadgateName(draft_.threadgate), ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{111.0f, 112.0f, 98.0f, 28.0f},
                              draft_.disableQuotes ? "No Quotes" : "Allow Quote", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{214.0f, 112.0f, 98.0f, 28.0f},
                              draft_.selfLabels.empty() ? "Label: None" : draft_.selfLabels[0], ButtonStyle::Outlined);

    // Row 4: Thread, Language, Drafts
    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 146.0f, 98.0f, 28.0f},
                              "+ Thread (" + std::to_string(draft_.threadTexts.size()) + ")", ButtonStyle::Tonal);
    M3EComponents::drawButton(renderer_, theme_, Rect{111.0f, 146.0f, 98.0f, 28.0f},
                              "Lang: " + (draft_.langs.empty() ? "en" : draft_.langs[0]), ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{214.0f, 146.0f, 98.0f, 28.0f},
                              draft_.threadTexts[0].empty() ? "Load Draft" : "Save Draft", ButtonStyle::Outlined);

    // Row 5: Expressive Primary Publish Button
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 184.0f, Renderer::kBotW - 20.0f, 38.0f},
                              loading_ ? "Publishing..." : (draft_.threadTexts.size() > 1 ? "Publish Thread" : "Publish Post"),
                              ButtonStyle::Filled, false, true, IconType::Send);
}

// =========================================================================
// SD CARD PHOTO PICKER (FOR POST IMAGES, AVATAR, BANNER)
// =========================================================================

void MoonskyApp::updateSdPicker(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    // Up directory button top-right
    if (in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 44.0f) {
        size_t sl = sdPickerDir_.rfind('/');
        if (sl != std::string::npos && sl > 5) {
            sdPickerDir_ = sdPickerDir_.substr(0, sl);
            refreshSdPicker();
        }
        return;
    }

    sdPickerScroll_.setBounds(sdEntries_.size() * 34.0f + 12.0f, Renderer::kBotH - 36.0f);
    if (in.touchDown && in.touchY >= 36.0f) sdPickerScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && sdPickerScroll_.isDragging()) sdPickerScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && sdPickerScroll_.isDragging()) sdPickerScroll_.endDrag();
    sdPickerScroll_.update(dt);

    if (!sdEntries_.empty()) {
        if (in.navDown && sdPickerSel_ + 1 < static_cast<int>(sdEntries_.size())) sdPickerSel_++;
        else if (in.navUp && sdPickerSel_ > 0) sdPickerSel_--;

        auto selectEntry = [&](int idx) {
            const auto& e = sdEntries_[idx];
            if (e.isDir) {
                sdPickerDir_ = e.fullPath;
                refreshSdPicker();
            } else {
                if (sdPickerTarget_ == SdPickerTarget::PostImage) {
                    LocalImageAttachment att;
                    att.path = e.fullPath;
                    draft_.images.push_back(std::move(att));
                    snackbar_.show("Attached " + e.name);
                } else if (sdPickerTarget_ == SdPickerTarget::ProfileAvatar) {
                    editAvatarPath_ = e.fullPath;
                    snackbar_.show("Selected avatar: " + e.name);
                } else {
                    editBannerPath_ = e.fullPath;
                    snackbar_.show("Selected banner: " + e.name);
                }
                popScreen();
            }
        };

        if (in.pressedA()) selectEntry(sdPickerSel_);
        if (in.tapped && in.tapY >= 36.0f) {
            int idx = static_cast<int>((in.tapY - 40.0f + sdPickerScroll_.offset()) / 34.0f);
            if (idx >= 0 && idx < static_cast<int>(sdEntries_.size())) selectEntry(idx);
        }
    }
}

void MoonskyApp::renderSdPickerTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "SD Card Photo Picker", sdPickerDir_, isNew3ds_, false);
    renderer_.drawRoundedRect(16.0f, 38.0f, Renderer::kTopW - 32.0f, 176.0f, 20.0f, theme_.surfaceContainerLow);
    renderer_.drawIcon(IconType::Image, Renderer::kTopW * 0.5f, 92.0f, 34.0f, theme_.primary);
    renderer_.drawText("Select JPEG or PNG from your 3DS SD Card", Renderer::kTopW * 0.5f, 126.0f,
                       M3ETheme::typography().titleLarge, theme_.onSurface, true, true);
    renderer_.drawText("3DS Camera photos live in sdmc:/DCIM/ (max 2MB per image).",
                       Renderer::kTopW * 0.5f, 150.0f, M3ETheme::typography().labelLarge,
                       theme_.onSurfaceVariant, false, true);
    renderer_.drawTextTruncated("Current folder: " + sdPickerDir_, 28.0f, 184.0f, 344.0f, 0.35f, theme_.primary, true);
}

void MoonskyApp::renderSdPickerBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "SD Photos", true, IconType::Back, true, false, elapsedSec_);
    renderer_.pushClip(0, 36.0f, Renderer::kBotW, Renderer::kBotH - 36.0f);
    float y = 40.0f - sdPickerScroll_.offset();
    for (size_t i = 0; i < sdEntries_.size(); ++i) {
        const auto& e = sdEntries_[i];
        bool sel = static_cast<int>(i) == sdPickerSel_;
        if (y + 30.0f >= 36.0f && y <= Renderer::kBotH) {
            renderer_.drawRoundedRect(8.0f, y, Renderer::kBotW - 16.0f, 30.0f, 10.0f,
                                      sel ? theme_.primaryContainer : theme_.surfaceContainerLow);
            renderer_.drawTextTruncated((e.isDir ? "[DIR] " : "") + e.name, 18.0f, y + 7.0f, 280.0f,
                                        M3ETheme::typography().labelLarge,
                                        sel ? theme_.onPrimaryContainer : theme_.onSurface, e.isDir);
        }
        y += 34.0f;
    }
    if (sdEntries_.empty()) {
        renderer_.drawText("No JPEG/PNG images in this folder.", Renderer::kBotW * 0.5f, 110.0f,
                           M3ETheme::typography().labelLarge, theme_.onSurfaceVariant, false, true);
    }
    renderer_.popClip();
}

// =========================================================================
// MODERATION & SAFETY CENTER
// =========================================================================

void MoonskyApp::updateModeration(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    constexpr int kRows = 6;
    if (in.navDown) modSelectedIdx_ = (modSelectedIdx_ + 1) % kRows;
    else if (in.navUp) modSelectedIdx_ = (modSelectedIdx_ + kRows - 1) % kRows;

    auto triggerRow = [&](int row) {
        if (row == 0) {
            std::string word;
            if (InputManager::promptText("Add muted word or #tag", word, 64) && !word.empty()) {
                MutedWord mw;
                mw.value = word;
                mw.targetContent = true;
                mw.targetTag = true;
                userPrefs_.mutedWords.push_back(mw);
                pushUserPreferences();
                snackbar_.show("Muted word added: " + word);
            }
        } else if (row == 1) {
            if (!userPrefs_.mutedWords.empty()) {
                std::string removed = userPrefs_.mutedWords.back().value;
                userPrefs_.mutedWords.pop_back();
                pushUserPreferences();
                snackbar_.show("Removed muted word: " + removed);
            } else {
                snackbar_.show("No muted words to remove");
            }
        } else if (row == 2) {
            userPrefs_.adultContentEnabled = !userPrefs_.adultContentEnabled;
            pushUserPreferences();
            snackbar_.show(userPrefs_.adultContentEnabled ? "Adult content enabled" : "Adult content hidden");
        } else if (row == 3) {
            openActorList("Muted Accounts", "mutes", "");
        } else if (row == 4) {
            openActorList("Blocked Accounts", "blocks", "");
        } else if (row == 5) {
            // Cycle Chat Allow Incoming Privacy
            static const char* kPols[3] = {"following", "all", "none"};
            static int pIdx = 0;
            pIdx = (pIdx + 1) % 3;
            std::string pol = kPols[pIdx];
            worker_.enqueue([this, pol]() {
                std::string err;
                bool ok = client_.setChatAllowIncoming(pol, err);
                worker_.postToMain([this, ok, pol, err]() {
                    snackbar_.show(ok ? ("DMs allowed from: " + pol) : ("Error: " + err), !ok);
                });
            });
        }
    };

    if (in.pressedA()) triggerRow(modSelectedIdx_);
    if (in.tapped && in.tapY >= 40.0f) {
        int idx = static_cast<int>((in.tapY - 40.0f) / 32.0f);
        if (idx >= 0 && idx < kRows) {
            modSelectedIdx_ = idx;
            triggerRow(idx);
        }
    }
}

void MoonskyApp::renderModerationTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Moderation & Safety", client_.session().handle, isNew3ds_, loading_);
    renderer_.drawRoundedRect(14.0f, 32.0f, Renderer::kTopW - 28.0f, 186.0f, 20.0f, theme_.surfaceContainerLow);
    renderer_.drawIcon(IconType::Shield, 36.0f, 56.0f, 20.0f, theme_.primary);
    renderer_.drawText("Safety & Content Filters", 54.0f, 46.0f, M3ETheme::typography().headline, theme_.onSurface, true);

    std::string mwList = "Muted Words (" + std::to_string(userPrefs_.mutedWords.size()) + "): ";
    for (size_t i = 0; i < userPrefs_.mutedWords.size() && i < 6; ++i) {
        if (i > 0) mwList += ", ";
        mwList += userPrefs_.mutedWords[i].value;
    }
    if (userPrefs_.mutedWords.empty()) mwList += "None";
    renderer_.drawWrappedText(mwList, 24.0f, 82.0f, 352.0f, M3ETheme::typography().bodyMedium, theme_.onSurface, 3);
    renderer_.drawText(std::string("Adult Content: ") + (userPrefs_.adultContentEnabled ? "Allowed (Warn/Show)" : "Hidden"),
                       24.0f, 134.0f, M3ETheme::typography().labelLarge, theme_.primary, true);
    renderer_.drawText("Hidden Posts: " + std::to_string(userPrefs_.hiddenPosts.size()) +
                       "  ·  Subscribed Labelers: " + std::to_string(userPrefs_.subscribedLabelers.size()),
                       24.0f, 156.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
    renderer_.drawText("All changes sync directly with your Bluesky account preferences.",
                       24.0f, 188.0f, 0.33f, theme_.onSurfaceVariant);
}

void MoonskyApp::renderModerationBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Moderation", true, IconType::Shield, false, loading_, elapsedSec_);
    static const char* kRows[6] = {
        "+ Add Muted Word / #Tag",
        "Remove Last Muted Word",
        "Toggle Adult Content",
        "Manage Muted Accounts",
        "Manage Blocked Accounts",
        "Cycle DM Privacy (Following/All/None)"
    };
    for (int i = 0; i < 6; ++i) {
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 40.0f + i * 32.0f, Renderer::kBotW - 20.0f, 27.0f},
                                  kRows[i], i == 0 ? ButtonStyle::Filled : ButtonStyle::Tonal,
                                  i == modSelectedIdx_);
    }
}

// =========================================================================
// SETTINGS & MATERIAL 3 EXPRESSIVE BLUE THEME CUSTOMIZER
// =========================================================================

void MoonskyApp::updateSettings(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    constexpr int kRows = 7;
    if (in.navDown) settingsSelectedIdx_ = (settingsSelectedIdx_ + 1) % kRows;
    else if (in.navUp) settingsSelectedIdx_ = (settingsSelectedIdx_ + kRows - 1) % kRows;

    auto activate = [&](int row) {
        switch (row) {
            case 0:
                settings_.themeMode = static_cast<ThemeMode>((static_cast<int>(settings_.themeMode) + 1) % 3);
                applyTheme();
                saveSettings();
                snackbar_.show("Theme: " + M3ETheme::themeModeName(settings_.themeMode));
                break;
            case 1:
                settings_.accent = static_cast<BlueAccent>((static_cast<int>(settings_.accent) + 1) % 4);
                applyTheme();
                saveSettings();
                snackbar_.show("Blue Palette: " + M3ETheme::accentName(settings_.accent));
                break;
            case 2:
                settings_.motionScheme = static_cast<MotionScheme>((static_cast<int>(settings_.motionScheme) + 1) % 3);
                applyTheme();
                saveSettings();
                snackbar_.show("Motion: " + M3EMotion::schemeName(settings_.motionScheme));
                break;
            case 3:
                userPrefs_.hideReposts = !userPrefs_.hideReposts;
                pushUserPreferences();
                snackbar_.show(userPrefs_.hideReposts ? "Hiding reposts in Following" : "Showing reposts in Following");
                break;
            case 4:
                imageCache_.clearGpuCache();
                Storage::clearDiskCache();
                snackbar_.show("Image & GPU cache cleared!");
                break;
            case 5:
                resetToScreen(AppScreen::Login);
                break;
            case 6:
                signOutCurrent();
                break;
        }
    };

    if (in.pressedA()) activate(settingsSelectedIdx_);
    if (in.tapped && in.tapY >= 38.0f) {
        int idx = static_cast<int>((in.tapY - 38.0f) / 28.0f);
        if (idx >= 0 && idx < kRows) {
            settingsSelectedIdx_ = idx;
            activate(idx);
        }
    }
}

void MoonskyApp::renderSettingsTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Settings & Theme", client_.session().handle, isNew3ds_, false);

    // Live Material 3 Expressive Blue Palette Swatches Preview!
    renderer_.drawGradientRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 70.0f, theme_.heroGradTop, theme_.heroGradBottom);
    renderer_.drawButterflyLogo(44.0f, 65.0f, 26.0f, elapsedSec_ * 2.5f, rgbHex(0xFFFFFF), rgbHex(0xC2E8FF));
    renderer_.drawText("Material 3 Expressive", 76.0f, 44.0f, M3ETheme::typography().headline, rgbHex(0xFFFFFF), true);
    renderer_.drawText(M3ETheme::themeModeName(settings_.themeMode) + " · " + M3ETheme::accentName(settings_.accent),
                       76.0f, 68.0f, M3ETheme::typography().labelLarge, rgbHex(0xDCEFFF));

    // Tonal swatch pills
    uint32_t swatches[5] = {theme_.primary, theme_.primaryContainer, theme_.secondaryContainer,
                            theme_.tertiaryContainer, theme_.surfaceContainerHighest};
    for (int i = 0; i < 5; ++i) {
        renderer_.drawRoundedRect(14.0f + i * 76.0f, 110.0f, 68.0f, 26.0f, 13.0f, swatches[i]);
    }

    uint64_t cacheKb = Storage::getDiskCacheSize() / 1024;
    renderer_.drawRoundedRect(12.0f, 146.0f, Renderer::kTopW - 24.0f, 76.0f, 16.0f, theme_.surfaceContainerLow);
    renderer_.drawText("Motion Physics: " + M3EMotion::schemeName(settings_.motionScheme),
                       24.0f, 156.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
    renderer_.drawText("Hardware: " + std::string(isNew3ds_ ? "New 3DS (804MHz + Core 2 + C-Stick)" : "Nintendo 3DS"),
                       24.0f, 174.0f, M3ETheme::typography().labelLarge, theme_.primary);
    renderer_.drawText("PDS: " + client_.session().pdsUrl + "  ·  Cache: " + std::to_string(cacheKb) + " KB",
                       24.0f, 192.0f, 0.34f, theme_.onSurfaceVariant);
}

void MoonskyApp::renderSettingsBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Settings", true, IconType::Settings, false, false, elapsedSec_);
    std::string rows[7] = {
        "Theme Mode: " + M3ETheme::themeModeName(settings_.themeMode),
        "Blue Accent: " + M3ETheme::accentName(settings_.accent),
        "Animation: " + M3EMotion::schemeName(settings_.motionScheme),
        std::string("Following Reposts: ") + (userPrefs_.hideReposts ? "Hidden" : "Shown"),
        "Clear Image Disk & GPU Cache",
        "Switch / Add Account",
        "Sign Out @" + client_.session().handle
    };
    for (int i = 0; i < 7; ++i) {
        ButtonStyle st = (i == 6) ? ButtonStyle::Danger : (i < 3 ? ButtonStyle::Tonal : ButtonStyle::Outlined);
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 38.0f + i * 28.0f, Renderer::kBotW - 20.0f, 24.0f},
                                  rows[i], st, i == settingsSelectedIdx_);
    }
}

// =========================================================================
// REPORT SHEET (com.atproto.moderation.createReport)
// =========================================================================

void MoonskyApp::updateReportSheet(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    static const char* kReasonTypes[5] = {
        "com.atproto.moderation.defs#reasonSpam",
        "com.atproto.moderation.defs#reasonViolation",
        "com.atproto.moderation.defs#reasonMisleading",
        "com.atproto.moderation.defs#reasonSexual",
        "com.atproto.moderation.defs#reasonRude"
    };

    if (in.navDown) reportReasonIdx_ = (reportReasonIdx_ + 1) % 5;
    else if (in.navUp) reportReasonIdx_ = (reportReasonIdx_ + 4) % 5;

    auto submitReport = [&]() {
        std::string rtype = kReasonTypes[reportReasonIdx_];
        std::string note = reportNote_;
        std::string did = reportSubjectDid_;
        StrongRef post = reportSubjectPost_;
        loading_ = true;
        worker_.enqueue([this, rtype, note, did, post]() {
            std::string err;
            bool ok = client_.createReport(rtype, note, did, post, err);
            worker_.postToMain([this, ok, err]() {
                loading_ = false;
                snackbar_.show(ok ? "Report submitted to moderation" : ("Report failed: " + err), !ok);
                if (ok) popScreen();
            });
        });
    };

    if (in.pressedA()) submitReport();
    if (in.tapped && in.tapY >= 40.0f) {
        if (in.tapY < 180.0f) {
            int idx = static_cast<int>((in.tapY - 40.0f) / 28.0f);
            if (idx >= 0 && idx < 5) reportReasonIdx_ = idx;
        } else if (in.tapY < 230.0f) {
            if (in.tapX < 140.0f) InputManager::promptText("Additional report details", reportNote_, 200);
            else submitReport();
        }
    }
}

void MoonskyApp::renderReportSheetBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Submit Report", true, IconType::Shield, false, loading_, elapsedSec_);
    static const char* kNames[5] = {
        "Spam / Unwanted Promotion",
        "Community Guidelines Violation",
        "Misleading / Impersonation",
        "Unwanted Sexual Content",
        "Anti-Social / Harassment"
    };
    for (int i = 0; i < 5; ++i) {
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 40.0f + i * 28.0f, Renderer::kBotW - 20.0f, 24.0f},
                                  kNames[i], i == reportReasonIdx_ ? ButtonStyle::Tonal : ButtonStyle::Outlined,
                                  i == reportReasonIdx_);
    }
    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 188.0f, 126.0f, 32.0f}, "Add Note", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{144.0f, 188.0f, 166.0f, 32.0f}, "Submit Report",
                              ButtonStyle::Danger, true, true, IconType::Shield);
}

} // namespace moonsky
