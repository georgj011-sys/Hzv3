#pragma once
// Weird FX for the pads: each one runs while its pad is held, with smooth 10 ms fades in and out.
// Works on the full stereo mix. No JUCE dependency.
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include "Riser.h"

class WeirdFX
{
public:
    enum Id { Freeze = 0, Stutter8, Stutter16, Reverse, TapeStop, OctUp, OctDown, Cloud, Robot, Riser, NumFx };

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        size = 1; while (size < (int) (sr * 4.0f)) size <<= 1;
        histL.assign ((size_t) size, 0.0f); histR.assign ((size_t) size, 0.0f);
        w = 0;
        for (auto& f : fx) f = Slot();
        fadeC = 1.0f - std::exp (-1.0f / (0.01f * sr));
        fzInC = 1.0f - std::exp (-1.0f / (0.04f * sr)); fzOutC = 1.0f - std::exp (-1.0f / (0.2f * sr));
        for (auto& s : shifters) s.prepare (sr);
        for (auto& g : grains) g.active = false;
        rng = 4242u;
        riser.prepare (sampleRate);
        ringPh = 0.0f; combW = 0; combL.assign (4096, 0.0f); combR.assign (4096, 0.0f);
        for (auto& z : fz) { z.L.assign ((size_t) (0.62f * sr) + 64, 0.0f); z.R = z.L; z.M = z.L; z.len = 0; z.level = 0.0f; }
        for (auto& layer : fzGrains) for (auto& g : layer) g = FzGrain();
        fzBank = 0; fzOk = false; fzRetry = 0; fzClock[0] = fzClock[1] = fzSlot[0] = fzSlot[1] = 0;
        const size_t maxSlice = (size_t) (sr * 1.1f);
        st8L.assign (maxSlice, 0.0f); st8R.assign (maxSlice, 0.0f); st16L.assign (maxSlice, 0.0f); st16R.assign (maxSlice, 0.0f);
    }

    void setTempo (double bpmValue) { bpm = (float) std::max (30.0, std::min (300.0, bpmValue)); riser.setTempo (bpm); }
    void set (int id, bool on)
    {
        if (id < 0 || id >= NumFx) return;
        Slot& f = fx[id];
        if (id == Riser) { if (on) riser.press(); else riser.release(); f.on = on; return; }   // has its own file
        if (on && ! f.on)
        {
            f.startPos = w; f.time = 0.0f; f.readPos = (double) w; f.rate = 1.0; f.phase = 0.0;
            if (id == Freeze)
            {
                if (f.wet < 1.0e-3f)
                {
                    for (auto& layer : fzGrains) for (auto& g : layer) g.on = false;
                    fzClock[0] = 0; fzClock[1] = (int) (0.08f * sr);
                }
                fzOk = captureFreeze (5);          // nothing to freeze yet? process() keeps trying until there is
                fzRetry = (int) (0.05f * sr);
            }
            if (f.wet < 1.0e-3f)
            {
                // nothing left over from the last time you used this pad
                if (id == Cloud) for (auto& g : grains) g.active = false;
                if (id == Robot) { std::fill (combL.begin(), combL.end(), 0.0f); std::fill (combR.begin(), combR.end(), 0.0f); }
            }
            if (id == Stutter8 || id == Stutter16)
            {
                const int slice = f.g0 = sliceLen (id);   // stays, even if the tempo changes while you hold
                auto& bl = id == Stutter8 ? st8L : st16L; auto& br = id == Stutter8 ? st8R : st16R;
                for (int k = 0; k < slice; ++k) { bl[(size_t) k] = read (histL, w - slice + k); br[(size_t) k] = read (histR, w - slice + k); }
            }
        }
        f.on = on;
    }
    float riserAmount() const { return riser.amount(); }
    bool isOn (int id) const { return id >= 0 && id < NumFx && fx[id].on; }
    bool anyActive() const { if (riser.isBusy()) return true; for (auto& f : fx) if (f.on || f.wet > 1.0e-4f) return true; return false; }

    // call this for every block, also while no pad is on: the pads need to know what you just played
    void process (float* L, float* R, int n)
    {
        if (! anyActive())
        {
            for (int i = 0; i < n; ++i) { histL[(size_t) w] = L[i]; histR[(size_t) w] = R[i]; w = (w + 1) & (size - 1); riser.feed (L[i], R[i]); }
            return;
        }
        for (int i = 0; i < n; ++i)
        {
            histL[(size_t) w] = L[i]; histR[(size_t) w] = R[i];
            float l = L[i], r = R[i];
            const float dl = l, dr = r;

            for (int id = 0; id < NumFx; ++id)
            {
                if (id == Riser) continue;
                Slot& f = fx[id];
                f.wet += ((f.on ? 1.0f : 0.0f) - f.wet) * (id == Freeze ? (f.on ? fzInC : fzOutC) : fadeC);
                if (f.wet < 1.0e-4f && ! f.on) continue;
                if (f.on) f.time += 1.0f / sr;
                float yl = 0.0f, yr = 0.0f; bool replace = true; float wetMix = 1.0f;

                switch (id)
                {
                    case Freeze:
                    {
                        // the frozen chord is a layer of its own: you can sing and play on top of it
                        if (f.on && ! fzOk && --fzRetry <= 0) { fzRetry = (int) (0.05f * sr); fzOk = captureFreeze (12); }
                        freezeSample (yl, yr);
                        replace = false;
                        break;
                    }
                    case Stutter8:
                    case Stutter16:
                    {
                        const int slice = std::max (64, f.g0);
                        const auto& bl = id == Stutter8 ? st8L : st16L; const auto& br = id == Stutter8 ? st8R : st16R;
                        const int pos = (int) std::fmod (f.phase, (double) slice);
                        const float edge = std::min (1.0f, std::min ((float) pos, (float) (slice - pos)) / (0.003f * sr));
                        yl = bl[(size_t) pos] * edge; yr = br[(size_t) pos] * edge;
                        f.phase += 1.0;
                        break;
                    }
                    case Reverse:
                    {
                        // classic reverse delay: two readers run backwards through 300 ms chunks, crossfaded
                        const int chunk = (int) (0.3f * sr);
                        for (int g = 0; g < 2; ++g)
                        {
                            const double ph = std::fmod (f.phase + (g ? chunk / 2 : 0), (double) chunk);
                            const int chunkStart = w - (int) ph - chunk;
                            const float hw = 0.5f - 0.5f * std::cos (6.2831853f * (float) ph / (float) chunk);
                            yl += read (histL, chunkStart + chunk - (int) ph * 1) * hw * 0.9f;
                            yr += read (histR, chunkStart + chunk - (int) ph * 1) * hw * 0.9f;
                        }
                        f.phase += 1.0;
                        wetMix = 0.9f;
                        break;
                    }
                    case TapeStop:
                    {
                        f.rate = std::max (0.0, f.rate - 1.0 / (0.8 * sr));
                        f.readPos += f.rate;
                        const float fade = (float) std::min (1.0, f.rate * 4.0);
                        yl = readF (histL, f.readPos) * fade; yr = readF (histR, f.readPos) * fade;
                        break;
                    }
                    case OctUp:
                    case OctDown:
                        // octave jumps are done by the harmonizer itself (clean, voice character kept)
                        replace = false; wetMix = 0.0f;
                        break;
                    case Cloud:
                    {
                        if (rand01() < 45.0f / sr) spawnGrain();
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
                        replace = false; wetMix = 0.8f;
                        break;
                    }
                    case Robot:
                    {
                        ringPh += 110.0f / sr; if (ringPh >= 1.0f) ringPh -= 1.0f;
                        const float rm = std::sin (6.2831853f * ringPh);
                        const int cd = (int) (sr / 147.0f);
                        const float cl = combL[(size_t) ((combW - cd) & 4095)], cr = combR[(size_t) ((combW - cd) & 4095)];
                        const float il = dl * rm, ir = dr * rm;
                        combL[(size_t) (combW & 4095)] = il + cl * 0.6f; combR[(size_t) (combW & 4095)] = ir + cr * 0.6f;
                        combW = (combW + 1) & 4095;
                        yl = (il + cl) * 0.8f; yr = (ir + cr) * 0.8f;
                        wetMix = 0.85f;
                        break;
                    }
                    default: break;
                }

                if (replace) { l += (yl * wetMix - l) * f.wet; r += (yr * wetMix - r) * f.wet; }
                else { l += yl * wetMix * f.wet; r += yr * wetMix * f.wet; }
            }

            riser.tick (dl, dr, l, r);
            L[i] = riser.outL; R[i] = riser.outR;
            w = (w + 1) & (size - 1);
        }
    }

private:
    struct Slot
    {
        bool on = false; float wet = 0.0f, time = 0.0f;
        int startPos = 0, g0 = 0, g1 = 0; double phase = 0.0, phase2 = 0.0, readPos = 0.0, rate = 1.0;
    };

    // ---- freeze: looks for the last solid piece of sound (not the fading tail), up to 0.6 s of it, and keeps it
    // standing with long overlapping grains. Each new grain is placed where it fits the running one best and is
    // brought to the same level, so it stands still like a pad instead of chopping.
    struct FzBuf { std::vector<float> L, R, M; int len = 0; float level = 0.0f; };
    struct FzGrain { bool on = false; int bank = 0, start = 0, age = 0, len = 1; float gain = 1.0f; };

    bool captureFreeze (int minBlocks)
    {
        const int blk = std::max (16, (int) (0.02f * sr));
        const int total = std::min (170, size / blk - 2);
        float rm[170];
        for (int k = 0; k < total; ++k)
        {
            float s = 0.0f; int c = 0;
            for (int j = 0; j < blk; j += 4) { const float a = read (histL, w - (k + 1) * blk + j), b = read (histR, w - (k + 1) * blk + j); s += 0.5f * (a * a + b * b); ++c; }
            rm[k] = std::sqrt (s / (float) c);
        }
        int k0 = 0; while (k0 < std::min (total, 75) && rm[k0] <= 2.0e-4f) ++k0;   // sound from the last 1.5 s
        if (k0 >= std::min (total, 75)) return false;
        float m = 0.0f; for (int k = k0; k < std::min (total, k0 + 25); ++k) m = std::max (m, rm[k]);
        int end = k0; while (end < std::min (total, k0 + 25) - 1 && rm[end] < 0.5f * m) ++end;
        int cnt = 0; while (end + cnt < total && cnt < 30 && rm[end + cnt] >= 0.35f * m) ++cnt;
        if (cnt < minBlocks) return false;
        const int bank = 1 - fzBank;
        FzBuf& z = fz[bank];
        z.len = std::min (cnt * blk, (int) z.L.size()); z.level = m;
        const int from = w - (end + cnt) * blk;
        for (int k = 0; k < z.len; ++k)
        {
            z.L[(size_t) k] = read (histL, from + k); z.R[(size_t) k] = read (histR, from + k);
            z.M[(size_t) k] = 0.5f * (z.L[(size_t) k] + z.R[(size_t) k]);
        }
        fzBank = bank;
        return true;
    }

    void spawnFreeze (int layer)
    {
        const FzBuf& z = fz[fzBank];
        const int gl = std::max (64, std::min ((int) (0.32f * sr), (int) (0.55f * (float) z.len)));
        fzClock[layer] = gl / 2 - 1;
        FzGrain& g = fzGrains[layer][fzSlot[layer]];
        const FzGrain& o = fzGrains[layer][1 - fzSlot[layer]];
        fzSlot[layer] = 1 - fzSlot[layer];
        const int maxS = std::max (0, z.len - gl - 2), range = std::min ((int) (0.03f * sr), maxS);
        const int base = (int) (rand01() * (float) (maxS - range));
        int best = base;
        if (o.on && o.bank == fzBank)
        {
            const int q = o.start + o.age, M = std::min ({ (int) (0.02f * sr), gl / 2 - 1, z.len - q - 1 });
            const int st = std::max (1, (int) (sr / 12000.0f));
            float bc = -1.0e9f;
            for (int c = 0; c <= range; c += st)
            {
                float xy = 0.0f, yy = 1.0e-9f;
                for (int j = 0; j < M; j += st) { const float a = z.M[(size_t) (q + j)], b = z.M[(size_t) (base + c + j)]; xy += a * b; yy += b * b; }
                const float cc = xy / std::sqrt (yy);
                if (cc > bc) { bc = cc; best = base + c; }
            }
        }
        float e = 0.0f; int cn = 0;
        for (int j = 0; j < gl; j += 8) { const float a = z.L[(size_t) (best + j)], b = z.R[(size_t) (best + j)]; e += 0.5f * (a * a + b * b); ++cn; }
        g.on = true; g.bank = fzBank; g.start = best; g.age = 0; g.len = gl;
        g.gain = std::min (2.5f, std::max (0.5f, z.level / std::sqrt (e / (float) cn + 1.0e-12f)));
    }

    void freezeSample (float& yl, float& yr)
    {
        for (int l = 0; l < 2; ++l)
        {
            if (fzOk && fzClock[l]-- <= 0) spawnFreeze (l);
            for (auto& g : fzGrains[l])
            {
                if (! g.on) continue;
                const FzBuf& z = fz[g.bank];
                const float hw = (0.5f - 0.5f * std::cos (6.2831853f * ((float) g.age + 0.5f) / (float) g.len)) * g.gain * 0.62f;
                const size_t k = (size_t) (g.start + g.age);
                yl += z.L[k] * hw; yr += z.R[k] * hw;
                if (++g.age >= g.len) g.on = false;
            }
        }
    }

    // pitch shifter with any ratio: four overlapping Hann taps
    struct Shifter
    {
        std::vector<float> buf; int wp = 0; float d = 0.0f; float win = 2048.0f;
        void prepare (float sampleRate) { buf.assign (16384, 0.0f); wp = 0; d = 0.0f; win = std::max (512.0f, 0.045f * sampleRate); }
        float process (float x, float ratio)
        {
            buf[(size_t) wp] = x;
            d += 1.0f - ratio;                       // delay grows/shrinks with the ratio
            if (d < 0.0f) d += win;
            if (d >= win) d -= win;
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

    struct Grain { bool active = false; double pos = 0.0, inc = 1.0; int age = 0, len = 1; float gl = 0.7f, gr = 0.7f; };

    void spawnGrain()
    {
        for (auto& g : grains)
        {
            if (g.active) continue;
            g.len = (int) ((0.06f + rand01() * 0.2f) * sr);
            static const float ratios[5] = { 1.0f, 2.0f, 0.5f, 0.5f, 1.0f };   // octaves only: a C stays a C
            g.inc = ratios[(int) (rand01() * 4.99f)];
            g.pos = (double) (w - (int) (rand01() * 1.5f * sr) - (int) (g.len * g.inc) - 8);
            const float p = rand01() * 2.0f - 1.0f;
            g.gl = std::sqrt (0.5f * (1.0f - p)); g.gr = std::sqrt (0.5f * (1.0f + p));
            g.age = 0; g.active = true;
            return;
        }
    }

    int sliceLen (int id) const
    {
        const int s = (int) (60.0f / bpm * (id == Stutter8 ? 0.5f : 0.25f) * sr);
        return std::max (64, std::min (s, (int) st8L.size() - 1));
    }

    float read (const std::vector<float>& h, int pos) const { return h[(size_t) (pos & (size - 1))]; }
    float readF (const std::vector<float>& h, double pos) const
    {
        const double fl = std::floor (pos); const int i0 = (int) fl; const float fr = (float) (pos - fl);
        const float a = h[(size_t) (i0 & (size - 1))], b = h[(size_t) ((i0 + 1) & (size - 1))];
        return a + fr * (b - a);
    }
    float rand01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 16777216.0f; }

    float sr = 44100.0f, bpm = 120.0f, fadeC = 0.01f;
    int size = 1, w = 0;
    std::vector<float> histL, histR;
    Slot fx[NumFx];
    Shifter shifters[1];
    Grain grains[24];
    uint32_t rng = 4242u;
    float ringPh = 0.0f; int combW = 0; std::vector<float> combL, combR;
    ::Riser riser;   // (:: because Riser is also the name of the pad above)
    FzBuf fz[2]; FzGrain fzGrains[2][2]; int fzBank = 0, fzRetry = 0, fzClock[2] {}, fzSlot[2] {}; bool fzOk = false;
    float fzInC = 0.001f, fzOutC = 0.0001f;
    std::vector<float> st8L, st8R, st16L, st16R;
};
