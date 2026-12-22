# Fixed-point and FOC conventions

## Identify the quantity before converting

| Quantity | Representation | Useful check |
| --- | --- | --- |
| Signed Q15 fraction in int16_t | raw / 32768 | 16384 gives 0.5 and 32767 is below 1 |
| Signed Q31 fraction in int32_t | raw / 2147483648 | Minimum gives exactly -1 |
| Q15 phase | low 15 bits times π / 16384 radians | 8192 is a quarter turn, 16384 is a half turn |
| Q31 phase | low 31 bits times π / 1073741824 radians | 0x40000000 is a half turn |

Use [qmath.h](@${fdBase}$@/fdlib/math/qmath.h) for fractions and [trig.h](@${fdBase}$@/fdlib/math/trig.h) for phase. A wider container can still have 15 fractional bits. Check [control state](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.h) and [API conversions](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlApi.cpp) for physical scales. Trace mechanical and electrical angles separately. The FOC transform uses electrical angle.

## Preserve axis signs

The ideal equations corresponding to [control.h](@${fdBase}$@/fdlib/math/control.h) are

```text
alpha = Ia
beta  = (Ia + 2 Ib) / sqrt(3)
d     = alpha cos(theta) + beta sin(theta)
q     = beta cos(theta) - alpha sin(theta)
alpha = d cos(theta) - q sin(theta)
beta  = d sin(theta) + q cos(theta)
```

For a positive alpha input with beta zero, expect positive d at zero angle and negative q at a quarter turn. Use moderate amplitudes for this sign check. Allow for quantized trig values and the shift after accumulation.

## Review arithmetic

A Q15 by Q15 product has 30 fractional bits. Bound the entire sum before selecting an accumulator. Saturation after a shift cannot repair earlier signed overflow. Preserve the existing shift and saturation points when refactoring. Test both rails, a negative value close to zero, phase wrap and a vector near the limiter. Keep intentional modular arithmetic in [DAQ prediction](fdlib/middleware/Daq.md) separate from control saturation.
