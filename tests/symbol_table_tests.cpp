#include "ast/ast.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "semantic/semantic_model.hpp"
#include "semantic/semantic_type.hpp"
#include "semantic/symbol_table.hpp"

#include <cassert>
#include <iostream>
#include <memory>
#include <string>

using namespace bminor;

namespace {

void testSemanticTypesAndConstantHelpers() {
    const auto tInt = SemanticType::makeInteger();
    const auto tBool = SemanticType::makeBoolean();
    const auto tChar = SemanticType::makeChar();
    const auto tStr = SemanticType::makeString();
    const auto tVoid = SemanticType::makeVoid();
    const auto tErr = SemanticType::makeError();

    assert(tInt->isAtomic() && tBool->isAtomic() && tChar->isAtomic() && tStr->isAtomic());
    assert(!tVoid->isAtomic() && !tErr->isAtomic());
    assert(tInt->equals(*SemanticType::makeInteger()));
    assert(!tInt->equals(*tChar));
    assert(!tInt->equals(*tBool));

    assert(tInt->isComparableForEquality());
    assert(tBool->isComparableForEquality());
    assert(tChar->isComparableForEquality());
    assert(tStr->isComparableForEquality());
    assert(!tVoid->isComparableForEquality());
    assert(!tErr->isComparableForEquality());
    assert(tStr->isPrintable() && !tVoid->isPrintable());

    // Array & function structural types + array parameter compatibility
    const auto arr5Int = SemanticType::makeArray(tInt, 5);
    const auto arr3Int = SemanticType::makeArray(tInt, 3);
    const auto paramArrInt = SemanticType::makeArray(tInt);
    assert(!arr5Int->isComparableForEquality());
    assert(!arr5Int->isPrintable());
    assert(!arr5Int->equals(*arr3Int));
    assert(arr5Int->toString() == "array [5] integer");
    assert(paramArrInt->toString() == "array [] integer");
    assert(SemanticType::isArrayParameterCompatible(*paramArrInt, *arr5Int));
    assert(SemanticType::isArrayParameterCompatible(*paramArrInt, *arr3Int));
    assert(!SemanticType::isArrayParameterCompatible(*arr5Int, *arr3Int));

    const auto mat2x3 = SemanticType::makeArray(SemanticType::makeArray(tInt, 3), 2);
    const auto paramMatAnyx3 = SemanticType::makeArray(SemanticType::makeArray(tInt, 3));
    const auto paramMatAnyx4 = SemanticType::makeArray(SemanticType::makeArray(tInt, 4));
    assert(SemanticType::isArrayParameterCompatible(*paramMatAnyx3, *mat2x3));
    assert(!SemanticType::isArrayParameterCompatible(*paramMatAnyx4, *mat2x3));

    const auto fnSig = SemanticType::makeFunction(tInt, {tInt, tBool}, {"n", "flag"});
    assert(!fnSig->isComparableForEquality());
    assert(fnSig->toString() == "(integer, boolean) -> integer");
    assert(fnSig->signatureString() == "(n: integer, flag: boolean) -> integer");

    // Parse declarations and verify buildSemanticTypeFromAst + constant expression evaluator
    const std::string src =
        "mat: array [2 + 1] array [4] integer;\n"
        "f: function void ( a: array [] char );\n"
        "x: integer = -5;\n"
        "y: integer = x + 1;\n";
    Lexer lexer(src, "types.bm");
    LexResult lexRes = lexer.tokenize();
    Parser parser(lexRes.parserTokens, "types.bm");
    ParseResult parseRes = parser.parse();
    assert(!parseRes.hasErrors());

    const auto* matDecl = dynamic_cast<const VarDecl*>(parseRes.program->declarations[0].get());
    const auto matSemType = buildSemanticTypeFromAst(matDecl->type.get());
    assert(matSemType->toString() == "array [3] array [4] integer");

    const auto* fnDecl = dynamic_cast<const FuncDecl*>(parseRes.program->declarations[1].get());
    const auto paramSemType = buildSemanticTypeFromAst(fnDecl->params[0]->type.get());
    assert(paramSemType->toString() == "array [] char");
    assert(buildSemanticTypeFromAst(fnDecl->returnType.get())->isVoid());

    const auto* xDecl = dynamic_cast<const VarDecl*>(parseRes.program->declarations[2].get());
    const auto* xInit = dynamic_cast<const ExprInitializer*>(xDecl->initializer.get());
    assert(isConstantExpr(xInit->expression.get()));
    assert(evaluateConstantIntExpr(xInit->expression.get()) == -5);

    const auto* yDecl = dynamic_cast<const VarDecl*>(parseRes.program->declarations[3].get());
    const auto* yInit = dynamic_cast<const ExprInitializer*>(yDecl->initializer.get());
    assert(!isConstantExpr(yInit->expression.get()));
    assert(!evaluateConstantIntExpr(yInit->expression.get()).has_value());
}

void testSymbolTable9FieldsHierarchyAndDump() {
    SymbolTable symtab;
    symtab.reset("factorial.bm");
    assert(symtab.scopeLevel() == 1);
    assert(symtab.globalScope() != nullptr);

    // Bind global function entry covering all 9 required fields
    auto fnEntry = std::make_unique<SymbolEntry>();
    fnEntry->name = "factorial";
    fnEntry->kind = SymbolKind::Function;
    fnEntry->type = SemanticType::makeFunction(
        SemanticType::makeInteger(), {SemanticType::makeInteger()}, {"n"});
    fnEntry->definition_loc = SourceLocation{"factorial.bm", 1, 1};
    fnEntry->signature = FunctionSignature{
        SemanticType::makeInteger(), {SemanticType::makeInteger()}, {"n"}};
    fnEntry->is_initialized = true;
    fnEntry->is_used = true;
    fnEntry->isGlobal = true;
    fnEntry->hasDefinitionBody = true;
    fnEntry->references.push_back(SourceLocation{"factorial.bm", 3, 16});

    SymbolEntry* boundFn = symtab.bind(std::move(fnEntry));
    assert(boundFn != nullptr);
    assert(boundFn->scope == symtab.globalScope());
    assert(boundFn->references.size() == 1);

    // Duplicate in same scope must be rejected
    auto dupFn = std::make_unique<SymbolEntry>();
    dupFn->name = "factorial";
    dupFn->kind = SymbolKind::Function;
    assert(symtab.bind(std::move(dupFn)) == nullptr);

    // Enter Function Scope [factorial body]
    ScopeNode* fnScope = symtab.enterScope(
        ScopeKind::Function,
        "Function Scope [factorial body]",
        SourceLocation{"factorial.bm", 1, 1},
        SourceLocation{"factorial.bm", 4, 1});
    assert(symtab.scopeLevel() == 2);

    auto paramEntry = std::make_unique<SymbolEntry>();
    paramEntry->name = "n";
    paramEntry->kind = SymbolKind::Parameter;
    paramEntry->type = SemanticType::makeInteger();
    paramEntry->definition_loc = SourceLocation{"factorial.bm", 1, 31};
    paramEntry->is_initialized = true;
    SymbolEntry* boundParam = symtab.bind(std::move(paramEntry));
    assert(boundParam != nullptr && boundParam->scope == fnScope);

    // Enter empty Block Scope [if-true branch]
    ScopeNode* ifScope = symtab.enterScope(
        ScopeKind::Block,
        "Block Scope [if-true branch]",
        SourceLocation{"factorial.bm", 2, 17},
        SourceLocation{"factorial.bm", 2, 26});
    assert(symtab.scopeLevel() == 3);

    // Inner scope sees both 'n' and 'factorial', while lookupCurrent sees nothing
    assert(symtab.lookup("n") == boundParam);
    assert(symtab.lookup("factorial") == boundFn);
    assert(symtab.lookupCurrent("n") == nullptr);
    assert(symtab.lookupOuter("factorial", fnScope) == boundFn);
    assert(symtab.lookupOuter("factorial", symtab.globalScope()) == nullptr);
    assert(ifScope->parent == fnScope);

    symtab.exitScope();
    assert(symtab.currentScope() == fnScope);
    symtab.exitScope();
    assert(symtab.scopeLevel() == 1);

    const std::string dumped = symtab.dump();
    assert(dumped.find("Global Scope") != std::string::npos);
    assert(dumped.find("[function] 'factorial' : (integer) -> integer") != std::string::npos);
    assert(dumped.find("Function Scope [factorial body]") != std::string::npos);
    assert(dumped.find("[parameter] 'n' : integer") != std::string::npos);
    assert(dumped.find("Block Scope [if-true branch]") != std::string::npos);
    assert(dumped.find("(no new declarations)") != std::string::npos);
    assert(dumped.find("refs=[3:16]") != std::string::npos);
}

void testCursorScopeVisibilityAndSemanticModel() {
    SemanticModel model;
    model.reset("shadow.bm");

    // Global x : integer at 1:1
    auto gx = std::make_unique<SymbolEntry>();
    gx->name = "x";
    gx->kind = SymbolKind::Variable;
    gx->type = SemanticType::makeInteger();
    gx->definition_loc = SourceLocation{"shadow.bm", 1, 1};
    gx->isGlobal = true;
    SymbolEntry* globalX = model.symbolTable->bind(std::move(gx));

    // Function Scope [main] covering lines 3..10
    ScopeNode* mainScope = model.symbolTable->enterScope(
        ScopeKind::Function,
        "Function Scope [main]",
        SourceLocation{"shadow.bm", 3, 1},
        SourceLocation{"shadow.bm", 10, 1});

    // Local y : boolean at 4:5
    auto ly = std::make_unique<SymbolEntry>();
    ly->name = "y";
    ly->kind = SymbolKind::Variable;
    ly->type = SemanticType::makeBoolean();
    ly->definition_loc = SourceLocation{"shadow.bm", 4, 5};
    model.symbolTable->bind(std::move(ly));

    // Inner Block Scope covering lines 5..8 with shadowing local x : char at 6:9
    ScopeNode* innerScope = model.symbolTable->enterScope(
        ScopeKind::Block,
        "Block Scope [if-true branch]",
        SourceLocation{"shadow.bm", 5, 13},
        SourceLocation{"shadow.bm", 8, 5});

    auto ix = std::make_unique<SymbolEntry>();
    ix->name = "x";
    ix->kind = SymbolKind::Variable;
    ix->type = SemanticType::makeChar();
    ix->definition_loc = SourceLocation{"shadow.bm", 6, 9};
    SymbolEntry* innerX = model.symbolTable->bind(std::move(ix));

    // Cursor inside inner block BEFORE local x (line 5, col 20) -> must see global x, NOT inner x!
    const SourceLocation beforeInnerX{"shadow.bm", 5, 20};
    assert(model.symbolTable->findScopeAt(beforeInnerX) == innerScope);
    const auto visBefore = model.symbolTable->collectVisibleSymbols(innerScope, &beforeInnerX);
    bool sawGlobalXBefore = false;
    bool sawInnerXBefore = false;
    for (const auto* s : visBefore) {
        if (s == globalX) sawGlobalXBefore = true;
        if (s == innerX) sawInnerXBefore = true;
    }
    assert(sawGlobalXBefore && !sawInnerXBefore);

    // Cursor inside inner block AFTER local x (line 7, col 10) -> must see inner x (shadowing global x)!
    const SourceLocation afterInnerX{"shadow.bm", 7, 10};
    const auto visAfter = model.symbolTable->collectVisibleSymbols(innerScope, &afterInnerX);
    bool sawGlobalXAfter = false;
    bool sawInnerXAfter = false;
    for (const auto* s : visAfter) {
        if (s == globalX) sawGlobalXAfter = true;
        if (s == innerX) sawInnerXAfter = true;
    }
    assert(sawInnerXAfter && !sawGlobalXAfter);

    // Cursor in main after inner block closed (line 9, col 5) -> must land in mainScope, not innerScope
    assert(model.symbolTable->findScopeAt(SourceLocation{"shadow.bm", 9, 5}) == mainScope);

    // SemanticModel node & occurrence bindings for Hover
    IdentifierExpr ident1(SourceLocation{"shadow.bm", 4, 15}, "x");
    IdentifierExpr ident2(SourceLocation{"shadow.bm", 7, 15}, "x");
    model.bindNodeSymbol(&ident1, globalX);
    model.bindNodeSymbol(&ident2, innerX);
    model.setNodeType(&ident1, SemanticType::makeInteger());
    model.setNodeType(&ident2, SemanticType::makeChar());
    model.addOccurrence(ident1.location, 1, globalX, false);
    model.addOccurrence(ident2.location, 1, innerX, false);

    assert(model.getSymbol(&ident1) == globalX);
    assert(model.getSymbol(&ident2) == innerX);
    assert(model.getNodeType(&ident1)->equals(*SemanticType::makeInteger()));
    assert(model.getNodeType(&ident2)->equals(*SemanticType::makeChar()));
    assert(model.findSymbolAt(4, 15) == globalX);
    assert(model.findSymbolAt(7, 15) == innerX);
    assert(model.findSymbolAt(7, 16) == nullptr);
}

} // namespace

int main() {
    testSemanticTypesAndConstantHelpers();
    testSymbolTable9FieldsHierarchyAndDump();
    testCursorScopeVisibilityAndSemanticModel();

    std::cout << "All Symbol Table & SemanticType unit tests passed successfully.\n";
    return 0;
}
