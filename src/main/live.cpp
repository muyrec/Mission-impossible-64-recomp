// MI64 Recomp - turns the game's code into native code on the device, from the player's own ROM,
// when the game starts. Copyright (C) 2026 Muyrec. GPL-3.0-or-later.
//
// The app ships with no game code. funcmap.inc only says where each function sits in the ROM
// (address and size); here those functions are read from the ROM and recompiled with N64Recomp's
// live recompiler (the same recompiler that produces C at build time, but emitting machine code
// directly). The hooks below are the same ones mi64.us.toml inserts into the C version.
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "librecomp/sections.h"
#include "recompiler/context.h"
#include "recompiler/live_recompiler.h"
#include "ovl_patches.hpp"
#include "mi64_live.hpp"

namespace {
struct FuncDef { const char* name; uint32_t vram; uint32_t size; };
#include "funcmap.inc"
}

// Functions the runtime provides in place of the game's own (libultra). The game code calls these directly.
#define MI64_NATIVE_FUNCS(X) \
    X(__osDisableInt) X(__osRestoreInt) X(__osSetFpcCsr) X(__osSpSetPc) X(__osTimerInterrupt) \
    X(__osViSwapContext) X(osAiGetLength) X(osAiSetFrequency) X(osAiSetNextBuffer) X(osCartRomInit) \
    X(osContGetReadData) X(osContInit) X(osContSetCh) X(osContStartReadData) X(osCreateMesgQueue) \
    X(osCreatePiManager) X(osCreateThread) X(osCreateViManager) X(osDestroyThread) X(osDpSetNextBuffer) \
    X(osEPiRawStartDma) X(osEepromLongRead) X(osEepromLongWrite) X(osEepromProbe) X(osEepromRead) \
    X(osEepromWrite) X(osGetCount) X(osGetThreadPri) X(osGetTime) X(osInitialize) X(osInvalDCache) \
    X(osInvalICache) X(osJamMesg) X(osMotorInit) X(osMotorStart) X(osMotorStop) X(osPfsInitPak) \
    X(osPiStartDma) X(osRecvMesg) X(osSendMesg) X(osSetEventMesg) X(osSetIntMask) X(osSetThreadPri) \
    X(osSetTimer) X(osSpTaskLoad) X(osSpTaskStartGo) X(osSpTaskYield) X(osSpTaskYielded) X(osStartThread) \
    X(osViBlack) X(osViGetCurrentFramebuffer) X(osViGetNextFramebuffer) X(osViSetEvent) X(osViSetMode) \
    X(osViSetSpecialFeatures) X(osViSwapBuffer) X(osVirtualToPhysical) X(osWritebackDCacheAll) \
    X(osWritebackDCache)

extern "C" {
#define DECL(n) void n##_recomp(uint8_t* rdram, recomp_context* ctx);
MI64_NATIVE_FUNCS(DECL)
#undef DECL
recomp_func_t* get_function(int32_t vram);
void cop0_status_write(recomp_context* ctx, gpr value);
gpr cop0_status_read(recomp_context* ctx);
void switch_error(const char* func, uint32_t vram, uint32_t jtbl);
void do_break(uint32_t vram);
void pause_self(uint8_t* rdram);
void yield_self_1ms(uint8_t* rdram);
void mi64_file_load_begin(uint8_t* rdram, recomp_context* ctx);
void mi64_file_load_end(uint8_t* rdram, recomp_context* ctx);
}

static const std::unordered_map<std::string, recomp_func_t*> native_funcs{
#define ENTRY(n) { #n "_recomp", n##_recomp },
    MI64_NATIVE_FUNCS(ENTRY)
#undef ENTRY
};

// ---- Hooks (same as [[patches.hook]] in mi64.us.toml) ----
enum class HookKind {
    Yield,              // let other game threads run (busy-wait loops)
    YieldIfGfxFlag,     // func_8006C058: yield while the current graphics buffer's sync flag is set
    YieldIfAnyGfxFlag,  // func_8006C2F0: yield while either graphics buffer flag is set
    FileLoadBegin,      // func_80068CF0 entry: level editor edits
    FileLoadEnd,        // func_80068CF0 end
    ViewConeRecompute,  // func_80012D2C entry: rebuild the view cone every frame (the window shape can change)
    ViewConeWiden,      // func_80012D2C: widen the view cone to the picture actually shown
};
struct HookDef { const char* func; uint32_t before_vram; HookKind kind; };
static const HookDef hooks[] = {
    { "func_8006C31C", 0x8006C324, HookKind::Yield },
    { "func_8006C058", 0x8006C058, HookKind::YieldIfGfxFlag },
    { "func_8006C2F0", 0x8006C2F0, HookKind::YieldIfAnyGfxFlag },
    { "func_8000D4B4", 0x8000D4DC, HookKind::Yield },
    { "func_8000D50C", 0x8000D534, HookKind::Yield },
    { "func_8000D5B0", 0x8000D5FC, HookKind::Yield },
    { "func_8000D5B0", 0x8000D660, HookKind::Yield },
    { "func_8000D798", 0x8000D7DC, HookKind::Yield },
    { "func_80068CF0", 0x80068CF0, HookKind::FileLoadBegin },
    { "func_80068CF0", 0x80068E7C, HookKind::FileLoadEnd },
    { "func_80012D2C", 0x80012D2C, HookKind::ViewConeRecompute },
    { "func_80012D2C", 0x80012DD4, HookKind::ViewConeWiden },
};
extern "C" float mi64_display_widen();

static void run_hook(uint8_t* rdram, recomp_context* ctx, size_t index) {
    const gpr base = (gpr)(int32_t)0x800A0000;
    switch (hooks[index].kind) {
    case HookKind::Yield:
        yield_self_1ms(rdram);
        break;
    case HookKind::YieldIfGfxFlag:
        if (MEM_BU(0x1F39 + MEM_BU(0x1F38, base), base) != 0) yield_self_1ms(rdram);
        break;
    case HookKind::YieldIfAnyGfxFlag:
        if (MEM_BU(0x1F39, base) != 0 || MEM_BU(0x1F3A, base) != 0) yield_self_1ms(rdram);
        break;
    case HookKind::FileLoadBegin:
        mi64_file_load_begin(rdram, ctx);
        break;
    case HookKind::FileLoadEnd:
        mi64_file_load_end(rdram, ctx);
        break;
    case HookKind::ViewConeRecompute:
        // The game keeps the cone until the field of view or its 4:3/16:9 setting changes; mark the
        // setting as changed so the cone follows the window too.
        MEM_B(0x62A1, (gpr)(int32_t)0x80080000) = 0xFF;
        break;
    case HookKind::ViewConeWiden: {
        // f2 = 1 + aspect^2 for the game's own picture. Use the aspect of what is really on screen,
        // with a little margin so characters at the very edge are not dropped.
        float widen = mi64_display_widen();
        if (widen > 1.0f) {
            float aspect = std::sqrt(std::max(ctx->f2.fl - 1.0f, 0.0f)) * widen * 1.05f;
            ctx->f2.fl = 1.0f + aspect * aspect;
        }
        break;
    }
    }
}

// The section table the runtime uses to map addresses to functions. Function pointers are filled
// in once the code has been generated.
static std::vector<FuncEntry> func_entries;
static SectionTableEntry section_table[1];
static int overlay_sections_by_index[] = { -1 };
static std::unique_ptr<N64Recomp::LiveGeneratorOutput> generated;
static int32_t section_addresses_local[1];

void goemon64::register_overlays() {
    func_entries.clear();
    for (const FuncDef& f : mi64_funcs)
        func_entries.push_back(FuncEntry{ .func = nullptr, .offset = f.vram - MI64_TEXT_VRAM, .rom_size = f.size });
    section_table[0] = SectionTableEntry{ .rom_addr = MI64_TEXT_ROM, .ram_addr = MI64_TEXT_VRAM, .size = MI64_TEXT_SIZE,
        .funcs = func_entries.data(), .num_funcs = func_entries.size(), .relocs = nullptr, .num_relocs = 0, .index = 0 };
    recomp::overlays::overlay_section_table_data_t sections{ .code_sections = section_table, .num_code_sections = 1, .total_num_sections = 1 };
    recomp::overlays::overlays_by_index_t overlays{ .table = overlay_sections_by_index, .len = 1 };
    recomp::overlays::register_overlays(sections, overlays);
}

static void stub_func(uint8_t*, recomp_context*) {}

// Builds the recompiler's view of the game from the ROM, the same way N64Recomp does from mi64.us.syms.toml.
static bool build_context(std::span<const uint8_t> rom, N64Recomp::Context& ctx, std::unordered_map<size_t, recomp_func_t*>& natives,
                          std::string& error) {
    ctx.rom.assign(rom.begin(), rom.end());
    N64Recomp::Section& sec = ctx.sections.emplace_back();
    sec.rom_addr = MI64_TEXT_ROM; sec.ram_addr = MI64_TEXT_VRAM; sec.size = MI64_TEXT_SIZE;
    sec.name = ".main"; sec.executable = true; sec.relocatable = false;
    ctx.section_functions.resize(1);
    for (const FuncDef& f : mi64_funcs) {
        size_t index = ctx.functions.size();
        N64Recomp::Function fn{};
        fn.name = f.name; fn.vram = f.vram; fn.rom = f.vram - MI64_TEXT_VRAM + MI64_TEXT_ROM; fn.section_index = 0;
        if (fn.rom + f.size > rom.size()) { error = "The ROM is too small."; return false; }
        fn.words.resize(f.size / 4);
        memcpy(fn.words.data(), rom.data() + fn.rom, f.size);
        if (N64Recomp::reimplemented_funcs.contains(fn.name)) { fn.name += "_recomp"; fn.reimplemented = true; fn.ignored = true; }
        else if (N64Recomp::ignored_funcs.contains(fn.name)) { fn.name += "_recomp"; fn.ignored = true; }
        else if (N64Recomp::renamed_funcs.contains(fn.name)) { fn.name += "_recomp"; }
        if (fn.ignored) {
            auto it = native_funcs.find(fn.name);
            if (it != native_funcs.end()) natives[index] = it->second;
        }
        sec.function_addrs.push_back(fn.vram);
        ctx.functions_by_name[fn.name] = index;
        ctx.functions_by_vram[fn.vram].push_back(index);
        ctx.section_functions[0].push_back(index);
        ctx.functions.emplace_back(std::move(fn));
    }
    // libultra internals the runtime replaces ([patches] ignored in mi64.us.toml).
    for (const char* s : mi64_ignored) {
        if (!s) continue;
        auto it = ctx.functions_by_name.find(s);
        if (it == ctx.functions_by_name.end()) { error = std::string("Missing function ") + s + "."; return false; }
        ctx.functions[it->second].ignored = true;
    }
    for (const char* s : mi64_stubs) {
        if (!s) continue;
        auto it = ctx.functions_by_name.find(s);
        if (it == ctx.functions_by_name.end()) { error = std::string("Missing function ") + s + "."; return false; }
        ctx.functions[it->second].ignored = true;
        natives[it->second] = stub_func;
    }
    return true;
}

bool mi64::recompile_game(std::string& error) {
    auto t0 = std::chrono::steady_clock::now();
    N64Recomp::live_recompiler_init();
    N64Recomp::Context ctx{};
    std::unordered_map<size_t, recomp_func_t*> natives;
    if (!build_context(recomp::get_rom(), ctx, natives, error)) return false;

    std::unordered_map<uint64_t, size_t> instruction_hooks;
    for (size_t h = 0; h < std::size(hooks); h++) {
        auto it = ctx.functions_by_name.find(hooks[h].func);
        if (it == ctx.functions_by_name.end()) { error = std::string("Missing hooked function ") + hooks[h].func + "."; return false; }
        const auto& fn = ctx.functions[it->second];
        uint32_t offset = hooks[h].before_vram - fn.vram;
        if (hooks[h].before_vram < fn.vram || offset / 4 >= fn.words.size()) { error = "Bad hook address."; return false; }
        instruction_hooks[(uint64_t(it->second) << 32) | (offset / 4)] = h;
    }

    section_addresses_local[0] = (int32_t)MI64_TEXT_VRAM;
    N64Recomp::LiveGeneratorInputs inputs{
        .base_event_index = 0,
        .cop0_status_write = cop0_status_write,
        .cop0_status_read = cop0_status_read,
        .switch_error = switch_error,
        .do_break = do_break,
        .get_function = get_function,
        .syscall_handler = nullptr,
        .pause_self = pause_self,
        .trigger_event = nullptr,
        .reference_section_addresses = section_addresses_local,
        .local_section_addresses = section_addresses_local,
        .run_hook = run_hook,
        .entry_func_hooks = {},
        .return_func_hooks = {},
        .original_section_indices = {},
        .native_functions = std::move(natives),
        .instruction_hooks = std::move(instruction_hooks),
    };
    N64Recomp::LiveGenerator generator{ ctx.functions.size(), inputs };
    std::vector<std::vector<uint32_t>> statics(1);
    for (size_t i = 0; i < ctx.functions.size(); i++) {
        const auto& fn = ctx.functions[i];
        if (fn.ignored || fn.words.empty()) continue;
        std::ostringstream dummy;
        if (!N64Recomp::recompile_function_live(generator, ctx, i, dummy, statics, false)) {
            error = "Couldn't recompile " + fn.name + ".";
            return false;
        }
    }
    for (auto& s : statics) if (!s.empty()) { error = "Unexpected static function."; return false; }
    generated = std::make_unique<N64Recomp::LiveGeneratorOutput>(generator.finish());
    if (!generated->good) { error = "Code generation failed."; return false; }

    size_t count = 0;
    for (size_t i = 0; i < ctx.functions.size(); i++) {
        recomp_func_t* f = generated->functions[i];
        if (!f) { auto it = inputs.native_functions.find(i); if (it != inputs.native_functions.end()) f = it->second; }
        func_entries[i].func = f;
        if (f) { recomp::overlays::add_loaded_function((int32_t)ctx.functions[i].vram, f); count++; }
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    fprintf(stderr, "Recompiled %zu functions (%zu KB of native code) in %.0f ms\n", count, generated->code_size / 1024, ms);
    return true;
}

// The game's boot code (0x80000400): clear .bss, set the stack, jump to the game's start
// function (0x8000E090). Written out natively so the boot function needn't be special-cased.
extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx) {
    for (uint32_t a = 0x80093840; a < 0x80093840 + 0x27A00; a += 4) MEM_W(0, (gpr)(int32_t)a) = 0;
    ctx->r29 = (gpr)(int32_t)0x800A7CD0;
    get_function((int32_t)0x8000E090)(rdram, ctx);
}

gpr get_entrypoint_address() { return (gpr)(int32_t)0x80000400u; }
const char* get_rom_name() { return ".z64"; }
