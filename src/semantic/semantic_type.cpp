#include "semantic/semantic_type.hpp"

#include <limits>
#include <sstream>

namespace bminor {

namespace {

bool safeAddLL(long long a, long long b, long long& out) {
    if ((b > 0 && a > std::numeric_limits<long long>::max() - b) ||
        (b < 0 && a < std::numeric_limits<long long>::min() - b)) {
        return false;
    }
    out = a + b;
    return true;
}

bool safeSubLL(long long a, long long b, long long& out) {
    if ((b < 0 && a > std::numeric_limits<long long>::max() + b) ||
        (b > 0 && a < std::numeric_limits<long long>::min() + b)) {
        return false;
    }
    out = a - b;
    return true;
}

bool safeMulLL(long long a, long long b, long long& out) {
    if (a == 0 || b == 0) {
        out = 0;
        return true;
    }
    if (a == -1 && b == std::numeric_limits<long long>::min()) {
        return false;
    }
    if (b == -1 && a == std::numeric_limits<long long>::min()) {
        return false;
    }
    if (a > 0) {
        if (b > 0) {
            if (a > std::numeric_limits<long long>::max() / b) return false;
        } else {
            if (b < std::numeric_limits<long long>::min() / a) return false;
        }
    } else {
        if (b > 0) {
            if (a < std::numeric_limits<long long>::min() / b) return false;
        } else {
            if (a < std::numeric_limits<long long>::max() / b) return false;
        }
    }
    out = a * b;
    return true;
}

bool safePowLL(long long base, long long exp, long long& out) {
    if (exp < 0) {
        return false;
    }
    long long result = 1;
    long long cur = base;
    long long e = exp;
    while (e > 0) {
        if (e % 2 == 1) {
            if (!safeMulLL(result, cur, result)) {
                return false;
            }
        }
        e /= 2;
        if (e > 0) {
            if (!safeMulLL(cur, cur, cur)) {
                return false;
            }
        }
    }
    out = result;
    return true;
}

} // namespace

std::shared_ptr<const SemanticType> SemanticType::makeInteger() {
    static const auto kInstance = [] {
        auto t = std::make_shared<SemanticType>();
        t->kind = SemanticTypeKind::Integer;
        return t;
    }();
    return kInstance;
}

std::shared_ptr<const SemanticType> SemanticType::makeBoolean() {
    static const auto kInstance = [] {
        auto t = std::make_shared<SemanticType>();
        t->kind = SemanticTypeKind::Boolean;
        return t;
    }();
    return kInstance;
}

std::shared_ptr<const SemanticType> SemanticType::makeChar() {
    static const auto kInstance = [] {
        auto t = std::make_shared<SemanticType>();
        t->kind = SemanticTypeKind::Char;
        return t;
    }();
    return kInstance;
}

std::shared_ptr<const SemanticType> SemanticType::makeString() {
    static const auto kInstance = [] {
        auto t = std::make_shared<SemanticType>();
        t->kind = SemanticTypeKind::String;
        return t;
    }();
    return kInstance;
}

std::shared_ptr<const SemanticType> SemanticType::makeVoid() {
    static const auto kInstance = [] {
        auto t = std::make_shared<SemanticType>();
        t->kind = SemanticTypeKind::Void;
        return t;
    }();
    return kInstance;
}

std::shared_ptr<const SemanticType> SemanticType::makeError() {
    static const auto kInstance = [] {
        auto t = std::make_shared<SemanticType>();
        t->kind = SemanticTypeKind::Error;
        return t;
    }();
    return kInstance;
}

std::shared_ptr<const SemanticType> SemanticType::makeArray(
    std::shared_ptr<const SemanticType> elemType,
    std::optional<std::size_t> size) {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Array;
    t->elementType = elemType ? std::move(elemType) : makeError();
    t->arraySize = size;
    return t;
}

std::shared_ptr<const SemanticType> SemanticType::makeFunction(
    std::shared_ptr<const SemanticType> retType,
    std::vector<std::shared_ptr<const SemanticType>> params,
    std::vector<std::string> names) {
    auto t = std::make_shared<SemanticType>();
    t->kind = SemanticTypeKind::Function;
    t->returnType = retType ? std::move(retType) : makeError();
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
    // Per B-Minor / Thain Section 7.3: == and != apply to matching types except void, array, and function.
    return isAtomic();
}

bool SemanticType::isPrintable() const {
    return isAtomic();
}

bool SemanticType::equals(const SemanticType& other) const {
    if (this == &other) {
        return true;
    }
    if (kind != other.kind) {
        return false;
    }
    switch (kind) {
        case SemanticTypeKind::Integer:
        case SemanticTypeKind::Boolean:
        case SemanticTypeKind::Char:
        case SemanticTypeKind::String:
        case SemanticTypeKind::Void:
        case SemanticTypeKind::Error:
            return true;

        case SemanticTypeKind::Array:
            if (arraySize != other.arraySize) {
                return false;
            }
            if (!elementType || !other.elementType) {
                return elementType == other.elementType;
            }
            return elementType->equals(*other.elementType);

        case SemanticTypeKind::Function:
            if (!returnType || !other.returnType || !returnType->equals(*other.returnType)) {
                return false;
            }
            if (paramTypes.size() != other.paramTypes.size()) {
                return false;
            }
            for (std::size_t i = 0; i < paramTypes.size(); ++i) {
                if (!paramTypes[i] || !other.paramTypes[i] ||
                    !paramTypes[i]->equals(*other.paramTypes[i])) {
                    return false;
                }
            }
            return true;
    }
    return false;
}

bool SemanticType::isArrayParameterCompatible(const SemanticType& paramType,
                                              const SemanticType& argType) {
    if (!paramType.isArray()) {
        return paramType.equals(argType);
    }
    if (!argType.isArray()) {
        return false;
    }
    if (paramType.arraySize.has_value()) {
        if (!argType.arraySize.has_value() || *argType.arraySize != *paramType.arraySize) {
            return false;
        }
    }
    if (!paramType.elementType || !argType.elementType) {
        return false;
    }
    return isArrayParameterCompatible(*paramType.elementType, *argType.elementType);
}

std::string SemanticType::toString() const {
    switch (kind) {
        case SemanticTypeKind::Integer: return "integer";
        case SemanticTypeKind::Boolean: return "boolean";
        case SemanticTypeKind::Char:    return "char";
        case SemanticTypeKind::String:  return "string";
        case SemanticTypeKind::Void:    return "void";
        case SemanticTypeKind::Error:   return "<error>";

        case SemanticTypeKind::Array: {
            std::ostringstream oss;
            oss << "array [";
            if (arraySize.has_value()) {
                oss << *arraySize;
            }
            oss << "] " << (elementType ? elementType->toString() : "<error>");
            return oss.str();
        }

        case SemanticTypeKind::Function: {
            std::ostringstream oss;
            oss << "(";
            for (std::size_t i = 0; i < paramTypes.size(); ++i) {
                if (i > 0) {
                    oss << ", ";
                }
                oss << (paramTypes[i] ? paramTypes[i]->toString() : "<error>");
            }
            oss << ") -> " << (returnType ? returnType->toString() : "<error>");
            return oss.str();
        }
    }
    return "<unknown>";
}

std::string SemanticType::signatureString() const {
    if (kind != SemanticTypeKind::Function) {
        return toString();
    }
    bool hasAnyName = false;
    if (paramNames.size() == paramTypes.size()) {
        for (const auto& name : paramNames) {
            if (!name.empty()) {
                hasAnyName = true;
                break;
            }
        }
    }
    if (!hasAnyName) {
        return toString();
    }

    std::ostringstream oss;
    oss << "(";
    for (std::size_t i = 0; i < paramTypes.size(); ++i) {
        if (i > 0) {
            oss << ", ";
        }
        if (!paramNames[i].empty()) {
            oss << paramNames[i] << ": ";
        }
        oss << (paramTypes[i] ? paramTypes[i]->toString() : "<error>");
    }
    oss << ") -> " << (returnType ? returnType->toString() : "<error>");
    return oss.str();
}

std::optional<long long> evaluateConstantIntExpr(const ExprNode* expr) {
    if (expr == nullptr) {
        return std::nullopt;
    }
    if (const auto* lit = dynamic_cast<const IntLiteralExpr*>(expr)) {
        if (lit->overflowed) {
            return std::nullopt;
        }
        return lit->value;
    }
    if (const auto* un = dynamic_cast<const UnaryExpr*>(expr)) {
        if (un->op == "-") {
            const auto inner = evaluateConstantIntExpr(un->operand.get());
            if (!inner.has_value() || *inner == std::numeric_limits<long long>::min()) {
                return std::nullopt;
            }
            return -(*inner);
        }
        return std::nullopt;
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
        const auto lhs = evaluateConstantIntExpr(bin->left.get());
        const auto rhs = evaluateConstantIntExpr(bin->right.get());
        if (!lhs.has_value() || !rhs.has_value()) {
            return std::nullopt;
        }
        long long out = 0;
        if (bin->op == "+") {
            return safeAddLL(*lhs, *rhs, out) ? std::optional<long long>(out) : std::nullopt;
        }
        if (bin->op == "-") {
            return safeSubLL(*lhs, *rhs, out) ? std::optional<long long>(out) : std::nullopt;
        }
        if (bin->op == "*") {
            return safeMulLL(*lhs, *rhs, out) ? std::optional<long long>(out) : std::nullopt;
        }
        if (bin->op == "/") {
            if (*rhs == 0 || (*lhs == std::numeric_limits<long long>::min() && *rhs == -1)) {
                return std::nullopt;
            }
            return *lhs / *rhs;
        }
        if (bin->op == "%") {
            if (*rhs == 0 || (*lhs == std::numeric_limits<long long>::min() && *rhs == -1)) {
                return std::nullopt;
            }
            return *lhs % *rhs;
        }
        if (bin->op == "^") {
            return safePowLL(*lhs, *rhs, out) ? std::optional<long long>(out) : std::nullopt;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

bool isConstantExpr(const ExprNode* expr) {
    if (expr == nullptr || dynamic_cast<const ErrorExpr*>(expr) != nullptr) {
        return true;
    }
    if (dynamic_cast<const IntLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const BoolLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const CharLiteralExpr*>(expr) != nullptr ||
        dynamic_cast<const StringLiteralExpr*>(expr) != nullptr) {
        return true;
    }
    if (const auto* un = dynamic_cast<const UnaryExpr*>(expr)) {
        return isConstantExpr(un->operand.get());
    }
    if (const auto* bin = dynamic_cast<const BinaryExpr*>(expr)) {
        return isConstantExpr(bin->left.get()) && isConstantExpr(bin->right.get());
    }
    return false;
}

std::shared_ptr<const SemanticType> buildSemanticTypeFromAst(const TypeNode* typeNode) {
    if (typeNode == nullptr) {
        return SemanticType::makeError();
    }
    if (const auto* atomic = dynamic_cast<const AtomicTypeNode*>(typeNode)) {
        switch (atomic->atomicType) {
            case AtomicType::Integer: return SemanticType::makeInteger();
            case AtomicType::Boolean: return SemanticType::makeBoolean();
            case AtomicType::Char:    return SemanticType::makeChar();
            case AtomicType::String:  return SemanticType::makeString();
        }
        return SemanticType::makeError();
    }
    if (dynamic_cast<const VoidTypeNode*>(typeNode) != nullptr) {
        return SemanticType::makeVoid();
    }
    if (const auto* arr = dynamic_cast<const ArrayTypeNode*>(typeNode)) {
        std::shared_ptr<const SemanticType> elem = buildSemanticTypeFromAst(arr->elementType.get());
        std::optional<std::size_t> sizeOpt;
        if (arr->size != nullptr) {
            const auto evaluated = evaluateConstantIntExpr(arr->size.get());
            if (evaluated.has_value() && *evaluated > 0) {
                sizeOpt = static_cast<std::size_t>(*evaluated);
            }
        }
        return SemanticType::makeArray(std::move(elem), sizeOpt);
    }
    return SemanticType::makeError();
}

} // namespace bminor
