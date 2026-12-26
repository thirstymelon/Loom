<div align="center">
  <img src="logo/Loom_Logo.png" alt="Loom Logo" width="96" />
  <h1>Loom</h1>
  <p><strong>A statically typed systems programming language with readable block syntax, LLVM optimization, and Loom-LASM—targeted to replace Assembly completely.</strong></p>
  <p>
    <a href="https://thirstymelon.github.io/Loom/"><strong>Documentation</strong></a> ·
    <a href="https://thirstymelon.github.io/Loom/start.html">Getting Started</a> ·
    <a href="https://thirstymelon.github.io/Loom/learn.html">Learn Loom</a> ·
    <a href="https://thirstymelon.github.io/Loom/networking.html">Networking &amp; WSocket</a> ·
    <a href="https://thirstymelon.github.io/Loom/lasm.html">Loom-LASM Tutorials</a> ·
    <a href="https://github.com/thirstymelon/Loom-Pico">Loom-Pico (RP2040)</a>
  </p>
  <p>
    <img src="https://img.shields.io/badge/version-2.0.0-6c8cff?style=flat-square" alt="Version 2.0.0" />
    <img src="https://img.shields.io/badge/backend-LLVM%2023-38d9a9?style=flat-square" alt="LLVM 23" />
    <img src="https://img.shields.io/badge/targets-macOS%20ARM64%20%7C%20RP2040%20%7C%20x86__64%20%7C%20RISC--V-8b95ad?style=flat-square" alt="Targets" />
    <img src="https://img.shields.io/badge/license-MIT-green?style=flat-square" alt="MIT License" />
  </p>
</div>

---

## Documentation

Browse the live documentation portal at **[https://thirstymelon.github.io/Loom/](https://thirstymelon.github.io/Loom/)**:

| Page | Topics Covered |
| :--- | :--- |
| [Overview](https://thirstymelon.github.io/Loom/) | Design principles, toolchains, and quick navigation |
| [Getting Started](https://thirstymelon.github.io/Loom/start.html) | Installation, project setup, CLI commands, and editor integration |
| [Learn Loom](https://thirstymelon.github.io/Loom/learn.html) | 16 progressive lessons from basics to concurrency and bare-metal |
| [RP2040 Tutorials](https://thirstymelon.github.io/Loom/rp2040.html) | Hardware tutorials for GPIO, PIO, DMA, interrupts, and dual-core |
| [Networking & WSocket](https://thirstymelon.github.io/Loom/networking.html) | TCP/UDP/TLS, WebSockets, HTTP/2, JSON, and cryptography guides |
| [Loom-LASM Tutorials](https://thirstymelon.github.io/Loom/lasm.html) | Beginner-to-OS tutorials for inline LASM, bitfields, SIMD, and bootloaders |
| [Language Reference](https://thirstymelon.github.io/Loom/reference.html) | Complete grammar, types, operators, safety rules, and BSP APIs |
| [Standard Library API](https://thirstymelon.github.io/Loom/api.html) | Source-derived signatures for every standard-library module |
| [Compiler & Targets](https://thirstymelon.github.io/Loom/internals.html) | Compiler pipeline, safety model, and RP2040 memory map |

---

## Overview

Loom bridges the gap between C and modern high-level languages. It pairs fixed-width static types, deterministic memory management, and safety-critical verification with an approachable, English-readable syntax and native LLVM code generation.

- **Zero-Garbage-Collector Performance** — Predictable stack values, arenas, non-owning slices, and explicit heap management with deterministic cleanup.
- **Safety-Critical Verification** — Compile-time range constraints, domain-isolated unique types, integer overflow checks, and static WCET/loop bounds.
- **Zero-Import Standard Library** — Built-in networking, WebSockets, TLS, JSON, and cryptography modules are loaded automatically on demand without import boilerplate.
- **Complete Assembly Replacement (`Loom-LASM`)** — `Loom-LASM` is targeted to replace Assembly completely. You can write LASM code directly inside `.loom` files using `LASM Block`, or write pure standalone LASM code in `.lasm` files—with automatic ABI register mapping, struct layout awareness, cross-architecture validation, and OS/bootloader primitives.

---

## Toolchains

| Toolchain | Target Architecture | Runtime Model | Primary Use Cases |
| :--- | :--- | :--- | :--- |
| **Native Desktop** | macOS ARM64, x86\_64, Linux | Hosted OS runtime | Backend services, WebSockets, CLI tools, multithreaded apps, SIMD |
| **RP2040 Embedded** ([Loom-Pico](https://github.com/thirstymelon/Loom-Pico)) | ARM Cortex-M0+ (`thumbv6m`) | Bare-metal freestanding | Microcontroller firmware, PIO state machines, UART/SPI/I2C/PWM, USB-CDC |
| **Loom-LASM** | ARM64, Thumb, x86\_64/32/16, RISC-V 64 | Freestanding / Kernel / FFI | Complete Assembly replacement for bootloaders, vector tables, MMIO drivers, and constant-time crypto |

---

## What's New in v2.0.0

### Language & Compiler
- **Strict Keyword Operators** — Lowercase logical keywords (`and`, `or`, `not`) and uppercase bitwise keywords (`AND`, `OR`, `NOT`, `XOR`); legacy bitwise symbols (`&`, `|`, `^`, `~`) and mixed-case logical keywords (`And`, `Or`, `Not`) are rejected with actionable diagnostics.
- **Simplified Imports & Lowercase `as`** — `Use` / `Use Import` is removed in favor of `Import <Module>` (including Ada-style hierarchical modules like `Hal.I2c.Sensors.BME280` matching lowercase filenames) and `Import <Module> as <Alias>`. Casts use lowercase `as`.
- **BSP `<expr>` String Interpolation** — `<expr>` interpolation (including `:x`, `:f`, etc.) works in both standalone and dot-notation `Write_Str`, `Write`, `Write_Line`, `Print`, and `Print_Line` calls.
- **Path-Sensitive Z3 Formal Verification (`with Formal_Verification`)** — Fixed `If / Else If / Else` SSA branch merging in `VCGen.h` with guarded implications and `z3::ite`.
- **Qualified Single-Field Record Literals & Smarter Diagnostics** — Qualified single-field integer records (such as `LED : Gpio.Pin = 45`) now resolve cleanly; real mismatches include contextual hints (`Gpio.From_Pin(<pin>)`, `as <Type>`), and bitwise diagnostics print canonical `'AND'`, `'OR'`, `'XOR'`.
- **Inline `LASM { ... }` Lexing** — Assembly mnemonics inside `LASM { ... }` blocks no longer trigger Loom keyword-casing errors.

### Embedded Toolchains & BSP Parity
- **RP2040 / Pico (`loomc-rp2040` v2.0.0)** — Unified onto `Loom/src` with **Z3 (`LOOM_HAS_Z3=1`)**, **24/24** BSP modules passing `--check` (including `Math.loom` `Power` rename and migrated `Flash.loom`), `Usb_Cdc.Serial` dot-notation API, and baremetal object verification.
- **STM32F411CEU6 (`loomc-stm32f411` v2.0.0)** — **Z3 (`LOOM_HAS_Z3=1`)** enabled, **17/17** BSP modules passing `--check`, multi-byte `I2c` transfers, `Dma` ID helpers, `Usb_Cdc.Serial.Init`, `Gpio.Pull.Bus_Keep`, and full ELF/BIN verification.
- **ESP32 (`Loom-ESP` v2.0.0)** — Z3 linking wired in `CMakeLists.txt`, shared BSP API parity, `Uart.Write_Str` cast fix, and formal verification proof test passing.

### Interactive VS Code Safety Audit Sidebar (`Loom-2.0.0.vsix`)
- Live **Safety Audit Report** `WebviewViewProvider` docked directly in the **Loom Safety Audit** Activity Bar sidebar so code and audit findings stay visible side by side.
- Live inline pre-compilation diagnostics (`LOOM2001`–`LOOM2009`) merged with `loomc --check` & Z3 errors, one-click **Quick Fixes**, severity/standard filtering (`ISO 26262`, `DO-178C / DO-333`, `IEC 62304`, `IEC 61508`), click-to-jump navigation, live status bar health indicator, and JSON/Markdown export.

### Networking, WebSockets & Auth
- **RAII Socket Stack** — Handle-based TCP, UDP, TLS, DNS, and non-blocking event polling with automatic resource cleanup.
- **RFC 6455 WebSockets (`WSocket`)** — Server upgrade handshake, client handshake, text/binary framing, Ping/Pong heartbeats, and clean connection teardown.
- **HTTP/1.1, HTTP/2 & TLS** — Full HTTP/1.1 and multiplexed HTTP/2 with HPACK header compression and ALPN-negotiated TLS.
- **Data & Cryptography** — Arena-backed JSON parser/serializer, SHA-256/512, HMAC-SHA256, constant-time comparison, OS CSPRNG/UUIDv4, and HS256 JWT signing & verification.

### Loom-LASM (Complete Assembly Replacement)
- **Dual-Mode Authoring** — Write LASM code inline inside `.loom` files with `LASM Block` (with automatic parameter-to-register mapping, struct offset/size resolution, and cross-architecture register validation) or as pure standalone `.lasm` files.
- **Compile-Time Guarantees** — Register liveness and clobber analysis, structured callee-saved frame preservation, zero-spill and instruction-budget enforcement, and constant-time crypto taint verification.
- **Hardware & Kernel Primitives** — Typed hardware bitfields with volatile MMIO read-modify-write, fixed-stride interrupt vector tables, compile-time loop unrolling, pinned physical registers, memory barriers, atomics, x86 port I/O, and privileged ISA instructions.

---

## Installation & Tooling

Build the source-derived standard-library and BSP HTML catalogs from the workspace root with `python3 Loom/scripts/build_reference_sites.py`.

- **macOS Apple Silicon Installers** — Packaged as standalone `.pkg` installers for both Native Desktop and RP2040 Embedded ([Loom-Pico](https://github.com/thirstymelon/Loom-Pico)) toolchains.
- **VS Code Extension** — Included as `Loom-2.0.0.vsix` with syntax highlighting, snippets, compiler diagnostics, and Language Server Protocol (LSP) support for both `.loom` and `.lasm` files.
- **Unified CLI** — Manage projects, type-checking, dependency graphs, formatting, documentation, and multi-target builds from the `loom` command-line tool.

---

## License

Loom is released under the [MIT License](LICENSE).
