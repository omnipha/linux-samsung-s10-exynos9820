# SPDX-License-Identifier: GPL-2.0-only
PREFIX ?= $(HOME)/.local
SYSTEMD_USER_DIR ?= $(HOME)/.config/systemd/user
PHOSH_CONFIG_DIR ?= $(HOME)/.config/phosh
UDEV_RULES_DIR ?= /etc/udev/rules.d
UDEV_HWDB_DIR ?= /etc/udev/hwdb.d

.PHONY: test check install-user install-idle-config install-udev

test:
	python3 -m unittest -v test-phosh-rotation.py
	python3 -m unittest -v test-phosh-idle.py

check: test
	@if command -v udevadm >/dev/null 2>&1; then \
		udevadm verify --no-style 81-beyond2lte-sx9330.rules 90-beyond2lte-touchscreen.rules; \
	fi
	@if command -v systemd-hwdb >/dev/null 2>&1; then \
		tmpdir=$$(mktemp -d); \
		mkdir -p "$$tmpdir/etc/udev/hwdb.d"; \
		cp 70-beyond2lte-touchscreen.hwdb "$$tmpdir/etc/udev/hwdb.d/"; \
		systemd-hwdb --root="$$tmpdir" update; \
		rm -rf "$$tmpdir"; \
	fi

install-user:
	install -d "$(PREFIX)/bin" "$(SYSTEMD_USER_DIR)"
	install -m 0755 s10-phosh-rotation "$(PREFIX)/bin/s10-phosh-rotation"
	install -m 0644 s10-phosh-rotation.service "$(SYSTEMD_USER_DIR)/s10-phosh-rotation.service"
	install -m 0755 s10-phosh-idle "$(PREFIX)/bin/s10-phosh-idle"
	install -m 0644 s10-phosh-idle.service "$(SYSTEMD_USER_DIR)/s10-phosh-idle.service"

install-idle-config:
	install -d "$(PHOSH_CONFIG_DIR)"
	@if [ ! -e "$(PHOSH_CONFIG_DIR)/idle.conf" ]; then \
		install -m 0644 s10-phosh-idle.conf.example "$(PHOSH_CONFIG_DIR)/idle.conf"; \
	else \
		echo "Keeping existing $(PHOSH_CONFIG_DIR)/idle.conf"; \
	fi

install-udev:
	install -d "$(UDEV_RULES_DIR)" "$(UDEV_HWDB_DIR)"
	install -m 0644 81-beyond2lte-sx9330.rules "$(UDEV_RULES_DIR)/81-beyond2lte-sx9330.rules"
	install -m 0644 90-beyond2lte-touchscreen.rules "$(UDEV_RULES_DIR)/90-beyond2lte-touchscreen.rules"
	install -m 0644 70-beyond2lte-touchscreen.hwdb "$(UDEV_HWDB_DIR)/70-beyond2lte-touchscreen.hwdb"
	systemd-hwdb update
	udevadm control --reload
	udevadm trigger --subsystem-match=input --action=change
	udevadm trigger --subsystem-match=iio --action=change
