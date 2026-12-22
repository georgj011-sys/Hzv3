#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const float lowestNoteHz[] = { 78.0f, 104.0f, 140.0f, 185.0f };   // a little below E2, A2, D3, G3
    const double arpRateBeats[] = { 1.0, 0.5, 0.25, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0 };
    const double delaySyncBeats[] = { 0.0, 1.0, 0.5, 0.75, 0.25, 2.0 / 3.0 };
    const double tremRateBeats[] = { 1.0, 0.5, 0.25, 1.0 / 3.0 };

    juce::NormalisableRange<float> skewed (float lo, float hi, float centre)
    {
        juce::NormalisableRange<float> r (lo, hi);
        r.setSkewForCentre (centre);
        return r;
    }
}

// Replaces anything broken (NaN, infinity, absurd peaks) with silence.
// Returns true if something was broken, so the stage that caused it can be reset.
static bool sanitize (float* x, int n)
{
    bool bad = false;
    for (int i = 0; i < n; ++i)
        if (! std::isfinite (x[i]) || std::abs (x[i]) > 1000.0f) { x[i] = 0.0f; bad = true; }
    return bad;
}

juce::AudioProcessorValueTreeState::ParameterLayout HarmonizerProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto add = [&p] (const char* id, const char* name, NormalisableRange<float> r, float def, const char* unit = "")
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
                                                            AudioParameterFloatAttributes().withLabel (unit)));
    };
    auto unit = [] { return NormalisableRange<float> (0.0f, 1.0f); };
    auto toggle = [&p] (const char* id, const char* name, bool def)
    { p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto choice = [&p] (const char* id, const char* name, StringArray items, int def)
    { p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };

    // MAIN
    add ("blend",       "Harmonizer / Vocoder", unit(), 0.0f);
    add ("dry",         "My Voice",      unit(), 0.0f);
    add ("harmony",     "Harmonies",     NormalisableRange<float> (0.0f, 1.5f), 0.9f);
    add ("tone",        "Filter",        skewed (200.0f, 20000.0f, 2500.0f), 20000.0f, "Hz");
    toggle ("tone_on",  "Filter On", true);
    add ("tone_res",    "Filter Resonance", unit(), 0.25f);

    // VOICE
    add ("input",       "Input Gain",    NormalisableRange<float> (-12.0f, 36.0f), 12.0f, "dB");
    add ("sens",        "Sensitivity",   NormalisableRange<float> (0.0f, 100.0f), 75.0f, "%");
    add ("gate",        "Noise Gate",    NormalisableRange<float> (-80.0f, -20.0f), -80.0f, "dB");
    add ("leveling",    "Leveling",      unit(), 0.15f);
    add ("formant",     "Formant",       NormalisableRange<float> (-1.0f, 1.0f), 0.0f);
    add ("consonants",  "Consonants",    unit(), 0.3f);
    add ("follow",      "Follow Pitch",  unit(), 0.6f);
    add ("warmth",      "Warmth",        unit(), 0.25f);
    add ("suboct",      "Octave Down",   unit(), 0.0f);
    add ("attack",      "Attack",        skewed (5.0f, 800.0f, 40.0f), 15.0f, "ms");
    add ("release",     "Release",       skewed (0.03f, 6.0f, 0.8f), 1.0f, "s");
    add ("sustain",     "Sustain",       skewed (0.0f, 10.0f, 3.0f), 6.0f, "s");
    add ("width",       "Width",         unit(), 0.6f);
    choice ("lowest",   "Lowest Sung Note", StringArray { "E2 (bass)", "A2", "D3", "G3 (high voice)" }, 0);
    choice ("dry_timing", "My Voice Timing", StringArray { "Direct (live)", "Aligned" }, 0);

    // V2: choir
    add ("chord_glide", "Chord Glide",   skewed (0.0f, 2.0f, 0.35f), 0.0f, "s");
    choice ("glide_mode", "Glide Mode",  StringArray { "Always", "Legato" }, 1);
    choice ("voicing",  "Voicing",       StringArray { "Close", "Bass Down", "Top Up", "Bass + Top", "Spread" }, 0);
    add ("humanize",    "Humanize",      unit(), 0.0f);
    // V2: setup
    choice ("latency_mode", "Latency",   StringArray { "Normal", "Low Latency" }, 0);
    choice ("midi_out", "MIDI Out",      StringArray { "Off", "Melody", "Melody + Harmonies" }, 0);

    // VOCODER
    choice ("voc_type", "Vocoder Sound", StringArray { "Saw Pad", "Strings", "Glass", "Hollow Pulse", "Noise Choir" }, 0);
    add ("voc_shift", "Vocoder Formant", NormalisableRange<float> (-1.0f, 1.0f), 0.0f);
    add ("voc_sib",   "Vocoder Sibilance", unit(), 0.4f);
    add ("voc_resp",  "Vocoder Smoothness", unit(), 0.3f);
    add ("voc_width", "Vocoder Width", unit(), 0.7f);

    // PYRAMID / ARP
    choice ("arp_mode",  "Arp Mode",     StringArray { "Off", "Pyramid", "Arp" }, 0);
    choice ("arp_order", "Arp Order",    StringArray { "Up", "Down", "Up-Down", "Down-Up", "Crawl", "Outside-In", "Inside-Out", "Random", "As played" }, 0);
    choice ("arp_rate",  "Arp Rate",     StringArray { "1/4", "1/8", "1/16", "1/4 T", "1/8 T", "1/16 T" }, 1);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "arp_steps", 1 }, "Arp Steps",
                 NormalisableRange<float> (0.0f, 16.0f, 1.0f), 0.0f,
                 AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v < 0.5f ? String ("All") : String ((int) v); })
                                                .withValueFromStringFunction ([] (const String& t) { return t.trim().equalsIgnoreCase ("all") ? 0.0f : t.getFloatValue(); })));
    add ("arp_gate",     "Arp Gate",     NormalisableRange<float> (0.05f, 1.0f), 0.6f);
    add ("arp_oct",      "Arp Octaves",  NormalisableRange<float> (1.0f, 3.0f, 1.0f), 1.0f);
    choice ("arp_style", "Arp Sound",    StringArray { "Pluck", "Legato", "Swell" }, 0);
    add ("arp_release",  "Arp Release",  skewed (0.03f, 3.0f, 0.3f), 0.2f, "s");
    add ("arp_spread",   "Arp Spread",   unit(), 0.7f);
    choice ("tempo_src", "Tempo Source", StringArray { "Host", "Own" }, 0);
    add ("bpm",          "Own Tempo",    NormalisableRange<float> (40.0f, 240.0f, 0.1f), 100.0f, "BPM");

    // EFFECTS (on/off switches are bypasses; the mix knobs at 0 also mean off)
    toggle ("chorus_on", "Chorus On", true);   add ("chorus_mix", "Chorus Mix", unit(), 0.08f);
    add ("chorus_rate", "Chorus Rate", skewed (0.05f, 5.0f, 0.6f), 0.6f, "Hz"); add ("chorus_depth", "Chorus Depth", unit(), 0.35f);
    toggle ("phaser_on", "Phaser On", true);   add ("phaser_mix", "Phaser Mix", unit(), 0.0f);
    add ("phaser_rate", "Phaser Rate", skewed (0.02f, 5.0f, 0.4f), 0.2f, "Hz"); add ("phaser_depth", "Phaser Depth", unit(), 0.6f);
    toggle ("wah_on", "Envelope Filter On", true); add ("wah_mix", "Envelope Filter", unit(), 0.0f);
    add ("wah_sens", "Envelope Sensitivity", unit(), 0.5f); add ("wah_range", "Envelope Range", unit(), 0.6f);
    toggle ("trem_on", "Tremolo On", false);   add ("trem_depth", "Tremolo Depth", unit(), 0.5f);
    choice ("trem_rate", "Tremolo Rate", StringArray { "1/4", "1/8", "1/16", "1/8 T" }, 1);
    add ("trem_shape", "Tremolo Shape", unit(), 0.0f);
    toggle ("lofi_on", "Lo-Fi On", false);     add ("lofi_mix", "Lo-Fi Mix", unit(), 0.5f);
    add ("lofi_amount", "Lo-Fi Amount", unit(), 0.4f);
    add ("lofi_bw", "Lo-Fi Bandwidth", unit(), 0.55f);
    toggle ("delay_on", "Delay On", true);     add ("delay_mix", "Delay Mix", unit(), 0.0f);
    choice ("delay_sync", "Delay Sync", StringArray { "Free", "1/4", "1/8", "1/8 dotted", "1/16", "1/4 T" }, 3);
    add ("delay_time", "Delay Time", skewed (40.0f, 1500.0f, 375.0f), 375.0f, "ms");
    add ("feedback", "Delay Feedback", NormalisableRange<float> (0.0f, 0.9f), 0.4f);
    toggle ("reverb_on", "Reverb On", true);   add ("reverb", "Reverb Mix", unit(), 0.3f);
    add ("size", "Room Size", unit(), 0.8f);
    add ("rev_damp", "Reverb Damping", unit(), 0.4f);
    add ("rev_pre", "Reverb Pre-delay", NormalisableRange<float> (0.0f, 100.0f), 25.0f, "ms");
    toggle ("shimmer_on", "Shimmer On", true); add ("shimmer", "Shimmer", unit(), 0.0f);
    choice ("shim_int", "Shimmer Interval", StringArray { "+12", "+7", "+19", "+24", "-12" }, 0);
    add ("shim_decay", "Shimmer Decay", unit(), 0.5f);
    add ("shim_tone", "Shimmer Tone", unit(), 0.5f);
    add ("output", "Output", NormalisableRange<float> (-24.0f, 12.0f), 0.0f, "dB");

    // PADS
    toggle ("pad_latch", "Pads Latch", false);
    add ("glide_time", "Glide Time", skewed (0.02f, 1.5f, 0.2f), 0.25f, "s");

    // AFTERTOUCH
    toggle ("at_on", "Aftertouch On", true);
    add ("at_response", "Aftertouch Response", skewed (0.005f, 1.0f, 0.1f), 0.08f, "s");
    toggle ("at_swell_on", "AT Swell On", true);      add ("at_swell", "AT Swell", unit(), 0.6f);
    toggle ("at_shimmer_on", "AT Shimmer On", true);  add ("at_shimmer", "AT Shimmer", unit(), 0.5f);
    toggle ("at_reverb_on", "AT Reverb On", true);    add ("at_reverb", "AT Reverb", unit(), 0.4f);
    toggle ("at_filter_on", "AT Filter On", false);   add ("at_filter", "AT Filter", unit(), 0.6f);
    toggle ("at_vib_on", "AT Vibrato On", false);     add ("at_vib", "AT Vibrato", unit(), 0.4f);
    toggle ("at_detune_on", "AT Detune On", false);   add ("at_detune", "AT Detune", unit(), 0.4f);
    toggle ("at_formant_on", "AT Formant On", false); add ("at_formant", "AT Formant", NormalisableRange<float> (-1.0f, 1.0f), 0.5f);

    // VELOCITY
    add ("velocity", "Velocity To Level", unit(), 0.6f);
    add ("vel_curve", "Velocity Curve", unit(), 0.5f);
    toggle ("vel_bright_on", "Velocity Brightness On", false);  add ("vel_bright", "Velocity Brightness", unit(), 0.3f);
    toggle ("vel_attack_on", "Velocity Soft Attack On", false); add ("vel_attack", "Velocity Soft Attack", unit(), 0.5f);
    toggle ("vel_send_on", "Velocity Echo Send On", false);   add ("vel_send", "Velocity Echo Send", unit(), 0.5f);

    // V2.1: weird knobs (always added at the end, so MIDI-learn maps saved with v2.0 keep pointing at the right knobs)
    choice ("knob_bank", "Knob Bank", StringArray { "Sound", "Weird" }, 0);
    for (int i = 0; i < WeirdKnobs::Count; ++i) add (WeirdKnobs::paramId (i), (String (WeirdKnobs::name (i)) + " Mix").toRawUTF8(), unit(), 0.0f);

    // V2.2 (again appended at the end): KeyLab faders = weird intensities + harmony swell; voice character, breath
    for (int i = 0; i < WeirdKnobs::Count; ++i) add (WeirdKnobs::intensityId (i), (String (WeirdKnobs::name (i)) + " Intensity").toRawUTF8(), unit(), 0.3f);
    add ("swell", "Harmony Swell", unit(), 0.0f);
    toggle ("character_on", "Voice Character On", true); add ("character", "Voice Character", unit(), 0.55f);
    toggle ("breath_on", "Breath On", false);            add ("breath", "Breath", unit(), 0.35f);

    // V2.3 (appended at the end)
    add ("low_cut", "Low Cut", skewed (20.0f, 200.0f, 80.0f), 80.0f, "Hz");
    choice ("ring_mode", "Ring Out", StringArray { "Off", "Held notes", "Held + Arp" }, 1);   // v2.8: on from the start

    // V2.4: the wheels
    add ("bend_range", "Pitch Bend Range", NormalisableRange<float> (1.0f, 12.0f, 1.0f), 2.0f, "st");
    add ("mod_depth", "Modulation Vibrato", unit(), 0.5f);

    // V2.5
    add ("voice_clean", "Voice Clean", unit(), 0.6f);

    // V2.7: what the modulation wheel does (mod_depth = how much)
    choice ("mod_target", "Modulation Wheel", StringArray { "Vibrato", "Chorus", "Filter", "Space" }, 0);

    // V2.9: one key = one note; the end of the chain (MIX page)
    choice ("single_note", "One Key Plays", StringArray { "Just that note", "Big" }, 0);
    add ("mix_low", "Mix Low", NormalisableRange<float> (-9.0f, 9.0f), 0.0f, "dB");
    add ("mix_mid", "Mix Mid", NormalisableRange<float> (-9.0f, 9.0f), 0.0f, "dB");
    add ("mix_high", "Mix High", NormalisableRange<float> (-9.0f, 9.0f), 0.0f, "dB");
    add ("mix_smooth", "Mix Smooth", unit(), 0.35f);
    add ("mix_glue", "Mix Glue", unit(), 0.2f);
    add ("mix_width", "Mix Width", unit(), 0.75f);

    // V3.0: evens out the swells
    add ("steady", "Steady", unit(), 0.75f);

    return { p.begin(), p.end() };
}

HarmonizerProcessor::HarmonizerProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Voice", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (auto& c : ccMap) c = -1;
    for (auto& d : ccDirty) d = false;
    {
        // parameter numbers of the 8 MAIN knobs in both banks (the KeyLab map swaps between them)
        static const char* sound[8] = { "blend", "harmony", "wah_mix", "tone", "chorus_mix", "delay_mix", "reverb", "shimmer" };
        const auto& ps = getParameters();
        for (int k = 0; k < 8; ++k) { soundKnobIdx[(size_t) k] = -1; weirdKnobIdx[(size_t) k] = -1; }
        for (int i = 0; i < ps.size(); ++i)
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (ps[i]))
                for (int k = 0; k < 8; ++k)
                {
                    if (rp->paramID == sound[k]) soundKnobIdx[(size_t) k] = i;
                    if (rp->paramID == WeirdKnobs::paramId (k)) weirdKnobIdx[(size_t) k] = i;
                }
    }
    startTimerHz (10);
    taps.reserve (8);
    for (int i = 0; i < PadFx::Count; ++i)
    {
        padMap[(size_t) i] = 10 * 128 + 36 + i;   // default: pads on MIDI channel 10, notes C1 upwards
        padOn[(size_t) i] = false;
        uiPadRequest[(size_t) i] = 0;
    }
    loadControllerFile();   // what you learned once is there in every new instance
}

bool HarmonizerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void HarmonizerProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    {
        HarmonizerEngine::Params ep;
        ep.lowestHz = lowestNoteHz[juce::jlimit (0, 3, (int) val ("lowest"))];
        ep.lowLatency = (int) val ("latency_mode") == 1;
        engine.setParams (ep);
    }
    engine.prepare (sampleRate);
    seq.setSampleRate (sampleRate);
    seq.allOff();
    lastLowest = -1.0f; lastWarmth = -1.0f;

    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxChunk, 2 };
    chorus.prepare (spec); chorus.setCentreDelay (9.0f); chorus.setFeedback (0.0f);
    phaser.prepare (spec); phaser.setCentreFrequency (900.0f); phaser.setFeedback (0.45f);
    atFilter.prepare (spec); atFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass); atFilter.setResonance (0.9f);
    toneFilter.prepare (spec); toneFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass); toneFilter.setResonance (0.75f);
    juce::dsp::ProcessSpec mspec { sampleRate, (juce::uint32) maxChunk, 1 };
    warmL.prepare (mspec); warmR.prepare (mspec);
    wah.prepare (sampleRate, maxChunk);
    lofi.prepare (sampleRate);
    delay.prepare (sampleRate);
    reverb.prepare (sampleRate, maxChunk);
    polish.prepare (sampleRate);
    harmEq.prepare (sampleRate);
    weird.prepare (sampleRate);
    wknobs.prepare (sampleRate);
    master.set (val ("mix_low"), val ("mix_mid"), val ("mix_high"), val ("mix_smooth"), val ("mix_glue"), val ("mix_width"));
    master.prepare (sampleRate); bigSm = bigT = 1.0f;
    lastLowLat = engine.getParams().lowLatency;
    limiter.prepare (sampleRate, lastLowLat ? 0.0008 : 0.0015);
    lastLowest = engine.getParams().lowestHz;
    latencySamples = engine.getLatencySamples() + limiter.latency();
    setLatencySamples (latencySamples.load());

    for (auto* v : { &mono, &hL, &hR, &dryV, &dryD, &sL, &sR }) v->assign ((size_t) maxChunk, 0.0f);
    events.reserve (1024);
    outGain.reset (sampleRate, 0.05);
    inGain.reset (sampleRate, 0.05);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (val ("output")));
    inGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (val ("input")));
    aftertouch = atSmooth = chanAt = 0.0f; for (auto& a : polyAt) a = 0.0f;
    lcZ1 = lcZ2 = 0.0f; bendNorm = modTarget = modSm = 0.0f;
    tremPhase = 0.0; toneSm = val ("tone");
    for (auto& p : padOn) p = false;
    midiOut.ensureSize (4096);
    midiFlush = true;
}

//==============================================================================
// MIDI Out: the sung melody (channel 1) and the harmony notes (channel 2)
void HarmonizerProcessor::flushMidiOut (int samplePos)
{
    if (melodyNote >= 0) midiOut.addEvent (juce::MidiMessage::noteOff (1, melodyNote), samplePos);
    for (int k = 0; k < 128; ++k) if (harmOn[(size_t) k]) midiOut.addEvent (juce::MidiMessage::noteOff (2, k), samplePos);
    harmOn.reset();
    melodyNote = -1; melodyCand = -1; melodyCandSamples = melodyQuietSamples = 0;
}

void HarmonizerProcessor::updateMidiOut (int pos, int offset)
{
    const int elapsed = juce::jmax (0, pos - midiOutLast);
    midiOutLast = pos;
    const int at = offset + juce::jmax (0, pos - 1);
    const int mode = juce::jlimit (0, 2, (int) val ("midi_out"));
    if (mode != lastMidiOutMode) { flushMidiOut (at); lastMidiOutMode = mode; }
    if (mode == 0) return;

    // melody: the detected note, with hysteresis (no flutter between neighbours) and a short hold over gaps
    if (engine.isVoiced())
    {
        melodyQuietSamples = 0;
        const float semis = 69.0f + 12.0f * std::log2 (juce::jmax (20.0f, engine.currentPitchHz()) / 440.0f);
        if (melodyNote >= 0 && std::abs (semis - (float) melodyNote) < 0.8f) melodyCand = -1;
        else
        {
            const int cand = juce::jlimit (0, 127, (int) std::lround (semis));
            if (cand == melodyCand) melodyCandSamples += elapsed; else { melodyCand = cand; melodyCandSamples = elapsed; }
            if (melodyCandSamples >= (int) (0.035 * currentSampleRate))
            {
                if (melodyNote >= 0) midiOut.addEvent (juce::MidiMessage::noteOff (1, melodyNote), at);
                const float lvl = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (inputLevel.load(), -60.0f) + 48.0f) / 48.0f);
                midiOut.addEvent (juce::MidiMessage::noteOn (1, cand, (juce::uint8) juce::jlimit (20, 127, (int) (30 + 97 * lvl))), at);
                melodyNote = cand; melodyCand = -1;
            }
        }
    }
    else if (melodyNote >= 0)
    {
        melodyQuietSamples += elapsed;
        if (melodyQuietSamples >= (int) (0.08 * currentSampleRate)) { midiOut.addEvent (juce::MidiMessage::noteOff (1, melodyNote), at); melodyNote = -1; }
    }

    // harmonies: whatever the voices play (keys, pedal, arp, pyramid, chord glide)
    for (int k = 0; k < 128; ++k)
    {
        const bool held = mode == 2 && engine.noteHeld (k);
        if (held != harmOn[(size_t) k])
        {
            harmOn[(size_t) k] = held;
            midiOut.addEvent (held ? juce::MidiMessage::noteOn (2, k, (juce::uint8) 100) : juce::MidiMessage::noteOff (2, k), at);
        }
    }
}

void HarmonizerProcessor::timerCallback()
{
    // message thread: hosts must not be told about latency changes from inside processBlock
    const int lat = latencySamples.load();
    if (lat > 0 && lat != getLatencySamples()) setLatencySamples (lat);
    if (anyCcDirty.load() || padsDirty.load()) saveControllerFile();
}

double HarmonizerProcessor::currentBpm()
{
    if ((int) val ("tempo_src") == 0)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    if (*b > 20.0) return *b;
    return (double) val ("bpm");
}

//==============================================================================
// The 8 KeyLab encoders control the 8 big knobs on MAIN. When you switch the bank (SOUND / WEIRD),
// every encoder that was learned to knob k of one bank moves over to knob k of the other.
void HarmonizerProcessor::applyKnobBank()
{
    const int bank = (int) val ("knob_bank");
    if (lastBank < 0) { lastBank = bank; return; }
    if (bank == lastBank) return;
    lastBank = bank;
    for (auto& c : ccMap)
    {
        const int idx = c.load();
        for (int k = 0; k < 8; ++k)
        {
            if (idx == soundKnobIdx[(size_t) k] && idx >= 0) { c = weirdKnobIdx[(size_t) k]; break; }
            if (idx == weirdKnobIdx[(size_t) k] && idx >= 0) { c = soundKnobIdx[(size_t) k]; break; }
        }
    }
}

//==============================================================================
void HarmonizerProcessor::startCcLearn (const juce::String& paramID)
{
    const auto& params = getParameters();
    for (int i = 0; i < params.size(); ++i)
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[i]))
            if (rp->paramID == paramID) { ccLearn = i; return; }
}

void HarmonizerProcessor::forgetCc (const juce::String& paramID)
{
    const auto& params = getParameters();
    for (auto& c : ccMap)
    {
        const int idx = c.load();
        if (idx >= 0 && idx < params.size())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[idx]))
                if (rp->paramID == paramID) c = -1;
    }
    // forget it in the file too (there the 8 big knobs are written down as the SOUND bank)
    int idx = paramIndexOf (paramID);
    if ((lastBank >= 0 ? lastBank : (int) val ("knob_bank")) == 1) idx = otherBank (idx);
    if (juce::isPositiveAndBelow (idx, params.size()))
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[idx])) forgottenIds.addIfNotAlreadyThere (rp->paramID);
    anyCcDirty = true;
}

//==============================================================================
// Your controller assignments belong to your keyboard, not to a sound: they are kept in one file, every new instance
// starts with them, and no preset takes them away. Presets and projects carry a copy (for another computer).
juce::File HarmonizerProcessor::controllerFile() { return userPresetFolder().getChildFile ("MIDI Learn.xml"); }

int HarmonizerProcessor::otherBank (int idx) const
{
    if (idx >= 0)
        for (int k = 0; k < 8; ++k)
        {
            if (idx == soundKnobIdx[(size_t) k]) return weirdKnobIdx[(size_t) k];
            if (idx == weirdKnobIdx[(size_t) k]) return soundKnobIdx[(size_t) k];
        }
    return idx;
}

juce::String HarmonizerProcessor::ccText() const
{
    const bool weirdBank = (lastBank >= 0 ? lastBank : (int) val ("knob_bank")) == 1;
    const auto& ps = getParameters();
    juce::String s;
    for (int i = 0; i < 128; ++i)
    {
        int idx = ccMap[(size_t) i].load();
        if (weirdBank) idx = otherBank (idx);
        if (idx >= 0 && idx < ps.size())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (ps[idx])) s << i << ":" << rp->paramID << ",";
    }
    return s;
}

juce::String HarmonizerProcessor::padText() const
{
    juce::String s;
    for (int i = 0; i < PadFx::Count; ++i) s << padMap[(size_t) i].load() << ",";
    return s;
}

bool HarmonizerProcessor::padsAreDefault() const
{
    for (int i = 0; i < PadFx::Count; ++i) if (padMap[(size_t) i].load() != 10 * 128 + 36 + i) return false;
    return true;
}

void HarmonizerProcessor::fillControllers (const juce::String& knobs, const juce::String& pads, bool remember)
{
    const bool weirdBank = (lastBank >= 0 ? lastBank : (int) val ("knob_bank")) == 1;
    juce::StringArray items; items.addTokens (knobs, ",", "");
    for (auto& it : items)
    {
        if (! it.containsChar (':')) continue;
        const int cc = it.upToFirstOccurrenceOf (":", false, false).getIntValue();
        int idx = paramIndexOf (it.fromFirstOccurrenceOf (":", false, false));
        if (weirdBank) idx = otherBank (idx);
        if (idx < 0 || ! juce::isPositiveAndBelow (cc, 128) || ccMap[(size_t) cc].load() >= 0) continue;
        bool used = false; for (auto& c : ccMap) if (c.load() == idx) used = true;
        if (used) continue;
        ccMap[(size_t) cc] = idx;
        if (remember) { ccDirty[(size_t) cc] = true; anyCcDirty = true; }
    }
    juce::StringArray pd; pd.addTokens (pads, ",", ""); pd.removeEmptyStrings();
    if (pd.size() >= (int) PadFx::Count && padsAreDefault())
    {
        for (int i = 0; i < PadFx::Count; ++i) padMap[(size_t) i] = pd[i].getIntValue();
        if (remember && ! padsAreDefault()) padsDirty = true;
    }
}

void HarmonizerProcessor::loadControllerFile()
{
    if (auto xml = juce::XmlDocument::parse (controllerFile()))
        if (xml->hasTagName ("GlizzarineControllers"))
            fillControllers (xml->getStringAttribute ("knobs"), xml->getStringAttribute ("pads"), false);
}

void HarmonizerProcessor::saveControllerFile()
{
    const bool knobsChanged = anyCcDirty.exchange (false), padsChanged = padsDirty.exchange (false);
    if (! knobsChanged && ! padsChanged) return;

    // read it again first: another instance may have learned something in the meantime
    juce::StringArray lines; juce::String pads;
    if (auto old = juce::XmlDocument::parse (controllerFile()))
        if (old->hasTagName ("GlizzarineControllers"))
        {
            lines.addTokens (old->getStringAttribute ("knobs"), ",", "");
            pads = old->getStringAttribute ("pads");
        }
    lines.removeEmptyStrings();
    auto dropId = [&lines] (const juce::String& id)
    { for (int i = lines.size(); --i >= 0;) if (lines[i].fromFirstOccurrenceOf (":", false, false) == id) lines.remove (i); };
    auto dropCc = [&lines] (const juce::String& cc)
    { for (int i = lines.size(); --i >= 0;) if (lines[i].upToFirstOccurrenceOf (":", false, false) == cc) lines.remove (i); };

    for (const auto& id : forgottenIds) dropId (id);
    forgottenIds.clear();
    juce::StringArray now; now.addTokens (ccText(), ",", ""); now.removeEmptyStrings();
    for (const auto& line : now)
    {
        const juce::String cc = line.upToFirstOccurrenceOf (":", false, false), id = line.fromFirstOccurrenceOf (":", false, false);
        const int number = cc.getIntValue();
        if (! juce::isPositiveAndBelow (number, 128) || ! ccDirty[(size_t) number].exchange (false)) continue;
        dropId (id); dropCc (cc);
        lines.add (line);
    }
    if (padsChanged || pads.isEmpty()) pads = padText();

    juce::XmlElement xml ("GlizzarineControllers");
    xml.setAttribute ("version", GLZH_VERSION);
    xml.setAttribute ("knobs", lines.joinIntoString (","));
    xml.setAttribute ("pads", pads);
    if (userPresetFolder().createDirectory()) xml.writeTo (controllerFile());
}

int HarmonizerProcessor::paramIndexOf (const juce::String& paramID) const
{
    const auto& ps = getParameters();
    for (int i = 0; i < ps.size(); ++i)
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (ps[i]))
            if (rp->paramID == paramID) return i;
    return -1;
}

int HarmonizerProcessor::ccFor (const juce::String& paramID) const
{
    const auto& params = getParameters();
    for (int cc = 0; cc < 128; ++cc)
    {
        const int idx = ccMap[(size_t) cc].load();
        if (idx >= 0 && idx < params.size())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (params[idx]))
                if (rp->paramID == paramID) return cc;
    }
    return -1;
}

juce::String HarmonizerProcessor::padLabel (int fx) const
{
    const int code = padMap[(size_t) fx].load();
    if (code < 0) return "-";
    return juce::MidiMessage::getMidiNoteName (code % 128, true, true, 3) + "  ch " + juce::String (code / 128);
}

void HarmonizerProcessor::setPad (int fx, bool onState)
{
    padOn[(size_t) fx] = onState;
    switch (fx)
    {
        case PadFx::Freeze:    weird.set (WeirdFX::Freeze, onState); break;
        case PadFx::Stutter8:  weird.set (WeirdFX::Stutter8, onState); break;
        case PadFx::Stutter16: weird.set (WeirdFX::Stutter16, onState); break;
        case PadFx::Reverse:   weird.set (WeirdFX::Reverse, onState); break;
        case PadFx::TapeStop:  weird.set (WeirdFX::TapeStop, onState); break;
        case PadFx::Cloud:     weird.set (WeirdFX::Cloud, onState); break;
        case PadFx::Robot:     weird.set (WeirdFX::Robot, onState); break;
        case PadFx::Riser:     weird.set (WeirdFX::Riser, onState); break;
        default: break;   // octaves, glide, chaos are read by the harmonizer each block
    }
}

void HarmonizerProcessor::updateAftertouch()
{
    aftertouch = chanAt;
    for (float a : polyAt) aftertouch = juce::jmax (aftertouch, a);
}

void HarmonizerProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isController())
    {
        const int cc = m.getControllerNumber();
        if (cc == 64) { seq.setPedal (m.getControllerValue() >= 64); return; }
        if (cc == 120 || cc == 123) { seq.allOff(); chanAt = 0.0f; for (auto& a : polyAt) a = 0.0f; updateAftertouch(); return; }
        if (cc == 121) { bendNorm = modTarget = 0.0f; chanAt = 0.0f; for (auto& a : polyAt) a = 0.0f; updateAftertouch(); seq.setPedal (false); return; }   // reset all controllers
        const int learning = ccLearn.exchange (-1);
        if (learning >= 0)
        {
            for (auto& c : ccMap) if (c.load() == learning) c = -1;
            ccMap[(size_t) cc] = learning;
            ccDirty[(size_t) cc] = true; anyCcDirty = true;   // the timer writes it to the file
        }
        const int idx = ccMap[(size_t) cc].load();
        if (cc == 1 && idx < 0) { modTarget = (float) m.getControllerValue() / 127.0f; return; }   // modulation wheel (unless you learned it to a knob)
        if (cc == 1) modTarget = 0.0f;   // just learned to a knob: no vibrato left hanging
        const auto& params = getParameters();
        if (idx >= 0 && idx < params.size())
            params[idx]->setValueNotifyingHost ((float) m.getControllerValue() / 127.0f);
        return;
    }
    if (m.isPitchWheel()) { bendNorm = juce::jlimit (-1.0f, 1.0f, (float) (m.getPitchWheelValue() - 8192) / 8191.0f); return; }
    if (m.isChannelPressure()) { chanAt = (float) m.getChannelPressureValue() / 127.0f; updateAftertouch(); return; }
    if (m.isAftertouch()) { polyAt[(size_t) (m.getNoteNumber() & 127)] = (float) m.getAfterTouchValue() / 127.0f; updateAftertouch(); return; }

    if (m.isNoteOn() || m.isNoteOff())
    {
        const int code = m.getChannel() * 128 + m.getNoteNumber();
        // pad learn: the next pad/key you press is assigned and not played
        if (m.isNoteOn())
        {
            const int learning = padLearn.exchange (-1);
            if (learning >= 0)
            {
                for (auto& p : padMap) if (p.load() == code) p = -1;
                padMap[(size_t) learning] = code;
                padsDirty = true;
                return;
            }
        }
        for (int fx = 0; fx < PadFx::Count; ++fx)
            if (padMap[(size_t) fx].load() == code)
            {
                if (padLatches (fx)) { if (m.isNoteOn()) setPad (fx, ! padOn[(size_t) fx].load()); }
                else setPad (fx, m.isNoteOn());
                return;
            }
        if (m.isNoteOn())
        {
            // curve: left = soft hits count more, middle = linear, right = you have to hit harder
            const float c = val ("vel_curve");
            const float v = std::pow (juce::jlimit (0.0f, 1.0f, m.getFloatVelocity()), std::pow (4.0f, c - 0.5f));
            lastVelocity = m.getFloatVelocity();
            seq.keyDown (m.getNoteNumber(), v);
        }
        else
        {
            seq.keyUp (m.getNoteNumber());
            polyAt[(size_t) (m.getNoteNumber() & 127)] = 0.0f; updateAftertouch();   // a released key has no pressure
        }
    }
}

//==============================================================================
void HarmonizerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int inCh = juce::jmin (2, getTotalNumInputChannels());
    if (n <= 0 || buffer.getNumChannels() < 2) return;
    applyKnobBank();

    // tap tempo
    while (tapRequests.load() > 0)
    {
        --tapRequests;
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastTapMs > 2000.0) taps.clear();
        if (lastTapMs > 0.0 && now - lastTapMs <= 2000.0) taps.push_back (now - lastTapMs);
        lastTapMs = now;
        if (taps.size() > 4) taps.erase (taps.begin());
        if (! taps.empty())
        {
            double avg = 0.0; for (auto t : taps) avg += t; avg /= (double) taps.size();
            const float b = (float) juce::jlimit (40.0, 240.0, 60000.0 / avg);
            if (auto* prm = apvts.getParameter ("bpm")) prm->setValueNotifyingHost (prm->convertTo0to1 (b));
            if (auto* src = apvts.getParameter ("tempo_src")) src->setValueNotifyingHost (1.0f);
        }
    }
    for (int i = 0; i < PadFx::Count; ++i)
    {
        const int r = uiPadRequest[(size_t) i].exchange (0);
        if (r == 1) setPad (i, true); else if (r == 2) setPad (i, false);
    }

    midiOut.clear();
    if (midiFlush.exchange (false)) flushMidiOut (0);
    bpmNow = currentBpm();
    bpmShown = (float) bpmNow;
    hostPpq = -1.0;
    if ((int) val ("tempo_src") == 0)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (pos->getIsPlaying())
                    if (auto q = pos->getPpqPosition()) hostPpq = *q;

    // copy the input pointers first: in a stereo track the outputs are the same buffers
    const float* inputs[2] = { buffer.getReadPointer (0), inCh > 1 ? buffer.getReadPointer (1) : buffer.getReadPointer (0) };
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    for (int start = 0; start < n; start += maxChunk)
    {
        const int len = juce::jmin (maxChunk, n - start);
        const float* in2[2] = { inputs[0] + start, inputs[1] + start };
        if (hostPpq >= 0.0) wknobs.setBeatPosition (hostPpq + (double) start * bpmNow / 60.0 / currentSampleRate);   // weird effects sit on the song's beat
        processChunk (L + start, R + start, in2, juce::jmax (1, inCh), len, midi, start);
    }
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
    midi.swapWith (midiOut);   // what goes out: only our own notes (MIDI Out), never the keyboard
    midiOut.clear();

    detectedHz = engine.isVoiced() ? engine.currentPitchHz() : 0.0f;
    singing = engine.isVoiced();
    heldVoices = engine.activeVoices();
    {
        int k = 0;
        for (int i = 0; i < HarmonizerEngine::maxVoices && k < 8; ++i)
            if (const int nn = engine.voiceNote (i); nn >= 0) voiceNotes[(size_t) k++] = nn;
        for (; k < 8; ++k) voiceNotes[(size_t) k] = -1;
        for (int b = 0; b < 20; ++b) bandLevels[(size_t) b] = engine.bandLevel (b);
    }
}

void HarmonizerProcessor::processChunk (float* L, float* R, const float* const* inputs, int inCh, int n,
                                        const juce::MidiBuffer& midi, int offset)
{
    const bool atOn = on ("at_on");
    const float atCoeff = 1.0f - std::exp (-(float) n / (val ("at_response") * (float) currentSampleRate));
    const float at = atOn ? atSmooth : 0.0f;

    // ----- engine parameters -----
    HarmonizerEngine::Params hp;
    hp.dry = 0.7f * val ("dry") * val ("dry");   // v3.0: your own voice sits lower and comes in gently
    hp.harmony = val ("harmony");
    hp.blend = val ("blend");
    hp.leveling = val ("leveling");
    hp.steady = val ("steady");
    hp.clean = val ("voice_clean");
    hp.formant = val ("formant");
    hp.consonants = val ("consonants");
    hp.follow = val ("follow");
    hp.attack = val ("attack") * 0.001f;
    hp.release = val ("release");
    hp.sustain = val ("sustain");
    hp.width = val ("width");
    hp.subOctave = val ("suboct");
    hp.lowestHz = lowestNoteHz[juce::jlimit (0, 3, (int) val ("lowest"))];
    hp.gate = val ("gate") <= -79.5f ? 0.0f : juce::Decibels::decibelsToGain (val ("gate"));   // far left = really off
    hp.ringOut = (int) val ("ring_mode") >= 1;
    hp.ringNew = (int) val ("ring_mode") == 2 && (int) val ("arp_mode") != 0;
    hp.sensitivity = val ("sens") * 0.01f;
    hp.velBright = on ("vel_bright_on"); hp.velBrightAmt = val ("vel_bright");
    hp.velAttack = on ("vel_attack_on"); hp.velAttackAmt = val ("vel_attack");
    hp.velSend = on ("vel_send_on");     hp.velSendAmt = val ("vel_send");
    hp.harmonyBoost = 1.0f + (on ("at_swell_on") ? at * val ("at_swell") * 1.8f : 0.0f);
    hp.vibratoCents = on ("at_vib_on") ? at * val ("at_vib") * 45.0f : 0.0f;
    modSm += (modTarget - modSm) * (1.0f - std::exp (-(float) n / (0.03f * (float) currentSampleRate)));
    const int modTo = (int) val ("mod_target");
    const float modAmt = modSm * val ("mod_depth");
    if (modTo == 0) hp.vibratoCents += modAmt * 80.0f;
    const float modChorus = modTo == 1 ? modAmt : 0.0f, modFilter = modTo == 2 ? modAmt : 0.0f, modSpace = modTo == 3 ? modAmt : 0.0f;
    modShown = modTarget; bendShown = bendNorm * val ("bend_range");
    hp.detuneCents = on ("at_detune_on") ? at * val ("at_detune") * 30.0f : 0.0f;
    hp.formantMod = on ("at_formant_on") ? at * val ("at_formant") : 0.0f;
    hp.glide = padOn[PadFx::Glide].load() ? val ("glide_time") : 0.0f;
    hp.chaos = padOn[PadFx::Chaos].load();
    hp.pitchShift = (padOn[PadFx::OctUp].load() ? 12.0f : 0.0f) + (padOn[PadFx::OctDown].load() ? -12.0f : 0.0f)
                  + bendNorm * val ("bend_range");
    hp.chordGlide = val ("chord_glide");
    hp.glideLegato = (int) val ("glide_mode") == 1;
    hp.voicing = juce::jlimit (0, 4, (int) val ("voicing"));
    hp.humanize = val ("humanize");
    hp.lowLatency = (int) val ("latency_mode") == 1;
    hp.character = on ("character_on") ? val ("character") : 0.0f;
    hp.breath = on ("breath_on") ? val ("breath") : 0.0f;
    hp.swell = val ("swell");
    hp.pureSingle = (int) val ("single_note") == 0 && (int) val ("arp_mode") == 0;   // the arp plays single notes all the time
    hp.vocoder.carrier = (int) val ("voc_type");
    hp.vocoder.shift = val ("voc_shift");
    hp.vocoder.sibilance = val ("voc_sib");
    hp.vocoder.response = val ("voc_resp");
    hp.vocoder.width = val ("voc_width");
    engine.setParams (hp);
    engine.setVelocitySensitivity (val ("velocity"));
    if (hp.lowLatency != lastLowLat)
    {
        lastLowLat = hp.lowLatency;
        limiter.prepare (currentSampleRate, hp.lowLatency ? 0.0008 : 0.0015);
        lastLowest = -1.0f;
    }
    if (hp.lowestHz != lastLowest)
    {
        lastLowest = hp.lowestHz;
        latencySamples = engine.getLatencySamples() + limiter.latency();   // the timer passes it on to the host
    }

    seq.setMode ((int) val ("arp_mode"));
    seq.setOrder ((int) val ("arp_order"));
    seq.setSteps ((int) val ("arp_steps"));
    seq.setGate (val ("arp_gate"));
    seq.setOctaves ((int) val ("arp_oct"));
    seq.setStepSamples (arpRateBeats[juce::jlimit (0, 5, (int) val ("arp_rate"))] * 60.0 / bpmNow * currentSampleRate);
    seq.setStyle ((int) val ("arp_style"), val ("arp_release"), val ("arp_spread"));
    weird.setTempo (bpmNow);
    wknobs.setTempo (bpmNow);
    for (int k = 0; k < WeirdKnobs::Count; ++k) { wknobs.setAmount (k, val (WeirdKnobs::paramId (k))); wknobs.setIntensity (k, val (WeirdKnobs::intensityId (k))); }
    {
        int notes[8]; int k = 0;
        for (auto& vn : voiceNotes) if (const int nn = vn.load(); nn >= 0 && k < 8) notes[k++] = nn;
        wknobs.setChord (notes, k);
    }

    inGain.setTargetValue (juce::Decibels::decibelsToGain (val ("input")));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (val ("output")));

    // ----- mono voice input -----
    float peak = 0.0f;
    // low cut (12 dB/oct): rumble, desk knocks and key thumps never reach the gate and the pitch detection
    const float lcHz = val ("low_cut");
    const bool lcOn = lcHz > 20.5f;
    const float lcG = std::tan (juce::MathConstants<float>::pi * lcHz / (float) currentSampleRate), lcK = 1.41421356f;
    if (! lcOn) lcZ1 = lcZ2 = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        float s = inputs[0][i];
        if (inCh > 1) s = 0.5f * (s + inputs[1][i]);
        s *= inGain.getNextValue();
        if (! std::isfinite (s)) s = 0.0f;
        s = juce::jlimit (-8.0f, 8.0f, s);
        if (lcOn)
        {
            const float h = (s - (lcK + lcG) * lcZ1 - lcZ2) / (1.0f + lcG * (lcK + lcG));
            const float b = lcG * h + lcZ1; lcZ1 = lcG * h + b;
            const float l = lcG * b + lcZ2; lcZ2 = lcG * b + l;
            s = h;
        }
        mono[(size_t) i] = juce::jlimit (-4.0f, 4.0f, s);
        peak = juce::jmax (peak, std::abs (s));
    }
    inputLevel = juce::jmax (peak, inputLevel.load() * 0.9f);

    // ----- render, split at MIDI events and sequencer steps -----
    int pos = 0;
    auto renderTo = [&] (int end)
    {
        if (end > pos)
        {
            const int len = end - pos;
            engine.process (mono.data() + pos, hL.data() + pos, hR.data() + pos, dryV.data() + pos,
                            dryD.data() + pos, sL.data() + pos, sR.data() + pos, len);
            seq.advance (len);
        }
        pos = end;
    };

    events.clear();
    for (const auto meta : midi)
        if (meta.samplePosition >= offset && meta.samplePosition < offset + n)
            events.emplace_back (meta.samplePosition - offset, meta.getMessage());

    size_t ev = 0;
    int guard = 0;
    midiOutLast = 0;
    while (pos < n && guard++ < 4096)
    {
        const int nextMidi = ev < events.size() ? juce::jlimit (pos, n, events[ev].first) : n;
        const int nextSeq = juce::jlimit (pos, n, pos + seq.samplesToNextEvent());
        renderTo (juce::jmin (nextMidi, nextSeq));
        while (ev < events.size() && events[ev].first <= pos) handleMidi (events[ev++].second);
        seq.fire();
        updateMidiOut (pos, offset);
    }
    if (pos < n) renderTo (n);
    while (ev < events.size()) handleMidi (events[ev++].second);
    updateMidiOut (n, offset);

    // self-healing: a single broken sample must never kill the sound for good
    {
        bool bad = false;
        for (auto* v : { &hL, &hR, &dryV, &dryD, &sL, &sR }) bad |= sanitize (v->data(), n);
        if (bad) { engine.prepare (currentSampleRate); seq.allOff(); ++healCount; ++healStage[0]; }
    }

    atSmooth += (aftertouch - atSmooth) * atCoeff;
    aftertouchShown = atOn ? atSmooth : 0.0f;

    // an effect that was off starts empty: no old sound left in its filters and delay lines
    auto wakes = [] (bool isOn, bool& ran) { const bool first = isOn && ! ran; ran = isOn; return first; };

    // ----- harmonies: warmth, envelope filter, filters -----
    const float nyq = juce::jmin (20000.0f, 0.45f * (float) currentSampleRate);   // filters above Nyquist blow up (22 kHz projects)
    const float warmth = val ("warmth");
    if (std::abs (warmth - lastWarmth) > 0.001f)
    {
        lastWarmth = warmth;
        auto c = juce::dsp::IIR::Coefficients<float>::makeLowShelf (currentSampleRate, 180.0, 0.7f,
                                                                    juce::Decibels::decibelsToGain (warmth * 9.0f));
        warmL.coefficients = c; warmR.coefficients = c;
    }
    if (wakes (warmth > 0.001f, ranWarm)) { warmL.reset(); warmR.reset(); }
    if (warmth > 0.001f)
        for (int i = 0; i < n; ++i) { hL[(size_t) i] = warmL.processSample (hL[(size_t) i]); hR[(size_t) i] = warmR.processSample (hR[(size_t) i]); }
    harmEq.process (hL.data(), hR.data(), n);
    polish.process (hL.data(), hR.data(), n, 1.0f);   // de-ess and soften the top of the harmonies (always on)

    if (wakes (on ("wah_on") && val ("wah_mix") > 0.001f, ranWah)) wah.prepare (currentSampleRate, maxChunk);
    if (on ("wah_on") && val ("wah_mix") > 0.001f)
        wah.process (hL.data(), hR.data(), mono.data(), n, val ("wah_mix"), val ("wah_sens"), val ("wah_range"));

    {
        float target = on ("tone_on") ? val ("tone") : 20000.0f;
        if (modFilter > 0.001f) target = juce::jmax (150.0f, juce::jmin (target, 12000.0f) * std::exp2 (-6.0f * modFilter));   // wheel up = darker
        toneFilter.setResonance (0.6f + val ("tone_res") * 3.4f);
        if (wakes (target < 19500.0f || toneSm < 19500.0f, ranTone)) toneFilter.reset();
        if (target < 19500.0f || toneSm < 19500.0f)
        {
            for (int i = 0; i < n; ++i)
            {
                if ((i & 15) == 0) { toneSm += (target - toneSm) * 0.05f; toneFilter.setCutoffFrequency (juce::jlimit (60.0f, nyq, toneSm)); }
                hL[(size_t) i] = toneFilter.processSample (0, hL[(size_t) i]);
                hR[(size_t) i] = toneFilter.processSample (1, hR[(size_t) i]);
            }
        }
    }

    if (wakes (on ("at_filter_on") && atOn, ranAtF)) atFilter.reset();
    if (on ("at_filter_on") && atOn)
    {
        const float amt = val ("at_filter");
        const float cutAt = 500.0f * std::exp2 (5.3f * at);
        const float cut = std::exp ((1.0f - amt) * std::log (19000.0f) + amt * std::log (cutAt));
        atFilter.setCutoffFrequency (juce::jlimit (60.0f, nyq, cut));
        for (int i = 0; i < n; ++i) { hL[(size_t) i] = atFilter.processSample (0, hL[(size_t) i]); hR[(size_t) i] = atFilter.processSample (1, hR[(size_t) i]); }
    }

    // ----- harmonies only: motion effects (your voice stays clear) -----
    {
        float* chans[2] = { hL.data(), hR.data() };
        juce::dsp::AudioBlock<float> hblock (chans, 2, (size_t) n);
        const float chMix = juce::jlimit (0.0f, 1.0f, (on ("chorus_on") ? val ("chorus_mix") : 0.0f) + modChorus);
        if (wakes (chMix > 0.001f, ranChorus)) chorus.reset();
        if (chMix > 0.001f)
        {
            chorus.setRate (val ("chorus_rate")); chorus.setDepth (val ("chorus_depth")); chorus.setMix (chMix * 0.5f);
            chorus.process (juce::dsp::ProcessContextReplacing<float> (hblock));
        }
        if (wakes (on ("phaser_on") && val ("phaser_mix") > 0.001f, ranPhaser)) phaser.reset();
        if (on ("phaser_on") && val ("phaser_mix") > 0.001f)
        {
            phaser.setRate (val ("phaser_rate")); phaser.setDepth (val ("phaser_depth")); phaser.setMix (val ("phaser_mix"));
            phaser.process (juce::dsp::ProcessContextReplacing<float> (hblock));
        }
        if (on ("trem_on"))
        {
            const double hz = bpmNow / 60.0 / tremRateBeats[juce::jlimit (0, 3, (int) val ("trem_rate"))];
            const float depth = val ("trem_depth");
            const float shape = val ("trem_shape");
            for (int i = 0; i < n; ++i)
            {
                tremPhase += hz / currentSampleRate; if (tremPhase >= 1.0) tremPhase -= 1.0;
                const float sm = 0.5f - 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * tremPhase);
                const float k = 1.0f + shape * 14.0f;   // shape: 0 = soft sine, 1 = almost square (still click-free)
                const float sq = 0.5f + 0.5f * std::tanh ((sm - 0.5f) * k) / std::tanh (0.5f * k);
                const float g = 1.0f - depth * sq;
                hL[(size_t) i] *= g; hR[(size_t) i] *= g;
            }
        }
        if (wakes (on ("lofi_on"), ranLofi)) lofi.prepare (currentSampleRate);
        if (on ("lofi_on")) lofi.process (hL.data(), hR.data(), n, val ("lofi_mix"), val ("lofi_amount"), val ("lofi_bw"));
    }

    if (sanitize (hL.data(), n) | sanitize (hR.data(), n))
    {
        chorus.reset(); phaser.reset(); toneFilter.reset(); atFilter.reset(); warmL.reset(); warmR.reset(); polish.reset(); harmEq.reset();
        wah.prepare (currentSampleRate, maxChunk); lofi.prepare (currentSampleRate); ++healCount; ++healStage[1];
    }

    // ----- mix: harmonies + your voice -----
    const float* solo = (int) val ("dry_timing") == 0 ? dryD.data() : dryV.data();
    for (int i = 0; i < n; ++i) { L[i] = hL[(size_t) i] + solo[i]; R[i] = hR[(size_t) i] + solo[i]; }

    // ----- pads: weird effects on the whole mix -----
    {
        weird.process (L, R, n);   // always called: Freeze, Stutter and Reverse need the sound from before you hit the pad
        if (sanitize (L, n) | sanitize (R, n)) { weird.prepare (currentSampleRate); ++healCount; ++healStage[2]; }
    }

    // ----- weird knobs (KeyLab encoders, WEIRD bank): on the whole mix, before delay and reverb -----
    {
        wknobs.process (L, R, n);   // always called: it keeps a short memory of the sound even when all knobs are at 0
        if (sanitize (L, n) | sanitize (R, n)) { wknobs.prepare (currentSampleRate); ++healCount; ++healStage[2]; }
    }

    // ----- space -----
    {
        const int ds = juce::jlimit (0, 5, (int) val ("delay_sync"));
        const float timeMs = ds == 0 ? val ("delay_time") : (float) (delaySyncBeats[ds] * 60000.0 / bpmNow);
        const float mix = on ("delay_on") ? val ("delay_mix") * 0.7f : 0.0f;
        {
            delay.process (L, R, sL.data(), sR.data(), n, mix, timeMs, val ("feedback"));
            if (sanitize (L, n) | sanitize (R, n)) { delay.clear(); ++healCount; ++healStage[3]; }
        }
    }
    {
        float rvMix = on ("reverb_on") ? val ("reverb") : 0.0f;
        float shim = on ("shimmer_on") ? val ("shimmer") : 0.0f;
        rvMix = juce::jmin (1.0f, rvMix + modSpace); shim = juce::jmin (1.0f, shim + 0.4f * modSpace);
        if (atOn && on ("at_reverb_on")) rvMix = juce::jmin (1.0f, rvMix + at * val ("at_reverb"));
        if (atOn && on ("at_shimmer_on")) shim = juce::jmin (1.0f, shim + at * val ("at_shimmer"));
        // a single key: no octave (or fifth) shining on top of it
        if (const int held = engine.heldPitches(); held > 0) bigT = hp.pureSingle && held < 2 ? 0.0f : 1.0f;
        if (! hp.pureSingle) bigT = 1.0f;
        bigSm += (bigT - bigSm) * (1.0f - std::exp (-(float) n / (0.15f * (float) currentSampleRate)));
        shim *= bigSm;
        static const float ratios[] = { 2.0f, 1.4983f, 2.9966f, 4.0f, 0.5f };
        reverb.process (L, R, n, rvMix * 0.8f, val ("size"), shim, val ("rev_damp"), val ("rev_pre"),
                        ratios[juce::jlimit (0, 4, (int) val ("shim_int"))], val ("shim_decay"), val ("shim_tone"));
        if (sanitize (L, n) | sanitize (R, n)) { reverb.prepare (currentSampleRate, maxChunk); ++healCount; ++healStage[4]; }
    }

    // ----- the end of the chain: EQ, Smooth, Glue, Width -----
    master.set (val ("mix_low"), val ("mix_mid"), val ("mix_high"), val ("mix_smooth"), val ("mix_glue"), val ("mix_width"));
    master.process (L, R, n);
    if (sanitize (L, n) | sanitize (R, n)) { master.prepare (currentSampleRate); ++healCount; ++healStage[5]; }
    glueShown = master.glueDb;

    // ----- output: gain, clean look-ahead limiter -----
    for (int i = 0; i < n; ++i) { const float g = outGain.getNextValue(); L[i] *= g; R[i] *= g; }
    if (sanitize (L, n) | sanitize (R, n)) { limiter.prepare (currentSampleRate, lastLowLat ? 0.0008 : 0.0015); ++healCount; ++healStage[5]; }
    limiter.process (L, R, n, 0.85f);
    float pkL = 0.0f, pkR = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        L[i] = std::isfinite (L[i]) ? juce::jlimit (-1.0f, 1.0f, L[i]) : 0.0f;
        R[i] = std::isfinite (R[i]) ? juce::jlimit (-1.0f, 1.0f, R[i]) : 0.0f;
        pkL = juce::jmax (pkL, std::abs (L[i])); pkR = juce::jmax (pkR, std::abs (R[i]));
    }
    const float fall = std::exp (-(float) n / (0.25f * (float) currentSampleRate));
    outShownL = juce::jmax (pkL, outShownL.load() * fall); outShownR = juce::jmax (pkR, outShownR.load() * fall);
}

//==============================================================================
void HarmonizerProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) harmPresets().size())) return;
    currentPreset = index;
    userPresetName = {};
    const auto& pr = harmPresets()[(size_t) index];
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            if (isSetupParam (rp->paramID)) continue;
            float plain = rp->convertFrom0to1 (rp->getDefaultValue());
            for (auto& kv : pr.values) if (rp->paramID == kv.first) plain = kv.second;
            rp->setValueNotifyingHost (rp->convertTo0to1 (plain));
        }
}

//==============================================================================
// Your own presets: Documents/Glizzarine Presets/<name>.glzpreset (XML, sound parameters only)
juce::File HarmonizerProcessor::userPresetFolder()
{
    const auto testDir = juce::SystemStats::getEnvironmentVariable ("GLZH_PRESET_DIR", {});   // the tests use their own folder
    if (testDir.isNotEmpty()) return juce::File (testDir);
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Glizzarine Presets");
}

juce::File HarmonizerProcessor::userPresetFile (const juce::String& name)
{
    return userPresetFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".glzpreset");
}

juce::StringArray HarmonizerProcessor::userPresetNames()
{
    juce::StringArray names;
    for (const auto& f : userPresetFolder().findChildFiles (juce::File::findFiles, false, "*.glzpreset"))
        names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

bool HarmonizerProcessor::saveUserPreset (const juce::String& name)
{
    if (name.trim().isEmpty()) return false;
    juce::XmlElement xml ("GlizzarinePreset");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("version", GLZH_VERSION);
    xml.setAttribute ("knobs", ccText());   // your MIDI Learn assignments travel with the preset
    xml.setAttribute ("pads", padText());
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            if (isSetupParam (rp->paramID)) continue;
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", rp->paramID);
            e->setAttribute ("value", (double) rp->convertFrom0to1 (rp->getValue()));
        }
    const auto file = userPresetFile (name);
    if (! userPresetFolder().createDirectory()) return false;
    if (! xml.writeTo (file)) return false;
    userPresetName = file.getFileNameWithoutExtension();
    return true;
}

bool HarmonizerProcessor::loadUserPreset (const juce::String& name)
{
    auto xml = juce::XmlDocument::parse (userPresetFile (name));
    if (xml == nullptr || ! xml->hasTagName ("GlizzarinePreset")) return false;
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            if (isSetupParam (rp->paramID)) continue;
            float plain = rp->convertFrom0to1 (rp->getDefaultValue());   // missing in the file (older version) = default
            for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
                if (e->getStringAttribute ("id") == rp->paramID) plain = (float) e->getDoubleAttribute ("value", plain);
            rp->setValueNotifyingHost (rp->convertTo0to1 (rp->getNormalisableRange().snapToLegalValue (plain)));
        }
    fillControllers (xml->getStringAttribute ("knobs"), xml->getStringAttribute ("pads"), true);
    userPresetName = name;
    return true;
}

bool HarmonizerProcessor::deleteUserPreset (const juce::String& name)
{
    const auto f = userPresetFile (name);
    if (! f.existsAsFile() || ! f.deleteFile()) return false;
    if (userPresetName == name) userPresetName = {};
    return true;
}

void HarmonizerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    juce::String cc, pads;
    for (int i = 0; i < 128; ++i) if (ccMap[(size_t) i].load() >= 0) cc << i << ":" << ccMap[(size_t) i].load() << ",";
    for (int i = 0; i < PadFx::Count; ++i) pads << padMap[(size_t) i].load() << ",";
    state.setProperty ("ccmap", cc, nullptr);
    // by name: stays right even if a later version has its parameters in another order
    juce::String ids;
    const auto& ps = getParameters();
    for (int i = 0; i < 128; ++i)
        if (const int idx = ccMap[(size_t) i].load(); idx >= 0 && idx < ps.size())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (ps[idx])) ids << i << ":" << rp->paramID << ",";
    state.setProperty ("ccids", ids, nullptr);
    state.setProperty ("preset", userPresetName.isNotEmpty() ? userPresetName : juce::String (currentPreset), nullptr);
    state.setProperty ("userpreset", userPresetName.isNotEmpty(), nullptr);
    state.setProperty ("padmap", pads, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void HarmonizerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            // first the parameters (with the knob bank), then the map: the audio thread must not swap the new map
            apvts.replaceState (state);
            lastBank = -1;   // the loaded map already matches the loaded knob bank
            for (auto& c : ccMap) c = -1;
            const bool byName = state.hasProperty ("ccids");   // v2.4 and later
            juce::StringArray items; items.addTokens (state.getProperty (byName ? "ccids" : "ccmap").toString(), ",", "");
            for (auto& it : items)
                if (it.containsChar (':'))
                {
                    const int cc = it.upToFirstOccurrenceOf (":", false, false).getIntValue();
                    const juce::String target = it.fromFirstOccurrenceOf (":", false, false);
                    const int idx = byName ? paramIndexOf (target) : target.getIntValue();
                    if (juce::isPositiveAndBelow (cc, 128)) ccMap[(size_t) cc] = idx;
                }
            juce::StringArray pads; pads.addTokens (state.getProperty ("padmap").toString(), ",", "");
            for (int i = 0; i < juce::jmin ((int) PadFx::Count, pads.size()); ++i)
                if (pads[i].isNotEmpty()) padMap[(size_t) i] = pads[i].getIntValue();
            // the project's own assignments win, everything else you learned stays as well
            if (controllerFile().existsAsFile()) loadControllerFile();
            else
            {
                for (int i = 0; i < 128; ++i) if (ccMap[(size_t) i].load() >= 0) { ccDirty[(size_t) i] = true; anyCcDirty = true; }   // first start of v2.7: take them over
                if (! padsAreDefault()) padsDirty = true;
            }
            if ((bool) state.getProperty ("userpreset", false)) userPresetName = state.getProperty ("preset").toString();
            else
            {
                userPresetName = {};
                const int idx = state.getProperty ("preset", -1);
                if (juce::isPositiveAndBelow (idx, (int) harmPresets().size())) currentPreset = idx;
            }
        }
}

juce::AudioProcessorEditor* HarmonizerProcessor::createEditor()
{
    return new HarmonizerEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HarmonizerProcessor();
}
