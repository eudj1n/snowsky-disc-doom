# DISC Doom: built inside the player's toolchain image.
#   scripts/toolchain.sh make            fbtest, tonetest and doom (doom adds the platform code in src/)
#   scripts/toolchain.sh make engine     compile the engine alone (a toolchain check)
#   scripts/toolchain.sh make check      build every program, then its ABI checks
#   make test                            on the host: the host tests (tests/host/), with its cc
#   make card                            on the host: assemble dist/card/, one app per game in wad/
#   make card-checks                     on the host: add the check apps (fbtest, tonetest) to it
ifndef CROSS
ifeq ($(filter card card-checks clean test,$(MAKECMDGOALS)),)
$(error Run through the toolchain image: scripts/toolchain.sh make $(MAKECMDGOALS))
endif
endif

CC      := $(CROSS)gcc
OUT     := build/mips
ENGINE  := third_party/doomgeneric/doomgeneric

# doomgeneric's own list (Makefile.linuxvt) without its platform file.
ENGINE_SRC := dummy am_map doomdef doomstat dstrings d_event d_items d_iwad d_loop d_main d_mode \
  d_net f_finale f_wipe g_game hu_lib hu_stuff info i_cdmus i_endoom i_joystick i_scale i_sound \
  i_system i_timer memio m_argv m_bbox m_cheat m_config m_controls m_fixed m_menu m_misc m_random \
  p_ceilng p_doors p_enemy p_floor p_inter p_lights p_map p_maputl p_mobj p_plats p_pspr p_saveg \
  p_setup p_sight p_spec p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs \
  r_sky r_things sha1 sounds statdump st_lib st_stuff s_sound tables v_video wi_stuff w_checksum \
  w_file w_main w_wad z_zone w_file_stdc i_input i_video doomgeneric mus2mid
ENGINE_OBJ   := $(ENGINE_SRC:%=$(OUT)/engine/%.o)
# Chocolate Doom 3.1.1's OPL music: its player, MIDI reader, OPL library and Nuked OPL3.
CHOCO      := third_party/chocolate-doom
CHOCO_SRC  := src/i_oplmusic src/midifile opl/opl opl/opl_queue opl/opl3
CHOCO_OBJ  := $(CHOCO_SRC:%=$(OUT)/choco/%.o)
CHOCO_INC  := -I$(ENGINE) -I$(CHOCO)/src -I$(CHOCO)/opl
PLATFORM_SRC := $(wildcard src/*.c)
PLATFORM_OBJ := $(PLATFORM_SRC:src/%.c=$(OUT)/src/%.o)

# Soft float, static: the ABI that runs on the player. No -mnan=2008: it means nothing for
# soft float, and the toolchain's libc is legacy-NaN (docs/feasibility.md section 4).
ARCH    := -march=mips32r2 -msoft-float
CFLAGS  := -O2 $(ARCH) -ffunction-sections -fdata-sections
# FEATURE_SOUND: our sound and music modules (src/i_sound_disc.c). src/compat stands in for the
# SDL headers that upstream code includes: an empty SDL_mixer.h, and SDL.h's mutex and condition.
DOOM    := -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 \
  -DFEATURE_SOUND -Isrc/compat
LDFLAGS := -static -Wl,--gc-sections -s

# Every object and program depends on the flags it was built with: a change rebuilds them.
# -MMD writes each object's headers to a .d file beside it, so a changed header rebuilds too.
FLAGS := $(OUT)/.flags
ifdef CROSS
$(shell mkdir -p $(OUT); echo '$(CC) $(CFLAGS) $(DOOM) $(LDFLAGS)' | cmp -s - $(FLAGS) || echo '$(CC) $(CFLAGS) $(DOOM) $(LDFLAGS)' > $(FLAGS))
endif
DEPS := -MMD -MP

.PHONY: all engine doom fbtest tonetest check test card card-checks clean
all: fbtest tonetest doom
engine: $(ENGINE_OBJ)
doom: $(OUT)/doom
fbtest: $(OUT)/fbtest
tonetest: $(OUT)/tonetest

# The engine as upstream wrote it: -fcommon for its old tentative definitions, warnings off.
$(OUT)/engine/%.o: $(ENGINE)/%.c $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEPS) -fcommon -w $(DOOM) -c $< -o $@

# Chocolate Doom's files as upstream wrote them, like the engine. Its src/ files get
# src/compat/choco3.h first: the bits of Chocolate Doom 3's headers that doomgeneric lacks.
$(OUT)/choco/src/%.o: $(CHOCO)/src/%.c src/compat/choco3.h $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEPS) -fcommon -w $(DOOM) $(CHOCO_INC) -include src/compat/choco3.h -c $< -o $@

$(OUT)/choco/opl/%.o: $(CHOCO)/opl/%.c $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEPS) -fcommon -w $(DOOM) $(CHOCO_INC) -c $< -o $@

$(OUT)/src/%.o: src/%.c $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(DEPS) -fcommon -Wall -Wextra $(DOOM) $(CHOCO_INC) -c $< -o $@

$(OUT)/doom: $(ENGINE_OBJ) $(CHOCO_OBJ) $(PLATFORM_OBJ)
	@test -n "$(PLATFORM_OBJ)" || { echo 'No platform code yet: src/*.c (docs/plan.md, step 1)' >&2; exit 1; }
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

$(OUT)/fbtest: tools/fbtest/fbtest.c $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -Wextra $(LDFLAGS) $< -o $@

$(OUT)/tonetest: tools/tonetest/tonetest.c $(OUT)/src/disc_audio.o $(FLAGS)
	$(CC) $(CFLAGS) -Wall -Wextra -Isrc $(LDFLAGS) $(filter %.c %.o,$^) -lm -o $@

-include $(ENGINE_OBJ:.o=.d) $(CHOCO_OBJ:.o=.d) $(PLATFORM_OBJ:.o=.d)

# The checks of what this build makes, not of whatever is on disk.
check: all
	scripts/check-binary.sh $(OUT)/doom $(OUT)/fbtest $(OUT)/tonetest

# Host tests: each tests/host/test_*.c includes the source it tests and runs with the
# sanitizers. HOST_OBJ_<name> adds third-party objects to test_<name>, built without warnings;
# any change in src/ rebuilds the tests.
HOSTCC      ?= cc
HOST_OUT    := build/host
HOST_CFLAGS := -std=gnu11 -O1 -g -pthread -Wall -Wextra -fsanitize=address,undefined \
  -fno-sanitize-recover=undefined $(DOOM) -Isrc -I$(ENGINE) -I$(CHOCO)/src -I$(CHOCO)/opl
HOST_OBJ_sound := $(HOST_OUT)/choco/opl/opl.o $(HOST_OUT)/choco/opl/opl_queue.o
.SECONDARY: $(HOST_OBJ_sound)
HOST_TESTS  := $(patsubst tests/host/%.c,$(HOST_OUT)/%,$(wildcard tests/host/test_*.c))
test: $(HOST_TESTS)
	@for t in $(HOST_TESTS); do $$t || exit 1; done

$(HOST_OUT)/choco/%.o: $(CHOCO)/%.c Makefile
	@mkdir -p $(@D)
	$(HOSTCC) $(HOST_CFLAGS) -w -c $< -o $@

.SECONDEXPANSION:
$(HOST_OUT)/test_%: tests/host/test_%.c tests/host/test.h $(wildcard src/*.c src/*.h) Makefile $$(HOST_OBJ_$$*)
	@mkdir -p $(@D)
	$(HOSTCC) $(HOST_CFLAGS) $< $(HOST_OBJ_$*) -o $@

# The card's content, as it goes to the microSD root: apps/<name>/ with app.json beside the
# program. WADs come from wad/ (scripts/fetch-freedoom.sh, or your own copy); none is committed.
# One app per game, <folder>:<WAD>, each only when its WAD is in wad/ (app/README.md).
GAMES := freedoom:freedoom1.wad freedoom2:freedoom2.wad doom1:doom1.wad doom:doom.wad \
  doom2:doom2.wad plutonia:plutonia.wad tnt:tnt.wad
# Every game folder also gets README.txt (this build's version and source commit), the GPL as
# COPYING.txt and musl's notice; the Freedoom folders get Freedoom's licence and credits.
VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)
COMMIT  := $(shell git rev-parse HEAD 2>/dev/null || echo unknown)
NOTICES := dist/notices
FREEDOOM_NOTICES := FREEDOOM-COPYING.txt FREEDOOM-CREDITS.txt FREEDOOM-CREDITS-MUSIC.txt
card:
	rm -rf dist/card $(NOTICES)
	mkdir -p dist/card/apps $(NOTICES)
	sed -e 's|@VERSION@|$(VERSION)|' -e 's|@COMMIT@|$(COMMIT)|' notices/README.txt.in > $(NOTICES)/README.txt
	cp LICENSE $(NOTICES)/COPYING.txt
	cp notices/musl-COPYRIGHT.txt $(NOTICES)/MUSL-COPYRIGHT.txt
	for g in $(GAMES); do d=$${g%%:*}; w=$${g#*:}; test -f wad/$$w || continue; \
	  cp -R app/$$d dist/card/apps/$$d; cp app/icon.png wad/$$w $(NOTICES)/*.txt dist/card/apps/$$d/; \
	  case $$d in freedoom*) for n in $(FREEDOOM_NOTICES); do cp wad/$$n dist/card/apps/$$d/; done;; esac; \
	  test ! -f $(OUT)/doom || cp $(OUT)/doom dist/card/apps/$$d/doom; done

# The check apps, added to dist/card/ (after card, when both are named): the pipeline check
# and the audio check in both audio modes. Not part of a release.
card-checks: $(filter card,$(MAKECMDGOALS))
	mkdir -p dist/card/apps
	rm -rf dist/card/apps/fbtest dist/card/apps/tonetest dist/card/apps/tonetest-self
	cp -R app/fbtest dist/card/apps/fbtest
	test ! -f $(OUT)/fbtest || cp $(OUT)/fbtest dist/card/apps/fbtest/fbtest
	for t in tonetest tonetest-self; do cp -R app/$$t dist/card/apps/$$t; \
	  test ! -f $(OUT)/tonetest || cp $(OUT)/tonetest dist/card/apps/$$t/tonetest; done

clean:
	rm -rf build dist
