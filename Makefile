# MuThread build
#
#   make                     native mode (no C library), with $(CC)
#   make MODE=hosted         MuThread mutexes on C library threads
#   make MODE=hosted SANITIZE=thread      ... checked by ThreadSanitizer
#   make MODE=hosted SANITIZE=address     ... by AddressSanitizer and UBSan
#   make SANITIZE=undefined  native mode with UBSan in trap mode
#   make MODE=pthread        the same tests on POSIX Threads, for comparison
#
#   make check               run the functional tests
#   make check-rt CPU=1      run the real-time tests (uses sudo and taskset)

MODE ?= native
SANITIZE ?=
CC ?= cc
ARCH := $(shell uname -m)

CC_NAME := $(notdir $(firstword $(CC)))
OUT := build/$(MODE)-$(CC_NAME)$(if $(SANITIZE),-$(SANITIZE))

CFLAGS := -std=c11 -O2 -g -Wall -Wextra -Iinclude -Isrc
LDFLAGS :=
LDLIBS :=
SRCS :=

ifeq ($(MODE),native)
    CFLAGS += -ffreestanding -fno-stack-protector -fno-pie
    LDFLAGS += -nostdlib -static
    LDLIBS += -lgcc
    ifeq ($(ARCH),aarch64)
        # Out-of-line atomics need the C library to detect LSE at start-up.
        CFLAGS += -mno-outline-atomics
        ASM := src/arch/aarch64.S
    else ifeq ($(ARCH),x86_64)
        ASM := src/arch/x86_64.S
    else
        $(error unsupported architecture $(ARCH))
    endif
    SRCS := src/thread.c src/mutex.c src/cond.c src/sched.c src/util.c $(ASM)
    ifeq ($(SANITIZE),undefined)
        CFLAGS += -fsanitize=undefined -fsanitize-trap=all
    else ifneq ($(SANITIZE),)
        $(error native mode supports SANITIZE=undefined only)
    endif
else ifeq ($(MODE),hosted)
    CFLAGS += -D_GNU_SOURCE -DMUTHREAD_HOSTED -pthread
    LDFLAGS += -pthread
    SRCS := src/thread_hosted.c src/mutex.c src/cond.c src/sched.c src/util.c
    ifneq ($(SANITIZE),)
        CFLAGS += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer
        LDFLAGS += -fsanitize=$(SANITIZE)
        ifeq ($(SANITIZE),address)
            CFLAGS += -fsanitize=undefined -fno-sanitize-recover=all
            LDFLAGS += -fsanitize=undefined
        endif
        ifeq ($(SANITIZE),thread)
            # ThreadSanitizer rejects the wide mmap randomization of recent
            # kernels ("unexpected memory mapping"); run without it.
            RUN := setarch $(ARCH) -R
        endif
    endif
else ifeq ($(MODE),pthread)
    CFLAGS += -D_GNU_SOURCE -DMUTHREAD_USE_PTHREAD -pthread
    LDFLAGS += -pthread
else
    $(error MODE must be native, hosted or pthread)
endif

TESTS := test-mutex test-counter test-cond test-join test-print
RT_TESTS := test-prio-inversion test-pp-restore test-prio-wake
PROGS := $(TESTS) $(RT_TESTS) bench
BINS := $(addprefix $(OUT)/,$(PROGS))
OBJS := $(patsubst src/%,$(OUT)/lib/%.o,$(SRCS))

all: $(BINS)

$(OUT)/lib/%.o: src/% src/internal.h src/arch.h include/muthread.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/%: tests/%.c tests/common.h include/muthread.h $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(OBJS) $(LDLIBS)

check: $(BINS)
	RUN="$(RUN)" tests/run.sh $(OUT) $(TESTS)

CPU ?= 1
check-rt: $(BINS)
	RUN="$(RUN)" tests/run-rt.sh $(OUT) $(CPU)

clean:
	rm -rf build

.PHONY: all check check-rt clean
.SECONDARY:
