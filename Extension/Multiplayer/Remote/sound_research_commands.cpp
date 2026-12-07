#include "Extension/Console/commands.h"
#include "Extension/Multiplayer/Remote/native_audio.h"
#include <bit>
#include <cstdint>
#include <sstream>
#include <string>

namespace dingosdk::console {
// Research into the local skater's sound (development builds): which of its sound updates' values the game's sounds
// follow. Started to find what plays the bearings spinning while the board is in the air (2026-12-07), which no value
// that rises while rolling turned down (the sound-research branch, 2026-11-14).
void register_sound_research_commands(Commands& registry) {
    // (Three words, each its own argument: one argument of text took a single word, and `sound log 20` was turned down
    // as too many arguments, 2026-12-07.)
    auto verb = argument("verb", Type::text, true);
    verb.complete = [](const Model&, auto) { return std::vector<std::string>{"log", "put", "flag", "airmute", "off"}; };
    auto first = argument("seconds|offset", Type::text, true);
    auto second = argument("value|byte", Type::text, true);
    auto command = action("sound",
                          "Research into the local skater's sound updates: log [seconds] (each update's values into the log, 20 a "
                          "second), put <offset> <value> (that float in every update; offsets in hex), flag <offset> <byte> (that "
                          "flag byte, 0x1ec on), airmute (the bearings quiet in the air, not while flicking), off (none put).",
                          Group::console, {std::move(verb), std::move(first), std::move(second)});
    command.run = [](const Model&, const Values& values, const Output& out) {
        std::string line;
        for (const auto& value : values) line += std::get<std::string>(value) + " ";
        std::istringstream words(line);
        std::string verb;
        words >> verb;
        if (verb == "log") {
            double seconds = 10;
            words >> seconds;
            out(multiplayer::research_sound_log(words.fail() ? 10 : seconds));
        } else if (verb == "put" || verb == "flag") {
            std::uint32_t offset{};
            words >> std::hex >> offset;
            if (words.fail() || !offset) {
                out("sound put <offset in hex> <value>, or sound flag <offset in hex> <byte>");
                return;
            }
            if (verb == "put") {
                float value{};
                words >> std::dec >> value;
                if (words.fail()) {
                    out("sound put <offset in hex> <value>");
                    return;
                }
                out(multiplayer::research_sound_put(offset, std::bit_cast<std::uint32_t>(value), 4));
            } else {
                unsigned byte{};
                words >> std::hex >> byte;
                if (words.fail() || byte > 0xff) {
                    out("sound flag <offset in hex> <byte in hex>");
                    return;
                }
                out(multiplayer::research_sound_put(offset, byte, 1));
            }
        } else if (verb == "airmute") {
            out(multiplayer::research_sound_air_mute());
        } else if (verb == "off") {
            out(multiplayer::research_sound_put(0, 0, 0));
        } else {
            out("sound log [seconds] | sound put <offset> <value> | sound flag <offset> <byte> | sound airmute | sound off");
        }
    };
    registry.add(std::move(command));
}
} // namespace dingosdk::console
