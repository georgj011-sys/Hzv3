#pragma once
// Clean stereo hall (8-line feedback delay network). No JUCE dependency, no allocation while processing.
#include <vector>
#include <cmath>
#include <algorithm>

// Clean hall: 8-line feedback delay network with input diffusion and slowly moving delay lines.
// Replaces the old comb/allpass room, which rang metallic on voices. Smooth, dense, dark top, no flutter.
class CleanHall
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const double scale = sr / 44100.0;
        static const int diffLen[4] = { 142, 107, 379, 277 };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 4; ++k)
            {
                const int len = std::max (2, (int) ((diffLen[k] + (c ? 23 : 0)) * scale));
                ap[c][k].assign ((size_t) len, 0.0f); apW[c][k] = 0;
            }
        lineMax = (int) (0.16 * sr) + 8;   // longest line at the biggest size, plus modulation room
        for (int i = 0; i < N; ++i) { line[i].assign ((size_t) lineMax, 0.0f); lp[i] = 0.0f; modPh[i] = (float) i / (float) N; }
        w = 0;
        lastSize = -1.0f; lastDamp = -1.0f;
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) std::fill (ap[c][k].begin(), ap[c][k].end(), 0.0f);
        for (int i = 0; i < N; ++i) { std::fill (line[i].begin(), line[i].end(), 0.0f); lp[i] = 0.0f; }
    }

    // size 0..1 (small room .. huge hall), damping 0..1 (bright .. dark). In/out in place, 100 % wet.
    // decayMul stretches the decay time without changing the room size
    void process (float* L, float* R, int n, float size, float damping, float decayMul = 1.0f)
    {
        if (line[0].empty()) return;
        if (std::abs (size - lastSize) > 1.0e-4f || std::abs (damping - lastDamp) > 1.0e-4f || std::abs (decayMul - lastMul) > 1.0e-4f) setup (size, damping, decayMul);
        const float twoPi = 6.2831853f;
        for (int i = 0; i < n; ++i)
        {
            // input diffusion: 4 allpasses per side smear the attack into a soft cloud
            float x[2] = { L[i], R[i] };
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < 4; ++k)
                {
                    auto& b = ap[c][k]; int& ww = apW[c][k];
                    const float d = b[(size_t) ww];
                    const float v = x[c] + 0.62f * d;
                    b[(size_t) ww] = v;
                    x[c] = d - 0.62f * v;
                    if (++ww >= (int) b.size()) ww = 0;
                }

            // read the 8 lines (each one moves a little, so no single frequency can ring)
            float o[N], sum = 0.0f;
            for (int k = 0; k < N; ++k)
            {
                modPh[k] += modRate[k]; if (modPh[k] >= 1.0f) modPh[k] -= 1.0f;
                curLen[k] += lenGlide * (len[k] - curLen[k]);   // size changes glide, never jump (no clicks)
                const float d = curLen[k] + modDepth * std::sin (twoPi * modPh[k]);
                const float rp = (float) w - d;
                int i0 = (int) std::floor (rp); const float fr = rp - (float) i0;
                i0 %= lineMax; if (i0 < 0) i0 += lineMax;
                const int i1 = (i0 + 1) % lineMax;
                const float v = line[k][(size_t) i0] + fr * (line[k][(size_t) i1] - line[k][(size_t) i0]);
                lp[k] += dampC * (v - lp[k]);                 // darker as it decays
                o[k] = lp[k] * gain[k];
                sum += o[k];
            }
            // Householder mix: every line feeds every other, energy stays the same
            const float h = sum * (2.0f / (float) N);
            for (int k = 0; k < N; ++k)
                line[k][(size_t) w] = (o[k] - h) + ((k & 1) ? x[1] : x[0]) * 0.35f;
            if (++w >= lineMax) w = 0;

            L[i] = (o[0] - o[2] + o[4] - o[6] + o[1] * 0.5f - o[7] * 0.5f) * outGain;
            R[i] = (o[1] - o[3] + o[5] - o[7] + o[2] * 0.5f - o[4] * 0.5f) * outGain;
        }
    }

private:
    static constexpr int N = 8;
    void setup (float size, float damping, float decayMul)
    {
        const bool first = lastSize < 0.0f;
        lastSize = size; lastDamp = damping; lastMul = decayMul;
        size = std::max (0.0f, std::min (1.0f, size)); damping = std::max (0.0f, std::min (1.0f, damping));
        static const float baseMs[N] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 59.9f, 67.7f, 73.1f };
        const float scale = 0.55f + 1.05f * size;
        const float rt60 = (0.5f + 4.2f * size * size + 2.6f * size * size * size * size)   // seconds: 1.7 s at half size, 6.4 s at full
                           * std::max (0.3f, std::min (2.0f, decayMul));
        for (int k = 0; k < N; ++k)
        {
            len[k] = std::min ((float) lineMax - 8.0f, baseMs[k] * scale * 0.001f * (float) sr);
            gain[k] = std::pow (10.0f, -3.0f * len[k] / (rt60 * (float) sr));
            modRate[k] = (0.11f + 0.07f * (float) k) / (float) sr;
            if (first) curLen[k] = len[k];
        }
        lenGlide = 1.0f - std::exp (-1.0f / (0.08f * (float) sr));
        modDepth = 0.0004f * (float) sr;                         // 0.4 ms
        const float fc = 3200.0f + 14000.0f * std::pow (1.0f - damping, 1.6f);
        dampC = 1.0f - std::exp (-6.2831853f * fc / (float) sr);
        outGain = 0.42f;
    }

    double sr = 44100.0;
    std::vector<float> ap[2][4]; int apW[2][4] {};
    std::vector<float> line[N]; float lp[N] {}, len[N] {}, curLen[N] {}, gain[N] {}, modPh[N] {}, modRate[N] {};
    int lineMax = 0, w = 0;
    float modDepth = 0.0f, dampC = 0.5f, outGain = 0.4f, lastSize = -1.0f, lastDamp = -1.0f, lastMul = 1.0f, lenGlide = 0.001f;
};
