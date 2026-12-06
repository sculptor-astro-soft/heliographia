# Heliographia — manchas solares y número de Wolf.
# GTK 2.24 + Cairo. Compila en Slackware 15.0 y en cualquier Linux con GTK 2.24.
#
#   make            programa
#   make test       pruebas del núcleo (no necesitan GTK)
#   make asan       pruebas con AddressSanitizer y UBSan
#   make install    PREFIX=/usr/local, DESTDIR para paquetes

PREFIX  ?= /usr/local
DATADIR ?= $(PREFIX)/share/heliographia
LOCALEDIR ?= $(PREFIX)/share/locale
DESTDIR ?=
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -D_FILE_OFFSET_BITS=64 -Wall -Wextra -Wno-unused-parameter
LDLIBS  += -lm

# Sin los archivos de desarrollo de GTK 2, pkg-config no devuelve nada y el compilador se detiene en
# «glib.h: No such file or directory». Se avisa antes, solo si se compila el programa (las pruebas no usan GTK).
ifneq ($(if $(MAKECMDGOALS),$(filter all heliographia install install-icon,$(MAKECMDGOALS)),si),)
ifneq ($(shell pkg-config --exists gtk+-2.0 2>/dev/null && echo si),si)
$(error Faltan pkg-config o los archivos de desarrollo de GTK 2 (gtk+-2.0). Debian/Ubuntu: sudo apt install build-essential pkg-config libgtk2.0-dev gettext ; Fedora: sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext ; Slackware 15: vienen con gtk+2)
endif
ifeq ($(shell command -v msgfmt 2>/dev/null),)
$(error Falta msgfmt para compilar las traducciones. Debian/Ubuntu: sudo apt install gettext ; Fedora: sudo dnf install gettext ; Slackware 15: paquete gettext-tools)
endif
endif

GTK_CFLAGS := $(shell pkg-config --cflags gtk+-2.0)
GTK_LIBS   := $(shell pkg-config --libs gtk+-2.0)

# Languages: the text in the sources is Spanish; po/<lang>.po translates it (see po/README)
LINGUAS = en fr pt
MO      = $(LINGUAS:%=locale/%/LC_MESSAGES/heliographia.mo)
I18N    = -DGETTEXT_PACKAGE='"heliographia"' -DLOCALEDIR='"$(LOCALEDIR)"'

APP  = heliographia
# core/: sin GTK. header, image, fits, bmp, load, stats y stretch vienen de
# Photometria; json de Uranographia; video, stack, surface, fft y enhance (el motor de apilado) de
# Planetographia, copiados tal cual; ephem, limb, obs y solarstack son propios.
CORE = core/header.o core/image.o core/fits.o core/bmp.o core/load.o core/stats.o core/stretch.o \
       core/json.o core/ephem.o core/limb.o core/obs.o \
       core/video.o core/fft.o core/stack.o core/surface.o core/enhance.o core/solarstack.o
SRC  = src/frameimg.o src/session.o src/cli.o src/dialogs.o src/splash.o src/i18n.o src/app_icon.o src/about.o src/sculptor_icons.o src/hg_icons.o src/app.o

all: $(APP) $(MO)

$(APP): $(CORE) $(SRC)
	$(CC) $(CFLAGS) -o $@ $^ $(GTK_LIBS) $(LDLIBS)

core/%.o: core/%.c core/*.h
	$(CC) $(CFLAGS) $(I18N) -c -o $@ $<

src/%.o: src/%.c src/*.h core/*.h
	$(CC) $(CFLAGS) -Wno-deprecated-declarations -DDATADIR='"$(DATADIR)"' $(I18N) $(GTK_CFLAGS) -c -o $@ $<

locale/%/LC_MESSAGES/heliographia.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt -c -o $@ $<

# po/heliographia.pot from the sources, and the translations brought up to date with it
pot:
	xgettext --from-code=UTF-8 -k_ -kN_ -kC_:1c,2 --add-comments=TRANSLATORS: --package-name=Heliographia \
	  --msgid-bugs-address=https://github.com/sculptor-astro-soft/heliographia/issues -o po/heliographia.pot core/*.c src/*.c
update-po: pot
	for l in $(LINGUAS); do msgmerge -q --backup=none -U po/$$l.po po/heliographia.pot; msgattrib --no-obsolete -o po/$$l.po po/$$l.po; done

tests/test_core: tests/test_core.c $(CORE:.o=.c) core/*.h
	$(CC) $(CFLAGS) -o $@ tests/test_core.c $(CORE:.o=.c) $(LDLIBS)

test: tests/test_core
	./tests/test_core

asan:
	$(CC) -std=gnu99 -D_FILE_OFFSET_BITS=64 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
	    -o tests/test_core_asan tests/test_core.c $(CORE:.o=.c) -lm
	./tests/test_core_asan

install: $(APP) $(MO)
	install -Dm755 $(APP) $(DESTDIR)$(PREFIX)/bin/$(APP)
	install -Dm644 data/themes/classic.gtkrc $(DESTDIR)$(DATADIR)/themes/classic.gtkrc
	for l in $(LINGUAS); do install -d $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES; \
	  install -m 644 locale/$$l/LC_MESSAGES/heliographia.mo $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/; done
	install -d $(DESTDIR)$(DATADIR)/fonts
	install -m 644 data/fonts/* $(DESTDIR)$(DATADIR)/fonts/
	install -Dm644 heliographia.desktop $(DESTDIR)$(PREFIX)/share/applications/heliographia.desktop
	install -Dm644 README.md $(DESTDIR)$(PREFIX)/share/doc/heliographia/README.md
	install -Dm644 docs/DISENO.md $(DESTDIR)$(PREFIX)/share/doc/heliographia/DISENO.md
	$(MAKE) install-icon

# The icon of Heliographia: the drawing of its splash medallion (art/icon, made by `make icon`)
ICON_SIZES = 16 22 24 32 48 64 128 256
install-icon:
	for s in $(ICON_SIZES); do install -d $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps; \
	  install -m 644 art/icon/heliographia-$$s.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps/heliographia.png; done
	install -d $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps
	install -m 644 art/icon/heliographia.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/
# si ya hay una caché de íconos en este PREFIX, se rehace: con una caché vieja el menú no ve el ícono nuevo
	if [ -z "$(DESTDIR)" ] && { [ -f $(PREFIX)/share/icons/hicolor/index.theme ] || \
	     [ -f $(PREFIX)/share/icons/hicolor/icon-theme.cache ]; }; then \
	  gtk-update-icon-cache -q -f -t $(PREFIX)/share/icons/hicolor || true; fi

# Redraws art/icon and src/app_icon_img.h (needs rsvg-convert)
icon:
	python3 tools/app_icon.py art/splash/heliographia.svg heliographia art/icon && mv art/icon/app_icon_img.h src/

# Lo instalado, sin preguntar ni tocar los archivos del usuario (para eso, ./uninstall.sh).
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(APP) $(DESTDIR)$(PREFIX)/share/applications/heliographia.desktop
	for l in $(LINGUAS); do rm -f $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/heliographia.mo; done
	rm -rf $(DESTDIR)$(DATADIR) $(DESTDIR)$(PREFIX)/share/doc/heliographia
	for s in $(ICON_SIZES); do rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps/heliographia.png; done
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/heliographia.svg
	if [ -z "$(DESTDIR)" ] && { [ -f $(PREFIX)/share/icons/hicolor/index.theme ] || \
	     [ -f $(PREFIX)/share/icons/hicolor/icon-theme.cache ]; }; then \
	  gtk-update-icon-cache -q -f -t $(PREFIX)/share/icons/hicolor || true; fi

clean:
	rm -rf locale
	rm -f $(APP) core/*.o src/*.o tests/test_core tests/test_core_asan

.PHONY: icon install-icon all test asan install uninstall clean pot update-po

tests/mksession: tests/mksession.c $(CORE:.o=.c) core/*.h
	$(CC) $(CFLAGS) -o $@ tests/mksession.c $(CORE:.o=.c) $(LDLIBS)
