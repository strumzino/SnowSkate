#pragma once
#include "viewmodel_model.h"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// One client-side appearance per session player (0 is the local board even offline).
// Nothing here changes the item recipe, the shared meshes or the pose sent to peers.
namespace dingosdk::board_models {
struct Parts {
    bool deck{true}, trucks{true}, wheels{true};
};
struct Style {
    std::filesystem::path file; // empty for visibility alone
    Parts visible;
};
// Client thread. The first request starts a bounded background read. Retry "loading";
// the previous appearance stays in place until the new one is ready.
std::string set(std::string_view owner, std::uint64_t player, const std::optional<Style>& style);
void leave(std::uint64_t player);
void release(std::string_view owner);
bool active() noexcept; // any overrides, including visibility alone
bool drawing() noexcept; // needs the world's depth and camera

// Render pose hook. Only suppress native parts for a replacement while the renderer
// is actually drawing it. The transform includes the board's final animated scale.
Parts pose(std::uint64_t player, const viewmodel::Affine& deck, std::uint64_t frame, std::uint64_t now);
struct Instance {
    std::uint64_t player{}, revision{};
    std::shared_ptr<const viewmodel::Model> model;
    viewmodel::Affine deck;
};
// World pass. Read without holding the pose lock while recording GPU work.
std::vector<Instance> instances(std::uint64_t frame, std::uint64_t now);
void drawn(const Instance& instance, std::uint64_t now);
void suspend();
}
