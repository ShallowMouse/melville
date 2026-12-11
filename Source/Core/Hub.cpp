#include "Hub.h"
#include <algorithm>
#include "PartDevice.h"
#include "Bridges.h"
#include "NetworkNode.h"
#include "AsioNode.h"

namespace melville
{

namespace
{
    Hub* theHub = nullptr;
    juce::SpinLock structureLock;    // held by the audio thread for the whole block

    constexpr int interfaceChannels = 64;
}

Hub& Hub::get()
{
    jassert (theHub != nullptr);   // MELVILLE's Main.cpp makes the hub before any part
    return *theHub;
}

Hub* Hub::getIfExists() noexcept { return theHub; }

//==============================================================================
Hub::Hub()
{
    jassert (theHub == nullptr);
    theHub = this;

    auto iface = std::make_unique<InterfaceNode> (interfaceChannels, interfaceChannels);
    interfaceNode = iface.get();
    addNode (std::move (iface));

    // the parts, in the order they're shown
    // Hawthorne's inputs: one per tape track (what that track records), then LTC for chase
    auto hawthorneIns = names::numbered ("Track ", hawthorne::route::maxTracks);
    hawthorneIns.add ("LTC in");
    // (its tracks, master and LTC leave by Hawthorne Route; its own device output is just the click)
    addNode (std::make_unique<PartNode> ("hawthorne", "HAWTHORNE", hawthorneIns, juce::StringArray ("Click")));
    addNode (std::make_unique<PartNode> ("emerson", "EMERSON", names::routeFromHawthorne(), names::routeToHawthorne()));
    addNode (std::make_unique<PartNode> ("whitman", "WHITMAN", names::whitmanIns(), names::whitmanOuts()));
    addNode (std::make_unique<PartNode> ("thoreau", "FULLER", names::thoreauIns(), names::thoreauOuts()));
    addNode (std::make_unique<PartNode> ("alcott", "ALCOTT", juce::StringArray(), names::alcottOuts()));
    addNode (std::make_unique<PartNode> ("poe", "POE", juce::StringArray(), names::poeOuts()));
    // IRVING (PEQUOD Host): up to four at once, "pequod", "pequod2" ... (each its own patch panel)
    for (int n = 1; n <= maxIrvings; ++n)
        addNode (std::make_unique<PartNode> (irvingId (n), irvingTitle (n), names::numbered ("In ", 8), names::numbered ("Out ", 8)));

    // Hawthorne Link: audio from other PCs
    auto net = std::make_unique<NetworkNode>();
    network = net.get();
    addNode (std::move (net));

    // MELVILLE ASIO: another program (REAPER, Guitar Rig...) on the virtual ASIO driver
    auto asioNode = std::make_unique<AsioNode>();
    asioBridge = asioNode.get();
    addNode (std::move (asioNode));

    // the links the apps already speak, played from MELVILLE's end
    auto route = std::make_unique<RouteBridge>();
    route->open();
    addNode (std::move (route));
    auto link = std::make_unique<LinkBridge>();
    link->open();
    addNode (std::move (link));
    addNode (std::make_unique<ClockNode>());       // the click and LTC (MELVILLE's)
    addNode (std::make_unique<TwainNode>());       // the control room
    for (int n = 1; n <= numSidecars; ++n)
        addNode (std::make_unique<SidecarNode> (n));   // the sidecars: small second desks
    {
        // the MIDI patch bay: keyboards, FULLER's steps and the clock out; ALCOTT's slots and the MIDI outs in
        auto m = std::make_unique<MidiNode>();
        midi = m.get();
        midi->patchbay = &patchbay;
        addNode (std::move (m));
        auto* clock = &getClock();
        clock->midiClock = &midi->source (midi->clock());
        midi->getBpm = [clock] { if (clock->getState) { const auto s = clock->getState(); if (s.valid && s.bpm > 0.0) return s.bpm; } return 120.0; };
        patchbay.onOlderPatch = [this] { midiDefaults(); };
    }

    auto node = [this] (const char* id) -> Node*
    {
        for (auto& n : nodes) if (n->port.id == id) return n.get();
        return nullptr;
    };

    // the running order (see Hub.h)
    steps = {
        { Step::pull,    node ("midi") },       // the keyboards' MIDI, ready for everyone
        { Step::pull,    node ("interface") },
        { Step::pull,    node ("network") },
        { Step::pull,    node ("asio") },       // what the program on MELVILLE ASIO played
        { Step::process, node ("pequod") },
        { Step::process, node ("pequod2") },
        { Step::process, node ("pequod3") },
        { Step::process, node ("pequod4") },
        { Step::process, node ("poe") },         // (first of the players: its notes play ALCOTT in the same block)
        { Step::process, node ("thoreau") },
        { Step::process, node ("alcott") },     // (after FULLER: its steps play ALCOTT in the same block)
        { Step::process, node ("sidecar") },    // the sidecars: what's cabled in this block, mixed in time for the tape
        { Step::process, node ("sidecar2") },
        { Step::process, node ("hawthorne") },
        { Step::pull,    node ("clock") },      // click and LTC from the clock (the tape published this block)
        { Step::pull,    node ("route") },      // Hawthorne's tracks, this block
        { Step::process, node ("emerson") },
        { Step::pull,    node ("link") },       // EMERSON's tracks and returns, this block
        { Step::process, node ("whitman") },
        { Step::push,    node ("link") },       // the mix and sends back to EMERSON
        { Step::push,    node ("route") },      // EMERSON's tracks and mix back into Hawthorne
        { Step::process, node ("twain") },      // the control room: monitors and headphone feeds
        { Step::push,    node ("network") },    // MELVILLE Link out: what's cabled to LINK SEND, to the other PC
        { Step::push,    node ("asio") },       // its inputs, and the clock that runs it
        { Step::push,    node ("interface") },
        { Step::push,    node ("midi") },       // the MIDI outs (everything patched to them this block)
    };

    // the same, with FULLER and ALCOTT after Hawthorne's tracks come out (FULLER triggered from tape)
    {
        stepsLate.clear();
        std::vector<Step> players;
        for (auto& s : steps)
            if (s.node != nullptr && (s.node->port.id == "thoreau" || s.node->port.id == "alcott")) players.push_back (s);
            else stepsLate.push_back (s);
        auto at = std::find_if (stepsLate.begin(), stepsLate.end(), [] (const Step& s) { return s.kind == Step::pull && s.node != nullptr && s.node->port.id == "route"; });
        if (at != stepsLate.end()) stepsLate.insert (at + 1, players.begin(), players.end());
        else stepsLate = steps;
    }

    findPart ("emerson")->deviceName = "Hawthorne Route (MELVILLE)";
    findPart ("whitman")->deviceName = "Hawthorne Route via EMERSON (MELVILLE)";

    updateVisibleTracks (hawthorne::route::defaultTracks);
    defaultPatch();
    // the normals behind the bay: the studio's, the same for every session (saved as they change)
    if (auto xml = juce::XmlDocument::parse (normalsFile()); xml != nullptr && xml->hasTagName ("BEHIND"))
        patchbay.normalsFromXml (*xml);
    patchbay.onNormalsChanged = [this]
    {
        auto f = normalsFile();
        f.getParentDirectory().createDirectory();
        patchbay.normalsToXml()->writeTo (f);
    };
    prepare (sampleRate, blockSize, 0, 0);
    startTimerHz (10);
}

Hub::~Hub()
{
    stopTimer();
    if (fakeDriver != nullptr) fakeDriver->stopThread (2000);
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
    for (auto& n : nodes) n->release();
    if (theHub == this) theHub = nullptr;
}

void Hub::addNode (std::unique_ptr<Node> n)
{
    n->portIndex = patchbay.addPort (n->port);
    nodes.push_back (std::move (n));
}

PartNode* Hub::findPart (const juce::String& id) const
{
    for (auto& n : nodes)
        if (auto* p = dynamic_cast<PartNode*> (n.get()))
            if (p->port.id == id) return p;
    return nullptr;
}

juce::String Hub::irvingId (int n)    { return n <= 1 ? juce::String ("pequod") : "pequod" + juce::String (n); }
juce::String Hub::irvingTitle (int n) { return n <= 1 ? juce::String ("IRVING") : "IRVING " + juce::String (n); }

void Hub::releasePart (const juce::String& id)
{
    if (auto* p = findPart (id)) p->manager = nullptr;
}

bool Hub::isPartConnected (const juce::String& id) const
{
    auto* p = findPart (id);
    return p != nullptr && p->device.load() != nullptr && p->device.load()->isPlaying();
}

//==============================================================================
juce::File Hub::usualWiringFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("MELVILLE").getChildFile ("studio-wiring.xml");
}

/** (MELVILLE's normals from before, kept with MAKE NORMALS: read as your usual wiring.) */
static juce::File oldNormalsFile()
{
    return Hub::usualWiringFile().getSiblingFile ("studio-normals.xml");
}

bool Hub::hasUsualWiring()
{
    return usualWiringFile().existsAsFile() || oldNormalsFile().existsAsFile();
}

void Hub::saveUsualWiring (Patchbay::Scope sc)
{
    auto f = usualWiringFile();
    f.getParentDirectory().createDirectory();
    auto xml = patchbay.wiringToXml();
    if (sc != Patchbay::Scope::all)
    {
        // keep the other side of what was saved before (audio and MIDI are saved apart)
        xml = patchbay.toXml (sc);
        xml->setTagName ("WIRING");
        const auto before = f.existsAsFile() ? juce::XmlDocument::parse (f) : nullptr;
        if (before != nullptr && before->hasTagName ("WIRING"))
            for (auto* e : before->getChildWithTagNameIterator ("CORD"))
                if (Patchbay::isMidiCord (*e) != (sc == Patchbay::Scope::midi))
                    xml->addChildElement (new juce::XmlElement (*e));
        xml->removeAttribute ("scope");
    }
    xml->writeTo (f);
    oldNormalsFile().deleteFile();
}

juce::File Hub::normalsFile()
{
    return usualWiringFile().getSiblingFile ("patchbay-behind.xml");
}

void Hub::forgetUsualWiring()
{
    usualWiringFile().deleteFile();
    oldNormalsFile().deleteFile();
}

void Hub::defaultPatch (bool factory, Patchbay::Scope sc)
{
    if (sc != Patchbay::Scope::all)
    {
        // one side only: the usual wiring, then the other side's cables put back as they were
        const auto other = sc == Patchbay::Scope::midi ? Patchbay::Scope::audio : Patchbay::Scope::midi;
        const auto keep = patchbay.toXml (other);
        defaultPatch (factory, Patchbay::Scope::all);
        patchbay.fromXml (*keep, other);
        return;
    }
    if (! factory)
        for (auto f : { usualWiringFile(), oldNormalsFile() })
            if (auto xml = juce::XmlDocument::parse (f); xml != nullptr && (xml->hasTagName ("WIRING") || xml->hasTagName ("NORMALS")))
            {
                patchbay.wiringFromXml (*xml);
                return;
            }
    wireDefaultCables();
}

void Hub::wireDefaultCables()
{
    // the usual wiring: cables, all of them on the bay where you can see and pull them
    auto& pb = patchbay;
    pb.clearAll();
    // the interface's inputs onto the first tracks; Hawthorne's master (and click) to the monitors
    pb.connectInOrder ("interface", 0, "hawthorne", 0, hawthorne::route::defaultTracks);
    // the control room (TWAIN): Hawthorne's master (the 2-track), the desk's mix and the click in;
    // speakers A on outputs 1-2, the first headphone feed on 3-4
    pb.connect (pb.findSource ("route", "Hawthorne master L"), pb.findDest ("twain", "2-track L"));
    pb.connect (pb.findSource ("route", "Hawthorne master R"), pb.findDest ("twain", "2-track R"));
    pb.connect (pb.findSource ("emerson", "To Hawthorne master L"), pb.findDest ("twain", "Mix L"));
    pb.connect (pb.findSource ("emerson", "To Hawthorne master R"), pb.findDest ("twain", "Mix R"));
    pb.connect (pb.findSource ("clock", "Click"), pb.findDest ("twain", "Click"));
    pb.connect (pb.findSource ("twain", "Speakers A L"), pb.findDest ("interface", "Out 1"));
    pb.connect (pb.findSource ("twain", "Speakers A R"), pb.findDest ("interface", "Out 2"));
    pb.connect (pb.findSource ("twain", "Phones 1 L"), pb.findDest ("interface", "Out 3"));
    pb.connect (pb.findSource ("twain", "Phones 1 R"), pb.findDest ("interface", "Out 4"));
    // Hawthorne -> EMERSON -> WHITMAN -> EMERSON -> Hawthorne, as Route and the Link do now
    for (int t = 0; t < hawthorne::route::maxTracks; ++t)       // the tape tracks into EMERSON
        pb.connect (pb.findSource ("route", "Hawthorne track " + juce::String (t + 1)),
                    pb.findDest ("emerson", "Hawthorne track " + juce::String (t + 1)));
    // (EMERSON's processed tracks leave by the Link; only its mix chain goes back to Hawthorne here)
    for (auto side : { "L", "R" })
        pb.connect (pb.findSource ("emerson", juce::String ("To Hawthorne master ") + side),
                    pb.findDest ("route", juce::String ("To Hawthorne master ") + side));
    pb.connectByName ("link", "whitman");
    pb.connectByName ("whitman", "link");
    // (FULLER and IRVING: cable them onto whichever tracks should record them)
    // the guitar: interface input 1 into IRVING
    pb.connectInOrder ("interface", 0, "pequod", 0, 1);
    midiDefaults();
}

void Hub::midiDefaults()
{
    if (midi == nullptr) return;
    for (int k = 1; k <= MidiNode::numAlcottSlots; ++k)
        patchbay.connect (patchbay.findSource ("midi", "Keyboards"), patchbay.findDest ("midi", "ALCOTT slot " + juce::String (k)));
    patchbay.connect (patchbay.findSource ("midi", "POE 1"), patchbay.findDest ("midi", "ALCOTT slot 1"));   // (POE's first sequencer plays slot 1 until it's re-cabled)
}

//==============================================================================
namespace
{
    /** (Profiling with no interface.) */
    struct StandInDevice : juce::AudioIODevice
    {
        StandInDevice (double r, int b, int ch) : juce::AudioIODevice ("Stand-in", "Profile"), rate (r), block (b), chans (ch) {}
        juce::StringArray getOutputChannelNames() override { juce::StringArray s; for (int i = 0; i < chans; ++i) s.add (juce::String (i + 1)); return s; }
        juce::StringArray getInputChannelNames() override  { return getOutputChannelNames(); }
        juce::Array<double> getAvailableSampleRates() override { return { rate }; }
        juce::Array<int> getAvailableBufferSizes() override { return { block }; }
        int getDefaultBufferSize() override { return block; }
        juce::String open (const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
        void close() override {}
        bool isOpen() override { return true; }
        void start (juce::AudioIODeviceCallback*) override {}
        void stop() override {}
        bool isPlaying() override { return true; }
        juce::String getLastError() override { return {}; }
        int getCurrentBufferSizeSamples() override { return block; }
        double getCurrentSampleRate() override { return rate; }
        int getCurrentBitDepth() override { return 24; }
        juce::BigInteger getActiveOutputChannels() const override { juce::BigInteger b; b.setRange (0, chans, true); return b; }
        juce::BigInteger getActiveInputChannels() const override  { return getActiveOutputChannels(); }
        int getOutputLatencyInSamples() override { return 0; }
        int getInputLatencyInSamples() override { return 0; }
        double rate; int block, chans;
    };
}

void Hub::initialiseAudio (const juce::XmlElement* savedState)
{
    deviceManager.initialise (interfaceChannels, interfaceChannels, savedState, true);
    deviceManager.addAudioCallback (this);

    // (MELVILLE_PROFILE with no interface here: a stand-in one, at MELVILLE_PROFILE_BLOCK samples,
    //  MELVILLE_PROFILE_INPUTS of them carrying noise, called in real time)
    if (profiling && deviceManager.getCurrentAudioDevice() == nullptr)
    {
        const int block = juce::jmax (16, juce::SystemStats::getEnvironmentVariable ("MELVILLE_PROFILE_BLOCK", "128").getIntValue());
        const int chans = juce::jlimit (2, 128, juce::SystemStats::getEnvironmentVariable ("MELVILLE_PROFILE_INPUTS", "16").getIntValue());
        fakeDevice = std::make_unique<StandInDevice> (48000.0, block, chans);
        audioDeviceAboutToStart (fakeDevice.get());
        struct Driver : juce::Thread
        {
            Driver (Hub& h, int b, int c) : juce::Thread ("MELVILLE stand-in interface"), hub (h), block (b), chans (c) {}
            void run() override
            {
                juce::AudioBuffer<float> in (chans, block), out (chans, block);
                juce::Random rnd (5);
                const double period = (double) block / 48000.0;
                double next = juce::Time::getMillisecondCounterHiRes() * 0.001;
                while (! threadShouldExit())
                {
                    for (int c = 0; c < chans; ++c)
                        for (int i = 0; i < block; ++i) in.setSample (c, i, 0.1f * (rnd.nextFloat() * 2.0f - 1.0f));
                    out.clear();
                    hub.audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), chans, out.getArrayOfWritePointers(), chans, block, {});
                    next += period;
                    const double wait = next - juce::Time::getMillisecondCounterHiRes() * 0.001;
                    if (wait > 0.0005) juce::Thread::sleep ((int) (wait * 1000.0));
                    else if (wait < -0.5) next = juce::Time::getMillisecondCounterHiRes() * 0.001;
                }
            }
            Hub& hub; int block, chans;
        };
        fakeDriver = std::make_unique<Driver> (*this, block, chans);
        fakeDriver->startRealtimeThread (juce::Thread::RealtimeOptions().withPeriodMs ((double) block / 48.0));
    }
}

void Hub::prepare (double rate, int block, int numIn, int numOut)
{
    sampleRate = rate > 0 ? rate : 48000.0;
    blockSize = juce::jmax (16, block);
    sourcePool.setSize (juce::jmax (1, patchbay.getNumSources()), blockSize, false, true, false);
    sourcePool.clear();
    int maxDests = 1;
    for (auto& n : nodes) maxDests = juce::jmax (maxDests, n->port.dests.size());
    destScratch.setSize (maxDests, blockSize, false, true, false);
    destPtrs.resize ((size_t) maxDests);
    for (int c = 0; c < maxDests; ++c) destPtrs[(size_t) c] = destScratch.getWritePointer (c);
    sourcePtrs.resize ((size_t) sourcePool.getNumChannels());
    for (int c = 0; c < sourcePool.getNumChannels(); ++c) sourcePtrs[(size_t) c] = sourcePool.getWritePointer (c);
    juce::ignoreUnused (numIn, numOut);
    for (auto& n : nodes) n->prepare (sampleRate, blockSize);
}

void Hub::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    {
        const juce::SpinLock::ScopedLockType sl (structureLock);
        prepare (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples(),
                 device->getActiveInputChannels().countNumberOfSetBits(), device->getActiveOutputChannels().countNumberOfSetBits());
        running = true;
    }
    if (auto* m = getMidi()) m->outLatency = device->getOutputLatencyInSamples();     // (MIDI to hardware, on time)
    // every part restarts at the interface's rate and block
    for (auto& n : nodes)
        if (auto* p = dynamic_cast<PartNode*> (n.get()))
            if (auto* d = p->device.load()) d->interfaceRestarted();
}

void Hub::audioDeviceStopped()
{
    running = false;
    for (auto& n : nodes)
        if (auto* p = dynamic_cast<PartNode*> (n.get()))
            if (auto* d = p->device.load()) d->interfaceStopped();
}

//==============================================================================
void Hub::gather (const Matrix& m, int firstDest, int numDests, float* const* into, int n) noexcept
{
    for (int d = 0; d < numDests; ++d)
    {
        float* dst = into[d];
        const auto& cords = m.into[(size_t) (firstDest + d)];
        if (cords.empty()) { juce::FloatVectorOperations::clear (dst, n); continue; }
        bool first = true;
        for (auto& c : cords)
        {
            const float* src = sourcePtrs[(size_t) c.source];
            if (first)
            {
                if (c.gain == 1.0f) juce::FloatVectorOperations::copy (dst, src, n);
                else juce::FloatVectorOperations::copyWithMultiply (dst, src, c.gain, n);
                first = false;
            }
            else if (c.gain == 1.0f) juce::FloatVectorOperations::add (dst, src, n);
            else juce::FloatVectorOperations::addWithMultiply (dst, src, c.gain, n);
        }
    }
}

void Hub::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                            int n, const juce::AudioIODeviceCallbackContext&)
{
    const juce::SpinLock::ScopedTryLockType sl (structureLock);
    const auto* m = patchbay.getMatrix();
    if (! sl.isLocked() || m == nullptr || n > blockSize)
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        return;
    }

    const auto t0 = juce::Time::getHighResolutionTicks();
    if (onBlockStart) onBlockStart (blockFrame.load (std::memory_order_relaxed), n, sampleRate);
    auto* iface = static_cast<InterfaceNode*> (interfaceNode);
    iface->in = in;   iface->numIn = numIn;
    iface->out = out; iface->numOut = numOut;

    const auto& order = fullerLate.load (std::memory_order_relaxed) ? stepsLate : steps;
    for (size_t si = 0; si < order.size(); ++si)
    {
        const auto& s = order[si];
        const auto ts = profiling ? juce::Time::getHighResolutionTicks() : 0;
        auto& p = s.node->port;
        const auto& pp = patchbay.getPorts()[(size_t) s.node->portIndex];
        float* const* sources = sourcePtrs.data() + pp.firstSource;
        switch (s.kind)
        {
            case Step::pull:
                s.node->pull (sources, n);
                break;
            case Step::push:
                gather (*m, pp.firstDest, p.dests.size(), destPtrs.data(), n);
                s.node->push (destPtrs.data(), n);
                break;
            case Step::process:
                gather (*m, pp.firstDest, p.dests.size(), destPtrs.data(), n);
                s.node->process (destPtrs.data(), sources, n);
                break;
        }
        if (profiling && si < stepSeconds.size())
            stepSeconds[si].store (stepSeconds[si].load (std::memory_order_relaxed)
                                   + juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - ts), std::memory_order_relaxed);
    }
    if (profiling) { profiledBlocks.fetch_add (1); profiledSamples.fetch_add (n); }

    if (latencyTest.state.load (std::memory_order_relaxed) == LatencyTest::running)
        runLatencyTest (in, numIn, out, numOut, n);

    patchbay.audioBlockDone();
    blockFrame.fetch_add (n, std::memory_order_relaxed);
    const double took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
    load.store ((float) (took * sampleRate / juce::jmax (1, n)), std::memory_order_relaxed);
}

//==============================================================================
void Hub::startLatencyTest (int outChannel, int inChannel)
{
    if (latencyTest.state.load() == LatencyTest::running) return;
    auto* d = deviceManager.getCurrentAudioDevice();
    latencyTest.reported = d != nullptr ? d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() : 0;
    latencyTest.outChannel = outChannel;
    latencyTest.inChannel = inChannel;
    latencyTest.ping = latencyTest.waited = latencyTest.gap = 0;
    latencyTest.state = LatencyTest::running;      // (the audio thread picks it up)
}

void Hub::runLatencyTest (const float* const* in, int numIn, float* const* out, int numOut, int n)
{
    auto& t = latencyTest;
    constexpr int pings = 5;
    const int oc = t.outChannel.load(), ic = t.inChannel.load();
    const int timeout = (int) sampleRate, spacing = (int) (sampleRate * 0.15);
    if (oc >= numOut || ic >= numIn || out[oc] == nullptr || in[ic] == nullptr) { t.state = LatencyTest::failed; return; }

    float* o = out[oc];
    juce::FloatVectorOperations::clear (o, n);        // only the test on that output while it runs
    const float* x = in[ic];

    for (int i = 0; i < n; ++i)
    {
        if (t.gap > 0) { --t.gap; continue; }          // quiet between pings
        if (t.waited == 0) o[i] = 0.9f;                // the click
        else if (std::abs (x[i]) > 0.25f)              // ... back
        {
            t.results[t.ping] = t.waited;
            t.waited = 0;
            t.gap = spacing;
            if (++t.ping == pings)
            {
                std::sort (t.results, t.results + pings);
                t.roundTrip = t.results[pings / 2];
                t.state = LatencyTest::done;
                return;
            }
            continue;
        }
        if (++t.waited > timeout) { t.state = LatencyTest::failed; return; }
    }
}

//==============================================================================
void Hub::partDeviceOpened (PartDevice& d)
{
    const juce::SpinLock::ScopedLockType sl (structureLock);
    d.getPart().device.store (&d, std::memory_order_release);
}

void Hub::partDeviceClosed (PartDevice& d)
{
    const juce::SpinLock::ScopedLockType sl (structureLock);
    auto& part = d.getPart();
    PartDevice* expected = &d;
    part.device.compare_exchange_strong (expected, nullptr);
}

//==============================================================================
void Hub::updateVisibleTracks (int numTracks)
{
    visibleTracks = numTracks;
    constexpr int maxT = hawthorne::route::maxTracks;
    if (auto* e = findPart ("emerson"))
    {
        e->visibleIns.clear();
        e->visibleOuts.clear();
        for (int t = 0; t < numTracks; ++t) { e->visibleIns.push_back (t); e->visibleOuts.push_back (t); }
        // (just the tracks in: EMERSON doesn't use Hawthorne's master or LTC)
        e->visibleOuts.insert (e->visibleOuts.end(), { maxT, maxT + 1 });          // to master L / R
    }
    if (auto* w = findPart ("whitman"))
    {
        w->visibleIns.clear();
        for (int t = 0; t < numTracks; ++t) w->visibleIns.push_back (t);
        w->visibleIns.insert (w->visibleIns.end(), { maxT, maxT + 1, maxT + 2, maxT + 3 });   // returns A / B
        for (int t = 0; t < numTracks; ++t) w->visibleIns.push_back (maxT + 4 + t);              // insert returns
        w->visibleOuts = { 0, 1, 2, 3, 4, 5 };                                                   // the mix, sends A / B
        for (int t = 0; t < numTracks; ++t) w->visibleOuts.push_back (6 + t);                    // insert sends
    }
}

void Hub::reopenPart (PartNode& p)
{
    auto* mgr = p.manager;
    if (mgr == nullptr || mgr->getCurrentAudioDevice() == nullptr) return;
    auto setup = mgr->getAudioDeviceSetup();
    mgr->closeAudioDevice();
    setup.useDefaultInputChannels = setup.useDefaultOutputChannels = false;
    setup.inputChannels.clear();
    setup.outputChannels.clear();
    setup.inputChannels.setRange (0, (int) p.visibleIns.size(), true);
    setup.outputChannels.setRange (0, (int) p.visibleOuts.size(), true);
    mgr->setAudioDeviceSetup (setup, true);
}

int Hub::madeAt (const std::vector<Step>& order, const juce::String& portId)
{
    for (int i = 0; i < (int) order.size(); ++i)
        if (order[(size_t) i].node != nullptr && order[(size_t) i].node->port.id == portId && order[(size_t) i].kind != Step::push)
            return i;
    return -1;
}

int Hub::usedAt (const std::vector<Step>& order, const juce::String& portId)
{
    for (int i = 0; i < (int) order.size(); ++i)
        if (order[(size_t) i].node != nullptr && order[(size_t) i].node->port.id == portId && order[(size_t) i].kind != Step::pull)
            return i;
    return -1;
}

void Hub::updateFullerOrder()
{
    // anything cabled into FULLER's inputs that's made after FULLER (in the usual order)?
    const auto* m = patchbay.getMatrix();
    const auto* fuller = patchbay.findPort ("thoreau");
    if (m == nullptr || fuller == nullptr) return;
    const int used = usedAt (steps, "thoreau");
    bool late = false;
    for (int d = 0; d < fuller->dests.size() && ! late; ++d)
        for (auto& c : m->into[(size_t) (fuller->firstDest + d)])
            for (auto& p : patchbay.getPorts())
                if (c.source >= p.firstSource && c.source < p.firstSource + p.sources.size() && madeAt (steps, p.id) > used)
                    late = true;
    fullerLate = late;
}

int Hub::inputLateness (const juce::String& partId, int deviceChannel) const
{
    const auto* part = findPart (partId);
    const auto* port = patchbay.findPort (partId);
    const auto* m = patchbay.getMatrix();
    if (part == nullptr || port == nullptr || m == nullptr || ! juce::isPositiveAndBelow (deviceChannel, (int) part->visibleIns.size())) return 0;
    const auto& order = fullerLate.load() ? stepsLate : steps;
    const int used = usedAt (order, partId);
    const int dest = port->firstDest + part->visibleIns[(size_t) deviceChannel];
    if (! juce::isPositiveAndBelow (dest, (int) m->into.size())) return 0;
    for (auto& c : m->into[(size_t) dest])
        for (auto& p : patchbay.getPorts())
            if (c.source >= p.firstSource && c.source < p.firstSource + p.sources.size() && madeAt (order, p.id) > used)
                return blockSize;
    return 0;
}

void Hub::timerCallback()
{
    patchbay.collectGarbage (running.load());
    updateFullerOrder();
    if (profiling && juce::Time::getMillisecondCounterHiRes() - lastProfilePrint > 5000.0)
    {
        lastProfilePrint = juce::Time::getMillisecondCounterHiRes();
        const auto blocks = profiledBlocks.exchange (0);
        const auto samples = profiledSamples.exchange (0);
        if (blocks > 0)
        {
            const double audioSeconds = (double) samples / juce::jmax (1.0, sampleRate);
            std::printf ("MELVILLE profile: %lld blocks of %d at %.0f Hz\n", (long long) blocks, blockSize, sampleRate);
            const auto& order = fullerLate.load() ? stepsLate : steps;
            double total = 0.0;
            for (size_t i = 0; i < order.size() && i < stepSeconds.size(); ++i)
            {
                const double t = stepSeconds[i].exchange (0.0);
                total += t;
                const char* kind = order[i].kind == Step::pull ? "pull" : order[i].kind == Step::push ? "push" : "process";
                std::printf ("  %-10s %-8s %8.1f us/block  %5.1f %% of real time\n", order[i].node->port.id.toRawUTF8(), kind,
                             t * 1.0e6 / (double) blocks, 100.0 * t / audioSeconds);
            }
            std::printf ("  TOTAL               %8.1f us/block  %5.1f %% of real time\n", total * 1.0e6 / (double) blocks, 100.0 * total / audioSeconds);
            std::fflush (stdout);
        }
    }
    if (midi != nullptr) midi->openWhatsCabled();       // (MIDI devices open while something's cabled to them)

    // EMERSON and WHITMAN show the reel's tracks, like Hawthorne Route
    for (auto& n : nodes)
        if (auto* r = dynamic_cast<RouteBridge*> (n.get()))
        {
            static const int forced = juce::SystemStats::getEnvironmentVariable ("MELVILLE_TEST_TRACKS", "0").getIntValue();   // (tests)
            const int t = forced > 0 ? forced : r->getNumTracks();
            const int want = t > 0 ? t : hawthorne::route::defaultTracks;
            if (want != visibleTracks)
            {
                updateVisibleTracks (want);
                if (auto* e = findPart ("emerson")) reopenPart (*e);
                if (auto* w = findPart ("whitman")) reopenPart (*w);
            }
        }
}

} // namespace melville
