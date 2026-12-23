// See CMakeLists.txt. Usage: livetest rom.z64
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include "recomp.h"
#ifndef STATIC_FUNCS
#include "recompiler/context.h"
#include "recompiler/live_recompiler.h"
#else
#include "librecomp/sections.h"
extern "C" {
#define N(n) void n##_recomp(uint8_t*, recomp_context* ctx) { ctx->r2 = 0x1234; }
N(__osDisableInt) N(__osRestoreInt) N(__osSetFpcCsr) N(__osSpSetPc) N(__osTimerInterrupt) N(__osViSwapContext) N(osAiGetLength) N(osAiSetFrequency) N(osAiSetNextBuffer) N(osCartRomInit) N(osContGetReadData) N(osContInit) N(osContSetCh) N(osContStartReadData) N(osCreateMesgQueue) N(osCreatePiManager) N(osCreateThread) N(osCreateViManager) N(osDestroyThread) N(osDpSetNextBuffer) N(osEPiRawStartDma) N(osEepromLongRead) N(osEepromLongWrite) N(osEepromProbe) N(osEepromRead) N(osEepromWrite) N(osGetCount) N(osGetThreadPri) N(osGetTime) N(osInitialize) N(osInvalDCache) N(osInvalICache) N(osJamMesg) N(osMotorInit) N(osMotorStart) N(osMotorStop) N(osPfsInitPak) N(osPiStartDma) N(osRecvMesg) N(osSendMesg) N(osSetEventMesg) N(osSetIntMask) N(osSetThreadPri) N(osSetTimer) N(osSpTaskLoad) N(osSpTaskStartGo) N(osSpTaskYield) N(osSpTaskYielded) N(osStartThread) N(osViBlack) N(osViGetCurrentFramebuffer) N(osViGetNextFramebuffer) N(osViSetEvent) N(osViSetMode) N(osViSetSpecialFeatures) N(osViSwapBuffer) N(osVirtualToPhysical) N(osWritebackDCacheAll) N(osWritebackDCache)
recomp_func_t* get_function(int32_t) { _exit(3); }
void cop0_status_write(recomp_context* c, gpr v) { c->status_reg = v; }
gpr cop0_status_read(recomp_context* c) { return c->status_reg; }
void switch_error(const char*, uint32_t, uint32_t) { _exit(4); }
void do_break(uint32_t) { _exit(5); }
void pause_self(uint8_t*) { _exit(6); }
void yield_self_1ms(uint8_t*) {}
void mi64_file_load_begin(uint8_t*, recomp_context*) {}
void mi64_file_load_end(uint8_t*, recomp_context*) {}
}
#include "recomp_overlays.inl"
#endif

struct FuncDef { const char* name; uint32_t vram; uint32_t size; };
#include "funcmap.inc"

static uint8_t* g_rdram; static recomp_context* g_ctx;
static void on_segv(int, siginfo_t* si, void*) { char b[64]; int n = snprintf(b, 64, "segv %lx\n", (long)((uint8_t*)si->si_addr - g_rdram)); write(1, b, n); gpr* g = &g_ctx->r0; for (int r = 1; r < 32; r++) printf("r%d=%llx\n", r, (unsigned long long)g[r]); fflush(stdout); _exit(9); }
static void noop(uint8_t*, recomp_context*) {}
static void native_stub(uint8_t*, recomp_context* ctx) { ctx->r2 = 0x1234; }
static recomp_func_t* lookup(int32_t) { _exit(3); }
static void st_w(recomp_context* c, gpr v) { c->status_reg = v; }
static gpr st_r(recomp_context* c) { return c->status_reg; }
static void sw_err(const char*, uint32_t, uint32_t) { _exit(4); }
static void brk(uint32_t) { _exit(5); }
static void pause(uint8_t*) { _exit(6); }

int main(int argc, char** argv) {
#ifndef STATIC_FUNCS
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> rom((std::istreambuf_iterator<char>(f)), {});
    N64Recomp::live_recompiler_init();
    N64Recomp::Context ctx{};
    ctx.rom = rom;
    auto& sec = ctx.sections.emplace_back();
    sec.rom_addr = MI64_TEXT_ROM; sec.ram_addr = MI64_TEXT_VRAM; sec.size = MI64_TEXT_SIZE; sec.name = ".main"; sec.executable = true;
    ctx.section_functions.resize(1);
    std::unordered_map<size_t, recomp_func_t*> natives;
    for (const FuncDef& d : mi64_funcs) {
        size_t i = ctx.functions.size();
        N64Recomp::Function fn{};
        fn.name = d.name; fn.vram = d.vram; fn.rom = d.vram - MI64_TEXT_VRAM + MI64_TEXT_ROM;
        fn.words.resize(d.size / 4); memcpy(fn.words.data(), rom.data() + fn.rom, d.size);
        if (N64Recomp::reimplemented_funcs.contains(fn.name) || N64Recomp::ignored_funcs.contains(fn.name)) { fn.name += "_recomp"; fn.ignored = true; natives[i] = native_stub; }
        else if (N64Recomp::renamed_funcs.contains(fn.name)) fn.name += "_recomp";
        sec.function_addrs.push_back(fn.vram);
        ctx.functions_by_name[fn.name] = i; ctx.functions_by_vram[fn.vram].push_back(i); ctx.section_functions[0].push_back(i);
        ctx.functions.push_back(std::move(fn));
    }
    for (const char* s : mi64_ignored) { if (!s) continue; ctx.functions[ctx.functions_by_name[s]].ignored = true; }
    for (const char* s : mi64_stubs) { if (!s) continue; size_t i = ctx.functions_by_name[s]; ctx.functions[i].ignored = true; natives[i] = noop; }
    int32_t secaddr[1] = { (int32_t)MI64_TEXT_VRAM };
    N64Recomp::LiveGeneratorInputs in{ .base_event_index = 0, .cop0_status_write = st_w, .cop0_status_read = st_r, .switch_error = sw_err,
        .do_break = brk, .get_function = lookup, .syscall_handler = nullptr, .pause_self = pause, .trigger_event = nullptr,
        .reference_section_addresses = secaddr, .local_section_addresses = secaddr, .run_hook = nullptr, .native_functions = natives };
    auto t0 = std::chrono::steady_clock::now();
    N64Recomp::LiveGenerator gen{ ctx.functions.size(), in };
    std::vector<std::vector<uint32_t>> statics(1);
    for (size_t i = 0; i < ctx.functions.size(); i++) {
        if (ctx.functions[i].ignored) continue;
        std::ostringstream o;
        if (!N64Recomp::recompile_function_live(gen, ctx, i, o, statics, false)) { printf("FAIL %s\n", ctx.functions[i].name.c_str()); return 1; }
    }
    auto out = gen.finish();
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    fprintf(stderr, "good=%d code=%zuKB time=%.0fms\n", out.good, out.code_size / 1024, ms);
    if (!out.good) return 1;

    std::vector<std::string> names; for (const FuncDef& d : mi64_funcs) names.push_back(d.name);
    std::vector<recomp_func_t*> funcs = out.functions;
#else
    std::vector<std::string> names; std::vector<recomp_func_t*> funcs;
    for (const FuncDef& d : mi64_funcs) {
        recomp_func_t* p = nullptr;
        for (auto& e : section_0_main_funcs) if (e.offset == d.vram - MI64_TEXT_VRAM) p = e.func;
        names.push_back(d.name); funcs.push_back(p);
    }
#endif
    // Run each function in a child process with the same starting state; print a checksum of the result.
    const size_t RAM = 8 << 20;
    uint8_t* pristine = (uint8_t*)malloc(RAM);
    { uint32_t seed = 12345; for (size_t a = 0; a < RAM; a += 4) { seed = seed * 1103515245 + 12345; *(uint32_t*)(pristine + a) = 0x80100000 + ((seed >> 8) & 0x3FFFFC); } }
    for (size_t i = 0; i < funcs.size(); i++) {
        recomp_func_t* fn = funcs[i];
        if (!fn) continue;
        if (const char* st = getenv("STRIDE")) { int k = atoi(st), o = getenv("OFFSET") ? atoi(getenv("OFFSET")) : 0; if (k > 1 && (int)(i % k) != o) continue; }
        if (const char* only = getenv("DUMP")) if (names[i] != only) continue;
        fflush(stdout);
        pid_t pid = fork();
        if (pid == 0) {
            alarm(getenv("ALARM") ? atoi(getenv("ALARM")) : 2);
            uint8_t* rdram = (uint8_t*)mmap(nullptr, 0x100000000ULL, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            memcpy(rdram, pristine, RAM); g_rdram = rdram;
            if (getenv("SEGV")) { struct sigaction sa{}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO; sigaction(SIGSEGV, &sa, nullptr); }
            recomp_context c{}; g_ctx = &c;
            c.f_odd = &c.f0.u32h;
            gpr* g = &c.r0;
            for (int r = 1; r < 32; r++) g[r] = (gpr)(int32_t)(0x80200000 + r * 0x1000);
            c.r6 = 3;    // one small count
            c.r29 = (gpr)(int32_t)0x80700000;
            for (int r = 0; r < 32; r++) (&c.f0)[r].d = r * 1.25;
            fn(rdram, &c);
            if (const char* dn = getenv("DUMP")) if (names[i] == dn) {
                for (int r = 1; r < 32; r++) printf("r%d=%016llx ", r, (unsigned long long)g[r]);
                for (int r = 0; r < 32; r++) printf("f%d=%016llx ", r, (unsigned long long)(&c.f0)[r].u64);
                printf("hi=%llx lo=%llx\n", (unsigned long long)c.hi, (unsigned long long)c.lo);
                for (size_t a = 0; a < RAM; a += 8) if (*(uint64_t*)(rdram + a) != *(uint64_t*)(pristine + a)) printf("mem %zx\n", a);
            }
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&](const void* p, size_t n) { for (size_t k = 0; k < n; k++) { h ^= ((const uint8_t*)p)[k]; h *= 1099511628211ULL; } };
            for (int r = 1; r < 32; r++) mix(&g[r], 8);
            for (int r = 0; r < 32; r++) mix(&(&c.f0)[r], 8);
            mix(&c.hi, 8); mix(&c.lo, 8);
            for (size_t a = 0; a < RAM; a += 8) if (*(uint64_t*)(rdram + a) != *(uint64_t*)(pristine + a)) { mix(&a, 8); mix(rdram + a, 8); }
            printf("%s %016llx\n", names[i].c_str(), (unsigned long long)h);
            fflush(stdout);
            _exit(0);
        }
        int st; waitpid(pid, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st)) printf("%s end%d\n", names[i].c_str(), WIFEXITED(st) ? WEXITSTATUS(st) : 100 + WTERMSIG(st));
    }
}
