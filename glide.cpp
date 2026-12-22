// V2 engine checks (no JUCE): chord glide (voice leading, legato/always, added notes, pedal, pyramid),
// voicing, humanize, consonants, low latency. Prints OK/FAIL per check.
#define _ALLOW_KEYWORD_MACROS 1   // MSVC: allow the test-only trick below
#define private public
#include "HarmonizerEngine.h"
#include "Sequencer.h"
#include "Riser.h"
#include "Master.h"
#include <cstdio>
#include <random>
#include <set>
#include <string>

static int fails = 0;
static void check (bool ok, const std::string& what) { printf ("%s  %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (! ok) ++fails; }

struct Rig
{
    float sr = 48000.0f;
    HarmonizerEngine h;
    Sequencer q { h };
    HarmonizerEngine::Params p;
    double ph = 0.0; int64_t pos = 0; float noise = 0.0f; float amp = 0.15f; float hz = 196.0f;
    std::mt19937 g { 3 }; std::normal_distribution<float> nd { 0.0f, 1.0f };
    std::vector<float> L, R;
    Rig (float s = 48000.0f) : sr (s) { p.dry = 0.0f; p.release = 0.3f; p.attack = 0.01f; h.prepare (sr); h.setParams (p); q.setSampleRate (sr); }
    void set() { h.setParams (p); }
    void run (double seconds)
    {
        const int N = (int) (seconds * sr);
        std::vector<float> in (64), l (64), r (64), d (64), dd (64), s1 (64), s2 (64);
        for (int done = 0; done < N;)
        {
            const int len = std::min (64, std::min (N - done, std::max (1, q.samplesToNextEvent())));
            for (int i = 0; i < len; ++i)
            {
                const double t = (double) (pos + i) / sr;
                ph += hz * (1.0 + 0.003 * std::sin (6.2832 * 5.0 * t)) / sr;
                float s = 0.0f;   // voice-like: many harmonics falling off
                for (int hn = 1; hn <= 12; ++hn) s += (float) std::sin (6.2832 * ph * hn) / (float) hn;
                in[(size_t) i] = amp * 0.6f * s + noise * nd (g);
            }
            h.process (in.data(), l.data(), r.data(), d.data(), dd.data(), s1.data(), s2.data(), len);
            q.advance (len); q.fire();
            for (int i = 0; i < len; ++i) { L.push_back (l[(size_t) i]); R.push_back (r[(size_t) i]); }
            pos += len; done += len;
        }
    }
    std::multiset<int> gatedNotes() const
    {
        std::multiset<int> s;
        for (auto& v : h.voices) if (v.active && ! v.pending && (v.gate || v.sustained)) s.insert (v.note);
        return s;
    }
    int audible() const { int k = 0; for (auto& v : h.voices) if (v.active && v.env.out > 0.05f) ++k; return k; }
    float pitchOf (int note) const { for (auto& v : h.voices) if (v.active && v.note == note && (v.gate || v.sustained)) return HarmonizerEngine::basePitch (v); return -1.0f; }
};

static double clicks (const std::vector<float>& x, size_t a, size_t b)
{
    std::vector<double> d; double mx = 0;
    for (size_t i = a + 2; i < b; ++i) { const double v = std::abs (x[i] - 2 * x[i - 1] + x[i - 2]); d.push_back (v); mx = std::max (mx, v); }
    std::nth_element (d.begin(), d.begin() + (long) (d.size() * 0.99), d.end());
    return mx / (d[(size_t) (d.size() * 0.99)] + 1e-12);
}
static double rms (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += x[i] * x[i]; return std::sqrt (s / std::max<size_t> (1, b - a)); }

int main()
{
    printf ("--- chord glide ---\n");
    {   // legato: C E G held, B D G comes before C E G is let go -> C->B, E->D, G stays; no extra voices
        Rig r; r.p.chordGlide = 0.6f; r.p.glideLegato = true; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (1.2);
        for (int k : { 59, 62 }) r.h.noteOn (k, 0.8f);   // G is the common tone: it stays held
        r.run (0.05);   // chord window has passed: voices are moving
        const float pB = r.pitchOf (59), pD = r.pitchOf (62);
        printf ("     50 ms into the glide: voice for B at %.2f, voice for D at %.2f\n", pB, pD);
        check (pB > 59.05f && pB <= 60.0f && pD > 62.05f && pD <= 64.0f, "voices slide from C->B and E->D (nearest note, smallest movement)");
        check (r.gatedNotes().size() <= 6 && r.audible() == 3, "no new voices start, the old ones move over (3 audible)");
        const size_t a = r.L.size();
        for (int k : { 60, 64 }) r.h.noteOff (k);
        r.run (0.8);
        check (std::abs (r.pitchOf (59) - 59.0f) < 0.01f && std::abs (r.pitchOf (62) - 62.0f) < 0.01f, "voices land exactly on the new chord");
        check (r.gatedNotes() == std::multiset<int> { 59, 62, 67 }, "letting go of the old keys does not stop the moved voices");
        const double c = clicks (r.L, a - (size_t) (0.1 * r.sr), r.L.size());
        printf ("     click ratio during glide %.1f\n", c);
        check (c < 8.0, "glide is click-free");
    }
    {   // legato mode: release first, then new chord -> no glide (new voices)
        Rig r; r.p.chordGlide = 0.6f; r.p.glideLegato = true; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (1.0); for (int k : { 60, 64, 67 }) r.h.noteOff (k);
        r.run (0.05); for (int k : { 59, 62, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.05);
        check (std::abs (r.pitchOf (59) - 59.0f) < 0.01f, "legato mode: detached chord starts fresh (no glide)");
    }
    {   // always mode: release first, then new chord -> glide from the fading voices
        Rig r; r.p.chordGlide = 0.6f; r.p.glideLegato = false; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (1.0); for (int k : { 60, 64, 67 }) r.h.noteOff (k);
        r.run (0.1); for (int k : { 59, 62, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.06);
        check (r.pitchOf (59) > 59.05f && r.pitchOf (62) > 62.05f, "always mode: detached chord glides from the fading voices");
    }
    {   // adding one note to a held chord must not steal a voice
        Rig r; r.p.chordGlide = 0.6f; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.5); r.h.noteOn (71, 0.8f); r.run (0.1);
        check (r.gatedNotes() == std::multiset<int> { 60, 64, 67, 71 }, "adding a 7th to a held chord keeps the chord (4 voices)");
    }
    {   // 4 -> 3 voices and 3 -> 5 voices
        Rig r; r.p.chordGlide = 0.4f; r.set();
        r.run (0.3); for (int k : { 48, 55, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.5); for (int k : { 50, 57, 65 }) r.h.noteOn (k, 0.8f);
        r.run (0.05); for (int k : { 48, 55, 64, 67 }) r.h.noteOff (k);
        r.run (0.6);
        check (r.gatedNotes() == std::multiset<int> { 50, 57, 65 }, "4-note chord to 3-note chord: 3 voices move, 1 fades");
        for (int k : { 48, 52, 55, 59, 62 }) r.h.noteOn (k, 0.8f);
        r.run (0.05); for (int k : { 50, 57, 65 }) r.h.noteOff (k);
        r.run (0.6);
        check (r.gatedNotes() == std::multiset<int> { 48, 52, 55, 59, 62 }, "3-note chord to 5-note chord: 3 move, 2 fade in");
    }
    {   // pedal: chord, pedal down, let go, new chord -> glides
        Rig r; r.p.chordGlide = 0.5f; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.h.setSustain (true); r.run (0.4); for (int k : { 60, 64, 67 }) r.h.noteOff (k);
        r.run (0.3); for (int k : { 62, 65, 69 }) r.h.noteOn (k, 0.8f);
        r.run (0.06);
        check (r.gatedNotes() == std::multiset<int> { 60, 62, 64, 65, 67, 69 }, "with the pedal down, the next chord is added to the one that stands");
        r.h.setSustain (false); r.run (1.0);
        check (r.gatedNotes() == std::multiset<int> { 62, 65, 69 }, "pedal up keeps the new (held) chord");
    }
    {   // pyramid: entering notes take over fading voices of the last chord
        Rig r; r.p.chordGlide = 0.4f; r.p.glideLegato = false; r.set();
        r.q.setMode (Sequencer::ModePyramid); r.q.setStepSamples (r.sr * 0.15); r.q.setStyle (Sequencer::Legato, 0.8f, 0.8f);
        r.run (0.3); for (int k : { 60, 64, 67 }) r.q.keyDown (k, 0.8f);
        r.run (0.8); for (int k : { 60, 64, 67 }) r.q.keyUp (k);
        r.run (0.02); for (int k : { 62, 65, 69 }) r.q.keyDown (k, 0.8f);
        r.run (0.05);
        float p = r.pitchOf (62);
        printf ("     pyramid: first new note at %.2f 50 ms after it entered\n", p);
        check (p > 60.0f && p < 64.0f && std::abs (p - 62.0f) > 0.05f, "pyramid: the first new note glides out of the old chord");
        r.run (0.8);
        check (r.gatedNotes() == std::multiset<int> { 62, 65, 69 }, "pyramid stacks the full new chord");
    }
    {   // vocoder follows the glide
        Rig r; r.p.chordGlide = 0.5f; r.p.blend = 1.0f; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.6); for (int k : { 59, 62, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.06);
        bool moving = false; for (auto& v : r.h.vocoder.voices) if (v.env.active() && v.note == 59 && v.gPos > 0.0f && v.gPos < 1.0f) moving = true;
        check (moving, "vocoder voices glide with the harmonizer");
        int active = 0; for (auto& v : r.h.vocoder.voices) if (v.env.active() && v.env.stage != 3) ++active;
        check (active == 3, "vocoder: no extra synth voices");
    }

    {   // a chord that is rolled a little (40 ms between the keys) must arrive complete
        Rig r; r.p.chordGlide = 0.3f; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) { r.h.noteOn (k, 0.8f); r.run (0.04); }
        r.run (0.4);
        check (r.gatedNotes() == std::multiset<int> { 60, 64, 67 }, "a rolled chord keeps all its notes with chord glide on");
    }
    {   // two notes added to a held chord: the held keys come back
        Rig r; r.p.chordGlide = 0.3f; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (0.5); for (int k : { 71, 74 }) r.h.noteOn (k, 0.8f);
        r.run (1.0);
        check (r.gatedNotes() == std::multiset<int> { 60, 64, 67, 71, 74 }, "keys you keep holding never lose their voice for good");
    }

    printf ("--- notes build up, one key = one note (v2.9) ---\n");
    for (bool pedal : { false, true })
    {   // chord glide on: one held (or pedalled) note, one more on top: both sound, none slides away
        Rig r; r.p.chordGlide = 0.4f; r.set(); r.run (0.3); r.h.noteOn (60, 0.8f); r.run (0.5);
        if (pedal) { r.h.setSustain (true); r.h.noteOff (60); r.run (0.2); }
        r.h.noteOn (64, 0.8f); r.run (0.06);
        check (r.gatedNotes() == std::multiset<int> { 60, 64 } && std::abs (r.pitchOf (60) - 60.0f) < 0.01f && std::abs (r.pitchOf (64) - 64.0f) < 0.01f,
               pedal ? "a note the pedal holds stays when you add one" : "a held note stays when you add one on top");
    }
    {   // a note you let go keeps its own fade when you play the next one
        auto tail = [] (bool add) { Rig r; r.p.ringOut = true; r.p.release = 3.0f; r.set(); r.run (0.3); r.h.noteOn (60, 0.8f); r.run (0.8); r.h.noteOff (60); r.run (0.1); if (add) r.h.noteOn (67, 0.8f); r.run (0.8);
                                    float e = 0.0f; for (auto& v : r.h.voices) if (v.active && v.note == 60) e = v.env.out; return e; };
        const float a = tail (false), b = tail (true); printf ("     fading note 0.8 s later: alone %.3f, with a new note %.3f\n", a, b);
        check (b > 0.05f && b > 0.95f * a, "a fading note is not cut short by the next one");
    }
    {   // you stopped singing, a note rings: added keys join in; long after everything is gone they stay silent
        Rig r; r.p.ringOut = true; r.p.sustain = 5.0f; r.set(); r.run (0.3); r.h.noteOn (60, 0.8f); r.run (1.0); r.amp = 0.0f; r.run (0.6);
        const double one = rms (r.L, (size_t) (1.7 * r.sr), r.L.size()); r.h.noteOn (64, 0.8f); r.h.noteOn (67, 0.8f); r.run (0.4);
        const double three = rms (r.L, r.L.size() - (size_t) (0.2 * r.sr), r.L.size()); float l64 = 0.0f; for (auto& v : r.h.voices) if (v.active && v.note == 64) l64 = v.lvl;
        printf ("     ringing: one note %.4f, three notes %.4f\n", one, three);
        check (l64 > 0.0f && three > 0.8 * one, "keys added to a ringing note ring along");
        for (int k : { 60, 64, 67 }) r.h.noteOff (k); r.run (3.0); const size_t q = r.L.size(); r.h.noteOn (62, 0.8f); r.run (0.5);
        check (rms (r.L, q, r.L.size()) < 1.0e-4, "with nothing ringing a key stays silent until you sing");
    }
    {   // one key: no extra voices, whatever is switched on; a chord gets them
        for (int vc = 0; vc < 5; ++vc)
        {
            Rig r; r.p.pureSingle = true; r.p.voicing = vc; r.p.swell = 1.0f; r.p.subOctave = 1.0f; r.set(); r.run (0.3); r.h.noteOn (60, 0.8f); r.run (0.5);
            int extra = 0; for (auto& a : r.h.aux) if (a.active) ++extra;
            const bool alone = extra == 0 && r.h.heldPitches() == 1;
            r.h.noteOn (64, 0.8f); r.h.noteOn (67, 0.8f); r.run (0.3); extra = 0; for (auto& a : r.h.aux) if (a.active) ++extra;
            check (alone && extra > 0, "voicing " + std::to_string (vc) + ": one key is one note, the chord is big");
        }
    }

    printf ("--- rise pad and mix chain (v2.9) ---\n");
    for (float sr : { 44100.0f, 48000.0f, 96000.0f, 192000.0f })
    {
        Riser z; z.prepare (sr); z.setTempo (120.0f); std::vector<float> o; double ph = 0; bool ok = true;
        for (int i = 0; i < (int) (11.0f * sr); ++i)
        {
            if (i == (int) sr) z.press();
            if (i == (int) (5.0f * sr)) z.release();
            ph += 220.0 / sr; const float s = i < (int) (5.0f * sr) ? 0.15f * (float) (std::sin (6.2832 * ph) + 0.4 * std::sin (12.566 * ph)) : 0.0f;
            z.tick (s, s, s, s); o.push_back (z.outL); if (! std::isfinite (z.outL) || ! std::isfinite (z.outR) || std::abs (z.outL) > 3.0f) ok = false;
        }
        auto part = [&] (float a, float b) { return rms (o, (size_t) (a * sr), (size_t) (b * sr)); };
        printf ("     %.0f Hz: before %.3f, top %.3f, burst %.3f, click %.1f\n", sr, part (0.3f, 1.0f), part (4.5f, 5.0f), part (5.0f, 5.3f), clicks (o, (size_t) (1.2f * sr), (size_t) (5.5f * sr)));
        check (ok && part (4.5f, 5.0f) > part (0.3f, 1.0f) && part (5.0f, 5.3f) > part (0.3f, 1.0f), "rise builds and bursts");
        check (! z.isBusy() && part (10.5f, 11.0f) < 1.0e-5, "rise ends in silence");
        Riser y; y.prepare (sr); float mx = 0.0f; y.press(); for (int i = 0; i < (int) (3.0f * sr); ++i) { if (i == (int) (2.0f * sr)) y.release(); y.tick (0, 0, 0, 0); mx = std::max (mx, std::abs (y.outL)); }
        check (mx == 0.0f, "rise without any sound is silent (no noise)");
    }
    {
        std::vector<float> l, r; for (int i = 0; i < 96000; ++i) { const double t = i / 48000.0; l.push_back (0.2f * (float) std::sin (6.2832 * 220 * t)); r.push_back (0.2f * (float) std::sin (6.2832 * 330 * t)); }
        for (int c = 0; c < 3; ++c)
        {
            std::vector<float> a = l, b = r; Master m; m.set (c == 2 ? 9.0f : 0.0f, c == 2 ? 9.0f : 0.0f, c == 2 ? 9.0f : 0.0f, c == 0 ? 0.0f : 1.0f, c == 0 ? 0.0f : 1.0f, c == 1 ? 0.0f : 1.0f); m.prepare (48000);
            for (int i = 0; i < 96000; i += 480) { if (c == 2 && i == 48000) m.set (-9.0f, -9.0f, -9.0f, 0.0f, 0.0f, 0.0f); m.process (a.data() + i, b.data() + i, 480); }
            double sd = 0, md = 0; bool ok = true; for (int i = 24000; i < 96000; ++i) { sd += std::pow (a[(size_t) i] - b[(size_t) i], 2); md += std::pow (a[(size_t) i] + b[(size_t) i], 2); if (! std::isfinite (a[(size_t) i]) || std::abs (a[(size_t) i]) > 2.0f) ok = false; }
            printf ("     mix chain %d: side against middle %.2f, click %.1f\n", c, std::sqrt (sd / md), clicks (a, 24000, 96000));
            check (ok && sd < 0.45 * md && clicks (a, 24000, 96000) < 12.0, "mix chain stays clean, the sides never take over");
        }
    }

    printf ("--- no singing = no sound (v2.3) ---\n");
    {
        auto lvl = [] (Rig& r, double from, double to) { const size_t a = (size_t) (from * r.sr), b = std::min (r.L.size(), (size_t) (to * r.sr)); return rms (r.L, a, b) + rms (r.R, a, b); };
        for (float gate : { 0.0f, 0.03f })
        {   // sing, stop, then press a chord: silence
            Rig r; r.p.gate = gate; r.set(); r.run (1.5); r.amp = 0.0f; r.run (1.0);
            for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
            r.run (1.0);
            check (lvl (r, 2.5, 3.5) < 1.0e-4, "a chord pressed without singing stays silent");
        }
        for (bool ring : { false, true })
        {   // sing on a chord, stop and let go: it fades, it never comes back
            Rig r; r.p.ringOut = ring; r.p.sustain = 4.0f; r.p.release = 1.0f; r.set();
            r.run (0.3); for (int k : { 57, 60, 64 }) r.h.noteOn (k, 0.8f);
            r.run (1.2); for (int k : { 57, 60, 64 }) r.h.noteOff (k);
            r.amp = 0.0f; r.run (1.0);
            double low = 1.0, back = 0.0;
            for (double t = 1.5; t < 2.4; t += 0.02) { const double e = lvl (r, t, t + 0.02); if (e > low * 1.6 && e > 1.0e-3) back = std::max (back, e / low); low = std::min (low, e); }
            check (back == 0.0, ring ? "ring-out on: one smooth fade, no slapback" : "ring-out off: no slapback after letting go");
        }
        {   // a short quiet tone (chair, key thump) must not bring the chord back
            Rig r; r.set(); r.run (0.3); for (int k : { 57, 60, 64 }) r.h.noteOn (k, 0.8f);
            r.run (1.2); r.amp = 0.0f; r.run (1.5); r.amp = 0.0008f; r.run (0.1); r.amp = 0.0f; r.run (1.0);
            check (lvl (r, 3.1, 4.1) < 0.02 * lvl (r, 0.8, 1.4), "a short noise does not bring a held chord back");
        }
        {   // a 60 ms hole in the singing (T, K): the harmonies carry on
            Rig r; r.set(); r.run (0.3); for (int k : { 57, 60, 64 }) r.h.noteOn (k, 0.8f);
            r.run (1.0); r.amp = 0.0f; r.run (0.06); r.amp = 0.15f; r.run (0.5);
            const double before = lvl (r, 1.0, 1.25); double low = 1.0;
            for (double t = 1.28; t < 1.5; t += 0.01) low = std::min (low, lvl (r, t, t + 0.02));
            printf ("     60 ms hole: level drops to %.0f%%\n", 100.0 * low / before);
            check (low > 0.4 * before, "short holes in the singing do not tear the chord");
        }
        {   // singing between two semitones: the chord stays in tune
            Rig r; r.p.follow = 1.0f; r.hz = 196.0f * std::exp2 (0.45f / 12.0f); r.set(); r.run (2.0);
            check (std::abs (r.h.devSmooth) < 12.0f, "singing a little off does not pull the chord out of tune");
        }
    }

    printf ("--- voicing ---\n");
    for (int vc = 0; vc < 5; ++vc)
    {
        Rig r; r.p.voicing = vc; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (1.0);
        const bool lo = r.h.aux[1].active && r.h.aux[1].note == 48, hi = r.h.aux[2].active && r.h.aux[2].note == 79;
        int down = 0; for (auto& v : r.h.voices) if (v.active && v.voicingOct == -1) ++down;
        const double e = rms (r.L, (size_t) (0.8 * r.sr), r.L.size()) + rms (r.R, (size_t) (0.8 * r.sr), r.R.size());
        printf ("     voicing %d: bass double %d, top double %d, voices an octave down %d, level %.3f\n", vc, lo, hi, down, e);
        const bool ok = (vc == 0 && ! lo && ! hi && down == 0) || (vc == 1 && lo && ! hi) || (vc == 2 && ! lo && hi)
                     || (vc == 3 && lo && hi) || (vc == 4 && ! lo && ! hi && down == 1);
        check (ok, "voicing " + std::to_string (vc) + " builds the right voices");
    }
    {
        Rig r; r.p.voicing = HarmonizerEngine::BassTop; r.set();
        r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
        r.run (1.0); for (int k : { 60, 64, 67 }) r.h.noteOff (k);
        r.run (1.5);
        check (! r.h.aux[1].active && ! r.h.aux[2].active, "voicing doubles stop when you let go");
    }

    printf ("--- swell (v2.7) ---\n");
    {
        auto swellNotes = [] (std::vector<int> keys, int voicing)
        {
            Rig r; r.p.swell = 1.0f; r.p.voicing = voicing; r.set(); r.run (0.3);
            for (int k : keys) r.h.noteOn (k, 0.8f);
            r.run (0.8);
            std::set<int> s; for (int k = 3; k < HarmonizerEngine::numAux; ++k) if (r.h.aux[k].active && r.h.aux[k].gate) s.insert (r.h.aux[k].note);
            return s;
        };
        for (int vc = 0; vc < 5; ++vc)
        {
            bool onlyC = true; for (int x : swellNotes ({ 60 }, vc)) if (x % 12 != 0) onlyC = false;
            check (onlyC, "one key, swell full, voicing " + std::to_string (vc) + ": a C stays a C");
        }
        const auto chord = swellNotes ({ 60, 64, 67 }, 0);
        check (chord.size() == 5, "a chord still grows by five voices");
        bool rootOk = true; for (int x : swellNotes ({ 64, 67, 72 }, 0)) if (x % 12 == 6 || x % 12 == 1) rootOk = false;   // C/E: no F#, no C#
        check (rootOk, "an inverted chord gets the colours of its real root");
    }

    printf ("--- word ends (v2.7) ---\n");
    {   // the voice dies away in steps of on / off: the harmonies must not flutter with it
        Rig r; r.set(); r.run (0.3); for (int k : { 57, 60, 64 }) r.h.noteOn (k, 0.8f);
        r.run (1.0);
        for (int i = 0; i < 6; ++i) { r.amp = i % 2 ? 0.05f : 0.0f; r.run (0.03); }
        r.amp = 0.0f; r.run (0.8);
        double prev = 1.0, up = 0.0;
        for (double x = 1.32; x < 1.7; x += 0.015) { const size_t a = (size_t) (x * r.sr); const double e = rms (r.L, a, a + 960) + 1.0e-6; if (x > 1.32) up = std::max (up, e / prev); prev = e; }
        const double after = rms (r.L, (size_t) (2.05 * r.sr), r.L.size());
        printf ("     biggest step up %.2f, 0.5 s later %.5f\n", up, after);
        check (up < 1.6, "word ends fade without a shutter");
        check (after < 1.0e-3, "nothing is left half a second after you stop");
    }

    printf ("--- ringing chords stay clean (v2.8) ---\n");
    {
        // the same chord twice: after the key goes up (or after you stop) the microphone hears something, or nothing at all.
        // Whatever differs is what leaks into the ringing chord.
        auto play = [] (bool letGo, float ampAfter, float hzAfter, float noiseAfter)
        {
            Rig r; r.p.ringOut = true; r.p.release = 1.5f; r.p.sustain = 6.0f; r.p.consonants = 1.0f; r.p.leveling = 0.5f; r.p.follow = 1.0f; r.p.character = 0.4f; r.set();
            r.run (0.3); for (int k : { 48, 60, 64 }) r.h.noteOn (k, 0.8f);
            r.run (1.5); if (letGo) for (int k : { 48, 60, 64 }) r.h.noteOff (k);
            r.run (0.03); r.amp = ampAfter; r.hz = hzAfter; r.noise = noiseAfter; r.run (1.6);
            return r;
        };
        auto leak = [] (const Rig& a, const Rig& b)
        {
            const size_t i0 = (size_t) (1.95 * 48000), i1 = (size_t) (3.3 * 48000); double d = 0, e = 0;
            for (size_t i = i0; i < i1; ++i) { d += std::pow (a.L[i] - b.L[i], 2) + std::pow (a.R[i] - b.R[i], 2); e += a.L[i] * a.L[i] + a.R[i] * a.R[i]; }
            return 10.0 * std::log10 (d / (e + 1e-20) + 1e-20);
        };
        const Rig quiet = play (true, 0.0f, 196.0f, 0.0f), sing = play (true, 0.15f, 261.0f, 0.01f);
        printf ("     let go, you sing on: leak %.1f dB\n", leak (quiet, sing));
        check (rms (quiet.L, (size_t) (1.95 * 48000), (size_t) (2.3 * 48000)) > 0.003, "a chord you let go fades out instead of stopping");
        check (leak (quiet, sing) < -40.0, "a chord you let go does not hear what you sing next");
        const Rig still = play (false, 0.0f, 196.0f, 0.0f), breath = play (false, 0.0f, 196.0f, 0.004f);
        printf ("     held, a breath after singing: leak %.1f dB\n", leak (still, breath));
        check (rms (still.L, (size_t) (3.0 * 48000), (size_t) (3.3 * 48000)) > 0.003, "a held chord rings on");
        check (leak (still, breath) < -30.0, "breath does not get into a held chord");
    }
    {   // every way to press a chord gives the same picture: the bass stays in the middle
        for (auto keys : { std::vector<int> { 45, 60, 64 }, std::vector<int> { 64, 45, 60 } })
        {
            Rig r; r.p.width = 1.0f; r.set(); r.run (0.3); for (int k : keys) r.h.noteOn (k, 0.8f);
            r.run (0.5); float p = 1.0f; for (auto& v : r.h.voices) if (v.active && v.note == 45) p = std::abs (v.panS) * std::min (1.0f, std::max (0.15f, (v.glidePitch - 43.0f) / 14.0f));
            check (p < 0.2f, "low notes stay in the middle, whatever key comes first");
        }
    }

    printf ("--- humanize ---\n");
    {
        Rig a; a.run (0.3); for (int k : { 60, 64, 67 }) a.h.noteOn (k, 0.8f); a.run (2.0);
        Rig b; b.p.humanize = 1.0f; b.set(); b.run (0.3); for (int k : { 60, 64, 67 }) b.h.noteOn (k, 0.8f); b.run (2.0);
        double d = 0, e = 0; for (size_t i = 0; i < a.L.size(); ++i) { d += std::pow (a.L[i] - b.L[i], 2); e += a.L[i] * a.L[i]; }
        printf ("     humanize difference %.3f\n", std::sqrt (d / e));
        check (std::sqrt (d / e) > 0.2, "humanize changes the voices");
        bool finite = true; for (float x : b.L) if (! std::isfinite (x)) finite = false;
        check (finite, "humanize output clean");
        // onsets are spread out
        Rig c; c.p.humanize = 1.0f; c.set(); c.run (0.3); for (int k : { 60, 64, 67, 71 }) c.h.noteOn (k, 0.8f);
        int delayed = 0; for (auto& v : c.h.voices) if (v.active && v.hDelay > 0) ++delayed;
        check (delayed >= 2, "humanize: voices come in at slightly different times");
        c.h.noteOff (60); c.h.noteOff (64); c.h.noteOff (67); c.h.noteOff (71); c.run (2.0);
        int act = 0; for (auto& v : c.h.voices) if (v.active) ++act;
        check (act == 0, "humanize: a quick tap does not leave a hanging voice");
    }

    printf ("--- consonants ---\n");
    {
        auto runCons = [] (float cons)
        {
            Rig r; r.p.consonants = cons; r.set();
            r.run (0.3); for (int k : { 60, 64, 67 }) r.h.noteOn (k, 0.8f);
            r.run (0.5);
            // "s" burst while singing goes on, then pure "sss" with no voice
            r.noise = 0.08f; r.run (0.3); r.amp = 0.0f; r.run (0.15); r.amp = 0.15f; r.noise = 0.0f; r.run (0.5);
            return r;
        };
        auto a = runCons (0.0f), b = runCons (1.0f);
        const size_t s0 = (size_t) (0.8 * 48000), s1 = (size_t) (1.25 * 48000);
        double d = 0, e = 0, lr = 0, ll = 0, rr = 0;
        for (size_t i = s0; i < s1; ++i) { const double x = b.L[i] - a.L[i], y = b.R[i] - a.R[i]; d += x * x + y * y; e += a.L[i] * a.L[i] + a.R[i] * a.R[i]; lr += x * y; ll += x * x; rr += y * y; }
        const double corr = lr / std::sqrt (ll * rr + 1e-20);
        printf ("     consonant layer level %.3f of the voices, L/R correlation %.2f\n", std::sqrt (d / e), corr);
        check (std::sqrt (d / e) > 0.05, "consonants knob adds S/T/breath to the voices");
        check (corr < 0.9, "consonants are spread in stereo");
    }

    printf ("--- low latency ---\n");
    for (float lowest : { 78.0f, 104.0f })
    {
        Rig n; n.p.lowestHz = lowest; n.set();
        Rig l; l.p.lowestHz = lowest; l.p.lowLatency = true; l.set();
        const double msN = 1000.0 * n.h.getLatencySamples() / 48000.0, msL = 1000.0 * l.h.getLatencySamples() / 48000.0;
        n.run (0.3); l.run (0.3);
        for (int k : { 57, 60, 64 }) { n.h.noteOn (k, 0.8f); l.h.noteOn (k, 0.8f); }
        n.run (2.0); l.run (2.0);
        const double cN = clicks (n.L, (size_t) (0.5 * 48000), n.L.size()), cL = clicks (l.L, (size_t) (0.5 * 48000), l.L.size());
        const double eN = rms (n.L, 48000, n.L.size()), eL = rms (l.L, 48000, l.L.size());
        printf ("     lowest %.0f Hz: normal %.1f ms (click %.1f, level %.3f), low latency %.1f ms (click %.1f, level %.3f), voiced %d\n",
                lowest, msN, cN, eN, msL, cL, eL, (int) l.h.isVoiced());
        check (msL < msN * 0.7 && cL < 8.0 && eL > eN * 0.6 && l.h.isVoiced(), "low latency at lowest " + std::to_string ((int) lowest) + " Hz: shorter, clean, same level");
    }
    {   // low latency, pitch tracking still exact
        for (float f : { 82.4f, 196.0f, 440.0f })
        {
            Rig l; l.p.lowLatency = true; l.p.lowestHz = 78.0f; l.set(); l.hz = f; l.run (1.0);
            const double cents = 1200.0 * std::log2 (l.h.currentPitchHz() / f);
            check (l.h.isVoiced() && std::abs (cents) < 5.0, "low latency pitch tracking " + std::to_string ((int) f) + " Hz (" + std::to_string (cents).substr (0, 5) + " cents)");
        }
    }

    printf ("\n%d problem(s)\n", fails);
    return fails ? 1 : 0;
}
