#pragma once
// Weird bank v2.2: 8 crazy effects for the KeyLab (MAIN page, WEIRD bank).
//   knob (encoder) = MIX: how much of the effect you hear (0 = off, the effect is skipped)
//   fader          = INTENSITY: not louder, but a different, wilder sound. Every effect changes its
//                    character in stages as the fader goes up (see help()).
// Everything that has a rhythm runs on the song tempo (host position when the host plays, else own clock).
// Amounts glide, slices change only on their boundaries: turning or pushing never clicks.
// No JUCE dependency, no allocation while processing.
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include "CleanHall.h"

class WeirdKnobs
{
public:
    enum Id { Grain = 0, Warp, Stutter, Reverse, BlackHole, Resonator, Ghost, Freeze, Count };

    static const char* name (int i)
    {
        static const char* n[Count] = { "Grain Cloud", "Warp", "Stutter", "Reverse Space", "Black Hole", "Resonator", "Ghost Choir", "Freeze" };
        return n[clampId (i)];
    }
    // mix ids stay the v2.1 ones, so MIDI-learn maps saved with v2.1 keep pointing at the same knob slots
    static const char* paramId (int i)
    {
        static const char* n[Count] = { "wk_grain", "wk_warp", "wk_stutter", "wk_reverse", "wk_spiral", "wk_ring", "wk_sweep", "wk_freeze" };
        return n[clampId (i)];
    }
    static const char* intensityId (int i)
    {
        static const char* n[Count] = { "wi_grain", "wi_warp", "wi_stutter", "wi_reverse", "wi_blackhole", "wi_resonator", "wi_ghost", "wi_freeze" };
        return n[clampId (i)];
    }
    // UTF-8 (arrows): use String::fromUTF8
    static const char* help (int i)
    {
        static const char* n[Count] = {
            "fader: fine grains \xe2\x86\x92 octave grains, some backwards \xe2\x86\x92 torn, flying cloud",
            "fader: tape wobble \xe2\x86\x92 dives on every beat \xe2\x86\x92 melts into other notes",
            "fader: repeats on the beat \xe2\x86\x92 faster and falling \xe2\x86\x92 a singing buzz on your chord",
            "fader: backwards chunks \xe2\x86\x92 reverse swell into a hall \xe2\x86\x92 endless, an octave up",
            "fader: falling echoes \xe2\x86\x92 every echo an octave down \xe2\x86\x92 sucked into a giant dark room",
            "fader: your chord rings along \xe2\x86\x92 singing metal \xe2\x86\x92 alien bells",
            "fader: wandering vowels \xe2\x86\x92 whispers \xe2\x86\x92 a ghost choir an octave up and down",
            "fader: re-freezes every bar \xe2\x86\x92 drifting cloud \xe2\x86\x92 endless, with octaves" };
        return n[clampId (i)];
    }

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        size = 1; while (size < (int) (sr * 4.5f)) size <<= 1;
        histL.assign ((size_t) size, 0.0f); histR.assign ((size_t) size, 0.0f);
        bhSize = 1; while (bhSize < (int) (sr * 2.6f)) bhSize <<= 1;
        bhL.assign ((size_t) bhSize, 0.0f); bhR.assign ((size_t) bhSize, 0.0f);
        combSize = 1; while (combSize < (int) (sr / 25.0f) + 8) combSize <<= 1;
        for (auto& c : combs) c.buf.assign ((size_t) combSize, 0.0f);
        frzCap = (int) (3.2f * sr);
        frzL.assign ((size_t) frzCap, 0.0f); frzR.assign ((size_t) frzCap, 0.0f);
        for (auto* s : { &rvSh, &bhShL, &bhShR, &abSh, &ghUp, &ghDn }) s->prepare (sr);
        for (auto* h : { &rvHall, &bhHall, &ghHall, &frHall }) h->prepare (sr);
        smC = 1.0f - std::exp (-1.0f / (0.02f * sr));
        itC = 1.0f - std::exp (-1.0f / (0.08f * sr));
        reset();
    }

    void reset()
    {
        std::fill (histL.begin(), histL.end(), 0.0f); std::fill (histR.begin(), histR.end(), 0.0f);
        std::fill (bhL.begin(), bhL.end(), 0.0f); std::fill (bhR.begin(), bhR.end(), 0.0f);
        for (auto& c : combs) { std::fill (c.buf.begin(), c.buf.end(), 0.0f); c.lp = 0.0f; c.dly = -1.0f; }
        for (int k = 0; k < Count; ++k) { amt[k] = 0.0f; it[k] = itTarget[k]; }
        for (auto& g : grains) g.active = false;
        for (auto& g : fg) g = FGrain();
        for (auto* s : { &rvSh, &bhShL, &bhShR, &abSh, &ghUp, &ghDn }) s->reset();
        for (auto* h : { &rvHall, &bhHall, &ghHall, &frHall }) h->reset();
        w = 0; lastS16 = -1;
        wD[0] = 0.0; wD[1] = 0.0; wPh1 = wPh2 = 0.0; meltS = 0.0f; meltT = 0.0f; lastMeltBeat = -1;
        stArmed = false; stLastTake = -1; stPos = 0; stLen = 1.0; stStart = 0; stTone = false; stLp = 0.0f;
        for (int k = 0; k < 2; ++k) { rvPh[k] = 0.0; rvC[k] = 0; }
        rvEnergy = bhEnergy = ghEnergy = frEnergy = 0.0f;
        bhW = 0; bhHpL = bhHpR = bhLpL = bhLpR = 0.0f;
        resHp = 0.0f; ringPh = 0.0f; ringLfo = 0.0f;
        for (auto& f : ghF) f = {};
        ghEnv = 0.0f;
        frozen = false; frLastBar = -1; frPlay = 0;
    }

    void setTempo (double bpmValue) { bpm = (float) std::max (30.0, std::min (300.0, bpmValue)); }
    // host position in beats (quarter notes) at the start of the next block; without it the own clock runs on
    void setBeatPosition (double ppq) { beatPos = ppq; }
    void setAmount (int id, float a)    { if (id >= 0 && id < Count) target[id] = clamp01 (a); }
    void setIntensity (int id, float x) { if (id >= 0 && id < Count) itTarget[id] = clamp01 (x); }
    // the keys you hold (the Resonator rings in your chord, the Stutter buzz sits on its root)
    void setChord (const int* notes, int count)
    {
        int k = 0;
        for (int i = 0; i < count && k < 4; ++i) if (notes[i] >= 0 && notes[i] < 128) chord[k++] = notes[i];
        if (k > 0) { chordN = k; std::sort (chord, chord + k); }   // let go: keeps ringing in the last chord
    }

    bool anyActive() const
    {
        for (int k = 0; k < Count; ++k) if (target[k] > 0.0f || amt[k] > 1.0e-4f) return true;
        return rvEnergy > 1.0e-9f || bhEnergy > 1.0e-9f || ghEnergy > 1.0e-9f || frEnergy > 1.0e-9f;
    }

    void process (float* L, float* R, int n)
    {
        int done = 0;
        while (done < n)
        {
            const int len = std::min (n - done, (int) kBlock);
            processBlock (L + done, R + done, len);
            done += len;
        }
    }

private:
    static constexpr int kBlock = 256;
    static int clampId (int i) { return std::max (0, std::min ((int) Count - 1, i)); }
    static float clamp01 (float x) { return std::max (0.0f, std::min (1.0f, x)); }
    static float ramp (float x, float a, float b) { return clamp01 ((x - a) / (b - a)); }
    static float safe (float x) { const float a = std::abs (x); return a < 0.7f ? x : std::copysign (0.7f + 0.3f * std::tanh ((a - 0.7f) * 3.0f), x); }
    static float mtof (float m) { return 440.0f * std::exp2 ((m - 69.0f) / 12.0f); }
    float onePoleC (float hz) const { return 1.0f - std::exp (-6.2831853f * std::min (hz, 0.45f * sr) / sr); }
    // equal-power crossfade from the running signal to an effect
    static void xfade (float& l, float& r, float yl, float yr, float m)
    {
        m = clamp01 (m);
        const float g = std::cos (m * 1.5707963f), h = std::sin (m * 1.5707963f);
        l = l * g + yl * h; r = r * g + yr * h;
    }
    bool live (int k, float tail = 0.0f) const { return target[k] > 0.0f || amt[k] > 1.0e-4f || tail > 1.0e-9f; }
    void smooth (int k) { amt[k] += (target[k] - amt[k]) * smC; it[k] += (itTarget[k] - it[k]) * itC; }

    void processBlock (float* L, float* R, int n)
    {
        const int64_t w0 = w;
        for (int i = 0; i < n; ++i) { histL[(size_t) ((w0 + i) & (size - 1))] = L[i]; histR[(size_t) ((w0 + i) & (size - 1))] = R[i]; }
        beatLen = 60.0f / bpm * sr;
        beat0 = beatPos;
        const bool now[Count] = { live (Grain), live (Warp), live (Stutter), live (Reverse, rvEnergy), live (BlackHole, bhEnergy), live (Resonator), live (Ghost, ghEnergy), live (Freeze, frEnergy) };
        for (int k = 0; k < Count; ++k) { if (was[k] && ! now[k]) sleep (k); was[k] = now[k]; }
        if (anyActive())
        {
            if (live (Freeze, frEnergy))   doFreeze (L, R, n);
            if (live (Stutter))            doStutter (L, R, n);
            if (live (Warp))               doWarp (L, R, n);
            if (live (Grain))              doGrain (L, R, n);
            if (live (Reverse, rvEnergy))  doReverse (L, R, n);
            if (live (Ghost, ghEnergy))    doGhost (L, R, n);
            if (live (Resonator))          doResonator (L, R, n);
            if (live (BlackHole, bhEnergy)) doBlackHole (L, R, n);
        }
        w = w0 + n;
        beatPos = beat0 + (double) n / beatLen;
    }
    // an effect that has faded out forgets its sound, so nothing old pops up when you turn it on again
    void sleep (int k)
    {
        amt[k] = 0.0f;
        switch (k)
        {
            case Grain: for (auto& g : grains) g.active = false; break;
            case Stutter: stArmed = false; stLp = 0.0f; break;
            case Reverse: rvSh.reset(); rvHall.reset(); rvEnergy = 0.0f; break;
            case BlackHole:
                std::fill (bhL.begin(), bhL.end(), 0.0f); std::fill (bhR.begin(), bhR.end(), 0.0f);
                bhShL.reset(); bhShR.reset(); abSh.reset(); bhHall.reset(); bhHpL = bhHpR = bhLpL = bhLpR = bhEnergy = 0.0f; break;
            case Resonator: for (auto& c : combs) { std::fill (c.buf.begin(), c.buf.end(), 0.0f); c.lp = 0.0f; c.dly = -1.0f; } resHp = 0.0f; break;
            case Ghost: for (auto& f : ghF) f = {}; ghUp.reset(); ghDn.reset(); ghHall.reset(); ghEnv = ghEnergy = 0.0f; break;
            case Freeze: frozen = false; frHall.reset(); frEnergy = 0.0f; break;
            default: break;
        }
    }
    double beatAt (int i) const { return beat0 + (double) i / beatLen; }

    float read (const std::vector<float>& h, int64_t pos) const { return h[(size_t) (pos & (size - 1))]; }
    float readF (const std::vector<float>& h, double pos) const
    {
        const double fl = std::floor (pos); const int64_t i0 = (int64_t) fl; const float fr = (float) (pos - fl);
        const float a = h[(size_t) (i0 & (size - 1))], b = h[(size_t) ((i0 + 1) & (size - 1))];
        return a + fr * (b - a);
    }
    float rand01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 16777216.0f; }

    // ---------------------------------------------------------------- helpers
    struct Shifter   // simple 4-tap delay-line pitch shifter (smooth, a little chorusy: good for effects)
    {
        std::vector<float> buf; int wp = 0; float d = 0.0f, win = 2048.0f;
        void prepare (float s) { buf.assign (16384, 0.0f); wp = 0; d = 0.0f; win = std::min (8000.0f, std::max (512.0f, 0.05f * s)); }
        void reset() { std::fill (buf.begin(), buf.end(), 0.0f); wp = 0; d = 0.0f; }
        float process (float x, float ratio)
        {
            buf[(size_t) wp] = x;
            d += 1.0f - ratio; while (d < 0.0f) d += win; while (d >= win) d -= win;
            float out = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                float dk = d + win * 0.25f * (float) k; if (dk >= win) dk -= win;
                const float hw = std::sin (3.14159265f * dk / win);
                float pos = (float) wp - dk - 2.0f; if (pos < 0.0f) pos += (float) buf.size();
                const int i0 = (int) pos; const float fr = pos - (float) i0;
                const float a = buf[(size_t) (i0 & 16383)], b = buf[(size_t) ((i0 + 1) & 16383)];
                out += (a + fr * (b - a)) * hw * hw;
            }
            wp = (wp + 1) & 16383;
            return out * 0.5f;
        }
    };
    struct Svf
    {
        float z1 = 0.0f, z2 = 0.0f, g = 0.1f, k = 1.0f;
        void set (float fc, float q, float sr) { g = std::tan (3.14159265f * std::min (fc, 0.45f * sr) / sr); k = 1.0f / q; }
        float bp (float x)   // band-pass, peak gain 1
        {
            const float hp = (x - (k + g) * z1 - z2) / (1.0f + g * (k + g));
            const float b = g * hp + z1; z1 = g * hp + b;
            const float l = g * b + z2;  z2 = g * b + l;
            return b * k;
        }
    };

    // ---------------------------------------------------------------- GRAIN CLOUD
    struct GrainV { bool active = false; double pos = 0.0, inc = 1.0; int age = 0, len = 1; float gl = 0.7f, gr = 0.7f; };
    void spawnGrain (float x, int64_t wi)
    {
        for (auto& g : grains)
        {
            if (g.active) continue;
            const float r = rand01();
            g.len = std::max ((int) (0.02f * sr), (int) ((0.16f - 0.13f * x) * (0.7f + 0.6f * r) * sr));
            static const float ratios[8] = { 1.0f, 2.0f, 0.5f, 1.0f, 0.5f, 2.0f, 0.25f, 2.0f };
            const int choices = x < 0.3f ? 1 : (x < 0.6f ? 3 : 8);   // higher fader = more octave and fifth grains
            double inc = ratios[(int) (rand01() * ((float) choices - 0.01f))];
            inc *= std::exp2 ((rand01() * 2.0f - 1.0f) * x * 0.15f / 12.0f);   // a little detune, more with the fader
            if (rand01() < (x - 0.4f) * 0.8f) inc = -inc;                         // backwards grains
            const double look = (0.04 + 2.4 * x * rand01()) * sr;
            g.inc = inc;
            g.pos = (double) wi - look - 8.0 - (inc > 0.0 ? (double) g.len * inc : 0.0);
            const float p = (rand01() * 2.0f - 1.0f) * (0.3f + 0.7f * x);
            g.gl = std::sqrt (0.5f * (1.0f - p)); g.gr = std::sqrt (0.5f * (1.0f + p));
            g.age = 0; g.active = true;
            return;
        }
    }
    void doGrain (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            smooth (Grain);
            const float a = amt[Grain], x = it[Grain];
            const int64_t wi = w + i;
            const float dens = 8.0f + 85.0f * x * std::sqrt (x);   // grains per second
            if (target[Grain] > 0.0f)
            {
                if (x < 0.5f)
                {
                    // calm: grains start on the 1/16 grid
                    const int64_t s16 = (int64_t) std::floor (beatAt (i) * 4.0);
                    if (s16 != lastS16)
                    {
                        lastS16 = s16;
                        const float per16 = dens * beatLen / sr / 4.0f;
                        for (float k = per16; k > 0.0f; k -= 1.0f) if (rand01() < std::min (1.0f, k)) spawnGrain (x, wi);
                    }
                }
                else if (rand01() < dens / sr) spawnGrain (x, wi);
            }
            float yl = 0.0f, yr = 0.0f;
            for (auto& g : grains)
            {
                if (! g.active) continue;
                const float t = (float) g.age / (float) g.len;
                const float env = std::sin (3.14159265f * t);
                const float s = 0.5f * (readF (histL, g.pos) + readF (histR, g.pos)) * env * env;
                yl += s * g.gl; yr += s * g.gr;
                g.pos += g.inc;
                if (++g.age >= g.len) g.active = false;
            }
            const float overlap = std::max (1.0f, dens * (0.16f - 0.13f * x));
            const float norm = 2.4f / std::sqrt (overlap);
            xfade (L[i], R[i], yl * norm, yr * norm, a);
        }
    }

    // ---------------------------------------------------------------- WARP
    void doWarp (float* L, float* R, int n)
    {
        const double W = 0.085 * sr, minD = 0.004 * sr;
        if (wD[0] <= 0.0) { wD[0] = minD; wD[1] = minD + 0.5 * W; }
        for (int i = 0; i < n; ++i)
        {
            smooth (Warp);
            const float a = amt[Warp], x = it[Warp];
            const double bt = beatAt (i);
            // 1) wobble: slow (two beats) + flutter
            wPh1 += 1.0 / (2.0 * beatLen); if (wPh1 >= 1.0) wPh1 -= 1.0;
            wPh2 += 5.3 / sr; if (wPh2 >= 1.0) wPh2 -= 1.0;
            float semis = (0.3f + 0.6f * ramp (x, 0.0f, 0.3f)) * (float) std::sin (6.2831853 * wPh1)
                        + 0.08f * (float) std::sin (6.2831853 * wPh2);
            // 2) dives: the pitch sinks and comes back on every beat (twice per beat at the top)
            const float diveDepth = ramp (x, 0.25f, 0.65f) * 7.0f + ramp (x, 0.65f, 1.0f) * 5.0f;
            if (diveDepth > 0.0f)
            {
                const double ph = std::fmod (bt * (x > 0.8f ? 2.0 : 1.0), 1.0);
                const float s = (float) std::sin (3.14159265 * (ph < 0.0 ? ph + 1.0 : ph));
                semis -= diveDepth * s * s * (1.0f - 0.5f * ramp (x, 0.6f, 1.0f));
            }
            // 3) melt: on every beat it slides to another note (octaves, fifths, fourths)
            const float mw = ramp (x, 0.6f, 1.0f);
            if (mw > 0.0f)
            {
                const int64_t b = (int64_t) std::floor (bt);
                if (b != lastMeltBeat)
                {
                    lastMeltBeat = b;
                    static const float steps[8] = { -12.0f, -7.0f, -5.0f, 0.0f, 5.0f, 7.0f, 12.0f, -12.0f };
                    meltT = steps[(int) (rand01() * 7.99f)];
                }
                meltS += (meltT - meltS) * (1.0f - std::exp (-1.0f / (0.12f * beatLen)));
                semis += mw * meltS;
            }
            semis = std::max (-24.0f, std::min (12.0f, semis));
            const double ratio = std::exp2 (semis / 12.0);
            float yl = 0.0f, yr = 0.0f;
            for (int k = 0; k < 2; ++k)
            {
                wD[k] += 1.0 - ratio;
                while (wD[k] < minD) wD[k] += W;
                while (wD[k] >= minD + W) wD[k] -= W;
                const float u = (float) ((wD[k] - minD) / W);
                const float h = std::sin (3.14159265f * u);
                const double p = (double) (w + i) - wD[k];
                yl += readF (histL, p) * h * h;
                yr += readF (histR, p - 0.0004 * sr) * h * h;
            }
            xfade (L[i], R[i], yl * 1.2f, yr * 1.2f, a);
        }
    }

    // ---------------------------------------------------------------- STUTTER
    void doStutter (float* L, float* R, int n)
    {
        const float edgeMax = 0.003f * sr;
        for (int i = 0; i < n; ++i)
        {
            smooth (Stutter);
            const float a = amt[Stutter];
            const float xt = itTarget[Stutter];
            const int64_t wi = w + i;
            const double takesPerBeat = xt < 0.5f ? 1.0 : 2.0;
            const int64_t take = (int64_t) std::floor (beatAt (i) * takesPerBeat);
            if (! stArmed || take != stLastTake)
            {
                // a fresh slice of your singing on the beat; length set by the fader
                stLastTake = take; stArmed = true;
                stTone = xt >= 0.8f;
                if (stTone)
                {
                    float f = mtof ((float) (chordN > 0 ? chord[0] : 48));
                    while (f < 110.0f) f *= 2.0f;
                    while (f >= 220.0f) f *= 0.5f;
                    stLen = (double) sr / (double) f;
                }
                else
                {
                    const double div = xt < 0.2f ? 0.5 : (xt < 0.4f ? 0.25 : (xt < 0.6f ? 0.125 : 0.0625));
                    stLen = std::max (32.0, div * beatLen);
                }
                stStart = wi - (int64_t) std::ceil (stLen) - 2;
                stPos = 0;
                stFall = stTone ? 0.0f : ramp (xt, 0.35f, 0.8f) * 3.0f;   // semitones lower each repeat
                stDecay = stTone ? 1.0f : 1.0f - 0.06f * ramp (xt, 0.5f, 0.8f);
            }
            const int rep = (int) std::floor ((double) stPos / stLen);
            const double p = (double) stPos - rep * stLen;
            const double ratio = std::exp2 (-std::min (24.0f, stFall * (float) rep) / 12.0f);
            const float edgeLen = stTone ? (float) std::max (4.0, stLen * 0.18) : (float) std::min ((double) edgeMax, stLen * 0.25);
            const float edge = std::min (1.0f, (float) std::min (p, stLen - p) / std::max (1.0f, edgeLen));
            const float g = std::pow (stDecay, (float) std::min (rep, 64)) * edge;
            float yl = readF (histL, (double) stStart + p * ratio) * g;
            float yr = readF (histR, (double) stStart + p * ratio) * g;
            if (stTone)
            {
                // the buzz: softened top so it sings instead of rasping
                stLp += onePoleC (4500.0f) * (0.5f * (yl + yr) - stLp);
                yl = yr = stLp * 1.6f;
            }
            ++stPos;
            xfade (L[i], R[i], yl, yr, a);
        }
    }

    // ---------------------------------------------------------------- REVERSE SPACE
    void doReverse (float* L, float* R, int n)
    {
        float hl[kBlock], hr[kBlock], dl[kBlock], dr[kBlock];
        const float xT = itTarget[Reverse];
        const int chunkNow = (int) std::min (2.0f * sr, (xT < 0.5f ? 1.0f : 2.0f) * beatLen);
        float x = it[Reverse];
        for (int i = 0; i < n; ++i)
        {
            smooth (Reverse);
            const float a = amt[Reverse]; x = it[Reverse];
            const int64_t wi = w + i;
            float yl = 0.0f, yr = 0.0f;
            for (int k = 0; k < 2; ++k)
            {
                if (rvC[k] <= 0) { rvC[k] = chunkNow; rvPh[k] = k == 1 ? 0.5 * chunkNow : 0.0; }
                const double ph = rvPh[k];
                const float hw = 0.5f - 0.5f * std::cos (6.2831853f * (float) ph / (float) rvC[k]);
                const int64_t pos = wi - 2 * (int64_t) ph - 1;   // reads backwards, never ahead of the write position
                yl += read (histL, pos) * hw; yr += read (histR, pos) * hw;
                rvPh[k] += 1.0;
                if (rvPh[k] >= rvC[k]) { rvPh[k] = 0.0; rvC[k] = chunkNow; }
            }
            // into the hall: more with the fader, and from half way an octave up on top
            const float send = (0.25f + 0.9f * x) * a;
            float oct = 0.0f;
            if (x > 0.55f) oct = rvSh.process (0.5f * (yl + yr), 2.0f) * ramp (x, 0.55f, 1.0f) * 1.4f * a;
            else rvSh.process (0.0f, 2.0f);
            hl[i] = yl * send + oct; hr[i] = yr * send + oct;
            const float direct = 1.0f - 0.6f * x;
            const float g = std::cos (a * 1.5707963f), h = std::sin (a * 1.5707963f);
            dl[i] = L[i] * g + yl * direct * h; dr[i] = R[i] * g + yr * direct * h;
        }
        rvHall.process (hl, hr, n, 0.75f + 0.25f * x, 0.45f, 1.0f + 0.9f * x);
        float e = 0.0f;
        for (int i = 0; i < n; ++i) { L[i] = dl[i] + hl[i] * 1.6f; R[i] = dr[i] + hr[i] * 1.6f; e += hl[i] * hl[i] + hr[i] * hr[i]; }
        rvEnergy = 0.7f * rvEnergy + 0.3f * e / (float) n;
    }

    // ---------------------------------------------------------------- BLACK HOLE
    void doBlackHole (float* L, float* R, int n)
    {
        float hl[kBlock], hr[kBlock], dl[kBlock], dr[kBlock];
        float x = it[BlackHole], eLoop = 0.0f;
        const float hpC = onePoleC (90.0f);
        for (int i = 0; i < n; ++i)
        {
            smooth (BlackHole);
            const float a = amt[BlackHole]; x = it[BlackHole];
            const int d = std::max (64, std::min (bhSize - 4, (int) (0.75f * beatLen)));   // dotted 1/8
            const float yl = bhL[(size_t) ((bhW - d) & (bhSize - 1))], yr = bhR[(size_t) ((bhW - d) & (bhSize - 1))];
            // feedback: every echo falls (a tone at the bottom, an octave at the top), darker each time
            const float ratio = std::exp2 (-(1.0f + 11.0f * x) / 12.0f);
            float fl = bhShL.process (yr, ratio), fr = bhShR.process (yl, ratio);   // crossed: ping-pong
            bhHpL += hpC * (fl - bhHpL); bhHpR += hpC * (fr - bhHpR); fl -= bhHpL; fr -= bhHpR;
            const float lpC = onePoleC (4500.0f - 3200.0f * x);
            bhLpL += lpC * (fl - bhLpL); bhLpR += lpC * (fr - bhLpR);
            const float fb = 0.5f + 0.36f * x;
            bhL[(size_t) bhW] = 0.8f * a * L[i] + safe (bhLpL * fb);
            bhR[(size_t) bhW] = 0.8f * a * R[i] + safe (bhLpR * fb);
            bhW = (bhW + 1) & (bhSize - 1);
            eLoop += yl * yl + yr * yr;
            // the abyss: from half way, your sound an octave down sinks in too
            float ab = 0.0f;
            if (x > 0.5f) ab = abSh.process (0.5f * (L[i] + R[i]), 0.5f) * ramp (x, 0.5f, 1.0f) * a;
            else abSh.process (0.0f, 0.5f);
            hl[i] = (yl + ab) * 0.8f + 0.25f * a * L[i]; hr[i] = (yr + ab) * 0.8f + 0.25f * a * R[i];
            const float g = std::cos (a * 1.5707963f * 0.85f);
            dl[i] = L[i] * g + yl * 0.7f + ab * 0.5f; dr[i] = R[i] * g + yr * 0.7f + ab * 0.5f;
        }
        bhHall.process (hl, hr, n, 0.85f + 0.15f * x, 0.6f + 0.35f * x, 1.3f + 1.2f * x);
        float e = 0.0f;
        for (int i = 0; i < n; ++i) { L[i] = dl[i] + hl[i] * 1.7f; R[i] = dr[i] + hr[i] * 1.7f; e += hl[i] * hl[i] + hr[i] * hr[i]; }
        bhEnergy = 0.7f * bhEnergy + 0.3f * (e + eLoop) / (float) n;
    }

    // ---------------------------------------------------------------- RESONATOR
    struct Comb { std::vector<float> buf; float lp = 0.0f, dly = -1.0f; };
    void doResonator (float* L, float* R, int n)
    {
        const float hpC = onePoleC (180.0f);
        static const float inh[8] = { 1.0f, 1.414f, 2.756f, 1.89f, 3.9f, 0.707f, 2.32f, 5.4f };
        for (int i = 0; i < n; ++i)
        {
            smooth (Resonator);
            const float a = amt[Resonator], x = it[Resonator];
            const float g = 0.9f + 0.085f * ramp (x, 0.0f, 0.6f);
            const float octW = ramp (x, 0.35f, 0.6f), alien = ramp (x, 0.7f, 1.0f);
            const float in = 0.5f * (L[i] + R[i]);
            resHp += hpC * (in - resHp);
            const float drive = (in - resHp) * (1.0f - g) * 3.0f;
            const float dc = onePoleC (6000.0f - 2500.0f * x);
            float out[2] = { 0.0f, 0.0f };
            const int nn = chordN;
            for (int c = 0; c < 16; ++c)
            {
                const int ch = c & 1, slot = (c >> 1) & 3; const bool up = c >= 8;
                if (slot >= nn) continue;
                const float lvl = up ? octW : 1.0f;
                Comb& cb = combs[(size_t) c];
                if (lvl <= 0.0f && cb.lp == 0.0f) continue;
                float f = mtof ((float) chord[slot] + (up ? 12.0f : 0.0f) + (ch ? 0.05f : 0.0f));
                f *= 1.0f + (inh[(size_t) ((slot + (up ? 4 : 0)) & 7)] - 1.0f) * alien;
                while (f < 40.0f) f *= 2.0f;
                const float want = std::max (2.0f, std::min ((float) combSize - 3.0f, sr / f));
                if (cb.dly < 0.0f) cb.dly = want;
                cb.dly += 0.002f * (want - cb.dly);
                const double rp = (double) (w + i) - (double) cb.dly;
                const double fl = std::floor (rp); const int64_t i0 = (int64_t) fl; const float fr = (float) (rp - fl);
                const float y0 = cb.buf[(size_t) (i0 & (combSize - 1))], y1 = cb.buf[(size_t) ((i0 + 1) & (combSize - 1))];
                const float y = y0 + fr * (y1 - y0);
                cb.lp += dc * (y - cb.lp);
                cb.buf[(size_t) ((w + i) & (combSize - 1))] = safe (drive * lvl + g * cb.lp);
                out[ch] += cb.lp * lvl;
            }
            if (alien > 0.0f)
            {
                // alien: a ring modulator on a slowly bending fifth above the root
                ringLfo += 0.11f / sr; if (ringLfo >= 1.0f) ringLfo -= 1.0f;
                const float cf = mtof ((float) (nn > 0 ? chord[0] : 48) + 7.0f) * std::exp2 (0.5f * std::sin (6.2831853f * ringLfo));
                ringPh += cf / sr; if (ringPh >= 1.0f) ringPh -= 1.0f;
                const float rm = (1.0f - 0.8f * alien) + 0.8f * alien * std::sin (6.2831853f * ringPh);
                out[0] *= rm * (1.0f + 0.6f * alien); out[1] *= rm * (1.0f + 0.6f * alien);
            }
            const float norm = (1.0f + 0.6f * ramp (x, 0.5f, 1.0f)) / std::sqrt ((float) std::max (1, nn));
            xfade (L[i], R[i], L[i] * 0.35f + out[0] * norm, R[i] * 0.35f + out[1] * norm, a);
        }
    }

    // ---------------------------------------------------------------- GHOST CHOIR
    void doGhost (float* L, float* R, int n)
    {
        float hl[kBlock], hr[kBlock];
        static const float vow[5][3] = { { 800, 1150, 2900 }, { 350, 2000, 2800 }, { 270, 2140, 2950 }, { 450, 800, 2830 }, { 325, 700, 2700 } };
        static const float fgain[3] = { 1.0f, 0.5f, 0.28f }, fq[3] = { 9.0f, 12.0f, 14.0f };
        const float envA = 1.0f - std::exp (-1.0f / (0.005f * sr)), envR = 1.0f - std::exp (-1.0f / (0.08f * sr));
        float x = it[Ghost];
        for (int i = 0; i < n; ++i)
        {
            smooth (Ghost);
            const float a = amt[Ghost]; x = it[Ghost];
            if ((i & 15) == 0)
            {
                // the vowel wanders: one per bar, one per beat when the fader is up; left and right sing different ones
                const double per = x < 0.5f ? 4.0 : 1.0;
                for (int ch = 0; ch < 2; ++ch)
                {
                    double v = std::fmod (beatAt (i) / per + (ch ? 2.5 : 0.0), 5.0); if (v < 0.0) v += 5.0;
                    const int v0 = (int) v; const int v1 = (v0 + 1) % 5;
                    float t = (float) (v - v0); t = t * t * (3.0f - 2.0f * t);
                    for (int f = 0; f < 3; ++f)
                        ghF[ch * 3 + f].set (vow[v0][f] + (vow[v1][f] - vow[v0][f]) * t, fq[f], sr);
                }
            }
            const float m = 0.5f * (L[i] + R[i]);
            const float am = std::abs (m);
            ghEnv += (am - ghEnv) * (am > ghEnv ? envA : envR);
            const float xx = ramp (x, 0.3f, 1.0f);
            const float up = ghUp.process (m, 2.0f), dn = ghDn.process (m, 0.5f);
            const float noise = (rand01() * 2.0f - 1.0f) * ghEnv * (0.4f + 2.2f * x);
            const float exc = m * (1.0f - 0.75f * xx) + up * 0.6f * xx + dn * 0.45f * xx + noise;
            float y[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < 2; ++ch)
                for (int f = 0; f < 3; ++f) y[ch] += ghF[ch * 3 + f].bp (exc) * fgain[f];
            y[0] *= 3.1f; y[1] *= 3.1f;
            const float send = (0.3f + 0.6f * x) * a;
            hl[i] = y[0] * send; hr[i] = y[1] * send;
            xfade (L[i], R[i], y[0], y[1], a);
        }
        ghHall.process (hl, hr, n, 0.8f, 0.3f, 1.4f);
        float e = 0.0f;
        for (int i = 0; i < n; ++i) { L[i] += hl[i] * 1.5f; R[i] += hr[i] * 1.5f; e += hl[i] * hl[i] + hr[i] * hr[i]; }
        ghEnergy = 0.7f * ghEnergy + 0.3f * e / (float) n;
    }

    // ---------------------------------------------------------------- FREEZE
    struct FGrain { double ph = 0.0; int64_t st = 0; double rt = 1.0; int win = 1; };
    void capture (int64_t wi, int len)
    {
        frLen = std::max (256, std::min (frzCap, len));
        const int64_t start = wi - frLen;
        for (int k = 0; k < frLen; ++k) { frzL[(size_t) k] = read (histL, start + k); frzR[(size_t) k] = read (histR, start + k); }
        // loop seam: the end flows into the start (no click when it wraps)
        const int X = std::min (frLen / 4, (int) (0.012f * sr));
        for (int k = 0; k < X; ++k)
        {
            const float t = (float) k / (float) X;
            frzL[(size_t) (frLen - X + k)] = frzL[(size_t) (frLen - X + k)] * (1.0f - t) + read (histL, start - X + k) * t;
            frzR[(size_t) (frLen - X + k)] = frzR[(size_t) (frLen - X + k)] * (1.0f - t) + read (histR, start - X + k) * t;
        }
        double e = 0.0; for (int k = 0; k < frLen; k += 4) e += (double) frzL[(size_t) k] * frzL[(size_t) k] + (double) frzR[(size_t) k] * frzR[(size_t) k];
        frQuiet = e / (frLen / 4 + 1) < 1.0e-6;   // froze (almost) silence: try again on the next beat
        frozen = true; frPlay = 0;
    }
    void doFreeze (float* L, float* R, int n)
    {
        float hl[kBlock], hr[kBlock];
        float x = it[Freeze];
        for (int i = 0; i < n; ++i)
        {
            smooth (Freeze);
            const float a = amt[Freeze]; x = it[Freeze];
            const float xt = itTarget[Freeze];
            const int64_t wi = w + i;
            const int64_t bar = (int64_t) std::floor (beatAt (i) / 4.0);
            if (target[Freeze] > 0.0f && ! frozen) { capture (wi, (int) ((xt < 0.4f ? 1.0f : 2.0f) * beatLen)); frLastBar = bar; for (int g = 0; g < 3; ++g) fg[g] = FGrain(); }
            else if (target[Freeze] > 0.0f && xt < 0.35f && bar != frLastBar) { capture (wi, (int) beatLen); frLastBar = bar; }   // low: re-freezes every bar
            else if (target[Freeze] > 0.0f && frQuiet)
            {
                const int64_t bt = (int64_t) std::floor (beatAt (i));
                if (bt != frLastBeat) { frLastBeat = bt; capture (wi, (int) ((xt < 0.4f ? 1.0f : 2.0f) * beatLen)); }
            }
            if (target[Freeze] <= 0.0f && a < 1.0e-4f) frozen = false;
            float yl = 0.0f, yr = 0.0f;
            if (frozen)
            {
                const int win = std::max (64, std::min (frLen / 2, (int) ((0.08f + 0.35f * x) * sr)));
                for (int g = 0; g < 3; ++g)
                {
                    FGrain& q = fg[g];
                    if (q.win <= 1) { q.win = win; q.ph = (double) g * win / 3.0; q.st = frPlay; q.rt = 1.0; }
                    if (q.ph >= q.win)
                    {
                        // new grain: in order (a clean loop) when low, from anywhere and in octaves when high
                        q.ph = 0.0; q.win = win;
                        q.st = rand01() < x * 1.2f ? (int64_t) (rand01() * (float) frLen) : frPlay;
                        static const double rts[4] = { 2.0, 0.5, 1.4983, 2.0 };
                        q.rt = rand01() < (x - 0.5f) * 1.4f ? rts[(int) (rand01() * 3.99f)] : 1.0;
                    }
                    const float hw = 0.5f - 0.5f * std::cos (6.2831853f * (float) (q.ph / q.win));
                    double pos = std::fmod ((double) q.st + q.ph * q.rt, (double) frLen); if (pos < 0.0) pos += frLen;
                    const int p0 = (int) pos; const int p1 = (p0 + 1) % frLen; const float fr = (float) (pos - p0);
                    yl += (frzL[(size_t) p0] + fr * (frzL[(size_t) p1] - frzL[(size_t) p0])) * hw;
                    yr += (frzR[(size_t) p0] + fr * (frzR[(size_t) p1] - frzR[(size_t) p0])) * hw;
                    q.ph += 1.0;
                }
                yl *= 0.62f; yr *= 0.62f;
                frPlay = (frPlay + 1) % frLen;
            }
            const float send = ramp (x, 0.45f, 1.0f) * a;
            hl[i] = yl * send; hr[i] = yr * send;
            xfade (L[i], R[i], yl, yr, a);
        }
        frHall.process (hl, hr, n, 0.9f, 0.4f, 2.0f);
        float e = 0.0f;
        for (int i = 0; i < n; ++i) { L[i] += hl[i] * 1.3f; R[i] += hr[i] * 1.3f; e += hl[i] * hl[i] + hr[i] * hr[i]; }
        frEnergy = 0.7f * frEnergy + 0.3f * e / (float) n;
    }

    // ---------------------------------------------------------------- state
    float sr = 44100.0f, bpm = 120.0f, smC = 0.01f, itC = 0.005f, beatLen = 22050.0f;
    double beatPos = 0.0, beat0 = 0.0;
    float amt[Count] {}, target[Count] {}, it[Count] {}, itTarget[Count] { 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f };
    bool was[Count] {};
    int size = 1; int64_t w = 0;
    std::vector<float> histL, histR;
    int chord[4] { 48, 55, 60, 64 }; int chordN = 4;
    uint32_t rng = 777u;
    // grain
    GrainV grains[48]; int64_t lastS16 = -1;
    // warp
    double wD[2] {}, wPh1 = 0.0, wPh2 = 0.0; float meltS = 0.0f, meltT = 0.0f; int64_t lastMeltBeat = -1;
    // stutter
    bool stArmed = false, stTone = false; int64_t stLastTake = -1, stPos = 0, stStart = 0; double stLen = 1.0; float stFall = 0.0f, stDecay = 1.0f, stLp = 0.0f;
    // reverse
    double rvPh[2] {}; int rvC[2] {}; Shifter rvSh; CleanHall rvHall; float rvEnergy = 0.0f;
    // black hole
    std::vector<float> bhL, bhR; int bhSize = 1, bhW = 0; float bhHpL = 0, bhHpR = 0, bhLpL = 0, bhLpR = 0, bhEnergy = 0.0f;
    Shifter bhShL, bhShR, abSh; CleanHall bhHall;
    // resonator
    Comb combs[16]; int combSize = 1; float resHp = 0.0f, ringPh = 0.0f, ringLfo = 0.0f;
    // ghost
    Svf ghF[6]; Shifter ghUp, ghDn; CleanHall ghHall; float ghEnv = 0.0f, ghEnergy = 0.0f;
    // freeze
    std::vector<float> frzL, frzR; int frzCap = 1, frLen = 1, frPlay = 0; bool frozen = false, frQuiet = false; int64_t frLastBar = -1, frLastBeat = -1;
    FGrain fg[3]; CleanHall frHall; float frEnergy = 0.0f;
};
