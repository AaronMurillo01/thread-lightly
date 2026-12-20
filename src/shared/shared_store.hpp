#pragma once

#include "employee.hpp"
#include "timesheet.hpp"

#include <cstddef>
#include <optional>
#include <shared_mutex>
#include <unordered_map>

namespace thread_lightly {

struct PayrollSnapshot {
    std::unordered_map<EmployeeId, Employee> employees;
    std::unordered_map<EmployeeId, TimeSheet> timesheets;
};

// Shared employee and time sheet storage.
//
// Locking rules:
// 1. Always lock employees_mutex_ before timesheets_mutex_ when both are needed.
// 2. Release any queue lock before calling into SharedStore.
// 3. Reads and snapshots return copies so no caller holds references after unlocking.
class SharedStore {
public:
    SharedStore() = default;
    ~SharedStore() = default;

    // std::shared_mutex cannot be copied or moved.
    SharedStore(const SharedStore&) = delete;
    SharedStore& operator=(const SharedStore&) = delete;
    SharedStore(SharedStore&&) = delete;
    SharedStore& operator=(SharedStore&&) = delete;

    // Locks: employees_mutex_ (unique)
    void upsertEmployee(const Employee& employee);
    // Locks: employees_mutex_ (shared)
    std::optional<Employee> getEmployee(EmployeeId id) const;
    // Locks: employees_mutex_ (unique), then timesheets_mutex_ (unique)
    bool removeEmployee(EmployeeId id);
    // Locks: employees_mutex_ (shared)
    std::size_t employeeCount() const;

    // Locks: employees_mutex_ (shared), then timesheets_mutex_ (unique)
    bool submitHours(EmployeeId id, double hours);
    // Locks: employees_mutex_ (shared), then timesheets_mutex_ (unique)
    bool setTimeSheet(const TimeSheet& sheet);
    // Locks: timesheets_mutex_ (unique)
    bool approveTimeSheet(EmployeeId id);
    // Locks: timesheets_mutex_ (unique)
    bool resetTimeSheet(EmployeeId id);
    // Locks: timesheets_mutex_ (unique)
    void resetAllTimeSheets();
    // Locks: timesheets_mutex_ (shared)
    std::optional<TimeSheet> getTimeSheet(EmployeeId id) const;
    // Locks: timesheets_mutex_ (shared)
    std::size_t timeSheetCount() const;

    // Locks: employees_mutex_ (unique), then timesheets_mutex_ (unique)
    void addEmployeeWithTimeSheet(const Employee& employee, const TimeSheet& sheet);

    // Locks: timesheets_mutex_ (shared)
    std::unordered_map<EmployeeId, TimeSheet> snapshotTimeSheets() const;
    // Locks: employees_mutex_ (shared), then timesheets_mutex_ (shared)
    PayrollSnapshot snapshotForPayroll() const;

private:
    mutable std::shared_mutex employees_mutex_;
    std::unordered_map<EmployeeId, Employee> employees_;

    mutable std::shared_mutex timesheets_mutex_;
    std::unordered_map<EmployeeId, TimeSheet> timesheets_;
};

}  // namespace thread_lightly
