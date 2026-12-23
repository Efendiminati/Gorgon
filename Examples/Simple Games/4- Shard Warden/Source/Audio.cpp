#include "Audio.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace ShardWarden {

using Gorgon::Containers::Wave;

namespace {
const float PI_F = 3.14159265358979f;
const unsigned RATE = 44100;

// Builds a mono wave from a generator f(t01, seconds) -> sample.
Wave Make(float dur, const std::function<float(float, float)> &f) {
    unsigned n = unsigned(dur * RATE);
    Wave w(n, RATE, {Gorgon::Audio::Channel::Mono});
    for(unsigned i = 0; i < n; ++i) {
        float t = float(i) / n, sec = float(i) / RATE;
        w(i, 0) = std::clamp(f(t, sec), -1.f, 1.f);
    }
    return w;
}

struct Noise {
    unsigned s = 0x9e3779b9u;
    float operator()() {
        s = s * 1664525u + 1013904223u;
        return float(int(s >> 16) - 32768) / 32768.f;
    }
};

// Frequency sweep with optional noise mix and square-ish timbre.
Wave Sweep(float dur, float f0, float f1, float amp, float noise = 0.f, bool square = false, float decayPow = 2.f) {
    float phase = 0.f;
    Noise nz;
    return Make(dur, [=](float t, float) mutable {
        float f = f0 + (f1 - f0) * t;
        phase += 2.f * PI_F * f / RATE;
        float s = std::sin(phase);
        if(square) s = s > 0.f ? 0.6f : -0.6f;
        if(noise > 0.f) s = s * (1.f - noise) + nz() * noise;
        float env = std::pow(1.f - t, decayPow) * std::min(1.f, t * 60.f);
        return s * env * amp;
    });
}

// Inharmonic metal hit (sum of partials, fast decay).
Wave Clang(float dur, float base, float amp) {
    Noise nz;
    return Make(dur, [=](float t, float sec) mutable {
        float s = 0.5f * std::sin(2 * PI_F * base * sec) + 0.3f * std::sin(2 * PI_F * base * 1.51f * sec) +
                  0.2f * std::sin(2 * PI_F * base * 2.76f * sec) + 0.15f * nz() * (1.f - t);
        return s * std::exp(-t * 7.f) * amp;
    });
}

// Glass shatter: a cloud of short, random high pings over noise.
Wave Glass(float dur, float amp) {
    Noise nz;
    const int pings = 14;
    float start[pings], freq[pings];
    for(int i = 0; i < pings; ++i) {
        start[i] = std::fabs(nz()) * 0.6f;
        freq[i] = 1800.f + std::fabs(nz()) * 3200.f;
    }
    return Make(dur, [=](float t, float sec) mutable {
        float s = nz() * 0.35f * std::exp(-t * 12.f);
        for(int i = 0; i < pings; ++i) {
            float lt = t - start[i];
            if(lt < 0.f) continue;
            s += 0.25f * std::sin(2 * PI_F * freq[i] * sec) * std::exp(-lt * 40.f);
        }
        return s * amp;
    });
}

Wave Chime(const std::vector<float> &notes, float noteDur, float amp) {
    float dur = noteDur * notes.size();
    return Make(dur, [=](float t, float sec) {
        size_t idx = std::min(notes.size() - 1, size_t(t * notes.size()));
        float lt = t * notes.size() - idx;
        float f = notes[idx];
        float env = std::min(1.f, lt * 20.f) * std::exp(-lt * 3.f);
        return (0.7f * std::sin(2 * PI_F * f * sec) + 0.3f * std::sin(4 * PI_F * f * sec)) * env * amp;
    });
}

// Looping 32-step tune, A minor pentatonic (MIDI numbers).
const int MELODY[] = {69, 67, 64, 62,  64, 67, 69, 72,  69, 67, 64, 67,  62, 60, 62, 64,
                      69, 72, 74, 72,  69, 67, 64, 62,  60, 62, 64, 67,  64, 62, 60, 57};
const int BASS[] = {45, 41, 43, 45, 45, 48, 43, 40}; // one per 4-step bar
const int MELODY_LEN = int(sizeof(MELODY) / sizeof(MELODY[0]));

float MidiHz(int m) { return 440.f * std::pow(2.f, (m - 69) / 12.f); }

// Soft pluck: fundamental + octave, quick attack, exponential decay.
Wave Pluck(float hz, float dur, float amp, bool bass) {
    return Make(dur, [=](float t, float sec) {
        float s = 0.75f * std::sin(2 * PI_F * hz * sec) + (bass ? 0.35f : 0.2f) * std::sin(4 * PI_F * hz * sec) +
                  (bass ? 0.f : 0.08f * std::sin(6 * PI_F * hz * sec));
        float env = std::min(1.f, t * dur * 400.f) * std::exp(-t * (bass ? 3.5f : 5.f));
        return s * env * amp;
    });
}

// Piano: decaying stretched harmonics + a little hammer noise.
Wave Piano(float hz, float dur, float amp) {
    Noise nz;
    return Make(dur, [=](float t, float sec) mutable {
        float s = 0.f;
        for(int h = 1; h <= 6; ++h) {
            float stretch = 1.f + 0.0004f * h * h;
            s += std::pow(float(h), -1.2f) * std::sin(2 * PI_F * hz * h * stretch * sec) * std::exp(-sec * (1.5f + h * 0.8f));
        }
        s += nz() * 0.06f * std::exp(-sec * 220.f);
        return s * std::min(1.f, sec * 330.f) * (1.f - t) * amp;
    });
}

// Treble bell (glockenspiel-ish): bright, short.
Wave Bell(float hz, float dur, float amp) {
    return Make(dur, [=](float, float sec) {
        float s = std::sin(2 * PI_F * hz * sec) + 0.35f * std::sin(2 * PI_F * hz * 2.76f * sec) * std::exp(-sec * 12.f);
        return s * std::exp(-sec * 4.f) * std::min(1.f, sec * 500.f) * amp;
    });
}

float KickAt(float sec) {
    float f = 45.f + 100.f * std::exp(-sec * 30.f);
    float ph = 2 * PI_F * (45.f * sec + 100.f * (1.f - std::exp(-sec * 30.f)) / 30.f);
    (void)f;
    return std::sin(ph) * std::exp(-sec * 9.f);
}

float SnareAt(float sec, Noise &nz) {
    return (nz() * 0.75f * std::exp(-sec * 18.f) + 0.5f * std::sin(2 * PI_F * 190.f * sec) * std::exp(-sec * 30.f));
}

// --- Alert-mode harmony (A minor: Am - F - C - G), one chord per bar ---
// E minor: Em - C - G - D (original voicings), one chord per bar.
const int ALERT_PAD[4][4]  = {{52, 55, 59, 64}, {52, 55, 60, 64}, {50, 55, 59, 62}, {50, 54, 57, 62}};
const int ALERT_ROOT[4]    = {28, 36, 31, 26}; // sub-bass: E1 C2 G1 D1, held the whole bar
const int ALERT_ARP[4][8]  = {{64, 67, 71, 76, 71, 67, 64, 59},
                              {60, 64, 67, 72, 67, 64, 60, 55},
                              {62, 67, 71, 74, 71, 67, 62, 59},
                              {62, 66, 69, 74, 69, 66, 62, 57}};
// Glitter arp: 16th notes over the chord, two octaves up (index into chord tones, +12 per 4).
const int GLITTER[16]      = {0, 2, 4, 3, 1, 4, 6, 5, 2, 4, 7, 6, 4, 3, 5, 1};
// Syncopated chord stabs (16th positions) and their lengths in 16ths.
const int STAB_POS[5]      = {0, 3, 6, 10, 13};
const int STAB_LEN[5]      = {2, 2, 3, 2, 3};

// Small Schroeder/Freeverb-style reverb (4 damped combs + 2 allpasses), applied offline.
std::vector<float> ReverbVec(const std::vector<float> &x, float wet) {
    const size_t n = x.size();
    std::vector<float> out(n, 0.f);
    const int combD[4] = {1557, 1617, 1491, 1422};
    for(int c = 0; c < 4; ++c) {
        std::vector<float> buf(combD[c], 0.f);
        float lp = 0.f;
        size_t idx = 0;
        for(size_t i = 0; i < n; ++i) {
            float y = buf[idx];
            lp = y * 0.75f + lp * 0.25f;
            buf[idx] = x[i] + lp * 0.82f;
            idx = (idx + 1) % buf.size();
            out[i] += y * 0.25f;
        }
    }
    const int apD[2] = {556, 225};
    for(int a = 0; a < 2; ++a) {
        std::vector<float> buf(apD[a], 0.f);
        size_t idx = 0;
        for(size_t i = 0; i < n; ++i) {
            float b = buf[idx];
            float y = b - 0.5f * out[i];
            buf[idx] = out[i] + 0.5f * y;
            idx = (idx + 1) % buf.size();
            out[i] = y;
        }
    }
    std::vector<float> res(n);
    for(size_t i = 0; i < n; ++i) res[i] = x[i] + out[i] * wet;
    return res;
}

// Adds a reverb tail to a one-shot.
Wave WithReverb(const Wave &dry, float tailSec, float wet) {
    std::vector<float> x(dry.GetSize() + unsigned(tailSec * RATE), 0.f);
    for(unsigned long i = 0; i < dry.GetSize(); ++i) x[i] = dry(i, 0);
    auto y = ReverbVec(x, wet);
    float peak = 0.001f;
    for(float v : y) peak = std::max(peak, std::fabs(v));
    float g = peak > 0.95f ? 0.95f / peak : 1.f;
    Wave w(y.size(), RATE, {Gorgon::Audio::Channel::Mono});
    for(size_t i = 0; i < y.size(); ++i) w(i, 0) = y[i] * g;
    return w;
}

// Melancholic breakcore loop: 4 bars of chopped breaks (rolls + stutters), a sub-bass
// that ducks under every kick, and reverb-washed pad chords. Rendered circularly so the
// loop point is seamless.
Wave BreakBeat(float bpm) {
    const float six = 60.f / bpm / 4.f;               // one 16th note in seconds
    const int bars = 4;
    const size_t n = size_t(six * 16 * bars * RATE);
    std::vector<float> drums(n, 0.f), sub(n, 0.f), pad(n, 0.f);
    Noise nz;

    struct Hit { float pos; int type; float vel; };   // type 0 kick, 1 snare, 2 hat, 3 open hat
    std::vector<Hit> hits;
    for(int b = 0; b < bars; ++b) {
        float o = b * 16.f;
        auto add = [&](float p, int t, float v) { hits.push_back({o + p, t, v}); };
        bool roll = (b == 3);
        for(int h = 0; h < 16; ++h)                    // 16th hats with ghosts (not over the roll)
            if(!(roll && h >= 8)) add(float(h), h == 14 ? 3 : 2, h % 4 == 0 ? 0.9f : (h % 2 == 0 ? 0.6f : 0.28f));
        switch(b) {
        case 0:
            add(0, 0, 1); add(10, 0, 1); add(4, 1, 1); add(12, 1, 1);
            add(7, 1, .3f); add(9, 1, .25f); add(15, 1, .3f);
            break;
        case 1:
            add(0, 0, 1); add(2, 0, .8f); add(10, 0, 1); add(11, 0, .8f);
            add(4, 1, 1); add(12, 1, 1); add(14, 1, .6f); add(7, 1, .3f);
            break;
        case 2:                                         // chopped stutter on beat 4
            add(0, 0, 1); add(10, 0, 1); add(4, 1, 1); add(9, 1, .3f);
            for(float p = 12.f; p < 14.f; p += 0.5f) add(p, 1, 0.55f + (p - 12.f) * 0.2f);
            add(14, 0, 1); add(15, 1, .5f);
            break;
        case 3:                                         // snare roll into the loop point
            add(0, 0, 1); add(6, 0, .9f); add(4, 1, 1);
            for(float p = 8.f; p < 16.f; p += 0.5f) add(p, 1, 0.25f + (p - 8.f) / 8.f * 0.75f);
            break;
        }
    }
    std::vector<float> kickTimes;
    for(auto &h : hits) {
        size_t off = size_t(h.pos * six * RATE);
        if(h.type == 0) kickTimes.push_back(h.pos * six);
        float prev = 0.f;
        for(size_t i = 0; i < size_t(0.4f * RATE); ++i) {
            float sec = float(i) / RATE, v = 0.f;
            switch(h.type) {
            case 0: v = 0.95f * KickAt(sec); break;
            case 1: v = 0.8f * SnareAt(sec, nz); break;
            default: {
                float x = nz();
                v = 0.2f * (x - prev) * std::exp(-sec * (h.type == 3 ? 16.f : 75.f));
                prev = x;
            }
            }
            drums[(off + i) % n] += v * h.vel;
        }
    }
    // Sub-bass + pads per bar
    const float barSec = six * 16;
    const float lpA = std::exp(-2.f * PI_F * 1400.f / RATE);
    for(int b = 0; b < bars; ++b) {
        size_t off = size_t(b * barSec * RATE);
        float rootHz = MidiHz(ALERT_ROOT[b]);
        float lp = 0.f;
        for(size_t i = 0; i < size_t(barSec * RATE); ++i) {
            float sec = float(i) / RATE, gt = (off + i) / float(RATE);
            float sinceKick = 10.f;
            for(float k : kickTimes) if(k <= gt) sinceKick = std::min(sinceKick, gt - k);
            float duck = 1.f - 0.75f * std::exp(-sinceKick * 9.f);
            float edge = std::min(1.f, sec * 40.f) * std::min(1.f, (barSec - sec) * 40.f);
            sub[off + i] = std::tanh(1.6f * std::sin(2 * PI_F * rootHz * sec)) * duck * edge;

            float p = 0.f;
            for(int v = 0; v < 4; ++v) {
                float hz = MidiHz(ALERT_PAD[b][v]);
                for(int h = 1; h <= 5; ++h)
                    p += (std::sin(2 * PI_F * hz * h * sec) + std::sin(2 * PI_F * hz * 1.006f * h * sec)) / h;
            }
            lp = p * (1.f - lpA) + lp * lpA;
            float env = std::min(1.f, sec / 0.25f) * std::min(1.f, (barSec - sec) / 0.15f);
            pad[off + i] = lp * env * 0.08f;
        }
        // Glitter: fast bright plucks, 16ths, high up.
        for(int st = 0; st < 16; ++st) {
            int idx = GLITTER[st];
            float hz = MidiHz(ALERT_PAD[b][idx % 4] + 24 + 12 * (idx / 4));
            size_t so = off + size_t(st * six * RATE);
            for(size_t i = 0; i < size_t(0.25f * RATE) && so + i < n; ++i) {
                float sec = float(i) / RATE;
                float v = (std::sin(2 * PI_F * hz * sec) + 0.3f * std::sin(4 * PI_F * hz * sec)) *
                          std::exp(-sec * 16.f) * std::min(1.f, sec * 800.f);
                pad[so + i] += v * (st % 4 == 0 ? 0.16f : 0.11f);
            }
        }
        // Piano stabs: the chord, an octave up, on syncopated pushes.
        for(int k = 0; k < 5; ++k) {
            size_t so = off + size_t(STAB_POS[k] * six * RATE);
            float len = STAB_LEN[k] * six;
            for(size_t i = 0; i < size_t((len + 0.25f) * RATE) && so + i < n; ++i) {
                float sec = float(i) / RATE, v = 0.f;
                for(int c = 0; c < 4; ++c) {
                    float hz = MidiHz(ALERT_PAD[b][c] + 12);
                    for(int h = 1; h <= 4; ++h) v += std::sin(2 * PI_F * hz * h * sec) * std::exp(-sec * (3.f + 2.f * h)) / (h * h);
                }
                float gate = sec < len ? 1.f : std::exp(-(sec - len) * 20.f);
                pad[so + i] += v * gate * std::min(1.f, sec * 400.f) * 0.09f;
            }
        }
    }
    // Reverb on the pad layer, folding the tail back to the start for a seamless loop.
    {
        std::vector<float> ext(pad);
        ext.resize(n + size_t(1.5f * RATE), 0.f);
        auto wetPad = ReverbVec(ext, 0.9f);
        for(size_t i = 0; i < n; ++i) pad[i] = wetPad[i];
        for(size_t i = n; i < wetPad.size(); ++i) pad[i - n] += wetPad[i]; // tail wraps to loop start
    }
    Wave w(n, RATE, {Gorgon::Audio::Channel::Mono});
    float peak = 0.001f;
    std::vector<float> mix(n);
    for(size_t i = 0; i < n; ++i) {
        mix[i] = drums[i] + 0.5f * sub[i] + 0.45f * pad[i];
        peak = std::max(peak, std::fabs(mix[i]));
    }
    for(size_t i = 0; i < n; ++i) w(i, 0) = mix[i] / peak * 0.85f;
    return w;
}

float GainFor(Sfx s) {
    switch(s) {
    case Sfx::Step:      return 0.25f;
    case Sfx::BoltHit:   return 0.45f;
    case Sfx::Shoot:     return 0.5f;
    case Sfx::NestSpawn: return 0.5f;
    case Sfx::Alarm:     return 0.6f;
    case Sfx::Pierce:    return 0.9f;
    default:             return 0.75f;
    }
}
} // namespace

void SoundBank::Generate() {
    if(generated) return;
    auto at = [&](Sfx s) -> Wave & { return raw[(size_t)s]; };
    at(Sfx::Step)       = Sweep(0.045f, 220.f, 140.f, 0.35f, 0.8f, false, 3.f);
    at(Sfx::Bounce)     = Clang(0.16f, 520.f, 0.55f);
    at(Sfx::Block)      = Clang(0.26f, 1150.f, 0.6f);
    at(Sfx::Pierce)     = Sweep(0.22f, 950.f, 110.f, 0.6f, 0.35f, false, 1.5f);
    at(Sfx::Shatter)    = Glass(0.4f, 0.55f);
    at(Sfx::Shoot)      = Sweep(0.09f, 1250.f, 520.f, 0.35f, 0.f, false, 2.f);
    at(Sfx::EnemyShoot) = Sweep(0.12f, 280.f, 620.f, 0.35f, 0.f, true, 2.f);
    at(Sfx::BoltHit)    = Sweep(0.06f, 700.f, 300.f, 0.4f, 0.7f, false, 2.f);
    at(Sfx::Explode)    = Sweep(0.32f, 190.f, 40.f, 0.6f, 0.75f, false, 1.5f);
    at(Sfx::Hurt)       = Sweep(0.2f, 320.f, 90.f, 0.6f, 0.45f, true, 1.5f);
    {
        float phase = 0.f;
        at(Sfx::Split) = Make(0.24f, [phase](float t, float sec) mutable {
            float f = 520.f - 260.f * t + 60.f * std::sin(2 * PI_F * 28.f * sec);
            phase += 2 * PI_F * f / RATE;
            return std::sin(phase) * (1.f - t) * 0.55f;
        });
    }
    at(Sfx::Blink)      = Sweep(0.16f, 380.f, 2200.f, 0.4f, 0.f, false, 1.f);
    at(Sfx::NestSpawn)  = Sweep(0.22f, 110.f, 210.f, 0.45f, 0.55f, true, 1.5f);
    // Alarm = deep ship horn (mood) layered under a red-alert klaxon (urgency).
    at(Sfx::Alarm) = Make(2.0f, [](float t, float sec) {
        // Ship horn: ~62 Hz brassy tone, two detuned layers, sub-octave, slow swell.
        float horn = 0.f;
        for(int h = 1; h <= 9; ++h) {
            float a = 1.f / h * std::exp(-0.18f * h);
            horn += a * (std::sin(2 * PI_F * 62.f * h * sec) + std::sin(2 * PI_F * 62.f * 1.012f * h * sec));
        }
        horn += 0.6f * std::sin(2 * PI_F * 31.f * sec);
        horn = std::tanh(horn * 0.9f);
        float hAtk = std::min(1.f, t / 0.12f);
        float hRel = t > 0.8f ? std::max(0.f, 1.f - (t - 0.8f) / 0.2f) : 1.f;
        horn *= hAtk * hAtk * hRel * 0.5f;

        // Klaxon: three rising whoops (260 -> 640 Hz) over the first 1.44 s.
        float klax = 0.f;
        const float whoop = 0.42f, period = 0.48f, k = std::log(640.f / 260.f);
        float lt = std::fmod(sec, period);
        if(sec < 3 * period && lt < whoop) {
            float u = lt / whoop;
            float ph = 2 * PI_F * (260.f * whoop / k) * (std::exp(k * u) - 1.f);
            for(int h = 1; h <= 7; ++h) klax += std::sin(ph * h) / h;
            float env = std::min(1.f, u * 25.f) * std::min(1.f, (1.f - u) * 12.f);
            klax = std::tanh(klax * 1.4f) * env * 0.38f;
        }
        return std::clamp(horn + klax, -1.f, 1.f);
    });
    at(Sfx::LevelUp)    = Chime({523.25f, 659.25f, 783.99f, 1046.5f}, 0.09f, 0.45f);
    at(Sfx::Upgrade)    = Chime({783.99f, 1174.66f}, 0.08f, 0.4f);
    at(Sfx::Descend)    = Chime({783.99f, 587.33f, 392.0f}, 0.11f, 0.45f);
    at(Sfx::Death)      = Chime({392.0f, 349.23f, 311.13f, 196.0f}, 0.18f, 0.5f);
    for(int m : MELODY)
        if(!notes.count(m)) notes.emplace(m, Pluck(MidiHz(m), 0.55f, 0.32f, false));
    for(int m : BASS)
        if(!notes.count(m)) notes.emplace(m, Pluck(MidiHz(m), 0.9f, 0.4f, true));
    for(auto &bar : ALERT_ARP)
        for(int m : bar)
            if(!piano.count(m)) piano.emplace(m, WithReverb(Piano(MidiHz(m), 1.2f, 0.42f), 1.4f, 0.45f));
    for(auto &bar : ALERT_PAD)
        for(int m : bar)
            if(!treble.count(m + 24)) treble.emplace(m + 24, WithReverb(Bell(MidiHz(m + 24), 0.7f, 0.3f), 1.2f, 0.5f));
    {
        Noise nz;
        kick = Make(0.35f, [](float, float sec) { return KickAt(sec) * 0.9f; });
        snare = Make(0.25f, [nz](float, float sec) mutable { return SnareAt(sec, nz) * 0.8f; });
        // Block drum: deep boomy kick (sweeps down to ~32 Hz) + low tom body + a soft click.
        blockDrum = Make(0.6f, [nz](float, float sec) mutable {
            float kph = 2 * PI_F * (32.f * sec + 130.f * (1.f - std::exp(-sec * 22.f)) / 22.f);
            float boom = std::tanh(1.8f * std::sin(kph)) * std::exp(-sec * 4.5f);
            float tph = 2 * PI_F * (65.f * sec + 30.f * (1.f - std::exp(-sec * 10.f)) / 10.f);
            float tom = std::sin(tph) * std::exp(-sec * 7.f) * 0.55f;
            float click = nz() * std::exp(-sec * 300.f) * 0.25f;
            return (boom * 0.8f + tom + click) * 0.85f;
        });
    }
    breakLoop = BreakBeat(BREAK_BPM);
    generated = true;
}

bool SoundBank::Init() {
    Generate();
#ifdef GORGON_AUDIO_SUPPORT
    if(ready) return true;
    try {
        if(!Gorgon::Audio::IsAvailable()) Gorgon::Audio::Initialize();
    } catch(...) {
        return false;
    }
    if(!Gorgon::Audio::IsAvailable()) return false;
    Gorgon::Audio::SetVolume(0.8f);
    for(size_t i = 0; i < raw.size(); ++i)
        if(!waves[i].HasData()) waves[i].Assign(raw[i]);
    for(auto &v : voices)
        if(!v) v = std::make_unique<Gorgon::Audio::BasicController>();
    for(auto &kv : notes) noteWaves[kv.first].Assign(kv.second);
    for(auto &v : musicVoices)
        if(!v) v = std::make_unique<Gorgon::Audio::BasicController>();
    for(auto &kv : piano) pianoWaves[kv.first].Assign(kv.second);
    for(auto &kv : treble) trebleWaves[kv.first].Assign(kv.second);
    breakWave.Assign(breakLoop);
    kickWave.Assign(kick);
    snareWave.Assign(snare);
    blockDrumWave.Assign(blockDrum);
    loopVoice = std::make_unique<Gorgon::Audio::BasicController>();
    ready = true;
    return true;
#else
    return false;
#endif
}

void SoundBank::Play(Sfx s, float gain) {
#ifdef GORGON_AUDIO_SUPPORT
    if(!ready || muted) return;
    size_t idx = (size_t)s;
    if(idx >= waves.size() || !waves[idx].HasData()) return;
    auto &v = voices[next];
    next = (next + 1) % VOICES;
    if(!v) return;
    v->Pause();
    v->SetData(waves[idx]);
    v->SetVolume(std::clamp(gain, 0.f, 1.f));
    v->Reset();
    v->Play();
#else
    (void)s; (void)gain;
#endif
}

int SoundBank::MelodyLength() { return MELODY_LEN; }
int SoundBank::MelodyNote(int step) { return MELODY[((step % MELODY_LEN) + MELODY_LEN) % MELODY_LEN]; }
int SoundBank::BassNote(int step) {
    step = ((step % MELODY_LEN) + MELODY_LEN) % MELODY_LEN;
    return step % 4 == 0 ? BASS[step / 4] : -1;
}

void SoundBank::playRaw(int midi, float gain) {
#ifdef GORGON_AUDIO_SUPPORT
    if(!ready || muted) return;
    auto it = noteWaves.find(midi);
    if(it == noteWaves.end() || !it->second.HasData()) return;
    playWave(it->second, gain);
#else
    (void)midi; (void)gain;
#endif
}

#ifdef GORGON_AUDIO_SUPPORT
void SoundBank::playWave(Gorgon::Multimedia::Wave &w, float gain) {
    if(!ready || muted || !w.HasData()) return;
    auto &v = musicVoices[nextMusic];
    nextMusic = (nextMusic + 1) % MUSIC_VOICES;
    if(!v) return;
    v->Pause();
    v->SetData(w);
    v->SetVolume(std::clamp(gain, 0.f, 1.f));
    v->Reset();
    v->Play();
}
#endif

AlertVoice SoundBank::AlertMapping(Sfx s) {
    switch(s) {
    case Sfx::Step:    return AlertVoice::Silent;    // the piano note *is* the step
    case Sfx::Bounce:  return AlertVoice::Drum;
    case Sfx::Block:   return AlertVoice::HeavyDrum;
    case Sfx::Pierce:
    case Sfx::Shatter:
    case Sfx::Explode: return AlertVoice::Treble;
    default:           return AlertVoice::Normal;
    }
}

void SoundBank::SetAlert(bool on) {
    alert = on;
    updateLoop();
}

void SoundBank::updateLoop() {
#ifdef GORGON_AUDIO_SUPPORT
    bool want = ready && alert && !muted && musicOn;
    if(!loopVoice || want == loopPlaying) return;
    if(want) {
        loopVoice->SetData(breakWave);
        loopVoice->SetVolume(0.5f);
        loopVoice->Reset();
        loopVoice->Loop();
    } else {
        loopVoice->Pause();
    }
    loopPlaying = want;
#endif
}

int SoundBank::AlertBarAt(float sec) {
    int bar = int(std::floor(sec / AlertBarSeconds()));
    return ((bar % ALERT_BARS) + ALERT_BARS) % ALERT_BARS;
}
int SoundBank::AlertArpNote(int bar, int step) { return ALERT_ARP[((bar % 4) + 4) % 4][((step % 8) + 8) % 8]; }
int SoundBank::AlertTrebleNote(int bar, int i) { return ALERT_PAD[((bar % 4) + 4) % 4][((i % 4) + 4) % 4] + 24; }

int SoundBank::currentAlertBar() const {
#ifdef GORGON_AUDIO_SUPPORT
    if(loopPlaying && loopVoice) return AlertBarAt(loopVoice->GetCurrentTime());
#endif
    return (alertStep / 8) % ALERT_BARS; // no device: advance a chord every 8 steps
}

void SoundBank::PlayMusicStep() {
    lastMelodyNote = MelodyNote(musicStep);
    if(alert) {
        // Piano tiles over whatever chord the breakcore loop is on right now.
        int bar = currentAlertBar();
        int note = AlertArpNote(bar, alertStep);
        lastTrebleNote = AlertTrebleNote(bar, alertStep);
        alertStep++;
#ifdef GORGON_AUDIO_SUPPORT
        if(musicOn) {
            auto it = pianoWaves.find(note);
            if(it != pianoWaves.end()) playWave(it->second, 0.75f);
        }
#else
        (void)note;
#endif
    } else if(musicOn) {
        playRaw(MelodyNote(musicStep), 0.55f);
        int b = BassNote(musicStep);
        if(b >= 0) playRaw(b, 0.6f);
    }
    musicStep = (musicStep + 1) % MELODY_LEN;
}

void SoundBank::PlayEvents(std::vector<Sfx> &events) {
    bool played[(size_t)Sfx::Count] = {};
    for(Sfx s : events) {
        if(played[(size_t)s]) continue; // one of each per frame: big crowds don't stack 20 identical clicks
        played[(size_t)s] = true;
        if(!alert) { Play(s, GainFor(s)); continue; }
        switch(AlertMapping(s)) {
        case AlertVoice::Normal: Play(s, GainFor(s)); break;
        case AlertVoice::Silent: break;
#ifdef GORGON_AUDIO_SUPPORT
        case AlertVoice::Drum: playWave(snareWave, 0.8f); break;
        case AlertVoice::HeavyDrum: playWave(blockDrumWave, 1.0f); break;
        case AlertVoice::Treble: {
            auto it = trebleWaves.find(lastTrebleNote);
            if(it != trebleWaves.end()) playWave(it->second, 0.6f);
            break;
        }
#else
        default: break;
#endif
        }
    }
    events.clear();
}

} // namespace ShardWarden
