#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace loom_inline {

namespace fs = std::filesystem;

inline std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

inline std::string toUpper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

inline std::string stripComment(const std::string& s) {
    bool in_str = false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '"' && (i == 0 || s[i - 1] != '\\')) in_str = !in_str;
        if (!in_str && s[i] == '#') return trim(s.substr(0, i));
    }
    return trim(s);
}

struct RecordLayout {
    size_t size = 0;
    size_t align = 1;
    std::unordered_map<std::string, size_t> fieldOffsets;
};

inline void typeSizeAlign(const std::string& ty, const std::unordered_map<std::string, RecordLayout>& records, size_t& sz, size_t& al) {
    std::string t = trim(ty);
    if (t == "Unsigned_8" || t == "Signed_8" || t == "Boolean" || t == "Character") { sz = 1; al = 1; return; }
    if (t == "Unsigned_16" || t == "Signed_16") { sz = 2; al = 2; return; }
    if (t == "Unsigned_32" || t == "Signed_32" || t == "Float_32") { sz = 4; al = 4; return; }
    if (t == "Unsigned_64" || t == "Signed_64" || t == "Float_64" || t.rfind("Pointer", 0) == 0) { sz = 8; al = 8; return; }
    auto it = records.find(t);
    if (it != records.end()) { sz = it->second.size; al = it->second.align; return; }
    sz = 8; al = 8;
}

inline std::unordered_map<std::string, RecordLayout> collectRecordLayouts(const std::vector<fs::path>& loomFiles) {
    std::unordered_map<std::string, RecordLayout> records;
    for (const auto& p : loomFiles) {
        std::ifstream in(p);
        if (!in.is_open()) continue;
        std::string line;
        bool inRec = false;
        std::string recName;
        RecordLayout cur;
        size_t offset = 0;
        size_t maxAlign = 1;
        while (std::getline(in, line)) {
            std::string t = stripComment(line);
            if (t.empty()) continue;
            if (!inRec) {
                if (t.rfind("Record ", 0) == 0) {
                    inRec = true;
                    recName = trim(t.substr(7));
                    size_t sp = recName.find_first_of(" \t");
                    if (sp != std::string::npos) recName = recName.substr(0, sp);
                    cur = RecordLayout{};
                    offset = 0;
                    maxAlign = 1;
                }
            } else {
                if (t.rfind("End ", 0) == 0 || t == "End") {
                    if (offset == 0) offset = 1;
                    size_t rem = offset % maxAlign;
                    if (rem != 0) offset += (maxAlign - rem);
                    cur.size = offset;
                    cur.align = maxAlign;
                    records[recName] = cur;
                    inRec = false;
                    continue;
                }
                size_t col = t.find(':');
                if (col != std::string::npos) {
                    std::string fname = trim(t.substr(0, col));
                    std::string ftype = trim(t.substr(col + 1));
                    size_t sz = 8, al = 8;
                    typeSizeAlign(ftype, records, sz, al);
                    size_t rem = offset % al;
                    if (rem != 0) offset += (al - rem);
                    cur.fieldOffsets[fname] = offset;
                    offset += sz;
                    if (al > maxAlign) maxAlign = al;
                }
            }
        }
    }
    return records;
}

inline std::string resolveLayoutIntrinsics(const std::string& line, const std::unordered_map<std::string, RecordLayout>& records) {
    std::string out = line;
    auto replaceIntrinsic = [&](const std::string& kw, bool isOffset) {
        size_t pos = 0;
        std::string pat = kw + "(";
        while ((pos = out.find(pat, pos)) != std::string::npos) {
            size_t end = out.find(')', pos + pat.size());
            if (end == std::string::npos) break;
            std::string inner = trim(out.substr(pos + pat.size(), end - (pos + pat.size())));
            std::string rep;
            if (isOffset) {
                size_t dot = inner.find('.');
                if (dot != std::string::npos) {
                    std::string rname = trim(inner.substr(0, dot));
                    std::string fname = trim(inner.substr(dot + 1));
                    auto rit = records.find(rname);
                    if (rit != records.end()) {
                        auto fit = rit->second.fieldOffsets.find(fname);
                        if (fit != rit->second.fieldOffsets.end()) {
                            rep = std::to_string(fit->second);
                        }
                    }
                }
            } else {
                auto rit = records.find(inner);
                if (rit != records.end()) {
                    rep = std::to_string(rit->second.size);
                }
            }
            if (!rep.empty()) {
                out.replace(pos, end - pos + 1, rep);
                pos += rep.size();
            } else {
                pos = end + 1;
            }
        }
    };
    replaceIntrinsic("OffsetOf", true);
    replaceIntrinsic("SizeOf", false);
    return out;
}

inline std::string canonicalArchName(const std::string& targetTriple, const std::string& archHint) {
    std::string a = toUpper(archHint.empty() ? targetTriple : archHint);
    if (a.find("THUMB") != std::string::npos || a.find("RP2040") != std::string::npos || a.find("STM32") != std::string::npos || a.find("CORTEX") != std::string::npos || a == "ARM") {
        return "THUMB";
    }
    if (a.find("X86_64") != std::string::npos || a.find("X64") != std::string::npos || a.find("AMD64") != std::string::npos) {
        return "X86_64";
    }
    if (a.find("X86_32") != std::string::npos || a.find("I386") != std::string::npos || a.find("X86_16") != std::string::npos) {
        return "X86_32";
    }
    if (a.find("RISCV") != std::string::npos) {
        return "RISCV64";
    }
    return "ARM64";
}

inline bool isRegNativeToArch(const std::string& regUpper, const std::string& arch) {
    if (arch == "ARM64") {
        if (regUpper == "SP" || regUpper == "LR" || regUpper == "FP" || regUpper == "XZR" || regUpper == "WZR") return true;
        if (regUpper.size() >= 2 && (regUpper[0] == 'X' || regUpper[0] == 'W' || regUpper[0] == 'V' || regUpper[0] == 'D' || regUpper[0] == 'S' || regUpper[0] == 'Q')) {
            return std::all_of(regUpper.begin() + 1, regUpper.end(), [](unsigned char c) { return std::isdigit(c); });
        }
        return false;
    }
    if (arch == "THUMB") {
        if (regUpper == "SP" || regUpper == "LR" || regUpper == "PC") return true;
        if (regUpper.size() >= 2 && regUpper[0] == 'R' && std::all_of(regUpper.begin() + 1, regUpper.end(), [](unsigned char c) { return std::isdigit(c); })) {
            int n = std::stoi(regUpper.substr(1));
            return n >= 0 && n <= 15;
        }
        return false;
    }
    if (arch == "X86_64") {
        static const std::unordered_set<std::string> kX64 = {
            "RAX","RBX","RCX","RDX","RSI","RDI","RBP","RSP",
            "R8","R9","R10","R11","R12","R13","R14","R15",
            "EAX","EBX","ECX","EDX","ESI","EDI","EBP","ESP"
        };
        if (kX64.count(regUpper)) return true;
        if (regUpper.rfind("XMM", 0) == 0 && regUpper.size() >= 4 && std::isdigit(static_cast<unsigned char>(regUpper[3]))) {
            int n = std::stoi(regUpper.substr(3));
            return n >= 0 && n <= 15;
        }
        return false;
    }
    if (arch == "X86_32") {
        static const std::unordered_set<std::string> kX32 = {"EAX","EBX","ECX","EDX","ESI","EDI","EBP","ESP"};
        return kX32.count(regUpper) > 0;
    }
    if (arch == "RISCV64") {
        if (regUpper == "SP" || regUpper == "RA" || regUpper == "FP") return true;
        if (regUpper.size() >= 2 && (regUpper[0] == 'A' || regUpper[0] == 'T' || regUpper[0] == 'S')) {
            return std::all_of(regUpper.begin() + 1, regUpper.end(), [](unsigned char c) { return std::isdigit(c); });
        }
        return false;
    }
    return false;
}

inline std::string mapRegisterToTarget(const std::string& regUpper, const std::string& targetArch) {
    // Classify source register into: stack/link/simd/gpr32/gpr64 + index
    if (regUpper == "SP" || regUpper == "RSP" || regUpper == "ESP") {
        if (targetArch == "X86_64") return "RSP";
        if (targetArch == "X86_32") return "ESP";
        if (targetArch == "XTENSA") return "A1";
        return "SP";
    }
    if (regUpper == "LR" || regUpper == "X30" || regUpper == "R14" || regUpper == "RA") {
        if (targetArch == "ARM64") return "LR";
        if (targetArch == "THUMB") return "LR";
        if (targetArch == "RISCV64" || targetArch == "RISCV32") return "RA";
        if (targetArch == "XTENSA") return "A0";
        return ""; // x86 has no link register
    }

    // SIMD registers
    int simdIdx = -1;
    if ((regUpper[0] == 'V' || regUpper[0] == 'Q' || regUpper[0] == 'D' || regUpper[0] == 'S') &&
        regUpper.size() >= 2 && std::all_of(regUpper.begin() + 1, regUpper.end(), [](unsigned char c) { return std::isdigit(c); })) {
        simdIdx = std::stoi(regUpper.substr(1));
    } else if (regUpper.rfind("XMM", 0) == 0 && regUpper.size() >= 4) {
        simdIdx = std::stoi(regUpper.substr(3));
    }
    if (simdIdx >= 0) {
        if (targetArch == "ARM64" && simdIdx <= 31) return "V" + std::to_string(simdIdx);
        if (targetArch == "X86_64" && simdIdx <= 15) return "XMM" + std::to_string(simdIdx);
        return ""; // No equivalent SIMD on Thumb/Cortex-M0+ or XMM16+
    }

    // GPR index mapping (0..15)
    int gprIdx = -1;
    bool is32 = false;
    if ((regUpper[0] == 'X' || regUpper[0] == 'W') && regUpper.size() >= 2 &&
        std::all_of(regUpper.begin() + 1, regUpper.end(), [](unsigned char c) { return std::isdigit(c); })) {
        gprIdx = std::stoi(regUpper.substr(1));
        is32 = (regUpper[0] == 'W');
    } else if (regUpper[0] == 'R' && regUpper.size() >= 2 &&
               std::all_of(regUpper.begin() + 1, regUpper.end(), [](unsigned char c) { return std::isdigit(c); })) {
        gprIdx = std::stoi(regUpper.substr(1));
        is32 = true;
    } else {
        static const std::unordered_map<std::string, std::pair<int, bool>> kNamed = {
            {"RAX",{0,false}},{"RCX",{1,false}},{"RDX",{2,false}},{"RBX",{3,false}},
            {"RSI",{4,false}},{"RDI",{5,false}},{"R8",{6,false}},{"R9",{7,false}},
            {"R10",{8,false}},{"R11",{9,false}},{"R12",{10,false}},{"R13",{11,false}},
            {"R14",{12,false}},{"R15",{13,false}},
            {"EAX",{0,true}},{"ECX",{1,true}},{"EDX",{2,true}},{"EBX",{3,true}},
            {"ESI",{4,true}},{"EDI",{5,true}},
            {"A0",{0,false}},{"A1",{1,false}},{"A2",{2,false}},{"A3",{3,false}},
            {"A4",{4,false}},{"A5",{5,false}},{"A6",{6,false}},{"A7",{7,false}},
            {"T0",{8,false}},{"T1",{9,false}},{"T2",{10,false}},{"T3",{11,false}},
            {"T4",{12,false}},{"T5",{13,false}},{"T6",{14,false}},
            {"S0",{19,false}},{"S1",{20,false}},{"S2",{21,false}},{"S3",{22,false}}
        };
        auto it = kNamed.find(regUpper);
        if (it != kNamed.end()) { gprIdx = it->second.first; is32 = it->second.second; }
    }

    if (gprIdx < 0) return "";
    if (targetArch == "ARM64" && gprIdx <= 28) {
        return (is32 ? "W" : "X") + std::to_string(gprIdx);
    }
    if (targetArch == "THUMB") {
        if (gprIdx <= 12) return "R" + std::to_string(gprIdx);
        return "";
    }
    if (targetArch == "X86_64") {
        static const char* k64[] = {"RAX","RCX","RDX","RBX","RSI","RDI","R8","R9","R10","R11","R12","R13","R14","R15"};
        static const char* k32[] = {"EAX","ECX","EDX","EBX","ESI","EDI","R8D","R9D","R10D","R11D","R12D","R13D","R14D","R15D"};
        if (gprIdx <= 13) return is32 ? k32[gprIdx] : k64[gprIdx];
        if (gprIdx >= 19 && gprIdx <= 24) {
            static const char* kCallee64[] = {"RBX","R12","R13","R14","R15","RBP"};
            return kCallee64[gprIdx - 19];
        }
        return "";
    }
    if (targetArch == "X86_32") {
        static const char* k32[] = {"EAX","ECX","EDX","EBX","ESI","EDI"};
        if (gprIdx <= 5) return k32[gprIdx];
        return "";
    }
    if (targetArch == "RISCV64" || targetArch == "RISCV32") {
        if (gprIdx <= 7) return "A" + std::to_string(gprIdx);
        if (gprIdx <= 14) return "T" + std::to_string(gprIdx - 8);
        if (gprIdx >= 19 && gprIdx <= 28) return "S" + std::to_string(gprIdx - 19);
        return "";
    }
    if (targetArch == "XTENSA") {
        if (gprIdx <= 15) return "A" + std::to_string(gprIdx);
        return "";
    }
    return "";
}

inline std::vector<std::string> abiArgRegsForArch(const std::string& targetTriple, const std::string& archHint) {
    std::string a = toUpper(archHint.empty() ? targetTriple : archHint);
    if (a.find("XTENSA") != std::string::npos || a.find("ESP32") != std::string::npos) {
        return {"A2", "A3", "A4", "A5", "A6", "A7"};
    }
    if (a.find("THUMB") != std::string::npos || a.find("RP2040") != std::string::npos || a.find("STM32") != std::string::npos || a.find("CORTEX") != std::string::npos || a == "ARM") {
        return {"R0", "R1", "R2", "R3"};
    }
    if (a.find("X86_64") != std::string::npos || a.find("X64") != std::string::npos || a.find("AMD64") != std::string::npos) {
        return {"RDI", "RSI", "RDX", "RCX", "R8", "R9"};
    }
    if (a.find("RISCV") != std::string::npos) {
        return {"A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7"};
    }
    return {"X0", "X1", "X2", "X3", "X4", "X5", "X6", "X7"};
}

inline std::vector<std::string> scratchRegsForArch(const std::string& targetTriple, const std::string& archHint) {
    std::string a = toUpper(archHint.empty() ? targetTriple : archHint);
    if (a.find("XTENSA") != std::string::npos || a.find("ESP32") != std::string::npos) {
        return {"A8", "A9", "A10", "A11", "A12", "A13", "A14", "A15"};
    }
    if (a.find("THUMB") != std::string::npos || a.find("RP2040") != std::string::npos || a.find("STM32") != std::string::npos || a.find("CORTEX") != std::string::npos || a == "ARM") {
        return {"R12", "R4", "R5", "R6", "R7"};
    }
    if (a.find("X86_64") != std::string::npos || a.find("X64") != std::string::npos || a.find("AMD64") != std::string::npos) {
        return {"RAX", "R10", "R11", "R12", "R13", "R14", "R15"};
    }
    if (a.find("RISCV") != std::string::npos) {
        return {"T0", "T1", "T2", "T3", "T4", "T5", "T6"};
    }
    return {"X9", "X10", "X11", "X12", "X13", "X14", "X15", "X16", "X17"};
}

inline std::string mapLoomTypeToLasm(const std::string& ty) {
    std::string t = trim(ty);
    if (t.rfind("Pointer", 0) == 0) return "Pointer";
    if (t == "String") return "Pointer";
    if (t == "Boolean") return "Unsigned_8";
    return t;
}

inline bool fileHasInlineLasm(const fs::path& p) {
    std::ifstream in(p);
    if (!in.is_open()) return false;
    std::string line;
    while (std::getline(in, line)) {
        std::string t = stripComment(line);
        if (t.rfind("LASM Block ", 0) == 0 || t.rfind("Bitfield ", 0) == 0) return true;
    }
    return false;
}

struct ImportedLoomBlock {
    std::string name;
    std::vector<std::string> parameters;
    std::string result;
};

inline std::unordered_map<std::string, std::vector<ImportedLoomBlock>> collectLoomBlocksByModule(
    const std::vector<fs::path>& loomFiles) {
    std::unordered_map<std::string, std::vector<ImportedLoomBlock>> modules;
    for (const auto& file : loomFiles) {
        std::ifstream in(file);
        if (!in.is_open()) continue;
        std::string moduleName;
        ImportedLoomBlock block;
        std::string section;
        std::string line;
        bool inBlock = false;
        while (std::getline(in, line)) {
            const std::string text = stripComment(line);
            if (text.empty()) continue;
            if (!inBlock) {
                if (text.rfind("Module ", 0) == 0) {
                    std::istringstream header(text.substr(7));
                    header >> moduleName;
                    continue;
                }
                if (text.rfind("Block ", 0) != 0 || text.rfind("Block Global", 0) == 0) continue;
                std::istringstream header(text.substr(6));
                header >> block.name;
                if (block.name.empty()) continue;
                block.parameters.clear();
                block.result.clear();
                section.clear();
                inBlock = true;
                continue;
            }

            if (text == "End" || text == ("End " + block.name)) {
                modules[moduleName].push_back(block);
                inBlock = false;
                section.clear();
                continue;
            }
            if (text == "Takes") {
                section = "takes";
                continue;
            }
            if (text == "Produces") {
                section = "produces";
                continue;
            }
            if (text == "Implements" || text == "Declares" || text.rfind("Use ", 0) == 0) {
                section.clear();
                continue;
            }
            if (section == "takes") {
                const size_t colon = text.find(':');
                if (colon != std::string::npos) {
                    std::string type = trim(text.substr(colon + 1));
                    const size_t initializer = type.find('=');
                    if (initializer != std::string::npos) type = trim(type.substr(0, initializer));
                    block.parameters.push_back(mapLoomTypeToLasm(type));
                }
            } else if (section == "produces") {
                const std::string produced = text.rfind("Produces ", 0) == 0 ? trim(text.substr(9)) : text;
                block.result = mapLoomTypeToLasm(produced);
                section.clear();
            } else if (text.rfind("Produces ", 0) == 0) {
                block.result = mapLoomTypeToLasm(trim(text.substr(9)));
            }
        }
    }
    return modules;
}

inline void preprocessLoomSources(
    const std::vector<fs::path>& loomSources,
    const fs::path& workDir,
    const std::string& targetTriple,
    std::vector<fs::path>& outLoomSources,
    std::vector<fs::path>& outInlineLasmFiles) {
    bool anyInline = false;
    for (const auto& p : loomSources) {
        if (fileHasInlineLasm(p)) { anyInline = true; break; }
    }
    if (!anyInline) {
        outLoomSources = loomSources;
        return;
    }
    std::error_code ec;
    fs::create_directories(workDir, ec);
    auto records = collectRecordLayouts(loomSources);
    auto blocksByModule = collectLoomBlocksByModule(loomSources);

    for (size_t idx = 0; idx < loomSources.size(); ++idx) {
        const auto& src = loomSources[idx];
        if (!fileHasInlineLasm(src)) {
            outLoomSources.push_back(src);
            continue;
        }

        std::ifstream in(src);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(in, line)) lines.push_back(line);

        std::ostringstream shadowLoom;
        std::ostringstream emittedLasm;
        emittedLasm << "LASM Module " << src.stem().string() << "_inline_" << idx << "\n\n";
        bool hasAnyLasm = false;
        std::unordered_set<std::string> importedModules;
        for (const auto& sourceLine : lines) {
            const std::string text = stripComment(sourceLine);
            if (text.rfind("Import ", 0) != 0) continue;
            std::istringstream import(text.substr(7));
            std::string moduleName;
            import >> moduleName;
            if (!moduleName.empty()) importedModules.insert(moduleName);
        }
        for (const auto& moduleName : importedModules) {
            const auto module = blocksByModule.find(moduleName);
            if (module == blocksByModule.end()) continue;
            for (const auto& block : module->second) {
                emittedLasm << "Extern " << block.name << "(";
                for (size_t p = 0; p < block.parameters.size(); ++p) {
                    if (p) emittedLasm << ", ";
                    emittedLasm << block.parameters[p];
                }
                emittedLasm << ")";
                if (!block.result.empty()) {
                    std::string resTy = block.result;
                    size_t orPos = resTy.find(" or ");
                    if (orPos != std::string::npos) resTy = trim(resTy.substr(0, orPos));
                    emittedLasm << " Produces " << mapLoomTypeToLasm(resTy);
                }
                emittedLasm << "\n";
            }
        }

        for (size_t i = 0; i < lines.size(); ++i) {
            std::string t = stripComment(lines[i]);
            if (t.rfind("Bitfield ", 0) == 0) {
                hasAnyLasm = true;
                emittedLasm << lines[i] << "\n";
                shadowLoom << "\n";
                while (++i < lines.size()) {
                    emittedLasm << lines[i] << "\n";
                    shadowLoom << "\n";
                    std::string bt = stripComment(lines[i]);
                    if (bt == "End Bitfield" || bt == "End") break;
                }
                continue;
            }
            if (t.rfind("LASM Block ", 0) == 0) {
                hasAnyLasm = true;
                std::string rest = trim(t.substr(11));
                std::istringstream hss(rest);
                std::string blockName;
                hss >> blockName;
                std::string headerExtras;
                std::getline(hss, headerExtras);
                headerExtras = trim(headerExtras);

                std::string archHint;
                std::vector<std::string> headerClauses;
                if (!headerExtras.empty()) headerClauses.push_back(headerExtras);

                enum class Sec { None, Preserve, Takes, Produces, Declares, Register, Implements };
                Sec sec = Sec::None;
                struct Param { std::string name; std::string type; };
                std::vector<Param> takes;
                std::string producesType;
                std::vector<Param> declares;
                std::vector<std::string> rawRegisterLines;
                std::vector<std::string> implLines;
                std::vector<std::string> preserveLines;
                std::unordered_set<std::string> usedPhysRegs;

                while (++i < lines.size()) {
                    std::string st = stripComment(lines[i]);
                    if (st == ("End " + blockName) || st == "End") break;
                    if (st.empty()) {
                        if (sec == Sec::Implements) implLines.push_back("");
                        continue;
                    }
                    if (st.rfind("Architecture ", 0) == 0) {
                        archHint = trim(st.substr(13));
                        headerClauses.push_back(st);
                        continue;
                    }
                    if (st.rfind("ABI ", 0) == 0 || st == "Naked" || st == "Export" ||
                        st.rfind("Section ", 0) == 0 || st.rfind("Align ", 0) == 0 ||
                        st == "No_Spill" || st.rfind("Max_Instructions ", 0) == 0 ||
                        st == "Constant_Time") {
                        headerClauses.push_back(st);
                        continue;
                    }
                    if (st == "Preserve") { sec = Sec::Preserve; continue; }
                    if (st == "Takes") { sec = Sec::Takes; continue; }
                    if (st == "Produces") { sec = Sec::Produces; continue; }
                    if (st.rfind("Produces ", 0) == 0) {
                        producesType = trim(st.substr(9));
                        sec = Sec::None;
                        continue;
                    }
                    if (st == "Declares") { sec = Sec::Declares; continue; }
                    if (st == "Register" || st == "Registers") { sec = Sec::Register; continue; }
                    if (st == "Implements") { sec = Sec::Implements; continue; }

                    if (sec == Sec::Preserve) {
                        std::string targetArch = canonicalArchName(targetTriple, archHint);
                        std::string regUp = toUpper(st);
                        if (!isRegNativeToArch(regUp, targetArch)) {
                            std::string equiv = mapRegisterToTarget(regUp, targetArch);
                            if (equiv.empty()) {
                                throw std::runtime_error("error: Preserve register '" + st + "' has no equivalent on target '" + targetArch + "' in LASM Block '" + blockName + "'");
                            }
                            std::cerr << "warning[LASM008]: Preserve register '" << st << "' does not match target '"
                                      << targetArch << "' in LASM Block '" << blockName
                                      << "'; converting to equivalent '" << equiv << "'\n";
                            preserveLines.push_back(equiv);
                        } else {
                            preserveLines.push_back(st);
                        }
                    } else if (sec == Sec::Takes) {
                        size_t col = st.find(':');
                        if (col != std::string::npos) {
                            takes.push_back({trim(st.substr(0, col)), trim(st.substr(col + 1))});
                        }
                    } else if (sec == Sec::Produces) {
                        producesType = st;
                        sec = Sec::None;
                    } else if (sec == Sec::Declares) {
                        size_t col = st.find(':');
                        if (col != std::string::npos) {
                            declares.push_back({trim(st.substr(0, col)), trim(st.substr(col + 1))});
                        }
                    } else if (sec == Sec::Register) {
                        std::string targetArch = canonicalArchName(targetTriple, archHint);
                        size_t col = st.find(':');
                        if (col == std::string::npos) {
                            rawRegisterLines.push_back(st);
                        } else {
                            std::string lhs = trim(st.substr(0, col));
                            std::string rhs = trim(st.substr(col + 1));
                            std::istringstream lss(lhs);
                            std::string regTok, asKw, aliasTok;
                            lss >> regTok;
                            if (lss >> asKw && (asKw == "as" || asKw == "As")) {
                                lss >> aliasTok;
                            }
                            std::string regUp = toUpper(regTok);
                            std::string finalReg = regTok;
                            if (!isRegNativeToArch(regUp, targetArch)) {
                                std::string equiv = mapRegisterToTarget(regUp, targetArch);
                                if (equiv.empty()) {
                                    throw std::runtime_error("error: register '" + regTok + "' has no equivalent on target '" + targetArch + "' in LASM Block '" + blockName + "'");
                                }
                                std::cerr << "warning[LASM008]: register '" << regTok << "' does not match target '"
                                          << targetArch << "' in LASM Block '" << blockName
                                          << "'; converting to equivalent '" << equiv << "'\n";
                                finalReg = equiv;
                            }
                            std::string effectiveAlias = aliasTok.empty() ? regTok : aliasTok;
                            rawRegisterLines.push_back(finalReg + " as " + effectiveAlias + " : " + rhs);
                            usedPhysRegs.insert(toUpper(finalReg));
                        }
                    } else if (sec == Sec::Implements) {
                        implLines.push_back(resolveLayoutIntrinsics(lines[i], records));
                    }
                }

                // Emit shadow Extern Block in .loom
                shadowLoom << "Extern Block " << blockName << "\n";
                if (!takes.empty()) {
                    shadowLoom << "Takes\n";
                    for (const auto& p : takes) {
                        shadowLoom << "    " << p.name << " : " << p.type << "\n";
                    }
                }
                if (!producesType.empty()) {
                    shadowLoom << "Produces\n    " << producesType << "\n";
                }
                shadowLoom << "End " << blockName << "\n";

                // Emit lowered Block in .lasm
                std::string resolvedArch = canonicalArchName(targetTriple, archHint);
                emittedLasm << "Block " << blockName;
                if (archHint.empty() && !targetTriple.empty()) {
                    std::string tUpper = toUpper(targetTriple);
                    if (tUpper.find("THUMBV7EM") != std::string::npos || tUpper.find("STM32") != std::string::npos) {
                        emittedLasm << " Architecture STM32F411";
                    } else if (resolvedArch == "THUMB") {
                        emittedLasm << " Architecture RP2040";
                    } else if (resolvedArch == "X86_64") emittedLasm << " Architecture x86_64";
                    else if (resolvedArch == "X86_32") emittedLasm << " Architecture x86_32";
                    else if (resolvedArch == "RISCV64") emittedLasm << " Architecture RISCV64";
                    else emittedLasm << " Architecture ARM64";
                }
                for (const auto& hc : headerClauses) emittedLasm << " " << hc;
                emittedLasm << "\n";
                if (!preserveLines.empty()) {
                    emittedLasm << "Preserve\n";
                    for (const auto& pl : preserveLines) emittedLasm << "    " << pl << "\n";
                }

                auto argRegs = abiArgRegsForArch(targetTriple, archHint);
                auto scratchRegs = scratchRegsForArch(targetTriple, archHint);

                emittedLasm << "Registers\n";
                size_t argIdx = 0;
                for (const auto& p : takes) {
                    while (argIdx < argRegs.size() && usedPhysRegs.count(argRegs[argIdx])) argIdx++;
                    if (argIdx < argRegs.size()) {
                        usedPhysRegs.insert(argRegs[argIdx]);
                        emittedLasm << "    " << argRegs[argIdx++] << " as " << p.name << " : " << mapLoomTypeToLasm(p.type) << "\n";
                    }
                }
                for (const auto& rl : rawRegisterLines) {
                    emittedLasm << "    " << rl << "\n";
                }
                size_t scrIdx = 0;
                for (const auto& d : declares) {
                    while (scrIdx < scratchRegs.size() && usedPhysRegs.count(scratchRegs[scrIdx])) scrIdx++;
                    std::string sreg = (scrIdx < scratchRegs.size()) ? scratchRegs[scrIdx++] : ("X" + std::to_string(9 + scrIdx++));
                    usedPhysRegs.insert(sreg);
                    emittedLasm << "    " << sreg << " as " << d.name << " : Scratch " << mapLoomTypeToLasm(d.type) << "\n";
                }
                emittedLasm << "Implements\n";
                for (const auto& il : implLines) {
                    emittedLasm << il << "\n";
                }
                emittedLasm << "End " << blockName << "\n\n";
                continue;
            }
            shadowLoom << lines[i] << "\n";
        }

        fs::path shadowPath = workDir / (src.stem().string() + "_" + std::to_string(idx) + "_shadow.loom");
        std::ofstream sout(shadowPath);
        sout << shadowLoom.str();
        outLoomSources.push_back(shadowPath);

        if (hasAnyLasm) {
            fs::path lasmPath = workDir / (src.stem().string() + "_" + std::to_string(idx) + "_inline.lasm");
            std::ofstream lout(lasmPath);
            lout << emittedLasm.str();
            outInlineLasmFiles.push_back(lasmPath);
        }
    }
}

} // namespace loom_inline
