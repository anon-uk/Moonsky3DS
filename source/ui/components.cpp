#include "ui/components.hpp"
#include "core/time_util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef __3DS__
#include <3ds.h>
#endif

namespace moonsky {

namespace {

uint32_t avatarColorForName(const std::string& name) {
    static const uint32_t kPalette[6] = {
        rgbHex(0x0066CC), rgbHex(0x1D4ED8), rgbHex(0x0284C7),
        rgbHex(0x2563EB), rgbHex(0x0E7490), rgbHex(0x3B5CCC)
    };
    uint32_t h = 2166136261u;
    for (unsigned char c : name) {
        h ^= c;
        h *= 16777619u;
    }
    return kPalette[h % 6];
}

std::string initialsFor(const std::string& name) {
    if (name.empty()) return "?";
    char c = name[0];
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return std::string(1, c);
}

} // namespace

void SnackbarState::show(const std::string& msg, bool err, float duration) {
    message = msg;
    isError = err;
    timer = duration;
    slideY.setTarget(0.0f);
}

void SnackbarState::update(float dt) {
    if (timer > 0.0f) {
        timer -= dt;
        if (timer <= 0.0f) {
            timer = 0.0f;
            slideY.setTarget(42.0f);
        }
    }
    slideY.update(dt);
}

void M3EComponents::drawStatusBar(Renderer& r, const M3EColorScheme& theme,
                                  const std::string& leftTitle,
                                  const std::string& rightHandle,
                                  bool isNew3ds, bool busy) {
    r.drawRect(0, 0, Renderer::kTopW, 22.0f, theme.surfaceContainerLow);
    r.drawRect(0, 21.0f, Renderer::kTopW, 1.0f, theme.outlineVariant);

    // Left: Expressive minimalist Crescent Moon + context title
    r.drawMoonLogo(13.0f, 11.0f, 6.2f, 0.0f, theme.primary, theme.surfaceContainerLow);
    r.drawTextTruncated(leftTitle, 25.0f, 4.0f, 155.0f, M3ETheme::typography().labelLarge,
                        theme.onSurface, true);

    // Right: Handle + N3DS pill + clock + Wi-Fi + exact % battery (throttled IPC every 2s!)
    static int sBattPct = 100;
    static bool sCharging = false;
    static int sWifiBars = 3;
    static uint64_t sLastHwPollMs = 0;

    uint64_t nowMs = monotonicMs();
    if (sLastHwPollMs == 0 || nowMs - sLastHwPollMs >= 2000) {
        sLastHwPollMs = nowMs;
#ifdef __3DS__
        u8 mcuPct = 0;
        if (R_SUCCEEDED(MCUHWC_GetBatteryLevel(&mcuPct)) && mcuPct <= 100) {
            sBattPct = static_cast<int>(mcuPct);
        } else {
            u8 ptmuLvl = 5;
            if (R_SUCCEEDED(PTMU_GetBatteryLevel(&ptmuLvl))) {
                static const int kLvlToPct[6] = {5, 15, 35, 60, 85, 100};
                sBattPct = kLvlToPct[std::min<int>(5, ptmuLvl)];
            }
        }
        u8 chg = 0;
        if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&chg))) {
            sCharging = (chg != 0);
        }
        u32 wifiStatus = 0;
        if (R_SUCCEEDED(ACU_GetWifiStatus(&wifiStatus))) {
            sWifiBars = wifiStatus ? 3 : 0;
        }
#endif
    }

    float rx = Renderer::kTopW - 6.0f;

    // Exact battery percentage + crisp battery icon
    char pctBuf[12];
    std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", sBattPct);
    std::string pctStr(pctBuf);
    float pctW = r.measureText(pctStr, 0.32f);
    rx -= pctW;
    uint32_t battTxtCol = sCharging ? rgbHex(0x4ADE80)
                          : (sBattPct <= 15 ? theme.error : theme.onSurfaceVariant);
    r.drawText(pctStr, rx, 5.5f, 0.32f, battTxtCol, true);

    rx -= 21.0f;
    r.drawBatteryIcon(rx, 6.5f, sBattPct, sCharging, theme.onSurfaceVariant, theme.error);
    rx -= 16.0f;
    r.drawWifiIcon(rx, 6.5f, sWifiBars, theme.primary, theme.outlineVariant);

    std::string clk = formatClockTime();
    float clkW = r.measureText(clk, M3ETheme::typography().labelSmall);
    rx -= (clkW + 6.0f);
    r.drawText(clk, rx, 5.0f, M3ETheme::typography().labelSmall, theme.onSurfaceVariant, true);

    if (isNew3ds) {
        rx -= 30.0f;
        r.drawPill(rx, 4.0f, 26.0f, 13.0f, theme.primaryContainer);
        r.drawText("N3DS", rx + 13.0f, 5.0f, 0.30f, theme.onPrimaryContainer, true, true);
    }

    if (!rightHandle.empty()) {
        std::string hStr = "@" + rightHandle;
        float maxW = std::max(36.0f, rx - 188.0f);
        r.drawTextTruncated(hStr, 184.0f, 5.0f, maxW, M3ETheme::typography().labelSmall,
                            busy ? theme.primary : theme.onSurfaceVariant);
    }
}

void M3EComponents::drawTopAppBar(Renderer& r, const M3EColorScheme& theme,
                                  const std::string& title,
                                  bool showBack,
                                  IconType rightIcon,
                                  bool hasRightIcon,
                                  bool loading,
                                  float wavyPhase) {
    r.drawRect(0, 0, Renderer::kBotW, 34.0f, theme.surfaceContainerLow);

    float tx = 12.0f;
    if (showBack) {
        r.drawCircle(18.0f, 17.0f, 12.0f, theme.surfaceContainerHigh);
        r.drawIcon(IconType::Back, 18.0f, 17.0f, 11.0f, theme.onSurface);
        tx = 36.0f;
    }

    float maxTitleW = Renderer::kBotW - tx - (hasRightIcon ? 40.0f : 12.0f);
    r.drawTextTruncated(title, tx, 9.0f, maxTitleW, M3ETheme::typography().titleLarge,
                        theme.onSurface, true);

    if (hasRightIcon) {
        r.drawCircle(Renderer::kBotW - 18.0f, 17.0f, 12.0f, theme.primaryContainer);
        r.drawIcon(rightIcon, Renderer::kBotW - 18.0f, 17.0f, 11.0f, theme.onPrimaryContainer);
    }

    if (loading) {
        float prog = 0.35f + 0.35f * (0.5f + 0.5f * std::sin(wavyPhase * 0.7f));
        r.drawWavyProgress(0.0f, 33.0f, Renderer::kBotW, prog, wavyPhase * 2.2f,
                           theme.surfaceContainerHighest, theme.primary);
    } else {
        r.drawRect(0, 33.0f, Renderer::kBotW, 1.0f, theme.outlineVariant);
    }
}

void M3EComponents::drawNavBar(Renderer& r, const M3EColorScheme& theme,
                               MainTab activeTab,
                               float indicatorTabPos,
                               int unreadNotifs,
                               int unreadChats) {
    constexpr float barY = Renderer::kBotH - 40.0f;
    constexpr float barH = 40.0f;
    constexpr float tabW = Renderer::kBotW / 5.0f; // 64px each

    // Expressive tonal elevated container bar
    r.drawRect(0, barY, Renderer::kBotW, barH, theme.surfaceContainer);
    r.drawRect(0, barY, Renderer::kBotW, 1.0f, theme.outlineVariant);

    // Spring-animated M3E pill active indicator!
    float pillW = 46.0f;
    float pillH = 22.0f;
    float pillCenterX = (indicatorTabPos + 0.5f) * tabW;
    r.drawPill(pillCenterX - pillW * 0.5f, barY + 4.0f, pillW, pillH, theme.primaryContainer);

    static const IconType kIcons[5] = {
        IconType::Home, IconType::Search, IconType::Chat, IconType::Bell, IconType::Profile
    };
    static const char* kLabels[5] = {"Home", "Search", "Chat", "Alerts", "Profile"};

    for (int i = 0; i < 5; ++i) {
        bool isAct = (static_cast<int>(activeTab) == i);
        float cx = (i + 0.5f) * tabW;
        uint32_t icoCol = isAct ? theme.onPrimaryContainer : theme.onSurfaceVariant;
        uint32_t txtCol = isAct ? theme.primary : theme.onSurfaceVariant;

        r.drawIcon(kIcons[i], cx, barY + 15.0f, isAct ? 13.0f : 12.0f, icoCol);
        r.drawText(kLabels[i], cx, barY + 26.5f, 0.33f, txtCol, isAct, true);

        // Unread M3E expressive badge
        int badge = (i == 2) ? unreadChats : ((i == 3) ? unreadNotifs : 0);
        if (badge > 0) {
            std::string bStr = badge > 99 ? "99+" : std::to_string(badge);
            float bw = std::max(13.0f, r.measureText(bStr, 0.28f) + 6.0f);
            r.drawPill(cx + 6.0f, barY + 3.0f, bw, 11.0f, theme.error);
            r.drawText(bStr, cx + 6.0f + bw * 0.5f, barY + 3.5f, 0.28f, theme.onError, true, true);
        }
    }
}

void M3EComponents::drawButton(Renderer& r, const M3EColorScheme& theme,
                               const Rect& b,
                               const std::string& label,
                               ButtonStyle style,
                               bool focused,
                               bool hasIcon,
                               IconType icon) {
    uint32_t bg = theme.primary;
    uint32_t fg = theme.onPrimary;
    bool drawOutline = false;

    switch (style) {
        case ButtonStyle::Filled:
            bg = theme.primary;
            fg = theme.onPrimary;
            break;
        case ButtonStyle::Tonal:
            bg = theme.primaryContainer;
            fg = theme.onPrimaryContainer;
            break;
        case ButtonStyle::Outlined:
            bg = focused ? theme.surfaceContainerHigh : theme.surfaceContainerLow;
            fg = theme.primary;
            drawOutline = true;
            break;
        case ButtonStyle::Text:
            bg = focused ? colorScaleAlpha(theme.primary, 0.16f) : rgba32(0, 0, 0, 0);
            fg = theme.primary;
            break;
        case ButtonStyle::Danger:
            bg = theme.errorContainer;
            fg = theme.onErrorContainer;
            break;
    }

    // M3E shape morph: focused button slightly tightens corner radius for tactile emphasis
    float rad = focused ? std::min(b.h * 0.35f, 8.0f) : b.h * 0.5f;
    if (((bg >> 24) & 0xFF) > 0) {
        if (style == ButtonStyle::Filled) {
            r.drawShadow(b.x, b.y, b.w, b.h, rad, 1.5f);
        }
        r.drawRoundedRect(b.x, b.y, b.w, b.h, rad, bg);
    }
    if (drawOutline || focused) {
        r.drawRoundedRectOutline(b.x, b.y, b.w, b.h, rad, focused ? 1.8f : 1.0f,
                                 focused ? theme.primary : theme.outline);
    }

    float scale = M3ETheme::typography().labelLarge;
    float textW = r.measureText(label, scale);
    float totalW = textW + (hasIcon ? 14.0f : 0.0f);
    float startX = b.x + (b.w - totalW) * 0.5f;
    float textY = b.y + (b.h - 13.0f) * 0.5f;

    if (hasIcon) {
        r.drawIcon(icon, startX + 5.0f, b.y + b.h * 0.5f, 10.0f, fg);
        startX += 14.0f;
    }
    r.drawText(label, startX, textY, scale, fg, true);
}

void M3EComponents::drawTextField(Renderer& r, const M3EColorScheme& theme,
                                  const Rect& b,
                                  const std::string& value,
                                  const std::string& placeholder,
                                  IconType leadingIcon,
                                  bool focused) {
    float rad = M3ETheme::shapes().medium;
    uint32_t bg = focused ? theme.surfaceContainerHigh : theme.surfaceContainerLow;
    r.drawRoundedRect(b.x, b.y, b.w, b.h, rad, bg);
    r.drawRoundedRectOutline(b.x, b.y, b.w, b.h, rad, focused ? 2.0f : 1.1f,
                             focused ? theme.primary : theme.outlineVariant);

    uint32_t icoCol = focused ? theme.primary : theme.onSurfaceVariant;
    r.drawIcon(leadingIcon, b.x + 16.0f, b.y + b.h * 0.5f, 12.0f, icoCol);

    bool empty = value.empty();
    const std::string& txt = empty ? placeholder : value;
    uint32_t txtCol = empty ? theme.onSurfaceVariant : theme.onSurface;
    r.drawTextTruncated(txt, b.x + 30.0f, b.y + (b.h - 13.0f) * 0.5f, b.w - 40.0f,
                        M3ETheme::typography().bodyLarge, txtCol, !empty);
}

void M3EComponents::drawFAB(Renderer& r, const M3EColorScheme& theme,
                            float cx, float cy, float size,
                            float scaleMul, IconType icon) {
    float s = size * scaleMul;
    float x = cx - s * 0.5f;
    float y = cy - s * 0.5f;
    // Expressive M3E squircle FAB (large radius = 14px)
    float rad = s * 0.36f;
    r.drawShadow(x, y, s, s, rad, 3.0f);
    r.drawRoundedRect(x, y, s, s, rad, theme.primary);
    r.drawIcon(icon, cx, cy, s * 0.44f, theme.onPrimary);
}

void M3EComponents::drawChip(Renderer& r, const M3EColorScheme& theme,
                             const Rect& b,
                             const std::string& label,
                             bool selected,
                             bool focused) {
    float rad = selected ? b.h * 0.5f : 7.0f;
    uint32_t bg = selected ? theme.primaryContainer : theme.surfaceContainerHigh;
    uint32_t fg = selected ? theme.onPrimaryContainer : theme.onSurfaceVariant;
    r.drawRoundedRect(b.x, b.y, b.w, b.h, rad, bg);
    if (focused || !selected) {
        r.drawRoundedRectOutline(b.x, b.y, b.w, b.h, rad, focused ? 1.6f : 1.0f,
                                 focused ? theme.primary : theme.outlineVariant);
    }
    r.drawTextTruncated(label, b.x + 8.0f, b.y + (b.h - 12.0f) * 0.5f, b.w - 16.0f,
                        M3ETheme::typography().labelSmall, fg, selected);
}

void M3EComponents::drawSwitch(Renderer& r, const M3EColorScheme& theme,
                               float x, float y, bool on, float animT) {
    float t = std::max(0.0f, std::min(1.0f, animT));
    uint32_t trackCol = lerpColor(theme.surfaceContainerHighest, theme.primary, t);
    r.drawPill(x, y, 32.0f, 18.0f, trackCol);
    if (!on) {
        r.drawRoundedRectOutline(x, y, 32.0f, 18.0f, 9.0f, 1.2f, theme.outline);
    }
    float thumbX = x + 9.0f + t * 14.0f;
    float thumbR = 5.0f + t * 2.0f; // M3E switch thumb grows when active!
    uint32_t thumbCol = lerpColor(theme.outline, theme.onPrimary, t);
    r.drawCircle(thumbX, y + 9.0f, thumbR, thumbCol);
}

void M3EComponents::drawAvatar(Renderer& r, ImageCache& cache, const M3EColorScheme& theme,
                               const std::string& avatarUrl, const std::string& fallbackName,
                               float x, float y, float size, bool ring) {
    float cx = x + size * 0.5f;
    float cy = y + size * 0.5f;
    if (ring) {
        r.drawCircle(cx, cy, size * 0.5f + 1.8f, theme.primary);
    }
    CachedImage* img = cache.getOrRequest(avatarUrl, 64, true);
#ifdef __3DS__
    if (img && img->ready && !img->frames.empty()) {
        r.drawCircle(cx, cy, size * 0.5f, theme.surfaceContainerHigh);
        r.drawTexture(img->currentImage(), x, y, size, size, img->fadeAlpha);
        return;
    }
#else
    (void)img;
#endif
    r.drawCircle(cx, cy, size * 0.5f, avatarColorForName(fallbackName));
    r.drawText(initialsFor(fallbackName), cx, cy - size * 0.30f, size / 44.0f,
               rgbHex(0xFFFFFF), true, true);
}

float M3EComponents::measurePostCardHeight(Renderer& r, const PostView& post, float cardW, bool compact) {
    float h = 10.0f; // top+bottom padding
    if (!post.repostedByName.empty() || post.isPinnedReason || post.isReply()) h += 13.0f;
    h += 24.0f; // author header row

    float textW = cardW - 46.0f;
    if (!post.text.empty()) {
        h += r.measureWrappedHeight(post.text, textW, r.postTextScale(M3ETheme::typography().bodyMedium),
                                    compact ? 4 : 10) + 4.0f;
    }
    if (!post.images.empty() || post.video.present || post.external.present || post.quote.present) {
        h += 20.0f; // expressive media/quote chip preview bar on bottom list
    }
    h += 18.0f; // engagement counter row
    return std::max(64.0f, h);
}

float M3EComponents::drawPostCard(Renderer& r, ImageCache& cache, const M3EColorScheme& theme,
                                  const PostView& post, float x, float y, float w,
                                  bool selected, int indentLevel,
                                  const std::string& modWarning) {
    float indent = std::min(indentLevel, 3) * 10.0f;
    float cx = x + indent;
    float cw = w - indent;
    float cardH = measurePostCardHeight(r, post, cw, true);

    // Expressive tonal container elevation
    uint32_t bg = selected ? theme.surfaceContainerHighest : theme.surfaceContainerLow;
    float rad = M3ETheme::shapes().large;
    r.drawRoundedRect(cx, y, cw, cardH, rad, bg);
    if (selected) {
        r.drawRoundedRectOutline(cx, y, cw, cardH, rad, 1.8f, theme.primary);
    } else {
        r.drawRoundedRectOutline(cx, y, cw, cardH, rad, 1.0f, theme.outlineVariant);
    }

    // Thread reply connector line
    if (indentLevel > 0) {
        r.drawRect(x + indent - 5.0f, y + 4.0f, 2.0f, cardH - 8.0f, theme.primaryContainer);
    }

    float curY = y + 6.0f;

    // Reason line (Reposted by / Pinned / Replying to)
    if (post.isPinnedReason) {
        r.drawIcon(IconType::Pin, cx + 16.0f, curY + 5.0f, 8.0f, theme.primary);
        r.drawText("Pinned post", cx + 25.0f, curY, 0.32f, theme.primary, true);
        curY += 13.0f;
    } else if (!post.repostedByName.empty()) {
        r.drawIcon(IconType::Repost, cx + 16.0f, curY + 5.0f, 8.0f, theme.repostAccent);
        r.drawTextTruncated("Reposted by " + post.repostedByName, cx + 25.0f, curY, cw - 34.0f,
                            0.32f, theme.onSurfaceVariant);
        curY += 13.0f;
    } else if (post.isReply() && !post.replyParentAuthorHandle.empty()) {
        r.drawIcon(IconType::Reply, cx + 16.0f, curY + 5.0f, 8.0f, theme.onSurfaceVariant);
        r.drawTextTruncated("Replying to @" + post.replyParentAuthorHandle, cx + 25.0f, curY,
                            cw - 34.0f, 0.32f, theme.onSurfaceVariant);
        curY += 13.0f;
    }

    // Avatar + Author + Timestamp
    drawAvatar(r, cache, theme, post.author.avatar, post.author.bestName(),
               cx + 8.0f, curY, 24.0f, selected);

    float tx = cx + 38.0f;
    float textW = cw - 46.0f;
    std::string relTime = formatRelativeTime(post.createdAt.empty() ? post.indexedAt : post.createdAt);
    float timeW = r.measureText(relTime, 0.33f);
    r.drawText(relTime, cx + cw - 8.0f, curY + 1.0f, 0.33f, theme.onSurfaceVariant, false, false, true);

    float nameMaxW = std::max(40.0f, textW - timeW - (post.author.isVerified ? 16.0f : 6.0f));
    r.drawTextTruncated(post.author.bestName(), tx, curY, nameMaxW,
                        M3ETheme::typography().titleMedium, theme.onSurface, true);
    if (post.author.isVerified) {
        float nw = std::min(nameMaxW, r.measureText(post.author.bestName(), M3ETheme::typography().titleMedium));
        r.drawIcon(IconType::Verified, tx + nw + 7.0f, curY + 6.5f, 9.0f, theme.verifiedAccent);
    }
    r.drawTextTruncated("@" + post.author.handle, tx, curY + 12.0f, textW,
                        0.33f, theme.onSurfaceVariant);
    curY += 24.0f;

    // Post body or moderation warning pill
    if (!modWarning.empty() && !post.moderationRevealed) {
        r.drawRoundedRect(tx, curY, textW, 20.0f, 6.0f, theme.errorContainer);
        r.drawTextTruncated("Warning: " + modWarning + " (Tap to reveal)", tx + 6.0f, curY + 4.0f,
                            textW - 12.0f, 0.33f, theme.onErrorContainer, true);
        curY += 24.0f;
    } else {
        if (!post.text.empty()) {
            curY += r.drawWrappedText(post.text, tx, curY, textW, r.postTextScale(M3ETheme::typography().bodyMedium),
                                      theme.onSurface, 4, &post.facets, theme.linkAccent) + 4.0f;
        }

        // Expressive inline attachment summary pills
        float px = tx;
        if (!post.images.empty()) {
            std::string lbl = std::to_string(post.images.size()) + (post.images.size() == 1 ? " Photo" : " Photos");
            float pw = r.measureText(lbl, 0.31f) + 20.0f;
            r.drawPill(px, curY, pw, 15.0f, theme.primaryContainer);
            r.drawIcon(IconType::Image, px + 8.0f, curY + 7.5f, 8.0f, theme.onPrimaryContainer);
            r.drawText(lbl, px + 15.0f, curY + 2.5f, 0.31f, theme.onPrimaryContainer, true);
            px += pw + 4.0f;
        }
        if (post.video.present) {
            std::string vLbl = post.video.isGif ? "GIF" : "Video";
            float pw = post.video.isGif ? 42.0f : 52.0f;
            r.drawPill(px, curY, pw, 15.0f, theme.tertiaryContainer);
            r.drawIcon(IconType::Video, px + 8.0f, curY + 7.5f, 8.0f, theme.onTertiaryContainer);
            r.drawText(vLbl, px + 15.0f, curY + 2.5f, 0.31f, theme.onTertiaryContainer, true);
            px += pw + 4.0f;
        }
        if (post.external.present) {
            if (post.external.isGif) {
                float pw = 42.0f;
                r.drawPill(px, curY, pw, 15.0f, theme.tertiaryContainer);
                r.drawIcon(IconType::Image, px + 8.0f, curY + 7.5f, 8.0f, theme.onTertiaryContainer);
                r.drawText("GIF", px + 15.0f, curY + 2.5f, 0.31f, theme.onTertiaryContainer, true);
                px += pw + 4.0f;
            } else {
                float pw = std::min(textW - (px - tx), 105.0f);
                if (pw > 36.0f) {
                    r.drawPill(px, curY, pw, 15.0f, theme.secondaryContainer);
                    r.drawIcon(IconType::Link, px + 8.0f, curY + 7.5f, 8.0f, theme.onSecondaryContainer);
                    r.drawTextTruncated(post.external.title.empty() ? post.external.uri : post.external.title,
                                        px + 15.0f, curY + 2.5f, pw - 20.0f, 0.31f, theme.onSecondaryContainer);
                    px += pw + 4.0f;
                }
            }
        }
        if (post.quote.present) {
            float pw = std::min(textW - (px - tx), 96.0f);
            if (pw > 36.0f) {
                r.drawPill(px, curY, pw, 15.0f, theme.surfaceContainerHigh);
                r.drawIcon(IconType::Quote, px + 8.0f, curY + 7.5f, 8.0f, theme.primary);
                std::string qLbl = post.quote.author.handle.empty() ? "Quoted" : ("@" + post.quote.author.handle);
                r.drawTextTruncated(qLbl, px + 15.0f, curY + 2.5f, pw - 20.0f, 0.31f, theme.onSurfaceVariant);
            }
        }
        if (!post.images.empty() || post.video.present || post.external.present || post.quote.present) {
            curY += 19.0f;
        }
    }

    // Engagement metrics bar (Reply, Repost, Like, Bookmark)
    float actionY = y + cardH - 16.0f;
    float colStep = textW / 4.0f;

    auto drawStat = [&](int idx, IconType ico, int64_t cnt, uint32_t col, bool active) {
        float ax = tx + idx * colStep;
        r.drawIcon(ico, ax + 5.0f, actionY + 5.0f, 9.5f, col);
        if (cnt > 0) {
            r.drawText(formatCompactCount(cnt), ax + 13.0f, actionY + 0.5f, 0.32f, col, active);
        }
    };
    drawStat(0, IconType::Reply, post.replyCount, theme.onSurfaceVariant, false);
    drawStat(1, IconType::Repost, post.repostCount + post.quoteCount,
             post.isReposted() ? theme.repostAccent : theme.onSurfaceVariant, post.isReposted());
    drawStat(2, post.isLiked() ? IconType::HeartFilled : IconType::Heart, post.likeCount,
             post.isLiked() ? theme.likeAccent : theme.onSurfaceVariant, post.isLiked());
    drawStat(3, post.viewerBookmarked ? IconType::BookmarkFilled : IconType::Bookmark,
             post.bookmarkCount,
             post.viewerBookmarked ? theme.bookmarkAccent : theme.onSurfaceVariant,
             post.viewerBookmarked);

    return cardH;
}

float M3EComponents::drawTopPostShowcase(Renderer& r, ImageCache& cache, const M3EColorScheme& theme,
                                         const PostView& post, float scrollY,
                                         float likePopScale, float repostPopScale,
                                         const std::string& modWarning, bool showExternalPreviews) {
    float x = 10.0f;
    float y = 28.0f - scrollY;
    float w = Renderer::kTopW - 20.0f;

    r.pushClip(0, 22.0f, Renderer::kTopW, Renderer::kTopH - 22.0f);

    // Expressive hero card container (tall enough to encompass scrolled content cleanly)
    float cardTop = y;
    float bgH = std::max(204.0f, 204.0f + scrollY + 440.0f);
    r.drawRoundedRect(x, cardTop, w, bgH, M3ETheme::shapes().extraLarge, theme.surfaceContainerLow);
    r.drawRoundedRectOutline(x, cardTop, w, bgH, M3ETheme::shapes().extraLarge, 1.0f, theme.outlineVariant);

    float curY = y + 10.0f;

    // Author row
    drawAvatar(r, cache, theme, post.author.avatar, post.author.bestName(), x + 12.0f, curY, 34.0f, true);
    float ax = x + 54.0f;
    r.drawTextTruncated(post.author.bestName(), ax, curY + 1.0f, w - 125.0f,
                        M3ETheme::typography().titleLarge, theme.onSurface, true);
    if (post.author.isVerified) {
        float nw = std::min(w - 125.0f, r.measureText(post.author.bestName(), M3ETheme::typography().titleLarge));
        r.drawIcon(IconType::Verified, ax + nw + 8.0f, curY + 8.0f, 11.0f, theme.verifiedAccent);
    }
    r.drawTextTruncated("@" + post.author.handle, ax, curY + 16.0f, w - 120.0f,
                        M3ETheme::typography().labelLarge, theme.onSurfaceVariant);

    std::string rel = formatRelativeTime(post.createdAt.empty() ? post.indexedAt : post.createdAt);
    r.drawPill(x + w - 58.0f, curY + 4.0f, 46.0f, 18.0f, theme.surfaceContainerHigh);
    r.drawText(rel, x + w - 35.0f, curY + 7.0f, 0.34f, theme.onSurfaceVariant, true, true);
    curY += 42.0f;

    // Moderation warning gate
    if (!modWarning.empty() && !post.moderationRevealed) {
        r.drawRoundedRect(x + 12.0f, curY, w - 24.0f, 54.0f, M3ETheme::shapes().large, theme.errorContainer);
        r.drawIcon(IconType::Shield, x + 28.0f, curY + 27.0f, 18.0f, theme.onErrorContainer);
        r.drawText("Content Warning: " + modWarning, x + 46.0f, curY + 12.0f,
                   M3ETheme::typography().titleMedium, theme.onErrorContainer, true);
        r.drawText("Press X or tap Reveal on bottom screen to view.", x + 46.0f, curY + 28.0f,
                   M3ETheme::typography().labelSmall, theme.onErrorContainer);
        curY += 64.0f;
    } else {
        // Full Rich Text post body
        if (!post.text.empty()) {
            curY += r.drawWrappedText(post.text, x + 12.0f, curY, w - 24.0f,
                                      r.postTextScale(M3ETheme::typography().bodyLarge), theme.onSurface, 12,
                                      &post.facets, theme.linkAccent) + 8.0f;
        }

        // Real GPU-decoded images & animated GIFs preview grid (full uncrushed aspect ratio, C-Stick scrollable!)
        if (!post.images.empty()) {
            size_t cnt = std::min<size_t>(post.images.size(), 4);
            float availW = w - 24.0f;
            float gap = 6.0f;

            if (cnt == 1) {
                const auto& image = post.images[0];
                CachedImage* ci = cache.getOrRequest(image.thumbUrl, 384, false, image.fullsizeUrl);
                float srcAspect = 16.0f / 9.0f;
                if (ci && ci->ready && ci->origW > 0 && ci->origH > 0) {
                    srcAspect = static_cast<float>(ci->origW) / static_cast<float>(ci->origH);
                } else if (image.width > 0 && image.height > 0) {
                    srcAspect = static_cast<float>(image.width) / static_cast<float>(image.height);
                }
                srcAspect = std::max(0.55f, std::min(2.6f, srcAspect));
                float imgH = std::max(120.0f, std::min(300.0f, availW / srcAspect));
                float ix = x + 12.0f;
                float iy = curY;

                r.drawRoundedRect(ix, iy, availW, imgH, M3ETheme::shapes().medium, theme.surfaceContainerHigh);
#ifdef __3DS__
                if (ci && ci->ready && !ci->frames.empty()) {
                    float realAspect = static_cast<float>(ci->origW) / std::max(1, ci->origH);
                    float dstAspect = availW / imgH;
                    float dw = availW, dh = imgH;
                    if (realAspect > dstAspect) dh = availW / realAspect;
                    else dw = imgH * realAspect;
                    r.drawTexture(ci->currentImage(), ix + (availW - dw) * 0.5f, iy + (imgH - dh) * 0.5f,
                                  dw, dh, ci->fadeAlpha);
                } else {
                    r.drawIcon(IconType::Image, ix + availW * 0.5f, iy + imgH * 0.5f, 20.0f, theme.primary);
                }
#else
                (void)ci;
#endif
                if (!image.alt.empty()) {
                    float s = r.altBadgeScale();
                    float badgeY = iy + imgH - 16.0f * s;
                    r.drawPill(ix + 6.0f, badgeY, 28.0f * s, 13.0f * s, rgba32(0, 12, 28, 195));
                    r.drawText("ALT", ix + 6.0f + 14.0f * s, badgeY + s, 0.28f * s, rgbHex(0xFFFFFF), true, true);
                }
                curY += imgH + 8.0f;
            } else {
                float cellW = (availW - gap) * 0.5f;
                float imgH = (cnt == 2) ? 136.0f : 114.0f;
                for (size_t i = 0; i < cnt; ++i) {
                    float ix = x + 12.0f + (i % 2) * (cellW + gap);
                    float iy = curY + (i / 2) * (imgH + gap);
                    r.drawRoundedRect(ix, iy, cellW, imgH, M3ETheme::shapes().medium, theme.surfaceContainerHigh);

                    const auto& image = post.images[i];
                    CachedImage* ci = cache.getOrRequest(image.thumbUrl, 256, false, image.fullsizeUrl);
#ifdef __3DS__
                    if (ci && ci->ready && !ci->frames.empty()) {
                        float srcAspect = static_cast<float>(ci->origW) / std::max(1, ci->origH);
                        float dstAspect = cellW / imgH;
                        float dw = cellW, dh = imgH;
                        if (srcAspect > dstAspect) dh = cellW / srcAspect;
                        else dw = imgH * srcAspect;
                        r.drawTexture(ci->currentImage(), ix + (cellW - dw) * 0.5f, iy + (imgH - dh) * 0.5f,
                                      dw, dh, ci->fadeAlpha);
                    } else {
                        r.drawIcon(IconType::Image, ix + cellW * 0.5f, iy + imgH * 0.5f, 18.0f, theme.primary);
                    }
#else
                    (void)ci;
#endif
                    if (!image.alt.empty()) {
                        float s = r.altBadgeScale();
                        float badgeY = iy + imgH - 15.0f * s;
                        r.drawPill(ix + 4.0f, badgeY, 26.0f * s, 12.0f * s, rgba32(0, 12, 28, 190));
                        r.drawText("ALT", ix + 4.0f + 13.0f * s, badgeY + s, 0.28f * s, rgbHex(0xFFFFFF), true, true);
                    }
                }
                curY += ((cnt > 2) ? (imgH * 2.0f + gap) : imgH) + 8.0f;
            }
        }

        // Video / Bluesky GIF-Video thumbnail card (full aspect ratio, playable via New 3DS hardware H.264 MVD!)
        if (post.video.present) {
            float vw = w - 24.0f;
            CachedImage* vi = cache.getOrRequest(post.video.thumbnailUrl, 384, false);
            float vAspect = 16.0f / 9.0f;
            if (vi && vi->ready && vi->origW > 0 && vi->origH > 0) {
                vAspect = static_cast<float>(vi->origW) / static_cast<float>(vi->origH);
            } else if (post.video.width > 0 && post.video.height > 0) {
                vAspect = static_cast<float>(post.video.width) / static_cast<float>(post.video.height);
            }
            vAspect = std::max(0.65f, std::min(2.4f, vAspect));
            float vh = std::max(130.0f, std::min(220.0f, vw / vAspect));
            r.drawRoundedRect(x + 12.0f, curY, vw, vh, M3ETheme::shapes().medium, theme.surfaceContainerHighest);
#ifdef __3DS__
            if (vi && vi->ready && !vi->frames.empty()) {
                float srcAspect = static_cast<float>(vi->origW) / std::max(1, vi->origH);
                float dstAspect = vw / vh;
                float dw = vw, dh = vh;
                if (srcAspect > dstAspect) dh = vw / srcAspect;
                else dw = vh * srcAspect;
                r.drawTexture(vi->currentImage(), x + 12.0f + (vw - dw) * 0.5f, curY + (vh - dh) * 0.5f,
                              dw, dh, vi->fadeAlpha);
            }
#else
            (void)vi;
#endif
            r.drawCircle(x + 12.0f + vw * 0.5f, curY + vh * 0.5f, 18.0f, rgba32(0, 24, 60, 210));
            r.drawIcon(IconType::Play, x + 13.0f + vw * 0.5f, curY + vh * 0.5f, 14.0f, rgbHex(0xFFFFFF));
            std::string badge = post.video.isGif ? "GIF Video · X to Play" : "HLS Video · X to Play";
            float bw = r.measureText(badge, 0.30f) + 14.0f;
            r.drawPill(x + 18.0f, curY + vh - 17.0f, bw, 13.0f, rgba32(0, 14, 34, 215));
            r.drawText(badge, x + 18.0f + bw * 0.5f, curY + vh - 16.0f, 0.30f, rgbHex(0xFFFFFF), true, true);
            curY += vh + 8.0f;
        }

        // External link card OR live animated Tenor/Giphy GIF embed!
        if (post.external.present) {
            float ew = w - 24.0f;
            if (post.external.isGif && showExternalPreviews) {
                CachedImage* gi = cache.getOrRequest(post.external.uri, 192, false);
                if (!gi && !post.external.thumbUrl.empty()) {
                    gi = cache.getOrRequest(post.external.thumbUrl, 256, false);
                }
                float gAspect = 4.0f / 3.0f;
                if (gi && gi->ready && gi->origW > 0 && gi->origH > 0) {
                    gAspect = static_cast<float>(gi->origW) / static_cast<float>(gi->origH);
                }
                gAspect = std::max(0.65f, std::min(2.4f, gAspect));
                float gh = std::max(125.0f, std::min(210.0f, ew / gAspect));
                r.drawRoundedRect(x + 12.0f, curY, ew, gh, M3ETheme::shapes().medium, theme.surfaceContainerHighest);
#ifdef __3DS__
                if (gi && gi->ready && !gi->frames.empty()) {
                    float srcAspect = static_cast<float>(gi->origW) / std::max(1, gi->origH);
                    float dstAspect = ew / gh;
                    float dw = ew, dh = gh;
                    if (srcAspect > dstAspect) dh = ew / srcAspect;
                    else dw = gh * srcAspect;
                    r.drawTexture(gi->currentImage(), x + 12.0f + (ew - dw) * 0.5f, curY + (gh - dh) * 0.5f,
                                  dw, dh, gi->fadeAlpha);
                } else {
                    r.drawIcon(IconType::Image, x + 12.0f + ew * 0.5f, curY + gh * 0.5f, 18.0f, theme.primary);
                }
#else
                (void)gi;
#endif
                r.drawPill(x + 18.0f, curY + gh - 16.0f, 34.0f, 13.0f, rgba32(0, 14, 34, 215));
                r.drawText("GIF", x + 35.0f, curY + gh - 15.0f, 0.30f, rgbHex(0xFFFFFF), true, true);
                curY += gh + 8.0f;
            } else {
                r.drawRoundedRect(x + 12.0f, curY, ew, 44.0f, M3ETheme::shapes().medium, theme.surfaceContainerHigh);
                r.drawRoundedRectOutline(x + 12.0f, curY, ew, 44.0f, M3ETheme::shapes().medium, 1.0f, theme.outlineVariant);
                float textOffset = 40.0f;
                bool drewThumbnail = false;
#ifdef __3DS__
                if (showExternalPreviews && !post.external.thumbUrl.empty()) {
                    textOffset = 56.0f;
                    CachedImage* thumbnail = cache.getOrRequest(post.external.thumbUrl, 64);
                    if (thumbnail) {
                        const float scale = 32.0f / std::max(thumbnail->origW, thumbnail->origH);
                        const float dw = thumbnail->origW * scale;
                        const float dh = thumbnail->origH * scale;
                        r.drawTexture(thumbnail->currentImage(), x + 34.0f - dw * 0.5f,
                                      curY + 22.0f - dh * 0.5f, dw, dh, thumbnail->fadeAlpha);
                        drewThumbnail = true;
                    }
                }
#endif
                if (!drewThumbnail) {
                    r.drawIcon(IconType::Link, x + (textOffset + 12.0f) * 0.5f, curY + 22.0f, 14.0f, theme.primary);
                }
                r.drawTextTruncated(post.external.title.empty() ? post.external.uri : post.external.title,
                                    x + textOffset, curY + 6.0f, ew - textOffset - 8.0f, M3ETheme::typography().titleMedium,
                                    theme.onSurface, true);
                r.drawTextTruncated(post.external.description.empty() ? post.external.uri : post.external.description,
                                    x + textOffset, curY + 21.0f, ew - textOffset - 8.0f, M3ETheme::typography().labelSmall,
                                    theme.onSurfaceVariant);
                curY += 50.0f;
            }
        }

        // Quoted post card
        if (post.quote.present) {
            float qw = w - 24.0f;
            r.drawRoundedRect(x + 12.0f, curY, qw, 52.0f, M3ETheme::shapes().medium, theme.surfaceContainer);
            r.drawRoundedRectOutline(x + 12.0f, curY, qw, 52.0f, M3ETheme::shapes().medium, 1.0f, theme.primaryContainer);
            if (post.quote.notFound || post.quote.blocked || post.quote.detached) {
                std::string msg = post.quote.blocked ? "Quoted post blocked"
                                  : (post.quote.detached ? "Quoted post detached" : "Quoted post not found");
                r.drawText(msg, x + 22.0f, curY + 18.0f, M3ETheme::typography().labelLarge, theme.onSurfaceVariant);
            } else {
                r.drawTextTruncated(post.quote.author.bestName() + " @" + post.quote.author.handle,
                                    x + 20.0f, curY + 6.0f, qw - 28.0f, 0.36f, theme.primary, true);
                r.drawWrappedText(post.quote.text, x + 20.0f, curY + 19.0f, qw - 28.0f,
                                  0.36f, theme.onSurface, 2);
            }
            curY += 58.0f;
        }
    }

    // Expressive engagement pill bar at bottom of showcase
    r.drawRect(x + 12.0f, curY, w - 24.0f, 1.0f, theme.outlineVariant);
    curY += 6.0f;

    float pillW = (w - 36.0f) / 4.0f;
    auto drawEngagePill = [&](int idx, IconType ico, const std::string& lbl, uint32_t col,
                              bool active, float scaleAnim) {
        float px = x + 12.0f + idx * (pillW + 4.0f);
        uint32_t bg = active ? colorScaleAlpha(col, 0.22f) : theme.surfaceContainerHigh;
        r.drawPill(px, curY, pillW, 22.0f, bg);
        r.drawIcon(ico, px + 14.0f, curY + 11.0f, 11.0f * scaleAnim, col);
        r.drawText(lbl, px + 24.0f, curY + 5.0f, 0.36f, col, active);
    };
    drawEngagePill(0, IconType::Reply, formatCompactCount(post.replyCount), theme.onSurfaceVariant, false, 1.0f);
    drawEngagePill(1, IconType::Repost, formatCompactCount(post.repostCount),
                   post.isReposted() ? theme.repostAccent : theme.onSurfaceVariant,
                   post.isReposted(), repostPopScale);
    drawEngagePill(2, post.isLiked() ? IconType::HeartFilled : IconType::Heart,
                   formatCompactCount(post.likeCount),
                   post.isLiked() ? theme.likeAccent : theme.onSurfaceVariant,
                   post.isLiked(), likePopScale);
    drawEngagePill(3, post.viewerBookmarked ? IconType::BookmarkFilled : IconType::Bookmark,
                   post.viewerBookmarked ? "Saved" : "Save",
                   post.viewerBookmarked ? theme.bookmarkAccent : theme.onSurfaceVariant,
                   post.viewerBookmarked, 1.0f);

    float contentBottom = curY + 34.0f + scrollY;
    float viewH = Renderer::kTopH - 38.0f;
    float maxScroll = std::max(0.0f, contentBottom - (Renderer::kTopH - 18.0f));

    if (maxScroll > 1.0f) {
        float trackY = 26.0f;
        float trackH = viewH - 6.0f;
        float thumbH = std::max(22.0f, trackH * (viewH / std::max(viewH + 1.0f, viewH + maxScroll)));
        float frac = std::max(0.0f, std::min(1.0f, scrollY / maxScroll));
        float thumbY = trackY + frac * (trackH - thumbH);
        r.drawPill(Renderer::kTopW - 6.0f, trackY, 3.0f, trackH, colorScaleAlpha(theme.outlineVariant, 0.45f));
        r.drawPill(Renderer::kTopW - 6.0f, thumbY, 3.0f, thumbH, theme.primary);
    }

    r.popClip();
    return maxScroll;
}

void M3EComponents::drawSnackbar(Renderer& r, const M3EColorScheme& theme,
                                 const SnackbarState& sb, float screenW, float baseY) {
    if (!sb.visible() || sb.message.empty()) return;
    float w = std::min(screenW - 24.0f, 340.0f);
    float x = (screenW - w) * 0.5f;
    float y = baseY + sb.slideY.value();
    uint32_t bg = sb.isError ? theme.errorContainer : theme.inverseSurface;
    uint32_t fg = sb.isError ? theme.onErrorContainer : theme.inverseOnSurface;
    r.drawShadow(x, y, w, 24.0f, 12.0f, 2.5f);
    r.drawRoundedRect(x, y, w, 24.0f, 12.0f, bg);
    r.drawTextTruncated(sb.message, x + 12.0f, y + 6.0f, w - 24.0f,
                        M3ETheme::typography().labelLarge, fg, true);
}

} // namespace moonsky
