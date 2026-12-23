# USB bulk exchange

`dvp_usb` checks a generated [Usbxch](../fdlib/driver/Usbxch.md) instance. The [configuration](@${fdBase}$@/Dvp/Usb/config.py) and [source list](@${fdBase}$@/Dvp/Usb/Sources.cmake) select the same procedure on both platforms. The [peer](@${fdBase}$@/Dvp/Usb/check.py) supplies observations to the common verifier. Follow the [build guide](index.md) first.

## Shared control stream

Both Host and STM32 use [USB-STREAM](@${fdBase}$@/Dvp/Usb/Stream.cpp). Start `./Dvp/build/host/debug/bin/dvp_usb` in a separate terminal before the first command. Use the second command after [USB FS setup](index.md#stm32f401xc) and separate deployment.

```sh
python3 Dvp/Usb/check.py --host --firmware dvp_usb
python3 Dvp/Usb/check.py --usb --firmware dvp_usb.elf
```

START and STEP exercise reception. The procedure checks the existing connection without reinitializing the shared endpoint. It emits a 64-byte CASE frame including LF. The peer checks each character of the marker. The DUT compares free TX capacity after transmission with the initial value. This avoids assuming that the Host socket and embedded ring advertise the same capacity. Frame length is independent of packet boundaries.

A failed control path can prevent the DUT from reporting a driver error. Reset or restart after a failed run. The [Host backend](../fdlib/driver/Host/Host.md#usbxch) models a byte stream on localhost port 5001. The [tests](@${fdBase}$@/Dvp/Usb/test_usb.py) exercise acceptance and rejection. USB enumeration and electrical behavior require a board.
