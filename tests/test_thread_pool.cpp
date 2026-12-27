#include "../src/queue/thread_pool.hpp"

#include <atomic>
#include <iostream>

using namespace thread_lightly;

int main() {
    ThreadPool pool(3, 10);

    std::atomic<int> completed_tasks{0};

    for (int i = 0; i < 200; ++i) {
        Task task;

        task.id = i;
        task.execute = [&completed_tasks]() {
            ++completed_tasks;
        };

        pool.submit(std::move(task));
    }

    // Shut down the pool and wait for all workers.
    pool.shutdown();

    std::cout << "Completed tasks: "
              << completed_tasks.load() << '\n';

    // Verify shutdown can safely be called again.
    pool.shutdown();

    // Verify new tasks cannot be submitted.
    try {
        Task task;
        task.execute = []() {};

        pool.submit(std::move(task));

        std::cout << "ERROR: Submission should have been rejected.\n";
        return 1;
    }
    catch (const std::runtime_error&) {
        std::cout << "New submissions correctly rejected.\n";
    }

    if (completed_tasks == 200) {
        std::cout << "Graceful shutdown test PASSED!\n";
        return 0;
    }

    std::cout << "Graceful shutdown test FAILED!\n";
    return 1;
}