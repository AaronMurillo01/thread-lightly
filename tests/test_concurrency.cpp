#include "shared_store.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using thread_lightly::Employee;
using thread_lightly::EmployeeId;
using thread_lightly::PayrollSnapshot;
using thread_lightly::SharedStore;
using thread_lightly::TimeSheet;

namespace {

// Verifies an Employee record has no mixed fields from two different writes.
void assertEmployeeNotTorn(const Employee& emp) {
    // Format written by test: name = "Emp_<id>_<step>", department = "Dept_<step>",
    // hourly_rate = 20.0 + step, is_manager = (step % 2 == 0).
    const std::string prefix = "Emp_" + std::to_string(emp.id) + "_";
    assert(emp.name.rfind(prefix, 0) == 0);

    const int step = std::stoi(emp.name.substr(prefix.size()));
    assert(emp.department == "Dept_" + std::to_string(step));
    assert(emp.hourly_rate == 20.0 + static_cast<double>(step));
    assert(emp.is_manager == (step % 2 == 0));
}

// Verifies a TimeSheet record has no mixed fields from two different writes.
void assertTimeSheetNotTorn(EmployeeId expected_id, const TimeSheet& sheet) {
    // Format written by test: hours_worked = step * 1.0, approved = (step % 2 == 0).
    assert(sheet.employee_id == expected_id);
    assert(std::isfinite(sheet.hours_worked));
    assert(sheet.hours_worked >= 0.0);

    const int step = static_cast<int>(std::llround(sheet.hours_worked));
    assert(std::abs(sheet.hours_worked - static_cast<double>(step)) < 1e-9);
    assert(sheet.approved == (step % 2 == 0));
}

void testAtomicReadsSnapshotsAndMonotonicVersions() {
    constexpr int kEmployeeCount = 32;
    constexpr int kWriterThreads = 4;
    constexpr int kReaderThreads = 6;
    constexpr int kSnapshotThreads = 2;
    constexpr int kWritesPerWriter = 1500;

    SharedStore store;
    for (int id = 1; id <= kEmployeeCount; ++id) {
        Employee emp{id, "Emp_" + std::to_string(id) + "_0", "Dept_0", 20.0, true};
        TimeSheet sheet{id, 0.0, true, 0};
        store.addEmployeeWithTimeSheet(emp, sheet);
    }

    std::atomic<bool> stop_readers{false};
    std::vector<std::thread> readers;
    std::vector<std::thread> snapshotters;
    std::vector<std::thread> writers;

    for (int r = 0; r < kReaderThreads; ++r) {
        readers.emplace_back([&, r]() {
            std::mt19937 rng(static_cast<std::uint32_t>(1000 + r));
            std::uniform_int_distribution<int> id_dist(1, kEmployeeCount);
            std::vector<std::uint64_t> last_version(kEmployeeCount + 1, 0);

            while (!stop_readers.load(std::memory_order_relaxed)) {
                const EmployeeId id = id_dist(rng);

                auto emp = store.getEmployee(id);
                assert(emp.has_value());
                assert(emp->id == id);
                assertEmployeeNotTorn(*emp);

                auto sheet = store.getTimeSheet(id);
                assert(sheet.has_value());
                assertTimeSheetNotTorn(id, *sheet);
                assert(sheet->version >= last_version[id]);
                last_version[id] = sheet->version;
            }
        });
    }

    for (int s = 0; s < kSnapshotThreads; ++s) {
        snapshotters.emplace_back([&]() {
            std::vector<std::uint64_t> last_version(kEmployeeCount + 1, 0);

            while (!stop_readers.load(std::memory_order_relaxed)) {
                PayrollSnapshot snap = store.snapshotForPayroll();
                assert(snap.employees.size() == static_cast<std::size_t>(kEmployeeCount));
                assert(snap.timesheets.size() == static_cast<std::size_t>(kEmployeeCount));

                for (const auto& [id, sheet] : snap.timesheets) {
                    auto emp_it = snap.employees.find(id);
                    assert(emp_it != snap.employees.end());
                    assertEmployeeNotTorn(emp_it->second);
                    assertTimeSheetNotTorn(id, sheet);
                    assert(sheet.version >= last_version[id]);
                    last_version[id] = sheet.version;
                }
            }
        });
    }

    for (int w = 0; w < kWriterThreads; ++w) {
        writers.emplace_back([&, w]() {
            std::mt19937 rng(static_cast<std::uint32_t>(2000 + w));
            std::uniform_int_distribution<int> id_dist(1, kEmployeeCount);

            for (int step = 1; step <= kWritesPerWriter; ++step) {
                const EmployeeId id = id_dist(rng);
                const bool even = (step % 2 == 0);

                Employee emp{
                    id,
                    "Emp_" + std::to_string(id) + "_" + std::to_string(step),
                    "Dept_" + std::to_string(step),
                    20.0 + static_cast<double>(step),
                    even,
                };
                TimeSheet sheet{id, static_cast<double>(step), even, 0};

                if (step % 3 == 0) {
                    store.addEmployeeWithTimeSheet(emp, sheet);
                } else {
                    store.upsertEmployee(emp);
                    const bool ok = store.setTimeSheet(sheet);
                    assert(ok);
                }
            }
        });
    }

    for (auto& t : writers) {
        t.join();
    }
    stop_readers.store(true, std::memory_order_relaxed);
    for (auto& t : readers) {
        t.join();
    }
    for (auto& t : snapshotters) {
        t.join();
    }
}

void testSnapshotCrossTableConsistencyUnderChurn() {
    constexpr int kPermanentCount = 16;
    constexpr int kDynamicStart = 100;
    constexpr int kDynamicEnd = 132;
    constexpr int kOpsPerThread = 1200;

    SharedStore store;
    for (int id = 1; id <= kPermanentCount; ++id) {
        store.addEmployeeWithTimeSheet(
            Employee{id, "Perm_" + std::to_string(id), "Core", 40.0, false},
            TimeSheet{id, 8.0, false, 0});
    }

    std::atomic<bool> stop_snapshots{false};
    std::vector<std::thread> snapshotters;
    std::vector<std::thread> workers;

    for (int s = 0; s < 3; ++s) {
        snapshotters.emplace_back([&]() {
            std::vector<std::uint64_t> perm_versions(kPermanentCount + 1, 0);

            while (!stop_snapshots.load(std::memory_order_relaxed)) {
                PayrollSnapshot snap = store.snapshotForPayroll();

                // Every time sheet in a snapshot must belong to an employee in the same snapshot.
                for (const auto& [id, sheet] : snap.timesheets) {
                    assert(sheet.employee_id == id);
                    assert(std::isfinite(sheet.hours_worked));
                    assert(sheet.hours_worked >= 0.0);

                    auto emp_it = snap.employees.find(id);
                    assert(emp_it != snap.employees.end());
                    assert(emp_it->second.id == id);

                    if (id >= 1 && id <= kPermanentCount) {
                        assert(sheet.version >= perm_versions[id]);
                        perm_versions[id] = sheet.version;
                    }
                }
            }
        });
    }

    for (int w = 0; w < 6; ++w) {
        workers.emplace_back([&, w]() {
            std::mt19937 rng(static_cast<std::uint32_t>(3000 + w));
            std::uniform_int_distribution<int> perm_dist(1, kPermanentCount);
            std::uniform_int_distribution<int> dyn_dist(kDynamicStart, kDynamicEnd);
            std::uniform_int_distribution<int> op_dist(0, 7);

            for (int i = 0; i < kOpsPerThread; ++i) {
                const int op = op_dist(rng);
                if (op == 0) {
                    store.submitHours(perm_dist(rng), 1.5);
                } else if (op == 1) {
                    store.approveTimeSheet(perm_dist(rng));
                } else if (op == 2) {
                    store.resetTimeSheet(perm_dist(rng));
                } else if (op == 3) {
                    const EmployeeId id = dyn_dist(rng);
                    store.addEmployeeWithTimeSheet(
                        Employee{id, "Temp_" + std::to_string(id), "Seasonal", 25.0, false},
                        TimeSheet{id, 4.0, false, 0});
                } else if (op == 4) {
                    store.removeEmployee(dyn_dist(rng));
                } else if (op == 5) {
                    store.submitHours(dyn_dist(rng), 2.0);
                } else if (op == 6) {
                    auto ts = store.snapshotTimeSheets();
                    (void)ts.size();
                } else if (i % 50 == 0) {
                    store.resetAllTimeSheets();
                }
            }
        });
    }

    for (auto& t : workers) {
        t.join();
    }
    stop_snapshots.store(true, std::memory_order_relaxed);
    for (auto& t : snapshotters) {
        t.join();
    }
}

void testNoDeadlockWithTimeout() {
    constexpr int kThreads = 10;
    constexpr int kOpsPerThread = 2000;
    constexpr int kIdRange = 24;
    constexpr auto kTimeout = std::chrono::seconds(20);

    SharedStore store;
    for (int id = 1; id <= kIdRange; ++id) {
        store.addEmployeeWithTimeSheet(
            Employee{id, "Worker_" + std::to_string(id), "Ops", 30.0, false},
            TimeSheet{id, 0.0, false, 0});
    }

    std::mutex done_mutex;
    std::condition_variable done_cv;
    int finished_threads = 0;

    std::vector<std::thread> threads;
    threads.reserve(kThreads);

    for (int tid = 0; tid < kThreads; ++tid) {
        threads.emplace_back([&, tid]() {
            std::mt19937 rng(static_cast<std::uint32_t>(4000 + tid));
            std::uniform_int_distribution<int> id_dist(1, kIdRange);
            std::uniform_int_distribution<int> op_dist(0, 9);

            for (int i = 0; i < kOpsPerThread; ++i) {
                const EmployeeId id = id_dist(rng);
                switch (op_dist(rng)) {
                    case 0:
                        store.upsertEmployee(Employee{id, "W", "Ops", 32.0, false});
                        break;
                    case 1:
                        (void)store.getEmployee(id);
                        break;
                    case 2:
                        store.removeEmployee(id);
                        break;
                    case 3:
                        store.submitHours(id, 2.0);
                        break;
                    case 4:
                        store.setTimeSheet(TimeSheet{id, 8.0, false, 0});
                        break;
                    case 5:
                        store.approveTimeSheet(id);
                        break;
                    case 6:
                        store.resetTimeSheet(id);
                        break;
                    case 7:
                        store.addEmployeeWithTimeSheet(
                            Employee{id, "W", "Ops", 32.0, true},
                            TimeSheet{id, 6.0, true, 0});
                        break;
                    case 8:
                        (void)store.snapshotForPayroll();
                        break;
                    case 9:
                        if (i % 40 == 0) {
                            store.resetAllTimeSheets();
                        } else {
                            (void)store.snapshotTimeSheets();
                        }
                        break;
                }
            }

            {
                std::lock_guard lock(done_mutex);
                ++finished_threads;
            }
            done_cv.notify_one();
        });
    }

    bool all_finished = false;
    {
        std::unique_lock lock(done_mutex);
        all_finished = done_cv.wait_for(lock, kTimeout, [&]() {
            return finished_threads == kThreads;
        });
    }

    if (!all_finished) {
        std::cerr << "FAIL: Deadlock test timed out after "
                  << kTimeout.count() << "s (" << finished_threads << "/"
                  << kThreads << " threads finished).\n";
        // Abort directly because joining deadlocked threads would hang forever.
        std::abort();
    }

    for (auto& t : threads) {
        t.join();
    }
}

}  // namespace

int main() {
    testAtomicReadsSnapshotsAndMonotonicVersions();
    testSnapshotCrossTableConsistencyUnderChurn();
    testNoDeadlockWithTimeout();

    std::cout << "All SharedStore concurrency, snapshot, and deadlock tests passed.\n";
    return 0;
}
