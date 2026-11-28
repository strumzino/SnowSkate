#include "game_ui_state.h"
#include "Engine/Core/Log/logging.h"
#include "Engine/Game/Abi/native_data.h"
#include "Engine/Game/Build/addresses.h"
#include "Engine/Game/Build/20260929/engine.h"
#include "Engine/Game/Build/20260929/replay_activity.h"
#include "Engine/Core/Platform/memory.h"
#include "Extension/UI/NativeMenu/native_menu_data.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>

namespace dingosdk::multiplayer {
namespace {
using menu_data::Context;
using Clock = std::chrono::steady_clock;
using Address = std::uintptr_t;

// UI/Foundations/State/DelMar_UI_ScreenData: the game's own menu and HUD visibility state.
constexpr std::uint32_t screen_data_hash = 0x2c5645a1;
constexpr std::uint32_t in_menu_offset = 20, hide_indicators_offset = 40, hide_nametags_offset = 56, hide_ui_offset = 80;

struct State {
    std::mutex mutex;
    menu_data::Value screen; // DelMar_UI_ScreenData's root, once found
    Address screen_manager{};
    Clock::time_point next_scan, next_sample;
    bool logged{};
    GameUiState latest;
};
State &state() {
    static auto *value = new State;
    return *value;
}

GameUiState read(Address base, State &s) {
    const auto ui = menu_data::read<Address>(base + addr::engine::ui_manager);
    if (!ui) return {};
    const auto manager = menu_data::read<Address>(ui + 0x140);
    if (!manager) return {};
    const Context context(base, manager);
    game::ModelWriteLock lock(manager);
    if (s.screen_manager != manager || !s.screen.handle || context.type_of(s.screen.handle) != s.screen.type) {
        s.screen = {};
        s.screen_manager = manager;
        const auto now = Clock::now();
        if (now < s.next_scan) return {};
        s.next_scan = now + std::chrono::seconds(2);
        for (const auto &root : context.roots({screen_data_hash})) {
            s.screen = root.model;
            break;
        }
        if (!s.logged) {
            s.logged = true;
            logging::log(logging::Level::info, logging::Channel::ui, "Game UI state: {}.",
                         s.screen.handle ? "found" : "not found yet (nametags and chat show in menus until it is)");
        }
        if (!s.screen.handle) return {};
    }
    const auto at = context.address(s.screen);
    if (!at) return {};
    const auto flag = [&](std::uint32_t offset) { return menu_data::read<std::uint8_t>(at + offset) != 0; };
    return {flag(in_menu_offset), flag(hide_ui_offset), flag(hide_nametags_offset), flag(hide_indicators_offset), true};
}
} // namespace

GameUiState sample_game_ui_state(std::uintptr_t base) noexcept {
    auto &s = state();
    std::lock_guard lock(s.mutex);
    if (!base) return s.latest = {};
    if (const auto now = Clock::now(); now >= s.next_sample) {
        s.next_sample = now + std::chrono::milliseconds(100);
        try { s.latest = read(base, s); } catch (...) { s.screen = {}; s.latest = {}; }
    }
    return s.latest;
}

bool replay_editor_open(std::uintptr_t base) noexcept {
    namespace r = addr::replay_activity;
    if (!base) return false;
    const auto pointer = [](Address at) { Address value{}; memory::peek(at, value); return value; };
    const auto client = pointer(base + r::client);
    const auto manager = client ? pointer(client + r::manager) : 0;
    const auto lease = manager ? pointer(manager + r::lease) : 0;
    return lease && pointer(lease) == base + r::lease_vtable && pointer(lease + r::lease_manager) == manager;
}

std::optional<double> replay_playhead(std::uintptr_t base) noexcept {
    namespace r = addr::replay_activity;
    if (!base || !replay_editor_open(base)) return std::nullopt;
    std::uint8_t raw[8]{};
    std::uint32_t playing = 0;
    if (!memory::peek_bytes(base + r::playhead, raw, sizeof raw)) return std::nullopt;
    (void)memory::peek(base + r::playing, playing);
    double as_double = 0;
    float as_float = 0;
    std::uint32_t as_u32 = 0;
    std::memcpy(&as_double, raw, sizeof as_double);
    std::memcpy(&as_float, raw, sizeof as_float);
    std::memcpy(&as_u32, raw, sizeof as_u32);
    const auto time = [](double v) { return std::isfinite(v) && v > 1e-4 && v < 7200.0; };
    std::optional<double> found;
    if (std::ranges::all_of(raw, [](std::uint8_t b) { return b == 0; })) found = 0.0;
    else if (time(as_double)) found = as_double;
    else if (time(static_cast<double>(as_float))) found = static_cast<double>(as_float);
    else if (as_u32 > 0 && as_u32 < 7'200'000u) found = as_u32 / 1000.0;
    // Until the type is settled: the raw bytes, once a second while the editor is open.
    static std::atomic<std::int64_t> last_log{0};
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
    if (auto before = last_log.load(); now - before >= 1000 && last_log.compare_exchange_strong(before, now))
        logging::write(logging::Level::info, logging::Channel::ui,
                       std::format("Replay playhead: raw {:02x}{:02x}{:02x}{:02x} {:02x}{:02x}{:02x}{:02x}; as double {}, float {}, u32 {}; playing flag {}; taken as {}.",
                                   raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7], as_double, as_float, as_u32, playing,
                                   found ? std::format("{:.3f} s", *found) : std::string("nothing")));
    return found;
}
} // namespace dingosdk::multiplayer
