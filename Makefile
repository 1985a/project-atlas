CC ?= gcc

PKGS = libpipewire-0.3 wireplumber-0.5 json-glib-1.0 gio-2.0 gio-unix-2.0 alsa

# CFLAGS, CPPFLAGS, LDFLAGS y LDLIBS quedan para el usuario (`make CFLAGS=-O3` no
# pierde los includes ni las librerías); lo imprescindible va en las variables ATLAS_*.
CFLAGS ?= -O2
ATLAS_CPPFLAGS = -Iinclude -Iinclude/common $(shell pkg-config --cflags $(PKGS))
ATLAS_CFLAGS   = -std=gnu17 -Wall -Wextra -MMD -MP
# Protecciones del ejecutable: detectar pilas pisadas y tablas de enlace de solo lectura
ATLAS_CFLAGS  += -fstack-protector-strong
ATLAS_LDFLAGS  = -Wl,-z,relro,-z,now
ATLAS_LDLIBS   = $(shell pkg-config --libs $(PKGS)) -lm

# Instalación: por defecto en el usuario (no necesita root ni espacio en /).
#   make install                      -> ~/.local
#   sudo make install PREFIX=/usr     -> sistema
PREFIX ?= $(HOME)/.local
DESTDIR ?=
BINDIR   = $(DESTDIR)$(PREFIX)/bin
SHAREDIR = $(DESTDIR)$(PREFIX)/share/audio-profile
LIBDIR   = $(DESTDIR)$(PREFIX)/lib/audio-profile
APPSDIR  = $(DESTDIR)$(PREFIX)/share/applications
ICONDIR  = $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps
ifeq ($(PREFIX),$(HOME)/.local)
UNITDIR  = $(DESTDIR)$(HOME)/.config/systemd/user
else
UNITDIR  = $(DESTDIR)$(PREFIX)/lib/systemd/user
endif

SRC = \
	src/main.c \
	src/atlas_util.c src/atlas_audio.c src/atlas_probe.c src/atlas_health.c \
	src/atlas_doctor.c src/atlas_rt.c src/atlas_recover.c src/atlas_hwdb.c src/atlas_dsp.c \
	src/atlas_auto.c src/atlas_watch.c src/atlas_base.c src/atlas_steam.c src/atlas_genre.c src/atlas_mpd.c src/atlas_eq.c src/atlas_nowplaying.c src/atlas_output.c src/atlas_tune.c \
	src/atlas_ee.c src/atlas_smartvol.c src/atlas_i18n.c src/atlas_speakers.c src/atlas_transfer.c src/atlas_silence.c src/atlas_deps.c \
	src/profile.c src/profile_apply.c \
	src/pipewire_cmd.c \
	src/status.c \
	src/latency.c \
	src/monitor.c \
	src/backup.c \
	src/ppm_pipewire.c \
	src/ppm_context.c \
	src/ppm_node.c \
	src/ppm_port.c \
	src/ppm_link.c \
	src/ppm_graph.c \
	src/ppm_control.c \
	src/common/ppm_lookup.c \
	src/ppm_metadata.c \
	src/ppm_default.c \
	src/ppm_volume.c \
	src/ppm_profile_state.c \
	src/ppm_alsa_preset.c \
	src/ppm_wp_core.c \
	src/ppm_wp_objects.c \
	src/common/ppm_exec.c \
	src/ppm_registry.c \
	src/ppm_device.c

OBJ = $(SRC:.c=.o)
DEP = $(OBJ:.o=.d)

# Todo lo que hace falta en Arch Linux para compilar y usar Atlas (la misma lista está en el
# README; tests/test_arch_deps.py comprueba que coinciden).
ARCH_DEPS = base-devel git pipewire pipewire-audio pipewire-pulse pipewire-alsa wireplumber rtkit \
	alsa-lib alsa-utils libpulse json-glib glib2 gtk4 libadwaita python-gobject python-cairo \
	libdbusmenu-glib adwaita-icon-theme ttf-jetbrains-mono libnotify polkit curl easyeffects \
	lsp-plugins-lv2 mda.lv2

.DEFAULT_GOAL := all
# --needed: no reinstala lo que ya está. pacman enseña la lista y pide confirmación.
deps-arch:
	sudo pacman -S --needed $(ARCH_DEPS)

.PHONY: all deps-arch clean test test-asan lint install install-gui install-root uninstall uninstall-root run-gui print-src

print-src:
	@echo $(SRC)

all: audio-profile

audio-profile: $(OBJ)
	$(CC) $(CFLAGS) $(ATLAS_LDFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(ATLAS_LDLIBS) $(LDLIBS)

# Cada objeto depende solo de las cabeceras que incluye (archivos .d de -MMD).
%.o: %.c
	$(CC) $(ATLAS_CPPFLAGS) $(CPPFLAGS) $(ATLAS_CFLAGS) $(CFLAGS) -c -o $@ $<

-include $(DEP)

test: audio-profile
	./tests/run-tests.sh
	python3 -m unittest discover -s tests -p "test_*.py"

# Pruebas con AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer:
# detectan fugas, accesos fuera de rango y comportamiento indefinido.
SANITIZE = -fsanitize=address,undefined -fno-omit-frame-pointer -g
test-asan:
	TEST_CC="$(CC) $(SANITIZE)" ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 \
		./tests/run-tests.sh
	$(MAKE) -C tests clean >/dev/null

# Análisis estático de C (gcc -fanalyzer), Python (ruff) y shell (shellcheck).
lint:
	./scripts/lint.sh

install: audio-profile
	install -Dm755 audio-profile $(BINDIR)/audio-profile
	install -d $(SHAREDIR)
	cp -a profiles hardware presets rules i18n $(SHAREDIR)/
	install -Dm644 data/sway/atlas-audio.conf $(SHAREDIR)/sway/atlas-audio.conf
	sed -i 's|@BINDIR@|$(PREFIX)/bin|g' $(SHAREDIR)/sway/atlas-audio.conf
	install -Dm644 data/audio-profile-watch.service $(UNITDIR)/audio-profile-watch.service
	sed -i 's|@BINDIR@|$(PREFIX)/bin|' $(UNITDIR)/audio-profile-watch.service
	install -Dm644 -t $(SHAREDIR)/pipewire data/pipewire/atlas-upmix-suave.conf data/pipewire/atlas-upmix-fiesta.conf
	rm -f $(SHAREDIR)/pipewire/atlas-upmix.conf
	install -Dm644 data/systemd/atlas-upmix.service $(UNITDIR)/atlas-upmix.service
	install -Dm644 data/systemd/atlas-easyeffects.service $(UNITDIR)/atlas-easyeffects.service
	install -Dm644 data/systemd/atlas-tray.service $(UNITDIR)/atlas-tray.service
	install -Dm644 data/systemd/atlas-remote.service $(UNITDIR)/atlas-remote.service
	sed -i 's|@BINDIR@|$(PREFIX)/bin|' $(UNITDIR)/atlas-tray.service $(UNITDIR)/atlas-remote.service
	$(MAKE) install-gui

install-gui:
	install -d $(LIBDIR)/atlasaudio
	install -Dm644 -t $(LIBDIR)/atlasaudio gui/atlasaudio/*.py
	install -Dm644 -t $(LIBDIR)/icons gui/data/icons/*.svg
	install -Dm644 gui/data/org.atlas.AudioControl.svg $(LIBDIR)/icons/org.atlas.AudioControl.svg
	install -Dm755 gui/bin/atlas-audio $(BINDIR)/atlas-audio
	install -Dm644 gui/data/org.atlas.AudioControl.svg $(ICONDIR)/org.atlas.AudioControl.svg
	install -Dm644 gui/data/org.atlas.AudioControl.desktop $(APPSDIR)/org.atlas.AudioControl.desktop
	sed -i 's|@BINDIR@|$(PREFIX)/bin|' $(APPSDIR)/org.atlas.AudioControl.desktop

uninstall:
	rm -f $(BINDIR)/audio-profile $(BINDIR)/atlas-audio
	rm -rf $(SHAREDIR) $(LIBDIR)
	rm -f $(UNITDIR)/audio-profile-watch.service $(UNITDIR)/atlas-upmix.service $(UNITDIR)/atlas-easyeffects.service \
		$(UNITDIR)/atlas-tray.service $(UNITDIR)/atlas-remote.service
	rm -f $(APPSDIR)/org.atlas.AudioControl.desktop $(ICONDIR)/org.atlas.AudioControl.svg

# Ayudante root de `audio-profile card-reset` (reset PCI de la tarjeta muda).
# Se instala aparte y con sudo: pkexec solo lo ejecuta si es de root.
#   sudo make install-root
ROOT_HELPER = /usr/local/libexec/atlas-card-reset
POLKIT_DIR  = /usr/share/polkit-1/actions
install-root:
	install -Dm755 -o root -g root data/root/atlas-card-reset $(ROOT_HELPER)
	install -Dm644 -o root -g root data/root/org.atlas.card-reset.policy $(POLKIT_DIR)/org.atlas.card-reset.policy

uninstall-root:
	rm -f $(ROOT_HELPER) $(POLKIT_DIR)/org.atlas.card-reset.policy

run-gui: audio-profile
	ATLAS_CLI=./audio-profile ./gui/bin/atlas-audio

clean:
	rm -f $(OBJ) $(DEP) audio-profile
