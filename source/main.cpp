#include "ui/app.hpp"

#include <cstdlib>
#include <malloc.h>

#ifdef __3DS__
#include <3ds.h>
#endif

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

#ifdef __3DS__
    // Unlock full New 3DS 804MHz CPU + L2 cache immediately
    osSetSpeedupEnable(true);
    APT_SetAppCpuTimeLimit(30);

    romfsInit();
    ptmuInit();
    bool mcuOk = R_SUCCEEDED(mcuHwcInit());
    acInit();

    constexpr u32 kSocBufSize = 0x100000; // 1MB aligned socket buffer for libcurl + mbedTLS
    u32* socBuffer = static_cast<u32*>(memalign(0x1000, kSocBufSize));
    bool socOk = false;
    if (socBuffer) {
        socOk = R_SUCCEEDED(socInit(socBuffer, kSocBufSize));
    }

    bool relaunch = false;
    {
        moonsky::MoonskyApp app;
        if (app.init()) {
            while (aptMainLoop()) {
                if (!app.tick()) break;
            }
            relaunch = app.shouldRelaunchCia();
            app.shutdown();
        }
    }

    if (socOk) socExit();
    if (socBuffer) free(socBuffer);
    acExit();
    if (mcuOk) mcuHwcExit();
    ptmuExit();
    romfsExit();

    if (relaunch) {
        moonsky::AppUpdater::relaunchCiaTitle();
    }
#endif

    return 0;
}
