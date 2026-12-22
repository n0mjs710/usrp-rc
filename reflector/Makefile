# usrp-reflector: the USRP conference bridge for usrp-rc repeaters. Not part of the
# usrp-rc build: run make and make install here, in reflector/.

PREFIX     ?= /usr/local
SYSCONFDIR ?= /etc
BINDIR      = $(PREFIX)/bin
UNITDIR    ?= $(PREFIX)/lib/systemd/system

CC      ?= gcc
CFLAGS  += -std=c11 -O2 -Wall -Wextra -D_GNU_SOURCE -fPIE \
            $(shell pkg-config --cflags opus)
# The one source of the install paths, as in the top-level Makefile.
CFLAGS  += -DSYSCONFDIR='"$(SYSCONFDIR)"'
SUBST    = sed -e '/^\# The template/d' -e 's|@BINDIR@|$(BINDIR)|g' -e 's|@SYSCONFDIR@|$(SYSCONFDIR)|g'
LDFLAGS += -pie
LDLIBS  += $(shell pkg-config --libs opus) -lm

BUILDDIR = build

# The protocol, Opus, config reader, log and sockets are usrp-rc's own code.
SRCS = reflector.c \
       ../src/usrp_protocol.c \
       ../src/opus_codec.c \
       ../src/ini.c \
       ../src/log.c \
       ../src/net.c

OBJS     = $(patsubst %.c,$(BUILDDIR)/%.o,$(notdir $(SRCS)))
DEPFILES = $(OBJS:.o=.d)
TARGET   = $(BUILDDIR)/usrp-reflector

vpath %.c . ../src

.PHONY: all clean install uninstall check

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILDDIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

check: $(TARGET)
	./$(TARGET) --check -c usrp-reflector.conf.sample
	python3 -I tests/reflector_test.py ./$(TARGET)

clean:
	rm -rf $(BUILDDIR)

install: $(TARGET)
	install -Dm755 $(TARGET)                    $(DESTDIR)$(BINDIR)/usrp-reflector
	install -Dm644 usrp-reflector.conf.sample   $(DESTDIR)$(SYSCONFDIR)/usrp-rc/usrp-reflector.conf.sample
	@mkdir -p $(DESTDIR)$(UNITDIR)
	$(SUBST) usrp-reflector.service.in > $(DESTDIR)$(UNITDIR)/usrp-reflector.service
	@if [ -z "$(DESTDIR)" ]; then \
		if [ ! -f $(SYSCONFDIR)/usrp-rc/usrp-reflector.conf ]; then \
			cp $(SYSCONFDIR)/usrp-rc/usrp-reflector.conf.sample $(SYSCONFDIR)/usrp-rc/usrp-reflector.conf; \
			echo "usrp-reflector: installed default config at $(SYSCONFDIR)/usrp-rc/usrp-reflector.conf"; \
		else \
			echo "usrp-reflector: existing config preserved at $(SYSCONFDIR)/usrp-rc/usrp-reflector.conf"; \
		fi; \
	fi

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/usrp-reflector
	rm -f $(DESTDIR)$(UNITDIR)/usrp-reflector.service
	@echo "usrp-reflector: config at $(SYSCONFDIR)/usrp-rc/ preserved — remove manually if desired"

-include $(DEPFILES)
