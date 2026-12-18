# RxDev Pebble Core & Keepebble

A unified **Android companion hub (`RxDev Pebble Core`)** paired with standalone **Pebble watchapps** (`emery` / Pebble Time 2, `basalt`, `chalk`, `diorite`) powered by `PebbleKitAndroid2`.

- **RxDev Pebble Core (`rxdev-pebble-core/`):** Central dark-mode Android companion app designed to host and communicate with **multiple Pebble apps concurrently** by watchapp UUID (`PebbleCoreRouter` + `PebbleAppModule`), with a hierarchical dashboard (`Keepebble`, `Shutterbeam`, `Clairvoyance`, plus shared watch connection, background settings, and GitHub auto-updates).
- **Keepebble (`keepebble-app/`):** Standalone zero-server Google Keep checklist watchapp built in C with a color-coded Keep header bar, touch & button controls, native voice dictation, persistent offline flash caching, binary-batched sync, and fun animations.
- **Shutterbeam (`shutterbeam-app/`):** Live camera remote viewfinder and shutter trigger for Pebble Time 2 (`emery`) using MediaProjection or accessibility capture.
- **Clairvoyance (`clairvoyance-app/`):** Elder Scrolls Skyrim-style HUD compass (`emery`) showing Google Maps Places (or free OpenStreetMap fallback) as distance-scaled Skyrim icons with cardinal markers (`N`, `NE`, `E`, ...), speed-adaptive search radius (`Foot` to `Highway`), centered POI label + `ft`/`mi` distance in Dragonwick bold, and smooth 30 FPS turning.

Note: This was built primarily using Gemini and Antigravity, with manual PebbleKitAndroid2 implementation to integrate the watch communication. All auth flows and GUI design were built manually.

---

## Project Layout

```text
Keepebble/
├── docs/protocol.md                # Shared AppMessage UUID, keys, and opcodes
├── rxdev-pebble-core/              # Central Android companion hub ("RxDev Pebble Core")
│   ├── keep-core/                  # Pure Kotlin JVM module: gpsoauth + KeepSyncClient + batch protocol tests
│   └── app/                        # Dark-mode Jetpack Compose hub + PebbleKitAndroid2 multi-app router
│       └── src/main/java/com/keepebble/companion/core/
│           ├── PebbleAppModule.kt   # Module interface for any hosted Pebble app
│           ├── PebbleCoreRouter.kt  # Concurrent UUID-keyed watchapp & session router
│           ├── KeepebbleModule.kt   # Hosted Keepebble module
│           ├── ShutterbeamModule.kt # Hosted Shutterbeam module
│           └── ClairvoyanceModule.kt# Hosted Clairvoyance compass + Places module
├── keepebble-app/                  # Pebble C watchapp (emery, basalt, chalk, diorite)
│   ├── package.json
│   ├── wscript
│   ├── Dockerfile                  # Reproducible Pebble SDK build + emery emulator container
│   └── src/c/
├── shutterbeam-app/                # Camera remote shutter + viewfinder watchapp (emery)
├── clairvoyance-app/               # Skyrim HUD compass + Google Maps POI radar (emery)
├── Releases/                       # Committed APK + PBW binaries and manifest.json for auto-updates
│   ├── manifest.json
│   ├── rxdev-pebble-core.apk
│   ├── keepebble.pbw
│   ├── shutterbeam.pbw
│   └── clairvoyance.pbw
├── scripts/stage_releases.ps1      # Copies built APK/PBWs into Releases/ and computes SHA-256 hashes
└── <future-watchapp>/              # Space for additional RxDev Pebble watchapps
```

---

## RxDev Pebble Core (Android Companion Hub)

- **Multi-app concurrent routing:** `KeepPebbleListenerService` and `EmulatorBridgeClient` delegate incoming AppMessage dictionaries and watchapp open/close lifecycle events to `PebbleCoreRouter`, which isolates each module by its `UUID` so multiple watchapps can sync simultaneously without blocking one another.
- **Hierarchical menu navigation:**
  - **Dashboard:** Shows connected watch status, active module statuses (`Keepebble: Active`, `Setup Required`, `Syncing...`, `Paused`), upcoming module slots, and shared **Core System** settings.
  - **App Sub-Menus (e.g. `Keepebble`):** Dedicated screen for pausing/resuming the module on watch, Google Keep WebView / Master Token authentication, checklist selection, sync interval (`15s` / `30s` / `60s` / `Off`), quick-add preview, and **Kitty Intrusion** odds (`0–100%`).
  - **Core System Screens:** Shared **Watch & Dev Bridge** (Pebble hardware status, Docker `emery` bridge toggle, and registered UUID route table), **Background Sync & Battery**, and **Software Updates** (automatic GitHub release checker & SHA-256 verified installer).
- **Security & reliability:** Zero external server; credentials and OAuth tokens are stored in fail-closed `EncryptedSharedPreferences`, cached Keep data is encrypted with Android Keystore AES-256-GCM (`keep_state_cache.enc`), and `WorkManager` (`KeepPeriodicSyncWorker`) keeps caches warm roughly once an hour on connected battery.

### Adding a New Pebble App to Core

1. Add the watchapp project alongside `keepebble-app/` (for example, `<app-name>/`).
2. Implement `PebbleAppModule` for the new watchapp's `UUID` and AppMessage handlers.
3. Register the module in `PebbleCoreRouter` inside `KeepebbleApplication.kt` and add its sub-menu route to `MainActivity.kt`.

---

## Keepebble Watchapp (`keepebble-app/`)

- **Fast startup & sync:** Starts `MSG_W2P_INIT` on launch while showing a 700ms clockwise line-art Keep lightbulb animation, verifies cache freshness with 32-bit FNV-1a digests, and receives packed binary batches (`MSG_P2W_ITEM_BATCH` / `MSG_P2W_LIST_META_BATCH`).
- **Rich UI & animations:** Color-matched header bar (`GColorYellow`, `GColorMayGreen`, `GColorCobaltBlue`, etc.), animated header sync lightbulb, strikethrough draw animation on checkoff, live-sync pop-in highlights, and a configurable **Kitty Intrusion** Easter egg.

### Watch Controls (Pebble Time 2 / `emery` & Classic Buttons)

| Input | Action |
| :--- | :--- |
| **Up / Down** or **Touch Drag** | Scroll checklist items smoothly (with flick momentum on touchscreens) |
| **Select** or **Touch Press-and-Hold** | Toggle item checkbox (single tap is ignored to prevent mistaps) |
| **`+ Add by voice`** or **Long-Press Select** | Dictate a new item via Pebble `DictationSession` (punctuation stripped automatically) |
| **Back** *(inside a list)* | Open **Your Lists** picker (single tap or **Select** switches lists; **Refresh** row at bottom) |
| **Back** *(on Your Lists)* | Close app |

---

## Clairvoyance Watchapp (`clairvoyance-app/`, UUID `a16c4032-9d5f-4b8c-9e70-3f0c5b9d4003`)

- **Skyrim HUD Compass:** Warm parchment-toned horizontal compass across `emery` (`200×228`) with smooth 30 FPS scrolling zoomed-in (`±35°`) cardinal ticks (`N`, `NE`, `E`, ...), accented `N`, always-on backlight while active, and clean Pebble sans-serif (`Gothic`) typography.
- **Distance-Scaled Landmarks:** Renders larger centered 64-color Skyrim icons (`26px–52px` depending on proximity) with strict ≤15% anti-overlap filtering. When a landmark passes within `±9°` of center, its imperial distance (`ft` / `mi`) appears **above** the compass and its wrapped multi-line name **underneath**.
- **Configurable Priority System & Google Maps Destination:** Ranks POI categories inside **RxDev Pebble Core** (`Food & Drink`, `Gas & Auto`, `Stores & Shopping`, etc.) with 360° sector distribution and automatic backfill at wide radii. Active Google Maps navigation displays exclusively as a crisp vector **"Destination"** Quest Marker (pinned at the edge when off-axis). Holding **Select** for 2 seconds on any centered location starts Google Maps navigation; holding **Select** for 2 seconds on **Destination** cancels navigation.
- **Google Maps Places + Dynamic Zoom & Speed Scaling:** Automatically adapts search range by travel speed (`Foot` 500 m, `Bike` 1.6 km, `Car` 4.8 km, `Highway` 12 km), runs parallel priority+general searches at wide zoom (`7.5 mi` / `36` POIs), and lets you manually zoom scale on the watch (`150 m – 12 km`). Supports free OpenStreetMap Overpass multi-mirror failover if no Google Maps API key is configured.
- **Smooth Damped Compass:** Double-EMA 30 FPS inertial damping eliminates wrist tremor jitter on `CompassService` (60 Hz fused + Android `GeomagneticField` true-north declination), with optional `Auto (Car)` (>15 mph phone sensor switch) and `Phone` heading modes.
- **Watch Controls:** **Up / Down** scales search distance out/in with smooth icon zoom animation; **Tap Select** smoothly pauses compass movement (`100% → 0% → 100%`) for 3 seconds so you can read items comfortably; **Hold Select (2s)** starts or cancels Google Maps navigation on the centered marker; **Back** exits.

---

## Building `keepebble-app` (`.pbw`)

### Option 1: Using Docker (easiest on Windows)
```powershell
cd keepebble-app
docker build -t keepebble-builder .
docker run --rm -v "${PWD}:/app" keepebble-builder pebble build
```
Output: `keepebble-app/build/app.pbw`

### Option 2: Native `pebble-tool` (WSL2 / Linux / macOS)
```bash
uv tool install pebble-tool --python 3.13
pebble sdk install latest
cd keepebble-app
pebble build
pebble install --emulator emery   # Preview in the Pebble Time 2 emulator
```

---

## Building `rxdev-pebble-core` (`.apk`)

### Run Unit Tests (`keep-core` & `PebbleCoreRouter`)
```powershell
cd rxdev-pebble-core
.\gradlew.bat :keep-core:test :app:testDebugUnitTest
```

### Build Debug & Release APKs
Open `rxdev-pebble-core/` in **Android Studio**, or build from the command line (or via the `keepebble-android-builder` Docker image):
```powershell
cd rxdev-pebble-core
.\gradlew.bat :app:assembleDebug :app:assembleRelease
```
Outputs:
- `rxdev-pebble-core/app/build/outputs/apk/debug/app-debug.apk`
- `rxdev-pebble-core/app/build/outputs/apk/release/app-release.apk`

---

## First-Time Setup on Phone & Watch

1. Install `app-release.apk` (or `app-debug.apk`) on your Android phone — it installs as **RxDev Pebble Core**.
2. Sideload `keepebble-app/build/app.pbw` onto your Pebble watch via the Core Devices Pebble app.
3. Open **RxDev Pebble Core**, tap **Keepebble**, enter your Google email, and tap **Sign in with Google** (or expand **Advanced: Paste Master Token** to supply an `aas_et/...` token manually).
4. Star your default list (**Shopping List** is auto-selected if present) and select which checklists appear on your watch.
5. Open **Keepebble** on your Pebble — your lists sync automatically.

---

## Releases & GitHub Self-Updates

**RxDev Pebble Core** automatically checks `Releases/manifest.json` on the public GitHub repository (`https://github.com/gcfrxbots/rxdev-pebble-core`) for newer versions of both itself (`.apk`) and hosted Pebble watchapps (`.pbw`):

- **In-app Updates (`CORE SYSTEM -> Software Updates`):**
  - Checks automatically on launch (6-hour cooldown) and every 12 hours in the background via `UpdateCheckWorker`.
  - Verifies every downloaded `.apk` and `.pbw` against its `sha256` checksum in `Releases/manifest.json` before prompting Android's package installer or handing the `.pbw` directly to the Pebble companion app.
- **Publishing a New Release:**
  1. Bump `versionCode` / `versionName` in `rxdev-pebble-core/app/build.gradle.kts` (and/or `version` in `keepebble-app/package.json`, `shutterbeam-app/package.json`, `clairvoyance-app/package.json`) and rebuild the release APK and `.pbw` files.
  2. Run `.\scripts\stage_releases.ps1` to copy `rxdev-pebble-core.apk`, `keepebble.pbw`, `shutterbeam.pbw`, and `clairvoyance.pbw` into `Releases/` and regenerate `Releases/manifest.json` with updated SHA-256 hashes.
  3. Commit and push `Releases/` to `main`.
