# ForgeDrive Naming Convention

This guide defines identifier spelling, semantic boundaries, and engineering-unit suffixes for ForgeDrive software. Apply it to new or changed identifiers.

| Question | Guidance |
|---|---|
| Who owns the name? | [Structure](#identifier-structure), [casing](#casing-by-identifier-category) and [prefixes](#prefixes-and-ownership) |
| What does it measure? | [Units](#engineering-quantities-and-units), [representation](#numeric-representations) and [modifiers](#semantic-name-modifiers) |
| How should a term be shortened? | [Acronyms](#acronyms-and-technical-notation) and [abbreviations](#identifier-abbreviations) |
| How should I name a module or update existing code? | [Files and directories](#files-and-directories) and [applying the convention](#applying-the-convention) |

## Identifier structure

An identifier can have up to three semantic parts.

```text
Prefix_Name_suffix
```

- `Prefix` identifies an owning module or namespace when ownership is not already clear from scope.
- `Name` describes the entity or quantity.
- `suffix` adds a required unit, numeric representation, or other defining qualifier.
- Underscores mark boundaries between these parts. Do not use underscores inside a part, except where a language or tool requires a spelling such as a macro name.
- Omit a part when it adds no information. Do not repeat scope that is already unambiguous.

Use camelCase for the variable or parameter name. Reserve underscores for separating an optional prefix or suffix from that name. For example, `dutyCycle_Q31` has a representation alone and `busVoltage_mvltQ31` combines the unit and representation in one suffix.

Illustrative spellings follow.

```text
FdMc3p::speed_rpsQ31   // namespace, quantity, unit + representation
FDMC3P_speed_rpsQ31    // C/global-style module prefix, quantity, unit + representation
pwm_hz                   // Hz implies frequency
iq_amp                   // q-axis current + unit
```

## Casing by identifier category

| Category | Convention | Example |
|---|---|---|
| C++ namespaces | PascalCase acronym spelling | `FdMc3p` |
| C module/global prefixes | Uppercase acronym, no internal separators | `FDMC3P` |
| Variables and parameters | camelCase | `modIdx` |
| Functions | PascalCase, acronym words normalized | `PwmWriteSvm()` |
| Classes and structures | PascalCase | `PmsmControlCore`, `PmsmModel` |
| Enumerations/types | PascalCase | `PmsmError` |
| Enum members | PascalCase | `InvalidModel` |
| Constants | PascalCase | `InvSqrt3Q31` |
| Template parameters | PascalCase | `ValueType` |
| Macros | UPPER_SNAKE_CASE | `FDMC3P_PWM_ENABLE` |
| Files | Match the module, usually PascalCase | `PmsmControl.h` |
| Directories | Match the module, usually PascalCase | `PmsmControl/` |

Use the C++ namespace spelling for namespace declarations and the compact uppercase spelling for C macros and other global C identifiers. Keep the prefix intact in macros such as `FDMC3P_PWM_ENABLE`.

## Prefixes and ownership

Use a module prefix for global C identifiers, macros, and other names that need collision protection. In C++, prefer namespace ownership where practical. Within a module namespace, do not repeat the namespace in each member name.

```cpp
namespace FdMc3p {
    int32_t speed_rpsQ31;
    void PwmWriteSvm();
}

#define FDMC3P_PWM_MAX_DUTY
```

Avoid generic prefixes such as `Fd` when the actual module is known. Avoid redundant prefixes such as `FdMc3p_FdMc3p...`.

## Engineering quantities and units

Include a unit in the suffix when it is needed to understand the value, especially for public interfaces, stored configuration, conversions, and values that could be confused with another unit. The unit establishes the measurement. Do not repeat the unit's meaning in the quantity name.

The unit precedes any representation token.

```text
quantity_unit[representation]
```

Illustrative spellings follow.

```cpp
uint32_t pwm_hz;          // PWM rate in hertz
int32_t iq_amp;            // q-axis current in amperes
int32_t vq_vlt;            // q-axis voltage in volts
int32_t speed_rpsQ31;    // angular speed in radians per second, Q31
float speed_rpsF;        // angular speed in radians per second, floating point
uint32_t samplePer_us; // period in microseconds
```

Unit aliases are lowercase, compact, and documented here. Use these spellings consistently. Do not invent a new alias in a local identifier. Add an alias to this table before adopting it in shared code.

| Unit | Alias | Meaning |
|---|---|---|
| ampere | `amp` | electric current |
| volt | `vlt` | electric potential / voltage |
| millivolt | `mvlt` | electric potential / voltage |
| hertz | `hz` | cycles per second, including frequency |
| radian per second | `rps` | angular speed in rad/s |
| revolution per minute | `rpm` | rotational speed |
| second | `s` | time |
| millisecond | `ms` | time |
| microsecond | `us` | time |
| nanosecond | `ns` | time |
| meter | `m` | length |
| meter per second | `mps` | linear speed |
| ohm | `ohm` | resistance |
| watt | `w` | power |
| degree Celsius | `degc` | temperature |

Use the quantity name to disambiguate distinct quantities that share a unit, such as `bus_vlt` and `vq_vlt`. Use established SI prefixes in the alias (`ms`, `us`, `ns`) instead of spelling their scales into the quantity. If a value is dimensionless, do not add a unit. Document the scale or meaning where needed (for example, `duty_Q31` or `modIdx`).

## Numeric representations

When representation is part of the contract, append it directly to the unit. For dimensionless values, use the representation alone after the underscore, as in `dutyCycle_Q31`.

```text
_rpsQ31
_ampUQ16
_vltF
```

- `Qxx` means a signed fixed-point value with `xx` fractional bits.
- `UQxx` means an unsigned fixed-point value with `xx` fractional bits.
- `F` means floating-point storage when the representation must be explicit.
- Put the representation after the unit, as in `speed_rpsQ31`.
- The storage type determines total width. `Qxx` alone does not specify it.

| Storage type | Format | Fractional bits | Magnitude bits |
|---|---:|---:|---:|
| `int16_t` | Q12 | 12 | 3 |
| `int32_t` | Q12 | 12 | 19 |
| `uint16_t` | UQ12 | 12 | 4 |
| `uint32_t` | UQ12 | 12 | 20 |

Do not append a representation when the declared type and local API already make it clear and the identifier is not crossing an interface. Keep it when values with different representations may be mixed or the representation is part of the contract.

## Acronyms and technical notation

In PascalCase identifiers, write acronyms as words. In macros, use uppercase. Keep fixed-point notation and standard unit symbols in their established forms.

| Acronym | PascalCase | Macro form |
|---|---|---|
| PWM | `Pwm` | `PWM` |
| ADC | `Adc` | `ADC` |
| PMSM | `Pmsm` | `PMSM` |
| FOC | `Foc` | `FOC` |
| SVM | `Svm` | `SVM` |
| RPC | `Rpc` | `RPC` |
| DAQ | `Daq` | `DAQ` |
| USB | `Usb` | `USB` |
| CAN | `Can` | `CAN` |
| PID | `Pid` | `PID` |

Representation tokens include `Q31`, `Q15`, `UQ12`.

## Functions, types, and enumerations

- Prefer `enum class` in C++.
- Use unscoped enums when C interoperability requires them.
- Specify an underlying type when the representation is part of a hardware, serialization, or ABI contract.
- Keep function names as verbs or verb phrases. Use PascalCase and normalize acronyms (`PwmWriteSvm`).

```cpp
enum class PmsmError : uint8_t {
    Ok,
    InvalidModel,
    OverCurrent
};
```

## Macros

Use UPPER_SNAKE_CASE and a compact uppercase module prefix for public or globally visible macros. Prefer `constexpr`, typed constants, or inline functions when they can replace a macro safely.

```c
#define FDMC3P_PWM_MAX_DUTY
#define FDRPC_MAX_PAYLOAD
```

## Files and directories

Match file and directory names to the owning module’s spelling and capitalization, usually PascalCase. Keep source and header stems aligned. For example, see [Daq](../fdlib/middleware/Daq/).

```text
Daq/
    Daq.h
    Daq.cpp
    DaqDecoder.h
    DaqDecoder.cpp
```

## Semantic name modifiers

Within an engineering name, put the property before the quantity and the role after it. Keep these together in one camelCase component. Separate the engineering suffix with one underscore.

| Part | Spellings | Example |
|---|---|---|
| Property | `max`, `min`, `mag`, `peak`, `rms`, `avg` | `peakCurrent_ampQ31` |
| Role | `Sp` (setpoint), `Fb` (feedback), `Ref` (reference) | `minCurrentFb_ampQ31`, `maxCurrentSp_ampQ31`, `magVoltageRef_vltQ31` |

## Identifier abbreviations

Use the following standardized abbreviations when naming identifiers. Prefer the abbreviated form consistently instead of mixing abbreviated and full-length words.

Apply the casing of the enclosing identifier.

- PascalCase: `BufferSize` → `BufferSz`
- camelCase: `bufferSize` → `bufferSz`
- Compound identifiers retain their established component separators.

### General

| Full term | Abbreviation |
|---|---|
| Size | `Sz` |
| Handle | `Hdl` |
| Length | `Len` |
| Index | `Idx` |
| Position | `Pos` |
| Count | `Cnt` |
| Capacity | `Cap` |
| Maximum | `Max` |
| Minimum | `Min` |
| Average | `Avg` |
| Magnitude | `Mag` |
| Maximum magnitude | `MaxMag` |
| Minimum magnitude | `MinMag` |
| Value | `Val` |
| Number | `Num` |
| Amount | `Amt` |
| Rate | `Rate` |
| Ratio | `Ratio` |
| Factor | `Fac` |
| Offset | `Ofs` |
| Difference | `Diff` |
| Threshold | `Thres` |
| Limit | `Lim` |
| Range | `Rng` |
| Step | `Step` |
| Period | `Per` |
| Interval | `Intvl` |
| Resolution | `Res` |
| Scale | `Scl` |

### Memory and Data

| Full term | Abbreviation |
|---|---|
| Buffer | `Buf` |
| Pointer | `Ptr` |
| Reference | `Ref` |
| Address | `Addr` |
| Memory | `Mem` |
| Array | `Arr` |
| Element | `Elem` |
| Entry | `Entry` |
| Data | `Data` |
| Structure | `Struct` |
| Configuration | `Cfg` |
| Descriptor | `Desc` |
| Context | `Ctx` |
| Parameter | `Param` |
| Argument | `Arg` |
| Payload | `Payload` |
| Header | `Hdr` |
| Field | `Field` |
| Record | `Rec` |

### Communication and Protocols

| Full term | Abbreviation |
|---|---|
| Transmit | `Tx` |
| Receive | `Rx` |
| Transmission | `Tx` |
| Reception | `Rx` |
| Message | `Msg` |
| Packet | `Pkt` |
| Frame | `Frame` |
| Command | `Cmd` |
| Request | `Req` |
| Response | `Rsp` |
| Service | `Svc` |
| Channel | `Ch` |
| Interface | `If` |
| Protocol | `Proto` |
| Sequence | `Seq` |
| Timeout | `Tmo` |
| Retry | `Retry` |
| Checksum | `Csum` |
| Cyclic redundancy check | `Crc` |
| Encoding | `Enc` |
| Decoding | `Dec` |
| Serializer | `Ser` |
| Deserializer | `Des` |

### State and Control

| Full term | Abbreviation |
|---|---|
| State | `St` |
| Status | `Sts` |
| Event | `Evt` |
| Error | `Err` |
| Result | `Res` |
| Flag | `Flag` |
| Mode | `Mode` |
| Control | `Ctrl` |
| Controller | `Ctrl` |
| Reference | `Ref` |
| Setpoint | `Sp` |
| Feedback | `Fb` |
| Target | `Tgt` |
| Commanded | `Cmd` |
| Actual | `Act` |
| Enable | `En` |
| Disable | `Dis` |
| Active | `Act` |
| Inactive | `Inact` |
| Ready | `Rdy` |
| Busy | `Busy` |
| Valid | `Valid` |
| Invalid | `Invalid` |

### Hardware and Embedded Systems

| Full term | Abbreviation |
|---|---|
| Driver | `Drv` |
| Device | `Dev` |
| Hardware | `Hw` |
| Peripheral | `Periph` |
| Register | `Reg` |
| Interrupt | `Irq` |
| Interrupt service routine | `Isr` |
| Direct memory access | `Dma` |
| Clock | `Clk` |
| Timer | `Tim` |
| Counter | `Cnt` |
| Prescaler | `Psc` |
| Compare | `Cmp` |
| Capture | `Cap` |
| Input | `In` |
| Output | `Out` |
| General-purpose input/output | `Gpio` |
| Analog-to-digital converter | `Adc` |
| Digital-to-analog converter | `Dac` |
| Pulse-width modulation | `Pwm` |
| Complementary | `Comp` |
| Polarity | `Pol` |
| Deadtime | `Dtc` |

### Motor Control and Electrical Quantities

| Full term | Abbreviation |
|---|---|
| Current | `Amp` |
| Voltage | `Vlt` |
| Power | `Pwr` |
| Torque | `Trq` |
| Speed | `Speed` |
| Velocity | `Vel` |
| Position | `Pos` |
| Angle | `Ang` |
| Frequency | `Freq` |
| Temperature | `Temp` |
| Resistance | `Res` |
| Inductance | `Ind` |
| Capacitance | `Cap` |
| Flux | `Flux` |
| Phase | `Ph` |
| Electrical | `Elec` |
| Mechanical | `Mech` |
| Magnitude | `Mag` |
| Direct axis | `D` |
| Quadrature axis | `Q` |
| Bus | `Bus` |
| Sensor | `Sens` |
| Calibration | `Cal` |
| Compensation | `Comp` |
| Estimation | `Est` |
| Reference | `Ref` |
| Setpoint | `Sp` |
| Feedback | `Fb` |

### Mathematical and Signal Processing Terms

| Full term | Abbreviation |
|---|---|
| Sine | `Sin` |
| Cosine | `Cos` |
| Square root | `Sqrt` |
| Absolute | `Abs` |
| Reciprocal | `Inv` |
| Derivative | `Dv` |
| Integral | `Int` |
| Proportional | `Prop` |
| Integral (controller term) | `Int` |
| Derivative (controller term) | `Dv` |
| Filter | `Filt` |
| Coefficient | `Cof` |
| Sample | `Spl` |
| Sampling | `Spl` |
| Moving average | `MovAvg` |
| Root mean square | `Rms` |
| Peak | `Peak` |
| Normalized | `Norm` |
| Transform | `Xform` |
| Interpolation | `Interp` |

### Applying abbreviations

1. Prefer the standardized abbreviation whenever one is listed.
2. Do not abbreviate words that are already short and unambiguous, such as `Data`, `Bus`, `Mode`, and `Step`.
3. Preserve established engineering abbreviations such as `Pwm`, `Adc`, `Dma`, `Foc`, `Svm`, and `Pmsm`.
4. Do not introduce additional underscores between abbreviated words. They remain part of the same camelCase or PascalCase component.
5. A unit and its representation share one suffix, as in `_ampQ31`.
6. Use abbreviations consistently across declarations, definitions, APIs, and generated code.

## Applying the convention

Treat this guide as the naming standard for new code. When editing existing code, follow the convention for the identifiers you add or change. Rename surrounding identifiers only when needed for consistency or correctness. Third-party code keeps its upstream naming style. See [engineering rules](EngineeringRules.md) before changing public or generated names.
