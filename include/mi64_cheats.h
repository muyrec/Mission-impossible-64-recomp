#pragma once
// Mission: Impossible (USA) cheat engine: GameShark-style RAM writes applied once per VI.
#include <cstddef>
#include <cstdint>

namespace mi64::cheats {
    struct Write {
        uint32_t address;   // N64 virtual address (KSEG0)
        uint16_t value;
        uint8_t  width;     // 1 = byte (GameShark 80xxxxxx), 2 = halfword (81xxxxxx),
                            // 0 = copy the byte at address `value` (low 16 bits of 0x80xxxxxx) into `address`
    };

    struct Cheat {
        const char* key;        // config/UI key; the setting is "<key>_mode"
        const char* title;
        const char* description;
        const Write* writes;
        size_t num_writes;
    };

    size_t count();
    const Cheat& get(size_t index);
    bool is_enabled(size_t index);
    void set_enabled(size_t index, bool enabled);

    // Called from the VI callback; writes nothing until the game is running.
    void apply_frame();
}

// Set by librecomp once RDRAM is allocated.
extern "C" uint8_t* recomp_cheat_rdram;
