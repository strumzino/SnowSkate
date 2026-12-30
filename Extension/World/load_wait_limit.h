#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>

// The game holds the picture while it waits for the world around the skater. After a
// teleport this can last a minute, even with the ground already there. Example: the
// picture stayed black for 51 s until the player quit on 2026-12-30, while multiplayer
// kept ticking at 60 Hz. The map menu timer had already stopped watching by then.
//
// A teleport can continue after 5 s if there is ground at the destination and the model
// and texture shares have stood still for 3 s. After 30 s on one black screen, let the
// game finish both kinds of screen wait at the quality already loaded. Missing detail
// can appear later. The game's other waits and its earlier completions are unchanged.
// Log progress at 5 s, 10 s and every 10 s after that, plus any fallback and the end.
namespace dingosdk::load_wait_limit {
// Checks this build's code and hooks the waits' update; once. False when the build differs (the
// game's own limits stay).
bool install(std::uintptr_t base) noexcept;
// Whether a wait of the game's holds the picture now, whatever its limit. Any thread.
bool holds_picture() noexcept;
// A teleport to `spot` has just started: its black screen may end once there is ground there. Any thread.
void going_to(const std::array<float, 3>& spot) noexcept;
// What holds the screen now, and what of the world is not all there, for the log. Client thread.
std::string holding();
// A black screen that has been up for a while (load_wait_policy.h, cover_after): the share of the models the game has
// loaded of those it wants now, 0 to 1, or no number when that is not known. The share falls when more is asked for.
// Nothing while no screen is held. Any thread.
struct Cover { float models{}; };
std::optional<Cover> covered() noexcept;
}
