
#pragma once

#include "task_queue.hpp"

#include <cstddef>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace thread_lightly {

    class ThreadPool {
    public:
        explicit ThreadPool(
            std::size_t worker_count = 4,
            std::size_t queue_capacity = 100
        )
            : queue_(queue_capacity)
        {
            if (worker_count == 0) {
                throw std::invalid_argument(
                    "Thread pool must have at least one worker."
                );
            }

            for (std::size_t i = 0; i < worker_count; ++i) {
                workers_.emplace_back([this]() {
                    workerLoop();
                });
            }
        }

        ThreadPool(const ThreadPool&) = delete;
        ThreadPool& operator=(const ThreadPool&) = delete;

        ~ThreadPool() {
            shutdown();
        }

        void submit(Task task) {
            if (!task.execute) {
                throw std::invalid_argument(
                    "Cannot submit an empty task."
                );
            }

            {
                std::lock_guard<std::mutex> lock(submission_mutex_);

                if (stopping_) {
                    throw std::runtime_error(
                        "Cannot submit tasks to a stopped thread pool."
                    );
                }

                ++active_submissions_;
            }

            try {
                queue_.push(std::move(task));
            }
            catch (...) {
                finishSubmission();
                throw;
            }

            finishSubmission();
        }

        void shutdown() {
            {
                std::unique_lock<std::mutex> lock(submission_mutex_);

                if (stopping_) {
                    return;
                }

                stopping_ = true;

                submissions_finished_.wait(
                    lock,
                    [this]() {
                        return active_submissions_ == 0;
                    }
                );
            }

            // All accepted submissions have finished.
            // No new submissions can begin after stopping_ is set.

            for (std::size_t i = 0; i < workers_.size(); ++i) {
                queue_.push(Task{});
            }

            for (auto& worker : workers_) {
                if (worker.joinable()) {
                    worker.join();
                }
            }
        }

    private:
        void finishSubmission() {
            {
                std::lock_guard<std::mutex> lock(submission_mutex_);
                --active_submissions_;
            }

            submissions_finished_.notify_all();
        }

        void workerLoop() {
            while (true) {
                Task task = queue_.pop();

                if (!task.execute) {
                    break;
                }

                try {
                    task.execute();
                }
                catch (...) {
                    // Prevent an exception from terminating the worker.
                }
            }
        }

        TaskQueue queue_;
        std::vector<std::thread> workers_;

        std::mutex submission_mutex_;
        std::condition_variable submissions_finished_;

        std::size_t active_submissions_ = 0;
        bool stopping_ = false;
    };

} // namespace thread_lightly
