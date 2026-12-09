# MuThread

MuThread is a small thread package for Linux on x86-64 and arm64 whose interface
follows POSIX Threads. It creates threads with `clone(2)` and builds mutexes and
condition variables on futexes, without the C library.

```shell
$ make check
```

MuThread is released under the MIT License. See [LICENSE](LICENSE).
