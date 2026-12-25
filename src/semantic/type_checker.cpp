#include "semantic/type_checker.hpp"

namespace bminor {

void TypeChecker::check(const ProgramNode& program, SemanticModel& model) {
    model_ = &model;
    currentReturnType_.reset();
    program.accept(*this);
    model_ = nullptr;
}

void TypeChecker::visitIfPresent(const ASTNode* node) {
    if (node) {
        node->accept(*this);
    }
}

TypeChecker::TypePtr TypeChecker::checkExpr(const ExprNode* expr) {
    if (!expr) {
        return SemanticType::makeError();
    }
    expr->accept(*this);
    // Read this node's own result, even when its visitor checked several children.
    const auto type = model_->getNodeType(expr);
    return type ? type : SemanticType::makeError();
}

void TypeChecker::recordType(const ASTNode& node, TypePtr type) {
    if (!type) {
        type = SemanticType::makeError();
    }
    model_->setNodeType(&node, type);
    node.setTypeAnnotation(type->toString());
}

void TypeChecker::reportExprError(const ExprNode& node, const std::string& errorClass,
                                  const std::string& message) {
    model_->addSemanticError(node.location, node.spanLength, errorClass, message);
    recordType(node, SemanticType::makeError());
}

bool TypeChecker::isLvalue(const ExprNode& expr) const {
    if (const auto* id = dynamic_cast<const IdentifierExpr*>(&expr)) {
        const auto* symbol = model_->getSymbol(id);
        return symbol && (symbol->kind == SymbolKind::Variable ||
                          symbol->kind == SymbolKind::Parameter);
    }
    return dynamic_cast<const ArrayIndexExpr*>(&expr) != nullptr;
}

void TypeChecker::visit(const ProgramNode& node) {
    for (const auto& decl : node.declarations) {
        visitIfPresent(decl.get());
    }
}

void TypeChecker::visit(const AtomicTypeNode&) {}

void TypeChecker::visit(const VoidTypeNode&) {}

void TypeChecker::visit(const ArrayTypeNode& node) {
    // TODO(M2-TYPECHK-07): Validate dimensions for variables and parameters.
    visitIfPresent(node.size.get());
    visitIfPresent(node.elementType.get());
}

void TypeChecker::visit(const ExprInitializer& node) {
    // TODO(M2-TYPECHK-07): Check the declared type and global constancy.
    visitIfPresent(node.expression.get());
}

void TypeChecker::visit(const ArrayInitializer& node) {
    // TODO(M2-TYPECHK-07): Check element types and counts at each dimension.
    for (const auto& element : node.elements) {
        visitIfPresent(element.get());
    }
}

void TypeChecker::visit(const IntLiteralExpr& node) {
    if (node.overflowed) {
        reportExprError(node, "Integer literal overflow",
                        "integer literal exceeds the signed 64-bit range");
        return;
    }
    recordType(node, SemanticType::makeInteger());
}

void TypeChecker::visit(const BoolLiteralExpr& node) {
    recordType(node, SemanticType::makeBoolean());
}

void TypeChecker::visit(const CharLiteralExpr& node) {
    recordType(node, SemanticType::makeChar());
}

void TypeChecker::visit(const StringLiteralExpr& node) {
    recordType(node, SemanticType::makeString());
}

void TypeChecker::visit(const IdentifierExpr& node) {
    // NameResolver already diagnosed unresolved identifiers.
    const auto* symbol = model_->getSymbol(&node);
    recordType(node, symbol ? symbol->type : SemanticType::makeError());
}

void TypeChecker::visit(const AssignExpr& node) {
    // TODO(M2-TYPECHK-04): Validate the target and require an exact type match.
    const auto target = checkExpr(node.target.get());
    const auto value = checkExpr(node.value.get());
    recordType(node, value->isError() ? SemanticType::makeError() : target);
}

void TypeChecker::visit(const BinaryExpr& node) {
    const auto left = checkExpr(node.left.get());
    const auto right = checkExpr(node.right.get());
    if (left->isError() || right->isError()) {
        recordType(node, SemanticType::makeError());
        return;
    }

    const auto& op = node.op;
    const auto mismatch = [&](const std::string& category, const std::string& expected) {
        reportExprError(node, "Type mismatch in " + category + " expression",
                        "operator '" + op + "' requires " + expected + ", got '" +
                        left->toString() + "' and '" + right->toString() + "'");
    };

    const bool arithmetic = op == "+" || op == "-" || op == "*" ||
                            op == "/" || op == "%" || op == "^";
    const bool ordering = op == "<" || op == "<=" || op == ">" || op == ">=";
    if (arithmetic || ordering) {
        if (left->kind != SemanticTypeKind::Integer || right->kind != SemanticTypeKind::Integer) {
            mismatch(arithmetic ? "arithmetic" : "comparison", "two integer operands");
        } else {
            recordType(node, arithmetic ? left : SemanticType::makeBoolean());
        }
    } else if (op == "&&" || op == "||") {
        if (left->kind != SemanticTypeKind::Boolean || right->kind != SemanticTypeKind::Boolean) {
            mismatch("logical", "two boolean operands");
        } else {
            recordType(node, SemanticType::makeBoolean());
        }
    } else if (op == "==" || op == "!=") {
        if (!left->isComparableForEquality() || !left->equals(*right)) {
            mismatch("equality", "two operands of the same atomic type");
        } else {
            recordType(node, SemanticType::makeBoolean());
        }
    } else {
        reportExprError(node, "Invalid binary operator", "unknown binary operator '" + op + "'");
    }
}

void TypeChecker::visit(const UnaryExpr& node) {
    const auto operand = checkExpr(node.operand.get());
    if (operand->isError()) {
        recordType(node, operand);
        return;
    }

    TypePtr expected;
    if (node.op == "-") {
        expected = SemanticType::makeInteger();
    } else if (node.op == "!") {
        expected = SemanticType::makeBoolean();
    } else {
        reportExprError(node, "Invalid unary operator", "unknown unary operator '" + node.op + "'");
        return;
    }

    if (!operand->equals(*expected)) {
        reportExprError(node, "Type mismatch in unary expression",
                        "operator '" + node.op + "' requires '" + expected->toString() +
                        "', got '" + operand->toString() + "'");
        return;
    }
    recordType(node, expected);
}

void TypeChecker::visit(const PostfixExpr& node) {
    const auto operand = checkExpr(node.operand.get());
    if (operand->isError()) {
        recordType(node, operand);
    } else if (node.op != "++" && node.op != "--") {
        reportExprError(node, "Invalid postfix operator",
                        "unknown postfix operator '" + node.op + "'");
    } else if (!isLvalue(*node.operand)) {
        reportExprError(node, "Invalid lvalue",
                        "operator '" + node.op + "' requires an assignable operand");
    } else if (operand->kind != SemanticTypeKind::Integer) {
        reportExprError(node, "Type mismatch in postfix expression",
                        "operator '" + node.op + "' requires 'integer', got '" +
                        operand->toString() + "'");
    } else {
        recordType(node, operand);
    }
}

void TypeChecker::visit(const CallExpr& node) {
    // TODO(M2-TYPECHK-06): Diagnose non-functions, argument counts and incompatible argument types.
    const auto callee = checkExpr(node.callee.get());
    auto result = callee->isFunction() ? callee->returnType : SemanticType::makeError();
    for (const auto& arg : node.arguments) {
        if (checkExpr(arg.get())->isError()) {
            result = SemanticType::makeError();
        }
    }
    recordType(node, result);
}

void TypeChecker::visit(const ArrayIndexExpr& node) {
    // TODO(M2-TYPECHK-05): Diagnose non-arrays and require an integer index.
    const auto array = checkExpr(node.array.get());
    const auto index = checkExpr(node.index.get());
    const bool hasElement = array->isArray() && !index->isError();
    recordType(node, hasElement ? array->elementType : SemanticType::makeError());
}

void TypeChecker::visit(const ErrorExpr& node) {
    recordType(node, SemanticType::makeError());
}

void TypeChecker::visit(const ParamNode& node) {
    // Prototype parameters have a declared type but no local symbol.
    const auto* symbol = model_->getSymbol(&node);
    recordType(node, symbol ? symbol->type : buildSemanticTypeFromAst(node.type.get()));
    visitIfPresent(node.type.get());
}

void TypeChecker::visit(const VarDecl& node) {
    // TODO(M2-TYPECHK-07): Validate array dimensions and initializers in declaration context.
    const auto* symbol = model_->getSymbol(&node);
    recordType(node, symbol ? symbol->type : buildSemanticTypeFromAst(node.type.get()));
    visitIfPresent(node.type.get());
    visitIfPresent(node.initializer.get());
}

void TypeChecker::visit(const FuncDecl& node) {
    // TODO(M2-TYPECHK-08): Track the enclosing return type while checking the body.
    const auto* symbol = model_->getSymbol(&node);
    recordType(node, symbol ? symbol->type : SemanticType::makeError());
    visitIfPresent(node.returnType.get());
    for (const auto& param : node.params) {
        visitIfPresent(param.get());
    }
    visitIfPresent(node.body.get());
}

void TypeChecker::visit(const BlockStmt& node) {
    for (const auto& stmt : node.statements) {
        visitIfPresent(stmt.get());
    }
}

void TypeChecker::visit(const IfStmt& node) {
    // TODO(M2-TYPECHK-08): Require a boolean condition.
    visitIfPresent(node.condition.get());
    visitIfPresent(node.thenBranch.get());
    visitIfPresent(node.elseBranch.get());
}

void TypeChecker::visit(const ForStmt& node) {
    // TODO(M2-TYPECHK-08): Require a boolean condition when present.
    visitIfPresent(node.init.get());
    visitIfPresent(node.condition.get());
    visitIfPresent(node.update.get());
    visitIfPresent(node.body.get());
}

void TypeChecker::visit(const ReturnStmt& node) {
    // TODO(M2-TYPECHK-08): Match the returned value to the enclosing function.
    visitIfPresent(node.value.get());
}

void TypeChecker::visit(const PrintStmt& node) {
    // TODO(M2-TYPECHK-08): Require printable atomic types.
    for (const auto& expr : node.expressions) {
        visitIfPresent(expr.get());
    }
}

void TypeChecker::visit(const VarDeclStmt& node) {
    visitIfPresent(node.decl.get());
}

void TypeChecker::visit(const ExprStmt& node) {
    visitIfPresent(node.expression.get());
}

void TypeChecker::visit(const ErrorStmt&) {}

} // namespace bminor
