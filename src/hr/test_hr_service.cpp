#include "client_sim.hpp"
#include "hr_service.hpp"
#include "shared_store.hpp"

#include <iomanip>
#include <cassert>
#include <cmath>
#include <iostream>

using thread_lightly::Employee;
using thread_lightly::PayrollSnapshot;
using thread_lightly::SharedStore;
using thread_lightly::TimeSheet;
using namespace thread_lightly::hr;

namespace {

bool nearlyEqual(double a, double b, double eps = 1e-6) {
    return std::fabs(a - b) <= eps;
}

void testOvertimeAndPayrollMath() {
    PayrollSnapshot snap;

    snap.employees[1] = Employee{1, "RegularEmp", "Ops", 20.0, false};
    snap.employees[2] = Employee{2, "OvertimeEmp", "Eng", 40.0, false};

    snap.timesheets[1] = TimeSheet{1, 35.0, true, 1};
    snap.timesheets[2] = TimeSheet{2, 46.0, true, 2};

    PayrollConfig cfg;
    PayrollReport report = calculatePayroll(snap, cfg);

    // Verify payroll calculations.
    assert(report.employee_count == 2);
    assert(report.unapproved_count == 0);
    assert(nearlyEqual(report.total_gross_pay, 2660.00));
    assert(nearlyEqual(report.total_withholdings, 815.29));
    assert(nearlyEqual(report.total_net_pay, 1844.71));

    // Display individual employee calculations.
    std::cout << "\nPayroll Calculation Test\n";
    std::cout << "----------------------------------------\n";

    std::cout << std::fixed << std::setprecision(2);

    std::cout << "Employee 1: RegularEmp\n";
    std::cout << "  Hourly rate:       $20.00\n";
    std::cout << "  Hours worked:      35.00\n";
    std::cout << "  Gross pay:         $700.00\n\n";

    std::cout << "Employee 2: OvertimeEmp\n";
    std::cout << "  Hourly rate:       $40.00\n";
    std::cout << "  Regular hours:     40.00\n";
    std::cout << "  Overtime hours:     6.00\n";
    std::cout << "  Overtime rate:     $60.00\n";
    std::cout << "  Gross pay:       $1,960.00\n\n";

    std::cout << "Payroll Summary\n";
    std::cout << "  Employees:          " << report.employee_count << '\n';
    std::cout << "  Total gross pay:  $" << report.total_gross_pay << '\n';
    std::cout << "  Withholdings:     $" << report.total_withholdings << '\n';
    std::cout << "  Total net pay:    $" << report.total_net_pay << '\n';
    std::cout << "----------------------------------------\n";
}

void testRolesValidationAndApproval() {
    SharedStore store;
    store.addEmployeeWithTimeSheet(
        Employee{1, "Alice", "Ops", 30.0, false},
        TimeSheet{1, 0.0, false, 0});
    store.addEmployeeWithTimeSheet(
        Employee{2, "Bob", "Ops", 35.0, false},
        TimeSheet{2, 0.0, false, 0});

    HrService service(store);

    // Employee cannot view or submit for another employee.
    HrRequest bad_view{1, ActorRole::EMPLOYEE, 1, HrRequestType::VIEW_TIMESHEET, 2, 0.0, false};
    assert(service.handleRequest(bad_view).status == HrStatus::UNAUTHORIZED);

    HrRequest bad_submit{2, ActorRole::EMPLOYEE, 1, HrRequestType::SUBMIT_HOURS, 2, 4.0, false};
    assert(service.handleRequest(bad_submit).status == HrStatus::UNAUTHORIZED);

    // Employee cannot approve timesheets or run payroll.
    HrRequest bad_approve{3, ActorRole::EMPLOYEE, 1, HrRequestType::APPROVE_TIMESHEET, 1, 0.0, false};
    assert(service.handleRequest(bad_approve).status == HrStatus::UNAUTHORIZED);

    HrRequest bad_payroll{4, ActorRole::EMPLOYEE, 1, HrRequestType::RUN_PAYROLL, 0, 0.0, false};
    assert(service.handleRequest(bad_payroll).status == HrStatus::UNAUTHORIZED);

    // Invalid hours rejected.
    HrRequest neg_hours{5, ActorRole::EMPLOYEE, 1, HrRequestType::SUBMIT_HOURS, 1, -3.0, false};
    assert(service.handleRequest(neg_hours).status == HrStatus::INVALID_INPUT);

    // Valid submit accumulates and clears approval.
    HrRequest sub1{6, ActorRole::EMPLOYEE, 1, HrRequestType::SUBMIT_HOURS, 1, 8.0, false};
    auto r1 = service.handleRequest(sub1);
    assert(r1.status == HrStatus::OK);
    assert(r1.timesheets.size() == 1);
    assert(nearlyEqual(r1.timesheets[0].hours_worked, 8.0));
    assert(!r1.timesheets[0].approved);

    // Manager approves, then payroll succeeds.
    HrRequest approve{7, ActorRole::MANAGER, 99, HrRequestType::APPROVE_TIMESHEET, 1, 0.0, false};
    assert(service.handleRequest(approve).status == HrStatus::OK);

    HrRequest payroll{8, ActorRole::MANAGER, 99, HrRequestType::RUN_PAYROLL, 0, 0.0, false};
    auto rp = service.handleRequest(payroll);
    assert(rp.status == HrStatus::OK);
    assert(rp.payroll.has_value());
    assert(rp.payroll->employee_count == 2);
}

void testConcurrentClientSimulation() {
    SharedStore store;
    constexpr int kEmployees = 25;
    for (int id = 1; id <= kEmployees; ++id) {
        store.addEmployeeWithTimeSheet(
            Employee{id, "Emp_" + std::to_string(id), "Ops", 25.0 + id, false},
            TimeSheet{id, 0.0, false, 0});
    }

    HrService service(store);
    ClientSimConfig cfg;
    cfg.employee_count = kEmployees;
    cfg.employee_threads = 4;
    cfg.manager_threads = 2;
    cfg.requests_per_employee = 200;
    cfg.requests_per_manager = 75;
    cfg.include_unauthorized_probes = true;
    cfg.trigger_payroll_runs = true;

    ClientSimStats stats;
    runClientSimulation(
        cfg,
        [&](const HrRequest& req) { return service.handleRequest(req); },
        stats);

    const std::uint64_t expected_total =
        static_cast<std::uint64_t>(cfg.employee_threads) * cfg.requests_per_employee +
        static_cast<std::uint64_t>(cfg.manager_threads) * cfg.requests_per_manager;

    assert(stats.total_requests.load() == expected_total);
    assert(stats.unauthorized_count.load() > 0);
    assert(stats.run_payroll_count.load() == stats.payroll_reports_returned.load());
    assert(stats.internal_error_count.load() == 0);
}

}  // namespace

int main() {
    testOvertimeAndPayrollMath();
    testRolesValidationAndApproval();
    testConcurrentClientSimulation();

    std::cout << "All HR service and client simulation tests passed.\n";
    return 0;
}