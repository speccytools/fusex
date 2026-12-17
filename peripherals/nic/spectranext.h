#ifndef _SPECTRANEXT_H_
#define _SPECTRANEXT_H_

// Controller command IDs. These values are part of the Z80 ABI.
#define SPECTRANEXT_CMD_GET_CONTROLLER_STATUS 0
#define SPECTRANEXT_CMD_WIFI_SCAN_ACCESS_POINTS 1
#define SPECTRANEXT_CMD_WIFI_GET_ACCESS_POINT 2
#define SPECTRANEXT_CMD_WIFI_CONNECT_ACCESS_POINT 3
#define SPECTRANEXT_CMD_WIFI_DISCONNECT 4
#define SPECTRANEXT_CMD_DNS_GETHOSTBYNAME 5
// Compatibility with the original engine workspace.
#define SPECTRANEXT_CMD_ENGINECALL_LEGACY 6
#define SPECTRANEXT_CMD_GET_MESSAGE 7
#define SPECTRANEXT_CMD_XFS_READ 8
#define SPECTRANEXT_CMD_SYS_SETTINGS_READ 9
#define SPECTRANEXT_CMD_SYS_SETTINGS_WRITE 10
#define SPECTRANEXT_CMD_SYS_DIAGNOSTICS 11
#define SPECTRANEXT_CMD_SYS_UPGRADE 12
// Dot dispatch and GET_VERSION are served by the Z80 ROM.
#define SPECTRANEXT_CMD_SYS_DOT_DISPATCH 13
#define SPECTRANEXT_CMD_SYS_JOYSTICK_STATUS 14
#define SPECTRANEXT_CMD_GET_VERSION 15
#define SPECTRANEXT_CMD_MATCHMAKING_MATCH 16
#define SPECTRANEXT_CMD_MATCHMAKING_GET_PEER 17
#define SPECTRANEXT_CMD_MATCHMAKING_CONNECT 18
#define SPECTRANEXT_CMD_MATCHMAKING_SET_NAME 19
#define SPECTRANEXT_CMD_MATCHMAKING_CODE 20
#define SPECTRANEXT_CMD_GET_STRING 21
#define SPECTRANEXT_CMD_ENGINECALL 22
#define SPECTRANEXT_CMD_SYS_IOEXP_UPDATE 23
// ARM authenticates the pinned page-B module for this channel and takes no payload.
#define SPECTRANEXT_CMD_ARM 24
#define SPECTRANEXT_CMD_ELEVATED_READ_KEY 25
#define SPECTRANEXT_CMD_ELEVATED_WRITE_KEY 26
#define SPECTRANEXT_CMD_ELEVATED_GET_KEY_NAME 27
#define SPECTRANEXT_CMD_ELEVATED_DELETE_KEY 28
#define SPECTRANEXT_CMD_ELEVATED_GET_KEY_INDEX 29
#define SPECTRANEXT_CMD_ELEVATED_REQUEST_KEY 31
#define SPECTRANEXT_CMD_ELEVATED_COMMIT_REQUEST 32

#define SPECTRANEXT_STATUS_IN_PROGRESS 0xFF
#define SPECTRANEXT_STATUS_SUCCESS 0
#define SPECTRANEXT_STATUS_ERROR 1
#define SPECTRANEXT_XFS_READ_PATH_MAX 128
#define SPECTRANEXT_VERSION_SIZE (32u)

#ifndef SPECTRANEXT_Z80_ASM
#include <stdint.h>

// Historical C API spellings for system commands.
#define CMD_SYS_SETTINGS_READ SPECTRANEXT_CMD_SYS_SETTINGS_READ
#define CMD_SYS_SETTINGS_WRITE SPECTRANEXT_CMD_SYS_SETTINGS_WRITE
#define CMD_SYS_DIAGNOSTICS SPECTRANEXT_CMD_SYS_DIAGNOSTICS
#define CMD_SYS_UPGRADE SPECTRANEXT_CMD_SYS_UPGRADE
#define CMD_SYS_JOYSTICK_STATUS SPECTRANEXT_CMD_SYS_JOYSTICK_STATUS
#define CMD_SYS_IOEXP_UPDATE SPECTRANEXT_CMD_SYS_IOEXP_UPDATE

#define SPX_MATCH_IP 0xc6120001u /* 198.18.0.1: synthetic benchmark-range marker */
#define MATCH_MAX_PEERS 9
#define MATCH_PREPARING 0
#define MATCH_WAITING 1
#define MATCH_CONNECTING 2
#define MATCH_CONNECTED 3
#define MATCH_CANCELLED 4
#define MATCH_ERROR 5
/* Input and output share the mailbox. All multi-byte values are little endian.
 * module keeps its UI snapshot outside page B before issuing another command. */
#pragma pack(push, 1)
/** Module command input. socket is the W5100 index; action is command-specific
 * (MATCH: 0 poll/start, 1 cancel, other nonzero leave; CODE: enable boolean).
 * CONNECT/GET_PEER use zero-based index plus revision to reject stale rows.
 * text holds a bounded name/joining code; producers should NUL-terminate it. */
typedef struct {
    uint8_t socket, action, index;
    uint16_t revision;
    char text[24];
} match_request;
/** Peer identity and display data, not a network endpoint. device is the API
 * selection ID; name is display text; requires_code is boolean. Empty device
 * means an unused row. Strings include space for a terminating NUL. */
typedef struct {
    char device[65], name[24];
    uint8_t requires_code;
} match_peer;
/** Complete UI snapshot copied out of the shared mailbox before another call.
 * stage is MATCH_*; count is the highest occupied peer slot plus one (holes
 * may exist); revision changes with the peer table. code is empty or four
 * digits. peer is selected-peer info, or the indexed peer for GET_PEER. */
typedef struct {
    uint8_t stage, count;
    uint16_t revision;
    char name[24], code[5], service[65], error[32];
    match_peer peer;
} match_snapshot;
#pragma pack(pop)
#ifndef __SPECTRUM__
_Static_assert(sizeof(match_request) == 29, "Match request ABI");
_Static_assert(sizeof(match_snapshot) == 220, "Match snapshot ABI");
#endif

/* GET_STRING mailbox request: u8 string_id, u8 capacity (including NUL).
 * Success replaces workspace with the NUL-terminated string; failure returns
 * status 1 and an empty string. Capacity zero never writes the caller buffer.
 * VERSION is served by the shared Z80 controller ROM rather than the mailbox. */
enum spectranext_string_t {
    SPECTRANEXT_STRING_SERIAL = 0,
    SPECTRANEXT_STRING_VERSION = 1,
    SPECTRANEXT_STRING_MATCH_NAME = 2,
    SPECTRANEXT_STRING_MATCH_PEER_SERIAL = 3,
    SPECTRANEXT_STRING_MATCH_PEER_NAME = 4,
    SPECTRANEXT_STRING_MATCH_INITIATOR_SERIAL = 5
};

#ifdef __SPECTRUM__
#define SPECTRANEXT_PACKED
#else
#define SPECTRANEXT_PACKED __attribute__((packed))
#endif

typedef struct SPECTRANEXT_PACKED spectranext_xfs_read_request_s
{
    char source_filename[SPECTRANEXT_XFS_READ_PATH_MAX];
    uint32_t source_offset;
    uint8_t target_first_page;
    uint16_t target_first_page_offset;
    uint32_t maximum_data;
} spectranext_xfs_read_request_t;

typedef struct SPECTRANEXT_PACKED spectranext_wifi_scan_result_s
{
    char ssid[64];
    uint8_t bssid[6];
    int8_t rssi;
} spectranext_wifi_scan_result_t;

#undef SPECTRANEXT_PACKED

#define SPECTRANEXT_SETTINGS_SIZE 16u
#define SPECTRANEXT_SETTINGS_DIVMMC_OFFSET 0u
#define SPECTRANEXT_SAFETY_BOOTLOADER_VERSION 3u

#define WIFI_CONTROLLER_STATUS_OFFLINE (0u)
#define WIFI_CONTROLLER_STATUS_BUSY_UPDATING (1u)
#define WIFI_CONTROLLER_STATUS_OPERATIONAL (2u)

#define WIFI_SCAN_NONE (0)
#define WIFI_SCAN_SCANNING (1)
#define WIFI_SCAN_COMPLETE (2)
#define WIFI_SCAN_FAILURE (-1)

#define WIFI_CONNECT_DISCONNECTED (0)
#define WIFI_CONNECT_CONNECTING (1)
#define WIFI_CONNECT_CONNECT_SUCCESS (2)
#define WIFI_CONNECT_CONNECT_IP_OBTAINED (3)

#define GETHOSTBYNAME_STATUS_NONE (0)
#define GETHOSTBYNAME_STATUS_SUCCESS (1)
#define GETHOSTBYNAME_STATUS_HOST_NOT_FOUND (-1)
#define GETHOSTBYNAME_STATUS_TIMEOUT (-2)
#define GETHOSTBYNAME_STATUS_SYSTEM_FAILURE (-3)

#ifdef __SPECTRUM__
extern int __LIB__ __FASTCALL__ spectranext_detect(void);
/* Buffers must be outside page B (2000-2fff), including their full range.
 * READ returns length 16; WRITE returns 0. Errors return negative settings
 * error codes. No-page WRITE callers must page out from host RAM after return.
 */
extern int16_t __LIB__ spectranext_settings_read(uint8_t *payload, uint16_t capacity) __z88dk_callee;
extern int16_t __LIB__ spectranext_settings_write(const uint8_t *payload, uint16_t length) __z88dk_callee;
/* 10 bytes: bootloader u32 LE, active policy u8, lock reason u32 LE,
 * bootloader safety support u8. */
extern int16_t __LIB__ __FASTCALL__ spectranext_get_diagnostics(uint8_t *out);
/* Apply an already-staged OTA image; never downloads. On success, no-page
 * callers must finish physical page-out from host RAM to start the bootloader. */
extern int16_t __LIB__ spectranext_upgrade(void) __z88dk_callee;

/**
 * All functions below return **-1** on ROM/port failure (distinct from valid non-negative results;
 * e.g. Wi-Fi scan can return count **1** on success).
 * On success: get_controller_status returns **controller_status** (>=0); scan returns **scan_count** (>=0);
 * the others return **0**.
 */
extern int8_t __LIB__ spectranext_get_controller_status(int8_t *wifi_connection_out, uint32_t *ipv4_out) __z88dk_callee;
/* Writes a NUL-terminated build version to 32 bytes outside page B. */
extern int8_t __LIB__ __FASTCALL__ spectranext_get_version(char *version_out);
/** Read a string selected by SPECTRANEXT_STRING_*. capacity includes NUL (1..255).
 * Return 0 on success, -1 if unavailable, unknown, zero capacity or too small.
 * No truncation: failure writes an empty string when capacity is nonzero.
 * The full caller-owned output buffer must be writable and outside page B
 * (0x2000..0x2fff), and must not wrap the 16-bit address space.
 * Local serial/name/version need no connection. Peer/initiator values require
 * the sole established match. Names fall back to canonical serials.
 */
extern int8_t __LIB__ spectranext_get_string(uint8_t string_id, char *out, uint8_t capacity) __z88dk_callee;
extern int8_t __LIB__ spectranext_wifi_scan_access_points(void) __z88dk_callee;
extern int8_t __LIB__ spectranext_wifi_get_access_point(uint8_t ap, spectranext_wifi_scan_result_t *result) __z88dk_callee;
extern int8_t __LIB__ spectranext_wifi_connect_access_point(const char *ssid, const char *password,
    const uint8_t *bssid) __z88dk_callee;
extern int8_t __LIB__ spectranext_wifi_disconnect(void) __z88dk_callee;
extern int8_t __LIB__ spectranext_gethostbyname(const char *hostname, uint32_t *result_ipv4) __z88dk_callee;
/**
 * input must name a file as **"N:path"** where **N** is the XFS mount index (0..3) and **path** is relative
 * to that mount (e.g. "1:data.json"). Output is a plain path in the default XFS overlay.
 * New output files go to USB when available, otherwise to temporary RAM.
 * Operations include cp (whole file) and cp offset size (exact byte
 * range, decimal or 0x-prefixed integers). The copied file keeps its bytes.
 * On success returns 0; on failure a negative engine error code.
 */
extern int8_t __LIB__ spectranext_enginecall(const char *input, const char *output, const char *operation) __z88dk_callee;
/** Submit on controller channel 0 or 1 without waiting. Returns 0 when accepted,
 * -16 when the selected channel is busy, or -3 for an invalid channel or
 * invalid/overlong strings. Requires Spectranext 2.0 or newer. Input is at most
 * 511 bytes, output at most 127 bytes and operation at most 255 bytes, excluding NUL.
 * Code, stack and strings must be in Spectrum RAM (>=0x4000). Strings are
 * copied before return and may then be reused. Page B is restored on return.
 * Do not use other controller calls on the selected channel until completion.
 * The other channel remains independent. A rejected submission does not
 * replace a pending call.
 */
extern int8_t __LIB__ spectranext_enginecall_async(uint8_t channel, const char *input, const char *output, const char *operation) __z88dk_callee;
/** Poll without waiting: 0 pending, +1 success, negative engine error on
 * failure (-1 if no async call has been submitted). The completed result is
 * repeatable until the next accepted submission or another call on that channel.
 * Invalid channels return -3.
 */
extern int8_t __LIB__ __FASTCALL__ spectranext_enginecall_result(uint8_t channel);

/**
 * Read an XFS file range into Spectranet RAM (pages C0-DF) or the controller
 * workspace (page 48, offset 0900-0FFD) according to request.
 * Returns the actual number of bytes read, or -1 on controller/XFS failure.
 */
extern int32_t __LIB__ __FASTCALL__ spectranext_xfs_read(const spectranext_xfs_read_request_t *request);

/* Spectranet configuration module. All calls return 0 on success or -1 on
 * failure. Copy before editing, select a section before accessing its items,
 * then commit to flash or abandon the RAM copy. Use code, stack and buffers in
 * Spectrum RAM (0x4000 or above).
 */
extern int8_t __LIB__ spectranext_config_copy(void);
extern int8_t __LIB__ __FASTCALL__ spectranext_config_find_section(uint16_t section);
extern int8_t __LIB__ __FASTCALL__ spectranext_config_create_section(uint16_t section);
/* String IDs are 0x00..0x3f. Read only items known to contain nonempty strings.
 * The firmware copies through the NUL without a capacity argument. Provide
 * 255 writable bytes or a buffer sized for the known maximum including NUL.
 * Set accepts 1..254 bytes plus NUL.
 */
extern int8_t __LIB__ spectranext_config_get_string(uint8_t item, char *out) __z88dk_callee;
extern int8_t __LIB__ spectranext_config_set_string(uint8_t item, const char *value) __z88dk_callee;
extern int8_t __LIB__ spectranext_config_commit(void);
extern int8_t __LIB__ spectranext_config_abandon(void);
/* One player approval per call. Reads return byte count, writes return zero.
 * Errors are negative. Names contain 1..31 printable ASCII bytes.
 * Both pointers and the complete buffer must reside in ordinary Spectrum RAM. */
/* Largest readable key. Names and other records consume shared slot space. */
#define KEY_VAULT_MAX_VALUE 3778u
#define KEY_CANCELLED   (-1)
#define KEY_MISSING     (-2)
#define KEY_CAPACITY    (-3)
#define KEY_FULL        (-4)
#define KEY_UNAVAILABLE (-5)
#define KEY_INVALID     (-6)
#define KEY_STORAGE     (-7)
/* Prompt with 1-79 printable ASCII bytes of instructions. On approval, save
 * the value under name, copy its bytes to destination, and return the byte count. */
extern int16_t __LIB__ request_key(const char *name, const char *description, void *destination, uint16_t capacity) __z88dk_callee;
/* Presence only: 1 present, 0 missing, negative on failure. No player interaction. */
extern int16_t __LIB__ key_exists(const char *name) __z88dk_callee;
/* Signed vault confirmation. Zero on deletion, KEY_MISSING if already absent. */
extern int16_t __LIB__ delete_key(const char *name) __z88dk_callee;
extern int16_t __LIB__ read_key(const char *name, void *destination, uint16_t capacity) __z88dk_callee;
extern int16_t __LIB__ write_key(const char *name, const void *source, uint16_t length) __z88dk_callee;

#endif

#endif // SPECTRANEXT_Z80_ASM
#endif // _SPECTRANEXT_H_
