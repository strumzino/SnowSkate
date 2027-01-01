#pragma once
#include "mesh_pool_policy.h"

namespace dingosdk::mesh_trace {
// Keep the actual sizing observations. A later read of DXGI can describe another heap.
// Preserve the deficit, which is otherwise displayed as zero free.
struct Decision {
    std::uint64_t tick{};
    unsigned state{};
    mesh_pool_policy::Memory memory{};
    std::uint32_t kb{};
    bool pressed{};
    std::int64_t balance() const noexcept {
        return static_cast<std::int64_t>(memory.allowed()) - static_cast<std::int64_t>(memory.usage);
    }
};
struct Handoff {
    Decision first{}, best_live{}, first_empty{}, first_unknown{}, best_empty{}, last{};
    unsigned samples{}, in_six{};
    void see(const Decision& d) noexcept {
        if (!samples++) first = d;
        last = d;
        if (d.state == mesh_pool_policy::waiting_for_server) ++in_six;
        if (!d.memory.pool_seen) {
            if (!first_unknown.tick) first_unknown = d;
            return;
        }
        if (!d.memory.pool_kb && !first_empty.tick) first_empty = d;
        auto& best = d.memory.pool_kb ? best_live : best_empty;
        if (d.memory.reported && (!best.tick || d.balance() > best.balance())) best = d;
    }
};
} // namespace dingosdk::mesh_trace
