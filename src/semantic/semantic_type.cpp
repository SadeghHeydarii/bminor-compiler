#include "semantic/semantic_type.hpp"

namespace bminor {

// TODO(M1-TYPE-01): Implement singleton/shared SemanticType factory methods for Integer, Boolean, Char, String, Void, Error, Array, and Function.

std::shared_ptr<const SemanticType> SemanticType::makeInteger() {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Integer;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeBoolean() {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Boolean;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeChar() {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Char;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeString() {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::String;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeVoid() {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Void;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeError() {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Error;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeArray(
    std::shared_ptr<const SemanticType> elemType,
    std::optional<std::size_t> size) {
    // TODO(M1-TYPE-01): Construct structured Array SemanticType with elementType and optional size.
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Array;
    t->elementType = std::move(elemType);
    t->arraySize = size;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeFunction(
    std::shared_ptr<const SemanticType> retType,
    std::vector<std::shared_ptr<const SemanticType>> params,
    std::vector<std::string> names) {
    // TODO(M1-TYPE-01): Construct structured Function SemanticType with returnType, paramTypes, and paramNames.
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Function;
    t->returnType = std::move(retType);
    t->paramTypes = std::move(params);
    t->paramNames = std::move(names);
    return t;
}

bool SemanticType::isAtomic() const {
    return kind == SemanticTypeKind::Integer ||
           kind == SemanticTypeKind::Boolean ||
           kind == SemanticTypeKind::Char ||
           kind == SemanticTypeKind::String;
}

bool SemanticType::isComparableForEquality() const {
    // TODO(M1-TYPE-02): Verify B-Minor rule: == and != apply to matching types except void, array, and function.
    return isAtomic();
}

bool SemanticType::isPrintable() const {
    // TODO(M1-TYPE-02): Verify printable atomic types for B-Minor print statements.
    return isAtomic();
}

bool SemanticType::equals(const SemanticType& other) const {
    // TODO(M1-TYPE-02): Implement recursive strict structural equality for atomic, array, and function types.
    return kind == other.kind;
}

bool SemanticType::isArrayParameterCompatible(const SemanticType& paramType,
                                              const SemanticType& argType) {
    // TODO(M1-TYPE-02): Implement recursive compatibility allowing sized arrays (array [N] T) for unsized array params (array [] T).
    return paramType.equals(argType);
}

std::string SemanticType::toString() const {
    // TODO(M1-TYPE-02): Format full B-Minor type string including arrays (array [N] T / array [] T) and functions.
    switch (kind) {
        case SemanticTypeKind::Integer:  return "integer";
        case SemanticTypeKind::Boolean:  return "boolean";
        case SemanticTypeKind::Char:     return "char";
        case SemanticTypeKind::String:   return "string";
        case SemanticTypeKind::Void:     return "void";
        case SemanticTypeKind::Array:    return "array";
        case SemanticTypeKind::Function: return "function";
        case SemanticTypeKind::Error:    return "<error>";
    }
    return "<unknown>";
}

std::string SemanticType::signatureString() const {
    // TODO(M1-TYPE-02): Format "(param1: type1, ...) -> retType" for hover and symbol dumps.
    return toString();
}

std::optional<long long> evaluateConstantIntExpr(const ExprNode* expr) {
    // TODO(M1-TYPE-03): Evaluate compile-time constant integer expressions (IntLiteral, unary -, constant binary ops).
    (void)expr;
    return std::nullopt;
}

bool isConstantExpr(const ExprNode* expr) {
    // TODO(M1-TYPE-03): Check whether an expression is compile-time constant (for global variable initializers).
    (void)expr;
    return false;
}

std::shared_ptr<const SemanticType> buildSemanticTypeFromAst(const TypeNode* typeNode) {
    // TODO(M1-TYPE-03): Convert AtomicTypeNode, VoidTypeNode, and nested ArrayTypeNode ASTs into SemanticType.
    (void)typeNode;
    return SemanticType::makeError();
}

} // namespace bminor
