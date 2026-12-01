# Heliographia — manchas solares y número de Wolf.
# GTK 2.24 + Cairo. Compila en Slackware 15.0 y en cualquier Linux con GTK 2.24.
#
#   make            programa
#   make test       pruebas del núcleo (no necesitan GTK)
#   make asan       pruebas con AddressSanitizer y UBSan
#   make install    PREFIX=/usr/local, DESTDIR para paquetes

PREFIX  ?= /usr/local
DATADIR ?= $(PREFIX)/share/heliographia
DESTDIR ?=
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Wno-unused-parameter
LDLIBS  += -lm

GTK_CFLAGS := $(shell pkg-config --cflags gtk+-2.0)
GTK_LIBS   := $(shell pkg-config --libs gtk+-2.0)

APP  = heliographia
# core/: sin GTK. header, image, fits, bmp, load, stats y stretch vienen de
# Photometria; json de Uranographia; ephem, limb y obs son propios.
CORE = core/header.o core/image.o core/fits.o core/bmp.o core/load.o core/stats.o core/stretch.o \
       core/json.o core/ephem.o core/limb.o core/obs.o
SRC  = src/frameimg.o src/session.o src/cli.o src/dialogs.o src/splash.o src/app.o

all: $(APP)

$(APP): $(CORE) $(SRC)
	$(CC) $(CFLAGS) -o $@ $^ $(GTK_LIBS) $(LDLIBS)

core/%.o: core/%.c core/*.h
	$(CC) $(CFLAGS) -c -o $@ $<

src/%.o: src/%.c src/*.h core/*.h
	$(CC) $(CFLAGS) -Wno-deprecated-declarations -DDATADIR='"$(DATADIR)"' $(GTK_CFLAGS) -c -o $@ $<

tests/test_core: tests/test_core.c $(CORE:.o=.c) core/*.h
	$(CC) $(CFLAGS) -o $@ tests/test_core.c $(CORE:.o=.c) $(LDLIBS)

test: tests/test_core
	./tests/test_core

asan:
	$(CC) -std=gnu99 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
	    -o tests/test_core_asan tests/test_core.c $(CORE:.o=.c) -lm
	./tests/test_core_asan

install: $(APP)
	install -Dm755 $(APP) $(DESTDIR)$(PREFIX)/bin/$(APP)
	install -Dm644 data/themes/classic.gtkrc $(DESTDIR)$(DATADIR)/themes/classic.gtkrc
	install -d $(DESTDIR)$(DATADIR)/fonts
	install -m 644 data/fonts/* $(DESTDIR)$(DATADIR)/fonts/
	install -Dm644 heliographia.desktop $(DESTDIR)$(PREFIX)/share/applications/heliographia.desktop
	install -Dm644 README.md $(DESTDIR)$(PREFIX)/share/doc/heliographia/README.md
	install -Dm644 docs/DISENO.md $(DESTDIR)$(PREFIX)/share/doc/heliographia/DISENO.md

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(APP) $(DESTDIR)$(PREFIX)/share/applications/heliographia.desktop
	rm -rf $(DESTDIR)$(DATADIR) $(DESTDIR)$(PREFIX)/share/doc/heliographia

clean:
	rm -f $(APP) core/*.o src/*.o tests/test_core tests/test_core_asan

.PHONY: all test asan install uninstall clean

tests/mksession: tests/mksession.c $(CORE:.o=.c) core/*.h
	$(CC) $(CFLAGS) -o $@ tests/mksession.c $(CORE:.o=.c) $(LDLIBS)
