## Process this file with automake to produce Makefile.in
## Copyright (c) 2001-2017 Philip Kendall, Sergio Baldoví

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

if UI_NULL

FUSE_UI_SOURCES += $(ui_null_files)
FUSE_UI_BACKEND_CFILES += $(ui_null_files)
fuse_SOURCES += ui/null/fusex_lifecycle.c

BUILT_SOURCES += $(ui_null_built)

all-local: @FUSEX_LIB@

# The program's own objects less its entry point, and the whole engine archive:
# nothing in the library references most of the engine, which the host calls.
@FUSEX_LIB@: fuse$(EXEEXT)
	$(AM_V_GEN)objects=`echo " $(fuse_OBJECTS) " | sed 's| fuse-main\.$(OBJEXT) | |g'`; \
	libraries=`echo " $(fuse_LDADD) $(FUSE_CORE_LIBS) " | sed -e 's| libfuse\.la | |g' -e 's| -lspectrum | |g'`; \
	$(CCLD) @FUSEX_LDFLAGS@ $(LDFLAGS) -o $@ $$objects \
	  @FUSEX_WHOLE_ARCHIVE@ .libs/libfuse.a @FUSEX_NO_WHOLE_ARCHIVE@ \
	  $$libraries @LIBSPECTRUM_ARCHIVE@ @LIBSPECTRUM_PRIVATE_LIBS@ $(LIBS)

CLEANFILES += @FUSEX_LIB@

endif

CLEANFILES += $(ui_null_built)

ui_null_files = \
		ui/null/null_ui.c \
		ui/null/fusex_api.c \
                ui/null/options.c

ui_null_built = \
                ui/null/options.c

EXTRA_DIST += \
              ui/null/options.pl \
              ui/null/options-header.pl

ui/null/options.c: $(srcdir)/perl/cpp-perl.pl config.h $(srcdir)/ui/null/options.pl $(srcdir)/ui/options.dat $(srcdir)/perl/Fuse.pm $(srcdir)/perl/Fuse/Dialog.pm
	@$(MKDIR_P) ui/null
	$(AM_V_GEN)$(PERL) $(srcdir)/perl/cpp-perl.pl config.h $(srcdir)/ui/options.dat | $(PERL) -I$(srcdir)/perl $(srcdir)/ui/null/options.pl - > $@.tmp && mv $@.tmp $@
