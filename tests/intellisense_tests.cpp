#include "intellisense/completion_engine.hpp"
#include "intellisense/hover_provider.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "semantic/name_resolver.hpp"
#include "semantic/semantic_model.hpp"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace bminor;

namespace {

struct ResolvedSnippet {
    LexResult lex;
    ParseResult parse;
    SemanticModel model;
};

// Deliberately runs Lexer -> Parser -> NameResolver only (no TypeChecker),
// proving IntelliSense operates independently on tokens, AST, and SymbolTable.
ResolvedSnippet analyzeSnippet(const std::string& source,
                               const std::string& filename = "snippet.bminor") {
    ResolvedSnippet out;
    Lexer lexer(source, filename);
    out.lex = lexer.tokenize();

    Parser parser(out.lex.parserTokens, filename);
    out.parse = parser.parse();

    if (out.parse.program) {
        NameResolver resolver;
        resolver.resolve(*out.parse.program, out.model, filename);
    } else {
        out.model.reset(filename);
    }
    return out;
}

const CompletionItem* findItem(const std::vector<CompletionItem>& items,
                               const std::string& label) {
    for (const auto& item : items) {
        if (item.label == label) {
            return &item;
        }
    }
    return nullptr;
}

int indexOfItem(const std::vector<CompletionItem>& items, const std::string& label) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].label == label) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::pair<std::size_t, std::size_t> findMarkerPos(const std::string& source,
                                                  const std::string& marker) {
    const std::size_t pos = source.find(marker);
    assert(pos != std::string::npos);
    std::size_t line = 1;
    std::size_t col = 1;
    for (std::size_t i = 0; i < pos; ++i) {
        if (source[i] == '\n') {
            ++line;
            col = 1;
        } else {
            ++col;
        }
    }
    return {line, col};
}

void testStatementStartAndScopeIsolation() {
    const std::string code =
        "globalVar: integer = 10;\n"
        "otherFn: function integer () = {\n"
        "    otherLocal: integer = 1;\n"
        "    return otherLocal;\n"
        "}\n"
        "targetFn: function integer (paramVal: integer) = {\n"
        "    earlyVar: integer = paramVal;\n"
        "    if (earlyVar > 0) {\n"
        "        innerOnly: integer = 2;\n"
        "        return innerOnly;\n"
        "    }\n"
        "    \n"
        "    laterVar: integer = 3;\n"
        "    return earlyVar + laterVar;\n"
        "}\n";

    const auto res = analyzeSnippet(code);
    CompletionEngine engine;

    // Blank line inside targetFn (line 12, col 5): after earlyVar and closed if-block, before laterVar.
    const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 12, 5);
    assert(ctx.kind == CompletionContextKind::StatementOrExprStart);
    assert(ctx.prefix.empty());

    const auto items = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 12, 5);

    assert(findItem(items, "globalVar") != nullptr);
    assert(findItem(items, "otherFn") != nullptr);
    assert(findItem(items, "targetFn") != nullptr);
    assert(findItem(items, "paramVal") != nullptr);
    assert(findItem(items, "earlyVar") != nullptr);

    // Scope isolation guarantees:
    assert(findItem(items, "otherLocal") == nullptr);
    assert(findItem(items, "innerOnly") == nullptr);
    assert(findItem(items, "laterVar") == nullptr);

    // Verify kinds and details.
    assert(findItem(items, "paramVal")->kind == "Parameter");
    assert(findItem(items, "earlyVar")->kind == "Variable");
    assert(findItem(items, "earlyVar")->detail == "integer");
    assert(findItem(items, "otherFn")->kind == "Function");
    assert(findItem(items, "otherFn")->detail == "() -> integer");
}

void testPrefixAndFuzzyMatching() {
    const std::string code =
        "factorial: function integer (n: integer) = {\n"
        "    result: integer = n;\n"
        "    resetFlag: boolean = false;\n"
        "    banana: string = \"fruit\";\n"
        "    factrial\n"
        "}\n";

    const auto res = analyzeSnippet(code);
    CompletionEngine engine;

    // Cursor at end of "factrial" (line 5, col 13).
    const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 5, 13);
    assert(ctx.kind == CompletionContextKind::IdentifierPrefix);
    assert(ctx.prefix == "factrial");

    // Fuzzy ON: matches typo "factrial" -> "factorial", rejects unrelated "banana".
    const auto fuzzyItems = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 5, 13, true);
    assert(findItem(fuzzyItems, "factorial") != nullptr);
    assert(findItem(fuzzyItems, "banana") == nullptr);

    // Fuzzy OFF: strict prefix mode excludes "factrial" -> "factorial".
    const auto strictItems = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 5, 13, false);
    assert(findItem(strictItems, "factorial") == nullptr);

    // Prefix ranking and transposition typo ("reslut" -> "result") tested cleanly.
    const std::string code2 =
        "main: function integer () = {\n"
        "    result: integer = 1;\n"
        "    resetFlag: boolean = true;\n"
        "    res\n"
        "}\n";
    const auto res2 = analyzeSnippet(code2);
    const auto prefItems = engine.complete(
        res2.lex.allTokens, res2.parse.program.get(), res2.model, "snippet.bminor", 4, 8, false);
    assert(findItem(prefItems, "result") != nullptr);
    assert(findItem(prefItems, "resetFlag") != nullptr);
    assert(indexOfItem(prefItems, "result") < indexOfItem(prefItems, "resetFlag"));
}

void testTranspositionAndSubsequenceFuzzy() {
    const std::string code =
        "main: function integer () = {\n"
        "    result: integer = 1;\n"
        "    zebra: integer = 2;\n"
        "    reslut\n"
        "}\n";
    const auto res = analyzeSnippet(code);
    CompletionEngine engine;
    const auto items = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 4, 11, true);
    assert(findItem(items, "result") != nullptr);
    assert(findItem(items, "zebra") == nullptr);
}

void testFunctionArgumentTypeRanking() {
    const std::string code =
        "mix: function void (count: integer, label: string, flag: boolean, nums: array [] integer) = {\n"
        "    print count, label, flag, nums[0];\n"
        "}\n"
        "caller: function void () = {\n"
        "    alpha: integer = 5;\n"
        "    greeting: string = \"hi\";\n"
        "    ready: boolean = true;\n"
        "    arr: array [4] integer = {1, 2, 3, 4};\n"
        "    mix(alpha, , ready, arr);\n"
        "    mix(alpha, greeting, , arr);\n"
        "    mix(alpha, greeting, ready, );\n"
        "    mix(arr[0], greeting, ready, arr);\n"
        "    if (alpha > 0) {\n"
        "        print greeting;\n"
        "    }\n"
        "}\n";

    const auto res = analyzeSnippet(code);
    CompletionEngine engine;

    // Argument 1 (string expected): "mix(alpha, , ready, arr);" -> cursor at line 9, col 16.
    const auto ctx1 = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 9, 16);
    assert(ctx1.kind == CompletionContextKind::FunctionArgument);
    assert(ctx1.calleeName == "mix");
    assert(ctx1.argumentIndex == 1);
    assert(ctx1.expectedType && ctx1.expectedType->kind == SemanticTypeKind::String);

    const auto items1 = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 9, 16);
    assert(!items1.empty());
    assert(items1[0].label == "greeting");
    assert(items1[0].matchesExpectedType);
    assert(findItem(items1, "alpha") != nullptr && !findItem(items1, "alpha")->matchesExpectedType);

    // Argument 2 (boolean expected): line 10, col 26.
    const auto ctx2 = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 10, 26);
    assert(ctx2.kind == CompletionContextKind::FunctionArgument);
    assert(ctx2.argumentIndex == 2);
    assert(ctx2.expectedType && ctx2.expectedType->kind == SemanticTypeKind::Boolean);

    const auto items2 = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 10, 26);
    assert(!items2.empty());
    assert(items2[0].label == "ready");
    assert(items2[0].matchesExpectedType);

    // Argument 3 (array [] integer expected): fixed-size array [4] integer must match! Line 11, col 33.
    const auto ctx3 = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 11, 33);
    assert(ctx3.kind == CompletionContextKind::FunctionArgument);
    assert(ctx3.argumentIndex == 3);
    assert(ctx3.expectedType && ctx3.expectedType->isArray());

    const auto items3 = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 11, 33);
    assert(!items3.empty());
    assert(items3[0].label == "arr");
    assert(items3[0].matchesExpectedType);

    // Cursor inside array subscript within call (mix(arr[0], ...), col 13 inside '[') must not apply mix's param type.
    const auto subCtx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 12, 13);
    assert(subCtx.kind != CompletionContextKind::FunctionArgument);

    // Cursor inside if condition must not be classified as FunctionArgument.
    const auto ifCtx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 13, 9);
    assert(ifCtx.kind != CompletionContextKind::FunctionArgument);

    // Cursor after closing ')' of call must not be FunctionArgument.
    const auto afterCallCtx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 9, 29);
    assert(afterCallCtx.kind != CompletionContextKind::FunctionArgument);
}

void testNestedCallsAndUnclosedCall() {
    const std::string code =
        "inner: function integer (x: integer, y: boolean) = { return x; }\n"
        "outer: function void (a: integer, s: string) = { print a, s; }\n"
        "run: function void () = {\n"
        "    n: integer = 1;\n"
        "    flag: boolean = true;\n"
        "    text: string = \"ok\";\n"
        "    outer(inner(n), \n"
        "}\n";
    const auto res = analyzeSnippet(code);
    CompletionEngine engine;

    // Unclosed outer call with nested balanced inner(n): line 7, col 21.
    const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 7, 21);
    assert(ctx.kind == CompletionContextKind::FunctionArgument);
    assert(ctx.calleeName == "outer");
    assert(ctx.argumentIndex == 1);
    assert(ctx.expectedType && ctx.expectedType->kind == SemanticTypeKind::String);

    const auto items = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 7, 21);
    assert(!items.empty());
    assert(items[0].label == "text");
    assert(items[0].matchesExpectedType);

    // Cursor inside inner call's second argument.
    const std::string code2 =
        "inner: function integer (x: integer, y: boolean) = { return x; }\n"
        "outer: function void (a: integer, s: string) = { print a, s; }\n"
        "run: function void () = {\n"
        "    flag: boolean = true;\n"
        "    outer(inner(1, \n"
        "}\n";
    const auto res2 = analyzeSnippet(code2);
    const auto ctx2 = engine.detectContext(res2.lex.allTokens, res2.model, "snippet.bminor", 5, 20);
    assert(ctx2.kind == CompletionContextKind::FunctionArgument);
    assert(ctx2.calleeName == "inner");
    assert(ctx2.argumentIndex == 1);
    assert(ctx2.expectedType && ctx2.expectedType->kind == SemanticTypeKind::Boolean);
    const auto items2 = engine.complete(
        res2.lex.allTokens, res2.parse.program.get(), res2.model, "snippet.bminor", 5, 20);
    assert(!items2.empty());
    assert(items2[0].label == "flag");
    assert(items2[0].matchesExpectedType);
}

void testTypeExpectedContexts() {
    CompletionEngine engine;

    // Variable type position after ':'.
    {
        const std::string code = "x: int\n";
        const auto res = analyzeSnippet(code);
        const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 1, 7);
        assert(ctx.kind == CompletionContextKind::TypeExpected);
        assert(!ctx.allowVoidType);
        assert(ctx.prefix == "int");

        const auto items = engine.complete(
            res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 1, 7);
        assert(!items.empty());
        assert(items[0].label == "integer");
        assert(items[0].kind == "Type");
        assert(findItem(items, "void") == nullptr);
    }

    // All non-void types offered right after ': '.
    {
        const std::string code = "x: \n";
        const auto res = analyzeSnippet(code);
        const auto items = engine.complete(
            res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 1, 4);
        assert(findItem(items, "integer") != nullptr);
        assert(findItem(items, "boolean") != nullptr);
        assert(findItem(items, "char") != nullptr);
        assert(findItem(items, "string") != nullptr);
        assert(findItem(items, "array") != nullptr);
        assert(findItem(items, "void") == nullptr);
    }

    // Function return type after 'function' includes 'void'.
    {
        const std::string code = "f: function v\n";
        const auto res = analyzeSnippet(code);
        const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 1, 14);
        assert(ctx.kind == CompletionContextKind::TypeExpected);
        assert(ctx.allowVoidType);
        assert(ctx.prefix == "v");

        const auto items = engine.complete(
            res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 1, 14);
        assert(!items.empty());
        assert(items[0].label == "void");
    }

    // Multi-dimensional array element type position allows types except void.
    {
        const std::string code = "grid: array [2][3] ch\n";
        const auto res = analyzeSnippet(code);
        const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 1, 22);
        assert(ctx.kind == CompletionContextKind::TypeExpected);
        assert(!ctx.allowVoidType);
        const auto items = engine.complete(
            res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 1, 22);
        assert(!items.empty());
        assert(items[0].label == "char");
        assert(findItem(items, "void") == nullptr);
    }

    // Inside array size brackets is an expression position, NOT TypeExpected.
    {
        const std::string code = "arr: array [ ] integer;\n";
        const auto res = analyzeSnippet(code);
        const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 1, 13);
        assert(ctx.kind != CompletionContextKind::TypeExpected);
    }
}

void testCommentAndLiteralSuppression() {
    CompletionEngine engine;

    const std::string code =
        "value: integer = 42;\n"
        "// res inside line comment\n"
        "/* multi\n"
        "   res inside block comment */\n"
        "main: function integer () = {\n"
        "    s: string = \"hello res world\";\n"
        "    c: char = 'x';\n"
        "    print s, c;\n"
        "    return value;\n"
        "}\n";
    const auto res = analyzeSnippet(code);

    // Line comment.
    assert(engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 2, 7).kind ==
           CompletionContextKind::CommentOrLiteral);
    assert(engine.complete(res.lex.allTokens, res.parse.program.get(), res.model,
                           "snippet.bminor", 2, 7).empty());

    // Multi-line block comment.
    assert(engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 4, 7).kind ==
           CompletionContextKind::CommentOrLiteral);
    assert(engine.complete(res.lex.allTokens, res.parse.program.get(), res.model,
                           "snippet.bminor", 4, 7).empty());

    // String literal.
    assert(engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 6, 25).kind ==
           CompletionContextKind::CommentOrLiteral);
    assert(engine.complete(res.lex.allTokens, res.parse.program.get(), res.model,
                           "snippet.bminor", 6, 25).empty());

    // Char literal.
    assert(engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 7, 16).kind ==
           CompletionContextKind::CommentOrLiteral);

    // Unterminated string literal (Lexer emits INVALID starting with '"').
    const std::string untermStr = "s: string = \"open value\n";
    const auto resStr = analyzeSnippet(untermStr);
    assert(engine.detectContext(resStr.lex.allTokens, resStr.model, "snippet.bminor", 1, 20).kind ==
           CompletionContextKind::CommentOrLiteral);

    // Unterminated block comment (Lexer emits INVALID starting with "/*").
    const std::string untermBlock = "/* open\n  comment";
    const auto resBlk = analyzeSnippet(untermBlock);
    assert(engine.detectContext(resBlk.lex.allTokens, resBlk.model, "snippet.bminor", 2, 5).kind ==
           CompletionContextKind::CommentOrLiteral);
}

void testIncompleteCodeAndFormatting() {
    const std::string code =
        "sum: function integer (a: integer, b: integer) = {\n"
        "    result: integer = a + b;\n"
        "    res\n"
        "}\n";
    const auto res = analyzeSnippet(code);
    CompletionEngine engine;

    const auto ctx = engine.detectContext(res.lex.allTokens, res.model, "snippet.bminor", 3, 8);
    assert(ctx.kind == CompletionContextKind::IdentifierPrefix);
    assert(ctx.prefix == "res");

    const auto items = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "snippet.bminor", 3, 8);
    assert(!items.empty());
    assert(items[0].label == "result");
    assert(items[0].kind == "Variable");
    assert(items[0].detail == "integer");

    const std::string table = formatCompletionsTable(items);
    assert(table.find("Label") != std::string::npos);
    assert(table.find("Kind") != std::string::npos);
    assert(table.find("Detail") != std::string::npos);
    assert(table.find("result") != std::string::npos);
    assert(table.find("Variable") != std::string::npos);
    assert(table.find("integer") != std::string::npos);

    const std::string json = formatCompletionsJson(items);
    assert(!json.empty() && json.front() == '[' && json.back() == ']');
    assert(json.find("\"label\":\"result\"") != std::string::npos);
    assert(json.find("\"kind\":\"Variable\"") != std::string::npos);
    assert(json.find("\"detail\":\"integer\"") != std::string::npos);
    assert(json.find("\"score\":") != std::string::npos);
    assert(json.find("\"matchesExpectedType\":false") != std::string::npos);
    assert(formatCompletionsJson({}) == "[]");
}

void testShadowingVisibilityAndHover() {
    const std::string code =
        "x: string = \"global\";\n"
        "addPair: function integer (first: integer, second: integer) = {\n"
        "    x: integer = first + second;\n"
        "    {\n"
        "        x: boolean = true;\n"
        "        print x;\n"
        "    }\n"
        "    return x;\n"
        "}\n"
        "main: function integer () = {\n"
        "    print x;\n"
        "    return addPair(1, 2);\n"
        "}\n";
    const auto res = analyzeSnippet(code, "C:\\demo\\shadow.bminor");
    CompletionEngine engine;
    HoverProvider hover;

    // Shadowed completion inside inner block (line 6, col 15) exposes boolean x only once.
    const auto items = engine.complete(
        res.lex.allTokens, res.parse.program.get(), res.model, "C:\\demo\\shadow.bminor", 6, 15);
    int xCount = 0;
    for (const auto& item : items) {
        if (item.label == "x") {
            ++xCount;
            assert(item.detail == "boolean");
        }
    }
    assert(xCount == 1);

    // Hover on global x usage (line 11, col 11) -> global string x at 1:1.
    const HoverInfo hGlobal = hover.getHoverAt(res.lex.allTokens, res.model, 11, 11);
    assert(hGlobal.found);
    assert(hGlobal.name == "x");
    assert(hGlobal.kind == "Variable");
    assert(hGlobal.type == "string");
    assert(hGlobal.definitionLocation.line == 1);
    assert(hGlobal.definitionLocation.column == 1);
    assert(!hGlobal.signature.has_value());

    // Hover on function-local x usage (line 8, col 12) -> integer x at 3:5.
    const HoverInfo hFuncLocal = hover.getHoverAt(res.lex.allTokens, res.model, 8, 12);
    assert(hFuncLocal.found);
    assert(hFuncLocal.type == "integer");
    assert(hFuncLocal.definitionLocation.line == 3);
    assert(hFuncLocal.definitionLocation.column == 5);

    // Hover on block-local x usage (line 6, col 15) -> boolean x at 5:9.
    const HoverInfo hBlockLocal = hover.getHoverAt(res.lex.allTokens, res.model, 6, 15);
    assert(hBlockLocal.found);
    assert(hBlockLocal.type == "boolean");
    assert(hBlockLocal.definitionLocation.line == 5);
    assert(hBlockLocal.definitionLocation.column == 9);

    // Hover on function call addPair (line 12, col 13) -> named signature and reference count.
    const HoverInfo hFn = hover.getHoverAt(res.lex.allTokens, res.model, 12, 13);
    assert(hFn.found);
    assert(hFn.name == "addPair");
    assert(hFn.kind == "Function");
    assert(hFn.type == "(integer, integer) -> integer");
    assert(hFn.signature.has_value());
    assert(*hFn.signature == "(first: integer, second: integer) -> integer");
    assert(hFn.referenceCount == 1);

    // Text and JSON formatting (verifying backslash escaping in filename).
    const std::string text = formatHoverText(hFn);
    assert(text.find("(Function) addPair: (first: integer, second: integer) -> integer") != std::string::npos);
    const std::string json = formatHoverJson(hFn);
    assert(json.find("\"found\":true") != std::string::npos);
    assert(json.find("\"signature\":\"(first: integer, second: integer) -> integer\"") != std::string::npos);
    assert(json.find("C:\\\\demo\\\\shadow.bminor") != std::string::npos);

    // Hover on keyword/string/whitespace returns not found.
    assert(!hover.getHoverAt(res.lex.allTokens, res.model, 1, 16).found); // string literal
    assert(!hover.getHoverAt(res.lex.allTokens, res.model, 11, 5).found); // 'print' keyword
    assert(!hover.getHoverAt(res.lex.allTokens, res.model, 99, 1).found); // out of bounds
    assert(formatHoverJson(HoverInfo{}) == "{\"found\":false}");
    assert(formatHoverText(HoverInfo{}) == "No symbol found at cursor.");

    // Direct SemanticModel hover check with empty token vector.
    const HoverInfo directHover = hover.getHoverAt({}, res.model, 11, 11);
    assert(directHover.found && directHover.type == "string");

    // Ensure findMarkerPos utility sanity on snippet.
    const auto pos = findMarkerPos(code, "addPair(1, 2)");
    assert(pos.first == 12 && pos.second == 12);
}

} // namespace

int main() {
    testStatementStartAndScopeIsolation();
    testPrefixAndFuzzyMatching();
    testTranspositionAndSubsequenceFuzzy();
    testFunctionArgumentTypeRanking();
    testNestedCallsAndUnclosedCall();
    testTypeExpectedContexts();
    testCommentAndLiteralSuppression();
    testIncompleteCodeAndFormatting();
    testShadowingVisibilityAndHover();

    std::cout << "All IntelliSense & Hover unit tests passed successfully.\n";
    return 0;
}
