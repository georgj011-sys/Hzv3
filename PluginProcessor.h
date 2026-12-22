#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>
#include <bitset>
#include "HarmonizerEngine.h"
#include "Sequencer.h"
#include "Effects.h"
#include "WeirdFX.h"
#include "WeirdKnobs.h"
#include "Master.h"
#include "Presets.h"

#define GLZH_VERSION "v3.0"

namespace PadFx
{
    enum { Freeze = 0, Stutter8, Stutter16, Reverse, TapeStop, OctUp, OctDown, Cloud, Robot, Riser, Glide, Chaos, Count };
    inline const char* name (int i)
    {
        static const char* n[Count] = { "Freeze", "Stutter 1/8", "Stutter 1/16", "Reverse", "Tape Stop", "Octave Up",
                                        "Octave Down", "Granular Cloud", "Robot", "Rise", "Glide", "Chaos" };
        return n[juce::jlimit (0, Count - 1, i)];
    }
}

class HarmonizerProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    HarmonizerProcessor();
    ~HarmonizerProcessor() override { stopTimer(); saveControllerFile(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Glizzarine Harmonizer"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return (int) harmPresets().size(); }
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override
    { return juce::isPositiveAndBelow (index, (int) harmPresets().size()) ? juce::String (harmPresets()[(size_t) index].name) : juce::String(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    void tapTempo() { ++tapRequests; }

    // your own presets (message thread)
    static juce::File userPresetFolder();
    static juce::File userPresetFile (const juce::String& name);
    static juce::StringArray userPresetNames();
    bool saveUserPreset (const juce::String& name);   // overwrites a preset with the same name
    bool loadUserPreset (const juce::String& name);
    bool deleteUserPreset (const juce::String& name);
    juce::String getUserPresetName() const { return userPresetName; }   // empty = a factory preset is loaded

    // MIDI learn for knobs (right click) and pad learn
    void startCcLearn (const juce::String& paramID);
    void forgetCc (const juce::String& paramID);
    int ccFor (const juce::String& paramID) const;
    // your controller assignments: one file for all projects and presets (Documents/Glizzarine Presets/MIDI Learn.xml)
    static juce::File controllerFile();
    void saveControllerFile();   // writes what was learned or forgotten since the last call
    void startPadLearn (int fx) { padLearn = fx; }
    int padLearning() const { return padLearn.load(); }
    juce::String padLabel (int fx) const;
    // Freeze is always tap on / tap off (you need both hands for the next chord)
    bool padLatches (int fx) const { return fx == PadFx::Freeze || on ("pad_latch"); }
    bool padActive (int fx) const { return juce::isPositiveAndBelow (fx, (int) PadFx::Count) && padOn[(size_t) fx].load(); }
    void triggerPadFromUi (int fx, bool on) { uiPadRequest[(size_t) fx] = on ? 1 : 2; }

    // for the display
    std::atomic<float> detectedHz { 0.0f };
    std::atomic<bool> singing { false };
    std::atomic<int> heldVoices { 0 };
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<float> aftertouchShown { 0.0f };
    std::atomic<float> bpmShown { 120.0f };
    std::atomic<int> latencySamples { 0 };
    std::atomic<int> healCount { 0 };   // how often a broken signal was caught and repaired
    std::array<std::atomic<int>, 6> healStage {};   // per stage: engine, colour fx, pads, delay, reverb, output
    std::array<std::atomic<int>, 8> voiceNotes {};
    std::array<std::atomic<float>, 20> bandLevels {};
    std::atomic<float> lastVelocity { 0.0f };
    std::atomic<float> outShownL { 0.0f }, outShownR { 0.0f }, glueShown { 0.0f };   // MIX page meters (peak, peak, dB)
    std::atomic<float> bendShown { 0.0f }, modShown { 0.0f };   // the wheels (semitones, 0..1)
    int ccLearningIndex() const { return ccLearn.load(); }   // parameter index waiting for a CC, -1 = none
    double getCurrentSampleRate() const { return currentSampleRate; }

private:
    void processChunk (float* L, float* R, const float* const* inputs, int inCh, int n, const juce::MidiBuffer& midi, int offset);
    void handleMidi (const juce::MidiMessage& m);
    void setPad (int fx, bool on);
    float val (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    bool on (const char* id) const { return val (id) > 0.5f; }
    double currentBpm();
    void timerCallback() override;
    void updateMidiOut (int pos, int offset);
    void flushMidiOut (int samplePos);

    HarmonizerEngine engine;
    Sequencer seq { engine };
    juce::dsp::Chorus<float> chorus;
    juce::dsp::Phaser<float> phaser;
    juce::dsp::StateVariableTPTFilter<float> atFilter, toneFilter;
    juce::dsp::IIR::Filter<float> warmL, warmR;
    AutoWah wah;
    LoFi lofi;
    PingPongDelay delay;
    ShimmerReverb reverb;
    Polish polish;
    HarmonyEq harmEq;
    WeirdFX weird;
    WeirdKnobs wknobs;
    double hostPpq = -1.0;   // host position (beats) at the start of the block, -1 = host not playing
    int lastBank = -1;
    std::array<int, 8> soundKnobIdx {}, weirdKnobIdx {};
    void applyKnobBank();   // KeyLab encoders follow the knob bank shown on MAIN
    Master master;
    float bigSm = 1.0f, bigT = 1.0f;   // 0 = you play a single note (no octave shimmer on top)
    Limiter limiter;
    int currentPreset = 0;
    juce::String userPresetName;

    static constexpr int maxChunk = 1024;   // every effect is prepared for this and fed in pieces of it
    std::vector<float> mono, hL, hR, dryV, dryD, sL, sR;
    std::vector<std::pair<int, juce::MidiMessage>> events;
    juce::LinearSmoothedValue<float> outGain, inGain;
    double currentSampleRate = 44100.0;
    float lastLowest = -1.0f, lastWarmth = -1.0f;
    bool lastLowLat = false;
    juce::MidiBuffer midiOut;
    std::bitset<128> harmOn;
    std::atomic<bool> midiFlush { true };
    int melodyNote = -1, melodyCand = -1, melodyCandSamples = 0, melodyQuietSamples = 0, lastMidiOutMode = 0, midiOutLast = 0;
    float bendNorm = 0.0f, modTarget = 0.0f, modSm = 0.0f;   // pitch bend wheel (-1..1), modulation wheel (0..1)
    int paramIndexOf (const juce::String& paramID) const;
    float lcZ1 = 0.0f, lcZ2 = 0.0f;          // low cut on the mic
    float chanAt = 0.0f, polyAt[128] {};     // aftertouch: whole keyboard / per key
    void updateAftertouch();
    bool ranTone = false, ranAtF = false, ranChorus = false, ranPhaser = false, ranWah = false, ranLofi = false, ranWarm = false;   // was it on in the last block?
    float aftertouch = 0.0f, atSmooth = 0.0f, toneSm = 20000.0f;
    double tremPhase = 0.0, bpmNow = 120.0;

    double lastTapMs = 0.0;
    std::atomic<int> tapRequests { 0 };
    std::vector<double> taps;

    std::array<std::atomic<int>, 128> ccMap;           // CC number -> parameter index (-1 = none)
    std::atomic<int> ccLearn { -1 };
    std::array<std::atomic<int>, PadFx::Count> padMap;   // channel * 128 + note (-1 = none)
    std::array<std::atomic<bool>, PadFx::Count> padOn;
    std::array<std::atomic<int>, PadFx::Count> uiPadRequest;
    std::atomic<int> padLearn { -1 };
    // controller file
    std::array<std::atomic<bool>, 128> ccDirty;
    std::atomic<bool> anyCcDirty { false }, padsDirty { false };
    juce::StringArray forgottenIds;   // message thread
    int otherBank (int idx) const;    // knob k of the SOUND bank <-> knob k of the WEIRD bank
    juce::String ccText() const;      // "74:reverb,..." as if the SOUND bank was on
    juce::String padText() const;
    bool padsAreDefault() const;
    void fillControllers (const juce::String& knobs, const juce::String& pads, bool remember);   // adds only what is still free
    void loadControllerFile();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonizerProcessor)
};
