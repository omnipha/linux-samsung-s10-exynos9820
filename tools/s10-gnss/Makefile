# SPDX-License-Identifier: GPL-2.0-only
DESTDIR ?=
PREFIX ?= /usr/local
SBINDIR ?= $(PREFIX)/sbin
BINDIR ?= $(PREFIX)/bin
SYSTEMD_DIR ?= /etc/systemd/system
SYSTEMD_DROPIN_DIR ?= $(SYSTEMD_DIR)/s10-gnss-measure.service.d

.PHONY: all test check pty-test install install-sensorhub install-gnss clean

all: test

lhd-libpropshim.so: lhd-libpropshim.c
	$(CC) -shared -fPIC -nostdlib -O2 -Wall -Wextra -Werror -o $@ $<

test:
	python3 -m py_compile s10-bbd-probe.py test-bbd-probe.py s10-gnss-session.py s10-gnss-geoclue.py s10-ssp-sensor.py test-phase9-clients.py
	python3 -m unittest -v test-bbd-probe.TestBbdFramingAndVectors test-bbd-probe.TestSysfsAndBoundedIo test-bbd-probe.TestInstallAndGuard test-bbd-probe.TestKernelBbdTlCodec
	python3 -m unittest -v test-phase9-clients

pty-test:
	python3 -m unittest -v test-bbd-probe.TestPtyMockProbe

check: test lhd-libpropshim.so
	python3 -m unittest -v test-bbd-probe.TestPtyMockProbe
	sh -n s10-bbd-probe.sh
	sh -n s10-gnss-measure.sh
	sh -n s10-sensorhub.sh
	sh -n s10-gnss-gpsd.sh

install:
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(SBINDIR)" "$(DESTDIR)$(SYSTEMD_DROPIN_DIR)"
	@if [ -e "$(DESTDIR)$(BINDIR)/s10-bbd-probe" ]; then \
		case "$$(head -c 64 "$(DESTDIR)$(BINDIR)/s10-bbd-probe" 2>/dev/null)" in \
			"#!/bin/sh"*) \
				echo "====================================================================" >&2; \
				echo "WARNING: $(DESTDIR)$(BINDIR)/s10-bbd-probe already exists as a shell script!" >&2; \
				echo "This caused the 2026-11-30 07:40 recursive self-exec fork-bomb." >&2; \
				echo "Overwriting target shell script with Python probe binary (s10-bbd-probe.py)." >&2; \
				echo "====================================================================" >&2; \
				;; \
		esac; \
	fi
	install -m 0755 s10-bbd-probe.py "$(DESTDIR)$(BINDIR)/s10-bbd-probe"
	install -m 0755 s10-bbd-probe.sh "$(DESTDIR)$(SBINDIR)/s10-bbd-probe.sh"
	install -m 0644 10-bbd-probe.conf "$(DESTDIR)$(SYSTEMD_DROPIN_DIR)/10-bbd-probe.conf"

install-sensorhub: lhd-libpropshim.so
	install -d "$(DESTDIR)$(SBINDIR)" "$(DESTDIR)$(SYSTEMD_DIR)"
	install -m 0755 lhd-libpropshim.so "$(DESTDIR)$(SBINDIR)/lhd-libpropshim.so"
	install -m 0755 s10-sensorhub.sh "$(DESTDIR)$(SBINDIR)/s10-sensorhub"
	install -m 0644 s10-sensorhub.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-sensorhub.service"

install-gnss: install-sensorhub
	install -d "$(DESTDIR)$(SBINDIR)" "$(DESTDIR)$(SYSTEMD_DIR)"
	install -m 0755 s10-gnss-session.py "$(DESTDIR)$(SBINDIR)/s10-gnss-session.py"
	install -m 0755 s10-gnss-gpsd.sh "$(DESTDIR)$(SBINDIR)/s10-gnss-gpsd"
	install -m 0755 s10-gnss-geoclue.py "$(DESTDIR)$(SBINDIR)/s10-gnss-geoclue"
	install -m 0644 s10-gnss-gpsd.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-gnss-gpsd.service"
	install -m 0644 s10-gnss-geoclue.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-gnss-geoclue.service"

clean:
	rm -f lhd-libpropshim.so
