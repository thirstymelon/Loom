#pragma once

#include <cstddef>
#include <fstream>
#include <string>
#include <vector>

#include "ProofRegistry.h"

namespace loom {

struct TrustAuditEntry {
    std::string blockName;
    int line = 0;
    std::string condition;
};

struct VerifiedBlockCert {
    std::string name;
    int line = 0;
    std::size_t vcCount = 0;
    bool passed = true;
};

struct ProofCertificate {
    std::vector<VerifiedBlockCert> blocks;
    std::vector<TrustAuditEntry> trusts;

    static std::string jsonEscape(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\n') out += "\\n";
            else out.push_back(c);
        }
        return out;
    }

    void writeJson(const std::string& path, const ProofStats& stats, std::size_t elidedTraps) const {
        if (blocks.empty()) return;
        std::ofstream out(path, std::ios::trunc);
        if (!out) return;
        out << "{\n";
        out << "  \"verifier\": \"Loom Proof (Hybrid Interval + Z3 SMT)\",\n";
        out << "  \"summary\": {\n";
        out << "    \"verified_blocks\": " << blocks.size() << ",\n";
        out << "    \"interval_discharged\": " << stats.intervalProven << ",\n";
        out << "    \"z3_discharged\": " << stats.z3Proven << ",\n";
        out << "    \"cache_hits\": " << stats.cacheHits << ",\n";
        out << "    \"trust_assumptions\": " << trusts.size() << ",\n";
        out << "    \"elided_runtime_traps\": " << elidedTraps << "\n";
        out << "  },\n";
        out << "  \"blocks\": [\n";
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            out << "    {\"name\": \"" << jsonEscape(blocks[i].name)
                << "\", \"line\": " << blocks[i].line
                << ", \"vcs\": " << blocks[i].vcCount
                << ", \"status\": \"" << (blocks[i].passed ? "PROVEN" : "FAILED") << "\"}"
                << (i + 1 < blocks.size() ? "," : "") << "\n";
        }
        out << "  ],\n";
        out << "  \"trust_audit\": [\n";
        for (std::size_t i = 0; i < trusts.size(); ++i) {
            out << "    {\"block\": \"" << jsonEscape(trusts[i].blockName)
                << "\", \"line\": " << trusts[i].line
                << ", \"assumption\": \"" << jsonEscape(trusts[i].condition) << "\"}"
                << (i + 1 < trusts.size() ? "," : "") << "\n";
        }
        out << "  ]\n";
        out << "}\n";
    }
};

} // namespace loom
