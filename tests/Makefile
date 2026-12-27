CC=gcc

PKGS = libpipewire-0.3 wireplumber-0.5 json-glib-1.0 gio-2.0 gio-unix-2.0 alsa
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
PKG_LIBS := $(shell pkg-config --libs $(PKGS)) -lm

CFLAGS=\
-Wall \
-Wextra \
-std=gnu17 -Wno-format-truncation \
-I../include \
-I../include/common \
$(PKG_CFLAGS)

TESTS = test_profile test_profile_apply test_probe test_hwdb test_auto test_base test_steam test_conf \
        test_genre test_mpd test_eq test_nowplaying test_tune test_extras test_silence test_rt test_smartvol test_i18n test_output test_duck

# El núcleo (todo salvo main.c) se compila una sola vez y lo comparten las pruebas
CORE_SRC = $(filter-out src/main.c,$(shell $(MAKE) -s -C .. print-src))
CORE_OBJ = $(addprefix build/,$(CORE_SRC:.c=.o))

# Sustituyen funciones del núcleo por las suyas: solo enlazan lo que prueban
PROFILE_OBJ       = $(addprefix build/src/,profile.o atlas_util.o atlas_i18n.o)
PROFILE_APPLY_OBJ = $(addprefix build/src/,profile_apply.o atlas_util.o atlas_i18n.o)

.PHONY: all clean
all: $(TESTS)

build/%.o: ../%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

test_profile: test_profile.c $(PROFILE_OBJ)
test_profile_apply: test_profile_apply.c $(PROFILE_APPLY_OBJ)
$(filter-out test_profile test_profile_apply,$(TESTS)): %: %.c $(CORE_OBJ)

$(TESTS):
	$(CC) $(CFLAGS) $^ -o $@ $(PKG_LIBS)

clean:
	rm -rf build
	rm -f $(TESTS)
