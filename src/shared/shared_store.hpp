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

// Thread-safe storage for employee records and time sheets.
//
// Locking rules:
// 1. Fixed lock order: always acquire employees_mutex_ before timesheets_mutex_.
// 2. Callers must release any queue lock before calling into SharedStore.
// 3. Reads and snapshots return copies so no caller holds references after unlocking.
class SharedStore {
public:
    SharedStore() = default;
    ~SharedStore() = default;

    // std::shared_mutex is neither copyable nor movable.
    SharedStore(const SharedStore&) = delete;
    SharedStore& operator=(const SharedStore&) = delete;
    SharedStore(SharedStore&&) = delete;
    SharedStore& operator=(SharedStore&&) = delete;

    // Employee operations
    void upsertEmployee(const Employee& employee);
    std::optional<Employee> getEmployee(EmployeeId id) const;
    bool removeEmployee(EmployeeId id);
    std::size_t employeeCount() const;

    // Time sheet operations
    // Adds raw hours to the employee's time sheet (returns false if employee missing or hours invalid).
    bool submitHours(EmployeeId id, double hours);
    // Replaces the employee's time sheet (returns false if employee missing or hours invalid).
    bool setTimeSheet(const TimeSheet& sheet);
    bool approveTimeSheet(EmployeeId id);
    bool resetTimeSheet(EmployeeId id);
    void resetAllTimeSheets();
    std::optional<TimeSheet> getTimeSheet(EmployeeId id) const;
    std::size_t timeSheetCount() const;

    // Inserts or updates both records together in a single locked operation.
    void addEmployeeWithTimeSheet(const Employee& employee, const TimeSheet& sheet);

    // Consistent snapshots for payroll: shared lock, copy, release before returning.
    std::unordered_map<EmployeeId, TimeSheet> snapshotTimeSheets() const;
    PayrollSnapshot snapshotForPayroll() const;

private:
    mutable std::shared_mutex employees_mutex_;
    std::unordered_map<EmployeeId, Employee> employees_;

    mutable std::shared_mutex timesheets_mutex_;
    std::unordered_map<EmployeeId, TimeSheet> timesheets_;
};

}  // namespace thread_lightly
