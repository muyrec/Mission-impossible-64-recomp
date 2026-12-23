// Cheat table and engine for Mission: Impossible (USA, NMIE).
// Addresses checked against this ROM's code and in a running game (Dec 2026):
//  - health: byte 0x800862B2 = current, 0x800862B1 = max (255/230/205 by difficulty)
//  - 0x800862B5: the game's own "refill health when hit" flag
//  - ammo: weapon slots of 16 bytes from 0x800A8E98, count at +0xF (HUD confirmed)
//  - 0x800892A1: character scale (1 = big head, 7 = kid), 0x80089350: timer HUD
#include <array>
#include <atomic>
#include "mi64_cheats.h"
#include "ultramodern/ultramodern.hpp"
#include "goemon_config.h"

extern "C" uint8_t* recomp_cheat_rdram = nullptr;

namespace {
    using mi64::cheats::Write;
    using mi64::cheats::Cheat;

    constexpr Write infinite_health[] = { {0x800862B2, 0x62B1, 0} };   // current = max
    constexpr Write invincibility[]   = { {0x800862B4, 0x0101, 2} };
    constexpr Write infinite_ammo[]   = {
        {0x800A8EA7, 0x63, 1}, {0x800A8EB7, 0x63, 1}, {0x800A8EC7, 0x63, 1},
        {0x800A8ED7, 0x63, 1}, {0x800A8EE7, 0x63, 1}, {0x800A8EF7, 0x63, 1},
    };
    constexpr Write turbo_mode[]      = { {0x800899C8, 0x01, 1} };
    constexpr Write show_timer[]      = { {0x80089350, 0x01, 1} };
    constexpr Write big_head[]        = { {0x800892A1, 0x01, 1} };
    constexpr Write kid_mode[]        = { {0x800892A1, 0x07, 1} };

    template <size_t N> constexpr size_t len(const Write (&)[N]) { return N; }

    const Cheat table[] = {
        { "infinite_health", "Infinite Health", "Health stays at the maximum for your difficulty.", infinite_health, len(infinite_health) },
        { "invincibility",   "Invincibility",   "Ethan can't be hurt.", invincibility, len(invincibility) },
        { "infinite_ammo",   "Infinite Ammo",   "Keeps every weapon slot at 99 rounds.", infinite_ammo, len(infinite_ammo) },
        { "turbo_mode",      "Turbo Mode",      "Ethan moves faster.", turbo_mode, len(turbo_mode) },
        { "show_timer",      "Show Timer",      "Shows the level timer.", show_timer, len(show_timer) },
        { "big_head",        "Big Head Mode",   "Big heads for everyone.", big_head, len(big_head) },
        { "kid_mode",        "Kid Mode",        "Everyone is kid-sized. Overrides Big Head Mode.", kid_mode, len(kid_mode) },
    };
    constexpr size_t table_size = sizeof(table) / sizeof(table[0]);

    inline void write8(uint8_t* rdram, uint32_t addr, uint8_t v) {
        rdram[((addr & 0x1FFFFFFF)) ^ 3] = v;
    }
    inline void write16(uint8_t* rdram, uint32_t addr, uint16_t v) {
        *reinterpret_cast<uint16_t*>(rdram + (((addr & 0x1FFFFFFF)) ^ 2)) = v;
    }
}

size_t mi64::cheats::count() { return table_size; }
const Cheat& mi64::cheats::get(size_t i) { return table[i]; }
bool mi64::cheats::is_enabled(size_t i) { return i < table_size && goemon64::get_cheat_mode(i) == goemon64::CheatMode::On; }
void mi64::cheats::set_enabled(size_t i, bool e) { if (i < table_size) goemon64::set_cheat_mode(i, e ? goemon64::CheatMode::On : goemon64::CheatMode::Off); }

void mi64::cheats::apply_frame() {
    uint8_t* rdram = recomp_cheat_rdram;
    if (rdram == nullptr || !ultramodern::is_game_started()) {
        return;
    }
    for (size_t i = 0; i < table_size; i++) {
        if (!is_enabled(i)) continue;
        for (size_t w = 0; w < table[i].num_writes; w++) {
            const Write& wr = table[i].writes[w];
            if (wr.width == 0) write8(rdram, wr.address, rdram[((0x80080000u | wr.value) & 0x1FFFFFFF) ^ 3]);
            else if (wr.width == 2) write16(rdram, wr.address, wr.value);
            else write8(rdram, wr.address, static_cast<uint8_t>(wr.value));
        }
    }
}
