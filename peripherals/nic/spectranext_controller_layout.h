#ifndef SPECTRANEXT_CONTROLLER_LAYOUT_H
#define SPECTRANEXT_CONTROLLER_LAYOUT_H


// Controller page $48 can map into A ($1000) or B ($2000). Register offsets are page-relative.
// Channel 0 is the existing blocking SDK/ROM ABI. Channel 1 is raw access only.
// Both use identical payload layouts and support the same commands.
// Own a workspace until status is no longer FF; read its response before reuse.
// Submit by writing status FF, then command. Firmware consumes command to FF,
// executes, writes the response, then publishes status 0 (success) or 1 (error).
// Each payload has 1020 bytes. Offset $BFC reports progress on the public page
// and $BFD-$BFF are reserved there. The last four page bytes contain the two register pairs.
// Never submit or modify a busy channel. No mode switch is required.
#define SPECTRANEXT_CONTROLLER_PAGE_A_BASE 0x1000
#define SPECTRANEXT_CONTROLLER_PAGE 0x48
#define SPECTRANEXT_CONTROLLER_PAGE_SIZE 0x1000
#define SPECTRANEXT_CONTROLLER_CODE_SIZE 0x800
#define SPECTRANEXT_CONTROLLER_WORKSPACE_OFFSET 0x800
#define SPECTRANEXT_CONTROLLER_WORKSPACE_SIZE 0x3FC
// Live read-only percentage (0..100), independent of mailbox ownership.
#define SPECTRANEXT_CONTROLLER_PROGRESS_OFFSET 0xBFC
#define SPECTRANEXT_CONTROLLER_COMMAND_OFFSET 0xFFE
#define SPECTRANEXT_CONTROLLER_STATUS_OFFSET 0xFFF
#define SPECTRANEXT_CONTROLLER_CHANNEL1_WORKSPACE_OFFSET 0xC00
#define SPECTRANEXT_CONTROLLER_CHANNEL1_COMMAND_OFFSET 0xFFC
#define SPECTRANEXT_CONTROLLER_CHANNEL1_STATUS_OFFSET 0xFFD
// XFS_READ may target only its own workspace, after the first 256 bytes.
// Ordinary Spectranet RAM destinations can still span consecutive 4 KB pages.
#define SPECTRANEXT_CONTROLLER_XFS_READ_BUFFER_OFFSET 0x900
#define SPECTRANEXT_SCAN_AP_MAX 64
#define SPECTRANEXT_MESSAGE_MAX 128
#define SPECTRANEXT_CONTROLLER_STATUS_BUSY SPECTRANEXT_STATUS_IN_PROGRESS
#define SPECTRANEXT_CONTROLLER_STATUS_OK SPECTRANEXT_STATUS_SUCCESS
#define SPECTRANEXT_CONTROLLER_STATUS_ERROR SPECTRANEXT_STATUS_ERROR
#define SPECTRANEXT_CMD_REG_IDLE 0xFF

// While the signed ROM executes in B it maps controller page $48 in A.
// Read the private ABI revision before using the private stack or mailbox.
#define SPECTRANEXT_VAULT_ENTRY 0x2050
#define SPECTRANEXT_VAULT_ABI_OFFSET 0xBFD
#define SPECTRANEXT_VAULT_ABI_VERSION 2
// Read-only private registers. Older controllers return zero (keyboard fallback).
#define SPECTRANEXT_VAULT_INPUT_MODE_OFFSET 0xBFE
#define SPECTRANEXT_VAULT_INPUT_NATIVE 1
#define SPECTRANEXT_VAULT_INPUT_QR 2
// In the private window, $BFC reports approval while the signed prompt is open.
#define SPECTRANEXT_VAULT_APPROVAL_OFFSET 0xBFC
#define SPECTRANEXT_VAULT_APPROVAL_PENDING 0
#define SPECTRANEXT_VAULT_APPROVAL_GRANTED 1
#define SPECTRANEXT_VAULT_QR_READY_OFFSET 0xBFF
// 64x64 modules, MSB first, set = black, including the white quiet zone.
#define SPECTRANEXT_VAULT_QR_OFFSET 0x200
#define SPECTRANEXT_VAULT_QR_BYTES 512
// The signed ROM freezes optional app instructions immediately after the QR matrix.
#define SPECTRANEXT_VAULT_DESCRIPTION_OFFSET 0x400
#define SPECTRANEXT_VAULT_DESCRIPTION_MAX 79
// NUL-terminated phone URL, separate from the immutable app instructions.
#define SPECTRANEXT_VAULT_URL_OFFSET 0x450
#define SPECTRANEXT_VAULT_DESCRIBED 0x80
// Spectranet SRAM pages used by the NMI ROM's F_savescreen/F_restorescreen.
#define SPECTRANET_NMI_SCREEN_FIRST 0xDA
#define SPECTRANET_NMI_SCREEN_SECOND 0xDB
#define SPECTRANEXT_PREARM_PORT 0x073B
#define SPECTRANEXT_PREARM_VALUE 0x04
// Low byte of MODULECALL $DA01 for the signed manager.
#define SPECTRANEXT_VAULT_MANAGE 1
#define SPECTRANEXT_KEY_NAME_MAX 31
// GET_KEY_INDEX returns this 16-bit sentinel with KEY_MISSING.
#define SPECTRANEXT_KEY_INDEX_MISSING (-1)
// Empty slot with a one-byte name. Verified against the encrypted record format.
#define SPECTRANEXT_KEY_VALUE_MAX 3778
#define SPECTRANEXT_KEY_OK 0
#define SPECTRANEXT_KEY_CANCELLED 1
#define SPECTRANEXT_KEY_MISSING 2
#define SPECTRANEXT_KEY_CAPACITY 3
#define SPECTRANEXT_KEY_FULL 4
#define SPECTRANEXT_KEY_UNAVAILABLE 5
#define SPECTRANEXT_KEY_INVALID 6
#define SPECTRANEXT_KEY_STORAGE 7

#ifndef SPECTRANEXT_Z80_ASM
#include "spectranext.h"
// The Spectrum uses the register constants above. Host and firmware C also use
// the packed workspace views below.
#ifndef __SPECTRUM__
#include <stdint.h>
#include <stddef.h>

#pragma pack(push, 1)

/** GET_CONTROLLER_STATUS output only. offsets must match Z80 WS_* in spectranext.asm. */
typedef struct spectranext_get_status_out_s
{
    uint8_t controller_status;
    int8_t wifi_connection;
    uint32_t ipv4;
} spectranext_get_status_out_t;

_Static_assert(sizeof(spectranext_get_status_out_t) == 6u, "get_status payload size");
_Static_assert(offsetof(spectranext_get_status_out_t, controller_status) == 0u, "");
_Static_assert(offsetof(spectranext_get_status_out_t, wifi_connection) == 1u, "");
_Static_assert(offsetof(spectranext_get_status_out_t, ipv4) == 2u, "");

typedef union spectranext_workspace
{
    struct
    {
        spectranext_get_status_out_t out;
    } get_controller_status;

    struct
    {
        union
        {
            struct
            {
                char host[64];
            } in;
            struct
            {
                uint32_t ipv4;
            } out;
        } io;
    } dns;

    struct
    {
        union
        {
            struct
            {
                char ssid[64];
                char password[64];
                uint8_t bssid[6];
            } in;
        } io;
    } wifi_connect;

    struct
    {
        union
        {
            struct
            {
                uint8_t ap_index;
            } in;
            struct
            {
                char ap_name[64];
                uint8_t bssid[6];
                int8_t rssi;
            } out;
        } io;
    } wifi_get_ap;

    struct
    {
        union
        {
            struct
            {
                uint8_t scan_count;
            } out;
        } io;
    } wifi_scan;

    struct
    {
        struct
        {
            /* Deprecated command 6, retained only for existing binaries. */
            char input_file[128];
            char output_file[128];
            char operation[256];
            int8_t result;
        } io;
    } enginecall_legacy;

    struct
    {
        struct
        {
            /* Command 22, Spectranext 1.6 and newer. */
            char input_file[512];
            char output_file[128];
            char operation[256];
            int8_t result;
        } io;
    } enginecall;

    /** GET_MESSAGE output. null-terminated message copied to Z80 from workspace staging. */
    struct
    {
        struct
        {
            char message[SPECTRANEXT_MESSAGE_MAX];
            char pending;
        } out;
    } get_message;

    /** XFS_READ input and output. */
    struct
    {
        struct
        {
            char source_filename[SPECTRANEXT_XFS_READ_PATH_MAX];
            uint32_t source_offset;
            uint8_t target_first_page;
            uint16_t target_first_page_offset;
            uint32_t maximum_data;
        } in;
        struct
        {
            uint32_t bytes_read;
        } out;
    } xfs_read;

    struct {
        union {
            struct {
                char name[SPECTRANEXT_KEY_NAME_MAX + 1u];
                uint16_t destination;
                uint16_t capacity;
            } in;
            struct { uint8_t result; uint16_t length; } out;
        };
        uint8_t data; /* Drain out.length bytes after an approved read. */
    } vault_read_key;

    struct {
        union {
            struct {
                char name[SPECTRANEXT_KEY_NAME_MAX + 1u];
                uint16_t source;
                uint16_t length;
            } in;
            struct { uint8_t result; } out;
        };
        uint8_t data; /* Stage in.length bytes before submitting WRITE_KEY. */
    } vault_write_key;

    struct {
        union {
            struct { uint16_t index; } in;
            struct {
                uint8_t result;
                uint16_t count;
                char name[SPECTRANEXT_KEY_NAME_MAX + 1u];
            } out;
        };
    } vault_get_key_name;

    union {
        struct { char name[SPECTRANEXT_KEY_NAME_MAX + 1u]; } in;
        struct { uint8_t result; int16_t index; } out;
    } vault_get_key_index;

    struct {
        struct { uint8_t result; } out;
        struct { char name[SPECTRANEXT_KEY_NAME_MAX + 1u]; } in;
    } vault_delete_key;

    char page[SPECTRANEXT_CONTROLLER_WORKSPACE_SIZE];
} spectranext_workspace_t;

/* Read and write share the same ROM argument setup and stream register. */
_Static_assert(offsetof(spectranext_workspace_t, vault_read_key.in.name) ==
               offsetof(spectranext_workspace_t, vault_write_key.in.name), "shared name");
_Static_assert(offsetof(spectranext_workspace_t, vault_read_key.in.destination) ==
               offsetof(spectranext_workspace_t, vault_write_key.in.source), "shared buffer address");
_Static_assert(offsetof(spectranext_workspace_t, vault_read_key.in.capacity) ==
               offsetof(spectranext_workspace_t, vault_write_key.in.length), "shared buffer size");
_Static_assert(offsetof(spectranext_workspace_t, vault_read_key.data) ==
               offsetof(spectranext_workspace_t, vault_write_key.data), "shared stream register");

/* The controller also reports rejection in the first byte of every response. */
_Static_assert(offsetof(spectranext_workspace_t, vault_read_key.out.result) == 0 &&
               offsetof(spectranext_workspace_t, vault_write_key.out.result) == 0 &&
               offsetof(spectranext_workspace_t, vault_get_key_name.out.result) == 0 &&
               offsetof(spectranext_workspace_t, vault_get_key_index.out.result) == 0 &&
               offsetof(spectranext_workspace_t, vault_delete_key.out.result) == 0, "vault result byte");

_Static_assert(offsetof(spectranext_workspace_t, wifi_connect.io.in.bssid) == 128u, "");
_Static_assert(offsetof(spectranext_workspace_t, wifi_get_ap.io.out.bssid) == 64u, "");
_Static_assert(offsetof(spectranext_workspace_t, wifi_get_ap.io.out.rssi) == 70u, "");

_Static_assert(offsetof(spectranext_workspace_t, xfs_read.in.source_filename) == 0u, "");
_Static_assert(offsetof(spectranext_workspace_t, xfs_read.in.source_offset) == 128u, "");
_Static_assert(offsetof(spectranext_workspace_t, xfs_read.in.target_first_page) == 132u, "");
_Static_assert(offsetof(spectranext_workspace_t, xfs_read.in.target_first_page_offset) == 133u, "");
_Static_assert(offsetof(spectranext_workspace_t, xfs_read.in.maximum_data) == 135u, "");
_Static_assert(offsetof(spectranext_workspace_t, xfs_read.out.bytes_read) == 139u, "");
_Static_assert(offsetof(spectranext_workspace_t, xfs_read.out.bytes_read) +
               sizeof(((spectranext_workspace_t *)0)->xfs_read.out.bytes_read) <=
               SPECTRANEXT_CONTROLLER_XFS_READ_BUFFER_OFFSET - SPECTRANEXT_CONTROLLER_CODE_SIZE,
               "XFS_READ data must not overlap its result");

struct spectranext_controller_t
{
    uint8_t code[SPECTRANEXT_CONTROLLER_CODE_SIZE];
    spectranext_workspace_t workspace;
    uint8_t progress;
    uint8_t reserved[3];
    spectranext_workspace_t workspace1;
    uint8_t command1;
    uint8_t status1;
    uint8_t command;
    uint8_t status;
};

_Static_assert(sizeof(struct spectranext_controller_t) == 4096, "Controller is not of correct size");
_Static_assert(offsetof(struct spectranext_controller_t, progress) ==
               SPECTRANEXT_CONTROLLER_PROGRESS_OFFSET, "Progress offset");
_Static_assert(offsetof(struct spectranext_controller_t, workspace) == SPECTRANEXT_CONTROLLER_WORKSPACE_OFFSET, "Workspace offset");
_Static_assert(offsetof(struct spectranext_controller_t, command) == SPECTRANEXT_CONTROLLER_COMMAND_OFFSET, "Command offset");
_Static_assert(offsetof(struct spectranext_controller_t, status) == SPECTRANEXT_CONTROLLER_STATUS_OFFSET, "Status offset");


_Static_assert(offsetof(struct spectranext_controller_t, workspace1) == SPECTRANEXT_CONTROLLER_CHANNEL1_WORKSPACE_OFFSET, "Channel 1 workspace");
_Static_assert(offsetof(struct spectranext_controller_t, command1) == SPECTRANEXT_CONTROLLER_CHANNEL1_COMMAND_OFFSET, "Channel 1 command");
_Static_assert(offsetof(struct spectranext_controller_t, status1) == SPECTRANEXT_CONTROLLER_CHANNEL1_STATUS_OFFSET, "Channel 1 status");

#pragma pack(pop)

_Static_assert(offsetof(spectranext_workspace_t, enginecall.io.output_file) == 512u, "engine output ABI");
_Static_assert(offsetof(spectranext_workspace_t, enginecall.io.operation) == 640u, "engine operation ABI");
_Static_assert(offsetof(spectranext_workspace_t, enginecall.io.result) == 896u, "engine result ABI");

_Static_assert(offsetof(spectranext_workspace_t, enginecall_legacy.io.output_file) == 128u, "legacy output ABI");
_Static_assert(offsetof(spectranext_workspace_t, enginecall_legacy.io.operation) == 256u, "legacy operation ABI");
_Static_assert(offsetof(spectranext_workspace_t, enginecall_legacy.io.result) == 512u, "legacy result ABI");
#endif // __SPECTRUM__
#endif // SPECTRANEXT_Z80_ASM
#endif // SPECTRANEXT_CONTROLLER_LAYOUT_H
