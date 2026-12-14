#ifndef BMINOR_SEMANTIC_SEMANTIC_MODEL_HPP
#define BMINOR_SEMANTIC_SEMANTIC_MODEL_HPP

#include "ast/ast.hpp"
#include "common/diagnostic.hpp"
#include "semantic/semantic_type.hpp"
#include "semantic/symbol_table.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace bminor {

/// Records an identifier declaration or usage site bound to a SymbolEntry for O(N) / exact Hover lookup.
struct SymbolOccurrence {
    SourceLocation location;
    std::size_t length = 1;
    const SymbolEntry* symbol = nullptr;
    bool isDeclaration = false;
};

/// Shared semantic analysis artifact produced by NameResolver & TypeChecker and consumed by IntelliSense & CLI.
class SemanticModel {
public:
    std::unique_ptr<SymbolTable> symbolTable;
    std::vector<Diagnostic> diagnostics;

    SemanticModel();

    void reset(const std::string& filename = "<input>");

    // Symbol bindings (populated by NameResolver in Member 1, or test helpers in M2/M3 unit tests)
    void bindNodeSymbol(const ASTNode* node, SymbolEntry* symbol);
    SymbolEntry* getSymbol(const ASTNode* node) const;

    // Occurrence bindings for Hover & location-based lookup
    void addOccurrence(const SourceLocation& loc,
                       std::size_t length,
                       const SymbolEntry* symbol,
                       bool isDeclaration);
    const SymbolOccurrence* findOccurrenceAt(std::size_t line, std::size_t column) const;
    const SymbolEntry* findSymbolAt(std::size_t line, std::size_t column) const;

    // Expression/Node type bindings (populated by TypeChecker in Member 2)
    void setNodeType(const ASTNode* node, std::shared_ptr<const SemanticType> type);
    std::shared_ptr<const SemanticType> getNodeType(const ASTNode* node) const;

    // Diagnostics helpers
    void addDiagnostic(Diagnostic diag);
    void addSemanticError(const SourceLocation& loc,
                          std::size_t length,
                          const std::string& errorClass,
                          const std::string& message);
    void addSemanticWarning(const SourceLocation& loc,
                            std::size_t length,
                            const std::string& errorClass,
                            const std::string& message);
    void addSemanticInfo(const SourceLocation& loc,
                         std::size_t length,
                         const std::string& errorClass,
                         const std::string& message);

    bool hasErrors() const { return hasErrorDiagnostics(diagnostics); }

private:
    std::unordered_map<const ASTNode*, SymbolEntry*> nodeToSymbol_;
    std::unordered_map<const ASTNode*, std::shared_ptr<const SemanticType>> nodeToType_;
    std::vector<SymbolOccurrence> occurrences_;
};

} // namespace bminor

#endif // BMINOR_SEMANTIC_SEMANTIC_MODEL_HPP
