#ifndef BMINOR_COMMON_SOURCE_LOCATION_HPP
#define BMINOR_COMMON_SOURCE_LOCATION_HPP

#include <cstddef>
#include <string>
#include <utility>

namespace bminor {

/// Represents a 1-based position inside a B-Minor source file.
struct SourceLocation {
    std::string filename;
    std::size_t line = 1;
    std::size_t column = 1;

    /// Formats the position as "line:column".
    std::string toLineColString() const {
        return std::to_string(line) + ":" + std::to_string(column);
    }

    /// Formats the position as "filename:line:column" (or "line:column" if filename is empty).
    std::string toString() const {
        if (filename.empty()) {
            return toLineColString();
        }
        return filename + ":" + toLineColString();
    }
};

/// Compares two SourceLocations by (line, column): returns <0 if lhs < rhs, 0 if equal, >0 otherwise.
inline int compareLineCol(const SourceLocation& lhs, const SourceLocation& rhs) {
    if (lhs.line != rhs.line) {
        return lhs.line < rhs.line ? -1 : 1;
    }
    if (lhs.column != rhs.column) {
        return lhs.column < rhs.column ? -1 : 1;
    }
    return 0;
}

inline bool operator==(const SourceLocation& lhs, const SourceLocation& rhs) {
    return lhs.filename == rhs.filename && lhs.line == rhs.line && lhs.column == rhs.column;
}

inline bool operator!=(const SourceLocation& lhs, const SourceLocation& rhs) {
    return !(lhs == rhs);
}

inline bool operator<(const SourceLocation& lhs, const SourceLocation& rhs) {
    return compareLineCol(lhs, rhs) < 0;
}

inline bool operator<=(const SourceLocation& lhs, const SourceLocation& rhs) {
    return compareLineCol(lhs, rhs) <= 0;
}

inline bool operator>(const SourceLocation& lhs, const SourceLocation& rhs) {
    return compareLineCol(lhs, rhs) > 0;
}

inline bool operator>=(const SourceLocation& lhs, const SourceLocation& rhs) {
    return compareLineCol(lhs, rhs) >= 0;
}

/// Inclusive 1-based [start, end] source span for AST nodes and lexical scopes.
struct SourceRange {
    SourceLocation start;
    SourceLocation end;

    bool isValid() const {
        return start.line > 0 && end.line > 0 && compareLineCol(start, end) <= 0;
    }

    bool contains(std::size_t line, std::size_t column) const {
        if (!isValid()) {
            return false;
        }
        const SourceLocation probe{start.filename, line, column};
        return compareLineCol(start, probe) <= 0 && compareLineCol(probe, end) <= 0;
    }

    bool contains(const SourceLocation& cursor) const {
        return contains(cursor.line, cursor.column);
    }
};

} // namespace bminor

#endif // BMINOR_COMMON_SOURCE_LOCATION_HPP
