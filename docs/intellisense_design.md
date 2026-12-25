# IntelliSense Engine Design (Auto-Completion & Hover)

This document describes the architecture, algorithms, ranking heuristics, incomplete-code strategy, and limitations of the Phase 2 B-Minor IntelliSense engine (`include/intellisense/` and `src/intellisense/`).

---

## 1. Context-Aware Code Completion (`CompletionEngine::detectContext`)

Rather than performing naive text matching, `CompletionEngine::detectContext` combines the lossless lexer stream (`LexResult::allTokens`) with the persistent `SymbolTable` scope tree in `SemanticModel` at a 1-based `(line, column)` cursor position:

1. **Line/Column Span Matching (`computeTokenEnd`):**
   - Mirrors `Lexer::advance()` rules strictly (line increments and column resets to `1` only on `\n`) so multi-line block comments and CRLF files align accurately.
2. **Comment and Literal Suppression (`CommentOrLiteral`):**
   - Returns `CommentOrLiteral` (emitting zero suggestions) whenever the cursor lies inside:
     - `COMMENT_LINE` (`// ...`, through end of line)
     - `COMMENT_BLOCK` (`/* ... */`, strictly between start and end)
     - `STRING_LITERAL` or `CHAR_LITERAL` (strictly between opening and closing quotes)
     - Unterminated comments/strings/chars emitted by the `Lexer` as `TokenType::INVALID` starting with `/*`, `"`, or `'` (including at EOF).
   - Cursors placed immediately after a closing `"` or `*/` are outside the literal and remain eligible for completion.
3. **Active Word Prefix Extraction:**
   - Identifies single-line tokens spanning `(tok.column, tok.endColumn]` for `IDENT`, built-in type keywords (`integer`, `boolean`, `char`, `string`, `array`, `void`), and `BOOL_LITERAL`, extracting `prefix = tok.lexeme.substr(0, column - tok.column)`.
   - Other keywords (`if`, `for`, `return`, etc.) act as a prefix only while the cursor is strictly inside the token; a trailing cursor right after `function` preserves `TypeExpected` with `allowVoidType = true`.
   - Builds `preceding`, the ordered sequence of non-trivia, non-EOF tokens strictly before the active prefix token (or cursor).
4. **Classification of All 4 Completion Contexts:**
   - **Context 4 — `TypeExpected`:** Checked before call arguments. Matches:
     - Immediately after `:` (`allowVoidType = false`)
     - Immediately after `function` (`allowVoidType = true`, enabling `void` return type completion)
     - Immediately after one or more balanced `[ ... ]` groups preceded by `array`, e.g., `array [5] |`, `array [] |`, or `array [2][3] |` (`allowVoidType = false`). Positions inside `[ ... ]` remain expression positions.
   - **Context 3 — `FunctionArgument`:** Scans `preceding` backward tracking balanced `()` and `[]` depths and counting `,` delimiters at depth `0`:
     - Stops at statement/block boundaries (`;`, `{`, `}`) at `parenDepth == 0` so an unclosed earlier call never leaks into subsequent statements.
     - Aborts on an unmatched `[` (e.g., `foo(arr[|])`) so callee parameter types are not erroneously applied to array index expressions.
     - Requires the token preceding the unmatched `(` to be `IDENT` (naturally excluding `if (...)`, `for (...)`, `while (...)`, and rejecting `function` header forms).
     - Records `calleeName`, `argumentIndex` (0-based comma count), and looks up `expectedType` from `SymbolTable::lookup(calleeName, findScopeAt(cursor))` when the callee has a `FunctionSignature` with `argumentIndex < paramTypes.size()`.
   - **Context 1 — `StatementOrExprStart`:** No preceding type/call trigger and empty `prefix`.
   - **Context 2 — `IdentifierPrefix`:** No preceding type/call trigger and non-empty `prefix`.

---

## 2. Scope-Bounded Querying, Fuzzy Matching & Ranking

`CompletionEngine::complete` resolves candidates exclusively through semantic scope data (unless `ctx.kind == TypeExpected`, which emits `integer`, `boolean`, `char`, `string`, `array`, and conditionally `void`):

1. **Strict Lexical Scope Visibility:**
   - Computes `activeScope = model.symbolTable->findScopeAt(SourceLocation{filename, line, column})`.
   - Calls `model.symbolTable->collectVisibleSymbols(activeScope, &cursorLoc)`:
     - Excludes locals belonging to sibling functions or closed child blocks.
     - Excludes local variables declared after `cursorLoc` while keeping any shadowed outer declaration visible prior to the inner declaration point.
     - Enforces lexical shadowing so only the innermost active binding for a duplicated name appears.
2. **Prefix & Fuzzy Scoring (`matchAndScore`):**
   - Empty prefix: base score `50`.
   - Exact case-sensitive match / prefix: `200` (exact) or `160 - min(40, suffixLen)`.
   - Case-insensitive match / prefix: `150` (exact) or `130 - min(40, suffixLen)`.
   - When `enableFuzzy == true` and `prefix.size() >= 2`, takes the maximum of:
     - **Case-insensitive substring match:** `95 - min(30, pos) - min(20, extraLen)`.
     - **Ordered subsequence match:** rewards leading/underscore word boundaries (`+8`) and consecutive characters (`+6`), penalizing gaps, clamped to `[25, 105]`.
     - **Optimal string alignment (Damerau-Levenshtein) edit distance** (for `prefix.size() >= 3`): handles insertions, deletions, substitutions, and adjacent transpositions (e.g., `factrial` -> `factorial`, `reslut` -> `result`) while capping distance against both prefix length and `0.4 * max(lenA, lenB)` to reject unrelated identifiers.
3. **Expected Parameter Type Boost:**
   - In `FunctionArgument` context, when `ctx.expectedType` is known and non-error, each non-`Function` candidate (`Variable` or `Parameter`) is tested with `SemanticType::isArrayParameterCompatible(*ctx.expectedType, *entry->type)`.
   - Compatible candidates (including passing `array [N] T` to `array [] T`) set `matchesExpectedType = true` and receive a `+100` score boost so type-matching symbols rank above mismatched ones.
4. **Deterministic Ordering & Output Formats:**
   - Sorted by `score` descending, then `matchesExpectedType` (`true` first), then `label` ascending.
   - `formatCompletionsTable`: aligned `Label | Kind | Detail` table matching Specification Example 5 (appending `(expected)` on parameter type matches).
   - `formatCompletionsJson`: properly escaped JSON array with `label`, `kind`, `detail`, `score`, and `matchesExpectedType`.

---

## 3. Incomplete Code Resilience & Hover Information

### Incomplete Code Resilience
- Because `detectContext` scans `LexResult::allTokens` directly and `Parser` recovers partial `FuncDecl`/`BlockStmt` spans through EOF, completion works cleanly even when statements lack trailing semicolons (e.g., `res|` inside `sum`), calls lack closing parentheses (e.g., `mix(a, |`), or function bodies lack closing braces.
- In `src/main.cpp`, `--complete` and `--hover` proceed through `SemanticAnalyzer` regardless of lexical or syntactic diagnostics, emitting pure text or JSON payloads to `stdout` and exiting `0`. Cursor arguments `<line>:<col>` are validated strictly as positive ASCII digits without overflow or sign prefixes.

### Scoped Hover Information (`HoverProvider`)
- When `allTokens` is non-empty, `HoverProvider::getHoverAt` verifies the 1-based cursor lies inside a `TokenType::IDENT` token (half-open `[start, end)`) so hovering over comments, literals, keywords, or punctuation returns `found = false`.
- Resolves the exact symbol via `model.findSymbolAt(line, column)`, which matches recorded declaration and usage occurrences with exact character spans. Consequently, shadowed same-named identifiers (e.g., global `x: string`, function-local `x: integer`, block-local `x: boolean`) always display their exact lexical declaration location and type.
- Populates `HoverInfo`: `found`, `name`, `kind`, `type`, `definitionLocation`, `signature` (for functions via `SemanticType::signatureString()`, preserving parameter names such as `(left: integer, right: integer) -> integer`), `isInitialized`, `isUsed`, and `referenceCount`.
- Formats cleanly via `formatHoverText` (terminal display) and `formatHoverJson` (escaped JSON object, `{"found":false}` when no symbol is resolved).

---

## 4. Design Decisions & Limitations

### Key Design Decisions
1. **Decoupled from `TypeChecker`:** Both `CompletionEngine` and `HoverProvider` depend only on `LexResult::allTokens`, `SymbolTable`, and `SemanticModel`, enabling full functionality and standalone unit testing independent of `TypeChecker` implementation progress.
2. **Noise-Controlled Fuzzy Matching:** Restricting fuzzy fallbacks to `prefix.size() >= 2` (and edit distance to `>= 3` with a ratio cap) prevents unrelated identifiers from flooding 1-character completions while preserving typo recovery for longer prefixes.
3. **Pure `stdout` CLI Protocol:** `--complete` and `--hover` emit structured text or JSON to `stdout` without interleaving diagnostic banners, simplifying consumption by IDE extensions and scripts.

### Known Limitations
- **Single-File Offline Analysis:** The engine runs per CLI invocation on one `.bminor` source file without a persistent LSP server, incremental re-parsing, or cross-file imports.
- **No Arbitrary Expression Type Inference Inside Arguments:** In `FunctionArgument` context, `expectedType` boosts direct variables and parameters matching the callee parameter type; compound argument expressions (e.g., `foo(a + |)`) still rank against the callee parameter type rather than inferring the enclosing binary operator's operand type.
- **Severely Malformed Declarations:** If a function header is too malformed for `Parser` to emit a `FuncDecl`, local parameter/variable scopes inside that broken header cannot be constructed in `SymbolTable`, limiting completion fallback to `Global Scope`.
- **Single-Line Word Prefix Only:** ASCII identifiers and keywords are always single-line tokens in B-Minor, so prefix extraction ignores multi-line tokens.
