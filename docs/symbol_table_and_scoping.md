# Symbol Table, Scope Hierarchy & Name Resolution

> **Owner:** Member 1 (`TODO(M1-DOC-02)`)

## 1. Symbol Entry Schema (9 Required Fields)
<!-- TODO(M1-DOC-02): Document name, kind, type, scope, definition_loc, references, signature, is_initialized, and is_used. -->

## 2. Persistent Hierarchical Scope Tree
<!-- TODO(M1-DOC-02): Explain Global, Function, and Block ScopeNode ranges and why a persistent tree (rather than a transient stack) supports IntelliSense and dumps. -->

## 3. Two-Pass Strategy & Forward References
<!-- TODO(M1-DOC-02): Document Pass 1 global scan, Pass 2 body resolution, prototype-definition signature verification, and disallowing premature variable forward references. -->

## 4. Shadowing, Initialization & Usage Tracking (Limitations)
<!-- TODO(M1-DOC-02): Document Duplicate Declaration vs Shadowing, global vs local initialization rules, and intra-procedural initialization tracking limitations. -->
