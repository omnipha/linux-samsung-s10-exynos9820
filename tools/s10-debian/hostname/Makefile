# SPDX-License-Identifier: GPL-2.0-only
PREFIX ?= /usr/local
SBINDIR ?= $(PREFIX)/sbin

TOOL := debian-s10-hostname
TEST := test-debian-s10-hostname.py

all:

test:
	python3 -m py_compile $(TOOL) $(TEST)
	python3 $(TEST)

install:
	install -D -m 0755 $(TOOL) $(DESTDIR)$(SBINDIR)/$(TOOL)

.PHONY: all test install
