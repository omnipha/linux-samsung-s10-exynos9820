# SPDX-License-Identifier: GPL-2.0-only
PREFIX ?= /usr/local
SBINDIR ?= $(PREFIX)/sbin
BINDIR ?= $(PREFIX)/bin
SYSTEMD_DROPIN_DIR ?= /etc/systemd/system/s10-gnss-measure.service.d

.PHONY: all test check install

all: test

test:
	python3 -m py_compile s10-bbd-probe.py test-bbd-probe.py
	python3 -m unittest -v test-bbd-probe.py

check: test
	sh -n s10-bbd-probe.sh
	sh -n s10-gnss-measure.sh

install:
	install -d "$(BINDIR)" "$(SBINDIR)" "$(SYSTEMD_DROPIN_DIR)"
	install -m 0755 s10-bbd-probe.py "$(BINDIR)/s10-bbd-probe"
	install -m 0755 s10-bbd-probe.sh "$(SBINDIR)/s10-bbd-probe.sh"
	install -m 0644 10-bbd-probe.conf "$(SYSTEMD_DROPIN_DIR)/10-bbd-probe.conf"
