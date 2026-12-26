#pragma once

#include <cstddef>
#include <unordered_set>

namespace loom {

struct Expr;
struct Stmt;

struct ProofStats {
    std::size_t intervalProven = 0;
    std::size_t z3Proven = 0;
    std::size_t cacheHits = 0;
    std::size_t trustCount = 0;
};

struct ProofRegistry {
    std::unordered_set<const Expr*> provenSafeExprs;
    std::unordered_set<const Stmt*> provenSafeStmts;
    ProofStats stats;

    void markSafe(const Expr* e) {
        if (e) provenSafeExprs.insert(e);
    }
    void markSafe(const Stmt* s) {
        if (s) provenSafeStmts.insert(s);
    }
    bool isSafe(const Expr* e) const {
        return e && provenSafeExprs.count(e) > 0;
    }
    bool isSafe(const Stmt* s) const {
        return s && provenSafeStmts.count(s) > 0;
    }
};

} // namespace loom
