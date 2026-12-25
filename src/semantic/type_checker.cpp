#include "semantic/type_checker.hpp"

#include <limits>
#include <vector>

namespace bminor {

namespace {

std::string assignmentMismatch(const SemanticType& expected, const SemanticType& actual) {
    return "cannot assign '" + actual.toString() + "' to '" + expected.toString() + "'";
}

bool isIncompleteType(const SemanticType* type) {
    while (type && type->isArray()) {
        type = type->elementType.get();
    }
    return !type || type->isError();
}

// A missing list entry (e.g. a trailing comma) already has a parser diagnostic.
template <typename Node>
bool hasMissingEntry(const std::vector<std::unique_ptr<Node>>& entries) {
    for (const auto& entry : entries) {
        const ASTNode* node = entry.get();
        if (const auto* init = dynamic_cast<const ExprInitializer*>(node)) {
            node = init->expression.get();
        }
        if (!node || dynamic_cast<const ErrorExpr*>(node)) {
            return true;
        }
    }
    return false;
}

bool isGlobalConstant(const ExprNode* expr, const SemanticModel& model) {
    // Fold each integer subtree once, including arithmetic inside boolean comparisons.
    const auto type = model.getNodeType(expr);
    if (type && type->kind == SemanticTypeKind::Integer) {
        return evaluateConstantIntExpr(expr).has_value();
    }
    if (const auto* unary = dynamic_cast<const UnaryExpr*>(expr)) {
        return isGlobalConstant(unary->operand.get(), model);
    }
    if (const auto* binary = dynamic_cast<const BinaryExpr*>(expr)) {
        return isGlobalConstant(binary->left.get(), model) &&
               isGlobalConstant(binary->right.get(), model);
    }
    return isConstantExpr(expr);
}

} // namespace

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

void TypeChecker::checkDeclaredType(const TypeNode* type, TypeUse use) {
    const auto previous = typeUse_;
    typeUse_ = use;
    visitIfPresent(type);
    typeUse_ = previous;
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
    if (isIncompleteType(type.get())) {
        type = SemanticType::makeError();
    }
    model_->setNodeType(&node, type);
    node.setTypeAnnotation(type->toString());
}

void TypeChecker::reportError(const ASTNode& node, const std::string& errorClass,
                              const std::string& message) {
    model_->addSemanticError(node.location, node.spanLength, errorClass, message);
}

void TypeChecker::reportExprError(const ExprNode& node, const std::string& errorClass,
                                  const std::string& message) {
    reportError(node, errorClass, message);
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
    if (!node.size) {
        if (typeUse_ == TypeUse::Variable) {
            reportError(node, "Missing array size",
                        "array variables require a size for each dimension");
        }
    } else {
        const auto type = checkExpr(node.size.get());
        if (typeUse_ == TypeUse::Parameter) {
            reportError(*node.size, "Sized array parameter",
                        "array parameters must use empty brackets");
        } else if (!type->isError()) {
            const auto size = evaluateConstantIntExpr(node.size.get());
            if (type->kind != SemanticTypeKind::Integer || !size || *size <= 0 ||
                static_cast<unsigned long long>(*size) > std::numeric_limits<std::size_t>::max()) {
                reportError(*node.size, "Invalid array size",
                            "array size must be a positive constant integer");
            }
        }
    }
    visitIfPresent(node.elementType.get());
}

void TypeChecker::visit(const ExprInitializer& node) {
    const auto value = checkExpr(node.expression.get());
    if (value->isError() || !initializerType_ || initializerType_->isError()) {
        return;
    }

    if (initializerType_->isArray()) {
        reportError(*node.expression, "Type mismatch in assignment",
                    "expected a brace-enclosed initializer for '" +
                    initializerType_->toString() + "'");
    } else if (!initializerType_->equals(*value)) {
        reportError(*node.expression, "Type mismatch in assignment",
                    assignmentMismatch(*initializerType_, *value));
    } else if (globalInitializer_ && !isGlobalConstant(node.expression.get(), *model_)) {
        reportError(*node.expression, "Non-constant global initializer",
                    "global initializer must be evaluable at compile time");
    }
}

void TypeChecker::visit(const ArrayInitializer& node) {
    const auto array = initializerType_;
    if (array && !array->isError()) {
        if (!array->isArray()) {
            reportError(node, "Type mismatch in assignment",
                        "cannot initialize '" + array->toString() + "' with an array initializer");
        } else if (array->arraySize && *array->arraySize != node.elements.size() &&
                   !hasMissingEntry(node.elements)) {
            reportError(node, "Array initializer size mismatch",
                        "expected " + std::to_string(*array->arraySize) + " element(s), got " +
                        std::to_string(node.elements.size()));
        }
    }

    // Check every child even if the shape is wrong, then restore the enclosing dimension.
    initializerType_ = array && array->isArray() ? array->elementType : SemanticType::makeError();
    for (const auto& element : node.elements) {
        visitIfPresent(element.get());
    }
    initializerType_ = array;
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
    const auto target = checkExpr(node.target.get());
    const auto value = checkExpr(node.value.get());
    if (target->isError() || value->isError()) {
        recordType(node, SemanticType::makeError());
    } else if (!isLvalue(*node.target) || !target->isAtomic()) {
        reportError(*node.target, "Invalid assignment target",
                    "assignment requires a variable, parameter or array element of atomic type");
        recordType(node, SemanticType::makeError());
    } else if (!target->equals(*value)) {
        reportError(*node.value, "Type mismatch in assignment",
                    assignmentMismatch(*target, *value));
        recordType(node, SemanticType::makeError());
    } else {
        recordType(node, target);
    }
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
    const auto callee = checkExpr(node.callee.get());
    const auto* id = dynamic_cast<const IdentifierExpr*>(node.callee.get());
    const std::string name = id ? "function '" + id->name + "'" : "function";
    bool valid = callee->isFunction();
    if (!valid && !callee->isError()) {
        reportError(*node.callee, "Call on non-function",
                    "cannot call a value of type '" + callee->toString() + "'");
    } else if (valid && node.arguments.size() != callee->paramTypes.size()) {
        if (!hasMissingEntry(node.arguments)) {
            reportError(node, "Wrong number of arguments",
                        name + " expects " + std::to_string(callee->paramTypes.size()) +
                        " argument(s), got " + std::to_string(node.arguments.size()));
        }
        valid = false;
    }

    // A bad callee or arity must not hide independent errors inside the arguments.
    for (std::size_t i = 0; i < node.arguments.size(); ++i) {
        const auto& arg = node.arguments[i];
        const auto actual = checkExpr(arg.get());
        if (!callee->isFunction() || i >= callee->paramTypes.size()) {
            continue;
        }
        const auto& expected = callee->paramTypes[i];
        if (actual->isError() || isIncompleteType(expected.get())) {
            valid = false;
        } else if (!SemanticType::isArrayParameterCompatible(*expected, *actual)) {
            reportError(*arg, "Type mismatch in function call",
                        "argument " + std::to_string(i + 1) + " of " + name + " expects '" +
                        expected->toString() + "', got '" + actual->toString() + "'");
            valid = false;
        }
    }
    recordType(node, valid ? callee->returnType : SemanticType::makeError());
}

void TypeChecker::visit(const ArrayIndexExpr& node) {
    const auto array = checkExpr(node.array.get());
    const auto index = checkExpr(node.index.get());
    if (array->isError() || index->isError()) {
        recordType(node, SemanticType::makeError());
    } else if (!array->isArray()) {
        reportError(*node.array, "Subscript on non-array",
                    "cannot index a value of type '" + array->toString() + "'");
        recordType(node, SemanticType::makeError());
    } else if (index->kind != SemanticTypeKind::Integer) {
        reportError(*node.index, "Invalid array index type",
                    "array index must be of type 'integer', got '" + index->toString() + "'");
        recordType(node, SemanticType::makeError());
    } else {
        recordType(node, array->elementType);
    }
}

void TypeChecker::visit(const ErrorExpr& node) {
    recordType(node, SemanticType::makeError());
}

void TypeChecker::visit(const ParamNode& node) {
    // Prototype parameters have a declared type but no local symbol.
    const auto* symbol = model_->getSymbol(&node);
    recordType(node, symbol ? symbol->type : buildSemanticTypeFromAst(node.type.get()));
    checkDeclaredType(node.type.get(), TypeUse::Parameter);
}

void TypeChecker::visit(const VarDecl& node) {
    const auto* symbol = model_->getSymbol(&node);
    const auto type = symbol ? symbol->type : buildSemanticTypeFromAst(node.type.get());
    recordType(node, type);
    checkDeclaredType(node.type.get(), TypeUse::Variable);
    if (node.initializer) {
        initializerType_ = model_->getNodeType(&node);
        globalInitializer_ = node.isGlobal;
        node.initializer->accept(*this);
        initializerType_.reset();
        globalInitializer_ = false;
    }
}

void TypeChecker::visit(const FuncDecl& node) {
    const auto* symbol = model_->getSymbol(&node);
    recordType(node, symbol ? symbol->type : SemanticType::makeError());
    checkDeclaredType(node.returnType.get(), TypeUse::Return);
    for (const auto& param : node.params) {
        visitIfPresent(param.get());
    }
    if (node.body) {
        const auto previous = currentReturnType_;
        // Use this definition's return type even if an earlier prototype conflicts.
        currentReturnType_ = buildSemanticTypeFromAst(node.returnType.get());
        node.body->accept(*this);
        currentReturnType_ = previous;
    }
}

void TypeChecker::visit(const BlockStmt& node) {
    for (const auto& stmt : node.statements) {
        visitIfPresent(stmt.get());
    }
}

void TypeChecker::checkCondition(const ExprNode* condition) {
    if (!condition) {
        return; // The middle clause of a for loop is optional.
    }
    const auto type = checkExpr(condition);
    if (!type->isError() && type->kind != SemanticTypeKind::Boolean) {
        reportError(*condition, "Condition must be boolean",
                    "expected 'boolean' condition, got '" + type->toString() + "'");
    }
}

void TypeChecker::visit(const IfStmt& node) {
    checkCondition(node.condition.get());
    visitIfPresent(node.thenBranch.get());
    visitIfPresent(node.elseBranch.get());
}

void TypeChecker::visit(const ForStmt& node) {
    visitIfPresent(node.init.get());
    checkCondition(node.condition.get());
    visitIfPresent(node.update.get());
    visitIfPresent(node.body.get());
}

void TypeChecker::visit(const ReturnStmt& node) {
    if (isIncompleteType(currentReturnType_.get())) {
        visitIfPresent(node.value.get());
        return;
    }
    if (!node.value) {
        if (!currentReturnType_->isVoid()) {
            reportError(node, "Return type mismatch", "non-void function must return a value");
        }
        return;
    }

    const auto value = checkExpr(node.value.get());
    if (value->isError()) {
        return;
    }
    if (currentReturnType_->isVoid()) {
        reportError(*node.value, "Return type mismatch", "void function cannot return a value");
    } else if (!currentReturnType_->equals(*value)) {
        reportError(*node.value, "Return type mismatch",
                    "expected '" + currentReturnType_->toString() + "', got '" +
                    value->toString() + "'");
    }
}

void TypeChecker::visit(const PrintStmt& node) {
    for (const auto& expr : node.expressions) {
        const auto type = checkExpr(expr.get());
        if (!type->isError() && !type->isPrintable()) {
            reportError(*expr, "Invalid print expression type",
                        "cannot print a value of type '" + type->toString() + "'");
        }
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
