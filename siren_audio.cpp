// SirenMod - Optional lightweight WinMM emergency siren synthesizer (fallback only).
#include "siren_audio.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <atomic>
#include <cmath>
#include <cstdint>

namespace sm::audio {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr int kSampleRate = 22050;
constexpr int kBufSamples = 1024;
constexpr int kNumBufs = 3;

std::atomic<bool> g_running{false};
std::atomic<bool> g_active{false};
std::atomic<int>  g_tone{0};
std::atomic<float> g_volume{0.20f};
HANDLE g_thread = nullptr;

DWORD WINAPI audioThreadProc(LPVOID) {
    HWAVEOUT hwo = nullptr;
    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = kSampleRate;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = wfx.nChannels * (wfx.wBitsPerSample / 8);
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    int16_t buffers[kNumBufs][kBufSamples] = {};
    WAVEHDR headers[kNumBufs] = {};
    bool deviceOpen = false;
    double phase = 0.0;
    double lfoPhase = 0.0;
    float env = 0.0f;

    auto closeDevice = [&]() {
        if (!deviceOpen) return;
        waveOutReset(hwo);
        for (int i = 0; i < kNumBufs; ++i) {
            if (headers[i].dwFlags & WHDR_PREPARED) {
                waveOutUnprepareHeader(hwo, &headers[i], sizeof(WAVEHDR));
            }
        }
        waveOutClose(hwo);
        hwo = nullptr;
        deviceOpen = false;
        env = 0.0f;
    };

    auto openDevice = [&]() -> bool {
        if (deviceOpen) return true;
        if (waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            hwo = nullptr;
            return false;
        }
        for (int i = 0; i < kNumBufs; ++i) {
            headers[i] = WAVEHDR{};
            headers[i].lpData = reinterpret_cast<LPSTR>(buffers[i]);
            headers[i].dwBufferLength = sizeof(buffers[i]);
            waveOutPrepareHeader(hwo, &headers[i], sizeof(WAVEHDR));
        }
        deviceOpen = true;
        phase = 0.0;
        lfoPhase = 0.0;
        env = 0.0f;
        return true;
    };

    int nextIdx = 0;
    while (g_running.load(std::memory_order_acquire)) {
        const bool want = g_active.load(std::memory_order_relaxed);
        if (!want && env < 0.001f) {
            closeDevice();
            Sleep(35);
            continue;
        }
        if (!openDevice()) {
            Sleep(150);
            continue;
        }

        WAVEHDR& hdr = headers[nextIdx];
        if ((hdr.dwFlags & WHDR_INQUEUE) != 0) {
            Sleep(12);
            continue;
        }

        const int tone = g_tone.load(std::memory_order_relaxed);
        const float targetVol = want ? g_volume.load(std::memory_order_relaxed) : 0.0f;
        int16_t* out = buffers[nextIdx];
        for (int i = 0; i < kBufSamples; ++i) {
            env += (targetVol - env) * 0.008f;
            float s = nextSample(phase, lfoPhase, tone, static_cast<double>(kSampleRate)) * env;
            if (s > 0.98f) s = 0.98f;
            if (s < -0.98f) s = -0.98f;
            out[i] = static_cast<int16_t>(s * 32767.0f);
        }
        hdr.dwBufferLength = sizeof(buffers[nextIdx]);
        waveOutWrite(hwo, &hdr, sizeof(WAVEHDR));
        nextIdx = (nextIdx + 1) % kNumBufs;
    }

    closeDevice();
    return 0;
}

}  // namespace

float nextSample(double& phase, double& lfoPhase, int tone, double sampleRate) {
    double lfoHz = 0.24;     // Wail (~4.2s cycle)
    double minHz = 650.0;
    double maxHz = 1500.0;
    if (tone == static_cast<int>(SynthTone::Yelp)) {
        lfoHz = 3.2;         // Yelp (~3.2 cycles/s)
        minHz = 680.0;
        maxHz = 1580.0;
    } else if (tone == static_cast<int>(SynthTone::Phaser)) {
        lfoHz = 11.5;        // Phaser / Piercer
        minHz = 720.0;
        maxHz = 1650.0;
    }

    lfoPhase += lfoHz / sampleRate;
    if (lfoPhase >= 1.0) lfoPhase -= std::floor(lfoPhase);

    // Smooth triangle-ish sweep sounds authentic and natural
    const double tri = (lfoPhase < 0.5) ? (lfoPhase * 2.0) : (2.0 - lfoPhase * 2.0);
    const double shaped = 0.5 - 0.5 * std::cos(tri * kPi);
    const double freq = minHz + (maxHz - minHz) * shaped;

    phase += kTwoPi * freq / sampleRate;
    if (phase >= kTwoPi) phase -= std::floor(phase / kTwoPi) * kTwoPi;

    // Slight odd-harmonic grit so it cuts through like a real emergency horn speaker
    const double s1 = std::sin(phase);
    const double s3 = std::sin(phase * 3.0) * 0.14;
    const double s5 = std::sin(phase * 5.0) * 0.05;
    float out = static_cast<float>((s1 + s3 + s5) / 1.19);
    if (!(out == out)) out = 0.0f; // NaN guard
    if (out > 1.0f) out = 1.0f;
    if (out < -1.0f) out = -1.0f;
    return out;
}

void start() {
    if (g_running.exchange(true)) return;
    g_thread = CreateThread(nullptr, 0, audioThreadProc, nullptr, 0, nullptr);
    if (!g_thread) {
        g_running.store(false);
    }
}

void stop() {
    g_active.store(false, std::memory_order_relaxed);
    if (!g_running.exchange(false)) return;
    if (g_thread) {
        WaitForSingleObject(g_thread, 800);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
}

void setState(bool active, int tone, float volume) {
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 0.8f) volume = 0.8f;
    g_tone.store(tone, std::memory_order_relaxed);
    g_volume.store(volume, std::memory_order_relaxed);
    g_active.store(active, std::memory_order_relaxed);
}

}  // namespace sm::audio
