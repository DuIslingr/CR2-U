# CR2 mobile issue audit (2026-10-28)

Checked the CR1/Omega report against CR2's separate Squirrel/MVGL viewer and event runtime.

## Changes

- Items, Sopia, equipment and the manual accept vertical swipes and mouse-wheel scrolling. A swipe
  changes the focused row without choosing it; a stationary touch chooses on release.
  Scrolling clamps at the ends, and a menu change cancels the gesture.
- Story `Cr3Sound.PlayVoice` replaces previous dialogue speech. Advancing past a completed
  message stops its voice; the first tap that reveals the text keeps it playing. Intermediate
  pages retain the voice. Battle voice mixing remains in the audio player's separate API.
- Lock Orientation is available in the settings list, applies immediately on Android, and
  persists both its enabled state and landscape direction in `settings.ini`. Unlocked mode
  permits both landscape directions. Android's Activity changes orientation on its UI thread.
- Vita ATRAC9 decoding uses unsigned bit arithmetic and handles zero-width bit reversal.
  Both streamed music and decoded SXD clips receive a padded compressed superframe for the
  decoder's Huffman lookahead, with consumed-byte bounds checked against the actual frame.
- Lock Orientation is a row of the Options' Display page (the game's own page, which had it, is replaced by the pages).

## Verification

- Desktop and Android arm64 native viewers compile; the Android GameActivity and SDL Java
  sources compile against Android API 34.
- `ctest --test-dir engine/build --output-on-failure -R 'mobile-input|atrac9-bits'` covers
  gesture thresholds, horizontal-drag cancellation, list-end clamping, landscape hints,
  actual Squirrel dialogue voice interruption, and clearing an old white fade on reset.
  ATRAC9 tests cover 2,433,024 bit-reader/sign-extension cases.
- The same tests pass with AddressSanitizer and UndefinedBehaviorSanitizer applied to both
  C and C++. Leak detection is disabled because the local sandbox does not support it.
- A temporary viewer integration harness checked real menu cursor routing, release after a
  swipe without activation, list bounds, and all four lock/direction save/reload combinations
  in an isolated profile. No user saves were used.
- Android, iOS and Vita data each rendered a field and the settings UI in a headless desktop
  viewer under those sanitizers, using isolated profiles.
- `cr2tool sound <Vita resources>` passed for 391 effects, 3,249 voices and 37 music tracks,
  with no ASan/UBSan errors. Music loop-seam measurements are diagnostic, not failures.

## Findings that do not share the CR1/Omega cause

Equipment tap rectangles are derived from the posed native UI joints. The CR1/Omega static
row-hitbox defect was not found here. Area entry resets EventRuntime fades (CR3's 3D areas
start a fresh event runtime), so the old white arrival-mask defect does not apply to these
paths. The original report's crystal-room crash has not been reproduced in CR2.

Physical Android touch and rotation testing remains necessary before claiming device-level
verification. Rendering Android/iOS/Vita data on desktop is not a build or device test of the
iOS/Vita platforms. These changes are included in v0.4.2.

## The vista window's band under a phone's safe area (issue #13, 2026-12-18)

Report (Android 17, Galaxy S23 Ultra, no screenshots): in cutscenes a black band sometimes appears well before the
text, and the cutscene's box looks unlike story mode's.

- **Two windows by design.** The vistas (`Msg_Open(1)`) use `VistaConversationWindowMenu` on `vstWin`: an opaque
  black band (mesh on `GEO_vstWin`, colour 0,0,0,1) with a name line (`hud_vstMsgTC`). The field's talks
  (`Msg_Open(0)`) use `ConversationWindowMenu` on `msgWin` (`hud_msgWinTC`) with the cut-in portraits. The original
  makes both (Android `VistaConversationWindowMenu::Initialize` 0x2fdf5c, iPad 0x70050), so the boxes differing is
  the original's, not a fallback.
- **The band before the text is the original's timing too.** `VistaConversationWindowMenu::Draw` (0x2fd5d8)
  renders `vstWin` from the menu's creation; `InterfaceOpenAnimeSet` is empty and `vstWin_io` is a static pose.
  The vista scripts call `Msg_Open(1)` at the scene's start, before `FadeIn` (`D01_01_0101_evt`: the window is open
  ~6 s before "C'mon, Darwin!"). This rests on the code alone: no reference footage of a vista scene was found
  (a scan of `2dy_mefNhEI` every 4 s: field play and its cut-in talks, no vista band). Some vista lines are also
  blank pauses (OPENING_AUDIT.md, Not settled: 60 of 299), the band shown with no text on purpose.
- **What was the port's: the band cut short.** `vstWin`'s band runs past the 3:2 screen (x +-0.528, y -0.4 ..
  -0.192: 0.048 beyond each side, 0.08 below), so on the original it always reached the display's edges. The port
  draws its UI inside the display's safe area (`safeInsets`: a camera hole, Android's gesture areas, each inset on
  both sides), and that viewport clipped the band there. On a phone reporting insets (a camera hole at a side in
  landscape, gesture navigation's areas: SDL counts both), the vista's band became a black box floating above a
  strip of the scene and short of the sides, from the scene's start on. Now `drawBleeding` draws the vista window's
  meshes over the whole frame at their place on the UI's screen, a mesh reaching past the screen's edge stretched
  to the frame's edge where its own overhang falls short (the parked name line of a nameless line, wholly off the
  screen, stays undrawn); the text, the page cursor and the taps stay inside the safe area. Without insets the
  output is unchanged (captures at 1920x1080 and 2340x1080 are pixel-identical to the build before).
- **Not changed:** the field's `msgWin` keeps to the safe area. Its overhang is art (the end of a second name plate
  at the left, a strip of alpha 0 below), not more of a uniform band, so drawn past the safe area it showed that
  plate's end and still stopped short of the bottom; it stays a framed panel inside the safe area. The cut-in
  portraits are also cut at the safe area's sides, as before.
- Checked headless with `CR2_SAFE_INSETS` (84,0,84,66 at 2316x1080; 110,0,110,140 at 3088x1440; 560,0,560,260 at
  2316x1080, the largest the port allows): the band reaches the frame's bottom and sides, with and without a
  speaker. The device's actual insets were not measured.

Also corrected from the decompilation (`PartsBase::ChangeAnime` 0x3cf6b8, `IsEndCurrentAnime` 0x3cf720): a
`PartsBase`'s +0x44 is its current animator and the animator's +0x3c its time (+0x44 its start, +0x48 its end), so
`DeleteNamePlate` and the close set the animation's time to `vstWin_io`'s end and play it backwards - not a texture,
as OPENING_AUDIT.md's "Not settled" item read it. The animations are static poses, so nothing shown changes.

## The menus' darkening under a safe area (issue #12, 2026-12-18)

The camp's, the save's and the other field menus' `menu` figure darkens the screen's left part with a plain shape
(mesh 0, untextured, black at alpha ~0.55, running far past the screen's left edge). With a safe-area inset (Camera
Cutout: Avoid on a phone with a camera hole) the UI's viewport cut it at the safe area, so a strip at the left edge
stayed undarkened beside the menu. `drawFigure` now draws an untextured UI mesh that runs past the UI's screen over
the whole frame, at the same pixels (the screen's clip space mapped onto the frame's, as `drawBleeding` does); the
textured parts - panels, titles, buttons - and the text stay in the safe area. `drawBleeding`'s own meshes are not
remapped twice. The right side stays undarkened as before: the shape only covers the left part (the original's).
Checked headless at 2316x1080 with `CR2_SAFE_INSETS=110,0,0,0` (save, camp: the left strip now as dark as the menu's
side; the vista's band as `drawBleeding` draws it); the 1280x720 save, camp and vista captures without insets are
pixel-identical to the build before.
