# B-Minor type checking

`SemanticAnalyzer` runs `NameResolver` before `TypeChecker`. A name gets the
type of its resolved declaration, including when a local shadows a global.
There are no implicit conversions. For example, a character cannot substitute
for an integer, and `if (1)` is an error.

## Expression rules

The four atomic types are `integer`, `boolean`, `char` and `string`.

| Expression | Requirement | Result |
| --- | --- | --- |
| Integer literal | Magnitude fits the signed 64-bit parser representation | `integer` |
| `true`, `false` | Boolean literal | `boolean` |
| `'a'`, `"abc"` | Character or string literal | `char` or `string` respectively |
| `-x`, `!b` | Integer for negation, boolean for logical complement | Same as operand |
| `x++`, `x--` | Writable integer | `integer` |
| `+`, `-`, `*`, `/`, `%`, `^` | Two integers | `integer` |
| `&&`, `\|\|` | Two booleans | `boolean` |
| `<`, `<=`, `>`, `>=` | Two integers only | `boolean` |
| `==`, `!=` | Two values of the same atomic type | `boolean` |
| `x = e` | Writable atomic target and exactly matching value type | Target type |
| `a[i]` | Array base and integer index | Element type, possibly another array |
| `f(args)` | Function with matching arity and compatible arguments in order | Declared return type, possibly `void` |

Writable targets are variables, parameters and indexed elements of atomic
type. Whole arrays, functions and temporary scalar results cannot be assigned
or incremented. Parentheses preserve the underlying expression.

## Declarations, arrays and calls

- Every dimension of an array variable needs a positive constant integer
  size representable by `std::size_t`. Each dimension of an array parameter
  uses empty brackets.
- A scalar initializer must have the declared type. Array initializers require
  braces at each dimension and exactly the declared number of elements.
  For example, `array [2] array [2] integer` accepts `{{1, 2}, {3, 4}}`.
- A global initializer must be constant at every leaf. Literals and well-typed
  unary and binary operations on constants qualify. Names, calls, indexing,
  assignments and updates require runtime evaluation. Local initializers may
  use runtime values.
- `evaluateConstantIntExpr` checks integer arithmetic in sizes and global
  initializers, including subexpressions inside comparisons. Overflow, division
  or remainder by zero and negative exponents prevent constant evaluation.
  Both sides of a logical operation must be constant.
- `SemanticType::equals` compares types structurally. For calls,
  `isArrayParameterCompatible` accepts sized or unsized arguments at an
  unsized parameter dimension and compares the remaining dimensions
  recursively. An `array [2] array [3] integer` matches an
  `array [] array [] integer` parameter. Its first row matches `array [] integer`.
  A different rank or element type fails.
- Each supplied argument is checked even after an arity error. Type diagnostics
  identify the one-based argument position and the expected and actual types.

## Statements

| Statement | Rule | Diagnostic class |
| --- | --- | --- |
| `return` | A `void` function permits only a bare return. All other returns need a value of exactly the declared type. | `Return type mismatch` |
| `if`, `for` | Conditions must be boolean. All three loop clauses are optional. Initializer and update expressions follow the normal expression rules. | `Condition must be boolean` |
| `print` | Each argument must be atomic. Arrays, functions and `void` results are rejected individually. | `Invalid print expression type` |

The checker uses the definition's own return type while visiting its body.
It visits both branches and all loop clauses regardless of reachability.
It checks each written return without proving that every path returns.
Index checking covers types only. Bounds at runtime are outside this pass.
The parser reads the magnitude before unary minus, so a literal magnitude
above `9223372036854775807` is already flagged as overflow.

## Annotations and recovery

The visitor records a shared immutable `SemanticType` in `SemanticModel` and
the same type's display string in `ASTNode::typeAnnotation` for declarations,
parameters and expressions. This lets later tools query structural types and
lets `dumpAst` show the inferred type without parsing the display string.

Unresolved names, parser error expressions and failed type checks propagate
`<error>`. For example, `x = missing + 1` with a declared integer `x` produces
one undefined-symbol error. The addition and assignment get `<error>` without
secondary mismatches. Sibling expressions and later functions still run.
Diagnostics use the offending node's source position and span. The analyzer
merges them with earlier diagnostics in source order.

## Running the checks

From the repository root, run `make clean && make -j4 all && make -j4 test`.
The type suite reads both fixtures below.

```sh
./build/bminor --check tests/valid/valid_types.bminor
./build/bminor --check --json tests/invalid/type_errors.bminor
```

The first command prints a typed AST with zero diagnostics. The second writes
20 semantic errors as JSON and exits with status 1. Use `--parse` for the
syntax-only tree or `--symtab --json` for scopes and diagnostics together.
