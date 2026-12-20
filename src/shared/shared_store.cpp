#include "shared_store.hpp"

#include <cmath>
#include <mutex>

namespace thread_lightly {

namespace {

bool isValidHours(double hours) {
    return std::isfinite(hours) && hours >= 0.0;
}

}  // namespace

// Locks: employees_mutex_ (unique)
void SharedStore::upsertEmployee(const Employee& employee) {
    std::unique_lock emp_lock(employees_mutex_);
    employees_[employee.id] = employee;
}

// Locks: employees_mutex_ (shared)
std::optional<Employee> SharedStore::getEmployee(EmployeeId id) const {
    std::shared_lock emp_lock(employees_mutex_);
    auto it = employees_.find(id);
    if (it == employees_.end()) {
        return std::nullopt;
    }
    return it->second;
}

// Locks: employees_mutex_ (unique), then timesheets_mutex_ (unique)
bool SharedStore::removeEmployee(EmployeeId id) {
    // Employees first, then time sheets to keep the global lock order.
    std::unique_lock emp_lock(employees_mutex_);
    std::unique_lock ts_lock(timesheets_mutex_);

    timesheets_.erase(id);
    return employees_.erase(id) > 0;
}

// Locks: employees_mutex_ (shared)
std::size_t SharedStore::employeeCount() const {
    std::shared_lock emp_lock(employees_mutex_);
    return employees_.size();
}

// Locks: employees_mutex_ (shared), then timesheets_mutex_ (unique)
bool SharedStore::submitHours(EmployeeId id, double hours) {
    if (!isValidHours(hours)) {
        return false;
    }

    // Keep the shared employee lock across the write so the employee cannot
    // be deleted between the lookup and the time sheet update.
    std::shared_lock emp_lock(employees_mutex_);
    if (employees_.find(id) == employees_.end()) {
        return false;
    }

    std::unique_lock ts_lock(timesheets_mutex_);
    auto& sheet = timesheets_[id];
    sheet.employee_id = id;
    sheet.hours_worked += hours;
    sheet.approved = false;
    ++sheet.version;
    return true;
}

// Locks: employees_mutex_ (shared), then timesheets_mutex_ (unique)
bool SharedStore::setTimeSheet(const TimeSheet& sheet) {
    if (!isValidHours(sheet.hours_worked)) {
        return false;
    }

    std::shared_lock emp_lock(employees_mutex_);
    if (employees_.find(sheet.employee_id) == employees_.end()) {
        return false;
    }

    std::unique_lock ts_lock(timesheets_mutex_);
    auto& target = timesheets_[sheet.employee_id];
    const std::uint64_t next_version = target.version + 1;
    target = sheet;
    target.version = next_version;
    return true;
}

// Locks: timesheets_mutex_ (unique)
bool SharedStore::approveTimeSheet(EmployeeId id) {
    std::unique_lock ts_lock(timesheets_mutex_);
    auto it = timesheets_.find(id);
    if (it == timesheets_.end()) {
        return false;
    }
    it->second.approved = true;
    ++it->second.version;
    return true;
}

// Locks: timesheets_mutex_ (unique)
bool SharedStore::resetTimeSheet(EmployeeId id) {
    std::unique_lock ts_lock(timesheets_mutex_);
    auto it = timesheets_.find(id);
    if (it == timesheets_.end()) {
        return false;
    }
    it->second.hours_worked = 0.0;
    it->second.approved = false;
    ++it->second.version;
    return true;
}

// Locks: timesheets_mutex_ (unique)
void SharedStore::resetAllTimeSheets() {
    std::unique_lock ts_lock(timesheets_mutex_);
    for (auto& entry : timesheets_) {
        entry.second.hours_worked = 0.0;
        entry.second.approved = false;
        ++entry.second.version;
    }
}

// Locks: timesheets_mutex_ (shared)
std::optional<TimeSheet> SharedStore::getTimeSheet(EmployeeId id) const {
    std::shared_lock ts_lock(timesheets_mutex_);
    auto it = timesheets_.find(id);
    if (it == timesheets_.end()) {
        return std::nullopt;
    }
    return it->second;
}

// Locks: timesheets_mutex_ (shared)
std::size_t SharedStore::timeSheetCount() const {
    std::shared_lock ts_lock(timesheets_mutex_);
    return timesheets_.size();
}

// Locks: employees_mutex_ (unique), then timesheets_mutex_ (unique)
void SharedStore::addEmployeeWithTimeSheet(const Employee& employee, const TimeSheet& sheet) {
    // Fixed lock order so both maps change together without deadlock risk.
    std::unique_lock emp_lock(employees_mutex_);
    std::unique_lock ts_lock(timesheets_mutex_);

    employees_[employee.id] = employee;

    auto& target = timesheets_[employee.id];
    const std::uint64_t next_version = target.version + 1;
    target = sheet;
    target.employee_id = employee.id;
    if (!isValidHours(target.hours_worked)) {
        target.hours_worked = 0.0;
    }
    target.version = next_version;
}

// Locks: timesheets_mutex_ (shared)
std::unordered_map<EmployeeId, TimeSheet> SharedStore::snapshotTimeSheets() const {
    std::shared_lock ts_lock(timesheets_mutex_);
    // Copy while locked; RAII releases the lock before returning to the caller.
    return timesheets_;
}

// Locks: employees_mutex_ (shared), then timesheets_mutex_ (shared)
PayrollSnapshot SharedStore::snapshotForPayroll() const {
    // Fixed lock order so both copies match the same point in time.
    std::shared_lock emp_lock(employees_mutex_);
    std::shared_lock ts_lock(timesheets_mutex_);

    return PayrollSnapshot{employees_, timesheets_};
}

}  // namespace thread_lightly
