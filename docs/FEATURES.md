# What CR2-U adds

Everything here is the port's addition over the original *Chaos Rings II*; with each one left at its default, the game
plays as the original does. Settings are on the title's **Options > Display & Graphics** list (or **G** / **Tab** in the
options); the main ones have command-line flags, and `--set <key>=<value>` sets any of them for one run. The details are in
the [README](../README.md).

## Platforms and setup

- One program for Windows, macOS, Linux, Android and iOS, from any one release of the game: Android 2.1.2, iPad 2.1.0 or
  Vita (PCSG00498, or the Prequel Trilogy PCSG00457). *(first start)*
- The first start's setup: pick an `.ipa`, an APK and OBB, an `.xapk` / `.apks`, or a Vita folder or dump (`.zip`,
  `.rar`, `.7z`, `.vpk`); a Vita dump is decrypted, keeping only the game's files. *(first start)*
- Portable: saves and settings in `user/` beside the program, the per-user folder where that can't be written. *(command
  line: `--portable`, `--per-user`, `--user-dir`)*
- RecompLauncher support: its data folder, and `--prepare` for its setup step. *(command line)*
- Quit Game, asking first. *(Display & Graphics, desktop)*

## Display

- Window, Fullscreen or Borderless; F11 / Alt+Enter for this session. *(Display & Graphics > Display)*
- Any output size up to 3840 x 2160. *(Display & Graphics > Resolution)*
- Frame rate up to 240 or unlimited, the game's 20 updates a second drawn smoothly in between. *(Display & Graphics >
  Frame Rate)*
- VSync. *(Display & Graphics > VSync)*
- The camera's notch avoided on phones. *(Display & Graphics > Camera Cutout)*
- The landscape direction held. *(Display & Graphics > Lock Orientation, phones)*

## Graphics

- Vulkan or OpenGL. *(Display & Graphics > Renderer)*
- Upscaling with FSR 3.1, FSR 4 (with AMD's files), MetalFX (Apple) or DLSS (your own build), menus kept sharp.
  *(Display & Graphics > Upscaler, Upscale Mode, Sharpness)*
- MSAA anti-aliasing. *(Display & Graphics > Anti-aliasing)*
- Anisotropic filtering. *(Display & Graphics > Anisotropic Filtering)*
- Sharp or smooth texels. *(Display & Graphics > Texture Filtering)*
- Your own HD textures: export the game's, upscale them (`tools/hd_textures.py`), and they replace the originals.
  *(Display & Graphics > HD Textures)*
- Your own HD models: export the game's as glTF, edit them in Blender, and they replace the originals. *(Display &
  Graphics > HD Models)*
- Smoother 3D models (4x or 9x triangles, hard edges kept). *(Display & Graphics > Smooth Models)*

## Gameplay

- Field Speed and Battle Speed, 2x to 5x. *(Options > Cheats, with the cheats)*
- Cheats: Infinite HP, Infinite MP, One-Hit Kills, Full Break Gauge, Full Charge Gauge, Always First Strike, No Random
  Battles, EXP and SP Multipliers, Max Oz. *(Options > Cheats, or Display & Graphics > Cheats)*

## Controls

- A controller plays as on the Vita, with △ opening the field tab (the Vita uses touch for it). *(always)*
- Confirm with the bottom button instead of ○. *(Display & Graphics > Swap ○ and ×)*
- Full keyboard play. *(always)*
- The mouse works as the touch screen everywhere. *(always)*

## Languages and text

- CR2-U's own text in nine languages. *(Display & Graphics > Menu Language)*
- Fan translations as languages of their own, dropped in as files or archives. *(the game's Options > Language)*
- Your own fonts over the game's. *(the game folder's `font/`)*

## Saves

- Vita saves imported, the existing ones backed up first. *(Display & Graphics > Import Vita Saves, on the title)*
- The game's own save format read and written. *(command line: `--game-save`, `cr2tool save-import` / `save-export`)*
