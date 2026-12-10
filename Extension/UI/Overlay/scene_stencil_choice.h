#pragma once

#include <cstdint>

namespace dingosdk::world_shader::detail {
// A completed frame can copy the selected stencil even when recording order puts its depth outside the
// candidates. Keep that source through brief misses. A previously confirmed size can be reacquired quickly
// after a menu or a depth buffer replacement.
struct SceneStencilChoice {
    bool change(const void* selected, const void* candidate, std::uint64_t frame, bool copied, bool known_size) {
        if (candidate == selected || (!candidate && copied)) {
            run = 0;
            return false;
        }
        run = run && candidate == pending && frame == last + 1 ? run + 1 : 1;
        pending = candidate;
        last = frame;
        return run >= (candidate ? (known_size ? 3u : 120u) : 24u);
    }

private:
    const void* pending{};
    std::uint64_t last{};
    unsigned run{};
};
} // namespace dingosdk::world_shader::detail
