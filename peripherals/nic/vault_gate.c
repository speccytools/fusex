#include "config.h"
#include "vault_gate.h"
#include "vault_host.h"
#include "vault/vault_session.h"
#include "vault/vendor/monocypher.h"
#include "controller_job.h"
#include <string.h>
#include <pthread.h>
#include <time.h>

#if defined(UI_COCOA) && !defined(SPECTRANEXT_VAULT_TRUST_HEADER)
#define SPECTRANEXT_VAULT_TRUST_HEADER "../../roms/vault_trust.h"
#endif
#ifdef SPECTRANEXT_VAULT_TRUST_HEADER
#include SPECTRANEXT_VAULT_TRUST_HEADER
#endif

static vault_session_t session;
static union {
    struct spectranext_controller_t regs;
    uint8_t bytes[SPECTRANEXT_CONTROLLER_PAGE_SIZE];
} window;
/* Bus-thread only. Each private mailbox stages its own data until revocation. */
static struct {
    size_t written, read, available;
    spectranext_key_request_t pending_write; /* frozen destination and name until commit */
    uint8_t value[SPECTRANEXT_KEY_VALUE_MAX];
} streams[2];
static const uint8_t *pinned;
static bool entered_at_start;
/* Emulation-thread ownership. Keep the job slot and its generation together
 * until its completion flag is collected, even after the guest is revoked. */
static bool verify_pending;
static uint64_t revision;
static struct { bool valid; unsigned bank; uint64_t revision; } cache;
static struct {
    uint8_t image[VAULT_MODULE_SIZE];
    uint64_t generation, revision;
    unsigned bank, channel;
    bool ok;
} verification;

static uint8_t *status_register(unsigned ch) {
    return ch ? &window.regs.status1 : &window.regs.status;
}
static spectranext_workspace_t *workspace(unsigned ch) {
    return ch ? &window.regs.workspace1 : &window.regs.workspace;
}

/* Only the signed command path can open a request. The UI can complete that
 * request, but cannot select its destination, channel or vault record. */
static vault_input_open_fn open_input;
static vault_qr_open_fn open_qr;
static vault_input_close_fn close_input;
static pthread_mutex_t input_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t next_input_id, active_input; /* emulation-thread only */
static unsigned input_channel;
static struct {
    uint64_t id;
    unsigned capacity, length;
    bool complete;
    time_t expires;
    uint8_t value[SPECTRANEXT_KEY_VALUE_MAX];
} input;

void vault_gate_set_input_ui(vault_input_open_fn open, vault_input_close_fn close) {
    open_qr = NULL;
    open_input = open;
    close_input = close;
}

void vault_gate_set_qr_input_ui(vault_qr_open_fn open, vault_input_close_fn close) {
    open_input = NULL;
    open_qr = open;
    close_input = close;
}

bool vault_gate_finish_input(uint64_t id, const uint8_t *bytes, unsigned length) {
    pthread_mutex_lock(&input_lock);
    bool accepted = id && id == input.id && !input.complete &&
                    time(NULL) < input.expires && length <= input.capacity &&
                    (bytes || !length);
    for (unsigned i = 0; accepted && i < length; ++i)
        accepted = bytes[i] >= 32 && bytes[i] <= 126;
    if (accepted) {
        if (length) memcpy(input.value, bytes, length);
        input.length = length;
        input.complete = true; /* zero bytes is an explicit cancel */
    }
    pthread_mutex_unlock(&input_lock);
    return accepted;
}

static void retire_input(void) {
    uint64_t id = active_input;
    if (!id) return;
    active_input = 0;
    pthread_mutex_lock(&input_lock);
    crypto_wipe(&input, sizeof(input));
    pthread_mutex_unlock(&input_lock);
    close_input(id);
}

static bool begin_input(unsigned ch, spectranext_workspace_t *ws) {
    unsigned capacity = ws->vault_read_key.in.capacity;
    if ((!open_input && !open_qr) || !close_input || !capacity || active_input) return false;
    const char *description = (const char *)window.bytes + SPECTRANEXT_VAULT_DESCRIPTION_OFFSET;
    if (!memchr(description, 0, SPECTRANEXT_VAULT_DESCRIPTION_MAX + 1)) return false;
    if (capacity > sizeof(input.value)) capacity = sizeof(input.value);
    if (!++next_input_id) ++next_input_id;
    streams[ch].pending_write.operation = SPECTRANEXT_CMD_ELEVATED_WRITE_KEY;
    streams[ch].pending_write.address = ws->vault_read_key.in.destination;
    memcpy(streams[ch].pending_write.name, ws->vault_read_key.in.name, sizeof(streams[ch].pending_write.name));
    input_channel = ch;
    active_input = next_input_id;
    pthread_mutex_lock(&input_lock);
    input.id = active_input;
    input.capacity = capacity;
    input.expires = time(NULL) + 300;
    pthread_mutex_unlock(&input_lock);
    *status_register(ch) = SPECTRANEXT_CONTROLLER_STATUS_BUSY;
    if (open_qr) {
        if (!open_qr(active_input, ws->vault_read_key.in.name, description, capacity,
                     window.bytes + SPECTRANEXT_VAULT_QR_OFFSET)) {
            retire_input();
            return false;
        }
        window.bytes[SPECTRANEXT_VAULT_QR_READY_OFFSET] = 1;
    } else {
        open_input(active_input, ws->vault_read_key.in.name, description, capacity);
    }
    return true;
}

static void poll_input(void) {
    if (!active_input) return;
    pthread_mutex_lock(&input_lock);
    bool expired = time(NULL) >= input.expires;
    if (!expired && !input.complete) {
        pthread_mutex_unlock(&input_lock);
        return;
    }
    unsigned ch = input_channel;
    unsigned length = expired ? 0 : input.length;
    if (length) memcpy(streams[ch].value, input.value, length);
    pthread_mutex_unlock(&input_lock);
    retire_input();
    streams[ch].pending_write.length = length;
    workspace(ch)->vault_read_key.out.length = length;
    workspace(ch)->vault_read_key.out.result = length ? SPECTRANEXT_KEY_OK : SPECTRANEXT_KEY_CANCELLED;
    *status_register(ch) = length ? SPECTRANEXT_CONTROLLER_STATUS_OK : SPECTRANEXT_CONTROLLER_STATUS_ERROR;
}

void vault_gate_exit(void) {
    if (session.phase == VAULT_IDLE) return;
    retire_input();
    vault_revoke(&session);
    crypto_wipe(&window, sizeof(window));
    crypto_wipe(streams, sizeof(streams));
    pinned = NULL;
}

void vault_gate_invalidate(void) {
    vault_gate_exit();
    ++revision;
    cache.valid = false;
}

void vault_gate_shutdown(void) {
    /* The caller has joined the worker before discarding its completion. */
    verify_pending = false;
    vault_gate_invalidate();
}

void vault_gate_prearm(unsigned bank, const uint8_t *image) {
    vault_gate_exit();
    window.regs.command = window.regs.command1 = SPECTRANEXT_CMD_REG_IDLE;
    if (!image || bank >= 32) return;
    vault_prearm(&session);
    session.bank = bank;
    pinned = image;
}

void vault_gate_fetch(bool owned, unsigned address, unsigned bank, const uint8_t *image) {
    if (session.phase == VAULT_IDLE) return;
    if (!owned || (pinned && (pinned != image || session.bank != bank))) { vault_gate_exit(); return; }
    if (session.phase == VAULT_PREARMED) entered_at_start = address == SPECTRANEXT_VAULT_ENTRY;
    vault_fetch(&session, owned, bank);
    pinned = image;
}

bool vault_gate_tracking(void) { return session.phase != VAULT_IDLE; }

bool vault_gate_armed(void) { return vault_is_armed(&session, 0); }

bool vault_gate_protects(unsigned bank) { return session.phase == VAULT_ARMED && session.bank == bank; }

bool vault_gate_private(void) { return session.phase >= VAULT_CONTAINED; }

static void verify(void *unused) {
    (void)unused;
#ifdef SPECTRANEXT_VAULT_TRUST_HEADER
    verification.ok = vault_module_verify(verification.image,vault_public_key);
#else
    verification.ok = false;
#endif
}

static void poll(void) {
    poll_input();
    if (!verify_pending || !controller_job_poll(CONTROLLER_JOB_VAULT)) return;
    verify_pending = false;
    if (session.phase != VAULT_VERIFYING || session.generation != verification.generation) return;
    if (!vault_verified(&session, verification.generation,
                        verification.ok && revision == verification.revision)) {
        *status_register(verification.channel) = SPECTRANEXT_CONTROLLER_STATUS_ERROR;
        return;
    }
    cache.valid = true;
    cache.bank = verification.bank;
    cache.revision = revision;
    *status_register(verification.channel) = SPECTRANEXT_CONTROLLER_STATUS_OK;
}

static bool authenticate(unsigned ch) {
    if (!entered_at_start || !vault_arm(&session, ch)) return false;
    if (cache.valid && cache.bank == session.bank && cache.revision == revision)
        return vault_verified(&session,session.generation,true);
    if (verify_pending) return false;
    memcpy(verification.image,pinned,sizeof(verification.image));
    verification.generation = session.generation;
    verification.revision = revision;
    verification.bank = session.bank;
    verification.channel = ch;
    *status_register(ch) = SPECTRANEXT_CONTROLLER_STATUS_BUSY;
    verify_pending = controller_job_start(CONTROLLER_JOB_VAULT,verify,NULL) == 0;
    return verify_pending;
}

/* Read and write share one data address per channel, checked by the ABI assertions. */
static int data_channel(unsigned offset) {
    if (offset == offsetof(struct spectranext_controller_t, workspace.vault_read_key.data)) return 0;
    if (offset == offsetof(struct spectranext_controller_t, workspace1.vault_read_key.data)) return 1;
    return -1;
}

uint8_t vault_gate_read(unsigned offset) {
    if (offset >= SPECTRANEXT_CONTROLLER_CHANNEL1_COMMAND_OFFSET) poll();
    if (offset == SPECTRANEXT_VAULT_ABI_OFFSET) return SPECTRANEXT_VAULT_ABI_VERSION;
    if (offset == SPECTRANEXT_VAULT_APPROVAL_OFFSET) return SPECTRANEXT_VAULT_APPROVAL_PENDING;
    if (offset == SPECTRANEXT_VAULT_INPUT_MODE_OFFSET)
        return open_qr ? SPECTRANEXT_VAULT_INPUT_QR : open_input ? SPECTRANEXT_VAULT_INPUT_NATIVE : 0;
    int ch = data_channel(offset);
    if (ch >= 0) {
        if (vault_is_armed(&session, ch) &&
            streams[ch].read < streams[ch].available)
            return streams[ch].value[streams[ch].read++];
        return 0;
    }
    return window.bytes[offset];
}

void vault_gate_write(unsigned offset, uint8_t value) {
    int data_ch = data_channel(offset);
    if (data_ch >= 0) {
        if (vault_is_armed(&session, data_ch)) {
            streams[data_ch].available = 0;
            streams[data_ch].pending_write.length = 0;
            size_t n = streams[data_ch].written;
            if (n < sizeof(streams[data_ch].value))
                streams[data_ch].value[n] = value;
            /* Keep one overflow count so WRITE_KEY rejects an overlong transfer. */
            if (n <= sizeof(streams[data_ch].value)) streams[data_ch].written++;
        }
        return;
    }
    if (offset != SPECTRANEXT_CONTROLLER_COMMAND_OFFSET &&
        offset != SPECTRANEXT_CONTROLLER_CHANNEL1_COMMAND_OFFSET) {
        window.bytes[offset] = value;
        return;
    }
    if (value == SPECTRANEXT_CMD_REG_IDLE) return;
    poll();
    unsigned ch = offset == SPECTRANEXT_CONTROLLER_CHANNEL1_COMMAND_OFFSET;
    uint8_t *status = status_register(ch);
    if (value == SPECTRANEXT_CMD_ARM) {
        if (!authenticate(ch)) {
            session.phase = VAULT_REJECTED;
            *status = SPECTRANEXT_CONTROLLER_STATUS_ERROR;
        }
        else if (session.phase == VAULT_ARMED) *status = SPECTRANEXT_CONTROLLER_STATUS_OK;
        return;
    }
    spectranext_workspace_t *ws = workspace(ch);
    spectranext_key_response_t response = { .result = SPECTRANEXT_KEY_UNAVAILABLE };
    if (!vault_is_armed(&session, ch)) {
        ws->page[0] = SPECTRANEXT_KEY_UNAVAILABLE;
        *status = SPECTRANEXT_CONTROLLER_STATUS_ERROR;
        return;
    }

    /* A new command retires the previous read result. The signed ROM has
     * already copied its arguments and obtained any required user approval. */
    streams[ch].read = streams[ch].available = 0;
    spectranext_key_request_t request = { .operation = value };
    if (active_input) retire_input();
    if (value != SPECTRANEXT_CMD_ELEVATED_COMMIT_REQUEST)
        memset(&streams[ch].pending_write, 0, sizeof(streams[ch].pending_write));
    switch (value) {
    case SPECTRANEXT_CMD_ELEVATED_COMMIT_REQUEST: {
        /* Only the frozen input can be committed. Open the read stream after
         * durable storage succeeds, so success also acknowledges persistence. */
        const unsigned length = streams[ch].pending_write.length;
        if (length && streams[ch].pending_write.operation == SPECTRANEXT_CMD_ELEVATED_WRITE_KEY) {
            vault_host_access(&streams[ch].pending_write, &response, streams[ch].value, sizeof(streams[ch].value));
            if (response.result == SPECTRANEXT_KEY_OK) streams[ch].available = length;
        }
        memset(&streams[ch].pending_write, 0, sizeof(streams[ch].pending_write));
        ws->vault_read_key.out.length = streams[ch].available;
        ws->vault_read_key.out.result = response.result;
        break;
    }
    case SPECTRANEXT_CMD_ELEVATED_REQUEST_KEY:
        if (begin_input(ch, ws)) return;
        ws->vault_read_key.out.result = SPECTRANEXT_KEY_UNAVAILABLE;
        break;
    case SPECTRANEXT_CMD_ELEVATED_READ_KEY:
        memcpy(request.name, ws->vault_read_key.in.name, sizeof(request.name));
        request.address = ws->vault_read_key.in.destination;
        request.length = ws->vault_read_key.in.capacity;
        vault_host_access(&request, &response, streams[ch].value, sizeof(streams[ch].value));
        if (response.result == SPECTRANEXT_KEY_OK) streams[ch].available = response.length;
        ws->vault_read_key.out.length = response.length;
        ws->vault_read_key.out.result = response.result;
        break;
    case SPECTRANEXT_CMD_ELEVATED_WRITE_KEY:
        memcpy(request.name, ws->vault_write_key.in.name, sizeof(request.name));
        request.address = ws->vault_write_key.in.source;
        request.length = ws->vault_write_key.in.length;
        if (streams[ch].written == request.length && request.length <= sizeof(streams[ch].value))
            vault_host_access(&request, &response, streams[ch].value, sizeof(streams[ch].value));
        else
            response.result = SPECTRANEXT_KEY_INVALID;
        ws->vault_write_key.out.result = response.result;
        break;
    case SPECTRANEXT_CMD_ELEVATED_GET_KEY_NAME:
        request.index = ws->vault_get_key_name.in.index;
        vault_host_access(&request, &response, NULL, 0);
        ws->vault_get_key_name.out.count = response.count;
        memcpy(ws->vault_get_key_name.out.name, response.name, sizeof(response.name));
        ws->vault_get_key_name.out.result = response.result;
        break;
    case SPECTRANEXT_CMD_ELEVATED_GET_KEY_INDEX:
        memcpy(request.name, ws->vault_get_key_index.in.name, sizeof(request.name));
        vault_host_access(&request, &response, NULL, 0);
        ws->vault_get_key_index.out.index = response.index;
        ws->vault_get_key_index.out.result = response.result;
        break;
    case SPECTRANEXT_CMD_ELEVATED_DELETE_KEY:
        memcpy(request.name, ws->vault_delete_key.in.name, sizeof(request.name));
        vault_host_access(&request, &response, NULL, 0);
        ws->vault_delete_key.out.result = response.result;
        break;
    default:
        ws->page[0] = response.result;
        break;
    }
    streams[ch].written = 0;
    *status = response.result == SPECTRANEXT_KEY_OK ? SPECTRANEXT_CONTROLLER_STATUS_OK : SPECTRANEXT_CONTROLLER_STATUS_ERROR;
}
