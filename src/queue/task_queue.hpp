#pragma once

#include "task.hpp"

#include <cstddef>
#include <deque>
#include <mutex>
#include <semaphore>
#include <stdexcept>
#include <utility>

namespace thread_lightly {

    class TaskQueue {
        public:
            explicit TaskQueue(std::size_t capacity = 100)
                : empty_slots_(static_cast<std::ptrdiff_t>(capacity)),
                filled_slots_(0)
            {
                if (capacity == 0 || capacity > static_cast<std::size_t>(std::counting_semaphore<>::max())){
                    throw std::invalid_argument( "Queue capacity must be greater than zero and within the semaphore limit.");
                }
            }
        void push(Task task) {
            empty_slots_.acquire(); //wait for available space
            try {
                {
                std::lock_guard<std::mutex> lock(queue_mutex_); //lock the queue

                queue_.push_back(std::move(task));//adds the task to back of queue
                }
                filled_slots_.release(); //task is ready
            }
            catch (...) {
                empty_slots_.release(); //restore empty slot if it fails
                throw;
            }
        }

        Task pop() {
            filled_slots_.acquire(); //waits until a task is available

            Task task;

            {
                std::lock_guard<std::mutex> lock(queue_mutex_); //locks the queue

                task = std::move(queue_.front()); //moves first task out of queque
                queue_.pop_front(); //remove the task from the queue
            }

            empty_slots_.release(); //signals another task can be added

            return task;
        }

        private:
            std::deque<Task> queue_; //stores waiting tasks
            std::mutex queue_mutex_; //protects access to the deque
            std::counting_semaphore<> empty_slots_; //number of available queue slots
            std::counting_semaphore<> filled_slots_; //number of tasks queued
    };

} // namespace thread_lightly