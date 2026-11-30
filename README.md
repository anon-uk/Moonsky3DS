# Moonsky3DS

A full-featured, native **Bluesky** client built for **New Nintendo 3DS / New 3DS XL / New 2DS XL** systems, crafted in C++17 with a **Material 3 Expressive (M3E) Blue UI** and physics-driven spring animations running at 60 FPS via `libctru`, `citro2d`, `citro3d`, `libcurl`, and `mbedTLS`.

---

## Highlights

- **Built for New Nintendo 3DS Hardware**
  - Unlocks full **804 MHz CPU + L2 Cache** (`osSetSpeedupEnable(true)`).
  - **800px Wide Mode** toggle on the Top Screen (`gfxSetWide(true)` + crisp 400×240 logical layout at full 800×240 physical clarity).
  - Dedicated background worker threads for API calls and media downloads/decoding (with persistent HTTP/TLS keep-alive and cached text layout), keeping UI & spring animations locked at **60 FPS**.
  - Hardware-accelerated **H.264 Bluesky HLS Video & GIF-Video playback** (`mvd:STD`) plus native multi-frame **animated GIF** playback (`3ds-giflib`) and automatic Bluesky CDN JPEG fetching.
  - Accurate **0–100% real battery indicator** via `mcu::HWC` with charging indicator.
  - Smooth **Left Stick (Circle Pad)** scrolling, **D-Pad** discrete selection, **ZL / ZR** main-tab switching, and **L / R** sub-tab switching.
- **In-App Updating**
  - Automatically checks GitHub Releases on startup (or manually in Settings / Login gear menu) and downloads & installs new `.cia` updates directly via the 3DS AM service (or atomically replaces `.3dsx` in Homebrew Launcher) with a live M3E wavy progress bar and one-tap relaunch.
- **Material 3 Expressive Blue Design System**
  - Full M3E tonal surface hierarchy (`surfaceContainerLowest` → `surfaceContainerHighest`), crisp high-legibility vector icons, and clean bottom-screen layouts without redundant category headers.
  - **3 Blue Theme Modes**: `Blue Dark`, `Blue Light`, and `Midnight OLED`.
  - **4 Blue Expressive Accents**: `Bluesky Azure`, `Cobalt Expressive`, `Sky Mist`, and `Deep Ocean`.
  - **Real Damped Harmonic Spring Physics** separating **Spatial Springs** (playful overshoot/bounce on tabs, FAB, like heart pop, sheets, rubber-band overscroll) from **Effects Springs** (critically damped color & opacity transitions with zero flicker), plus an animated M3E **morphing polygon loading indicator** and **wavy progress bar**.
  - Configurable motion schemes: `Expressive Spring`, `Standard`, and `Reduced Motion`.

---

## Complete Official Bluesky Feature Set

- **Authentication & Multi-Account**
  - Clean minimal Login screen (Email/Handle + Password + bottom-left Gear options + automatic 2FA verification follow-up screen).
  - Custom/self-hosted **PDS** URL support with automatic `didDoc` PDS resolution, automatic JWT refresh on `ExpiredToken`, and persistent multi-account switcher (`sdmc:/3ds/Moonsky3DS/accounts.json`).
  - Bundled Mozilla root CA certificate store (`romfs:/cacert.pem`) for modern TLS 1.2/1.3 HTTPS.
- **Feeds & Timelines**
  - Following timeline + pinned Custom Feeds & Lists switcher (`savedFeedsPrefV2`), pull-to-refresh, cursor pagination, and optimistic Like / Repost / Bookmark actions with automatic error rollback.
  - Rich Top-Screen post showcase with GPU-decoded avatars, multi-photo grids, live animated Tenor/Giphy GIFs, playable HLS video & GIF-video cards, ALT badges, external link cards, quoted post previews, Unicode/emoji sanitization, and color-highlighted `@mentions`, `#hashtags`, and URLs.
- **Post Composer & Self-Threads**
  - Native 3DS Software Keyboard (`swkbd`) with live 300-grapheme counter & M3E wavy progress bar.
  - Automatic rich-text facet generation with `@mention` DID resolution, `#hashtag`, and URL detection.
  - Multi-post **Self-Thread** authoring, Quote Posts, Replies, External Link embeds.
  - Built-in **SD Card Photo Picker** (`sdmc:/DCIM/`) to upload up to 4 JPEG/PNG photos with per-image **Alt Text**.
  - **Threadgate** (Who can reply: Everyone / Mentioned / Following / Followers / Nobody), **Postgate** (Allow / Disable quotes), Self Content Labels, Language tags, and SD Card Drafts.
- **Threads, Video Player & Media Viewer**
  - Full ancestor chain + focal post + nested replies.
  - Liked By, Reposted By, Pin/Delete own posts, Hide Post, Mute Thread.
  - Hardware-accelerated **HLS Video & GIF-Video Player** (Play/Pause, Restart, wavy progress bar, Alt Text).
  - Fullscreen **Media Lightbox** with zoom (`1×–3×`), Left Stick pan, animated GIF playback, Alt-Text reader, and **Save to SD Card** (`sdmc:/3ds/Moonsky3DS/downloads/`).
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
| **Left Stick (Circle Pad)** | Smoothly scroll feeds, lists, notifications, & chats; pan zoomed photos |
| **D-Pad** | Step selection cleanly up/down/left/right through posts, menus, and photos |
| **ZL / ZR (N3DS)** | Switch between main tabs (Home, Search, Chat, Alerts, Profile) |
| **L / R** | Switch sub-tabs (Pinned Feeds, Explore tabs, Profile tabs) / Zoom Media |
| **A** | Open Thread / Play-Pause Video / Confirm / Edit text |
| **B** | Go Back / Close modal or Video Player |
| **Y** | Quick Like (posts) / Quick Follow (people) / Mark Read (notifications) / Restart Video |
| **X** | Open Post Actions (Play Video, Photos, Repost, Quote, Bookmark) / Quick Search / New Chat |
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
Requires `devkitARM`, `libctru`, `citro2d`, `citro3d`, `3ds-curl`, `3ds-mbedtls`, `3ds-libjpeg-turbo`, `3ds-libpng`, `3ds-giflib`, and `3ds-zlib`:
```bash
make -j$(nproc)
```

### Running Host Unit Tests
```bash
make -f Makefile.tests test
```
