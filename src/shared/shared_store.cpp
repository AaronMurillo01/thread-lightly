#include "shared_store.hpp"

#include <cmath>
#include <mutex>

namespace thread_lightly {

namespace {

bool isValidHours(double hours) {
    return std::isfinite(hours) && hours >= 0.0;
}

}  // namespace

void SharedStore::upsertEmployee(const Employee& employee) {
    std::unique_lock emp_lock(employees_mutex_);
    employees_[employee.id] = employee;
}

std::optional<Employee> SharedStore::getEmployee(EmployeeId id) const {
    std::shared_lock emp_lock(employees_mutex_);
    auto it = employees_.find(id);
    if (it == employees_.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool SharedStore::removeEmployee(EmployeeId id) {
    // Keep global lock order (employees before time sheets) to prevent deadlocks.
    std::unique_lock emp_lock(employees_mutex_);
    std::unique_lock ts_lock(timesheets_mutex_);

    timesheets_.erase(id);
    return employees_.erase(id) > 0;
}

std::size_t SharedStore::employeeCount() const {
    std::shared_lock emp_lock(employees_mutex_);
    return employees_.size();
}

bool SharedStore::submitHours(EmployeeId id, double hours) {
    if (!isValidHours(hours)) {
        return false;
    }

    // Hold a shared lock on employees across the time sheet write so the
    // employee cannot be removed between the check and the insert/update.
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

void SharedStore::resetAllTimeSheets() {
    std::unique_lock ts_lock(timesheets_mutex_);
    for (auto& entry : timesheets_) {
        entry.second.hours_worked = 0.0;
        entry.second.approved = false;
        ++entry.second.version;
    }
}

std::optional<TimeSheet> SharedStore::getTimeSheet(EmployeeId id) const {
    std::shared_lock ts_lock(timesheets_mutex_);
    auto it = timesheets_.find(id);
    if (it == timesheets_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::size_t SharedStore::timeSheetCount() const {
    std::shared_lock ts_lock(timesheets_mutex_);
    return timesheets_.size();
}

void SharedStore::addEmployeeWithTimeSheet(const Employee& employee, const TimeSheet& sheet) {
    // Acquire both write locks in fixed order so both maps change together.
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

std::unordered_map<EmployeeId, TimeSheet> SharedStore::snapshotTimeSheets() const {
    std::shared_lock ts_lock(timesheets_mutex_);
    // Copy under the shared lock; RAII unlocks when this function exits.
    return timesheets_;
}

PayrollSnapshot SharedStore::snapshotForPayroll() const {
    // Take both shared locks in fixed order so both copies reflect one consistent moment.
    std::shared_lock emp_lock(employees_mutex_);
    std::shared_lock ts_lock(timesheets_mutex_);

    return PayrollSnapshot{employees_, timesheets_};
}

}  // namespace thread_lightly
