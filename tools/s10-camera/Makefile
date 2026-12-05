CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
LDFLAGS ?= -lm
DESTDIR ?=
PREFIX ?= /usr/local

all: s5k2l4-capture s5k3j1-capture s5k3p9-capture s5k3m3-capture s5k4ha-capture s10-focus-sweep

s5k2l4-capture: s5k2l4-capture.c s10-ae.c s10-ae.h
	$(CC) $(CFLAGS) -o $@ s5k2l4-capture.c s10-ae.c $(LDFLAGS)

s5k3j1-capture: s5k3j1-capture.c s5k-capture-common.c s5k-capture-common.h
	$(CC) $(CFLAGS) -o $@ s5k3j1-capture.c s5k-capture-common.c $(LDFLAGS)

s5k3p9-capture: s5k3p9-capture.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

s5k3m3-capture: s5k3m3-capture.c s5k-capture-common.c s5k-capture-common.h
	$(CC) $(CFLAGS) -o $@ s5k3m3-capture.c s5k-capture-common.c $(LDFLAGS)

s5k4ha-capture: s5k4ha-capture.c s5k-capture-common.c s5k-capture-common.h
	$(CC) $(CFLAGS) -o $@ s5k4ha-capture.c s5k-capture-common.c $(LDFLAGS)

s10-focus-sweep: s10-focus-sweep.c s10-ae.c s10-ae.h
	$(CC) $(CFLAGS) -o $@ s10-focus-sweep.c s10-ae.c $(LDFLAGS)

install: s5k2l4-capture s5k3j1-capture s5k3p9-capture s5k3m3-capture s5k4ha-capture s10-focus-sweep
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 s5k2l4-capture $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k2l4-capture-onboot $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k3j1-capture $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k3j1-capture-onboot $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k3p9-capture $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k3p9-capture-onboot $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k3m3-capture $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k3m3-capture-onboot $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k4ha-capture $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s5k4ha-capture-onboot $(DESTDIR)$(PREFIX)/bin/
	install -m 755 s10-focus-sweep $(DESTDIR)$(PREFIX)/bin/
	install -d $(DESTDIR)/etc/systemd/system
	install -m 644 s5k2l4-capture.service $(DESTDIR)/etc/systemd/system/

clean:
	rm -f s5k2l4-capture s5k3j1-capture s5k3p9-capture s5k3m3-capture s5k4ha-capture s10-focus-sweep

.PHONY: all install clean
