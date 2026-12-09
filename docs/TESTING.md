# Testing and regression guide

**Rule:** Separate (1) source review, (2) host unit tests, (3) complete compilation, (4) installed-phone/watch hardware tests and (5) field tests. A Gradle or PlatformIO PASS is not a radio-security or offline-cache acceptance result.

## Record a reproducible baseline

```powershell
# Run these commands from the repository root:
git status -sb
git rev-parse --short HEAD
```

Do not reset/force-push/clear data to resolve a basic test failure. If you have local modifications, inspect them and back up the working state first.

## Android host build and tests

From `WDGHUD-Android`:

```powershell
.\gradlew.bat :app:testDebugUnitTest
.\gradlew.bat :app:assembleDebug
```

To install on a connected, authorized debug phone:

```powershell
.\gradlew.bat :app:installDebug
```

The Gradle daemon requests Java 25. Point `JAVA_HOME` to your installed JDK or choose the proper Gradle JDK in Android Studio. Unit tests cover grid boundaries, window planning, cache freshness, BLE helpers and other pure logic. **Unit tests do not execute the complete BLE/GPS/HTTPS workflow on physical devices.**

## Watch compilation and native tests

From `WDGHeadsUp`:

```powershell
pio run -e esp32-s3-devkitc-1
pio run -e cyd
pio test -e native
```

As of H8.51: 59 native test cases and 155 Android unit tests.

Native tests need an installed host C++ compiler. To upload to hardware:

```powershell
pio run -e esp32-s3-devkitc-1 -t upload
```

Use the actual detected COM port if the uploader cannot find the board. Preserve watch NVS for normal update testing.

## Hardware smoke checks (phone + watch)

- [ ] Boot watch with its existing snapshots intact; 3×3 opens correctly on the 410×502 panel.
- [ ] A new Bluetooth bond requires a six-digit watch-displayed PIN and Android system pairing; no silent/insecure fallback.
- [ ] A ready connection automatically shows **SESSION ACTIVE** on Android (G5A47).
- [ ] BLE link health responds to idle PING/PONG and reconnects after a radio drop.
- [ ] Minimize Android: its service takes over; reopen: Activity retakes BLE; exactly one GATT writer.
- [ ] Phone GPS fix and course-over-ground reach watch and update center/heading when valid.
- [ ] 3×3 borders, arrow, status icons and progress bar have no visual regressions.
- [ ] 5×5 uses the same header/footer/GPS center and cache; **on-watch tiles display AP totals only**, swipe left enters from 3×3 and swipe right returns, and opening it never starts 7×7 prefetch.
- [ ] Sector Intel opens/back without clearing any adjacent cached tile.
- [ ] OPERATOR and GANG display the **same gang name**; GANG has RANK/MEMBERS, no separate MEMBERS page; tap anywhere returns to OPERATOR. Verify the cyan segmented PCB borders against actual watch photos.
- [ ] SETTINGS LOW/MED/HIGH and 30M/60M/240M choices survive watch restart; OFF hides visualizer MODE/COLOR, SOLID highlights the selected swatch, and RAINBOW hides swatches.
- [ ] WDGWars website login no longer shows retired AP-level diagnostic buttons (G5A48).
- [ ] A saved profile card displays the chosen user's card, persists after app restart and can be removed (G5A49.1).
- [ ] G5A50.1 privacy rules: verify the release manifest has `allowBackup=false` and correct cloud/transfer extraction rules; test an in-place app upgrade retains existing local AP history and encrypted credentials.

## CYD smoke checks

- [ ] First boot asks for touch calibration; after it, taps land on the buttons. **SET → CALIBRATE TOUCH** redoes it, and the result survives a reboot.
- [ ] `cyd` shows the HUD on an ILI9341 board; a plain white screen means flash `cyd-st7789`.
- [ ] App with **HUD DEVICE → CYD** pairs with `WDG HUD CYD` using the on-screen PIN, then logs `watch capabilities=CAPS,3,…` (not `CAPS unavailable`) and `WATCH_SEND_CENTER`.
- [ ] 3×3 and 5×5 fill; the **5x5/3x3**, **OPER** and **SET** buttons work; a square opens Sector Intel and any tap returns.
- [ ] OPERATOR: the gang name opens GANG, any other tap returns to the grid; GANG returns to OPERATOR on any tap.
- [ ] With the website login active, the phone log shows `LOSS SUPPORTED LOSS,1`, `LOSS:OK` and one `LOSSD:OK` per loss sector. The matching squares show a marker in the top-left corner, and Sector Intel shows the loss panel.
- [ ] After a CYD reboot with the phone awake, the grid and markers return within seconds.
- [ ] Brightness and SECTOR SYNC survive a reboot; changing SECTOR SYNC logs `CFG:STALE,N` on the phone.

## Data-integrity and field scenarios

- [ ] With mobile data disabled, GPS crossing into adjacent coordinate sectors recenters using local geometry; no network request is required for the crossing decision.
- [ ] Drive/record multiple 25-sector windows, return to an old region, verify historical AP data is immediately restored.
- [ ] Interrupted sync, failed API, missing/water sector or no APs does **not** erase a different valid sector.
- [ ] Stale settings changed **30 → 60 → 240** minutes emit authenticated `CFG:STALE` messages, affect **AP-detail eligibility only**, and preserve original timestamps/history. GANG/ownership/profile hourly minimum is unaffected.
- [ ] API successful timestamps advance only after validated complete responses; failures do not mark data fresh.
- [ ] Watch offline after power loss/reboot still shows last-good 3×3, OPERATOR and GANG summaries.
- [ ] GANG data refreshes while Android is running, without a partial response overwriting the complete saved state.
- [ ] Hardware account-switch acceptance: verify A → B → A with two distinct real accounts; at each transition, assert the watch never displays the *previous* account's OPERATOR/GANG records, an interrupted PROFILE/TEAM transfer cannot commit, and a reboot during switching remains fail-closed. **G5A49.4d implements an account-scoped protocol; real two-account hardware acceptance is still pending.**
- [ ] Sustained outdoor tests validate GPS direction slices near all eight headings and repeated BLE recovery.
- [ ] Explicit dateline/pole and international coverage acceptance scenarios are recorded before claiming worldwide robustness.

## G5A49.2 verified geometry baseline

Maintainer-reported live `/api/member-territories` metadata: `grid_lat = 0.02`, `grid_lng = 0.02` (2026-11-17). The added `WdgWarsBoundaryRegressionTest.kt` passed locally along with the Gradle test suite. Keep the production coordinate model unchanged absent a reproducible mismatch. **Do not confuse passing unit tests with a GPS field track at exact physical boundaries.**

## Good bug reports

Include commit hash, Android version/model, watch board/firmware build, exact steps, expected vs actual, and sanitized build output. Relevant Android Logcat categories include `WDGHUD_BLE`, `WDGHUD_GEO`, `WDGHUD_CACHE`, `WDGHUD_PREFETCH`, `WDGHUD_PRELOAD` and `WDGHUD_LOSSES`. Never share API keys, passkeys, session cookies, full coordinates, personal routes or unredacted account data.

**Release gate:** Use [`RELEASE_CHECKLIST.md`](RELEASE_CHECKLIST.md) and document any failures before tagging a release.
