#pragma once

#include "hr_contract.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace thread_lightly::hr {

using RequestSink = std::function<HrResponse(const HrRequest&)>;

struct ClientSimConfig {
    int employee_count = 50;
    int employee_threads = 4;
    int manager_threads = 2;
    std::size_t requests_per_employee = 250;
    std::size_t requests_per_manager = 100;
    std::uint32_t seed = 2202026;
    bool include_unauthorized_probes = false;
    bool trigger_payroll_runs = true;
};

struct ClientSimStats {
    std::atomic<std::uint64_t> total_requests{0};
    std::atomic<std::uint64_t> ok_count{0};
    std::atomic<std::uint64_t> invalid_input_count{0};
    std::atomic<std::uint64_t> not_found_count{0};
    std::atomic<std::uint64_t> unauthorized_count{0};
    std::atomic<std::uint64_t> unapproved_entries_count{0};
    std::atomic<std::uint64_t> internal_error_count{0};

    std::atomic<std::uint64_t> submit_hours_count{0};
    std::atomic<std::uint64_t> view_timesheet_count{0};
    std::atomic<std::uint64_t> get_employee_info_count{0};
    std::atomic<std::uint64_t> approve_timesheet_count{0};
    std::atomic<std::uint64_t> run_payroll_count{0};
    std::atomic<std::uint64_t> reset_all_count{0};

    std::atomic<std::uint64_t> payroll_reports_returned{0};
    std::atomic<double> total_payroll_gross_observed{0.0};
};

// Runs simulated employee and manager client threads against sink.
void runClientSimulation(
    const ClientSimConfig& config,
    const RequestSink& sink,
    ClientSimStats& stats);

}