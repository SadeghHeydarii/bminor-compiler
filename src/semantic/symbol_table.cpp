#include "semantic/symbol_table.hpp"

#include <sstream>
#include <unordered_set>

namespace bminor {

namespace {

std::string formatKindTag(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Variable:  return "[var]";
        case SymbolKind::Function:  return "[function]";
        case SymbolKind::Parameter: return "[parameter]";
    }
    return "[var]";
}

const ScopeNode* findDeepestScope(const ScopeNode* node, const SourceLocation& cursor) {
    if (node == nullptr) {
        return nullptr;
    }
    for (const auto& child : node->children) {
        if (child && child->range().contains(cursor.line, cursor.column)) {
            const ScopeNode* deeper = findDeepestScope(child.get(), cursor);
            return deeper != nullptr ? deeper : child.get();
        }
    }
    return node;
}

void dumpScopeRecursive(const ScopeNode* scope, std::size_t depth, std::ostringstream& out) {
    if (scope == nullptr) {
        return;
    }
    const std::string indent(depth * 2, ' ');
    out << indent << scope->label << '\n';

    const std::string entryIndent((depth + 1) * 2, ' ');
    if (scope->insertionOrder.empty() && scope->kind != ScopeKind::Global) {
        out << entryIndent << "(no new declarations)\n";
    }

    for (const auto& name : scope->insertionOrder) {
        const auto it = scope->symbols.find(name);
        if (it == scope->symbols.end() || !it->second) {
            continue;
        }
        const SymbolEntry& entry = *it->second;
        const std::string typeStr =
            entry.signature.has_value()
                ? entry.signature->toString()
                : (entry.type ? entry.type->toString() : "<error>");

        out << entryIndent << formatKindTag(entry.kind) << " '" << entry.name << "' : " << typeStr;

        if (entry.kind == SymbolKind::Function && !entry.hasDefinitionBody) {
            out << "  prototype at " << entry.definition_loc.toLineColString();
        } else {
            out << "  defined at " << entry.definition_loc.toLineColString();
            if (entry.prototype_loc.has_value()) {
                out << " (prototype at " << entry.prototype_loc->toLineColString() << ")";
            }
        }

        if (entry.kind == SymbolKind::Variable || entry.kind == SymbolKind::Parameter) {
            out << " [init=" << (entry.is_initialized ? "true" : "false")
                << ", used=" << (entry.is_used ? "true" : "false") << "]";
        }
        if (!entry.references.empty()) {
            out << " refs=[";
            for (std::size_t i = 0; i < entry.references.size(); ++i) {
                if (i > 0) {
                    out << ", ";
                }
                out << entry.references[i].toLineColString();
            }
            out << "]";
        }
        out << '\n';
    }

    for (const auto& child : scope->children) {
        dumpScopeRecursive(child.get(), depth + 1, out);
    }
}

} // namespace

std::string symbolKindToString(SymbolKind kind) {
    switch (kind) {
        case SymbolKind::Variable:  return "Variable";
        case SymbolKind::Function:  return "Function";
        case SymbolKind::Parameter: return "Parameter";
    }
    return "Variable";
}

bool FunctionSignature::matches(const FunctionSignature& other) const {
    if (!returnType || !other.returnType || !returnType->equals(*other.returnType)) {
        return false;
    }
    if (paramTypes.size() != other.paramTypes.size()) {
        return false;
    }
    for (std::size_t i = 0; i < paramTypes.size(); ++i) {
        if (!paramTypes[i] || !other.paramTypes[i] || !paramTypes[i]->equals(*other.paramTypes[i])) {
            return false;
        }
    }
    return true;
}

std::string FunctionSignature::toString() const {
    std::ostringstream oss;
    oss << "(";
    for (std::size_t i = 0; i < paramTypes.size(); ++i) {
        if (i > 0) {
            oss << ", ";
        }
        oss << (paramTypes[i] ? paramTypes[i]->toString() : "<error>");
    }
    oss << ") -> " << (returnType ? returnType->toString() : "<error>");
    return oss.str();
}

SymbolTable::SymbolTable() {
    reset();
}

void SymbolTable::reset(const std::string& filename) {
    globalScope_ = std::make_unique<ScopeNode>();
    globalScope_->id = 0;
    globalScope_->kind = ScopeKind::Global;
    globalScope_->label = "Global Scope";
    globalScope_->startLocation = SourceLocation{filename, 1, 1};
    globalScope_->endLocation = SourceLocation{filename, 1, 1};
    currentScope_ = globalScope_.get();
    nextScopeId_ = 1;
}

ScopeNode* SymbolTable::enterScope(ScopeKind kind,
                                   const std::string& label,
                                   const SourceLocation& startLoc,
                                   const SourceLocation& endLoc) {
    if (currentScope_ == nullptr) {
        reset(startLoc.filename);
    }

    auto child = std::make_unique<ScopeNode>();
    child->id = nextScopeId_++;
    child->kind = kind;
    child->label = label;
    child->startLocation = startLoc.filename.empty()
                               ? SourceLocation{globalScope_->startLocation.filename, startLoc.line, startLoc.column}
                               : startLoc;
    child->endLocation = endLoc.filename.empty()
                             ? SourceLocation{globalScope_->startLocation.filename, endLoc.line, endLoc.column}
                             : endLoc;
    child->parent = currentScope_;

    ScopeNode* rawPtr = child.get();
    currentScope_->children.push_back(std::move(child));
    currentScope_ = rawPtr;
    return rawPtr;
}

void SymbolTable::exitScope() {
    if (currentScope_ != nullptr && currentScope_->parent != nullptr) {
        currentScope_ = currentScope_->parent;
    }
}

void SymbolTable::setCurrentScope(ScopeNode* scope) {
    if (scope != nullptr) {
        currentScope_ = scope;
    }
}

std::size_t SymbolTable::scopeLevel() const {
    std::size_t level = 0;
    const ScopeNode* cur = currentScope_;
    while (cur != nullptr) {
        ++level;
        cur = cur->parent;
    }
    return level > 0 ? level : 1;
}

SymbolEntry* SymbolTable::bind(std::unique_ptr<SymbolEntry> entry) {
    return bindInScope(currentScope_, std::move(entry));
}

SymbolEntry* SymbolTable::bindInScope(ScopeNode* targetScope, std::unique_ptr<SymbolEntry> entry) {
    if (targetScope == nullptr || !entry || entry->name.empty()) {
        return nullptr;
    }
    if (targetScope->symbols.find(entry->name) != targetScope->symbols.end()) {
        return nullptr;
    }

    entry->scope = targetScope;
    const std::string name = entry->name;
    SymbolEntry* rawPtr = entry.get();
    targetScope->symbols.emplace(name, std::move(entry));
    targetScope->insertionOrder.push_back(name);
    return rawPtr;
}

SymbolEntry* SymbolTable::lookup(const std::string& name, const ScopeNode* startScope) const {
    const ScopeNode* cur = (startScope != nullptr) ? startScope : currentScope_;
    while (cur != nullptr) {
        const auto it = cur->symbols.find(name);
        if (it != cur->symbols.end()) {
            return it->second.get();
        }
        cur = cur->parent;
    }
    return nullptr;
}

SymbolEntry* SymbolTable::lookupCurrent(const std::string& name, const ScopeNode* targetScope) const {
    const ScopeNode* scope = (targetScope != nullptr) ? targetScope : currentScope_;
    if (scope == nullptr) {
        return nullptr;
    }
    const auto it = scope->symbols.find(name);
    return it != scope->symbols.end() ? it->second.get() : nullptr;
}

SymbolEntry* SymbolTable::lookupOuter(const std::string& name, const ScopeNode* startScope) const {
    const ScopeNode* scope = (startScope != nullptr) ? startScope : currentScope_;
    if (scope == nullptr || scope->parent == nullptr) {
        return nullptr;
    }
    return lookup(name, scope->parent);
}

const ScopeNode* SymbolTable::findScopeAt(const SourceLocation& cursor) const {
    if (!globalScope_) {
        return nullptr;
    }
    return findDeepestScope(globalScope_.get(), cursor);
}

std::vector<const SymbolEntry*> SymbolTable::collectVisibleSymbols(
    const ScopeNode* scope,
    const SourceLocation* beforeCursor) const {
    std::vector<const SymbolEntry*> visible;
    std::unordered_set<std::string> seenNames;

    const ScopeNode* cur = (scope != nullptr) ? scope : globalScope_.get();
    while (cur != nullptr) {
        for (const auto& name : cur->insertionOrder) {
            if (seenNames.find(name) != seenNames.end()) {
                continue;
            }
            const auto it = cur->symbols.find(name);
            if (it == cur->symbols.end() || !it->second) {
                continue;
            }
            const SymbolEntry* entry = it->second.get();
            if (beforeCursor != nullptr &&
                cur->kind != ScopeKind::Global &&
                entry->kind == SymbolKind::Variable &&
                compareLineCol(entry->definition_loc, *beforeCursor) > 0) {
                // Local variables declared after the cursor are not yet in scope; do not mark as seen
                // so any outer shadowed declaration with the same name stays visible before this point.
                continue;
            }
            seenNames.insert(name);
            visible.push_back(entry);
        }
        cur = cur->parent;
    }
    return visible;
}

std::string SymbolTable::dump() const {
    if (!globalScope_) {
        return "";
    }
    std::ostringstream out;
    dumpScopeRecursive(globalScope_.get(), 0, out);
    return out.str();
}

} // namespace bminor
