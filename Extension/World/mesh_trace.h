#pragma once
#include <array>
#include <atomic>
#include <cstdint>

// Read-only diagnostics for the development build. Counters span levels so that old work finishing
// during a change is visible too. A priority calculation says nothing about an upload succeeding.
namespace dingosdk::mesh_trace {
using Count = std::uint64_t;
inline std::atomic<unsigned> load{};
inline std::atomic<Count> schedules{}, priority_items{}, reductions{}, fallback_workers{};
inline unsigned current() noexcept { return load.load(std::memory_order_relaxed); }

// Keep the start and end of a wait even on a fast join. Limit ordinary samples on the client thread.
struct Cadence {
    unsigned level{};
    bool held{};
    Count next{}, started{};
    bool due(unsigned id, bool waiting, Count now) noexcept {
        if (!id || (id == level && held == waiting && now < next)) return false;
        if (level != id) started = now;
        level = id;
        held = waiting;
        next = now + (now - started < 5000 ? 250 : waiting || now - started < 20000 ? 1000 : 5000);
        return true;
    }
};

// The renderer alternates copies. Keep one only if the full counter and manager still match.
struct Provider {
    std::uintptr_t manager{};
    std::uint32_t update{};
    std::uint8_t enabled{}, forced{}, done{};
    float share{};
};
template<class Header, class Body>
bool sample(Provider& out, Header header, Body body) noexcept {
    for (int attempt = 0; attempt < 2; ++attempt) {
        Provider a{}, b{};
        if (header(a) && a.manager && body(a) && header(b) && a.manager == b.manager && a.update == b.update) {
            out = a;
            return true;
        }
    }
    return false;
}

// Large D3D heaps tracked by the existing GPU diagnostics. Heap identities are serial numbers.
// Placed resource widths can overlap or alias. These are allocation events, never residency or
// the game's internal suballocations. The caller already holds the GPU memory watch's mutex.
struct Heap {
    Count id{}, bytes{}, created{}, released{}, buffers{}, writes{}, textures{};
    unsigned level{};
    bool dirty{};
};
struct Heaps {
    static constexpr Count minimum = 512ull << 20;
    std::array<Heap, 32> slots{};
    Count last_id{}, lost{};

    Count create(Count bytes, Count now, unsigned level) noexcept {
        if (bytes < minimum) return 0;
        for (auto& h : slots) {
            if (h.id) continue;
            h = {++last_id, bytes, now, 0, 0, 0, 0, level, true};
            return h.id;
        }
        ++lost;
        return 0;
    }
    void placed(Count id, Count bytes, bool buffer) noexcept {
        if (!id) return;
        for (auto& h : slots) if (h.id == id && !h.released) {
            if (buffer) {
                ++h.buffers;
                h.writes += bytes;
            } else {
                ++h.textures;
            }
            h.dirty = true;
            return;
        }
    }
    void release(Count id, Count now) noexcept {
        if (!id) return;
        for (auto& h : slots) if (h.id == id) {
            h.released = now;
            h.dirty = true;
            return;
        }
    }
    // Called by the diagnostics thread. Even a heap made and freed between polls is reported.
    Heaps take() noexcept {
        auto copy = *this;
        for (auto& h : slots) {
            if (h.released) h = {};
            else h.dirty = false;
        }
        lost = 0;
        return copy;
    }
};
} // namespace dingosdk::mesh_trace
