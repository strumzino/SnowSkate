#pragma once
#include "native_skater.h"
namespace dingosdk::multiplayer {
void prepare_audio_capture(std::uintptr_t base, const NativeFrame &) noexcept;
// Installs the skater sound hook now (client thread) instead of when a session starts.
void prepare_remote_audio(std::uintptr_t base) noexcept;
std::vector<AudioSample> drain_audio_capture(std::uint64_t now);
void update_remote_audio(std::uintptr_t base, const NativeFrame &, const Pose &, const AudioState &) noexcept;
void stop_remote_audio() noexcept;
void reset_audio() noexcept;
std::string native_audio_status();
std::uint64_t captured_audio_frames() noexcept;
std::uint64_t played_audio_frames() noexcept;
// The local skater's surface sound: the material words in `fields` of its sound updates (bit i:
// audio_material_offsets[i]) take this word's material and property slots, keeping their own flags
// (0: each surface its own sound). Others in a session hear it too: they hear what the skater's
// sound updates say.
void set_surface_sound(std::uint32_t word, std::uint32_t fields = ~0U) noexcept;
// The local skater's board sounds while it is in the air (the bearings spinning, a flick) kept quiet, or the game's own again;
// with `flicks`, all but while the board is being flicked (a late flick's sound plays).
void set_air_sounds_quiet(bool quiet, bool flicks = false) noexcept;
// The local skater's footsteps (the game's, as they walk) kept quiet, or the game's own again.
void set_foot_sounds_quiet(bool quiet) noexcept;
// Whether a surface sound has been set in this run: only then is the local skater's sound followed outside a
// session (prepare_audio_capture) and read before it is passed on.
bool surface_sound_used() noexcept;
#if defined(DINGOSDK_DEV_TOOLS)
// Research (`sound` in the console, development builds): the local skater's sound updates into the log for `seconds`
// (1 to 60), 20 a second; and one value put into every update (`size` 4: a float at a value offset; 1: a flag byte at
// 0x1ec on; offset 0: none). Each says what it did.
std::string research_sound_log(double seconds) noexcept;
std::string research_sound_put(std::uint32_t offset, std::uint32_t bits, unsigned size) noexcept;
std::string research_sound_air_mute() noexcept;
#endif
} // namespace dingosdk::multiplayer
