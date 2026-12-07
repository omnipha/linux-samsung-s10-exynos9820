# SPDX-License-Identifier: GPL-2.0-only

CC ?= clang
CFLAGS ?= -O2 -Wall -Wextra -Werror

.PHONY: all clean check

all: s10-smfc-test

s10-smfc-test: s10-smfc-test.c
	$(CC) $(CFLAGS) $< -o $@

check: s10-smfc-test
	./s10-smfc-test

clean:
	rm -f s10-smfc-test
