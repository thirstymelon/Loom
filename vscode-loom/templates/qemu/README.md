# __PROJECT_NAME__

Minimal bare-metal ARM64 Loom project for QEMU's `virt` machine.

## Requirements

- Loom CLI and the ARM64 bare-metal toolchain
- Clang with LLD
- `qemu-system-aarch64`
- GNU Make

## Build and run

```sh
make build
make run
```

QEMU runs in the foreground. Press **Ctrl-A**, then **X** to quit.
