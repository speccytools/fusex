#include "vault_session.h"

/* One Z80 invocation on the bus thread. The adapter supplies the physical
 * bank and ownership for each opcode fetch, checks the signed entry address,
 * and delivers the signature verdict here. The signed ROM handles user input. */

/* End the invocation from any phase. Incrementing the generation makes an
 * outstanding verifier result stale even if the same bank and channel are
 * used again. The adapter separately clears its private window and stream. */
void vault_revoke(vault_session_t *s) {
    ++s->generation;
    s->phase = VAULT_IDLE;
}

/* OUT $073B with value $04 starts watching the next M1 opcode fetch. The OUT
 * may execute anywhere. Pre-arm grants no key access and discards any
 * previous request. */
void vault_prearm(vault_session_t *s) {
    vault_revoke(s);
    s->phase = VAULT_PREARMED;
}

/* The first fetch must come from Spectranet ROM in page B ($2000-$2fff).
 * Record its physical bank. Every subsequent fetch, including the polling
 * loop during verification, must stay in that bank. Stack and data accesses
 * elsewhere are allowed. The adapter reports interrupts and resets separately. */
void vault_fetch(vault_session_t *s, bool owned_rom_b, unsigned bank) {
    if (s->phase == VAULT_IDLE) return;
    if (!owned_rom_b || (s->phase != VAULT_PREARMED && s->bank != bank)) {
        vault_revoke(s);
    } else if (s->phase == VAULT_PREARMED) {
        s->bank = bank;
        s->phase = VAULT_CONTAINED;
    }
}

/* ARM starts signature verification of the pinned bank for this channel.
 * The signed module chooses and confirms the operation once it is armed. */
bool vault_arm(vault_session_t *s, unsigned channel) {
    if (s->phase != VAULT_CONTAINED) return false;
    s->channel = channel;
    s->phase = VAULT_VERIFYING;
    return true;
}

/* Apply a cached or worker verdict only to the generation that requested it.
 * A late verdict leaves the current invocation alone, even on failure. */
bool vault_verified(vault_session_t *s, uint64_t generation, bool verified) {
    if (s->phase != VAULT_VERIFYING || s->generation != generation) return false;
    if (!verified) {
        /* Keep the private stack mapped while the ROM returns its error. */
        s->phase = VAULT_REJECTED;
        return false;
    }
    s->phase = VAULT_ARMED;
    return true;
}

bool vault_is_armed(const vault_session_t *s, unsigned channel) {
    return s->phase == VAULT_ARMED && s->channel == channel;
}
