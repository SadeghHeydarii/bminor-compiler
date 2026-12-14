#include "common/diagnostic.hpp"

#include <sstream>

namespace bminor {

std::string diagnosticStageToString(DiagnosticStage stage) {
    // TODO(M1-DIAG-01): Ensure stage names match Phase 2 diagnostic schema ("Lexer", "Parser", "Semantic").
    switch (stage) {
        case DiagnosticStage::Lexical:   return "Lexer";
        case DiagnosticStage::Syntactic: return "Parser";
        case DiagnosticStage::Semantic:  return "Semantic";
    }
    return "Unknown";
}

std::string diagnosticSeverityToString(DiagnosticSeverity severity) {
    // TODO(M1-DIAG-01): Verify canonical severity strings ("Error", "Warning", "Info").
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
    // TODO(M1-DIAG-01): Refine human-readable semantic diagnostic formatting with severity, errorClass, and length.
    return "Semantic " + diagnosticSeverityToString(severity) + " at " +
           location.toString() + ": " + message;
}

std::string Diagnostic::toStructuredString() const {
    // TODO(M1-DIAG-01): Implement structured text representation including stage, severity, errorClass, file, line, column, length, and message.
    return toString();
}

std::string Diagnostic::toJson() const {
    // TODO(M1-DIAG-01): Implement proper JSON escaping and serialize all required Phase 2 diagnostic fields
    // ("phase", "errorClass", "severity", "message", "file", "line", "column", "length").
    std::ostringstream oss;
    oss << "{\"severity\":\"" << diagnosticSeverityToString(severity) << "\"}";
    return oss.str();
}

std::string formatDiagnosticsJson(const std::vector<Diagnostic>& diagnostics) {
    // TODO(M1-DIAG-01): Serialize diagnostics vector into a complete machine-readable JSON array.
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
