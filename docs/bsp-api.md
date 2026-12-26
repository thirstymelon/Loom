# Common BSP APIs

Loom BSPs expose a shared core API where the hardware behavior matches. Optional capabilities remain in target modules and are rejected by the compiler when the selected target does not provide them.

## GPIO core

The GPIO modules for RP2040, ESP32, UNO, and STM32F411 provide these common operations:

| Block | Contract |
| --- | --- |
| `From_Pin` | Convert an `Unsigned_32` board pin number into a `Pin` value. |
| `Init_Output` | Configure a pin for output. |
| `Init_Output_With_State` | Configure output and establish the initial Boolean level. |
| `Configure_Input` | Configure input with a `Pull` mode and return `0` or a named `Gpio_Error`. |
| `Configure_Pulls` | Set a `Pull` mode and return `0` or a named `Gpio_Error`. |
| `Write` | Set the output level. |
| `High`, `Low`, `Toggle` | Set or invert the output level. |
| `Read` | Read the pin as a Boolean. |
| `Deinit` | Return the pin to input mode. |

Use `Configure_Input` and `Configure_Pulls` for portable pull configuration. The older `Init_Input` and `Set_Pulls` blocks remain available for target-specific behavior; their signatures differ between existing BSPs.

`Pull.None`, `Pull.Up`, and `Pull.Down` are shared. `Pull.Bus_Keep` is present in the API for consistent type names; targets without hardware bus-keep support return `Gpio_Error.Err_Invalid_Arg`.

## Target qualification

The existence of a toolchain or BSP does not by itself mean the target is supported. A target can be marked supported only after CI builds it and exercises runtime and BSP behavior on real hardware or a documented emulator. The current repository has BSP assets and per-target test scripts, but no CI job that performs this hardware or emulator qualification. Until that gate exists, target claims remain provisional.
