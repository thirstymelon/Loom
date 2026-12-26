#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef LOOM_HAS_Z3
#include <z3++.h>
#endif

#include "../ast/AST.h"
#include "../common/Types.h"
#include "ProofRegistry.h"

namespace loom {

struct ProofVarInfo {
    Type type;
    std::string smtName;
    bool isSliceOrArray = false;
};

class SMTSolver {
public:
    std::unordered_set<std::uint64_t> cachedHashes;
    bool cacheLoaded = false;
    std::string cachePath = ".loom_proofs";

    void loadCache() {
        if (cacheLoaded) return;
        cacheLoaded = true;
        std::ifstream in(cachePath, std::ios::in);
        if (!in) return;
        std::uint64_t h = 0;
        while (in >> std::hex >> h) {
            cachedHashes.insert(h);
        }
    }

    void saveHash(std::uint64_t h) {
        if (cachedHashes.count(h)) return;
        cachedHashes.insert(h);
        std::ofstream out(cachePath, std::ios::app);
        if (out) {
            out << std::hex << h << "\n";
        }
    }

    static std::uint64_t fnv1a(const std::string& s) {
        std::uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : s) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

#ifdef LOOM_HAS_Z3
    struct Z3Env {
        z3::context ctx;
        std::unordered_map<std::string, z3::expr> vars;
        std::unordered_map<std::string, z3::expr> lenVars;
        std::unordered_map<std::string, z3::expr> arrVars;
        std::unordered_map<std::string, z3::expr> nonNullVars;
        std::unordered_map<std::string, Type> varTypes;
        std::unordered_map<std::string, const Expr*> oldSnapshot;

        z3::expr intConst(const std::string& name) {
            auto it = vars.find(name);
            if (it != vars.end()) return it->second;
            z3::expr e = ctx.int_const(name.c_str());
            vars.emplace(name, e);
            return e;
        }

        z3::expr boolConst(const std::string& name) {
            auto it = vars.find(name);
            if (it != vars.end()) return it->second;
            z3::expr e = ctx.bool_const(name.c_str());
            vars.emplace(name, e);
            return e;
        }

        z3::expr lenConst(const std::string& name) {
            auto it = lenVars.find(name);
            if (it != lenVars.end()) return it->second;
            z3::expr e = ctx.int_const((name + ".Length").c_str());
            lenVars.emplace(name, e);
            return e;
        }

        z3::expr nonNullConst(const std::string& name) {
            auto it = nonNullVars.find(name);
            if (it != nonNullVars.end()) return it->second;
            z3::expr e = ctx.bool_const((name + "!=Null").c_str());
            nonNullVars.emplace(name, e);
            return e;
        }

        z3::expr arrConst(const std::string& name) {
            auto it = arrVars.find(name);
            if (it != arrVars.end()) return it->second;
            z3::sort arrSort = ctx.array_sort(ctx.int_sort(), ctx.int_sort());
            z3::expr e = ctx.constant((name + "__arr").c_str(), arrSort);
            arrVars.emplace(name, e);
            return e;
        }

        z3::expr toBool(const z3::expr& e) {
            if (e.is_bool()) return e;
            if (e.is_int()) return e != 0;
            return ctx.bool_val(true);
        }

        z3::expr toInt(const z3::expr& e) {
            if (e.is_int()) return e;
            if (e.is_bool()) return z3::ite(e, ctx.int_val(1), ctx.int_val(0));
            return ctx.int_val(0);
        }

        z3::expr encodeExpr(
            const Expr& e,
            const std::unordered_map<std::string, z3::expr>& env,
            const std::unordered_map<std::string, z3::expr>& oldEnv,
            const std::unordered_map<std::string, std::string>& baseNames
        ) {
            switch (e.kind) {
                case Expr::Kind::Integer: {
                    if (e.magnitude <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                        return ctx.int_val(static_cast<std::int64_t>(e.magnitude));
                    }
                    return ctx.int_val(std::to_string(e.magnitude).c_str());
                }
                case Expr::Kind::Floating: {
                    return ctx.int_val(static_cast<std::int64_t>(e.floating));
                }
                case Expr::Kind::Boolean:
                    return ctx.bool_val(e.boolean);
                case Expr::Kind::NullLiteral:
                    return ctx.int_val(0);
                case Expr::Kind::Variable: {
                    auto it = env.find(e.text);
                    if (it != env.end()) return it->second;
                    return intConst(e.text);
                }
                case Expr::Kind::Old: {
                    if (e.left) {
                        if (e.left->kind == Expr::Kind::Variable) {
                            auto it = oldEnv.find(e.left->text);
                            if (it != oldEnv.end()) return it->second;
                        }
                        return encodeExpr(*e.left, oldEnv, oldEnv, baseNames);
                    }
                    return ctx.int_val(0);
                }
                case Expr::Kind::Member: {
                    if (e.text == "Length" && e.left && e.left->kind == Expr::Kind::Variable) {
                        auto bn = baseNames.find(e.left->text);
                        return lenConst(bn != baseNames.end() ? bn->second : e.left->text);
                    }
                    std::string key = (e.left && e.left->kind == Expr::Kind::Variable)
                        ? (e.left->text + "." + e.text)
                        : ("member_" + e.text);
                    auto it = env.find(key);
                    if (it != env.end()) return it->second;
                    return intConst(key);
                }
                case Expr::Kind::Index: {
                    if (e.left && e.right) {
                        z3::expr idx = toInt(encodeExpr(*e.right, env, oldEnv, baseNames));
                        if (e.left->kind == Expr::Kind::Variable) {
                            auto bn = baseNames.find(e.left->text);
                            z3::expr arr = arrConst(bn != baseNames.end() ? bn->second : e.left->text);
                            return z3::select(arr, idx);
                        }
                    }
                    return ctx.int_const(("idx_" + std::to_string(e.line)).c_str());
                }
                case Expr::Kind::Try: {
                    z3::expr okVal = e.left ? encodeExpr(*e.left, env, oldEnv, baseNames) : ctx.int_val(0);
                    if (e.right) {
                        z3::expr fbVal = encodeExpr(*e.right, env, oldEnv, baseNames);
                        z3::expr okFlag = ctx.bool_const(("try_ok_" + std::to_string(e.line) + "_" + std::to_string(e.column)).c_str());
                        return z3::ite(okFlag, toInt(okVal), toInt(fbVal));
                    }
                    return okVal;
                }
                case Expr::Kind::Cast:
                case Expr::Kind::Declassify:
                case Expr::Kind::Comptime: {
                    if (e.left) return encodeExpr(*e.left, env, oldEnv, baseNames);
                    return ctx.int_val(0);
                }
                case Expr::Kind::Unary: {
                    z3::expr sub = e.left ? encodeExpr(*e.left, env, oldEnv, baseNames) : ctx.int_val(0);
                    if (e.text == "-") return -toInt(sub);
                    if (e.text == "not" || e.text == "Not" || e.text == "!") return !toBool(sub);
                    if (e.text == "~" || e.text == "NOT") {
                        z3::expr bv = z3::int2bv(64, toInt(sub));
                        return z3::bv2int(~bv, true);
                    }
                    return sub;
                }
                case Expr::Kind::Binary: {
                    z3::expr L = e.left ? encodeExpr(*e.left, env, oldEnv, baseNames) : ctx.int_val(0);
                    z3::expr R = e.right ? encodeExpr(*e.right, env, oldEnv, baseNames) : ctx.int_val(0);
                    if (e.text == "+") return toInt(L) + toInt(R);
                    if (e.text == "-") return toInt(L) - toInt(R);
                    if (e.text == "*") return toInt(L) * toInt(R);
                    if (e.text == "/") return toInt(L) / toInt(R);
                    if (e.text == "%" || e.text == "mod") return z3::mod(toInt(L), toInt(R));
                    if (e.text == "&" || e.text == "AND") {
                        return z3::bv2int(z3::int2bv(64, toInt(L)) & z3::int2bv(64, toInt(R)), true);
                    }
                    if (e.text == "|" || e.text == "OR") {
                        return z3::bv2int(z3::int2bv(64, toInt(L)) | z3::int2bv(64, toInt(R)), true);
                    }
                    if (e.text == "^" || e.text == "XOR") {
                        return z3::bv2int(z3::int2bv(64, toInt(L)) ^ z3::int2bv(64, toInt(R)), true);
                    }
                    if (e.text == "lsl") {
                        return z3::bv2int(z3::shl(z3::int2bv(64, toInt(L)), z3::int2bv(64, toInt(R))), true);
                    }
                    if (e.text == "lsr") {
                        return z3::bv2int(z3::lshr(z3::int2bv(64, toInt(L)), z3::int2bv(64, toInt(R))), false);
                    }
                    if (e.text == "==") {
                        if (e.right && e.right->kind == Expr::Kind::NullLiteral && e.left && e.left->kind == Expr::Kind::Variable) {
                            auto bn = baseNames.find(e.left->text);
                            return !nonNullConst(bn != baseNames.end() ? bn->second : e.left->text);
                        }
                        if (L.is_bool() && R.is_bool()) return L == R;
                        return toInt(L) == toInt(R);
                    }
                    if (e.text == "!=") {
                        if (e.right && e.right->kind == Expr::Kind::NullLiteral && e.left && e.left->kind == Expr::Kind::Variable) {
                            auto bn = baseNames.find(e.left->text);
                            return nonNullConst(bn != baseNames.end() ? bn->second : e.left->text);
                        }
                        if (L.is_bool() && R.is_bool()) return L != R;
                        return toInt(L) != toInt(R);
                    }
                    if (e.text == "<") return toInt(L) < toInt(R);
                    if (e.text == "<=") return toInt(L) <= toInt(R);
                    if (e.text == ">") return toInt(L) > toInt(R);
                    if (e.text == ">=") return toInt(L) >= toInt(R);
                    if (e.text == "and" || e.text == "And" || e.text == "&&") return toBool(L) && toBool(R);
                    if (e.text == "or" || e.text == "Or" || e.text == "||") return toBool(L) || toBool(R);
                    return ctx.int_const(("bin_" + std::to_string(e.line)).c_str());
                }
                case Expr::Kind::Quantifier: {
                    if (e.left && e.right && !e.arguments.empty()) {
                        z3::expr k = ctx.int_const(e.qualifier.c_str());
                        z3::expr lo = toInt(encodeExpr(*e.left, env, oldEnv, baseNames));
                        z3::expr hi = toInt(encodeExpr(*e.right, env, oldEnv, baseNames));
                        auto innerEnv = env;
                        innerEnv.insert_or_assign(e.qualifier, k);
                        z3::expr body = toBool(encodeExpr(*e.arguments[0], innerEnv, oldEnv, baseNames));
                        z3::expr rangeCond = (k >= lo && k <= hi);
                        if (e.text == "For_All") {
                            return z3::forall(k, z3::implies(rangeCond, body));
                        } else {
                            return z3::exists(k, rangeCond && body);
                        }
                    }
                    return ctx.bool_val(true);
                }
                default:
                    return ctx.int_const(("expr_" + std::to_string(e.line) + "_" + std::to_string(e.column)).c_str());
            }
        }
    };
#endif

    bool checkVC(
        const std::string& vcDescription,
        int line,
        const std::string& fnName,
        ProofStats& stats,
#ifdef LOOM_HAS_Z3
        Z3Env& z3env,
        const std::vector<z3::expr>& pathAssumptions,
        const z3::expr& goal,
#endif
        std::string& outError
    ) {
#ifdef LOOM_HAS_Z3
        loadCache();
        z3::solver solver(z3env.ctx);
        z3::params p(z3env.ctx);
        p.set("timeout", 2000u);
        solver.set(p);

        for (const auto& a : pathAssumptions) {
            solver.add(a);
        }
        solver.add(!z3env.toBool(goal));

        std::string smtText = solver.to_smt2();
        std::uint64_t h = fnv1a(smtText);
        if (cachedHashes.count(h)) {
            stats.cacheHits++;
            return true;
        }

        z3::check_result res = solver.check();
        if (res == z3::unsat) {
            stats.z3Proven++;
            saveHash(h);
            return true;
        }
        if (res == z3::sat) {
            z3::model m = solver.get_model();
            std::ostringstream ce;
            unsigned n = m.num_consts();
            unsigned shown = 0;
            for (unsigned i = 0; i < n && shown < 6; ++i) {
                z3::func_decl decl = m.get_const_decl(i);
                std::string cname = decl.name().str();
                if (cname.find("expr_") == 0 || cname.find("bin_") == 0 || cname.find("idx_") == 0) continue;
                z3::expr val = m.get_const_interp(decl);
                if (shown > 0) ce << ", ";
                ce << cname << " = " << val;
                shown++;
            }
            outError = "line " + std::to_string(line) + ": [Loom Proof] " + vcDescription +
                       " in Block '" + fnName + "'";
            if (shown > 0) outError += " (counterexample: " + ce.str() + ")";
            return false;
        }
        outError = "line " + std::to_string(line) + ": [Loom Proof] could not prove " + vcDescription +
                   " in Block '" + fnName + "' (solver returned unknown; add Prove(...) lemma or tighter range bounds)";
        return false;
#else
        (void)vcDescription;
        (void)line;
        (void)fnName;
        (void)stats;
        (void)outError;
        return true;
#endif
    }
};

} // namespace loom
