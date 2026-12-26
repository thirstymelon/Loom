#!/usr/bin/env python3
"""Check that common BSP APIs stay source-compatible across embedded targets."""

from pathlib import Path
import re
from typing import Optional

WORKSPACE = Path(__file__).resolve().parents[2]
TARGETS = {
    "rp2040": WORKSPACE / "Loom-Pico/sdk/targets/rp2040/bsp",
    "esp32": WORKSPACE / "Loom-ESP/sdk/targets/esp32/bsp",
    "stm32f411": WORKSPACE / "Loom-STM32/sdk/targets/stm32f411/bsp",
}
PICO_STM32_ONLY = {
    "rp2040": TARGETS["rp2040"],
    "stm32f411": TARGETS["stm32f411"],
}
UNO_GPIO = WORKSPACE / "Loom-UNO/sdk/targets/avr/bsp/Gpio.loom"

COMMON_SPECS: dict[str, tuple[str, ...]] = {
    "Gpio": (
        "From_Pin",
        "Init_Output",
        "Init_Output_With_State",
        "Deinit",
        "Write",
        "High",
        "Low",
        "Toggle",
        "Read",
        "Configure_Pulls",
        "Configure_Input",
    ),
    "Time": (
        "Now_US",
        "Now_US_32",
        "Now_MS",
        "Millis",
        "Micros",
        "Sleep_US",
        "Sleep_MS",
    ),
    "Thread": (
        "Yield",
        "Sleep_MS",
        "Core_ID",
        "Task_ID",
    ),
    "Watchdog": (
        "Disable",
        "Update",
        "Feed",
    ),
    "Sync": (
        "Mutex_Init",
        "Mutex_Lock",
        "Mutex_Unlock",
        "Send",
        "Try_Send",
        "Receive",
        "Count",
        "Is_Empty",
        "Is_Full",
    ),
    "Uart": (
        "Is_Writable",
        "Is_Readable",
        "Available",
        "Write_Byte",
        "Read_Byte",
        "Write_Str",
        "Deinit",
    ),
}

PICO_STM32_SPECS: dict[str, tuple[str, ...]] = {
    "Adc": ("From_Pin", "Init", "Init_Pin", "Init_Adc", "Pin_To_Channel", "Read_Raw", "Read_Channel", "Read_MV", "Read_Temp_C", "Read"),
    "Clock": ("Get_Sys_Hz", "Get_Peri_Hz", "Get_USB_Hz", "Get_ADC_Hz", "Configure", "Enable_Peripheral", "Disable_Peripheral"),
    "Dma": ("Init", "Channel_Base", "Is_Busy", "Is_Busy_Id", "Wait_Complete", "Wait", "Wait_Id", "Abort", "Abort_Id", "Transmit", "Receive", "Transfer_32", "Chain"),
    "Gpio": ("Init", "Init_Input_Pullup"),
    "I2c": ("From_Pins", "Base", "Init", "Init_Advanced", "Write_Byte", "Read_Byte", "Write_Reg", "Read_Reg", "Write_Bytes", "Read_Bytes", "Write_Reg_Bytes", "Read_Reg_Bytes", "Read", "Deinit"),
    "Pwm": ("From_Pin", "Init", "Init_12Bit", "Init_Timer", "Set_Wrap", "Set_Clkdiv", "Set_Level", "Set_Enabled", "Set_Frequency", "Frequency", "Set_Duty", "Set_Duty_12Bit", "Set_Pulse_US", "Set_Angle", "Write"),
    "Sync": ("Channel_Init",),
    "System": ("Core_ID", "Chip_ID", "IRQ_Enable", "IRQ_Disable", "NOP", "WFI", "WFE", "SEV", "DMB", "DSB", "ISB", "Reboot_Normal", "Reboot_Bootsel"),
    "Uart": ("Init_Baud", "Enable_Rx_Irq"),
    "Usb_Cdc": ("Init", "Is_Configured", "Available", "Read_Byte", "Write_Byte", "Write_Str", "Set_Output_Sink", "Get_Output_Sink"),
    "Watchdog": ("Enable_2S", "Disable", "Update", "Feed", "Caused_Reboot", "Set_Scratch", "Get_Scratch", "Reboot"),
}

NO_PARAM_ONLY = {
    ("Time", "Now_US"),
    ("Time", "Now_US_32"),
    ("Time", "Now_MS"),
    ("Time", "Millis"),
    ("Time", "Micros"),
    ("Thread", "Yield"),
    ("Thread", "Core_ID"),
    ("Thread", "Task_ID"),
    ("Watchdog", "Disable"),
    ("Watchdog", "Update"),
    ("Watchdog", "Feed"),
}


def find_block_signatures(source: str, name: str) -> set[tuple[tuple[str, ...], Optional[str]]]:
    sigs: set[tuple[tuple[str, ...], Optional[str]]] = set()
    for m in re.finditer(
        rf"(?ms)^Block {re.escape(name)}(?:\s+)Takes\n(?P<header>.*?)(?=^(?:Produces|Declares|Implements)\b)",
        source,
    ):
        params = tuple(
            re.sub(r"\s+", " ", line.strip())
            for line in m.group("header").splitlines()
            if line.strip()
        )
        header_end = re.search(r"(?m)^(?:Produces|Declares|Implements)\b.*$", source[m.start():])
        if not header_end:
            raise AssertionError(f"incomplete header for Block {name}")
        res_m = re.match(r"Produces\s+(.+)$", header_end.group(0))
        sigs.add((params, res_m.group(1).strip() if res_m else None))

    for m in re.finditer(
        rf"(?m)^Block {re.escape(name)}(?:\s+Produces\s+(?P<ret>[^\n]+))?\s*$",
        source,
    ):
        ret = m.group("ret").strip() if m.group("ret") else None
        sigs.add(((), ret))
    return sigs


def check_gpio_exact() -> None:
    targets = {**{k: v / "Gpio.loom" for k, v in TARGETS.items()}, "uno": UNO_GPIO}
    sigs = {}
    for target, path in targets.items():
        text = path.read_text()
        sigs[target] = {}
        for name in COMMON_SPECS["Gpio"]:
            found = find_block_signatures(text, name)
            assert found, f"{target} Gpio missing Block {name}"
            sigs[target][name] = found
    ref = "rp2040"
    for target in targets:
        if target == ref:
            continue
        for name in COMMON_SPECS["Gpio"]:
            assert sigs[target][name] == sigs[ref][name], (
                f"{target} GPIO Block {name} differs from {ref}: "
                f"expected {sigs[ref][name]}, got {sigs[target][name]}"
            )


def check_module_set(target_map: dict[str, Path], specs: dict[str, tuple[str, ...]], exact_no_param: bool) -> None:
    for mod, blocks in specs.items():
        for bname in blocks:
            per_target = {}
            for target, base in target_map.items():
                path = base / f"{mod}.loom"
                assert path.exists(), f"missing {mod}.loom for {target}"
                found = find_block_signatures(path.read_text(), bname)
                assert found, f"{target} {mod} missing Block {bname}"
                per_target[target] = found
            if exact_no_param and (mod, bname) in NO_PARAM_ONLY:
                ref = "rp2040"
                for target, found in per_target.items():
                    if target == ref:
                        continue
                    assert found == per_target[ref], (
                        f"{target} {mod}.{bname} differs from {ref}: "
                        f"expected {per_target[ref]}, got {found}"
                    )


def main() -> None:
    check_gpio_exact()
    check_module_set(TARGETS, {k: v for k, v in COMMON_SPECS.items() if k != "Gpio"}, exact_no_param=True)
    check_module_set(PICO_STM32_ONLY, PICO_STM32_SPECS, exact_no_param=False)
    print(f"BSP API contract checks passed ({len(COMMON_SPECS)} common + {len(PICO_STM32_SPECS)} Pico/STM32 modules)")


if __name__ == "__main__":
    main()
