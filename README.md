# CR2-U

**Chaos Rings II, running natively on PC, Mac and phones - played from your own copy of the game.**

<a href="https://recomplauncher.com/game/cr2-u"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

CR2-U plays *Chaos Rings II* (Square Enix / Media.Vision, 2012) from the title screen to the staff roll on Windows, macOS,
Linux, Android and iOS, from your own copy of the Android, iPad or Vita release: no emulator, at any resolution and frame
rate, with a controller, keyboard, mouse or touch. On top of the original it adds upscalers (FSR 3.1, FSR 4, MetalFX),
HD texture and model replacements, faster field and battle speeds, cheats, fan translations, its own text in nine
languages, and Vita and iOS save import - the complete list is in [docs/FEATURES.md](docs/FEATURES.md).

> **No game files are included.** The repository and the downloads hold none of the game's art, audio, text, scripts or
> code, nor anything generated from them; you need your own copy of the game. The source does contain facts read from the
> original (file names, flag numbers, screen positions, formula constants, tables the `tools/gen_*.py` scripts extract)
> where the engine needs them.

> **Made with AI.** CR2-U was made almost entirely with AI - Claude (Anthropic), through Claude Code - directed, tested
> and reviewed by a human.

## Contents

- [Project status](#project-status)
- [What you need](#what-you-need)
- [Getting started](#getting-started)
- [Settings](#settings)
- [Controls](#controls)
- [Gameplay options](#gameplay-options)
- [Languages and fan translations](#languages-and-fan-translations)
- [HD textures](#hd-textures)
- [HD models](#hd-models)
- [Saves](#saves)
- [Where things are stored](#where-things-are-stored)
- [Troubleshooting](#troubleshooting)
- [Reporting a problem](#reporting-a-problem)
- [For developers](#for-developers)
- [Legal](#legal) · [License](#license) · [Credits](#credits)

## Project status

| | Status |
|---|---|
| Linux (x86-64) | Played through. The main platform. |
| Windows 10+ (x64) | Tested under Wine. |
| macOS 11+ (Apple silicon and Intel) | Built by CI; not tried on a real Mac yet. |
| Android 7+ | Built by CI; players run it (their reports have been fixed), not yet tried by us on real hardware. |
| iPhone and iPad (iOS 15+) | Built by CI as an unsigned `.ipa` to sideload; not yet tried on a device. |
| Android 2.1.2, iPad 2.1.0, Vita (PCSG00498, and the Prequel Trilogy PCSG00457) | Supported - any one of them is the whole game. iPhone copies aren't supported yet. |
| Story | Plays from the title screen to the staff roll. |
| Downloads | On the [releases page](https://github.com/DuIslingr/CR2-U/releases/latest). |
| New and lightly tested | Portable saves (`user/` beside the program), the command-line flags, RecompLauncher's setup step. |

## What you need

- **A PC** with Vulkan 1.3 or OpenGL 3.3 (Windows 10+, macOS 11+, Linux x86-64), or **a phone**: Android 7 or later,
  iOS 15 or later.
- **Your own copy of the game**, from one of these releases:

| Release | What to give the port |
|---|---|
| **Android** 2.1.2 | the APK and its `main.212.com.square_enix.chaosrings2gp.obb` - or the `.xapk` (it holds both), or an `.apks` with the OBB |
| **iPad** 2.1.0 | the `.ipa` (or its unpacked `.app`). iPhone copies aren't supported yet. |
| **PlayStation Vita** (PCSG00498) | the installed game (Vita3K's folder, or the `PCSG00498` folder), or a NoNpDrm dump - a folder or a `.zip` / `.rar` / `.7z` / `.vpk`. The Prequel Trilogy (PCSG00457) works too. |

Any one release is enough. With several in the game folder, the port uses the first of `vita/`, `android/`, `ios/`;
`--data <folder, archive or OBB>` (or `CR2_DATA`) picks another, or a copy elsewhere.

## Getting started

1. **Download** the file for your system from the [releases page](https://github.com/DuIslingr/CR2-U/releases) and unzip it.
2. **Start `cr2view`.**
3. **If it doesn't find a copy of the game, it asks for one:** pick the file or folder, and the port copies what it needs
   into its game folder (or the per-user folder if that can't be written). You can delete or move the original afterwards.
   A Vita dump is decrypted during setup, keeping only Chaos Rings II's files.
4. **Play.**

- **Windows:** if SmartScreen warns about an unsigned program, choose *More info*, *Run anyway*.
- **macOS:** right-click `cr2view.app` and choose *Open* (it isn't signed).
- **Linux:** the `.tar.gz` is the main download: unpack it anywhere you can write to and run `cr2view` (portable: its
  saves stay in its folder). The AppImage is there too (`chmod +x` it and run it); it keeps its saves in your per-user folder.
- **Android:** install the APK. On first start it offers the same setup: pick the APK and OBB (or the `.xapk`, or the
  `.apks` and OBB), the `.ipa` or a Vita archive. Folders can't be picked on Android; copy them over USB instead (below).
- **iPhone and iPad:** the download's `.ipa` is unsigned: sideload it with AltStore, Sideloadly or the like (they sign it
  with your Apple ID). Put your copy into the app's folder in the Files app (*On My iPhone / iPad > Chaos Rings II*, or
  Finder's Files tab with the device connected): `ios/` (the `.app`, or the `.ipa` itself - unpacked when the game
  starts), `android/` or `vita/`. It runs at the display's rate (120 Hz on ProMotion screens) and keeps the menus clear of
  the camera's notch.

### Putting your copy in by hand

You can also copy your game into the **game folder** yourself; the port finds it on the next start. The game folder is the
folder holding `cr2view` (or `cr2view.exe`, `cr2view.app`, the AppImage). On Android it is
`Android/data/local.preservation.chaosrings2/files/`, reached over USB.

```
<game folder>/
├── android/      the 2.1.2 APK and main.212.com.square_enix.chaosrings2gp.obb (or the .xapk, or the .apks and OBB)
├── ios/          the iPad 2.1.0 .ipa, or its app (ChaosRings2enHD.app, or Payload/ChaosRings2enHD.app as unzipped)
├── vita/         PCSG00498/ as installed (eboot.bin, sce_sys/, CR2/) - or a NoNpDrm dump as dumped
├── font/         optional: your own fonts (.ttf, .otf, .ttc) over the game's
├── translation/  optional: a fan translation of the game's text
├── fsr4/         optional: AMD's FSR 4 files
├── textures/     optional: export/ and hd/ for HD textures
└── models/       optional: export/ and hd/ for HD models
```

- A release can sit one or two folders down, as it was unpacked; folder names below `ios/`, `android/` and `vita/` don't
  matter.
- A still-encrypted Vita dump in `vita/` (its `app/`, and `addcont/` for the Prequel Trilogy) is decrypted on the next
  start, on a phone too, once there is room for the decrypted copy. Delete the dump afterwards.
- An `.xapk`, an `.apks` or a `.zip` of the APK and OBB in `android/` is unpacked once on the next start into
  `android/.cr2.apks/`, a hidden folder (about **1 GB** of free space for the OBB; that start takes a while, with a
  progress window). Later starts reuse it; the bundle itself can be deleted afterwards. An `android/unpacked/` an
  earlier version made is no longer read (another port may use that name): the bundle is unpacked again.
- An `.ipa` in `ios/` is unpacked once on the next start into its `ChaosRings2enHD.app` there (with a progress window);
  the `.ipa` can be deleted afterwards.
- **Fonts:** a font in `font/` takes the game's font's place (one without Japanese / Chinese / Korean characters), or goes
  before the system's for the characters it lacks (one with them; a "bold" one first). Empty, the game's own font is
  used. `--font`, `CR2_FONT` and `CR2_FONT_FALLBACK` come first; `font/README.txt` has the details.
- The release downloads already contain these folders, each with a `README.txt` saying what goes in it.
- Older layouts still work: `ipad/`, `PCSG00498/`, `CR2/`, `ChaosRings2enHD.app/`, `Payload/` or `data/` straight in the
  game folder.

## Settings

**Options** (on the title, in the camp and in battle) has pages in the game's own style - **Display**, **Graphics**
(two pages), **Sound**, **Game** and **Cheats** (three pages) - up to five rows each, with the page's name at the top
between two arrows. They replace the game's single Options page: its settings (the volumes, Language, the graphics
quality, Lock Orientation) are rows on these pages, each in its section, and the volumes keep the game's bars. The
arrows, L / R (Page Up / Page Down) or Tab / Shift+Tab cycle through the pages, round from the last to the first. The
mouse wheel or a swipe scrolls the rows, on from a page's last row to the next page. CR2-U's settings are saved in
`settings.ini` (the game's own in its system data); every one can also be given on the
[command line](#where-things-are-stored).

**Display**

| Setting | Choices |
|---|---|
| Display | Window, Fullscreen, Borderless (desktop) |
| Resolution | the output size, up to 3840 x 2160 (Window: the window's own) |
| Camera Cutout | Avoid or Ignore the camera's notch (phones) |
| Lock Orientation | keep the current landscape direction (phones; the game's own setting) |
| VSync | On / Off |
| Frame Rate | 30, 60, 120, 144, 165, 240 or Unlimited. The game runs at 20 updates a second; the port draws the frames in between. |
| Renderer | Vulkan (default) or OpenGL; takes effect on the next start |

**Graphics**

| Setting | Choices |
|---|---|
| Quality | the game's own graphics quality (its three levels) |
| Upscaler | Off, FSR 3.1, FSR 4, DLSS (your own build), MetalFX (Apple). The scene renders smaller and is upscaled; menus stay sharp. One your system can't run says "(n/a)" with the reason. |
| Upscale Mode | Native AA, Quality, Balanced, Performance, Ultra Performance |
| Sharpness | FSR's sharpening strength |
| Anti-aliasing | Off or MSAA 2x / 4x / 8x (off while an upscaler is on) |
| Anisotropic Filtering | Off, 2x, 4x, 8x or 16x (as far as the GPU goes): textures stay sharp at an angle |
| Texture Filtering | Smooth or Sharp texels |
| HD Textures, HD Models | your own [replacement textures](#hd-textures) and [models](#hd-models) |
| Smooth Models | rounds out every 3D model (4x or 9x triangles), keeping hard edges |

**Sound** - the game's own BGM, Sound Effects and Voiceovers volumes, on its bars (Left / Right: 5% a step).

**Game**

| Setting | Choices |
|---|---|
| Language | the game's own: the story's text and voices, its menus (and a [fan translation](#languages-and-fan-translations)) |
| Menu Language | Auto (the default: the game's Language), English, or one of the [eight translations](#languages-and-fan-translations) of CR2-U's own text |
| Swap ○ and × | which controller button confirms |
| Import Vita/iOS Saves | on the title screen: see [Saves](#saves) |
| Defaults | every setting here back to its default (the cheats and the menu language as they are) |
| Quit Game | closes the game, after asking (desktop) |

**FSR 4** (AMD RX 6000 or later, on Linux and Windows) needs AMD's own files, which can't be included. Put these in `fsr4/`
in the game folder (its `README.txt` has the links):

- `amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll` from AMD's
  [FSR SDK 2.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.4.0) (`Kits/FidelityFX/signedbin/`)
- `amdvkffx64.dll` from the AMD Software: Adrenalin Edition 26.10.1 (or later) driver package
- on Linux also `libffx_vk_linux.so` from [ffx-vk-linux](https://github.com/DuIslingr/ffx-vk-linux), which runs AMD's DLLs
  natively, without Wine

Without them the option shows "(n/a)" with the reason, and FSR 3.1 is used. `CR2_FSR4_DIR` points elsewhere.

**DLSS** isn't in the release builds: NVIDIA's library can't ship with GPL code. You can build it yourself (see
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md#dlss)).

## Controls

The original iPad and Android releases are touch only, so **the mouse or a finger works everywhere**: buttons, lists,
volume bars, balloons and the touch actions' drags and taps. On the field, drag to walk (drag further to run) and tap a
balloon or mark to act.

**Controller** - a controller plays as the Vita does. Buttons are by position: on an Xbox pad ○ is B, × is A, △ is Y and □
is X. ○ confirms, as on the Vita; to confirm with the bottom button instead, turn on **Swap ○ and ×**.

| Button | Field | Menus, battles, messages |
|---|---|---|
| Left stick / D-pad | walk (push the stick fully to run) | move the cursor (holding repeats) |
| ○ | talk, use the touch action in reach | confirm, turn the page |
| × | - | back, cancel; No in a question |
| □ (hold) | - | fast-forward messages and the staff roll |
| △ | open / close the field tab (Camp, Map, Save) - the port's addition, as the Vita uses touch for it | - |
| L / R | - | switch the list: item category, equipment's character, shop's character. A list without a switch pages instead. |
| START | - | "Please Touch" on the title |

How the cursors move, as on the Vita:

- **Battle:** Up / Down step through the commands and through the targets.
- **Camp:** Up / Down step through Items, Equipment, Sopia and Options, skipping greyed ones.
- **Shop equipment:** L / R change the character, Left / Right change the kind (weapons, armour, accessories).
- **Yes / No questions:** Yes is selected first; Up / Down move to the other, ○ answers, × is No. Quantities use
  Left / Right.
- **Pub board:** the d-pad moves over the posters and Check.

These cursors are highlighted once you've moved them with a key or button (touch shows none). Full details, with the
original's code references: [docs/CONTROLS.md](docs/CONTROLS.md).

**Keyboard**

| Key | Action |
|---|---|
| Arrow keys / W A S D | run on the field (hold Shift to walk); move the cursor in menus |
| Return | talk, turn a page, confirm |
| Backspace (Android: Back) | back, cancel |
| F11 or Alt+Enter | windowed / fullscreen for this session (the fullscreen kind last chosen in Display, borderless at first); the next start opens as Display says; desktop only |
| Page Up / Page Down | as L / R |
| Y / N | answer a question |
| Tab | the field tab (Camp, Map, Save); the Options' next page (Shift+Tab: the one before) |
| C | Camp |
| F (hold) | fast-forward messages, skip a cutscene |
| 1 / 2 | the party's two slots (organizing the party in town) |
| Space | pause |
| F1 / F2 | cycle output resolution / upscaler mode |
| Esc (Android: Back) | back in a menu; on the field or the title, asks "Quit the game?" (No in focus) |

## Gameplay options

**Cheats** - the Options' last pages (from the first: L, or the left arrow). The port's own, not the original's:

- **Field Speed** - walking the field 2 to 5 times as fast; its scenes, talk and menus stay as they are.
- **Battle Speed** - the battles 2 to 5 times as fast.
- Infinite HP, Infinite MP, One-Hit Kills, Full Break Gauge, Full Charge Gauge, Always First Strike, No Random Battles
  (the story's battles still come), EXP Multiplier and SP Multiplier (2x, 3x, 5x or 10x), Max Oz.
- **All Off** turns every cheat off and the speeds back to normal.

They are saved with the settings.

## Languages and fan translations

**Menu Language** sets the language of CR2-U's own text - its settings, the first start's setup, the Vita
save import - in English, German, Spanish, French, Japanese, Korean, Russian and Chinese (Simplified and Traditional).
Auto (the default) follows the game's Language.

**Fan translation:** a translation of the game's text, in `translation/` in the game folder (or `user/`, or the per-user
folder). It doesn't replace anything: it is a language of its own after the game's, e.g. "Русский" in Options >
Language, and English stays.

- It is the game's files it changed, as they are in the archive: `message/*.dat` (and `data/*.dat`) with the translation
  in English's place, and any art it redrew, `images/*.img`. Put them in a folder named by the language,
  `translation/ru/`; any folders inside it are fine.
- Or drop the `.zip`, `.rar` or `.7z` they come in into `translation/`: it is unpacked into its own folder on the next
  start.
- A file the translation doesn't have is the game's own (English). `--translation <folder>` or `CR_TRANSLATION` picks one
  elsewhere; `--fan-text` starts in it.

## HD textures

Upscale the game's textures yourself, from your own copy:

1. `cr2view --export-textures` writes every picture the game draws to `textures/export/` as ordinary upright PNGs.
2. Upscale them into `textures/hd/` with the same file names. `python3 tools/hd_textures.py <game folder>` does it with
   waifu2x and Real-ESRGAN (needs Python 3, NumPy and Pillow; `--help` for options), or use any upscaler or image editor.
3. Start the game. With `textures/hd/` present, HD Textures switches on by itself.

Keep each picture's proportions and orientation (one scale both ways, at least the original size, at most 8192 a side). A
replacement that doesn't fit is skipped and the log says why. One `textures/hd/` can hold replacements for every release.
`--no-hd-textures` runs without them.

## HD models

1. `cr2view --export-models` writes every model to `models/export/` as glTF (`.glb`) with its skeleton, textures and
   animations. Blender imports them directly.
2. Edit it, keeping the armature (bones named `node_<n>...`) and material names (`cr_mat_<n>...`). New textures can be
   packed into the `.glb`.
3. Export as glTF to `models/hd/<model>.glb` (for example `c001.glb` for Darwin) and turn on HD Models in Display &
   Graphics. It's used from the next scene.

The game plays its own animations; the ones in the file are for preview. `cr2tool gltfcheck` checks a round trip.

Exported textures and models are made from the game's art: keep them, and anything made from them, for personal use.

## Saves

CR2-U's save is `save1.txt`, with the continue data in `cont.txt`, in the [user folder](#where-things-are-stored).

**Vita and iOS saves:** on the title screen, open Options, then its Game page, and choose **Import Vita/iOS Saves** (or press
**I** in the options). Pick the folder of your decrypted Vita saves or your iOS saves - on Android, which can't pick
folders, a `.zip`, `.7z` or `.rar` of that folder. Existing saves are backed up first. Details:
[docs/VITA_SAVES.md](docs/VITA_SAVES.md). The game's own save format can also be read and written: `--game-save game.dat`,
`cr2tool save-import` / `save-export`.

## Where things are stored

The port is **portable**: saves, `settings.ini` and the log go into **`user/`** beside `cr2view` (beside `cr2view.app` on a
Mac), so deleting the game folder removes them too. The Windows `.zip` and the Linux `.tar.gz` work this way wherever they
are unpacked. Where that folder can't be written (the AppImage, a system-wide install, an `.app` in `/Applications`) they
go to your per-user folder:

| System | Per-user folder |
|---|---|
| Linux | `~/.local/share/DuIslingr/CR2-U/` |
| Windows | `%APPDATA%\DuIslingr\CR2-U\` |
| macOS | `~/Library/Application Support/DuIslingr/CR2-U/` |

Phones keep them in the app's own folder. The first portable start **copies** (never moves) the saves and settings of an
earlier install from the per-user folder, so nothing is lost; a copy of the game the earlier setup put there is still found
there.

The folder holds the save (`save1.txt`), the continue data (`cont.txt`), `settings.ini`, the log (`cr2view.log`, and
`cr2view.prev.log` from the start before) and, with Vulkan, `vulkan-pipelines.bin` (a shader cache that makes later starts
quicker; safe to delete). Your copy of the game and the optional folders are in the game folder - see
[Putting your copy in by hand](#putting-your-copy-in-by-hand).

**RecompLauncher:** started from it, the port keeps everything in the game's `recompdata` folder (`RECOMPLAUNCHER_DATA`)
instead: the user folder's files and the game folder's (your copy, `font/`, `translation/`, `textures/`, `models/`), the
shader cache in its `cache/`.

**Command line** (`cr2view --help` lists everything): `--portable`, `--per-user` and `--user-dir <folder>` (where your
files go); `--windowed`, `--fullscreen`, `--borderless`, `--width`, `--height`; flags for the main settings (`--renderer`, `--fps`,
`--resolution`, `--upscaler`, `--field-speed`, ...), and `--set <key>=<value>` for any `settings.ini` setting, for that run - saved only if you change it in Options;
`--data <copy>` or `--game <copy>` to play from a copy elsewhere; and for launchers `--prepare --game=<copy>`, the first
start's setup without a window, printing `progress` lines, with the exit code 0 (set up, or already), 1 (setup failed),
2 (bad arguments: no copy given, the path missing, or a file or folder that isn't the game) or 3 (cancelled).

## Troubleshooting

- **"No copy found":** the port lists every place it looked. Check the folder names above, or give the copy with `--data`.
- **Vulkan won't start:** the port falls back to OpenGL by itself; `--renderer opengl` forces it.
- **Menus or pictures look wrong with HD textures:** try with HD Textures off (Options > Graphics, or `--no-hd-textures`).
  The log names any replacement it skipped.
- **Android, updating from an older version:** releases before v0.5.0 were each signed with a different key. Uninstall the
  old version once first. This deletes the game files and saves you copied in, so keep a copy of them. From v0.5.0 on,
  each release installs over the last.

## Reporting a problem

Open an [issue](https://github.com/DuIslingr/CR2-U/issues) and say what you did, what you expected and what happened. Say
which copy of the game you use (Android, iPad or Vita) and your system - OS, GPU and driver. On a PC, attach `cr2view.log`
from the [user folder](#where-things-are-stored) (`cr2view.prev.log` is the start before it), and if it helps, your
`save1.txt` from just before.

**Never attach game files** or your copy of the game.

## For developers

CR2-U is a from-scratch C++17 / SDL3 engine, written by reverse-engineering the Android release (whose library keeps its
function names) and checked against the iPad and Vita releases and reference playthroughs. Building it needs a C++17
compiler, CMake and Ninja; the platform tables, build options, the documents in [docs/](docs/) and the
reverse-engineering setup are in **[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)**.

## Legal

CR2-U is a fan preservation project. It is not affiliated with, endorsed or sponsored by Square Enix or Media.Vision.
*Chaos Rings II* and all related names, characters and game content are theirs. This repository contains no game assets;
you supply the game yourself.

## License

CR2-U is under the GPL-2.0-or-later ([LICENSE](LICENSE)). The macOS app is GPL-3.0, because of the bundled MoltenVK.
Bundled libraries keep their own licences - see [THIRD_PARTY.md](THIRD_PARTY.md).

## Credits

CR2-U stands on a lot of other people's work.

**The base**

- **[CR1:U](https://github.com/DuIslingr/CR1-U)** and **[CRO-U](https://github.com/DuIslingr/CRO-U)** - the ports of the
  first Chaos Rings games it follows. CR2-U has its own engine, because Chaos Rings II runs on Media.Vision's MVGL library
  with compiled Squirrel scripts.

**Contributors**

- **Xarishark** (Zacharias Xenakis) - RecompLauncher support.
- Problems reported by **metastigma**, **asbel12**, **Malice27** and **Bhbapalu**.

**Code used or ported** (licences in [THIRD_PARTY.md](THIRD_PARTY.md))

- **Squirrel 2.2.4** by Alberto Demichelis - the version the game embeds, which runs its compiled scripts.
- **SDL 3**, **zlib**, **libarchive** and **FreeType** - windows and input, unpacking, reading Vita dumps' archives, text.
- **AMD FidelityFX SDK** - FSR 3.1's passes and FSR 4's API headers; **[ffx-vk-linux](https://github.com/DuIslingr/ffx-vk-linux)**
  loads AMD's FSR 4 on Linux.
- **Vita3K**'s `packages/sce_utils.cpp` - the setup's SELF decryption follows it.
- **stb_vorbis**, **stb_image** and **stb_image_write** by Sean Barrett; **cgltf** by Johannes Kuhlmann.
- **FAAD2** (Nero AG), **LibAtrac9** by Alex Barney and **vgmstream**'s HE-VAG table - the iPad's, the Vita's music and
  sound effects.
- **MoltenVK** and the **Vulkan loader** - carried by the macOS app.

**Studied** (nothing of theirs is included)

- The game's Android, iPad and Vita releases, read in the developers' own copies - decompilations made from them stay
  local (`re/`, never committed).
- Reference playthrough videos, for timing and staging.

**Tools** - **[Ghidra](https://ghidra-sre.org/)** (the reverse engineering, `tools/ghidra/`), Python (the analysis tools in
`tools/`); `tools/hd_textures.py` drives your own waifu2x-ncnn-vulkan or realesrgan-ncnn-vulkan.

**Made with AI** - CR2-U was made almost entirely with AI - Claude (Anthropic), through Claude Code - directed, tested and
reviewed by a human.
