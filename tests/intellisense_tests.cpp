#include "intellisense/completion_engine.hpp"
#include "intellisense/hover_provider.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "semantic/semantic_model.hpp"

#include <iostream>

int main() {
    // TODO(M3-TEST-01): Implement standalone unit tests for CompletionEngine and HoverProvider:
    //   1. Context 1 (Statement/Expression start): suggest all visible variables, parameters, and functions.
    //   2. Context 2 (Identifier prefix): filter by prefix + verify Fuzzy Matching ranking on typos.
    //   3. Context 3 (Function argument list): extract callee & argIndex and prioritize items matching expected parameter type.
    //   4. Context 4 (Type expected after ':', 'function', 'array [...]'): suggest integer, boolean, char, string (+ void for return).
    //   5. Strict scope isolation: never suggest out-of-scope symbols or local vars declared after cursor.
    //   6. Comment/String suppression: do not suggest code identifiers inside comments or string literals.
    //   7. Incomplete code resilience (Example 5, page 8: "res|" without semicolon, unclosed call "foo(a, ").
    //   8. HoverProvider: exact declaration resolution for shadowed variables, function signature formatting, and JSON outputs.
    std::cout << "[TODO(M3-TEST-01)] IntelliSense tests skeleton ready.\n";
    return 0;
}
