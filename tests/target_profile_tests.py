#!/usr/bin/env python3
"""Verify that selected target capabilities reach semantic analysis."""

from pathlib import Path
import subprocess
import sys
import tempfile

COMPILER = Path(sys.argv[1]).resolve()
SOURCE = '''Module Target_Profile_Test
Block Worker
Implements
End Worker

Block Main
Declares
    Handle : Null Task_Handle
Implements
    Handle = Spawn Worker()
    Join Handle
End Main
'''
TARGETS = {
    "native": ("", True),
    "rp2040": ("thumbv6m-none-eabi", True),
    "esp32": ("xtensa-esp32-elf", True),
    "esp32c3": ("riscv32-esp-elf", True),
    "uno": ("avr-unknown-elf", False),
    "stm32f411": ("thumbv7em-none-eabihf", False),
}

with tempfile.TemporaryDirectory(prefix="loom-target-profile-") as temp:
    source = Path(temp) / "target_profile.loom"
    source.write_text(SOURCE)
    for name, (triple, expected_success) in TARGETS.items():
        command = [str(COMPILER), "--check"]
        if triple:
            command += ["--target", triple]
        command.append(str(source))
        result = subprocess.run(command, capture_output=True, text=True)
        if (result.returncode == 0) != expected_success:
            raise SystemExit(
                f"FAIL {name}: expected Spawn support={expected_success}; "
                f"got exit {result.returncode}\n{result.stdout}\n{result.stderr}"
            )
        if not expected_success and "thread capability" not in result.stderr:
            raise SystemExit(f"FAIL {name}: expected a target capability diagnostic, got:\n{result.stderr}")

print("Target capability profile checks passed")
