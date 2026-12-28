# What CR2-U adds

Everything here is the port's addition over the original *Chaos Rings II*; with each one left at its default, the game
plays as the original does. Settings are on the **Options**' pages - Display, Graphics, Sound, Game, Cheats (L / R or
Tab turns them) -, which replace the game's single page and hold its settings too; the main ones have command-line
flags, and `--set <key>=<value>` sets any of them for one run. The details are in the [README](../README.md).

## Platforms and setup

- One program for Windows, macOS, Linux, Android and iOS, from any one release of the game: Android 2.1.2, iPad 2.1.0 or
  Vita (PCSG00498, or the Prequel Trilogy PCSG00457). *(first start)*
- The first start's setup: pick an `.ipa`, an APK and OBB, an `.xapk` / `.apks`, or a Vita folder or dump (`.zip`,
  `.rar`, `.7z`, `.vpk`); a Vita dump is decrypted, keeping only the game's files. *(first start)*
- Portable: saves and settings in `user/` beside the program, the per-user folder where that can't be written. *(command
  line: `--portable`, `--per-user`, `--user-dir`)*
- RecompLauncher support: its data folder, and `--prepare` for its setup step. *(command line)*
- Quit Game, asking first. *(Options > Game, desktop)*

## Display

- Window, Fullscreen or Borderless; F11 / Alt+Enter for this session. *(Options > Display > Display)*
- Any output size up to 3840 x 2160. *(Options > Display > Resolution)*
- Frame rate up to 240 or unlimited, the game's 20 updates a second drawn smoothly in between. *(Options > Display >
  Frame Rate)*
- VSync. *(Options > Display > VSync)*
- The camera's notch avoided on phones. *(Options > Display > Camera Cutout)*
- The landscape direction held. *(Options > Display > Lock Orientation, phones)*

## Graphics

- Vulkan or OpenGL. *(Options > Graphics > Renderer)*
- Upscaling with FSR 3.1, FSR 4 (with AMD's files), MetalFX (Apple) or DLSS (your own build), menus kept sharp.
  *(Options > Graphics > Upscaler, Upscale Mode, Sharpness)*
- MSAA anti-aliasing. *(Options > Graphics > Anti-aliasing)*
- Anisotropic filtering. *(Options > Graphics > Anisotropic Filtering)*
- Sharp or smooth texels. *(Options > Graphics > Texture Filtering)*
- Your own HD textures: export the game's, upscale them (`tools/hd_textures.py`), and they replace the originals.
  *(Options > Graphics > HD Textures)*
- Your own HD models: export the game's as glTF, edit them in Blender, and they replace the originals. *(Display &
  Graphics > HD Models)*
- Smoother 3D models (4x or 9x triangles, hard edges kept). *(Options > Graphics > Smooth Models)*

## Gameplay

- Field Speed and Battle Speed, 2x to 5x. *(Options > Cheats)*
- Cheats: Infinite HP, Infinite MP, One-Hit Kills, Full Break Gauge, Full Charge Gauge, Always First Strike, No Random
  Battles, EXP and SP Multipliers, Max Oz. *(Options > Cheats)*

## Controls

- A controller plays as on the Vita, with △ opening the field tab (the Vita uses touch for it). *(always)*
- Confirm with the bottom button instead of ○. *(Options > Game > Swap ○ and ×)*
- Full keyboard play. *(always)*
- The mouse works as the touch screen everywhere. *(always)*

## Languages and text

- CR2-U's own text in nine languages. *(Options > Game > Menu Language)*
- Fan translations as languages of their own, dropped in as files or archives. *(Options > Game > Language)*
- Your own fonts over the game's. *(the game folder's `font/`)*
- The Options as pages (a departure from the original, always on): the game's single page replaced by CR2-U's, its
  settings - the volumes on its bars, Language, the graphics quality, Lock Orientation - among the port's, each in its
  section. Their text is easier to read: the rows' names outlined on their parchments instead of the game's shadow to
  one side, the text centred on its parchment or button (the game's sat high), and On / Off drawn as text on the
  buttons (the game's are pictures with the words in them, which blur when scaled up). A page of fewer than five rows
  shows only their parchments.

## Saves

- Vita and iOS saves imported, the existing ones backed up first. *(Options > Game > Import Vita/iOS Saves, on the title)*
- The game's own save format read and written. *(command line: `--game-save`, `cr2tool save-import` / `save-export`)*
