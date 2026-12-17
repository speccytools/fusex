dnl Process this file with autoconf to produce a configure script.

dnl This program is free software; you can redistribute it and/or modify
dnl it under the terms of the GNU General Public License as published by
dnl the Free Software Foundation; either version 2 of the License, or
dnl (at your option) any later version.
dnl
dnl This program is distributed in the hope that it will be useful,
dnl but WITHOUT ANY WARRANTY; without even the implied warranty of
dnl MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
dnl GNU General Public License for more details.
dnl
dnl You should have received a copy of the GNU General Public License along
dnl with this program; if not, write to the Free Software Foundation, Inc.,
dnl 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
dnl
dnl Author contact information:
dnl
dnl Project website: https://speccytools.org/

dnl Package version (user-visible: tarballs, fuse --version, NSIS text).
dnl Keep README, man/fuse.1 (.TH third field), metainfo.xml, and fusepb MARKETING_VERSION in sync.
m4_define([fuse_version], [1.10.2-fusex-0.1])

dnl Win32 FILEVERSION / NSIS VIProductVersion require four integers only; map fusex-0.2 -> fourth field 2.
m4_define([fuse_major_version], [1])
m4_define([fuse_minor_version], [10])
m4_define([fuse_micro_version], [2])
m4_define([fuse_nano_version],  [1])
m4_define([fuse_full_version], [fuse_major_version.fuse_minor_version.fuse_micro_version.fuse_nano_version])
m4_define([fuse_rc_version], [fuse_major_version,fuse_minor_version,fuse_micro_version,fuse_nano_version])

dnl Package info
m4_define([fuse_copyright], ["(c) 1999-2026 Philip Kendall and others"])
m4_define([fuse_url], [https://speccytools.org/])
m4_define([fuse_bugreport], [https://github.com/speccytools/fusex/issues])

AC_INIT([fusex],[fuse_version],[fuse_bugreport],[fusex],[fuse_url])
AC_CONFIG_SRCDIR(fuse.c)
AC_CONFIG_MACRO_DIR([m4])
AC_CONFIG_HEADERS(config.h)
AC_CANONICAL_HOST

dnl Select the default NSIS install directory from the Windows target architecture.
FUSEX_WINDOWS_INSTALL_DIR='$PROGRAMFILES\FuseX'
case "$host_os:$host_cpu" in
  mingw*:x86_64)
    FUSEX_WINDOWS_INSTALL_DIR='$PROGRAMFILES64\FuseX'
    ;;
esac
AC_SUBST([FUSEX_WINDOWS_INSTALL_DIR])

dnl Use automake to produce `Makefile.in'
AM_INIT_AUTOMAKE([1.11 foreign subdir-objects -Wall])
AM_SILENT_RULES([yes])

dnl Substitutions for .in files
FUSE_FULL_VERSION=fuse_full_version
FUSE_COPYRIGHT=fuse_copyright
FUSE_URL=fuse_url
AC_SUBST(FUSE_FULL_VERSION)
AC_SUBST(FUSE_COPYRIGHT)
AC_SUBST(FUSE_URL)

dnl Definitions for config.h
AC_DEFINE([FUSE_RC_VERSION], [fuse_rc_version],
          [Define version information for win32 executables])
AC_DEFINE([FUSE_COPYRIGHT], [fuse_copyright], [Define copyright of Fuse])

dnl Configure option to specify testing build info
AC_MSG_CHECKING(testing build information)
AC_ARG_WITH(test-build,
[  --with-test-build=INFO  specify testing build information],
  ,
  unset withval
)
if test "$withval" = ""; then
  echo 'not a testing build'
else
  withval=${withval//#NOW#/`date -u`}
  echo "$withval"
  AC_DEFINE_UNQUOTED([FUSE_TEST_LINE], ["This is a special build for testing purposes:"], [Testing warning line])
  AC_DEFINE_UNQUOTED([FUSE_TEST_BUILD], ["$withval"], [Testing build information])
  test_build="$withval"
fi

dnl Checks for programs.
AC_PROG_CC
AC_CACHE_CHECK([whether the compiler targets Emscripten],
  [ac_cv_c_emscripten],
  [AC_COMPILE_IFELSE(
    [AC_LANG_PROGRAM([[
#ifdef __EMSCRIPTEN__
#else
#error not Emscripten
#endif
    ]])],
    [ac_cv_c_emscripten=yes],
    [ac_cv_c_emscripten=no])])
AS_IF([test "x$ac_cv_c_emscripten" = xyes], [
  dnl Emscripten provides geteuid(), but its fixed root-like identity and
  dnl setuid() stub do not implement meaningful Unix privilege semantics in
  dnl the browser sandbox.
  ac_cv_func_geteuid=no
  EXEEXT=.html
])
AM_CONDITIONAL([EMSCRIPTEN], [test "x$ac_cv_c_emscripten" = xyes])
AC_MSG_CHECKING([whether $CC supports C11])
AC_COMPILE_IFELSE(
  [AC_LANG_SOURCE([[
#if !defined __STDC_VERSION__ || __STDC_VERSION__ < 201112L
#error "C11 support is required"
#endif
int main(void) { return 0; }
  ]])],
  [AC_MSG_RESULT([yes])],
  [AC_MSG_FAILURE([a compiler with support for C11 is required])]
)
AC_PATH_PROG(PERL, perl)
AC_SUBST(PERL)
AC_PROG_LEX([noyywrap])
AC_PROG_YACC
AM_PROG_AR
dnl Programs that link libfuse.la get a static-only libspectrum through it only
dnl when the build is static: libtool leaves it out of a shared build's
dnl convenience library.
LT_INIT([disable-shared])

dnl Check for host specific programs
case "$host_os" in
  mingw32*)
    AC_CHECK_TOOL([WINDRES], [windres])
    if test -z "$WINDRES" ; then
      AC_MSG_ERROR([windres is required to compile Fuse for $host hosts])
    fi
    AC_CHECK_PROGS([MAN2HTML], [man2html])
    AC_CHECK_PROGS([GROFF], [groff])
    AC_CHECK_PROGS([UNIX2DOS], [unix2dos])
    ;;
esac

dnl Generate commandy.h
YFLAGS="$YFLAGS -d"
AC_SUBST(YFLAGS)

dnl Check for big endianness
AC_C_BIGENDIAN

AC_CHECK_HEADERS(
  libgen.h \
  siginfo.h \
  strings.h \
  sys/soundcard.h \
  sys/audio.h \
  sys/audioio.h
)

dnl Checks for library functions.
AC_CHECK_FUNCS(dirname geteuid getopt_long fsync)
AC_CHECK_LIB([m],[cos])

AX_STRING_STRCASECMP
if test x"$ac_cv_string_strcasecmp" = "xno" ; then
  AX_STRINGS_STRCASECMP
fi

dnl Allow the user to say that various libraries are in one place
AC_ARG_WITH(local-prefix,
[  --with-local-prefix=PFX local libraries installed in PFX (optional)],
CPPFLAGS="$CPPFLAGS -I$withval/include"; LDFLAGS="$LDFLAGS -L$withval/lib",
if test "$prefix" != "NONE"; then
  CPPFLAGS="$CPPFLAGS -I$prefix/include"; LDFLAGS="$LDFLAGS -L$prefix/lib"
fi)

dnl Check that libspectrum is available and that it is new enough
PKG_CHECK_MODULES([LIBSPECTRUM], [libspectrum >= 1.9.0])
AC_MSG_CHECKING([for the libspectrum filesystem API])
fuse_save_CPPFLAGS="$CPPFLAGS"
fuse_save_LIBS="$LIBS"
CPPFLAGS="$CPPFLAGS $LIBSPECTRUM_CFLAGS"
LIBS="$LIBSPECTRUM_LIBS $LIBS"
AC_LINK_IFELSE([AC_LANG_PROGRAM([[#include <libspectrum.h>]], [[
  int exists;
  return libspectrum_fs.exists("", &exists);
]])], [AC_MSG_RESULT([yes])],
    [AC_MSG_FAILURE([libspectrum with the regular-file filesystem API is required])])
CPPFLAGS="$fuse_save_CPPFLAGS"
LIBS="$fuse_save_LIBS"

dnl Check if supplied libspectrum has its own internal GLib replacement
AC_MSG_CHECKING(whether libspectrum has its own internal GLib replacement)
ac_save_CPPFLAGS="$CPPFLAGS"
CPPFLAGS="$CPPFLAGS $LIBSPECTRUM_CFLAGS"
AC_PREPROC_IFELSE(
  [AC_LANG_SOURCE([
#include <libspectrum.h>
#if LIBSPECTRUM_HAS_GLIB_REPLACEMENT == 0
#error "GLib replacement not found"
#endif
  ])],
  [fakeglib=yes; AC_MSG_RESULT(yes)],
  [fakeglib=no; AC_MSG_RESULT(no)]
)
CPPFLAGS="$ac_save_CPPFLAGS"

# If we're not libspectrum's own internal GLib replacement, we must use the
# real thing
AS_IF([test "$fakeglib" = no], [
  PKG_CHECK_MODULES(
    [GLIB],
    [glib-2.0 >= 2.20.0],
    [AC_DEFINE([HAVE_LIB_GLIB], 1, [Defined if we've got GLib])],
    [AC_MSG_ERROR([GLib not found, and libspectrum has no internal replacement])]
  )
])

dnl Check if supplied libspectrum has support for compressed szx files
AC_MSG_CHECKING(whether libspectrum supports compressed szx snaps)
ac_save_CPPFLAGS="$CPPFLAGS"
CPPFLAGS="$CPPFLAGS $LIBSPECTRUM_CFLAGS"
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM([[#include <libspectrum.h>]],
    [[
      int test = LIBSPECTRUM_SUPPORTS_ZLIB_COMPRESSION;
    ]])
  ],
  [LIBSPEC_HAVE_ZLIB=yes; AC_MSG_RESULT(yes)],
  [LIBSPEC_HAVE_ZLIB=""; AC_MSG_RESULT(no)]
)
CPPFLAGS="$ac_save_CPPFLAGS"
AC_SUBST(LIBSPEC_HAVE_ZLIB)

dnl Optional, intrinsically headless Lua application.
AC_ARG_WITH([lua],
  AS_HELP_STRING([--with-lua], [build the headless fuse-lua application]),
  [lua_host=$withval], [lua_host=no])
AS_IF([test "$lua_host" != yes && test "$lua_host" != no],
  [AC_MSG_ERROR([--with-lua accepts yes or no])])
AC_ARG_VAR([LUA_PKG_CONFIG], [pkg-config module for Lua 5.4 or 5.5])
AS_IF([test "$lua_host" = yes], [
  AS_IF([test "$with_gtk" = yes || test "$with_sdl" = yes ||
         test "$with_win32" = yes || test "$with_fb" = yes ||
         test "$with_wii" = yes],
    [AC_MSG_ERROR([the Lua application requires the headless frontend])])
  AS_IF([test -n "$with_audio_driver" && test "$with_audio_driver" != null &&
         test "$with_audio_driver" != auto],
    [AC_MSG_ERROR([the Lua application uses virtual audio, not a device driver])])
  with_audio_driver=null
  AS_IF([test -z "$LUA_PKG_CONFIG"], [
    for module in lua5.5 lua-5.5 lua55 lua5.4 lua-5.4 lua54 lua; do
      if $PKG_CONFIG --exists "$module >= 5.4 $module < 5.6"; then
        LUA_PKG_CONFIG=$module
        break
      fi
    done
  ])
  AS_IF([test -z "$LUA_PKG_CONFIG"],
    [AC_MSG_ERROR([Lua 5.4 or 5.5 development files are required for --with-lua])])
  PKG_CHECK_MODULES([LUA], [$LUA_PKG_CONFIG >= 5.4 $LUA_PKG_CONFIG < 5.6])
  AC_DEFINE([ENABLE_LUA_HOST], [1], [Build the headless Lua application])
  AC_DEFINE([UI_NULL], [1], [Defined if null UI is in use])
  UI=null
])
AM_CONDITIONAL([ENABLE_LUA_HOST], [test "$lua_host" = yes])

dnl Select a user interface

dnl Try various UI options; set the `ui' variable when we've got one
dnl we like, and then don't look at the other options

AC_PATH_XTRA

dnl Look for Win32 UI (default=no)
AC_MSG_CHECKING(whether Win32 UI requested)
AC_ARG_WITH(win32,
[  --with-win32            use Win32 for user interface],
if test "$withval" = no; then win32=no; else win32=yes; fi,
win32=auto)

if test "$win32" = auto; then
case "$host_os" in
  mingw32*)
    win32=yes
    ;;
  *)
    win32=no
    ;;
esac
fi
if test "$lua_host" = yes; then win32=no; fi
AC_MSG_RESULT($win32)

if test "$win32" = yes; then
  AC_CHECK_HEADER(windows.h,
                  AC_DEFINE([UI_WIN32], 1, [Defined if Win32 UI in use])
                  UI=win32,
                  AC_MSG_ERROR([Win32 UI not found]))
fi

dnl Look for framebuffer interface for SA1110 (default=no)
if test -z "$UI"; then
  AC_MSG_CHECKING(whether framebuffer UI requested)
  AC_ARG_WITH(fb,
  [  --with-fb               use framebuffer for user interface],
  if test "$withval" = no; then fb=no; else fb=yes; fi,
  fb=no)
  AC_MSG_RESULT($fb)
  if test "$fb" = yes; then
    AC_DEFINE([UI_FB], 1, [Defined if framebuffer UI in use])
    AC_DEFINE([USE_WIDGET], 1, [Defined if we're using a widget-based UI])
    UI=fb; WIDGET=widget;
    dnl Look for libgpm (default=yes)
    AC_MSG_CHECKING(whether gpm requested)
    AC_ARG_WITH(gpm,
    [  --without-gpm           don't use libgpm for e.g. Kempston mouse],
    if test "$withval" = no; then gpm=no; else gpm=yes; fi,
    gpm=yes)
    AC_MSG_RESULT($gpm)
    dnl Note: we use libdl to get libgpm at runtime
    if test "$gpm" = yes; then
      AC_CHECK_HEADER(gpm.h,
		      LIBS="$LIBS -ldl";
		      AC_DEFINE([HAVE_GPM_H], 1, [Defined if gpm in use]),
		      AC_MSG_ERROR([libgpm not found]))
    fi
  fi
fi

dnl Look for Wii interface (default = 0)
if test -z "$UI"; then
  AC_MSG_CHECKING(whether Wii UI requested)
  AC_ARG_WITH(wii,
  [  --with-wii               use Wii FB for user interface],
  if test "$withval" = no; then wii=no; else wii=yes; fi,
  wii=no)
  AC_MSG_RESULT($wii)
  if test "$wii" = yes; then
    AC_DEFINE([UI_WII], 1, [Defined if Wii UI in use])
    AC_DEFINE([USE_WIDGET], 1, [Defined if we're using a widget-based UI])
    AC_DEFINE([USE_JOYSTICK], 1, [Defined if we're using hardware joysticks])
    UI=wii; WIDGET=widget;
    host_os=wii
    dnl Look for libgpm (default=yes)
    AC_MSG_CHECKING(whether gpm requested)
    AC_ARG_WITH(gpm,
    [  --without-gpm           don't use libgpm for e.g. Kempston mouse],
    if test "$withval" = no; then gpm=no; else gpm=yes; fi,
    gpm=yes)
    AC_MSG_RESULT($gpm)
    dnl Note: we use libdl to get libgpm at runtime
    if test "$gpm" = yes; then
      AC_CHECK_HEADER(gpm.h,
		      LIBS="$LIBS -ldl";
		      AC_DEFINE([HAVE_GPM_H], 1, [Defined if gpm in use]),
		      AC_MSG_ERROR([libgpm not found]))
    fi
  fi
fi

dnl Check if the user wants the SDL UI
if test -z "$UI"; then
  AC_MSG_CHECKING(whether SDL UI requested)
  AC_ARG_WITH(sdl,
  [  --with-sdl              use SDL 2 for user interface],
  if test "$withval" = no; then sdl_ui=no; else sdl_ui=yes; fi,
  sdl_ui=no)
  AC_MSG_RESULT($sdl_ui)
fi

dnl Check if SDL 2 support is enabled
AC_ARG_ENABLE(sdl2,
  AS_HELP_STRING([--disable-sdl2],[disable SDL 2 support]),
  if test "$enableval" = yes; then enable_sdl2=yes; else enable_sdl2=no; fi,
  enable_sdl2=yes
)

dnl Look for SDL 2
sdl_available=no
if test "$enable_sdl2" = yes; then
  PKG_CHECK_MODULES([SDL2], [sdl2], [sdl_available=2],
                    [AC_MSG_WARN([SDL 2 not found])])
  dnl Some SDL packages put main remapping in the compiler flags. These flags
  dnl also reach non-SDL tests; let SDL.h handle the actual SDL entry points.
  sdl_cflags_with_main="$SDL2_CFLAGS"
  SDL2_CFLAGS=
  for sdl_flag in $sdl_cflags_with_main; do
    case "$sdl_flag" in
      -Dmain=SDL_main) ;;
      *) SDL2_CFLAGS="$SDL2_CFLAGS $sdl_flag" ;;
    esac
  done
fi

dnl Enable the SDL UI if all conditions are met.
use_sdl=no
if test "$sdl_ui" = yes; then
  if test "$sdl_available" = 2; then
    AC_DEFINE([UI_SDL2], 1, [Defined if the SDL 2 UI is in use])
    AC_DEFINE([USE_WIDGET], 1, [Defined if we're using a widget-based UI])
    UI=sdl2
    WIDGET=widget
    use_sdl=2
  else
    AC_MSG_ERROR([SDL 2 support requested for the UI, but SDL 2 was not found])
  fi
fi

dnl Look for null UI (default=no)
if test -z "$UI"; then
  AC_MSG_CHECKING(whether null UI requested)
  AC_ARG_WITH(null-ui,
  [  --with-null-ui          use null user interface],
  if test "$withval" = no; then null_ui=no; else null_ui=yes; fi,
  null_ui=no)
  AC_MSG_RESULT($null_ui)
  if test "$null_ui" = yes; then
    AC_DEFINE([UI_NULL], 1, [Defined if null UI is in use])
    UI=null
  fi
fi

dnl Look for GTK (default=yes)
if test -z "$UI"; then
  AC_MSG_CHECKING(whether GTK UI requested)
  AC_ARG_WITH(gtk,
  [  --without-gtk           don't use GTK for user interface],
  if test "$withval" = no; then gtk=no; else gtk=yes; fi,
  if test "$fakeglib" = yes; then gtk=no; else gtk=yes; fi)
  AC_MSG_RESULT($gtk)

  if test "$gtk" = yes; then

    UI=gtk3

    if test "$fakeglib" = yes; then
      AC_MSG_ERROR([libspectrum is using its own internal GLib replacement
GTK requires the real GLib library, so the GTK UI cannot be used with
the libspectrum that was found.  Rebuild libspectrum to use the real GLib
library (i.e. do not pass --with-fake-glib) instead of its own replacement.])
    fi

    PKG_CHECK_MODULES(GTK, [gtk+-3.0 >= 3.20],,
      AC_MSG_ERROR([GTK3 version >= 3.20 not found])
    )
  fi

  if test "$gtk" = yes; then
    AC_DEFINE([UI_GTK], 1, [Defined if GTK UI is in use])
    AC_MSG_CHECKING(whether GTK supports x11 backend)
    ac_save_CPPFLAGS="$CPPFLAGS"
    CPPFLAGS="$CPPFLAGS $GTK_CFLAGS"
    AC_COMPILE_IFELSE(
      [AC_LANG_PROGRAM(
        [[
          #include <gdk/gdk.h>
          #include <stdlib.h>
        ]],
        [[
          #ifndef GDK_WINDOWING_X11
            #error "X11 backend not supported"
          #endif
        ]])
      ],
      [LIBS="$LIBS -lX11"; AC_MSG_RESULT(yes)],
      [AC_MSG_RESULT(no)]
    )
    CPPFLAGS="$ac_save_CPPFLAGS"
  fi
fi

if test "$UI" = gtk3; then
  # GTK3 is in maintenance mode so we can silence the deprecation warnings
  CPPFLAGS="$CPPFLAGS -DGLIB_DISABLE_DEPRECATION_WARNINGS -DGDK_DISABLE_DEPRECATION_WARNINGS"
  AC_PATH_XTRA
fi

dnl Look for Xlib UI (default=yes)
if test -z "$UI"; then
  if test "$with_x" = no; then
    AC_MSG_ERROR([Please specify --with-fb, not --without-x.])
  fi
  AC_PATH_XTRA
  CFLAGS="$CFLAGS $X_CFLAGS";
  LDFLAGS="$LDFLAGS $X_LIBS";
  LIBS="$LIBS $X_PRE_LIBS -lX11 $X_EXTRA_LIBS";

  dnl This apparently needed for SVR4 systems to link correctly
  dnl Basically the same as a part of AC_PATH_XTRA, but using `gethostname'
  dnl instead of `gethostbyname'.
  dnl Thanks to Erik Kunze for pointing out this problem
  AC_CHECK_FUNC(gethostname)
  if test $ac_cv_func_gethostname = no; then
    AC_CHECK_LIB(nsl, gethostname, X_EXTRA_LIBS="$X_EXTRA_LIBS -lnsl")
  fi
  AC_CHECK_FUNC(connect)
  if test $ac_cv_func_connect = no; then
    AC_CHECK_LIB(socket, connect, X_EXTRA_LIBS="-lsocket $X_EXTRA_LIBS", ,
	         $X_EXTRA_LIBS)
  fi

  dnl Check for the MIT-SHM extension
  AC_CHECK_HEADERS( X11/extensions/XShm.h,,,[[
	#include <sys/ipc.h>
	#include <sys/shm.h>
	#include <X11/Xlib.h>
	]])
  AC_CHECK_LIB( Xext, XShmAttach, LIBS="$LIBS -lXext" )

  AC_DEFINE([UI_X], 1, [Defined if Xlib UI in use])
  UI=xlib; WIDGET=widget;
  AC_DEFINE([USE_WIDGET], 1, [Defined if we're using a widget-based UI])
fi

AM_CONDITIONAL(UI_FB, test "$UI" = fb)
AM_CONDITIONAL(UI_GTK, test "$UI" = gtk3)
AM_CONDITIONAL(UI_NULL, test "$UI" = null)
AM_CONDITIONAL(UI_SDL2, test "$UI" = sdl2)
AM_CONDITIONAL(UI_WII, test "$UI" = wii)
AM_CONDITIONAL(UI_WIN32, test "$UI" = win32)
AM_CONDITIONAL(UI_X, test "$UI" = xlib)
AM_CONDITIONAL(USE_WIDGET, test x$WIDGET != x)
AC_SUBST(UI)

dnl Preserve the null frontend's historical default, independently of the
dnl configured engine capability used by the C sources.
AC_ARG_ENABLE([internal-tests],
  AS_HELP_STRING([--enable-internal-tests], [build --unittests support (default: yes for null UI)]),
  [], [if test "$UI" = null; then enable_internal_tests=yes; else enable_internal_tests=no; fi])
AS_IF([test "$enable_internal_tests" = yes],
  [AC_DEFINE([ENABLE_INTERNAL_TESTS], [1], [Build internal unit test support])])
AM_CONDITIONAL([ENABLE_INTERNAL_TESTS], [test "$enable_internal_tests" = yes])

dnl Check whether to use zlib (the UNIX version is called z, Win32 zdll)
AC_MSG_CHECKING(whether to use zlib)
AC_ARG_WITH(zlib,
[  --without-zlib          don't use zlib],
if test "$withval" = no; then zlib=no; else zlib=yes; fi,
zlib=yes)
AC_MSG_RESULT($zlib)
if test "$zlib" = yes; then
  zlib=no
  AC_CHECK_HEADERS(
    zlib.h,
    AC_SEARCH_LIBS(compress2, z zdll, zlib=yes)
  )
fi

dnl Check if supplied libspectrum has support for bz2 compressed files
AC_MSG_CHECKING(whether libspectrum supports compressed bz2 files)
ac_save_CPPFLAGS="$CPPFLAGS"
CPPFLAGS="$CPPFLAGS $LIBSPECTRUM_CFLAGS"
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM([[#include <libspectrum.h>]],
    [[
      int test = LIBSPECTRUM_SUPPORTS_BZ2_COMPRESSION;
    ]])
  ],
  [LIBSPEC_HAVE_BZ2=yes; AC_MSG_RESULT(yes)],
  [LIBSPEC_HAVE_BZ2=""; AC_MSG_RESULT(no)]
)
CPPFLAGS="$ac_save_CPPFLAGS"
AC_SUBST(LIBSPEC_HAVE_BZ2)

dnl Check if a version of libpng which supplies png_write_png is available
AC_MSG_CHECKING(whether PNG support requested)
AC_ARG_WITH(png,
[  --without-png           don't use libpng],
if test "$withval" = no; then libpng=no; else libpng=yes; fi,
libpng=yes)
AC_MSG_RESULT($libpng)
if test "$libpng" = yes; then
  PKG_CHECK_MODULES(
    [PNG],
    [libpng],
    [AC_DEFINE([USE_LIBPNG], 1, [Defined if we're going to be using the installed libpng])],
    [AC_MSG_WARN([libpng not found - saving screenshots disabled])
     libpng=no]
  )
fi

AC_SUBST(PNG_CFLAGS)
AC_SUBST(PNG_LIBS)

dnl Check if we can improve Blip Buffer accuracy on LP64 platforms
AC_CHECK_SIZEOF(long)
AC_MSG_CHECKING([Blip Buffer accuracy])
AS_IF([test "$ac_cv_sizeof_long" -ge 8],
  [AC_DEFINE([BLIP_BUFFER_ACCURACY], [32], [Defined if we can increase Blip Buffer accuracy])
    AC_MSG_RESULT([32])],
  [AC_MSG_RESULT([default])]
)


dnl Create the list of available audio drivers.
dnl Drivers are added to this list in order of preference, so the
dnl first one will be selected unless one is chosen explicitly.
audio_driver_list=""

dnl Check if a version of libasound which supplies pcm is available
AC_CHECK_LIB( asound, snd_pcm_hw_params_set_period_size_near,
  [AC_CHECK_HEADER(
    alsa/asoundlib.h,
    [audio_driver_list="$audio_driver_list alsa"],
    [AC_MSG_WARN(alsa/asoundlib.h not found - no ALSA output)]
  )],
  [AC_MSG_WARN(snd_pcm_hw_params_set_period_size_near not found - no ALSA output)]
)

dnl Check if DirectSound is available
AC_CHECK_HEADER(
  dsound.h,
  [audio_driver_list="$audio_driver_list directsound"],,
  [#define DIRECTSOUND_VERSION 0x0700
   #include <windows.h>
   #include <mmsystem.h>]
)

dnl Check if MS Windows Multimedia API sound is available
AC_CHECK_HEADER(
  mmsystem.h,
  [audio_driver_list="$audio_driver_list win32sound"],,
  [#include <windows.h>]
)

dnl SDL audio
if test "$sdl_available" != "no"; then
  dnl Default to SDL audio if we're using the SDL UI
  if test "$UI" = sdl2; then
    audio_driver_list="sdl $audio_driver_list"
  else
    audio_driver_list="$audio_driver_list sdl"
  fi
fi

dnl Check if a version of libao which supplies ao_open_live is available
AC_CHECK_LIB( ao, ao_open_live,
  [AC_CHECK_HEADER(
    ao/ao.h,
    [audio_driver_list="$audio_driver_list libao"],
    [AC_MSG_WARN(ao/ao.h not found - no libao sound output)]
  )],
  [AC_MSG_WARN(ao_open_live not found - no libao sound output)]
)

dnl Solaris, HP/UX and OpenBSD
if test "$ac_cv_header_sys_audio_h" = yes; then

  AC_COMPILE_IFELSE(
    [AC_LANG_PROGRAM([[#include <sys/audio.h>]],
                     [[return AUDIO_SETINFO;]])],
    [audio_driver_list="$audio_driver_list solaris"])

  AC_COMPILE_IFELSE(
    [AC_LANG_PROGRAM([[#include <sys/audio.h>]],
                     [[return AUDIO_FORMAT_LINEAR16BIT;]])],
    [audio_driver_list="$audio_driver_list hpux"])

elif test "$ac_cv_header_sys_audioio_h" = yes; then
  audio_driver_list="$audio_driver_list openbsd"
fi

dnl Open sound system
if test "$ac_cv_header_sys_soundcard_h" = yes; then
  audio_driver_list="$audio_driver_list oss"
fi

dnl Check if CoreAudio is available
AC_CHECK_HEADER(
  AudioToolbox/AudioToolbox.h,
  [audio_driver_list="$audio_driver_list coreaudio"],,
)

AM_CONDITIONAL(HAVE_COREAUDIO,
  test "$ac_cv_header_AudioToolbox_AudioToolbox_h" = yes)

dnl Nintendo Wii
if test "$wii" = yes; then
  audio_driver_list="$audio_driver_list wii"
fi

dnl Check if pulseaudio is available (experimental)
AC_CHECK_LIB( pulse-simple, pa_simple_new,
  [AC_CHECK_HEADER(
    pulse/simple.h,
    [audio_driver_list="$audio_driver_list pulseaudio"],
    [AC_MSG_WARN(pulse/simple.h not found - no pulseaudio output)]
  )],
  [AC_MSG_WARN(pa_simple_new not found - no pulseaudio output)]
)

dnl No audio driver - this is the last one of the list
audio_driver_list="$audio_driver_list null"

dnl Configure option to select an audio driver
AC_MSG_CHECKING(which audio driver to use)
AC_ARG_WITH(audio-driver,
[  --with-audio-driver=DRV select audio driver (default=auto)],
audio_driver=$withval, audio_driver=auto)

dnl See if the selected audio driver is available
audio_driver_found=no
for drv in $audio_driver_list; do
    dnl If audio_driver is auto then select the first one from the list
    if test "$audio_driver" = "auto"; then
       audio_driver=$drv
    fi

    dnl If the selected driver is on the list then stop searching
    if test "$audio_driver" = "$drv"; then
       audio_driver_found=yes
       break
    fi
done

if test $audio_driver_found = "yes"; then
   AC_MSG_RESULT($audio_driver)
else
   AC_MSG_ERROR([requested audio driver $audio_driver not found.
Available drivers: $audio_driver_list])
fi

dnl
dnl Add the necessary options for the selected audio driver
dnl
case $audio_driver in
  sdl)
    SOUND_LIBADD='sound/sdl2sound.lo' SOUND_LIBS='' sound_fifo=yes
    AC_DEFINE([SOUND_PCM_ADMISSION], 1,
              [Defined for exact PCM production admission])
    use_sdl=$sdl_available
    ;;
  directsound)
    AC_DEFINE([SOUND_DIRECTSOUND], [1], [Use the DirectSound audio backend])
    SOUND_LIBADD='sound/dxsound.lo' SOUND_LIBS='-ldsound -lole32 -ldxguid'
    AC_DEFINE([DIRECTSOUND_VERSION], 0x0700, [DirectX 7 or higher is required])
    ;;
  win32sound)
    SOUND_LIBADD='sound/win32sound.lo' SOUND_LIBS='-lwinmm'
    ;;
  alsa)
    SOUND_LIBADD='sound/alsasound.lo sound/alsa_config.lo' SOUND_LIBS='-lasound'
    AC_DEFINE([SOUND_PCM_ADMISSION], 1,
              [Defined for exact PCM production admission])
    ;;
  libao)
    SOUND_LIBADD='sound/aosound.lo' SOUND_LIBS='-lao'
    ;;
  solaris | openbsd)
    SOUND_LIBADD='sound/sunsound.lo' SOUND_LIBS=''
    ;;
  hpux)
    SOUND_LIBADD='sound/hpsound.lo' SOUND_LIBS=''
    ;;
  oss)
    SOUND_LIBADD='sound/osssound.lo' SOUND_LIBS=''
    ;;
  coreaudio)
    SOUND_LIBADD='sound/coreaudiosound.lo' SOUND_LIBS='-framework CoreAudio -framework AudioUnit' sound_fifo=yes
    AC_DEFINE([SOUND_PCM_ADMISSION], 1,
              [Defined for exact PCM production admission])
    ;;
  wii)
    SOUND_LIBADD='sound/wiisound.lo' SOUND_LIBS='' sound_fifo=yes
    ;;
  pulseaudio)
    SOUND_LIBADD='sound/pulsesound.lo' SOUND_LIBS='-lpulse-simple -lpulse'
    ;;
  null)
    SOUND_LIBADD='sound/nullsound.lo' SOUND_LIBS=''
    AC_DEFINE([NO_SOUND], 1, [Defined if no sound code is present])
    ;;
esac

AM_CONDITIONAL(HAVE_PCM_ADMISSION,
  test "$audio_driver" = sdl || test "$audio_driver" = coreaudio ||
  test "$audio_driver" = alsa)
AM_CONDITIONAL(HAVE_ALSA_AUDIO, test "$audio_driver" = alsa)

if test "$sound_fifo" = yes; then
  AC_MSG_CHECKING([whether C11 FIFO atomics are usable])
  AC_LINK_IFELSE([
    AC_LANG_PROGRAM([[
      #include <stdatomic.h>
      #ifdef __STDC_NO_ATOMICS__
      #error "C11 atomics are required"
      #endif
      #if ATOMIC_INT_LOCK_FREE == 0
      #error "FIFO positions must support lock-free atomics"
      #endif
    ]], [[
      _Atomic unsigned int position;
      atomic_init( &position, 0 );
      atomic_store_explicit( &position, 1, memory_order_release );
      atomic_fetch_add_explicit( &position, 1, memory_order_relaxed );
      return !atomic_is_lock_free( &position ) ||
        atomic_load_explicit( &position, memory_order_acquire ) != 2;
    ]])
  ], [AC_MSG_RESULT([yes])], [
    AC_MSG_RESULT([no])
    AC_MSG_ERROR([C11 atomic unsigned int support is required by the audio FIFO])
  ])
  dnl Strange construct used here as += doesn't seem to work on OS X
  SOUND_LIBADD="$SOUND_LIBADD"' sound/sfifo.lo'
  AC_DEFINE([SOUND_FIFO], 1, [Defined if the sound code uses a fifo])
fi

AC_SUBST(SOUND_LIBADD)
AC_SUBST(SOUND_LIBS)

dnl Only backends with explicit support receive subframe PCM submissions.
dnl Legacy drivers retain their frame-sized delivery and pacing assumptions.
case $audio_driver in
  sdl | coreaudio | alsa)
    AC_DEFINE([SOUND_SUBFRAME_OUTPUT], 1,
              [Defined for backends supporting subframe PCM delivery])
    ;;
esac

dnl Are we supplying the ROMs or relying on another package?
AC_MSG_CHECKING(where to find the Spectrum ROM images)
AC_ARG_WITH(roms-dir,
  [  --with-roms-dir=DIR     location of the Spectrum ROM images],
  ,
  unset withval
)
if test "$withval" = ""; then
  echo 'we supply them'
else
  echo "$withval"
  AC_DEFINE_UNQUOTED(ROMSDIR, "$withval", [Location of the ROM images])
fi

AC_MSG_CHECKING(whether hardware joystick support requested)
  AC_ARG_WITH(joystick,
  [  --without-joystick      use a real joystick for Kempston emulation etc.],
  if test "$withval" = no; then stick=no; else stick=yes; fi,
  stick=yes)
AC_MSG_RESULT($stick)
if test "$stick" = yes; then
  case "$UI" in
    sdl2|win32)
      dnl These UIs provide their own joystick code.
      AC_DEFINE([USE_JOYSTICK], 1, [Defined if we're using hardware joysticks])
      ;;
    gtk3|xlib)
      dnl These UIs use SDL 2 for handling joysticks.
      if test "$sdl_available" != no; then
        AC_DEFINE([USE_JOYSTICK], 1, [Defined if we're using hardware joysticks])
        use_sdl=$sdl_available
      else
        AC_MSG_WARN([SDL 2 not found - joystick support disabled])
        stick=no
      fi
      ;;
    wii)
      dnl Wii UI check this elsewhere
      AC_MSG_RESULT(yes)
      ;;
    *)
      dnl No joystick backend available for this UI.
      stick=no
      ;;
  esac
fi

dnl See if libxml2 is available (for the config file handling)
AC_MSG_CHECKING(whether libxml2 support requested)
  AC_ARG_WITH(libxml2,
  [  --without-libxml2       use a libxml2 for settings],
  if test "$withval" = no; then libxml2=no; else libxml2=yes; fi,
  libxml2=yes)
AC_MSG_RESULT($libxml2)
if test "$libxml2" = yes; then
  PKG_CHECK_MODULES(
    [XML],
    [libxml-2.0 >= 2.6.0],
    [AC_DEFINE([HAVE_LIB_XML2], 1, [Defined if we've got libxml2])],
    [AC_MSG_WARN([libxml2 not found - config file will use ini format])
     libxml2="no"]
  )
fi

AC_SUBST(XML_CFLAGS)
AC_SUBST(XML_LIBS)

dnl Development-only one-shot automation interface
AC_ARG_ENABLE([automation],
  AS_HELP_STRING([--enable-automation],
                 [enable development automation interface]),
  [automation=$enableval], [automation=no])
if test "$lua_host" = yes; then
  if test "$enable_automation" = no; then
    AC_MSG_ERROR([--with-lua requires the shared automation serializers])
  fi
  automation=yes
fi
if test "$automation" = yes; then
  if test "$zlib" != yes; then
    AC_MSG_ERROR([development automation requires zlib])
  fi
  AC_DEFINE([ENABLE_AUTOMATION], 1,
            [Defined if development automation is enabled])
fi
AM_CONDITIONAL([ENABLE_AUTOMATION], [test "$automation" = yes])

dnl Work out which timer routines to use
AC_MSG_CHECKING(which timer routines to use)
if test "$automation" = yes; then
  TIMER_LIBADD='timer/null.lo'
  AC_MSG_RESULT(conditional virtual timer)
elif test "$UI" = sdl2; then
  TIMER_LIBADD='timer/sdl.lo'
  AC_MSG_RESULT(SDL)
else
  TIMER_LIBADD='timer/native.lo'
  AC_MSG_RESULT(native)
fi
AC_SUBST(TIMER_LIBADD)

dnl See if sockets are supported
AC_MSG_CHECKING([whether sockets support requested])
AC_ARG_ENABLE(sockets,
AS_HELP_STRING([--disable-sockets], [do not use sockets]),
if test "$enableval" = yes; then sockets=yes; else sockets=no; fi,
sockets=yes)
AC_MSG_RESULT($sockets)
if test "$sockets" = yes; then
case "$host_os" in
  mingw32*)
    AC_CHECK_HEADER([winsock2.h], [LIBS="$LIBS -lws2_32"], [sockets=no])
    ;;
  *)
    AC_CHECK_HEADER([sys/socket.h],, [sockets=no])
    ;;
esac
fi
AM_CONDITIONAL(HAVE_SOCKETS, test "$sockets" = yes)

dnl See if the GDB server is requested
AC_MSG_CHECKING([whether GDB server support requested])
AC_ARG_ENABLE(gdbserver,
AS_HELP_STRING([--disable-gdbserver], [do not build the GDB server]),
if test "$enableval" = yes; then gdbserver=yes; else gdbserver=no; fi,
gdbserver=yes)
if test "$sockets" != yes; then
  if test "$gdbserver" = yes; then
    AC_MSG_WARN([GDB server support disabled because sockets are unavailable])
  fi
  gdbserver=no
fi
AC_MSG_RESULT($gdbserver)
AM_CONDITIONAL(BUILD_GDBSERVER, test "$gdbserver" = yes)
if test "$gdbserver" = yes; then
  AC_DEFINE([BUILD_GDBSERVER], 1, [Defined if we support the GDB server])
fi

if test "$sockets" = yes; then
  build_ttx2000s=yes
  AC_DEFINE([BUILD_TTX2000S], 1, [Defined if we support ttx2000s])
else
  build_ttx2000s=no
fi
AM_CONDITIONAL(BUILD_TTX2000S, test "$build_ttx2000s" = yes)

dnl See if POSIX threads are supported
AC_MSG_CHECKING([whether pthread support requested])
AC_ARG_WITH(pthread,
AS_HELP_STRING([--without-pthread],[do not use POSIX threads]),
if test "$withval" = no; then pthread=no; else pthread=yes; fi,
pthread=yes)
AC_MSG_RESULT($pthread)
if test "$pthread" = yes; then
  AX_PTHREAD([],
             [AC_MSG_WARN(POSIX threads not found - some peripherals disabled)
              pthread=no])
fi
if test "$pthread" = yes -a "$sockets" = yes; then
  build_spectranet=yes
  AC_DEFINE([BUILD_SPECTRANET], 1, [Defined if we support spectranet])
else
  build_spectranet=no
fi
AM_CONDITIONAL(BUILD_SPECTRANET, test "$build_spectranet" = yes)
AM_CONDITIONAL(HAVE_PTHREAD, test "$pthread" = yes)

AC_ARG_WITH([vault-trust-header],
  [AS_HELP_STRING([--with-vault-trust-header=FILE], [pin the public key for signed page-B vault modules])],
  [AS_IF([test "x$withval" != xno], [
    AS_IF([test ! -f "$withval"], [AC_MSG_ERROR([vault trust header does not exist])])
    vault_header_dir=$(cd "$(dirname "$withval")" && pwd -P)
    vault_header="$vault_header_dir/$(basename "$withval")"
    AC_DEFINE_UNQUOTED([SPECTRANEXT_VAULT_TRUST_HEADER], ["$vault_header"], [Pinned vault public-key header])
  ])])

MBEDTLS_CFLAGS=
MBEDTLS_LIBS=
if test "$build_spectranet" = yes; then
  mbedtls_libdir="$srcdir/3rdparty/dist/lib"
  mbedtls_incdir="$srcdir/3rdparty/dist/include"
  AC_MSG_CHECKING([for mbedTLS (Spectranet TLS)])
  if test -f "$mbedtls_libdir/libmbedtls.a" && test -f "$mbedtls_incdir/mbedtls/ssl.h"; then
    MBEDTLS_CFLAGS="-I$mbedtls_incdir"
    MBEDTLS_LIBS="-L$mbedtls_libdir -lmbedtls -lmbedx509 -lmbedcrypto"
    AC_MSG_RESULT([yes])
  else
    AC_MSG_RESULT([no])
    AC_MSG_ERROR([Spectranet needs mbedTLS in 3rdparty/dist (headers + libmbedtls.a). From the repo: cd 3rdparty && make mbedtls])
  fi
fi
AC_SUBST(MBEDTLS_CFLAGS)
AC_SUBST(MBEDTLS_LIBS)

LIBSSH2_CFLAGS=
LIBSSH2_LIBS=
if test "$build_spectranet" = yes; then
  libssh2_libdir="$srcdir/3rdparty/dist/lib"
  libssh2_incdir="$srcdir/3rdparty/dist/include"
  AC_MSG_CHECKING([for libssh2 (Spectranet SSH)])
  if test -f "$libssh2_libdir/libssh2.a" && test -f "$libssh2_incdir/libssh2.h"; then
    LIBSSH2_CFLAGS="-I$libssh2_incdir"
    LIBSSH2_LIBS="-L$libssh2_libdir -lssh2"
    AC_MSG_RESULT([yes])
  else
    AC_MSG_RESULT([no])
    AC_MSG_ERROR([Spectranet SSH needs libssh2 in 3rdparty/dist (headers + libssh2.a). From the repo: cd 3rdparty && make libssh2])
  fi
fi
AC_SUBST(LIBSSH2_CFLAGS)
AC_SUBST(LIBSSH2_LIBS)

dnl See if Linux TAP devices are supported
AC_MSG_CHECKING(whether Linux TAP devices are supported)
ac_save_CPPFLAGS="$CPPFLAGS"
CPPFLAGS="$CPPFLAGS $LIBSPECTRUM_CFLAGS"
AC_COMPILE_IFELSE(
  [AC_LANG_PROGRAM([[
      #include <linux/if_tun.h>
      #include <net/if.h>
      #include <sys/ioctl.h>
    ]],[[
      int test1 = IFF_TAP | IFF_NO_PI;
      int test2 = TUNSETIFF;
    ]])
  ],
  [AC_DEFINE([BUILD_SPECCYBOOT], 1, [Define to 1 if SpeccyBoot is supported.])
  linux_tap=yes
  AC_MSG_RESULT(yes)],
  [AC_MSG_RESULT(no)]
)
CPPFLAGS="$ac_save_CPPFLAGS"
AM_CONDITIONAL(HAVE_TUNTAP, test x$linux_tap != x)
AM_CONDITIONAL(BUILD_SPECCYBOOT, test x$linux_tap != x)

dnl Work out which standard routines we're missing
AC_MSG_CHECKING(which standard routines we're missing)
missing_routines=''
if test "$ac_cv_func_dirname" = no; then
  missing_routines="$missing_routines"'dirname '
fi
AM_CONDITIONAL(COMPAT_DIRNAME, test "$ac_cv_func_dirname" = no)
if test "$ac_cv_func_getopt_long" = no; then
  case "$host_os" in
    amigaos|morphos)
      dnl Our getopt_long replacement doesn't work, so don't use it
      ;;
    *)
      compat_getopt=yes
      missing_routines="$missing_routines"'getopt_long '
      ;;
  esac
fi
AM_CONDITIONAL(COMPAT_GETOPT, test "$compat_getopt" = yes)
if test "x$missing_routines" = x; then
  missing_routines='(none)'
fi
AC_MSG_RESULT($missing_routines)

FUSEX_LIB=
FUSEX_LDFLAGS=
FUSEX_WHOLE_ARCHIVE=
FUSEX_NO_WHOLE_ARCHIVE=
LIBSPECTRUM_ARCHIVE=
LIBSPECTRUM_PRIVATE_LIBS=

AS_IF([test "$UI" = null], [

AC_MSG_CHECKING(how to link the libfusex shared library)
case "$host_os" in
  darwin*)
    FUSEX_LIB=libfusex.dylib
    FUSEX_LDFLAGS='-dynamiclib -install_name @rpath/libfusex.dylib'
    FUSEX_WHOLE_ARCHIVE=-force_load
    ;;
  linux*|*bsd*)
    dnl An ELF linker allows undefined symbols in a shared object, so without
    dnl --no-undefined they surface at the host's dlopen. ld64 errors anyway.
    FUSEX_LIB=libfusex.so
    FUSEX_LDFLAGS='-shared -Wl,-soname,libfusex.so -Wl,--no-undefined'
    FUSEX_WHOLE_ARCHIVE=-Wl,--whole-archive
    FUSEX_NO_WHOLE_ARCHIVE=-Wl,--no-whole-archive
    CFLAGS="$CFLAGS -fPIC"
    ;;
  mingw32*)
    dnl Windows resolves a DLL's dependencies by name, and the libspectrum
    dnl DLL ships beside libfusex, so link it shared.
    FUSEX_LIB=libfusex.dll
    FUSEX_LDFLAGS='-shared'
    FUSEX_WHOLE_ARCHIVE=-Wl,--whole-archive
    FUSEX_NO_WHOLE_ARCHIVE=-Wl,--no-whole-archive
    LIBSPECTRUM_ARCHIVE=-lspectrum
    ;;
  *)
    AC_MSG_RESULT(unknown)
    AC_MSG_ERROR([libfusex has not been built for $host_os])
    ;;
esac
AC_MSG_RESULT($FUSEX_LIB)

AS_IF([test -z "$LIBSPECTRUM_ARCHIVE"], [

dnl A shared libspectrum records the path it was installed at, which a host
dnl loading libfusex from elsewhere cannot resolve. -lspectrum leaves the
dnl choice to the linker's search order, and the shared library wins wherever
dnl both exist, so name the archive.
AC_MSG_CHECKING(for the libspectrum archive)
LIBSPECTRUM_ARCHIVE=`$PKG_CONFIG --variable=libdir libspectrum 2>/dev/null`/libspectrum.a
if test -f "$LIBSPECTRUM_ARCHIVE"; then
  AC_MSG_RESULT($LIBSPECTRUM_ARCHIVE)
else
  LIBSPECTRUM_ARCHIVE=-lspectrum
  AC_MSG_RESULT([not found, linking libspectrum dynamically])
  AC_MSG_WARN([libfusex will depend on a shared libspectrum at the path it was
               built against; build libspectrum with --disable-shared
               --with-pic for a relocatable library])
fi

dnl What the archive itself leaves unresolved, from the .pc file's Libs.private.
AC_MSG_CHECKING(for libspectrum's private link flags)
LIBSPECTRUM_PRIVATE_LIBS=`$PKG_CONFIG --static --libs libspectrum 2>/dev/null`
LIBSPECTRUM_PRIVATE_LIBS=`echo " $LIBSPECTRUM_PRIVATE_LIBS " | sed 's/ -lspectrum / /g'`
AC_MSG_RESULT($LIBSPECTRUM_PRIVATE_LIBS)

dnl Libs.private omits libbz2, and fuse does not link bzip2 itself, so a
dnl libspectrum built with bzip2 leaves BZ2_* unresolved. Ask the archive.
AC_MSG_CHECKING(whether the libspectrum archive needs libbz2)
if test -f "$LIBSPECTRUM_ARCHIVE" &&
   $NM -u "$LIBSPECTRUM_ARCHIVE" 2>/dev/null | grep BZ2_ >/dev/null 2>&1; then
  LIBSPECTRUM_PRIVATE_LIBS="$LIBSPECTRUM_PRIVATE_LIBS -lbz2"
  AC_MSG_RESULT(yes)
else
  AC_MSG_RESULT(no)
fi

])

])

AC_SUBST(FUSEX_LIB)
AC_SUBST(FUSEX_LDFLAGS)
AC_SUBST(FUSEX_WHOLE_ARCHIVE)
AC_SUBST(FUSEX_NO_WHOLE_ARCHIVE)
AC_SUBST(LIBSPECTRUM_ARCHIVE)
AC_SUBST(LIBSPECTRUM_PRIVATE_LIBS)

dnl Work out which compatibility routines to use
AC_MSG_CHECKING(which compatibility routines to use)
case "$host_os" in
  emscripten)
    COMPAT_OSNAME='unix'
    ;;
  amigaos)
    COMPAT_OSNAME='amiga'
    ;;
  linux*)
    COMPAT_OSNAME='linux'
    ;;
  morphos)
    COMPAT_OSNAME='morphos'
    ;;
  mingw32*)
    COMPAT_OSNAME='win32'
    AC_DEFINE([WINVER], 0x0500, [Minimal supported version of Windows is 2000])
    AC_DEFINE([_WIN32_IE], 0x501, [Internet Explorer 5.01 or higher is required])
    AC_DEFINE([WIN32_LEAN_AND_MEAN],, [Exclude rarely used stuff from Windows headers <windows.h>])
    ;;
  wii)
    COMPAT_OSNAME='wii'
    ;;
  *)
    COMPAT_OSNAME='unix'
    ;;
esac
AC_MSG_RESULT($COMPAT_OSNAME)
AM_CONDITIONAL(COMPAT_AMIGA, test "$COMPAT_OSNAME" = 'amiga')
AM_CONDITIONAL(COMPAT_LINUX, test "$COMPAT_OSNAME" = 'linux')
AM_CONDITIONAL(COMPAT_MORPHOS, test "$COMPAT_OSNAME" = 'morphos')
AM_CONDITIONAL(COMPAT_UNIX, test "$COMPAT_OSNAME" = 'unix')
AM_CONDITIONAL(COMPAT_WII, test "$COMPAT_OSNAME" = 'wii')
AM_CONDITIONAL(COMPAT_WIN32, test "$COMPAT_OSNAME" = 'win32')

WINSPARKLE_CFLAGS=
WINSPARKLE_LIBS=
if test "$COMPAT_OSNAME" = 'win32'; then
  winsparkle_libdir="$srcdir/data/win32"
  AC_MSG_CHECKING([for WinSparkle (Windows auto-update)])
  if test -f "$winsparkle_libdir/WinSparkle.dll" && test -f "$winsparkle_libdir/libWinSparkle.a" && test -f "$winsparkle_libdir/winsparkle.h"; then
    WINSPARKLE_CFLAGS="-I$winsparkle_libdir"
    WINSPARKLE_LIBS="-L$winsparkle_libdir -lWinSparkle"
    AC_MSG_RESULT([yes])
  else
    AC_MSG_RESULT([no])
    AC_MSG_ERROR([WinSparkle not found in data/win32 (WinSparkle.dll, libWinSparkle.a, winsparkle.h). Download from https://github.com/vslavik/winsparkle/releases])
  fi
fi
AC_SUBST(WINSPARKLE_CFLAGS)
AC_SUBST(WINSPARKLE_LIBS)

compat_darwin=no
case "$host_os" in
  darwin*) compat_darwin=yes ;;
esac
AM_CONDITIONAL(COMPAT_DARWIN, test "$compat_darwin" = yes)

AC_SUBST([DARWIN_SECURITY_LIBS], ["-framework Security -framework CoreFoundation"])
have_vault_secret_service=no
AS_IF([test "$COMPAT_OSNAME" = linux && test "$build_spectranet" = yes], [
  PKG_CHECK_MODULES([VAULT_SECRET], [libsecret-1 >= 0.18],
    [have_vault_secret_service=yes],
    [AC_MSG_WARN([libsecret-1 not found; the native key vault will be unavailable])])
])
AM_CONDITIONAL([HAVE_VAULT_SECRET_SERVICE], [test "$have_vault_secret_service" = yes])

dnl Native notification support used by callback audio. The single-threaded
dnl web target uses cooperative Asyncify waits, not POSIX semaphores.
if test "$ac_cv_c_emscripten" != yes &&
   { test "$audio_driver" = sdl || test "$audio_driver" = coreaudio; }; then
  case "$host_os" in
    darwin*)
      ;;
    mingw*) ;;
    *)
      AC_SEARCH_LIBS([sem_init], [pthread rt], [],
        [AC_MSG_FAILURE([SDL callback audio requires native POSIX semaphores])])
      AC_CHECK_FUNCS([sem_timedwait], [],
        [AC_MSG_FAILURE([SDL callback audio requires sem_timedwait])])
      AC_SEARCH_LIBS([clock_gettime], [rt], [],
        [AC_MSG_FAILURE([SDL callback audio requires clock_gettime])])
      ;;
  esac
fi

dnl Tell the Makefile whether SDL 2 flags are needed during the build
AM_CONDITIONAL(SDL2_JOYSTICK, test "$stick" = yes && { test "$UI" = gtk3 || test "$UI" = xlib; })
AM_CONDITIONAL(USE_SDL2, test "$use_sdl" = "2")

dnl Decide whether to install desktop and mime files
AC_ARG_ENABLE(desktop-integration,
AS_HELP_STRING([--enable-desktop-integration], [add menu entry and file associations]),
if test "$enableval" = yes; then desktopintegration=yes; else desktopintegration=no; fi,
desktopintegration=no)
AC_MSG_CHECKING(whether to install desktop file)
AC_MSG_RESULT($desktopintegration)
AM_CONDITIONAL(DESKTOP_INTEGRATION, test "$desktopintegration" = yes)
AC_CHECK_PROGS(GTK_UPDATE_ICON_CACHE,gtk-update-icon-cache,true)
if test "$desktopintegration" = "yes"; then
   AC_DEFINE([FUSE_ICON_AVAILABLE], 1, [Defined if the Fuse icon is installed])
fi

dnl Where to install the desktop and mime files
AC_ARG_WITH(desktop-dir,
AS_HELP_STRING([--with-desktop-dir=DIR], [location of desktop files (default=datadir)]),
if test "$withval" = no; then desktopdir=no; else desktopdir=yes; fi,
desktopdir=no)
if test "$desktopdir" = yes; then
  DESKTOP_DATADIR=$with_desktop_dir
else
  DESKTOP_DATADIR="$datadir"
fi
AM_CONDITIONAL(DESKTOP_DATADIR, test "$desktopdir" = yes)
AC_SUBST(DESKTOP_DATADIR)

dnl Where to install the bash completion script
AC_ARG_WITH([bash-completion-dir],
  [AS_HELP_STRING([--with-bash-completion-dir=DIR],
                  [install bash completion script in given directory])],
  if test "$withval" = no; then with_bash_completion_dir=""; fi
)
if test "$with_bash_completion_dir" = yes; then
  PKG_CHECK_VAR([BASH_COMPLETION_DIR], [bash-completion], [completionsdir], [],
                [BASH_COMPLETION_DIR="${sysconfdir}/bash_completion.d"])
else
  BASH_COMPLETION_DIR="$with_bash_completion_dir"
fi
AM_CONDITIONAL([BASH_COMPLETION], [test -n "$BASH_COMPLETION_DIR"])
AC_SUBST([BASH_COMPLETION_DIR])

dnl Do we want the low memory compile?
AC_MSG_CHECKING(whether low memory compile requested)
AC_ARG_ENABLE(smallmem,
[  --enable-smallmem       low memory compile needed],
if test "$enableval" = yes; then
    smallmem=yes;
else
    smallmem=no;
fi,
smallmem=no)
if test "$smallmem" = no; then
    AC_DEFINE([HAVE_ENOUGH_MEMORY], 1, [Defined if we've got enough memory to compile z80_ops.c])
fi
AC_MSG_RESULT($smallmem)

dnl Runtime assertions are for development, not normal optimized builds.
AC_MSG_CHECKING([whether runtime assertions are enabled])
AC_ARG_ENABLE([assertions],
  [AS_HELP_STRING([--enable-assertions],
    [enable runtime assertion checks (default: no)])],
  [], [enable_assertions=no])
AS_CASE([$enable_assertions],
  [yes], [CPPFLAGS="$CPPFLAGS -UNDEBUG"],
  [no], [CPPFLAGS="$CPPFLAGS -DNDEBUG"
         AC_DEFINE([NDEBUG], [1], [Define to disable runtime assertion checks])],
  [AC_MSG_ERROR([--enable-assertions accepts only yes or no])])
AC_MSG_RESULT([$enable_assertions])

dnl Do we want lots of warning messages?
AC_MSG_CHECKING(whether lots of warnings requested)
AC_ARG_ENABLE(warnings,
[  --enable-warnings       give lots of warnings if using gcc],
if test "$enableval" = yes; then
    warnings=yes;
else
    warnings=no;
fi,
warnings=no)
AC_MSG_RESULT($warnings)

dnl If it appears we're using gcc as our compiler, turn on warnings
if test "$ac_cv_c_compiler_gnu" = yes; then
    WARN_CFLAGS="-Wall -Wwrite-strings"
    dnl And possibly lots of warnings
    if test "$warnings" = yes; then
        WARN_CFLAGS="$WARN_CFLAGS -Wstrict-prototypes -Winline -Wshadow -Wpointer-arith -Wcast-qual -Wcast-align -Waggregate-return -W -Wsign-compare"
    fi
fi
AC_SUBST(WARN_CFLAGS)

AC_CONFIG_FILES([
Makefile
data/win32/fuse.manifest
data/win32/installer.nsi
])

AC_OUTPUT

dnl Status summary
echo ""
echo "****************************"
echo "*** Libspectrum features ***"
echo "****************************"
echo ""
echo "Internal GLib replacement: ${fakeglib}"
echo "zlib support: ${LIBSPEC_HAVE_ZLIB:-no}"
echo "bzip2 support: ${LIBSPEC_HAVE_BZ2:-no}"
echo ""
echo "********************"
echo "*** Fuse options ***"
echo "********************"
echo ""
echo "User interface: ${UI}"
if test "${UI}" = "gtk3"; then
   echo "Using GTK 3: ${gtk}"
fi
echo "Using SDL: ${use_sdl}"
if test x"${gpm}" != "x"; then
   echo "libgpm support: ${gpm}"
fi
echo "Joystick support: ${stick}"
echo "zlib support: ${zlib}"
echo "libxml2 support: ${libxml2}"
echo "libpng support: ${libpng}"
echo "Available audio drivers: ${audio_driver_list}"
echo "Selected audio driver: ${audio_driver}"
echo "GDB server support: ${gdbserver}"
echo "Spectranet support: ${build_spectranet}"
echo "SpeccyBoot support: ${linux_tap:-no}"
echo "TTX2000 S support: ${build_ttx2000s}"
echo "Desktop integration: ${desktopintegration}"

if test "${test_build}" != ""; then
  echo ""
  echo "*********************"
  echo "*** Testing build ***"
  echo "*********************"
  echo "This build will display the following information"
  echo "  to distinguish it from official version:"
  echo -e $test_build
fi

echo ""
echo "Type 'make' to compile Fuse"
echo ""
