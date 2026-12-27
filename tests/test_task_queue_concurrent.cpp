#include "../src/queue/task_queue.hpp"

#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

using namespace thread_lightly;

int main() {
    TaskQueue queue(10);

    constexpr int producer_count = 2;
    constexpr int consumer_count = 2;
    constexpr int tasks_per_producer = 100;

    std::atomic<int> completed_tasks{0};

    std::vector<std::thread> producers;
    std::vector<std::thread> consumers;

    // Start consumer threads.
    for (int i = 0; i < consumer_count; ++i) {
        consumers.emplace_back([&]() {
            while (true) {
                Task task = queue.pop();

                // An empty task signals the consumer to stop.
                if (!task.execute) {
                    break;
                }

                task.execute();
            }
        });
    }

    // Start producer threads.
    for (int i = 0; i < producer_count; ++i) {
        producers.emplace_back([&, i]() {
            for (int j = 0; j < tasks_per_producer; ++j) {
                Task task;

                task.id = i * tasks_per_producer + j;

                task.execute = [&completed_tasks]() {
                    ++completed_tasks;
                };

                queue.push(std::move(task));
            }
        });
    }

    // Wait for all producers to finish.
    for (auto& producer : producers) {
        producer.join();
    }

    // Send one shutdown task to each consumer.
    for (int i = 0; i < consumer_count; ++i) {
        queue.push(Task{});
    }

    // Wait for all consumers to finish.
    for (auto& consumer : consumers) {
        consumer.join();
    }

    std::cout << "Completed tasks: "
              << completed_tasks.load() << '\n';

    if (completed_tasks == producer_count * tasks_per_producer) {
        std::cout << "Concurrent queue test PASSED!\n";
        return 0;
    }

    std::cout << "Concurrent queue test FAILED!\n";
    return 1;
}