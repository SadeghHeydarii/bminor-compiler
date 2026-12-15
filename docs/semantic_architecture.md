# Semantic Analysis Architecture (Phase 2)

This document details the modular Phase 2 architecture for the **B-Minor** Compiler Front-End (`bminor`), explaining how Lexical/Syntactic analysis integrates with the Symbol Table, Two-Pass Name Resolution, strict Type Checking, Diagnostics, and IntelliSense.

---

## 1. End-to-End Phase 2 Pipeline

Driven by [src/main.cpp](../src/main.cpp) and coordinated through `bminor::SemanticAnalyzer` ([semantic_analyzer.hpp](../include/semantic/semantic_analyzer.hpp)), compilation and IDE analysis proceed along the following pipeline:

```text
Source Code (.bminor)
   │
   ▼  Lexer (Manual DFA + errorClass / token length)
LexResult { allTokens, parserTokens, Lexical diagnostics }
   │
   ▼  Parser (LL(1)/LL(2) + ASTNode endLocation / spanLength)
ParseResult { ProgramNode AST, Syntactic diagnostics }
   │
   ▼  SemanticAnalyzer::analyze (Facade)
   ├──► 1. NameResolver::resolve (Pass 1 & Pass 2)
   │       └── Populates SemanticModel::symbolTable, nodeToSymbol, occurrences,
   │           references, is_initialized / is_used, and name/scope diagnostics
   ├──► 2. TypeChecker::check (Member 2 module)
   │       └── Populates SemanticModel::nodeToType, ASTNode::typeAnnotation,
   │           and strict B-Minor type diagnostics
   └──► 3. Diagnostic Aggregation & Source-Order Sort
           └── Merges Lexical + Syntactic + Semantic diagnostics stably by (line, column)
   │
   ▼  Consumers & CLI Front-End
   ├──► Diagnostic Formatter (Text / JSON array via formatDiagnosticsJson)
   ├──► Symbol Table Dumper (--symtab text / --symtab --json)
   ├──► Type-Annotated AST (--check / --semantic)
   ├──► Phase 1 Highlighter (--ansi / --html — preserved intact)
   └──► IntelliSense (CompletionEngine / HoverProvider — Member 3 module)
```

---

## 2. Module Responsibilities & Decoupling (`SemanticModel`)

All Phase 2 components communicate exclusively through `SemanticModel` ([semantic_model.hpp](../include/semantic/semantic_model.hpp)), allowing parallel independent development without tight coupling:

| Component | Module / Owner | Core Responsibility | Consumed Interface |
| :--- | :--- | :--- | :--- |
| **Diagnostics & Positions** | `common/` (Member 1) | 6-field diagnostics, severities (`Error`, `Warning`, `Info`), 1-based `SourceRange` comparison | Shared by all stages |
| **AST Span Tracking** | `ast/` & `parser/` (Member 1) | Populates `endLocation`, `spanLength`, and `mutable typeAnnotation` on every `ASTNode` | `ProgramNode`, subtrees |
| **Semantic Type System** | `semantic_type` (Member 1) | Immutable `SemanticType` singletons/builders, strict equality (`equals`), `isArrayParameterCompatible`, constant integer/expr helpers | `TypeNode` AST |
| **Symbol Table & Scope Tree** | `symbol_table` (Member 1) | Persistent `ScopeNode` tree (`Global`, `Function`, `Block`), 9-field `SymbolEntry`, cursor scope queries (`findScopeAt`, `collectVisibleSymbols`) | `SemanticModel` |
| **Semantic Model Hub** | `semantic_model` (Member 1) | Holds `symbolTable`, `nodeToSymbol_`, `nodeToType_`, `occurrences_`, and semantic `diagnostics` | Producers (`M1`/`M2`), Consumers (`M3`/CLI) |
| **Name Resolver** | `name_resolver` (Member 1) | Two-pass global scan, body/block scoping, duplicate & shadowing diagnostics, init/usage dataflow | Writes `symbolTable`, `nodeToSymbol`, `occurrences` |
| **Type Checker** | `type_checker` (Member 2) | Strict expression/statement type validation, `ErrorType` suppression, `ASTNode::typeAnnotation` | Reads `getSymbol`, writes `setNodeType` |
| **Semantic Facade** | `semantic_analyzer` (Member 1) | Runs `NameResolver` then `TypeChecker`, sorts all diagnostics by source order | Consumed by `main.cpp` & IntelliSense |
| **IntelliSense Engine** | `intellisense/` (Member 3) | Scoped context completion (`--complete`) & scoped symbol hover (`--hover`) | Reads `allTokens`, `symbolTable`, `findSymbolAt` |

### Key Inter-Module Binding Guarantees
- `NameResolver::resolve` binds resolved `SymbolEntry*` handles onto `VarDecl`, `ParamNode`, `FuncDecl`, `IdentifierExpr`, and `CallExpr` nodes in `SemanticModel::nodeToSymbol_`, so `TypeChecker` can inspect `model.getSymbol(&callExpr)` or `model.getSymbol(callExpr.callee.get())` consistently.
- `NameResolver::resolve` records both declarations (`isDeclaration = true`) and reference sites (`isDeclaration = false`) in `SemanticModel::occurrences_` with exact token character lengths for O(N) `findSymbolAt(line, column)` hover queries.

---

## 3. Design Decisions & Implementation Limitations

### Key Design Decisions
1. **Preservation of Phase 1 Contracts:** Phase 1 AST formatting (`--parse`), lexical/syntax text diagnostic formats (`Diagnostic::toString()`), and ANSI/HTML highlighting (`--ansi` / `--html`) remain completely untouched unless `ASTNode::typeAnnotation` is populated by type checking.
2. **Error Recovery Without Aborting:** `NameResolver`, `Parser`, `Lexer`, and `SemanticAnalyzer` never halt at the first error; multiple errors across global declarations, function bodies, and sibling functions are collected in one pass so IntelliSense and CLI users see the complete diagnostic picture.
3. **Immutable `SemanticType` Structural Representation:** Atomic types (`integer`, `boolean`, `char`, `string`), `void`, and `error` use shared flyweight instances; `SemanticType::makeError()` lets downstream passes suppress cascading diagnostics cleanly.
4. **AST Readability via `const` Annotations:** `ASTNode::typeAnnotation`, `endLocation`, and `spanLength` are `mutable` metadata fields updated cleanly without invalidating `ASTVisitor`'s `const` traversal interface.
5. **CLI Mode Separation (`--check` vs `--symtab` vs `--json`):**
   - `--check <file>` writes diagnostics to `stderr`, prints the AST and a diagnostic count summary to `stdout`, and exits with code `1` iff any `DiagnosticSeverity::Error` is present.
   - `--check --json <file>` outputs the machine-readable JSON array from `formatDiagnosticsJson`.
   - `--symtab --json <file>` emits a single valid JSON object combining `symbolTable` (full `ScopeNode` hierarchy and 9-field entries) and `diagnostics`.

### Known Implementation Limitations
- **Single-File Translation Unit:** B-Minor Phase 2 analyzes one `.bminor` source file per invocation; multi-file linking/external module import is outside the current specification.
- **No Inter-Procedural Side-Effect or Pointer Analysis:** Variable initialization (`is_initialized`) is tracked intra-procedurally with control-flow awareness on `if`/`else` branches rather than whole-program alias or global mutation analysis across calls.
- **Panic-Mode AST Gaps:** While `Parser` closes unclosed `BlockStmt` spans at `EOF` so block-local symbols remain queryable on incomplete code, severely malformed declarations before a block header may omit a `FuncDecl` node and restrict visibility to `Global Scope`.
