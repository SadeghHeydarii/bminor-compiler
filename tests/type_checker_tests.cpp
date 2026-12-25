#include "ast/ast.hpp"
#include "lexer/lexer.hpp"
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

// Keep the AST alive while inspecting the model's node and symbol bindings.
struct CheckedProgram {
    ParseResult parsed;
    SemanticResult result;
};

CheckedProgram check(const std::string& source, const std::vector<std::string>& expected = {},
                     const std::string& filename = "<test>") {
    const auto lex = Lexer(source, filename).tokenize();
    assert(lex.diagnostics.empty());
    CheckedProgram out;
    out.parsed = Parser(lex.parserTokens, filename).parse();
    assert(out.parsed.program && !out.parsed.hasErrors());
    out.result = SemanticAnalyzer().analyze(out.parsed.program.get(), filename);

    std::vector<std::string> actual;
    for (const auto& d : out.result.allDiagnostics) {
        if (d.severity == DiagnosticSeverity::Error) {
            assert(d.stage == DiagnosticStage::Semantic && d.location.filename == filename);
            assert(d.length > 0 && !d.message.empty());
            actual.push_back(d.errorClass);
        }
    }
    if (actual != expected) {
        std::cerr << source << '\n' << formatDiagnosticsJson(out.result.allDiagnostics) << '\n';
    }
    assert(actual == expected);
    return out;
}

void expectType(const SemanticModel& model, const ASTNode& node, const std::string& expected) {
    const auto type = model.getNodeType(&node);
    assert(type && type->toString() == expected);
    assert(node.typeAnnotation && *node.typeAnnotation == expected);
}

void testExpressions() {
    const auto expression = [](const std::string& expr, const std::string& type,
                               const std::vector<std::string>& errors = {}) {
        auto out = check("f: function void (n: integer, b: boolean) = { " + expr + "; }", errors);
        const auto& fn = dynamic_cast<const FuncDecl&>(*out.parsed.program->declarations.at(0));
        const auto& stmt = dynamic_cast<const ExprStmt&>(*fn.body->statements.at(0));
        expectType(out.result.model, *stmt.expression, type);
    };
    expression("9223372036854775807", "integer");
    expression("9223372036854775808", "<error>", {"Integer literal overflow"});
    expression("'x'", "char");
    expression("\"text\"", "string");
    expression("true", "boolean");
    expression("-n", "integer");
    expression("!b", "boolean");
    expression("-b", "<error>", {"Type mismatch in unary expression"});
    expression("!1", "<error>", {"Type mismatch in unary expression"});
    expression("n++", "integer");
    expression("n--", "integer");
    expression("b++", "<error>", {"Type mismatch in postfix expression"});
    expression("7--", "<error>", {"Invalid lvalue"});
    expression("n = 2", "integer");
    expression("1 = n", "<error>", {"Invalid assignment target"});
    expression("f = f", "<error>", {"Invalid assignment target"});
    expression("n = b", "<error>", {"Type mismatch in assignment"});
    expression("n[0]", "<error>", {"Subscript on non-array"});
    expression("n()", "<error>", {"Call on non-function"});

    for (const std::string op : {"+", "-", "*", "/", "%", "^"}) {
        expression("n " + op + " 2", "integer");
        expression("n " + op + " 'c'", "<error>", {"Type mismatch in arithmetic expression"});
    }
    for (const std::string op : {"&&", "||"}) {
        expression("b " + op + " false", "boolean");
        expression("1 " + op + " b", "<error>", {"Type mismatch in logical expression"});
    }
    for (const std::string op : {"<", "<=", ">", ">="}) {
        expression("n " + op + " 0", "boolean");
        expression("'a' " + op + " 'b'", "<error>", {"Type mismatch in comparison expression"});
        expression("b " + op + " b", "<error>", {"Type mismatch in comparison expression"});
    }
    for (const std::string op : {"==", "!="}) {
        for (const std::string value : {"n", "b", "'c'", "\"str\""}) {
            expression(value + op + value, "boolean");
        }
        expression("n " + op + " b", "<error>", {"Type mismatch in equality expression"});
        expression("f " + op + " f", "<error>", {"Type mismatch in equality expression"});
        expression("f(n,b) " + op + " f(n,b)", "<error>", {"Type mismatch in equality expression"});
    }
}

void testDeclarationsAndCalls() {
    check("a: array [] integer;", {"Missing array size"});
    for (const std::string size : {"0", "-1", "false", "1 / 0", "9223372036854775807 + 1", "n"}) {
        check("n: integer = 2; a: array [" + size + "] integer;", {"Invalid array size"});
    }
    check("f: function void (m: array [] array [2] integer);", {"Sized array parameter"});
    check("m: array [2] array [2] integer = {{1}, {2, false}};",
          {"Array initializer size mismatch", "Type mismatch in assignment"});
    check("a: integer = {1}; b: array [1] integer = 2;",
          {"Type mismatch in assignment", "Type mismatch in assignment"});
    check("f: function integer (); v: array [1] integer = {f()};",
          {"Non-constant global initializer"});
    check("v: boolean = (1 / 0) == 0;", {"Non-constant global initializer"});
    check(R"(
        f: function void (a: array [] integer, i: integer);
        g: function void (m: array [] array [] integer, c: array [] char) = {
            row: array [2] integer = {m[0][0], 1};
            f(row, 0);
            f(m[1], 1);
            f(m, 0);
            f(c, 0);
            row = row;
            m[0] = row;
            f(row, 1, !3);
        }
    )", {"Type mismatch in function call", "Type mismatch in function call",
         "Invalid assignment target", "Invalid assignment target",
         "Wrong number of arguments", "Type mismatch in unary expression"});
}

void testStatementsAndRecovery() {
    check("f: function integer () = { for (;;) return 1; }");
    check("f: function void () = { return f(); }", {"Return type mismatch"});
    check(R"(
        f: function integer () = {
            if (0) return; else return "oops";
            for (!1; 0; -false) return true;
        }
        g: function void () = { return; }
        h: function boolean () = { return 1; }
    )", {"Condition must be boolean", "Return type mismatch", "Return type mismatch",
         "Type mismatch in unary expression", "Condition must be boolean",
         "Type mismatch in unary expression", "Return type mismatch", "Return type mismatch"});

    auto out = check(R"(
        f: function integer (n: integer) = {
            n = unknown + 1;
            if (!2) print true + 1, n;
            return false + n;
        }
    )", {"Undefined symbol", "Type mismatch in unary expression",
         "Type mismatch in arithmetic expression", "Type mismatch in arithmetic expression"});
    const auto& fn = dynamic_cast<const FuncDecl&>(*out.parsed.program->declarations.at(0));
    const auto& stmt = dynamic_cast<const ExprStmt&>(*fn.body->statements.at(0));
    const auto& assign = dynamic_cast<const AssignExpr&>(*stmt.expression);
    const auto& model = out.result.model;
    expectType(model, fn, "(integer) -> integer");
    expectType(model, *fn.params.at(0), "integer");
    expectType(model, *assign.target, "integer");
    expectType(model, *assign.value, "<error>");
    expectType(model, assign, "<error>");
    const auto dump = dumpAst(*out.parsed.program);
    assert(dump.find("type=<error>") != std::string::npos);
    assert(dump.find("type=(integer) -> integer") != std::string::npos);

    const auto lex = Lexer("f: function void () = { print 1 + ; if (2) return; } "
                           "g: function array [] () = { return 1; }").tokenize();
    auto parsed = Parser(lex.parserTokens).parse();
    assert(parsed.program && parsed.diagnostics.size() == 2);
    auto result = SemanticAnalyzer().analyze(parsed.program.get(), "<test>", parsed.diagnostics);
    assert(result.allDiagnostics.size() == 3);
    assert(result.allDiagnostics[0].stage == DiagnosticStage::Syntactic);
    assert(result.allDiagnostics[1].errorClass == "Condition must be boolean");
    assert(result.allDiagnostics[2].stage == DiagnosticStage::Syntactic);
}

std::string readFixture(const std::string& path) {
    std::ifstream input(path);
    assert(input.good());
    std::ostringstream source;
    source << input.rdbuf();
    return source.str();
}

void testFixtures() {
    const std::string valid = "tests/valid/valid_types.bminor";
    auto good = check(readFixture(valid), {}, valid);
    assert(good.result.allDiagnostics.empty());
    expectType(good.result.model, *good.parsed.program->declarations.at(0),
               "array [2] array [2] integer");
    assert(dumpAst(*good.parsed.program).find("<error>") == std::string::npos);

    const std::string invalid = "tests/invalid/type_errors.bminor";
    auto bad = check(readFixture(invalid), {
        "Type mismatch in assignment", "Non-constant global initializer", "Return type mismatch",
        "Type mismatch in assignment", "Type mismatch in assignment", "Invalid array index type",
        "Type mismatch in function call", "Wrong number of arguments",
        "Condition must be boolean", "Condition must be boolean",
        "Invalid print expression type", "Invalid print expression type", "Invalid print expression type",
        "Type mismatch in arithmetic expression", "Type mismatch in unary expression", "Invalid lvalue",
        "Type mismatch in comparison expression", "Type mismatch in logical expression",
        "Type mismatch in equality expression", "Return type mismatch"
    }, invalid);
    const auto& errors = bad.result.allDiagnostics;
    assert(errors.size() == 20);
    const auto& arg = errors.at(6);
    assert(arg.location.line == 13 && arg.location.column == 15 && arg.length == 2);
    assert(arg.message.find("argument 1") != std::string::npos);
    assert(arg.message.find("expects 'char', got 'integer'") != std::string::npos);
    assert(errors.back().location.line == 18 && errors.back().length == 5);
}

} // namespace

int main() {
    testExpressions();
    testDeclarationsAndCalls();
    testStatementsAndRecovery();
    testFixtures();
    std::cout << "Type checker tests passed.\n";
}
