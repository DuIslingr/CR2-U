#include "assets/mvgl.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace cr2 {

namespace {

uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

void fail(std::string* error, const std::string& what) {
    if (error) *error = what;
}

// 64-bit positions (Windows' long is 32 bits), as release.cpp's
bool seekTo(std::FILE* f, uint64_t at) {
#ifdef _WIN32
    return _fseeki64(f, int64_t(at), SEEK_SET) == 0;
#else
    return fseeko(f, off_t(at), SEEK_SET) == 0;
#endif
}
uint64_t sizeOf(std::FILE* f) {
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END) != 0) return 0;
    const int64_t n = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END) != 0) return 0;
    const int64_t n = int64_t(ftello(f));
#endif
    return n < 0 ? 0 : uint64_t(n);
}

} // namespace

bool undoboz(const uint8_t* in, size_t inSize, std::vector<uint8_t>& out) {
    if (inSize < 3) return false;
    const unsigned attr = in[0];
    const unsigned width = ((attr >> 3) & 7) + 1; // the size fields' bytes: 1, 2, 4
    if (width > 4 || inSize < 1 + 2 * width) return false;
    uint32_t size = 0, packed = 0;
    for (unsigned i = 0; i < width; ++i) size |= uint32_t(in[1 + i]) << (8 * i), packed |= uint32_t(in[1 + width + i]) << (8 * i);
    if (packed > inSize) return false;
    size_t p = 1 + 2 * width;
    out.clear();
    if (attr & 0x80) { // stored
        if (p + size > inSize) return false;
        out.assign(in + p, in + p + size);
        return true;
    }
    out.reserve(size);
    // match forms by the word's low 3 bits: mask, offset shift, length mask, length shift, bytes
    static const struct { uint32_t mask; uint8_t offShift, lenMask, lenShift, bytes; } kMatch[8] = {
        {0xff, 2, 0, 0, 1}, {0xffff, 2, 0, 0, 2}, {0xffff, 6, 15, 2, 2}, {0xffffff, 8, 31, 3, 3},
        {0xff, 2, 0, 0, 1}, {0xffff, 2, 0, 0, 2}, {0xffff, 6, 15, 2, 2}, {0xffffffff, 11, 255, 3, 4},
    };
    uint32_t control = 1;
    while (out.size() < size) {
        if (control == 1) { // 31 flags a word; the top set bit marks its end
            if (p + 4 > inSize) return false;
            control = le32(in + p);
            p += 4;
        }
        if ((control & 1) == 0) {
            if (p >= inSize) return false;
            out.push_back(in[p++]);
        } else {
            uint8_t w4[4] = {};
            std::memcpy(w4, in + p, std::min<size_t>(4, inSize - p));
            const uint32_t w = le32(w4);
            const auto& m = kMatch[w & 7];
            const size_t back = (w & m.mask) >> m.offShift; // from the output's end (no - 1)
            const size_t length = ((w >> m.lenShift) & m.lenMask) + 3;
            p += m.bytes;
            if (p > inSize || back == 0 || back > out.size()) return false; // (0: no byte to copy from)
            const size_t src = out.size() - back;
            for (size_t k = 0; k < length; ++k) out.push_back(out[src + k]); // (may overlap itself)
        }
        control >>= 1;
    }
    out.resize(size);
    return true;
}

MvglArchive::~MvglArchive() { close(); }

void MvglArchive::close() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
    entries_.clear();
    byName_.clear();
    path_.clear();
    size_ = 0;
}

std::string MvglArchive::key(const std::string& name) {
    std::string k = name;
    for (char& c : k) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return k;
}

bool MvglArchive::open(const std::string& path, std::string* error) {
    close();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return fail(error, path + ": cannot open"), false;
    uint8_t h[0x14];
    if (std::fread(h, 1, sizeof h, f) != sizeof h || std::memcmp(h, "MDB1", 4) != 0) {
        std::fclose(f);
        return fail(error, path + ": not an MDB1 archive"), false;
    }
    const uint32_t trees = le16(h + 4), names = le16(h + 6), datas = le32(h + 8), dataStart = le32(h + 12);
    // (the table checked against the file before it is allocated: the header's count can say 48 GB)
    const uint64_t size = sizeOf(f), table = uint64_t(trees) * 8 + uint64_t(names) * 64 + uint64_t(datas) * 12;
    if (size < sizeof h || table > size - sizeof h || !seekTo(f, sizeof h)) {
        std::fclose(f);
        return fail(error, path + ": truncated table"), false;
    }
    std::vector<uint8_t> t(static_cast<size_t>(table));
    if (std::fread(t.data(), 1, t.size(), f) != t.size()) {
        std::fclose(f);
        return fail(error, path + ": truncated table"), false;
    }
    const uint8_t* tree = t.data();
    const uint8_t* nameTab = tree + size_t(trees) * 8;
    const uint8_t* dataTab = nameTab + size_t(names) * 64;
    for (uint32_t i = 0; i < trees && i < names; ++i) {
        const uint16_t id = le16(tree + 8 * i + 2);
        if (id == 0xffff || id >= datas) continue; // the trie's root
        const char* ext = reinterpret_cast<const char*>(nameTab + 64 * i);
        const char* nm = ext + 4;
        std::string e(ext, strnlen(ext, 4)), n(nm, strnlen(nm, 60));
        while (!e.empty() && e.back() == ' ') e.pop_back(); // ("img ", "nut ")
        Entry en;
        en.name = e.empty() ? n : n + "." + e;
        en.offset = uint64_t(dataStart) + le32(dataTab + 12 * id);
        en.size = le32(dataTab + 12 * id + 4);
        en.stored = le32(dataTab + 12 * id + 8);
        byName_[key(en.name)] = entries_.size();
        entries_.push_back(std::move(en));
    }
    file_ = f;
    size_ = size;
    path_ = path;
    return true;
}

const MvglArchive::Entry* MvglArchive::find(const std::string& name) const {
    const auto it = byName_.find(key(name));
    return it == byName_.end() ? nullptr : &entries_[it->second];
}

bool MvglArchive::read(const Entry& e, std::vector<uint8_t>& out, std::string* error) const {
    if (!file_) return fail(error, "no archive"), false;
    if (e.offset > size_ || e.stored > size_ - e.offset) return fail(error, e.name + ": outside the archive"), false;
    std::vector<uint8_t> raw(e.stored);
    if (!seekTo(file_, e.offset) || std::fread(raw.data(), 1, raw.size(), file_) != raw.size())
        return fail(error, e.name + ": cannot read"), false;
    if (e.stored == e.size) {
        out = std::move(raw);
        return true;
    }
    if (!undoboz(raw.data(), raw.size(), out) || out.size() != e.size) return fail(error, e.name + ": bad doboz data"), false;
    return true;
}

void MvglArchive::setOverlay(const std::unordered_map<std::string, std::string>& files) {
    overlay_.clear();
    for (const auto& [name, path] : files) overlay_[key(name)] = path;
}

bool MvglArchive::read(const std::string& name, std::vector<uint8_t>& out, std::string* error) const {
    if (!overlay_.empty())
        if (const auto it = overlay_.find(key(name)); it != overlay_.end()) {
            if (std::FILE* f = std::fopen(it->second.c_str(), "rb")) {
                out.clear();
                uint8_t buf[65536];
                for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + n);
                const bool ok = !std::ferror(f);
                std::fclose(f);
                if (ok) return true;
            } // (one that can't be read: the archive's own)
        }
    const Entry* e = find(name);
    if (!e) return fail(error, name + ": not in the archive"), false;
    return read(*e, out, error);
}

} // namespace cr2
