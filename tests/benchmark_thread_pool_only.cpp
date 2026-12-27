
#include "../src/queue/thread_pool.hpp"
#include "../src/queue/task.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace thread_lightly;

constexpr std::uint64_t TOTAL_TASKS = 90000;
constexpr int PRODUCER_THREADS = 6;
constexpr std::size_t QUEUE_CAPACITY = 100;
constexpr int RUNS_PER_CONFIGURATION = 3;

struct BenchmarkResult {
    int worker_count;
    double elapsed_seconds;
    double tasks_per_second;
};

BenchmarkResult runBenchmark(int worker_count) {
    ThreadPool pool(worker_count, QUEUE_CAPACITY);

    std::atomic<std::uint64_t> completed{0};
    std::atomic<std::uint64_t> next_task_id{0};

    const auto start = std::chrono::steady_clock::now();

    std::vector<std::thread> producers;
    producers.reserve(PRODUCER_THREADS);

    for (int producer = 0; producer < PRODUCER_THREADS; ++producer) {
        producers.emplace_back([&]() {
            while (true) {
                const std::uint64_t task_id =
                    next_task_id.fetch_add(1, std::memory_order_relaxed);

                if (task_id >= TOTAL_TASKS) {
                    break;
                }

                pool.submit(Task{
                    task_id,
                    [&completed]() {
                        completed.fetch_add(1, std::memory_order_relaxed);
                    }
                });
            }
        });
    }

    for (auto& producer : producers) {
        producer.join();
    }

    // All tasks have been submitted. Shutdown waits for workers
    // to finish processing their queued tasks.
    pool.shutdown();

    const auto end = std::chrono::steady_clock::now();

    const double elapsed_seconds =
        std::chrono::duration<double>(end - start).count();

    const auto completed_tasks = completed.load();

    const double tasks_per_second =
        elapsed_seconds > 0.0
            ? static_cast<double>(completed_tasks) / elapsed_seconds
            : 0.0;

    std::cout << "Completed tasks: " << completed_tasks
              << " / " << TOTAL_TASKS << '\n';

    std::cout << "Elapsed time: "
              << std::fixed << std::setprecision(3)
              << elapsed_seconds << " seconds\n";

    std::cout << "Tasks per second: "
              << std::fixed << std::setprecision(2)
              << tasks_per_second << '\n';

    if (completed_tasks != TOTAL_TASKS) {
        throw std::runtime_error("Not all tasks completed.");
    }

    std::cout << "Result: PASSED\n";

    return BenchmarkResult{
        worker_count,
        elapsed_seconds,
        tasks_per_second
    };
}

int main() {
    const std::vector<int> worker_counts = {1, 2, 4, 8};

    std::vector<BenchmarkResult> averages;

    std::cout << "========================================\n";
    std::cout << " THREAD LIGHTLY - THREAD POOL ONLY\n";
    std::cout << "========================================\n";
    std::cout << "Tasks per run: " << TOTAL_TASKS << '\n';
    std::cout << "Producer threads: " << PRODUCER_THREADS << '\n';
    std::cout << "Queue capacity: " << QUEUE_CAPACITY << '\n';
    std::cout << "Runs per configuration: "
              << RUNS_PER_CONFIGURATION << '\n';

    try {
        for (int workers : worker_counts) {
            double total_elapsed = 0.0;
            double total_throughput = 0.0;

            std::cout << "\n========================================\n";
            std::cout << "Testing with " << workers << " worker(s)\n";
            std::cout << "========================================\n";

            for (int run = 1; run <= RUNS_PER_CONFIGURATION; ++run) {
                std::cout << "\nRun " << run << " of "
                          << RUNS_PER_CONFIGURATION << '\n';

                BenchmarkResult result = runBenchmark(workers);

                total_elapsed += result.elapsed_seconds;
                total_throughput += result.tasks_per_second;
            }

            const double average_elapsed =
                total_elapsed / RUNS_PER_CONFIGURATION;

            const double average_throughput =
                total_throughput / RUNS_PER_CONFIGURATION;

            averages.push_back({
                workers,
                average_elapsed,
                average_throughput
            });

            std::cout << "\nAverage for " << workers << " worker(s):\n";

            std::cout << "Elapsed time: "
                      << std::fixed << std::setprecision(3)
                      << average_elapsed << " seconds\n";

            std::cout << "Tasks per second: "
                      << std::fixed << std::setprecision(2)
                      << average_throughput << '\n';
        }
    }
    catch (const std::exception& ex) {
        std::cerr << "\nBENCHMARK FAILED: "
                  << ex.what() << '\n';
        return 1;
    }

    std::cout << "\n========================================\n";
    std::cout << " THREAD POOL SCALING SUMMARY\n";
    std::cout << "========================================\n";

    std::cout << std::left
              << std::setw(12) << "Workers"
              << std::setw(20) << "Avg elapsed (sec)"
              << std::setw(22) << "Avg tasks/sec"
              << '\n';

    std::cout << "----------------------------------------\n";

    for (const auto& result : averages) {
        std::cout << std::left
                  << std::setw(12) << result.worker_count
                  << std::setw(20) << std::fixed
                  << std::setprecision(3)
                  << result.elapsed_seconds
                  << std::setw(22) << std::fixed
                  << std::setprecision(2)
                  << result.tasks_per_second
                  << '\n';
    }

    std::cout << "========================================\n";
    std::cout << "All thread pool tests passed!\n";

    return 0;
}
