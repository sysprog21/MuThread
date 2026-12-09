# MuThread

MuThread is a small thread package for Linux on x86-64 and arm64 whose interface
follows POSIX Threads. It creates threads with `clone(2)`, finds the current
thread through the thread pointer register, and builds mutexes and condition
variables on futexes, including the priority inheritance and priority
protection protocols. In its default mode it does not link the C library at all,
so every mechanism a thread library needs is visible in a few hundred lines.

## Features

* Threads: `muthread_create`, `muthread_join` (with return values),
  `muthread_self`, stack size and scheduling attributes. Scheduling parameters
  are applied before the new thread runs.
* Mutex types: normal, error-checking and recursive, with the error numbers
  POSIX specifies (`EBUSY`, `EDEADLK`, `EPERM`, `EAGAIN`).
* Mutex protocols: none, priority inheritance (on the kernel's PI futexes) and
  priority protection (priority ceiling, released in any order).
* Condition variables. With a priority-inheritance mutex, signal and broadcast
  use `FUTEX_CMP_REQUEUE_PI`, so waiters are handed the mutex in priority order.

## Build modes

| Mode | Command | Threads | Purpose |
|---|---|---|---|
| native | `make` | `clone(2)`, no C library | the package itself |
| hosted | `make MODE=hosted SANITIZE=thread` | `pthread_create` | check MuThread's mutexes and condition variables with ThreadSanitizer, or with `SANITIZE=address` (AddressSanitizer and UBSan) |
| pthread | `make MODE=pthread` | POSIX Threads | run the same tests and benchmark on the C library |

`make SANITIZE=undefined` builds native mode with UBSan in trap mode, which needs
no run-time library. Select the compiler with `CC=gcc` or `CC=clang`. Each
configuration builds into its own directory under `build/`.

## Tests

```shell
$ make check                # mutex semantics, mutual exclusion, condition variables, join
$ make check-rt CPU=1       # real-time tests, run with sudo on one CPU
```

The real-time tests need `CAP_SYS_NICE`:

* `test-prio-inversion`: three `SCHED_FIFO` threads; a plain mutex must show
  priority inversion on every run, priority inheritance and protection never.
* `test-pp-restore`: the priority follows the highest ceiling held and returns
  to the thread's own priority after the last unlock.
* `test-prio-wake`: a broadcast on a condition variable with a
  priority-inheritance mutex releases eight waiters from the highest priority
  to the lowest.

`build/<config>/bench -t THREADS` measures lock throughput (after
[lock_test.c](https://github.com/attractivechaos/benchmarks/blob/master/lock/lock_test.c)).

## Layout

| File | Content |
|---|---|
| `include/muthread.h` | public interface for all three modes |
| `src/arch.h`, `src/arch/*.S` | system calls, thread pointer, program entry and `clone(2)` trampoline per architecture |
| `src/thread.c` | native thread creation and join |
| `src/thread_hosted.c` | hosted mode threads |
| `src/mutex.c` | mutex types and protocols |
| `src/cond.c` | condition variables |
| `src/sched.c` | scheduling parameters and priority-ceiling bookkeeping |
| `src/util.c` | output, time, sleep and memory allocation without the C library |

## License

MuThread is released under the MIT License. See [LICENSE](LICENSE).
