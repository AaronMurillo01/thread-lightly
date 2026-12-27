
#include "client_sim.hpp"
#include "hr_service.hpp"
#include "thread_pool_request_sink.hpp"

#include "shared_store.hpp"
#include "employee.hpp"

#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace thread_lightly;
using namespace thread_lightly::hr;

struct BenchmarkResult {
    int worker_count;
    std::uint64_t completed_requests;
    std::uint64_t internal_errors;
    std::uint64_t unapproved_responses;
    std::uint64_t payroll_requests;
    std::uint64_t payroll_reports;
    double elapsed_seconds;
    double requests_per_second;
};

BenchmarkResult runBenchmark(int worker_count) {
    SharedStore store;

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

    for (int id = 10001; id <= 10002; ++id) {
        store.upsertEmployee(Employee{
            id,
            "Manager " + std::to_string(id),
            "Management",
            35.00,
            true
        });
    }

    HrService service(store);

    ThreadPool pool(worker_count, 100);

    RequestSink sink = makeThreadPoolRequestSink(service, pool);

    ClientSimConfig config;
    config.employee_count = employee_count;
    config.employee_threads = 4;
    config.manager_threads = 2;
    config.requests_per_employee = 10000;
    config.requests_per_manager = 25000;
    config.include_unauthorized_probes = true;
    config.trigger_payroll_runs = true;

    ClientSimStats stats;

    const auto expected_requests =
        config.employee_threads * config.requests_per_employee +
        config.manager_threads * config.requests_per_manager;

    std::cout << "\n----------------------------------------\n";
    std::cout << "Testing with " << worker_count << " worker(s)\n";
    std::cout << "Expected requests: " << expected_requests << '\n';

    const auto start = std::chrono::steady_clock::now();

    runClientSimulation(config, sink, stats);

    // All client requests have finished before shutting down the pool.
    pool.shutdown();

    const auto end = std::chrono::steady_clock::now();

    const double elapsed_seconds =
        std::chrono::duration<double>(end - start).count();

    const auto completed = stats.total_requests.load();
    const auto internal_errors = stats.internal_error_count.load();
    const auto unapproved = stats.unapproved_entries_count.load();
    const auto payroll_requests = stats.run_payroll_count.load();
    const auto payroll_reports = stats.payroll_reports_returned.load();

    const double requests_per_second =
        elapsed_seconds > 0.0
            ? static_cast<double>(completed) / elapsed_seconds
            : 0.0;

    std::cout << "Completed requests: " << completed << '\n';
    std::cout << "Internal errors: " << internal_errors << '\n';
    std::cout << "Unapproved payroll responses: " << unapproved << '\n';
    std::cout << "Payroll requests: " << payroll_requests << '\n';
    std::cout << "Payroll reports returned: " << payroll_reports << '\n';

    std::cout << "Elapsed time: " << std::fixed
              << std::setprecision(3)
              << elapsed_seconds << " seconds\n";

    std::cout << "Requests per second: " << std::fixed
              << std::setprecision(2)
              << requests_per_second << '\n';

    if (completed != static_cast<std::uint64_t>(expected_requests)) {
        throw std::runtime_error("Not all expected requests completed.");
    }

    if (internal_errors != 0) {
        throw std::runtime_error(
            "Internal errors occurred during the benchmark."
        );
    }

    if (payroll_requests != payroll_reports) {
        throw std::runtime_error(
            "Some payroll requests did not return reports."
        );
    }

    if (payroll_requests == 0) {
        throw std::runtime_error(
            "No payroll requests were executed."
        );
    }

    std::cout << "Result: PASSED\n";

    return BenchmarkResult{
        worker_count,
        completed,
        internal_errors,
        unapproved,
        payroll_requests,
        payroll_reports,
        elapsed_seconds,
        requests_per_second
    };
}

int main() {
    const std::vector<int> worker_counts = {1, 2, 4, 8};
    constexpr int runs_per_configuration = 3;

    std::cout << "========================================\n";
    std::cout << " THREAD LIGHTLY - HR AND PAYROLL SCALING\n";
    std::cout << "========================================\n";
    std::cout << "Workload: 90,000 requests per run\n";
    std::cout << "Queue capacity: 100\n";
    std::cout << "Employee client threads: 4\n";
    std::cout << "Manager client threads: 2\n";
    std::cout << "Payroll runs: ENABLED\n";
    std::cout << "Runs per worker configuration: "
              << runs_per_configuration << '\n';

    struct AverageResult {
        int worker_count;
        double average_elapsed;
        double average_throughput;
    };

    std::vector<AverageResult> averages;

    try {
        for (int workers : worker_counts) {
            double total_elapsed = 0.0;
            double total_throughput = 0.0;

            std::cout << "\n========================================\n";
            std::cout << "Testing with " << workers << " worker(s)\n";
            std::cout << "========================================\n";

            for (int run = 1; run <= runs_per_configuration; ++run) {
                std::cout << "\nRun " << run << " of "
                          << runs_per_configuration << '\n';

                BenchmarkResult result = runBenchmark(workers);

                total_elapsed += result.elapsed_seconds;
                total_throughput += result.requests_per_second;
            }

            const double average_elapsed =
                total_elapsed / runs_per_configuration;

            const double average_throughput =
                total_throughput / runs_per_configuration;

            averages.push_back({
                workers,
                average_elapsed,
                average_throughput
            });

            std::cout << "\nAverage for " << workers << " worker(s):\n";
            std::cout << "Elapsed time: " << std::fixed
                      << std::setprecision(3)
                      << average_elapsed << " seconds\n";

            std::cout << "Requests per second: " << std::fixed
                      << std::setprecision(2)
                      << average_throughput << '\n';
        }
    }
    catch (const std::exception& ex) {
        std::cerr << "\nBENCHMARK FAILED: " << ex.what() << '\n';
        return 1;
    }

    std::cout << "\n========================================\n";
    std::cout << " HR AND PAYROLL SCALING SUMMARY\n";
    std::cout << "========================================\n";

    std::cout << std::left
              << std::setw(12) << "Workers"
              << std::setw(20) << "Avg elapsed (sec)"
              << std::setw(22) << "Avg requests/sec"
              << '\n';

    std::cout << "----------------------------------------\n";

    for (const auto& result : averages) {
        std::cout << std::left
                  << std::setw(12) << result.worker_count
                  << std::setw(20) << std::fixed
                  << std::setprecision(3)
                  << result.average_elapsed
                  << std::setw(22) << std::fixed
                  << std::setprecision(2)
                  << result.average_throughput
                  << '\n';
    }

    std::cout << "========================================\n";
    std::cout << "All HR and payroll scaling tests passed!\n";

    return 0;
}
