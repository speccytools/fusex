#pragma once
#include <stdbool.h>
#include <stdint.h>
void vault_gate_shutdown(void);
void vault_gate_prearm(unsigned bank, const uint8_t *image);
void vault_gate_fetch(bool owned, unsigned address, unsigned bank, const uint8_t *image);
void vault_gate_exit(void);
void vault_gate_invalidate(void);
bool vault_gate_tracking(void);
bool vault_gate_private(void);
bool vault_gate_armed(void);
bool vault_gate_protects(unsigned bank);
uint8_t vault_gate_read(unsigned offset);
void vault_gate_write(unsigned offset, uint8_t value);

/* Host UI callbacks run on the emulation thread. Copy the name and description before returning.
 * Completion may be submitted from the UI thread, once per request ID. */
typedef void (*vault_input_open_fn)(uint64_t id, const char *name, const char *description, unsigned capacity);
typedef void (*vault_input_close_fn)(uint64_t id);
void vault_gate_set_input_ui(vault_input_open_fn open, vault_input_close_fn close);
bool vault_gate_finish_input(uint64_t id, const uint8_t *bytes, unsigned length);
