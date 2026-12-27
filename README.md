# Thread Lightly

Multi-threaded HR and payroll request server implemented in C++20

This is our last project for CSCI220 at APUS (Project Option 2: multi-threaded application with synchronization)

## The idea

On a typical Friday, there are many requests coming into the system from employees and managers for time sheets and payroll. If we have a single-threaded server, all these requests will be processed one after another. Our solution is to process the requests concurrently. The main challenge here is keeping the concurrent processing correct (e.g., payroll should not be calculated on time sheets that are being modified).

## How it works

Three types of threads:
- Producer threads: employees and managers who send requests (submit hours, view time sheet, view employee information, etc.)
- Worker pool: processes requests from a common queue
- Payroll thread: processes payroll independently of the worker pool

### Shared data
- Task queue: bounded circular buffer of tasks
- Employee and time sheet data: hash map using employee ID as key. `TimeSheet` stores raw hours worked; Kearey's payroll code figures out overtime. There are reset methods (`resetTimeSheet`, `resetAllTimeSheets`) for time sheets after payroll runs.
- Payroll snapshot: copy of the employee and time sheet data made just before payroll calculation

### Synchronization
- Mutexes are used to synchronize access to the task queue's internal state.
- Counting semaphores are used to block producers when the queue is full and workers when the queue is empty.
- Reader-writer locks (`std::shared_mutex`) are used to synchronize access to employee and time sheet data. Multiple readers can read simultaneously, but writers get exclusive access.
- Payroll snapshot: payroll acquires shared locks, creates a copy of both employees and time sheets, releases the locks, and performs calculations on the copy.
- Deadlock avoidance: locks are acquired in a fixed order (employees first, then time sheets) and the queue lock is never held while acquiring a data lock.

### Testing plan
Compare performance (throughput and response time) of single-threaded and multi-threaded versions under the same simulated Friday load. Stress test shared data to attempt to cause failures.

## How to build and run

Needs `g++` with C++20 support.

```sh
make build   # build tests and benchmark
make test    # run unit, stress, and deadlock tests
make tsan    # build and run everything with ThreadSanitizer (Linux or WSL)
make bench   # run single-threaded vs multi-threaded benchmark
```

## Ground rules
- Stay in your own folder. If you need to change something in someone else's, ask them first.
- Pull before you push, every time.
- Check off your tasks below as you finish them.
- Not set in stone: if you have a different approach, change it.

## Task checklist

**Mallory Rose: request queue and worker pool**
- [X] Bounded producer/consumer task queue using C++20 semaphores
- [X] Worker thread pool
- [X] Task distribution between producers and consumers
- [X] Mutexes and condition variables for the queue
- [ ] Integration of everyone's pieces

**Kearey Smith: HR and payroll, client simulation**
- [ ] HR/payroll requirements and functionality
- [ ] Employee and time sheet operations
- [ ] Simulated client threads (employees and managers)
- [ ] Request types (submit hours, view time sheets, check employee info)
- [ ] Payroll calculations, regular and overtime
- [ ] How payroll interacts with incoming requests

**Aaron Murillo: shared data, synchronization, performance testing**
- [x] Shared employee and time sheet data structures
- [x] Reader-writer locking for the shared data
- [x] Consistent payroll snapshots
- [x] Deadlock and race condition checks
- [x] Stress tests and single-threaded vs multi-threaded benchmarks
- [x] GitHub repo and version control
