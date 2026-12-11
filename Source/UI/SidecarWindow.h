#pragma once

// The SIDECAR's window: the model it is (Neve BCM10, API 1604, a pair of Altec 1567As, a pair of
// Shure M67s), drawn as that unit's own faceplate with its own controls. Its jacks are on
// MELVILLE's PATCHBAY (SIDECAR In 1-16; Mix L R, Bus 1-4, Echo 1-4, Aux 1-2).

#include <juce_gui_basics/juce_gui_basics.h>
#include "MelvilleLookAndFeel.h"
#include "../../Shared/PartHeader.h"
#include "../Core/Hub.h"
#include "../Hosted/MelvilleHosted.h"

namespace melville
{

namespace sidecarui
{
    enum class Style { neve, api, altec, shure };

    /** A knob of the unit's own kind. ring: the outer ring of a concentric pair (the frequency
        switch round a gain knob), which only takes the mouse outside the inner knob. */
    struct Knob : juce::Slider
    {
        Style style = Style::neve;
        juce::Colour cap { 0xff9a9a96 };
        bool ring = false, centreDetent = false;
        std::function<juce::String (double)> label;     // its tooltip's reading
        Knob() : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox)
        {
            setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            setMouseDragSensitivity (180);
            setVelocityBasedMode (false);
            setPopupDisplayEnabled (true, true, nullptr);
        }
        juce::String getTextFromValue (double v) override { return label ? label (v) : juce::Slider::getTextFromValue (v); }
        bool hitTest (int x, int y) override
        {
            const auto c = getLocalBounds().getCentre().toFloat();
            const float d = c.getDistanceFrom ({ (float) x, (float) y });
            const float r = (float) juce::jmin (getWidth(), getHeight()) * 0.5f;
            return ring ? d <= r && d > r * 0.58f : d <= r;
        }
        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat().reduced (1.5f);
            const float side = juce::jmin (b.getWidth(), b.getHeight());
            b = b.withSizeKeepingCentre (side, side);
            const auto c = b.getCentre();
            const double norm = valueToProportionOfLength (getValue());
            const auto rp = getRotaryParameters();
            const float a = rp.startAngleRadians + (float) norm * (rp.endAngleRadians - rp.startAngleRadians);
            auto pointer = [&] (float r0, float r1, juce::Colour col, float w)
            {
                g.setColour (col);
                g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * r1, c.y - std::cos (a) * r1, w);
            };
            const float r = side * 0.5f;
            if (ring)
            {
                // a frequency ring: a flat collar with a pointer tab
                g.setColour (style == Style::api ? juce::Colour (0xff6c6f73) : juce::Colour (0xff8c8f8f));
                g.fillEllipse (b);
                g.setColour (juce::Colours::black.withAlpha (0.45f));
                g.drawEllipse (b, 1.0f);
                pointer (r * 0.62f, r * 0.98f, style == Style::api ? juce::Colour (0xff86c5ff) : juce::Colours::white, 2.2f);
                return;
            }
            switch (style)
            {
                case Style::neve:
                {
                    // a Marconi-style knob: a grey skirted body with a coloured cap
                    g.setColour (juce::Colour (0xff2a2b2c)); g.fillEllipse (b);
                    g.setColour (juce::Colour (0xff4a4c4e)); g.fillEllipse (b.reduced (r * 0.08f));
                    g.setColour (cap); g.fillEllipse (b.reduced (r * 0.34f));
                    g.setColour (juce::Colours::white.withAlpha (0.25f)); g.drawEllipse (b.reduced (r * 0.34f), 1.0f);
                    pointer (r * 0.12f, r * 0.9f, juce::Colours::white, 2.0f);
                    break;
                }
                case Style::api:
                {
                    g.setColour (juce::Colour (0xff101112)); g.fillEllipse (b);
                    g.setColour (cap.isTransparent() ? juce::Colour (0xff1c1d1f) : cap); g.fillEllipse (b.reduced (r * 0.1f));
                    pointer (r * 0.15f, r * 0.85f, juce::Colours::white, 2.0f);
                    break;
                }
                case Style::altec:
                {
                    // a black bakelite pointer knob on a fluted skirt
                    g.setColour (juce::Colour (0xff151515)); g.fillEllipse (b);
                    for (int k = 0; k < 24; ++k)
                    {
                        const float t = juce::MathConstants<float>::twoPi * (float) k / 24.0f;
                        g.setColour (juce::Colour (0xff2b2b2b));
                        g.drawLine (c.x + std::sin (t) * r * 0.78f, c.y - std::cos (t) * r * 0.78f, c.x + std::sin (t) * r * 0.97f, c.y - std::cos (t) * r * 0.97f, 1.2f);
                    }
                    g.setColour (juce::Colour (0xff222222)); g.fillEllipse (b.reduced (r * 0.3f));
                    g.setColour (juce::Colours::white.withAlpha (0.12f)); g.drawEllipse (b.reduced (r * 0.3f), 1.0f);
                    pointer (r * 0.0f, r * 0.95f, juce::Colour (0xfff2efe4), 2.6f);
                    break;
                }
                case Style::shure:
                {
                    g.setColour (juce::Colour (0xffb9bcbf)); g.fillEllipse (b);                     // the silver skirt
                    g.setColour (juce::Colour (0xff7a7d80)); g.drawEllipse (b, 1.0f);
                    g.setColour (juce::Colour (0xff141414)); g.fillEllipse (b.reduced (r * 0.28f));
                    pointer (r * 0.3f, r * 0.98f, juce::Colours::black, 2.0f);
                    pointer (r * 0.3f, r * 0.7f, juce::Colours::white, 1.6f);
                    break;
                }
            }
        }
    };

    /** A fader: a short slide fader with the unit's cap. */
    struct Fader : juce::Slider
    {
        Style style = Style::neve;
        Fader() : juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox)
        {
            setPopupDisplayEnabled (true, true, nullptr);
            setRange (-60.0, 10.0, 0.1);
            setSkewFactorFromMidPoint (-10.0);
            setDoubleClickReturnValue (true, 0.0);
            textFromValueFunction = [] (double v) { return v <= -60.0 ? juce::String ("off") : juce::String (v, 1) + " dB"; };
        }
        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            const float slot = b.getCentreX();
            const float top = 10.0f, bottom = b.getHeight() - 10.0f;
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.fillRoundedRectangle (slot - 2.0f, top, 4.0f, bottom - top, 2.0f);
            // the scale's marks
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            for (double db : { 10.0, 0.0, -10.0, -20.0, -30.0, -40.0, -60.0 })
            {
                const float y = bottom - (float) valueToProportionOfLength (db) * (bottom - top);
                g.drawHorizontalLine ((int) y, slot - 11.0f, slot - 5.0f);
                g.drawHorizontalLine ((int) y, slot + 5.0f, slot + 11.0f);
            }
            const float y = bottom - (float) valueToProportionOfLength (getValue()) * (bottom - top);
            auto capR = juce::Rectangle<float> (juce::jmin (26.0f, b.getWidth() - 4.0f), 18.0f).withCentre ({ slot, y });
            const auto body = style == Style::api ? juce::Colour (0xff1a1a1a) : juce::Colour (0xff3b3d40);
            g.setColour (body); g.fillRoundedRectangle (capR, 2.0f);
            g.setColour (style == Style::api ? juce::Colour (0xffe8e2d0) : juce::Colours::white);
            g.drawHorizontalLine ((int) y, capR.getX() + 2.0f, capR.getRight() - 2.0f);
        }
    };

    /** A push button or a lever switch, lit when on. */
    struct Switch : juce::Button
    {
        Style style = Style::neve;
        juce::Colour lamp { 0xffe8c24a };
        bool lever = false;
        explicit Switch (const juce::String& t) : juce::Button (t) { setClickingTogglesState (true); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto b = getLocalBounds().toFloat().reduced (1.0f);
            const bool on = getToggleState();
            if (lever)
            {
                // a bat-handle toggle (the M67's roll-off)
                g.setColour (juce::Colour (0xff9da1a5)); g.fillEllipse (b.withSizeKeepingCentre (12.0f, 12.0f).withY (b.getCentreY() - 6.0f));
                g.setColour (juce::Colour (0xffd7dadd));
                const float x = b.getCentreX(), y = b.getCentreY();
                g.drawLine (x, y, x, on ? y + b.getHeight() * 0.42f : y - b.getHeight() * 0.42f, 4.0f);
                return;
            }
            g.setColour (on ? lamp : (style == Style::api ? juce::Colour (0xff2b2d30) : juce::Colour (0xff3a3c3f)).brighter (over ? 0.15f : 0.0f));
            g.fillRoundedRectangle (b, 2.5f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawRoundedRectangle (b, 2.5f, 1.0f);
            g.setColour (on ? juce::Colours::black : juce::Colour (0xffd8d4c8));
            g.setFont (juce::Font (juce::FontOptions (juce::jmin (11.0f, b.getHeight() * 0.7f), juce::Font::bold)));
            g.drawFittedText (getButtonText(), b.toNearestInt(), juce::Justification::centred, 1, 0.6f);
        }
    };

    /** A VU meter: a cream face and a needle with the VU's own 300 ms movement. */
    struct Vu : juce::Component
    {
        juce::String label;
        float vu = -20.0f;           // where the needle is (VU)
        void push (float peak, float dt)
        {
            const float target = peak > 1.0e-6f ? 20.0f * std::log10 (peak * 0.7071f) + 18.0f : -25.0f;
            vu += (target - vu) * (1.0f - std::exp (-dt / 0.065f));
            repaint();
        }
        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            g.setColour (juce::Colour (0xff1b1b1b)); g.fillRoundedRectangle (b, 4.0f);
            auto face = b.reduced (4.0f);
            g.setColour (juce::Colour (0xffeee3be)); g.fillRoundedRectangle (face, 3.0f);
            const auto c = juce::Point<float> (face.getCentreX(), face.getBottom() - face.getHeight() * 0.08f);
            const float rad = juce::jmin (face.getWidth() * 0.47f, face.getHeight() * 0.82f);
            auto at = [&] (float v, float k)
            {
                float p = (juce::jlimit (-20.0f, 3.0f, v) + 20.0f) / 23.0f;
                p = p * p * 0.7f + p * 0.3f;
                const float ang = -0.8f + 1.6f * p;
                return juce::Point<float> (c.x + std::sin (ang) * rad * k, c.y - std::cos (ang) * rad * k);
            };
            for (float v : { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f })
            {
                g.setColour (v > 0.0f ? juce::Colour (0xffc0281c) : juce::Colours::black);
                g.drawLine (juce::Line<float> (at (v, 0.84f), at (v, 0.95f)), 1.2f);
            }
            g.setColour (juce::Colours::black);
            g.setFont (juce::Font (juce::FontOptions (juce::jmax (8.0f, rad * 0.22f), juce::Font::bold)));
            g.drawText ("VU", juce::Rectangle<float> (60.0f, 20.0f).withCentre ({ c.x, c.y - rad * 0.42f }), juce::Justification::centred);
            if (label.isNotEmpty())
            {
                g.setFont (juce::Font (juce::FontOptions (juce::jmax (7.0f, rad * 0.15f))));
                g.drawText (label, juce::Rectangle<float> (80.0f, 14.0f).withCentre ({ c.x, c.y - rad * 0.18f }), juce::Justification::centred);
            }
            g.setColour (juce::Colour (0xff111111));
            g.drawLine (juce::Line<float> (c, at (vu, 0.98f)), 1.4f);
        }
    };
}

//==============================================================================
class SidecarPanel : public juce::Component, private juce::Timer
{
public:
    SidecarPanel (Hub& h, int number) : sc (h.getSidecar (number))
    {
        for (int m = 0; m < sidecar::numModels; ++m) modelBox.addItem (sidecar::info (m).name, m + 1);
        modelBox.setTooltip ("Which sidecar this is: each is a real one, with its own channels, controls and sound");
        modelBox.onChange = [this] { sc.model = modelBox.getSelectedId() - 1; ++sc.rev; rebuild(); };
        addAndMakeVisible (modelBox);
        monoBox.addItem ("One box each side", 1);
        monoBox.addItem ("Both boxes in mono", 2);
        monoBox.setTooltip ("The pair: box A on Mix L and box B on Mix R, or chained to mono (B into A, on both)");
        monoBox.onChange = [this] { sc.monoOut = monoBox.getSelectedId() == 2; ++sc.rev; };
        addChildComponent (monoBox);
        rebuild();
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        const auto accent = Colours::forPart ("sidecar");
        const auto& mi = sidecar::info (model);
        g.fillAll (juce::Colour (0xff121314));
        {
            static auto courierBold = juce::Typeface::createSystemTypefaceFor (BinaryData::CourierPrimeBold_ttf, BinaryData::CourierPrimeBold_ttfSize);
            static auto roboto = juce::Typeface::createSystemTypefaceFor (BinaryData::RobotoRegular_ttf, BinaryData::RobotoRegular_ttfSize);
            partui::drawBar (g, headerArea, accent);
            partui::drawWordmark (g, headerArea.reduced (18, 0).removeFromLeft (210), sc.port.title, "THE SECOND DESK",
                                  accent, juce::Font (juce::FontOptions (courierBold).withHeight (30.0f)));
            auto st = headerArea.withTrimmedBottom (2).withTrimmedLeft (14 + 220).withRight (modelBox.getX() - 16);
            st = st.withSizeKeepingCentre (st.getWidth(), 40);
            g.setFont (juce::Font (juce::FontOptions (courierBold).withHeight (13.0f)));
            g.setColour (accent);
            g.drawText (juce::String (mi.name) + "  -  " + juce::String (mi.channels) + " channels  -  " + mi.maker,
                        st.withHeight (st.getHeight() / 2).translated (0, 4), juce::Justification::centredLeft, true);
            g.setFont (juce::Font (juce::FontOptions (roboto).withHeight (12.0f)));
            g.setColour (juce::Colour (partui::dimColour()));
            g.drawText ("Its jacks are on MELVILLE's PATCHBAY: " + sc.port.title + " In 1-" + juce::String (mi.channels)
                            + (mi.buses ? ", Mix L R, Bus 1-4, Echo 1-4, Aux 1-2" : ", Mix L R"),
                        st.withTrimmedTop (st.getHeight() / 2).translated (0, -2), juce::Justification::centredLeft, true);
        }
        switch (model)
        {
            case sidecar::bcm10:     paintNeve (g); break;
            case sidecar::api1604:   paintApi (g); break;
            case sidecar::altec1567: paintAltec (g); break;
            case sidecar::shureM67:  paintShure (g); break;
            default: break;
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (partui::headerHeight);
        auto keys = headerArea.withTrimmedBottom (2).reduced (14, 0);
        modelBox.setBounds (keys.removeFromRight (230).withSizeKeepingCentre (230, 26));
        keys.removeFromRight (10);
        monoBox.setBounds (keys.removeFromRight (190).withSizeKeepingCentre (190, 26));
        body = r.reduced (12);
        layout();
    }

    /** Everything back from the node (a session loaded). */
    void refresh()
    {
        if (sc.model.load() != model) { rebuild(); return; }
        for (auto& f : pulls) f();
        modelBox.setSelectedId (model + 1, juce::dontSendNotification);
        monoBox.setSelectedId (sc.monoOut.load() ? 2 : 1, juce::dontSendNotification);
    }

private:
    using Style = sidecarui::Style;
    using Knob = sidecarui::Knob;
    using Fader = sidecarui::Fader;
    using Switch = sidecarui::Switch;
    using Vu = sidecarui::Vu;

    SidecarNode& sc;
    int model = -1, seenRev = -1;
    juce::ComboBox modelBox, monoBox;
    juce::Rectangle<int> headerArea, body, masterArea;
    std::vector<juce::Rectangle<int>> strips, units;

    // the controls of the model showing, and how each reads its value back from the node
    juce::OwnedArray<juce::Component> controls;
    std::vector<std::function<void()>> pulls;
    juce::OwnedArray<Vu> vus;
    std::vector<std::function<float()>> vuPeaks;
    std::vector<float> stripPeak;
    // where each control goes, per strip (its own layout is done by each model's place function)
    struct StripCtl { std::vector<juce::Component*> items; };
    std::vector<StripCtl> stripCtl;
    std::vector<juce::Component*> masterCtl;

    // ---- making controls, bound to the node's values
    Knob* knob (Style st, juce::Colour cap, std::atomic<float>& v, double lo, double hi, double step, double dflt, const juce::String& tip,
                std::function<juce::String (double)> lbl = {})
    {
        auto* k = new Knob();
        k->style = st; k->cap = cap;
        k->setRange (lo, hi, step);
        k->setDoubleClickReturnValue (true, dflt);
        k->setValue (v.load(), juce::dontSendNotification);
        k->onValueChange = [k, &v] { v = (float) k->getValue(); };
        k->setTooltip (tip);
        k->label = lbl ? lbl : [] (double x) { return juce::String (x, 1) + " dB"; };
        pulls.push_back ([k, &v] { k->setValue (v.load(), juce::dontSendNotification); });
        controls.add (k);
        addAndMakeVisible (k);
        return k;
    }
    Knob* knobInt (Style st, juce::Colour cap, std::atomic<int>& v, int lo, int hi, int dflt, const juce::String& tip, std::function<juce::String (double)> lbl, bool ring = false)
    {
        auto* k = new Knob();
        k->style = st; k->cap = cap; k->ring = ring;
        k->setRange (lo, hi, 1.0);
        k->setDoubleClickReturnValue (true, dflt);
        k->setValue (v.load(), juce::dontSendNotification);
        k->onValueChange = [k, &v] { v = (int) k->getValue(); };
        k->setTooltip (tip);
        k->label = std::move (lbl);
        pulls.push_back ([k, &v] { k->setValue (v.load(), juce::dontSendNotification); });
        controls.add (k);
        addAndMakeVisible (k);
        return k;
    }
    Fader* fader (Style st, std::atomic<float>& v, const juce::String& tip)
    {
        auto* f = new Fader();
        f->style = st;
        f->setValue (v.load(), juce::dontSendNotification);
        f->onValueChange = [f, &v] { v = (float) f->getValue(); };
        f->setTooltip (tip);
        pulls.push_back ([f, &v] { f->setValue (v.load(), juce::dontSendNotification); });
        controls.add (f);
        addAndMakeVisible (f);
        return f;
    }
    Switch* toggle (Style st, const juce::String& text, std::atomic<bool>& v, juce::Colour lamp, const juce::String& tip, bool lever = false)
    {
        auto* b = new Switch (text);
        b->style = st; b->lamp = lamp; b->lever = lever;
        b->setToggleState (v.load(), juce::dontSendNotification);
        b->onClick = [b, &v] { v = b->getToggleState(); };
        b->setTooltip (tip);
        pulls.push_back ([b, &v] { b->setToggleState (v.load(), juce::dontSendNotification); });
        controls.add (b);
        addAndMakeVisible (b);
        return b;
    }
    Switch* bitToggle (Style st, const juce::String& text, std::atomic<int>& bits, int bit, juce::Colour lamp, const juce::String& tip)
    {
        auto* b = new Switch (text);
        b->style = st; b->lamp = lamp;
        b->setToggleState ((bits.load() >> bit) & 1, juce::dontSendNotification);
        b->onClick = [b, &bits, bit] { const int v = bits.load(); bits = b->getToggleState() ? (v | (1 << bit)) : (v & ~(1 << bit)); };
        b->setTooltip (tip);
        pulls.push_back ([b, &bits, bit] { b->setToggleState ((bits.load() >> bit) & 1, juce::dontSendNotification); });
        controls.add (b);
        addAndMakeVisible (b);
        return b;
    }
    Vu* vu (const juce::String& label, std::function<float()> peak)
    {
        auto* v = vus.add (new Vu());
        v->label = label;
        addAndMakeVisible (v);
        vuPeaks.push_back (std::move (peak));
        return v;
    }

    static juce::String hz (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 || std::fmod (f, 1000.0) == 0.0 ? 0 : 1) + " kHz" : juce::String ((int) f) + " Hz"; }

    // ---- building a model's controls
    void rebuild()
    {
        model = sc.model.load();
        pulls.clear();
        vuPeaks.clear();
        stripCtl.clear();
        masterCtl.clear();
        controls.clear();
        vus.clear();
        const auto& mi = sidecar::info (model);
        modelBox.setSelectedId (model + 1, juce::dontSendNotification);
        monoBox.setVisible (mi.units == 2);
        monoBox.setSelectedId (sc.monoOut.load() ? 2 : 1, juce::dontSendNotification);
        stripPeak.assign ((size_t) mi.channels, 0.0f);
        stripCtl.resize ((size_t) mi.channels);

        for (int c = 0; c < mi.channels; ++c)
        {
            auto& s = sc.ch[(size_t) c];
            auto& items = stripCtl[(size_t) c].items;
            const juce::String n = juce::String (c + 1);
            if (model == sidecar::bcm10)
            {
                const auto grey = juce::Colour (0xff8d9196), red = juce::Colour (0xffb8322a), blue = juce::Colour (0xff3d6fb0);
                items.push_back (knob (Style::neve, red, s.gainDb, -20.0, 20.0, 5.0, 0.0, "Channel " + n + ": GAIN - how hard the 1066's preamp is driven (5 dB steps)"));
                items.push_back (knobInt (Style::neve, grey, s.hpf, 0, 4, 0, "Channel " + n + ": the 18 dB/octave high-pass",
                                          [] (double v) { return v < 0.5 ? juce::String ("off") : hz (sidecar::hpf1066()[(size_t) (int) v]); }));
                items.push_back (knob (Style::neve, blue, s.highDb, -16.0, 16.0, 0.5, 0.0, "Channel " + n + ": the 10 kHz shelf"));
                items.push_back (knobInt (Style::neve, grey, s.midFreq, 0, 4, 2, "Channel " + n + ": the mid's frequency",
                                          [] (double v) { return hz (sidecar::mid1066()[(size_t) (int) v]); }, true));
                items.push_back (knob (Style::neve, red, s.midDb, -16.0, 16.0, 0.5, 0.0, "Channel " + n + ": the mid's boost / cut"));
                items.push_back (knobInt (Style::neve, grey, s.lowFreq, 0, 3, 1, "Channel " + n + ": the low shelf's frequency",
                                          [] (double v) { return hz (sidecar::low1066()[(size_t) (int) v]); }, true));
                items.push_back (knob (Style::neve, grey, s.lowDb, -16.0, 16.0, 0.5, 0.0, "Channel " + n + ": the low shelf's boost / cut"));
                items.push_back (knob (Style::neve, grey, s.pan, -1.0, 1.0, 0.01, 0.0, "Channel " + n + ": pan",
                                       [] (double v) { return std::abs (v) < 0.01 ? juce::String ("C") : (v < 0 ? "L" : "R") + juce::String ((int) std::round (std::abs (v) * 100)); }));
                items.push_back (toggle (Style::neve, "CUT", s.mute, juce::Colour (0xffd8402e), "Channel " + n + ": cut"));
                items.push_back (toggle (Style::neve, "PFL", s.solo, juce::Colour (0xffe8c24a), "Channel " + n + ": solo"));
                items.push_back (fader (Style::neve, s.faderDb, "Channel " + n + ": fader"));
            }
            else if (model == sidecar::api1604)
            {
                const auto blue = juce::Colour (0xff2c5f9e);
                items.push_back (knob (Style::api, juce::Colour (0xffa8261e), s.gainDb, -20.0, 20.0, 1.0, 0.0, "Channel " + n + ": GAIN - how hard the preamp's driven"));
                if (c < mi.eqChannels)
                {
                    auto stepLbl = [] (double v) { const float d = sidecar::step550 ((int) v); return (d > 0 ? "+" : "") + juce::String ((int) d) + " dB"; };
                    items.push_back (knobInt (Style::api, {}, s.apiHighF, 0, 4, 2, "Channel " + n + ": 550A high band's frequency",
                                              [] (double v) { return hz (sidecar::high550()[(size_t) (int) v]); }, true));
                    items.push_back (knobInt (Style::api, blue, s.apiHigh, 0, 10, 5, "Channel " + n + ": 550A high band (2, 4, 6, 9, 12 dB steps)", stepLbl));
                    items.push_back (knobInt (Style::api, {}, s.apiMidF, 0, 4, 2, "Channel " + n + ": 550A mid band's frequency",
                                              [] (double v) { return hz (sidecar::mid550()[(size_t) (int) v]); }, true));
                    items.push_back (knobInt (Style::api, blue, s.apiMid, 0, 10, 5, "Channel " + n + ": 550A mid band", stepLbl));
                    items.push_back (knobInt (Style::api, {}, s.apiLowF, 0, 4, 1, "Channel " + n + ": 550A low band's frequency",
                                              [] (double v) { return hz (sidecar::low550()[(size_t) (int) v]); }, true));
                    items.push_back (knobInt (Style::api, blue, s.apiLow, 0, 10, 5, "Channel " + n + ": 550A low band", stepLbl));
                    items.push_back (toggle (Style::api, "SH", s.apiHighShelf, juce::Colour (0xff86c5ff), "Channel " + n + ": the high band as a shelf"));
                    items.push_back (toggle (Style::api, "SH", s.apiLowShelf, juce::Colour (0xff86c5ff), "Channel " + n + ": the low band as a shelf"));
                    items.push_back (toggle (Style::api, "FLT", s.apiFilter, juce::Colour (0xff86c5ff), "Channel " + n + ": the 50 Hz - 15 kHz band-pass"));
                    items.push_back (toggle (Style::api, "EQ", s.eqIn, juce::Colour (0xff6ee08a), "Channel " + n + ": the 550A in"));
                }
                items.push_back (knob (Style::api, {}, s.echoDb, -60.0, 10.0, 0.5, -60.0, "Channel " + n + ": the echo send (post-fader)",
                                       [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
                items.push_back (knobInt (Style::api, {}, s.echoBus, 0, 3, 0, "Channel " + n + ": which echo bus the send goes to",
                                          [] (double v) { return "ECHO " + juce::String ((int) v + 1); }));
                items.push_back (knob (Style::api, {}, s.aux1Db, -60.0, 10.0, 0.5, -60.0, "Channel " + n + ": aux 1",
                                       [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
                items.push_back (knob (Style::api, {}, s.aux2Db, -60.0, 10.0, 0.5, -60.0, "Channel " + n + ": aux 2",
                                       [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
                for (int b = 0; b < 4; ++b)
                    items.push_back (bitToggle (Style::api, juce::String (b + 1), s.buses, b, juce::Colour (0xffe8c24a), "Channel " + n + ": to bus " + juce::String (b + 1)));
                items.push_back (toggle (Style::api, "ST", s.toMix, juce::Colour (0xffe8c24a), "Channel " + n + ": to the stereo mix"));
                items.push_back (knob (Style::api, {}, s.pan, -1.0, 1.0, 0.01, 0.0, "Channel " + n + ": pan",
                                       [] (double v) { return std::abs (v) < 0.01 ? juce::String ("C") : (v < 0 ? "L" : "R") + juce::String ((int) std::round (std::abs (v) * 100)); }));
                items.push_back (toggle (Style::api, "MUTE", s.mute, juce::Colour (0xffd8402e), "Channel " + n + ": mute"));
                items.push_back (toggle (Style::api, "SOLO", s.solo, juce::Colour (0xffe8c24a), "Channel " + n + ": solo"));
                items.push_back (fader (Style::api, s.faderDb, "Channel " + n + ": fader"));
            }
            else if (model == sidecar::altec1567)
            {
                const bool high = c % 5 == 4;
                items.push_back (knob (Style::altec, {}, s.faderDb, -60.0, 10.0, 0.5, 0.0,
                                       (high ? "Box " + juce::String (c < 5 ? "A" : "B") + ": the high-level input's mixing pot" : "Mic " + n + ": its mixing pot"),
                                       [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
                items.push_back (knob (Style::altec, {}, s.gainDb, -20.0, 20.0, 1.0, 0.0, "Input " + n + ": how hard its valve stage is driven"));
            }
            else
            {
                items.push_back (knob (Style::shure, {}, s.faderDb, -60.0, 10.0, 0.5, 0.0, "Input " + n + ": its gain pot",
                                       [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
                items.push_back (knob (Style::shure, {}, s.gainDb, -20.0, 20.0, 1.0, 0.0, "Input " + n + ": how hard its preamp is driven"));
                items.push_back (toggle (Style::shure, "", s.lowCut, {}, "Input " + n + ": the low-frequency roll-off", true));
            }
        }

        // the master section
        if (model == sidecar::bcm10)
        {
            masterCtl.push_back (vu ("LEFT", [this] { return SidecarNode::takePeak (sc.outPeakL); }));
            masterCtl.push_back (vu ("RIGHT", [this] { return SidecarNode::takePeak (sc.outPeakR); }));
            masterCtl.push_back (fader (Style::neve, sc.unit[0].masterDb, "The stereo main fader (into the 1272 line amps)"));
        }
        else if (model == sidecar::api1604)
        {
            masterCtl.push_back (vu ("MIX L", [this] { return SidecarNode::takePeak (sc.outPeakL); }));
            masterCtl.push_back (vu ("MIX R", [this] { return SidecarNode::takePeak (sc.outPeakR); }));
            for (int b = 0; b < 4; ++b)
                masterCtl.push_back (knob (Style::api, {}, sc.busDb[(size_t) b], -60.0, 10.0, 0.5, 0.0, "Bus " + juce::String (b + 1) + "'s master",
                                           [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
            masterCtl.push_back (fader (Style::api, sc.unit[0].masterDb, "The stereo master fader"));
        }
        else
        {
            for (int u = 0; u < 2; ++u)
            {
                const juce::String box = u == 0 ? "A" : "B";
                masterCtl.push_back (vu (model == sidecar::altec1567 ? "1567A  " + box : "M67  " + box,
                                         [this, u] { return SidecarNode::takePeak (u == 0 ? sc.outPeakL : sc.outPeakR); }));
                masterCtl.push_back (knob (model == sidecar::altec1567 ? Style::altec : Style::shure, {}, sc.unit[(size_t) u].masterDb,
                                           -60.0, 10.0, 0.5, 0.0, "Box " + box + ": master",
                                           [] (double v) { return v <= -60 ? juce::String ("off") : juce::String (v, 1) + " dB"; }));
                if (model == sidecar::altec1567)
                {
                    masterCtl.push_back (knob (Style::altec, {}, sc.unit[(size_t) u].bassDb, -12.0, 12.0, 0.5, 0.0, "Box " + box + ": bass (estimated: a 100 Hz shelf)"));
                    masterCtl.push_back (knob (Style::altec, {}, sc.unit[(size_t) u].trebleDb, -12.0, 12.0, 0.5, 0.0, "Box " + box + ": treble (estimated: a 10 kHz shelf)"));
                }
            }
        }
        layout();
        repaint();
    }

    // ---- where everything goes
    void layout()
    {
        if (body.isEmpty() || model < 0) return;
        const auto& mi = sidecar::info (model);
        strips.clear();
        units.clear();
        auto r = body;
        if (mi.units == 2)
        {
            // two boxes side by side, a gap between
            const int w = (r.getWidth() - 30) / 2;
            const int h = juce::jmin (r.getHeight(), model == sidecar::altec1567 ? 380 : 330);
            for (int u = 0; u < 2; ++u)
                units.push_back (juce::Rectangle<int> (r.getX() + u * (w + 30), r.getY() + (r.getHeight() - h) / 2, w, h));
            const int per = mi.channels / 2;
            for (int u = 0; u < 2; ++u)
            {
                auto box = units[(size_t) u].reduced (24, 20);
                auto top = box.removeFromTop (box.getHeight() / 2);
                auto vuR = top.removeFromLeft (juce::jmin (180, top.getWidth() / 3)).reduced (6, 10);
                vuR = vuR.withSizeKeepingCentre (vuR.getWidth(), juce::jmin (vuR.getHeight(), (int) (vuR.getWidth() * 0.72f)));
                const int mIdx = model == sidecar::altec1567 ? u * 4 : u * 2;
                masterCtl[(size_t) mIdx]->setBounds (vuR);
                // the master (and the Altec's bass and treble) beside the meter
                const int extra = model == sidecar::altec1567 ? 3 : 1;
                const int kw = juce::jmin (80, top.getWidth() / (extra + 1));
                for (int k = 0; k < extra; ++k)
                    masterCtl[(size_t) (mIdx + 1 + k)]->setBounds (top.removeFromLeft (kw).reduced (6, 20).withSizeKeepingCentre (kw - 14, kw - 14));
                // the inputs along the bottom
                const int cw = box.getWidth() / per;
                for (int k = 0; k < per; ++k)
                {
                    const int c = u * per + k;
                    auto cell = juce::Rectangle<int> (box.getX() + k * cw, box.getY(), cw, box.getHeight());
                    strips.push_back (cell);
                    auto& items = stripCtl[(size_t) c].items;
                    const int kd = juce::jmin (cw - 16, 66);
                    items[0]->setBounds (cell.withTrimmedTop (18).removeFromTop (kd).withSizeKeepingCentre (kd, kd));
                    auto under = cell.withTrimmedTop (24 + kd).removeFromTop (30);
                    if (items.size() > 2)
                    {
                        // the Shure: the drive knob and the roll-off switch side by side under the gain pot
                        items[1]->setBounds (under.removeFromLeft (under.getWidth() / 2).withSizeKeepingCentre (26, 26));
                        items[2]->setBounds (under.withSizeKeepingCentre (22, 30));
                    }
                    else
                        items[1]->setBounds (under.withSizeKeepingCentre (28, 28));
                }
            }
            return;
        }

        // a desk: strips left to right, the master section on the right
        masterArea = r.removeFromRight (model == sidecar::api1604 ? 240 : 200);
        r.removeFromRight (8);
        const int n = mi.channels;
        const int w = r.getWidth() / n;
        for (int c = 0; c < n; ++c)
        {
            auto cell = juce::Rectangle<int> (r.getX() + c * w, r.getY(), w, r.getHeight());
            strips.push_back (cell);
            auto& items = stripCtl[(size_t) c].items;
            auto col = cell.reduced (3, 0).withTrimmedTop (22);
            const int kd = juce::jmin (w - 10, 46);
            auto knobRow = [&] (juce::Component* k, int d) { k->setBounds (col.removeFromTop (d + 6).withSizeKeepingCentre (d, d)); };
            auto pair = [&] (juce::Component* ring, juce::Component* inner, int d)
            {
                auto row = col.removeFromTop (d + 6);
                ring->setBounds (row.withSizeKeepingCentre (d, d));
                inner->setBounds (row.withSizeKeepingCentre ((int) (d * 0.56f), (int) (d * 0.56f)));
            };
            auto buttons = [&] (std::initializer_list<juce::Component*> bs, int h)
            {
                auto row = col.removeFromTop (h + 4).reduced (0, 2);
                const int bw = row.getWidth() / (int) bs.size();
                for (auto* b : bs) b->setBounds (row.removeFromLeft (bw).reduced (1, 0));
            };
            if (model == sidecar::bcm10)
            {
                knobRow (items[0], kd);                     // gain
                knobRow (items[1], (int) (kd * 0.8f));      // HPF
                knobRow (items[2], (int) (kd * 0.85f));     // high 10 kHz
                pair (items[3], items[4], kd);              // mid
                pair (items[5], items[6], kd);              // low
                knobRow (items[7], (int) (kd * 0.75f));     // pan
                buttons ({ items[8], items[9] }, 18);
                items[10]->setBounds (col.reduced (0, 4));
            }
            else
            {
                const int kd2 = juce::jmin (w - 8, 40);
                size_t i = 0;
                knobRow (items[i++], kd2);                  // gain
                if (c < mi.eqChannels)
                {
                    pair (items[i], items[i + 1], kd2); i += 2;     // high
                    pair (items[i], items[i + 1], kd2); i += 2;     // mid
                    pair (items[i], items[i + 1], kd2); i += 2;     // low
                    buttons ({ items[i], items[i + 1] }, 14); i += 2;
                    buttons ({ items[i], items[i + 1] }, 14); i += 2;
                }
                else
                    col.removeFromTop (3 * (kd2 + 6) + 36);
                {
                    auto row = col.removeFromTop ((int) (kd2 * 0.7f) + 4);
                    items[i]->setBounds (row.removeFromLeft (row.getWidth() / 2).withSizeKeepingCentre ((int) (kd2 * 0.62f), (int) (kd2 * 0.62f)));
                    items[i + 1]->setBounds (row.withSizeKeepingCentre ((int) (kd2 * 0.5f), (int) (kd2 * 0.5f)));
                    i += 2;
                }
                {
                    auto row = col.removeFromTop ((int) (kd2 * 0.7f) + 4);
                    items[i]->setBounds (row.removeFromLeft (row.getWidth() / 2).withSizeKeepingCentre ((int) (kd2 * 0.62f), (int) (kd2 * 0.62f)));
                    items[i + 1]->setBounds (row.withSizeKeepingCentre ((int) (kd2 * 0.62f), (int) (kd2 * 0.62f)));
                    i += 2;
                }
                buttons ({ items[i], items[i + 1], items[i + 2], items[i + 3] }, 14); i += 4;
                buttons ({ items[i] }, 14); i += 1;
                knobRow (items[i++], (int) (kd2 * 0.7f));   // pan
                buttons ({ items[i], items[i + 1] }, 15); i += 2;
                items[i]->setBounds (col.reduced (0, 4));
            }
        }
        // the master section
        auto m = masterArea.reduced (10).withTrimmedTop (22);
        masterCtl[0]->setBounds (m.removeFromTop (100).reduced (4));
        masterCtl[1]->setBounds (m.removeFromTop (100).reduced (4));
        if (model == sidecar::api1604)
        {
            auto row = m.removeFromTop (56);
            for (int b = 0; b < 4; ++b) masterCtl[(size_t) (2 + b)]->setBounds (row.removeFromLeft (row.getWidth() / (4 - b)).withSizeKeepingCentre (40, 40));
            m.removeFromTop (16);
        }
        masterCtl.back()->setBounds (m.withSizeKeepingCentre (60, m.getHeight()));
    }

    // ---- the faceplates
    void screws (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour c)
    {
        for (auto p : { r.getTopLeft(), r.getTopRight(), r.getBottomLeft(), r.getBottomRight() })
        {
            const auto q = p.toFloat() + juce::Point<float> (p.x == r.getX() ? 9.0f : -9.0f, p.y == r.getY() ? 9.0f : -9.0f);
            g.setColour (c); g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (q));
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawLine (q.x - 3.0f, q.y, q.x + 3.0f, q.y, 1.2f);
        }
    }
    void stripNumbers (juce::Graphics& g, juce::Colour ink)
    {
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        for (size_t c = 0; c < strips.size(); ++c)
        {
            g.setColour (ink);
            g.drawText (juce::String ((int) c + 1), strips[c].withHeight (18), juce::Justification::centred);
            // the channel's signal lamp
            const float p = c < stripPeak.size() ? stripPeak[c] : 0.0f;
            g.setColour (p > 0.5f ? juce::Colour (0xffff4a30) : p > 0.03f ? juce::Colour (0xff5ae27a) : juce::Colour (0xff2a2c2a));
            g.fillEllipse ((float) strips[c].getRight() - 12.0f, (float) strips[c].getY() + 5.0f, 7.0f, 7.0f);
        }
    }

    void paintNeve (juce::Graphics& g)
    {
        // Neve's grey-blue modules in a frame, the master section on the right
        auto frame = body.toFloat();
        g.setColour (juce::Colour (0xff2e3236)); g.fillRoundedRectangle (frame, 6.0f);
        for (size_t c = 0; c < strips.size(); ++c)
        {
            auto s = strips[c].toFloat().reduced (1.5f, 4.0f);
            g.setColour (juce::Colour (0xff6c7a86)); g.fillRoundedRectangle (s, 2.0f);
            g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (s, 2.0f, 1.0f);
        }
        auto m = masterArea.toFloat().reduced (2.0f, 4.0f);
        g.setColour (juce::Colour (0xff5d6873)); g.fillRoundedRectangle (m, 3.0f);
        g.setColour (juce::Colour (0xffe9e6dc));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("NEVE  BCM10", masterArea.withHeight (24).translated (0, 4), juce::Justification::centred);
        stripNumbers (g, juce::Colour (0xffe9e6dc));
        legends (g, { "GAIN", "HPF", "10K", "MID", "", "LOW", "", "PAN" }, juce::Colour (0xffe9e6dc));
    }

    /** The printed legends over each strip's controls (by item). */
    void legends (juce::Graphics& g, std::initializer_list<const char*> names, juce::Colour ink, int upTo = 99)
    {
        g.setColour (ink.withAlpha (0.8f));
        g.setFont (juce::Font (juce::FontOptions (8.5f, juce::Font::bold)));
        for (size_t c = 0; c < stripCtl.size() && (int) c < upTo; ++c)
        {
            size_t i = 0;
            for (auto* t : names)
            {
                if (i < stripCtl[c].items.size() && *t != 0)
                {
                    const auto b = stripCtl[c].items[i]->getBounds();
                    g.drawText (t, juce::Rectangle<int> (strips[c].getX() + 2, b.getY() - 2, 24, 10), juce::Justification::centredLeft);
                }
                ++i;
            }
        }
    }

    void paintApi (juce::Graphics& g)
    {
        auto frame = body.toFloat();
        g.setColour (juce::Colour (0xff4a3428)); g.fillRoundedRectangle (frame, 6.0f);        // the wood
        for (size_t c = 0; c < strips.size(); ++c)
        {
            auto s = strips[c].toFloat().reduced (1.0f, 4.0f);
            g.setColour (juce::Colour (0xff3b3e42)); g.fillRect (s);
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawRect (s, 1.0f);
            if ((int) c < sidecar::info (model).eqChannels)
            {
                // the 550A's own little panel
                const int kd2 = juce::jmin (strips[c].getWidth() - 8, 40);
                g.setColour (juce::Colour (0xff2a2c30));
                g.fillRect (s.withTrimmedTop (22.0f + (float) kd2 + 6.0f).withHeight ((float) (3 * (kd2 + 6) + 36)));
            }
        }
        auto m = masterArea.toFloat().reduced (2.0f, 4.0f);
        g.setColour (juce::Colour (0xff34373b)); g.fillRect (m);
        g.setColour (juce::Colour (0xff86c5ff));
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText ("API  1604", masterArea.withHeight (24).translated (0, 4), juce::Justification::centred);
        g.setColour (juce::Colour (0xffd8d4c8));
        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        if (masterCtl.size() > 5)
            for (int b = 0; b < 4; ++b)
                g.drawText ("BUS " + juce::String (b + 1), masterCtl[(size_t) (2 + b)]->getBounds().translated (0, 24).withHeight (14).expanded (8, 0),
                            juce::Justification::centred);
        stripNumbers (g, juce::Colour (0xffd8d4c8));
        legends (g, { "GAIN", "HF", "", "MF", "", "LF" }, juce::Colour (0xff9aa3ad), sidecar::info (model).eqChannels);
    }

    void paintBox (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour panel, juce::Colour ink, const juce::String& badge, const juce::String& sub)
    {
        auto b = r.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (b.translated (0.0f, 4.0f), 8.0f);
        g.setColour (panel); g.fillRoundedRectangle (b, 8.0f);
        g.setColour (panel.brighter (0.15f)); g.drawRoundedRectangle (b.reduced (1.0f), 8.0f, 1.2f);
        screws (g, r, panel.brighter (0.4f));
        g.setColour (ink);
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.drawText (badge, r.withTrimmedRight (24).withHeight (26).translated (0, 8), juce::Justification::centredRight);
        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        g.drawText (sub, r.withTrimmedRight (24).withHeight (14).translated (0, 32), juce::Justification::centredRight);
    }

    void paintAltec (juce::Graphics& g)
    {
        const auto panel = juce::Colour (0xff6f7d72), ink = juce::Colour (0xfff0ecdf);     // Altec's grey-green
        for (int u = 0; u < (int) units.size(); ++u)
            paintBox (g, units[(size_t) u], panel, ink, "ALTEC  1567A", u == 0 ? "MIXER AMPLIFIER  -  A" : "MIXER AMPLIFIER  -  B");
        g.setColour (ink);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        for (size_t c = 0; c < strips.size(); ++c)
        {
            const bool high = c % 5 == 4;
            g.drawText (high ? "HIGH LEVEL" : "MIC " + juce::String ((int) c + 1), strips[c].withHeight (16), juce::Justification::centred);
            g.setFont (juce::Font (juce::FontOptions (9.0f)));
            g.drawText ("DRIVE", stripCtl[c].items[1]->getBounds().translated (0, 28).withHeight (12).expanded (14, 0), juce::Justification::centred);
            g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        }
        for (int u = 0; u < (int) units.size(); ++u)
            for (auto& [k, t] : { std::pair (1, "MASTER"), std::pair (2, "BASS"), std::pair (3, "TREBLE") })
                g.drawText (t, masterCtl[(size_t) (u * 4 + k)]->getBounds().translated (0, masterCtl[(size_t) (u * 4 + k)]->getHeight() + 2).withHeight (14).expanded (16, 0),
                            juce::Justification::centred);
        stripLamps (g);
    }

    void paintShure (juce::Graphics& g)
    {
        const auto panel = juce::Colour (0xff8e9296), ink = juce::Colour (0xff15171a);     // Shure's light grey
        for (int u = 0; u < (int) units.size(); ++u)
            paintBox (g, units[(size_t) u], panel, ink, "SHURE  M67", u == 0 ? "PROFESSIONAL MICROPHONE MIXER  -  A" : "PROFESSIONAL MICROPHONE MIXER  -  B");
        g.setColour (ink);
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        for (size_t c = 0; c < strips.size(); ++c)
        {
            g.drawText ("INPUT " + juce::String ((int) c % 4 + 1), strips[c].withHeight (16), juce::Justification::centred);
            g.setFont (juce::Font (juce::FontOptions (9.0f)));
            g.drawText ("DRIVE", stripCtl[c].items[1]->getBounds().translated (0, 30).withHeight (12).expanded (14, 0), juce::Justification::centred);
            g.drawText ("LO CUT", stripCtl[c].items[2]->getBounds().translated (0, 32).withHeight (12).expanded (14, 0), juce::Justification::centred);
            g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        }
        for (int u = 0; u < (int) units.size(); ++u)
            g.drawText ("MASTER", masterCtl[(size_t) (u * 2 + 1)]->getBounds().translated (0, masterCtl[(size_t) (u * 2 + 1)]->getHeight() + 2).withHeight (14).expanded (16, 0),
                        juce::Justification::centred);
        stripLamps (g);
    }

    void stripLamps (juce::Graphics& g)
    {
        for (size_t c = 0; c < strips.size(); ++c)
        {
            const float p = c < stripPeak.size() ? stripPeak[c] : 0.0f;
            g.setColour (p > 0.5f ? juce::Colour (0xffff4a30) : p > 0.03f ? juce::Colour (0xff5ae27a) : juce::Colour (0xff2a2c2a));
            g.fillEllipse ((float) strips[c].getRight() - 14.0f, (float) strips[c].getY() + 4.0f, 7.0f, 7.0f);
        }
    }

    void timerCallback() override
    {
        if (sc.rev.load() != seenRev) { seenRev = sc.rev.load(); refresh(); }
        // the first sidecar is the meter bridge's SIDECAR page: its channels, then its mix (or boxes) L and R
        const bool onBridge = sc.number == 1;
        const int nCh = (int) stripPeak.size();
        if (onBridge)
        {
            juce::StringArray names;
            for (int c = 0; c < nCh; ++c) names.add (juce::String (c + 1));
            names.add ("L"); names.add ("R");
            bridge::layout (bridge::sidecar, names, 2, {}, {}, "SIDECAR  " + juce::String (sidecar::info (model).name), false);
        }
        for (size_t v = 0; v < (size_t) vus.size() && v < vuPeaks.size(); ++v)
        {
            const float p = vuPeaks[v]();
            vus[(int) v]->push (p, 1.0f / 30.0f);
            if (onBridge && v < 2) bridge::level (bridge::sidecar, nCh + (int) v, p);
        }
        bool any = false;
        for (size_t c = 0; c < stripPeak.size(); ++c)
        {
            const float p = SidecarNode::takePeak (sc.ch[c].peak);
            if (onBridge) bridge::level (bridge::sidecar, (int) c, p);
            const float was = stripPeak[c];
            stripPeak[c] = juce::jmax (p, was * 0.8f);
            any = any || std::abs (stripPeak[c] - was) > 0.002f;
        }
        if (any) for (auto& s : strips) repaint (s.withHeight (18));
    }
};

} // namespace melville
