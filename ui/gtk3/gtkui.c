/* gtkui.c: GTK routines for dealing with the user interface
   Copyright (c) 2000-2021 Philip Kendall, Russell Marks, Sergio Baldoví
   Copyright (c) 2026 Alberto Garcia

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

#include "config.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <gdk/gdkkeysyms.h>
#include <gtk/gtk.h>

#include <glib.h>

#include "libspectrum.h"

#include "debugger/debugger.h"
#include "fuse.h"
#include "infrastructure/startup_test.h"
#include "gtkinternals.h"
#include "keyboard.h"
#include "machine.h"
#include "machines/specplus3.h"
#include "menu.h"
#include "peripherals/ide/simpleide.h"
#include "peripherals/ide/zxatasp.h"
#include "peripherals/ide/zxcf.h"
#include "peripherals/joystick.h"
#include "psg.h"
#include "rzx.h"
#include "screenshot.h"
#include "settings.h"
#include "snapshot.h"
#include "timer/timer.h"
#include "ui/gtk3/resources.h"
#include "ui/display_timing.h"
#include "ui/ui.h"
#include "utils.h"

/* The main Fuse window */
GtkWidget *gtkui_window;

/* The area into which the screen will be drawn */
GtkWidget *gtkui_drawing_area;

static GtkWidget *header_bar;

/* The button in the header bar which shows the menu */
static GtkWidget *menu_button;

static int resources_owned;

/* Wait until the window has reached its final size before applying
   fullscreen changes. See gtkui_window_configure() for more details */
static int fullscreen_ready = 0;

/* The application, which owns the menu accelerators */
static GtkApplication *gtkui_app = NULL;

/* The builder holding the menu model created from menu_data.ui */
static GtkBuilder *menu_builder = NULL;

/* True if we were paused via the Machine/Pause menu item */
static int paused = 0;

/* Structure used by the radio button selection widgets (eg the
   graphics filter selectors and Machine/Select) */
typedef struct gtkui_select_info {

  GtkWidget *dialog;
  GtkWidget **buttons;

  /* Used by the graphics filter selectors */
  scaler_available_fn selector;
  scaler_type selected;

  /* Used by the joystick confirmation */
  ui_confirm_joystick_t joystick;

} gtkui_select_info;

static GtkWidget *gtkui_make_menu( void );

static void gtkui_make_header_bar( GtkWidget *menu );

static gboolean gtkui_lose_focus( GtkWidget*, GdkEvent*, gpointer );
static gboolean gtkui_gain_focus( GtkWidget*, GdkEvent*, gpointer );
static gboolean gtkui_window_state ( GtkWidget *, GdkEventWindowState *,
				     gpointer );
static gboolean gtkui_window_configure ( GtkWidget *,
					 GdkEventConfigure *, gpointer );

static gboolean gtkui_delete( GtkWidget *widget, GdkEvent *event,
			      gpointer data );

static void menu_options_filter_done( GtkWidget *widget, gpointer user_data );
static void menu_machine_select_done( GtkWidget *widget, gpointer user_data );

static const GtkTargetEntry drag_types[] =
{
    { (gchar *)"text/uri-list", GTK_TARGET_OTHER_APP, 0 }
};

static void gtkui_drag_data_received( GtkWidget *widget GCC_UNUSED,
                                      GdkDragContext *drag_context,
                                      gint x GCC_UNUSED, gint y GCC_UNUSED,
                                      GtkSelectionData *data,
                                      guint info GCC_UNUSED, guint timestamp )
{
  gchar *filename, **uris;
  gint selection_length;
  GdkAtom selection_target;
  gboolean success = FALSE;

  if( !data ) {
    gtk_drag_finish( drag_context, FALSE, FALSE, timestamp );
    return;
  }

  selection_length = gtk_selection_data_get_length( data );
  selection_target = gtk_selection_data_get_target( data );

  if ( selection_length > 0 &&
       selection_target == gdk_atom_intern( "text/uri-list", FALSE ) ) {

    uris = gtk_selection_data_get_uris( data );
    if( uris ) {
      if( uris[0] ) {
        /* Convert URI to a local path (handles %20 spaces and translates
           to the backend format) */
        filename = g_filename_from_uri( uris[0], NULL, NULL );

        if( filename ) {
          fuse_emulation_pause();
          utils_open_file( filename, settings_current.auto_load, NULL );
          g_free( filename );
          display_refresh_all();
          fuse_emulation_unpause();
          success = TRUE;
        }
      }
      g_strfreev( uris );
    }
  }

  gtk_drag_finish( drag_context, success, FALSE, timestamp );
}

/* GTK 3 applications have to opt in to the dark variant of their theme, so
   ask the desktop whether it prefers a dark style and keep
   gtk-application-prefer-dark-theme in sync with the answer. The XDG
   settings portal is the portable source for this; where it isn't running
   we read the GNOME setting directly. */

/* Values of the org.freedesktop.appearance color-scheme setting */
#define COLOR_SCHEME_PREFER_DARK 1

static GDBusProxy *settings_portal = NULL;
static GSettings *interface_settings = NULL;

static void
gtkui_set_dark_theme( gboolean prefer_dark )
{
  GtkSettings *settings = gtk_settings_get_default();

  if( settings )
    g_object_set( settings, "gtk-application-prefer-dark-theme", prefer_dark,
                  NULL );
}

static int
gtkui_portal_read_color_scheme( guint32 *color_scheme )
{
  GVariant *reply, *value;
  GError *error = NULL;
  int error_code = 1;

  reply = g_dbus_proxy_call_sync( settings_portal, "ReadOne",
                                  g_variant_new( "(ss)",
                                                 "org.freedesktop.appearance",
                                                 "color-scheme" ),
                                  G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error );

  /* ReadOne is only in version 2 and later of the portal; earlier versions
     have Read, which returns the value wrapped in a second variant */
  if( !reply && g_error_matches( error, G_DBUS_ERROR,
                                 G_DBUS_ERROR_UNKNOWN_METHOD ) ) {
    g_clear_error( &error );
    reply = g_dbus_proxy_call_sync( settings_portal, "Read",
                                    g_variant_new( "(ss)",
                                                   "org.freedesktop.appearance",
                                                   "color-scheme" ),
                                    G_DBUS_CALL_FLAGS_NONE, 1000, NULL,
                                    &error );
  }

  if( !reply ) {
    g_error_free( error );
    return 1;
  }

  g_variant_get( reply, "(v)", &value );

  while( g_variant_is_of_type( value, G_VARIANT_TYPE_VARIANT ) ) {
    GVariant *inner = g_variant_get_variant( value );
    g_variant_unref( value );
    value = inner;
  }

  if( g_variant_is_of_type( value, G_VARIANT_TYPE_UINT32 ) ) {
    *color_scheme = g_variant_get_uint32( value );
    error_code = 0;
  }

  g_variant_unref( value );
  g_variant_unref( reply );

  return error_code;
}

static void
gtkui_portal_signal( GDBusProxy *proxy GCC_UNUSED,
                     gchar *sender_name GCC_UNUSED, gchar *signal_name,
                     GVariant *parameters, gpointer data GCC_UNUSED )
{
  const char *namespace, *key;
  GVariant *value;

  if( strcmp( signal_name, "SettingChanged" ) ) return;

  g_variant_get( parameters, "(&s&sv)", &namespace, &key, &value );

  if( !strcmp( namespace, "org.freedesktop.appearance" ) &&
      !strcmp( key, "color-scheme" ) &&
      g_variant_is_of_type( value, G_VARIANT_TYPE_UINT32 ) )
    gtkui_set_dark_theme( g_variant_get_uint32( value ) ==
                          COLOR_SCHEME_PREFER_DARK );

  g_variant_unref( value );
}

static void
gtkui_gsettings_changed( GSettings *settings, gchar *key GCC_UNUSED,
                         gpointer data GCC_UNUSED )
{
  char *color_scheme = g_settings_get_string( settings, "color-scheme" );

  gtkui_set_dark_theme( !strcmp( color_scheme, "prefer-dark" ) );

  g_free( color_scheme );
}

static int
gtkui_follow_gsettings_color_scheme( void )
{
  GSettingsSchemaSource *source;
  GSettingsSchema *schema;

  source = g_settings_schema_source_get_default();
  if( !source ) return 1;

  schema = g_settings_schema_source_lookup( source,
                                            "org.gnome.desktop.interface",
                                            TRUE );
  if( !schema ) return 1;

  if( !g_settings_schema_has_key( schema, "color-scheme" ) ) {
    g_settings_schema_unref( schema );
    return 1;
  }

  interface_settings = g_settings_new_full( schema, NULL, NULL );
  g_settings_schema_unref( schema );

  g_signal_connect( interface_settings, "changed::color-scheme",
                    G_CALLBACK( gtkui_gsettings_changed ), NULL );
  gtkui_gsettings_changed( interface_settings, NULL, NULL );

  return 0;
}

static void
gtkui_follow_desktop_color_scheme( void )
{
  GError *error = NULL;
  guint32 color_scheme;

  settings_portal =
    g_dbus_proxy_new_for_bus_sync( G_BUS_TYPE_SESSION,
                                   G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES |
                                   G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START,
                                   NULL,
                                   "org.freedesktop.portal.Desktop",
                                   "/org/freedesktop/portal/desktop",
                                   "org.freedesktop.portal.Settings",
                                   NULL, &error );

  if( settings_portal ) {
    if( !gtkui_portal_read_color_scheme( &color_scheme ) ) {
      g_signal_connect( settings_portal, "g-signal",
                        G_CALLBACK( gtkui_portal_signal ), NULL );
      gtkui_set_dark_theme( color_scheme == COLOR_SCHEME_PREFER_DARK );
      return;
    }
    g_clear_object( &settings_portal );
  } else {
    g_error_free( error );
  }

  gtkui_follow_gsettings_color_scheme();
}

int
ui_init( int *argc, char ***argv )
{
  GtkWidget *box, *menu;
  GtkSettings *settings;

  g_set_prgname( FUSE_APP_ID );

  if( !gtk_init_check( argc, argv ) ) {
    fprintf( stderr, "%s: could not initialize GTK display\n", fuse_progname );
    return 1;
  }

  gtkui_follow_desktop_color_scheme();

  g_resources_register( gtkui_get_resource() );
  resources_owned = 1;

  /* The application is what holds the menu accelerators; Fuse runs its own
     main loop, so it is registered but never run */
  gtkui_app = gtk_application_new( "org.speccytools.FuseX",
                                   G_APPLICATION_NON_UNIQUE );
  if( !g_application_register( G_APPLICATION( gtkui_app ), NULL, NULL ) ) {
    fprintf(stderr,"%s: couldn't register the application at %s:%d\n",
	    fuse_progname,__FILE__,__LINE__);
    goto failed;
  }

  gtkui_window = gtk_application_window_new( gtkui_app );
  gtk_application_window_set_show_menubar( GTK_APPLICATION_WINDOW( gtkui_window ),
                                           FALSE );
  if( FUSE_STARTUP_FAIL( "gtk.window" ) ) goto failed;

#ifdef FUSE_ICON_AVAILABLE
  gtk_window_set_icon_name( GTK_WINDOW( gtkui_window ), FUSE_APP_ID );
#endif

  settings = gtk_widget_get_settings( GTK_WIDGET( gtkui_window ) );
  g_object_set( settings, "gtk-menu-bar-accel", "F1", NULL );
  gtk_window_set_title( GTK_WINDOW(gtkui_window), "FuseX" );

  g_signal_connect(G_OBJECT(gtkui_window), "delete-event",
		   G_CALLBACK(gtkui_delete), NULL);
  g_signal_connect(G_OBJECT(gtkui_window), "key-press-event",
		   G_CALLBACK(gtkkeyboard_keypress), NULL);
  gtk_widget_add_events( gtkui_window, GDK_KEY_RELEASE_MASK );
  g_signal_connect(G_OBJECT(gtkui_window), "key-release-event",
		   G_CALLBACK(gtkkeyboard_keyrelease), NULL);
  g_signal_connect(G_OBJECT(gtkui_window), "window-state-event",
		   G_CALLBACK(gtkui_window_state), NULL);

  /* If we lose the focus, disable all keys */
  g_signal_connect( G_OBJECT( gtkui_window ), "focus-out-event",
		    G_CALLBACK( gtkui_lose_focus ), NULL );
  g_signal_connect( G_OBJECT( gtkui_window ), "focus-in-event",
		    G_CALLBACK( gtkui_gain_focus ), NULL );

  gtk_drag_dest_set( GTK_WIDGET( gtkui_window ),
                     GTK_DEST_DEFAULT_ALL,
                     drag_types,
                     ARRAY_SIZE( drag_types ),
                     GDK_ACTION_COPY | GDK_ACTION_PRIVATE | GDK_ACTION_MOVE );
                     /* GDK_ACTION_PRIVATE alone DNW with ROX-Filer,
                        GDK_ACTION_MOVE allow DnD from KDE */

  g_signal_connect( G_OBJECT( gtkui_window ), "drag-data-received",
		    G_CALLBACK( gtkui_drag_data_received ), NULL );

  box = gtk_box_new( GTK_ORIENTATION_VERTICAL, 0 );
  gtk_container_add(GTK_CONTAINER(gtkui_window), box);

  menu = gtkui_make_menu();
  if( !menu ) {
    fprintf(stderr,"%s: couldn't make menus %s:%d\n",
	    fuse_progname,__FILE__,__LINE__);
    goto failed;
  }
  if( FUSE_STARTUP_FAIL( "gtk.menu" ) ) goto failed;

  gtkui_make_header_bar( menu );

  gtkui_drawing_area = gtk_drawing_area_new();
  if(!gtkui_drawing_area) {
    fprintf(stderr,"%s: couldn't create drawing area at %s:%d\n",
	    fuse_progname,__FILE__,__LINE__);
    goto failed;
  }

  /* Set minimum size for drawing area */
  gtk_widget_set_size_request( gtkui_drawing_area, DISPLAY_ASPECT_WIDTH,
                               DISPLAY_SCREEN_HEIGHT );

  gtkmouse_init();

  gtk_box_pack_start( GTK_BOX(box), gtkui_drawing_area, TRUE, TRUE, 0 );

  /* Create the statusbar */
  gtkstatusbar_create( GTK_BOX( box ) );

  gtk_widget_show_all( gtkui_window );
  gtkstatusbar_set_visibility( settings_current.statusbar );

  /* Wait until the window gets its final size before going fullscreen,
     so it can later restore its expected windowed size correctly. */
  fullscreen_ready = !settings_current.full_screen;
  if( settings_current.full_screen ) {
    g_signal_connect( G_OBJECT( gtkui_window ), "configure-event",
                      G_CALLBACK( gtkui_window_configure ), NULL );
  }

  ui_mouse_present = 1;

  return 0;

failed:
  ui_end();
  return 1;
}

static void
gtkui_menu_deactivate( GtkMenuShell *menu GCC_UNUSED,
		       gpointer data GCC_UNUSED )
{
  ui_mouse_resume();
}

static void
gtkui_open_clicked( GtkButton *button GCC_UNUSED, gpointer data GCC_UNUSED )
{
  menu_file_open( NULL, NULL, NULL );
}

/* Hang the menu off a button in a header bar, and make that header bar the
   window's titlebar */
static void
gtkui_make_header_bar( GtkWidget *menu )
{
  GtkWidget *open_button;

  header_bar = gtk_header_bar_new();
  gtk_header_bar_set_show_close_button( GTK_HEADER_BAR( header_bar ), TRUE );
  gtk_header_bar_set_title( GTK_HEADER_BAR( header_bar ), "Fuse" );

  open_button =
    gtk_button_new_from_icon_name( "document-open-symbolic",
                                   GTK_ICON_SIZE_BUTTON );
  gtk_widget_set_tooltip_text( open_button, "Open a file (F3)" );
  /* Every key belongs to the emulated machine, so nothing in the header
     bar may take the keyboard focus: a focused button would swallow
     Space and Enter */
  gtk_widget_set_can_focus( open_button, FALSE );
  g_signal_connect( G_OBJECT( open_button ), "clicked",
                    G_CALLBACK( gtkui_open_clicked ), NULL );
  gtk_header_bar_pack_start( GTK_HEADER_BAR( header_bar ), open_button );

  menu_button = gtk_menu_button_new();
  gtk_button_set_image( GTK_BUTTON( menu_button ),
                        gtk_image_new_from_icon_name( "open-menu-symbolic",
                                                      GTK_ICON_SIZE_BUTTON ) );
  gtk_menu_button_set_popup( GTK_MENU_BUTTON( menu_button ), menu );
  gtk_widget_set_tooltip_text( menu_button, "Main menu (F1)" );
  gtk_widget_set_can_focus( menu_button, FALSE );
  gtk_header_bar_pack_end( GTK_HEADER_BAR( header_bar ), menu_button );

  gtk_window_set_titlebar( GTK_WINDOW( gtkui_window ), header_bar );
  gtk_widget_show_all( header_bar );
}

/* The state each menu item and submenu has been set to, before the
   submenus above it are taken into account */
static GHashTable *menu_item_states = NULL;

/* The name of the GAction for the menu item with this UI independent
   path: lower case, path separators turned into dashes and everything
   which isn't a letter or a digit dropped, as in menu_data.pl */
static char *
gtkui_action_name( const char *path )
{
  GString *name;
  const char *p;

  name = g_string_new( NULL );

  for( p = path; *p; p++ ) {
    char c = g_ascii_tolower( *p );

    if( c == '/' ) c = '-';

    if( g_ascii_isalnum( c ) || c == '-' ) g_string_append_c( name, c );
  }

  if( name->len && name->str[0] == '-' ) g_string_erase( name, 0, 1 );

  return g_string_free( name, FALSE );
}

/* Show the menu when its accelerator is pressed */
static void
gtkui_primary_menu( GSimpleAction *action GCC_UNUSED,
                    GVariant *parameter GCC_UNUSED, gpointer data GCC_UNUSED )
{
  gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON( menu_button ), TRUE );
}

static GActionEntry gtkui_window_actions[] = {
  { "primary-menu", gtkui_primary_menu, NULL, NULL, NULL }
};

static GtkWidget *
gtkui_make_menu( void )
{
  GtkWidget *menu;
  GMenuModel *model;
  gtkui_menu_accel *entry;
  GError *error = NULL;

  /* The menu items act on the window: the application turns the
     accelerators into activations of the same actions */
  g_action_map_add_action_entries( G_ACTION_MAP( gtkui_window ),
                                   gtkui_menu_data, gtkui_menu_data_size,
                                   NULL );
  g_action_map_add_action_entries( G_ACTION_MAP( gtkui_window ),
                                   gtkui_window_actions,
                                   ARRAY_SIZE( gtkui_window_actions ), NULL );

  for( entry = gtkui_menu_accels; entry->action; entry++ ) {
    const char *accels[] = { entry->accel, NULL };
    gtk_application_set_accels_for_action( gtkui_app, entry->action, accels );
  }

  {
    const char *accels[] = { "F1", NULL };
    gtk_application_set_accels_for_action( gtkui_app, "win.primary-menu",
                                           accels );
  }

  menu_builder = gtk_builder_new();
  if( !gtk_builder_add_from_resource( menu_builder, GTK_MENU_DATA, &error ) ) {
    g_error_free( error );
    return NULL;
  }

  model = G_MENU_MODEL( gtk_builder_get_object( menu_builder, "MainMenu" ) );
  if( !model ) return NULL;

  menu = gtk_menu_new_from_model( model );
  g_signal_connect( G_OBJECT( menu ), "deactivate",
		    G_CALLBACK( gtkui_menu_deactivate ), NULL );

  /* Start various menus in the 'off' state */
  ui_menu_activate( UI_MENU_ITEM_AY_LOGGING, 0 );
  ui_menu_activate( UI_MENU_ITEM_FILE_MOVIE_RECORDING, 0 );
  ui_menu_activate( UI_MENU_ITEM_MACHINE_PROFILER, 0 );
  ui_menu_activate( UI_MENU_ITEM_RECORDING, 0 );
  ui_menu_activate( UI_MENU_ITEM_RECORDING_ROLLBACK, 0 );
  ui_menu_activate( UI_MENU_ITEM_TAPE_RECORDING, 0 );
#ifdef HAVE_LIB_XML2
  ui_menu_activate( UI_MENU_ITEM_FILE_SVG_CAPTURE, 0 );
#endif
  return menu;
}

int
ui_event(void)
{
  display_timing_input_begin();
  while(gtk_events_pending())
    gtk_main_iteration();
  display_timing_input_end();
  return 0;
}

int
ui_end(void)
{
  /* Stop callbacks before destroying widgets after machine teardown. */
  gtkdisplay_end();
  if( gtkui_window ) {
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkui_delete, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkkeyboard_keypress, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkkeyboard_keyrelease, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkui_lose_focus, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkui_gain_focus, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkui_window_state, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkui_window_configure, NULL );
    g_signal_handlers_disconnect_by_func( gtkui_window, gtkui_drag_data_received, NULL );
    gtk_widget_hide( gtkui_window );
  }
  if( menu_button ) {
    GtkMenu *menu = gtk_menu_button_get_popup( GTK_MENU_BUTTON( menu_button ) );
    if( menu )
      g_signal_handlers_disconnect_by_func( menu, gtkui_menu_deactivate, NULL );
  }
  if( gtkui_window ) gtk_widget_destroy( gtkui_window );
  gtkui_window = gtkui_drawing_area = header_bar = menu_button = NULL;

  g_clear_object( &menu_builder );
  g_clear_object( &gtkui_app );

  if( menu_item_states ) {
    g_hash_table_destroy( menu_item_states );
    menu_item_states = NULL;
  }

  if( resources_owned ) {
    resources_owned = 0;
    g_resources_unregister( gtkui_get_resource() );
  }
  ui_mouse_present = 0;

  g_clear_object( &settings_portal );
  g_clear_object( &interface_settings );

  return 0;
}

/* Create a dialog box with the given error message */
int
ui_error_specific( ui_error_level severity, const char *message )
{
  GtkWidget *dialog, *label, *vbox, *content_area;
  const gchar *title;

  /* If we don't have a UI yet, we can't output widgets */
  if( !display_ui_initialised ) return 0;

  /* Set the appropriate title */
  switch( severity ) {
  case UI_ERROR_INFO:	 title = "FuseX - Info"; break;
  case UI_ERROR_WARNING: title = "FuseX - Warning"; break;
  case UI_ERROR_ERROR:	 title = "FuseX - Error"; break;
  default:		 title = "FuseX - (Unknown Error Level)"; break;
  }

  /* Create the dialog box */
  dialog = gtkstock_dialog_new( title, G_CALLBACK( gtk_widget_destroy ) );

  /* Add the OK button into the lower half */
  gtkstock_create_close( dialog, NULL, G_CALLBACK (gtk_widget_destroy),
			 FALSE );

  /* Create a label with that message */
  label = gtk_label_new( message );

  /* Make a new vbox for the top part for saner spacing */
  vbox = gtk_box_new( GTK_ORIENTATION_VERTICAL, 0 );
  content_area = gtk_dialog_get_content_area( GTK_DIALOG( dialog ) );
  gtk_box_pack_start( GTK_BOX( content_area ), vbox, TRUE, TRUE, 0 );
  gtk_container_set_border_width( GTK_CONTAINER( vbox ), 5 );

  /* Put the label in it */
  gtk_container_add( GTK_CONTAINER( vbox ), label );

  gtk_widget_show_all( dialog );

  return 0;
}

/* The callbacks used by various routines */

static gboolean
gtkui_lose_focus( GtkWidget *widget GCC_UNUSED,
		  GdkEvent *event GCC_UNUSED, gpointer data GCC_UNUSED )
{
  keyboard_release_all();
  ui_mouse_suspend();
  return TRUE;
}

static gboolean
gtkui_gain_focus( GtkWidget *widget GCC_UNUSED,
		  GdkEvent *event GCC_UNUSED, gpointer data GCC_UNUSED )
{
  ui_mouse_resume();
  return TRUE;
}

void
gtkui_fullscreen_apply( void )
{
  GdkWindow *window = gtk_widget_get_window( gtkui_window );
  int state;

  /* Don't touch the window until it has reached its final size at startup */
  if( !fullscreen_ready || !window ) return;

  /* Nothing to do if the window is already in the requested state */
  state = gdk_window_get_state( window ) & GDK_WINDOW_STATE_FULLSCREEN;
  if( !!state == !!settings_current.full_screen )
    return;

  if( settings_current.full_screen ) {
    gtk_window_fullscreen( GTK_WINDOW( gtkui_window ) );
  } else {
    gtk_window_unfullscreen( GTK_WINDOW( gtkui_window ) );
  }
}

static gboolean
gtkui_window_state ( GtkWidget *widget, GdkEventWindowState *event,
                     gpointer data GCC_UNUSED )
{
  if( event->changed_mask & GDK_WINDOW_STATE_FULLSCREEN )
    settings_current.full_screen =
      !!( event->new_window_state & GDK_WINDOW_STATE_FULLSCREEN );

  return FALSE;
}

/* Go fullscreen at startup once the window has reached its final size.
   This is necessary so, when we leave fullscreen, the window is restored
   to the expected size according to the selected scaler, and not to
   the initial size before the scaler was applied. */
static gboolean
gtkui_window_configure( GtkWidget *widget, GdkEventConfigure *event,
			gpointer data GCC_UNUSED )
{
  int width, height;

  /* Fuse resizes the window a few times during startup so we receive
     several configure events. Wait until one where the window is as big
     as it's supposed to according to the selected scaler. */
  gtkdisplay_get_window_size( &width, &height );
  if( event->width < width || event->height < height )
    return FALSE;

  /* Once the window has the final size we can stop listening to these
   * events. */
  g_signal_handlers_disconnect_by_func(
    widget, G_CALLBACK( gtkui_window_configure ), NULL );

  fullscreen_ready = 1;
  gtkui_fullscreen_apply();

  return FALSE;
}

/* Called by the main window on a "delete-event" */
static gboolean
gtkui_delete( GtkWidget *widget GCC_UNUSED, GdkEvent *event GCC_UNUSED,
              gpointer data GCC_UNUSED )
{
  menu_file_exit( NULL, NULL, NULL );
  return TRUE;
}

/* Called by the menu when File/Exit selected */
MENU_CALLBACK( menu_file_exit )
{
  if( gtkui_confirm( "Exit Fuse?" ) ) {

    if( menu_check_media_changed() ) return;

    fuse_exiting = 1;

    /* Stop the paused state to allow us to exit (occurs from main
       emulation loop) */
    if( paused ) menu_machine_pause( NULL, NULL, NULL );

    /* Ensure we break out of the main Z80 loop, there could be active
       breakpoints before the next event */
    debugger_exit_emulator( NULL );
  }
}

/* Select a graphics filter from those for which `available' returns
   true */
scaler_type
menu_get_scaler( scaler_available_fn selector )
{
  GtkWidget *content_area;
  gtkui_select_info dialog;
  GSList *button_group = NULL;

  int count;
  scaler_type scaler;

  /* Store the function which tells us which scalers are currently
     available */
  dialog.selector = selector;

  /* No scaler currently selected */
  dialog.selected = SCALER_NUM;

  /* Some space to store the radio buttons in */
  dialog.buttons = malloc( SCALER_NUM * sizeof(GtkWidget* ) );
  if( dialog.buttons == NULL ) {
    ui_error( UI_ERROR_ERROR, "out of memory at %s:%d", __FILE__, __LINE__ );
    return SCALER_NUM;
  }

  count = 0;

  /* Create the necessary widgets */
  dialog.dialog = gtkstock_dialog_new( "FuseX - Select Scaler", NULL );
  content_area = gtk_dialog_get_content_area( GTK_DIALOG( dialog.dialog ) );

  for( scaler = 0; scaler < SCALER_NUM; scaler++ ) {

    if( !selector( scaler ) ) continue;

    dialog.buttons[ count ] =
      gtk_radio_button_new_with_label( button_group, scaler_name( scaler ) );
    button_group =
      gtk_radio_button_get_group( GTK_RADIO_BUTTON( dialog.buttons[ count ] ) );

    gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON( dialog.buttons[ count ] ),
				  current_scaler == scaler );

    gtk_container_add( GTK_CONTAINER( content_area ), dialog.buttons[ count ] );

    count++;
  }

  /* Create and add the actions buttons to the dialog box */
  gtkstock_create_ok_cancel( dialog.dialog, NULL,
                             G_CALLBACK( menu_options_filter_done ),
                             (gpointer) &dialog, DEFAULT_DESTROY,
                             DEFAULT_DESTROY );

  gtk_dialog_set_default_response( GTK_DIALOG( dialog.dialog ),
                                   GTK_RESPONSE_OK );

  gtk_widget_show_all( dialog.dialog );

  /* Process events until the window is done with */
  gtk_main();

  return dialog.selected;
}

/* Callback used by the filter selection dialog */
static void
menu_options_filter_done( GtkWidget *widget GCC_UNUSED, gpointer user_data )
{
  int i, count;
  gtkui_select_info *ptr = (gtkui_select_info*)user_data;

  count = 0;

  for( i = 0; i < SCALER_NUM; i++ ) {

    if( !ptr->selector( i ) ) continue;

    if( gtk_toggle_button_get_active(
	  GTK_TOGGLE_BUTTON( ptr->buttons[ count ] )
	)
      ) {
      ptr->selected = i;
    }

    count++;
  }

  gtk_widget_destroy( ptr->dialog );
  gtk_main_quit();
}

static gboolean
gtkui_run_main_loop( gpointer user_data GCC_UNUSED )
{
  gtk_main();
  return FALSE;
}

/* Machine/Pause */
MENU_CALLBACK( menu_machine_pause )
{
  int error;

  if( paused ) {
    paused = 0;
    ui_statusbar_update( UI_STATUSBAR_ITEM_PAUSED,
			 UI_STATUSBAR_STATE_INACTIVE );
    timer_estimate_reset();
    gtk_main_quit();
  } else {

    /* Stop recording any competition mode RZX file */
    if( rzx_recording && rzx_competition_mode ) {
      ui_error( UI_ERROR_INFO, "Stopping competition mode RZX recording" );
      error = rzx_stop_recording(); if( error ) return;
    }

    paused = 1;
    ui_statusbar_update( UI_STATUSBAR_ITEM_PAUSED, UI_STATUSBAR_STATE_ACTIVE );

    /* Create nested main loop outside this callback to allow unpause */
    g_idle_add( (GSourceFunc)gtkui_run_main_loop, NULL );
  }

}

/* Called by the menu when Machine/Reset selected */
MENU_CALLBACK_WITH_ACTION( menu_machine_reset )
{
  int hard_reset = action;
  const char *message = "Reset?";

  if( hard_reset )
    message = "Hard reset?";

  if( !gtkui_confirm( message ) )
    return;

  /* Stop any ongoing RZX */
  rzx_stop_recording();
  rzx_stop_playback( 1 );

  if( machine_reset( hard_reset ) ) {
    ui_error( UI_ERROR_ERROR, "couldn't reset machine: giving up!" );

    /* FIXME: abort() seems a bit extreme here, but it'll do for now */
    fuse_abort();
  }
}

/* Called by the menu when Machine/Select selected */
MENU_CALLBACK( menu_machine_select )
{
  GtkWidget *content_area;
  gtkui_select_info dialog;

  int i;

  /* Some space to store the radio buttons in */
  dialog.buttons = malloc( machine_count * sizeof(GtkWidget* ) );
  if( dialog.buttons == NULL ) {
    ui_error( UI_ERROR_ERROR, "out of memory at %s:%d", __FILE__, __LINE__ );
    return;
  }

  /* Stop emulation */
  fuse_emulation_pause();

  /* Create the necessary widgets */
  dialog.dialog = gtkstock_dialog_new( "FuseX - Select Machine", NULL );
  content_area = gtk_dialog_get_content_area( GTK_DIALOG( dialog.dialog ) );

  dialog.buttons[0] =
    gtk_radio_button_new_with_label(
      NULL, libspectrum_machine_name( machine_types[0]->machine )
    );

  for( i=1; i<machine_count; i++ ) {
    dialog.buttons[i] =
      gtk_radio_button_new_with_label(
        gtk_radio_button_get_group( GTK_RADIO_BUTTON( dialog.buttons[i-1] ) ),
	libspectrum_machine_name( machine_types[i]->machine )
      );
  }

  for( i=0; i<machine_count; i++ ) {
    gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON( dialog.buttons[i] ),
				  machine_current == machine_types[i] );
    gtk_container_add( GTK_CONTAINER( content_area ), dialog.buttons[i] );
  }

  /* Create and add the actions buttons to the dialog box */
  gtkstock_create_ok_cancel( dialog.dialog, NULL,
                             G_CALLBACK( menu_machine_select_done ),
                             (gpointer) &dialog, DEFAULT_DESTROY,
                             DEFAULT_DESTROY );

  gtk_dialog_set_default_response( GTK_DIALOG( dialog.dialog ),
                                   GTK_RESPONSE_OK );

  gtk_widget_show_all( dialog.dialog );

  /* Process events until the window is done with */
  gtk_main();

  /* And then carry on with emulation again */
  fuse_emulation_unpause();
}

/* Callback used by the machine selection dialog */
static void
menu_machine_select_done( GtkWidget *widget GCC_UNUSED, gpointer user_data )
{
  int i;
  gtkui_select_info *ptr = user_data;

  for( i=0; i<machine_count; i++ ) {
    if( gtk_toggle_button_get_active( GTK_TOGGLE_BUTTON(ptr->buttons[i]) ) &&
        machine_current != machine_types[i]
      )
    {
      machine_select( machine_types[i]->machine );
    }
  }

  gtk_widget_destroy( ptr->dialog );
  gtk_main_quit();
}

MENU_CALLBACK( menu_machine_debugger )
{
  debugger_mode = DEBUGGER_MODE_HALTED;
  if( paused ) ui_debugger_activate();
}

/* Called on machine selection */
int
ui_widgets_reset( void )
{
  gtkui_pokefinder_clear();
  return 0;
}

MENU_CALLBACK( menu_help_keyboard )
{
  gtkui_picture( "keyboard.png", 0 );
}

MENU_CALLBACK( menu_help_about )
{
  gtk_show_about_dialog( GTK_WINDOW( gtkui_window ),
                         "program-name", "FuseX",
                         "comments", "ZX Spectrum emulator",
                         "copyright", FUSE_COPYRIGHT,
#ifdef FUSE_ICON_AVAILABLE
                         "logo-icon-name", FUSE_APP_ID,
#else
                         "logo-icon-name", NULL,
#endif
                         "version", VERSION,
                         "website", PACKAGE_URL,
                         NULL );
}

/* Generic `tidy-up' callback */
void
gtkui_destroy_widget_and_quit( GtkWidget *widget, gpointer data GCC_UNUSED )
{
  gtk_widget_destroy( widget );
  gtk_main_quit();
}

/* Functions to activate and deactivate certain menu items */

/* The state a menu item has been given, defaulting to active */
static int
menu_item_state( const char *name )
{
  gpointer state;

  if( !menu_item_states ) return 1;

  state = g_hash_table_lookup( menu_item_states, name );

  return state ? GPOINTER_TO_INT( state ) - 1 : 1;
}

/* A menu item can be used only if it is active itself and so is every
   submenu holding it. Submenus have no action of their own to disable
   in a menu model, so their state is applied to their contents. */
static int
menu_item_effective_state( const char *name )
{
  const char *dash;
  int state;

  state = menu_item_state( name );

  for( dash = strchr( name, '-' ); dash && state;
       dash = strchr( dash + 1, '-' ) ) {
    char *submenu = g_strndup( name, dash - name );
    state = menu_item_state( submenu );
    g_free( submenu );
  }

  return state;
}

/* Apply the state of this item, or of everything in this submenu, to the
   actions the menu is built from. Returns the number of items updated. */
static int
menu_update_actions( const char *name )
{
  gchar **actions, **action;
  size_t length = strlen( name );
  int updated = 0;

  actions = g_action_group_list_actions( G_ACTION_GROUP( gtkui_window ) );

  for( action = actions; *action; action++ ) {
    GAction *item;

    if( strncmp( *action, name, length ) ) continue;
    if( (*action)[length] && (*action)[length] != '-' ) continue;

    item = g_action_map_lookup_action( G_ACTION_MAP( gtkui_window ), *action );
    g_simple_action_set_enabled( G_SIMPLE_ACTION( item ),
                                 menu_item_effective_state( *action ) );
    updated++;
  }

  g_strfreev( actions );

  return updated;
}

int
ui_menu_item_set_active( const char *path, int active )
{
  char *name;
  int updated;

  /* Translate the UI independent path to the name of the item's action,
     the same way menu_data.pl does when it generates them */
  name = gtkui_action_name( path );

  if( !menu_item_states )
    menu_item_states = g_hash_table_new_full( g_str_hash, g_str_equal, g_free,
                                              NULL );

  /* Zero means unset, so the states are stored one greater */
  g_hash_table_insert( menu_item_states, g_strdup( name ),
                       GINT_TO_POINTER( active ? 2 : 1 ) );

  updated = menu_update_actions( name );
  g_free( name );

  if( !updated ) {
    ui_error( UI_ERROR_ERROR, "couldn't get menu item '%s' from menu_factory",
	      path );
    return 1;
  }

  return 0;
}

static void
confirm_joystick_done( GtkWidget *widget GCC_UNUSED, gpointer user_data )
{
  int i;
  gtkui_select_info *ptr = user_data;

  for( i = 0; i < JOYSTICK_CONN_COUNT; i++ ) {

    GtkToggleButton *button = GTK_TOGGLE_BUTTON( ptr->buttons[ i ] );

    if( gtk_toggle_button_get_active( button ) ) {
      ptr->joystick = i;
      break;
    }
  }

  gtk_widget_destroy( ptr->dialog );
  gtk_main_quit();
}

ui_confirm_joystick_t
ui_confirm_joystick( libspectrum_joystick libspectrum_type,
		     int inputs GCC_UNUSED )
{
  GtkWidget *content_area;
  gtkui_select_info dialog;
  char title[ 80 ];
  int i;
  GSList *group = NULL;

  if( !settings_current.joy_prompt ) return UI_CONFIRM_JOYSTICK_NONE;

  /* Some space to store the radio buttons in */
  dialog.buttons =
    malloc( JOYSTICK_CONN_COUNT * sizeof( *dialog.buttons ) );
  if( !dialog.buttons ) {
    ui_error( UI_ERROR_ERROR, "out of memory at %s:%d", __FILE__, __LINE__ );
    return UI_CONFIRM_JOYSTICK_NONE;
  }

  /* Stop emulation */
  fuse_emulation_pause();

  /* Create the necessary widgets */
  snprintf( title, sizeof( title ), "FuseX - Configure %s Joystick",
	    libspectrum_joystick_name( libspectrum_type ) );
  dialog.dialog = gtkstock_dialog_new( title, NULL );
  content_area = gtk_dialog_get_content_area( GTK_DIALOG( dialog.dialog ) );

  for( i = 0; i < JOYSTICK_CONN_COUNT; i++ ) {

    GtkWidget **button = &( dialog.buttons[ i ] );

    *button =
      gtk_radio_button_new_with_label( group, joystick_connection[ i ] );
    group = gtk_radio_button_get_group( GTK_RADIO_BUTTON( *button ) );

    gtk_toggle_button_set_active( GTK_TOGGLE_BUTTON( *button ), i == 0 );
    gtk_container_add( GTK_CONTAINER( content_area ), *button );
  }

  /* Create and add the actions buttons to the dialog box */
  gtkstock_create_ok_cancel( dialog.dialog, NULL,
                             G_CALLBACK( confirm_joystick_done ),
                             (gpointer) &dialog, DEFAULT_DESTROY,
                             DEFAULT_DESTROY );

  gtk_dialog_set_default_response( GTK_DIALOG( dialog.dialog ),
                                   GTK_RESPONSE_OK );

  gtk_widget_show_all( dialog.dialog );

  /* Process events until the window is done with */
  dialog.joystick = UI_CONFIRM_JOYSTICK_NONE;
  gtk_main();

  /* And then carry on with emulation again */
  fuse_emulation_unpause();

  return dialog.joystick;
}

/*
 * Font code
 */

int
gtkui_get_monospaced_font( PangoFontDescription **font )
{
  *font = pango_font_description_from_string( "Monospace 10" );
  if( !(*font) ) {
    ui_error( UI_ERROR_ERROR, "couldn't find a monospaced font" );
    return 1;
  }

  return 0;
}

void
gtkui_free_font( PangoFontDescription *font )
{
  pango_font_description_free( font );
}

void
gtkui_list_set_cursor( GtkTreeView *list, int row )
{
  GtkTreePath *path;

  if( row >= 0 ) {
    path = gtk_tree_path_new_from_indices( row, -1 );
    gtk_tree_view_set_cursor( list, path, NULL, FALSE );
    gtk_tree_path_free( path );
  }
}

int
gtkui_list_get_cursor( GtkTreeView *list )
{
  GtkTreePath *path;
  GtkTreeViewColumn *focus_column;
  int *indices;
  int row = -1;

  /* Get selected row */
  gtk_tree_view_get_cursor( list, &path, &focus_column );
  if( path ) {
    indices = gtk_tree_path_get_indices( path );
    if( indices ) row = indices[0];
    gtk_tree_path_free( path );
  }

  return row;
}

static gboolean
key_press( GtkTreeView *list, GdkEventKey *event, gpointer user_data )
{
  GtkAdjustment *adjustment = user_data;
  gdouble base, oldbase, base_limit;
  gdouble page_size, step_increment;
  int cursor_row;
  int num_rows;

  base = oldbase = gtk_adjustment_get_value( adjustment );
  page_size = gtk_adjustment_get_page_size( adjustment );
  step_increment = gtk_adjustment_get_step_increment( adjustment );
  num_rows = ( page_size + 1 ) / step_increment;

  /* Get selected row */
  cursor_row = gtkui_list_get_cursor( list );

  switch( event->keyval )
  {
  case GDK_KEY_Up:
    if( cursor_row == 0 )
      base -= step_increment;
    break;

  case GDK_KEY_Down:
    if( cursor_row == num_rows - 1 )
      base += step_increment;
    break;

  case GDK_KEY_Page_Up:
    base -= gtk_adjustment_get_page_increment( adjustment );
    break;

  case GDK_KEY_Page_Down:
    base += gtk_adjustment_get_page_increment( adjustment );
    break;

  case GDK_KEY_Home:
    cursor_row = 0;
    base = gtk_adjustment_get_lower( adjustment );
    break;

  case GDK_KEY_End:
    cursor_row = num_rows - 1;
    base = gtk_adjustment_get_upper( adjustment ) - page_size;
    break;

  default:
    return FALSE;
  }

  if( base < 0 ) {
    base = 0;
  } else {
    base_limit = gtk_adjustment_get_upper( adjustment ) - page_size;
    if( base > base_limit ) base = base_limit;
  }

  if( base != oldbase ) {
    gtk_adjustment_set_value( adjustment, base );

    /* Mark selected row */
    gtkui_list_set_cursor( list, cursor_row );
    return TRUE;
  }

  return FALSE;
}

static gboolean
wheel_scroll_event( GtkTreeView *list, GdkEvent *event, gpointer user_data )
{
  GtkAdjustment *adjustment = user_data;
  gdouble base, oldbase, base_limit;
  int cursor_row;

  base = oldbase = gtk_adjustment_get_value( adjustment );

  switch( event->scroll.direction )
  {
  case GDK_SCROLL_UP:
    base -= gtk_adjustment_get_page_increment( adjustment ) / 2;
    break;
  case GDK_SCROLL_DOWN:
    base += gtk_adjustment_get_page_increment( adjustment ) / 2;
    break;
  case GDK_SCROLL_SMOOTH:
    {
      static gdouble total_dy = 0;
      gdouble dx, dy, page_size;
      int delta;

      if( gdk_event_get_scroll_deltas( event, &dx, &dy ) ) {
        total_dy += dy;
        page_size = gtk_adjustment_get_page_size( adjustment );
        delta = total_dy * pow( page_size, 2.0 / 3.0 );

        /* Is movement significative? */
        if( delta ) {
          base += delta;
          total_dy = 0;
        }
      }
      break;
    }
  default:
    return FALSE;
  }

  if( base < 0 ) {
    base = 0;
  } else {
    base_limit = gtk_adjustment_get_upper( adjustment ) - 
                 gtk_adjustment_get_page_size( adjustment );
    if( base > base_limit ) base = base_limit;
  }

  if( base != oldbase ) {
    cursor_row = gtkui_list_get_cursor( list );
    gtk_adjustment_set_value( adjustment, base );
    gtkui_list_set_cursor( list, cursor_row );
  }

  return TRUE;
}

void
gtkui_scroll_connect( GtkTreeView *list, GtkAdjustment *adj )
{
  g_signal_connect( list, "key-press-event",
                    G_CALLBACK( key_press ), adj );
  g_signal_connect( list, "scroll-event",
                    G_CALLBACK( wheel_scroll_event ), adj );
}

void
gtkui_set_bars_visible( int visible )
{
  gtk_widget_set_visible( header_bar, visible );
  /* The status bar is only shown if the user has it enabled */
  gtkstatusbar_set_visibility( visible ? settings_current.statusbar : 0 );
}
