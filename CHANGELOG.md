# Changelog — WDG // HUD

This is a **development-history summary**, not a claim of published GitHub releases. Version identifiers `G5Axx` are internal accepted milestones. Android's current `versionName = "1.0"` should not be treated as proof of a published public v1.0. Entries through G5A46.2 derive from the engineering handoff and were checked against the current project structure; later milestones also reflect maintainer-reported local tests.

## Unreleased — H8.56–H8.62 CYD fixes (2026-12-10)

- **No blinking on Operator and Gang:** a reply from the phone redraws the page only when something shown on it changed. Before, every reply cleared and redrew the whole screen, so opening Operator blinked two or three times.
- **Skirmish markers by count:** the CYD shows one, two or three white pips centred under the AP total (25+, 100+, 500+ APs lost) instead of a grey, yellow, orange or red corner triangle. 50–99 now shows as one triangle. The watch and phone are unchanged.
- **SD mount fix:** the H8.56 card check never actually started the card, so it always reported "no card" and skipped mounting. It now initializes the card before reading its type. The CYD build logs core errors, so the SD library says why a card fails.
- **Skirmish pips after a cold boot:** the restored losses were loaded but not drawn, because the grid waits for the phone's position before treating its saved center as current. Pips and Sector Intel now use the saved center.
- **SAVED instead of LIVE:** with no phone connected the status line says SAVED; LIVE now means the phone is connected.
- **Sector Intel loss colours restored:** the loss panel is again grey, yellow, orange or red by APs lost (H8.57 had made it always red). Only the grid markers use pips.
- **No T1 corner flag:** a 3×3 or 5×5 square whose hardest tier is T1 no longer fills its corner; the flag starts at T2.
- **microSD diagnostics:** the boot log says whether the card did not answer or answered with a filesystem it can't read (not FAT32). Mounting retries at 10, 4 and 1 MHz.

## Unreleased — H8.55 microSD storage on the CYD (2026-12-10)

- **Optional microSD card on the CYD:** the 25-sector working cache, the last 3×3, one file per sector ever received, loss markers and the Operator activity chip are kept on the card. A cold boot without the phone comes back complete. Files are written to `.tmp` and renamed, so a power cut leaves the old or new copy.
- **Touch on bit-banged SPI:** frees the VSPI bus for the card. Calibration and tap handling are unchanged.
- **Loss ages across reboots:** each loss keeps its wall-clock time; restored losses show their age once the phone sends `TIME`.
- No card: behaviour as before.

## Unreleased — H2 to H8.51 (2026-12-04 to 2026-12-09)

Private signed release candidates RC7–RC34 (`io.github.zomgwaffles.wdghud`, `1.0.0-rcN`, same certificate) were built from these commits and installed in-place on the maintainer's phone. None is a public release.

**HUD hardware**
- **CYD support (H8.30–H8.48):** the ESP32-2432S028R "Cheap Yellow Display" runs the same firmware project (`cyd`, `cyd-st7789` environments) with its own 320×240 screens:
  - resistive touch with 4-point calibration;
  - side buttons instead of swipes;
  - advertised as `WDG HUD CYD`.

  The app gained a **HUD DEVICE** picker (WATCH / CYD).
- **CYD screens (H8.40–H8.48):**
  - Operator and Gang without buttons: tap the gang name to open Gang, any other tap goes back;
  - Sector Intel with the loss panel on the same page;
  - pale-cyan labels;
  - a neon "cyberpunk" theme (scanlines, chamfered frames, glitch titles);
  - vivid gang colours while the tier colours stay identical to the watch;
  - 5×5 squares show the total plus a hardest-tier corner.
- **Watch:** long unbroken gang names fit on OPERATOR (H2); the screen sleeps after 60 s with no BLE link (H6); unreachable MEMBERS screen removed (H8.24).

**Data**
- **Home Wi-Fi pre-load (H7–H7.3):**
  - fills the 21×21 sectors around you into the history at ≤1 request/s, on unmetered networks only;
  - yields to the 5×5 prefetch;
  - a 30 s timeout, and never-answering sectors are skipped as probably empty.
- **Faster HUD refill (H7.4, H7.5):** the HUD refills from saved sectors packet-by-packet on acknowledgement, with many AP levels packed into one message (`GEOPACK?` / `K,P`). A full 25-sector refill dropped from ~2 minutes to ~14 s.
- **Loss / skirmish markers (H8.25–H8.29, H8.39–H8.41, H8.50):**
  - `/api/my-losses` via the website login;
  - grey/yellow/orange/red bands at 25/50/100/500+ APs lost;
  - shown on the phone and the CYD (`LOSS?`, `LOSS`, `LOSSD`) in the top-left corner of the square, with details in Sector Intel.

**App**
- **Phone HUD view (H8–H8.23):**
  - the GRID panel copies the HUD (3×3, 5×5, Sector Intel) with fetch status;
  - panels reordered: profile card, grid, driving session, uplink, GPS, access;
  - the profile card flips to a GANG card when tapped;
  - Sector Matrix panel removed.
- Shared 30 s WDGWars read timeout (H8.2).

**Fixes**
- **Lost BLE replies (H8.49, H8.51):** a bare NimBLE `notify()` merged back-to-back replies, so the CAPS answer was replaced by `CFG:STALE` and the phone fell back to legacy mode, with no CENTER, cache refill or losses. Replies are now sent as explicit copies, and the app asks `CAPS?` up to three times.
- Firmware: 8 KB NimBLE host stack on the CYD (reboot loop after bonding, H8.35).

**Docs and release**
- Documentation refreshed for all of the above.
- New [Friend install](docs/FRIEND_INSTALL.md), [CYD](docs/CYD.md) and `tools/release/Build-FriendKit.ps1`, which packages a signed RC APK with merged, ready-to-flash firmware.

## Unreleased — documentation sync to G5A50.5f (2026-11-20)

- Added an approved **2700 × 2040** one-page watch interaction map (PNG and PDF) under `docs/images/`.
- Updated existing user, architectural, testing, installation, signing and release-gate documentation. No firmware/Android functionality, signing keys, or stored data changed in this documentation pass.
- Recorded private RC6 evidence without claiming public v1.0 acceptance.

## G5A50.5a–5f — Accepted Settings / Visualizer and Android RC6 (2026-11-19)

- Watch Settings: three brightness choices and AP freshness presets **30M/60M/240M**, default **60M**; Visualizer subpage has OFF/SOLID/RAINBOW modes and a visible selected-color outline.
- Watch GANG: tap-anywhere return to OPERATOR; last-good 3×3 and previously saved 5×5 inspection center persist across reboot.
- Private signed Android RC6 (`10005`, `1.0.0-rc6`) accepts 30M and 60M BLE settings per maintainer log; 240M log confirmation and long-run cadence are pending.
- Source checkpoint `662f93c`; private RC builds are **not** public release artifacts.

## G5A50.4d–4e — Hourly portal freshness and persistent 5×5 cache (2026-11-19)

- Separate hourly minimum freshness for portal ownership and profile/GANG intelligence; AP sector details remain independently configurable.
- Fixed a territory-refresh radius validation failure in the Android prefetch/ownership path and retained cached 5×5 watch inspection after reboot; maintainers reported successful sync/hardware behavior.

## Unreleased — G5A50.2 (licensing and release metadata, 2026-11-18)

- Selected GPL-3.0-only for original project code; added unmodified root GPLv3 text and third-party dependency notices.
- Updated release/security/architecture documentation without changing app ID, signing, firmware, Android behavior or UI.
- Remaining gates: final resolved third-party audit, release signing, fresh install and two-account switch.

## G5A50.1 — Android privacy hardening (2026-11-18)

- Disabled automatic cloud backup and attempted to exclude app-private data from device-to-device transfer.
- Updated security and release acceptance documents; maintainer reported Android tests/build and in-place upgrade passing.

## G5A49.4d — Account-scoped BLE and NVS (2026-11-18)

- Added `ACCOUNT1` / `OWNER` BLE handshake, account-fenced Android transfers, account-scoped watch OPERATOR/GANG snapshots and corresponding host tests.
- Maintainer reported successful same-account synchronization, offline reboot and background BLE tests; real A → B → A hardware test remains pending.

## G5A49.3 — Documentation (2026-11-17)

- Replaced the two-line root README and obsolete firmware-overlay README with current source-build guides.
- Added installation, user, architecture, testing, security, and release-preparation documentation.
- **Documentation only**; no Kotlin, C++, Gradle, device configuration, or application-version changes.

## G5A49.2 — Sector-boundary verification (2026-11-17)

- Added boundary regression tests covering corners, negative coordinates, numeric tolerance and 3×3/5×5 relationships.
- Maintainer confirmed live WDGWars `grid_lat = 0.02` and `grid_lng = 0.02` values.
- Production coordinate geometry left unchanged; worldwide polar/dateline cases remain release checks.

## G5A49.1 — Public profile-card portability (2026-11-17)

- Removed an embedded developer-specific public profile-card URL.
- Added optional per-account profile-card URL save/remove in Android WDGWars access UI.
- Updated stale-cache expiration regression tests for 30-minute default.
- Maintainer reported unit tests and local verification passing.

## G5A48 — WDGWars login cleanup (2026-11-17)

- Removed obsolete logged-in AP-level test controls from the WDGWars login UI.
- Kept sector queries, app authentication, and watch transfer logic.

## G5A47 — Driving-session automation (2026-11-17)

- Automatically starts the Android driving service once the watch BLE connection is ready.
- Maintainer confirmed compilation and phone/watch tests for startup and background BLE/GPS handoff.

## G5A46.2 — Accepted GANG display alignment (2026-11-16)

- Inward-aligned GANG identity and lower statistic columns without changing overall screen design.
- Protected existing OPERATOR and HUD layouts.

## G5A45–G5A46 (development milestones)

- Introduced authenticated BLE account/profile/GANG transfers and persistent last-good GANG state.
- Restored the accepted OPERATOR screen after an earlier redesign was rejected.
- Replaced visible TEAM/MEMBERS navigation with one **GANG** screen.
- Added LOW/MED/HIGH brightness and configurable stale-age settings.

## G5A39–G5A44 (development milestones)

- Added GPS-driven offline sector recentering and shared 25-sector lookahead/inspection.
- Added cumulative Android historical AP storage and permanent sector anchors.
- Added BLE heartbeat/recovery, foreground/background ownership discipline and authenticated pairing/bonding.
- Improved progress signaling and protected validated snapshots from partial updates.

## G5A30–G5A38 (early accepted milestones)

- Established 3×3 cyan HUD, consistent gang-color tile borders, 8-way bearing arrow, scan ticker, operator profile display, visualizer, and last-good watch NVS snapshots.

## Release status

No public v1.0 tag or release artifacts have been issued as part of this documentation pass. See [`docs/RELEASE_CHECKLIST.md`](docs/RELEASE_CHECKLIST.md) for unresolved pre-release acceptance criteria.
