#ifndef BMINOR_SEMANTIC_SEMANTIC_ANALYZER_HPP
#define BMINOR_SEMANTIC_SEMANTIC_ANALYZER_HPP

#include "ast/ast.hpp"
#include "common/diagnostic.hpp"
#include "semantic/semantic_model.hpp"

#include <string>
#include <vector>

namespace bminor {

/// Aggregated result from semantic analysis including unified diagnostics across prior and semantic passes.
struct SemanticResult {
    SemanticModel model;
    std::vector<Diagnostic> allDiagnostics;

    bool hasErrors() const { return hasErrorDiagnostics(allDiagnostics); }
};

/// High-level facade orchestrating NameResolver (Pass 1 & 2) followed by strict TypeChecker.
class SemanticAnalyzer {
public:
    SemanticResult analyze(const ProgramNode* program,
                           const std::string& filename = "<input>",
                           const std::vector<Diagnostic>& priorDiagnostics = {}) const;
};

} // namespace bminor

#endif // BMINOR_SEMANTIC_SEMANTIC_ANALYZER_HPP
