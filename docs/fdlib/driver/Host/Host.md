# Host driver backend

The [host generator](../../../../fdlib/driver/host/Gen/Gen.py) adds simulation headers to the [shared pipeline](../index.md#driver-specialization). Host registers no FDGEN directives. The shared generator writes device metadata to `device.cmake`. See [Dev.py](../../../../fdlib/driver/host/Gen/Dev.py) for host capabilities.

## Drv

[Drv.cpp](@${fdBase}$@/fdlib/driver/host/Drv.cpp) initializes [SilTick](@${fdBase}$@/fdlib/driver/host/SilTick.h) in INTERNAL mode by default. Tests that need manual stepping can initialize SilTick in EXTERNAL mode before driver startup. Advance this clock independently of any blocking delay. It sets `adcRefVlt` to 3.3 V and `adc2Vlt` to 3.3/4096 V per count.

[Critical sections](../Drv.md#critical-sections) share a function-local recursive mutex available before initialization. Entry can block behind another thread. Release on the owning thread. The returned token is constant and conveys no prior interrupt state.

FdDrv_Delay polls the shared counter. The [driver clock](../Drv.md#millisecond-clock) advances only on explicit increments. The optional [SysTick backend](@${fdBase}$@/fdlib/driver/host/Systick.cpp) schedules each interval using SilTick.RegisterEvent. Stopping invalidates queued events so an immediate restart cannot deliver an old callback. The callback runs under the recursive driver mutex. INTERNAL mode runs them on the existing worker. EXTERNAL mode runs them on the caller of AdvanceExt, so pausing simulation also pauses deadlines based on those events. The weak cycle-counter implementations return zero for both count and frequency. An override must establish a consistent counter and clock before using it for measurement.

## Timer

[Timer.cpp](@${fdBase}$@/fdlib/driver/host/Timer.cpp) stores the rate per name. Enabling queues an event with a delay of `1000000000 / freq` whole nanoseconds. In internal mode the scheduler thread runs the callback outside its queue lock. While enabled, the callback schedules its successor **before** calling OnPeriod. Updating Frequency leaves an already queued deadline unchanged.

**Pending events survive disable.** The queued callback checks the enable flag only when rescheduling. It still calls OnPeriod. Repeated enables or disable followed by immediate re-enable can create multiple event chains. The rate and enabled flag are atomic. Serialize control operations because updating a flag and scheduling a callback are separate steps. OnChannel has no dispatch path here. See the [Timer contract](../Timer.md).

## Usbxch

[Usbxch.cpp](@${fdBase}$@/fdlib/driver/host/Usbxch.cpp) registers the shared [SilServer](@${fdBase}$@/fdlib/driver/host/SilServer.h) TCP port 5001. The atomic connection flag publishes the first accepted socket. It does not serialize replacement by a second peer or detect disconnection. Registration failure is logged. Write uses synchronous `write_some`, which can block or accept a prefix. WriteAvailable returns UINT32_MAX regardless of socket capacity. Read checks available bytes first. Update does nothing and Flush and Clear return zero without draining or discarding socket data.

ReadReserve drains available socket data into temporary storage and splits it randomly across two vectors. This allocates and copies. Either span can be empty. Counts narrow to 16 bits, so large reads can be underreported. ReadCommit erases a prefix from the vectors. ReadAvailable sees the socket only and a subsequent successful reserve replaces the vectors. Use [copying reads](../Usbxch.md) when consumption is incremental or the incoming burst size is uncontrolled.

## MC3P provider boundary

Each consumer owns its host MC3P implementation. The [generated MC3P API](../Mc3p.md) stays the same as on embedded targets. The consumer supplies the referenced instance handle, backend hooks, measurements and output operations. It chooses the motor model, fidelity, time stepping and any co-simulation interface. See [the host MC3P decision](../adr/HostMc3p.md).

Check linkage and test the provider's model of current polarity, callback order, calibration and background scans independently. Do not infer physical peripheral behavior from host results.
