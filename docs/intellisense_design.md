# IntelliSense Engine Design (Auto-Completion & Hover)

> **Owner:** Member 3 (`TODO(M3-DOC-01)`)

## 1. Context-Aware Code Completion
<!-- TODO(M3-DOC-01): Document detection of all 4 contexts (statement/expression start, identifier prefix, function call argument list, type-expected position) and comment/string suppression. -->

## 2. Scope-Bounded Querying, Fuzzy Matching & Ranking
<!-- TODO(M3-DOC-01): Document SymbolTable::findScopeAt / collectVisibleSymbols, prefix + fuzzy scoring, and expected parameter type ranking. -->

## 3. Incomplete Code Resilience & Hover Information
<!-- TODO(M3-DOC-01): Document how LexResult::allTokens + partial AST/ScopeTree support unfinished syntax, and how HoverProvider resolves shadowed declarations accurately. -->

## 4. Design Decisions & Limitations
<!-- TODO(M3-DOC-01): Document single-file CLI/library scope, fuzzy heuristics, and edge-case limitations. -->
