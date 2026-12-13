# SPDX-License-Identifier: GPL-2.0-only
CC ?= gcc
PKG_CONFIG ?= pkg-config
PREFIX ?= /usr/local
LIBDIR ?= $(PREFIX)/lib/aarch64-linux-gnu
SYSTEMD_USER_DROPIN_DIR ?= /etc/systemd/user/org.gnome.SettingsDaemon.Power.service.d

CFLAGS ?= -O2 -Wall -Wextra -Werror
GIO_CFLAGS := $(shell $(PKG_CONFIG) --cflags gio-2.0 gobject-2.0 glib-2.0)
GIO_LIBS := $(shell $(PKG_CONFIG) --libs gio-2.0 gobject-2.0 glib-2.0)

LIB := libbeyond2lte-gsd-no-ambient.so
TEST_BIN := test-gsd-power-no-ambient

all: $(LIB)

$(LIB): gsd-power-no-ambient.c
	$(CC) $(CFLAGS) -fPIC -shared $(GIO_CFLAGS) -o $@ $< $(GIO_LIBS) -ldl

$(TEST_BIN): test-gsd-power-no-ambient.c
	$(CC) $(CFLAGS) $(GIO_CFLAGS) -o $@ $< $(GIO_LIBS)

test: $(LIB) $(TEST_BIN)
	@tmpdir=$$(mktemp -d); \
	trap 'rm -rf "$$tmpdir"' EXIT; \
	printf '%s\n' \
	  '<schemalist>' \
	  '  <schema id="org.omnipha.test.power" path="/org/omnipha/test/power/">' \
	  '    <key name="ambient-enabled" type="b"><default>false</default></key>' \
	  '  </schema>' \
	  '</schemalist>' > "$$tmpdir/org.omnipha.test.power.gschema.xml"; \
	glib-compile-schemas "$$tmpdir"; \
	TEST_SCHEMA_DIR="$$tmpdir" ./$(TEST_BIN) --baseline; \
	TEST_SCHEMA_DIR="$$tmpdir" LD_PRELOAD="$(CURDIR)/$(LIB)" ./$(TEST_BIN) --suppressed; \
	echo "PASS: $(TEST_BIN) baseline + suppressed"

install: $(LIB)
	install -D -m 0755 $(LIB) $(DESTDIR)$(LIBDIR)/$(LIB)
	install -D -m 0644 10-beyond2lte-gsd-no-ambient.conf \
		$(DESTDIR)$(SYSTEMD_USER_DROPIN_DIR)/10-beyond2lte-no-ambient.conf

clean:
	rm -f $(LIB) $(TEST_BIN)

.PHONY: all test install clean
