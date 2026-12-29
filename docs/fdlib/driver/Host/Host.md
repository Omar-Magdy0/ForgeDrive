# Host driver backend

The [host generator](../../../../fdlib/driver/host/Gen/Gen.py) adds simulation headers to the [shared pipeline](../index.md#driver-specialization). Host registers no FDGEN directives. The shared generator writes device metadata to `device.cmake`. See [Dev.py](../../../../fdlib/driver/host/Gen/Dev.py) for host capabilities.

## Drv

[Drv.cpp](@${fdBase}$@/fdlib/driver/host/Drv.cpp) initializes [SilTick](@${fdBase}$@/fdlib/driver/host/SilTick.h) in INTERNAL mode by default. Tests that need manual stepping can initialize SilTick in EXTERNAL mode before driver startup. Advance this clock independently of any blocking delay. The default [ADC reference](../Adc.md) is 3.3 V with 3.3/4095 V per count.

[Critical sections](../Drv.md#critical-sections) share a function-local recursive mutex available before initialization. Entry can block behind another thread. Release on the owning thread. The returned token is constant and conveys no prior interrupt state.

FdDrv_Delay polls the shared counter. The [driver clock](../Drv.md#millisecond-clock) advances only on explicit increments. The optional [SysTick backend](@${fdBase}$@/fdlib/driver/host/Systick.cpp) schedules each interval using SilTick.RegisterEvent. Stopping invalidates queued events so an immediate restart cannot deliver an old callback. The callback runs under the recursive driver mutex. INTERNAL mode runs them on the existing worker. EXTERNAL mode runs them on the caller of AdvanceExt, so pausing simulation also pauses deadlines based on those events. The weak cycle-counter implementations return zero for both count and frequency. An override must establish a consistent counter and clock before using it for measurement.

## Digital inputs

[Gpio](../Gpio.md) and [Hall](../Hall.md) use the [Host input template](@${fdBase}$@/fdlib/driver/host/Gen/Input.j2) to update their own stored samples under the recursive driver guard. Unchanged samples produce no callback. Each driver selects its notification and arguments. Hall accepts all three bits in one injection. [Encoder](../Encoder.md) simulates decoded motion and explicit index pulses. Each pulse can trigger an event independently of the previous pulse.

## Timer

[Timer.cpp](@${fdBase}$@/fdlib/driver/host/Timer.cpp) derives counts from SilTick nanoseconds divided by prescaler plus one. It schedules the next wrap or enabled match. Update-only instances retain their pending deadline on frequency changes and start a fresh interval on restart. Mixed instances reset phase on frequency changes and resume a stopped count. Reconfiguration invalidates obsolete queue entries.

Host-only `Input(n, high)` drives a capture input from an initially low level. A qualifying transition samples the counter synchronously and delivers an enabled event on the caller's thread. `Output(n, &high)` samples PWM level and reports low for a disabled output. External mode permits deterministic advancement. Internal mode depends on worker scheduling. Driver operations and callbacks share the recursive mutex. Keep callbacks bounded. See [Timer](../Timer.md).

## Usbxch

[Usbxch.cpp](@${fdBase}$@/fdlib/driver/host/Usbxch.cpp) registers the shared [SilServer](@${fdBase}$@/fdlib/driver/host/SilServer.h) TCP port 5001. The atomic connection flag publishes the first accepted socket. It does not serialize replacement by a second peer or detect disconnection. Registration failure is logged. Accepted sockets use nonblocking mode. Write uses `write_some` and can accept a prefix or return zero when the peer is stalled. The caller retains the unsent suffix for retry. WriteAvailable returns UINT32_MAX regardless of socket capacity. Flush returns zero.

Update, ReadAvailable, ReadReserve and nonempty copying reads pull available TCP bytes into the configured RX ring. The ring holds up to `rxBufSz - 1` bytes. Excess input stays queued in TCP. ReadAvailable reports ring occupancy after polling. Reservations split at wraparound and partial commits retain the unread suffix. Clear discards the ring and drains the socket backlog observed at entry. It returns zero and leaves transmission alone.

## MC3P provider boundary

Each consumer owns its host MC3P implementation. The [generated MC3P API](../Mc3p.md) stays the same as on embedded targets. The consumer supplies the referenced instance handle, backend hooks, measurements and output operations. It chooses the motor model, fidelity, time stepping and any co-simulation interface. See [the host MC3P decision](../adr/HostMc3p.md).

Check linkage and test the provider's model of current polarity, callback order, calibration and background scans independently. Do not infer physical peripheral behavior from host results.
