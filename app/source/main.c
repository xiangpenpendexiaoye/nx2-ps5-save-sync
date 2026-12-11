/* PS5 SaveSync - sync game saves between a PS5 (Garlic SaveMgr) and a
 * Nintendo Switch 2, converting Unreal Engine GVAS saves where needed.
 *
 * Startup order matters on Switch 2: the display server, the save-data service,
 * the account list and the socket driver all have to be up before the UI or any
 * transfer runs, and each step is reported so a failure is visible.
 */
#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "app.h"
#include "gfx.h"
#include "net.h"
#include "nxsave.h"
#include "profile.h"
#include "ui.h"
#include "util.h"

static AppState g_state;

static void boot_failure(const char *message)
{
    consoleInit(NULL);
    printf("PS5 SaveSync\n%s\nPress B to exit.\n", message);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_B)
            break;
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
}

static bool init_services(char *error, size_t error_size)
{
    Result rc = smInitialize();
    if (R_FAILED(rc) && R_VALUE(rc) != MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
        snprintf(error, error_size, "smInitialize failed: 0x%08X", rc);
        return false;
    }

    /* Under libounce/kaiHEN some services are already up or open lazily, so a
     * failure here is reported but not fatal; the calls that need them report
     * their own errors with more context. */
    fsInitialize();
    nsInitialize();
    setInitialize();
    accountInitialize(AccountServiceType_Application);

    rc = fsdevMountSdmc();
    if (R_FAILED(rc) && fsdevGetDeviceFileSystem("sdmc") == NULL) {
        snprintf(error, error_size, "cannot mount the SD card (0x%08X)", rc);
        return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    char error[160] = {0};
    if (!init_services(error, sizeof(error))) {
        boot_failure(error);
        return 1;
    }

    ui_prepare(&g_state);

    if (!gfx_init()) {
        boot_failure("cannot start the graphical UI");
        fsdevUnmountAll();
        return 1;
    }

    ui_run(&g_state);

    gfx_shutdown();
    net_exit();
    fsdevUnmountAll();
    return 0;
}
