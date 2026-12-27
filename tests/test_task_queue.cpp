#include "../src/queue/task_queue.hpp"

#include <iostream>
#include <utility>

int main() {

    thread_lightly::TaskQueue queue(2);

    thread_lightly::Task first;
    first.id = 1;
    first.execute = []() {
        std::cout << "First task executed\n";
    };

    thread_lightly::Task second;
    second.id = 2;
    second.execute = []() {
        std::cout << "Second task executed\n";
    };

    queue.push(std::move(first));
    queue.push(std::move(second));

    auto task1 = queue.pop();
    auto task2 = queue.pop();

    task1.execute();
    task2.execute();

    return 0;
}