#pragma once

// MELVILLE's hub: the one program that owns the audio interface. Every part (Hawthorne,
// EMERSON, WHITMAN, FULLER, PEQUOD Host) runs inside MELVILLE and opens a "MELVILLE"
// audio device (PartDevice) instead of the interface, Hawthorne Route or the EMERSON Link.
// The hub's interface callback runs every part's callback in turn, in one block, with
// the patchbay moving audio between them. Everything runs off the interface's clock.
//
// Order in a block (Hub::buildSteps):
//
//   interface in, network in -> PEQUOD Host -> POE -> FULLER -> ALCOTT -> Hawthorne
//     -> Route bridge (Hawthorne's tracks out)  -> EMERSON -> Route bridge (back into Hawthorne)
//     -> Link bridge (EMERSON to the desk)      -> WHITMAN -> Link bridge (the mix and sends back)
//     -> interface out
//
// A destination fed by a part that runs LATER in the block hears that part's previous
// block (a one-block delay). Patched the default way, that only happens on the way back
// into Hawthorne, which Hawthorne Route already allows for.
//
// FULLER triggered from the tape (a Hawthorne track cabled into its TRIGGER IN): FULLER and
// ALCOTT then run after Hawthorne's tracks come out, so the drums land on the hits in the same
// block. What they send back into Hawthorne is then a block late; Hawthorne records it a block
// earlier (inputLateness), so a printed drum still lines up.

#include <juce_audio_devices/juce_audio_devices.h>
#include "ClockNode.h"
#include "TwainNode.h"
#include "SidecarNode.h"
#include "MidiNode.h"
#include "Patchbay.h"
#include "Node.h"

namespace melville
{

class PartDevice;
class NetworkNode;
class AsioNode;
class RouteBridge;
class LinkBridge;

class Hub : private juce::AudioIODeviceCallback,
            private juce::Timer
{
public:
    Hub();
    ~Hub() override;

    /** The one hub of this program. */
    static Hub& get();
    static Hub* getIfExists() noexcept;

    //--------------------------------------------------------------------------
    /** The real audio interface. */
    juce::AudioDeviceManager deviceManager;
    void initialiseAudio (const juce::XmlElement* savedState);

    Patchbay& getPatchbay() noexcept { return patchbay; }
    /** Pull every cable and put the usual wiring back, as cables: your own (saved with SAVE AS
        USUAL) if there is one, else MELVILLE's (factory). */
    void defaultPatch (bool factory = false, Patchbay::Scope = Patchbay::Scope::all);
    /** Your usual wiring: what DEFAULT (and a new studio, if you ask for it) puts back. With a
        scope, only that side (audio or MIDI) is kept; the file's other side stays as it was. */
    void saveUsualWiring (Patchbay::Scope = Patchbay::Scope::all);
    /** The normals behind the bay: one file for every session. */
    static juce::File normalsFile();
    void forgetUsualWiring();
    static bool hasUsualWiring();
    static juce::File usualWiringFile();
    /** MELVILLE's own usual wiring, as cables. */
    void wireDefaultCables();

    /** A part, by id ("hawthorne", "emerson", "whitman", "thoreau", "pequod"). */
    PartNode* findPart (const juce::String& id) const;
    /** Hawthorne Link (the NETWORK panel). */
    NetworkNode& getNetwork() const noexcept { return *network; }
    AsioNode& getAsio() const noexcept { return *asioBridge; }
    const std::vector<std::unique_ptr<Node>>& getNodes() const noexcept { return nodes; }

    double getSampleRate() const noexcept { return sampleRate; }
    int getBlockSize() const noexcept     { return blockSize; }
    bool isRunning() const noexcept       { return running.load(); }
    /** The reel's track count (what EMERSON and WHITMAN show). */
    int getVisibleTracks() const noexcept { return visibleTracks; }
    /** How late (samples) a part's input channel hears what's cabled into it: a block, if it comes
        from something that runs after the part (in the order running now), else 0. Message thread. */
    int inputLateness (const juce::String& partId, int deviceChannel) const;
    /** FULLER is triggered from something that plays after it: it (and ALCOTT) run after the tape. */
    bool isFullerLate() const noexcept { return fullerLate.load(); }

    /** Has this part's app opened its device (is it running in the hub)? */
    bool isPartConnected (const juce::String& id) const;

    /** IRVING can run more than once: part ids "pequod", "pequod2" ... and titles "IRVING", "IRVING 2" ... */
    static constexpr int maxIrvings = 4;
    static juce::String irvingId (int n);
    static juce::String irvingTitle (int n);
    /** An app using this part has gone (MELVILLE removed an IRVING): the part is free again. */
    void releasePart (const juce::String& id);

    /** CPU load of the whole block, 0..1 (for the launcher's meter). */
    float getLoad() const noexcept { return load.load (std::memory_order_relaxed); }

    /** Frames run since the interface started, at the start of the block being run now. */
    juce::int64 getBlockFrame() const noexcept { return blockFrame.load (std::memory_order_relaxed); }

    //==========================================================================
    /** Round-trip latency: with an interface output cabled straight to an input, MELVILLE
        sends a few clicks out and times them coming back. What the driver doesn't report
        (converters, cables) becomes the "extra" latency every part is told about, so
        Hawthorne's overdubs land in time. */
    struct LatencyTest
    {
        enum State { idle, running, done, failed };
        std::atomic<int> state { idle };
        std::atomic<int> outChannel { 0 }, inChannel { 0 };
        std::atomic<int> roundTrip { 0 };        // samples, measured
        std::atomic<int> reported { 0 };         // what the driver says (in + out)
        // audio thread
        int ping = 0, waited = 0, gap = 0;
        int results[8] {};
    };
    void startLatencyTest (int outChannel, int inChannel);
    LatencyTest& getLatencyTest() noexcept { return latencyTest; }

    /** Latency the interface adds beyond what its driver reports (samples); reported with the input latency. */
    std::atomic<int> extraLatency { 0 };

    /** Audio thread, at the start of every block (frame, samples, rate): MELVILLE's own clock.
        Set before the interface opens. */
    std::function<void (juce::int64, int, double)> onBlockStart;

    /** MELVILLE's click and LTC out. */
    /** The sidecars: two small second desks (SIDECAR, SIDECAR 2), n = 1 or 2. */
    static constexpr int numSidecars = 2;
    SidecarNode& getSidecar (int n) const
    {
        for (auto& x : nodes) if (auto* c = dynamic_cast<SidecarNode*> (x.get()); c != nullptr && c->number == n) return *c;
        jassertfalse; static SidecarNode none (1); return none;
    }

    TwainNode& getTwain() const
    {
        for (auto& n : nodes) if (auto* c = dynamic_cast<TwainNode*> (n.get())) return *c;
        jassertfalse; static TwainNode none; return none;
    }

    /** The MIDI patch bay (null in a hub without one). */
    MidiNode* getMidi() const noexcept { return midi; }
    /** MIDI's usual cords: every keyboard to every ALCOTT slot, and POE to slot 1. */
    void midiDefaults();

    ClockNode& getClock() const
    {
        for (auto& n : nodes) if (auto* c = dynamic_cast<ClockNode*> (n.get())) return *c;
        jassertfalse; static ClockNode none; return none;
    }

    /** A PartDevice opening / closing (keeps the parts in step with the interface). */
    void partDeviceOpened (PartDevice&);
    void partDeviceClosed (PartDevice&);

    /** For tests: run one block as if the interface had called. */
    void processBlockForTest (const float* const* in, int numIn, float* const* out, int numOut, int n)
    {
        audioDeviceIOCallbackWithContext (in, numIn, out, numOut, n, {});
    }
    void prepareForTest (double rate, int block) { prepare (rate, block, 2, 2); }

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int n, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void timerCallback() override;

    void addNode (std::unique_ptr<Node>);
    void updateVisibleTracks (int numTracks);
    void reopenPart (PartNode&);
    void prepare (double rate, int block, int numIn, int numOut);
    void gather (const Matrix&, int firstDest, int numDests, float* const* into, int n) noexcept;

    Patchbay patchbay;
    std::vector<std::unique_ptr<Node>> nodes;
    std::vector<Step> steps, stepsLate;            // (stepsLate: FULLER and ALCOTT after the tape)
    std::atomic<bool> fullerLate { false };
    /** Where in an order each port's outputs are made, and its inputs used (step index). */
    static int madeAt (const std::vector<Step>&, const juce::String& portId);
    static int usedAt (const std::vector<Step>&, const juce::String& portId);
public:
    /** Message thread (the hub's timer; tests): which order to run in, from what's cabled into FULLER. */
    void updateFullerOrder();
private:
    Node* interfaceNode = nullptr;
    NetworkNode* network = nullptr;
    AsioNode* asioBridge = nullptr;      // MELVILLE ASIO

    // one buffer per source channel: what each part / bridge put out this (or last) block
    juce::AudioBuffer<float> sourcePool;
    // scratch for gathering a node's destinations
    juce::AudioBuffer<float> destScratch;
    std::vector<float*> destPtrs;
    std::vector<float*> sourcePtrs;

    int visibleTracks = 0;
    double sampleRate = 48000.0;
    int blockSize = 512;
    std::atomic<bool> running { false };
    std::atomic<float> load { 0.0f };
    // (MELVILLE_PROFILE: each step's time, summed on the audio thread, printed by the timer)
    std::array<std::atomic<double>, 64> stepSeconds {};
    std::atomic<juce::int64> profiledBlocks { 0 }, profiledSamples { 0 };
    bool profiling = juce::SystemStats::getEnvironmentVariable ("MELVILLE_PROFILE", {}).isNotEmpty();
    std::unique_ptr<juce::Thread> fakeDriver;      // (profiling with no interface: a stand-in one, in real time)
    std::unique_ptr<juce::AudioIODevice> fakeDevice;
    double lastProfilePrint = 0.0;
    std::atomic<juce::int64> blockFrame { 0 };
    LatencyTest latencyTest;
    void runLatencyTest (const float* const* in, int numIn, float* const* out, int numOut, int n);
    MidiNode* midi = nullptr;
};

} // namespace melville
