// Level edits: applied to game files right after the game unpacks them.
// The edits file (made by the MI64 level viewer) is plain text:
//   MI64PATCH 1
//   file <unpacked size> <crc32 hex>     <- identifies the original file
//   set <offset hex> <bytes hex>         <- bytes to write into it
//   grow <size> <crc32 hex> <new size>   <- (version 2) like "file", for a file that changes length;
//                                           listed first so older builds, which skip it, never apply
//                                           its "set" lines to some other file
//   sound <size> <crc32 hex> <new size> <- (version 3) like "grow", for a sound bank file; its sample data
//                                           comes in "rom" lines, so it applies only when those were loaded
//                                           at startup from this same edits file
//   rom <offset hex> <bytes hex>        <- (version 3) bytes written into the ROM image once, at startup:
//                                           new sound samples past the end of the ROM, or effect script bytes
// Sound blocks come first in the file: older builds skip their header, and with no block before them
// they drop the "set" lines too.
// A file is patched only when its size and CRC32 match, so edits made for one
// level can never touch another file. A resized file gets a new buffer from the
// game's own allocator; the old contents are copied and the old buffer freed.
// Adding objects grows the level's script and placement files this way.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "recomp.h"
#include "mi64_edits.h"
#if defined(_WIN32)
#include <windows.h>
#endif

// The game's malloc(size) and free(ptr), looked up by address (the game code is built at run time).
extern "C" recomp_func_t* get_function(int32_t vram);
static void func_8006B790(uint8_t* rdram, recomp_context* ctx) { get_function((int32_t)0x8006B790)(rdram, ctx); }
static void func_8006B8F8(uint8_t* rdram, recomp_context* ctx) { get_function((int32_t)0x8006B8F8)(rdram, ctx); }

namespace recomp { void write_rom(uint32_t offset, const uint8_t* data, size_t n); }

namespace {
#if defined(_WIN32)
std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}
bool file_mtime(const std::string& p, time_t& mtime) {
    struct _stat64 st;
    if (_wstat64(widen(p).c_str(), &st) != 0) return false;
    mtime = (time_t)st.st_mtime; return true;
}
FILE* open_file(const std::string& p, const char* mode) { return _wfopen(widen(p).c_str(), widen(mode).c_str()); }
#else
bool file_mtime(const std::string& p, time_t& mtime) {
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return false;
    mtime = st.st_mtime; return true;
}
FILE* open_file(const std::string& p, const char* mode) { return fopen(p.c_str(), mode); }
#endif

struct Edit { uint32_t off; std::vector<uint8_t> bytes; };
std::mutex mtx;
std::string patch_path;
struct FilePatch { uint32_t size, crc, newsize; std::vector<Edit> edits; };
time_t rom_edits_mtime = -2;   // mtime of the edits file whose "rom" lines went into this run's ROM image
bool parse_hex(const char* hex, std::vector<uint8_t>& out) {
    for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
        char t[3] = {hex[i], hex[i + 1], 0};
        out.push_back((uint8_t)strtoul(t, nullptr, 16));
    }
    return true;
}
std::string current_path() {
    if (!patch_path.empty()) return patch_path;
    if (const char* e = getenv("MI64_LEVEL_PATCH")) return e;
    return {};
}

std::vector<FilePatch> patches;
time_t loaded_mtime = -1;
int64_t cur_handle = 0;
uint32_t cur_index = 0;

uint32_t crc_table[256];
void init_crc() {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}

void reload_if_changed() {
    if (patch_path.empty()) {
        if (const char* e = getenv("MI64_LEVEL_PATCH")) patch_path = e;
        else return;
    }
    time_t mtime;
    if (!file_mtime(patch_path, mtime)) { patches.clear(); loaded_mtime = -1; return; }
    if (mtime == loaded_mtime) return;
    loaded_mtime = mtime;
    patches.clear();
    FILE* f = open_file(patch_path, "r");
    if (!f) return;
    char line[4096];
    bool sound_skipped = false;
    bool ok = fgets(line, sizeof line, f) && strncmp(line, "MI64PATCH", 9) == 0;
    while (ok && fgets(line, sizeof line, f)) {
        unsigned a, b; char hex[4000];
        unsigned c;
        if (sscanf(line, "sound %u %x %u", &a, &b, &c) == 3) {
            // Needs this file's sample data in the ROM image; otherwise the block can never match.
            if (mtime == rom_edits_mtime) patches.push_back({a, b, c, {}});
            else { patches.push_back({0xFFFFFFFFu, 0, 0, {}}); sound_skipped = true; }
        }
        else if (sscanf(line, "grow %u %x %u", &a, &b, &c) == 3) patches.push_back({a, b, c, {}});
        else if (sscanf(line, "file %u %x", &a, &b) == 2) patches.push_back({a, b, 0, {}});
        else if (sscanf(line, "set %x %3999s", &a, hex) == 2 && !patches.empty()) {
            Edit e{a, {}};
            for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
                char t[3] = {hex[i], hex[i + 1], 0};
                e.bytes.push_back((uint8_t)strtoul(t, nullptr, 16));
            }
            patches.back().edits.push_back(std::move(e));
        }
    }
    fclose(f);
    size_t n = 0; for (auto& p : patches) n += p.edits.size();
    fprintf(stderr, "[level edits] loaded %zu file(s), %zu edit(s) from %s\n", patches.size(), n, patch_path.c_str());
    if (sound_skipped) fprintf(stderr, "[level edits] sound edits changed since the game started; they apply after a restart\n");
}
}

// Called once, at the first cartridge read: writes the edits file's "rom" lines into the ROM image.
extern "C" void mi64_apply_rom_edits() {
    std::lock_guard<std::mutex> l(mtx);
    std::string path = current_path();
    if (path.empty()) return;
    time_t mtime;
    if (!file_mtime(path, mtime)) return;
    FILE* f = open_file(path, "r");
    if (!f) return;
    char line[4096], hex[4000];
    size_t lines = 0, bytes = 0;
    if (fgets(line, sizeof line, f) && strncmp(line, "MI64PATCH", 9) == 0) {
        while (fgets(line, sizeof line, f)) {
            unsigned off;
            if (sscanf(line, "rom %x %3999s", &off, hex) != 2 || off < 0x1000) continue;
            std::vector<uint8_t> b;
            parse_hex(hex, b);
            recomp::write_rom(off, b.data(), b.size());
            lines++; bytes += b.size();
        }
    }
    fclose(f);
    rom_edits_mtime = mtime;
    if (lines) fprintf(stderr, "[sound edits] wrote %zu byte(s) into the ROM image from %zu line(s)\n", bytes, lines);
}

extern "C" void mi64_set_level_patch_path(const char* path) {
    std::lock_guard<std::mutex> l(mtx);
    patch_path = path ? path : "";
    loaded_mtime = -1;
}

// Hook at the start of func_80068CF0(archive, index).
extern "C" void mi64_file_load_begin(uint8_t* rdram, recomp_context* ctx) {
    cur_handle = (int32_t)ctx->r4;
    cur_index = (uint32_t)ctx->r5;
    // Debug (host only, env MI64_DEBUG_PACK=<from hex>:<to hex>): load another level pack in place of one,
    // e.g. BE1E00:82C0F0 starts Embassy Function when Lundkwist Base is chosen. Used for testing.
    static int redir = -1; static uint32_t r_from = 0, r_to = 0, r_from_end = 0; static std::vector<uint8_t> rom;
    if (redir < 0) {
        redir = 0;
        const char* e = getenv("MI64_DEBUG_PACK"); const char* rp = getenv("MI64_ROM");
        if (e && rp && sscanf(e, "%x:%x", &r_from, &r_to) == 2) {
            FILE* f = fopen(rp, "rb");
            if (f) { fseek(f, 0, SEEK_END); rom.resize(ftell(f)); fseek(f, 0, SEEK_SET); if (fread(rom.data(), 1, rom.size(), f) == rom.size()) redir = 1; fclose(f); }
            auto be = [&](uint32_t o) { return (uint32_t)rom[o] << 24 | rom[o + 1] << 16 | rom[o + 2] << 8 | rom[o + 3]; };
            if (redir) { uint32_t n = be(r_from + 4); for (uint32_t k = 0; k < n; k++) r_from_end = std::max(r_from_end, r_from + be(r_from + 8 + 20 * k + 12) + be(r_from + 8 + 20 * k + 4)); }
        }
    }
    if (redir == 1 && cur_handle) {
        auto be = [&](uint32_t o) { return (uint32_t)rom[o] << 24 | rom[o + 1] << 16 | rom[o + 2] << 8 | rom[o + 3]; };
        uint32_t cnt = MEM_W(0, cur_handle);
        int64_t ents = (int32_t)MEM_W(4, cur_handle);
        if (cur_index < cnt && cur_index < be(r_to + 4)) {
            uint32_t off = MEM_W(cur_index * 20 + 12, ents);
            if (off >= r_from && off < r_from_end) {
                uint32_t d = r_to + 8 + 20 * cur_index;
                MEM_W(cur_index * 20 + 0, ents) = be(d); MEM_W(cur_index * 20 + 4, ents) = be(d + 4);
                MEM_W(cur_index * 20 + 8, ents) = be(d + 8); MEM_W(cur_index * 20 + 12, ents) = r_to + be(d + 12);
                MEM_W(cur_index * 20 + 16, ents) = be(d + 16);
            }
        }
    }
    static int trace = -1;
    if (trace < 0) trace = getenv("MI64_TRACE_LOADS") != nullptr;
    if (trace && cur_handle) {
        uint32_t cnt = MEM_W(0, cur_handle);
        int64_t ents = (int32_t)MEM_W(4, cur_handle);
        uint32_t sz = cur_index < cnt ? MEM_W(cur_index * 20, ents) : 0;
        uint32_t off = cur_index < cnt ? MEM_W(cur_index * 20 + 12, ents) : 0;
        fprintf(stderr, "[load] handle %08x count %u index %u size %u off %08x ra %08x\n",
                (uint32_t)cur_handle, cnt, cur_index, sz, off, (uint32_t)ctx->r31);
    }
}

// Hook at its exit: $v0 = unpacked buffer, or 0.
extern "C" void mi64_file_load_end(uint8_t* rdram, recomp_context* ctx) {
    std::lock_guard<std::mutex> l(mtx);
    if (getenv("MI64_TRACE_LOADS")) fprintf(stderr, "[load] -> buffer %08x\n", (uint32_t)ctx->r2);
    static bool crc_ready = false;
    if (!crc_ready) { init_crc(); crc_ready = true; }
    reload_if_changed();
    if (patches.empty()) return;
    int64_t buf = (int32_t)ctx->r2;
    if (buf == 0 || cur_handle == 0) return;
    uint32_t count = MEM_W(0, cur_handle);
    if (cur_index >= count) return;
    int64_t entries = (int32_t)MEM_W(4, cur_handle);
    uint32_t size = MEM_W(cur_index * 20, entries);
    uint32_t crc = 0;
    bool crc_done = false;
    for (auto& p : patches) {
        if (p.size != size) continue;
        if (!crc_done) {
            uint32_t c = 0xFFFFFFFFu;
            for (uint32_t i = 0; i < size; i++) c = crc_table[(c ^ (uint8_t)MEM_BU(i, buf)) & 0xFF] ^ (c >> 8);
            crc = ~c; crc_done = true;
        }
        if (p.crc != crc) continue;
        uint32_t limit = size;
        if (p.newsize && p.newsize != size) {
            if (p.newsize > (4u << 20)) continue;
            recomp_context c = *ctx;
            c.r4 = p.newsize;
            func_8006B790(rdram, &c);
            int64_t nb = (int32_t)c.r2;
            if (nb == 0) { fprintf(stderr, "[level edits] no memory to grow a file to %u bytes; skipped\n", p.newsize); continue; }
            for (uint32_t i = 0; i < p.newsize; i++) MEM_B(i, nb) = i < size ? MEM_B(i, buf) : 0;
            c = *ctx;
            c.r4 = buf;
            func_8006B8F8(rdram, &c);
            ctx->r2 = nb;
            buf = nb;
            limit = p.newsize;
        }
        for (auto& e : p.edits)
            for (size_t i = 0; i < e.bytes.size() && e.off + i < limit; i++)
                MEM_B(e.off + i, buf) = (int8_t)e.bytes[i];
        fprintf(stderr, "[level edits] applied %zu edit(s) to file size %u crc %08x%s\n", p.edits.size(), size, crc,
                limit != size ? " (resized)" : "");
        break;
    }
}

// ---- Installing an edits file (desktop launcher and drag and drop) ----
namespace {
bool read_text(const std::filesystem::path& p, std::string& out, size_t limit) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss; ss << f.rdbuf();
    out = ss.str();
    return out.size() <= limit;
}
}

bool mi64::is_edits_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    char head[9] = {};
    return f.read(head, 9) && memcmp(head, "MI64PATCH", 9) == 0;
}

bool mi64::edits_file_present() {
    std::string path; { std::lock_guard<std::mutex> l(mtx); path = current_path(); }
    time_t m;
    return !path.empty() && file_mtime(path, m);
}

bool mi64::install_edits_file(const std::filesystem::path& src, std::string& message) {
    std::string text;
    if (!read_text(src, text, 64u << 20)) { message = "Couldn't read that file."; return false; }
    if (text.compare(0, 9, "MI64PATCH") != 0) { message = "That isn't an MI64 level edits file."; return false; }
    std::string dest; { std::lock_guard<std::mutex> l(mtx); dest = current_path(); }
    if (dest.empty()) { message = "Edits can't be installed in this build."; return false; }
    std::filesystem::path d = std::filesystem::u8path(dest), tmp = d; tmp += ".tmp";
    std::error_code ec;
    std::filesystem::create_directories(d.parent_path(), ec);
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o || !o.write(text.data(), (std::streamsize)text.size())) { message = "Couldn't save the edits in the game's folder."; return false; }
    }
    std::filesystem::remove(d, ec);
    std::filesystem::rename(tmp, d, ec);
    if (ec) { message = "Couldn't save the edits in the game's folder (" + ec.message() + ")."; return false; }
    { std::lock_guard<std::mutex> l(mtx); loaded_mtime = -1; }
    int n = 0; bool sound = false;
    std::istringstream lines(text); std::string line;
    while (std::getline(lines, line)) {
        if (line.compare(0, 4, "set ") == 0 || line.compare(0, 4, "rom ") == 0) n++;
        if (line.compare(0, 6, "sound ") == 0 || line.compare(0, 4, "rom ") == 0) sound = true;
    }
    message = n == 0 ? "Edits cleared. Levels and sounds are back to normal (sounds after the game restarts)."
        : "Edits installed (" + std::to_string(n) + " change" + (n == 1 ? "" : "s") + "). Level edits apply the next time a level loads"
          + (sound ? "; sound edits the next time the game starts." : ".");
    fprintf(stderr, "[level edits] installed edits file -> %s\n", dest.c_str());
    return true;
}

bool mi64::remove_edits_file(std::string& message) {
    std::string dest; { std::lock_guard<std::mutex> l(mtx); dest = current_path(); loaded_mtime = -1; }
    std::error_code ec;
    if (dest.empty() || !std::filesystem::remove(std::filesystem::u8path(dest), ec)) { message = "There are no edits installed."; return false; }
    message = "Edits removed. Levels are back to normal; sounds after the game restarts.";
    return true;
}
