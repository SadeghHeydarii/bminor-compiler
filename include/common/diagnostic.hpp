#ifndef BMINOR_COMMON_DIAGNOSTIC_HPP
#define BMINOR_COMMON_DIAGNOSTIC_HPP

#include "common/source_location.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace bminor {

enum class DiagnosticStage {
    Lexical,
    Syntactic,
    Semantic
};

/// Diagnostic severity levels aligned with Phase 2 specification (Error, Warning, Info).
enum class DiagnosticSeverity {
    Error,
    Warning,
    Info
};

/// Records a compiler diagnostic message with its stage, severity, error class, exact location, and span length.
struct Diagnostic {
    DiagnosticStage stage = DiagnosticStage::Lexical;
    SourceLocation location;
    std::string message;
    DiagnosticSeverity severity = DiagnosticSeverity::Error;
    std::string errorClass;
    std::size_t length = 1;

    Diagnostic() = default;
    Diagnostic(DiagnosticStage s, SourceLocation loc, std::string msg)
        : stage(s), location(std::move(loc)), message(std::move(msg)) {}
    Diagnostic(DiagnosticStage s,
               SourceLocation loc,
               std::string msg,
               DiagnosticSeverity sev,
               std::string errClass,
               std::size_t len = 1)
        : stage(s),
          location(std::move(loc)),
          message(std::move(msg)),
          severity(sev),
          errorClass(std::move(errClass)),
          length(len > 0 ? len : 1) {}

    /// Formats the diagnostic in human-readable form (preserving Phase 1 lexical/syntax prefixes).
    std::string toString() const;

    /// Formats the diagnostic with explicit severity, error class, and length metadata.
    std::string toStructuredString() const;

    /// Serializes this diagnostic to a machine-readable JSON object string.
    std::string toJson() const;
};

/// Returns the canonical label for a diagnostic stage ("Lexer", "Parser", "Semantic").
std::string diagnosticStageToString(DiagnosticStage stage);

/// Returns the canonical label for a severity ("Error", "Warning", "Info").
std::string diagnosticSeverityToString(DiagnosticSeverity severity);

/// Serializes a collection of diagnostics as a JSON array string.
std::string formatDiagnosticsJson(const std::vector<Diagnostic>& diagnostics);

/// Returns true if any diagnostic in the list has Error severity.
bool hasErrorDiagnostics(const std::vector<Diagnostic>& diagnostics);

} // namespace bminor

#endif // BMINOR_COMMON_DIAGNOSTIC_HPP
