#include "intellisense/hover_provider.hpp"

namespace bminor {

HoverInfo HoverProvider::getHoverAt(const std::vector<Token>& allTokens,
                                    const SemanticModel& model,
                                    std::size_t line,
                                    std::size_t column) const {
    // TODO(M3-HOVER-01): Locate token/symbol at 1-based (line, column) via model.findSymbolAt(line, column)
    // and populate HoverInfo (name, kind, type, definitionLocation, signature, isInitialized, isUsed, referenceCount),
    // ensuring shadowed same-named symbols resolve to their exact lexical declaration.
    (void)allTokens;
    (void)model;
    (void)line;
    (void)column;
    return HoverInfo{};
}

std::string formatHoverText(const HoverInfo& info) {
    // TODO(M3-HOVER-01): Format HoverInfo cleanly for human-readable terminal display.
    (void)info;
    return "";
}

std::string formatHoverJson(const HoverInfo& info) {
    // TODO(M3-HOVER-01): Serialize HoverInfo to a machine-readable JSON object.
    (void)info;
    return "{}";
}

} // namespace bminor
