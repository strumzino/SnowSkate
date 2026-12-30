#pragma once
#include "Extension/Multiplayer/Remote/remote_outfit.h"
#include <algorithm>
#include <cstdint>
#include <optional>

// When other players' skaters are made. The client thread's alone.
namespace dingosdk::multiplayer {
// Whether other players who have no skater yet wait for theirs, because the game holds a black screen until the models
// round the local skater are loaded, and theirs would be among them (Extension/World/load_wait_policy.h, SkaterHold).
// Those who have one keep it. Said every tick by the client tick (Runtime/client_tick.cpp).
inline bool new_skaters_wait{};

// One player's skater at a time: the next one is made when what the last one wears is there. On a full server everyone is
// due a skater at once, and with one made every frame all of their outfits were loading together. Times in microseconds.
class SkaterTurns {
public:
    // An outfit's parts come in one by one, and how many there will be is not known: it is taken for complete when no
    // other has come for `settled_for`. One that is not by `longest` keeps nobody else waiting: they are not to be
    // seen until it is their turn.
    static constexpr std::uint64_t settled_for = 250000, longest = 1000000;
    // What a run of them came to, from the first one made until nobody is waiting, for the log.
    struct Run { unsigned made{}, given_up{}; std::uint64_t took{}, outfits{}, longest_outfit{}, longest_frame{}; };

    // Whose skater is not finished yet, 0 for nobody's.
    std::uint64_t whose() const noexcept { return whose_; }
    void made(std::uint64_t id, std::uint64_t now) noexcept {
        if (!run_.made++) began_ = now;
        whose_ = id;
        since_ = changed_ = now;
        parts_ = 0;
    }
    // Every frame for the one whose turn it is. `outfit`: nothing when it cannot be told, and then a while has to do.
    void step(const std::optional<RemoteOutfit> &outfit, std::uint64_t now) noexcept {
        if (!whose_) return;
        if (outfit && (outfit->changing || !outfit->parts || outfit->parts != parts_)) {
            parts_ = outfit->parts;
            changed_ = now;
        }
        if (now - changed_ >= settled_for) {
            end(changed_ - since_);
        } else if (now - since_ >= longest) {
            ++run_.given_up;
            end(now - since_);
        }
    }
    // Their skater is gone, or they are.
    void dropped() noexcept {
        if (!whose_) return;
        whose_ = 0;
        --run_.made;
    }
    // Once a frame, after everyone: the run that has just ended, if one has. `waiting`: whether anyone still waits.
    std::optional<Run> frame(bool waiting, std::uint64_t now) noexcept {
        if (run_.made && frame_) run_.longest_frame = (std::max)(run_.longest_frame, now - frame_);
        frame_ = now;
        if (!run_.made || whose_ || waiting) return std::nullopt;
        auto run = run_;
        run.took = now - began_;
        run_ = {};
        return run;
    }

private:
    void end(std::uint64_t took) noexcept {
        run_.outfits += took;
        run_.longest_outfit = (std::max)(run_.longest_outfit, took);
        whose_ = 0;
    }
    std::uint64_t whose_{}, since_{}, changed_{}, began_{}, frame_{};
    std::uint32_t parts_{};
    Run run_;
};
}
