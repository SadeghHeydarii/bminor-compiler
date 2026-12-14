#include "semantic/name_resolver.hpp"

namespace bminor {

void NameResolver::resolve(const ProgramNode& program,
                           SemanticModel& model,
                           const std::string& filename) {
    // TODO(M1-RESOLVE-01): Pass 1 (Global Declaration Scan) — register global variables, function prototypes,
    // and function definitions in Global Scope; detect duplicate declarations and prototype/definition mismatches.
    // TODO(M1-RESOLVE-02): Pass 2 (Global Initializer & Function Body Resolution) — resolve global initializers
    // in declaration order (rejecting forward variable references) and enter Function Scope per defined function.
    // TODO(M1-RESOLVE-03): Nested Block Scopes & Shadowing — create Block Scopes for if-true/if-else/for/block
    // with accurate SourceRange; detect same-scope duplicates (Error) vs outer shadowing (Warning).
    // TODO(M1-RESOLVE-04): Identifier & Call Resolution — lookup innermost->global, record symbol->references,
    // bind nodeToSymbol & occurrences, report Undefined symbol (Error) without aborting.
    // TODO(M1-RESOLVE-05): Initialization & Usage Tracking — track is_initialized (assignments, ++/--, if-else)
    // for Use before initialization (Warning) and is_used for Unused variable (Info) upon exiting scopes.
    (void)program;
    model.reset(filename);
}

} // namespace bminor
