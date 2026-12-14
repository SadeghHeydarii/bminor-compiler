#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "semantic/name_resolver.hpp"
#include "semantic/semantic_model.hpp"

#include <iostream>

int main() {
    // TODO(M1-TEST-03): Implement comprehensive unit tests for two-pass NameResolver:
    //   1. Pass 1 global declarations & forward function calls via prototype before/after main (Page 4 example).
    //   2. Prototype vs definition signature compatibility and mismatch errors.
    //   3. Reject illegal forward variable references before declaration.
    //   4. Innermost-to-global lexical lookup, Undefined symbol errors, and Duplicate declaration errors.
    //   5. Shadowing warnings (inner block vs function vs global) without confusing same-named symbols.
    //   6. Tracking references, is_initialized (Use before initialization Warning), and is_used (Unused variable Info).
    //   7. Valid & invalid fixture verification (forward_refs.bminor, scope_shadowing.bminor, semantic_name_errors.bminor).
    std::cout << "[TODO(M1-TEST-03)] Name Resolver tests skeleton ready.\n";
    return 0;
}
