#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { VAULT_IDLE, VAULT_PREARMED, VAULT_CONTAINED, VAULT_VERIFYING,
               VAULT_ARMED, VAULT_REJECTED } vault_phase_t;

/* Only the bus owner changes these fields. Workers receive value snapshots. */
typedef struct {
    vault_phase_t phase;
    uint64_t generation;
    unsigned bank, channel;
} vault_session_t;

void vault_revoke(vault_session_t *);
void vault_prearm(vault_session_t *);
void vault_fetch(vault_session_t *, bool owned_rom_b, unsigned physical_bank);
bool vault_arm(vault_session_t *, unsigned channel);
bool vault_verified(vault_session_t *, uint64_t generation, bool verified);
bool vault_is_armed(const vault_session_t *, unsigned channel);
