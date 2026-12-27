
#pragma once

#include "task_queue.hpp"

#include <cstddef>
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

            for (std::size_t i = 0; i < worker_count; ++i) { //start worker threads
                workers_.emplace_back([this]() {
                    workerLoop();
                });
            }
        }

        ThreadPool(const ThreadPool&) = delete; //prevent copying a threadpool
        ThreadPool& operator=(const ThreadPool&) = delete;

        ~ThreadPool() {
            shutdown();
        }

        void submit(Task task) {
            if (!task.execute) {
                throw std::invalid_argument("Cannot submit an empty task.");
            }
            std::lock_guard<std::mutex> lock(shutdown_mutex_);
            if (stopping_) {
                throw std::runtime_error(
                    "Cannot submit tasks to a stopped thread pool."
                );
            }

            queue_.push(std::move(task));
        }

        void shutdown() {
            std::lock_guard<std::mutex> lock(shutdown_mutex_);
            if (stopping_) {
                return;
            }

            stopping_ = true;
            for (std::size_t i = 0; i < workers_.size(); ++i) { //send a shutdown signal for each worker
                queue_.push(Task{});
            }
            for (auto& worker : workers_) { //wait for workers to finish
                if (worker.joinable()) {
                    worker.join();
                }
            }
        }

    private:
        void workerLoop() {
            while (true) {
                Task task = queue_.pop();
                if (!task.execute) { //empty task tells worker to stop
                    break;
                }
                try {
                    task.execute();
                }
                catch (...) {
                    //prevent an exception from terminating the worker.
                }
            }
        }

        TaskQueue queue_;
        std::vector<std::thread> workers_;
        std::mutex shutdown_mutex_;
        bool stopping_ = false;
    };

} // namespace thread_lightly
