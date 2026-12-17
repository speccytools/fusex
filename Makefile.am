## Process this file with automake to produce Makefile.in
## Copyright (c) 1999-2017 Philip Kendall
## Copyright (c) 2026 Fredrick Meunier

## This program is free software; you can redistribute it and/or modify
## it under the terms of the GNU General Public License as published by
## the Free Software Foundation; either version 2 of the License, or
## (at your option) any later version.
##
## This program is distributed in the hope that it will be useful,
## but WITHOUT ANY WARRANTY; without even the implied warranty of
## MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
## GNU General Public License for more details.
##
## You should have received a copy of the GNU General Public License along
## with this program; if not, write to the Free Software Foundation, Inc.,
## 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
##
## Author contact information:
##
## E-mail: philip-fuse@shadowmagic.org.uk

ACLOCAL_AMFLAGS = -I m4

bin_PROGRAMS = fuse

noinst_PROGRAMS =
check_PROGRAMS =

# Configured common engine; the final executable supplies UI hooks.
noinst_LTLIBRARIES = libfuse.la
# Keep replaceable common services separate from the selected backend.
FUSE_UI_ENTRY_CFILES = ui.c
FUSE_UI_MENU_CFILES = menu.c
FUSE_UI_MEDIA_CFILES = uimedia.c
FUSE_UI_SETTINGS_CFILES = settings-legacy.c settings-file.c
FUSE_UI_COMMON_CFILES = $(FUSE_UI_ENTRY_CFILES) $(FUSE_UI_MENU_CFILES) \
                       $(FUSE_UI_MEDIA_CFILES) $(FUSE_UI_SETTINGS_CFILES)
FUSE_UI_BACKEND_CFILES =
FUSE_UI_CFILES = $(FUSE_UI_COMMON_CFILES) $(FUSE_UI_BACKEND_CFILES)
FUSE_UI_SOURCES = $(FUSE_UI_COMMON_CFILES)
FUSE_UI_ENTRY_OBJECTS = $(FUSE_UI_ENTRY_CFILES:.c=.$(OBJEXT))
FUSE_UI_MENU_OBJECTS = $(FUSE_UI_MENU_CFILES:.c=.$(OBJEXT))
FUSE_UI_MEDIA_OBJECTS = $(FUSE_UI_MEDIA_CFILES:.c=.$(OBJEXT))
FUSE_UI_SETTINGS_OBJECTS = $(FUSE_UI_SETTINGS_CFILES:.c=.$(OBJEXT))
FUSE_UI_BACKEND_OBJECTS = $(FUSE_UI_BACKEND_CFILES:.c=.$(OBJEXT))
settings-legacy.$(OBJEXT) settings-file.$(OBJEXT): settings.c settings.h
EXTRA_fuse_SOURCES =
FUSE_UI_LIBS = $(GTK_LIBS) $(X_LIBS)
FUSE_UI_LINK = $(FUSE_UI_OBJECTS) $(FUSE_UI_LIBS)
fuse_SOURCES = fuse-main.c
if UI_GTK
# Automake owns the toolkit-specific compilation; engine flags stay toolkit-free.
noinst_LTLIBRARIES += libfuse-ui.la
libfuse_ui_la_SOURCES = $(FUSE_UI_SOURCES)
libfuse_ui_la_CPPFLAGS = $(AM_CPPFLAGS) $(GTK_CFLAGS)
libfuse_ui_la-settings-legacy.lo libfuse_ui_la-settings-file.lo: settings.c settings.h
FUSE_UI_OBJECTS = $(libfuse_ui_la_OBJECTS)
FUSE_UI_ADAPTER_OBJECTS = $(FUSE_UI_OBJECTS)
else
fuse_SOURCES += $(FUSE_UI_SOURCES)
FUSE_UI_OBJECTS = $(FUSE_UI_CFILES:.c=.$(OBJEXT))
FUSE_UI_ADAPTER_OBJECTS =
endif
FUSE_APP_LIBS =
fuse_LDADD = $(FUSE_UI_ADAPTER_OBJECTS) libfuse.la $(FUSE_UI_LIBS) $(FUSE_APP_LIBS)
fuse_DEPENDENCIES = libfuse.la $(FUSE_UI_ADAPTER_OBJECTS)

if ENABLE_LUA_HOST
bin_PROGRAMS += fuse-lua
fuse_lua_SOURCES = \
  automation/lua-host.c \
  automation/lua-host-internal.h \
  automation/lua-common.c \
  automation/lua-bindings.c \
  automation/lua-resources.c \
  automation/lua-run.c \
  automation/lua-results.c \
  automation/lua-options.c \
  $(FUSE_UI_SOURCES)
fuse_lua_CPPFLAGS = $(AM_CPPFLAGS) $(LUA_CFLAGS)
fuse_lua_LDADD = libfuse.la $(FUSE_UI_LIBS) $(FUSE_APP_LIBS) $(LUA_LIBS)
fuse_lua_DEPENDENCIES = libfuse.la
endif

libfuse_la_SOURCES = display.c \
	display_border.c \
	display_dirty.c \
	display_internal.h \
	display_render.c \
	event.c \
	fuse.c \
	fuse-config.c \
	fuse-filesystem.c \
	fuse-host.c \
	fuse-operations.c \
	input.c \
	input_refresh.c \
	keyboard.c \
	keyboard_refresh.c \
	loader.c \
	loader_detector.c \
	loader_internals.h \
	unittests/loader.c \
	machine.c \
	memory_pages.c \
	mempool.c \
	movie.c \
	module.c \
	periph.c \
	phantom_typist.c \
	profile.c \
	psg.c \
	rectangle.c \
	rzx.c \
	rzx_recording.c \
	rzx_internal.h \
	screenshot.c \
	settings.c \
	slt.c \
	snapshot.c \
	sound.c \
	spectrum.c \
	svg.c \
	tape.c \
	tape_block.c \
	tape_internals.h \
	tape_record.c \
	tape_traps.c \
	unittests/tape.c \
	uidisplay.c \
	utils.c \
	utils_string.c

FUSE_CORE_LIBS = \
             $(PTHREAD_LIBS) \
             $(LIBSPECTRUM_LIBS) \
             $(GLIB_LIBS) \
             $(PNG_LIBS) \
             $(XML_LIBS)

if BUILD_SPECTRANET
FUSE_CORE_LIBS += $(LIBSSH2_LIBS) $(MBEDTLS_LIBS)
endif

if USE_SDL2
FUSE_CORE_LIBS += $(SDL2_LIBS)
endif

LEGACY_ENGINE_OBJECTS = $(SOUND_LIBADD) $(TIMER_LIBADD) $(LEGACY_SCALER_OBJECTS)
libfuse_la_LIBADD = $(LEGACY_ENGINE_OBJECTS) $(FUSE_CORE_LIBS)
libfuse_la_DEPENDENCIES = $(LEGACY_ENGINE_OBJECTS)

if EMSCRIPTEN
fuse_LDFLAGS = -sUSE_SDL=2 -sASYNCIFY
fuse_LDFLAGS += --preload-file emscripten-data@/
fuse_DEPENDENCIES += emscripten-data.stamp

emscripten-data.stamp: $(ROMS) $(lib_files) ui/widget/fuse.font
	$(AM_V_GEN)rm -rf emscripten-data
	$(AM_V_at)$(MKDIR_P) emscripten-data/roms emscripten-data/lib emscripten-data/ui/widget
	$(AM_V_at)for file in $(ROMS) $(lib_files); do \
	  $(INSTALL_DATA) $(srcdir)/$$file emscripten-data/$$file || exit 1; \
	done
	$(AM_V_at)$(INSTALL_DATA) ui/widget/fuse.font emscripten-data/ui/widget/fuse.font
	$(AM_V_at)touch $@

clean-local:
	-rm -rf emscripten-data emscripten-data.stamp
endif

EXTRA_libfuse_la_SOURCES =

BUILT_SOURCES = options.h settings.c settings.h \
		debugger/commandy.c \
		debugger/commandy.h \
		debugger/commandy.tab.h \
		debugger/commandl.c

# BUILT_SOURCES orders default builds, not explicit targets such as libfuse.la.
# Order generation before compilation, not just before the final archive link.
# Also rebuild sources without config.h when the assertion policy changes.
$(fuse_OBJECTS) $(fuse_lua_OBJECTS) $(libfuse_la_OBJECTS) $(FUSE_UI_OBJECTS) $(LEGACY_ENGINE_OBJECTS): config.h $(BUILT_SOURCES)

settings.c: settings.pl settings.dat ui/options.dat
	$(AM_V_GEN)$(PERL) -I$(srcdir)/perl $(srcdir)/settings.pl $(srcdir)/settings.dat $(srcdir)/ui/options.dat > $@.tmp && mv $@.tmp $@

settings.h: settings-header.pl settings.dat
	$(AM_V_GEN)$(PERL) -I$(srcdir)/perl $(srcdir)/settings-header.pl $(srcdir)/settings.dat > $@.tmp && mv $@.tmp $@

# commandl.l #includes "commandy.tab.h" (the bison default name the Xcode build
# produces); automake's yacc rule emits commandy.h, so alias it.
debugger/commandy.tab.h: debugger/commandy.h
	$(AM_V_GEN)cp $< $@

options.h: $(srcdir)/perl/cpp-perl.pl config.h $(srcdir)/ui/null/options-header.pl $(srcdir)/ui/options.dat $(srcdir)/perl/Fuse.pm $(srcdir)/perl/Fuse/Dialog.pm
	$(AM_V_GEN)$(PERL) $(srcdir)/perl/cpp-perl.pl config.h $(srcdir)/ui/options.dat | $(PERL) -I$(srcdir)/perl $(srcdir)/ui/null/options-header.pl - > $@.tmp && mv $@.tmp $@

AM_CPPFLAGS = \
              -I$(top_builddir)/debugger \
              $(GLIB_CFLAGS) \
              $(LIBSPECTRUM_CFLAGS) \
              $(XML_CFLAGS) \
              -DFUSEDATADIR="\"${pkgdatadir}\"" \
              $(PNG_CFLAGS)

if USE_SDL2
AM_CPPFLAGS += $(SDL2_CFLAGS)
endif

if BUILD_SPECTRANET
AM_CPPFLAGS += $(MBEDTLS_CFLAGS) $(LIBSSH2_CFLAGS)
endif

AM_CFLAGS = $(WARN_CFLAGS) $(PTHREAD_CFLAGS)
AM_CPPFLAGS += -I$(srcdir)/peripherals/nic/engines -I$(srcdir)/peripherals/nic/match_lwip -I$(srcdir)/3rdparty/lwip/src/include -I$(srcdir)/peripherals/nic

noinst_HEADERS = bitmap.h \
	settings-file.h \
	settings-file-internal.h \
	compat.h \
	display.h \
	event.h \
	fuse.h \
	fuse-host.h \
	fuse-host-debugger.h \
	fuse-host-input.h \
	fuse-host-settings.h \
	fuse-host-media.h \
	fuse-host-memory.h \
	fuse-peripheral.h \
	fuse-internal.h \
	fuse-disk.h \
	fuse-tape.h \
	fuse-filesystem.h \
	fuse-joystick.h \
	fuse-engine.h \
	fuse-legacy.h \
	input.h \
	input_refresh.h \
	keyboard.h \
	keyboard_refresh.h \
	loader.h \
	machine.h \
	memory_pages.h \
	mempool.h \
	menu.h \
	movie.h \
	movie_tables.h \
	module.h \
	periph.h \
	phantom_typist.h \
	psg.h \
	rectangle.h \
	rzx.h \
	screenshot.h \
	settings.h \
	slt.h \
	snapshot.h \
	sound.h \
	spectrum.h \
	svg.h \
	tape.h \
	tape_internals.h \
	utils.h \
	options.h \
	profile.h

EXTRA_DIST = AUTHORS \
             .github/scripts/test_sfifo.sh \
             .github/scripts/test_coreaudio.sh \
	     INSTALL \
	     PORTING \
	     README \
	     THANKS \
	     keysyms.dat \
	     keysyms.pl \
	     m4/ax_pthread.m4 \
	     m4/ax_string_strcasecmp.m4 \
	     m4/pkg.m4 \
	     menu_data.dat \
	     menu_data.pl \
	     hacking/emscripten.md \
	     settings.dat \
	     settings.pl \
	     settings-header.pl \
	     update-release.py \
	     tools/metrics \
	     tools/test_metrics.py \
	     hacking/input-refresh.md \
	     .agents/skills/README.md \
	     .agents/skills/update-changelog/SKILL.md

CLEANFILES = options.h \
	     settings.c \
	     settings.h

DISTCLEANFILES =

pkgdata_DATA =

if ENABLE_INTERNAL_TESTS
test: z80/coretest unittests/displaytest
	z80/coretest $(srcdir)/z80/tests/tests.in > z80/tests.actual
	cmp z80/tests.actual $(srcdir)/z80/tests/tests.expected
	./unittests/displaytest
else
test:
	@echo "SKIP: internal unit tests are disabled in this build"
endif

metrics:
	@if test -n "$(FILE)"; then $(srcdir)/tools/metrics "$(FILE)"; else $(srcdir)/tools/metrics; fi

check-metrics:
	python3 $(srcdir)/tools/test_metrics.py

# Inspect the configured source/object boundary without a separate manifest.
# Special objects retain their recipes (notably the two scaler data sizes).
PHONY_TARGETS = print-legacy-engine-inputs
print-legacy-engine-inputs:
	@printf '%s\n' 'Sources:' $(libfuse_la_SOURCES) \
	  'Selected adapter objects:' $(FUSE_UI_OBJECTS) \
	  'Special objects:' $(LEGACY_ENGINE_OBJECTS) \
	  'External link flags:' '$(FUSE_CORE_LIBS)'

PHONY_TARGETS += metrics check-metrics check-sfifo check-coreaudio
PHONY_TARGETS += install-win32 install-win32-strip dist-win32 dist-win32-dir \
	dist-win32-zip dist-win32-7z dist-win32-exe distclean-win32


## Resources for Windows executables
if COMPAT_WIN32

fuse_LDFLAGS = -mwindows
fuse_SOURCES += windres.rc
FUSE_CORE_LIBS += -lcomctl32 -lwinmm -lshell32
FUSE_APP_LIBS += $(WINSPARKLE_LIBS) windres.o
fuse_DEPENDENCIES += windres.o
AM_CPPFLAGS += $(WINSPARKLE_CFLAGS)

windres.o: windres.rc data/win32/winfuse.ico data/win32/fuse.manifest $(ui_win32_res)
	$(AM_V_GEN)$(WINDRES) -I$(srcdir) -I. $(srcdir)/windres.rc $(LIBSPECTRUM_CFLAGS) $(CPPFLAGS) windres.o

endif


include automation/Makefile.am
include compat/Makefile.am
include data/Makefile.am
include debugger/Makefile.am
include hacking/Makefile.am
include infrastructure/Makefile.am
include lib/Makefile.am
include machines/Makefile.am
include man/Makefile.am
include peripherals/Makefile.am
include perl/Makefile.am
include pokefinder/Makefile.am
include roms/Makefile.am
include sound/Makefile.am
include timer/Makefile.am
include ui/Makefile.am
include ui/fb/Makefile.am
include ui/gtk3/Makefile.am
include ui/null/Makefile.am
include ui/scaler/Makefile.am
include ui/sdl2/Makefile.am
include ui/widget/Makefile.am
include ui/wii/Makefile.am
include ui/win32/Makefile.am
include ui/xlib/Makefile.am
include unittests/Makefile.am
include z80/Makefile.am

# Keep one unconditional rule: older Automake versions warn about overlapping
# .PHONY declarations inside conditionals in the included makefile fragments.
.PHONY: $(PHONY_TARGETS)

if ENABLE_INTERNAL_TESTS
check-local: $(LIFECYCLE_CHECK_TARGETS) $(INPUT_CHECK_TARGETS) check-widget-utf8 $(AUDIO_CHECK_TARGETS) fuse unittests/displaytest unittests/sdl2displaytest unittests/sdl2scalerstatetest unittests/sdl2joysticktest unittests/sdl2mousetest unittests/palcompositetest unittests/scalerexpandtest z80/coretest
	@test -e $(top_builddir)/roms || ln -sf "$(abs_top_srcdir)/roms" $(top_builddir)/roms
	FUSE_TEST_SRCDIR="$(abs_top_srcdir)" $(top_builddir)/fuse --unittests
	$(top_builddir)/unittests/displaytest
	$(top_builddir)/unittests/sdl2displaytest
	$(top_builddir)/unittests/sdl2scalerstatetest
	$(top_builddir)/unittests/sdl2joysticktest
	$(top_builddir)/unittests/sdl2mousetest
	$(top_builddir)/unittests/palcompositetest
	$(top_builddir)/unittests/scalerexpandtest
if ENABLE_AUTOMATION
	$(top_builddir)/unittests/automation_json_test
endif
	$(top_builddir)/z80/coretest $(srcdir)/z80/tests/tests.in > $(top_builddir)/z80/tests.actual
	cmp $(top_builddir)/z80/tests.actual $(srcdir)/z80/tests/tests.expected
else
check-local: $(LIFECYCLE_CHECK_TARGETS) $(INPUT_CHECK_TARGETS) check-widget-utf8 $(AUDIO_CHECK_TARGETS)
	@echo "SKIP: internal unit tests are disabled in this build"
endif
