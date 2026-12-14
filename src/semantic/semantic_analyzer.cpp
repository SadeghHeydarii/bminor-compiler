#include "semantic/semantic_analyzer.hpp"
#include "semantic/name_resolver.hpp"
#include "semantic/type_checker.hpp"

namespace bminor {

SemanticResult SemanticAnalyzer::analyze(const ProgramNode* program,
                                         const std::string& filename,
                                         const std::vector<Diagnostic>& priorDiagnostics) const {
    // TODO(M1-FACADE-01): Run NameResolver::resolve followed by TypeChecker::check on non-null program
    // and aggregate priorDiagnostics (Lexical/Syntactic) with Semantic diagnostics into result.allDiagnostics.
    SemanticResult result;
    result.model.reset(filename);
    result.allDiagnostics = priorDiagnostics;
    if (program != nullptr) {
        NameResolver resolver;
        resolver.resolve(*program, result.model, filename);

        TypeChecker checker;
        checker.check(*program, result.model);

        result.allDiagnostics.insert(result.allDiagnostics.end(),
                                     result.model.diagnostics.begin(),
                                     result.model.diagnostics.end());
    }
    return result;
}

} // namespace bminor
