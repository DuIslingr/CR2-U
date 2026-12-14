#pragma once
// The first start without a copy of the game (the same in all four ports, each in its own
// namespace): a window asks where the copy is - the iOS release's .ipa, the Android release's APK
// and OBB (or its .apks), Vita3K's folder with the game installed (or the game's own folder) - and
// the files the port needs are copied into the game folder, the same layout in every port:
//
//   ios/<name>.app/      the .ipa's app, unpacked
//   android/             the APK and its OBB (or the .apks)
//   vita/<title id>/     the Vita game's folder as Vita3K installs it (ux0/app/<id>: eboot.bin, sce_sys/,
//                        the game's own folder); the Prequel Trilogy's PCSG00457/ with this game's folder in
//                        it, its add-on's data (ux0/addcont/PCSG00457/<addon>/<game>/) merged into that.
//                        PCSG00457/ can be shared (one game folder - an AppImage's, /Applications - for CR1-U,
//                        CRO-U, CR2-U, CR3-U): a setup carries the other games' <dir>/, <dir>.self, <dir>.elf
//                        into its staged PCSG00457.part/ and back if it fails, listing them first in
//                        PCSG00457.carried; a run cut short gives back what that list names. The four
//                        ports' one lock for it, PCSG00457.lock, is held round an install and each recovery
//   translation/<id>/    (CR3-U) the Vita release's fan translation, ux0/rePatch/<id>
//
// - where the game folder can't be written, the same in the profile folder. Every start finds them
// there as it would files put there by hand; nothing is read where it was chosen. A NoNpDrm dump
// (its files encrypted, sce_sys/package/work.bin its licence) is decrypted as Vita3K's install does
// (assets/vita_pfs); one packed in a .rar, .7z, .zip or .vpk is unpacked first (libarchive),
// this game's parts alone.
//
// Tests: CRU_SETUP_ANSWERS answers it without windows - ';' between the answers, each a button's id
// (1 iOS, 2 Android, 3 Vita, 4 Start, 0 Quit; Yes 1 / No 0 to a question) or a path chosen ('|'
// between files); what it would tell is logged. Answers run out: Quit

#include <functional>
#include <string>

namespace cr2 {

struct SetupGame {
    const char* title = "";      // the window's ("Chaos Rings")
    const char* port = "";       // ("CR1:U")
    const char* vitaId = "";     // the Vita release's title id ("PCSG00497")
    const char* trilogyDir = ""; // its folder in the Vita's trilogy, PCSG00457 ("CR1"; "" none)
    const char* trilogyAddon = ""; // the trilogy's add-on with its data (ux0/addcont/PCSG00457/"DIESEL1000ADDCON"; "" none - CR3's in the app)
    const char* obbHint = "";    // the expansion file's name ("main.100.com...obb"; or a hint, for the message)
    const char* package = "";    // the Android package ("com.square_enix.chaosrings"; "" none): APKs beside a pick that carry it go along
    const char* iosApp = "";     // the iOS release's app's name, its start ("ChaosRings2": ChaosRings2enHD.app; "" unknown):
                                 // an earlier build's untagged leftovers of that name in ios/ are this port's own (removeLeftovers)
    bool oneRelease = false;     // (CR2-U, CR3-U: one copy is the game; the others aren't added to it)
    bool vitaProgram = false;    // (CR2-U: the Vita program read too - an encrypted one decrypted beside it, <name>.elf)
    // whether a folder holds the release (the .app's / its data folder; an Android folder or OBB; a Vita game folder)
    std::function<bool(const std::string&)> iosOk, androidOk, vitaOk;
    // (CR3-U: the Vita release's fan translation - a folder that reads over it; none: not asked - and
    // whether a Vita copy wants it, its text the release's Japanese: asked for over that alone)
    std::function<bool(const std::string&)> patchOk, untranslated;
    // a fan translation's folder in translation/ (its language: "en", "es" - so each is kept); "" the Vita id
    std::function<std::string(const std::string&)> patchName;
};

struct SetupResult {
    std::string ios;     // where they were copied to: ios/<name>.app/
    std::string android; // android/
    std::string vita;    // vita/<id>/ (or vita/PCSG00457/<dir>/)
    std::string patch;   // translation/<id>/
};

// Asks (message boxes and the system's file / folder dialogs) until one copy at least is in place
// and Start chosen; false: Quit. `folder`: the game folder; `fallback`: the profile folder, where
// the game folder can't be written. On a phone (Android) the same, but files alone are picked -
// copied in from the picker first, told apart by what is in them -, a folder is copied in over USB
// (then Continue), and Look again takes what was copied in meanwhile (CRU_SETUP_PHONE: that on a PC).
// One setup at a time, as runPrepare: its lock (cr2-prepare.lock) in <folder> and in <fallback> held while it
// runs, what a run cut short left there recovered first; held by another run - or a copy it left that can't
// be put back -: told, and false
bool runSetup(const SetupGame& game, const std::string& folder, const std::string& fallback, SetupResult& out);

// A NoNpDrm dump copied by hand into the game folder's vita/ (a phone's way: no dialogs there) - its
// folder as it was dumped (app/, addcont/ beside it), the app folder or ux0 -, its files still
// encrypted: decrypted into vita/<id>/ (the trilogy's PCSG00457/) as runSetup would, with a progress
// window; what went wrong said in a message (`quiet`: logged alone). Nothing to do - no dump there,
// or one decrypted already -: false at once. `out.vita`: this game's folder in it. It and the two below
// run under the setup's lock (<folder>/cr2-prepare.lock, as runSetup): held by another process - false,
// the file left for the next start
bool installDroppedVita(const SetupGame& game, const std::string& folder, SetupResult& out, bool quiet = false);

// An iOS release's .ipa copied by hand into the game folder's ios/: its Payload/<name>.app unpacked
// there (as the setup's iOS button does), with a progress window, once - ios/.cr2.unpacked lists those
// done. Nothing to do (no .ipa there, one unpacked already, or an unpacked .app there): false at once
bool installDroppedIpa(const SetupGame& game, const std::string& folder, bool quiet = false);

// (CR3-U) The fan translation's archive - the .rar or .zip it comes in - copied by hand into the
// game folder's translation/: unpacked into translation/<id>/, with a progress window. Nothing to do
// (no archive there, or a translation unpacked already; a game without one): false at once
bool installDroppedPatch(const SetupGame& game, const std::string& folder, bool quiet = false);

// whether CRU_SETUP_ANSWERS answers it (a test's run: no windows)
bool setupScripted();

// The setup without windows (cr2view --prepare --game=<copy>, RecompLauncher's setup step; a PC's): the copy
// told apart by what it is (an .ipa or its .app; an APK, OBB, .xapk or .apks, or their folder; a Vita folder or
// a dump's .zip / .rar / .7z / .vpk) and runSetup's button for it answered, into `folder` (`fallback` as
// runSetup's). Its progress as `progress <0-1> <text>` lines on stdout; a copy that isn't the game:
// `wrong-input game <why>`. Already set up - `haveCopy` and <folder>/cr2-setup.done, written once the copy
// is in place - or a copy there with none given: done at once (`haveCopy` given the game folder the run sets up -
// <folder>, or <fallback> where that can't be written). One run at a time (<folder>/cr2-prepare.lock,
// held while it runs); what one cut short left half made is removed first. Returns the exit code: 0 set up
// (or already), 1 setup failed (the folder can't be written, another run holds the lock), 2 bad arguments (no copy
// given and none there, the path missing, or a pick that isn't a copy - `wrong-input game`); a cancelled run (SIGINT,
// SIGTERM) ends with 3, its leftovers removed at the next run
int runPrepare(const SetupGame& game, const std::string& copy, const std::string& folder, const std::string& fallback,
               const std::function<bool(const std::string& root)>& haveCopy);

// A progress window for a long step outside the setup (an Android bundle - .xapk, .apks - unpacked on
// the first start): called with the item in course and 0 .. 1 of the whole, it opens at the first call
// (SDL's video started if it isn't) and closes when the last copy of the function goes. Under
// CRU_SETUP_ANSWERS: logged alone
std::function<void(const std::string&, double)> progressWindow(const SetupGame& game, const std::string& what);

// An .ipa's Payload/<name>.app unpacked into `folder` (<folder>/<name>.app/); its path in `app`.
// `progress` (0 .. 1) as it goes. `usable` (the game's iosOk): asked of the unpacked app before it
// replaces an earlier one of the same name - false: nothing replaced, `error` empty
bool unpackIpa(const std::string& ipa, const std::string& folder, std::string& app, std::string* error,
               const std::function<void(double)>& progress = {}, const std::function<bool(const std::string&)>& usable = {});

// What a setup leaves in the game folder for a while - staged, set aside, recorded - carries the port's tag (kOwnTag),
// so that the four ports in one game folder (an AppImage's, /Applications) never sweep, put back or read another's:
//   <game folder>/.cr2.picked/   the picks handed over as URIs, copied in (a phone's)
//   <dir>/<name>.cr2.part        a copy being made (a folder or a file), renamed to <name> once whole
//   <dir>/<name>.cr2.old         the copy there before, set aside till the new one is in
//   <dir>/.cr2.unpack/           an archive unpacked (vita/, translation/), gone after
//   vita/.cr2.addon.part/        the trilogy's add-on decrypted, merged into the staged copy
//   <dir>/.cr2.unpacked          the files dropped into ios/, vita/, translation/ that were dealt with
//   android/.cr2.apks/           an Android bundle's OBB and APKs, unpacked (assets/release.hpp; kept - the game reads
//                                them there. The untagged android/unpacked/ earlier builds used: never read or written)
// (but the trilogy's shared vita/PCSG00457.part/, .old/, .carried, .lock - the four ports' one protocol -: untagged, as
// all take them; the game folder's cr2-prepare.lock and cr2-setup.done are named for this port already. Earlier builds
// tagged none: their untagged <dir>/.unpacked, any port's, is read alone where this game's copy of that kind is in
// place, and never written; removeLeftovers takes their untagged leftovers only where the name is this game's)
inline constexpr char kOwnTag[] = "cr2";

// The game's folder from a Vita3K folder (its own, or the pref path its config.yml names: ux0/app/<id>),
// ux0, the app folder, the game's folder itself or the trilogy's; "" none
std::string findVitaGame(const std::string& picked, const SetupGame& game);

} // namespace cr2
