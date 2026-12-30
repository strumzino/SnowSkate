#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace dingosdk::logging {
// Writes text to a file from a thread of its own, in the order it was added. Windows can hold a
// single write up for over a second. Whoever logged the line stood still for that long, and so did
// everyone who logged after them: 1.4 s between two lines the game's thread logged one after the
// other (2026-12-30), which the player saw as a freeze.
class FileWriter {
public:
    using Milliseconds = std::chrono::milliseconds;
    // Several sessions' worth of lines: a file that takes nothing any more must not fill the memory.
    static constexpr std::size_t most_waiting = 8 * 1024 * 1024;

    // `write` is only ever called on the writer's own thread. It must not throw, nor log.
    explicit FileWriter(std::function<void(std::string_view)> write, std::size_t most = most_waiting)
        : write_(std::move(write)), most_(most), thread_([this] { run(); }) {}
    // Everything added is written first.
    ~FileWriter() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        wake_.notify_one();
        thread_.join();
    }
    FileWriter(const FileWriter&) = delete;
    FileWriter& operator=(const FileWriter&) = delete;

    void add(std::string_view text) {
        {
            std::lock_guard lock(mutex_);
            if (waiting_.size() + text.size() > most_) {
                ++lost_;
                return;
            }
            waiting_ += text;
            added_.fetch_add(text.size(), std::memory_order_release);
        }
        wake_.notify_one();
    }
    // Waits until what was added before this call is written, or `limit` has passed (false). Takes no
    // lock and no memory: a crash may have left either in any state.
    bool drain(Milliseconds limit) const noexcept {
        const auto target = added_.load(std::memory_order_acquire);
        const auto until = std::chrono::steady_clock::now() + limit;
        while (written_.load(std::memory_order_acquire) < target) {
            if (std::chrono::steady_clock::now() >= until) return false;
            std::this_thread::sleep_for(Milliseconds(1));
        }
        return true;
    }

private:
    void run() {
        std::string text; // takes turns with waiting_, so a batch needs no new memory
        std::unique_lock lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return stop_ || !waiting_.empty(); });
            if (waiting_.empty()) return;
            text.swap(waiting_);
            const auto size = text.size();
            if (const auto lost = std::exchange(lost_, 0))
                text += std::format("({} log messages are missing here: the file could not keep up.)\r\n", lost);
            lock.unlock();
            write_(text);
            text.clear();
            written_.fetch_add(size, std::memory_order_release);
            lock.lock();
        }
    }
    const std::function<void(std::string_view)> write_;
    const std::size_t most_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::string waiting_;
    std::uint64_t lost_{};
    bool stop_{};
    std::atomic<std::uint64_t> added_{}, written_{};
    std::thread thread_; // last: it uses all of the above
};
}
