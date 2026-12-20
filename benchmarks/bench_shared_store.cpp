#include "shared_store.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <latch>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using thread_lightly::Employee;
using thread_lightly::EmployeeId;
using thread_lightly::PayrollSnapshot;
using thread_lightly::SharedStore;
using thread_lightly::TimeSheet;

namespace {

enum class RequestType {
    ViewEmployee,
    ViewTimeSheet,
    SubmitHours,
    ApproveTimeSheet,
    PayrollSnapshot,
};

struct Request {
    RequestType type = RequestType::ViewEmployee;
    EmployeeId employee_id = 1;
    double hours = 0.0;
};

struct WorkloadConfig {
    int employee_count = 150;
    std::size_t total_requests = 20000;
    std::uint32_t seed = 2202026;
};

struct BenchmarkResult {
    int threads = 1;
    std::size_t total_ops = 0;
    double elapsed_ms = 0.0;
    double throughput_ops_per_sec = 0.0;
    double avg_latency_us = 0.0;
    double p95_latency_us = 0.0;
};

// Reusable request handler signature so this harness can later plug into
// Mallory's queue/worker pool and Kearey's HR/payroll request router.
using RequestHandler = std::function<double(const Request&)>;

void seedStore(SharedStore& store, int employee_count) {
    for (int id = 1; id <= employee_count; ++id) {
        Employee emp{
            id,
            "Employee_" + std::to_string(id),
            (id % 4 == 0) ? "Engineering" : "Operations",
            25.0 + static_cast<double>(id % 35),
            (id % 10 == 0),
        };
        TimeSheet sheet{id, 32.0 + static_cast<double>(id % 16), false, 0};
        store.addEmployeeWithTimeSheet(emp, sheet);
    }
}

// Simulated Friday mix: 88% reads, 11% writes, 1% periodic payroll snapshots.
std::vector<Request> buildFridayWorkload(const WorkloadConfig& config) {
    std::vector<Request> requests;
    requests.reserve(config.total_requests);

    std::mt19937 rng(config.seed);
    std::uniform_int_distribution<int> id_dist(1, config.employee_count);
    std::uniform_int_distribution<int> pct_dist(0, 99);
    std::uniform_int_distribution<int> hours_dist(1, 8);

    for (std::size_t i = 0; i < config.total_requests; ++i) {
        Request req;
        req.employee_id = id_dist(rng);
        const int roll = pct_dist(rng);

        if (roll < 44) {
            req.type = RequestType::ViewEmployee;
        } else if (roll < 88) {
            req.type = RequestType::ViewTimeSheet;
        } else if (roll < 96) {
            req.type = RequestType::SubmitHours;
            req.hours = static_cast<double>(hours_dist(rng)) * 0.5;
        } else if (roll < 99) {
            req.type = RequestType::ApproveTimeSheet;
        } else {
            req.type = RequestType::PayrollSnapshot;
        }
        requests.push_back(req);
    }

    return requests;
}

// Formats a single employee or time sheet response outside the store locks.
double formatResponseWork(const std::string& label, EmployeeId id, double primary, double secondary) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2)
        << label << "|id=" << id << "|a=" << primary << "|b=" << secondary;
    const std::string payload = oss.str();
    return static_cast<double>(payload.size()) + primary;
}

// Runs regular, overtime, tax, and pay-stub formatting on the copied snapshot
// after all store locks have been released.
double calculatePayrollOnCopy(const PayrollSnapshot& snapshot) {
    constexpr double kRegularCap = 40.0;
    constexpr double kOvertimeMultiplier = 1.5;
    constexpr double kFederalTax = 0.18;
    constexpr double kStateTax = 0.05;
    constexpr double kFicaTax = 0.0765;

    double total_net_payroll = 0.0;
    for (const auto& [id, sheet] : snapshot.timesheets) {
        auto emp_it = snapshot.employees.find(id);
        if (emp_it == snapshot.employees.end()) {
            continue;
        }
        const double rate = emp_it->second.hourly_rate;
        const double regular = std::min(sheet.hours_worked, kRegularCap);
        const double overtime = std::max(0.0, sheet.hours_worked - kRegularCap);
        const double gross = (regular * rate) + (overtime * rate * kOvertimeMultiplier);
        const double withholdings = gross * (kFederalTax + kStateTax + kFicaTax);
        const double net = gross - withholdings;
        total_net_payroll += formatResponseWork(emp_it->second.name, id, gross, net);
    }
    return total_net_payroll;
}

double executeDirectOnStore(SharedStore& store, const Request& req) {
    switch (req.type) {
        case RequestType::ViewEmployee: {
            auto emp = store.getEmployee(req.employee_id);
            if (!emp) {
                return 0.0;
            }
            return formatResponseWork(emp->name, emp->id, emp->hourly_rate, emp->is_manager ? 1.0 : 0.0);
        }
        case RequestType::ViewTimeSheet: {
            auto sheet = store.getTimeSheet(req.employee_id);
            if (!sheet) {
                return 0.0;
            }
            const double regular = std::min(sheet->hours_worked, 40.0);
            const double overtime = std::max(0.0, sheet->hours_worked - 40.0);
            return formatResponseWork("timesheet", sheet->employee_id, regular, overtime);
        }
        case RequestType::SubmitHours:
            return store.submitHours(req.employee_id, req.hours) ? 1.0 : 0.0;
        case RequestType::ApproveTimeSheet:
            return store.approveTimeSheet(req.employee_id) ? 1.0 : 0.0;
        case RequestType::PayrollSnapshot: {
            PayrollSnapshot snap = store.snapshotForPayroll();
            return calculatePayrollOnCopy(snap);
        }
    }
    return 0.0;
}

BenchmarkResult runBenchmark(
    int thread_count,
    const std::vector<Request>& workload,
    const RequestHandler& handler) {
    using Clock = std::chrono::steady_clock;

    const std::size_t total_ops = workload.size();
    std::vector<std::vector<double>> per_thread_latencies(thread_count);
    std::vector<double> per_thread_sinks(thread_count, 0.0);

    // Pre-size latency vectors so memory allocation does not distort timing.
    const std::size_t base_chunk = total_ops / static_cast<std::size_t>(thread_count);
    const std::size_t remainder = total_ops % static_cast<std::size_t>(thread_count);
    for (int t = 0; t < thread_count; ++t) {
        const std::size_t count = base_chunk + (static_cast<std::size_t>(t) < remainder ? 1 : 0);
        per_thread_latencies[t].reserve(count);
    }

    auto run_slice = [&](int tid, std::size_t begin, std::size_t end) {
        auto& latencies = per_thread_latencies[tid];
        double local_sink = 0.0;
        for (std::size_t i = begin; i < end; ++i) {
            const auto op_start = Clock::now();
            local_sink += handler(workload[i]);
            const auto op_end = Clock::now();
            const double us =
                std::chrono::duration<double, std::micro>(op_end - op_start).count();
            latencies.push_back(us);
        }
        per_thread_sinks[tid] = local_sink;
    };

    Clock::time_point wall_start;
    Clock::time_point wall_end;

    if (thread_count == 1) {
        wall_start = Clock::now();
        run_slice(0, 0, total_ops);
        wall_end = Clock::now();
    } else {
        // Wait for all worker threads to spawn before starting the timer.
        std::latch ready_latch(thread_count);
        std::latch start_latch(1);

        std::vector<std::thread> workers;
        workers.reserve(thread_count);
        std::size_t offset = 0;
        for (int t = 0; t < thread_count; ++t) {
            const std::size_t count =
                base_chunk + (static_cast<std::size_t>(t) < remainder ? 1 : 0);
            const std::size_t begin = offset;
            const std::size_t end = offset + count;
            offset = end;

            workers.emplace_back([&, t, begin, end]() {
                ready_latch.count_down();
                start_latch.wait();
                run_slice(t, begin, end);
            });
        }

        ready_latch.wait();
        wall_start = Clock::now();
        start_latch.count_down();

        for (auto& worker : workers) {
            worker.join();
        }
        wall_end = Clock::now();
    }

    // Prevent the compiler from optimizing away handler return values.
    static std::atomic<double> sink_guard{0.0};
    double total_sink = 0.0;
    for (double val : per_thread_sinks) {
        total_sink += val;
    }
    sink_guard.store(total_sink, std::memory_order_relaxed);

    std::vector<double> all_latencies;
    all_latencies.reserve(total_ops);
    for (const auto& vec : per_thread_latencies) {
        all_latencies.insert(all_latencies.end(), vec.begin(), vec.end());
    }

    const double sum_us = std::accumulate(all_latencies.begin(), all_latencies.end(), 0.0);
    std::sort(all_latencies.begin(), all_latencies.end());
    const std::size_t p95_index =
        static_cast<std::size_t>(0.95 * static_cast<double>(all_latencies.size() - 1));

    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(wall_end - wall_start).count();
    const double elapsed_sec = elapsed_ms / 1000.0;

    BenchmarkResult result;
    result.threads = thread_count;
    result.total_ops = total_ops;
    result.elapsed_ms = elapsed_ms;
    result.throughput_ops_per_sec =
        elapsed_sec > 0.0 ? static_cast<double>(total_ops) / elapsed_sec : 0.0;
    result.avg_latency_us = sum_us / static_cast<double>(all_latencies.size());
    result.p95_latency_us = all_latencies[p95_index];
    return result;
}

void printTable(const std::vector<BenchmarkResult>& results) {
    const double baseline_throughput =
        results.empty() ? 1.0 : results.front().throughput_ops_per_sec;

    std::cout << "\n";
    std::cout << std::left << std::setw(9) << "Threads"
              << std::right << std::setw(11) << "Total Ops"
              << std::setw(14) << "Elapsed (ms)"
              << std::setw(20) << "Throughput (ops/s)"
              << std::setw(18) << "Avg Latency (us)"
              << std::setw(18) << "P95 Latency (us)"
              << std::setw(10) << "Speedup"
              << "\n";
    std::cout << std::string(100, '-') << "\n";

    std::cout << std::fixed;
    for (const auto& r : results) {
        const double speedup =
            baseline_throughput > 0.0 ? r.throughput_ops_per_sec / baseline_throughput : 0.0;
        std::cout << std::left << std::setw(9) << r.threads
                  << std::right << std::setw(11) << r.total_ops
                  << std::setw(14) << std::setprecision(2) << r.elapsed_ms
                  << std::setw(20) << std::setprecision(1) << r.throughput_ops_per_sec
                  << std::setw(18) << std::setprecision(2) << r.avg_latency_us
                  << std::setw(18) << std::setprecision(2) << r.p95_latency_us
                  << std::setw(9) << std::setprecision(2) << speedup << "x"
                  << "\n";
    }
    std::cout << "\n";
}

}  // namespace

int main() {
    const WorkloadConfig config;
    const std::vector<Request> workload = buildFridayWorkload(config);
    const std::vector<int> thread_counts = {1, 2, 4, 8};

    std::cout << "Thread Lightly - SharedStore Friday Load Benchmark\n";
    std::cout << "Employees: " << config.employee_count
              << " | Total ops per run: " << config.total_requests
              << " | Mix: 88% reads, 11% writes, 1% payroll snapshots\n";

    std::vector<BenchmarkResult> results;
    results.reserve(thread_counts.size());

    for (int threads : thread_counts) {
        // Fresh store per run so every thread count starts from the same state.
        SharedStore store;
        seedStore(store, config.employee_count);

        RequestHandler handler = [&store](const Request& req) {
            return executeDirectOnStore(store, req);
        };
        results.push_back(runBenchmark(threads, workload, handler));
    }

    printTable(results);
    return 0;
}
