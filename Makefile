# Heliographia — manchas solares y número de Wolf.
# GTK 2.24 + Cairo. Compila en Slackware 15.0, en cualquier Linux con GTK 2.24 y en FreeBSD (con gmake).
#
#   make            programa
#   make test       pruebas del núcleo (no necesitan GTK)
#   make asan       pruebas con AddressSanitizer y UBSan
#   make install    PREFIX=/usr/local, DESTDIR para paquetes
#   make windows    el programa para Windows 7 en adelante, desde Linux (ver más abajo)

PREFIX  ?= /usr/local
DATADIR ?= $(PREFIX)/share/heliographia
LOCALEDIR ?= $(PREFIX)/share/locale
DESTDIR ?=
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -D_FILE_OFFSET_BITS=64 -Wall -Wextra -Wno-unused-parameter
LDLIBS  += -lm

# FreeBSD y los otros BSD: gettext está en los paquetes (LOCALBASE), no en el sistema
include tools/sas-bsd.mk
CFLAGS  += $(SAS_CPPFLAGS)
LDLIBS  += $(SAS_LIBS)

# Sin los archivos de desarrollo de GTK 2, pkg-config no devuelve nada y el compilador se detiene en
# «glib.h: No such file or directory». Se avisa antes, solo si se compila el programa (las pruebas no usan GTK).
ifneq ($(if $(MAKECMDGOALS),$(filter all heliographia install install-icon,$(MAKECMDGOALS)),si),)
ifneq ($(shell pkg-config --exists gtk+-2.0 2>/dev/null && echo si),si)
$(error Faltan pkg-config o los archivos de desarrollo de GTK 2 (gtk+-2.0). Debian/Ubuntu: sudo apt install build-essential pkg-config libgtk2.0-dev gettext ; Fedora: sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext ; Slackware 15: vienen con gtk+2 ; FreeBSD: pkg install gtk2 pkgconf gettext-tools gmake)
endif
ifeq ($(shell command -v msgfmt 2>/dev/null),)
$(error Falta msgfmt para compilar las traducciones. Debian/Ubuntu: sudo apt install gettext ; Fedora: sudo dnf install gettext ; Slackware 15: paquete gettext-tools ; FreeBSD: pkg install gettext-tools)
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
       core/video.o core/fft.o core/stack.o core/surface.o core/enhance.o core/solarstack.o core/sas_compat.o
SRC  = src/frameimg.o src/session.o src/cli.o src/dialogs.o src/splash.o src/i18n.o src/app_icon.o src/about.o src/help.o src/sculptor_icons.o src/hg_icons.o src/app.o

all: $(APP) $(MO)

$(APP): $(CORE) $(SRC)
	$(CC) $(CFLAGS) -o $@ $^ $(GTK_LIBS) $(LDLIBS)

core/%.o: core/%.c core/*.h
	$(CC) $(CFLAGS) $(I18N) -c -o $@ $<

# La guía de uso (docs/ayuda/*.txt) va dentro del programa: ver src/help.h.
src/help_text.h: docs/ayuda/*.txt tools/make_help.sh
	sh tools/make_help.sh

src/dialogs.o: src/help_text.h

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
	    $(SAS_CPPFLAGS) -o tests/test_core_asan tests/test_core.c $(CORE:.o=.c) -lm $(SAS_LIBS)
	./tests/test_core_asan

install: $(APP) $(MO)
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(DATADIR)/themes $(DESTDIR)$(DATADIR)/fonts \
	  $(DESTDIR)$(PREFIX)/share/applications $(DESTDIR)$(PREFIX)/share/doc/heliographia
	install -m 755 $(APP) $(DESTDIR)$(PREFIX)/bin/$(APP)
	install -m 644 data/themes/classic.gtkrc $(DESTDIR)$(DATADIR)/themes/classic.gtkrc
	for l in $(LINGUAS); do install -d $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES; \
	  install -m 644 locale/$$l/LC_MESSAGES/heliographia.mo $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/; done
	install -m 644 data/fonts/* $(DESTDIR)$(DATADIR)/fonts/
	install -m 644 heliographia.desktop $(DESTDIR)$(PREFIX)/share/applications/heliographia.desktop
	install -m 644 README.md docs/DISENO.md $(DESTDIR)$(PREFIX)/share/doc/heliographia/
	install -m 755 uninstall.sh $(DESTDIR)$(DATADIR)/uninstall.sh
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

# Lo instalado, sin preguntar y sin tocar los archivos del usuario (para eso, ./uninstall.sh).
# Con un PREFIX en la carpeta personal, deja la carpeta de datos si también tiene archivos del usuario.
uninstall:
	sh uninstall.sh --prefix $(DESTDIR)$(PREFIX) --keep-data --yes

# ---------------------------------------------------------------- Windows
# Desde Linux, con MinGW-w64 y la pila de GTK2 para Windows 7 que arma observatorium/windows/build-deps.sh:
#   make windows WINROOT=…/observatorium/windows/build/i686/root
# Deja en build-win/ heliographia.exe, las pruebas (test_core.exe) y las traducciones. El zip con todo lo
# que hace falta para abrirlo (DLL, tema, fuentes) lo arma observatorium/windows/make-app.sh.
WINHOST ?= i686-w64-mingw32
WINROOT ?=
WB      := build-win
WPKG     = PKG_CONFIG_LIBDIR=$(WINROOT)/lib/pkgconfig PKG_CONFIG_PATH= PKG_CONFIG_SYSROOT_DIR= pkg-config
WCFLAGS  = -O2 -g -fno-omit-frame-pointer -std=gnu99 -D_FILE_OFFSET_BITS=64 -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -mms-bitfields \
           -Wall -Wextra -Wno-unused-parameter $(if $(filter i686%,$(WINHOST)),-march=i686 -msse2 -mfpmath=sse) \
           -I$(WINROOT)/include
WCORE    = $(CORE:%.o=$(WB)/%.o)
WSRC     = $(SRC:%.o=$(WB)/%.o) $(WB)/src/heliographia-rc.o

windows:
	@[ -n "$(WINROOT)" ] && [ -f "$(WINROOT)/lib/pkgconfig/gtk+-2.0.pc" ] || { echo "Falta WINROOT: la pila de \
	observatorium/windows (sh windows/build-deps.sh), por ejemplo WINROOT=…/windows/build/i686/root"; exit 1; }
	@command -v $(WINHOST)-gcc >/dev/null || { echo "Falta $(WINHOST)-gcc (Debian/Ubuntu: apt install gcc-mingw-w64-i686)"; exit 1; }
	$(MAKE) $(WB)/$(APP).exe $(WB)/test_core.exe $(LINGUAS:%=$(WB)/locale/%/LC_MESSAGES/heliographia.mo)

$(WB)/$(APP).exe: $(WCORE) $(WSRC)
	$(WINHOST)-gcc -mwindows -static-libgcc -o $@ $^ $$($(WPKG) --libs gtk+-2.0) -lintl -lgdi32 -lshell32 -lm

$(WB)/test_core.exe: tests/test_core.c $(WCORE)
	$(WINHOST)-gcc $(WCFLAGS) -static-libgcc -o $@ $^ -L$(WINROOT)/lib -lintl -lgdi32 -lshell32 -lm

$(WB)/core/%.o: core/%.c core/*.h
	@mkdir -p $(dir $@)
	$(WINHOST)-gcc $(WCFLAGS) $(I18N) -c -o $@ $<

$(WB)/src/dialogs.o: src/help_text.h

$(WB)/src/%.o: src/%.c src/*.h core/*.h
	@mkdir -p $(dir $@)
	$(WINHOST)-gcc $(WCFLAGS) -Wno-deprecated-declarations -DDATADIR='"share/heliographia"' $(I18N) \
	    $$($(WPKG) --cflags gtk+-2.0) -c -o $@ $<

$(WB)/src/heliographia-rc.o: src/heliographia.rc art/icon/heliographia.ico
	@mkdir -p $(dir $@)
	$(WINHOST)-windres -I. -o $@ $<

$(WB)/locale/%/LC_MESSAGES/heliographia.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt -c -o $@ $<

clean:
	rm -rf locale $(WB)
	rm -f $(APP) core/*.o src/*.o tests/test_core tests/test_core_asan

.PHONY: icon install-icon all test asan install uninstall clean pot update-po windows

tests/mksession: tests/mksession.c $(CORE:.o=.c) core/*.h
	$(CC) $(CFLAGS) -o $@ tests/mksession.c $(CORE:.o=.c) $(LDLIBS)
