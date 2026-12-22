// Arp check: sing a steady tone, hold a chord, the arp must keep stepping as long as the chord is held.
// Prints the level of every arp step (one line per setting) and fails if a step goes quiet.
//   arptest
#include "cfg.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
using namespace juce;

static int runOne (const std::map<String, float>& set, double singStop, const char* label, bool printNotes, std::vector<int> notes = { 57, 60, 64 })
{
    HarmonizerProcessor p;
    std::map<String, float> s = { { "arp_mode", 2 }, { "reverb", 0 }, { "delay_mix", 0 }, { "shimmer", 0 }, { "dry", 0 }, { "tempo_src", 1 }, { "bpm", 120 }, { "chorus_mix", 0 }, { "ring_mode", 2 } };
    for (auto& kv : set) s[kv.first] = kv.second;
    for (auto& kv : s) if (auto* q = p.apvts.getParameter (kv.first)) q->setValueNotifyingHost (q->convertTo0to1 (kv.second)); else printf ("NO PARAM %s\n", kv.first.toRawUTF8());
    const double sr = 48000; const int bs = 256;
    p.prepareToPlay (sr, bs);
    AudioBuffer<float> b (2, bs);
    const double holdEnd = 10.0, total = 10.5;
    double ph = 0; std::vector<float> mono;
    for (int pos = 0; pos < (int) (total * sr); pos += bs)
    {
        MidiBuffer m;
        if (pos == bs * 4) for (int n : notes) m.addEvent (MidiMessage::noteOn (1, n, (uint8) 100), 0);
        if (pos <= (int) (holdEnd * sr) && pos + bs > (int) (holdEnd * sr)) for (int n : notes) m.addEvent (MidiMessage::noteOff (1, n), 0);
        for (int i = 0; i < bs; ++i)
        {
            const double t = (pos + i) / sr;
            ph += 220.0 * (1.0 + 0.01 * std::sin (6.2832 * 5.5 * t)) / sr;
            const float a = t < singStop ? 0.2f : 0.0f;
            // voice-like: many harmonics, falling about 6 dB per octave, a formant bump near 700 Hz
            double sum = 0; for (int k = 1; k <= 24; ++k) { const double f = 220.0 * k; sum += std::sin (6.2832 * ph * k) / k * (1.0 + 1.5 * std::exp (-std::pow ((f - 700.0) / 300.0, 2))); }
            const float v = a * 0.6f * (float) sum;
            b.setSample (0, i, v); b.setSample (1, i, v);
        }
        p.processBlock (b, m);
        for (int i = 0; i < bs; ++i) mono.push_back (std::sqrt (0.5f * (b.getSample (0, i) * b.getSample (0, i) + b.getSample (1, i) * b.getSample (1, i))));   // stereo power (panned notes count fully)
    }
    // 1/8 at 120 BPM = 0.25 s per step; level of each step
    const int stepN = (int) (0.25 * sr);
    std::vector<double> lv;
    for (size_t a = (size_t) (0.1 * sr); a + stepN < (size_t) (holdEnd * sr); a += stepN) { double e = 0; for (int i = 0; i < stepN; ++i) e += mono[a + i] * mono[a + i]; lv.push_back (10 * std::log10 (e / stepN + 1e-12)); }
    double best = -200; for (auto v : lv) best = std::max (best, v);
    int quiet = 0; for (auto v : lv) if (v < best - 25) ++quiet;
    printf ("%-34s steps %zu, quiet %d |", label, lv.size(), quiet);
    for (size_t i = 0; i < lv.size(); i += 2) printf (" %3.0f", lv[i]);
    printf ("\n");
    (void) printNotes;
    return quiet > 2 ? 1 : 0;
}

int main()
{
    ScopedJuceInitialiser_GUI init;
    int fails = 0;
    fails += runOne ({}, 99, "default, singing", false);
    fails += runOne ({ { "arp_oct", 2 } }, 99, "2 octaves, singing", false);
    fails += runOne ({ { "arp_oct", 3 } }, 99, "3 octaves, singing", false);
    fails += runOne ({ { "arp_style", 1 } }, 99, "legato, singing", false);
    fails += runOne ({ { "arp_style", 2 } }, 99, "swell, singing", false);
    fails += runOne ({}, 2.0, "default, stop singing at 2 s", false);
    fails += runOne ({ { "arp_oct", 2 } }, 2.0, "2 oct, stop singing at 2 s", false);
    if (getenv ("ARP_DEBUG"))
        for (int nn : { 57, 64 }) runOne ({ { "arp_mode", 0 } }, 2.0, ("held, stop at 2 s: " + String (nn)).toRawUTF8(), false, { nn });
    if (getenv ("ARP_DEBUG"))
        for (int nn : { 45, 57, 64, 69, 76, 81, 88 }) runOne ({ { "arp_mode", 0 } }, 99, ("held note " + String (nn)).toRawUTF8(), false, { nn });
    printf ("\n%d problem(s)\n", fails);
    return fails;
}
