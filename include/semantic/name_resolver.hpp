#ifndef BMINOR_SEMANTIC_NAME_RESOLVER_HPP
#define BMINOR_SEMANTIC_NAME_RESOLVER_HPP

#include "ast/ast.hpp"
#include "semantic/semantic_model.hpp"

#include <string>

namespace bminor {

/// Two-pass lexical scope resolver and symbol table builder (Pass 1: global scan, Pass 2: body resolution).
class NameResolver {
public:
    /// Populates model.symbolTable, resolved AST symbol bindings, references, and name/scope diagnostics.
    void resolve(const ProgramNode& program,
                 SemanticModel& model,
                 const std::string& filename = "<input>");
};

} // namespace bminor

#endif // BMINOR_SEMANTIC_NAME_RESOLVER_HPP
