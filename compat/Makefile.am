## Process this file with automake to produce Makefile.in
## Copyright (c) 2003-2016 Philip Kendall
## Copyright (c) 2015 Sergio Baldoví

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

noinst_HEADERS += compat/getopt.h compat/wait.h

if BUILD_SPECTRANET
noinst_HEADERS += compat/tls.h compat/vault.h compat/unix/vault_native.h
if COMPAT_DARWIN
libfuse_la_SOURCES += compat/unix/vault_profile.c compat/darwin/vault.c compat/darwin/tls_backend.c
FUSE_CORE_LIBS += $(DARWIN_SECURITY_LIBS)
else
if COMPAT_WIN32
libfuse_la_SOURCES += compat/win32/vault.c compat/win32/tls_backend.c
FUSE_CORE_LIBS += -lcrypt32
else
libfuse_la_SOURCES += compat/unix/tls_backend.c
if HAVE_VAULT_SECRET_SERVICE
libfuse_la_SOURCES += compat/unix/vault_profile.c compat/linux/vault.c
AM_CPPFLAGS += $(VAULT_SECRET_CFLAGS)
FUSE_CORE_LIBS += $(VAULT_SECRET_LIBS)
else
libfuse_la_SOURCES += compat/vault_unavailable.c
endif
endif
endif
endif

## Single-waiter notification (also linked by backend unit tests).
if EMSCRIPTEN
COMPAT_WAIT_SOURCES = compat/emscripten/wait.c
else
if COMPAT_DARWIN
COMPAT_WAIT_SOURCES = compat/darwin/wait.c
else
if COMPAT_WIN32
COMPAT_WAIT_SOURCES = compat/win32/wait.c
else
COMPAT_WAIT_SOURCES = compat/unix/wait.c
endif
endif
endif

if HAVE_PCM_ADMISSION
libfuse_la_SOURCES += $(COMPAT_WAIT_SOURCES)
endif

if COMPAT_DIRNAME
libfuse_la_SOURCES += compat/dirname.c
endif

if COMPAT_GETOPT
libfuse_la_SOURCES += compat/getopt.c compat/getopt1.c
endif

## Amiga routines
if COMPAT_AMIGA
libfuse_la_SOURCES += \
                compat/unix/dir.c \
                compat/amiga/osname.c \
                compat/amiga/paths.c \
                compat/unix/timer.c \
                compat/unix/monotonic.c
endif

## Linux routines
if COMPAT_LINUX
libfuse_la_SOURCES += \
                compat/unix/dir.c \
                compat/unix/osname.c \
                compat/linux/relative_paths.c \
                compat/unix/paths.c \
                compat/unix/timer.c \
                compat/unix/monotonic.c

if HAVE_SOCKETS
libfuse_la_SOURCES += compat/unix/socket.c
endif
endif

## Morphos routines
if COMPAT_MORPHOS
libfuse_la_SOURCES += \
                compat/unix/dir.c \
                compat/morphos/osname.c \
                compat/amiga/paths.c \
                compat/unix/timer.c \
                compat/unix/monotonic.c
endif

## Unix routines
if COMPAT_UNIX
libfuse_la_SOURCES += \
                compat/unix/dir.c \
                compat/unix/osname.c \
                compat/unix/relative_paths.c \
                compat/unix/paths.c \
                compat/unix/timer.c \
                compat/unix/monotonic.c

if HAVE_SOCKETS
libfuse_la_SOURCES += compat/unix/socket.c
endif
endif

## Wii routines
if COMPAT_WII
libfuse_la_SOURCES += \
                compat/unix/dir.c \
                compat/wii/osname.c \
                compat/wii/paths.c \
                compat/wii/timer.c \
                compat/unix/monotonic.c
endif

## Windows routines
if COMPAT_WIN32
libfuse_la_SOURCES += \
                compat/unix/dir.c \
                compat/win32/osname.c \
                compat/win32/paths.c \
                compat/win32/timer.c \
                compat/win32/monotonic.c

if HAVE_SOCKETS
libfuse_la_SOURCES += compat/win32/socket.c
endif
endif

## SpeccyBoot routines
if HAVE_TUNTAP
libfuse_la_SOURCES += compat/unix/tuntap.c
endif
