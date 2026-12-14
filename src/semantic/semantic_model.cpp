#include "semantic/semantic_model.hpp"

namespace bminor {

SemanticModel::SemanticModel() : symbolTable(std::make_unique<SymbolTable>()) {}

void SemanticModel::reset(const std::string& filename) {
    // TODO(M1-MODEL-01): Reset symbolTable, nodeToSymbol_, nodeToType_, occurrences_, and diagnostics.
    if (!symbolTable) {
        symbolTable = std::make_unique<SymbolTable>();
    }
    symbolTable->reset(filename);
    nodeToSymbol_.clear();
    nodeToType_.clear();
    occurrences_.clear();
    diagnostics.clear();
}

void SemanticModel::bindNodeSymbol(const ASTNode* node, SymbolEntry* symbol) {
    // TODO(M1-MODEL-01): Associate AST node with its resolved SymbolEntry*.
    if (node != nullptr && symbol != nullptr) {
        nodeToSymbol_[node] = symbol;
    }
}

SymbolEntry* SemanticModel::getSymbol(const ASTNode* node) const {
    auto it = nodeToSymbol_.find(node);
    return it != nodeToSymbol_.end() ? it->second : nullptr;
}

void SemanticModel::addOccurrence(const SourceLocation& loc,
                                  std::size_t length,
                                  const SymbolEntry* symbol,
                                  bool isDeclaration) {
    // TODO(M1-MODEL-02): Record exact symbol occurrence span for Hover and reference queries.
    if (symbol != nullptr) {
        occurrences_.push_back(SymbolOccurrence{loc, length > 0 ? length : 1, symbol, isDeclaration});
    }
}

const SymbolOccurrence* SemanticModel::findOccurrenceAt(std::size_t line, std::size_t column) const {
    // TODO(M1-MODEL-02): Locate the occurrence whose [column, column + length) span contains (line, column).
    (void)line;
    (void)column;
    return nullptr;
}

const SymbolEntry* SemanticModel::findSymbolAt(std::size_t line, std::size_t column) const {
    const SymbolOccurrence* occ = findOccurrenceAt(line, column);
    return occ != nullptr ? occ->symbol : nullptr;
}

void SemanticModel::setNodeType(const ASTNode* node, std::shared_ptr<const SemanticType> type) {
    if (node != nullptr && type != nullptr) {
        nodeToType_[node] = std::move(type);
    }
}

std::shared_ptr<const SemanticType> SemanticModel::getNodeType(const ASTNode* node) const {
    auto it = nodeToType_.find(node);
    return it != nodeToType_.end() ? it->second : nullptr;
}

void SemanticModel::addDiagnostic(Diagnostic diag) {
    diagnostics.push_back(std::move(diag));
}

void SemanticModel::addSemanticError(const SourceLocation& loc,
                                     std::size_t length,
                                     const std::string& errorClass,
                                     const std::string& message) {
    diagnostics.push_back(Diagnostic{
        DiagnosticStage::Semantic,
        loc,
        message,
        DiagnosticSeverity::Error,
        errorClass,
        length > 0 ? length : 1
    });
}

void SemanticModel::addSemanticWarning(const SourceLocation& loc,
                                       std::size_t length,
                                       const std::string& errorClass,
                                       const std::string& message) {
    diagnostics.push_back(Diagnostic{
        DiagnosticStage::Semantic,
        loc,
        message,
        DiagnosticSeverity::Warning,
        errorClass,
        length > 0 ? length : 1
    });
}

void SemanticModel::addSemanticInfo(const SourceLocation& loc,
                                    std::size_t length,
                                    const std::string& errorClass,
                                    const std::string& message) {
    diagnostics.push_back(Diagnostic{
        DiagnosticStage::Semantic,
        loc,
        message,
        DiagnosticSeverity::Info,
        errorClass,
        length > 0 ? length : 1
    });
}

} // namespace bminor
