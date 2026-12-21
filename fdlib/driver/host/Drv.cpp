#include "Drv.h"
#include <stdint.h>
#include <mutex>
#include "SilTick.h"

FdDrv DRV;

// Shared across threads, including callers that run before FdDrv_Init.
static std::recursive_mutex& AtomicMutex()
{
    static std::recursive_mutex mutex;
    return mutex;
}

FdDrvAtomicState FdDrv_AtomicStart(void)
{
    AtomicMutex().lock();
    return 1; // Preserve the host token. The mutex tracks ownership and nesting.
}

void FdDrv_AtomicEnd(FdDrvAtomicState)
{
    AtomicMutex().unlock();
}

void FdDrv_Init(FdDrv *h)
{
    SilTick::Init(SilTick::Mode::INTERNAL);
    h->adc2Vlt = 3.3/4096;
    h->adcRefVlt = 3.3;
}

__attribute__((weak)) void FdDrv_CCntInit(){};
__attribute__((weak)) uint32_t FdDrv_CCnt(void){return 0;};
__attribute__((weak)) uint32_t FdDrv_CCntFreq(void){return 0;};

#ifdef _WIN32
    #include <windows.h>
#else
    #include <unistd.h>
#endif
void FdDrv_Delay(uint32_t delay_ms)
{
#ifdef _WIN32
    Sleep(delay_ms);
#else
    usleep(delay_ms * 1000);
#endif
}

