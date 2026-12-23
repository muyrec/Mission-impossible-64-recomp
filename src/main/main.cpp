#include <cstring>
extern "C" void mi64_set_level_patch_path(const char*);
#include "mi64_cheats.h"
#include <cstdio>
#include <cassert>
#include <unordered_map>
#include <vector>
#include <array>
#include <filesystem>
#include <numeric>
#include <stdexcept>
#include <cinttypes>

#if !defined(__ANDROID__)
#include "nfd.h"
#else
#include <android/log.h>
#include <unistd.h>
#include <thread>
#include <string>
#endif

#include "ultramodern/ultra64.h"
#include "ultramodern/ultramodern.hpp"
#define SDL_MAIN_HANDLED
#ifdef _WIN32
#include "SDL.h"
#else
#include "SDL2/SDL.h"
#include "SDL2/SDL_syswm.h"
// Undefine x11 macros that get included by SDL_syswm.h.
#undef None
#undef Status
#undef LockMask
#undef ControlMask
#undef Success
#undef Always
#endif

#include "recomp_ui.h"
#include "recomp_input.h"
#include "goemon_config.h"
#include "goemon_save_rollback.h"
#include "goemon_sound.h"
#include "goemon_render.h"
#include "goemon_support.h"
#include "goemon_game.h"
#include "recomp_data.h"
#include "ovl_patches.hpp"
#include "librecomp/game.hpp"
#include "librecomp/mods.hpp"
#include "librecomp/helpers.hpp"

#include "../../patches/graphics.h"
#include "../../patches/input.h"
#include "../../patches/sound.h"
#include "../../patches/misc_funcs.h"

// #include "mods/mm_recomp_dpad_builtin.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <timeapi.h>
#include <io.h>
#include "SDL_syswm.h"
#endif

#include "../../lib/rt64/src/contrib/stb/stb_image.h"

// Defined by the build from the release tag (see CMakeLists.txt / build.gradle).
// The fallback only applies to local host builds that don't pass it in.
#ifndef GOEMON_VERSION_STRING
#define GOEMON_VERSION_STRING "1.1.2"
#endif
const std::string version_string = GOEMON_VERSION_STRING;

template<typename... Ts>
void exit_error(const char* str, Ts ...args) {
    // TODO pop up an error
    // One call passing the whole pack — a fold that calls fprintf once per arg
    // reuses the format string for each and is UB with two or more arguments.
    fprintf(stderr, str, args...);
    assert(false);

    ultramodern::error_handling::quick_exit(__FILE__, __LINE__, __FUNCTION__);
}

ultramodern::gfx_callbacks_t::gfx_data_t create_gfx() {
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    // SDL_Init returns 0 on success and a negative value on failure; the old
    // `> 0` check never fired, so init failures fell through to a null-window crash.
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) {
        exit_error("Failed to initialize SDL2: %s\n", SDL_GetError());
    }

    fprintf(stdout, "SDL Video Driver: %s\n", SDL_GetCurrentVideoDriver());

    return {};
}

#if defined(__gnu_linux__)
#include "icon_bytes.h"

bool SetImageAsIcon(const char* filename, SDL_Window* window)
{
    // Read data
    int width, height, bytesPerPixel;
    void* data = stbi_load_from_memory(reinterpret_cast<const uint8_t*>(icon_bytes), sizeof(icon_bytes), &width, &height, &bytesPerPixel, 4);

    // Calculate pitch
    int pitch;
    pitch = width * 4;
    pitch = (pitch + 3) & ~3;

    // Setup relevance bitmask
    int Rmask, Gmask, Bmask, Amask;

#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    Rmask = 0x000000FF;
    Gmask = 0x0000FF00;
    Bmask = 0x00FF0000;
    Amask = 0xFF000000;
#else
    Rmask = 0xFF000000;
    Gmask = 0x00FF0000;
    Bmask = 0x0000FF00;
    Amask = 0x000000FF;
#endif

    SDL_Surface* surface = nullptr;
    if (data != nullptr) {
        surface = SDL_CreateRGBSurfaceFrom(data, width, height, 32, pitch, Rmask, Gmask,
            Bmask, Amask);
    }

    if (surface == nullptr) {   
        if (data != nullptr) {
            stbi_image_free(data);
        }
        return false;
    } else {
        SDL_SetWindowIcon(window,surface);
        SDL_FreeSurface(surface);
        stbi_image_free(data);
        return true;
    }
}
#endif

SDL_Window* window;

ultramodern::renderer::WindowHandle create_window(ultramodern::gfx_callbacks_t::gfx_data_t) {
    uint32_t flags = SDL_WINDOW_RESIZABLE;

#if defined(__APPLE__)
    flags |= SDL_WINDOW_METAL;
#elif defined(RT64_SDL_WINDOW_VULKAN)
    flags |= SDL_WINDOW_VULKAN;
#endif

    window = SDL_CreateWindow("MI64 Recomp", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1600, 960,  flags);
#if defined(__gnu_linux__)
    SetImageAsIcon("icons/512.png",window);
    if (ultramodern::renderer::get_graphics_config().wm_option == ultramodern::renderer::WindowMode::Fullscreen) { // TODO: Remove once RT64 gets native fullscreen support on Linux
        SDL_SetWindowFullscreen(window,SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowFullscreen(window,0);
    }
#endif

    if (window == nullptr) {
        exit_error("Failed to create window: %s\n", SDL_GetError());
    }

    SDL_SysWMinfo wmInfo;
    SDL_VERSION(&wmInfo.version);
    SDL_GetWindowWMInfo(window, &wmInfo);

#if defined(_WIN32)
    // Title bar and taskbar icon from the exe's own icon resource (icons/app.rc, ID 1).
    {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        HICON big = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
        HICON small_icon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        if (big) SendMessageW(wmInfo.info.win.window, WM_SETICON, ICON_BIG, (LPARAM)big);
        if (small_icon) SendMessageW(wmInfo.info.win.window, WM_SETICON, ICON_SMALL, (LPARAM)small_icon);
    }
    return ultramodern::renderer::WindowHandle{ wmInfo.info.win.window, GetCurrentThreadId() };
#elif defined(__linux__) || defined(__ANDROID__)
    return ultramodern::renderer::WindowHandle{ window };
#elif defined(__APPLE__)
    SDL_MetalView view = SDL_Metal_CreateView(window);
    return ultramodern::renderer::WindowHandle{ wmInfo.info.cocoa.window,  SDL_Metal_GetLayer(view) };
#else
    static_assert(false && "Unimplemented");
#endif
}

void update_gfx(void*) {
    recomp::handle_events();
}

static SDL_AudioCVT audio_convert;
static SDL_AudioDeviceID audio_device = 0;

// Samples per channel per second.
static uint32_t sample_rate = 48000;
static uint32_t output_sample_rate = 48000;
// Channel count.
constexpr uint32_t input_channels = 2;
static uint32_t output_channels = 2;

// Terminology: a frame is a collection of samples for each channel. e.g. 2 input samples is one input frame. This is unrelated to graphical frames.

// Number of frames to duplicate for fixing interpolation at the start and end of a chunk.
constexpr uint32_t duplicated_input_frames = 4;
// The number of output frames to skip for playback (to avoid playing duplicate inputs twice).
static uint32_t discarded_output_frames;

constexpr uint32_t bytes_per_frame = input_channels * sizeof(float);

void queue_samples(int16_t* audio_data, size_t sample_count) {
    // Buffer for holding the output of swapping the audio channels. This is reused across
    // calls to reduce runtime allocations.
    static std::vector<float> swap_buffer;
    static std::array<float, duplicated_input_frames * input_channels> duplicated_sample_buffer;

    // Make sure the swap buffer is large enough to hold the audio data, including any extra space needed for resampling.
    size_t resampled_sample_count = sample_count + duplicated_input_frames * input_channels;
    size_t max_sample_count = std::max(resampled_sample_count, resampled_sample_count * audio_convert.len_mult);
    if (max_sample_count > swap_buffer.size()) {
        swap_buffer.resize(max_sample_count);
    }

    // Copy the duplicated frames from last chunk into this chunk
    for (size_t i = 0; i < duplicated_input_frames * input_channels; i++) {
        swap_buffer[i] = duplicated_sample_buffer[i];
    }

    // Convert the audio from 16-bit values to floats and swap the audio channels into the
    // swap buffer to correct for the address xor caused by endianness handling.
    float cur_main_volume = goemon64::get_main_volume() / 100.0f; // Get the current main volume, normalized to 0.0-1.0.
    for (size_t i = 0; i < sample_count; i += input_channels) {
        swap_buffer[i + 0 + duplicated_input_frames * input_channels] = audio_data[i + 1] * (0.5f / 32768.0f) * cur_main_volume;
        swap_buffer[i + 1 + duplicated_input_frames * input_channels] = audio_data[i + 0] * (0.5f / 32768.0f) * cur_main_volume;
    }

    // TODO handle cases where a chunk is smaller than the duplicated frame count.
    assert(sample_count > duplicated_input_frames * input_channels);

    // Copy the last converted samples into the duplicated sample buffer to reuse in resampling the next queued chunk.
    for (size_t i = 0; i < duplicated_input_frames * input_channels; i++) {
        duplicated_sample_buffer[i] = swap_buffer[i + sample_count];
    }

    audio_convert.buf = reinterpret_cast<Uint8*>(swap_buffer.data());
    audio_convert.len = (sample_count + duplicated_input_frames * input_channels) * sizeof(swap_buffer[0]);

    int ret = SDL_ConvertAudio(&audio_convert);

    if (ret < 0) {
        printf("Error using SDL audio converter: %s\n", SDL_GetError());
        throw std::runtime_error("Error using SDL audio converter");
    }

    uint64_t cur_queued_microseconds = uint64_t(SDL_GetQueuedAudioSize(audio_device)) / bytes_per_frame * 1000000 / sample_rate;
    uint32_t num_bytes_to_queue = audio_convert.len_cvt - output_channels * discarded_output_frames * sizeof(swap_buffer[0]);
    float* samples_to_queue = swap_buffer.data() + output_channels * discarded_output_frames / 2;

    // Prevent audio latency from building up by skipping samples in incoming audio when too many samples are already queued.
    // Skip samples based on how many microseconds of samples are queued already.
    // Cap the skip factor: `1 << skip_factor` is UB once skip_factor reaches the
    // shift type's width (a multi-second audio backlog, e.g. a device stall that
    // keeps the queue but stops draining), and the decimation ratio is already
    // extreme well before that. A cap of 8 keeps 1 sample in 256 — far more than
    // enough to drain built-up latency.
    uint32_t skip_factor = cur_queued_microseconds / 100000;
    if (skip_factor > 8) {
        skip_factor = 8;
    }
    if (skip_factor != 0) {
        uint32_t skip_ratio = 1u << skip_factor;
        num_bytes_to_queue /= skip_ratio;
        for (size_t i = 0; i < num_bytes_to_queue / (output_channels * sizeof(swap_buffer[0])); i++) {
            samples_to_queue[2 * i + 0] = samples_to_queue[2 * skip_ratio * i + 0];
            samples_to_queue[2 * i + 1] = samples_to_queue[2 * skip_ratio * i + 1];
        }
    }

    // Queue the swapped audio data.
    // Offset the data start by only half the discarded frame count as the other half of the discarded frames are at the end of the buffer.
    SDL_QueueAudio(audio_device, samples_to_queue, num_bytes_to_queue);
}

size_t get_frames_remaining() {
    constexpr float buffer_offset_frames = 1.0f;
    // Get the number of remaining buffered audio bytes.
    uint64_t buffered_byte_count = SDL_GetQueuedAudioSize(audio_device);

    // Scale the byte count based on the ratio of sample rates and channel counts.
    buffered_byte_count = buffered_byte_count * 2 * sample_rate / output_sample_rate / output_channels;

    // Adjust the reported count to be some number of refreshes in the future, which helps ensure that
    // there are enough samples even if the audio thread experiences a small amount of lag. This prevents
    // audio popping on games that use the buffered audio byte count to determine how many samples
    // to generate.
    uint32_t frames_per_vi = (sample_rate / 60);
    if (buffered_byte_count > (buffer_offset_frames * bytes_per_frame * frames_per_vi)) {
        buffered_byte_count -= (buffer_offset_frames * bytes_per_frame * frames_per_vi);
    }
    else {
        buffered_byte_count = 0;
    }
    // Convert from byte count to sample count.
    return static_cast<uint32_t>(buffered_byte_count / bytes_per_frame);
}

void update_audio_converter() {
    int ret = SDL_BuildAudioCVT(&audio_convert, AUDIO_F32, input_channels, sample_rate, AUDIO_F32, output_channels, output_sample_rate);

    if (ret < 0) {
        printf("Error creating SDL audio converter: %s\n", SDL_GetError());
        throw std::runtime_error("Error creating SDL audio converter");
    }

    // Calculate the number of samples to discard based on the sample rate ratio and the duplicate frame count.
    discarded_output_frames = duplicated_input_frames * output_sample_rate / sample_rate;
}

void set_frequency(uint32_t freq) {
    sample_rate = freq;

    update_audio_converter();
}

void reset_audio(uint32_t output_freq) {
    SDL_AudioSpec spec_desired{
        .freq = (int)output_freq,
        .format = AUDIO_F32,
        .channels = (Uint8)output_channels,
        .silence = 0, // calculated
        .samples = 0x100, // Fairly small sample count to reduce the latency of internal buffering
        .padding = 0, // unused
        .size = 0, // calculated
        .callback = nullptr,
        .userdata = nullptr
    };


    audio_device = SDL_OpenAudioDevice(nullptr, false, &spec_desired, nullptr, 0);
#if !defined(__ANDROID__)
    if (audio_device == 0) {
        // No sound output (no device, or it's disabled): keep playing silently instead of refusing to start.
        // SDL's dummy driver still consumes queued audio in real time, so the game's pacing is unchanged.
        fprintf(stderr, "No audio output (%s); continuing without sound.\n", SDL_GetError());
        SDL_AudioQuit();
        if (SDL_AudioInit("dummy") == 0) {
            audio_device = SDL_OpenAudioDevice(nullptr, false, &spec_desired, nullptr, 0);
        }
    }
#endif
    if (audio_device == 0) {
        exit_error("SDL error opening audio device: %s\n", SDL_GetError());
    }
    SDL_PauseAudioDevice(audio_device, 0);

    output_sample_rate = output_freq;
    update_audio_converter();
}

#ifdef MI64_LIVE
// The audio microcode is interpreted from the game's memory (rsp_interp.cpp); the app contains none of it.
RspExitReason mi64_audio_task(uint8_t* rdram, uint32_t ucode_addr);
#define MI64_AUDIO_UCODE mi64_audio_task
#elif defined(MI64_AUDIO_COMPARE)
// Development aid (MI64_LIVE=OFF, MI64_AUDIO_COMPARE=ON): runs each audio task through both the
// microcode recompiled from the ROM (rsp/aspMain.cpp) and the interpreter (rsp_interp.cpp), in
// separate copies of memory, and reports differences. The game keeps the interpreter's result.
extern RspUcodeFunc aspMain;
RspExitReason mi64_audio_task(uint8_t* rdram, uint32_t ucode_addr);
static RspExitReason mi64_audio_compare(uint8_t* rdram, uint32_t ucode_addr) {
    constexpr size_t RAM = 8 << 20, N = RAM / 2;
    static std::vector<int16_t> lw(N), hw(N), lb(N), hb(N); static std::vector<uint8_t> lo(N), ho(N);
    static uint8_t dmem_task[0x1000];
    static int tasks = 0, bad = 0, worst = 0;
    int16_t* real = (int16_t*)rdram;
    for (size_t i = 0; i < N; i++) { int16_t v = real[i]; if (!lo[i]) lw[i] = v; if (!ho[i]) hw[i] = v; }
    lb = lw; hb = hw;
    memcpy(dmem_task, dmem, 0x1000);
    RspExitReason r = aspMain((uint8_t*)lw.data(), ucode_addr);
    memcpy(dmem, dmem_task, 0x1000);
    mi64_audio_task((uint8_t*)hw.data(), ucode_addr);
    // The two players save their per-voice state (ADPCM, resampler, envelope, filter) in different
    // layouts, so those state blocks are left out of the comparison: only sound output is compared.
    static std::vector<uint8_t> is_state(N);
    uint32_t out_addr = 0, out_size = 0;
    {
        const OSTask* t = (const OSTask*)&dmem_task[0xFC0];
        uint32_t ptr = (uint32_t)(uintptr_t)t->t.data_ptr & 0xFFFFFF, size = t->t.data_size;
        for (uint32_t i = 0; i + 8 <= size && ptr + i + 8 <= RAM; i += 8) {
            uint32_t w0 = *(uint32_t*)((uint8_t*)lb.data() + ptr + i), w1 = *(uint32_t*)((uint8_t*)lb.data() + ptr + i + 4);
            uint32_t op = w0 >> 24;
            if (op == 0x08) out_size = w1 & 0xFFFF;      // SETBUFF: count of the next load/save
            if (op == 0x06) out_addr = w1 & 0xFFFFFF;    // SAVEBUFF: the last one is the final output
            if (op == 0x01 || op == 0x03 || op == 0x05 || op == 0x0E) {
                uint32_t a = w1 & 0xFFFFFF;   // segment 0 addresses only (as used by this game)
                for (uint32_t k = 0; k < 0x50 && a + k < RAM; k += 2) is_state[(a + k) / 2] = 1;
            }
        }
    }
    {
        static double sig = 0, err = 0, lh = 0, hh = 0, err1 = 0; static int n = 0;
        for (uint32_t k = 0; k < out_size && out_addr + k < RAM; k += 2) {
            size_t i = (out_addr + k) / 2; double e = (double)lw[i] - hw[i]; sig += (double)lw[i] * lw[i]; err += e * e;
            lh += (double)lw[i] * hw[i]; hh += (double)hw[i] * hw[i];
            if (k >= 4) { double e1 = (double)lw[i] - hw[i - 2]; err1 += e1 * e1; }
        }
        if (++n % 500 == 0) fprintf(stderr, "audio compare: final output signal-to-difference %.1f dB, gain %.4f, shifted %.1f dB\n",
            10 * std::log10(sig / std::max(err, 1.0)), lh / std::max(hh, 1.0), 10 * std::log10(sig / std::max(err1, 1.0)));
    }
    size_t diff = 0; int maxd = 0;
    for (size_t i = 0; i < N; i++) {
        bool lwr = lw[i] != lb[i], hwr = hw[i] != hb[i];
        if (lwr) lo[i] = 1;
        if (hwr) { ho[i] = 1; real[i] = hw[i]; }
        if ((lwr || hwr) && !is_state[i]) {
            static double sig = 0, err = 0; static long n = 0;
            double e = (double)lw[i] - hw[i]; sig += (double)lw[i] * lw[i]; err += e * e;
            if (++n % 2000000 == 0) fprintf(stderr, "audio compare: signal-to-difference %.1f dB\n", 10 * std::log10(sig / std::max(err, 1.0)));
        }
        if ((lwr || hwr) && lw[i] != hw[i] && !is_state[i]) { diff++; maxd = std::max(maxd, std::abs(lw[i] - hw[i])); }
    }
    tasks++; if (diff) bad++;
    static bool dumped = false;
    if (diff && !dumped && getenv("MI64_AUDIO_DUMP")) { dumped = true;
        FILE* f = fopen("audio_dump.txt", "w");
        const OSTask* t = (const OSTask*)&dmem_task[0xFC0];
        uint32_t ptr = (uint32_t)(uintptr_t)t->t.data_ptr & 0xFFFFFF, size = t->t.data_size;
        for (uint32_t i = 0; i < size; i += 8) fprintf(f, "cmd %08x %08x\n", *(uint32_t*)((uint8_t*)lb.data() + ptr + i), *(uint32_t*)((uint8_t*)lb.data() + ptr + i + 4));
        for (size_t i = 0; i < N; i++) if (lw[i] != lb[i] || hw[i] != hb[i]) fprintf(f, "w %zx %d %d %d\n", i * 2, lb[i], lw[i], hw[i]);
        fclose(f);
    }
    if (maxd > worst) { worst = maxd; fprintf(stderr, "audio task %d: new worst difference %d (%zu samples)\n", tasks, maxd, diff); }
    if (tasks % 200 == 0) fprintf(stderr, "audio compare: %d tasks, %d with differences, worst %d\n", tasks, bad, worst);
    return r;
}
#define MI64_AUDIO_UCODE mi64_audio_compare
#else
extern RspUcodeFunc aspMain;
#define MI64_AUDIO_UCODE aspMain
#endif

RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
    switch (task->t.type) {
    case M_AUDTASK:
        return MI64_AUDIO_UCODE;

    /*
    case M_NJPEGTASK:
        return njpgdspMain;
	*/

    default:
        fprintf(stderr, "Unknown task: %" PRIu32 "\n", task->t.type);
        return nullptr;
    }
}

extern "C" void recomp_entrypoint(uint8_t * rdram, recomp_context * ctx);
gpr get_entrypoint_address();

#ifdef MI64_LIVE
#include "mi64_live.hpp"
// Runs on the game thread once the ROM is loaded, before the game's own code starts: builds the
// game's code from the player's ROM (the app itself contains none).
static void mi64_on_init(uint8_t*, recomp_context*) {
    std::string err;
    if (!mi64::recompile_game(err)) {
        ultramodern::error_handling::message_box(("Couldn't prepare the game from your ROM: " + err).c_str());
        std::_Exit(1);
    }
}
#endif

// array of supported GameEntry objects
std::vector<recomp::GameEntry> supported_games = {
	{
        .rom_hash = 0xD64AE25F3173CE5CULL,
        .internal_name = "MISSION IMPOSSIBLE",
        .game_id = u8"mi64.us",
        .mod_game_id = "mi64",
        .save_type = recomp::SaveType::AllowAll,
        .is_enabled = true,
        .entrypoint_address = get_entrypoint_address(),
        .entrypoint = recomp_entrypoint,
#ifdef MI64_LIVE
        .on_init_callback = mi64_on_init,
#endif
	}
};

static void mi64_vi_callback() {
    recomp::update_rumble();
    mi64::cheats::apply_frame();
}

// TODO: move somewhere else
namespace goemon64 {
    std::string get_game_thread_name(const OSThread* t) {
        std::string name = "[Game] ";

        switch (t->id) {
        case 0:
            switch (t->priority) {
            case 150:
                name += "PIMGR";
                break;

            case 254:
                name += "VIMGR";
                break;

            default:
                name += std::to_string(t->id);
                break;
            }
            break;

        case 1:
            name += "IDLE";
            break;

        case 3:
            switch (t->priority) {
            case 10:
                name += "MAIN";
                break;

            case 12:
                name += "AUDIO";
                break;

            default:
                name += std::to_string(t->id);
                break;
            }
            break;

        case 4:
            switch (t->priority) {
            case 9:
                name += "GAME";
                break;

            case 13:
                name += "SCHED";
                break;

            default:
                name += std::to_string(t->id);
                break;
            }
            break;

        default:
            name += std::to_string(t->id);
            break;
        }

        return name;
    }
}

#ifdef _WIN32

struct PreloadContext {
    HANDLE handle;
    HANDLE mapping_handle;
    SIZE_T size;
    PVOID view;
};

bool preload_executable(PreloadContext& context) {
    wchar_t module_name[MAX_PATH];
    GetModuleFileNameW(NULL, module_name, MAX_PATH);

    context.handle = CreateFileW(module_name, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (context.handle == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "Failed to load executable into memory!");
        context = {};
        return false;
    }

    LARGE_INTEGER module_size;
    if (!GetFileSizeEx(context.handle, &module_size)) {
        fprintf(stderr, "Failed to get size of executable!");
        CloseHandle(context.handle);
        context = {};
        return false;
    }

    context.size = module_size.QuadPart;

    context.mapping_handle = CreateFileMappingW(context.handle, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (context.mapping_handle == nullptr) {
        fprintf(stderr, "Failed to create file mapping of executable!");
        CloseHandle(context.handle);
        context = {};
        return EXIT_FAILURE;
    }

    context.view = MapViewOfFile(context.mapping_handle, FILE_MAP_READ, 0, 0, 0);
    if (context.view == nullptr) {
        fprintf(stderr, "Failed to map view of of executable!");
        CloseHandle(context.mapping_handle);
        CloseHandle(context.handle);
        context = {};
        return false;
    }

    DWORD pid = GetCurrentProcessId();
    HANDLE process_handle = OpenProcess(PROCESS_SET_QUOTA | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (process_handle == nullptr) {
        fprintf(stderr, "Failed to open own process!");
        CloseHandle(context.mapping_handle);
        CloseHandle(context.handle);
        context = {};
        return false;
    }

    SIZE_T minimum_set_size, maximum_set_size;
    if (!GetProcessWorkingSetSize(process_handle, &minimum_set_size, &maximum_set_size)) {
        fprintf(stderr, "Failed to get working set size!");
        CloseHandle(context.mapping_handle);
        CloseHandle(context.handle);
        context = {};
        return false;
    }

    if (!SetProcessWorkingSetSize(process_handle, minimum_set_size + context.size, maximum_set_size + context.size)) {
        fprintf(stderr, "Failed to set working set size!");
        CloseHandle(context.mapping_handle);
        CloseHandle(context.handle);
        context = {};
        return false;
    }

    if (VirtualLock(context.view, context.size) == 0) {
        fprintf(stderr, "Failed to lock view of executable! (Error: %08lx)\n", GetLastError());
        CloseHandle(context.mapping_handle);
        CloseHandle(context.handle);
        context = {};
        return false;
    }

    return true;
}

void release_preload(PreloadContext& context) {
    VirtualUnlock(context.view, context.size);
    CloseHandle(context.mapping_handle);
    CloseHandle(context.handle);
    context = {};
}

#else

struct PreloadContext {

};

// TODO implement on other platforms
bool preload_executable(PreloadContext& context) {
    return false;
}

void release_preload(PreloadContext& context) {
}

#endif

void enable_texture_pack(recomp::mods::ModContext& context, const recomp::mods::ModHandle& mod) {
    goemon64::renderer::enable_texture_pack(context, mod);
}

void disable_texture_pack(recomp::mods::ModContext&, const recomp::mods::ModHandle& mod) {
    goemon64::renderer::disable_texture_pack(mod);
}

void reorder_texture_pack(recomp::mods::ModContext&) {
    goemon64::renderer::trigger_texture_pack_update();
}

#define REGISTER_FUNC(name) recomp::overlays::register_base_export(#name, name)

// On Android the portable entry point is invoked as game_main() from
// android_glue.cpp's SDL_main bridge; everywhere else it's the process main().

// Unhandled C++ exceptions (e.g. std::bad_alloc) end in std::terminate before the stack unwinds, so a
// terminate handler can print where the exception came from. Written to stderr (the session log on Android).
#include <exception>
#include <typeinfo>
#include <unwind.h>
#if !defined(_WIN32)
#include <dlfcn.h>
#endif
#include <cxxabi.h>
namespace {
_Unwind_Reason_Code mi64_unwind_cb(struct _Unwind_Context* c, void* arg) {
    int* n = (int*)arg;
    uintptr_t pc = _Unwind_GetIP(c);
#if defined(_WIN32)
    // Windows: name the module and the offset into it (no symbol names without debug info).
    if (pc && (*n)++ < 40) {
        HMODULE mod = nullptr;
        char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &mod) && mod) {
            GetModuleFileNameA(mod, name, MAX_PATH);
            const char* base = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name;
            fprintf(stderr, "  #%02d %s+0x%zx\n", *n - 1, base, (size_t)(pc - (uintptr_t)mod));
        }
        else fprintf(stderr, "  #%02d 0x%zx\n", *n - 1, (size_t)pc);
    }
    return _URC_NO_REASON;
#endif
#if !defined(_WIN32)
    if (pc && (*n)++ < 40) {
        Dl_info info{};
        if (dladdr((void*)pc, &info) && info.dli_fbase)
            fprintf(stderr, "  #%02d %s+0x%zx %s\n", *n - 1, info.dli_fname ? strrchr(info.dli_fname, '/') ? strrchr(info.dli_fname, '/') + 1 : info.dli_fname : "?",
                    (size_t)(pc - (uintptr_t)info.dli_fbase), info.dli_sname ? info.dli_sname : "");
        else fprintf(stderr, "  #%02d 0x%zx\n", *n - 1, (size_t)pc);
    }
    return _URC_NO_REASON;
#endif
}
void mi64_terminate() {
    const char* what = "unknown";
    if (std::type_info* t = abi::__cxa_current_exception_type()) what = t->name();
    fprintf(stderr, "\n==== CRASH: unhandled C++ exception (%s) ====\nbacktrace:\n", what);
    int n = 0; _Unwind_Backtrace(mi64_unwind_cb, &n);
    fflush(stderr);
    abort();
}
}

#if defined(__ANDROID__)
// Pump stdout/stderr into logcat so RmlUi's default logger, RT64 fprintf()
// diagnostics, and our printf()s are visible via `adb logcat`. Without this,
// libc's stdio goes to /dev/null on Android and UI/asset load failures are silent.
static void android_redirect_stdio_to_logcat() {
    static bool started = false;
    if (started) return;
    started = true;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    static int fds[2];
    if (pipe(fds) != 0) return;
    dup2(fds[1], STDOUT_FILENO);
    dup2(fds[1], STDERR_FILENO);
    std::thread([]{
        char buf[512];
        ssize_t n;
        std::string line;
        while ((n = read(fds[0], buf, sizeof(buf) - 1)) > 0) {
            buf[n] = '\0';
            line += buf;
            size_t pos;
            while ((pos = line.find('\n')) != std::string::npos) {
                __android_log_write(ANDROID_LOG_INFO, "Goemon64-stdio", line.substr(0, pos).c_str());
                line.erase(0, pos + 1);
            }
        }
    }).detach();
}

int game_main(int argc, char** argv) {
    // stdout/stderr -> <filesDir>/last_session.log, so a crash can be reported
    // from the launcher without adb.
    goemon64::diag::open_session_log(SDL_AndroidGetInternalStoragePath());
    { std::string lp = std::string(SDL_AndroidGetInternalStoragePath()) + "/level_edits.mi64patch"; mi64_set_level_patch_path(lp.c_str()); }
    // TEMPORARY Bug-6 diagnostics: install the SIGSEGV/SIGBUS classifier before
    // any emulation threads spin up so a background/resume fault is captured.
    goemon64::diag::install_crash_handler();
#else
int main(int argc, char** argv) {
#endif
    std::set_terminate(mi64_terminate);
    (void)argc;
    (void)argv;
    recomp::Version project_version{};
    if (!recomp::Version::from_string(version_string, project_version)) {
        ultramodern::error_handling::message_box(("Invalid version string: " + version_string).c_str());
        return EXIT_FAILURE;
    }

    // Map this executable into memory and lock it, which should keep it in physical memory. This ensures
    // that there are no stutters from the OS having to load new pages of the executable whenever a new code page is run.
    PreloadContext preload_context;
    bool preloaded = preload_executable(preload_context);

    if (!preloaded) {
        fprintf(stderr, "Failed to preload executable!\n");
    }

#ifdef _WIN32
    // Set up high resolution timing period.
    timeBeginPeriod(1);

    // Without a console (normal double-click start), keep the program's messages in a log file next to
    // the saves, so there's something to look at or send if it crashes.
    if (GetConsoleWindow() == nullptr && std::getenv("MI64_NO_LOG_FILE") == nullptr) {
        std::error_code ec;
        std::filesystem::path log_dir = goemon64::get_app_folder_path();
        std::filesystem::create_directories(log_dir, ec);
        std::filesystem::path log_path = log_dir / "MI64Recomp.log";
        if (_wfreopen(log_path.c_str(), L"w", stdout) != nullptr) {
            _dup2(_fileno(stdout), _fileno(stderr));
            setvbuf(stdout, nullptr, _IONBF, 0);
            setvbuf(stderr, nullptr, _IONBF, 0);
            fprintf(stderr, "MI64 Recomp %s\n", version_string.c_str());
        }
    }

    // Process arguments.
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--show-console") == 0)
        {
            if (GetConsoleWindow() == nullptr)
            {
                AllocConsole();
                freopen("CONIN$", "r", stdin);
                freopen("CONOUT$", "w", stderr);
                freopen("CONOUT$", "w", stdout);
            }

            break;
        }
    }

    // Set up console output to accept UTF-8 on windows
    SetConsoleOutputCP(CP_UTF8);

    // Initialize native file dialogs.
    NFD_Init();

    // Change to a font that supports Japanese characters
    CONSOLE_FONT_INFOEX cfi;
    cfi.cbSize = sizeof cfi;
    cfi.nFont = 0;
    cfi.dwFontSize.X = 0;
    cfi.dwFontSize.Y = 16;
    cfi.FontFamily = FF_DONTCARE;
    cfi.FontWeight = FW_NORMAL;
    wcscpy_s(cfi.FaceName, L"NSimSun");
    SetCurrentConsoleFontEx(GetStdHandle(STD_OUTPUT_HANDLE), FALSE, &cfi);
#endif

#ifdef _WIN32
    // Force wasapi on Windows, as there seems to be some issue with sample queueing with directsound currently.
    SDL_setenv("SDL_AUDIODRIVER", "wasapi", true);
#endif

#if defined(__linux__) && defined(RECOMP_FLATPAK)
    // When using Flatpak, applications tend to launch from the home directory by default.
    // Mods might use the current working directory to store the data, so we switch it to a directory
    // with persistent data storage and write permissions under Flatpak to ensure it works.
    std::error_code ec;
    std::filesystem::current_path("/var/data", ec);
#endif

    // Initialize SDL audio and set the output frequency.
    SDL_InitSubSystem(SDL_INIT_AUDIO);
    reset_audio(48000);

    // Source controller mappings file
    std::u8string controller_db_path = (goemon64::get_program_path() / "recompcontrollerdb.txt").u8string();
    if (SDL_GameControllerAddMappingsFromFile(reinterpret_cast<const char *>(controller_db_path.c_str())) < 0) {
        fprintf(stderr, "Failed to load controller mappings: %s\n", SDL_GetError());
    }

    recomp::register_config_path(goemon64::get_app_folder_path());
#if !defined(__ANDROID__)
    // Desktop: the launcher's "Load Edits File" (or a file dropped on the window) saves the level
    // editors' edits here; MI64_LEVEL_PATCH still overrides it for testing.
    if (std::getenv("MI64_LEVEL_PATCH") == nullptr) {
        std::filesystem::path lp = goemon64::get_app_folder_path() / "level_edits.mi64patch";
        mi64_set_level_patch_path((const char*)lp.u8string().c_str());
    }
#endif

    // Register supported games and patches
    for (const auto& game : supported_games) {
        recomp::register_game(game);
    }

#if !defined(__ANDROID__)
    // Headless/desktop testing: MI64_ROM=<path> selects the ROM without a file dialog,
    // MI64_AUTOSTART=1 boots straight into the game.
    if (const char* env_rom = std::getenv("MI64_ROM")) {
        recomp::RomValidationError err = recomp::select_rom(std::filesystem::path{env_rom}, supported_games[0].game_id);
        fprintf(stderr, "select_rom(%s) -> %d\n", env_rom, static_cast<int>(err));
    }
#endif

#if defined(__ANDROID__)
    // Register the SAF-copied ROM now that the game is registered (nativeInit runs
    // before this point, when the game_roms map is still empty). The Java launcher
    // wrote/sha1-verified it at <dataDir>/mi64.z64; select_rom() re-validates and
    // stores it under the config path so start_game() can load it, and makes the
    // RmlUi launcher show "Start Game" immediately.
    {
        std::filesystem::path android_rom = goemon64::android_rom_path();
        if (std::filesystem::exists(android_rom)) {
            recomp::RomValidationError err = recomp::select_rom(android_rom, supported_games[0].game_id);
            __android_log_print(err == recomp::RomValidationError::Good ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
                "MI64", "select_rom(%s) -> %d", android_rom.c_str(), static_cast<int>(err));
        } else {
            __android_log_print(ANDROID_LOG_ERROR, "MI64",
                "ROM not found at %s (launcher should have copied it)", android_rom.c_str());
        }
    }
#endif

    // recomp::mods::register_embedded_mod("mm_recomp_dpad_builtin", { (const uint8_t*)(mm_recomp_dpad_builtin), std::size(mm_recomp_dpad_builtin)});

    REGISTER_FUNC(recomp_get_window_resolution);
    REGISTER_FUNC(recomp_get_target_aspect_ratio);
    REGISTER_FUNC(recomp_get_target_framerate);
    REGISTER_FUNC(recomp_get_autosave_enabled);
    REGISTER_FUNC(recomp_is_config_menu_open);
    REGISTER_FUNC(recomp_set_autosave_in_progress);
    REGISTER_FUNC(recomp_notify_saved);
    REGISTER_FUNC(recomp_get_analog_cam_enabled);
    REGISTER_FUNC(recomp_get_camera_inputs);
    REGISTER_FUNC(recomp_get_targeting_mode);
    REGISTER_FUNC(recomp_get_bgm_volume);
    REGISTER_FUNC(recomp_get_se_volume);
    REGISTER_FUNC(recomp_get_gyro_deltas);
    REGISTER_FUNC(recomp_get_mouse_deltas);
    REGISTER_FUNC(recomp_get_inverted_axes);
    REGISTER_FUNC(recomp_get_analog_inverted_axes);
    REGISTER_FUNC(recomp_get_analog_cam_sensitivity);
    REGISTER_FUNC(recomp_get_camera_recenter_pressed);
    REGISTER_FUNC(recomp_get_camera_zoom_held);
    REGISTER_FUNC(recomp_get_swap_while_moving_enabled);
    REGISTER_FUNC(recomp_get_attack_while_moving_enabled);
    REGISTER_FUNC(recomp_get_infinite_health_enabled);
    REGISTER_FUNC(recomp_get_infinite_money_enabled);
    REGISTER_FUNC(recomp_get_infinite_lives_enabled);
    recompui::register_ui_exports();
    recomputil::register_data_api_exports();

    goemon64::register_overlays();
    goemon64::register_patches();
    recomputil::init_extended_actor_data();
    goemon64::load_config();

    recomp::rsp::callbacks_t rsp_callbacks{
        .get_rsp_microcode = get_rsp_microcode,
    };

    ultramodern::renderer::callbacks_t renderer_callbacks{
        .create_render_context = goemon64::renderer::create_render_context,
    };

    ultramodern::gfx_callbacks_t gfx_callbacks{
        .create_gfx = create_gfx,
        .create_window = create_window,
        .update_gfx = update_gfx,
    };

    ultramodern::audio_callbacks_t audio_callbacks{
        .queue_samples = queue_samples,
        .get_frames_remaining = get_frames_remaining,
        .set_frequency = set_frequency,
    };

    ultramodern::input::callbacks_t input_callbacks{
        .poll_input = recomp::poll_inputs,
        .get_input = recomp::get_n64_input,
        .set_rumble = recomp::set_rumble,
        .get_connected_device_info = recomp::get_connected_device_info,
    };

    ultramodern::events::callbacks_t thread_callbacks{
        .vi_callback = mi64_vi_callback,
        .gfx_init_callback = recompui::update_supported_options,
    };

    ultramodern::error_handling::callbacks_t error_handling_callbacks{
        .message_box = recompui::message_box,
    };

    ultramodern::threads::callbacks_t threads_callbacks{
        .get_game_thread_name = goemon64::get_game_thread_name,
    };

    // Register the texture pack content type with rt64.json as its content file.
    recomp::mods::ModContentType texture_pack_content_type{
        .content_filename = "rt64.json",
        .allow_runtime_toggle = true,
        .on_enabled = enable_texture_pack,
        .on_disabled = disable_texture_pack,
        .on_reordered = reorder_texture_pack,
    };
    auto texture_pack_content_type_id = recomp::mods::register_mod_content_type(texture_pack_content_type);

    // Register the .rtz texture pack file format with the previous content type as its only allowed content type.
    recomp::mods::register_mod_container_type("rtz", std::vector{ texture_pack_content_type_id }, false);

#if defined(__ANDROID__)
    // "Restart to Title Screen" relaunches the process asking for the game to
    // boot straight away. start_game() only publishes game_status, so the game
    // start thread's wait() returns immediately and the launcher never shows.
    if (goemon64::android_autostart()) {
        __android_log_print(ANDROID_LOG_INFO, "MI64", "autostart: skipping launcher");
        recomp::start_game(supported_games[0].game_id);
    }
#endif

#if !defined(__ANDROID__)
    if (std::getenv("MI64_AUTOSTART")) {
        recomp::start_game(supported_games[0].game_id);
    }
#endif

    // Install the save observation hooks before recomp::start(), which reaches
    // ultramodern::init_saving() and spawns the saving thread that consumes
    // them.
    goemon64::init_save_rollback();

    recomp::start(
        project_version,
        {},
        rsp_callbacks,
        renderer_callbacks,
        audio_callbacks,
        input_callbacks,
        gfx_callbacks,
        thread_callbacks,
        error_handling_callbacks,
        threads_callbacks
    );

#if !defined(__ANDROID__)
    NFD_Quit();
#endif

    if (preloaded) {
        release_preload(preload_context);
    }

#ifdef _WIN32
    // End high resolution timing period.
    timeEndPeriod(1);
#endif

    // Saves have been written by now. End the process straight away: game threads parked in the scheduler are
    // never joined, and running global destructors (or, on Android, keeping the process alive) under them
    // caused crashes when closing the app.
    fflush(stdout);
    fflush(stderr);
    std::_Exit(EXIT_SUCCESS);
}
