#include "highlighter/highlighter.hpp"
#include "intellisense/completion_engine.hpp"
#include "intellisense/hover_provider.hpp"
#include "lexer/lexer.hpp"
#include "output/formatter.hpp"
#include "parser/parser.hpp"
#include "semantic/semantic_analyzer.hpp"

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

std::string stripAnsi(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\x1b' && i + 1 < text.size() && text[i + 1] == '[') {
            i += 2;
            while (i < text.size() && text[i] != 'm') {
                ++i;
            }
            continue;
        }
        out.push_back(text[i]);
    }
    return out;
}

struct FullPipelineResult {
    std::string source;
    LexResult lex;
    ParseResult parse;
    SemanticResult semantic;
};

FullPipelineResult runFullPipeline(const std::string& path) {
    FullPipelineResult out;
    out.source = loadFile(path);

    Lexer lexer(out.source, path);
    out.lex = lexer.tokenize();

    Parser parser(out.lex.parserTokens, path);
    out.parse = parser.parse();

    std::vector<Diagnostic> prior = out.lex.diagnostics;
    prior.insert(prior.end(), out.parse.diagnostics.begin(), out.parse.diagnostics.end());

    SemanticAnalyzer analyzer;
    out.semantic = analyzer.analyze(out.parse.program.get(), path, prior);
    return out;
}

void testValidPhase2FullPipeline() {
    const std::string path = "tests/valid/phase2_full.bminor";
    const auto pipe = runFullPipeline(path);

    assert(pipe.lex.diagnostics.empty());
    assert(!pipe.parse.hasErrors());
    assert(!pipe.semantic.hasErrors());
    assert(pipe.semantic.model.symbolTable != nullptr);

    // Check function completion and hover across shadowed global/local scaleFactor.
    CompletionEngine engine;
    HoverProvider hover;

    // Inside formatReport call argument 3 (boolean expected) at "scaled > 0": line 34, col 47.
    const auto argCtx = engine.detectContext(pipe.lex.allTokens, pipe.semantic.model, path, 34, 47);
    assert(argCtx.kind == CompletionContextKind::FunctionArgument);
    assert(argCtx.calleeName == "formatReport");
    assert(argCtx.argumentIndex == 2);
    assert(argCtx.expectedType && argCtx.expectedType->kind == SemanticTypeKind::Boolean);

    // Hover on global scaleFactor usage inside computeSum (line 7, col 40).
    const HoverInfo hGlobalScale = hover.getHoverAt(pipe.lex.allTokens, pipe.semantic.model, 7, 40);
    assert(hGlobalScale.found);
    assert(hGlobalScale.name == "scaleFactor");
    assert(hGlobalScale.definitionLocation.line == 3);

    // Hover on shadowed local scaleFactor usage inside nested block (line 38, col 15).
    const HoverInfo hLocalScale = hover.getHoverAt(pipe.lex.allTokens, pipe.semantic.model, 38, 15);
    assert(hLocalScale.found);
    assert(hLocalScale.name == "scaleFactor");
    assert(hLocalScale.definitionLocation.line == 37);

    // Hover on computeSum call (line 33, col 25) resolves to definition with named signature.
    const HoverInfo hCompute = hover.getHoverAt(pipe.lex.allTokens, pipe.semantic.model, 33, 25);
    assert(hCompute.found);
    assert(hCompute.kind == "Function");
    assert(hCompute.signature.has_value());
    assert(*hCompute.signature == "(left: integer, right: integer) -> integer");

    // Verify JSON outputs for diagnostics, completions, and hover payloads.
    const std::string diagJson = formatDiagnosticsJson(pipe.semantic.allDiagnostics);
    assert(!diagJson.empty() && diagJson.front() == '[' && diagJson.back() == ']');

    const auto compItems = engine.complete(
        pipe.lex.allTokens, pipe.parse.program.get(), pipe.semantic.model, path, 34, 47);
    const std::string compJson = formatCompletionsJson(compItems);
    assert(!compJson.empty() && compJson.front() == '[' && compJson.back() == ']');
    assert(compJson.find("\"label\":\"") != std::string::npos);

    const std::string hoverJson = formatHoverJson(hCompute);
    assert(hoverJson.find("\"found\":true") != std::string::npos);
    assert(hoverJson.find("\"name\":\"computeSum\"") != std::string::npos);

    // If Member 2's TypeChecker populated a node type, verify ASTNode::typeAnnotation stays consistent.
    for (const auto& decl : pipe.parse.program->declarations) {
        if (const auto* fn = dynamic_cast<const FuncDecl*>(decl.get())) {
            if (fn->name == "computeSum" && fn->body && !fn->body->statements.empty()) {
                if (const auto* vs = dynamic_cast<const VarDeclStmt*>(fn->body->statements[0].get())) {
                    if (const auto* init = dynamic_cast<const ExprInitializer*>(vs->decl->initializer.get())) {
                        if (pipe.semantic.model.getNodeType(init->expression.get()) != nullptr) {
                            assert(init->expression->typeAnnotation.has_value());
                        }
                    }
                }
            }
        }
    }

    // Verify Phase 1 SyntaxHighlighter + ANSI/HTML outputs remain completely intact.
    SyntaxHighlighter highlighter;
    const auto highlighted = highlighter.highlight(
        pipe.lex.allTokens, pipe.parse.program.get(), pipe.semantic.allDiagnostics);
    assert(stripAnsi(formatAnsi(highlighted)) == pipe.source);

    const std::string html = formatHtml(highlighted, path);
    assert(html.find("<!DOCTYPE html>") != std::string::npos);
    assert(html.find("<script") == std::string::npos);
}

void testIncompleteFixturePipeline() {
    const std::string path = "tests/valid/intellisense_incomplete.bminor";
    const auto pipe = runFullPipeline(path);

    CompletionEngine engine;
    const auto ctx = engine.detectContext(pipe.lex.allTokens, pipe.semantic.model, path, 4, 8);
    assert(ctx.kind == CompletionContextKind::IdentifierPrefix);
    assert(ctx.prefix == "res");

    const auto items = engine.complete(
        pipe.lex.allTokens, pipe.parse.program.get(), pipe.semantic.model, path, 4, 8);
    assert(!items.empty());
    assert(items[0].label == "result");
    assert(items[0].kind == "Variable");
    assert(items[0].detail == "integer");

    const std::string table = formatCompletionsTable(items);
    assert(table.find("result") != std::string::npos);
    assert(table.find("Variable") != std::string::npos);
    assert(table.find("integer") != std::string::npos);
}

void testCombinedErrorRecoveryPipeline() {
    const std::string path = "tests/invalid/combined_errors.bminor";
    const auto pipe = runFullPipeline(path);

    bool hasLex = false;
    bool hasSyn = false;
    for (const auto& d : pipe.semantic.allDiagnostics) {
        if (d.stage == DiagnosticStage::Lexical) hasLex = true;
        if (d.stage == DiagnosticStage::Syntactic) hasSyn = true;
    }
    assert(hasLex);
    assert(hasSyn);

    const std::string diagJson = formatDiagnosticsJson(pipe.semantic.allDiagnostics);
    assert(diagJson.find("\"phase\":\"Lexer\"") != std::string::npos);
    assert(diagJson.find("\"phase\":\"Parser\"") != std::string::npos);
    assert(diagJson.find("\"errorClass\":") != std::string::npos);
    assert(diagJson.find("\"severity\":") != std::string::npos);
    assert(diagJson.find("\"line\":") != std::string::npos);
    assert(diagJson.find("\"column\":") != std::string::npos);
    assert(diagJson.find("\"length\":") != std::string::npos);

    // Trailing valid function safe_after must remain hoverable and completable.
    HoverProvider hover;
    const HoverInfo hVal = hover.getHoverAt(pipe.lex.allTokens, pipe.semantic.model, 16, 12);
    assert(hVal.found);
    assert(hVal.name == "val");
    assert(hVal.type == "integer");
    assert(hVal.definitionLocation.line == 15);

    CompletionEngine engine;
    const auto items = engine.complete(
        pipe.lex.allTokens, pipe.parse.program.get(), pipe.semantic.model, path, 16, 12);
    bool foundVal = false;
    for (const auto& item : items) {
        if (item.label == "val") {
            foundVal = true;
            break;
        }
    }
    assert(foundVal);
}

void testSemanticNameErrorsJson() {
    const std::string path = "tests/invalid/semantic_name_errors.bminor";
    const auto pipe = runFullPipeline(path);

    assert(pipe.semantic.hasErrors());
    const std::string diagJson = formatDiagnosticsJson(pipe.semantic.allDiagnostics);
    assert(diagJson.find("\"phase\":\"Semantic\"") != std::string::npos);
    assert(diagJson.find("\"severity\":\"Error\"") != std::string::npos);
    assert(diagJson.find("\"severity\":\"Warning\"") != std::string::npos);
    assert(diagJson.find("\"severity\":\"Info\"") != std::string::npos);
}

} // namespace

int main() {
    testValidPhase2FullPipeline();
    testIncompleteFixturePipeline();
    testCombinedErrorRecoveryPipeline();
    testSemanticNameErrorsJson();

    std::cout << "All Phase 2 end-to-end integration tests passed successfully.\n";
    return 0;
}
