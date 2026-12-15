#pragma once

#include "employee.hpp"

#include <cstdint>

namespace thread_lightly {

struct TimeSheet {
    EmployeeId employee_id = 0;
    double regular_hours = 0.0;
    double overtime_hours = 0.0;
    bool approved = false;
    // Incremented on each write so tests can verify atomic updates.
    std::uint64_t version = 0;
};

}  // namespace thread_lightly
