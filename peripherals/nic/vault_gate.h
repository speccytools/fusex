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
