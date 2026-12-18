// The Prequel Trilogy's vita/PCSG00457/ shared with the other ports (one game folder: an AppImage's, /Applications): a
// CR2 Vita setup keeps CR1-U's, CRO-U's and CR3-U's folders and programs there and lists them in PCSG00457.carried
// while they are in its staged copy, a publish that fails puts them back, a run cut short is recovered from that list
// alone (any game's, CR2's own too; no list - nothing put in place), a lone PCSG00457.old goes back before the carry, a
// stale list never outlives a setup, and a PCSG00457/ without CR2 in it isn't CR2's copy. The game's own setup takes
// --prepare's lock (one held: refused, nothing touched) and recovers what a run cut short left before it starts; a file
// copied in by hand is installed under the same lock. What it stages, sets aside and records carries its tag (.cr2):
// its sweep leaves another port's names - and an untagged earlier one not certainly CR2's - alone, and a file another
// port listed as dealt with is still looked at. Synthetic files alone, in a temp folder; the setup answered as
// --prepare answers it (no windows)
#include "viewer/setup.hpp"
#include "assets/release.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <chrono>
#include <cstdlib>
#ifdef _WIN32
#include <process.h>
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

int main() {
    namespace fs = std::filesystem;
    int problems = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) ++problems, std::printf("vita shared FAILED: %s\n", what);
    };
    std::error_code ec;
    // (only the synthetic copies here: CR2_DATA - ctest's, for the tests with game data - would be every "copy found"
    // the checks ask about: defaultArchive takes it first)
    SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "CR2_DATA");
#ifdef _WIN32
    _putenv_s("CR2_DATA", ""); // (std::getenv's: the C runtime's own copy)
#else
    unsetenv("CR2_DATA");
#endif
    // (a folder of this run's own, made new: SDL_GetTicksNS() alone counts from SDL's start - nearly the same number every
    // run -, so two runs at once, or one after a run cut short, shared it)
    const fs::path root = [&] {
        const fs::path base = fs::temp_directory_path(ec);
#ifndef _WIN32
        std::string pattern = (base / "cr2-vita-shared-XXXXXX").string();
        if (mkdtemp(pattern.data())) return fs::path(pattern);
#else
        const unsigned long pid = (unsigned long)_getpid();
        for (unsigned k = 0; k < 1000; ++k) { // (made new, not one already there)
            const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
            const fs::path p = base / ("cr2-vita-shared-" + std::to_string(pid) + "-" + std::to_string(tick) + "-" + std::to_string(k));
            if (fs::create_directory(p, ec)) return p;
        }
#endif
        std::printf("vita shared FAILED: no temp folder of its own\n");
        std::exit(1);
    }();
    const std::string game = (root / "game").u8string() + "/", v = game + "vita/", t = v + "PCSG00457/", part = v + "PCSG00457.part/";
    const auto put = [&](const std::string& path) { // (by the path as the filesystem takes it: a UTF-8 temp folder on Windows)
        fs::create_directories(fs::u8path(path).parent_path(), ec);
        std::ofstream f(fs::u8path(path), std::ios::binary);
        f << 'x';
        if (!f) ++problems, std::printf("vita shared FAILED: fixture %s not written\n", path.c_str());
    };
    const auto write = [&](const std::string& path, const char* text) {
        fs::create_directories(fs::u8path(path).parent_path(), ec);
        std::ofstream(fs::u8path(path), std::ios::binary) << text;
    };
    const auto read = [](const std::string& path) {
        std::ifstream f(fs::u8path(path), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    };
    const auto has = [](const std::string& path) {
        std::error_code e;
        return fs::exists(fs::symlink_status(fs::u8path(path), e));
    };
    const auto move = [&](const std::string& from, const std::string& to) { fs::rename(fs::u8path(from), fs::u8path(to), ec); };
    const auto noSlash = [](std::string p) { return p.pop_back(), p; };
    // a stored zip of `entries` (name, bytes) at `path`, its CRCs right (an .ipa, an .apks)
    const auto storedZip = [&](const std::string& path, const std::vector<std::pair<std::string, std::string>>& entries) {
        std::string z, dir;
        auto u16 = [](std::string& o, unsigned x) { o += char(x & 0xff), o += char(x >> 8 & 0xff); };
        auto u32 = [&](std::string& o, unsigned x) { u16(o, x & 0xffff), u16(o, x >> 16); };
        auto crc = [](const std::string& d) {
            unsigned c = 0xffffffffu;
            for (unsigned char b : d) {
                c ^= b;
                for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
            }
            return ~c;
        };
        for (const auto& [name, data] : entries) {
            const unsigned at = unsigned(z.size()), c = crc(data), n = unsigned(data.size());
            u32(z, 0x04034b50), u16(z, 20), u16(z, 0), u16(z, 0), u16(z, 0), u16(z, 0), u32(z, c), u32(z, n), u32(z, n), u16(z, unsigned(name.size())), u16(z, 0);
            z += name + data;
            u32(dir, 0x02014b50), u16(dir, 20), u16(dir, 20), u16(dir, 0), u16(dir, 0), u16(dir, 0), u16(dir, 0), u32(dir, c), u32(dir, n), u32(dir, n);
            u16(dir, unsigned(name.size())), u16(dir, 0), u16(dir, 0), u16(dir, 0), u16(dir, 0), u32(dir, 0), u32(dir, at);
            dir += name;
        }
        const unsigned cd = unsigned(z.size());
        z += dir;
        u32(z, 0x06054b50), u16(z, 0), u16(z, 0), u16(z, unsigned(entries.size())), u16(z, unsigned(entries.size())), u32(z, unsigned(dir.size())), u32(z, cd), u16(z, 0);
        fs::create_directories(fs::u8path(path).parent_path(), ec);
        std::ofstream(fs::u8path(path), std::ios::binary).write(z.data(), std::streamsize(z.size()));
    };
    cr2::SetupGame g; // (CR2-U's, as main.cpp's cr2SetupGame: the Vita copy alone)
    g.title = "Chaos Rings II", g.port = "CR2-U", g.vitaId = "PCSG00498", g.trilogyDir = "CR2", g.trilogyAddon = "DIESEL2000ADDCON";
    g.package = "com.square_enix.chaosrings2gp", g.iosApp = "ChaosRings2"; // (an earlier build's untagged leftovers told by them)
    g.oneRelease = true, g.vitaProgram = true; // (CR2.self read: a synthetic one isn't encrypted - nothing to decrypt)
    g.iosOk = g.androidOk = [](const std::string&) { return false; };
    g.vitaOk = [](const std::string& p) {
        for (const char* rel : {"CR2/resources/CRDB.psp2.mvgl", "resources/CRDB.psp2.mvgl"})
            if (SDL_GetPathInfo((p + rel).c_str(), nullptr)) return true;
        return false;
    };
    // (main.cpp's haveCopy: the archive a start would find)
    const auto haveCopy = [](const std::string& r) { return !cr2::defaultArchive(std::vector<std::string>{r}).empty(); };
    const auto prepare = [&](const std::string& copy, const std::string& folder) { // (--prepare: its leftovers swept first)
        fs::remove(fs::u8path(folder + "cr2-setup.done"), ec);
        return cr2::runPrepare(g, copy, folder, "", haveCopy);
    };
    const auto listed = [&](const char* entries) { // (the carry's list, as a setup writes it before its first move)
        std::ofstream f(fs::u8path(v + "PCSG00457.carried"), std::ios::binary);
        f << entries;
    };
    const auto others = [&] {
        return has(t + "CR1/marker.txt") && has(t + "CR1.self") && has(t + "CR1.elf") && has(t + "CRO/marker.txt") && has(t + "CR3.self");
    };
    const auto clean = [&] { return !has(part) && !has(v + "PCSG00457.old") && !has(v + "PCSG00457.carried"); };
    // a decrypted trilogy dump: CR2 with other games' parts in it too
    const std::string dump = (root / "dump").u8string() + "/", d = dump + "app/PCSG00457/";
    for (const char* f : {"CR2/resources/CRDB.psp2.mvgl", "CR2.self", "CR1/dump.txt", "CRO.elf", "sce_sys/param.sfo"}) put(d + f);
    // runSetup's own answers (Vita, the dump's folder - one release is the game: done once it is in), one set a run
#ifdef CR_HAVE_LIBARCHIVE
    const std::string once = "3;1;" + dump; // (a folder, not an archive)
#else
    const std::string once = "3;" + dump;
#endif
    const std::string answers = once + ";" + once + ";" + once + ";" + once + ";" + once; // (a refused setup asks nothing)
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "CRU_SETUP_ANSWERS", answers.c_str(), true);
    cr2::SetupResult out;

    // the other ports' copies, and CR2's older one, in the shared trilogy folder: carried, then published with it
    for (const char* f : {"CR1/marker.txt", "CR1.self", "CR1.elf", "CRO/marker.txt", "CR3.self", "CR2/old.txt", "sce_sys/old.txt"}) put(t + f);
    check(cr2::runSetup(g, game, "", out) && out.vita == t + "CR2/", "the Vita setup from the dump, this game's folder in the trilogy's");
    check(has(t + "CR2/resources/CRDB.psp2.mvgl") && !has(t + "CR2/old.txt"), "CR2's own copy replaced");
    check(others(), "CR1's, CRO's and CR3's folders and programs carried along");
    check(!has(t + "CR1/dump.txt") && !has(t + "CRO.elf"), "the dump's other games not copied in");
    check(clean(), "nothing staged, set aside or listed left");

    // the setup's recovery (removeLeftovers under its lock - installVita's own the same): a .part a cut-short run left, CRO
    // carried into it (listed) beside its partial CR2
    put(part + "CR2/partial.txt"), listed("CRO\n"), move(t + "CRO", part + "CRO");
    check(cr2::runSetup(g, game, "", out) && others(), "the next setup puts the carried parts back first");
    check(has(t + "CR2/resources/CRDB.psp2.mvgl") && !has(t + "CR2/partial.txt") && clean(), "the partial copy dropped, no list left");

    // a lone PCSG00457.old (cut short between publish's two renames): put back before the carry, the others with it
    move(noSlash(t), v + "PCSG00457.old");
    check(cr2::runSetup(g, game, "", out) && others() && has(t + "CR2/resources/CRDB.psp2.mvgl") && clean(), "a lone .old: the others kept");

    // ... with the .part beside it: the listed parts go back into the .old, then the .old into place
    put(part + "CR2/resources/CRDB.psp2.mvgl"), listed("CR1.self\n"), move(t + "CR1.self", part + "CR1.self");
    move(noSlash(t), v + "PCSG00457.old");
    check(cr2::runSetup(g, game, "", out) && others() && clean(), "a .part and a lone .old: the carried parts back, then carried again");

    // the game's own setup takes --prepare's lock: one held (a launcher's --prepare running) - refused, and nothing
    // touched, not even a staged copy (that run's own)
    put(part + "CR2/partial.txt");
    {
        const std::string lockFile = game + "cr2-prepare.lock";
#ifdef _WIN32
        std::ofstream holder(fs::u8path(lockFile)); // (open: the setup's exclusive open is refused)
        const bool held = holder.good();
#else
        const int holder = open(lockFile.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        const bool held = holder >= 0 && flock(holder, LOCK_EX | LOCK_NB) == 0;
#endif
        check(held, "fixture: the setup's lock held");
        check(!cr2::runSetup(g, game, "", out), "a held lock: the game's own setup refused");
        check(has(part + "CR2/partial.txt") && others() && has(t + "CR2/resources/CRDB.psp2.mvgl"), "a held lock: nothing touched");
#ifndef _WIN32
        if (holder >= 0) close(holder);
#endif
    }

    // ... let go of: what a run cut short left recovered under it first, as --prepare's sweep - vita/.cr2.unpack/, the
    // .cr2.parts, a lone .cr2.old put back, an unfinished Android set's .cr2.old put back over the file that replaced it
    // (not deleted); an earlier build's untagged ones where the name is CR2's alone (its Vita id, its package)
    put(v + ".cr2.unpack/x"), put(game + "translation/PCSG00498.cr2.part/x"), put(game + "ios/Game.app.cr2.old/Info.plist");
    write(game + "android/main.obb", "new"), write(game + "android/main.obb.cr2.old", "old");
    const std::string obb = game + "android/main.212.com.square_enix.chaosrings2gp.obb";
    put(game + "translation/PCSG00498.part/x"), write(obb, "new"), write(obb + ".old", "old");
    put(game + "ios/ChaosRings2enHD.app.part/x"), put(game + "ios/ChaosRings2enHD.app.old/Info.plist");
    // (another port's - its run now, maybe -: its tagged names, untagged ones not CR2's, the untagged hidden ones any
    // port's earlier build made - left as they are)
    const std::vector<std::string> theirs = {game + ".cro.picked/x", game + ".picked/x", v + ".cro.unpack/x", v + ".unpack/x",
                                             v + ".addon.part/x", game + "android/foo.cro.part", game + "android/other.apk.part",
                                             game + "android/main.100.com.square_enix.chaosrings.obb.old", game + "ios/Other.app.part/x",
                                             game + "ios/Other.app.cro.old/x", game + "translation/ru.part/x"};
    for (const std::string& f : theirs) put(f);
    check(cr2::runSetup(g, game, "", out) && others() && has(t + "CR2/resources/CRDB.psp2.mvgl") && clean(), "the setup after a run cut short");
    check(!has(v + ".cr2.unpack") && !has(game + "translation/PCSG00498.cr2.part"), "the half-made copies gone first");
    check(has(game + "ios/Game.app/Info.plist") && !has(game + "ios/Game.app.cr2.old"), "a lone .cr2.old put back first");
    check(read(game + "android/main.obb") == "old" && !has(game + "android/main.obb.cr2.old"), "the Android set's .cr2.old put back over its file");
    check(!has(game + "translation/PCSG00498.part") && read(obb) == "old" && !has(obb + ".old"), "an earlier build's leftovers of CR2's own names recovered");
    check(!has(game + "ios/ChaosRings2enHD.app.part") && has(game + "ios/ChaosRings2enHD.app/Info.plist") && !has(game + "ios/ChaosRings2enHD.app.old"),
          "an earlier build's leftovers of CR2's iOS app recovered");
    for (const std::string& f : theirs) check(has(f), ("another port's left alone: " + f).c_str());
    check(!has(game + "android/main.100.com.square_enix.chaosrings.obb"), "another game's .old not put back");
    for (const std::string& d : {game + ".cro.picked", game + ".picked", v + ".cro.unpack", v + ".unpack", v + ".addon.part"}) fs::remove_all(fs::u8path(d), ec);

#ifndef _WIN32
    // ... one that can't be put back (its folder read-only): the only copy - kept, and the setup goes no further
    {
        const std::string ios = game + "ios/";
        move(ios + "Game.app", ios + "Game.app.cr2.old");
        fs::permissions(fs::u8path(ios), fs::perms::owner_read | fs::perms::owner_exec, ec);
        const bool held = !std::ofstream(fs::u8path(ios + "probe")).good(); // (as root, nothing is held: the case can't be made)
        if (held) {
            check(!cr2::runSetup(g, game, "", out), "an .old that can't be put back: the game's own setup stops");
            check(has(ios + "Game.app.cr2.old/Info.plist") && !has(ios + "Game.app"), "an .old that can't be put back: kept");
        } else std::printf("vita shared: the kept-.old case skipped (permissions not enforced here)\n");
        fs::permissions(fs::u8path(ios), fs::perms::owner_all, ec);
    }
#endif
    fs::remove_all(fs::u8path(game + "ios"), ec), fs::remove_all(fs::u8path(game + "android"), ec), fs::remove_all(fs::u8path(game + "translation"), ec);

    // a file copied in by hand, installed at a start (installDroppedIpa - Vita and Patch alike): under the same lock - one
    // held, the file left for the next start (not even listed as tried); let go of, tried (a broken .ipa: listed, said once)
    put(game + "ios/broken.ipa");
    {
        const std::string lockFile = game + "cr2-prepare.lock";
#ifdef _WIN32
        std::ofstream holder(fs::u8path(lockFile));
        const bool held = holder.good();
#else
        const int holder = open(lockFile.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        const bool held = holder >= 0 && flock(holder, LOCK_EX | LOCK_NB) == 0;
#endif
        check(held, "fixture: the setup's lock held");
        check(!cr2::installDroppedIpa(g, game, true) && !has(game + "ios/.cr2.unpacked"), "a held lock: the dropped .ipa left for the next start");
#ifndef _WIN32
        if (holder >= 0) close(holder);
#endif
    }
    check(!cr2::installDroppedIpa(g, game, true) && read(game + "ios/.cr2.unpacked").find("broken.ipa") != std::string::npos, "let go of: the dropped .ipa tried");
    check(!has(game + "ios/.unpacked"), "the untagged record never written");
    fs::remove_all(fs::u8path(game + "ios"), ec);

    // an .ipa another port listed as dealt with (its .cro.unpacked - not its game), and an earlier build's untagged
    // ios/.unpacked, with no copy of CR2 in place: looked at once more - CR2's, it is unpacked; their lists untouched
    {
        const std::string ios = game + "ios/", ipa = ios + "cr2.ipa", name = "Payload/ChaosRings2enHD.app/CRDB.ios.mvgl";
        storedZip(ipa, {{name, "x"}});
        const std::string line = "cr2.ipa " + std::to_string(fs::file_size(fs::u8path(ipa), ec)) + "\n";
        write(ios + ".cro.unpacked", line.c_str()), write(ios + ".unpacked", line.c_str());
        // (CR2's own record naming another file whose name ends in this one's, of its size: no record of this one)
        write(ios + ".cr2.unpacked", ("xcr2.ipa" + line.substr(7)).c_str());
        cr2::SetupGame gi = g;
        gi.iosOk = [](const std::string& p) {
            std::error_code e;
            return fs::exists(fs::u8path(p) / "CRDB.ios.mvgl", e);
        };
        check(cr2::installDroppedIpa(gi, game, true) && has(ios + "ChaosRings2enHD.app/CRDB.ios.mvgl"), "an .ipa other lists name: CR2's, unpacked");
        check(read(ios + ".cr2.unpacked") == "xcr2.ipa" + line.substr(7) + line && !has(ios + "ChaosRings2enHD.app.cr2.part"),
              "listed in CR2's own record (xcr2.ipa there isn't cr2.ipa), nothing staged left");
        check(read(ios + ".cro.unpacked") == line && read(ios + ".unpacked") == line, "another port's and the untagged record untouched");
        check(!cr2::installDroppedIpa(gi, game, true), "the next start: nothing to do");
    }
    fs::remove_all(fs::u8path(game + "ios"), ec);

    struct Held { // (the setup's lock in a folder, held as another process holds it)
#ifdef _WIN32
        std::ofstream f;
        bool ok;
        explicit Held(const std::string& lock) : f(std::filesystem::u8path(lock)), ok(f.good()) {}
#else
        int fd;
        bool ok;
        explicit Held(const std::string& lock) : fd(open(lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644)), ok(fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0) {}
        ~Held() {
            if (fd >= 0) close(fd);
        }
#endif
    };
    // the profile folder a write may fall back on is locked too, before anything is written: held there - refused
    {
        const std::string profile = (root / "profile").u8string() + "/";
        fs::create_directories(fs::u8path(profile), ec);
        const Held held(profile + "cr2-prepare.lock");
        check(held.ok, "fixture: the profile folder's lock held");
        check(!cr2::runSetup(g, game, profile, out) && others(), "the profile folder's lock held: the game's own setup refused");
    }

    // a start with a carry cut short (the others in the .part, listed; CR2's copy still in place - no setup runs): the
    // dropped-Vita check puts the listed back (its copy decrypted already: nothing else done)
    fs::create_directories(fs::u8path(part), ec);
    listed("CR1.elf\nCRO\n"), move(t + "CR1.elf", part + "CR1.elf"), move(t + "CRO", part + "CRO");
    check(!cr2::installDroppedVita(g, game, out, true) && others() && !has(v + "PCSG00457.carried"), "a start puts a cut-short carry back");
    fs::remove_all(fs::u8path(part), ec);

#ifndef _WIN32
    // a publish that fails (a stale PCSG00457.old that can't be removed - its rename onto it refused): the carried put back
    {
        const std::string locked = v + "PCSG00457.old/locked/";
        put(locked + "x"), put(t + "CR2/before.txt");
        fs::permissions(fs::u8path(locked), fs::perms::owner_read | fs::perms::owner_exec, ec);
        const bool held = !std::ofstream(fs::u8path(locked + "probe")).good(); // (as root, nothing is held: the case can't be made)
        if (held) {
            check(prepare(dump, game) == 1, "a publish that fails: the setup fails as the folder's");
            check(others() && has(t + "CR2/before.txt"), "a failed publish: the others put back, the copy there before kept");
            check(!has(part) && !has(v + "PCSG00457.carried"), "a failed publish: nothing staged or listed left");
        } else std::printf("vita shared: the failed-publish case skipped (permissions not enforced here)\n");
        fs::permissions(fs::u8path(locked), fs::perms::owner_all, ec);
        fs::remove_all(fs::u8path(v + "PCSG00457.old"), ec), fs::remove(fs::u8path(t + "CR2/before.txt"), ec);
    }
#endif

    // --prepare's sweep, another port's (CRO-U's) carry cut short: CR1, CR2's own and CR3.self listed and carried, its
    // new CRO staged beside them - the listed go back, the staged CRO (its place taken) goes with the .part
    put(part + "CRO/new.txt"), listed("CR1\nCR2\nCR3.self\n");
    move(t + "CR1", part + "CR1"), move(t + "CR2", part + "CR2"), move(t + "CR3.self", part + "CR3.self");
    check(prepare("", game) == 0 && others() && has(t + "CR2/resources/CRDB.psp2.mvgl"), "another port's carry put back, CR2's own too");
    check(has(t + "CRO/marker.txt") && !has(t + "CRO/new.txt") && clean(), "its staged copy dropped, no list left");

    // ... cut short before any carry (mid-copy): no list - its staged copy, partial perhaps, never put in place, even
    // where that place is empty
    fs::remove(fs::u8path(t + "CR3.self"), ec);
    put(part + "CR3.self"), put(part + "CR2.elf");
    check(prepare("", game) == 0 && !has(t + "CR3.self") && !has(t + "CR2.elf") && clean(), "an unlisted staged copy left out of place");
    put(t + "CR3.self");

    // ... a list naming what isn't a trilogy entry (a path, another name): never read as one
    put(part + "eboot.bin"), listed("eboot.bin\n../eboot.bin\n/eboot.bin\nCR1/../eboot.bin\n");
    check(prepare("", game) == 0 && !has(t + "eboot.bin") && !has(v + "eboot.bin") && clean(), "only a trilogy entry's name is read from the list");

#ifndef _WIN32
    // ... a list there that can't be read (mode 000): what it names unknown - the .part and the list kept, --prepare 1
    {
        const std::string list = v + "PCSG00457.carried";
        fs::create_directories(fs::u8path(part), ec);
        listed("CR1.elf\n"), move(t + "CR1.elf", part + "CR1.elf");
        fs::permissions(fs::u8path(list), fs::perms::none, ec);
        if (!std::ifstream(fs::u8path(list)).is_open()) { // (as root it opens: the case can't be made)
            check(prepare("", game) == 1, "an unreadable carry list: --prepare stops");
            check(has(part + "CR1.elf") && has(list), "an unreadable carry list: the .part and the list kept");
        } else std::printf("vita shared: the unreadable-list case skipped (permissions not enforced here)\n");
        fs::permissions(fs::u8path(list), fs::perms::owner_read | fs::perms::owner_write, ec);
        check(prepare("", game) == 0 && others() && clean(), "readable again: the carried part put back");
    }
#endif

    // vita/PCSG00457.lock - the four ports' one lock for the shared folder - held (another port setting up there now):
    // a trilogy setup refused (--prepare 1, nothing replaced); a .part with its list is that run's, not a leftover - kept
    // at a start and by --prepare's sweep (not its failure); recovered once the lock is let go of
    {
        const Held shared(v + "PCSG00457.lock");
        check(shared.ok, "fixture: the trilogy's lock held");
        put(t + "CR2/before.txt");
        check(prepare(dump, game) == 1 && has(t + "CR2/before.txt") && others(), "the trilogy's lock held: the setup refused, nothing replaced");
        fs::create_directories(fs::u8path(part), ec);
        listed("CR1.elf\n"), move(t + "CR1.elf", part + "CR1.elf");
        check(!cr2::installDroppedVita(g, game, out, true) && has(part + "CR1.elf") && has(v + "PCSG00457.carried"), "the trilogy's lock held: a start leaves the .part");
        check(prepare("", game) == 0 && has(part + "CR1.elf") && has(v + "PCSG00457.carried"), "the trilogy's lock held: --prepare's sweep leaves the .part");
    }
    check(prepare("", game) == 0 && others() && clean(), "the trilogy's lock let go of: the carried part put back");
    fs::remove(fs::u8path(t + "CR2/before.txt"), ec);

    // ... cut short between publish's two renames: the copy aside as PCSG00457.old, a carried part in the .part
    fs::create_directories(fs::u8path(part), ec);
    listed("CR1.elf\n"), move(t + "CR1.elf", part + "CR1.elf"), move(noSlash(t), v + "PCSG00457.old");
    check(prepare("", game) == 0 && others() && has(t + "CR2/resources/CRDB.psp2.mvgl") && clean(), "carried parts back into the .old, the .old into place");

    // a list an earlier run couldn't remove, in a fresh game folder (no PCSG00457/): gone after a setup with nothing to carry
    {
        const std::string solo = (root / "solo").u8string() + "/";
        put(solo + "vita/PCSG00457.carried");
        check(prepare(dump, solo) == 0 && has(solo + "vita/PCSG00457/CR2/resources/CRDB.psp2.mvgl"), "the setup in a fresh folder");
        check(!has(solo + "vita/PCSG00457.carried"), "a stale list cleared by a setup with nothing to carry");
    }

    // an Android bundle in a shared android/ unpacked into CR2's own .cr2.apks/ only when it is CR2's (its OBB in it,
    // its package named - whole: another game's that extends it isn't): another game's .apks - its base.apk any game's
    // name - is left as it is, and doesn't make an Android copy. The untagged unpacked/ (CR3-U's, or an earlier build's)
    // is neither written, removed nor read
    {
        const std::string a = (root / "bundles").u8string() + "/android/";
        write(a + "main.212.com.square_enix.chaosrings2gp.obb", "obb");
        write(a + "unpacked/base.apk", "cr3"); // (CR3-U's, as its own build leaves it)
        storedZip(a + "other.apks", {{"base.apk", "other"}, {"meta.sai_v2.json", "{\"package\":\"com.square_enix.chaosrings2gpro\"}"}});
        check(!cr2::androidBundleOk(noSlash(a)), "another game's .apks beside CR2's OBB isn't CR2's Android release");
        check(cr2::unpackAndroidBundles(noSlash(a)) && !has(a + ".cr2.apks/base.apk"), "another game's .apks not unpacked");
        std::vector<uint8_t> got;
        check(!cr2::androidFile(a + "main.212.com.square_enix.chaosrings2gp.obb", "base.apk", got), "the untagged unpacked/ not read");
        storedZip(a + "cr2.apks", {{"base.apk", "cr2"}, {"meta.sai_v2.json", "{\"package\":\"com.square_enix.chaosrings2gp\"}"}});
        check(cr2::androidBundleOk(noSlash(a)), "CR2's .apks (its metadata names the package) with the OBB is");
        check(cr2::unpackAndroidBundles(noSlash(a)) && read(a + ".cr2.apks/base.apk") == "cr2" && !has(a + ".cr2.apks/base.apk.cr2.part"),
              "CR2's .apks unpacked into .cr2.apks/, the other's base.apk not over it, nothing staged left");
        check(cr2::androidFile(a + "main.212.com.square_enix.chaosrings2gp.obb", "base.apk", got) && std::string(got.begin(), got.end()) == "cr2",
              "the game reads CR2's .cr2.apks/, not unpacked/");
        check(read(a + "unpacked/base.apk") == "cr3" && fs::directory_iterator(fs::u8path(a + "unpacked")) != fs::directory_iterator(),
              "the untagged unpacked/ left as it was");
        int inUnpacked = 0;
        for (const auto& e : fs::directory_iterator(fs::u8path(a + "unpacked"), ec)) (void)e, ++inUnpacked;
        check(inUnpacked == 1, "nothing written into the untagged unpacked/");
    }

    // whose copy vita/ holds: any port's staged copy (CR2 carried into the trilogy's PCSG00457.part/), another's set
    // aside, a hidden one (CRO-U unpacking the trilogy) aren't CR2's copy; its own set aside is (a setup puts it back)
    {
        const std::string staged = (root / "staged").u8string() + "/", sv = staged + "vita/";
        for (const char* d : {"PCSG00457.part/CR2/", "Other.cro.old/CR2/", ".cro.unpack/app/PCSG00457/CR2/", "PCSG00498.cro.part/"})
            put(sv + d + "resources/CRDB.psp2.mvgl");
        check(!haveCopy(staged), "another port's staged or set-aside copy isn't CR2's copy");
        cr2::SetupResult none;
        check(!cr2::installDroppedVita(g, staged, none, true) && !has(sv + "PCSG00498") && !has(sv + "PCSG00457/CR2"), "nor installed from at a start");
        put(sv + "PCSG00498.cr2.old/resources/CRDB.psp2.mvgl");
        check(haveCopy(staged), "CR2's own set-aside copy is");
    }

    // ... a PCSG00457/ without CR2 in it isn't CR2's
    {
        const std::string other = (root / "other").u8string() + "/";
        for (const char* f : {"CR1/resources/CRDB.psp2.mvgl", "CRO/resources/CRDB.psp2.mvgl", "CR3.self", "CR1.self"}) put(other + "vita/PCSG00457/" + f);
        check(!haveCopy(other), "the other games' trilogy folder isn't CR2's copy");
        check(prepare("", other) == 2, "--prepare with no copy given: none there");
        put(other + "vita/PCSG00457/CR2/resources/CRDB.psp2.mvgl");
        check(haveCopy(other), "with CR2's folder in it, it is");
    }
    fs::remove_all(root, ec);
    std::printf("vita shared: %d problems\n", problems);
    return problems ? 1 : 0;
}
