# CR2-U v0.8.0: every fix since v0.7.5

This lists every change since v0.7.5, in plain language and grouped by area. Each entry links to the pull request it
came in. The release notes (`packaging/release-notes.md`) give the short version.

[#7]: https://github.com/DuIslingr/CR2-U/pull/7
[#8]: https://github.com/DuIslingr/CR2-U/pull/8
[#9]: https://github.com/DuIslingr/CR2-U/pull/9
[#10]: https://github.com/DuIslingr/CR2-U/pull/10
[#14]: https://github.com/DuIslingr/CR2-U/pull/14
[#15]: https://github.com/DuIslingr/CR2-U/pull/15

## Bugs the original game has too

The original game (Android 2.1.2 and iOS) has these bugs as well. Each was checked against its decompiled code, and
CR2-U departs from the original to fix it. A note in the code marks each departure.

- **Random encounters weighted one roll off.** The original picks an encounter with `r <= total` where it should use
  `r < total` (`FldEncount::MakeCouplingID`). As a result, the first kind of encounter in an area gets one chance more
  than its weight and the last kind one less; a first slot of weight 0 can still come up. In area 6, for example,
  the rare last encounter comes up 4 times in 190 instead of 5. Each encounter now comes up exactly as often as its
  weight says. [#7]
- **A damaged continue file was loaded anyway.** The original's `Cr3Util_Load_ContData` ignores the checksum failure
  of `GameData_Load` and goes on with whatever it had. CR2-U treats a continue file that doesn't load as no continue
  data: the title goes to New Game / Load, and Continue and the game over's "try again" fall back to your save. The
  file itself is left on disk. [#8]
- **Saves written over unseen.** The original writes the save, continue and system files without looking at what it
  replaces, so a file it couldn't read was lost at the next save. CR2-U now copies such a file aside first, as
  `<name>-unreadable-<time>.txt`. [#7]

## Fixed for phones (Android reports)

- **Launcher icon:** the Android app named no icon, so launchers showed Android's default robot. It now has the
  port's own: an adaptive icon for Android 8 and later, with a themed layer for Android 13, plus images for
  Android 7. ([#11](https://github.com/DuIslingr/CR2-U/issues/11), [#14])
- **Language:** story scenes and field messages stayed in English while battles and the tutorial used the chosen
  language. Every part of the game now uses the Options' Language, and a change shows from the next message.
  ([#12](https://github.com/DuIslingr/CR2-U/issues/12), [#14])
- **Field Speed:** above 1x the walk animation didn't speed up with the walking, so characters slid.
  ([#12](https://github.com/DuIslingr/CR2-U/issues/12), [#14])
- **Cutscene band:** on phones with a camera cutout or a gesture bar, the cutscenes' black band floated above the
  bottom edge and stopped short of the sides. It now reaches the screen's edges, as in the original; the text and
  taps stay in the safe area. ([#13](https://github.com/DuIslingr/CR2-U/issues/13), [#14])
- **Menus' darkening:** on the same phones, the field menus' dark shade left a bright strip at the screen's edge.
  It now covers the whole screen. ([#12](https://github.com/DuIslingr/CR2-U/issues/12), [#14])

## Controls

- **Esc** (desktop) quit the game at once from any screen, even a menu or a battle. On the field and the title it now
  asks "Quit the game?" with No in focus; everywhere else it is the menus' Back. [#15]
- Holding F11 or Alt+Enter no longer passes its repeats on as Return. [#7]

## Battles

- A pair's Defend guarded only the first character; it now guards both, as in the original. [#7]
- Revival sopia and items could be picked in a pair turn, where both characters are standing: they found no one to
  revive and still used up the item or MP. They can't be picked there now, as in the original. [#7]
- Running away undid the items used and MP spent in that battle. They are now kept, as in the original. [#7]
- A voice that wasn't a command's could keep a Sopia's launch waiting for up to 5 seconds. [#7]
- A failed death effect could move another effect. [#7]

## Field and cutscenes

- The character could slip through a wall after hitting a ceiling (the character controller's step lift and slide).
  [#7]
- Camera quakes added each shake to the last instead of setting it, so the camera drifted. [#7]
- A message shown just as the last one was ending was dismissed, with its voice cut off. [#7]
- Light colours a scene set were overwritten by an animation still running. [#7]
- A model turning while standing still turned in steps between updates. [#7]
- A scripted camera slide left running was drawn a little ahead and snapped back at each update. [#7]
- A scene could read the camera's position one step late or early. [#7]
- An area change that failed left the screen faded over an empty field. It now goes back to the area you left.
  [#7]
- Loading parts of a field (effects, residents, chests) made the leader or the map jump in their animation. [#7]
- A chest could open the wrong animation when another chest's figure had failed to load. [#7]
- The low-battery warning on the field now checks the battery itself. [#7]

## Saves and the Vita save import

- A save that exists but can't be read is no longer taken for "no save" and written over. [#7]
- Saving now says "Could not save" when the system data (the flags the save needs) wasn't written; it said "Saved".
  [#7]
- Loading on the title reads the save before "Load complete", so a save that can't be read is reported at once. [#7]
- **Import cut short:** an Options import that stopped part way (the app closed, a crash) left a mix of old and
  imported saves. It is now finished or undone at the next start, before any save is read. [#10]
- **One import at a time:** the game and `tools/import_vita_save.py` take the same lock in the profile folder.
  [#10]
- A new import over one that was cut short keeps the earlier import's record, and puts it back if the new one is
  taken back. [#14]
- An import over one recorded as finished clears the old record first, so it no longer reports "partly imported"
  at every start. [#14]
- On drives without hard links (FAT, exFAT), `tools/import_vita_save.py` could leave a cut-off save if stopped
  mid-write. It now writes whole files or nothing. [#14]
- The importer read the Vita's graphics quality from the wrong byte. [#7]
- `tools/import_vita_save.py` no longer offers a Continue the Vita never had (its continue file is written empty,
  as the in-game import does). [#10]
- The Vita importer checks the save's numbers (HP, item ids and counts, dungeon and area) before using them. [#7]
- Reset Data no longer reports a file it couldn't reach as reset. [#7]

## One game folder for all the Chaos Rings ports

CR2-U, CRO-U, CR1-U and CR3-U can share one game folder (for example an AppImage's folder or `/Applications`).

- The Prequel Trilogy's shared Vita folder (`vita/PCSG00457/`) is no longer replaced whole on install: the other
  ports' games in it are carried over and put back. [#8]
- All four ports take one shared lock on it (`vita/PCSG00457.lock`). [#8]
- CR2-U's own working files there carry `.cr2` in their names, and it only clears up its own. [#9]
- It unpacks only CR2's Android bundles, into `android/.cr2.apks/`, so CR3-U's `base.apk` and CR2-U's no longer
  replace each other. [#9]
- A dropped file was skipped when its name ended another listed file's name with the same size. [#9]

## Setup

- The game's own first-start setup now takes the same lock as a launcher's `--prepare`, so two setups can't take
  each other's files. It also recovers what a setup cut short left before it starts. [#8]
- Files dropped into the game folder are installed under that lock. [#8]
- A list of carried games that can't be read keeps the staged copy instead of dropping it. [#8]
- A copy set aside during setup is kept until it is back in place; it was sometimes deleted when it was the only
  copy. [#7]
- An Android set cut short is put back whole, not one file at a time. [#7]
- An earlier install is kept until its replacement is checked and in place: iOS app, Vita folder, fan
  translations. [#7]
- A ZIP missing some of its declared files no longer publishes half an app. [#7]
- The iOS pick's search for its app no longer hangs at the drive's root. [#7]
- A dropped file that didn't fit (disk full) is tried again at the next start instead of being marked done. [#7]
- `--prepare`: a read-only game folder uses the profile folder; exit codes now tell a destination failure (1) from a
  bad argument (2), and a copy the port can't read is not reported "Ready". [#7]
- A first portable start whose copy of earlier saves fell short left a half-filled `user/` folder. It is now cleared
  and the copy tried again at the next start. [#7]

## Graphics

- Vulkan: a frame the driver refused could leave FSR 3.1's set-up marked done, reuse a semaphore still in use, or
  leave the next frame waiting forever. [#7]
- Vulkan: a failed texture or mesh upload no longer leaves a broken texture or mesh in use. [#7]
- When an upscaler can't handle a size, it now falls back for that size only and is tried again when the size
  changes; it used to turn off for the whole session. The stretched picture shown meanwhile stays steady. [#7]
- FSR 4: a folder with every FSR 4 file is preferred over an incomplete one found first. [#7]
- OpenGL: test screenshots read the frame before the swap. [#7]
- Text: monochrome font bitmaps are drawn correctly. [#7]
- A texture that fails to reload keeps the working one. [#7]

## Sound

- A sound effect or voice the system refuses now ends at once instead of holding things up. [#7]
- Music no longer gets stuck when the system refuses a block, or reads on after a failed rewind. [#7]
- A fade-in survives a zero-length update. [#7]
- Bounds checks on the sound files and their decoders. [#7]

## Game files and safety

- Many bounds checks when reading the game's models, animations, images, archives and Vita files, so a damaged or
  unusual file is refused instead of crashing the port or reading past its end. [#7]
- The game's scripts no longer get Squirrel's file and blob libraries, which the original doesn't have and no
  script uses. [#7]
- Settings: numbers are read safely, and a key set on the command line and then changed in Options is saved. [#7]
- The fan translation: an exact file match wins over a name match. [#7]

## Building and tools

- CI: the AppImage tool is pinned to one release and checked by its SHA-256. [#7]
- CI: the Android release key is used only for pushes and version tags, never for a pull request's build. [#7]
- CI: the launcher icon is checked in the release APK. [#14]
- `packaging/make_icons.py` makes only the icons asked for. [#14]
- Fixes to the asset and reverse-engineering tools (`tools/`) and to `cr2tool`. [#7]
