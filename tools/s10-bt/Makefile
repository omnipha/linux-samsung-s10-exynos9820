# SPDX-License-Identifier: GPL-2.0-only
PREFIX ?= /usr/local
SBINDIR ?= $(PREFIX)/sbin
SYSTEMD_UNITDIR ?= /etc/systemd/system

.PHONY: test install uninstall

test:
	python3 test-s10-bt-setup.py

install:
	install -D -m 0755 s10-bt-setup.py $(DESTDIR)$(SBINDIR)/s10-bt-setup
	install -D -m 0755 s10-bt-setup-boot.sh $(DESTDIR)$(SBINDIR)/s10-bt-setup-boot
	install -D -m 0644 beyond2lte-bt-setup.service $(DESTDIR)$(SYSTEMD_UNITDIR)/beyond2lte-bt-setup.service

uninstall:
	rm -f $(DESTDIR)$(SBINDIR)/s10-bt-setup
	rm -f $(DESTDIR)$(SBINDIR)/s10-bt-setup-boot
	rm -f $(DESTDIR)$(SYSTEMD_UNITDIR)/beyond2lte-bt-setup.service
