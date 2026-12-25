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
#include <limits>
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

std::string escapeCliJson(const std::string& input) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 8);
    for (const unsigned char ch : input) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    out += "\\u00";
                    out.push_back(kHex[(ch >> 4) & 0x0F]);
                    out.push_back(kHex[ch & 0x0F]);
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

std::string scopeKindToJsonString(bminor::ScopeKind kind) {
    switch (kind) {
        case bminor::ScopeKind::Global:   return "Global";
        case bminor::ScopeKind::Function: return "Function";
        case bminor::ScopeKind::Block:    return "Block";
    }
    return "Block";
}

void appendLocationJson(const bminor::SourceLocation& loc, std::ostringstream& oss) {
    oss << "{\"file\":\"" << escapeCliJson(loc.filename)
        << "\",\"line\":" << loc.line
        << ",\"column\":" << loc.column << "}";
}

void appendScopeNodeJson(const bminor::ScopeNode& scope, std::ostringstream& oss) {
    oss << "{"
        << "\"id\":" << scope.id << ","
        << "\"kind\":\"" << scopeKindToJsonString(scope.kind) << "\","
        << "\"label\":\"" << escapeCliJson(scope.label) << "\","
        << "\"range\":{\"start\":{\"line\":" << scope.startLocation.line
        << ",\"column\":" << scope.startLocation.column
        << "},\"end\":{\"line\":" << scope.endLocation.line
        << ",\"column\":" << scope.endLocation.column << "}},"
        << "\"symbols\":[";

    bool firstSymbol = true;
    for (const auto& name : scope.insertionOrder) {
        const auto it = scope.symbols.find(name);
        if (it == scope.symbols.end() || !it->second) {
            continue;
        }
        if (!firstSymbol) {
            oss << ",";
        }
        firstSymbol = false;

        const bminor::SymbolEntry& entry = *it->second;
        const std::string typeStr =
            entry.signature.has_value()
                ? entry.signature->toString()
                : (entry.type ? entry.type->toString() : "<error>");

        oss << "{"
            << "\"name\":\"" << escapeCliJson(entry.name) << "\","
            << "\"kind\":\"" << bminor::symbolKindToString(entry.kind) << "\","
            << "\"type\":\"" << escapeCliJson(typeStr) << "\","
            << "\"definition_loc\":";
        appendLocationJson(entry.definition_loc, oss);
        oss << ",\"definition_length\":" << entry.definition_length
            << ",\"is_initialized\":" << (entry.is_initialized ? "true" : "false")
            << ",\"is_used\":" << (entry.is_used ? "true" : "false");

        if (entry.signature.has_value()) {
            oss << ",\"signature\":\"" << escapeCliJson(entry.signature->toString()) << "\"";
        } else {
            oss << ",\"signature\":null";
        }

        if (entry.prototype_loc.has_value()) {
            oss << ",\"prototype_loc\":";
            appendLocationJson(*entry.prototype_loc, oss);
        } else {
            oss << ",\"prototype_loc\":null";
        }

        oss << ",\"references\":[";
        for (std::size_t i = 0; i < entry.references.size(); ++i) {
            if (i > 0) {
                oss << ",";
            }
            appendLocationJson(entry.references[i], oss);
        }
        oss << "]}";
    }

    oss << "],\"children\":[";
    bool firstChild = true;
    for (const auto& child : scope.children) {
        if (!child) {
            continue;
        }
        if (!firstChild) {
            oss << ",";
        }
        firstChild = false;
        appendScopeNodeJson(*child, oss);
    }
    oss << "]}";
}

std::string formatSymbolTableJson(const bminor::SymbolTable* symtab) {
    if (symtab == nullptr || symtab->globalScope() == nullptr) {
        return "null";
    }
    std::ostringstream oss;
    appendScopeNodeJson(*symtab->globalScope(), oss);
    return oss.str();
}

void printSemanticSummary(const std::vector<bminor::Diagnostic>& diagnostics) {
    std::size_t errors = 0;
    std::size_t warnings = 0;
    std::size_t infos = 0;
    for (const auto& diag : diagnostics) {
        switch (diag.severity) {
            case bminor::DiagnosticSeverity::Error:   ++errors; break;
            case bminor::DiagnosticSeverity::Warning: ++warnings; break;
            case bminor::DiagnosticSeverity::Info:    ++infos; break;
        }
    }
    std::cout << "Semantic check: " << errors << " error(s), "
              << warnings << " warning(s), "
              << infos << " info(s).\n";
}

bool parsePositiveSize(const std::string& text, std::size_t& out) {
    if (text.empty()) {
        return false;
    }
    std::size_t value = 0;
    const std::size_t maxVal = std::numeric_limits<std::size_t>::max();
    for (const unsigned char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        const std::size_t digit = static_cast<std::size_t>(ch - '0');
        if (value > (maxVal - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    if (value == 0) {
        return false;
    }
    out = value;
    return true;
}

bool parseCursorArg(const std::string& arg, std::size_t& lineOut, std::size_t& colOut) {
    const std::size_t sep = arg.find(':');
    if (sep == std::string::npos || sep == 0 || sep + 1 >= arg.size()) {
        return false;
    }
    if (arg.find(':', sep + 1) != std::string::npos) {
        return false;
    }
    std::size_t line = 0;
    std::size_t col = 0;
    if (!parsePositiveSize(arg.substr(0, sep), line) ||
        !parsePositiveSize(arg.substr(sep + 1), col)) {
        return false;
    }
    lineOut = line;
    colOut = col;
    return true;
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
        } else if (arg == "--complete") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing cursor position for --complete (expected <line>:<col>).\n";
                return 1;
            }
            mode = CliMode::Complete;
            if (!parseCursorArg(argv[++i], cursorLine, cursorCol)) {
                std::cerr << "Error: invalid cursor position (expected <line>:<col>).\n";
                return 1;
            }
        } else if (arg == "--hover") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing cursor position for --hover (expected <line>:<col>).\n";
                return 1;
            }
            mode = CliMode::Hover;
            if (!parseCursorArg(argv[++i], cursorLine, cursorCol)) {
                std::cerr << "Error: invalid cursor position (expected <line>:<col>).\n";
                return 1;
            }
        } else if (arg == "--json") {
            jsonOutput = true;
        } else if (arg == "-o") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing output file path for -o.\n";
                return 1;
            }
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
        bminor::SemanticAnalyzer analyzer;
        const bminor::SemanticResult semRes = analyzer.analyze(
            parseResult.program.get(), filePath, allDiagnostics);

        if (mode == CliMode::SymbolTable) {
            if (jsonOutput) {
                std::cout << "{\"symbolTable\":" << formatSymbolTableJson(semRes.model.symbolTable.get())
                          << ",\"diagnostics\":" << bminor::formatDiagnosticsJson(semRes.allDiagnostics)
                          << "}\n";
            } else {
                if (semRes.model.symbolTable) {
                    std::cout << semRes.model.symbolTable->dump();
                }
                printDiagnostics(semRes.allDiagnostics);
            }
        } else {
            if (jsonOutput) {
                std::cout << bminor::formatDiagnosticsJson(semRes.allDiagnostics) << '\n';
            } else {
                printDiagnostics(semRes.allDiagnostics);
                if (parseResult.program) {
                    std::cout << bminor::dumpAst(*parseResult.program);
                }
                printSemanticSummary(semRes.allDiagnostics);
            }
        }
        return semRes.hasErrors() ? 1 : 0;
    }

    if (mode == CliMode::Complete || mode == CliMode::Hover) {
        // Proceed even when lexical/syntactic diagnostics are present so incomplete code still gets IntelliSense.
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
