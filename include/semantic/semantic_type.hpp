#ifndef BMINOR_SEMANTIC_SEMANTIC_TYPE_HPP
#define BMINOR_SEMANTIC_SEMANTIC_TYPE_HPP

#include "ast/ast.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bminor {

/// Semantic type categories for the strict B-Minor type system (plus Error poison type).
enum class SemanticTypeKind {
    Integer,
    Boolean,
    Char,
    String,
    Void,
    Array,
    Function,
    Error
};

/// Immutable structured representation of a B-Minor type expression.
struct SemanticType {
    SemanticTypeKind kind = SemanticTypeKind::Error;

    /// Element type when kind == Array.
    std::shared_ptr<const SemanticType> elementType;
    /// Fixed array size when declared in a variable (e.g., array [5] integer); nullopt for unsized params (array [] integer).
    std::optional<std::size_t> arraySize;

    /// Return type when kind == Function.
    std::shared_ptr<const SemanticType> returnType;
    /// Parameter types in declaration order when kind == Function.
    std::vector<std::shared_ptr<const SemanticType>> paramTypes;
    /// Parameter names (optional/empty when anonymous, useful for signature & hover formatting).
    std::vector<std::string> paramNames;

    // Factory helpers
    static std::shared_ptr<const SemanticType> makeInteger();
    static std::shared_ptr<const SemanticType> makeBoolean();
    static std::shared_ptr<const SemanticType> makeChar();
    static std::shared_ptr<const SemanticType> makeString();
    static std::shared_ptr<const SemanticType> makeVoid();
    static std::shared_ptr<const SemanticType> makeError();
    static std::shared_ptr<const SemanticType> makeArray(
        std::shared_ptr<const SemanticType> elemType,
        std::optional<std::size_t> size = std::nullopt);
    static std::shared_ptr<const SemanticType> makeFunction(
        std::shared_ptr<const SemanticType> retType,
        std::vector<std::shared_ptr<const SemanticType>> params,
        std::vector<std::string> names = {});

    // Queries
    bool isAtomic() const;
    bool isError() const { return kind == SemanticTypeKind::Error; }
    bool isVoid() const { return kind == SemanticTypeKind::Void; }
    bool isArray() const { return kind == SemanticTypeKind::Array; }
    bool isFunction() const { return kind == SemanticTypeKind::Function; }

    /// Returns true if equality operators (==, !=) may be applied to values of this type (not void/array/function).
    bool isComparableForEquality() const;

    /// Returns true if values of this type can be passed to B-Minor's built-in print statement.
    bool isPrintable() const;

    /// Strict structural type equality without implicit conversions.
    bool equals(const SemanticType& other) const;

    /// Checks whether an argument type is compatible with a parameter type (handles sized array [N] passed to array []).
    static bool isArrayParameterCompatible(const SemanticType& paramType,
                                           const SemanticType& argType);

    /// Returns the human-readable B-Minor type string (e.g., "integer", "array [5] integer", "(integer) -> integer").
    std::string toString() const;

    /// Returns function signature string with parameter names if available.
    std::string signatureString() const;
};

/// Evaluates a constant integer expression (used for fixed array sizes and constant initializers), if constant.
std::optional<long long> evaluateConstantIntExpr(const ExprNode* expr);

/// Returns true if the expression is a compile-time constant expression (allowed in global initializers).
bool isConstantExpr(const ExprNode* expr);

/// Converts a parser TypeNode AST into a structured SemanticType.
std::shared_ptr<const SemanticType> buildSemanticTypeFromAst(const TypeNode* typeNode);

} // namespace bminor

#endif // BMINOR_SEMANTIC_SEMANTIC_TYPE_HPP
