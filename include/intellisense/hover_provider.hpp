#ifndef BMINOR_INTELLISENSE_HOVER_PROVIDER_HPP
#define BMINOR_INTELLISENSE_HOVER_PROVIDER_HPP

#include "common/source_location.hpp"
#include "lexer/token.hpp"
#include "semantic/semantic_model.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace bminor {

/// Structured hover payload extracted from the resolved SymbolTable entry at a source position.
struct HoverInfo {
    bool found = false;
    std::string name;
    std::string kind;
    std::string type;
    SourceLocation definitionLocation;
    std::optional<std::string> signature;
    bool isInitialized = false;
    bool isUsed = false;
    std::size_t referenceCount = 0;
};

/// Resolves cursor coordinates (1-based line, column) to exact lexical declarations and formats hover metadata.
class HoverProvider {
public:
    HoverInfo getHoverAt(const std::vector<Token>& allTokens,
                         const SemanticModel& model,
                         std::size_t line,
                         std::size_t column) const;
};

/// Formats HoverInfo for human-readable terminal/IDE display.
std::string formatHoverText(const HoverInfo& info);

/// Formats HoverInfo as a machine-readable JSON object.
std::string formatHoverJson(const HoverInfo& info);

} // namespace bminor

#endif // BMINOR_INTELLISENSE_HOVER_PROVIDER_HPP
