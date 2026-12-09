# WDG // HUD

**Offline-first ESP32 HUD + Android companion for [WDGWars](https://wdgwars.pl/).**

WDG // HUD shows nearby WDGWars geographic-sector intelligence on one of two HUDs:
- a [Waveshare ESP32-S3 Touch AMOLED 2.06-inch](https://www.waveshare.com/esp32-s3-touch-amoled-2.06.htm) watch;
- a **"Cheap Yellow Display" (CYD)**, ESP32-2432S028R, a 320×240 touch screen. See [CYD](docs/CYD.md).

An Android companion supplies phone GPS and heading, authenticated WDGWars data, persistent history, and secure Bluetooth Low Energy (BLE) synchronization. The HUD keeps showing its **last validated data** when the phone, internet or BLE link is unavailable.

**Installing for a friend?** Use a friend kit (signed APK + ready-to-flash firmware) and [FRIEND_INSTALL.md](docs/FRIEND_INSTALL.md). No build tools are needed.

This is a community project, not an official WDGWars application. Respect WDGWars service requirements and local privacy laws while collecting location/radio data.

## Visual watch guide

![WDG // HUD watch interaction map: all nine screens and supported touch, gesture, and BOOT controls](docs/images/watch-interaction-map.png)

[Open full-resolution PNG](docs/images/watch-interaction-map.png) · [One-page PDF](docs/images/watch-interaction-map.pdf) · [Complete watch controls](docs/USER_GUIDE.md) · [Pre-release notes](docs/RELEASE_NOTES_G5A50_5f.md)

The illustration is based on device photographs and the current code, with example values. It is not a live screenshot.

## What it does

- **3×3 driving HUD:** north-up sector grid, nearby AP totals/levels, gang-color boundaries, and one GPS-bearing direction arrow.
- **5×5 inspection:** swipe left to view the *same GPS center* and surrounding 25-sector cache with **AP totals only**; swipe right to return. Opening it does not start a 7×7 scan.
- **Sector Intel:** inspect previously obtained sector information.
- **OPERATOR / GANG:** account information with last-good snapshots. GANG shows rank, member count, Wi-Fi, BLE, total, and credits; there is no separate user-facing MEMBERS page.
- **SETTINGS:** LOW/MED/HIGH brightness; AP-detail freshness presets **30M / 60M / 240M** (**60M default**); separate OFF/SOLID/RAINBOW microphone visualizer controls. Ownership/GANG/profile retain separate hourly refresh limits.
- **Loss / skirmish markers:** sectors where your gang recently lost APs get a grey/yellow/orange/red marker (25/50/100/500+ APs lost), with attacker and holder in Sector Intel. Shown on the phone's HUD view and the CYD.
- **Phone HUD view:** the app's GRID panel mirrors the HUD (3×3, 5×5, Sector Intel) and shows what is being fetched.
- **Home Wi-Fi pre-load:** on an unmetered network the app slowly (≤1 request/s) fills the 21×21 sectors around you into its history, so the area is ready before you drive.
- **Automatic driving session:** starts when the watch successfully connects, with foreground/background GPS and BLE handoff on Android.
- **Offline-first retention:** cumulative Android sector history, permanent geographic anchors, and watch-side last-good persistence. Missing or failed requests must not be represented as zero APs.

## Requirements

| Component | Supported development target |
| --- | --- |
| HUD (either) | Waveshare ESP32-S3 Touch AMOLED 2.06-inch watch (CO5300, 410 × 502), **or** ESP32-2432S028R CYD, 2-USB revision (ILI9341 or ST7789, 320 × 240) |
| Firmware | PlatformIO, Espressif32 / Arduino framework; environments `esp32-s3-devkitc-1` (watch), `cyd`, `cyd-st7789` |
| Phone | Android with BLE and GPS; tested during development using a Samsung A15 5G |
| Android build | Android Studio + project Gradle wrapper; Android SDK compatible with `compileSdk 37` |
| Account/data | WDGWars account and API key; the WDGWars **website login** in the app is needed for sector details, loss markers and the home pre-load |

A HUD and the companion are **both required** for live data. XIAO ESP32-C5 wardriving nodes, if used separately, are **not** part of the watch firmware build.

## Get started

1. Friends with a kit: [Friend install](docs/FRIEND_INSTALL.md). Building from source: [Installation](docs/INSTALLATION.md) for both firmware and Android.
2. Follow the [User Guide](docs/USER_GUIDE.md) for WDGWars authentication, optional public profile card, watch pairing, and navigation.
3. Run the checks in [Testing](docs/TESTING.md) before relying on offline cache behavior.

Developer resources: [Architecture](docs/ARCHITECTURE.md) · [CYD](docs/CYD.md) · [Watch display geometry](WDGHeadsUp/docs/WATCH_DISPLAY_GEOMETRY.md) · [Watch project README](WDGHeadsUp/README.md) · [Changelog](CHANGELOG.md) · [Licensing](docs/LICENSING.md) · [Release checklist](docs/RELEASE_CHECKLIST.md) · [Security](SECURITY.md).

## Repository layout

```text
WDG-HUD/
├── WDGHeadsUp/                HUD firmware for the watch and the CYD (PlatformIO)
│   ├── platformio.ini
│   ├── src/                    BLE, display, touch, cache and boot logic
│   ├── src/cyd/                CYD screen and touch code
│   ├── include/
│   ├── lib/                    Bundled driver library (with its own license)
│   └── docs/WATCH_DISPLAY_GEOMETRY.md
├── WDGHUD-Android/            Android companion (Kotlin / Compose / Gradle)
│   ├── app/src/main/           UI, BLE service, GPS, API and storage
│   └── app/src/test/           JVM unit tests
├── docs/                       Installation, friend install, use, CYD, architecture, licensing, testing
├── tools/release/              Private RC signing and friend-kit packaging scripts
├── LICENSE                     GPL version 3, no later-version option for original project code
├── THIRD_PARTY_NOTICES.md      Bundled and externally resolved dependencies
└── CHANGELOG.md
```

## Known constraints and publication status

- WDGWars reports **0.02° latitude × 0.02° longitude** sector spacing (verified from the live `member-territories` response during G5A49.2). The grid follows latitude/longitude lines and their intersections; extreme pole/dateline behavior has not been acceptance-tested.
- A clean-room hardware install, authenticated pairing downgrade test, account-switch watch-cache behavior, and extended offline return-trip testing are still release gates. See [Release checklist](docs/RELEASE_CHECKLIST.md).
- No public APK/firmware release is published. Private signed release candidates (`io.github.zomgwaffles.wdghud`, `1.0.0-rcN`) are shared directly with friends as a kit built by `tools/release/Build-FriendKit.ps1`.
- **License:** Original WDG // HUD project code is offered under [GPL-3.0-only](LICENSE). Third-party components retain their own license terms, copyright and notices; see [Third-party notices](THIRD_PARTY_NOTICES.md) and [Licensing guide](docs/LICENSING.md). Full dependency / distribution-notice verification remains a release gate.

## Contributing / questions

For now, capture issues with a reproducible build revision, device/Android version, relevant redacted logs, expected and actual behavior. Do not include WDGWars API keys, pairing codes, authenticated cookies, precise driving routes, or personal account data in public reports. Read [Security](SECURITY.md) before sharing diagnostics.
