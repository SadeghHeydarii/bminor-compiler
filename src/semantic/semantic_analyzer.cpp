#include "semantic/semantic_analyzer.hpp"
#include "semantic/name_resolver.hpp"
#include "semantic/type_checker.hpp"

#include <algorithm>

namespace bminor {

namespace {

int diagnosticStageRank(DiagnosticStage stage) {
    switch (stage) {
        case DiagnosticStage::Lexical:   return 0;
        case DiagnosticStage::Syntactic: return 1;
        case DiagnosticStage::Semantic:  return 2;
    }
    return 3;
}

void sortDiagnosticsByLocation(std::vector<Diagnostic>& diagnostics) {
    std::stable_sort(diagnostics.begin(), diagnostics.end(),
                     [](const Diagnostic& lhs, const Diagnostic& rhs) {
                         const int cmp = compareLineCol(lhs.location, rhs.location);
                         if (cmp != 0) {
                             return cmp < 0;
                         }
                         return diagnosticStageRank(lhs.stage) < diagnosticStageRank(rhs.stage);
                     });
}

} // namespace

SemanticResult SemanticAnalyzer::analyze(const ProgramNode* program,
                                         const std::string& filename,
                                         const std::vector<Diagnostic>& priorDiagnostics) const {
    SemanticResult result;
    result.model.reset(filename);
    result.allDiagnostics = priorDiagnostics;

    if (program != nullptr) {
        NameResolver resolver;
        resolver.resolve(*program, result.model, filename);

        TypeChecker checker;
        checker.check(*program, result.model);

        sortDiagnosticsByLocation(result.model.diagnostics);
        result.allDiagnostics.insert(result.allDiagnostics.end(),
                                     result.model.diagnostics.begin(),
                                     result.model.diagnostics.end());
    }

    sortDiagnosticsByLocation(result.allDiagnostics);
    return result;
}

} // namespace bminor
