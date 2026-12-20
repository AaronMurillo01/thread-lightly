#pragma once

#include "employee.hpp"

#include <cstdint>

namespace thread_lightly {

struct TimeSheet {
    EmployeeId employee_id = 0;
    double hours_worked = 0.0;
    bool approved = false;
    // Incremented on every write so tests can verify atomic, monotonic updates.
    std::uint64_t version = 0;
};

}  // namespace thread_lightly
