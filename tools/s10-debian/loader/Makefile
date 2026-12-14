# SPDX-License-Identifier: GPL-2.0-only
PREFIX ?= /usr/local
SBINDIR ?= $(PREFIX)/sbin
LIBDIR ?= $(PREFIX)/lib

TOOL := debian-s10-loader-timeout
TEST := test-debian-s10-loader-timeout.py

all:

test:
	python3 -m py_compile $(TOOL) $(TEST)
	python3 $(TEST)

install:
	install -D -m 0755 $(TOOL) $(DESTDIR)$(SBINDIR)/$(TOOL)
	install -D -m 0644 ../lib/debian_s10_ubootefi.py $(DESTDIR)$(LIBDIR)/debian_s10_ubootefi.py

.PHONY: all test install
