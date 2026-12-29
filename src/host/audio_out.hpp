// SPDX-License-Identifier: GPL-2.0-or-later
// Cruis'n World Recomp — Native SDL2 Stereo 16-bit Audio Output
#pragma once
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <vector>

namespace cw_audio {

class AudioOutput {
    std::mutex mtx_;
    SDL_AudioDeviceID dev_ = 0;
    uint32_t rate_ = 22050;
    bool initialized_ = false;
    bool started_ = false;
    bool paused_ = false;
    bool headless_ = false;
    uint64_t packets_ = 0;
    uint64_t nonzero_samples_ = 0;
    uint64_t dropped_ = 0;
    int32_t peak_abs_ = 0;
    std::vector<int16_t> scratch_;
    FILE* wav_fp_ = nullptr;
    uint32_t wav_data_bytes_ = 0;

public:
    void set_headless(bool h) {
        std::lock_guard<std::mutex> lk(mtx_);
        headless_ = h;
    }

    bool open(uint32_t sample_rate) {
        std::lock_guard<std::mutex> lk(mtx_);
        if (sample_rate < 8000 || sample_rate > 96000) sample_rate = 22050;
        rate_ = sample_rate;
        if (headless_) return true;
        if (dev_) {
            SDL_CloseAudioDevice(dev_);
            dev_ = 0;
            started_ = false;
        }
        if (!initialized_) {
            if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
                if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
                    std::fprintf(stderr, "[Audio] SDL_InitSubSystem(AUDIO) failed: %s\n", SDL_GetError());
                    std::fflush(stderr);
                    return false;
                }
            }
            initialized_ = true;
        }

        SDL_AudioSpec want{}, got{};
        want.freq = static_cast<int>(rate_);
        want.format = AUDIO_S16LSB;
        want.channels = 2;
        want.samples = 512;
        dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
        if (!dev_) {
            std::fprintf(stderr, "[Audio] SDL_OpenAudioDevice(%u Hz) failed: %s\n", rate_, SDL_GetError());
            std::fflush(stderr);
            return false;
        }
        std::printf("[Audio] Opened SDL2 audio: driver=%s rate=%d Hz ch=%u samples=%u\n",
                    SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "unknown",
                    got.freq, (unsigned)got.channels, (unsigned)got.samples);
        std::fflush(stdout);
        return true;
    }

    // Read N64 big-endian stereo 16-bit PCM from N64Recomp 32-bit-swapped RDRAM and queue to SDL2
    void push_n64_rdram_pcm(const uint8_t* rdram, uint32_t phys, uint32_t nbytes) {
        std::lock_guard<std::mutex> lk(mtx_);
        if (!rdram || nbytes < 4 || (phys + nbytes) > 0x00800000u) return;
        uint32_t frames = nbytes / 4u;
        scratch_.resize(frames * 2u);

        uint64_t nz = 0;
        int32_t pk = 0;
        for (uint32_t i = 0; i < frames; ++i) {
            uint32_t w = *reinterpret_cast<const uint32_t*>(rdram + ((phys + i * 4u) & ~3u));
            int16_t l = static_cast<int16_t>((w >> 16) & 0xFFFFu);
            int16_t r = static_cast<int16_t>(w & 0xFFFFu);
            scratch_[i * 2u + 0u] = l;
            scratch_[i * 2u + 1u] = r;
            if (l != 0 || r != 0) ++nz;
            int32_t al = l < 0 ? -static_cast<int32_t>(l) : static_cast<int32_t>(l);
            int32_t ar = r < 0 ? -static_cast<int32_t>(r) : static_cast<int32_t>(r);
            if (al > pk) pk = al;
            if (ar > pk) pk = ar;
        }
        ++packets_;
        nonzero_samples_ += nz;
        if (pk > peak_abs_) peak_abs_ = pk;

        if (!wav_fp_) {
            if (const char* wp = std::getenv("CW_DUMP_WAV")) {
                if (wp[0]) {
                    wav_fp_ = std::fopen(wp, "wb");
                    if (wav_fp_) {
                        uint8_t hdr[44] = {};
                        std::fwrite(hdr, 1, 44, wav_fp_);
                    }
                }
            }
        }
        if (wav_fp_ && wav_data_bytes_ < 20u * 1024u * 1024u) {
            std::fwrite(scratch_.data(), 1, frames * 4u, wav_fp_);
            wav_data_bytes_ += frames * 4u;
        }

        if (packets_ == 1 || packets_ == 60 || packets_ == 300 || (packets_ % 1000) == 0) {
            std::printf("[Audio] packet #%llu frames=%u rate=%u Hz nonzero_total=%llu peak=%d\n",
                        (unsigned long long)packets_, frames, rate_,
                        (unsigned long long)nonzero_samples_, peak_abs_);
            std::fflush(stdout);
        }

        if (headless_ || !dev_) return;

        // Keep latency tight (~60-140ms max); drop excess if host stalls so audio never drifts behind
        const uint32_t bytes = frames * 4u;
        const uint32_t max_queue_bytes = std::max<uint32_t>(bytes * 8u, (rate_ * 4u) / 6u);
        const uint32_t cur_q = SDL_GetQueuedAudioSize(dev_);
        if (cur_q > max_queue_bytes) {
            ++dropped_;
            return;
        }

        if (SDL_QueueAudio(dev_, scratch_.data(), bytes) == 0) {
            const uint32_t prebuffer_bytes = bytes * 2u;
            if (!started_ && SDL_GetQueuedAudioSize(dev_) >= prebuffer_bytes) {
                started_ = true;
                if (!paused_) SDL_PauseAudioDevice(dev_, 0);
            }
        }
    }

    uint32_t queued_bytes() {
        std::lock_guard<std::mutex> lk(mtx_);
        if (!dev_ || headless_) return 0;
        return SDL_GetQueuedAudioSize(dev_);
    }

    uint32_t rate() const { return rate_; }
    uint64_t packets() { std::lock_guard<std::mutex> lk(mtx_); return packets_; }
    uint64_t nonzero_samples() { std::lock_guard<std::mutex> lk(mtx_); return nonzero_samples_; }

    void set_paused(bool p) {
        std::lock_guard<std::mutex> lk(mtx_);
        if (paused_ == p) return;
        paused_ = p;
        if (dev_ && started_) {
            SDL_PauseAudioDevice(dev_, paused_ ? 1 : 0);
        }
    }

    void close() {
        std::lock_guard<std::mutex> lk(mtx_);
        std::printf("[Audio Summary] packets=%llu nonzero_frames=%llu peak_abs=%d dropped=%llu rate=%u Hz\n",
                    (unsigned long long)packets_, (unsigned long long)nonzero_samples_,
                    peak_abs_, (unsigned long long)dropped_, rate_);
        std::fflush(stdout);
        if (wav_fp_) {
            uint32_t riff_sz = 36u + wav_data_bytes_;
            uint32_t byte_rate = rate_ * 4u;
            uint16_t block_align = 4u, bits = 16u, fmt = 1u, ch = 2u;
            uint32_t fmt_sz = 16u;
            std::fseek(wav_fp_, 0, SEEK_SET);
            std::fwrite("RIFF", 1, 4, wav_fp_); std::fwrite(&riff_sz, 4, 1, wav_fp_);
            std::fwrite("WAVEfmt ", 1, 8, wav_fp_); std::fwrite(&fmt_sz, 4, 1, wav_fp_);
            std::fwrite(&fmt, 2, 1, wav_fp_); std::fwrite(&ch, 2, 1, wav_fp_);
            std::fwrite(&rate_, 4, 1, wav_fp_); std::fwrite(&byte_rate, 4, 1, wav_fp_);
            std::fwrite(&block_align, 2, 1, wav_fp_); std::fwrite(&bits, 2, 1, wav_fp_);
            std::fwrite("data", 1, 4, wav_fp_); std::fwrite(&wav_data_bytes_, 4, 1, wav_fp_);
            std::fclose(wav_fp_);
            wav_fp_ = nullptr;
        }
        if (dev_) {
            SDL_CloseAudioDevice(dev_);
            dev_ = 0;
        }
        if (initialized_) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            initialized_ = false;
        }
        started_ = false;
    }
};

inline AudioOutput& output() {
    static AudioOutput* inst = new AudioOutput();
    return *inst;
}

}  // namespace cw_audio
