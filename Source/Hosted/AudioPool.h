#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <memory>
#include <vector>

namespace melville
{

/**
    Multicore audio (the option under MELVILLE's name): worker threads that take a share of a
    job the audio thread hands out - EMERSON's tracks, parts that don't depend on each other - so
    a big session uses more than one core.

    run (n, fn, ctx) calls fn (ctx, i) for every i in [0, n), on the workers and the caller
    together, and returns when all n are done. Off (or n < 2, or called from a worker) it simply
    runs them in order on the caller. Real-time safe: no locks, no allocation; between jobs the
    workers spin briefly (a new job is usually less than a block away), then sleep.
*/
class AudioPool
{
public:
    using Fn = void (*) (void*, int);

    static AudioPool& get();

    /** Message thread. Starts (or stops) the workers: as many as the machine's cores less one, up to 15. */
    void setEnabled (bool);
    bool isEnabled() const noexcept { return enabled.load (std::memory_order_relaxed); }
    int getNumWorkers() const noexcept { return (int) workers.size(); }

    /** Audio thread. */
    void run (int n, Fn fn, void* ctx) noexcept;

    /** run() with a lambda. */
    template <typename F>
    void forEach (int n, F&& f) noexcept
    {
        run (n, [] (void* c, int i) { (*static_cast<std::remove_reference_t<F>*> (c)) (i); }, &f);
    }

    ~AudioPool();

private:
    AudioPool() = default;
    struct Worker;
    void work() noexcept;              // (take indices until there are none)

    std::vector<std::unique_ptr<Worker>> workers;
    std::atomic<bool> enabled { false };

    // the job: fn / ctx / total written, then the ticket (job number << 32 | next index) published
    // (release). An item is claimed by moving the ticket on with a compare-exchange that also checks
    // the job number: a worker waking late can never take an item of the next job by mistake, and
    // fn / ctx / total can't change while an item it has claimed is unfinished.
    Fn fn = nullptr;
    void* ctx = nullptr;
    std::atomic<int> total { 0 };
    std::atomic<int> active { 0 };     // (audio threads inside run(): the workers aren't stopped under them)
    std::atomic<juce::uint64> ticket { 0 };
    std::atomic<int> done { 0 };
    std::atomic<juce::uint32> generation { 0 };
};

/** run() for any part (EMERSON's tracks...). Off, or outside MELVILLE: in order, here. */
template <typename F>
inline void forEachParallel (int n, F&& f) noexcept { AudioPool::get().forEach (n, std::forward<F> (f)); }

} // namespace melville
