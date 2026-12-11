// MELVILLE: Hawthorne, EMERSON, WHITMAN, FULLER and PEQUOD Host as one program.
//
// MELVILLE owns the audio interface and runs every part from its own audio callback,
// with a patchbay between them (Core/Hub.h). Each part keeps its own window and look;
// the MELVILLE bar opens them, the patchbay and the interface settings. Closing a
// part's window only hides it: the part keeps running. Closing the bar quits.

#include "UI/GpuDrawing.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Core/Hub.h"
#include "Parts/Parts.h"
#include "UI/MelvilleLookAndFeel.h"
#include "../Shared/Eighties.h"
#include "../Shared/EraBar.h"
#include "UI/NearestTooltips.h"
#include "UI/PatchbayView.h"
#include "UI/Taskbar.h"
#include "UI/WindowFrame.h"
#include "UI/ClockWindow.h"
#include "UI/TwainWindow.h"
#include "UI/SidecarWindow.h"
#include "UI/PhonesServer.h"
#include "UI/OscControl.h"
#include "Core/NetworkNode.h"
#include "Core/AsioNode.h"
#include "Updater.h"
#include "Hosted/MelvilleHosted.h"

namespace melville
{

//==============================================================================
/** A part's own window. */
static juce::Image loadIcon (const juce::String& id, int px = 128)
{
    const void* data = nullptr; int size = 0;
    if (id == "hawthorne") { data = BinaryData::HAWTHORNE_png;     size = BinaryData::HAWTHORNE_pngSize; }
    if (id == "emerson")   { data = BinaryData::EMERSON_png;       size = BinaryData::EMERSON_pngSize; }
    if (id == "whitman")   { data = BinaryData::WHITMAN_png;       size = BinaryData::WHITMAN_pngSize; }
    if (id == "thoreau")   { data = BinaryData::FULLER_png;       size = BinaryData::FULLER_pngSize; }
    if (id.startsWith ("pequod")) { data = BinaryData::IRVING_png;        size = BinaryData::IRVING_pngSize; }      // IRVING
    if (id == "melville")  { data = BinaryData::MELVILLE_png;      size = BinaryData::MELVILLE_pngSize; }
    if (id == "twain")
    {
        // TWAIN's mark, drawn: a T whose bar is a pair of speakers and whose stem ends in headphones
        juce::Image img (juce::Image::ARGB, px, px, true);
        juce::Graphics g (img);
        const float s = (float) px;
        const auto orange = Colours::forPart ("twain");
        g.setColour (juce::Colour (0xff1c1d1f));
        g.fillRoundedRectangle (0.0f, 0.0f, s, s, s * 0.16f);
        g.setColour (orange);
        g.fillRoundedRectangle (s * 0.16f, s * 0.22f, s * 0.68f, s * 0.11f, s * 0.03f);        // the bar
        for (float cx : { 0.24f, 0.76f })
        {
            g.setColour (juce::Colour (0xff1c1d1f));
            g.fillEllipse (juce::Rectangle<float> (s * 0.26f, s * 0.26f).withCentre ({ s * cx, s * 0.275f }));
            g.setColour (orange);
            g.drawEllipse (juce::Rectangle<float> (s * 0.24f, s * 0.24f).withCentre ({ s * cx, s * 0.275f }), s * 0.035f);   // a speaker
            g.fillEllipse (juce::Rectangle<float> (s * 0.08f, s * 0.08f).withCentre ({ s * cx, s * 0.275f }));
        }
        g.fillRect (s * 0.455f, s * 0.33f, s * 0.09f, s * 0.36f);                                // the stem
        juce::Path band;                                                                         // headphones
        band.addCentredArc (s * 0.5f, s * 0.80f, s * 0.17f, s * 0.13f, 0.0f, -1.3f, 1.3f, true);
        g.strokePath (band, juce::PathStrokeType (s * 0.04f));
        for (float cx : { 0.33f, 0.67f })
            g.fillRoundedRectangle (juce::Rectangle<float> (s * 0.09f, s * 0.14f).withCentre ({ s * cx, s * 0.84f }), s * 0.03f);
        return img;
    }
    if (id.startsWith ("sidecar"))
    {
        // the SIDECAR's mark, drawn: a little desk beside a bigger one - three fader slots on a sloping panel
        juce::Image img (juce::Image::ARGB, px, px, true);
        juce::Graphics g (img);
        const float s = (float) px;
        const auto ink = Colours::forPart ("sidecar");
        g.setColour (juce::Colour (0xff1c1d1f));
        g.fillRoundedRectangle (0.0f, 0.0f, s, s, s * 0.16f);
        juce::Path desk;
        desk.addQuadrilateral (s * 0.16f, s * 0.78f, s * 0.84f, s * 0.78f, s * 0.74f, s * 0.26f, s * 0.26f, s * 0.26f);
        g.setColour (ink.withAlpha (0.25f));
        g.fillPath (desk);
        g.setColour (ink);
        g.strokePath (desk, juce::PathStrokeType (s * 0.035f));
        for (int k = 0; k < 3; ++k)
        {
            const float x = s * (0.36f + 0.14f * (float) k);
            g.fillRect (x - s * 0.012f, s * 0.40f, s * 0.024f, s * 0.30f);                    // a fader slot
            g.fillRoundedRectangle (x - s * 0.045f, s * (0.46f + 0.07f * (float) ((k + 1) % 3)), s * 0.09f, s * 0.05f, s * 0.01f);   // its cap
        }
        return img;
    }
    if (id == "alcott")
    {
        // ALCOTT's mark, drawn: a keyboard (two octaves' worth of keys) under a music-stand arch
        juce::Image img (juce::Image::ARGB, px, px, true);
        juce::Graphics g (img);
        const float s = (float) px;
        const auto plum = Colours::forPart ("alcott");
        g.setColour (juce::Colour (0xff1c1d1f));
        g.fillRoundedRectangle (0.0f, 0.0f, s, s, s * 0.16f);
        g.setColour (plum);
        juce::Path arch;
        arch.addCentredArc (s * 0.5f, s * 0.46f, s * 0.30f, s * 0.22f, 0.0f, -1.45f, 1.45f, true);
        g.strokePath (arch, juce::PathStrokeType (s * 0.045f));
        const juce::Rectangle<float> kb (s * 0.16f, s * 0.46f, s * 0.68f, s * 0.34f);
        g.fillRoundedRectangle (kb, s * 0.03f);
        const int whites = 7;
        const float kw = kb.getWidth() / (float) whites;
        g.setColour (juce::Colour (0xff1c1d1f));
        for (int k = 1; k < whites; ++k)
            g.fillRect (kb.getX() + kw * (float) k - s * 0.006f, kb.getY(), s * 0.012f, kb.getHeight());
        for (int k : { 1, 2, 4, 5, 6 })
            g.fillRect (kb.getX() + kw * (float) k - kw * 0.3f, kb.getY(), kw * 0.6f, kb.getHeight() * 0.58f);
        return img;
    }
    if (id == "poe")
    {
        // POE's mark, drawn like the others' letters out of their gear: a P, its stem a column
        // of step knobs, its bowl a sequencer panel with a row of step lamps (one lit)
        juce::Image img (juce::Image::ARGB, px, px, true);
        juce::Graphics g (img);
        const float s = (float) px;
        const auto cyan = Colours::forPart ("poe");
        g.setColour (juce::Colour (0xff1c1d1f));
        g.fillRoundedRectangle (0.0f, 0.0f, s, s, s * 0.16f);
        const float line = s * 0.035f;

        juce::Path bowl;                                         // the bowl: a panel with a rounded end
        const float bx = s * 0.40f, by = s * 0.16f, bh = s * 0.40f, bw = s * 0.36f, r = bh * 0.5f;
        bowl.startNewSubPath (bx, by);
        bowl.lineTo (bx + bw - r, by);
        bowl.addCentredArc (bx + bw - r, by + r, r, r, 0.0f, 0.0f, juce::MathConstants<float>::pi, false);
        bowl.lineTo (bx, by + bh);
        g.setColour (cyan);
        g.strokePath (bowl, juce::PathStrokeType (line));
        for (int k = 0; k < 4; ++k)                              // its step lamps
        {
            const auto c = juce::Point<float> (s * (0.47f + 0.075f * (float) k), by + bh * 0.5f);
            g.setColour (k == 1 ? juce::Colour (0xffff4a2e) : cyan.withAlpha (0.4f));
            g.fillEllipse (juce::Rectangle<float> (s * 0.05f, s * 0.05f).withCentre (c));
        }

        const auto stem = juce::Rectangle<float> (s * 0.22f, s * 0.16f, s * 0.18f, s * 0.70f);     // the stem: a column of knobs
        g.setColour (cyan);
        g.drawRoundedRectangle (stem, s * 0.03f, line);
        for (int k = 0; k < 4; ++k)
        {
            const auto c = juce::Point<float> (stem.getCentreX(), stem.getY() + stem.getHeight() * (0.14f + 0.24f * (float) k));
            const float kr = s * 0.045f;
            g.setColour (cyan.withMultipliedBrightness (0.45f));
            g.fillEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c));
            g.setColour (cyan);
            g.drawEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c), s * 0.012f);
            const float a = -2.2f + 1.3f * (float) k;
            g.drawLine (c.x, c.y, c.x + std::sin (a) * kr, c.y - std::cos (a) * kr, s * 0.015f);
        }
        return img;
    }
    if (data == nullptr) return {};
    // scaled down once, so the bar draws it crisply and cheaply
    auto big = juce::ImageCache::getFromMemory (data, size);
    return big.isValid() ? big.rescaled (px, px, juce::Graphics::highResamplingQuality) : big;
}

/** One of MELVILLE's own windows (patchbay, interface): closing hides it. */
class ToolWindow : public juce::DocumentWindow
{
public:
    explicit ToolWindow (const juce::String& name) : DocumentWindow (name, Colours::bg, DocumentWindow::allButtons) {}
    ~ToolWindow() override { gpuDrawing.detach(); }
    void closeButtonPressed() override { setVisible (false); }
    // (on the graphics card, on a Mac: attached once it has its content and is shown)
    void visibilityChanged() override
    {
        DocumentWindow::visibilityChanged();
        if (isVisible() && ! gpuDrawing.isAttached())
            if (auto* c = getContentComponent()) gpuDrawing.attach (*c);
    }
    melville::gpu::Attachment gpuDrawing;
};

class PartWindow : public juce::DocumentWindow
{
public:
    explicit PartWindow (PartUI& p)
        : DocumentWindow (juce::String (juce::CharPointer_UTF8 ("MELVILLE \xc2\xb7 ")) + p.title, p.background, DocumentWindow::allButtons), part (p)
    {
        if (part.lookAndFeel != nullptr) setLookAndFeel (part.lookAndFeel.get());
        // MELVILLE's own window bar, in the part's colour
        frameWindow (*this, part.content.get(), false, part.title, Colours::forPart (part.id), loadIcon (part.id, 64));
        setResizable (true, false);
        setResizeLimits (part.minWidth, part.minHeight + WindowTitleBar::height, 10000, 10000);
        centreWithSize (juce::jmax (getWidth(), part.minWidth), juce::jmax (getHeight(), part.minHeight));
        if (auto* c = getContentComponent()) gpuDrawing.attach (*c);
    }

    ~PartWindow() override
    {
        gpuDrawing.detach();
        clearContentComponent();
        setLookAndFeel (nullptr);
    }

    melville::gpu::Attachment gpuDrawing;

    void show()
    {
        if (! isVisible())
        {
            setVisible (true);
            if (part.fullScreen && ! opened) setFullScreen (true);
            opened = true;
        }
        if (isMinimised()) setMinimised (false);
        toFront (true);
    }

    // closing a part sends it down to its taskbar button (it keeps running and keeps its place)
    void closeButtonPressed() override { setMinimised (true); }

private:
    PartUI& part;
    bool opened = false;
};

//==============================================================================
/** One tile on the MELVILLE bar: a part's own icon (or a drawn one), its name, and a lamp. */
class Tile : public juce::Button
{
public:
    Tile (const juce::String& name, juce::Image icon, juce::Colour colour)
        : juce::Button (name), image (std::move (icon)), accent (colour)
    {
        setTooltip (name);
    }

    std::function<void (juce::Graphics&, juce::Rectangle<float>)> drawIcon;   // when there's no image
    std::function<bool()> isLit;                                               // the lamp (none if empty)
    std::function<std::vector<bool>()> lamps;                                  // or a lamp per instance (IRVING)
    std::function<void()> onRightClick;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
        juce::Button::mouseDown (e);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        // greyed out when there's nothing to do (UPDATE with no update)
        if (! isEnabled()) { g.beginTransparencyLayer (0.3f); over = down = false; }
        paintTile (g, over, down);
        if (! isEnabled()) g.endTransparencyLayer();
    }

    void paintTile (juce::Graphics& g, bool over, bool down)
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        const auto era = partui::era();
        if (over || down)
        {
            g.setColour (juce::Colours::white.withAlpha (down ? 0.09f : 0.05f));
            g.fillRoundedRectangle (r, era == partui::Era::today ? 10.0f : era == partui::Era::tens ? 0.0f : 2.0f);
        }

        auto iconArea = r.removeFromTop (r.getHeight() - 26.0f).reduced (6.0f);
        const float side = juce::jmin (iconArea.getWidth(), iconArea.getHeight());
        iconArea = iconArea.withSizeKeepingCentre (side, side);
        if (image.isValid())
            g.drawImage (image, iconArea, juce::RectanglePlacement::centred);
        else if (drawIcon)
            drawIcon (g, erabar::drawIconBadge (g, era, iconArea));      // (MELVILLE's own icons, in the theme's dress)

        g.setColour (over ? accent.brighter (0.2f) : accent);
        g.setFont (erabar::label (era, 11.0f));
        g.drawFittedText (getName().toUpperCase(), r.removeFromTop (14.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);

        // its LEDs, in the part's colour
        if (lamps)
        {
            const auto on = lamps();
            auto row = r.removeFromTop (10.0f);
            const float pitch = 10.0f, x0 = row.getCentreX() - pitch * (float) (on.size() - 1) * 0.5f;
            for (size_t k = 0; k < on.size(); ++k)
                erabar::drawLamp (g, era, { x0 + pitch * (float) k, row.getCentreY() }, on[k], accent);
        }
        else if (isLit)
            erabar::drawLamp (g, era, r.removeFromTop (10.0f).getCentre(), isLit(), accent);
    }

private:
    juce::Image image;
    juce::Colour accent;
};


//==============================================================================
/** MELVILLE's transport on the bar: RTZ, REW, FFW, STOP, PLAY, REC, the counter and the
    tempo. It drives Hawthorne (the clock), whose own keys show the same thing. */
class TransportStrip : public juce::Component, private juce::Timer
{
public:
    TransportStrip()
    {
        for (int k = 0; k < numKeys; ++k)
        {
            auto* b = keys.add (new Key ((Kind) k));
            addAndMakeVisible (b);
        }
        keys[rtz]->onClick  = [] { melville::returnToZero(); };
        keys[stop]->onClick = [] { melville::stop(); };
        keys[play]->onClick = [] { melville::play(); };
        keys[rec]->onClick  = [] { melville::record(); };
        for (int k : { (int) rew, (int) ffw })
        {
            auto* b = keys[k];
            b->onStateChange = [b, k, held = false] () mutable
            {
                if (b->isDown() && ! held)       { held = true;  melville::wind (k == rew ? -1 : +1); }
                else if (! b->isDown() && held)  { held = false; melville::wind (0); }
            };
        }
        keys[rtz]->setTooltip ("Return to zero");
        keys[rew]->setTooltip ("Rewind (hold)");
        keys[ffw]->setTooltip ("Fast forward (hold)");
        keys[stop]->setTooltip ("Stop");
        keys[play]->setTooltip ("Play");
        keys[rec]->setTooltip ("Record (the armed tracks on Hawthorne)");

        tempo.setEditable (false, true, false);
        tempo.setJustificationType (juce::Justification::centred);
        tempo.setColour (juce::Label::textColourId, juce::Colours::transparentBlack);   // (the strip draws it in LEDs)
        tempo.setColour (juce::Label::backgroundWhenEditingColourId, Colours::panelHi);
        tempo.setColour (juce::Label::textWhenEditingColourId, Colours::text);
        tempo.setTooltip ("MELVILLE's tempo (also kept on the reel when one is loaded): double-click to type one, right-click for beats per bar and bar 1. "
                          "FULLER and IRVING follow it.");
        tempo.addMouseListener (this, false);
        tempo.onTextChange = [this]
        {
            const double b = tempo.getText().retainCharacters ("0123456789.").getDoubleValue();
            if (b >= 20.0 && b <= 400.0)
                {
                    auto& t = melville::transport();
                    melville::setTempo (b, t.beatsPerBar.load(), t.barOne.load());
                }
            refresh();
        };
        addAndMakeVisible (tempo);
        startTimerHz (20);
    }

    void paint (juce::Graphics& g) override
    {
        auto& t = melville::transport();
        // the counter, in red seven-segment LEDs: hours, minutes, seconds, frames
        const double rate = juce::jmax (1.0, t.reelRate.load());
        const double secs = (double) t.position.load() / rate;
        const int h = (int) (secs / 3600.0), m = (int) std::fmod (secs / 60.0, 60.0), sec = (int) std::fmod (secs, 60.0);
        const int fr = (int) (std::fmod (secs, 1.0) * 30.0);
        const auto text = juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (sec).paddedLeft ('0', 2)
                          + ":" + juce::String (fr).paddedLeft ('0', 2);
        const auto era = partui::era();
        auto c = counterArea.toFloat();
        auto sub = c.removeFromBottom (13.0f);
        erabar::drawReadout (g, era, text, c);

        juce::String line = t.available.load() && t.reelLoaded.load() ? juce::String ("TAPE") : juce::String ("CLOCK");
        if (t.bpm.load() > 0.0)
        {
            const double beats = ((double) t.position.load() - t.barOne.load()) / (rate * 60.0 / t.bpm.load());
            const int bpb = juce::jmax (1, t.beatsPerBar.load());
            // as Hawthorne counts: ... bar -2, bar -1 (the count-in), bar 1, bar 2 ... (no bar 0)
            const auto b = (juce::int64) std::floor (beats + 1.0e-9);
            const auto barIdx = b >= 0 ? b / bpb : -((-b + bpb - 1) / bpb);
            const int bar = (int) (barIdx + (barIdx >= 0 ? 1 : 0)), beat = (int) (b - barIdx * bpb) + 1;
            line = "BAR " + juce::String (bar) + "   BEAT " + juce::String (beat);
        }
        g.setFont (erabar::label (era, 9.5f));
        g.setColour (t.recording.load() ? eighties::red() : t.rolling.load() ? erabar::ink (era) : erabar::inkDim (era));
        g.drawText (line, sub, juce::Justification::centred);

        // the tempo, in the same display (the label over it only shows while it's typed into)
        g.setFont (erabar::label (era, 9.5f));
        g.setColour (erabar::inkDim (era));
        g.drawText (t.bpm.load() > 0.0 ? "TEMPO  " + juce::String (t.beatsPerBar.load()) + "/4" : juce::String ("TEMPO"),
                    tempoCaption, juce::Justification::centred);
        const auto tb = tempo.getBounds().toFloat();
        if (! tempo.isBeingEdited())
            erabar::drawReadout (g, era, t.bpm.load() > 0.0 ? juce::String (t.bpm.load(), 1) : juce::String ("---"), tb);
        else
            erabar::drawReadout (g, era, {}, tb);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() && ! counterArea.contains (e.getEventRelativeTo (this).getPosition())) return;
        auto& t = melville::transport();
        juce::ignoreUnused (t);
        const bool have = true;      // (MELVILLE keeps the tempo with or without a reel)
        const double bpm = t.bpm.load() > 0.0 ? t.bpm.load() : 120.0;
        const int bpb = juce::jmax (1, t.beatsPerBar.load());
        auto set = [] (double b, int n, double one) { melville::setTempo (b, n, juce::jmax (0.0, one)); };

        juce::PopupMenu m, sig;
        for (int n = 2; n <= 12; ++n)
            sig.addItem (juce::String (n) + "/4", have, n == bpb, [set, bpm, n] { set (bpm, n, melville::transport().barOne.load()); });
        m.addSubMenu ("Beats per bar", sig, have);
        m.addSeparator();
        m.addItem ("Bar 1 at the start of the tape", have && t.barOne.load() != 0.0, false, [set, bpm, bpb] { set (bpm, bpb, 0.0); });
        m.addItem ("Bar 1 here (where the tape is now)", have, false, [set, bpm, bpb]
                   { set (bpm, bpb, std::round ((double) melville::transport().position.load())); });
        const double ms = juce::jmax (1.0, t.reelRate.load()) * 0.001;
        m.addItem ("Bar 1 1 ms earlier", have, false, [set, bpm, bpb, ms] { set (bpm, bpb, melville::transport().barOne.load() - ms); });
        m.addItem ("Bar 1 1 ms later",   have, false, [set, bpm, bpb, ms] { set (bpm, bpb, melville::transport().barOne.load() + ms); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 16);
        for (auto* k : keys) { k->setBounds (r.removeFromLeft (40)); r.removeFromLeft (4); }
        r.removeFromLeft (8);
        counterArea = r.removeFromLeft (170);
        r.removeFromLeft (10);
        auto tr = r.removeFromLeft (84);
        tempoCaption = tr.removeFromBottom (13);
        tempo.setBounds (tr);
    }

    static constexpr int preferredWidth = 6 * 44 + 8 + 170 + 10 + 84;

private:
    enum Kind { rtz, rew, ffw, stop, play, rec, numKeys };

    struct Key : juce::Button
    {
        explicit Key (Kind k) : juce::Button ({}), kind (k) {}
        Kind kind;
        bool lit = false;
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            // the theme's key (PartHeader.h), lit in the transport's colours
            auto r = getLocalBounds().toFloat().reduced (2.0f, 1.0f);
            const auto role = kind == rec ? erabar::Role::rec : kind == play ? erabar::Role::play : kind == stop ? erabar::Role::stop : erabar::Role::wind;
            const auto colour = erabar::roleColour (role);
            r = partui::drawKey (g, r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), 40.0f)), lit, over, down, colour);
            g.setColour (lit ? partui::keyInk (true, over, isEnabled(), colour)
                             : kind == rec ? colour : partui::keyInk (false, false, isEnabled(), colour));
            auto a = r.withSizeKeepingCentre (14.0f, 14.0f);
            juce::Path p;
            auto tri = [&p] (juce::Rectangle<float> b, bool right)
            {
                if (right) p.addTriangle (b.getX(), b.getY(), b.getX(), b.getBottom(), b.getRight(), b.getCentreY());
                else       p.addTriangle (b.getRight(), b.getY(), b.getRight(), b.getBottom(), b.getX(), b.getCentreY());
            };
            switch (kind)
            {
                case rtz:  p.addRectangle (a.getX(), a.getY(), 3.0f, a.getHeight()); tri (a.withTrimmedLeft (4.0f), false); break;
                case rew:  tri (a.withWidth (7.0f), false); tri (a.withTrimmedLeft (7.0f), false); break;
                case ffw:  tri (a.withWidth (7.0f), true);  tri (a.withTrimmedLeft (7.0f), true); break;
                case stop: p.addRectangle (a.reduced (1.5f)); break;
                case play: tri (a.reduced (1.0f, 0.0f), true); break;
                case rec:  p.addEllipse (a.reduced (1.0f)); break;
                default: break;
            }
            g.fillPath (p);
        }
    };

    void refresh()
    {
        auto& t = melville::transport();
        const auto txt = t.bpm.load() > 0.0 ? juce::String (t.bpm.load(), 1) : juce::String ("--");
        if (! tempo.isBeingEdited() && tempo.getText() != txt) tempo.setText (txt, juce::dontSendNotification);
    }

    void timerCallback() override
    {
        auto& t = melville::transport();
        const bool rolling = t.rolling.load(), recording = t.recording.load();
        if (keys[play]->lit != rolling)  { keys[play]->lit = rolling;  keys[play]->repaint(); }
        if (keys[rec]->lit != recording) { keys[rec]->lit = recording; keys[rec]->repaint(); }
        const bool tape = t.available.load() && t.reelLoaded.load();
        for (auto* k : keys) k->setEnabled (tape || (k != keys[rec] && k != keys[rew] && k != keys[ffw]));
        refresh();
        repaint (counterArea);
    }

    juce::OwnedArray<Key> keys;
    juce::Label tempo;
    juce::Rectangle<int> counterArea, tempoCaption;
};

//==============================================================================
/** The surfaces MELVILLE talks to: one row each, with its type, name, address, its firmware (and
    whether it's paired, or an update is going) and when it was last heard from. Under it the ones
    it has heard from that aren't on the list yet. */
class DeviceList : public juce::Component, public juce::ListBoxModel
{
public:
    using Device = melville::OscControl::Device;

    std::function<void (int row)> onChosen;        // double-click / Enter: edit it

    DeviceList()
    {
        box.setModel (this);
        box.setRowHeight (24);
        box.setColour (juce::ListBox::backgroundColourId, Colours::panel);
        box.setColour (juce::ListBox::outlineColourId, Colours::line);
        box.setOutlineThickness (1);
        addAndMakeVisible (box);
    }

    void setDevices (std::vector<Device> d) { devices = std::move (d); box.updateContent(); box.repaint(); }
    const std::vector<Device>& getDevices() const { return devices; }
    int chosen() const { return box.getSelectedRow(); }
    void resized() override { box.setBounds (getLocalBounds()); }

    int getNumRows() override { return (int) devices.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) devices.size())) return;
        const auto& d = devices[(size_t) row];
        if (selected) { g.setColour (Colours::accent.withAlpha (0.18f)); g.fillRect (0, 0, w, h); }
        g.setColour (Colours::line);
        g.drawHorizontalLine (h - 1, 0.0f, (float) w);
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (8, 0);
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.setColour (Colours::accent);
        g.drawText (melville::OscControl::deviceTypeName (d.type), r.removeFromLeft (92), juce::Justification::centredLeft);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.setColour (Colours::text);
        g.drawText (d.name.isNotEmpty() ? d.name : d.host, r.removeFromLeft (150), juce::Justification::centredLeft);
        g.setColour (Colours::textDim);
        g.drawText (d.serial.isNotEmpty() ? d.serial : d.host, r.removeFromLeft (112), juce::Justification::centredLeft);
        juce::String heard;
        auto* o = melville::OscControl::instance();
        if (o != nullptr) heard = o->lastHeard (d.host);
        g.setColour (heard.isEmpty() ? Colours::textDim : Colours::text);
        g.drawText (heard.isEmpty() ? "not heard from" : heard, r.removeFromRight (86), juce::Justification::centredRight);
        // the hardware: firmware, pairing, an update
        if (o != nullptr)
        {
            const auto [text, warn] = hardwareLine (*o, d);
            g.setColour (warn ? Colours::accent : Colours::textDim);
            g.drawText (text, r.reduced (6, 0), juce::Justification::centredLeft, true);
        }
    }

    /** What to say about a device's firmware: an update going, pairing, or the version (and a newer one). */
    static std::pair<juce::String, bool> hardwareLine (const melville::OscControl& o, const Device& listed)
    {
        // (the live entry: pairing changes it under the list's copy)
        Device d = listed;
        for (auto& live : o.getSettings().devices)
            if (live.host.equalsIgnoreCase (listed.host)) d = live;
        if (auto* u = o.updateFor (d.host)) return { u->describe(), u->getState() != melville::FirmwareUpload::done };
        if (const auto p = o.pairStatus (d.host); p.isNotEmpty() && p != "paired") return { p, true };
        const auto fw = o.firmwareOf (d.host);
        if (fw.isEmpty()) return { d.key.isNotEmpty() ? "paired" : juce::String(), false };
        juce::String line = "firmware " + fw;
        const auto carried = melville::OscControl::carriedFirmware (d.type);
        const bool newer = carried.version.isNotEmpty() && melville::versionOlder (fw, carried.version);
        if (d.key.isEmpty()) line << "  -  not paired";
        else if (newer) line << "  -  " << carried.version << " ready: UPDATE";
        return { line, newer || d.key.isEmpty() };
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { if (onChosen) onChosen (row); }
    void returnKeyPressed (int row) override { if (onChosen) onChosen (row); }

private:
    juce::ListBox box;
    std::vector<Device> devices;
};

/** A paired hardware box's network settings (its SETTINGS key in INTERFACE): its own address - from
    the router or fixed - and how it finds MELVILLE - by itself or at a fixed address - and its LCD's
    backlight. It asks the box what it has, and sends a change with the key the box gave at pairing.
    The box tries a network change for 30 s and keeps it only if it can still reach MELVILLE. */
class BoxSettingsPanel : public juce::Component, private juce::Timer
{
public:
    BoxSettingsPanel (juce::String boxSerial, juce::String boxName) : serial (std::move (boxSerial)), name (std::move (boxName))
    {
        auto caption = [this] (juce::Label& l, const juce::String& t)
        {
            l.setText (t, juce::dontSendNotification);
            l.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            l.setColour (juce::Label::textColourId, Colours::accent);
            addAndMakeVisible (l);
        };
        caption (addressCaption, "THIS BOX'S ADDRESS");
        caption (melvilleCaption, "FINDING MELVILLE");
        caption (otherCaption, "THE BOX");
        auto radio = [this] (juce::ToggleButton& b, const juce::String& t, int group)
        {
            b.setButtonText (t);
            b.setRadioGroupId (group);
            b.setClickingTogglesState (true);
            b.onClick = [this] { enableFields(); };
            addAndMakeVisible (b);
        };
        radio (dhcp, "From the router (DHCP)", 1);
        radio (fixedIp, "Fixed", 1);
        radio (findAuto, "By itself (it calls out on the network)", 2);
        radio (findFixed, "At a fixed address (for a network a call-out can't cross)", 2);
        for (auto* l : { &ipLabel, &maskLabel, &gwLabel, &dnsLabel, &melLabel })
        {
            l->setColour (juce::Label::textColourId, Colours::text);
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }
        ipLabel.setText ("Address", juce::dontSendNotification);
        maskLabel.setText ("Subnet mask", juce::dontSendNotification);
        gwLabel.setText ("Gateway", juce::dontSendNotification);
        dnsLabel.setText ("DNS", juce::dontSendNotification);
        melLabel.setText ("MELVILLE at", juce::dontSendNotification);
        for (auto* e : { &ip, &mask, &gateway, &dns, &melville })
        {
            e->setInputRestrictions (15, "0123456789.");
            e->setJustification (juce::Justification::centredLeft);
            addAndMakeVisible (e);
        }
        for (auto* l : { &ipNow, &melNow, &status, &keyLine })
        {
            l->setColour (juce::Label::textColourId, Colours::textDim);
            l->setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (l);
        }
        status.setJustificationType (juce::Justification::topLeft);
        status.setColour (juce::Label::textColourId, Colours::text);
        backlight.setButtonText ("LCD backlight");
        addAndMakeVisible (backlight);
        showKey.setButtonText ("SHOW");
        showKey.setTooltip ("The box's key: the password for the Arduino IDE's network upload (on for 10 minutes after the box "
                            "is switched on with its reset button held)");
        showKey.onClick = [this] { keyShown = ! keyShown; showKeyLine(); };
        addAndMakeVisible (showKey);
        apply.setButtonText ("APPLY");
        apply.onClick = [this] { send(); };
        addAndMakeVisible (apply);
        close.setButtonText ("CLOSE");
        close.onClick = [this] { if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0); };
        addAndMakeVisible (close);
        help.setText ("Leave both on their own unless the network needs it. A change to the network is tried for 30 s: if the box "
                      "can't reach MELVILLE with it, it goes back to what it had. Its reset button (GPIO12, held 5 s) also puts "
                      "it back to the router's address and finding MELVILLE by itself.", juce::dontSendNotification);
        help.setJustificationType (juce::Justification::topLeft);
        help.setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (help);

        dhcp.setToggleState (true, juce::dontSendNotification);
        findAuto.setToggleState (true, juce::dontSendNotification);
        showKeyLine();
        setControlsEnabled (false);
        status.setText ("Asking the box...", juce::dontSendNotification);
        ask();
        startTimer (250);
        setSize (560, 520);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (18, 14);
        auto field = [&r] (juce::Label& l, juce::TextEditor& e, juce::Label* note)
        {
            auto row = r.removeFromTop (26);
            row.removeFromLeft (24);
            l.setBounds (row.removeFromLeft (96));
            row.removeFromLeft (8);
            e.setBounds (row.removeFromLeft (140));
            if (note != nullptr) { row.removeFromLeft (10); note->setBounds (row); }
            r.removeFromTop (4);
        };
        addressCaption.setBounds (r.removeFromTop (22));
        auto row = r.removeFromTop (24);
        dhcp.setBounds (row.removeFromLeft (200));
        fixedIp.setBounds (row.removeFromLeft (100));
        r.removeFromTop (4);
        field (ipLabel, ip, &ipNow);
        field (maskLabel, mask, nullptr);
        field (gwLabel, gateway, nullptr);
        field (dnsLabel, dns, nullptr);
        r.removeFromTop (10);
        melvilleCaption.setBounds (r.removeFromTop (22));
        findAuto.setBounds (r.removeFromTop (24));
        findFixed.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        field (melLabel, melville, &melNow);
        r.removeFromTop (10);
        otherCaption.setBounds (r.removeFromTop (22));
        row = r.removeFromTop (24);
        backlight.setBounds (row.removeFromLeft (160));
        showKey.setBounds (row.removeFromRight (64).reduced (0, 1));
        row.removeFromRight (8);
        keyLine.setBounds (row);
        auto buttons = r.removeFromBottom (30);
        close.setBounds (buttons.removeFromRight (90));
        buttons.removeFromRight (8);
        apply.setBounds (buttons.removeFromRight (90));
        r.removeFromBottom (8);
        r.removeFromTop (8);
        help.setBounds (r.removeFromBottom (54));
        status.setBounds (r);
    }

    void paint (juce::Graphics& g) override { g.fillAll (Colours::bg); }

private:
    void ask()
    {
        if (auto* o = melville::OscControl::instance()) o->askBoxSettings (serial);
        askedAt = juce::Time::getMillisecondCounter();
    }

    void timerCallback() override
    {
        auto* o = melville::OscControl::instance();
        if (o == nullptr) return;
        const auto line = o->boxSettingsStatus (serial);
        if (const auto* n = o->boxSettings (serial))
        {
            if (! filled) { fill (*n); filled = true; setControlsEnabled (true); }
            ipNow.setText ("now " + n->nowIp, juce::dontSendNotification);
            melNow.setText (n->nowMelville.isNotEmpty() && n->nowMelville != "0.0.0.0" ? "talking to " + n->nowMelville : juce::String(),
                            juce::dontSendNotification);
        }
        else if (juce::Time::getMillisecondCounter() - askedAt > 3000u)
            ask();                                    // (no answer yet, or the box restarted: ask again)
        if (line.isNotEmpty()) status.setText (line, juce::dontSendNotification);
        else if (! filled) status.setText ("Asking the box... (is it switched on and on the network?)", juce::dontSendNotification);
        else status.setText ({}, juce::dontSendNotification);
        // (after a try, the box says what it has again)
        if (line.startsWith ("kept") || line.startsWith ("the box couldn't")) { if (! retold) { retold = true; filled = false; ask(); } }
        else retold = false;
    }

    void fill (const melville::BoxNetwork& n)
    {
        (n.fixedIp ? fixedIp : dhcp).setToggleState (true, juce::dontSendNotification);
        (n.fixedMelville ? findFixed : findAuto).setToggleState (true, juce::dontSendNotification);
        ip.setText (n.ip, false);
        mask.setText (n.mask, false);
        gateway.setText (n.gateway, false);
        dns.setText (n.dns, false);
        melville.setText (n.melvilleIp, false);
        backlight.setToggleState (n.backlight, juce::dontSendNotification);
        enableFields();
    }

    void setControlsEnabled (bool on)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &dhcp, &fixedIp, &findAuto, &findFixed, &backlight, &apply })
            c->setEnabled (on);
        enableFields();
        if (! on) for (auto* e : { &ip, &mask, &gateway, &dns, &melville }) e->setEnabled (false);
    }

    void enableFields()
    {
        const bool ready = apply.isEnabled();
        for (auto* e : { &ip, &mask, &gateway, &dns }) e->setEnabled (ready && fixedIp.getToggleState());
        melville.setEnabled (ready && findFixed.getToggleState());
    }

    void showKeyLine()
    {
        juce::String key;
        if (auto* o = melville::OscControl::instance())
            if (const auto* d = o->deviceWithSerial (serial)) key = d->key;
        keyLine.setText ("IDE upload password  " + (keyShown ? key : juce::String::repeatedString ("*", 12)), juce::dontSendNotification);
        showKey.setButtonText (keyShown ? "HIDE" : "SHOW");
    }

    void send()
    {
        auto* o = melville::OscControl::instance();
        if (o == nullptr) return;
        melville::BoxNetwork n;
        n.fixedIp = fixedIp.getToggleState();
        n.ip = ip.getText(); n.mask = mask.getText(); n.gateway = gateway.getText(); n.dns = dns.getText();
        n.fixedMelville = findFixed.getToggleState();
        n.melvilleIp = melville.getText();
        n.backlight = backlight.getToggleState();
        if (const auto why = o->sendBoxSettings (serial, n); why.isNotEmpty())
            status.setText ("Can't send them: " + why + ".", juce::dontSendNotification);
    }

    const juce::String serial, name;
    juce::Label addressCaption, melvilleCaption, otherCaption, ipLabel, maskLabel, gwLabel, dnsLabel, melLabel, ipNow, melNow, status, keyLine, help;
    juce::ToggleButton dhcp, fixedIp, findAuto, findFixed, backlight;
    juce::TextEditor ip, mask, gateway, dns, melville;
    juce::TextButton showKey, apply, close;
    bool filled = false, keyShown = false, retold = false;
    juce::uint32 askedAt = 0;
};

/** INTERFACE: the device selector, a round-trip latency measurement, and the control surface (OSC). */
class InterfacePanel : public juce::Component, private juce::Timer
{
public:
    explicit InterfacePanel (Hub& h) : hub (h), selector (h.deviceManager, 0, 64, 0, 64, true, false, false, false)
    {
        addAndMakeVisible (selector);

        // MELVILLE ASIO: the virtual driver for REAPER, Guitar Rig... (under the device selector)
        asioCaption.setText ("MELVILLE ASIO", juce::dontSendNotification);
        asioCaption.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        asioCaption.setColour (juce::Label::textColourId, Colours::accent);
        asioStatus.setJustificationType (juce::Justification::topLeft);
        asioStatus.setColour (juce::Label::textColourId, Colours::textDim);
        asioInstall.setTooltip ("Register the MELVILLE ASIO driver, so REAPER, Guitar Rig and other programs can pick it as their audio device "
                                "(Windows asks for permission once)");
        asioInstall.onClick = [this]
        {
            const auto err = AsioNode::installDriver();
            if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MELVILLE ASIO", err);
            showAsio();
        };
        asioRemove.setTooltip ("Unregister the driver (programs won't list it any more)");
        asioRemove.onClick = [this]
        {
            const auto err = AsioNode::uninstallDriver();
            if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MELVILLE ASIO", err);
            showAsio();
        };
        for (auto* c : std::initializer_list<juce::Component*> { &asioCaption, &asioStatus, &asioInstall, &asioRemove }) addAndMakeVisible (c);
        asioTimer.fn = [this] { showAsio(); };
        asioTimer.startTimer (1000);
        showAsio();
        caption.setText ("LATENCY", juce::dontSendNotification);
        caption.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        caption.setColour (juce::Label::textColourId, Colours::accent);
        addAndMakeVisible (caption);
        help.setText ("Cable an output of the interface straight into an input, pick them, and MEASURE: MELVILLE times a few clicks "
                      "round the loop. What the driver doesn't report is added to every part's latency, so overdubs land in time. "
                      "Take the cable out afterwards.", juce::dontSendNotification);
        help.setJustificationType (juce::Justification::topLeft);
        help.setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (help);
        for (auto* b : { &outBox, &inBox }) addAndMakeVisible (b);
        outBox.setTooltip ("The output the loop cable comes from");
        inBox.setTooltip ("The input the loop cable goes into");
        measure.onClick = [this] { start(); };
        measure.setTooltip ("Send clicks out and time them back (the output plays only the clicks for a moment)");
        addAndMakeVisible (measure);
        clear.onClick = [this] { hub.extraLatency = 0; result.setText ("cleared: the driver's figures only", juce::dontSendNotification); };
        clear.setTooltip ("Forget the measurement");
        addAndMakeVisible (clear);
        result.setColour (juce::Label::textColourId, Colours::text);
        addAndMakeVisible (result);
        fillBoxes();
        showCurrent();

        // the control surface (OSC)
        oscCaption.setText ("CONTROL SURFACE (OSC)", juce::dontSendNotification);
        oscCaption.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        oscCaption.setColour (juce::Label::textColourId, Colours::accent);
        addAndMakeVisible (oscCaption);
        oscHelp.setText ("The hardware (the HAWTHORNE transport, TWAIN) finds MELVILLE by itself: plug it into the network and it "
                         "shows up below. TouchOSC: point it at this computer's address and the listen port. MELVILLE lights "
                         "the keys back on the reply port.",
                         juce::dontSendNotification);
        oscHelp.setJustificationType (juce::Justification::topLeft);
        oscHelp.setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (oscHelp);
        oscOn.setButtonText ("On");
        oscOn.setTooltip ("Listen for a control surface");
        oscOn.onClick = [this] { applyOsc(); };
        addAndMakeVisible (oscOn);
        for (auto* e : { &listenPort, &replyPort })
        {
            e->setInputRestrictions (5, "0123456789");
            e->setJustification (juce::Justification::centred);
            e->onReturnKey = [this] { applyOsc(); };
            e->onFocusLost = [this] { applyOsc(); };
            addAndMakeVisible (e);
        }
        listenPort.setTooltip ("The port MELVILLE listens on (the surface's send port)");
        replyPort.setTooltip ("The port MELVILLE answers on (the surface's receive port)");
        // the devices: one row each, with ADD and REMOVE
        devicesCaption.setText ("DEVICES", juce::dontSendNotification);
        devicesCaption.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        devicesCaption.setColour (juce::Label::textColourId, Colours::accent);
        addAndMakeVisible (devicesCaption);
        devicesHelp.setText ("Each surface, with what it drives. A device is sent only its own pages and can press only "
                             "its own keys, so a transport can't touch the monitoring. With devices listed, anything else "
                             "on the network is ignored; with none listed MELVILLE answers whatever it hears. "
                             "Hardware: PAIR it (PLAY on the box says yes); then UPDATE puts the firmware this MELVILLE carries on it, "
                             "and SETTINGS sets its network.",
                             juce::dontSendNotification);
        devicesHelp.setJustificationType (juce::Justification::topLeft);
        devicesHelp.setColour (juce::Label::textColourId, Colours::textDim);
        addAndMakeVisible (devicesHelp);
        devices.onChosen = [this] (int row) { editDevice (row); };
        addAndMakeVisible (devices);
        addDevice.setTooltip ("Add a surface: its type, a name and its address on the network");
        addDevice.onClick = [this] { editDevice (-1); };
        addAndMakeVisible (addDevice);
        editDeviceButton.setTooltip ("Change the device picked out above");
        editDeviceButton.onClick = [this] { editDevice (devices.chosen()); };
        addAndMakeVisible (editDeviceButton);
        removeDevice.setTooltip ("Take the device picked out above off the list");
        removeDevice.onClick = [this]
        {
            auto* o = melville::OscControl::instance();
            const int row = devices.chosen();
            if (o == nullptr || ! juce::isPositiveAndBelow (row, (int) o->getSettings().devices.size())) return;
            auto s2 = o->getSettings();
            s2.devices.erase (s2.devices.begin() + row);
            o->apply (s2);
            showOsc();
        };
        addAndMakeVisible (removeDevice);
        pairDevice.setTooltip ("Pair the hardware picked out above with this MELVILLE: the box asks on its own display, and PLAY "
                               "there says yes. Pairing is what lets MELVILLE update its firmware.");
        pairDevice.onClick = [this]
        {
            auto* o = melville::OscControl::instance();
            const int row = devices.chosen();
            if (o == nullptr || ! juce::isPositiveAndBelow (row, (int) o->getSettings().devices.size())) return;
            const auto host = o->getSettings().devices[(size_t) row].host;
            if (! o->requestPair (host))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Pair",
                                                        "Couldn't reach " + host + ". Is OSC on, and the box on the network?");
            devices.repaint();
        };
        addAndMakeVisible (pairDevice);
        updateDevice.setTooltip ("Put the firmware this MELVILLE carries on the hardware picked out above (it has to be paired). "
                                 "If the update fails or breaks off, the box keeps running its old firmware.");
        updateDevice.onClick = [this]
        {
            auto* o = melville::OscControl::instance();
            const int row = devices.chosen();
            if (o == nullptr || ! juce::isPositiveAndBelow (row, (int) o->getSettings().devices.size())) return;
            const auto& d = o->getSettings().devices[(size_t) row];
            const auto fw = o->firmwareOf (d.host);
            const auto carried = melville::OscControl::carriedFirmware (d.type);
            auto go = [this, host = d.host]
            {
                if (auto* o2 = melville::OscControl::instance())
                    if (const auto why = o2->startUpdate (host); why.isNotEmpty())
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Update", "Can't update: " + why + ".");
                devices.repaint();
            };
            if (carried.version.isNotEmpty() && fw.isNotEmpty() && ! melville::versionOlder (fw, carried.version))
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Update",
                                                    d.name + " already runs " + fw + " (MELVILLE carries " + carried.version + "). Put it on again?",
                                                    "Put it on", "Cancel", nullptr,
                                                    juce::ModalCallbackFunction::create ([go] (int r) { if (r == 1) go(); }));
            else
                go();
        };
        addAndMakeVisible (updateDevice);
        settingsDevice.setTooltip ("The network settings of the hardware picked out above: its own address, and how it finds MELVILLE "
                                   "(it has to be paired)");
        settingsDevice.onClick = [this]
        {
            auto* o = melville::OscControl::instance();
            const int row = devices.chosen();
            if (o == nullptr || ! juce::isPositiveAndBelow (row, (int) o->getSettings().devices.size())) return;
            const auto d = o->getSettings().devices[(size_t) row];
            if (d.serial.isEmpty() || o->firmwareOf (d.host).isEmpty())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Settings",
                                                        d.name + " isn't MELVILLE hardware (or hasn't said so yet): its settings are on the device itself.");
                return;
            }
            if (d.key.isEmpty())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Settings",
                                                        "Pair " + d.name + " first: PAIR, then PLAY on the box. Only a paired MELVILLE can change its settings.");
                return;
            }
            showBoxSettings (d);
        };
        addAndMakeVisible (settingsDevice);
        heardCaption.setJustificationType (juce::Justification::topLeft);
        heardCaption.setColour (juce::Label::textColourId, Colours::text);
        addAndMakeVisible (heardCaption);
        addHeard.setTooltip ("Add the surface MELVILLE has just heard from");
        addHeard.onClick = [this] { addFirstCandidate(); };
        addAndMakeVisible (addHeard);
        for (auto* l : { &listenLabel, &replyLabel })
        {
            l->setColour (juce::Label::textColourId, Colours::text);
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }
        listenLabel.setText ("Listen port", juce::dontSendNotification);
        replyLabel.setText ("Reply port", juce::dontSendNotification);
        oscStatus.setColour (juce::Label::textColourId, Colours::text);
        oscStatus.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (oscStatus);
        showOsc();
        oscTimer.f = [this]
        {
            if (auto* o = melville::OscControl::instance())
            {
                oscStatus.setText (o->getStatus(), juce::dontSendNotification);
                devices.repaint();            // (when each one was last heard from)
                showHeard();
            }
        };
        oscTimer.startTimer (500);

        // three tabs, so nothing needs scrolling to
        static const char* names[3] = { "AUDIO & MIDI", "LATENCY", "CONTROL SURFACE" };
        for (int i = 0; i < 3; ++i)
        {
            auto& t = tabs[i];
            t.setButtonText (names[i]);
            t.setClickingTogglesState (true);
            t.setRadioGroupId (71);
            t.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
            t.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
            t.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            t.setColour (juce::TextButton::textColourOffId, Colours::text);
            t.onClick = [this, i] { if (tabs[i].getToggleState()) showPage (i); };
            addAndMakeVisible (t);
        }
        tabs[0].setToggleState (true, juce::dontSendNotification);
        setSize (620, 500);
        showPage (juce::SystemStats::getEnvironmentVariable ("MELVILLE_INTERFACE_PAGE", "0").getIntValue());     // (for pictures)
    }

    /** 0 the interface and MIDI inputs, 1 the latency measurement, 2 the control surfaces. */
    void showPage (int p)
    {
        page = juce::jlimit (0, 2, p);
        tabs[page].setToggleState (true, juce::dontSendNotification);
        selector.setVisible (page == 0);
        for (auto* c : std::initializer_list<juce::Component*> { &asioCaption, &asioStatus, &asioInstall, &asioRemove })
            c->setVisible (page == 0);
        for (auto* c : std::initializer_list<juce::Component*> { &caption, &help, &outBox, &inBox, &measure, &clear, &result })
            c->setVisible (page == 1);
        for (auto* c : std::initializer_list<juce::Component*> { &oscCaption, &oscHelp, &oscOn, &listenLabel, &listenPort, &replyLabel, &replyPort, &oscStatus,
                                                                 &devicesCaption, &devicesHelp, &devices, &addDevice, &editDeviceButton, &removeDevice, &heardCaption,
                                                                 &pairDevice, &updateDevice, &settingsDevice })
            c->setVisible (page == 2);
        showHeard();
        resized();
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (44).reduced (16, 8);
        const int tw = bar.getWidth() / 3;
        for (int i = 0; i < 3; ++i) tabs[i].setBounds (i < 2 ? bar.removeFromLeft (tw) : bar);

        if (page == 0)
        {
            auto bottom = r.removeFromBottom (92).reduced (16, 6);
            selector.setBounds (r);
            asioCaption.setBounds (bottom.removeFromTop (20));
            auto keys = bottom.removeFromRight (120);
            asioInstall.setBounds (keys.removeFromTop (26)); keys.removeFromTop (6);
            asioRemove.setBounds (keys.removeFromTop (26));
            bottom.removeFromRight (10);
            asioStatus.setBounds (bottom);
            return;
        }
        r.reduce (16, 10);
        if (page == 1)
        {
            caption.setBounds (r.removeFromTop (22));
            help.setBounds (r.removeFromTop (52));
            r.removeFromTop (10);
            auto labels = r.removeFromTop (18);
            sendLabel = labels.removeFromLeft (150); labels.removeFromLeft (8);
            returnLabel = labels.removeFromLeft (150);
            auto row = r.removeFromTop (28);
            outBox.setBounds (row.removeFromLeft (150)); row.removeFromLeft (8);
            inBox.setBounds (row.removeFromLeft (150)); row.removeFromLeft (8);
            measure.setBounds (row.removeFromLeft (100)); row.removeFromLeft (8);
            clear.setBounds (row.removeFromLeft (70));
            r.removeFromTop (12);
            result.setBounds (r.removeFromTop (44));
            return;
        }
        oscCaption.setBounds (r.removeFromTop (22));
        oscHelp.setBounds (r.removeFromTop (38));
        r.removeFromTop (6);
        auto row1 = r.removeFromTop (26);
        oscOn.setBounds (row1.removeFromLeft (60)); row1.removeFromLeft (10);
        listenLabel.setBounds (row1.removeFromLeft (80)); row1.removeFromLeft (6);
        listenPort.setBounds (row1.removeFromLeft (64)); row1.removeFromLeft (16);
        replyLabel.setBounds (row1.removeFromLeft (76)); row1.removeFromLeft (6);
        replyPort.setBounds (row1.removeFromLeft (64));
        r.removeFromTop (8);
        oscStatus.setBounds (r.removeFromTop (40));

        r.removeFromTop (12);
        devicesTop = r.getY() - 6;
        devicesCaption.setBounds (r.removeFromTop (22));
        devicesHelp.setBounds (r.removeFromTop (62));
        r.removeFromTop (6);
        auto row4 = r.removeFromBottom (26);
        r.removeFromBottom (10);
        auto row3 = r.removeFromBottom (26);
        r.removeFromBottom (8);
        devices.setBounds (r);
        addDevice.setBounds (row3.removeFromLeft (110)); row3.removeFromLeft (8);
        editDeviceButton.setBounds (row3.removeFromLeft (70)); row3.removeFromLeft (8);
        removeDevice.setBounds (row3.removeFromLeft (80)); row3.removeFromLeft (16);
        pairDevice.setBounds (row3.removeFromLeft (70)); row3.removeFromLeft (8);
        updateDevice.setBounds (row3.removeFromLeft (90)); row3.removeFromLeft (8);
        settingsDevice.setBounds (row3.removeFromLeft (100));
        addHeard.setBounds (row4.removeFromRight (120)); row4.removeFromRight (10);
        heardCaption.setBounds (row4);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::bg);
        g.setColour (Colours::line);
        g.drawHorizontalLine (43, 12.0f, (float) getWidth() - 12.0f);
        if (page == 2) g.drawHorizontalLine (devicesTop, 12.0f, (float) getWidth() - 12.0f);
        if (page == 1)
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            g.drawText ("SEND THE CLICK OUT OF", sendLabel, juce::Justification::centredLeft);
            g.drawText ("LISTEN FOR IT ON", returnLabel, juce::Justification::centredLeft);
        }
    }

private:
    void fillBoxes()
    {
        outBox.clear (juce::dontSendNotification);
        inBox.clear (juce::dontSendNotification);
        if (auto* d = hub.deviceManager.getCurrentAudioDevice())
        {
            const auto outs = d->getOutputChannelNames(), ins = d->getInputChannelNames();
            const auto activeOut = d->getActiveOutputChannels(), activeIn = d->getActiveInputChannels();
            for (int c = 0; c < outs.size(); ++c) if (activeOut[c]) outBox.addItem ("Out " + juce::String (c + 1) + "  " + outs[c], c + 1);
            for (int c = 0; c < ins.size(); ++c)  if (activeIn[c])  inBox.addItem ("In " + juce::String (c + 1) + "  " + ins[c], c + 1);
        }
        outBox.setSelectedItemIndex (0, juce::dontSendNotification);
        inBox.setSelectedItemIndex (0, juce::dontSendNotification);
    }

    void showCurrent()
    {
        auto* d = hub.deviceManager.getCurrentAudioDevice();
        const int rep = d != nullptr ? d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() : 0;
        const int extra = hub.extraLatency.load();
        result.setText ("Driver reports " + juce::String (rep) + " samples round trip"
                        + (extra != 0 ? ";  measured extra " + juce::String (extra) + " samples (" + ms (extra) + ")" : juce::String ("; not measured")),
                        juce::dontSendNotification);
    }

    void showOsc()
    {
        auto* o = melville::OscControl::instance();
        for (auto* c : std::initializer_list<juce::Component*> { &oscOn, &listenPort, &replyPort, &devices,
                                                                 &addDevice, &editDeviceButton, &removeDevice, &pairDevice, &updateDevice })
            c->setEnabled (o != nullptr);
        if (o == nullptr) { oscStatus.setText ("Not running.", juce::dontSendNotification); return; }
        const auto& s = o->getSettings();
        oscOn.setToggleState (s.enabled, juce::dontSendNotification);
        listenPort.setText (juce::String (s.listenPort), false);
        replyPort.setText (juce::String (s.replyPort), false);
        devices.setDevices (s.devices);
        oscStatus.setText (o->getStatus(), juce::dontSendNotification);
        showHeard();
    }

    /** The line under the list: the surface MELVILLE has heard from that isn't on it yet. */
    void showHeard()
    {
        auto* o = melville::OscControl::instance();
        const auto heard = o != nullptr ? o->getCandidates() : std::vector<std::pair<juce::String, melville::OscControl::Candidate>>();
        if (heard.empty())
        {
            heardCaption.setText (o != nullptr && o->getSettings().devices.empty()
                                      ? "Nothing heard yet. Point a surface at the address above."
                                      : juce::String(), juce::dontSendNotification);
            addHeard.setVisible (false);
            return;
        }
        const auto& [host, c] = heard.front();
        heardCaption.setText ("Heard from " + host + ": " + melville::OscControl::deviceTypeName (c.type)
                                  + (c.announced ? " (it says so)" : " (by what it sends)")
                                  + (heard.size() > 1 ? ", and " + juce::String ((int) heard.size() - 1) + " more" : juce::String()),
                              juce::dontSendNotification);
        addHeard.setButtonText ("ADD " + melville::OscControl::deviceTypeName (c.type));
        addHeard.setVisible (page == 2);
    }

    /** Add the surface just heard from, as it says it is. */
    void addFirstCandidate()
    {
        auto* o = melville::OscControl::instance();
        if (o == nullptr) return;
        const auto heard = o->getCandidates();
        if (heard.empty()) return;
        const auto& [host, c] = heard.front();
        auto s2 = o->getSettings();
        s2.devices.push_back ({ c.type, c.name.isNotEmpty() ? c.name : melville::OscControl::deviceTypeName (c.type), host, 0, c.serial, {} });
        o->apply (s2);
        showOsc();
    }

    /** A paired box's network settings, in their own window. */
    void showBoxSettings (const melville::OscControl::Device& d)
    {
        // (in MELVILLE's own frame, like its other windows - not the system's dialog)
        melville::showPanel (std::make_unique<BoxSettingsPanel> (d.serial, d.name), (d.name + " settings").toUpperCase(), "melville");
    }

    /** Add a device, or change one: its type, what to call it and where it is. */
    void editDevice (int row)
    {
        auto* o = melville::OscControl::instance();
        if (o == nullptr) return;
        const auto& list = o->getSettings().devices;
        const bool isNew = ! juce::isPositiveAndBelow (row, (int) list.size());
        const auto d = isNew ? melville::OscControl::Device() : list[(size_t) row];

        auto* w = new juce::AlertWindow (isNew ? "Add device" : "Device",
                                         "Which part of MELVILLE does this surface drive, what do you call it, "
                                         "and where is it on the network?",
                                         juce::MessageBoxIconType::NoIcon);
        juce::StringArray types;
        for (int t = 0; t < melville::OscControl::numDeviceTypes; ++t)
            types.add (melville::OscControl::deviceTypeName (t) + "  -  " + melville::OscControl::deviceTypeWhat (t));
        w->addComboBox ("type", types, "Type");
        w->getComboBoxComponent ("type")->setSelectedItemIndex (d.type, juce::dontSendNotification);
        w->addTextEditor ("name", d.name, "Name");
        w->addTextEditor ("host", d.host, "Address");
        w->addButton (isNew ? "Add" : "Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, row, isNew] (int r)
        {
            if (r == 1)
            {
                melville::OscControl::Device nd;
                nd.type = juce::jlimit (0, melville::OscControl::numDeviceTypes - 1, w->getComboBoxComponent ("type")->getSelectedItemIndex());
                nd.name = w->getTextEditorContents ("name").trim();
                nd.host = w->getTextEditorContents ("host").trim();
                if (nd.host.isNotEmpty())
                    if (auto* o2 = melville::OscControl::instance())
                    {
                        auto s2 = o2->getSettings();
                        if (nd.name.isEmpty()) nd.name = melville::OscControl::deviceTypeName (nd.type);
                        if (isNew) s2.devices.push_back (nd);
                        else if (juce::isPositiveAndBelow (row, (int) s2.devices.size()))
                        {
                            nd.serial = s2.devices[(size_t) row].serial;
                            nd.key = s2.devices[(size_t) row].key;
                            s2.devices[(size_t) row] = nd;
                        }
                        o2->apply (s2);
                    }
            }
            delete w;
            showOsc();
        }), false);
    }

    void applyOsc()
    {
        auto* o = melville::OscControl::instance();
        if (o == nullptr) return;
        melville::OscControl::Settings s;
        s.enabled = oscOn.getToggleState();
        s.listenPort = juce::jlimit (1, 65535, listenPort.getText().getIntValue() > 0 ? listenPort.getText().getIntValue() : 8100);
        s.replyPort = juce::jlimit (1, 65535, replyPort.getText().getIntValue() > 0 ? replyPort.getText().getIntValue() : 9100);
        const auto& now = o->getSettings();
        s.devices = now.devices;
        if (s.enabled == now.enabled && s.listenPort == now.listenPort && s.replyPort == now.replyPort)
            return;
        o->apply (s);
        showOsc();
    }

    juce::String ms (int samples) const { return juce::String (1000.0 * samples / juce::jmax (1.0, hub.getSampleRate()), 2) + " ms"; }

    void start()
    {
        if (outBox.getSelectedId() == 0 || inBox.getSelectedId() == 0) { result.setText ("No interface open", juce::dontSendNotification); return; }
        // the device's channel index among the active ones (that's how the hub sees them)
        auto indexOf = [] (const juce::BigInteger& active, int channel) { int k = 0; for (int c = 0; c < channel; ++c) k += active[c] ? 1 : 0; return k; };
        auto* d = hub.deviceManager.getCurrentAudioDevice();
        if (d == nullptr) return;
        hub.startLatencyTest (indexOf (d->getActiveOutputChannels(), outBox.getSelectedId() - 1),
                              indexOf (d->getActiveInputChannels(), inBox.getSelectedId() - 1));
        result.setText ("measuring...", juce::dontSendNotification);
        measure.setEnabled (false);
        startTimer (100);
    }

    void timerCallback() override
    {
        auto& t = hub.getLatencyTest();
        const int s = t.state.load();
        if (s == Hub::LatencyTest::running) return;
        stopTimer();
        measure.setEnabled (true);
        if (s == Hub::LatencyTest::done)
        {
            const int extra = juce::jmax (0, t.roundTrip.load() - t.reported.load());
            hub.extraLatency = extra;
            result.setText ("Round trip " + juce::String (t.roundTrip.load()) + " samples (" + ms (t.roundTrip.load()) + "); driver reports "
                            + juce::String (t.reported.load()) + ".  Extra " + juce::String (extra) + " samples now added for every part.",
                            juce::dontSendNotification);
        }
        else
            result.setText ("Nothing came back: check the cable goes from that output to that input, and the input level isn't down.",
                            juce::dontSendNotification);
        t.state = Hub::LatencyTest::idle;
    }

    /** The driver's state, in words: installed? which program is on it, how far behind? */
    void showAsio()
    {
        juce::String text;
        const bool installed = AsioNode::isDriverInstalled();
        if (! installed)
            text = "Not installed. INSTALL registers it: then pick \"MELVILLE ASIO\" as the audio device in REAPER or Guitar Rig, "
                   "and its 24 outputs and inputs appear on the patchbay's MELVILLE ASIO panel.";
        else
        {
            auto& a = hub.getAsio();
            if (a.isConnected())
            {
                const double rate = juce::jmax (1.0, hub.deviceManager.getCurrentAudioDevice() != nullptr
                                                     ? hub.deviceManager.getCurrentAudioDevice()->getCurrentSampleRate() : 48000.0);
                text = juce::String (a.clientName().isNotEmpty() ? a.clientName() : juce::String ("A program")) + " is on it: its outputs arrive "
                       + juce::String (a.getLatency()) + " samples (" + juce::String (1000.0 * a.getLatency() / rate, 1) + " ms) behind.";
            }
            else
                text = "Installed. Pick \"MELVILLE ASIO\" as the audio device in REAPER or Guitar Rig: its 24 outputs and inputs "
                       "appear on the patchbay's MELVILLE ASIO panel. (MELVILLE keeps the interface.)";
            if (! AsioNode::isDriverCurrent())
                text << "  An older version is registered: INSTALL again to update it.";
        }
        asioStatus.setText (text, juce::dontSendNotification);
        asioInstall.setButtonText (installed ? "REINSTALL" : "INSTALL");
        asioRemove.setEnabled (installed);
    }

    struct AsioEvery : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } asioTimer;
    juce::Label asioCaption, asioStatus;
    juce::TextButton asioInstall { "INSTALL" }, asioRemove { "REMOVE" };

    Hub& hub;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label caption, help, result;
    juce::ComboBox outBox, inBox;
    juce::TextButton measure { "MEASURE" }, clear { "CLEAR" };

    juce::Label oscCaption, oscHelp, oscStatus, listenLabel, replyLabel;
    juce::ToggleButton oscOn;
    juce::TextEditor listenPort, replyPort;
    juce::Label devicesCaption, devicesHelp, heardCaption;
    DeviceList devices;
    juce::TextButton addDevice { "ADD DEVICE" }, editDeviceButton { "EDIT" }, removeDevice { "REMOVE" }, addHeard { "ADD" },
                     pairDevice { "PAIR" }, updateDevice { "UPDATE" }, settingsDevice { "SETTINGS..." };
    int oscTop = 0, devicesTop = 0, page = 0;
    juce::TextButton tabs[3];
    juce::Rectangle<int> sendLabel, returnLabel;
    struct Every : juce::Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } } oscTimer;
};

/** A panel too tall for the screen, in a scroller. */
class ScrollingPanel : public juce::Component
{
public:
    ScrollingPanel (juce::Component* content, int maxHeight)
        : contentW (content->getWidth()), contentH (content->getHeight())
    {
        view.setViewedComponent (content, true);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        const bool scrolls = contentH > maxHeight;
        setSize (contentW + (scrolls ? view.getScrollBarThickness() : 0), juce::jmin (contentH, maxHeight));
    }
    void resized() override
    {
        view.setBounds (getLocalBounds());
        if (auto* c = view.getViewedComponent()) c->setSize (contentW, contentH);
    }

private:
    juce::Viewport view;
    int contentW, contentH;
};

/** The MELVILLE bar: every part's icon (click to bring up its window, lamp lit while it
    runs), then the patchbay and the interface. It stays on top of the parts' windows. */
class Bar : public juce::Component, private juce::Timer
{
public:
    Bar (Hub& h, std::vector<std::unique_ptr<PartUI>>& p, std::vector<std::unique_ptr<PartWindow>>& w)
        : hub (h), parts (p), windows (w)
    {
        rebuildTiles();

        patchTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // a jack field with two cords
            g.setColour (ic.body);
            g.fillRoundedRectangle (r, r.getWidth() * 0.12f);
            const float step = r.getWidth() / 5.0f;
            g.setColour (ic.line);
            for (int row = 0; row < 2; ++row)
                for (int c = 0; c < 4; ++c)
                    g.fillEllipse (r.getX() + step * (c + 1) - 3.5f, r.getY() + r.getHeight() * (row == 0 ? 0.3f : 0.7f) - 3.5f, 7.0f, 7.0f);
            g.setColour (ic.detail);
            juce::Path cord;
            cord.startNewSubPath (r.getX() + step, r.getY() + r.getHeight() * 0.3f);
            cord.cubicTo (r.getX() + step, r.getBottom(), r.getX() + step * 3, r.getY(), r.getX() + step * 3, r.getY() + r.getHeight() * 0.7f);
            cord.startNewSubPath (r.getX() + step * 2, r.getY() + r.getHeight() * 0.3f);
            cord.cubicTo (r.getX() + step * 2, r.getBottom() + 4.0f, r.getX() + step * 4, r.getY() + 4.0f, r.getX() + step * 4, r.getY() + r.getHeight() * 0.7f);
            g.strokePath (cord, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        audioTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // an interface: a box with two inputs and a meter
            auto box = r.withSizeKeepingCentre (r.getWidth(), r.getHeight() * 0.56f);
            g.setColour (ic.body);
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (ic.line);
            const float jd = box.getWidth() * 0.22f;          // (all in proportion, so it fits any badge)
            for (int c = 0; c < 2; ++c)
                g.drawEllipse (box.getX() + box.getWidth() * (0.2f + 0.24f * (float) c) - jd * 0.5f, box.getCentreY() - jd * 0.5f, jd, jd, 2.0f);
            g.setColour (ic.detail);
            const float pitch = box.getWidth() * 0.075f, barW = box.getWidth() * 0.05f, base = box.getCentreY() + box.getHeight() * 0.32f;
            for (int k = 0; k < 5; ++k)
            {
                const float h = box.getHeight() * (0.14f + 0.13f * (float) k);
                g.fillRect (box.getX() + box.getWidth() * 0.58f + pitch * (float) k, base - h, barW, h);
            }
        };
        netTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // three machines linked
            const juce::Point<float> a { r.getCentreX(), r.getY() + r.getHeight() * 0.22f },
                                     b { r.getX() + r.getWidth() * 0.2f, r.getBottom() - r.getHeight() * 0.22f },
                                     c { r.getRight() - r.getWidth() * 0.2f, r.getBottom() - r.getHeight() * 0.22f };
            g.setColour (ic.line);
            for (auto [p, q] : { std::pair { a, b }, std::pair { a, c }, std::pair { b, c } }) g.drawLine ({ p, q }, 2.0f);
            for (auto p : { a, b, c })
            {
                g.setColour (ic.body);
                g.fillRoundedRectangle (juce::Rectangle<float> (16, 12).withCentre (p), 2.0f);
                g.setColour (ic.detail);
                g.drawRoundedRectangle (juce::Rectangle<float> (16, 12).withCentre (p), 2.0f, 1.5f);
            }
        };
        sessionTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // a tape box: the whole studio in one
            auto box = r.reduced (r.getWidth() * 0.14f, r.getHeight() * 0.08f);
            g.setColour (ic.body);
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (ic.line);
            g.drawRoundedRectangle (box, 3.0f, 1.5f);
            const float d = box.getWidth() * 0.62f;
            auto reelArea = juce::Rectangle<float> (d, d).withCentre ({ box.getCentreX(), box.getY() + box.getHeight() * 0.42f });
            g.setColour (ic.detail);
            g.drawEllipse (reelArea, 2.5f);
            g.fillEllipse (reelArea.withSizeKeepingCentre (d * 0.22f, d * 0.22f));
            g.fillRect (box.getX() + box.getWidth() * 0.2f, box.getBottom() - box.getHeight() * 0.18f, box.getWidth() * 0.6f, 3.0f);
        };
        sessionTile.onClick = [this] { if (onShowLibrary) onShowLibrary(); };
        sessionTile.onRightClick = [this] { if (onSessionMenu) onSessionMenu (sessionTile); };
        sessionTile.setTooltip ("LIBRARY: your sessions and reels. Each reel keeps the whole studio with it (racks, mix, drums, IRVINGs, patch, tempo) "
                                "and its session sheet. Right-click: session sheet, save, export");
        addAndMakeVisible (sessionTile);

        sheetTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // a clipboard: the session sheet (notes, track sheet, take log, photos)
            auto box = r.reduced (r.getWidth() * 0.2f, r.getHeight() * 0.1f);
            g.setColour (ic.body);
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (ic.line);
            g.drawRoundedRectangle (box, 3.0f, 1.5f);
            g.setColour (ic.detail);
            g.fillRoundedRectangle (juce::Rectangle<float> (box.getWidth() * 0.44f, box.getHeight() * 0.12f)
                                        .withCentre ({ box.getCentreX(), box.getY() + 1.0f }), 2.0f);
            for (int k = 0; k < 4; ++k)
                g.fillRect (box.getX() + box.getWidth() * 0.18f, box.getY() + box.getHeight() * (0.3f + 0.16f * (float) k),
                            box.getWidth() * (k == 3 ? 0.4f : 0.64f), 2.0f);
        };
        sheetTile.onClick = []
        {
            auto& l = melville::library();
            const bool onDeck = l.currentReel && l.currentReel().existsAsFile();
            if (onDeck) { if (l.showSheet) l.showSheet(); }
            else if (l.show) l.show();       // (no reel on the deck: the Library, to pick one)
        };
        sheetTile.setTooltip ("SESSION SHEET: the reel on the deck's notes, track sheet, take log and photos");
        addAndMakeVisible (sheetTile);

        netTile.onClick = [this] { if (onShowNetwork) onShowNetwork(); };

        clockTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // a metronome: MELVILLE's tempo, click and timecode
            auto b = r.reduced (r.getWidth() * 0.16f);
            juce::Path p;
            p.startNewSubPath (b.getX() + b.getWidth() * 0.36f, b.getY());
            p.lineTo (b.getX() + b.getWidth() * 0.64f, b.getY());
            p.lineTo (b.getRight() - b.getWidth() * 0.06f, b.getBottom());
            p.lineTo (b.getX() + b.getWidth() * 0.06f, b.getBottom());
            p.closeSubPath();
            g.setColour (ic.line);
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (ic.detail);
            g.drawLine (b.getCentreX(), b.getBottom() - b.getHeight() * 0.2f, b.getRight() - b.getWidth() * 0.18f, b.getY() + b.getHeight() * 0.12f, 2.5f);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ b.getCentreX() + b.getWidth() * 0.16f, b.getY() + b.getHeight() * 0.42f }));
        };
        clockTile.onClick = [this] { if (onShowClock) onShowClock(); };
        clockTile.setTooltip ("CLOCK: MELVILLE's tempo, click and timecode (LTC / MTC out, chase)");
        addAndMakeVisible (clockTile);
        netTile.setTooltip ("MELVILLE LINK: audio to and from MELVILLE (or MELVILLE Link) on other PCs, over the network");
        addAndMakeVisible (netTile);
        updateTile.drawIcon = [] (juce::Graphics& g, juce::Rectangle<float> r)
        {
            const auto ic = erabar::iconColours (partui::era());
            // a download arrow into a tray
            auto box = r.reduced (r.getWidth() * 0.12f);
            g.setColour (ic.body);
            g.fillRoundedRectangle (box, box.getWidth() * 0.14f);
            g.setColour (ic.detail);
            const float cx = box.getCentreX(), top = box.getY() + box.getHeight() * 0.2f, tip = box.getY() + box.getHeight() * 0.62f;
            g.drawLine (cx, top, cx, tip, 3.0f);
            juce::Path head;
            head.addTriangle (cx - 8.0f, tip - 7.0f, cx + 8.0f, tip - 7.0f, cx, tip + 3.0f);
            g.fillPath (head);
            const float tray = box.getY() + box.getHeight() * 0.8f;
            g.drawLine (box.getX() + box.getWidth() * 0.22f, tray, box.getRight() - box.getWidth() * 0.22f, tray, 3.0f);
        };
        updateTile.onClick = [this] { offerUpdate(); };
        addAndMakeVisible (updateTile);
        updater.onChange = [this] { refreshUpdate(); };
        updater.onStatus = [] (const juce::String& msg)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MELVILLE update", msg);
        };
        refreshUpdate();
        updater.checkSoon();

        patchTile.onClick = [this] { showPatchbay(); };
        audioTile.onClick = [this] { showAudio(); };
        patchTile.setTooltip ("PATCHBAY: what goes where between the parts and the interface");
        audioTile.setTooltip ("INTERFACE: the audio interface, sample rate and buffer");
        addAndMakeVisible (patchTile);
        addAndMakeVisible (audioTile);
        addAndMakeVisible (transportStrip);

        startTimerHz (4);
        setSize (wordmarkWidth + (tiles.size() + 7) * (tileWidth + gap) + 26 + TransportStrip::preferredWidth + 28 + 200, barHeight);
    }

    void paint (juce::Graphics& g) override
    {
        // an early-80s panel: flat charcoal, white legends, and the band of red, orange, yellow
        // and cream along the foot
        // the theme's decade (MELVILLE's own setting: click the name)
        const auto era = partui::era();
        partui::drawEraPanel (g, getLocalBounds().toFloat(), era);

        auto r = getLocalBounds().reduced (14, 0).withTrimmedBottom (5);
        wordmarkArea = r.removeFromLeft (wordmarkWidth - 14);
        erabar::drawWordmark (g, era, wordmarkArea.toFloat());

        // lines between the parts, the transport and the studio controls
        g.setColour (erabar::ink (era).withAlpha (0.25f));
        g.drawVerticalLine (dividerX, 14.0f, (float) getHeight() - 19.0f);
        g.drawVerticalLine (divider2X, 14.0f, (float) getHeight() - 19.0f);

        if (statusArea.getWidth() > 60)
        {
            g.setFont (erabar::label (era, 11.0f, false));
            g.setColour (Colours::textDim);
            auto* dev = hub.deviceManager.getCurrentAudioDevice();
            juce::StringArray lines;
            if (dev == nullptr) lines.add ("NO INTERFACE - CLICK INTERFACE");
            else
            {
                lines.add (dev->getName().toUpperCase());
                lines.add (juce::String (dev->getCurrentSampleRate() / 1000.0, 1) + juce::String (juce::CharPointer_UTF8 (" kHz  \xc2\xb7  ")) + juce::String (dev->getCurrentBufferSizeSamples())
                           + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  CPU ")) + juce::String (juce::roundToInt (hub.getLoad() * 100.0f)) + "%");
            }
            g.drawFittedText (lines.joinIntoString ("\n"), statusArea, juce::Justification::centredRight, 2);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 6);
        r.removeFromLeft (wordmarkWidth - 14);
        for (auto* t : tiles) { t->setBounds (r.removeFromLeft (tileWidth)); r.removeFromLeft (gap); }
        r.removeFromLeft (6);
        dividerX = r.getX();
        r.removeFromLeft (14);
        transportStrip.setBounds (r.removeFromLeft (TransportStrip::preferredWidth));
        r.removeFromLeft (14);
        divider2X = r.getX();
        r.removeFromLeft (14);
        for (auto* t : { &sessionTile, &sheetTile, &clockTile, &patchTile, &netTile, &audioTile, &updateTile }) { t->setBounds (r.removeFromLeft (tileWidth)); r.removeFromLeft (gap); }
        statusArea = r.withTrimmedLeft (10);
    }

    void showPatchbay()
    {
        if (patchWindow == nullptr)
        {
            patchWindow = std::make_unique<ToolWindow> (juce::String (juce::CharPointer_UTF8 ("MELVILLE \xc2\xb7 PATCHBAY")));
            frameWindow (*patchWindow, new PatchbayView (hub), true, "Patchbay", Colours::accent, loadIcon ("melville", 64));
            patchWindow->setResizable (true, false);
            patchWindow->centreWithSize (patchWindow->getWidth(), patchWindow->getHeight());
        }
        patchWindow->setVisible (true);
        patchWindow->toFront (true);
    }

    void showAudio()
    {
        if (interfaceWindow == nullptr)
        {
            interfaceWindow = std::make_unique<ToolWindow> (juce::String (juce::CharPointer_UTF8 ("MELVILLE \xc2\xb7 INTERFACE")));
            frameWindow (*interfaceWindow, new InterfacePanel (hub), true, "Interface", Colours::accent, loadIcon ("melville", 64),
                         WindowTitleBar::minimise | WindowTitleBar::close);
            interfaceWindow->setResizable (false, false);
            interfaceWindow->centreWithSize (interfaceWindow->getWidth(), interfaceWindow->getHeight());
        }
        interfaceWindow->setVisible (true);
        interfaceWindow->toFront (true);
    }

    void refreshUpdate()
    {
        const bool ready = updater.isUpdateAvailable() && ! updater.isDownloading();
        updateTile.setEnabled (ready);
        if (updater.isDownloading())
        {
            updateTile.setName (juce::String (juce::roundToInt (updater.getProgress() * 100.0f)) + "%");
            updateTile.setTooltip ("Downloading MELVILLE " + updater.getLatestVersion() + "...");
        }
        else
        {
            updateTile.setName ("Update");
            updateTile.setTooltip (ready ? "MELVILLE " + updater.getLatestVersion() + " is ready: click to install"
                                         : "MELVILLE " + Updater::currentVersion() + " is up to date");
        }
        updateTile.repaint();
    }

    void offerUpdate()
    {
        if (! updater.isUpdateAvailable()) return;
        auto notes = updater.getReleaseNotes();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon,
            "Update MELVILLE to " + updater.getLatestVersion() + "?",
            (notes.isNotEmpty() ? "What's new:\n" + notes + "\n\n" : juce::String())
                + "MELVILLE closes, installs the update and starts again. Hawthorne finishes any take first.",
            "Install", "Not now", this,
            juce::ModalCallbackFunction::create ([this] (int ok) { if (ok) updater.install(); }));
    }

    /** A tile per part, in order (IRVINGs come and go). */
    void rebuildTiles()
    {
        tiles.clear();
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto id = parts[i]->id;
            const bool irving = id.startsWith ("pequod");
            if (irving && id != "pequod") continue;      // one IRVING tile for every instance
            const bool sidecar = id.startsWith ("sidecar");
            if (sidecar && id != "sidecar") continue;    // one SIDECAR tile for both

            auto* t = tiles.add (new Tile (parts[i]->title, loadIcon (id), Colours::forPart (id)));
            if (irving)
            {
                // a dot per instance; click to bring one up, right-click for a new one
                t->lamps = [this]
                {
                    std::vector<bool> on;
                    for (auto& p : parts) if (p->id.startsWith ("pequod")) on.push_back (hub.isPartConnected (p->id));
                    return on;
                };
                t->setTooltip ("IRVING: click to bring it up. Right-click for a new instance");
                t->onClick = [this] { showIrvingMenu (false); };
                t->onRightClick = [this] { showIrvingMenu (true); };
            }
            else if (sidecar)
            {
                t->isLit = [] { return true; };          // (MELVILLE's own, like TWAIN)
                t->setTooltip ("SIDECAR: a small second desk - a Neve BCM10, an API 1604, a pair of Altec 1567As or Shure M67s. "
                               "Click for the first; right-click for SIDECAR 2");
                auto show = [this] (const juce::String& which) { for (size_t k = 0; k < parts.size(); ++k) if (parts[k]->id == which) windows[k]->show(); };
                t->onClick = [show] { show ("sidecar"); };
                t->onRightClick = [show]
                {
                    juce::PopupMenu menu;
                    menu.addItem ("SIDECAR", [show] { show ("sidecar"); });
                    menu.addItem ("SIDECAR 2", [show] { show ("sidecar2"); });
                    menu.showMenuAsync ({});
                };
            }
            else
            {
                t->isLit = [this, id] { return id == "twain" || hub.isPartConnected (id); };    // (TWAIN is MELVILLE's own: always on)
                if (id == "twain") t->setTooltip ("TWAIN: the control room. What you listen to, on which speakers, and the players' headphone mixes");
                t->onClick = [this, id]
                {
                    for (size_t k = 0; k < parts.size(); ++k)
                        if (parts[k]->id == id) windows[k]->show();
                };
            }
            addAndMakeVisible (t);
        }
        setSize (wordmarkWidth + (tiles.size() + 7) * (tileWidth + gap) + 26 + TransportStrip::preferredWidth + 28 + 200, barHeight);
        resized();
    }

    /** Click: with one IRVING, bring it up; with several, pick one. Right-click: new instance,
        show or remove one. */
    void showIrvingMenu (bool full)
    {
        std::vector<size_t> at;
        for (size_t k = 0; k < parts.size(); ++k) if (parts[k]->id.startsWith ("pequod")) at.push_back (k);
        if (! full && at.size() == 1) { windows[at.front()]->show(); return; }

        juce::PopupMenu m;
        if (full)
        {
            m.addItem (1, "New instance", onAddIrving != nullptr && canAddIrving && canAddIrving());
            m.addSeparator();
        }
        for (auto k : at)
            m.addItem (100 + (int) k, "Show " + parts[k]->title);
        if (full)
        {
            juce::PopupMenu remove;
            for (auto k : at)
                if (parts[k]->id != "pequod") remove.addItem (200 + (int) k, parts[k]->title);
            if (remove.getNumItems() > 0) { m.addSeparator(); m.addSubMenu ("Remove", remove); }
        }
        m.showMenuAsync ({}, [this] (int r)
        {
            if (r == 1 && onAddIrving) onAddIrving();
            else if (r >= 100 && r < 200 && (size_t) (r - 100) < windows.size()) windows[(size_t) (r - 100)]->show();
            else if (r >= 200 && (size_t) (r - 200) < parts.size() && onRemoveIrving) onRemoveIrving (parts[(size_t) (r - 200)]->id);
        });
    }

    std::function<void()> onAddIrving;
    std::function<void (bool)> onGpu, onMulticore;
    std::function<bool()> canAddIrving;
    std::function<void (const juce::String&)> onRemoveIrving;

    void closePatchbay() { patchWindow = nullptr; }
    juce::Component* getPatchbayContent()
    {
        if (patchWindow == nullptr) return nullptr;
        auto* f = dynamic_cast<FramedContent*> (patchWindow->getContentComponent());
        return f != nullptr ? f->getContent() : patchWindow->getContentComponent();
    }
    juce::DocumentWindow* getPatchbayWindow() { return patchWindow.get(); }
    juce::DocumentWindow* getInterfaceWindow() { showAudio(); return interfaceWindow.get(); }

    static constexpr int barHeight = 100, tileWidth = 84, gap = 4, wordmarkWidth = 160;

private:
    void timerCallback() override
    {
        repaint();
        if (++ticks % (4 * 60 * 30) == 0) updater.checkSoon();   // and every half hour
    }

    Hub& hub;
    Updater updater;
    int ticks = 0;
    std::vector<std::unique_ptr<PartUI>>& parts;
    std::vector<std::unique_ptr<PartWindow>>& windows;
    juce::OwnedArray<Tile> tiles;
    Tile patchTile { "Patchbay", {}, Colours::accent }, netTile { "MELVILLE Link", {}, Colours::accent }, audioTile { "Interface", {}, Colours::accent },
         updateTile { "Update", {}, Colours::accent }, sessionTile { "Library", {}, Colours::accent }, sheetTile { "Sheet", {}, Colours::accent }, clockTile { "Clock", {}, Colours::accent };
public:
    std::function<void()> onShowNetwork, onShowClock, onShowTwain;
    std::function<void (juce::Component&)> onSessionMenu;
    std::function<void()> onShowLibrary;
    void setSessionName (const juce::String& n)
    {
        sessionTile.setTooltip ("LIBRARY" + (n.isNotEmpty() ? " - on the deck: " + n : juce::String())
                                + ". Each reel keeps the whole studio with it. Right-click: session sheet, save, export");
    }
private:
    juce::Rectangle<int> statusArea;
    int dividerX = 0, divider2X = 0;
    juce::Rectangle<int> wordmarkArea;

public:
    /** The theme was changed (the app saves it and repaints everything). */
    std::function<void (partui::Era)> onTheme;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! wordmarkArea.contains (e.getPosition())) return;
        // click MELVILLE's name: the theme, the decade the header bars and this bar are dressed for
        juce::PopupMenu m;
        m.addSectionHeader ("Theme");
        for (int i = 0; i < partui::numEras; ++i)
            m.addItem (i + 1, partui::eraName ((partui::Era) i), true, (int) partui::era() == i);
        m.addSeparator();
        if (melville::gpu::available())
            m.addItem (900, "Draw on the graphics card", true, melville::gpu::wanted().load());
        {
            auto& pool = melville::AudioPool::get();
            const int cores = juce::SystemStats::getNumCpus();
            m.addItem (901, "Use all processor cores for audio" + (cores > 1 ? " (" + juce::String (cores) + ")" : juce::String()),
                       cores > 1, pool.isEnabled());
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (wordmarkArea)),
                         [this] (int r)
                         {
                             if (r == 900) { if (onGpu) onGpu (! melville::gpu::wanted().load()); return; }
                             if (r == 901) { if (onMulticore) onMulticore (! melville::AudioPool::get().isEnabled()); return; }
                             if (r > 0 && onTheme) onTheme ((partui::Era) (r - 1));
                         });
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (wordmarkArea.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
private:
    TransportStrip transportStrip;
    std::unique_ptr<juce::DocumentWindow> patchWindow, interfaceWindow;
};

class BarWindow : public juce::DocumentWindow
{
public:
    explicit BarWindow (Bar* bar) : DocumentWindow ("MELVILLE", Colours::panel, DocumentWindow::minimiseButton | DocumentWindow::closeButton)
    {
        frameWindow (*this, bar, true, "MELVILLE", Colours::accent, loadIcon ("melville", 64),
                     WindowTitleBar::minimise | WindowTitleBar::close);
        setResizable (false, false);
        // at the top centre of the main screen
        auto area = juce::Rectangle<int> (0, 0, 1920, 1080);
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) area = d->userBounds.toNearestInt();
        setTopLeftPosition (area.getCentreX() - getWidth() / 2, area.getY() + 8);
        setVisible (true);
        if (auto* c = getContentComponent()) gpuDrawing.attach (*c);
    }
    ~BarWindow() override { gpuDrawing.detach(); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    melville::gpu::Attachment gpuDrawing;
};

} // namespace melville

//==============================================================================
//==============================================================================
/** Tooltips for every MELVILLE window (TWAIN, the patchbay, the bar...). A part that brings its own
    tooltip window keeps it: this one says nothing over that part, so a tip never shows twice. */
class StudioTooltips : public juce::TooltipWindow
{
public:
    StudioTooltips() : juce::TooltipWindow (nullptr, 600) {}

    juce::String getTipFor (juce::Component& c) override
    {
        // (only where no part has a tooltip window of its own: one tip, never two)
        return NearestTooltips::nearestFor (c) == nullptr ? juce::TooltipWindow::getTipFor (c) : juce::String();
    }
};

class MelvilleApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "MELVILLE"; }
    const juce::String getApplicationVersion() override { return MELVILLE_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        // (smoke runs with pictures: the new-session wizard's steps go in the same folder;
        //  WHITMAN_PREVIEW_DESK=<number> with WHITMAN_PREVIEW_STRIPS pictures one of WHITMAN's desks,
        //  HAWTHORNE_ONLY=27 in Hawthorne's engine tests checks the tapes against their datasheets;
        //  HAWTHORNE_OPEN_REEL=<reel> pictures that reel; with no master, its 2-track shows NO TAPE;
        //  HAWTHORNE_MACHINE_GALLERY=<folder> with it pictures the machine room and the builder;
        //  ALCOTT_PREVIEW="1=Tape 400" puts an instrument in a slot for the pictures)
        if (const auto snaps = juce::SystemStats::getEnvironmentVariable ("MELVILLE_SNAPSHOT_DIR", {}); snaps.isNotEmpty())
        {
           #if JUCE_WINDOWS
            _putenv_s ("HAWTHORNE_WIZARD_GALLERY", snaps.toRawUTF8());
           #else
            setenv ("HAWTHORNE_WIZARD_GALLERY", snaps.toRawUTF8(), 1);
           #endif
        }
        using namespace melville;
        taskbar::setProcessIdentity();
        juce::PropertiesFile::Options o;
        o.applicationName = "MELVILLE";
        o.filenameSuffix = ".settings";
        o.folderName = "MELVILLE";
        o.osxLibrarySubFolder = "Application Support";
        props.setStorageParameters (o);
        melville::gpu::wanted() = props.getUserSettings()->getBoolValue ("gpuDrawing", true);
        // multicore audio (off unless chosen; MELVILLE_MULTICORE=1/0 overrides, for measuring)
        {
            bool multi = props.getUserSettings()->getBoolValue ("multicore", false);
            if (const auto env = juce::SystemStats::getEnvironmentVariable ("MELVILLE_MULTICORE", {}); env.isNotEmpty()) multi = env.getIntValue() != 0;
            melville::AudioPool::get().setEnabled (multi);
        }

        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        // the theme (click MELVILLE's name): the decade the bars are dressed for
        // (MELVILLE_THEME=<n> picks one, for pictures)
        {
            // ("themeDecade"; the earlier "theme" counted a STANDARD first: 1940s was 1 there)
            auto* us = props.getUserSettings();
            int theme = us->containsKey ("themeDecade") ? us->getIntValue ("themeDecade")
                      : us->containsKey ("theme") && us->getIntValue ("theme") > 0 ? us->getIntValue ("theme") - 1
                      : (int) partui::Era::today;
            if (const auto env = juce::SystemStats::getEnvironmentVariable ("MELVILLE_THEME", {}); env.isNotEmpty()) theme = env.getIntValue();
            partui::setEra ((partui::Era) juce::jlimit (0, partui::numEras - 1, theme));
        }

        // the hub first: the parts open their devices on it as they're made
        hub = std::make_unique<Hub>();
        hub->onBlockStart = [] (juce::int64 frame, int n, double sr) { melville::clockBlock (frame, n, sr); };
        hub->getClock().getState = [&clock = hub->getClock()]
        {
            // MELVILLE's clock at the start of this block (the tape, or MELVILLE's own)
            auto& t = melville::transport();
            melville::ClockNode::State s;
            int flags = 0;
            s.valid = melville::tapePositionAt (melville::currentFrame(), s.pos, s.rate, flags);
            s.rolling = (flags & 1) != 0;
            s.clockRate = t.reelRate.load (std::memory_order_relaxed);
            s.bpm = t.bpm.load (std::memory_order_relaxed);
            s.beatsPerBar = t.beatsPerBar.load (std::memory_order_relaxed);
            s.barOne = t.barOne.load (std::memory_order_relaxed);
            clock.tcRate.store (t.tcRate.load (std::memory_order_relaxed), std::memory_order_relaxed);
            clock.tcStart.store (t.tcStart.load (std::memory_order_relaxed), std::memory_order_relaxed);
            clock.recording.store ((flags & 2) != 0, std::memory_order_relaxed);
            return s;
        };
        loadClockSettings();
        if (auto tw = props.getUserSettings()->getXmlValue ("twain")) melville::twainFromXml (hub->getTwain(), *tw);
        // the players set their own headphone mixes on their phones
        phones = std::make_unique<melville::PhonesServer> (hub->getTwain());
        phones->start();
        // a control surface (TouchOSC now, the hardware TWAIN later) over OSC
        osc = std::make_unique<melville::OscControl> (hub->getTwain());
        osc->clock = &hub->getClock();
        {
            auto saved = props.getUserSettings()->getXmlValue ("oscControl");
            osc->apply (melville::OscControl::Settings::fromXml (saved.get()));
            osc->onSettingsChanged = [this] (const melville::OscControl::Settings& s)
            {
                props.getUserSettings()->setValue ("oscControl", s.toXml().get());
                props.saveIfNeeded();
            };
        }
        phonesNames.f = [this] { if (phones != nullptr && hub != nullptr) phones->setCueNames (melville::twainCueNames (*hub)); };
        phonesNames.startTimer (1000);
        mtcOut = std::make_unique<melville::MtcOut> (hub->getClock());
        {
            // MELVILLE's tempo (a reel with its own takes over while it's loaded)
            auto* s = props.getUserSettings();
            auto& t = melville::transport();
            t.bpm = s->getDoubleValue ("tempoBpm", 120.0);
            t.beatsPerBar = s->getIntValue ("tempoBeatsPerBar", 4);
        }
        auto audio = props.getUserSettings()->getXmlValue ("audio");
        hub->initialiseAudio (audio.get());
        if (auto patch = props.getUserSettings()->getXmlValue ("patch"))
            if (patch->getIntAttribute ("version") >= 3)      // (older patches were for Hawthorne's old jacks)
                hub->getPatchbay().fromXml (*patch);
        hub->extraLatency = props.getUserSettings()->getIntValue ("latencyExtra", 0);   // (INTERFACE > MEASURE)

        // Hawthorne Link, now MELVILLE's (the first time with the senders Hawthorne had)
        {
            juce::PropertiesFile::Options ho;
            ho.applicationName = "Hawthorne";
            ho.filenameSuffix = ".settings";
            ho.folderName = "Hawthorne";
            ho.osxLibrarySubFolder = "Application Support";
            juce::PropertiesFile hawthorneSettings (ho);
            hub->getNetwork().start (*props.getUserSettings(), &hawthorneSettings);
        }

        // every part, running from the start (windows open from the bar)
        {
            // TWAIN, the control room: MELVILLE's own part, first on the bar and the taskbar
            auto tw = std::make_unique<PartUI>();
            tw->id = "twain";
            tw->title = "TWAIN";
            tw->background = juce::Colour (0xff121314);
            tw->minWidth = 900;
            tw->minHeight = 560;
            auto tp = std::make_unique<melville::TwainPanel> (*hub);
            tp->phonesUrl = [this] { return phones != nullptr ? phones->getUrl() : juce::String(); };
            tp->oscStatus = [this] { return osc == nullptr ? juce::String() : osc->getStatus() + " (set up in INTERFACE)"; };
            tp->meterBridges = [this]
            {
                std::vector<melville::BridgeDesigner::Bridge> v;
                if (osc != nullptr)
                    for (auto& d : osc->getSettings().devices)
                        if (d.type == melville::typeMeters)
                            v.push_back ({ d.serial.isNotEmpty() ? d.serial : d.host, d.name + "  (" + d.host + ")" });
                return v;
            };
            tw->content = std::move (tp);
            parts.push_back (std::move (tw));
        }
        if (auto sx = props.getUserSettings()->getXmlValue ("sidecars"))
            for (auto* e : sx->getChildWithTagNameIterator ("SIDECAR"))
                for (int n = 1; n <= melville::Hub::numSidecars; ++n)
                    if (hub->getSidecar (n).port.id == e->getStringAttribute ("id")) melville::sidecarFromXml (hub->getSidecar (n), *e);
        parts.push_back (parts::makeHawthorne());
        parts.push_back (parts::makeEmerson());
        parts.push_back (parts::makeWhitman());
        parts.push_back (parts::makeThoreau());
        parts.push_back (parts::makePequod());
        parts.push_back (parts::makeAlcott());
        parts.push_back (parts::makePoe());
        // the SIDECARs: small second desks, MELVILLE's own
        for (int n = 1; n <= melville::Hub::numSidecars; ++n)
        {
            auto sp = std::make_unique<PartUI>();
            sp->id = hub->getSidecar (n).port.id;
            sp->title = hub->getSidecar (n).port.title;
            sp->background = juce::Colour (0xff121314);
            sp->minWidth = 1000;
            sp->minHeight = 640;
            sp->content = std::make_unique<melville::SidecarPanel> (*hub, n);
            parts.push_back (std::move (sp));
        }
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);   // (Hawthorne sets its own as the default)
        tooltips = std::make_unique<StudioTooltips>();

        // every part gets its own taskbar button and icon, in the same order every time:
        // Hawthorne up front, the rest down on the taskbar ready to click
        for (auto& p : parts)
        {
            windows.push_back (std::make_unique<PartWindow> (*p));
            taskbar::setWindowIdentity (*windows.back(), p->id, p->title, loadIcon (p->id, 256));
        }
        // one IRVING to start with: a reel brings back the others it had (tests can ask for more)
        const auto testIrvings = juce::SystemStats::getEnvironmentVariable ("MELVILLE_TEST_IRVINGS", "0").getIntValue();   // (tests)
        for (int n = 2; n <= juce::jlimit (1, Hub::maxIrvings, testIrvings); ++n)
            addIrving (n, false);

        auto* barContent = new Bar (*hub, parts, windows);
        barContent->onShowNetwork = [this] { showNetwork(); };
        barContent->onShowClock = [this] { showClock(); };
        barContent->onShowTwain = [this] { showTwain(); };
        barContent->onSessionMenu = [this] (juce::Component& c) { showLibraryMenu (c); };
        barContent->onShowLibrary = [this] { showLibrary(); };
        barContent->onGpu = [this] (bool on)
        {
            props.getUserSettings()->setValue ("gpuDrawing", on);
            props.getUserSettings()->saveIfNeeded();
            melville::gpu::wanted() = on;
            melville::gpu::refreshAll();         // (every window: the parts', the bar, the patchbay...)
        };
        barContent->onMulticore = [this] (bool on)
        {
            props.getUserSettings()->setValue ("multicore", on);
            props.getUserSettings()->saveIfNeeded();
            melville::AudioPool::get().setEnabled (on);
        };
        barContent->onTheme = [this] (partui::Era e)
        {
            partui::setEra (e);
            props.getUserSettings()->setValue ("themeDecade", (int) e);
            props.saveIfNeeded();
            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (auto* c = juce::Desktop::getInstance().getComponent (i)) c->repaint();
        };
        {
            auto& l = melville::library();
            l.show = [this] { showLibrary(); };
            l.showDeck = [this] { showDeck(); };
            l.reelLeaving = [this] (const juce::File& f) { saveStudioWith (f); };
            l.reelArrived = [this] (const juce::File& f) { studioArrived (f); };
        }
        barContent->setSessionName (sessionFile().getFileNameWithoutExtension());
        barContent->canAddIrving = [this] { return nextFreeIrving() > 0; };
        barContent->onAddIrving = [this] { if (auto n = nextFreeIrving()) { addIrving (n, true); refreshBar(); } };
        barContent->onRemoveIrving = [this] (const juce::String& id) { removeIrving (id); };
        bar = std::make_unique<BarWindow> (barContent);
        for (size_t i = 0; i < windows.size(); ++i)
        {
            if (parts[i]->id == "hawthorne") continue;
            windows[i]->show();
            windows[i]->setMinimised (true);
        }
        // every part starts on its defaults, not as the last reel left it; a reel brings its own
        // studio back when it's opened (and one already on the deck brings it back now)
        startClean();
        showPart ("hawthorne");    // Hawthorne, as you'd start the day
        applyClockSettings();      // (MTC out, and Hawthorne's chase)
        {
            // no reel on the deck yet: the library is the first thing you see (as it was in Hawthorne)
            auto& l = melville::library();
            if (l.currentReel && ! l.currentReel().existsAsFile()) showLibrary();
        }
        showFromCommandLine (commandLine);

        // Test hook (the workflow's smoke test): report which parts came up, then quit
        if (const auto boxTest = juce::SystemStats::getEnvironmentVariable ("MELVILLE_BOX_TEST", {}); boxTest.isNotEmpty())
            juce::Timer::callAfterDelay (1500, [boxTest]
            {
                // (a box on the list, to try the SETTINGS window and following a box to a new address: pictures and its address in boxTest)
                auto* o = melville::OscControl::instance();
                if (o == nullptr) return;
                auto st = o->getSettings();
                st.devices = { { melville::typeHawthorne, "Deck", "127.0.0.1", 0, "hawthorne-test", "0123456789abcdef0123456789abcdef" } };
                o->apply (st);
                auto* panel = new BoxSettingsPanel ("hawthorne-test", "Deck");
                juce::Timer::callAfterDelay (6000, [boxTest, panel]
                {
                    juce::FileOutputStream out (juce::File (boxTest).getChildFile ("box-settings.png"));
                    out.setPosition (0); out.truncate();
                    juce::PNGImageFormat().writeImageToStream (panel->createComponentSnapshot (panel->getLocalBounds()), out);
                    delete panel;
                });
                juce::Timer::callAfterDelay (9000, [boxTest]
                {
                    melville::BoxNetwork n;
                    n.fixedIp = true; n.ip = "192.168.1.50"; n.gateway = "192.168.1.1"; n.backlight = false;
                    if (auto* o2 = melville::OscControl::instance())
                        juce::File (boxTest).getChildFile ("box-send.txt").replaceWithText ("sent: [" + o2->sendBoxSettings ("hawthorne-test", n) + "]");
                });
                juce::Timer::callAfterDelay (25000, [boxTest]
                {
                    if (auto* o2 = melville::OscControl::instance())
                        juce::File (boxTest).getChildFile ("box-host.txt").replaceWithText (o2->getSettings().devices.empty() ? juce::String()
                                                                                            : o2->getSettings().devices[0].host);
                });
            });
        // (MELVILLE_SHOW=<part id> opens that part's window at the start: for timing its drawing)
        if (const auto show = juce::SystemStats::getEnvironmentVariable ("MELVILLE_SHOW", {}); show.isNotEmpty())
            for (size_t i = 0; i < windows.size(); ++i)
                if (parts[i]->id == show)
                {
                    windows[i]->show();
                    std::printf ("MELVILLE: showing %s (%s)\n", show.toRawUTF8(), windows[i]->isShowing() ? "on screen" : "not on screen");
                }
        const auto quitAfter = juce::SystemStats::getEnvironmentVariable ("MELVILLE_QUIT_AFTER_MS", {}).getIntValue();
        if (quitAfter > 0)
            juce::Timer::callAfterDelay (quitAfter, [this]
            {
                // pictures of the bar and the patchbay, for checking the look
                const auto snaps = juce::SystemStats::getEnvironmentVariable ("MELVILLE_SNAPSHOT_DIR", {});
                if (snaps.isNotEmpty())
                {
                    auto save = [&] (juce::Component* c, const char* name)
                    {
                        if (c == nullptr) return;
                        juce::FileOutputStream out (juce::File (snaps).getChildFile (name));
                        out.setPosition (0); out.truncate();
                        juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), out);
                    };
                    auto* b = this->barContent();
                    save (b, "bar.png");
                    b->showPatchbay();
                    save (b->getPatchbayContent(), "patchbay.png");
                    if (auto* pv = b->getPatchbayContent())
                        for (auto* c : pv->getChildren())
                            if (auto* vp = dynamic_cast<juce::Viewport*> (c))
                            {
                                save (vp->getViewedComponent(), "patchbay-full.png");
                                // behind the bay (FLIP), then back round
                                for (auto* t : pv->getChildren())
                                    if (auto* tb = dynamic_cast<juce::TextButton*> (t); tb != nullptr && tb->getButtonText() == "FLIP")
                                    {
                                        tb->setToggleState (true, juce::dontSendNotification);
                                        if (tb->onClick) tb->onClick();
                                        save (pv, "patchbay-rear.png");
                                        tb->setToggleState (false, juce::dontSendNotification);
                                        if (tb->onClick) tb->onClick();
                                    }
                                // and the MIDI tab
                                for (auto* t : pv->getChildren())
                                    if (auto* tb = dynamic_cast<juce::TextButton*> (t); tb != nullptr && tb->getButtonText() == "MIDI")
                                    {
                                        tb->triggerClick();
                                        juce::Timer::callAfterDelay (300, [snaps, sp = juce::Component::SafePointer<juce::Component> (vp->getViewedComponent())]
                                        {
                                            if (sp == nullptr) return;
                                            juce::FileOutputStream out (juce::File (snaps).getChildFile ("patchbay-midi.png"));
                                            out.setPosition (0); out.truncate();
                                            juce::PNGImageFormat().writeImageToStream (sp->createComponentSnapshot (sp->getLocalBounds()), out);
                                        });
                                    }
                            }
                    save (bar.get(), "bar-window.png");
                    save (b->getPatchbayWindow(), "patchbay-window.png");
                    save (b->getInterfaceWindow(), "interface-window.png");
                    showNetwork();
                    save (networkWindow.get(), "link-window.png");
                    showClock();
                    save (clockWindow.get(), "clock-window.png");
                    showLibrary();
                    save (libraryWindow.get(), "library-window.png");
                    for (size_t i = 0; i < windows.size(); ++i)
                    {
                        windows[i]->show();
                        save (windows[i].get(), (parts[i]->id + ".png").toRawUTF8());
                    }
                    // every part's settings window (its settings key, clicked)
                    std::function<juce::Button* (juce::Component&)> findSettings = [&] (juce::Component& c) -> juce::Button*
                    {
                        if (auto* b = dynamic_cast<juce::Button*> (&c))
                            if (b->isShowing() && (b->getTooltip().startsWithIgnoreCase ("Settings") || b->getName().equalsIgnoreCase ("Settings"))) return b;
                        for (auto* ch : c.getChildren()) if (auto* b = findSettings (*ch)) return b;
                        return nullptr;
                    };
                    for (size_t i = 0; i < windows.size(); ++i)
                    {
                        windows[i]->show();
                        auto* b = findSettings (*windows[i]);
                        std::printf ("MELVILLE smoke: %-10s settings key %s\n", parts[i]->id.toRawUTF8(), b != nullptr ? "yes" : "NONE");
                        if (b != nullptr) b->triggerClick();
                    }
                    juce::Timer::callAfterDelay (700, [snaps]
                    {
                        for (int w = 0; w < juce::TopLevelWindow::getNumTopLevelWindows(); ++w)
                            if (auto* tw = juce::TopLevelWindow::getTopLevelWindow (w))
                                if (tw->isVisible() && tw->getName().containsIgnoreCase ("settings"))
                                {
                                    juce::FileOutputStream out (juce::File (snaps).getChildFile (tw->getName().replaceCharacter (' ', '-') + ".png"));
                                    out.setPosition (0); out.truncate();
                                    juce::PNGImageFormat().writeImageToStream (tw->createComponentSnapshot (tw->getLocalBounds()), out);
                                }
                    });
                }

                int up = 0;
                for (auto& p : parts)
                {
                    const bool on = p->id == "twain" || p->id.startsWith ("sidecar") || hub->isPartConnected (p->id);
                    up += on ? 1 : 0;
                    std::printf ("MELVILLE smoke: %-10s %s\n", p->id.toRawUTF8(), on ? "running" : "NOT RUNNING");
                }
                // the session file round trip
                const auto sessionTest = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("melville-smoke.melville");
                bool sessionOk = saveSession (sessionTest) && openSession (sessionTest);
                if (auto x = juce::XmlDocument::parse (sessionTest))
                    std::printf ("MELVILLE smoke: session %s, %d parts in it\n", sessionOk ? "saved and reopened" : "FAILED",
                                 x->getNumChildElements() - 1);
                else sessionOk = false;
                std::printf ("MELVILLE smoke: %d of %d parts running, %d cords\n", up, (int) parts.size(),
                             (int) hub->getPatchbay().getAllCords().size());
                std::fflush (stdout);
                // a new reel's clean studio: everything back to nothing, on the desk and bay chosen
                bool freshOk = true;
                {
                    auto before = studioXml();
                    hub->getTwain().feeds[0].cue[0] = 0.7f;          // (a cue mix from the last reel)
                    hub->getTwain().source = melville::TwainNode::ext1;
                    melville::NewStudio made;
                    made.desk = 9; made.usualCables = false; made.bpm = 96.0; made.beatsPerBar = 3;
                    freshStudio (made);
                    const int desk = melville::currentDesk ? melville::currentDesk() : -1;
                    const auto cords = hub->getPatchbay().getAllCords().size();
                    freshOk = (desk == 9 || ! melville::currentDesk) && cords == 0 && melville::transport().beatsPerBar.load() == 3
                              && hub->getTwain().feeds[0].cue[0].load() == 0.0f && hub->getTwain().source.load() == melville::TwainNode::mix;
                    std::printf ("MELVILLE smoke: a new reel's studio %s (desk %d, %d cords, %d/4)\n", freshOk ? "is clean" : "NOT CLEAN",
                                 desk, (int) cords, melville::transport().beatsPerBar.load());
                    made.usualCables = true;
                    freshStudio (made);
                    std::printf ("MELVILLE smoke: with the usual cables, %d cords\n", (int) hub->getPatchbay().getAllCords().size());
                    freshOk = freshOk && hub->getPatchbay().getAllCords().size() > 100;
                    applyStudio (*before, false);
                }
                setApplicationReturnValue (up == (int) parts.size() && sessionOk && freshOk ? 0 : 1);
                // (with pictures to take: a moment for the settings windows first)
                const bool pictures = juce::SystemStats::getEnvironmentVariable ("MELVILLE_SNAPSHOT_DIR", {}).isNotEmpty();
                juce::Timer::callAfterDelay (pictures ? 1500 : 1, [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
            });
    }

    void shutdown() override
    {
        melville::AudioPool::get().setEnabled (false);      // (the audio workers, before the parts go)
        // (and every window's graphics-card context, before any window or its content is deleted: a
        //  context still attached while its window goes crashes on the Mac)
        for (auto* g : melville::gpu::all()) g->detach();
        if (hub != nullptr)
        {
            props.getUserSettings()->setValue ("patch", hub->getPatchbay().toXml().get());
            props.getUserSettings()->setValue ("latencyExtra", hub->extraLatency.load());
            props.getUserSettings()->setValue ("tempoBpm", melville::transport().bpm.load());
            saveClockSettings();
            props.getUserSettings()->setValue ("twain", melville::twainToXml (hub->getTwain()).get());
            {
                juce::XmlElement sx ("SIDECARS");
                for (int n = 1; n <= melville::Hub::numSidecars; ++n) sx.addChildElement (melville::sidecarToXml (hub->getSidecar (n)).release());
                props.getUserSettings()->setValue ("sidecars", &sx);
            }
            props.getUserSettings()->setValue ("tempoBeatsPerBar", melville::transport().beatsPerBar.load());
            hub->getNetwork().saveSettings (*props.getUserSettings());
            if (auto xml = hub->deviceManager.createStateXml())
                props.getUserSettings()->setValue ("audio", xml.get());
        }
        // the studio goes back with the reel on the deck
        if (auto& f = melville::library().currentReel) saveStudioWith (f());
        for (auto& p : parts) if (p->shutdown) p->shutdown();   // Hawthorne finishes any take first

        // dialogs a part left open (IRVING's plug-in manager, say) go before the part does
        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto* dw = dynamic_cast<juce::DialogWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)))
            {
                dw->exitModalState (0);
                delete dw;
            }
        juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
        melville::closePanels();      // (the parts' settings windows, before the parts)

        networkWindow = nullptr;
        clockWindow = nullptr;
        phonesNames.stopTimer();
        osc = nullptr;
        phones = nullptr;
        if (libraryWindow != nullptr)
        {
            if (auto& v = melville::library().view) if (auto* c = v()) c->setLookAndFeel (nullptr);
            libraryWindow->clearContentComponent(); libraryWindow = nullptr;   // (the view is Hawthorne's)
        }
        {
            auto& l = melville::library();
            l.show = l.showDeck = nullptr;
            l.reelLeaving = l.reelArrived = nullptr;
        }
        mtcOut = nullptr;
        bar = nullptr;
        windows.clear();
        while (! parts.empty()) parts.pop_back();               // the parts close their devices
        hub = nullptr;
        props.closeFiles();
        tooltips = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    //==========================================================================
    // More than one IRVING: each its own window, taskbar button and patch panel

    int nextFreeIrving() const
    {
        for (int n = 2; n <= melville::Hub::maxIrvings; ++n)
        {
            bool used = false;
            for (auto& p : parts) used = used || p->id == melville::Hub::irvingId (n);
            if (! used) return n;
        }
        return 0;
    }

    int countIrvings() const
    {
        int n = 0;
        for (auto& p : parts) n += p->id.startsWith ("pequod") ? 1 : 0;
        return n;
    }

    void addIrving (int n, bool show)
    {
        using namespace melville;
        auto ui = parts::makePequod (n);
        // after the other IRVINGs, so they sit together on the bar and the taskbar
        size_t at = 0;
        for (size_t k = 0; k < parts.size(); ++k) if (parts[k]->id.startsWith ("pequod")) at = k + 1;
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        auto window = std::make_unique<PartWindow> (*ui);
        taskbar::setWindowIdentity (*window, ui->id, ui->title, loadIcon (ui->id, 256));
        auto* w = window.get();
        parts.insert (parts.begin() + (long) at, std::move (ui));
        windows.insert (windows.begin() + (long) at, std::move (window));
        if (show) w->show();
        props.getUserSettings()->setValue ("irvings", countIrvings());
    }

    void removeIrving (const juce::String& id)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Remove " + melville::Hub::irvingTitle (id.getTrailingIntValue()) + "?",
            "Its rack closes and its patch panel goes. Its cables come back if you open it again.", "Remove", "Cancel", nullptr,
            juce::ModalCallbackFunction::create ([this, id] (int ok)
            {
                if (! ok) return;
                dropIrving (id);
                refreshBar();
            }));
    }

    /** Closes an extra IRVING without asking (a reel that didn't have it, or a fresh start). */
    void dropIrving (const juce::String& id)
    {
        for (size_t k = 0; k < parts.size(); ++k)
            if (parts[k]->id == id)
            {
                windows.erase (windows.begin() + (long) k);       // the window first (it shows the part)
                parts.erase (parts.begin() + (long) k);           // the part closes its device
                break;
            }
        hub->releasePart (id);
        props.getUserSettings()->setValue ("irvings", countIrvings());
    }

    /** The extra IRVINGs (2 and up) that are open. */
    juce::StringArray extraIrvings() const
    {
        juce::StringArray ids;
        for (auto& p : parts)
            if (p->id.startsWith ("pequod") && p->id.getTrailingIntValue() >= 2) ids.add (p->id);
        return ids;
    }

    //==========================================================================
    // The session: one file for the whole studio

    static constexpr const char* sessionExtension = ".melville";

    juce::File sessionFile()
    {
        const auto path = props.getUserSettings()->getValue ("session");
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }

    static juce::File sessionsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("MELVILLE").getChildFile ("Sessions");
    }

    void setSessionFile (const juce::File& f)
    {
        props.getUserSettings()->setValue ("session", f.getFullPathName());
        if (bar != nullptr)
            if (auto* b = barContent()) b->setSessionName (f.getFileNameWithoutExtension());
    }

    void showSessionMenu (juce::Component& target)
    {
        juce::PopupMenu m;
        const auto current = sessionFile();
        m.addItem ("Save session" + (current.existsAsFile() ? juce::String (" \"" + current.getFileNameWithoutExtension() + "\"") : juce::String()),
                   [this] { const auto f = sessionFile(); if (f.existsAsFile()) saveSession (f); else chooseSession (true); });
        m.addItem ("Save session as...", [this] { chooseSession (true); });
        m.addItem ("Open session...",    [this] { chooseSession (false); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
    }

    void chooseSession (bool saving)
    {
        sessionsFolder().createDirectory();
        const auto start = sessionFile().existsAsFile() ? sessionFile() : sessionsFolder().getChildFile (juce::String ("Session") + sessionExtension);
        sessionChooser = std::make_unique<juce::FileChooser> (saving ? "Save the MELVILLE session" : "Open a MELVILLE session", start,
                                                              juce::String ("*") + sessionExtension);
        const int flags = saving ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting)
                                 : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
        sessionChooser->launchAsync (flags, [this, saving] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            if (saving) saveSession (f.withFileExtension (sessionExtension));
            else        openSession (f);
        });
    }

    /** The whole studio as XML: tempo and timecode, the patch, and every part's state. */
    std::unique_ptr<juce::XmlElement> studioXml()
    {
        auto root = std::make_unique<juce::XmlElement> ("MELVILLE_SESSION");
        root->setAttribute ("version", 1);
        root->setAttribute ("irvings", countIrvings());
        root->addChildElement (hub->getPatchbay().toXml().release());
        {
            auto& t = melville::transport();
            auto& c = hub->getClock();
            auto* tempo = root->createNewChildElement ("TEMPO");
            tempo->setAttribute ("bpm", t.bpm.load());
            tempo->setAttribute ("beatsPerBar", t.beatsPerBar.load());
            tempo->setAttribute ("barOne", t.barOne.load());
            tempo->setAttribute ("tcRate", t.tcRate.load());
            tempo->setAttribute ("tcStart", t.tcStart.load());
            tempo->setAttribute ("clickOn", c.clickOn.load());
            tempo->setAttribute ("clickGain", (double) c.clickGain.load());
        }
        root->addChildElement (melville::twainToXml (hub->getTwain()).release());
        for (int n = 1; n <= melville::Hub::numSidecars; ++n) root->addChildElement (melville::sidecarToXml (hub->getSidecar (n)).release());
        for (auto& [id, sp] : melville::sessionParts())
            if (sp.save)
                if (auto x = sp.save())
                {
                    auto* part = root->createNewChildElement ("PART");
                    part->setAttribute ("id", id);
                    part->addChildElement (x.release());
                }
        return root;
    }

    /** Puts the studio back as it was saved. withReel: also put that reel on Hawthorne's deck. */
    void applyStudio (const juce::XmlElement& root, bool withReel)
    {
        // the IRVINGs it had (their racks come back below)
        bool added = false;
        for (auto* part : root.getChildWithTagNameIterator ("PART"))
        {
            const auto id = part->getStringAttribute ("id");
            const int n = id.getTrailingIntValue();
            if (! id.startsWith ("pequod") || n < 2 || n > melville::Hub::maxIrvings) continue;
            bool have = false;
            for (auto& p : parts) have = have || p->id == id;
            if (! have) { addIrving (n, false); added = true; }
        }
        if (added) refreshBar();

        if (auto* patch = root.getChildByName ("PATCH"))
            hub->getPatchbay().fromXml (*patch);
        if (auto* tw = root.getChildByName ("TWAIN"))
        {
            melville::twainFromXml (hub->getTwain(), *tw);
            for (auto& p : parts)
                if (auto* tp = dynamic_cast<melville::TwainPanel*> (p->content.get())) tp->refresh();
        }
        for (auto* e : root.getChildWithTagNameIterator ("SIDECAR"))
            for (int n = 1; n <= melville::Hub::numSidecars; ++n)
                if (hub->getSidecar (n).port.id == e->getStringAttribute ("id")) melville::sidecarFromXml (hub->getSidecar (n), *e);   // (the window sees rev change)

        const auto& sessions = melville::sessionParts();
        for (auto* part : root.getChildWithTagNameIterator ("PART"))
        {
            const auto id = part->getStringAttribute ("id");
            if (id == "hawthorne" && ! withReel) continue;
            auto it = sessions.find (id);
            if (it != sessions.end() && it->second.load && part->getFirstChildElement() != nullptr)
                it->second.load (*part->getFirstChildElement());
        }
        if (auto* tempo = root.getChildByName ("TEMPO"))
        {
            melville::setTempo (tempo->getDoubleAttribute ("bpm", 120.0), tempo->getIntAttribute ("beatsPerBar", 4),
                                tempo->getDoubleAttribute ("barOne", 0.0));
            melville::setTimecode (tempo->getIntAttribute ("tcRate", melville::transport().tcRate.load()),
                                   tempo->getDoubleAttribute ("tcStart", melville::transport().tcStart.load()));
            auto& c = hub->getClock();
            c.clickOn = tempo->getBoolAttribute ("clickOn", c.clickOn.load());
            c.clickGain = (float) tempo->getDoubleAttribute ("clickGain", c.clickGain.load());
        }
    }

    bool saveSession (const juce::File& f)
    {
        if (! studioXml()->writeTo (f))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MELVILLE", "Couldn't save " + f.getFullPathName());
            return false;
        }
        setSessionFile (f);
        return true;
    }

    bool openSession (const juce::File& f)
    {
        auto root = juce::XmlDocument::parse (f);
        if (root == nullptr || ! root->hasTagName ("MELVILLE_SESSION"))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MELVILLE", f.getFileName() + " isn't a MELVILLE session.");
            return false;
        }
        applyStudio (*root, true);
        setSessionFile (f);
        return true;
    }

    //==========================================================================
    // The library: each reel keeps the whole studio with it

    static constexpr const char* studioFileName = "MELVILLE.studio";

    void saveStudioWith (const juce::File& reelFile)
    {
        if (! reelFile.existsAsFile()) return;
        auto x = studioXml();
        x->setAttribute ("reel", reelFile.getFileName());
        x->writeTo (reelFile.getParentDirectory().getChildFile (studioFileName));
    }

    void studioArrived (const juce::File& reelFile)
    {
        // a reel that has a studio saved with it brings it back; one without (a new reel) gets a
        // clean studio: no mix, no racks, no patterns - as its new-session wizard settled it
        auto& lib = melville::library();
        const auto made = lib.newStudioPending ? lib.newStudio : melville::NewStudio {};
        lib.newStudioPending = false;
        auto x = juce::XmlDocument::parse (reelFile.getParentDirectory().getChildFile (studioFileName));
        const bool saved = x != nullptr && x->hasTagName ("MELVILLE_SESSION");
        // nothing carries over from the reel before: the IRVINGs it didn't have close, and every
        // part starts clean before the reel's own studio (if it has one) goes on top
        juce::StringArray keep;
        if (saved)
            for (auto* part : x->getChildWithTagNameIterator ("PART")) keep.add (part->getStringAttribute ("id"));
        bool dropped = false;
        for (auto& id : extraIrvings())
            if (! keep.contains (id)) { dropIrving (id); dropped = true; }
        if (dropped) refreshBar();
        if (saved)
        {
            melville::NewStudio blank;
            blank.bpm = 120.0;
            freshStudio (blank);
            applyStudio (*x, false);
        }
        else
            freshStudio (made);
        if (bar != nullptr)
            if (auto* b = barContent()) b->setSessionName (reelFile.getParentDirectory().getParentDirectory().getFileName()
                                                            + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + reelFile.getFileNameWithoutExtension());
    }

    void startClean()
    {
        // (development hooks that set a part up for pictures keep what they set)
        for (auto* dev : { "ALCOTT_PREVIEW", "POE_DEMO", "ALCOTT_KEYS" })
            if (juce::SystemStats::getEnvironmentVariable (dev, {}).isNotEmpty()) return;
        auto& l = melville::library();
        if (l.currentReel && l.currentReel().existsAsFile()) { studioArrived (l.currentReel()); return; }
        melville::NewStudio clean;
        clean.bpm = 120.0;
        clean.beatsPerBar = 4;
        clean.usualCables = true;
        freshStudio (clean);
    }

    /** A clean studio for a new reel: every part back to nothing (WHITMAN on the desk chosen),
        and the patchbay with the usual cables or none. The tempo is the reel's own. */
    void freshStudio (const melville::NewStudio& made)
    {
        for (auto& [id, sp] : melville::sessionParts())
            if (id != "hawthorne" && sp.fresh)
                sp.fresh (made);
        hub->getTwain().freshSession();            // (the players' mixes were the last reel's)
        if (made.usualCables) hub->defaultPatch();
        else                  hub->getPatchbay().clearAll();
        if (made.bpm > 0.0) melville::setTempo (made.bpm, made.beatsPerBar, 0.0);
    }

    void showLibrary()
    {
        auto& l = melville::library();
        if (! l.view) return;
        if (libraryWindow == nullptr)
        {
            libraryWindow = std::make_unique<melville::ToolWindow> (juce::String (juce::CharPointer_UTF8 ("MELVILLE \xc2\xb7 LIBRARY")));
            auto* view = l.view();
            // MELVILLE's look, not Hawthorne's
            view->setLookAndFeel (&lookAndFeel);
            if (l.style)
                l.style (melville::Colours::accent, juce::Colour (0xff10201e), melville::Colours::bg, melville::Colours::panel,
                         melville::Colours::text, melville::Colours::textDim, melville::loadIcon ("melville", 128));
            view->setSize (1300, 820);
            view->setVisible (true);
            melville::frameWindow (*libraryWindow, view, false, "Library", melville::Colours::accent, melville::loadIcon ("melville", 64));
            libraryWindow->setResizable (true, false);
            libraryWindow->setResizeLimits (900, 560, 6000, 4000);
            libraryWindow->centreWithSize (libraryWindow->getWidth(), libraryWindow->getHeight());
        }
        if (l.refresh) l.refresh();
        libraryWindow->setVisible (true);
        libraryWindow->toFront (true);
    }

    void showDeck()
    {
        if (libraryWindow != nullptr) libraryWindow->setVisible (false);
        showPart ("hawthorne");
    }

    void showLibraryMenu (juce::Component& target)
    {
        juce::PopupMenu m;
        auto& l = melville::library();
        const auto reel = l.currentReel ? l.currentReel() : juce::File();
        m.addItem ("Open the library", [this] { showLibrary(); });
        m.addItem ("Session sheet (notes, track sheet, take log, photos)", reel.existsAsFile(), false, [] { if (auto& f = melville::library().showSheet) f(); });
        m.addSeparator();
        m.addItem ("Save the studio with \"" + (reel.existsAsFile() ? reel.getFileNameWithoutExtension() : juce::String ("the reel")) + "\"",
                   reel.existsAsFile(), false, [this, reel] { saveStudioWith (reel); });
        m.addSeparator();
        m.addItem ("Export the studio to a file...", [this] { chooseSession (true); });
        m.addItem ("Import a studio file...",       [this] { chooseSession (false); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
    }

    void refreshBar()
    {
        if (bar != nullptr)
            if (auto* b = barContent())
            {
                b->rebuildTiles();
                bar->setContentComponentSize (b->getWidth(), b->getHeight());
            }
    }

    void showNetwork()
    {
        if (networkWindow == nullptr)
        {
            auto& net = hub->getNetwork();
            melville::parts::LinkSend send;
            send.sender = &net.getSender();
            send.isOn = [&net] { return net.isSending(); };
            send.setOn = [&net] (bool on, juce::String& err) { return net.setSending (on, err); };
            send.channels = [&net] { return net.getSendChannels(); };
            send.setChannels = [&net] (int c) { net.setSendChannels (c); };
            networkWindow = melville::parts::makeNetworkWindow (net.getReceiver(), send, [this]
            {
                hub->getNetwork().saveSettings (*props.getUserSettings());
                props.saveIfNeeded();
            });
        }
        networkWindow->setVisible (true);
        networkWindow->toFront (true);
    }

    melville::Bar* barContent() const
    {
        if (bar == nullptr) return nullptr;
        auto* f = dynamic_cast<melville::FramedContent*> (bar->getContentComponent());
        return dynamic_cast<melville::Bar*> (f != nullptr ? f->getContent() : bar->getContentComponent());
    }

    void systemRequestedQuit() override { quit(); }
    // a pinned part's taskbar button runs MELVILLE.exe --show=<part>: bring that part up
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (! showFromCommandLine (commandLine) && bar != nullptr) bar->toFront (true);
    }

    bool showFromCommandLine (const juce::String& commandLine)
    {
        const auto id = commandLine.fromFirstOccurrenceOf ("--show=", false, true).upToFirstOccurrenceOf (" ", false, false).unquoted().trim();
        for (size_t i = 0; id.isNotEmpty() && i < parts.size(); ++i)
            if (parts[i]->id.equalsIgnoreCase (id)) { windows[i]->show(); return true; }
        return false;
    }

private:
    juce::ApplicationProperties props;
    std::unique_ptr<juce::FileChooser> sessionChooser;
    melville::MelvilleLookAndFeel lookAndFeel;
    std::unique_ptr<melville::Hub> hub;
    std::unique_ptr<StudioTooltips> tooltips;
    std::vector<std::unique_ptr<melville::PartUI>> parts;
    std::vector<std::unique_ptr<melville::PartWindow>> windows;
    std::unique_ptr<melville::BarWindow> bar;
    std::unique_ptr<juce::DocumentWindow> networkWindow, clockWindow, libraryWindow;
    std::unique_ptr<melville::PhonesServer> phones;
    std::unique_ptr<melville::OscControl> osc;
    struct Every : juce::Timer { std::function<void()> f; void timerCallback() override { f(); } } phonesNames;

    void showTwain() { showPart ("twain"); }

    /** A part's window, up front. */
    void showPart (const juce::String& id)
    {
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i]->id == id) { windows[i]->show(); return; }
    }

    std::unique_ptr<melville::MtcOut> mtcOut;
    melville::ClockPanel::Settings clockSettings;

    void loadClockSettings()
    {
        auto* s = props.getUserSettings();
        auto& c = hub->getClock();
        auto& t = melville::transport();
        c.clickOn = s->getBoolValue ("clickOn", false);
        c.clickOnlyRecording = s->getBoolValue ("clickOnlyRecording", false);
        c.accentGain = s->getBoolValue ("clickAccent", true) ? 1.0f : 0.7f;
        c.clickGain = (float) s->getDoubleValue ("clickGain", 0.25);
        c.ltcOn = s->getBoolValue ("ltcOn", true);
        c.ltcGain = (float) s->getDoubleValue ("ltcGain", 0.3);
        t.tcRate = s->getIntValue ("tcRate", 1);
        t.tcStart = s->getDoubleValue ("tcStart", 0.0);
        clockSettings.mtcOut = s->getValue ("mtcOut");
        clockSettings.mtcIn = s->getValue ("mtcIn");
        clockSettings.chase = s->getIntValue ("chase", 0);
    }

    void saveClockSettings()
    {
        auto* s = props.getUserSettings();
        auto& c = hub->getClock();
        auto& t = melville::transport();
        s->setValue ("clickOn", c.clickOn.load());
        s->setValue ("clickOnlyRecording", c.clickOnlyRecording.load());
        s->setValue ("clickAccent", c.accentGain.load() > 0.85f);
        s->setValue ("clickGain", (double) c.clickGain.load());
        s->setValue ("ltcOn", c.ltcOn.load());
        s->setValue ("ltcGain", (double) c.ltcGain.load());
        s->setValue ("tcRate", t.tcRate.load());
        s->setValue ("tcStart", t.tcStart.load());
        s->setValue ("mtcOut", clockSettings.mtcOut);
        s->setValue ("mtcIn", clockSettings.mtcIn);
        s->setValue ("chase", clockSettings.chase);
    }

    void applyClockSettings()
    {
        if (mtcOut != nullptr && ! mtcOut->open (clockSettings.mtcOut))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "MELVILLE", "Couldn't open that MIDI output for MTC.");
        if (auto& f = melville::transport().setChase) f (clockSettings.chase, clockSettings.mtcIn);
    }

    void showClock()
    {
        if (clockWindow == nullptr)
        {
            clockWindow = std::make_unique<melville::ToolWindow> (juce::String (juce::CharPointer_UTF8 ("MELVILLE \xc2\xb7 CLOCK")));
            auto* panel = new melville::ClockPanel (hub->getClock(), clockSettings);
            panel->onSettingsChanged = [this] (const melville::ClockPanel::Settings& s)
            {
                clockSettings = s;
                applyClockSettings();
                saveClockSettings();
                props.saveIfNeeded();
            };
            melville::frameWindow (*clockWindow, panel, true, "Clock", melville::Colours::accent, melville::loadIcon ("melville", 64),
                                   melville::WindowTitleBar::minimise | melville::WindowTitleBar::close);
            clockWindow->setResizable (false, false);
            clockWindow->centreWithSize (clockWindow->getWidth(), clockWindow->getHeight());
        }
        clockWindow->setVisible (true);
        clockWindow->toFront (true);
    }
};

START_JUCE_APPLICATION (MelvilleApplication)
