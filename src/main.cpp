#include "ast/ast.hpp"
#include "common/diagnostic.hpp"
#include "highlighter/highlighter.hpp"
#include "intellisense/completion_engine.hpp"
#include "intellisense/hover_provider.hpp"
#include "lexer/lexer.hpp"
#include "output/formatter.hpp"
#include "parser/parser.hpp"
#include "semantic/semantic_analyzer.hpp"

#include <cstddef>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

enum class CliMode {
    Lex,
    Parse,
    HighlightAnsi,
    HighlightHtml,
    Check,
    SymbolTable,
    Complete,
    Hover
};

bool readFileToString(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

bool writeStringToFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << content;
    return out.good();
}

void printUsage() {
    std::cout << "B-Minor Compiler Front-End & Semantic Analyzer\n"
              << "Usage:\n"
              << "  bminor [--ansi | --highlight-ansi] <source-file>\n"
              << "  bminor [--html | --highlight-html] <source-file> [-o <output.html>]\n"
              << "  bminor --lex <source-file>\n"
              << "  bminor --parse <source-file>\n"
              << "  bminor --check [--json] <source-file>\n"
              << "  bminor --symtab [--json] <source-file>\n"
              << "  bminor --complete <line>:<col> [--json] <source-file>\n"
              << "  bminor --hover <line>:<col> [--json] <source-file>\n";
}

void printDiagnostics(const std::vector<bminor::Diagnostic>& diagnostics) {
    for (const auto& diag : diagnostics) {
        std::cerr << diag.toString() << '\n';
    }
}

bool parseCursorArg(const std::string& arg, std::size_t& lineOut, std::size_t& colOut) {
    // TODO(M3-CLI-01): Parse and validate 1-based "<line>:<col>" cursor position cleanly.
    const std::size_t sep = arg.find(':');
    if (sep == std::string::npos || sep == 0 || sep + 1 >= arg.size()) {
        return false;
    }
    try {
        std::size_t pos1 = 0;
        std::size_t pos2 = 0;
        const unsigned long l = std::stoul(arg.substr(0, sep), &pos1);
        const unsigned long c = std::stoul(arg.substr(sep + 1), &pos2);
        if (pos1 != sep || pos2 != (arg.size() - sep - 1) || l == 0 || c == 0) {
            return false;
        }
        lineOut = static_cast<std::size_t>(l);
        colOut = static_cast<std::size_t>(c);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printUsage();
        return 0;
    }

    CliMode mode = CliMode::HighlightAnsi;
    std::string filePath;
    std::string outputPath;
    bool jsonOutput = false;
    std::size_t cursorLine = 1;
    std::size_t cursorCol = 1;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if (arg == "--lex") {
            mode = CliMode::Lex;
        } else if (arg == "--parse" || arg == "--ast") {
            mode = CliMode::Parse;
        } else if (arg == "--ansi" || arg == "--highlight-ansi") {
            mode = CliMode::HighlightAnsi;
        } else if (arg == "--html" || arg == "--highlight-html") {
            mode = CliMode::HighlightHtml;
        } else if (arg == "--check" || arg == "--semantic") {
            mode = CliMode::Check;
        } else if (arg == "--symtab") {
            mode = CliMode::SymbolTable;
        } else if (arg == "--complete" && i + 1 < argc) {
            mode = CliMode::Complete;
            if (!parseCursorArg(argv[++i], cursorLine, cursorCol)) {
                std::cerr << "Error: invalid cursor position (expected <line>:<col>).\n";
                return 1;
            }
        } else if (arg == "--hover" && i + 1 < argc) {
            mode = CliMode::Hover;
            if (!parseCursorArg(argv[++i], cursorLine, cursorCol)) {
                std::cerr << "Error: invalid cursor position (expected <line>:<col>).\n";
                return 1;
            }
        } else if (arg == "--json") {
            jsonOutput = true;
        } else if (arg == "-o" && i + 1 < argc) {
            outputPath = argv[++i];
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            filePath = arg;
        }
    }

    if (filePath.empty()) {
        std::cerr << "Error: missing input source file.\n";
        printUsage();
        return 1;
    }

    std::string source;
    if (!readFileToString(filePath, source)) {
        std::cerr << "Error: could not open input file '" << filePath << "'\n";
        return 1;
    }

    bminor::Lexer lexer(source, filePath);
    bminor::LexResult lexResult = lexer.tokenize();

    if (mode == CliMode::Lex) {
        for (std::size_t i = 0; i < lexResult.parserTokens.size(); ++i) {
            if (i > 0) {
                std::cout << ' ';
            }
            std::cout << bminor::formatToken(lexResult.parserTokens[i]);
        }
        std::cout << '\n';
        printDiagnostics(lexResult.diagnostics);
        return lexResult.diagnostics.empty() ? 0 : 1;
    }

    bminor::Parser parser(lexResult.parserTokens, filePath);
    bminor::ParseResult parseResult = parser.parse();

    if (mode == CliMode::Parse) {
        if (parseResult.program) {
            std::cout << bminor::dumpAst(*parseResult.program);
        }
        printDiagnostics(lexResult.diagnostics);
        printDiagnostics(parseResult.diagnostics);
        return (lexResult.diagnostics.empty() && !parseResult.hasErrors()) ? 0 : 1;
    }

    std::vector<bminor::Diagnostic> allDiagnostics = lexResult.diagnostics;
    allDiagnostics.insert(allDiagnostics.end(),
                          parseResult.diagnostics.begin(),
                          parseResult.diagnostics.end());

    if (mode == CliMode::Check || mode == CliMode::SymbolTable) {
        // TODO(M1-FACADE-01): Complete --check / --symtab / --json semantic CLI reporting.
        bminor::SemanticAnalyzer analyzer;
        const bminor::SemanticResult semRes = analyzer.analyze(
            parseResult.program.get(), filePath, allDiagnostics);

        if (mode == CliMode::SymbolTable && semRes.model.symbolTable) {
            std::cout << semRes.model.symbolTable->dump();
        }
        if (jsonOutput) {
            std::cout << bminor::formatDiagnosticsJson(semRes.allDiagnostics) << '\n';
        } else {
            printDiagnostics(semRes.allDiagnostics);
            if (mode == CliMode::Check && parseResult.program) {
                std::cout << bminor::dumpAst(*parseResult.program);
            }
        }
        return semRes.hasErrors() ? 1 : 0;
    }

    if (mode == CliMode::Complete || mode == CliMode::Hover) {
        // TODO(M3-CLI-01): Wire --complete and --hover with partial-AST recovery and JSON/text output.
        bminor::SemanticAnalyzer analyzer;
        const bminor::SemanticResult semRes = analyzer.analyze(
            parseResult.program.get(), filePath, allDiagnostics);

        if (mode == CliMode::Complete) {
            bminor::CompletionEngine engine;
            const auto items = engine.complete(
                lexResult.allTokens, parseResult.program.get(), semRes.model,
                filePath, cursorLine, cursorCol);
            std::cout << (jsonOutput ? bminor::formatCompletionsJson(items)
                                     : bminor::formatCompletionsTable(items))
                      << '\n';
        } else {
            bminor::HoverProvider hover;
            const auto info = hover.getHoverAt(
                lexResult.allTokens, semRes.model, cursorLine, cursorCol);
            std::cout << (jsonOutput ? bminor::formatHoverJson(info)
                                     : bminor::formatHoverText(info))
                      << '\n';
        }
        return 0;
    }

    bminor::SyntaxHighlighter highlighter;
    const auto highlighted = highlighter.highlight(
        lexResult.allTokens, parseResult.program.get(), allDiagnostics);

    if (mode == CliMode::HighlightAnsi) {
        std::cout << bminor::formatAnsi(highlighted);
        if (!source.empty() && source.back() != '\n') {
            std::cout << '\n';
        }
    } else if (mode == CliMode::HighlightHtml) {
        const std::string html = bminor::formatHtml(highlighted, filePath);
        if (!outputPath.empty()) {
            if (!writeStringToFile(outputPath, html)) {
                std::cerr << "Error: could not write output file '" << outputPath << "'\n";
                return 1;
            }
        } else {
            std::cout << html;
        }
    }

    printDiagnostics(allDiagnostics);
    return allDiagnostics.empty() ? 0 : 1;
}
