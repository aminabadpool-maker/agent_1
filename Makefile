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
