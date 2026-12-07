CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra

SRCS := $(wildcard tools/*_c11.c)
BINS := $(SRCS:.c=)

.PHONY: all clean_bins

all: $(BINS)

tools/%_c11: tools/%_c11.c
	$(CC) $(CFLAGS) $< -o $@

clean_bins:
	rm -f $(BINS)
.PHONY: clean

clean:
	rm -f tools/*_c11 tools/pi_budget tools/pi_guard tools/pi_lib_demo tools/pi_stress tools/pi_telemetry tools/*.o *.o
.PHONY: stress

stress: all
	./tests/stress_agent1.sh
.PHONY: test

test: all
	./agent1 test
