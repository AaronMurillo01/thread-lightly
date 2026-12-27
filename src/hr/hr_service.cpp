#include "hr_service.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace thread_lightly::hr {

namespace {

bool isValidHours(double hours) {
    return std::isfinite(hours) && hours >= 0.0;
}

bool isValidId(EmployeeId id) {
    return id > 0;
}

HrResponse makeResponse(
    const HrRequest& req,
    HrStatus status,
    std::string message) {
    HrResponse resp;
    resp.request_id = req.request_id;
    resp.status = status;
    resp.message = std::move(message);
    return resp;
}

bool canAccessEmployee(const HrRequest& req, EmployeeId target_id) {
    if (req.actor_role == ActorRole::MANAGER || req.actor_role == ActorRole::SYSTEM) {
        return true;
    }
    return req.actor_role == ActorRole::EMPLOYEE &&
           isValidId(req.actor_id) &&
           req.actor_id == target_id;
}

bool canManagePayroll(const HrRequest& req) {
    return req.actor_role == ActorRole::MANAGER || req.actor_role == ActorRole::SYSTEM;
}

}  // namespace

PayrollReport calculatePayroll(
    const PayrollSnapshot& snapshot,
    const PayrollConfig& config) {
    PayrollReport report;

    const double tax_rate = std::max(
        0.0,
        config.federal_tax_rate + config.state_tax_rate + config.fica_tax_rate);
    const double reg_cap = std::max(0.0, config.regular_hours_cap);
    const double ot_mult = std::max(1.0, config.overtime_multiplier);

    report.lines.reserve(snapshot.employees.size());

    for (const auto& [id, emp] : snapshot.employees) {
        TimeSheet sheet{id, 0.0, false, 0};
        if (auto it = snapshot.timesheets.find(id); it != snapshot.timesheets.end()) {
            sheet = it->second;
        }

        const double hours = isValidHours(sheet.hours_worked) ? sheet.hours_worked : 0.0;
        const double regular_hours = std::min(hours, reg_cap);
        const double overtime_hours = std::max(0.0, hours - reg_cap);
        const double rate = isValidHours(emp.hourly_rate) ? emp.hourly_rate : 0.0;

        const double gross_pay =
            (regular_hours * rate) + (overtime_hours * rate * ot_mult);

        const bool counts_for_net =
            !config.require_approved_for_net_pay || sheet.approved;
        const double withholdings = counts_for_net ? (gross_pay * tax_rate) : 0.0;
        const double net_pay = counts_for_net ? (gross_pay - withholdings) : 0.0;

        if (!sheet.approved) {
            ++report.unapproved_count;
        }

        EmployeePayrollLine line;
        line.employee_id = id;
        line.employee_name = emp.name;
        line.approved = sheet.approved;
        line.sheet_version = sheet.version;
        line.hours_worked = hours;
        line.regular_hours = regular_hours;
        line.overtime_hours = overtime_hours;
        line.gross_pay = gross_pay;
        line.withholdings = withholdings;
        line.net_pay = net_pay;

        report.total_gross_pay += gross_pay;
        report.total_withholdings += withholdings;
        report.total_net_pay += net_pay;
        report.lines.push_back(std::move(line));
    }

    report.employee_count = report.lines.size();
    return report;
}

HrService::HrService(SharedStore& store, PayrollConfig config)
    : store_(store), config_(config) {}

HrResponse HrService::handleRequest(const HrRequest& request) {
    switch (request.type) {
        case HrRequestType::SUBMIT_HOURS:
            return handleSubmitHours(request);
        case HrRequestType::VIEW_TIMESHEET:
            return handleViewTimeSheet(request);
        case HrRequestType::GET_EMPLOYEE_INFO:
            return handleGetEmployeeInfo(request);
        case HrRequestType::APPROVE_TIMESHEET:
            return handleApproveTimeSheet(request);
        case HrRequestType::RUN_PAYROLL:
            return handleRunPayroll(request);
        case HrRequestType::RESET_ALL_TIMESHEETS:
            return handleResetAllTimeSheets(request);
    }
    return makeResponse(request, HrStatus::INVALID_INPUT, "Unknown request type.");
}

HrResponse HrService::handleSubmitHours(const HrRequest& request) {
    if (!isValidId(request.target_employee_id) || !isValidHours(request.hours)) {
        return makeResponse(request, HrStatus::INVALID_INPUT, "Invalid employee ID or hours.");
    }
    if (!canAccessEmployee(request, request.target_employee_id)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Employee cannot modify another employee's timesheet.");
    }
    if (request.replace_hours && !canManagePayroll(request)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Only managers or system actors may replace timesheets directly.");
    }

    if (!store_.getEmployee(request.target_employee_id).has_value()) {
        return makeResponse(request, HrStatus::NOT_FOUND, "Employee not found.");
    }

    const bool ok = request.replace_hours
        ? store_.setTimeSheet(TimeSheet{request.target_employee_id, request.hours, false, 0})
        : store_.submitHours(request.target_employee_id, request.hours);

    if (!ok) {
        return makeResponse(request, HrStatus::INTERNAL_ERROR, "Failed to update timesheet.");
    }

    auto resp = makeResponse(request, HrStatus::OK, "Timesheet updated.");
    if (auto sheet = store_.getTimeSheet(request.target_employee_id); sheet.has_value()) {
        resp.timesheets.push_back(*sheet);
    }
    return resp;
}

HrResponse HrService::handleViewTimeSheet(const HrRequest& request) const {
    if (!isValidId(request.target_employee_id)) {
        return makeResponse(request, HrStatus::INVALID_INPUT, "Invalid employee ID.");
    }
    if (!canAccessEmployee(request, request.target_employee_id)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Employee cannot view another employee's timesheet.");
    }

    auto sheet = store_.getTimeSheet(request.target_employee_id);
    if (!sheet.has_value()) {
        if (!store_.getEmployee(request.target_employee_id).has_value()) {
            return makeResponse(request, HrStatus::NOT_FOUND, "Employee not found.");
        }
        auto resp = makeResponse(request, HrStatus::OK, "No timesheet entries yet.");
        return resp;
    }

    auto resp = makeResponse(request, HrStatus::OK, "Timesheet retrieved.");
    resp.timesheets.push_back(*sheet);
    return resp;
}

HrResponse HrService::handleGetEmployeeInfo(const HrRequest& request) const {
    if (!isValidId(request.target_employee_id)) {
        return makeResponse(request, HrStatus::INVALID_INPUT, "Invalid employee ID.");
    }
    if (!canAccessEmployee(request, request.target_employee_id)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Employee cannot view another employee's record.");
    }

    auto emp = store_.getEmployee(request.target_employee_id);
    if (!emp.has_value()) {
        return makeResponse(request, HrStatus::NOT_FOUND, "Employee not found.");
    }

    auto resp = makeResponse(request, HrStatus::OK, "Employee retrieved.");
    resp.employee = *emp;
    return resp;
}

HrResponse HrService::handleApproveTimeSheet(const HrRequest& request) {
    if (!isValidId(request.target_employee_id)) {
        return makeResponse(request, HrStatus::INVALID_INPUT, "Invalid employee ID.");
    }
    if (!canManagePayroll(request)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Only managers or system actors may approve timesheets.");
    }

    if (!store_.approveTimeSheet(request.target_employee_id)) {
        return makeResponse(request, HrStatus::NOT_FOUND, "Timesheet not found.");
    }

    auto resp = makeResponse(request, HrStatus::OK, "Timesheet approved.");
    if (auto sheet = store_.getTimeSheet(request.target_employee_id); sheet.has_value()) {
        resp.timesheets.push_back(*sheet);
    }
    return resp;
}

HrResponse HrService::handleRunPayroll(const HrRequest& request) {
    if (!canManagePayroll(request)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Only managers or system actors may run payroll.");
    }

    // Snapshot locks briefly and copies; payroll math runs outside store locks.
    const PayrollSnapshot snapshot = store_.snapshotForPayroll();
    PayrollReport report = calculatePayroll(snapshot, config_);

    HrStatus status = HrStatus::OK;
    std::string message = "Payroll calculated from snapshot.";
    if (config_.require_approved_for_net_pay && report.unapproved_count > 0) {
        status = HrStatus::UNAPPROVED_ENTRIES;
        message = "Payroll calculated with unapproved timesheets; net pay zeroed for unapproved rows.";
    }

    if (config_.reset_after_payroll) {
        store_.resetAllTimeSheets();
        message += " All timesheets reset.";
    }

    auto resp = makeResponse(request, status, std::move(message));
    resp.payroll = std::move(report);
    return resp;
}

HrResponse HrService::handleResetAllTimeSheets(const HrRequest& request) {
    if (!canManagePayroll(request)) {
        return makeResponse(
            request,
            HrStatus::UNAUTHORIZED,
            "Only managers or system actors may reset timesheets.");
    }

    store_.resetAllTimeSheets();
    return makeResponse(request, HrStatus::OK, "All timesheets reset.");
}

}