#pragma once
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "../lexer/Lexer.h"
#include "../ast/AST.h"

namespace loom {
class Parser {
    std::vector<Token> ts;
    std::size_t pos = 0;
    std::vector<VarDecl> globalDeclarations;
    std::vector<EnumDecl> enumDeclarations;
    std::unordered_map<std::string, Type> enumTypes;
    std::unordered_map<std::string, Type> qualifiedEnumTypes;
    std::unordered_set<std::string> definedEnumNames;
    std::unordered_map<std::string, Type> unitTypes;
    std::vector<RecordDecl> recordDeclarations;
    std::unordered_map<std::string, Type> recordTypes;
    std::unordered_map<std::string, Type> qualifiedRecordTypes;
    std::unordered_map<std::string, RecordDecl> genericRecordTemplates;
    std::unordered_map<std::string, Function> genericFunctionTemplates;
    std::unordered_set<std::string> instantiatedGenericFunctions;
    std::vector<Function> pendingInstantiatedFunctions;
    std::unordered_set<std::string> currentTypeParams;
    int testCounter = 0;
    std::unordered_map<std::size_t, std::string> fileModules;
    std::unordered_set<std::size_t> formalVerificationSources;
    std::unordered_map<std::size_t, std::unordered_set<std::string>> fileImports;
    std::unordered_map<std::size_t, std::unordered_set<std::string>> fileUses;
    std::unordered_map<std::size_t, std::unordered_map<std::string, std::string>> fileImportAliases;
    std::vector<GenericModuleDecl> genericModules;
    std::vector<ModuleInstantiation> moduleInstantiations;

    Token expectIdentOrWrite(const std::string& msg) {
        if (at(K::Id) || at(K::Write)) return pop();
        fail(msg);
        return Token{};
    }
    std::string parseDottedName(const std::string& context) {
        Token first = expect(K::Id, "expected a module name after " + context);
        std::string name = first.text;
        while (eat(K::Dot)) {
            Token part = expect(K::Id, "expected identifier after '.' in " + context);
            name += "." + part.text;
        }
        return name;
    }

    static std::optional<std::string> flattenDottedExpr(const Expr& e) {
        if (e.kind == Expr::Kind::Variable) {
            if (!e.qualifier.empty()) return e.qualifier + "." + e.text;
            return e.text;
        }
        if (e.kind == Expr::Kind::Member && e.left) {
            auto prefix = flattenDottedExpr(*e.left);
            if (prefix) return *prefix + "." + e.text;
        }
        return std::nullopt;
    }
    const Token& t() const {
        currentSourceIndex = ts[pos].sourceIndex;
        return ts[pos];
    }
    Token pop() {
        currentSourceIndex = ts[pos].sourceIndex;
        return ts[pos++];
    }
    bool at(K k) const {
        return t().kind == k;
    }
    Token peek(std::size_t offset = 1) const {
        if (pos + offset < ts.size()) return ts[pos + offset];
        return ts.empty() ? Token{K::Eof, "", 1, 0, currentSourceIndex} : ts.back();
    }
    bool eat(K k) {
        if (at(k)) {
            ++pos;
            return true;
        }
        return false;
    }
    [[noreturn]] void fail(const std::string& m) const {
        throw Error(m, {t().sourceIndex, t().line, t().column, static_cast<int>(t().length)});
    }
    Token expect(K k, const std::string& m) {
        if (!at(k))
            fail(m);
        return pop();
    }
    void newlines() {
        while (eat(K::Newline)) {
        }
    }
    void requireLineEnd(const std::string& context) {
        if (!at(K::Newline) && !at(K::Eof))
            fail("expected a newline after " + context);
        newlines();
    }
    std::unique_ptr<Expr> make(Expr::Kind k, const Token& op, std::unique_ptr<Expr> a = {},
                               std::unique_ptr<Expr> b = {}) {
        auto e = std::make_unique<Expr>();
        e->kind = k;
        e->text = op.text;
        e->line = op.line;
        e->column = op.column;
        e->length = static_cast<int>(op.length > 0 ? op.length : (op.text.empty() ? 1 : op.text.length()));
        e->left = std::move(a);
        e->right = std::move(b);
        return e;
    }
    int precedence(K k) const {
        switch (k) {
            case K::Or:
                return 1;
            case K::And:
                return 2;
            case K::Pipe:
                return 3;
            case K::Caret:
                return 4;
            case K::Ampersand:
                return 5;
            case K::Equal:
            case K::NotEqual:
            case K::Less:
            case K::LessEqual:
            case K::Greater:
            case K::GreaterEqual:
                return 6;
            case K::LSL:
            case K::LSR:
                return 7;
            case K::Plus:
            case K::Minus:
                return 8;
            case K::Star:
            case K::Slash:
            case K::Mod:
            case K::Percent:
                return 9;
            case K::Pow:
                return 10;
            default:
                return 0;
        }
    }
    Type resolveType(const Token& token, const std::string& modQualifier = "") const {
        if (currentTypeParams.count(token.text)) {
            Type t;
            t.kind = TypeKind::Record;
            t.name = token.text;
            return t;
        }
        if (!modQualifier.empty()) {
            auto qit = qualifiedRecordTypes.find(lower(modQualifier) + "." + token.text);
            if (qit != qualifiedRecordTypes.end()) return qit->second;
            auto qeit = qualifiedEnumTypes.find(lower(modQualifier) + "." + token.text);
            if (qeit != qualifiedEnumTypes.end()) return qeit->second;
            return Type::recordType(modQualifier + "." + token.text);
        } else if (fileModules.count(token.sourceIndex)) {
            auto qit = qualifiedRecordTypes.find(lower(fileModules.at(token.sourceIndex)) + "." + token.text);
            if (qit != qualifiedRecordTypes.end()) return qit->second;
            auto qeit = qualifiedEnumTypes.find(lower(fileModules.at(token.sourceIndex)) + "." + token.text);
            if (qeit != qualifiedEnumTypes.end()) return qeit->second;
        }
        auto known = enumTypes.find(token.text);
        if (known != enumTypes.end()) return known->second;
        auto unitIt = unitTypes.find(token.text);
        if (unitIt != unitTypes.end()) return unitIt->second;
        auto record = recordTypes.find(token.text);
        return record == recordTypes.end() ? parseType(token.text, token.line) : record->second;
    }
    Type instantiateGenericRecord(const std::string& templateName, const std::vector<Type>& typeArgs, int line) {
        auto it = genericRecordTemplates.find(templateName);
        if (it == genericRecordTemplates.end()) {
            throw Error("line " + std::to_string(line) + ": '" + templateName + "' is not a generic record");
        }
        const RecordDecl& tmpl = it->second;
        if (tmpl.typeParams.size() != typeArgs.size()) {
            throw Error("line " + std::to_string(line) + ": generic record '" + templateName + "' expects " +
                        std::to_string(tmpl.typeParams.size()) + " type arguments, got " + std::to_string(typeArgs.size()));
        }
        std::string monoName = templateName;
        for (const auto& arg : typeArgs) monoName += "__" + typeName(arg);
        if (recordTypes.count(monoName)) {
            return recordTypes.at(monoName);
        }
        RecordDecl monoDecl = tmpl;
        monoDecl.name = monoName;
        monoDecl.typeParams.clear();
        for (auto& field : monoDecl.fields) {
            for (std::size_t i = 0; i < tmpl.typeParams.size(); ++i) {
                if (field.type.name == tmpl.typeParams[i]) {
                    field.type = typeArgs[i];
                } else if (field.type.pointeeType && field.type.pointeeType->name == tmpl.typeParams[i]) {
                    field.type.pointeeType = std::make_shared<Type>(typeArgs[i]);
                }
            }
        }
        Type t = Type::recordType(monoName);
        recordTypes.emplace(monoName, t);
        recordDeclarations.push_back(std::move(monoDecl));
        return t;
    }
    Function instantiateGenericFunction(const std::string& templateName, const std::vector<Type>& typeArgs, int line) {
        auto it = genericFunctionTemplates.find(templateName);
        if (it == genericFunctionTemplates.end()) {
            throw Error("line " + std::to_string(line) + ": '" + templateName + "' is not a generic block");
        }
        const Function& tmpl = it->second;
        if (tmpl.typeParams.size() != typeArgs.size()) {
            throw Error("line " + std::to_string(line) + ": generic block '" + templateName + "' expects " +
                        std::to_string(tmpl.typeParams.size()) + " type arguments, got " + std::to_string(typeArgs.size()));
        }
        std::string monoName = templateName;
        for (const auto& arg : typeArgs) monoName += "__" + typeName(arg);
        Function monoFn = cloneFunction(tmpl);
        monoFn.name = monoName;
        monoFn.typeParams.clear();
        auto substituteType = [&](Type& t) {
            for (std::size_t i = 0; i < tmpl.typeParams.size(); ++i) {
                if (t.name == tmpl.typeParams[i]) t = typeArgs[i];
                else if (t.pointeeType && t.pointeeType->name == tmpl.typeParams[i]) {
                    t.pointeeType = std::make_shared<Type>(typeArgs[i]);
                }
            }
        };
        for (auto& p : monoFn.params) substituteType(p.type);
        for (auto& l : monoFn.locals) substituteType(l.type);
        if (monoFn.result) substituteType(*monoFn.result);
        if (monoFn.errorResult) substituteType(*monoFn.errorResult);
        std::function<void(Expr&)> substituteExpr = [&](Expr& e) {
            substituteType(e.targetType);
            if (e.left) substituteExpr(*e.left);
            if (e.right) substituteExpr(*e.right);
            for (auto& a : e.arguments) substituteExpr(*a);
        };
        std::function<void(Stmt&)> substituteStmt = [&](Stmt& s) {
            if (s.expr) substituteExpr(*s.expr);
            if (s.target) substituteExpr(*s.target);
            for (auto& b : s.body) substituteStmt(b);
            for (auto& eb : s.elseBody) substituteStmt(eb);
            for (auto& mc : s.matchCases) {
                if (mc.pattern) substituteExpr(*mc.pattern);
                for (auto& b : mc.body) substituteStmt(b);
            }
            for (auto& wa : s.writeArgs) substituteExpr(*wa);
        };
        for (auto& s : monoFn.body) substituteStmt(s);
        return monoFn;
    }
    std::uint64_t nextUniqueTypeId_ = 0;

    std::pair<__int128, double> parseRangeBound(bool isFloat, int line) {
        bool neg = eat(K::Minus);
        if (at(K::FloatNumber)) {
            Token tok = pop();
            double v = std::stod(tok.text);
            if (neg) v = -v;
            if (!isFloat) {
                throw Error("line " + std::to_string(line) + ": floating-point bound '" + tok.text + "' is invalid for integer range");
            }
            return {static_cast<__int128>(v), v};
        }
        if (at(K::Number)) {
            Token tok = pop();
            __int128 v = static_cast<__int128>(tok.magnitude);
            if (neg) v = -v;
            return {v, static_cast<double>(v)};
        }
        throw Error("line " + std::to_string(line) + ": expected numeric bound in range min..max");
    }

    std::uint64_t parseDurationUs(int line) {
        Token num = expect(K::Number, "expected numeric duration");
        std::uint64_t val = num.magnitude;
        if (at(K::Id)) {
            std::string unit = t().text;
            for (char& c : unit) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (unit == "ms" || unit == "_ms") {
                pop();
                val *= 1000ULL;
            } else if (unit == "us" || unit == "_us") {
                pop();
            } else if (unit == "s" || unit == "_s") {
                pop();
                val *= 1000000ULL;
            }
        }
        (void)line;
        return val;
    }

    void parseSpawnClauses(Expr& e) {
        while (at(K::Id)) {
            const std::string& kw = t().text;
            if (kw == "On") {
                pop();
                auto onTarget = primary();
                if (onTarget->kind == Expr::Kind::Variable) {
                    if (onTarget->text == "Core_0") {
                        onTarget->kind = Expr::Kind::Integer;
                        onTarget->magnitude = 0;
                    } else if (onTarget->text == "Core_1") {
                        onTarget->kind = Expr::Kind::Integer;
                        onTarget->magnitude = 1;
                    } else if (onTarget->text == "Core0" || onTarget->text == "Core1" || onTarget->text == "Core_Any") {
                        throw Error("line " + std::to_string(onTarget->line) + ": invalid core identifier '" + onTarget->text + "'; use 'Core_0' or 'Core_1'");
                    }
                }
                e.arguments.push_back(std::move(onTarget));
            } else if (kw == "Priority") {
                pop();
                Token p = expect(K::Number, "expected integer priority after 'Priority'");
                e.spawnPriority = static_cast<std::uint32_t>(p.magnitude);
            } else if (kw == "Period") {
                int ln = t().line;
                pop();
                e.spawnPeriodUs = parseDurationUs(ln);
            } else if (kw == "Deadline") {
                int ln = t().line;
                pop();
                e.spawnDeadlineUs = parseDurationUs(ln);
            } else if (kw == "Stack") {
                pop();
                Token sb = expect(K::Number, "expected stack size in bytes after 'Stack'");
                e.spawnStackBytes = static_cast<std::uint32_t>(sb.magnitude);
            } else {
                break;
            }
        }
    }

    void parseLoopBounds(Stmt& s) {
        while (at(K::Id)) {
            const std::string& kw = t().text;
            if (kw == "Min" && pos + 1 < ts.size() && ts[pos + 1].kind == K::Number) {
                pop();
                s.loopMinIterations = pop().magnitude;
            } else if (kw == "Max" && pos + 1 < ts.size() && ts[pos + 1].kind == K::Number) {
                pop();
                s.loopMaxIterations = pop().magnitude;
            } else {
                break;
            }
        }
    }

    Type parseTypeRef() {
        bool isSec = false;
        if (at(K::Id) && (t().text == "Secret" || t().text == "secret")) {
            pop();
            isSec = true;
        }
        bool isVol = false;
        if (eat(K::Volatile)) {
            isVol = true;
        }
        if (!isSec && at(K::Id) && (t().text == "Secret" || t().text == "secret")) {
            pop();
            isSec = true;
        }
        bool isUniq = eat(K::Unique);
        Type base;
        bool isNullToken = false;
        bool isNullOrNoType = false;
        if (eat(K::Null)) {
            isNullToken = true;
            isNullOrNoType = true;
        } else if (at(K::Id) && (t().text == "No_Type" || t().text == "no_type" || t().text == "NoType")) {
            pop();
            isNullOrNoType = true;
        }
        if (isNullOrNoType) {
            if (eat(K::Task_Handle) || (at(K::Id) && (t().text == "Task_Handle" || t().text == "TaskHandle"))) {
                if (at(K::Id)) pop();
                base = Type::taskHandle(Type::nullType());
            } else if (at(K::Id) && (t().text == "Channel" || t().text == "channel")) {
                pop();
                base = Type::channelType(Type::nullType());
            } else if (eat(K::Block_Pointer) || (at(K::Id) && (t().text == "Block_Pointer" || t().text == "BlockPointer"))) {
                fail("The 'No_Type' prefix has been removed for non-producing block pointers; declare as 'Block_Pointer(...)' directly");
            } else if (isNullToken) {
                fail("'Null' is a pointer literal, not a declarable type");
            } else {
                base = Type::nullType();
            }
        } else if (eat(K::Block_Pointer) || (at(K::Id) && (t().text == "Block_Pointer" || t().text == "BlockPointer"))) {
            if (at(K::Id)) pop();
            std::vector<Type> params;
            if (eat(K::LParen)) {
                if (!at(K::RParen)) {
                    do {
                        params.push_back(parseTypeRef());
                    } while (eat(K::Comma));
                }
                expect(K::RParen, "expected ')' after Block_Pointer parameter types");
            }
            base = Type::blockPointer(Type::nullType(), std::move(params));
        } else if (eat(K::Text) || (at(K::Id) && (t().text == "Text" || t().text == "String_Builder"))) {
            if (at(K::Id)) pop();
            unsigned cap = 64;
            if (eat(K::LBracket)) {
                Token sz = expect(K::Number, "expected Text capacity in Text[N]");
                cap = static_cast<unsigned>(sz.magnitude);
                expect(K::RBracket, "expected ']' after Text capacity");
            }
            base = Type::textType(cap);
        } else if (eat(K::Task_Handle) || (at(K::Id) && (t().text == "Task_Handle" || t().text == "TaskHandle"))) {
            if (at(K::Id)) pop();
            expect(K::LBracket, "expected '[' after 'Task_Handle'");
            Type res = parseTypeRef();
            expect(K::RBracket, "expected ']' after Task_Handle result type parameter");
            base = Type::taskHandle(std::move(res));
        } else if (eat(K::Pointer)) {
            expect(K::LBracket, "expected '[' after 'Pointer'");
            Type pointee = parseTypeRef();
            expect(K::RBracket, "expected ']' after Pointer type parameter");
            base = Type::pointer(std::move(pointee));
        } else if (eat(K::Smt_Pointer) || (at(K::Id) && (t().text == "Smt_Pointer" || t().text == "Smart_Pointer"))) {
            fail("Smt_Pointer[T] syntax has been removed; declare as 'T Smt_Pointer' instead");
        } else if (eat(K::Channel) || (at(K::Id) && (t().text == "Channel" || t().text == "channel"))) {
            if (at(K::Id)) pop();
            auto recIt = recordTypes.find("Channel");
            if (recIt != recordTypes.end() && !at(K::LBracket)) {
                base = recIt->second;
            } else {
                expect(K::LBracket, "expected '[' after 'Channel'");
                Type elem = parseTypeRef();
                expect(K::RBracket, "expected ']' after Channel type parameter");
                base = Type::channelType(std::move(elem));
            }
        } else if (eat(K::Mutex) || (at(K::Id) && (t().text == "Mutex" || t().text == "mutex"))) {
            if (at(K::Id)) pop();
            auto recIt = recordTypes.find("Mutex");
            if (recIt != recordTypes.end()) {
                base = recIt->second;
            } else {
                base = Type::mutexType();
            }
        } else if (eat(K::Atomic) || (at(K::Id) && (t().text == "Atomic" || t().text == "atomic"))) {
            if (at(K::Id)) pop();
            expect(K::LBracket, "expected '[' after 'Atomic'");
            Type inner = parseTypeRef();
            expect(K::RBracket, "expected ']' after Atomic type parameter");
            base = Type::atomicType(std::move(inner));
        } else if (eat(K::Slice)) {
            expect(K::LBracket, "expected '[' after 'Slice'");
            Type elem = parseTypeRef();
            expect(K::RBracket, "expected ']' after Slice type parameter");
            base = Type::sliceType(std::move(elem));
        } else if (eat(K::Array)) {
            expect(K::LBracket, "expected '[' after 'Array'");
            Type elem = parseTypeRef();
            expect(K::Comma, "expected ',' in Array[T, N]");
            Token sz = expect(K::Number, "expected array size");
            if (sz.magnitude == 0) fail("array size must be greater than zero, found 0");
            expect(K::RBracket, "expected ']' after Array size");
            base = Type::arrayType(std::move(elem), static_cast<unsigned>(sz.magnitude));
        } else if (eat(K::LParen)) {
            std::vector<Type> tupleTypes;
            if (!at(K::RParen)) {
                do {
                    tupleTypes.push_back(parseTypeRef());
                } while (eat(K::Comma));
            }
            expect(K::RParen, "expected ')' after type list");
            if (eat(K::FatArrow)) {
                Type ret = parseTypeRef();
                base = Type::blockPointer(std::move(ret), std::move(tupleTypes));
            } else {
                base = Type::tupleType(std::move(tupleTypes));
            }
        } else if (at(K::Id)) {
            Token name = pop();
            if (name.text == "HMap") {
                expect(K::LBracket, "expected '[' after 'HMap'");
                Type k = parseTypeRef();
                expect(K::Colon, "expected ':' between key and value types in HMap[Key : Val]");
                Type v = parseTypeRef();
                expect(K::RBracket, "expected ']' after HMap types");
                base = Type::hmapType(std::move(k), std::move(v));
            } else if (name.text == "Smt_Pointer" || name.text == "Smart_Pointer") {
                fail("Smt_Pointer[T] syntax has been removed; declare as 'T Smt_Pointer' instead");
            } else if (name.text == "Channel" || name.text == "channel") {
                expect(K::LBracket, "expected '[' after 'Channel'");
                Type elem = parseTypeRef();
                expect(K::RBracket, "expected ']' after Channel type parameter");
                base = Type::channelType(std::move(elem));
            } else if (name.text == "Mutex" || name.text == "mutex") {
                base = Type::mutexType();
            } else if (name.text == "Atomic" || name.text == "atomic") {
                expect(K::LBracket, "expected '[' after 'Atomic'");
                Type inner = parseTypeRef();
                expect(K::RBracket, "expected ']' after Atomic type parameter");
                base = Type::atomicType(std::move(inner));
            } else if (name.text == "Future" || name.text == "future") {
                expect(K::LBracket, "expected '[' after 'Future'");
                Type res = parseTypeRef();
                expect(K::RBracket, "expected ']' after Future type parameter");
                base = Type::futureType(std::move(res));
            } else if (name.text == "Pointer") {
                expect(K::LBracket, "expected '[' after 'Pointer'");
                Type pointee = parseTypeRef();
                expect(K::RBracket, "expected ']' after Pointer type parameter");
                base = Type::pointer(std::move(pointee));
            } else if (name.text == "Slice") {
                expect(K::LBracket, "expected '[' after 'Slice'");
                Type elem = parseTypeRef();
                expect(K::RBracket, "expected ']' after Slice type parameter");
                base = Type::sliceType(std::move(elem));
            } else if (name.text == "Array") {
                expect(K::LBracket, "expected '[' after 'Array'");
                Type elem = parseTypeRef();
                expect(K::Comma, "expected ',' in Array[T, N]");
                Token sz = expect(K::Number, "expected array size");
                if (sz.magnitude == 0) fail("array size must be greater than zero, found 0");
                expect(K::RBracket, "expected ']' after Array size");
                base = Type::arrayType(std::move(elem), static_cast<unsigned>(sz.magnitude));
            } else if (eat(K::LBracket)) {
                std::vector<Type> typeArgs;
                do {
                    typeArgs.push_back(parseTypeRef());
                } while (eat(K::Comma));
                expect(K::RBracket, "expected ']' after type arguments");
                base = instantiateGenericRecord(name.text, typeArgs, name.line);
            } else {
                Token lastTok = name;
                std::string modQual;
                while (eat(K::Dot)) {
                    if (modQual.empty()) modQual = lastTok.text;
                    else modQual += "." + lastTok.text;
                    lastTok = expect(K::Id, "expected type name after '.'");
                }
                if (eat(K::LBracket)) {
                    std::vector<Type> typeArgs;
                    do {
                        typeArgs.push_back(parseTypeRef());
                    } while (eat(K::Comma));
                    expect(K::RBracket, "expected ']' after type arguments");
                    base = instantiateGenericRecord(lastTok.text, typeArgs, lastTok.line);
                } else {
                    base = resolveType(lastTok, modQual);
                }
            }
        } else {
            fail("expected type name");
        }
        base.isVolatile = isVol;
        if (isVol && base.kind == TypeKind::Pointer && base.pointeeType) {
            base.pointeeType->isVolatile = true;
        }
        if (eat(K::Range)) {
            int rline = t().line;
            bool isFl = (base.kind == TypeKind::Float);
            if (!base.integer() && !isFl) {
                throw Error("line " + std::to_string(rline) + ": 'range' constraint is only supported on integer and floating-point types");
            }
            auto [minI, minF] = parseRangeBound(isFl, rline);
            expect(K::DotDot, "expected '..' in range min..max");
            auto [maxI, maxF] = parseRangeBound(isFl, rline);
            base.hasRange = true;
            base.rangeIsFloat = isFl;
            base.rangeMinI = minI;
            base.rangeMaxI = maxI;
            base.rangeMinF = minF;
            base.rangeMaxF = maxF;
        }
        if (isUniq) {
            base.isUnique = true;
            base.uniqueId = ++nextUniqueTypeId_;
        }

        while (true) {
            if (eat(K::Pointer) || (at(K::Id) && t().text == "Pointer")) {
                if (at(K::Id)) pop();
                base = Type::pointer(std::move(base));
                if (isVol && base.pointeeType) base.pointeeType->isVolatile = true;
            } else if (eat(K::Smt_Pointer) || (at(K::Id) && (t().text == "Smt_Pointer" || t().text == "Smart_Pointer"))) {
                if (at(K::Id)) pop();
                base = Type::smartPointer(std::move(base));
            } else if (eat(K::Channel) || (at(K::Id) && (t().text == "Channel" || t().text == "channel"))) {
                if (at(K::Id)) pop();
                base = Type::channelType(std::move(base));
            } else if (eat(K::Atomic) || (at(K::Id) && (t().text == "Atomic" || t().text == "atomic"))) {
                if (at(K::Id)) pop();
                base = Type::atomicType(std::move(base));
            } else if (eat(K::Slice) || (at(K::Id) && t().text == "Slice")) {
                if (at(K::Id)) pop();
                base = Type::sliceType(std::move(base));
            } else if (eat(K::Task_Handle) || (at(K::Id) && (t().text == "Task_Handle" || t().text == "TaskHandle"))) {
                if (at(K::Id)) pop();
                base = Type::taskHandle(std::move(base));
            } else if (eat(K::Vector) || (at(K::Id) && (t().text == "Vector" || t().text == "vector"))) {
                if (at(K::Id)) pop();
                unsigned cap = 0;
                bool hasSize = false;
                if (eat(K::LBracket)) {
                    Token sz = expect(K::Number, "expected Vector element count in Vector[N]");
                    cap = static_cast<unsigned>(sz.magnitude);
                    expect(K::RBracket, "expected ']' after Vector element count");
                    hasSize = true;
                }
                base = Type::vectorType(std::move(base), cap, hasSize);
            } else if (eat(K::Block_Pointer) || (at(K::Id) && (t().text == "Block_Pointer" || t().text == "BlockPointer"))) {
                if (at(K::Id)) pop();
                std::vector<Type> params;
                if (eat(K::LParen)) {
                    if (!at(K::RParen)) {
                        do {
                            params.push_back(parseTypeRef());
                        } while (eat(K::Comma));
                    }
                    expect(K::RParen, "expected ')' after Block_Pointer parameter types");
                }
                base = Type::blockPointer(std::move(base), std::move(params));
            } else if (eat(K::Array) || (at(K::Id) && t().text == "Array")) {
                if (at(K::Id)) pop();
                expect(K::LBracket, "expected '[' after 'Array'");
                Token sz = expect(K::Number, "expected array size in Array[N]");
                if (sz.magnitude == 0) fail("array size must be greater than zero, found 0");
                expect(K::RBracket, "expected ']' after array size");
                base = Type::arrayType(std::move(base), static_cast<unsigned>(sz.magnitude));
            } else {
                break;
            }
        }
        if (eat(K::Or)) {
            Type err = parseTypeRef();
            base.errorType = std::make_shared<Type>(std::move(err));
        }
        if (isSec) base.isSecret = true;
        if (isVol) base.isVolatile = true;
        return base;
    }
    void preScanTypes() {
        for (std::size_t i = 0; i < ts.size(); ++i) {
            if (ts[i].kind == K::Record && i + 1 < ts.size() && ts[i + 1].kind == K::Id) {
                recordTypes.emplace(ts[i + 1].text, Type::recordType(ts[i + 1].text));
            } else if (ts[i].kind == K::Tagged && i + 2 < ts.size() && ts[i + 1].kind == K::Record && ts[i + 2].kind == K::Id) {
                recordTypes.emplace(ts[i + 2].text, Type::recordType(ts[i + 2].text));
            } else if (ts[i].kind == K::Enum && i + 1 < ts.size() && ts[i + 1].kind == K::Id) {
                unsigned bits = 32;
                bool isSigned = true;
                if (i + 3 < ts.size() && ts[i + 2].kind == K::Colon && ts[i + 3].kind == K::Id) {
                    const std::string& ut = ts[i + 3].text;
                    if (ut == "Signed_8") { bits = 8; isSigned = true; }
                    else if (ut == "Signed_16") { bits = 16; isSigned = true; }
                    else if (ut == "Signed_32") { bits = 32; isSigned = true; }
                    else if (ut == "Signed_64") { bits = 64; isSigned = true; }
                    else if (ut == "Unsigned_8") { bits = 8; isSigned = false; }
                    else if (ut == "Unsigned_16") { bits = 16; isSigned = false; }
                    else if (ut == "Unsigned_32") { bits = 32; isSigned = false; }
                    else if (ut == "Unsigned_64") { bits = 64; isSigned = false; }
                }
                enumTypes.emplace(ts[i + 1].text, Type::enumType(ts[i + 1].text, bits, isSigned));
            }
        }
    }
    std::unique_ptr<Expr> primary() {
        Token x = pop();
        std::unique_ptr<Expr> base;
        if (x.kind == K::Number) {
            auto e = make(Expr::Kind::Integer, x);
            e->magnitude = x.magnitude;
            base = std::move(e);
        } else if (x.kind == K::FloatNumber) {
            auto e = make(Expr::Kind::Floating, x);
            char* end = nullptr;
            e->floating = std::strtod(x.text.c_str(), &end);
            if (!end || *end || !std::isfinite(e->floating))
                throw Error("line " + std::to_string(x.line) + ": floating-point literal is out of range");
            base = std::move(e);
        } else if (x.kind == K::String) {
            base = make(Expr::Kind::String, x);
        } else if (x.kind == K::Character) {
            base = make(Expr::Kind::Character, x);
        } else if (x.kind == K::True || x.kind == K::False) {
            auto e = make(Expr::Kind::Boolean, x);
            e->boolean = x.kind == K::True;
            base = std::move(e);
        } else if (x.kind == K::Null) {
            base = make(Expr::Kind::NullLiteral, x);
        } else if (x.kind == K::Id && x.text == "NOTHING") {
            base = make(Expr::Kind::Nothing, x);
        } else if (x.kind == K::Address) {
            expect(K::LParen, "expected '(' after Address");
            auto target = expression();
            expect(K::RParen, "expected ')' after target in Address");
            auto e = make(Expr::Kind::Address, x);
            e->left = std::move(target);
            base = std::move(e);
        } else if (x.kind == K::Deref) {
            expect(K::LParen, "expected '(' after Deref");
            auto ptr = expression();
            expect(K::RParen, "expected ')' after pointer expression in Deref");
            auto derefExpr = make(Expr::Kind::Deref, x);
            derefExpr->left = std::move(ptr);
            base = std::move(derefExpr);
        } else if (x.kind == K::Cast) {
            Type target;
            if (eat(K::LBracket)) {
                target = parseTypeRef();
                expect(K::RBracket, "expected ']' after target type in Cast");
                expect(K::LParen, "expected '(' after Cast[T]");
                auto expr = expression();
                expect(K::RParen, "expected ')' after expression in Cast");
                auto e = make(Expr::Kind::Cast, x);
                e->targetType = std::move(target);
                e->left = std::move(expr);
                base = std::move(e);
            } else if (eat(K::LParen)) {
                target = parseTypeRef();
                expect(K::Comma, "expected ',' between type and expression in Cast(T, expr)");
                auto expr = expression();
                expect(K::RParen, "expected ')' after Cast(T, expr)");
                auto e = make(Expr::Kind::Cast, x);
                e->targetType = std::move(target);
                e->left = std::move(expr);
                base = std::move(e);
            } else {
                fail("expected '[' or '(' after Cast");
            }
        } else if (x.kind == K::Slice) {
            expect(K::LParen, "expected '(' after Slice");
            auto first = expression();
            auto e = make(Expr::Kind::SliceConstructor, x);
            e->left = std::move(first);
            if (eat(K::Comma)) {
                e->right = expression();
            }
            expect(K::RParen, "expected ')' after Slice(...) arguments");
            base = std::move(e);
        } else if (x.kind == K::Channel || (x.kind == K::Id && (x.text == "Channel" || x.text == "Channel_Open" || x.text == "Channel_Create") && at(K::LBracket))) {
            expect(K::LBracket, "expected '[' after Channel");
            Type elem = parseTypeRef();
            expect(K::RBracket, "expected ']' after Channel element type");
            expect(K::LParen, "expected '(' after Channel[T]");
            auto cap = expression();
            expect(K::RParen, "expected ')' after Channel capacity");
            auto e = make(Expr::Kind::Call, x);
            e->text = "Channel_Create";
            e->targetType = Type::channelType(std::move(elem));
            e->arguments.push_back(std::move(cap));
            base = std::move(e);
        } else if (x.kind == K::Move) {
            auto e = make(Expr::Kind::Move, x);
            e->left = primary();
            base = std::move(e);
        } else if (x.kind == K::Copy) {
            auto e = make(Expr::Kind::Copy, x);
            e->left = primary();
            base = std::move(e);
        } else if (x.kind == K::Borrow) {
            auto e = make(Expr::Kind::Borrow, x);
            e->left = primary();
            base = std::move(e);
        } else if (x.kind == K::Try) {
            auto tryExpr = make(Expr::Kind::Try, x);
            tryExpr->left = expression(8);
            if (eat(K::Or)) {
                tryExpr->right = expression(8);
            } else if (at(K::Id) && t().text == "Fallback") {
                pop();
                tryExpr->right = expression(8);
            }
            base = std::move(tryExpr);
        } else if (x.kind == K::Allocate) {
            expect(K::LParen, "expected '(' after Allocate");
            auto count = expression();
            expect(K::RParen, "expected ')' after Allocate argument");
            auto e = make(Expr::Kind::Allocate, x);
            e->arguments.push_back(std::move(count));
            base = std::move(e);
        } else if (x.kind == K::Resize) {
            expect(K::LParen, "expected '(' after Resize");
            auto ptr = expression();
            expect(K::Comma, "expected ',' between pointer and new count in Resize");
            auto count = expression();
            expect(K::RParen, "expected ')' after Resize arguments");
            auto e = make(Expr::Kind::Resize, x);
            e->arguments.push_back(std::move(ptr));
            e->arguments.push_back(std::move(count));
            base = std::move(e);
        } else if (x.kind == K::Release) {
            expect(K::LParen, "expected '(' after Release");
            auto ptr = expression();
            expect(K::RParen, "expected ')' after Release argument");
            auto e = make(Expr::Kind::Release, x);
            e->arguments.push_back(std::move(ptr));
            base = std::move(e);
        } else if (x.kind == K::Spawn) {
            bool isPrivileged = false;
            if (at(K::Id) && (t().text == "Privileged" || t().text == "privileged")) {
                pop();
                isPrivileged = true;
            }
            if (at(K::Id) && (t().text == "Task" || t().text == "task") && pos + 1 < ts.size() && (ts[pos + 1].kind == K::Id || ts[pos + 1].kind == K::LParen)) {
                pop();
            }
            auto target = primary();
            if (target->kind != Expr::Kind::Call) {
                throw Error("line " + std::to_string(x.line) + ": Spawn requires a procedure call, e.g. 'Spawn Calculate(10)'");
            }
            auto e = make(Expr::Kind::Spawn, x);
            e->isPrivileged = isPrivileged;
            e->arguments.push_back(std::move(target));
            parseSpawnClauses(*e);
            base = std::move(e);
        } else if (x.kind == K::Wrapping) {
            expect(K::LParen, "expected '(' after Wrapping");
            auto inner = expression();
            expect(K::RParen, "expected ')' after Wrapping expression");
            std::function<void(Expr&)> markWrap = [&](Expr& node) {
                node.isWrapping = true;
                if (node.left) markWrap(*node.left);
                if (node.right) markWrap(*node.right);
            };
            markWrap(*inner);
            base = std::move(inner);
        } else if (x.kind == K::Join || (x.kind == K::Id && (x.text == "Await" || x.text == "await") && !at(K::LParen) && !at(K::Newline) && !at(K::Eof))) {
            if (at(K::Id) && (t().text == "Task" || t().text == "task") && pos + 1 < ts.size() && (ts[pos + 1].kind == K::Id || ts[pos + 1].kind == K::LParen)) pop();
            auto task = primary();
            auto e = make(Expr::Kind::Join, x);
            e->arguments.push_back(std::move(task));
            if (eat(K::Within) || (at(K::Id) && (t().text == "within" || t().text == "Within"))) {
                if (at(K::Id)) pop();
                auto timeout = expression();
                e->arguments.push_back(std::move(timeout));
            }
            base = std::move(e);
        } else if (x.kind == K::Pow || (x.kind == K::Id && x.text == "Pow" && at(K::LParen))) {
            expect(K::LParen, "expected '(' after Pow");
            auto baseVal = expression();
            expect(K::Comma, "expected ',' in Pow(Base, Exp)");
            auto expVal = expression();
            expect(K::RParen, "expected ')' after Pow arguments");
            Token powTok{K::Pow, "pow", x.line, 0, currentSourceIndex};
            base = make(Expr::Kind::Binary, powTok, std::move(baseVal), std::move(expVal));
        } else if (x.kind == K::To_String || (x.kind == K::Id && (x.text == "To_String" || x.text == "ToString") && at(K::LParen))) {
            expect(K::LParen, "expected '(' after To_String");
            auto arg = expression();
            expect(K::RParen, "expected ')' after To_String argument");
            Token strTok{K::To_String, "To_String", x.line, 0, currentSourceIndex};
            auto e = make(Expr::Kind::Call, strTok);
            e->text = "To_String";
            e->arguments.push_back(std::move(arg));
            base = std::move(e);
        } else if (x.kind == K::Id && x.text == "Pop" && at(K::LParen)) {
            expect(K::LParen, "expected '(' after Pop");
            auto vec = expression();
            expect(K::RParen, "expected ')' after Pop argument");
            auto e = make(Expr::Kind::Call, x);
            e->text = "Pop";
            e->arguments.push_back(std::move(vec));
            base = std::move(e);
        } else if (x.kind == K::Id) {
            if (isBuiltinType(x.text) && at(K::LParen)) {
                expect(K::LParen, "expected '(' after type name for cast");
                auto val = expression();
                expect(K::RParen, "expected ')' after cast expression");
                auto castExpr = make(Expr::Kind::Cast, x);
                castExpr->targetType = resolveType(x);
                castExpr->left = std::move(val);
                base = std::move(castExpr);
            } else {
                if (x.text == "Call" && at(K::Id)) {
                    fail("the 'Call' keyword has been removed from Loom; call functions directly as '" + t().text + "(...)'");
                }
                if (genericFunctionTemplates.count(x.text) && at(K::LBracket)) {
                    expect(K::LBracket, "expected '[' after generic block name");
                    std::vector<Type> typeArgs;
                    do {
                        typeArgs.push_back(parseTypeRef());
                    } while (eat(K::Comma));
                    expect(K::RBracket, "expected ']' after type arguments");
                    Function mono = instantiateGenericFunction(x.text, typeArgs, x.line);
                    std::string monoName = mono.name;
                    if (!instantiatedGenericFunctions.count(monoName)) {
                        instantiatedGenericFunctions.insert(monoName);
                        pendingInstantiatedFunctions.push_back(std::move(mono));
                    }
                    x.text = monoName;
                }
                if ((x.text == "For_All" || x.text == "Exists") && eat(K::LParen)) {
                    Token boundVar = expect(K::Id, "expected bound variable name in " + x.text);
                    expect(K::In, "expected 'in' after bound variable in " + x.text);
                    auto lo = expression();
                    expect(K::DotDot, "expected '..' in quantifier range");
                    auto hi = expression();
                    expect(K::Comma, "expected ',' after quantifier range");
                    auto body = expression();
                    expect(K::RParen, "expected ')' after quantifier body");
                    auto q = make(Expr::Kind::Quantifier, x);
                    q->text = x.text;
                    q->qualifier = boundVar.text;
                    q->left = std::move(lo);
                    q->right = std::move(hi);
                    q->arguments.push_back(std::move(body));
                    base = std::move(q);
                } else if (eat(K::LParen)) {
                    auto call = make(Expr::Kind::Call, x);
                    if (!at(K::RParen)) {
                        do { call->arguments.push_back(expression()); } while (eat(K::Comma));
                    }
                    expect(K::RParen, "expected ')' after function arguments");
                    if (x.text == "Declassify" && call->arguments.size() == 1) {
                        auto dc = make(Expr::Kind::Declassify, x, std::move(call->arguments[0]));
                        base = std::move(dc);
                    } else if (x.text == "Comptime" && call->arguments.size() == 1) {
                        auto ct = make(Expr::Kind::Comptime, x, std::move(call->arguments[0]));
                        base = std::move(ct);
                    } else if (x.text == "Old" && call->arguments.size() == 1) {
                        auto oldE = make(Expr::Kind::Old, x, std::move(call->arguments[0]));
                        base = std::move(oldE);
                    } else {
                        base = std::move(call);
                    }
                } else if (eat(K::Dot)) {
                    Token field = expectIdentOrWrite("expected field, enum variant, or function after '.'");
                    if (eat(K::LParen)) {
                        auto call = make(Expr::Kind::Call, field);
                        call->qualifier = x.text;
                        call->left = make(Expr::Kind::Variable, x);
                        if (!at(K::RParen)) {
                            do { call->arguments.push_back(expression()); } while (eat(K::Comma));
                        }
                        expect(K::RParen, "expected ')' after function arguments");
                        base = std::move(call);
                    } else if (at(K::LBrace)) {
                        pop();
                        auto recLit = make(Expr::Kind::RecordLiteral, field);
                        recLit->qualifier = x.text;
                        {
                            Type rt = resolveType(field, x.text);
                            if (rt.kind == TypeKind::Record) recLit->text = rt.name;
                        }
                        newlines();
                        if (!at(K::RBrace)) {
                            do {
                                newlines();
                                if (at(K::RBrace)) break;
                                Token fn = expect(K::Id, "expected field name in record literal");
                                expect(K::Colon, "expected ':' after field name in record literal");
                                auto fval = expression();
                                recLit->fieldNames.push_back(fn.text);
                                recLit->arguments.push_back(std::move(fval));
                                newlines();
                            } while (eat(K::Comma));
                        }
                        newlines();
                        expect(K::RBrace, "expected '}' after record literal fields");
                        base = std::move(recLit);
                    } else if (enumTypes.count(x.text)) {
                        Type et = resolveType(x);
                        x.text = (et.kind == TypeKind::Enum ? et.name : x.text) + "." + field.text;
                        base = make(Expr::Kind::EnumVariant, x);
                    } else {
                        auto var = make(Expr::Kind::Variable, x);
                        base = make(Expr::Kind::Member, field, std::move(var));
                    }
                } else if (at(K::LBrace)) {
                    pop();
                    auto recLit = make(Expr::Kind::RecordLiteral, x);
                    {
                        Type rt = resolveType(x);
                        if (rt.kind == TypeKind::Record) recLit->text = rt.name;
                    }
                    newlines();
                    if (!at(K::RBrace)) {
                        do {
                            newlines();
                            if (at(K::RBrace)) break;
                            Token fn = expect(K::Id, "expected field name in record literal");
                            expect(K::Colon, "expected ':' after field name in record literal");
                            auto fval = expression();
                            recLit->fieldNames.push_back(fn.text);
                            recLit->arguments.push_back(std::move(fval));
                            newlines();
                        } while (eat(K::Comma));
                    }
                    newlines();
                    expect(K::RBrace, "expected '}' after record literal fields");
                    base = std::move(recLit);
                } else if (x.text == "Comptime" && !at(K::Newline) && !at(K::Eof)) {
                    base = make(Expr::Kind::Comptime, x, expression());
                } else {
                    base = make(Expr::Kind::Variable, x);
                }
            }
        } else if (x.kind == K::LParen) {
            bool isClosure = false;
            size_t p = pos;
            int depth = 1;
            while (p < ts.size()) {
                if (ts[p].kind == K::LParen) depth++;
                else if (ts[p].kind == K::RParen) {
                    depth--;
                    if (depth == 0) {
                        if (p + 1 < ts.size() && ts[p + 1].kind == K::FatArrow) isClosure = true;
                        break;
                    }
                } else if (ts[p].kind == K::Newline || ts[p].kind == K::Eof) {
                    break;
                }
                p++;
            }
            if (isClosure) {
                auto closure = make(Expr::Kind::Closure, x);
                if (!at(K::RParen)) {
                    do {
                        Token paramName = expect(K::Id, "expected parameter name in closure");
                        expect(K::Colon, "expected ':' after closure parameter name");
                        Type paramType = parseTypeRef();
                        closure->closureParams.push_back({paramName.text, paramType});
                    } while (eat(K::Comma));
                }
                expect(K::RParen, "expected ')' after closure parameters");
                expect(K::FatArrow, "expected '=>' after closure parameter list");
                closure->closureBodyExpr = expression();
                base = std::move(closure);
            } else {
                auto first = expression();
                if (eat(K::Comma)) {
                    auto tup = make(Expr::Kind::TupleLiteral, x);
                    tup->arguments.push_back(std::move(first));
                    do {
                        newlines();
                        if (at(K::RParen)) break;
                        tup->arguments.push_back(expression());
                        newlines();
                    } while (eat(K::Comma));
                    expect(K::RParen, "expected ')' to close tuple expression");
                    base = std::move(tup);
                } else {
                    expect(K::RParen, "expected ')' to close expression");
                    base = std::move(first);
                }
            }
        } else if (x.kind == K::Minus || x.kind == K::Not || x.kind == K::Tilde) {
            auto u = make(Expr::Kind::Unary, x, primary());
            if (x.kind == K::Tilde) u->text = "~";
            else if (x.kind == K::Not) u->text = "not";
            return u;
        } else if (x.kind == K::LBrace) {
            newlines();
            if (at(K::RBrace)) {
                pop();
                base = make(Expr::Kind::ArrayLiteral, x);
            } else {
                auto first = expression();
                if (eat(K::Colon)) {
                    auto firstVal = expression();
                    auto hmapLit = make(Expr::Kind::HMapLiteral, x);
                    hmapLit->arguments.push_back(std::move(first));
                    hmapLit->arguments.push_back(std::move(firstVal));
                    newlines();
                    while (eat(K::Comma)) {
                        newlines();
                        if (at(K::RBrace)) break;
                        auto k = expression();
                        expect(K::Colon, "expected ':' between key and value in HMap literal");
                        auto v = expression();
                        hmapLit->arguments.push_back(std::move(k));
                        hmapLit->arguments.push_back(std::move(v));
                        newlines();
                    }
                    newlines();
                    expect(K::RBrace, "expected '}' after HMap literal");
                    base = std::move(hmapLit);
                } else {
                    auto lit = make(Expr::Kind::ArrayLiteral, x);
                    lit->arguments.push_back(std::move(first));
                    newlines();
                    while (eat(K::Comma)) {
                        newlines();
                        if (at(K::RBrace)) break;
                        lit->arguments.push_back(expression());
                        newlines();
                    }
                    newlines();
                    expect(K::RBrace, "expected '}' after array elements");
                    base = std::move(lit);
                }
            }
        } else if (x.kind == K::Unsupported) {
            throw Error("line " + std::to_string(x.line) + ": unsupported keyword '" + x.text + "'");
        } else {
            throw Error("line " + std::to_string(x.line) + ": expected expression");
        }

        while (at(K::Dot) || at(K::LBracket)) {
            if (eat(K::Dot)) {
                Token field = expectIdentOrWrite("expected field after '.'");
                if (field.text == "On_Error") {
                    expect(K::LParen, "expected '(' after On_Error");
                    Token actionTok = expect(K::Id, "expected error action (Panic, Ignore, Propagate) in On_Error");
                    std::string actionName = actionTok.text;
                    while (eat(K::Dot)) {
                        Token sub = expect(K::Id, "expected action identifier");
                        actionName = sub.text;
                    }
                    expect(K::RParen, "expected ')' after On_Error action");
                    auto onErr = make(Expr::Kind::OnError, field);
                    onErr->left = std::move(base);
                    onErr->text = actionName;
                    base = std::move(onErr);
                    continue;
                }
                if (eat(K::LParen)) {
                    auto call = make(Expr::Kind::Call, field);
                    if (auto qual = flattenDottedExpr(*base)) {
                        call->qualifier = *qual;
                    }
                    call->left = std::move(base);
                    if (!at(K::RParen)) {
                        do { call->arguments.push_back(expression()); } while (eat(K::Comma));
                    }
                    expect(K::RParen, "expected ')' after function arguments");
                    base = std::move(call);
                } else if (at(K::LBrace)) {
                    auto qual = flattenDottedExpr(*base);
                    if (!qual) fail("record literal qualifier must be a module path");
                    pop();
                    auto recLit = make(Expr::Kind::RecordLiteral, field);
                    recLit->qualifier = *qual;
                    newlines();
                    if (!at(K::RBrace)) {
                        do {
                            newlines();
                            if (at(K::RBrace)) break;
                            Token fn = expect(K::Id, "expected field name in record literal");
                            expect(K::Colon, "expected ':' after field name in record literal");
                            auto fval = expression();
                            recLit->fieldNames.push_back(fn.text);
                            recLit->arguments.push_back(std::move(fval));
                            newlines();
                        } while (eat(K::Comma));
                    }
                    newlines();
                    expect(K::RBrace, "expected '}' after record literal");
                    base = std::move(recLit);
                } else {
                    base = make(Expr::Kind::Member, field, std::move(base));
                }
            } else if (eat(K::LBracket)) {
                auto startIdx = expression();
                if (eat(K::DotDot)) {
                    auto endIdx = expression();
                    expect(K::RBracket, "expected ']' after slice range");
                    auto subSlice = make(Expr::Kind::SubSlice, x);
                    subSlice->left = std::move(base);
                    subSlice->arguments.push_back(std::move(startIdx));
                    subSlice->arguments.push_back(std::move(endIdx));
                    base = std::move(subSlice);
                } else {
                    expect(K::RBracket, "expected ']' after index");
                    auto indexed = make(Expr::Kind::Index, x);
                    indexed->left = std::move(base);
                    indexed->right = std::move(startIdx);
                    base = std::move(indexed);
                }
            }
        }
        return base;
    }
    std::unique_ptr<Expr> expression(int minPrec = 1) {
        auto lhs = primary();
        while (precedence(t().kind) >= minPrec || at(K::As)) {
            if (at(K::As)) {
                if (minPrec > 10) break;
                Token asTok = pop();
                Type target = parseTypeRef();
                auto castExpr = make(Expr::Kind::Cast, asTok);
                castExpr->targetType = std::move(target);
                castExpr->left = std::move(lhs);
                lhs = std::move(castExpr);
                continue;
            }
            Token op = pop();
            if (op.kind == K::Ampersand) op.text = "&";
            else if (op.kind == K::Pipe) op.text = "|";
            else if (op.kind == K::Caret) op.text = "^";
            else if (op.kind == K::And) op.text = "and";
            else if (op.kind == K::Or) op.text = "or";
            const int p = precedence(op.kind);
            lhs = make(Expr::Kind::Binary, op, std::move(lhs), expression(p + 1));
        }
        return lhs;
    }
    void endPair([[maybe_unused]] const std::string& name, const std::string& kind) {
        expect(K::End, "expected 'End " + kind + "' before function end");
        Token close = expect(kind == "If" ? K::If : (kind == "Match" ? K::Match : K::Loop), "expected 'End " + kind + "'");
        (void)close;
    }
    static bool hasInterpolation(const std::string& str) {
        for (std::size_t i = 0; i < str.size(); ++i) {
            if (str[i] == '\\') {
                ++i;
                continue;
            }
            if (str[i] == '<') {
                std::size_t close = str.find('>', i + 1);
                if (close != std::string::npos && close > i + 1) {
                    std::string inner = str.substr(i + 1, close - (i + 1));
                    std::size_t start = inner.find_first_not_of(" \t");
                    if (start != std::string::npos &&
                        (std::isalnum(static_cast<unsigned char>(inner[start])) || inner[start] == '_')) {
                        return true;
                    }
                }
            }
        }
        return false;
    }
    void parseInterpolatedWrite(const Token& strTok, std::vector<std::unique_ptr<Expr>>& out) {
        const std::string& str = strTok.text;
        std::size_t i = 0;
        std::string textBuf;
        while (i < str.size()) {
            if (str[i] == '\\' && i + 1 < str.size() && (str[i + 1] == '<' || str[i + 1] == '>')) {
                textBuf += str[i + 1];
                i += 2;
                continue;
            }
            if (str[i] == '<') {
                std::size_t close = str.find('>', i + 1);
                if (close != std::string::npos) {
                    std::string exprCode = str.substr(i + 1, close - (i + 1));
                    std::size_t start = exprCode.find_first_not_of(" \t");
                    if (start != std::string::npos &&
                        (std::isalnum(static_cast<unsigned char>(exprCode[start])) || exprCode[start] == '_')) {
                        std::string spec;
                        int parenDepth = 0;
                        std::size_t colon = std::string::npos;
                        for (std::size_t k = start; k < exprCode.size(); ++k) {
                            if (exprCode[k] == '(' || exprCode[k] == '[' || exprCode[k] == '{') parenDepth++;
                            else if (exprCode[k] == ')' || exprCode[k] == ']' || exprCode[k] == '}') parenDepth--;
                            else if (exprCode[k] == ':' && parenDepth == 0) {
                                colon = k;
                            }
                        }
                        if (colon != std::string::npos) {
                            spec = exprCode.substr(colon + 1);
                            auto sStart = spec.find_first_not_of(" \t");
                            auto sEnd = spec.find_last_not_of(" \t");
                            if (sStart != std::string::npos) spec = spec.substr(sStart, sEnd - sStart + 1);
                            else spec.clear();
                            exprCode = exprCode.substr(0, colon);
                        }
                        if (!textBuf.empty()) {
                            Token t{K::String, textBuf, strTok.line, 0, strTok.sourceIndex};
                            out.push_back(make(Expr::Kind::String, t));
                            textBuf.clear();
                        }
                        auto exprTokens = Lexer(exprCode, strTok.sourceIndex).run();
                        while (!exprTokens.empty() && exprTokens.back().kind == K::Eof)
                            exprTokens.pop_back();
                        for (auto& tok : exprTokens) {
                            tok.line = strTok.line;
                        }
                        exprTokens.push_back({K::Eof, "<eof>", strTok.line, 0, strTok.sourceIndex});
                        Parser subParser(std::move(exprTokens));
                        subParser.recordTypes = recordTypes;
                        subParser.enumTypes = enumTypes;
                        auto parsed = subParser.expression();
                        parsed->formatSpec = spec;
                        out.push_back(std::move(parsed));
                        i = close + 1;
                        continue;
                    }
                }
            }
            textBuf += str[i++];
        }
        if (!textBuf.empty()) {
            Token t{K::String, textBuf, strTok.line, 0, strTok.sourceIndex};
            out.push_back(make(Expr::Kind::String, t));
        }
    }
    void parseWriteStatement(Stmt& s, const std::string& callName) {
        s.kind = Stmt::Kind::Write;
        s.name = callName;
        expect(K::LParen, "expected '(' after " + callName);
        auto parseOneArg = [&](std::vector<std::unique_ptr<Expr>>& targetList) {
            if (at(K::String)) {
                Token strTok = pop();
                if (hasInterpolation(strTok.text)) {
                    parseInterpolatedWrite(strTok, targetList);
                } else {
                    targetList.push_back(make(Expr::Kind::String, strTok));
                }
            } else {
                targetList.push_back(expression());
            }
        };

        std::vector<std::unique_ptr<Expr>> args;
        if (!at(K::RParen)) {
            parseOneArg(args);
            while (eat(K::Comma)) {
                parseOneArg(args);
            }
        } else {
            Token emptyStr{K::String, "", s.line, 0, currentSourceIndex};
            args.push_back(make(Expr::Kind::String, emptyStr));
        }
        expect(K::RParen, "expected ')' after " + callName + " argument");

        if (args.size() == 1) {
            s.expr = std::move(args[0]);
        } else {
            s.writeArgs = std::move(args);
        }
    }
    Stmt parseSingleStmt() {
        Token x = t();
        Stmt s;
        s.line = x.line;
        s.column = x.column;
        s.length = static_cast<int>(x.length > 0 ? x.length : 1);
        if (at(K::LParen)) {
            size_t look = pos + 1;
            bool isTupleAssign = false;
            while (look < ts.size() && ts[look].kind == K::Id) {
                look++;
                if (look < ts.size() && ts[look].kind == K::Comma) {
                    look++;
                    continue;
                }
                if (look < ts.size() && ts[look].kind == K::RParen) {
                    look++;
                    if (look < ts.size() && ts[look].kind == K::Assign) {
                        isTupleAssign = true;
                    }
                    break;
                }
                break;
            }
            if (isTupleAssign) {
                pop();
                s.kind = Stmt::Kind::MultiAssign;
                do {
                    Token targetTok = expect(K::Id, "expected identifier in tuple unpacking");
                    s.multiTargets.push_back(targetTok.text);
                } while (eat(K::Comma));
                expect(K::RParen, "expected ')' after tuple targets");
                expect(K::Assign, "expected '=' after tuple unpacking targets");
                s.expr = expression();
                return s;
            }
        }
        if (eat(K::Give)) {
            s.kind = Stmt::Kind::Give;
            s.expr = expression();
        } else if (eat(K::Print) || (at(K::Id) && (t().text == "Print" || t().text == "print" || t().text == "Print_Line") && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen)) {
            std::string pName = "Print";
            if (at(K::Id)) {
                if (t().text == "Print_Line") pName = "Print_Line";
                pop();
            }
            parseWriteStatement(s, pName);
        } else if (eat(K::Write) || (at(K::Id) && (t().text == "Write" || t().text == "write" || t().text == "Write_Line") && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen)) {
            std::string wName = "Write";
            if (at(K::Id)) {
                if (t().text == "Write_Line") wName = "Write_Line";
                pop();
            }
            parseWriteStatement(s, wName);
        } else if (at(K::Id) && t().text == "Write_UART" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
            Token t_uart = pop();
            parseWriteStatement(s, t_uart.text);
        } else if (eat(K::Exit)) {
            s.kind = Stmt::Kind::Exit;
            if (at(K::LParen)) {
                expect(K::LParen, "expected '(' after Exit");
                s.expr = expression();
                expect(K::RParen, "expected ')' after exit code");
            }
        } else if (eat(K::Skip)) {
            s.kind = Stmt::Kind::Skip;
        } else if (eat(K::Cancel) || (at(K::Id) && (t().text == "Cancel" || t().text == "cancel") && pos + 1 < ts.size() && ts[pos + 1].kind != K::Equal)) {
            if (at(K::Id)) pop();
            if (at(K::Id) && (t().text == "Task" || t().text == "task") && pos + 1 < ts.size() && (ts[pos + 1].kind == K::Id || ts[pos + 1].kind == K::LParen)) pop();
            auto task = primary();
            Token cancelTok{K::Cancel, "Cancel", s.line, 0, currentSourceIndex};
            auto e = make(Expr::Kind::Call, cancelTok);
            e->text = "__loom_task_cancel";
            e->arguments.push_back(std::move(task));
            s.kind = Stmt::Kind::Call;
            s.expr = std::move(e);
        } else if (at(K::Id) && t().text == "Append" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
            Token appTok = pop();
            expect(K::LParen, "expected '(' after Append");
            auto vec = expression();
            expect(K::Comma, "expected ',' between vector and item in Append");
            auto item = expression();
            expect(K::RParen, "expected ')' after Append arguments");
            auto e = make(Expr::Kind::Call, appTok);
            e->text = "Append";
            e->arguments.push_back(std::move(vec));
            e->arguments.push_back(std::move(item));
            s.kind = Stmt::Kind::Call;
            s.expr = std::move(e);
        } else if (at(K::Release)) {
            Token relTok = pop();
            expect(K::LParen, "expected '(' after Release");
            auto ptr = expression();
            expect(K::RParen, "expected ')' after pointer expression in Release");
            auto e = make(Expr::Kind::Release, relTok);
            e->arguments.push_back(std::move(ptr));
            s.kind = Stmt::Kind::Call;
            s.expr = std::move(e);
        } else if (at(K::Spawn)) {
            Token spawnTok = pop();
            bool isPrivileged = false;
            if (at(K::Id) && (t().text == "Privileged" || t().text == "privileged")) {
                pop();
                isPrivileged = true;
            }
            if (at(K::Id) && (t().text == "Task" || t().text == "task") && pos + 1 < ts.size() && (ts[pos + 1].kind == K::Id || ts[pos + 1].kind == K::LParen)) {
                pop();
            }
            auto target = primary();
            if (target->kind != Expr::Kind::Call) {
                throw Error("line " + std::to_string(spawnTok.line) + ": Spawn requires a procedure call, e.g. 'Spawn Calculate(10)'");
            }
            auto e = make(Expr::Kind::Spawn, spawnTok);
            e->isPrivileged = isPrivileged;
            e->arguments.push_back(std::move(target));
            parseSpawnClauses(*e);
            s.kind = Stmt::Kind::Call;
            s.expr = std::move(e);
        } else if (at(K::Join)) {
            Token joinTok = pop();
            if (at(K::Id) && (t().text == "Task" || t().text == "task") && pos + 1 < ts.size() && (ts[pos + 1].kind == K::Id || ts[pos + 1].kind == K::LParen)) pop();
            auto task = primary();
            auto e = make(Expr::Kind::Join, joinTok);
            e->arguments.push_back(std::move(task));
            if (eat(K::Within) || (at(K::Id) && (t().text == "within" || t().text == "Within"))) {
                if (at(K::Id)) pop();
                auto timeout = expression();
                e->arguments.push_back(std::move(timeout));
            }
            s.kind = Stmt::Kind::Call;
            s.expr = std::move(e);
        } else if (at(K::Deref)) {
            Token derefTok = pop();
            expect(K::LParen, "expected '(' after Deref");
            auto ptr = expression();
            expect(K::RParen, "expected ')' after pointer expression in Deref");
            auto target = make(Expr::Kind::Deref, derefTok);
            target->left = std::move(ptr);
            while (at(K::Dot) || at(K::LBracket)) {
                if (eat(K::Dot)) {
                    Token field = expectIdentOrWrite("expected field name after '.'");
                    target = make(Expr::Kind::Member, field, std::move(target));
                } else if (eat(K::LBracket)) {
                    auto idx = expression();
                    expect(K::RBracket, "expected ']' after index");
                    auto indexed = make(Expr::Kind::Index, derefTok);
                    indexed->left = std::move(target);
                    indexed->right = std::move(idx);
                    target = std::move(indexed);
                }
            }
            if (isCompoundAssign(t().kind)) {
                Token op = pop();
            if (op.kind == K::Ampersand) op.text = "&";
            else if (op.kind == K::Pipe) op.text = "|";
            else if (op.kind == K::Caret) op.text = "^";
            else if (op.kind == K::And) op.text = "and";
            else if (op.kind == K::Or) op.text = "or";
                Token binOp = compoundToBinaryToken(op);
                auto val = expression();
                s.kind = Stmt::Kind::TargetAssign;
                s.target = cloneExpr(*target);
                s.expr = make(Expr::Kind::Binary, binOp, std::move(target), std::move(val));
            } else {
                expect(K::Assign, "expected '=' in assignment");
                auto val = expression();
                s.kind = Stmt::Kind::TargetAssign;
                s.target = std::move(target);
                s.expr = std::move(val);
            }
        } else if (eat(K::Use)) {
            Token modTok = expect(K::Id, "expected module name after use");
            s.kind = Stmt::Kind::Use;
            s.name = modTok.text;
            return s;
        } else if (at(K::Id) || (at(K::Lock) && pos + 1 < ts.size() && (ts[pos + 1].kind == K::Dot || ts[pos + 1].kind == K::Assign || ts[pos + 1].kind == K::LParen))) {
            if (at(K::Lock)) {
                ts[pos].kind = K::Id;
            }
            if (pos + 1 < ts.size() && ts[pos + 1].kind == K::Comma) {
                size_t look = pos;
                bool isMultiAssign = false;
                while (look < ts.size() && ts[look].kind == K::Id) {
                    look++;
                    if (look < ts.size() && ts[look].kind == K::Comma) {
                        look++;
                        continue;
                    }
                    if (look < ts.size() && ts[look].kind == K::Assign) {
                        isMultiAssign = true;
                    }
                    break;
                }
                if (isMultiAssign) {
                    s.kind = Stmt::Kind::MultiAssign;
                    do {
                        Token targetTok = expect(K::Id, "expected identifier in multi-value assignment");
                        s.multiTargets.push_back(targetTok.text);
                    } while (eat(K::Comma));
                    expect(K::Assign, "expected '=' in multi-value assignment");
                    s.expr = expression();
                    return s;
                }
            }
            Token id = pop();
            if (id.text == "Call" && at(K::Id)) {
                fail("the 'Call' keyword has been removed from Loom; call procedures directly as '" + t().text + "(...)'");
            }
            if ((id.text == "Write_UART" ||
                 ((id.text == "Write_Str" || id.text == "Print" || id.text == "Print_Line" || id.text == "Write" || id.text == "Write_Line") &&
                  pos + 1 < ts.size() && ts[pos + 1].kind == K::String && hasInterpolation(ts[pos + 1].text))) &&
                at(K::LParen)) {
                parseWriteStatement(s, id.text);
                return s;
            }
            if (eat(K::Dot)) {
                std::vector<Token> parts;
                parts.push_back(id);
                do {
                    parts.push_back(expectIdentOrWrite("expected record field or function name after '.'"));
                } while (eat(K::Dot));

                auto buildLeftChain = [&](std::size_t upto) {
                    auto node = make(Expr::Kind::Variable, parts[0]);
                    for (std::size_t idx = 1; idx < upto; ++idx) {
                        node = make(Expr::Kind::Member, parts[idx], std::move(node));
                    }
                    return node;
                };
                auto joinPrefix = [&](std::size_t upto) {
                    std::string q = parts[0].text;
                    for (std::size_t idx = 1; idx < upto; ++idx) {
                        q += "." + parts[idx].text;
                    }
                    return q;
                };

                const Token& lastPart = parts.back();
                if (at(K::LParen)) {
                    if (lastPart.text == "Write_UART" ||
                        ((lastPart.text == "Write_Str" || lastPart.text == "Print" || lastPart.text == "Print_Line" ||
                          lastPart.text == "Write" || lastPart.text == "Write_Line") &&
                         pos + 1 < ts.size() && ts[pos + 1].kind == K::String && hasInterpolation(ts[pos + 1].text))) {
                        parseWriteStatement(s, lastPart.text);
                        return s;
                    }
                    expect(K::LParen, "expected '(' after function name");
                    auto callExpr = make(Expr::Kind::Call, lastPart);
                    callExpr->qualifier = joinPrefix(parts.size() - 1);
                    callExpr->left = buildLeftChain(parts.size() - 1);
                    if (!at(K::RParen)) {
                        do { callExpr->arguments.push_back(expression()); } while (eat(K::Comma));
                    }
                    expect(K::RParen, "expected ')' after arguments");
                    while (at(K::Dot)) {
                        eat(K::Dot);
                        Token nextField = expectIdentOrWrite("expected method or On_Error after '.'");
                        if (nextField.text == "On_Error") {
                            expect(K::LParen, "expected '(' after On_Error");
                            Token actionTok = expect(K::Id, "expected error action (Panic, Ignore, Propagate) in On_Error");
                            std::string actionName = actionTok.text;
                            while (eat(K::Dot)) {
                                Token sub = expect(K::Id, "expected action identifier");
                                actionName = sub.text;
                            }
                            expect(K::RParen, "expected ')' after On_Error action");
                            auto onErr = make(Expr::Kind::OnError, nextField);
                            onErr->left = std::move(callExpr);
                            onErr->text = actionName;
                            callExpr = std::move(onErr);
                            continue;
                        }
                        if (eat(K::LParen)) {
                            auto chained = make(Expr::Kind::Call, nextField);
                            chained->left = std::move(callExpr);
                            if (!at(K::RParen)) {
                                do { chained->arguments.push_back(expression()); } while (eat(K::Comma));
                            }
                            expect(K::RParen, "expected ')' after arguments");
                            callExpr = std::move(chained);
                        } else {
                            auto chained = make(Expr::Kind::Call, nextField);
                            chained->left = std::move(callExpr);
                            callExpr = std::move(chained);
                        }
                    }
                    s.kind = Stmt::Kind::Call;
                    s.expr = std::move(callExpr);
                    return s;
                }
                if (at(K::Newline) || at(K::Eof) || at(K::End) || at(K::When) || at(K::Else)) {
                    auto callExpr = make(Expr::Kind::Call, lastPart);
                    callExpr->qualifier = joinPrefix(parts.size() - 1);
                    callExpr->left = buildLeftChain(parts.size() - 1);
                    s.kind = Stmt::Kind::Call;
                    s.expr = std::move(callExpr);
                    return s;
                }
                if (parts.size() == 2) {
                    s.kind = Stmt::Kind::Assign;
                    s.name = parts[0].text;
                    s.member = parts[1].text;
                    if (isCompoundAssign(t().kind)) {
                        Token op = pop();
            if (op.kind == K::Ampersand) op.text = "&";
            else if (op.kind == K::Pipe) op.text = "|";
            else if (op.kind == K::Caret) op.text = "^";
            else if (op.kind == K::And) op.text = "and";
            else if (op.kind == K::Or) op.text = "or";
                        Token binOp = compoundToBinaryToken(op);
                        auto rhs = expression();
                        auto lhsMember = make(Expr::Kind::Member, parts[1], make(Expr::Kind::Variable, parts[0]));
                        s.expr = make(Expr::Kind::Binary, binOp, std::move(lhsMember), std::move(rhs));
                    } else if (at(K::Newline) || at(K::Eof) || at(K::RBrace) || at(K::End) || at(K::When) || at(K::Else)) {
                        auto callExpr = make(Expr::Kind::Call, lastPart);
                        callExpr->qualifier = joinPrefix(parts.size() - 1);
                        callExpr->left = buildLeftChain(parts.size() - 1);
                        s.kind = Stmt::Kind::Call;
                        s.expr = std::move(callExpr);
                        return s;
                    } else {
                        expect(K::Assign, "expected '=' after record field");
                        s.expr = expression();
                    }
                } else {
                    auto target = buildLeftChain(parts.size());
                    if (isCompoundAssign(t().kind)) {
                        Token op = pop();
                        Token binOp = compoundToBinaryToken(op);
                        auto rhs = expression();
                        s.kind = Stmt::Kind::TargetAssign;
                        s.target = cloneExpr(*target);
                        s.expr = make(Expr::Kind::Binary, binOp, std::move(target), std::move(rhs));
                    } else if (at(K::Newline) || at(K::Eof) || at(K::RBrace) || at(K::End) || at(K::When) || at(K::Else)) {
                        auto callExpr = make(Expr::Kind::Call, lastPart);
                        callExpr->qualifier = joinPrefix(parts.size() - 1);
                        callExpr->left = buildLeftChain(parts.size() - 1);
                        s.kind = Stmt::Kind::Call;
                        s.expr = std::move(callExpr);
                        return s;
                    } else {
                        expect(K::Assign, "expected '=' after record field");
                        s.kind = Stmt::Kind::TargetAssign;
                        s.target = std::move(target);
                        s.expr = expression();
                    }
                }
            } else if (at(K::LParen)) {
                expect(K::LParen, "expected '(' after procedure name");
                auto callExpr = make(Expr::Kind::Call, id);
                if (!at(K::RParen)) {
                    do { callExpr->arguments.push_back(expression()); } while (eat(K::Comma));
                }
                expect(K::RParen, "expected ')' after arguments");
                s.kind = Stmt::Kind::Call;
                s.expr = std::move(callExpr);
                return s;
            } else if (eat(K::LBracket)) {
                auto idx = expression();
                expect(K::RBracket, "expected ']' after index");
                auto target = make(Expr::Kind::Index, id);
                target->left = make(Expr::Kind::Variable, id);
                target->right = std::move(idx);
                while (at(K::Dot) || at(K::LBracket)) {
                    if (eat(K::Dot)) {
                        Token field = expectIdentOrWrite("expected field name after '.'");
                        target = make(Expr::Kind::Member, field, std::move(target));
                    } else if (eat(K::LBracket)) {
                        auto nextIdx = expression();
                        expect(K::RBracket, "expected ']' after index");
                        auto indexed = make(Expr::Kind::Index, id);
                        indexed->left = std::move(target);
                        indexed->right = std::move(nextIdx);
                        target = std::move(indexed);
                    }
                }
                if (isCompoundAssign(t().kind)) {
                    Token op = pop();
            if (op.kind == K::Ampersand) op.text = "&";
            else if (op.kind == K::Pipe) op.text = "|";
            else if (op.kind == K::Caret) op.text = "^";
            else if (op.kind == K::And) op.text = "and";
            else if (op.kind == K::Or) op.text = "or";
                    Token binOp = compoundToBinaryToken(op);
                    auto rhs = expression();
                    s.kind = Stmt::Kind::TargetAssign;
                    s.target = cloneExpr(*target);
                    s.expr = make(Expr::Kind::Binary, binOp, std::move(target), std::move(rhs));
                } else {
                    expect(K::Assign, "expected '=' after index");
                    s.kind = Stmt::Kind::TargetAssign;
                    s.target = std::move(target);
                    s.expr = expression();
                }
            } else if (at(K::Newline) || at(K::Eof) || at(K::End) || at(K::When) || at(K::Else) || at(K::RBrace)) {
                if (id.text == "NOTHING") {
                    s.kind = Stmt::Kind::Nothing;
                    return s;
                }
                auto callExpr = make(Expr::Kind::Call, id);
                s.kind = Stmt::Kind::Call;
                s.expr = std::move(callExpr);
                return s;
            } else {
                s.kind = Stmt::Kind::Assign;
                s.name = id.text;
                if (isCompoundAssign(t().kind)) {
                    Token op = pop();
            if (op.kind == K::Ampersand) op.text = "&";
            else if (op.kind == K::Pipe) op.text = "|";
            else if (op.kind == K::Caret) op.text = "^";
            else if (op.kind == K::And) op.text = "and";
            else if (op.kind == K::Or) op.text = "or";
                    Token binOp = compoundToBinaryToken(op);
                    auto rhs = expression();
                    auto lhsVar = make(Expr::Kind::Variable, id);
                    s.expr = make(Expr::Kind::Binary, binOp, std::move(lhsVar), std::move(rhs));
                } else {
                    expect(K::Assign, "expected '=' in assignment (use '==' for equality)");
                    s.expr = expression();
                }
            }
        } else if (at(K::Unsupported)) {
            Token u = pop();
            throw Error("line " + std::to_string(u.line) + ": unsupported keyword '" + u.text + "'");
        } else {
            fail("expected assignment, procedure call, Give, Exit, Skip, If, Loop, Write, or End");
        }
        return s;
    }
    std::string parseLasmBracedBody() {
        expect(K::LBrace, "expected '{' after LASM");
        std::string out;
        std::string curLine;
        int depth = 1;
        bool needSpace = false;
        while (!at(K::Eof) && depth > 0) {
            if (at(K::LBrace)) {
                depth++;
                curLine += "{";
                needSpace = false;
                pop();
            } else if (at(K::RBrace)) {
                depth--;
                if (depth == 0) {
                    pop();
                    break;
                }
                curLine += "}";
                needSpace = false;
                pop();
            } else if (at(K::Newline)) {
                if (!curLine.empty()) {
                    if (!out.empty()) out += "\n";
                    out += curLine;
                    curLine.clear();
                }
                needSpace = false;
                pop();
            } else if (at(K::Id) && t().text == "Raw" && pos + 1 < ts.size() && ts[pos + 1].kind == K::String) {
                pop();
                Token strTok = pop();
                if (!curLine.empty()) {
                    if (!out.empty()) out += "\n";
                    out += curLine;
                    curLine.clear();
                }
                if (!out.empty()) out += "\n";
                out += strTok.text;
                needSpace = false;
            } else {
                Token tok = pop();
                std::string txt = tok.text;
                if (tok.kind == K::Comma) {
                    curLine += ", ";
                    needSpace = false;
                } else if (tok.kind == K::Colon) {
                    curLine += ":";
                    needSpace = false;
                } else if (tok.kind == K::LBracket || tok.kind == K::LParen) {
                    if (needSpace && !curLine.empty() && curLine.back() != ' ') curLine += " ";
                    curLine += txt;
                    needSpace = false;
                } else if (tok.kind == K::RBracket || tok.kind == K::RParen || tok.kind == K::Dot) {
                    curLine += txt;
                    needSpace = (tok.kind != K::Dot);
                } else {
                    if (needSpace && !curLine.empty() && curLine.back() != ' ' && curLine.back() != '[' && curLine.back() != '(' && curLine.back() != '.') {
                        curLine += " ";
                    }
                    curLine += txt;
                    needSpace = true;
                }
            }
        }
        if (!curLine.empty()) {
            if (!out.empty()) out += "\n";
            out += curLine;
        }
        return out;
    }

    std::vector<Stmt> statementsForMatchCase() {
        std::vector<Stmt> out;
        bool hasEnsureInThisBlock = false;
        newlines();
        while (!at(K::Eof) && !at(K::When) && !at(K::Default) &&
               !(at(K::Else) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) &&
               !(at(K::End) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Match)) {
            Token x = t();
            Stmt s;
            s.line = x.line;
            s.column = x.column;
            s.length = static_cast<int>(x.length > 0 ? x.length : 1);
            if (eat(K::Ensure)) {
                if (hasEnsureInThisBlock) {
                    fail("block cannot contain multiple Ensure blocks; consolidate cleanup into a single Ensure block");
                }
                hasEnsureInThisBlock = true;
                s.kind = Stmt::Kind::Ensure;
                expect(K::LBrace, "expected '{' after Ensure");
                newlines();
                if (at(K::RBrace)) fail("Ensure requires at least one cleanup statement");
                while (!at(K::RBrace) && !at(K::Eof)) {
                    if (at(K::Give) || at(K::Exit) || at(K::Skip) || at(K::Ensure))
                        fail("control-flow statements are not valid inside Ensure");
                    s.body.push_back(parseSingleStmt());
                    newlines();
                }
                expect(K::RBrace, "expected '}' after Ensure cleanup statement");
                if (s.body.empty()) fail("Ensure requires at least one cleanup statement");
                s.ensuredStmt = std::make_shared<Stmt>(cloneStmt(s.body.front()));
            } else if (at(K::If)) {
                pop();
                s.kind = Stmt::Kind::If;
                s.expr = expression();
                requireLineEnd("If condition");
                s.body = statements(true, true);
                Stmt* currentIf = &s;
                while (eat(K::Else)) {
                    if (eat(K::If)) {
                        Stmt elseIfStmt;
                        elseIfStmt.kind = Stmt::Kind::If;
                        elseIfStmt.line = t().line;
                        elseIfStmt.column = t().column;
                        elseIfStmt.length = static_cast<int>(t().length > 0 ? t().length : 1);
                        elseIfStmt.expr = expression();
                        requireLineEnd("Else If condition");
                        elseIfStmt.body = statements(true, true);
                        currentIf->elseBody.push_back(std::move(elseIfStmt));
                        currentIf = &currentIf->elseBody.back();
                    } else {
                        requireLineEnd("Else");
                        currentIf->elseBody = statements(true);
                        break;
                    }
                }
                endPair("", "If");
            } else if (at(K::Loop)) {
                Token loopTok = pop();
                s.kind = Stmt::Kind::Loop;
                s.line = loopTok.line;
                s.column = loopTok.column;
                s.length = static_cast<int>(loopTok.length > 0 ? loopTok.length : 1);
                parseLoopBounds(s);
                if (eat(K::Until)) {
                    s.until = true;
                    s.expr = expression();
                    parseLoopBounds(s);
                    requireLineEnd("Loop until condition");
                } else if (eat(K::While)) {
                    s.whileLoop = true;
                    s.expr = expression();
                    parseLoopBounds(s);
                    requireLineEnd("Loop while condition");
                } else if (at(K::Id) && (peek(1).kind == K::In || peek(1).kind == K::Comma)) {
                    s.kind = Stmt::Kind::ForIn;
                    Token v1 = pop();
                    s.loopVar = v1.text;
                    if (eat(K::Comma)) {
                        Token v2 = expect(K::Id, "expected variable name after ',' in Loop");
                        s.loopIndexVar = s.loopVar;
                        s.loopVar = v2.text;
                    }
                    expect(K::In, "expected 'in' after loop variable in Loop");
                    s.expr = expression();
                    if (eat(K::DotDot)) {
                        s.isRange = true;
                        s.rangeEnd = expression();
                    }
                    parseLoopBounds(s);
                    requireLineEnd("Loop in collection");
                } else {
                    requireLineEnd("Loop");
                }
                s.body = statements(true);
                {
                    std::vector<Stmt> filtered;
                    filtered.reserve(s.body.size());
                    for (auto& bs : s.body) {
                        if (bs.kind == Stmt::Kind::Keep && bs.expr) {
                            s.loopHoldings.push_back(std::move(bs.expr));
                        } else if (bs.kind == Stmt::Kind::StepDown && bs.expr) {
                            s.loopDecreasings.push_back(std::move(bs.expr));
                        } else {
                            filtered.push_back(std::move(bs));
                        }
                    }
                    s.body = std::move(filtered);
                }
                endPair("", "Loop");
            } else if (at(K::Match)) {
                Token matchTok = pop();
                s.kind = Stmt::Kind::Match;
                s.line = matchTok.line;
                s.column = matchTok.column;
                s.length = static_cast<int>(matchTok.length > 0 ? matchTok.length : 1);
                s.expr = expression();
                requireLineEnd("Match expression");
                newlines();
                while (at(K::When)) {
                    Token whenTok = pop();
                    MatchCase mc;
                    mc.line = whenTok.line;
                    mc.column = whenTok.column;
                    mc.length = static_cast<int>(whenTok.length > 0 ? whenTok.length : 1);
                    if (at(K::Id) && t().text == "_") {
                        pop();
                        mc.isWildcard = true;
                    } else {
                        mc.pattern = expression();
                        if (eat(K::DotDot)) {
                            mc.isRange = true;
                            mc.rangeEnd = expression();
                        }
                    }
                    if (eat(K::Where)) {
                        mc.guard = expression();
                    }
                    expect(K::Colon, "expected ':' after When pattern");
                    if (at(K::Newline)) {
                        mc.body = statementsForMatchCase();
                    } else {
                        mc.body.push_back(parseSingleStmt());
                        requireLineEnd("When single statement");
                    }
                    s.matchCases.push_back(std::move(mc));
                    newlines();
                }
                if (at(K::Default)) {
                    Token defTok = pop();
                    MatchCase mc;
                    mc.line = defTok.line;
                    mc.column = defTok.column;
                    mc.length = static_cast<int>(defTok.length > 0 ? defTok.length : 1);
                    mc.isDefault = true;
                    expect(K::Colon, "expected ':' after default");
                    if (at(K::Newline)) {
                        mc.body = statementsForMatchCase();
                    } else {
                        mc.body.push_back(parseSingleStmt());
                        requireLineEnd("Default single statement");
                    }
                    s.matchCases.push_back(std::move(mc));
                    newlines();
                } else if (at(K::Else)) {
                    fail("Match statements require 'Default:' for the fallback case; 'Else:' is not permitted in Match statements");
                }
                expect(K::End, "expected 'End Match'");
                expect(K::Match, "expected 'Match' after 'End'");
            } else if (at(K::Unsafe)) {
                pop();
                s.kind = Stmt::Kind::UnsafeBlock;
                if (eat(K::LBrace)) {
                    if (at(K::Newline)) {
                        s.body = statements(false, false, true);
                    } else {
                        while (!at(K::RBrace) && !at(K::Newline) && !at(K::Eof)) {
                            s.body.push_back(parseSingleStmt());
                        }
                        newlines();
                    }
                    expect(K::RBrace, "expected '}' after Unsafe block");
                } else {
                    requireLineEnd("Unsafe");
                    s.body = statements(false);
                    expect(K::End, "expected 'End Unsafe'");
                    if (!eat(K::Unsafe)) {
                        fail("expected 'Unsafe' after 'End'");
                    }
                }
            } else if (at(K::Try)) {
                Token tryTok = pop();
                s.kind = Stmt::Kind::TryFallback;
                s.line = tryTok.line;
                s.column = tryTok.column;
                s.length = static_cast<int>(tryTok.length > 0 ? tryTok.length : 1);
                if (eat(K::LBrace)) {
                    newlines();
                    while (!at(K::RBrace) && !at(K::Eof)) {
                        s.body.push_back(parseSingleStmt());
                        newlines();
                    }
                    expect(K::RBrace, "expected '}' after try block");
                } else {
                    s.body.push_back(parseSingleStmt());
                }
                newlines();
                if (at(K::Id) && t().text == "Fallback") {
                    pop();
                    if (eat(K::LBrace)) {
                        newlines();
                        while (!at(K::RBrace) && !at(K::Eof)) {
                            s.elseBody.push_back(parseSingleStmt());
                            newlines();
                        }
                        expect(K::RBrace, "expected '}' after fallback block");
                    } else {
                        s.elseBody.push_back(parseSingleStmt());
                    }
                }
            } else if (at(K::Id) && t().text == "Keep" && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
                pop();
                expect(K::Colon, "expected ':' after Keep");
                s.kind = Stmt::Kind::Keep;
                s.expr = expression();
            } else if (at(K::Id) && t().text == "Step_Down" && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
                pop();
                expect(K::Colon, "expected ':' after Step_Down");
                s.kind = Stmt::Kind::StepDown;
                s.expr = expression();
            } else if (at(K::Id) && t().text == "Prove" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
                pop();
                expect(K::LParen, "expected '(' after Prove");
                s.kind = Stmt::Kind::Prove;
                s.expr = expression();
                expect(K::RParen, "expected ')' after Prove condition");
            } else if (at(K::Id) && t().text == "Trust" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
                pop();
                expect(K::LParen, "expected '(' after Trust");
                s.kind = Stmt::Kind::Trust;
                s.expr = expression();
                expect(K::RParen, "expected ')' after Trust condition");
            } else if (at(K::Id) && t().text == "Zeroize" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
                pop();
                expect(K::LParen, "expected '(' after Zeroize");
                s.kind = Stmt::Kind::Zeroize;
                s.expr = expression();
                expect(K::RParen, "expected ')' after Zeroize target");
            } else if ((at(K::Id) && (t().text == "LASM" || t().text == "lasm")) && pos + 1 < ts.size() && ts[pos + 1].kind == K::LBrace) {
                pop();
                s.kind = Stmt::Kind::AsmBlock;
                s.asmTemplate = parseLasmBracedBody();
            } else if (at(K::Id) && (t().text == "Asm" || t().text == "asm") && pos + 1 < ts.size() && ts[pos + 1].kind == K::Newline) {
                pop();
                s.kind = Stmt::Kind::AsmBlock;
                requireLineEnd("Asm");
                std::string instStr;
                while (!at(K::End) && !at(K::Eof)) {
                    if (at(K::String)) {
                        Token strTok = pop();
                        if (!instStr.empty()) instStr += "\n";
                        instStr += strTok.text;
                    } else if (at(K::Newline)) {
                        pop();
                    } else {
                        fail("expected string literal in Asm block");
                    }
                }
                expect(K::End, "expected 'End Asm'");
                if (at(K::Id) && (t().text == "Asm" || t().text == "asm")) {
                    pop();
                } else {
                    fail("expected 'Asm' after 'End'");
                }
                s.asmTemplate = instStr;
            } else if ((at(K::Lock) || (at(K::Id) && (t().text == "Lock" || t().text == "lock"))) && pos + 1 < ts.size() && ts[pos + 1].kind != K::Equal && ts[pos + 1].kind != K::Colon && ts[pos + 1].kind != K::Dot) {
                pop();
                s.kind = Stmt::Kind::Lock;
                if (at(K::Id) && pos + 1 < ts.size() && ts[pos + 1].kind == K::LBrace) {
                    s.expr = make(Expr::Kind::Variable, pop());
                } else {
                    s.expr = expression();
                }
                if (eat(K::LBrace)) {
                    if (at(K::Newline)) {
                        s.body = statements(true, false, true);
                    } else {
                        while (!at(K::RBrace) && !at(K::Newline) && !at(K::Eof)) {
                            s.body.push_back(parseSingleStmt());
                        }
                        newlines();
                    }
                    expect(K::RBrace, "expected '}' after Lock block");
                } else {
                    requireLineEnd("Lock");
                    s.body = statements(true);
                    expect(K::End, "expected 'End Lock'");
                    if (at(K::Lock) || (at(K::Id) && (t().text == "Lock" || t().text == "lock"))) {
                        pop();
                    } else {
                        fail("expected 'Lock' after 'End'");
                    }
                }
            } else {
                s = parseSingleStmt();
            }
            out.push_back(std::move(s));
            if (!at(K::Newline) && !at(K::Eof) && !at(K::When) &&
                !(at(K::Else) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) &&
                !(at(K::End) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Match))
                fail("expected end of statement");
            newlines();
        }
        return out;
    }
    std::vector<Stmt> statements(bool nested, bool allowElse = false, bool stopAtRBrace = false) {
        std::vector<Stmt> out;
        bool hasEnsureInThisBlock = false;
        newlines();
        while (!at(K::Eof) && !(nested && at(K::End)) && !(allowElse && at(K::Else)) && !(stopAtRBrace && at(K::RBrace))) {
            if (!nested && (at(K::End) || (stopAtRBrace && at(K::RBrace))))
                break;
            if (at(K::Block))
                fail("missing 'End <function-name>' before next Block");
            Token x = t();
            Stmt s;
            s.line = x.line;
            s.column = x.column;
            s.length = static_cast<int>(x.length > 0 ? x.length : 1);
            if (eat(K::Ensure)) {
                if (hasEnsureInThisBlock) {
                    fail("block cannot contain multiple Ensure blocks; consolidate cleanup into a single Ensure block");
                }
                hasEnsureInThisBlock = true;
                s.kind = Stmt::Kind::Ensure;
                expect(K::LBrace, "expected '{' after Ensure");
                newlines();
                if (at(K::RBrace)) fail("Ensure requires at least one cleanup statement");
                while (!at(K::RBrace) && !at(K::Eof)) {
                    if (at(K::Give) || at(K::Exit) || at(K::Skip) || at(K::Ensure))
                        fail("control-flow statements are not valid inside Ensure");
                    s.body.push_back(parseSingleStmt());
                    newlines();
                }
                expect(K::RBrace, "expected '}' after Ensure cleanup statement");
                if (s.body.empty()) fail("Ensure requires at least one cleanup statement");
                s.ensuredStmt = std::make_shared<Stmt>(cloneStmt(s.body.front()));
            } else if (at(K::If)) {
                pop();
                s.kind = Stmt::Kind::If;
                s.expr = expression();
                requireLineEnd("If condition");
                s.body = statements(true, true);
                Stmt* currentIf = &s;
                while (eat(K::Else)) {
                    if (eat(K::If)) {
                        Stmt elseIfStmt;
                        elseIfStmt.kind = Stmt::Kind::If;
                        elseIfStmt.line = t().line;
                        elseIfStmt.column = t().column;
                        elseIfStmt.length = static_cast<int>(t().length > 0 ? t().length : 1);
                        elseIfStmt.expr = expression();
                        requireLineEnd("Else If condition");
                        elseIfStmt.body = statements(true, true);
                        currentIf->elseBody.push_back(std::move(elseIfStmt));
                        currentIf = &currentIf->elseBody.back();
                    } else {
                        requireLineEnd("Else");
                        currentIf->elseBody = statements(true);
                        break;
                    }
                }
                endPair("", "If");
            } else if (at(K::Loop)) {
                Token loopTok = pop();
                s.kind = Stmt::Kind::Loop;
                s.line = loopTok.line;
                s.column = loopTok.column;
                s.length = static_cast<int>(loopTok.length > 0 ? loopTok.length : 1);
                parseLoopBounds(s);
                if (eat(K::Until)) {
                    s.until = true;
                    s.expr = expression();
                    parseLoopBounds(s);
                    requireLineEnd("Loop until condition");
                } else if (eat(K::While)) {
                    s.whileLoop = true;
                    s.expr = expression();
                    parseLoopBounds(s);
                    requireLineEnd("Loop while condition");
                } else if (at(K::Id) && (peek(1).kind == K::In || peek(1).kind == K::Comma)) {
                    s.kind = Stmt::Kind::ForIn;
                    Token v1 = pop();
                    s.loopVar = v1.text;
                    if (eat(K::Comma)) {
                        Token v2 = expect(K::Id, "expected variable name after ',' in Loop");
                        s.loopIndexVar = s.loopVar;
                        s.loopVar = v2.text;
                    }
                    expect(K::In, "expected 'in' after loop variable in Loop");
                    s.expr = expression();
                    if (eat(K::DotDot)) {
                        s.isRange = true;
                        s.rangeEnd = expression();
                    }
                    parseLoopBounds(s);
                    requireLineEnd("Loop in collection");
                } else {
                    requireLineEnd("Loop");
                }
                s.body = statements(true);
                {
                    std::vector<Stmt> filtered;
                    filtered.reserve(s.body.size());
                    for (auto& bs : s.body) {
                        if (bs.kind == Stmt::Kind::Keep && bs.expr) {
                            s.loopHoldings.push_back(std::move(bs.expr));
                        } else if (bs.kind == Stmt::Kind::StepDown && bs.expr) {
                            s.loopDecreasings.push_back(std::move(bs.expr));
                        } else {
                            filtered.push_back(std::move(bs));
                        }
                    }
                    s.body = std::move(filtered);
                }
                endPair("", "Loop");
            } else if (at(K::Match)) {
                Token matchTok = pop();
                s.kind = Stmt::Kind::Match;
                s.line = matchTok.line;
                s.column = matchTok.column;
                s.length = static_cast<int>(matchTok.length > 0 ? matchTok.length : 1);
                s.expr = expression();
                requireLineEnd("Match expression");
                newlines();
                while (at(K::When)) {
                    Token whenTok = pop();
                    MatchCase mc;
                    mc.line = whenTok.line;
                    mc.column = whenTok.column;
                    mc.length = static_cast<int>(whenTok.length > 0 ? whenTok.length : 1);
                    if (at(K::Id) && t().text == "_") {
                        pop();
                        mc.isWildcard = true;
                    } else {
                        mc.pattern = expression();
                        if (eat(K::DotDot)) {
                            mc.isRange = true;
                            mc.rangeEnd = expression();
                        }
                    }
                    if (eat(K::Where)) {
                        mc.guard = expression();
                    }
                    expect(K::Colon, "expected ':' after When pattern");
                    if (at(K::Newline)) {
                        mc.body = statementsForMatchCase();
                    } else {
                        mc.body.push_back(parseSingleStmt());
                        requireLineEnd("When single statement");
                    }
                    s.matchCases.push_back(std::move(mc));
                    newlines();
                }
                if (at(K::Default)) {
                    Token defTok = pop();
                    MatchCase mc;
                    mc.line = defTok.line;
                    mc.column = defTok.column;
                    mc.length = static_cast<int>(defTok.length > 0 ? defTok.length : 1);
                    mc.isDefault = true;
                    expect(K::Colon, "expected ':' after default");
                    if (at(K::Newline)) {
                        mc.body = statementsForMatchCase();
                    } else {
                        mc.body.push_back(parseSingleStmt());
                        requireLineEnd("Default single statement");
                    }
                    s.matchCases.push_back(std::move(mc));
                    newlines();
                } else if (at(K::Else)) {
                    fail("Match statements require 'Default:' for the fallback case; 'Else:' is not permitted in Match statements");
                }
                expect(K::End, "expected 'End Match'");
                expect(K::Match, "expected 'Match' after 'End'");
            } else if (at(K::Unsafe)) {
                pop();
                s.kind = Stmt::Kind::UnsafeBlock;
                if (eat(K::LBrace)) {
                    if (at(K::Newline)) {
                        s.body = statements(false, false, true);
                    } else {
                        while (!at(K::RBrace) && !at(K::Newline) && !at(K::Eof)) {
                            s.body.push_back(parseSingleStmt());
                        }
                        newlines();
                    }
                    expect(K::RBrace, "expected '}' after Unsafe block");
                } else {
                    requireLineEnd("Unsafe");
                    s.body = statements(false);
                    expect(K::End, "expected 'End Unsafe'");
                    if (!eat(K::Unsafe)) {
                        fail("expected 'Unsafe' after 'End'");
                    }
                }
            } else if (at(K::Try)) {
                Token tryTok = pop();
                s.kind = Stmt::Kind::TryFallback;
                s.line = tryTok.line;
                s.column = tryTok.column;
                s.length = static_cast<int>(tryTok.length > 0 ? tryTok.length : 1);
                if (eat(K::LBrace)) {
                    newlines();
                    while (!at(K::RBrace) && !at(K::Eof)) {
                        s.body.push_back(parseSingleStmt());
                        newlines();
                    }
                    expect(K::RBrace, "expected '}' after try block");
                } else {
                    s.body.push_back(parseSingleStmt());
                }
                newlines();
                if (at(K::Id) && t().text == "Fallback") {
                    pop();
                    if (eat(K::LBrace)) {
                        newlines();
                        while (!at(K::RBrace) && !at(K::Eof)) {
                            s.elseBody.push_back(parseSingleStmt());
                            newlines();
                        }
                        expect(K::RBrace, "expected '}' after fallback block");
                    } else {
                        s.elseBody.push_back(parseSingleStmt());
                    }
                }
            } else if (at(K::Id) && t().text == "Keep" && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
                pop();
                expect(K::Colon, "expected ':' after Keep");
                s.kind = Stmt::Kind::Keep;
                s.expr = expression();
            } else if (at(K::Id) && t().text == "Step_Down" && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
                pop();
                expect(K::Colon, "expected ':' after Step_Down");
                s.kind = Stmt::Kind::StepDown;
                s.expr = expression();
            } else if (at(K::Id) && t().text == "Prove" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
                pop();
                expect(K::LParen, "expected '(' after Prove");
                s.kind = Stmt::Kind::Prove;
                s.expr = expression();
                expect(K::RParen, "expected ')' after Prove condition");
            } else if (at(K::Id) && t().text == "Trust" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
                pop();
                expect(K::LParen, "expected '(' after Trust");
                s.kind = Stmt::Kind::Trust;
                s.expr = expression();
                expect(K::RParen, "expected ')' after Trust condition");
            } else if (at(K::Id) && t().text == "Zeroize" && pos + 1 < ts.size() && ts[pos + 1].kind == K::LParen) {
                pop();
                expect(K::LParen, "expected '(' after Zeroize");
                s.kind = Stmt::Kind::Zeroize;
                s.expr = expression();
                expect(K::RParen, "expected ')' after Zeroize target");
            } else if ((at(K::Id) && (t().text == "LASM" || t().text == "lasm")) && pos + 1 < ts.size() && ts[pos + 1].kind == K::LBrace) {
                pop();
                s.kind = Stmt::Kind::AsmBlock;
                s.asmTemplate = parseLasmBracedBody();
            } else if (at(K::Id) && (t().text == "Asm" || t().text == "asm") && pos + 1 < ts.size() && ts[pos + 1].kind == K::Newline) {
                pop();
                s.kind = Stmt::Kind::AsmBlock;
                requireLineEnd("Asm");
                std::string instStr;
                while (!at(K::End) && !at(K::Eof)) {
                    if (at(K::String)) {
                        Token strTok = pop();
                        if (!instStr.empty()) instStr += "\n";
                        instStr += strTok.text;
                    } else if (at(K::Newline)) {
                        pop();
                    } else {
                        fail("expected string literal in Asm block");
                    }
                }
                expect(K::End, "expected 'End Asm'");
                if (at(K::Id) && (t().text == "Asm" || t().text == "asm")) {
                    pop();
                } else {
                    fail("expected 'Asm' after 'End'");
                }
                s.asmTemplate = instStr;
            } else if ((at(K::Lock) || (at(K::Id) && (t().text == "Lock" || t().text == "lock"))) && pos + 1 < ts.size() && ts[pos + 1].kind != K::Equal && ts[pos + 1].kind != K::Colon && ts[pos + 1].kind != K::Dot) {
                pop();
                s.kind = Stmt::Kind::Lock;
                if (at(K::Id) && pos + 1 < ts.size() && ts[pos + 1].kind == K::LBrace) {
                    s.expr = make(Expr::Kind::Variable, pop());
                } else {
                    s.expr = expression();
                }
                if (eat(K::LBrace)) {
                    if (at(K::Newline)) {
                        s.body = statements(true, false, true);
                    } else {
                        while (!at(K::RBrace) && !at(K::Newline) && !at(K::Eof)) {
                            s.body.push_back(parseSingleStmt());
                        }
                        newlines();
                    }
                    expect(K::RBrace, "expected '}' after Lock block");
                } else {
                    requireLineEnd("Lock");
                    s.body = statements(true);
                    expect(K::End, "expected 'End Lock'");
                    if (at(K::Lock) || (at(K::Id) && (t().text == "Lock" || t().text == "lock"))) {
                        pop();
                    } else {
                        fail("expected 'Lock' after 'End'");
                    }
                }
            } else {
                s = parseSingleStmt();
            }
            out.push_back(std::move(s));
            if (!at(K::Newline) && !at(K::Eof) && !at(K::End))
                fail("expected end of statement");
            newlines();
        }
        return out;
    }
    VarDecl declaration([[maybe_unused]] bool global = false) {
        bool isGhost = false;
        if (at(K::Id) && t().text == "Ghost") {
            pop();
            isGhost = true;
        }
        bool isRef = eat(K::Ref);
        bool isMut = false;
        if (!isRef) isMut = eat(K::Mut);
        Token n;
        if (at(K::Id)) {
            n = pop();
        } else if (at(K::Lock) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
            n = pop();
            n.kind = K::Id;
        } else {
            n = expect(K::Id, "expected identifier in declaration");
        }
        expect(K::Colon, "expected ':' after '" + n.text + "'");
        bool constant = eat(K::Constant);
        Type typ = parseTypeRef();
        if (typ.isUnique && typ.uniqueName.empty()) typ.uniqueName = n.text;
        VarDecl value(n.text, std::move(typ), n.line, constant, nullptr, n.sourceIndex, isRef, isMut);
        value.isGhost = isGhost;
        if (eat(K::Assign)) value.initializer = expression();
        if (constant && !value.initializer)
            throw Error("line " + std::to_string(n.line) + ": Constant '" + n.text + "' requires an initializer");
        return value;
    }
    void parseList(std::vector<VarDecl>& out, const std::vector<K>& stops, const std::string& listName) {
        newlines();
        auto stopped = [&]() {
            if (at(K::Id) && t().text == "Proves") return true;
            for (K k : stops)
                if (at(k))
                    return true;
            return false;
        };
        while (!stopped()) {
            if (at(K::LParen))
                fail("parenthesized Takes syntax is not part of Loom; use multiline declarations");
            if (at(K::Eof) || at(K::End) || at(K::Block) || at(K::Implements) || at(K::Produces) || at(K::Declares) ||
                at(K::Takes))
                fail("expected " + listName + " declaration or its closing header keyword");
            out.push_back(declaration());
            if (at(K::Comma)) {
                pop();
            } else if (!at(K::Newline) && !stopped()) {
                fail("expected newline after " + listName + " declaration");
            }
            newlines();
        }
    }
    std::string mangledOpName(const std::string& opSym) {
        if (opSym == "+") return "add";
        if (opSym == "-") return "sub";
        if (opSym == "*") return "mul";
        if (opSym == "/") return "div";
        if (opSym == "mod") return "mod";
        if (opSym == "%") return "pct";
        if (opSym == "&") return "band";
        if (opSym == "|") return "bor";
        if (opSym == "^") return "bxor";
        if (opSym == "lsl") return "lsl";
        if (opSym == "lsr") return "lsr";
        if (opSym == "==") return "eq";
        if (opSym == "!=") return "ne";
        if (opSym == "<") return "lt";
        if (opSym == "<=") return "le";
        if (opSym == ">") return "gt";
        if (opSym == ">=") return "ge";
        if (opSym == "[]") return "get";
        if (opSym == "[]=") return "set";
        return "op";
    }

    std::string safeTypeName(const Type& t) {
        std::string s = typeName(t);
        for (char& c : s) {
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
        }
        return s;
    }

    void matchOperatorSymbol(const std::string& opSym) {
        if (opSym == "+") expect(K::Plus, "expected '+' after End");
        else if (opSym == "-") expect(K::Minus, "expected '-' after End");
        else if (opSym == "*") expect(K::Star, "expected '*' after End");
        else if (opSym == "/") expect(K::Slash, "expected '/' after End");
        else if (opSym == "mod") {
            if (eat(K::Mod) || (at(K::Id) && (t().text == "Mod" || t().text == "mod"))) {
                if (at(K::Id)) pop();
            } else fail("expected 'mod' after End");
        }
        else if (opSym == "%") expect(K::Percent, "expected '%' after End");
        else if (opSym == "&") expect(K::Ampersand, "expected '&' after End");
        else if (opSym == "|") expect(K::Pipe, "expected '|' after End");
        else if (opSym == "^") expect(K::Caret, "expected '^' after End");
        else if (opSym == "lsl") {
            if (eat(K::LSL) || (at(K::Id) && (t().text == "Lsl" || t().text == "lsl"))) {
                if (at(K::Id)) pop();
            } else fail("expected 'lsl' after End");
        }
        else if (opSym == "lsr") {
            if (eat(K::LSR) || (at(K::Id) && (t().text == "Lsr" || t().text == "lsr"))) {
                if (at(K::Id)) pop();
            } else fail("expected 'lsr' after End");
        }
        else if (opSym == "==") expect(K::Equal, "expected '==' after End");
        else if (opSym == "!=") expect(K::NotEqual, "expected '!=' after End");
        else if (opSym == "<") expect(K::Less, "expected '<' after End");
        else if (opSym == "<=") expect(K::LessEqual, "expected '<=' after End");
        else if (opSym == ">") expect(K::Greater, "expected '>' after End");
        else if (opSym == ">=") expect(K::GreaterEqual, "expected '>=' after End");
        else if (opSym == "[]") {
            expect(K::LBracket, "expected '[' after End");
            expect(K::RBracket, "expected ']' after '['");
        }
        else if (opSym == "[]=") {
            expect(K::LBracket, "expected '[' after End");
            expect(K::RBracket, "expected ']' after '['");
            expect(K::Assign, "expected '=' after '[]'");
        }
    }

    Function operatorBlock() {
        Token opTok = expect(K::Operator, "expected Operator");
        std::string opSym;
        if (eat(K::Plus)) opSym = "+";
        else if (eat(K::Minus)) opSym = "-";
        else if (eat(K::Star)) opSym = "*";
        else if (eat(K::Slash)) opSym = "/";
        else if (eat(K::Mod) || (at(K::Id) && (t().text == "Mod" || t().text == "mod"))) { if (at(K::Id)) pop(); opSym = "mod"; }
        else if (eat(K::Percent)) opSym = "%";
        else if (eat(K::Ampersand)) opSym = "&";
        else if (eat(K::Pipe)) opSym = "|";
        else if (eat(K::Caret)) opSym = "^";
        else if (eat(K::LSL) || (at(K::Id) && (t().text == "Lsl" || t().text == "lsl"))) { if (at(K::Id)) pop(); opSym = "lsl"; }
        else if (eat(K::LSR) || (at(K::Id) && (t().text == "Lsr" || t().text == "lsr"))) { if (at(K::Id)) pop(); opSym = "lsr"; }
        else if (eat(K::Equal)) opSym = "==";
        else if (eat(K::NotEqual)) opSym = "!=";
        else if (eat(K::Less)) opSym = "<";
        else if (eat(K::LessEqual)) opSym = "<=";
        else if (eat(K::Greater)) opSym = ">";
        else if (eat(K::GreaterEqual)) opSym = ">=";
        else if (eat(K::LBracket)) {
            expect(K::RBracket, "expected ']' in operator declaration");
            if (eat(K::Assign)) opSym = "[]=";
            else opSym = "[]";
        } else {
            fail("expected operator symbol after 'Operator'");
        }

        Function f;
        f.line = opTok.line;
        f.sourceIndex = opTok.sourceIndex;
        f.isOperator = true;
        f.operatorSymbol = opSym;

        newlines();
        auto parseBlockUses = [&]() {
            newlines();
            while (eat(K::Use)) {
                Token u = expect(K::Id, "expected module name after use");
                requireLineEnd("use declaration");
                f.uses.push_back(u);
                newlines();
            }
        };
        parseBlockUses();
        bool hadTakes = false;
        if (eat(K::Takes)) {
            hadTakes = true;
            parseList(f.params, {K::Produces, K::Declares, K::Implements, K::Use}, "parameter");
            parseBlockUses();
        }
        newlines();
        parseBlockUses();
        bool hadProduces = false;
        if (eat(K::Produces)) {
            hadProduces = true;
            newlines();
            bool hasImplements = false;
            for (size_t look = pos; look < ts.size(); ++look) {
                if (ts[look].kind == K::Implements) {
                    hasImplements = true;
                    break;
                }
                if (ts[look].kind == K::End || ts[look].kind == K::Block || ts[look].kind == K::Operator || ts[look].kind == K::Eof) {
                    break;
                }
            }
            if (!hasImplements) {
                f.isConcise = true;
                auto retExpr = expression();
                requireLineEnd("concise Produces");
                Stmt giveStmt;
                giveStmt.line = retExpr->line;
                giveStmt.column = retExpr->column;
                giveStmt.length = retExpr->length;
                giveStmt.kind = Stmt::Kind::Give;
                giveStmt.expr = std::move(retExpr);
                f.body.push_back(std::move(giveStmt));
                Token end = expect(K::End, "expected 'End " + opSym + "' to close Operator '" + opSym + "'");
                matchOperatorSymbol(opSym);
                requireLineEnd("End Operator");
                newlines();
                f.name = "__loom_op_" + mangledOpName(f.operatorSymbol);
                for (const auto& p : f.params) f.name += "_" + safeTypeName(p.type);
                return f;
            } else {
                f.result = parseTypeRef();
                newlines();
                if (eat(K::Or)) {
                    f.errorResult = parseTypeRef();
                    newlines();
                } else if (f.result && f.result->errorType) {
                    f.errorResult = *f.result->errorType;
                    f.result->errorType = nullptr;
                }
            }
        }
        parseBlockUses();
        if (at(K::Id) && t().text == "Proves") {
            fail("Proves section must appear after Declares and before Implements");
        }
        bool hadDeclares = false;
        if (eat(K::Declares)) {
            hadDeclares = true;
            parseList(f.locals, {K::Implements, K::Use}, "local");
            parseBlockUses();
        }
        parseBlockUses();
        if (at(K::Id) && t().text == "Proves") {
            parseProvesSection(f);
            parseBlockUses();
        }
        parseBlockUses();
        if (hadTakes || hadProduces || hadDeclares || f.hasProves) {
            expect(K::Implements, "expected Implements after operator header");
            requireLineEnd("Implements");
        } else {
            if (eat(K::Implements)) {
                requireLineEnd("Implements");
            }
        }
        f.body = statements(false);
        Token end = expect(K::End, "expected 'End " + opSym + "' to close Operator '" + opSym + "'");
        matchOperatorSymbol(opSym);
        requireLineEnd("End Operator");
        newlines();
        f.name = "__loom_op_" + mangledOpName(f.operatorSymbol);
        for (const auto& p : f.params) f.name += "_" + safeTypeName(p.type);
        return f;
    }

    void parseProvesSection(Function& f) {
        f.hasProves = true;
        pop(); // 'Proves'
        requireLineEnd("Proves");
        newlines();
        while (!at(K::Declares) && !at(K::Implements) && !at(K::Use) && !at(K::End) && !at(K::Eof)) {
            if (!at(K::Id)) fail("expected proof clause (Given, Guarantees, Guarantees_On_Error, Reads, Writes, Decreasing) in Proves");
            Token kw = pop();
            expect(K::Colon, "expected ':' after '" + kw.text + "' in Proves");
            if (kw.text == "Given") {
                f.proofGivens.push_back(expression());
            } else if (kw.text == "Guarantees") {
                f.proofGuarantees.push_back(expression());
            } else if (kw.text == "Guarantees_On_Error") {
                f.proofGuaranteesOnError.push_back(expression());
            } else if (kw.text == "Decreasing") {
                f.proofDecreasings.push_back(expression());
            } else if (kw.text == "Reads" || kw.text == "Writes") {
                auto& dest = (kw.text == "Reads") ? f.proofReads : f.proofWrites;
                do {
                    Token id = expect(K::Id, "expected identifier in " + kw.text);
                    dest.push_back(id.text);
                } while (eat(K::Comma));
            } else {
                fail("unknown Proves clause '" + kw.text + "'");
            }
            if (!at(K::Newline) && !at(K::Declares) && !at(K::Implements) && !at(K::End) && !at(K::Eof))
                fail("expected newline after Proves clause");
            newlines();
        }
    }

    Function function(bool isInterrupt = false, bool isVolatile = false, bool isComptime = false, bool isNoAlloc = false, bool isNoPanic = false, bool isAsync = false, bool isGhost = false) {
        if (!isInterrupt && eat(K::Interrupt)) isInterrupt = true;
        if (!isVolatile && eat(K::Volatile)) isVolatile = true;
        Token b = expect(K::Block, "expected Block");
        Function f;
        f.line = b.line;
        f.isInterrupt = isInterrupt;
        f.isVolatile = isVolatile;
        f.isComptime = isComptime;
        f.isNoAlloc = isNoAlloc;
        f.isNoPanic = isNoPanic;
        f.isAsync = isAsync;
        f.isGhost = isGhost;
        Token name = expectIdentOrWrite("expected function name after Block");
        std::string originalBlockName = name.text;
        f.name = name.text;
        f.sourceIndex = b.sourceIndex;
        if (!f.isInterrupt && eat(K::Interrupt)) {
            f.isInterrupt = true;
            if (eat(K::LParen)) {
                expect(K::RParen, "expected ')' after Interrupt");
            }
        }
        if (at(K::Id) && (t().text == "Pio_Interrupt" || t().text == "pio_interrupt")) {
            pop();
            f.isInterrupt = true;
            expect(K::LParen, "expected '(' after Pio_Interrupt");
            auto unitTok = expect(K::Number, "expected PIO Unit (0 or 1)");
            expect(K::Comma, "expected ','");
            auto irqTok = expect(K::Number, "expected PIO IRQ (0 or 1)");
            expect(K::RParen, "expected ')'");
            int u = std::stoi(unitTok.text);
            int q = std::stoi(irqTok.text);
            f.name = "PIO" + std::to_string(u) + "_IRQ_" + std::to_string(q) + "_Handler";
        }
        if (at(K::Id) && (t().text == "Periodic" || t().text == "periodic")) {
            pop();
            f.isPeriodic = true;
            f.periodicIntervalExpr = expression();
            if (at(K::Id) && (t().text == "Max_Jitter" || t().text == "max_jitter")) {
                pop();
                f.periodicJitterExpr = expression();
            }
        }
        if (eat(K::LBracket)) {
            do {
                Token tp = expect(K::Id, "expected type parameter name");
                f.typeParams.push_back(tp.text);
            } while (eat(K::Comma));
            expect(K::RBracket, "expected ']' after type parameters");
        }
        if (at(K::Id) && (t().text == "Requires" || t().text == "requires")) {
            pop();
            bool paren = eat(K::LParen);
            do {
                Token tp = expect(K::Id, "expected type parameter in Requires clause");
                expect(K::Colon, "expected ':' after type parameter in Requires clause");
                Token tr = expect(K::Id, "expected constraint name in Requires clause");
                f.requiresConstraints.push_back(tp.text + ":" + tr.text);
            } while (eat(K::Comma));
            if (paren) expect(K::RParen, "expected ')' after Requires constraints");
        }
        for (const auto& tp : f.typeParams) currentTypeParams.insert(tp);
        if (at(K::LParen))
            fail("parenthesized Takes syntax is not part of Loom; use multiline 'Takes' declarations");
        newlines();
        auto parseBlockUses = [&]() {
            newlines();
            while (eat(K::Use)) {
                Token u = expect(K::Id, "expected module name after use");
                requireLineEnd("use declaration");
                f.uses.push_back(u);
                newlines();
            }
        };
        parseBlockUses();
        bool hadTakes = false;
        if (eat(K::Takes)) {
            hadTakes = true;
            parseList(f.params, {K::Produces, K::Declares, K::Implements, K::Use}, "parameter");
            parseBlockUses();
        }
        newlines();
        parseBlockUses();
        bool hadProduces = false;
        if (eat(K::Produces)) {
            hadProduces = true;
            newlines();
            bool hasImplements = false;
            for (size_t look = pos; look < ts.size(); ++look) {
                if (ts[look].kind == K::Implements) {
                    hasImplements = true;
                    break;
                }
                if (ts[look].kind == K::End || ts[look].kind == K::Block || ts[look].kind == K::Eof) {
                    break;
                }
            }
            if (!hasImplements) {
                f.isConcise = true;
                auto retExpr = expression();
                requireLineEnd("concise Produces");
                Stmt giveStmt;
                giveStmt.line = retExpr->line;
                giveStmt.column = retExpr->column;
                giveStmt.length = retExpr->length;
                giveStmt.kind = Stmt::Kind::Give;
                giveStmt.expr = std::move(retExpr);
                f.body.push_back(std::move(giveStmt));
                Token end = expect(K::End, "expected 'End " + f.name + "' to close Block '" + f.name + "'");
                Token close = expectIdentOrWrite("expected function name after End");
                if (close.text != f.name && close.text != originalBlockName)
                    throw Error("line " + std::to_string(end.line) + ": mismatched block ending: expected 'End " + f.name +
                                "', found 'End " + close.text + "'");
                if (!at(K::Newline) && !at(K::Eof))
                    fail("expected newline after 'End " + f.name + "'");
                newlines();
                for (const auto& tp : f.typeParams) currentTypeParams.erase(tp);
                return f;
            } else {
                f.result = parseTypeRef();
                newlines();
                if (eat(K::Or)) {
                    f.errorResult = parseTypeRef();
                    newlines();
                } else if (f.result && f.result->errorType) {
                    f.errorResult = *f.result->errorType;
                    f.result->errorType = nullptr;
                }
            }
        }
        parseBlockUses();
        if (at(K::Id) && t().text == "Proves") {
            fail("Proves section must appear after Declares and before Implements");
        }
        bool hadDeclares = false;
        if (eat(K::Declares)) {
            hadDeclares = true;
            parseList(f.locals, {K::Implements, K::Use}, "local");
            parseBlockUses();
        }
        parseBlockUses();
        if (at(K::Id) && t().text == "Proves") {
            parseProvesSection(f);
            parseBlockUses();
        }
        parseBlockUses();
        if (hadTakes || hadProduces || hadDeclares || f.hasProves) {
            expect(K::Implements, "expected Implements after function header");
            requireLineEnd("Implements");
        } else {
            if (eat(K::Implements)) {
                requireLineEnd("Implements");
            }
        }
        f.body = statements(false);
        Token end = expect(K::End, "expected 'End " + f.name + "' to close Block '" + f.name + "'");
        Token close = expectIdentOrWrite("expected function name after End");
        if (close.text != f.name && close.text != originalBlockName)
            throw Error("line " + std::to_string(end.line) + ": mismatched block ending: expected 'End " + f.name +
                                "', found 'End " + close.text + "'");
        if (!at(K::Newline) && !at(K::Eof))
            fail("expected newline after 'End " + f.name + "'");
        newlines();
        for (const auto& tp : f.typeParams) currentTypeParams.erase(tp);
        if (!f.typeParams.empty()) {
            genericFunctionTemplates.insert_or_assign(f.name, cloneFunction(f));
        }
        return f;
    }
    Function testBlock() {
        Token desc = expect(K::String, "expected test description string");
        Function f;
        f.line = desc.line;
        f.name = "__loom_test_" + std::to_string(++testCounter);
        f.sourceIndex = desc.sourceIndex;
        f.isTest = true;
        f.testDescription = desc.text;
        requireLineEnd("Test header");
        newlines();
        auto parseBlockUses = [&]() {
            newlines();
            while (eat(K::Use)) {
                Token u = expect(K::Id, "expected module name after use");
                requireLineEnd("use declaration");
                f.uses.push_back(u);
                newlines();
            }
        };
        parseBlockUses();
        if (eat(K::Declares)) {
            parseList(f.locals, {K::Implements, K::Use}, "local");
            parseBlockUses();
        }
        parseBlockUses();
        expect(K::Implements, "expected Implements in Test");
        requireLineEnd("Implements");
        f.body = statements(false);
        expect(K::End, "expected 'End Test'");
        if (at(K::Id) && (t().text == "Test" || t().text == "test")) pop();
        else fail("expected 'Test' after End");
        requireLineEnd("End Test");
        newlines();
        return f;
    }
    void enumeration() {
        Token start = expect(K::Enum, "expected Enum declaration");
        Token name = expect(K::Id, "expected enum name");
        Type underlying = parseType("Signed_32", start.line);
        if (eat(K::Colon)) {
            Token underlyingToken = expect(K::Id, "expected enum underlying type");
            underlying = parseType(underlyingToken.text, underlyingToken.line);
            if (!underlying.integer())
                throw Error("line " + std::to_string(underlyingToken.line) + ": enum underlying type must be a fixed-width integer");
        }
        std::string modName = fileModules.count(start.sourceIndex) ? lower(fileModules.at(start.sourceIndex)) : "";
        bool isDuplicateEnum = std::any_of(enumDeclarations.begin(), enumDeclarations.end(), [&](const EnumDecl& d) {
            std::string dMod = fileModules.count(d.sourceIndex) ? lower(fileModules.at(d.sourceIndex)) : "";
            return dMod == modName && (d.name == name.text || (!modName.empty() && d.name == modName + "__" + name.text));
        });
        if (isDuplicateEnum) throw Error("line " + std::to_string(name.line) + ": duplicate enum '" + name.text + "'");
        std::string canonicalEnumName = (!modName.empty() && !definedEnumNames.insert(name.text).second) ? (modName + "__" + name.text) : name.text;
        EnumDecl decl{canonicalEnumName, underlying, {}, start.line, start.sourceIndex};
        Type enumTy = Type::enumType(canonicalEnumName, underlying.bits, underlying.kind == TypeKind::Signed);
        if (!modName.empty()) {
            qualifiedEnumTypes.insert_or_assign(modName + "." + name.text, enumTy);
        }
        enumTypes.insert_or_assign(name.text, enumTy);
        requireLineEnd("enum header");
        newlines();
        std::uint64_t nextAutoVal = 0;
        while (!(at(K::End) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Id && ts[pos + 1].text == name.text)) {
            if (at(K::Eof)) fail("expected 'End " + name.text + "'");
            Token variant = expect(K::Id, "expected enum variant name");
            std::uint64_t val = nextAutoVal;
            bool negative = false;
            if (eat(K::Assign)) {
                negative = eat(K::Minus);
                Token number = expect(K::Number, "expected integer enum value");
                val = number.magnitude;
                nextAutoVal = negative ? (nextAutoVal + 1) : (val + 1);
            } else {
                nextAutoVal++;
            }
            decl.variants.push_back({variant.text, val, negative, variant.line});
            if (!at(K::Newline) && !at(K::End)) fail("expected newline after enum variant");
            newlines();
        }
        expect(K::End, "expected enum ending");
        Token close = expect(K::Id, "expected enum name after End");
        if (close.text != name.text) throw Error("line " + std::to_string(close.line) + ": mismatched enum ending; expected 'End " + name.text + "'");
        if (!at(K::Newline) && !at(K::Eof)) fail("expected newline after enum declaration");
        newlines();
        enumDeclarations.push_back(std::move(decl));
    }
    void record(bool isPacked = false, bool isTagged = false, RecordDecl::Endianness endian = RecordDecl::Endianness::Native) {
        Token start = expect(K::Record, "expected Record declaration");
        Token name = expect(K::Id, "expected record name");
        std::vector<std::string> typeParams;
        if (eat(K::LBracket)) {
            do {
                Token tp = expect(K::Id, "expected type parameter name");
                typeParams.push_back(tp.text);
            } while (eat(K::Comma));
            expect(K::RBracket, "expected ']' after type parameters");
        }
        std::string parentName;
        if (eat(K::Inherits)) {
            parentName = parseDottedName("Inherits");
            isTagged = true;
        }
        unsigned alignment = 0;
        if (eat(K::Align)) {
            Token a = expect(K::Number, "expected alignment integer after Align");
            alignment = static_cast<unsigned>(a.magnitude);
        }
        std::string modName = fileModules.count(start.sourceIndex) ? lower(fileModules.at(start.sourceIndex)) : "";
        bool isDuplicateRecord = std::any_of(recordDeclarations.begin(), recordDeclarations.end(), [&](const RecordDecl& d) {
            std::string dMod = fileModules.count(d.sourceIndex) ? lower(fileModules.at(d.sourceIndex)) : "";
            return dMod == modName && d.name == name.text;
        });
        if (isDuplicateRecord)
            throw Error("line " + std::to_string(name.line) + ": duplicate type '" + name.text + "'");
        std::string canonicalName = (!modName.empty() && modName != "main") ? (fileModules.at(start.sourceIndex) + "." + name.text) : name.text;
        RecordDecl decl{canonicalName, {}, start.line, start.sourceIndex, isPacked, alignment, typeParams, {}, false, isTagged, parentName, endian};
        requireLineEnd("record header");
        newlines();
        for (const auto& tp : typeParams) currentTypeParams.insert(tp);
        std::unordered_set<std::string> fields;
        while (!(at(K::End) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Id && ts[pos + 1].text == name.text)) {
            if (at(K::Eof)) fail("expected 'End " + name.text + "'");
            if (eat(K::Drop)) {
                decl.hasDrop = true;
                requireLineEnd("Drop header");
                newlines();
                decl.dropBody = statements(true);
                break;
            }
            if (at(K::Id) && t().text == "Proves") {
                pop();
                requireLineEnd("Record Proves");
                newlines();
                while (!at(K::End) && !at(K::Eof)) {
                    if (at(K::Id) && t().text == "Invariant") {
                        pop();
                        expect(K::Colon, "expected ':' after Invariant");
                        decl.invariants.push_back(std::shared_ptr<Expr>(expression().release()));
                        if (!at(K::Newline) && !at(K::End)) fail("expected newline after Record Invariant");
                        newlines();
                    } else {
                        fail("expected 'Invariant:' inside Record Proves section");
                    }
                }
                break;
            }
            Token field;
            if (at(K::Id)) {
                field = pop();
            } else if (at(K::Lock) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
                field = pop();
                field.kind = K::Id;
            } else {
                field = expect(K::Id, "expected record field name");
            }
            if (!fields.insert(field.text).second)
                throw Error("line " + std::to_string(field.line) + ": duplicate field '" + field.text + "' in record '" + name.text + "'");
            expect(K::Colon, "expected ':' after record field name");
            decl.fields.push_back({field.text, parseTypeRef(), field.line});
            if (!at(K::Newline) && !at(K::End)) fail("expected newline after record field");
            newlines();
        }
        for (const auto& tp : typeParams) currentTypeParams.erase(tp);
        expect(K::End, "expected record ending");
        Token close = expect(K::Id, "expected record name after End");
        if (close.text != name.text) throw Error("line " + std::to_string(close.line) + ": mismatched record ending; expected 'End " + name.text + "'");
        if (decl.fields.empty()) throw Error("line " + std::to_string(start.line) + ": Record must declare at least one field");
        Type recType = Type::recordType(canonicalName);
        if (!modName.empty()) {
            qualifiedRecordTypes.insert_or_assign(modName + "." + name.text, recType);
        }
        recordTypes.insert_or_assign(name.text, recType);
        if (!decl.typeParams.empty()) {
            genericRecordTemplates[name.text] = decl;
        } else {
            recordDeclarations.push_back(std::move(decl));
        }
        if (!at(K::Newline) && !at(K::Eof)) fail("expected newline after record declaration");
        newlines();
    }
    void globalBlock() {
        expect(K::Block, "expected Block Global");
        Token name = expect(K::Id, "expected Global after Block");
        if (name.text != "Global") fail("expected Block Global");
        requireLineEnd("Block Global");
        expect(K::Declares, "expected Declares inside Block Global");
        newlines();
        while (!(at(K::End) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Id && ts[pos + 1].text == "Global")) {
            if (at(K::Eof)) fail("expected End Global");
            globalDeclarations.push_back(declaration(true));
            if (!at(K::Newline) && !at(K::End)) fail("expected newline after global declaration");
            newlines();
        }
        expect(K::End, "expected End Global");
        pop();
        if (!at(K::Newline) && !at(K::Eof)) fail("expected newline after End Global");
        newlines();
    }

    Function externFunction() {
        Function f;
        f.isExtern = true;
        Token name = expect(K::Id, "expected function name after Extern Block");
        f.name = name.text;
        f.line = name.line;
        f.sourceIndex = name.sourceIndex;
        newlines();
        if (eat(K::Takes)) {
            parseList(f.params, {K::Produces, K::End}, "parameter");
        }
        newlines();
        if (eat(K::Produces)) {
            newlines();
            f.result = parseTypeRef();
            newlines();
        }
        Token end = expect(K::End, "expected 'End " + f.name + "' to close Extern Block '" + f.name + "'");
        Token close = expectIdentOrWrite("expected function name after End");
        if (close.text != f.name)
            throw Error("line " + std::to_string(end.line) + ": mismatched block ending: expected 'End " + f.name +
                        "', found 'End " + close.text + "'");
        if (!at(K::Newline) && !at(K::Eof))
            fail("expected newline after 'End " + f.name + "'");
        newlines();
        return f;
    }

    void parsePioProgram() {
        pop(); // consume 'Pio_Program' or 'pio_program'
        newlines();
        Token nameTok = expect(K::Id, "expected PIO program name after 'Pio_Program'");
        std::string progName = nameTok.text;
        newlines();

        uint8_t sideSetBits = 0;
        bool sideSetOpt = false;
        bool sideSetPindirs = false;
        (void)sideSetPindirs;
        int8_t origin = -1;
        uint8_t wrapTarget = 0;
        uint8_t wrap = 0;
        bool wrapSet = false;

        while (!at(K::Implements) && !at(K::Eof) && !at(K::End)) {
            newlines();
            if (at(K::Id) && (t().text == "Side_Set" || t().text == "side_set")) {
                pop();
                Token countTok = expect(K::Number, "expected number of side-set bits");
                sideSetBits = static_cast<uint8_t>(countTok.magnitude);
                while (at(K::Id)) {
                    if (t().text == "Opt" || t().text == "opt") { pop(); sideSetOpt = true; }
                    else if (t().text == "Pindirs" || t().text == "pindirs") { pop(); sideSetPindirs = true; }
                    else break;
                }
                newlines();
            } else if (at(K::Id) && (t().text == "Origin" || t().text == "origin")) {
                pop();
                Token origTok = expect(K::Number, "expected origin address");
                origin = static_cast<int8_t>(origTok.magnitude);
                newlines();
            } else {
                break;
            }
        }

        expect(K::Implements, "expected 'Implements' in Pio_Program");
        newlines();

        struct RawPioInstr {
            int line = 1;
            std::string op;
            std::vector<std::string> args;
            std::optional<uint8_t> side;
            std::optional<uint8_t> delay;
        };

        std::vector<RawPioInstr> rawInstrs;
        std::unordered_map<std::string, uint8_t> labels;

        while (!at(K::End) && !at(K::Eof)) {
            newlines();
            if (at(K::End) || at(K::Eof)) break;

            if (at(K::Dot)) {
                pop();
                Token dir = expect(K::Id, "expected directive after '.' in Pio_Program");
                if (dir.text == "Wrap_Target" || dir.text == "wrap_target") {
                    wrapTarget = static_cast<uint8_t>(rawInstrs.size());
                } else if (dir.text == "Wrap" || dir.text == "wrap") {
                    wrap = rawInstrs.empty() ? 0 : static_cast<uint8_t>(rawInstrs.size() - 1);
                    wrapSet = true;
                }
                newlines();
                continue;
            }

            if (at(K::Id) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Colon) {
                std::string lbl = pop().text;
                pop(); // consume ':'
                labels[lbl] = static_cast<uint8_t>(rawInstrs.size());
                newlines();
                continue;
            }

            int instrLine = t().line;
            std::string opName = "";
            if (at(K::Id)) opName = pop().text;
            else if (at(K::In)) { pop(); opName = "In"; }
            else {
                fail("expected PIO instruction (Jmp, Wait, In, Out, Push, Pull, Mov, Irq, Set, Nop)");
            }

            RawPioInstr instr;
            instr.line = instrLine;
            instr.op = opName;

            while (!at(K::Newline) && !at(K::End) && !at(K::Eof)) {
                if (at(K::Id) && (t().text == "Side" || t().text == "side")) {
                    pop();
                    Token sVal = expect(K::Number, "expected side-set value");
                    instr.side = static_cast<uint8_t>(sVal.magnitude);
                    continue;
                }
                if (at(K::LBracket)) {
                    pop();
                    Token dVal = expect(K::Number, "expected delay cycle count");
                    instr.delay = static_cast<uint8_t>(dVal.magnitude);
                    expect(K::RBracket, "expected ']' after delay count");
                    continue;
                }
                if (eat(K::Comma)) continue;

                if (at(K::Id)) {
                    instr.args.push_back(pop().text);
                } else if (at(K::Number)) {
                    instr.args.push_back(std::to_string(pop().magnitude));
                } else if (at(K::Not)) {
                    pop();
                    Token next = expect(K::Id, "expected register name after '!'");
                    instr.args.push_back("!" + next.text);
                } else if (at(K::Tilde)) {
                    pop();
                    Token next = expect(K::Id, "expected register name after '~'");
                    instr.args.push_back("~" + next.text);
                } else {
                    break;
                }
            }

            rawInstrs.push_back(instr);
            newlines();
        }

        expect(K::End, "expected 'End' after Pio_Program body");
        if (at(K::Id)) pop(); // optional name
        newlines();

        if (!wrapSet && !rawInstrs.empty()) {
            wrap = static_cast<uint8_t>(rawInstrs.size() - 1);
        }

        std::vector<uint16_t> assembledWords;
        for (std::size_t idx = 0; idx < rawInstrs.size(); ++idx) {
            const auto& ri = rawInstrs[idx];
            uint16_t word = 0;
            std::string op = lower(ri.op);

            uint8_t delaySideField = 0;
            uint8_t sideVal = ri.side.value_or(0);
            uint8_t delayVal = ri.delay.value_or(0);

            if (sideSetBits > 0) {
                if (sideSetOpt) {
                    uint8_t optBit = ri.side.has_value() ? 1 : 0;
                    uint8_t totalSide = (optBit << sideSetBits) | (sideVal & ((1 << sideSetBits) - 1));
                    uint8_t delayBitsCount = 5 - (sideSetBits + 1);
                    delaySideField = (totalSide << delayBitsCount) | (delayVal & ((1 << delayBitsCount) - 1));
                } else {
                    uint8_t delayBitsCount = 5 - sideSetBits;
                    delaySideField = ((sideVal & ((1 << sideSetBits) - 1)) << delayBitsCount) | (delayVal & ((1 << delayBitsCount) - 1));
                }
            } else {
                delaySideField = delayVal & 0x1F;
            }

            word |= (static_cast<uint16_t>(delaySideField) << 8);

            if (op == "set") {
                word |= (0x7 << 13);
                uint8_t dest = 0;
                if (!ri.args.empty()) {
                    std::string d = lower(ri.args[0]);
                    if (d == "pins") dest = 0;
                    else if (d == "x") dest = 1;
                    else if (d == "y") dest = 2;
                    else if (d == "pindirs") dest = 4;
                }
                uint8_t data = 0;
                if (ri.args.size() > 1) {
                    try { data = static_cast<uint8_t>(std::stoul(ri.args[1])) & 0x1F; } catch (...) {}
                }
                word |= ((dest & 0x7) << 5) | (data & 0x1F);
            } else if (op == "jmp") {
                uint8_t cond = 0;
                std::string targetStr = "";
                if (ri.args.size() == 1) {
                    targetStr = ri.args[0];
                } else if (ri.args.size() >= 2) {
                    std::string c = lower(ri.args[0]);
                    if (c == "!x" || c == "~x" || c == "not_x") cond = 1;
                    else if (c == "x--" || c == "x_dec") cond = 2;
                    else if (c == "!y" || c == "~y" || c == "not_y") cond = 3;
                    else if (c == "y--" || c == "y_dec") cond = 4;
                    else if (c == "x!=y" || c == "x_not_y") cond = 5;
                    else if (c == "pin") cond = 6;
                    else if (c == "!osre" || c == "~osre" || c == "not_osre") cond = 7;
                    targetStr = ri.args[1];
                }
                uint8_t addr = 0;
                if (labels.count(targetStr)) {
                    addr = labels[targetStr];
                } else {
                    try { addr = static_cast<uint8_t>(std::stoul(targetStr)) & 0x1F; } catch (...) {}
                }
                word |= ((cond & 0x7) << 5) | (addr & 0x1F);
            } else if (op == "wait") {
                word |= (0x1 << 13);
                uint8_t pol = 0;
                uint8_t src = 0;
                uint8_t index = 0;
                if (!ri.args.empty()) pol = (ri.args[0] == "1") ? 1 : 0;
                if (ri.args.size() > 1) {
                    std::string s = lower(ri.args[1]);
                    if (s == "gpio") src = 0;
                    else if (s == "pin") src = 1;
                    else if (s == "irq") src = 2;
                }
                if (ri.args.size() > 2) {
                    try { index = static_cast<uint8_t>(std::stoul(ri.args[2])) & 0x1F; } catch (...) {}
                }
                word |= ((pol & 0x1) << 7) | ((src & 0x3) << 5) | (index & 0x1F);
            } else if (op == "in") {
                word |= (0x2 << 13);
                uint8_t src = 0;
                if (!ri.args.empty()) {
                    std::string s = lower(ri.args[0]);
                    if (s == "pins") src = 0;
                    else if (s == "x") src = 1;
                    else if (s == "y") src = 2;
                    else if (s == "null") src = 3;
                    else if (s == "isr") src = 6;
                    else if (s == "osr") src = 7;
                }
                uint8_t count = 0;
                if (ri.args.size() > 1) {
                    try {
                        uint32_t val = std::stoul(ri.args[1]);
                        count = (val == 32) ? 0 : static_cast<uint8_t>(val & 0x1F);
                    } catch (...) {}
                }
                word |= ((src & 0x7) << 5) | (count & 0x1F);
            } else if (op == "out") {
                word |= (0x3 << 13);
                uint8_t dest = 0;
                if (!ri.args.empty()) {
                    std::string d = lower(ri.args[0]);
                    if (d == "pins") dest = 0;
                    else if (d == "x") dest = 1;
                    else if (d == "y") dest = 2;
                    else if (d == "null") dest = 3;
                    else if (d == "pindirs") dest = 4;
                    else if (d == "pc") dest = 5;
                    else if (d == "isr") dest = 6;
                    else if (d == "exec") dest = 7;
                }
                uint8_t count = 0;
                if (ri.args.size() > 1) {
                    try {
                        uint32_t val = std::stoul(ri.args[1]);
                        count = (val == 32) ? 0 : static_cast<uint8_t>(val & 0x1F);
                    } catch (...) {}
                }
                word |= ((dest & 0x7) << 5) | (count & 0x1F);
            } else if (op == "push") {
                word |= (0x4 << 13);
                uint8_t block = 1;
                uint8_t iffull = 0;
                for (const auto& a : ri.args) {
                    std::string al = lower(a);
                    if (al == "noblock") block = 0;
                    else if (al == "iffull") iffull = 1;
                }
                word |= ((iffull & 0x1) << 6) | ((block & 0x1) << 5);
            } else if (op == "pull") {
                word |= (0x4 << 13) | (1 << 7);
                uint8_t block = 1;
                uint8_t ifempty = 0;
                for (const auto& a : ri.args) {
                    std::string al = lower(a);
                    if (al == "noblock") block = 0;
                    else if (al == "ifempty") ifempty = 1;
                }
                word |= ((ifempty & 0x1) << 6) | ((block & 0x1) << 5);
            } else if (op == "mov") {
                word |= (0x5 << 13);
                uint8_t dest = 0;
                uint8_t movOp = 0;
                uint8_t src = 0;
                if (!ri.args.empty()) {
                    std::string d = lower(ri.args[0]);
                    if (d == "pins") dest = 0;
                    else if (d == "x") dest = 1;
                    else if (d == "y") dest = 2;
                    else if (d == "exec") dest = 3;
                    else if (d == "pc") dest = 4;
                    else if (d == "isr") dest = 5;
                    else if (d == "osr") dest = 6;
                }
                std::string sArg = (ri.args.size() > 1) ? ri.args[1] : "";
                if (ri.args.size() > 2) {
                    std::string opStr = lower(ri.args[1]);
                    if (opStr == "~" || opStr == "invert" || opStr == "not") movOp = 1;
                    else if (opStr == "::" || opStr == "bit_reverse" || opStr == "reverse") movOp = 2;
                    sArg = ri.args[2];
                } else if (!sArg.empty() && (sArg[0] == '~' || sArg[0] == '!')) {
                    movOp = 1;
                    sArg = sArg.substr(1);
                }
                std::string sl = lower(sArg);
                if (sl == "pins") src = 0;
                else if (sl == "x") src = 1;
                else if (sl == "y") src = 2;
                else if (sl == "null") src = 3;
                else if (sl == "status") src = 5;
                else if (sl == "isr") src = 6;
                else if (sl == "osr") src = 7;

                word |= ((dest & 0x7) << 5) | ((movOp & 0x3) << 3) | (src & 0x7);
            } else if (op == "irq") {
                word |= (0x6 << 13);
                uint8_t clear = 0;
                uint8_t wait = 0;
                uint8_t idx = 0;
                std::string idxStr = "";
                if (ri.args.size() == 1) {
                    idxStr = ri.args[0];
                } else if (ri.args.size() >= 2) {
                    std::string m = lower(ri.args[0]);
                    if (m == "clear") clear = 1;
                    else if (m == "wait") wait = 1;
                    idxStr = ri.args[1];
                }
                try { idx = static_cast<uint8_t>(std::stoul(idxStr)) & 0x1F; } catch (...) {}
                word |= ((clear & 0x1) << 6) | ((wait & 0x1) << 5) | (idx & 0x1F);
            } else if (op == "nop") {
                word |= (0x5 << 13) | ((2 & 0x7) << 5) | (2 & 0x7);
            }

            assembledWords.push_back(word);
        }

        std::ostringstream ss;
        ss << "Block Global\nDeclares\n";
        ss << "    " << progName << "_Instructions : Constant Unsigned_16 Array[" << assembledWords.size() << "] = { ";
        for (std::size_t i = 0; i < assembledWords.size(); ++i) {
            if (i > 0) ss << ", ";
            ss << assembledWords[i];
        }
        ss << " }\n";
        ss << "    " << progName << "_Length : Constant Unsigned_32 = " << assembledWords.size() << "\n";
        ss << "    " << progName << "_Origin : Constant Signed_32 = " << static_cast<int>(origin) << "\n";
        ss << "    " << progName << "_Wrap_Target : Constant Unsigned_32 = " << static_cast<int>(wrapTarget) << "\n";
        ss << "    " << progName << "_Wrap : Constant Unsigned_32 = " << static_cast<int>(wrap) << "\n";
        ss << "End Global\n\n";

        if (!recordTypes.count("Pio_Program")) {
            ss << "Record Pio_Program\n";
            ss << "    Instructions : Unsigned_16 Pointer\n";
            ss << "    Length : Unsigned_32\n";
            ss << "    Origin : Signed_32\n";
            ss << "    Wrap_Target : Unsigned_32\n";
            ss << "    Wrap : Unsigned_32\n";
            ss << "End Pio_Program\n\n";
        }

        ss << "Block " << progName << "_Program Produces Pio_Program\n";
        ss << "Declares\n";
        ss << "    P : Pio_Program\n";
        ss << "Implements\n";
        ss << "    Unsafe\n";
        ss << "        P.Instructions = Address(" << progName << "_Instructions[1])\n";
        ss << "    End Unsafe\n";
        ss << "    P.Length = " << assembledWords.size() << "\n";
        ss << "    P.Origin = " << static_cast<int>(origin) << "\n";
        ss << "    P.Wrap_Target = " << static_cast<int>(wrapTarget) << "\n";
        ss << "    P.Wrap = " << static_cast<int>(wrap) << "\n";
        ss << "    Give P\n";
        ss << "End " << progName << "_Program\n\n";

        ss << "Block " << progName << "_Get_Program Produces Pio_Program\n";
        ss << "Implements\n";
        ss << "    Give " << progName << "_Program()\n";
        ss << "End " << progName << "_Get_Program\n\n";

        ss << "Block " << progName << "_Load Takes\n";
        ss << "    Unit : Unsigned_32\n";
        ss << "    Sm : Unsigned_32\n";
        ss << "Produces Signed_32 or Pio.Pio_Error\n";
        ss << "Implements\n";
        ss << "    Give Pio.Load_Program(Unit, Sm, " << progName << "_Program())\n";
        ss << "End " << progName << "_Load\n\n";

        Lexer subLex(ss.str(), currentSourceIndex);
        auto injected = subLex.run();
        if (!injected.empty() && injected.back().kind == K::Eof) {
            injected.pop_back();
        }
        ts.insert(ts.begin() + pos, injected.begin(), injected.end());
    }

    public:
    explicit Parser(std::vector<Token> x) : ts(std::move(x)) {}
    std::vector<Function> run() {
        preScanTypes();
        std::vector<Function> fs;
        newlines();
        while (!at(K::Eof)) {
            newlines();
            if (at(K::Eof)) break;
            if (at(K::End))
                fail("unexpected End outside a nested construct or Block");
            if (eat(K::Generic)) {
                expect(K::Module, "expected Module after Generic");
                std::size_t modSrc = t().sourceIndex;
                int modLine = t().line;
                std::string modName = parseDottedName("Generic Module");
                GenericModuleDecl gm;
                gm.name = modName;
                gm.line = modLine;
                gm.sourceIndex = modSrc;
                if (eat(K::LBracket)) {
                    do {
                        Token tp = expect(K::Id, "expected type parameter name in Generic Module");
                        gm.typeParams.push_back(tp.text);
                        currentTypeParams.insert(tp.text);
                    } while (eat(K::Comma));
                    expect(K::RBracket, "expected ']' after Generic Module type parameters");
                }
                if (eat(K::Takes)) {
                    newlines();
                    while (!at(K::Newline) && !at(K::Eof)) {
                        if (at(K::Id) && (peek().kind == K::Colon)) {
                            Token pName = pop();
                            expect(K::Colon, "expected ':' after generic parameter name");
                            Type pType = parseTypeRef();
                            gm.valueParams.emplace_back(pName.text, pType, pName.line, true, nullptr, pName.sourceIndex);
                            if (!eat(K::Comma)) break;
                        } else {
                            break;
                        }
                    }
                }
                requireLineEnd("Generic Module header");
                newlines();
                auto dotPos = modName.rfind('.');
                std::string shortModName = (dotPos != std::string::npos) ? modName.substr(dotPos + 1) : modName;
                std::size_t savedRecCount = recordDeclarations.size();
                std::size_t savedEnumCount = enumDeclarations.size();
                std::size_t savedGlobCount = globalDeclarations.size();
                while (!(at(K::End) && (peek().kind == K::Module || (peek().kind == K::Id && peek().text == shortModName)))) {
                    if (at(K::Eof)) fail("expected 'End " + shortModName + "' to close Generic Module '" + modName + "'");
                    if (eat(K::Import)) {
                        std::size_t impSrc = t().sourceIndex;
                        std::string imp = parseDottedName("Import");
                        if (eat(K::As)) {
                            Token al = expect(K::Id, "expected alias after As");
                            gm.importAliases[lower(al.text)] = lower(imp);
                        }
                        requireLineEnd("Import declaration");
                        gm.imports.insert(lower(imp));
                        (void)impSrc;
                    } else if (eat(K::Use)) {
                        fail("'Use' has been removed; use 'Import <Module>' or 'Import <Module> as <Alias>'");
                    } else if (at(K::Enum)) {
                        enumeration();
                    } else if (at(K::Tagged)) {
                        pop();
                        record(false, true);
                    } else if (at(K::Packed)) {
                        pop();
                        record(true, false);
                    } else if (at(K::Record)) {
                        record();
                    } else if (at(K::Block) && peek().kind == K::Id && peek().text == "Global") {
                        globalBlock();
                    } else {
                        gm.functions.push_back(function());
                    }
                    newlines();
                }
                expect(K::End, "expected 'End " + shortModName + "'");
                pop();
                requireLineEnd("End Generic Module");
                for (std::size_t idx = savedRecCount; idx < recordDeclarations.size(); ++idx) {
                    gm.records.push_back(recordDeclarations[idx]);
                }
                recordDeclarations.resize(savedRecCount);
                for (std::size_t idx = savedEnumCount; idx < enumDeclarations.size(); ++idx) {
                    gm.enums.push_back(std::move(enumDeclarations[idx]));
                }
                enumDeclarations.resize(savedEnumCount);
                for (std::size_t idx = savedGlobCount; idx < globalDeclarations.size(); ++idx) {
                    gm.globals.push_back(std::move(globalDeclarations[idx]));
                }
                globalDeclarations.resize(savedGlobCount);
                currentTypeParams.clear();
                genericModules.push_back(std::move(gm));
                continue;
            }
            if (eat(K::Module)) {
                std::size_t mSrc = t().sourceIndex;
                int mLine = t().line;
                std::string mName = parseDottedName("Module");
                if (eat(K::Assign)) {
                    ModuleInstantiation inst;
                    inst.instanceName = mName;
                    inst.line = mLine;
                    inst.sourceIndex = mSrc;
                    inst.isImport = false;
                    inst.templateName = parseDottedName("generic module template");
                    if (eat(K::LBracket)) {
                        do { inst.typeArgs.push_back(parseTypeRef()); } while (eat(K::Comma));
                        expect(K::RBracket, "expected ']' after module type arguments");
                    }
                    if (eat(K::LParen)) {
                        if (!at(K::RParen)) {
                            do { inst.valueArgs.push_back(expression()); } while (eat(K::Comma));
                        }
                        expect(K::RParen, "expected ')' after module arguments");
                    }
                    requireLineEnd("Module instantiation");
                    fileModules[mSrc] = mName;
                    moduleInstantiations.push_back(std::move(inst));
                    continue;
                }
                if (at(K::Id) && t().text == "with") {
                    pop();
                    Token fv = expect(K::Id, "expected 'Formal_Verification' after 'with'");
                    if (fv.text != "Formal_Verification") {
                        fail("expected 'Formal_Verification' after 'Module ... with'");
                    }
                    formalVerificationSources.insert(mSrc);
                }
                requireLineEnd("Module declaration");
                fileModules[mSrc] = mName;
                continue;
            }
            if (eat(K::Import)) {
                std::size_t impSrc = t().sourceIndex;
                int impLine = t().line;
                std::string imp = parseDottedName("Import");
                if (eat(K::Assign)) {
                    ModuleInstantiation inst;
                    inst.instanceName = imp;
                    inst.line = impLine;
                    inst.sourceIndex = impSrc;
                    inst.isImport = true;
                    inst.templateName = parseDottedName("generic module template");
                    if (eat(K::LBracket)) {
                        do { inst.typeArgs.push_back(parseTypeRef()); } while (eat(K::Comma));
                        expect(K::RBracket, "expected ']' after module type arguments");
                    }
                    if (eat(K::LParen)) {
                        if (!at(K::RParen)) {
                            do { inst.valueArgs.push_back(expression()); } while (eat(K::Comma));
                        }
                        expect(K::RParen, "expected ')' after module arguments");
                    }
                    if (eat(K::As)) {
                        Token al = expect(K::Id, "expected alias after As");
                        inst.alias = al.text;
                        fileImportAliases[impSrc][lower(al.text)] = lower(imp);
                    }
                    requireLineEnd("Import instantiation");
                    fileImports[impSrc].insert(lower(imp));
                    moduleInstantiations.push_back(std::move(inst));
                    continue;
                }
                if (eat(K::As)) {
                    Token al = expect(K::Id, "expected alias after As");
                    fileImportAliases[impSrc][lower(al.text)] = lower(imp);
                }
                requireLineEnd("Import declaration");
                fileImports[impSrc].insert(lower(imp));
                continue;
            }
            if (eat(K::Use)) {
                fail("'Use' has been removed; use 'Import <Module>' or 'Import <Module> as <Alias>'");
            }
            if (eat(K::Extern)) {
                if (at(K::String)) pop(); // optional "c" ABI string
                expect(K::Block, "expected Block after Extern");
                fs.push_back(externFunction());
                continue;
            }
            if (at(K::Enum)) { enumeration(); continue; }
            if (at(K::Tagged)) {
                pop();
                record(/*isPacked=*/false, /*isTagged=*/true);
                continue;
            }
            if (at(K::Big_Endian) || at(K::Little_Endian)) {
                RecordDecl::Endianness endian = eat(K::Big_Endian) ? RecordDecl::Endianness::Big : (pop(), RecordDecl::Endianness::Little);
                bool isPack = eat(K::Packed);
                record(isPack, false, endian);
                continue;
            }
            if (at(K::Packed)) {
                pop();
                record(/*isPacked=*/true);
                continue;
            }
            if (at(K::Record)) { record(); continue; }
            if (at(K::Id) && (t().text == "Test" || t().text == "test") && pos + 1 < ts.size() && ts[pos + 1].kind == K::String) {
                pop();
                fs.push_back(testBlock());
                continue;
            }
            if (at(K::Id) && (t().text == "Pio_Program" || t().text == "pio_program")) {
                parsePioProgram();
                continue;
            }
            if (at(K::Block) && pos + 1 < ts.size() && ts[pos + 1].kind == K::Id &&
                ts[pos + 1].text == "Global") {
                globalBlock();
                continue;
            }
            if (at(K::Operator)) {
                fail("Operator overloading has been removed from Loom; use named Blocks instead");
            }
            if (at(K::Id) && t().text == "Unit" && pos + 2 < ts.size() && ts[pos + 1].kind == K::Id && ts[pos + 2].kind == K::Colon) {
                pop();
                Token uName = pop();
                expect(K::Colon, "expected ':' after Unit name");
                Type baseT = parseTypeRef();
                baseT.unitDims[uName.text] = 1;
                unitTypes[uName.text] = baseT;
                requireLineEnd("Unit declaration");
                continue;
            }
            bool isIrq = false, isVol = false, isComp = false, isNA = false, isNP = false, isAs = false, isGh = false;
            while (true) {
                if (eat(K::Interrupt)) { isIrq = true; continue; }
                if (eat(K::Volatile)) { isVol = true; continue; }
                if (at(K::Id) && (t().text == "Async" || t().text == "async")) { pop(); isAs = true; continue; }
                if (at(K::Id) && t().text == "Comptime") { pop(); isComp = true; continue; }
                if (at(K::Id) && t().text == "No_Alloc") { pop(); isNA = true; continue; }
                if (at(K::Id) && t().text == "No_Panic") { pop(); isNP = true; continue; }
                if (at(K::Id) && t().text == "Ghost") { pop(); isGh = true; continue; }
                break;
            }
            Function fn = function(isIrq, isVol, isComp, isNA, isNP, isAs, isGh);
            if (fn.typeParams.empty()) {
                fs.push_back(std::move(fn));
            }
        }
        for (auto& pf : pendingInstantiatedFunctions) {
            fs.push_back(std::move(pf));
        }
        return fs;
    }
    const std::vector<VarDecl>& globals() const { return globalDeclarations; }
    const std::vector<EnumDecl>& enums() const { return enumDeclarations; }
    const std::vector<RecordDecl>& records() const { return recordDeclarations; }
    const std::unordered_map<std::size_t, std::string>& modules() const { return fileModules; }
    const std::unordered_set<std::size_t>& formalVerificationModuleSources() const { return formalVerificationSources; }
    const std::unordered_map<std::size_t, std::unordered_set<std::string>>& imports() const { return fileImports; }
    const std::unordered_map<std::size_t, std::unordered_set<std::string>>& uses() const { return fileUses; }
    const std::unordered_map<std::size_t, std::unordered_map<std::string, std::string>>& importAliases() const { return fileImportAliases; }
    const std::vector<GenericModuleDecl>& genericModuleDecls() const { return genericModules; }
    const std::vector<ModuleInstantiation>& instantiations() const { return moduleInstantiations; }
};


} // namespace loom
