#pragma once
#include "logging.h"
#include <chrono>
namespace dingosdk::logging::detail {
struct PreserveError {
    DWORD saved{GetLastError()};
    ~PreserveError() { SetLastError(saved); }
};
std::string clean(std::string_view text);
// Waits until what was logged so far is in the file, at most this long. Takes no lock and no memory.
bool drain_file(std::chrono::milliseconds limit) noexcept;
void install_crash_report(const std::filesystem::path& directory) noexcept;
void remove_crash_report() noexcept;
}
