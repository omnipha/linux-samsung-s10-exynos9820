# SPDX-License-Identifier: GPL-2.0-only

KDIR ?= $(CURDIR)/../../out
DESTDIR ?=
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
LIBDIR ?= $(PREFIX)/lib/s10-modem
SYSTEMD_DIR ?= /etc/systemd/system
UDEV_DIR ?= /etc/udev/rules.d
STATE_DIR ?= /var/lib/s10-modem
LOG_DIR ?= /var/log/s10-modem

.PHONY: all modules clean test check install

all: test

modules:
	KBUILD_MODPOST_WARN=1 $(MAKE) -C $(KDIR) M=$(CURDIR)/boot modules
	KBUILD_MODPOST_WARN=1 $(MAKE) -C $(KDIR) M=$(CURDIR)/tty modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/boot clean
	$(MAKE) -C $(KDIR) M=$(CURDIR)/tty clean

test:
	python3 test-daemon.py
	python3 test-sms.py
	python3 test-telephony-policy.py

check: test
	python3 -m py_compile s10modemd.py ipc.py s10cp.py rfsd.py s10sms.py imslink.py voice.py telephony_policy.py load-radio.py
	sh -n run.sh boot2.sh boot-link.sh s10-cp-bringup.sh build-mm-plugin.sh

install:
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(LIBDIR)" "$(DESTDIR)$(SYSTEMD_DIR)" "$(DESTDIR)$(UDEV_DIR)" "$(DESTDIR)$(STATE_DIR)/rfs-root" "$(DESTDIR)$(LOG_DIR)"
	install -m 0755 s10modemd.py ipc.py s10cp.py rfsd.py s10sms.py imslink.py voice.py telephony_policy.py load-radio.py boot2.sh boot-link.sh run.sh "$(DESTDIR)$(LIBDIR)/"
	install -m 0755 s10-cp-bringup.sh "$(DESTDIR)$(BINDIR)/s10-cp-bringup"
	install -m 0644 s10-cp-bringup.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-cp-bringup.service"
	install -m 0644 s10-cp-bringup.timer "$(DESTDIR)$(SYSTEMD_DIR)/s10-cp-bringup.timer"
	install -m 0644 s10modemd.service "$(DESTDIR)$(SYSTEMD_DIR)/s10modemd.service"
	install -m 0644 78-s10-modem.rules "$(DESTDIR)$(UDEV_DIR)/78-s10-modem.rules"
