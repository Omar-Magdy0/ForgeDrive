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
#ifdef FDDRV_SIMULATED_DELAY
    SilTick::Init(SilTick::Mode::EXTERNAL);
#else
    SilTick::Init(SilTick::Mode::INTERNAL);
#endif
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
#ifdef FDDRV_PERIODIC_MS
namespace {
bool periodicRunning = false;
uint64_t periodicGeneration = 0;

void ScheduleMillisecond(uint64_t generation)
{
    SilTick::Instance().RegisterEvent(1'000'000, [generation] {
        std::lock_guard lock(AtomicMutex());
        // A queued event can outlive Stop and a subsequent Start.
        if (!periodicRunning || generation != periodicGeneration) return;
        FdDrv_OnMillisecond();
        if (periodicRunning && generation == periodicGeneration)
            ScheduleMillisecond(generation);
    });
}
}

bool FdDrv_PeriodicStart(void)
{
    std::lock_guard lock(AtomicMutex());
    if (periodicRunning) return false;
    periodicRunning = true;
    ScheduleMillisecond(++periodicGeneration);
    return true;
}

void FdDrv_PeriodicStop(void)
{
    std::lock_guard lock(AtomicMutex());
    periodicRunning = false;
}
#endif

void FdDrv_Delay(uint32_t delay_ms)
{
#ifdef FDDRV_SIMULATED_DELAY
    SilTick::Instance().AdvanceExt(delay_ms * 1000000ULL);
#elif defined(_WIN32)
    Sleep(delay_ms);
#else
    usleep(delay_ms * 1000);
#endif
}

