#pragma once

// The SIDECAR: a small second desk beside WHITMAN, as studios wheeled one in when the main desk
// ran out of inputs, or to commit a drum or keyboard balance to two tracks while tracking. It is
// one of four real ones, each with its own channels, controls and character:
//
//   Neve BCM10    1969: a compact broadcast desk that became the classic studio sidecar. Its 1066
//                 preamp / EQ channels summed to a stereo bus, no direct outputs. (The real one had
//                 ten channels; here eight.)
//   API 1604      1970s: a 16 x 4 American desk built in small numbers and used as a sidecar:
//                 312-style preamps, 550A EQ, four buses, an echo send to one of four echo buses,
//                 two aux sends, a stereo mix. (Here eight channels, each with a 550A; the real one
//                 had sixteen, twelve with 550As.)
//   Altec 1567A   1958 tube mixer, used as a pair: each has four mic inputs (and a high-level input,
//                 left out here), a mixing pot each, master, bass and treble. Mono, or one a side.
//   Shure M67     1968 transistor mic mixer, a pair daisy-chained (as at Woodstock): four inputs
//                 each with a gain pot and a low-frequency roll-off switch, and a master. Mono, or
//                 one a side.
//
// Sources: Sound On Sound and Sweetwater on the BCM10 (ten 1066-fitted channels summing into a
// stereo bus; no direct outputs, so a sub-mixer); Vintage King on the 1066 (HPF 45/70/160/360 Hz,
// low 35/60/100/220 Hz, mid 0.7/1.2/2.4/3.6/7 kHz, high shelf fixed at 10 kHz; BAE: +/-16 dB);
// Vintage King on the 1604 (16 x 4, 4 echo sends off one pot, 2 aux, twelve 550A); API and Waves
// on the 550A (50/100/200/300/400 Hz, 0.4/0.8/1.5/3/5 kHz, 5/7/10/12.5/15 kHz; 2, 4, 6, 9, 12 dB
// steps; proportional Q; 50 Hz - 15 kHz band-pass; peak / shelf on the outer bands); Vintage King
// on the 1604's summing (unbalanced, noisier than today's); the 1567A's front panel (recording.org:
// four low-level and one high-level input, five mixers, master, bass, treble, VU range); Shure's
// M67 data sheet (four inputs with gain controls, a low-frequency roll-off on each, low distortion
// to +18 dBm). Not published, so estimated and marked so: the 1567A's tone ranges and amplifiers,
// the M67's roll-off (Shure's later M267: 6 dB/oct at 150 Hz), every desk's noise.

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cmath>
#include "Node.h"

namespace melville
{

namespace sidecar
{
    enum Model { bcm10 = 0, api1604, altec1567, shureM67, numModels };
    constexpr int maxChannels = 8;            // every sidecar here is eight channels (the real ones had 4 to 16)

    /** The levels: as Hawthorne and WHITMAN, 0 VU = +4 dBu = -18 dBFS, so 0 dBFS = +22 dBu. */
    inline float dbuToPeak (float dbu) noexcept { return std::pow (10.0f, (dbu - 22.0f) / 20.0f); }

    /** One of a desk's amplifiers, from the outside (as WHITMAN's AmpModel): where it clips, how soon
        it rounds off, its second harmonic (lopsided stages), its third (the transformer's iron, rising
        as the frequency falls; and the stage's own), how lopsided, its bandwidth. */
    struct AmpSpec
    {
        float clipDbu = 26.0f, knee = 0.9f, refDbu = 20.0f, h2Pct = 0.0f, lfH3Pct = 0.0f, lfHz = 30.0f;
        float asym = 0.0f, lowCutHz = 0.0f, highCutHz = 0.0f, h3Pct = 0.0f;
    };

    struct Amp
    {
        float posClip = 1.0f, negClip = 1.0f, kneePos = 1.0f, kneeNeg = 1.0f;
        float h2c = 0.0f, h3c = 0.0f, h3k = 0.0f, fluxCoef = 0.0f;
        float hpCoef = 1.0f, lpCoef = 0.0f;
        bool hp = false, lp = false;

        void set (const AmpSpec& s, double sr) noexcept
        {
            const float clip = dbuToPeak (s.clipDbu);
            negClip = clip;
            posClip = clip * (1.0f - s.asym);
            kneePos = posClip * s.knee;
            kneeNeg = negClip * s.knee;
            const float ref = dbuToPeak (s.refDbu);
            h2c = 2.0f * (s.h2Pct / 100.0f) / ref;
            h3c = 4.0f * (s.h3Pct / 100.0f) / (ref * ref);
            fluxCoef = std::exp (-juce::MathConstants<float>::twoPi * s.lfHz / (float) sr);
            const float g50 = s.lfHz / std::sqrt (50.0f * 50.0f + s.lfHz * s.lfHz);
            h3k = s.lfH3Pct > 0.0f ? 4.0f * (s.lfH3Pct / 100.0f) / (ref * ref * g50 * g50 * g50) : 0.0f;
            hp = s.lowCutHz > 0.0f;
            hpCoef = std::exp (-juce::MathConstants<float>::twoPi * juce::jmax (1.0f, s.lowCutHz) / (float) sr);
            lp = s.highCutHz > 0.0f && s.highCutHz < (float) sr * 0.45f;
            lpCoef = lp ? std::exp (-juce::MathConstants<float>::twoPi * s.highCutHz / (float) sr) : 0.0f;
        }

        /** State for one signal running through it. */
        struct State { float flux = 0.0f, hpIn = 0.0f, hpOut = 0.0f, lpOut = 0.0f; };

        float process (float x, State& st) const noexcept
        {
            if (hp) { const float y = hpCoef * (st.hpOut + x - st.hpIn); st.hpIn = x; st.hpOut = y; x = y; }
            st.flux = st.flux * fluxCoef + x * (1.0f - fluxCoef);
            float y = x + h2c * x * x - h3c * x * x * x - h3k * st.flux * st.flux * st.flux;
            if (y > kneePos)       y = kneePos + (posClip - kneePos) * std::tanh ((y - kneePos) / (posClip - kneePos));
            else if (y < -kneeNeg) y = -kneeNeg - (negClip - kneeNeg) * std::tanh ((-y - kneeNeg) / (negClip - kneeNeg));
            if (lp) { st.lpOut = y + lpCoef * (st.lpOut - y); y = st.lpOut; }
            return y;
        }
    };

    /** What a model is: its face, its channels and what each has, its amplifiers and noise. */
    struct ModelInfo
    {
        const char* name;          // the picker and the window
        const char* badge;         // on its panel
        const char* maker;
        const char* history;
        const char* sound;
        int channels;
        int units;                 // 1 desk, or 2 boxes chained (the Altecs, the Shures)
        bool pan, buses, sends, eq1066, eq550, altecTone, lowCut, stereo;
        int eqChannels;            // the 1604: 550A on the first twelve only
        AmpSpec channelAmp, mainAmp;
        float hissDbfs, humDbfs;   // the noise at the output with everything at unity (hum: mains, 50 Hz)
    };

    inline const ModelInfo& info (int m)
    {
        static const ModelInfo models[numModels] = {
            { "Neve BCM10", "BCM10",
              "Neve Electronics  -  England  -  designed 1969, made from 1970",
              "Rupert Neve's compact broadcast console: 1066 preamp and EQ channels summed to a stereo bus through 1272 "
              "line amplifiers and Marinair transformers, no direct outputs - so in studios it became the classic sidecar: "
              "wheeled in beside the main desk for more inputs, or to submix the drums. Pete Townshend had one at home with "
              "a Studer 8-track. (The real one had ten channels; this one eight.)",
              "Class A and transformers: thick, solid lows, a smooth 10 kHz top, and a gentle even-harmonic glow when the "
              "GAIN is pushed. The 1066's mids sit lower than the 1073's.",
              8, 1, true, false, false, true, false, false, false, true, 8,
              AmpSpec { 26.5f, 0.88f, 20.0f, 0.030f, 0.045f, 30.0f, 0.03f, 4.0f, 0.0f, 0.0f },
              AmpSpec { 26.5f, 0.88f, 20.0f, 0.012f, 0.030f, 30.0f, 0.02f, 3.0f, 0.0f, 0.0f },
              -104.0f, -120.0f },

            { "API 1604", "API 1604",
              "Automated Processes Inc.  -  New York  -  1970s",
              "A four-bus American desk built in small numbers and loved as a sidecar. Each channel: API's discrete preamp, "
              "the 550A equaliser, an echo send switched to one of four echo buses, two aux sends, assignment to the four "
              "buses and the stereo mix. Its summing buses weren't balanced, so it's a touch noisier than its descendants. "
              "(The real one had sixteen channels, twelve with 550As; this one eight, all with them.)",
              "Punchy and forward in the low mids; the 550A's stepped bands get narrower the harder you push, so small moves "
              "stay broad and big ones bite. The 2520 op-amps and 2503 transformers hit hard before they give.",
              8, 1, true, true, true, false, true, false, false, true, 8,
              AmpSpec { 28.0f, 0.90f, 20.0f, 0.025f, 0.060f, 35.0f, 0.05f, 6.0f, 0.0f, 0.040f },
              AmpSpec { 28.0f, 0.90f, 20.0f, 0.020f, 0.050f, 35.0f, 0.04f, 5.0f, 0.0f, 0.030f },
              -94.0f, -116.0f },

            { "Altec 1567A (pair)", "1567A",
              "Altec Lansing  -  USA  -  from 1958",
              "A five-input valve mixer amplifier made for broadcast, recording and PA: four mic inputs and one high-level "
              "input, a mixing pot each, then master, bass and treble. Studios chained a pair beside the desk for extra "
              "mics; here the two boxes' eight mic inputs, one box each side or summed to mono.",
              "Valves and transformers all the way: warm, round and a little loose in the lows, thickening with second "
              "harmonic as it's pushed, with a faint hum and hiss under it. (Its amplifiers and tone ranges aren't "
              "published: estimated.)",
              8, 2, false, false, false, false, false, true, false, false, 0,
              AmpSpec { 19.0f, 0.50f, 12.0f, 0.60f, 0.25f, 40.0f, 0.40f, 18.0f, 16000.0f, 0.0f },
              AmpSpec { 24.0f, 0.55f, 18.0f, 0.40f, 0.20f, 40.0f, 0.35f, 20.0f, 17000.0f, 0.0f },
              -84.0f, -88.0f },

            { "Shure M67 (pair)", "M67",
              "Shure Brothers  -  Evanston, USA  -  from 1968",
              "A four-input transistor microphone mixer for broadcast and remotes, made from 1968 to 1987 and built to be "
              "daisy-chained into a bigger mixer - as at Woodstock. Each input has a gain pot and a low-frequency roll-off "
              "switch; there's a master and a VU. A pair here: eight inputs, one box a side or both in mono.",
              "Clean and plain until it nears its +18 dBm ceiling - which comes much sooner than a studio desk's - then "
              "the transistors and little transformers harden and grit up. Lean, mid-forward, honest.",
              8, 2, false, false, false, false, false, false, true, false, 0,
              AmpSpec { 20.0f, 0.82f, 14.0f, 0.06f, 0.10f, 45.0f, 0.10f, 25.0f, 18000.0f, 0.12f },
              AmpSpec { 18.0f, 0.85f, 14.0f, 0.05f, 0.08f, 45.0f, 0.08f, 20.0f, 18000.0f, 0.10f },
              -96.0f, -112.0f },
        };
        return models[juce::jlimit (0, numModels - 1, m)];
    }

    // the EQs' switch positions
    inline const std::array<float, 5>& hpf1066()     { static const std::array<float, 5> f { 0.0f, 45.0f, 70.0f, 160.0f, 360.0f }; return f; }   // 0: off
    inline const std::array<float, 4>& low1066()     { static const std::array<float, 4> f { 35.0f, 60.0f, 100.0f, 220.0f }; return f; }
    inline const std::array<float, 5>& mid1066()     { static const std::array<float, 5> f { 700.0f, 1200.0f, 2400.0f, 3600.0f, 7000.0f }; return f; }
    inline const std::array<float, 5>& low550()      { static const std::array<float, 5> f { 50.0f, 100.0f, 200.0f, 300.0f, 400.0f }; return f; }
    inline const std::array<float, 5>& mid550()      { static const std::array<float, 5> f { 400.0f, 800.0f, 1500.0f, 3000.0f, 5000.0f }; return f; }
    inline const std::array<float, 5>& high550()     { static const std::array<float, 5> f { 5000.0f, 7000.0f, 10000.0f, 12500.0f, 15000.0f }; return f; }
    /** The 550A's boost / cut, a switch: -12 -9 -6 -4 -2 0 +2 +4 +6 +9 +12 (index 0..10). */
    inline float step550 (int i) { static const float s[11] = { -12, -9, -6, -4, -2, 0, 2, 4, 6, 9, 12 }; return s[juce::jlimit (0, 10, i)]; }
    /** Proportional Q: broad at small settings, narrower the further it's pushed. */
    inline float q550 (float db) { return 0.55f + 0.09f * std::abs (db); }
    /** M67's roll-off (estimated after Shure's M267: 6 dB/oct at 150 Hz). */
    constexpr float m67LowCutHz = 150.0f;
}

class SidecarNode : public Node
{
public:
    enum Outs { mixL = 0, mixR, bus1, bus2, bus3, bus4, echo1, echo2, echo3, echo4, aux1, aux2, numOuts };

    struct Channel
    {
        std::atomic<float> gainDb { 0.0f };        // GAIN: how hard the preamp's driven (-20 .. +20)
        std::atomic<float> faderDb { 0.0f };       // the fader / mixing pot (-60 = off .. +10)
        std::atomic<float> pan { 0.0f };
        std::atomic<bool> mute { false }, solo { false };
        // Neve 1066
        std::atomic<int> hpf { 0 };                // 0 off, 1..4: 45 70 160 360 Hz
        std::atomic<float> highDb { 0.0f };        // 10 kHz shelf, +/-16
        std::atomic<int> midFreq { 2 };            // 0.7 1.2 2.4 3.6 7 kHz
        std::atomic<float> midDb { 0.0f };         // +/-16
        std::atomic<int> lowFreq { 1 };            // 35 60 100 220 Hz
        std::atomic<float> lowDb { 0.0f };         // shelf, +/-16
        // API 550A: steps (5 = 0 dB), frequency switches, shelf switches, the band-pass
        std::atomic<int> apiLow { 5 }, apiMid { 5 }, apiHigh { 5 };
        std::atomic<int> apiLowF { 1 }, apiMidF { 2 }, apiHighF { 2 };
        std::atomic<bool> apiLowShelf { false }, apiHighShelf { false }, apiFilter { false }, eqIn { true };
        // API sends and routing
        std::atomic<float> echoDb { -60.0f };
        std::atomic<int> echoBus { 0 };
        std::atomic<float> aux1Db { -60.0f }, aux2Db { -60.0f };
        std::atomic<int> buses { 0 };              // bit per bus 1-4
        std::atomic<bool> toMix { true };
        // Shure M67
        std::atomic<bool> lowCut { false };
        // meter
        std::atomic<float> peak { 0.0f };

        // audio thread
        sidecar::Amp::State amp;
        juce::IIRFilter f[4];                      // the EQ's bands (or the M67's roll-off)
        float hpS[3] {}, hp1In = 0.0f, hp1Out = 0.0f;   // the 1066's 18 dB/oct high-pass: a biquad and a one-pole
        juce::IIRFilter hp2;
        float cur = 0.0f, curL = 0.0f, curR = 0.0f, curEcho = 0.0f, curA1 = 0.0f, curA2 = 0.0f, curIn = 1.0f;
        std::array<float, 8> set {};               // what the EQ was last set to
        int setModel = -1;
    };

    struct Unit           // the Altecs' and Shures' masters (box A, box B), and the desks' main
    {
        std::atomic<float> masterDb { 0.0f };
        std::atomic<float> bassDb { 0.0f }, trebleDb { 0.0f };    // the Altec's (estimated: 100 Hz and 10 kHz shelves, +/-12)
        juce::IIRFilter bass, treble;
        float setBass = 99.0f, setTreble = 99.0f;
        float cur = 1.0f;
        sidecar::Amp::State amp;
    };

    explicit SidecarNode (int number) : number (number)
    {
        port.id = number <= 1 ? juce::String ("sidecar") : "sidecar" + juce::String (number);
        port.title = number <= 1 ? juce::String ("SIDECAR") : "SIDECAR " + juce::String (number);
        for (int i = 1; i <= sidecar::maxChannels; ++i) port.dests.add ("In " + juce::String (i));
        port.sources.addArray ({ "Mix L", "Mix R", "Bus 1", "Bus 2", "Bus 3", "Bus 4",
                                 "Echo 1", "Echo 2", "Echo 3", "Echo 4", "Aux 1", "Aux 2" });
    }

    const int number;
    std::atomic<int> model { sidecar::bcm10 };
    std::atomic<bool> monoOut { false };           // the pairs: both boxes summed (mono) or one a side
    std::array<Channel, sidecar::maxChannels> ch;
    std::array<Unit, 2> unit;                      // [0]: a desk's main (stereo), or box A; [1]: box B
    std::array<std::atomic<float>, 4> busDb {};    // API: the four bus masters
    std::atomic<float> outPeakL { 0.0f }, outPeakR { 0.0f };
    std::array<std::atomic<float>, 4> busPeak {};
    std::atomic<int> rev { 0 };                    // anything in a saved setting changed (for the window)

    static float takePeak (std::atomic<float>& p) noexcept { return p.exchange (0.0f, std::memory_order_relaxed); }
    int channels() const noexcept { return sidecar::info (model.load()).channels; }
    /** Which box a channel's in (the pairs: the first half is A). */
    int unitOf (int c) const noexcept { const auto& m = sidecar::info (model.load()); return m.units == 2 && c >= m.channels / 2 ? 1 : 0; }

    void prepare (double sampleRate, int maxBlock) override
    {
        sr = sampleRate;
        for (auto& b : bufs) b.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        lastModel = -1;
        humPhase = 0.0;
    }

    void process (const float* const* dests, float* const* sources, int n) noexcept override
    {
        using namespace sidecar;
        const int m = model.load (std::memory_order_relaxed);
        const auto& mi = info (m);
        if (m != lastModel) modelChanged (m);
        for (int o = 0; o < numOuts; ++o) juce::FloatVectorOperations::clear (sources[o], n);
        if ((int) bufs[0].size() < n) return;      // (prepare not run for this size: silence, never a reallocation here)

        bool anySolo = false;
        for (int c = 0; c < mi.channels; ++c) anySolo = anySolo || ch[(size_t) c].solo.load (std::memory_order_relaxed);
        auto& x = bufs[0];
        const float inv = 1.0f / (float) n;

        for (int c = 0; c < mi.channels; ++c)
        {
            auto& s = ch[(size_t) c];
            const float* in = dests[c];
            updateEq (s, m, c);
            const bool silent = s.mute.load (std::memory_order_relaxed) || (anySolo && ! s.solo.load (std::memory_order_relaxed));
            const float g = silent ? 0.0f : gainOf (s.faderDb.load (std::memory_order_relaxed));
            float tl = 1.0f, tr = 1.0f;
            if (mi.pan) panGains (s.pan.load (std::memory_order_relaxed), tl, tr);
            const float inG = juce::Decibels::decibelsToGain (s.gainDb.load (std::memory_order_relaxed));
            float pk = 0.0f;
            // the preamp (driven by GAIN), then the EQ
            for (int i = 0; i < n; ++i)
            {
                const float k = (float) i * inv;
                const float gi = s.curIn + (inG - s.curIn) * k;
                x[(size_t) i] = chAmp.process (in[i] * gi, s.amp);
            }
            s.curIn = inG;
            applyEq (s, m, c, x.data(), n);
            // the fader, then to the mix (pan, or a box's side), the buses and the sends
            const bool mixIn = ! mi.buses || s.toMix.load (std::memory_order_relaxed);
            const int u = unitOf (c);
            float* L = mi.units == 2 ? sources[u == 0 || monoOut.load (std::memory_order_relaxed) ? mixL : mixR] : sources[mixL];
            float* R = mi.units == 2 ? nullptr : sources[mixR];
            if (mi.units == 2)
            {
                tl = 1.0f; tr = 0.0f;
                // chained to mono, box B comes in through its own master as well as A's (as the boxes were
                // daisy-chained: B's output into A)
                if (u == 1 && monoOut.load (std::memory_order_relaxed)) tl = gainOf (unit[1].masterDb.load (std::memory_order_relaxed));
            }
            const float wantL = mixIn ? g * tl : 0.0f, wantR = mixIn ? g * tr : 0.0f;
            const int busBits = mi.buses ? s.buses.load (std::memory_order_relaxed) : 0;
            const float eG = mi.sends ? g * gainOf (s.echoDb.load (std::memory_order_relaxed)) : 0.0f;
            const float a1 = mi.sends ? g * gainOf (s.aux1Db.load (std::memory_order_relaxed)) : 0.0f;
            const float a2 = mi.sends ? g * gainOf (s.aux2Db.load (std::memory_order_relaxed)) : 0.0f;
            float* eOut = sources[echo1 + juce::jlimit (0, 3, s.echoBus.load (std::memory_order_relaxed))];
            for (int i = 0; i < n; ++i)
            {
                const float k = (float) i * inv;
                const float gl = s.curL + (wantL - s.curL) * k, gr = s.curR + (wantR - s.curR) * k, gf = s.cur + (g - s.cur) * k;
                const float v = x[(size_t) i];
                L[i] += v * gl;
                if (R != nullptr) R[i] += v * gr;
                const float post = v * gf;
                pk = juce::jmax (pk, std::abs (post));
                if (busBits != 0)
                    for (int b = 0; b < 4; ++b) if (busBits & (1 << b)) sources[bus1 + b][i] += post;
                if (mi.sends)
                {
                    eOut[i] += v * (s.curEcho + (eG - s.curEcho) * k);
                    sources[aux1][i] += v * (s.curA1 + (a1 - s.curA1) * k);
                    sources[aux2][i] += v * (s.curA2 + (a2 - s.curA2) * k);
                }
            }
            s.curL = wantL; s.curR = wantR; s.cur = g; s.curEcho = eG; s.curA1 = a1; s.curA2 = a2;
            raise (s.peak, pk);
        }

        // the masters: a desk's stereo main (and the 1604's bus masters), or each box's master,
        // tone and output amplifier; then the noise under it all
        if (mi.units == 2)
        {
            const bool mono = monoOut.load (std::memory_order_relaxed);
            for (int u = 0; u < 2; ++u)
            {
                auto& un = unit[(size_t) u];
                float* bus = sources[u == 0 || mono ? mixL : mixR];
                if (mono && u == 1) continue;                   // (mono: both boxes on one bus, through box A's master)
                updateTone (un, mi);
                const float g = gainOf (un.masterDb.load (std::memory_order_relaxed));
                if (mi.altecTone) { un.bass.processSamples (bus, n); un.treble.processSamples (bus, n); }
                for (int i = 0; i < n; ++i)
                {
                    const float gi = un.cur + (g - un.cur) * (float) i * inv;
                    bus[i] = mainAmp.process (bus[i] * gi, un.amp);
                }
                un.cur = g;
            }
            if (mono) juce::FloatVectorOperations::copy (sources[mixR], sources[mixL], n);
        }
        else
        {
            auto& un = unit[0];
            const float g = gainOf (un.masterDb.load (std::memory_order_relaxed));
            for (int i = 0; i < n; ++i)
            {
                const float gi = un.cur + (g - un.cur) * (float) i * inv;
                sources[mixL][i] = mainAmp.process (sources[mixL][i] * gi, mainState[0]);
                sources[mixR][i] = mainAmp.process (sources[mixR][i] * gi, mainState[1]);
            }
            un.cur = g;
            if (mi.buses)
                for (int b = 0; b < 4; ++b)
                {
                    const float g2 = gainOf (busDb[(size_t) b].load (std::memory_order_relaxed));
                    float pk = 0.0f;
                    for (int i = 0; i < n; ++i)
                    {
                        const float gi = busCur[(size_t) b] + (g2 - busCur[(size_t) b]) * (float) i * inv;
                        const float v = mainAmp.process (sources[bus1 + b][i] * gi, busState[(size_t) b]);
                        sources[bus1 + b][i] = v;
                        pk = juce::jmax (pk, std::abs (v));
                    }
                    busCur[(size_t) b] = g2;
                    raise (busPeak[(size_t) b], pk);
                }
        }

        // the noise floor: hiss (and, for the valves, mains hum) on the outputs
        const float hiss = std::pow (10.0f, mi.hissDbfs / 20.0f), hum = std::pow (10.0f, mi.humDbfs / 20.0f);   // (below JUCE's -100 dB floor)
        const double dPhase = juce::MathConstants<double>::twoPi * 50.0 / sr;
        for (int i = 0; i < n; ++i)
        {
            const float h = hum * (float) (std::sin (humPhase) + 0.35 * std::sin (3.0 * humPhase));
            humPhase += dPhase;
            if (humPhase > juce::MathConstants<double>::twoPi) humPhase -= juce::MathConstants<double>::twoPi;
            sources[mixL][i] += hiss * noise() + h;
            sources[mixR][i] += hiss * noise() + h;
        }
        float pl = 0.0f, pr = 0.0f;
        for (int i = 0; i < n; ++i) { pl = juce::jmax (pl, std::abs (sources[mixL][i])); pr = juce::jmax (pr, std::abs (sources[mixR][i])); }
        raise (outPeakL, pl);
        raise (outPeakR, pr);
    }

    // ---- for the window and the tests
    static float gainOf (float db) noexcept { return db <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain (db); }

private:
    double sr = 48000.0;
    std::array<std::vector<float>, 1> bufs;
    int lastModel = -1;
    sidecar::Amp chAmp, mainAmp;
    std::array<sidecar::Amp::State, 2> mainState {};
    std::array<sidecar::Amp::State, 4> busState {};
    std::array<float, 4> busCur { 1.0f, 1.0f, 1.0f, 1.0f };
    double humPhase = 0.0;
    juce::uint32 seed = 22222;

    float noise() noexcept { seed = seed * 1664525u + 1013904223u; return (float) (int) (seed >> 8) / 8388608.0f - 1.0f; }

    static void panGains (float pan, float& l, float& r) noexcept
    {
        const float a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        l = std::cos (a);                         // (constant power: -3 dB in the middle, as the desks' pan pots)
        r = std::sin (a);
    }

    static void raise (std::atomic<float>& p, float v) noexcept
    {
        auto old = p.load (std::memory_order_relaxed);
        while (v > old && ! p.compare_exchange_weak (old, v, std::memory_order_relaxed)) {}
    }

    void modelChanged (int m)
    {
        const auto& mi = sidecar::info (m);
        chAmp.set (mi.channelAmp, sr);
        mainAmp.set (mi.mainAmp, sr);
        for (auto& s : ch)
        {
            s.amp = {};
            for (auto& f : s.f) f.reset();
            s.hp2.reset();
            s.hp1In = s.hp1Out = 0.0f;
            s.setModel = -1;
        }
        for (auto& u : unit) { u.amp = {}; u.bass.reset(); u.treble.reset(); u.setBass = u.setTreble = 99.0f; }
        mainState = {};
        busState = {};
        lastModel = m;
    }

    // ---- the EQs (set when a control moves; run each block)
    void updateEq (Channel& s, int m, int c) noexcept
    {
        using namespace sidecar;
        const auto& mi = info (m);
        std::array<float, 8> want {};
        if (mi.eq1066)
            want = { (float) s.hpf.load(), s.highDb.load(), (float) s.midFreq.load(), s.midDb.load(), (float) s.lowFreq.load(), s.lowDb.load(), 0, 0 };
        else if (mi.eq550 && c < mi.eqChannels)
            want = { (float) s.apiLow.load(), (float) s.apiMid.load(), (float) s.apiHigh.load(), (float) s.apiLowF.load(),
                     (float) s.apiMidF.load(), (float) s.apiHighF.load(),
                     (float) ((s.apiLowShelf.load() ? 1 : 0) | (s.apiHighShelf.load() ? 2 : 0) | (s.apiFilter.load() ? 4 : 0)), s.eqIn.load() ? 1.0f : 0.0f };
        else if (mi.lowCut)
            want = { s.lowCut.load() ? 1.0f : 0.0f, 0, 0, 0, 0, 0, 0, 0 };
        if (s.setModel == m && want == s.set) return;
        s.set = want;
        s.setModel = m;
        const double r = sr;
        auto flat = juce::IIRCoefficients (1.0, 0.0, 0.0, 1.0, 0.0, 0.0);
        if (mi.eq1066)
        {
            const int h = (int) want[0];
            s.hp2.setCoefficients (h > 0 ? juce::IIRCoefficients::makeHighPass (r, hpf1066()[(size_t) h], 1.0) : flat);
            s.f[0].setCoefficients (juce::IIRCoefficients::makeHighShelf (r, 10000.0, 0.7, juce::Decibels::decibelsToGain (want[1])));
            s.f[1].setCoefficients (juce::IIRCoefficients::makePeakFilter (r, mid1066()[(size_t) juce::jlimit (0, 4, (int) want[2])], 0.9,
                                                                            juce::Decibels::decibelsToGain (want[3])));
            s.f[2].setCoefficients (juce::IIRCoefficients::makeLowShelf (r, low1066()[(size_t) juce::jlimit (0, 3, (int) want[4])], 0.7,
                                                                          juce::Decibels::decibelsToGain (want[5])));
            s.f[3].setCoefficients (flat);
        }
        else if (mi.eq550 && c < mi.eqChannels)
        {
            const bool in = want[7] > 0.5f;
            const int bits = (int) want[6];
            const float lo = step550 ((int) want[0]), mid = step550 ((int) want[1]), hi = step550 ((int) want[2]);
            const double lf = low550()[(size_t) juce::jlimit (0, 4, (int) want[3])], mf = mid550()[(size_t) juce::jlimit (0, 4, (int) want[4])],
                         hf = high550()[(size_t) juce::jlimit (0, 4, (int) want[5])];
            if (! in) { for (auto& f : s.f) f.setCoefficients (flat); s.hp2.setCoefficients (flat); return; }
            s.f[0].setCoefficients ((bits & 1) ? juce::IIRCoefficients::makeLowShelf (r, lf, 0.6, juce::Decibels::decibelsToGain (lo))
                                               : juce::IIRCoefficients::makePeakFilter (r, lf, q550 (lo), juce::Decibels::decibelsToGain (lo)));
            s.f[1].setCoefficients (juce::IIRCoefficients::makePeakFilter (r, mf, q550 (mid), juce::Decibels::decibelsToGain (mid)));
            s.f[2].setCoefficients ((bits & 2) ? juce::IIRCoefficients::makeHighShelf (r, hf, 0.6, juce::Decibels::decibelsToGain (hi))
                                               : juce::IIRCoefficients::makePeakFilter (r, hf, q550 (hi), juce::Decibels::decibelsToGain (hi)));
            // the band-pass: 50 Hz to 15 kHz
            s.f[3].setCoefficients ((bits & 4) ? juce::IIRCoefficients::makeLowPass (r, 15000.0, 0.7071) : flat);
            s.hp2.setCoefficients ((bits & 4) ? juce::IIRCoefficients::makeHighPass (r, 50.0, 0.7071) : flat);
        }
        else if (mi.lowCut)
        {
            // a 6 dB/octave roll-off: a first-order high-pass, as a biquad
            const double w = std::tan (juce::MathConstants<double>::pi * sidecar::m67LowCutHz / r);
            const double a0 = 1.0 + w;
            s.f[0].setCoefficients (want[0] > 0.5f ? juce::IIRCoefficients (1.0 / a0, -1.0 / a0, 0.0, 1.0, (w - 1.0) / a0, 0.0) : flat);
            for (int k = 1; k < 4; ++k) s.f[k].setCoefficients (flat);
            s.hp2.setCoefficients (flat);
        }
        else
        {
            for (auto& f : s.f) f.setCoefficients (flat);
            s.hp2.setCoefficients (flat);
        }
    }

    void applyEq (Channel& s, int m, int c, float* x, int n) noexcept
    {
        const auto& mi = sidecar::info (m);
        const bool any = mi.eq1066 || (mi.eq550 && c < mi.eqChannels) || mi.lowCut;
        if (! any) return;
        if (mi.eq1066 && s.set[0] > 0.5f)
        {
            // the 1066's high-pass is 18 dB/octave: the 12 dB biquad and a one-pole
            const float a = (float) std::exp (-juce::MathConstants<double>::twoPi * sidecar::hpf1066()[(size_t) (int) s.set[0]] / sr);
            for (int i = 0; i < n; ++i) { const float y = a * (s.hp1Out + x[i] - s.hp1In); s.hp1In = x[i]; s.hp1Out = y; x[i] = y; }
        }
        s.hp2.processSamples (x, n);
        for (auto& f : s.f) f.processSamples (x, n);
    }

    void updateTone (Unit& u, const sidecar::ModelInfo& mi) noexcept
    {
        if (! mi.altecTone) return;
        const float b = u.bassDb.load (std::memory_order_relaxed), t = u.trebleDb.load (std::memory_order_relaxed);
        if (b != u.setBass)  { u.bass.setCoefficients (juce::IIRCoefficients::makeLowShelf (sr, 100.0, 0.6, juce::Decibels::decibelsToGain (b))); u.setBass = b; }
        if (t != u.setTreble) { u.treble.setCoefficients (juce::IIRCoefficients::makeHighShelf (sr, 10000.0, 0.6, juce::Decibels::decibelsToGain (t))); u.setTreble = t; }
    }
};

// ---- saving: everything that's set, by name, so a sidecar comes back as it was
inline std::unique_ptr<juce::XmlElement> sidecarToXml (const SidecarNode& s)
{
    auto x = std::make_unique<juce::XmlElement> ("SIDECAR");
    x->setAttribute ("id", s.port.id);
    x->setAttribute ("model", s.model.load());
    x->setAttribute ("mono", s.monoOut.load());
    for (int u = 0; u < 2; ++u)
    {
        auto* e = x->createNewChildElement ("UNIT");
        e->setAttribute ("master", (double) s.unit[(size_t) u].masterDb.load());
        e->setAttribute ("bass", (double) s.unit[(size_t) u].bassDb.load());
        e->setAttribute ("treble", (double) s.unit[(size_t) u].trebleDb.load());
    }
    for (int b = 0; b < 4; ++b) x->setAttribute ("bus" + juce::String (b + 1), (double) s.busDb[(size_t) b].load());
    for (int c = 0; c < sidecar::maxChannels; ++c)
    {
        const auto& h = s.ch[(size_t) c];
        auto* e = x->createNewChildElement ("CH");
        e->setAttribute ("gain", (double) h.gainDb.load());
        e->setAttribute ("fader", (double) h.faderDb.load());
        e->setAttribute ("pan", (double) h.pan.load());
        e->setAttribute ("mute", h.mute.load());
        e->setAttribute ("solo", h.solo.load());
        e->setAttribute ("hpf", h.hpf.load());
        e->setAttribute ("high", (double) h.highDb.load());
        e->setAttribute ("midF", h.midFreq.load());
        e->setAttribute ("mid", (double) h.midDb.load());
        e->setAttribute ("lowF", h.lowFreq.load());
        e->setAttribute ("low", (double) h.lowDb.load());
        e->setAttribute ("aLo", h.apiLow.load()); e->setAttribute ("aMid", h.apiMid.load()); e->setAttribute ("aHi", h.apiHigh.load());
        e->setAttribute ("aLoF", h.apiLowF.load()); e->setAttribute ("aMidF", h.apiMidF.load()); e->setAttribute ("aHiF", h.apiHighF.load());
        e->setAttribute ("aLoShelf", h.apiLowShelf.load()); e->setAttribute ("aHiShelf", h.apiHighShelf.load());
        e->setAttribute ("aFilter", h.apiFilter.load()); e->setAttribute ("eqIn", h.eqIn.load());
        e->setAttribute ("echo", (double) h.echoDb.load()); e->setAttribute ("echoBus", h.echoBus.load());
        e->setAttribute ("aux1", (double) h.aux1Db.load()); e->setAttribute ("aux2", (double) h.aux2Db.load());
        e->setAttribute ("buses", h.buses.load()); e->setAttribute ("toMix", h.toMix.load());
        e->setAttribute ("lowCut", h.lowCut.load());
    }
    return x;
}

inline void sidecarFromXml (SidecarNode& s, const juce::XmlElement& x)
{
    s.model = juce::jlimit (0, (int) sidecar::numModels - 1, x.getIntAttribute ("model", sidecar::bcm10));
    s.monoOut = x.getBoolAttribute ("mono", false);
    int u = 0;
    for (auto* e : x.getChildWithTagNameIterator ("UNIT"))
    {
        if (u > 1) break;
        s.unit[(size_t) u].masterDb = (float) e->getDoubleAttribute ("master", 0.0);
        s.unit[(size_t) u].bassDb = (float) juce::jlimit (-12.0, 12.0, e->getDoubleAttribute ("bass", 0.0));
        s.unit[(size_t) u].trebleDb = (float) juce::jlimit (-12.0, 12.0, e->getDoubleAttribute ("treble", 0.0));
        ++u;
    }
    for (int b = 0; b < 4; ++b) s.busDb[(size_t) b] = (float) x.getDoubleAttribute ("bus" + juce::String (b + 1), 0.0);
    int c = 0;
    for (auto* e : x.getChildWithTagNameIterator ("CH"))
    {
        if (c >= sidecar::maxChannels) break;
        auto& h = s.ch[(size_t) c++];
        h.gainDb = (float) juce::jlimit (-20.0, 20.0, e->getDoubleAttribute ("gain", 0.0));
        h.faderDb = (float) juce::jlimit (-60.0, 10.0, e->getDoubleAttribute ("fader", 0.0));
        h.pan = (float) juce::jlimit (-1.0, 1.0, e->getDoubleAttribute ("pan", 0.0));
        h.mute = e->getBoolAttribute ("mute"); h.solo = e->getBoolAttribute ("solo");
        h.hpf = juce::jlimit (0, 4, e->getIntAttribute ("hpf", 0));
        h.highDb = (float) juce::jlimit (-16.0, 16.0, e->getDoubleAttribute ("high", 0.0));
        h.midFreq = juce::jlimit (0, 4, e->getIntAttribute ("midF", 2));
        h.midDb = (float) juce::jlimit (-16.0, 16.0, e->getDoubleAttribute ("mid", 0.0));
        h.lowFreq = juce::jlimit (0, 3, e->getIntAttribute ("lowF", 1));
        h.lowDb = (float) juce::jlimit (-16.0, 16.0, e->getDoubleAttribute ("low", 0.0));
        h.apiLow = juce::jlimit (0, 10, e->getIntAttribute ("aLo", 5)); h.apiMid = juce::jlimit (0, 10, e->getIntAttribute ("aMid", 5));
        h.apiHigh = juce::jlimit (0, 10, e->getIntAttribute ("aHi", 5));
        h.apiLowF = juce::jlimit (0, 4, e->getIntAttribute ("aLoF", 1)); h.apiMidF = juce::jlimit (0, 4, e->getIntAttribute ("aMidF", 2));
        h.apiHighF = juce::jlimit (0, 4, e->getIntAttribute ("aHiF", 2));
        h.apiLowShelf = e->getBoolAttribute ("aLoShelf"); h.apiHighShelf = e->getBoolAttribute ("aHiShelf");
        h.apiFilter = e->getBoolAttribute ("aFilter"); h.eqIn = e->getBoolAttribute ("eqIn", true);
        h.echoDb = (float) juce::jlimit (-60.0, 10.0, e->getDoubleAttribute ("echo", -60.0));
        h.echoBus = juce::jlimit (0, 3, e->getIntAttribute ("echoBus", 0));
        h.aux1Db = (float) juce::jlimit (-60.0, 10.0, e->getDoubleAttribute ("aux1", -60.0));
        h.aux2Db = (float) juce::jlimit (-60.0, 10.0, e->getDoubleAttribute ("aux2", -60.0));
        h.buses = juce::jlimit (0, 15, e->getIntAttribute ("buses", 0));
        h.toMix = e->getBoolAttribute ("toMix", true);
        h.lowCut = e->getBoolAttribute ("lowCut");
    }
    ++s.rev;
}

} // namespace melville
