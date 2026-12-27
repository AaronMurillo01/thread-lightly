#pragma once

#include <cstdint>
#include <functional>

namespace thread_lightly{

struct Task {
    std::uint64_t id = 0;
    std::function<void()> execute;
};

} // namespace thread_lightly