# SPDX-License-Identifier: GPL-2.0-only
DESTDIR ?=
UCM2_DIR ?= /usr/share/alsa/ucm2

.PHONY: all test install clean

all: test

test:
	@for f in Samsung/s10-abox/s10-abox.conf Samsung/s10-abox/HiFi.conf Samsung/s10-abox/VoiceCall.conf \
	          Samsung/s10-mic/s10-mic.conf Samsung/s10-mic/HiFi.conf Samsung/s10-mic/VoiceCall.conf; do \
		test -s "$$f" || { echo "missing $$f" >&2; exit 1; }; \
	done
	@grep -q '^Syntax 4$$' Samsung/s10-abox/s10-abox.conf
	@grep -q '^Syntax 4$$' Samsung/s10-mic/s10-mic.conf
	@echo "alsa-ucm2 configs OK"

install:
	install -d "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-abox" "$(DESTDIR)$(UCM2_DIR)/conf.d/s10-abox"
	install -m 0644 Samsung/s10-abox/s10-abox.conf "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-abox/s10-abox.conf"
	install -m 0644 Samsung/s10-abox/HiFi.conf "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-abox/HiFi.conf"
	install -m 0644 Samsung/s10-abox/VoiceCall.conf "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-abox/VoiceCall.conf"
	ln -sfn ../../Samsung/s10-abox/s10-abox.conf "$(DESTDIR)$(UCM2_DIR)/conf.d/s10-abox/s10-abox.conf"
	install -d "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-mic" "$(DESTDIR)$(UCM2_DIR)/conf.d/s10-mic"
	install -m 0644 Samsung/s10-mic/s10-mic.conf "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-mic/s10-mic.conf"
	install -m 0644 Samsung/s10-mic/HiFi.conf "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-mic/HiFi.conf"
	install -m 0644 Samsung/s10-mic/VoiceCall.conf "$(DESTDIR)$(UCM2_DIR)/Samsung/s10-mic/VoiceCall.conf"
	ln -sfn ../../Samsung/s10-mic/s10-mic.conf "$(DESTDIR)$(UCM2_DIR)/conf.d/s10-mic/s10-mic.conf"

clean:
	@true
