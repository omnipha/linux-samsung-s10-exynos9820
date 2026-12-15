# SPDX-License-Identifier: GPL-2.0-only
ETCDIR ?= /etc
APPARMORD ?= $(ETCDIR)/apparmor.d
SYSTEMD_DIR ?= $(ETCDIR)/systemd/system

PROFILES := \
	profiles/s10-gnss-geoclue \
	profiles/usr.libexec.bluetooth.bluetoothd \
	profiles/usr.libexec.feedbackd \
	profiles/usr.libexec.iio-sensor-proxy \
	profiles/usr.local.bin.rudder \
	profiles/usr.sbin.avahi-daemon

LOCAL_OVERRIDES := \
	local/usr.libexec.geoclue

DROPIN := systemd/10-apparmor-s10-gnss-geoclue.conf
TEST := test-apparmor-profiles.py

all:

test:
	python3 -m py_compile $(TEST)
	python3 $(TEST)

install:
	for p in $(PROFILES); do \
		install -D -m 0644 "$$p" "$(DESTDIR)$(APPARMORD)/$$(basename "$$p")"; \
	done
	for l in $(LOCAL_OVERRIDES); do \
		install -D -m 0644 "$$l" "$(DESTDIR)$(APPARMORD)/local/$$(basename "$$l")"; \
	done
	install -D -m 0644 $(DROPIN) "$(DESTDIR)$(SYSTEMD_DIR)/s10-gnss-geoclue.service.d/10-apparmor.conf"

.PHONY: all test install
