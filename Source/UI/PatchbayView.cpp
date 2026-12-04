#include "Wear.h"
#include "PatchbayView.h"
#include "../Core/AsioNode.h"
#include "MelvilleLookAndFeel.h"
#include "../Core/NetworkNode.h"
#include "../Core/Bridges.h"
#include "MelvilleHosted.h"
#include <map>

namespace melville
{

namespace
{
    constexpr float jackPitch = 22.0f, jackRadius = 6.5f, sectionGap = 18.0f, titleH = 15.0f, labelH = 12.0f;
    constexpr float panelPad = 12.0f, nameColumn = 132.0f, panelGap = 26.0f, margin = 16.0f;
    constexpr float rowH = titleH + jackPitch + labelH + 6.0f;

    juce::Font font (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

    juce::StringArray numbered (const juce::String& prefix, int n, int first = 1)
    {
        juce::StringArray s;
        for (int i = 0; i < n; ++i) s.add (prefix + juce::String (first + i));
        return s;
    }

    juce::StringArray numbers (int n)
    {
        juce::StringArray s;
        for (int i = 1; i <= n; ++i) s.add (juce::String (i));
        return s;
    }
}

//==============================================================================
PatchCanvas::PatchCanvas (Hub& h) : hub (h)
{
    hub.getPatchbay().onChange = [this] { repaint(); };
    rebuild();
    startTimerHz (4);
}

PatchCanvas::~PatchCanvas()
{
    hub.getPatchbay().onChange = nullptr;
}

/** A MIDI port's name -> its device and which of the device's ports it is
    ("MIDIIN2 (Launchkey 49)" -> "Launchkey 49", "2"; "MIDISPORT 4x4 Port B" -> "MIDISPORT 4x4", "B"). */
static std::pair<juce::String, juce::String> midiDevicePort (juce::String nm)
{
    nm = nm.trim();
    // Windows numbers a device's extra ports MIDIIN2 (X), MIDIOUT3 (X) ...
    if ((nm.startsWithIgnoreCase ("MIDIIN") || nm.startsWithIgnoreCase ("MIDIOUT")) && nm.contains ("(") && nm.endsWithChar (')'))
    {
        const auto dev = nm.fromFirstOccurrenceOf ("(", false, false).dropLastCharacters (1).trim();
        const auto num = nm.upToFirstOccurrenceOf ("(", false, false).retainCharacters ("0123456789");
        if (dev.isNotEmpty()) return { dev, num.isEmpty() ? juce::String ("2") : num };
    }
    // "... Port A", "... MIDI 2", "... In 1", "... Out B": the last word is the port
    const auto words = juce::StringArray::fromTokens (nm, " ", "");
    if (words.size() >= 3)
    {
        const auto last = words[words.size() - 1], word = words[words.size() - 2].toLowerCase();
        const bool portish = (last.length() <= 2 && last.containsOnly ("0123456789"))
                          || (last.length() == 1 && juce::CharacterFunctions::isLetter (last[0]));
        if (portish && (word == "port" || word == "midi" || word == "in" || word == "out" || word == "input" || word == "output"))
            return { words.joinIntoString (" ", 0, words.size() - 2), last.toUpperCase() };
    }
    return { nm, {} };
}

void PatchCanvas::rebuild()
{
    auto& pb = hub.getPatchbay();
    int tracks = hub.getVisibleTracks();
    if (const int t = juce::SystemStats::getEnvironmentVariable ("MELVILLE_TEST_TRACKS", "0").getIntValue(); t > 0) tracks = t;   // (pictures)
    int ins = 8, outs = 8;
    if (auto* dev = hub.deviceManager.getCurrentAudioDevice())
    {
        ins = juce::jlimit (2, 64, dev->getActiveInputChannels().countNumberOfSetBits());
        outs = juce::jlimit (2, 64, dev->getActiveOutputChannels().countNumberOfSetBits());
    }
    lastTracks = tracks; lastIns = ins; lastOuts = outs;
    lastNetwork = networkKey();

    panels.clear();

    auto panel = [this] (const juce::String& id, const juce::String& title) -> Panel&
    {
        Panel p;
        p.id = id;
        p.title = title;
        p.colour = Colours::forPart (id);
        panels.push_back (p);
        return panels.back();
    };

    // One side of a column: a section of jacks on one port
    struct Side
    {
        juce::String title, portId, description;
        juce::StringArray channels, labels;
    };

    auto makeSection = [&pb] (const Side& side, bool output, int column) -> Section
    {
        Section s;
        s.title = side.title;
        s.description = side.description;
        s.output = output;
        s.column = column;
        for (int i = 0; i < side.channels.size(); ++i)
        {
            const int flat = output ? pb.findSource (side.portId, side.channels[i]) : pb.findDest (side.portId, side.channels[i]);
            if (flat < 0) continue;
            Jack j;
            j.flat = flat;
            j.label = side.labels[i];
            j.midi = side.portId == "midi";
            {
                // a tape track ("Track 7", "Hawthorne track 7", "To WHITMAN track 7" ...): its name and colour from the reel
                const auto nm = side.channels[i];
                if (nm.containsIgnoreCase ("track ") && nm.getTrailingIntValue() > 0
                    && nm.fromLastOccurrenceOf (" ", false, false).containsOnly ("0123456789"))
                    j.track = nm.getTrailingIntValue() - 1;
            }
            s.jacks.push_back (j);
        }
        return s;
    };

    // A column: an output section on top and the input it pairs with underneath, jack over jack
    auto column = [&] (Panel& p, const Side& topSide, const Side& bottomSide)
    {
        // the AUDIO tab shows the audio jacks, the MIDI tab the MIDI ones (same panels, same order)
        const Side none;
        const auto& top = (topSide.portId == "midi") == midiView ? topSide : none;
        const auto& bottom = (bottomSide.portId == "midi") == midiView ? bottomSide : none;
        if (top.channels.isEmpty() && bottom.channels.isEmpty()) return;
        const int c = p.columns++;
        if (top.channels.size() > 0)    { auto s = makeSection (top, true, c);     if (! s.jacks.empty()) p.sections.push_back (std::move (s)); }
        if (bottom.channels.size() > 0) { auto s = makeSection (bottom, false, c); if (! s.jacks.empty()) p.sections.push_back (std::move (s)); }
    };
    const Side none;

    const juce::StringArray lr { "L", "R" };

    {   // the control room
        auto& p = panel ("twain", "TWAIN");
        const juce::StringArray abc { "A", "B", "C" };
        juce::StringArray spk, spkShort;
        for (auto s : abc) { spk.add ("Speakers " + s + " L"); spk.add ("Speakers " + s + " R"); spkShort.add (s + " L"); spkShort.add (s + " R"); }
        column (p, { "SPEAKERS", "twain", "The control room's monitor out, on the speaker set chosen in TWAIN (A, B or C): to the interface outputs your speakers are on.",
                     spk, spkShort },
                   { "MIX IN", "twain", "The mix (WHITMAN's, after EMERSON's MIX chain by default): a monitor source and in the headphone feeds.",
                     { "Mix L", "Mix R" }, lr });
        column (p, none, { "2-TRACK IN", "twain", "Hawthorne's MASTER OUT: the master tape playing back (while you print, the mix going onto it). A monitor source: 2-TRACK in TWAIN.", { "2-track L", "2-track R" }, lr });
        column (p, none, { "EXT 1 IN", "twain", "Anything else to listen to (a phone, a reference): a monitor source.", { "Ext 1 L", "Ext 1 R" }, lr });
        column (p, none, { "EXT 2 IN", "twain", "Anything else to listen to (a phone, a reference): a monitor source.", { "Ext 2 L", "Ext 2 R" }, lr });
        juce::StringArray ph, phShort;
        for (int f = 1; f <= TwainNode::numFeeds; ++f)
        {
            ph.add ("Phones " + juce::String (f) + " L"); ph.add ("Phones " + juce::String (f) + " R");
            phShort.add (juce::String (f) + "L"); phShort.add (juce::String (f) + "R");
        }
        column (p, { "PHONES", "twain", "The players' headphone feeds, each its own mix (TWAIN): to the interface outputs the headphone amps are on.", ph, phShort },
                   { "CLICK / TALK", "twain", "The click (into the headphone feeds) and the talkback mic (into them while TALK is held).",
                     { "Click", "Talkback" }, { "CLK", "TB" } });
        column (p, none, { "CUE IN", "twain", "What the players can have in their headphones: cable tracks, stems, FULLER or IRVING here and set their levels per feed in TWAIN.",
                           numbered ("Cue ", TwainNode::numCues), numbers (TwainNode::numCues) });
    }

    {   auto& p = panel ("interface", "INTERFACE");
        column (p, { "INPUTS", "interface", "What comes into your audio interface (mics, instruments, line inputs). Cable it to whatever should hear it.",
                     numbered ("In ", ins), numbers (ins) },
                   { "OUTPUTS", "interface", "Your audio interface's outputs (monitors, headphones, outboard, a hardware desk).",
                     numbered ("Out ", outs), numbers (outs) }); }

    {   // ... and its MIDI side: the keyboards and MIDI interface (5-pin DIN; one cable carries all sixteen channels)
        auto& p = panels.back();
        if (const auto* mp = pb.findPort ("midi"))
        {
            // ALL: every keyboard at once
            column (p, { "KEYBOARDS", "midi", "Every MIDI keyboard and controller at once (each device's own ports are to the right). "
                                             "ALCOTT's slots are cabled from here.", { "Keyboards" }, { "ALL" } }, none);

            // then a column per MIDI device, its ports as jacks: what comes out of it on top,
            // what goes into it underneath ("MIDIIN2 (X)" is X's second port on Windows)
            struct Device { juce::String name; juce::StringArray ins, inShort, outs, outShort; };
            std::vector<Device> devices;
            auto deviceFor = [&devices] (const juce::String& name) -> Device&
            {
                for (auto& d : devices) if (d.name.equalsIgnoreCase (name)) return d;
                devices.push_back ({ name });
                return devices.back();
            };
            for (auto& nm : mp->sources)
                if (nm.startsWith ("In: "))
                {
                    const auto [dev, port] = midiDevicePort (nm.substring (4));
                    auto& d = deviceFor (dev);
                    d.ins.add (nm); d.inShort.add (port);
                }
            for (auto& nm : mp->dests)
                if (nm.startsWith ("Out: "))
                {
                    const auto [dev, port] = midiDevicePort (nm.substring (5));
                    auto& d = deviceFor (dev);
                    d.outs.add (nm); d.outShort.add (port);
                }
            for (auto& d : devices)
            {
                // the port names: "1", "2" ... unless the device names them; a single port: "MIDI"
                auto tidy = [] (juce::StringArray& shorts)
                {
                    for (int i = 0; i < shorts.size(); ++i) if (shorts[i].isEmpty()) shorts.set (i, juce::String (i + 1));
                    if (shorts.size() == 1) shorts.set (0, "MIDI");
                };
                tidy (d.inShort); tidy (d.outShort);
                const auto title = d.name.toUpperCase().substring (0, 28);
                column (p, { d.ins.isEmpty() ? juce::String() : title, "midi",
                             d.name + ": what it sends (" + juce::String (d.ins.size()) + (d.ins.size() == 1 ? " port" : " ports")
                                    + ", each carrying all sixteen channels). It opens while something's cabled to it.",
                             d.ins, d.inShort },
                           { d.outs.isEmpty() ? juce::String() : title, "midi",
                             d.name + ": what it plays (" + juce::String (d.outs.size()) + (d.outs.size() == 1 ? " port" : " ports")
                                    + ", each carrying all sixteen channels): drum machines, synths and sequencers.",
                             d.outs, d.outShort });
            }
        }
    }

    {   // MELVILLE itself: the transport's timecode and click
        auto& p = panel ("melville", "MELVILLE");
        column (p, { "LTC OUT", "clock", "MELVILLE's timecode (LTC) from the transport, for anything that chases it (CLOCK > TIMECODE).", { "LTC" }, { "LTC" } },
                   { "LTC IN", "hawthorne", "Timecode for MELVILLE's transport to chase (CLOCK > TIMECODE > chase LTC).", { "LTC in" }, { "LTC" } });
        column (p, { "CLICK", "clock", "The click (metronome) at MELVILLE's tempo: to the monitors by default (CLOCK > CLICK).", { "Click" }, { "CLK" } }, none);
        column (p, { "MIDI CLOCK", "midi", "MIDI clock at MELVILLE's tempo, 24 a beat, with start, stop, continue and song position as the transport "
                                          "rolls and locates: to a MIDI OUT for a drum machine or sequencer to follow, or to ALCOTT for its arpeggiators.",
                     { "Clock" }, { "CLK" } }, none);

        // MELVILLE Link out: what goes to the other PCs
        {
            juce::StringArray sends;
            for (int c = 0; c < hub.getNetwork().getSendChannels(); ++c) sends.add (NetworkNode::sendName (c));
            column (p, none, { "LINK SEND", "network", "MELVILLE Link out: cabled here, it goes to MELVILLE (or MELVILLE Link) on other PCs. "
                                                       "Turn SEND on, and set how many channels, in the LINK window.",
                               sends, numbers (sends.size()) });
        }

        // MELVILLE Link in, to the right: a set of jacks per connected sender (MELVILLE or MELVILLE Link on other PCs)
        auto& rx = hub.getNetwork().getReceiver();
        for (int slot = 0; slot < NetworkNode::slots; ++slot)
        {
            const auto st = rx.getStatus (slot);
            if (st.state == hawthorne::NetReceiver::State::off || st.channels <= 0) continue;
            juce::StringArray chans;
            for (int c = 0; c < st.channels; ++c) chans.add (NetworkNode::channelName (slot, c));
            column (p, { "LINK " + juce::String (slot + 1) + " " + st.name.toUpperCase(), "network",
                         "Audio from " + st.name + " on another PC, over MELVILLE Link. Senders follow the transport's position and tempo.",
                         chans, numbers (st.channels) }, none);
        }
    }

    {   // IRVING: one panel, a set of jacks per instance open
        auto& p = panel ("pequod", "IRVING");
        int open = 0;
        for (int n = 1; n <= Hub::maxIrvings; ++n)
            open += (n == 1 || hub.isPartConnected (Hub::irvingId (n))) ? 1 : 0;
        for (int n = 1; n <= Hub::maxIrvings; ++n)
        {
            const auto id = Hub::irvingId (n);
            if (n > 1 && ! hub.isPartConnected (id)) continue;
            const auto tag = open > 1 ? juce::String (n) + " " : juce::String();
            column (p, { tag + "OUT", id, "What you hear from IRVING" + (open > 1 ? " " + juce::String (n) : juce::String()) + "'s rack.", { "Out 1", "Out 2" }, lr },
                       { tag + "IN", id, n == 1 ? juce::String ("Into the guitar rig: your guitar (interface input 1 by default).")
                                                : "Into IRVING " + juce::String (n) + ": cable an interface input (or anything) here.",
                         { "In 1", "In 2" }, lr });
        }
    }

    {   // MELVILLE ASIO: a program on the virtual driver (REAPER, Guitar Rig...)
        auto& p = panel ("asio", "MELVILLE ASIO");
        juce::StringArray outs, ins;
        for (int c = 1; c <= asio::channels; ++c) { outs.add ("Out " + juce::String (c)); ins.add ("In " + juce::String (c)); }
        column (p, { "OUT", "asio", "What the program on MELVILLE ASIO plays (REAPER, Guitar Rig... with MELVILLE ASIO as its audio device): its outputs 1-24. "
                                    "Cable them to tape tracks, the desk, TWAIN's CUE IN or the monitors.", outs, numbers (asio::channels) },
                   { "IN", "asio", "What the program gets on its inputs 1-24: cable tape tracks, the mix, a guitar (an interface input) here to record or play "
                                   "through them there.", ins, numbers (asio::channels) });
    }

    {   auto& p = panel ("thoreau", "FULLER");
        column (p, { "MIX OUT", "thoreau", "FULLER's stereo mix: every drum panned, with an acoustic kit's overheads and room at the kit's balance.", { "Mix L", "Mix R" }, lr }, none);
        juce::StringArray kit, kitShort, trig, trigShort;
        for (int i = 1; i <= 12; ++i) { kit.add ("Pad " + juce::String (i)); kitShort.add (juce::String (i)); }
        for (int i = 1; i <= 8; ++i) { trig.add ("Trigger " + juce::String (i)); trigShort.add (juce::String (i)); }
        fullerMics = melville::drumMics();
        column (p, { fullerMics ? "CLOSE MICS" : "VOICE OUTS", "thoreau",
                     fullerMics ? "Each drum's close mic, in the order of FULLER's pattern rows (pad 1 is the kick), after its level: cable them to tape tracks or desk channels, as you would a real kit."
                                : "Each voice's own output, as on the drum machine's back panel, in the order of FULLER's pattern rows (pad 1 is the kick), after its level.",
                     kit, kitShort },
                   { "TRIGGER IN", "thoreau", "FULLER's audio triggers: cable a recorded drum (a tape track) here and FULLER plays a drum on every hit, as hard as it was hit. "
                                              "Set each one up on FULLER's TRIGGERS page.", trig, trigShort });
        if (fullerMics)     // (a drum machine has no mics)
        {
            column (p, { "OVERHEADS", "thoreau", "The overhead pair: the whole kit from above, cymbals especially.", { "Overheads L", "Overheads R" }, lr }, none);
            column (p, { "ROOM", "thoreau", "The room mics (and the kit's echo, if it has one).", { "Room L", "Room R" }, lr }, none);
        }
        column (p, { "MIDI OUT", "midi", "FULLER's steps as MIDI, as it plays them: pad 1 on channel 1, pad 2 on channel 2 ..., each with its pad's MIDI note. "
                                        "Cable them to ALCOTT's slots, or a MIDI OUT for a drum module.",
                     { "FULLER steps" }, { "STEPS" } }, none); }

    {   auto& p = panel ("alcott", "ALCOTT");
        column (p, { "MIX OUT", "alcott", "ALCOTT's mix: every slot together, after its level.", { "Mix L", "Mix R" }, lr }, none);
        juce::StringArray slotOuts, slotShort;
        for (int k = 1; k <= 8; ++k)
        {
            slotOuts.addArray ({ "Slot " + juce::String (k) + " L", "Slot " + juce::String (k) + " R" });
            slotShort.addArray ({ juce::String (k) + "L", juce::String (k) + "R" });
        }
        column (p, { "SLOT OUTS", "alcott", "Each of ALCOTT's slots on its own (its instrument and effects): cable them to tape tracks to record them, "
                                           "or to TWAIN's CUE IN to put them in the headphones.",
                     slotOuts, slotShort }, none);
        juce::StringArray slotIns, slotInShort;
        for (int k = 1; k <= MidiNode::numAlcottSlots; ++k) { slotIns.add ("ALCOTT slot " + juce::String (k)); slotInShort.add (juce::String (k)); }
        column (p, none, { "MIDI IN", "midi", "Each slot's MIDI in: what plays its instrument. A keyboard, POE, FULLER's steps (pick its pad by the slot's channel), "
                                              "the clock for arpeggiators. Several into one slot merge.",
                           slotIns, slotInShort }); }

    {   auto& p = panel ("poe", "POE");
        for (int k = 1; k <= 4; ++k)
            column (p, { "SEQ " + juce::String (k) + " CV", "poe",
                         "Sequencer " + juce::String (k) + "'s control voltages, for analogue synths through a DC-coupled interface output: pitch at 1 V "
                         "an octave (0 V is C2), gate and a 1 ms trigger at 5 V, and rows B and C as 0-5 V. Set your interface's full scale in POE.",
                         names::poeOuts (k), { "CV", "GATE", "TRIG", "B", "C" } }, none);
        column (p, { "MIDI OUT", "midi", "Each sequencer's notes as MIDI (and rows B and C as CCs if it sends them): cable to ALCOTT's slots or a MIDI OUT for hardware.",
                     { "POE 1", "POE 2", "POE 3", "POE 4" }, { "1", "2", "3", "4" } },
                   { "TRANSPOSE", "midi", "A keyboard here transposes the sequencers that follow it: middle C plays them as written.",
                     { "POE transpose" }, { "KEY" } }); }

    {   auto& p = panel ("hawthorne", "HAWTHORNE");
        column (p, { "TRACK OUT", "route", "Each tape track playing back (or its input, while the track monitors input). To EMERSON by default.",
                     numbered ("Hawthorne track ", tracks), numbers (tracks) },
                   { "TRACK IN", "hawthorne", "What each tape track records: cable a mic, IRVING, FULLER or a MELVILLE Link sender here.",
                     numbered ("Track ", tracks), numbers (tracks) });
        column (p, { "MASTER OUT", "route", "Hawthorne's master: the 2-track playing back, or what's coming into it. Your monitors (interface outputs 1-2) by default.", { "Hawthorne master L", "Hawthorne master R" }, lr },
                   { "MASTER IN", "route", "What the 2-track master records: the mix (EMERSON's MIX OUT by default).",
                     { "To Hawthorne master L", "To Hawthorne master R" }, lr });
    }

    {   auto& p = panel ("emerson", "EMERSON");
        // (its processed tracks: one set, cabled to WHITMAN, the interface for a hardware desk, or both)
        column (p, { "TRACKS OUT", "link", "Each track after its EMERSON inserts. To WHITMAN by default; cable to interface outputs for a hardware desk.",
                     numbered ("Hawthorne track ", tracks), numbers (tracks) },
                   { "TRACKS IN", "emerson", "The tape tracks coming into EMERSON's inserts (from Hawthorne by default).",
                     numbered ("Hawthorne track ", tracks), numbers (tracks) });
        column (p, { "MIX OUT", "emerson", "The mix after EMERSON's MIX chain: to Hawthorne's 2-track master by default.",
                     { "To Hawthorne master L", "To Hawthorne master R" }, lr },
                   { "MIX IN", "link", "The desk's mix coming into EMERSON's MIX chain (WHITMAN's mix by default).",
                     { "To Hawthorne master L", "To Hawthorne master R" }, lr });
        column (p, { "RETURN A", "link", "FX return A: EMERSON's return A chain coming back to the desk.", { "EMERSON return A L", "EMERSON return A R" }, lr },
                   { "SEND A", "link", "FX send A from the desk into EMERSON's return A chain.", { "To EMERSON send A L", "To EMERSON send A R" }, lr });
        column (p, { "RETURN B", "link", "FX return B: EMERSON's return B chain coming back to the desk.", { "EMERSON return B L", "EMERSON return B R" }, lr },
                   { "SEND B", "link", "FX send B from the desk into EMERSON's return B chain.", { "To EMERSON send B L", "To EMERSON send B R" }, lr }); }

    {   auto& p = panel ("whitman", "WHITMAN");
        column (p, none, { "TRACKS", "whitman", "Into WHITMAN's channel strips, one per track (EMERSON's TRACKS OUT by default).",
                           numbered ("Hawthorne track ", tracks), numbers (tracks) });
        column (p, { "MIX", "whitman", "The desk's stereo mix: through EMERSON's MIX chain to Hawthorne's 2-track by default.",
                     { "To Hawthorne master L", "To Hawthorne master R" }, lr }, none);
        column (p, { "SEND A", "whitman", "The desk's FX send A (to EMERSON's return A by default).", { "To EMERSON send A L", "To EMERSON send A R" }, lr },
                   { "RETURN A", "whitman", "FX return A coming back onto the desk.", { "EMERSON return A L", "EMERSON return A R" }, lr });
        column (p, { "SEND B", "whitman", "The desk's FX send B (to EMERSON's return B by default).", { "To EMERSON send B L", "To EMERSON send B R" }, lr },
                   { "RETURN B", "whitman", "FX return B coming back onto the desk.", { "EMERSON return B L", "EMERSON return B R" }, lr });
        column (p, { "INSERT SEND", "whitman", "Each channel's insert send, after its EQ and dynamics, before its fader: patch it to outboard (an interface output) or anything with an input.",
                     numbered ("Insert send track ", tracks), numbers (tracks) },
                   { "INSERT RETURN", "whitman", "What comes back into each channel's insert, on to its fader: heard when the channel's INS button is in.",
                     numbered ("Insert return track ", tracks), numbers (tracks) }); }

    for (auto& p : panels)
        if (p.sections.empty() && p.note.isEmpty())
            p.note = midiView ? "No MIDI" : "No audio";

    layOut();
    repaint();
}

void PatchCanvas::setMidiView (bool b)
{
    if (midiView == b) return;
    midiView = b;
    hover = {};
    rebuild();
}

void PatchCanvas::setRearView (bool b)
{
    if (rearView == b) return;
    rearView = b;
    hover = {};
    drag = {};
    repaint();
}

void PatchCanvas::link (int source, int dest)
{
    auto& pb = hub.getPatchbay();
    if (rearView) pb.setNormal (source, dest);
    else          pb.connect (source, dest);
}

void PatchCanvas::setShowEveryCable (bool b)
{
    showEveryCable = b;
    repaint();
}

juce::String PatchCanvas::networkKey() const
{
    juce::String key;
    auto& rx = hub.getNetwork().getReceiver();
    for (int slot = 0; slot < NetworkNode::slots; ++slot)
    {
        const auto st = rx.getStatus (slot);
        if (st.state != hawthorne::NetReceiver::State::off) key << slot << st.name << st.channels << "|";
    }
    key << "S" << hub.getNetwork().getSendChannels();
    for (int n = 2; n <= Hub::maxIrvings; ++n)                 // (IRVINGs opened or removed)
        key << (hub.isPartConnected (Hub::irvingId (n)) ? "I" : "-");
    return key;
}

void PatchCanvas::timerCallback()
{
    if (const int rev = melville::tracks().rev.load(); rev != tracksRev) { tracksRev = rev; repaint(); }   // (track colours)
    int ins = 8, outs = 8;
    if (auto* dev = hub.deviceManager.getCurrentAudioDevice())
    {
        ins = juce::jlimit (2, 64, dev->getActiveInputChannels().countNumberOfSetBits());
        outs = juce::jlimit (2, 64, dev->getActiveOutputChannels().countNumberOfSetBits());
    }
    if (hub.getVisibleTracks() != lastTracks || ins != lastIns || outs != lastOuts || networkKey() != lastNetwork
        || melville::drumMics() != fullerMics)
        rebuild();
}

//==============================================================================
void PatchCanvas::layOut()
{
    // Like a hardware patchbay: each column has its outputs right over the inputs they pair
    // with, jack over jack. Long sections (up to 96 tape tracks) fold into lines of 24, each
    // line of outputs over its line of inputs (1-24, then 25-48 ...).
    constexpr int perLine = 24;
    const float width = (float) juce::jmax (700, getWidth());
    const auto titleFont = font (11.0f, true);
    float y = margin;
    for (auto& p : panels)
    {
        const float left = margin + nameColumn, right = width - margin - panelPad;
        const float panelTop = y;
        bool anyOut = false, anyIn = false;
        for (auto& s : p.sections) (s.output ? anyOut : anyIn) = true;

        y += panelPad;
        float x = left, lineH = 0.0f;
        bool lineUsed = false;
        for (int c = 0; c < p.columns; ++c)
        {
            int most = 0;
            float titleW = 0.0f;
            bool colOut = false, colIn = false;
            for (auto& s : p.sections)
                if (s.column == c)
                {
                    (s.output ? colOut : colIn) = true;
                    most = juce::jmax (most, (int) s.jacks.size());
                    titleW = juce::jmax (titleW, juce::GlyphArrangement::getStringWidth (titleFont, s.title) + 4.0f);
                }
            if (most == 0) continue;
            const int across = juce::jmin (most, perLine);
            const int lines = (most + perLine - 1) / perLine;
            const float w = juce::jmax ((float) across * jackPitch, titleW);
            // a column with only inputs (or only outputs) folds without empty rows between
            const float colPair = rowH * (float) ((colOut ? 1 : 0) + (colIn ? 1 : 0));
            const float firstRow = ! colOut && anyOut ? rowH : 0.0f;
            const float h = firstRow + colPair * (float) lines + 6.0f * (float) (lines - 1);

            if (lineUsed && x + w > right) { x = left; y += lineH + 6.0f; lineH = 0.0f; }
            for (auto& s : p.sections)
            {
                if (s.column != c) continue;
                const float sy = y + (! s.output && anyOut ? rowH : 0.0f);
                s.titleArea = { x, sy, w, titleH };
                s.area = { x, sy, w, h };
                for (size_t k = 0; k < s.jacks.size(); ++k)
                {
                    const int line = (int) k / perLine, at = (int) k % perLine;
                    s.jacks[k].centre = { x + jackPitch * ((float) at + 0.5f),
                                          sy + (colPair + 6.0f) * (float) line + titleH + jackPitch * 0.5f };
                }
            }
            x += w + sectionGap;
            lineH = juce::jmax (lineH, h);
            lineUsed = true;
        }
        y += lineUsed ? lineH : rowH * 0.6f;
        y += panelPad - 6.0f;
        p.area = { margin, panelTop, width - margin * 2.0f, y - panelTop };
        y += panelGap;
    }
    contentHeight = (int) y + 40;
}

PatchCanvas::Hit PatchCanvas::hitTest (juce::Point<float> pt) const
{
    for (int pi = 0; pi < (int) panels.size(); ++pi)
    {
        const auto& p = panels[(size_t) pi];
        if (! p.area.expanded (4.0f).contains (pt)) continue;
        for (int si = 0; si < (int) p.sections.size(); ++si)
        {
            const auto& s = p.sections[(size_t) si];
            if (s.titleArea.expanded (2.0f).contains (pt)) return { pi, si, -1, true };
            for (int ji = 0; ji < (int) s.jacks.size(); ++ji)
                if (s.jacks[(size_t) ji].centre.getDistanceFrom (pt) <= jackPitch * 0.5f)
                    return { pi, si, ji, false };
        }
    }
    return {};
}

const PatchCanvas::Jack* PatchCanvas::jackFor (int flat, bool output) const
{
    for (auto& p : panels)
        for (auto& s : p.sections)
            if (s.output == output)
                for (auto& j : s.jacks)
                    if (j.flat == flat) return &j;
    return nullptr;
}

const PatchCanvas::Section* PatchCanvas::sectionFor (int flat, bool output, int* panelIndex) const
{
    for (int pi = 0; pi < (int) panels.size(); ++pi)
        for (auto& s : panels[(size_t) pi].sections)
            if (s.output == output)
                for (auto& j : s.jacks)
                    if (j.flat == flat) { if (panelIndex != nullptr) *panelIndex = pi; return &s; }
    return nullptr;
}

juce::Colour PatchCanvas::colourOfSource (int flat) const
{
    int pi = -1;
    if (sectionFor (flat, true, &pi) != nullptr) return panels[(size_t) pi].colour;
    return Colours::accent;
}

//==============================================================================
void PatchCanvas::paint (juce::Graphics& g)
{
    g.fillAll (rearView ? juce::Colour (0xff0f1011) : Colours::bg);
    for (auto& p : panels) drawPanel (g, p);
    if (rearView) drawNormals (g); else drawCables (g);

    if (drag.active)
    {
        const auto c = drag.sources.empty() ? Colours::accent : colourOfSource (drag.sources.front());
        if (rearView) drawWire (g, drag.start, drag.end, c, drag.fromTitle ? 5.0f : 2.2f);
        else          drawCable (g, drag.start, drag.end, c, drag.fromTitle ? 7.0f : 3.5f);
    }
}

void PatchCanvas::drawPanel (juce::Graphics& g, const Panel& p) const
{
    if (rearView)
    {
        // behind the bay: the bare steel back of the panel, its name on a strip of tape
        const auto steel = juce::Colour (0xff36383b);
        g.setGradientFill (juce::ColourGradient (steel.brighter (0.06f), p.area.getX(), p.area.getY(), steel.darker (0.25f), p.area.getX(), p.area.getBottom(), false));
        g.fillRoundedRectangle (p.area, 4.0f);
        g.setColour (p.colour.withAlpha (0.85f));
        g.fillRect (p.area.withWidth (5.0f).translated (0.0f, 0.0f).reduced (0.0f, 4.0f));
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (p.area.reduced (0.5f), 4.0f, 1.0f);
        auto tape = juce::Rectangle<float> (p.area.getX() + 14.0f, p.area.getCentreY() - 13.0f, nameColumn - 30.0f, 26.0f);
        g.setColour (juce::Colour (0xffe6dcc0));
        g.fillRect (tape);
        g.setColour (p.colour.darker (0.3f));
        g.fillRect (tape.removeFromLeft (4.0f));
        g.setColour (juce::Colour (0xff23201b));
        g.setFont (font (13.0f, true));
        g.drawFittedText (p.title, tape.reduced (5.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        if (p.note.isNotEmpty())
        {
            g.setColour (Colours::textDim);
            g.setFont (font (12.0f));
            g.drawText (p.note, p.area.withTrimmedLeft (nameColumn + 4.0f).reduced (0, 4), juce::Justification::centredLeft);
        }
        auto& pb = hub.getPatchbay();
        for (int si = 0; si < (int) p.sections.size(); ++si)
        {
            const auto& s = p.sections[(size_t) si];
            const bool hoverTitle = hover.titleOnly && &panels[(size_t) hover.panel] == &p && hover.section == si;
            const int lines = ((int) s.jacks.size() + 23) / 24;
            for (int line = 0; line < juce::jmax (1, lines); ++line)
            {
                const int first = line * 24, last = juce::jmin ((int) s.jacks.size(), first + 24) - 1;
                const float dy = s.jacks.empty() ? 0.0f : s.jacks[(size_t) first].centre.y - s.jacks.front().centre.y;
                auto title = s.title;
                if (lines > 1) title << "  " << s.jacks[(size_t) first].label << "-" << s.jacks[(size_t) last].label;
                g.setColour (hoverTitle ? Colours::text : Colours::textDim);
                g.setFont (font (11.0f, true));
                g.drawText (title, s.titleArea.translated (0.0f, dy), juce::Justification::centredLeft);
            }
            for (int ji = 0; ji < (int) s.jacks.size(); ++ji)
            {
                const auto& j = s.jacks[(size_t) ji];
                const bool lit = ! hover.titleOnly && hover.jack == ji && hover.section == si && &panels[(size_t) hover.panel] == &p;
                // the back of the jack: its body, and the lugs the wires are soldered to
                auto body = juce::Rectangle<float> (j.midi ? 16.0f : 12.0f, j.midi ? 16.0f : 15.0f).withCentre (j.centre);
                g.setColour (j.midi ? juce::Colour (0xff151515) : juce::Colour (0xff4a3426));      // (phenolic, on a jack)
                if (j.midi) g.fillEllipse (body); else g.fillRoundedRectangle (body, 1.5f);
                g.setColour (juce::Colour (0xffc9c4b8));
                const int lugs = j.midi ? 5 : 3;
                for (int k = 0; k < lugs; ++k)
                {
                    const float x = body.getX() + body.getWidth() * ((float) k + 0.5f) / (float) lugs;
                    g.fillRect (juce::Rectangle<float> (1.8f, 4.0f).withCentre ({ x, body.getBottom() - 2.5f }));
                }
                const bool wired = s.output ? false : pb.normalInto (j.flat) >= 0;
                g.setColour (lit ? Colours::accent : wired ? p.colour : juce::Colours::black.withAlpha (0.5f));
                if (j.midi) g.drawEllipse (body.expanded (1.5f), lit ? 2.0f : 1.0f);
                else        g.drawRoundedRectangle (body.expanded (1.5f), 2.0f, lit ? 2.0f : 1.0f);
                g.setColour (Colours::textDim);
                g.setFont (font (9.5f));
                g.drawText (j.label, juce::Rectangle<float> (jackPitch + 6.0f, labelH).withCentre ({ j.centre.x, j.centre.y + jackPitch * 0.5f + labelH * 0.5f }),
                            juce::Justification::centred, false);
            }
        }
        return;
    }

    const auto face = p.colour;
    const auto ink = face.getPerceivedBrightness() > 0.55f ? juce::Colour (0xff1d1b18) : juce::Colour (0xfff2ede2);
    const auto inkDim = ink.withAlpha (0.65f);

    // the faceplate, with rack screws: lit from above, a few years' use on it
    g.setGradientFill (juce::ColourGradient (face.brighter (0.06f), p.area.getX(), p.area.getY(), face.darker (0.08f), p.area.getX(), p.area.getBottom(), false));
    g.fillRoundedRectangle (p.area, 4.0f);
    wear::apply (g, p.area.reduced (2.0f), (float) (p.title.hashCode() & 0xff) / 256.0f, 0.7f);
    g.setColour (face.darker (0.35f));
    g.drawRoundedRectangle (p.area.reduced (0.5f), 4.0f, 1.0f);
    for (auto corner : { p.area.getTopLeft() + juce::Point<float> (9, 9), p.area.getBottomLeft() + juce::Point<float> (9, -9),
                         p.area.getTopRight() + juce::Point<float> (-9, 9), p.area.getBottomRight() + juce::Point<float> (-9, -9) })
    {
        g.setColour (face.darker (0.45f));
        g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre (corner));
        g.setColour (face.brighter (0.3f));
        const float a = screwTurn (corner, p.title.hashCode() % 997);
        g.drawLine (corner.x - 2.5f * std::cos (a), corner.y - 2.5f * std::sin (a), corner.x + 2.5f * std::cos (a), corner.y + 2.5f * std::sin (a), 1.0f);
    }

    // the name
    auto nameArea = juce::Rectangle<float> (p.area.getX() + 20.0f, p.area.getY(), nameColumn - 28.0f, p.area.getHeight());
    g.setColour (ink);
    g.setFont (font (16.0f, true));
    g.drawFittedText (p.title, nameArea.toNearestInt(), juce::Justification::centredLeft, 2);
    g.setColour (face.darker (0.25f));
    g.drawVerticalLine ((int) (p.area.getX() + nameColumn - 4.0f), p.area.getY() + 8.0f, p.area.getBottom() - 8.0f);

    if (p.note.isNotEmpty())
    {
        g.setColour (inkDim);
        g.setFont (font (12.0f));
        g.drawText (p.note, p.area.withTrimmedLeft (nameColumn + 4.0f).reduced (0, 4), juce::Justification::centredLeft);
    }

    // OUT / IN marks at the start of each row
    juce::Array<float> marked;
    for (auto& s : p.sections)
        for (size_t k = 0; k < s.jacks.size(); k += 24)    // once per row of jacks
        {
            const float rowY = s.jacks[k].centre.y;
            if (marked.contains (rowY)) continue;
            marked.add (rowY);
            g.setColour (inkDim);
            g.setFont (font (10.0f, true));
            g.drawText (s.output ? "OUT" : "IN", juce::Rectangle<float> (p.area.getX() + nameColumn - 34.0f, rowY - jackPitch * 0.5f, 26.0f, jackPitch),
                        juce::Justification::centredRight);
        }

    for (int si = 0; si < (int) p.sections.size(); ++si)
    {
        const auto& s = p.sections[(size_t) si];
        const bool hoverTitle = hover.titleOnly && &panels[(size_t) hover.panel] == &p && hover.section == si;

        // the section's name, with a bracket over its jacks; folded into lines of 24, every
        // line gets its own name and range ("TRACK OUT 25-48")
        const int lines = ((int) s.jacks.size() + 23) / 24;
        for (int line = 0; line < juce::jmax (1, lines); ++line)
        {
            const int first = line * 24, last = juce::jmin ((int) s.jacks.size(), first + 24) - 1;
            const float dy = s.jacks.empty() ? 0.0f : s.jacks[(size_t) first].centre.y - s.jacks.front().centre.y;
            const auto area = s.titleArea.translated (0.0f, dy);
            auto title = s.title;
            if (lines > 1) title << "  " << s.jacks[(size_t) first].label << "-" << s.jacks[(size_t) last].label;
            g.setFont (font (11.0f, true));
            engrave (g, title, area, hoverTitle ? ink : inkDim, juce::Justification::centredLeft);
            g.setColour (ink.withAlpha (0.25f));
            g.drawHorizontalLine ((int) area.getBottom() - 1, area.getX(), area.getX() + (float) (last - first + 1) * jackPitch - 4.0f);
        }

        for (int ji = 0; ji < (int) s.jacks.size(); ++ji)
        {
            const auto& j = s.jacks[(size_t) ji];
            const bool lit = ! hover.titleOnly && hover.jack == ji && hover.section == si && &panels[(size_t) hover.panel] == &p;
            auto r = juce::Rectangle<float> (jackRadius * 2.0f, jackRadius * 2.0f).withCentre (j.centre);
            if (j.midi)
            {
                // a 5-pin DIN socket: metal ring, black insert, five pins in a half circle, the key notch
                const auto din = r.expanded (2.0f);
                g.setColour (juce::Colour (0xffb9b6ae));
                g.fillEllipse (din.expanded (1.5f));
                g.setColour (juce::Colour (0xff141414));
                g.fillEllipse (din);
                g.setColour (juce::Colour (0xffd9d4c7));
                for (int k = 0; k < 5; ++k)
                {
                    const float a = juce::MathConstants<float>::pi * (0.75f + 0.125f * (float) k * 2.0f);   // 135..315 degrees, the top half
                    const auto pin = j.centre + juce::Point<float> (std::cos (a), std::sin (a)) * (din.getWidth() * 0.3f);
                    g.fillEllipse (juce::Rectangle<float> (1.8f, 1.8f).withCentre (pin));
                }
                g.fillRect (juce::Rectangle<float> (2.0f, 2.5f).withCentre ({ j.centre.x, din.getBottom() - 1.8f }));
                g.setColour (lit ? Colours::accent : face.darker (0.2f));
                g.drawEllipse (din.expanded (1.5f), lit ? 2.0f : 1.0f);
            }
            else
            {
            g.setColour (face.darker (0.5f));
            g.fillEllipse (r.expanded (2.5f));                 // the nut
            g.setColour (juce::Colour (0xff141414));
            g.fillEllipse (r);                                 // the hole
            g.setColour (lit ? Colours::accent : face.darker (0.2f));
            g.drawEllipse (r.expanded (2.5f), lit ? 2.0f : 1.0f);
            }

            // an input normalled behind the bay: an arc over the jack (bright while it carries,
            // faint when a cable has broken it)
            if (! s.output)
                if (hub.getPatchbay().normalInto (j.flat) >= 0)
                {
                    const bool carrying = hub.getPatchbay().isNormalCarrying (j.flat);
                    juce::Path arc;
                    const float rr = jackRadius + 5.0f;
                    arc.addCentredArc (j.centre.x, j.centre.y, rr, rr, 0.0f, -1.0f, 1.0f, true);
                    g.setColour (ink.withAlpha (carrying ? 0.95f : 0.3f));
                    g.strokePath (arc, juce::PathStrokeType (carrying ? 1.8f : 1.2f));
                }

            g.setFont (font (9.5f));
            const auto labelArea = juce::Rectangle<float> (jackPitch + 6.0f, labelH).withCentre ({ j.centre.x, j.centre.y + jackPitch * 0.5f + labelH * 0.5f });
            engrave (g, j.label, labelArea, inkDim, juce::Justification::centred);
            if (j.track >= 0)
                if (auto& tc = melville::tracks().colour; tc != nullptr)
                    if (const auto c = tc (j.track); ! c.isTransparent())
                    {
                        g.setColour (c);                // the track's colour under its number
                        g.fillRoundedRectangle (labelArea.withSizeKeepingCentre (jackPitch * 0.6f, 3.0f).translated (0.0f, labelH * 0.5f + 1.0f), 1.5f);
                    }
        }
    }
}

void PatchCanvas::engrave (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Colour ink, juce::Justification j)
{
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawText (text, r.translated (0.0f, 1.0f), j, false);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawText (text, r.translated (0.0f, -0.6f), j, false);
    g.setColour (ink);
    g.drawText (text, r, j, false);
}

void PatchCanvas::drawCable (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, juce::Colour c, float thickness, float wobble)
{
    // a cable hangs: the further apart the plugs, the deeper the sag (and one just plugged in still swings)
    const float sag = 30.0f + 0.22f * a.getDistanceFrom (b) + wobble;
    juce::Path path;
    path.startNewSubPath (a);
    // straight up and down (columns line up) it would hide the jacks between: bow it aside
    const float bow = std::abs (a.x - b.x) < 60.0f ? 34.0f + 0.12f * std::abs (a.y - b.y) : 0.0f;
    path.cubicTo (a.translated (bow, sag), b.translated (bow, sag), b);
    const juce::PathStrokeType body (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    // its shadow on the panels below: soft, and further down the further it hangs
    for (int i = 0; i < 2; ++i)
    {
        g.setColour (juce::Colours::black.withAlpha (i == 0 ? 0.16f : 0.22f));
        g.strokePath (path, juce::PathStrokeType (thickness + (i == 0 ? 7.0f : 3.0f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      juce::AffineTransform::translation (2.0f, 5.0f + thickness * 0.6f));
    }
    // the cable: dark edges, its colour, a sheen along the top where the light catches it
    g.setColour (c.darker (0.7f));
    g.strokePath (path, juce::PathStrokeType (thickness + 1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);
    g.strokePath (path, body);
    g.setColour (juce::Colours::white.withAlpha (c.getPerceivedBrightness() > 0.6f ? 0.35f : 0.22f));
    g.strokePath (path, juce::PathStrokeType (juce::jmax (0.8f, thickness * 0.3f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::translation (-thickness * 0.15f, -thickness * 0.28f));

    // the plugs: a boot in the cable's colour leading into a metal barrel at the jack, along the cable
    for (int end = 0; end < 2; ++end)
    {
        const auto p = end == 0 ? a : b;
        const auto dir = juce::Point<float> (bow * 0.35f, sag * 0.35f);       // (the way the cable leaves the jack)
        const float ang = std::atan2 (dir.y, dir.x) - juce::MathConstants<float>::halfPi;
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (ang).translated (p.x, p.y));
        const float w = thickness + 3.5f;
        // barrel (nickel), then the boot
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (juce::Rectangle<float> (-w * 0.5f + 1.5f, 1.5f, w, w * 2.6f), w * 0.3f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd8dad8), -w * 0.5f, 0.0f, juce::Colour (0xff6e716f), w * 0.5f, 0.0f, false));
        g.fillRoundedRectangle (juce::Rectangle<float> (-w * 0.42f, -w * 0.35f, w * 0.84f, w * 0.9f), w * 0.2f);
        g.setGradientFill (juce::ColourGradient (c.brighter (0.25f), -w * 0.5f, 0.0f, c.darker (0.45f), w * 0.5f, 0.0f, false));
        g.fillRoundedRectangle (juce::Rectangle<float> (-w * 0.5f, w * 0.45f, w, w * 1.6f), w * 0.3f);
        g.setColour (c.darker (0.6f));
        for (int k = 1; k <= 3; ++k)                                         // (the boot's grip rings)
            g.drawHorizontalLine ((int) (w * 0.45f + w * 0.45f * (float) k), -w * 0.42f, w * 0.42f);
    }
}

void PatchCanvas::drawWire (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, juce::Colour c, float thickness)
{
    // hook-up wire behind the bay: pulled tighter than a patch cable, soldered at each end
    const float sag = 12.0f + 0.08f * a.getDistanceFrom (b);
    const float bow = std::abs (a.x - b.x) < 60.0f ? 20.0f + 0.06f * std::abs (a.y - b.y) : 0.0f;
    juce::Path path;
    path.startNewSubPath (a);
    path.cubicTo (a.translated (bow, sag), b.translated (bow, sag), b);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.strokePath (path, juce::PathStrokeType (thickness + 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.withMultipliedSaturation (0.85f));
    g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    for (auto p : { a, b })
    {
        g.setColour (juce::Colour (0xffbfc2c4));          // the solder
        g.fillEllipse (juce::Rectangle<float> (thickness + 3.0f, thickness + 3.0f).withCentre (p));
    }
}

void PatchCanvas::drawNormals (juce::Graphics& g) const
{
    multicores.clear();
    struct Group { std::vector<std::pair<juce::Point<float>, juce::Point<float>>> ends; juce::Colour colour; };
    std::map<std::tuple<int, int, int, int>, Group> groups;
    for (auto& [src, d] : hub.getPatchbay().getNormals())
    {
        int sp = -1, dp = -1;
        const auto* ss = sectionFor (src, true, &sp);
        const auto* ds = sectionFor (d, false, &dp);
        const auto* sj = jackFor (src, true);
        const auto* dj = jackFor (d, false);
        if (ss == nullptr || ds == nullptr || sj == nullptr || dj == nullptr) continue;
        const int ssi = (int) (ss - panels[(size_t) sp].sections.data());
        const int dsi = (int) (ds - panels[(size_t) dp].sections.data());
        auto& grp = groups[{ sp, ssi, dp, dsi }];
        grp.colour = sj->midi ? juce::Colour (0xff9a9a96) : panels[(size_t) sp].colour;
        grp.ends.push_back ({ sj->centre, dj->centre });
    }
    for (auto& [key, grp] : groups)
    {
        if (showEveryCable || grp.ends.size() < 3)
        {
            for (auto& [a, b] : grp.ends) drawWire (g, a, b, grp.colour, 2.2f);
            continue;
        }
        // a loom: the run laced together, with its count
        juce::Point<float> a, b;
        for (auto& [x, y] : grp.ends) { a += x; b += y; }
        a /= (float) grp.ends.size();
        b /= (float) grp.ends.size();
        drawWire (g, a, b, grp.colour, 6.0f);
        const float sag = 12.0f + 0.08f * a.getDistanceFrom (b);
        const float bow = std::abs (a.x - b.x) < 60.0f ? 20.0f + 0.06f * std::abs (a.y - b.y) : 0.0f;
        const auto mid = (a + b) * 0.5f + juce::Point<float> (bow * 0.75f, sag * 0.75f);
        auto tag = juce::Rectangle<float> (34.0f, 18.0f).withCentre (mid);
        g.setColour (juce::Colour (0xffe6dcc0));
        g.fillRect (tag);
        g.setColour (juce::Colour (0xff23201b));
        g.setFont (font (11.0f, true));
        g.drawText (juce::String ((int) grp.ends.size()), tag, juce::Justification::centred);
        multicores.push_back ({ std::get<0> (key), std::get<1> (key), std::get<2> (key), std::get<3> (key), mid });
    }
    cordsSeen = true;
    if (cordBorn.size() > 4096) cordBorn.clear();     // (pulled cables: forget them now and then)
}

void PatchCanvas::drawCables (juce::Graphics& g) const
{
    multicores.clear();
    const juce::Colour midiCable (0xff1e1e20);
    struct Group { std::vector<std::pair<juce::Point<float>, juce::Point<float>>> ends; juce::Colour colour; float wobble = 0.0f; };
    const double now = juce::Time::getMillisecondCounterHiRes();
    std::map<std::tuple<int, int, int, int>, Group> groups;

    for (auto& [d, cord] : hub.getPatchbay().getAllCords())
    {
        int sp = -1, dp = -1;
        const auto* ss = sectionFor (cord.source, true, &sp);
        const auto* ds = sectionFor (d, false, &dp);
        const auto* sj = jackFor (cord.source, true);
        const auto* dj = jackFor (d, false);
        if (ss == nullptr || ds == nullptr || sj == nullptr || dj == nullptr) continue;   // not on a panel (beyond the reel, say)
        const int ssi = (int) (ss - panels[(size_t) sp].sections.data());
        const int dsi = (int) (ds - panels[(size_t) dp].sections.data());
        auto& grp = groups[{ sp, ssi, dp, dsi }];
        grp.colour = sj->midi ? midiCable : panels[(size_t) sp].colour;       // (MIDI: black 5-pin cable)
        grp.ends.push_back ({ sj->centre, dj->centre });
        // just plugged in? (the cables there when the bay first opened don't swing)
        const auto key = std::make_pair (cord.source, d);
        auto it = cordBorn.find (key);
        if (it == cordBorn.end()) it = cordBorn.emplace (key, cordsSeen ? now : 0.0).first;
        const double age = (now - it->second) * 0.001;
        if (age < 1.4)
        {
            grp.wobble = juce::jmax (grp.wobble, (float) (18.0 * std::exp (-age * 3.2) * std::sin (age * 13.0)));
            swingingUntil = juce::jmax (swingingUntil, it->second + 1400.0);
        }
    }

    for (auto& [key, grp] : groups)
    {
        if (showEveryCable || grp.ends.size() < 3)
        {
            for (auto& [a, b] : grp.ends) drawCable (g, a, b, grp.colour, 3.5f, grp.wobble);
            continue;
        }
        // a multicore: from the middle of the jacks it leaves to the middle of those it reaches
        juce::Point<float> a, b;
        for (auto& [x, y] : grp.ends) { a += x; b += y; }
        a /= (float) grp.ends.size();
        b /= (float) grp.ends.size();
        drawCable (g, a, b, grp.colour, 8.0f, grp.wobble);

        const float sag = 30.0f + 0.22f * a.getDistanceFrom (b);
        const float bow = std::abs (a.x - b.x) < 60.0f ? 34.0f + 0.12f * std::abs (a.y - b.y) : 0.0f;
        const auto mid = (a + b) * 0.5f + juce::Point<float> (bow * 0.75f, sag * 0.75f);
        auto tag = juce::Rectangle<float> (34.0f, 18.0f).withCentre (mid);
        g.setColour (juce::Colour (0xff141414));
        g.fillRoundedRectangle (tag, 9.0f);
        g.setColour (grp.colour == midiCable ? juce::Colour (0xffb9b6ae) : grp.colour);
        g.drawRoundedRectangle (tag, 9.0f, 1.5f);
        g.setFont (font (11.0f, true));
        g.drawText (juce::String ((int) grp.ends.size()), tag, juce::Justification::centred);
        multicores.push_back ({ std::get<0> (key), std::get<1> (key), std::get<2> (key), std::get<3> (key), mid });
    }
}


//==============================================================================
void PatchCanvas::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.position);
    if (h.panel != hover.panel || h.section != hover.section || h.jack != hover.jack || h.titleOnly != hover.titleOnly)
    {
        hover = h;
        juce::String tip;
        if (h.panel >= 0)
        {
            const auto& s = panels[(size_t) h.panel].sections[(size_t) h.section];
            auto& pb = hub.getPatchbay();
            if (h.titleOnly)
                tip = s.output ? "Drag onto an input section to patch all " + juce::String ((int) s.jacks.size()) + " in order"
                               : "Drop an output section here to patch it in order";
            else
            {
                const auto& j = s.jacks[(size_t) h.jack];
                const auto& p = panels[(size_t) h.panel];
                tip << p.title << "  " << s.title << " " << j.label << (s.output ? "  (output)" : "  (input)");
                if (j.track >= 0)
                    if (auto& tn = melville::tracks().name; tn != nullptr)
                        if (const auto n = tn (j.track); n.isNotEmpty()) tip << "  \"" << n << "\"";
                tip << "\n" << s.description;
                juce::StringArray to;
                for (auto& [d, c] : pb.getAllCords())
                {
                    if (s.output && c.source == j.flat) to.add (pb.destName (d));
                    if (! s.output && d == j.flat)      to.add (pb.sourceName (c.source));
                }
                tip << "\n" << (to.isEmpty() ? juce::String ("Nothing cabled.")
                                               : (s.output ? "Cabled to: " : "Cabled from: ") + to.joinIntoString (", "));
                // the normals behind it
                juce::StringArray behind;
                for (auto& [ns, nd] : pb.getNormals())
                {
                    if (s.output && ns == j.flat) behind.add (pb.destName (nd));
                    if (! s.output && nd == j.flat) behind.add (pb.sourceName (ns));
                }
                if (behind.isEmpty())
                    tip << "\n" << (rearView ? (s.output ? "Drag to an input to wire a normal behind the bay." : "No normal: drag to an output to wire one.")
                                             : "Nothing normalled behind the bay.");
                else if (s.output)
                    tip << "\nNormalled (behind the bay) to: " << behind.joinIntoString (", ");
                else
                    tip << "\nNormalled from " << behind[0]
                        << (pb.isNormalCarrying (j.flat) ? " (carrying: no cable in it)" : " (broken by the cable in it)");
            }
        }
        setTooltip (tip);
        setMouseCursor (h.panel >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void PatchCanvas::mouseExit (const juce::MouseEvent&)
{
    hover = {};
    repaint();
}

void PatchCanvas::mouseDown (const juce::MouseEvent& e)
{
    drag = {};
    const auto h = hitTest (e.position);

    if (h.panel < 0)
    {
        // a multicore's tag
        for (auto& m : multicores)
            if (m.label.getDistanceFrom (e.position) < 14.0f) { showMulticoreMenu (m.sp, m.ss, m.dp, m.ds); return; }
        return;
    }

    if (e.mods.isPopupMenu()) { if (! h.titleOnly) showJackMenu (h); return; }

    const auto& s = panels[(size_t) h.panel].sections[(size_t) h.section];
    auto& pb = hub.getPatchbay();
    drag.from = h;
    drag.end = e.position;

    if (h.titleOnly)
    {
        if (! s.output) return;
        drag.fromTitle = true;
        for (auto& j : s.jacks) drag.sources.push_back (j.flat);
        drag.start = { s.titleArea.getCentreX(), s.titleArea.getBottom() };
    }
    else if (s.output)
    {
        drag.sources.push_back (s.jacks[(size_t) h.jack].flat);
        drag.start = s.jacks[(size_t) h.jack].centre;
    }
    else if (rearView)
    {
        // behind the bay: unsolder the normal from the input, and it comes away on its wire
        const int dest = s.jacks[(size_t) h.jack].flat;
        if (const int src = pb.normalInto (dest); src >= 0)
        {
            drag.sources.push_back (src);
            pb.removeNormal (dest);
            if (auto* j = jackFor (src, true)) drag.start = j->centre;
        }
        else
            drag.start = s.jacks[(size_t) h.jack].centre;     // an input with none: drag to an output
    }
    else
    {
        // pulling the plug out of an input: it comes away on its cable(s)
        const int dest = s.jacks[(size_t) h.jack].flat;
        for (auto& [d, c] : pb.getAllCords())
            if (d == dest) drag.sources.push_back (c.source);
        if (drag.sources.empty())
        {
            drag.start = s.jacks[(size_t) h.jack].centre;     // an empty input: drag to an output
        }
        else
        {
            for (int src : drag.sources) pb.disconnect (src, dest);
            if (auto* j = jackFor (drag.sources.front(), true)) drag.start = j->centre;
        }
    }
    drag.active = true;
    repaint();
}

void PatchCanvas::mouseDrag (const juce::MouseEvent& e)
{
    if (! drag.active) return;
    drag.end = e.position;
    hover = hitTest (e.position);
    if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        vp->autoScroll (e.getEventRelativeTo (vp).x, e.getEventRelativeTo (vp).y, 30, 12);
    repaint();
}

void PatchCanvas::mouseUp (const juce::MouseEvent& e)
{
    if (! drag.active) return;
    const auto to = hitTest (e.position);
    const auto& fromSection = panels[(size_t) drag.from.panel].sections[(size_t) drag.from.section];

    if (to.panel >= 0)
    {
        const auto& s = panels[(size_t) to.panel].sections[(size_t) to.section];
        if (! fromSection.output && drag.sources.empty() && s.output && ! to.titleOnly)
        {
            // dragged from an empty input to an output
            link (s.jacks[(size_t) to.jack].flat, fromSection.jacks[(size_t) drag.from.jack].flat);
        }
        else if (! s.output && ! drag.sources.empty())
        {
            if (drag.fromTitle)
            {
                // a whole section, in order, from the jack it was dropped on
                const int first = to.titleOnly ? 0 : to.jack;
                for (size_t k = 0; k < drag.sources.size() && first + (int) k < (int) s.jacks.size(); ++k)
                    link (drag.sources[k], s.jacks[(size_t) first + k].flat);
            }
            else if (! to.titleOnly)
            {
                for (int src : drag.sources) link (src, s.jacks[(size_t) to.jack].flat);
            }
        }
    }
    // dropped anywhere else: a plug pulled from an input stays out
    drag = {};
    repaint();
}

//==============================================================================
void PatchCanvas::showJackMenu (const Hit& h)
{
    const auto& s = panels[(size_t) h.panel].sections[(size_t) h.section];
    const int flat = s.jacks[(size_t) h.jack].flat;
    auto& pb = hub.getPatchbay();

    if (rearView)
    {
        // behind the bay: the normals on this jack
        std::vector<int> dests;
        for (auto& [ns, nd] : pb.getNormals())
            if (s.output ? ns == flat : nd == flat) dests.push_back (nd);
        juce::PopupMenu m;
        m.addSectionHeader ((s.output ? pb.sourceName (flat) : pb.destName (flat)) + "  (behind the bay)");
        if (dests.empty()) m.addItem (-1, "No normals", false);
        for (size_t i = 0; i < dests.size(); ++i)
            m.addItem (10 + (int) i, "Cut the normal " + (s.output ? "to " + pb.destName (dests[i]) : "from " + pb.sourceName (pb.normalInto (flat))));
        if (dests.size() > 1) { m.addSeparator(); m.addItem (1, "Cut them all"); }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, dests] (int r)
        {
            auto& p = hub.getPatchbay();
            if (r == 1) for (int d : dests) p.removeNormal (d);
            else if (r >= 10) p.removeNormal (dests[(size_t) (r - 10)]);
        });
        return;
    }

    std::vector<std::pair<int, Cord>> cords;    // (dest, cord)
    for (auto& dc : pb.getAllCords())
        if (s.output ? dc.second.source == flat : dc.first == flat) cords.push_back (dc);

    juce::PopupMenu m;
    m.addSectionHeader (s.output ? pb.sourceName (flat) : pb.destName (flat));
    if (cords.empty()) m.addItem (-1, "No cables", false);

    const std::pair<const char*, float> levels[] = { { "0 dB", 1.0f }, { "-3 dB", 0.7079f }, { "-6 dB", 0.5012f }, { "-12 dB", 0.2512f }, { "-18 dB", 0.1259f } };
    for (size_t i = 0; i < cords.size(); ++i)
    {
        const auto& [d, c] = cords[i];
        juce::PopupMenu sub;
        for (int k = 0; k < 5; ++k)
            sub.addItem ((int) i * 100 + 10 + k, levels[k].first, true, std::abs (c.gain - levels[k].second) < 0.01f);
        sub.addSeparator();
        sub.addItem ((int) i * 100 + 99, "Pull this cable");
        m.addSubMenu (s.output ? pb.destName (d) : pb.sourceName (c.source), sub);
    }
    if (! cords.empty())
    {
        m.addSeparator();
        m.addItem (1, "Pull every cable here");
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [this, cords, levels, flat] (int r)
                     {
                         auto& p = hub.getPatchbay();
                         if (r == 1) { for (auto& [d, c] : cords) p.disconnect (c.source, d); return; }
                         if (r < 10) return;
                         const auto& [d, c] = cords[(size_t) (r / 100)];
                         const int k = r % 100;
                         if (k == 99) p.disconnect (c.source, d);
                         else if (k >= 10 && k < 15) p.connect (c.source, d, levels[k - 10].second);
                     });
}

void PatchCanvas::showMulticoreMenu (int sp, int ss, int dp, int ds)
{
    const auto& from = panels[(size_t) sp].sections[(size_t) ss];
    const auto& to = panels[(size_t) dp].sections[(size_t) ds];
    juce::PopupMenu m;
    m.addSectionHeader (panels[(size_t) sp].title + " " + from.title + "  ->  " + panels[(size_t) dp].title + " " + to.title);
    m.addItem (rearView ? 3 : 1, rearView ? "Cut the whole loom" : "Pull the whole multicore");
    m.addItem (2, rearView ? "Show every wire" : "Show every cable");
    std::vector<int> srcs, dsts;
    for (auto& j : from.jacks) srcs.push_back (j.flat);
    for (auto& j : to.jacks) dsts.push_back (j.flat);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                     [this, srcs, dsts] (int r)
                     {
                         if (r == 1)
                         {
                             auto& p = hub.getPatchbay();
                             for (int d : dsts) for (int s : srcs) if (p.isConnected (s, d)) p.disconnect (s, d);
                         }
                         else if (r == 3)
                         {
                             auto& p = hub.getPatchbay();
                             for (int d : dsts) if (std::find (srcs.begin(), srcs.end(), p.normalInto (d)) != srcs.end()) p.removeNormal (d);
                         }
                         else if (r == 2)
                         {
                             setShowEveryCable (true);
                             if (onShowEveryCable) onShowEveryCable();
                         }
                     });
}

//==============================================================================
PatchbayView::PatchbayView (Hub& h) : hub (h), canvas (h)
{
    // DEFAULT, PULL ALL, SAVE AS USUAL, SAVE and OPEN: each on the tab you're on (audio or MIDI)
    defaultButton.setTooltip ("Pull this tab's cables and put back its usual wiring, as cables (the other tab's are left as they are)");
    defaultButton.onClick = [this]
    {
        const auto sc = canvas.scope();
        if (Hub::hasUsualWiring())
            juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::QuestionIcon, "Default patch",
                "Pull every " + side() + " cable and put back the usual " + side() + " wiring: your own (saved with SAVE AS USUAL), or MELVILLE's factory wiring?",
                "Your wiring", "Factory", "Cancel", this,
                juce::ModalCallbackFunction::create ([this, sc] (int r) { if (r == 1) hub.defaultPatch (false, sc); else if (r == 2) hub.defaultPatch (true, sc); }));
        else
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Default patch",
                "Pull every " + side() + " cable and cable it the way MELVILLE starts?", "Rewire", "Cancel", this,
                juce::ModalCallbackFunction::create ([this, sc] (int ok) { if (ok) hub.defaultPatch (true, sc); }));
    };
    usualButton.setTooltip ("Keep this tab's cables as your usual wiring for it (the other tab's usual wiring is kept as it was)");
    usualButton.onClick = [this]
    {
        const auto sc = canvas.scope();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Save as usual",
            "Keep the " + side() + " cables patched now as your usual " + side() + " wiring? DEFAULT puts them back, and a new session can start with them.",
            "Save", "Cancel", this,
            juce::ModalCallbackFunction::create ([this, sc] (int ok) { if (ok) hub.saveUsualWiring (sc); }));
    };
    clearButton.setTooltip ("Pull every cable on this tab out (the normals behind the bay still carry)");
    clearButton.onClick = [this]
    {
        const auto sc = canvas.scope();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Pull every cable",
            "Pull every " + side() + " cable out? Only what's normalled behind the bay stays connected (DEFAULT puts the usual cables back).",
            "Pull them", "Cancel", this,
            juce::ModalCallbackFunction::create ([this, sc] (int ok) { if (ok) hub.getPatchbay().clearAll (sc); }));
    };
    saveButton.setTooltip ("Save this tab's cables to a file");
    openButton.setTooltip ("Open a saved patch onto this tab (only its cables change)");

    // FLIP: behind the bay, the normals
    flipButton.setClickingTogglesState (true);
    flipButton.setColour (juce::TextButton::buttonOnColourId, Colours::accent);
    flipButton.setColour (juce::TextButton::textColourOnId, Colours::bg);
    flipButton.setTooltip ("Turn the bay round: behind it, wire normals that carry until a cable is plugged into the input. "
                           "They're kept for every session");
    flipButton.onClick = [this] { flip(); };
    cutAllButton.setTooltip ("Cut every normal on this tab");
    cutAllButton.onClick = [this]
    {
        const auto sc = canvas.scope();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Cut every normal",
            "Cut every " + side() + " normal behind the bay? (For every session: they're the studio's.)", "Cut them", "Cancel", this,
            juce::ModalCallbackFunction::create ([this, sc] (int ok) { if (ok) hub.getPatchbay().clearNormals (sc); }));
    };
    fromCablesButton.setTooltip ("Wire a normal behind every input that has a cable in it on the front, from that cable's output");
    fromCablesButton.onClick = [this]
    {
        const auto sc = canvas.scope();
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Copy the cables",
            "Wire the " + side() + " cables patched now behind the bay as normals (one into each input), for every session?", "Wire them", "Cancel", this,
            juce::ModalCallbackFunction::create ([this, sc] (int ok)
            {
                if (! ok) return;
                auto& pb = hub.getPatchbay();
                std::vector<int> done;
                for (auto& [d, c] : pb.getAllCords())
                    if (pb.inScope (d, sc) && std::find (done.begin(), done.end(), d) == done.end())
                    {
                        pb.setNormal (c.source, d);
                        done.push_back (d);
                    }
            }));
    };
    addChildComponent (cutAllButton);
    addChildComponent (fromCablesButton);
    addAndMakeVisible (flipButton);
    saveButton.onClick = [this] { save(); };
    openButton.onClick = [this] { open(); };
    everyCable.setTooltip ("Draw every cable on its own instead of runs as multicores");
    everyCable.setColour (juce::ToggleButton::textColourId, Colours::text);
    everyCable.setColour (juce::ToggleButton::tickColourId, Colours::accent);
    everyCable.onClick = [this] { canvas.setShowEveryCable (everyCable.getToggleState()); };
    canvas.onShowEveryCable = [this] { everyCable.setToggleState (true, juce::dontSendNotification); };
    for (auto* b : { &usualButton, &defaultButton, &clearButton, &saveButton, &openButton }) addAndMakeVisible (b);

    // AUDIO and MIDI: the same panels, in the same order, each with its own jacks
    for (auto* t : { &audioTab, &midiTab })
    {
        t->setRadioGroupId (0x6d69);
        t->setClickingTogglesState (true);
        t->setColour (juce::TextButton::buttonOnColourId, Colours::accent);
        t->setColour (juce::TextButton::textColourOnId, Colours::bg);
        t->setWantsKeyboardFocus (false);
        addAndMakeVisible (t);
    }
    audioTab.setConnectedEdges (juce::Button::ConnectedOnRight);
    midiTab.setConnectedEdges (juce::Button::ConnectedOnLeft);
    audioTab.setToggleState (true, juce::dontSendNotification);
    audioTab.setTooltip ("The audio patchbay");
    midiTab.setTooltip ("The MIDI patchbay: 5-pin DIN, one cable carries all sixteen channels");
    audioTab.onClick = [this] { if (audioTab.getToggleState()) { canvas.setMidiView (false); resized(); repaint(); } };
    midiTab.onClick  = [this] { if (midiTab.getToggleState())  { canvas.setMidiView (true);  resized(); repaint(); } };
    addAndMakeVisible (everyCable);
    viewport.setViewedComponent (&canvas, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    setSize (1280, 860);
}

PatchbayView::~PatchbayView() = default;

juce::String PatchbayView::side() const { return midiTab.getToggleState() ? "MIDI" : "audio"; }

void PatchbayView::flip()
{
    const bool rear = flipButton.getToggleState();
    canvas.setRearView (rear);
    for (auto* b : { &usualButton, &defaultButton, &clearButton, &saveButton, &openButton }) b->setVisible (! rear);
    cutAllButton.setVisible (rear);
    fromCablesButton.setVisible (rear);
    everyCable.setButtonText (rear ? "SHOW EVERY WIRE" : "SHOW EVERY CABLE");
    resized();
    repaint();
}

void PatchbayView::paint (juce::Graphics& g)
{
    g.fillAll (Colours::bg);
    auto bar = getLocalBounds().removeFromTop (46);
    g.setColour (canvas.isRearView() ? juce::Colour (0xff2a2b2d) : Colours::panel);
    g.fillRect (bar);
    g.setColour (Colours::textDim);
    g.setFont (font (12.0f));
    juce::String hint;
    if (canvas.isRearView())
        hint = "BEHIND THE BAY: wire OUT to IN. A normal carries until a cable's plugged into the input. Kept for every session.";
    else
        hint = midiTab.getToggleState() ? "OUT to IN; a cable carries all 16 channels. FLIP to see behind."
                                        : "Drag OUT to IN. An arc over an input: normalled behind (FLIP to see).";
    g.drawText (hint, textArea, juce::Justification::centredLeft, true);
}

void PatchbayView::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (46).reduced (10, 9);
    audioTab.setBounds (bar.removeFromLeft (76));
    midiTab.setBounds (bar.removeFromLeft (76));
    bar.removeFromLeft (8);
    flipButton.setBounds (bar.removeFromLeft (64));
    if (canvas.isRearView())
        for (auto* b : { &cutAllButton, &fromCablesButton })
        {
            b->setBounds (bar.removeFromRight (b == &fromCablesButton ? 140 : 84));
            bar.removeFromRight (6);
        }
    else
        for (auto* b : { &openButton, &saveButton, &clearButton, &defaultButton, &usualButton })
        {
            b->setBounds (bar.removeFromRight (b == &usualButton ? 116 : b == &clearButton ? 96 : 80));
            bar.removeFromRight (6);
        }
    everyCable.setBounds (bar.removeFromRight (170));
    textArea = bar.withTrimmedLeft (8).withTrimmedRight (8);
    viewport.setBounds (r);

    const int w = viewport.getMaximumVisibleWidth();
    canvas.setSize (w, canvas.getHeight());
    canvas.rebuild();
    canvas.setSize (w, juce::jmax (canvas.getContentHeight(), viewport.getMaximumVisibleHeight()));
}

void PatchbayView::save()
{
    chooser = std::make_unique<juce::FileChooser> ("Save the " + side() + " patch", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.melpatch");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              hub.getPatchbay().toXml (canvas.scope())->writeTo (f.withFileExtension ("melpatch"));
                          });
}

void PatchbayView::open()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a patch onto the " + side() + " tab", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.melpatch");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (auto xml = juce::parseXML (fc.getResult()))
                                  if (xml->hasTagName ("PATCH")) hub.getPatchbay().fromXml (*xml, canvas.scope());
                          });
}

} // namespace melville
