#include "intellisense/completion_engine.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <sstream>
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

std::string toLowerAscii(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (const unsigned char ch : input) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

std::string escapeJson(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (const unsigned char ch : input) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

// Optimal string alignment (Damerau-Levenshtein) distance handling insert, delete,
// substitution, and adjacent character transposition typos.
std::size_t damerauLevenshtein(const std::string& a, const std::string& b) {
    const std::size_t n = a.size();
    const std::size_t m = b.size();
    if (n == 0) return m;
    if (m == 0) return n;

    std::vector<std::size_t> prev2(m + 1, 0);
    std::vector<std::size_t> prev(m + 1, 0);
    std::vector<std::size_t> curr(m + 1, 0);

    for (std::size_t j = 0; j <= m; ++j) {
        prev[j] = j;
    }

    for (std::size_t i = 1; i <= n; ++i) {
        curr[0] = i;
        for (std::size_t j = 1; j <= m; ++j) {
            const std::size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            std::size_t best = std::min({
                prev[j] + 1,        // deletion
                curr[j - 1] + 1,    // insertion
                prev[j - 1] + cost  // substitution
            });
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                best = std::min(best, prev2[j - 2] + 1); // transposition
            }
            curr[j] = best;
        }
        prev2.swap(prev);
        prev.swap(curr);
    }
    return prev[m];
}

int scoreSubsequence(const std::string& lowerCand, const std::string& lowerPref) {
    std::size_t pIdx = 0;
    int bonus = 0;
    std::size_t lastMatch = lowerCand.size();
    int gapPenalty = 0;

    for (std::size_t cIdx = 0; cIdx < lowerCand.size() && pIdx < lowerPref.size(); ++cIdx) {
        if (lowerCand[cIdx] == lowerPref[pIdx]) {
            if (cIdx == 0 || lowerCand[cIdx - 1] == '_') {
                bonus += 8;
            }
            if (lastMatch != lowerCand.size() && cIdx == lastMatch + 1) {
                bonus += 6;
            } else if (lastMatch != lowerCand.size()) {
                gapPenalty += static_cast<int>(cIdx - lastMatch - 1);
            }
            lastMatch = cIdx;
            ++pIdx;
        }
    }
    if (pIdx != lowerPref.size()) {
        return -1;
    }
    const int raw = 60 + std::min(bonus, 40) - std::min(gapPenalty, 30);
    return std::max(25, std::min(raw, 105));
}

bool matchAndScore(const std::string& candidate,
                   const std::string& prefix,
                   bool enableFuzzy,
                   int& scoreOut) {
    if (prefix.empty()) {
        scoreOut = 50;
        return true;
    }

    // 1. Exact case-sensitive prefix match (highest priority).
    if (candidate.rfind(prefix, 0) == 0) {
        if (candidate.size() == prefix.size()) {
            scoreOut = 200;
        } else {
            const int lenPenalty = static_cast<int>(std::min<std::size_t>(40, candidate.size() - prefix.size()));
            scoreOut = 160 - lenPenalty;
        }
        return true;
    }

    const std::string lowerCand = toLowerAscii(candidate);
    const std::string lowerPref = toLowerAscii(prefix);

    // 2. Case-insensitive prefix match.
    if (lowerCand.rfind(lowerPref, 0) == 0) {
        if (lowerCand.size() == lowerPref.size()) {
            scoreOut = 150;
        } else {
            const int lenPenalty = static_cast<int>(std::min<std::size_t>(40, lowerCand.size() - lowerPref.size()));
            scoreOut = 130 - lenPenalty;
        }
        return true;
    }

    if (!enableFuzzy || lowerPref.size() < 2) {
        return false;
    }

    int bestFuzzy = -1;

    // 3a. Case-insensitive substring match.
    const std::size_t subPos = lowerCand.find(lowerPref);
    if (subPos != std::string::npos) {
        const int posPenalty = static_cast<int>(std::min<std::size_t>(30, subPos));
        const int lenPenalty = static_cast<int>(std::min<std::size_t>(20, lowerCand.size() - lowerPref.size()));
        bestFuzzy = std::max(bestFuzzy, 95 - posPenalty - lenPenalty);
    }

    // 3b. Ordered subsequence match.
    bestFuzzy = std::max(bestFuzzy, scoreSubsequence(lowerCand, lowerPref));

    // 3c. Edit-distance match for small typos (e.g. "factrial" -> "factorial", "reslut" -> "result").
    if (lowerPref.size() >= 3) {
        const std::size_t maxDist = (lowerPref.size() <= 5) ? 1
                                  : (lowerPref.size() <= 8) ? 2
                                  : std::max<std::size_t>(2, lowerPref.size() / 3);
        const std::size_t fullDist = damerauLevenshtein(lowerPref, lowerCand);
        const std::size_t maxLen = std::max(lowerPref.size(), lowerCand.size());
        if (fullDist <= maxDist && fullDist * 5 <= maxLen * 2) {
            const std::size_t lenDiff = (lowerCand.size() > lowerPref.size())
                                            ? (lowerCand.size() - lowerPref.size())
                                            : (lowerPref.size() - lowerCand.size());
            const int editScore = 75 - static_cast<int>(fullDist * 20) -
                                  static_cast<int>(std::min<std::size_t>(15, lenDiff * 3));
            bestFuzzy = std::max(bestFuzzy, std::max(15, editScore));
        } else if (lowerPref.size() >= 4 && lowerCand.size() > lowerPref.size()) {
            const std::size_t prefixDist = damerauLevenshtein(
                lowerPref, lowerCand.substr(0, lowerPref.size()));
            if (prefixDist <= 1) {
                bestFuzzy = std::max(bestFuzzy, 50 - static_cast<int>(prefixDist * 15));
            }
        }
    }

    if (bestFuzzy > 0) {
        scoreOut = bestFuzzy;
        return true;
    }
    return false;
}

void sortCompletionItems(std::vector<CompletionItem>& items) {
    std::sort(items.begin(), items.end(),
              [](const CompletionItem& lhs, const CompletionItem& rhs) {
                  if (lhs.score != rhs.score) {
                      return lhs.score > rhs.score;
                  }
                  if (lhs.matchesExpectedType != rhs.matchesExpectedType) {
                      return lhs.matchesExpectedType && !rhs.matchesExpectedType;
                  }
                  return lhs.label < rhs.label;
              });
}

void addTypeCandidates(const CompletionContext& ctx,
                       bool enableFuzzy,
                       std::vector<CompletionItem>& out) {
    struct TypeCandidate {
        const char* label;
        const char* detail;
    };
    static const TypeCandidate kBaseTypes[] = {
        {"integer", "built-in type"},
        {"boolean", "built-in type"},
        {"char", "built-in type"},
        {"string", "built-in type"},
        {"array", "array type (array [N] T)"}
    };

    for (const auto& cand : kBaseTypes) {
        int score = 0;
        if (matchAndScore(cand.label, ctx.prefix, enableFuzzy, score)) {
            out.push_back(CompletionItem{cand.label, "Type", cand.detail, score, false});
        }
    }
    if (ctx.allowVoidType) {
        int score = 0;
        if (matchAndScore("void", ctx.prefix, enableFuzzy, score)) {
            out.push_back(CompletionItem{"void", "Type", "return type (no value)", score, false});
        }
    }
}

std::string formatSymbolDetail(const SymbolEntry& entry) {
    if (entry.kind == SymbolKind::Function && entry.signature.has_value()) {
        return entry.signature->toString();
    }
    return entry.type ? entry.type->toString() : "<error>";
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
    (void)program;
    std::vector<CompletionItem> items;

    const CompletionContext ctx = detectContext(allTokens, model, filename, line, column);
    if (ctx.kind == CompletionContextKind::CommentOrLiteral ||
        ctx.kind == CompletionContextKind::Unknown) {
        return items;
    }

    if (ctx.kind == CompletionContextKind::TypeExpected) {
        addTypeCandidates(ctx, enableFuzzy, items);
        sortCompletionItems(items);
        return items;
    }

    if (model.symbolTable == nullptr) {
        return items;
    }

    const SourceLocation cursorLoc{filename, line, column};
    const ScopeNode* activeScope = model.symbolTable->findScopeAt(cursorLoc);
    const std::vector<const SymbolEntry*> visible =
        model.symbolTable->collectVisibleSymbols(activeScope, &cursorLoc);

    items.reserve(visible.size());
    for (const SymbolEntry* entry : visible) {
        if (entry == nullptr) {
            continue;
        }
        int score = 0;
        if (!matchAndScore(entry->name, ctx.prefix, enableFuzzy, score)) {
            continue;
        }

        bool matchesExpected = false;
        if (ctx.kind == CompletionContextKind::FunctionArgument &&
            ctx.expectedType != nullptr &&
            !ctx.expectedType->isError() &&
            entry->kind != SymbolKind::Function &&
            entry->type != nullptr &&
            !entry->type->isError()) {
            matchesExpected = SemanticType::isArrayParameterCompatible(
                *ctx.expectedType, *entry->type);
            if (matchesExpected) {
                score += 100;
            }
        }

        items.push_back(CompletionItem{
            entry->name,
            symbolKindToString(entry->kind),
            formatSymbolDetail(*entry),
            score,
            matchesExpected
        });
    }

    sortCompletionItems(items);
    return items;
}

std::string formatCompletionsTable(const std::vector<CompletionItem>& items) {
    if (items.empty()) {
        return "No completion suggestions.";
    }

    const std::string hLabel = "Label";
    const std::string hKind = "Kind";
    const std::string hDetail = "Detail";

    std::size_t wLabel = hLabel.size();
    std::size_t wKind = hKind.size();
    std::size_t wDetail = hDetail.size();

    std::vector<std::string> details;
    details.reserve(items.size());
    for (const auto& item : items) {
        std::string detail = item.detail;
        if (item.matchesExpectedType) {
            detail += " (expected)";
        }
        wLabel = std::max(wLabel, item.label.size());
        wKind = std::max(wKind, item.kind.size());
        wDetail = std::max(wDetail, detail.size());
        details.push_back(std::move(detail));
    }

    auto padRight = [](const std::string& s, std::size_t width) {
        return s.size() < width ? s + std::string(width - s.size(), ' ') : s;
    };

    std::ostringstream oss;
    oss << padRight(hLabel, wLabel) << " | "
        << padRight(hKind, wKind) << " | "
        << hDetail << '\n';
    oss << std::string(wLabel + 1, '-') << "+"
        << std::string(wKind + 2, '-') << "+"
        << std::string(wDetail + 1, '-');

    for (std::size_t i = 0; i < items.size(); ++i) {
        oss << '\n'
            << padRight(items[i].label, wLabel) << " | "
            << padRight(items[i].kind, wKind) << " | "
            << details[i];
    }
    return oss.str();
}

std::string formatCompletionsJson(const std::vector<CompletionItem>& items) {
    std::ostringstream oss;
    oss << '[';
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            oss << ',';
        }
        const CompletionItem& item = items[i];
        oss << "{\"label\":\"" << escapeJson(item.label)
            << "\",\"kind\":\"" << escapeJson(item.kind)
            << "\",\"detail\":\"" << escapeJson(item.detail)
            << "\",\"score\":" << item.score
            << ",\"matchesExpectedType\":" << (item.matchesExpectedType ? "true" : "false")
            << '}';
    }
    oss << ']';
    return oss.str();
}

} // namespace bminor
