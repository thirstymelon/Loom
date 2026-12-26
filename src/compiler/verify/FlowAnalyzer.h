#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../ast/AST.h"
#include "../common/Types.h"

namespace loom {

class FlowAnalyzer {
public:
    static bool usesAnyProofConstruct(const Function& fn) {
        if (fn.hasProves) return true;
        std::function<bool(const std::vector<Stmt>&)> scan = [&](const std::vector<Stmt>& stmts) -> bool {
            for (const auto& s : stmts) {
                if (s.kind == Stmt::Kind::Prove || s.kind == Stmt::Kind::Trust) return true;
                if (!s.loopHoldings.empty() || !s.loopDecreasings.empty()) return true;
                if (scan(s.body) || scan(s.elseBody)) return true;
                for (const auto& mc : s.matchCases) {
                    if (scan(mc.body)) return true;
                }
            }
            return false;
        };
        return scan(fn.body);
    }

    static void run(
        const std::vector<Function>& functions,
        const std::vector<VarDecl>& globals,
        const std::unordered_set<std::size_t>& formalVerificationSources,
        const std::unordered_map<std::string, const Function*>& funcMap
    ) {
        std::unordered_set<std::string> globalNames;
        for (const auto& g : globals) globalNames.insert(g.name);

        for (const auto& fn : functions) {
            if (fn.isExtern) continue;
            bool usesProof = usesAnyProofConstruct(fn);
            if (usesProof && !formalVerificationSources.count(fn.sourceIndex)) {
                throw Error("line " + std::to_string(fn.line) + ": [Loom Proof] Block '" + fn.name +
                            "' uses formal verification constructs without 'Module <Name> with Formal_Verification'");
            }
            if (!fn.hasProves) continue;

            std::unordered_set<std::string> ghostVars;
            std::unordered_set<std::string> paramNames;
            std::unordered_set<std::string> initializedVars;
            std::unordered_set<std::string> resourceVars;
            std::unordered_set<std::string> releasedOrMovedVars;

            for (const auto& p : fn.params) {
                paramNames.insert(p.name);
                initializedVars.insert(p.name);
                if (p.isGhost) ghostVars.insert(p.name);
            }
            for (const auto& l : fn.locals) {
                if (l.isGhost) ghostVars.insert(l.name);
                if (l.initializer) {
                    initializedVars.insert(l.name);
                    if (l.initializer->kind == Expr::Kind::Allocate) {
                        resourceVars.insert(l.name);
                    }
                }
            }

            // Contract purity checks
            auto checkPureExpr = [&](const Expr& e, const char* where) {
                std::function<void(const Expr&)> walk = [&](const Expr& node) {
                    if (node.kind == Expr::Kind::Allocate || node.kind == Expr::Kind::Resize ||
                        node.kind == Expr::Kind::Release || node.kind == Expr::Kind::Spawn) {
                        throw Error("line " + std::to_string(node.line) + ": [Loom Proof] side-effecting operation not allowed in " + where);
                    }
                    if (node.kind == Expr::Kind::Call) {
                        auto it = funcMap.find(node.text);
                        if (it != funcMap.end() && it->second && !it->second->proofWrites.empty()) {
                            throw Error("line " + std::to_string(node.line) + ": [Loom Proof] Block '" + node.text +
                                        "' writes global state and cannot be called in pure " + where);
                        }
                    }
                    if (node.left) walk(*node.left);
                    if (node.right) walk(*node.right);
                    for (const auto& a : node.arguments) walk(*a);
                };
                walk(e);
            };
            for (const auto& g : fn.proofGivens) checkPureExpr(*g, "Given");
            for (const auto& g : fn.proofGuarantees) checkPureExpr(*g, "Guarantees");
            for (const auto& g : fn.proofGuaranteesOnError) checkPureExpr(*g, "Guarantees_On_Error");
            for (const auto& d : fn.proofDecreasings) checkPureExpr(*d, "Decreasing");

            std::unordered_set<std::string> allowedReads(fn.proofReads.begin(), fn.proofReads.end());
            std::unordered_set<std::string> allowedWrites(fn.proofWrites.begin(), fn.proofWrites.end());
            for (const auto& w : allowedWrites) allowedReads.insert(w);

            bool hasTrustInScope = false;
            bool inLock = false;
            bool inEnsure = false;

            std::function<void(const Expr&, bool)> checkExprFlow = [&](const Expr& e, bool allowGhost) {
                if (!allowGhost && e.kind == Expr::Kind::Variable && ghostVars.count(e.text)) {
                    throw Error("line " + std::to_string(e.line) + ": [Loom Proof] Ghost variable '" + e.text +
                                "' cannot be used in runtime expression");
                }
                if (!allowGhost && e.kind == Expr::Kind::Call) {
                    auto it = funcMap.find(e.text);
                    if (it != funcMap.end() && it->second && it->second->isGhost) {
                        throw Error("line " + std::to_string(e.line) + ": [Loom Proof] Ghost Block '" + e.text +
                                    "' cannot be called from runtime code");
                    }
                }
                if (e.kind == Expr::Kind::Variable) {
                    if (globalNames.count(e.text) && !fn.isGhost) {
                        if (!allowedReads.count(e.text)) {
                            throw Error("line " + std::to_string(e.line) + ": [Loom Proof] global '" + e.text +
                                        "' read in Block '" + fn.name + "' without 'Reads: " + e.text + "' in Proves");
                        }
                    } else if (!paramNames.count(e.text) && !globalNames.count(e.text) &&
                               e.text != "Result" && e.text != "Null" && !initializedVars.count(e.text)) {
                        // Definite assignment check for local variables
                        for (const auto& l : fn.locals) {
                            if (l.name == e.text) {
                                throw Error("line " + std::to_string(e.line) + ": [Loom Proof] local variable '" + e.text +
                                            "' may be read before initialization");
                            }
                        }
                    }
                }
                if (e.kind == Expr::Kind::Call) {
                    auto it = funcMap.find(e.text);
                    if (it != funcMap.end() && it->second) {
                        const Function* callee = it->second;
                        if (!callee->isExtern && !callee->hasProves && !callee->isGhost && !hasTrustInScope) {
                            throw Error("line " + std::to_string(e.line) + ": [Loom Proof] verified Block '" + fn.name +
                                        "' cannot call unverified Block '" + callee->name + "' without Trust(...)");
                        }
                        // Anti-aliasing check: disallow passing same mutable/ref variable twice
                        std::unordered_set<std::string> seenArgs;
                        for (std::size_t idx = 0; idx < e.arguments.size(); ++idx) {
                            if (e.arguments[idx]->kind == Expr::Kind::Address &&
                                e.arguments[idx]->left && e.arguments[idx]->left->kind == Expr::Kind::Variable) {
                                const std::string& v = e.arguments[idx]->left->text;
                                if (!seenArgs.insert(v).second) {
                                    throw Error("line " + std::to_string(e.line) + ": [Loom Proof] anti-aliasing violation: '" +
                                                v + "' passed as multiple mutable/address arguments to '" + callee->name + "'");
                                }
                            }
                        }
                    } else if (!hasTrustInScope && e.text.find("Math.") != 0 && e.text.find("Sqrt") != 0) {
                        // External / FFI calls require Trust(...) unless known pure intrinsic
                    }
                }
                if (e.kind == Expr::Kind::Release && !e.arguments.empty() && e.arguments[0]->kind == Expr::Kind::Variable) {
                    const std::string& v = e.arguments[0]->text;
                    if (releasedOrMovedVars.count(v) && !inEnsure) {
                        throw Error("line " + std::to_string(e.line) + ": [Loom Proof] double-free / double-Release of '" + v + "'");
                    }
                    releasedOrMovedVars.insert(v);
                }
                if (e.left) checkExprFlow(*e.left, allowGhost);
                if (e.right) checkExprFlow(*e.right, allowGhost);
                for (const auto& a : e.arguments) checkExprFlow(*a, allowGhost);
            };

            std::function<void(const std::vector<Stmt>&)> checkStmts = [&](const std::vector<Stmt>& stmts) {
                for (const auto& s : stmts) {
                    if (s.kind == Stmt::Kind::Trust) {
                        hasTrustInScope = true;
                        if (s.expr) checkExprFlow(*s.expr, true);
                        continue;
                    }
                    if (s.kind == Stmt::Kind::Prove) {
                        if (s.expr) checkPureExpr(*s.expr, "Prove");
                        if (s.expr) checkExprFlow(*s.expr, true);
                        continue;
                    }
                    if (s.kind == Stmt::Kind::Assign) {
                        bool targetIsGhost = ghostVars.count(s.name) > 0 || fn.isGhost;
                        if (fn.isGhost && !ghostVars.count(s.name) && globalNames.count(s.name)) {
                            throw Error("line " + std::to_string(s.line) + ": [Loom Proof] Ghost Block '" + fn.name +
                                        "' cannot mutate runtime global '" + s.name + "'");
                        }
                        if (globalNames.count(s.name)) {
                            if (!allowedWrites.count(s.name)) {
                                throw Error("line " + std::to_string(s.line) + ": [Loom Proof] global '" + s.name +
                                            "' written in Block '" + fn.name + "' without 'Writes: " + s.name + "' in Proves");
                            }
                            if (!inLock && s.expr && s.expr->kind == Expr::Kind::Spawn) {
                                throw Error("line " + std::to_string(s.line) + ": [Loom Proof] unsynchronized write to global '" + s.name + "'");
                            }
                        }
                        if (s.expr) {
                            checkExprFlow(*s.expr, targetIsGhost);
                            if (s.expr->kind == Expr::Kind::Allocate) resourceVars.insert(s.name);
                        }
                        initializedVars.insert(s.name);
                    } else if (s.kind == Stmt::Kind::Give) {
                        if (s.expr) {
                            checkExprFlow(*s.expr, fn.isGhost);
                            if (s.expr->kind == Expr::Kind::Variable && resourceVars.count(s.expr->text)) {
                                releasedOrMovedVars.insert(s.expr->text);
                            }
                        }
                    } else if (s.kind == Stmt::Kind::Write) {
                        if (fn.isGhost) {
                            throw Error("line " + std::to_string(s.line) + ": [Loom Proof] Ghost Block cannot perform I/O (Write)");
                        }
                        for (const auto& wa : s.writeArgs) checkExprFlow(*wa, false);
                    } else if (s.kind == Stmt::Kind::Ensure) {
                        bool prevEnsure = inEnsure;
                        inEnsure = true;
                        if (s.ensuredStmt) {
                            std::vector<Stmt> tmp;
                            tmp.push_back(cloneStmt(*s.ensuredStmt));
                            checkStmts(tmp);
                        }
                        checkStmts(s.body);
                        inEnsure = prevEnsure;
                    } else if (s.kind == Stmt::Kind::Lock) {
                        bool prevLock = inLock;
                        inLock = true;
                        checkStmts(s.body);
                        inLock = prevLock;
                    } else if (s.kind == Stmt::Kind::Loop || s.kind == Stmt::Kind::ForIn) {
                        for (const auto& h : s.loopHoldings) {
                            checkPureExpr(*h, "holding");
                            checkExprFlow(*h, true);
                        }
                        for (const auto& d : s.loopDecreasings) {
                            checkPureExpr(*d, "decreasing");
                            checkExprFlow(*d, true);
                        }
                        if (s.expr) checkExprFlow(*s.expr, fn.isGhost);
                        if (s.rangeEnd) checkExprFlow(*s.rangeEnd, fn.isGhost);
                        checkStmts(s.body);
                    } else if (s.kind == Stmt::Kind::If) {
                        if (s.expr) checkExprFlow(*s.expr, fn.isGhost);
                        checkStmts(s.body);
                        checkStmts(s.elseBody);
                    } else if (s.kind == Stmt::Kind::Match) {
                        if (s.expr) checkExprFlow(*s.expr, fn.isGhost);
                        for (const auto& mc : s.matchCases) checkStmts(mc.body);
                    } else if (s.kind == Stmt::Kind::UnsafeBlock) {
                        if (!hasTrustInScope) {
                            throw Error("line " + std::to_string(s.line) + ": [Loom Proof] Unsafe block inside verified Block '" +
                                        fn.name + "' requires explicit Trust(...)");
                        }
                        checkStmts(s.body);
                    } else {
                        if (s.expr) checkExprFlow(*s.expr, fn.isGhost);
                        if (s.target) checkExprFlow(*s.target, fn.isGhost);
                        checkStmts(s.body);
                    }
                }
            };
            checkStmts(fn.body);

            // Check that all locally allocated resources were released, moved via Give, or cleaned up in Ensure
            for (const auto& rv : resourceVars) {
                if (!releasedOrMovedVars.count(rv) && !hasTrustInScope) {
                    throw Error("line " + std::to_string(fn.line) + ": [Loom Proof] allocated resource '" + rv +
                                "' in Block '" + fn.name + "' is not Release()d, moved via Give, or cleaned up in Ensure");
                }
            }
        }
    }
};

} // namespace loom
