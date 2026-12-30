#include "Engine/Core/Log/file_writer.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

using dingosdk::logging::FileWriter;
using namespace std::chrono_literals;
namespace {
void check(bool value, const char* why) {
    if (!value) throw std::runtime_error(why);
}
// A file that takes nothing while `held`.
struct SlowFile {
    std::mutex mutex;
    std::condition_variable moved;
    bool held{}, writing{};
    std::string text;
    std::thread::id writer;
    void write(std::string_view more) {
        std::unique_lock lock(mutex);
        writer = std::this_thread::get_id();
        writing = true;
        moved.notify_all();
        moved.wait(lock, [this] { return !held; });
        writing = false;
        text += more;
    }
    void hold(bool on) {
        std::lock_guard lock(mutex);
        held = on;
        moved.notify_all();
    }
    void wait_for_a_write() {
        std::unique_lock lock(mutex);
        check(moved.wait_for(lock, 10s, [this] { return writing; }), "Nothing was written");
    }
    std::string read() {
        std::lock_guard lock(mutex);
        return text;
    }
};
void a_stuck_write_holds_nobody_up() {
    SlowFile file;
    file.hold(true);
    FileWriter writer([&](std::string_view text) { file.write(text); });
    writer.add("first\n");
    file.wait_for_a_write();
    // The write of the first line is stuck. These would never return if they waited for it.
    std::string expected = "first\n";
    for (int i = 0; i < 1000; ++i) {
        const auto line = std::to_string(i) + "\n";
        writer.add(line);
        expected += line;
    }
    check(file.read().empty(), "The file was not stuck");
    check(!writer.drain(20ms), "Lines that are not in the file were said to be");
    file.hold(false);
    check(writer.drain(10s), "The lines never reached the file");
    check(file.read() == expected, "Lines were lost or changed places");
    check(file.writer != std::this_thread::get_id(), "The file was written by whoever logged");
    check(writer.drain(0ms), "Nothing was left, and still waited for");
}
void lines_of_many_threads_stay_whole_and_in_order() {
    SlowFile file;
    {
        FileWriter writer([&](std::string_view text) { file.write(text); });
        std::vector<std::thread> threads;
        for (char name = 'a'; name < 'e'; ++name)
            threads.emplace_back([&writer, name] {
                for (int i = 0; i < 2000; ++i) writer.add(name + std::to_string(i) + "\n");
            });
        for (auto& thread : threads) thread.join();
    } // (gone: the rest is written first)
    std::array<int, 4> next{};
    std::size_t lines{};
    const auto text = file.read();
    for (std::size_t at = 0; at < text.size(); ++lines) {
        const auto end = text.find('\n', at);
        check(end != std::string::npos, "The last line is not whole");
        const auto line = text.substr(at, end - at);
        at = end + 1;
        auto& expected = next.at(static_cast<std::size_t>(line.at(0) - 'a'));
        check(line.substr(1) == std::to_string(expected), "A thread's lines are out of order");
        ++expected;
    }
    check(lines == 8000, "Lines are missing once the writer is gone");
}
void a_file_that_takes_nothing_does_not_fill_the_memory() {
    SlowFile file;
    file.hold(true);
    FileWriter writer([&](std::string_view text) { file.write(text); }, 10);
    writer.add("first\n");
    file.wait_for_a_write();
    writer.add("12345\n");
    writer.add("lost\n");
    writer.add("lost\n");
    writer.add("abc\n");
    file.hold(false);
    check(writer.drain(10s), "The lines never reached the file");
    writer.add("after\n");
    check(writer.drain(10s), "Nothing is written after lines were lost");
    check(file.read() == "first\n12345\nabc\n(2 log messages are missing here: the file could not keep up.)\r\nafter\n",
          "Lost lines are not said, or more went with them");
}
} // namespace
int main() {
    try {
        a_stuck_write_holds_nobody_up();
        lines_of_many_threads_stay_whole_and_in_order();
        a_file_that_takes_nothing_does_not_fill_the_memory();
        std::cout << "Log file writer checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
