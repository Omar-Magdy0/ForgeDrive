#include "Drv.h"
#include <pthread.h>
#include <stdint.h>
#include "SilServer.h"
#include "SilTick.h"

static pthread_mutex_t fd_atomic_mutex;
FdDrv DRV;

void FdDrv_AtomicInit(void) {
    pthread_mutexattr_t attr;

    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&fd_atomic_mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}
void FdDrv_Init(FdDrv *h)
{
    SilTick::Init(SilTick::Mode::INTERNAL);
    FdDrv_AtomicInit();
    h->adc2Vlt = 3.3/4096;
    h->adcRefVlt = 3.3;
}

__attribute__((weak)) void FdDrv_CCntInit(){};
__attribute__((weak)) uint32_t FdDrv_CCnt(void){return 0;};
__attribute__((weak)) uint32_t FdDrv_CCntFreq(void){return 0;};
/* Static Inline Implementation */

uint32_t FdDrv_AtomicStart(void) {
    pthread_mutex_lock(&fd_atomic_mutex);
    return 1;
}

void FdDrv_AtomicEnd(uint32_t primask) {
    (void)primask;
    pthread_mutex_unlock(&fd_atomic_mutex);
}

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

