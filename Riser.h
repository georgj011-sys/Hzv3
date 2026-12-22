#pragma once
// v2.9 Rise pad. Hold it: the last solid piece of what you sing and play is taken and pulled upwards, softly at first,
// then brighter, louder and in quicker and quicker pulses. Let go: that same piece bursts into bits (whole, backwards,
// repeated, slowing down, an octave up) that scatter in time with the song. No noise, only your own sound.
// No JUCE dependency.
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>

class Riser
{
public:
    float outL = 0.0f, outR = 0.0f;   // result of the last tick()

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        size = 1; while (size < (int) (1.7f * sr)) size <<= 1;
        histL.assign ((size_t) size, 0.0f); histR.assign ((size_t) size, 0.0f); w = 0;
        capLen = (int) (0.62f * sr) + 8;
        capL.assign ((size_t) (numBanks * capLen), 0.0f); capR.assign ((size_t) (numBanks * capLen), 0.0f);
        for (int b = 0; b < numBanks; ++b) { capN[b] = 0; capG[b] = 1.0f; }
        for (auto& g : grains) g.on = false;
        for (auto& s : shards) s.on = false;
        bank = 0; burstBank = -1; have = false; down = false; busy = false;
        time = lay = hpAmt = refLvl = level = 0.0f; duck = 1.0f; tt = 0.0f; again = clock = count = 0;
        lp1L = lp1R = lp2L = lp2R = hpL = hpR = dryL = dryR = 0.0f; pulsePh = 0.0f; pulseS = 1.0f; rate = 1.0f;
        rng = 777u;
        dryC = coef (300.0f); fadeC = 1.0f - std::exp (-1.0f / (0.03f * sr)); backC = 1.0f - std::exp (-1.0f / (0.25f * sr));
        pulC = 1.0f - std::exp (-1.0f / (0.004f * sr)); lvlC = 1.0f - std::exp (-1.0f / (0.02f * sr));
        update();
    }

    void setTempo (float bpmValue) { bpm = std::max (40.0f, std::min (240.0f, bpmValue)); }
    bool isBusy() const { return busy; }
    float amount() const { return down ? tt : 0.0f; }

    void press()
    {
        if (down) return;
        down = true; busy = true; time = 0.0f; tt = 0.0f; refLvl = 0.0f; clock = 0; pulsePh = 0.0f; pulseS = 1.0f; rate = 1.0f;
        again = (int) (0.25f * sr);
        for (auto& s : shards)   // bits from the last time still flying: they fade within 50 ms
        {
            if (! s.on) continue;
            if (s.delay > 0) { s.on = false; continue; }
            const float left = std::min (1.0f, (float) (s.len - s.age) / s.rel);
            s.reps = 1; s.rel = 0.05f * sr; s.len = s.age + std::max (1, (int) (left * s.rel));
        }
        if (lay < 0.01f) { lp1L = lp1R = lp2L = lp2R = hpL = hpR = 0.0f; for (auto& g : grains) g.on = false; }
        have = capture (60);   // nothing to hear yet? tick() keeps looking until there is
        update();
    }

    void release()
    {
        if (! down) return;
        down = false;
        if (have && time > 0.15f) burst (tt);
    }

    // call it for every sample, also while the pad is up: it has to know what you just played
    void feed (float l, float r) { histL[(size_t) w] = l; histR[(size_t) w] = r; w = (w + 1) & (size - 1); }

    // srcL / srcR: what you play; l / r: what goes out so far (other pads included)
    void tick (float srcL, float srcR, float l, float r)
    {
        feed (srcL, srcR);
        if (down)
        {
            time += 1.0f / sr;
            // follow you: a new chord or a new word is picked up while it rises
            if (--again <= 0) { again = (int) (0.25f * sr); if (capture (have ? 12 : 60)) have = true; }
        }
        if ((count++ & 31) == 0) update();

        // ---- the rise
        float yl = 0.0f, yr = 0.0f;
        const bool play = down && have;
        lay += ((play ? 1.0f : 0.0f) - lay) * fadeC;
        if (lay > 1.0e-4f)
        {
            if (play && --clock <= 0) { spawn (0); spawn (1); spawn (2); }
            for (auto& g : grains)
            {
                if (! g.on) continue;
                const float hw = 0.5f - 0.5f * std::cos (6.2831853f * ((float) g.age + 0.5f) / (float) g.len);
                const float amp = hw * capG[g.bank] * (g.voice == 0 ? g0 : g.voice == 1 ? g1 : g2);
                yl += readCap (capL, g.bank, g.pos) * amp; yr += readCap (capR, g.bank, g.pos) * amp;
                g.pos += (g.voice == 0 ? 0.5f : g.voice == 1 ? 1.0f : 2.0f) * rate;
                if (++g.age >= g.len) g.on = false;
            }
            lp1L += lpC * (yl - lp1L); lp1R += lpC * (yr - lp1R);
            lp2L += lpC * (lp1L - lp2L); lp2R += lpC * (lp1R - lp2R);
            hpL += hpC * (lp2L - hpL); hpR += hpC * (lp2R - hpR);
            pulsePh += pulseInc; if (pulsePh >= 1.0f) pulsePh -= 1.0f;
            const float fall = 1.0f - pulsePh;
            pulseS += pulC * ((1.0f - depth + depth * fall * fall) - pulseS);
            level += lvlC * (levelT - level);
            const float k = lay * level * pulseS;
            yl = (lp2L - hpL) * k; yr = (lp2R - hpR) * k;
        }
        else { yl = 0.0f; yr = 0.0f; }

        // ---- what you play underneath makes room and comes back after the burst
        duck += ((play ? 1.0f - 0.55f * tt : 1.0f) - duck) * (play ? fadeC : backC);
        hpAmt += ((play ? 0.8f * tt : 0.0f) - hpAmt) * (play ? fadeC : backC);
        dryL += dryC * (l - dryL); dryR += dryC * (r - dryR);
        outL = (l - hpAmt * dryL) * duck + yl; outR = (r - hpAmt * dryR) * duck + yr;

        // ---- the bits
        for (auto& s : shards)
        {
            if (! s.on) continue;
            if (s.delay > 0) { --s.delay; continue; }
            const float a = std::min (1.0f, (float) s.age / s.att), b = std::min (1.0f, (float) (s.len - s.age) / s.rel);
            const float e = a * a * (3.0f - 2.0f * a) * b * b * (3.0f - 2.0f * b) * s.gain;
            s.lpL += s.lpC * (readCap (capL, burstBank, s.pos) - s.lpL); s.lpR += s.lpC * (readCap (capR, burstBank, s.pos) - s.lpR);
            s.hpL += s.hpC * (s.lpL - s.hpL); s.hpR += s.hpC * (s.lpR - s.hpR);
            outL += (s.lpL - s.hpL) * e * s.gl; outR += (s.lpR - s.hpR) * e * s.gr;
            s.pos += s.inc; s.inc *= s.incMul;
            if (++s.age >= s.len)
            {
                if (--s.reps > 0) { s.age = 0; s.pos = s.start; s.gain *= 0.78f; }
                else s.on = false;
            }
        }
    }

private:
    struct Grain { bool on = false; int bank = 0, voice = 0, age = 0, len = 1; float pos = 0.0f; };
    struct Shard
    {
        bool on = false; int delay = 0, age = 0, len = 1, reps = 1;
        float pos = 0.0f, start = 0.0f, inc = 1.0f, incMul = 1.0f, gain = 0.0f, gl = 1.0f, gr = 1.0f, att = 1.0f, rel = 1.0f, lpC = 1.0f, lpL = 0.0f, lpR = 0.0f, hpC = 0.0f, hpL = 0.0f, hpR = 0.0f;
    };
    static constexpr int numBanks = 3, numGrains = 20, numShards = 28;

    float coef (float hz) const { return 1.0f - std::exp (-6.2831853f * std::min (hz, 0.4f * sr) / sr); }

    // everything that moves slowly, every 32 samples
    void update()
    {
        const float dur = std::max (2.0f, std::min (6.0f, 8.0f * 60.0f / bpm));   // two bars
        if (down) tt = std::min (1.0f, time / dur);
        rate = std::exp2 (tt);                                     // one octave up on the way
        g0 = 0.75f * (1.0f - 0.8f * tt); g1 = 0.35f + 0.4f * tt; g2 = 0.4f * tt * tt;   // the low layer hands over to the higher ones
        lpC = coef (600.0f * std::exp2 (3.2f * tt)); hpC = coef (60.0f + 340.0f * tt * tt);
        depth = 0.1f + 0.6f * tt;
        const float perBeat = tt < 0.5f ? 2.0f : tt < 0.8f ? 4.0f : 8.0f;
        pulseInc = perBeat * bpm / 60.0f / sr;
        levelT = 0.3f + 2.9f * tt * std::sqrt (tt);
        bool any = down || lay > 1.0e-4f || duck < 0.999f || hpAmt > 1.0e-3f;
        for (auto& s : shards) if (s.on) any = true;
        busy = any;
    }

    float readCap (const std::vector<float>& c, int b, float pos) const
    {
        const int i = (int) pos;
        if (b < 0 || pos < 0.0f || i + 1 >= capN[b]) return 0.0f;
        const float f = pos - (float) i, x = c[(size_t) (b * capLen + i)], y = c[(size_t) (b * capLen + i + 1)];
        return x + f * (y - x);
    }

    void spawn (int voice)
    {
        const float r = (voice == 0 ? 0.5f : voice == 1 ? 1.0f : 2.0f) * rate * 1.08f;   // 1.08: it keeps rising while the grain plays
        const int len = std::max (64, std::min ((int) (0.2f * sr), (int) (0.75f * (float) capN[bank] / r)));
        if (voice == 0) clock = std::max (16, len / 4);
        for (auto& g : grains)
        {
            if (g.on) continue;
            g.on = true; g.bank = bank; g.voice = voice; g.age = 0; g.len = len;
            g.pos = rand01() * std::max (0.0f, (float) capN[bank] - (float) len * r - 2.0f);
            return;
        }
    }

    // the last solid stretch of sound (not a fading tail), up to 0.6 s of it. maxQuiet: how far back it may be (20 ms steps)
    bool capture (int maxQuiet)
    {
        const int blk = std::max (16, (int) (0.02f * sr)), total = std::min (80, size / blk - 2);
        int k0 = 0; float m = 0.0f;
        for (int k = 0; k < total; ++k) rm[k] = blockLevel (k, blk);
        while (k0 < total && rm[k0] <= 3.0e-4f) ++k0;
        if (k0 >= std::min (total, maxQuiet)) return false;
        for (int k = k0; k < std::min (total, k0 + 25); ++k) m = std::max (m, rm[k]);
        int end = k0; while (end < std::min (total, k0 + 25) - 1 && rm[end] < 0.5f * m) ++end;
        int cnt = 0; while (end + cnt < total && cnt < 30 && rm[end + cnt] >= 0.35f * m) ++cnt;
        if (cnt < 5) return false;
        int b = 0; while (b == bank || b == burstBank) ++b;   // never the one that is playing or bursting
        const int len = std::min (cnt * blk, capLen - 2), from = w - (end + cnt) * blk;
        for (int k = 0; k < len; ++k)
        {
            capL[(size_t) (b * capLen + k)] = histL[(size_t) ((from + k) & (size - 1))];
            capR[(size_t) (b * capLen + k)] = histR[(size_t) ((from + k) & (size - 1))];
        }
        // every piece is brought to the level of the fullest one since you pressed the pad: the rise never sags
        refLvl = std::max (refLvl, m); capG[b] = std::min (4.0f, refLvl / (m + 1.0e-9f));
        capN[b] = len; bank = b;
        return true;
    }
    float blockLevel (int k, int blk) const
    {
        float s = 0.0f; int c = 0;
        for (int j = 0; j < blk; j += 4)
        {
            const float a = histL[(size_t) ((w - (k + 1) * blk + j) & (size - 1))], b = histR[(size_t) ((w - (k + 1) * blk + j) & (size - 1))];
            s += 0.5f * (a * a + b * b); ++c;
        }
        return std::sqrt (s / (float) c);
    }

    // ---- let go: the piece is taken apart
    void burst (float up)
    {
        for (auto& s : shards) s.on = false;
        burstBank = bank;
        const float u = 15.0f / bpm * sr, force = 0.45f + 0.55f * up;   // u = a 1/16 note
        shard (0, 0, 0.0f, 1.35f * force, 0.0f, u);   // the whole thing at once
        shard (1, 0, 0.0f, 0.8f * force, 0.0f, u);    // and its weight, falling
        const int bits = 8 + (int) (16.0f * up);
        const float span = 8.0f + 10.0f * up;         // in 1/16 notes
        for (int k = 0; k < bits; ++k)
        {
            const float x = (float) k / (float) (bits - 1);
            const float at = std::floor (2.0f * (1.0f + span * std::pow (x, 1.35f))) * 0.5f;   // dense first, then thinning out, on the 1/32 grid
            const float side = ((k & 1) == 0 ? -1.0f : 1.0f) * (0.15f + 0.4f * rand01());
            shard (2 + k % 5, k + 2, at * u, 2.6f * force * (1.0f - 0.6f * x), side, u);
        }
    }

    void shard (int kind, int slot, float delay, float gain, float pan, float u)
    {
        if (kind == 1) slot = 1;
        if (slot >= numShards) return;
        Shard& s = shards[slot];
        const float n = (float) capN[burstBank]; float len = 1.5f * u, inc = 1.0f, end = 1.0f, from = 0.0f; int reps = 1; float cut = 3000.0f + 3000.0f * rand01();
        float att = 0.004f * sr, relShare = 0.7f;
        if (kind == 0) { len = 0.5f * sr; cut = 6500.0f; relShare = 0.85f; }                          // whole
        if (kind == 1) { len = 0.8f * sr; inc = 0.5f; end = 0.35f; cut = 240.0f; relShare = 0.8f; }   // weight
        if (kind == 3) { len = 2.0f * u; att = 0.75f * len; relShare = 0.06f; }                       // backwards
        if (kind == 4) { len = 0.5f * u; reps = 4; relShare = 0.4f; }                                 // repeated
        if (kind == 5) { len = 2.5f * u; end = 0.45f; }                                               // slowing down
        if (kind == 6) { len = 1.0f * u; inc = end = 2.0f; gain *= 0.45f; cut = 3500.0f; }             // an octave up, soft
        const float mean = 0.5f * (inc + end) * 1.02f;
        len = std::max (0.02f * sr, std::min (len, (n - 4.0f) / std::max (0.1f, std::max (mean, 0.2f))));
        const float used = std::min (n - 3.0f, len * mean);
        if (used < 32.0f) return;
        from = kind < 2 ? 0.0f : rand01() * std::max (0.0f, n - 3.0f - used);
        s.on = true; s.delay = (int) delay; s.age = 0; s.len = (int) len; s.reps = reps;
        s.inc = kind == 3 ? -inc : inc; s.incMul = std::exp (std::log (end / inc) / len);
        s.start = kind == 3 ? from + used : from; s.pos = s.start; s.gain = gain * capG[burstBank];
        s.att = std::max (1.0f, std::min (att, 0.8f * len)); s.rel = std::max (1.0f, relShare * len);
        s.gl = std::sqrt (1.0f - pan); s.gr = std::sqrt (1.0f + pan);
        s.lpC = coef (cut); s.lpL = s.lpR = s.hpL = s.hpR = 0.0f;
        s.hpC = kind < 2 ? 0.0f : coef (260.0f);   // only the first hit carries the low end, the bits stay clear
    }

    float rand01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 16777216.0f; }

    float sr = 44100.0f, bpm = 120.0f;
    int size = 1, w = 0, capLen = 1, bank = 0, burstBank = -1, again = 0, clock = 0, count = 0;
    std::vector<float> histL, histR, capL, capR;
    int capN[numBanks] {};
    float rm[80] {}, capG[numBanks] {};
    Grain grains[numGrains];
    Shard shards[numShards];
    bool have = false, down = false, busy = false;
    uint32_t rng = 777u;
    float time = 0.0f, tt = 0.0f, lay = 0.0f, duck = 1.0f, hpAmt = 0.0f, rate = 1.0f, g0 = 0.7f, g1 = 0.3f, g2 = 0.0f, refLvl = 0.0f, lpC = 0.1f, hpC = 0.01f, depth = 0.0f;
    float pulseInc = 0.0f, pulsePh = 0.0f, pulseS = 1.0f, level = 0.0f, levelT = 0.0f, dryC = 0.04f, fadeC = 0.001f, backC = 0.0001f, pulC = 0.01f, lvlC = 0.001f;
    float lp1L = 0.0f, lp1R = 0.0f, lp2L = 0.0f, lp2R = 0.0f, hpL = 0.0f, hpR = 0.0f, dryL = 0.0f, dryR = 0.0f;
};
