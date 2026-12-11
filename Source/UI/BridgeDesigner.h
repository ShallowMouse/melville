#pragma once
// TWAIN's meter bridge page designer: each bridge's own HAWTHORNE, WHITMAN and TIME pages, laid
// out by dragging blocks (meters, the master, a big VU, the tape counter and its readouts, the
// markers, a scope, labels) about a picture of its screen. Placed in fractions of the screen, so a
// design fits any bridge from 1920 x 480 to 4K. Every change goes to the bridge at once.

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Core/TwainNode.h"
#include "MelvilleLookAndFeel.h"

namespace melville
{

class BridgeDesigner : public juce::Component, private juce::Timer
{
public:
    struct Bridge { juce::String serial, name; };

    BridgeDesigner (TwainNode& t, std::vector<Bridge> list) : twain (t), bridges (std::move (list))
    {
        const auto accent = Colours::forPart ("twain");
        if (bridges.empty()) bridges.push_back ({ "", "No meter bridge paired yet (designs keep for any)" });
        for (size_t i = 0; i < bridges.size(); ++i) bridgePick.addItem (bridges[i].name, (int) i + 1);
        bridgePick.setSelectedItemIndex (0, juce::dontSendNotification);
        bridgePick.onChange = [this] { loadPage(); };
        bridgePick.setTooltip ("Which meter bridge's pages you're designing (each has its own)");
        addAndMakeVisible (bridgePick);

        juce::String group;
        for (size_t i = 0; i < shapes.size(); ++i)
        {
            if (group != shapes[i].group) { group = shapes[i].group; shapePick.addSectionHeading (group); }
            shapePick.addItem (juce::String (shapes[i].first) + " x " + juce::String (shapes[i].second) + "   " + shapes[i].note, (int) i + 1);
        }
        shapePick.onChange = [this] { saveShape(); resized(); repaint(); };
        shapePick.setTooltip ("Its screen's shape, so the picture here matches it (the design fits any size)");
        addAndMakeVisible (shapePick);

        const char* pageNames[] = { "HAWTHORNE", "WHITMAN", "TIME", "SIDECAR" };
        for (int t = 0; t < (int) TwainNode::shownPages.size(); ++t)
        {
            const int p = TwainNode::shownPages[(size_t) t];
            auto* b = pageTabs.add (new juce::TextButton (pageNames[t]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (41);
            b->setColour (juce::TextButton::buttonOnColourId, accent.darker (0.3f));
            b->onClick = [this, p] { if (page != p) { page = p; loadPage(); } };
            b->setTooltip (juce::String ("The page it shows for ") + (p == TwainNode::pageTime ? juce::String ("TWAIN's TIME key") : juce::String (pageNames[t])));
            addAndMakeVisible (b);
        }
        pageTabs[0]->setToggleState (true, juce::dontSendNotification);

        for (auto& k : kinds)
        {
            auto* b = palette.add (new juce::TextButton (k.label));
            b->setTooltip (juce::String (k.tip) + ". Click to add it, or drag it onto the screen");
            b->addMouseListener (this, false);
            b->getProperties().set ("kind", k.type);
            addAndMakeVisible (b);
        }

        builtIn.setButtonText ("Start from the built-in page");
        builtIn.setTooltip ("Lay this page out as the bridge draws it by itself, to change from there");
        builtIn.onClick = [this] { blocks = defaults (page); selected = -1; changed(); };
        clearAll.setButtonText ("Use the built-in page");
        clearAll.setTooltip ("No design: the bridge draws this page by itself (it fits whatever's on the tape or desk)");
        clearAll.onClick = [this] { blocks.clear(); selected = -1; changed(); };
        remove.setButtonText ("Delete block");
        remove.onClick = [this] { deleteSelected(); };
        for (auto* b : { &builtIn, &clearAll, &remove }) addAndMakeVisible (b);

        // the selected block's settings
        for (auto* l : { &fromLabel, &toLabel, &rowsLabel, &trackLabel, &textLabel, &colourLabel })
        {
            l->setColour (juce::Label::textColourId, Colours::text);
            l->setFont (juce::Font (juce::FontOptions (13.0f)));
            addChildComponent (l);
        }
        auto number = [this] (juce::Slider& s, double lo, double hi, const char* key, const juce::String& tip)
        {
            s.setSliderStyle (juce::Slider::IncDecButtons);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 48, 22);
            s.setRange (lo, hi, 1.0);
            s.setTooltip (tip);
            s.onValueChange = [this, &s, key] { setProp (key, (int) s.getValue()); };
            addChildComponent (s);
        };
        number (fromS, 1, 64, "from", "The first track it meters");
        number (toS, 0, 64, "to", "The last track it meters (0: the last there is)");
        number (rowsS, 0, 4, "rows", "Rows of meters (0: as many as fit its shape)");
        number (trackS, 0, 64, "track", "The track it meters (0: the mix, the louder of the main pair)");
        auto toggle = [this] (juce::ToggleButton& t, const char* text, const char* key, const juce::String& tip)
        {
            t.setButtonText (text);
            t.setTooltip (tip);
            t.onClick = [this, &t, key] { setProp (key, t.getToggleState()); };
            addChildComponent (t);
        };
        toggle (mainsT, "With the master / main pair", "mains", "The master (Hawthorne) or main pair (WHITMAN) after the tracks");
        toggle (namesT, "Names under them", "names", "Each track's name strip");
        toggle (scaleT, "A dB scale", "scale", "The dB marks down the left");
        toggle (clockT, "The tape time in it", "clock", "The counter, bar and beat and what the deck's doing, in the middle of the bar");
        styleBox.addItem ("VU, with a needle", 1);
        styleBox.addItem ("A big bargraph", 2);
        styleBox.onChange = [this] { setProp ("style", styleBox.getSelectedId() == 2 ? "bar" : "vu"); };
        addChildComponent (styleBox);
        textEd.onTextChange = [this] { setProp ("text", textEd.getText()); };
        colourEd.onTextChange = [this] { setProp ("colour", colourEd.getText().retainCharacters ("0123456789abcdefABCDEF").substring (0, 6)); };
        colourEd.setTooltip ("Its colour, as rrggbb (blank: cream)");
        for (auto* e : { &textEd, &colourEd })
        {
            e->setColour (juce::TextEditor::backgroundColourId, Colours::bg);
            e->setColour (juce::TextEditor::textColourId, Colours::text);
            addChildComponent (e);
        }

        setWantsKeyboardFocus (true);
        setSize (1500, 600);
        loadPage();
        startTimerHz (10);
    }

    // ---- what's drawn
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Colours::panel);
        const auto accent = Colours::forPart ("twain");
        g.setColour (accent);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText ("BLOCKS", paletteArea.withHeight (20), juce::Justification::centredLeft);
        g.drawText ("THIS BLOCK", propsArea.withHeight (20), juce::Justification::centredLeft);

        // the screen, and its grid
        g.setColour (juce::Colours::black);
        g.fillRect (screen.expanded (6));
        g.setColour (juce::Colour (0xff0e0e0f));
        g.fillRect (screen);
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        for (int k = 1; k < gridX; ++k) g.drawVerticalLine (screen.getX() + screen.getWidth() * k / gridX, (float) screen.getY(), (float) screen.getBottom());
        for (int k = 1; k < gridY; ++k) g.drawHorizontalLine (screen.getY() + screen.getHeight() * k / gridY, (float) screen.getX(), (float) screen.getRight());

        if (blocks.empty())
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (16.0f)));
            g.drawFittedText ("The built-in page: the bridge lays this one out by itself.\n"
                              "Add blocks from the left, or start from the built-in page, to design your own.",
                              screen.reduced (20), juce::Justification::centred, 3);
        }
        for (int i = 0; i < (int) blocks.size(); ++i) drawBlock (g, i);

        // a drop on its way in
        if (dropKind.isNotEmpty() && screen.contains (dropAt))
        {
            g.setColour (accent.withAlpha (0.5f));
            g.drawRect (juce::Rectangle<int> (90, 60).withCentre (dropAt), 2);
        }
        if (selected < 0)
        {
            g.setColour (Colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawFittedText ("Click a block on the screen to change it. Drag to move it, drag its corner to size it; "
                              "DELETE removes it, the arrow keys nudge it.", propsArea.withTrimmedTop (28).withHeight (80),
                              juce::Justification::topLeft, 5);
        }
        else
        {
            g.setColour (Colours::text);
            g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
            g.drawText (kindOf (type (selected)).label, propsArea.withTrimmedTop (26).withHeight (22), juce::Justification::centredLeft);
            g.setColour (Colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawFittedText (kindOf (type (selected)).tip, propsArea.withTrimmedTop (50).withHeight (34), juce::Justification::topLeft, 2);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        auto top = r.removeFromTop (30);
        bridgePick.setBounds (top.removeFromLeft (360));
        top.removeFromLeft (10);
        shapePick.setBounds (top.removeFromLeft (290));
        top.removeFromLeft (20);
        for (auto* b : pageTabs) b->setBounds (top.removeFromLeft (120).reduced (2, 0));
        r.removeFromTop (12);
        paletteArea = r.removeFromLeft (170);
        r.removeFromLeft (14);
        propsArea = r.removeFromRight (250);
        r.removeFromRight (14);
        auto bottom = r.removeFromBottom (30);
        builtIn.setBounds (bottom.removeFromLeft (220));
        bottom.removeFromLeft (10);
        clearAll.setBounds (bottom.removeFromLeft (200));
        r.removeFromBottom (10);

        // the screen, its shape, as big as fits
        const int sw = shapes[(size_t) shapeIndex()].first, sh = shapes[(size_t) shapeIndex()].second;
        const float aspect = (float) sw / (float) sh;
        auto avail = r.reduced (8);
        int w = avail.getWidth(), h = juce::roundToInt ((float) w / aspect);
        if (h > avail.getHeight()) { h = avail.getHeight(); w = juce::roundToInt ((float) h * aspect); }
        screen = juce::Rectangle<int> (w, h).withCentre (avail.getCentre());

        auto p = paletteArea.withTrimmedTop (26);
        for (auto* b : palette) { b->setBounds (p.removeFromTop (30)); p.removeFromTop (4); }

        fromLabel.setText ("From track", juce::dontSendNotification);
        toLabel.setText ("To track", juce::dontSendNotification);
        rowsLabel.setText ("Rows", juce::dontSendNotification);
        trackLabel.setText ("Track", juce::dontSendNotification);
        textLabel.setText ("Words", juce::dontSendNotification);
        colourLabel.setText ("Colour", juce::dontSendNotification);
        remove.setBounds (propsArea.withTrimmedBottom (0).removeFromBottom (30).removeFromLeft (150));
        showProps();
    }

    /** The selected block's settings, one under another (only its own). */
    void layoutProps()
    {
        auto q = propsArea.withTrimmedTop (92);
        auto row = [&q] (int h = 26) { auto rr = q.removeFromTop (h); q.removeFromTop (6); return rr; };
        auto labelled = [&] (juce::Label& l, juce::Component& c)
        {
            if (! c.isVisible()) return;
            auto rr = row();
            l.setBounds (rr.removeFromLeft (90));
            c.setBounds (rr);
        };
        labelled (fromLabel, fromS);
        labelled (toLabel, toS);
        labelled (rowsLabel, rowsS);
        labelled (trackLabel, trackS);
        if (styleBox.isVisible()) styleBox.setBounds (row());
        for (auto* t : { &mainsT, &namesT, &scaleT, &clockT }) if (t->isVisible()) t->setBounds (row (24));
        labelled (textLabel, textEd);
        labelled (colourLabel, colourEd);
    }

    // ---- the mouse: select, move, size; a drop from the palette
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (auto* b = dynamic_cast<juce::TextButton*> (e.eventComponent); b != nullptr && palette.contains (b))
        {
            dropKind = b->getProperties()["kind"].toString();
            return;
        }
        grabKeyboardFocus();
        const auto pos = e.getEventRelativeTo (this).getPosition();
        selected = -1;
        for (int i = (int) blocks.size(); --i >= 0;)
            if (blockRect (i).expanded (4).contains (pos)) { selected = i; break; }
        if (selected >= 0)
        {
            const auto br = blockRect (selected);
            sizing = juce::Rectangle<int> (br.getRight() - 14, br.getBottom() - 14, 18, 18).contains (pos);
            grabAt = pos;
            grabFrac = frac (selected);
        }
        showProps();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto pos = e.getEventRelativeTo (this).getPosition();
        if (dropKind.isNotEmpty()) { dropAt = pos; repaint(); return; }
        if (selected < 0 || screen.isEmpty()) return;
        const float dx = (float) (pos.x - grabAt.x) / (float) screen.getWidth(), dy = (float) (pos.y - grabAt.y) / (float) screen.getHeight();
        auto f = grabFrac;
        if (sizing)
            f = f.withSize (snap (juce::jmax (0.02f, f.getWidth() + dx), gridX), snap (juce::jmax (0.03f, f.getHeight() + dy), gridY));
        else
            f.setPosition (snap (f.getX() + dx, gridX), snap (f.getY() + dy, gridY));
        f.setX (juce::jlimit (0.0f, 1.0f - juce::jmin (1.0f, f.getWidth()), f.getX()));
        f.setY (juce::jlimit (0.0f, 1.0f - juce::jmin (1.0f, f.getHeight()), f.getY()));
        f.setWidth (juce::jmin (f.getWidth(), 1.0f - f.getX()));
        f.setHeight (juce::jmin (f.getHeight(), 1.0f - f.getY()));
        setFrac (selected, f);
        pending = true;
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dropKind.isNotEmpty())
        {
            const auto pos = e.getEventRelativeTo (this).getPosition();
            // a click (no drag) adds it in the middle; a drop, where it landed
            const bool dropped = screen.contains (pos) && e.getDistanceFromDragStart() > 6;
            if (dropped || e.getDistanceFromDragStart() <= 6)
                addBlock (dropKind, dropped ? juce::Point<float> ((float) (pos.x - screen.getX()) / (float) screen.getWidth(),
                                                                  (float) (pos.y - screen.getY()) / (float) screen.getHeight())
                                            : juce::Point<float> (0.5f, 0.5f));
            dropKind = {};
            repaint();
            return;
        }
        if (pending) changed();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto pos = e.getEventRelativeTo (this).getPosition();
        auto cursor = juce::MouseCursor::NormalCursor;
        for (int i = (int) blocks.size(); --i >= 0;)
        {
            const auto br = blockRect (i);
            if (juce::Rectangle<int> (br.getRight() - 14, br.getBottom() - 14, 18, 18).contains (pos)) { cursor = juce::MouseCursor::BottomRightCornerResizeCursor; break; }
            if (br.contains (pos)) { cursor = juce::MouseCursor::DraggingHandCursor; break; }
        }
        setMouseCursor (cursor);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (selected < 0) return false;
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { deleteSelected(); return true; }
        const float sx = 1.0f / gridX, sy = 1.0f / gridY;
        auto f = frac (selected);
        if (k == juce::KeyPress::leftKey)  f.setX (juce::jmax (0.0f, f.getX() - sx));
        else if (k == juce::KeyPress::rightKey) f.setX (juce::jmin (1.0f - f.getWidth(), f.getX() + sx));
        else if (k == juce::KeyPress::upKey)    f.setY (juce::jmax (0.0f, f.getY() - sy));
        else if (k == juce::KeyPress::downKey)  f.setY (juce::jmin (1.0f - f.getHeight(), f.getY() + sy));
        else return false;
        setFrac (selected, f);
        changed();
        return true;
    }

private:
    // ---- the kinds of block
    struct Kind { const char* type; const char* label; const char* tip; float w, h; };
    static constexpr Kind kinds[] = {
        { "titlebar", "Top bar",        "The reel or desk name, MELVILLE's state and (if you like) the tape time, across the top", 1.0f, 0.07f },
        { "meters",   "Track meters",   "A row (or rows) of LED meters: all the tracks, or some of them", 0.5f, 0.85f },
        { "master",   "Master meters",  "The master (Hawthorne) or main pair (WHITMAN) alone", 0.08f, 0.85f },
        { "bigmeter", "Big meter",      "One track (or the mix) on a big VU meter with a needle, or a big bargraph", 0.18f, 0.6f },
        { "clock",    "Tape counter",   "The tape's time, big and amber", 0.4f, 0.4f },
        { "barbeat",  "Bar . beat",     "The bar and beat the tape's at", 0.2f, 0.15f },
        { "deck",     "Deck state",     "STOP, PLAY, REC, FFW or REW, in its colour", 0.15f, 0.15f },
        { "rec",      "REC lamp",       "A lamp that flashes while it's recording", 0.1f, 0.12f },
        { "marker",   "Marker",         "The marker the tape's in", 0.2f, 0.15f },
        { "markers",  "Markers list",   "The reel's markers, the one the tape's in lit", 0.12f, 0.7f },
        { "scope",    "Scope",          "What TWAIN's monitoring, as a goniometer, with the stereo correlation under it", 0.14f, 0.8f },
        { "title",    "Reel name",      "The reel's (or the desk's) name", 0.3f, 0.12f },
        { "label",    "Label",          "Your own words", 0.15f, 0.1f },
    };
    static const Kind& kindOf (const juce::String& t)
    {
        for (auto& k : kinds) if (t == k.type) return k;
        return kinds[0];
    }
    // the screens a bridge is likely to be: bar screens first, then ultrawides, then ordinary ones
    struct Shape { int first, second; const char* group; const char* note; };
    static constexpr std::array<Shape, 20> shapes { {
        { 1920, 480,  "Bar screens", "4:1, the usual 8.8\" bar" },
        { 1920, 440,  "Bar screens", "12.3\" and 14.9\" bars" },
        { 1920, 360,  "Bar screens", "16:3, 12.6\" bars" },
        { 1920, 540,  "Bar screens", "32:9" },
        { 1920, 720,  "Bar screens", "8:3, 12.3\" dash screens" },
        { 1280, 400,  "Bar screens", "16:5, 7.9\" bars" },
        { 1280, 480,  "Bar screens", "8:3" },
        { 1280, 320,  "Bar screens", "4:1, small" },
        { 3840, 960,  "Bar screens", "4:1, 4K wide" },
        { 3840, 1100, "Bar screens", "28\" and 35\" bars" },
        { 2560, 1080, "Ultrawide", "21:9" },
        { 3440, 1440, "Ultrawide", "21:9" },
        { 3840, 1080, "Ultrawide", "32:9" },
        { 1024, 600,  "Ordinary screens", "7\" and 10\" panels" },
        { 1280, 720,  "Ordinary screens", "720p" },
        { 1280, 800,  "Ordinary screens", "16:10" },
        { 1920, 1080, "Ordinary screens", "1080p" },
        { 1920, 1200, "Ordinary screens", "16:10" },
        { 2560, 1440, "Ordinary screens", "1440p" },
        { 3840, 2160, "Ordinary screens", "4K" },
    } };
    int shapeIndex() const { return juce::jlimit (0, (int) shapes.size() - 1, shapePick.getSelectedId() - 1); }
    static constexpr int gridX = 96, gridY = 48;
    static float snap (float v, int grid) { return std::round (v * (float) grid) / (float) grid; }

    // ---- the blocks (each a JSON object: type, x y w h, its settings)
    juce::String type (int i) const { return blocks[(size_t) i]["type"].toString(); }
    juce::Rectangle<float> frac (int i) const
    {
        const auto& b = blocks[(size_t) i];
        return { (float) b["x"], (float) b["y"], (float) b["w"], (float) b["h"] };
    }
    void setFrac (int i, juce::Rectangle<float> f)
    {
        if (auto* o = blocks[(size_t) i].getDynamicObject())
        {
            o->setProperty ("x", f.getX()); o->setProperty ("y", f.getY());
            o->setProperty ("w", f.getWidth()); o->setProperty ("h", f.getHeight());
        }
    }
    juce::Rectangle<int> blockRect (int i) const
    {
        const auto f = frac (i);
        return juce::Rectangle<float> (screen.getX() + f.getX() * screen.getWidth(), screen.getY() + f.getY() * screen.getHeight(),
                                       f.getWidth() * screen.getWidth(), f.getHeight() * screen.getHeight()).toNearestInt();
    }
    static juce::var block (const juce::String& t, float x, float y, float w, float h)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", t);
        o->setProperty ("x", x); o->setProperty ("y", y); o->setProperty ("w", w); o->setProperty ("h", h);
        return juce::var (o);
    }
    static std::vector<juce::var> defaults (int page)
    {
        std::vector<juce::var> v;
        v.push_back (block ("titlebar", 0.0f, 0.0f, 1.0f, 0.07f));
        if (page == TwainNode::pageTime)
        {
            v.push_back (block ("clock", 0.2f, 0.15f, 0.6f, 0.5f));
            v.push_back (block ("deck", 0.12f, 0.72f, 0.22f, 0.2f));
            v.push_back (block ("barbeat", 0.38f, 0.72f, 0.24f, 0.2f));
            v.push_back (block ("marker", 0.66f, 0.72f, 0.24f, 0.2f));
        }
        else
            v.push_back (block ("meters", 0.0f, 0.08f, 1.0f, 0.92f));
        return v;
    }

    void addBlock (const juce::String& t, juce::Point<float> at)
    {
        const auto& k = kindOf (t);
        const float w = juce::jmin (1.0f, k.w), h = juce::jmin (1.0f, k.h);
        const float x = juce::jlimit (0.0f, 1.0f - w, snap (at.x - w / 2, gridX)), y = juce::jlimit (0.0f, 1.0f - h, snap (at.y - h / 2, gridY));
        auto b = block (t, x, y, w, h);
        if (t == "label") b.getDynamicObject()->setProperty ("text", "STUDIO");
        blocks.push_back (b);
        selected = (int) blocks.size() - 1;
        changed();
    }

    void deleteSelected()
    {
        if (selected < 0) return;
        blocks.erase (blocks.begin() + selected);
        selected = -1;
        changed();
    }

    void setProp (const char* key, const juce::var& v)
    {
        if (loading || selected < 0) return;
        if (auto* o = blocks[(size_t) selected].getDynamicObject()) o->setProperty (key, v);
        changed();
    }

    // ---- the settings panel: what this kind of block takes
    void showProps()
    {
        const juce::ScopedValueSetter<bool> l (loading, true);
        const auto t = selected >= 0 ? type (selected) : juce::String();
        const auto get = [this] (const char* k, const juce::var& dflt) { const auto& v = blocks[(size_t) selected][k]; return v.isVoid() ? dflt : v; };
        const bool meters = t == "meters", master = t == "master", big = t == "bigmeter", words = t == "label";
        fromLabel.setVisible (meters); fromS.setVisible (meters);
        toLabel.setVisible (meters); toS.setVisible (meters);
        rowsLabel.setVisible (meters); rowsS.setVisible (meters);
        mainsT.setVisible (meters);
        namesT.setVisible (meters || master);
        scaleT.setVisible (meters || master);
        trackLabel.setVisible (big); trackS.setVisible (big); styleBox.setVisible (big);
        clockT.setVisible (t == "titlebar");
        textLabel.setVisible (words); textEd.setVisible (words);
        colourLabel.setVisible (words); colourEd.setVisible (words);
        remove.setVisible (selected >= 0);
        layoutProps();
        if (selected < 0) return;
        fromS.setValue ((int) get ("from", 1), juce::dontSendNotification);
        toS.setValue ((int) get ("to", 0), juce::dontSendNotification);
        rowsS.setValue ((int) get ("rows", 0), juce::dontSendNotification);
        trackS.setValue ((int) get ("track", 0), juce::dontSendNotification);
        mainsT.setToggleState ((bool) get ("mains", true), juce::dontSendNotification);
        namesT.setToggleState ((bool) get ("names", true), juce::dontSendNotification);
        scaleT.setToggleState ((bool) get ("scale", true), juce::dontSendNotification);
        clockT.setToggleState ((bool) get ("clock", true), juce::dontSendNotification);
        styleBox.setSelectedId (get ("style", "vu").toString() == "bar" ? 2 : 1, juce::dontSendNotification);
        textEd.setText (get ("text", "").toString(), false);
        colourEd.setText (get ("colour", "").toString(), false);
    }

    // ---- a block, drawn as a sketch of what it'll be
    void drawBlock (juce::Graphics& g, int i)
    {
        const auto r = blockRect (i);
        const auto t = type (i);
        const auto& b = blocks[(size_t) i];
        const auto accent = Colours::forPart ("twain");
        g.setColour (juce::Colour (0xff1b1c1e));
        g.fillRect (r);
        auto inner = r.reduced (3);
        const auto amber = juce::Colour (0xffffba40), cream = juce::Colour (0xffe8e4d6), teal = juce::Colour (0xff6ec8be);
        auto words = [&] (const juce::String& s, juce::Colour c, float fill = 0.7f)
        {
            g.setColour (c);
            g.setFont (juce::Font (juce::FontOptions (juce::jmax (8.0f, (float) inner.getHeight() * fill))));
            g.drawFittedText (s, inner, juce::Justification::centred, 1, 0.5f);
        };
        if (t == "meters" || t == "master")
        {
            const int n = t == "master" ? 2 : juce::jlimit (2, 48, (int) b.getProperty ("to", 0) > 0 ? (int) b.getProperty ("to", 0) - (int) b.getProperty ("from", 1) + 1 : 24);
            const int cols = juce::jmax (1, n / juce::jmax (1, (int) b.getProperty ("rows", 0) > 0 ? (int) b.getProperty ("rows", 0) : 1));
            const int rows = (int) b.getProperty ("rows", 0) > 0 ? (int) b.getProperty ("rows", 0) : 1;
            for (int rr = 0; rr < rows; ++rr)
                for (int c = 0; c < cols; ++c)
                {
                    const float cw = (float) inner.getWidth() / (float) cols, rh = (float) inner.getHeight() / (float) rows;
                    auto bar = juce::Rectangle<float> (inner.getX() + c * cw + cw * 0.15f, inner.getY() + rr * rh + 2, cw * 0.7f, rh - 4);
                    const float lit = 0.35f + 0.45f * (float) ((c * 7 + rr * 3) % 5) / 5.0f;
                    g.setColour (juce::Colour (0xff12301a));
                    g.fillRect (bar);
                    g.setColour (juce::Colour (0xff3ce650));
                    g.fillRect (bar.withTop (bar.getBottom() - bar.getHeight() * lit));
                }
        }
        else if (t == "bigmeter")
        {
            if (b.getProperty ("style", "vu").toString() == "bar")
            {
                auto bar = inner.toFloat().reduced ((float) inner.getWidth() * 0.3f, 4.0f);
                g.setColour (juce::Colour (0xff12301a)); g.fillRect (bar);
                g.setColour (juce::Colour (0xff3ce650)); g.fillRect (bar.withTop (bar.getY() + bar.getHeight() * 0.4f));
            }
            else
            {
                g.setColour (juce::Colour (0xffece2c0));
                g.fillRoundedRectangle (inner.toFloat(), 4.0f);
                const auto c = juce::Point<float> ((float) inner.getCentreX(), inner.getBottom() - inner.getHeight() * 0.12f);
                const float rad = juce::jmin (inner.getWidth() * 0.46f, inner.getHeight() * 0.78f);
                juce::Path arc;
                arc.addCentredArc (c.x, c.y, rad, rad, 0.0f, -0.84f, 0.84f, true);
                g.setColour (juce::Colours::black);
                g.strokePath (arc, juce::PathStrokeType (1.5f));
                g.drawLine (c.x, c.y, c.x + std::sin (0.3f) * rad, c.y - std::cos (0.3f) * rad, 2.0f);
            }
            const int tr = (int) b.getProperty ("track", 0);
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
            g.drawText (tr > 0 ? "TRACK " + juce::String (tr) : juce::String ("MIX"), inner.removeFromBottom (16), juce::Justification::centred);
        }
        else if (t == "titlebar") { g.setColour (juce::Colour (0xff18181a)); g.fillRect (inner); words ("HAWTHORNE  REEL NAME" + juce::String ((bool) b.getProperty ("clock", true) ? "       00:12:40.0  PLAY" : "") + "        MELVILLE", cream, 0.55f); }
        else if (t == "clock") { g.setColour (juce::Colours::black); g.fillRoundedRectangle (inner.toFloat(), 6.0f); words ("00:12:40.0", amber, 0.8f); }
        else if (t == "barbeat") words ("BAR 94.3", cream);
        else if (t == "deck") words ("PLAY", juce::Colour (0xff5adc6e));
        else if (t == "marker") words ("CHORUS 2", teal);
        else if (t == "title") words ("REEL NAME", cream);
        else if (t == "label")
        {
            const auto hex = b.getProperty ("colour", "").toString();
            words (b.getProperty ("text", "").toString(), hex.length() == 6 ? juce::Colour::fromString ("ff" + hex) : cream);
        }
        else if (t == "rec")
        {
            const float d = juce::jmin ((float) inner.getHeight() * 0.7f, (float) inner.getWidth() * 0.4f);
            g.setColour (juce::Colour (0xffff3224));
            g.fillEllipse ((float) inner.getX() + 4, inner.getCentreY() - d / 2, d, d);
            g.setFont (juce::Font (juce::FontOptions (d * 0.9f, juce::Font::bold)));
            g.drawText ("REC", inner.withTrimmedLeft ((int) d + 10), juce::Justification::centredLeft);
        }
        else if (t == "markers")
        {
            const char* names[] = { "INTRO", "VERSE 1", "CHORUS 1", "VERSE 2", "CHORUS 2", "OUTRO" };
            const int lh = juce::jlimit (10, 30, inner.getHeight() / 6);
            for (int k = 0; k < 6 && (k + 1) * lh <= inner.getHeight(); ++k)
            {
                auto lr = juce::Rectangle<int> (inner.getX(), inner.getY() + k * lh, inner.getWidth(), lh);
                if (k == 4) { g.setColour (juce::Colour (0xff3c3014)); g.fillRect (lr); }
                g.setColour (k == 4 ? amber : cream.withAlpha (0.6f));
                g.setFont (juce::Font (juce::FontOptions ((float) lh * 0.7f)));
                g.drawText (names[k], lr.withTrimmedLeft (4), juce::Justification::centredLeft);
            }
        }
        else if (t == "scope")
        {
            const int side = juce::jmin (inner.getWidth(), inner.getHeight() - 14);
            auto sq = juce::Rectangle<int> (side, side).withCentre ({ inner.getCentreX(), inner.getY() + side / 2 });
            g.setColour (juce::Colour (0xff040a06)); g.fillRect (sq);
            g.setColour (juce::Colour (0xff1e3c28));
            g.drawLine ((float) sq.getX(), (float) sq.getY(), (float) sq.getRight(), (float) sq.getBottom());
            g.drawLine ((float) sq.getRight(), (float) sq.getY(), (float) sq.getX(), (float) sq.getBottom());
            g.setColour (juce::Colour (0xff78ff96).withAlpha (0.8f));
            g.drawEllipse (sq.toFloat().reduced (sq.getWidth() * 0.38f, sq.getHeight() * 0.12f), 2.0f);
            g.setColour (juce::Colour (0xff141416)); g.fillRect (inner.getX() + 6, inner.getBottom() - 10, inner.getWidth() - 12, 8);
        }
        // its outline, and (selected) its handle
        const bool sel = i == selected;
        g.setColour (sel ? accent : juce::Colours::white.withAlpha (0.25f));
        g.drawRect (r, sel ? 2 : 1);
        if (sel)
        {
            g.setColour (accent);
            g.fillRect (r.getRight() - 10, r.getBottom() - 10, 10, 10);
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            g.setColour (juce::Colours::black.withAlpha (0.75f));
            auto tag = juce::Rectangle<int> (r.getX(), r.getY() - 16, 140, 16);
            if (tag.getY() < screen.getY() - 6) tag.setY (r.getY());
            g.fillRect (tag.withWidth (juce::jmin (140, r.getWidth())));
            g.setColour (accent);
            g.drawText (kindOf (t).label, tag.reduced (4, 0), juce::Justification::centredLeft);
        }
    }

    // ---- loading and saving: this bridge's pages in TWAIN (which sends them to it)
    juce::String serial() const { return bridges[(size_t) juce::jmax (0, bridgePick.getSelectedItemIndex())].serial; }

    void loadPage()
    {
        const juce::ScopedValueSetter<bool> l (loading, true);
        const auto set = twain.pagesFor (serial());
        blocks.clear();
        const auto parsed = juce::JSON::parse (set[(size_t) page]);
        if (auto* a = parsed.getArray())
            for (auto& v : *a)
                if (v.getDynamicObject() != nullptr) blocks.push_back (v);
        selected = -1;
        int shape = 0;
        for (size_t s = 0; s < shapes.size(); ++s)
            if (set[TwainNode::pageShape] == juce::String (shapes[s].first) + "x" + juce::String (shapes[s].second)) shape = (int) s;
        shapePick.setSelectedId (shape + 1, juce::dontSendNotification);
        for (int t = 0; t < pageTabs.size(); ++t) pageTabs[t]->setToggleState (TwainNode::shownPages[(size_t) t] == page, juce::dontSendNotification);
        resized();
        repaint();
    }

    void saveShape()
    {
        const auto& s = shapes[(size_t) shapeIndex()];
        twain.setPage (serial(), TwainNode::pageShape, juce::String (s.first) + "x" + juce::String (s.second));
    }

    void changed()
    {
        pending = false;
        juce::Array<juce::var> a;
        for (auto& b : blocks) a.add (b);
        twain.setPage (serial(), page, blocks.empty() ? juce::String() : juce::JSON::toString (juce::var (a), true));
        showProps();
        repaint();
    }

    void timerCallback() override
    {
        // (a drag that never lets go - the window lost the mouse - still gets saved)
        if (pending && ! juce::Desktop::getInstance().getMainMouseSource().isDragging()) changed();
    }

    TwainNode& twain;
    std::vector<Bridge> bridges;
    std::vector<juce::var> blocks;
    int page = TwainNode::pageHawthorne, selected = -1;
    bool sizing = false, pending = false, loading = false;
    juce::Point<int> grabAt, dropAt;
    juce::Rectangle<float> grabFrac;
    juce::String dropKind;
    juce::Rectangle<int> screen, paletteArea, propsArea;

    juce::ComboBox bridgePick, shapePick, styleBox;
    juce::OwnedArray<juce::TextButton> pageTabs, palette;
    juce::TextButton builtIn, clearAll, remove;
    juce::Label fromLabel, toLabel, rowsLabel, trackLabel, textLabel, colourLabel;
    juce::Slider fromS, toS, rowsS, trackS;
    juce::ToggleButton mainsT, namesT, scaleT, clockT;
    juce::TextEditor textEd, colourEd;
};

} // namespace melville
