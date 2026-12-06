# SPDX-License-Identifier: GPL-2.0-only

KDIR ?= $(CURDIR)/../../out

obj-m += s10-dram-probe.o
obj-m += s10-ect-probe.o

.PHONY: all modules clean

all: modules

modules:
	$(MAKE) -C $(KDIR) ARCH=arm64 LLVM=1 M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) ARCH=arm64 LLVM=1 M=$(CURDIR) clean
