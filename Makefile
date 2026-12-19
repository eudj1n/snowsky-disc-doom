# DISC Doom: built inside the player's toolchain image.
#   scripts/toolchain.sh make            fbtest, tonetest and doom (doom adds the platform code in src/)
#   scripts/toolchain.sh make engine     compile the engine alone (a toolchain check)
#   scripts/toolchain.sh make check      the ABI checks of every built program
#   make card                            on the host: assemble dist/card/ from the builds and app/
ifndef CROSS
ifeq ($(filter card clean,$(MAKECMDGOALS)),)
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
PLATFORM_SRC := $(wildcard src/*.c)
PLATFORM_OBJ := $(PLATFORM_SRC:src/%.c=$(OUT)/src/%.o)

# Soft float, static: the ABI that runs on the player. No -mnan=2008: it means nothing for
# soft float, and the toolchain's libc is legacy-NaN (docs/feasibility.md section 4).
ARCH    := -march=mips32r2 -msoft-float
CFLAGS  := -O2 $(ARCH) -ffunction-sections -fdata-sections
# FEATURE_SOUND: our sound module (src/i_sound_disc.c); src/sdl has the empty SDL_mixer.h that
# doomgeneric's i_sound.c includes with it.
DOOM    := -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 \
  -DFEATURE_SOUND -Isrc/sdl
LDFLAGS := -static -Wl,--gc-sections -s

# Every object depends on the flags it was built with: a change rebuilds them.
FLAGS := $(OUT)/.flags
ifdef CROSS
$(shell mkdir -p $(OUT); echo '$(CC) $(CFLAGS) $(DOOM)' | cmp -s - $(FLAGS) || echo '$(CC) $(CFLAGS) $(DOOM)' > $(FLAGS))
endif

.PHONY: all engine doom fbtest tonetest check card clean
all: fbtest tonetest doom
engine: $(ENGINE_OBJ)
doom: $(OUT)/doom
fbtest: $(OUT)/fbtest
tonetest: $(OUT)/tonetest

# The engine as upstream wrote it: -fcommon for its old tentative definitions, warnings off.
$(OUT)/engine/%.o: $(ENGINE)/%.c $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fcommon -w $(DOOM) -c $< -o $@

$(OUT)/src/%.o: src/%.c src/disc_audio.h $(FLAGS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -fcommon -Wall -Wextra $(DOOM) -I$(ENGINE) -c $< -o $@

$(OUT)/doom: $(ENGINE_OBJ) $(PLATFORM_OBJ)
	@test -n "$(PLATFORM_OBJ)" || { echo 'No platform code yet: src/*.c (docs/plan.md, step 1)' >&2; exit 1; }
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

$(OUT)/fbtest: tools/fbtest/fbtest.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -Wextra $(LDFLAGS) $< -o $@

$(OUT)/tonetest: tools/tonetest/tonetest.c $(OUT)/src/disc_audio.o
	$(CC) $(CFLAGS) -Wall -Wextra -Isrc $(LDFLAGS) $^ -lm -o $@

check:
	scripts/check-binary.sh $(wildcard $(OUT)/doom $(OUT)/fbtest $(OUT)/tonetest)

# The card's content, as it goes to the microSD root: apps/<name>/ with app.json beside the
# program. WADs come from wad/ (scripts/fetch-freedoom.sh, or your own copy); none is committed.
card:
	rm -rf dist/card
	mkdir -p dist/card/apps
	cp -R app/fbtest dist/card/apps/fbtest
	test ! -f $(OUT)/fbtest || cp $(OUT)/fbtest dist/card/apps/fbtest/fbtest
	for t in tonetest tonetest-self; do cp -R app/$$t dist/card/apps/$$t; \
	  test ! -f $(OUT)/tonetest || cp $(OUT)/tonetest dist/card/apps/$$t/tonetest; done
	cp -R app/doom dist/card/apps/doom
	test ! -f $(OUT)/doom || cp $(OUT)/doom dist/card/apps/doom/doom
	for f in wad/*.wad wad/FREEDOOM-COPYING.txt; do test ! -f "$$f" || cp "$$f" dist/card/apps/doom/; done
	find dist/card -name README.md -delete

clean:
	rm -rf build dist
