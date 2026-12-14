#ifndef BMINOR_SEMANTIC_SYMBOL_TABLE_HPP
#define BMINOR_SEMANTIC_SYMBOL_TABLE_HPP

#include "common/source_location.hpp"
#include "semantic/semantic_type.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace bminor {

struct ScopeNode;

/// Symbol categories required by the Phase 2 Symbol Table specification.
enum class SymbolKind {
    Variable,
    Function,
    Parameter
};

/// Returns the readable string label ("Variable", "Function", "Parameter").
std::string symbolKindToString(SymbolKind kind);

/// Function signature metadata stored on function SymbolEntry items.
struct FunctionSignature {
    std::shared_ptr<const SemanticType> returnType;
    std::vector<std::shared_ptr<const SemanticType>> paramTypes;
    std::vector<std::string> paramNames;

    bool matches(const FunctionSignature& other) const;
    std::string toString() const;
};

/// Symbol table entry containing all 9 minimum specification fields plus prototype/span metadata.
struct SymbolEntry {
    // 1-9: Minimum required fields per Phase 2 specification (page 3)
    std::string name;
    SymbolKind kind = SymbolKind::Variable;
    std::shared_ptr<const SemanticType> type;
    ScopeNode* scope = nullptr;
    SourceLocation definition_loc;
    std::vector<SourceLocation> references;
    std::optional<FunctionSignature> signature;
    bool is_initialized = false;
    bool is_used = false;

    // Extended tracking metadata
    std::size_t definition_length = 1;
    bool isGlobal = false;
    bool hasDefinitionBody = false;
    std::optional<SourceLocation> prototype_loc;
};

/// Lexical scope node types forming the persistent scope hierarchy tree.
enum class ScopeKind {
    Global,
    Function,
    Block
};

/// Persistent lexical scope node retaining symbol declarations, parent link, child scopes, and source range.
struct ScopeNode {
    std::size_t id = 0;
    ScopeKind kind = ScopeKind::Block;
    std::string label;
    SourceLocation startLocation;
    SourceLocation endLocation;
    ScopeNode* parent = nullptr;
    std::vector<std::unique_ptr<ScopeNode>> children;
    std::unordered_map<std::string, std::unique_ptr<SymbolEntry>> symbols;
    std::vector<std::string> insertionOrder;

    SourceRange range() const { return SourceRange{startLocation, endLocation}; }
};

/// Hierarchical symbol table supporting lexical scope resolution, persistent tree queries, and inspection dumps.
class SymbolTable {
public:
    SymbolTable();

    /// Resets the symbol table to a fresh Global Scope.
    void reset(const std::string& filename = "<input>");

    /// Enters a new child scope under the current scope and returns the created ScopeNode*.
    ScopeNode* enterScope(ScopeKind kind,
                          const std::string& label,
                          const SourceLocation& startLoc = {},
                          const SourceLocation& endLoc = {});

    /// Exits the current scope back to its parent (no-op at Global Scope).
    void exitScope();

    /// Sets the active scope pointer explicitly (useful for multi-pass resolution or unit tests).
    void setCurrentScope(ScopeNode* scope);

    ScopeNode* currentScope() { return currentScope_; }
    const ScopeNode* currentScope() const { return currentScope_; }

    ScopeNode* globalScope() { return globalScope_.get(); }
    const ScopeNode* globalScope() const { return globalScope_.get(); }

    /// Returns nesting depth (1 at Global Scope).
    std::size_t scopeLevel() const;

    /// Inserts a symbol entry into the current scope. Returns nullptr if duplicate exists in current scope.
    SymbolEntry* bind(std::unique_ptr<SymbolEntry> entry);

    /// Inserts a symbol entry into a specific target scope. Returns nullptr if duplicate exists in that scope.
    SymbolEntry* bindInScope(ScopeNode* targetScope, std::unique_ptr<SymbolEntry> entry);

    /// Searches from the current scope (or startScope) outward to Global Scope.
    SymbolEntry* lookup(const std::string& name, const ScopeNode* startScope = nullptr) const;

    /// Searches only the current (or target) scope without traversing parents.
    SymbolEntry* lookupCurrent(const std::string& name, const ScopeNode* targetScope = nullptr) const;

    /// Searches strictly enclosing parent scopes (startScope->parent up to Global Scope) for shadowing checks.
    SymbolEntry* lookupOuter(const std::string& name, const ScopeNode* startScope = nullptr) const;

    /// Finds the innermost ScopeNode whose [startLocation, endLocation] encloses cursor (falls back to globalScope).
    const ScopeNode* findScopeAt(const SourceLocation& cursor) const;

    /// Collects all symbols visible from scope, respecting shadowing and optionally hiding locals declared after beforeCursor.
    std::vector<const SymbolEntry*> collectVisibleSymbols(
        const ScopeNode* scope,
        const SourceLocation* beforeCursor = nullptr) const;

    /// Formats the persistent scope hierarchy and symbol entries into a readable tree (Listing 2 / Page 4 style).
    std::string dump() const;

private:
    std::unique_ptr<ScopeNode> globalScope_;
    ScopeNode* currentScope_ = nullptr;
    std::size_t nextScopeId_ = 1;
};

} // namespace bminor

#endif // BMINOR_SEMANTIC_SYMBOL_TABLE_HPP
