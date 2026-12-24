# Configurable install paths
PREFIX     ?= /usr/local
SYSCONFDIR ?= /etc
BINDIR      = $(PREFIX)/bin
UNITDIR    ?= $(PREFIX)/lib/systemd/system
# user_8k/ is a read-only-to-the-program data asset (usrp-rc never writes to
# it at runtime), not configuration -- it belongs under share/, not /etc.
DATADIR    ?= $(PREFIX)/share/usrp-rc
STATEDIR   ?= /var/local/usrp-rc

CC      ?= gcc
CFLAGS  += -std=c11 -O2 -Wall -Wextra -D_GNU_SOURCE -fPIE \
            $(shell pkg-config --cflags opus)
# The one source of the install paths: the program, the unit file and the defaults take
# them from here. After a change, make clean: make doesn't see a change of flags.
CFLAGS  += -DDATADIR='"$(DATADIR)"' -DSYSCONFDIR='"$(SYSCONFDIR)"' -DSTATEDIR='"$(STATEDIR)"'
SUBST    = sed -e '/^\# The template/d' -e 's|@BINDIR@|$(BINDIR)|g' -e 's|@SYSCONFDIR@|$(SYSCONFDIR)|g' \
               -e 's|@STATEDIR@|$(STATEDIR)|g'
LDFLAGS += -pie -pthread
LDLIBS  += $(shell pkg-config --libs opus) -lm

BUILDDIR  = build

SRCS = src/main.c \
       src/radio_mmdvm.c \
       src/radio_rbnano.c \
       src/rbnano_level.c \
       src/mixer.c \
       src/fm_dsp.c \
       src/pcm.c \
       src/gpio.c \
       src/net.c \
       src/config.c \
       src/ini.c \
       src/usrp_protocol.c \
       src/fm_protocol.c \
       src/opus_codec.c \
       src/link.c \
       src/jitter_buffer.c \
       src/tone.c \
       src/lpc.c \
       src/words.c \
       src/playlist.c \
       src/morse.c \
       src/vocab.c \
       src/message.c \
       src/ste.c \
       src/port.c \
       src/dtmf.c \
       src/command.c \
       src/crx.c \
       src/schedule.c \
       src/stats.c \
       src/log.c

OBJS     = $(patsubst %.c,$(BUILDDIR)/%.o,$(SRCS))
DEPFILES = $(OBJS:.o=.d)
TARGET   = $(BUILDDIR)/usrp-rc
CRX      = $(BUILDDIR)/usrp-crx

# tests/port_harness.c drives src/port.c's state machine directly with a
# fake clock (see the file for why) -- it needs everything port.c pulls
# in, but none of main.c's socket/pacing machinery.
HARNESS_SRCS = src/port.c \
               src/config.c \
               src/ini.c \
               src/usrp_protocol.c \
               src/vocab.c \
               src/tone.c \
               src/lpc.c \
               src/words.c \
               src/playlist.c \
               src/morse.c \
               src/message.c \
               src/schedule.c \
               src/fm_dsp.c \
               src/log.c
HARNESS_OBJS = $(patsubst %.c,$(BUILDDIR)/%.o,$(HARNESS_SRCS))
HARNESS      = $(BUILDDIR)/tests/port_harness

.PHONY: all clean install uninstall check rbnano-loop bench manual-pdf

all: $(TARGET) $(CRX)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# The control terminal, with the configuration editor. It checks the configuration with the
# daemon's own code.
CRX_OBJS = $(patsubst %,$(BUILDDIR)/src/%.o,confedit config ini message vocab words lpc \
             tone playlist morse schedule usrp_protocol fm_dsp log)
$(CRX): $(BUILDDIR)/src/crx_client.o $(BUILDDIR)/src/confstore.o $(CRX_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -lm

$(BUILDDIR)/src/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILDDIR)/tests/%.o: tests/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(HARNESS): $(BUILDDIR)/tests/port_harness.o $(HARNESS_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -lm

JITTER_TEST = $(BUILDDIR)/tests/jitter_buffer_test
JITTER_TEST_OBJS = $(BUILDDIR)/src/jitter_buffer.o

USRP_TEST = $(BUILDDIR)/tests/usrp_test

$(USRP_TEST): $(BUILDDIR)/tests/usrp_test.o $(BUILDDIR)/src/usrp_protocol.o
	$(CC) $(LDFLAGS) -o $@ $^

$(JITTER_TEST): $(BUILDDIR)/tests/jitter_buffer_test.o $(JITTER_TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^

DTMF_TEST = $(BUILDDIR)/tests/dtmf_test
DTMF_TEST_OBJS = $(BUILDDIR)/src/dtmf.o $(BUILDDIR)/src/command.o \
                 $(BUILDDIR)/src/tone.o $(BUILDDIR)/src/lpc.o $(BUILDDIR)/src/words.o $(BUILDDIR)/src/playlist.o $(BUILDDIR)/src/config.o $(BUILDDIR)/src/ini.o $(BUILDDIR)/src/usrp_protocol.o $(BUILDDIR)/src/fm_dsp.o $(BUILDDIR)/src/vocab.o \
                 $(BUILDDIR)/src/log.o

$(DTMF_TEST): $(BUILDDIR)/tests/dtmf_test.o $(DTMF_TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -lm

PLAYLIST_TEST = $(BUILDDIR)/tests/playlist_test

$(PLAYLIST_TEST): $(BUILDDIR)/tests/playlist_test.o $(BUILDDIR)/src/playlist.o $(BUILDDIR)/src/tone.o $(BUILDDIR)/src/lpc.o $(BUILDDIR)/src/words.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm

WORDS_TEST = $(BUILDDIR)/tests/words_test

$(WORDS_TEST): $(BUILDDIR)/tests/words_test.o $(BUILDDIR)/src/words.o $(BUILDDIR)/src/lpc.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm

STATS_TEST = $(BUILDDIR)/tests/stats_test
STATS_TEST_OBJS = $(BUILDDIR)/src/stats.o $(BUILDDIR)/src/log.o

$(STATS_TEST): $(BUILDDIR)/tests/stats_test.o $(STATS_TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^

CONFIG_TEST = $(BUILDDIR)/tests/config_test
CONFIG_TEST_OBJS = $(filter-out $(BUILDDIR)/src/port.o,$(HARNESS_OBJS))

$(CONFIG_TEST): $(BUILDDIR)/tests/config_test.o $(CONFIG_TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -lm

LINK_TEST = $(BUILDDIR)/tests/link_test
LINK_TEST_OBJS = $(BUILDDIR)/src/link.o $(BUILDDIR)/src/jitter_buffer.o $(BUILDDIR)/src/net.o \
                 $(BUILDDIR)/src/opus_codec.o $(CONFIG_TEST_OBJS)

$(LINK_TEST): $(BUILDDIR)/tests/link_test.o $(LINK_TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

CONFEDIT_TEST = $(BUILDDIR)/tests/confedit_test

$(CONFEDIT_TEST): $(BUILDDIR)/tests/confedit_test.o $(BUILDDIR)/src/confstore.o $(CRX_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -lm

SETTINGS_LIST = $(BUILDDIR)/tests/settings_list

$(SETTINGS_LIST): $(BUILDDIR)/tests/settings_list.o $(CONFIG_TEST_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ -lm

FRAME_TEST = $(BUILDDIR)/tests/frame_test

$(FRAME_TEST): $(BUILDDIR)/tests/frame_test.o $(BUILDDIR)/src/ste.o $(BUILDDIR)/src/fm_protocol.o \
               $(BUILDDIR)/src/opus_codec.o $(BUILDDIR)/src/log.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

FM_DSP_TEST = $(BUILDDIR)/tests/fm_dsp_test

$(FM_DSP_TEST): $(BUILDDIR)/tests/fm_dsp_test.o $(BUILDDIR)/src/fm_dsp.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm

# Hardware loop test for the rb-nano interface: not part of check. See the file.
RBNANO_LOOP = $(BUILDDIR)/tests/rbnano_loop
$(RBNANO_LOOP): $(BUILDDIR)/tests/rbnano_loop.o $(BUILDDIR)/src/fm_dsp.o $(BUILDDIR)/src/pcm.o $(BUILDDIR)/src/mixer.o $(BUILDDIR)/src/log.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm
rbnano-loop: $(RBNANO_LOOP)

# The bench tools (tests/bench/README.md): built, not run, so a change to fm_dsp.h that
# breaks one shows in make check.
BENCH = $(patsubst tests/bench/%.c,$(BUILDDIR)/bench/%,$(wildcard tests/bench/*.c))
$(BUILDDIR)/bench/%: tests/bench/%.c $(BUILDDIR)/src/fm_dsp.o
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Isrc $(LDFLAGS) -o $@ $^ -lm
bench: $(BENCH) $(RBNANO_LOOP)

# Run from the repo root -- tests/harness.conf and tones.conf are relative.
# The reflector shares five of usrp-rc's source files, so its tests run here too, and
# so do the sample producers'.
check: $(TARGET) $(HARNESS) $(JITTER_TEST) $(DTMF_TEST) $(PLAYLIST_TEST) $(WORDS_TEST) $(STATS_TEST) $(CONFIG_TEST) $(FRAME_TEST) $(FM_DSP_TEST) $(USRP_TEST) $(LINK_TEST) \
       $(CONFEDIT_TEST) $(CRX) $(SETTINGS_LIST) bench
	./$(HARNESS)
	./$(JITTER_TEST)
	./$(USRP_TEST)
	./$(LINK_TEST)
	./$(DTMF_TEST)
	./$(PLAYLIST_TEST)
	./$(WORDS_TEST)
	./$(STATS_TEST)
	./$(CONFIG_TEST)
	./$(CONFEDIT_TEST)
	python3 -I tests/reload_test.py $(TARGET) $(CRX)
	./$(FRAME_TEST)
	./$(FM_DSP_TEST)
	./$(TARGET) --check usrp-rc.conf.sample
	./$(TARGET) --check usrp-rc.conf.full
	python3 -I tests/settings_check.py ./$(SETTINGS_LIST)
	python3 -I tests/docs_check.py
	$(MAKE) -C reflector check
	cd producers/metar && python3 -m unittest -q test_metar
	cd producers/nws && python3 -m unittest -q test_nws
	cd producers/mmdvm && python3 -m unittest -q test_mmdvm

# MANUAL.md for print. Needs WeasyPrint and Python-Markdown (Debian: weasyprint,
# python3-markdown). About 1.5 minutes on a Pi.
manual-pdf: $(BUILDDIR)/MANUAL.pdf
$(BUILDDIR)/MANUAL.pdf: MANUAL.md tools/manual_pdf.py tests/docs_check.py
	@mkdir -p $(@D)
	python3 -I tools/manual_pdf.py MANUAL.md $@

-include $(DEPFILES)
-include $(wildcard $(BUILDDIR)/src/*.d)
-include $(wildcard $(BUILDDIR)/tests/*.d)

clean:
	rm -rf $(BUILDDIR)

install: $(TARGET) $(CRX)
	install -Dm755 $(TARGET)                  $(DESTDIR)$(BINDIR)/usrp-rc
	install -Dm755 $(CRX)                     $(DESTDIR)$(BINDIR)/usrp-crx
	install -Dm644 usrp-rc.conf.sample         $(DESTDIR)$(SYSCONFDIR)/usrp-rc/usrp-rc.conf.sample
	install -Dm644 usrp-rc.conf.full           $(DESTDIR)$(SYSCONFDIR)/usrp-rc/usrp-rc.conf.full
	install -Dm644 tones.conf                  $(DESTDIR)$(DATADIR)/tones.conf
	@mkdir -p $(DESTDIR)$(UNITDIR)
	$(SUBST) systemd/usrp-rc.service.in > $(DESTDIR)$(UNITDIR)/usrp-rc.service
	install -dm755 $(DESTDIR)$(STATEDIR)
	@# The stock voice is in the program. Its word list is for producers, which check their
	@# words. Versions to 2.0 had the voice as WAV files in vocab_8k/.
	sed -n 's/^WORD(\([A-Z0-9_]*\),.*/\1/p' src/words.inc > $(DESTDIR)$(DATADIR)/words.txt
	@rm -rf $(DESTDIR)$(DATADIR)/vocab_8k
	install -Dm644 user_8k/README.md          $(DESTDIR)$(DATADIR)/user_8k/README.md
	@# The example site clips go in only if absent: a site clip of that name is the site's.
	@for f in user_8k/chime_high.wav user_8k/chime_low.wav; do \
		[ -e $(DESTDIR)$(DATADIR)/$$f ] || install -m644 $$f $(DESTDIR)$(DATADIR)/$$f; \
	done
	@# Members of this group may use the control terminal and configuration editor. The MMDVM suite
	@# runs as user mmdvm, the usual operator account on such a host, so it joins.
	@if [ -z "$(DESTDIR)" ] && ! getent group usrp-rc >/dev/null; then \
		groupadd --system usrp-rc && echo "usrp-rc: created group usrp-rc for usrp-crx"; \
	fi
	@if [ -z "$(DESTDIR)" ] && id -u mmdvm >/dev/null 2>&1 && ! id -nG mmdvm | grep -qw usrp-rc; then \
		usermod -aG usrp-rc mmdvm && echo "usrp-rc: added user mmdvm to group usrp-rc"; \
	fi
	@# The group may also edit the configuration. The owner stays.
	@if [ -z "$(DESTDIR)" ]; then \
		if [ ! -f $(SYSCONFDIR)/usrp-rc/usrp-rc.conf ]; then \
			cp $(SYSCONFDIR)/usrp-rc/usrp-rc.conf.sample $(SYSCONFDIR)/usrp-rc/usrp-rc.conf; \
			echo "usrp-rc: installed default config at $(SYSCONFDIR)/usrp-rc/usrp-rc.conf"; \
		else \
			echo "usrp-rc: existing config preserved at $(SYSCONFDIR)/usrp-rc/usrp-rc.conf"; \
		fi; \
		chgrp usrp-rc $(SYSCONFDIR)/usrp-rc $(SYSCONFDIR)/usrp-rc/usrp-rc.conf; \
		chmod g+rwxs $(SYSCONFDIR)/usrp-rc; \
		chmod g+rw $(SYSCONFDIR)/usrp-rc/usrp-rc.conf; \
	fi

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/usrp-rc
	rm -f $(DESTDIR)$(BINDIR)/usrp-crx
	rm -f $(DESTDIR)$(UNITDIR)/usrp-rc.service
	rm -rf $(DESTDIR)$(DATADIR)/vocab_8k
	rm -f $(DESTDIR)$(DATADIR)/words.txt
	rm -f $(DESTDIR)$(DATADIR)/tones.conf
	rm -f $(DESTDIR)$(DATADIR)/user_8k/README.md
	@echo "usrp-rc: config at $(SYSCONFDIR)/usrp-rc/ preserved — remove manually if desired"
	@echo "usrp-rc: usage figures in $(STATEDIR)/ preserved — remove manually if desired"
	@echo "usrp-rc: any of your own clips in $(DATADIR)/user_8k/ preserved — remove manually if desired"
