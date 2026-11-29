# SPDX-License-Identifier: GPL-2.0-only

KDIR ?= $(CURDIR)/../../out

obj-m += s10-nfc-clkout.o

.PHONY: all modules clean test

all: test

modules:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean

test:
	python3 -m py_compile s10-nfc-trigger.py test-nfc-trigger.py
	python3 test-nfc-trigger.py
