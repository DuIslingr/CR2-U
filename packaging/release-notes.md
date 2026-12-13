# CR2-U v0.7.5

CR2-U can now be installed and started from RecompLauncher, and the desktop builds are portable. Everything in
v0.7.0's - v0.7.4's notes still applies.

## New

- **RecompLauncher:** CR2-U is on [RecompLauncher](https://recomplauncher.com/game/cr2-u). Started from it, the port
  keeps your copy of the game, saves, settings and log in the launcher's folder for the game, and the launcher's Easy
  Setup prepares your copy with no window open. Each desktop download carries the `recomplauncher.json` it reads.
- **Portable:** saves, `settings.ini` and the log now go in `user/` beside the program, so the Windows `.zip` and the
  Linux `.tar.gz` keep everything in their own folder. Where that folder can't be written (the AppImage, a system-wide
  install, an `.app` in `/Applications`) they go in the per-user folder as before. Phones keep their app folders.
  - **Updating:** the first portable start copies (never moves) the saves and settings of an earlier install from the
    per-user folder, so nothing is lost.
  - `--portable`, `--per-user` and `--user-dir <folder>` choose the place yourself.
- **Command line:** `cr2view --help` lists the player's flags.
  - `--windowed`, `--fullscreen`, `--borderless`, `--width` and `--height` set the window.
  - The main settings have flags of their own (`--renderer`, `--fps`, `--resolution`, `--upscaler`, ...), and
    `--set <key>=<value>` sets any `settings.ini` setting. They hold for that run, and are saved only if you change
    them in Options.
  - For launchers, `--prepare --game=<copy>` runs the first start's setup without a window. Its exit codes are 0 (set
    up), 1 (setup failed), 2 (bad arguments) and 3 (cancelled).
- **Quit Game** (desktop): the last row of *Display & Graphics*. It asks first, in the game's own Yes / No window.
- **F11 / Alt+Enter** switch windowed and fullscreen for this session only. The next start opens as *Display* says.
- **SDL 3.5.0** on every platform (Windows already had it): the Flydigi Vader 4 Pro is now found as a controller on
  Linux, macOS and Android too (CRO-U #4).

## Fixed

- **Window at start** (desktop): no plain window shows before the fullscreen one. The window opens straight in the
  display mode you chose (CRO-U #13).
- **Window title:** a game run's window is "Chaos Rings II", not the viewer's title with its frame rate (seen in the
  Steam Deck's Desktop Mode).
- **Texture Filtering's Sharp:**
  - On Vulkan, the title's art and the menus went blocky. Sharp now applies only to the world's textures, and the
    menus, title and HUD stay smooth.
  - On OpenGL, Sharp did nothing at all; it now works.
- **Setup:**
  - Clearing a cut-short setup's leftovers could follow a link and delete files outside the game folder. A link is now
    removed itself, never followed.
  - A broken or too-short `.zip` given to the setup crashed it. It now says the file isn't the game.

### Thanks to Xarishark

[Xarishark](https://github.com/Xarishark) (Zacharias Xenakis) wrote CR2-U's RecompLauncher support (DuIslingr/CR2-U#6):
the launcher's data folder, `--game`, `--prepare` and `recomplauncher.json`.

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

- **Android, updating:** v0.7.5 installs over v0.7.4, v0.7.3, v0.7.2, v0.7.1, v0.7.0 and v0.5.0, keeping your game files and saves.
- **No game data is included.** You need your own copy; the port reads it at run time.
- **Tested on:** Linux (played), Windows (under Wine). The macOS, Android and iOS builds are made
  by CI. Reports are welcome.
- **DLSS** isn't in these builds (NVIDIA's library can't ship with GPL code); you can build it
  yourself (docs/DEVELOPMENT.md, DLSS).
- Licence GPL-2.0-or-later (the macOS and iOS apps are GPL-3.0 because of MoltenVK). A fan
  preservation project, not affiliated with Square Enix or Media.Vision.
