# SPDX-License-Identifier: GPL-2.0-only

KDIR ?= $(CURDIR)/../../out
DESTDIR ?=
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
SYSTEMD_DIR ?= /etc/systemd/system

obj-m += s10-nfc-clkout.o

.PHONY: all modules clean test install

all: test

modules:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean

test:
	python3 -m py_compile s10-nfc-trigger.py test-nfc-trigger.py
	python3 test-nfc-trigger.py

install:
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(SYSTEMD_DIR)"
	install -m 0755 s10-nfc-trigger.py "$(DESTDIR)$(BINDIR)/s10-nfc-trigger"
	install -m 0644 mb007-nfc.service "$(DESTDIR)$(SYSTEMD_DIR)/mb007-nfc.service"
