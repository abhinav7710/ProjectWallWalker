# WallWalker - Android Studio project

## Open it (3 steps)
1. Android Studio -> **File > Open** -> choose this folder (the one that contains `settings.gradle`).
2. Wait. Gradle syncs by itself. The **first** sync needs internet: it downloads Gradle, the Android build tools, the NDK + CMake
   (Android Studio asks to install them - click Accept/Install) and raylib 5.5's source (about 10 MB, done by CMake).
3. Plug in your phone (USB debugging on) or start an emulator and press the green **Run** button.

Needs: Android Studio (any recent version), JDK 17+ (the one bundled with Android Studio is fine).

## Where things are
| Path | What |
|---|---|
| `app/src/main/cpp/wallwalker.c` | the whole game (one C file) |
| `app/src/main/cpp/CMakeLists.txt` | builds raylib + the game into `libwallwalker.so` |
| `app/src/main/assets/` | `font.ttf`, `font-OFL.txt` (keep it), `logo.png` |
| `app/src/main/res/mipmap-*` | launcher icons |
| `app/src/main/AndroidManifest.xml` | permissions, rotation, fullscreen |
| `app/build.gradle` | package id, version, ABIs, target SDK 36 |
| `store/` | 512 px Play Store icon + 1024 px master icon (new hooded-runner picture) |

The game is landscape-only and has no banner ad. To allow portrait again, change `android:screenOrientation` in `AndroidManifest.xml` to `fullUser`.

## Before you publish on Google Play
* Change `applicationId` / `namespace` in `app/build.gradle` (now `com.abhinav.wallwalker`). It can never be changed after the first upload.
* Raise `versionCode` for every upload.
* Build > Generate Signed App Bundle (.aab). `targetSdk` is already 36 (Play's rule from 31 Aug 2026).

## Faster builds
In `app/build.gradle` change the abiFilters line to just `'arm64-v8a'` (all modern phones). Keep `x86_64` only if you use the PC emulator.

## Offline build
Copy raylib's source so that `app/src/main/cpp/raylib/src/raylib.h` exists. Then nothing is downloaded.

## If it still crashes
Run from Android Studio and open **Logcat**, filter by `WW:`. The game prints its progress there
(`WW: window open`, `WW: assets loaded`, `WW: building maze`, ...). The last `WW:` line before the crash, plus the red
lines under it, tell exactly where it died. Send me those lines.

## Desktop build (for quick testing on a PC)
    cd app/src/main/cpp
    Windows: gcc wallwalker.c -o wallwalker.exe -lraylib -lopengl32 -lgdi32 -lwinmm -lm
    Linux:   gcc wallwalker.c -o wallwalker -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
    macOS:   clang wallwalker.c -o wallwalker -lraylib -framework OpenGL -framework Cocoa -framework IOKit -framework CoreVideo -lm
Copy `font.ttf` and `logo.png` from `app/src/main/assets/` next to the exe. Keys: arrows/WASD move, ESC pause, mouse wheel or + / - zoom.
