#include "semantic/type_checker.hpp"

namespace bminor {

void TypeChecker::check(const ProgramNode& program, SemanticModel& model) {
    model_ = &model;
    lastExprType_ = SemanticType::makeError();
    currentReturnType_.reset();
    program.accept(*this);
    model_ = nullptr;
}

std::shared_ptr<const SemanticType> TypeChecker::checkExpr(const ExprNode* expr) {
    if (expr == nullptr) {
        return SemanticType::makeError();
    }
    expr->accept(*this);
    return lastExprType_ ? lastExprType_ : SemanticType::makeError();
}

std::shared_ptr<const SemanticType> TypeChecker::recordExprType(
    const ExprNode& node,
    std::shared_ptr<const SemanticType> type) {
    // TODO(M2-TYPECHK-09): Store computed type in model_->setNodeType and populate node.setTypeAnnotation(...).
    if (model_ != nullptr && type != nullptr) {
        model_->setNodeType(&node, type);
        node.setTypeAnnotation(type->toString());
    }
    lastExprType_ = type;
    return type;
}

void TypeChecker::visit(const ProgramNode& node) {
    // TODO(M2-TYPECHK-09): Traverse all top-level declarations, continuing cleanly even if earlier decls fail.
    (void)node;
}

void TypeChecker::visit(const AtomicTypeNode& node) {
    (void)node;
}

void TypeChecker::visit(const VoidTypeNode& node) {
    (void)node;
}

void TypeChecker::visit(const ArrayTypeNode& node) {
    // TODO(M2-TYPECHK-07): Validate array size expression type (integer constant) when present.
    (void)node;
}

void TypeChecker::visit(const ExprInitializer& node) {
    // TODO(M2-TYPECHK-07): Type-check expression initializer.
    (void)node;
}

void TypeChecker::visit(const ArrayInitializer& node) {
    // TODO(M2-TYPECHK-07): Recursively validate array initializer elements and nested dimensions.
    (void)node;
}

void TypeChecker::visit(const IntLiteralExpr& node) {
    // TODO(M2-TYPECHK-01): Check node.overflowed (report error if 64-bit overflow) and record Integer type.
    (void)node;
}

void TypeChecker::visit(const BoolLiteralExpr& node) {
    // TODO(M2-TYPECHK-01): Record Boolean type.
    (void)node;
}

void TypeChecker::visit(const CharLiteralExpr& node) {
    // TODO(M2-TYPECHK-01): Record Char type.
    (void)node;
}

void TypeChecker::visit(const StringLiteralExpr& node) {
    // TODO(M2-TYPECHK-01): Record String type.
    (void)node;
}

void TypeChecker::visit(const IdentifierExpr& node) {
    // TODO(M2-TYPECHK-02): Lookup SymbolEntry via model_->getSymbol(&node) and record its declared SemanticType (or Error).
    (void)node;
}

void TypeChecker::visit(const AssignExpr& node) {
    // TODO(M2-TYPECHK-04): Verify target is assignable lvalue (not function/void/array) and rhs matches lhs strictly.
    (void)node;
}

void TypeChecker::visit(const BinaryExpr& node) {
    // TODO(M2-TYPECHK-03): Enforce strict B-Minor rules: arithmetic (+,-,*,/,%,^) -> integer;
    // logical (&&,||) -> boolean; ordering (<,<=,>,>=) -> integer only; equality (==,!=) -> same non-void/array/function type.
    (void)node;
}

void TypeChecker::visit(const UnaryExpr& node) {
    // TODO(M2-TYPECHK-02): Enforce '-' on integer -> integer and '!' on boolean -> boolean (suppress ErrorType cascades).
    (void)node;
}

void TypeChecker::visit(const PostfixExpr& node) {
    // TODO(M2-TYPECHK-02): Enforce '++'/'--' on assignable integer lvalue -> integer.
    (void)node;
}

void TypeChecker::visit(const CallExpr& node) {
    // TODO(M2-TYPECHK-06): Verify callee resolves to a Function symbol, check argument count (Wrong number of arguments),
    // check each argument type (Type mismatch in function call, allowing array [N] T -> array [] T), and return returnType.
    (void)node;
}

void TypeChecker::visit(const ArrayIndexExpr& node) {
    // TODO(M2-TYPECHK-05): Verify base expression has Array type, index has Integer type, and return elementType.
    (void)node;
}

void TypeChecker::visit(const ErrorExpr& node) {
    // TODO(M2-TYPECHK-01): Record Error type without emitting duplicate diagnostics.
    (void)node;
}

void TypeChecker::visit(const ParamNode& node) {
    // TODO(M2-TYPECHK-07): Ensure array parameters omit size (array [] T) and annotate parameter type.
    (void)node;
}

void TypeChecker::visit(const VarDecl& node) {
    // TODO(M2-TYPECHK-07): Validate array size presence/constancy for variable declarations, global constant initializers,
    // ExprInitializer/ArrayInitializer exact type & element-count matching, and annotate VarDecl.
    (void)node;
}

void TypeChecker::visit(const FuncDecl& node) {
    // TODO(M2-TYPECHK-08): Validate parameters, track currentReturnType_, check body statements, and annotate FuncDecl.
    (void)node;
}

void TypeChecker::visit(const BlockStmt& node) {
    // TODO(M2-TYPECHK-08): Visit every statement in the block, preserving recovery on errors.
    (void)node;
}

void TypeChecker::visit(const IfStmt& node) {
    // TODO(M2-TYPECHK-08): Verify condition is Boolean and visit thenBranch / optional elseBranch.
    (void)node;
}

void TypeChecker::visit(const ForStmt& node) {
    // TODO(M2-TYPECHK-08): Check init, verify optional condition is Boolean, check update, and visit body.
    (void)node;
}

void TypeChecker::visit(const ReturnStmt& node) {
    // TODO(M2-TYPECHK-08): Verify return expression (or emptiness for void) matches currentReturnType_.
    (void)node;
}

void TypeChecker::visit(const PrintStmt& node) {
    // TODO(M2-TYPECHK-08): Verify each printed expression has a printable atomic type (not void, array, or function).
    (void)node;
}

void TypeChecker::visit(const VarDeclStmt& node) {
    // TODO(M2-TYPECHK-08): Forward to node.decl->accept(*this).
    (void)node;
}

void TypeChecker::visit(const ExprStmt& node) {
    // TODO(M2-TYPECHK-08): Type-check node.expression.
    (void)node;
}

void TypeChecker::visit(const ErrorStmt& node) {
    // TODO(M2-TYPECHK-01): Recover cleanly without emitting duplicate diagnostics.
    (void)node;
}

} // namespace bminor
