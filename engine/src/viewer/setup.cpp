#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX // (archive.h brings <windows.h>: its min / max macros would take std::min)
#endif
#include "viewer/setup.hpp"
#include "platform/atomic_file.hpp"
#include "platform/dialogs.hpp"
#include "platform/ui_text.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#ifdef CR_HAVE_VITA_DECRYPT
#include "assets/vita_pfs.hpp"
#include "crypto/crypto.hpp"
#endif
#ifdef CR_HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#if defined(CR_HAVE_ZLIB) || defined(CR2_HAVE_ZLIB)
#include <zlib.h>
#endif
#if defined(_WIN32)
#include <windows.h> // (the setup's lock: runPrepare's, runSetup's)
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace cr2 {

namespace {

using uitext::tr;
using uitext::trf;

std::string withSlash(std::string p) {
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    return p;
}
bool isDir(const std::string& p) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(p.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}
std::string parentOf(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? std::string() : p.substr(0, s + 1);
}
std::string baseName(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
bool endsWith(const std::string& s, const char* tail) {
    const size_t n = std::strlen(tail);
    if (s.size() < n) return false;
    for (size_t k = 0; k < n; ++k)
        if (std::tolower(static_cast<unsigned char>(s[s.size() - n + k])) != tail[k]) return false;
    return true;
}

// ---- the port's own names in the shared folders (setup.hpp, kOwnTag)

// ".cr2.<role>": a hidden one's whole name (".cr2.unpack"), a staged or set-aside one's tail ("<name>.cr2.part")
std::string ownName(const char* role) { return std::string(".") + kOwnTag + "." + role; }
// (the trilogy's vita/PCSG00457/: the four ports' one folder - its .part and .old are the shared protocol's, untagged)
bool trilogyShared(const std::string& done) { return baseName(done) == "PCSG00457"; }
// `done`'s staged copy and the one set aside (a folder's keep its separator)
std::string tailed(const std::string& done, const char* role) {
    std::string d = done;
    const bool slash = !d.empty() && (d.back() == '/' || d.back() == '\\');
    while (d.size() > 1 && (d.back() == '/' || d.back() == '\\')) d.pop_back();
    return d + (trilogyShared(d) ? "." + std::string(role) : ownName(role)) + (slash ? "/" : "");
}
std::string partOf(const std::string& done) { return tailed(done, "part"); }
std::string oldOf(const std::string& done) { return tailed(done, "old"); }

bool exists(const std::string& p) { return SDL_GetPathInfo(p.c_str(), nullptr); }
std::filesystem::path fsPath(const std::string& s) { // (UTF-8, as SDL's paths are)
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s);
#endif
}

// A phone (Android): no folder dialog - a folder is copied in over USB, then found where it was
// put -, and the picker's files are content:// URIs, copied into the game folder before they're
// read. (CRU_SETUP_PHONE: a test's, on a PC)
bool phone() {
#ifdef SDL_PLATFORM_ANDROID
    return true;
#else
    static const bool on = SDL_getenv("CRU_SETUP_PHONE") != nullptr;
    return on;
#endif
}

// the folder and what's under it, gone (the port's own unpacking, when it turns out not the game)
void removeTree(const std::string& dir) {
    { // (a link - to a folder too - goes itself: what it points at, outside the folder, is kept)
        std::string link = dir;
        while (link.size() > 1 && (link.back() == '/' || link.back() == '\\')) link.pop_back();
        std::error_code ec;
        if (std::filesystem::is_symlink(fsPath(link), ec)) return (void)SDL_RemovePath(link.c_str());
    }
    SDL_EnumerateDirectory(
        dir.c_str(),
        [](void*, const char* parent, const char* name) -> SDL_EnumerationResult {
            const std::string p = std::string(parent) + name;
            if (isDir(p)) removeTree(withSlash(p));
            else SDL_RemovePath(p.c_str());
            return SDL_ENUM_CONTINUE;
        },
        nullptr);
    SDL_RemovePath(dir.c_str());
}
// `part` (a folder or a file) put in `done`'s place: an earlier `done` kept aside as <done>.cr2.old (oldOf; the
// trilogy's shared PCSG00457.old) until the new one is in, and put back when it can't be (removeLeftovers puts back one
// a cancelled step left aside)
bool publish(const std::string& part, const std::string& done) {
    std::string d = done;
    while (d.size() > 1 && (d.back() == '/' || d.back() == '\\')) d.pop_back();
    const std::string old = oldOf(d);
    // (an <done>.cr2.old with no <done>: the only copy, a step cut short between its two renames left it - put back
    // first, then kept aside as any earlier one; not removed unseen. Back in place it can't be: nothing done)
    if (exists(old) && !exists(done) && !SDL_RenamePath(old.c_str(), done.c_str())) return false;
    if (exists(old)) removeTree(old);
    const bool had = exists(done);
    if (had && !SDL_RenamePath(done.c_str(), old.c_str())) return false;
    if (!SDL_RenamePath(part.c_str(), done.c_str())) {
        if (had) SDL_RenamePath(old.c_str(), done.c_str());
        return false;
    }
    if (had) removeTree(old);
    return true;
}

// ---- copying, its bytes counted (the progress bar's)

uint64_t fileBytes(const std::string& p) {
    SDL_PathInfo info{};
    return SDL_GetPathInfo(p.c_str(), &info) ? info.size : 0;
}
uint64_t treeBytes(const std::string& dir) {
    uint64_t total = 0;
    SDL_EnumerateDirectory(
        dir.c_str(),
        [](void* user, const char* parent, const char* name) -> SDL_EnumerationResult {
            const std::string p = std::string(parent) + name;
            *static_cast<uint64_t*>(user) += isDir(p) ? treeBytes(withSlash(p)) : fileBytes(p);
            return SDL_ENUM_CONTINUE;
        },
        &total);
    return total;
}
struct Copier {
    std::function<void(double)> progress;
    uint64_t total = 0, done = 0;
    bool file(const std::string& from, const std::string& to) {
        std::FILE* in = std::fopen(from.c_str(), "rb");
        if (!in) return false;
        std::FILE* out = std::fopen(to.c_str(), "wb");
        if (!out) return std::fclose(in), false;
        std::vector<uint8_t> buf(1 << 20);
        bool ok = true;
        for (size_t n; ok && (n = std::fread(buf.data(), 1, buf.size(), in)) > 0;) {
            ok = std::fwrite(buf.data(), 1, n, out) == n;
            done += n;
            if (progress && total) progress(double(done) / double(total));
        }
        ok = ok && !std::ferror(in);
        std::fclose(in);
        ok = std::fclose(out) == 0 && ok;
        if (!ok) SDL_RemovePath(to.c_str());
        return ok;
    }
    bool tree(const std::string& from, const std::string& to) {
        if (!isDir(to) && !SDL_CreateDirectory(to.c_str())) return false;
        struct Ctx {
            Copier* c;
            std::string to;
            bool ok = true;
        } ctx{this, withSlash(to)};
        const bool listed = SDL_EnumerateDirectory( // (false: a folder that can't be read - not an empty one, copied whole)
            from.c_str(),
            [](void* user, const char* parent, const char* name) -> SDL_EnumerationResult {
                Ctx& x = *static_cast<Ctx*>(user);
                const std::string p = std::string(parent) + name;
                x.ok = isDir(p) ? x.c->tree(withSlash(p), x.to + name) : x.c->file(p, x.to + name);
                return x.ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
            },
            &ctx);
        return listed && ctx.ok;
    }
};

// what the last failure was - the callers that try the next folder when one can't be written tell it
// by this, not by its message (translated)
enum class Failed { Other, CantBe, CantBeWritten, NotInIt };
Failed& lastFailed() {
    static Failed f = Failed::Other;
    return f;
}
bool fail(std::string* error, const std::string& why, Failed kind = Failed::Other) {
    lastFailed() = kind;
    if (error) *error = why;
    return false;
}
// (a size in GB, as the messages give it)
std::string gb(double bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", bytes / 1e9);
    return text;
}

// ---- a test's answers (CRU_SETUP_ANSWERS: no windows), else the system's dialogs, waited for
// (they answer on their own threads)

struct Script {
    bool on = false;
    std::vector<std::string> left;
    bool prepare = false; // (runPrepare's: the progress as `progress <0-1> <text>` lines on stdout)
    std::string told;     // (what it told last: runPrepare's reason)
};
Script& script() {
    static Script s = [] {
        Script x;
        if (const char* a = SDL_getenv("CRU_SETUP_ANSWERS")) {
            x.on = true;
            std::string all = a;
            for (size_t at = 0; at <= all.size();) {
                const size_t e = std::min(all.find(';', at), all.size());
                if (e > at) x.left.push_back(all.substr(at, e - at));
                at = e + 1;
            }
        }
        return x;
    }();
    return s;
}
std::string answer(const std::string& asked) {
    Script& s = script();
    if (s.left.empty()) {
        SDL_Log("setup (scripted): %s - no answer left: Quit", asked.c_str());
        return {};
    }
    std::string a = s.left.front();
    s.left.erase(s.left.begin());
    SDL_Log("setup (scripted): %s -> %s", asked.c_str(), a.c_str());
    return a;
}

struct Answer {
    std::mutex m;
    std::atomic<bool> done{false};
    std::vector<std::string> paths;
};
void SDLCALL answered(void* user, const char* const* list, int) {
    Answer& a = *static_cast<Answer*>(user);
    {
        std::lock_guard<std::mutex> lock(a.m);
        if (list)
            for (int k = 0; list[k]; ++k) a.paths.push_back(list[k]);
    }
    a.done = true;
}
std::vector<std::string> waitFor(Answer& a) {
    while (!a.done) {
        SDL_PumpEvents();
        SDL_Delay(15);
    }
    std::lock_guard<std::mutex> lock(a.m);
    return a.paths;
}
std::vector<std::string> localize(const SetupGame& g, const std::vector<std::string>& picked); // (below)
std::vector<std::string> pickFiles(const SetupGame& g, const SDL_DialogFileFilter* filters, int n, bool many) {
    if (script().on) {
        std::vector<std::string> out;
        const std::string a = answer("files");
        for (size_t at = 0; at < a.size();) {
            const size_t e = std::min(a.find('|', at), a.size());
            if (e > at) out.push_back(a.substr(at, e - at));
            at = e + 1;
        }
        return localize(g, out);
    }
    const SDL_DialogFileFilter any[] = {{tr("Any file"), "*"}};
    if (phone()) { // (Android's picker filters by MIME type, and an .ipa, an .obb, an .apks have none: every file shown)
        filters = any, n = 1;
    }
    Answer a;
    crShowOpenFileDialog(answered, &a, nullptr, filters, n, nullptr, many);
    return localize(g, waitFor(a));
}
std::string pickFolder() {
    if (script().on) return answer("a folder");
    Answer a;
    crShowOpenFolderDialog(answered, &a, nullptr, nullptr, false);
    const std::vector<std::string> p = waitFor(a);
    return p.empty() ? std::string() : p.front();
}

int ask(const SetupGame& g, const std::string& text, const std::vector<std::pair<int, const char*>>& buttons, SDL_MessageBoxFlags flags) {
    if (script().on) {
        std::string shown = text + "\n  [";
        for (const auto& [id, label] : buttons) shown += " " + std::to_string(id) + " " + label + " ";
        SDL_Log("setup asks:\n%s]", shown.c_str());
        const std::string a = answer("the choice");
        return a.empty() ? 0 : std::atoi(a.c_str());
    }
    std::vector<SDL_MessageBoxButtonData> b;
    for (const auto& [id, label] : buttons) b.push_back({0, id, label});
    SDL_MessageBoxData box{};
    box.flags = flags | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    box.title = g.title;
    box.message = text.c_str();
    box.numbuttons = int(b.size());
    box.buttons = b.data();
    int hit = -1;
    if (!SDL_ShowMessageBox(&box, &hit)) return -1;
    return hit;
}
void tell(const SetupGame& g, const std::string& text) {
    if (script().on) return script().told = text, (void)SDL_Log("setup tells: %s", text.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, g.title, text.c_str(), nullptr);
}

// ---- the .ipa (a zip): its central directory, then Payload/<name>.app/'s files

uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t u32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }
uint64_t u64(const uint8_t* p) { return uint64_t(u32(p)) | uint64_t(u32(p + 4)) << 32; }

struct ZipEntry {
    std::string name;
    uint16_t method = 0;
    uint64_t packed = 0, size = 0, local = 0;
};

bool seek(std::FILE* f, uint64_t at) {
#if defined(_WIN32)
    return _fseeki64(f, int64_t(at), SEEK_SET) == 0;
#else
    return fseeko(f, off_t(at), SEEK_SET) == 0;
#endif
}
bool readAt(std::FILE* f, uint64_t at, void* out, size_t n) { return seek(f, at) && std::fread(out, 1, n, f) == n; }

bool zipEntries(std::FILE* f, uint64_t fileSize, std::vector<ZipEntry>& out, std::string* error) {
    const uint64_t tail = std::min<uint64_t>(fileSize, 0x10000 + 22);
    if (tail < 22) return fail(error, tr("not a zip (no central directory) - an .ipa is one")); // (too short for its end record)
    std::vector<uint8_t> t(static_cast<size_t>(tail));
    if (!readAt(f, fileSize - tail, t.data(), t.size())) return fail(error, tr("can't be read"), Failed::CantBe);
    size_t eocd = std::string::npos;
    for (size_t k = t.size() - 22 + 1; k-- > 0;)
        if (u32(&t[k]) == 0x06054b50) { eocd = k; break; }
    if (eocd == std::string::npos) return fail(error, tr("not a zip (no central directory) - an .ipa is one"));
    uint64_t count = u16(&t[eocd + 10]), cdSize = u32(&t[eocd + 12]), cdAt = u32(&t[eocd + 16]);
    if (eocd >= 20 && u32(&t[eocd - 20]) == 0x07064b50) { // (zip64: its own end record)
        uint8_t z[56];
        if (readAt(f, u64(&t[eocd - 12]), z, sizeof z) && u32(z) == 0x06064b50) count = u64(z + 32), cdSize = u64(z + 40), cdAt = u64(z + 48);
    }
    if (cdAt > fileSize || cdSize > fileSize - cdAt) return fail(error, tr("its directory is past its end")); // (before it's made room for)
    std::vector<uint8_t> cd(static_cast<size_t>(cdSize));
    if (!readAt(f, cdAt, cd.data(), cd.size())) return fail(error, tr("its directory is past its end"));
    for (size_t p = 0, k = 0; k < count && p + 46 <= cd.size(); ++k) {
        if (u32(&cd[p]) != 0x02014b50) return fail(error, tr("a broken directory entry"));
        ZipEntry e;
        e.method = u16(&cd[p + 10]);
        e.packed = u32(&cd[p + 20]), e.size = u32(&cd[p + 24]), e.local = u32(&cd[p + 42]);
        const size_t nl = u16(&cd[p + 28]), xl = u16(&cd[p + 30]), cl = u16(&cd[p + 32]);
        if (p + 46 + nl + xl + cl > cd.size()) return fail(error, tr("a broken directory entry"));
        e.name.assign(reinterpret_cast<const char*>(cd.data() + p + 46), nl);
        for (size_t x = p + 46 + nl; x + 4 <= p + 46 + nl + xl;) { // (zip64's sizes and offset, where the plain ones are full)
            const uint16_t id = u16(&cd[x]), len = u16(&cd[x + 2]);
            if (x + 4 + len > p + 46 + nl + xl) break; // (a field past its entry's extras: a broken one)
            if (id == 1) {
                size_t q = x + 4;
                if (e.size == 0xffffffffu && q + 8 <= x + 4 + len) e.size = u64(&cd[q]), q += 8;
                if (e.packed == 0xffffffffu && q + 8 <= x + 4 + len) e.packed = u64(&cd[q]), q += 8;
                if (e.local == 0xffffffffu && q + 8 <= x + 4 + len) e.local = u64(&cd[q]);
            }
            x += 4 + len;
        }
        out.push_back(std::move(e));
        p += 46 + nl + xl + cl;
    }
    if (out.size() < count) return fail(error, tr("a broken directory entry")); // (fewer than it says: an app published half)
    return true;
}

bool unpackEntry(std::FILE* f, const ZipEntry& e, const std::string& path, std::string* error) {
    uint8_t h[30];
    if (!readAt(f, e.local, h, sizeof h) || u32(h) != 0x04034b50) return fail(error, trf("{0}: no local header", {e.name}));
    const uint64_t data = e.local + 30 + u16(h + 26) + u16(h + 28);
    std::FILE* o = std::fopen(path.c_str(), "wb");
    if (!o) return fail(error, trf("{0}: can't be written", {path}), Failed::CantBeWritten);
    std::vector<uint8_t> in(1 << 16), buf(1 << 16);
    bool ok = seek(f, data), wrote = true; // (wrote: false - the destination's fault (full?), another folder may take it)
    if (e.method == 0) {
        for (uint64_t left = e.size; ok && left > 0;) {
            const size_t n = size_t(std::min<uint64_t>(left, in.size()));
            ok = std::fread(in.data(), 1, n, f) == n && (wrote = std::fwrite(in.data(), 1, n, o) == n);
            left -= n;
        }
    } else if (e.method == 8) {
#if defined(CR_HAVE_ZLIB) || defined(CR2_HAVE_ZLIB)
        z_stream s{};
        ok = ok && inflateInit2(&s, -MAX_WBITS) == Z_OK;
        int r = Z_OK;
        for (uint64_t left = e.packed; ok && r != Z_STREAM_END;) {
            if (s.avail_in == 0) {
                const size_t n = size_t(std::min<uint64_t>(left, in.size()));
                if (n == 0) break;
                ok = std::fread(in.data(), 1, n, f) == n;
                s.next_in = in.data(), s.avail_in = uInt(n), left -= n;
            }
            s.next_out = buf.data(), s.avail_out = uInt(buf.size());
            r = inflate(&s, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END) ok = false;
            const size_t got = buf.size() - s.avail_out;
            ok = ok && (wrote = std::fwrite(buf.data(), 1, got, o) == got);
        }
        inflateEnd(&s);
        ok = ok && r == Z_STREAM_END;
#else
        ok = false;
#endif
    } else {
        ok = false;
    }
    wrote = std::fclose(o) == 0 && wrote; // (a close that can't flush: the file short)
    if (!wrote) return fail(error, trf("{0}: can't be written", {path}), Failed::CantBeWritten);
    return ok || fail(error, trf("{0}: can't be unpacked", {e.name}), Failed::CantBe);
}

// a small window over the unpacking: the .ipa's name, a bar
struct Progress {
    SDL_Window* win = nullptr;
    SDL_Renderer* r = nullptr;
    std::string label;
    Uint64 last = 0;
    Progress(const char* title, const std::string& what) : label(what) {
        if (script().on) { // (a test's: no window)
            SDL_Log("setup: %s", what.c_str());
            if (script().prepare) show(0, true);
            return;
        }
        if (SDL_CreateWindowAndRenderer(title, 520, 120, 0, &win, &r)) show(0, true);
    }
    ~Progress() {
        if (r) SDL_DestroyRenderer(r);
        if (win) SDL_DestroyWindow(win);
    }
    void show(double f, bool now = false) {
        if (script().prepare) { // (runPrepare's: a line now and then)
            const Uint64 t = SDL_GetTicks();
            if (!now && t - last < 500) return;
            last = t;
            std::printf("progress %.3f %s\n", std::clamp(f, 0.0, 1.0), label.c_str());
            std::fflush(stdout);
            return;
        }
        if (!r) return;
        const Uint64 t = SDL_GetTicks();
        if (!now && t - last < 50) return;
        last = t;
        SDL_PumpEvents();
        // (520 x 120, centred and scaled up to the window: a phone's is the whole screen)
        int ow = 520, oh = 120;
        SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
        const float k = std::max(1.0f, std::min(float(ow) / 560.0f, float(oh) / 160.0f));
        SDL_SetRenderScale(r, k, k);
        const float x = std::max(0.0f, (float(ow) / k - 520) / 2), y = std::max(0.0f, (float(oh) / k - 120) / 2);
        SDL_SetRenderDrawColor(r, 18, 22, 30, 255);
        SDL_RenderClear(r);
        SDL_SetRenderDrawColor(r, 220, 230, 240, 255);
        SDL_RenderDebugText(r, x + 20, y + 24, label.c_str());
        const SDL_FRect track{x + 20, y + 60, 480, 22}, bar{x + 20, y + 60, float(480 * std::clamp(f, 0.0, 1.0)), 22};
        SDL_SetRenderDrawColor(r, 50, 60, 72, 255);
        SDL_RenderFillRect(r, &track);
        SDL_SetRenderDrawColor(r, 90, 200, 200, 255);
        SDL_RenderFillRect(r, &bar);
        SDL_RenderPresent(r);
    }
};

// a message: shown, or (`quiet`, a test's) logged alone
void note(const SetupGame& g, const std::string& text, bool quiet) {
    SDL_Log("setup: %s", text.c_str());
    if (script().on) tell(g, text);
    else if (!quiet) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, g.title, text.c_str(), nullptr);
}

// ---- a picked file the system hands over as a content:// URI (Android's document picker): copied
// into the game folder's .cr2.picked/ first - the unpacking reads files -, named by what it is, as the
// URI has no name of its own: an .ipa (its app's name), an .apks, an APK (the package's name), a
// .rar / .7z / .zip, an asset pack (.android.mvgl), else the OBB (its name, setup.obbHint)

std::string& staging() { // (runSetup's: <game folder>/.cr2.picked/)
    static std::string s;
    return s;
}
bool staged(const std::string& p) { return !staging().empty() && p.compare(0, staging().size(), staging()) == 0; }

std::string kindName(const SetupGame& g, const std::string& path, int index) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    uint8_t head[8] = {};
    const size_t got = std::fread(head, 1, sizeof head, f);
    std::string name = "picked" + std::to_string(index);
    if (got >= 6 && std::memcmp(head, "Rar!\x1a\x07", 6) == 0) name += ".rar";
    else if (got >= 6 && std::memcmp(head, "7z\xbc\xaf\x27\x1c", 6) == 0) name += ".7z";
    else if (got >= 4 && std::memcmp(head, "MDB1", 4) == 0) // (an archive: CR2's OBB is one; CR3's asset packs, which have no OBB)
        name = endsWith(g.obbHint, ".obb") ? std::string(g.obbHint) : name + ".android.mvgl";
    else if (got >= 4 && std::memcmp(head, "PK\x03\x04", 4) == 0) {
        std::vector<ZipEntry> all;
        std::string why, app;
        zipEntries(f, fileBytes(path), all, &why);
        bool apks = false, apk = false;
        for (const ZipEntry& e : all) {
            if (app.empty() && e.name.compare(0, 8, "Payload/") == 0)
                if (const size_t at = e.name.find('/', 8); at != std::string::npos && endsWith(e.name.substr(0, at), ".app")) app = e.name.substr(8, at - 12);
            if (e.name.find('/') == std::string::npos && endsWith(e.name, ".apk")) apks = true;
            if (e.name == "AndroidManifest.xml") apk = true;
        }
        const std::string pkg = *g.package ? g.package : "game";
        name = !app.empty() ? app + ".ipa" : apks ? pkg + ".apks" : apk ? pkg + ".apk" : name + ".zip";
    } else name = endsWith(g.obbHint, ".obb") ? std::string(g.obbHint) : name + ".bin";
    std::fclose(f);
    return name;
}

// the picks as files: a URI (content://; a test's copy:<path>) copied into staging(), the rest as they are
std::vector<std::string> localize(const SetupGame& g, const std::vector<std::string>& picked) {
    std::vector<std::string> out;
    int index = 0;
    for (const std::string& p : picked) {
        const bool uri = p.compare(0, 10, "content://") == 0, test = script().on && p.compare(0, 5, "copy:") == 0;
        if (!uri && !test) {
            out.push_back(p);
            continue;
        }
        const std::string from = test ? p.substr(5) : p;
        SDL_IOStream* in = SDL_IOFromFile(from.c_str(), "rb");
        if (!in) {
            tell(g, trf("A file picked can't be read ({0}).", {SDL_GetError()}));
            continue;
        }
        const Sint64 size = SDL_GetIOSize(in);
        SDL_CreateDirectory(staging().c_str());
        std::error_code ec;
        const std::filesystem::space_info room = std::filesystem::space(fsPath(staging()), ec);
        if (!ec && size > 0 && room.available < uint64_t(size) * 2 + (64u << 20)) { // (the copy, and what it unpacks to)
            SDL_CloseIO(in);
            tell(g, trf("A file picked ({0} GB) needs about {1} GB free in {2} - the copy and what it unpacks to -, and there is {3} GB.",
                        {gb(double(size)), gb(double(size) * 2), staging(), gb(double(room.available))}));
            continue;
        }
        const std::string part = staging() + "picking" + std::to_string(++index);
        std::FILE* o = std::fopen(part.c_str(), "wb");
        bool ok = o != nullptr;
        {
            Progress bar(g.title, picked.size() > 1 ? trf("Copying the file picked ({0} of {1}) ...", {std::to_string(index), std::to_string(picked.size())})
                                                    : std::string(tr("Copying the file picked ...")));
            std::vector<uint8_t> buf(1 << 20);
            uint64_t done = 0;
            for (size_t n; ok && (n = SDL_ReadIO(in, buf.data(), buf.size())) > 0;) {
                ok = std::fwrite(buf.data(), 1, n, o) == n;
                done += n;
                if (size > 0) bar.show(double(done) / double(size));
            }
            ok = ok && SDL_GetIOStatus(in) != SDL_IO_STATUS_ERROR;
        }
        SDL_CloseIO(in);
        if (o) ok = std::fclose(o) == 0 && ok;
        const std::string name = ok ? kindName(g, part, index) : std::string();
        const std::string to = staging() + name;
        if (!ok || name.empty() || (exists(to) && !SDL_RemovePath(to.c_str())) || !SDL_RenamePath(part.c_str(), to.c_str())) {
            SDL_RemovePath(part.c_str());
            tell(g, trf("A file picked can't be copied into {0}", {staging()}));
            continue;
        }
        SDL_Log("setup: picked %s - %s", from.c_str(), name.c_str());
        out.push_back(to);
    }
    return out;
}

} // namespace

bool unpackIpa(const std::string& ipa, const std::string& folder, std::string& app, std::string* error,
               const std::function<void(double)>& progress, const std::function<bool(const std::string&)>& usable) {
    std::FILE* f = std::fopen(ipa.c_str(), "rb");
    if (!f) return fail(error, tr("can't be opened"), Failed::CantBe);
    SDL_PathInfo info{};
    SDL_GetPathInfo(ipa.c_str(), &info);
    std::vector<ZipEntry> all;
    if (!zipEntries(f, info.size, all, error)) return std::fclose(f), false;
    // (Payload/<name>.app/...: the first .app's)
    std::string appName;
    for (const ZipEntry& e : all)
        if (e.name.compare(0, 8, "Payload/") == 0)
            if (const size_t s = e.name.find('/', 8); s != std::string::npos && endsWith(e.name.substr(0, s), ".app")) {
                appName = e.name.substr(8, s - 8);
                break;
            }
    // (one folder's name: no other separator - Windows takes '\\' -, drive or "..", the folders made and replaced in `folder` alone)
    if (appName.empty() || appName.find_first_of("\\:") != std::string::npos || appName.find("..") != std::string::npos)
        return std::fclose(f), fail(error, tr("no Payload/<name>.app in it - not an iOS app"));
    const std::string prefix = "Payload/" + appName + "/";
    const std::string done = withSlash(folder) + appName + "/", part = partOf(done);
    if (isDir(part)) removeTree(part);
    if (!SDL_CreateDirectory(part.c_str())) return std::fclose(f), fail(error, trf("{0}: can't be written", {folder}), Failed::CantBeWritten);
    uint64_t total = 0, written = 0;
    for (const ZipEntry& e : all)
        if (e.name.compare(0, prefix.size(), prefix) == 0) total += e.size;
    bool ok = true;
    for (const ZipEntry& e : all) {
        if (e.name.compare(0, prefix.size(), prefix) != 0 || e.name.size() == prefix.size()) continue;
        const std::string rel = e.name.substr(prefix.size());
        if (rel.find("..") != std::string::npos || rel[0] == '/' || rel[0] == '\\') continue; // (nothing outside the folder)
        const std::string path = part + rel;
        if (rel.back() == '/') {
            SDL_CreateDirectory(path.c_str());
            continue;
        }
        SDL_CreateDirectory(parentOf(path).c_str());
        if (!(ok = unpackEntry(f, e, path, error))) break;
        written += e.size;
        if (progress && total) progress(double(written) / double(total));
    }
    std::fclose(f);
    if (!ok) return removeTree(part), false;
    // (not the game: said before an earlier unpacking of the same name is touched - it's kept)
    if (usable && !usable(part)) return removeTree(part), fail(error, std::string(), Failed::NotInIt);
    if (!publish(part, done)) return removeTree(part), fail(error, trf("{0}: can't be made", {done}), Failed::CantBeWritten); // (an earlier unpacking of the same: replaced. The folder's failure, not the .ipa's: tried again at the next start)
    app = done;
    return true;
}

std::string findVitaGame(const std::string& picked, const SetupGame& g) {
    const std::string p = withSlash(picked);
    std::vector<std::string> tries; // (the game's own folders first, the folder chosen last - a reader that looks deep would take any game under it)
    const std::string id = g.vitaId, tri = g.trilogyDir;
    for (const std::string& top : {p, p + "app/", p + "ux0/app/"}) {
        tries.push_back(top + id + "/");
        if (!tri.empty()) tries.push_back(top + "PCSG00457/" + tri + "/");
    }
    if (!tri.empty()) tries.push_back(p + tri + "/"); // (the trilogy's own folder chosen)
    tries.push_back(p);
    for (const std::string& t : tries)
        if (isDir(t) && g.vitaOk(t)) return t;
    // (Vita3K's own folder: its config.yml's pref-path, where its ux0 is)
    size_t size = 0;
    if (char* text = static_cast<char*>(SDL_LoadFile((p + "config.yml").c_str(), &size))) {
        const std::string all(text, size);
        SDL_free(text);
        const size_t at = all.find("pref-path:");
        if (at != std::string::npos) {
            std::string pref = all.substr(at + 10, all.find('\n', at) - at - 10);
            pref.erase(0, pref.find_first_not_of(" \t'\""));
            while (!pref.empty() && (pref.back() == '\r' || pref.back() == ' ' || pref.back() == '\'' || pref.back() == '"')) pref.pop_back();
            if (!pref.empty() && withSlash(pref) != p) return findVitaGame(pref, g);
        }
    }
    return {};
}

bool setupScripted() { return script().on; }

std::function<void(const std::string&, double)> progressWindow(const SetupGame& g, const std::string& what) {
    // (opened at the first call - nothing to do, no window -, closed with the last copy of the function)
    auto bar = std::make_shared<std::unique_ptr<Progress>>();
    auto shown = std::make_shared<std::string>();
    return [g, what, bar, shown](const std::string& item, double f) {
        if (!*bar) {
            SDL_InitSubSystem(SDL_INIT_VIDEO); // (before the game's window: SDL may not be up yet)
            *bar = std::make_unique<Progress>(g.title, what);
        }
        if (item != *shown) { // (each item named: logged, and on the bar)
            *shown = item;
            SDL_Log("setup: %s %s", what.c_str(), item.c_str());
            (*bar)->label = what + " " + item;
            (*bar)->show(f, true);
        } else
            (*bar)->show(f);
    };
}

namespace {

// ---- the Vita release: as Vita3K installs it (ux0/app/<id>/, the Prequel Trilogy's add-ons in
// ux0/addcont/PCSG00457/), or a NoNpDrm dump of it - its files in the Vita's PFS, encrypted, their
// key in sce_sys/package/work.bin (+0x50: the klicensee) - decrypted as Vita3K's install does
// (assets/vita_pfs), or such a dump packed in an archive (libarchive)


// the fan translation's own folder - rePatch's <id>/ - wherever it is in what was chosen (a download's
// folder: its .rar beside an extracted/rePatch/<id>/), not the folders around it nor the archive
std::string patchFolder(const std::string& from, const std::string& id) {
    std::error_code ec;
    std::string best;
    int bestDepth = 99;
    std::filesystem::recursive_directory_iterator it(fsPath(from), std::filesystem::directory_options::skip_permission_denied, ec), end;
    for (; it != end && !ec; it.increment(ec)) {
        if (it.depth() >= 6) it.disable_recursion_pending();
        if (it.depth() < bestDepth && it->is_directory(ec) && it->path().filename() == fsPath(id)) {
            const auto u = it->path().u8string(); // (UTF-8: std::string, or C++20's std::u8string)
            best = withSlash(std::string(u.begin(), u.end())), bestDepth = it.depth();
        }
    }
    return best.empty() ? from : best;
}
bool encryptedVita(const std::string& dir) { return exists(withSlash(dir) + "sce_sys/package/work.bin") && isDir(withSlash(dir) + "sce_pfs"); }

bool decryptVita(const std::string& from, const std::string& to, std::string* error, const std::function<void(double)>& progress) {
#ifdef CR_HAVE_VITA_DECRYPT
    uint8_t key[16];
    SDL_IOStream* w = SDL_IOFromFile((withSlash(from) + "sce_sys/package/work.bin").c_str(), "rb");
    const bool read = w && SDL_SeekIO(w, 0x50, SDL_IO_SEEK_SET) == 0x50 && SDL_ReadIO(w, key, 16) == 16;
    if (w) SDL_CloseIO(w);
    if (!read) return fail(error, tr("no work.bin (its licence) to decrypt it with"));
    vitapfs::Image image;
    vitapfs::Failure f = image.mount(fsPath(from), key);
    if (f == vitapfs::Failure::None)
        f = image.decryptAll(fsPath(to), [&](uint64_t done, uint64_t total, const std::string&) {
            if (progress && total) progress(double(done) / double(total));
        });
    if (f == vitapfs::Failure::None) return true;
    SDL_Log("setup: %s: %s - %s", from.c_str(), vitapfs::failureName(f), image.detail().c_str());
    // (a damaged file, or one that can't be read or written: the files; else the image itself - a wrong key, a part of it missing)
    if (f == vitapfs::Failure::Damaged || f == vitapfs::Failure::IoError) return fail(error, tr("its files don't decrypt (a part of the dump missing or damaged?)"));
    return fail(error, tr("its files can't be read with its own work.bin - not a whole NoNpDrm dump"));
#else
    (void)from, (void)to, (void)progress;
    return fail(error, tr("this build can't decrypt the Vita's files - install the dump in Vita3K, then choose Vita3K's folder"));
#endif
}

#ifdef CR_HAVE_LIBARCHIVE
constexpr bool kArchives = true;
#else
constexpr bool kArchives = false;
#endif

// an archive's entries `want` takes (its paths with '/'), unpacked into `to`; `progress` by the bytes read
bool unpackArchive(const std::string& path, const std::string& to, const std::function<bool(const std::string&)>& want, std::string* error,
                   const std::function<void(double)>& progress) {
#ifdef CR_HAVE_LIBARCHIVE
    archive* a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    if (archive_read_open_filename(a, path.c_str(), 1 << 20) != ARCHIVE_OK) {
        const bool cant = !archive_error_string(a);
        const std::string why = !cant ? archive_error_string(a) : tr("can't be opened");
        archive_read_free(a);
        return fail(error, why, cant ? Failed::CantBe : Failed::Other);
    }
    const uint64_t total = fileBytes(path);
    archive_entry* e = nullptr;
    bool ok = true;
    std::vector<char> buf(1 << 20);
    int r;
    std::string lastName; // (the entry before one it can't read: the message)
    while (ok && (r = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
        const char* n = archive_entry_pathname_utf8(e);
        if (!n) n = archive_entry_pathname(e);
        std::string name = n ? n : "";
        lastName = name;
        std::replace(name.begin(), name.end(), '\\', '/');
        const bool unsafe = name.empty() || name[0] == '/' || name.find(':') != std::string::npos || ("/" + name + "/").find("/../") != std::string::npos;
        if (unsafe || !want(name)) {
            archive_read_data_skip(a);
            continue;
        }
        const std::string out = withSlash(to) + name;
        if (archive_entry_filetype(e) == AE_IFDIR) {
            SDL_CreateDirectory(out.c_str());
            continue;
        }
        if (archive_entry_filetype(e) != AE_IFREG) {
            archive_read_data_skip(a);
            continue;
        }
        SDL_CreateDirectory(parentOf(out).c_str());
        SDL_IOStream* f = SDL_IOFromFile(out.c_str(), "wb");
        if (!f) {
            ok = false, fail(error, trf("{0}: can't be written", {out}), Failed::CantBeWritten);
            break;
        }
        for (la_ssize_t got; (got = archive_read_data(a, buf.data(), buf.size())) != 0;) {
            if (got < 0 || SDL_WriteIO(f, buf.data(), size_t(got)) != size_t(got)) {
                if (got >= 0) ok = false, fail(error, trf("{0}: can't be written", {out}), Failed::CantBeWritten);
                else if (archive_error_string(a)) ok = false, fail(error, trf("{0}: {1}", {name, archive_error_string(a)}));
                else ok = false, fail(error, trf("{0}: {1}", {name, tr("can't be read")}), Failed::CantBe);
                break;
            }
            if (progress && total) progress(double(archive_filter_bytes(a, -1)) / double(total));
        }
        if (!SDL_CloseIO(f) && ok) ok = false, fail(error, trf("{0}: can't be written ({1})", {out, SDL_GetError()}), Failed::CantBeWritten);
    }
    if (ok && r != ARCHIVE_EOF)
        ok = false, fail(error, archive_error_string(a) ? std::string(archive_error_string(a))
                                : lastName.empty()      ? std::string(tr("an entry it can't read (after the start)"))
                                                        : trf("an entry it can't read (after {0})", {lastName}));
    archive_read_free(a);
    return ok;
#else
    (void)path, (void)to, (void)want, (void)progress;
    return fail(error, tr("this build can't open archives - unpack it first, then choose its folder"));
#endif
}

// a fan translation's archive (the .rar / .zip it comes in) unpacked, its <id>/ kept as `t`<id>/ (`t`:
// the game folder's translation/): that folder; "" not (`error` why)
// a fan translation's own folder in translation/: its language's (en/, es/ - the English one and the
// Spanish one both kept), else the Vita id's
std::string patchDir(const SetupGame& g, const std::string& patch) {
    const std::string n = g.patchName ? g.patchName(patch) : std::string();
    return n.empty() ? std::string(g.vitaId) : n;
}

std::string unpackPatch(const SetupGame& g, const std::string& archive, const std::string& t, std::string* error,
                        const std::function<void(double)>& progress) {
    const std::string u = t + ownName("unpack") + "/";
    if ((!isDir(t) && !SDL_CreateDirectory(t.c_str())) || (isDir(u) && (removeTree(u), false)) || !SDL_CreateDirectory(u.c_str()))
        return fail(error, trf("{0}: can't be written", {t}), Failed::CantBeWritten), std::string();
    if (!unpackArchive(archive, u, [](const std::string&) { return true; }, error, progress)) return removeTree(u), std::string();
    const std::string own = patchFolder(u, g.vitaId);
    if (!g.patchOk(own)) return removeTree(u), fail(error, trf("no fan translation in it (its rePatch/{0}/)", {g.vitaId})), std::string();
    const std::string named = patchDir(g, own), done = t + named + "/", older = t + g.vitaId + "/";
    const bool moved = publish(own, done); // (an earlier one of its language kept until this one is in)
    if (moved && named != g.vitaId && isDir(older) && patchDir(g, older) == named) removeTree(older); // (an earlier version's translation/<id>/ of this one's language)
    if (isDir(u)) removeTree(u);
    if (!moved) return fail(error, trf("{0}: can't be made", {done}), Failed::CantBeWritten), std::string(); // (the folder's failure: the archive tried again at the next start)
    return done;
}

// a folder's entries moved into another, their folders merged (an add-on's into its game's)
bool mergeInto(const std::string& from, const std::string& to) {
    struct Ctx {
        std::string to;
        bool ok = true;
    } ctx{withSlash(to)};
    const bool listed = SDL_EnumerateDirectory( // (false: a folder that can't be read)
        from.c_str(),
        [](void* user, const char* parent, const char* name) -> SDL_EnumerationResult {
            Ctx& c = *static_cast<Ctx*>(user);
            const std::string p = std::string(parent) + name, t = c.to + name;
            if (isDir(p) && isDir(t)) c.ok = mergeInto(withSlash(p), t);
            else {
                if (exists(t)) SDL_RemovePath(t.c_str());
                c.ok = SDL_RenamePath(p.c_str(), t.c_str());
            }
            return c.ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
        },
        &ctx);
    return listed && ctx.ok;
}

// ---- a Vita program (a SELF) decrypted to its ELF, as Vita3K does when it loads one (its
// packages/sce_utils.cpp, GPL-2.0): the segments' keys in its metadata - for an app, under the
// NPDRM key and its klicensee, then the metadata key (Vita3K's retail app keys, by the SELF's key
// revision and system version) -, each segment AES-128-CTR, some deflated

struct SelfKey {
    int revision;
    const char* key; // (AES-256)
    const char* iv;
    uint64_t minVersion, maxVersion;
};
const SelfKey kAppMetadataKeys[] = {
    {0, "AAA508FA5E85EAEE597ED2B27804D22287CFADF1DF32EDC7A7C58E8C9AA8BB36", "CD1BD3A59200CC67A3B804808DC2AE73", 0x00000000000, 0x16920000000},
    {0, "5661E5FB20CFD1D1DFF50C1E59A6EA977D0AA5C5770F53B9CDD4E9451FFF55CB", "23D02FF79BF430E2D123869BF0CACAA0", 0x18000000000, ~uint64_t(0)},
    {1, "4181B2DF5F5D94D3C80B7D86EACF1928533A49BA58EDE2B43CDEE7E572568BD4", "B1678C0543B6C1997B63A6F4F3C8FD33", 0, ~uint64_t(0)},
    {2, "5282582F17F068F89A260AAFB71C58928F45A8D08C681376B07FF9EAB1114226", "29672DF43E426F41AF46D42E8437D449", 0, ~uint64_t(0)},
    {3, "270CBA370061B87077672ADB5142D18844AAED352A9CCEE63602B0D740594334", "1CF2454FBF47D76221B91AFC3B608C28", 0, ~uint64_t(0)},
    {4, "A782BC5A9EDDFC49A513FF3E592C4677A8C8920F23C9F11F2558FB9D99A43868", "559B5E658559EB65EBF892C274E098A9", 0, ~uint64_t(0)},
    {5, "12D64D0172495226010A687DE245A73DE028B3561E25E69BABC325636F3CAE0A", "F149EED1757E5A915B24309795BFC380", 0, ~uint64_t(0)},
};
const char* const kNpdrmKeys[2] = {"C10368BF3D2943BC6E5BD05E46A9A7B6", "16419DD3BFBE8BDC596929B72CE237CD"}; // (key revision < 2, 2 on)

std::vector<uint8_t> hexBytes(const char* hex) {
    std::vector<uint8_t> out;
    for (size_t k = 0; hex[k] && hex[k + 1]; k += 2) out.push_back(uint8_t(std::stoi(std::string(hex + k, 2), nullptr, 16)));
    return out;
}
// (0 past its end; `at` from the file: checked before it's added to - a sum that wraps would pass)
uint32_t le32At(const std::vector<uint8_t>& f, uint64_t at) { return at <= f.size() && f.size() - at >= 4 ? u32(&f[size_t(at)]) : 0; }
uint64_t le64At(const std::vector<uint8_t>& f, uint64_t at) { return at <= f.size() && f.size() - at >= 8 ? u64(&f[size_t(at)]) : 0; }
// whether [at, at + n) is in `f` (n's sum not wrapping)
bool rangeIn(const std::vector<uint8_t>& f, uint64_t at, uint64_t n) { return at <= f.size() && n <= f.size() - at; }

// whether a program's segments are encrypted (its first's "plaintext" no)
bool selfEncrypted(const std::vector<uint8_t>& f) {
    if (f.size() < 0x80 || std::memcmp(f.data(), "SCE\0", 4) != 0) return false;
    return le32At(f, le64At(f, 32 + 56) + 24) == 1;
}

bool decryptSelf(const std::vector<uint8_t>& f, const uint8_t* klic, std::vector<uint8_t>& elf, std::string* error) {
#ifdef CR_HAVE_VITA_DECRYPT
    if (f.size() < 0x80 || std::memcmp(f.data(), "SCE\0", 4) != 0 || (f[10] | f[11] << 8) != 1) return fail(error, tr("not a SELF"));
    const int keyRevision = f[9];
    const uint64_t metadataAt = le32At(f, 12), headerLength = le64At(f, 16);
    const uint64_t appInfo = le64At(f, 32 + 24), elfAt = le64At(f, 32 + 32), phdrAt = le64At(f, 32 + 40), segAt = le64At(f, 32 + 56);
    const uint32_t selfType = le32At(f, appInfo + 12);
    const uint64_t sysVersion = le64At(f, appInfo + 16);
    if (headerLength > f.size() || metadataAt + 48 + 64 > headerLength || !rangeIn(f, elfAt, 52)) return fail(error, tr("a broken SELF"));
    const int phnum = f[size_t(elfAt) + 44] | f[size_t(elfAt) + 45] << 8;
    if (!rangeIn(f, phdrAt, uint64_t(phnum) * 32)) return fail(error, tr("a broken SELF")); // (its program headers, copied below)
    struct Segment {
        uint64_t offset, size;
        bool compressed, encrypted;
        uint32_t fileOffset, fileSize;
    };
    std::vector<Segment> segs;
    bool any = false;
    for (int i = 0; i < phnum; ++i) {
        const uint64_t s = segAt + uint64_t(i) * 32, p = phdrAt + uint64_t(i) * 32;
        segs.push_back({le64At(f, s), le64At(f, s + 8), le32At(f, s + 16) == 2, le32At(f, s + 24) == 1, le32At(f, p + 4), le32At(f, p + 16)});
        any = any || segs.back().encrypted;
        if (!rangeIn(f, segs.back().offset, segs.back().size)) return fail(error, tr("a broken SELF (a segment past its end)"));
    }
    struct Keyed {
        int idx;
        std::vector<uint8_t> key, iv;
    };
    std::vector<Keyed> keyed; // (the encrypted segments, in the metadata's order)
    if (any) {
        const SelfKey* mk = nullptr;
        for (const SelfKey& k : kAppMetadataKeys)
            if (k.revision == keyRevision && sysVersion >= k.minVersion && sysVersion <= k.maxVersion) mk = &k;
        if (selfType != 8 || !mk) return fail(error, tr("a SELF of a kind (or key revision) the port has no key for"));
        std::vector<uint8_t> dat(f.begin() + long(metadataAt + 48), f.begin() + long(headerLength));
        uint8_t in[64], info[64], zero[16] = {}, iv[16] = {};
        std::memcpy(in, dat.data(), 64);
        { // (an app's: the metadata's first block under the klicensee, itself under the NPDRM key)
            const std::vector<uint8_t> np = hexBytes(kNpdrmKeys[keyRevision >= 2 ? 1 : 0]);
            uint8_t klicKey[16];
            std::memcpy(iv, zero, 16);
            crypto::aesCbcDecrypt(klic, klicKey, 16, np.data(), 128, iv);
            std::memcpy(iv, zero, 16);
            crypto::aesCbcDecrypt(dat.data(), in, 64, klicKey, 128, iv);
        }
        const std::vector<uint8_t> key = hexBytes(mk->key), kiv = hexBytes(mk->iv);
        std::memcpy(iv, kiv.data(), 16);
        crypto::aesCbcDecrypt(in, info, 64, key.data(), 256, iv);
        for (int k = 16; k < 32; ++k)
            if (info[k] || info[k + 32]) return fail(error, tr("its key doesn't open it (its licence isn't its own?)"));
        std::vector<uint8_t> meta((dat.size() - 64) / 16 * 16);
        std::memcpy(iv, info + 32, 16);
        crypto::aesCbcDecrypt(dat.data() + 64, meta.data(), meta.size(), info, 128, iv);
        if (meta.size() < 32) return fail(error, tr("a broken SELF (no metadata)"));
        const uint32_t sections = le32At(meta, 12), keys = le32At(meta, 16);
        const uint64_t vault = 32 + uint64_t(sections) * 48;
        if (vault + uint64_t(keys) * 16 > meta.size()) return fail(error, tr("a broken SELF (its metadata)"));
        for (uint32_t k = 0; k < sections; ++k) {
            const uint64_t m = 32 + uint64_t(k) * 48;
            const int segIdx = int(le32At(meta, m + 20)), keyIdx = int(le32At(meta, m + 36)), ivIdx = int(le32At(meta, m + 40));
            if (le32At(meta, m + 32) != 3) continue; // (AES-128-CTR)
            if (keyIdx < 0 || ivIdx < 0 || uint32_t(keyIdx) >= keys || uint32_t(ivIdx) >= keys || segIdx < 0 || segIdx >= phnum)
                return fail(error, tr("a broken SELF (its keys)"));
            keyed.push_back({segIdx, std::vector<uint8_t>(meta.begin() + long(vault + 16 * uint64_t(keyIdx)), meta.begin() + long(vault + 16 * uint64_t(keyIdx) + 16)),
                             std::vector<uint8_t>(meta.begin() + long(vault + 16 * uint64_t(ivIdx)), meta.begin() + long(vault + 16 * uint64_t(ivIdx) + 16))});
        }
    }
    // the ELF: its header and program headers, each segment at its p_offset
    elf.assign(f.begin() + long(elfAt), f.begin() + long(elfAt + 52));
    for (int i = 0; i < phnum; ++i) elf.insert(elf.end(), f.begin() + long(phdrAt + uint64_t(i) * 32), f.begin() + long(phdrAt + uint64_t(i) * 32 + 32));
    for (int i = 0; i < phnum; ++i) {
        const int idx = keyed.empty() ? i : i < int(keyed.size()) ? keyed[size_t(i)].idx : -1;
        if (idx < 0) break;
        const Segment& s = segs[size_t(idx)];
        if (s.fileSize == 0) continue;
        if (s.fileOffset > elf.size()) elf.resize(s.fileOffset);
        std::vector<uint8_t> data(f.begin() + long(s.offset), f.begin() + long(s.offset + s.size));
        if (s.encrypted) {
            if (keyed.empty()) return fail(error, tr("a broken SELF (an encrypted segment without its key)"));
            std::vector<uint8_t> iv = keyed[size_t(i)].iv;
            std::vector<uint8_t> plain(data.size());
            crypto::aesCtr(data.data(), plain.data(), data.size(), keyed[size_t(i)].key.data(), 128, iv.data());
            data.swap(plain);
        }
        if (s.compressed) {
#if defined(CR_HAVE_ZLIB) || defined(CR2_HAVE_ZLIB)
            std::vector<uint8_t> out(size_t(s.fileSize));
            uLongf n = uLongf(out.size());
            if (uncompress(out.data(), &n, data.data(), uLong(data.size())) != Z_OK) return fail(error, tr("a segment doesn't inflate"));
            out.resize(n);
            data.swap(out);
#else
            return fail(error, tr("built without zlib"));
#endif
        }
        if (elf.size() > s.fileOffset) elf.resize(s.fileOffset); // (at its offset, over what came before)
        elf.insert(elf.end(), data.begin(), data.end());
    }
    return true;
#else
    (void)f, (void)klic, (void)elf;
    return fail(error, tr("this build can't decrypt the Vita's programs"));
#endif
}

// a licence's klicensee: the dump's sce_sys/package/work.bin, else Vita3K's ux0/license/<id>/*.rif (+0x50)
bool klicenseeOf(const std::string& root, const std::string& id, uint8_t* key) {
    std::vector<std::string> tries = {withSlash(root) + "sce_sys/package/work.bin"};
    const std::string lic = parentOf(parentOf(withSlash(root))) + "license/" + id + "/";
    int count = 0;
    char** names = SDL_GlobDirectory(lic.c_str(), "*.rif", SDL_GLOB_CASEINSENSITIVE, &count);
    for (int k = 0; names && k < count; ++k) tries.push_back(lic + names[k]);
    SDL_free(names);
    for (const std::string& t : tries) {
        SDL_IOStream* w = SDL_IOFromFile(t.c_str(), "rb");
        const bool got = w && SDL_SeekIO(w, 0x50, SDL_IO_SEEK_SET) == 0x50 && SDL_ReadIO(w, key, 16) == 16;
        if (w) SDL_CloseIO(w);
        if (got) return true;
    }
    return false;
}

// The game as installed: <id>/ - or the Prequel Trilogy's PCSG00457/ with this game's folder in it
// (CR1-U, CRO-U and CR2-U's games' data in its add-ons, ux0/addcont/PCSG00457/<addon>/) -, found
// from Vita3K's folder (its own, or the pref path its config.yml names), ux0, ux0/app, a dump's
// folder (its app/; an archive's "<title> (JPN)/app/<id>/" a folder or two down), the install
// or the game's folder itself
struct VitaInstall {
    std::string root;  // <id>/ or PCSG00457/
    bool trilogy = false;
    std::string addon; // (the trilogy's: its add-on's folder, "" none)
};
std::string addonOf(const SetupGame& g, const std::string& root) {
    if (!*g.trilogyAddon) return {};
    const std::string a = parentOf(parentOf(root)) + "addcont/PCSG00457/" + g.trilogyAddon + "/";
    return isDir(a) ? a : std::string();
}
// whether a folder named `n` beside the release's own (in vita/, or a folder picked) can hold a copy of it: not a hidden
// one (any port's unpacked archive or add-on, .cro.unpack/ while CRO-U unpacks the trilogy - CR2's parts in it), nor any
// port's staged copy (<name>.part, the trilogy's PCSG00457.part/ with what a carry took into it), nor another's set
// aside - this port's <name>.cr2.old, an earlier build's <id>.old and the trilogy's shared PCSG00457.old are (a setup
// puts them back)
bool mayHoldCopy(const SetupGame& g, const std::string& n) {
    if (n.empty() || n[0] == '.' || endsWith(n, ".part")) return false;
    return !endsWith(n, ".old") || endsWith(n, ownName("old").c_str()) || n == "PCSG00457.old" || (*g.vitaId && n == std::string(g.vitaId) + ".old");
}

bool findVitaInstall(const std::string& picked, const SetupGame& g, VitaInstall& out, int depth = 0) {
    const std::string p = withSlash(picked), id = g.vitaId, tri = g.trilogyDir;
    std::vector<std::string> tops = {p, p + "app/", p + "ux0/app/", parentOf(p), parentOf(parentOf(p))};
    if (depth == 0) // (a dump's own folder or an archive's: the app/ a folder or two down)
        for (const std::string& top : {p, p + "app/"}) {
            int count = 0;
            char** names = SDL_GlobDirectory(top.c_str(), "*", 0, &count);
            for (int k = 0; names && k < count; ++k)
                if (mayHoldCopy(g, names[k]) && isDir(top + names[k])) tops.push_back(withSlash(top + names[k])), tops.push_back(withSlash(top + names[k]) + "app/");
            SDL_free(names);
        }
    auto usable = [&](const std::string& root, bool trilogy) {
        if (!isDir(root)) return false;
        if (!trilogy) return encryptedVita(root) || g.vitaOk(root);
        return isDir(root + tri) && (encryptedVita(root) || g.vitaOk(root + tri + "/") || !addonOf(g, root).empty());
    };
    std::string lacking; // (the trilogy without this game's add-on: said so)
    for (const std::string& top : tops) {
        if (top.empty()) continue;
        for (const std::string& root : {top + id + "/", baseName(top) == id ? top : std::string()})
            if (!root.empty() && usable(root, false)) return out = {root, false, {}}, true;
        if (tri.empty()) continue;
        for (const std::string& root : {top + "PCSG00457/", baseName(top) == "PCSG00457" ? top : std::string()}) {
            if (!root.empty() && usable(root, true)) return out = {root, true, addonOf(g, root)}, true;
            if (!root.empty() && isDir(root + tri) && lacking.empty()) lacking = root;
        }
    }
    if (!lacking.empty()) out = {lacking, true, {}};
    // (Vita3K's own folder: its config.yml's pref-path, where its ux0 is)
    size_t size = 0;
    if (char* text = static_cast<char*>(SDL_LoadFile((p + "config.yml").c_str(), &size))) {
        const std::string all(text, size);
        SDL_free(text);
        const size_t at = all.find("pref-path:");
        if (at != std::string::npos && depth < 2) {
            std::string pref = all.substr(at + 10, all.find('\n', at) - at - 10);
            pref.erase(0, pref.find_first_not_of(" \t'\""));
            while (!pref.empty() && (pref.back() == '\r' || pref.back() == ' ' || pref.back() == '\'' || pref.back() == '"')) pref.pop_back();
            if (pref.rfind("./", 0) == 0 || pref.rfind(".\\", 0) == 0 || pref == ".") pref = p + pref.substr(std::min<size_t>(pref.size(), 2)); // (relative: Vita3K's folder's)
            if (!pref.empty() && withSlash(pref) != p) return findVitaInstall(pref, g, out, depth + 1);
        }
    }
    return false;
}

// (the Prequel Trilogy's games: their folders and programs side by side in its PCSG00457/ - CR3 itself too)
const char* const kTrilogyGames[] = {"CR1", "CRO", "CR2", "CR3"};
// a trilogy game's own entries in PCSG00457/: its folder, its program, the program decrypted beside it
std::vector<std::string> trilogyEntries(const std::string& game) { return {game, game + ".self", game + ".elf"}; }
std::vector<std::string> otherTrilogyEntries(const std::string& tri) { // (the other games' - "": every game's)
    std::vector<std::string> out;
    for (const char* other : kTrilogyGames)
        if (tri != other)
            for (const std::string& e : trilogyEntries(other)) out.push_back(e);
    return out;
}
std::string noSlash(std::string p) { // (a link's own path: "link/" would be its target)
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    return p;
}
bool present(const std::string& p) { // (there - a link too, never followed)
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::symlink_status(fsPath(noSlash(p)), ec));
}
bool realDir(const std::string& p) { // (a folder, not a link to one)
    std::error_code ec;
    return std::filesystem::is_directory(std::filesystem::symlink_status(fsPath(noSlash(p)), ec));
}
// The setup's lock (<game folder>/cr2-prepare.lock - runPrepare's, and runSetup's in the game's own first start): a
// file the system holds for this process alone and lets go of when it ends, however it ends (a cancelled step's
// process is ended: no clean-up runs). Taken: no other step runs. `held`: another holds it - not a lock the folder
// (or its filesystem) can't take, which isn't told as another setup: the game's own setup would never start
struct StepLock {
    bool held = false; // (take's false: another run has it - else the folder can't be written)
    static int& here() { // (held by this process: runPrepare's, round the runSetup it answers - not taken again there)
        static int n = 0;
        return n;
    }
    static int& trilogyHere() { // (the trilogy's shared lock held by this process - its count apart: see takeTrilogy)
        static int n = 0;
        return n;
    }
    int& count; // (which of the two this one counts in)
    StepLock() : count(here()) {}
    explicit StepLock(int& counter) : count(counter) {}
#ifdef _WIN32
    HANDLE h = INVALID_HANDLE_VALUE;
    bool take(const std::string& path) {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h), --count; // (a second try - the profile folder's: the first one let go of)
        h = CreateFileW(fsPath(path).wstring().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        held = h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
        if (h != INVALID_HANDLE_VALUE) ++count;
        return h != INVALID_HANDLE_VALUE;
    }
    ~StepLock() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h), --count;
    }
#else
    int fd = -1;
    bool got = false;
    bool take(const std::string& path) {
        if (fd >= 0) close(fd), fd = -1, count -= got; // (a second try - the profile folder's: the first one let go of)
        fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        got = fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0;
        held = fd >= 0 && !got && errno == EWOULDBLOCK;
        if (got) ++count;
        return got;
    }
    ~StepLock() {
        if (fd >= 0) close(fd);
        if (got) --count;
    }
#endif
};
// The trilogy's vita/PCSG00457/ is shared by the four ports, and each port's setup lock is its own file: one file
// for the trilogy's folder alone, vita/PCSG00457.lock - the same name, flock / an exclusive open, in CR1-U, CRO-U,
// CR2-U, CR3-U - held round an install there (its .part, the carry, the publish, the list's removal) and every
// recovery of a .part and its list. Never removed. False: another run - maybe another port's - holds it, its .part no
// leftover. Taken already by this process: not again. One that can't be taken at all (vita/ not writable): on, as the
// setup lock - what follows fails as the folder's
bool takeTrilogy(StepLock& lock, const std::string& v) {
    if (StepLock::trilogyHere() > 0 || lock.take(v + "PCSG00457.lock") || !lock.held) return true;
    SDL_Log("setup: another setup - maybe another Chaos Rings port's - holds %sPCSG00457.lock: the trilogy's folder left as it is", v.c_str());
    return false;
}
// The trilogy's vita/PCSG00457/ can be shared: CR1-U, CRO-U, CR2-U and CR3-U set theirs up in the same one when their
// game folders are one (an AppImage's folder, /Applications). A trilogy setup carries the other games' entries into its
// staged PCSG00457.part/ before it takes the place, and back if it doesn't. The carry's list, beside the trilogy's
// folder (never in the staged copy: a publish would take it along): the entries about to be moved, one a line, written
// before the first - the four ports write and read it alike. Read back: a trilogy entry's name alone, never a path
std::string carriedList(const std::string& done) { return noSlash(done) + ".carried"; }
// (false: a list there that can't be opened or read to its end - what it names unknown, so nothing it may name is
// dropped; as CR1-U's. No list: true, none - nothing was carried)
bool readCarried(const std::string& done, std::vector<std::string>& out) {
    out.clear();
    const std::string list = carriedList(done);
    if (!present(list)) return true;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(fsPath(list), ec)) return false; // (a folder in its place: not a list read)
    std::ifstream f(fsPath(list), std::ios::binary);
    if (!f.is_open()) return false;
    const std::vector<std::string> all = otherTrilogyEntries("");
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (std::find(all.begin(), all.end(), line) != all.end()) out.push_back(line);
    }
    return f.eof() && !f.bad(); // (stopped by a read error, not at its end: not all read)
}
bool writeCarried(const std::string& done, const std::vector<std::string>& entries) {
    std::string text;
    for (const std::string& e : entries) text += e + "\n";
    return crstorage::replaceFile(carriedList(done), text);
}
// The other games' entries a trilogy setup carried into its staged copy (`part`) put back: into `done` - its .old where
// publish couldn't put that back -, made anew where neither is there. False: one couldn't go back (`part` and the list
// are then kept, not removed: nothing lost). `anyPort`: a staged copy a cut-short run left - maybe another port's, whose
// carry took this game's too: only what its list names goes back, any game's, and only where that place is empty (one
// whose place is taken is that run's new copy, dropped with `part`); no list, nothing was carried - its staged copy,
// partial perhaps, is never put in place. A list there that can't be read: false, `part` and the list both kept (what
// it named may be another port's only copy - dropping `part` as if none were listed lost it)
bool putCarriedBack(const std::string& part, const std::string& done, const std::string& tri, bool anyPort = false) {
    std::string to = done;
    if (!realDir(done)) {
        const std::string old = oldOf(done); // (the trilogy's: PCSG00457.old/)
        if (realDir(old)) to = old;
    }
    std::vector<std::string> named = otherTrilogyEntries(tri), left;
    if (anyPort && !readCarried(done, named)) { // (for a start that can read it)
        SDL_Log("setup: %s can't be read - %s kept, nothing in it dropped", carriedList(done).c_str(), part.c_str());
        return false;
    }
    for (const std::string& e : named)
        if (present(part + e) && !(anyPort && realDir(to) && present(to + e))) left.push_back(e);
    if (left.empty()) return SDL_RemovePath(carriedList(done).c_str()), true;
    if (!realDir(to) && (present(done) || !SDL_CreateDirectory(noSlash(done).c_str()))) to.clear();
    bool all = !to.empty();
    for (const std::string& e : left)
        all = all && !present(to + e) && SDL_RenamePath((part + e).c_str(), (to + e).c_str());
    if (!all) SDL_Log("setup: the other games' parts carried into %s couldn't all go back to %s - kept there", part.c_str(), done.c_str());
    else SDL_RemovePath(carriedList(done).c_str());
    return all;
}

// The Vita release found (`in`) installed into <r>vita/<id>/ - the trilogy's PCSG00457/: a dump's
// decrypted, else copied (the trilogy's own files and this game's folder, not the other games'), the
// trilogy's add-on (this game's data) merged into this game's folder, its program decrypted beside it
// (vitaProgram). 1 done (`dest` this game's folder), 0 can't be written there, -1 not usable (`why`
// says, else `notGame`: not the game as the port reads it)
int installVita(const SetupGame& g, const VitaInstall& in, const std::string& r, std::string& dest, std::string& why, bool& notGame) {
    const std::string tri = g.trilogyDir, name = in.trilogy ? "PCSG00457" : g.vitaId;
    const std::string v = r + "vita/", done = v + name + "/", part = partOf(done); // (PCSG00457.part/; else <id>.cr2.part/)
    if (!isDir(v) && !SDL_CreateDirectory(v.c_str())) return 0;
    // (the trilogy's folder shared: its lock held through all of it - the .part made, the carry, the publish. Another
    // run's there now: refused - -1, not `notGame`, the folder's failure - not taken for a leftover, nor tried elsewhere)
    StepLock shared(StepLock::trilogyHere());
    if (in.trilogy && !takeTrilogy(shared, v)) return lastFailed() = Failed::CantBeWritten, -1;
    if (isDir(part)) { // (one a run cut short left - maybe another port's: the parts its list says it carried back first)
        if (in.trilogy && realDir(part) && !putCarriedBack(part, done, tri, true)) return 0;
        removeTree(part);
    }
    // (the copy there set aside by a run cut short - oldOf -, none in its place: back first, as publish would put it -
    // before the carry below, so the other games' parts in it go along rather than with the .old)
    if (const std::string old = oldOf(noSlash(done)); !present(done) && isDir(old) && !SDL_RenamePath(old.c_str(), noSlash(done).c_str())) return 0;
    { // (room for it: the decrypted copy - the add-on's too - beside what it is decrypted from)
        const uint64_t need = treeBytes(in.root) + (in.addon.empty() ? 0 : treeBytes(in.addon));
        std::error_code ec;
        const std::filesystem::space_info room = std::filesystem::space(fsPath(v), ec);
        if (!ec && room.available < need + (64u << 20)) {
            why = trf("it needs about {0} GB free in {1}, and there is {2} GB", {gb(double(need)), v, gb(double(room.available))});
            return lastFailed() = Failed::CantBeWritten, notGame = true, -1; // (the folder's lack, not the copy's: --prepare's 1)
        }
    }
    bool good;
    if (encryptedVita(in.root)) {
        {
            Progress bar(g.title, tr("Decrypting the Vita release ..."));
            good = decryptVita(in.root, part, &why, [&](double x) { bar.show(x); });
        }
        if (!good) return removeTree(part), lastFailed() == Failed::CantBeWritten ? 0 : (notGame = true, -1);
        if (in.trilogy) // (the dump's other games: the copies set up in PCSG00457/ are theirs)
            for (const std::string& e : otherTrilogyEntries(tri)) removeTree(isDir(part + e) ? part + e + "/" : part + e);
    } else {
        Progress bar(g.title, tr("Copying the Vita release ..."));
        Copier copy{[&](double x) { bar.show(x); }, treeBytes(in.root)}; // (the trilogy's other games left: the bar ends short)
        good = SDL_CreateDirectory(part.c_str());
        struct Ctx {
            Copier* c;
            std::string part, only;
            bool ok = true;
        } ctx{&copy, part, in.trilogy ? tri : std::string()};
        if (good)
            good = SDL_EnumerateDirectory( // (false: a folder that can't be read - not copied in part)
                in.root.c_str(),
                [](void* user, const char* parent, const char* n) -> SDL_EnumerationResult {
                    Ctx& x = *static_cast<Ctx*>(user);
                    const std::string p = std::string(parent) + n, s = n;
                    if (!x.only.empty())
                        for (const std::string& e : otherTrilogyEntries(x.only))
                            if (s == e) return SDL_ENUM_CONTINUE;
                    x.ok = isDir(p) ? x.c->tree(withSlash(p), x.part + s) : x.c->file(p, x.part + s);
                    return x.ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
                },
                &ctx);
        good = good && ctx.ok;
        if (!good) return removeTree(part), 0;
    }
    if (!in.addon.empty()) { // (the trilogy's add-on: this game's data, into its folder)
        const std::string a = v + ownName("addon.part") + "/";
        if (isDir(a)) removeTree(a);
        if (encryptedVita(in.addon)) {
            {
                Progress bar(g.title, tr("Decrypting the game's add-on ..."));
                good = decryptVita(in.addon, a, &why, [&](double x) { bar.show(x); });
            }
            if (good && !isDir(a + tri + "/")) return removeTree(a), removeTree(part), notGame = true, -1; // (an add-on without this game's folder)
            good = good && mergeInto(a + tri + "/", part + tri + "/");
        } else {
            if (!isDir(in.addon + tri + "/")) return removeTree(part), notGame = true, -1; // (an add-on without this game's folder)
            Progress bar(g.title, tr("Copying the game's add-on ..."));
            Copier copy{[&](double x) { bar.show(x); }, treeBytes(in.addon + tri + "/")};
            good = copy.tree(in.addon + tri + "/", part + tri);
        }
        removeTree(a);
        if (!good) return removeTree(part), why.empty() || lastFailed() == Failed::CantBeWritten ? 0 : (notGame = true, -1);
    }
    if (g.vitaProgram) { // (its program, encrypted: decrypted beside it - <name>.elf)
        const std::string program = in.trilogy ? tri + ".self" : std::string("eboot.bin");
        size_t size = 0;
        std::vector<uint8_t> self;
        if (void* d = SDL_LoadFile((part + program).c_str(), &size)) self.assign(static_cast<uint8_t*>(d), static_cast<uint8_t*>(d) + size), SDL_free(d);
        const std::string elfName = part + program.substr(0, program.rfind('.')) + ".elf";
        if (selfEncrypted(self) && !exists(elfName)) { // (a copy an earlier setup made has it decrypted beside it already)
            uint8_t klic[16];
            std::vector<uint8_t> elf;
            if (!klicenseeOf(in.root, name, klic)) why = trf("{0}: no licence to decrypt it with (the dump's work.bin, Vita3K's ux0/license)", {program});
            else if (decryptSelf(self, klic, elf, &why)) {
                const std::string to = part + program.substr(0, program.rfind('.')) + ".elf";
                SDL_IOStream* o = SDL_IOFromFile(to.c_str(), "wb");
                bool wrote = o && SDL_WriteIO(o, elf.data(), elf.size()) == elf.size();
                if (o) wrote = SDL_CloseIO(o) && wrote; // (a close that can't flush: the ELF short)
                if (!wrote) return removeTree(part), 0;
            } else why = trf("{0}: {1}", {program, why});
            if (!why.empty()) return removeTree(part), notGame = true, -1;
        }
    }
    // (the game's, as the port reads it, before an earlier copy is touched - that one kept when it isn't, or can't be replaced)
    if (!g.vitaOk(in.trilogy ? part + tri + "/" : part) && !g.vitaOk(part)) return removeTree(part), notGame = true, -1;
    // (the trilogy's folder can be shared - CR1-U, CRO-U and CR3-U set theirs up in the same vita/PCSG00457/ when the game
    // folders are one: their games and programs go along into the new copy, and back if it doesn't take the place. A link
    // there is replaced as a link: what it points to is left as it is)
    bool carried = true;
    std::vector<std::string> moving;
    if (in.trilogy) {
        if (realDir(done))
            for (const std::string& e : otherTrilogyEntries(tri))
                if (present(done + e)) moving.push_back(e);
        // (listed before the first is moved: a recovery after a cut-short run puts back what is on it, nothing else.
        // Nothing to move: no list either - one an earlier run couldn't remove would be read against this run's .part)
        const std::string list = carriedList(done);
        if (moving.empty() ? !SDL_RemovePath(list.c_str()) && present(list) : !writeCarried(done, moving)) return removeTree(part), 0;
    }
    for (const std::string& e : moving)
        if (carried) {
            if (present(part + e)) removeTree(isDir(part + e) ? part + e + "/" : part + e); // (never the dump's: the copy set up there is that game's)
            carried = SDL_RenamePath((done + e).c_str(), (part + e).c_str());
        }
    if (!carried || !publish(part, done)) { // (the one there before kept until this one is in place)
        if (!in.trilogy || putCarriedBack(part, done, tri)) removeTree(part);
        return 0;
    }
    if (in.trilogy) SDL_RemovePath(carriedList(done).c_str()); // (in place, the carried with it: the list done with)
    dest = in.trilogy ? done + tri + "/" : done;
    return 1;
}

// a job done in the game folder, else - it can't be written there - in the profile folder: `job`
// returns 1 done, 0 not (the next folder tried), -1 not and no use trying again
bool inGameFolder(const std::vector<std::string>& roots, const std::function<int(const std::string&)>& job) {
    for (const std::string& r : roots) {
        bool had[4];
        static const char* const kKinds[4] = {"ios", "android", "vita", "translation"};
        for (int k = 0; k < 4; ++k) had[k] = isDir(r + kKinds[k]);
        const int got = job(r);
        if (got <= 0) // (a folder it made for nothing: gone again - SDL_RemovePath takes an empty one alone)
            for (int k = 0; k < 4; ++k)
                if (!had[k]) SDL_RemovePath((r + kKinds[k]).c_str());
        if (got != 0) return got > 0;
    }
    return false;
}

// the Android files: those picked that are packages, and beside them the OBB of its name and the
// APKs carrying its package (not every APK in a downloads folder - another game's)
std::vector<std::string> androidFiles(const SetupGame& g, const std::vector<std::string>& picked) {
    std::vector<std::string> files;
    auto add = [&](const std::string& f) {
        if (std::find(files.begin(), files.end(), f) == files.end()) files.push_back(f);
    };
    bool obb = false, apk = false;
    for (const std::string& f : picked) {
        if (endsWith(f, ".apks") || endsWith(f, ".xapk") || endsWith(f, ".zip")) add(f), obb = apk = true; // (a .zip: --prepare's, told apart as an .apks - androidOk says)
        else if (endsWith(f, ".obb")) add(f), obb = true;
        else if (endsWith(f, ".apk")) add(f), apk = true;
    }
    std::vector<std::string> dirs;
    for (const std::string& f : picked)
        if (const std::string d = parentOf(f); !d.empty() && std::find(dirs.begin(), dirs.end(), d) == dirs.end()) dirs.push_back(d);
    std::string pkg = g.package;
    for (char& c : pkg) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (const std::string& d : dirs) {
        int count = 0;
        char** names = SDL_GlobDirectory(d.c_str(), "*", 0, &count);
        for (int k = 0; names && k < count; ++k) {
            const std::string n = names[k];
            std::string low = n;
            for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (!obb && n == g.obbHint) add(d + n);
            if (!apk && !pkg.empty() && endsWith(low, ".apk") && low.find(pkg) != std::string::npos) add(d + n);
        }
        SDL_free(names);
    }
    return files;
}

// whether `name` in the game folder's `kind`/ (ios, android, vita, translation) is this port's staged (`role` "part")
// or set-aside ("old") copy: <name>.cr2.<role>; an earlier build's untagged <name>.<role> where <name> is this game's
// alone - its iOS app's (iosApp), a file of its Android package's, its Vita id - and no other port's could be (a
// language's translation/en.part, the trilogy's PCSG00457.part: left). Its <name> in `base`
bool ownLeftover(const SetupGame& g, const char* kind, const std::string& name, const char* role, std::string& base) {
    auto lowered = [](std::string t) {
        for (char& c : t) c = char(std::tolower(static_cast<unsigned char>(c)));
        return t;
    };
    const std::string tagged = ownName(role), plain = std::string(".") + role;
    if (endsWith(name, tagged.c_str()) && name.size() > tagged.size()) return base = name.substr(0, name.size() - tagged.size()), true;
    if (!endsWith(name, plain.c_str()) || name.size() <= plain.size()) return false;
    base = name.substr(0, name.size() - plain.size());
    const std::string k = kind, b = lowered(base);
    if (k == "ios") return *g.iosApp && b.compare(0, std::strlen(g.iosApp), lowered(g.iosApp)) == 0 && endsWith(b, ".app");
    if (k == "android")
        return *g.package && b.find(lowered(g.package)) != std::string::npos &&
               (endsWith(b, ".obb") || endsWith(b, ".apk") || endsWith(b, ".apks") || endsWith(b, ".xapk"));
    return (k == "vita" || k == "translation") && *g.vitaId && base == g.vitaId;
}

// what a step cut short left half made in the game folder: the picks' .cr2.picked/, the copies' <name>.cr2.part,
// .cr2.unpack/ - and what it had put aside (<name>.cr2.old: publish's, the Android files'): put back where nothing took
// its place, else gone. This port's names alone (setup.hpp, kOwnTag), with the trilogy's shared PCSG00457.part/ and
// .old, and an earlier build's untagged ones where ownLeftover says they are this game's: two ports in one game folder
// each sweep their own - another's staged copy, maybe its run now, is never taken for a leftover.
// One that can't be put back where nothing took its place is the only copy: kept, and false - the step goes no further.
// The Android files are one set (runSetup removes their .old only once the whole set is the game's), so an .old there
// is a set never finished: each put back over the file that replaced it - not kept or dropped a file at a time, which
// left a new APK with the old OBB and the old APK gone. The trilogy's shared vita/PCSG00457.part/ - another port's run
// cut short too - first gives back the parts its list says it carried (CR2's own among them, another port's carry); those
// that can't go back: the .part kept with them, and false
bool removeLeftovers(const SetupGame& g, const std::string& root) {
    bool kept = true;
    if (const std::string picked = root + ownName("picked") + "/"; isDir(picked)) removeTree(picked);
    const std::string trilogyPart = root + "vita/PCSG00457.part/";
    // (the trilogy's shared folder under its own lock, held through the sweep below: another run there now - maybe
    // another port's - its .part, .old and list are no leftovers: left as they are, and not this sweep's failure)
    StepLock shared(StepLock::trilogyHere());
    const bool busy = (realDir(trilogyPart) || present(root + "vita/PCSG00457.old")) && !takeTrilogy(shared, root + "vita/");
    const bool uncarried = busy || !realDir(trilogyPart) || putCarriedBack(trilogyPart, root + "vita/PCSG00457/", "", true);
    if (!uncarried)
        kept = false, std::printf("%s holds the other games' parts that can't be put back - it is kept; set up again once the folder can be written.\n", trilogyPart.c_str());
    for (const char* kind : {"ios", "android", "vita", "translation"}) {
        const std::string dir = root + kind + "/";
        const bool set = std::string(kind) == "android";
        int count = 0;
        char** names = SDL_GlobDirectory(dir.c_str(), "*", 0, &count);
        for (int k = 0; names && k < count; ++k) {
            const std::string n = names[k], p = dir + n;
            if (busy && std::string(kind) == "vita" && n.compare(0, 10, "PCSG00457.") == 0) continue;
            // (the trilogy's shared PCSG00457.part/ and .old - the four ports' protocol, untagged -, else this port's own:
            // anything else - another port's <name>.<tag>.part, an untagged .part, .old, .unpack, .addon.part that could
            // be another's -: left as it is)
            const bool vita = std::string(kind) == "vita";
            std::string base;
            if ((vita && n == "PCSG00457.old" && (base = "PCSG00457", true)) || ownLeftover(g, kind, n, "old", base)) {
                const std::string live = dir + base;
                if (!set && exists(live)) { // (its new one in place: the set-aside one done with)
                    if (isDir(p)) removeTree(withSlash(p));
                    else SDL_RemovePath(p.c_str());
                } else if (!SDL_RenamePath(p.c_str(), live.c_str()))
                    kept = false, std::printf("%s can't be put back as %s (%s) - it is kept; set up again once the folder can be written.\n", p.c_str(), baseName(live).c_str(), SDL_GetError());
                continue;
            }
            if (!(vita && n == "PCSG00457.part") && n != ownName("unpack") && n != ownName("addon.part") && !ownLeftover(g, kind, n, "part", base)) continue;
            if (!uncarried && withSlash(p) == trilogyPart) continue;
            if (isDir(p)) removeTree(withSlash(p));
            else SDL_RemovePath(p.c_str());
        }
        SDL_free(names);
    }
    return kept;
}

} // namespace

bool runSetup(const SetupGame& g, const std::string& folder, const std::string& fallback, SetupResult& out) {
    std::vector<std::string> roots{withSlash(folder)};
    if (!fallback.empty() && withSlash(fallback) != roots[0]) roots.push_back(withSlash(fallback));
    // One setup at a time, as --prepare's: its lock taken in each folder this may write in - the game folder, and the
    // profile folder a write falls back on where the game folder can't take it - before anything is changed, and held
    // until this ends. Without it two at once (a launcher's --prepare and the game's own first start, two game windows)
    // took each other's staged copies, and what a run cut short left was never recovered first - an Android .old, the
    // only good copy, was then deleted. Under each, first, as runPrepare: removeLeftovers. Each folder its own StepLock
    // (one taken again lets the first go), all taken here rather than at the fall-back's write: refused before anything
    // is written, and said once. runPrepare's own runSetup: the first folder (its) taken there already
    StepLock locks[2];
    const bool prepared = StepLock::here() > 0;
    for (size_t k = 0; k < roots.size() && k < 2; ++k) {
        const std::string& r = roots[k];
        if (prepared && k == 0) continue;
        SDL_CreateDirectory(r.c_str()); // (as runPrepare: a game folder not made yet locked, not passed over)
        if (!locks[k].take(r + "cr2-prepare.lock")) {
            if (locks[k].held) { // (another's: told, nothing touched - its staged copies are its own. --prepare's: its 1)
                lastFailed() = Failed::CantBeWritten;
                tell(g, trf("Another setup of {0} is running in {1}. Wait for it to end, then start {2} again.", {g.title, r, g.port}));
                return false;
            }
            SDL_Log("setup: no lock can be taken in %s - going on without it (the folder can't be written, or takes no lock)", r.c_str());
            continue;
        }
        if (!removeLeftovers(g, r)) { // (a copy it can't put back is the only one: kept, and no step runs)
            lastFailed() = Failed::CantBeWritten;
            tell(g, trf("A setup cut short left copies in {0} that can't be put back in place - they are kept. Start {1} again once the folder can be written.",
                        {r, g.port}));
            return false;
        }
    }
    staging() = roots[0] + ownName("picked") + "/"; // (the picks handed over as URIs, copied in: gone when this ends)
    struct Tidy {
        ~Tidy() {
            if (isDir(staging())) removeTree(staging());
        }
    } tidy;
    for (;;) {
        std::string text = trf("{0} plays your own copy of {1}. Choose where it is - any one of them; the files it needs are copied into its folder:",
                               {g.port, g.title}) +
                           "\n\n";
        const bool obb = endsWith(g.obbHint, ".obb"); // (CR3: no OBB - its .apks, or the APK and its asset packs)
        const std::string androidLine = "  " + (obb ? trf("Android - the APK and its {0} (both at once)", {g.obbHint})
                                                    : std::string(tr("Android - the .apks (or the APK and its asset packs, all at once)"))) + "\n";
        if (phone())
            text += "  " + std::string(tr("iOS - the .ipa (an unpacked .app: copy it into ios/ over USB)")) + "\n" + androidLine + "  " +
                    tr("Vita - a NoNpDrm dump: packed (.zip, .rar, .vpk), or its folder copied in over USB") + "\n\n" +
                    tr("What is copied into its folder over USB is found with Look again.") + "\n\n";
        else
            text += "  " + std::string(tr("iOS - the .ipa (or a file in its unpacked .app)")) + "\n" + androidLine + "  " +
                    trf("Vita - Vita3K's folder with the game installed (or the game's {0} folder)", {g.vitaId}) + "\n\n";
        text += trf("Its folder: {0}", {roots[0]});
        const bool any = !out.ios.empty() || !out.android.empty() || !out.vita.empty();
        if (any) {
            text += "\n\n" + std::string(tr("In place:"));
            if (!out.ios.empty()) text += "\n  " + trf("iOS: {0}", {out.ios});
            if (!out.android.empty()) text += "\n  " + trf("Android: {0}", {out.android});
            if (!out.vita.empty()) text += "\n  " + trf("Vita: {0}", {out.vita});
            if (!out.patch.empty()) text += "\n  " + trf("Its fan translation: {0}", {out.patch});
            if (!g.oneRelease) text += "\n\n" + std::string(tr("More of them add to it (the Vita's voices and music, Android's art); or Start."));
        }
        std::vector<std::pair<int, const char*>> buttons = {
            {1, tr("iOS (.ipa)...")}, {2, obb ? tr("Android (APK + OBB)...") : tr("Android (.apks)...")}, {3, phone() ? tr("Vita...") : tr("Vita / Vita3K...")}};
        if (any) buttons.push_back({4, tr("Start")});
        else if (phone()) buttons.push_back({5, tr("Look again")}); // (copied in over USB meanwhile: found as on any start)
        buttons.push_back({0, tr("Quit")});
        const int choice = ask(g, text, buttons, SDL_MESSAGEBOX_INFORMATION);
        if (choice <= 0) return false;
        if (choice == 4 || choice == 5) return true;
        if (choice == 1) { // (the .ipa unpacked into ios/; an unpacked .app copied there)
            const SDL_DialogFileFilter kIpa[] = {{tr("iOS app (.ipa)"), "ipa"}, {tr("Any file (one in an unpacked .app)"), "*"}};
            const std::vector<std::string> picked = pickFiles(g, kIpa, 2, false);
            if (picked.empty()) continue;
            const std::string& f = picked.front();
            if (phone() && !endsWith(f, ".ipa")) {
                tell(g, trf("That isn't an .ipa. Choose the .ipa - or copy the unpacked .app into {0} over USB, then Look again.", {roots[0] + "ios/"}));
                continue;
            }
            std::string app, why;
            bool ok;
            if (endsWith(f, ".ipa") || endsWith(f, ".zip")) {
                Progress bar(g.title, trf("Unpacking {0} ...", {baseName(f)}));
                ok = inGameFolder(roots, [&](const std::string& r) {
                    SDL_CreateDirectory((r + "ios").c_str());
                    if (unpackIpa(f, r + "ios/", app, &why, [&](double v) { bar.show(v); }, g.iosOk)) return 1;
                    return isDir(r + "ios") && lastFailed() != Failed::CantBe && lastFailed() != Failed::CantBeWritten ? -1 : 0; // (a broken .ipa: the same anywhere)
                });
            } else {
                std::string dir = parentOf(f);
                while (!dir.empty() && !endsWith(dir.substr(0, dir.size() - 1), ".app")) { // (up to the root - parentOf("/") is "/" -, no further)
                    const std::string up = parentOf(dir);
                    dir = up != dir ? up : std::string();
                }
                if (dir.empty()) dir = parentOf(f);
                if (!g.iosOk(dir)) {
                    tell(g, trf("No {0} data in {1}", {g.title, dir}));
                    continue;
                }
                Progress bar(g.title, trf("Copying {0} ...", {baseName(dir)}));
                Copier copy{[&](double v) { bar.show(v); }, treeBytes(dir)};
                ok = inGameFolder(roots, [&](const std::string& r) {
                    SDL_CreateDirectory((r + "ios").c_str());
                    const std::string done = r + "ios/" + baseName(dir) + "/", part = partOf(done);
                    copy.done = 0;
                    if (!copy.tree(dir, part) || !publish(part, done)) return removeTree(part), lastFailed() = Failed::CantBeWritten, 0;
                    app = done;
                    return 1;
                });
                why = tr("can't be written");
            }
            if (!ok && lastFailed() == Failed::NotInIt) { // (an .ipa of another game: an earlier app kept)
                tell(g, trf("{0} isn't {1}'s iOS release.", {baseName(f), g.title}));
                continue;
            }
            if (!ok) {
                tell(g, trf("{0}: {1}", {baseName(f), why}));
                continue;
            }
            if (!g.iosOk(app)) {
                removeTree(app);
                tell(g, trf("{0} isn't {1}'s iOS release.", {baseName(f), g.title}));
                continue;
            }
            out.ios = app;
        } else if (choice == 2) { // (the APK and the OBB - or the .apks - copied into android/)
            const SDL_DialogFileFilter kAndroid[] = {{tr("Android (.apk, .obb, .apks)"), "apk;obb;apks;xapk"}, {tr("Any file"), "*"}};
            const std::vector<std::string> picked = pickFiles(g, kAndroid, 2, true);
            if (picked.empty()) continue;
            const std::vector<std::string> files = androidFiles(g, picked);
            if (files.empty()) {
                tell(g, trf("Choose {0}'s Android release: the APK and its {1}, both at once.", {g.title, g.obbHint}));
                continue;
            }
            uint64_t total = 0;
            for (const std::string& f : files) total += fileBytes(f);
            Progress bar(g.title, tr("Copying the Android release ..."));
            Copier copy{[&](double v) { bar.show(v); }, total};
            std::string dest;
            bool notGame = false;
            const bool ok = inGameFolder(roots, [&](const std::string& r) {
                const std::string a = r + "android/";
                if (!isDir(a) && !SDL_CreateDirectory(a.c_str())) return lastFailed() = Failed::CantBeWritten, 0;
                copy.done = 0;
                // (all of them copied as <name>.cr2.part first - a step cut short leaves those alone, removed at the next -, then put
                // in place; the files they replace kept aside (<name>.cr2.old) until the set is the game's, put back when it isn't)
                std::vector<std::string> made, aside;
                // (`to` kept aside as <to>.cr2.old. One there already is a set never finished - one cut short after its
                // file was placed, before the check, or an undo that couldn't put it back: the .old the only good copy,
                // `to` the file that replaced it - so put back over that first, as removeLeftovers does, then kept aside
                // as any: not deleted, which left only the unchecked new file)
                auto setAside = [](const std::string& to) {
                    const std::string old = oldOf(to);
                    if (exists(old) && !SDL_RenamePath(old.c_str(), to.c_str())) return false;
                    return SDL_RenamePath(to.c_str(), old.c_str());
                };
                auto undo = [&] {
                    for (const std::string& m : made) SDL_RemovePath(m.c_str());
                    for (const std::string& o : aside) SDL_RenamePath(oldOf(o).c_str(), o.c_str());
                };
                for (const std::string& f : files) {
                    const std::string to = a + baseName(f);
                    const bool placed = staged(f) ? SDL_RenamePath(f.c_str(), partOf(to).c_str()) : copy.file(f, partOf(to)); // (a pick copied in: moved)
                    if (!placed) {
                        for (const std::string& g2 : files) SDL_RemovePath(partOf(a + baseName(g2)).c_str());
                        return lastFailed() = exists(f) ? Failed::CantBeWritten : Failed::CantBe, 0;
                    }
                }
                for (const std::string& f : files) {
                    const std::string to = a + baseName(f);
                    // (two picks of one name, from two folders: their one .part placed by the first - the file there now
                    // this try's own, no original: set aside, it would take the real one's .old, and a failure put it back)
                    if (std::find(made.begin(), made.end(), to) != made.end()) continue;
                    bool cleared = true;
                    if (exists(to) && (cleared = setAside(to))) aside.push_back(to);
                    if (!cleared || !SDL_RenamePath(partOf(to).c_str(), to.c_str())) {
                        undo();
                        for (const std::string& g2 : files) SDL_RemovePath(partOf(a + baseName(g2)).c_str());
                        return lastFailed() = Failed::CantBeWritten, 0;
                    }
                    made.push_back(to);
                }
                // (no APK chosen nor one by its package's name: each APK beside the picks tried in turn -
                // CR1's is named 05818-chaos-rings-1.1.1.apk -, the one that makes it whole kept)
                if (!g.androidOk(a) && std::none_of(files.begin(), files.end(), [](const std::string& f) { return endsWith(f, ".apk") || endsWith(f, ".apks") || endsWith(f, ".xapk") || endsWith(f, ".zip"); }))
                    for (const std::string& d : {parentOf(files.front())}) {
                        int count = 0;
                        char** names = SDL_GlobDirectory(d.c_str(), "*.apk", SDL_GLOB_CASEINSENSITIVE, &count);
                        for (int k = 0; names && k < count && !g.androidOk(a); ++k) {
                            const std::string from = d + names[k], to = a + names[k];
                            if (std::find(made.begin(), made.end(), to) != made.end()) continue; // (a pick itself, placed already)
                            if (fileBytes(from) > (uint64_t(256) << 20) || !copy.file(from, partOf(to))) continue; // (an APK, not a game's data)
                            // (an earlier APK of that name - a setup's before - kept aside as the picks' replaced files are, not
                            // copied over: a copy that failed, or didn't make the set whole, removed it)
                            const bool had = exists(to);
                            if (had && !setAside(to)) {
                                SDL_RemovePath(partOf(to).c_str());
                                continue;
                            }
                            if (SDL_RenamePath(partOf(to).c_str(), to.c_str()) && g.androidOk(a)) {
                                made.push_back(to);
                                if (had) aside.push_back(to);
                                continue;
                            }
                            SDL_RemovePath(partOf(to).c_str()), SDL_RemovePath(to.c_str());
                            if (had) SDL_RenamePath(oldOf(to).c_str(), to.c_str()); // (the one there before, back)
                        }
                        SDL_free(names);
                    }
                if (!g.androidOk(a)) { // (not the game's: taken out again, what they replaced put back)
                    undo();
                    notGame = true;
                    return -1;
                }
                for (const std::string& o : aside) SDL_RemovePath(oldOf(o).c_str());
                dest = a;
                return 1;
            });
            if (!ok) {
                std::string names;
                for (const std::string& f : files) names += "\n  " + baseName(f);
                tell(g, notGame ? trf("Not {0}'s Android release (or not all of it):", {g.title}) + names + "\n\n" +
                                      trf("Choose the APK and its {0}, both at once.", {g.obbHint})
                                : trf("The Android release can't be copied into {0} (nor the profile folder's).", {roots[0] + "android/"}));
                continue;
            }
            out.android = dest;
        } else if (choice == 3) { // (the Vita release copied - a NoNpDrm dump's decrypted - into vita/<id>/)
            int how = 1;
            if (phone())
                how = ask(g,
                          std::string(tr("Where is the Vita release?")) + "\n\n  " +
                              trf("A folder - copied into {0} over USB: a NoNpDrm dump's as it was dumped (its app/, and addcont/ for the "
                                  "Prequel Trilogy), Vita3K's ux0, or the game's own folder",
                                  {roots[0] + "vita/"}) +
                              "\n  " + tr("An archive - a NoNpDrm dump packed as .zip, .rar or .vpk (a .7z: unpack it on a PC)"),
                          kArchives ? std::vector<std::pair<int, const char*>>{{1, tr("Copied in...")}, {2, tr("An archive...")}, {0, tr("Back")}}
                                    : std::vector<std::pair<int, const char*>>{{1, tr("Copied in...")}, {0, tr("Back")}},
                          SDL_MESSAGEBOX_INFORMATION);
            else if (kArchives)
                how = ask(g,
                          std::string(tr("Where is the Vita release?")) + "\n\n  " + tr("A folder - Vita3K's (or its ux0), the game's own, or a NoNpDrm dump's") +
                              "\n  " + tr("An archive - a NoNpDrm dump packed as .rar, .7z, .zip or .vpk"),
                          {{1, tr("A folder...")}, {2, tr("An archive...")}, {0, tr("Back")}}, SDL_MESSAGEBOX_INFORMATION);
            if (how <= 0) continue;
            std::string picked, unpacked; // (an archive's: unpacked into vita/.cr2.unpack/, gone after)
            if (how == 2) {
                const SDL_DialogFileFilter kDump[] = {{tr("A Vita dump (.rar, .7z, .zip, .vpk)"), "rar;7z;zip;vpk"}, {tr("Any file"), "*"}};
                const std::vector<std::string> files = pickFiles(g, kDump, 2, false);
                if (files.empty()) continue;
                // (this game's parts alone: those under its title id - the trilogy's PCSG00457 and its add-on, not the other games')
                const std::string id = g.vitaId, addon = g.trilogyAddon;
                auto want = [&](const std::string& n) {
                    const std::string s = "/" + n + "/";
                    if (s.find("/" + id + "/") != std::string::npos) return true;
                    if (!*g.trilogyDir || s.find("/PCSG00457/") == std::string::npos) return false;
                    return s.find("/addcont/") == std::string::npos || (!addon.empty() && s.find("/" + addon + "/") != std::string::npos);
                };
                Progress bar(g.title, trf("Unpacking {0} ...", {baseName(files.front())}));
                std::string why;
                lastFailed() = Failed::Other; // (as `why`: nothing failed yet - a file that can't be closed fails without saying so)
                const bool ok = inGameFolder(roots, [&](const std::string& r) {
                    const std::string v = r + "vita/", u = v + ownName("unpack") + "/";
                    // (a folder that can't be made: said - the message was blank, on a phone whose vita/ was made over adb)
                    if (!isDir(v) && !SDL_CreateDirectory(v.c_str())) return why = v + " can't be made (" + SDL_GetError() + ")", 0;
                    if (isDir(u)) removeTree(u);
                    if (!SDL_CreateDirectory(u.c_str())) return why = u + " can't be made (" + SDL_GetError() + ")", 0;
                    if (unpackArchive(files.front(), u, want, &why, [&](double x) { bar.show(x); })) return unpacked = u, 1;
                    removeTree(u);
                    return lastFailed() == Failed::CantBeWritten ? 0 : -1;
                });
                if (!ok) {
                    tell(g, trf("{0}: {1}", {baseName(files.front()), why}));
                    continue;
                }
                picked = unpacked;
            } else if (phone()) { // (no folder dialog: the folder it was copied into)
                const std::string v = roots[0] + "vita/";
                SDL_CreateDirectory(v.c_str());
                if (ask(g,
                        trf("Copy the Vita release's folder into\n  {0}\nover USB from a PC - a NoNpDrm dump's as it was dumped (its app/, and addcont/ "
                            "for the Prequel Trilogy), Vita3K's ux0, or the game's own folder -, then Continue.",
                            {v}),
                        {{1, tr("Continue")}, {0, tr("Back")}}, SDL_MESSAGEBOX_INFORMATION) != 1)
                    continue;
                picked = v;
            } else {
                picked = pickFolder();
                if (picked.empty()) continue;
            }
            VitaInstall in;
            if (!findVitaInstall(picked, g, in)) {
                if (!unpacked.empty()) removeTree(unpacked);
                if (in.trilogy) // (the Prequel Trilogy, this game's data - its add-on - not with it)
                    tell(g, trf("The Prequel Trilogy keeps {0}'s data in its add-on (addcont/PCSG00457/{1}), and it isn't beside {2} - install the add-on in "
                                "Vita3K too, or choose a dump with it.",
                                {g.title, g.trilogyAddon, in.root}));
                else if (unpacked.empty())
                    tell(g, trf("No {0} ({1}) in {2} - choose Vita3K's folder, its ux0, the game's own folder or a NoNpDrm dump of it.", {g.title, g.vitaId, picked}));
                else tell(g, trf("No {0} ({1}) in the archive - choose Vita3K's folder, its ux0, the game's own folder or a NoNpDrm dump of it.", {g.title, g.vitaId}));
                continue;
            }
            // the install, into vita/<id>/: a dump's decrypted, else copied - the trilogy's own files
            // and this game's folder, not the other games' -, then the trilogy's add-on (this game's
            // data) merged into this game's folder
            const std::string tri = g.trilogyDir;
            std::string dest, why;
            bool notGame = false, busy = false;
            // (copied in decrypted, already where the install would put it: read where it is)
            const std::string placed = roots[0] + "vita/" + (in.trilogy ? std::string("PCSG00457") : std::string(g.vitaId)) + "/",
                              placedGame = in.trilogy ? placed + tri + "/" : placed;
            const bool inPlace = withSlash(in.root) == placed && !encryptedVita(in.root) && in.addon.empty() && g.vitaOk(placedGame);
            const bool ok = inPlace ? (dest = placedGame, true)
                                    : inGameFolder(roots, [&](const std::string& r) {
                                          const int got = installVita(g, in, r, dest, why, notGame);
                                          if (got == 0) lastFailed() = Failed::CantBeWritten; // (the folder's: --prepare's 1, not a wrong copy's 2)
                                          busy = busy || (got < 0 && !notGame); // (the trilogy's folder another setup's now)
                                          return got;
                                      });
            if (!ok) {
                if (!unpacked.empty()) removeTree(unpacked);
                if (notGame && !why.empty()) tell(g, trf("The Vita release in {0}: {1}", {in.root, why}));
                else if (notGame && in.trilogy && in.addon.empty())
                    tell(g, trf("The Prequel Trilogy keeps {0}'s data in its add-on (addcont/PCSG00457/{1}), and it isn't beside {2} - install it in Vita3K "
                                "too, or choose the dump with it.",
                                {g.title, g.trilogyAddon, in.root}));
                else if (notGame) tell(g, trf("{0} isn't {1}'s Vita release as the port reads it.", {in.root, g.title}));
                else if (busy) tell(g, trf("Another setup of {0} is running in {1}. Wait for it to end, then start {2} again.", {g.title, roots[0] + "vita/", g.port}));
                else tell(g, trf("The Vita release in {0} can't be copied into {1} (nor the profile folder's).", {in.root, roots[0] + "vita/"}));
                continue;
            }
            out.vita = dest;
            const std::string game = in.trilogy ? in.root + tri + "/" : in.root; // (where its fan translation is looked for)
            if (g.patchOk && (!g.untranslated || g.untranslated(dest))) { // (the fan translation, over an untranslated copy: Vita3K's ux0/rePatch/<id> by itself, else asked for - into translation/<id>/)
                out.patch.clear();
                std::string from;
                const std::string t0 = roots[0] + "translation/";
                const std::string up2 = parentOf(parentOf(game)), up3 = parentOf(up2); // (<ux0>/app/<id>/ - or the trilogy's <id>/CR3/: one more)
                for (const std::string& t : {up2 + "rePatch/" + g.vitaId + "/", up3 + "rePatch/" + g.vitaId + "/"})
                    if (from.empty() && isDir(t) && g.patchOk(t)) from = t;
                while (from.empty() && out.patch.empty()) {
                    std::vector<std::pair<int, const char*>> b = {{1, phone() ? tr("Copied in...") : tr("Choose its folder...")}};
                    if (kArchives) b.push_back({2, tr("Its archive...")});
                    b.push_back({0, tr("Without it")});
                    const int a = ask(g,
                                      trf("This Vita release is in Japanese. A fan translation puts its text over it - gbatemp's English one or "
                                          "Joseas's Spanish one: its rePatch folder ({0}), or the .rar / .zip it comes in. Is one here too?",
                                          {g.vitaId}),
                                      b, SDL_MESSAGEBOX_INFORMATION);
                    if (a == 2) { // (its archive: unpacked, its <id>/ kept as translation/<id>/)
                        const SDL_DialogFileFilter kPatch[] = {{tr("The fan translation (.rar, .zip, .7z)"), "rar;zip;7z"}, {tr("Any file"), "*"}};
                        const std::vector<std::string> files = pickFiles(g, kPatch, 2, false);
                        if (files.empty()) continue;
                        std::string got, why2;
                        {
                            Progress pbar(g.title, tr("Unpacking the fan translation ..."));
                            got = unpackPatch(g, files.front(), t0, &why2, [&](double v) { pbar.show(v); });
                        }
                        if (got.empty()) tell(g, trf("{0}: {1}", {baseName(files.front()), why2}));
                        else out.patch = got;
                        continue;
                    }
                    if (a != 1) break;
                    std::string chosen;
                    if (phone()) {
                        SDL_CreateDirectory(t0.c_str());
                        if (ask(g, trf("Copy the fan translation's rePatch folder (or the {0} in it) into\n  {1}\nover USB from a PC, then Continue.", {g.vitaId, t0}),
                                {{1, tr("Continue")}, {0, tr("Back")}}, SDL_MESSAGEBOX_INFORMATION) != 1)
                            continue;
                        chosen = t0;
                    } else if ((chosen = pickFolder()).empty()) continue;
                    for (const std::string& t : {withSlash(chosen) + g.vitaId + "/", withSlash(chosen) + "rePatch/" + g.vitaId + "/", withSlash(chosen)}) // (its own first: translation/ may hold another already)
                        if (from.empty() && isDir(t) && g.patchOk(t)) from = t;
                    if (from.empty())
                        tell(g, phone() ? trf("No fan translation in {0} - copy its rePatch folder (or the {1} in it).", {chosen, g.vitaId})
                                        : trf("No fan translation in {0} - choose its rePatch folder (or the {1} in it).", {chosen, g.vitaId}));
                }
                if (!from.empty()) { // (its <id>/ alone, where that is the translation)
                    if (const std::string own = patchFolder(from, g.vitaId); own != from && g.patchOk(own)) from = own;
                }
                const std::string named = from.empty() ? std::string() : patchDir(g, from);
                if (!from.empty() && withSlash(from) == t0 + named + "/") out.patch = withSlash(from); // (copied in where it belongs)
                else if (!from.empty() && !staged(from) && from.compare(0, t0.size(), t0) == 0) { // (copied in elsewhere in translation/: moved to translation/<id>/)
                    const std::string done = t0 + named + "/";
                    if (publish(from, done)) out.patch = done;
                    else tell(g, trf("The fan translation can't be moved to {0}", {done}));
                } else if (!from.empty()) {
                    Progress pbar(g.title, tr("Copying the fan translation ..."));
                    Copier pc{[&](double v) { pbar.show(v); }, treeBytes(from)};
                    std::string to;
                    inGameFolder(roots, [&](const std::string& r) {
                        const std::string t = r + "translation/", done = t + named + "/", part = partOf(done);
                        if (!isDir(t) && !SDL_CreateDirectory(t.c_str())) return 0;
                        if (isDir(part)) removeTree(part);
                        pc.done = 0;
                        if (!pc.tree(from, part) || !publish(part, done)) return removeTree(part), 0;
                        to = done;
                        return 1;
                    });
                    if (to.empty()) tell(g, trf("The fan translation can't be copied into {0}", {roots[0] + "translation/"}));
                    out.patch = to;
                }
            }
            if (!unpacked.empty()) removeTree(unpacked);
        }
        if (g.oneRelease && (!out.ios.empty() || !out.android.empty() || !out.vita.empty())) return true;
    }
}

namespace {
// A file copied in by hand installed at a start (installDropped*): under the setup's lock in its game folder, as
// runSetup's and runPrepare's - a launcher's --prepare, or another window's setup, may be writing the same folder.
// True: go on - taken, held by this process already, or it can't be taken at all (as runSetup: on without it). False:
// another process holds it - this start leaves the file (`what`) alone, tried again at the next; the player not held up
bool dropLock(StepLock& lock, const std::string& folder, const char* what) {
    if (StepLock::here()) return true;
    const std::string at = withSlash(folder) + "cr2-prepare.lock";
    if (lock.take(at)) return true;
    if (lock.held) return SDL_Log("setup: another setup holds %s - %s left for the next start", at.c_str(), what), false;
    SDL_Log("setup: no lock can be taken in %s - going on without it (the folder can't be written, or takes no lock)", folder.c_str());
    return true;
}
// <dir>.cr2.unpacked: the files dropped in there that were dealt with ("name size" lines) - said once,
// not at every start; the same file put in again (another size) taken anew
std::string doneRecord(const std::string& dir) { return dir + ownName("unpacked"); }
std::string readDoneList(const std::string& path) {
    std::string list;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        char buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) list.append(buf, n);
        std::fclose(f);
    }
    return list;
}
// what to take as dealt with in `dir`: its record, and the untagged <dir>.unpacked earlier builds wrote only where this
// game's copy of that kind is in place (`inPlace`: what is dropped there isn't needed then) - any port's, that one: a
// file another port listed (not its game, or its own unpacked) may be this game's, looked at once more here. Read
// alone, never written nor removed: the other ports read it
std::string doneSoFar(const std::string& dir, bool inPlace) {
    return readDoneList(doneRecord(dir)) + (inPlace ? "\n" + readDoneList(dir + ".unpacked") : std::string());
}
// `line` ("name size\n") one of the done list's records whole - not the end of another's ("a.zip" in "ba.zip")
bool listed(const std::string& list, const std::string& line) { return ("\n" + list).find("\n" + line) != std::string::npos; }
void addDone(const std::string& dir, const std::string& lines) { // (this port's record alone, the lines added to it)
    if (lines.empty()) return;
    std::string why;
    if (!crstorage::replaceFile(doneRecord(dir), readDoneList(doneRecord(dir)) + lines, &why))
        SDL_Log("setup: %s not written: %s", doneRecord(dir).c_str(), why.c_str());
}

// A dump's archive copied into vita/ (.zip, .rar, .7z, .vpk - an iPhone has no setup to pick one, a phone's
// copied over USB): the first not yet unpacked - vita/.cr2.unpacked lists those done (name and size) - unpacked
// into vita/.cr2.unpack/, this game's parts alone; that folder ("" none). `archive` its name
std::string unpackDroppedVitaArchive(const SetupGame& g, const std::string& v, std::string& archive, std::string& line, bool quiet) {
    if (!kArchives) return {};
    // (looked for alone where no copy of this game is in vita/ - installDroppedVita's findVitaInstall: the untagged
    // record not read)
    const std::string list = doneSoFar(v, false);
    int count = 0;
    std::string pick;
    char** names = SDL_GlobDirectory(v.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count && pick.empty(); ++k) {
        const std::string n = names[k], p = v + n;
        std::string lower = n;
        for (char& c : lower) c = char(std::tolower((unsigned char)c));
        if (n.empty() || n[0] == '.' || isDir(p)) continue;
        if (!(endsWith(lower, ".zip") || endsWith(lower, ".rar") || endsWith(lower, ".7z") || endsWith(lower, ".vpk"))) continue;
        SDL_PathInfo info;
        line = n + " " + std::to_string(SDL_GetPathInfo(p.c_str(), &info) ? info.size : 0) + "\n";
        if (!listed(list, line)) pick = p;
    }
    SDL_free(names);
    if (pick.empty()) return {};
    const std::string id = g.vitaId, addon = g.trilogyAddon, u = v + ownName("unpack") + "/";
    auto want = [&](const std::string& n) { // (this game's parts alone: as the setup's pick takes them)
        const std::string s = "/" + n + "/";
        if (s.find("/" + id + "/") != std::string::npos) return true;
        if (!*g.trilogyDir || s.find("/PCSG00457/") == std::string::npos) return false;
        return s.find("/addcont/") == std::string::npos || (!addon.empty() && s.find("/" + addon + "/") != std::string::npos);
    };
    if (isDir(u)) removeTree(u);
    if (!SDL_CreateDirectory(u.c_str())) return {};
    archive = baseName(pick);
    SDL_Log("setup: a Vita dump's archive %s in %s, unpacking it", archive.c_str(), v.c_str());
    std::string why;
    bool ok;
    {
        Progress bar(g.title, trf("Unpacking {0} ...", {archive}));
        ok = unpackArchive(pick, u, want, &why, [&](double x) { bar.show(x); });
    }
    if (!ok) { // (not listed: tried again next start - by a build that reads it, or after it's replaced)
        SDL_Log("setup: %s can't be unpacked: %s", archive.c_str(), why.c_str());
        note(g, trf("{0} can't be unpacked: {1}", {archive, why}), quiet);
        removeTree(u);
        return {};
    }
    return u; // (`line` listed in .cr2.unpacked by the caller once it's installed, or isn't the game: not when it couldn't be written)
}
} // namespace

bool installDroppedVita(const SetupGame& g, const std::string& folder, SetupResult& out, bool quiet) {
    const std::string v = withSlash(folder) + "vita/";
    if (!isDir(v)) return false;
    StepLock lock; // (before an archive is unpacked into vita/.cr2.unpack/)
    if (!dropLock(lock, folder, "a Vita dump in vita/")) return false;
    // (a trilogy carry cut short - the other ports' games moved into PCSG00457.part/, the copy there not yet replaced:
    // CR2's old copy still read, so no setup runs to recover it. Its list's entries put back here, on any start, as
    // removeLeftovers would - that alone, under the lock: the .part's own staged copy is left for the next setup's sweep)
    if (*g.trilogyDir && realDir(v + "PCSG00457.part/") && present(carriedList(v + "PCSG00457/"))) {
        StepLock shared(StepLock::trilogyHere()); // (let go of before the install below, which takes it again)
        if (takeTrilogy(shared, v) && !putCarriedBack(v + "PCSG00457.part/", v + "PCSG00457/", "", true))
            SDL_Log("setup: the other games' parts carried into %sPCSG00457.part/ can't all be put back - kept there", v.c_str());
    }
    VitaInstall in;
    std::string unpacked, archive, line; // (a dump's archive copied in: unpacked first, gone after; `line` its .cr2.unpacked entry)
    auto listed = [&] { addDone(v, line); }; // (once)
    if (!findVitaInstall(v, g, in)) { // (none; the trilogy without this game's add-on: the message where no copy is found)
        const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO); // (the progress window)
        unpacked = unpackDroppedVitaArchive(g, v, archive, line, quiet);
        if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
        if (unpacked.empty()) return false;
        if (!findVitaInstall(unpacked, g, in)) {
            listed();
            note(g, trf("{0} holds no {1} ({2}) as the port reads it.", {archive, g.title, g.vitaId}), quiet);
            removeTree(unpacked);
            return false;
        }
    }
    struct Gone { // (the unpacked archive's folder: removed however this ends)
        std::string dir;
        ~Gone() { if (!dir.empty() && isDir(dir)) removeTree(dir); }
    } gone{unpacked};
    if (!encryptedVita(in.root) && (in.addon.empty() || !encryptedVita(in.addon))) { // (installed, or put there decrypted: read as it is)
        if (unpacked.empty()) return false;
        // (an archive of the game decrypted already - Vita3K's ux0/app/<id>: copied in as the setup's pick is)
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO); // (the progress window, the messages)
    SDL_Log("setup: a Vita dump in %s, decrypting it into %s", in.root.c_str(), v.c_str());
    std::string dest, why;
    bool notGame = false;
    lastFailed() = Failed::Other;
    const int got = installVita(g, in, withSlash(folder), dest, why, notGame);
    if (got != 0 && lastFailed() != Failed::CantBeWritten) listed(); // (out of room, or not written: tried again at the next start)
    auto say = [&](const std::string& text) { note(g, text, quiet); };
    if (got > 0) {
        out.vita = dest;
        if (!archive.empty())
            say(trf("The Vita release is unpacked and decrypted into {0}.", {v + (in.trilogy ? "PCSG00457" : g.vitaId) + "/"}) + "\n\n" +
                trf("{0} isn't needed any more - delete it to get the space back.", {archive}));
        else if (withSlash(in.root) != withSlash(v + (in.trilogy ? "PCSG00457" : g.vitaId)))
            say(trf("The Vita release is decrypted into {0}.", {v + (in.trilogy ? "PCSG00457" : g.vitaId) + "/"}) + "\n\n" +
                (in.addon.empty() ? trf("The dump you copied in ({0}) isn't needed any more - delete it to get the space back.", {in.root})
                                  : trf("The dump you copied in ({0} and {1}) isn't needed any more - delete it to get the space back.", {in.root, in.addon})));
    } else if (notGame && !why.empty()) {
        say(trf("The Vita dump in {0} can't be decrypted: {1}", {in.root, why}));
    } else if (notGame && in.trilogy && in.addon.empty()) {
        say(trf("The Prequel Trilogy keeps {0}'s data in its add-on (addcont/PCSG00457/{1}), and it isn't beside {2} - copy the dump's addcont folder in "
                "too, beside its app folder.",
                {g.title, g.trilogyAddon, in.root}));
    } else if (notGame) {
        say(trf("{0} isn't {1}'s Vita release as the port reads it.", {in.root, g.title}));
    } else if (got < 0) { // (another setup in the trilogy's folder now: not listed - tried again at the next start)
        SDL_Log("setup: the Vita dump in %s left for the next start - another setup is in %sPCSG00457/", in.root.c_str(), v.c_str());
    } else {
        say(trf("The Vita dump can't be decrypted into {0} - it can't be written there.", {v}));
    }
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return got > 0;
}

bool installDroppedIpa(const SetupGame& g, const std::string& folder, bool quiet) {
    const std::string t = withSlash(folder) + "ios/";
    if (!isDir(t)) return false;
    StepLock lock; // (before its list is read: written back whole)
    if (!dropLock(lock, folder, "an .ipa in ios/")) return false;
    // each .ipa there unpacked once - ios/.cr2.unpacked lists those done (name and size) -, not where an
    // unpacked .app the game reads is there already (put in by hand, or the setup's)
    std::vector<std::string> ipas;
    bool haveApp = false;
    int count = 0;
    char** names = SDL_GlobDirectory(t.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count; ++k) {
        const std::string n = names[k], p = t + n;
        if (n.empty() || n[0] == '.') continue;
        if (isDir(p)) {
            if (endsWith(n, ".app") && (!g.iosOk || g.iosOk(p))) haveApp = true;
            continue;
        }
        if (endsWith(n, ".ipa")) ipas.push_back(p);
    }
    SDL_free(names);
    const std::string list = doneSoFar(t, haveApp);
    ipas.erase(std::remove_if(ipas.begin(), ipas.end(),
                              [&](const std::string& p) {
                                  SDL_PathInfo info;
                                  return listed(list, baseName(p) + " " + std::to_string(SDL_GetPathInfo(p.c_str(), &info) ? info.size : 0) + "\n");
                              }),
               ipas.end());
    std::string added;
    if (ipas.empty() || haveApp) {
        if (!ipas.empty()) SDL_Log("setup: %s in %s left - an unpacked .app is there already", baseName(ipas.front()).c_str(), t.c_str());
        return false;
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO);
    bool any = false;
    for (const std::string& ipa : ipas) {
        SDL_Log("setup: %s in %s, unpacking it", baseName(ipa).c_str(), t.c_str());
        std::string app, why;
        bool ok;
        lastFailed() = Failed::Other;
        {
            Progress bar(g.title, trf("Unpacking {0} ...", {baseName(ipa)}));
            ok = unpackIpa(ipa, t, app, &why, [&](double v) { bar.show(v); }, g.iosOk); // (another game's: not unpacked over, nor said to delete)
        }
        if (!ok && lastFailed() == Failed::NotInIt) note(g, trf("{0} isn't {1}'s iOS release.", {baseName(ipa), g.title}), quiet);
        else if (!ok) note(g, trf("{0} can't be unpacked: {1}", {baseName(ipa), why}), quiet);
        else note(g, trf("{0} is unpacked into {1} - the .ipa isn't needed any more: delete it to get the space back.", {baseName(ipa), app}), quiet);
        any = any || ok;
        SDL_PathInfo info; // (listed either way - said once, not at every start -, but for a folder that couldn't take it: full? tried again)
        if (ok || lastFailed() != Failed::CantBeWritten) added += baseName(ipa) + " " + std::to_string(SDL_GetPathInfo(ipa.c_str(), &info) ? info.size : 0) + "\n";
        if (ok) break; // (one release is the game)
    }
    addDone(t, added);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return any;
}

bool installDroppedPatch(const SetupGame& g, const std::string& folder, bool quiet) {
    if (!g.patchOk) return false;
    const std::string t = withSlash(folder) + "translation/";
    if (!isDir(t)) return false;
    StepLock lock; // (before its list is read: written back whole)
    if (!dropLock(lock, folder, "a fan translation's archive in translation/")) return false;
    // each .rar / .zip / .7z there unpacked once - translation/.cr2.unpacked lists those done (name and
    // size): the English one's and the Spanish one's both, one dropped in after the other too. The untagged record
    // too where a translation this game reads is in place (a folder of it there, not a staged or set-aside one)
    bool inPlace = false;
    int count = 0;
    char** names = SDL_GlobDirectory(t.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count && !inPlace; ++k) {
        const std::string n = names[k];
        inPlace = !n.empty() && n[0] != '.' && !endsWith(n, ".part") && !endsWith(n, ".old") && isDir(t + n) && g.patchOk(t + n + "/");
    }
    SDL_free(names);
    const std::string list = doneSoFar(t, inPlace);
    std::string added;
    std::vector<std::string> archives;
    names = SDL_GlobDirectory(t.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count; ++k) {
        const std::string n = names[k], p = t + n;
        if (n.empty() || n[0] == '.' || isDir(p)) continue;
        if (!(endsWith(n, ".rar") || endsWith(n, ".zip") || endsWith(n, ".7z"))) continue;
        SDL_PathInfo info;
        const std::string line = n + " " + std::to_string(SDL_GetPathInfo(p.c_str(), &info) ? info.size : 0) + "\n";
        if (!listed(list, line)) archives.push_back(p);
    }
    SDL_free(names);
    if (archives.empty()) return false;
    if (!kArchives) {
        note(g, trf("{0} can't be opened by this build - unpack it into {1} first.", {baseName(archives.front()), t}), quiet);
        return false;
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO);
    bool any = false;
    for (const std::string& archive : archives) {
        SDL_Log("setup: the fan translation's %s in %s, unpacking it", baseName(archive).c_str(), t.c_str());
        std::string why, got;
        lastFailed() = Failed::Other;
        {
            Progress bar(g.title, tr("Unpacking the fan translation ..."));
            got = unpackPatch(g, archive, t, &why, [&](double v) { bar.show(v); });
        }
        if (got.empty()) note(g, trf("{0} can't be unpacked: {1}", {baseName(archive), why}), quiet);
        else note(g, trf("The fan translation is unpacked into {0} - {1} isn't needed any more: delete it to get the space back.", {got, baseName(archive)}), quiet);
        any = any || !got.empty();
        SDL_PathInfo info; // (listed either way - said once, not at every start -, but for a folder that couldn't take it: full? tried again)
        if (!got.empty() || lastFailed() != Failed::CantBeWritten)
            added += baseName(archive) + " " + std::to_string(SDL_GetPathInfo(archive.c_str(), &info) ? info.size : 0) + "\n";
    }
    addDone(t, added);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return any;
}

#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
namespace {
// the files of an Android release in a folder (the OBB, the APKs, an .xapk or .apks)
std::string androidIn(const std::string& dir) {
    std::string files;
    int count = 0;
    char** names = SDL_GlobDirectory(dir.c_str(), "*", SDL_GLOB_CASEINSENSITIVE, &count);
    for (int k = 0; names && k < count; ++k) {
        std::string low = names[k];
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (endsWith(low, ".obb") || endsWith(low, ".apk") || endsWith(low, ".apks") || endsWith(low, ".xapk"))
            files += (files.empty() ? "" : "|") + withSlash(dir) + names[k];
    }
    SDL_free(names);
    return files;
}
// the .app in a folder: itself, or one in it or in its Payload/ ("" none)
std::string appIn(const std::string& dir) {
    const std::string d = withSlash(dir);
    if (endsWith(d.substr(0, d.size() - 1), ".app")) return d;
    for (const std::string& in : {d, d + "Payload/"}) {
        int count = 0;
        char** names = SDL_GlobDirectory(in.c_str(), "*.app", SDL_GLOB_CASEINSENSITIVE, &count);
        const std::string app = names && count > 0 ? in + names[0] + "/" : std::string();
        SDL_free(names);
        if (!app.empty() && isDir(app)) return app;
    }
    return {};
}
// a file in a folder, for the iOS button's pick ("a file in its unpacked .app")
std::string fileIn(const std::string& dir) {
    int count = 0;
    char** names = SDL_GlobDirectory(dir.c_str(), "*", 0, &count);
    std::string file;
    for (int k = 0; names && k < count && file.empty(); ++k)
        if (!isDir(dir + names[k])) file = dir + names[k];
    SDL_free(names);
    return file;
}
} // namespace

int runPrepare(const SetupGame& g, const std::string& copy, const std::string& folder, const std::string& fallback,
               const std::function<bool(const std::string& root)>& haveCopy) {
    std::string root = withSlash(folder);
    SDL_CreateDirectory(root.c_str());
    StepLock lock;
    bool locked = lock.take(root + "cr2-prepare.lock");
    if (!locked && !lock.held && !fallback.empty() && withSlash(fallback) != root) { // (a game folder that can't be written - a system install's: the profile folder, as runSetup's fallback)
        root = withSlash(fallback);
        SDL_CreateDirectory(root.c_str());
        locked = lock.take(root + "cr2-prepare.lock");
    }
    const std::string done = root + "cr2-setup.done";
    if (!locked) {
        std::printf("Another setup of %s is running in %s, or the folder can't be written. Wait for it to end, then set up again.\n", g.title, root.c_str());
        return 1;
    }
    if (!removeLeftovers(g, root)) return 1; // (the lock was free: no step runs - a cancelled one's half-made copy goes; a copy it can't put back stops it, kept)
    // cancelled (Ctrl+C, a launcher's stop): exit code 3 - the half-made copy goes at the next start, the lock with the process
    std::signal(SIGINT, [](int) { std::_Exit(3); });
    std::signal(SIGTERM, [](int) { std::_Exit(3); });
    if (exists(done) && haveCopy(root)) return std::printf("progress 1 Already set up\n"), 0;
    SDL_RemovePath(done.c_str()); // (written again once the copy is in place)
    auto finished = [&] {
        std::FILE* f = std::fopen(done.c_str(), "wb"); // (not written: "Already set up" would never be said - the setup failed)
        const bool wrote = f && std::fputs((copy + "\n").c_str(), f) >= 0;
        if (!(f && std::fclose(f) == 0 && wrote)) {
            SDL_RemovePath(done.c_str());
            std::printf("%s can't be written.\n", done.c_str());
            return 1;
        }
        std::printf("progress 1 Ready to play\n");
        return 0;
    };
    if (copy.empty()) {
        if (haveCopy(root)) return finished(); // (put in its folder by hand)
        std::printf("No copy of %s was given: choose your iPad .ipa, your Android APK and OBB (or .xapk), or your Vita game.\n", g.title);
        return 2; // (bad arguments)
    }
    // the copy told apart by what it is, then the setup's own button for it, answered: 1 iOS, 2 Android, 3 Vita
    // (on a PC with archives: 1 a folder, 2 an archive) - and the path
    std::vector<std::string> answers;
    std::string low = copy;
    for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    std::string at = copy;
    if (!isDir(at) && !exists(at)) return std::printf("wrong-input game %s can't be found.\n", copy.c_str()), 2; // (bad arguments)
    if (!isDir(at)) {
        if (endsWith(low, ".ipa")) answers = {"1", copy};
        else if (endsWith(low, ".apk") || endsWith(low, ".obb") || endsWith(low, ".apks") || endsWith(low, ".xapk")) answers = {"2", copy};
        else if (endsWith(low, ".zip") && kindName(g, copy, 0) == std::string(*g.package ? g.package : "game") + ".apks") answers = {"2", copy};
        else if (endsWith(low, ".zip") && endsWith(kindName(g, copy, 0), ".ipa")) answers = {"1", copy};
        else if (endsWith(low, ".zip") || endsWith(low, ".rar") || endsWith(low, ".7z") || endsWith(low, ".vpk")) {
            if (!kArchives) return std::printf("wrong-input game This build can't unpack %s: unpack it, then choose its folder.\n", baseName(copy).c_str()), 1;
            answers = {"3", "2", copy};
        } else at = parentOf(copy); // (a file in the game's folder: that folder)
    }
    if (answers.empty()) {
        const std::string dir = withSlash(at);
        if (const std::string app = appIn(dir); !app.empty() && !fileIn(app).empty()) answers = {"1", fileIn(app)};
        else if (const std::string files = androidIn(dir); !files.empty()) answers = {"2", files};
        else if (kArchives) answers = {"3", "1", dir};
        else answers = {"3", dir};
    }
    Script& s = script();
    s.on = s.prepare = true;
    s.left = answers;
    std::printf("progress 0 Setting up %s from %s\n", g.title, baseName(copy).c_str());
    std::fflush(stdout);
    SetupResult out;
    if (runSetup(g, root, fallback, out)) { // (the copy taken as the game: one the port can't then read is the setup's failure - an unpacking that failed)
        if (haveCopy(root)) return finished();
        std::printf("%s was set up, but it can't be read where it was put (see the lines above).\n", baseName(copy).c_str());
        return 1;
    }
    std::string why = s.told.empty() ? "That isn't " + std::string(g.title) + "'s iPad, Android or Vita release." : s.told;
    for (char& c : why)
        if (c == '\n' || c == '\r') c = ' ';
    if (lastFailed() == Failed::CantBeWritten) return std::printf("%s\n", why.c_str()), 1; // (the folder's, not the copy's: setup failed)
    std::printf("wrong-input game %s\n", why.c_str());
    return 2; // (a pick that isn't a copy: bad arguments, as the other ports')
}
#endif

} // namespace cr2
