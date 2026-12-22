// Tone check: a voice-like test signal (many harmonics, a formant, an "s" every second) through every preset
// with a chord held. Writes the input and each preset's output as raw stereo float, for spectrum analysis.
//   tone <outdir>
#include "cfg.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include <random>
#include <cstdlib>
using namespace juce;

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    const File out (File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "tone_out"));
    out.createDirectory();
    const double sr = 48000; const int bs = 256;
    const bool knobs = argc > 2 && String (argv[2]) == "knobs";   // weird bank: mix up to 80 %, then the intensity fader 0 -> 100 % while you sing
    const double total = knobs ? 11.0 : 9.0, stopAt = knobs ? 9.0 : 5.0;
    // TONE_IN=file: raw mono float at 48 kHz (e.g. a recorded voice) instead of the synthetic voice, looped
    std::vector<float> voiceIn;
    if (const char* fin = std::getenv ("TONE_IN"))
    {
        MemoryBlock mb; File (fin).loadFileAsData (mb);
        voiceIn.resize (mb.getSize() / 4); memcpy (voiceIn.data(), mb.getData(), voiceIn.size() * 4);
    }
    const bool swellMode = argc > 2 && String (argv[2]) == "swell";   // harmony swell fader 0 -> 100 % over 8 s
    const int np = knobs ? WeirdKnobs::Count : swellMode ? 1 : (int) harmPresets().size();
    for (int pr = (knobs || swellMode) ? 0 : -1; pr < np; ++pr)
    {
        HarmonizerProcessor p;
        if (pr >= 0 && ! knobs && ! swellMode) p.setCurrentProgram (pr);
        if (swellMode) p.setCurrentProgram (2);
        if (knobs) { p.setCurrentProgram (0); if (auto* q = p.apvts.getParameter ("tempo_src")) q->setValueNotifyingHost (1.0f); }
        if (auto* q = p.apvts.getParameter ("dry")) q->setValueNotifyingHost (0.0f);
        if (auto* q = p.apvts.getParameter ("sustain")) q->setValueNotifyingHost (0.0f);   // no ring-out: the tail is only the room
        if (auto* q = p.apvts.getParameter ("release")) q->setValueNotifyingHost (0.0f);
        if (const char* env = std::getenv ("TONE_SET"))   // extra settings for experiments: "id=value,id=value" (plain values)
            for (auto& kv : StringArray::fromTokens (env, ",", ""))
                if (auto* q = p.apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false)))
                    q->setValueNotifyingHost (q->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
        p.prepareToPlay (sr, bs);
        AudioBuffer<float> b (2, bs);
        std::mt19937 g (3); std::normal_distribution<float> nd (0, 1);
        double ph = 0; float hp1 = 0, hp2 = 0;
        std::vector<float> inSig, o;
        for (int pos = 0; pos < (int) (total * sr); pos += bs)
        {
            MidiBuffer m;
            if (pos == bs * 4) for (int nn : { 50, 57, 60, 64 }) m.addEvent (MidiMessage::noteOn (1, nn, (uint8) 96), 0);
            if (pos <= (int) (stopAt * sr) && pos + bs > (int) (stopAt * sr)) for (int nn : { 50, 57, 60, 64 }) m.addEvent (MidiMessage::noteOff (1, nn), 0);
            for (int i = 0; i < bs; ++i)
            {
                const double t = (pos + i) / sr;
                ph += 220.0 * (1.0 + (std::getenv ("TONE_NOVIB") ? 0.0 : 0.006) * std::sin (6.2832 * 5.3 * t)) / sr;
                double sum = 0; for (int k = 1; k <= 40; ++k) { const double f = 220.0 * k; if (f > 20000) break; sum += std::sin (6.2832 * ph * k) / k * (1.0 + 1.5 * std::exp (-std::pow ((f - 700.0) / 300.0, 2)) + 0.8 * std::exp (-std::pow ((f - 2600.0) / 500.0, 2))); }
                // "s": 120 ms of high noise every second
                const double ts = std::fmod (t, 1.0);
                const float nz = nd (g); hp1 += 0.5f * (nz - hp1); hp2 += 0.5f * ((nz - hp1) - hp2);
                const float s = ts > 0.85 && ts < 0.97 ? (nz - hp1 - hp2) * 0.12f : 0.0f;
                float v = 0.12f * (float) sum * (ts > 0.82 && ts < 1.0 ? 0.05f : 1.0f) + s;
                if (! voiceIn.empty()) v = voiceIn[(size_t) ((pos + i) % (int) voiceIn.size())];
                if (t >= stopAt) v = 0.0f;   // stop singing at 5 s and let go of the keys: from then on you hear the room
                b.setSample (0, i, v); b.setSample (1, i, v); inSig.push_back (v);
            }
            if (knobs)   // mix: 0 for 1 s, up to 80 % by 1.5 s, down again at 9.5-10.5 s; intensity: 0 -> 100 % from 1.5 to 8.5 s
            {
                const double t = pos / sr;
                const float mix = (float) (0.8 * juce::jlimit (0.0, 1.0, t < 1.0 ? 0.0 : (t < 1.5 ? (t - 1.0) / 0.5 : (t < 9.5 ? 1.0 : 1.0 - (t - 9.5)))));
                const float inten = (float) juce::jlimit (0.0, 1.0, (t - 1.5) / 7.0);
                if (auto* q = p.apvts.getParameter (WeirdKnobs::paramId (pr))) q->setValueNotifyingHost (mix);
                if (auto* q = p.apvts.getParameter (WeirdKnobs::intensityId (pr))) q->setValueNotifyingHost (inten);
            }
            if (swellMode) if (auto* q = p.apvts.getParameter ("swell")) q->setValueNotifyingHost ((float) juce::jlimit (0.0, 1.0, (pos / sr - 0.5) / 7.0));
            p.processBlock (b, m);
            for (int i = 0; i < bs; ++i) { o.push_back (b.getSample (0, i)); o.push_back (b.getSample (1, i)); }
        }
        const String name = swellMode ? String ("swell") : knobs ? "knob" + String (pr + 1) + "_" + String (WeirdKnobs::name (pr)).replaceCharacter (' ', '_')
                          : pr < 0 ? String ("default") : String (pr) + "_" + String (harmPresets()[(size_t) pr].name).replaceCharacter (' ', '_');
        { FileOutputStream f (out.getChildFile (name + ".f32")); f.setPosition (0); f.truncate(); f.write (o.data(), o.size() * 4); }
        if (pr < 0 || (knobs && pr == 0)) { FileOutputStream f (out.getChildFile ("input.f32")); f.setPosition (0); f.truncate(); f.write (inSig.data(), inSig.size() * 4); }
        printf ("%s  heals %d\n", name.toRawUTF8(), p.healCount.load());
    }
    return 0;
}
