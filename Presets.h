#pragma once
// Harmonizer presets. The sound always comes from your voice; a preset sets everything else.
// Values are plain parameter values. Anything not listed goes back to its default,
// except your setup (input, sensitivity, gate, lowest note, tempo, output, solo timing, latency, MIDI out).
//
// v2.2: 16 factory presets, each checked with the qa tool (clean, no repairs, sensible level).
// Your own presets are files in Documents/Glizzarine Presets (*.glzpreset), see PluginProcessor.
#include <vector>
#include <utility>

struct HarmPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;
};

inline const std::vector<HarmPreset>& harmPresets()
{
    // v2.2: 16 presets, from intimate and clear to completely spaced out. No distortion anywhere.
    // Weird slots: wk_grain/wi_grain = Grain Cloud, wk_warp = Warp, wk_stutter = Stutter, wk_reverse = Reverse Space,
    // wk_spiral/wi_blackhole = Black Hole, wk_ring/wi_resonator = Resonator, wk_sweep/wi_ghost = Ghost Choir, wk_freeze = Freeze
    static const std::vector<HarmPreset> p = {
        // ---- clear ----
        // close and dry, every word readable: the harmonies sit right behind you
        { "Clear Close", {
            { "harmony", 0.8f }, { "follow", 0.75f }, { "width", 0.38f }, { "consonants", 0.4f }, { "warmth", 0.35f },
            { "character", 0.45f }, { "breath_on", 1 }, { "breath", 0.22f }, { "humanize", 0.12f },
            { "release", 0.35f }, { "sustain", 1.5f }, { "chorus_mix", 0.0f }, { "reverb", 0.16f }, { "size", 0.45f }, { "rev_damp", 0.55f },
            { "at_shimmer_on", 0 }, { "at_reverb_on", 0 } } },

        // a soft double an octave below, small room: like a second singer in the same bedroom
        { "Bedroom Double", {
            { "harmony", 0.7f }, { "suboct", 0.35f }, { "width", 0.35f }, { "character", 0.55f }, { "breath_on", 1 }, { "breath", 0.3f },
            { "warmth", 0.45f }, { "tone", 9000.0f }, { "humanize", 0.2f }, { "release", 0.5f }, { "sustain", 2.0f },
            { "chorus_mix", 0.0f }, { "delay_mix", 0.12f }, { "delay_sync", 3 }, { "feedback", 0.25f },
            { "reverb", 0.12f }, { "size", 0.35f }, { "rev_damp", 0.6f }, { "at_shimmer_on", 0 } } },

        // the big stack: bass under, octave on top, voices slide into each chord
        { "Collier Stack", {
            { "harmony", 1.15f }, { "leveling", 0.5f }, { "follow", 0.6f }, { "width", 0.71f }, { "voicing", 3 },
            { "chord_glide", 0.3f }, { "glide_mode", 1 }, { "humanize", 0.35f }, { "swell", 0.4f }, { "character", 0.5f },
            { "chorus_mix", 0.1f }, { "reverb", 0.32f }, { "size", 0.8f }, { "release", 0.8f }, { "sustain", 4.0f } } },

        // dense and jazzy: the swell adds 9ths and 7ths, open voicing, loose like a real group
        { "Cluster Choir", {
            { "harmony", 1.0f }, { "width", 0.75f }, { "voicing", 4 }, { "swell", 0.85f }, { "humanize", 0.45f }, { "character", 0.6f },
            { "attack", 60.0f }, { "release", 1.2f }, { "sustain", 4.0f }, { "chord_glide", 0.2f }, { "glide_mode", 1 },
            { "chorus_mix", 0.12f }, { "reverb", 0.38f }, { "size", 0.85f } } },

        // ---- airy ----
        { "Ethereal Air", {
            { "harmony", 1.0f }, { "width", 0.75f }, { "voicing", 2 }, { "character", 0.4f }, { "breath_on", 1 }, { "breath", 0.5f },
            { "attack", 150.0f }, { "release", 2.0f }, { "sustain", 6.0f }, { "tone", 9500.0f }, { "humanize", 0.3f },
            { "chorus_mix", 0.15f }, { "reverb", 0.48f }, { "size", 0.95f }, { "rev_pre", 40.0f },
            { "shimmer", 0.22f }, { "shim_decay", 0.6f }, { "shim_tone", 0.4f } } },

        { "Deep Octaves", {
            { "harmony", 1.0f }, { "suboct", 0.6f }, { "voicing", 1 }, { "width", 0.52f }, { "character", 0.55f },
            { "warmth", 0.5f }, { "tone", 7000.0f }, { "release", 0.9f }, { "sustain", 3.0f },
            { "chorus_mix", 0.08f }, { "reverb", 0.22f }, { "size", 0.6f }, { "rev_damp", 0.6f } } },

        { "Glass Vocoder", {
            { "blend", 0.6f }, { "voc_type", 2 }, { "voc_resp", 0.5f }, { "voc_width", 0.8f }, { "attack", 80.0f }, { "release", 1.2f },
            { "character", 0.4f }, { "chorus_mix", 0.25f }, { "reverb", 0.35f }, { "size", 0.8f } } },

        // ---- moving ----
        { "Pyramid Steps", {
            { "harmony", 1.25f }, { "arp_mode", 1 }, { "arp_order", 0 }, { "arp_rate", 1 }, { "arp_style", 1 }, { "arp_release", 0.6f },
            { "arp_spread", 0.8f }, { "humanize", 0.15f }, { "character", 0.45f },
            { "delay_mix", 0.15f }, { "delay_sync", 3 }, { "feedback", 0.3f }, { "reverb", 0.22f }, { "size", 0.6f }, { "at_shimmer_on", 0 } } },

        { "Arp Sparkle", {
            { "harmony", 1.5f }, { "arp_mode", 2 }, { "arp_order", 2 }, { "arp_rate", 2 }, { "arp_oct", 2.0f }, { "arp_style", 0 },
            { "arp_gate", 0.85f }, { "arp_release", 0.35f }, { "arp_spread", 0.9f }, { "character", 0.4f },
            { "delay_mix", 0.25f }, { "delay_sync", 3 }, { "feedback", 0.35f }, { "reverb", 0.3f }, { "size", 0.75f }, { "shimmer", 0.12f } } },

        // ---- weird ----
        { "Tape Memory", {
            { "harmony", 0.95f }, { "character", 0.5f }, { "warmth", 0.45f }, { "tone", 7000.0f },
            { "wk_warp", 0.35f }, { "wi_warp", 0.12f }, { "chorus_mix", 0.18f }, { "reverb", 0.25f }, { "size", 0.6f } } },

        { "Ghost Choir", {
            { "harmony", 1.0f }, { "width", 0.75f }, { "character", 0.6f }, { "breath_on", 1 }, { "breath", 0.4f }, { "attack", 100.0f },
            { "release", 1.5f }, { "sustain", 5.0f }, { "wk_sweep", 0.55f }, { "wi_ghost", 0.5f }, { "reverb", 0.4f }, { "size", 0.9f } } },

        { "Black Hole", {
            { "harmony", 1.0f }, { "voicing", 1 }, { "character", 0.5f }, { "release", 1.5f }, { "sustain", 5.0f },
            { "wk_spiral", 0.5f }, { "wi_blackhole", 0.6f }, { "reverb", 0.25f }, { "size", 0.9f }, { "rev_damp", 0.7f } } },

        { "Frozen Cloud", {
            { "harmony", 0.95f }, { "width", 0.75f }, { "character", 0.45f }, { "attack", 120.0f }, { "release", 2.0f }, { "sustain", 6.0f },
            { "wk_freeze", 0.5f }, { "wi_freeze", 0.7f }, { "wk_grain", 0.25f }, { "wi_grain", 0.4f },
            { "reverb", 0.42f }, { "size", 0.92f }, { "shimmer", 0.15f } } },

        { "Glitch Stutter", {
            { "harmony", 1.0f }, { "character", 0.4f }, { "release", 0.4f },
            { "wk_stutter", 0.45f }, { "wi_stutter", 0.5f }, { "delay_mix", 0.18f }, { "delay_sync", 2 }, { "feedback", 0.3f },
            { "reverb", 0.2f }, { "size", 0.55f } } },

        { "Metal Bells", {
            { "harmony", 0.9f }, { "width", 0.68f }, { "character", 0.4f }, { "release", 1.2f }, { "sustain", 4.0f },
            { "wk_ring", 0.45f }, { "wi_resonator", 0.5f }, { "reverb", 0.35f }, { "size", 0.85f }, { "shimmer", 0.12f } } },

        { "Reverse Dream", {
            { "harmony", 1.0f }, { "width", 0.75f }, { "character", 0.45f }, { "attack", 80.0f }, { "release", 1.5f },
            { "wk_reverse", 0.4f }, { "wi_reverse", 0.55f }, { "chorus_mix", 0.2f }, { "reverb", 0.3f }, { "size", 0.85f } } },
    };
    return p;
}

// Parameters that belong to your setup, not to the sound: presets never change them
inline bool isSetupParam (const juce::String& id)
{
    return id == "input" || id == "gate" || id == "lowest" || id == "tempo_src"
        || id == "bpm" || id == "output" || id == "dry_timing" || id == "pad_latch" || id == "dry" || id == "sens"
        || id == "low_cut" || id == "bend_range" || id == "mod_depth" || id == "mod_target" || id == "voice_clean" || id == "ring_mode" || id == "single_note" || id == "latency_mode" || id == "midi_out" || id == "knob_bank";
}
