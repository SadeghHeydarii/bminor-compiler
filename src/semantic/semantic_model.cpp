#include "semantic/semantic_model.hpp"

namespace bminor {

SemanticModel::SemanticModel() : symbolTable(std::make_unique<SymbolTable>()) {}

void SemanticModel::reset(const std::string& filename) {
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
    if (node != nullptr && symbol != nullptr) {
        nodeToSymbol_[node] = symbol;
    }
}

SymbolEntry* SemanticModel::getSymbol(const ASTNode* node) const {
    const auto it = nodeToSymbol_.find(node);
    return it != nodeToSymbol_.end() ? it->second : nullptr;
}

void SemanticModel::addOccurrence(const SourceLocation& loc,
                                  std::size_t length,
                                  const SymbolEntry* symbol,
                                  bool isDeclaration) {
    if (symbol != nullptr) {
        occurrences_.push_back(SymbolOccurrence{loc, length > 0 ? length : 1, symbol, isDeclaration});
    }
}

const SymbolOccurrence* SemanticModel::findOccurrenceAt(std::size_t line, std::size_t column) const {
    const SymbolOccurrence* bestMatch = nullptr;
    for (const auto& occ : occurrences_) {
        if (occ.location.line == line &&
            column >= occ.location.column &&
            column < occ.location.column + occ.length) {
            if (bestMatch == nullptr || occ.length < bestMatch->length) {
                bestMatch = &occ;
            }
        }
    }
    return bestMatch;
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
    const auto it = nodeToType_.find(node);
    return it != nodeToType_.end() ? it->second : nullptr;
}

void SemanticModel::addDiagnostic(Diagnostic diag) {
    diagnostics.push_back(std::move(diag));
}

void SemanticModel::addSemanticError(const SourceLocation& loc,
                                     std::size_t length,
                                     const std::string& errorClass,
                                     const std::string& message) {
    diagnostics.emplace_back(DiagnosticStage::Semantic,
                              loc,
                              message,
                              DiagnosticSeverity::Error,
                              errorClass,
                              length > 0 ? length : 1);
}

void SemanticModel::addSemanticWarning(const SourceLocation& loc,
                                       std::size_t length,
                                       const std::string& errorClass,
                                       const std::string& message) {
    diagnostics.emplace_back(DiagnosticStage::Semantic,
                              loc,
                              message,
                              DiagnosticSeverity::Warning,
                              errorClass,
                              length > 0 ? length : 1);
}

void SemanticModel::addSemanticInfo(const SourceLocation& loc,
                                    std::size_t length,
                                    const std::string& errorClass,
                                    const std::string& message) {
    diagnostics.emplace_back(DiagnosticStage::Semantic,
                              loc,
                              message,
                              DiagnosticSeverity::Info,
                              errorClass,
                              length > 0 ? length : 1);
}

} // namespace bminor
