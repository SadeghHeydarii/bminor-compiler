#include "ast/ast.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "semantic/name_resolver.hpp"
#include "semantic/semantic_analyzer.hpp"
#include "semantic/semantic_model.hpp"

#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace bminor;

namespace {

std::string loadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    assert(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct PipelineOutput {
    LexResult lex;
    ParseResult parse;
    SemanticModel model;
};

PipelineOutput runNameResolution(const std::string& source, const std::string& filename) {
    PipelineOutput out;
    Lexer lexer(source, filename);
    out.lex = lexer.tokenize();
    Parser parser(out.lex.parserTokens, filename);
    out.parse = parser.parse();
    assert(out.parse.program != nullptr);
    NameResolver resolver;
    resolver.resolve(*out.parse.program, out.model, filename);
    return out;
}

std::size_t countDiagnostics(const std::vector<Diagnostic>& diags,
                             DiagnosticSeverity severity,
                             const std::string& errorClass = "") {
    std::size_t count = 0;
    for (const auto& d : diags) {
        if (d.severity == severity &&
            (errorClass.empty() || d.errorClass == errorClass)) {
            ++count;
        }
    }
    return count;
}

const ScopeNode* findChildScopeByLabel(const ScopeNode* parent, const std::string& label) {
    if (parent == nullptr) {
        return nullptr;
    }
    for (const auto& child : parent->children) {
        if (child && child->label == label) {
            return child.get();
        }
        if (const ScopeNode* nested = findChildScopeByLabel(child.get(), label)) {
            return nested;
        }
    }
    return nullptr;
}

void testTwoPassForwardReferencesAndPrototypes() {
    const std::string source = loadFile("tests/valid/forward_refs.bminor");
    const auto out = runNameResolution(source, "tests/valid/forward_refs.bminor");

    assert(out.lex.diagnostics.empty());
    assert(!out.parse.hasErrors());
    assert(out.model.diagnostics.empty());

    const ScopeNode* global = out.model.symbolTable->globalScope();
    assert(global != nullptr);

    const SymbolEntry* symG = out.model.symbolTable->lookupCurrent("g", global);
    const SymbolEntry* symSquare = out.model.symbolTable->lookupCurrent("square", global);
    const SymbolEntry* symMain = out.model.symbolTable->lookupCurrent("main", global);
    const SymbolEntry* symSum = out.model.symbolTable->lookupCurrent("sum", global);
    assert(symG && symSquare && symMain && symSum);

    assert(symG->kind == SymbolKind::Variable);
    assert(symG->is_initialized && symG->is_used);
    assert(symG->references.size() == 1);

    assert(symSquare->kind == SymbolKind::Function);
    assert(symSquare->hasDefinitionBody);
    assert(symSquare->prototype_loc.has_value());
    assert(symSquare->prototype_loc->line == 2);
    assert(symSquare->definition_loc.line == 15);
    assert(symSquare->is_used && symSquare->references.size() == 1);
    assert(symSquare->references[0].line == 6);
    assert(symSquare->signature.has_value());
    assert(symSquare->signature->toString() == "(integer) -> integer");

    assert(symSum->kind == SymbolKind::Function);
    assert(symSum->hasDefinitionBody);
    assert(symSum->prototype_loc.has_value());
    assert(symSum->prototype_loc->line == 10);
    assert(symSum->definition_loc.line == 11);
    assert(symSum->is_used && symSum->references.size() == 1);
    assert(symSum->references[0].line == 7);
    assert(symSum->signature.has_value());
    assert(symSum->signature->toString() == "(integer, integer) -> integer");

    const ScopeNode* mainScope = findChildScopeByLabel(global, "Function Scope [main]");
    const ScopeNode* sumScope = findChildScopeByLabel(global, "Function Scope [sum]");
    const ScopeNode* squareScope = findChildScopeByLabel(global, "Function Scope [square]");
    assert(mainScope && sumScope && squareScope);

    const SymbolEntry* paramA = out.model.symbolTable->lookupCurrent("a", sumScope);
    const SymbolEntry* paramN = out.model.symbolTable->lookupCurrent("n", squareScope);
    assert(paramA && paramA->kind == SymbolKind::Parameter && paramA->is_initialized && paramA->is_used);
    assert(paramN && paramN->kind == SymbolKind::Parameter && paramN->is_initialized && paramN->is_used);

    // Matching trailing prototype after definition must succeed cleanly with no duplicate error.
    const std::string trailingProtoSrc =
        "helper: function integer (v: integer) = {\n"
        "    return v + 1;\n"
        "}\n"
        "helper: function integer (v: integer);\n"
        "main: function integer () = {\n"
        "    return helper(2);\n"
        "}\n";
    const auto trailingOut = runNameResolution(trailingProtoSrc, "trailing_proto.bminor");
    assert(trailingOut.model.diagnostics.empty());
}

void testLexicalScopingAndShadowing() {
    const std::string source = loadFile("tests/valid/scope_shadowing.bminor");
    const auto out = runNameResolution(source, "tests/valid/scope_shadowing.bminor");

    assert(out.lex.diagnostics.empty());
    assert(!out.parse.hasErrors());
    assert(!out.model.hasErrors());
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Error) == 0);
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Warning,
                            "Variable shadows outer declaration") == 2);
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Info) == 0);

    const ScopeNode* global = out.model.symbolTable->globalScope();
    const ScopeNode* computeScope = findChildScopeByLabel(global, "Function Scope [compute]");
    const ScopeNode* ifTrueScope = findChildScopeByLabel(computeScope, "Block Scope [if-true branch]");
    const ScopeNode* ifElseScope = findChildScopeByLabel(computeScope, "Block Scope [if-else branch]");
    const ScopeNode* forBodyScope = findChildScopeByLabel(computeScope, "Block Scope [for body]");
    const ScopeNode* innerBlockScope = findChildScopeByLabel(computeScope, "Block Scope [block]");
    assert(computeScope && ifTrueScope && ifElseScope && forBodyScope && innerBlockScope);

    const SymbolEntry* globalX = out.model.symbolTable->lookupCurrent("x", global);
    const SymbolEntry* computeX = out.model.symbolTable->lookupCurrent("x", computeScope);
    const SymbolEntry* ifTrueX = out.model.symbolTable->lookupCurrent("x", ifTrueScope);
    assert(globalX && computeX && ifTrueX);
    assert(globalX != computeX && computeX != ifTrueX && globalX != ifTrueX);

    // Occurrence lookup at exact line/col resolves distinct identically-named symbols.
    assert(out.model.findSymbolAt(29, 11) == globalX); // `print x;` in main
    assert(out.model.findSymbolAt(10, 25) == ifTrueX); // `total = total + x;` inside if-true
    assert(out.model.findSymbolAt(12, 25) == computeX); // `total = total + x;` inside else

    assert(out.model.symbolTable->findScopeAt(SourceLocation{"tests/valid/scope_shadowing.bminor", 10, 9}) == ifTrueScope);
    assert(out.model.symbolTable->findScopeAt(SourceLocation{"tests/valid/scope_shadowing.bminor", 12, 9}) == ifElseScope);
    assert(out.model.symbolTable->findScopeAt(SourceLocation{"tests/valid/scope_shadowing.bminor", 17, 9}) == forBodyScope);
    assert(out.model.symbolTable->findScopeAt(SourceLocation{"tests/valid/scope_shadowing.bminor", 22, 9}) == innerBlockScope);
    assert(out.model.symbolTable->findScopeAt(SourceLocation{"tests/valid/scope_shadowing.bminor", 25, 5}) == computeScope);

    const std::string dumpText = out.model.symbolTable->dump();
    assert(dumpText.find("Global Scope") != std::string::npos);
    assert(dumpText.find("Function Scope [compute]") != std::string::npos);
    assert(dumpText.find("Block Scope [if-true branch]") != std::string::npos);
    assert(dumpText.find("Block Scope [for body]") != std::string::npos);
}

void testUndefinedDuplicateAndPrototypeMismatches() {
    const std::string source =
        "badFwd: integer = lateG;\n"
        "lateG: integer = 3;\n"
        "badSelf: integer = badSelf + 1;\n"
        "dupG: integer = 1;\n"
        "dupG: integer = 2;\n"
        "fnVsVar: integer = 5;\n"
        "fnVsVar: function integer () = { return 0; }\n"
        "mismatch: function integer (a: integer, b: char);\n"
        "mismatch: function boolean (a: integer, b: char);\n"
        "mismatch: function integer (a: integer, b: integer) = {\n"
        "    return a + b;\n"
        "}\n"
        "dupFn: function void () = { return; }\n"
        "dupFn: function void () = { return; }\n"
        "badProtoParams: function void (p: integer, p: boolean);\n"
        "main: function integer (arg: integer) = {\n"
        "    arg: integer = 1;\n"
        "    localDup: integer = 1;\n"
        "    localDup: integer = 2;\n"
        "    selfLoc: integer = selfLoc + arg;\n"
        "    {\n"
        "        scopedOnly: integer = 10;\n"
        "        print scopedOnly;\n"
        "    }\n"
        "    print scopedOnly;\n"
        "    return missingVar + unknownFn(localDup) + badFwd + badSelf + fnVsVar + lateG;\n"
        "}\n";

    const auto out = runNameResolution(source, "errors.bminor");
    assert(out.lex.diagnostics.empty());
    assert(!out.parse.hasErrors());

    // Undefined symbol checks: badFwd->lateG, badSelf->badSelf, selfLoc->selfLoc, scopedOnly leaked,
    // missingVar, and unknownFn.
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Error, "Undefined symbol") == 6);

    // Duplicate declarations: dupG, fnVsVar, mismatch proto1 vs proto2, mismatch proto1 vs def,
    // dupFn, badProtoParams, arg in main, localDup in main.
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Error, "Duplicate declaration") == 8);
}

void testInitializationAndUsageDataflow() {
    // 1. Positive flow: globals zero-init, lhs assignment, array element assignment, if-else both-branch init
    const std::string cleanFlowSrc =
        "zeroGlobal: integer;\n"
        "main: function integer (paramVal: integer) = {\n"
        "    assignedBeforeRead: integer;\n"
        "    assignedBeforeRead = 10;\n"
        "    bothBranches: integer;\n"
        "    arr: array [3] integer;\n"
        "    arr[0] = 7;\n"
        "    if (paramVal > 0) {\n"
        "        bothBranches = 1;\n"
        "    } else {\n"
        "        bothBranches = 2;\n"
        "    }\n"
        "    return zeroGlobal + assignedBeforeRead + bothBranches + arr[0];\n"
        "}\n";
    const auto cleanOut = runNameResolution(cleanFlowSrc, "clean_flow.bminor");
    assert(cleanOut.model.diagnostics.empty());

    // 2. Negative/Warning/Info flow
    const std::string diagFlowSrc =
        "main: function integer (unusedParam: integer) = {\n"
        "    uninitRead: integer;\n"
        "    postIncUninit: integer;\n"
        "    selfAssign: integer;\n"
        "    oneBranch: integer;\n"
        "    splitBranch: integer;\n"
        "    writeOnly: integer;\n"
        "    arrUninit: array [2] integer;\n"
        "    selfAssign = selfAssign + 1;\n"
        "    postIncUninit++;\n"
        "    if (true) {\n"
        "        oneBranch = 5;\n"
        "        splitBranch = 1;\n"
        "    } else {\n"
        "        print splitBranch;\n"
        "    }\n"
        "    writeOnly = 99;\n"
        "    return uninitRead + postIncUninit + oneBranch + arrUninit[0] + unusedParam - unusedParam;\n"
        "}\n";
    const auto diagOut = runNameResolution(diagFlowSrc, "diag_flow.bminor");
    assert(countDiagnostics(diagOut.model.diagnostics, DiagnosticSeverity::Error) == 0);
    // Warnings: selfAssign RHS, postIncUninit++, splitBranch inside else (restored pre-if!),
    // uninitRead in return, oneBranch in return (only initialized in then!), arrUninit[0] read.
    assert(countDiagnostics(diagOut.model.diagnostics, DiagnosticSeverity::Warning,
                            "Use before initialization") == 6);
    // Infos: writeOnly was assigned on LHS (`is_initialized=true`) but never read (`is_used=false`),
    // while `unusedParam` (Parameter) intentionally does NOT emit Unused variable.
    assert(countDiagnostics(diagOut.model.diagnostics, DiagnosticSeverity::Info,
                            "Unused variable") == 1);
}

void testInvalidFixtureEndToEnd() {
    const std::string source = loadFile("tests/invalid/semantic_name_errors.bminor");
    const auto out = runNameResolution(source, "tests/invalid/semantic_name_errors.bminor");

    assert(out.lex.diagnostics.empty());
    assert(!out.parse.hasErrors());
    assert(out.model.hasErrors());

    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Error, "Undefined symbol") >= 4);
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Error, "Duplicate declaration") >= 6);
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Warning,
                            "Variable shadows outer declaration") >= 1);
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Warning,
                            "Use before initialization") >= 2);
    assert(countDiagnostics(out.model.diagnostics, DiagnosticSeverity::Info,
                            "Unused variable") >= 3);

    // Verify recovery continued into trailingValid function.
    const ScopeNode* trailingScope = findChildScopeByLabel(
        out.model.symbolTable->globalScope(), "Function Scope [trailingValid]");
    assert(trailingScope != nullptr);
    const SymbolEntry* okSym = out.model.symbolTable->lookupCurrent("ok", trailingScope);
    assert(okSym != nullptr && okSym->is_initialized && okSym->is_used);
}

void testSemanticAnalyzerFacade() {
    SemanticAnalyzer analyzer;

    // 1. Null AST safety with sorted prior diagnostics
    std::vector<Diagnostic> priorNull;
    priorNull.emplace_back(DiagnosticStage::Syntactic, SourceLocation{"null.bm", 4, 2},
                           "syntax", DiagnosticSeverity::Error, "Unexpected token", 1);
    priorNull.emplace_back(DiagnosticStage::Lexical, SourceLocation{"null.bm", 1, 5},
                           "lex", DiagnosticSeverity::Error, "Unrecognized character", 1);
    const SemanticResult nullRes = analyzer.analyze(nullptr, "null.bm", priorNull);
    assert(nullRes.hasErrors());
    assert(nullRes.allDiagnostics.size() == 2);
    assert(nullRes.allDiagnostics[0].location.line == 1);
    assert(nullRes.allDiagnostics[1].location.line == 4);

    // 2. Integrated Lexer + Parser + SemanticAnalyzer sorting & warning-only pass exit
    const std::string warnOnlySrc =
        "main: function integer () = {\n"
        "    unusedVal: integer = 5;\n"
        "    return 0;\n"
        "}\n";
    Lexer lexWarn(warnOnlySrc, "warn_only.bm");
    LexResult lexWarnRes = lexWarn.tokenize();
    Parser parseWarn(lexWarnRes.parserTokens, "warn_only.bm");
    ParseResult parseWarnRes = parseWarn.parse();
    const SemanticResult warnRes = analyzer.analyze(parseWarnRes.program.get(), "warn_only.bm", {});
    assert(!warnRes.hasErrors());
    assert(warnRes.allDiagnostics.size() == 1);
    assert(warnRes.allDiagnostics[0].errorClass == "Unused variable");

    // 3. Multi-stage diagnostics merged & sorted cleanly by (line, column)
    const std::string mixedSrc =
        "main: function integer () = {\n"
        "    unusedBeforeErr: integer = 1;\n"
        "    return missingName;\n"
        "}\n";
    Lexer lexMix(mixedSrc, "mixed.bm");
    LexResult lexMixRes = lexMix.tokenize();
    Parser parseMix(lexMixRes.parserTokens, "mixed.bm");
    ParseResult parseMixRes = parseMix.parse();
    std::vector<Diagnostic> mockPrior;
    mockPrior.emplace_back(DiagnosticStage::Syntactic, SourceLocation{"mixed.bm", 2, 1},
                           "synthetic prior note", DiagnosticSeverity::Warning, "Unexpected token", 1);
    const SemanticResult mixRes = analyzer.analyze(parseMixRes.program.get(), "mixed.bm", mockPrior);
    assert(mixRes.hasErrors());
    assert(mixRes.allDiagnostics.size() == 3);
    // Line 2 col 1 (Syntactic warning) -> Line 2 col 5 (Unused variable Info) -> Line 3 col 12 (Undefined symbol Error)
    assert(mixRes.allDiagnostics[0].location.line == 2 && mixRes.allDiagnostics[0].location.column == 1);
    assert(mixRes.allDiagnostics[1].location.line == 2 && mixRes.allDiagnostics[1].errorClass == "Unused variable");
    assert(mixRes.allDiagnostics[2].location.line == 3 && mixRes.allDiagnostics[2].errorClass == "Undefined symbol");
}

} // namespace

int main() {
    testTwoPassForwardReferencesAndPrototypes();
    testLexicalScopingAndShadowing();
    testUndefinedDuplicateAndPrototypeMismatches();
    testInitializationAndUsageDataflow();
    testInvalidFixtureEndToEnd();
    testSemanticAnalyzerFacade();

    std::cout << "All NameResolver unit tests passed successfully.\n";
    return 0;
}
