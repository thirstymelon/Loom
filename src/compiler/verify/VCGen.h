#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

#include "../ast/AST.h"
#include "../common/Types.h"
#include "ProofCertificate.h"
#include "ProofRegistry.h"
#include "SMTSolver.h"

namespace loom {

struct SimpleInterval {
    bool known = false;
    std::int64_t lo = 0;
    std::int64_t hi = 0;
};

class VCGen {
public:
    static bool typeBitBounds(const Type& t, std::int64_t& outMin, std::int64_t& outMax) {
        if (t.hasRange && !t.rangeIsFloat) {
            outMin = static_cast<std::int64_t>(t.rangeMinI);
            outMax = static_cast<std::int64_t>(t.rangeMaxI);
            return true;
        }
        if (t.kind == TypeKind::Signed) {
            if (t.bits == 8) { outMin = -128; outMax = 127; return true; }
            if (t.bits == 16) { outMin = -32768; outMax = 32767; return true; }
            if (t.bits == 32) { outMin = -2147483648LL; outMax = 2147483647LL; return true; }
            if (t.bits == 64) { outMin = std::numeric_limits<std::int64_t>::min(); outMax = std::numeric_limits<std::int64_t>::max(); return true; }
        }
        if (t.kind == TypeKind::Unsigned) {
            if (t.bits == 8) { outMin = 0; outMax = 255; return true; }
            if (t.bits == 16) { outMin = 0; outMax = 65535; return true; }
            if (t.bits == 32) { outMin = 0; outMax = 4294967295LL; return true; }
            if (t.bits == 64) { outMin = 0; outMax = std::numeric_limits<std::int64_t>::max(); return true; }
        }
        return false;
    }

    static int typeBitWidth(const Type& t) {
        return t.bits ? static_cast<int>(t.bits) : 64;
    }

    static void run(
        const std::vector<Function>& functions,
        const std::vector<VarDecl>& globals,
        const std::vector<RecordDecl>& records,
        const std::unordered_map<std::string, const Function*>& funcMap,
        const std::function<Type(const Expr&, const std::unordered_map<std::string, Type>&)>& inferType,
        const std::function<SimpleInterval(const Expr&, const std::unordered_map<std::string, Type>&)>& fastInterval,
        ProofRegistry& registry
    ) {
        SMTSolver smt;
        ProofCertificate cert;
        std::unordered_map<std::string, const RecordDecl*> recordMap;
        for (const auto& r : records) recordMap[r.name] = &r;

        for (const auto& fn : functions) {
            if (fn.isExtern || !fn.hasProves) continue;
            std::size_t beforeVCs = registry.stats.intervalProven + registry.stats.z3Proven + registry.stats.cacheHits;
            verifyFunction(fn, globals, recordMap, funcMap, inferType, fastInterval, registry, smt, cert);
            std::size_t afterVCs = registry.stats.intervalProven + registry.stats.z3Proven + registry.stats.cacheHits;
            cert.blocks.push_back({fn.name, fn.line, afterVCs - beforeVCs, true});
        }
        cert.writeJson(".loom_cert.json", registry.stats, registry.provenSafeExprs.size());
    }

private:
    static void verifyFunction(
        const Function& fn,
        const std::vector<VarDecl>& globals,
        const std::unordered_map<std::string, const RecordDecl*>& recordMap,
        const std::unordered_map<std::string, const Function*>& funcMap,
        const std::function<Type(const Expr&, const std::unordered_map<std::string, Type>&)>& inferType,
        const std::function<SimpleInterval(const Expr&, const std::unordered_map<std::string, Type>&)>& fastInterval,
        ProofRegistry& registry,
        SMTSolver& smt,
        ProofCertificate& cert
    ) {
#ifdef LOOM_HAS_Z3
        SMTSolver::Z3Env z3env;
        std::unordered_map<std::string, z3::expr> env;
        std::unordered_map<std::string, z3::expr> oldEnv;
        std::unordered_map<std::string, std::string> baseNames;
        std::unordered_map<std::string, Type> typeEnv;
        std::vector<z3::expr> assumptions;
        int ssaCounter = 0;

        auto bindVar = [&](const std::string& name, const Type& t, bool isInitial = false) {
            typeEnv[name] = t;
            baseNames[name] = name;
            std::string smtId = isInitial ? name : (name + "_" + std::to_string(++ssaCounter));
            z3::expr v = (t.kind == TypeKind::Boolean) ? z3env.boolConst(smtId) : z3env.intConst(smtId);
            env.insert_or_assign(name, v);
            if (isInitial) oldEnv.insert_or_assign(name, v);

            std::int64_t lo = 0, hi = 0;
            if (typeBitBounds(t, lo, hi)) {
                assumptions.push_back(z3env.toInt(v) >= z3env.ctx.int_val(lo));
                assumptions.push_back(z3env.toInt(v) <= z3env.ctx.int_val(hi));
            }
            if (t.kind == TypeKind::Slice || t.kind == TypeKind::Array || t.kind == TypeKind::String) {
                if (t.kind == TypeKind::Array && t.arraySize > 0) {
                    assumptions.push_back(z3env.lenConst(name) == z3env.ctx.int_val(t.arraySize));
                } else {
                    assumptions.push_back(z3env.lenConst(name) >= 0);
                }
                if (t.pointeeType) {
                    std::int64_t elo = 0, ehi = 0;
                    if (typeBitBounds(*t.pointeeType, elo, ehi)) {
                        z3::expr idxVar = z3env.ctx.int_const(("__el_" + name).c_str());
                        z3::expr elem = z3::select(z3env.arrConst(name), idxVar);
                        assumptions.push_back(z3::forall(idxVar, elem >= z3env.ctx.int_val(elo) && elem <= z3env.ctx.int_val(ehi)));
                    }
                }
            }
            if (t.kind == TypeKind::Record) {
                auto rit = recordMap.find(t.name);
                if (rit != recordMap.end() && rit->second) {
                    for (const auto& inv : rit->second->invariants) {
                        assumptions.push_back(z3env.toBool(z3env.encodeExpr(*inv, env, oldEnv, baseNames)));
                    }
                }
            }
        };

        for (const auto& g : globals) bindVar(g.name, g.type, true);
        for (const auto& p : fn.params) bindVar(p.name, p.type, true);
        for (const auto& g : fn.proofGivens) {
            assumptions.push_back(z3env.toBool(z3env.encodeExpr(*g, env, oldEnv, baseNames)));
        }

        auto proveGoal = [&](const std::string& desc, int line, const z3::expr& goal, const Expr* markExpr = nullptr) {
            std::string err;
            if (!smt.checkVC(desc, line, fn.name, registry.stats, z3env, assumptions, goal, err)) {
                throw Error(err);
            }
            if (markExpr) registry.markSafe(markExpr);
        };

        // Check AoRTE on expressions
        std::function<void(const Expr&)> checkExprVCs = [&](const Expr& e) {
            if (e.kind == Expr::Kind::Quantifier && e.left && e.right && !e.arguments.empty()) {
                checkExprVCs(*e.left);
                checkExprVCs(*e.right);
                auto savedEnv = env;
                auto savedTypeEnv = typeEnv;
                std::size_t savedAssumpSize = assumptions.size();
                z3::expr k = z3env.ctx.int_const(e.qualifier.c_str());
                z3::expr lo = z3env.toInt(z3env.encodeExpr(*e.left, env, oldEnv, baseNames));
                z3::expr hi = z3env.toInt(z3env.encodeExpr(*e.right, env, oldEnv, baseNames));
                env.insert_or_assign(e.qualifier, k);
                typeEnv[e.qualifier] = Type::signedInt(64);
                assumptions.push_back(k >= lo && k <= hi);
                checkExprVCs(*e.arguments[0]);
                while (assumptions.size() > savedAssumpSize) assumptions.pop_back();
                env = savedEnv;
                typeEnv = savedTypeEnv;
                return;
            }
            if (e.left) checkExprVCs(*e.left);
            if (e.right) checkExprVCs(*e.right);
            for (const auto& a : e.arguments) checkExprVCs(*a);

            Type exprT = inferType(e, typeEnv);

            if (e.kind == Expr::Kind::Binary) {
                if ((e.text == "/" || e.text == "%" || e.text == "mod") && e.right) {
                    auto iv = fastInterval(*e.right, typeEnv);
                    if (iv.known && (iv.lo > 0 || iv.hi < 0)) {
                        registry.stats.intervalProven++;
                        registry.markSafe(&e);
                    } else {
                        z3::expr r = z3env.toInt(z3env.encodeExpr(*e.right, env, oldEnv, baseNames));
                        proveGoal("division/modulo by zero", e.line, r != 0, &e);
                    }
                    if (e.text == "/" && exprT.kind == TypeKind::Signed && e.left && e.right) {
                        std::int64_t lo = 0, hi = 0;
                        if (typeBitBounds(exprT, lo, hi)) {
                            z3::expr l = z3env.toInt(z3env.encodeExpr(*e.left, env, oldEnv, baseNames));
                            z3::expr r = z3env.toInt(z3env.encodeExpr(*e.right, env, oldEnv, baseNames));
                            proveGoal("signed division overflow (MIN / -1)", e.line, !(l == z3env.ctx.int_val(lo) && r == -1));
                        }
                    }
                } else if (!e.isWrapping && (e.text == "+" || e.text == "-" || e.text == "*") && exprT.integer() &&
                           !(e.text == "+" && e.left && inferType(*e.left, typeEnv).kind == TypeKind::Text)) {
                    std::int64_t lo = 0, hi = 0;
                    if (typeBitBounds(exprT, lo, hi)) {
                        auto iv = fastInterval(e, typeEnv);
                        if (iv.known && iv.lo >= lo && iv.hi <= hi) {
                            registry.stats.intervalProven++;
                            registry.markSafe(&e);
                        } else {
                            z3::expr val = z3env.toInt(z3env.encodeExpr(e, env, oldEnv, baseNames));
                            proveGoal("integer overflow in '" + e.text + "'", e.line,
                                      val >= z3env.ctx.int_val(lo) && val <= z3env.ctx.int_val(hi), &e);
                        }
                    }
                } else if ((e.text == "lsl" || e.text == "lsr") && e.right) {
                    int w = typeBitWidth(exprT);
                    z3::expr r = z3env.toInt(z3env.encodeExpr(*e.right, env, oldEnv, baseNames));
                    proveGoal("bit-shift amount out of range [0, " + std::to_string(w - 1) + "]", e.line,
                              r >= 0 && r < w, &e);
                }
            } else if (e.kind == Expr::Kind::Index && e.left && e.right) {
                z3::expr idx = z3env.toInt(z3env.encodeExpr(*e.right, env, oldEnv, baseNames));
                if (e.left->kind == Expr::Kind::Variable) {
                    z3::expr len = z3env.lenConst(e.left->text);
                    proveGoal("array/slice index out of bounds on '" + e.left->text + "' (1-based: 1..Length)", e.line,
                              idx >= 1 && idx <= len, &e);
                }
            } else if (e.kind == Expr::Kind::Deref && e.left) {
                if (e.left->kind == Expr::Kind::Variable) {
                    proveGoal("possible null pointer dereference on '" + e.left->text + "'", e.line,
                              z3env.nonNullConst(e.left->text), &e);
                }
            } else if (e.kind == Expr::Kind::Cast && e.left) {
                std::int64_t lo = 0, hi = 0;
                if (typeBitBounds(e.targetType, lo, hi)) {
                    Type srcT = inferType(*e.left, typeEnv);
                    std::int64_t slo = 0, shi = 0;
                    if (typeBitBounds(srcT, slo, shi) && slo >= lo && shi <= hi) {
                        registry.stats.intervalProven++;
                        registry.markSafe(&e);
                    } else {
                        auto iv = fastInterval(*e.left, typeEnv);
                        if (iv.known && iv.lo >= lo && iv.hi <= hi) {
                            registry.stats.intervalProven++;
                            registry.markSafe(&e);
                        } else {
                            z3::expr src = z3env.toInt(z3env.encodeExpr(*e.left, env, oldEnv, baseNames));
                            proveGoal("narrowing cast 'as' value out of target range", e.line,
                                      src >= z3env.ctx.int_val(lo) && src <= z3env.ctx.int_val(hi), &e);
                        }
                    }
                }
            } else if (e.kind == Expr::Kind::Call) {
                std::int64_t rlo = 0, rhi = 0;
                if (typeBitBounds(exprT, rlo, rhi)) {
                    z3::expr callRes = z3env.toInt(z3env.encodeExpr(e, env, oldEnv, baseNames));
                    assumptions.push_back(callRes >= z3env.ctx.int_val(rlo) && callRes <= z3env.ctx.int_val(rhi));
                }
                if ((e.text == "Sqrt" || e.text == "Math.Sqrt") && e.arguments.size() == 1) {
                    z3::expr arg = z3env.toInt(z3env.encodeExpr(*e.arguments[0], env, oldEnv, baseNames));
                    proveGoal("domain check for Sqrt (argument must be >= 0)", e.line, arg >= 0, &e);
                }
                auto it = funcMap.find(e.text);
                if (it != funcMap.end() && it->second && it->second->hasProves) {
                    const Function* callee = it->second;
                    std::unordered_map<std::string, z3::expr> callEnv = env;
                    for (std::size_t i = 0; i < callee->params.size() && i < e.arguments.size(); ++i) {
                        callEnv.insert_or_assign(callee->params[i].name,
                                                 z3env.encodeExpr(*e.arguments[i], env, oldEnv, baseNames));
                    }
                    for (const auto& g : callee->proofGivens) {
                        z3::expr req = z3env.toBool(z3env.encodeExpr(*g, callEnv, callEnv, baseNames));
                        proveGoal("precondition 'Given' of '" + callee->name + "'", e.line, req, &e);
                    }
                }
            }
        };

        // Initialize locals
        for (const auto& l : fn.locals) {
            if (l.initializer) checkExprVCs(*l.initializer);
            bindVar(l.name, l.type, false);
            if (l.initializer) {
                z3::expr initVal = z3env.encodeExpr(*l.initializer, env, oldEnv, baseNames);
                assumptions.push_back(env.at(l.name) == initVal);
                std::int64_t lo = 0, hi = 0;
                if (typeBitBounds(l.type, lo, hi)) {
                    proveGoal("range check on initializer of '" + l.name + "'", l.line,
                              z3env.toInt(initVal) >= z3env.ctx.int_val(lo) &&
                              z3env.toInt(initVal) <= z3env.ctx.int_val(hi), l.initializer.get());
                }
            }
        }

        std::vector<const Stmt*> activeEnsures;

        std::function<void(const std::vector<Stmt>&)> walkStmts = [&](const std::vector<Stmt>& stmts) {
            std::size_t ensureBase = activeEnsures.size();
            auto runActiveEnsures = [&]() {
                if (activeEnsures.empty()) return;
                std::vector<const Stmt*> savedEnsures = std::move(activeEnsures);
                activeEnsures.clear();
                for (auto it = savedEnsures.rbegin(); it != savedEnsures.rend(); ++it) {
                    const Stmt* es = *it;
                    if (es->ensuredStmt) {
                        std::vector<Stmt> tmp;
                        tmp.push_back(cloneStmt(*es->ensuredStmt));
                        walkStmts(tmp);
                    }
                    walkStmts(es->body);
                }
                activeEnsures = std::move(savedEnsures);
            };

            for (const auto& s : stmts) {
                if (s.kind == Stmt::Kind::Ensure) {
                    activeEnsures.push_back(&s);
                    continue;
                }
                if (s.kind == Stmt::Kind::Trust) {
                    registry.stats.trustCount++;
                    cert.trusts.push_back({fn.name, s.line, s.expr ? s.expr->text : "Trust"});
                    if (s.expr) {
                        assumptions.push_back(z3env.toBool(z3env.encodeExpr(*s.expr, env, oldEnv, baseNames)));
                    }
                    continue;
                }
                if (s.kind == Stmt::Kind::Prove) {
                    if (s.expr) {
                        checkExprVCs(*s.expr);
                        z3::expr goal = z3env.toBool(z3env.encodeExpr(*s.expr, env, oldEnv, baseNames));
                        proveGoal("Prove(...) assertion", s.line, goal, s.expr.get());
                        assumptions.push_back(goal);
                    }
                    continue;
                }
                if (s.kind == Stmt::Kind::Assign) {
                    if (s.expr) {
                        checkExprVCs(*s.expr);
                        z3::expr rhs = z3env.encodeExpr(*s.expr, env, oldEnv, baseNames);
                        if (typeEnv.count(s.name)) {
                            std::int64_t lo = 0, hi = 0;
                            if (typeBitBounds(typeEnv[s.name], lo, hi)) {
                                proveGoal("range check on assignment to '" + s.name + "'", s.line,
                                          z3env.toInt(rhs) >= z3env.ctx.int_val(lo) &&
                                          z3env.toInt(rhs) <= z3env.ctx.int_val(hi), s.expr.get());
                            }
                            std::string newId = s.name + "_" + std::to_string(++ssaCounter);
                            z3::expr newVar = (typeEnv[s.name].kind == TypeKind::Boolean)
                                ? z3env.boolConst(newId)
                                : z3env.intConst(newId);
                            env.insert_or_assign(s.name, newVar);
                            assumptions.push_back(newVar == rhs);
                        }
                    }
                } else if (s.kind == Stmt::Kind::If) {
                    if (s.expr) checkExprVCs(*s.expr);
                    z3::expr cond = s.expr ? z3env.toBool(z3env.encodeExpr(*s.expr, env, oldEnv, baseNames))
                                           : z3env.ctx.bool_val(true);
                    auto savedEnv = env;
                    std::size_t savedAssumpSize = assumptions.size();
                    assumptions.push_back(cond);
                    walkStmts(s.body);
                    auto thenEnv = env;
                    std::vector<z3::expr> thenFacts;
                    while (assumptions.size() > savedAssumpSize + 1) {
                        thenFacts.push_back(assumptions.back());
                        assumptions.pop_back();
                    }
                    assumptions.pop_back(); // pop cond
                    env = savedEnv;
                    bool thenTerminates = !s.body.empty() && s.body.back().kind == Stmt::Kind::Give;
                    bool elseTerminates = false;
                    auto elseEnv = savedEnv;
                    std::vector<z3::expr> elseFacts;
                    if (!s.elseBody.empty()) {
                        assumptions.push_back(!cond);
                        walkStmts(s.elseBody);
                        elseEnv = env;
                        elseTerminates = s.elseBody.back().kind == Stmt::Kind::Give;
                        while (assumptions.size() > savedAssumpSize + 1) {
                            elseFacts.push_back(assumptions.back());
                            assumptions.pop_back();
                        }
                        assumptions.pop_back(); // pop !cond
                        env = savedEnv;
                    } else if (thenTerminates) {
                        assumptions.push_back(!cond);
                    }
                    // Preserve branch definitions as guarded implications
                    if (!thenFacts.empty()) {
                        z3::expr conj = thenFacts[0];
                        for (std::size_t i = 1; i < thenFacts.size(); ++i) conj = conj && thenFacts[i];
                        assumptions.push_back(z3::implies(cond, conj));
                    }
                    if (!elseFacts.empty()) {
                        z3::expr conj = elseFacts[0];
                        for (std::size_t i = 1; i < elseFacts.size(); ++i) conj = conj && elseFacts[i];
                        assumptions.push_back(z3::implies(!cond, conj));
                    }
                    // Merge branch SSA bindings path-sensitively with z3::ite
                    if (thenTerminates && !elseTerminates) {
                        env = elseEnv;
                    } else if (!thenTerminates && elseTerminates) {
                        env = thenEnv;
                    } else if (!thenTerminates && !elseTerminates) {
                        for (const auto& [name, preVal] : savedEnv) {
                            auto tIt = thenEnv.find(name);
                            auto eIt = elseEnv.find(name);
                            bool tChanged = (tIt != thenEnv.end() && !z3::eq(tIt->second, preVal));
                            bool eChanged = (eIt != elseEnv.end() && !z3::eq(eIt->second, preVal));
                            if (tChanged || eChanged) {
                                z3::expr tv = (tIt != thenEnv.end()) ? tIt->second : preVal;
                                z3::expr ev = (eIt != elseEnv.end()) ? eIt->second : preVal;
                                if (z3::eq(tv.get_sort(), ev.get_sort())) {
                                    env.insert_or_assign(name, z3::ite(cond, tv, ev));
                                }
                            }
                        }
                    }
                } else if (s.kind == Stmt::Kind::ForIn) {
                    if (s.isRange && s.expr && s.rangeEnd) {
                        checkExprVCs(*s.expr);
                        checkExprVCs(*s.rangeEnd);
                        z3::expr lo = z3env.toInt(z3env.encodeExpr(*s.expr, env, oldEnv, baseNames));
                        z3::expr hi = z3env.toInt(z3env.encodeExpr(*s.rangeEnd, env, oldEnv, baseNames));
                        auto savedEnv = env;
                        auto savedTypeEnv = typeEnv;
                        std::size_t savedAssumpSize = assumptions.size();
                        typeEnv[s.loopVar] = Type::signedInt(64);
                        std::string lvId = s.loopVar + "_for_" + std::to_string(++ssaCounter);
                        z3::expr lv = z3env.intConst(lvId);
                        env.insert_or_assign(s.loopVar, lv);
                        assumptions.push_back(lv >= lo && lv <= hi);
                        for (const auto& h : s.loopHoldings) {
                            assumptions.push_back(z3env.toBool(z3env.encodeExpr(*h, env, oldEnv, baseNames)));
                        }
                        walkStmts(s.body);
                        while (assumptions.size() > savedAssumpSize) assumptions.pop_back();
                        env = savedEnv;
                        typeEnv = savedTypeEnv;
                        for (const auto& h : s.loopHoldings) {
                            assumptions.push_back(z3env.toBool(z3env.encodeExpr(*h, env, oldEnv, baseNames)));
                        }
                    } else {
                        walkStmts(s.body);
                    }
                } else if (s.kind == Stmt::Kind::Loop) {
                    // Auto-infer simple counter loop bounds & termination when Keep:/Step_Down: are omitted
                    std::optional<z3::expr> autoInvVar;
                    std::optional<z3::expr> autoInvBound;
                    bool autoStrictLt = false;
                    if (s.loopHoldings.empty() && s.whileLoop && s.expr && s.expr->kind == Expr::Kind::Binary &&
                        (s.expr->text == "<" || s.expr->text == "<=") && s.expr->left && s.expr->left->kind == Expr::Kind::Variable && s.expr->right) {
                        const std::string& ctr = s.expr->left->text;
                        bool incrementsCtr = false;
                        for (const auto& bs : s.body) {
                            if (bs.kind == Stmt::Kind::Assign && bs.name == ctr && bs.expr && bs.expr->kind == Expr::Kind::Binary &&
                                bs.expr->text == "+" && bs.expr->left && bs.expr->left->kind == Expr::Kind::Variable &&
                                bs.expr->left->text == ctr && bs.expr->right && bs.expr->right->kind == Expr::Kind::Integer &&
                                bs.expr->right->magnitude == 1) {
                                incrementsCtr = true;
                                break;
                            }
                        }
                        if (incrementsCtr && env.count(ctr)) {
                            autoStrictLt = (s.expr->text == "<");
                            autoInvVar = z3env.toInt(env.at(ctr));
                            autoInvBound = z3env.toInt(z3env.encodeExpr(*s.expr->right, env, oldEnv, baseNames));
                        }
                    }

                    // 1. Base case: prove Keep: on loop entry
                    for (const auto& h : s.loopHoldings) {
                        checkExprVCs(*h);
                        z3::expr hExpr = z3env.toBool(z3env.encodeExpr(*h, env, oldEnv, baseNames));
                        proveGoal("loop invariant 'Keep' on entry", s.line, hExpr, h.get());
                    }
                    // 2. Inductive step: havoc loop-modified variables, assume Keep + loop cond, verify body preserves Keep & Step_Down
                    auto savedEnv = env;
                    std::size_t savedAssumpSize = assumptions.size();
                    for (const auto& bs : s.body) {
                        if (bs.kind == Stmt::Kind::Assign && typeEnv.count(bs.name)) {
                            std::string hvId = bs.name + "_loop_" + std::to_string(++ssaCounter);
                            z3::expr hv = (typeEnv[bs.name].kind == TypeKind::Boolean)
                                ? z3env.boolConst(hvId) : z3env.intConst(hvId);
                            env.insert_or_assign(bs.name, hv);
                            std::int64_t lo = 0, hi = 0;
                            if (typeBitBounds(typeEnv[bs.name], lo, hi)) {
                                assumptions.push_back(z3env.toInt(hv) >= z3env.ctx.int_val(lo) &&
                                                      z3env.toInt(hv) <= z3env.ctx.int_val(hi));
                            }
                        }
                    }
                    if (autoInvVar && autoInvBound && s.expr && s.expr->left) {
                        z3::expr curCtr = z3env.toInt(env.at(s.expr->left->text));
                        assumptions.push_back(curCtr >= 0);
                        assumptions.push_back(autoStrictLt ? (curCtr <= *autoInvBound) : (curCtr <= *autoInvBound + 1));
                    }
                    for (const auto& h : s.loopHoldings) {
                        assumptions.push_back(z3env.toBool(z3env.encodeExpr(*h, env, oldEnv, baseNames)));
                    }
                    if (s.expr) {
                        z3::expr cond = z3env.toBool(z3env.encodeExpr(*s.expr, env, oldEnv, baseNames));
                        assumptions.push_back(s.until ? !cond : cond);
                    }
                    std::vector<z3::expr> decBefore;
                    for (const auto& d : s.loopDecreasings) {
                        z3::expr dv = z3env.toInt(z3env.encodeExpr(*d, env, oldEnv, baseNames));
                        proveGoal("loop 'Step_Down' measure must be >= 0", s.line, dv >= 0, d.get());
                        decBefore.push_back(dv);
                    }
                    walkStmts(s.body);
                    for (const auto& h : s.loopHoldings) {
                        z3::expr hAfter = z3env.toBool(z3env.encodeExpr(*h, env, oldEnv, baseNames));
                        proveGoal("loop invariant 'Keep' not preserved by loop body", s.line, hAfter, h.get());
                    }
                    for (std::size_t di = 0; di < s.loopDecreasings.size() && di < decBefore.size(); ++di) {
                        z3::expr dAfter = z3env.toInt(z3env.encodeExpr(*s.loopDecreasings[di], env, oldEnv, baseNames));
                        proveGoal("loop 'Step_Down' measure does not strictly decrease", s.line, dAfter < decBefore[di], s.loopDecreasings[di].get());
                    }
                    while (assumptions.size() > savedAssumpSize) assumptions.pop_back();
                    env = savedEnv;
                    // Havoc after loop + assume Keep and negated loop condition
                    for (const auto& bs : s.body) {
                        if (bs.kind == Stmt::Kind::Assign && typeEnv.count(bs.name)) {
                            std::string postId = bs.name + "_post_" + std::to_string(++ssaCounter);
                            z3::expr pv = (typeEnv[bs.name].kind == TypeKind::Boolean)
                                ? z3env.boolConst(postId) : z3env.intConst(postId);
                            env.insert_or_assign(bs.name, pv);
                        }
                    }
                    if (autoInvVar && autoInvBound && s.expr && s.expr->left) {
                        z3::expr postCtr = z3env.toInt(env.at(s.expr->left->text));
                        assumptions.push_back(postCtr >= 0);
                        assumptions.push_back(autoStrictLt ? (postCtr <= *autoInvBound) : (postCtr <= *autoInvBound + 1));
                    }
                    for (const auto& h : s.loopHoldings) {
                        assumptions.push_back(z3env.toBool(z3env.encodeExpr(*h, env, oldEnv, baseNames)));
                    }
                    if (s.expr) {
                        z3::expr cond = z3env.toBool(z3env.encodeExpr(*s.expr, env, oldEnv, baseNames));
                        assumptions.push_back(s.until ? cond : !cond);
                    }
                } else if (s.kind == Stmt::Kind::Match) {
                    if (s.expr) checkExprVCs(*s.expr);
                    for (const auto& mc : s.matchCases) {
                        auto savedEnv = env;
                        std::size_t savedAssumpSize = assumptions.size();
                        walkStmts(mc.body);
                        while (assumptions.size() > savedAssumpSize) assumptions.pop_back();
                        env = savedEnv;
                    }
                } else if (s.kind == Stmt::Kind::TryFallback) {
                    auto savedEnv = env;
                    std::size_t savedAssumpSize = assumptions.size();
                    walkStmts(s.body);
                    while (assumptions.size() > savedAssumpSize) assumptions.pop_back();
                    env = savedEnv;
                    if (!s.elseBody.empty()) {
                        walkStmts(s.elseBody);
                        while (assumptions.size() > savedAssumpSize) assumptions.pop_back();
                        env = savedEnv;
                    }
                } else if (s.kind == Stmt::Kind::Give) {
                    bool isErrorGive = false;
                    if (s.expr) {
                        checkExprVCs(*s.expr);
                        if (fn.errorResult && inferType(*s.expr, typeEnv) == *fn.errorResult) {
                            isErrorGive = true;
                        }
                    }
                    runActiveEnsures();
                    const auto& posts = isErrorGive ? fn.proofGuaranteesOnError : fn.proofGuarantees;
                    const char* postName = isErrorGive ? "postcondition 'Guarantees_On_Error' at Give"
                                                       : "postcondition 'Guarantees' at Give";
                    for (const auto& g : posts) {
                        z3::expr post = z3env.toBool(z3env.encodeExpr(*g, env, oldEnv, baseNames));
                        proveGoal(postName, s.line, post, g.get());
                    }
                } else {
                    if (s.expr) checkExprVCs(*s.expr);
                    if (s.target) checkExprVCs(*s.target);
                    for (const auto& wa : s.writeArgs) checkExprVCs(*wa);
                    walkStmts(s.body);
                }
            }
            runActiveEnsures();
            activeEnsures.resize(ensureBase);
        };

        walkStmts(fn.body);
#else
        (void)fn;
        (void)globals;
        (void)recordMap;
        (void)funcMap;
        (void)inferType;
        (void)fastInterval;
        (void)registry;
        (void)smt;
        (void)cert;
#endif
    }
};

} // namespace loom
