# Keepebble (Pebble Time 2 / `emery`)

A standalone Google Keep checklist app for the **Pebble Time 2 (`emery`)** paired with a zero-server **Android Companion App** using `PebbleKitAndroid2`.

- **No external Python server** — authenticates and syncs directly from your Android phone to Google Keep using a clean Kotlin port of `gkeepapi` + `gpsoauth`.
- **Clean, fun Pebble-esque UI** — color-coded Keep header bar matching your note color, custom rounded checkboxes, green checkmarks + strikethrough on completed items, LRA haptics, and persistent offline caching on the watch.
- **Voice-to-text adding** — uses Pebble's native `DictationSession` (via the `+ Add by voice` row or **Long-Press Select** from anywhere).
- **Single-list instant launch + Multi-list support** — opens straight into your default list (auto-detects **Shopping List**), with a color-swatched **List Picker** via **Long-Press Up** or the `Switch list` row.

Note: This was built primarily using Gemini and Antigravity, with manual PebbleKitAndroid2 implementation to integrate the watch communication. All auth flows and GUI design were built manually. 

---

## Project Layout

```text
Keepebble/
├── docs/protocol.md          # Shared AppMessage UUID, keys, and opcodes
├── pebble-app/               # Pebble C watchapp targeting emery (Pebble Time 2)
│   ├── package.json
│   ├── wscript
│   ├── Dockerfile            # One-command reproducible Pebble SDK build on Windows/Mac/Linux
│   └── src/c/
└── keepebble-companion/        # Kotlin + Jetpack Compose Android companion app
    ├── keep-core/            # Pure Kotlin JVM module: gpsoauth + KeepSyncClient + unit tests
    └── app/                  # Android companion app (PebbleKitAndroid2 + Embedded WebView auth)
```

---

## Watch Controls (Pebble Time 2)

| Button | Action |
| :--- | :--- |
| **Up / Down** | Scroll items |
| **Select** (short press) | Toggle checkbox (optimistic instant update + haptic pulse + Keep sync) |
| **Select** (long press) | Voice-to-text (`DictationSession`) to add a new item |
| **Up** (long press) | Open multi-list picker (also available via the `Switch list` row) |
| **Down** (long press) | Force manual sync with Google Keep |
| **Back** | Close list picker / exit app |

---

## Building the Pebble Watchapp (`.pbw`)

### Option 1: Using Docker (easiest on Windows)
```powershell
cd pebble-app
docker build -t keepebble-builder .
docker run --rm -v "${PWD}:/app" keepebble-builder pebble build
```
Output: `pebble-app/build/pebble-app.pbw`

### Option 2: Native `pebble-tool` (WSL2 / Linux / macOS)
```bash
uv tool install pebble-tool --python 3.13
pebble sdk install latest
cd pebble-app
pebble build
pebble install --emulator emery   # Preview in the Pebble Time 2 emulator
```

---

## Building the Android Companion App (`.apk`)

### Run Keep Sync & Protocol Unit Tests (JVM, no Android SDK required)
```powershell
cd keepebble-companion
.\gradlew.bat :keep-core:test
```

### Build the Android Companion APK
Open `keepebble-companion/` in **Android Studio**, or from the command line (with `ANDROID_HOME` set):
```powershell
cd keepebble-companion
.\gradlew.bat :app:assembleDebug
```
Output: `keepebble-companion/app/build/outputs/apk/debug/app-debug.apk`

---

## First-Time Setup on Phone & Watch

1. Install `app-debug.apk` on your Android phone.
2. Sideload `pebble-app/build/pebble-app.pbw` onto your Pebble Time 2 via the Core Devices Pebble app.
3. Open **Keepebble** on your Android phone, enter your Google email, and tap **Sign in with Google** (or expand **Advanced: Paste Master Token** if you prefer supplying an `aas_et/...` token manually).
4. Star your default list (**Shopping List** is auto-selected if present) and check any additional lists you want available in the watch picker.
5. Open **Keepebble** on your Pebble Time 2 — your list syncs automatically!
