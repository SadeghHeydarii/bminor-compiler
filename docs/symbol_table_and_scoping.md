# Symbol Table, Scope Hierarchy & Name Resolution

This document specifies the design of the B-Minor hierarchical Symbol Table (`include/semantic/symbol_table.hpp`), persistent lexical `ScopeNode` tree (`src/semantic/symbol_table.cpp`), and two-pass `NameResolver` (`src/semantic/name_resolver.cpp`).

---

## 1. Symbol Entry Schema (9 Required Fields + Metadata)

Each declared variable, function, or parameter is represented by a `bminor::SymbolEntry` containing all 9 mandatory Phase 2 fields:

| # | Field | C++ Type | Description |
| :-: | :--- | :--- | :--- |
| 1 | `name` | `std::string` | Declared identifier lexeme. |
| 2 | `kind` | `SymbolKind` | `Variable`, `Function`, or `Parameter`. |
| 3 | `type` | `std::shared_ptr<const SemanticType>` | Resolved structural B-Minor type (atomic, `void`, `array`, `function`, or `error`). |
| 4 | `scope` | `ScopeNode*` | Back-pointer to the owning `ScopeNode` in the persistent scope tree. |
| 5 | `definition_loc` | `SourceLocation` | `filename`, 1-based `line`, and 1-based `column` of the identifier definition site (promoted from prototype to body definition when defined). |
| 6 | `references` | `std::vector<SourceLocation>` | Ordered list of non-declaration reference positions (variable reads/writes and function call sites). |
| 7 | `signature` | `std::optional<FunctionSignature>` | For functions: `returnType`, ordered `paramTypes`, and `paramNames`, supporting structural signature comparison via `matches()`. |
| 8 | `is_initialized` | `bool` | Whether the symbol is definitely initialized before the current program point. |
| 9 | `is_used` | `bool` | Whether the symbol is ever read/called/evaluated in an expression within scope. |

Additional tracked metadata:
- `definition_length` (`std::size_t`): Character length of the declared identifier for accurate diagnostic spans and `Hover` bounds.
- `isGlobal` (`bool`): Distinguishes file-scope declarations from locals/parameters.
- `hasDefinitionBody` (`bool`) and `prototype_loc` (`std::optional<SourceLocation>`): Links forward prototypes to full function definitions cleanly during Pass 1 and `SymbolTable::dump()`.

---

## 2. Persistent Hierarchical Scope Tree (`ScopeNode`)

Rather than discarding hash tables on a transient stack when leaving blocks, `SymbolTable` constructs a persistent tree of `ScopeNode` objects connected by `parent` and `children` pointers:

- **`Global Scope` (`ScopeKind::Global`, id `0`):** Root scope spanning `[1:1, program.endLocation]`. Holds global variables, function prototypes, and function definitions.
- **`Function Scope [<name>]` (`ScopeKind::Function`):** Child of `Global Scope` spanning `[funcDecl.location, max(funcDecl.endLocation, funcDecl.body->endLocation)]`. In accordance with B-Minor specification (`Compiler-CH07` & Listing 2), both function parameters (`ParamNode`) and top-level local variables of the function's outer `{ ... }` block share this scope. As a result, declaring a top-level local variable with the same name as a parameter is rejected as a `Duplicate declaration` error.
- **`Block Scope [...]` (`ScopeKind::Block`):** Nested child scope created for:
  - `Block Scope [if-true branch]` (braced `thenBranch` or single-statement `VarDeclStmt`)
  - `Block Scope [if-else branch]` (braced `elseBranch` or single-statement `VarDeclStmt`)
  - `Block Scope [for body]` (braced `for` loop body or single-statement `VarDeclStmt`)
  - `Block Scope [block]` (standalone nested `{ ... }` compound statement)

### Why a Persistent Tree?
1. **Inspection (`--symtab` / `dump()`):** Renders the full nested scope hierarchy, declaration coordinates, prototype links, `[init=..., used=...]`, and reference lists after compilation finishes.
2. **Cursor-Driven Queries (`findScopeAt`, `collectVisibleSymbols`):** Downstream tools (`CompletionEngine`, `HoverProvider`) map any `(line, column)` cursor into the deepest enclosing `ScopeNode` whose `[startLocation, endLocation]` contains the cursor. `collectVisibleSymbols(scope, &cursor)` hides local variables declared on lines/columns *after* `cursor` without suppressing outer shadowed declarations of the same name.

---

## 3. Two-Pass Strategy & Forward References

`NameResolver::resolve` executes two deterministic passes over `ProgramNode::declarations`:

### Pass 1: Global Declaration Scan (`scanGlobalDeclarations`)
1. Registers every top-level `VarDecl` in `Global Scope`:
   - Duplicate names in `Global Scope` emit `Duplicate declaration` (`Error`) without overwriting the first entry.
   - Following B-Minor globals semantics (`Compiler-CH06`), globals are initialized (`is_initialized = true`) at startup via explicit constant initializer or default zero-initialization.
2. Registers every `FuncDecl` (prototype or body definition) in `Global Scope`:
   - If the name is new, creates a `Function` symbol entry storing `FunctionSignature` and setting `prototype_loc` if `body == nullptr` or `hasDefinitionBody = true` if defined.
   - If an earlier prototype exists: verifies `existing->signature->matches(sig)`. Compatible signatures promote the prototype entry to the full definition (`hasDefinitionBody = true`, updating `definition_loc` to the body header while retaining `prototype_loc`), or allow matching repeated prototypes; incompatible signatures or duplicate body definitions emit `Duplicate declaration` (`Error`).

### Pass 2: Global Initializers & Function Bodies (`resolveProgramBodies`)
1. **Linear Global Initializer Order:** Global `VarDecl` type bounds and initializers are resolved strictly in source declaration order using `readyGlobalVars_`. Referencing a global variable declared at or after the initializer (`a: integer = b; b: integer = 5;` or `a: integer = a + 1;`) emits `Undefined symbol` (`Error`), preventing invalid forward variable references while still allowing Pass 1 functions to be resolved.
2. **Function Bodies & Forward Calls:** Enters `Function Scope [<name>]` for each defined function and resolves body statements sequentially. Calls (`foo(x)`) and identifier uses look up from the innermost active `ScopeNode` outward to `Global Scope`, so functions declared/prototyped anywhere at global level resolve cleanly in Pass 2.
3. **Local Self-Reference Prevention:** For local `VarDecl` (`x: integer = expr;`), `expr` and array bound expressions are resolved *before* `x` is bound into the current scope. Thus `x: integer = x;` either emits `Undefined symbol` or binds RHS `x` to an outer declaration, never to the unconstructed local `x`.

---

## 4. Shadowing, Initialization & Usage Tracking (Limitations)

### Duplicate Declaration vs Shadowing
- **Same Scope (`lookupCurrent` hit):** Emits `Duplicate declaration` (`Severity::Error`).
- **Enclosing Outer Scope (`lookupOuter` hit):** Allowed by C-like B-Minor lexical scoping, emits `Variable shadows outer declaration` (`Severity::Warning`), and binds references inside the inner scope to the inner `SymbolEntry*`.

### Read vs Write, `++`/`--`, and Branch Dataflow
- **Reads (`IdentifierExpr` in expressions, `CallExpr` callee, array indices, `print`, `return`, conditions, RHS of `=`, and postfix `x++`/`x--`):** Mark `is_used = true` and emit `Use before initialization` (`Severity::Warning`) if `kind == Variable && !is_initialized`.
- **Assignment Targets (`AssignExpr::target`):**
  - RHS `AssignExpr::value` is resolved *before* LHS `AssignExpr::target`, so `x = x + 1;` warns on the uninitialized RHS read of `x`.
  - Assigning `x = expr;` marks `x->is_initialized = true` *without* marking `is_used = true` and without firing a read-before-init warning; if `x` is never read later, scope exit emits `Unused variable` (`Info`).
  - Element writes `arr[i] = expr;` evaluate indices (`i`) as reads and mark base array `arr` initialized (`is_initialized = true`) so loop/element initialization of local arrays works without spurious warnings, while standalone uninitialized array reads (`print arr[0];`) still warn.
- **Conditional `IfStmt` Dataflow:**
  - Snapshots pre-`if` `is_initialized` states for visible variables before `thenBranch`.
  - Restores pre-`if` state before `elseBranch` (preventing assignments inside `then` from hiding uninitialized reads inside `else`).
  - After a two-branch `if-else`, a variable remains initialized iff it was already initialized before the `if` OR assigned in *both* `then` and `else`; after a single-branch `if`, pre-`if` initialization states are preserved.
- **Scope Exit (`Unused variable`):** Upon leaving any `Block`, `Function`, or `Global Scope`, entries with `kind == SymbolKind::Variable && !is_used` emit `Unused variable` (`Severity::Info`). Parameters intentionally do not emit unused infos.

### Implementation Limitations
- **For-Loop Execution Approximation:** Because a `for` loop body is visited sequentially without fixed-point iteration or 0-trip rollback (allowing idioms like `for (i = 0; i < n; i++) arr[i] = i;` without false warnings on later `arr` reads), complex backward-edge loop-carried defects inside dead loops may not trigger an extra warning.
- **No Dead-Branch Reachability Pruning:** `if (false) { ... }` or `return; x = 1;` still analyzes all AST subtrees to guarantee full symbol binding and diagnostic recovery across all code regions.
