#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include <cstdint>

namespace spectra
{
/** Hands immutable objects from background/message threads to the audio thread
    without locks or deallocation on the audio thread.

    - publish() (any non-audio thread) swaps in a new object.
    - The audio thread calls beginBlock() at the start of every block to get the
      current raw pointer, and endBlock() when it is done with it.
    - Replaced objects are kept alive until the audio thread has provably moved on,
      then released by collectGarbage() (called from a timer on the message thread). */
template <typename T>
class RtShared
{
public:
    void publish (std::shared_ptr<const T> next)
    {
        std::lock_guard<std::mutex> lock (mutex);
        const uint64_t gen = published.load() + 1;
        if (current != nullptr)
            graveyard.push_back ({ gen, std::move (current) });
        current = std::move (next);
        forAudio.store (current.get());
        published.store (gen);
    }

    /** Non-audio threads: a strong reference to the current object (may be null). */
    std::shared_ptr<const T> get() const
    {
        std::lock_guard<std::mutex> lock (mutex);
        return current;
    }

    /** Audio thread only. */
    const T* beginBlock() noexcept
    {
        blockGen = published.load();
        return forAudio.load();
    }

    /** Audio thread only. */
    void endBlock() noexcept { seen.store (blockGen); }

    /** Message thread: frees objects the audio thread can no longer be using.
        If audio is not running at all, pass audioStopped = true. */
    void collectGarbage (bool audioStopped = false)
    {
        std::lock_guard<std::mutex> lock (mutex);
        const uint64_t s = seen.load();
        std::erase_if (graveyard, [&] (const Entry& e) { return audioStopped || e.gen <= s; });
    }

    uint64_t generation() const noexcept { return published.load(); }

private:
    struct Entry { uint64_t gen; std::shared_ptr<const T> obj; };

    mutable std::mutex mutex;
    std::shared_ptr<const T> current;
    std::vector<Entry> graveyard;
    std::atomic<const T*> forAudio { nullptr };
    std::atomic<uint64_t> published { 0 }, seen { 0 };
    uint64_t blockGen = 0;
};
}
