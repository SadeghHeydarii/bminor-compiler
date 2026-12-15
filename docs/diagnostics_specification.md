# Unified Diagnostic & Error Reporting Specification

This document specifies the structured diagnostic model (`include/common/diagnostic.hpp`, `src/common/diagnostic.cpp`), error classes across all compilation phases, sorting guarantees (`src/semantic/semantic_analyzer.cpp`), and machine-readable JSON schemas (`--check --json`, `--symtab --json`).

---

## 1. Structured Diagnostic Schema

Every lexical, syntactic, and semantic issue is modeled by `bminor::Diagnostic`:

| Field | Type | Description |
| :--- | :--- | :--- |
| `stage` | `DiagnosticStage` | Source compilation phase: `Lexical` (`"Lexer"`), `Syntactic` (`"Parser"`), or `Semantic` (`"Semantic"`). |
| `severity` | `DiagnosticSeverity` | Severity level: `Error` (`"Error"`), `Warning` (`"Warning"`), or `Info` (`"Info"`). |
| `errorClass` | `std::string` | Canonical category label aligned with the Phase 2 diagnostic table (Section 5, p. 9). |
| `message` | `std::string` | Clear, contextual diagnostic explanation naming offending identifiers/types/locations. |
| `location` | `SourceLocation` | `{ filename, line, column }` with 1-based line and column indices. |
| `length` | `std::size_t` | Character length (>= 1) highlighting the exact offending token or identifier span. |

### Ordering & Exit-Code Semantics
- `SemanticAnalyzer::analyze` merges `priorDiagnostics` (Lexical + Syntactic) with `SemanticModel::diagnostics` and performs `std::stable_sort` by `(location.line, location.column)` ascending, breaking ties by `DiagnosticStage` (`Lexical` -> `Syntactic` -> `Semantic`).
- CLI semantic modes (`--check`, `--symtab`) return exit code `1` iff `hasErrorDiagnostics(...)` finds at least one `DiagnosticSeverity::Error`. `Warning` and `Info` diagnostics are reported cleanly without failing the check (`exit 0`).

### Text Formatting
- Lexical/Syntactic `toString()` preserves exact Phase 1 text format:
  - `Lexical error at <file>:<line>:<col>: <message>`
  - `Syntax error at <file>:<line>:<col>: <message>`
- Semantic `toString()` prints:
  - `Semantic <Severity> [<errorClass>] at <file>:<line>:<col> (len=<length>): <message>`
- Unified structured view (`toStructuredString()`):
  - `[<Severity>] [<Phase>: <errorClass>] <file>:<line>:<col> (len=<length>): <message>`

---

## 2. Error Class Catalog Across Phases

| Phase | `errorClass` | Severity | Emitted By | Trigger Condition |
| :--- | :--- | :---: | :--- | :--- |
| `Lexer` | `Unrecognized character` | `Error` | `Lexer` | Stray `&`, `\|`, or invalid symbol outside B-Minor alphabet |
| `Lexer` | `Unterminated string literal` | `Error` | `Lexer` | Unclosed `"..."` reaching newline or `EOF` |
| `Lexer` | `Malformed character literal` | `Error` | `Lexer` | Empty `''`, multi-char `'ab'`, invalid escape, or unclosed `'` |
| `Lexer` | `Unterminated block comment` | `Error` | `Lexer` | Unclosed `/* ...` reaching `EOF` |
| `Lexer` | `Identifier length exceeded` | `Error` | `Lexer` | Identifier > 256 characters (`kMaxIdentifierLength`) |
| `Lexer` | `String length exceeded` | `Error` | `Lexer` | Unescaped string literal > 256 characters (`kMaxStringLength`) |
| `Parser` | `Unexpected token` | `Error` | `Parser` | Grammar expectation mismatch (e.g., missing `;`, invalid decl/expr) |
| `Parser` | `Missing closing delimiter` | `Error` | `Parser` | Missing `)`, `]`, or `}` reported via `expect` / panic recovery |
| `Semantic` | `Undefined symbol` | `Error` | `NameResolver` | Undeclared identifier/function call, out-of-scope block symbol, or premature global/local forward variable reference |
| `Semantic` | `Duplicate declaration` | `Error` | `NameResolver` | Duplicate var/param/function in the same scope, global kind conflict, redefinition, or prototype signature mismatch |
| `Semantic` | `Variable shadows outer declaration` | `Warning` | `NameResolver` | Local variable or parameter declares the same name as a symbol in an enclosing outer scope |
| `Semantic` | `Use before initialization` | `Warning` | `NameResolver` | Reading a local variable (or using `++`/`--` or element read) before definite assignment in control flow |
| `Semantic` | `Unused variable` | `Info` | `NameResolver` | Local or global `SymbolKind::Variable` never read (`!is_used`) before exiting its scope |
| `Semantic` | Type checking classes (`Type mismatch in assignment`, `Type mismatch in function call`, `Wrong number of arguments`, `Return type mismatch`, etc.) | `Error` | `TypeChecker` | Enforced by strict B-Minor `TypeChecker` (Member 2 module) |

---

## 3. Machine-Readable JSON Format & Cascading Error Suppression

### `--check --json <source-file>` Output
`formatDiagnosticsJson()` serializes diagnostics as a JSON array of objects, properly escaping special control characters (`"`, `\`, `\n`, `\r`, `\t`, `< 0x20`):

```json
[
  {
    "phase": "Semantic",
    "errorClass": "Undefined symbol",
    "severity": "Error",
    "message": "undefined symbol 'unknownSym'",
    "file": "tests\\invalid\\semantic_name_errors.bminor",
    "line": 42,
    "column": 37,
    "length": 10
  }
]
```

### `--symtab --json <source-file>` Output
Combines the hierarchical `ScopeNode` tree (`symbolTable`) with sorted `diagnostics` in a single valid JSON document:
- `symbolTable`: recursive `{ id, kind, label, range: { start, end }, symbols: [...], children: [...] }` where every symbol exposes `name`, `kind`, `type`, `definition_loc`, `definition_length`, `is_initialized`, `is_used`, `signature`, `prototype_loc`, and `references`.
- `diagnostics`: exact diagnostic array as defined above.

### Cascading Error Suppression
1. **Unresolved Symbols in `NameResolver`:** When an identifier fails lookup (`nullptr`), `NameResolver` emits one `Undefined symbol` diagnostic without binding a bogus symbol entry, allowing subsequent expressions and statements in the same block or trailing functions to continue resolving normally.
2. **Error Type Propagation (`SemanticType::makeError()`):** Shared across `SemanticModel` and `TypeChecker`; any node carrying `isError()` prevents duplicate downstream type-mismatch errors on parent expressions (such as `x = unknown + 1;`).
