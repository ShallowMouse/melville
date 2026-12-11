#pragma once

// TWAIN's window: the control room (monitor source, level, dim / mute / mono, speakers A B C,
// talkback) and the players' headphone feeds (a level per cue input, the mix and the click,
// per feed).

#include <juce_gui_basics/juce_gui_basics.h>
#include "MelvilleLookAndFeel.h"
#include "../../Shared/PartHeader.h"
#include "../Hosted/MelvilleHosted.h"
#include "../Core/Hub.h"
#include "BridgeDesigner.h"

namespace melville
{

//==============================================================================
inline std::unique_ptr<juce::XmlElement> twainToXml (const TwainNode& t)
{
    auto x = std::make_unique<juce::XmlElement> ("TWAIN");
    x->setAttribute ("source", t.source.load());
    x->setAttribute ("speakers", t.speakers.load());
    x->setAttribute ("level", (double) t.monitorLevel.load());
    x->setAttribute ("dimLevel", (double) t.dimLevel.load());
    x->setAttribute ("talkLevel", (double) t.talkLevel.load());
    x->setAttribute ("mono", t.mono.load());
    x->setAttribute ("meters", t.meterShows.load());
    x->setAttribute ("cueFolded", t.cueFolded.load());
    auto* mb = x->createNewChildElement ("METERBRIDGE");
    mb->setAttribute ("rotate", t.bridge.rotate.load());
    mb->setAttribute ("rate", t.bridge.rate.load());
    mb->setAttribute ("rows", t.bridge.rows.load());
    mb->setAttribute ("speed", t.bridge.speed.load());
    mb->setAttribute ("hold", (double) t.bridge.hold.load());
    mb->setAttribute ("mains", t.bridge.mains.load());
    mb->setAttribute ("clock", t.bridge.clock.load());
    for (auto& [serial, set] : t.allPages())
    {
        auto* pe = mb->createNewChildElement ("PAGES");
        pe->setAttribute ("bridge", serial);
        for (int p = 0; p < TwainNode::numPageSlots; ++p)
            if (set[(size_t) p].isNotEmpty())
            {
                auto* e = pe->createNewChildElement ("PAGE");
                e->setAttribute ("page", p);
                e->addTextElement (set[(size_t) p]);
            }
    }
    x->setAttribute ("ext1Name", t.customExtName (0));
    x->setAttribute ("ext2Name", t.customExtName (1));
    for (int s = 0; s < TwainNode::numSpeakers; ++s) x->setAttribute ("trim" + juce::String (s), (double) t.speakerTrim[s].load());
    for (int f = 0; f < TwainNode::numFeeds; ++f)
    {
        auto& fd = t.feeds[(size_t) f];
        auto* e = x->createNewChildElement ("FEED");
        e->setAttribute ("level", (double) fd.level.load());
        e->setAttribute ("mix", (double) fd.mixLevel.load());
        e->setAttribute ("click", (double) fd.clickLevel.load());
        juce::StringArray cues, pans;
        for (int c = 0; c < TwainNode::numCues; ++c) { cues.add (juce::String (fd.cue[c].load(), 3)); pans.add (juce::String (fd.pan[c].load(), 2)); }
        e->setAttribute ("cues", cues.joinIntoString (" "));
        e->setAttribute ("pans", pans.joinIntoString (" "));
    }
    return x;
}

inline void twainFromXml (TwainNode& t, const juce::XmlElement& x)
{
    t.source = x.getIntAttribute ("source", t.source.load());
    t.speakers = x.getIntAttribute ("speakers", t.speakers.load());
    t.monitorLevel = (float) x.getDoubleAttribute ("level", t.monitorLevel.load());
    t.dimLevel = (float) x.getDoubleAttribute ("dimLevel", t.dimLevel.load());
    t.talkLevel = (float) x.getDoubleAttribute ("talkLevel", t.talkLevel.load());
    t.mono = x.getBoolAttribute ("mono", false);
    t.meterShows = juce::jlimit (0, (int) TwainNode::numMeterShows - 1, x.getIntAttribute ("meters", TwainNode::meterFollow));
    t.cueFolded = x.getBoolAttribute ("cueFolded", false);
    if (auto* mb = x.getChildByName ("METERBRIDGE"))
    {
        const int r = mb->getIntAttribute ("rotate", 0);
        t.bridge.rotate = r == 90 || r == 180 || r == 270 ? r : 0;
        t.bridge.rate = juce::jlimit (10, 60, mb->getIntAttribute ("rate", 30));
        t.bridge.rows = juce::jlimit (0, 3, mb->getIntAttribute ("rows", 0));
        t.bridge.speed = juce::jlimit (0, 1, mb->getIntAttribute ("speed", 0));
        t.bridge.hold = (float) juce::jlimit (0.0, 30.0, mb->getDoubleAttribute ("hold", 1.5));
        t.bridge.mains = mb->getBoolAttribute ("mains", true);
        t.bridge.clock = mb->getBoolAttribute ("clock", true);
        std::map<juce::String, TwainNode::PageSet> pages;
        for (auto* pe : mb->getChildWithTagNameIterator ("PAGES"))
            for (auto* e : pe->getChildWithTagNameIterator ("PAGE"))
                pages[pe->getStringAttribute ("bridge")][(size_t) juce::jlimit (0, (int) TwainNode::numPageSlots - 1, e->getIntAttribute ("page"))]
                    = e->getAllSubText().trim();
        t.setAllPages (std::move (pages));
        ++t.bridge.rev;
    }
    if (x.hasAttribute ("ext1Name")) t.setExtName (0, x.getStringAttribute ("ext1Name"));
    if (x.hasAttribute ("ext2Name")) t.setExtName (1, x.getStringAttribute ("ext2Name"));
    for (int s = 0; s < TwainNode::numSpeakers; ++s) t.speakerTrim[s] = (float) x.getDoubleAttribute ("trim" + juce::String (s), 1.0);
    int f = 0;
    for (auto* e : x.getChildWithTagNameIterator ("FEED"))
    {
        if (f >= TwainNode::numFeeds) break;
        auto& fd = t.feeds[(size_t) f++];
        fd.level = (float) e->getDoubleAttribute ("level", 0.8);
        fd.mixLevel = (float) e->getDoubleAttribute ("mix", 0.0);
        fd.clickLevel = (float) e->getDoubleAttribute ("click", 0.5);
        const auto cues = juce::StringArray::fromTokens (e->getStringAttribute ("cues"), " ", {});
        const auto pans = juce::StringArray::fromTokens (e->getStringAttribute ("pans"), " ", {});
        for (int c = 0; c < TwainNode::numCues; ++c)
        {
            fd.cue[c] = c < cues.size() ? (float) cues[c].getDoubleValue() : 0.0f;
            fd.pan[c] = c < pans.size() ? (float) pans[c].getDoubleValue() : 0.0f;
        }
    }
}

//==============================================================================
/** What's cabled into each of TWAIN's cue inputs: "3  Hawthorne track 3" or "3  - nothing cabled". */
inline juce::StringArray twainCueNames (Hub& hub)
{
    auto& pb = hub.getPatchbay();
    juce::StringArray names;
    const auto cords = pb.getLiveCords();     // (cables and normals)
    for (int c = 0; c < TwainNode::numCues; ++c)
    {
        const int dest = pb.findDest ("twain", "Cue " + juce::String (c + 1));
        juce::StringArray from;
        for (auto& [d, cord] : cords) if (d == dest) from.add (pb.sourceName (cord.source));
        names.add (juce::String (c + 1) + "  " + (from.isEmpty() ? juce::String ("- nothing cabled") : from.joinIntoString (" + ")));
    }
    return names;
}

//==============================================================================
/** TWAIN's hardware: a monitor controller's faceplate. Machined aluminium knob for the
    control room, small black knobs for the cue mixes, illuminated push buttons, LED ladders. */
class TwainLookAndFeel : public MelvilleLookAndFeel
{
public:
    static juce::Colour orange()  { return Colours::forPart ("twain"); }
    static juce::Colour silk()    { return juce::Colour (0xffe9e2d2); }            // the panel's printing
    static juce::Colour plate()   { return juce::Colour (0xff26272a); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float size = juce::jmin (r.getWidth(), r.getHeight());
        const auto c = r.getCentre();
        const float angle = start + pos * (end - start);
        const bool big = size > 90.0f;
        const bool aluminium = big || s.getProperties().contains ("aluminium");

        // the scale printed round it
        const float scaleR = size * 0.5f - 1.0f;
        const int ticks = big ? 21 : (aluminium ? 11 : 0);      // (the cue knobs sit close: no scale)
        g.setColour (silk().withAlpha (0.55f));
        for (int i = 0; i < ticks; ++i)
        {
            const float a = start + (end - start) * (float) i / (float) (ticks - 1);
            const bool major = i % (big ? 5 : 5) == 0;
            const float r0 = scaleR - (major ? (big ? 9.0f : 4.0f) : (big ? 5.0f : 2.5f));
            g.drawLine (c.x + r0 * std::sin (a), c.y - r0 * std::cos (a), c.x + scaleR * std::sin (a), c.y - scaleR * std::cos (a), major ? 1.5f : 1.0f);
        }

        const float knobR = scaleR - (big ? 14.0f : aluminium ? 5.0f : 1.0f);
        // shadow
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (c.translated (0.0f, knobR * 0.08f + 1.0f)));
        if (aluminium)
        {
            // machined aluminium: a knurled skirt, a brushed cap
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd8d8d6), c.x, c.y - knobR, juce::Colour (0xff7b7c7e), c.x, c.y + knobR, false));
            g.fillEllipse (juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (c));
            g.setColour (juce::Colour (0xff55565a));
            const int knurls = big ? 72 : 36;
            for (int i = 0; i < knurls; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) i / (float) knurls + angle;
                g.drawLine (c.x + knobR * 0.86f * std::sin (a), c.y - knobR * 0.86f * std::cos (a),
                            c.x + knobR * std::sin (a), c.y - knobR * std::cos (a), 1.0f);
            }
            const float capR = knobR * 0.82f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffeeeeec), c.x - capR, c.y - capR, juce::Colour (0xff9a9b9d), c.x + capR, c.y + capR, false));
            g.fillEllipse (juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (c));
            g.setColour (juce::Colours::white.withAlpha (0.25f));
            for (float k = 0.25f; k < 1.0f; k += 0.18f)
                g.drawEllipse (juce::Rectangle<float> (capR * 2.0f * k, capR * 2.0f * k).withCentre (c), 0.6f);
            // the pointer: an engraved line, filled black
            juce::Path p;
            p.addRoundedRectangle (-1.6f, -capR + 3.0f, 3.2f, capR * 0.5f, 1.2f);
            g.setColour (juce::Colour (0xff141414));
            g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c));
        }
        else
        {
            // a small black knob with a white line
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3d3e41), c.x, c.y - knobR, juce::Colour (0xff111213), c.x, c.y + knobR, false));
            g.fillEllipse (juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (c));
            g.setColour (juce::Colour (0xff4a4b4f));
            g.drawEllipse (juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (c), 1.0f);
            juce::Path p;
            p.addRoundedRectangle (-1.1f, -knobR + 1.5f, 2.2f, knobR * 0.7f, 1.0f);
            g.setColour (pos > 0.001f ? juce::Colour (0xfff4efe4) : juce::Colour (0xff8a8a88));
            g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c));
        }
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        // an illuminated push button: a dark cap in a bezel; on, its lens glows
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        const bool on = b.getToggleState() || (b.getProperties().contains ("momentary") && down);
        const auto lamp = b.getProperties().contains ("lamp") ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["lamp"]) : orange();
        g.setColour (juce::Colour (0xff0e0f10));
        g.fillRoundedRectangle (r, 4.0f);                                          // the bezel
        auto cap = r.reduced (2.5f).translated (0.0f, down ? 1.0f : 0.0f);
        g.setGradientFill (juce::ColourGradient (on ? lamp.withMultipliedBrightness (0.55f) : juce::Colour (0xff3a3b3e), cap.getX(), cap.getY(),
                                                 on ? lamp.withMultipliedBrightness (0.32f) : juce::Colour (0xff202124), cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 3.0f);
        // the lens across the top of the cap
        auto lens = cap.reduced (cap.getWidth() * 0.18f, 0.0f).removeFromTop (juce::jmax (3.0f, cap.getHeight() * 0.16f)).translated (0.0f, cap.getHeight() * 0.12f);
        if (on)
        {
            g.setColour (lamp.withAlpha (0.35f));
            g.fillRoundedRectangle (lens.expanded (3.0f, 2.0f), 3.0f);              // the glow
            g.setColour (lamp.brighter (0.4f));
        }
        else g.setColour (juce::Colour (0xff141516));
        g.fillRoundedRectangle (lens, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (over ? 0.12f : 0.06f));
        g.drawRoundedRectangle (cap, 3.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        auto r = b.getLocalBounds().reduced (4).withTrimmedTop (juce::jmax (6, b.getHeight() / 4)).translated (0, down ? 1 : 0);
        g.setFont (juce::Font (juce::FontOptions (juce::jlimit (10.0f, 14.0f, (float) b.getHeight() * 0.36f), juce::Font::bold)));
        g.setColour (b.getToggleState() ? juce::Colours::white : silk().withAlpha (0.85f));
        g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearHorizontal) return MelvilleLookAndFeel::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
        // a small horizontal fader: a slot and a cap
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        auto slot = r.withSizeKeepingCentre (r.getWidth() - 10.0f, 4.0f);
        g.setColour (juce::Colour (0xff0b0c0d));
        g.fillRoundedRectangle (slot, 2.0f);
        const float cx = juce::jlimit (slot.getX(), slot.getRight(), pos);
        auto cap = juce::Rectangle<float> (12.0f, juce::jmin (r.getHeight(), 22.0f)).withCentre ({ cx, r.getCentreY() });
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd5d5d3), cap.getX(), cap.getY(), juce::Colour (0xff7a7b7d), cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 2.0f);
        g.setColour (juce::Colour (0xff222222));
        g.drawLine (cx, cap.getY() + 3.0f, cx, cap.getBottom() - 3.0f, 1.5f);
    }
};

//==============================================================================
class TwainPanel : public juce::Component, private juce::Timer
{
public:
    explicit TwainPanel (Hub& h) : hub (h), twain (h.getTwain())
    {
        setLookAndFeel (&lnf);
        const auto accent = Colours::forPart ("twain");
        settingsKey.onClick = [this] { showSettings(); };
        addAndMakeVisible (settingsKey);
        bridgeKey.onClick = [this] { showBridgeSettings(); };
        addAndMakeVisible (bridgeKey);
        foldButton.onClick = [this] { twain.cueFolded = ! twain.cueFolded.load(); foldChanged(); };
        addAndMakeVisible (foldButton);

        // --- monitor source
        for (int s = 0; s < TwainNode::numSources; ++s)
        {
            auto* b = sources.add (new juce::TextButton (twain.sourceName (s, true)));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (1);
            b->setColour (juce::TextButton::buttonOnColourId, accent.darker (0.3f));
            b->onClick = [this, s] { twain.source = s; };
            b->setTooltip (s == TwainNode::mix ? "Listen to the desk: the mix, live (TWAIN's MIX IN)"
                         : s == TwainNode::twoTrack ? "Listen to the tape: Hawthorne's master tape (TWAIN's 2-TRACK IN)"
                         : s == TwainNode::ext1 ? "Listen to TWAIN's EXT 1 IN (name it in TWAIN's settings)" : s == TwainNode::ext2 ? "Listen to TWAIN's EXT 2 IN (name it in TWAIN's settings)"
                         : "Listen to what headphone feed " + juce::String (s - TwainNode::feed1 + 1) + " is hearing");
            addAndMakeVisible (b);
        }
        // --- speakers
        for (int s = 0; s < TwainNode::numSpeakers; ++s)
        {
            auto* b = speakerButtons.add (new juce::TextButton (juce::String::charToString ((juce::juce_wchar) ('A' + s))));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (2);
            b->setColour (juce::TextButton::buttonOnColourId, accent.darker (0.3f));
            b->onClick = [this, s] { twain.speakers = s; };
            b->setTooltip ("Speaker set " + b->getButtonText() + " (TWAIN's SPEAKERS " + b->getButtonText() + " jacks). Right-click: its trim");
            b->addMouseListener (this, false);
            addAndMakeVisible (b);
        }
        // --- the meter bridge: what it shows
        for (int m = 0; m < TwainNode::numMeterShows; ++m)
        {
            auto* b = meterButtons.add (new juce::TextButton (m == TwainNode::meterHawthorne ? juce::String ("TAPE") : juce::String (TwainNode::meterShowsName (m))));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (3);
            b->setColour (juce::TextButton::buttonOnColourId, accent.darker (0.3f));
            b->onClick = [this, m] { twain.meterShows = m; };
            b->setTooltip (m == TwainNode::meterFollow ? "The meter bridge follows what you're doing: Hawthorne's tracks while anything's armed or recording, WHITMAN's channels otherwise"
                         : m == TwainNode::meterHawthorne ? "The meter bridge shows Hawthorne's tracks (and its master)"
                         : m == TwainNode::meterWhitman ? "The meter bridge shows WHITMAN's channels (and its main pair)"
                         : m == TwainNode::meterSidecar ? "The meter bridge shows the SIDECAR's channels (and its mix)"
                         : "The meter bridge shows the tape transport: the time, bar and beat, what the deck's doing and the marker");
            addAndMakeVisible (b);
        }
        // --- level, dim, mute, mono, talk
        level.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        level.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        level.setRange (-60.0, 6.0, 0.5);
        level.setSkewFactorFromMidPoint (-12.0);
        level.setTextValueSuffix (" dB");
        level.setDoubleClickReturnValue (true, 0.0);
        level.setColour (juce::Slider::rotarySliderFillColourId, accent);
        level.setColour (juce::Slider::thumbColourId, accent.brighter (0.3f));
        level.onValueChange = [this] { twain.monitorLevel = level.getValue() <= -59.9 ? 0.0f : juce::Decibels::decibelsToGain ((float) level.getValue()); };
        level.setTooltip ("Control room level");
        addAndMakeVisible (level);
        for (auto* b : { &dim, &mute, &mono })
        {
            b->setClickingTogglesState (true);
            b->setColour (juce::TextButton::buttonOnColourId, accent.darker (0.3f));
            addAndMakeVisible (b);
        }
        mute.setColour (juce::TextButton::buttonOnColourId, Colours::warn);
        dim.onClick = [this] { twain.dim = dim.getToggleState(); };
        mute.onClick = [this] { twain.mute = mute.getToggleState(); };
        mono.onClick = [this] { twain.mono = mono.getToggleState(); };
        dim.setTooltip ("Dim the speakers (right-click: by how much)");
        dim.addMouseListener (this, false);
        mute.setTooltip ("Mute the speakers");
        mono.setTooltip ("Listen in mono");
        talk.getProperties().set ("momentary", true);
        talk.getProperties().set ("lamp", (juce::int64) juce::Colour (0xffe0402e).getARGB());
        mute.getProperties().set ("lamp", (juce::int64) juce::Colour (0xffe0402e).getARGB());
        talk.setTooltip ("Hold to talk to the players: the TALKBACK jack into every headphone feed, and the speakers dim");
        talk.onStateChange = [this] { const bool down = talk.isDown(); if (down != twain.talk.load()) twain.talk = down; };
        addAndMakeVisible (talk);
        knob (talkLevel, "Talkback level", [this] (double v) { twain.talkLevel = (float) v; }, 0.0, 2.0, 1.0);

        // --- headphone feeds: a knob per cue input, the mix and the click; the feed's level
        for (int f = 0; f < TwainNode::numFeeds; ++f)
        {
            auto& fd = twain.feeds[(size_t) f];
            for (int c = 0; c < TwainNode::numCues; ++c)
            {
                auto* k = cells.add (new juce::Slider());
                knob (*k, {}, [&fd, c] (double v) { fd.cue[c] = (float) v; }, 0.0, 1.0, 0.0);
                k->getProperties().set ("feed", f);
                k->getProperties().set ("cue", c);
                k->addMouseListener (this, false);
            }
            auto* m = mixKnobs.add (new juce::Slider());
            knob (*m, "The mix in headphone feed " + juce::String (f + 1), [&fd] (double v) { fd.mixLevel = (float) v; }, 0.0, 1.0, 0.0);
            auto* k = clickKnobs.add (new juce::Slider());
            knob (*k, "The click in headphone feed " + juce::String (f + 1), [&fd] (double v) { fd.clickLevel = (float) v; }, 0.0, 1.0, 0.5);
            auto* lv = feedLevels.add (new juce::Slider());
            lv->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            lv->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            lv->setRange (0.0, 1.5, 0.01);
            lv->setDoubleClickReturnValue (true, 0.8);
            lv->getProperties().set ("aluminium", true);
            lv->onValueChange = [this, f, lv] { if (! updating) twain.feeds[(size_t) f].level = (float) lv->getValue(); };
            lv->setTooltip ("Headphone feed " + juce::String (f + 1) + "'s level");
            addAndMakeVisible (lv);
        }

        refresh();
        setSize (1500, 740 + partui::headerHeight);
        startTimerHz (20);
    }

    ~TwainPanel() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override
    {
        const auto orange = TwainLookAndFeel::orange(), silk = TwainLookAndFeel::silk();
        g.fillAll (juce::Colour (0xff121314));

        // the header every part has: bar, wordmark, two status lines
        {
            static auto courierBold = juce::Typeface::createSystemTypefaceFor (BinaryData::CourierPrimeBold_ttf, BinaryData::CourierPrimeBold_ttfSize);
            static auto roboto = juce::Typeface::createSystemTypefaceFor (BinaryData::RobotoRegular_ttf, BinaryData::RobotoRegular_ttfSize);
            const auto accent = Colours::forPart ("twain");
            partui::drawBar (g, headerArea, accent);
            partui::drawWordmark (g, headerArea.reduced (18, 0).removeFromLeft (190), "TWAIN", "CONTROL ROOM",
                                  accent, juce::Font (juce::FontOptions (courierBold).withHeight (30.0f)));
            auto st = headerArea.withTrimmedBottom (2).withTrimmedLeft (14 + 200).withRight (settingsKey.getX() - 16);
            st = st.withSizeKeepingCentre (st.getWidth(), 40);
            if (st.getWidth() < 200) st = {};             // (folded narrow: no room for the status lines)
            g.setFont (juce::Font (juce::FontOptions (courierBold).withHeight (13.0f)));
            g.setColour (accent);
            g.drawText (statusLine(), st.withHeight (st.getHeight() / 2).translated (0, 4), juce::Justification::centredLeft, true);
            g.setFont (juce::Font (juce::FontOptions (roboto).withHeight (12.0f)));
            g.setColour (juce::Colour (partui::dimColour()));
            g.drawText ("The monitor, speakers, eight headphone feeds and talkback. Its jacks are on MELVILLE's PATCHBAY",
                        st.withTrimmedTop (st.getHeight() / 2).translated (0, -2), juce::Justification::centredLeft, true);
        }
        const bool folded = folded_;
        for (auto& [area, title] : { std::pair (roomArea, "CONTROL ROOM"), std::pair (feedsArea, "CUE  /  HEADPHONES") })
        {
            if (area.isEmpty()) continue;
            // a brushed steel faceplate, with its screws
            auto a = area.toFloat();
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff303135), a.getX(), a.getY(), juce::Colour (0xff1e1f22), a.getX(), a.getBottom(), false));
            g.fillRoundedRectangle (a, 4.0f);
            juce::Random brush (7);
            for (float y = a.getY() + 2.0f; y < a.getBottom() - 2.0f; y += 2.0f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.012f + 0.02f * brush.nextFloat()));
                g.drawHorizontalLine ((int) y, a.getX() + 2.0f, a.getRight() - 2.0f);
            }
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawRoundedRectangle (a.reduced (0.5f), 4.0f, 1.0f);
            for (auto p : { a.getTopLeft() + juce::Point<float> (10, 10), a.getTopRight() + juce::Point<float> (-10, 10),
                            a.getBottomLeft() + juce::Point<float> (10, -10), a.getBottomRight() + juce::Point<float> (-10, -10) })
            {
                g.setColour (juce::Colour (0xff111111));
                g.fillEllipse (juce::Rectangle<float> (9, 9).withCentre (p));
                g.setColour (juce::Colour (0xff6d6e70));
                const float t = screwTurn (p, 7.0f);
                g.drawLine (p.x - 3.0f * std::cos (t), p.y - 3.0f * std::sin (t), p.x + 3.0f * std::cos (t), p.y + 3.0f * std::sin (t), 1.5f);
            }
            // the printed name, with an orange rule (folded: up the strip, read from the bottom)
            g.setColour (orange);
            g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
            if (folded && area == feedsArea)
            {
                const auto c = area.toFloat().getCentre();
                juce::Graphics::ScopedSaveState ss (g);
                g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, c.x, c.y));
                g.drawText (title, juce::Rectangle<float> (300.0f, 20.0f).withCentre (c), juce::Justification::centred);
                continue;
            }
            auto t = area.reduced (24, 12).removeFromTop (20);
            if (area == feedsArea) t.removeFromRight (foldButton.getWidth() + 6);
            g.drawText (title, t, juce::Justification::centredLeft);
            g.fillRect (t.getX(), t.getBottom() + 2, t.getWidth(), 2);
        }
        // the maker's plate
        g.setColour (silk.withAlpha (0.5f));
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("TWAIN  \xc2\xb7  MONITOR CONTROLLER")), roomArea.reduced (24, 14).removeFromBottom (14), juce::Justification::centredLeft);

        // silkscreen over each group
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        for (auto& [r, text] : { std::pair (sourceCaption, "SOURCE"), std::pair (speakerCaption, "SPEAKERS"), std::pair (talkCaption, "TALKBACK"), std::pair (meterCaption, "METER BRIDGE") })
        {
            g.setColour (silk.withAlpha (0.8f));
            g.drawText (text, r, juce::Justification::centredLeft);
            const int tw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text)) + 8;
            g.setColour (silk.withAlpha (0.25f));
            g.drawHorizontalLine (r.getCentreY(), (float) (r.getX() + tw), (float) r.getRight());
        }

        // the level knob's scale numbers
        {
            const auto c = level.getBounds().toFloat().getCentre();
            const float rad = (float) juce::jmin (level.getWidth(), level.getHeight()) * 0.5f + 10.0f;
            const auto rp = level.getRotaryParameters();
            g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
            g.setColour (silk.withAlpha (0.7f));
            for (double db : { -60.0, -40.0, -30.0, -20.0, -12.0, -6.0, 0.0, 6.0 })
            {
                const float a = rp.startAngleRadians + (float) level.valueToProportionOfLength (db) * (rp.endAngleRadians - rp.startAngleRadians);
                const auto at = juce::Point<float> (c.x + rad * std::sin (a), c.y - rad * std::cos (a));
                g.drawText (db <= -59.0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x9e")) : juce::String ((int) db),
                            juce::Rectangle<float> (26, 12).withCentre (at), juce::Justification::centred);
            }
            g.setColour (silk.withAlpha (0.85f));
            g.drawText ("LEVEL", juce::Rectangle<float> (80, 14).withCentre ({ c.x, c.y + rad + 2.0f }), juce::Justification::centred);
        }

        // the monitor's LED ladder
        drawMeter (g, monitorMeter, shownMonitor);

        if (folded) return;

        // the cue grid: row names, column heads, a meter and a level per feed
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        for (int i = 0; i < (int) rowAreas.size() && i < (int) shownRows.size(); ++i)
        {
            const int r = shownRows[(size_t) i];
            const auto ra = rowAreas[(size_t) i];
            if (r == TwainNode::numCues)
            {
                g.setColour (silk.withAlpha (0.2f));
                g.drawHorizontalLine (ra.getY(), (float) ra.getX(), (float) feedsArea.getRight() - 24.0f);
            }
            if (juce::isPositiveAndBelow (r, rowNames.size()))
            {
                g.setColour (silk.withAlpha (r < TwainNode::numCues && cueEmpty (r) ? 0.4f : 0.9f));   // (dim: nothing cabled into it yet)
                g.drawFittedText (rowNames[r], ra.withWidth (rowLabelW - 6).reduced (6, 0), juce::Justification::centredLeft, 1);
            }
        }
        // where the players set their own mixes
        if (phonesUrl)
        {
            const auto url = phonesUrl();
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.setColour (silk.withAlpha (0.75f));
            g.drawText (url.isNotEmpty() ? "ON A PHONE:  " + url : juce::String ("(the phones page isn't running)"),
                        feedsArea.reduced (24, 12).removeFromTop (20).withTrimmedRight (foldButton.getWidth() + 10), juce::Justification::centredRight);
        }
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        for (int f = 0; f < TwainNode::numFeeds; ++f)
        {
            g.setColour (orange);
            g.drawText ("PHONES " + juce::String (f + 1), colHeads[(size_t) f], juce::Justification::centred);
            drawMeter (g, feedMeters[(size_t) f], shownFeed[(size_t) f]);
        }
    }

    juce::String statusLine() const
    {
        const auto dot = juce::String ("  ") + juce::String (juce::CharPointer_UTF8 ("\xc2\xb7")) + "  ";
        const int src = twain.source.load();
        const juce::String source = twain.sourceName (src);
        const float lv = twain.monitorLevel.load();
        juce::String s = "LISTENING TO " + source + dot + "SPEAKERS " + juce::String::charToString ((juce::juce_wchar) ('A' + twain.speakers.load()))
                       + dot + (lv <= 0.0f ? juce::String ("OFF") : juce::String (juce::Decibels::gainToDecibels (lv), 1) + " dB");
        if (twain.mute.load()) s << dot << "MUTE";
        else if (twain.dim.load()) s << dot << "DIM";
        if (twain.mono.load()) s << dot << "MONO";
        if (twain.talk.load()) s << dot << "TALKBACK";
        return s;
    }

    void resized() override
    {
        auto r = getLocalBounds();
        headerArea = r.removeFromTop (partui::headerHeight);
        partui::placeKeys (headerArea.withTrimmedBottom (2).reduced (14, 0), { &bridgeKey, &settingsKey });
        r = r.reduced (12);
        roomArea = r.removeFromLeft (300);
        r.removeFromLeft (10);
        folded_ = twain.cueFolded.load();
        feedsArea = folded_ ? r.removeFromLeft (foldedWidth) : r;
        foldButton.setBounds (folded_ ? feedsArea.withSizeKeepingCentre (26, 26).withY (feedsArea.getY() + 12)
                                      : feedsArea.reduced (18, 12).removeFromTop (22).removeFromRight (26).withSizeKeepingCentre (26, 26));
        foldButton.folded = folded_;
        foldButton.setTooltip (folded_ ? "Open the CUE / HEADPHONES side out again" : "Fold the CUE / HEADPHONES side away (TWAIN's window narrows to the control room)");
        for (auto* c : cueComponents()) c->setVisible (! folded_);

        {
            auto a = roomArea.reduced (24, 12).withTrimmedTop (34);
            sourceCaption = a.removeFromTop (16);
            // MIX 2-TRACK EXT 1 EXT 2, then the headphone feeds four to a row
            juce::Rectangle<int> row;
            for (int s = 0; s < TwainNode::numSources; ++s)
            {
                if (s % 4 == 0) { if (s > 0) a.removeFromTop (s == TwainNode::feed1 ? 8 : 4); row = a.removeFromTop (s < TwainNode::feed1 ? 30 : 26); }
                sources[s]->setBounds (row.removeFromLeft (row.getWidth() / (4 - s % 4)).reduced (2, 0));
            }
            a.removeFromTop (14);
            auto lv = a.removeFromTop (190);
            monitorMeter = lv.removeFromRight (14).reduced (0, 16);
            lv.removeFromRight (6);
            level.setBounds (lv.withSizeKeepingCentre (150, 150).translated (0, -10));
            a.removeFromTop (6);
            row = a.removeFromTop (32);
            const int w3 = row.getWidth() / 3;
            for (auto* b : { &dim, &mute, &mono }) b->setBounds (row.removeFromLeft (w3).reduced (2, 0));
            a.removeFromTop (14);
            speakerCaption = a.removeFromTop (16);
            row = a.removeFromTop (32);
            for (auto* b : speakerButtons) b->setBounds (row.removeFromLeft (w3).reduced (2, 0));
            a.removeFromTop (14);
            talkCaption = a.removeFromTop (16);
            row = a.removeFromTop (40);
            talk.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2, 2));
            row.removeFromLeft (8);
            talkLevel.setBounds (row.withSizeKeepingCentre (row.getWidth(), 14));
            a.removeFromTop (14);
            meterCaption = a.removeFromTop (16);
            row = a.removeFromTop (30);
            const int w4 = row.getWidth() / TwainNode::numMeterShows;
            for (auto* b : meterButtons) b->setBounds (row.removeFromLeft (w4).reduced (2, 0));
        }

        if (! folded_)
        {
            auto a = feedsArea.reduced (24, 12).withTrimmedTop (34);
            auto heads = a.removeFromTop (22);
            auto levels = a.removeFromBottom (110);
            heads.removeFromLeft (rowLabelW);
            levels.removeFromLeft (rowLabelW);
            const int colW = heads.getWidth() / TwainNode::numFeeds;
            colHeads.clear();
            feedMeters.clear();
            for (int f = 0; f < TwainNode::numFeeds; ++f)
            {
                colHeads.push_back (heads.removeFromLeft (colW));
                auto lv = levels.removeFromLeft (colW).reduced (juce::jmax (4, colW / 2 - 34), 6);
                feedMeters.push_back (lv.removeFromRight (10));
                feedLevels[f]->setBounds (lv.withTrimmedRight (6));
            }
            // every cue input gets its row of knobs, cabled or not (then MIX and CLICK)
            shownRows.clear();
            for (int c = 0; c < TwainNode::numCues + 2; ++c) shownRows.push_back (c);
            const int rowH = juce::jmax (18, a.getHeight() / (TwainNode::numCues + 2));     // (the knobs keep their size; the rows close up)
            rowAreas.clear();
            for (int row : shownRows)
            {
                auto rr = a.removeFromTop (rowH);
                rowAreas.push_back (rr);
                rr.removeFromLeft (rowLabelW);
                for (int f = 0; f < TwainNode::numFeeds; ++f)
                {
                    auto cell = rr.removeFromLeft (colW).withSizeKeepingCentre (rowH + 2, rowH + 2);
                    juce::Slider* k = row < TwainNode::numCues ? cells[f * TwainNode::numCues + row]
                                    : row == TwainNode::numCues ? mixKnobs[f] : clickKnobs[f];
                    k->setBounds (cell);
                    k->setVisible (true);
                }
            }
        }
    }

    std::function<juce::String()> phonesUrl;      // the players' web page (shown on the panel)
    std::function<juce::String()> oscStatus;      // the OSC control surface: where it listens
    std::function<std::vector<BridgeDesigner::Bridge>()> meterBridges;    // the meter bridges in INTERFACE's list (serial, name)

    void refresh()
    {
        const juce::ScopedValueSetter<bool> u (updating, true);
        auto put = [] (juce::Slider& k, double v) { if (! k.isMouseButtonDown() && std::abs (k.getValue() - v) > 1.0e-4) k.setValue (v, juce::dontSendNotification); };
        for (int s = 0; s < sources.size(); ++s)
        {
            sources[s]->setToggleState (twain.source.load() == s, juce::dontSendNotification);
            if (s == TwainNode::ext1 || s == TwainNode::ext2) sources[s]->setButtonText (twain.sourceName (s, true));
        }
        for (int s = 0; s < speakerButtons.size(); ++s) speakerButtons[s]->setToggleState (twain.speakers.load() == s, juce::dontSendNotification);
        for (int m = 0; m < meterButtons.size(); ++m) meterButtons[m]->setToggleState (twain.meterShows.load() == m, juce::dontSendNotification);
        dim.setToggleState (twain.dim.load(), juce::dontSendNotification);
        mute.setToggleState (twain.mute.load(), juce::dontSendNotification);
        mono.setToggleState (twain.mono.load(), juce::dontSendNotification);
        put (level, twain.monitorLevel.load() <= 0.0f ? -60.0 : juce::Decibels::gainToDecibels (twain.monitorLevel.load()));
        put (talkLevel, twain.talkLevel.load());
        for (int f = 0; f < TwainNode::numFeeds; ++f)
        {
            auto& fd = twain.feeds[(size_t) f];
            for (int c = 0; c < TwainNode::numCues; ++c) put (*cells[f * TwainNode::numCues + c], fd.cue[c].load());
            put (*mixKnobs[f], fd.mixLevel.load());
            put (*clickKnobs[f], fd.clickLevel.load());
            put (*feedLevels[f], fd.level.load());
        }
        if (ticks % 20 == 0 || rowNames.isEmpty()) updateRowNames();
    }

private:
    /** The fold key at the end of CUE / HEADPHONES' title: a chevron, pointing the way it goes. */
    struct FoldButton : juce::Button
    {
        FoldButton() : juce::Button ("fold") {}
        bool folded = false;
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (juce::Colour (0xff17181a).brighter (down ? 0.25f : over ? 0.15f : 0.0f));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (TwainLookAndFeel::orange().withAlpha (over ? 1.0f : 0.8f));
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            const auto c = r.getCentre();
            const float d = folded ? -1.0f : 1.0f;        // (open: points left, it folds that way; folded: right)
            juce::Path p;
            p.startNewSubPath (c.x + 3.0f * d, c.y - 6.0f);
            p.lineTo (c.x - 3.0f * d, c.y);
            p.lineTo (c.x + 3.0f * d, c.y + 6.0f);
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    };

    std::vector<juce::Component*> cueComponents()
    {
        std::vector<juce::Component*> v;
        for (auto* k : cells) v.push_back (k);
        for (auto* k : mixKnobs) v.push_back (k);
        for (auto* k : clickKnobs) v.push_back (k);
        for (auto* k : feedLevels) v.push_back (k);
        return v;
    }

    /** Folded or opened: the window narrows to the control room (and its strip), or goes back to
        the width it had. (Full screen or maximised, it stays as it is.) */
    void foldChanged()
    {
        resized();
        repaint();
        auto* w = dynamic_cast<juce::ResizableWindow*> (getTopLevelComponent());
        if (w == nullptr || w == static_cast<juce::Component*> (this)) { windowFolded = -1; return; }
        const bool folded = twain.cueFolded.load();
        windowFolded = folded ? 1 : 0;
        if (w->isFullScreen() || w->isKioskMode()) return;
        auto* lim = w->getConstrainer();
        const int extra = w->getWidth() - getWidth();          // (the window's own frame)
        if (folded)
        {
            if (lim != nullptr) { openMinWidth = lim->getMinimumWidth(); openMaxWidth = lim->getMaximumWidth(); }
            openWidth = w->getWidth();
            const int width = 12 + 300 + 10 + foldedWidth + 12 + extra;
            if (lim != nullptr) { lim->setMinimumWidth (width); lim->setMaximumWidth (width); }
            w->setSize (width, w->getHeight());
        }
        else
        {
            if (lim != nullptr) { lim->setMaximumWidth (juce::jmax (openMaxWidth, 1000)); lim->setMinimumWidth (openMinWidth > 0 ? openMinWidth : 900); }
            w->setSize (juce::jmax (openWidth, openMinWidth, 900), w->getHeight());
        }
    }
    static constexpr int foldedWidth = 44;
    FoldButton foldButton;
    bool folded_ = false;
    int windowFolded = -1, openWidth = 1500, openMinWidth = 0, openMaxWidth = 10000;

    // a level, as a bar that fills: drag across it, double-click for its default
    void knob (juce::Slider& k, const juce::String& tip, std::function<void (double)> set, double lo, double hi, double dflt)
    {
        k.setSliderStyle (&k == &talkLevel ? juce::Slider::LinearHorizontal : juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k.setRange (lo, hi, 0.01);
        k.setDoubleClickReturnValue (true, dflt);
        k.onValueChange = [this, &k, set] { if (! updating) set (k.getValue()); };
        if (tip.isNotEmpty()) k.setTooltip (tip);
        addAndMakeVisible (k);
    }

    // an LED ladder: green, then amber from -12, red from -3
    static void drawMeter (juce::Graphics& g, juce::Rectangle<int> r, float v)
    {
        if (r.isEmpty()) return;
        g.setColour (juce::Colour (0xff0a0b0c));
        g.fillRoundedRectangle (r.toFloat(), 2.0f);
        const float db = juce::Decibels::gainToDecibels (v, -60.0f);
        const int leds = juce::jmax (6, r.getHeight() / 7);
        const float ledH = (float) (r.getHeight() - 4) / (float) leds;
        for (int i = 0; i < leds; ++i)
        {
            const float at = -60.0f + 63.0f * (float) (i + 1) / (float) leds;     // this LED's level
            const auto col = at > -3.0f ? juce::Colour (0xffe8442e) : at > -12.0f ? juce::Colour (0xffe8b02e) : juce::Colour (0xff5ccf5a);
            auto led = juce::Rectangle<float> ((float) r.getX() + 2.0f, (float) r.getBottom() - 2.0f - ledH * (float) (i + 1),
                                               (float) r.getWidth() - 4.0f, ledH - 1.5f);
            g.setColour (db >= at - 63.0f / (float) leds ? col : col.withAlpha (0.12f));
            g.fillRoundedRectangle (led, 1.0f);
        }
    }

    // a cue row is named after what's cabled into it
    void updateRowNames()
    {
        const auto was = rowNames;
        rowNames = twainCueNames (hub);
        rowNames.add ("MIX");
        rowNames.add ("CLICK");
        bool layoutChanged = was.size() != rowNames.size();
        for (int c = 0; c < TwainNode::numCues && ! layoutChanged; ++c)
            layoutChanged = was[c].contains ("nothing cabled") != rowNames[c].contains ("nothing cabled");
        if (layoutChanged) { resized(); repaint(); }
        for (int f = 0; f < TwainNode::numFeeds; ++f)
            for (int c = 0; c < TwainNode::numCues; ++c)
                cells[f * TwainNode::numCues + c]->setTooltip ("Cue " + rowNames[c] + " in headphone feed " + juce::String (f + 1)
                                                                + ". Right-click: pan");
    }

    juce::Rectangle<int> headerArea;
    partui::Key settingsKey { "Settings: the dim level, each speaker set's trim and what EXT 1 and EXT 2 are called", partui::Icon::settings, Colours::forPart ("twain") };

    partui::Key bridgeKey { "The meter bridge: which way up its screen is, how often it updates, how the tracks are laid out, how the meters move",
                            partui::Icon::meters, Colours::forPart ("twain") };

    /** The meter bridge's settings (how it draws; what it shows is the METER BRIDGE keys'). Every
        bridge takes them at once. */
    void showBridgeSettings()
    {
        struct Panel : juce::Component
        {
            explicit Panel (TwainNode::BridgeSettings& b, std::function<void()> design) : bs (b)
            {
                designPages.setButtonText ("Design its pages...");
                designPages.setTooltip ("Lay out each bridge's HAWTHORNE, WHITMAN and TIME pages yourself: meters, a big VU, the tape counter, markers, a scope");
                designPages.onClick = design;
                addAndMakeVisible (designPages);
                auto combo = [this] (juce::ComboBox& c, const juce::StringArray& items, int selected, std::function<void (int)> f, const juce::String& tip)
                {
                    c.addItemList (items, 1);
                    c.setSelectedItemIndex (selected, juce::dontSendNotification);
                    c.onChange = [&c, f, this] { f (c.getSelectedItemIndex()); ++bs.rev; };
                    c.setTooltip (tip);
                    addAndMakeVisible (c);
                };
                const int rot = bs.rotate.load();
                combo (rotate, { "Normal", "On its side (90)", "Upside down (180)", "On its other side (270)" }, rot / 90,
                       [this] (int i) { bs.rotate = i * 90; }, "Which way up the bridge's screen is mounted");
                const int rate = bs.rate.load();
                combo (rate15, { "15 a second", "30 a second", "60 a second" }, rate <= 15 ? 0 : rate <= 30 ? 1 : 2,
                       [this] (int i) { bs.rate = i == 0 ? 15 : i == 1 ? 30 : 60; },
                       "How often the meters move. 60 is smoothest; 15 is lightest on the network (Wi-Fi)");
                combo (rows, { "By itself (one row up to 40 tracks)", "One row", "Two rows", "Three rows" }, bs.rows.load(),
                       [this] (int i) { bs.rows = i; }, "How the tracks are laid out on the screen");
                combo (speed, { "Peak (instant, falls back)", "VU (300 ms, both ways)" }, bs.speed.load(),
                       [this] (int i) { bs.speed = i; }, "How the bars move: as a peak meter or as a VU");
                const float h = bs.hold.load();
                combo (hold, { "None", "1.5 s", "3 s", "10 s" }, h <= 0.0f ? 0 : h <= 1.6f ? 1 : h <= 3.1f ? 2 : 3,
                       [this] (int i) { bs.hold = i == 0 ? 0.0f : i == 1 ? 1.5f : i == 2 ? 3.0f : 10.0f; }, "How long each bar's peak stays lit");
                mains.setButtonText ("Show the master / main pair");
                mains.setToggleState (bs.mains.load(), juce::dontSendNotification);
                mains.onClick = [this] { bs.mains = mains.getToggleState(); ++bs.rev; };
                clock.setButtonText ("The tape time in the bridge's top bar");
                clock.setToggleState (bs.clock.load(), juce::dontSendNotification);
                clock.onClick = [this] { bs.clock = clock.getToggleState(); ++bs.rev; };
                for (auto* t : { &mains, &clock }) addAndMakeVisible (t);
                setSize (520, 330);
            }
            void paint (juce::Graphics& g) override
            {
                g.fillAll (Colours::panel);
                g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
                g.setColour (Colours::forPart ("twain"));
                g.drawText ("SCREEN", 18, 10, 200, 20, juce::Justification::centredLeft);
                g.drawText ("METERS", 18, 112, 200, 20, juce::Justification::centredLeft);
                g.setFont (juce::Font (juce::FontOptions (13.0f)));
                g.setColour (Colours::text);
                for (auto [c, text] : { std::pair<juce::Component*, const char*> (&rotate, "Mounted"), std::pair<juce::Component*, const char*> (&rate15, "Updates"),
                                        std::pair<juce::Component*, const char*> (&rows, "Track layout"), std::pair<juce::Component*, const char*> (&speed, "Meters move"),
                                        std::pair<juce::Component*, const char*> (&hold, "Peak hold") })
                    g.drawText (text, 18, c->getY(), 130, c->getHeight(), juce::Justification::centredLeft);
                g.setColour (Colours::textDim);
                g.setFont (juce::Font (juce::FontOptions (12.0f)));
                g.drawText ("What it shows (Hawthorne, WHITMAN, the time) is TWAIN's METER BRIDGE keys.", 18, getHeight() - 28, getWidth() - 36, 18,
                            juce::Justification::centredLeft);
            }
            void resized() override
            {
                rotate.setBounds (150, 36, 260, 24);
                rate15.setBounds (150, 66, 260, 24);
                rows.setBounds (150, 138, 300, 24);
                speed.setBounds (150, 168, 300, 24);
                hold.setBounds (150, 198, 160, 24);
                mains.setBounds (150, 230, 340, 24);
                clock.setBounds (150, 258, 340, 24);
                designPages.setBounds (getWidth() - 200, 10, 182, 26);
            }
            TwainNode::BridgeSettings& bs;
            juce::ComboBox rotate, rate15, rows, speed, hold;
            juce::ToggleButton mains, clock;
            juce::TextButton designPages;
        };
        melville::showPanel (std::make_unique<Panel> (twain.bridge, [this] { showDesigner(); }), "METER BRIDGE settings", "twain");
    }

    void showDesigner()
    {
        melville::showPanel (std::make_unique<BridgeDesigner> (twain, meterBridges ? meterBridges() : std::vector<BridgeDesigner::Bridge>()),
                             "METER BRIDGE pages", "twain");
    }

    /** TWAIN's settings: how far DIM (and talkback) takes the monitor down, each speaker set's trim
        (to match them), and where the phones page is. */
    void showSettings()
    {
        struct Panel : juce::Component
        {
            Panel (TwainNode& t, std::function<juce::String()> url, std::function<juce::String()> osc)
                : twain (t), phonesUrl (std::move (url)), oscStatus (std::move (osc))
            {
                auto setUp = [this] (juce::Slider& sl, double lo, double hi, double v, std::function<void (double)> f)
                {
                    sl.setSliderStyle (juce::Slider::LinearHorizontal);
                    sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
                    sl.setRange (lo, hi, 0.5);
                    sl.setTextValueSuffix (" dB");
                    sl.setValue (v, juce::dontSendNotification);
                    sl.onValueChange = [&sl, f] { f (sl.getValue()); };
                    addAndMakeVisible (sl);
                };
                setUp (dim, -40.0, -6.0, juce::Decibels::gainToDecibels (twain.dimLevel.load(), -40.0f), [this] (double v) { twain.dimLevel = juce::Decibels::decibelsToGain ((float) v); });
                dim.setDoubleClickReturnValue (true, -20.0);
                for (int k = 0; k < TwainNode::numSpeakers; ++k)
                {
                    auto& sl = trims[(size_t) k];
                    setUp (sl, -12.0, 6.0, juce::Decibels::gainToDecibels (twain.speakerTrim[k].load(), -12.0f), [this, k] (double v) { twain.speakerTrim[k] = juce::Decibels::decibelsToGain ((float) v); });
                    sl.setDoubleClickReturnValue (true, 0.0);
                }
                for (int e = 0; e < 2; ++e)
                {
                    auto& ed = names[(size_t) e];
                    ed.setText (twain.customExtName (e), juce::dontSendNotification);
                    ed.setTextToShowWhenEmpty ("EXT " + juce::String (e + 1), Colours::textDim);
                    ed.setInputRestrictions (12);
                    ed.onTextChange = [this, e] { twain.setExtName (e, names[(size_t) e].getText()); };
                    ed.setTooltip ("What EXT " + juce::String (e + 1) + " IN is called on TWAIN's buttons (a phone, the refs...). Empty: EXT " + juce::String (e + 1));
                    addAndMakeVisible (ed);
                }
                setSize (520, 350);
            }
            void paint (juce::Graphics& g) override
            {
                g.fillAll (Colours::panel);
                g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
                g.setColour (Colours::forPart ("twain"));
                g.drawText ("MONITOR", 18, 10, 200, 20, juce::Justification::centredLeft);
                g.drawText ("SPEAKER TRIMS", 18, 76, 200, 20, juce::Justification::centredLeft);
                g.drawText ("EXTERNAL INPUTS", 18, 200, 200, 20, juce::Justification::centredLeft);
                g.setFont (juce::Font (juce::FontOptions (13.0f)));
                g.setColour (Colours::text);
                g.drawText ("Dim (and talkback)", 18, dim.getY(), 140, dim.getHeight(), juce::Justification::centredLeft);
                for (int k = 0; k < TwainNode::numSpeakers; ++k)
                    g.drawText ("Speakers " + juce::String::charToString ((juce::juce_wchar) ('A' + k)), 18, trims[(size_t) k].getY(), 140, trims[(size_t) k].getHeight(), juce::Justification::centredLeft);
                for (int e = 0; e < 2; ++e)
                    g.drawText ("EXT " + juce::String (e + 1) + " IN is called", 18, names[(size_t) e].getY(), 140, names[(size_t) e].getHeight(), juce::Justification::centredLeft);
                g.setColour (Colours::textDim);
                g.setFont (juce::Font (juce::FontOptions (12.0f)));
                const auto url = phonesUrl ? phonesUrl() : juce::String();
                g.drawText (url.isNotEmpty() ? "Players set their own headphone mixes at " + url + " (same network)"
                                             : juce::String ("The phones page isn't running."),
                            18, getHeight() - 48, getWidth() - 36, 18, juce::Justification::centredLeft);
                if (oscStatus)
                    g.drawText ("Control surface (OSC, TouchOSC): " + oscStatus(), 18, getHeight() - 28, getWidth() - 36, 18, juce::Justification::centredLeft);
            }
            void resized() override
            {
                dim.setBounds (160, 36, getWidth() - 178, 26);
                for (int k = 0; k < TwainNode::numSpeakers; ++k) trims[(size_t) k].setBounds (160, 102 + 30 * k, getWidth() - 178, 26);
                for (int e = 0; e < 2; ++e) names[(size_t) e].setBounds (160, 226 + 30 * e, 180, 26);
            }
            TwainNode& twain;
            std::function<juce::String()> phonesUrl, oscStatus;
            juce::Slider dim;
            std::array<juce::Slider, TwainNode::numSpeakers> trims;
            std::array<juce::TextEditor, 2> names;
        };
        melville::showPanel (std::make_unique<Panel> (twain, phonesUrl, oscStatus), "TWAIN settings", "twain");
    }

    void timerCallback() override
    {
        // the meters fall back like a PPM
        auto fall = [] (float& shown, std::atomic<float>& peak) { shown = juce::jmax (peak.exchange (0.0f), shown * 0.8f); };
        fall (shownMonitor, twain.monitorPeak);
        if (isShowing() && (twain.cueFolded.load() ? 1 : 0) != windowFolded)
        {
            if (windowFolded < 0 && ! twain.cueFolded.load()) windowFolded = 0;   // (open, as it started: nothing to do)
            else foldChanged();
        }
        for (int f = 0; f < TwainNode::numFeeds; ++f) fall (shownFeed[(size_t) f], twain.feedPeak[(size_t) f]);
        repaint (monitorMeter.expanded (2));
        for (auto& m : feedMeters) repaint (m.expanded (2));
        if (++ticks % 4 == 0) { refresh(); repaint (headerArea); }   // (levels set on a phone, or in a session, show here)
        if (ticks % 20 == 0) repaint (feedsArea);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return;
        auto* c = e.eventComponent;
        if (auto* k = dynamic_cast<juce::Slider*> (c); k != nullptr && k->getProperties().contains ("cue"))
        {
            // a cue's pan in this feed
            const int f = k->getProperties()["feed"], cue = k->getProperties()["cue"];
            auto& pan = twain.feeds[(size_t) f].pan[cue];
            juce::PopupMenu m;
            m.addSectionHeader ("PAN");
            const std::pair<const char*, float> stops[] = { { "Left", -1.0f }, { "Half left", -0.5f }, { "Centre", 0.0f }, { "Half right", 0.5f }, { "Right", 1.0f } };
            for (auto& [name, v] : stops)
                m.addItem (name, true, std::abs (pan.load() - v) < 0.01f, [&pan, v = v] { pan = v; });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (k));
        }
        else if (c == &dim)
        {
            juce::PopupMenu m;
            for (int db : { -10, -15, -20, -30, -40 })
                m.addItem (juce::String (db) + " dB", true, std::abs (juce::Decibels::gainToDecibels (twain.dimLevel.load()) - (float) db) < 0.5f,
                           [this, db] { twain.dimLevel = juce::Decibels::decibelsToGain ((float) db); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&dim));
        }
        else
            for (int s = 0; s < speakerButtons.size(); ++s)
                if (c == speakerButtons[s])
                {
                    juce::PopupMenu m;
                    m.addSectionHeader ("SPEAKERS " + speakerButtons[s]->getButtonText() + " TRIM");
                    for (int db : { 0, -1, -2, -3, -4, -6, -8, -10, -12 })
                        m.addItem (juce::String (db) + " dB", true, std::abs (juce::Decibels::gainToDecibels (twain.speakerTrim[s].load()) - (float) db) < 0.25f,
                                   [this, s, db] { twain.speakerTrim[s] = juce::Decibels::decibelsToGain ((float) db); });
                    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (speakerButtons[s]));
                }
    }

    TwainLookAndFeel lnf;
    Hub& hub;
    TwainNode& twain;
    bool updating = false;
    int ticks = 0;
    static constexpr int rowLabelW = 230;

    juce::OwnedArray<juce::TextButton> sources, speakerButtons, meterButtons;
    juce::Slider level, talkLevel;
    juce::TextButton dim { "DIM" }, mute { "MUTE" }, mono { "MONO" }, talk { "TALK" };
    juce::OwnedArray<juce::Slider> cells, mixKnobs, clickKnobs, feedLevels;

    juce::Rectangle<int> roomArea, feedsArea, sourceCaption, speakerCaption, talkCaption, meterCaption, monitorMeter;
    std::vector<juce::Rectangle<int>> rowAreas, colHeads, feedMeters;
    juce::StringArray rowNames;
    std::vector<int> shownRows;                     // the rows drawn: cue inputs with something cabled, then MIX and CLICK
    bool cueEmpty (int c) const { return c < rowNames.size() && rowNames[c].contains ("nothing cabled"); }
    float shownMonitor = 0.0f;
    std::array<float, TwainNode::numFeeds> shownFeed {};
};

} // namespace melville
