#ifndef BMINOR_INTELLISENSE_COMPLETION_ENGINE_HPP
#define BMINOR_INTELLISENSE_COMPLETION_ENGINE_HPP

#include "ast/ast.hpp"
#include "lexer/token.hpp"
#include "semantic/semantic_model.hpp"
#include "semantic/semantic_type.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace bminor {

/// Syntactic/semantic context detected at the cursor position for context-aware completion.
enum class CompletionContextKind {
    StatementOrExprStart,
    IdentifierPrefix,
    FunctionArgument,
    TypeExpected,
    CommentOrLiteral,
    Unknown
};

/// Captures cursor context details used to query SymbolTable and filter/rank completion items.
struct CompletionContext {
    CompletionContextKind kind = CompletionContextKind::Unknown;
    std::string prefix;
    std::string calleeName;
    std::size_t argumentIndex = 0;
    bool allowVoidType = false;
    std::shared_ptr<const SemanticType> expectedType;
};

/// Single code-completion candidate matching Section 4 (Example 5: Label, Kind, Detail).
struct CompletionItem {
    std::string label;
    std::string kind;
    std::string detail;
    int score = 0;
    bool matchesExpectedType = false;
};

/// Context-aware B-Minor auto-completion engine backed by Lexer tokens, AST, and SymbolTable.
class CompletionEngine {
public:
    /// Detects the syntactic/semantic completion context at 1-based (line, column).
    CompletionContext detectContext(const std::vector<Token>& allTokens,
                                    const SemanticModel& model,
                                    const std::string& filename,
                                    std::size_t line,
                                    std::size_t column) const;

    /// Computes ranked, scope-aware completion suggestions at 1-based (line, column).
    std::vector<CompletionItem> complete(const std::vector<Token>& allTokens,
                                         const ProgramNode* program,
                                         const SemanticModel& model,
                                         const std::string& filename,
                                         std::size_t line,
                                         std::size_t column,
                                         bool enableFuzzy = true) const;
};

/// Formats completion suggestions as a readable table matching Example 5 (Label | Kind | Detail).
std::string formatCompletionsTable(const std::vector<CompletionItem>& items);

/// Formats completion suggestions as a machine-readable JSON array.
std::string formatCompletionsJson(const std::vector<CompletionItem>& items);

} // namespace bminor

#endif // BMINOR_INTELLISENSE_COMPLETION_ENGINE_HPP
