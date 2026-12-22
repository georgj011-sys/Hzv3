#pragma once
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>

// Clean stereo ping-pong delay, with an extra send input (velocity send)
class PingPongDelay
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        size = (int) (sr * 2.6) + 4;
        bufL.assign ((size_t) size, 0.0f);
        bufR.assign ((size_t) size, 0.0f);
        w = 0; lpL = lpR = 0.0f;
        timeSm = -1.0f; mixS = 0.0f;
    }

    // call it for every block, also while it is off: then the last echoes ring out, instead of waiting in the memory
    // and coming back the next time you switch it on. mix: level of the echoes from the main signal; sends are always fed in full
    void process (float* L, float* R, const float* sendL, const float* sendR, int n,
                  float mix, float timeMs, float feedback)
    {
        if (timeSm < 0.0f) timeSm = timeMs;
        const float c = 0.35f, mc = 1.0f - std::exp (-1.0f / (0.01f * (float) sr));
        for (int i = 0; i < n; ++i)
        {
            timeSm += 0.0005f * (timeMs - timeSm);    // glides instead of clicking when the time changes
            // read position in double precision and wrapped by integer maths: a float rounding here
            // used to land exactly one past the end of the buffer (= crash after a while)
            double dsm = (double) timeSm * 0.001 * sr;
            if (! std::isfinite (dsm)) { dsm = 0.3 * sr; timeSm = 300.0f; }
            dsm = juce::jlimit (1.0, (double) size - 3.0, dsm);
            const double rp = (double) w - dsm;
            const double fl = std::floor (rp);
            const float fr = (float) (rp - fl);
            int r0 = (int) fl % size; if (r0 < 0) r0 += size;
            const int r1 = (r0 + 1) % size;
            const float yl = bufL[(size_t) r0] + fr * (bufL[(size_t) r1] - bufL[(size_t) r0]);
            const float yr = bufR[(size_t) r0] + fr * (bufR[(size_t) r1] - bufR[(size_t) r0]);
            lpL += c * (yl - lpL); lpR += c * (yr - lpR);
            mixS += mc * (mix - mixS);
            const float inMono = 0.5f * (L[i] + R[i]) * mixS + 0.5f * (sendL[i] + sendR[i]);
            bufL[(size_t) w] = inMono + lpR * feedback;   // cross-feed = ping-pong
            bufR[(size_t) w] = lpL * feedback;
            L[i] += yl;
            R[i] += yr;
            if (++w >= size) w = 0;
        }
    }

    void clear() { std::fill (bufL.begin(), bufL.end(), 0.0f); std::fill (bufR.begin(), bufR.end(), 0.0f); lpL = lpR = 0.0f; timeSm = -1.0f; }

private:
    double sr = 44100.0;
    std::vector<float> bufL, bufR;
    int size = 0, w = 0;
    float lpL = 0.0f, lpR = 0.0f, timeSm = -1.0f, mixS = 0.0f;
};

// Octave-up shifter for the shimmer: four overlapping long Hann taps (smooth, no grit)
class OctaveShifter
{
public:
    void prepare() { buf.assign (size, 0.0f); w = 0; d = 0.0f; }
    void setRatio (float r) noexcept { step = r - 1.0f; }   // 2 = octave up, 1.5 = fifth up, 0.5 = octave down
    float process (float x) noexcept
    {
        buf[(size_t) w] = x;
        d -= step;
        if (d < 0.0f) d += win;
        if (d >= win) d -= win;
        float out = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            float dk = d + win * 0.25f * (float) k;
            if (dk >= win) dk -= win;
            out += read (dk + 2.0f) * hann (dk / win);
        }
        w = (w + 1) & (size - 1);
        return out * 0.5f;
    }
private:
    float read (float delay) const noexcept
    {
        float pos = (float) w - delay;
        if (pos < 0.0f) pos += (float) size;
        int i0 = (int) pos; const float fr = pos - (float) i0;
        i0 &= size - 1; const int i1 = (i0 + 1) & (size - 1);
        return buf[(size_t) i0] + fr * (buf[(size_t) i1] - buf[(size_t) i0]);
    }
    static float hann (float t) noexcept { const float s = std::sin (juce::MathConstants<float>::pi * t); return s * s; }
    static constexpr int size = 32768;
    static constexpr float win = 12000.0f;
    std::vector<float> buf;
    int w = 0; float d = 0.0f, step = 1.0f;
};

// Reverb with an optional clean octave-up shimmer trail


// Harmony polish: softens "s" and "t" peaks (de-esser) and rounds off the very top,
// so stacked voices never get hissy. Works on the band above ~5 kHz only when it jumps up.
class Polish
{
public:
    // De-esser (above 5 kHz) + harshness tamer (2-5 kHz, the band where pitch-shifted voices bite) + soft top.
    // Both only act when the band sticks out against its own usual level, so a clear voice stays open.
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        hpC = 1.0f - std::exp (-6.2831853f * 5000.0f / (float) sr);
        atk = 1.0f - std::exp (-1.0f / (0.002f * (float) sr));
        rel = 1.0f - std::exp (-1.0f / (0.06f * (float) sr));
        slow = 1.0f - std::exp (-1.0f / (0.3f * (float) sr));
        hAtk = 1.0f - std::exp (-1.0f / (0.004f * (float) sr));
        hRel = 1.0f - std::exp (-1.0f / (0.08f * (float) sr));
        hSlow = 1.0f - std::exp (-1.0f / (0.6f * (float) sr));
        bandG = std::tan (3.14159265f * (float) std::min (3200.0, 0.4 * sr) / (float) sr); bandK = 1.0f / 0.9f;
        for (auto& c : ch) c = {};
        shelfL.reset(); shelfR.reset();
        auto co = juce::dsp::IIR::Coefficients<float>::makeHighShelf (sr, 7500.0, 0.6f, juce::Decibels::decibelsToGain (-2.0f));
        shelfL.coefficients = co; shelfR.coefficients = co;
    }
    void process (float* L, float* R, int n, float amount)
    {
        if (amount <= 0.001f) return;
        for (int i = 0; i < n; ++i)
        {
            float* s[2] = { L + i, R + i };
            for (int c = 0; c < 2; ++c)
            {
                auto& st = ch[c];
                float x = *s[c];
                // ---- harshness: 2-5 kHz band against the whole signal ----
                const float hp = (x - (bandK + bandG) * st.z1 - st.z2) / (1.0f + bandG * (bandK + bandG));
                const float bp = bandG * hp + st.z1; st.z1 = bandG * hp + bp;
                const float lpv = bandG * bp + st.z2; st.z2 = bandG * bp + lpv;
                const float band = bp * bandK;
                const float be = band * band, ae = x * x;
                st.bEnv += (be > st.bEnv ? hAtk : hRel) * (be - st.bEnv);
                st.aEnv += (ae > st.aEnv ? hAtk : hRel) * (ae - st.aEnv);
                const float share = st.bEnv / (st.aEnv + 1.0e-9f);
                st.bRef += hSlow * (share - st.bRef);
                // the band takes more than its usual share (and more than a quarter): pull it down, up to 6 dB
                const float over = share / std::max (0.25f, st.bRef * 1.4f);
                const float hg = over > 1.0f ? std::max (0.5f, 1.0f / std::sqrt (over)) : 1.0f;
                st.hg += (hg < st.hg ? 0.01f : 0.001f) * (hg - st.hg);
                const float cut = amount * (0.16f + 0.84f * (1.0f - st.hg));   // always a touch (-1.5 dB), more when it bites
                x -= band * std::min (0.5f, cut);
                // ---- de-esser ----
                st.lp += hpC * (x - st.lp);
                const float hi = x - st.lp;
                const float e = hi * hi;
                st.env += (e > st.env ? atk : rel) * (e - st.env);
                st.ref += slow * (e - st.ref);                    // the usual amount of top in your voice
                // more than 2.5x the usual top: turn the top down, up to 8 dB
                const float ov = st.env / (st.ref * 2.5f + 1.0e-9f);
                const float g = ov > 1.0f ? std::max (0.4f, 1.0f / std::sqrt (ov)) : 1.0f;
                st.g += (g < st.g ? 0.02f : 0.002f) * (g - st.g);
                const float gg = 1.0f - amount * (1.0f - st.g);
                *s[c] = st.lp + hi * gg;
            }
            *s[0] = shelfL.processSample (*s[0]);
            *s[1] = shelfR.processSample (*s[1]);
        }
    }
    void reset() { for (auto& c : ch) c = {}; shelfL.reset(); shelfR.reset(); }
private:
    struct Ch { float lp = 0.0f, env = 0.0f, ref = 0.0f, g = 1.0f, z1 = 0.0f, z2 = 0.0f, bEnv = 0.0f, aEnv = 0.0f, bRef = 0.2f, hg = 1.0f; };
    Ch ch[2];
    juce::dsp::IIR::Filter<float> shelfL, shelfR;
    double sr = 44100.0;
    float hpC = 0.5f, atk = 0.5f, rel = 0.01f, slow = 0.001f, hAtk = 0.1f, hRel = 0.01f, hSlow = 0.001f, bandG = 0.2f, bandK = 1.0f;
};

#include "CleanHall.h"

// Fixed tone of the harmony bus. Several voices at once pile up around 300 Hz (about 4 dB more than the voice they
// come from): that is what made chords mushy. A little less there, a little more around 1.8 kHz where words are understood.
class HarmonyEq
{
public:
    void prepare (double sampleRate)
    {
        auto mud = juce::dsp::IIR::Coefficients<float>::makePeakFilter (sampleRate, 330.0, 0.8f, juce::Decibels::decibelsToGain (-3.0f));
        auto clear = juce::dsp::IIR::Coefficients<float>::makePeakFilter (sampleRate, 1800.0, 0.6f, juce::Decibels::decibelsToGain (2.0f));
        for (int c = 0; c < 2; ++c) { a[c].coefficients = mud; b[c].coefficients = clear; }
        reset();
    }
    void reset() { for (int c = 0; c < 2; ++c) { a[c].reset(); b[c].reset(); } }
    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i) { L[i] = b[0].processSample (a[0].processSample (L[i])); R[i] = b[1].processSample (a[1].processSample (R[i])); }
    }
private:
    juce::dsp::IIR::Filter<float> a[2], b[2];
};


class ShimmerReverb
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        hall.prepare (sampleRate);
        wet.setSize (2, juce::jmax (1, maxBlock));
        fbL.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        fbR.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        shL.prepare(); shR.prepare(); wetS = shimS = 0.0f; empty = true;
        hpL = hpR = topL = topR = 0.0f;
        preSize = (int) (sr * 0.12) + 2;
        preL.assign ((size_t) preSize, 0.0f); preR.assign ((size_t) preSize, 0.0f); preW = 0;
        inHpL = inHpR = inLpL = inLpR = 0.0f;
        inHpC = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 220.0f / (float) sr);
        inLpC = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 8000.0f / (float) sr);
        topC = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 5000.0f / (float) sr);
    }

    // damping 0..1, preDelayMs 0..100, shimRatio (2 = +12), shimDecay 0..1, shimTone 0..1 (dark..bright)
    void process (float* L, float* R, int n, float mix, float size, float shimmer,
                  float damping = 0.4f, float preDelayMs = 25.0f, float shimRatio = 2.0f, float shimDecay = 0.5f, float shimTone = 0.5f)
    {
        const bool off = mix <= 0.001f && shimmer <= 0.001f;
        if (off && wetS < 1.0e-4f && shimS < 1.0e-4f)
        {
            if (! empty) clear();   // forget the old room, or it would come back the next time you turn the reverb up
            return;
        }
        empty = false;
        if (wet.getNumSamples() < n) { wet.setSize (2, n, false, false, true); fbL.resize ((size_t) n, 0.0f); fbR.resize ((size_t) n, 0.0f); }
        float* wl = wet.getWritePointer (0); float* wr = wet.getWritePointer (1);
        const float fb = shimmer * juce::jlimit (0.2f, 0.88f, 0.45f + 0.45f * shimDecay);
        shL.setRatio (shimRatio); shR.setRatio (shimRatio);
        topC = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * (2000.0f * std::pow (5.0f, shimTone)) / (float) sr);
        // into the reverb: pre-delay, only 220 Hz .. 8 kHz, so the room never muddies the voice
        const int pd = juce::jlimit (1, preSize - 1, (int) (preDelayMs * 0.001 * sr));
        for (int i = 0; i < n; ++i)
        {
            int rd = preW - pd; if (rd < 0) rd += preSize;
            const float dl = preL[(size_t) rd], dr = preR[(size_t) rd];
            preL[(size_t) preW] = L[i]; preR[(size_t) preW] = R[i];
            if (++preW >= preSize) preW = 0;
            inLpL += inLpC * (dl - inLpL); inLpR += inLpC * (dr - inLpR);
            inHpL += inHpC * (inLpL - inHpL); inHpR += inHpC * (inLpR - inHpR);
            wl[i] = (inLpL - inHpL) + fbL[(size_t) i] * fb * shimComp;
            wr[i] = (inLpR - inHpR) + fbR[(size_t) i] * fb * shimComp;
        }

        // a longer shimmer decay also lets the room ring longer, so the knob is clearly audible
        hall.process (wl, wr, n, size, damping, 1.0f + shimmer * (shimDecay - 0.5f) * 1.4f);

        const float wetGain = off ? 0.0f : juce::jmax (mix, shimmer * 0.6f), shimGain = off ? 0.0f : shimmer;
        const float gc = 1.0f - std::exp (-1.0f / (0.015f * (float) sr));
        for (int i = 0; i < n; ++i)
        {
            if (shimmer > 0.001f)
            {
                const float a = shL.process (wl[i]), b = shR.process (wr[i]);
                hpL += 0.02f * (a - hpL); hpR += 0.02f * (b - hpR);
                topL += topC * ((a - hpL) - topL); topR += topC * ((b - hpR) - topR);
                fbL[(size_t) i] = safe (topL); fbR[(size_t) i] = safe (topR);
            }
            else fbL[(size_t) i] = fbR[(size_t) i] = 0.0f;
            wetS += gc * (wetGain - wetS); shimS += gc * (shimGain - shimS);   // switching it never clicks
            // the dry signal stays at full level; the room is added on top
            L[i] = L[i] + wl[i] * wetS + fbL[(size_t) i] * shimS * 0.55f;
            R[i] = R[i] + wr[i] * wetS + fbR[(size_t) i] * shimS * 0.55f;
        }
    }

private:
    void clear()
    {
        hall.reset(); shL.prepare(); shR.prepare();
        for (auto* v : { &fbL, &fbR, &preL, &preR }) std::fill (v->begin(), v->end(), 0.0f);
        hpL = hpR = topL = topR = inHpL = inHpR = inLpL = inLpR = 0.0f; wetS = shimS = 0.0f; empty = true;
    }
    float wetS = 0.0f, shimS = 0.0f; bool empty = true;
    static float safe (float x) { const float a = std::abs (x); return a < 0.8f ? x : std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) * 5.0f), x); }
    double sr = 44100.0;
    CleanHall hall;
    static constexpr float shimComp = 3.0f; // the clean hall is quieter than the old one; keeps the shimmer loop as alive as before
    juce::AudioBuffer<float> wet;
    std::vector<float> fbL, fbR;
    OctaveShifter shL, shR;
    float hpL = 0.0f, hpR = 0.0f, topL = 0.0f, topR = 0.0f, topC = 0.5f;
    std::vector<float> preL, preR;
    int preSize = 2, preW = 0;
    float inHpL = 0.0f, inHpR = 0.0f, inLpL = 0.0f, inLpR = 0.0f, inHpC = 0.03f, inLpC = 0.6f;
};

// Envelope filter: a band-pass that opens with how loud you sing (auto-wah)
class AutoWah
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, maxBlock), 2 };
        f.prepare (spec);
        f.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
        f.setResonance (2.2f);
        env = 0.0f;
    }
    void process (float* L, float* R, const float* control, int n, float mix, float sens, float range)
    {
        if (mix <= 0.001f) return;
        const float atk = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
        const float rel = 1.0f - std::exp (-1.0f / (0.15f * (float) sr));
        const float floorDb = -20.0f - 40.0f * sens;   // sens 0: only loud singing opens it, 1: even soft singing does
        for (int i = 0; i < n; ++i)
        {
            const float a = std::abs (control[i]);
            env += (a - env) * (a > env ? atk : rel);
            // sensitivity: 0 = only loud singing opens it, 1 = even whispering opens it fully
            const float e = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (env, -100.0f) - floorDb) / 30.0f);
            if ((i & 15) == 0) f.setCutoffFrequency (juce::jlimit (60.0f, juce::jmin (12000.0f, 0.45f * (float) sr), 250.0f * std::exp2 (e * (1.0f + range * 5.0f))));
            const float wl = f.processSample (0, L[i]) * 1.6f, wr = f.processSample (1, R[i]) * 1.6f;
            L[i] += mix * (wl - L[i]);
            R[i] += mix * (wr - R[i]);
        }
    }
private:
    double sr = 44100.0;
    juce::dsp::StateVariableTPTFilter<float> f;
    float env = 0.0f;
};

// Lo-fi: lower sample rate and bit depth, slightly dull, mixed in
class LoFi
{
public:
    void prepare (double sampleRate) { sr = sampleRate; hold = 0.0f; hl = hr = 0.0f; lpl = lpr = 0.0f; }
    // bandwidth 0..1 = 1 kHz .. 16 kHz
    void process (float* L, float* R, int n, float mix, float amount, float bandwidth = -1.0f)
    {
        if (mix <= 0.001f) return;
        const float step = 1.0f + amount * 14.0f;
        const float levels = std::exp2 (14.0f - amount * 9.0f);
        const float cut = bandwidth < 0.0f ? (9000.0f - amount * 6000.0f) : 1000.0f * std::pow (16.0f, bandwidth);
        const float lc = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * juce::jmin (cut, 0.45f * (float) sr) / (float) sr);
        for (int i = 0; i < n; ++i)
        {
            hold += 1.0f;
            if (hold >= step) { hold -= step; hl = std::round (L[i] * levels) / levels; hr = std::round (R[i] * levels) / levels; }
            lpl += lc * (hl - lpl); lpr += lc * (hr - lpr);
            L[i] += mix * (lpl - L[i]);
            R[i] += mix * (lpr - R[i]);
        }
    }
private:
    double sr = 44100.0;
    float hold = 0.0f, hl = 0.0f, hr = 0.0f, lpl = 0.0f, lpr = 0.0f;
};

// Clean look-ahead peak limiter: sees peaks 1.5 ms early and turns the level down smoothly
class Limiter
{
public:
    void prepare (double sampleRate, double lookSeconds = 0.0015)
    {
        look = juce::jlimit (8, maxLook - 1, (int) std::lround (lookSeconds * sampleRate));
        atk = 1.0f - std::exp (-4.0f / (float) look);
        rel = 1.0f - std::exp (-1.0f / (0.15f * (float) sampleRate));
        gain = 1.0f; holdG = 1.0f; holdCount = 0; w = 0;
        std::fill (std::begin (bl), std::end (bl), 0.0f);
        std::fill (std::begin (br), std::end (br), 0.0f);
    }
    int latency() const { return look; }
    void process (float* L, float* R, int n, float threshold = 0.8f)
    {
        for (int i = 0; i < n; ++i)
        {
            const float pk = std::max (std::abs (L[i]), std::abs (R[i]));
            const float target = pk > threshold ? threshold / pk : 1.0f;
            if (target <= holdG) { holdG = target; holdCount = look + 1; }
            else if (--holdCount <= 0) holdG = target;
            gain += (holdG - gain) * (holdG < gain ? atk : rel);
            const int rd = (w - look + maxLook) % maxLook;
            bl[w] = L[i]; br[w] = R[i];
            w = (w + 1) % maxLook;
            L[i] = bl[rd] * gain; R[i] = br[rd] * gain;
        }
    }
private:
    static constexpr int maxLook = 512;
    float bl[maxLook] {}, br[maxLook] {};
    int look = 64, holdCount = 0, w = 0;
    float atk = 0.1f, rel = 0.001f, gain = 1.0f, holdG = 1.0f;
};
