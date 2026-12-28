# SPDX-License-Identifier: GPL-2.0-only

KDIR ?= $(CURDIR)/../../out
DESTDIR ?=
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
LIBDIR ?= $(PREFIX)/lib/s10-modem
SYSTEMD_DIR ?= /etc/systemd/system
UDEV_DIR ?= /etc/udev/rules.d
NM_CON_DIR ?= /etc/NetworkManager/system-connections
STATE_DIR ?= /var/lib/s10-modem
LOG_DIR ?= /var/log/s10-modem

.PHONY: all modules clean test check install

all: test

modules:
	$(MAKE) -C $(KDIR) ARCH=arm64 LLVM=1 drivers/misc/s10-cp-boot.ko drivers/misc/s10-modem-tty.ko

clean:
	rm -f boot/*.o boot/*.ko boot/*.mod* tty/*.o tty/*.ko tty/*.mod*

test:
	python3 test-daemon.py
	python3 test-sms.py
	python3 test-telephony-policy.py
	python3 test-cp-boot.py
	python3 test-modem-auto.py

check: test
	python3 -m py_compile s10modemd.py ipc.py s10cp.py cp_boot.py rfsd.py s10sms.py imslink.py voice.py telephony_policy.py load-radio.py s10-modem-enable.py s10-modem-autoconnect.py
	sh -n run.sh boot2.sh boot-link.sh s10-cp-bringup.sh build-mm-plugin.sh

install:
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(LIBDIR)" "$(DESTDIR)$(SYSTEMD_DIR)" "$(DESTDIR)$(UDEV_DIR)" "$(DESTDIR)$(NM_CON_DIR)" "$(DESTDIR)$(STATE_DIR)/rfs-root" "$(DESTDIR)$(LOG_DIR)"
	install -m 0755 s10modemd.py ipc.py s10cp.py cp_boot.py rfsd.py s10sms.py imslink.py voice.py telephony_policy.py load-radio.py s10-modem-enable.py s10-modem-autoconnect.py boot2.sh boot-link.sh run.sh "$(DESTDIR)$(LIBDIR)/"
	install -m 0755 s10-cp-bringup.sh "$(DESTDIR)$(BINDIR)/s10-cp-bringup"
	install -m 0644 s10-cp-bringup.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-cp-bringup.service"
	install -m 0644 s10-cp-bringup.timer "$(DESTDIR)$(SYSTEMD_DIR)/s10-cp-bringup.timer"
	install -m 0644 s10modemd.service "$(DESTDIR)$(SYSTEMD_DIR)/s10modemd.service"
	install -m 0644 s10-modem-enable.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-modem-enable.service"
	install -m 0644 s10-modem-autoconnect.service "$(DESTDIR)$(SYSTEMD_DIR)/s10-modem-autoconnect.service"
	install -m 0600 s10-mobile.nmconnection "$(DESTDIR)$(NM_CON_DIR)/s10-mobile.nmconnection"
	install -m 0644 78-s10-modem.rules "$(DESTDIR)$(UDEV_DIR)/78-s10-modem.rules"
