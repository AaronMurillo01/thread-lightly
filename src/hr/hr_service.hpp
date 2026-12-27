#pragma once

#include "hr_contract.hpp"
#include "shared_store.hpp"

namespace thread_lightly::hr {

// Pure calculation over a point-in-time snapshot so no store locks are held.
PayrollReport calculatePayroll(
    const PayrollSnapshot& snapshot,
    const PayrollConfig& config = {});

// Domain service wrapping SharedStore for HR, timesheet, and payroll requests.
class HrService {
public:
    explicit HrService(SharedStore& store, PayrollConfig config = {});

    HrResponse handleRequest(const HrRequest& request);

    const PayrollConfig& config() const noexcept { return config_; }
    void setConfig(PayrollConfig config) noexcept { config_ = config; }

private:
    HrResponse handleSubmitHours(const HrRequest& request);
    HrResponse handleViewTimeSheet(const HrRequest& request) const;
    HrResponse handleGetEmployeeInfo(const HrRequest& request) const;
    HrResponse handleApproveTimeSheet(const HrRequest& request);
    HrResponse handleRunPayroll(const HrRequest& request);
    HrResponse handleResetAllTimeSheets(const HrRequest& request);

    SharedStore& store_;
    PayrollConfig config_;
};

}