LOOM ?= loom
CLANG ?= clang
QEMU ?= qemu-system-aarch64
QEMU_FLAGS ?= -machine virt -cpu cortex-a57 -nographic

PROJECT := __PROJECT_NAME__
TARGET := aarch64-unknown-none-elf
OUT := target/$(PROJECT)-qemu.elf
OBJDIR := target/obj
LOOM_STAMP := $(OBJDIR)/.loom-build
LOOM_SOURCES := $(wildcard src/*.loom)
LOOM_OBJECTS := $(OBJDIR)/los.o \
	$(OBJDIR)/boot_0_inline_lasm.o \
	$(OBJDIR)/main_1_inline_lasm.o \
	$(OBJDIR)/uart_2_inline_lasm.o

.PHONY: all build run clean

all: build

build: $(OUT)

$(LOOM_STAMP): $(LOOM_SOURCES) config.toml Makefile
	$(LOOM) build
	@touch $@

$(LOOM_OBJECTS): $(LOOM_STAMP)
	@test -f "$@" || { echo "Loom did not produce expected object $@" >&2; exit 1; }

$(OUT): $(LOOM_STAMP) $(LOOM_OBJECTS) src/low-level/linker.ld Makefile
	@$(CLANG) --target=$(TARGET) -nostdlib -fuse-ld=lld \
		-Wl,-T,src/low-level/linker.ld -Wl,-e,_start -Wl,--build-id=none \
		$(LOOM_OBJECTS) \
		-o $@

run: build
	@printf 'QEMU running; press Ctrl-A, then X to quit.\n'
	@exec $(QEMU) $(QEMU_FLAGS) -kernel $(OUT)

clean:
	$(LOOM) clean
