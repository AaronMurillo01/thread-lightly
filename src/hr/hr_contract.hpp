#pragma once

#include "employee.hpp"
#include "shared_store.hpp"
#include "timesheet.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace thread_lightly::hr {

enum class HrRequestType {
    SUBMIT_HOURS,
    VIEW_TIMESHEET,
    GET_EMPLOYEE_INFO,
    APPROVE_TIMESHEET,
    RUN_PAYROLL,
    RESET_ALL_TIMESHEETS
};

enum class ActorRole {
    EMPLOYEE,
    MANAGER,
    SYSTEM
};

enum class HrStatus {
    OK,
    INVALID_INPUT,
    NOT_FOUND,
    UNAUTHORIZED,
    UNAPPROVED_ENTRIES,
    INTERNAL_ERROR
};

struct PayrollConfig {
    double regular_hours_cap = 40.0;
    double overtime_multiplier = 1.5;
    double federal_tax_rate = 0.18;
    double state_tax_rate = 0.05;
    double fica_tax_rate = 0.0765;
    bool require_approved_for_net_pay = false;
    bool reset_after_payroll = false;
};

struct EmployeePayrollLine {
    EmployeeId employee_id = 0;
    std::string employee_name;
    bool approved = false;
    std::uint64_t sheet_version = 0;
    double hours_worked = 0.0;
    double regular_hours = 0.0;
    double overtime_hours = 0.0;
    double gross_pay = 0.0;
    double withholdings = 0.0;
    double net_pay = 0.0;
};

struct PayrollReport {
    std::size_t employee_count = 0;
    std::size_t unapproved_count = 0;
    double total_gross_pay = 0.0;
    double total_withholdings = 0.0;
    double total_net_pay = 0.0;
    std::vector<EmployeePayrollLine> lines;
};

struct HrRequest {
    std::uint64_t request_id = 0;
    ActorRole actor_role = ActorRole::EMPLOYEE;
    EmployeeId actor_id = 0;
    HrRequestType type = HrRequestType::VIEW_TIMESHEET;
    EmployeeId target_employee_id = 0;
    double hours = 0.0;
    bool replace_hours = false;
};

struct HrResponse {
    std::uint64_t request_id = 0;
    HrStatus status = HrStatus::OK;
    std::string message;
    std::optional<Employee> employee;
    std::vector<TimeSheet> timesheets;
    std::optional<PayrollReport> payroll;
};

}