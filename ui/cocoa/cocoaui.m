/* cocoaui.c: Routines for dealing with the Mac OS X user interface
   Copyright (c) 2006 Fredrick Meunier

   $Id$

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License along
   with this program; if not, write to the Free Software Foundation, Inc.,
   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

   Author contact information:

   E-mail: philip-fuse@shadowmagic.org.uk

*/

#include <config.h>

#include <stdio.h>

#import "FuseController.h"
#import "Emulator.h"

#include "display.h"
#include "fuse.h"
#include "ui/ui.h"
#include "ui/ui_internals.h"
#include "ui/uidisplay.h"
#include "pokefinder/pokefinder.h"
#include "pokefinder/pokemem.h"
#include "settings.h"
#include "cocoaui.h"
#include "tape.h"
#include "ui/scaler/scaler.h"

#define MESSAGE_MAX_LENGTH 256

#ifdef BUILD_SPECTRANET
#import "DisplayOpenGLView.h"
#include "peripherals/nic/vault_gate.h"

/* Sheet state belongs to AppKit. Only a granted, bounded field value crosses
 * back to the signed request. Ordinary emulation and reset stay responsive. */
static NSAlert *inputAlert;
static uint64_t displayedRequest;

static void open_key_sheet(uint64_t request, const char *name, const char *description, unsigned capacity)
{
  NSString *keyName = [NSString stringWithUTF8String:name];
  NSString *instructions = [NSString stringWithUTF8String:description];
  dispatch_async(dispatch_get_main_queue(), ^{
    NSWindow *parent = [[DisplayOpenGLView instance] window];
    if (!parent || [parent attachedSheet]) {
      vault_gate_finish_input(request, NULL, 0);
      return;
    }
    NSAlert *alert = [[[NSAlert alloc] init] autorelease];
    inputAlert = alert;
    displayedRequest = request;
    [alert setMessageText:@"Enter a value"];
    NSString *message = @"Save a value under “%@” in the Spectranext Vault and share it with the running program.";
    [alert setInformativeText:[NSString stringWithFormat:message, keyName]];
    NSButton *give = [alert addButtonWithTitle:@"Save and use"];
    [give setEnabled:NO];
    [[alert addButtonWithTitle:@"Cancel"] setKeyEquivalent:@"\e"];

    NSTextField *field = [[[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 340, 24)] autorelease];
    [field setPlaceholderString:@"Type or paste a value"];
    [field setAccessibilityLabel:@"Value"];
    [[field cell] setUsesSingleLineMode:YES];
    if (instructions.length) {
      NSTextField *help = [NSTextField wrappingLabelWithString:instructions];
      NSMutableAttributedString *text = [[[NSMutableAttributedString alloc]
        initWithString:instructions attributes:@{NSFontAttributeName:help.font}] autorelease];
      NSDataDetector *links = [NSDataDetector dataDetectorWithTypes:NSTextCheckingTypeLink error:NULL];
      for (NSTextCheckingResult *link in [links matchesInString:instructions options:0 range:NSMakeRange(0,instructions.length)]) {
        NSString *visible = [instructions substringWithRange:link.range];
        if ([visible hasPrefix:@"https://"] && link.URL.host.length)
          [text addAttribute:NSLinkAttributeName value:link.URL range:link.range];
      }
      [help setSelectable:YES];
      [help setAllowsEditingTextAttributes:YES];
      [help setAttributedStringValue:text];
      CGFloat height = ceil([[help cell] cellSizeForBounds:NSMakeRect(0,0,340,CGFLOAT_MAX)].height);
      [help setFrame:NSMakeRect(0,32,340,height)];
      NSView *accessory = [[[NSView alloc] initWithFrame:NSMakeRect(0,0,340,32+height)] autorelease];
      [accessory addSubview:help];
      [accessory addSubview:field];
      [alert setAccessoryView:accessory];
    } else {
      [alert setAccessoryView:field];
    }
    [[alert window] setInitialFirstResponder:field];

    NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
    id observer = [center addObserverForName:NSControlTextDidChangeNotification object:field
      queue:nil usingBlock:^(NSNotification *note) {
        NSString *text = [field stringValue];
        NSCharacterSet *invalid = [[NSCharacterSet characterSetWithRange:NSMakeRange(32,95)] invertedSet];
        [give setEnabled:[text length] > 0 && [text length] <= capacity &&
                         [text rangeOfCharacterFromSet:invalid].location == NSNotFound];
      }];
    [alert beginSheetModalForWindow:parent completionHandler:^(NSModalResponse result) {
      [center removeObserver:observer];
      if (result == NSAlertFirstButtonReturn) {
        NSString *text = [field stringValue];
        vault_gate_finish_input(request, (const uint8_t *)[text UTF8String], (unsigned)[text length]);
      } else {
        vault_gate_finish_input(request, NULL, 0);
      }
      [field setStringValue:@""];
      if (displayedRequest == request) {
        displayedRequest = 0;
        inputAlert = nil;
      }
    }];
  });
}

static void close_key_sheet(uint64_t request)
{
  dispatch_async(dispatch_get_main_queue(), ^{
    if (displayedRequest == request) {
      NSWindow *sheet = [inputAlert window];
      [[sheet sheetParent] endSheet:sheet returnCode:NSModalResponseCancel];
    }
  });
}
#endif

int 
ui_init( int *argc, char ***argv )
{
#ifdef BUILD_SPECTRANET
  vault_gate_set_input_ui(open_key_sheet, close_key_sheet);
#endif
  ui_mouse_present = 1;

  return 0;
}

int 
ui_event( void )
{
  return 0;
}

int 
ui_end( void )
{
  return 0;
}

int
ui_statusbar_update_speed( float speed )
{
  [[FuseController singleton] performSelectorOnMainThread:@selector(setTitle:)
              withObject:[NSString stringWithFormat:@"FuseX - %3.0f%%", speed]
              waitUntilDone:NO];

  return 0;
}

int
ui_mouse_grab( int startup )
{
  if( startup ) return 0;

  /* Lock the mouse pointer at its current position */
  CGAssociateMouseAndMouseCursorPosition(false);

  [NSCursor hide];

  [[FuseController singleton] setAcceptsMouseMovedEvents:YES];

  return 1;
}

int
ui_mouse_release( int suspend GCC_UNUSED )
{
  [[FuseController singleton] setAcceptsMouseMovedEvents:NO];

  /* Unlock the mouse pointer */
  CGAssociateMouseAndMouseCursorPosition(true);

  [NSCursor unhide];

  return 0;
}

/* Called on machine selection */
int
ui_widgets_reset( void )
{
  pokefinder_clear();

  return 0;
}

ui_confirm_save_t
ui_confirm_save_specific( const char *message )
{
  return [[Emulator instance] confirmSave:@(message)];
}

int
ui_query_message( const char *message )
{
  return [[Emulator instance] confirm:@(message)];
}

char *
ui_get_save_filename( const char *title )
{
  NSString *filename = [[Emulator instance] saveFilename:@(title)];
  return filename ? strdup( [filename fileSystemRepresentation] ) : NULL;
}

int
ui_tape_write( void )
{
  return [[Emulator instance] tapeWrite];
}

int
ui_disk_write( int which, int saveas )
{
  return [[Emulator instance] diskWrite:which saveAs: saveas ? YES : NO];
}

int
ui_mdr_write( int which, int saveas )
{
  return [[Emulator instance] if1MdrWrite:which saveAs: saveas ? YES : NO];
}

ui_confirm_joystick_t
ui_confirm_joystick( libspectrum_joystick libspectrum_type, int inputs )
{
  return [[Emulator instance] confirmJoystick:libspectrum_type inputs:inputs];
}

void
ui_pokemem_selector( const char *filename )
{
  pokemem_read_from_file( filename );
  
  [[FuseController singleton] performSelectorOnMainThread:@selector(showPokeMemoryPane:)
                                               withObject:nil
                                            waitUntilDone:NO];
}

int
ui_get_rollback_point( GSList *points )
{
  return -1;
}
