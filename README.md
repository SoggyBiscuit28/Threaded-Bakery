## Bakery Simulation

This directory contains a multithreaded bakery simulation that models customer arrivals, seating discipline, baking, and payment handling. The implementation in `main.c` follows the timing and synchronization constraints outlined in the original assignment while providing deterministic, timestamped logs of every observable event.

### Build

```
gcc main.c -o bakery
```

### Run

```
./bakery < input.txt
```

The program reads from standard input until it encounters the literal line `<EOF>`.

### Input Specification

Every non-empty line prior to `<EOF>` describes a customer arrival and must match:

```
<timestamp> Customer <id>
```

- `timestamp` is an integer arrival time in seconds.
- `id` is a unique positive integer for that customer.
- Lines may appear in any order; the simulator sorts them by `(timestamp, id)` before scheduling arrivals.

Example:

```
0 Customer 1
4 Customer 2
4 Customer 3
9 Customer 4
<EOF>
```

### Simulation Model

- **Shop capacity:** At most 25 customers may be inside concurrently. Customers that arrive when the shop is full depart immediately.
- **Sofa seating:** Four seats are available. Standing customers wait in arrival order and are signalled as seats free up.
- **Chefs and ovens:** Four chef threads share four ovens. Baking requires an oven and consumes two simulation seconds.
- **Payment station:** A single cash register serializes payments. Payment processing also consumes two simulation seconds.
- **Clock:** The simulation runs on whole-second ticks derived from `clock_gettime(CLOCK_MONOTONIC, …)`. Each logical tick maps to one real second to avoid race conditions and to mirror the specification.
- **Work priorities:** Chefs always prioritise pending payments over new baking tasks. Baking for a customer begins on the next tick after the chef notifies them.

### Event Lifecycle

1. A customer arrives at their scheduled timestamp. If space permits, they enter; otherwise they leave immediately.
2. Customers occupy sofa seats when available, or wait standing until a seat becomes free.
3. When dequeued for service, a chef signals the customer to request a cake and begins baking on the next tick.
4. Completed baking notifies the customer, who then proceeds to the payment queue.
5. After payment is accepted, the customer exits and their seat is either reassigned to the next standing patron or returned to the seat pool.

### Logging Format

Each log line begins with the simulation timestamp (seconds elapsed since the first arrival) followed by a descriptive message, for example:

```
3 Customer 5 enters
5 Chef 1 bakes for Customer 5
8 Chef 2 accepts payment for Customer 5
```

### Implementation Notes

- The code uses POSIX threads, mutexes, condition variables, and POSIX semaphores. All blocking waits handle `EINTR` safely.
- The initial monotonic clock anchor is shifted so that the first arrival occurs at timestamp zero without an artificial delay.
- One-second sleeps are intentional to preserve the timing semantics required by the assignment; removing them changes observable behaviour and can reintroduce race conditions.
- Payment ordering among customers ready in the same tick is intentionally non-deterministic, reflecting equal priority as specified.

### Assumptions & Limitations

- Input must terminate with `<EOF>`; no additional whitespace-sensitive markers are supported.
- Customer IDs are assumed to be unique throughout the run.
- The implementation models the shop as immediately rejecting arrivals beyond capacity; no deferred retries occur.
- Logging strings match the reference output to simplify automated grading; modify with caution.# Threaded-Bakery
