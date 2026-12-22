#pragma once
// Voice Clean (v2.5): evens out and tidies up the singing before the harmonies are built from it.
//   1) takes the muddy room tone around 300 Hz down
//   2) finds your own singing level and brings it to the level the engine likes best
//   3) evens out loud and soft syllables a little (v2.7: much less than before, quiet singing stays quiet)
// It learns only while you really sing, so breaths and room noise are never pulled up to singing level.
// The pitch detection and the noise gate do not go through it. No JUCE dependency.
#include <cmath>
#include <algorithm>

class VoiceClean
{
public:
    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        refC = std::exp (-16.0f / (12.0f * sr)); envC = coef (0.012f); slowC = coef (5.0f); firstC = coef (0.08f); downC = coef (0.004f); upC = coef (0.08f);
        z1 = z2 = 0.0f; ms = 0.0f; avgP = target * target; gain = 1.0f; sungN = 0; amount = -1.0f; ref = 0.0f;
        setAmount (0.0f);
    }

    void setAmount (float a)   // 0 = off .. 1
    {
        a = std::min (1.0f, std::max (0.0f, a));
        if (std::abs (a - amount) < 1.0e-4f) return;
        amount = a;
        const float A = std::pow (10.0f, -5.0f * a / 40.0f), w = 6.2831853f * 300.0f / sr, al = std::sin (w) / (2.0f * 0.9f), a0 = 1.0f + al / A;
        b0 = (1.0f + al * A) / a0; b1 = a1 = -2.0f * std::cos (w) / a0; b2 = (1.0f - al * A) / a0; a2 = (1.0f - al / A) / a0;
    }

    float process (float x, bool singing)
    {
        const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y;
        ms += envC * (y * y - ms);
        if (singing)
        {
            // the first 0.3 s of singing set the level quickly, after that it follows slowly
            const bool first = sungN < (int) (0.3f * sr);
            if (first) ++sungN;
            avgP += (first ? firstC : slowC) * (ms - avgP);
        }
        if ((++tick & 15) == 0)
        {
            const float avg = std::max (0.004f, std::sqrt (avgP)), e = std::max (std::sqrt (ms), 0.4f * avg);
            const float level = std::min (4.0f, std::max (0.25f, target / avg));
            const float even = std::min (1.8f, std::max (0.35f, avg / e));
            want = std::pow (level, 0.5f * amount) * (singing ? std::pow (even, 0.17f * amount) : 1.0f);   // pauses: never turn the room up
            if (singing && sungN >= (int) (0.3f * sr)) ref = std::sqrt (avgP); else ref *= refC;
        }
        gain += (want < gain ? downC : upC) * (want - gain);
        return y * gain;
    }

    // something far quieter (32 dB) than your own singing is hum, a fan or the neighbour, not you.
    // The limit sinks by 0.7 dB per second while you pause, so very soft singing always gets through in the end.
    float quietLimit() const { return ref * 0.025f * amount; }

private:
    float coef (float seconds) const { return 1.0f - std::exp (-1.0f / (seconds * sr)); }
    static constexpr float target = 0.1f;   // -20 dB RMS
    float sr = 44100.0f, amount = -1.0f, envC = 0.01f, slowC = 0.0001f, firstC = 0.001f, downC = 0.01f, upC = 0.001f;
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
    float ms = 0.0f, avgP = 0.01f, gain = 1.0f, want = 1.0f, ref = 0.0f, refC = 1.0f;
    int sungN = 0; unsigned tick = 0;
};
