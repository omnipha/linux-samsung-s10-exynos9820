# SPDX-License-Identifier: GPL-2.0-only
CC ?= gcc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local
LIBDIR ?= $(PREFIX)/lib/aarch64-linux-gnu
SYSTEMD_SYS_DIR ?= /etc/systemd/system

CFLAGS ?= -O2 -Wall -Wextra -Werror
GLIB_CFLAGS := $(shell $(PKG_CONFIG) --cflags glib-2.0)
GLIB_LIBS := $(shell $(PKG_CONFIG) --libs glib-2.0)

LIB := libbeyond2lte-glib-log-filter.so
TEST_BIN := test-glib-log-filter

all: $(LIB)

$(LIB): beyond2lte-glib-log-filter.c
	$(CC) $(CFLAGS) -fPIC -shared $(GLIB_CFLAGS) -o $@ $< $(GLIB_LIBS) -ldl

$(TEST_BIN): test-glib-log-filter.c
	$(CC) $(CFLAGS) $(GLIB_CFLAGS) -o $@ $< $(GLIB_LIBS)

test: $(LIB) $(TEST_BIN)
	./$(TEST_BIN) --baseline
	LD_PRELOAD="$(CURDIR)/$(LIB)" ./$(TEST_BIN) --suppressed
	@echo "PASS: $(TEST_BIN) baseline + suppressed"

install: $(LIB)
	install -D -m 0755 $(LIB) $(DESTDIR)$(LIBDIR)/$(LIB)
	install -D -m 0644 10-beyond2lte-iio-no-switch-warn.conf \
		$(DESTDIR)$(SYSTEMD_SYS_DIR)/iio-sensor-proxy.service.d/10-beyond2lte-no-switch-warn.conf
	install -D -m 0644 10-beyond2lte-upower-wireless.conf \
		$(DESTDIR)$(SYSTEMD_SYS_DIR)/upower.service.d/10-beyond2lte-wireless-type.conf

clean:
	rm -f $(LIB) $(TEST_BIN)

.PHONY: all test install clean
