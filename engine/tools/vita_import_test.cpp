// Synthetic exports only. These tests need no game assets or display server.
#include "platform/vita_import_ui.hpp"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#ifdef _WIN32
#include <process.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef CR_HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

using namespace vitaimport;
void check(bool good, const char *message) {
    if (!good)
        throw Error(message);
}
template <class F> void rejects(F f) {
    bool failed = false;
    try {
        f();
    } catch (const std::exception &) {
        failed = true;
    }
    check(failed, "Invalid input was accepted");
}
void put(Bytes &b, size_t p, uint32_t n, int bytes = 4) {
    for (int k = 0; k < bytes; ++k)
        b.at(p + size_t(k)) = uint8_t(n >> (8 * k));
}
void saveBinary(const fs::path &p, Bytes b) {
    put(b, 2, 0x3f6, 2);
    put(b, 0, crc(b), 2);
    write(p, std::string(reinterpret_cast<const char *>(b.data()), b.size()));
}
std::string content(const fs::path &p) {
    const Bytes b = read(p);
    return {b.begin(), b.end()};
}
// a converted save without its `saved` line: each prepare stamps it with the second it ran in
std::string unstamped(std::string s) {
    const size_t at = s.find("\nsaved ");
    return at == std::string::npos ? s : s.erase(at, s.find('\n', at + 1) - at);
}
std::string zip(const std::string &s) {
    std::string out(compressBound(uLong(s.size())), '\0');
    uLongf n = uLongf(out.size());
    check(compress(reinterpret_cast<Bytef *>(out.data()), &n, reinterpret_cast<const Bytef *>(s.data()),
                   uLong(s.size())) == Z_OK,
          "compress");
    out.resize(n);
    return out;
}
Bytes encoded(const std::string &json, bool compressed) {
    std::string body;
    const std::string key = "mediavision";
    for (unsigned char c : json)
        for (int n : {int(c >> 4), int(c & 15)})
            body += char(((n ^ key[body.size() % key.size()]) - 1) & 255);
    if (compressed) {
        const std::string z = zip(body);
        Bytes prefix(20);
        std::memcpy(prefix.data(), "^q7@#=0TmLx3MC5$", 16);
        put(prefix, 16, uint32_t(z.size()));
        body = std::string(prefix.begin(), prefix.end()) + z;
    }
    Bytes out(4);
    put(out, 0, uint32_t(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}
#ifdef CR_HAVE_LIBARCHIVE
// an export's archive as a phone's user would pack it: zip or 7z, its entries' names as given (a link's
// data its target)
struct Packed {
    std::string name, data;
    bool link = false;
};
void pack(const fs::path &p, const std::vector<Packed> &entries, bool sevenZip = false) {
    archive *a = archive_write_new();
    check(a && (sevenZip ? archive_write_set_format_7zip(a) : archive_write_set_format_zip(a)) == ARCHIVE_OK, "archive format");
    check(archive_write_open_filename(a, p.u8string().c_str()) == ARCHIVE_OK, "archive open");
    for (const auto &en : entries) {
        archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, en.name.c_str());
        archive_entry_set_perm(e, 0644);
        if (en.link) {
            archive_entry_set_filetype(e, AE_IFLNK);
            archive_entry_set_symlink(e, en.data.c_str());
            archive_entry_set_size(e, 0);
        } else {
            archive_entry_set_filetype(e, AE_IFREG);
            archive_entry_set_size(e, la_int64_t(en.data.size()));
        }
        check(archive_write_header(a, e) == ARCHIVE_OK, "archive entry");
        if (!en.link && !en.data.empty())
            check(archive_write_data(a, en.data.data(), en.data.size()) == la_ssize_t(en.data.size()), "archive data");
        archive_entry_free(e);
    }
    check(archive_write_close(a) == ARCHIVE_OK, "archive close");
    archive_write_free(a);
}
// an export whose save comes after `pad` zero bytes in notes.dat (written a MB at a time): what passing over notes.dat
// decodes - all of it, in a solid 7z
void packPadded(const fs::path &p, uint64_t pad, const std::string &save, bool sevenZip) {
    archive *a = archive_write_new();
    check(a && (sevenZip ? archive_write_set_format_7zip(a) : archive_write_set_format_zip(a)) == ARCHIVE_OK, "archive format");
    if (sevenZip) // (one solid folder still; deflate: quicker to make than LZMA)
        check(archive_write_set_format_option(a, "7zip", "compression", "deflate") == ARCHIVE_OK, "archive compression");
    check(archive_write_open_filename(a, p.u8string().c_str()) == ARCHIVE_OK, "archive open");
    const std::string zeros(1u << 20, '\0');
    for (const auto &[name, size] : {std::pair<const char *, uint64_t>{"PCSG00457/notes.dat", pad}, {"PCSG00457/SAVEDATA0031.bin", save.size()}}) {
        archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, name);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_size(e, la_int64_t(size));
        check(archive_write_header(a, e) == ARCHIVE_OK, "archive entry");
        if (size == pad)
            for (uint64_t left = pad; left;) {
                const size_t n = size_t(std::min<uint64_t>(left, zeros.size()));
                check(archive_write_data(a, zeros.data(), n) == la_ssize_t(n), "archive data");
                left -= n;
            }
        else
            check(archive_write_data(a, save.data(), save.size()) == la_ssize_t(save.size()), "archive data");
        archive_entry_free(e);
    }
    check(archive_write_close(a) == ARCHIVE_OK, "archive close");
    archive_write_free(a);
}
// an archive refused with its own reason
template <class F> void refuses(F f, const std::string &why) {
    try {
        f();
    } catch (const std::exception &e) {
        check(std::string(e.what()).find(why) != std::string::npos, e.what());
        return;
    }
    check(false, ("Archive accepted: " + why).c_str());
}
// an archive import's folders left under the profile's
int leftovers(const fs::path &d) {
    int n = 0;
    for (const auto &f : fs::directory_iterator(d))
        n += f.path().filename().u8string().rfind(".vita-import-archive-", 0) == 0;
    return n;
}
#endif
// An import the app is stopped in: a child run of this test puts `stopAfter` of these in place, then
// ends at once - no rollback, no cleanup -, as a process killed there would
Plan interruptedPlan() {
    Plan p;
    p.slots = 3;
    p.files = {{"save1.txt", "new 1"}, {"save2.txt", "new 2"}, {"save3.txt", "new 3"}, {"vita-slot1.json", "{\"new\":1}"}};
    return p;
}
int interruptedChild(const std::string &dest, int stopAfter) {
    install(interruptedPlan(), dest, [&](size_t placed) {
        if (int(placed) == stopAfter)
            std::_Exit(7);
    });
    return 0;
}
// the child run with its arguments as they are - no shell between: a path holding $, %, ` or quotes reaches it whole -;
// its exit status (7: it stopped where it was asked to), -1 if it didn't run
int installStopped(const char *self, const fs::path &dest, int stopAfter) {
    const std::string to = dest.u8string(), after = std::to_string(stopAfter);
#ifdef _WIN32
    // (_spawnv joins its arguments with spaces: each quoted - a path holds no '"', and this one ends in no '\')
    const std::string exe = "\"" + std::string(self) + "\"", where = "\"" + to + "\"";
    const char *args[] = {exe.c_str(), "--interrupted-install", where.c_str(), after.c_str(), nullptr};
    return int(_spawnv(_P_WAIT, self, args));
#else
    const pid_t child = fork();
    if (child < 0)
        return -1;
    if (child == 0) {
        execl(self, self, "--interrupted-install", to.c_str(), after.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0)
        if (errno != EINTR)
            return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
// an import's entries left in a profile (stages, markers, a marker's second name, kDone) - the lock aside (CRO-U a82d667)
int importLeft(const fs::path &d) {
    int n = 0;
    for (const auto &f : fs::directory_iterator(d)) {
        const std::string name = f.path().filename().u8string();
        n += name.rfind(".vita-import", 0) == 0 && name != kLock;
    }
    return n;
}
fs::path only(const fs::path &d, const std::string &prefix) {
    fs::path found;
    for (const auto &f : fs::directory_iterator(d))
        if (f.is_directory() && f.path().filename().u8string().rfind(prefix, 0) == 0)
            found = f.path();
    return found;
}
int main(int argc, char **argv) {
    if (argc == 4 && std::string(argv[1]) == "--interrupted-install")
        return interruptedChild(argv[2], std::atoi(argv[3]));
    const fs::path root = fs::temp_directory_path() / ("vita-import-test-" + unique());
    try {
        fs::create_directories(root);
        for (const auto &title : {"PCSG00497", "PCSG00499", "PCSG00498", "PCSG00457"})
            fs::create_directory(root / title);
        Bytes first(0xc24), omega(0x1558), second(0x910), sys(0x98);
        for (int c = 0; c < 8; ++c)
            put(first, 0x320 + size_t(c) * 0x4c + 0x48, 100, 2);
        first[0xc14] = 1;
        put(first, 4, 36);
        put(first, 8, 195165);
        for (int c = 0; c < 10; ++c)
            put(omega, 0x4a4 + size_t(c) * 0x4c + 0x48, 1, 2);
        omega[0x1546] = omega[0x1547] = omega[0x1548] = 1;
        omega[0x24 + 0x1004 / 8] |= 1 << (0x1004 % 8);
        saveBinary(root / "PCSG00497/SAVEDATA0001.bin", first);
        saveBinary(root / "PCSG00499/SAVEDATA0011.bin", omega);
        write(root / "PCSG00499/SAVEDATA0012.bin", "broken suspend");
        put(second, 0x5f0, 1);
        put(second, 0x5f4, 2);
        for (const auto &[at, volume] : {std::pair<size_t, float>{0x80, 80.f}, {0x84, 60.f}, {0x88, 40.f}}) { // (Cr3OptionData's floats)
            uint32_t bits;
            std::memcpy(&bits, &volume, 4);
            put(sys, at, bits);
        }
        put(sys, 0x8c, 2), sys[0x90] = 1, sys[0x91] = 2; // (the language, the screen, the quality)
        saveBinary(root / "PCSG00498/SAVEDATA0020.bin", sys);
        saveBinary(root / "PCSG00498/SAVEDATA0021.bin", second);
        const std::string json =
            R"({"flags":[5],"vipTime":1,"vipTime":2,"name":"\u65e5\u672c\u8a9e \ud83d\ude00","savedata":{"main_parties":[1,2,3,4,5],"field":{"nDungeonNum":9,"nAreaNum":1,"vPosition":[1,2,3],"qRotation":[0,0,0,1]}},"profile":{"teamLevel":139}})";
        for (bool compressed : {false, true}) {
            Bytes b = encoded(json, compressed);
            b.insert(b.end(), {'o', 'l', 'd'}); // stale tail from the original writer is outside its payload
            check(cr3Document(b) == json, "CR3 encoding or payload boundary");
            check(JsonParser(cr3Document(b)).parse()["vipTime"].n() == 2, "Original duplicate JSON fields");
            b.resize(12);
            rejects([&] { cr3Document(b); });
        }
        const Bytes third = encoded(json, true);
        write(root / "PCSG00457/SAVEDATA0031.bin", std::string(third.begin(), third.end()));
        check(prepare(root.u8string(), "cr1").files.at("save1.dat").find("play 129795.165") != std::string::npos,
              "Completed hours lost");
        auto op = prepare(root.u8string(), "omega");
        check(op.slots == 2 && op.warnings.size() == 1, "Optional bad suspend must be skipped");
        check(op.files.at("save1.dat").find("noencounters 1 0 0 0") != std::string::npos, "Omega encounter switch");
        check(op.files.at("save1.dat").find("scenario_genes 1") != std::string::npos, "Omega local genes");
        auto sp = prepare((root / "PCSG00498").u8string(), "cr2");
        check(sp.files.at("system.txt").find("options 2 2 80 60 40") != std::string::npos, "CR2 Vita system options");
        check(sp.files.at("save1.txt").find("options 2 2 80 60 40") != std::string::npos, "CR2 Vita save options");
        check(sp.files.at("cont.txt").empty(), "No continue data without a suspend");
        check(prepare(root.u8string(), "cr3").files.at("save1.txt").find("area d0502") != std::string::npos,
              "CR3 dungeon mapping");
        for (const std::string game : {"cr1", "omega", "cr2", "cr3"}) {
            const fs::path dest = root / fs::u8path(game + "-profile-\xc3\xa9");
            fs::create_directory(dest);
            const auto plan = prepare(root.u8string(), game);
            for (const auto &[name, data] : plan.files) {
                (void)data;
                write(dest / name, "previous " + name);
            }
            write(dest / "settings.ini", "keep settings");
            Session ui;
            ui.game = game;
            ui.prepareFolder(root.u8string());
            check(ui.state == Session::Confirm && ui.focus == 1, "Confirmation must default to No");
            ui.answer(false, dest.u8string());
            check(!ui.active(), "Cancel must close confirmation");
            for (const auto &[name, data] : plan.files) {
                (void)data;
                check(content(dest / name) == "previous " + name, "Cancel modified saves");
            }
            ui.prepareFolder(root.u8string());
            ui.answer(true, dest.u8string());
            check(ui.state == Session::Result && ui.succeeded, "Import result");
            fs::path backup;
            for (const auto &f : fs::directory_iterator(dest))
                if (f.path().filename().u8string().find("vita-backup-") == 0)
                    backup = f.path();
            check(!backup.empty(), "Missing backup");
            for (const auto &[name, data] : plan.files) {
                check(unstamped(content(dest / name)) == unstamped(data), "Incorrect installed save");
                check(content(backup / name) == "previous " + name, "Backup lost old save");
            }
            check(content(dest / "settings.ini") == "keep settings", "Unrelated profile file changed");
            ui.answer(false, dest.u8string());
            check(!ui.active(), "Result acknowledgement");
            ui.prepareFolder((root / "missing").u8string());
            check(ui.state == Session::Result && !ui.succeeded, "Invalid folder must give an error");
            std::cout << game << ": confirmation, cancel, import, backup, result, invalid folder passed\n";
        }
#ifdef CR_HAVE_LIBARCHIVE
        { // Android's import: the export's folder packed as an archive (CR2's manual and suspend saves, CR3's)
            const std::string manual = content(root / "PCSG00498/SAVEDATA0021.bin"), system = content(root / "PCSG00498/SAVEDATA0020.bin"),
                              cr3 = content(root / "PCSG00457/SAVEDATA0031.bin");
            const fs::path zipped = root / "export.zip", sevened = root / "export.7z", unpacked = root / "unpacked";
            pack(zipped, {{"../x/SAVEDATA0021.bin", "escaped"},
                          {"/abs/SAVEDATA0023.bin", "absolute"},
                          {"C:/drive/SAVEDATA0020.bin", "drive"},
                          {"PCSG00498/notes.txt", "not a save"},
                          {"PCSG00498/SAVEDATA0021.bin.bak", "not a save"},
                          {"PCSG00498/SAVEDATA0022.bin", "/etc/passwd", true},
                          {"PCSG00498/SAVEDATA0020.bin", system},
                          {"PCSG00498/SAVEDATA0021.bin", manual},
                          {"PCSG00457\\SAVEDATA0031.bin", cr3}});
            fs::create_directory(unpacked);
            const auto names = unpackSaves(zipped.u8string(), unpacked.u8string());
            check(names == std::vector<std::string>{"SAVEDATA0020.bin", "SAVEDATA0021.bin", "SAVEDATA0031.bin"}, "Only the archive's saves unpacked");
            int files = 0;
            for (const auto &f : fs::directory_iterator(unpacked))
                files += f.path().filename() == "SAVEDATA0020.bin" || f.path().filename() == "SAVEDATA0021.bin" || f.path().filename() == "SAVEDATA0031.bin" ? 1 : 100;
            check(files == 3 && content(unpacked / "SAVEDATA0020.bin") == system && content(unpacked / "SAVEDATA0021.bin") == manual && content(unpacked / "SAVEDATA0031.bin") == cr3,
                  "Unpacked saves flat and whole");
            check(!fs::exists(root / "x") && !fs::exists(root / "SAVEDATA0021.bin") && !fs::exists(root / "abs"),
                  "Archive entry escaped its folder");
            pack(sevened, {{"SAVEDATA0020.bin", system}, {"SAVEDATA0021.bin", manual}}, true);
            fs::remove_all(unpacked);
            fs::create_directory(unpacked);
            check(unpackSaves(sevened.u8string(), unpacked.u8string()).size() == 2 && content(unpacked / "SAVEDATA0021.bin") == manual,
                  "A 7z export's save");

            const fs::path profile = root / "archive-profile";
            fs::create_directories(profile / ".vita-import-archive-stale");
            const Plan fromArchive = prepareArchive(zipped.u8string(), profile.u8string(), "cr2");
            const Plan fromFolder = prepare(root.u8string(), "cr2");
            check(fromArchive.slots == fromFolder.slots && fromArchive.warnings.empty() && // (the suspend a link: not taken)
                      unstamped(fromArchive.files.at("save1.txt")) == unstamped(fromFolder.files.at("save1.txt")),
                  "Archive import prepared as the folder's");
            check(prepareArchive(zipped.u8string(), profile.u8string(), "cr3").files.at("save1.txt").find("area d0502") != std::string::npos,
                  "Archive import of another game's save");
            check(leftovers(profile) == 0, "Archive import folder left behind");
            { // (another run's preparation under way - the profile's import lock held, its folder there -: refused, its folder kept)
                const ImportLock other(profile);
                check(other.held, "The import lock taken");
                fs::create_directories(profile / ".vita-import-archive-another-run");
                rejects([&] { prepareArchive(zipped.u8string(), profile.u8string(), "cr3"); });
                check(fs::exists(profile / ".vita-import-archive-another-run"), "Another run's archive preparation swept");
            }
            fs::remove_all(profile / ".vita-import-archive-another-run");
            Session ui;
            ui.game = "cr2";
            ui.scratch = profile.u8string();
            ui.prepareArchivePick(sevened.u8string());
            check(ui.state == Session::Confirm && ui.plan.slots == fromFolder.slots, "Archive import confirmation");
            ui.cancel();
            const fs::path none = root / "none.zip", broken = root / "broken.zip", twice = root / "twice.zip",
                           large = root / "large.zip", many = root / "many.zip";
            pack(none, {{"PCSG00498/notes.txt", "not a save"}});
            ui.prepareArchivePick(none.u8string());
            check(ui.state == Session::Result && ui.message.find("No Vita or iOS saves") != std::string::npos, "Archive without saves");
            pack(none, {{"PCSG00497/SAVEDATA0001.bin", "another game's"}});
            ui.prepareArchivePick(none.u8string());
            check(ui.state == Session::Result && ui.message.find("SAVEDATA0021") != std::string::npos, "Archive without this game's saves");
            write(broken, "not an archive");
            ui.prepareArchivePick(broken.u8string());
            check(ui.state == Session::Result && ui.message.find("The archive can't be read") != std::string::npos, "Broken archive");
            const fs::path empty = root / "empty.zip";
            write(empty, "");
            ui.prepareArchivePick(empty.u8string());
            check(ui.state == Session::Result && !ui.succeeded, "Empty archive");
            ui.prepareArchivePick((root / "missing.zip").u8string());
            check(ui.state == Session::Result && !ui.succeeded, "Missing archive");
            ui.scratch.clear();
            ui.prepareArchivePick(sevened.u8string());
            check(ui.state == Session::Result && !ui.succeeded, "Archive without a profile folder");
            check(leftovers(profile) == 0, "Failed archive import folder left behind");
            pack(twice, {{"a/SAVEDATA0021.bin", manual}, {"b/SAVEDATA0021.bin", manual}});
            refuses([&] { prepareArchive(twice.u8string(), profile.u8string(), "cr2"); }, "twice");
            pack(large, {{"SAVEDATA0021.bin", std::string(9u << 20, '\0')}});
            refuses([&] { prepareArchive(large.u8string(), profile.u8string(), "cr2"); }, "too large for a save");
            std::vector<Packed> saves;
            for (int n = 0; n < 65; ++n) {
                char name[17];
                std::snprintf(name, sizeof name, "SAVEDATA%04d.bin", 1000 + n);
                saves.push_back({name, "x"});
            }
            pack(many, saves);
            refuses([&] { prepareArchive(many.u8string(), profile.u8string(), "cr2"); }, "too many saves");
            // (what isn't a save, as decoded, bounded too: a small archive's gigabytes of padding before its save refused)
            const fs::path padded = root / "padded.7z";
            packPadded(padded, 1u << 20, cr3, true);
            fs::remove_all(unpacked);
            fs::create_directory(unpacked);
            check(unpackSaves(padded.u8string(), unpacked.u8string()).size() == 1, "A save after a MB of padding");
            packPadded(padded, (256u << 20) + 1, cr3, true);
            check(fs::file_size(padded) < (1u << 20), "the padded 7z is small");
            refuses([&] { prepareArchive(padded.u8string(), profile.u8string(), "cr3"); }, "too much besides saves");
            check(leftovers(profile) == 0, "Refused archive import folder left behind");
            std::cout << "archive: saves only, flat, 7z, prepared, folder removed, refusals passed\n";
        }
        { // iOS saves packed together: CR1's and Omega's data.dat, one name, each found by its own game
            const fs::path zipped = root / "ios.zip", profile = root / "ios-archive-profile";
            const Bytes plain = encoded(json, false);
            fs::create_directory(profile);
            saveBinary(root / "packed-cr1", first);
            saveBinary(root / "packed-omega", omega);
            pack(zipped, {{"saves/CR1/data.dat", content(root / "packed-cr1")},
                          {"saves/Omega/data.dat", content(root / "packed-omega")},
                          {"__MACOSX/saves/CR3/._data002.bin", "not a save"},
                          {"saves/CR3/data002.bin", std::string(plain.begin() + 4, plain.end())}});
            check(prepareArchive(zipped.u8string(), profile.u8string(), "cr1").slots == 1, "iOS CR1 save from an archive");
            check(prepareArchive(zipped.u8string(), profile.u8string(), "omega").slots == 2, "iOS Omega save from an archive");
            check(prepareArchive(zipped.u8string(), profile.u8string(), "cr3").files.count("save2.txt") == 1, "iOS CR3 save from an archive");
            rejects([&] { prepareArchive(zipped.u8string(), profile.u8string(), "cr2"); });
            check(leftovers(profile) == 0, "iOS archive import folder left behind");
            std::cout << "archive: iOS saves passed\n";
        }
#endif
        { // iOS saves: the Vita's records under the apps' own names, CR3's the text alone - in the parent of several games' folders
            const fs::path ios = root / "ios", docs = ios / "CR1 backup" / "Documents";
            fs::create_directories(docs);
            for (const char *name : {"Omega", "CR2", "CR3"})
                fs::create_directory(ios / name);
            Bytes later = first, dante = omega;
            put(later, 4, 40);
            saveBinary(docs / "data.dat", first);
            saveBinary(docs / "cont.dat", later);
            // (Omega's record 2, the scenario in play's Dante - 6 -, starts at 32: 78 is 46 levels' growth, not 58 - what the port adds back)
            const size_t record = 0x4a4 + 2 * 0x4c;
            put(dante, record + 0x48, 78, 2);
            put(dante, record + 0xc, 480);
            for (size_t stat : {0x16, 0x1c, 0x20, 0x24, 0x28})
                put(dante, record + stat, 50, 2);
            saveBinary(ios / "Omega" / "data.dat", dante);
            saveBinary(ios / "CR2" / "system.dat", sys);
            saveBinary(ios / "CR2" / "game.dat", second);
            const Bytes plain = encoded(json, false);
            write(ios / "CR3" / "data002.bin", std::string(plain.begin() + 4, plain.end()));
            for (const fs::path &from : {ios, ios / "CR1 backup", docs}) {
                const Plan p = prepare(from.u8string(), "cr1");
                check(p.slots == 1 && p.warnings.empty() &&
                          unstamped(p.files.at("save1.dat")) == unstamped(prepare(root.u8string(), "cr1").files.at("save1.dat")),
                      "iOS CR1 manual save");
                check(p.files.at("resume.dat").find("play 144195.165") != std::string::npos, "iOS CR1 suspend save");
            }
            const std::string dantes = prepare(ios.u8string(), "omega").files.at("save1.dat");
            const size_t at = dantes.find("\nparty 6 78 ");
            check(at != std::string::npos && dantes.substr(at, dantes.find('\n', at + 1) - at + 1).find(" 20 4 4 4 4 4\n") != std::string::npos,
                  "Omega's growth counted from the record's start level");
            const Plan two = prepare(ios.u8string(), "cr2"), vitaTwo = prepare(root.u8string(), "cr2");
            check(two.files.size() == vitaTwo.files.size(), "iOS CR2 files");
            for (const auto &[name, data] : two.files)
                check(unstamped(data) == unstamped(vitaTwo.files.at(name)), "iOS CR2 save");
            const Plan three = prepare(ios.u8string(), "cr3");
            check(three.slots == 1 && !three.files.count("save1.txt") && three.files.at("ios-slot2.json") == json &&
                      three.files.at("save2.txt") == prepare(root.u8string(), "cr3").files.at("save1.txt"),
                  "iOS CR3's data002.bin is slot 2");
            rejects([&] { prepare((ios / "Omega").u8string(), "cr1"); }); // (its data.dat another game's)
            rejects([&] { prepare((ios / "CR2").u8string(), "cr3"); });
            fs::create_directory(ios / "CR2 older");
            fs::copy_file(ios / "CR2" / "game.dat", ios / "CR2 older" / "game.dat");
            rejects([&] { prepare(ios.u8string(), "cr2"); }); // (which of the two isn't known)
            std::cout << "iOS: the four games' saves, their folders, another game's and two of one refused passed\n";
        }
        // A destination conflict fails before the commit and preserves existing saves.
        const fs::path dest = root / "rollback";
        fs::create_directory(dest);
        write(dest / "save1.txt", "old");
        Plan bad;
        bad.files = {{"save1.txt", "new"}, {"save2.txt", "new2"}};
        fs::create_directory(dest / "save2.txt");
        rejects([&] { install(bad, dest.u8string()); });
        check(content(dest / "save1.txt") == "old", "Failed installation changed saves");
        bad.files = {{"../outside", "invalid"}};
        rejects([&] { install(bad, dest.u8string()); });
        check(!fs::exists(root / "outside"), "Output path escaped profile");
        // An import stopped after some files are in place (the app killed there): the next start finishes it
        // from the stage, the previous saves kept in the backup. A staged file not the one the marker records
        // is never put in place - nor anything else of it -, and the marker stays
        for (int stopAfter : {1, 2, 4}) {
            // (a $ in its name: a shell would have made it another path - the child was run as it is)
            const fs::path cut = root / ("interrupted-$USER-" + std::to_string(stopAfter));
            fs::create_directory(cut);
            for (const char *name : {"save1.txt", "save2.txt", "save3.txt"})
                write(cut / name, std::string("old ") + name);
            check(installStopped(argv[0], cut, stopAfter) == 7, "The interrupted import didn't stop where it was asked to");
            check(fs::exists(cut / kPending), "An interrupted import left no marker");
            const fs::path backup = only(cut, "vita-backup-"), stage = only(cut, ".vita-import-");
            check(!backup.empty() && !stage.empty(), "An interrupted import's backup and stage");
            check(content(cut / "save1.txt") == "new 1" && (stopAfter == 4 || content(cut / "save3.txt") == "old save3.txt"),
                  "The interruption came after the files asked for");
            const Resumed r = resume(cut.u8string());
            check(r.outcome == Resumed::Finished, "The next start didn't finish an interrupted import");
            for (const auto &[name, data] : interruptedPlan().files)
                check(content(cut / name) == data, "A finished import's file not the imported one");
            check(!fs::exists(cut / kPending) && !fs::exists(stage), "A finished import's marker or stage left");
            for (const char *name : {"save1.txt", "save2.txt", "save3.txt"})
                check(content(backup / name) == std::string("old ") + name, "A finished import's backup changed");
            check(resume(cut.u8string()).outcome == Resumed::None, "A finished import resumed again");
        }
        {
            const fs::path cut = root / "interrupted-bad-stage";
            fs::create_directory(cut);
            for (const char *name : {"save1.txt", "save2.txt", "save3.txt"})
                write(cut / name, std::string("old ") + name);
            check(installStopped(argv[0], cut, 1) == 7, "The interrupted import didn't stop where it was asked to");
            const fs::path backup = only(cut, "vita-backup-"), stage = only(cut, ".vita-import-");
            check(!stage.empty(), "An interrupted import's stage");
            write(stage / "save3.txt", "new"); // (cut short: a stage written partly)
            const Resumed half = resume(cut.u8string());
            check(half.outcome == Resumed::Partial && half.placed == 1 && fs::path(fs::u8path(half.backup)) == backup,
                  "A partly staged file was taken, or the import's half in place not told (how many, the backup)");
            check(content(cut / "save2.txt") == "old save2.txt" && content(cut / "save3.txt") == "old save3.txt" &&
                      !fs::exists(cut / "vita-slot1.json"),
                  "An unfinishable import put files in place");
            check(fs::exists(cut / kPending) && content(backup / "save2.txt") == "old save2.txt",
                  "An unfinishable import's marker or backup removed");
            write(stage / "save3.txt", "old 3"); // (its size, other bytes)
            check(resume(cut.u8string()).outcome == Resumed::Partial && content(cut / "save2.txt") == "old save2.txt",
                  "A staged file of other bytes was taken");
            fs::remove(stage / "save3.txt");
            check(resume(cut.u8string()).outcome == Resumed::Partial, "A missing staged file was passed over");
            // (the desktop tool's marker: no stage named - left alone)
            const fs::path tool = root / "interrupted-tool";
            fs::create_directory(tool);
            write(tool / "save1.txt", "old");
            write(tool / kPending, "{\"backup\": null, \"outputs\": [\"save1.txt\"]}\n");
            check(resume(tool.u8string()).outcome == Resumed::Failed && fs::exists(tool / kPending) &&
                      content(tool / "save1.txt") == "old",
                  "The desktop tool's marker was acted on");
        }
        {
            auto stopped = [&](const char *name) { // (an import stopped after its first file, save1.txt)
                const fs::path cut = root / name;
                fs::create_directory(cut);
                for (const char *n : {"save1.txt", "save2.txt", "save3.txt"})
                    write(cut / n, std::string("old ") + n);
                check(installStopped(argv[0], cut, 1) == 7, "The interrupted import didn't stop where it was asked to");
                return cut;
            };
            // a slot saved since the import began (a start that couldn't finish it, then play): never replaced by it
            const fs::path saved = stopped("interrupted-saved-since");
            write(saved / "save2.txt", "played since");
            check(resume(saved.u8string()).outcome == Resumed::Partial && content(saved / "save2.txt") == "played since" &&
                      content(saved / "save3.txt") == "old save3.txt" && fs::exists(saved / kPending),
                  "A save made since the import began was replaced by it");
            write(saved / "save2.txt", "old save2.txt"); // (as the import found it: the backup's)
            check(resume(saved.u8string()).outcome == Resumed::Finished && content(saved / "save2.txt") == "new 2",
                  "A slot as the import found it wasn't finished");
            // a slot the import backed up, deleted since (a start that couldn't finish it, then the title's Delete): not
            // put back by it - the import replaces in one step, so a backed-up slot found gone was deleted, not cut short
            const fs::path deleted = stopped("interrupted-deleted-since");
            fs::remove(deleted / "save2.txt");
            check(resume(deleted.u8string()).outcome == Resumed::Partial && !fs::exists(deleted / "save2.txt") &&
                      content(deleted / "save3.txt") == "old save3.txt" && fs::exists(deleted / kPending),
                  "A slot deleted since the import began was put back by it");
            // an import that put every file in place but couldn't remove its marker, recorded finished (kDone: the marker's
            // bytes): the next start only removes the marker, the record and the stage - a slot saved since kept, not
            // taken for a half-finished import
            const fs::path recorded = root / "interrupted-recorded-finished";
            fs::create_directory(recorded);
            for (const char *n : {"save1.txt", "save2.txt", "save3.txt"})
                write(recorded / n, std::string("old ") + n);
            check(installStopped(argv[0], recorded, 4) == 7, "The interrupted import didn't stop where it was asked to");
            write(recorded / kDone, content(recorded / kPending));
            write(recorded / "save2.txt", "played since");
            const Resumed finishedBefore = resume(recorded.u8string());
            check(finishedBefore.outcome == Resumed::Finished && content(recorded / "save2.txt") == "played since" &&
                      !fs::exists(recorded / kPending) && !fs::exists(recorded / kDone) &&
                      only(recorded, ".vita-import-").empty(),
                  "An import recorded finished not just cleaned up at the next start");
            // a finished record of other bytes (an earlier import's, left over): not this marker's
            const fs::path staleDone = stopped("interrupted-stale-done");
            write(staleDone / kDone, "{\"another\": 1}\n");
            write(staleDone / "save2.txt", "played since");
            check(resume(staleDone.u8string()).outcome == Resumed::Partial && fs::exists(staleDone / kPending),
                  "Another marker's finished record taken for this one's");
            // the desktop tool's marker, recorded finished by the tool: removed, its files as they are
            const fs::path toolDone = root / "tool-recorded-finished";
            fs::create_directory(toolDone);
            write(toolDone / "save1.txt", "imported, then played");
            write(toolDone / kPending, "{\"backup\": null, \"outputs\": [\"save1.txt\"]}\n");
            write(toolDone / kDone, content(toolDone / kPending));
            check(resume(toolDone.u8string()).outcome == Resumed::Finished && !fs::exists(toolDone / kPending) &&
                      !fs::exists(toolDone / kDone) && content(toolDone / "save1.txt") == "imported, then played",
                  "The tool's import recorded finished not cleaned up at the next start");
            // a record's number JSON holds but an int64 doesn't (save2.txt's size 1e16, past 2^53): refused, not thrown -
            // the import's half in place told -, the marker kept as it is
            const fs::path huge = stopped("interrupted-huge-number");
            const std::string record = content(huge / kPending);
            const size_t at = record.find("\"size\": ", record.find("\"save2.txt\": {"));
            check(at != std::string::npos, "The marker's size");
            const std::string bad = record.substr(0, at) + "\"size\": 1e16" + record.substr(record.find(',', at));
            write(huge / kPending, bad);
            const Resumed big = resume(huge.u8string());
            check(big.outcome == Resumed::Partial && content(huge / kPending) == bad && content(huge / "save2.txt") == "old save2.txt",
                  "A marker's number out of range not refused, or the marker changed");
            // the profile's import lock held (another start's recovery, the game's or the tool's import): nothing done
            const fs::path held = stopped("interrupted-locked");
            {
                const ImportLock other(held);
                check(other.held, "The import lock taken");
                check(resume(held.u8string()).outcome == Resumed::Failed && content(held / "save2.txt") == "old save2.txt",
                      "An import recovered under another's lock");
                rejects([&] { install(interruptedPlan(), held.u8string()); });
                check(content(held / "save2.txt") == "old save2.txt" && fs::exists(held / kPending), "An import ran under another's lock");
            }
            check(resume(held.u8string()).outcome == Resumed::Finished && content(held / "save2.txt") == "new 2",
                  "An import not recovered once the lock was let go");
            // a new import over a marker its start couldn't finish: that marker kept beside it (its backup's record), the
            // import done
            const fs::path over = stopped("interrupted-then-imported");
            const std::string earlier = content(over / kPending);
            for (const fs::directory_entry &e : fs::directory_iterator(over)) // (its stage gone: nothing to finish from)
                if (e.is_directory() && e.path().filename().u8string().rfind(".vita-import-", 0) == 0) fs::remove_all(e.path());
            install(interruptedPlan(), over.u8string());
            bool keptEarlier = false;
            for (const fs::directory_entry &e : fs::directory_iterator(over))
                keptEarlier = keptEarlier || (e.path().filename().u8string().rfind(".vita-import-pending-", 0) == 0 && content(e.path()) == earlier);
            check(keptEarlier && content(over / "save2.txt") == "new 2" && !fs::exists(over / kPending),
                  "A new import lost the record of an earlier unfinished one, or didn't finish");
            // one over an earlier marker that fails after its own is in place: taken back whole, that marker back in its place
            const fs::path overFailed = root / "failed-over-marker";
            fs::create_directory(overFailed);
            write(overFailed / "save1.txt", "old");
            const std::string tools = "{\"backup\": null, \"outputs\": [\"save1.txt\"]}\n";
            write(overFailed / kPending, tools);
            rejects([&] { install(interruptedPlan(), overFailed.u8string(), [](size_t n) { if (n == 2) throw std::runtime_error("stop"); }); });
            size_t leftAside = 0, leftStage = 0;
            for (const fs::directory_entry &e : fs::directory_iterator(overFailed)) {
                const std::string n = e.path().filename().u8string();
                leftAside += n.rfind(".vita-import-pending-", 0) == 0;
                leftStage += e.is_directory() && n.rfind(".vita-import-", 0) == 0;
            }
            check(content(overFailed / "save1.txt") == "old" && !fs::exists(overFailed / "save2.txt") &&
                      content(overFailed / kPending) == tools && leftAside == 0 && leftStage == 0,
                  "A failed import over an earlier marker didn't put that marker back");
            // one stopped just before its own marker is in place, over an earlier import its start couldn't finish: the
            // earlier marker is still the profile's - the next start finishes that import - and kept beside it too
            const fs::path gap = stopped("interrupted-before-marker");
            const std::string earlierGap = content(gap / kPending);
            // (taken back there, in this run: the earlier marker as it was, its second name gone - only it and its stage left)
            rejects([&] { install(interruptedPlan(), gap.u8string(), [](size_t n) { if (n == 0) throw std::runtime_error("stop"); }); });
            check(content(gap / kPending) == earlierGap && importLeft(gap) == 2,
                  "An import taken back before its marker was in place left the earlier marker's second name, or changed it");
            check(installStopped(argv[0], gap, 0) == 7, "The interrupted import didn't stop where it was asked to");
            check(fs::exists(gap / kPending) && content(gap / kPending) == earlierGap,
                  "An import stopped before its marker was in place left the profile with no marker");
            check(resume(gap.u8string()).outcome == Resumed::Finished && content(gap / "save2.txt") == "new 2",
                  "The earlier import not finished after a later one stopped before its marker");
            // one over an earlier import recorded finished (its marker and kDone alike), a slot saved since, taken back whole:
            // the earlier one cleared, not put back without its record - the next start has nothing to do (PR14-1)
            const fs::path doneOver = root / "recorded-finished-then-failed";
            fs::create_directory(doneOver);
            for (const char *n : {"save1.txt", "save2.txt", "save3.txt"})
                write(doneOver / n, std::string("old ") + n);
            check(installStopped(argv[0], doneOver, 4) == 7, "The interrupted import didn't stop where it was asked to");
            write(doneOver / kDone, content(doneOver / kPending));
            write(doneOver / "save2.txt", "played since");
            rejects([&] { install(interruptedPlan(), doneOver.u8string(), [](size_t n) { if (n == 2) throw std::runtime_error("stop"); }); });
            check(content(doneOver / "save2.txt") == "played since" && !fs::exists(doneOver / kPending) &&
                      !fs::exists(doneOver / kDone) && importLeft(doneOver) == 0,
                  "A finished import's marker not cleared by a later import taken back");
            check(resume(doneOver.u8string()).outcome == Resumed::None, "A finished import taken for one cut short");
#ifndef _WIN32
            // a stage whose files can't be moved out (its folder read-only): the slot keeps the previous save - it's
            // replaced in one step, never removed first
            if (geteuid() != 0) {
                const fs::path locked = stopped("interrupted-read-only-stage");
                const fs::path stage = only(locked, ".vita-import-");
                fs::permissions(stage, fs::perms::owner_read | fs::perms::owner_exec);
                const bool partial = resume(locked.u8string()).outcome == Resumed::Partial;
                fs::permissions(stage, fs::perms::owner_all);
                check(partial && fs::exists(locked / "save2.txt") && content(locked / "save2.txt") == "old save2.txt",
                      "A slot removed before its import's file could take its place");
                check(resume(locked.u8string()).outcome == Resumed::Finished && content(locked / "save2.txt") == "new 2",
                      "A read-only stage's import not finished once it could be");
            }
#endif
        }
        std::cout << "interrupted import: finished at the next start, refused from a bad stage passed\n";
        Bytes corrupt = read(root / "PCSG00497/SAVEDATA0001.bin");
        corrupt[100] ^= 1;
        write(root / "PCSG00497/SAVEDATA0001.bin", std::string(corrupt.begin(), corrupt.end()));
        rejects([&] { prepare(root.u8string(), "cr1"); });
        rejects([&] { JsonParser("{\"x\":\"\\ud800\"}").parse(); });
        rejects([&] { inflate("corrupt"); });
        check(read(root / "PCSG00457/SAVEDATA0031.bin") == third, "Source save changed");
        fs::remove_all(root);
        std::cout << "Native Vita import checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << " (fixtures: " << root.u8string() << ")\n";
        fs::remove_all(root);
        return 1;
    }
}
