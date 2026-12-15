# SPDX-License-Identifier: GPL-2.0-only
test:
	sh -n hooks/00-s10-watchdog.sh
	sh -n hooks-cleanup/99-s10-watchdog.sh
	python3 -m py_compile test-initramfs-watchdog.py
	python3 -m unittest -v test-initramfs-watchdog.py

.PHONY: test
