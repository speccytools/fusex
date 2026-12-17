#include "config.h"

#include "xfs.h"
#include "xfs_engines.h"
#include "xfs_worker.h"
#include "peripherals/nic/controller_job.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <stdatomic.h>
#include <sys/stat.h>
#if defined(WIN32) || defined(_WIN32)
#include <direct.h>
#else
#include <unistd.h>
#endif

#include "libspectrum.h"
#include "../spectranet.h"
#include "debugger/gdbserver.h"
#include "memory_pages.h"
#include "ui/ui.h"
#include "compat.h"
#include "utils.h"

volatile struct xfs_registers_t xfs_registers = {};

// XFS debug logging control
static bool xfs_debug_enabled = false;

// Function to enable/disable XFS debug logging
void xfs_debug_enable(bool enable)
{
    xfs_debug_enabled = enable;
}

bool xfs_debug_is_enabled(void)
{
    return xfs_debug_enabled;
}

// XFS base directory path
char xfs_base_path[512];

void xfs_init()
{
    xfs_overlay_reset_tmp();
    xfs_compat_init();

    snprintf(xfs_base_path, sizeof(xfs_base_path), "%s/xfs", compat_get_config_path());
    
    // Create "xfs" directory in Application Support directory
#if defined(WIN32) || defined(_WIN32)
    if (_mkdir(xfs_base_path) != 0 && errno != EEXIST)
#else
    if (mkdir(xfs_base_path, 0755) != 0 && errno != EEXIST)
#endif
    {
        ui_error( UI_ERROR_WARNING, "xfs: failed to create xfs directory: %s\n", strerror(errno) );
    }
    
    XFS_DEBUG("xfs: initialized with base path: %s\n", xfs_base_path ? xfs_base_path : "(null)");
}

static struct xfs_registers_t pending_request;
static bool request_pending;

static void execute_request(void *request)
{
    struct xfs_registers_t *regs = request;
    uint8_t command = regs->command;
    xfs_handle_command(regs);
    if (command == XFS_CMD_MOUNT)
        memset(regs->arguments.mount.password, 0, sizeof regs->arguments.mount.password);
}

static void collect_request(void)
{
    if (!request_pending || !controller_job_poll(CONTROLLER_JOB_XFS)) return;
    /* Only publish controller-owned output. ROM scratch/module space and the
     * saved page register belong to the Z80 even while a request is pending. */
    xfs_registers.result = pending_request.result;
    xfs_registers.file_handle = pending_request.file_handle;
    memcpy((void *)&xfs_registers.arguments, &pending_request.arguments,
           sizeof(pending_request.arguments));
    memcpy((void *)xfs_registers.workspace, pending_request.workspace,
           sizeof(pending_request.workspace));
    xfs_registers.status = pending_request.status;
    request_pending = false;
}

void xfs_reset(void)
{
    XFS_DEBUG("xfs: reset - cleaning up all mounts and handles\n");
    
    // Call xfs_free() from xfs.c to clean up all resources
    xfs_free();
    xfs_overlay_reset_tmp();
    controller_job_poll(CONTROLLER_JOB_XFS);
    request_pending = false;
    xfs_registers.command = 0;
    xfs_registers.result = 0;
    xfs_registers.status = XFS_STATUS_IDLE;
    
    XFS_DEBUG("xfs: reset complete\n");
}

libspectrum_byte xfs_read( memory_page *page GCC_UNUSED, libspectrum_word address )
{
    collect_request();
    libspectrum_word offset = address & 0xfff;  // XFS is single page (0x49)
    uint8_t *registers = (uint8_t*)&xfs_registers;
    return registers[offset];
}

void xfs_write( memory_page *page GCC_UNUSED, libspectrum_word address, libspectrum_byte b )
{
    collect_request();
    libspectrum_word offset = address & 0xfff;
    uint8_t *registers = (uint8_t*)&xfs_registers;
    /* The in-flight request owns arguments and transfer data, but the ROM
     * must still be allowed to use its page/scratch/module storage. */
    if (request_pending && (offset < 5 || offset == 6 ||
        (offset >= offsetof(struct xfs_registers_t, arguments) && offset < offsetof(struct xfs_registers_t, tmp)) ||
        (offset >= offsetof(struct xfs_registers_t, workspace) && offset < offsetof(struct xfs_registers_t, module_space)))) return;
    registers[offset] = b;
    
    if (offset == 0 && b)
    {
        memcpy(&pending_request, (const void *)&xfs_registers, sizeof(pending_request));
        xfs_registers.command = 0;
        xfs_registers.result = 0;
        xfs_registers.status = XFS_STATUS_BUSY;
        request_pending = true;
        if (controller_job_start(CONTROLLER_JOB_XFS, execute_request, &pending_request)) {
            request_pending = false;
            xfs_registers.result = XFS_ERR_INVAL;
            xfs_registers.status = XFS_STATUS_ERROR;
        }
    }
}
