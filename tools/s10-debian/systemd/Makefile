# SPDX-License-Identifier: GPL-2.0-only
TEST := test-systemd-configs.py

all:

test:
	python3 -m py_compile $(TEST)
	python3 -m unittest -v $(TEST)

.PHONY: all test
