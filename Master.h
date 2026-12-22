#pragma once
// v2.9 the end of the chain (MIX page): EQ -> Smooth -> Glue -> Width. The output knob and the limiter come after it.
// Everything glides, nothing here can click. No JUCE dependency.
#include <cmath>
#include <algorithm>

class Master
{
public:
    float glueDb = 0.0f;   // how much Glue turns down right now (for the display)

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate; count = 0; glueDb = 0.0f;
        for (int k = 0; k < 6; ++k) z1[k] = z2[k] = 0.0f;
        for (int k = 0; k < 3; ++k) { gainS[k] = gainT[k]; design (k); }
        smoothS = smoothT; glueS = glueT; widthS = 0.1f + 0.9f * widthT; levelDb = -100.0f; glueG = glueOut = 1.0f;
        bz1L = bz2L = bz1R = bz2R = 0.0f; bandE = allE = 0.0f; bandRef = 0.15f; bandG = 1.0f;
        rmsE = 0.0f; redDb = 0.0f; sideLp = 0.0f; midE = sideE = 0.0f; guard = 1.0f;
        svG = std::tan (3.14159265f * std::min (3400.0f, 0.4f * sr) / sr);
        fastC = coef (0.005f); relC = coef (0.09f); refC = coef (0.8f); rmsC = coef (0.02f); atkC = coef (0.015f); backC = coef (0.2f);
        wideC = coef (0.15f); sideC = 1.0f - std::exp (-6.2831853f * 160.0f / sr);
    }

    // low / mid / high in dB, the rest 0..1
    void set (float low, float mid, float high, float smooth, float glue, float width)
    {
        gainT[0] = low; gainT[1] = mid; gainT[2] = high; smoothT = smooth; glueT = glue; widthT = width;
    }

    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if ((count++ & 31) == 0) glide();
            float l = L[i], r = R[i];

            // ---- EQ
            for (int k = 0; k < 3; ++k)
            {
                if (std::abs (gainS[k]) < 0.01f && std::abs (gainT[k]) < 0.01f) { z1[k] = z2[k] = z1[k + 3] = z2[k + 3] = 0.0f; continue; }
                const float yl = b0[k] * l + z1[k];     z1[k] = b1[k] * l - a1[k] * yl + z2[k];             z2[k] = b2[k] * l - a2[k] * yl;             l = yl;
                const float yr = b0[k] * r + z1[k + 3]; z1[k + 3] = b1[k] * r - a1[k] * yr + z2[k + 3]; z2[k + 3] = b2[k] * r - a2[k] * yr; r = yr;
            }

            // ---- Smooth: the band around 3.4 kHz (where it hurts) steps back when it sticks out against the rest
            const float hl = (l - (1.2f + svG) * bz1L - bz2L) / (1.0f + svG * (1.2f + svG));
            const float pl = svG * hl + bz1L; bz1L = svG * hl + pl; const float ql = svG * pl + bz2L; bz2L = svG * pl + ql;
            const float hr = (r - (1.2f + svG) * bz1R - bz2R) / (1.0f + svG * (1.2f + svG));
            const float pr = svG * hr + bz1R; bz1R = svG * hr + pr; const float qr = svG * pr + bz2R; bz2R = svG * pr + qr;
            const float bl = 1.2f * pl, br = 1.2f * pr;
            const float be = bl * bl + br * br, ae = l * l + r * r;
            bandE += (be > bandE ? fastC : relC) * (be - bandE); allE += (ae > allE ? fastC : relC) * (ae - allE);
            const float share = bandE / (allE + 1.0e-9f);
            bandRef += refC * (std::min (0.35f, share) - bandRef);
            const float over = share / std::max (0.12f, 1.3f * bandRef);
            const float want = over > 1.0f ? std::max (0.35f, 1.0f / std::sqrt (over)) : 1.0f;
            bandG += (want < bandG ? fastC : relC) * (want - bandG);
            const float cut = smoothS * (1.0f - bandG);
            l -= bl * cut; r -= br * cut;

            // ---- Glue: pulls the voices together, slow and gentle (at most about 6 dB), quiet parts are left alone
            rmsE += rmsC * (0.5f * (l * l + r * r) - rmsE);
            if ((i & 7) == 0) levelDb = 10.0f * std::log10 (rmsE + 1.0e-10f);
            const float redT = std::min (6.0f, std::max (0.0f, levelDb + 24.0f) * 0.5f * glueS);
            redDb += (redT > redDb ? atkC : backC) * (redT - redDb);
            if ((i & 7) == 0) glueG = std::pow (10.0f, (2.0f * glueS - redDb) / 20.0f);
            glueOut += 0.05f * (glueG - glueOut);
            l *= glueOut; r *= glueOut;

            // ---- Width: the low end stays in the middle, and the sides never take over
            const float mid = 0.5f * (l + r); float side = 0.5f * (l - r);
            sideLp += sideC * (side - sideLp); side = (side - sideLp) * widthS;
            midE += wideC * (mid * mid - midE); sideE += wideC * (side * side - sideE);
            const float limit = 0.36f * midE;
            const float gT = sideE > limit ? std::sqrt (limit / (sideE + 1.0e-12f)) : 1.0f;
            guard += wideC * (std::max (0.4f, gT) - guard);
            side *= guard;
            L[i] = mid + side; R[i] = mid - side;
        }
        glueDb = redDb;
    }

private:
    float coef (float seconds) const { return 1.0f - std::exp (-1.0f / (seconds * sr)); }

    void glide()
    {
        for (int k = 0; k < 3; ++k)
            if (std::abs (gainT[k] - gainS[k]) > 0.002f) { gainS[k] += 0.06f * (gainT[k] - gainS[k]); design (k); }
        smoothS += 0.06f * (smoothT - smoothS); glueS += 0.06f * (glueT - glueS);
        widthS += 0.06f * (0.1f + 0.9f * widthT - widthS);
    }

    // 0 = low shelf 130 Hz, 1 = bell 900 Hz, 2 = high shelf 6 kHz
    void design (int k)
    {
        const float A = std::pow (10.0f, gainS[k] / 40.0f), f = std::min (k == 0 ? 130.0f : k == 1 ? 900.0f : 6000.0f, 0.4f * sr);
        const float w0 = 6.2831853f * f / sr, c = std::cos (w0), al = std::sin (w0) / (2.0f * (k == 1 ? 0.6f : 0.65f)), q = 2.0f * std::sqrt (A) * al;
        float n0 = 1.0f + al * A, n1 = -2.0f * c, n2 = 1.0f - al * A, d0 = 1.0f + al / A, d1 = -2.0f * c, d2 = 1.0f - al / A;
        if (k == 0)
        {
            n0 = A * ((A + 1.0f) - (A - 1.0f) * c + q); n1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * c); n2 = A * ((A + 1.0f) - (A - 1.0f) * c - q);
            d0 = (A + 1.0f) + (A - 1.0f) * c + q; d1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * c); d2 = (A + 1.0f) + (A - 1.0f) * c - q;
        }
        if (k == 2)
        {
            n0 = A * ((A + 1.0f) + (A - 1.0f) * c + q); n1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * c); n2 = A * ((A + 1.0f) + (A - 1.0f) * c - q);
            d0 = (A + 1.0f) - (A - 1.0f) * c + q; d1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * c); d2 = (A + 1.0f) - (A - 1.0f) * c - q;
        }
        b0[k] = n0 / d0; b1[k] = n1 / d0; b2[k] = n2 / d0; a1[k] = d1 / d0; a2[k] = d2 / d0;
    }

    float sr = 44100.0f; int count = 0;
    float gainT[3] {}, gainS[3] {}, b0[3] {}, b1[3] {}, b2[3] {}, a1[3] {}, a2[3] {}, z1[6] {}, z2[6] {};
    float smoothT = 0.35f, smoothS = 0.35f, glueT = 0.2f, glueS = 0.2f, widthT = 0.75f, widthS = 0.775f;
    float bz1L = 0.0f, bz2L = 0.0f, bz1R = 0.0f, bz2R = 0.0f, svG = 0.2f, bandE = 0.0f, allE = 0.0f, bandRef = 0.15f, bandG = 1.0f;
    float rmsE = 0.0f, levelDb = -100.0f, redDb = 0.0f, glueG = 1.0f, glueOut = 1.0f, sideLp = 0.0f, midE = 0.0f, sideE = 0.0f, guard = 1.0f;
    float fastC = 0.01f, relC = 0.001f, refC = 0.0001f, rmsC = 0.001f, atkC = 0.001f, backC = 0.0001f, wideC = 0.0001f, sideC = 0.02f;
};
