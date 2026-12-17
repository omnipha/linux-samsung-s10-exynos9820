# SPDX-License-Identifier: GPL-2.0-or-later

.PHONY: all test check

all: check

test:
	python3 test-haptic-selection.py
	python3 s10-haptic-measure.py --self-test

check: test
	python3 -m py_compile s10-haptic-measure.py test-haptic-selection.py
	sh -n 10-beyond2lte-haptic.conf s10-haptic-check.sh
	sh s10-haptic-check.sh
