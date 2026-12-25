#include "intellisense/hover_provider.hpp"

#include <cstdio>
#include <sstream>

namespace bminor {

namespace {

int comparePos(std::size_t l1, std::size_t c1, std::size_t l2, std::size_t c2) {
    if (l1 != l2) {
        return l1 < l2 ? -1 : 1;
    }
    if (c1 != c2) {
        return c1 < c2 ? -1 : 1;
    }
    return 0;
}

bool tokenContainsCursor(const Token& tok, std::size_t line, std::size_t column) {
    if (tok.type == TokenType::END_OF_FILE || tok.lexeme.empty()) {
        return false;
    }
    std::size_t endLine = tok.location.line;
    std::size_t endCol = tok.location.column;
    for (const char ch : tok.lexeme) {
        if (ch == '\n') {
            ++endLine;
            endCol = 1;
        } else {
            ++endCol;
        }
    }
    return comparePos(line, column, tok.location.line, tok.location.column) >= 0 &&
           comparePos(line, column, endLine, endCol) < 0;
}

std::string formatSignature(const SymbolEntry& entry) {
    if (entry.type != nullptr && entry.type->isFunction()) {
        return entry.type->signatureString();
    }
    if (!entry.signature.has_value()) {
        return "";
    }
    const FunctionSignature& sig = *entry.signature;
    bool hasAnyName = (sig.paramNames.size() == sig.paramTypes.size());
    if (hasAnyName) {
        bool foundName = false;
        for (const auto& name : sig.paramNames) {
            if (!name.empty()) {
                foundName = true;
                break;
            }
        }
        hasAnyName = foundName;
    }
    if (!hasAnyName) {
        return sig.toString();
    }

    std::ostringstream oss;
    oss << '(';
    for (std::size_t i = 0; i < sig.paramTypes.size(); ++i) {
        if (i > 0) {
            oss << ", ";
        }
        if (!sig.paramNames[i].empty()) {
            oss << sig.paramNames[i] << ": ";
        }
        oss << (sig.paramTypes[i] ? sig.paramTypes[i]->toString() : "<error>");
    }
    oss << ") -> " << (sig.returnType ? sig.returnType->toString() : "<error>");
    return oss.str();
}

std::string escapeJson(const std::string& input) {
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
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

} // namespace

HoverInfo HoverProvider::getHoverAt(const std::vector<Token>& allTokens,
                                    const SemanticModel& model,
                                    std::size_t line,
                                    std::size_t column) const {
    if (line == 0 || column == 0) {
        return HoverInfo{};
    }

    // When a token stream is provided, ensure hover only triggers on identifier tokens
    // rather than comments, string literals, keywords, or punctuation.
    if (!allTokens.empty()) {
        bool matchedIdent = false;
        for (const auto& tok : allTokens) {
            if (tokenContainsCursor(tok, line, column)) {
                if (tok.type == TokenType::IDENT) {
                    matchedIdent = true;
                }
                break;
            }
        }
        if (!matchedIdent) {
            return HoverInfo{};
        }
    }

    const SymbolEntry* sym = model.findSymbolAt(line, column);
    if (sym == nullptr) {
        return HoverInfo{};
    }

    HoverInfo info;
    info.found = true;
    info.name = sym->name;
    info.kind = symbolKindToString(sym->kind);
    info.definitionLocation = sym->definition_loc;
    info.isInitialized = sym->is_initialized;
    info.isUsed = sym->is_used;
    info.referenceCount = sym->references.size();

    if (sym->kind == SymbolKind::Function) {
        const std::string sigStr = formatSignature(*sym);
        if (!sigStr.empty()) {
            info.signature = sigStr;
        }
        info.type = sym->signature.has_value()
                        ? sym->signature->toString()
                        : (sym->type ? sym->type->toString() : "<error>");
    } else {
        info.type = sym->type ? sym->type->toString() : "<error>";
    }

    return info;
}

std::string formatHoverText(const HoverInfo& info) {
    if (!info.found) {
        return "No symbol found at cursor.";
    }

    std::ostringstream oss;
    oss << "(" << info.kind << ") " << info.name << ": "
        << (info.signature.has_value() ? *info.signature : info.type) << '\n';
    oss << "Defined at: " << info.definitionLocation.toString() << '\n';
    if (info.kind == "Function") {
        oss << "Used: " << (info.isUsed ? "yes" : "no")
            << " | References: " << info.referenceCount;
    } else {
        oss << "Initialized: " << (info.isInitialized ? "yes" : "no")
            << " | Used: " << (info.isUsed ? "yes" : "no")
            << " | References: " << info.referenceCount;
    }
    return oss.str();
}

std::string formatHoverJson(const HoverInfo& info) {
    if (!info.found) {
        return "{\"found\":false}";
    }

    std::ostringstream oss;
    oss << "{"
        << "\"found\":true,"
        << "\"name\":\"" << escapeJson(info.name) << "\","
        << "\"kind\":\"" << escapeJson(info.kind) << "\","
        << "\"type\":\"" << escapeJson(info.type) << "\","
        << "\"definitionLocation\":{"
        << "\"file\":\"" << escapeJson(info.definitionLocation.filename) << "\","
        << "\"line\":" << info.definitionLocation.line << ","
        << "\"column\":" << info.definitionLocation.column << "},"
        << "\"signature\":";
    if (info.signature.has_value()) {
        oss << "\"" << escapeJson(*info.signature) << "\"";
    } else {
        oss << "null";
    }
    oss << ",\"isInitialized\":" << (info.isInitialized ? "true" : "false")
        << ",\"isUsed\":" << (info.isUsed ? "true" : "false")
        << ",\"referenceCount\":" << info.referenceCount
        << "}";
    return oss.str();
}

} // namespace bminor
