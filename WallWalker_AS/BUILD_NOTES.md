# WallWalker - build notes (v1.1)

See **README_FIRST.md** for how to open and build the Android Studio project. This file keeps the game-design notes.

## Switches at the top of `wallwalker.c` (section 1)
| Switch | Meaning |
|---|---|
| `WW_RESERVE_BANNER`, `WW_BANNER_DP` | **Now 0: the banner ad is removed** (no strip, no placeholder). Set `WW_RESERVE_BANNER` to 1 and `WW_SHOW_AD_PLACEHOLDER` to 1 to bring the reserved strip back. The shop still lists REMOVE ADS and the simulated FREE COINS video. |
| `WW_SHOW_AD_PLACEHOLDER` | Draws a dashed "AD SPACE" box in that strip. Set to 0 for release. |
| `WW_SIMULATE_ADS` | 1 = "watch video" buttons play a fake 3-second ad and then give the reward (for testing the flow). For real ads set 0 and fill in `Ads_ShowRewarded()`; when your SDK says the user earned the reward, call `Ads_Granted(reward)`. |
| `WW_SIMULATE_INTERSTITIAL` | 1 = fake full-screen ad every 3rd game. Real one goes in `Ads_AfterGame()`. |
| `WW_IAP_ENABLED` | 0 = shop shows "SOON" for Remove Ads / Premium Pack. Hook your billing in `Billing_Buy()`; on success set `g_save.noAds = 1` and `SaveStore()`. |
| `WW_HAPTICS_JNI` | 1 (now on by default) = real vibration on Android; the VIBRATE permission is already in AndroidManifest.xml. The JNI call checks for errors and switches itself off after the first failure. Untested on a real device. |
| `WW_SAFE_TOP_DP` | Extra top margin for status bar / camera notch. |

## Where to tune the game
* `SPECS[]` (section 3): size, time limit, attempts and how many keys / switches / portals / ice / spikes / moving walls / fake exits each difficulty gets. EASY is 14x14 (old game: 8x8), INSANE is 56x56.
* `THEMES[]`, `CHAR_PRICE[]`, `COL_PRICE[]`, `ACH[]`: world colours, shop prices, trophies.
* `EndlessSpec()` / `DailySpec()` (section 10): how Endless grows and what the Daily maze looks like.
* `HINT_COST` (25 coins), spike/fake-exit/clock time changes are in `RunMove()`.

## How the "never unwinnable" promise works
Every generated maze is run through a solver that explores every possible state (position + keys held + switch positions). A maze is only used if (1) it can be finished and (2) from every state you can reach, the exit can still be reached, so keys, doors, switches, one-way arrows and ice can never trap you. Anything that breaks this is removed during generation. The Daily maze uses a fixed seed, so it is identical for every player on the same date.

## What was and was not tested
Tested in a sandbox with a software stand-in for raylib (not part of this folder), under AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer: every screen, all modes and difficulties in portrait and landscape, odd screen sizes (including 0x0 and 1x1 during start-up), random play, the new pinch/wheel/button zoom, the background maze-builder thread, the Android lifecycle hook and the vibration code path (against fake JNI). No memory errors, no data races.
**Not** tested (no way to here): compiling the CMake/Gradle project with a real NDK, compiling against real raylib 5.5 headers, running on a real phone, hearing the audio, real vibration, real ad / billing SDKs. If sync or the first build shows an error, send the message - it is a quick fix.

## Changelog
* **v1.2 - landscape only, no banner, new icon.** The app is locked to landscape (`sensorLandscape` in AndroidManifest.xml, both landscape directions). The banner ad strip and its placeholder are gone, so the maze and menus use the full height. The launcher icon (adaptive + legacy + round), the Play Store icon and the in-game logo all use the new hooded-runner WallWalker picture. The desktop test window now opens in landscape.
* **v1.1 - crash hardening.** (1) MSAA is no longer requested on Android (some phones refuse to open the window with it). (2) The manifest now stops rotation from restarting the activity, and `main()` forgets stale GPU/audio handles if Android ever re-runs it. (3) Big mazes (and the next music loop) are now built on a background thread, so the app keeps answering Android during Hard / Insane / Endless loading instead of being killed as "not responding". (4) If the window cannot be created the game logs the reason and exits cleanly. (5) Progress notes `WW:` go to Logcat. (6) A per-frame particle leak in the hint line was removed.
* **v1.1 - music stops in the background for real.** raylib freezes the frame loop while the app is in the background, so the old per-frame check could never run. The music is now silenced from Android's own pause/stop/focus callbacks and progress is saved on pause. Needs `GetAndroidApp()` (raylib 5.5 has it; if your raylib lacks it the game still runs, only this hook is skipped).
* **v1.1 - zoom.** Pinch with two fingers to zoom, drag with two fingers to look around. Zoom all the way out to see the whole maze at every difficulty (fog still hides unexplored cells). + / - / target buttons on the right edge, an arrow at the edge of the view that points to your runner when you looked away (tap = jump back), a bigger runner with a pulsing ring when zoomed far out, and simplified, clearer markers for keys/exit/portals at small sizes (also much faster to draw). Moving makes the camera follow the runner again. The MAP button now zooms out smoothly. Desktop: mouse wheel and + / -.
* **Earlier changes**
* **Landscape controls were covering the maze.** The playable view now leaves room for the D-pad and the 4 round action buttons (and for the bottom row when Controls is set to Swipe-only), on both sides depending on D-pad Position. Portrait was already correct.
* **Map button.** Tap once to see the whole maze; tap again quickly (within about a third of a second) to snap back to where you're standing. A slow second tap is treated as a fresh "show the map" tap.
* **Music kept playing when the app was minimized.** The music now stops the instant the app loses focus (via raylib's `IsWindowFocused()`, which reflects Android's pause/resume state) and resumes on its own when you come back. This depends on your raylib build reporting focus changes on Android; if the music still doesn't stop on your device, tell me and I'll add a more direct fix.
* **Ad banner during gameplay.** The bottom banner strip is now only reserved on menu/shop/etc. screens. While you're actually in a maze (including paused/results), that strip is freed up and the maze gets the extra space instead.
* **Developer credit.** Settings screen now shows "Developer - Abhinav" under the version line, at the very bottom of the list.

## Not included (ideas for later)
An online leaderboard needs a small server - the Records screen is local for now. The UI font is ASCII-only, so translations would need a font with more glyphs.
