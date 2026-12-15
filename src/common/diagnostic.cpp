#include "common/diagnostic.hpp"

#include <cstdio>
#include <sstream>

namespace bminor {

namespace {

std::string escapeJsonString(const std::string& input) {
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

std::string defaultErrorClassForStage(DiagnosticStage stage) {
    switch (stage) {
        case DiagnosticStage::Lexical:   return "Lexical error";
        case DiagnosticStage::Syntactic: return "Unexpected token";
        case DiagnosticStage::Semantic:  return "Semantic error";
    }
    return "Error";
}

} // namespace

std::string diagnosticStageToString(DiagnosticStage stage) {
    switch (stage) {
        case DiagnosticStage::Lexical:   return "Lexer";
        case DiagnosticStage::Syntactic: return "Parser";
        case DiagnosticStage::Semantic:  return "Semantic";
    }
    return "Unknown";
}

std::string diagnosticSeverityToString(DiagnosticSeverity severity) {
    switch (severity) {
        case DiagnosticSeverity::Error:   return "Error";
        case DiagnosticSeverity::Warning: return "Warning";
        case DiagnosticSeverity::Info:    return "Info";
    }
    return "Error";
}

std::string Diagnostic::toString() const {
    if (stage == DiagnosticStage::Lexical) {
        return "Lexical error at " + location.toString() + ": " + message;
    }
    if (stage == DiagnosticStage::Syntactic) {
        return "Syntax error at " + location.toString() + ": " + message;
    }

    std::ostringstream oss;
    oss << "Semantic " << diagnosticSeverityToString(severity);
    if (!errorClass.empty()) {
        oss << " [" << errorClass << "]";
    }
    oss << " at " << location.toString()
        << " (len=" << (length > 0 ? length : 1) << "): " << message;
    return oss.str();
}

std::string Diagnostic::toStructuredString() const {
    const std::string resolvedClass =
        errorClass.empty() ? defaultErrorClassForStage(stage) : errorClass;
    std::ostringstream oss;
    oss << "[" << diagnosticSeverityToString(severity) << "] "
        << "[" << diagnosticStageToString(stage) << ": " << resolvedClass << "] "
        << location.toString()
        << " (len=" << (length > 0 ? length : 1) << "): " << message;
    return oss.str();
}

std::string Diagnostic::toJson() const {
    const std::string resolvedClass =
        errorClass.empty() ? defaultErrorClassForStage(stage) : errorClass;
    const std::size_t safeLength = length > 0 ? length : 1;

    std::ostringstream oss;
    oss << "{"
        << "\"phase\":\"" << escapeJsonString(diagnosticStageToString(stage)) << "\","
        << "\"errorClass\":\"" << escapeJsonString(resolvedClass) << "\","
        << "\"severity\":\"" << escapeJsonString(diagnosticSeverityToString(severity)) << "\","
        << "\"message\":\"" << escapeJsonString(message) << "\","
        << "\"file\":\"" << escapeJsonString(location.filename) << "\","
        << "\"line\":" << location.line << ","
        << "\"column\":" << location.column << ","
        << "\"length\":" << safeLength
        << "}";
    return oss.str();
}

std::string formatDiagnosticsJson(const std::vector<Diagnostic>& diagnostics) {
    std::ostringstream oss;
    oss << "[";
    for (std::size_t i = 0; i < diagnostics.size(); ++i) {
        if (i > 0) {
            oss << ",";
        }
        oss << diagnostics[i].toJson();
    }
    oss << "]";
    return oss.str();
}

bool hasErrorDiagnostics(const std::vector<Diagnostic>& diagnostics) {
    for (const auto& diag : diagnostics) {
        if (diag.severity == DiagnosticSeverity::Error) {
            return true;
        }
    }
    return false;
}

} // namespace bminor
