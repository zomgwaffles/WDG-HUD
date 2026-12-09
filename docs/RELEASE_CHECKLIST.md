# Pre-v1.0 release checklist

**Status:** Not yet satisfied. This file is a release gate, not an announcement. Do not publish a v1.0 tag or binaries just because Android currently reports `versionName = "1.0"`.

## A. Source and reproducibility

- [x] Documentation-source `main` checkpoint recorded as **`662f93c` (G5A50.5f, 2026-11-19)**; earlier G5A49.4d audit was `6885e6d`. This records a source checkpoint, **not** a fresh-checkout or public-release acceptance build.
- [ ] Android unit suite and `:app:assembleDebug` pass on a clean checkout.
- [ ] Watch PlatformIO build and native logic tests pass on a clean checkout.
- [ ] Fresh firmware flashing and fresh Android install are demonstrated on compatible, independent hardware (not only the maintainer's existing caches and bonds).
- [ ] Public release build/signing configuration, immutable app ID, artifact hashes and versionCode/versionName are frozen and tested. G5A50.3a added private signing-drill scripts; G5A50.3b configures a **separate public release variant identity**. Signing, packaged metadata, fresh installation and upgrade acceptance are pending.
- [x] Maintainer selected GPL-3.0-only for original project code in G5A50.2; root `LICENSE` and first-pass third-party notices prepared (verify after commit).
- [ ] Audit **all resolved/transitive** third-party dependencies and bundled assets at final pinned versions; preserve required license texts, attributions and notices in distributed artifacts.
- [ ] CI/build automation and dependency-pinning approach are decided (CI is not yet part of the checked-in repository).

## B. End-to-end usability

- [ ] A first-time user can follow INSTALLATION.md without help from the developer.
- [ ] Android permissions, WDGWars API authentication, website login and BLE PIN pairing work from a clean state.
- [ ] Automatic session startup, background BLE/GPS handoff and recovery pass on more than one Android version/model.
- [ ] OPERATOR, GANG, 3×3, 5×5, Intel and SETTINGS display correct data and preserve approved layout.
- [ ] Saved profile-card URL is optional, user-configurable and does not leak across API accounts.

## C. Data integrity and security

- [ ] Clear separation verified between **unknown**, **stale-but-valid**, and **confirmed empty** sectors.
- [ ] Existing 3×3, OPERATOR and GANG last-good snapshots survive watch restart, mobile-data loss, app switching and repeated BLE reconnects.
- [ ] Long offline drive and return trip demonstrate cumulative AP history, proper freshness age and 5×5 window reuse.
- [ ] Failed API fetch never writes a new successful-sync timestamp or erases valid historical AP/GANG state.
- [ ] Real A → B → A switch, including reboot and interrupted transfers, cannot expose the previous account's GANG/OPERATOR data. G5A49.4d implemented scoped NVS and authenticated OWNER handshake; maintainer's single-account offline test passed, but two-account hardware acceptance remains pending.
- [ ] Physical secure pairing and downgrade rejection confirmed; no unauthenticated command acceptance.
- [ ] Credentials, API keys, signing material, cookies and private location traces are absent from the released source and binaries; repository *history* is also reviewed.
- [ ] Android Auto Backup / device-to-device transfer behavior reviewed. G5A50.1 supplies explicit opt-out rules; verify the merged manifest on physical supported devices and document loss of cross-device automatic migration.

## D. Geographic accuracy

- [x] Maintainer reported current WDGWars `grid_lat = grid_lng = 0.02` on 2026-11-17.
- [x] G5A49.2 coordinate/boundary regression tests passed locally.
- [ ] Validate exact-boundary movement tracks, negative coordinates, dateline and polar behavior on representative data; document unsupported edge cases explicitly.
- [ ] Verify 8-way GPS course-over-ground arrows across field headings without stationary-bearing assumptions.

## E. Documentation and distribution

- [x] Approved user-facing interaction map available as PNG/PDF; source baseline **G5A50.5f** recorded (documentation integration pass, 2026-11-20).
- [ ] Independently compare the final guide's screen and navigation examples with actual hardware before public v1.0 tag.
- [ ] Prove RC6 240M setting with explicit phone log and a non-aggressive longer-term refresh/TTL trial; no artificial API flooding.

- [ ] Review README, installation instructions, troubleshooting and user guide on a **fresh checkout** after merging documentation.
- [ ] Ensure older G4A protocol-design docs are identified as historical (they currently contain superseded 21-sector references).
- [ ] Choose how to handle third-party contributions, issue reports and responsible security disclosures.
- [ ] Publish signed APK and watch firmware artifacts if distribution is intended, with checksums, supported-hardware list, release notes and upgrade/data-retention instructions.
- [ ] Write a real GitHub Release only when above gates are satisfied or explicitly list beta limitations.

## F. Friend (private) distribution

- [x] Private RC builds from a single committed source (`Build-PrivateRc.ps1`, `git archive`), same release certificate, increasing versionCode (RC34 = 10033).
- [x] Friend install guide ([FRIEND_INSTALL.md](FRIEND_INSTALL.md)) and kit script (`Build-FriendKit.ps1`) that adds merged watch/CYD firmware, checksums, the licence and a source link.
- [ ] A friend completes the kit install (flash, APK, login, pair) without help, on their own phone and HUD.
- [ ] Watch shows loss markers, or the guide keeps saying it doesn't.
- [ ] Phone reconnects to a rebooted HUD with the screen off (needs a BLE `ScanFilter`); today the phone must be woken.

## Evidence log

| Milestone | Evidence |
| --- | --- |
| G5A47 | Maintainer reported Android build plus automatic start and background BLE/GPS hardware tests passing |
| G5A48 | Maintainer reported diagnostic login button removal working |
| G5A49.1 | Maintainer reported unit and local app tests passing after profile-card change |
| G5A49.2 | Maintainer reported tests passing; live grid metadata 0.02 × 0.02 |
| G5A49.3 | Documentation committed on `main` |
| G5A49.4b/c | Maintainer reported Android/watch builds and test suites passing; legacy cleanup and canonical grid planner merged |
| G5A49.4d | Maintainer reported Android/watch builds and native tests passing; account-scoped protocol installed and same-account/offline reboot/background BLE hardware smoke checks passed; real A → B → A remains pending |
| G5A50.1 | Maintainer reported Android unit tests, APK build, merged-manifest review and in-place app upgrade successful; committed on `main` as `fc0a3e2377a53a8d75d63921d525c3d15bd241b6` |
| G5A50.2 | GPL-3.0-only license committed on `main` as `8416ce8`; final transitive audit remains pending |
| G5A50.3a | Maintainer reported signing drill successful; source tooling committed at `2366578` |
| G5A50.3b | Public-ID Gradle variant and updated signing drill prepared; later privately built RCs provided additional evidence |
| G5A50.4e | Maintainer reported RC5 cache/territory fix and persistent watch 5×5 snapshot verified with real hardware |
| G5A50.5f / RC6 | Maintainer reported successful watch build/upload, accepted Settings/Visualizer hardware UI and 30M/60M authenticated BLE setting logs; 240M logging and prolonged expiry behavior pending |
| RC7–RC34 | Signed private RCs, same certificate `c951f782…7782`, installed in place over each other on the maintainer's phone (first install time kept) |
| H8.51 | CYD flashed; phone log shows `CAPS,3,…ACCOUNT1`, `WATCH_SEND_CENTER`, `LOSS:OK` and three `LOSSD:OK` after the reply fix |

This table records reported evidence, **not** an external laboratory certification.
