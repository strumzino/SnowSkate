#pragma once
#include "Extension/World/mesh_trace.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace dingosdk::mesh_trace {
// Dates, not owners. An allocation during multiplayer may be a park or a shared
// texture. Follow it by its creation window until its final observed Release.
inline std::atomic<unsigned> crowd_level{};
using Report = void (*)(const char*) noexcept;
inline std::atomic<Report> report{};
inline void checkpoint(const char* event) noexcept {
    if (const auto write = report.load(std::memory_order_acquire)) write(event);
}
inline void first_remote() noexcept {
    const auto id = current();
    if (id && crowd_level.exchange(id, std::memory_order_relaxed) != id) checkpoint("first_remote");
}
inline bool leaving() noexcept {
    if (!crowd_level.exchange(0, std::memory_order_relaxed)) return false;
    checkpoint("before_reset");
    return true;
}

// Direct calls into the game and observed native destroys are separate paths.
// A returned call alone cannot tell us whether the renderer freed anything.
struct Removals {
    std::atomic<Count> watched{}, returned{}, skipped{}, damaged{}, failed{}, native{};
};
inline Removals skaters, boards;
struct Removal {
    Removals& totals;
    bool present;
    enum class Result { skipped, returned, damaged, failed } result = Result::failed;
    ~Removal() {
        if (!present) return;
        switch (result) {
            case Result::skipped: ++totals.skipped; break;
            case Result::returned: ++totals.returned; break;
            case Result::damaged: ++totals.damaged; break;
            case Result::failed: ++totals.failed; break;
        }
    }
};

// Only default heaps and standalone default resources contribute to the device
// allocation estimate. Placed resources alias heaps. A reserved resource is
// virtual. Neither tells us how much memory is physically resident.
enum class Kind { heap, texture, buffer, other, placed_texture, placed_buffer, reserved };
struct Stamp {
    unsigned level{};
    bool crowd{};
    Kind kind{};
};
struct Live {
    Count heaps{}, textures{}, buffers{}, other{}, placed_textures{}, placed_buffers{}, reserved{}, unknown{};
    Count device() const noexcept { return heaps + textures + buffers; }
    void change(Kind kind, Count bytes, bool add) noexcept {
        const auto amount = add ? bytes : Count{0} - bytes;
        const auto one = add ? Count{1} : Count{0} - 1;
        if (!bytes) unknown += one;
        switch (kind) {
            case Kind::heap: heaps += amount; break;
            case Kind::texture: textures += amount; break;
            case Kind::buffer: buffers += amount; break;
            case Kind::other: other += amount; break;
            case Kind::placed_texture: placed_textures += one; break;
            case Kind::placed_buffer: placed_buffers += one; break;
            case Kind::reserved: reserved += one; break;
        }
    }
};
struct Period {
    unsigned level{};
    Live live{}, crowd{};
};
// The existing memory watch holds its lock. No heap walk, GPU wait, COM
// reference or per-allocation logging. Old entries still debit the total.
struct Ledger {
    Live total{};
    std::array<Period, 4> periods{};
    Count reused{};
    // Placements into heaps that predate this map show whether the game uses them again.
    // A placement can alias another, so count events, never add their bytes to the total.
    unsigned placement_level{};
    Count old_crowd_textures{}, old_crowd_buffers{};
    void placed(unsigned level, Stamp heap, bool buffer) noexcept {
        if (heap.kind != Kind::heap || !heap.crowd || heap.level >= level) return;
        if (placement_level != level) {
            placement_level = level;
            old_crowd_textures = old_crowd_buffers = 0;
        }
        if (buffer) ++old_crowd_buffers;
        else ++old_crowd_textures;
    }
    void change(Stamp stamp, Count bytes, bool add) noexcept {
        total.change(stamp.kind, bytes, add);
        auto& group = periods[stamp.level % periods.size()];
        if (group.level != stamp.level) {
            if (!add || group.level > stamp.level) return;
            group = Period{stamp.level};
        }
        group.live.change(stamp.kind, bytes, add);
        if (stamp.crowd) group.crowd.change(stamp.kind, bytes, add);
    }
    Period at(unsigned level) const noexcept {
        const auto& group = periods[level % periods.size()];
        return group.level == level ? group : Period{level};
    }
};
} // namespace dingosdk::mesh_trace
