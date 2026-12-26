#ifndef BMINOR_SEMANTIC_TYPE_CHECKER_HPP
#define BMINOR_SEMANTIC_TYPE_CHECKER_HPP

#include "ast/ast.hpp"
#include "semantic/semantic_model.hpp"
#include "semantic/semantic_type.hpp"

#include <memory>
#include <string>

namespace bminor {

/// Strict B-Minor type checker implementing ASTVisitor over a resolved SemanticModel.
/// Populates SemanticModel::nodeToType and ASTNode::typeAnnotation without implicit conversions.
class TypeChecker final : public ASTVisitor {
public:
    /// Type-checks the entire program AST, accumulating type diagnostics without aborting on errors.
    void check(const ProgramNode& program, SemanticModel& model);

    // ASTVisitor interface
    void visit(const ProgramNode& node) override;
    void visit(const AtomicTypeNode& node) override;
    void visit(const VoidTypeNode& node) override;
    void visit(const ArrayTypeNode& node) override;
    void visit(const ExprInitializer& node) override;
    void visit(const ArrayInitializer& node) override;
    void visit(const IntLiteralExpr& node) override;
    void visit(const BoolLiteralExpr& node) override;
    void visit(const CharLiteralExpr& node) override;
    void visit(const StringLiteralExpr& node) override;
    void visit(const IdentifierExpr& node) override;
    void visit(const AssignExpr& node) override;
    void visit(const BinaryExpr& node) override;
    void visit(const UnaryExpr& node) override;
    void visit(const PostfixExpr& node) override;
    void visit(const CallExpr& node) override;
    void visit(const ArrayIndexExpr& node) override;
    void visit(const ErrorExpr& node) override;
    void visit(const ParamNode& node) override;
    void visit(const VarDecl& node) override;
    void visit(const FuncDecl& node) override;
    void visit(const BlockStmt& node) override;
    void visit(const IfStmt& node) override;
    void visit(const ForStmt& node) override;
    void visit(const ReturnStmt& node) override;
    void visit(const PrintStmt& node) override;
    void visit(const VarDeclStmt& node) override;
    void visit(const ExprStmt& node) override;
    void visit(const ErrorStmt& node) override;

private:
    using TypePtr = std::shared_ptr<const SemanticType>;
    enum class TypeUse { Variable, Parameter, Return };

    SemanticModel* model_ = nullptr;
    TypePtr currentReturnType_;
    TypeUse typeUse_ = TypeUse::Return;
    TypePtr initializerType_;
    bool globalInitializer_ = false;

    void visitIfPresent(const ASTNode* node);
    void checkDeclaredType(const TypeNode* type, TypeUse use);
    void checkCondition(const ExprNode* condition);
    TypePtr checkExpr(const ExprNode* expr);
    void recordType(const ASTNode& node, TypePtr type);
    void reportError(const ASTNode& node, const std::string& errorClass,
                     const std::string& message);
    void reportExprError(const ExprNode& node, const std::string& errorClass,
                         const std::string& message);
    bool isLvalue(const ExprNode& expr) const;
};

} // namespace bminor

#endif // BMINOR_SEMANTIC_TYPE_CHECKER_HPP
