
#include "client_sim.hpp"
#include "hr_service.hpp"
#include "thread_pool_request_sink.hpp"
#include "shared_store.hpp"
#include "employee.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>

using namespace thread_lightly;
using namespace thread_lightly::hr;

int main() {
    // 1. Create shared storage.
    SharedStore store;

    // 2. Initialize employee records.
    constexpr int employee_count = 25;

    for (int id = 1; id <= employee_count; ++id) {
        store.upsertEmployee(Employee{
            id,
            "Employee " + std::to_string(id),
            "Department",
            25.00,
            false
        });
    }

    // 3. Initialize manager records.
    for (int id = 10001; id <= 10002; ++id) {
        store.upsertEmployee(Employee{
            id,
            "Manager " + std::to_string(id),
            "Management",
            35.00,
            true
        });
    }

    // 4. Create the HR service and worker pool.
    HrService service(store);
    ThreadPool pool(4, 100);

    // 5. Connect the client simulation to the thread pool.
    RequestSink sink = makeThreadPoolRequestSink(service, pool);

    // 6. Configure the simulated clients.
    ClientSimConfig config;
    config.employee_count = employee_count;
    config.employee_threads = 4;
    config.manager_threads = 2;
    config.requests_per_employee = 10000;
    config.requests_per_manager = 25000;
    config.include_unauthorized_probes = true;
    config.trigger_payroll_runs = true;

    ClientSimStats stats;

    // 7. Run the simulation.
    std::cout << "Starting HR and ThreadPool integration test...\n";

    runClientSimulation(config, sink, stats);

    // All client threads have finished. It is now safe to stop the pool.
    pool.shutdown();

    // 8. Collect results.
    const auto total = stats.total_requests.load();
    const auto ok = stats.ok_count.load();
    const auto invalid = stats.invalid_input_count.load();
    const auto not_found = stats.not_found_count.load();
    const auto unauthorized = stats.unauthorized_count.load();
    const auto unapproved = stats.unapproved_entries_count.load();
    const auto internal_errors = stats.internal_error_count.load();

    const auto expected_requests =
        config.employee_threads * config.requests_per_employee +
        config.manager_threads * config.requests_per_manager;

    const auto accounted_requests =
        ok + invalid + not_found + unauthorized +
        unapproved + internal_errors;

    // 9. Verify results.
    assert(total == expected_requests);
    assert(accounted_requests == total);
    assert(internal_errors == 0);
    assert(stats.run_payroll_count.load() ==
           stats.payroll_reports_returned.load());
    assert(stats.run_payroll_count.load() > 0);

    // 10. Display results.
    std::cout << "\nHR and ThreadPool integration test passed!\n";
    std::cout << "----------------------------------------\n";
    std::cout << "Expected requests: " << expected_requests << '\n';
    std::cout << "Completed requests: " << total << '\n';
    std::cout << "Successful: " << ok << '\n';
    std::cout << "Unauthorized: " << unauthorized << '\n';
    std::cout << "Not found: " << not_found << '\n';
    std::cout << "Invalid input: " << invalid << '\n';
    std::cout << "Unapproved entries: " << unapproved << '\n';
    std::cout << "Internal errors: " << internal_errors << '\n';
    std::cout << "Payroll requests: "
              << stats.run_payroll_count.load() << '\n';
    std::cout << "Payroll reports returned: "
              << stats.payroll_reports_returned.load() << '\n';
    std::cout << "Employees in SharedStore: "
              << store.employeeCount() << '\n';

    return 0;
}
