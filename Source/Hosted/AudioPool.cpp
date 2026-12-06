#include "AudioPool.h"
#include <juce_audio_basics/juce_audio_basics.h>

#if JUCE_INTEL
 #include <immintrin.h>
#endif

namespace melville
{

namespace
{
    thread_local bool onWorker = false;

    inline void pause() noexcept
    {
       #if JUCE_INTEL
        _mm_pause();
       #elif JUCE_ARM
        __asm__ __volatile__ ("yield");
       #endif
    }

    /** Flush denormals to zero on this thread (as the audio thread does): a decaying reverb tail
        mustn't turn slow on a worker. */
    void noDenormals() noexcept
    {
        juce::FloatVectorOperations::disableDenormalisedNumberSupport (true);
    }
}

struct AudioPool::Worker : juce::Thread
{
    Worker (AudioPool& p, int i) : juce::Thread ("MELVILLE audio " + juce::String (i + 1)), pool (p) {}

    void run() override
    {
        onWorker = true;
        noDenormals();
        juce::uint32 seen = pool.generation.load (std::memory_order_acquire);
        while (! threadShouldExit())
        {
            // a new job? spin a short while (the next block is usually only a millisecond or two away),
            // then sleep until woken
            const auto spinUntil = juce::Time::getHighResolutionTicks() + juce::Time::secondsToHighResolutionTicks (0.0015);
            juce::uint32 g = seen;
            while ((g = pool.generation.load (std::memory_order_acquire)) == seen
                   && juce::Time::getHighResolutionTicks() < spinUntil && ! threadShouldExit())
                pause();
            if (g == seen)
            {
                wake.wait (50);
                continue;
            }
            seen = g;
            pool.work();
        }
    }

    AudioPool& pool;
    juce::WaitableEvent wake;
};

AudioPool& AudioPool::get()
{
    static AudioPool pool;
    return pool;
}

AudioPool::~AudioPool()
{
    setEnabled (false);
}

void AudioPool::setEnabled (bool on)
{
    if (on == enabled.load() && (on == ! workers.empty())) return;
    enabled = false;            // (the audio thread stops handing work out first)
    while (active.load() > 0) juce::Thread::sleep (1);      // (and finishes the job it's on)
    for (auto& w : workers) w->signalThreadShouldExit();
    for (auto& w : workers) { w->wake.signal(); w->stopThread (2000); }
    workers.clear();
    if (! on) return;

    const int count = juce::jlimit (0, 15, juce::SystemStats::getNumCpus() - 1);
    for (int i = 0; i < count; ++i)
    {
        workers.push_back (std::make_unique<Worker> (*this, i));
        if (! workers.back()->startRealtimeThread (juce::Thread::RealtimeOptions().withPriority (9)))
            workers.back()->startThread (juce::Thread::Priority::highest);
    }
    enabled = ! workers.empty();
}

void AudioPool::work() noexcept
{
    const auto job = generation.load (std::memory_order_acquire);
    for (;;)
    {
        auto t = ticket.load (std::memory_order_acquire);
        if ((juce::uint32) (t >> 32) != job) return;                 // (a new job began: the caller will hand it out)
        const int i = (int) (t & 0xffffffffu);
        if (i >= total.load (std::memory_order_relaxed)) return;                                       // (all taken)
        if (! ticket.compare_exchange_weak (t, t + 1, std::memory_order_acq_rel, std::memory_order_acquire)) continue;
        fn (ctx, i);
        done.fetch_add (1, std::memory_order_acq_rel);
    }
}

void AudioPool::run (int n, Fn f, void* c) noexcept
{
    if (n <= 0) return;
    if (n == 1 || onWorker || ! enabled.load (std::memory_order_relaxed))
    {
        for (int i = 0; i < n; ++i) f (c, i);
        return;
    }
    // (one job at a time: a second caller, or a switch-off just now, runs it here in order)
    if (active.fetch_add (1, std::memory_order_seq_cst) != 0 || ! enabled.load (std::memory_order_seq_cst))
    {
        active.fetch_sub (1);
        for (int i = 0; i < n; ++i) f (c, i);
        return;
    }
    // the ticket moves to the new job first: a worker still finishing the last one sees another job's
    // number and stops, so it can't take an item of this one against the last one's ticket while
    // fn / ctx / total change under it (that ran an item twice). The new job starts with the generation.
    const auto job = generation.load (std::memory_order_relaxed) + 1;
    ticket.store ((juce::uint64) job << 32, std::memory_order_seq_cst);
    fn = f;
    ctx = c;
    total.store (n, std::memory_order_relaxed);
    done.store (0, std::memory_order_relaxed);
    generation.store (job, std::memory_order_seq_cst);
    for (auto& w : workers) w->wake.signal();       // (any asleep)

    // the caller does its share, then waits for the rest
    work();
    while (done.load (std::memory_order_acquire) < n) pause();
    active.fetch_sub (1, std::memory_order_release);
}

} // namespace melville
