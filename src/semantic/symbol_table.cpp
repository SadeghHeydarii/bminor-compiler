#include "semantic/symbol_table.hpp"

namespace bminor {

std::string symbolKindToString(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Variable:  return "Variable";
        case SymbolKind::Function:  return "Function";
        case SymbolKind::Parameter: return "Parameter";
    }
    return "Variable";
}

bool FunctionSignature::matches(const FunctionSignature& other) const {
    // TODO(M1-SYMTAB-01): Compare returnType and all parameter types for prototype/definition consistency.
    (void)other;
    return false;
}

std::string FunctionSignature::toString() const {
    // TODO(M1-SYMTAB-01): Format "(type1, type2) -> returnType" (and named parameter variant if populated).
    return "() -> void";
}

SymbolTable::SymbolTable() {
    reset();
}

void SymbolTable::reset(const std::string& filename) {
    // TODO(M1-SYMTAB-01): Initialize root Global Scope node with filename and reset scope IDs.
    globalScope_ = std::make_unique<ScopeNode>();
    globalScope_->id = 0;
    globalScope_->kind = ScopeKind::Global;
    globalScope_->label = "Global Scope";
    globalScope_->startLocation = SourceLocation{filename, 1, 1};
    globalScope_->endLocation = SourceLocation{filename, 1, 1};
    currentScope_ = globalScope_.get();
    nextScopeId_ = 1;
}

ScopeNode* SymbolTable::enterScope(ScopeKind kind,
                                   const std::string& label,
                                   const SourceLocation& startLoc,
                                   const SourceLocation& endLoc) {
    // TODO(M1-SYMTAB-02): Allocate a child ScopeNode under currentScope_, attach it, and advance currentScope_.
    (void)kind;
    (void)label;
    (void)startLoc;
    (void)endLoc;
    return currentScope_;
}

void SymbolTable::exitScope() {
    // TODO(M1-SYMTAB-02): Pop currentScope_ back to currentScope_->parent when not at Global Scope.
}

void SymbolTable::setCurrentScope(ScopeNode* scope) {
    if (scope != nullptr) {
        currentScope_ = scope;
    }
}

std::size_t SymbolTable::scopeLevel() const {
    // TODO(M1-SYMTAB-02): Count depth from currentScope_ up to globalScope_.
    return 1;
}

SymbolEntry* SymbolTable::bind(std::unique_ptr<SymbolEntry> entry) {
    return bindInScope(currentScope_, std::move(entry));
}

SymbolEntry* SymbolTable::bindInScope(ScopeNode* targetScope, std::unique_ptr<SymbolEntry> entry) {
    // TODO(M1-SYMTAB-02): Insert entry into targetScope if name is not already present; set entry->scope and insertionOrder.
    (void)targetScope;
    (void)entry;
    return nullptr;
}

SymbolEntry* SymbolTable::lookup(const std::string& name, const ScopeNode* startScope) const {
    // TODO(M1-SYMTAB-02): Search from startScope (or currentScope_) outward through parent pointers to Global Scope.
    (void)name;
    (void)startScope;
    return nullptr;
}

SymbolEntry* SymbolTable::lookupCurrent(const std::string& name, const ScopeNode* targetScope) const {
    // TODO(M1-SYMTAB-02): Search only the targetScope (or currentScope_) hash map without walking parents.
    (void)name;
    (void)targetScope;
    return nullptr;
}

SymbolEntry* SymbolTable::lookupOuter(const std::string& name, const ScopeNode* startScope) const {
    // TODO(M1-SYMTAB-02): Search strictly parent scopes of startScope (or currentScope_) to detect shadowing.
    (void)name;
    (void)startScope;
    return nullptr;
}

const ScopeNode* SymbolTable::findScopeAt(const SourceLocation& cursor) const {
    // TODO(M1-SYMTAB-03): Recursively locate the innermost ScopeNode whose SourceRange encloses cursor.
    (void)cursor;
    return globalScope_.get();
}

std::vector<const SymbolEntry*> SymbolTable::collectVisibleSymbols(
    const ScopeNode* scope,
    const SourceLocation* beforeCursor) const {
    // TODO(M1-SYMTAB-03): Collect visible symbols from scope outward, respecting shadowing and beforeCursor declaration order.
    (void)scope;
    (void)beforeCursor;
    return {};
}

std::string SymbolTable::dump() const {
    // TODO(M1-SYMTAB-04): Format persistent scope hierarchy and entries matching Listing 2 / Page 4 style.
    return "Global Scope\n";
}

} // namespace bminor
