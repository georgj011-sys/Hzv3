#pragma once
// Glizzarine Harmonizer engine v2: real-time pitch-synchronous overlap-add (PSOLA) + vocoder layer.
// The singer's voice is analysed (pitch + one mark per vocal cycle). Every held key gets its own
// voice that rebuilds the singing at the key's pitch from those cycles (timbre stays), and the
// same keys play a vocoder synth shaped by the voice. No JUCE dependency, testable offline.
//
// v2: chord glide (voices slide to the nearest note of the next chord), voicing (extra octave
// voices / open spread), humanize, consonants + breath spread over the voices, low-latency mode.
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include "Vocoder.h"
#include "VoiceClean.h"

class HarmonizerEngine
{
public:
    static constexpr int maxVoices = 16;
    enum Voicing { Close = 0, BassDown, TopUp, BassTop, Spread };

    struct Params
    {
        float dry = 0.8f, harmony = 0.9f, formant = 0.0f, consonants = 0.3f;
        float attack = 0.015f, release = 0.6f;       // chord envelope (seconds)
        float width = 0.7f, lowestHz = 80.0f;
        float gate = 0.0f, sensitivity = 0.7f;   // gate: below this level nothing counts as singing (0 = off); sensitivity 0..1
        float sustain = 4.0f, leveling = 0.5f, subOctave = 0.0f, follow = 0.5f;
        bool  velBright = false; float velBrightAmt = 0.3f;
        bool  velAttack = false; float velAttackAmt = 0.5f;
        bool  velSend   = false; float velSendAmt = 0.5f;
        float vibratoCents = 0.0f, detuneCents = 0.0f, formantMod = 0.0f, harmonyBoost = 1.0f;
        float glide = 0.0f;       // seconds, voices slide to new notes (pad FX)
        bool  chaos = false;      // voices jump octaves at random (pad FX)
        float pitchShift = 0.0f;  // semitones added to all voices (octave pads, riser)
        float blend = 0.0f;       // 0 = harmonizer only, 1 = vocoder only
        float chordGlide = 0.0f;  // seconds; 0 = off. Voices slide to the nearest note of the next chord
        bool  glideLegato = true; // true: only when the new chord comes before the old one is let go
        int   voicing = Close;
        float humanize = 0.0f;    // 0..1
        bool  lowLatency = false;
        // v2.2
        float character = 0.0f;   // 0..1: every harmony voice sounds like another singer (formant, darker/lighter)
        float breath = 0.0f;      // 0..1: soft breathy air on the harmonies
        float swell = 0.0f;       // 0..1: the chord grows: bass, top, 9th, 7th, high octave fade in one after another
        // v2.3: ring-out is a choice now. Off = no singing, no sound.
        bool ringOut = false;     // notes you really sang ring on after you stop (sustain = how long)
        bool ringNew = false;     // also new notes play your last sung sound (only meant for the arp)
        // v2.9: one key = that note and nothing else; the extra voices (Voicing, Octave Down, Swell) come in from two different notes on
        bool pureSingle = false;
        float steady = 0.0f;      // v3.0: evens out the volume swells of your singing (0..1); soft singing stays softer, just not by as much
        float clean = 0.0f;       // v2.5: evens out and tidies up the voice before the harmonies are built (0..1)
        Vocoder::Params vocoder;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        inSize = 1 << 15;
        in.assign ((size_t) inSize, 0.0f);
        lp.assign ((size_t) inSize, 0.0f);
        body.assign ((size_t) inSize, 0.0f);
        lenv.assign ((size_t) inSize, 0.0f);
        bodyC = 1.0f - std::exp (-2.0f * 3.14159265f * std::min (5000.0f, 0.3f * (float) sr) / (float) sr);
        lenvC = 1.0f - std::exp (-1.0f / (0.008f * (float) sr));
        body1 = body2 = lenvE = 0.0f; lastMarkFr = 0.0f; look = maxT0;
        breathGain = 1.0f; uvSamples = 0; consNear = 0.0f; sungLvl = 0.0f;
        vflag.assign ((size_t) inSize, 0);
        diff.assign (4096, 0.0f);
        marks.clear(); marks.reserve (600);
        n = 0; lastMark = 0;
        t0 = (float) (sr / 150.0);
        voiced = false;
        lpState = lpState2 = 0.0f;
        lpC = 1.0f - std::exp (-2.0f * 3.14159265f * 900.0f / (float) sr);
        setLowest (params.lowestHz, params.lowLatency);
        for (auto& v : voices) resetVoice (v);
        for (auto& a : aux) resetVoice (a);
        hopCount = 0; uvSmooth = 0.0f;
        gateEnv = 0.0f; gateGain = 1.0f;
        gateRel = std::exp (-1.0f / (0.1f * (float) sr));
        gateMsC = 1.0f - std::exp (-1.0f / (0.01f * (float) sr));
        gateOpen = true; gateHold = 0;
        gateAtkC = 1.0f - std::exp (-1.0f / (0.002f * (float) sr));
        gateRelC = 1.0f - std::exp (-1.0f / (0.04f * (float) sr));
        capData.assign ((size_t) numSets * capN * capLen, 0.0f);
        for (auto& c : sets) c = CapSet();
        curSet = 0; capSkip = 0; markRun = 0.0f; sungRef = 0.0f; lastGood = false;
        capLevel = 0.0f; lastCapPos = 0; lastVoicedN = -1000000;
        levelSlow = 0.01f; levelGain = 1.0f; vibPhase = 0.0;
        devCents = devSmooth = 0.0f; countGain = 1.0f; devHave = false;
        for (int k = 0; k < 128; ++k) { keyDown[k] = false; lostAt[k] = 0; lostVel[k] = 0.0f; }
        lastCnt = 0; auxHoldUntil = 0; big = true; chordMode = true; evRef = evT = 0.0f;
        hpC = 1.0f - std::exp (-2.0f * 3.14159265f * 120.0f / (float) sr);
        smC = 1.0f - std::exp (-1.0f / (0.005f * (float) sr));
        sideC = 1.0f - std::exp (-2.0f * 3.14159265f * 350.0f / (float) sr);
        agcFastN = (int) (0.25 * sr); agcMemory = 1.5f;
        // consonants: high band above ~3 kHz, its energy against the whole signal
        consHpC = 1.0f - std::exp (-2.0f * 3.14159265f * std::min (3000.0f, 0.2f * (float) sr) / (float) sr);
        consEnvC = 1.0f - std::exp (-1.0f / (0.008f * (float) sr));
        consLp1 = consLp2 = consHfE = consAllE = 0.0f;
        consBuf.assign (4096, 0.0f); consW = 0; consTopL = consTopR = 0.0f;
        consTopC = 1.0f - std::exp (-2.0f * 3.14159265f * std::min (7000.0f, 0.4f * (float) sr) / (float) sr);
        vocoder.prepare (sampleRate); vocIdle = true;
        clean.prepare (sampleRate);
        harmS = params.harmony * params.harmonyBoost; dryS = params.dry; hBlendS = 1.0f; vocS = 0.0f;
        vocL.assign (8192, 0.0f); vocR.assign (8192, 0.0f); vocIn.assign (8192, 0.0f);
        brHpC = 1.0f - std::exp (-2.0f * 3.14159265f * std::min (1800.0f, 0.3f * (float) sr) / (float) sr);
        brLpC = 1.0f - std::exp (-2.0f * 3.14159265f * std::min (6000.0f, 0.4f * (float) sr) / (float) sr);
        brEnvA = 1.0f - std::exp (-1.0f / (0.001f * (float) sr)); brEnvR = 1.0f - std::exp (-1.0f / (0.004f * (float) sr));
        swC = 1.0f - std::exp (-1.0f / (0.03f * (float) sr));
        for (auto& b : brSt) b = 0.0f;
        rng = 98765u;
        qCount = 0; groupId = 0; pedal = false; lastNoteOn = -1; lastChordOn = -1000000;
    }

    void setParams (const Params& p)
    {
        const bool relatency = p.lowestHz != params.lowestHz || p.lowLatency != params.lowLatency;
        params = p;
        if (relatency) setLowest (p.lowestHz, p.lowLatency);
        vocoder.setParams (p.vocoder);
        clean.setAmount (p.clean);
    }
    const Params& getParams() const { return params; }
    void setVelocitySensitivity (float s) { velSens = std::min (1.0f, std::max (0.0f, s)); }
    int voiceNote (int i) const { return (i >= 0 && i < maxVoices && voices[i].active && voices[i].env.out > 0.02f) ? voices[i].note : -1; }
    float bandLevel (int b) const { return vocoder.bandLevel (b); }
    int activeVoices() const { int k = 0; for (auto& v : voices) if (v.active && (v.gate || v.sustained)) ++k; return k; }
    int getLatencySamples() const { return delay; }
    // how many different notes you hold (octaves count as the same note)
    int heldPitches() const
    {
        unsigned pcs = 0; int k = 0;
        for (auto& v : voices) if (v.active && ! v.pending && (v.gate || v.sustained) && v.note >= 0) pcs |= 1u << (v.note % 12);
        for (; pcs != 0; pcs &= pcs - 1) ++k;
        return k;
    }
    // keys that currently hold a voice (for MIDI out)
    bool noteHeld (int note) const
    {
        for (auto& v : voices) if (v.active && ! v.pending && v.note == note && (v.gate || v.sustained)) return true;
        for (int i = 0; i < qCount; ++i) if (q[i].note == note) return true;
        return false;
    }

    static float panOrder (int k)
    {
        static const float seq[8] = { 0.0f, -1.0f, 1.0f, -0.6f, 0.6f, -0.3f, 0.3f, -0.85f };
        return seq[k & 7];
    }

    // pan < -1.5 = automatic (centre, hard left, hard right, ...); env = nullptr: chord envelope
    // canGlide: the note may take over a voice of the previous chord (chord glide). The arp passes false.
    void noteOn (int note, float velocity, float pan = -2.0f, const EnvShape* env = nullptr, bool accent = false, bool canGlide = true)
    {
        if (note < 0 || note > 127) return;
        keyDown[note] = true; lostAt[note] = 0;
        const EnvShape shape = shapeFor (env, velocity);
        // v2.9: notes build up. What still rings keeps ringing at its own pace, whatever you add (v2.8 cut it short).
        chordMode = env == nullptr;

        if (canGlide && params.chordGlide > 0.001f)
        {
            bool sameKey = false;
            for (auto& x : voices) if (x.active && x.note == note && (x.gate || x.sustained)) sameKey = true;
            if (! sameKey)
            {
                if (env == nullptr)
                {
                    // chord: collect the notes that come together (a few ms), then lead the voices over
                    const int64_t win = (int64_t) ((params.lowLatency ? 0.012 : 0.025) * sr);
                    if (qCount == 0)
                    {
                        const bool sameChord = n - lastChordOn < win;   // a note of the chord that just started
                        lastChordOn = n;
                        if (sameChord) { startNote (note, velocity, pan, shape, accent); return; }
                        ++groupId;
                        if (! anyDonor (true)) { startNote (note, velocity, pan, shape, accent); return; }
                        qDeadline = n + win;
                    }
                    else lastChordOn = n;
                    for (int i = 0; i < qCount; ++i) if (q[i].note == note) { q[i].vel = velocity; return; }
                    if (qCount < maxQueue) { q[qCount++] = { note, velocity, pan, shape, accent }; return; }
                    resolveQueue();
                }
                else
                {
                    // pyramid: each entering note takes over the nearest voice that is fading out
                    ++groupId;
                    QNote one { note, velocity, pan, shape, accent };
                    if (lead (&one, 1, false)) return;
                }
            }
        }
        startNote (note, velocity, pan, shape, accent);
    }

    void noteOff (int note)
    {
        if (note >= 0 && note < 128) { keyDown[note] = false; lostAt[note] = 0; }
        for (int i = 0; i < qCount; ++i) if (q[i].note == note) { resolveQueue(); break; }
        for (auto& v : voices)
        {
            if (v.pending && v.pNote == note) { v.pReleased = ! pedal; v.pSustained = pedal; }
            if (v.active && v.note == note && v.gate)
            {
                v.gate = false; v.sustained = pedal;
                if (! pedal) { letGo (v); v.hDelay = 0; }
            }
        }
        if (! pedal) vocoder.noteOff (note);   // the vocoder follows the same keys (with the pedal: on pedal up)
    }

    void setSustain (bool down)
    {
        pedal = down;
        if (! down)
            for (auto& v : voices)
                if (v.pending && v.pSustained) { v.pSustained = false; v.pReleased = true; }
        if (! down)
            for (auto& v : voices)
                if (v.sustained) { v.sustained = false; letGo (v); v.hDelay = 0; if (! v.gate) vocoder.noteOff (v.note); }
    }

    void allNotesOff()
    {
        qCount = 0;
        for (int k = 0; k < 128; ++k) { keyDown[k] = false; lostAt[k] = 0; }
        for (auto& v : voices) { v.gate = false; v.sustained = false; v.pending = false; v.pSustained = v.pReleased = false; v.hDelay = 0; letGo (v); }
        vocoder.allOff();
    }

    // mono in; harmonies stereo (harmonizer + vocoder blend), your voice mono (delayed and direct), velocity send
    void process (const float* input, float* harmL, float* harmR, float* dryOut, float* dryDirect, float* sendL, float* sendR, int num)
    {
        const float fShiftBase = std::exp2 ((params.formant + params.formantMod) * 0.5f);
        const float slowC = 1.0f / (1.0f * (float) sr);
        const float glideC = params.glide > 0.001f ? 1.0f - std::exp (-1.0f / (params.glide * (float) sr)) : 0.0015f;
        const float offC = std::max (glideC, params.chordGlide > 0.001f ? 1.0f - std::exp (-1.0f / (0.5f * params.chordGlide * (float) sr)) : 0.0f);
        reviveLost();
        updateAux();
        // fading voices still count with what is left of them: otherwise the chord got up to 4 dB louder right after you let go
        float sounding = 0.0f;
        for (auto& v : voices) if (v.active) sounding += (v.gate || v.sustained) ? 1.0f : v.env.out;
        const float wantCount = std::pow (std::max (1.0f, sounding), -0.33f);
        const float consNorm = 0.9f / std::sqrt (std::max (1.0f, sounding));
        const double vib0 = vibPhase;
        const float hBlend = std::cos (params.blend * 1.5707963f), vBlend = std::sin (params.blend * 1.5707963f);
        const float fsr = (float) sr;
        const float hum = std::min (1.0f, std::max (0.0f, params.humanize));
        const int hop = params.lowLatency ? 128 : 256;
        const float sungMidi = (float) (69.0 + 12.0 * std::log2 ((sr / std::max (2.0f, t0)) / 440.0));
        const float chr = std::min (1.0f, std::max (0.0f, params.character));
        const float follow3 = params.follow * params.follow;   // v3.0: more of your own pitch movement (was the cube)
        const float humP = std::max (hum, 0.45f);   // a little life of its own in every voice, also with Humanize at 0
        const float brAmt = std::min (1.0f, std::max (0.0f, params.breath));
        if ((int) vocIn.size() < num) { vocIn.resize ((size_t) num, 0.0f); }

        for (int i = 0; i < num; ++i)
        {
            if (qCount > 0 && n >= qDeadline) resolveQueue();

            // gate: opens fast, stays open 80 ms after the level drops (word ends), then closes completely
            const float ax = std::abs (input[i]);
            // level follower (RMS over ~10 ms, so single noise peaks don't hold the gate open)
            gateEnv += (ax * ax - gateEnv) * gateMsC;
            const float lvl = std::sqrt (gateEnv) * 1.41f;
            // hysteresis: opens at the gate level, closes 6 dB below it
            if (params.gate <= 0.0f || lvl >= params.gate) { gateOpen = true; gateHold = (int) (0.08 * sr); }
            else if (gateHold > 0) --gateHold;
            else if (lvl < params.gate * 0.5f) gateOpen = false;
            const float gt = gateOpen ? 1.0f : 0.0f;
            gateGain += (gt - gateGain) * (gt > gateGain ? gateAtkC : gateRelC);
            const float x = input[i] * gateGain;
            // the harmonies hear the evened-out voice, the pitch detection and the gate the original one
            const float xc = clean.process (x, voiced);
            in[(size_t) (n & (inSize - 1))] = xc;
            lpState += lpC * (x - lpState);
            lpState2 += lpC * (lpState - lpState2);
            lp[(size_t) (n & (inSize - 1))] = lpState2;
            // what the harmonies are built from: the airy top (mostly breath) is turned down here, otherwise it gets
            // chopped into cycles and comes out as a harsh, pitched, digital noise. The real air is added once, below.
            body1 += bodyC * (xc - body1); body2 += bodyC * (body1 - body2);
            body[(size_t) (n & (inSize - 1))] = body2 + 0.35f * (xc - body2);
            lenvE += lenvC * (lpState2 * lpState2 - lenvE);
            lenv[(size_t) (n & (inSize - 1))] = std::sqrt (lenvE);
            ++n;

            if (++hopCount >= hop) { hopCount = 0; detectPitch(); }
            vflag[(size_t) (n & (inSize - 1))] = voiced ? 1 : 0;
            if (voiced && lastGood) lastVoicedN = n;   // only real notes, not a breath that looks like one for a moment
            placeMarks();

            const int64_t t = n - delay;
            const float tIn = in[(size_t) (t & (inSize - 1))];
            countGain += 0.0005f * (wantCount - countGain);
            // chaos pad: while it is held, every voice jumps to a random octave about 4 times a second
            if (params.chaos && ++chaosCount >= (int) (sr * 0.25))
            {
                chaosCount = 0;
                for (auto& cv : voices) if (cv.active) cv.chaosOct = (int) (rand01() * 3.0f) - 1;
            }
            else if (! params.chaos && chaosCount != 0)
            {
                chaosCount = 0;
                for (auto& cv : voices) cv.chaosOct = 0;
            }
            devSmooth += 0.002f * ((voiced ? devCents : 0.0f) - devSmooth);

            if (lastGood && vflag[(size_t) (t & (inSize - 1))])
                levelSlow += slowC * (std::abs (tIn) * 1.4f - levelSlow);
            if ((n & 31) == 0) wantGainC = std::min (30.0f, std::max (0.3f, std::pow (0.08f / std::max (1.0e-4f, levelSlow), params.leveling)));
            levelGain += 0.00005f * (wantGainC - levelGain);

            vibPhase += 5.5 / sr; if (vibPhase >= 1.0) vibPhase -= 1.0;
            const float vib = (float) std::sin (6.283185307 * vibPhase) * params.vibratoCents;
            // Follow Pitch: every voice follows your vibrato a little later than the others. (All of them moving at exactly
            // the same moment made the whole chord sway.)
            const float devNow = voiced ? devCents : 0.0f;

            // consonants and breath: the band above ~3 kHz, stronger when it dominates (S, T, K, breath)
            const float uv = vflag[(size_t) (t & (inSize - 1))] ? 0.0f : 1.0f;
            uvSmooth += (uv - uvSmooth) * 0.01f;
            consLp1 += consHpC * (tIn - consLp1);
            const float h1 = tIn - consLp1;
            consLp2 += consHpC * (h1 - consLp2);
            const float hf = h1 - consLp2;
            consHfE += consEnvC * (hf * hf - consHfE);
            consAllE += consEnvC * (tIn * tIn - consAllE);
            const float hfShare = std::min (1.0f, std::max (0.0f, (consHfE / (consAllE + 1.0e-9f) - 0.04f) * 4.0f));
            const bool singingNearby = (n - lastVoicedN) < (int64_t) (0.3 * sr);
            // S, T and K stay, but a breath (longer than 0.1 s without a note) sinks back, and nothing in here
            // gets louder than a share of your own singing
            uvSamples = uv > 0.5f ? uvSamples + 1 : 0;
            const float bWant = uvSamples > (int) (0.1f * fsr) ? 0.2f : 1.0f;
            breathGain += (bWant - breathGain) * (bWant > breathGain ? 1.0f / (0.005f * fsr) : 1.0f / (0.05f * fsr));
            consNear += ((singingNearby ? 1.0f : 0.0f) - consNear) / (0.03f * fsr);
            if (uv < 0.5f) sungLvl += (std::sqrt (consAllE) - sungLvl) / (0.2f * fsr);
            const float hfRms = std::sqrt (consHfE), hfMax = 0.3f * sungLvl;
            const float tame = breathGain * (hfRms > hfMax ? hfMax / (hfRms + 1.0e-9f) : 1.0f);
            const float consAmt = consNear > 1.0e-4f ? consNear * tame * params.consonants * (0.25f + 0.75f * std::max (uvSmooth, hfShare)) : 0.0f;
            consBuf[(size_t) consW] = hf * consAmt * 1.6f;

            float l = 0.0f, r = 0.0f, sl = 0.0f, srr = 0.0f, consE2 = 0.0f, bl = 0.0f, br = 0.0f;
            for (int vi = 0; vi < maxVoices + numAux; ++vi)
            {
                const bool main = vi < maxVoices;
                Voice& v = main ? voices[vi] : aux[vi - maxVoices];
                if (! v.active) continue;

                // steal fade, then the new note starts from silence
                if (v.pending)
                {
                    v.fade -= 1.0f / (0.005f * fsr);
                    if (v.fade <= 0.0f)
                    {
                        const bool rel = v.pReleased, sus = v.pSustained;
                        v.pending = false; v.pReleased = false; v.pSustained = false;
                        v.env.kill();
                        v.active = false;
                        begin (v, v.pNote, v.pVel, v.pPan, v.pShape, v.pAccent);
                        if (rel) { v.gate = false; letGo (v); v.hDelay = 0; vocoder.noteOff (v.note); }
                        else if (sus) { v.gate = false; v.sustained = true; }   // key already up, pedal still down
                    }
                }
                // humanize: a voice may come in a few ms late
                if (v.hDelay > 0 && --v.hDelay == 0) v.env.start (v.hShape);

                const float e = v.env.next (fsr);
                if (! v.env.active() && ! v.pending && v.hDelay == 0) { v.active = false; continue; }

                // smoothed per-voice values: nothing ever jumps
                v.velS += (v.vel - v.velS) * smC;
                v.panS += (v.pan - v.panS) * smC;
                v.accent *= 0.9997f;
                v.accentS += (v.accent - v.accentS) * smC;
                // let go: loudness match, tone and vibrato stay as they were, whatever you sing next
                v.openS += ((v.frozen ? 0.0f : 1.0f) - v.openS) * smC * 0.5f;
                if (! v.frozen) { v.lg = levelGain; if (voiced && lastGood) v.sMidi += 0.002f * (sungMidi - v.sMidi); }

                // pitch = glide (chord glide / glide pad) + smoothed octave offsets (chaos, octave pads, spread voicing)
                if (v.gPos < 1.0f) v.gPos = std::min (1.0f, v.gPos + v.gStep);
                const float offT = (float) (v.chaosOct + v.voicingOct) * 12.0f + params.pitchShift;
                v.offS += (offT - v.offS) * offC;
                v.glidePitch = basePitch (v) + v.offS;

                float cents = vib + params.detuneCents * (v.haas * 2.0f - 1.0f);
                float hGain = 1.0f;
                v.devS += ((v.frozen ? 0.0f : devNow) - v.devS) / ((0.02f + 0.1f * v.haas) * fsr);
                cents += v.devS * follow3;
                {
                    // humanize: slow pitch drift, own vibrato that grows in, slightly different level
                    if (--v.hDriftCount <= 0) { v.hDriftCount = (int) ((0.25f + 0.5f * rand01()) * fsr); v.hDriftT = (rand01() * 2.0f - 1.0f) * 9.0f; }
                    v.hDrift += (v.hDriftT * humP - v.hDrift) * (2.0f / fsr);
                    v.hVibPh += v.hVibRate / fsr; if (v.hVibPh >= 1.0f) v.hVibPh -= 1.0f;
                    v.hAge = std::min (1.0f, v.hAge + 1.0f / (0.6f * fsr));
                    const float sv = std::sin (6.2831853f * v.hVibPh);
                    cents += v.hDrift + sv * v.hVibDepth * humP * v.hAge;
                    if (main) hGain = 1.0f + hum * (v.hGain - 1.0f) + hum * 0.06f * sv;
                }

                if (v.nextMark <= (double) t + (double) maxT0)   // only work out the pitch when a grain is (almost) due
                {
                    const float targetPeriod = (float) (sr / (440.0 * std::pow (2.0, (v.glidePitch - 69.0) / 12.0 + cents / 1200.0)));
                    // low cut of the voices: 120 Hz, but low notes keep their fundamental
                    v.hpCv = 1.0f - std::exp (-6.2831853f * std::min (120.0f, 0.4f * fsr / std::max (2.0f, targetPeriod)) / fsr);
                    // voice character: lower voices get lower formants and a darker colour (like a deeper singer),
                    // higher ones lighter, and every voice its own little twist
                    float fsh = fShiftBase;
                    if (chr > 0.001f)
                    {
                        const float iv = std::max (-18.0f, std::min (18.0f, v.glidePitch - v.sMidi)) / 12.0f;
                        fsh *= std::exp2 (chr * (0.18f * iv + 0.08f * v.charR));
                        const float fc = 15000.0f * std::exp2 (chr * (-1.1f + 0.5f * v.charR - 0.6f * std::max (0.0f, -iv) + 0.3f * std::max (0.0f, iv)));
                        v.chC = 1.0f - std::exp (-6.2831853f * std::min (fc, 0.45f * fsr) / fsr);
                    }
                    else v.chC = 1.0f;
                    int guard = 0;
                    // a grain is built as late as possible: then the plugin already knows more of what you sing at that moment
                    const double ahead = (double) std::min ((float) maxT0, std::max (std::max ((float) look, v.heldP) / std::min (1.0f, fsh), 0.6f * targetPeriod + 8.0f));
                    while (v.nextMark <= (double) t + ahead && guard++ < 8)
                        emitGrain (v, targetPeriod, fsh, t);
                }

                const size_t idx = (size_t) (t & (olaSize - 1));
                float raw = v.ola[idx];
                v.ola[idx] = 0.0f;
                if (v.live)
                {
                    // level match to your voice: fast for the first 250 ms of a note (short arp notes and
                    // big octave jumps get their level right away), then slow and steady
                    const bool fast = v.agcAge < agcFastN;
                    if (fast) ++v.agcAge;
                    const float kp = fast ? 0.0006f : 0.00002f, ka = fast ? 0.0015f : 0.00003f;
                    const float tE = tIn * v.evG;   // the level it should have (Steady included), otherwise this would bring the swells back
                    v.pIn  += kp * (tE * tE - v.pIn);
                    v.pOut += kp * (raw * raw - v.pOut);
                    const float want = std::sqrt ((v.pIn + 1.0e-10f) / (v.pOut + 1.0e-10f));
                    v.agc += ka * (std::min (6.0f, std::max (0.5f, want)) - v.agc);
                    if (main && v.agcAge > agcFastN / 5) agcMemory += 0.0002f * (v.agc - agcMemory);   // what new voices start with (and ring out with)
                }
                if (params.velBright)
                {
                    const float cutVel = 1200.0f * std::exp2 (3.9f * v.velocity);
                    const float cut = std::min (0.45f * fsr, std::exp ((1.0f - params.velBrightAmt) * std::log (18000.0f) + params.velBrightAmt * std::log (cutVel)));
                    v.lpf += (1.0f - std::exp (-6.2831853f * cut / fsr)) * (raw - v.lpf);
                    raw = v.lpf;
                }
                if (v.chC < 0.999f) { v.chLp += v.chC * (raw - v.chLp); raw = v.chLp; }
                // ringing on: the quieter it gets, the softer the top, like a real room or string
                v.tailC += (v.tailT - v.tailC) * 0.0005f;
                v.tailLp += v.tailC * (raw - v.tailLp);
                if (v.tailC < 0.995f) raw = v.tailLp;
                const bool lowVoice = v.auxKind == AuxSub || v.auxKind == AuxLow || (v.auxKind == AuxSwell && v.note < 55);
                if (! lowVoice) { v.hpLp += v.hpCv * (raw - v.hpLp); raw -= v.hpLp * 0.85f; }

                if (v.auxKind == AuxSwell) v.auxLvlS += (v.auxLvl - v.auxLvlS) * swC;
                const float lvlA = main ? 1.0f : v.auxKind == AuxSub ? params.subOctave : v.auxKind == AuxSwell ? 0.55f * v.auxLvlS : 0.5f;
                const float fade = v.pending ? std::max (0.0f, v.fade) : 1.0f;
                const float amp = e * (1.0f - velSens * (1.0f - v.velS)) * lvlA * fade * (1.0f + v.accentS * 0.6f) * hGain;
                const float s = raw * v.agc * amp * v.lg;

                // stereo: low notes stay near the middle, the higher ones open up to the sides
                const float open = std::min (1.0f, std::max (0.15f, (v.glidePitch - 43.0f) / 14.0f));
                const float pan = std::min (1.0f, std::max (-1.0f, v.panS * params.width * open * (main ? 1.0f : 1.15f)));
                const float pl = std::sqrt (0.5f * (1.0f - pan));
                const float pr = std::sqrt (0.5f * (1.0f + pan));
                // the far side comes a few ms later (width), but only above ~350 Hz: a delayed low end sounds hollow and vanishes in mono
                // fractional delay: it can glide without skipping samples (no clicks when the pan moves)
                const float hdf = (0.3f + 0.7f * v.haas) * std::abs (pan) * 0.005f * fsr;
                const int hd = std::min (4000, (int) hdf); const float hfr = hdf - (float) hd;
                v.sideLp += sideC * (s - v.sideLp);
                v.haasBuf[(size_t) (v.haasW & 4095)] = s - v.sideLp;
                const float sd = v.sideLp + v.haasBuf[(size_t) ((v.haasW - hd) & 4095)] * (1.0f - hfr)
                               + v.haasBuf[(size_t) ((v.haasW - hd - 1) & 4095)] * hfr;
                v.haasW = (v.haasW + 1) & 0xFFFFF;
                float oL = pan < 0.0f ? s * pl : sd * pl;
                float oR = pan < 0.0f ? sd * pr : s * pr;

                // consonants: collected here, added once below (one copy per voice used to comb-filter into a hissy flange)
                if (main && consAmt > 0.0f) consE2 += e * e * fade * fade * v.openS * v.openS;   // not for chords you let go
                l += oL; r += oR;
                if (brAmt > 0.001f)
                {
                    // breath: noise that follows the voice's own waveform (so it pulses with the pitch, like real air)
                    const float as = std::abs (s);
                    v.bEnv += (as > v.bEnv ? brEnvA : brEnvR) * (as - v.bEnv);
                    const float nz = (rand01() * 2.0f - 1.0f) * v.bEnv;
                    bl += nz * pl; br += nz * pr;
                }
                if (params.velSend) { const float g = params.velSendAmt * v.velocity; sl += oL * g; srr += oR * g; }
            }
            if (consE2 > 0.0f)
            {
                // one soft stereo layer: a little later than the voices, slightly different left and right
                // default (0.45) stays as tuned; the upper half of the knob opens it up clearly
                const float cg = 0.8f * (1.0f + 0.9f * std::max (0.0f, params.consonants - 0.45f) / 0.55f) * consNorm * std::sqrt (consE2) * levelGain;
                const int dL = (int) (0.0035f * fsr), dR = (int) (0.0062f * fsr);
                float cl = consBuf[(size_t) ((consW - std::min (4000, dL)) & 4095)] * cg;
                float cr = consBuf[(size_t) ((consW - std::min (4000, dR)) & 4095)] * cg;
                consTopL += consTopC * (cl - consTopL); consTopR += consTopC * (cr - consTopR);   // no fizz above ~10 kHz
                l += consTopL; r += consTopR;
            }
            consW = (consW + 1) & 4095;
            if (brAmt > 0.001f)
            {
                // only the airy band: 1.8 .. 9 kHz
                brSt[0] += brHpC * (bl - brSt[0]); brSt[1] += brHpC * (br - brSt[1]);
                float hl = bl - brSt[0], hr = br - brSt[1];
                brSt[2] += brHpC * (hl - brSt[2]); brSt[3] += brHpC * (hr - brSt[3]);
                hl -= brSt[2]; hr -= brSt[3];
                brSt[4] += brLpC * (hl - brSt[4]); brSt[5] += brLpC * (hr - brSt[5]);
                l += brSt[4] * brAmt * 0.8f; r += brSt[5] * brAmt * 0.8f;
            }

            // knobs and faders glide (5 ms): no crackle when you ride them
            harmS += smC * (params.harmony * params.harmonyBoost - harmS);
            dryS += smC * (params.dry - dryS); hBlendS += smC * (hBlend - hBlendS);
            const float hg = harmS * countGain;   // (levelGain sits in every voice: v.lg)
            harmL[i] = l * hg * hBlendS;
            harmR[i] = r * hg * hBlendS;
            sendL[i] = sl * hg;
            sendR[i] = srr * hg;
            if ((n & 31) == 0) dryLvlC = std::pow (std::max (0.3f, levelGain), 0.75f);
            const float dg = dryS * dryLvlC;
            dryOut[i] = tIn * dg;
            dryDirect[i] = xc * dg;
            vocIn[(size_t) i] = tIn * std::min (8.0f, levelGain);   // vocoder hears the leveled, aligned voice
        }

        // vocoder layer (in chunks, any block size is fine)
        if (vBlend > 0.001f || vocS > 1.0e-4f)
        {
            vocIdle = false;
            int done = 0;
            while (done < num)
            {
                const int len = std::min (num - done, 64);   // small pieces: vibrato and pitch bend stay smooth
                const float centsT = devSmooth * params.follow + params.pitchShift * 100.0f
                                   + (float) std::sin (6.283185307 * (vib0 + 5.5 * (double) done / sr)) * params.vibratoCents;
                vocCents += 0.1f * (centsT - vocCents);
                std::fill (vocL.begin(), vocL.begin() + len, 0.0f);
                std::fill (vocR.begin(), vocR.begin() + len, 0.0f);
                vocoder.process (vocIn.data() + done, vocL.data(), vocR.data(), len, vocCents);
                const float gT = params.harmony * params.harmonyBoost * (vBlend > 0.001f ? vBlend : 0.0f);
                for (int i = 0; i < len; ++i) { vocS += smC * (gT - vocS); const float g = vocS * countGain; harmL[done + i] += vocL[(size_t) i] * g; harmR[done + i] += vocR[(size_t) i] * g; }
                done += len;
            }
        }
        else { vocoder.idle (! vocIdle); vocIdle = true; vocS = 0.0f; }   // switched off: it must not keep old notes for later
    }

    bool isVoiced() const { return voiced; }
    float currentPitchHz() const { return (float) (sr / t0); }
    float getLevelGain() const { return levelGain; }
    float inputLevelAligned() const { return levelSlow; }

private:
    struct Mark
    {
        int64_t pos = 0; float period = 256.0f; bool voiced = false; float fr = 0.0f; bool good = false;   // pos + fr = exact place; good = part of a real sung note
        double at() const { return (double) pos + (double) fr; }
    };
    enum AuxKind { AuxNone = 0, AuxSub, AuxLow, AuxHigh, AuxSwell };
    struct Voice
    {
        bool active = false, gate = false, sustained = false, live = false, sung = false;
        int note = -1; float vel = 1.0f, velS = 1.0f, velocity = 1.0f, pan = 0.0f, panS = 0.0f, haas = 0.0f;
        double nextMark = 0.0, lastSung = 0.0; uint64_t age = 0; int64_t onN = 0;
        float pIn = 0.0f, pOut = 0.0f, agc = 1.5f, ringAmt = 1.0f, lpf = 0.0f, hpLp = 0.0f, accent = 0.0f, accentS = 0.0f;
        float glidePitch = 60.0f; int chaosOct = 0, voicingOct = 0;
        float gFrom = 60.0f, gTo = 60.0f, gPos = 1.0f, gStep = 0.0f, offS = 0.0f;   // glide (semitones), smoothed offsets
        int capIdx = 0, haasW = 0, group = 0, auxKind = AuxNone, agcAge = 0;
        float charR = 0.0f, chC = 1.0f, chLp = 0.0f, bEnv = 0.0f, auxLvl = 0.0f, auxLvlS = 0.0f;   // v2.2: character, breath, swell level
        // v2.7: level the voice really plays, blend between your live voice (0) and the held sound (1)
        float lvl = 0.0f, heldMix = 0.0f, devS = 0.0f, hpCv = 0.015f; bool haveLast = false; Mark lastLive; float evG = 1.0f; uint32_t jr = 0;
        // v2.8: let go = frozen: plays only its own stored sound (capSet) and fades
        bool frozen = false; int capSet = 0;
        float walk = 0.0f, heldP = 0.0f, openS = 1.0f, lg = 1.0f, sMidi = 57.0f, peak = 0.0f, tailT = 1.0f, tailC = 1.0f, tailLp = 0.0f, sideLp = 0.0f;
        // humanize
        float hDrift = 0.0f, hDriftT = 0.0f, hVibPh = 0.0f, hVibRate = 5.5f, hVibDepth = 0.0f, hGain = 1.0f, hAge = 0.0f;
        int hDriftCount = 0, hDelay = 0; EnvShape hShape;
        SmoothEnv env;
        bool pending = false, pReleased = false, pSustained = false, pAccent = false; int pNote = 60; float pVel = 1.0f, pPan = 0.0f; EnvShape pShape; float fade = 1.0f;
        std::vector<float> ola, haasBuf;
    };
    struct QNote { int note; float vel; float pan; EnvShape shape; bool accent; };

    static constexpr int olaSize = 1 << 13;
    static constexpr int numSwell = 5;
    static constexpr int numAux = 3 + numSwell;
    static constexpr int maxQueue = 24;

    // v2.8: a key that is let go keeps the sound it had and fades with it. It no longer hears the microphone:
    // breaths, the next word or room noise used to run through the fading chord.
    void letGo (Voice& v)
    {
        v.env.release();
        if (! v.frozen) { v.frozen = true; v.capSet = curSet; }
    }

    void resetVoice (Voice& v)
    {
        const int kind = v.auxKind;
        v = Voice();
        v.auxKind = kind;
        v.ola.assign ((size_t) olaSize, 0.0f);
        v.haasBuf.assign (4096, 0.0f);
    }

    EnvShape shapeFor (const EnvShape* env, float velocity) const
    {
        EnvShape shape;
        if (env) return *env;
        shape.attack = std::max (0.005f, params.attack) + (params.velAttack ? params.velAttackAmt * 0.6f * (1.0f - velocity) : 0.0f);   // soft key = up to 0.6 s fade-in
        shape.decay = 1.0f; shape.sustain = 1.0f; shape.release = std::max (0.03f, params.release);
        return shape;
    }

    // ---------- glide ----------
    static float basePitch (const Voice& v)
    {
        const float p = v.gPos, s = p * p * (3.0f - 2.0f * p);   // smooth start and landing
        return v.gFrom + (v.gTo - v.gFrom) * s;
    }
    void startGlide (Voice& v, float from, float to, float seconds)
    {
        if (seconds <= 0.001f || std::abs (to - from) < 0.001f) { v.gFrom = v.gTo = to; v.gPos = 1.0f; v.gStep = 0.0f; return; }
        v.gFrom = from; v.gTo = to; v.gPos = 0.0f;
        v.gStep = (float) (1.0 / (std::max (0.001f, seconds) * sr));
    }

    // a voice of an earlier chord that could slide over: its key is still down, or it is fading out (Always mode).
    // With the pedal down everything you played stays, and new notes are added.
    // (not within 150 ms of its own start: the keys of a slightly rolled chord must not steal from each other)
    bool isHeldDonor (const Voice& v) const { return v.active && ! v.pending && v.hDelay == 0 && v.group != groupId && v.gate && ! pedal && n - v.onN >= (int64_t) (0.15 * sr); }
    bool isFadingDonor (const Voice& v) const { return v.active && ! v.pending && v.hDelay == 0 && ! v.gate && ! v.sustained && v.env.out > 0.03f; }
    bool anyDonor (bool chord) const
    {
        int held = 0;
        for (auto& v : voices)
        {
            if ((! chord || ! params.glideLegato) && isFadingDonor (v)) return true;
            if (chord && isHeldDonor (v)) ++held;
        }
        return held >= 2;   // one held note is never a chord that could move on
    }

    void resolveQueue()
    {
        const int k = qCount;
        qCount = 0;
        if (k <= 0) return;
        if (! lead (q, k, true))
            for (int i = 0; i < k; ++i) startNote (q[i].note, q[i].vel, q[i].pan, q[i].shape, q[i].accent);
    }

    // Voice leading: each note of the new chord takes over the voice of the old chord that is nearest,
    // with the smallest total movement (order-preserving matching, optimal on a line). Notes left over start
    // fresh, voices left over keep their old key (and fade when it is let go).
    // Returns false if there was no voice to lead (caller starts the notes normally).
    bool lead (QNote* notes, int k, bool chord)
    {
        int heldIdx[maxVoices], fadeIdx[maxVoices]; int nh = 0, nf = 0;
        for (int i = 0; i < maxVoices; ++i)
        {
            if (chord && isHeldDonor (voices[i])) heldIdx[nh++] = i;
            else if ((! chord || ! params.glideLegato) && isFadingDonor (voices[i])) fadeIdx[nf++] = i;
        }
        // adding is not changing: a single new note, notes over (or under) everything you hold, or anything on top of one
        // held note get voices of their own and sound together with what is there
        int lo = 1000, hi = -1, newLo = 1000, newHi = -1;
        for (int i = 0; i < nh; ++i) { lo = std::min (lo, voices[heldIdx[i]].note); hi = std::max (hi, voices[heldIdx[i]].note); }
        for (int i = 0; i < k; ++i) { newLo = std::min (newLo, notes[i].note); newHi = std::max (newHi, notes[i].note); }
        const bool useHeld = nh >= 2 && k >= 2 && newLo <= hi && newHi >= lo;
        int pool[maxVoices]; int m = 0;
        if (useHeld) for (int i = 0; i < nh; ++i) pool[m++] = heldIdx[i];
        for (int i = 0; i < nf; ++i) pool[m++] = fadeIdx[i];
        if (m == 0) return false;

        std::sort (pool, pool + m, [this] (int a, int b) { return basePitch (voices[a]) < basePitch (voices[b]); });
        int order[maxQueue]; for (int i = 0; i < k; ++i) order[i] = i;
        std::sort (order, order + k, [notes] (int a, int b) { return notes[a].note < notes[b].note; });

        // dp[i][j]: best cost using the first i voices for the first j notes; the longer list may skip entries
        static constexpr float inf = 1.0e9f;
        float dp[maxVoices + 1][maxQueue + 1];
        for (int i = 0; i <= m; ++i) for (int j = 0; j <= k; ++j) dp[i][j] = inf;
        dp[0][0] = 0.0f;
        for (int i = 0; i <= m; ++i)
            for (int j = 0; j <= k; ++j)
            {
                if (dp[i][j] >= inf) continue;
                if (i < m && j < k)
                {
                    const float c = dp[i][j] + std::abs (basePitch (voices[pool[i]]) - (float) notes[order[j]].note);
                    dp[i + 1][j + 1] = std::min (dp[i + 1][j + 1], c);
                }
                if (i < m && m > k) dp[i + 1][j] = std::min (dp[i + 1][j], dp[i][j]);   // skip a voice
                if (j < k && k > m) dp[i][j + 1] = std::min (dp[i][j + 1], dp[i][j]);   // skip a note
            }
        // walk back
        bool used[maxQueue] {};
        int vi = m, nj = k;
        int pairV[maxQueue], pairN[maxQueue]; int np = 0;
        while (vi > 0 && nj > 0)
        {
            const float c = std::abs (basePitch (voices[pool[vi - 1]]) - (float) notes[order[nj - 1]].note);
            if (std::abs (dp[vi][nj] - (dp[vi - 1][nj - 1] + c)) < 1.0e-3f) { pairV[np] = pool[vi - 1]; pairN[np] = order[nj - 1]; ++np; --vi; --nj; }
            else if (m > k && std::abs (dp[vi][nj] - dp[vi - 1][nj]) < 1.0e-3f) --vi;
            else --nj;
        }
        if (np == 0) return false;
        for (int p = 0; p < np; ++p) { claim (voices[pairV[p]], notes[pairN[p]]); used[pairN[p]] = true; }
        for (int j = 0; j < k; ++j)
            if (! used[j]) startNote (notes[j].note, notes[j].vel, notes[j].pan, notes[j].shape, notes[j].accent);
        return true;
    }

    // a voice of the old chord slides over to a note of the new one (it keeps its place in the stereo field)
    void claim (Voice& v, const QNote& qn)
    {
        const int oldNote = v.note;
        // the old key is still down: if it stays down, it gets a voice of its own again (reviveLost)
        if (oldNote >= 0 && oldNote < 128 && oldNote != qn.note && v.gate && keyDown[oldNote]) { lostAt[oldNote] = n + (int64_t) (0.5 * sr); lostVel[oldNote] = v.velocity; }
        v.onN = n;
        const float from = basePitch (v);
        v.note = qn.note; v.gate = true; v.sustained = false; v.frozen = false;
        v.vel = qn.vel; v.velocity = qn.vel;
        v.age = ++ageCounter; v.group = groupId; v.accent = 0.0f;
        startGlide (v, from, (float) qn.note, params.chordGlide);
        if (v.env.stage == 3 || v.env.stage == 0) v.env.start (qn.shape);   // was fading: comes back without a new attack
        lastNoteOn = qn.note;
        vocoder.moveNote (oldNote, qn.note, qn.vel, v.pan, qn.shape, params.chordGlide);   // v.pan: the voice's real place (qn.pan may be "automatic")
    }

    // a key whose voice was taken over by a chord glide, but that you keep holding: play it again
    void reviveLost()
    {
        for (int k = 0; k < 128; ++k)
        {
            if (lostAt[k] == 0 || n < lostAt[k]) continue;
            lostAt[k] = 0;
            if (keyDown[k] && ! noteHeld (k)) startNote (k, lostVel[k], -2.0f, shapeFor (nullptr, lostVel[k]), false);
        }
    }

    void startNote (int note, float velocity, float pan, const EnvShape& shape, bool accent)
    {
        Voice* v = nullptr;
        for (auto& x : voices) if (x.active && x.note == note) v = &x;            // same key again
        if (! v) for (auto& x : voices) if (! x.active) { v = &x; break; }
        bool steal = false;
        if (! v)
        {
            // steal: prefer a releasing voice, then the oldest; it fades out over 5 ms first
            for (auto& x : voices) if (! x.gate && ! x.sustained && (! v || x.age < v->age)) v = &x;
            if (! v) { v = &voices[0]; for (auto& x : voices) if (x.age < v->age) v = &x; }
            steal = true;
        }

        if (pan < -1.5f)
        {
            // the first free place in the stereo field (chords that are only fading out don't count)
            int k = 0;
            for (; k < 8; ++k)
            {
                bool taken = false;
                for (auto& x : voices) if (x.active && &x != v && ! x.frozen && std::abs ((x.pending ? x.pPan : x.pan) - panOrder (k)) < 0.01f) taken = true;
                if (! taken) break;
            }
            pan = panOrder (k);
        }

        if (steal || (v->active && v->note != note))
        {
            if (! v->pending) vocoder.noteOff (v->note);   // the stolen note must not hang in the vocoder
            v->pReleased = v->pSustained = false;
            v->pending = true; v->pNote = note; v->pVel = velocity; v->pPan = pan; v->pShape = shape; v->pAccent = accent;
            v->fade = 1.0f;
            return;
        }
        begin (*v, note, velocity, pan, shape, accent);
    }

    void startVoice (Voice& v)
    {
        v.pIn = v.pOut = 0.0f; v.agc = agcMemory; v.agcAge = 0; v.ringAmt = 1.0f; v.live = false; v.sung = false; v.capIdx = 0;
        v.frozen = false; v.walk = 0.0f; v.heldP = 0.0f; v.openS = 1.0f; v.lg = levelGain; v.peak = 0.0f; v.tailT = v.tailC = 1.0f; v.tailLp = v.sideLp = 0.0f;
        v.sMidi = (float) (69.0 + 12.0 * std::log2 ((sr / std::max (2.0f, t0)) / 440.0));
        v.lvl = 0.0f; v.heldMix = 0.0f; v.haveLast = false; v.devS = 0.0f; v.hpCv = hpC;
        v.lpf = 0.0f; v.hpLp = 0.0f; v.chaosOct = 0; v.hDelay = 0; v.chLp = 0.0f; v.bEnv = 0.0f;
        v.charR = rand01() * 2.0f - 1.0f;
        v.nextMark = (double) (n - delay);
        std::fill (v.ola.begin(), v.ola.end(), 0.0f);
        std::fill (v.haasBuf.begin(), v.haasBuf.end(), 0.0f);
    }

    // v2.9: how much is still ringing (0 = nothing). A key you add to a ringing note joins it with the same stored sound at
    // the same level, so you can build a chord up after you stopped singing. With nothing ringing a key stays silent.
    float ringingNow() const
    {
        if (! params.ringOut || params.sustain <= 0.01f || sets[curSet].count == 0) return 0.0f;
        float most = 0.0f;
        for (auto& x : voices)
        {
            if (! x.active || x.pending || ! x.sung || x.env.out < 0.02f) continue;
            const CapSet& s = sets[x.frozen ? x.capSet : curSet];
            float avg = 0.0f; for (int i = 0; i < s.count; ++i) avg += s.c[i].rms / (float) s.count;
            most = std::max (most, std::min (1.0f, x.lvl / (even (avg) + 1.0e-9f)) * x.env.out);
        }
        return most > 0.02f ? ringFromLevel (most) : 0.0f;
    }

    void begin (Voice& v, int note, float velocity, float pan, const EnvShape& shape, bool accent)
    {
        const bool fresh = ! v.active;
        const float join = chordMode ? ringingNow() : 0.0f;
        if (fresh) { startVoice (v); v.panS = pan; }
        else if (v.env.out < 0.05f) v.panS = pan;   // almost silent: jump to the new place instead of sliding through the stereo field
        const int prevNote = v.note;
        v.active = true; v.note = note; v.gate = true; v.sustained = false; v.frozen = false;
        v.velocity = velocity; v.vel = velocity;
        // a new key press has not been sung yet, so it has nothing to ring out with (except next to ringing notes, and in the arp, see ringNew)
        v.ringAmt = join > 0.0f ? join : 1.0f; v.sung = join > 0.0f; v.onN = n;
        if (! fresh && v.note != prevNote) v.agcAge = 0;
        if (fresh) v.velS = velocity;
        v.age = ++ageCounter; v.group = groupId;
        v.pan = pan;
        if (fresh) v.haas = (float) ((v.age * 7919u) % 100u) / 100.0f;
        // glide pad: slide in from the previous note
        if (params.glide > 0.001f && prevNote >= 0 && ! fresh) startGlide (v, basePitch (v), (float) note, params.glide);
        else if (params.glide > 0.001f && lastNoteOn >= 0) startGlide (v, (float) lastNoteOn, (float) note, params.glide);
        else startGlide (v, (float) note, (float) note, 0.0f);
        v.chaosOct = params.chaos ? (int) (rand01() * 3.0f) - 1 : 0;
        if (fresh) v.offS = (float) (v.chaosOct + v.voicingOct) * 12.0f + params.pitchShift;
        v.accent = accent ? 1.0f : 0.0f;
        // humanize: every voice gets its own little character
        v.hGain = 1.0f + 0.3f * (rand01() * 2.0f - 1.0f);
        v.hVibRate = 4.6f + 1.6f * rand01();
        v.hVibDepth = 6.0f + 10.0f * rand01();
        v.hVibPh = rand01(); v.hAge = 0.0f; v.hDriftCount = 0;
        if (fresh) { v.hDrift = 0.0f; v.hDriftT = 0.0f; }
        const int hd = params.humanize > 0.001f && fresh ? (int) (rand01() * params.humanize * 0.03f * sr) : 0;
        if (hd > 0) { v.hDelay = hd; v.hShape = shape; }
        else v.env.start (shape);
        lastNoteOn = note;
        vocoder.noteOn (note, velocity, pan, shape);
    }

    // extra voices: octave down (knob), voicing doubles (bass an octave down, top an octave up) and spread
    void updateAux()
    {
        int lowest = 1000, highest = -1; float velLo = 0.0f, velHi = 0.0f;
        int order[maxVoices]; int cnt = 0;
        for (int i = 0; i < maxVoices; ++i)
        {
            auto& v = voices[i];
            if (! (v.active && ! v.pending && (v.gate || v.sustained))) continue;
            order[cnt++] = i;
            if (v.note < lowest) { lowest = v.note; velLo = v.velocity; }
            if (v.note > highest) { highest = v.note; velHi = v.velocity; }
        }
        // letting go of a chord: the keys never come up at exactly the same time. Keep the extra voices where they are
        // for a moment, otherwise they jump to the keys that are left and you hear a short wrong note.
        if (cnt < lastCnt) auxHoldUntil = n + (int64_t) (0.12 * sr); else if (cnt > lastCnt) auxHoldUntil = 0;
        lastCnt = cnt;
        const bool frozen = cnt > 0 && n < auxHoldUntil;
        // spread (open voicing): every second voice from the top goes down an octave
        std::sort (order, order + cnt, [this] (int a, int b) { return voices[a].note > voices[b].note; });
        if (! frozen) for (int j = 0; j < cnt; ++j) voices[order[j]].voicingOct = 0;   // fading voices keep where they were
        // one key (or the same note in octaves) = just that note
        unsigned heldPcs = 0; for (int j = 0; j < cnt; ++j) heldPcs |= 1u << (voices[order[j]].note % 12);
        if (! frozen) big = ! params.pureSingle || (heldPcs & (heldPcs - 1)) != 0;
        if (! frozen && big && params.voicing == Spread && cnt >= 2)
            for (int j = 1; j < cnt; j += 2) voices[order[j]].voicingOct = -1;

        const bool any = cnt > 0 && big;
        const float auxGlide = params.chordGlide > 0.001f ? params.chordGlide : 0.03f;
        auto drive = [&] (Voice& a, int kind, bool want, int note, float vel, float pan, float haas)
        {
            a.auxKind = kind;
            if (want)
            {
                if (frozen && a.active && a.gate && a.note >= 0) { note = a.note; vel = a.velocity; }
                note = std::min (127, std::max (0, note));
                if (! a.active)
                {
                    startVoice (a); a.active = true;
                    EnvShape s; s.attack = 0.05f; s.release = std::max (0.05f, params.release); a.env.start (s);
                    startGlide (a, (float) note, (float) note, 0.0f); a.offS = params.pitchShift;
                    a.panS = pan;
                }
                else if (a.env.stage == 3) { EnvShape s = a.env.shape; s.release = std::max (0.05f, params.release); a.env.start (s); }
                if (a.note != note && a.note >= 0) startGlide (a, basePitch (a), (float) note, auxGlide);
                a.note = note; a.gate = true; a.sustained = false; a.frozen = false;
                a.velocity = vel; a.vel = vel; a.pan = pan; a.haas = haas;
            }
            else if (a.active && a.gate) { a.gate = false; letGo (a); }
        };
        drive (aux[0], AuxSub, params.subOctave > 0.001f && any, lowest - 12, velLo, 0.0f, 0.0f);
        drive (aux[1], AuxLow, (params.voicing == BassDown || params.voicing == BassTop) && any, lowest - 12, velLo, -0.85f, 0.55f);
        drive (aux[2], AuxHigh, (params.voicing == TopUp || params.voicing == BassTop) && any, highest + 12, velHi, 0.85f, 0.75f);

        // harmony swell: the chord grows one voice after another as the fader goes up
        const float sw = std::min (1.0f, std::max (0.0f, params.swell));
        int ext[numSwell]; for (auto& e : ext) e = -1;
        if (any && sw > 0.001f)
        {
            const int r = lowest;
            bool pcs[12] {}; int different = 0;
            for (int j = 0; j < cnt; ++j) { const int pc = voices[order[j]].note % 12; if (! pcs[pc]) { pcs[pc] = true; ++different; } }
            const bool bassTaken = params.voicing == BassDown || params.voicing == BassTop;
            const bool topTaken = params.voicing == TopUp || params.voicing == BassTop;
            if (different < 3)
            {
                // one key (or two): Swell makes it bigger, but only in octaves. A C stays a C, nothing else is added.
                if (! bassTaken) ext[0] = r - 12;
                if (! topTaken)  ext[1] = highest + 12;
            }
            else
            {
                // a real chord: find its root (also when another chord note is at the bottom), then add colour
                int root = r % 12;
                for (int i = 0; i < 12; ++i)
                {
                    const int pc = (r + i) % 12;
                    if (pcs[pc] && pcs[(pc + 7) % 12] && (pcs[(pc + 3) % 12] || pcs[(pc + 4) % 12])) { root = pc; break; }
                }
                const bool minor = pcs[(root + 3) % 12] && ! pcs[(root + 4) % 12];
                const int seventh = pcs[(root + 10) % 12] ? 10 : pcs[(root + 11) % 12] ? 11 : minor ? 10 : 11;   // never against a 7th you play
                auto above = [] (int pc, int floorNote) { int x = floorNote + 1; while (((x - pc) % 12 + 12) % 12 != 0) ++x; return x; };
                auto nearest = [] (int pc, int centre) { int best = centre; int bd = 99; for (int x = centre - 6; x <= centre + 6; ++x) if (((x - pc) % 12 + 12) % 12 == 0 && std::abs (x - centre) < bd) { bd = std::abs (x - centre); best = x; } return best; };
                if (! bassTaken) ext[0] = r - 12;                                       // foundation under the chord
                else if (pcs[(r + 7) % 12]) ext[0] = r - 5;                             // (the octave is taken: the fifth, if you play it)
                {   // next note of your chord above the top
                    int best = 1000;
                    for (int pc = 0; pc < 12; ++pc) if (pcs[pc]) best = std::min (best, above (pc, highest));
                    ext[1] = best;
                }
                ext[2] = nearest ((root + 2) % 12, highest + 2);                        // the 9th, up high
                ext[3] = nearest ((root + seventh) % 12, (r + highest) / 2 + 5);        // the 7th, inside
                ext[4] = above (root, highest + 6);                                     // root, an octave up on top
            }
            for (int k = 0; k < numSwell; ++k)
            {
                // never double a key you hold (or another swell voice): move it an octave up
                if (ext[k] < 0) continue;
                for (int guard = 0; guard < 3; ++guard)
                {
                    bool clash = false;
                    for (int j = 0; j < cnt; ++j) if (voices[order[j]].note == ext[k]) clash = true;
                    for (int m = 0; m < k; ++m) if (ext[m] == ext[k]) clash = true;
                    if (! clash) break;
                    ext[k] += 12;
                }
            }
        }
        static const float swPan[numSwell] = { 0.0f, 0.7f, -0.6f, 0.35f, -0.85f };
        for (int k = 0; k < numSwell; ++k)
        {
            Voice& a = aux[3 + k];
            const float lv = std::min (1.0f, std::max (0.0f, sw * (float) numSwell - (float) k));
            a.auxLvl = lv;
            drive (a, AuxSwell, lv > 0.001f && ext[k] >= 0, ext[k] >= 0 ? ext[k] : a.note, k == 0 ? velLo : velHi, swPan[k], 0.2f + 0.15f * (float) k);
        }
    }

    void setLowest (float hz, bool lowLat)
    {
        params.lowestHz = hz;
        params.lowLatency = lowLat;
        maxT0 = (int) std::ceil (sr / std::max (50.0f, hz));
        look = maxT0;
        const int old = delay;
        // normal: 1.6 periods of the lowest note; low latency: one period (grains come from a cycle earlier)
        delay = lowLat ? maxT0 + 24 : (int) (maxT0 * 1.6f) + 32;
        if (old != delay)
            for (int vi = 0; vi < maxVoices + numAux; ++vi)
            {
                Voice& v = vi < maxVoices ? voices[vi] : aux[vi - maxVoices];
                if (! v.ola.empty()) std::fill (v.ola.begin(), v.ola.end(), 0.0f);   // nothing stale pops up after the jump
                v.nextMark = (double) (n - delay);
            }
    }

    float at (int64_t p) const { return in[(size_t) (p & (inSize - 1))]; }
    float atLp (int64_t p) const { return lp[(size_t) (p & (inSize - 1))]; }
    float atBody (int64_t p) const { return body[(size_t) (p & (inSize - 1))]; }
    float cycleRms (double centre, float halfWidth) const
    {
        const int64_t c = (int64_t) std::llround (centre); const int h = std::max (2, std::min (maxT0, (int) halfWidth));
        float e = 0.0f; int k2 = 0;
        for (int k = -h; k <= h; ++k) { if (c + k >= n) break; const float a = atBody (c + k); e += a * a; ++k2; }
        return std::sqrt (e / (float) std::max (1, k2));
    }
    // smooth curve through four neighbouring samples (a straight line dulls the sound by a different amount in every grain)
    static float curve (float a, float b, float c, float d, float f)
    { return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a))); }

    // YIN pitch detection on the newest samples.
    // Coarse pass on every 4th lag (8x less work, no CPU spikes), then a fine search around the result.
    void detectPitch()
    {
        const int W = params.lowLatency ? 512 : 768;
        const int dec = std::max (1, (int) (sr / 12000.0));
        const int tauMin = std::max (2, (int) (sr / 1000.0)), tauMax = maxT0;
        if (n < W + tauMax + 2 * dec + 2) return;
        const int64_t start = n - W - tauMax;
        const int64_t base = start + tauMax;
        double energy = 0.0;
        for (int j = 0; j < W; j += 2) { const float s = atLp (base + j); energy += s * s; }
        const float rms = (float) std::sqrt (energy / (W / 2));

        const int qMax = tauMax / dec;
        if ((int) diff.size() < qMax + 2) diff.resize ((size_t) qMax + 2, 0.0f);
        std::vector<float>& d = diff;
        float running = 0.0f;
        d[0] = 1.0f;
        for (int q = 1; q <= qMax; ++q)
        {
            const int tau = q * dec;
            double sum = 0.0;
            for (int j = 0; j < W; j += dec) { const float a = atLp (base + j) - atLp (base + j - tau); sum += a * a; }
            running += (float) sum;
            d[(size_t) q] = (float) sum * (float) q / std::max (1.0e-12f, running);
        }
        const float s = std::min (1.0f, std::max (0.0f, params.sensitivity));
        const float absThr = 0.1f + 0.15f * s;
        const int qMin = std::max (1, tauMin / dec);
        int best = -1; float bestVal = 1.0f;
        for (int q = qMin; q < qMax; ++q)
            if (d[(size_t) q] < absThr && d[(size_t) q] < d[(size_t) q - 1] && d[(size_t) q] <= d[(size_t) q + 1])
            { best = q; bestVal = d[(size_t) q]; break; }
        if (best < 0)
            for (int q = qMin; q < qMax; ++q)
                if (d[(size_t) q] < bestVal) { bestVal = d[(size_t) q]; best = q; }

        // sensitivity: higher = quieter and breathier singing still counts
        // (v2.3: stricter than before, room noise and hum used to pass as singing)
        const float enter = 0.2f + 0.25f * s, stay = enter + 0.15f;
        const float loudThr = std::pow (10.0f, (-30.0f - 60.0f * s) / 20.0f);
        const bool periodic = best > 0 && bestVal < (voiced ? stay : enter);
        // a new note has to be a bit louder than one that is already going: breaths and small noises don't start one
        const bool loud = rms > std::max (loudThr, clean.quietLimit() * (voiced ? 1.0f : 2.5f)) && gateOpen;   // gate closed = nothing counts as singing
        unvoicedHops = (periodic && loud) ? 0 : unvoicedHops + 1;
        const int hopsPerVoice = params.lowLatency ? 2 : 1;
        const bool isVoice = (periodic && loud) || (voiced && loud && unvoicedHops < hopsPerVoice * (1 + (int) (s * 4.0f)));
        if (isVoice && periodic)
        {
            // fine search around the coarse lag
            const int centre = best * dec;
            int bt = centre; double bv = 1.0e30, vals[64] {};
            const int lo = std::max (2, centre - dec), hi = std::min ({ tauMax, centre + dec, lo + 62 });
            for (int tau = lo; tau <= hi && tau - lo < 64; ++tau)
            {
                double sum = 0.0;
                for (int j = 0; j < W; j += 2) { const float a = atLp (base + j) - atLp (base + j - tau); sum += a * a; }
                vals[tau - lo] = sum;
                if (sum < bv) { bv = sum; bt = tau; }
            }
            float tau = (float) bt;
            if (bt > lo && bt < hi)
            {
                const double a = vals[bt - 1 - lo], b = vals[bt - lo], c = vals[bt + 1 - lo];
                const double den = a - 2.0 * b + c;
                if (std::abs (den) > 1.0e-12) tau += (float) (0.5 * (a - c) / den);
            }
            tau = std::max (2.0f, tau);
            const bool jump = voiced && std::abs (tau - t0) > 0.2f * t0;
            if (jump && std::abs (tau - pendingTau) > 0.1f * tau) { pendingTau = tau; }
            else { t0 = voiced && ! jump ? 0.6f * t0 + 0.4f * tau : tau; pendingTau = 0.0f; }
            const double semis = 69.0 + 12.0 * std::log2 ((sr / t0) / 440.0);
            // Follow Pitch: only vibrato and bends, measured against your own average. It used to be the distance to the
            // nearest semitone: that pulled the chord out of tune and made it jump when you sang between two notes.
            const float sem = (float) semis;
            if (! devHave || std::abs (sem - devAvg) > 0.8f) { devAvg = sem; devHave = true; }
            else devAvg += (1.0f - std::exp (-(params.lowLatency ? 128.0f : 256.0f) / (0.35f * (float) sr))) * (sem - devAvg);
            devCents = std::min (70.0f, std::max (-70.0f, (sem - devAvg) * 100.0f));
        }
        if (! isVoice) { devHave = false; devCents = 0.0f; }
        voiced = isVoice;
    }

    // one analysis mark per vocal cycle, placed on the cycle's peak
    void placeMarks()
    {
        const float period = voiced ? t0 : 256.0f;
        const int64_t search = (int64_t) (period * 0.25f);
        if (n < lastMark + (int64_t) period + search + 1) return;
        int64_t m = lastMark + (int64_t) period; float mfr = 0.0f;
        const bool goesOn = ! marks.empty() && marks.back().voiced;
        if (voiced && ! (goesOn && alignMark (period, search, m, mfr)))
        {
            int64_t bestP = m; float bestV = -1.0e9f;
            for (int64_t p = m - search; p <= m + search; ++p)
            { const float v = atLp (p); if (v > bestV) { bestV = v; bestP = p; } }
            m = bestP;
        }
        if (voiced) look = std::min (maxT0, (int) (1.35f * period) + 8);
        if (voiced && ! goesOn)
        {
            // a note was just recognised: the bit of it that has not been played yet is sung too, not left out
            const int64_t limit = n - delay + look;
            while (! marks.empty() && ! marks.back().voiced && marks.back().pos > limit) marks.pop_back();
            int extra = 0; while (extra < 12 && m - (int64_t) ((float) (extra + 1) * period) > limit) ++extra;
            for (int i = extra; i >= 1; --i)
            { Mark b; b.pos = m - (int64_t) ((float) i * period); b.period = period; b.voiced = true; marks.push_back (b); }
        }
        // keep copies of the last few sung cycles, so held notes can ring on after you stop
        if (! marks.empty() && marks.back().voiced)
        {
            const Mark& pm = marks.back();
            const int half = std::min (1200, (int) pm.period);
            // only steady cycles: when you stop, the last cycles fade out, and ringing on with those
            // would make held notes drop in level the moment you stop singing
            double e = 0.0;
            if (pm.pos + half + 2 <= n) for (int k = -half; k <= half; ++k) { const float a = atBody (pm.pos + k); e += a * a; }
            const float cycRms = (float) std::sqrt (e / (2.0 * half + 1.0));
            // after a pause the old loudness fades from memory too (soft singing after loud singing used to be taken for a fade-out)
            const float gap = (float) std::max<int64_t> (0, pm.pos - lastCapPos - 2 * half); lastCapPos = pm.pos;
            capLevel = std::max (cycRms, capLevel * std::exp (-(float) half / (0.5f * (float) sr) - gap / (2.0f * (float) sr)));
            // v2.8: only from real notes. A breath that looks like a tone for a moment used to replace the sound a chord was ringing with.
            if (pm.pos + half + 2 <= n && cycRms >= 0.7f * capLevel && (pm.good || sets[curSet].count == 0) && (capSkip++ & 1) == 0)
            {
                ownSet();
                CapSet& cs = sets[curSet];
                const int slot = cs.w; cs.w = (cs.w + 1) % capN; cs.count = std::min (capN, cs.count + 1);
                float* d = capPtr (curSet, slot);
                for (int k = -half - 1; k <= half + 2; ++k) d[k + half + 1] = atBody (pm.pos + k);
                Captured& c = cs.c[slot];
                c.period = (float) half; c.fr = pm.fr; c.rms = cycRms; c.pos = pm.pos;
                c.low = lenv[(size_t) (pm.pos & (inSize - 1))];
            }
        }
        // a real note: goes on for 60 ms and is not far below your usual level. Breaths and small noises never get there.
        {
            const float lv = voiced ? cycleRms ((double) m, 0.5f * period) : 0.0f;
            markRun = voiced && lv > 0.12f * sungRef ? markRun + period : 0.0f;
            lastGood = markRun > 0.06f * (float) sr;
            if (lastGood)   // your usual level: found within a second, then it moves very slowly
            {
                evT += period / (float) sr;
                if (evRef <= 0.0f) evRef = lv;
                else evRef += (1.0f - std::exp (-period / ((evT < 1.0f ? 0.3f : 20.0f) * (float) sr))) * (lv - evRef);
            }
            sungRef = std::max (lastGood ? lv : 0.0f, sungRef * std::exp (-period / (10.0f * (float) sr)));
        }
        Mark nm; nm.pos = m; nm.period = period; nm.voiced = voiced; nm.fr = mfr; nm.good = lastGood;
        marks.push_back (nm);
        lastMark = m; lastMarkFr = mfr;
        while (marks.size() > 512) marks.erase (marks.begin());
    }

    float* capPtr (int set, int slot) { return capData.data() + ((size_t) set * capN + (size_t) slot) * capLen; }
    // new cycles must not go into a set that a fading chord still plays from: take a free one and start it with the last few cycles
    void ownSet()
    {
        bool used[numSets] {};
        for (int i = 0; i < maxVoices + numAux; ++i)
        {
            const Voice& x = i < maxVoices ? voices[i] : aux[i - maxVoices];
            if (x.active && x.frozen) used[x.capSet] = true;
        }
        if (! used[curSet]) return;
        int f = 0; while (f < numSets - 1 && used[f]) ++f;   // one more set than voices: there is always a free one
        const CapSet& o = sets[curSet]; CapSet& s = sets[f];
        s = CapSet();
        const int k = std::min (4, o.count);
        for (int i = 0; i < k; ++i)
        {
            const int from = (o.w - k + i + capN) % capN;
            std::copy (capPtr (curSet, from), capPtr (curSet, from) + capLen, capPtr (f, i));
            s.c[i] = o.c[from];
        }
        s.w = k; s.count = k; curSet = f;
    }

    // continue from the last mark: find the shift where this cycle looks most like the last one (finer than one sample).
    // Marks that sit on slightly different places of the cycle are what made the voices rough.
    bool alignMark (float period, int64_t search, int64_t& m, float& fr) const
    {
        const int half = (int) (period * 0.5f), R = std::min (maxShift, (int) (period * 0.12f));
        const double exact = (double) lastMark + (double) lastMarkFr;
        const int64_t lm = (int64_t) std::llround (exact), c0 = (int64_t) std::llround (exact + (double) period);
        if (R < 1 || lm - half - 2 < 0 || c0 + R + 2 >= n || n - (lm - half) >= inSize) return false;
        float cc[2 * maxShift + 1]; float best = -2.0f; int bk = 0;
        for (int k = -R; k <= R; ++k)
        {
            float xy = 0.0f, xx = 1.0e-12f, yy = 1.0e-12f;
            for (int j = -half; j <= half; j += 2)
            {
                if (c0 + k + j >= n) break;
                const float a = atLp (lm + j), b = atLp (c0 + k + j);
                xy += a * b; xx += a * a; yy += b * b;
            }
            const float c = xy / std::sqrt (xx * yy);
            cc[k + R] = c;
            if (c > best) { best = c; bk = k; }
        }
        if (best < 0.6f) return false;   // the sound changes too much here: take the peak instead
        float f = 0.0f;
        if (bk > -R && bk < R)
        {
            const float a = cc[bk - 1 + R], b = cc[bk + R], c = cc[bk + 1 + R], den = a - 2.0f * b + c;
            if (std::abs (den) > 1.0e-9f) f = std::min (0.5f, std::max (-0.5f, 0.5f * (a - c) / den));
        }
        double at = exact + (double) (c0 - lm) + (double) bk + (double) f;
        // a gentle pull to the peak, so the marks never wander off
        const int64_t mid = (int64_t) at; int64_t peak = mid; float pv = -1.0e9f;
        for (int64_t p = mid - search; p <= mid + search && p < n; ++p) if (atLp (p) > pv) { pv = atLp (p); peak = p; }
        at += 0.03 * ((double) peak - at);
        m = (int64_t) std::floor (at); fr = (float) (at - (double) m);
        return true;
    }

    // v3.0 Steady: every cycle is moved towards your usual level. No attack or release time, so it cannot pump.
    float even (float l) const
    {
        if (params.steady <= 0.0f || evRef <= 0.0f) return l;
        const float q = std::sqrt (l * l / (evRef * evRef) + 0.0064f);
        return l * std::min (kMaxLift, std::max (0.35f, std::pow (q, -0.8f * params.steady)));
    }
    static constexpr float kMaxLift = 2.0f;
    // ringing on: stands first, then sinks (it used to drop right away, which sounded like a swell when you came back in)
    static float ringLevel (float a) { const float x = std::log (std::max (1.0e-6f, a)) / std::log (0.001f); return std::pow (0.001f, x * x); }
    static float ringFromLevel (float l) { return std::pow (0.001f, std::sqrt (std::max (0.0f, std::log (std::max (1.0e-6f, std::min (1.0f, l))) / std::log (0.001f)))); }

    // one grain at v.nextMark. src: a cycle of your voice; or c: a stored one.
    // t = current output position: grain parts before it are already played and must not be written
    // (they would sit in the ring buffer and pop up as a click one buffer length later)
    void addGrain (Voice& v, const Mark* src, const float* store, int storeSize, float P, float storeFr, float targetPeriod, float fShift, float level, int64_t t)
    {
        const int64_t centre = (int64_t) std::llround (v.nextMark);
        const float cf = (float) (v.nextMark - (double) centre);
        int half = std::max (2, std::min (maxT0, std::max ((int) (P / fShift), (int) (0.6f * targetPeriod))));
        half = (int) std::max<int64_t> (2, std::min<int64_t> (half, centre - t));   // never start in the middle of a grain
        if (half < 8) return;
        const float gain = level * std::min (2.0f, targetPeriod / (float) half);
        const double base = src != nullptr ? src->at() : (double) (P + 1.0f + storeFr);
        for (int k = std::max (-half, (int) (t - centre)); k <= half; ++k)
        {
            const float kk = (float) k - cf;
            if (std::abs (kk) > (float) half) continue;
            const double sp = base + (double) (kk * fShift);
            const int64_t s0 = (int64_t) std::floor (sp);
            const float f = (float) (sp - (double) s0);
            float s;
            if (src != nullptr)
            {
                if (s0 + 2 >= n) break;   // never read samples that have not arrived yet
                s = curve (atBody (s0 - 1), atBody (s0), atBody (s0 + 1), atBody (s0 + 2), f);
            }
            else
            {
                if (s0 < 1 || s0 + 2 >= (int64_t) storeSize) continue;
                s = curve (store[s0 - 1], store[s0], store[s0 + 1], store[s0 + 2], f);
            }
            const float w = 0.5f + 0.5f * std::cos (3.14159265f * kk / (float) half);
            v.ola[(size_t) ((centre + k) & (olaSize - 1))] += s * w * gain;
        }
    }

    // v2.7: the next grain of a voice. Your live voice and the held sound (your last clean cycles) blend into each other.
    // They used to be switched, back and forth at every word end: that was the shutter.
    void emitGrain (Voice& v, float targetPeriod, float fShift, int64_t t)
    {
        int si = -1, newest = -1; double bestDist = 1.0e18;
        // v3.0: like people in a choir, every voice says the same thing a moment (4 .. 24 ms) later than the next one.
        // Reading the very same instant of your voice made them one robot.
        const double aim = v.nextMark - (0.004 + 0.02 * (double) v.haas) * sr * (params.lowLatency ? 0.3 : 1.0);
        for (int i = (int) marks.size() - 1; i >= 0; --i)
        {
            const Mark& mk = marks[(size_t) i];
            if (mk.pos + (int64_t) std::min ((float) maxT0, std::max (mk.period, 0.6f * targetPeriod * fShift)) + 3 > n) continue;   // not all of it is there yet
            if (newest < 0) newest = i;
            const double dd = std::abs (mk.at() - aim);
            if (dd < bestDist) { bestDist = dd; si = i; }
            if (mk.at() < aim - 2.0 * maxT0) break;
        }
        const Mark* src = si >= 0 ? &marks[(size_t) si] : nullptr;
        const float srcLvl = src != nullptr ? cycleRms (src->at(), 0.5f * src->period) : 0.0f;   // how loud you are right there
        bool live = src != nullptr && src->voiced && ! v.frozen && bestDist < (params.lowLatency ? 2.6 : 2.0) * maxT0;

        const int setNo = v.frozen ? v.capSet : curSet;
        const CapSet& cs = sets[setNo];
        const int capCount = cs.count;
        auto nth = [&cs, capCount] (int i) { return (cs.w - capCount + i + capN) % capN; };   // 0 = oldest
        float capAvg = 0.0f, capLow = 0.0f; int first = 0;
        if (capCount > 0)
        {
            const int64_t newestPos = cs.c[nth (capCount - 1)].pos;
            while (first < capCount - 1 && cs.c[nth (first)].pos < newestPos - (int64_t) (0.3 * sr)) ++first;   // only the last thing you sang
            const float k = 1.0f / (float) (capCount - first);
            for (int i = first; i < capCount; ++i) { capAvg += cs.c[nth (i)].rms * k; capLow += cs.c[nth (i)].low * k; }
            capAvg = even (capAvg);
        }
        // a chord is ringing: only a real note takes over again, not a breath or a click
        if (live && ! src->good && v.sung && v.heldMix > 0.5f && (params.ringOut || params.ringNew) && params.sustain > 0.01f && v.ringAmt > 1.0e-4f) live = false;

        const float T = targetPeriod, fsr = (float) sr;
        if (live)
        {
            // really sung (not just a little noise that looks like a tone): only this may be held or ring out
            if (srcLvl > 0.25f * capLevel) { v.sung = true; v.ringAmt = 1.0f; }
            if (srcLvl > 0.5f * capLevel) v.lastSung = v.nextMark;
        }
        const float gapS = (float) ((v.nextMark - v.lastSung) / sr);
        const bool ring = ((params.ringOut && v.sung) || params.ringNew) && params.sustain > 0.01f && capCount > 0 && v.ringAmt > 1.0e-4f;

        // Ring Time all the way up: it stands until you let go
        const float ringFade = params.sustain > 9.95f ? 1.0f : std::exp (std::log (0.001f) * T / (std::max (0.01f, params.sustain) * fsr));
        float want = live ? even (srcLvl) : 0.0f; bool held = false;
        if (live && srcLvl > 1.0e-7f) v.evG = want / srcLvl;
        if (v.frozen) { want = v.lvl * (ring ? ringFade : 1.0f); held = true; }   // let go: its own sound, the release does the fade
        else if (capCount > 0 && (v.sung || ring || v.lvl > 1.0e-5f))
        {
            // short holes (S, T, K, a missed moment) and word ends: the voice sinks with your own fade, never faster than this
            float floorLvl = v.lvl * std::exp (-T / ((v.sung && gapS < 0.15f ? 0.14f : 0.05f) * fsr));
            if (v.sung && ! live && gapS < 0.15f && capLow > 1.0e-6f)
            {
                const int64_t p = std::min (n - 1, std::max<int64_t> (0, (int64_t) v.nextMark));
                const float yours = std::min (1.0f, lenv[(size_t) (p & (inSize - 1))] / capLow) * capAvg;
                floorLvl = std::max (floorLvl, std::min (yours, v.lvl * std::exp (T / (0.04f * fsr))));
            }
            if (ring && ! (live && srcLvl > 0.5f * capLevel))
            {
                if (! live) v.ringAmt *= ringFade;
                const float ringNow = ringLevel (v.ringAmt);
                floorLvl = std::max (floorLvl, std::min (ringNow * capAvg, std::max (0.25f * ringNow * capAvg, v.lvl * std::exp (T / (0.08f * fsr)))));   // rises softly, no jump at a word end
            }
            if (floorLvl > want) { want = floorLvl; held = true; }
        }
        // coming in: quick, but never as a jump
        if (! held && want > v.lvl) want = std::min (want, std::max (0.25f * want, v.lvl * std::exp (T / ((v.heldMix > 0.02f ? 0.03f : 0.006f) * fsr))));   // back out of a ringing chord: softer
        v.lvl = want;

        const float target = held ? 1.0f : 0.0f;
        if (! live && ! v.haveLast) v.heldMix = target;
        else v.heldMix += std::max (-std::min (0.25f, T / (0.04f * fsr)), std::min (0.25f, target - v.heldMix));
        if (live) { v.lastLive = *src; v.haveLast = true; }
        // how far it has died away decides how soft the top gets (12 kHz .. 3 kHz)
        if (v.heldMix < 0.5f) { v.peak = v.lvl; v.tailT = 1.0f; }
        else
        {
            v.peak = std::max (v.peak, v.lvl);
            const float down = 20.0f * std::log10 (std::max (1.0e-3f, v.lvl * (v.frozen ? v.env.out : 1.0f) / (v.peak + 1.0e-9f)));
            v.tailT = down > -0.5f ? 1.0f : 1.0f - std::exp (-6.2831853f * std::min (0.45f * fsr, 12000.0f * std::exp2 (std::max (-36.0f, down) / 18.0f)) / fsr);
        }
        if (v.heldMix <= 0.0f) v.walk = 0.0f;
        v.heldP = (v.heldMix > 0.0f || v.frozen) && capCount > 0 ? cs.c[nth (capCount - 1)].period + 8.0f : 0.0f;   // stored cycles need their full length
        v.live = live && v.heldMix < 0.5f;   // the level match only listens to your live voice

        if (want > 1.0e-5f)
        {
            if (v.heldMix < 1.0f && v.haveLast && n - v.lastLive.pos < (int64_t) inSize - 2 * maxT0 - 8)
            {
                // between two of your cycles both are mixed, so the voice glides instead of repeating single cycles
                const Mark a = v.lastLive; Mark b; float mixB = 0.0f;
                if (live)
                {
                    const int j = aim > a.at() ? si + 1 : si - 1;
                    if (j >= 0 && j <= newest && marks[(size_t) j].voiced && std::abs (marks[(size_t) j].at() - a.at()) < 1.5 * (double) a.period)
                    {
                        b = marks[(size_t) j];
                        mixB = (float) std::min (0.5, std::abs (aim - a.at()) / (std::abs (b.at() - a.at()) + 1.0e-9));
                    }
                }
                const float g = 1.0f - v.heldMix;
                const float la = live ? srcLvl : cycleRms (a.at(), 0.5f * a.period);
                addGrain (v, &a, nullptr, 0, a.period, 0.0f, T, fShift, g * (1.0f - mixB) * std::min (4.0f, want / (la + 1.0e-9f)), t);
                if (mixB > 0.001f)
                    addGrain (v, &b, nullptr, 0, b.period, 0.0f, T, fShift, g * mixB * std::min (4.0f, want / (cycleRms (b.at(), 0.5f * b.period) + 1.0e-9f)), t);
            }
            if (v.heldMix > 0.0f && capCount > 0)
            {
                // the stored sound: wander slowly back and forth through the last stretch you sang, a few neighbouring cycles
                // blended at a time and every voice at its own speed. One fixed cycle repeated sounds like a machine.
                v.walk = std::fmod (v.walk + T / fsr / 3.0f * (0.75f + 0.5f * v.haas), 2.0f);
                const float z = v.walk > 1.0f ? 2.0f - v.walk : v.walk;
                const float u = (float) (capCount - 1) - z * (float) (capCount - 1 - first);
                float w[capN] {}, sum = 0.0f;
                for (int i = first; i < capCount; ++i) { const float d = ((float) i - u) / 1.5f; w[i] = std::exp (-0.5f * d * d); if (w[i] < 0.08f) w[i] = 0.0f; sum += w[i]; }
                for (int i = first; i < capCount; ++i)
                    if (w[i] > 0.0f)
                    {
                        const int slot = nth (i); const Captured& c = cs.c[slot];
                        addGrain (v, nullptr, capPtr (setNo, slot), capLen, c.period, c.fr, T, fShift,
                                  v.heldMix * std::min (4.0f, want / (c.rms + 1.0e-9f)) * w[i] / (sum + 1.0e-9f), t);
                    }
            }
        }
        // no singer repeats a cycle to the exact sample: a tiny, inaudible unevenness (0.25 %) takes the buzz out
        if (v.jr == 0) v.jr = 1u + (uint32_t) std::max (0, v.note) * 7919u + (uint32_t) (v.haas * 1000.0f);
        v.jr = v.jr * 1664525u + 1013904223u;
        const float uneven = 0.0025f * ((float) (v.jr >> 8) / 8388608.0f - 1.0f);
        v.nextMark += std::max (1.0f, targetPeriod * (1.0f + uneven));
    }

    float rand01() { rng = rng * 1664525u + 1013904223u; return (float) (rng >> 8) / 16777216.0f; }

    Params params;
    double sr = 44100.0;
    std::vector<float> in, lp, diff;
    static constexpr int maxShift = 128;
    std::vector<float> body, lenv;   // the voice without its harsh top; level of its low part
    float bodyC = 0.5f, body1 = 0.0f, body2 = 0.0f, lenvC = 0.003f, lenvE = 0.0f, lastMarkFr = 0.0f;
    float breathGain = 1.0f, consNear = 0.0f, sungLvl = 0.0f; int uvSamples = 0, look = 600;
    std::vector<uint8_t> vflag;
    float uvSmooth = 0.0f;
    int inSize = 0, hopCount = 0, maxT0 = 600, delay = 1000;
    float wantGainC = 1.0f, dryLvlC = 1.0f;
    int64_t n = 0, lastMark = 0;
    float t0 = 300.0f, lpState = 0.0f, lpState2 = 0.0f, lpC = 0.12f;
    bool voiced = false, pedal = false;
    int unvoicedHops = 0;
    float pendingTau = 0.0f;
    float gateEnv = 0.0f, gateGain = 1.0f, gateRel = 0.999f, gateAtkC = 0.5f, gateRelC = 0.001f, gateMsC = 0.002f;
    bool gateOpen = true; int gateHold = 0;
    int chaosCount = 0;
    static constexpr int capN = 16, capLen = 2 * 1200 + 8, numSets = maxVoices + numAux + 1;
    struct Captured { float period = 0.0f, fr = 0.0f, rms = 0.0f, low = 0.0f; int64_t pos = 0; };
    struct CapSet { Captured c[capN]; int count = 0, w = 0; };
    CapSet sets[numSets]; std::vector<float> capData; int curSet = 0; uint32_t capSkip = 0;
    float capLevel = 0.0f, markRun = 0.0f, sungRef = 0.0f, sideC = 0.05f; bool lastGood = false;
    int64_t lastVoicedN = -1000000;
    float levelSlow = 0.01f, levelGain = 1.0f;
    float vocCents = 0.0f, devAvg = 60.0f; bool devHave = false;
    bool keyDown[128] {}; int64_t lostAt[128] {}; float lostVel[128] {};   // keys held / keys whose voice glided away
    int lastCnt = 0; int64_t auxHoldUntil = 0; bool big = true, chordMode = true; float evRef = 0.0f, evT = 0.0f;
    double vibPhase = 0.0;
    float devCents = 0.0f, devSmooth = 0.0f, countGain = 1.0f, hpC = 0.02f, smC = 0.01f;
    float consHpC = 0.3f, consEnvC = 0.003f, consLp1 = 0.0f, consLp2 = 0.0f, consHfE = 0.0f, consAllE = 0.0f;
    std::vector<float> consBuf; int consW = 0; float consTopL = 0.0f, consTopR = 0.0f, consTopC = 0.7f;
    std::vector<Mark> marks;
    Voice voices[maxVoices];
    Voice aux[numAux];
    QNote q[maxQueue]; int qCount = 0; int64_t qDeadline = 0, lastChordOn = -1000000; int groupId = 0;
    uint64_t ageCounter = 0;
    float velSens = 0.6f;
    float agcMemory = 1.5f; int agcFastN = 12000;
    int lastNoteOn = -1;
    uint32_t rng = 98765u;
    float brHpC = 0.2f, brLpC = 0.7f, brEnvA = 0.5f, brEnvR = 0.1f, swC = 0.001f, brSt[6] {};
    Vocoder vocoder; bool vocIdle = true;
    VoiceClean clean;
    float harmS = 0.9f, dryS = 0.8f, hBlendS = 1.0f, vocS = 0.0f;   // smoothed levels
    int64_t lastCapPos = 0;
    std::vector<float> vocL, vocR, vocIn;
};
