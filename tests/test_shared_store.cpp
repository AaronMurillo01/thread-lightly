#include "shared_store.hpp"

#include <cassert>
#include <iostream>
#include <limits>

using thread_lightly::Employee;
using thread_lightly::PayrollSnapshot;
using thread_lightly::SharedStore;
using thread_lightly::TimeSheet;

namespace {

void testEmployeeCrudAndDuplicates() {
    SharedStore store;
    assert(store.employeeCount() == 0);
    assert(!store.getEmployee(101).has_value());
    assert(!store.removeEmployee(101));

    Employee alice{101, "Alice", "Engineering", 45.0, false};
    store.upsertEmployee(alice);
    assert(store.employeeCount() == 1);

    auto fetched = store.getEmployee(101);
    assert(fetched.has_value());
    assert(fetched->id == 101);
    assert(fetched->name == "Alice");
    assert(fetched->department == "Engineering");
    assert(fetched->hourly_rate == 45.0);
    assert(!fetched->is_manager);

    // Same ID should overwrite in place instead of adding a duplicate entry.
    Employee alice_promoted{101, "Alice", "Management", 60.0, true};
    store.upsertEmployee(alice_promoted);
    assert(store.employeeCount() == 1);

    fetched = store.getEmployee(101);
    assert(fetched.has_value());
    assert(fetched->department == "Management");
    assert(fetched->hourly_rate == 60.0);
    assert(fetched->is_manager);

    assert(store.removeEmployee(101));
    assert(store.employeeCount() == 0);
    assert(!store.getEmployee(101).has_value());
    assert(!store.removeEmployee(101));
}

void testTimeSheetOperationsAndValidation() {
    SharedStore store;

    // Reject missing employees so orphan time sheets cannot be created.
    assert(!store.submitHours(999, 8.0));
    assert(!store.setTimeSheet(TimeSheet{999, 8.0, false, 0}));
    assert(!store.approveTimeSheet(999));
    assert(!store.resetTimeSheet(999));
    assert(!store.getTimeSheet(999).has_value());
    assert(store.timeSheetCount() == 0);

    store.upsertEmployee(Employee{1, "Bob", "Operations", 30.0, false});

    assert(!store.submitHours(1, -2.0));
    assert(!store.submitHours(1, std::numeric_limits<double>::quiet_NaN()));
    assert(!store.submitHours(1, std::numeric_limits<double>::infinity()));
    assert(!store.setTimeSheet(TimeSheet{1, -1.0, false, 0}));
    assert(!store.setTimeSheet(TimeSheet{1, std::numeric_limits<double>::quiet_NaN(), false, 0}));
    assert(store.timeSheetCount() == 0);

    assert(store.submitHours(1, 8.0));
    auto sheet = store.getTimeSheet(1);
    assert(sheet.has_value());
    assert(sheet->employee_id == 1);
    assert(sheet->hours_worked == 8.0);
    assert(!sheet->approved);
    assert(sheet->version == 1);

    assert(store.approveTimeSheet(1));
    sheet = store.getTimeSheet(1);
    assert(sheet.has_value());
    assert(sheet->approved);
    assert(sheet->version == 2);

    // New hours require fresh approval.
    assert(store.submitHours(1, 4.5));
    sheet = store.getTimeSheet(1);
    assert(sheet.has_value());
    assert(sheet->hours_worked == 12.5);
    assert(!sheet->approved);
    assert(sheet->version == 3);

    // Caller passes version 0, but stored version must still go up.
    assert(store.setTimeSheet(TimeSheet{1, 40.0, true, 0}));
    sheet = store.getTimeSheet(1);
    assert(sheet.has_value());
    assert(sheet->hours_worked == 40.0);
    assert(sheet->approved);
    assert(sheet->version == 4);

    assert(store.resetTimeSheet(1));
    sheet = store.getTimeSheet(1);
    assert(sheet.has_value());
    assert(sheet->hours_worked == 0.0);
    assert(!sheet->approved);
    assert(sheet->version == 5);
}

void testCombinedInsertRemoveAndResetAll() {
    SharedStore store;

    // Bad employee_id and negative hours should be normalized to keep the store valid.
    Employee emp1{10, "Cara", "HR", 35.0, true};
    TimeSheet raw1{999, -5.0, true, 0};
    store.addEmployeeWithTimeSheet(emp1, raw1);

    assert(store.employeeCount() == 1);
    assert(store.timeSheetCount() == 1);
    auto sheet1 = store.getTimeSheet(10);
    assert(sheet1.has_value());
    assert(sheet1->employee_id == 10);
    assert(sheet1->hours_worked == 0.0);
    assert(sheet1->version == 1);

    store.addEmployeeWithTimeSheet(
        Employee{10, "Cara", "HR", 38.0, true},
        TimeSheet{10, 42.0, true, 0});
    assert(store.employeeCount() == 1);
    assert(store.timeSheetCount() == 1);
    sheet1 = store.getTimeSheet(10);
    assert(sheet1.has_value());
    assert(sheet1->hours_worked == 42.0);
    assert(sheet1->approved);
    assert(sheet1->version == 2);

    store.addEmployeeWithTimeSheet(
        Employee{20, "Dan", "Finance", 40.0, false},
        TimeSheet{20, 36.5, true, 0});

    store.resetAllTimeSheets();
    auto s10 = store.getTimeSheet(10);
    auto s20 = store.getTimeSheet(20);
    assert(s10.has_value() && s10->hours_worked == 0.0 && !s10->approved && s10->version == 3);
    assert(s20.has_value() && s20->hours_worked == 0.0 && !s20->approved && s20->version == 2);

    // Deleting an employee also removes their time sheet so snapshots stay consistent.
    assert(store.removeEmployee(10));
    assert(!store.getEmployee(10).has_value());
    assert(!store.getTimeSheet(10).has_value());
    assert(store.employeeCount() == 1);
    assert(store.timeSheetCount() == 1);
}

void testSnapshotsAreIsolatedCopies() {
    SharedStore store;
    store.addEmployeeWithTimeSheet(
        Employee{1, "Eve", "IT", 50.0, false},
        TimeSheet{1, 40.0, true, 0});
    store.addEmployeeWithTimeSheet(
        Employee{2, "Frank", "IT", 55.0, true},
        TimeSheet{2, 45.0, false, 0});

    auto ts_snap = store.snapshotTimeSheets();
    PayrollSnapshot payroll_snap = store.snapshotForPayroll();

    assert(store.submitHours(1, 10.0));
    assert(store.removeEmployee(2));
    store.resetAllTimeSheets();

    assert(ts_snap.size() == 2);
    assert(ts_snap.at(1).hours_worked == 40.0);
    assert(ts_snap.at(1).approved);
    assert(ts_snap.at(2).hours_worked == 45.0);

    assert(payroll_snap.employees.size() == 2);
    assert(payroll_snap.timesheets.size() == 2);
    assert(payroll_snap.employees.at(1).hourly_rate == 50.0);
    assert(payroll_snap.employees.at(2).name == "Frank");
    assert(payroll_snap.timesheets.at(1).hours_worked == 40.0);
    assert(payroll_snap.timesheets.at(2).hours_worked == 45.0);
}

}  // namespace

int main() {
    testEmployeeCrudAndDuplicates();
    testTimeSheetOperationsAndValidation();
    testCombinedInsertRemoveAndResetAll();
    testSnapshotsAreIsolatedCopies();

    std::cout << "All SharedStore unit tests passed.\n";
    return 0;
}
