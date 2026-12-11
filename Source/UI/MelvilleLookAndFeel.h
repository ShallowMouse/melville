#pragma once

// MELVILLE's look: PEQUOD's charcoal and Courier Prime, with a verdigris accent (the
// colour of old ship's brass) so it reads as the hub rather than one of the parts.

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

namespace melville
{

/** How far a screw's slot is turned: as random as screws done up by hand, but the same each time
    that screw is drawn (from where it is, and a seed). */
inline float screwTurn (juce::Point<float> c, float seed = 0.0f)
{
    auto h = (uint32_t) (juce::roundToInt (c.x * 3.0f) * 73856093) ^ (uint32_t) (juce::roundToInt (c.y * 3.0f) * 19349663)
           ^ (uint32_t) (juce::roundToInt (seed * 1000.0f) * 83492791);
    h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16;
    return (float) (h & 0xffff) / 65536.0f * juce::MathConstants<float>::pi;
}


namespace Colours
{
    const juce::Colour bg       { 0xff17191b };
    const juce::Colour panel    { 0xff212427 };
    const juce::Colour panelHi  { 0xff2b2f33 };
    const juce::Colour line     { 0xff3a3d40 };
    const juce::Colour accent   { 0xff5fa8a0 };     // verdigris
    const juce::Colour accentLo { 0xff2f5753 };
    const juce::Colour text     { 0xffede6d6 };
    const juce::Colour textDim  { 0xff8f8a80 };
    const juce::Colour lampOff  { 0xff3a3a3a };
    const juce::Colour warn     { 0xffc0503a };

    // each part's own accent, for its button and its block in the patchbay
    inline juce::Colour forPart (const juce::String& id)
    {
        if (id == "hawthorne") return juce::Colour (0xffe0a82e);   // mustard
        if (id == "emerson")   return juce::Colour (0xffe6d8b0);   // cream
        if (id == "whitman")   return juce::Colour (0xff7fb0d6);   // ink blue
        if (id == "thoreau")   return juce::Colour (0xff9fbf62);   // moss green
        if (id.startsWith ("pequod")) return juce::Colour (0xffa8443a);   // IRVING (each of them): oxblood
        if (id == "twain")     return juce::Colour (0xffd9875a);   // riverboat red-orange: the control room
        if (id.startsWith ("sidecar")) return juce::Colour (0xff9cc0c4);   // pale ink: WHITMAN's little brother
        if (id == "alcott")    return juce::Colour (0xffb27fc0);   // plum: the instrument rack
        if (id == "poe")       return juce::Colour (0xff4ec3dc);   // lamp cyan: the step sequencer
        if (id == "midi")      return juce::Colour (0xff3a3936);   // charcoal: a MIDI patch bay of the early eighties
        if (id == "interface") return juce::Colour (0xffbdbdbd);
        if (id == "network")   return juce::Colour (0xff8fa6bd);   // steel blue
        if (id == "asio")      return juce::Colour (0xff8a8fb2);   // slate violet: MELVILLE ASIO, the other program
        return accent;                                             // the links
    }
}

class MelvilleLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MelvilleLookAndFeel()
    {
        mono = juce::Typeface::createSystemTypefaceFor (BinaryData::CourierPrimeRegular_ttf, BinaryData::CourierPrimeRegular_ttfSize);
        monoBold = juce::Typeface::createSystemTypefaceFor (BinaryData::CourierPrimeBold_ttf, BinaryData::CourierPrimeBold_ttfSize);

        setColour (juce::ResizableWindow::backgroundColourId, Colours::bg);
        setColour (juce::TextButton::buttonColourId, Colours::panelHi);
        setColour (juce::TextButton::buttonOnColourId, Colours::accentLo);
        setColour (juce::TextButton::textColourOffId, Colours::text);
        setColour (juce::TextButton::textColourOnId, Colours::text);
        setColour (juce::ComboBox::backgroundColourId, Colours::panelHi);
        setColour (juce::ComboBox::textColourId, Colours::text);
        setColour (juce::ComboBox::outlineColourId, Colours::line);
        setColour (juce::ComboBox::arrowColourId, Colours::accent);
        setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Colours::accentLo);
        setColour (juce::PopupMenu::textColourId, Colours::text);
        setColour (juce::Label::textColourId, Colours::text);
        setColour (juce::ScrollBar::thumbColourId, Colours::line);
        setColour (juce::TooltipWindow::backgroundColourId, Colours::panelHi);
        setColour (juce::TooltipWindow::textColourId, Colours::text);
        setColour (juce::DocumentWindow::textColourId, Colours::text);
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        // Courier Prime for anything not given a typeface; a named one (the bar's and POE's
        // early-80s grotesque, Eighties.h) as named
        const auto name = f.getTypefaceName();
        if (name == juce::Font::getDefaultSansSerifFontName() || name == juce::Font::getDefaultSerifFontName()
             || name == juce::Font::getDefaultMonospacedFontName() || name.isEmpty())
            return f.isBold() ? monoBold : mono;
        return LookAndFeel_V4::getTypefaceForFont (f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    {
        return juce::Font (juce::FontOptions (juce::jmin (14.0f, (float) h * 0.5f), juce::Font::bold));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bgColour, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = b.getToggleState() ? findColour (juce::TextButton::buttonOnColourId) : bgColour;
        if (down) c = c.brighter (0.15f); else if (over) c = c.brighter (0.07f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (b.getToggleState() ? Colours::accent : Colours::line);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

private:
    juce::Typeface::Ptr mono, monoBold;
};

} // namespace melville
