#include "ui/app.hpp"
#include "atproto/richtext.hpp"
#include "core/storage.hpp"
#include "core/time_util.hpp"
#include "core/version.hpp"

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
// IN-APP UPDATER (GitHub Releases -> AM CIA Self-Install / 3DSX Swap)
// =========================================================================

void MoonskyApp::checkForAppUpdate(bool silent) {
    if (updateChecking_ || updateInstalling_) return;
    updateChecking_ = true;
    updateError_.clear();

    worker_.enqueue([this, silent]() {
        UpdateInfo info;
        std::string err;
        bool ok = AppUpdater::checkForUpdate(info, err);
        worker_.postToMain([this, silent, ok, info = std::move(info), err]() mutable {
            updateChecking_ = false;
            if (!ok) {
                updateError_ = err;
                if (!silent) snackbar_.show("Update check failed: " + err, true);
                return;
            }
            updateInfo_ = std::move(info);
            if (updateInfo_.updateAvailable) {
                snackbar_.show("Moonsky " + updateInfo_.latestVersion + " available! Open Settings to update.", false, 4.5f);
            } else if (!silent) {
                snackbar_.show("Moonsky v" + std::string(kAppVersion) + " is up to date!");
            }
        });
    });
}

void MoonskyApp::startUpdateInstall() {
    if (updateInstalling_ || !updateInfo_.updateAvailable) return;
    updateInstalling_ = true;
    updateDone_ = false;
    updateError_.clear();
    updateProgress_ = UpdateProgress{0.05f, 0, 0, "Connecting to GitHub..."};

    UpdateInfo infoCopy = updateInfo_;
    worker_.enqueue([this, infoCopy]() {
        bool asCia = false;
        std::string err;
        bool ok = AppUpdater::downloadAndInstall(
            infoCopy,
            [this](const UpdateProgress& prog) {
                worker_.postToMain([this, prog]() { updateProgress_ = prog; });
            },
            asCia,
            err);

        worker_.postToMain([this, ok, asCia, err]() {
            updateInstalling_ = false;
            if (ok) {
                updateDone_ = true;
                updateDoneAsCia_ = asCia;
                updateProgress_.fraction = 1.0f;
                updateProgress_.stage = asCia ? "CIA Installed! Tap Relaunch." : "3DSX Updated! Restart app.";
                snackbar_.show("Update installed successfully!");
            } else {
                updateError_ = err;
                snackbar_.show("Update failed: " + err, true, 5.0f);
            }
        });
    });
}

void MoonskyApp::updateUpdater(float dt, const InputState& in) {
    (void)dt;
    if (updateInstalling_) return; // Block back navigation mid-CIA install for safety

    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }

    auto triggerPrimary = [&]() {
        if (updateDone_) {
            if (updateDoneAsCia_) {
                relaunchAfterExit_ = true;
                running_ = false;
            } else {
                running_ = false;
            }
        } else if (updateInfo_.updateAvailable) {
            startUpdateInstall();
        } else {
            checkForAppUpdate(false);
        }
    };

    if (in.pressedA()) triggerPrimary();
    if (in.tapped) {
        if (in.tapY >= 120.0f && in.tapY < 164.0f) {
            triggerPrimary();
        } else if (in.tapY >= 172.0f && in.tapY < 212.0f) {
            if (!updateDone_) checkForAppUpdate(false);
            else popScreen();
        }
    }
}

void MoonskyApp::renderUpdaterTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Software Update", uiSession_.handle, isNew3ds_,
                                 updateChecking_ || updateInstalling_);

    // Expressive crescent moon header
    renderer_.drawGradientRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 68.0f, theme_.heroGradTop, theme_.heroGradBottom);
    uint32_t midHero = lerpColor(theme_.heroGradTop, theme_.heroGradBottom, 0.5f);
    renderer_.drawMoonLogo(44.0f, 64.0f, 18.0f, elapsedSec_ * 2.0f, rgbHex(0xFFFFFF), midHero);
    renderer_.drawText("Moonsky Updater", 76.0f, 40.0f, M3ETheme::typography().headline, rgbHex(0xFFFFFF), true);

    std::string verLine = std::string("Installed: v") + kAppVersion;
    if (!updateInfo_.latestVersion.empty()) {
        verLine += "  ->  Latest: " + updateInfo_.latestVersion;
    }
    renderer_.drawText(verLine, 76.0f, 64.0f, M3ETheme::typography().labelLarge, rgbHex(0xDCEFFF));

    // Release notes / status card
    renderer_.drawRoundedRect(12.0f, 108.0f, Renderer::kTopW - 24.0f, 114.0f, 18.0f, theme_.surfaceContainerLow);
    if (updateInstalling_ || updateDone_) {
        renderer_.drawText(updateProgress_.stage, 24.0f, 122.0f, M3ETheme::typography().titleLarge, theme_.onSurface, true);
        renderer_.drawWavyProgress(24.0f, 156.0f, Renderer::kTopW - 48.0f, updateProgress_.fraction,
                                   elapsedSec_ * 4.0f, theme_.surfaceContainerHighest, theme_.primary);
        char bytesBuf[64];
        if (updateProgress_.totalBytes > 0) {
            std::snprintf(bytesBuf, sizeof(bytesBuf), "%.2f / %.2f MB (%d%%)",
                          static_cast<double>(updateProgress_.downloadedBytes) / (1024.0 * 1024.0),
                          static_cast<double>(updateProgress_.totalBytes) / (1024.0 * 1024.0),
                          static_cast<int>(updateProgress_.fraction * 100.0f));
        } else {
            std::snprintf(bytesBuf, sizeof(bytesBuf), "%d%%", static_cast<int>(updateProgress_.fraction * 100.0f));
        }
        renderer_.drawText(bytesBuf, 24.0f, 174.0f, M3ETheme::typography().labelLarge, theme_.primary, true);
        renderer_.drawText("Do not power off your New 3DS while installing.",
                           24.0f, 196.0f, 0.34f, theme_.onSurfaceVariant);
    } else if (!updateError_.empty()) {
        renderer_.drawText("Update Error", 24.0f, 120.0f, M3ETheme::typography().titleMedium, theme_.error, true);
        renderer_.drawWrappedText(updateError_, 24.0f, 140.0f, Renderer::kTopW - 48.0f,
                                  M3ETheme::typography().bodyMedium, theme_.onSurface, 4);
    } else if (updateInfo_.updateAvailable) {
        renderer_.drawTextTruncated(updateInfo_.releaseTitle, 24.0f, 118.0f, 350.0f,
                                    M3ETheme::typography().titleMedium, theme_.primary, true);
        renderer_.drawWrappedText(updateInfo_.releaseNotes.empty() ? "New version ready to install." : updateInfo_.releaseNotes,
                                  24.0f, 138.0f, Renderer::kTopW - 48.0f, 0.36f, theme_.onSurface, 5);
    } else {
        renderer_.drawText(updateChecking_ ? "Checking GitHub Releases..." : "You're running the latest version!",
                           24.0f, 128.0f, M3ETheme::typography().titleLarge, theme_.onSurface, true);
        renderer_.drawText("Repository: github.com/" + std::string(kGithubRepo),
                           24.0f, 156.0f, M3ETheme::typography().labelLarge, theme_.onSurfaceVariant);
    }
}

void MoonskyApp::renderUpdaterBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "App Update", !updateInstalling_,
                                 IconType::Download, false, updateChecking_ || updateInstalling_, elapsedSec_);

    renderer_.drawRoundedRect(12.0f, 46.0f, Renderer::kBotW - 24.0f, 60.0f, 16.0f, theme_.surfaceContainerLow);
    renderer_.drawText(std::string("Current version: v") + kAppVersion, 24.0f, 56.0f,
                       M3ETheme::typography().titleMedium, theme_.onSurface, true);
    std::string latest = updateInfo_.latestVersion.empty() ? "Not checked yet" : updateInfo_.latestVersion;
    renderer_.drawText("Latest release: " + latest, 24.0f, 76.0f, M3ETheme::typography().labelLarge,
                       updateInfo_.updateAvailable ? theme_.primary : theme_.onSurfaceVariant, updateInfo_.updateAvailable);

    std::string primaryLabel = "Check for Updates";
    if (updateInstalling_) primaryLabel = "Installing Update...";
    else if (updateDone_) primaryLabel = updateDoneAsCia_ ? "Relaunch Moonsky" : "Exit & Restart";
    else if (updateInfo_.updateAvailable) primaryLabel = "Download & Install " + updateInfo_.latestVersion;

    M3EComponents::drawButton(renderer_, theme_, Rect{12.0f, 122.0f, Renderer::kBotW - 24.0f, 38.0f},
                              primaryLabel, ButtonStyle::Filled, true, true,
                              updateDone_ ? IconType::Check : IconType::Download);

    if (!updateInstalling_) {
        M3EComponents::drawButton(renderer_, theme_, Rect{12.0f, 174.0f, Renderer::kBotW - 24.0f, 32.0f},
                                  updateDone_ ? "Later" : "Check Again", ButtonStyle::Outlined);
    }
}

// =========================================================================
// CLEAN MINIMAL LOGIN SCREEN (Email + Password + Sign In + Bottom-Left Gear)
// =========================================================================

void MoonskyApp::updateLogin(float dt, const InputState& in) {
    (void)dt;
    // Focusable rows: 0 = Email/Handle, 1 = Password, 2 = Sign In, 3 = Gear Options
    constexpr int kRows = 4;
    if (in.navDown) loginSelectedIdx_ = (loginSelectedIdx_ + 1) % kRows;
    else if (in.navUp) loginSelectedIdx_ = (loginSelectedIdx_ + kRows - 1) % kRows;

    auto openOptions = [&]() {
        loginOptSel_ = 0;
        pushScreen(AppScreen::LoginOptions);
    };

    auto activateRow = [&](int row) {
        if (row == 0) {
            InputManager::promptText("Email or Handle (e.g. name.bsky.social)", loginIdent_, 120);
        } else if (row == 1) {
            InputManager::promptText("Password or App Password", loginPass_, 120, false, true);
        } else if (row == 2) {
            login2fa_.clear();
            performLogin();
        } else if (row == 3) {
            openOptions();
        }
    };

    if (in.pressedA()) activateRow(loginSelectedIdx_);
    if (in.pressedY()) openOptions();

    // Bottom-left corner gear icon button (x: 8..46, y: 196..234)
    Rect gearRect{8.0f, Renderer::kBotH - 42.0f, 36.0f, 36.0f};
    if (in.tapped) {
        if (gearRect.contains(in.tapX, in.tapY)) {
            touchRipple_.trigger(in.tapX, in.tapY, 24.0f);
            openOptions();
            return;
        }
        if (in.tapY >= 54.0f && in.tapY < 94.0f) {
            loginSelectedIdx_ = 0;
            activateRow(0);
        } else if (in.tapY >= 104.0f && in.tapY < 144.0f) {
            loginSelectedIdx_ = 1;
            activateRow(1);
        } else if (in.tapY >= 150.0f && in.tapY < 192.0f) {
            loginSelectedIdx_ = 2;
            activateRow(2);
        } else if (!accounts_.empty() && in.tapY >= 198.0f && in.tapX >= 60.0f) {
            openOptions();
        }
    }
}

void MoonskyApp::renderLoginTop() {
    // Expressive Material 3 Blue Gradient Hero Canvas
    renderer_.drawGradientRect(0, 0, Renderer::kTopW, Renderer::kTopH, theme_.heroGradTop, theme_.heroGradBottom);

    // Subtle floating tonal orbs
    for (int i = 0; i < 4; ++i) {
        float fi = static_cast<float>(i);
        float ox = 56.0f + fi * 92.0f + std::sin(elapsedSec_ * 0.6f + fi) * 12.0f;
        float oy = 46.0f + std::cos(elapsedSec_ * 0.8f + fi * 1.3f) * 20.0f + (i % 2) * 116.0f;
        renderer_.drawCircle(ox, oy, 24.0f + (i % 2) * 12.0f, rgba32(255, 255, 255, 18));
    }

    // Minimalist Crescent Moon hero emblem
    float bobY = std::sin(elapsedSec_ * 1.9f) * 3.5f;
    float moonY = 88.0f + bobY;
    uint32_t cutCol = lerpColor(theme_.heroGradTop, theme_.heroGradBottom, moonY / Renderer::kTopH);
    renderer_.drawMoonLogo(Renderer::kTopW * 0.5f, moonY, 32.0f, elapsedSec_ * 2.2f, rgbHex(0xFFFFFF), cutCol);

    renderer_.drawText("Moonsky", Renderer::kTopW * 0.5f, 138.0f, M3ETheme::typography().display,
                       rgbHex(0xFFFFFF), true, true);
    renderer_.drawText("Bluesky for New 3DS", Renderer::kTopW * 0.5f, 168.0f,
                       M3ETheme::typography().titleMedium, rgbHex(0xDCEFFF), false, true);

    if (loading_) {
        renderer_.drawMorphingLoader(Renderer::kTopW - 26.0f, 26.0f, 10.0f, loader_, rgbHex(0xFFFFFF));
    }
}

void MoonskyApp::renderLoginBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Sign in", false, IconType::Settings, false, loading_, elapsedSec_);

    // Clean Material 3 Expressive Email / Handle input field
    renderer_.drawText("Email or handle", 16.0f, 44.0f, 0.34f, theme_.onSurfaceVariant, true);
    M3EComponents::drawTextField(renderer_, theme_, Rect{12.0f, 58.0f, Renderer::kBotW - 24.0f, 32.0f},
                                 loginIdent_, "alice.bsky.social", IconType::Profile, loginSelectedIdx_ == 0);

    // Clean Material 3 Expressive Password input field
    renderer_.drawText("Password", 16.0f, 96.0f, 0.34f, theme_.onSurfaceVariant, true);
    std::string masked(loginPass_.size(), '*');
    M3EComponents::drawTextField(renderer_, theme_, Rect{12.0f, 110.0f, Renderer::kBotW - 24.0f, 32.0f},
                                 masked, "Enter password", IconType::Lock, loginSelectedIdx_ == 1);

    // Primary Sign In CTA
    M3EComponents::drawButton(renderer_, theme_, Rect{12.0f, 152.0f, Renderer::kBotW - 24.0f, 36.0f},
                              loading_ ? "Signing in..." : "Sign In",
                              ButtonStyle::Filled, loginSelectedIdx_ == 2);

    // Bottom-left little Gear Icon button for Server / PDS / Accounts / Theme / Updates
    float gx = 26.0f;
    float gy = Renderer::kBotH - 22.0f;
    bool gearFocused = (loginSelectedIdx_ == 3);
    renderer_.drawCircle(gx, gy, 15.0f, gearFocused ? theme_.primaryContainer : theme_.surfaceContainerHigh);
    if (gearFocused) renderer_.drawCircleRing(gx, gy, 15.0f, 1.6f, theme_.primary);
    renderer_.drawIcon(IconType::Settings, gx, gy, 14.0f,
                       gearFocused ? theme_.onPrimaryContainer : theme_.onSurfaceVariant);
    if (updateInfo_.updateAvailable) {
        renderer_.drawCircle(gx + 10.0f, gy - 10.0f, 4.0f, theme_.primary);
    }

    // Subtle saved-accounts shortcut on bottom-right only if user has saved accounts
    if (!accounts_.empty()) {
        M3EComponents::drawButton(renderer_, theme_, Rect{152.0f, Renderer::kBotH - 34.0f, 156.0f, 24.0f},
                                  "Saved Accounts (" + std::to_string(accounts_.size()) + ")",
                                  ButtonStyle::Text);
    }
}

// =========================================================================
// LOGIN OPTIONS (Bottom-Left Gear Menu: PDS, TLS, Saved Accounts, Theme, 800px, Update)
// =========================================================================

void MoonskyApp::updateLoginOptions(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }

    int shownAccounts = std::min<int>(2, static_cast<int>(accounts_.size()));
    int totalRows = 6 + shownAccounts;
    if (in.navDown) loginOptSel_ = (loginOptSel_ + 1) % totalRows;
    else if (in.navUp) loginOptSel_ = (loginOptSel_ + totalRows - 1) % totalRows;

    auto activate = [&](int row) {
        if (row == 0) {
            InputManager::promptText("Hosting Provider / PDS URL", loginPds_, 128);
            if (loginPds_.empty()) loginPds_ = "https://bsky.social";
        } else if (row == 1) {
            loginInsecureTls_ = !loginInsecureTls_;
            snackbar_.show(loginInsecureTls_ ? "TLS verification relaxed (dev PDS)" : "Strict TLS verification enabled");
        } else if (row == 2) {
            settings_.themeMode = static_cast<ThemeMode>((static_cast<int>(settings_.themeMode) + 1) % 3);
            applyTheme();
            saveSettings();
        } else if (row == 3) {
            settings_.accent = static_cast<BlueAccent>((static_cast<int>(settings_.accent) + 1) % 4);
            applyTheme();
            saveSettings();
        } else if (row == 4) {
            settings_.wideTopScreen = !settings_.wideTopScreen;
            applyTheme();
            saveSettings();
            snackbar_.show(settings_.wideTopScreen ? "Top Screen: 800px Wide Mode ON" : "Top Screen: 400px Standard");
        } else if (row == 5) {
            pushScreen(AppScreen::Updater);
            if (updateInfo_.latestVersion.empty()) checkForAppUpdate(false);
        } else {
            size_t accIdx = static_cast<size_t>(row - 6);
            if (accIdx < accounts_.size()) switchAccount(accIdx);
        }
    };

    if (in.pressedA()) activate(loginOptSel_);
    if (in.tapped && in.tapY >= 38.0f) {
        int idx = static_cast<int>((in.tapY - 38.0f) / 25.0f);
        if (idx >= 0 && idx < totalRows) {
            loginOptSel_ = idx;
            activate(idx);
        }
    }
}

void MoonskyApp::renderLoginOptionsTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Login & Server Options", "", isNew3ds_, updateChecking_);
    renderer_.drawRoundedRect(14.0f, 34.0f, Renderer::kTopW - 28.0f, 184.0f, 20.0f, theme_.surfaceContainerLow);
    renderer_.drawMoonLogo(44.0f, 64.0f, 14.0f, 0.0f, theme_.primary, theme_.surfaceContainerLow);
    renderer_.drawText("Moonsky Options", 68.0f, 52.0f, M3ETheme::typography().headline, theme_.onSurface, true);
    renderer_.drawText("Version v" + std::string(kAppVersion), 68.0f, 74.0f, 0.36f, theme_.primary, true);

    renderer_.drawText("Hosting Server (PDS):", 26.0f, 106.0f, 0.35f, theme_.onSurfaceVariant, true);
    renderer_.drawTextTruncated(loginPds_, 26.0f, 122.0f, 344.0f, M3ETheme::typography().titleMedium, theme_.onSurface);
    renderer_.drawText("Change this only if your account is on a self-hosted PDS.",
                       26.0f, 146.0f, 0.33f, theme_.onSurfaceVariant);
    renderer_.drawText("Tip: For Direct Messages, create an App Password in Bluesky Settings.",
                       26.0f, 174.0f, 0.33f, theme_.onSurfaceVariant);
}

void MoonskyApp::renderLoginOptionsBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Options", true, IconType::Settings, false, false, elapsedSec_);
    std::string updLabel = updateInfo_.updateAvailable
                               ? ("Update Available (" + updateInfo_.latestVersion + ")!")
                               : ("App Updates (v" + std::string(kAppVersion) + ")");
    std::string rows[6] = {
        "PDS: " + loginPds_,
        std::string("TLS Verification: ") + (loginInsecureTls_ ? "Relaxed" : "Strict"),
        "Theme: " + M3ETheme::themeModeName(settings_.themeMode),
        "Blue Accent: " + M3ETheme::accentName(settings_.accent),
        std::string("Top Screen: ") + (settings_.wideTopScreen ? "800px Wide" : "400px Standard"),
        updLabel
    };
    for (int i = 0; i < 6; ++i) {
        ButtonStyle st = (i == 5 && updateInfo_.updateAvailable) ? ButtonStyle::Filled : ButtonStyle::Tonal;
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 38.0f + i * 25.0f, Renderer::kBotW - 20.0f, 22.0f},
                                  rows[i], st, i == loginOptSel_);
    }
    for (size_t i = 0; i < accounts_.size() && i < 2; ++i) {
        int row = static_cast<int>(6 + i);
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 38.0f + row * 25.0f, Renderer::kBotW - 20.0f, 22.0f},
                                  "Sign in as @" + accounts_[i].handle, ButtonStyle::Outlined,
                                  row == loginOptSel_, true, IconType::Profile);
    }
}

// =========================================================================
// 2FA VERIFICATION FOLLOW-UP PAGE (Only shown after email+password if required)
// =========================================================================

void MoonskyApp::updateLoginTwoFactor(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.pressedA()) {
        if (login2fa_.empty()) {
            InputManager::promptText("Enter 2FA code from email", login2fa_, 32);
        } else {
            performLogin();
        }
    }
    if (in.tapped) {
        if (in.tapY >= 64.0f && in.tapY < 108.0f) {
            InputManager::promptText("Enter 2FA code from email", login2fa_, 32);
        } else if (in.tapY >= 120.0f && in.tapY < 164.0f) {
            if (login2fa_.empty()) snackbar_.show("Enter the code sent to your email", true);
            else performLogin();
        }
    }
}

void MoonskyApp::renderLoginTwoFactorTop() {
    renderer_.drawGradientRect(0, 0, Renderer::kTopW, Renderer::kTopH, theme_.heroGradTop, theme_.heroGradBottom);
    uint32_t cutCol = lerpColor(theme_.heroGradTop, theme_.heroGradBottom, 0.35f);
    renderer_.drawMoonLogo(Renderer::kTopW * 0.5f, 82.0f, 26.0f, elapsedSec_ * 2.0f, rgbHex(0xFFFFFF), cutCol);
    renderer_.drawText("Two-Factor Verification", Renderer::kTopW * 0.5f, 126.0f,
                       M3ETheme::typography().headline, rgbHex(0xFFFFFF), true, true);
    renderer_.drawText("Enter the sign-in code sent to your email for " + loginIdent_,
                       Renderer::kTopW * 0.5f, 156.0f, M3ETheme::typography().labelLarge,
                       rgbHex(0xDCEFFF), false, true);
}

void MoonskyApp::renderLoginTwoFactorBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Verify Sign-In", true, IconType::Lock, false, loading_, elapsedSec_);
    renderer_.drawText("Email Confirmation Code", 16.0f, 52.0f, 0.36f, theme_.onSurfaceVariant, true);
    M3EComponents::drawTextField(renderer_, theme_, Rect{12.0f, 68.0f, Renderer::kBotW - 24.0f, 36.0f},
                                 login2fa_, "Enter 6-character code", IconType::Lock, true);
    M3EComponents::drawButton(renderer_, theme_, Rect{12.0f, 122.0f, Renderer::kBotW - 24.0f, 38.0f},
                              loading_ ? "Verifying..." : "Verify & Sign In",
                              ButtonStyle::Filled, false, true, IconType::Check);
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

    if ((in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 44.0f) || in.pressedStart()) {
        publishCurrentDraft();
        return;
    }

    if (in.pressedL() && composerPostIdx_ > 0) composerPostIdx_--;
    else if (in.pressedR() && composerPostIdx_ + 1 < static_cast<int>(draft_.threadTexts.size())) composerPostIdx_++;

    if (in.tapped && in.tapY >= 38.0f) {
        if (in.tapY < 76.0f) {
            std::string txt = draft_.threadTexts[composerPostIdx_];
            if (InputManager::promptText("What's on your mind? (300 chars)", txt, 300, true)) {
                draft_.threadTexts[composerPostIdx_] = txt;
            }
        } else if (in.tapY < 110.0f) {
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
                if (!draft_.threadTexts.empty() && !draft_.threadTexts[0].empty()) {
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
    M3EComponents::drawStatusBar(renderer_, theme_, mode, uiSession_.handle, isNew3ds_, loading_);

    const std::string& curText = draft_.threadTexts.empty() ? "" : draft_.threadTexts[composerPostIdx_];
    size_t graphemes = RichText::countGraphemes(curText);
    float ratio = std::min(1.0f, static_cast<float>(graphemes) / static_cast<float>(kMaxPostGraphemes));
    bool overLimit = graphemes > kMaxPostGraphemes;

    renderer_.drawRoundedRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 166.0f, 20.0f, theme_.surfaceContainerLow);
    renderer_.drawRoundedRectOutline(12.0f, 30.0f, Renderer::kTopW - 24.0f, 166.0f, 20.0f, 1.0f, theme_.outlineVariant);

    M3EComponents::drawAvatar(renderer_, imageCache_, theme_, uiSession_.avatarUrl,
                              uiSession_.handle, 24.0f, 40.0f, 30.0f, true);
    renderer_.drawTextTruncated(uiSession_.displayName.empty() ? uiSession_.handle : uiSession_.displayName,
                                62.0f, 41.0f, 240.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
    renderer_.drawText("@" + uiSession_.handle, 62.0f, 55.0f, 0.34f, theme_.onSurfaceVariant);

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

    renderer_.drawWavyProgress(14.0f, 212.0f, Renderer::kTopW - 28.0f, ratio, elapsedSec_ * 3.0f,
                               theme_.surfaceContainerHighest, overLimit ? theme_.error : theme_.primary);
    renderer_.drawText("L/R: Switch thread post  ·  START: Publish",
                       Renderer::kTopW * 0.5f, 222.0f, 0.32f, theme_.onSurfaceVariant, false, true);
}

void MoonskyApp::renderComposerBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Compose Post", true, IconType::Send, true, loading_, elapsedSec_);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 40.0f, Renderer::kBotW - 20.0f, 32.0f},
                              "Edit Post Text (A / Tap Keyboard)", ButtonStyle::Tonal, true, true, IconType::Compose);

    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 78.0f, 98.0f, 28.0f},
                              "+ Photo (" + std::to_string(draft_.images.size()) + "/4)", ButtonStyle::Outlined, false, true, IconType::Image);
    M3EComponents::drawButton(renderer_, theme_, Rect{111.0f, 78.0f, 98.0f, 28.0f},
                              "Alt Text", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{214.0f, 78.0f, 98.0f, 28.0f},
                              draft_.externalLink.empty() ? "+ Link" : "Link Set", ButtonStyle::Outlined, false, true, IconType::Link);

    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 112.0f, 98.0f, 28.0f},
                              threadgateName(draft_.threadgate), ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{111.0f, 112.0f, 98.0f, 28.0f},
                              draft_.disableQuotes ? "No Quotes" : "Allow Quote", ButtonStyle::Outlined);
    M3EComponents::drawButton(renderer_, theme_, Rect{214.0f, 112.0f, 98.0f, 28.0f},
                              draft_.selfLabels.empty() ? "Label: None" : draft_.selfLabels[0], ButtonStyle::Outlined);

    M3EComponents::drawButton(renderer_, theme_, Rect{8.0f, 146.0f, 98.0f, 28.0f},
                              "+ Thread (" + std::to_string(draft_.threadTexts.size()) + ")", ButtonStyle::Tonal);
    M3EComponents::drawButton(renderer_, theme_, Rect{111.0f, 146.0f, 98.0f, 28.0f},
                              "Lang: " + (draft_.langs.empty() ? "en" : draft_.langs[0]), ButtonStyle::Outlined);
    bool hasText = !draft_.threadTexts.empty() && !draft_.threadTexts[0].empty();
    M3EComponents::drawButton(renderer_, theme_, Rect{214.0f, 146.0f, 98.0f, 28.0f},
                              hasText ? "Save Draft" : "Load Draft", ButtonStyle::Outlined);

    M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 184.0f, Renderer::kBotW - 20.0f, 38.0f},
                              loading_ ? "Publishing..." : (draft_.threadTexts.size() > 1 ? "Publish Thread" : "Publish Post"),
                              ButtonStyle::Filled, false, true, IconType::Send);
}

// =========================================================================
// SD CARD PHOTO PICKER
// =========================================================================

void MoonskyApp::updateSdPicker(float dt, const InputState& in) {
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    if (in.tapped && in.tapY < 34.0f && in.tapX > Renderer::kBotW - 44.0f) {
        size_t sl = sdPickerDir_.rfind('/');
        if (sl != std::string::npos && sl > 5) {
            sdPickerDir_ = sdPickerDir_.substr(0, sl);
            refreshSdPicker();
        }
        return;
    }

    sdPickerScroll_.setBounds(sdEntries_.size() * 34.0f + 12.0f, Renderer::kBotH - 36.0f);
    if (std::fabs(in.cpadY) > 0.01f) {
        sdPickerScroll_.scrollBy(-in.cpadY * 260.0f * dt);
        if (!sdEntries_.empty()) {
            int idx = static_cast<int>((sdPickerScroll_.offset() + 14.0f) / 34.0f);
            sdPickerSel_ = std::max(0, std::min(idx, static_cast<int>(sdEntries_.size()) - 1));
        }
    }
    if (in.touchDown && in.touchY >= 36.0f) sdPickerScroll_.beginDrag(in.touchY);
    else if (in.touchHeld && sdPickerScroll_.isDragging()) sdPickerScroll_.updateDrag(in.touchY, dt);
    else if (in.touchUp && sdPickerScroll_.isDragging()) sdPickerScroll_.endDrag();
    sdPickerScroll_.update(dt);

    if (!sdEntries_.empty()) {
        sdPickerSel_ = std::max(0, std::min(sdPickerSel_, static_cast<int>(sdEntries_.size()) - 1));
        if (in.navDown && sdPickerSel_ + 1 < static_cast<int>(sdEntries_.size())) {
            sdPickerSel_++;
            sdPickerScroll_.ensureVisible(sdPickerSel_ * 34.0f, (sdPickerSel_ + 1) * 34.0f);
        } else if (in.navUp && sdPickerSel_ > 0) {
            sdPickerSel_--;
            sdPickerScroll_.ensureVisible(sdPickerSel_ * 34.0f, (sdPickerSel_ + 1) * 34.0f);
        }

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
    M3EComponents::drawStatusBar(renderer_, theme_, "Moderation & Safety", uiSession_.handle, isNew3ds_, loading_);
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
// SETTINGS & MATERIAL 3 EXPRESSIVE BLUE THEME CUSTOMIZER + IN-APP UPDATES
// =========================================================================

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

void MoonskyApp::updateSettings(float dt, const InputState& in) {
    (void)dt;
    if (in.pressedB() || (in.tapped && in.tapY < 34.0f && in.tapX < 38.0f)) {
        popScreen();
        return;
    }
    constexpr int kRows = 8;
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
                settings_.wideTopScreen = !settings_.wideTopScreen;
                applyTheme();
                saveSettings();
                snackbar_.show(settings_.wideTopScreen ? "Top Screen: 800px Wide Mode ON" : "Top Screen: 400px Standard");
                break;
            case 4:
                pushScreen(AppScreen::Updater);
                if (updateInfo_.latestVersion.empty()) checkForAppUpdate(false);
                break;
            case 5:
                clearSettingsImageCache();
                break;
            case 6:
                resetToScreen(AppScreen::Login);
                break;
            case 7:
                signOutCurrent();
                break;
        }
    };

    if (in.pressedA()) activate(settingsSelectedIdx_);
    if (in.tapped && in.tapY >= 38.0f) {
        int idx = static_cast<int>((in.tapY - 38.0f) / 25.0f);
        if (idx >= 0 && idx < kRows) {
            settingsSelectedIdx_ = idx;
            activate(idx);
        }
    }
}

void MoonskyApp::renderSettingsTop() {
    M3EComponents::drawStatusBar(renderer_, theme_, "Settings & Theme", uiSession_.handle, isNew3ds_, updateChecking_);

    renderer_.drawGradientRect(12.0f, 30.0f, Renderer::kTopW - 24.0f, 70.0f, theme_.heroGradTop, theme_.heroGradBottom);
    uint32_t midHero = lerpColor(theme_.heroGradTop, theme_.heroGradBottom, 0.5f);
    renderer_.drawMoonLogo(44.0f, 65.0f, 17.0f, elapsedSec_ * 2.0f, rgbHex(0xFFFFFF), midHero);
    renderer_.drawText("Moonsky v" + std::string(kAppVersion), 76.0f, 44.0f, M3ETheme::typography().headline, rgbHex(0xFFFFFF), true);
    renderer_.drawText(M3ETheme::themeModeName(settings_.themeMode) + " · " + M3ETheme::accentName(settings_.accent),
                       76.0f, 68.0f, M3ETheme::typography().labelLarge, rgbHex(0xDCEFFF));

    uint32_t swatches[5] = {theme_.primary, theme_.primaryContainer, theme_.secondaryContainer,
                            theme_.tertiaryContainer, theme_.surfaceContainerHighest};
    for (int i = 0; i < 5; ++i) {
        renderer_.drawRoundedRect(14.0f + i * 76.0f, 110.0f, 68.0f, 26.0f, 13.0f, swatches[i]);
    }

    renderer_.drawRoundedRect(12.0f, 146.0f, Renderer::kTopW - 24.0f, 76.0f, 16.0f, theme_.surfaceContainerLow);
    renderer_.drawText("Display: " + std::string(settings_.wideTopScreen ? "800px Wide Mode" : "400px Standard") +
                       "  ·  Motion: " + M3EMotion::schemeName(settings_.motionScheme),
                       24.0f, 156.0f, M3ETheme::typography().titleMedium, theme_.onSurface, true);
    renderer_.drawText("Hardware: " + std::string(isNew3ds_ ? "New 3DS (804MHz · L2 · Core 2 · H.264)" : "Nintendo 3DS"),
                       24.0f, 174.0f, M3ETheme::typography().labelLarge, theme_.primary);
    renderer_.drawText("PDS: " + uiSession_.pdsUrl + "  ·  Cache: " +
                       (settingsCacheClearing_ ? "Clearing..." : settingsCacheSize_),
                       24.0f, 192.0f, 0.34f, theme_.onSurfaceVariant);
}

void MoonskyApp::renderSettingsBottom() {
    M3EComponents::drawTopAppBar(renderer_, theme_, "Settings", true, IconType::Settings, false, updateChecking_, elapsedSec_);
    std::string updRow = updateInfo_.updateAvailable
                             ? ("Update Available (" + updateInfo_.latestVersion + ")!")
                             : ("Check for Updates (v" + std::string(kAppVersion) + ")");
    std::string rows[8] = {
        "Theme Mode: " + M3ETheme::themeModeName(settings_.themeMode),
        "Blue Accent: " + M3ETheme::accentName(settings_.accent),
        "Animation: " + M3EMotion::schemeName(settings_.motionScheme),
        std::string("Top Screen: ") + (settings_.wideTopScreen ? "800px Wide" : "400px Standard"),
        updRow,
        settingsCacheClearing_ ? "Clearing Image Cache..." : "Clear Image Disk & GPU Cache",
        "Switch / Add Account",
        "Sign Out @" + uiSession_.handle
    };
    for (int i = 0; i < 8; ++i) {
        ButtonStyle st = (i == 7) ? ButtonStyle::Danger
                         : ((i == 4 && updateInfo_.updateAvailable) ? ButtonStyle::Filled
                            : (i < 5 ? ButtonStyle::Tonal : ButtonStyle::Outlined));
        M3EComponents::drawButton(renderer_, theme_, Rect{10.0f, 38.0f + i * 25.0f, Renderer::kBotW - 20.0f, 22.0f},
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
