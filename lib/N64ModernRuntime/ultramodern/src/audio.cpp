#include <cstdlib>
#include <cstdio>
#include <algorithm>
#include "ultramodern/ultra64.h"
#include "ultramodern/ultramodern.hpp"
#include <cassert>

static uint32_t sample_rate = 48000;

static ultramodern::audio_callbacks_t audio_callbacks;

void ultramodern::set_audio_callbacks(const ultramodern::audio_callbacks_t& callbacks) {
    audio_callbacks = callbacks;
}

void ultramodern::init_audio() {
    // Pick an initial dummy sample rate; this will be set by the game later to the true sample rate.
    set_audio_frequency(48000);
}

void ultramodern::set_audio_frequency(uint32_t freq) {
    if (audio_callbacks.set_frequency) {
        audio_callbacks.set_frequency(freq);
    }
    sample_rate = freq;
}

// MI64: size of the last buffer the game handed to the audio interface (see get_remaining_audio_bytes)
static uint32_t last_buffer_bytes = 0;

void ultramodern::queue_audio_buffer(RDRAM_ARG PTR(int16_t) audio_data_, uint32_t byte_count) {
    // The console's AI length register only holds bits 17..3 of the length, so a length the game computes
    // as negative (it happens when audio timing hiccups) is cut down the same way here instead of asking
    // the host for gigabytes of audio buffer (that threw std::bad_alloc and ended the game).
    byte_count &= 0x3FFF8;
    // Never read audio from outside the 8 MB of console RAM.
    uint32_t phys = (uint32_t)audio_data_ & 0x1FFFFFFF;
    if (phys >= 0x800000 || phys + byte_count > 0x800000) return;
    if (byte_count) last_buffer_bytes = byte_count;
    static int log = -1; static uint32_t n = 0, lo = ~0u, hi = 0;
    if (log < 0) log = getenv("MI64_AUDIO_LOG") != nullptr;
    if (log) { n++; lo = std::min(lo, byte_count); hi = std::max(hi, byte_count);
        if (n % 600 == 0) { fprintf(stderr, "[audio] %u buffers, bytes %u..%u, last remaining %u\n", n, lo, hi, ultramodern::get_remaining_audio_bytes()); lo = ~0u; hi = 0; } }

    // Calculate the number of samples from the number of bytes.
    uint32_t sample_count = byte_count / sizeof(int16_t);

    // Queue the swapped audio data.
    if (sample_count > 0 && audio_callbacks.queue_samples) {
        audio_callbacks.queue_samples(TO_PTR(int16_t, audio_data_), sample_count);
    }
}

// For SDL2
//uint32_t buffer_offset_frames = 1;
// For Godot
float buffer_offset_frames = 0.5f;

// If there's ever any audio popping, check here first. Some games are very sensitive to
// the remaining sample count and reporting a number that's too high here can lead to issues.
// Reporting a number that's too low can lead to audio lag in some games.
uint32_t ultramodern::get_remaining_audio_bytes() {
    // Get the number of remaining buffered audio bytes.
    uint32_t buffered_byte_count;
    if (audio_callbacks.get_frames_remaining != nullptr) {
        buffered_byte_count = audio_callbacks.get_frames_remaining() * 2 * sizeof(int16_t);
    }
    else {
        buffered_byte_count = 100;
    }
    // Adjust the reported count to be some number of refreshes in the future, which helps ensure that
    // there are enough samples even if the audio thread experiences a small amount of lag. This prevents
    // audio popping on games that use the buffered audio byte count to determine how many samples
    // to generate.
    uint32_t samples_per_vi = (sample_rate / 60);
    if (buffered_byte_count > static_cast<uint32_t>(buffer_offset_frames * sizeof(int16_t) * samples_per_vi)) {
        buffered_byte_count -= static_cast<uint32_t>(buffer_offset_frames * sizeof(int16_t) * samples_per_vi);
    }
    else {
        buffered_byte_count = 0;
    }
    // MI64: on the console this register only counts what's left of the buffer playing now, so it is never more
    // than one buffer. Reporting the host's whole backlog (it grows when the host falls behind) makes Mission:
    // Impossible's audio code compute a negative frame size, which corrupts its audio buffers and crashed the game.
    if (last_buffer_bytes && buffered_byte_count > last_buffer_bytes) buffered_byte_count = last_buffer_bytes;
    return buffered_byte_count;
}
