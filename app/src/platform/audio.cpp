#include "audio.h"

#include "crypto.hpp"
#include "miniaudio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <vector>

namespace platform::audio {
namespace {

constexpr int kRate = 48000;
constexpr float kTwoPi = 6.28318530718f;

using Buffer = std::vector<float>;

// ------------------------------------------------------------------ synthesis
// Deterministic noise from the same ChaCha20 core the dice use (no libc rand()).
class Noise {
public:
    Noise() : rng_(dice::Blake2s::hash("dice-sfx", 8)) {}
    float next() { return float(rng_.next_u32()) / 2147483648.f - 1.f; }

private:
    dice::ChaChaRng rng_;
};

Buffer make(float seconds) { return Buffer(size_t(seconds * kRate), 0.f); }

void normalize(Buffer& b, float peak) {
    float m = 0;
    for (float v : b) m = std::max(m, std::fabs(v));
    if (m > 0)
        for (float& v : b) v *= peak / m;
}

// Two-pole resonator: rings at `freq` with bandwidth `bw` when excited.
void resonate(Buffer& b, float freq, float bw) {
    const float r = std::exp(-float(M_PI) * bw / kRate);
    const float c = 2 * r * std::cos(kTwoPi * freq / kRate);
    float y1 = 0, y2 = 0;
    for (float& x : b) {
        const float y = x + c * y1 - r * r * y2;
        y2 = y1;
        y1 = y;
        x = y;
    }
}

Buffer tick(Noise& n) {  // key click: a tiny high-passed noise blip
    Buffer b = make(0.006f);
    float prev = 0;
    for (size_t i = 0; i < b.size(); ++i) {
        const float x = n.next() * std::exp(-float(i) / (0.0008f * kRate));
        b[i] = x - prev;
        prev = x;
    }
    normalize(b, 0.30f);
    return b;
}

Buffer rattle(Noise& n, float freq, float bw, float decay_s) {  // one die clicking against another
    Buffer b = make(0.035f);
    for (size_t i = 0; i < b.size(); ++i) b[i] = n.next() * std::exp(-float(i) / (decay_s * kRate));
    resonate(b, freq, bw);
    normalize(b, 0.45f);
    return b;
}

Buffer land(Noise& n, float pitch) {  // a die settling on a wooden table
    Buffer body = make(0.18f), knock = make(0.18f);
    float phase = 0;
    for (size_t i = 0; i < body.size(); ++i) {
        const float t = float(i) / kRate;
        const float f = pitch * (95 + 70 * std::exp(-t / 0.03f));  // pitch drops as it settles
        phase += kTwoPi * f / kRate;
        body[i] = std::sin(phase) * std::exp(-t / 0.045f);
        knock[i] = t < 0.004f ? n.next() * (1 - t / 0.004f) : 0.f;
    }
    resonate(knock, 650 * pitch, 220);
    normalize(knock, 0.6f);
    for (size_t i = 0; i < body.size(); ++i) body[i] = 0.8f * body[i] + knock[i];
    normalize(body, 0.8f);
    return body;
}

Buffer chime_notes(const std::vector<std::pair<float, float>>& notes, float seconds, float decay, bool soft) {
    Buffer b = make(seconds);
    for (const auto& [start, freq] : notes) {
        for (size_t i = size_t(start * kRate); i < b.size(); ++i) {
            const float t = float(i) / kRate - start;
            const float env = std::min(1.f, t / 0.003f) * std::exp(-t / decay);
            const float vib = soft ? 1 + 0.01f * std::sin(kTwoPi * 5 * t) : 1;
            const float p = kTwoPi * freq * vib * t;
            b[i] += env * (soft ? std::sin(p) + std::sin(3 * p) / 9 + std::sin(5 * p) / 25  // mellow, triangle-ish
                                : std::sin(p) + 0.3f * std::sin(2 * p));                   // bright
        }
    }
    normalize(b, 0.55f);
    return b;
}

// ------------------------------------------------------------------ mixer
struct Voice {
    const Buffer* buf = nullptr;
    double pos = 0;    // fractional read position, so sounds can play faster/slower (pitch)
    double step = 1;
    float gain = 1;
    size_t delay = 0;  // frames of silence before the sound starts
};

struct State {
    ma_context context{};
    ma_device device{};
    bool ok = false;
    std::mutex mu;
    std::array<Voice, 32> voices{};
    std::atomic<bool> muted{false};
    Buffer tick, nat20, nat1;
    std::array<Buffer, 10> rattles;  // varied resonances so repeated clicks don't sound identical
    std::array<Buffer, 3> lands;  // slightly different pitches, so a cascade doesn't sound cloned
    unsigned next_rattle = 0, next_land = 0;
};

State& state() {
    static State s;
    return s;
}

void callback(ma_device* dev, void* out, const void*, ma_uint32 frames) {
    auto* o = static_cast<float*>(out);
    std::fill(o, o + frames, 0.f);
    auto& s = *static_cast<State*>(dev->pUserData);
    std::unique_lock<std::mutex> lk(s.mu, std::try_to_lock);  // never block the audio thread
    if (!lk) return;
    for (auto& v : s.voices) {
        if (!v.buf) continue;
        const size_t skip = std::min<size_t>(frames, v.delay);
        v.delay -= skip;
        const auto& b = *v.buf;
        const double last = double(b.size() - 1);
        for (size_t i = skip; i < frames && v.pos < last; ++i) {
            const size_t k = size_t(v.pos);
            const float f = float(v.pos - double(k));
            o[i] += (b[k] + (b[k + 1] - b[k]) * f) * v.gain;  // linear interpolation
            v.pos += v.step;
        }
        if (v.pos >= last) v.buf = nullptr;
    }
    for (ma_uint32 i = 0; i < frames; ++i) o[i] = std::tanh(o[i]);  // soft limit when sounds overlap
}

}  // namespace

bool init() {
    auto& s = state();
    if (s.ok) return true;
    Noise n;
    s.tick = tick(n);
    for (auto& r : s.rattles) {  // random (but fixed) resonance, sharpness and length per variant
        const float u1 = (n.next() + 1) / 2, u2 = (n.next() + 1) / 2, u3 = (n.next() + 1) / 2;
        r = rattle(n, 1700 + 2000 * u1, 300 + 500 * u2, 0.0007f + 0.0014f * u3);
    }
    const float pitches[3] = {1.f, 1.12f, 0.9f};
    for (int i = 0; i < 3; ++i) s.lands[i] = land(n, pitches[i]);
    s.nat20 = chime_notes({{0.f, 1046.5f}, {0.08f, 1318.5f}, {0.16f, 1568.f}, {0.24f, 2093.f}}, 0.7f, 0.16f, false);
    s.nat1 = chime_notes({{0.f, 233.f}, {0.22f, 175.f}}, 0.75f, 0.22f, true);

#if defined(__linux__)
    // The CardputerZero runs PipeWire with its PulseAudio server; plain ALSA is the fallback.
    ma_backend backends[] = {ma_backend_pulseaudio, ma_backend_alsa};
    if (ma_context_init(backends, 2, nullptr, &s.context) != MA_SUCCESS) return false;
#else
    if (ma_context_init(nullptr, 0, nullptr, &s.context) != MA_SUCCESS) return false;
#endif
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 1;
    cfg.sampleRate = kRate;
    cfg.periodSizeInMilliseconds = 10;  // low latency so clicks line up with the numbers
    cfg.dataCallback = callback;
    cfg.pUserData = &s;
    if (ma_device_init(&s.context, &cfg, &s.device) != MA_SUCCESS) {
        ma_context_uninit(&s.context);
        return false;
    }
    if (ma_device_start(&s.device) != MA_SUCCESS) {
        ma_device_uninit(&s.device);
        ma_context_uninit(&s.context);
        return false;
    }
    s.ok = true;
    return true;
}

void shutdown() {
    auto& s = state();
    if (!s.ok) return;
    ma_device_uninit(&s.device);
    ma_context_uninit(&s.context);
    s.ok = false;
}

void play(Sound sound, float gain, int delay_ms, float rate) {
    auto& s = state();
    if (!s.ok || s.muted.load()) return;
    const Buffer* b = nullptr;
    switch (sound) {
        case Sound::Tick: b = &s.tick; break;
        case Sound::Rattle: b = &s.rattles[s.next_rattle++ % s.rattles.size()]; break;
        case Sound::Land: b = &s.lands[s.next_land++ % s.lands.size()]; break;
        case Sound::Nat20: b = &s.nat20; break;
        case Sound::Nat1: b = &s.nat1; break;
    }
    std::lock_guard<std::mutex> lk(s.mu);
    Voice* slot = &s.voices[0];
    for (auto& v : s.voices) {  // a free voice, else steal the one closest to finishing
        if (!v.buf) {
            slot = &v;
            break;
        }
        if (slot->buf && v.buf->size() - v.pos < slot->buf->size() - slot->pos) slot = &v;
    }
    *slot = {b, 0.0, double(std::clamp(rate, 0.25f, 4.f)), std::clamp(gain, 0.f, 1.f),
             size_t(std::max(0, delay_ms)) * kRate / 1000};
}

void set_muted(bool m) {
    auto& s = state();
    s.muted = m;
    if (m) {
        std::lock_guard<std::mutex> lk(s.mu);
        for (auto& v : s.voices) v.buf = nullptr;
    }
}

bool muted() { return state().muted.load(); }

}  // namespace platform::audio
