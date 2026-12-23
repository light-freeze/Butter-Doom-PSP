# DoomPSP: chocolate-doom for the Sony PSP -> EBOOT.PBP
# Requires the pspdev toolchain on PATH. Use ./build.sh (WSL) or .\build.ps1 (Windows).

TARGET = doompsp

GAME_OBJS = $(patsubst %.c,%.o,$(wildcard src/doom/*.c))

COMMON_OBJS = $(addprefix src/, \
	i_main.o i_system.o m_argv.o m_misc.o \
	aes_prng.o d_event.o d_iwad.o d_loop.o d_mode.o deh_str.o gusconf.o \
	i_cdmus.o i_endoom.o i_flmusic.o i_glob.o i_input.o i_joystick.o \
	i_musicpack.o i_oplmusic.o i_pcsound.o i_sdlmusic.o i_sdlsound.o \
	i_sound.o i_timer.o i_video.o i_videohr.o \
	midifallback.o midifile.o mus2mid.o m_bbox.o m_cheat.o m_config.o \
	m_controls.o m_fixed.o \
	net_client.o net_common.o net_dedicated.o net_gui.o net_io.o net_loop.o \
	net_packet.o net_petname.o net_query.o net_sdl.o net_server.o \
	net_structrw.o \
	p_rejectpad.o sha1.o memio.o tables.o v_diskicon.o v_video.o \
	w_checksum.o w_main.o w_wad.o w_file.o w_file_stdc.o w_merge.o z_zone.o \
	deh_io.o deh_main.o deh_mapping.o deh_text.o)

TXT_OBJS = $(patsubst %.c,%.o,$(wildcard textscreen/*.c))
# psp/psp_opl.c with opl/dbopl.cpp instead of upstream's opl_sdl.c and opl3.c.
OPL_OBJS = opl/opl.o opl/opl_queue.o opl/dbopl.o
PCS_OBJS = pcsound/pcsound.o pcsound/pcsound_sdl.o

OBJS = psp/psp_platform.o psp/psp_sysctrl.o psp/psp_osk.o psp/psp_launcher.o psp/psp_video.o psp/psp_mp3music.o psp/psp_sound.o psp/psp_me.o psp/psp_opl.o psp/psp_gus.o psp/psp_gussynth.o psp/psp_mid2mus.o psp/psp_hud.o psp/psp_sysbuttons.o $(COMMON_OBJS) $(GAME_OBJS) $(TXT_OBJS) $(OPL_OBJS) $(PCS_OBJS)

INCDIR = psp src textscreen opl pcsound $(PSPDEV)/psp/include/SDL2

# -G0: SDL and newlib objects aren't built for small data.
CFLAGS = -O2 -G0 -std=gnu99 -Wall -Wno-unused-variable -Wno-unused-but-set-variable \
         -Wno-unused-function -Wno-format-truncation -Wno-stringop-truncation \
         -DDISABLE_SDL2NET=1 -D_REENTRANT

CXXFLAGS = $(filter-out -std=gnu99,$(CFLAGS)) -std=gnu++17 -fno-exceptions -fno-rtti \
           -fno-threadsafe-statics
ASFLAGS  = $(CFLAGS)

LIBDIR  =
LDFLAGS =
LIBS = -lSDL2_mixer -lvorbisfile -lvorbis -logg -lmodplug -lstdc++ \
       -lSDL2 -lGL -lpspvram -lpspaudio -lpspvfpu -lpspdisplay -lpspgu -lpspge \
       -lpsphprm -lpspctrl -lpsppower -lpspmp3 -lpsputility -lpsprtc -lpspkubridge -lpng -lz -lm

EXTRA_TARGETS   = EBOOT.PBP
PSP_EBOOT_TITLE = Butter Doom

# Release version: shown on the game picker, written as the log's first line,
# and the XMB's app version (PARAM.SFO APP_VER, "major.minor" as 01.00).
BUTTER_VERSION = 1.5.0
CFLAGS   += -DBUTTER_VERSION=\"$(BUTTER_VERSION)\"
SFOFLAGS  = -s APP_VER=$(shell printf '%02d.%02d' $(word 1,$(subst ., ,$(BUTTER_VERSION))) $(word 2,$(subst ., ,$(BUTTER_VERSION))))
# XMB icon (144x80), the user's art in ../assets (outside the repo); left
# out of the EBOOT if missing. No XMB background (PIC1) for release: the
# XMB shows its own wallpaper. To add one, set PSP_EBOOT_PIC1 to a
# 480x272 PNG of original art.
EBOOT_ART = ../assets/images
PSP_EBOOT_ICON = $(or $(wildcard $(EBOOT_ART)/ICON0.png),NULL)
PSP_EBOOT_PIC1 = NULL

# Pictures packed into the EBOOT's DATA.PSAR (psp_art.h), read at run time:
# the Controls entry and page title, the game picker's heading and titles.
# Missing ones fall back to text.
ART_NAMES = doom-bigupper-controls doom-bigupper-controls_caps \
            doom-bigupper-always-run doom-bigupper-sound \
            doom-bigupper-cheats doom-bigupper-music \
            doom-bigfont-mp3 doom-bigfont-gravis doom-bigfont-adlib \
            doom-bigupper-hud doom-bigupper-classic \
            doom-bigupper-minimal-1 doom-bigupper-minimal-2 \
            doom-bigupper-off doom-bigupper-media-engine doom-bigupper-trial \
            freedoom-big-controls freedoom-big-always-run \
            freedoom-big-sound freedoom-big-cheats freedoom-big-music \
            freedoom-big-mp3 freedoom-big-gravis freedoom-big-adlib \
            freedoom-big-hud freedoom-big-classic freedoom-big-minimal-1 \
            freedoom-big-minimal-2 freedoom-big-off \
            freedoom-big-media-engine freedoom-big-trial \
            freedoom-big-read-this
# The picker's backdrops (doom_bg, doom_2_bg, tnt_bg, plutonia_bg) were
# dropped for release, not being original art: each game's backdrop is the
# title screen from the player's own WAD. psp_launcher.c still uses them if
# they are added here.
ART_FILES = $(wildcard $(addprefix $(EBOOT_ART)/,$(addsuffix .png,$(ART_NAMES))))
OBJS += psp/psp_art.o
PSP_EBOOT_PSAR = art.psar
EXTRA_CLEAN = art.psar

PSP_FW_VERSION = 660
BUILD_PRX = 1

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# Repack when the art changes; remake PARAM.SFO when the title changes.
EBOOT.PBP: $(filter-out NULL,$(PSP_EBOOT_ICON) $(PSP_EBOOT_PIC1)) art.psar
PARAM.SFO: Makefile
# ...and recompile what shows the version when it changes.
psp/psp_platform.o psp/psp_launcher.o: Makefile

art.psar: psp/gen_art.sh Makefile $(ART_FILES)
	sh psp/gen_art.sh $(EBOOT_ART) $@ $(ART_NAMES)

# Rebuild everything when a header changes.
$(OBJS): $(wildcard psp/*.h src/*.h src/doom/*.h textscreen/*.h opl/*.h pcsound/*.h)

.PHONY: dist
dist: EBOOT.PBP
	mkdir -p dist/PSP/GAME/BUTTERDOOM
	cp EBOOT.PBP dist/PSP/GAME/BUTTERDOOM/
	cp README.md COPYING.md AUTHORS DOOM1-LICENSE.txt dist/

# The release zip: dist/ plus the shareware WAD, which has to be the
# unmodified v1.9 (make_release.py checks it), and the Ultrasound patches.
# No other WAD is included.
SHAREWARE_WAD = ../assets/wads/DOOM1.WAD
ULTRASOUND_DIR = ../assets/ultrasound
RELEASE_ZIP = ../release/Butter-Doom-PSP-$(BUTTER_VERSION).zip

.PHONY: release
release: dist
	python3 psp/make_release.py dist $(SHAREWARE_WAD) $(ULTRASOUND_DIR) \
		$(RELEASE_ZIP)
