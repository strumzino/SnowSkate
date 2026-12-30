#pragma once
#include <cstdint>

namespace dingosdk::multiplayer {
// How far a remote player's skater and skateboard are with what they wear: whether the game still has a change of it to
// work through, and how many parts of it (a top, a deck) are loaded and on. An empty slot looks like one that is still
// loading, so how many there will be cannot be told.
struct RemoteOutfit { bool changing{}; std::uint32_t parts{}; };
}
