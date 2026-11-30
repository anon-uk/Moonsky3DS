# Moonsky3DS

A full-featured, native **Bluesky** client built for **New Nintendo 3DS / New 3DS XL / New 2DS XL** systems, crafted in C++17 with a **Material 3 Expressive (M3E) Blue UI** and physics-driven spring animations running at 60 FPS via `libctru`, `citro2d`, `citro3d`, `libcurl`, and `mbedTLS`.

---

## Highlights

- **Built for New Nintendo 3DS Hardware**
  - Unlocks full **804 MHz CPU + L2 Cache** (`osSetSpeedupEnable(true)`).
  - Pins all HTTPS networking, JSON parsing, and JPEG/PNG decoding to **dedicated Core 2**, keeping UI & spring animations locked at **60 FPS**.
  - Uses New 3DS **256 MB FCRAM** for a **128-texture LRU PICA200 GPU image cache** and 512 px zoomable media lightbox.
  - Native **C-Stick** analog scrolling & image panning, plus **ZL / ZR** instant main-tab switching and **L / R** sub-tab switching.
- **In-App Updating**
  - Automatically checks GitHub Releases on startup (or manually in Settings / Login gear menu) and downloads & installs new `.cia` updates directly via the 3DS AM service (or atomically replaces `.3dsx` in Homebrew Launcher) with a live M3E wavy progress bar and one-tap relaunch.
- **Material 3 Expressive Blue Design System**
  - Full M3E tonal surface hierarchy (`surfaceContainerLowest` → `surfaceContainerHighest`), emphasized typography, pill & squircle morphing shapes.
  - **3 Blue Theme Modes**: `Blue Dark`, `Blue Light`, and `Midnight OLED`.
  - **4 Blue Expressive Accents**: `Bluesky Azure`, `Cobalt Expressive`, `Sky Mist`, and `Deep Ocean`.
  - **Real Damped Harmonic Spring Physics** separating **Spatial Springs** (playful overshoot/bounce on tabs, FAB, like heart pop, sheets, rubber-band overscroll) from **Effects Springs** (critically damped color & opacity transitions with zero flicker), plus an animated M3E **morphing polygon loading indicator** and **wavy progress bar**.
  - Configurable motion schemes: `Expressive Spring`, `Standard`, and `Reduced Motion`.

---

## Complete Official Bluesky Feature Set

- **Authentication & Multi-Account**
  - App Password login, optional 2FA email token, custom/self-hosted **PDS** URL support with automatic `didDoc` PDS resolution, automatic JWT refresh on `ExpiredToken`, and persistent multi-account switcher (`sdmc:/3ds/Moonsky3DS/accounts.json`).
  - Bundled Mozilla root CA certificate store (`romfs:/cacert.pem`) for modern TLS 1.2/1.3 HTTPS.
- **Feeds & Timelines**
  - Following timeline + pinned Custom Feeds & Lists switcher (`savedFeedsPrefV2`), pull-to-refresh, cursor pagination, and optimistic Like / Repost / Bookmark actions.
  - Rich Top-Screen post showcase with GPU-decoded multi-photo grids, ALT badges, video thumbnail cards, external link cards, quoted post previews, and color-highlighted `@mentions`, `#hashtags`, and URLs.
- **Post Composer & Self-Threads**
  - Native 3DS Software Keyboard (`swkbd`) with live 300-grapheme counter & M3E wavy progress bar.
  - Automatic rich-text facet generation with `@mention` DID resolution, `#hashtag`, and URL detection.
  - Multi-post **Self-Thread** authoring, Quote Posts, Replies, External Link embeds.
  - Built-in **SD Card Photo Picker** (`sdmc:/DCIM/`) to upload up to 4 JPEG/PNG photos with per-image **Alt Text**.
  - **Threadgate** (Who can reply: Everyone / Mentioned / Following / Followers / Nobody), **Postgate** (Allow / Disable quotes), Self Content Labels, Language tags, and SD Card Drafts.
- **Threads, Engagement & Media Viewer**
  - Full ancestor chain + focal post + nested replies.
  - Liked By, Reposted By, Pin/Delete own posts, Hide Post, Mute Thread.
  - Fullscreen 400×240 **Media Lightbox** with zoom (`1×–3×`), C-Stick/Circle Pad pan, Alt-Text reader, and **Save to SD Card** (`sdmc:/3ds/Moonsky3DS/downloads/`).
- **Explore & Search**
  - Live Trending Topics (`app.bsky.unspecced.getTrends`), Search Posts (`Top` / `Latest`), Search People, Custom Feeds Directory (pin/unpin directly to Home), and Suggested Accounts.
- **Direct Messages (Bluesky Chat)**
  - Full `chat.bsky.convo.*` integration via `Atproto-Proxy: did:web:api.bsky.chat#bsky_chat`.
  - Inbox & Message Requests tabs, start new DMs by `@handle`, send messages, quick Emoji Reactions, Accept Requests, Mute/Unmute, Delete Message, Leave Chat, and DM Privacy settings (`Everyone` / `Following` / `No one`).
- **Notifications**
  - Filterable by `All`, `Mentions/Replies`, `Follows`, and `Likes/Reposts`, unread badge polling, and `Mark All Read`.
- **Profiles, Bookmarks, Lists & Starter Packs**
  - Own & any user profile with banner, avatar, verified badge, Follows You badge, Followers/Following lists, and all 8 tabs (`Posts`, `Replies`, `Media`, `Videos`, `Likes`, `Feeds`, `Lists`, `Starter Packs`).
  - Edit Profile (display name, bio, avatar & banner upload from SD card).
  - Private **Bookmarks** (`app.bsky.bookmark.*`), **Lists** (create/browse/mute user & mod lists), and **Starter Packs** (with one-tap Follow All).
- **Moderation & Safety**
  - Synced Muted Words & Tags, Adult Content toggle, Content Warning banners with tap-to-reveal, Muted & Blocked Accounts management, and native moderation reporting (`com.atproto.moderation.createReport`).

---

## Controls (New Nintendo 3DS)

| Input | Action |
|---|---|
| **Touchscreen** | Tap cards/buttons, drag to scroll with kinetic fling, pull down to refresh |
| **D-Pad / Circle Pad** | Navigate posts, lists, menus, and pan zoomed photos |
| **C-Stick (N3DS)** | Smoothly scroll Top-Screen post preview or pan Media Lightbox |
| **ZL / ZR (N3DS)** | Switch between main tabs (Home, Search, Chat, Alerts, Profile) |
| **L / R** | Switch sub-tabs (Pinned Feeds, Explore tabs, Profile tabs) / Zoom Media |
| **A** | Open Thread / Confirm / Edit text |
| **B** | Go Back / Close modal |
| **Y** | Quick Like (posts) / Quick Follow (people) / Mark Read (notifications) |
| **X** | Open Post Actions sheet / Quick Search (Explore) / New Chat (Chat) |
| **SELECT** | Open Post Composer from any main tab |
| **START + L + R** | Exit cleanly to Homebrew Launcher |

---

## Installing on Your New 3DS

### Option 1: Install CIA via FBI QR Code (Recommended)
1. Open **FBI** on your New Nintendo 3DS.
2. Select **Remote Install** → **Scan QR Code**.
3. Scan the QR code on the [GitHub Releases](https://github.com/anon-uk/Moonsky3DS/releases/latest) page (or `Moonsky3DS_FBI_QR.png` attached to the release) to download and install `Moonsky3DS.cia` straight onto your HOME Menu!

### Option 2: Homebrew Launcher (`.3dsx`)
1. Copy `Moonsky3DS.3dsx` to your SD card at:
   ```
   sdmc:/3ds/Moonsky3DS/Moonsky3DS.3dsx
   ```
2. Launch **Homebrew Launcher** on your New 3DS and open **Moonsky3DS**.

### Signing In
Sign in using your Bluesky handle/email and an **App Password** (create one at `bsky.app` → *Settings* → *Privacy and Security* → *App Passwords*, checking **Allow access to your direct messages** for DM support).

---

## Building from Source

### Using Docker (Recommended)
```bash
./scripts/build_3ds.sh -j4
```
Produces `Moonsky3DS.3dsx` and `Moonsky3DS.smdh`.

### With Local devkitPro / devkitARM
Requires `devkitARM`, `libctru`, `citro2d`, `citro3d`, `3ds-curl`, `3ds-mbedtls`, `3ds-libjpeg-turbo`, `3ds-libpng`, and `3ds-zlib`:
```bash
make -j$(nproc)
```

### Running Host Unit Tests
```bash
make -f Makefile.tests test
```
