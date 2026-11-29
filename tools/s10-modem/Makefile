# SPDX-License-Identifier: GPL-2.0-only

KDIR ?= $(CURDIR)/../../out-dtb

.PHONY: all modules clean test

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
