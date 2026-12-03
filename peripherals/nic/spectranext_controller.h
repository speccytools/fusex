#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libspectrum.h"
#include "memory_pages.h"
#include "spectranext_controller_layout.h"

typedef struct spectranext_state_t
{
    uint8_t controller_status;
    int8_t connection_status;
    uint32_t ipv4_host;
} spectranext_state_t;

extern spectranext_state_t spectranext_state;

#define SNX_CTRL_DEBUG(...) ((void)0)

int spectranext_controller_default_mount(void);

int spectranext_enginecall_dispatch(const char *input_file, const char *output_file, const char *operation);

typedef struct
{
    char input_file[512];
    char output_file[128];
    char operation[256];
    int result;
} spectranext_enginecall_args_t;

extern volatile struct spectranext_controller_t spectranext_controller;

extern void spectranext_controller_init(void);

bool spectranext_controller_post_message(const char *message);
bool spectranext_controller_post_message_bytes(const uint8_t *message, size_t length);
void spectranext_controller_clear_messages(void);

libspectrum_byte spectranext_controller_read(memory_page *page, libspectrum_word address);
void spectranext_controller_write(memory_page *page, libspectrum_word address, libspectrum_byte b);
