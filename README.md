# Thread Lightly

Multi-threaded HR and payroll request server implemented in C++20

This is our last project for CSCI220 at APUS (Project Option 2: multi-threaded application with synchronization)

## The idea

On a typical Friday, there are many requests coming into the system from employees and managers for time sheets and payroll. If we have a single-threaded server, all these requests will be processed one after another. Our solution is to process the requests concurrently. The main challenge here is to ensure correctness of the concurrent processing (e.g., payroll should not be calculated on time sheets that are being modified).

## How it works

Three types of threads:

- **Producer threads:** employees and managers who send requests (submit hours, view time sheet, view employee information, etc.)
- **Worker pool:** processes requests from a common queue
- **Payroll thread:** processes payroll independently of the worker pool

### Shared data

| What | How we store it |
| --- | --- |
| Task queue | Bounded circular buffer of tasks |
| Employee and time sheet data | Hash map using employee ID as key |
| Payroll snapshot | Copy of time sheets made just before payroll calculation |

### Synchronization

- **Mutexes** are used to synchronize access to the task queue's internal state.
- **Counting semaphores** are used to block producers when the queue is full and workers when the queue is empty.
- **Reader-writer locks** (`std::shared_mutex`) are used to synchronize access to employee and time sheet data. Multiple readers can read simultaneously, but writers get exclusive access.
- **Payroll snapshot:** payroll acquires a shared lock on time sheets, creates a copy, releases the lock and performs calculations on the copy.
- **Deadlock avoidance:** locks are acquired in a fixed order and the queue lock is never held while acquiring a data lock.

### Testing plan

Compare performance (throughput and response time) of single-threaded and multi-threaded versions under the same simulated Friday load. Stress test shared data to attempt to cause failures.

## Task checklist

**Mallory Rose: request queue and worker pool**
- [ ] Bounded producer/consumer task queue
- [ ] Worker thread pool
- [ ] Task distribution between producers and consumers
- [ ] Mutexes and condition variables for the queue
- [ ] Integration of everyone's pieces

**Kearey Smith: HR and payroll, client simulation**
- [ ] HR/payroll requirements and functionality
- [ ] Employee and time sheet operations
- [ ] Simulated client threads (employees and managers)
- [ ] Request types (submit hours, view time sheets, check employee info)
- [ ] Payroll calculations, regular and overtime
- [ ] How payroll interacts with incoming requests

**Aaron Murillo: shared data, synchronization, performance testing**
- [ ] Shared employee and time sheet data structures
- [ ] Reader-writer locking for the shared data
- [ ] Consistent payroll snapshots
- [ ] Deadlock and race condition checks
- [ ] Stress tests and single-threaded vs multi-threaded benchmarks
- [ ] GitHub repo and version control
