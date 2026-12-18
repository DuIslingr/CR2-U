# CR2-U v0.8.0

Fixes for phones (from the first Android reports), a game folder that can be shared with the other Chaos Rings ports,
a Vita save import that survives being cut short, and a long list of fixes from a full code review. Everything in
v0.7.0's - v0.7.5's notes still applies.

**Every fix is listed in [docs/FIXES_0.8.0.md](https://github.com/DuIslingr/CR2-U/blob/v0.8.0/docs/FIXES_0.8.0.md)**; below
is the short version.

## Bugs the original game has too

Checked against the original's code and fixed here, departing from it:

- **Random encounters** were weighted one roll off: an area's first kind of encounter came up a little too often and
  its last kind, often the rare one, a little too seldom. Each now comes up exactly as often as its weight says.
- **A damaged continue file** was loaded anyway. Continue now falls back to your save, and the file is kept.
- **Saves were written over unseen.** A save file that can't be read is now copied aside before anything replaces it.

## New

- **Android launcher icon:** the app shows the port's own icon (an adaptive icon, plus images for older Android
  versions) instead of Android's default robot (#11).
- **Esc asks first** (desktop): on the field and the title, Esc asks "Quit the game?" with No in focus. Before, it
  quit at once from any screen, even a menu. Everywhere else Esc is now the menus' Back.
- **One game folder for all the Chaos Rings ports:** CR2-U can share a game folder with CRO-U, CR1-U and CR3-U.
  - The shared Vita folder (`vita/PCSG00457/`) is kept for the other ports, and every port takes the same lock
    on it.
  - CR2-U's own files there carry `.cr2` in their names, and it only clears up its own.
  - It unpacks only CR2's Android bundles, into `android/.cr2.apks/`.
- **Vita save import:** an import cut short (the app closed, a crash) is finished or undone at the next start,
  and two windows can't import into the same profile at once.

## Fixed

- **Language:** story scenes and field messages now follow the Options' Language. Before, they stayed in English
  while battles and the tutorial used the chosen language (#12). A few menu labels are part of the game's own
  images and stay English in every language, as in the original release.
- **Field Speed:** above 1x the walk animation didn't speed up with the walking, so characters slid (#12).
- **Phones with a camera cutout or gesture bar:**
  - The cutscene window's black band floated above the bottom edge and stopped short of the sides. It now reaches
    the screen's edges (#13).
  - The menus' darkening now covers the whole screen too.
  - The text and buttons stay inside the safe area.
- **Battles:**
  - A pair's Defend now guards both characters; before, only the first had its damage halved.
  - Revival sopia and items can't be picked in a pair turn. Both characters are standing, and picking one spent
    the item or MP for nothing.
- **Saves:**
  - A save that exists but can't be read is no longer taken for no save and written over. It is kept, and copied
    aside before anything replaces it.
  - A continue file that doesn't load no longer stops the title's Continue or the game over's try again: they fall
    back to your save.
- **Setup:**
  - Files dropped into the game folder are installed under the setup's lock, so a launcher's setup running at the
    same time can't collide with them.
  - A setup cut short is recovered at the next start.
- **Field:** the character controller no longer slips through a wall after a ceiling hit; the camera quake and
  scripted scrolls behave as in the original.
- **Cutscenes:** a message set just as the last one ended is no longer dismissed with its voice cut.
- **Vulkan:** a frame the driver refuses no longer leaves FSR 3.1 or the next frame waiting forever. The stretched
  picture shown when an upscaler can't run stays steady.
- **Code review:** many smaller fixes from a full CodeRabbit review of the code, mostly bounds checks on game files
  and failure paths. All of them are in docs/FIXES_0.8.0.md.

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

- **Android, updating:** v0.8.0 installs over v0.7.5, v0.7.4, v0.7.3, v0.7.2, v0.7.1, v0.7.0 and v0.5.0, keeping your game files and saves.
- **No game data is included.** You need your own copy; the port reads it at run time.
- **Tested on:** Linux (played), Windows (under Wine). The macOS, Android and iOS builds are made
  by CI. Reports are welcome.
- **DLSS** isn't in these builds (NVIDIA's library can't ship with GPL code); you can build it
  yourself (docs/DEVELOPMENT.md, DLSS).
- Licence GPL-2.0-or-later (the macOS and iOS apps are GPL-3.0 because of MoltenVK). A fan
  preservation project, not affiliated with Square Enix or Media.Vision.
