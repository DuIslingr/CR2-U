# CR2-U v0.8.1

Fixes for the rest of the Android reports in #12 and #17, and the Options as pages with the cheats on their own.
Everything in v0.7.0's - v0.8.0's notes still applies ([v0.8.0's full fix list](https://github.com/DuIslingr/CR2-U/blob/v0.8.0/docs/FIXES_0.8.0.md)).

## New

- **Options as pages:** the Options (on the title, at camp and in battle) are now pages in the game's own style -
  Display, Graphics, Sound, Game and Cheats. The game's own settings are rows on them: Quality on Graphics, the BGM,
  Sound Effects and Voiceovers volumes on the game's bars on Sound, Language on Game, Lock Orientation on Display
  (phones). The arrows beside the page's name, L / R or Tab / Shift+Tab turn the pages, and the wheel or a swipe
  scrolls on across them. This replaces the game's single settings page.
- **Cheats page:** Field Speed and Battle Speed (2x to 5x) are now on the Cheats page with the cheats, instead of
  among the display settings where they were hard to find (#12).
- **Android Back asks first:** on the field and the title, Back asks "Quit the game?" with No in focus, as Esc does
  on the desktop. Before, it did nothing there and the game could only be left from the system (#17).

## Fixed

- **Cutscenes:** characters faded into their next motion over seconds instead of a fraction of one (the game's value
  was read in the wrong unit). At the start of the game Orlando slid through the forest in his standing pose
  instead of running, and in the sacrifice scene Marie stood with her arms straight out (#12). Every cutscene's
  motions now change as quickly as in the original.
- **Camp and save screens:** with one character in the party, their status card was cut off at the left edge of the
  screen; only a few numbers and the bars' ends showed. The card is now drawn whole, as in the original (#12).

## Downloads

| File | Platform |
|---|---|
| `CR2-U-windows-x64.zip` | Windows 10+ x64 (portable: saves in `user/` beside the program) |
| `CR2-U-macos-universal.zip` | macOS 11+ (Apple silicon and Intel) |
| `CR2-U-linux-x86_64.tar.gz` | Linux x86-64, the main download (portable: saves in `user/` beside the program) |
| `CR2-U-x86_64.AppImage` | Linux x86-64, the same as one file (saves in your profile folder) |
| `CR2-U-android.apk` | Android 7+ |
| `CR2-U-ios-unsigned.ipa` | iPhone and iPad, iOS 15+ (sideload it) |

## Getting started

1. Download the file for your system and unzip it.
2. Start `cr2view`. If it can't find your copy of the game, it asks you for one and sets it up.
3. Play.

- **Windows:** if SmartScreen warns about an unsigned program, choose *More info*, *Run anyway*.
- **macOS:** right-click `cr2view.app` and choose *Open* (it isn't signed).
- **Linux:** unpack the `.tar.gz` anywhere you can write to and run `cr2view`; or `chmod +x` the AppImage, then run it.
- **RecompLauncher:** add CR2-U in the launcher; its Easy Setup asks for your copy of the game.
- **Android:** install the APK and start it; the setup asks for your game files. Or copy them over
  USB into `Android/data/local.preservation.chaosrings2/files/`, in an `ios/`, `android/` or `vita/`
  folder.
- **iPhone and iPad:** sideload the `.ipa` (AltStore, Sideloadly or similar) and start it; the
  setup asks for your game files. Or copy them into *Chaos Rings II* in the Files app, in an
  `ios/`, `android/` or `vita/` folder.

The README's "What you need" section lists which releases of the game work and what each needs.

## Good to know

- **Android, updating:** v0.8.1 installs over v0.8.0, v0.7.5, v0.7.4, v0.7.3, v0.7.2, v0.7.1, v0.7.0 and v0.5.0, keeping your game files and saves.
- **No game data is included.** You need your own copy; the port reads it at run time.
- **Tested on:** Linux (played), Windows (under Wine). The macOS, Android and iOS builds are made
  by CI. Reports are welcome.
- **DLSS** isn't in these builds (NVIDIA's library can't ship with GPL code); you can build it
  yourself (docs/DEVELOPMENT.md, DLSS).
- Licence GPL-2.0-or-later (the macOS and iOS apps are GPL-3.0 because of MoltenVK). A fan
  preservation project, not affiliated with Square Enix or Media.Vision.
