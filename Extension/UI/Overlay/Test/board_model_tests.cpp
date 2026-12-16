#include "Extension/UI/Overlay/board_models.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace dingosdk;
namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// A static v1 triangle. The first vertex differs between the two files.
void triangle(const std::filesystem::path& path, float x) {
    std::ofstream out(path, std::ios::binary);
    const auto write = [&](const auto& value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
    out.write("RSVM", 4);
    for (unsigned n : {1u, 1u, 1u, 1u, 3u, 3u, 0u}) write(n);
    write(std::uint8_t{0});
    write(std::int16_t{-1});
    write(viewmodel::identity);
    write(0u); // four empty material strings
    write(0.5f);
    write(0.5f);
    for (unsigned n : {0u, 0u, 3u}) write(n);
    for (int i = 0; i < 3; ++i) {
        viewmodel::Vertex v{};
        v.position[0] = i == 0 ? x : 0.f;
        v.position[1] = i == 1 ? 0.1f : 0.f;
        v.weights[0] = 255;
        out.write(reinterpret_cast<const char*>(&v), 56);
    }
    for (unsigned n : {0u, 1u, 2u}) write(n);
}
std::string select_model(std::uint64_t id, board_models::Style style) {
    for (int i = 0; i < 1000; ++i) {
        auto why = board_models::set("one", id, style);
        if (why != "loading") return why;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    throw std::runtime_error("loader did not finish");
}
} // namespace

int main(int argc, char** argv) {
    using namespace board_models;
    const auto at = viewmodel::identity;
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() / ("board_model_test_" + std::to_string(unique));
    check(std::filesystem::create_directory(dir), "create temporary directory");
    triangle(dir / "first.rsvm", .1f);
    triangle(dir / "second.rsvm", .2f);
    triangle(dir / "large.rsvm", 3.f);
    check(select_model(0, {dir / "first.rsvm", {false, false, false}}).empty(), "local");
    check(select_model(7, {dir / "second.rsvm", {true, true, false}}).empty(), "remote");
    check(select_model(8, {dir / "first.rsvm", {false, false, true}}).empty(), "shared");
    check(!select_model(0, {dir / "large.rsvm", {}}).empty(), "reject oversized without changing the local deck");
    check(!set("other", 7, Style{}).empty(), "ownership");
    check(set("other", 7, std::nullopt).empty(), "cannot release another owner's choice");
    check(pose(0, at, 1, 1000).deck, "native deck stays until drawn");
    auto moved = at;
    moved[3] = 123;
    pose(7, moved, 1, 1000);
    pose(8, at, 1, 1000);
    auto draws = instances(1, 1010);
    check(draws.size() == 3 && draws[1].deck == moved && draws[0].deck == at, "independent transforms");
    check(draws[0].model != draws[1].model && draws[2].model == draws[0].model, "one mesh per file");
    for (const auto& d : draws) drawn(d, 1010);
    check(!pose(0, at, 2, 1020).deck && !pose(7, at, 2, 1020).wheels, "replacements");
    check(!pose(8, at, 2, 1020).trucks && pose(8, at, 2, 1020).wheels, "independent hardware");
    check(pose(9, at, 2, 1020).trucks, "unmodified bystander");
    check(instances(1, 1030)[1].deck == moved && instances(2, 1030)[1].deck == at, "match the depth frame");
    check(instances(3, 1030).size() == 3 && instances(3, 1090).empty() && instances(4, 1030).empty(), "early submission only");
    check(select_model(8, {dir / "second.rsvm", {false, true, true}}).empty() && instances(2, 1030).size() == 2,
          "switching mesh drops old samples");
    check(pose(0, at, 3, 1300).deck, "restore if drawing stops");
    leave(7);
    check(select_model(7, {dir / "first.rsvm", {false, true, true}}).empty(), "rejoin");
    drawn(draws[1], 1300);
    check(pose(7, at, 4, 1301).deck, "late draw cannot hide a new board");
    suspend();
    check(instances(4, 1302).empty(), "drop stale poses");
    release("one");
    check(!active() && !drawing(), "release models");
    check(select_model(9, {{}, {true, true, false}}).empty() && !drawing() && !pose(9, at, 0, 0).wheels, "visibility alone");
    release("one");
    std::filesystem::remove_all(dir);
    // Optional smoke check for external assets, without including any in the test suite.
    for (int i = 1; i < argc; ++i) {
        const auto why = select_model(static_cast<std::uint64_t>(i), {argv[i], {}});
        if (!why.empty()) throw std::runtime_error(why);
    }
    release("one");
    std::cout << "Board model checks passed\n";
}
