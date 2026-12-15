#pragma once

#include <string>

namespace thread_lightly {

using EmployeeId = int;

struct Employee {
    EmployeeId id = 0;
    std::string name;
    std::string department;
    double hourly_rate = 0.0;
    bool is_manager = false;
};

}  // namespace thread_lightly
