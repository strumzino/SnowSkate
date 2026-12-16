#include "board_models.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

namespace dingosdk::board_models {
namespace {
using Model = viewmodel::Model;
using Key = std::pair<std::string, std::filesystem::path>;
struct Asset {
    std::shared_ptr<const Model> model;
    std::string why{"loading"};
};
struct Sample {
    viewmodel::Affine deck{};
    std::uint64_t frame{}, at{};
};
struct Binding {
    std::string owner;
    Style style;
    std::shared_ptr<const Model> model;
    std::uint64_t revision{}, drawn_at{};
    // The depth copy can be a few frames behind the newest pose.
    std::array<Sample, 8> poses{};
};
struct State {
    std::mutex mutex;
    std::map<Key, std::shared_ptr<Asset>> files;
    std::map<std::uint64_t, Binding> players;
    std::uint64_t revision{};
    std::atomic<bool> active{}, drawing{};
    void refresh() {
        active.store(!players.empty());
        drawing.store(std::any_of(players.begin(), players.end(), [](const auto& p) { return p.second.model != nullptr; }));
    }
};
State& state() {
    static auto* s = new State;
    return *s;
}

std::shared_ptr<const Model> read(const std::filesystem::path& path, std::string& why) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = in.tellg();
    if (size <= 0 || size > 8 * 1024 * 1024) {
        why = "a board model is at most 8 MiB and must be readable";
        return {};
    }
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!in.seekg(0).read(bytes.data(), size)) {
        why = "the board model could not be read";
        return {};
    }
    auto model = viewmodel::parse(bytes, why);
    if (!model) return {};
    // One indexed triangle list at rest, in deck space. No texture paths
    // from the file are opened. Bound the work per visible player.
    if (model->vertices.size() > 80000 || model->indices.size() > 360000 || !model->clips.empty()) {
        why = "a board model has at most 80000 vertices, 120000 triangles and no clips";
        return {};
    }
    for (const auto& v : model->vertices)
        for (float axis : v.position)
            if (std::abs(axis) > 2.f) {
                why = "a board model must fit within 2 metres of the deck on each axis";
                return {};
            }
    return std::make_shared<const Model>(std::move(*model));
}
void load(std::filesystem::path file, std::shared_ptr<Asset> asset) {
    std::string why;
    std::shared_ptr<const Model> model;
    try { model = read(file, why); }
    catch (...) { why = "the board model could not be loaded"; }
    std::lock_guard lock(state().mutex);
    // Unloading the plugin removes this asset from the map. A late completion
    // cannot overwrite a new plugin's file with the same name.
    asset->model = std::move(model);
    asset->why = std::move(why);
}
} // namespace

std::string set(std::string_view owner, std::uint64_t player, const std::optional<Style>& style) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    auto current = s.players.find(player);
    if (current != s.players.end() && current->second.owner != owner)
        return style ? current->second.owner + " controls that board" : std::string{};
    if (!style) {
        s.players.erase(player);
        s.refresh();
        return {};
    }
    std::shared_ptr<const Model> model;
    if (!style->file.empty()) {
        const Key key{std::string(owner), style->file};
        auto it = s.files.find(key);
        if (it == s.files.end()) {
            if (s.files.size() >= 16 || std::count_if(s.files.begin(), s.files.end(), [&](const auto& row) {
                    return row.first.first == owner;
                }) >= 8) return "too many board models (8 per plugin, 16 total)";
            auto asset = std::make_shared<Asset>();
            s.files.emplace(key, asset);
            try { std::thread(load, style->file, asset).detach(); }
            catch (...) {
                s.files.erase(key);
                return "could not start the board model loader";
            }
            return "loading";
        }
        model = it->second->model;
        if (!model) return it->second->why;
    }
    auto& binding = s.players[player];
    if (binding.model != model) {
        binding.drawn_at = 0;
        binding.poses = {};
    }
    binding.owner = owner;
    binding.style = *style;
    binding.model = std::move(model);
    binding.revision = ++s.revision;
    s.refresh();
    return {};
}
void leave(std::uint64_t player) {
    if (!player) return;
    auto& s = state();
    std::lock_guard lock(s.mutex);
    s.players.erase(player);
    s.refresh();
}
void release(std::string_view owner) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    std::erase_if(s.players, [&](const auto& p) { return p.second.owner == owner; });
    std::erase_if(s.files, [&](const auto& p) { return p.first.first == owner; });
    s.refresh();
}
bool active() noexcept { return state().active.load(); }
bool drawing() noexcept { return state().drawing.load(); }

Parts pose(std::uint64_t player, const viewmodel::Affine& deck, std::uint64_t frame, std::uint64_t now) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    const auto found = s.players.find(player);
    if (found == s.players.end()) return {};
    auto& b = found->second;
    if (b.model) {
        if (!frame) return {};
        b.poses[frame % b.poses.size()] = {deck, frame, now};
        if (!b.drawn_at || now - b.drawn_at > 150) return {};
    }
    return b.style.visible;
}
std::vector<Instance> instances(std::uint64_t frame, std::uint64_t now) {
    std::vector<Instance> out;
    if (!frame) return out;
    auto& s = state();
    std::lock_guard lock(s.mutex);
    for (const auto& [player, b] : s.players) {
        if (!b.model) continue;
        const auto& sample = b.poses[frame % b.poses.size()];
        if (sample.frame == frame && now - sample.at <= 250) {
            out.push_back({player, b.revision, b.model, sample.deck});
            continue;
        }
        // Animation may publish the rig just before the render thread
        // numbers this view. Allow only that immediately preceding sample.
        const auto& prior = b.poses[(frame - 1) % b.poses.size()];
        if (frame > 1 && prior.frame == frame - 1 && now - prior.at <= 50)
            out.push_back({player, b.revision, b.model, prior.deck});
    }
    return out;
}
void drawn(const Instance& instance, std::uint64_t now) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    auto p = s.players.find(instance.player);
    if (p != s.players.end() && p->second.revision == instance.revision) p->second.drawn_at = now;
}
void suspend() {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    for (auto& [player, b] : s.players) {
        b.drawn_at = 0;
        b.poses = {};
    }
}
}
