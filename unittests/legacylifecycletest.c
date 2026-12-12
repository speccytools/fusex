/* Private lifecycle checks, shared by library and canonical-source consumers.
   Each accepted attempt runs in a fresh process; no restart is assumed. */
#include "config.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "fuse.h"
#include "fuse-internal.h"
#include "fuse-legacy.h"
#include "event.h"
#include "debugger/debugger.h"
#include "debugger/debugger_internals.h"
#include "machine.h"
#include "memory.h"
#include "spectrum.h"
#include "snapshot.h"
#include "rzx.h"
#include "sound.h"
#include "z80/z80.h"
#include "settings.h"
#include "ui/ui.h"
#ifdef ENABLE_AUTOMATION
#include "automation/automation.h"
#endif

static libspectrum_error
preserved_error( libspectrum_error error, const char *format, va_list ap )
{
  (void)format;
  (void)ap;
  return error;
}

static void
check_closed( void )
{
  int status = 73;
  assert( fuse_run_frame() == FUSE_RUN_NOT_READY );
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_NOT_READY );
  assert( !machine_current && !machine_types && !machine_count );
  assert( !settings_current.rom_48_0 && !settings_current.sound_device );
  assert( libspectrum_error_function == preserved_error );
  assert( fuse_legacy_execute( &status ) == 1 && status == 73 );
  assert( fuse_legacy_prepare( 0, NULL ) == FUSE_INIT_CLOSED );
  fuse_shutdown();
  fuse_shutdown();
  assert( libspectrum_error_function == preserved_error );
#ifdef ENABLE_AUTOMATION
  assert( !automation_active() );
#endif
}

static void
check_invalid_arguments( void )
{
  char program[] = "lifecycle-test", extra[] = "not-a-terminator";
  char *missing[] = { program, NULL };
  char *unterminated[] = { program, extra };
  int status = 73;
  const char *previous_program = fuse_progname;

  fuse_shutdown();
  fuse_shutdown();
  assert( fuse_legacy_execute( &status ) == 1 && status == 73 );
  assert( fuse_legacy_prepare( -1, NULL ) == FUSE_INIT_INVALID_ARGUMENT );
  assert( fuse_legacy_prepare( 1, NULL ) == FUSE_INIT_INVALID_ARGUMENT );
  assert( fuse_legacy_prepare( 2, missing ) == FUSE_INIT_INVALID_ARGUMENT );
  assert( fuse_legacy_prepare( 1, unterminated ) == FUSE_INIT_INVALID_ARGUMENT );
  assert( fuse_legacy_prepare( 0, unterminated ) == FUSE_INIT_INVALID_ARGUMENT );
  assert( !machine_current && !settings_current.rom_48_0 );
  assert( libspectrum_error_function == preserved_error );
  assert( fuse_progname == previous_program );
  /* A valid help attempt below must still be accepted. */
}

static void
check_complete( const char *kind )
{
  char program[] = "lifecycle-test", autosave[] = "--autosave-settings";
  char help[] = "--help", version[] = "--version";
  char rom_option[] = "--rom-48", invalid[] = "invalid-lifecycle.rom";
  char *args[] = { program, autosave, help, NULL, NULL };
  int count = 3;
  fuse_init_result expected = FUSE_INIT_HELP;

  if( !strcmp( kind, "version" ) ) {
    args[2] = version;
    expected = FUSE_INIT_VERSION;
  } else if( !strcmp( kind, "both" ) ) {
    args[3] = version;
    count = 4;
    expected = FUSE_INIT_VERSION; /* Existing version-before-help policy. */
  } else if( !strcmp( kind, "failure" ) ) {
    FILE *file = fopen( invalid, "wb" );
    assert( file && fwrite( "bad", 1, 3, file ) == 3 );
    assert( !fclose( file ) );
    args[2] = rom_option;
    args[3] = invalid;
    count = 4;
    settings_default.rom_48_0 = invalid; /* Prevent installed fallback masking it. */
    expected = FUSE_INIT_FAILED;
  } else assert( !strcmp( kind, "help" ) );

  assert( fuse_legacy_prepare( count, args ) == expected );
  check_closed();
  if( expected == FUSE_INIT_FAILED ) assert( !remove( invalid ) );
}

static void
check_session( int argc, char **argv, int execute, int expected_status )
{
  int status = 73;
  const char *program;
  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  assert( machine_current && machine_types && machine_count );
  assert( settings_current.rom_48_0 && !settings_current.autosave_settings );
  assert( libspectrum_error_function == ui_libspectrum_error );
  program = fuse_progname;
  assert( fuse_legacy_prepare( 0, NULL ) == FUSE_INIT_BUSY );
  assert( fuse_progname == program && machine_current );
  assert( libspectrum_error_function == ui_libspectrum_error );
  assert( fuse_legacy_execute( NULL ) == 1 ); /* Does not consume READY. */

  if( execute ) {
#ifdef ENABLE_AUTOMATION
    assert( automation_active() );
    assert( !fuse_legacy_execute( &status ) && status == expected_status );
    /* Completion retains resources until shutdown, but cannot run twice. */
    assert( machine_current && settings_current.rom_48_0 );
    assert( libspectrum_error_function == ui_libspectrum_error );
    status = 73;
    assert( fuse_legacy_execute( &status ) == 1 && status == 73 );
    assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_BUSY );
#else
    (void)expected_status;
    assert( 0 ); /* Unbounded execution is deliberately not a test mode. */
#endif
  }
  fuse_shutdown();
  check_closed();
}

/* Exercise callbacks on the actual CPU/event path, not a second scheduler. */
static int frame_callback_action, frame_callback_fired;
static libspectrum_snap *budget_snapshot;

static void
frame_callback( libspectrum_dword when, int type, void *data )
{
  int status = 73;
  (void)when; (void)type; (void)data;
  frame_callback_fired++;
  assert( fuse_run_frame() == FUSE_RUN_BUSY );
  assert( fuse_run_tstates( 0 ) == FUSE_RUN_BUSY );
  assert( fuse_host_set_paused( 1 ) == FUSE_HOST_OPERATION_BUSY );
  assert( fuse_legacy_execute( &status ) == 1 && status == 73 );
  assert( fuse_legacy_prepare( 0, NULL ) == FUSE_INIT_BUSY );
  fuse_shutdown(); /* Active dispatch must retain the session. */
  assert( machine_current );
  if( frame_callback_action == 1 ) assert( !machine_reset( 0 ) );
  if( frame_callback_action == 2 ) assert( !fuse_emulation_pause() );
  if( frame_callback_action == 3 ) debugger_exit_emulator( NULL );
  if( frame_callback_action == 4 ) assert( !machine_select_id( "48" ) );
  if( frame_callback_action == 5 ) assert( !snapshot_copy_from( budget_snapshot ) );
  if( frame_callback_action == 6 )
    debugger_command_evaluate( "set ula:tstates 12345" );
  if( frame_callback_action == 7 ) {
    assert( !machine_select_id( "48" ) );
    debugger_exit_emulator( NULL );
  }
}

static void
check_frame_contract( int argc, char **argv, int shutdown_only )
{
  int type, status = 73;
  libspectrum_dword paused_tstates;
  libspectrum_word paused_pc;
  assert( fuse_run_frame() == FUSE_RUN_NOT_READY );
  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  /* No automation: this bounded fixture also runs in the plain build. */
#ifdef ENABLE_AUTOMATION
  assert( !automation_active() );
#endif
  type = event_register( frame_callback, "frame-contract" );
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( spectrum_frame_dispatch_complete );
  assert( spectrum_get_frame_count() == 1 );
  if( shutdown_only ) {
    fuse_shutdown();
    check_closed();
    return;
  }

  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( spectrum_get_frame_count() == 2 );
  assert( !fuse_emulation_pause() && !fuse_emulation_pause() );
  paused_tstates = tstates; paused_pc = z80.pc.w;
  assert( spectrum_frame_dispatch_complete );
  assert( fuse_run_frame() == FUSE_RUN_PAUSED );
  assert( !fuse_emulation_unpause() );
  assert( fuse_run_frame() == FUSE_RUN_PAUSED );
  assert( tstates == paused_tstates && z80.pc.w == paused_pc );
  assert( spectrum_frame_dispatch_complete );
  /* Commands remain possible while paused, without executing CPU time. */
  assert( !machine_reset( 0 ) );
  assert( fuse_run_frame() == FUSE_RUN_PAUSED );
  assert( tstates == paused_tstates );
  assert( spectrum_frame_dispatch_complete );
  assert( !fuse_emulation_unpause() );

  /* Reset after frame dispatch in the same due-event drain. The debugger
     frame count returns to zero, but this turn must still complete. */
  frame_callback_action = 1;
  event_add( machine_current->timings.tstates_per_frame, type );
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( frame_callback_fired == 1 && !spectrum_get_frame_count() );
  assert( !machine_reset( 0 ) ); /* Reset between turns is ordinary too. */
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );

  /* A new turn clears the previous completion flag. A pause before the next
     frame returns early with it still clear; resume finishes that frame. */
  frame_callback_action = 2;
  assert( spectrum_frame_dispatch_complete );
  event_add( tstates + 1, type );
  assert( fuse_run_frame() == FUSE_RUN_PAUSED );
  assert( frame_callback_fired == 2 );
  assert( !spectrum_frame_dispatch_complete );
  assert( !fuse_emulation_unpause() );
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( spectrum_frame_dispatch_complete );

  /* Z80 HALT is not a host pause; interrupt delivery remains in frame dispatch. */
  writebyte_internal( 0x8000, 0x76 );
  z80.pc.w = 0x8000; z80.iff1 = z80.iff2 = 0;
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( z80.halted );
  z80.iff1 = z80.iff2 = 1; z80.im = 1;
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( !z80.halted );

  /* Queue replacement before the next frame must not strand a frame turn. */
  frame_callback_action = 4;
  event_add( tstates + 1, type );
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  assert( frame_callback_fired == 3 );

  /* Debugger exit in the same dispatch as frame completion must win. */
  frame_callback_action = 3;
  event_add( machine_current->timings.tstates_per_frame, type );
  assert( fuse_run_frame() == FUSE_RUN_EXITING );
  assert( frame_callback_fired == 4 );
  paused_tstates = tstates;
  assert( !fuse_emulation_pause() );
  assert( fuse_run_frame() == FUSE_RUN_EXITING );
  assert( tstates == paused_tstates ); /* Exit wins over pause. */
  assert( !fuse_emulation_unpause() );
  assert( !fuse_legacy_execute( &status ) && !status );
  assert( fuse_run_frame() == FUSE_RUN_NOT_READY );
  fuse_shutdown();
  check_closed();
}

extern int null_ui_debugger_activate_calls;

static void
check_host_pause( int argc, char **argv )
{
  const fuse_host_operation_result ok = FUSE_HOST_OPERATION_OK;
  int audio;
  libspectrum_dword before;

  assert( fuse_host_set_paused( 1 ) == FUSE_HOST_OPERATION_NOT_READY );
  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  audio = settings_current.sound;
  assert( !!sound_enabled == audio );
  assert( fuse_host_set_paused( -1 ) == FUSE_HOST_OPERATION_INVALID_ARGUMENT );
  assert( fuse_host_set_paused( 0 ) == ok && !fuse_emulation_paused );

  assert( !fuse_emulation_pause() );
  assert( fuse_host_set_paused( 0 ) == ok && fuse_emulation_paused == 1 );
  assert( fuse_host_set_paused( 1 ) == ok && fuse_emulation_paused == 2 );
  assert( fuse_host_set_paused( 1 ) == ok && fuse_emulation_paused == 2 );
  assert( fuse_host_set_paused( 0 ) == ok && fuse_emulation_paused == 1 );
  assert( fuse_run_frame() == FUSE_RUN_PAUSED && !sound_enabled );
  assert( !fuse_emulation_unpause() && !!sound_enabled == audio );

  settings_current.competition_mode = 0;
  assert( !rzx_start_recording( "host-pause.rzx", 0 ) && rzx_recording );
  assert( fuse_host_set_paused( 1 ) == ok && rzx_recording && !sound_enabled );
  before = tstates;
  assert( fuse_run_frame() == FUSE_RUN_PAUSED && tstates == before );
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_PAUSED && tstates == before );
  assert( fuse_host_set_paused( 0 ) == ok && !!sound_enabled == audio );
  assert( !rzx_stop_recording() && !remove( "host-pause.rzx" ) );

  settings_current.competition_mode = 1;
  assert( !rzx_start_recording( "host-pause.rzx", 0 ) && rzx_recording );
  assert( fuse_host_set_paused( 1 ) == ok && !rzx_recording && !sound_enabled );
  assert( !remove( "host-pause.rzx" ) );
  assert( fuse_host_set_paused( 0 ) == ok && !!sound_enabled == audio );
  assert( !rzx_start_recording( "missing-directory/host-pause.rzx", 0 ) );
  assert( fuse_host_set_paused( 1 ) == FUSE_HOST_OPERATION_MEDIA_ERROR );
  assert( !rzx_recording && !sound_enabled );
  assert( fuse_host_set_paused( 1 ) == ok && fuse_emulation_paused == 1 );
  assert( fuse_run_frame() == FUSE_RUN_PAUSED );
  assert( fuse_host_set_paused( 0 ) == ok && !!sound_enabled == audio );
  assert( fuse_host_set_paused( 0 ) == ok && !fuse_emulation_paused );
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
  fuse_shutdown();
  assert( fuse_host_set_paused( 0 ) == FUSE_HOST_OPERATION_NOT_READY );
  check_closed();
}

static void
check_debugger_stop( int argc, char **argv )
{
  fuse_debugger_views *views;
  processor registers;
  libspectrum_dword before;
  int status = -1;

  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  /* INC A; JP 8000h. Continue must execute INC A exactly once, and the
     permanent breakpoint must still catch the return to the same PC. */
  writebyte_internal( 0x8000, 0x3c );
  writebyte_internal( 0x8001, 0xc3 );
  writebyte_internal( 0x8002, 0x00 );
  writebyte_internal( 0x8003, 0x80 );
  z80.pc.w = 0x8000; z80.af.b.h = 0x42; z80.iff1 = z80.iff2 = 0;
  assert( !debugger_breakpoint_add_address( DEBUGGER_BREAKPOINT_TYPE_EXECUTE,
           memory_source_any, 0, 0x8000, 0, DEBUGGER_BREAKPOINT_LIFE_PERMANENT, NULL ) );
  before = tstates;
  assert( fuse_run_frame() == FUSE_RUN_DEBUGGER_STOPPED );
  assert( tstates == before && z80.af.b.h == 0x42 );
  assert( fuse_host_debugger_copy_registers( &registers ) == FUSE_HOST_OPERATION_OK );
  assert( registers.pc.w == 0x8000 && registers.af.b.h == 0x42 );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( fuse_run_frame() == FUSE_RUN_DEBUGGER_STOPPED );
  assert( tstates == before && z80.af.b.h == 0x42 );
  assert( fuse_legacy_execute( &status ) && status == -1 );
  assert( fuse_host_debugger_continue() == FUSE_HOST_OPERATION_OK );
  assert( tstates == before && z80.af.b.h == 0x42 );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( tstates == before + 14 && z80.pc.w == 0x8000 && z80.af.b.h == 0x43 );
  assert( registers.af.b.h == 0x42 && !null_ui_debugger_activate_calls );
  assert( fuse_host_debugger_command( "break 0x8001 if 1", NULL ) ==
          FUSE_HOST_OPERATION_OK );
  assert( fuse_host_debugger_copy_views( &views ) == FUSE_HOST_OPERATION_OK );
  assert( views->breakpoint_count == 2 && views->page_count &&
          views->event_count );
  before = tstates;
  assert( fuse_host_debugger_command( "exit 7", NULL ) ==
          FUSE_HOST_OPERATION_OK );
  assert( debugger_get_exit_code() == 7 );
  assert( fuse_run_frame() == FUSE_RUN_EXITING );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_EXITING );
  assert( tstates == before && z80.pc.w == 0x8000 &&
          !null_ui_debugger_activate_calls );
  fuse_shutdown();
  assert( views->breakpoints[1].condition || views->breakpoints[0].condition );
  assert( *views->pages[0].source && *views->events[0].name );
  fuse_debugger_views_free( views );
  assert( fuse_host_debugger_continue() == FUSE_HOST_OPERATION_NOT_READY );
  check_closed();
}

static void
check_debugger_step( int argc, char **argv, int frame_edge )
{
  processor registers;
  int status = -1;
  libspectrum_dword before;

  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  assert( fuse_host_debugger_step() == FUSE_HOST_OPERATION_NOT_READY );
  z80.pc.w = 0x8000;
  z80.sp.w = 0x9000;
  z80.af.b.h = 0x42;
  z80.iff1 = z80.iff2 = 0;
  z80.im = 1;
  writebyte_internal( 0x8000, frame_edge ? 0xfb : 0x3c ); /* EI or INC A */
  writebyte_internal( 0x8001, frame_edge ? 0x00 : 0x76 ); /* NOP or HALT */
  if( frame_edge ) tstates = machine_current->timings.tstates_per_frame - 4;
  assert( !debugger_breakpoint_add_address( DEBUGGER_BREAKPOINT_TYPE_EXECUTE,
           memory_source_any, 0, 0x8000, 0, DEBUGGER_BREAKPOINT_LIFE_ONESHOT, NULL ) );
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_DEBUGGER_STOPPED );
  before = tstates;
  assert( fuse_host_debugger_step() == FUSE_HOST_OPERATION_OK );
  assert( z80.pc.w == 0x8000 && tstates == before );
  assert( fuse_legacy_execute( &status ) && status == -1 );

  if( frame_edge ) {
    /* EI ends the frame, but the interrupt waits until after the NOP. */
    assert( fuse_run_frame() == FUSE_RUN_COMPLETED );
    assert( spectrum_get_frame_count() == 1 );
    assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
    assert( z80.pc.w == 0x8001 && z80.iff1 && z80.sp.w == 0x9000 );
    assert( fuse_host_debugger_step() == FUSE_HOST_OPERATION_OK );
    assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
    assert( z80.pc.w == 0x0038 && !z80.iff1 && z80.sp.w == 0x8ffe );
    assert( readbyte_internal( 0x8ffe ) == 0x02 && readbyte_internal( 0x8fff ) == 0x80 );
  } else {
    /* The budget ends after INC A, before the next pre-opcode check. */
    assert( fuse_run_tstates( 1 ) == FUSE_RUN_COMPLETED );
    assert( tstates == before + 4 && z80.af.b.h == 0x43 );
    assert( fuse_run_frame() == FUSE_RUN_DEBUGGER_STOPPED );
    assert( fuse_host_debugger_copy_registers( &registers ) == FUSE_HOST_OPERATION_OK );
    assert( registers.pc.w == 0x8001 && !registers.halted );
    assert( fuse_host_debugger_step() == FUSE_HOST_OPERATION_OK );
    assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
    assert( z80.pc.w == 0x8001 && z80.halted && tstates == before + 8 );
    assert( fuse_host_debugger_step() == FUSE_HOST_OPERATION_OK );
    assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
    assert( z80.pc.w == 0x8001 && z80.halted && tstates == before + 12 );
  }
  assert( !null_ui_debugger_activate_calls );
  fuse_shutdown();
  check_closed();
}

static void
check_debugger_other_stops( int argc, char **argv )
{
  libspectrum_dword before;
  processor registers;
  int event_code, address;
  char instruction[40];
  size_t length;

  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  writebyte_internal( 0x8000, 0xd3 ); /* OUT (ff),A */
  writebyte_internal( 0x8001, 0xff );
  writebyte_internal( 0x8002, 0x00 );
  writebyte_internal( 0x8003, 0x00 );
  z80.pc.w = 0x8000;
  z80.iff1 = z80.iff2 = 0;
  before = tstates;
  assert( fuse_host_debugger_break() == FUSE_HOST_OPERATION_OK );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( tstates == before && z80.pc.w == 0x8000 );
  assert( fuse_host_debugger_command( "disassemble 0x8123", &address ) ==
          FUSE_HOST_OPERATION_OK );
  assert( address == 0x8123 );
  assert( fuse_host_debugger_disassemble( 0x8002, instruction,
                                          sizeof( instruction ),
                                          &length ) == FUSE_HOST_OPERATION_OK );
  assert( length == 1 && !strcmp( instruction, "NOP" ) );
  assert( fuse_host_debugger_command( "break port write", &address ) ==
          FUSE_HOST_OPERATION_INVALID_ARGUMENT );
  assert( address == -1 && fuse_run_frame() == FUSE_RUN_DEBUGGER_STOPPED );
  assert( !debugger_breakpoint_add_port( DEBUGGER_BREAKPOINT_TYPE_PORT_WRITE,
                                         0xff, 0xff, 0,
                                         DEBUGGER_BREAKPOINT_LIFE_ONESHOT,
                                         NULL ) );
  assert( fuse_host_debugger_continue() == FUSE_HOST_OPERATION_OK );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( fuse_host_debugger_copy_registers( &registers ) ==
          FUSE_HOST_OPERATION_OK );
  assert( registers.pc.w == 0x8002 );
  assert( !debugger_breakpoint_add_time( DEBUGGER_BREAKPOINT_TYPE_TIME,
                                         tstates + 4, 0,
                                         DEBUGGER_BREAKPOINT_LIFE_ONESHOT,
                                         NULL ) );
  assert( fuse_host_debugger_continue() == FUSE_HOST_OPERATION_OK );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( z80.pc.w == 0x8003 );
  event_code = debugger_event_register( "test", "stop" );
  assert( !debugger_breakpoint_add_event( DEBUGGER_BREAKPOINT_TYPE_EVENT,
                                          "test", "stop", 0,
                                          DEBUGGER_BREAKPOINT_LIFE_ONESHOT,
                                          NULL ) );
  assert( fuse_host_debugger_continue() == FUSE_HOST_OPERATION_OK );
  debugger_event( event_code );
  before = tstates;
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( tstates == before && z80.pc.w == 0x8003 &&
          !null_ui_debugger_activate_calls );
  assert( fuse_host_debugger_command( "step",
                                      NULL ) == FUSE_HOST_OPERATION_OK );
  assert( tstates == before && z80.pc.w == 0x8003 );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_DEBUGGER_STOPPED &&
          z80.pc.w == 0x8004 );
  fuse_shutdown();
  check_closed();
}

static void
check_breakpoint_action_removal( int argc, char **argv )
{
  int event_code;
  fuse_debugger_views *views;

  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  z80.pc.w = 0x8000;
  writebyte_internal( 0x8000, 0 );
  assert( !debugger_breakpoint_add_address( DEBUGGER_BREAKPOINT_TYPE_EXECUTE,
                                            memory_source_any, 0, 0x8000, 0,
                                            DEBUGGER_BREAKPOINT_LIFE_ONESHOT,
                                            NULL ) );
  assert( !debugger_breakpoint_add_address( DEBUGGER_BREAKPOINT_TYPE_EXECUTE,
                                            memory_source_any, 0, 0x8000, 0,
                                            DEBUGGER_BREAKPOINT_LIFE_PERMANENT,
                                            NULL ) );
  assert( !debugger_breakpoint_add_address( DEBUGGER_BREAKPOINT_TYPE_EXECUTE,
                                            memory_source_any, 0, 0x8000, 0,
                                            DEBUGGER_BREAKPOINT_LIFE_ONESHOT,
                                            NULL ) );
  assert( !debugger_breakpoint_set_commands( 1, "delete 1\ndelete 2" ) );
  assert( !debugger_breakpoint_set_commands( 2, "set 0x9000 2" ) );
  assert( !debugger_breakpoint_set_commands( 3, "set 0x9000 3\ncontinue" ) );
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_COMPLETED );
  assert( z80.pc.w == 0x8001 && readbyte_internal( 0x9000 ) == 3 );
  assert( !debugger_breakpoints );

  event_code = debugger_event_register( "test", "action-removal" );
  assert( !debugger_breakpoint_add_event( DEBUGGER_BREAKPOINT_TYPE_EVENT,
                                          "test", "action-removal", 0,
                                          DEBUGGER_BREAKPOINT_LIFE_ONESHOT,
                                          NULL ) );
  assert( !debugger_breakpoint_add_event( DEBUGGER_BREAKPOINT_TYPE_EVENT,
                                          "test", "action-removal", 0,
                                          DEBUGGER_BREAKPOINT_LIFE_PERMANENT,
                                          NULL ) );
  assert( !debugger_breakpoint_set_commands( 4, "delete\nbreak 0x8001" ) );
  assert( !debugger_breakpoint_set_commands( 5, "set 0x9000 5" ) );
  debugger_event( event_code );
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_DEBUGGER_STOPPED );
  assert( readbyte_internal( 0x9000 ) == 3 );
  assert( fuse_host_debugger_copy_views( &views ) == FUSE_HOST_OPERATION_OK );
  assert( views->breakpoint_count == 1 && views->breakpoints[0].id == 1 );
  assert( views->breakpoints[0].type == DEBUGGER_BREAKPOINT_TYPE_EXECUTE );
  assert( views->breakpoints[0].value.address.offset == 0x8001 );
  fuse_debugger_views_free( views );
  fuse_shutdown();
  check_closed();
}

static void
check_budget_contract( int argc, char **argv )
{
  int type, i;
  unsigned long before, frames, length, elapsed;
  assert( fuse_run_tstates( 0 ) == FUSE_RUN_NOT_READY );
  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
#ifdef ENABLE_AUTOMATION
  assert( !automation_active() );
#endif
  type = event_register( frame_callback, "budget-contract" );
  assert( fuse_run_tstates( 0 ) == FUSE_RUN_INVALID_ARGUMENT );
  assert( fuse_run_tstates( 0x80000000UL ) == FUSE_RUN_INVALID_ARGUMENT );
  before = tstates;
  for( i = 0; i < 32; i++ ) writebyte_internal( 0x8000 + i, 0 );
  z80.pc.w = 0x8000; z80.iff1 = z80.iff2 = 0;
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_COMPLETED );
  assert( tstates - before == 4 && z80.pc.w == 0x8001 );
  assert( !spectrum_get_frame_count() );
  before = tstates;
  assert( fuse_run_tstates( 7 ) == FUSE_RUN_COMPLETED );
  assert( tstates - before == 8 && z80.pc.w == 0x8003 );

  assert( !fuse_emulation_pause() && !fuse_emulation_pause() );
  before = tstates;
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_PAUSED );
  assert( !fuse_emulation_unpause() );
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_PAUSED );
  assert( tstates == before );
  assert( !fuse_emulation_unpause() );

  /* HALT still consumes time, and a budget spans ordinary frame rebasing. */
  writebyte_internal( 0x8000, 0x76 ); z80.pc.w = 0x8000;
  before = tstates; frames = spectrum_get_frame_count();
  length = machine_current->timings.tstates_per_frame;
  assert( fuse_run_tstates( 2 * length + 29 ) == FUSE_RUN_COMPLETED );
  elapsed = ( spectrum_get_frame_count() - frames ) * length + tstates - before;
  assert( z80.halted && elapsed >= 2 * length + 29 && elapsed < 2 * length + 33 );
  budget_snapshot = libspectrum_snap_alloc();
  assert( budget_snapshot && !snapshot_copy_to( budget_snapshot ) );

  /* Ordinary reset does not remove/cancel the outstanding budget. */
  frame_callback_action = 1; before = tstates;
  event_add( tstates + 1, type );
  assert( fuse_run_tstates( 100 ) == FUSE_RUN_COMPLETED );
  assert( frame_callback_fired == 1 && tstates - before >= 100 );
  /* Also reset after a frame callback while this budget still has work left. */
  event_add( length, type );
  assert( fuse_run_tstates( length - tstates + 100 ) == FUSE_RUN_COMPLETED );
  assert( frame_callback_fired == 2 && !spectrum_get_frame_count() );
  assert( tstates >= 100 && tstates < 200 );

  frame_callback_action = 2; before = tstates;
  event_add( tstates + 1, type );
  assert( fuse_run_tstates( 1000 ) == FUSE_RUN_PAUSED );
  assert( frame_callback_fired == 3 && tstates - before < 1000 );
  assert( !fuse_emulation_unpause() );

  /* Replaced queues/clocks end this turn, not a fresh budget on the new state. */
  frame_callback_action = 4;
  event_add( tstates + 1, type );
  assert( fuse_run_tstates( 1000 ) == FUSE_RUN_INTERRUPTED );
  assert( frame_callback_fired == 4 );
  assert( fuse_run_tstates( 8 ) == FUSE_RUN_COMPLETED );
  frame_callback_action = 5;
  event_add( tstates + 1, type );
  assert( fuse_run_tstates( 1000 ) == FUSE_RUN_INTERRUPTED );
  assert( frame_callback_fired == 5 );
  assert( fuse_run_tstates( 8 ) == FUSE_RUN_COMPLETED );
  assert( !snapshot_copy_from( budget_snapshot ) ); /* Between calls is normal. */
  assert( fuse_run_tstates( 8 ) == FUSE_RUN_COMPLETED );
  frame_callback_action = 6;
  event_add( tstates + 1, type );
  assert( fuse_run_tstates( 1000 ) == FUSE_RUN_INTERRUPTED );
  assert( frame_callback_fired == 6 && tstates == 12345 );
  assert( fuse_run_tstates( 8 ) == FUSE_RUN_COMPLETED );
  assert( tstates == 12353 );
  /* A breakpoint command can replace the clock inside the CPU batch and
     continue without opening a debugger UI. Do not execute one extra opcode. */
  z80.pc.w = 0x8000;
  assert( !debugger_breakpoint_add_address( DEBUGGER_BREAKPOINT_TYPE_EXECUTE,
           memory_source_any, 0, 0x8000, 0, DEBUGGER_BREAKPOINT_LIFE_PERMANENT, NULL ) );
  assert( !debugger_breakpoint_set_commands( 1,
           "set ula:tstates 23456\ncontinue" ) );
  assert( !debugger_run() );
  assert( fuse_run_tstates( 1000 ) == FUSE_RUN_INTERRUPTED );
  assert( tstates == 23456 && z80.pc.w == 0x8000 );
  assert( !debugger_breakpoint_remove_all() );
  assert( fuse_run_tstates( 8 ) == FUSE_RUN_COMPLETED );
  /* Rejection does not consume READY or change the machine clock. */
  before = tstates; tstates = 0x80000000UL;
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_INVALID_ARGUMENT );
  assert( tstates == 0x80000000UL ); tstates = before;
  assert( fuse_run_frame() == FUSE_RUN_COMPLETED );

  frame_callback_action = 7;
  event_add( tstates + 1, type );
  assert( fuse_run_tstates( 1000 ) == FUSE_RUN_EXITING );
  assert( frame_callback_fired == 7 );
  before = tstates;
  assert( fuse_run_tstates( 1 ) == FUSE_RUN_EXITING );
  assert( tstates == before );
  assert( !libspectrum_snap_free( budget_snapshot ) ); budget_snapshot = NULL;
  fuse_shutdown();
  check_closed();
}

/* A portable generated recording exercises both RZX's long-frame sentinel and
   a snapshot/clock replacement between input blocks, without archive fixtures. */
static void
make_budget_rzx( char *rom, const char *filename )
{
  char program[] = "budget-rzx-fixture", model[] = "--machine", machine[] = "48";
  char rom_option[] = "--rom-48", no_save[] = "--no-autosave-settings";
  char no_sound[] = "--no-sound";
  char *args[] = { program, model, machine, rom_option, rom, no_save, no_sound, NULL };
  libspectrum_rzx *recording;
  libspectrum_byte *buffer = NULL;
  size_t length = 0;
  FILE *file;
  int block;
  assert( fuse_legacy_prepare( 7, args ) == FUSE_INIT_READY );
  memset( RAM, 0, sizeof( RAM ) );
  writebyte_internal( 0x8000, 0x76 ); z80.pc.w = 0x8000;
  z80.iff1 = z80.iff2 = 0;
  recording = libspectrum_rzx_alloc();
  assert( recording );
  for( block = 0; block < 2; block++ ) {
    libspectrum_snap *snap = libspectrum_snap_alloc();
    assert( snap && !snapshot_copy_to( snap ) );
    libspectrum_snap_set_tstates( snap, block ? 123 : 0 );
    assert( !libspectrum_rzx_add_snap( recording, snap, 0 ) );
    libspectrum_rzx_start_input( recording, block ? 123 : 0 );
    assert( !libspectrum_rzx_store_frame( recording, block ? 13 : 21000, 0, NULL ) );
    assert( !libspectrum_rzx_store_frame( recording, 23, 0, NULL ) );
  }
  assert( !libspectrum_rzx_write( &buffer, &length, recording,
                                 LIBSPECTRUM_ID_SNAPSHOT_SZX, NULL, 0, NULL ) );
  file = fopen( filename, "wb" );
  assert( file && fwrite( buffer, 1, length, file ) == length && !fclose( file ) );
  libspectrum_free( buffer );
  assert( !libspectrum_rzx_free( recording ) );
  fuse_shutdown();
  check_closed();
}

static void
check_budget_run( int argc, char **argv, const char *kind )
{
#ifdef ENABLE_AUTOMATION
  static const unsigned long slices[] = { 1, 97, 997, 17500, 70013, 210001 };
  int status = 73, turns = 0, interruptions = 0;
  int prefix = !strcmp( kind, "budgets-prefix" );
  fuse_run_result result;
  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  assert( automation_active() );
  do {
    unsigned long slice = !strcmp( kind, "budgets-wide" ) ? 210001 :
                          !strcmp( kind, "budgets-tiny" ) ? 1 :
                          !strcmp( kind, "budgets-mixed" ) ? slices[turns % 6] : 997;
    result = fuse_run_tstates( slice );
    if( result == FUSE_RUN_INTERRUPTED ) interruptions++;
    turns++;
  } while( ( result == FUSE_RUN_COMPLETED ||
             result == FUSE_RUN_INTERRUPTED ) && ( !prefix || turns < 7 ) );
  assert( result == FUSE_RUN_EXITING ||
          ( prefix && turns == 7 && result == FUSE_RUN_COMPLETED ) );
  if( !strcmp( kind, "budgets-rzx" ) ) assert( interruptions > 0 );
  assert( !fuse_legacy_execute( &status ) );
  assert( status == ( !strcmp( kind, "budgets-failure" ) ? 2 : 0 ) );
  fuse_shutdown();
  check_closed();
#else
  (void)argc; (void)argv; (void)kind;
  assert( 0 );
#endif
}

static void
check_frame_run( int argc, char **argv, int expected_status, int prefix_only )
{
#ifdef ENABLE_AUTOMATION
  int status = 73, turns = 0;
  fuse_run_result result;
  assert( fuse_legacy_prepare( argc, argv ) == FUSE_INIT_READY );
  assert( automation_active() );
  do {
    result = fuse_run_frame();
    turns++;
  } while( result == FUSE_RUN_COMPLETED &&
           ( !prefix_only || turns < 7 ) );
  assert( result == FUSE_RUN_EXITING ||
          ( prefix_only && turns == 7 && result == FUSE_RUN_COMPLETED ) );
  /* Only the compatibility runner finalizes application automation output. */
  assert( !fuse_legacy_execute( &status ) && status == expected_status );
  fuse_shutdown();
  check_closed();
#else
  (void)argc; (void)argv; (void)expected_status; (void)prefix_only;
  assert( 0 );
#endif
}

static void
check_preferences( const char *kind, char *rom )
{
  char program[] = "preference-test", machine[] = "--machine", model[] = "48";
  char rom_option[] = "--rom-48", autosave[] = "--autosave-settings";
  char no_save[] = "--no-autosave-settings", no_sound[] = "--no-sound";
  char frequency[] = "--sound-freq", original[] = "12345", changed[] = "23456";
  char *args[] = { program, machine, model, rom_option, rom, autosave,
                  frequency, original, no_sound, NULL };

  if( !strcmp( kind, "core-preferences" ) ||
      !strcmp( kind, "core-executed-preferences" ) ) {
    assert( fuse_legacy_prepare( 9, args ) == FUSE_INIT_READY );
    /* The user's setting is retained; it does not grant the core permission
       to persist settings. Mutate a value so an unwanted rewrite is observable. */
    assert( settings_current.autosave_settings );
    assert( settings_current.sound_freq == 12345 );
    settings_current.sound_freq = 23456;
    if( !strcmp( kind, "core-executed-preferences" ) ) {
      int status = 73;
      fuse_exiting = 1;
      assert( !fuse_legacy_execute( &status ) && status == 0 );
    }
    fuse_shutdown();
  } else {
    if( !strcmp( kind, "app-no-preferences" ) ) {
      args[5] = no_save;
      args[7] = changed;
    } else assert( !strcmp( kind, "app-preferences" ) );
    /* Exercise the actual compatibility wrapper without unbounded execution.
       The existing exit flag represents an exit requested during startup. */
    fuse_exiting = 1;
    assert( !fuse_legacy_main( 9, args ) );
  }
  check_closed();
}

int
legacy_lifecycle_test( int argc, char **argv )
{
  assert( argc >= 2 );
  libspectrum_error_function = preserved_error;
  if( !strcmp( argv[1], "budget-rzx-fixture" ) ) {
    assert( argc == 4 );
    make_budget_rzx( argv[2], argv[3] );
  } else if( !strcmp( argv[1], "budget-contract" ) ) {
    check_budget_contract( argc - 1, argv + 1 );
  } else if( !strcmp( argv[1], "debugger-stop" ) ) {
    check_debugger_stop( argc - 1, argv + 1 );
  } else if( !strcmp( argv[1], "debugger-other-stops" ) ) {
    check_debugger_other_stops( argc - 1, argv + 1 );
  } else if( !strcmp( argv[1], "breakpoint-action-removal" ) ) {
    check_breakpoint_action_removal( argc - 1, argv + 1 );
  } else if( !strcmp( argv[1], "debugger-step" ) ||
             !strcmp( argv[1], "debugger-step-frame" ) ) {
    check_debugger_step( argc - 1, argv + 1, !strcmp( argv[1], "debugger-step-frame" ) );
  } else if( !strncmp( argv[1], "budgets", 7 ) ) {
    check_budget_run( argc - 1, argv + 1, argv[1] );
  } else if( !strcmp( argv[1], "host-pause" ) ) {
    check_host_pause( argc - 1, argv + 1 );
  } else if( !strcmp( argv[1], "frame-contract" ) ||
      !strcmp( argv[1], "frame-shutdown" ) ) {
    check_frame_contract( argc - 1, argv + 1,
                          !strcmp( argv[1], "frame-shutdown" ) );
  } else if( !strcmp( argv[1], "frames" ) ||
             !strcmp( argv[1], "frames-failure" ) ||
             !strcmp( argv[1], "frames-prefix" ) ) {
    check_frame_run( argc - 1, argv + 1,
                     !strcmp( argv[1], "frames-failure" ) ? 2 : 0,
                     !strcmp( argv[1], "frames-prefix" ) );
  } else if( !strcmp( argv[1], "core-preferences" ) ||
      !strcmp( argv[1], "core-executed-preferences" ) ||
      !strcmp( argv[1], "app-preferences" ) ||
      !strcmp( argv[1], "app-no-preferences" ) ) {
    assert( argc == 3 );
    check_preferences( argv[1], argv[2] );
  } else if( !strcmp( argv[1], "arguments" ) ) {
    check_invalid_arguments();
    check_complete( "help" );
  } else if( !strcmp( argv[1], "zero" ) ) {
    assert( argc == 3 );
    settings_default.rom_48_0 = argv[2];
    settings_default.autosave_settings = 0;
    assert( fuse_legacy_prepare( 0, NULL ) == FUSE_INIT_READY );
    assert( machine_current );
    fuse_shutdown();
    check_closed();
  } else if( !strcmp( argv[1], "prepare" ) || !strcmp( argv[1], "run" ) ||
             !strcmp( argv[1], "run-failure" ) ) {
    check_session( argc - 1, argv + 1, strcmp( argv[1], "prepare" ) != 0,
                   !strcmp( argv[1], "run-failure" ) ? 2 : 0 );
  } else {
    check_complete( argv[1] );
  }
  return 0;
}
