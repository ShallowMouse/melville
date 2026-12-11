#pragma once

// MELVILLE's control surfaces over OSC: the hardware TWAIN, the HAWTHORNE transport (and a meter
// bridge later), or TouchOSC pages standing in for them. Listens on a UDP port (8100) and answers
// on the reply port (9100) with every lamp and readout, so a surface's keys light like the
// hardware's LEDs. A surface that only listens should send /melville/sync now and then (every few
// seconds) so MELVILLE keeps answering it. Set up in MELVILLE's INTERFACE window. (IRVING's own
// OSC is on 9000 / 9001.)
//
// DEVICES: each surface is added to a list with its type - HAWTHORNE (the deck), TWAIN (the
// control room) or everything - and its address. Several of a type is fine: two transports, a
// tablet and a hardware TWAIN. A device is sent only what its type uses and may press only what
// its type owns, so a transport can't touch the monitoring. With devices listed, anything else on
// the network is ignored, which is what stops a stray message hitting record; with none listed
// MELVILLE answers whatever it hears, so a new setup works before you've listed anything. Either
// way every surface MELVILLE hears from shows in INTERFACE, with its type guessed from what it
// sends, so adding it is one click.
//   /melville/hello  "hawthorne" | "twain" | "all"[, name[, serial[, firmware]]]    a device announcing itself
//
// FINDING THE HARDWARE: a box takes its address from the router and calls out to the whole network
// (a broadcast hello) until MELVILLE answers; whoever answers is MELVILLE to it. A listed box is known
// by its serial, so when the router gives it a new address MELVILLE follows it there (once the old
// address has gone quiet). Its SETTINGS (once paired) can fix its address, or MELVILLE's for it:
//   /melville/settings/get                         -> /melville/settings/now  serial, what it has (BoxNetwork::fromReport)
//   /melville/settings  key, BoxNetwork::toStrings -> /melville/settings/done serial "kept" | "trying",
//                                                     or /melville/settings/refused serial why
//   a network change is tried for 30 s; when MELVILLE hears the box again: /melville/settings/result serial "kept" | "reverted"
//
// PAIRING AND FIRMWARE (the hardware): PAIR in INTERFACE sends the box /melville/pair; the box asks
// on its own display and, if PLAY is pressed there, answers /melville/paired serial key (or
// /melville/pair/declined serial). MELVILLE keeps the key with the device: it's what lets it put new
// firmware on the box (Core/FirmwareUpload.h) - the signed firmware it carries in its "firmware"
// folder, offered when it's newer than what the box says it runs. A key only counts if MELVILLE
// asked that box to pair in the last minute, so nothing else on the network can slip one in.
//
// TWAIN
//   /twain/source/mix  /twain/source/2track  /twain/source/ext1  /twain/source/ext2     press
//   /twain/speakers/a  /twain/speakers/b  /twain/speakers/c                            press
//   /twain/dim  /twain/mute  /twain/mono                                     press: on / off
//   /twain/meters/follow  /hawthorne  /whitman  /time  /sidecar             press: what the meter bridge shows
//   /twain/ref                                                 press: the level to 0 dB
//   /twain/level f       0..1 = -60 .. +6 dB (a knob)
//   /twain/level/step f  half-dB steps, + or - (what an encoder sends)
//   back: each key 1 / 0; /twain/level f; /twain/level/text s; /twain/display/1 s, /twain/display/2 s
//
// HAWTHORNE (its transport; without a reel, the play / stop / record keys run MELVILLE's clock)
//   /hawthorne/rtz  /stop  /play  /reverse  /rec                                        press
//   /hawthorne/rew  /hawthorne/ffw                         held: winds while it's held down
//   /hawthorne/mark                                        press: a marker here
//   /hawthorne/marker/prev  /hawthorne/marker/next         press: to the marker before / after
//   /hawthorne/in  /hawthorne/out                          press: the autolocator's IN / OUT here
//   /hawthorne/goto/in  /hawthorne/goto/out                press: go there
//   /hawthorne/loop  /hawthorne/auto  /hawthorne/rehearse  press: on / off
//   /hawthorne/locate/1 .. /8                              press: go to LOC n (or store it, after STORE)
//   /hawthorne/store                                       press: the next LOC key stores here
//   /hawthorne/store/1 .. /8                               press: store LOC n here
//   /hawthorne/vari/up  /hawthorne/vari/down               press: to the next whole semitone up / down (VARI goes an octave each
//                                                          way; past that Hawthorne changes the deck speed, as on a real machine)
//   /hawthorne/save                                        press: save the reel
//   /hawthorne/end                                         press: to the end of what's recorded
//   /hawthorne/marker/delete                               press: delete the marker it's in (marker/now)
//   /hawthorne/click                                       press: MELVILLE's click on / off
//   back: each key 1 / 0 (LOC n lit: it holds a place; IN / OUT lit: set); /hawthorne/counter s;
//         /hawthorne/in/text s, /hawthorne/out/text s; /hawthorne/marker/now s, /hawthorne/marker/next s;
//         /hawthorne/beat s ("bar.beat", "12.3": Hawthorne's own, as its counter shows it - count-in bars are
//         negative, no bar 0; empty with no reel on the deck or a reel with no tempo);
//         /hawthorne/speed f (the deck's play speed setting, 1 = as recorded: varispeed and deck ips)
//
// /transport/... (rtz stop play rec rew ffw, counter): MELVILLE's transport, as on its bar
// /melville/sync                                        any surface: send me everything

#include <JuceHeader.h>
#include "../Core/OscDevices.h"
#include "../Core/FirmwareUpload.h"
#include "../Core/TwainNode.h"
#include "../Core/ClockNode.h"
#include "../Hosted/MelvilleHosted.h"
#include "LanAddress.h"
#include <map>

namespace melville
{

class OscControl : private juce::Thread, private juce::Timer
{
public:
    // what a surface drives, and the list (Core/OscDevices.h, so the tests can read them)
    using DeviceType = melville::DeviceType;
    using Device = melville::OscDevice;
    using Settings = melville::OscSettings;
    static constexpr int typeHawthorne = melville::typeHawthorne, typeTwain = melville::typeTwain,
                         typeEverything = melville::typeEverything, numDeviceTypes = melville::numDeviceTypes;
    static juce::String deviceTypeName (int t) { return melville::deviceTypeName (t); }
    static juce::String deviceTypeWhat (int t) { return melville::deviceTypeWhat (t); }
    static bool typeWants (int t, const juce::String& a) { return melville::typeWants (t, a); }
    static int typeOf (const juce::String& a) { return melville::typeOf (a); }

    /** A surface MELVILLE has heard from that isn't on the list: INTERFACE offers to add it. */
    struct Candidate
    {
        int type = typeEverything;       // what it looks like, or said it is
        bool announced = false;          // it introduced itself (/melville/hello)
        juce::String name, serial, firmware;
        juce::uint32 lastHeard = 0;
    };

    /** The one MELVILLE runs (for its settings), or nullptr. */
    static OscControl*& instance() { static OscControl* o = nullptr; return o; }
    /** The settings changed (to save them). */
    std::function<void (const Settings&)> onSettingsChanged;
    /** MELVILLE's clock (its click), for the CLICK key. */
    ClockNode* clock = nullptr;

    explicit OscControl (TwainNode& t) : juce::Thread ("MELVILLE OSC"), twain (t) { instance() = this; }
    ~OscControl() override { stop(); if (instance() == this) instance() = nullptr; }

    /** Use these settings: stops, and starts again if it's on. Returns false if the port couldn't be opened. */
    bool apply (const Settings& s)
    {
        stop();
        settings = s;
        surfaces.clear();
        if (onSettingsChanged) onSettingsChanged (settings);
        if (! settings.enabled) return true;
        socket = std::make_unique<juce::DatagramSocket> (false);
        if (! socket->bindToPort (settings.listenPort)) { socket.reset(); failed = true; return false; }
        failed = false;
        port = settings.listenPort;
        candidates.clear();
        for (auto& d : settings.devices) surfaceFor (d.host, d.type, d.replyPort);
        startThread();
        startTimerHz (15);
        meterTimer.startTimerHz (30);
        return true;
    }

    void stop()
    {
        stopTimer();
        meterTimer.stopTimer();
        if (socket != nullptr) socket->shutdown();
        stopThread (1000);
        socket.reset();
        port = 0;
        failed = false;
    }

    const Settings& getSettings() const noexcept { return settings; }
    int getPort() const noexcept { return port; }
    juce::String getAddress() const
    {
        return port == 0 ? juce::String() : lanAddress() + ":" + juce::String (port);
    }

    /** Surfaces heard from that aren't on the list, newest first. */
    std::vector<std::pair<juce::String, Candidate>> getCandidates() const
    {
        std::vector<std::pair<juce::String, Candidate>> v (candidates.begin(), candidates.end());
        std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.second.lastHeard > b.second.lastHeard; });
        return v;
    }

    /** When a listed device was last heard from ("", "just now", "12 s ago"). */
    juce::String lastHeard (const juce::String& host) const
    {
        const auto it = surfaces.find (host);
        if (it == surfaces.end() || it->second.lastHeard == 0) return {};
        return ago (it->second.lastHeard);
    }

    static juce::String ago (juce::uint32 when)
    {
        const auto secs = (juce::Time::getMillisecondCounter() - when) / 1000u;
        if (secs < 2)   return "just now";
        if (secs < 120) return juce::String ((int) secs) + " s ago";
        return juce::String ((int) (secs / 60u)) + " min ago";
    }

    //==========================================================================
    // the hardware: its firmware, pairing and updates

    /** The firmware a device said it runs (in its hello), or "". */
    juce::String firmwareOf (const juce::String& host) const
    {
        const auto it = info.find (host);
        return it == info.end() ? juce::String() : it->second.firmware;
    }

    /** The firmware MELVILLE carries for a type of hardware (none: an empty file). */
    static FirmwareFile carriedFirmware (int type)
    {
       #if JUCE_MAC
        // (in the app bundle's Resources)
        const auto folder = juce::File::getSpecialLocation (juce::File::currentApplicationFile).getChildFile ("Contents/Resources/firmware");
       #else
        const auto folder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("firmware");
       #endif
        return bundledFirmware (folder, type);
    }

    /** Ask the listed device at this address to pair: it asks on its own display (PLAY: yes). */
    bool requestPair (const juce::String& host)
    {
        const auto* d = deviceAt (host);
        if (d == nullptr || socket == nullptr) return false;
        auto& sf = surfaceFor (host, d->type, d->replyPort);
        if (! sf.connected || ! sf.sender->send ("/melville/pair", juce::String ("MELVILLE"))) return false;
        pairing[host] = { pairAsking, juce::jmax (1u, juce::Time::getMillisecondCounter()) };
        return true;
    }

    /** Where pairing with this device has got to ("" when nothing's happening). */
    juce::String pairStatus (const juce::String& host) const
    {
        const auto it = pairing.find (host);
        if (it == pairing.end()) return {};
        switch (it->second.state)
        {
            case pairAsking:   { const auto* d = deviceAt (host);
                                 return d != nullptr && d->type == typeMeters ? "pairing: press PAIR on the meter bridge"
                                                                              : "pairing: press PLAY on the box"; }
            case pairDone:     return "paired";
            case pairDeclined: return "not paired: it was turned down on the box";
            case pairNoAnswer: return "not paired: no answer from the box";
            default:           return {};
        }
    }

    /** Put the firmware MELVILLE carries on this (paired) device. Returns why not, or "" if it has started. */
    juce::String startUpdate (const juce::String& host)
    {
        const auto* d = deviceAt (host);
        if (d == nullptr) return "it isn't on the list";
        if (d->key.isEmpty()) return "pair it first (PAIR, then PLAY on the box)";
        if (upload != nullptr && upload->getState() == FirmwareUpload::sending) return "another update is still going";
        const auto fw = carriedFirmware (d->type);
        if (! fw.file.existsAsFile()) return "MELVILLE has no firmware for " + deviceTypeName (d->type);
        upload = std::make_unique<FirmwareUpload> (host, d->key, fw.file, fw.version);
        return {};
    }

    /** The update going (or last done) to this device, or nullptr. */
    const FirmwareUpload* updateFor (const juce::String& host) const
    {
        return upload != nullptr && upload->host == host ? upload.get() : nullptr;
    }

    //==========================================================================
    // the hardware's own settings (its SETTINGS window), by serial

    /** The listed device with this serial, or nullptr. */
    const Device* deviceWithSerial (const juce::String& serial) const
    {
        if (serial.isEmpty()) return nullptr;
        for (auto& d : settings.devices)
            if (d.serial == serial) return &d;
        return nullptr;
    }

    /** Ask the box what it has (the answer arrives as boxSettings()). */
    bool askBoxSettings (const juce::String& serial)
    {
        const auto* d = deviceWithSerial (serial);
        if (d == nullptr || socket == nullptr) return false;
        auto& sf = surfaceFor (d->host, d->type, d->replyPort);
        return sf.connected && sf.sender->send (juce::OSCMessage ("/melville/settings/get"));
    }

    /** What the box last said it has, or nullptr (not asked, or no answer yet). */
    const BoxNetwork* boxSettings (const juce::String& serial) const
    {
        const auto it = boxes.find (serial);
        return it == boxes.end() || ! it->second.reported ? nullptr : &it->second.net;
    }

    /** Send the box new settings (it has to be paired). Returns why not, or "" if they've gone. */
    juce::String sendBoxSettings (const juce::String& serial, const BoxNetwork& n)
    {
        const auto* d = deviceWithSerial (serial);
        if (d == nullptr) return "it isn't on the list";
        if (d->key.isEmpty()) return "pair it first (PAIR, then PLAY on the box)";
        if (const auto why = n.problem(); why.isNotEmpty()) return why;
        if (socket == nullptr) return "OSC is off";
        auto& sf = surfaceFor (d->host, d->type, d->replyPort);
        juce::OSCMessage m ("/melville/settings");
        m.addString (d->key);
        for (auto& v : n.toStrings()) m.addString (v);
        if (! sf.connected || ! sf.sender->send (m)) return "couldn't reach the box";
        auto& b = boxes[serial];
        b.state = boxSending;
        b.since = juce::jmax (1u, juce::Time::getMillisecondCounter());
        b.why.clear();
        return {};
    }

    /** Where a settings change has got to ("" when nothing's happening). */
    juce::String boxSettingsStatus (const juce::String& serial) const
    {
        const auto it = boxes.find (serial);
        if (it == boxes.end()) return {};
        const auto& b = it->second;
        const auto secs = (juce::Time::getMillisecondCounter() - b.since) / 1000u;
        switch (b.state)
        {
            case boxSending:  return secs < 5 ? "sending..." : "no answer from the box: is it on the network?";
            case boxKept:     return "done";
            case boxTrying:   return secs < 75 ? "the box is trying them: it keeps them if it can reach MELVILLE with them (up to 30 s)..."
                                               : "no word from the box since: if it can't find MELVILLE, hold its reset button 5 s to start over";
            case boxTriedOk:  return "kept: the box reaches MELVILLE with them";
            case boxReverted: return "the box couldn't reach MELVILLE with them, so it went back to what it had";
            case boxRefused:  return "refused: " + b.why;
            default:          return {};
        }
    }

    /** One line for the settings: off, listening where, and what's been heard. */
    juce::String getStatus() const
    {
        if (! settings.enabled) return "Off.";
        if (failed || port == 0) return "Port " + juce::String (settings.listenPort) + " is taken (by another program?): pick another.";
        juce::String s = "Listening on " + getAddress() + ". ";
        if (const auto more = lanAddresses(); more.size() > 1)
        {
            juce::StringArray rest (more);
            rest.remove (0);
            s << "(Also " << rest.joinIntoString (", ") << ".) ";
        }
        if (settings.devices.empty())
            s << "No devices listed, so MELVILLE answers whatever it hears. ";
        juce::StringArray list;
        for (auto& [host, c] : candidates)
            list.add (host + " (" + deviceTypeName (c.type) + ", " + ago (c.lastHeard) + ")");
        if (! list.isEmpty())
            s << (settings.devices.empty() ? "Heard: " : "Heard but not on the list: ") << list.joinIntoString (", ") << ".";
        else if (! settings.devices.empty())
            s << "Answering the listed devices on port " << juce::String (settings.replyPort) << ".";
        else
            s << "Nothing heard yet.";
        return s;
    }

private:
    //==========================================================================
    // receiving (its own thread; the work is done on the message thread)
    void run() override
    {
        juce::HeapBlock<char> buf (65536);
        while (! threadShouldExit())
        {
            if (socket->waitUntilReady (true, 200) <= 0) continue;
            juce::String from;
            int fromPort = 0;
            const int n = socket->read (buf.get(), 65536, false, from, fromPort);
            if (n <= 0) continue;
            std::vector<Msg> msgs;
            parse (buf.get(), buf.get() + n, msgs, 0);
            if (msgs.empty()) continue;
            juce::MessageManager::callAsync ([safe = juce::WeakReference<OscControl> (this), msgs, from]
            {
                if (auto* self = safe.get()) self->heard (from, msgs);
            });
        }
    }

    struct Msg { juce::String address; float value = 1.0f; bool hasValue = false; juce::StringArray strings; };

    static juce::uint32 be32 (const char* p) noexcept
    {
        auto u = (const juce::uint8*) p;
        return ((juce::uint32) u[0] << 24) | ((juce::uint32) u[1] << 16) | ((juce::uint32) u[2] << 8) | (juce::uint32) u[3];
    }

    static bool readString (const char*& p, const char* end, juce::String& out)
    {
        const char* start = p;
        while (p < end && *p != 0) ++p;
        if (p >= end) return false;
        out = juce::String::fromUTF8 (start, (int) (p - start));
        p = start + (((size_t) (p - start) + 4) & ~(size_t) 3);
        return p <= end;
    }

    /** An OSC packet: a message, or a bundle of them. */
    static void parse (const char* p, const char* end, std::vector<Msg>& out, int depth)
    {
        if (end - p < 4 || depth > 4) return;
        if (end - p >= 16 && std::memcmp (p, "#bundle", 8) == 0)
        {
            p += 16;                                   // ("#bundle" and the time tag)
            while (end - p >= 4)
            {
                const auto size = (int) be32 (p);
                p += 4;
                if (size < 0 || size > end - p) return;
                parse (p, p + size, out, depth + 1);
                p += size;
            }
            return;
        }
        Msg m;
        if (! readString (p, end, m.address) || ! m.address.startsWithChar ('/')) return;
        juce::String tags;
        if (p < end && *p == ',' && readString (p, end, tags))
        {
            for (int k = 1; k < tags.length(); ++k)
            {
                const auto t = tags[k];
                float v = 0.0f;
                bool num = true;
                if (t == 'f' || t == 'i')
                {
                    if (end - p < 4) break;
                    const auto u = be32 (p); p += 4;
                    if (t == 'i') v = (float) (juce::int32) u;
                    else { float f; std::memcpy (&f, &u, 4); v = f; }
                }
                else if (t == 'd' || t == 'h')
                {
                    if (end - p < 8) break;
                    const auto u = ((juce::uint64) be32 (p) << 32) | be32 (p + 4); p += 8;
                    if (t == 'h') v = (float) (juce::int64) u;
                    else { double d; std::memcpy (&d, &u, 8); v = (float) d; }
                }
                else if (t == 'T') v = 1.0f;
                else if (t == 'F') v = 0.0f;
                else if (t == 's') { juce::String s; if (! readString (p, end, s)) break; m.strings.add (s); num = false; }
                else break;
                if (num && ! m.hasValue) { m.value = v; m.hasValue = true; }
            }
        }
        out.push_back (m);
    }

    //==========================================================================
    // who sent it (message thread)

    /** The listed device at this address, or nullptr. */
    const Device* deviceAt (const juce::String& host) const
    {
        for (auto& d : settings.devices)
            if (d.host.equalsIgnoreCase (host)) return &d;
        return nullptr;
    }

    /** A packet from `from`: note who it was, and press what their type owns. With nothing listed
        MELVILLE answers anyone; with a list, anything not on it is noted but does nothing. */
    void heard (const juce::String& from, const std::vector<Msg>& msgs)
    {
        const auto now = juce::jmax (1u, juce::Time::getMillisecondCounter());
        if (deviceAt (from) == nullptr)              // (a listed box with a new address: follow it)
            for (auto& m : msgs)
                if (m.address == "/melville/hello" && m.strings.size() > 2) { followMove (from, m.strings[2].trim(), now); break; }
        const auto* dev = deviceAt (from);
        const bool listed = dev != nullptr;
        const bool openHouse = settings.devices.empty();       // nothing listed yet: anyone may play
        const int type = listed ? dev->type : typeEverything;

        // who it says it is (its firmware shows in the list), and a pairing answer to a question MELVILLE asked
        for (auto& m : msgs)
        {
            if (m.address == "/melville/hello")
            {
                auto& i = info[from];
                if (m.strings.size() > 2) i.serial = m.strings[2].trim();
                if (listed && dev->serial.isEmpty() && i.serial.isNotEmpty())    // (listed before it said its name)
                    for (auto& d : settings.devices)
                        if (d.host.equalsIgnoreCase (from)) { d.serial = i.serial; if (onSettingsChanged) onSettingsChanged (settings); }
                if (m.strings.size() > 3) i.firmware = m.strings[3].trim();
            }
            else if (listed && dev->serial.isNotEmpty() && m.address.startsWith ("/melville/settings/"))
            {
                auto& b = boxes[dev->serial];
                const auto what = m.strings.size() > 1 ? m.strings[1].trim() : juce::String();
                if (m.address == "/melville/settings/now")          b.reported = BoxNetwork::fromReport (m.strings, b.net) || b.reported;
                else if (m.address == "/melville/settings/done")    { b.state = what == "trying" ? boxTrying : boxKept; b.since = now; }
                else if (m.address == "/melville/settings/refused") { b.state = boxRefused; b.why = what; b.since = now; }
                else if (m.address == "/melville/settings/result")  { b.state = what == "kept" ? boxTriedOk : boxReverted; b.since = now; b.reported = false; }
            }
            else if (listed && (m.address == "/melville/paired" || m.address == "/melville/pair/declined"))
            {
                auto p = pairing.find (from);
                if (p == pairing.end() || p->second.state != pairAsking) continue;          // (not asked: ignored)
                if (m.address == "/melville/pair/declined") { p->second.state = pairDeclined; continue; }
                if (m.strings.size() < 2 || m.strings[1].trim().length() < 16) continue;
                for (auto& d : settings.devices)
                    if (d.host.equalsIgnoreCase (from))
                    {
                        d.serial = m.strings[0].trim();
                        d.key = m.strings[1].trim();
                    }
                p->second.state = pairDone;
                if (onSettingsChanged) onSettingsChanged (settings);
            }
        }

        if (listed || openHouse)
        {
            auto& sf = surfaceFor (from, type, listed ? dev->replyPort : 0);
            sf.lastHeard = now;
            sf.resend = true;                        // (and put every lamp right, the pressed one too)
        }
        if (! listed)
        {
            // not on the list: remember it so INTERFACE can offer to add it
            auto& c = candidates[from];
            c.lastHeard = now;
            for (auto& m : msgs)
                if (m.address == "/melville/hello")
                {
                    if (! m.strings.isEmpty())
                    {
                        const auto t = m.strings[0].trim().toLowerCase();
                        c.type = t.startsWith ("haw") ? typeHawthorne : t.startsWith ("tw") ? typeTwain
                               : t.startsWith ("met") ? typeMeters : typeEverything;
                        c.announced = true;
                    }
                    if (m.strings.size() > 1) c.name = m.strings[1].trim();
                    if (m.strings.size() > 2) c.serial = m.strings[2].trim();
                    if (m.strings.size() > 3) c.firmware = m.strings[3].trim();
                }
                else if (! c.announced && c.type == typeEverything)
                    c.type = typeOf (m.address);
        }
        if (! (listed || openHouse)) return;         // it may be heard, but it may not press anything
        for (auto& m : msgs)
            if (typeWants (type, m.address)) handle (m);
    }

    /** A hello from `from` with the serial of a listed box at another address: the router has given it a
        new one. Follow it - unless the old address is still talking (then it's another box claiming the
        name, and stays a stranger). */
    void followMove (const juce::String& from, const juce::String& serial, juce::uint32 now)
    {
        if (serial.isEmpty()) return;
        for (auto& d : settings.devices)
        {
            if (d.serial != serial || d.host.equalsIgnoreCase (from)) continue;
            const auto old = d.host;
            if (const auto it = surfaces.find (old); it != surfaces.end() && it->second.lastHeard != 0 && now - it->second.lastHeard < 4000u)
                return;
            d.host = from;
            surfaces.erase (old);
            auto rekey = [&] (auto& map) { if (auto it = map.find (old); it != map.end()) { map[from] = it->second; map.erase (old); } };
            rekey (info);
            rekey (pairing);
            candidates.erase (from);
            if (onSettingsChanged) onSettingsChanged (settings);
            return;
        }
    }

    //==========================================================================
    // doing it (message thread)
    static float levelDb (float gain) { return gain <= 0.0f ? -60.0f : juce::jlimit (-60.0f, 6.0f, juce::Decibels::gainToDecibels (gain)); }
    static float dbGain (float db)    { return db <= -59.9f ? 0.0f : juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, 6.0f, db)); }

    static void deck (int command, int arg = 0)
    {
        if (auto& d = melville::transport().deck) d (command, arg);
    }

    void handle (const Msg& m)
    {
        const auto& a = m.address;
        const bool press = ! m.hasValue || m.value > 0.5f;
        auto onPress = [press] (auto f) { if (press) f(); };

        // --- TWAIN
        static const std::map<juce::String, int> sources { { "/twain/source/mix", TwainNode::mix }, { "/twain/source/2track", TwainNode::twoTrack },
                                                           { "/twain/source/ext1", TwainNode::ext1 }, { "/twain/source/ext2", TwainNode::ext2 } };
        if (auto it = sources.find (a); it != sources.end()) { onPress ([&] { twain.source = it->second; }); return; }
        if (a.startsWith ("/twain/speakers/") && a.length() == 17)
        {
            const int k = juce::CharacterFunctions::toLowerCase (a.getLastCharacter()) - 'a';
            if (juce::isPositiveAndBelow (k, TwainNode::numSpeakers)) onPress ([&] { twain.speakers = k; });
            return;
        }
        if (a == "/twain/dim")  { onPress ([&] { twain.dim  = ! twain.dim.load(); });  return; }
        if (a == "/twain/mute") { onPress ([&] { twain.mute = ! twain.mute.load(); }); return; }
        if (a == "/twain/mono") { onPress ([&] { twain.mono = ! twain.mono.load(); }); return; }
        if (a == "/twain/meters/follow")    { onPress ([&] { twain.meterShows = TwainNode::meterFollow; }); return; }
        if (a == "/twain/meters/hawthorne") { onPress ([&] { twain.meterShows = TwainNode::meterHawthorne; }); return; }
        if (a == "/twain/meters/whitman")   { onPress ([&] { twain.meterShows = TwainNode::meterWhitman; }); return; }
        if (a == "/twain/meters/time")      { onPress ([&] { twain.meterShows = TwainNode::meterTime; }); return; }
        if (a == "/twain/meters/sidecar")   { onPress ([&] { twain.meterShows = TwainNode::meterSidecar; }); return; }
        if (a == "/twain/ref")  { onPress ([&] { twain.monitorLevel = 1.0f; });         return; }
        if (a == "/twain/level" && m.hasValue)
        {
            twain.monitorLevel = dbGain (-60.0f + 66.0f * juce::jlimit (0.0f, 1.0f, m.value));
            return;
        }
        if (a == "/twain/level/step" && m.hasValue && std::abs (m.value) > 0.0f)
        {
            twain.monitorLevel = dbGain (levelDb (twain.monitorLevel.load()) + 0.5f * m.value);
            return;
        }

        // --- the transport: MELVILLE's (/transport) and Hawthorne's (/hawthorne)
        const bool hw = a.startsWith ("/hawthorne/");
        if (hw || a.startsWith ("/transport/"))
        {
            const auto key = a.fromFirstOccurrenceOf ("/", false, false).fromFirstOccurrenceOf ("/", false, false);
            if (key == "play") { onPress ([] { melville::play(); });         return; }
            if (key == "stop") { onPress ([] { melville::stop(); });         return; }
            if (key == "rec")  { onPress ([] { melville::record(); });       return; }
            if (key == "rtz")  { onPress ([] { melville::returnToZero(); }); return; }
            if (key == "rew" || key == "ffw") { melville::wind (press ? (key == "rew" ? -1 : 1) : 0); return; }
        }
        if (! hw) return;
        const auto key = a.substring (11);           // (after "/hawthorne/")
        if (key == "reverse")      { onPress ([] { deck (deckReverse); });    return; }
        if (key == "mark")         { onPress ([] { deck (deckMark); });       return; }
        if (key == "marker/prev")  { onPress ([] { deck (deckPrevMarker); }); return; }
        if (key == "marker/next")  { onPress ([] { deck (deckNextMarker); }); return; }
        if (key == "in")           { onPress ([] { deck (deckSetIn); });      return; }
        if (key == "out")          { onPress ([] { deck (deckSetOut); });     return; }
        if (key == "goto/in")      { onPress ([] { deck (deckGotoIn); });     return; }
        if (key == "goto/out")     { onPress ([] { deck (deckGotoOut); });    return; }
        if (key == "loop")         { onPress ([] { deck (deckLoop); });       return; }
        if (key == "auto")         { onPress ([] { deck (deckAutoPunch); });  return; }
        if (key == "rehearse")     { onPress ([] { deck (deckRehearse); });   return; }
        if (key == "vari/up")      { onPress ([] { deck (deckSemitoneUp); });   return; }
        if (key == "vari/down")    { onPress ([] { deck (deckSemitoneDown); }); return; }
        if (key == "save")         { onPress ([] { deck (deckSave); });         return; }
        if (key == "end")          { onPress ([] { deck (deckGotoEnd); });      return; }
        if (key == "marker/delete"){ onPress ([] { deck (deckDeleteMarker); }); return; }
        if (key == "click")        { onPress ([this] { if (clock != nullptr) clock->clickOn = ! clock->clickOn.load(); }); return; }
        if (key == "store")        { onPress ([this] { storeArmed = ! storeArmed; }); return; }
        if (key.startsWith ("locate/") || key.startsWith ("store/"))
        {
            const int k = key.fromLastOccurrenceOf ("/", false, false).getIntValue() - 1;
            if (! juce::isPositiveAndBelow (k, 8)) return;
            onPress ([&]
            {
                const bool store = key.startsWith ("store/") || storeArmed;
                storeArmed = false;
                deck (store ? deckStoreLocate : deckLocate, k);
            });
            return;
        }
        // (/melville/sync and anything else: just the lamps)
    }

    //==========================================================================
    // answering (message thread)
    struct Surface
    {
        std::unique_ptr<juce::OSCSender> sender = std::make_unique<juce::OSCSender>();
        bool connected = false, resend = true;
        int type = typeEverything;
        juce::uint32 lastHeard = 0;                  // 0: listed, not heard from yet
        std::map<juce::String, juce::String> sent;
        int meterSource = -1, meterRev = -1, configRev = -1;   // a meter bridge: what it was last told
        juce::uint32 meterLayoutSent = 0;
        int pagesRev = -1;                           //   its page designs, and the markers
        juce::uint32 pagesSent = 0;
        juce::String markersSent;
    };

    //==========================================================================
    // the meter bridge: 30 times a second, the levels of what it shows (Hawthorne's tracks, or
    // WHITMAN's channels), and what they are when that changes (and every 2 s, for one just woken).
    //   /meters/levels  i source (0 Hawthorne, 1 WHITMAN), i recording, b one byte a meter:
    //                   0 silence, else 1 + (dBFS + 80) * 2.5  (-80 .. +21.6 dBFS, 0.4 dB steps)
    //   /meters/layout  i source (2: the time page), i mains (the last ones: master / main L R), s names (one a line),
    //                   s armed ("1"/"0" each), s colours ("rrggbb" or "" each, by commas), s title, i busy
    //   /meters/config  i rotate, i rate, i rows (0 by itself), i speed (0 peak, 1 VU), f hold s, i mains, i clock
    //                   (TWAIN's METER BRIDGE settings; on a change and every 2 s)
    //   /meters/time    s counter (hh:mm:ss.t), s bar.beat (or ""), i deck (0 stop, 1 play, 2 rec, 3 ffw, 4 rew, 5 reverse),
    //                   s marker, s reel (each update, when the time page or the top bar's clock wants it)
    //   /meters/page    i page (0 HAWTHORNE, 1 WHITMAN, 2 TIME), s its design: TWAIN's page designer's blocks
    //                   for this bridge, as JSON ("" the built-in page) (on a change and every 5 s)
    //   /meters/markers s the reel's markers (one a line), i the one the tape's in (on a change and every 2 s)
    //   /meters/scope   b TWAIN's monitor L R, a signed byte each (256 pairs), f their correlation
    //                   (each update, while the page showing has a scope on it)
    struct MeterTimer : juce::Timer
    {
        explicit MeterTimer (OscControl& o) : owner (o) {}
        void timerCallback() override { owner.sendMeters(); }
        OscControl& owner;
    };
    MeterTimer meterTimer { *this };
    juce::int64 lastTapePos = -1;

    static juce::uint8 meterCode (float peak) noexcept
    {
        if (! (peak > 1.0e-4f)) return 0;
        const float db = juce::Decibels::gainToDecibels (peak);
        return (juce::uint8) juce::jlimit (1, 255, 1 + juce::roundToInt ((db + 80.0f) * 2.5f));
    }

    void sendMeters()
    {
        bool any = false;
        for (auto& [host, sf] : surfaces) any = any || (sf.type == typeMeters && sf.connected);
        if (! any) return;
        // each part's levels, taken once for every bridge
        std::array<bridge::Layout, bridge::numSources> lay;
        std::array<juce::MemoryBlock, bridge::numSources> levels;
        for (int s = 0; s < bridge::numSources; ++s)
        {
            lay[(size_t) s] = bridge::layoutOf (s);
            const int n = juce::jmin ((int) bridge::maxChannels, lay[(size_t) s].names.size());
            levels[(size_t) s].setSize ((size_t) n);
            for (int c = 0; c < n; ++c) static_cast<juce::uint8*> (levels[(size_t) s].getData())[c] = meterCode (bridge::take (s, c));
        }
        // following: Hawthorne while anything's armed or it's recording (or WHITMAN has nothing), else WHITMAN
        const int follow = lay[bridge::hawthorne].busy || lay[bridge::whitman].names.isEmpty() ? (int) bridge::hawthorne : (int) bridge::whitman;
        const int recording = melville::transport().recording.load() ? 1 : 0;
        const auto now = juce::Time::getMillisecondCounter();
        auto& bs = twain.bridge;
        if (const int ms = 1000 / juce::jlimit (10, 60, bs.rate.load()); meterTimer.getTimerInterval() != ms) meterTimer.startTimer (ms);

        // the tape transport, for the time page and the top bar's clock
        auto& t = melville::transport();
        const auto pos = t.position.load();
        const bool rolling = melville::isRolling();
        const bool reversing = (t.deckLamps.load() & lampReversing) != 0;
        int deck = t.recording.load() ? 2 : rolling ? (reversing ? 5 : 1) : 0;
        if (! rolling && lastTapePos >= 0 && std::abs (pos - lastTapePos) > (juce::int64) (t.reelRate.load() * 0.02))
            deck = pos > lastTapePos ? 3 : 4;                    // (moving with the deck stopped: winding)
        lastTapePos = pos;
        const auto counter = clockText ((double) pos / juce::jmax (1.0, t.reelRate.load()), true);
        const auto barBeat = t.barBeatState.load() == 1 ? juce::String (t.bar.load()) + "." + juce::String (t.beat.load()) : juce::String();
        juce::String marker;
        {
            const juce::SpinLock::ScopedLockType sl (t.markerLock);
            marker = t.markerNow;
        }
        const auto reelTitle = lay[bridge::hawthorne].title;
        juce::String markerLines;
        int markerIndex = -1;
        {
            const juce::SpinLock::ScopedLockType sl (t.markerLock);
            markerLines = t.markerList.joinIntoString ("\n");
            markerIndex = t.markerIndex;
        }
        juce::MemoryBlock scopeBytes;
        float corr = 0.0f;
        bool scopeTaken = false;
        for (auto& [host, sf] : surfaces)
        {
            if (sf.type != typeMeters || ! sf.connected) continue;
            const int shows = twain.meterShows.load();          // (TWAIN's METER BRIDGE keys)
            const bool timePage = shows == TwainNode::meterTime;
            const int src = shows == TwainNode::meterHawthorne ? (int) bridge::hawthorne : shows == TwainNode::meterWhitman ? (int) bridge::whitman
                          : shows == TwainNode::meterSidecar ? (int) bridge::sidecar : follow;
            const int wire = src == bridge::sidecar ? 3 : src;          // (to the bridge: 2 is the TIME page, 3 the SIDECAR)
            const auto& l = lay[(size_t) src];
            const bool every2 = now - sf.meterLayoutSent > 2000u;
            if (sf.configRev != bs.rev.load() || every2)
            {
                sf.configRev = bs.rev.load();
                sf.sender->send ("/meters/config", juce::OSCArgument (bs.rotate.load()), juce::OSCArgument (bs.rate.load()), juce::OSCArgument (bs.rows.load()),
                                 juce::OSCArgument (bs.speed.load()), juce::OSCArgument (bs.hold.load()), juce::OSCArgument (bs.mains.load() ? 1 : 0),
                                 juce::OSCArgument (bs.clock.load() ? 1 : 0));
            }
            if (timePage)
            {
                if (sf.meterSource != 2 || every2)
                {
                    sf.meterSource = 2;
                    sf.meterRev = -1;
                    sf.meterLayoutSent = now;
                    sf.sender->send ("/meters/layout", juce::OSCArgument (2), juce::OSCArgument (0), juce::OSCArgument (juce::String()),
                                     juce::OSCArgument (juce::String()), juce::OSCArgument (juce::String()), juce::OSCArgument (reelTitle), juce::OSCArgument (0));
                }
            }
            else
            {
                if (sf.meterSource != src || sf.meterRev != l.rev || every2)
                {
                    sf.meterSource = src;
                    sf.meterRev = l.rev;
                    sf.meterLayoutSent = now;
                    sf.sender->send ("/meters/layout", juce::OSCArgument (wire), juce::OSCArgument (l.mains),
                                     juce::OSCArgument (l.names.joinIntoString ("\n")), juce::OSCArgument (l.armed),
                                     juce::OSCArgument (l.colours), juce::OSCArgument (l.title), juce::OSCArgument (l.busy ? 1 : 0));
                }
                sf.sender->send ("/meters/levels", juce::OSCArgument (wire), juce::OSCArgument (recording), juce::OSCArgument (levels[(size_t) src]));
            }
            if (timePage || bs.clock.load())
                sf.sender->send ("/meters/time", juce::OSCArgument (counter), juce::OSCArgument (barBeat), juce::OSCArgument (deck),
                                 juce::OSCArgument (marker), juce::OSCArgument (reelTitle));

            // its own page designs (by its serial), the markers, and the scope if a page shows one
            const auto pages = twain.pagesFor (serialOf (host));
            if (sf.pagesRev != twain.pagesRev.load() || now - sf.pagesSent > 5000u)
            {
                sf.pagesRev = twain.pagesRev.load();
                sf.pagesSent = now;
                for (int p : TwainNode::shownPages)
                    sf.sender->send ("/meters/page", juce::OSCArgument (TwainNode::wirePage (p)), juce::OSCArgument (pages[(size_t) p]));
            }
            const auto key = markerLines + "|" + juce::String (markerIndex);
            if (sf.markersSent != key || every2)
            {
                sf.markersSent = key;
                sf.sender->send ("/meters/markers", juce::OSCArgument (markerLines), juce::OSCArgument (markerIndex));
            }
            const auto& showing = pages[(size_t) (timePage ? TwainNode::pageTime : src == bridge::whitman ? TwainNode::pageWhitman
                                                  : src == bridge::sidecar ? TwainNode::pageSidecar : TwainNode::pageHawthorne)];
            if (showing.contains ("\"scope\""))
            {
                if (! scopeTaken)
                {
                    std::vector<std::pair<float, float>> pts;
                    twain.takeScope (pts, corr, 256);
                    scopeBytes.setSize (pts.size() * 2);
                    auto* d = static_cast<juce::int8*> (scopeBytes.getData());
                    for (size_t k = 0; k < pts.size(); ++k)
                    {
                        d[2 * k] = (juce::int8) juce::jlimit (-127, 127, juce::roundToInt (pts[k].first * 127.0f));
                        d[2 * k + 1] = (juce::int8) juce::jlimit (-127, 127, juce::roundToInt (pts[k].second * 127.0f));
                    }
                    scopeTaken = true;
                }
                sf.sender->send ("/meters/scope", juce::OSCArgument (scopeBytes), juce::OSCArgument (corr));
            }
        }
    }

    /** A bridge's serial (what its page designs are kept by), from the device list; its address if unknown. */
    juce::String serialOf (const juce::String& host) const
    {
        for (auto& d : settings.devices)
            if (d.host == host && d.serial.isNotEmpty()) return d.serial;
        return host;
    }

    Surface& surfaceFor (const juce::String& host, int type, int replyPort)
    {
        auto& sf = surfaces[host];
        if (sf.type != type) { sf.type = type; sf.sent.clear(); sf.resend = true; }
        if (! sf.connected) sf.connected = sf.sender->connect (host, replyPort > 0 ? replyPort : settings.replyPort);
        return sf;
    }

    struct Out { juce::String address; bool isText; float v; juce::String text; };

    static juce::String clockText (double secs, bool tenths)
    {
        const double s = juce::jmax (0.0, secs);
        const int whole = (int) std::floor (s);
        return tenths ? juce::String::formatted ("%02d:%02d:%02d.%d", whole / 3600, (whole / 60) % 60, whole % 60, (int) ((s - whole) * 10.0))
                      : juce::String::formatted ("%02d:%02d.%d", whole / 60, whole % 60, (int) ((s - whole) * 10.0));
    }

    /** Everything a surface shows, now. */
    std::vector<Out> state() const
    {
        std::vector<Out> o;
        auto lamp = [&o] (const juce::String& a, bool on) { o.push_back ({ a, false, on ? 1.0f : 0.0f, {} }); };
        auto text = [&o] (const juce::String& a, const juce::String& t) { o.push_back ({ a, true, 0.0f, t }); };

        // TWAIN
        const int src = twain.source.load(), spk = twain.speakers.load();
        lamp ("/twain/source/mix", src == TwainNode::mix);
        lamp ("/twain/source/2track", src == TwainNode::twoTrack);
        lamp ("/twain/source/ext1", src == TwainNode::ext1);
        lamp ("/twain/source/ext2", src == TwainNode::ext2);
        for (int k = 0; k < TwainNode::numSpeakers; ++k)
            lamp ("/twain/speakers/" + juce::String::charToString ((juce::juce_wchar) ('a' + k)), spk == k);
        lamp ("/twain/dim", twain.dim.load());
        lamp ("/twain/mute", twain.mute.load());
        lamp ("/twain/mono", twain.mono.load());
        lamp ("/twain/meters/follow", twain.meterShows.load() == TwainNode::meterFollow);
        lamp ("/twain/meters/hawthorne", twain.meterShows.load() == TwainNode::meterHawthorne);
        lamp ("/twain/meters/whitman", twain.meterShows.load() == TwainNode::meterWhitman);
        lamp ("/twain/meters/time", twain.meterShows.load() == TwainNode::meterTime);
        lamp ("/twain/meters/sidecar", twain.meterShows.load() == TwainNode::meterSidecar);
        const float db = levelDb (twain.monitorLevel.load());
        lamp ("/twain/ref", std::abs (db) < 0.25f);
        o.push_back ({ "/twain/level", false, (db + 60.0f) / 66.0f, {} });
        text ("/twain/level/text", twain.mute.load() ? juce::String ("MUTE") : db <= -59.9f ? juce::String ("-INF") : juce::String (db, 1) + " dB");
        const juce::String listening = twain.sourceName (src);
        text ("/twain/display/1", "LISTENING  " + listening + "   SPEAKERS " + juce::String::charToString ((juce::juce_wchar) ('A' + spk)));
        juce::StringArray flags;
        if (twain.dim.load())  flags.add ("DIM");
        if (twain.mute.load()) flags.add ("MUTE");
        if (twain.mono.load()) flags.add ("MONO");
        text ("/twain/display/2", flags.isEmpty() ? juce::String ("MELVILLE  TWAIN") : flags.joinIntoString ("  "));

        // the transport
        auto& t = melville::transport();
        const int lamps = t.deckLamps.load();
        const bool rolling = melville::isRolling(), recording = t.recording.load(), reversing = (lamps & lampReversing) != 0;
        const double rate = juce::jmax (1.0, t.reelRate.load());
        const auto counter = clockText ((double) t.position.load() / rate, true);
        for (auto* ns : { "/transport/", "/hawthorne/" })
        {
            const juce::String n (ns);
            lamp (n + "play", rolling && ! reversing);
            lamp (n + "rec", recording);
            lamp (n + "stop", ! rolling);
            text (n + "counter", counter);
        }
        lamp ("/hawthorne/reverse", reversing);
        lamp ("/hawthorne/loop", (lamps & lampLoop) != 0);
        lamp ("/hawthorne/auto", (lamps & lampAutoPunch) != 0);
        lamp ("/hawthorne/rehearse", (lamps & lampRehearse) != 0);
        const auto in = t.punchIn.load(), out = t.punchOut.load();
        lamp ("/hawthorne/in", in >= 0);
        lamp ("/hawthorne/out", out >= 0);
        text ("/hawthorne/in/text", in >= 0 ? clockText ((double) in / rate, false) : juce::String ("--:--"));
        text ("/hawthorne/out/text", out >= 0 ? clockText ((double) out / rate, false) : juce::String ("--:--"));
        const int stored = t.locatesStored.load();
        for (int k = 0; k < 8; ++k) lamp ("/hawthorne/locate/" + juce::String (k + 1), (stored >> k) & 1);
        lamp ("/hawthorne/store", storeArmed);
        lamp ("/hawthorne/click", clock != nullptr && clock->clickOn.load());
        juce::String now, next;
        {
            const juce::SpinLock::ScopedLockType sl (t.markerLock);
            now = t.markerNow; next = t.markerNext;
        }
        // bar . beat: straight from Hawthorne's counter; nothing with no reel on the deck or no tempo on it
        text ("/hawthorne/beat", t.barBeatState.load() == 1 ? juce::String (t.bar.load()) + "." + juce::String (t.beat.load())
                                                            : juce::String());
        // the deck's speed setting (varispeed)
        o.push_back ({ "/hawthorne/speed", false, (float) (std::round (t.speed.load() * 10000.0) / 10000.0), {} });
        text ("/hawthorne/marker/now", now.isEmpty() ? juce::String ("-") : now.toUpperCase());
        text ("/hawthorne/marker/next", next.isEmpty() ? juce::String ("-") : next.toUpperCase());
        return o;
    }

    void timerCallback() override
    {
        // a surface that has been quiet for an hour is gone
        const auto gone = juce::Time::getMillisecondCounter() - 60u * 60u * 1000u;
        for (auto it = candidates.begin(); it != candidates.end();)
            it = it->second.lastHeard < gone ? candidates.erase (it) : std::next (it);
        for (auto& [host, p] : pairing)              // (the box asks for 30 s; a minute and it's no)
            if (p.state == pairAsking && juce::Time::getMillisecondCounter() - p.since > 60000u) p.state = pairNoAnswer;
        if (surfaces.empty()) return;
        const bool everything = ++ticks % 30 == 0;   // (every two seconds: a surface that's just woken up)
        const auto now = state();
        const auto clock = juce::Time::getMillisecondCounter();
        for (auto it = surfaces.begin(); it != surfaces.end();)
        {
            auto& sf = it->second;
            if (sf.lastHeard != 0 && clock - sf.lastHeard > 60u * 60u * 1000u) { it = surfaces.erase (it); continue; }   // (an hour's silence: gone)
            if (sf.connected)
                for (auto& o : now)
                {
                    if (! typeWants (sf.type, o.address)) continue;
                    const auto v = o.isText ? o.text : juce::String (o.v, 4);
                    if (! (everything || sf.resend) && sf.sent[o.address] == v) continue;
                    sf.sent[o.address] = v;
                    if (o.isText) sf.sender->send (o.address, o.text); else sf.sender->send (o.address, o.v);
                }
            sf.resend = false;
            ++it;
        }
    }

    TwainNode& twain;
    std::unique_ptr<juce::DatagramSocket> socket;
    std::atomic<int> port { 0 };
    Settings settings;
    bool failed = false, storeArmed = false;
    int ticks = 0;
    std::map<juce::String, Surface> surfaces;
    std::map<juce::String, Candidate> candidates;

    struct Info { juce::String serial, firmware; };
    std::map<juce::String, Info> info;              // what each box said in its hello, by address
    enum PairState { pairNone, pairAsking, pairDone, pairDeclined, pairNoAnswer };
    struct Pairing { PairState state = pairNone; juce::uint32 since = 0; };
    std::map<juce::String, Pairing> pairing;        // by address
    std::unique_ptr<FirmwareUpload> upload;         // the one going (or last done)
    enum BoxState { boxNone, boxSending, boxKept, boxTrying, boxTriedOk, boxReverted, boxRefused };
    struct Box { BoxNetwork net; bool reported = false; BoxState state = boxNone; juce::uint32 since = 0; juce::String why; };
    std::map<juce::String, Box> boxes;              // by serial: what each box has, and a change going to it

    JUCE_DECLARE_WEAK_REFERENCEABLE (OscControl)
};

} // namespace melville
