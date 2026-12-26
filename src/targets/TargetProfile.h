#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <cstdint>
#include <memory>

namespace loom {

enum class TargetArchitecture {
    Native,
    Rp2040Baremetal,
    Esp32Xtensa,
    Esp32RiscV,
    AvrBaremetal,
    Stm32Baremetal,
    GenericBaremetal
};

class TargetProfile {
public:
    virtual ~TargetProfile() = default;

    virtual TargetArchitecture architecture() const = 0;
    virtual std::string name() const = 0;
    virtual std::string triple() const = 0;
    virtual std::string cpu() const = 0;
    virtual std::string features() const = 0;

    // Target Capabilities
    virtual bool supportsHeap() const = 0;
    virtual bool supportsThreads() const = 0;
    virtual bool supportsFileIO() const = 0;
    virtual bool supportsVectorSIMD() const = 0;
    virtual bool supportsVolatileIO() const = 0;

    virtual uint32_t pointerWidth() const = 0;
    virtual uint32_t defaultStackAlignment() const = 0;
    virtual uint64_t sramBytes() const { return 0; }
};

class NativeTargetProfile : public TargetProfile {
public:
    TargetArchitecture architecture() const override { return TargetArchitecture::Native; }
    std::string name() const override { return "native"; }
    std::string triple() const override { return ""; /* System default */ }
    std::string cpu() const override { return "generic"; }
    std::string features() const override { return ""; }

    bool supportsHeap() const override { return true; }
    bool supportsThreads() const override { return true; }
    bool supportsFileIO() const override { return true; }
    bool supportsVectorSIMD() const override { return true; }
    bool supportsVolatileIO() const override { return true; }

    uint32_t pointerWidth() const override { return 64; }
    uint32_t defaultStackAlignment() const override { return 16; }
};

class Stm32f411TargetProfile : public TargetProfile {
public:
    TargetArchitecture architecture() const override { return TargetArchitecture::Stm32Baremetal; }
    std::string name() const override { return "stm32f411"; }
    std::string triple() const override { return "thumbv7em-none-eabihf"; }
    std::string cpu() const override { return "cortex-m4"; }
    std::string features() const override { return "+vfp4d16sp"; }

    bool supportsHeap() const override { return false; }
    bool supportsThreads() const override { return false; }
    bool supportsFileIO() const override { return false; }
    bool supportsVectorSIMD() const override { return false; }
    bool supportsVolatileIO() const override { return true; }

    uint32_t pointerWidth() const override { return 32; }
    uint32_t defaultStackAlignment() const override { return 8; }
    uint64_t sramBytes() const override { return 128 * 1024; }
};

class Rp2040TargetProfile : public TargetProfile {
public:
    TargetArchitecture architecture() const override { return TargetArchitecture::Rp2040Baremetal; }
    std::string name() const override { return "rp2040"; }
    std::string triple() const override { return "thumbv6m-none-eabi"; }
    std::string cpu() const override { return "cortex-m0plus"; }
    std::string features() const override { return ""; }
    bool supportsHeap() const override { return false; }
    bool supportsThreads() const override { return true; }
    bool supportsFileIO() const override { return false; }
    bool supportsVectorSIMD() const override { return false; }
    bool supportsVolatileIO() const override { return true; }
    uint32_t pointerWidth() const override { return 32; }
    uint32_t defaultStackAlignment() const override { return 4; }
    uint64_t sramBytes() const override { return 264 * 1024; }
};

class Esp32TargetProfile : public TargetProfile {
    bool riscv;
public:
    explicit Esp32TargetProfile(bool isRiscv = false) : riscv(isRiscv) {}
    TargetArchitecture architecture() const override { return riscv ? TargetArchitecture::Esp32RiscV : TargetArchitecture::Esp32Xtensa; }
    std::string name() const override { return riscv ? "esp32c3" : "esp32"; }
    std::string triple() const override { return riscv ? "riscv32-esp-elf" : "xtensa-esp32-elf"; }
    std::string cpu() const override { return riscv ? "esp32c3" : "esp32"; }
    std::string features() const override { return ""; }
    bool supportsHeap() const override { return true; }
    bool supportsThreads() const override { return true; }
    bool supportsFileIO() const override { return false; }
    bool supportsVectorSIMD() const override { return false; }
    bool supportsVolatileIO() const override { return true; }
    uint32_t pointerWidth() const override { return 32; }
    uint32_t defaultStackAlignment() const override { return 16; }
    uint64_t sramBytes() const override { return riscv ? 400 * 1024 : 520 * 1024; }
};

class AvrUnoTargetProfile : public TargetProfile {
public:
    TargetArchitecture architecture() const override { return TargetArchitecture::AvrBaremetal; }
    std::string name() const override { return "uno"; }
    std::string triple() const override { return "avr-unknown-elf"; }
    std::string cpu() const override { return "atmega328p"; }
    std::string features() const override { return ""; }
    bool supportsHeap() const override { return false; }
    bool supportsThreads() const override { return false; }
    bool supportsFileIO() const override { return false; }
    bool supportsVectorSIMD() const override { return false; }
    bool supportsVolatileIO() const override { return true; }
    uint32_t pointerWidth() const override { return 16; }
    uint32_t defaultStackAlignment() const override { return 1; }
    uint64_t sramBytes() const override { return 2 * 1024; }
};

class GenericBaremetalTargetProfile : public TargetProfile {
public:
    TargetArchitecture architecture() const override { return TargetArchitecture::GenericBaremetal; }
    std::string name() const override { return "baremetal"; }
    std::string triple() const override { return ""; }
    std::string cpu() const override { return "generic"; }
    std::string features() const override { return ""; }
    bool supportsHeap() const override { return false; }
    bool supportsThreads() const override { return false; }
    bool supportsFileIO() const override { return false; }
    bool supportsVectorSIMD() const override { return false; }
    bool supportsVolatileIO() const override { return true; }
    uint32_t pointerWidth() const override { return 32; }
    uint32_t defaultStackAlignment() const override { return 8; }
};

inline std::unique_ptr<TargetProfile> createTargetProfile(bool baremetal = false, const std::string& targetName = "") {
    std::string target = targetName;
    std::transform(target.begin(), target.end(), target.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (target.find("stm32") != std::string::npos || target.find("cortex-m4") != std::string::npos || target.find("thumbv7em") != std::string::npos) {
        return std::make_unique<Stm32f411TargetProfile>();
    }
    if (target.find("avr") != std::string::npos || target.find("atmega328") != std::string::npos || target == "uno")
        return std::make_unique<AvrUnoTargetProfile>();
    if (target.find("esp32c3") != std::string::npos || target.find("riscv32-esp") != std::string::npos)
        return std::make_unique<Esp32TargetProfile>(true);
    if (target.find("esp32") != std::string::npos || target.find("xtensa") != std::string::npos)
        return std::make_unique<Esp32TargetProfile>(false);
    if (target.find("rp2040") != std::string::npos || target.find("thumbv6m") != std::string::npos || target.find("cortex-m0plus") != std::string::npos)
        return std::make_unique<Rp2040TargetProfile>();
    if (baremetal) return std::make_unique<GenericBaremetalTargetProfile>();
    return std::make_unique<NativeTargetProfile>();
}

} // namespace loom
