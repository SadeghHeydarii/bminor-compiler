#include "ast/ast.hpp"
#include "common/diagnostic.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace bminor;

namespace {

void testLexerDiagnosticMetadata() {
    // 1. Unrecognized character '@' at 1:15, length 1
    {
        Lexer lexer("x: integer = 5@;\n", "lex1.bm");
        LexResult res = lexer.tokenize();
        assert(res.diagnostics.size() == 1);
        const Diagnostic& d = res.diagnostics[0];
        assert(d.stage == DiagnosticStage::Lexical);
        assert(d.severity == DiagnosticSeverity::Error);
        assert(d.errorClass == "Unrecognized character");
        assert(d.location.filename == "lex1.bm");
        assert(d.location.line == 1);
        assert(d.location.column == 15);
        assert(d.length == 1);
        assert(d.toString().find("Lexical error at lex1.bm:1:15") == 0);
    }

    // 2. Unterminated string, malformed char literals, unterminated block comment, length limits
    {
        const std::string src =
            "s: string = \"abc\n"
            "c1: char = '';\n"
            "c2: char = 'ab';\n"
            "/* unclosed";
        Lexer lexer(src, "lex2.bm");
        LexResult res = lexer.tokenize();
        assert(res.diagnostics.size() == 4);

        assert(res.diagnostics[0].errorClass == "Unterminated string literal");
        assert(res.diagnostics[0].location.line == 1);
        assert(res.diagnostics[0].location.column == 13);
        assert(res.diagnostics[0].length == 4); // "\"abc"

        assert(res.diagnostics[1].errorClass == "Malformed character literal");
        assert(res.diagnostics[1].length == 2); // "''"

        assert(res.diagnostics[2].errorClass == "Malformed character literal");
        assert(res.diagnostics[2].length == 4); // "'ab'"

        assert(res.diagnostics[3].errorClass == "Unterminated block comment");
        assert(res.diagnostics[3].location.line == 4);
        assert(res.diagnostics[3].length == 11); // "/* unclosed"
    }

    // 3. 256-character limits on identifiers & strings
    {
        const std::string longIdent(257, 'a');
        const std::string longStr = "\"" + std::string(257, 'b') + "\"";
        Lexer lexer(longIdent + " " + longStr, "limits.bm");
        LexResult res = lexer.tokenize();
        assert(res.diagnostics.size() == 2);
        assert(res.diagnostics[0].errorClass == "Identifier length exceeded");
        assert(res.diagnostics[0].length == 257);
        assert(res.diagnostics[1].errorClass == "String length exceeded");
        assert(res.diagnostics[1].length == 259);
    }
}

void testParserDiagnosticsAndAstSpans() {
    // 1. Parser errorClass & offending token length
    {
        const std::string src =
            "main: function integer () = {\n"
            "    x: integer = ;\n"
            "    if (x > 0 {\n"
            "        print x;\n"
            "    }\n"
            "}\n";
        Lexer lexer(src, "parse_err.bm");
        LexResult lexRes = lexer.tokenize();
        Parser parser(lexRes.parserTokens, "parse_err.bm");
        ParseResult parseRes = parser.parse();

        assert(parseRes.diagnostics.size() == 2);
        assert(parseRes.diagnostics[0].stage == DiagnosticStage::Syntactic);
        assert(parseRes.diagnostics[0].severity == DiagnosticSeverity::Error);
        assert(parseRes.diagnostics[0].errorClass == "Unexpected token");
        assert(parseRes.diagnostics[0].length == 1);

        assert(parseRes.diagnostics[1].stage == DiagnosticStage::Syntactic);
        assert(parseRes.diagnostics[1].severity == DiagnosticSeverity::Error);
        assert(parseRes.diagnostics[1].errorClass == "Missing closing delimiter");
        assert(parseRes.diagnostics[1].length == 1);
    }

    // 2. AST endLocation & spanLength on valid CallExpr and closed/unclosed blocks
    {
        const std::string src =
            "factorial: function integer ( n: integer ) = {\n"
            "    if (n <= 1) return 1;\n"
            "    return n * factorial(n - 1);\n"
            "}\n";
        Lexer lexer(src, "valid.bm");
        LexResult lexRes = lexer.tokenize();
        Parser parser(lexRes.parserTokens, "valid.bm");
        ParseResult parseRes = parser.parse();
        assert(!parseRes.hasErrors());

        const auto* fn = dynamic_cast<const FuncDecl*>(parseRes.program->declarations[0].get());
        assert(fn != nullptr && fn->body != nullptr);
        assert(fn->location.line == 1 && fn->location.column == 1);
        assert(fn->endLocation.line == 4 && fn->endLocation.column == 1);
        assert(fn->body->location.line == 1 && fn->body->location.column == 46);
        assert(fn->body->endLocation.line == 4 && fn->body->endLocation.column == 1);

        const auto* ret = dynamic_cast<const ReturnStmt*>(fn->body->statements[1].get());
        const auto* mul = dynamic_cast<const BinaryExpr*>(ret->value.get());
        const auto* call = dynamic_cast<const CallExpr*>(mul->right.get());
        assert(call != nullptr);
        assert(call->location.line == 3 && call->location.column == 16);
        assert(call->endLocation.line == 3 && call->endLocation.column == 31);
        assert(call->spanLength == 16); // "factorial(n - 1)"
    }

    // 3. Unclosed block (incomplete code) must span through EOF
    {
        const std::string incomplete =
            "sum: function integer (a: integer) = {\n"
            "    result: integer = a;\n"
            "    res\n";
        Lexer lexer(incomplete, "incomplete.bm");
        LexResult lexRes = lexer.tokenize();
        Parser parser(lexRes.parserTokens, "incomplete.bm");
        ParseResult parseRes = parser.parse();
        assert(parseRes.program != nullptr && parseRes.program->declarations.size() == 1);
        const auto* fn = dynamic_cast<const FuncDecl*>(parseRes.program->declarations[0].get());
        assert(fn != nullptr && fn->body != nullptr);
        assert(fn->body->endLocation.line == 4); // EOF line after trailing newline
    }
}

void testSemanticDiagnosticsAndJsonSerialization() {
    Diagnostic warnDiag(DiagnosticStage::Semantic,
                        SourceLocation{"tests\\sub\\file.bm", 4, 5},
                        "Variable \"x\" shadows outer\ndeclaration",
                        DiagnosticSeverity::Warning,
                        "Variable shadows outer declaration",
                        1);
    Diagnostic infoDiag(DiagnosticStage::Semantic,
                        SourceLocation{"file.bm", 6, 9},
                        "Variable 'y' declared but never read",
                        DiagnosticSeverity::Info,
                        "Unused variable",
                        1);

    std::vector<Diagnostic> list = {warnDiag, infoDiag};
    assert(!hasErrorDiagnostics(list));

    list.emplace_back(DiagnosticStage::Semantic,
                      SourceLocation{"file.bm", 8, 5},
                      "Cannot assign string to integer",
                      DiagnosticSeverity::Error,
                      "Type mismatch in assignment",
                      10);
    assert(hasErrorDiagnostics(list));

    const std::string json = warnDiag.toJson();
    assert(json.find("\"phase\":\"Semantic\"") != std::string::npos);
    assert(json.find("\"errorClass\":\"Variable shadows outer declaration\"") != std::string::npos);
    assert(json.find("\"severity\":\"Warning\"") != std::string::npos);
    assert(json.find("\"file\":\"tests\\\\sub\\\\file.bm\"") != std::string::npos);
    assert(json.find("\"message\":\"Variable \\\"x\\\" shadows outer\\ndeclaration\"") != std::string::npos);
    assert(json.find("\"line\":4") != std::string::npos);
    assert(json.find("\"column\":5") != std::string::npos);
    assert(json.find("\"length\":1") != std::string::npos);

    const std::string jsonArray = formatDiagnosticsJson(list);
    assert(jsonArray.front() == '[' && jsonArray.back() == ']');
    assert(jsonArray.find("\"severity\":\"Info\"") != std::string::npos);
    assert(jsonArray.find("\"severity\":\"Error\"") != std::string::npos);
    assert(jsonArray.find("\"length\":10") != std::string::npos);

    const std::string structured = list.back().toStructuredString();
    assert(structured.find("[Error]") != std::string::npos);
    assert(structured.find("Type mismatch in assignment") != std::string::npos);
    assert(structured.find("len=10") != std::string::npos);
}

} // namespace

int main() {
    testLexerDiagnosticMetadata();
    testParserDiagnosticsAndAstSpans();
    testSemanticDiagnosticsAndJsonSerialization();

    std::cout << "All Diagnostic & Span unit tests passed successfully.\n";
    return 0;
}
