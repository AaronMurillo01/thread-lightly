#include "client_sim.hpp"

#include <algorithm>
#include <random>
#include <thread>

namespace thread_lightly::hr {

namespace {

void recordRequestType(ClientSimStats& stats, HrRequestType type) {
    switch (type) {
        case HrRequestType::SUBMIT_HOURS:
            stats.submit_hours_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrRequestType::VIEW_TIMESHEET:
            stats.view_timesheet_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrRequestType::GET_EMPLOYEE_INFO:
            stats.get_employee_info_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrRequestType::APPROVE_TIMESHEET:
            stats.approve_timesheet_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrRequestType::RUN_PAYROLL:
            stats.run_payroll_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrRequestType::RESET_ALL_TIMESHEETS:
            stats.reset_all_count.fetch_add(1, std::memory_order_relaxed);
            break;
    }
}

void recordResponse(ClientSimStats& stats, const HrResponse& resp) {
    stats.total_requests.fetch_add(1, std::memory_order_relaxed);
    switch (resp.status) {
        case HrStatus::OK:
            stats.ok_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrStatus::INVALID_INPUT:
            stats.invalid_input_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrStatus::NOT_FOUND:
            stats.not_found_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrStatus::UNAUTHORIZED:
            stats.unauthorized_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrStatus::UNAPPROVED_ENTRIES:
            stats.unapproved_entries_count.fetch_add(1, std::memory_order_relaxed);
            break;
        case HrStatus::INTERNAL_ERROR:
            stats.internal_error_count.fetch_add(1, std::memory_order_relaxed);
            break;
    }

    if (resp.payroll.has_value()) {
        stats.payroll_reports_returned.fetch_add(1, std::memory_order_relaxed);
        double prev = stats.total_payroll_gross_observed.load(std::memory_order_relaxed);
        while (!stats.total_payroll_gross_observed.compare_exchange_weak(
            prev,
            prev + resp.payroll->total_gross_pay,
            std::memory_order_relaxed,
            std::memory_order_relaxed)) {
        }
    }
}

std::uint64_t nextRequestId(std::atomic<std::uint64_t>& counter) {
    return counter.fetch_add(1, std::memory_order_relaxed) + 1;
}

}  // namespace

void runClientSimulation(
    const ClientSimConfig& config,
    const RequestSink& sink,
    ClientSimStats& stats) {
    const int emp_count = std::max(1, config.employee_count);
    std::atomic<std::uint64_t> request_seq{0};
    std::vector<std::thread> threads;
    threads.reserve(
        static_cast<std::size_t>(std::max(0, config.employee_threads) +
                                std::max(0, config.manager_threads)));

    for (int t = 0; t < config.employee_threads; ++t) {
        threads.emplace_back([&, t]() {
            std::mt19937 rng(config.seed + static_cast<std::uint32_t>(t * 97 + 1));
            std::uniform_int_distribution<int> id_dist(1, emp_count);
            std::uniform_int_distribution<int> pct_dist(0, 99);
            std::uniform_int_distribution<int> half_hours_dist(1, 16);

            const EmployeeId self_id = (t % emp_count) + 1;

            for (std::size_t i = 0; i < config.requests_per_employee; ++i) {
                HrRequest req;
                req.request_id = nextRequestId(request_seq);
                req.actor_role = ActorRole::EMPLOYEE;
                req.actor_id = self_id;

                const int roll = pct_dist(rng);
                if (roll < 55) {
                    req.type = HrRequestType::SUBMIT_HOURS;
                    req.target_employee_id = self_id;
                    req.hours = static_cast<double>(half_hours_dist(rng)) * 0.5;
                    req.replace_hours = false;
                } else if (roll < 85) {
                    req.type = HrRequestType::VIEW_TIMESHEET;
                    req.target_employee_id = self_id;
                } else if (roll < 96 || !config.include_unauthorized_probes) {
                    req.type = HrRequestType::GET_EMPLOYEE_INFO;
                    req.target_employee_id = self_id;
                } else {
                    // Intentional cross-employee read to exercise UNAUTHORIZED checks.
                    req.type = HrRequestType::VIEW_TIMESHEET;
                    EmployeeId other_id = id_dist(rng);
                    if (other_id == self_id) {
                        other_id = (self_id % emp_count) + 1;
                    }
                    req.target_employee_id = other_id;
                }

                recordRequestType(stats, req.type);
                const HrResponse resp = sink(req);
                recordResponse(stats, resp);
            }
        });
    }

    for (int m = 0; m < config.manager_threads; ++m) {
        threads.emplace_back([&, m]() {
            std::mt19937 rng(config.seed + 50000U + static_cast<std::uint32_t>(m * 131 + 7));
            std::uniform_int_distribution<int> id_dist(1, emp_count);
            std::uniform_int_distribution<int> pct_dist(0, 99);

            const EmployeeId manager_id = 10000 + m + 1;

            for (std::size_t i = 0; i < config.requests_per_manager; ++i) {
                HrRequest req;
                req.request_id = nextRequestId(request_seq);
                req.actor_role = ActorRole::MANAGER;
                req.actor_id = manager_id;

                const int roll = pct_dist(rng);
                if (roll < 45) {
                    req.type = HrRequestType::VIEW_TIMESHEET;
                    req.target_employee_id = id_dist(rng);
                } else if (roll < 80) {
                    req.type = HrRequestType::APPROVE_TIMESHEET;
                    req.target_employee_id = id_dist(rng);
                } else if (roll < 92) {
                    req.type = HrRequestType::GET_EMPLOYEE_INFO;
                    req.target_employee_id = id_dist(rng);
                } else if (config.trigger_payroll_runs) {
                    req.type = HrRequestType::RUN_PAYROLL;
                    req.target_employee_id = 0;
                } else {
                    req.type = HrRequestType::VIEW_TIMESHEET;
                    req.target_employee_id = id_dist(rng);
                }

                recordRequestType(stats, req.type);
                const HrResponse resp = sink(req);
                recordResponse(stats, resp);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }
}

}