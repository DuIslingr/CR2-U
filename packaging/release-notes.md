# CR2-U v0.8.3

Saves from the iPhone / iPad game, save import on Android, and two display fixes.
Everything in v0.7.0's - v0.8.1's notes still applies.

## New

- **Saves from the iPhone / iPad game:** **Import Vita/iOS Saves**, on the Options' Game page from the title, now takes the iOS game's own
  save files (`system.dat`, `game.dat`, `cont.dat`) as well as the Vita's. Your current saves are backed up first.
  [docs/VITA_SAVES.md](https://github.com/DuIslingr/CR2-U/blob/platforms/docs/VITA_SAVES.md#ios-saves) says which
  files to copy.
- **Importing saves on Android:** Android can't pick a folder here, so the import now asks for a `.zip`, `.7z`
  or `.rar` of your save folder (the button says *Choose Archive*). The Android
  file picker hasn't been tried on a real phone yet; reports are welcome.
- **FSR 4 is included:** the Linux and Windows downloads now come with AMD's FSR 4.1.2 files, so an AMD RX 6000
  or later can use it straight away: **Options > Graphics > Upscaler > FSR 4**. The Windows driver file it used to
  need is now optional. It is tested on Linux with an RX 7900 XTX.
- **FSR 4 on the RX 9000 series, on Linux:** the game now turns on what these cards need and includes the fix for
  their shaders. It hasn't been tried in this game on one of these cards yet; reports are welcome.

## Fixed

- **After an Advent in battle, the status windows come back.** In the battle that teaches you Advents (the first
  Gale Roar, in the snow area) they stayed hidden, and so did the result window, which waited unseen for a tap: it
  looked like a load of two or three minutes (#12).
- **Text during cinematics:** on phones with gesture areas at the top and bottom, the text band was taller than the
  original's. It is a fifth of the screen's height again (#13).
- **Imported settings are kept:** closing the Options after an import no longer writes the old settings over them.
- The import row's button says what it does, and its result box has a whole OK button.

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

- **Android, updating:** v0.8.3 installs over v0.8.1, v0.8.0, v0.7.5, v0.7.4, v0.7.3, v0.7.2, v0.7.1, v0.7.0 and v0.5.0, keeping your game files and saves.
- **No game data is included.** You need your own copy; the port reads it at run time.
- **Tested on:** Linux (played), Windows (under Wine). The macOS, Android and iOS builds are made
  by CI. Reports are welcome.
- **DLSS** isn't in these builds (NVIDIA's library can't ship with GPL code); you can build it
  yourself (docs/DEVELOPMENT.md, DLSS).
- Licence GPL-2.0-or-later (the macOS and iOS apps are GPL-3.0 because of MoltenVK). A fan
  preservation project, not affiliated with Square Enix or Media.Vision.
