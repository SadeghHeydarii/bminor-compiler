#include "intellisense/completion_engine.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace bminor {

namespace {

struct CursorPos {
    std::size_t line = 1;
    std::size_t column = 1;
};

int comparePos(std::size_t l1, std::size_t c1, std::size_t l2, std::size_t c2) {
    if (l1 != l2) {
        return l1 < l2 ? -1 : 1;
    }
    if (c1 != c2) {
        return c1 < c2 ? -1 : 1;
    }
    return 0;
}

CursorPos computeTokenEnd(const Token& tok) {
    std::size_t line = tok.location.line;
    std::size_t col = tok.location.column;
    if (tok.type == TokenType::END_OF_FILE) {
        return CursorPos{line, col};
    }
    // Mirror Lexer::advance() line/column rules exactly (newline resets on '\n').
    for (const char ch : tok.lexeme) {
        if (ch == '\n') {
            ++line;
            col = 1;
        } else {
            ++col;
        }
    }
    return CursorPos{line, col};
}

bool isUnterminatedCommentOrLiteral(const Token& tok) {
    if (tok.type != TokenType::INVALID || tok.lexeme.empty()) {
        return false;
    }
    return tok.lexeme[0] == '"' ||
           tok.lexeme[0] == '\'' ||
           tok.lexeme.rfind("/*", 0) == 0;
}

bool isCursorInsideCommentOrLiteral(const Token& tok,
                                    std::size_t line,
                                    std::size_t column) {
    const std::size_t startLine = tok.location.line;
    const std::size_t startCol = tok.location.column;
    const CursorPos end = computeTokenEnd(tok);

    if (tok.type == TokenType::COMMENT_LINE) {
        return line == startLine && column > startCol && column <= end.column;
    }
    if (tok.type == TokenType::COMMENT_BLOCK ||
        tok.type == TokenType::STRING_LITERAL ||
        tok.type == TokenType::CHAR_LITERAL) {
        return comparePos(line, column, startLine, startCol) > 0 &&
               comparePos(line, column, end.line, end.column) < 0;
    }
    if (isUnterminatedCommentOrLiteral(tok)) {
        return comparePos(line, column, startLine, startCol) > 0 &&
               comparePos(line, column, end.line, end.column) <= 0;
    }
    return false;
}

bool isSingleLineWordPrefixToken(const Token& tok, bool atTokenEnd) {
    if (tok.type == TokenType::IDENT ||
        isTypeKeyword(tok.type) ||
        tok.type == TokenType::KW_ARRAY ||
        tok.type == TokenType::KW_VOID ||
        tok.type == TokenType::BOOL_LITERAL) {
        return true;
    }
    if (isKeyword(tok.type)) {
        // Keep trailing cursor right after 'function' as TypeExpected; other keywords
        // act as prefix only while editing strictly inside them.
        return !atTokenEnd;
    }
    return false;
}

bool isArrayElementTypePosition(const std::vector<const Token*>& preceding) {
    if (preceding.empty() || preceding.back()->type != TokenType::RBRACKET) {
        return false;
    }
    std::size_t idx = preceding.size();
    bool sawBracketGroup = false;
    while (idx > 0 && preceding[idx - 1]->type == TokenType::RBRACKET) {
        sawBracketGroup = true;
        std::size_t depth = 1;
        --idx;
        while (idx > 0 && depth > 0) {
            --idx;
            if (preceding[idx]->type == TokenType::RBRACKET) {
                ++depth;
            } else if (preceding[idx]->type == TokenType::LBRACKET) {
                --depth;
            }
        }
        if (depth != 0) {
            return false;
        }
    }
    return sawBracketGroup && idx > 0 && preceding[idx - 1]->type == TokenType::KW_ARRAY;
}

bool detectFunctionArgumentContext(const std::vector<const Token*>& preceding,
                                   CompletionContext& ctx) {
    int parenDepth = 0;
    int bracketDepth = 0;
    std::size_t commaCount = 0;

    for (std::size_t i = preceding.size(); i > 0; --i) {
        const Token* tok = preceding[i - 1];
        switch (tok->type) {
            case TokenType::RPAREN:
                ++parenDepth;
                break;
            case TokenType::LPAREN:
                if (parenDepth > 0) {
                    --parenDepth;
                } else {
                    if (bracketDepth != 0) {
                        return false;
                    }
                    if (i - 1 == 0) {
                        return false;
                    }
                    const Token* calleeTok = preceding[i - 2];
                    if (calleeTok->type != TokenType::IDENT) {
                        return false;
                    }
                    if (i >= 3 && preceding[i - 3]->type == TokenType::KW_FUNCTION) {
                        return false;
                    }
                    ctx.kind = CompletionContextKind::FunctionArgument;
                    ctx.calleeName = calleeTok->lexeme;
                    ctx.argumentIndex = commaCount;
                    return true;
                }
                break;
            case TokenType::RBRACKET:
                ++bracketDepth;
                break;
            case TokenType::LBRACKET:
                if (bracketDepth > 0) {
                    --bracketDepth;
                } else {
                    // Inside an array subscript (e.g. foo(arr[|])) — do not apply callee param type.
                    return false;
                }
                break;
            case TokenType::COMMA:
                if (parenDepth == 0 && bracketDepth == 0) {
                    ++commaCount;
                }
                break;
            case TokenType::SEMI:
            case TokenType::LBRACE:
            case TokenType::RBRACE:
                if (parenDepth == 0) {
                    return false;
                }
                break;
            default:
                break;
        }
    }
    return false;
}

} // namespace

CompletionContext CompletionEngine::detectContext(const std::vector<Token>& allTokens,
                                                  const SemanticModel& model,
                                                  const std::string& filename,
                                                  std::size_t line,
                                                  std::size_t column) const {
    CompletionContext ctx;
    if (line == 0 || column == 0) {
        return ctx;
    }

    // 1. Check whether cursor lies inside any comment or string/char literal
    //    (including unterminated ones emitted as INVALID by the Lexer).
    for (const auto& tok : allTokens) {
        if (isCursorInsideCommentOrLiteral(tok, line, column)) {
            ctx.kind = CompletionContextKind::CommentOrLiteral;
            return ctx;
        }
    }

    // 2. Locate an active identifier/keyword token ending at or spanning the cursor
    //    to extract the typed prefix, and collect all non-trivia tokens before it.
    std::size_t activeIndex = allTokens.size();
    for (std::size_t i = 0; i < allTokens.size(); ++i) {
        const Token& tok = allTokens[i];
        if (tok.type == TokenType::END_OF_FILE || isTrivia(tok.type)) {
            continue;
        }
        const CursorPos end = computeTokenEnd(tok);
        if (tok.location.line != line || end.line != line) {
            continue;
        }
        if (column > tok.location.column && column <= end.column) {
            const bool atTokenEnd = (column == end.column);
            if (isSingleLineWordPrefixToken(tok, atTokenEnd)) {
                const std::size_t prefixLen = column - tok.location.column;
                ctx.prefix = tok.lexeme.substr(0, prefixLen);
                activeIndex = i;
                break;
            }
        }
    }

    std::vector<const Token*> preceding;
    preceding.reserve(allTokens.size());
    for (std::size_t i = 0; i < allTokens.size(); ++i) {
        if (i == activeIndex) {
            break;
        }
        const Token& tok = allTokens[i];
        if (tok.type == TokenType::END_OF_FILE) {
            break;
        }
        if (isTrivia(tok.type)) {
            continue;
        }
        if (activeIndex == allTokens.size() &&
            comparePos(tok.location.line, tok.location.column, line, column) >= 0) {
            break;
        }
        preceding.push_back(&tok);
    }

    // 3. Context 4: Type-expected positions (after ':', 'function', or 'array [N]').
    if (!preceding.empty()) {
        const TokenType prevType = preceding.back()->type;
        if (prevType == TokenType::COLON) {
            ctx.kind = CompletionContextKind::TypeExpected;
            ctx.allowVoidType = false;
            return ctx;
        }
        if (prevType == TokenType::KW_FUNCTION) {
            ctx.kind = CompletionContextKind::TypeExpected;
            ctx.allowVoidType = true;
            return ctx;
        }
        if (isArrayElementTypePosition(preceding)) {
            ctx.kind = CompletionContextKind::TypeExpected;
            ctx.allowVoidType = false;
            return ctx;
        }
    }

    // 4. Context 3: Function call argument list (calleeName, argumentIndex, expectedType).
    if (detectFunctionArgumentContext(preceding, ctx)) {
        if (model.symbolTable != nullptr) {
            const ScopeNode* scope = model.symbolTable->findScopeAt(
                SourceLocation{filename, line, column});
            const SymbolEntry* calleeSym = model.symbolTable->lookup(ctx.calleeName, scope);
            if (calleeSym != nullptr &&
                calleeSym->kind == SymbolKind::Function &&
                calleeSym->signature.has_value() &&
                ctx.argumentIndex < calleeSym->signature->paramTypes.size()) {
                ctx.expectedType = calleeSym->signature->paramTypes[ctx.argumentIndex];
            }
        }
        return ctx;
    }

    // 5. Context 1 & 2: Identifier prefix or statement/expression start.
    ctx.kind = ctx.prefix.empty() ? CompletionContextKind::StatementOrExprStart
                                  : CompletionContextKind::IdentifierPrefix;
    return ctx;
}

std::vector<CompletionItem> CompletionEngine::complete(const std::vector<Token>& allTokens,
                                                       const ProgramNode* program,
                                                       const SemanticModel& model,
                                                       const std::string& filename,
                                                       std::size_t line,
                                                       std::size_t column,
                                                       bool enableFuzzy) const {
    // TODO(M3-COMP-02): Query SymbolTable::findScopeAt and collectVisibleSymbols strictly within lexical scope
    // (hiding locals declared after cursor), or emit B-Minor data types in TypeExpected context.
    // TODO(M3-COMP-03): Filter by prefix, compute Fuzzy Matching scores when enableFuzzy is true,
    // and boost suggestions matching context.expectedType in FunctionArgument context.
    // TODO(M3-COMP-04): Handle incomplete AST/blocks smoothly using token context + partial SymbolTable.
    (void)allTokens;
    (void)program;
    (void)model;
    (void)filename;
    (void)line;
    (void)column;
    (void)enableFuzzy;
    return {};
}

std::string formatCompletionsTable(const std::vector<CompletionItem>& items) {
    // TODO(M3-COMP-04): Format completions as "Label | Kind | Detail" aligned table (Example 5, page 8).
    (void)items;
    return "";
}

std::string formatCompletionsJson(const std::vector<CompletionItem>& items) {
    // TODO(M3-COMP-04): Format completions as a JSON array with label, kind, detail, score, and matchesExpectedType.
    (void)items;
    return "[]";
}

} // namespace bminor
