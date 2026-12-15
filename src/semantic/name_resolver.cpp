#include "semantic/name_resolver.hpp"

#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bminor {

namespace {

enum class ExprUsage {
    Read,
    Write,
    ReadWrite
};

SourceLocation normalizeLocation(SourceLocation loc, const std::string& fallbackFile) {
    if (loc.filename.empty()) {
        loc.filename = fallbackFile;
    }
    return loc;
}

SourceLocation clampEndLocation(const SourceLocation& start,
                                const SourceLocation& end,
                                const std::string& fallbackFile) {
    SourceLocation normStart = normalizeLocation(start, fallbackFile);
    SourceLocation normEnd = normalizeLocation(end, fallbackFile);
    if (normEnd < normStart) {
        return normStart;
    }
    return normEnd;
}

std::size_t safeIdentifierLength(const std::string& name, std::size_t nodeSpanLength) {
    if (!name.empty()) {
        return name.size();
    }
    return nodeSpanLength > 0 ? nodeSpanLength : 1;
}

class ResolverVisitor final : public ASTVisitor {
public:
    ResolverVisitor(SemanticModel& model, const std::string& filename)
        : model_(model), filename_(filename) {}

    void run(const ProgramNode& program) {
        if (ScopeNode* global = model_.symbolTable->globalScope()) {
            global->startLocation = normalizeLocation(program.location, filename_);
            global->endLocation = clampEndLocation(global->startLocation, program.endLocation, filename_);
        }

        // Pass 1: collect all global variables, function prototypes, and function definitions.
        scanGlobalDeclarations(program);

        // Pass 2: validate global initializers in linear order, then resolve function bodies.
        resolveProgramBodies(program);

        // Check unused variables in Global Scope upon finishing module resolution.
        emitUnusedVariableInfosInCurrentScope();
    }

    // -----------------------------------------------------------------------
    // ASTVisitor interface
    // -----------------------------------------------------------------------

    void visit(const ProgramNode& node) override {
        run(node);
    }

    void visit(const AtomicTypeNode&) override {}
    void visit(const VoidTypeNode&) override {}

    void visit(const ArrayTypeNode& node) override {
        if (node.size) {
            resolveExpr(*node.size, ExprUsage::Read);
        }
        if (node.elementType) {
            node.elementType->accept(*this);
        }
    }

    void visit(const ExprInitializer& node) override {
        if (node.expression) {
            resolveExpr(*node.expression, ExprUsage::Read);
        }
    }

    void visit(const ArrayInitializer& node) override {
        for (const auto& elem : node.elements) {
            if (elem) {
                elem->accept(*this);
            }
        }
    }

    void visit(const IntLiteralExpr&) override {}
    void visit(const BoolLiteralExpr&) override {}
    void visit(const CharLiteralExpr&) override {}
    void visit(const StringLiteralExpr&) override {}
    void visit(const ErrorExpr&) override {}
    void visit(const ErrorStmt&) override {}
    void visit(const ParamNode&) override {}

    void visit(const IdentifierExpr& node) override {
        resolveIdentifierUsage(node, currentUsage_);
    }

    void visit(const AssignExpr& node) override {
        // Resolve RHS before LHS so expressions such as `x = x + 1` report uninitialized reads.
        if (node.value) {
            resolveExpr(*node.value, ExprUsage::Read);
        }
        if (node.target) {
            resolveAssignmentTarget(*node.target);
        }
    }

    void visit(const BinaryExpr& node) override {
        if (node.left) {
            resolveExpr(*node.left, ExprUsage::Read);
        }
        if (node.right) {
            resolveExpr(*node.right, ExprUsage::Read);
        }
    }

    void visit(const UnaryExpr& node) override {
        if (node.operand) {
            resolveExpr(*node.operand, ExprUsage::Read);
        }
    }

    void visit(const PostfixExpr& node) override {
        if (!node.operand) {
            return;
        }
        if (const auto* ident = dynamic_cast<const IdentifierExpr*>(node.operand.get())) {
            resolveIdentifierUsage(*ident, ExprUsage::ReadWrite);
            return;
        }
        if (const auto* arrayIdx = dynamic_cast<const ArrayIndexExpr*>(node.operand.get())) {
            // Index expressions are evaluated as reads; check and initialize array access chain cleanly.
            resolveExpr(*arrayIdx, ExprUsage::Read);
            return;
        }
        resolveExpr(*node.operand, ExprUsage::Read);
    }

    void visit(const CallExpr& node) override {
        if (node.callee) {
            if (const auto* calleeIdent = dynamic_cast<const IdentifierExpr*>(node.callee.get())) {
                SymbolEntry* calleeSym = resolveIdentifierUsage(*calleeIdent, ExprUsage::Read);
                if (calleeSym != nullptr) {
                    model_.bindNodeSymbol(&node, calleeSym);
                }
            } else {
                resolveExpr(*node.callee, ExprUsage::Read);
            }
        }
        for (const auto& arg : node.arguments) {
            if (arg) {
                resolveExpr(*arg, ExprUsage::Read);
            }
        }
    }

    void visit(const ArrayIndexExpr& node) override {
        if (node.array) {
            resolveExpr(*node.array, ExprUsage::Read);
        }
        if (node.index) {
            resolveExpr(*node.index, ExprUsage::Read);
        }
    }

    void visit(const VarDecl& node) override {
        if (node.isGlobal) {
            return;
        }
        resolveLocalVarDecl(node);
    }

    void visit(const FuncDecl&) override {
        // Function declarations/definitions are handled explicitly during Pass 1 and Pass 2.
    }

    void visit(const BlockStmt& node) override {
        resolveScopedBlock(node, "Block Scope [block]");
    }

    void visit(const IfStmt& node) override {
        if (node.condition) {
            resolveExpr(*node.condition, ExprUsage::Read);
        }

        const auto preIfInit = snapshotVisibleInitializationState();

        if (node.thenBranch) {
            resolveBranchStatement(*node.thenBranch, "Block Scope [if-true branch]");
        }

        if (!node.elseBranch) {
            // Single-branch `if`: variables uninitialized before the condition may still be uninitialized.
            restoreInitializationState(preIfInit);
            return;
        }

        const auto afterThenInit = snapshotVisibleInitializationState();
        restoreInitializationState(preIfInit);

        resolveBranchStatement(*node.elseBranch, "Block Scope [if-else branch]");

        // Keep initialized only variables initialized prior to the `if` OR initialized in BOTH branches.
        for (const auto& [sym, wasPreInit] : preIfInit) {
            const auto thenIt = afterThenInit.find(sym);
            const bool initInThen = (thenIt != afterThenInit.end()) ? thenIt->second : wasPreInit;
            const bool initInElse = sym->is_initialized;
            sym->is_initialized = wasPreInit || (initInThen && initInElse);
        }
    }

    void visit(const ForStmt& node) override {
        if (node.init) {
            resolveExpr(*node.init, ExprUsage::Read);
        }
        if (node.condition) {
            resolveExpr(*node.condition, ExprUsage::Read);
        }
        if (node.update) {
            resolveExpr(*node.update, ExprUsage::Read);
        }
        if (node.body) {
            resolveBranchStatement(*node.body, "Block Scope [for body]");
        }
    }

    void visit(const ReturnStmt& node) override {
        if (node.value) {
            resolveExpr(*node.value, ExprUsage::Read);
        }
    }

    void visit(const PrintStmt& node) override {
        for (const auto& expr : node.expressions) {
            if (expr) {
                resolveExpr(*expr, ExprUsage::Read);
            }
        }
    }

    void visit(const VarDeclStmt& node) override {
        if (node.decl) {
            resolveLocalVarDecl(*node.decl);
        }
    }

    void visit(const ExprStmt& node) override {
        if (node.expression) {
            resolveExpr(*node.expression, ExprUsage::Read);
        }
    }

private:
    SemanticModel& model_;
    std::string filename_;
    ExprUsage currentUsage_ = ExprUsage::Read;
    bool inGlobalInitializer_ = false;
    std::unordered_set<const DeclNode*> duplicateDecls_;
    std::unordered_set<const SymbolEntry*> readyGlobalVars_;

    // -----------------------------------------------------------------------
    // Pass 1: Global Declaration Scan
    // -----------------------------------------------------------------------

    void scanGlobalDeclarations(const ProgramNode& program) {
        for (const auto& decl : program.declarations) {
            if (!decl) {
                continue;
            }
            if (const auto* varDecl = dynamic_cast<const VarDecl*>(decl.get())) {
                scanGlobalVarDecl(*varDecl);
            } else if (const auto* funcDecl = dynamic_cast<const FuncDecl*>(decl.get())) {
                scanGlobalFuncDecl(*funcDecl);
            }
        }
    }

    void scanGlobalVarDecl(const VarDecl& decl) {
        const std::size_t nameLen = safeIdentifierLength(decl.name, decl.spanLength);
        const SourceLocation defLoc = normalizeLocation(decl.nameLocation, filename_);

        if (SymbolEntry* existing = model_.symbolTable->lookupCurrent(decl.name)) {
            std::ostringstream msg;
            msg << "duplicate declaration of global '" << decl.name << "' (previously declared at "
                << existing->definition_loc.toLineColString() << ")";
            model_.addSemanticError(defLoc, nameLen, "Duplicate declaration", msg.str());
            duplicateDecls_.insert(&decl);
            return;
        }

        auto entry = std::make_unique<SymbolEntry>();
        entry->name = decl.name;
        entry->kind = SymbolKind::Variable;
        entry->type = buildSemanticTypeFromAst(decl.type.get());
        entry->definition_loc = defLoc;
        entry->definition_length = nameLen;
        entry->isGlobal = true;
        // Per B-Minor language semantics (Compiler-CH06), globals default to zero-initialized.
        entry->is_initialized = true;
        entry->is_used = false;

        SymbolEntry* bound = model_.symbolTable->bind(std::move(entry));
        model_.bindNodeSymbol(&decl, bound);
        model_.addOccurrence(defLoc, nameLen, bound, true);
    }

    void scanGlobalFuncDecl(const FuncDecl& decl) {
        const std::size_t nameLen = safeIdentifierLength(decl.name, decl.spanLength);
        const SourceLocation defLoc = normalizeLocation(decl.nameLocation, filename_);

        FunctionSignature sig = buildFunctionSignature(decl);
        auto fnType = SemanticType::makeFunction(sig.returnType, sig.paramTypes, sig.paramNames);

        SymbolEntry* existing = model_.symbolTable->lookupCurrent(decl.name);
        if (existing == nullptr) {
            auto entry = std::make_unique<SymbolEntry>();
            entry->name = decl.name;
            entry->kind = SymbolKind::Function;
            entry->type = fnType;
            entry->definition_loc = defLoc;
            entry->definition_length = nameLen;
            entry->signature = std::move(sig);
            entry->isGlobal = true;
            entry->hasDefinitionBody = !decl.isPrototype();
            entry->is_initialized = true;
            entry->is_used = false;
            if (decl.isPrototype()) {
                entry->prototype_loc = defLoc;
            }

            SymbolEntry* bound = model_.symbolTable->bind(std::move(entry));
            model_.bindNodeSymbol(&decl, bound);
            model_.addOccurrence(defLoc, nameLen, bound, true);
            return;
        }

        if (existing->kind != SymbolKind::Function) {
            std::ostringstream msg;
            msg << "redeclaration of '" << decl.name << "' as function conflicts with declaration at "
                << existing->definition_loc.toLineColString();
            model_.addSemanticError(defLoc, nameLen, "Duplicate declaration", msg.str());
            duplicateDecls_.insert(&decl);
            return;
        }

        if (!existing->signature.has_value() || !existing->signature->matches(sig)) {
            std::ostringstream msg;
            msg << "conflicting declaration of function '" << decl.name << "' (prototype mismatch: expected '"
                << (existing->signature ? existing->signature->toString() : "<unknown>") << "' from "
                << existing->definition_loc.toLineColString() << ", got '" << sig.toString() << "')";
            model_.addSemanticError(defLoc, nameLen, "Duplicate declaration", msg.str());
            duplicateDecls_.insert(&decl);
            return;
        }

        if (!decl.isPrototype()) {
            if (existing->hasDefinitionBody) {
                std::ostringstream msg;
                msg << "redefinition of function '" << decl.name << "' (previously defined at "
                    << existing->definition_loc.toLineColString() << ")";
                model_.addSemanticError(defLoc, nameLen, "Duplicate declaration", msg.str());
                duplicateDecls_.insert(&decl);
                return;
            }

            // Prototype followed by matching definition: promote entry to defined body.
            existing->hasDefinitionBody = true;
            existing->definition_loc = defLoc;
            existing->definition_length = nameLen;
            existing->signature = std::move(sig);
            existing->type = fnType;
            model_.bindNodeSymbol(&decl, existing);
            model_.addOccurrence(defLoc, nameLen, existing, true);
        } else {
            // Matching prototype repeating an earlier prototype or trailing a definition.
            if (!existing->prototype_loc.has_value()) {
                existing->prototype_loc = defLoc;
            }
            model_.bindNodeSymbol(&decl, existing);
            model_.addOccurrence(defLoc, nameLen, existing, true);
        }
    }

    FunctionSignature buildFunctionSignature(const FuncDecl& decl) const {
        FunctionSignature sig;
        sig.returnType = buildSemanticTypeFromAst(decl.returnType.get());
        sig.paramTypes.reserve(decl.params.size());
        sig.paramNames.reserve(decl.params.size());
        for (const auto& param : decl.params) {
            if (!param) {
                continue;
            }
            sig.paramTypes.push_back(buildSemanticTypeFromAst(param->type.get()));
            sig.paramNames.push_back(param->name);
        }
        return sig;
    }

    // -----------------------------------------------------------------------
    // Pass 2: Global Initializers & Function Bodies
    // -----------------------------------------------------------------------

    void resolveProgramBodies(const ProgramNode& program) {
        // Resolve global variables in linear declaration order so premature forward references fail.
        for (const auto& decl : program.declarations) {
            if (const auto* varDecl = dynamic_cast<const VarDecl*>(decl.get())) {
                resolveGlobalVarInitializer(*varDecl);
            }
        }

        // Resolve prototype parameter sanity/type expressions and function definition bodies.
        for (const auto& decl : program.declarations) {
            if (const auto* funcDecl = dynamic_cast<const FuncDecl*>(decl.get())) {
                if (funcDecl->isPrototype()) {
                    resolvePrototypeParams(*funcDecl);
                } else {
                    resolveFunctionBody(*funcDecl);
                }
            }
        }
    }

    void resolveGlobalVarInitializer(const VarDecl& decl) {
        inGlobalInitializer_ = true;
        if (decl.type) {
            decl.type->accept(*this);
        }
        if (decl.initializer) {
            decl.initializer->accept(*this);
        }
        inGlobalInitializer_ = false;

        if (duplicateDecls_.find(&decl) == duplicateDecls_.end()) {
            if (SymbolEntry* sym = model_.getSymbol(&decl)) {
                readyGlobalVars_.insert(sym);
            }
        }
    }

    void resolvePrototypeParams(const FuncDecl& decl) {
        std::unordered_set<std::string> seenParams;
        for (const auto& param : decl.params) {
            if (!param) {
                continue;
            }
            if (param->type) {
                param->type->accept(*this);
            }
            const std::size_t paramLen = safeIdentifierLength(param->name, param->spanLength);
            const SourceLocation paramLoc = normalizeLocation(param->nameLocation, filename_);
            if (!param->name.empty() && !seenParams.insert(param->name).second) {
                std::ostringstream msg;
                msg << "duplicate parameter declaration '" << param->name << "' in prototype of '"
                    << decl.name << "'";
                model_.addSemanticError(paramLoc, paramLen, "Duplicate declaration", msg.str());
            }
        }
        if (decl.returnType) {
            decl.returnType->accept(*this);
        }
    }

    void resolveFunctionBody(const FuncDecl& decl) {
        const SourceLocation startLoc = normalizeLocation(decl.location, filename_);
        SourceLocation endLoc = clampEndLocation(startLoc, decl.endLocation, filename_);
        if (decl.body) {
            const SourceLocation bodyEnd = clampEndLocation(startLoc, decl.body->endLocation, filename_);
            if (endLoc < bodyEnd) {
                endLoc = bodyEnd;
            }
        }

        if (decl.returnType) {
            decl.returnType->accept(*this);
        }

        model_.symbolTable->enterScope(
            ScopeKind::Function,
            "Function Scope [" + decl.name + "]",
            startLoc,
            endLoc);

        // Bind function parameters directly in Function Scope.
        for (const auto& param : decl.params) {
            if (!param) {
                continue;
            }
            if (param->type) {
                param->type->accept(*this);
            }

            const std::size_t paramLen = safeIdentifierLength(param->name, param->spanLength);
            const SourceLocation paramLoc = normalizeLocation(param->nameLocation, filename_);

            if (SymbolEntry* dup = model_.symbolTable->lookupCurrent(param->name)) {
                std::ostringstream msg;
                msg << "duplicate parameter '" << param->name << "' (previously declared at "
                    << dup->definition_loc.toLineColString() << ")";
                model_.addSemanticError(paramLoc, paramLen, "Duplicate declaration", msg.str());
                continue;
            }

            if (SymbolEntry* outer = model_.symbolTable->lookupOuter(param->name)) {
                std::ostringstream msg;
                msg << "parameter '" << param->name << "' shadows outer declaration at "
                    << outer->definition_loc.toLineColString();
                model_.addSemanticWarning(paramLoc, paramLen, "Variable shadows outer declaration", msg.str());
            }

            auto entry = std::make_unique<SymbolEntry>();
            entry->name = param->name;
            entry->kind = SymbolKind::Parameter;
            entry->type = buildSemanticTypeFromAst(param->type.get());
            entry->definition_loc = paramLoc;
            entry->definition_length = paramLen;
            entry->isGlobal = false;
            entry->is_initialized = true;
            entry->is_used = false;

            SymbolEntry* bound = model_.symbolTable->bind(std::move(entry));
            model_.bindNodeSymbol(param.get(), bound);
            model_.addOccurrence(paramLoc, paramLen, bound, true);
        }

        // Top-level local declarations of the function body live directly in Function Scope (Listing 2 / CH07).
        if (decl.body) {
            resolveBlockStatements(*decl.body);
        }

        emitUnusedVariableInfosInCurrentScope();
        model_.symbolTable->exitScope();
    }

    // -----------------------------------------------------------------------
    // Local Declarations, Blocks, Expressions & Usage Tracking
    // -----------------------------------------------------------------------

    void resolveLocalVarDecl(const VarDecl& decl) {
        // Resolve type array bounds and initializer BEFORE binding so `x: integer = x;` cannot see itself.
        if (decl.type) {
            decl.type->accept(*this);
        }
        if (decl.initializer) {
            decl.initializer->accept(*this);
        }

        const std::size_t nameLen = safeIdentifierLength(decl.name, decl.spanLength);
        const SourceLocation defLoc = normalizeLocation(decl.nameLocation, filename_);

        if (SymbolEntry* existing = model_.symbolTable->lookupCurrent(decl.name)) {
            std::ostringstream msg;
            msg << "duplicate declaration of '" << decl.name << "' in the same scope (previously declared at "
                << existing->definition_loc.toLineColString() << ")";
            model_.addSemanticError(defLoc, nameLen, "Duplicate declaration", msg.str());
            return;
        }

        if (SymbolEntry* outer = model_.symbolTable->lookupOuter(decl.name)) {
            std::ostringstream msg;
            msg << "variable '" << decl.name << "' shadows outer declaration at "
                << outer->definition_loc.toLineColString();
            model_.addSemanticWarning(defLoc, nameLen, "Variable shadows outer declaration", msg.str());
        }

        auto entry = std::make_unique<SymbolEntry>();
        entry->name = decl.name;
        entry->kind = SymbolKind::Variable;
        entry->type = buildSemanticTypeFromAst(decl.type.get());
        entry->definition_loc = defLoc;
        entry->definition_length = nameLen;
        entry->isGlobal = false;
        entry->is_initialized = (decl.initializer != nullptr);
        entry->is_used = false;

        SymbolEntry* bound = model_.symbolTable->bind(std::move(entry));
        model_.bindNodeSymbol(&decl, bound);
        model_.addOccurrence(defLoc, nameLen, bound, true);
    }

    void resolveBlockStatements(const BlockStmt& block) {
        for (const auto& stmt : block.statements) {
            if (stmt) {
                stmt->accept(*this);
            }
        }
    }

    void resolveScopedBlock(const BlockStmt& block, const std::string& scopeLabel) {
        const SourceLocation startLoc = normalizeLocation(block.location, filename_);
        const SourceLocation endLoc = clampEndLocation(startLoc, block.endLocation, filename_);
        model_.symbolTable->enterScope(ScopeKind::Block, scopeLabel, startLoc, endLoc);
        resolveBlockStatements(block);
        emitUnusedVariableInfosInCurrentScope();
        model_.symbolTable->exitScope();
    }

    void resolveBranchStatement(const StmtNode& stmt, const std::string& branchScopeLabel) {
        if (const auto* block = dynamic_cast<const BlockStmt*>(&stmt)) {
            resolveScopedBlock(*block, branchScopeLabel);
            return;
        }
        if (dynamic_cast<const VarDeclStmt*>(&stmt) != nullptr) {
            const SourceLocation startLoc = normalizeLocation(stmt.location, filename_);
            const SourceLocation endLoc = clampEndLocation(startLoc, stmt.endLocation, filename_);
            model_.symbolTable->enterScope(ScopeKind::Block, branchScopeLabel, startLoc, endLoc);
            stmt.accept(*this);
            emitUnusedVariableInfosInCurrentScope();
            model_.symbolTable->exitScope();
            return;
        }
        stmt.accept(*this);
    }

    void resolveExpr(const ExprNode& expr, ExprUsage usage) {
        const ExprUsage prev = currentUsage_;
        currentUsage_ = usage;
        expr.accept(*this);
        currentUsage_ = prev;
    }

    void resolveAssignmentTarget(const ExprNode& target) {
        if (const auto* ident = dynamic_cast<const IdentifierExpr*>(&target)) {
            resolveIdentifierUsage(*ident, ExprUsage::Write);
            return;
        }
        if (const auto* arrayIdx = dynamic_cast<const ArrayIndexExpr*>(&target)) {
            if (arrayIdx->index) {
                resolveExpr(*arrayIdx->index, ExprUsage::Read);
            }
            if (arrayIdx->array) {
                resolveAssignmentTarget(*arrayIdx->array);
            }
            return;
        }
        // Invalid lvalue expressions (checked later by TypeChecker): still resolve enclosed identifiers.
        resolveExpr(target, ExprUsage::Read);
    }

    SymbolEntry* resolveIdentifierUsage(const IdentifierExpr& node, ExprUsage usage) {
        const std::size_t identLen = safeIdentifierLength(node.name, node.spanLength);
        const SourceLocation useLoc = normalizeLocation(node.location, filename_);

        SymbolEntry* sym = model_.symbolTable->lookup(node.name);
        if (sym == nullptr) {
            model_.addSemanticError(
                useLoc,
                identLen,
                "Undefined symbol",
                "undefined symbol '" + node.name + "'");
            return nullptr;
        }

        if (inGlobalInitializer_ &&
            sym->isGlobal &&
            sym->kind == SymbolKind::Variable &&
            readyGlobalVars_.find(sym) == readyGlobalVars_.end()) {
            std::ostringstream msg;
            msg << "undefined symbol '" << node.name << "' (global variable declared later at "
                << sym->definition_loc.toLineColString() << " cannot be referenced before its declaration)";
            model_.addSemanticError(useLoc, identLen, "Undefined symbol", msg.str());
            return nullptr;
        }

        sym->references.push_back(useLoc);
        model_.bindNodeSymbol(&node, sym);
        model_.addOccurrence(useLoc, identLen, sym, false);

        if (usage == ExprUsage::Read || usage == ExprUsage::ReadWrite) {
            sym->is_used = true;
            if (sym->kind == SymbolKind::Variable && !sym->is_initialized) {
                model_.addSemanticWarning(
                    useLoc,
                    identLen,
                    "Use before initialization",
                    "variable '" + node.name + "' may be used before initialization");
            }
        }

        if (usage == ExprUsage::Write || usage == ExprUsage::ReadWrite) {
            if (sym->kind == SymbolKind::Variable || sym->kind == SymbolKind::Parameter) {
                sym->is_initialized = true;
            }
        }

        return sym;
    }

    std::unordered_map<SymbolEntry*, bool> snapshotVisibleInitializationState() const {
        std::unordered_map<SymbolEntry*, bool> snapshot;
        for (const ScopeNode* scope = model_.symbolTable->currentScope();
             scope != nullptr;
             scope = scope->parent) {
            for (const auto& [name, entry] : scope->symbols) {
                (void)name;
                if (entry) {
                    snapshot[entry.get()] = entry->is_initialized;
                }
            }
        }
        return snapshot;
    }

    void restoreInitializationState(const std::unordered_map<SymbolEntry*, bool>& snapshot) const {
        for (const auto& [sym, initVal] : snapshot) {
            sym->is_initialized = initVal;
        }
    }

    void emitUnusedVariableInfosInCurrentScope() {
        const ScopeNode* scope = model_.symbolTable->currentScope();
        if (scope == nullptr) {
            return;
        }
        for (const auto& name : scope->insertionOrder) {
            const auto it = scope->symbols.find(name);
            if (it == scope->symbols.end() || !it->second) {
                continue;
            }
            const SymbolEntry& entry = *it->second;
            if (entry.kind == SymbolKind::Variable && !entry.is_used) {
                model_.addSemanticInfo(
                    entry.definition_loc,
                    entry.definition_length,
                    "Unused variable",
                    "unused variable '" + entry.name + "'");
            }
        }
    }
};

} // namespace

void NameResolver::resolve(const ProgramNode& program,
                           SemanticModel& model,
                           const std::string& filename) {
    model.reset(filename);
    ResolverVisitor visitor(model, filename);
    visitor.run(program);
}

} // namespace bminor
